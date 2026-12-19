// MineCraft-CPP: application glue (windowed game + headless protocol test mode)
#pragma once
#include <string>

namespace mcpp {

struct GameOptions {
    std::string server = "127.0.0.1:25565";
    std::string name = "Player";
    int width = 1280;
    int height = 720;
    int viewDistance = 8;
    std::string packPath;      // resource pack (zip/dir); empty = procedural
    bool headless = false;     // protocol-only test mode (no window/render)
    int headlessSeconds = 12;
    std::string autoChat;      // send this chat after joining (headless)
    std::string autoDig;       // "x,y,z" dig packet after joining (headless)
    std::string autoPlace;     // "x,y,z" place packet after joining (headless)
};

// returns process exit code
int runGame(const GameOptions& opts);
int runHeadless(const GameOptions& opts);
// CPU-only validation of atlas/mesher/text (no GPU, no network); 0 = pass
int runSelftest();

} // namespace mcpp
