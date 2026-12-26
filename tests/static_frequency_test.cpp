#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "static_frequency_report.hpp"
#include "vibration_sweep.hpp"

TEST_CASE("a held frequency ends where it started, however often it is repeated") {
    const shaketune::StaticVibration vibration = shaketune::plan_static_vibration(40.0, 2.0, 60.0);
    CHECK(vibration.cycle.size() == 80);
    CHECK(vibration.repeat_count == 4);
    double seconds = 0.0;
    double speed = 0.0;
    double position = 0.0;
    double fastest = 0.0;
    for (const shaketune::AccelerationPhase& phase : vibration.cycle) {
        CHECK(std::abs(phase.acceleration) == doctest::Approx(2400.0));
        position += speed * phase.duration_seconds +
                    phase.acceleration * std::pow(phase.duration_seconds, 2) / 2.0;
        speed += phase.acceleration * phase.duration_seconds;
        seconds += phase.duration_seconds;
        fastest = std::max(fastest, std::abs(speed));
    }
    CHECK(seconds * 4.0 == doctest::Approx(2.0));
    CHECK(position == doctest::Approx(0.0));
    CHECK(speed == doctest::Approx(0.0));
    CHECK(fastest == doctest::Approx(15.0));
    CHECK(shaketune::plan_static_vibration(100.0, 36000.0, 60.0).cycle.size() == 200);
    CHECK_THROWS_AS(shaketune::plan_static_vibration(0.0, 2.0, 60.0), std::runtime_error);
}

TEST_CASE("holding the rattling part shows as a drop of the energy") {
    shaketune::AccelerometerRecording recording;
    for (int sample = 0; sample < 32000; ++sample) {
        const double time = sample / 3200.0;
        const double loudness = time > 4.0 && time < 6.0 ? 500.0 : 5000.0;
        recording.time_seconds.push_back(time);
        recording.acceleration_xyz[0].push_back(loudness *
                                                std::sin(2.0 * std::numbers::pi * 50.0 * time));
        recording.acceleration_xyz[1].push_back(0.0);
        recording.acceleration_xyz[2].push_back(9800.0);
    }
    const shaketune::StaticFrequencyReport report =
        shaketune::analyze_static_frequency(recording, {});
    CHECK(report.frequency_hz.back() <= 200.0);
    REQUIRE(report.energy_by_segment.size() == report.spectrogram.segment_time_seconds.size());
    for (std::size_t segment = 0; segment < report.energy_by_segment.size(); ++segment) {
        const double time = report.spectrogram.segment_time_seconds[segment];
        const double energy = report.energy_by_segment[segment] / report.energy_by_segment.front();
        if (time < 3.0 || time > 7.0) {
            CHECK(energy > 0.9);
        } else if (time > 4.6 && time < 5.4) {
            CHECK(energy < 0.05);
        }
    }
}
