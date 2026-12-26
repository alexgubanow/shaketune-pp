#pragma once
#include <filesystem>
#include <string>

#include "graph_theme.hpp"
#include "vibrations_report.hpp"

namespace shaketune {

void save_vibrations_graph(const std::filesystem::path& png_svg_or_pdf_file,
                           const VibrationsReport& report, const std::string& title,
                           GraphTheme theme);

}
