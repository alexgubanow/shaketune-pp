#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "peaks.hpp"
#include "recording.hpp"
#include "spectrum.hpp"

namespace shaketune {

enum class MotorLayout { Cartesian, CoreXY };

struct VibrationsAnalysisSettings {
    double max_frequency_hz = 1000.0;
    std::size_t steps_per_window = kWindowStepsPerWindow;
};

struct SpeedVibrations {
    double speed = 0.0;
    std::vector<double> frequency_hz;
    std::vector<double> density;
};

struct QuietRange {
    std::size_t first = 0;
    std::size_t last = 0;
    double energy_percent = 0.0;
};

struct MainDirection {
    double angle_deg = 0.0;
    std::string name;
};

struct LoudSpeed {
    std::size_t index = 0;
    double energy = 0.0;
    std::string directions;
};

struct EnergyBySpeed {
    std::vector<double> least;
    std::vector<double> most;
    std::vector<double> loudest_main_direction;
    double quiet_limit = 0.0;
};

struct MotorProfiles {
    std::vector<double> frequency_hz;
    std::array<std::vector<double>, 2> density_by_motor;
    std::vector<double> combined;
    Resonance resonance;
    bool is_loudest_at_low_frequency = false;
};

struct VibrationsReport {
    MotorLayout layout = MotorLayout::CoreXY;
    std::vector<double> angle_deg;
    std::vector<double> speed;
    std::vector<double> energy_by_angle_and_speed;
    std::vector<double> energy_by_angle;
    EnergyBySpeed energy_by_speed;
    std::vector<LoudSpeed> loud_speeds;
    std::vector<QuietRange> quiet_speeds;
    std::vector<QuietRange> quiet_angles;
    double symmetry_percent = 0.0;
    MotorProfiles motors;
};

std::array<double, 2> motor_angles_deg(MotorLayout layout);

std::span<const double> energies_at_angle(const VibrationsReport& report, std::size_t angle);

std::vector<MainDirection> main_directions(MotorLayout layout);

std::span<const double> energies_in_direction(const VibrationsReport& report,
                                              const MainDirection& direction);

std::size_t index_of_angle(const VibrationsReport& report, double angle_deg);

SpeedVibrations measure_vibrations(const AccelerometerRecording& recording, double speed,
                                   const VibrationsAnalysisSettings& settings);

VibrationsReport analyze_vibrations(const std::array<std::vector<SpeedVibrations>, 2>& by_motor,
                                    MotorLayout layout);

std::string describe(const VibrationsReport& report);

void save_json(const std::filesystem::path& file, const VibrationsReport& report);

}
