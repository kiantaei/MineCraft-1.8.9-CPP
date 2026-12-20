// MineCraft-CPP: UI draw list + text renderer (MC formatting codes, pack or builtin font)
#pragma once
#include "../render/atlas.h"

#include <string>
#include <vector>

namespace mcpp {

struct UiVertex {
    float x, y;   // framebuffer pixels
    float u, v;   // atlas pixels
    float r, g, b, a;
};

class UiDrawList {
public:
    std::vector<UiVertex> verts;

    void quad(float x, float y, float w, float h, const AtlasTile& tile, float r, float g,
              float b, float a);
    // solid color rectangle (uses the white tile)
    void rect(float x, float y, float w, float h, float r, float g, float b, float a,
              Atlas& atlas);
    void clear() { verts.clear(); }
    size_t vertexCount() const { return verts.size(); }
};

class TextRenderer {
public:
    TextRenderer(Atlas& atlas, UiDrawList& list, float guiScale)
        : atlas_(atlas), list_(list), guiScale_(guiScale) {}

    // draws UTF-8 text with MC § formatting codes; returns advance width in GUI px
    float drawText(float xGui, float yGui, const std::string& text, uint32_t color = 0xFFFFFF,
                   bool shadow = true);
    float measureText(const std::string& text);

    // MC chat color palette (indices 0x0..0xF)
    static void chatColor(uint8_t code, float& r, float& g, float& b);

private:
    Atlas& atlas_;
    UiDrawList& list_;
    float guiScale_;
};

} // namespace mcpp
