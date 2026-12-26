#include "resonance_test.hpp"

#include <fmt/format.h>

#include <cmath>
#include <stdexcept>
#include <vector>

#include "accelerometer.hpp"
#include "gcode_motion.hpp"
#include "input_shaping.hpp"
#include "measurement_quality.hpp"
#include "motion_session.hpp"

namespace shaketune {
namespace {

constexpr double kDefaultHertzPerSecond = 8.0;
constexpr double kStandstillSeconds = 1.0;

VibrationSweep chosen_sweep(const VibrationSweep& configured,
                            const ResonanceTestSettings& settings) {
    return {
        .start_frequency_hz = settings.start_frequency_hz.value_or(configured.start_frequency_hz),
        .end_frequency_hz = settings.end_frequency_hz.value_or(configured.end_frequency_hz),
        .hertz_per_second = settings.hertz_per_second.value_or(kDefaultHertzPerSecond),
        .acceleration_per_hertz =
            settings.acceleration_per_hertz.value_or(configured.acceleration_per_hertz),
        .sweeping_acceleration = configured.sweeping_acceleration,
        .sweeping_period_seconds =
            settings.sweeping_period_seconds.value_or(configured.sweeping_period_seconds)};
}

void send_in_chunks(KlipperClient& klipper, const GcodeMotion& motion,
                    const std::function<void(std::string_view)>& on_progress) {
    double announced_frequency = 0.0;
    for (const GcodeChunk& chunk : motion.chunks) {
        klipper.run_gcode(chunk.script);
        if (std::floor(chunk.frequency_hz) > announced_frequency) {
            announced_frequency = std::floor(chunk.frequency_hz);
            on_progress(fmt::format("Testing frequency {:.0f} Hz", announced_frequency));
        }
    }
}

ResonanceTesterConfig read_tester_config(const nlohmann::json& settings) {
    if (!settings.contains("resonance_tester")) {
        throw std::runtime_error("printer.cfg has no [resonance_tester] section");
    }
    const nlohmann::json& tester = settings.at("resonance_tester");
    const std::string shared_accelerometer = tester.value("accel_chip", "");
    return {
        .sweep = {.start_frequency_hz = tester.at("min_freq").get<double>(),
                  .end_frequency_hz = tester.at("max_freq").get<double>(),
                  .acceleration_per_hertz = tester.at("accel_per_hz").get<double>(),
                  .sweeping_acceleration = tester.value("sweeping_accel", 0.0),
                  .sweeping_period_seconds = tester.value("sweeping_period", 0.0)},
        .position_xyz = tester.at("probe_points").at(0).get<std::array<double, 3>>(),
        .travel_speed = tester.at("move_speed").get<double>(),
        .accelerometer_x = tester.value("accel_chip_x", shared_accelerometer),
        .accelerometer_y = tester.value("accel_chip_y", shared_accelerometer),
    };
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
    const nlohmann::json response =
        klipper.request("objects/query", {{"objects",
                                           {{"toolhead", {"homed_axes", "square_corner_velocity"}},
                                            {"print_stats", nullptr},
                                            {"configfile", {"settings"}}}}});
    const nlohmann::json& status = response.at("status");
    const nlohmann::json& toolhead = status.at("toolhead");
    const nlohmann::json& settings = status.at("configfile").at("settings");
    const std::string print_state =
        status.value("print_stats", nlohmann::json::object()).value("state", "standby");
    return {.kinematics = settings.at("printer").at("kinematics").get<std::string>(),
            .homed_axes = toolhead.at("homed_axes").get<std::string>(),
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

AccelerometerRecording run_resonance_test(
    const KlipperClient& klipper, const PrinterState& printer, const ResonanceTestTarget& target,
    const ResonanceTestSettings& settings,
    const std::function<void(std::string_view)>& on_progress) {
    const InputShapingCommands shaping =
        printer.has_input_shaper ? query_input_shaping(klipper) : InputShapingCommands{};
    MotionSession session(klipper, shaping);
    const VibrationSweep sweep = chosen_sweep(printer.tester.sweep, settings);
    const GcodeMotion motion = translate_to_gcode(plan_vibration_sweep(sweep), target.direction_xyz,
                                                  session.usual_max_acceleration());

    session.move_to(printer.tester.position_xyz, printer.tester.travel_speed);
    session.limit_motion(motion.max_speed + 1.0, motion.max_acceleration + 1.0);
    session.klipper().run_gcode("G91\nG4 P500\nM400");
    AccelerometerStream samples(session.klipper(), target.accelerometer);
    require_low_noise(session.record_standstill(samples, kStandstillSeconds),
                      sweep.acceleration_per_hertz);
    return session.record_motion(samples, motion.duration_seconds,
                                 [&] { send_in_chunks(session.klipper(), motion, on_progress); });
}

}
