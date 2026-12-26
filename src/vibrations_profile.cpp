#include "vibrations_profile.hpp"

#include <fmt/format.h>

#include <string>

#include "printer_state.hpp"
#include "timestamp.hpp"
#include "vibrations_graph.hpp"
#include "vibrations_report.hpp"

namespace shaketune {

void profile_printer_vibrations(KlipperClient& klipper, VibrationsProfileSettings settings,
                                const std::function<void(std::string_view)>& on_test_progress,
                                const std::function<void(std::string_view)>& on_result) {
    require_printer_ready(klipper);
    const PrinterState printer = query_printer(klipper);
    require_ready_for_test(printer);
    const MotorLayout layout = motor_layout(printer);
    std::filesystem::create_directories(settings.output_directory);
    const std::string timestamp = local_timestamp();
    const std::filesystem::path result_file =
        settings.output_directory / fmt::format("vibrations_{}", timestamp);
    if (settings.keep_recordings) {
        settings.test.recordings_folder = result_file;
    }

    const VibrationsReport report = analyze_vibrations(
        run_vibrations_test(klipper, printer, settings.test, on_test_progress), layout);
    const std::string graph_file = result_file.string() + ".png";
    save_vibrations_graph(
        graph_file, report,
        fmt::format("Vibrations: {}, {:.0f} mm/s²", timestamp, settings.test.acceleration),
        settings.theme);
    on_result(fmt::format("Vibrations\n{}{}", describe(report), graph_file));
}

}
