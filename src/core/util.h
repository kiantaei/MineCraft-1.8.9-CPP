// MineCraft-CPP: small utility helpers
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mcpp {

// Split "host:port" — port defaults to 25565 when absent or invalid.
void splitHostPort(const std::string& addr, std::string& host, uint16_t& port);

// Read a whole file in binary mode. Returns false when missing.
bool readFileBinary(const std::string& path, std::vector<uint8_t>& out);

bool fileExists(const std::string& path);
bool isDirectory(const std::string& path);
std::string baseName(const std::string& path);
std::string toLower(const std::string& s);

// Case-insensitive startswith helper
bool startsWithCI(const std::string& s, const std::string& prefix);

// Stable 32-bit hash for procedural fallback textures
uint32_t fnv1a(const std::string& s);

// Local time string for logs/UI
std::string currentClockString();

} // namespace mcpp
