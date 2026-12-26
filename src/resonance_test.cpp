#include "resonance_test.hpp"

#include <fmt/format.h>

#include <array>
#include <cmath>

#include "accelerometer.hpp"
#include "gcode_motion.hpp"
#include "input_shaping.hpp"
#include "measurement_quality.hpp"
#include "motion_session.hpp"

namespace shaketune {
namespace {

constexpr double kDefaultHertzPerSecond = 8.0;
constexpr double kStandstillSeconds = 1.0;

VibrationSweep chosen_sweep(const VibrationSweep& configured,
                            const ResonanceTestSettings& settings) {
    return {
        .start_frequency_hz = settings.start_frequency_hz.value_or(configured.start_frequency_hz),
        .end_frequency_hz = settings.end_frequency_hz.value_or(configured.end_frequency_hz),
        .hertz_per_second = settings.hertz_per_second.value_or(kDefaultHertzPerSecond),
        .acceleration_per_hertz =
            settings.acceleration_per_hertz.value_or(configured.acceleration_per_hertz),
        .sweeping_acceleration = configured.sweeping_acceleration,
        .sweeping_period_seconds =
            settings.sweeping_period_seconds.value_or(configured.sweeping_period_seconds)};
}

void send_in_chunks(KlipperClient& klipper, const GcodeMotion& motion,
                    const std::function<void(std::string_view)>& on_progress) {
    double announced_frequency = 0.0;
    for (const GcodeChunk& chunk : motion.chunks) {
        klipper.run_gcode(chunk.script);
        if (std::floor(chunk.frequency_hz) > announced_frequency) {
            announced_frequency = std::floor(chunk.frequency_hz);
            on_progress(fmt::format("Testing frequency {:.0f} Hz", announced_frequency));
        }
    }
}

}

AccelerometerRecording run_resonance_test(
    const KlipperClient& klipper, const PrinterState& printer, const ResonanceTestTarget& target,
    const ResonanceTestSettings& settings,
    const std::function<void(std::string_view)>& on_progress) {
    const std::array<double, 3> position = test_position(printer, settings.height_mm);
    const InputShapingCommands shaping =
        printer.has_input_shaper ? query_input_shaping(klipper) : InputShapingCommands{};
    MotionSession session(klipper, shaping);
    const VibrationSweep sweep = chosen_sweep(printer.tester.sweep, settings);
    const GcodeMotion motion = translate_to_gcode(plan_vibration_sweep(sweep), target.direction_xyz,
                                                  session.usual_max_acceleration());

    session.move_to(position, settings.travel_speed.value_or(printer.tester.travel_speed));
    session.limit_motion(motion.max_speed + 1.0, motion.max_acceleration + 1.0);
    session.klipper().run_gcode("G91\nG4 P500\nM400");
    AccelerometerStream samples(session.klipper(), target.accelerometer);
    require_low_noise(session.record_standstill(samples, kStandstillSeconds),
                      sweep.acceleration_per_hertz);
    return session.record_motion(samples, motion.duration_seconds,
                                 [&] { send_in_chunks(session.klipper(), motion, on_progress); });
}

}
