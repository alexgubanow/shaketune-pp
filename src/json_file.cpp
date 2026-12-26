#include "json_file.hpp"

#include <fmt/format.h>

#include <fstream>
#include <stdexcept>

namespace shaketune {

void write_json_file(const std::filesystem::path& file, const nlohmann::ordered_json& json) {
    std::ofstream output(file, std::ios::binary);
    output << json << '\n';
    output.close();
    if (!output) {
        throw std::runtime_error(fmt::format("cannot write {}", file.string()));
    }
}

}
