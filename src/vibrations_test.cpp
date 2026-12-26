#include "vibrations_test.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

#include "accelerometer.hpp"
#include "measurement_quality.hpp"
#include "motion_session.hpp"
#include "vibration_recordings.hpp"

namespace shaketune {
namespace {

constexpr double kLowestSpeed = 2.0;
constexpr double kFullDistanceSpeed = 100.0;
constexpr double kShortestDistanceShare = 0.2;
constexpr double kTwoTripsSpeed = 150.0;
constexpr double kThreeTripsSpeed = 250.0;
constexpr int kAttempts = 3;
constexpr std::size_t kTestsPerProgressMessage = 10;

struct Track {
    std::array<double, 3> start{};
    std::array<double, 3> end{};
};

Track track_for(const std::array<double, 2>& center, double angle_deg, double distance_mm,
                double height_mm) {
    const double angle = angle_deg * std::numbers::pi / 180.0;
    const double x = distance_mm / 2.0 * std::cos(angle);
    const double y = distance_mm / 2.0 * std::sin(angle);
    return {.start = {center[0] - x, center[1] - y, height_mm},
            .end = {center[0] + x, center[1] + y, height_mm}};
}

AccelerometerRecording record_speed(MotionSession& session, AccelerometerStream& samples,
                                    const Track& track, const SpeedTest& test,
                                    const VibrationsTestSettings& settings) {
    std::string script;
    for (int trip = 0; trip < test.round_trips; ++trip) {
        script += session.move_command(track.end, test.speed);
        script += session.move_command(track.start, test.speed);
    }
    for (int attempt = 1;; ++attempt) {
        session.move_to(track.start, settings.travel_speed);
        try {
            return session.record_motion(samples, seconds_of(test, settings.acceleration),
                                         [&] { session.klipper().run_gcode(script); });
        } catch (const DisturbedTest&) {
            if (attempt == kAttempts) {
                throw;
            }
        }
    }
}

}

std::vector<SpeedTest> plan_speed_tests(const VibrationsTestSettings& settings) {
    if (settings.max_speed < kLowestSpeed + settings.speed_increment) {
        throw std::runtime_error("MAX_SPEED is too low to compare speeds");
    }
    if (settings.max_speed * settings.max_speed / settings.acceleration > settings.size_mm / 2.0) {
        throw std::runtime_error(
            "SIZE is too small to reach MAX_SPEED: increase SIZE or ACCEL, or lower MAX_SPEED");
    }
    const int count = static_cast<int>(
        std::floor((settings.max_speed - kLowestSpeed) / settings.speed_increment + 1e-9) + 1.0);
    std::vector<SpeedTest> tests;
    for (int index = 0; index < count; ++index) {
        const double speed = kLowestSpeed + index * settings.speed_increment;
        const double share =
            std::lerp(kShortestDistanceShare, 1.0, std::min(speed / kFullDistanceSpeed, 1.0));
        const int round_trips = speed < kTwoTripsSpeed ? 1 : speed < kThreeTripsSpeed ? 2 : 3;
        tests.push_back({speed, settings.size_mm * share, round_trips});
    }
    return tests;
}

double seconds_of(const SpeedTest& test, double acceleration) {
    const bool reaches_speed = test.distance_mm * acceleration >= test.speed * test.speed;
    const double one_way = reaches_speed ? test.distance_mm / test.speed + test.speed / acceleration
                                         : 2.0 * std::sqrt(test.distance_mm / acceleration);
    return 2.0 * test.round_trips * one_way;
}

MotorLayout motor_layout(const PrinterState& printer) {
    if (printer.kinematics == "corexy" || printer.kinematics == "limited_corexy") {
        return MotorLayout::CoreXY;
    }
    if (printer.kinematics == "cartesian" || printer.kinematics == "limited_cartesian") {
        return MotorLayout::Cartesian;
    }
    throw std::runtime_error(
        fmt::format("the vibrations test supports CoreXY and Cartesian printers, this one is {}",
                    printer.kinematics));
}

std::array<std::vector<SpeedVibrations>, 2> run_vibrations_test(
    const KlipperClient& klipper, const PrinterState& printer,
    const VibrationsTestSettings& settings,
    const std::function<void(std::string_view)>& on_progress) {
    const MotorLayout layout = motor_layout(printer);
    const std::array<double, 2> angles = motor_angles_deg(layout);
    const std::vector<SpeedTest> tests = plan_speed_tests(settings);
    if (settings.recordings_folder) {
        std::filesystem::create_directories(*settings.recordings_folder);
    }

    double planned_seconds = 0.0;
    for (const SpeedTest& test : tests) {
        planned_seconds += 2.0 * seconds_of(test, settings.acceleration);
    }
    on_progress(fmt::format("{} speeds in 2 directions, at least {:.0f} min of movement",
                            tests.size(), std::floor(planned_seconds / 60.0)));

    MotionSession session(klipper, {});
    session.limit_motion(std::max(settings.max_speed, settings.travel_speed) + 1.0,
                         settings.acceleration);
    std::array<std::vector<SpeedVibrations>, 2> by_motor;
    for (std::size_t motor = 0; motor < angles.size(); ++motor) {
        const bool moves_only_y = layout == MotorLayout::Cartesian && motor == 1;
        AccelerometerStream samples(session.klipper(), moves_only_y
                                                           ? printer.tester.accelerometer_y
                                                           : printer.tester.accelerometer_x);
        for (std::size_t index = 0; index < tests.size(); ++index) {
            const SpeedTest& test = tests[index];
            if (index % kTestsPerProgressMessage == 0) {
                on_progress(fmt::format("Measuring at {:.0f} degrees, from {:.0f} mm/s",
                                        angles[motor], test.speed));
            }
            const Track track = track_for(session.bed_center_xy(), angles[motor], test.distance_mm,
                                          settings.height_mm);
            const AccelerometerRecording recording =
                record_speed(session, samples, track, test, settings);
            if (settings.recordings_folder) {
                save_klipper_csv(
                    *settings.recordings_folder / vibration_recording_name(motor, test.speed),
                    recording);
            }
            by_motor[motor].push_back(measure_vibrations(recording, test.speed, settings.analysis));
        }
    }
    return by_motor;
}

}
