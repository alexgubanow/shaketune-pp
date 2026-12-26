#include <doctest/doctest.h>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

#include "axes_map_calibration.hpp"
#include "belts_comparison.hpp"
#include "shaper_calibration.hpp"
#include "simulated_printer.hpp"
#include "static_frequency_test.hpp"
#include "vibrations_profile.hpp"

namespace {

struct ResultsFolder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "shaketune_test_results";

    ResultsFolder() {
        std::filesystem::remove_all(path);
    }

    ~ResultsFolder() {
        std::filesystem::remove_all(path);
    }

    ResultsFolder(const ResultsFolder&) = delete;
    ResultsFolder& operator=(const ResultsFolder&) = delete;

    int graph_count() const {
        int count = 0;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(path)) {
            count += entry.path().extension() == ".png" ? 1 : 0;
        }
        return count;
    }
};

constexpr auto kIgnore = [](std::string_view) {
};

void check_restored(const SimulatedPrinter& printer) {
    CHECK(printer.max_speed == 300.0);
    CHECK(printer.max_acceleration == 3000.0);
    CHECK(printer.shaper.at("SHAPER_FREQ_X") == "58.200");
    CHECK(printer.shaper.size() == 3);
    CHECK(printer.lowest_nozzle >= 1.0);
}

}

TEST_CASE("a complete input shaper calibration") {
    const SimulatedPrinter printer({});
    const ResultsFolder results;
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    std::string text;
    shaketune::calibrate_shapers(klipper, {.axes = "xy", .output_directory = results.path}, kIgnore,
                                 [&text](std::string_view result) { text += result; });
    CHECK(text.find("Axis x") != std::string::npos);
    CHECK(text.find("Axis y") != std::string::npos);
    CHECK(results.graph_count() == 2);
    CHECK(printer.shaper_frequency_during_motion == 0.0);
    check_restored(printer);
}

TEST_CASE("the middle of the bed needs a height") {
    const SimulatedPrinter printer({.probe_point = {-1.0, -1.0, -1.0}});
    const ResultsFolder results;
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    shaketune::ShaperCalibrationSettings settings{.axes = "x", .output_directory = results.path};
    CHECK_THROWS_WITH_AS(shaketune::calibrate_shapers(klipper, settings, kIgnore, kIgnore),
                         doctest::Contains("add Z_HEIGHT"), std::runtime_error);
    CHECK(printer.visited.empty());
    check_restored(printer);

    settings.test.height_mm = 30.0;
    shaketune::calibrate_shapers(klipper, settings, kIgnore, kIgnore);
    REQUIRE(printer.visited.size() >= 2);
    CHECK(printer.visited[0] == std::array{0.0, 0.0, 30.0});
    CHECK(printer.visited[1] == std::array{150.0, 150.0, 30.0});
    check_restored(printer);
}

TEST_CASE("no test goes below the lowest height") {
    const SimulatedPrinter printer({.probe_point = {150.0, 150.0, -2.0}});
    const ResultsFolder results;
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(
        shaketune::calibrate_shapers(klipper, {.axes = "x", .output_directory = results.path},
                                     kIgnore, kIgnore),
        doctest::Contains("above the bed"), std::runtime_error);
    CHECK_THROWS_AS(shaketune::calibrate_axes_map(klipper, {.height_mm = 0.5}, kIgnore),
                    std::runtime_error);
    CHECK_THROWS_AS(shaketune::hold_static_frequency(klipper, {}, kIgnore), std::runtime_error);
    CHECK(printer.visited.empty());
    check_restored(printer);
}

TEST_CASE("a complete belts comparison") {
    const SimulatedPrinter printer({});
    const ResultsFolder results;
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    std::string text;
    shaketune::compare_printer_belts(klipper, {.output_directory = results.path}, kIgnore,
                                     [&text](std::string_view result) { text += result; });
    CAPTURE(text);
    CHECK(text.starts_with("Belts\nSimilarity 100.0 %, excellent"));
    CHECK(results.graph_count() == 1);
    check_restored(printer);
}

TEST_CASE("a complete vibrations profile") {
    const SimulatedPrinter printer({});
    const ResultsFolder results;
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    std::string text;
    shaketune::profile_printer_vibrations(
        klipper,
        {.output_directory = results.path, .test = {.max_speed = 62.0, .speed_increment = 20.0}},
        kIgnore, [&text](std::string_view result) { text += result; });
    CHECK(text.find("Symmetry of the motors") != std::string::npos);
    CHECK(results.graph_count() == 1);
    CHECK(printer.max_speed == 300.0);
    CHECK(printer.lowest_nozzle >= 1.0);
}

TEST_CASE("a complete axes map calibration of a sensor with capital letters") {
    const SimulatedPrinter printer(
        {.accelerometer = "adxl345 Head",
         .printer_axis_by_reading = {{{0.0, 1.0, 0.0}, {0.0, 0.0, -1.0}, {-1.0, 0.0, 0.0}}}});
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    std::string text;
    shaketune::calibrate_axes_map(klipper, {},
                                  [&text](std::string_view result) { text += result; });
    CHECK(text.find("axes_map: -z, x, -y\n") != std::string::npos);
    check_restored(printer);
}

TEST_CASE("a frequency is held with and without a graph") {
    const SimulatedPrinter printer({});
    const ResultsFolder results;
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    shaketune::StaticFrequencySettings settings{.axis = "a",
                                                .frequency_hz = 56.0,
                                                .duration_seconds = 3.0,
                                                .output_directory = results.path};
    shaketune::hold_static_frequency(klipper, settings, kIgnore);
    CHECK_FALSE(std::filesystem::exists(results.path));
    settings.with_graph = true;
    shaketune::hold_static_frequency(klipper, settings, kIgnore);
    CHECK(results.graph_count() == 1);
    CHECK(printer.position[0] == doctest::Approx(150.0));
    CHECK(printer.position[1] == doctest::Approx(150.0));
    check_restored(printer);
    settings.duration_seconds = 3600.0;
    CHECK_THROWS_WITH_AS(shaketune::hold_static_frequency(klipper, settings, kIgnore),
                         doctest::Contains("300 seconds at most"), std::runtime_error);
}
