// MineCraft-CPP: zlib-format DEFLATE decompression via vendored puff.c (public domain)
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mcpp {

// Inflates a zlib stream (with 2-byte header, as used by Minecraft 1.8 for
// both packet compression and inner chunk data). Returns false on error.
// Grows `out` automatically.
bool zlibInflate(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out);

} // namespace mcpp
