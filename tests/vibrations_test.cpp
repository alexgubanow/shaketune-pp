#include "vibrations_test.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "vibrations_report.hpp"

namespace {

std::vector<shaketune::SpeedVibrations> motor_that_hums_at(double loud_speed, double loudness) {
    std::vector<shaketune::SpeedVibrations> measurements;
    for (double speed = 2.0; speed <= 200.0; speed += 2.0) {
        const double level = 1.0 + loudness * std::exp(-std::pow((speed - loud_speed) / 8.0, 2));
        shaketune::SpeedVibrations measurement{.speed = speed, .frequency_hz = {}, .density = {}};
        for (double frequency = 0.0; frequency <= 1000.0; frequency += 2.0) {
            measurement.frequency_hz.push_back(frequency);
            measurement.density.push_back(
                level * (0.01 + std::exp(-std::pow((frequency - 150.0) / 30.0, 2))));
        }
        measurements.push_back(measurement);
    }
    return measurements;
}

}

TEST_CASE("speeds are quiet only if X, Y and the diagonals are quiet") {
    const std::vector<shaketune::SpeedVibrations> motor = motor_that_hums_at(80.0, 20.0);
    const double other_axis_speed = 80.0 * std::numbers::sqrt2;
    const auto find_loud = [](const shaketune::VibrationsReport& report,
                              const std::string& directions, double speed) {
        return std::ranges::any_of(report.loud_speeds, [&](const shaketune::LoudSpeed& loud) {
            return loud.directions == directions &&
                   std::abs(report.speed[loud.index] - speed) < 2.5;
        });
    };
    const shaketune::VibrationsReport corexy =
        shaketune::analyze_vibrations({motor, motor}, shaketune::MotorLayout::CoreXY);
    CHECK(corexy.loud_speeds.size() == 2);
    CHECK(find_loud(corexy, "45°, 135°", 80.0));
    CHECK(find_loud(corexy, "X and Y", other_axis_speed));
    const shaketune::VibrationsReport cartesian =
        shaketune::analyze_vibrations({motor, motor}, shaketune::MotorLayout::Cartesian);
    CHECK(cartesian.loud_speeds.size() == 2);
    CHECK(find_loud(cartesian, "X, Y", 80.0));
    CHECK(find_loud(cartesian, "the diagonals", other_axis_speed));
    CHECK(corexy.symmetry_percent == doctest::Approx(100.0));
    CHECK(corexy.motors.resonance.frequency_hz == doctest::Approx(150.0).epsilon(0.05));

    REQUIRE(corexy.quiet_speeds.size() == 3);
    for (const shaketune::QuietRange& range : corexy.quiet_speeds) {
        for (const double loud : {80.0, other_axis_speed}) {
            CHECK(
                (corexy.speed[range.last] < loud - 5.0 || corexy.speed[range.first] > loud + 5.0));
        }
    }
}

TEST_CASE("different motors are not symmetric") {
    const shaketune::VibrationsReport report = shaketune::analyze_vibrations(
        {motor_that_hums_at(60.0, 20.0), motor_that_hums_at(150.0, 20.0)},
        shaketune::MotorLayout::CoreXY);
    CHECK(report.symmetry_percent < 80.0);
}

TEST_CASE("one speed is not enough for a vibrations report") {
    std::vector<shaketune::SpeedVibrations> motor = motor_that_hums_at(80.0, 20.0);
    motor.resize(1);
    CHECK_THROWS_AS(shaketune::analyze_vibrations({motor, motor}, shaketune::MotorLayout::CoreXY),
                    std::runtime_error);
}

TEST_CASE("the speeds are planned like in Shake&Tune") {
    const std::vector<shaketune::SpeedTest> tests = shaketune::plan_speed_tests({});
    REQUIRE(tests.size() == 100);
    CHECK(tests.front().speed == 2.0);
    CHECK(tests.front().distance_mm == doctest::Approx(21.6));
    CHECK(tests.front().round_trips == 1);
    CHECK(tests.back().speed == 200.0);
    CHECK(tests.back().distance_mm == 100.0);
    CHECK(tests.back().round_trips == 2);
    CHECK_THROWS_AS(shaketune::plan_speed_tests({.max_speed = 1000.0}), std::runtime_error);
}

TEST_CASE("the time of a speed test is known") {
    CHECK(shaketune::seconds_of({.speed = 100.0, .distance_mm = 100.0, .round_trips = 1}, 1000.0) ==
          doctest::Approx(2.2));
    CHECK(shaketune::seconds_of({.speed = 1000.0, .distance_mm = 90.0, .round_trips = 1}, 1000.0) ==
          doctest::Approx(1.2));
}
