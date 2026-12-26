#pragma once
#include <filesystem>
#include <string>

#include "graph_theme.hpp"
#include "static_frequency_report.hpp"

namespace shaketune {

void save_static_frequency_graph(const std::filesystem::path& png_svg_or_pdf_file,
                                 const StaticFrequencyReport& report, const std::string& title,
                                 GraphTheme theme);

}
