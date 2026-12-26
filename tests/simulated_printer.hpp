#pragma once
#include <array>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "fake_klipper.hpp"

class SimulatedPrinter {
public:
    struct Setup {
        std::string kinematics = "corexy";
        std::string accelerometer = "adxl345";
        std::array<double, 3> probe_point{150.0, 150.0, 20.0};
        std::array<std::array<double, 3>, 3> printer_axis_by_reading{
            {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}};
    };

    explicit SimulatedPrinter(const Setup& setup);

    double lowest_nozzle = 1000.0;
    std::array<double, 3> position{0.0, 0.0, 5.0};
    double max_speed = 300.0;
    double max_acceleration = 3000.0;
    std::map<std::string, std::string> shaper{
        {"SHAPER_TYPE_X", "mzv"}, {"SHAPER_FREQ_X", "58.200"}, {"DAMPING_RATIO_X", "0.100000"}};
    double shaper_frequency_during_motion = 1000.0;
    std::vector<std::array<double, 3>> visited;

private:
    struct Move {
        std::array<double, 3> direction{};
        double distance = 0.0;
        double top_speed = 0.0;
        double acceleration = 0.0;
    };

    struct Phase {
        double end_time = 0.0;
        std::array<double, 3> acceleration{};
    };

    std::vector<nlohmann::json> answer(const nlohmann::json& request);
    nlohmann::json status() const;
    void run_line(const std::string& line);
    void queue_move(const std::map<char, double>& words);
    void finish_moves();
    void run_for(double seconds, const std::array<double, 3>& direction, double acceleration);
    std::vector<nlohmann::json> new_samples();

    Setup setup_;
    std::vector<Move> queue_;
    std::vector<Phase> phases_;
    std::vector<nlohmann::json> console_;
    std::mt19937 random_{7};
    double print_time_ = 100.0;
    double sampled_until_ = 100.0;
    double feed_speed_ = 25.0;
    bool is_relative_ = false;
    std::optional<int> sampling_connection_;
    bool has_console_ = false;
    FakeKlipper klipper_;
};
