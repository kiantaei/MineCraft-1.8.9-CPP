// MineCraft-CPP: keyboard/mouse input state filled by the platform window
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace mcpp {

enum class Key : uint8_t {
    W, A, S, D, Space, Shift, Ctrl, Alt,
    T, Slash, Enter, Esc, E, F3, Tab,
    Up, Down, Left, Right,
    Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    BracketL, BracketR, Count
};

struct InputState {
    std::array<bool, size_t(Key::Count)> keys{};
    bool mouseLeft = false, mouseRight = false, mouseMiddle = false;
    float mouseDX = 0, mouseDY = 0; // accumulated since last consume (locked mode)
    int scroll = 0;                 // accumulated wheel ticks
    std::vector<uint32_t> chars;    // typed codepoints since last consume
    bool pointerLocked = false;
    bool closeRequested = false;

    bool down(Key k) const { return keys[size_t(k)]; }
    void press(Key k) { keys[size_t(k)] = true; }
    void release(Key k) { keys[size_t(k)] = false; }

    void consumeMouse(float& dx, float& dy) {
        dx = mouseDX; dy = mouseDY;
        mouseDX = 0; mouseDY = 0;
    }
    int consumeScroll() {
        int s = scroll;
        scroll = 0;
        return s;
    }
    void pushCodepoint(uint32_t cp) {
        if (cp) chars.push_back(cp);
    }
    std::string consumeCharsUtf8() {
        std::string out;
        for (uint32_t cp : chars) {
            if (cp < 0x80) out += char(cp);
            else if (cp < 0x800) {
                out += char(0xC0 | (cp >> 6));
                out += char(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += char(0xE0 | (cp >> 12));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            } else {
                out += char(0xF0 | (cp >> 18));
                out += char(0x80 | ((cp >> 12) & 0x3F));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            }
        }
        chars.clear();
        return out;
    }
};

} // namespace mcpp
