// MineCraft-CPP: texture atlas built from a 1.8 resource pack (zip or folder)
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mcpp {

struct AtlasTile {
    uint32_t u0 = 0, v0 = 0, u1 = 0, v1 = 0; // pixel coordinates
};

class Atlas {
public:
    static constexpr int TILE = 16;            // px per grid cell
    static constexpr int GRID = 64;            // 64x64 cells
    static constexpr int SIZE_PX = TILE * GRID; // 1024x1024

    // packPath: .zip resource pack, a directory (extracted pack), or ""/missing
    // for full procedural fallback. Always succeeds (fallback textures).
    void load(const std::string& packPath);

    // texture name -> tile (blocks, "missingno", "white", ui pieces)
    AtlasTile tile(const std::string& name);
    // lazy font glyph (font pages / fallback 5x7 ascii). widthPx/heightPx in px.
    AtlasTile glyph(uint32_t codepoint, int* widthPx, int* heightPx);
    // sub-rect of ui/widgets.png (pack coordinates in px); false if widgets missing
    bool widgetRect(int x, int y, int w, int h, AtlasTile& out);

    const uint32_t* pixels() const { return pixels_.data(); }
    size_t pixelsBytes() const { return pixels_.size() * sizeof(uint32_t); }
    int atlasWidth() const { return SIZE_PX; }
    bool hasPackFont() const { return hasPackFont_; }
    bool hasWidgets() const { return widgetsCell_ >= 0; }
    bool uploadNeeded() const { return dirty_; }
    void clearUploadFlag() { dirty_ = false; }

private:
    struct Placed {
        int cell = -1;   // starting grid cell (row-major)
        int wCells = 1;
        int hCells = 1;
    };
    int allocCells(int wCells, int hCells);
    bool putImage(const std::string& name, const uint8_t* rgba, int w, int h, uint32_t tint);
    void makeProcedural(const std::string& name);
    void makeMissing();
    void ensureWhite();
    bool loadFromZip(const std::string& path);
    bool loadFromDirectory(const std::string& path);
    bool readPng(const std::string& zipName, const std::string& diskPath,
                 std::vector<uint8_t>& rgba, int* w, int* h);
    int fontPageCell(int page); // loads unicode page (or ascii page) lazily

    std::vector<uint32_t> pixels_; // RGBA8, SIZE_PX * SIZE_PX
    std::unordered_map<std::string, Placed> placed_;
    int nextCell_ = 0;
    int whiteCell_ = -1;
    int widgetsCell_ = -1; // widgets.png placed rect start cell (13x2 cells)
    int asciiCellBase_ = -1;
    std::unordered_map<int, int> fontPages_; // page -> cell base
    bool hasPackFont_ = false;
    std::vector<uint8_t> glyphSizes_;
    bool dirty_ = true;
    std::string packDir_; // empty when using zip
    void* zipReader_ = nullptr; // ZipReader* (type-erased to keep header light)
};

} // namespace mcpp
