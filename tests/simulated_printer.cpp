#include "simulated_printer.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>

#include "text.hpp"

namespace {

constexpr double kSampleSeconds = 1.0 / 1600.0;

double number(const std::string& text) {
    double value = 0.0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

std::map<std::string, std::string> named_parameters(std::istringstream& words) {
    std::map<std::string, std::string> parameters;
    std::string word;
    while (words >> word) {
        const std::size_t separator = word.find('=');
        parameters[word.substr(0, separator)] = word.substr(separator + 1);
    }
    return parameters;
}

double dot(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

}

SimulatedPrinter::SimulatedPrinter(const Setup& setup)
    : setup_(setup), klipper_([this](const nlohmann::json& request) { return answer(request); }) {}

std::vector<nlohmann::json> SimulatedPrinter::answer(const nlohmann::json& request) {
    const std::string method = request.at("method");
    nlohmann::json result = nlohmann::json::object();
    if (method == "info") {
        result = {{"state", "ready"}};
    } else if (method == "objects/query") {
        result = {{"status", status()}};
    } else if (method == "gcode/subscribe_output") {
        has_console_ = true;
    } else if (method.ends_with("/dump_adxl345")) {
        sampling_connection_ = request.at("connection");
        phases_.clear();
        sampled_until_ = print_time_;
    } else if (method == "gcode/script") {
        std::istringstream lines(request.at("params").at("script").get<std::string>());
        std::string line;
        while (std::getline(lines, line)) {
            run_line(line);
        }
    }
    std::vector<nlohmann::json> answers =
        method == "gcode/script" ? std::exchange(console_, {}) : std::vector<nlohmann::json>{};
    if (method == "gcode/script" && sampling_connection_ == request.at("connection")) {
        std::ranges::copy(new_samples(), std::back_inserter(answers));
    }
    answers.push_back(success(request, result));
    return answers;
}

nlohmann::json SimulatedPrinter::status() const {
    const nlohmann::json settings{
        {"printer", {{"kinematics", setup_.kinematics}}},
        {"input_shaper", nlohmann::json::object()},
        {shaketune::lower_case(setup_.accelerometer), {{"axes_map", {"x", "y", "z"}}}},
        {"resonance_tester",
         {{"min_freq", 5.0},
          {"max_freq", 100.0},
          {"accel_per_hz", 60.0},
          {"move_speed", 50.0},
          {"accel_chip", setup_.accelerometer},
          {"probe_points", {setup_.probe_point}}}}};
    return {{"configfile", {{"settings", settings}}},
            {"toolhead",
             {{"homed_axes", "xyz"},
              {"square_corner_velocity", 5.0},
              {"max_velocity", max_speed},
              {"max_accel", max_acceleration},
              {"minimum_cruise_ratio", 0.5},
              {"axis_minimum", {-10.0, -10.0, -5.0, 0.0}},
              {"axis_maximum", {310.0, 310.0, 250.0, 0.0}},
              {"print_time", print_time_},
              {"stalls", 0}}},
            {"gcode_move", {{"position", position}, {"gcode_position", position}}}};
}

void SimulatedPrinter::run_line(const std::string& line) {
    std::istringstream words(line);
    std::string command;
    words >> command;
    if (command == "SET_VELOCITY_LIMIT") {
        const std::map<std::string, std::string> parameters = named_parameters(words);
        max_speed = number(parameters.at("VELOCITY"));
        max_acceleration = number(parameters.at("ACCEL"));
        return;
    }
    if (command == "SET_INPUT_SHAPER") {
        const std::map<std::string, std::string> changes = named_parameters(words);
        for (const auto& [name, value] : changes) {
            shaper[name] = value;
        }
        std::string report = "//";
        for (const auto& [name, value] : shaper) {
            report += " " + shaketune::lower_case(name) + ":" + value;
        }
        if (has_console_ && changes.empty()) {
            for (const std::string& text : {std::string("// probe: open bed:60.1"), report}) {
                console_.push_back({{"subscription", 1}, {"params", {{"response", text}}}});
            }
        }
        return;
    }
    if (command == "RESTORE_GCODE_STATE" || command == "G90") {
        is_relative_ = false;
        return;
    }
    std::map<char, double> numbers;
    std::string word;
    while (words >> word) {
        numbers[word.front()] = number(word.substr(1));
    }
    if (command == "G91") {
        is_relative_ = true;
    } else if (command == "M204") {
        max_acceleration = numbers.at('S');
    } else if (command == "G1") {
        queue_move(numbers);
    } else if (command == "G4") {
        finish_moves();
        run_for(numbers.at('P') / 1000.0, {}, 0.0);
    } else if (command == "M400") {
        finish_moves();
    }
}

void SimulatedPrinter::queue_move(const std::map<char, double>& words) {
    if (words.contains('F')) {
        feed_speed_ = words.at('F') / 60.0;
    }
    std::array<double, 3> way{};
    for (std::size_t axis = 0; axis < way.size(); ++axis) {
        if (words.contains("XYZ"[axis])) {
            way[axis] = words.at("XYZ"[axis]) - (is_relative_ ? 0.0 : position[axis]);
        }
        position[axis] += way[axis];
    }
    lowest_nozzle = std::min(lowest_nozzle, position[2]);
    shaper_frequency_during_motion = number(shaper.at("SHAPER_FREQ_X"));
    const double distance = std::sqrt(dot(way, way));
    if (distance < 1e-9) {
        return;
    }
    if (distance > 1.0) {
        visited.push_back(position);
    }
    queue_.push_back({.direction = {way[0] / distance, way[1] / distance, way[2] / distance},
                      .distance = distance,
                      .top_speed = std::min(feed_speed_, max_speed),
                      .acceleration = max_acceleration});
}

void SimulatedPrinter::finish_moves() {
    const std::vector<Move> moves = std::exchange(queue_, {});
    std::vector<double> start_speed(moves.size() + 1, 0.0);
    for (std::size_t index = 1; index < moves.size(); ++index) {
        const Move& previous = moves[index - 1];
        if (dot(previous.direction, moves[index].direction) > 0.999) {
            const double reachable = std::sqrt(start_speed[index - 1] * start_speed[index - 1] +
                                               2.0 * previous.acceleration * previous.distance);
            start_speed[index] = std::min({previous.top_speed, moves[index].top_speed, reachable});
        }
    }
    for (std::size_t index = moves.size(); index-- > 0;) {
        const double end = start_speed[index + 1];
        const double gain = 2.0 * moves[index].acceleration * moves[index].distance;
        start_speed[index] = std::min(start_speed[index], std::sqrt(end * end + gain));
    }
    for (std::size_t index = 0; index < moves.size(); ++index) {
        const Move& move = moves[index];
        const double start = start_speed[index];
        const double end = start_speed[index + 1];
        const double gain = 2.0 * move.acceleration * move.distance;
        const double top =
            std::min(move.top_speed, std::sqrt((start * start + end * end + gain) / 2.0));
        const double ramps =
            (2.0 * top * top - start * start - end * end) / (2.0 * move.acceleration);
        run_for((top - start) / move.acceleration, move.direction, move.acceleration);
        run_for(std::max(0.0, move.distance - ramps) / top, move.direction, 0.0);
        run_for((top - end) / move.acceleration, move.direction, -move.acceleration);
    }
}

void SimulatedPrinter::run_for(double seconds, const std::array<double, 3>& direction,
                               double acceleration) {
    if (seconds <= 0.0) {
        return;
    }
    print_time_ += seconds;
    if (sampling_connection_) {
        phases_.push_back({print_time_,
                           {direction[0] * acceleration, direction[1] * acceleration,
                            direction[2] * acceleration}});
    }
}

std::vector<nlohmann::json> SimulatedPrinter::new_samples() {
    std::normal_distribution<double> noise(0.0, 50.0);
    nlohmann::json samples = nlohmann::json::array();
    std::size_t phase = 0;
    while (sampled_until_ < print_time_) {
        sampled_until_ += kSampleSeconds;
        while (phase + 1 < phases_.size() && phases_[phase].end_time < sampled_until_) {
            ++phase;
        }
        std::array<double, 3> felt{0.0, 0.0, 9806.65};
        if (phase < phases_.size()) {
            felt[0] += phases_[phase].acceleration[0];
            felt[1] += phases_[phase].acceleration[1];
        }
        nlohmann::json sample{sampled_until_};
        for (const std::array<double, 3>& axis : setup_.printer_axis_by_reading) {
            sample.push_back(dot(axis, felt) + noise(random_));
        }
        samples.push_back(sample);
    }
    phases_.clear();
    return {{{"subscription", 1}, {"params", {{"data", samples}}}}};
}
