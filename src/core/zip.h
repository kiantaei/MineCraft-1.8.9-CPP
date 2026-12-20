// MineCraft-CPP: minimal zip reader (EOCD + central directory, stored/deflate)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mcpp {

class ZipReader {
public:
    bool open(const std::string& path);
    void close();

    bool has(const std::string& name) const;
    bool readEntry(const std::string& name, std::vector<uint8_t>& out) const;
    // all entry names starting with prefix (case-insensitive)
    std::vector<std::string> list(const std::string& prefix) const;

private:
    struct Entry {
        std::string name;
        uint64_t localOffset = 0;
        uint64_t compSize = 0;
        uint64_t uncompSize = 0;
        uint16_t method = 0;
    };
    const Entry* find(const std::string& name) const;
    bool readLocal(const Entry& e, std::vector<uint8_t>& out) const;

    std::vector<uint8_t> raw_;
    std::vector<Entry> entries_;
};

} // namespace mcpp
