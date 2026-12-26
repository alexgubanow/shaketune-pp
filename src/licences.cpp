#include "licences.hpp"

#include <cstddef>
#include <cstdint>
#include <ostream>

namespace shaketune {

extern const std::uint8_t kLicences[];
extern const std::size_t kLicencesSize;

void write_licences(std::ostream& output) {
    output.write(reinterpret_cast<const char*>(kLicences),
                 static_cast<std::streamsize>(kLicencesSize));
}

}
