#include "static_frequency_graph.hpp"

#include <algorithm>
#include <cplotplot/cplotplot.hpp>
#include <cstdint>
#include <vector>

#include "graph_file.hpp"

namespace shaketune {
namespace {

constexpr std::uint32_t kOrange = 0xFF8C2E;
constexpr double kRoomAbovePeaks = 1.1;

}

void save_static_frequency_graph(const std::filesystem::path& png_svg_or_pdf_file,
                                 const StaticFrequencyReport& report, const std::string& title,
                                 GraphTheme theme) {
    cplotplot::Figure figure({.width_mm = 250.0, .height_mm = 180.0, .theme = figure_theme(theme)});
    figure.gridspec(2, 1, {.height_ratios = {1.0, 1.6}});
    cplotplot::Axes& spectrogram = figure.subplot({.row = 1});
    cplotplot::Axes& energy = figure.subplot({.row = 0}, {.share_x = &spectrogram});

    energy.plot(report.spectrogram.segment_time_seconds, report.energy_by_segment,
                {.color = cplotplot::rgb(kOrange), .line_width_pt = 1.8});
    energy.set_title("Vibration over time, a drop shows that you hold the right part");
    energy.set_ylabel("Energy");
    energy.set_ylim(0.0, kRoomAbovePeaks * std::ranges::max(report.energy_by_segment));

    std::vector<double> power_by_frequency_and_time;
    const std::size_t times = report.spectrogram.segment_time_seconds.size();
    const std::size_t frequencies = report.frequency_hz.size();
    power_by_frequency_and_time.reserve(times * frequencies);
    for (std::size_t frequency = 0; frequency < frequencies; ++frequency) {
        for (std::size_t time = 0; time < times; ++time) {
            power_by_frequency_and_time.push_back(
                report.spectrogram.power_by_segment_and_frequency[time * frequencies + frequency]);
        }
    }
    spectrogram.pcolormesh(
        report.spectrogram.segment_time_seconds, report.frequency_hz, power_by_frequency_and_time,
        {.cmap = cplotplot::Colormap::Inferno, .scale = {.scaling = cplotplot::Scaling::Log}});
    spectrogram.set_title("Spectrogram");
    spectrogram.set_xlabel("Time (s)");
    spectrogram.set_ylabel("Frequency (Hz)");
    figure.suptitle(title);
    save_figure(figure, png_svg_or_pdf_file);
}

}
