#include "gcode_motion.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace shaketune {
namespace {

constexpr double kChunkSeconds = 0.5;
constexpr double kStandstillSpeed = 0.01;
constexpr double kShortestPhaseSeconds = 2e-6;
constexpr double kNoAcceleration = 1e-6;
constexpr double kSpeedTolerance = 1e-9;
constexpr double kSpeedHoldSeconds = 1e-7;
constexpr double kShortestMove = 2e-9;

class GcodeWriter {
public:
    explicit GcodeWriter(const std::array<double, 3>& direction_xyz)
        : direction_xyz_(direction_xyz) {}

    void add_phase(const AccelerationPhase& phase) {
        chunk_.frequency_hz = phase.frequency_hz;
        planned_speed_ += phase.acceleration * phase.duration_seconds;
        remaining_seconds_ += phase.duration_seconds;
        if (remaining_seconds_ < kShortestPhaseSeconds) {
            return;
        }
        change_speed(std::abs(planned_speed_) < kStandstillSpeed ? 0.0 : planned_speed_,
                     std::exchange(remaining_seconds_, 0.0));
        if (chunk_.duration_seconds >= kChunkSeconds) {
            finish_chunk();
        }
    }

    GcodeMotion finish(double stopping_acceleration) {
        if (speed_ != 0.0) {
            change_speed(0.0, std::abs(speed_) / stopping_acceleration);
        }
        finish_chunk();
        return std::move(motion_);
    }

private:
    void change_speed(double end_speed, double duration) {
        const double acceleration = (end_speed - speed_) / duration;
        if (std::abs(acceleration) < kNoAcceleration) {
            keep_speed(duration);
        } else {
            accelerate(acceleration, end_speed);
        }
        chunk_.duration_seconds += duration;
    }

    void keep_speed(double duration) {
        if (speed_ == 0.0) {
            wait(duration);
            return;
        }
        move(speed_ * duration, std::abs(speed_), std::abs(speed_));
    }

    void accelerate(double acceleration, double end_speed) {
        set_acceleration(std::abs(acceleration));
        const double start_height = speed_ * speed_ / (2.0 * acceleration);
        const double end_height = end_speed * end_speed / (2.0 * acceleration);
        const bool turns_around = speed_ * end_speed < 0.0;
        if (turns_around) {
            move(-start_height, std::abs(speed_), std::abs(speed_));
            move(end_height, 0.0, std::abs(end_speed));
        } else {
            move(end_height - start_height, std::abs(speed_),
                 std::max(std::abs(speed_), std::abs(end_speed)));
        }
        speed_ = end_speed;
        motion_.max_speed = std::max(motion_.max_speed, std::abs(end_speed));
    }

    void move(double distance, double start_speed, double top_speed) {
        const bool keeps_direction = distance * last_distance_ > 0.0;
        const bool klipper_would_start_faster =
            start_speed < std::min(last_top_speed_, top_speed) - kSpeedTolerance;
        if (keeps_direction && klipper_would_start_faster) {
            hold_speed(start_speed, distance);
        }
        write_move(distance, top_speed);
        last_distance_ = distance;
        last_top_speed_ = top_speed;
    }

    void hold_speed(double speed, double direction) {
        if (speed < kStandstillSpeed) {
            wait(0.0);
            return;
        }
        const double distance = std::max(speed * kSpeedHoldSeconds, kShortestMove);
        write_move(std::copysign(distance, direction), speed);
        chunk_.duration_seconds += distance / speed;
        remaining_seconds_ -= distance / speed;
    }

    void wait(double duration) {
        fmt::format_to(std::back_inserter(chunk_.script), "G4 P{:.6f}\n", duration * 1000.0);
        last_distance_ = 0.0;
    }

    void set_acceleration(double acceleration) {
        fmt::format_to(std::back_inserter(chunk_.script), "M204 S{:.9f}\n", acceleration);
        motion_.max_acceleration = std::max(motion_.max_acceleration, acceleration);
    }

    void write_move(double distance, double speed) {
        chunk_.script += "G1";
        for (std::size_t axis = 0; axis < direction_xyz_.size(); ++axis) {
            if (direction_xyz_[axis] != 0.0) {
                fmt::format_to(std::back_inserter(chunk_.script), " {}{:.12f}", "XYZ"[axis],
                               distance * direction_xyz_[axis]);
            }
        }
        fmt::format_to(std::back_inserter(chunk_.script), " F{:.9f}\n", speed * 60.0);
    }

    void finish_chunk() {
        motion_.duration_seconds += chunk_.duration_seconds;
        motion_.chunks.push_back(std::move(chunk_));
        chunk_ = {};
    }

    std::array<double, 3> direction_xyz_;
    GcodeMotion motion_;
    GcodeChunk chunk_;
    double planned_speed_ = 0.0;
    double remaining_seconds_ = 0.0;
    double speed_ = 0.0;
    double last_distance_ = 0.0;
    double last_top_speed_ = 0.0;
};

}

GcodeMotion translate_to_gcode(std::span<const AccelerationPhase> phases,
                               const std::array<double, 3>& direction_xyz,
                               double stopping_acceleration) {
    GcodeWriter writer(direction_xyz);
    for (const AccelerationPhase& phase : phases) {
        writer.add_phase(phase);
    }
    return writer.finish(stopping_acceleration);
}

}
