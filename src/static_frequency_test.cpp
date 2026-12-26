#include "static_frequency_test.hpp"

#include <fmt/format.h>

#include <array>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "accelerometer.hpp"
#include "gcode_motion.hpp"
#include "input_shaping.hpp"
#include "measurement_quality.hpp"
#include "motion_session.hpp"
#include "resonance_test.hpp"
#include "static_frequency_graph.hpp"
#include "timestamp.hpp"
#include "vibration_sweep.hpp"

namespace shaketune {
namespace {

constexpr double kDiagonal = 1.0 / std::numbers::sqrt2;
constexpr double kStandstillSeconds = 1.0;

ResonanceTestTarget target_of(const std::string& axis, const ResonanceTesterConfig& tester) {
    if (axis == "x") {
        return {{1.0, 0.0, 0.0}, tester.accelerometer_x};
    }
    if (axis == "y") {
        return {{0.0, 1.0, 0.0}, tester.accelerometer_y};
    }
    if (axis == "a") {
        return {{kDiagonal, -kDiagonal, 0.0}, tester.accelerometer_x};
    }
    if (axis == "b") {
        return {{kDiagonal, kDiagonal, 0.0}, tester.accelerometer_x};
    }
    throw std::runtime_error(fmt::format("AXIS must be x, y, a or b, not {}", axis));
}

}

void hold_static_frequency(KlipperClient& klipper, const StaticFrequencySettings& settings,
                           const std::function<void(std::string_view)>& on_result) {
    require_printer_ready(klipper);
    const PrinterState printer = query_printer(klipper);
    require_ready_for_test(printer);
    const ResonanceTestTarget target = target_of(settings.axis, printer.tester);
    const double acceleration_per_hertz =
        settings.acceleration_per_hertz.value_or(printer.tester.sweep.acceleration_per_hertz);
    const std::vector<AccelerationPhase> vibration = plan_static_vibration(
        settings.frequency_hz, settings.duration_seconds, acceleration_per_hertz);
    std::array<double, 3> position = printer.tester.position_xyz;
    position[2] = settings.height_mm.value_or(position[2]);

    const std::optional<AccelerometerRecording> recording =
        [&]() -> std::optional<AccelerometerRecording> {
        MotionSession session(klipper, printer.has_input_shaper ? query_input_shaping(klipper)
                                                                : InputShapingCommands{});
        const GcodeMotion motion =
            translate_to_gcode(vibration, target.direction_xyz, session.usual_max_acceleration());
        session.move_to(position, settings.travel_speed);
        session.limit_motion(motion.max_speed + 1.0, motion.max_acceleration + 1.0);
        session.klipper().run_gcode("G91\nG4 P500\nM400");
        const auto shake = [&] {
            for (const GcodeChunk& chunk : motion.chunks) {
                session.klipper().run_gcode(chunk.script);
            }
        };
        if (!settings.with_graph) {
            shake();
            session.klipper().run_gcode("M400");
            return std::nullopt;
        }
        AccelerometerStream samples(session.klipper(), target.accelerometer);
        require_low_noise(session.record_standstill(samples, kStandstillSeconds),
                          acceleration_per_hertz);
        return session.record_motion(samples, motion.duration_seconds, shake);
    }();
    if (!recording) {
        return;
    }

    std::filesystem::create_directories(settings.output_directory);
    const std::string timestamp = local_timestamp();
    const std::filesystem::path graph_file =
        settings.output_directory /
        fmt::format("staticfrequency_{}_{}.png", timestamp, settings.axis);
    save_static_frequency_graph(graph_file, analyze_static_frequency(*recording, settings.analysis),
                                fmt::format("Axis {} held at {:.1f} Hz: {}", settings.axis,
                                            settings.frequency_hz, timestamp),
                                settings.theme);
    on_result(graph_file.string());
}

}
