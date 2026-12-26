#pragma once
#include <cplotplot/cplotplot.hpp>
#include <filesystem>

#include "graph_theme.hpp"

namespace shaketune {

cplotplot::Theme figure_theme(GraphTheme theme);

void save_figure(const cplotplot::Figure& figure, const std::filesystem::path& png_svg_or_pdf_file);

}
