#include "keymap.h"

#include <algorithm>
#include <cstdlib>

namespace illyria::native {

const std::vector<KeyAction>& KeyMap::actions() {
    static const std::vector<KeyAction> kActions = {
        {"forward", "Camera forward", 26},     // W
        {"back", "Camera back", 22},           // S
        {"left", "Camera left", 4},            // A
        {"right", "Camera right", 7},          // D
        {"turn_left", "Turn left", 20},        // Q
        {"turn_right", "Turn right", 8},       // E
        {"zoom_in", "Zoom in", 21},            // R
        {"zoom_out", "Zoom out", 9},           // F
        {"north", "North up", 17},             // N
        {"find", "Go to the selected", 6},     // C
        {"map", "Show the map", 16},           // M
        {"hide_hud", "Hide the screen's text", 49},  // backslash
        {"help", "Show the keys", 56},         // slash

        {"attack", "Attack mode", 29},         // Z
        {"force_march", "Force march", 25},    // V
        {"stop", "Stop", 44},                  // Space (the owner, 2027-01-02: it stops the men; Esc pauses)
        {"hold", "Hold (Shift: hold fire)", 14},     // K
        {"scatter", "Scatter", 27},            // X
        {"special", "Special action", 23},     // T
        {"detonate", "Detonate a satchel", 15},      // L
        {"rally", "Lord's Rally", 28},         // Y
        {"guard", "Guard a squad", 54},        // comma
        {"gate", "Open or shut a gate", 18},   // O
        {"take", "Take up a satchel", 51},     // semicolon
        {"light", "Light and run", 52},        // apostrophe
        {"plan", "Plan, then send", 53},       // grave

        {"banner", "Raise a banner", 47},      // left bracket

        {"pause_game", "Pause without the menu", 19},  // P
        {"slower", "Slower", 45},              // minus
        {"faster", "Faster", 46},              // equals
        {"next_squad", "Next squad", 43},      // Tab
        {"idle", "Next idle squad", 13},       // J
        {"answer", "Send help to a call", 55}, // full stop
        {"heroes", "Select the heroes", 11},   // H
        {"group", "Make a group", 10},         // G
        {"ungroup", "Break up a group", 24},   // U
        {"frame_rate", "Show the frame rate", 12},   // I
    };
    return kActions;
}

void KeyMap::reset() {
    keys_.clear();
    for (const KeyAction& a : actions()) keys_.push_back(a.key);
}

int KeyMap::meaning(int pressed) const {
    for (size_t i = 0; i < keys_.size(); ++i)
        if (keys_[i] == pressed) return actions()[i].key;
    for (const KeyAction& a : actions())
        if (a.key == pressed) return 0;
    return pressed;
}

int KeyMap::keyFor(int original) const {
    for (size_t i = 0; i < keys_.size(); ++i)
        if (actions()[i].key == original) return keys_[i];
    return original;
}

bool KeyMap::kept(int key) {
    return key <= 0 || (key >= 30 && key <= 39)  // the digits: groups and formations
           || key == 40 || key == 41 || key == 42  // Enter, Esc, Backspace
           || (key >= 79 && key <= 99)             // the arrows and the keypad
           || (key >= 224 && key <= 231);          // Shift, Ctrl, Alt, Cmd
}

int KeyMap::bind(size_t action, int key) {
    if (action >= keys_.size() || kept(key)) return -2;
    int other = -1;
    for (size_t i = 0; i < keys_.size(); ++i)
        if (i != action && keys_[i] == key) {
            keys_[i] = keys_[action];
            other = static_cast<int>(i);
        }
    keys_[action] = key;
    return other;
}

std::string KeyMap::save() const {
    std::string out;
    for (size_t i = 0; i < keys_.size(); ++i)
        if (changed(i)) out += std::string("key.") + actions()[i].id + "=" + std::to_string(keys_[i]) + "\n";
    return out;
}

bool KeyMap::load(const std::string& name, const std::string& value) {
    if (name.compare(0, 4, "key.") != 0) return false;
    for (size_t i = 0; i < keys_.size(); ++i)
        if (name.compare(4, std::string::npos, actions()[i].id) == 0) return bind(i, std::atoi(value.c_str())) != -2;
    return false;
}

float ControlSettings::speedOf(int step) {
    static const float kSpeed[kSpeeds] = {0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
    return kSpeed[std::clamp(step, 0, kSpeeds - 1)];
}

std::string ControlSettings::save() const {
    const auto line = [](const char* k, int v) { return std::string(k) + "=" + std::to_string(v) + "\n"; };
    return line("full_screen", fullScreen) + line("wheel", wheel) + line("wheel_reversed", wheelReversed) + line("zoom_speed", zoomSpeed) +
           line("camera_speed", cameraSpeed) + line("edge_scroll", edgeScroll) + line("pause_away", pauseAway);
}

bool ControlSettings::load(const std::string& name, const std::string& value) {
    const int v = std::atoi(value.c_str());
    if (name == "full_screen") fullScreen = v != 0;
    else if (name == "wheel") wheel = std::clamp(v, 0, 2);
    else if (name == "wheel_reversed") wheelReversed = v != 0;
    else if (name == "zoom_speed") zoomSpeed = std::clamp(v, 0, kSpeeds - 1);
    else if (name == "camera_speed") cameraSpeed = std::clamp(v, 0, kSpeeds - 1);
    else if (name == "edge_scroll") edgeScroll = v != 0;
    else if (name == "pause_away") pauseAway = v != 0;
    else return false;
    return true;
}

KeyMap& keyMap() {
    static KeyMap map;
    return map;
}

ControlSettings& controls() {
    static ControlSettings settings;
    return settings;
}

}  // namespace illyria::native
