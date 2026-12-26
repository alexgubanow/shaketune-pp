#include "macro_service.hpp"

#include <fmt/format.h>
#include <malloc.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <exception>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

namespace shaketune {
namespace {

constexpr std::string_view kShaperMethod = "shaketune_axes_shaper_calibration";
constexpr std::string_view kBeltsMethod = "shaketune_compare_belts";
constexpr std::string_view kAxesMapMethod = "shaketune_axes_map_calibration";
constexpr std::string_view kVibrationsMethod = "shaketune_create_vibrations_profile";
constexpr std::string_view kStaticFrequencyMethod = "shaketune_excitate_axis_at_freq";
constexpr std::string_view kMessageMacro = "_SHAKETUNE_MESSAGE";
constexpr std::chrono::seconds kReconnectDelay{2};

std::optional<double> positive_number(const nlohmann::json& parameters, const std::string& name) {
    const std::string text = parameters.value(name, "");
    if (text.empty()) {
        return std::nullopt;
    }
    double value = 0.0;
    const std::from_chars_result result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || !(value > 0.0)) {
        throw std::runtime_error(fmt::format("{} must be a positive number, not {}", name, text));
    }
    return value;
}

double number_or(const nlohmann::json& parameters, const std::string& name, double usual) {
    return positive_number(parameters, name).value_or(usual);
}

std::string lower_case(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char letter) {
        return static_cast<char>(std::tolower(letter));
    });
    return text;
}

std::string axes_to_test(const nlohmann::json& parameters) {
    const std::string axis = lower_case(parameters.value("AXIS", "all"));
    if (axis == "all") {
        return "xy";
    }
    if (axis == "x" || axis == "y") {
        return axis;
    }
    throw std::runtime_error(fmt::format("AXIS must be x, y or all, not {}", axis));
}

void show_in_console(KlipperClient& klipper, std::string_view text) {
    std::istringstream lines{std::string(text)};
    std::string line;
    std::string script;
    while (std::getline(lines, line)) {
        std::ranges::replace(line, '"', '\'');
        script += fmt::format("{} TEXT=\"{}\"\n", kMessageMacro, line);
    }
    klipper.run_gcode(script);
}

void return_free_memory_to_system() {
    ::malloc_trim(0);
}

ResonanceTestSettings test_settings(const nlohmann::json& parameters) {
    ResonanceTestSettings settings;
    settings.start_frequency_hz = positive_number(parameters, "FREQ_START");
    settings.end_frequency_hz = positive_number(parameters, "FREQ_END");
    settings.hertz_per_second = positive_number(parameters, "HZ_PER_SEC");
    settings.acceleration_per_hertz = positive_number(parameters, "ACCEL_PER_HZ");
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
    ShaperCalibrationSettings settings;
    settings.axes = axes_to_test(macro_parameters);
    settings.output_directory = service.results_directory / "input_shaper";
    settings.theme = service.theme;
    settings.square_corner_velocity = positive_number(macro_parameters, "SCV");
    settings.max_smoothing = positive_number(macro_parameters, "MAX_SMOOTHING");
    settings.test = test_settings(macro_parameters);
    return settings;
}

BeltsComparisonSettings belts_settings_from_macro(const nlohmann::json& macro_parameters,
                                                  const MacroServiceSettings& service) {
    BeltsComparisonSettings settings;
    settings.output_directory = service.results_directory / "belts";
    settings.theme = service.theme;
    settings.test = test_settings(macro_parameters);
    return settings;
}

AxesMapCalibrationSettings axes_map_settings_from_macro(const nlohmann::json& macro_parameters) {
    AxesMapCalibrationSettings settings;
    settings.height_mm = number_or(macro_parameters, "Z_HEIGHT", settings.height_mm);
    settings.speed = number_or(macro_parameters, "SPEED", settings.speed);
    settings.acceleration = number_or(macro_parameters, "ACCEL", settings.acceleration);
    settings.travel_speed = number_or(macro_parameters, "TRAVEL_SPEED", settings.travel_speed);
    return settings;
}

VibrationsProfileSettings vibrations_settings_from_macro(const nlohmann::json& macro_parameters,
                                                         const MacroServiceSettings& service) {
    VibrationsProfileSettings settings;
    settings.output_directory = service.results_directory / "vibrations";
    settings.theme = service.theme;
    VibrationsTestSettings& test = settings.test;
    test.size_mm = number_or(macro_parameters, "SIZE", test.size_mm);
    test.height_mm = number_or(macro_parameters, "Z_HEIGHT", test.height_mm);
    test.max_speed = number_or(macro_parameters, "MAX_SPEED", test.max_speed);
    test.speed_increment = number_or(macro_parameters, "SPEED_INCREMENT", test.speed_increment);
    test.acceleration = number_or(macro_parameters, "ACCEL", test.acceleration);
    test.travel_speed = number_or(macro_parameters, "TRAVEL_SPEED", test.travel_speed);
    return settings;
}

StaticFrequencySettings static_frequency_settings_from_macro(const nlohmann::json& macro_parameters,
                                                             const MacroServiceSettings& service) {
    StaticFrequencySettings settings;
    settings.axis = lower_case(macro_parameters.value("AXIS", settings.axis));
    settings.frequency_hz = number_or(macro_parameters, "FREQUENCY", settings.frequency_hz);
    settings.duration_seconds = number_or(macro_parameters, "DURATION", settings.duration_seconds);
    settings.acceleration_per_hertz = positive_number(macro_parameters, "ACCEL_PER_HZ");
    settings.height_mm = positive_number(macro_parameters, "Z_HEIGHT");
    settings.travel_speed = number_or(macro_parameters, "TRAVEL_SPEED", settings.travel_speed);
    settings.with_graph = macro_parameters.value("CREATE_GRAPH", "0") == "1";
    settings.output_directory = service.results_directory / "static_frequency";
    settings.theme = service.theme;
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
    while (true) {
        try {
            KlipperClient klipper(settings.klipper_socket);
            std::cout << "connected to Klipper" << std::endl;
            serve_macros_until_disconnected(klipper, settings);
        } catch (const std::exception& error) {
            std::cerr << error.what() << std::endl;
        }
        std::this_thread::sleep_for(kReconnectDelay);
    }
}

}
