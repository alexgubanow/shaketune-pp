#pragma once
#include <array>
#include <filesystem>
#include <vector>

namespace shaketune {

struct AccelerometerRecording {
    std::vector<double> time_seconds;
    std::array<std::vector<double>, 3> acceleration_xyz;
};

AccelerometerRecording load_klipper_csv(const std::filesystem::path& file);

void save_klipper_csv(const std::filesystem::path& file, const AccelerometerRecording& recording);

}
