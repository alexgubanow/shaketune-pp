#include "belts_report.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>

#include "peaks.hpp"

namespace shaketune {
namespace {

constexpr std::size_t kProfilePoints = 500;
constexpr double kPeakDetectionShareOfMaximum = 0.1;
constexpr PeakSearch kPeakSearch{.smoothing_window = 20, .vicinity = 15};
constexpr double kLongestPairDistanceHz = 10.0;
constexpr double kOutlierSpreads = 1.5;
constexpr double kIdealPairCount = 2.0;
constexpr double kUnpairedPeakPenalty = 30.0;

std::vector<double> evenly_spaced_frequencies(double max_frequency_hz) {
    std::vector<double> frequencies;
    for (std::size_t point = 0; point < kProfilePoints; ++point) {
        frequencies.push_back(max_frequency_hz * static_cast<double>(point) /
                              static_cast<double>(kProfilePoints - 1));
    }
    return frequencies;
}

std::vector<double> interpolate(std::span<const double> x, std::span<const double> y,
                                std::span<const double> wanted_x) {
    std::vector<double> values;
    for (const double wanted : wanted_x) {
        const std::size_t right =
            static_cast<std::size_t>(std::distance(x.begin(), std::ranges::upper_bound(x, wanted)));
        if (right == 0) {
            values.push_back(y.front());
        } else if (right == x.size()) {
            values.push_back(y.back());
        } else {
            const double share = (wanted - x[right - 1]) / (x[right] - x[right - 1]);
            values.push_back(std::lerp(y[right - 1], y[right], share));
        }
    }
    return values;
}

double quantile(std::vector<double> values, double share) {
    std::ranges::sort(values);
    const double position = share * static_cast<double>(values.size() - 1);
    const std::size_t left = static_cast<std::size_t>(position);
    const std::size_t right = std::min(left + 1, values.size() - 1);
    return std::lerp(values[left], values[right], position - static_cast<double>(left));
}

double correlation(const std::vector<double>& first, const std::vector<double>& second) {
    const double count = static_cast<double>(first.size());
    const double first_mean = std::accumulate(first.begin(), first.end(), 0.0) / count;
    const double second_mean = std::accumulate(second.begin(), second.end(), 0.0) / count;
    double covariance = 0.0;
    double first_variance = 0.0;
    double second_variance = 0.0;
    for (std::size_t i = 0; i < first.size(); ++i) {
        const double first_offset = first[i] - first_mean;
        const double second_offset = second[i] - second_mean;
        covariance += first_offset * second_offset;
        first_variance += first_offset * first_offset;
        second_variance += second_offset * second_offset;
    }
    if (!(first_variance > 0.0 && second_variance > 0.0)) {
        throw std::runtime_error("the recording has no vibrations to analyse");
    }
    return covariance / std::sqrt(first_variance * second_variance);
}

BeltProfile profile_belt(const AccelerometerRecording& recording,
                         std::span<const double> frequency_hz,
                         const BeltsAnalysisSettings& settings) {
    Spectrum spectrum = compute_welch_spectrum(recording, settings.steps_per_window);
    spectrum.drop_frequencies_above(settings.max_frequency_hz);
    if (spectrum.frequency_hz.empty()) {
        throw std::runtime_error("the highest frequency shown is too low");
    }
    BeltProfile profile;
    profile.density = interpolate(spectrum.frequency_hz, spectrum.density_sum, frequency_hz);
    profile.unpaired_peak_indices = find_peak_indices(
        profile.density, kPeakDetectionShareOfMaximum * std::ranges::max(profile.density),
        kPeakSearch);
    return profile;
}

double longest_pair_distance(const BeltsReport& report) {
    std::vector<double> distances;
    for (const std::size_t a : report.belts[0].unpaired_peak_indices) {
        for (const std::size_t b : report.belts[1].unpaired_peak_indices) {
            distances.push_back(std::abs(report.frequency_hz[a] - report.frequency_hz[b]));
        }
    }
    if (distances.empty()) {
        return kLongestPairDistanceHz;
    }
    const double spread = quantile(distances, 0.75) - quantile(distances, 0.25);
    return std::min(quantile(distances, 0.5) + kOutlierSpreads * spread, kLongestPairDistanceHz);
}

double highest_density(const BeltsReport& report) {
    return std::max(std::ranges::max(report.belts[0].density),
                    std::ranges::max(report.belts[1].density));
}

std::optional<PairedPeaks> closest_unpaired_peaks(const BeltsReport& report,
                                                  double longest_distance) {
    constexpr double kDistanceTolerance = 1.0;
    std::optional<PairedPeaks> closest;
    for (const std::size_t a : report.belts[0].unpaired_peak_indices) {
        for (const std::size_t b : report.belts[1].unpaired_peak_indices) {
            const double distance = std::abs(report.frequency_hz[a] - report.frequency_hz[b]);
            const double limit =
                closest ? closest->frequency_difference_hz : longest_distance + kDistanceTolerance;
            if (distance < limit) {
                closest = PairedPeaks{
                    .index_by_belt = {a, b},
                    .frequency_difference_hz = distance,
                    .height_difference_share =
                        std::abs(report.belts[0].density[a] - report.belts[1].density[b]) /
                        highest_density(report)};
            }
        }
    }
    return closest;
}

void pair_peaks(BeltsReport& report) {
    const double longest_distance = longest_pair_distance(report);
    while (const std::optional<PairedPeaks> pair =
               closest_unpaired_peaks(report, longest_distance)) {
        for (std::size_t belt = 0; belt < report.belts.size(); ++belt) {
            std::erase(report.belts[belt].unpaired_peak_indices, pair->index_by_belt[belt]);
        }
        report.paired_peaks.push_back(*pair);
    }
}

double estimate_health(const BeltsReport& report) {
    double health = report.similarity_percent;
    const double pair_count = static_cast<double>(report.paired_peaks.size());
    if (pair_count > kIdealPairCount) {
        health *= kIdealPairCount / pair_count;
    }
    const double highest = highest_density(report);
    for (const BeltProfile& belt : report.belts) {
        for (const std::size_t peak : belt.unpaired_peak_indices) {
            health -= belt.density[peak] / highest * kUnpairedPeakPenalty;
        }
    }
    return std::clamp(health, 0.0, 100.0);
}

}

BeltsReport compare_belts(const AccelerometerRecording& belt_a,
                          const AccelerometerRecording& belt_b,
                          const BeltsAnalysisSettings& settings) {
    BeltsReport report;
    report.frequency_hz = evenly_spaced_frequencies(settings.max_frequency_hz);
    report.belts = {profile_belt(belt_a, report.frequency_hz, settings),
                    profile_belt(belt_b, report.frequency_hz, settings)};
    pair_peaks(report);
    report.similarity_percent = std::clamp(
        100.0 * correlation(report.belts[0].density, report.belts[1].density), 0.0, 100.0);
    report.health_percent = estimate_health(report);
    return report;
}

std::string describe_health(double health_percent) {
    if (health_percent > 70.0) {
        return "excellent mechanical health";
    }
    if (health_percent > 55.0) {
        return "good mechanical health";
    }
    if (health_percent > 45.0) {
        return "acceptable mechanical health";
    }
    if (health_percent > 30.0) {
        return "potential signs of a mechanical issue";
    }
    if (health_percent > 15.0) {
        return "likely a mechanical issue";
    }
    return "mechanical issue detected";
}

std::string describe(const BeltsReport& report) {
    std::string text = fmt::format("Similarity {:.1f} %, {}\n", report.similarity_percent,
                                   describe_health(report.health_percent));
    for (const PairedPeaks& pair : report.paired_peaks) {
        text += fmt::format(
            "Peak at {:.1f} Hz on belt A, {:.1f} Hz on belt B: {:.1f} Hz apart, "
            "height differs by {:.0f} %\n",
            report.frequency_hz[pair.index_by_belt[0]], report.frequency_hz[pair.index_by_belt[1]],
            pair.frequency_difference_hz, pair.height_difference_share * 100.0);
    }
    for (std::size_t belt = 0; belt < report.belts.size(); ++belt) {
        for (const std::size_t peak : report.belts[belt].unpaired_peak_indices) {
            text += fmt::format("Peak at {:.1f} Hz only on belt {}\n", report.frequency_hz[peak],
                                "AB"[belt]);
        }
    }
    return text;
}

void save_json(const std::filesystem::path& file, const BeltsReport& report) {
    nlohmann::ordered_json json{{"type", "belts"},
                                {"similarity", report.similarity_percent},
                                {"health", report.health_percent},
                                {"frequency", report.frequency_hz},
                                {"psd_a", report.belts[0].density},
                                {"psd_b", report.belts[1].density},
                                {"pairs", nlohmann::ordered_json::array()},
                                {"unpaired_a", report.belts[0].unpaired_peak_indices},
                                {"unpaired_b", report.belts[1].unpaired_peak_indices}};
    for (const PairedPeaks& pair : report.paired_peaks) {
        json["pairs"].push_back(pair.index_by_belt);
    }
    std::ofstream output(file, std::ios::binary);
    output << json << '\n';
    output.close();
    if (!output) {
        throw std::runtime_error(fmt::format("cannot write {}", file.string()));
    }
}

}
