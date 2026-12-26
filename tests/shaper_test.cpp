#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "shaper.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "measurement_quality.hpp"
#include "recording.hpp"
#include "shaper_report.hpp"
#include "spectrum.hpp"

namespace {

constexpr double kSamplingRate = 1600.0;
const std::string kCsvHeader = "#time,accel_x,accel_y,accel_z\n";

double resonance_gain(double frequency, double resonance_frequency, double damping) {
    const double ratio = frequency / resonance_frequency;
    return 1.0 / std::sqrt(std::pow(1.0 - ratio * ratio, 2) + std::pow(2.0 * damping * ratio, 2));
}

double round_like_klipper_csv(double value) {
    return std::round(value * 1e6) / 1e6;
}

shaketune::AccelerometerRecording sweep_over_two_resonances(double hertz_per_second = 6.0) {
    shaketune::AccelerometerRecording recording;
    for (int sample = 0; sample < 192000.0 / hertz_per_second; ++sample) {
        const double time = sample / kSamplingRate;
        const double frequency = 5.0 + hertz_per_second * time;
        const double phase =
            2.0 * std::numbers::pi * (5.0 * time + hertz_per_second / 2.0 * time * time);
        const double gain =
            resonance_gain(frequency, 52.0, 0.06) + 0.4 * resonance_gain(frequency, 88.0, 0.05);
        const double x = 75.0 * frequency * std::sin(phase) * gain;
        recording.time_seconds.push_back(round_like_klipper_csv(time));
        recording.acceleration_xyz[0].push_back(round_like_klipper_csv(x));
        recording.acceleration_xyz[1].push_back(round_like_klipper_csv(0.1 * x));
        recording.acceleration_xyz[2].push_back(
            round_like_klipper_csv(9800.0 + 40.0 * std::sin(2.0 * std::numbers::pi * 33.0 * time)));
    }
    return recording;
}

shaketune::AccelerometerRecording motionless_recording() {
    shaketune::AccelerometerRecording recording;
    for (int sample = 0; sample < 20000; ++sample) {
        recording.time_seconds.push_back(sample / kSamplingRate);
        for (std::vector<double>& axis : recording.acceleration_xyz) {
            axis.push_back(1.0);
        }
    }
    return recording;
}

std::filesystem::path temporary_file(std::string_view name) {
    return std::filesystem::temp_directory_path() / name;
}

shaketune::AccelerometerRecording load_csv_text(std::string_view text) {
    const std::filesystem::path file = temporary_file("shaketune_test_recording.csv");
    std::ofstream(file, std::ios::binary) << text;
    return shaketune::load_klipper_csv(file);
}

bool is_near(double value, double expected, double tolerance) {
    return std::abs(value - expected) <= tolerance;
}

struct KlipperResult {
    std::string_view name;
    double frequency_hz;
    double vibrations_percent;
    double smoothing;
    double max_acceleration;
};

constexpr std::array<KlipperResult, 5> kResultsOfKlipperF80637c{
    {{"zv", 66.8, 22.5984, 0.03970, 17192.83},
     {"mzv", 52.8, 0.7708, 0.07368, 8142.84},
     {"ei", 67.6, 1.0811, 0.07215, 8316.17},
     {"2hump_ei", 81.4, 0.0423, 0.08487, 7070.03},
     {"3hump_ei", 102.2, 0.0415, 0.08439, 7110.22}}};

}

TEST_CASE("the shaper analysis gives the results of Klipper and Shake&Tune 6.0.0") {
    const shaketune::ShaperReport report =
        shaketune::analyze_shaper(sweep_over_two_resonances(), {.steps_per_window = 2});
    CHECK(is_near(report.resonance.frequency_hz, 51.6, 0.05));
    REQUIRE(report.resonance.damping_ratio);
    CHECK(is_near(*report.resonance.damping_ratio, 0.048, 0.0005));

    const std::vector<shaketune::ShaperFit>& fits = report.recommendation.fits;
    REQUIRE(fits.size() == kResultsOfKlipperF80637c.size());
    for (std::size_t index = 0; index < fits.size(); ++index) {
        CAPTURE(index);
        const KlipperResult& expected = kResultsOfKlipperF80637c[index];
        CHECK(fits[index].name == expected.name);
        CHECK(is_near(fits[index].frequency_hz, expected.frequency_hz, 1e-6));
        CHECK(is_near(fits[index].remaining_vibrations_share * 100.0, expected.vibrations_percent,
                      6e-5));
        CHECK(is_near(fits[index].smoothing, expected.smoothing, 6e-6));
        CHECK(is_near(fits[index].max_acceleration, expected.max_acceleration, 6e-3));
    }
    CHECK(fits[report.recommendation.low_vibration_index].name == "mzv");
    REQUIRE(report.recommendation.performance_index);
    CHECK(fits[*report.recommendation.performance_index].name == "ei");

    REQUIRE(report.peak_indices.size() == 2);
    CHECK(is_near(report.spectrum.frequency_hz[report.peak_indices[0]], 51.6, 0.05));
    CHECK(is_near(report.spectrum.frequency_hz[report.peak_indices[1]], 87.5, 0.05));
}

TEST_CASE("the JSON file holds the results") {
    const shaketune::ShaperReport report =
        shaketune::analyze_shaper(sweep_over_two_resonances(), {});
    const std::filesystem::path file = temporary_file("shaketune_test_report.json");
    shaketune::save_json(file, report);
    std::ifstream input(file);
    const nlohmann::json json = nlohmann::json::parse(input);
    CHECK(json["best"] == "mzv");
    CHECK(json["performance"] == "ei");
    CHECK(json["shapers"].size() == 5);
    CHECK(json["spectrogram"]["power"].size() ==
          report.spectrum.spectrogram.segment_time_seconds.size());
    CHECK(json["spectrogram"]["power"][0].size() == report.spectrum.frequency_hz.size());
}

TEST_CASE("Klipper CSV files are read") {
    const shaketune::AccelerometerRecording recording =
        load_csv_text(kCsvHeader + "1.5,-2,3e2,0.25\r\n2.0,1,2,3");
    REQUIRE(recording.time_seconds.size() == 2);
    CHECK(recording.time_seconds[0] == 1.5);
    CHECK(recording.acceleration_xyz[0][0] == -2.0);
    CHECK(recording.acceleration_xyz[1][0] == 300.0);
    CHECK(recording.acceleration_xyz[2][1] == 3.0);
}

TEST_CASE("wrong CSV files are refused") {
    CHECK_THROWS_AS(load_csv_text("freq,psd_x,psd_y,psd_z,psd_xyz\n1,2,3,4,5\n"),
                    std::runtime_error);
    CHECK_THROWS_AS(load_csv_text(kCsvHeader + "1,2,3\n"), std::runtime_error);
    CHECK_THROWS_AS(load_csv_text(kCsvHeader + "1,2,3,x\n"), std::runtime_error);
    CHECK_THROWS_AS(load_csv_text(kCsvHeader + "1,2,3,4,5\n"), std::runtime_error);
}

TEST_CASE("recordings that cannot be analysed are refused") {
    CHECK_THROWS_AS(shaketune::analyze_shaper(load_csv_text(kCsvHeader), {}), std::runtime_error);
    CHECK_THROWS_AS(shaketune::analyze_shaper(load_csv_text(kCsvHeader + "1,0,0,0\n2,0,0,0\n"), {}),
                    std::runtime_error);
    CHECK_THROWS_AS(shaketune::analyze_shaper(motionless_recording(), {}), std::runtime_error);
}

TEST_CASE("a fast sweep finds the same shapers as a slow one") {
    const shaketune::ShaperReport slow =
        shaketune::analyze_shaper(sweep_over_two_resonances(2.0), {});
    const shaketune::ShaperReport fast =
        shaketune::analyze_shaper(sweep_over_two_resonances(12.0), {});
    CHECK(is_near(fast.resonance.frequency_hz, slow.resonance.frequency_hz, 0.1));
    for (std::size_t index = 0; index < slow.recommendation.fits.size(); ++index) {
        CAPTURE(index);
        CHECK(is_near(fast.recommendation.fits[index].frequency_hz,
                      slow.recommendation.fits[index].frequency_hz, 0.41));
    }
}

TEST_CASE("noise is measured at standstill") {
    shaketune::AccelerometerRecording standstill;
    for (int sample = 0; sample < 3200; ++sample) {
        const double noise = sample % 2 == 0 ? 300.0 : -300.0;
        standstill.time_seconds.push_back(sample / 3200.0);
        standstill.acceleration_xyz[0].push_back(noise);
        standstill.acceleration_xyz[1].push_back(noise);
        standstill.acceleration_xyz[2].push_back(9800.0 + noise);
    }
    CHECK(shaketune::noise_level(standstill) == doctest::Approx(300.0));
    CHECK_NOTHROW(shaketune::require_low_noise(standstill, 60.0));
    CHECK_THROWS_AS(shaketune::require_low_noise(standstill, 7.0), std::runtime_error);
    CHECK_THROWS_AS(shaketune::require_low_noise({}, 60.0), std::runtime_error);
}

TEST_CASE("lost samples are noticed") {
    shaketune::AccelerometerRecording recording;
    for (int sample = 0; sample < 10000; ++sample) {
        if (sample < 5000 || sample >= 5040) {
            recording.time_seconds.push_back(sample / 3200.0);
        }
    }
    CHECK(shaketune::count_gap_samples(recording) == 40);
    CHECK_NOTHROW(shaketune::require_complete(recording, {}));
    CHECK_THROWS_AS(shaketune::require_complete(recording, {.rejected_samples = 60}),
                    std::runtime_error);
    CHECK_THROWS_AS(shaketune::require_complete(recording, {.sensor_overflows = 1}),
                    std::runtime_error);
}

TEST_CASE("a shaper that is better only by a hair does not take over") {
    constexpr double bin_width_hz = 1.60227;
    const std::vector<double> x_axis_of_a_creality_k1c{
        0,   0,   0,   1,   2,    4,   7,   8,   8,   8,   10,  10,  8,   10,  12,  13,  13,
        14,  18,  21,  16,  18,   22,  24,  31,  38,  41,  51,  59,  63,  80,  101, 118, 170,
        219, 291, 443, 678, 1000, 833, 669, 606, 330, 176, 135, 94,  69,  60,  51,  48,  47,
        44,  44,  51,  48,  43,   39,  36,  32,  27,  24,  21,  19,  16,  14,  11,  10,  9,
        8,   7,   8,   10,  15,   21,  17,  20,  28,  44,  72,  114, 140, 138, 110, 41,  7,
        1,   1,   1,   1,   1,    1,   1,   1,   1,   1,   1,   1};
    shaketune::Spectrum spectrum;
    spectrum.density_sum = x_axis_of_a_creality_k1c;
    for (std::size_t bin = 0; bin < spectrum.density_sum.size(); ++bin) {
        spectrum.frequency_hz.push_back(static_cast<double>(bin) * bin_width_hz);
    }
    for (const double damping_ratio : {0.035, 0.037, 0.041}) {
        CAPTURE(damping_ratio);
        const shaketune::ShaperRecommendation recommendation =
            shaketune::recommend_shaper(spectrum, {.damping_ratio = damping_ratio});
        const shaketune::ShaperFit& chosen =
            recommendation.fits[recommendation.low_vibration_index];
        CHECK(chosen.name == "mzv");
        CHECK(is_near(chosen.frequency_hz, 62.5, 0.4));
    }
}
