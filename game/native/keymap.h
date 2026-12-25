#pragma once

// Which key does what, and how the mouse and the camera behave: the player's own choices (the menu's Controls page,
// hud_controls.cpp), kept in settings.ini. No SDL here, so that tests/test_keymap.cpp can read it: a key is its number
// as SDL_Scancode has it (a place on the keyboard, not a letter: the hand sits the same on any layout).
//
// Every action has a key of its own at the start, and the rest of the game knows it by that key only: KeyMap::meaning
// turns the key pressed into the one that did its work at the start, and Input goes on as if that had been pressed.

#include <string>
#include <vector>

namespace illyria::native {

struct KeyAction {
    const char* id;     // in settings.ini, as "key.<id>"
    const char* name;   // on the Controls page
    int key;            // the key at the start
};

// The mouse's side buttons, as keys that may be given an action (SDL's own numbers stop at 512).
constexpr int kMouseKey = 600;  // + SDL's button number (4, 5, ...)

class KeyMap {
public:
    static const std::vector<KeyAction>& actions();
    KeyMap() { reset(); }
    void reset();
    // The starting key of the action `pressed` now does; 0 for a key whose action has moved elsewhere; `pressed`
    // itself for a key no action ever had (the digits, Enter, Esc ...).
    int meaning(int pressed) const;
    // The key that now does what `original` did at the start (itself, for a key that is no action's).
    int keyFor(int original) const;
    int keyOf(size_t action) const { return keys_[action]; }
    // Gives an action a key. An action that had it takes the old one in exchange, so none is ever left without a key;
    // its index, or -1. A key the game keeps for itself is refused (-2).
    int bind(size_t action, int key);
    static bool kept(int key);
    bool changed(size_t action) const { return keys_[action] != actions()[action].key; }
    // settings.ini: a line a changed key; load takes one back (false: not a key's line, or nonsense).
    std::string save() const;
    bool load(const std::string& name, const std::string& value);

private:
    std::vector<int> keys_;
};

struct ControlSettings {
    enum Wheel { Auto, Zoom, Pan };
    static constexpr int kSpeeds = 5;
    bool fullScreen = false;
    int wheel = Auto;          // Auto: a wheel zooms, a trackpad's swipe pans. Zoom: for a wheel that scrolls smoothly
    bool wheelReversed = false;
    int zoomSpeed = 2, cameraSpeed = 2;  // steps of speedOf
    bool edgeScroll = true;    // in full screen: the view moves with the pointer at the screen's edge, and it is kept there
    bool pauseAway = true;     // the battle waits while another window has the keyboard
    static float speedOf(int step);  // 0.5, 0.75, 1, 1.5, 2
    std::string save() const;
    bool load(const std::string& name, const std::string& value);
};

KeyMap& keyMap();
ControlSettings& controls();

// What is printed on a key, as the player's own keyboard has it (hud_controls.cpp).
std::string keyLabel(int key);
// The label of the key that now does what `original` did at the start.
std::string keyNow(int original);

}  // namespace illyria::native
