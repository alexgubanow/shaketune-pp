#pragma once
#include <filesystem>
#include <functional>
#include <string_view>

#include "graph_theme.hpp"
#include "klipper_client.hpp"
#include "vibrations_test.hpp"

namespace shaketune {

struct VibrationsProfileSettings {
    std::filesystem::path output_directory;
    GraphTheme theme = GraphTheme::Dark;
    bool keep_recordings = false;
    VibrationsTestSettings test;
};

void profile_printer_vibrations(KlipperClient& klipper, VibrationsProfileSettings settings,
                                const std::function<void(std::string_view)>& on_test_progress,
                                const std::function<void(std::string_view)>& on_result);

}
