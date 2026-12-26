#pragma once
#include <cstddef>
#include <vector>

#include "recording.hpp"
#include "spectrum.hpp"

namespace shaketune {

struct StaticFrequencyAnalysisSettings {
    double max_frequency_hz = 200.0;
    std::size_t steps_per_window = kWindowStepsPerWindow;
};

struct StaticFrequencyReport {
    std::vector<double> frequency_hz;
    Spectrogram spectrogram;
    std::vector<double> energy_by_segment;
};

StaticFrequencyReport analyze_static_frequency(const AccelerometerRecording& recording,
                                               const StaticFrequencyAnalysisSettings& settings);

}
