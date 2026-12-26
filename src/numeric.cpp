#include "numeric.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace shaketune {

std::vector<double> evenly_spaced(double first, double last, std::size_t count) {
    std::vector<double> values;
    for (std::size_t i = 0; i < count; ++i) {
        values.push_back(first +
                         (last - first) * static_cast<double>(i) / static_cast<double>(count - 1));
    }
    return values;
}

std::vector<double> interpolate(std::span<const double> x, std::span<const double> y,
                                std::span<const double> wanted_x) {
    std::vector<double> values;
    for (const double wanted : wanted_x) {
        const std::size_t right =
            static_cast<std::size_t>(std::distance(x.begin(), std::ranges::upper_bound(x, wanted)));
        if (right == 0) {
            values.push_back(y.front());
        } else if (right == x.size()) {
            values.push_back(y.back());
        } else {
            const double share = (wanted - x[right - 1]) / (x[right] - x[right - 1]);
            values.push_back(std::lerp(y[right - 1], y[right], share));
        }
    }
    return values;
}

double area_under(std::span<const double> x, std::span<const double> y) {
    double area = 0.0;
    for (std::size_t i = 1; i < x.size(); ++i) {
        area += (x[i] - x[i - 1]) * (y[i] + y[i - 1]) / 2.0;
    }
    return area;
}

double mean(std::span<const double> values) {
    return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
}

double variance(std::span<const double> values) {
    const double average = mean(values);
    double sum = 0.0;
    for (const double value : values) {
        sum += (value - average) * (value - average);
    }
    return sum / static_cast<double>(values.size());
}

double correlation(std::span<const double> first, std::span<const double> second) {
    const double first_mean = mean(first);
    const double second_mean = mean(second);
    double covariance = 0.0;
    double first_spread = 0.0;
    double second_spread = 0.0;
    for (std::size_t i = 0; i < first.size(); ++i) {
        const double first_offset = first[i] - first_mean;
        const double second_offset = second[i] - second_mean;
        covariance += first_offset * second_offset;
        first_spread += first_offset * first_offset;
        second_spread += second_offset * second_offset;
    }
    if (!(first_spread > 0.0 && second_spread > 0.0)) {
        throw std::runtime_error("the recording has no vibrations to analyse");
    }
    return covariance / std::sqrt(first_spread * second_spread);
}

}
