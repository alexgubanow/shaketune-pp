#pragma once
#include <filesystem>
#include <nlohmann/json.hpp>

#include "klipper_client.hpp"
#include "shaper_calibration.hpp"

namespace shaketune {

struct MacroServiceSettings {
    std::filesystem::path klipper_socket;
    std::filesystem::path shaper_output_directory;
    GraphTheme theme = GraphTheme::Dark;
};

ShaperCalibrationSettings shaper_settings_from_macro(const nlohmann::json& macro_parameters,
                                                     const MacroServiceSettings& service);

void serve_macros_until_disconnected(KlipperClient& klipper, const MacroServiceSettings& settings);

[[noreturn]] void serve_macros_forever(const MacroServiceSettings& settings);

}
