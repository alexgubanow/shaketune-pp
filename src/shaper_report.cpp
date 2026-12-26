#include "shaper_report.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <span>
#include <stdexcept>
#include <utility>

namespace shaketune {
namespace {

constexpr double kPeakDetectionShareOfMaximum = 0.05;

nlohmann::ordered_json spectrogram_rows(const Spectrum& spectrum) {
    nlohmann::ordered_json rows = nlohmann::ordered_json::array();
    const std::size_t bin_count = spectrum.frequency_hz.size();
    const std::span<const double> power(spectrum.spectrogram.power_by_segment_and_frequency);
    for (std::size_t segment = 0; segment < spectrum.spectrogram.segment_time_seconds.size();
         ++segment) {
        rows.push_back(power.subspan(segment * bin_count, bin_count));
    }
    return rows;
}

nlohmann::ordered_json to_json(const ShaperReport& report) {
    const Spectrum& spectrum = report.spectrum;
    const std::vector<ShaperFit>& fits = report.recommendation.fits;
    nlohmann::ordered_json json{
        {"type", "input_shaper"},
        {"scv", report.fit_options.square_corner_velocity},
        {"max_smoothing", nullptr},
        {"resonance",
         {{"frequency", report.resonance.frequency_hz},
          {"damping_ratio", report.fit_options.damping_ratio},
          {"damping_measured", report.resonance.damping_ratio.has_value()}}},
        {"best", fits[report.recommendation.low_vibration_index].name},
        {"performance", nullptr},
        {"frequency", spectrum.frequency_hz},
        {"psd",
         {{"sum", spectrum.density_sum},
          {"x", spectrum.density_xyz[0]},
          {"y", spectrum.density_xyz[1]},
          {"z", spectrum.density_xyz[2]}}},
        {"peaks", nlohmann::ordered_json::array()},
        {"shapers", nlohmann::ordered_json::array()},
        {"spectrogram",
         {{"time", spectrum.spectrogram.segment_time_seconds},
          {"power", spectrogram_rows(spectrum)}}},
    };
    if (report.fit_options.max_smoothing) {
        json["max_smoothing"] = *report.fit_options.max_smoothing;
    }
    if (report.recommendation.performance_index) {
        json["performance"] = fits[*report.recommendation.performance_index].name;
    }
    for (const std::size_t index : report.peak_indices) {
        json["peaks"].push_back(
            {{"frequency", spectrum.frequency_hz[index]}, {"psd", spectrum.density_sum[index]}});
    }
    for (const ShaperFit& fit : fits) {
        json["shapers"].push_back({{"name", fit.name},
                                   {"frequency", fit.frequency_hz},
                                   {"vibrations", fit.remaining_vibrations_share},
                                   {"smoothing", fit.smoothing},
                                   {"max_accel", fit.max_acceleration},
                                   {"response", fit.passed_share_by_frequency}});
    }
    return json;
}

}

ShaperReport analyze_shaper(const AccelerometerRecording& recording,
                            const ShaperAnalysisSettings& settings) {
    ShaperReport report;
    report.spectrum = compute_welch_spectrum(recording, settings.steps_per_window);
    report.spectrum.normalize_to_frequencies();
    report.resonance = find_resonance_by_half_power_bandwidth(report.spectrum.density_sum,
                                                              report.spectrum.frequency_hz);
    report.fit_options = {
        .damping_ratio = report.resonance.damping_ratio.value_or(kKlipperDefaultDampingRatio),
        .square_corner_velocity = settings.square_corner_velocity,
        .max_smoothing = settings.max_smoothing,
        .max_frequency_hz = settings.max_frequency_hz};
    report.recommendation = recommend_shaper(report.spectrum, report.fit_options);

    report.spectrum.drop_frequencies_above(settings.max_frequency_hz);
    if (report.spectrum.frequency_hz.empty()) {
        throw std::runtime_error("the highest frequency shown is too low");
    }
    for (ShaperFit& fit : report.recommendation.fits) {
        fit.passed_share_by_frequency.resize(report.spectrum.frequency_hz.size());
    }
    const double peak_threshold =
        kPeakDetectionShareOfMaximum * std::ranges::max(report.spectrum.density_sum);
    report.peak_indices = find_peak_indices(report.spectrum.density_sum, peak_threshold);
    return report;
}

std::string describe(const ShaperReport& report) {
    const std::vector<ShaperFit>& fits = report.recommendation.fits;
    const ShaperFit& low_vibration = fits[report.recommendation.low_vibration_index];
    std::string text =
        fmt::format("Main resonance {:.1f} Hz, damping ratio {:.3f}{}\n",
                    report.resonance.frequency_hz, report.fit_options.damping_ratio,
                    report.resonance.damping_ratio ? "" : " (default, not measurable)");
    for (const ShaperFit& fit : fits) {
        text += fmt::format(
            "{:<9} {:6.1f} Hz  vibrations {:5.1f} %  smoothing {:.3f}  max_accel {:.0f}\n",
            fit.name, fit.frequency_hz, fit.remaining_vibrations_share * 100.0, fit.smoothing,
            fit.max_acceleration);
    }
    if (report.recommendation.performance_index) {
        const ShaperFit& performance = fits[*report.recommendation.performance_index];
        text += fmt::format("For performance: {} @ {:.1f} Hz\n", performance.name,
                            performance.frequency_hz);
        text += fmt::format("For low vibrations: {} @ {:.1f} Hz\n", low_vibration.name,
                            low_vibration.frequency_hz);
    } else {
        text += fmt::format("Best shaper: {} @ {:.1f} Hz\n", low_vibration.name,
                            low_vibration.frequency_hz);
    }
    return text;
}

void save_json(const std::filesystem::path& file, const ShaperReport& report) {
    std::ofstream output(file, std::ios::binary);
    output << to_json(report) << '\n';
    output.close();
    if (!output) {
        throw std::runtime_error(fmt::format("cannot write {}", file.string()));
    }
}

}
