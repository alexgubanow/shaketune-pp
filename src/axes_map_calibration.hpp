#pragma once
#include <functional>
#include <string_view>

#include "klipper_client.hpp"

namespace shaketune {

struct AxesMapCalibrationSettings {
    double height_mm = 20.0;
    double speed = 80.0;
    double acceleration = 1500.0;
    double travel_speed = 120.0;
};

void calibrate_axes_map(KlipperClient& klipper, const AxesMapCalibrationSettings& settings,
                        const std::function<void(std::string_view)>& on_result);

}
