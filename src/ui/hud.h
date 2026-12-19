// MineCraft-CPP: heads-up display state (hotbar, chat, F3) and drawing
#pragma once
#include "../ui/ui.h"

#include <deque>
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
};

class Hud {
public:
    void addChat(const std::string& text, double now);
    void setVitals(float health, int food) { health_ = health; food_ = food; }
    void selectSlot(int slot) { selected_ = slot; }
    int selectedSlot() const { return selected_; }

    bool chatOpen = false;
    std::string inputLine;
    std::vector<std::string> chatHistory;
    int historyIndex = -1;
    bool f3 = false;

    void draw(UiDrawList& list, TextRenderer& text, Atlas& atlas, int fbW, int fbH,
              float guiScale, double now, const F3Info& info);

private:
    std::deque<ChatLine> lines_;
    float health_ = 20, food_ = 20;
    int selected_ = 0;
    double blink_ = 0;
};

} // namespace mcpp
