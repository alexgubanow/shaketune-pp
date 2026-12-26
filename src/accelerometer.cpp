#include "accelerometer.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace shaketune {
namespace {

constexpr std::chrono::seconds kLastSamplesLimit{5};

std::string sample_source(std::string_view chip) {
    const std::string_view driver = chip == "lis3dh" ? "lis2dw" : chip;
    return fmt::format("{0}/dump_{0}", driver);
}

void keep_range(std::vector<double>& values, std::ptrdiff_t first, std::ptrdiff_t last) {
    values.erase(values.begin() + last, values.end());
    values.erase(values.begin(), values.begin() + first);
}

}

AccelerometerStream::AccelerometerStream(KlipperClient& klipper, std::string_view accelerometer)
    : klipper_(klipper) {
    const std::string_view chip = accelerometer.substr(0, accelerometer.find(' '));
    const std::string_view name = accelerometer.substr(accelerometer.rfind(' ') + 1);
    klipper_.subscribe(sample_source(chip), {{"sensor", name}},
                       [this](const nlohmann::json& batch) { store(batch); });
}

void AccelerometerStream::wait_until_received(double print_time) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + kLastSamplesLimit;
    while (received_.time_seconds.empty() || received_.time_seconds.back() < print_time) {
        if (std::chrono::steady_clock::now() > deadline ||
            !klipper_.receive_update(kLastSamplesLimit)) {
            throw std::runtime_error("the accelerometer stopped sending samples");
        }
    }
}

AccelerometerRecording AccelerometerStream::take_recording(double start_print_time,
                                                           double end_print_time) {
    AccelerometerRecording recording = std::exchange(received_, {});
    std::vector<double>& time = recording.time_seconds;
    const std::ptrdiff_t first = std::ranges::lower_bound(time, start_print_time) - time.begin();
    const std::ptrdiff_t last = std::ranges::upper_bound(time, end_print_time) - time.begin();
    keep_range(time, first, last);
    for (std::vector<double>& acceleration : recording.acceleration_xyz) {
        keep_range(acceleration, first, last);
    }
    return recording;
}

void AccelerometerStream::forget_losses() {
    forgotten_losses_ = losses_;
}

SampleLosses AccelerometerStream::losses() const {
    return {.rejected_samples = losses_.rejected_samples - forgotten_losses_.rejected_samples,
            .sensor_overflows = losses_.sensor_overflows - forgotten_losses_.sensor_overflows};
}

void AccelerometerStream::store(const nlohmann::json& batch) {
    losses_ = {.rejected_samples = batch.value("errors", losses_.rejected_samples),
               .sensor_overflows = batch.value("overflows", losses_.sensor_overflows)};
    for (const nlohmann::json& sample : batch.at("data")) {
        received_.time_seconds.push_back(sample.at(0).get<double>());
        for (std::size_t axis = 0; axis < 3; ++axis) {
            received_.acceleration_xyz[axis].push_back(sample.at(axis + 1).get<double>());
        }
    }
}

}
