// Writes single-colour RGBA images. The game stores the dirt of a vehicle as 2048 x 2048 PNG
// masks; a clean vehicle has uniform masks, so no image library is needed.
#pragma once
#include <cstdint>
#include <string>

namespace png {

std::string Uniform(int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

}  // namespace png
