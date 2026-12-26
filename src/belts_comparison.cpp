#include "belts_comparison.hpp"

#include <fmt/format.h>

#include <numbers>
#include <stdexcept>
#include <string>

#include "belts_graph.hpp"
#include "recording.hpp"
#include "timestamp.hpp"

namespace shaketune {
namespace {

constexpr double kDiagonal = 1.0 / std::numbers::sqrt2;

void require_corexy(const PrinterState& printer) {
    if (printer.kinematics != "corexy" && printer.kinematics != "limited_corexy") {
        throw std::runtime_error(fmt::format(
            "only CoreXY printers can compare their belts, this one is {}", printer.kinematics));
    }
}

}

void compare_printer_belts(KlipperClient& klipper, const BeltsComparisonSettings& settings,
                           const std::function<void(std::string_view)>& on_test_progress,
                           const std::function<void(std::string_view)>& on_result) {
    require_printer_ready(klipper);
    const PrinterState printer = query_printer(klipper);
    require_corexy(printer);
    std::filesystem::create_directories(settings.output_directory);
    const std::string timestamp = local_timestamp();
    const std::filesystem::path result_file =
        settings.output_directory / fmt::format("beltscomparison_{}", timestamp);

    const auto measure = [&](std::string_view belt, const std::array<double, 3>& direction) {
        require_ready_for_test(query_printer(klipper));
        const AccelerometerRecording recording = run_resonance_test(
            klipper, printer,
            {.direction_xyz = direction, .accelerometer = printer.tester.accelerometer_x},
            settings.test, on_test_progress);
        if (settings.keep_recordings) {
            save_klipper_csv(fmt::format("{}_belt_{}.csv", result_file.string(), belt), recording);
        }
        return recording;
    };
    const AccelerometerRecording belt_a = measure("A", {kDiagonal, -kDiagonal, 0.0});
    const AccelerometerRecording belt_b = measure("B", {kDiagonal, kDiagonal, 0.0});

    const BeltsReport report = compare_belts(belt_a, belt_b, settings.analysis);
    const std::string graph_file = result_file.string() + ".png";
    save_belts_graph(graph_file, report, fmt::format("Belts comparison: {}", timestamp),
                     settings.theme);
    on_result(fmt::format("Belts\n{}{}", describe(report), graph_file));
}

}
