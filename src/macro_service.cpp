#include "macro_service.hpp"

#include <fmt/format.h>
#include <malloc.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "macro_parameters.hpp"

namespace shaketune {
namespace {

constexpr std::string_view kShaperMethod = "shaketune_axes_shaper_calibration";
constexpr std::string_view kBeltsMethod = "shaketune_compare_belts";
constexpr std::string_view kAxesMapMethod = "shaketune_axes_map_calibration";
constexpr std::string_view kVibrationsMethod = "shaketune_create_vibrations_profile";
constexpr std::string_view kStaticFrequencyMethod = "shaketune_excitate_axis_at_freq";
constexpr std::string_view kMessageMacro = "_SHAKETUNE_MESSAGE";
constexpr std::chrono::seconds kReconnectDelay{2};

std::string axes_to_test(const std::string& axis) {
    if (axis == "all") {
        return "xy";
    }
    if (axis == "x" || axis == "y") {
        return axis;
    }
    throw std::runtime_error(fmt::format("AXIS must be x, y or all, not {}", axis));
}

std::string without_gcode_syntax(std::string text) {
    std::ranges::replace(text, '"', '\'');
    std::ranges::replace(text, ';', ',');
    std::ranges::replace(text, '\\', '/');
    return text;
}

void show_in_console(KlipperClient& klipper, std::string_view text) {
    std::istringstream lines{std::string(text)};
    std::string line;
    std::string script;
    while (std::getline(lines, line)) {
        script += fmt::format("{} TEXT=\"{}\"\n", kMessageMacro, without_gcode_syntax(line));
    }
    klipper.run_gcode(script);
}

void return_free_memory_to_system() {
    ::malloc_trim(0);
}

ResonanceTestSettings test_settings(MacroParameters& parameters) {
    ResonanceTestSettings settings;
    settings.start_frequency_hz = parameters.positive_number("FREQ_START");
    settings.end_frequency_hz = parameters.positive_number("FREQ_END");
    settings.hertz_per_second = parameters.positive_number("HZ_PER_SEC");
    settings.acceleration_per_hertz = parameters.positive_number("ACCEL_PER_HZ");
    settings.height_mm = parameters.positive_number("Z_HEIGHT");
    settings.travel_speed = parameters.positive_number("TRAVEL_SPEED");
    return settings;
}

void run_macro(KlipperClient& klipper, const RemoteCall& call,
               const MacroServiceSettings& settings) {
    try {
        const nlohmann::json& parameters = call.parameters.at("parameters");
        const auto ignore_progress = [](std::string_view) {
        };
        const auto show = [&klipper](std::string_view text) {
            show_in_console(klipper, text);
        };
        if (call.method == kBeltsMethod) {
            const BeltsComparisonSettings comparison =
                belts_settings_from_macro(parameters, settings);
            show_in_console(klipper, "Shake&Tune++: comparing the belts");
            compare_printer_belts(klipper, comparison, ignore_progress, show);
        } else if (call.method == kAxesMapMethod) {
            show_in_console(klipper, "Shake&Tune++: finding the axes map of the accelerometer");
            calibrate_axes_map(klipper, axes_map_settings_from_macro(parameters), show);
        } else if (call.method == kStaticFrequencyMethod) {
            const StaticFrequencySettings vibration =
                static_frequency_settings_from_macro(parameters, settings);
            show_in_console(
                klipper,
                fmt::format("Shake&Tune++: holding axis {} at {:.1f} Hz for {:.0f} s",
                            vibration.axis, vibration.frequency_hz, vibration.duration_seconds));
            hold_static_frequency(klipper, vibration, show);
        } else if (call.method == kVibrationsMethod) {
            const VibrationsProfileSettings profile =
                vibrations_settings_from_macro(parameters, settings);
            show_in_console(klipper, "Shake&Tune++: measuring the vibrations of the motors");
            profile_printer_vibrations(klipper, profile, show, show);
        } else {
            const ShaperCalibrationSettings calibration =
                shaper_settings_from_macro(parameters, settings);
            show_in_console(klipper, "Shake&Tune++: measuring the input shapers");
            calibrate_shapers(klipper, calibration, ignore_progress, show);
        }
        show_in_console(klipper, "Shake&Tune++: done");
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << std::endl;
        show_in_console(klipper, fmt::format("Shake&Tune++ error: {}", error.what()));
    }
}

}

ShaperCalibrationSettings shaper_settings_from_macro(const nlohmann::json& macro_parameters,
                                                     const MacroServiceSettings& service) {
    MacroParameters parameters(macro_parameters);
    ShaperCalibrationSettings settings;
    settings.axes = axes_to_test(parameters.lower_case_text("AXIS", "all"));
    settings.output_directory = service.results_directory / "input_shaper";
    settings.theme = service.theme;
    settings.square_corner_velocity = parameters.positive_number("SCV");
    settings.max_smoothing = parameters.positive_number("MAX_SMOOTHING");
    settings.test = test_settings(parameters);
    parameters.require_no_unknown();
    return settings;
}

BeltsComparisonSettings belts_settings_from_macro(const nlohmann::json& macro_parameters,
                                                  const MacroServiceSettings& service) {
    MacroParameters parameters(macro_parameters);
    BeltsComparisonSettings settings;
    settings.output_directory = service.results_directory / "belts";
    settings.theme = service.theme;
    settings.test = test_settings(parameters);
    parameters.require_no_unknown();
    return settings;
}

AxesMapCalibrationSettings axes_map_settings_from_macro(const nlohmann::json& macro_parameters) {
    MacroParameters parameters(macro_parameters);
    AxesMapCalibrationSettings settings;
    settings.height_mm = parameters.positive_number_or("Z_HEIGHT", settings.height_mm);
    settings.speed = parameters.positive_number_or("SPEED", settings.speed);
    settings.acceleration = parameters.positive_number_or("ACCEL", settings.acceleration);
    settings.travel_speed = parameters.positive_number_or("TRAVEL_SPEED", settings.travel_speed);
    parameters.require_no_unknown();
    return settings;
}

VibrationsProfileSettings vibrations_settings_from_macro(const nlohmann::json& macro_parameters,
                                                         const MacroServiceSettings& service) {
    MacroParameters parameters(macro_parameters);
    VibrationsProfileSettings settings;
    settings.output_directory = service.results_directory / "vibrations";
    settings.theme = service.theme;
    VibrationsTestSettings& test = settings.test;
    test.size_mm = parameters.positive_number_or("SIZE", test.size_mm);
    test.height_mm = parameters.positive_number_or("Z_HEIGHT", test.height_mm);
    test.max_speed = parameters.positive_number_or("MAX_SPEED", test.max_speed);
    test.speed_increment = parameters.positive_number_or("SPEED_INCREMENT", test.speed_increment);
    test.acceleration = parameters.positive_number_or("ACCEL", test.acceleration);
    test.travel_speed = parameters.positive_number_or("TRAVEL_SPEED", test.travel_speed);
    parameters.require_no_unknown();
    return settings;
}

StaticFrequencySettings static_frequency_settings_from_macro(const nlohmann::json& macro_parameters,
                                                             const MacroServiceSettings& service) {
    MacroParameters parameters(macro_parameters);
    StaticFrequencySettings settings;
    settings.axis = parameters.lower_case_text("AXIS", settings.axis);
    settings.frequency_hz = parameters.positive_number_or("FREQUENCY", settings.frequency_hz);
    settings.duration_seconds =
        parameters.positive_number_or("DURATION", settings.duration_seconds);
    settings.acceleration_per_hertz = parameters.positive_number("ACCEL_PER_HZ");
    settings.height_mm = parameters.positive_number("Z_HEIGHT");
    settings.travel_speed = parameters.positive_number_or("TRAVEL_SPEED", settings.travel_speed);
    settings.with_graph = parameters.flag("CREATE_GRAPH");
    settings.output_directory = service.results_directory / "static_frequency";
    settings.theme = service.theme;
    parameters.require_no_unknown();
    return settings;
}

void serve_macros_until_disconnected(KlipperClient& klipper, const MacroServiceSettings& settings) {
    klipper.register_remote_method(kShaperMethod);
    klipper.register_remote_method(kBeltsMethod);
    klipper.register_remote_method(kVibrationsMethod);
    klipper.register_remote_method(kAxesMapMethod);
    klipper.register_remote_method(kStaticFrequencyMethod);
    while (true) {
        run_macro(klipper, klipper.wait_for_remote_call(), settings);
        return_free_memory_to_system();
    }
}

void serve_macros_forever(const MacroServiceSettings& settings) {
    std::string last_error;
    while (true) {
        try {
            KlipperClient klipper(settings.klipper_socket);
            std::cout << "connected to Klipper" << std::endl;
            last_error.clear();
            serve_macros_until_disconnected(klipper, settings);
        } catch (const std::exception& error) {
            if (error.what() != last_error) {
                last_error = error.what();
                std::cerr << last_error << std::endl;
            }
        }
        std::this_thread::sleep_for(kReconnectDelay);
    }
}

}
