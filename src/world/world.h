// MineCraft-CPP: thread-safe world (chunk map) shared by net + render threads
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

#include "chunk.h"

namespace mcpp {

class World {
public:
    using ChunkPtr = std::shared_ptr<Chunk>;

    static uint64_t key(int32_t cx, int32_t cz) {
        return (uint64_t(uint32_t(cx)) << 32) | uint32_t(cz);
    }

    // --- called from the net thread ---
    void addChunk(ChunkPtr chunk) {
        {
            std::unique_lock<std::shared_mutex> lock(mtx);
            chunks[key(chunk->cx, chunk->cz)] = chunk;
        }
        bumpAround(chunk->cx, chunk->cz);
    }
    void removeChunk(int32_t cx, int32_t cz) {
        {
            std::unique_lock<std::shared_mutex> lock(mtx);
            chunks.erase(key(cx, cz));
        }
        bumpAround(cx, cz);
    }
    // packed = id | meta << 12 (1.8 block_change format)
    bool setBlock(int32_t x, int32_t y, int32_t z, uint32_t packed) {
        int32_t cx = x >> 4, cz = z >> 4;
        uint8_t id = Chunk::idFromChange(packed);
        uint8_t meta = Chunk::metaFromChange(packed);
        {
            std::shared_lock<std::shared_mutex> lock(mtx);
            auto it = chunks.find(key(cx, cz));
            if (it == chunks.end()) return false;
            it->second->setBlock(int(x & 15), y, int(z & 15), id, meta);
        }
        bump(cx, cz);
        // border blocks affect neighbour chunk meshes
        int lx = x & 15, lz = z & 15;
        if (lx == 0) bump(cx - 1, cz);
        if (lx == 15) bump(cx + 1, cz);
        if (lz == 0) bump(cx, cz - 1);
        if (lz == 15) bump(cx, cz + 1);
        return true;
    }

    // --- called from the render/main thread ---
    ChunkPtr get(int32_t cx, int32_t cz) const {
        std::shared_lock<std::shared_mutex> lock(mtx);
        auto it = chunks.find(key(cx, cz));
        return it == chunks.end() ? nullptr : it->second;
    }
    uint16_t getBlock(int32_t x, int32_t y, int32_t z) const {
        std::shared_lock<std::shared_mutex> lock(mtx);
        auto it = chunks.find(key(x >> 4, z >> 4));
        if (it == chunks.end()) return 0;
        return it->second->getBlockWithMeta(int(x & 15), y, int(z & 15));
    }
    uint8_t getLight(int32_t x, int32_t y, int32_t z) const {
        std::shared_lock<std::shared_mutex> lock(mtx);
        auto it = chunks.find(key(x >> 4, z >> 4));
        if (it == chunks.end()) return 15;
        return it->second->getLight(int(x & 15), y, int(z & 15));
    }
    size_t loadedCount() const {
        std::shared_lock<std::shared_mutex> lock(mtx);
        return chunks.size();
    }

    // Collect chunk coordinates within a radius (for meshing passes)
    std::vector<std::pair<int32_t, int32_t>> snapshotKeys() const {
        std::shared_lock<std::shared_mutex> lock(mtx);
        std::vector<std::pair<int32_t, int32_t>> out;
        out.reserve(chunks.size());
        for (const auto& kv : chunks) {
            out.emplace_back(int32_t(uint32_t(kv.first >> 32)), int32_t(uint32_t(kv.first & 0xFFFFFFFF)));
        }
        return out;
    }

    // --- section copies for meshing (safe: data is duplicated under the lock) ---
    struct SectionData {
        std::unique_ptr<uint8_t[]> ids;   // 4096 bytes [y][z][x]
        std::unique_ptr<uint8_t[]> meta;  // 2048 bytes
        std::unique_ptr<uint8_t[]> light; // 2048 bytes
        bool present = false;
    };
    // index: 0 center, 1 +x, 2 -x, 3 +z, 4 -z, 5 +x+z, 6 +x-z, 7 -x+z, 8 -x-z
    bool fetchSectionGroup(int32_t cx, int32_t cz, int sy, SectionData out[9]) const {
        std::shared_lock<std::shared_mutex> lock(mtx);
        static const int offs[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                       {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
        for (int i = 0; i < 9; i++) {
            auto it = chunks.find(key(cx + offs[i][0], cz + offs[i][1]));
            if (it == chunks.end() || !it->second->hasSection(sy)) continue;
            const Chunk::Section* s = it->second->sections[sy].get();
            out[i].present = true;
            out[i].ids.reset(new uint8_t[4096]);
            out[i].meta.reset(new uint8_t[2048]);
            out[i].light.reset(new uint8_t[2048]);
            std::memcpy(out[i].ids.get(), s->ids, 4096);
            std::memcpy(out[i].meta.get(), s->meta, 2048);
            std::memcpy(out[i].light.get(), s->light, 2048);
        }
        return true;
    }

    // --- mesh cache versioning ---
    uint64_t chunkVersion(int32_t cx, int32_t cz) const {
        std::shared_lock<std::shared_mutex> lock(vmtx);
        auto it = versions.find(key(cx, cz));
        return it == versions.end() ? 0 : it->second;
    }
    void bump(int32_t cx, int32_t cz) {
        std::unique_lock<std::shared_mutex> lock(vmtx);
        versions[key(cx, cz)] = ++versionCounter;
    }
    void bumpAround(int32_t cx, int32_t cz) {
        bump(cx, cz);
        bump(cx + 1, cz);
        bump(cx - 1, cz);
        bump(cx, cz + 1);
        bump(cx, cz - 1);
    }

private:
    mutable std::shared_mutex mtx;
    std::unordered_map<uint64_t, ChunkPtr> chunks;

    mutable std::shared_mutex vmtx;
    std::unordered_map<uint64_t, uint64_t> versions;
    uint64_t versionCounter = 0;
};

} // namespace mcpp
