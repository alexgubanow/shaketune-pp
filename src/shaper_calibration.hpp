#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "klipper_client.hpp"
#include "resonance_test.hpp"
#include "shaper_graph.hpp"
#include "shaper_report.hpp"

namespace shaketune {

struct ShaperCalibrationSettings {
    std::string axes = "xy";
    std::filesystem::path output_directory;
    GraphTheme theme = GraphTheme::Dark;
    std::optional<double> square_corner_velocity;
    std::optional<double> max_smoothing;
    double max_frequency_hz = 200.0;
    bool keep_recordings = false;
    ResonanceTestSettings test;
};

void calibrate_shapers(KlipperClient& klipper, const ShaperCalibrationSettings& settings,
                       const std::function<void(std::string_view)>& on_test_progress,
                       const std::function<void(std::string_view)>& on_result);

}
