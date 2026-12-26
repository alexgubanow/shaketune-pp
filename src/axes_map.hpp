#pragma once
#include <array>
#include <span>
#include <string>

#include "recording.hpp"

namespace shaketune {

struct SignedAxis {
    std::size_t axis = 0;
    double sign = 1.0;
    bool operator==(const SignedAxis&) const = default;
};

struct AxesMap {
    std::array<SignedAxis, 3> source_by_axis{{{0}, {1}, {2}}};
    bool operator==(const AxesMap&) const = default;
};

struct BackAndForthMove {
    double length_mm = 0.0;
    double speed = 0.0;
    double acceleration = 0.0;

    double duration_seconds() const;
    double acceleration_at(double seconds) const;
};

struct AxesMapRecordings {
    AccelerometerRecording standstill;
    AccelerometerRecording along_x;
    AccelerometerRecording along_y;
};

struct AxesMapReport {
    AxesMap map;
    std::array<double, 3> tilt_deg{};
    std::array<bool, 3> is_measured{};
    double gravity = 0.0;
};

AxesMap parse_axes_map(std::span<const std::string> names);

std::string to_config_text(const AxesMap& map);

AxesMapReport find_axes_map(const AxesMapRecordings& recordings, const BackAndForthMove& move,
                            const AxesMap& configured);

}
