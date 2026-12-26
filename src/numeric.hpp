#pragma once
#include <cstddef>
#include <span>
#include <vector>

namespace shaketune {

std::vector<double> evenly_spaced(double first, double last, std::size_t count);

std::vector<double> interpolate(std::span<const double> x, std::span<const double> y,
                                std::span<const double> wanted_x);

double area_under(std::span<const double> x, std::span<const double> y);

double mean(std::span<const double> values);

double variance(std::span<const double> values);

double correlation(std::span<const double> first, std::span<const double> second);

}
