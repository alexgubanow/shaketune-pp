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
constexpr double kQuietShareOfRange = 0.25;
constexpr double kShortestQuietRange = 3.0;
constexpr double kSameSpeedDistance = 3.0;
constexpr double kLoudSpeedProminenceShare = 0.1;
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
        std::vector<double> at_main_directions;
        for (const MainDirection& direction : main_directions(report.layout)) {
            at_main_directions.push_back(energies_in_direction(report, direction)[speed]);
        }
        summary.least.push_back(std::ranges::min(at_all_angles));
        summary.most.push_back(std::ranges::max(at_all_angles));
        summary.loudest_main_direction.push_back(std::ranges::max(at_main_directions));
    }
    summary.least = smooth_with_repeated_ends(summary.least, kSpeedSmoothing);
    summary.most = smooth_with_repeated_ends(summary.most, kSpeedSmoothing);
    const std::ranges::minmax_result<double> extremes =
        std::ranges::minmax(summary.loudest_main_direction);
    summary.quiet_limit = std::lerp(extremes.min, extremes.max, kQuietShareOfRange);
    return summary;
}

std::vector<LoudSpeed> find_loud_speeds(const VibrationsReport& report) {
    const double min_prominence =
        kLoudSpeedProminenceShare * std::ranges::max(report.energy_by_speed.loudest_main_direction);
    std::vector<LoudSpeed> found;
    for (const MainDirection& direction : main_directions(report.layout)) {
        const std::span<const double> energies = energies_in_direction(report, direction);
        for (const std::size_t peak : find_prominent_peaks(energies, min_prominence)) {
            if (energies[peak] < report.energy_by_speed.quiet_limit) {
                continue;
            }
            found.push_back({peak, energies[peak], direction.name});
        }
    }
    std::ranges::stable_sort(found, {}, &LoudSpeed::index);
    std::vector<LoudSpeed> merged;
    for (const LoudSpeed& loud : found) {
        const bool is_same_speed =
            !merged.empty() &&
            report.speed[loud.index] - report.speed[merged.back().index] < kSameSpeedDistance;
        if (!is_same_speed) {
            merged.push_back(loud);
            continue;
        }
        LoudSpeed& previous = merged.back();
        previous.directions += ", " + loud.directions;
        if (loud.energy > previous.energy) {
            previous.index = loud.index;
            previous.energy = loud.energy;
        }
    }
    return merged;
}

std::vector<QuietRange> find_quiet_speeds(const VibrationsReport& report) {
    const std::vector<double>& energies = report.energy_by_speed.loudest_main_direction;
    const double worst = std::ranges::max(energies);
    std::vector<QuietRange> ranges;
    std::size_t first = 0;
    for (std::size_t i = 0; i <= energies.size(); ++i) {
        if (i < energies.size() && energies[i] < report.energy_by_speed.quiet_limit) {
            continue;
        }
        if (i > first && report.speed[i - 1] - report.speed[first] >= kShortestQuietRange) {
            const std::span<const double> range = std::span(energies).subspan(first, i - first);
            ranges.push_back({first, i - 1, 100.0 * mean(range) / worst});
        }
        first = i + 1;
    }
    return ranges;
}

std::vector<QuietRange> find_quiet_angles(const std::vector<double>& energies) {
    const std::ranges::minmax_result<double> extremes = std::ranges::minmax(energies);
    const double threshold = mean(energies) + (extremes.max - extremes.min) / 4.0 -
                             kQuietAngleDeviations * std::sqrt(variance(energies));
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

std::vector<MainDirection> main_directions(MotorLayout layout) {
    if (layout == MotorLayout::Cartesian) {
        return {{0.0, "X"}, {90.0, "Y"}, {45.0, "the diagonals"}};
    }
    return {{0.0, "X and Y"}, {45.0, "45°"}, {135.0, "135°"}};
}

std::span<const double> energies_in_direction(const VibrationsReport& report,
                                              const MainDirection& direction) {
    return energies_at_angle(report, index_of_angle(report, direction.angle_deg));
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

    report.loud_speeds = find_loud_speeds(report);
    report.quiet_speeds = find_quiet_speeds(report);
    report.quiet_angles = find_quiet_angles(report.energy_by_angle);
    std::ranges::stable_sort(report.quiet_angles, {}, &QuietRange::energy_percent);
    report.motors = profile_motors(report, by_motor);
    return report;
}

std::string describe(const VibrationsReport& report) {
    std::string text = fmt::format("Symmetry of the motors {:.1f} %\n", report.symmetry_percent);
    if (report.loud_speeds.empty()) {
        text += "No speed stands out with strong vibrations\n";
    }
    for (const LoudSpeed& loud : report.loud_speeds) {
        text += fmt::format("Speed to avoid: {:.0f} mm/s along {}\n", report.speed[loud.index],
                            loud.directions);
    }
    for (const QuietRange& range : report.quiet_speeds) {
        text += fmt::format(
            "Quiet speeds along X, Y and the diagonals: {:.0f} to {:.0f} mm/s "
            "({:.0f} % of the worst)\n",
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
    nlohmann::ordered_json loud_speeds = nlohmann::ordered_json::array();
    for (const LoudSpeed& loud : report.loud_speeds) {
        loud_speeds.push_back({{"speed", report.speed[loud.index]},
                               {"directions", loud.directions},
                               {"energy", loud.energy}});
    }
    nlohmann::ordered_json json{
        {"type", "vibrations"},
        {"angle", report.angle_deg},
        {"speed", report.speed},
        {"energy", report.energy_by_angle_and_speed},
        {"energy_by_angle", report.energy_by_angle},
        {"energy_by_speed",
         {{"least", report.energy_by_speed.least},
          {"most", report.energy_by_speed.most},
          {"loudest_main_direction", report.energy_by_speed.loudest_main_direction}}},
        {"loud_speeds", loud_speeds},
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
