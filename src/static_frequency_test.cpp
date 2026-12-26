#include "static_frequency_test.hpp"

#include <fmt/format.h>

#include <array>
#include <stdexcept>

#include "accelerometer.hpp"
#include "gcode_motion.hpp"
#include "input_shaping.hpp"
#include "measurement_quality.hpp"
#include "motion_session.hpp"
#include "printer_state.hpp"
#include "static_frequency_graph.hpp"
#include "timestamp.hpp"
#include "vibration_sweep.hpp"

namespace shaketune {
namespace {

constexpr double kStandstillSeconds = 1.0;
constexpr double kLongestRecordingSeconds = 300.0;

}

void hold_static_frequency(KlipperClient& klipper, const StaticFrequencySettings& settings,
                           const std::function<void(std::string_view)>& on_result) {
    require_printer_ready(klipper);
    const PrinterState printer = query_printer(klipper);
    require_ready_for_test(printer);
    const ResonanceTestTarget target = target_for_axis(settings.axis, printer.tester);
    const double acceleration_per_hertz =
        settings.acceleration_per_hertz.value_or(printer.tester.sweep.acceleration_per_hertz);
    if (settings.with_graph && settings.duration_seconds > kLongestRecordingSeconds) {
        throw std::runtime_error(
            fmt::format("a graph can show {:.0f} seconds at most", kLongestRecordingSeconds));
    }
    const StaticVibration vibration = plan_static_vibration(
        settings.frequency_hz, settings.duration_seconds, acceleration_per_hertz);
    const std::array<double, 3> position = test_position(printer, settings.height_mm);

    const std::optional<AccelerometerRecording> recording =
        [&]() -> std::optional<AccelerometerRecording> {
        MotionSession session(klipper, printer.has_input_shaper ? query_input_shaping(klipper)
                                                                : InputShapingCommands{});
        const GcodeMotion motion = translate_to_gcode(vibration.cycle, target.direction_xyz,
                                                      session.usual_max_acceleration());
        session.move_to(position, settings.travel_speed);
        session.limit_motion(motion.max_speed + 1.0, motion.max_acceleration + 1.0);
        session.klipper().run_gcode("G91\nG4 P500\nM400");
        const auto shake = [&] {
            for (long repeat = 0; repeat < vibration.repeat_count; ++repeat) {
                for (const GcodeChunk& chunk : motion.chunks) {
                    session.klipper().run_gcode(chunk.script);
                }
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
        return session.record_motion(
            samples, static_cast<double>(vibration.repeat_count) * motion.duration_seconds, shake);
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
