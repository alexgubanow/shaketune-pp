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

std::string axes_to_test(const nlohmann::json& parameters) {
    std::string axis = parameters.value("AXIS", "all");
    std::ranges::transform(axis, axis.begin(), [](unsigned char letter) {
        return static_cast<char>(std::tolower(letter));
    });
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
        const auto show_result = [&klipper](std::string_view result) {
            show_in_console(klipper, result);
        };
        if (call.method == kBeltsMethod) {
            const BeltsComparisonSettings comparison =
                belts_settings_from_macro(parameters, settings);
            show_in_console(klipper, "Shake&Tune++: comparing the belts");
            compare_printer_belts(klipper, comparison, ignore_progress, show_result);
        } else {
            const ShaperCalibrationSettings calibration =
                shaper_settings_from_macro(parameters, settings);
            show_in_console(klipper, "Shake&Tune++: measuring the input shapers");
            calibrate_shapers(klipper, calibration, ignore_progress, show_result);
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

void serve_macros_until_disconnected(KlipperClient& klipper, const MacroServiceSettings& settings) {
    klipper.register_remote_method(kShaperMethod);
    klipper.register_remote_method(kBeltsMethod);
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
