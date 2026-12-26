#include "measurement_quality.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace shaketune {
namespace {

constexpr double kNoiseLimitPerAccelerationPerHertz = 40.0;
constexpr double kLostShareLimit = 0.005;
constexpr double kShortestGapInSamples = 1.5;
constexpr std::size_t kSensorBufferSamples = 32;

double variance(const std::vector<double>& values) {
    const double count = static_cast<double>(values.size());
    const double mean = std::reduce(values.begin(), values.end()) / count;
    return std::transform_reduce(values.begin(), values.end(), 0.0, std::plus<double>(),
                                 [mean](double value) { return std::pow(value - mean, 2); }) /
           count;
}

double median_interval(const std::vector<double>& time) {
    std::vector<double> intervals(time.size());
    std::adjacent_difference(time.begin(), time.end(), intervals.begin());
    intervals.erase(intervals.begin());
    const std::ptrdiff_t middle = static_cast<std::ptrdiff_t>(intervals.size() / 2);
    std::nth_element(intervals.begin(), intervals.begin() + middle, intervals.end());
    return intervals[static_cast<std::size_t>(middle)];
}

}

double noise_level(const AccelerometerRecording& standstill) {
    if (standstill.time_seconds.empty()) {
        throw std::runtime_error("the accelerometer sent no samples");
    }
    double sum = 0.0;
    for (const std::vector<double>& acceleration : standstill.acceleration_xyz) {
        sum += variance(acceleration);
    }
    return std::sqrt(sum / static_cast<double>(standstill.acceleration_xyz.size()));
}

std::size_t count_gap_samples(const AccelerometerRecording& recording) {
    const std::vector<double>& time = recording.time_seconds;
    if (time.size() < 2) {
        return 0;
    }
    const double usual_interval = median_interval(time);
    std::size_t missing = 0;
    for (std::size_t index = 1; index < time.size(); ++index) {
        const double intervals = (time[index] - time[index - 1]) / usual_interval;
        if (intervals > kShortestGapInSamples) {
            missing += static_cast<std::size_t>(std::lround(intervals)) - 1;
        }
    }
    return missing;
}

void require_low_noise(const AccelerometerRecording& standstill, double acceleration_per_hertz) {
    const double noise = noise_level(standstill);
    const double limit = kNoiseLimitPerAccelerationPerHertz * acceleration_per_hertz;
    if (noise > limit) {
        throw std::runtime_error(
            fmt::format("the accelerometer is too noisy at standstill: {:.0f} mm/s^2, the limit is "
                        "{:.0f}. Check its mounting and wiring, and turn the fans off",
                        noise, limit));
    }
}

void require_complete(const AccelerometerRecording& recording, const SampleLosses& losses) {
    const std::size_t lost = std::max(count_gap_samples(recording), losses.rejected_samples) +
                             losses.sensor_overflows * kSensorBufferSamples;
    const double share =
        static_cast<double>(lost) / static_cast<double>(recording.time_seconds.size() + lost);
    if (share > kLostShareLimit) {
        throw std::runtime_error(fmt::format(
            "up to {:.1f} % of the accelerometer samples were lost ({} sensor overflows), the "
            "limit is {:.1f} %. Check its wiring and the load of its board",
            share * 100.0, losses.sensor_overflows, kLostShareLimit * 100.0));
    }
}

}
