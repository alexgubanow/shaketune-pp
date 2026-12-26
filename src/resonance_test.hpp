#pragma once
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "klipper_client.hpp"
#include "recording.hpp"
#include "vibration_sweep.hpp"

namespace shaketune {

struct ResonanceTestSettings {
    std::optional<double> start_frequency_hz;
    std::optional<double> end_frequency_hz;
    std::optional<double> hertz_per_second;
    std::optional<double> acceleration_per_hertz;
    std::optional<double> sweeping_period_seconds;
};

struct ResonanceTesterConfig {
    VibrationSweep sweep;
    std::array<double, 3> position_xyz{};
    double travel_speed = 0.0;
    std::string accelerometer_x;
    std::string accelerometer_y;
};

struct ResonanceTestTarget {
    std::array<double, 3> direction_xyz{};
    std::string accelerometer;
};

struct PrinterState {
    std::string kinematics;
    std::string homed_axes;
    double square_corner_velocity = 0.0;
    bool has_unfinished_print = false;
    bool has_input_shaper = false;
    ResonanceTesterConfig tester;
};

void require_printer_ready(KlipperClient& klipper);

PrinterState query_printer(KlipperClient& klipper);

void require_ready_for_test(const PrinterState& printer);

AccelerometerRecording run_resonance_test(const KlipperClient& klipper, const PrinterState& printer,
                                          const ResonanceTestTarget& target,
                                          const ResonanceTestSettings& settings,
                                          const std::function<void(std::string_view)>& on_progress);

}
