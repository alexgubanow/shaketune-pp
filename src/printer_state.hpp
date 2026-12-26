#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "axes_map.hpp"
#include "klipper_client.hpp"
#include "vibration_sweep.hpp"

namespace shaketune {

struct ResonanceTesterConfig {
    VibrationSweep sweep;
    std::optional<std::array<double, 3>> position_xyz;
    double travel_speed = 0.0;
    std::string accelerometer_x;
    std::string accelerometer_y;
    AxesMap axes_map_x;
};

struct PrinterState {
    std::string kinematics;
    std::string homed_axes;
    std::array<double, 2> bed_center_xy{};
    double square_corner_velocity = 0.0;
    bool has_unfinished_print = false;
    bool has_input_shaper = false;
    ResonanceTesterConfig tester;
};

struct ResonanceTestTarget {
    std::array<double, 3> direction_xyz{};
    std::string accelerometer;
};

void require_printer_ready(KlipperClient& klipper);

PrinterState query_printer(KlipperClient& klipper);

void require_ready_for_test(const PrinterState& printer);

std::array<double, 3> test_position(const PrinterState& printer, std::optional<double> height_mm);

ResonanceTestTarget target_for_axis(std::string_view axis, const ResonanceTesterConfig& tester);

}
