#include <fmt/format.h>

#include <CLI/CLI11.hpp>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <string_view>

#include "axes_map_calibration.hpp"
#include "belts_comparison.hpp"
#include "belts_graph.hpp"
#include "belts_report.hpp"
#include "klipper_client.hpp"
#include "licences.hpp"
#include "macro_service.hpp"
#include "recording.hpp"
#include "shaper_calibration.hpp"
#include "shaper_graph.hpp"
#include "shaper_report.hpp"
#include "static_frequency_test.hpp"
#include "vibration_recordings.hpp"
#include "vibrations_graph.hpp"
#include "vibrations_profile.hpp"
#include "vibrations_report.hpp"

namespace {

struct AnalyzeShaperArguments {
    std::filesystem::path recording_file;
    std::filesystem::path graph_file;
    std::filesystem::path json_file;
    shaketune::GraphTheme theme = shaketune::GraphTheme::Dark;
    shaketune::ShaperAnalysisSettings analysis;
};

struct AnalyzeBeltsArguments {
    std::filesystem::path belt_a_file;
    std::filesystem::path belt_b_file;
    std::filesystem::path graph_file;
    std::filesystem::path json_file;
    shaketune::GraphTheme theme = shaketune::GraphTheme::Dark;
    shaketune::BeltsAnalysisSettings analysis;
};

struct AnalyzeVibrationsArguments {
    std::filesystem::path recordings_folder;
    std::filesystem::path graph_file;
    std::filesystem::path json_file;
    shaketune::GraphTheme theme = shaketune::GraphTheme::Dark;
    shaketune::MotorLayout layout = shaketune::MotorLayout::CoreXY;
    shaketune::VibrationsAnalysisSettings analysis;
};

struct MeasureVibrationsArguments {
    std::filesystem::path klipper_socket;
    shaketune::VibrationsProfileSettings profile;
};

struct MeasureAxesMapArguments {
    std::filesystem::path klipper_socket;
    shaketune::AxesMapCalibrationSettings calibration;
};

struct HoldFrequencyArguments {
    std::filesystem::path klipper_socket;
    shaketune::StaticFrequencySettings vibration;
};

struct MeasureShaperArguments {
    std::filesystem::path klipper_socket;
    shaketune::ShaperCalibrationSettings calibration;
};

struct MeasureBeltsArguments {
    std::filesystem::path klipper_socket;
    shaketune::BeltsComparisonSettings comparison;
};

std::filesystem::path printer_data_directory() {
    const char* const home = std::getenv("HOME");
    return std::filesystem::path(home ? home : ".") / "printer_data";
}

std::filesystem::path default_klipper_socket() {
    return printer_data_directory() / "comms" / "klippy.sock";
}

std::filesystem::path default_results_directory() {
    return printer_data_directory() / "config" / "ShakeTune_results";
}

void analyze_shaper(const AnalyzeShaperArguments& arguments) {
    const shaketune::ShaperReport report = shaketune::analyze_shaper(
        shaketune::load_klipper_csv(arguments.recording_file), arguments.analysis);
    std::cout << shaketune::describe(report);
    if (!arguments.json_file.empty()) {
        shaketune::save_json(arguments.json_file, report);
    }
    if (!arguments.graph_file.empty()) {
        shaketune::save_shaper_graph(
            arguments.graph_file, report,
            fmt::format("Input shaper calibration: {}", arguments.recording_file.stem().string()),
            arguments.theme);
    }
}

void analyze_belts(const AnalyzeBeltsArguments& arguments) {
    const shaketune::BeltsReport report = shaketune::compare_belts(
        shaketune::load_klipper_csv(arguments.belt_a_file),
        shaketune::load_klipper_csv(arguments.belt_b_file), arguments.analysis);
    std::cout << shaketune::describe(report);
    if (!arguments.json_file.empty()) {
        shaketune::save_json(arguments.json_file, report);
    }
    if (!arguments.graph_file.empty()) {
        shaketune::save_belts_graph(
            arguments.graph_file, report,
            fmt::format("Belts comparison: {}", arguments.belt_a_file.stem().string()),
            arguments.theme);
    }
}

void analyze_vibrations(const AnalyzeVibrationsArguments& arguments) {
    const shaketune::VibrationsReport report = shaketune::analyze_vibrations(
        shaketune::load_vibrations(arguments.recordings_folder, arguments.analysis),
        arguments.layout);
    std::cout << shaketune::describe(report);
    if (!arguments.json_file.empty()) {
        shaketune::save_json(arguments.json_file, report);
    }
    if (!arguments.graph_file.empty()) {
        shaketune::save_vibrations_graph(
            arguments.graph_file, report,
            fmt::format("Vibrations: {}", arguments.recordings_folder.filename().string()),
            arguments.theme);
    }
}

void print_line(std::string_view line) {
    std::cout << line << std::endl;
}

void measure_shaper(const MeasureShaperArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    shaketune::calibrate_shapers(klipper, arguments.calibration, print_line, print_line);
}

void measure_belts(const MeasureBeltsArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    shaketune::compare_printer_belts(klipper, arguments.comparison, print_line, print_line);
}

void measure_axes_map(const MeasureAxesMapArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    shaketune::calibrate_axes_map(klipper, arguments.calibration, print_line);
}

void hold_frequency(const HoldFrequencyArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    shaketune::hold_static_frequency(klipper, arguments.vibration, print_line);
}

void measure_vibrations(const MeasureVibrationsArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    shaketune::profile_printer_vibrations(klipper, arguments.profile, print_line, print_line);
}

void add_theme_option(CLI::App& command, shaketune::GraphTheme& theme) {
    const std::map<std::string, shaketune::GraphTheme> themes{
        {"dark", shaketune::GraphTheme::Dark}, {"light", shaketune::GraphTheme::Light}};
    command.add_option("--theme", theme, "Look of the graph")
        ->transform(CLI::CheckedTransformer(themes))
        ->type_name("dark|light")
        ->option_text("dark|light");
}

void add_test_options(CLI::App& command, shaketune::ResonanceTestSettings& test) {
    command.add_option("--freq-start", test.start_frequency_hz, "First frequency tested [Hz]")
        ->check(CLI::PositiveNumber);
    command.add_option("--freq-end", test.end_frequency_hz, "Last frequency tested [Hz]")
        ->check(CLI::PositiveNumber);
    command.add_option("--hz-per-sec", test.hertz_per_second, "Speed of the sweep, default: 8")
        ->check(CLI::PositiveNumber);
    command.add_option("--accel-per-hz", test.acceleration_per_hertz, "Strength of the test")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--z-height", test.height_mm,
                    "Height of the nozzle [mm], default: probe_points")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--travel-speed", test.travel_speed,
                    "Speed to the start [mm/s], default: the printer's")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--sweeping-period", test.sweeping_period_seconds,
                    "Period of the slow movement under the vibration [s], 0 turns it off")
        ->check(CLI::NonNegativeNumber);
}

void add_analyze_shaper_command(CLI::App& app, AnalyzeShaperArguments& arguments) {
    CLI::App& command = *app.add_subcommand("shaper", "Find the best input shaper in a recording");
    command.add_option("recording", arguments.recording_file, "Klipper raw_data CSV file")
        ->required()
        ->check(CLI::ExistingFile);
    command.add_option("--graph", arguments.graph_file, "Graph to write: .png, .svg or .pdf");
    command.add_option("--json", arguments.json_file, "Results to write as JSON");
    command
        .add_option("--scv", arguments.analysis.square_corner_velocity,
                    "Square corner velocity [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command
        .add_option("--max-smoothing", arguments.analysis.max_smoothing,
                    "Largest smoothing allowed")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--max-freq", arguments.analysis.max_frequency_hz,
                    "Highest frequency shown [Hz]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command
        .add_option("--window-steps", arguments.analysis.steps_per_window,
                    "Steps that a window of the spectrum takes to pass, Klipper uses 2")
        ->check(CLI::Range(2, 64))
        ->capture_default_str();
    add_theme_option(command, arguments.theme);
    command.callback([&arguments] { analyze_shaper(arguments); });
}

void add_analyze_belts_command(CLI::App& app, AnalyzeBeltsArguments& arguments) {
    CLI::App& command = *app.add_subcommand("belts", "Compare the recordings of two belts");
    command.add_option("belt-a", arguments.belt_a_file, "Klipper raw_data CSV file of belt A")
        ->required()
        ->check(CLI::ExistingFile);
    command.add_option("belt-b", arguments.belt_b_file, "Klipper raw_data CSV file of belt B")
        ->required()
        ->check(CLI::ExistingFile);
    command.add_option("--graph", arguments.graph_file, "Graph to write: .png, .svg or .pdf");
    command.add_option("--json", arguments.json_file, "Results to write as JSON");
    command
        .add_option("--max-freq", arguments.analysis.max_frequency_hz,
                    "Highest frequency shown [Hz]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command
        .add_option("--window-steps", arguments.analysis.steps_per_window,
                    "Steps that a window of the spectrum takes to pass, Klipper uses 2")
        ->check(CLI::Range(2, 64))
        ->capture_default_str();
    add_theme_option(command, arguments.theme);
    command.callback([&arguments] { analyze_belts(arguments); });
}

void add_analyze_vibrations_command(CLI::App& app, AnalyzeVibrationsArguments& arguments) {
    const std::map<std::string, shaketune::MotorLayout> layouts{
        {"cartesian", shaketune::MotorLayout::Cartesian},
        {"corexy", shaketune::MotorLayout::CoreXY}};
    CLI::App& command =
        *app.add_subcommand("vibrations", "Find quiet speeds in the recordings of a folder");
    command
        .add_option("folder", arguments.recordings_folder,
                    "Folder with motor1_<speed>.csv and motor2_<speed>.csv")
        ->required()
        ->check(CLI::ExistingDirectory);
    command.add_option("--graph", arguments.graph_file, "Graph to write: .png, .svg or .pdf");
    command.add_option("--json", arguments.json_file, "Results to write as JSON");
    command.add_option("--kinematics", arguments.layout, "Which way the motors move the head")
        ->transform(CLI::CheckedTransformer(layouts))
        ->type_name("corexy|cartesian")
        ->option_text("corexy|cartesian");
    command
        .add_option("--window-steps", arguments.analysis.steps_per_window,
                    "Steps that a window of the spectrum takes to pass, Klipper uses 2")
        ->check(CLI::Range(2, 64))
        ->capture_default_str();
    add_theme_option(command, arguments.theme);
    command.callback([&arguments] { analyze_vibrations(arguments); });
}

void add_measure_belts_command(CLI::App& app, MeasureBeltsArguments& arguments) {
    shaketune::BeltsComparisonSettings& comparison = arguments.comparison;
    arguments.klipper_socket = default_klipper_socket();
    comparison.output_directory = default_results_directory() / "belts";
    CLI::App& command =
        *app.add_subcommand("measure-belts", "Shake a CoreXY printer and compare its belts");
    command.add_option("--socket", arguments.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--output-dir", comparison.output_directory, "Folder for the graphs")
        ->capture_default_str();
    command.add_flag("--keep-recordings", comparison.keep_recordings,
                     "Save the samples as CSV next to the graphs");
    add_test_options(command, comparison.test);
    add_theme_option(command, comparison.theme);
    command.callback([&arguments] { measure_belts(arguments); });
}

void add_measure_vibrations_command(CLI::App& app, MeasureVibrationsArguments& arguments) {
    shaketune::VibrationsProfileSettings& profile = arguments.profile;
    shaketune::VibrationsTestSettings& test = profile.test;
    arguments.klipper_socket = default_klipper_socket();
    profile.output_directory = default_results_directory() / "vibrations";
    CLI::App& command =
        *app.add_subcommand("measure-vibrations", "Move at many speeds and find the quiet ones");
    command.add_option("--socket", arguments.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--output-dir", profile.output_directory, "Folder for the graphs")
        ->capture_default_str();
    command.add_flag("--keep-recordings", profile.keep_recordings,
                     "Save the samples as CSV next to the graphs");
    command.add_option("--size", test.size_mm, "Length of the movements [mm]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--z-height", test.height_mm, "Height of the nozzle [mm]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--max-speed", test.max_speed, "Fastest speed tested [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--speed-increment", test.speed_increment, "Step between speeds [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--accel", test.acceleration, "Acceleration [mm/s^2]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--travel-speed", test.travel_speed, "Speed between the tests [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    add_theme_option(command, profile.theme);
    command.callback([&arguments] { measure_vibrations(arguments); });
}

void add_measure_axes_map_command(CLI::App& app, MeasureAxesMapArguments& arguments) {
    shaketune::AxesMapCalibrationSettings& calibration = arguments.calibration;
    arguments.klipper_socket = default_klipper_socket();
    CLI::App& command =
        *app.add_subcommand("measure-axes-map", "Find how the accelerometer is mounted");
    command.add_option("--socket", arguments.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--z-height", calibration.height_mm, "Height of the nozzle [mm]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--speed", calibration.speed, "Speed of the movements [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--accel", calibration.acceleration, "Acceleration [mm/s^2]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command
        .add_option("--travel-speed", calibration.travel_speed,
                    "Speed to the center of the bed [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.callback([&arguments] { measure_axes_map(arguments); });
}

void add_hold_frequency_command(CLI::App& app, HoldFrequencyArguments& arguments) {
    shaketune::StaticFrequencySettings& vibration = arguments.vibration;
    arguments.klipper_socket = default_klipper_socket();
    vibration.output_directory = default_results_directory() / "static_frequency";
    CLI::App& command =
        *app.add_subcommand("hold-frequency", "Shake at one frequency to find what rattles");
    command.add_option("--socket", arguments.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--axis", vibration.axis, "x, y, a or b")
        ->check(CLI::IsMember({"x", "y", "a", "b"}))
        ->capture_default_str();
    command.add_option("--frequency", vibration.frequency_hz, "Frequency [Hz]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--duration", vibration.duration_seconds, "How long [s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command
        .add_option("--accel-per-hz", vibration.acceleration_per_hertz, "Strength of the vibration")
        ->check(CLI::PositiveNumber);
    command.add_option("--z-height", vibration.height_mm, "Height of the nozzle [mm]")
        ->check(CLI::PositiveNumber);
    command.add_option("--travel-speed", vibration.travel_speed, "Speed to the start [mm/s]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_flag("--graph", vibration.with_graph, "Record the vibration and save a graph");
    command.add_option("--output-dir", vibration.output_directory, "Folder for the graph")
        ->capture_default_str();
    add_theme_option(command, vibration.theme);
    command.callback([&arguments] { hold_frequency(arguments); });
}

void add_measure_shaper_command(CLI::App& app, MeasureShaperArguments& arguments) {
    shaketune::ShaperCalibrationSettings& calibration = arguments.calibration;
    arguments.klipper_socket = default_klipper_socket();
    calibration.output_directory = default_results_directory() / "input_shaper";
    CLI::App& command =
        *app.add_subcommand("measure-shaper", "Shake the printer and find the best input shapers");
    command.add_option("--axis", calibration.axes, "x, y or xy")
        ->check(CLI::IsMember({"x", "y", "xy"}))
        ->capture_default_str();
    command.add_option("--socket", arguments.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--output-dir", calibration.output_directory, "Folder for the graphs")
        ->capture_default_str();
    command.add_flag("--keep-recordings", calibration.keep_recordings,
                     "Save the samples as CSV next to the graphs");
    add_test_options(command, calibration.test);
    command
        .add_option("--scv", calibration.square_corner_velocity,
                    "Square corner velocity [mm/s], default: the printer's")
        ->check(CLI::PositiveNumber);
    command.add_option("--max-smoothing", calibration.max_smoothing, "Largest smoothing allowed")
        ->check(CLI::PositiveNumber);
    command.add_option("--max-freq", calibration.max_frequency_hz, "Highest frequency shown [Hz]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    add_theme_option(command, calibration.theme);
    command.callback([&arguments] { measure_shaper(arguments); });
}

void add_serve_command(CLI::App& app, shaketune::MacroServiceSettings& settings) {
    settings.klipper_socket = default_klipper_socket();
    settings.results_directory = default_results_directory();
    CLI::App& command =
        *app.add_subcommand("serve", "Wait for the macros of klipper/shaketune.cfg");
    command.add_option("--socket", settings.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--output-dir", settings.results_directory, "Folder for the graphs")
        ->capture_default_str();
    add_theme_option(command, settings.theme);
    command.callback([&settings] { shaketune::serve_macros_forever(settings); });
}

}

int main(int argc, char** argv) {
    CLI::App app{"Shake&Tune++: input shaper, belt and vibration tests for Klipper"};
    app.set_version_flag("--version", SHAKETUNE_VERSION);
    app.require_subcommand(1);
    AnalyzeShaperArguments analyze_shaper_arguments;
    AnalyzeBeltsArguments analyze_belts_arguments;
    AnalyzeVibrationsArguments analyze_vibrations_arguments;
    MeasureShaperArguments measure_shaper_arguments;
    MeasureBeltsArguments measure_belts_arguments;
    MeasureVibrationsArguments measure_vibrations_arguments;
    MeasureAxesMapArguments measure_axes_map_arguments;
    HoldFrequencyArguments hold_frequency_arguments;
    shaketune::MacroServiceSettings service_settings;
    add_analyze_shaper_command(app, analyze_shaper_arguments);
    add_analyze_belts_command(app, analyze_belts_arguments);
    add_analyze_vibrations_command(app, analyze_vibrations_arguments);
    add_measure_shaper_command(app, measure_shaper_arguments);
    add_measure_belts_command(app, measure_belts_arguments);
    add_measure_vibrations_command(app, measure_vibrations_arguments);
    add_measure_axes_map_command(app, measure_axes_map_arguments);
    add_hold_frequency_command(app, hold_frequency_arguments);
    add_serve_command(app, service_settings);
    app.add_subcommand("licences", "Show the licences of this program and its libraries")
        ->callback([] { shaketune::write_licences(std::cout); });
    try {
        app.parse(argc, argv);
        return EXIT_SUCCESS;
    } catch (const CLI::ParseError& error) {
        return app.exit(error);
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
