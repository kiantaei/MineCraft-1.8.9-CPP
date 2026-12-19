#include "hud.h"
#include "../world/blocks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mcpp {

void Hud::addChat(const std::string& text, double now) {
    lines_.push_back({text, now});
    while (lines_.size() > 100) lines_.pop_front();
}

void Hud::draw(UiDrawList& list, TextRenderer& text, Atlas& atlas, int fbW, int fbH,
               float guiScale, double now, const F3Info& info) {
    (void)fbW;
    (void)blink_;
    blink_ = now;

    // ---- hotbar ----
    const int HOTBAR_W = 182, HOTBAR_H = 22;
    float hbX = (fbW / guiScale - HOTBAR_W) / 2.0f;
    float hbY = fbH / guiScale - HOTBAR_H - 1;
    AtlasTile widgets;
    if (atlas.widgetRect(0, 0, HOTBAR_W, HOTBAR_H, widgets)) {
        list.quad(hbX * guiScale, hbY * guiScale, HOTBAR_W * guiScale, HOTBAR_H * guiScale,
                  widgets, 1, 1, 1, 1);
        AtlasTile sel;
        if (atlas.widgetRect(0, 22, 24, 23, sel)) {
            float sx = hbX + selected_ * 20 - 1;
            list.quad(sx * guiScale, (hbY - 1) * guiScale, 24 * guiScale, 23 * guiScale, sel, 1,
                      1, 1, 1);
        }
    } else {
        // procedural hotbar
        list.rect((hbX - 1) * guiScale, (hbY - 1) * guiScale, (HOTBAR_W + 2) * guiScale,
                  (HOTBAR_H + 2) * guiScale, 0.1f, 0.1f, 0.1f, 0.8f, atlas);
        for (int i = 0; i < 9; i++) {
            float sx = hbX + 1 + i * 20;
            list.rect(sx * guiScale, (hbY + 1) * guiScale, 18 * guiScale, 18 * guiScale, 0.25f,
                      0.25f, 0.25f, 0.9f, atlas);
            if (i == selected_)
                list.rect((sx - 1) * guiScale, hbY * guiScale, 20 * guiScale, 20 * guiScale, 1, 1,
                          1, 1, atlas);
        }
    }
    // item icons: fixed creative-ish palette (MVP)
    static const uint8_t palette[9][2] = {{1, 0}, {3, 0}, {2, 0}, {4, 0}, {5, 0},
                                          {12, 0}, {20, 0}, {50, 0}, {45, 0}};
    for (int i = 0; i < 9; i++) {
        float ix = hbX + 3 + i * 20;
        float iy = hbY + 3;
        AtlasTile t = atlas.tile(iconTextureFor(palette[i][0], palette[i][1]));
        list.quad(ix * guiScale, iy * guiScale, 16 * guiScale, 16 * guiScale, t, 1, 1, 1, 1);
    }
    // slot number
    char num[8];
    std::snprintf(num, sizeof(num), "%d", selected_ + 1);
    text.drawText(hbX + HOTBAR_W + 4, hbY + HOTBAR_H - 10, num, 0xFFFFFF, true);

    // ---- crosshair ----
    float cx = fbW / 2.0f, cy = fbH / 2.0f;
    float len = 5 * guiScale, th = 1 * guiScale;
    list.rect(cx - len, cy - th / 2, len * 2, th, 1, 1, 1, 0.75f, atlas);
    list.rect(cx - th / 2, cy - len, th, len * 2, 1, 1, 1, 0.75f, atlas);

    // ---- health (survival servers) ----
    if (info.gameMode == 0 && health_ < 20.0f) {
        int hearts = int(std::ceil(health_ / 2.0f));
        for (int i = 0; i < 10; i++) {
            float hx = hbX + i * 8 + 1;
            float hy = hbY - 11;
            float r = 0, g = 0, b = 0, a = 0.25f;
            if (i < hearts) {
                bool half = float(i + 1) > health_ / 2.0f + 0.001f;
                r = 0.85f; g = 0.1f; b = 0.1f;
                a = half ? 0.6f : 0.95f;
            }
            list.rect(hx * guiScale, hy * guiScale, 7 * guiScale, 7 * guiScale, r, g, b, a,
                      atlas);
        }
    }

    // ---- chat ----
    float chatX = 4, chatY = fbH / guiScale - HOTBAR_H - 26;
    if (chatOpen) {
        // input line
        float inputY = fbH / guiScale - HOTBAR_H - 14;
        list.rect(0, (inputY - 1) * guiScale, fbW, 12 * guiScale, 0, 0, 0, 0.55f, atlas);
        std::string shown = "> " + inputLine;
        if (int(now * 2) % 2 == 0) shown += "_";
        text.drawText(chatX, inputY, shown, 0xFFFFFF, true);
    }
    int maxLines = chatOpen ? 12 : 8;
    int shown = 0;
    for (auto it = lines_.rbegin(); it != lines_.rend() && shown < maxLines; ++it) {
        double age = now - it->time;
        if (!chatOpen && age > 10.0) break;
        float a = chatOpen ? 0.85f : float(std::max(0.0, 1.0 - (age - 8.0) / 2.0));
        float ly = chatY - shown * 10;
        list.rect(0, (ly - 1) * guiScale, fbW, 10 * guiScale, 0, 0, 0, 0.35f * a, atlas);
        text.drawText(chatX, ly, it->text, 0xFFFFFF, true);
        shown++;
    }

    // ---- F3 debug overlay ----
    if (f3) {
        char l[24][128];
        int n = 0;
        std::snprintf(l[n++], 128, "MineCraft-CPP 1.8.9 (Vulkan)  %.0f fps", info.fps);
        std::snprintf(l[n++], 128, "XYZ: %.3f / %.5f / %.3f", info.x, info.y, info.z);
        std::snprintf(l[n++], 128, "Chunk: %d %d  facing: %s", info.cx, info.cz, info.facing);
        std::snprintf(l[n++], 128, "chunks loaded %d, drawn %d, sections %d, tris %d",
                      info.chunksLoaded, info.chunksDrawn, info.sectionsDrawn, info.trisDrawn);
        std::snprintf(l[n++], 128, "health %.1f food %d  mode %u dim %d", info.health,
                      int(info.food), info.gameMode, info.dimension);
        std::snprintf(l[n++], 128, "ground %d water %d  time %lld", info.onGround ? 1 : 0,
                      info.inWater ? 1 : 0, info.timeOfDay);
        std::snprintf(l[n++], 128, "server %s  brand %s", info.serverAddr.c_str(),
                      info.serverBrand.c_str());
        std::snprintf(l[n++], 128, "player %s  view distance %d", info.playerName.c_str(),
                      info.viewDistance);
        std::snprintf(l[n++], 128, "uuid %s", info.uuid.c_str());

        float w = 0;
        for (int i = 0; i < n; i++) w = std::max(w, text.measureText(l[i]));
        list.rect(0, 0, (w + 8) * guiScale, float(n) * 10 * guiScale + 4, 0, 0, 0, 0.45f, atlas);
        for (int i = 0; i < n; i++) text.drawText(4, 2 + i * 10, l[i], 0xFFFFFF, true);
    }
}

} // namespace mcpp
