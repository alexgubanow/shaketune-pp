#include "axes_map.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "numeric.hpp"

namespace shaketune {
namespace {

constexpr std::string_view kAxisNames = "xyz";
constexpr double kSmallestShareOfPlannedMotion = 0.5;
constexpr double kStandardGravity = 9806.65;
constexpr double kGravityTolerance = 0.25;
constexpr double kLargestTiltDeg = 30.0;

struct Vector {
    std::array<double, 3> xyz{};

    double length() const {
        return std::hypot(xyz[0], xyz[1], xyz[2]);
    }

    Vector unit() const {
        return {{xyz[0] / length(), xyz[1] / length(), xyz[2] / length()}};
    }
};

double dot(const Vector& a, const Vector& b) {
    return a.xyz[0] * b.xyz[0] + a.xyz[1] * b.xyz[1] + a.xyz[2] * b.xyz[2];
}

Vector cross(const Vector& a, const Vector& b) {
    return {{a.xyz[1] * b.xyz[2] - a.xyz[2] * b.xyz[1], a.xyz[2] * b.xyz[0] - a.xyz[0] * b.xyz[2],
             a.xyz[0] * b.xyz[1] - a.xyz[1] * b.xyz[0]}};
}

Vector average(const AccelerometerRecording& recording) {
    Vector result;
    for (std::size_t axis = 0; axis < result.xyz.size(); ++axis) {
        result.xyz[axis] = mean(recording.acceleration_xyz[axis]);
    }
    return result;
}

Vector response_to(const AccelerometerRecording& recording, const BackAndForthMove& move,
                   const Vector& gravity) {
    Vector sum;
    double planned_square_sum = 0.0;
    for (std::size_t sample = 0; sample < recording.time_seconds.size(); ++sample) {
        const double planned =
            move.acceleration_at(recording.time_seconds[sample] - recording.time_seconds.front());
        planned_square_sum += planned * planned;
        for (std::size_t axis = 0; axis < sum.xyz.size(); ++axis) {
            sum.xyz[axis] +=
                planned * (recording.acceleration_xyz[axis][sample] - gravity.xyz[axis]);
        }
    }
    if (planned_square_sum == 0.0) {
        throw std::runtime_error("the accelerometer sent no samples during the movement");
    }
    for (double& value : sum.xyz) {
        value /= planned_square_sum;
    }
    return sum;
}

Vector as_the_sensor_sees_it(const Vector& mapped, const AxesMap& configured) {
    Vector raw;
    for (std::size_t axis = 0; axis < mapped.xyz.size(); ++axis) {
        const SignedAxis& source = configured.source_by_axis[axis];
        raw.xyz[source.axis] = source.sign * mapped.xyz[axis];
    }
    return raw;
}

SignedAxis nearest_axis(const Vector& direction) {
    const std::size_t axis = static_cast<std::size_t>(std::distance(
        direction.xyz.begin(),
        std::ranges::max_element(direction.xyz, {}, [](double value) { return std::abs(value); })));
    return {axis, direction.xyz[axis] < 0.0 ? -1.0 : 1.0};
}

double angle_between_deg(const Vector& direction, const SignedAxis& axis) {
    const double cosine = direction.xyz[axis.axis] * axis.sign / direction.length();
    return std::acos(std::clamp(cosine, -1.0, 1.0)) * 180.0 / std::numbers::pi;
}

}

double BackAndForthMove::duration_seconds() const {
    return 2.0 * (length_mm / speed + speed / acceleration);
}

double BackAndForthMove::acceleration_at(double seconds) const {
    const double one_way = duration_seconds() / 2.0;
    const double ramp = speed / acceleration;
    if (seconds < 0.0 || seconds >= 2.0 * one_way) {
        return 0.0;
    }
    const bool is_way_back = seconds >= one_way;
    const double since_start = is_way_back ? seconds - one_way : seconds;
    const double forward = is_way_back ? -acceleration : acceleration;
    if (since_start < ramp) {
        return forward;
    }
    return since_start >= one_way - ramp ? -forward : 0.0;
}

AxesMap parse_axes_map(std::span<const std::string> names) {
    AxesMap map;
    if (names.size() != map.source_by_axis.size()) {
        throw std::runtime_error("axes_map must have three axes");
    }
    for (std::size_t axis = 0; axis < names.size(); ++axis) {
        const std::size_t first = names[axis].find_first_not_of(" ");
        const bool is_negative = first != std::string::npos && names[axis][first] == '-';
        const std::size_t letter = names[axis].find_first_of(kAxisNames);
        if (letter == std::string::npos) {
            throw std::runtime_error(fmt::format("unknown axis in axes_map: {}", names[axis]));
        }
        map.source_by_axis[axis] = {kAxisNames.find(names[axis][letter]), is_negative ? -1.0 : 1.0};
    }
    return map;
}

std::string to_config_text(const AxesMap& map) {
    std::string text;
    for (const SignedAxis& source : map.source_by_axis) {
        text += fmt::format("{}{}{}", text.empty() ? "" : ", ", source.sign < 0.0 ? "-" : "",
                            kAxisNames[source.axis]);
    }
    return text;
}

AxesMapReport find_axes_map(const AxesMapRecordings& recordings, const BackAndForthMove& move,
                            const AxesMap& configured) {
    const Vector gravity = average(recordings.standstill);
    AxesMapReport report;
    report.gravity = gravity.length();
    if (std::abs(report.gravity - kStandardGravity) > kGravityTolerance * kStandardGravity) {
        throw std::runtime_error(
            fmt::format("the accelerometer measures a gravity of {:.1f} m/s^2 instead of 9.8, it "
                        "may be broken or badly connected",
                        report.gravity / 1000.0));
    }
    std::array<Vector, 3> directions{response_to(recordings.along_x, move, gravity),
                                     response_to(recordings.along_y, move, gravity),
                                     gravity.unit()};
    std::ranges::transform(directions, report.is_measured.begin(), [](const Vector& direction) {
        return direction.length() > kSmallestShareOfPlannedMotion;
    });
    if (!report.is_measured[0] && !report.is_measured[1]) {
        throw std::runtime_error("the accelerometer did not feel the movements along X and Y");
    }
    if (!report.is_measured[0]) {
        directions[0] = cross(directions[1], directions[2]);
    }
    if (!report.is_measured[1]) {
        directions[1] = cross(directions[2], directions[0]);
    }

    std::array<bool, 3> is_taken{};
    for (std::size_t axis = 0; axis < directions.size(); ++axis) {
        const Vector raw = as_the_sensor_sees_it(directions[axis], configured);
        const SignedAxis source = nearest_axis(raw);
        report.map.source_by_axis[axis] = source;
        report.tilt_deg[axis] = angle_between_deg(raw, source);
        if (is_taken[source.axis] || report.tilt_deg[axis] > kLargestTiltDeg) {
            throw std::runtime_error(
                fmt::format("no axes_map fits: axis {} of the printer is {:.0f} degrees away from "
                            "the nearest axis of the accelerometer",
                            kAxisNames[axis], report.tilt_deg[axis]));
        }
        is_taken[source.axis] = true;
    }
    if (dot(cross(directions[0], directions[1]), directions[2]) < 0.0) {
        throw std::runtime_error(
            "the movements and the gravity do not fit together. Check that X and Y move to the "
            "right and to the back when their positions grow");
    }
    return report;
}

}
