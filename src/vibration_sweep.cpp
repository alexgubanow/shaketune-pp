#include "vibration_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace shaketune {
namespace {

constexpr double kFrequencyTolerance = 1e-6;
constexpr double kStaticCycleSeconds = 0.5;

std::vector<AccelerationPhase> plan_pulses(const VibrationSweep& sweep) {
    std::vector<AccelerationPhase> phases;
    double direction = 1.0;
    double frequency = sweep.start_frequency_hz;
    while (frequency <= sweep.end_frequency_hz + kFrequencyTolerance) {
        const double quarter_period = 0.25 / frequency;
        const double acceleration = direction * sweep.acceleration_per_hertz * frequency;
        phases.push_back({quarter_period, acceleration, frequency});
        phases.push_back({quarter_period, -acceleration, frequency});
        frequency += 2.0 * quarter_period * sweep.hertz_per_second;
        direction = -direction;
    }
    return phases;
}

std::vector<AccelerationPhase> add_slow_sweeping(const std::vector<AccelerationPhase>& pulses,
                                                 double acceleration, double period) {
    const double first_part_of_period = std::numbers::sqrt2 / 8.0;
    std::vector<AccelerationPhase> phases;
    double until_turn = period * first_part_of_period;
    double next_part_of_period = first_part_of_period + 0.25;
    double sweeping = acceleration;
    for (const AccelerationPhase& pulse : pulses) {
        double remaining = pulse.duration_seconds;
        while (until_turn <= remaining) {
            phases.push_back({until_turn, pulse.acceleration + sweeping, pulse.frequency_hz});
            remaining -= until_turn;
            until_turn = period * next_part_of_period;
            next_part_of_period = 0.5;
            sweeping = -sweeping;
        }
        until_turn -= remaining;
        phases.push_back({remaining, pulse.acceleration + sweeping, pulse.frequency_hz});
    }
    return phases;
}

}

std::vector<AccelerationPhase> plan_vibration_sweep(const VibrationSweep& sweep) {
    if (!(sweep.start_frequency_hz > 0.0 && sweep.start_frequency_hz < sweep.end_frequency_hz)) {
        throw std::runtime_error("the first frequency must be below the last one");
    }
    if (!(sweep.hertz_per_second > 0.0 && sweep.acceleration_per_hertz > 0.0)) {
        throw std::runtime_error("the sweep needs a positive speed and strength");
    }
    const std::vector<AccelerationPhase> pulses = plan_pulses(sweep);
    if (sweep.sweeping_period_seconds > 0.0) {
        return add_slow_sweeping(pulses, sweep.sweeping_acceleration,
                                 sweep.sweeping_period_seconds);
    }
    return pulses;
}

StaticVibration plan_static_vibration(double frequency_hz, double duration_seconds,
                                      double acceleration_per_hertz) {
    if (!(frequency_hz > 0.0 && duration_seconds > 0.0 && acceleration_per_hertz > 0.0)) {
        throw std::runtime_error("the vibration needs a positive frequency, duration and strength");
    }
    const long periods_per_cycle = std::lround(std::ceil(kStaticCycleSeconds * frequency_hz));
    const double cycle_seconds = static_cast<double>(periods_per_cycle) / frequency_hz;
    const double quarter_period = 0.25 / frequency_hz;
    const double acceleration = acceleration_per_hertz * frequency_hz;
    StaticVibration vibration;
    vibration.repeat_count = std::max(std::lround(duration_seconds / cycle_seconds), 1L);
    for (long period = 0; period < periods_per_cycle; ++period) {
        for (const double direction : {1.0, -1.0, -1.0, 1.0}) {
            vibration.cycle.push_back({quarter_period, direction * acceleration, frequency_hz});
        }
    }
    return vibration;
}

}
