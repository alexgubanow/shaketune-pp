#pragma once
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "peaks.hpp"
#include "recording.hpp"
#include "shaper.hpp"
#include "spectrum.hpp"

namespace shaketune {

struct ShaperAnalysisSettings {
    double square_corner_velocity = 5.0;
    std::optional<double> max_smoothing;
    double max_frequency_hz = 200.0;
    std::size_t steps_per_window = kWindowStepsPerWindow;
};

struct ShaperReport {
    Spectrum spectrum;
    Resonance resonance;
    std::vector<std::size_t> peak_indices;
    ShaperFitOptions fit_options;
    ShaperRecommendation recommendation;
};

ShaperReport analyze_shaper(const AccelerometerRecording& recording,
                            const ShaperAnalysisSettings& settings);

std::string describe(const ShaperReport& report);

void save_json(const std::filesystem::path& file, const ShaperReport& report);

}
