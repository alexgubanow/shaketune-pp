#pragma once
#include <filesystem>
#include <nlohmann/json.hpp>

#include "axes_map_calibration.hpp"
#include "belts_comparison.hpp"
#include "klipper_client.hpp"
#include "shaper_calibration.hpp"
#include "static_frequency_test.hpp"
#include "vibrations_profile.hpp"

namespace shaketune {

struct MacroServiceSettings {
    std::filesystem::path klipper_socket;
    std::filesystem::path results_directory;
    GraphTheme theme = GraphTheme::Dark;
};

ShaperCalibrationSettings shaper_settings_from_macro(const nlohmann::json& macro_parameters,
                                                     const MacroServiceSettings& service);

BeltsComparisonSettings belts_settings_from_macro(const nlohmann::json& macro_parameters,
                                                  const MacroServiceSettings& service);

AxesMapCalibrationSettings axes_map_settings_from_macro(const nlohmann::json& macro_parameters);

VibrationsProfileSettings vibrations_settings_from_macro(const nlohmann::json& macro_parameters,
                                                         const MacroServiceSettings& service);

StaticFrequencySettings static_frequency_settings_from_macro(const nlohmann::json& macro_parameters,
                                                             const MacroServiceSettings& service);

void serve_macros_until_disconnected(KlipperClient& klipper, const MacroServiceSettings& settings);

[[noreturn]] void serve_macros_forever(const MacroServiceSettings& settings);

}
