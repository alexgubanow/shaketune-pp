#pragma once
#include <filesystem>
#include <nlohmann/json.hpp>

namespace shaketune {

void write_json_file(const std::filesystem::path& file, const nlohmann::ordered_json& json);

}
