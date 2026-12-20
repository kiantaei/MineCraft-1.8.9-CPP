// MineCraft-CPP: chunk storage in the 1.8 layout (16 sections of 16x16x16)
#pragma once
#include <cstdint>
#include <memory>

namespace mcpp {

class Chunk {
public:
    static constexpr int SIZE = 16;      // x/z
    static constexpr int HEIGHT = 256;   // y
    static constexpr int SECTIONS = 16;  // 16y per section

    struct Section {
        uint8_t ids[4096];   // [y][z][x]
        uint8_t meta[2048];  // nibbles
        uint8_t light[2048]; // nibbles: max(blockLight, skyLight)
    };

    int32_t cx = 0, cz = 0;
    uint8_t biomes[256] = {};
    bool hasBiomes = false;

    explicit Chunk(int32_t cx_, int32_t cz_) : cx(cx_), cz(cz_) {}

    bool hasSection(int sy) const { return sy >= 0 && sy < SECTIONS && sections[sy] != nullptr; }

    uint8_t getBlock(int x, int y, int z) const {
        const Section* s = sectionAt(x, y, z);
        if (!s) return 0;
        int idx = (y & 15) * 256 + z * 16 + x;
        return s->ids[idx];
    }
    uint8_t getMeta(int x, int y, int z) const {
        const Section* s = sectionAt(x, y, z);
        if (!s) return 0;
        int idx = (y & 15) * 256 + z * 16 + x;
        return (idx & 1) ? uint8_t(s->meta[idx >> 1] >> 4) : uint8_t(s->meta[idx >> 1] & 0x0F);
    }
    uint16_t getBlockWithMeta(int x, int y, int z) const {
        return uint16_t(uint16_t(getBlock(x, y, z)) << 4 | uint16_t(getMeta(x, y, z) & 0xF));
    }
    uint8_t getLight(int x, int y, int z) const {
        const Section* s = sectionAt(x, y, z);
        if (!s) return 0;
        int idx = (y & 15) * 256 + z * 16 + x;
        uint8_t pair = s->light[idx >> 1];
        return (idx & 1) ? uint8_t(pair >> 4) : uint8_t(pair & 0x0F);
    }

    // Returns true if the section changed (was created or value changed).
    bool setBlock(int x, int y, int z, uint8_t id, uint8_t meta) {
        Section* s = sectionAt(x, y, z);
        if (!s) {
            if (id == 0 && y >= 0 && y < HEIGHT) return false;
            s = ensureSection(y >> 4);
        }
        int idx = (y & 15) * 256 + z * 16 + x;
        uint8_t old = s->ids[idx];
        s->ids[idx] = id;
        uint8_t& pair = s->meta[idx >> 1];
        if (idx & 1) pair = uint8_t((pair & 0x0F) | (meta << 4));
        else pair = uint8_t((pair & 0xF0) | (meta & 0x0F));
        return old != id;
    }
    void setLight(int x, int y, int z, uint8_t level) {
        Section* s = sectionAt(x, y, z);
        if (!s) return;
        int idx = (y & 15) * 256 + z * 16 + x;
        uint8_t& pair = s->light[idx >> 1];
        if (idx & 1) pair = uint8_t((pair & 0x0F) | ((level & 0x0F) << 4));
        else pair = uint8_t((pair & 0xF0) | (level & 0x0F));
    }

    // Block id for a 1.8 packed block (id | meta << 12) from block_change packets
    static uint8_t idFromChange(uint32_t packed) { return uint8_t(packed & 0xFF); }
    static uint8_t metaFromChange(uint32_t packed) { return uint8_t((packed >> 12) & 0xF); }

    std::unique_ptr<Section> sections[SECTIONS] = {};

private:
    const Section* sectionAt(int x, int y, int z) const {
        if (x < 0 || x > 15 || z < 0 || z > 15 || y < 0 || y >= HEIGHT) return nullptr;
        return sections[y >> 4].get();
    }
    Section* sectionAt(int x, int y, int z) {
        if (x < 0 || x > 15 || z < 0 || z > 15 || y < 0 || y >= HEIGHT) return nullptr;
        return sections[y >> 4].get();
    }
    Section* ensureSection(int sy) {
        if (sy < 0 || sy >= SECTIONS) return nullptr;
        if (!sections[sy]) sections[sy] = std::make_unique<Section>();
        return sections[sy].get();
    }
};

} // namespace mcpp
