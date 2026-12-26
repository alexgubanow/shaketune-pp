#include "resonance_test.hpp"

#include <fmt/format.h>

#include <cmath>
#include <exception>
#include <stdexcept>
#include <vector>

#include "accelerometer.hpp"
#include "gcode_motion.hpp"
#include "input_shaping.hpp"

namespace shaketune {
namespace {

constexpr std::string_view kGcodeStateName = "SHAKETUNE";
constexpr double kDefaultHertzPerSecond = 8.0;
constexpr double kStandstillSeconds = 1.0;
constexpr double kLongestStartDelaySeconds = 1.0;
constexpr double kDurationToleranceSeconds = 0.02;

struct MotionState {
    double max_speed = 0.0;
    double max_acceleration = 0.0;
    double min_cruise_ratio = 0.0;
    double print_time = 0.0;
    int stall_count = 0;
    std::array<double, 3> gcode_offset_xyz{};
};

MotionState query_motion(KlipperClient& klipper) {
    const nlohmann::json response = klipper.request(
        "objects/query", {{"objects", {{"toolhead", nullptr}, {"gcode_move", nullptr}}}});
    const nlohmann::json& toolhead = response.at("status").at("toolhead");
    const nlohmann::json& gcode_move = response.at("status").at("gcode_move");
    if (!toolhead.contains("minimum_cruise_ratio")) {
        throw std::runtime_error("this Klipper is too old: it has no minimum_cruise_ratio");
    }
    MotionState state{.max_speed = toolhead.at("max_velocity").get<double>(),
                      .max_acceleration = toolhead.at("max_accel").get<double>(),
                      .min_cruise_ratio = toolhead.at("minimum_cruise_ratio").get<double>(),
                      .print_time = toolhead.at("print_time").get<double>(),
                      .stall_count = toolhead.at("stalls").get<int>()};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        state.gcode_offset_xyz[axis] = gcode_move.at("position").at(axis).get<double>() -
                                       gcode_move.at("gcode_position").at(axis).get<double>();
    }
    return state;
}

std::string velocity_limit_command(double speed, double acceleration, double cruise_ratio) {
    return fmt::format(
        "SET_VELOCITY_LIMIT VELOCITY={:.3f} ACCEL={:.3f} MINIMUM_CRUISE_RATIO={:.3f}", speed,
        acceleration, cruise_ratio);
}

std::string travel_script(const ResonanceTesterConfig& tester, const MotionState& before) {
    return fmt::format(
        "SAVE_GCODE_STATE NAME={}\nM220 S100\nG90\nG1 X{:.6f} Y{:.6f} Z{:.6f} F{:.3f}\nM400",
        kGcodeStateName, tester.position_xyz[0] - before.gcode_offset_xyz[0],
        tester.position_xyz[1] - before.gcode_offset_xyz[1],
        tester.position_xyz[2] - before.gcode_offset_xyz[2], tester.travel_speed * 60.0);
}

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

void send_motion(KlipperClient& klipper, const GcodeMotion& motion,
                 const std::function<void(std::string_view)>& on_progress) {
    double announced_frequency = 0.0;
    for (const GcodeChunk& chunk : motion.chunks) {
        klipper.run_gcode(chunk.script);
        if (std::floor(chunk.frequency_hz) > announced_frequency) {
            announced_frequency = std::floor(chunk.frequency_hz);
            on_progress(fmt::format("Testing frequency {:.0f} Hz", announced_frequency));
        }
    }
    klipper.run_gcode("M400");
}

void require_undisturbed(const MotionState& before, const MotionState& after,
                         double planned_seconds) {
    const double extra_seconds = after.print_time - before.print_time - planned_seconds;
    const bool has_planned_duration =
        extra_seconds > -kDurationToleranceSeconds && extra_seconds < kLongestStartDelaySeconds;
    if (after.stall_count != before.stall_count || !has_planned_duration) {
        throw std::runtime_error(
            fmt::format("Klipper did not move as planned ({:+.3f} s, {} pauses), repeat the test",
                        extra_seconds, after.stall_count - before.stall_count));
    }
}

void require_quiet_standstill(KlipperClient& klipper, AccelerometerStream& samples,
                              double acceleration_per_hertz) {
    klipper.run_gcode(fmt::format("G4 P{:.0f}\nM400", kStandstillSeconds * 1000.0));
    const double end_time = query_motion(klipper).print_time;
    samples.wait_until_received(end_time);
    require_low_noise(samples.take_recording(end_time - kStandstillSeconds, end_time),
                      acceleration_per_hertz);
}

AccelerometerRecording move_and_record(KlipperClient& klipper, const GcodeMotion& motion,
                                       std::string_view accelerometer,
                                       double acceleration_per_hertz,
                                       const std::function<void(std::string_view)>& on_progress) {
    klipper.run_gcode(
        velocity_limit_command(motion.max_speed + 1.0, motion.max_acceleration + 1.0, 0.0));
    klipper.run_gcode("G91\nG4 P500\nM400");
    AccelerometerStream samples(klipper, accelerometer);
    require_quiet_standstill(klipper, samples, acceleration_per_hertz);
    const MotionState before = query_motion(klipper);
    send_motion(klipper, motion, on_progress);
    const MotionState after = query_motion(klipper);
    require_undisturbed(before, after, motion.duration_seconds);
    samples.wait_until_received(after.print_time);
    const AccelerometerRecording recording =
        samples.take_recording(after.print_time - motion.duration_seconds, after.print_time);
    require_complete(recording, samples.losses());
    return recording;
}

void try_to_restore(const KlipperClient& klipper, const std::string& restore_script,
                    const std::function<void(std::string_view)>& on_progress) {
    try {
        klipper.connect_again().run_gcode(restore_script);
    } catch (const std::exception& error) {
        on_progress(fmt::format("cannot restore the printer settings: {}", error.what()));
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
    KlipperClient motion_client = klipper.connect_again();
    const MotionState before = query_motion(motion_client);
    const VibrationSweep sweep = chosen_sweep(printer.tester.sweep, settings);
    const GcodeMotion motion = translate_to_gcode(plan_vibration_sweep(sweep), target.direction_xyz,
                                                  before.max_acceleration);
    const InputShapingCommands shaping =
        printer.has_input_shaper ? query_input_shaping(klipper) : InputShapingCommands{};
    const std::string restore_script = fmt::format(
        "{}\nRESTORE_GCODE_STATE NAME={}\n{}",
        velocity_limit_command(before.max_speed, before.max_acceleration, before.min_cruise_ratio),
        kGcodeStateName, shaping.restore);

    try {
        motion_client.run_gcode(travel_script(printer.tester, before));
        motion_client.run_gcode(shaping.turn_off);
        AccelerometerRecording recording = move_and_record(
            motion_client, motion, target.accelerometer, sweep.acceleration_per_hertz, on_progress);
        motion_client.run_gcode(restore_script);
        return recording;
    } catch (const std::exception&) {
        try_to_restore(klipper, restore_script, on_progress);
        throw;
    }
}

}
