#include "vibrations_report.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <nlohmann/json.hpp>
#include <numbers>
#include <span>
#include <stdexcept>
#include <utility>

#include "numeric.hpp"

namespace shaketune {
namespace {

constexpr std::size_t kAnglePoints = 720;
constexpr std::size_t kPointsPerMeasuredSpeed = 6;
constexpr std::size_t kAngleSmoothing = 15;
constexpr std::size_t kSpeedSmoothing = 15;
constexpr std::size_t kMotorSmoothing = 20;
constexpr double kBadSpeedShareOfMaximum = 0.05;
constexpr PeakSearch kBadSpeedSearch{
    .smoothing_window = 10, .vicinity = 10, .min_relative_height = 0.04};
constexpr double kSpeedsAroundBadSpeed = 3.0;
constexpr double kQuietSpeedDeviations = 0.7;
constexpr double kQuietAngleDeviations = 1.1;
constexpr double kLowestMotorFrequencyHz = 30.0;

double energy(const SpeedVibrations& vibrations) {
    return area_under(vibrations.frequency_hz, vibrations.density);
}

struct EnergyCurve {
    std::vector<double> speed;
    std::vector<double> energy;

    double at(double wanted_speed) const {
        const std::size_t position = static_cast<std::size_t>(
            std::distance(speed.begin(), std::ranges::lower_bound(speed, wanted_speed)));
        const std::size_t right = std::clamp<std::size_t>(position, 1, speed.size() - 1);
        const double share = (wanted_speed - speed[right - 1]) / (speed[right] - speed[right - 1]);
        return energy[right - 1] + share * (energy[right] - energy[right - 1]);
    }
};

EnergyCurve energy_curve(const std::vector<SpeedVibrations>& measurements) {
    EnergyCurve curve;
    for (const SpeedVibrations& measurement : measurements) {
        curve.speed.push_back(measurement.speed);
        curve.energy.push_back(energy(measurement));
    }
    return curve;
}

std::array<double, 2> motor_speeds(MotorLayout layout, double angle_deg, double speed) {
    const double angle = angle_deg * std::numbers::pi / 180.0;
    const double x = speed * std::cos(angle);
    const double y = speed * std::sin(angle);
    if (layout == MotorLayout::Cartesian) {
        return {std::abs(x), std::abs(y)};
    }
    return {std::abs(x + y) / std::numbers::sqrt2, std::abs(x - y) / std::numbers::sqrt2};
}

std::vector<double> project_to_all_angles(const VibrationsReport& report,
                                          const std::array<EnergyCurve, 2>& curves) {
    std::vector<double> energies;
    energies.reserve(report.angle_deg.size() * report.speed.size());
    for (const double angle : report.angle_deg) {
        for (const double speed : report.speed) {
            const std::array<double, 2> speeds = motor_speeds(report.layout, angle, speed);
            energies.push_back(curves[0].at(speeds[0]) + curves[1].at(speeds[1]));
        }
    }
    return energies;
}

std::vector<double> sum_by_angle(const VibrationsReport& report) {
    const std::vector<double> steps =
        evenly_spaced(0.0, static_cast<double>(report.speed.size() - 1), report.speed.size());
    std::vector<double> sums;
    for (std::size_t angle = 0; angle < report.angle_deg.size(); ++angle) {
        sums.push_back(area_under(steps, energies_at_angle(report, angle)));
    }
    return sums;
}

std::vector<double> smooth_around_circle(const std::vector<double>& values, std::size_t window) {
    std::vector<double> smooth;
    for (std::size_t i = 0; i < values.size(); ++i) {
        double sum = 0.0;
        for (std::size_t offset = 0; offset < window; ++offset) {
            sum += values[(i + values.size() + offset - window / 2) % values.size()];
        }
        smooth.push_back(sum / static_cast<double>(window));
    }
    return smooth;
}

std::vector<double> smooth_with_repeated_ends(const std::vector<double>& values,
                                              std::size_t window) {
    std::vector<double> smooth;
    for (std::size_t i = 0; i < values.size(); ++i) {
        double sum = 0.0;
        for (std::size_t offset = 0; offset < window; ++offset) {
            const std::size_t position = i + offset > window / 2 ? i + offset - window / 2 : 0;
            sum += values[std::min(position, values.size() - 1)];
        }
        smooth.push_back(sum / static_cast<double>(window));
    }
    return smooth;
}

std::vector<double> smooth_with_silence_outside(const std::vector<double>& values,
                                                std::size_t window) {
    std::vector<double> smooth;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::size_t first = i > window / 2 ? i - window / 2 : 0;
        const std::size_t last = std::min(values.size(), i + (window + 1) / 2);
        double sum = 0.0;
        for (std::size_t position = first; position < last; ++position) {
            sum += values[position];
        }
        smooth.push_back(sum / static_cast<double>(window));
    }
    return smooth;
}

EnergyBySpeed summarize_by_speed(const VibrationsReport& report) {
    EnergyBySpeed summary;
    for (std::size_t speed = 0; speed < report.speed.size(); ++speed) {
        std::vector<double> at_all_angles;
        for (std::size_t angle = 0; angle < report.angle_deg.size(); ++angle) {
            at_all_angles.push_back(energies_at_angle(report, angle)[speed]);
        }
        summary.least.push_back(std::ranges::min(at_all_angles));
        summary.most.push_back(std::ranges::max(at_all_angles));
        summary.variance.push_back(variance(at_all_angles));
    }
    const double scale = std::ranges::max(summary.most) / std::ranges::max(summary.variance);
    for (std::size_t speed = 0; speed < report.speed.size(); ++speed) {
        summary.variance[speed] *= scale;
        summary.badness.push_back(summary.most[speed] * summary.variance[speed]);
    }
    for (std::vector<double>* const curve :
         {&summary.least, &summary.most, &summary.variance, &summary.badness}) {
        *curve = smooth_with_repeated_ends(*curve, kSpeedSmoothing);
    }
    return summary;
}

std::vector<QuietRange> find_quiet_ranges(const std::vector<double>& energies, double deviations) {
    const std::ranges::minmax_result<double> extremes = std::ranges::minmax(energies);
    const double threshold = mean(energies) + (extremes.max - extremes.min) / 4.0 -
                             deviations * std::sqrt(variance(energies));
    std::vector<QuietRange> ranges;
    std::size_t first = 0;
    for (std::size_t i = 0; i <= energies.size(); ++i) {
        const bool is_quiet = i < energies.size() && energies[i] < threshold;
        if (is_quiet) {
            continue;
        }
        const std::size_t last = std::min(i, energies.size() - 1);
        if (last > first) {
            const std::span<const double> range(energies.data() + first, last - first);
            ranges.push_back({first, last, 100.0 * mean(range) / extremes.max});
        }
        first = i + 1;
    }
    return ranges;
}

std::vector<QuietRange> keep_away_from(const std::vector<std::size_t>& bad_indices,
                                       std::size_t distance,
                                       const std::vector<QuietRange>& ranges) {
    std::vector<QuietRange> kept;
    for (const QuietRange& range : ranges) {
        std::size_t first = range.first;
        for (const std::size_t bad : bad_indices) {
            if (bad < range.first || bad > range.last) {
                continue;
            }
            const std::size_t last_before = bad > distance ? bad - distance : 0;
            if (first < last_before) {
                kept.push_back({first, last_before, range.energy_percent});
            }
            first = bad + distance + 1;
        }
        if (first < range.last) {
            kept.push_back({first, range.last, range.energy_percent});
        }
    }
    return kept;
}

MotorProfiles profile_motors(const VibrationsReport& report,
                             const std::array<std::vector<SpeedVibrations>, 2>& by_motor) {
    MotorProfiles profiles;
    profiles.frequency_hz = by_motor[0].front().frequency_hz;
    profiles.combined.assign(profiles.frequency_hz.size(), 0.0);
    const std::array<double, 2> angles = motor_angles_deg(report.layout);
    std::array<double, 2> weights{};
    for (std::size_t motor = 0; motor < by_motor.size(); ++motor) {
        std::vector<double> average(profiles.frequency_hz.size(), 0.0);
        for (const SpeedVibrations& measurement : by_motor[motor]) {
            const std::vector<double> density =
                interpolate(measurement.frequency_hz, measurement.density, profiles.frequency_hz);
            for (std::size_t bin = 0; bin < average.size(); ++bin) {
                average[bin] += density[bin] / static_cast<double>(by_motor[motor].size());
            }
        }
        profiles.density_by_motor[motor] = smooth_with_silence_outside(average, kMotorSmoothing);
        weights[motor] =
            std::pow(report.energy_by_angle[index_of_angle(report, angles[motor])] *
                         area_under(profiles.frequency_hz, profiles.density_by_motor[motor]),
                     2);
    }
    for (std::size_t motor = 0; motor < by_motor.size(); ++motor) {
        const double weight = weights[motor] / (weights[0] + weights[1]);
        for (std::size_t bin = 0; bin < profiles.combined.size(); ++bin) {
            profiles.combined[bin] += weight * profiles.density_by_motor[motor][bin];
        }
    }
    profiles.resonance = find_resonance_by_half_power_bandwidth(
        profiles.combined, profiles.frequency_hz, kLowestMotorFrequencyHz);
    const std::size_t loudest = static_cast<std::size_t>(
        std::distance(profiles.combined.begin(), std::ranges::max_element(profiles.combined)));
    profiles.is_loudest_at_low_frequency = profiles.frequency_hz[loudest] < kLowestMotorFrequencyHz;
    return profiles;
}

double compare_quarter_turns(const VibrationsReport& report) {
    const std::size_t quarter = report.angle_deg.size() / 4;
    const std::array<double, 2> angles = motor_angles_deg(report.layout);
    const double points_per_degree = static_cast<double>(report.angle_deg.size()) / 360.0;
    const std::size_t middle =
        static_cast<std::size_t>((angles[0] + angles[1]) / 2.0 * points_per_degree);
    std::vector<double> before;
    std::vector<double> after;
    for (std::size_t step = 0; step < quarter; ++step) {
        const std::size_t before_angle =
            (middle + report.angle_deg.size() - quarter + step) % report.angle_deg.size();
        std::ranges::copy(energies_at_angle(report, before_angle), std::back_inserter(before));
        std::ranges::copy(energies_at_angle(report, middle + step), std::back_inserter(after));
    }
    const double similarity = std::max(correlation(before, after), 0.0);
    return std::min(100.0 * std::pow(similarity, 0.75) + 10.0, 100.0);
}

void require_complete_measurements(const std::array<std::vector<SpeedVibrations>, 2>& by_motor) {
    for (const std::vector<SpeedVibrations>& measurements : by_motor) {
        if (measurements.size() < 2) {
            throw std::runtime_error("each motor needs recordings of at least two speeds");
        }
        if (!std::ranges::is_sorted(measurements, std::ranges::less_equal{},
                                    &SpeedVibrations::speed)) {
            throw std::runtime_error("the recordings must be sorted by speed");
        }
    }
}

}

std::array<double, 2> motor_angles_deg(MotorLayout layout) {
    return layout == MotorLayout::Cartesian ? std::array{0.0, 90.0} : std::array{45.0, 135.0};
}

std::span<const double> energies_at_angle(const VibrationsReport& report, std::size_t angle) {
    return std::span<const double>(report.energy_by_angle_and_speed)
        .subspan(angle * report.speed.size(), report.speed.size());
}

std::size_t index_of_angle(const VibrationsReport& report, double angle_deg) {
    return static_cast<std::size_t>(std::distance(
        report.angle_deg.begin(), std::ranges::lower_bound(report.angle_deg, angle_deg)));
}

SpeedVibrations measure_vibrations(const AccelerometerRecording& recording, double speed,
                                   const VibrationsAnalysisSettings& settings) {
    Spectrum spectrum = compute_welch_spectrum(recording, settings.steps_per_window);
    spectrum.drop_frequencies_above(settings.max_frequency_hz);
    return {.speed = speed,
            .frequency_hz = std::move(spectrum.frequency_hz),
            .density = std::move(spectrum.density_sum)};
}

VibrationsReport analyze_vibrations(const std::array<std::vector<SpeedVibrations>, 2>& by_motor,
                                    MotorLayout layout) {
    require_complete_measurements(by_motor);
    const std::array<EnergyCurve, 2> curves{energy_curve(by_motor[0]), energy_curve(by_motor[1])};
    VibrationsReport report;
    report.layout = layout;
    report.angle_deg = evenly_spaced(0.0, 360.0, kAnglePoints);
    report.speed = evenly_spaced(curves[0].speed.front(), curves[0].speed.back(),
                                 curves[0].speed.size() * kPointsPerMeasuredSpeed);
    report.energy_by_angle_and_speed = project_to_all_angles(report, curves);
    report.energy_by_angle = smooth_around_circle(sum_by_angle(report), kAngleSmoothing);
    report.energy_by_speed = summarize_by_speed(report);
    report.symmetry_percent = compare_quarter_turns(report);

    const std::vector<double>& badness = report.energy_by_speed.badness;
    report.bad_speed_indices = find_peak_indices(
        badness, kBadSpeedShareOfMaximum * std::ranges::max(badness), kBadSpeedSearch);
    const std::size_t kept_distance =
        static_cast<std::size_t>(kSpeedsAroundBadSpeed / (report.speed[1] - report.speed[0]));
    report.quiet_speeds = keep_away_from(report.bad_speed_indices, kept_distance,
                                         find_quiet_ranges(badness, kQuietSpeedDeviations));
    report.quiet_angles = find_quiet_ranges(report.energy_by_angle, kQuietAngleDeviations);
    std::ranges::stable_sort(report.quiet_speeds, {}, &QuietRange::energy_percent);
    std::ranges::stable_sort(report.quiet_angles, {}, &QuietRange::energy_percent);
    report.motors = profile_motors(report, by_motor);
    return report;
}

std::string describe(const VibrationsReport& report) {
    std::string text = fmt::format("Symmetry of the motors {:.1f} %\n", report.symmetry_percent);
    if (report.bad_speed_indices.empty()) {
        text += "No speed stands out with strong vibrations\n";
    }
    for (const std::size_t index : report.bad_speed_indices) {
        text += fmt::format("Speed to avoid: {:.1f} mm/s\n", report.speed[index]);
    }
    for (const QuietRange& range : report.quiet_speeds) {
        text +=
            fmt::format("Quiet speeds: {:.1f} to {:.1f} mm/s ({:.0f} % of the worst)\n",
                        report.speed[range.first], report.speed[range.last], range.energy_percent);
    }
    for (const QuietRange& range : report.quiet_angles) {
        text += fmt::format("Quiet angles: {:.0f} to {:.0f} degrees ({:.0f} % of the worst)\n",
                            report.angle_deg[range.first], report.angle_deg[range.last],
                            range.energy_percent);
    }
    const Resonance& resonance = report.motors.resonance;
    text += fmt::format("Main motor resonance {:.1f} Hz", resonance.frequency_hz);
    text += resonance.damping_ratio
                ? fmt::format(", damping ratio {:.3f}\n", *resonance.damping_ratio)
                : std::string(", damping ratio not measurable\n");
    if (report.motors.is_loudest_at_low_frequency) {
        text += "Low frequencies are the strongest: repeat with less ACCEL or more SIZE\n";
    }
    return text;
}

void save_json(const std::filesystem::path& file, const VibrationsReport& report) {
    const auto to_json = [](const std::vector<QuietRange>& ranges) {
        nlohmann::ordered_json json = nlohmann::ordered_json::array();
        for (const QuietRange& range : ranges) {
            json.push_back({range.first, range.last, range.energy_percent});
        }
        return json;
    };
    nlohmann::ordered_json json{{"type", "vibrations"},
                                {"angle", report.angle_deg},
                                {"speed", report.speed},
                                {"energy", report.energy_by_angle_and_speed},
                                {"energy_by_angle", report.energy_by_angle},
                                {"energy_by_speed",
                                 {{"least", report.energy_by_speed.least},
                                  {"most", report.energy_by_speed.most},
                                  {"variance", report.energy_by_speed.variance},
                                  {"badness", report.energy_by_speed.badness}}},
                                {"bad_speeds", report.bad_speed_indices},
                                {"quiet_speeds", to_json(report.quiet_speeds)},
                                {"quiet_angles", to_json(report.quiet_angles)},
                                {"symmetry", report.symmetry_percent},
                                {"motor_frequency", report.motors.frequency_hz},
                                {"motor_profiles", report.motors.density_by_motor},
                                {"motor_combined", report.motors.combined},
                                {"motor_resonance", report.motors.resonance.frequency_hz},
                                {"motor_damping", nullptr}};
    if (report.motors.resonance.damping_ratio) {
        json["motor_damping"] = *report.motors.resonance.damping_ratio;
    }
    std::ofstream output(file, std::ios::binary);
    output << json << '\n';
    output.close();
    if (!output) {
        throw std::runtime_error(fmt::format("cannot write {}", file.string()));
    }
}

}
