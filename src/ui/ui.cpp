#include "ui.h"

#include <cmath>

namespace mcpp {

void UiDrawList::quad(float x, float y, float w, float h, const AtlasTile& tile, float r,
                      float g, float b, float a) {
    float u0 = float(tile.u0), v0 = float(tile.v0);
    float u1 = float(tile.u1), v1 = float(tile.v1);
    UiVertex v[4] = {
        {x, y, u0, v0, r, g, b, a},
        {x + w, y, u1, v0, r, g, b, a},
        {x + w, y + h, u1, v1, r, g, b, a},
        {x, y + h, u0, v1, r, g, b, a},
    };
    const int idx[6] = {0, 1, 2, 0, 2, 3};
    for (int i : idx) verts.push_back(v[i]);
}

void UiDrawList::rect(float x, float y, float w, float h, float r, float g, float b, float a,
                      Atlas& atlas) {
    quad(x, y, w, h, atlas.tile("white"), r, g, b, a);
}

void TextRenderer::chatColor(uint8_t code, float& r, float& g, float& b) {
    static const uint32_t colors[16] = {
        0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xFFAA00, 0xAAAAAA,
        0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};
    uint32_t c = colors[code & 0xF];
    r = ((c >> 16) & 0xFF) / 255.0f;
    g = ((c >> 8) & 0xFF) / 255.0f;
    b = (c & 0xFF) / 255.0f;
}

// decodes one UTF-8 codepoint; advances i
static uint32_t decodeUtf8(const std::string& s, size_t& i) {
    if (i >= s.size()) return 0;
    uint8_t c = uint8_t(s[i]);
    if (c < 0x80) { i++; return c; }
    uint32_t cp = 0;
    int extra = 0;
    if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
    else { i++; return 0xFFFD; }
    if (i + extra >= s.size() + 1) { i++; return 0xFFFD; }
    for (int k = 0; k < extra; k++) {
        i++;
        if (i >= s.size()) return 0xFFFD;
        uint8_t cc = uint8_t(s[i]);
        if ((cc & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (cc & 0x3F);
    }
    i++;
    return cp;
}

float TextRenderer::drawText(float xGui, float yGui, const std::string& text, uint32_t color,
                             bool shadow) {
    float x = xGui * guiScale_;
    float y = yGui * guiScale_;
    const float CHAR_H = 8.0f * guiScale_;   // line height
    float cursor = x;

    // split into §-colored runs
    float baseR = ((color >> 16) & 0xFF) / 255.0f;
    float baseG = ((color >> 8) & 0xFF) / 255.0f;
    float baseB = (color & 0xFF) / 255.0f;
    float r = baseR, g = baseG, b = baseB;

    size_t i = 0;
    std::string run;
    float runStart = cursor;

    auto flushRun = [&]() {
        if (run.empty()) return;
        size_t j = 0;
        while (j < run.size()) {
            uint32_t cp = decodeUtf8(run, j);
            if (cp == 0) break;
            if (cp == '\n') { cursor = runStart; y += CHAR_H; continue; }
            int wAtlas = 8, hAtlas = 16;
            AtlasTile t = atlas_.glyph(cp, &wAtlas, &hAtlas);
            float adv = (wAtlas * 0.5f) * guiScale_;
            if (t.u1 > t.u0) {
                if (shadow) {
                    list_.quad(cursor + guiScale_, y + guiScale_, CHAR_H, CHAR_H, t,
                               r * 0.25f, g * 0.25f, b * 0.25f, 1.0f);
                }
                list_.quad(cursor, y, CHAR_H, CHAR_H, t, r, g, b, 1.0f);
            }
            cursor += adv;
        }
        run.clear();
    };

    while (i < text.size()) {
        if (uint8_t(text[i]) == 0xC2 && i + 2 < text.size() && uint8_t(text[i + 1]) == 0xA7) {
            uint8_t code = uint8_t(text[i + 2]);
            if ((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f') ||
                (code >= 'A' && code <= 'F')) {
                flushRun();
                uint8_t idx = code <= '9' ? code - '0'
                              : (code >= 'a' ? code - 'a' + 10 : code - 'A' + 10);
                chatColor(idx, r, g, b);
                i += 3;
                continue;
            }
            if (code == 'r' || code == 'R') {
                flushRun();
                r = baseR; g = baseG; b = baseB;
                i += 3;
                continue;
            }
            // other codes (l/m/n/o/k): consume silently
            i += 3;
            continue;
        }
        uint32_t cp = decodeUtf8(text, i);
        if (cp == 0) break;
        // encode back into run
        if (cp < 0x80) run += char(cp);
        else if (cp < 0x800) {
            run += char(0xC0 | (cp >> 6));
            run += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            run += char(0xE0 | (cp >> 12));
            run += char(0x80 | ((cp >> 6) & 0x3F));
            run += char(0x80 | (cp & 0x3F));
        } else {
            run += char(0xF0 | (cp >> 18));
            run += char(0x80 | ((cp >> 12) & 0x3F));
            run += char(0x80 | ((cp >> 6) & 0x3F));
            run += char(0x80 | (cp & 0x3F));
        }
    }
    flushRun();
    return (cursor - x) / guiScale_;
}

float TextRenderer::measureText(const std::string& text) {
    float cursor = 0;
    size_t i = 0;
    while (i < text.size()) {
        if (uint8_t(text[i]) == 0xC2 && i + 2 < text.size() && uint8_t(text[i + 1]) == 0xA7) {
            i += 3;
            continue;
        }
        uint32_t cp = decodeUtf8(text, i);
        if (cp == 0) break;
        int wAtlas = 8, hAtlas = 16;
        atlas_.glyph(cp, &wAtlas, &hAtlas);
        cursor += (wAtlas * 0.5f);
    }
    return cursor;
}

} // namespace mcpp
