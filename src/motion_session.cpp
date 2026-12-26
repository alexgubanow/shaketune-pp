#include "motion_session.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <exception>
#include <iostream>
#include <stdexcept>

#include "measurement_quality.hpp"

namespace shaketune {
namespace {

constexpr std::string_view kGcodeStateName = "SHAKETUNE";
constexpr double kLowestNozzleHeightMm = 1.0;
constexpr double kLongestStartDelaySeconds = 1.0;
constexpr double kDurationToleranceSeconds = 0.02;

std::string velocity_limit_command(double speed, double acceleration, double cruise_ratio) {
    return fmt::format(
        "SET_VELOCITY_LIMIT VELOCITY={:.3f} ACCEL={:.3f} MINIMUM_CRUISE_RATIO={:.3f}", speed,
        acceleration, cruise_ratio);
}

}

MotionSession::MotionSession(const KlipperClient& klipper, const InputShapingCommands& shaping)
    : klipper_(klipper.connect_again()), usual_(query_state()) {
    restore_script_ = fmt::format(
        "{}\nRESTORE_GCODE_STATE NAME={}\n{}",
        velocity_limit_command(usual_.max_speed, usual_.max_acceleration, usual_.min_cruise_ratio),
        kGcodeStateName, shaping.restore);
    klipper_.run_gcode(fmt::format("SAVE_GCODE_STATE NAME={}\nM220 S100\nG90", kGcodeStateName));
    try {
        klipper_.run_gcode(shaping.turn_off);
    } catch (const std::exception&) {
        klipper_.run_gcode(restore_script_);
        throw;
    }
    klipper_.stop_when_readable(stop_signals_.readable_when_stopped());
}

MotionSession::~MotionSession() {
    try {
        klipper_.connect_again().run_gcode(restore_script_);
    } catch (const std::exception& error) {
        std::cerr << "cannot restore the printer settings: " << error.what() << std::endl;
    }
}

KlipperClient& MotionSession::klipper() {
    return klipper_;
}

double MotionSession::usual_max_acceleration() const {
    return usual_.max_acceleration;
}

void MotionSession::limit_motion(double speed, double acceleration) {
    klipper_.run_gcode(velocity_limit_command(speed, acceleration, 0.0));
}

std::string MotionSession::move_command(const std::array<double, 3>& position_xyz,
                                        double speed) const {
    return fmt::format("G1 X{:.6f} Y{:.6f} Z{:.6f} F{:.6f}\n",
                       position_xyz[0] - usual_.gcode_offset_xyz[0],
                       position_xyz[1] - usual_.gcode_offset_xyz[1],
                       position_xyz[2] - usual_.gcode_offset_xyz[2], speed * 60.0);
}

void MotionSession::move_to(const std::array<double, 3>& position_xyz, double speed) {
    if (position_xyz[2] < kLowestNozzleHeightMm) {
        throw std::runtime_error(fmt::format(
            "the test would move the nozzle to Z {:.2f}, it has to stay {:.0f} mm above "
            "the bed: check Z_HEIGHT and the probe_points of [resonance_tester]",
            position_xyz[2], kLowestNozzleHeightMm));
    }
    const std::array<double, 3> start = query_state().position_xyz;
    const double travel_height = std::max(start[2], position_xyz[2]);
    klipper_.run_gcode(move_command({start[0], start[1], travel_height}, speed) +
                       move_command({position_xyz[0], position_xyz[1], travel_height}, speed) +
                       move_command(position_xyz, speed) + "M400");
}

AccelerometerRecording MotionSession::record_standstill(AccelerometerStream& samples,
                                                        double seconds) {
    klipper_.run_gcode(fmt::format("G4 P{:.0f}\nM400", seconds * 1000.0));
    const double end_time = query_state().print_time;
    samples.wait_until_received(end_time);
    return samples.take_recording(end_time - seconds, end_time);
}

AccelerometerRecording MotionSession::record_motion(AccelerometerStream& samples,
                                                    double planned_seconds,
                                                    const std::function<void()>& send_motion) {
    samples.forget_losses();
    const State before = query_state();
    send_motion();
    klipper_.run_gcode("M400");
    const State after = query_state();
    samples.wait_until_received(after.print_time);
    AccelerometerRecording recording =
        samples.take_recording(after.print_time - planned_seconds, after.print_time);
    require_undisturbed(before, after, planned_seconds);
    require_complete(recording, samples.losses());
    return recording;
}

MotionSession::State MotionSession::query_state() {
    const nlohmann::json response = klipper_.request(
        "objects/query", {{"objects", {{"toolhead", nullptr}, {"gcode_move", nullptr}}}});
    const nlohmann::json& toolhead = response.at("status").at("toolhead");
    const nlohmann::json& gcode_move = response.at("status").at("gcode_move");
    if (!toolhead.contains("minimum_cruise_ratio")) {
        throw std::runtime_error("this Klipper is too old: it has no minimum_cruise_ratio");
    }
    State state{.max_speed = toolhead.at("max_velocity").get<double>(),
                .max_acceleration = toolhead.at("max_accel").get<double>(),
                .min_cruise_ratio = toolhead.at("minimum_cruise_ratio").get<double>(),
                .print_time = toolhead.at("print_time").get<double>(),
                .stall_count = toolhead.at("stalls").get<int>()};
    for (std::size_t axis = 0; axis < state.gcode_offset_xyz.size(); ++axis) {
        state.position_xyz[axis] = gcode_move.at("position").at(axis).get<double>();
        state.gcode_offset_xyz[axis] = gcode_move.at("position").at(axis).get<double>() -
                                       gcode_move.at("gcode_position").at(axis).get<double>();
    }
    return state;
}

void MotionSession::require_undisturbed(const State& before, const State& after,
                                        double planned_seconds) {
    const double extra_seconds = after.print_time - before.print_time - planned_seconds;
    const bool has_planned_duration =
        extra_seconds > -kDurationToleranceSeconds && extra_seconds < kLongestStartDelaySeconds;
    if (after.stall_count != before.stall_count || !has_planned_duration) {
        throw DisturbedTest(
            fmt::format("Klipper did not move as planned ({:+.3f} s, {} pauses), repeat the test",
                        extra_seconds, after.stall_count - before.stall_count));
    }
}

}
