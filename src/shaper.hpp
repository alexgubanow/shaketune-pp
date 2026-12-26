#pragma once
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "spectrum.hpp"

namespace shaketune {

inline constexpr double kKlipperDefaultDampingRatio = 0.1;

struct ShaperFit {
    std::string_view name;
    double frequency_hz = 0.0;
    double remaining_vibrations_share = 0.0;
    double smoothing = 0.0;
    double score = 0.0;
    double max_acceleration = 0.0;
    std::vector<double> passed_share_by_frequency;
};

struct ShaperFitOptions {
    double damping_ratio = kKlipperDefaultDampingRatio;
    double square_corner_velocity = 5.0;
    std::optional<double> max_smoothing;
    double max_frequency_hz = 200.0;
};

struct ShaperRecommendation {
    std::vector<ShaperFit> fits;
    std::size_t low_vibration_index = 0;
    std::optional<std::size_t> performance_index;
};

ShaperRecommendation recommend_shaper(const Spectrum& normalized_spectrum,
                                      const ShaperFitOptions& options);

}
