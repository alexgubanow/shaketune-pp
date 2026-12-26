#include "axes_map.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr shaketune::BackAndForthMove kMove{
    .length_mm = 30.0, .speed = 80.0, .acceleration = 1500.0};
constexpr double kGravity = 9806.65;
constexpr double kRingingHz = 60.0;

struct Mounting {
    std::array<std::array<double, 3>, 3> printer_axis_by_reading{};
    std::array<double, 2> share_of_motion_xy{1.0, 1.0};
};

shaketune::AccelerometerRecording record(const Mounting& mounting, std::size_t moved_axis) {
    std::mt19937 random(7);
    std::normal_distribution<double> noise(0.0, 300.0);
    shaketune::AccelerometerRecording recording;
    for (double time = 0.0; time < kMove.duration_seconds(); time += 1.0 / 3200.0) {
        std::array<double, 3> printer{0.0, 0.0, kGravity};
        if (moved_axis < 2) {
            printer[moved_axis] = mounting.share_of_motion_xy[moved_axis] *
                                  (kMove.acceleration_at(time) +
                                   1500.0 * std::sin(2.0 * 3.14159 * kRingingHz * time));
        }
        recording.time_seconds.push_back(100.0 + time);
        for (std::size_t reading = 0; reading < 3; ++reading) {
            const std::array<double, 3>& axis = mounting.printer_axis_by_reading[reading];
            recording.acceleration_xyz[reading].push_back(
                axis[0] * printer[0] + axis[1] * printer[1] + axis[2] * printer[2] + noise(random));
        }
    }
    return recording;
}

shaketune::AxesMapReport find(const Mounting& mounting, const shaketune::AxesMap& configured = {}) {
    return shaketune::find_axes_map({.standstill = record(mounting, 2),
                                     .along_x = record(mounting, 0),
                                     .along_y = record(mounting, 1)},
                                    kMove, configured);
}

constexpr Mounting kUpright{{{{0, 1, 0}, {0, 0, -1}, {-1, 0, 0}}}};

}

TEST_CASE("the axes map is found from two moves and the gravity") {
    const shaketune::AxesMapReport straight = find({{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}});
    CHECK(shaketune::to_config_text(straight.map) == "x, y, z");
    CHECK(straight.tilt_deg[0] < 3.0);
    CHECK(straight.gravity == doctest::Approx(kGravity).epsilon(0.01));
    CHECK(shaketune::to_config_text(find(kUpright).map) == "-z, x, -y");
}

TEST_CASE("a wrong axes map in use is taken into account") {
    const std::vector<std::string> names{"-y", " x", "z"};
    const shaketune::AxesMap configured = shaketune::parse_axes_map(names);
    CHECK(shaketune::to_config_text(configured) == "-y, x, z");
    CHECK(shaketune::to_config_text(find({{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}}, configured).map) ==
          "-y, x, z");
    const Mounting seen_through_map{{{{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}}}};
    CHECK(shaketune::to_config_text(find(seen_through_map, configured).map) == "-z, x, -y");
}

TEST_CASE("an axis that moves the bed follows from the others") {
    Mounting bed_moves_in_y = kUpright;
    bed_moves_in_y.share_of_motion_xy = {1.0, 0.0};
    const shaketune::AxesMapReport report = find(bed_moves_in_y);
    CHECK(shaketune::to_config_text(report.map) == "-z, x, -y");
    CHECK_FALSE(report.is_measured[1]);
    bed_moves_in_y.share_of_motion_xy = {0.0, 1.0};
    CHECK(shaketune::to_config_text(find(bed_moves_in_y).map) == "-z, x, -y");
}

TEST_CASE("the tilt of the accelerometer is measured") {
    const double tilt = 8.0 * 3.14159 / 180.0;
    const shaketune::AxesMapReport report = find(
        {{{{std::cos(tilt), std::sin(tilt), 0}, {-std::sin(tilt), std::cos(tilt), 0}, {0, 0, 1}}}});
    CHECK(shaketune::to_config_text(report.map) == "x, y, z");
    CHECK(report.tilt_deg[0] == doctest::Approx(8.0).epsilon(0.2));
}

TEST_CASE("impossible axes maps are refused") {
    Mounting still = kUpright;
    still.share_of_motion_xy = {0.0, 0.0};
    CHECK_THROWS_AS(find(still), std::runtime_error);
    const double half = std::sqrt(0.5);
    CHECK_THROWS_AS(find({{{{half, half, 0}, {-half, half, 0}, {0, 0, 1}}}}), std::runtime_error);
    CHECK_THROWS_AS(find({{{{-1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}}), std::runtime_error);
    CHECK_THROWS_AS(find({{{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}}}), std::runtime_error);
}
