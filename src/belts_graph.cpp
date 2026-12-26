#include "belts_graph.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <cplotplot/cplotplot.hpp>
#include <cstdint>
#include <vector>

#include "graph_file.hpp"

namespace shaketune {
namespace {

constexpr std::uint32_t kBeltAOrange = 0xFF8C2E;
constexpr std::uint32_t kBeltBPurple = 0x9B7FE6;
constexpr std::uint32_t kUnpairedRed = 0xEE5A6F;
constexpr std::uint32_t kGoodZoneGreen = 0x2CA02C;
constexpr double kRoomAbovePeaks = 1.1;

double highest_density(const BeltsReport& report) {
    return std::max(std::ranges::max(report.belts[0].density),
                    std::ranges::max(report.belts[1].density));
}

struct Points {
    std::vector<double> x;
    std::vector<double> y;
};

void draw_profiles(cplotplot::Axes& axes, const BeltsReport& report) {
    axes.plot(
        report.frequency_hz, report.belts[0].density,
        {.label = "Belt A (1, -1)", .color = cplotplot::rgb(kBeltAOrange), .line_width_pt = 1.8});
    axes.plot(
        report.frequency_hz, report.belts[1].density,
        {.label = "Belt B (1, 1)", .color = cplotplot::rgb(kBeltBPurple), .line_width_pt = 1.8});
    Points paired;
    for (const PairedPeaks& pair : report.paired_peaks) {
        Points link;
        for (std::size_t belt = 0; belt < report.belts.size(); ++belt) {
            link.x.push_back(report.frequency_hz[pair.index_by_belt[belt]]);
            link.y.push_back(report.belts[belt].density[pair.index_by_belt[belt]]);
        }
        axes.plot(link.x, link.y, {.line_width_pt = 1.0, .dash = cplotplot::Dash::dotted()});
        paired.x.insert(paired.x.end(), link.x.begin(), link.x.end());
        paired.y.insert(paired.y.end(), link.y.begin(), link.y.end());
    }
    Points unpaired;
    for (const BeltProfile& belt : report.belts) {
        for (const std::size_t peak : belt.unpaired_peak_indices) {
            unpaired.x.push_back(report.frequency_hz[peak]);
            unpaired.y.push_back(belt.density[peak]);
        }
    }
    if (!paired.x.empty()) {
        axes.scatter(paired.x, paired.y,
                     {.label = "Paired peaks",
                      .color = cplotplot::rgb(kGoodZoneGreen),
                      .marker = cplotplot::Marker::Cross,
                      .marker_size_pt = 7.0});
    }
    if (!unpaired.x.empty()) {
        axes.scatter(unpaired.x, unpaired.y,
                     {.label = "Peaks of one belt only",
                      .color = cplotplot::rgb(kUnpairedRed),
                      .marker = cplotplot::Marker::Cross,
                      .marker_size_pt = 7.0});
    }
    axes.set_title("Frequency profile of each belt");
    axes.set_xlabel("Frequency (Hz)");
    axes.set_ylabel("Power spectral density");
    axes.set_xlim(0.0, report.frequency_hz.back());
    axes.set_ylim(0.0, kRoomAbovePeaks * highest_density(report));
    axes.legend();
}

void draw_belt_against_belt(cplotplot::Axes& axes, const BeltsReport& report) {
    constexpr int kZonePoints = 200;
    constexpr double kZoneWidthShare = 0.35;
    constexpr double kZoneDecayShare = 0.6;
    const double highest = highest_density(report);
    const double limit = kRoomAbovePeaks * highest;
    Points zone;
    for (int point = 0; point <= kZonePoints; ++point) {
        const double value = limit * point / kZonePoints;
        zone.x.push_back(value);
        zone.y.push_back(value + kZoneWidthShare * highest *
                                     std::exp(-value / (kZoneDecayShare * highest)));
    }
    const cplotplot::PlotOptions zone_edge{.color = cplotplot::rgb(kGoodZoneGreen),
                                           .line_width_pt = 1.2,
                                           .dash = cplotplot::Dash::dashed()};
    cplotplot::PlotOptions labelled_zone_edge = zone_edge;
    labelled_zone_edge.label = "Good zone";
    axes.plot(zone.x, zone.y, labelled_zone_edge);
    axes.plot(zone.y, zone.x, zone_edge);
    axes.plot(
        std::vector<double>{0.0, limit}, std::vector<double>{0.0, limit},
        {.label = "Equal belts", .color = cplotplot::rgb(kGoodZoneGreen), .line_width_pt = 1.0});
    axes.plot(report.belts[0].density, report.belts[1].density,
              {.label = "Measured", .color = cplotplot::rgb(kUnpairedRed), .line_width_pt = 1.4});
    axes.set_title("Belt B against belt A");
    axes.set_xlabel("Belt A");
    axes.set_ylabel("Belt B");
    axes.set_xlim(0.0, limit);
    axes.set_ylim(0.0, limit);
    axes.legend({.loc = cplotplot::Loc::UpperLeft});
}

std::vector<cplotplot::Readout> result_readouts(const BeltsReport& report) {
    std::vector<cplotplot::Readout> readouts{
        {.name = describe_health(report.health_percent),
         .value = fmt::format("{:.1f} % similar", report.similarity_percent)}};
    for (const PairedPeaks& pair : report.paired_peaks) {
        readouts.push_back({.name = fmt::format("{:.1f} Hz apart, height differs by {:.0f} %",
                                                pair.frequency_difference_hz,
                                                pair.height_difference_share * 100.0),
                            .value = fmt::format("A {:.1f} / B {:.1f} Hz",
                                                 report.frequency_hz[pair.index_by_belt[0]],
                                                 report.frequency_hz[pair.index_by_belt[1]])});
    }
    for (std::size_t belt = 0; belt < report.belts.size(); ++belt) {
        for (const std::size_t peak : report.belts[belt].unpaired_peak_indices) {
            readouts.push_back({.name = fmt::format("Only on belt {}", "AB"[belt]),
                                .value = fmt::format("{:.1f} Hz", report.frequency_hz[peak])});
        }
    }
    return readouts;
}

}

void save_belts_graph(const std::filesystem::path& png_svg_or_pdf_file, const BeltsReport& report,
                      const std::string& title, GraphTheme theme) {
    cplotplot::Figure figure({.width_mm = 330.0, .height_mm = 135.0, .theme = figure_theme(theme)});
    figure.gridspec(1, 3, {.width_ratios = {2.4, 1.7, 1.0}});
    draw_profiles(figure.subplot({.column = 0}), report);
    draw_belt_against_belt(figure.subplot({.column = 1}), report);
    figure.readout({.column = 2}, result_readouts(report));
    figure.suptitle(title);
    save_figure(figure, png_svg_or_pdf_file);
}

}
