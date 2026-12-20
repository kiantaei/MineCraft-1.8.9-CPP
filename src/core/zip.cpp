#include "zip.h"
#include "../net/zlib.h"

#include <cstdio>
#include <cstring>

namespace mcpp {

namespace {
uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
} // namespace

bool ZipReader::open(const std::string& path) {
    close();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    if (size < 22) { std::fclose(f); return false; }
    std::fseek(f, 0, SEEK_SET);
    raw_.resize(size_t(size));
    size_t read = std::fread(raw_.data(), 1, raw_.size(), f);
    std::fclose(f);
    if (read != raw_.size()) return false;

    // locate End Of Central Directory (ssize_t is POSIX-only; use long long)
    long long eocd = -1;
    for (long long i = (long long)raw_.size() - 22;
         i >= 0 && i > (long long)raw_.size() - 22 - 66000; i--) {
        if (rd32(raw_.data() + i) == 0x06054B50) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) return false;
    uint16_t count = rd16(raw_.data() + eocd + 10);
    uint32_t cdOffset = rd32(raw_.data() + eocd + 16);

    entries_.clear();
    entries_.reserve(count);
    const uint8_t* p = raw_.data() + cdOffset;
    for (uint16_t i = 0; i < count; i++) {
        if (p + 46 > raw_.data() + raw_.size() || rd32(p) != 0x02014B50) break;
        Entry e;
        e.method = rd16(p + 10);
        e.compSize = rd32(p + 20);
        e.uncompSize = rd32(p + 24);
        uint16_t nameLen = rd16(p + 28);
        uint16_t extraLen = rd16(p + 30);
        uint16_t commentLen = rd16(p + 32);
        e.localOffset = rd32(p + 42);
        if (p + 46 + nameLen > raw_.data() + raw_.size()) break;
        e.name.assign(reinterpret_cast<const char*>(p + 46), nameLen);
        entries_.push_back(std::move(e));
        p += 46 + nameLen + extraLen + commentLen;
    }
    return !entries_.empty();
}

void ZipReader::close() {
    raw_.clear();
    entries_.clear();
}

const ZipReader::Entry* ZipReader::find(const std::string& name) const {
    for (const Entry& e : entries_)
        if (e.name == name) return &e;
    return nullptr;
}

bool ZipReader::has(const std::string& name) const { return find(name) != nullptr; }

bool ZipReader::readLocal(const Entry& e, std::vector<uint8_t>& out) const {
    if (e.localOffset + 30 > raw_.size()) return false;
    const uint8_t* lh = raw_.data() + e.localOffset;
    if (rd32(lh) != 0x04034B50) return false;
    uint16_t nameLen = rd16(lh + 26);
    uint16_t extraLen = rd16(lh + 28);
    size_t dataPos = e.localOffset + 30 + nameLen + extraLen;
    if (dataPos + e.compSize > raw_.size()) return false;
    const uint8_t* data = raw_.data() + dataPos;

    if (e.method == 0) {
        out.assign(data, data + e.compSize);
        return out.size() == e.uncompSize;
    }
    if (e.method == 8) return zlibInflate(data, e.compSize, out);
    return false;
}

bool ZipReader::readEntry(const std::string& name, std::vector<uint8_t>& out) const {
    const Entry* e = find(name);
    if (!e) return false;
    return readLocal(*e, out);
}

std::vector<std::string> ZipReader::list(const std::string& prefix) const {
    std::vector<std::string> out;
    for (const Entry& e : entries_) {
        if (e.name.size() >= prefix.size() &&
            std::memcmp(e.name.data(), prefix.data(), prefix.size()) == 0)
            out.push_back(e.name);
    }
    return out;
}

} // namespace mcpp
