#include "vibration_recordings.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace shaketune {
namespace {

std::string motor_prefix(std::size_t motor) {
    return fmt::format("motor{}_", motor + 1);
}

std::optional<double> speed_from_name(const std::filesystem::path& file, std::size_t motor) {
    const std::string prefix = motor_prefix(motor);
    const std::string stem = file.stem().string();
    if (file.extension() != ".csv" || !stem.starts_with(prefix)) {
        return std::nullopt;
    }
    const std::string_view number = std::string_view(stem).substr(prefix.size());
    double speed = 0.0;
    const std::from_chars_result result =
        std::from_chars(number.data(), number.data() + number.size(), speed);
    if (result.ec != std::errc{} || result.ptr != number.data() + number.size()) {
        return std::nullopt;
    }
    return speed;
}

}

std::filesystem::path vibration_recording_name(std::size_t motor, double speed) {
    return fmt::format("{}{:g}.csv", motor_prefix(motor), speed);
}

std::array<std::vector<SpeedVibrations>, 2> load_vibrations(
    const std::filesystem::path& folder, const VibrationsAnalysisSettings& settings) {
    std::array<std::vector<SpeedVibrations>, 2> by_motor;
    for (std::size_t motor = 0; motor < by_motor.size(); ++motor) {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(folder)) {
            if (const std::optional<double> speed = speed_from_name(entry.path(), motor)) {
                by_motor[motor].push_back(
                    measure_vibrations(load_klipper_csv(entry.path()), *speed, settings));
            }
        }
        std::ranges::sort(by_motor[motor], {}, &SpeedVibrations::speed);
    }
    return by_motor;
}

}
