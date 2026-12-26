#include "peaks.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace shaketune {
namespace {

std::size_t index_of_maximum(std::span<const double> values) {
    return static_cast<std::size_t>(
        std::distance(values.begin(), std::ranges::max_element(values)));
}

double window_mean(std::span<const double> curve, std::size_t first, std::size_t size) {
    const std::span<const double> window = curve.subspan(first, size);
    return std::accumulate(window.begin(), window.end(), 0.0) / static_cast<double>(size);
}

std::vector<double> smoothed(std::span<const double> curve, std::size_t window) {
    std::vector<double> result(window / 2, window_mean(curve, 0, window));
    for (std::size_t first = 0; first + window <= curve.size(); ++first) {
        result.push_back(window_mean(curve, first, window));
    }
    return result;
}

double interpolated_crossing(std::span<const double> density, std::span<const double> frequency_hz,
                             std::size_t left, double level) {
    const double share = (level - density[left]) / (density[left + 1] - density[left]);
    return frequency_hz[left] + share * (frequency_hz[left + 1] - frequency_hz[left]);
}

std::optional<double> damping_ratio_from_bandwidth(double relative_bandwidth) {
    const double squared = relative_bandwidth * relative_bandwidth;
    const double inner = 1.0 / (4.0 + 4.0 * squared - squared * squared);
    if (inner < 0.0 || std::sqrt(inner) > 0.5) {
        return std::nullopt;
    }
    return std::sqrt(0.5 - std::sqrt(inner));
}

}

Resonance find_resonance_by_half_power_bandwidth(std::span<const double> density,
                                                 std::span<const double> frequency_hz,
                                                 double min_frequency_hz) {
    const std::size_t lowest = static_cast<std::size_t>(std::distance(
        frequency_hz.begin(), std::ranges::lower_bound(frequency_hz, min_frequency_hz)));
    if (lowest == frequency_hz.size()) {
        throw std::runtime_error("the highest frequency shown is too low");
    }
    const std::size_t top = lowest + index_of_maximum(density.subspan(lowest));
    const double half_power = density[top] / std::numbers::sqrt2;
    Resonance resonance{.frequency_hz = frequency_hz[top], .damping_ratio = std::nullopt};

    std::size_t below = top;
    while (below > 0 && density[below] > half_power) {
        --below;
    }
    std::size_t above = top;
    while (above + 1 < density.size() && density[above] > half_power) {
        ++above;
    }
    const bool drops_on_both_sides =
        density[below] <= half_power && density[above] <= half_power && below < above;
    if (!drops_on_both_sides) {
        return resonance;
    }

    const double bandwidth_hz =
        interpolated_crossing(density, frequency_hz, above - 1, half_power) -
        interpolated_crossing(density, frequency_hz, below, half_power);
    resonance.damping_ratio = damping_ratio_from_bandwidth(bandwidth_hz / resonance.frequency_hz);
    return resonance;
}

std::vector<std::size_t> find_peak_indices(std::span<const double> curve, double threshold,
                                           const PeakSearch& search) {
    if (curve.size() < search.smoothing_window) {
        return {};
    }
    const std::vector<double> smooth = smoothed(curve, search.smoothing_window);
    std::vector<std::size_t> peaks;
    for (std::size_t i = 1; i + 1 < smooth.size(); ++i) {
        const bool is_peak =
            smooth[i - 1] < smooth[i] && smooth[i] > smooth[i + 1] && smooth[i] > threshold;
        if (!is_peak) {
            continue;
        }
        const std::size_t first = i > search.vicinity ? i - search.vicinity : 0;
        const std::size_t last = std::min(curve.size(), i + search.vicinity + 1);
        peaks.push_back(first + index_of_maximum(curve.subspan(first, last - first)));
    }
    return peaks;
}

std::vector<std::size_t> find_prominent_peaks(std::span<const double> curve,
                                              double min_prominence) {
    std::vector<std::size_t> peaks;
    for (std::size_t i = 1; i + 1 < curve.size(); ++i) {
        const double height = curve[i];
        if (!(curve[i - 1] < height && height >= curve[i + 1])) {
            continue;
        }
        double valley_before = height;
        for (std::size_t left = i; left-- > 0 && curve[left] < height;) {
            valley_before = std::min(valley_before, curve[left]);
        }
        double valley_after = height;
        for (std::size_t right = i + 1; right < curve.size() && curve[right] <= height; ++right) {
            valley_after = std::min(valley_after, curve[right]);
        }
        if (height - std::max(valley_before, valley_after) >= min_prominence) {
            peaks.push_back(i);
        }
    }
    return peaks;
}

}
