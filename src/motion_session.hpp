#pragma once
#include <array>
#include <functional>
#include <string>
#include <string_view>

#include "accelerometer.hpp"
#include "input_shaping.hpp"
#include "klipper_client.hpp"
#include "recording.hpp"
#include "stop_signals.hpp"

namespace shaketune {

class MotionSession {
public:
    MotionSession(const KlipperClient& klipper, const InputShapingCommands& shaping);
    ~MotionSession();
    MotionSession(const MotionSession&) = delete;
    MotionSession& operator=(const MotionSession&) = delete;

    KlipperClient& klipper();
    double usual_max_acceleration() const;
    std::array<double, 2> bed_center_xy() const;

    void limit_motion(double speed, double acceleration);
    void move_to(const std::array<double, 3>& position_xyz, double speed);
    std::string move_command(const std::array<double, 3>& position_xyz, double speed) const;
    AccelerometerRecording record_standstill(AccelerometerStream& samples, double seconds);
    AccelerometerRecording record_motion(AccelerometerStream& samples, double planned_seconds,
                                         const std::function<void()>& send_motion);

private:
    struct State {
        double max_speed = 0.0;
        double max_acceleration = 0.0;
        double min_cruise_ratio = 0.0;
        double print_time = 0.0;
        int stall_count = 0;
        std::array<double, 3> gcode_offset_xyz{};
        std::array<double, 2> bed_center_xy{};
    };

    State query_state();
    static void require_undisturbed(const State& before, const State& after,
                                    double planned_seconds);

    PostponedStopSignals stop_signals_;
    KlipperClient klipper_;
    State usual_;
    std::string restore_script_;
};

}
