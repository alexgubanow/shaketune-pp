#include "timestamp.hpp"

#include <fmt/chrono.h>

#include <chrono>
#include <ctime>

namespace shaketune {

std::string local_timestamp() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
    ::localtime_r(&now, &local);
    return fmt::format("{:%Y%m%d_%H%M%S}", local);
}

}
