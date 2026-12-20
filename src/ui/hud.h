// MineCraft-CPP: heads-up display state (hotbar, chat, F3, TAB list) and drawing
#pragma once
#include "../ui/ui.h"

#include <deque>
#include <map>
#include <string>
#include <vector>

namespace mcpp {

struct ChatLine {
    std::string text;
    double time; // seconds, for fading
};

struct F3Info {
    float fps = 0;
    double x = 0, y = 0, z = 0;
    int32_t cx = 0, cz = 0;
    const char* facing = "";
    int chunksLoaded = 0, chunksDrawn = 0, sectionsDrawn = 0, trisDrawn = 0;
    float health = 20, food = 20;
    std::string serverAddr, serverBrand, playerName, uuid;
    uint8_t gameMode = 0;
    int dimension = 0;
    int viewDistance = 8;
    bool onGround = true, inWater = false;
    long long timeOfDay = 0;
    int entitiesTracked = 0;
};

struct PlayerListEntry {
    std::string name;
    std::string uuid;
    int ping = 0;
    int gameMode = 0;
};

class Hud {
public:
    void addChat(const std::string& text, double now);
    void setVitals(float health, int food) { health_ = health; food_ = food; }
    void setExperience(float bar, int level) { xpBar_ = bar; xpLevel_ = level; }
    void selectSlot(int slot) { selected_ = slot; }
    int selectedSlot() const { return selected_; }

    // real hotbar contents from window_items / set_slot (-1 = empty)
    void setHotbarItems(const std::vector<int16_t>& items);
    void setHotbarSlot(int slot, int16_t itemId, int8_t count);
    const std::vector<int16_t>& hotbarItems() const { return hotbar_; }

    // server title overlay (title packet)
    void setTitle(const std::string& text, double now, bool subtitle);
    void clearTitle();
    void setTitleTimes(int fadeIn, int stay, int fadeOut);
    bool hasServerTitle() const { return titleUntil_ > 0; }

    // TAB player list (server-driven)
    void playerJoined(const std::string& name, const std::string& uuid);
    void playerLeft(const std::string& uuid);
    void setPlayerPing(const std::string& uuid, int ping);
    const std::vector<PlayerListEntry>& playerList() const { return tabList_; }

    bool chatOpen = false;
    std::string inputLine;
    std::vector<std::string> chatHistory;
    int historyIndex = -1;
    bool f3 = false;
    bool tabOpen = false;

    void draw(UiDrawList& list, TextRenderer& text, Atlas& atlas, int fbW, int fbH,
              float guiScale, double now, const F3Info& info);

private:
    std::deque<ChatLine> lines_;
    float health_ = 20, food_ = 20;
    float xpBar_ = 0;
    int xpLevel_ = 0;
    int selected_ = 0;
    double blink_ = 0;
    std::vector<PlayerListEntry> tabList_;
    std::map<std::string, size_t> tabIndex_; // uuid -> index in tabList_
    std::vector<int16_t> hotbar_;   // 9 item ids (server truth)
    std::vector<int8_t> hotbarCount_; // stack sizes
    std::string title_, subtitle_;
    double titleStart_ = 0, titleUntil_ = 0;
    int titleFade_ = 10, titleStay_ = 70, titleFadeOut_ = 20;
    void drawPlayerList(UiDrawList& list, TextRenderer& text, Atlas& atlas, int fbW, int fbH,
                        float guiScale);
    void drawTitle(UiDrawList& list, TextRenderer& text, int fbW, int fbH, float guiScale,
                   double now);
};

} // namespace mcpp
