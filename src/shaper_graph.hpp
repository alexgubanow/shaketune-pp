#pragma once
#include <filesystem>
#include <string>

#include "shaper_report.hpp"

namespace shaketune {

enum class GraphTheme { Dark, Light };

void save_shaper_graph(const std::filesystem::path& png_svg_or_pdf_file, const ShaperReport& report,
                       const std::string& title, GraphTheme theme);

}
