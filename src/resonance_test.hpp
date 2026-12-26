#pragma once
#include <functional>
#include <optional>
#include <string_view>

#include "klipper_client.hpp"
#include "printer_state.hpp"
#include "recording.hpp"

namespace shaketune {

struct ResonanceTestSettings {
    std::optional<double> start_frequency_hz;
    std::optional<double> end_frequency_hz;
    std::optional<double> hertz_per_second;
    std::optional<double> acceleration_per_hertz;
    std::optional<double> sweeping_period_seconds;
    std::optional<double> height_mm;
    std::optional<double> travel_speed;
};

AccelerometerRecording run_resonance_test(const KlipperClient& klipper, const PrinterState& printer,
                                          const ResonanceTestTarget& target,
                                          const ResonanceTestSettings& settings,
                                          const std::function<void(std::string_view)>& on_progress);

}
