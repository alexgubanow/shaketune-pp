#include "vibrations_graph.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cplotplot/cplotplot.hpp>
#include <cstdint>
#include <iterator>
#include <numbers>
#include <span>
#include <vector>

#include "graph_file.hpp"

namespace shaketune {
namespace {

constexpr std::uint32_t kPurple = 0x9B7FE6;
constexpr std::uint32_t kOrange = 0xFF8C2E;
constexpr std::uint32_t kBlue = 0x4FA3E0;
constexpr std::uint32_t kPink = 0xE66FB4;
constexpr std::uint32_t kBadRed = 0xEE5A6F;
constexpr std::uint32_t kQuietGreen = 0x2CA02C;
constexpr std::uint32_t kPeakLineCyan = 0x00E5FF;
constexpr double kRoomAbovePeaks = 1.1;
constexpr std::size_t kMostReadoutsOfAKind = 6;

struct NamedAngle {
    double degrees = 0.0;
    std::string name;
    std::uint32_t color = 0;
};

std::array<NamedAngle, 4> named_angles(MotorLayout layout) {
    const bool is_corexy = layout == MotorLayout::CoreXY;
    return {{{0.0, "X, 0°", kPurple},
             {45.0, is_corexy ? "Motor A, 45°" : "45°", kOrange},
             {90.0, "Y, 90°", kBlue},
             {135.0, is_corexy ? "Motor B, 135°" : "135°", kPink}}};
}

std::vector<double> in_radians(std::span<const double> degrees) {
    std::vector<double> radians;
    radians.reserve(degrees.size());
    std::ranges::transform(degrees, std::back_inserter(radians),
                           [](double angle) { return angle * std::numbers::pi / 180.0; });
    return radians;
}

std::span<const double> part(const std::vector<double>& values, const QuietRange& range) {
    return std::span(values).subspan(range.first, range.last - range.first + 1);
}

cplotplot::MeshOptions heatmap_colors() {
    return {.cmap = cplotplot::Colormap::Inferno, .scale = {.scaling = cplotplot::Scaling::Log}};
}

void draw_energy_by_angle(cplotplot::PolarAxes& axes, const VibrationsReport& report) {
    const std::vector<double> angle = in_radians(report.angle_deg);
    axes.plot(angle, report.energy_by_angle,
              {.label = "Energy", .color = cplotplot::rgb(kPurple), .line_width_pt = 1.8});
    for (const QuietRange& range : report.quiet_angles) {
        const bool is_first = &range == &report.quiet_angles.front();
        axes.plot(part(angle, range), part(report.energy_by_angle, range),
                  {.label = is_first ? "Quiet angles" : "",
                   .color = cplotplot::rgb(kQuietGreen),
                   .line_width_pt = 4.0});
    }
    axes.set_title("Energy by angle");
    axes.legend();
}

void draw_round_heatmap(cplotplot::PolarAxes& axes, const VibrationsReport& report) {
    axes.pcolormesh(in_radians(report.angle_deg), report.speed, report.energy_by_angle_and_speed,
                    heatmap_colors());
    axes.set_title("Energy by direction and speed (mm/s)");
}

void draw_energy_by_speed(cplotplot::Axes& axes, const VibrationsReport& report) {
    const EnergyBySpeed& energy = report.energy_by_speed;
    const double highest = std::ranges::max(energy.most);
    const double badness_scale = highest / std::ranges::max(energy.badness);
    std::vector<double> badness;
    std::ranges::transform(energy.badness, std::back_inserter(badness),
                           [badness_scale](double value) { return value * badness_scale; });
    for (const QuietRange& range : report.quiet_speeds) {
        const bool is_first = &range == &report.quiet_speeds.front();
        axes.axvspan(
            report.speed[range.first], report.speed[range.last],
            {.label = is_first ? "Quiet speeds" : "", .color = cplotplot::rgb(kQuietGreen)});
    }
    axes.plot(report.speed, energy.least,
              {.label = "Quietest direction", .color = cplotplot::rgb(kBlue)});
    axes.plot(report.speed, energy.most,
              {.label = "Loudest direction", .color = cplotplot::rgb(kPurple)});
    axes.plot(
        report.speed, energy.variance,
        {.label = "Variance", .color = cplotplot::rgb(kOrange), .dash = cplotplot::Dash::dashed()});
    axes.plot(
        report.speed, badness,
        {.label = "Badness, own scale", .color = cplotplot::rgb(kBadRed), .line_width_pt = 1.8});
    std::vector<double> bad_speed;
    std::vector<double> bad_height;
    for (const std::size_t index : report.bad_speed_indices) {
        bad_speed.push_back(report.speed[index]);
        bad_height.push_back(badness[index]);
    }
    if (!bad_speed.empty()) {
        axes.scatter(bad_speed, bad_height,
                     {.label = "Speeds to avoid",
                      .color = cplotplot::rgb(kBadRed),
                      .marker = cplotplot::Marker::Cross,
                      .marker_size_pt = 7.0});
    }
    axes.set_title("Energy by speed");
    axes.set_xlabel("Speed (mm/s)");
    axes.set_ylabel("Energy");
    axes.set_xlim(report.speed.front(), report.speed.back());
    axes.set_ylim(0.0, kRoomAbovePeaks * highest);
    axes.legend({.loc = cplotplot::Loc::OutsideBelow, .columns = 3});
}

void draw_heatmap(cplotplot::Axes& axes, const VibrationsReport& report) {
    axes.pcolormesh(report.speed, report.angle_deg, report.energy_by_angle_and_speed,
                    heatmap_colors());
    for (const std::size_t index : report.bad_speed_indices) {
        axes.axvline(report.speed[index],
                     {.color = cplotplot::rgb(kPeakLineCyan), .line_width_pt = 0.8});
    }
    axes.set_title("Energy by speed and direction");
    axes.set_xlabel("Speed (mm/s)");
    axes.set_ylabel("Direction (degrees)");
    axes.set_xlim(report.speed.front(), report.speed.back());
    axes.set_ylim(0.0, 360.0);
    axes.set_yticks({0.0, 90.0, 180.0, 270.0, 360.0});
}

void draw_main_directions(cplotplot::Axes& axes, const VibrationsReport& report) {
    double highest = 0.0;
    for (const NamedAngle& angle : named_angles(report.layout)) {
        const std::span<const double> energy =
            energies_at_angle(report, index_of_angle(report, angle.degrees));
        axes.plot(report.speed, energy,
                  {.label = angle.name, .color = cplotplot::rgb(angle.color)});
        highest = std::max(highest, std::ranges::max(energy));
    }
    axes.set_title("Energy of the main directions");
    axes.set_xlabel("Speed (mm/s)");
    axes.set_ylabel("Energy");
    axes.set_xlim(report.speed.front(), report.speed.back());
    axes.set_ylim(0.0, kRoomAbovePeaks * highest);
    axes.legend({.loc = cplotplot::Loc::OutsideBelow, .columns = 4});
}

void draw_motors(cplotplot::Axes& axes, const VibrationsReport& report) {
    const MotorProfiles& motors = report.motors;
    const std::array<double, 2> motor_angles = motor_angles_deg(report.layout);
    double highest = std::ranges::max(motors.combined);
    for (std::size_t motor = 0; motor < motor_angles.size(); ++motor) {
        const std::vector<double>& density = motors.density_by_motor[motor];
        axes.plot(motors.frequency_hz, density,
                  {.label = fmt::format("Moving at {:.0f}°", motor_angles[motor]),
                   .color = cplotplot::rgb(motor == 0 ? kOrange : kPink)});
        highest = std::max(highest, std::ranges::max(density));
    }
    axes.plot(motors.frequency_hz, motors.combined,
              {.label = "Combined", .color = cplotplot::rgb(kPurple), .line_width_pt = 1.8});
    axes.axvline(motors.resonance.frequency_hz,
                 {.color = cplotplot::rgb(kBadRed),
                  .dash = cplotplot::Dash::dotted(),
                  .text = fmt::format("{:.0f} Hz", motors.resonance.frequency_hz)});
    axes.set_title("Frequency profile of the motors");
    axes.set_xlabel("Frequency (Hz)");
    axes.set_ylabel("Power spectral density");
    axes.set_xlim(0.0, motors.frequency_hz.back());
    axes.set_ylim(0.0, kRoomAbovePeaks * highest);
    axes.legend({.loc = cplotplot::Loc::OutsideBelow, .columns = 3});
}

std::vector<cplotplot::Readout> result_readouts(const VibrationsReport& report) {
    std::vector<cplotplot::Readout> readouts{
        {.name = "Symmetry of the motors",
         .value = fmt::format("{:.1f} %", report.symmetry_percent)},
        {.name = "Main motor resonance",
         .value = fmt::format("{:.1f} Hz", report.motors.resonance.frequency_hz)}};
    const std::size_t bad_speeds = std::min(report.bad_speed_indices.size(), kMostReadoutsOfAKind);
    for (std::size_t position = 0; position < bad_speeds; ++position) {
        readouts.push_back({.name = "Speed to avoid",
                            .value = fmt::format(
                                "{:.0f} mm/s", report.speed[report.bad_speed_indices[position]])});
    }
    const std::size_t quiet_speeds = std::min(report.quiet_speeds.size(), kMostReadoutsOfAKind);
    for (std::size_t position = 0; position < quiet_speeds; ++position) {
        const QuietRange& range = report.quiet_speeds[position];
        readouts.push_back({.name = "Quiet speeds",
                            .value = fmt::format("{:.0f} to {:.0f} mm/s", report.speed[range.first],
                                                 report.speed[range.last])});
    }
    return readouts;
}

}

void save_vibrations_graph(const std::filesystem::path& png_svg_or_pdf_file,
                           const VibrationsReport& report, const std::string& title,
                           GraphTheme theme) {
    cplotplot::Figure figure({.width_mm = 420.0, .height_mm = 250.0, .theme = figure_theme(theme)});
    figure.gridspec(2, 4, {.width_ratios = {1.1, 1.7, 1.7, 0.7}});
    draw_energy_by_angle(figure.polar({.row = 0, .column = 0}), report);
    draw_round_heatmap(figure.polar({.row = 1, .column = 0}), report);
    draw_energy_by_speed(figure.subplot({.row = 0, .column = 1}), report);
    draw_heatmap(figure.subplot({.row = 1, .column = 1}), report);
    draw_main_directions(figure.subplot({.row = 0, .column = 2}), report);
    draw_motors(figure.subplot({.row = 1, .column = 2}), report);
    figure.readout({.row = 0, .column = 3, .row_span = 2}, result_readouts(report));
    figure.suptitle(title);
    save_figure(figure, png_svg_or_pdf_file);
}

}
