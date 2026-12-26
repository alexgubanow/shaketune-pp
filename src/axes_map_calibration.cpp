#include "axes_map_calibration.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

#include "accelerometer.hpp"
#include "axes_map.hpp"
#include "input_shaping.hpp"
#include "motion_session.hpp"
#include "resonance_test.hpp"

namespace shaketune {
namespace {

constexpr double kMoveLengthMm = 30.0;
constexpr double kStandstillSeconds = 0.5;
constexpr double kNoticeableTiltDeg = 10.0;

AxesMap query_configured_map(KlipperClient& klipper, const std::string& accelerometer) {
    const nlohmann::json response =
        klipper.request("objects/query", {{"objects", {{"configfile", {"settings"}}}}});
    const nlohmann::json& section =
        response.at("status").at("configfile").at("settings").at(accelerometer);
    if (!section.contains("axes_map")) {
        return {};
    }
    return parse_axes_map(section.at("axes_map").get<std::vector<std::string>>());
}

std::string describe(const AxesMapReport& report, const AxesMap& configured,
                     const std::string& accelerometer) {
    std::string text = fmt::format("Axes map of [{}]\n", accelerometer);
    text += report.map == configured
                ? fmt::format("The one in use is right: {}\n", to_config_text(configured))
                : fmt::format("Wrong in use: {}. Change it in printer.cfg to\naxes_map: {}\n",
                              to_config_text(configured), to_config_text(report.map));
    for (std::size_t axis = 0; axis < report.tilt_deg.size(); ++axis) {
        text +=
            report.is_measured[axis]
                ? fmt::format("{} is tilted by {:.1f} degrees{}\n", "XYZ"[axis],
                              report.tilt_deg[axis],
                              report.tilt_deg[axis] > kNoticeableTiltDeg
                                  ? ", check the mounting of the accelerometer"
                                  : "")
                : fmt::format("{} does not move the accelerometer, it follows from the others\n",
                              "XYZ"[axis]);
    }
    return text + fmt::format("Gravity {:.2f} m/s^2\n", report.gravity / 1000.0);
}

}

void calibrate_axes_map(KlipperClient& klipper, const AxesMapCalibrationSettings& settings,
                        const std::function<void(std::string_view)>& on_result) {
    require_printer_ready(klipper);
    const PrinterState printer = query_printer(klipper);
    require_ready_for_test(printer);
    const std::string& accelerometer = printer.tester.accelerometer_x;
    if (accelerometer != printer.tester.accelerometer_y) {
        throw std::runtime_error(
            "the axes map test supports printers with one accelerometer, this one has two");
    }
    const BackAndForthMove move{
        .length_mm = kMoveLengthMm, .speed = settings.speed, .acceleration = settings.acceleration};
    if (move.speed * move.speed / move.acceleration > move.length_mm) {
        throw std::runtime_error("SPEED is too high for ACCEL: lower SPEED or increase ACCEL");
    }
    const AxesMap configured = query_configured_map(klipper, accelerometer);

    const AxesMapReport report = [&] {
        MotionSession session(klipper, printer.has_input_shaper ? query_input_shaping(klipper)
                                                                : InputShapingCommands{});
        session.limit_motion(std::max(settings.speed, settings.travel_speed) + 1.0,
                             settings.acceleration);
        const std::array<double, 3> center{session.bed_center_xy()[0], session.bed_center_xy()[1],
                                           settings.height_mm};
        session.move_to(center, settings.travel_speed);
        AccelerometerStream samples(session.klipper(), accelerometer);
        const auto record_along = [&](std::size_t axis) {
            std::array<double, 3> end = center;
            end[axis] += kMoveLengthMm;
            return session.record_motion(samples, move.duration_seconds(), [&] {
                session.klipper().run_gcode(session.move_command(end, move.speed) +
                                            session.move_command(center, move.speed));
            });
        };
        AxesMapRecordings recordings;
        recordings.standstill = session.record_standstill(samples, kStandstillSeconds);
        recordings.along_x = record_along(0);
        recordings.along_y = record_along(1);
        return find_axes_map(recordings, move, configured);
    }();
    on_result(describe(report, configured, accelerometer));
}

}
