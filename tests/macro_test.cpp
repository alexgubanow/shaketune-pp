#include <doctest/doctest.h>

#include <filesystem>
#include <nlohmann/json.hpp>
#include <stdexcept>

#include "input_shaping.hpp"
#include "macro_service.hpp"

TEST_CASE("macro parameters become settings") {
    const shaketune::MacroServiceSettings service{.klipper_socket = {},
                                                  .results_directory = "results"};
    const shaketune::ShaperCalibrationSettings defaults =
        shaketune::shaper_settings_from_macro(nlohmann::json::object(), service);
    CHECK(defaults.axes == "xy");
    CHECK(defaults.output_directory == std::filesystem::path("results") / "input_shaper");
    CHECK_FALSE(defaults.test.hertz_per_second);

    const shaketune::ShaperCalibrationSettings chosen = shaketune::shaper_settings_from_macro(
        {{"AXIS", "X"}, {"HZ_PER_SEC", "2"}, {"FREQ_END", ""}, {"SCV", "7.5"}}, service);
    CHECK(chosen.axes == "x");
    CHECK(chosen.test.hertz_per_second == 2.0);
    CHECK_FALSE(chosen.test.end_frequency_hz);
    CHECK(chosen.square_corner_velocity == 7.5);

    const shaketune::BeltsComparisonSettings belts =
        shaketune::belts_settings_from_macro({{"HZ_PER_SEC", "4"}}, service);
    CHECK(belts.test.hertz_per_second == 4.0);
    CHECK(belts.output_directory == std::filesystem::path("results") / "belts");

    const shaketune::VibrationsProfileSettings vibrations =
        shaketune::vibrations_settings_from_macro({{"MAX_SPEED", "120"}, {"SIZE", ""}}, service);
    CHECK(vibrations.test.max_speed == 120.0);
    CHECK(vibrations.test.size_mm == 100.0);
    CHECK(vibrations.output_directory == std::filesystem::path("results") / "vibrations");

    const shaketune::StaticFrequencySettings vibration =
        shaketune::static_frequency_settings_from_macro(
            {{"AXIS", "B"}, {"FREQUENCY", "56"}, {"DURATION", ""}, {"CREATE_GRAPH", "1"}}, service);
    CHECK(vibration.axis == "b");
    CHECK(vibration.frequency_hz == 56.0);
    CHECK(vibration.duration_seconds == 30.0);
    CHECK(vibration.with_graph);

    CHECK_THROWS_WITH_AS(shaketune::shaper_settings_from_macro({{"AXIS", "z"}}, service),
                         "AXIS must be x, y or all, not z", std::runtime_error);
    CHECK_THROWS_WITH_AS(shaketune::shaper_settings_from_macro({{"SCV", "fast"}}, service),
                         "SCV must be a positive number, not fast", std::runtime_error);
}

TEST_CASE("wrong macro parameters are refused") {
    const shaketune::MacroServiceSettings service{};
    CHECK_THROWS_WITH_AS(shaketune::belts_settings_from_macro({{"HZ_PER_SECOND", "4"}}, service),
                         "unknown parameter HZ_PER_SECOND, this macro has ACCEL_PER_HZ, FREQ_END, "
                         "FREQ_START, HZ_PER_SEC, TRAVEL_SPEED, Z_HEIGHT",
                         std::runtime_error);
    CHECK_THROWS_AS(shaketune::belts_settings_from_macro({{"HZ_PER_SEC", "inf"}}, service),
                    std::runtime_error);
    CHECK_THROWS_WITH_AS(
        shaketune::static_frequency_settings_from_macro({{"CREATE_GRAPH", "yes"}}, service),
        "CREATE_GRAPH must be 0 or 1, not yes", std::runtime_error);
    CHECK(shaketune::belts_settings_from_macro({{"Z_HEIGHT", "30"}}, service).test.height_mm ==
          30.0);
}

TEST_CASE("other text in the console does not reach the input shaper") {
    const shaketune::InputShapingCommands commands = shaketune::input_shaping_commands_from_report(
        "// probe:open T:20.1\n// shaper_type_x:mzv shaper_freq_x:58.200 "
        "damping_ratio_x:0.100000\n");
    CHECK(commands.restore ==
          "SET_INPUT_SHAPER SHAPER_TYPE_X=mzv SHAPER_FREQ_X=58.200 DAMPING_RATIO_X=0.100000");
}
