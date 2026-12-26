#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "graph_theme.hpp"
#include "klipper_client.hpp"
#include "static_frequency_report.hpp"

namespace shaketune {

struct StaticFrequencySettings {
    std::string axis = "x";
    double frequency_hz = 25.0;
    double duration_seconds = 30.0;
    std::optional<double> acceleration_per_hertz;
    std::optional<double> height_mm;
    double travel_speed = 120.0;
    bool with_graph = false;
    std::filesystem::path output_directory;
    GraphTheme theme = GraphTheme::Dark;
    StaticFrequencyAnalysisSettings analysis;
};

void hold_static_frequency(KlipperClient& klipper, const StaticFrequencySettings& settings,
                           const std::function<void(std::string_view)>& on_result);

}
