#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "recording.hpp"
#include "spectrum.hpp"

namespace shaketune {

struct BeltsAnalysisSettings {
    double max_frequency_hz = 200.0;
    std::size_t steps_per_window = kWindowStepsPerWindow;
};

struct BeltProfile {
    std::vector<double> density;
    std::vector<std::size_t> unpaired_peak_indices;
};

struct PairedPeaks {
    std::array<std::size_t, 2> index_by_belt{};
    double frequency_difference_hz = 0.0;
    double height_difference_share = 0.0;
};

struct BeltsReport {
    std::vector<double> frequency_hz;
    std::array<BeltProfile, 2> belts;
    std::vector<PairedPeaks> paired_peaks;
    double similarity_percent = 0.0;
    double health_percent = 0.0;
};

BeltsReport compare_belts(const AccelerometerRecording& belt_a,
                          const AccelerometerRecording& belt_b,
                          const BeltsAnalysisSettings& settings);

std::string describe_health(double health_percent);

std::string describe(const BeltsReport& report);

void save_json(const std::filesystem::path& file, const BeltsReport& report);

}
