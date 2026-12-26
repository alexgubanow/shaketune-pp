#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

#include "klipper_client.hpp"
#include "resonance_test.hpp"
#include "vibrations_report.hpp"

namespace shaketune {

struct VibrationsTestSettings {
    double size_mm = 100.0;
    double height_mm = 20.0;
    double max_speed = 200.0;
    double speed_increment = 2.0;
    double acceleration = 3000.0;
    double travel_speed = 120.0;
    std::optional<std::filesystem::path> recordings_folder;
    VibrationsAnalysisSettings analysis;
};

struct SpeedTest {
    double speed = 0.0;
    double distance_mm = 0.0;
    int round_trips = 0;
};

std::vector<SpeedTest> plan_speed_tests(const VibrationsTestSettings& settings);

double seconds_of(const SpeedTest& test, double acceleration);

MotorLayout motor_layout(const PrinterState& printer);

std::array<std::vector<SpeedVibrations>, 2> run_vibrations_test(
    const KlipperClient& klipper, const PrinterState& printer,
    const VibrationsTestSettings& settings,
    const std::function<void(std::string_view)>& on_progress);

}
