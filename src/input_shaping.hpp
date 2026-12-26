#pragma once
#include <string>
#include <string_view>

#include "klipper_client.hpp"

namespace shaketune {

struct InputShapingCommands {
    std::string turn_off;
    std::string restore;
};

InputShapingCommands input_shaping_commands_from_report(std::string_view report);

InputShapingCommands query_input_shaping(const KlipperClient& klipper);

}
