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

void Hud::setHotbarItems(const std::vector<int16_t>& items) {
    hotbar_ = items;
    hotbarCount_.assign(items.size(), 1);
}

void Hud::setHotbarSlot(int slot, int16_t itemId, int8_t count) {
    if (slot < 0 || slot >= int(hotbar_.size())) return;
    hotbar_[size_t(slot)] = itemId;
    hotbarCount_[size_t(slot)] = count;
}

void Hud::setTitle(const std::string& text, double now, bool subtitle) {
    if (subtitle) subtitle_ = text;
    else {
        title_ = text;
        if (!text.empty()) {
            titleStart_ = now;
            titleUntil_ = now + double(titleFade_ + titleStay_ + titleFadeOut_) / 20.0;
        } else {
            titleUntil_ = 0;
        }
    }
}

void Hud::clearTitle() {
    title_.clear();
    subtitle_.clear();
    titleUntil_ = 0;
}

void Hud::setTitleTimes(int fadeIn, int stay, int fadeOut) {
    titleFade_ = fadeIn;
    titleStay_ = stay;
    titleFadeOut_ = fadeOut;
}

void Hud::drawTitle(UiDrawList& list, TextRenderer& text, int fbW, int fbH, float guiScale,
                    double now) {
    if (titleUntil_ <= 0 || now > titleUntil_) {
        titleUntil_ = 0;
        return;
    }
    (void)list;
    float vw = fbW / guiScale, vh = fbH / guiScale;
    if (!title_.empty()) {
        float w = text.measureText(title_);
        text.drawText((vw - w) / 2.0f, vh * 0.25f, title_, 0xFFFFFF, true);
    }
    if (!subtitle_.empty()) {
        float w = text.measureText(subtitle_);
        text.drawText((vw - w) / 2.0f, vh * 0.25f + 14.0f, subtitle_, 0xFFFFAA, true);
    }
}

void Hud::playerJoined(const std::string& name, const std::string& uuid) {
    auto it = tabIndex_.find(uuid);
    if (it != tabIndex_.end()) {
        if (it->second < tabList_.size()) tabList_[it->second].name = name;
        return;
    }
    PlayerListEntry e;
    e.name = name;
    e.uuid = uuid;
    tabList_.push_back(e);
    tabIndex_[uuid] = tabList_.size() - 1;
}

void Hud::playerLeft(const std::string& uuid) {
    auto it = tabIndex_.find(uuid);
    if (it == tabIndex_.end()) return;
    size_t idx = it->second;
    if (idx < tabList_.size()) {
        tabList_.erase(tabList_.begin() + idx);
        tabIndex_.clear();
        for (size_t i = 0; i < tabList_.size(); i++) tabIndex_[tabList_[i].uuid] = i;
    }
}

void Hud::setPlayerPing(const std::string& uuid, int ping) {
    auto it = tabIndex_.find(uuid);
    if (it != tabIndex_.end() && it->second < tabList_.size())
        tabList_[it->second].ping = ping;
}

void Hud::drawPlayerList(UiDrawList& list, TextRenderer& text, Atlas& atlas, int fbW, int fbH,
                          float guiScale) {
    if (tabList_.empty()) return;
    int count = int(tabList_.size());
    int rows = std::min((fbH / int(guiScale) - 40) / 12, count);
    if (rows <= 0) return;
    const float W = 180.0f;
    float x = fbW / guiScale / 2.0f - W / 2.0f;
    float y = 20;
    float h = float(rows) * 12 + 12;
    list.rect((x - 4) * guiScale, (y - 4) * guiScale, (W + 8) * guiScale, h * guiScale, 0.05f,
              0.05f, 0.1f, 0.85f, atlas);
    char header[64];
    std::snprintf(header, sizeof(header), "Players: %d", count);
    text.drawText(x, y, header, 0xFFFFFF, true);
    y += 12;
    for (int i = 0; i < rows; i++) {
        const PlayerListEntry& p = tabList_[size_t(i)];
        char line[96];
        std::snprintf(line, sizeof(line), "%s (%d ms)", p.name.c_str(), p.ping);
        text.drawText(x, y + i * 12, line, 0xFFFFFF, true);
    }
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
    // item icons: server-provided hotbar ids when present, else fixed palette
    bool realItems = hotbar_.size() >= 9;
    static const uint8_t palette[9][2] = {{1, 0}, {3, 0}, {2, 0}, {4, 0}, {5, 0},
                                          {12, 0}, {20, 0}, {50, 0}, {45, 0}};
    for (int i = 0; i < 9; i++) {
        float ix = hbX + 3 + i * 20;
        float iy = hbY + 3;
        AtlasTile t;
        if (realItems && hotbar_[i] > 0) {
            // map item id -> icon (items 256+: use their item texture; blocks use block tile)
            t = atlas.tile(iconTextureFor(hotbar_[i] < 256 ? uint8_t(hotbar_[i]) : uint8_t(1),
                                          hotbar_[i] >> 8));
            if (hotbar_[i] >= 256) {
                // fallback: show the block form of the item (e.g. 278 pickaxe -> tool glyph
                // not in procedural atlas; use stone icon as stand-in)
                t = atlas.tile(iconTextureFor(uint8_t(1), 0));
            }
        } else if (realItems) {
            continue; // empty slot: no icon
        } else {
            t = atlas.tile(iconTextureFor(palette[i][0], palette[i][1]));
        }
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
    if (info.gameMode == 0) {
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
        // ---- hunger (right side, mirrored like vanilla) ----
        int drumsticks = int(std::ceil(food_ / 2.0f));
        for (int i = 0; i < 10; i++) {
            float hx = hbX + HOTBAR_W - 8 - i * 8;
            float hy = hbY - 11;
            float r = 0, g = 0, b = 0, a = 0.25f;
            if (i < drumsticks) {
                bool half = float(i + 1) > food_ / 2.0f + 0.001f;
                r = 0.55f; g = 0.35f; b = 0.1f;
                a = half ? 0.6f : 0.95f;
            }
            list.rect(hx * guiScale, hy * guiScale, 7 * guiScale, 7 * guiScale, r, g, b, a,
                      atlas);
        }
        // ---- experience bar (just above the hotbar) ----
        float xpY = hbY - 4;
        list.rect((hbX + 1) * guiScale, xpY * guiScale, (HOTBAR_W - 2) * guiScale,
                  3 * guiScale, 0.1f, 0.1f, 0.1f, 0.8f, atlas);
        float w = (HOTBAR_W - 2) * std::clamp(xpBar_, 0.0f, 1.0f);
        if (w > 0)
            list.rect((hbX + 1) * guiScale, xpY * guiScale, w * guiScale, 3 * guiScale, 0.2f,
                      0.8f, 0.2f, 0.95f, atlas);
        if (xpLevel_ > 0) {
            char lvl[8];
            std::snprintf(lvl, sizeof(lvl), "%d", xpLevel_);
            float lw = text.measureText(lvl);
            float lx = fbW / guiScale / 2.0f;
            text.drawText(lx - lw / 2 + 1, xpY - 11, lvl, 0x80FF20, true);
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
        char ent[64];
        std::snprintf(ent, sizeof(ent), "entities tracked %d", info.entitiesTracked);
        text.drawText(4, 2 + n * 10 + 2, ent, 0xFFFFFF, true);
    }

    // ---- TAB player list (hold Tab) ----
    if (tabOpen) drawPlayerList(list, text, atlas, fbW, fbH, guiScale);

    // ---- server title / subtitle overlay ----
    drawTitle(list, text, fbW, fbH, guiScale, now);
}

} // namespace mcpp
