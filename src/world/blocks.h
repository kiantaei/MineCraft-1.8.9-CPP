// MineCraft-CPP: 1.8 block registry (generated ids + hand-written texture map)
#pragma once
#include <cstdint>
#include "../world/blocks_gen.h"

namespace mcpp {

// Reuse the generated render enum with the public name
using BlockRender = GenRender;

struct BlockDef {
    uint8_t id;
    const char* name;
    BlockRender render;
    bool solid;      // full-cube collision
    uint32_t tint;   // default tint (0 = none)
};

const BlockDef& blockDef(uint8_t id);      // unknown ids -> "missing" cube
const char* blockName(uint8_t id);

// Meta-aware texture name for a face (0=bottom, 1=top, 2..5 sides).
// texture == nullptr means "not rendered" (Invisible blocks).
struct BlockFace {
    const char* texture;
    uint32_t tint;
};
BlockFace faceTexture(uint8_t id, uint8_t meta, int face);

bool isSolid(uint8_t id);        // collision
bool isOpaqueCube(uint8_t id);   // hides the face behind it (draw-culling)
BlockRender renderType(uint8_t id);
const char* iconTextureFor(uint8_t id, uint8_t meta); // hotbar icon fallback

} // namespace mcpp
