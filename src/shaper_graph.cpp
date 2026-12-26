#include "shaper_graph.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <cplotplot/cplotplot.hpp>
#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace shaketune {
namespace {

constexpr std::uint32_t kRelaxedZoneGreen = 0x2CA02C;
constexpr std::uint32_t kWarningZoneOrange = 0xFF9F1C;
constexpr std::uint32_t kPeakLineCyan = 0x00E5FF;
constexpr double kRelaxedZoneShareOfMaximum = 0.05;
constexpr double kWarningZoneShareOfMaximum = 0.12;
constexpr double kDarkestSpectrogramShare = 0.05;

std::string upper_case(std::string_view text) {
    std::string result;
    std::ranges::transform(text, std::back_inserter(result), [](unsigned char letter) {
        return static_cast<char>(std::toupper(letter));
    });
    return result;
}

double value_at_share_of_sorted(std::vector<double> values, double share) {
    const std::ptrdiff_t position =
        static_cast<std::ptrdiff_t>(share * static_cast<double>(values.size() - 1));
    const std::vector<double>::iterator target = values.begin() + position;
    std::ranges::nth_element(values, target);
    return *target;
}

void draw_frequency_profile(cplotplot::Axes& axes, const ShaperReport& report) {
    const Spectrum& spectrum = report.spectrum;
    const ShaperFit& best = report.recommendation.fits[report.recommendation.low_vibration_index];
    const double maximum = std::ranges::max(spectrum.density_sum);
    const double relaxed_limit = kRelaxedZoneShareOfMaximum * maximum;
    const double warning_limit = kWarningZoneShareOfMaximum * maximum;

    std::vector<double> shaped_density;
    std::ranges::transform(
        spectrum.density_sum, best.passed_share_by_frequency, std::back_inserter(shaped_density),
        [](double density, double passed_share) { return density * passed_share; });
    std::vector<double> peak_frequencies;
    std::vector<double> peak_densities;
    for (const std::size_t index : report.peak_indices) {
        peak_frequencies.push_back(spectrum.frequency_hz[index]);
        peak_densities.push_back(spectrum.density_sum[index]);
    }

    axes.axhspan(0.0, relaxed_limit, {.color = cplotplot::rgb(kRelaxedZoneGreen), .opacity = 0.18});
    axes.axhspan(relaxed_limit, warning_limit,
                 {.color = cplotplot::rgb(kWarningZoneOrange), .opacity = 0.18});
    axes.plot(spectrum.frequency_hz, spectrum.density_xyz[0], {.label = "X", .line_width_pt = 1.0});
    axes.plot(spectrum.frequency_hz, spectrum.density_xyz[1], {.label = "Y", .line_width_pt = 1.0});
    axes.plot(spectrum.frequency_hz, spectrum.density_xyz[2], {.label = "Z", .line_width_pt = 1.0});
    axes.plot(spectrum.frequency_hz, spectrum.density_sum,
              {.label = "X+Y+Z", .line_width_pt = 1.8});
    axes.plot(spectrum.frequency_hz, shaped_density,
              {.label = fmt::format("with {}", upper_case(best.name)), .line_width_pt = 1.8});
    if (!peak_frequencies.empty()) {
        axes.scatter(peak_frequencies, peak_densities,
                     {.label = "Peaks", .marker = cplotplot::Marker::Cross, .marker_size_pt = 7.0});
    }
    axes.set_title(fmt::format("Frequency profile (ω₀ = {:.1f} Hz, ζ = {:.3f})",
                               report.resonance.frequency_hz, report.fit_options.damping_ratio));
    axes.set_ylabel("Power spectral density");
    axes.set_ylim(0.0, 1.08 * maximum);
    axes.legend();
}

void draw_vibrations_left_by_each_shaper(cplotplot::Axes& axes, const ShaperReport& report) {
    constexpr double kTopWithRoomForLegend = 125.0;
    for (std::size_t index = 0; index < report.recommendation.fits.size(); ++index) {
        const ShaperFit& fit = report.recommendation.fits[index];
        const bool is_best = index == report.recommendation.low_vibration_index;
        std::vector<double> percent;
        std::ranges::transform(fit.passed_share_by_frequency, std::back_inserter(percent),
                               [](double share) { return share * 100.0; });
        axes.plot(report.spectrum.frequency_hz, percent,
                  {.label = upper_case(fit.name),
                   .line_width_pt = is_best ? 2.2 : 1.2,
                   .dash = is_best ? cplotplot::Dash::solid() : cplotplot::Dash::dashed()});
    }
    axes.set_title("Vibrations left by each shaper");
    axes.set_ylabel("Remaining (%)");
    axes.set_ylim(0.0, kTopWithRoomForLegend);
    axes.set_yticks({0.0, 25.0, 50.0, 75.0, 100.0});
    axes.legend({.loc = cplotplot::Loc::UpperCenter, .columns = 5});
}

void draw_spectrogram(cplotplot::Axes& axes, const ShaperReport& report) {
    const Spectrum& spectrum = report.spectrum;
    const std::vector<double>& power = spectrum.spectrogram.power_by_segment_and_frequency;
    const double darkest = value_at_share_of_sorted(power, kDarkestSpectrogramShare);
    axes.pcolormesh(spectrum.frequency_hz, spectrum.spectrogram.segment_time_seconds, power,
                    {.cmap = cplotplot::Colormap::Inferno,
                     .scale = {.vmin = darkest, .scaling = cplotplot::Scaling::Log}});
    for (const std::size_t index : report.peak_indices) {
        const double frequency = spectrum.frequency_hz[index];
        axes.axvline(frequency, {.color = cplotplot::rgb(kPeakLineCyan),
                                 .line_width_pt = 0.8,
                                 .dash = cplotplot::Dash::dotted(),
                                 .text = fmt::format("{:.1f} Hz", frequency)});
    }
    axes.set_title("Spectrogram");
    axes.set_xlabel("Frequency (Hz)");
    axes.set_ylabel("Time (s)");
}

cplotplot::Readout recommendation_readout(std::string purpose, const ShaperFit& fit) {
    return {.name = std::move(purpose),
            .value = fmt::format("{} @ {:.1f} Hz", upper_case(fit.name), fit.frequency_hz)};
}

std::vector<cplotplot::Readout> result_readouts(const ShaperRecommendation& recommendation) {
    std::vector<cplotplot::Readout> readouts;
    const ShaperFit& low_vibration = recommendation.fits[recommendation.low_vibration_index];
    if (recommendation.performance_index) {
        readouts.push_back(recommendation_readout(
            "For performance", recommendation.fits[*recommendation.performance_index]));
        readouts.push_back(recommendation_readout("For low vibrations", low_vibration));
    } else {
        readouts.push_back(recommendation_readout("Best shaper", low_vibration));
    }
    for (const ShaperFit& fit : recommendation.fits) {
        readouts.push_back(
            {.name = fmt::format("{}: {:.1f} % vibrations, smoothing {:.3f}", upper_case(fit.name),
                                 fit.remaining_vibrations_share * 100.0, fit.smoothing),
             .value =
                 fmt::format("{:.1f} Hz, {:.0f} mm/s²", fit.frequency_hz, fit.max_acceleration)});
    }
    return readouts;
}

}

void save_shaper_graph(const std::filesystem::path& png_svg_or_pdf_file, const ShaperReport& report,
                       const std::string& title, GraphTheme theme) {
    cplotplot::Figure figure({.width_mm = 270.0,
                              .height_mm = 230.0,
                              .theme = theme == GraphTheme::Light ? cplotplot::themes::light()
                                                                  : cplotplot::themes::dark()});
    figure.gridspec(3, 2, {.width_ratios = {2.6, 1.0}, .height_ratios = {3.0, 1.6, 2.4}});
    cplotplot::Axes& spectrogram = figure.subplot({.row = 2});
    cplotplot::Axes& frequency_profile = figure.subplot({.row = 0}, {.share_x = &spectrogram});
    cplotplot::Axes& remaining_vibrations = figure.subplot({.row = 1}, {.share_x = &spectrogram});
    draw_frequency_profile(frequency_profile, report);
    draw_vibrations_left_by_each_shaper(remaining_vibrations, report);
    draw_spectrogram(spectrogram, report);
    figure.readout({.row = 0, .column = 1, .row_span = 2}, result_readouts(report.recommendation));
    figure.suptitle(title);
    const cplotplot::Expected<void> saved = figure.save(png_svg_or_pdf_file, {.dpi = 200.0});
    if (!saved) {
        throw std::runtime_error(
            fmt::format("cannot draw {}: {}", png_svg_or_pdf_file.string(), saved.error().message));
    }
}

}
