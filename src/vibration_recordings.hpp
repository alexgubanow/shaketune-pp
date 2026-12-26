#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <vector>

#include "vibrations_report.hpp"

namespace shaketune {

std::filesystem::path vibration_recording_name(std::size_t motor, double speed);

std::array<std::vector<SpeedVibrations>, 2> load_vibrations(
    const std::filesystem::path& folder, const VibrationsAnalysisSettings& settings);

}
