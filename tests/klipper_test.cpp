#include <doctest/doctest.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "fake_klipper.hpp"
#include "file_descriptor.hpp"
#include "gcode_motion.hpp"
#include "klipper_client.hpp"
#include "macro_service.hpp"
#include "resonance_test.hpp"

namespace {

nlohmann::json sample_batch(const nlohmann::json& samples) {
    return {{"subscription", 1}, {"params", {{"data", samples}}}};
}

nlohmann::json tester_section() {
    return {{"min_freq", 5.0},
            {"max_freq", 135.0},
            {"hz_per_sec", 1.0},
            {"accel_per_hz", 60.0},
            {"move_speed", 50.0},
            {"accel_chip", "adxl345"},
            {"accel_chip_y", "adxl345 bed"},
            {"probe_points", {{150.0, 150.0, 20.0}}}};
}

nlohmann::json console_line(std::string_view text) {
    return {{"subscription", 1}, {"params", {{"response", text}}}};
}

}

TEST_CASE("the printer state is queried") {
    std::string print_state = "paused";
    const FakeKlipper server([&print_state](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{
            success(request, {{"status",
                               {{"toolhead",
                                 {{"homed_axes", "xyz"},
                                  {"square_corner_velocity", 7.5},
                                  {"axis_minimum", {0.0, 10.0, -5.0, 0.0}},
                                  {"axis_maximum", {220.0, 230.0, 250.0, 0.0}}}},
                                {"print_stats", {{"state", print_state}}},
                                {"configfile",
                                 {{"settings",
                                   {{"printer", {{"kinematics", "corexy"}}},
                                    {"adxl345", {{"axes_map", {"-y", "x", "z"}}}},
                                    {"resonance_tester", tester_section()}}}}}}}})};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    const shaketune::PrinterState paused = shaketune::query_printer(klipper);
    CHECK(paused.homed_axes == "xyz");
    CHECK(paused.kinematics == "corexy");
    CHECK(paused.square_corner_velocity == 7.5);
    CHECK(paused.has_unfinished_print);
    CHECK(paused.bed_center_xy == std::array{110.0, 120.0});
    CHECK(shaketune::to_config_text(paused.tester.axes_map_x) == "-y, x, z");
    CHECK(paused.tester.accelerometer_y == "adxl345 bed");
    CHECK(paused.tester.accelerometer_x == "adxl345");
    CHECK(paused.tester.sweep.end_frequency_hz == 135.0);
    print_state = "complete";
    CHECK_FALSE(shaketune::query_printer(klipper).has_unfinished_print);
}

TEST_CASE("errors of Klipper are passed on") {
    const FakeKlipper server([](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{
            {{"id", request["id"]}, {"error", {{"message", "Must home axis first"}}}}};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(klipper.run_gcode("G1 X10"), "Klipper: Must home axis first",
                         std::runtime_error);
}

TEST_CASE("a printer that is not ready is refused") {
    const FakeKlipper server([](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{
            success(request, {{"state", "shutdown"}, {"state_message", "Timer too close"}})};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(shaketune::require_printer_ready(klipper),
                         "the printer is not ready: Timer too close", std::runtime_error);
}

TEST_CASE("a lost connection is an error") {
    const FakeKlipper server([](const nlohmann::json&) { return std::vector<nlohmann::json>{}; });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(klipper.run_gcode("M400"), "Klipper closed the connection",
                         std::runtime_error);
}

TEST_CASE("a silent Klipper is given up on") {
    const FakeKlipper server([](const nlohmann::json&) {
        return std::vector<nlohmann::json>{{{"id", 999}, {"result", nlohmann::json::object()}}};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    klipper.set_silence_limit(std::chrono::milliseconds(50));
    CHECK_THROWS_WITH_AS(klipper.run_gcode("M400"), "Klipper does not answer", std::runtime_error);
}

TEST_CASE("a missing Klipper is an error") {
    std::filesystem::remove(FakeKlipper::socket_file());
    CHECK_THROWS_AS(shaketune::KlipperClient{FakeKlipper::socket_file()}, std::system_error);
}

TEST_CASE("a resonance test shakes with G-code and keeps the samples itself") {
    const shaketune::PrinterState printer{.homed_axes = "xyz",
                                          .has_input_shaper = true,
                                          .tester = {.sweep = {.start_frequency_hz = 5.0,
                                                               .end_frequency_hz = 6.0,
                                                               .hertz_per_second = 1.0,
                                                               .acceleration_per_hertz = 60.0},
                                                     .position_xyz = std::array{150.0, 150.0, 20.0},
                                                     .travel_speed = 50.0,
                                                     .accelerometer_x = "lis3dh",
                                                     .accelerometer_y = "adxl345 bed"}};
    const shaketune::ResonanceTestTarget target{.direction_xyz = {0.0, 1.0, 0.0},
                                                .accelerometer = printer.tester.accelerometer_y};
    const double planned_seconds =
        shaketune::translate_to_gcode(shaketune::plan_vibration_sweep(printer.tester.sweep),
                                      {0.0, 1.0, 0.0}, 3000.0)
            .duration_seconds;
    shaketune::ResonanceTestSettings settings;
    settings.hertz_per_second = 1.0;
    double standstill_noise = 100.0;
    int stall_count_after_motion = 0;
    double print_time = 100.0;
    int stall_count = 0;
    std::vector<std::string> scripts;
    const FakeKlipper server([&](const nlohmann::json& request) {
        const std::string method = request["method"];
        const nlohmann::json done = success(request, nlohmann::json::object());
        if (method == "objects/query") {
            return std::vector<nlohmann::json>{
                success(request, {{"status",
                                   {{"toolhead",
                                     {{"max_velocity", 300.0},
                                      {"max_accel", 3000.0},
                                      {"minimum_cruise_ratio", 0.5},
                                      {"axis_minimum", {0.0, 0.0, 0.0, 0.0}},
                                      {"axis_maximum", {300.0, 300.0, 250.0, 0.0}},
                                      {"print_time", print_time},
                                      {"stalls", stall_count}}},
                                    {"gcode_move",
                                     {{"position", {10.0, 10.0, 5.1, 0.0}},
                                      {"gcode_position", {10.0, 10.0, 5.0, 0.0}}}}}}})};
        }
        if (method == "adxl345/dump_adxl345") {
            CHECK(request["params"]["sensor"] == "bed");
            return std::vector<nlohmann::json>{
                done,
                sample_batch({{99.5, standstill_noise, 1, 1}, {100.0, -standstill_noise, 1, 1}})};
        }
        if (method != "gcode/script") {
            return std::vector<nlohmann::json>{done};
        }
        scripts.push_back(request["params"]["script"]);
        if (scripts.back() == "M400") {
            print_time = 100.2 + planned_seconds;
            stall_count = stall_count_after_motion;
            return std::vector<nlohmann::json>{
                sample_batch({{100.1, 1, 1, 1}, {100.5, 2, 3, 4}, {101.0, 5, 6, 7}}),
                sample_batch({{102.0, 1, 1, 1}}), done};
        }
        if (scripts.back() == "SET_INPUT_SHAPER") {
            return std::vector<nlohmann::json>{
                console_line("// shaper_type_x:mzv shaper_freq_x:58.200 damping_ratio_x:0.100000"),
                done};
        }
        return std::vector<nlohmann::json>{done};
    });
    const shaketune::KlipperClient klipper(FakeKlipper::socket_file());

    SUBCASE("undisturbed") {
        const shaketune::AccelerometerRecording recording = shaketune::run_resonance_test(
            klipper, printer, target, settings, [](std::string_view) {});
        CHECK(recording.time_seconds == std::vector<double>{100.5, 101.0});
        CHECK(recording.acceleration_xyz[2] == std::vector<double>{4.0, 7.0});
        CHECK(scripts[3].find("G1 X150.000000 Y150.000000 Z19.900000 F3000.000") !=
              std::string::npos);
        CHECK(scripts[2] == "SET_INPUT_SHAPER SHAPER_FREQ_X=0");
        CHECK(scripts[7].find("G1 Y") != std::string::npos);
        CHECK(scripts[7].find('X') == std::string::npos);
    }
    SUBCASE("the accelerometer is noisy") {
        standstill_noise = 9000.0;
        CHECK_THROWS_AS(shaketune::run_resonance_test(klipper, printer, target, settings,
                                                      [](std::string_view) {}),
                        std::runtime_error);
        CHECK(scripts[scripts.size() - 2] == "G4 P1000\nM400");
    }
    SUBCASE("Klipper ran out of moves") {
        stall_count_after_motion = 1;
        CHECK_THROWS_AS(shaketune::run_resonance_test(klipper, printer, target, settings,
                                                      [](std::string_view) {}),
                        std::runtime_error);
    }
    CHECK(scripts.back() ==
          "SET_VELOCITY_LIMIT VELOCITY=300.000 ACCEL=3000.000 MINIMUM_CRUISE_RATIO=0.500\n"
          "RESTORE_GCODE_STATE NAME=SHAKETUNE\n"
          "SET_INPUT_SHAPER SHAPER_TYPE_X=mzv SHAPER_FREQ_X=58.200 DAMPING_RATIO_X=0.100000");
}

TEST_CASE("macro calls are kept until they are asked for") {
    const FakeKlipper server([](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{
            {{"remote_method", "tune"}, {"params", {{"parameters", {{"AXIS", "X"}}}}}},
            success(request, nlohmann::json::object())};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    klipper.register_remote_method("tune");
    const shaketune::RemoteCall call = klipper.wait_for_remote_call();
    CHECK(call.method == "tune");
    CHECK(call.parameters["parameters"]["AXIS"] == "X");
}

TEST_CASE("a stop ends the wait for Klipper") {
    const FakeKlipper server([](const nlohmann::json& request) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return std::vector<nlohmann::json>{success(request, nlohmann::json::object())};
    });
    std::array<int, 2> pipe_ends{};
    REQUIRE(::pipe(pipe_ends.data()) == 0);
    const shaketune::FileDescriptor stop(pipe_ends[0]);
    const shaketune::FileDescriptor stop_sender(pipe_ends[1]);
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    klipper.stop_when_readable(stop);
    klipper.run_gcode("M400");
    REQUIRE(::write(stop_sender.get(), "x", 1) == 1);
    CHECK_THROWS_AS(klipper.run_gcode("M400"), shaketune::StopRequested);
}
