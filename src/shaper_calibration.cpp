#include "shaper_calibration.hpp"

#include <fmt/format.h>

#include "recording.hpp"
#include "timestamp.hpp"

namespace shaketune {
namespace {

ResonanceTestTarget target_for_axis(char axis, const ResonanceTesterConfig& tester) {
    if (axis == 'x') {
        return {.direction_xyz = {1.0, 0.0, 0.0}, .accelerometer = tester.accelerometer_x};
    }
    return {.direction_xyz = {0.0, 1.0, 0.0}, .accelerometer = tester.accelerometer_y};
}

}

void calibrate_shapers(KlipperClient& klipper, const ShaperCalibrationSettings& settings,
                       const std::function<void(std::string_view)>& on_test_progress,
                       const std::function<void(std::string_view)>& on_result) {
    require_printer_ready(klipper);
    std::filesystem::create_directories(settings.output_directory);
    for (const char axis : settings.axes) {
        const PrinterState printer = query_printer(klipper);
        require_ready_for_test(printer);
        const std::string timestamp = local_timestamp();
        const std::string result_name = fmt::format("inputshaper_{}_axis_{}", timestamp, axis);
        const AccelerometerRecording recording =
            run_resonance_test(klipper, printer, target_for_axis(axis, printer.tester),
                               settings.test, on_test_progress);
        if (settings.keep_recordings) {
            save_klipper_csv(settings.output_directory / (result_name + ".csv"), recording);
        }

        const ShaperAnalysisSettings analysis{
            .square_corner_velocity =
                settings.square_corner_velocity.value_or(printer.square_corner_velocity),
            .max_smoothing = settings.max_smoothing,
            .max_frequency_hz = settings.max_frequency_hz};
        const ShaperReport report = analyze_shaper(recording, analysis);
        const std::filesystem::path graph_file = settings.output_directory / (result_name + ".png");
        save_shaper_graph(graph_file, report,
                          fmt::format("Input shaper calibration: axis {}, {}", axis, timestamp),
                          settings.theme);
        on_result(fmt::format("Axis {}\n{}{}", axis, describe(report), graph_file.string()));
    }
}

}
