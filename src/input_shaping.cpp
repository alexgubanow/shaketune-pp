#include "input_shaping.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>

#include "text.hpp"

namespace shaketune {
namespace {

constexpr std::string_view kReportCommand = "SET_INPUT_SHAPER";
constexpr std::string_view kFrequencyKey = "SHAPER_FREQ_";

constexpr std::string_view kTypeKey = "SHAPER_TYPE_";
constexpr std::string_view kDampingKey = "DAMPING_RATIO_";

bool is_shaper_setting(std::string_view key) {
    return std::ranges::any_of(std::array{kTypeKey, kFrequencyKey, kDampingKey},
                               [key](std::string_view known) {
                                   return key.starts_with(known) && key.size() == known.size() + 1;
                               });
}

}

InputShapingCommands input_shaping_commands_from_report(std::string_view report) {
    InputShapingCommands commands{.turn_off = std::string(kReportCommand),
                                  .restore = std::string(kReportCommand)};
    bool has_frequency = false;
    std::istringstream words{std::string(report)};
    std::string word;
    while (words >> word) {
        const std::size_t separator = word.find(':');
        if (separator == std::string::npos) {
            continue;
        }
        const std::string key = upper_case(std::string_view(word).substr(0, separator));
        if (!is_shaper_setting(key)) {
            continue;
        }
        commands.restore += fmt::format(" {}={}", key, word.substr(separator + 1));
        if (key.starts_with(kFrequencyKey)) {
            commands.turn_off += fmt::format(" {}=0", key);
            has_frequency = true;
        }
    }
    if (!has_frequency) {
        throw std::runtime_error("cannot tell how to turn the input shaper off");
    }
    return commands;
}

InputShapingCommands query_input_shaping(const KlipperClient& klipper) {
    std::string report;
    KlipperClient console = klipper.connect_again();
    console.subscribe_to_console([&report](std::string_view line) {
        report += line;
        report += '\n';
    });
    console.run_gcode(kReportCommand);
    return input_shaping_commands_from_report(report);
}

}
