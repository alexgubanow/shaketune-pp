#pragma once
#include <array>
#include <span>
#include <string>
#include <vector>

#include "vibration_sweep.hpp"

namespace shaketune {

struct GcodeChunk {
    std::string script;
    double duration_seconds = 0.0;
    double frequency_hz = 0.0;
};

struct GcodeMotion {
    std::vector<GcodeChunk> chunks;
    double duration_seconds = 0.0;
    double max_speed = 0.0;
    double max_acceleration = 0.0;
};

GcodeMotion translate_to_gcode(std::span<const AccelerationPhase> phases,
                               const std::array<double, 3>& direction_xyz,
                               double stopping_acceleration);

}
