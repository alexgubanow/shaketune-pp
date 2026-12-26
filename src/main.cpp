#include <fmt/format.h>

#include <CLI/CLI11.hpp>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <string_view>

#include "klipper_client.hpp"
#include "macro_service.hpp"
#include "recording.hpp"
#include "shaper_calibration.hpp"
#include "shaper_graph.hpp"
#include "shaper_report.hpp"

namespace {

struct AnalyzeArguments {
    std::filesystem::path recording_file;
    std::filesystem::path graph_file;
    std::filesystem::path json_file;
    shaketune::GraphTheme theme = shaketune::GraphTheme::Dark;
    shaketune::ShaperAnalysisSettings analysis;
};

struct MeasureArguments {
    std::filesystem::path klipper_socket;
    shaketune::ShaperCalibrationSettings calibration;
};

std::filesystem::path printer_data_directory() {
    const char* const home = std::getenv("HOME");
    return std::filesystem::path(home ? home : ".") / "printer_data";
}

std::filesystem::path default_klipper_socket() {
    return printer_data_directory() / "comms" / "klippy.sock";
}

std::filesystem::path default_shaper_output_directory() {
    return printer_data_directory() / "config" / "ShakeTune_results" / "input_shaper";
}

void analyze(const AnalyzeArguments& arguments) {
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

void measure(const MeasureArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    const auto print_line = [](std::string_view line) {
        std::cout << line << std::endl;
    };
    shaketune::calibrate_shapers(klipper, arguments.calibration, print_line, print_line);
}

void add_theme_option(CLI::App& command, shaketune::GraphTheme& theme) {
    const std::map<std::string, shaketune::GraphTheme> themes{
        {"dark", shaketune::GraphTheme::Dark}, {"light", shaketune::GraphTheme::Light}};
    command.add_option("--theme", theme, "Look of the graph")
        ->transform(CLI::CheckedTransformer(themes))
        ->type_name("dark|light")
        ->option_text("dark|light");
}

void add_analyze_command(CLI::App& app, AnalyzeArguments& arguments) {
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
    command.callback([&arguments] { analyze(arguments); });
}

void add_measure_command(CLI::App& app, MeasureArguments& arguments) {
    shaketune::ShaperCalibrationSettings& calibration = arguments.calibration;
    arguments.klipper_socket = default_klipper_socket();
    calibration.output_directory = default_shaper_output_directory();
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
    command
        .add_option("--freq-start", calibration.test.start_frequency_hz,
                    "First frequency tested [Hz]")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--freq-end", calibration.test.end_frequency_hz, "Last frequency tested [Hz]")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--hz-per-sec", calibration.test.hertz_per_second,
                    "Speed of the sweep, default: 8")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--accel-per-hz", calibration.test.acceleration_per_hertz,
                    "Strength of the test")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--sweeping-period", calibration.test.sweeping_period_seconds,
                    "Period of the slow movement under the vibration [s], 0 turns it off")
        ->check(CLI::NonNegativeNumber);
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
    command.callback([&arguments] { measure(arguments); });
}

void add_serve_command(CLI::App& app, shaketune::MacroServiceSettings& settings) {
    settings.klipper_socket = default_klipper_socket();
    settings.shaper_output_directory = default_shaper_output_directory();
    CLI::App& command =
        *app.add_subcommand("serve", "Wait for the macros of klipper/shaketune.cfg");
    command.add_option("--socket", settings.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command
        .add_option("--output-dir", settings.shaper_output_directory,
                    "Folder for the shaper graphs")
        ->capture_default_str();
    add_theme_option(command, settings.theme);
    command.callback([&settings] { shaketune::serve_macros_forever(settings); });
}

}

int main(int argc, char** argv) {
    CLI::App app{"Shake&Tune++: input shaper calibration for Klipper"};
    app.require_subcommand(1);
    AnalyzeArguments analyze_arguments;
    MeasureArguments measure_arguments;
    shaketune::MacroServiceSettings service_settings;
    add_analyze_command(app, analyze_arguments);
    add_measure_command(app, measure_arguments);
    add_serve_command(app, service_settings);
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
