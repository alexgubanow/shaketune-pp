#include "recording.hpp"

#include <fmt/format.h>

#include <charconv>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace shaketune {
namespace {

constexpr std::string_view kExpectedHeader = "#time,accel_x,accel_y,accel_z";

bool parse_row(std::string_view line, std::array<double, 4>& row) {
    const char* position = line.data();
    const char* const end = position + line.size();
    for (std::size_t column = 0; column < row.size(); ++column) {
        if (column > 0) {
            if (position == end || *position != ',') {
                return false;
            }
            ++position;
        }
        const std::from_chars_result result = std::from_chars(position, end, row[column]);
        if (result.ec != std::errc{}) {
            return false;
        }
        position = result.ptr;
    }
    return position == end || *position == '\r';
}

}

AccelerometerRecording load_klipper_csv(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) {
        throw std::runtime_error(fmt::format("cannot open {}", file.string()));
    }

    std::string line;
    if (!std::getline(input, line) || !line.starts_with(kExpectedHeader)) {
        throw std::runtime_error(
            fmt::format("{} is not raw accelerometer data: expected the header '{}'", file.string(),
                        kExpectedHeader));
    }

    AccelerometerRecording recording;
    std::array<double, 4> row{};
    for (std::size_t line_number = 2; std::getline(input, line); ++line_number) {
        if (line.empty() || line == "\r") {
            continue;
        }
        if (!parse_row(line, row)) {
            throw std::runtime_error(
                fmt::format("{}:{}: malformed row", file.string(), line_number));
        }
        recording.time_seconds.push_back(row[0]);
        for (std::size_t axis = 0; axis < 3; ++axis) {
            recording.acceleration_xyz[axis].push_back(row[axis + 1]);
        }
    }
    return recording;
}

void save_klipper_csv(const std::filesystem::path& file, const AccelerometerRecording& recording) {
    std::ofstream output(file, std::ios::binary);
    output << kExpectedHeader << '\n';
    for (std::size_t row = 0; row < recording.time_seconds.size(); ++row) {
        output << fmt::format("{:.6f},{:.6f},{:.6f},{:.6f}\n", recording.time_seconds[row],
                              recording.acceleration_xyz[0][row],
                              recording.acceleration_xyz[1][row],
                              recording.acceleration_xyz[2][row]);
    }
    output.close();
    if (!output) {
        throw std::runtime_error(fmt::format("cannot write {}", file.string()));
    }
}

}
