#pragma once
#include <filesystem>
#include <functional>
#include <string_view>

#include "belts_report.hpp"
#include "graph_theme.hpp"
#include "klipper_client.hpp"
#include "resonance_test.hpp"

namespace shaketune {

struct BeltsComparisonSettings {
    std::filesystem::path output_directory;
    GraphTheme theme = GraphTheme::Dark;
    bool keep_recordings = false;
    BeltsAnalysisSettings analysis;
    ResonanceTestSettings test;
};

void compare_printer_belts(KlipperClient& klipper, const BeltsComparisonSettings& settings,
                           const std::function<void(std::string_view)>& on_test_progress,
                           const std::function<void(std::string_view)>& on_result);

}
