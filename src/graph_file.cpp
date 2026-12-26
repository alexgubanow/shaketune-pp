#include "graph_file.hpp"

#include <fmt/format.h>

#include <stdexcept>

namespace shaketune {

cplotplot::Theme figure_theme(GraphTheme theme) {
    return theme == GraphTheme::Light ? cplotplot::themes::light() : cplotplot::themes::dark();
}

void save_figure(const cplotplot::Figure& figure,
                 const std::filesystem::path& png_svg_or_pdf_file) {
    const cplotplot::Expected<void> saved = figure.save(png_svg_or_pdf_file, {.dpi = 200.0});
    if (!saved) {
        throw std::runtime_error(
            fmt::format("cannot draw {}: {}", png_svg_or_pdf_file.string(), saved.error().message));
    }
}

}
