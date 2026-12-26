#include "printer_state.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "text.hpp"

namespace shaketune {
namespace {

constexpr std::array<double, 3> kMiddleOfTheBed{-1.0, -1.0, -1.0};
constexpr double kDiagonal = 1.0 / std::numbers::sqrt2;

const nlohmann::json& section(const nlohmann::json& settings, std::string_view name) {
    const nlohmann::json::const_iterator found = settings.find(lower_case(name));
    if (found == settings.end()) {
        throw std::runtime_error(fmt::format("printer.cfg has no [{}] section", name));
    }
    return *found;
}

std::optional<std::array<double, 3>> read_position(const nlohmann::json& tester) {
    const std::array<double, 3> position =
        tester.at("probe_points").at(0).get<std::array<double, 3>>();
    return position == kMiddleOfTheBed ? std::nullopt : std::optional(position);
}

std::string read_accelerometer(const nlohmann::json& tester, const std::string& option) {
    const std::string name = tester.value(option, tester.value("accel_chip", ""));
    if (name.empty()) {
        throw std::runtime_error("[resonance_tester] has no accel_chip");
    }
    return name;
}

ResonanceTesterConfig read_tester_config(const nlohmann::json& settings) {
    const nlohmann::json& tester = section(settings, "resonance_tester");
    ResonanceTesterConfig config{
        .sweep = {.start_frequency_hz = tester.at("min_freq").get<double>(),
                  .end_frequency_hz = tester.at("max_freq").get<double>(),
                  .acceleration_per_hertz = tester.at("accel_per_hz").get<double>(),
                  .sweeping_acceleration = tester.value("sweeping_accel", 0.0),
                  .sweeping_period_seconds = tester.value("sweeping_period", 0.0)},
        .position_xyz = read_position(tester),
        .travel_speed = tester.at("move_speed").get<double>(),
        .accelerometer_x = read_accelerometer(tester, "accel_chip_x"),
        .accelerometer_y = read_accelerometer(tester, "accel_chip_y"),
        .axes_map_x = {}};
    const nlohmann::json& accelerometer = section(settings, config.accelerometer_x);
    if (accelerometer.contains("axes_map")) {
        config.axes_map_x =
            parse_axes_map(accelerometer.at("axes_map").get<std::vector<std::string>>());
    }
    return config;
}

std::array<double, 2> center_of(const nlohmann::json& toolhead) {
    std::array<double, 2> center{};
    for (std::size_t axis = 0; axis < center.size(); ++axis) {
        center[axis] = (toolhead.at("axis_minimum").at(axis).get<double>() +
                        toolhead.at("axis_maximum").at(axis).get<double>()) /
                       2.0;
    }
    return center;
}

}

void require_printer_ready(KlipperClient& klipper) {
    const nlohmann::json info =
        klipper.request("info", {{"client_info", {{"program", "shaketune"}}}});
    if (info.at("state") != "ready") {
        throw std::runtime_error(fmt::format("the printer is not ready: {}",
                                             info.at("state_message").get<std::string>()));
    }
}

PrinterState query_printer(KlipperClient& klipper) {
    const nlohmann::json response = klipper.request(
        "objects/query",
        {{"objects",
          {{"toolhead", {"homed_axes", "square_corner_velocity", "axis_minimum", "axis_maximum"}},
           {"print_stats", nullptr},
           {"configfile", {"settings"}}}}});
    const nlohmann::json& status = response.at("status");
    const nlohmann::json& toolhead = status.at("toolhead");
    const nlohmann::json& settings = status.at("configfile").at("settings");
    const std::string print_state =
        status.value("print_stats", nlohmann::json::object()).value("state", "standby");
    return {.kinematics = section(settings, "printer").at("kinematics").get<std::string>(),
            .homed_axes = toolhead.at("homed_axes").get<std::string>(),
            .bed_center_xy = center_of(toolhead),
            .square_corner_velocity = toolhead.at("square_corner_velocity").get<double>(),
            .has_unfinished_print = print_state == "printing" || print_state == "paused",
            .has_input_shaper = settings.contains("input_shaper"),
            .tester = read_tester_config(settings)};
}

void require_ready_for_test(const PrinterState& printer) {
    if (printer.has_unfinished_print) {
        throw std::runtime_error("a print is running or paused");
    }
    if (printer.homed_axes != "xyz") {
        throw std::runtime_error("home the printer first");
    }
}

std::array<double, 3> test_position(const PrinterState& printer, std::optional<double> height_mm) {
    if (!printer.tester.position_xyz && !height_mm) {
        throw std::runtime_error(
            "probe_points of [resonance_tester] is -1,-1,-1, which stands for the middle of the "
            "bed at no particular height: add Z_HEIGHT, for example Z_HEIGHT=20. Take more if the "
            "accelerometer hangs below the nozzle");
    }
    std::array<double, 3> position = printer.tester.position_xyz.value_or(
        std::array{printer.bed_center_xy[0], printer.bed_center_xy[1], 0.0});
    position[2] = height_mm.value_or(position[2]);
    return position;
}

ResonanceTestTarget target_for_axis(std::string_view axis, const ResonanceTesterConfig& tester) {
    if (axis == "x") {
        return {{1.0, 0.0, 0.0}, tester.accelerometer_x};
    }
    if (axis == "y") {
        return {{0.0, 1.0, 0.0}, tester.accelerometer_y};
    }
    if (axis == "a") {
        return {{kDiagonal, -kDiagonal, 0.0}, tester.accelerometer_x};
    }
    if (axis == "b") {
        return {{kDiagonal, kDiagonal, 0.0}, tester.accelerometer_x};
    }
    throw std::runtime_error(fmt::format("AXIS must be x, y, a or b, not {}", axis));
}

}
