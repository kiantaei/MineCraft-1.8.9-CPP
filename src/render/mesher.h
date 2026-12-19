// MineCraft-CPP: chunk section mesher (face culling, AO, per-face light)
#pragma once
#include <cstdint>
#include <vector>

#include "../render/atlas.h"

namespace mcpp {

class World;

struct ChunkVertex {
    float x, y, z;
    float u, v;
    float light;
};

struct SectionMesh {
    std::vector<ChunkVertex> solid;
    std::vector<ChunkVertex> translucent;
    bool empty() const { return solid.empty() && translucent.empty(); }
};

// Builds geometry for one 16x16x16 section of chunk (cx, cz).
// Vertices are chunk-local (0..16 x, y absolute, 0..16 z).
bool meshSection(const World& world, int32_t cx, int32_t sy, int32_t cz, Atlas& atlas,
                 SectionMesh& out);

} // namespace mcpp
