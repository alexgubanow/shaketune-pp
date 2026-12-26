#pragma once
#include <cstddef>

#include "recording.hpp"

namespace shaketune {

struct SampleLosses {
    std::size_t rejected_samples = 0;
    std::size_t sensor_overflows = 0;
};

double noise_level(const AccelerometerRecording& standstill);

std::size_t count_gap_samples(const AccelerometerRecording& recording);

void require_low_noise(const AccelerometerRecording& standstill, double acceleration_per_hertz);

void require_complete(const AccelerometerRecording& recording, const SampleLosses& losses);

}
