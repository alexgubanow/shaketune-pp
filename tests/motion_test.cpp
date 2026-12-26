#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "gcode_motion.hpp"
#include "input_shaping.hpp"
#include "vibration_sweep.hpp"

namespace {

shaketune::VibrationSweep klipper_default_sweep() {
    return {.start_frequency_hz = 5.0,
            .end_frequency_hz = 135.0,
            .hertz_per_second = 1.0,
            .acceleration_per_hertz = 60.0,
            .sweeping_acceleration = 400.0,
            .sweeping_period_seconds = 1.2};
}

constexpr double kShortestMoveOfKlipper = 1e-9;

struct PlannedMove {
    double distance = 0.0;
    double top_speed = 0.0;
    double acceleration = 0.0;
};

double number_after(const std::string& line, char letter) {
    const std::size_t position = line.find(letter);
    double value = 0.0;
    std::from_chars(line.data() + position + 1, line.data() + line.size(), value);
    return value;
}

std::vector<PlannedMove> moves_of(const shaketune::GcodeMotion& motion) {
    std::vector<PlannedMove> moves;
    double acceleration = 0.0;
    for (const shaketune::GcodeChunk& chunk : motion.chunks) {
        std::istringstream lines(chunk.script);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.starts_with("M204")) {
                acceleration = number_after(line, 'S');
            } else if (line.starts_with("G4")) {
                moves.push_back({});
            } else if (std::abs(number_after(line, 'X')) >= kShortestMoveOfKlipper) {
                moves.push_back(
                    {number_after(line, 'X'), number_after(line, 'F') / 60.0, acceleration});
            }
        }
    }
    return moves;
}

double seconds_as_planned_by_klipper(const std::vector<PlannedMove>& moves) {
    std::vector<double> start_speed(moves.size() + 1, 0.0);
    for (std::size_t index = 1; index < moves.size(); ++index) {
        const PlannedMove& previous = moves[index - 1];
        const PlannedMove& next = moves[index];
        if (previous.distance * next.distance > 0.0) {
            const double reachable =
                std::sqrt(start_speed[index - 1] * start_speed[index - 1] +
                          2.0 * previous.acceleration * std::abs(previous.distance));
            start_speed[index] = std::min({previous.top_speed, next.top_speed, reachable});
        }
    }
    double seconds = 0.0;
    for (std::size_t index = moves.size(); index-- > 0;) {
        const PlannedMove& move = moves[index];
        const double end = start_speed[index + 1];
        const double gain = 2.0 * move.acceleration * std::abs(move.distance);
        start_speed[index] = std::min(start_speed[index], std::sqrt(end * end + gain));
    }
    for (std::size_t index = 0; index < moves.size(); ++index) {
        const PlannedMove& move = moves[index];
        if (move.distance == 0.0) {
            continue;
        }
        const double start = start_speed[index];
        const double end = start_speed[index + 1];
        const double gain = 2.0 * move.acceleration * std::abs(move.distance);
        const double top =
            std::min(move.top_speed, std::sqrt((start * start + end * end + gain) / 2.0));
        const double ramps = (2.0 * top * top - start * start - end * end) / 2.0;
        const double cruise = std::max(0.0, std::abs(move.distance) - ramps / move.acceleration);
        seconds += (2.0 * top - start - end) / move.acceleration + cruise / top;
    }
    return seconds;
}

}

TEST_CASE("the sweep follows the generator of Klipper") {
    const std::vector<shaketune::AccelerationPhase> phases =
        shaketune::plan_vibration_sweep(klipper_default_sweep());
    CHECK(phases[0].acceleration == doctest::Approx(700.0));
    CHECK(phases[0].duration_seconds == doctest::Approx(0.05));
    CHECK(phases[1].acceleration == doctest::Approx(100.0));
    double seconds = 0.0;
    double speed = 0.0;
    double position = 0.0;
    double farthest = 0.0;
    for (const shaketune::AccelerationPhase& phase : phases) {
        const double duration = phase.duration_seconds;
        position += speed * duration + phase.acceleration * duration * duration / 2.0;
        speed += phase.acceleration * duration;
        seconds += duration;
        farthest = std::max(farthest, std::abs(position));
    }
    CHECK(seconds == doctest::Approx(130.0).epsilon(0.001));
    CHECK(farthest < 30.0);
}

TEST_CASE("Klipper runs the G-code in the planned time") {
    for (const double sweeping_period : {0.0, 1.2}) {
        CAPTURE(sweeping_period);
        shaketune::VibrationSweep sweep = klipper_default_sweep();
        sweep.sweeping_period_seconds = sweeping_period;
        const shaketune::GcodeMotion motion = shaketune::translate_to_gcode(
            shaketune::plan_vibration_sweep(sweep), {1.0, 0.0, 0.0}, 3000.0);
        CHECK(motion.duration_seconds > 129.0);
        CHECK(seconds_as_planned_by_klipper(moves_of(motion)) ==
              doctest::Approx(motion.duration_seconds).epsilon(1e-6));
    }
}

TEST_CASE("a speed below its neighbours is held for a moment") {
    const std::vector<shaketune::AccelerationPhase> phases{
        {1.0, 10.0, 5.0}, {0.5, -10.0, 5.0}, {1.0, 10.0, 5.0}};
    const std::vector<PlannedMove> moves =
        moves_of(shaketune::translate_to_gcode(phases, {1.0, 0.0, 0.0}, 100.0));
    REQUIRE(moves.size() == 5);
    CHECK(moves[2].top_speed == doctest::Approx(5.0));
    CHECK(moves[2].distance == doctest::Approx(5e-7));
}

TEST_CASE("the input shaper is turned off and put back") {
    const shaketune::InputShapingCommands commands = shaketune::input_shaping_commands_from_report(
        "// shaper_type_x:mzv shaper_freq_x:58.200 damping_ratio_x:0.100000\n"
        "// shaper_type_y:ei shaper_freq_y:41.000 damping_ratio_y:0.050000\n");
    CHECK(commands.turn_off == "SET_INPUT_SHAPER SHAPER_FREQ_X=0 SHAPER_FREQ_Y=0");
    CHECK(commands.restore ==
          "SET_INPUT_SHAPER SHAPER_TYPE_X=mzv SHAPER_FREQ_X=58.200 DAMPING_RATIO_X=0.100000 "
          "SHAPER_TYPE_Y=ei SHAPER_FREQ_Y=41.000 DAMPING_RATIO_Y=0.050000");
    CHECK_THROWS(shaketune::input_shaping_commands_from_report("// unknown command"));
}
