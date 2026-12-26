#pragma once
#include <filesystem>
#include <string>

#include "belts_report.hpp"
#include "graph_theme.hpp"

namespace shaketune {

void save_belts_graph(const std::filesystem::path& png_svg_or_pdf_file, const BeltsReport& report,
                      const std::string& title, GraphTheme theme);

}
