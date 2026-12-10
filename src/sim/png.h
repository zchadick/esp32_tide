// Minimal PNG writer (8-bit RGB) using zlib from the macOS SDK
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sim {

// `rgb` is width*height*3 bytes, rows top to bottom. Writes to a temporary file and renames it into
// place, so a viewer never reads a half-written image. Returns false on failure.
bool writePng(const std::string& path, int width, int height, const std::vector<uint8_t>& rgb);

}  // namespace sim
