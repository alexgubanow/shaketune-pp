#include "macro_parameters.hpp"

#include <fmt/format.h>

#include <charconv>
#include <cmath>
#include <stdexcept>
#include <system_error>

#include "text.hpp"

namespace shaketune {

MacroParameters::MacroParameters(const nlohmann::json& parameters) : parameters_(parameters) {}

std::string MacroParameters::lower_case_text(const std::string& name, const std::string& usual) {
    const std::string given = text(name);
    return given.empty() ? usual : lower_case(given);
}

std::optional<double> MacroParameters::positive_number(const std::string& name) {
    const std::string given = text(name);
    if (given.empty()) {
        return std::nullopt;
    }
    double value = 0.0;
    const char* const end = given.data() + given.size();
    const std::from_chars_result result = std::from_chars(given.data(), end, value);
    const bool is_number = result.ec == std::errc{} && result.ptr == end && std::isfinite(value);
    if (!is_number || value <= 0.0) {
        throw std::runtime_error(fmt::format("{} must be a positive number, not {}", name, given));
    }
    return value;
}

double MacroParameters::positive_number_or(const std::string& name, double usual) {
    return positive_number(name).value_or(usual);
}

bool MacroParameters::flag(const std::string& name) {
    const std::string given = text(name);
    if (given.empty() || given == "0") {
        return false;
    }
    if (given == "1") {
        return true;
    }
    throw std::runtime_error(fmt::format("{} must be 0 or 1, not {}", name, given));
}

void MacroParameters::require_no_unknown() const {
    for (const auto& [name, value] : parameters_.items()) {
        if (!known_names_.contains(name)) {
            std::string known;
            for (const std::string& known_name : known_names_) {
                known += (known.empty() ? "" : ", ") + known_name;
            }
            throw std::runtime_error(
                fmt::format("unknown parameter {}, this macro has {}", name, known));
        }
    }
}

std::string MacroParameters::text(const std::string& name) {
    known_names_.insert(name);
    return parameters_.value(name, "");
}

}
