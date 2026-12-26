#include <doctest/doctest.h>

#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "belts_report.hpp"

namespace {

constexpr double kSamplingRate = 3200.0;

struct Mode {
    double frequency_hz = 0.0;
    double damping = 0.05;
    double strength = 1.0;
};

shaketune::AccelerometerRecording shake_belt(const std::vector<Mode>& modes) {
    constexpr double kHertzPerSecond = 8.0;
    shaketune::AccelerometerRecording recording;
    for (int sample = 0; sample < 52000; ++sample) {
        const double time = sample / kSamplingRate;
        const double frequency = 5.0 + kHertzPerSecond * time;
        const double phase =
            2.0 * std::numbers::pi * (5.0 * time + kHertzPerSecond / 2.0 * time * time);
        double gain = 0.0;
        for (const Mode& mode : modes) {
            const double ratio = frequency / mode.frequency_hz;
            gain += mode.strength / std::hypot(1.0 - ratio * ratio, 2.0 * mode.damping * ratio);
        }
        recording.time_seconds.push_back(time);
        recording.acceleration_xyz[0].push_back(75.0 * frequency * gain * std::sin(phase));
        recording.acceleration_xyz[1].push_back(0.0);
        recording.acceleration_xyz[2].push_back(9800.0);
    }
    return recording;
}

}

TEST_CASE("equal belts are healthy") {
    const shaketune::AccelerometerRecording belt = shake_belt({{60.0}});
    const shaketune::BeltsReport report = shaketune::compare_belts(belt, belt, {});
    CHECK(report.similarity_percent == doctest::Approx(100.0));
    CHECK(report.health_percent == doctest::Approx(100.0));
    REQUIRE(report.paired_peaks.size() == 1);
    CHECK(report.paired_peaks[0].frequency_difference_hz == 0.0);
    CHECK(report.paired_peaks[0].height_difference_share == 0.0);
}

TEST_CASE("a looser belt B is found") {
    const shaketune::BeltsReport report =
        shaketune::compare_belts(shake_belt({{62.0}}), shake_belt({{56.0}}), {});
    REQUIRE(report.paired_peaks.size() == 1);
    CHECK(report.paired_peaks[0].frequency_difference_hz == doctest::Approx(6.0).epsilon(0.2));
    CHECK(report.frequency_hz[report.paired_peaks[0].index_by_belt[0]] >
          report.frequency_hz[report.paired_peaks[0].index_by_belt[1]]);
    CHECK(report.similarity_percent < 70.0);
}

TEST_CASE("a peak of one belt only costs health") {
    const shaketune::BeltsReport report = shaketune::compare_belts(
        shake_belt({{60.0}}), shake_belt({{60.0}, {110.0, 0.04, 0.4}}), {});
    CHECK(report.paired_peaks.size() == 1);
    CHECK(report.belts[0].unpaired_peak_indices.empty());
    REQUIRE(report.belts[1].unpaired_peak_indices.size() == 1);
    CHECK(report.health_percent < report.similarity_percent);
    CHECK(shaketune::describe(report).find("only on belt B") != std::string::npos);
}

TEST_CASE("belts that do not move cannot be compared") {
    shaketune::AccelerometerRecording still = shake_belt({{60.0}});
    still.acceleration_xyz[0].assign(still.time_seconds.size(), 0.0);
    CHECK_THROWS_AS(shaketune::compare_belts(still, still, {}), std::runtime_error);
}

TEST_CASE("the health is told in words") {
    CHECK(shaketune::describe_health(100.0) == "excellent mechanical health");
    CHECK(shaketune::describe_health(70.0) == "good mechanical health");
    CHECK(shaketune::describe_health(0.0) == "mechanical issue detected");
}
