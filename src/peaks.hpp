#pragma once
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace shaketune {

struct Resonance {
    double frequency_hz = 0.0;
    std::optional<double> damping_ratio;
};

Resonance find_resonance_by_half_power_bandwidth(std::span<const double> density,
                                                 std::span<const double> frequency_hz,
                                                 double min_frequency_hz = 0.0);

struct PeakSearch {
    std::size_t smoothing_window = 5;
    std::size_t vicinity = 3;
    double min_relative_height = 0.0;
};

std::vector<std::size_t> find_peak_indices(std::span<const double> curve, double threshold,
                                           const PeakSearch& search = {});

}
