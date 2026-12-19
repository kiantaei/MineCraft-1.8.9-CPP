#include "atlas.h"
#include "../core/log.h"
#include "../core/util.h"
#include "../core/zip.h"

#include <algorithm>
#include <cstdio>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../../third_party/stb_image.h"

namespace mcpp {

namespace {

// Embedded 5x7 ASCII fallback font (generic public-domain style glyph shapes).
// 7 bytes per glyph, low 5 bits used, glyphs for ASCII 32..126.
const uint8_t FONT5X7[][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x04,0x04,0x04,0x04,0x00,0x00,0x04},
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00}, {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A},
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
    {0x0C,0x12,0x14,0x08,0x14,0x12,0x0D}, {0x06,0x04,0x08,0x00,0x00,0x00,0x00},
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    {0x00,0x00,0x00,0x0E,0x08,0x08,0x00}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x0E,0x0E,0x00}, {0x00,0x01,0x02,0x04,0x08,0x10,0x00},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    {0x00,0x00,0x0E,0x0E,0x00,0x00,0x00}, {0x00,0x00,0x04,0x00,0x04,0x00,0x00},
    {0x00,0x02,0x04,0x08,0x04,0x02,0x00}, {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    {0x00,0x08,0x04,0x02,0x04,0x08,0x00}, {0x07,0x08,0x04,0x02,0x04,0x00,0x04},
    {0x0E,0x11,0x01,0x05,0x15,0x1A,0x0E}, {0x04,0x0A,0x11,0x1F,0x11,0x11,0x11},
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x01,0x00,0x00,0x01,0x01,0x11,0x0E}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x0A,0x0A,0x04,0x04}, {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
    {0x00,0x10,0x08,0x04,0x02,0x01,0x00}, {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
    {0x04,0x0A,0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x1F,0x00},
};
constexpr int FONT5X7_COUNT = int(sizeof(FONT5X7) / sizeof(FONT5X7[0]));

inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | uint32_t(a) << 24;
}

void applyTint(std::vector<uint8_t>& img, uint32_t tint) {
    if (!tint) return;
    float tr = ((tint >> 16) & 0xFF) / 255.0f;
    float tg = ((tint >> 8) & 0xFF) / 255.0f;
    float tb = (tint & 0xFF) / 255.0f;
    for (size_t i = 0; i + 3 < img.size(); i += 4) {
        img[i] = uint8_t(img[i] * tr + 0.5f);
        img[i + 1] = uint8_t(img[i + 1] * tg + 0.5f);
        img[i + 2] = uint8_t(img[i + 2] * tb + 0.5f);
    }
}

} // namespace

void Atlas::load(const std::string& packPath) {
    pixels_.assign(size_t(SIZE_PX) * SIZE_PX, 0);
    placed_.clear();
    nextCell_ = 0;
    whiteCell_ = -1;
    widgetsCell_ = -1;
    asciiCellBase_ = -1;
    fontPages_.clear();
    hasPackFont_ = false;
    glyphSizes_.clear();
    dirty_ = true;

    if (packPath.empty()) {
        LOG_INFO("no resource pack; procedural textures + built-in font");
        return;
    }
    if (isDirectory(packPath)) loadFromDirectory(packPath);
    else loadFromZip(packPath);
}

bool Atlas::loadFromZip(const std::string& path) {
    auto* zip = new ZipReader();
    if (!zip->open(path)) {
        delete zip;
        zipReader_ = nullptr;
        LOG_WARN("resource pack %s is not a readable zip", path.c_str());
        return false;
    }
    zipReader_ = zip;
    packDir_.clear();

    std::vector<uint8_t> bin;
    if (zip->readEntry("assets/minecraft/textures/font/glyph_sizes.bin", bin)) {
        glyphSizes_ = std::move(bin);
        hasPackFont_ = true;
    }
    int w = 0, h = 0;
    std::vector<uint8_t> img;
    if (readPng("assets/minecraft/textures/font/ascii.png", "", img, &w, &h) && w == 128 && h == 128)
        hasPackFont_ = true;
    std::vector<uint8_t> widgets;
    if (readPng("assets/minecraft/textures/ui/widgets.png", "", widgets, &w, &h) && w >= 182 && h >= 45) {
        putImage("widgets", widgets.data(), w, h, 0);
        widgetsCell_ = placed_["widgets"].cell;
    }
    LOG_INFO("resource pack loaded (zip): %s", path.c_str());
    return true;
}

bool Atlas::loadFromDirectory(const std::string& path) {
    packDir_ = path;
    if (zipReader_) {
        delete static_cast<ZipReader*>(zipReader_);
        zipReader_ = nullptr;
    }
    std::string base = packDir_ + "/assets/minecraft/textures";
    std::vector<uint8_t> bin;
    if (readFileBinary(base + "/font/glyph_sizes.bin", bin)) {
        glyphSizes_ = std::move(bin);
        hasPackFont_ = true;
    }
    int w = 0, h = 0;
    std::vector<uint8_t> img;
    if (readPng("", base + "/font/ascii.png", img, &w, &h) && w == 128 && h == 128)
        hasPackFont_ = true;
    std::vector<uint8_t> widgets;
    if (readPng("", base + "/ui/widgets.png", widgets, &w, &h) && w >= 182 && h >= 45) {
        putImage("widgets", widgets.data(), w, h, 0);
        widgetsCell_ = placed_["widgets"].cell;
    }
    LOG_INFO("resource pack loaded (directory): %s", path.c_str());
    return true;
}

bool Atlas::readPng(const std::string& zipName, const std::string& diskPath,
                    std::vector<uint8_t>& rgba8, int* w, int* h) {
    std::vector<uint8_t> pngBytes;
    if (!diskPath.empty()) {
        if (!readFileBinary(diskPath, pngBytes)) return false;
    } else if (!zipName.empty() && zipReader_) {
        if (!static_cast<ZipReader*>(zipReader_)->readEntry(zipName, pngBytes)) return false;
    } else {
        return false;
    }
    int cw = 0, ch = 0, comp = 0;
    uint8_t* data = stbi_load_from_memory(pngBytes.data(), int(pngBytes.size()), &cw, &ch, &comp, 4);
    if (!data) return false;
    if (ch > cw) ch = cw; // animated strips: keep frame 0
    rgba8.assign(data, data + size_t(cw) * size_t(ch) * 4);
    stbi_image_free(data);
    *w = cw;
    *h = ch;
    return true;
}

int Atlas::allocCells(int wCells, int hCells) {
    int cell = nextCell_;
    int x = cell % GRID, y = cell / GRID;
    if (y + hCells > GRID || x + wCells > GRID) return -1;
    // advance past the block of cells
    int endCell = cell + (hCells - 1) * GRID + wCells;
    nextCell_ = ((endCell + GRID - 1) / GRID) * GRID; // move to next row band
    return cell;
}

bool Atlas::putImage(const std::string& name, const uint8_t* src, int w, int h, uint32_t tint) {
    int wCells = (w + TILE - 1) / TILE;
    int hCells = (h + TILE - 1) / TILE;
    int cell = allocCells(wCells, hCells);
    if (cell < 0) {
        LOG_WARN("atlas full, cannot place %s", name.c_str());
        return false;
    }
    int baseX = (cell % GRID) * TILE;
    int baseY = (cell / GRID) * TILE;
    std::vector<uint8_t> tmp;
    const uint8_t* s = src;
    if (tint) {
        tmp.assign(src, src + size_t(w) * h * 4);
        applyTint(tmp, tint);
        s = tmp.data();
    }
    for (int y = 0; y < h && y < hCells * TILE; y++) {
        uint32_t* row = pixels_.data() + size_t(baseY + y) * SIZE_PX + baseX;
        const uint8_t* sr = s + size_t(y) * w * 4;
        for (int x = 0; x < w && x < wCells * TILE; x++)
            row[x] = rgba(sr[x * 4], sr[x * 4 + 1], sr[x * 4 + 2], sr[x * 4 + 3]);
    }
    placed_[name] = {cell, wCells, hCells};
    dirty_ = true;
    return true;
}

void Atlas::makeProcedural(const std::string& name) {
    uint32_t hash = fnv1a(name);
    uint8_t base[4] = {uint8_t(0x40 + ((hash >> 16) & 0x3F)),
                       uint8_t(0x40 + ((hash >> 8) & 0x3F)),
                       uint8_t(0x40 + (hash & 0x3F)), 255};
    std::vector<uint8_t> img(size_t(TILE) * TILE * 4);
    for (int y = 0; y < TILE; y++) {
        for (int x = 0; x < TILE; x++) {
            uint8_t* p = img.data() + (size_t(y) * TILE + x) * 4;
            uint32_t n = fnv1a(name + ":" + std::to_string(x) + "," + std::to_string(y));
            int d = ((x / 2) + (y / 2)) % 2 ? 10 : 0;
            int noise = int(n & 15) - 8;
            p[0] = uint8_t(std::clamp(int(base[0]) + d + noise, 0, 255));
            p[1] = uint8_t(std::clamp(int(base[1]) + d + noise, 0, 255));
            p[2] = uint8_t(std::clamp(int(base[2]) + d + noise, 0, 255));
            p[3] = 255;
        }
    }
    putImage(name, img.data(), TILE, TILE, 0);
}

void Atlas::makeMissing() {
    std::vector<uint8_t> img(size_t(TILE) * TILE * 4);
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++) {
            bool magenta = ((x / 4) + (y / 4)) % 2 == 0;
            uint8_t* p = img.data() + (size_t(y) * TILE + x) * 4;
            p[0] = magenta ? 248 : 0;
            p[1] = 0;
            p[2] = magenta ? 248 : 0;
            p[3] = 255;
        }
    putImage("missingno", img.data(), TILE, TILE, 0);
}

AtlasTile Atlas::tile(const std::string& name) {
    auto it = placed_.find(name);
    if (it == placed_.end()) {
        if (name == "missingno") {
            makeMissing();
        } else {
            int w = 0, h = 0;
            std::vector<uint8_t> rgba8;
            bool ok = false;
            if (zipReader_) {
                ok = readPng("assets/minecraft/textures/blocks/" + name + ".png", "", rgba8, &w, &h);
                if (!ok) ok = readPng("assets/minecraft/textures/environment/" + name + ".png", "", rgba8, &w, &h);
                if (!ok) ok = readPng("assets/minecraft/textures/particle/" + name + ".png", "", rgba8, &w, &h);
            } else if (!packDir_.empty()) {
                std::string base = packDir_ + "/assets/minecraft/textures";
                ok = readPng("", base + "/blocks/" + name + ".png", rgba8, &w, &h);
                if (!ok) ok = readPng("", base + "/environment/" + name + ".png", rgba8, &w, &h);
                if (!ok) ok = readPng("", base + "/particle/" + name + ".png", rgba8, &w, &h);
            }
            if (!ok) makeProcedural(name);
            else putImage(name, rgba8.data(), w, h, 0);
        }
        it = placed_.find(name);
        if (it == placed_.end()) return AtlasTile{}; // atlas exhausted
    }
    const Placed& p = it->second;
    int bx = (p.cell % GRID) * TILE;
    int by = (p.cell / GRID) * TILE;
    return AtlasTile{uint32_t(bx), uint32_t(by), uint32_t(bx + p.wCells * TILE),
                     uint32_t(by + p.hCells * TILE)};
}

int Atlas::fontPageCell(int page) {
    auto it = fontPages_.find(page);
    if (it != fontPages_.end()) return it->second;

    int base = -1;
    int w = 0, h = 0;
    std::vector<uint8_t> img;
    bool ok = false;
    char zipName[96], diskName[160];
    if (page == 0) {
        std::snprintf(zipName, sizeof(zipName), "assets/minecraft/textures/font/ascii.png");
        std::snprintf(diskName, sizeof(diskName), "%s/assets/minecraft/textures/font/ascii.png",
                      packDir_.c_str());
    } else {
        std::snprintf(zipName, sizeof(zipName),
                      "assets/minecraft/textures/font/unicode_page_%02X.png", page);
        std::snprintf(diskName, sizeof(diskName),
                      "%s/assets/minecraft/textures/font/unicode_page_%02X.png", packDir_.c_str(),
                      page);
    }
    if (zipReader_) ok = readPng(zipName, "", img, &w, &h);
    else if (!packDir_.empty()) ok = readPng("", diskName, img, &w, &h);

    if (ok && w == 128 && h == 128 && page == 0) {
        base = allocCells(16, 16);
        if (base >= 0) {
            int bx = (base % GRID) * TILE, by = (base / GRID) * TILE;
            for (int gy = 0; gy < 16; gy++)
                for (int gx = 0; gx < 16; gx++) {
                    int dx = bx + gx * TILE, dy = by + gy * TILE;
                    for (int py = 0; py < TILE; py++) {
                        uint32_t* row = pixels_.data() + size_t(dy + py) * SIZE_PX + dx;
                        const uint8_t* sr = img.data() + (size_t(gy * 8 + py / 2) * w + gx * 8) * 4;
                        for (int px = 0; px < TILE; px++) {
                            const uint8_t* sp = sr + (px / 2) * 4;
                            row[px] = rgba(sp[0], sp[1], sp[2], sp[3]);
                        }
                    }
                }
            dirty_ = true;
        }
    } else if (ok && w == 256 && h == 256) {
        base = allocCells(16, 16);
        if (base >= 0) {
            int bx = (base % GRID) * TILE, by = (base / GRID) * TILE;
            for (int gy = 0; gy < 16; gy++)
                for (int gx = 0; gx < 16; gx++) {
                    int dx = bx + gx * TILE, dy = by + gy * TILE;
                    for (int py = 0; py < TILE; py++) {
                        uint32_t* row = pixels_.data() + size_t(dy + py) * SIZE_PX + dx;
                        const uint8_t* sr = img.data() + (size_t(gy * 16 + py) * w + gx * 16) * 4;
                        for (int px = 0; px < TILE; px++) {
                            const uint8_t* sp = sr + px * 4;
                            row[px] = rgba(sp[0], sp[1], sp[2], sp[3]);
                        }
                    }
                }
            dirty_ = true;
        }
    } else if (page == 0) {
        // built-in 5x7 fallback: rasterize ASCII 32..126 at 2x into cells
        base = allocCells(16, 16);
        if (base >= 0) {
            int bx = (base % GRID) * TILE, by = (base / GRID) * TILE;
            for (int cp = 0; cp < 256; cp++) {
                int cell = base + cp;
                int gx0 = (cell % GRID) * TILE, gy0 = (cell / GRID) * TILE;
                if (cp < 32 || cp >= 127 || cp - 32 >= FONT5X7_COUNT) continue;
                const uint8_t* glyph = FONT5X7[cp - 32];
                for (int row = 0; row < 7; row++)
                    for (int col = 0; col < 5; col++) {
                        if (!((glyph[row] >> (4 - col)) & 1)) continue;
                        for (int sy = 0; sy < 2; sy++)
                            for (int sx = 0; sx < 2; sx++) {
                                int px = gx0 + col * 2 + sx + 2;
                                int py = gy0 + row * 2 + sy + 1;
                                pixels_[size_t(py) * SIZE_PX + px] = 0xFFFFFFFFu;
                            }
                    }
            }
            dirty_ = true;
        }
    }

    if (page == 0) asciiCellBase_ = base;
    fontPages_[page] = base;
    return base;
}

AtlasTile Atlas::glyph(uint32_t codepoint, int* widthAtlasPx, int* heightAtlasPx) {
    int page = codepoint < 256 ? 0 : int(codepoint >> 8);
    int index = int(codepoint & 0xFF);
    int base = fontPageCell(page);
    *heightAtlasPx = TILE;

    // logical width from glyph_sizes.bin (nibbles); 0 => unknown -> default
    int widthLogical = 0;
    if (!glyphSizes_.empty() && (size_t(codepoint) >> 1) < glyphSizes_.size())
        widthLogical = (glyphSizes_[codepoint >> 1] >> ((codepoint & 1) * 4)) & 0xF;
    bool isFallback = base < 0 || (page == 0 && asciiCellBase_ < 0);

    if (base < 0) {
        // no font at all (atlas exhausted): blank
        *widthAtlasPx = 8;
        return AtlasTile{};
    }

    if (page == 0) {
        int cell = base + index;
        int bx = (cell % GRID) * TILE, by = (cell / GRID) * TILE;
        if (isFallback) {
            // built-in font: 5px glyphs + 1px space, doubled into atlas pixels
            *widthAtlasPx = (codepoint == ' ') ? 8 : 12;
        } else {
            if (widthLogical == 0) widthLogical = 6; // vanilla ascii default
            *widthAtlasPx = std::clamp(widthLogical, 1, 8) * 2;
        }
        return AtlasTile{uint32_t(bx), uint32_t(by), uint32_t(bx + TILE), uint32_t(by + TILE)};
    }

    // unicode page: glyph occupies its cell 1:1
    int cell = base + index;
    int bx = (cell % GRID) * TILE, by = (cell / GRID) * TILE;
    *widthAtlasPx = 16;
    return AtlasTile{uint32_t(bx), uint32_t(by), uint32_t(bx + TILE), uint32_t(by + TILE)};
}

bool Atlas::widgetRect(int x, int y, int w, int h, AtlasTile& out) {
    if (widgetsCell_ < 0) return false;
    int bx = (widgetsCell_ % GRID) * TILE;
    int by = (widgetsCell_ / GRID) * TILE;
    out = AtlasTile{uint32_t(bx + x), uint32_t(by + y), uint32_t(bx + x + w), uint32_t(by + y + h)};
    return true;
}

} // namespace mcpp
