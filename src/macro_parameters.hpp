#pragma once
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>

namespace shaketune {

class MacroParameters {
public:
    explicit MacroParameters(const nlohmann::json& parameters);

    std::string lower_case_text(const std::string& name, const std::string& usual);
    std::optional<double> positive_number(const std::string& name);
    double positive_number_or(const std::string& name, double usual);
    bool flag(const std::string& name);
    void require_no_unknown() const;

private:
    std::string text(const std::string& name);

    const nlohmann::json& parameters_;
    std::set<std::string> known_names_;
};

}
