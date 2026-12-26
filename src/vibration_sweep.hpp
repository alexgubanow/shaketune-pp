#pragma once
#include <vector>

namespace shaketune {

struct VibrationSweep {
    double start_frequency_hz = 0.0;
    double end_frequency_hz = 0.0;
    double hertz_per_second = 0.0;
    double acceleration_per_hertz = 0.0;
    double sweeping_acceleration = 0.0;
    double sweeping_period_seconds = 0.0;
};

struct AccelerationPhase {
    double duration_seconds = 0.0;
    double acceleration = 0.0;
    double frequency_hz = 0.0;
};

std::vector<AccelerationPhase> plan_vibration_sweep(const VibrationSweep& sweep);

struct StaticVibration {
    std::vector<AccelerationPhase> cycle;
    long repeat_count = 0;
};

StaticVibration plan_static_vibration(double frequency_hz, double duration_seconds,
                                      double acceleration_per_hertz);

}
