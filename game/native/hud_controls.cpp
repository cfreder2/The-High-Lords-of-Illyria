// The Controls page (from the menu, a battle's or the title's): how the mouse and the camera behave, and which key does
// what, each changed by choosing it and pressing the new key. Kept in settings.ini (keymap.h). And the short lines the
// game says back to a key (Hud::say), which a player who cannot look away from the fight needs.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

#include "api.h"
#include "audio.h"
#include "hud.h"
#include "keymap.h"

namespace illyria::native {

namespace {

constexpr Colour kPaperInk = rgba(0x2B1E10), kPaperDim = rgba(0x5A4326), kSeal = rgba(0x8B2B20);
enum Option { kFullScreen, kEdge, kAway, kWheel, kReverse, kZoomSpeed, kCameraSpeed, kOptions };
constexpr int kColumns = 3;

int actionCount() { return static_cast<int>(KeyMap::actions().size()); }
int rowReset() { return kOptions + actionCount(); }
int rowBack() { return rowReset() + 1; }

float fitted(const Overlay& o, const std::string& text, float size, float maxW) {
    while (size > 8 && o.width(text, size) > maxW) size -= 0.5f;
    return size;
}

bool isFullScreen() {
    SDL_Window* w = SDL_GL_GetCurrentWindow();
    return w && (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN) != 0;
}

}  // namespace

std::string keyLabel(int key) {
    if (key > kMouseKey) return "Mouse " + std::to_string(key - kMouseKey);
    const SDL_Scancode code = static_cast<SDL_Scancode>(key);
    std::string name;
    if (const char* n = SDL_GetKeyName(SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false))) name = n;
    if (name.empty())
        if (const char* n = SDL_GetScancodeName(code)) name = n;
    return name.empty() ? "Key " + std::to_string(key) : name;
}

std::string keyNow(int original) { return keyLabel(keyMap().keyFor(original)); }

void Hud::say(std::string line) {
    said_ = std::move(line);
    saidMs_ = SDL_GetTicks();
}

void Hud::drawSaid(Overlay& o, float w, float h) {
    if (said_.empty()) return;
    const float age = static_cast<float>(SDL_GetTicks() - saidMs_);
    constexpr float kStay = 1500, kFade = 400;
    if (age > kStay + kFade) {
        said_.clear();
        return;
    }
    const float alpha = age < kStay ? 1.0f : 1.0f - (age - kStay) / kFade;
    const float tw = o.width(said_, 17), y = h * 0.17f;
    o.rect((w - tw) / 2 - 14, y, tw + 28, 32, rgba(0x000000, static_cast<uint8_t>(180 * alpha)));
    o.text((w - tw) / 2, y + 7, said_, rgba(0xF2E6B8, static_cast<uint8_t>(255 * alpha)), 17);
}

void Hud::toggleHud() {
    hidden_ = !hidden_;
    say(hidden_ ? "Clean picture. " + keyNow(SDL_SCANCODE_BACKSLASH) + " brings the screen back." : "The screen is back");
}

void Hud::toggleFullScreen() {
    SDL_Window* w = SDL_GL_GetCurrentWindow();
    if (!w) return;
    controls().fullScreen = !isFullScreen();
    SDL_SetWindowFullscreen(w, controls().fullScreen);
    saveSettings();
}

void Hud::applyControls() {
    illyria_camera_speed(ControlSettings::speedOf(controls().cameraSpeed));
}

void Hud::controlsOpen() {
    error_.clear();
    controlsPage_ = true;
    ctRow_ = 0;
    binding_ = -1;
    audio::uiCue("snd_ui_page_turn");
}

void Hud::controlsStep(int row, int by) {
    ControlSettings& c = controls();
    const auto speed = [&](int& v) { v = std::clamp(v + by, 0, ControlSettings::kSpeeds - 1); };
    switch (row) {
        case kFullScreen: toggleFullScreen(); break;
        case kEdge: c.edgeScroll = !c.edgeScroll; break;
        case kAway: c.pauseAway = !c.pauseAway; break;
        case kWheel: c.wheel = (c.wheel + by + 3) % 3; break;
        case kReverse: c.wheelReversed = !c.wheelReversed; break;
        case kZoomSpeed: speed(c.zoomSpeed); break;
        case kCameraSpeed: speed(c.cameraSpeed); break;
        default: return;
    }
    applyControls();
    saveSettings();
}

void Hud::controlsAct(int row) {
    error_.clear();
    if (row < kOptions) {
        ControlSettings& c = controls();
        // (A press goes up and round, so a mouse alone reaches every speed.)
        if (row == kZoomSpeed && c.zoomSpeed == ControlSettings::kSpeeds - 1) c.zoomSpeed = -1;
        if (row == kCameraSpeed && c.cameraSpeed == ControlSettings::kSpeeds - 1) c.cameraSpeed = -1;
        controlsStep(row, 1);
    } else if (row < rowReset()) {
        binding_ = row - kOptions;
    } else if (row == rowReset()) {
        const bool full = controls().fullScreen;
        keyMap().reset();
        controls() = ControlSettings{};
        controls().fullScreen = full;  // (the window is as it is)
        applyControls();
        saveSettings();
        error_ = "Every key and setting is back as it was at the start.";
    } else {
        controlsPage_ = false;
    }
}

void Hud::controlsKey(Key k) {
    const int rows = rowBack() + 1, column = (actionCount() + kColumns - 1) / kColumns;
    const bool onKeys = ctRow_ >= kOptions && ctRow_ < rowReset();
    switch (k) {
        case Key::Up: ctRow_ = (ctRow_ + rows - 1) % rows; break;
        case Key::Down: ctRow_ = (ctRow_ + 1) % rows; break;
        case Key::Left:
            if (onKeys) ctRow_ = std::max(static_cast<int>(kOptions), ctRow_ - column);
            else controlsStep(ctRow_, -1);
            break;
        case Key::Right:
            if (onKeys) ctRow_ = std::min(rowReset() - 1, ctRow_ + column);
            else controlsStep(ctRow_, 1);
            break;
        case Key::Enter: controlsAct(ctRow_); break;
        case Key::Back: controlsPage_ = false; error_.clear(); break;
    }
}

// The key pressed while the page waits for one.
void Hud::bindKey(int key) {
    if (binding_ < 0) return;
    if (key == SDL_SCANCODE_ESCAPE) {
        binding_ = -1;
        return;
    }
    const size_t action = static_cast<size_t>(binding_);
    const int other = keyMap().bind(action, key);
    if (other == -2) {
        error_ = keyLabel(key) + " is kept by the game. Press another key, or Esc.";
        return;
    }
    binding_ = -1;
    error_ = other < 0 ? "" : std::string(KeyMap::actions()[static_cast<size_t>(other)].name) + " is now " + keyLabel(keyMap().keyOf(static_cast<size_t>(other))) + ".";
    audio::uiCue("snd_ui_click");
    saveSettings();
}

void Hud::drawControls(Overlay& o, float w, float h) {
    constexpr float kPad = 20;
    const int per = (actionCount() + kColumns - 1) / kColumns;
    const int optionLines = (kOptions + 1) / 2;
    // Rows as tall as the window leaves room for.
    const float lines = static_cast<float>(per + optionLines) + 6.5f;
    const float row = std::clamp((h - 20 - 2 * kPad - 34) / lines, 14.0f, 23.0f), size = std::clamp(row - 8, 9.0f, 14.0f);
    const float pw = std::min(900.0f, w - 20), inner = pw - 2 * kPad, ph = std::min(h - 10, lines * row + 34 + 2 * kPad);
    const float px = (w - pw) / 2, py = std::max(5.0f, (h - ph) / 2);
    o.paper(px, py, pw, ph, 23);
    float y = py + kPad;
    o.text(px + kPad, y, "CONTROLS", kSeal, 24);
    y += 34;
    const auto item = [&](float x, float iw, int what, const std::string& name, const std::string& value, bool changed) {
        const bool at = ctRow_ == what, waits = binding_ >= 0 && what == kOptions + binding_;
        if (at || waits) {
            o.rect(x, y - 2, iw, row - 1, rgba(0xB89A5A, waits ? 220 : 120));
            o.frame(x, y - 2, iw, row - 1, 1.3f, kSeal);
        }
        const std::string v = waits ? "press a key" : value;
        const float vs = fitted(o, v, size, iw * 0.45f), vw = o.width(v, vs);
        o.text(x + 6, y + 1, name, at ? kSeal : kPaperInk, fitted(o, name, size, iw - vw - 24));
        o.text(x + iw - 8 - vw, y + 1, v, changed || waits ? kSeal : kPaperDim, vs);
        hits_.push_back({x, y - 2, iw, row, kControlsHit + what});
    };
    const ControlSettings& c = controls();
    static const char* const kWheelName[3] = {"automatic", "always zooms", "always pans"};
    static const char* const kSpeedName[ControlSettings::kSpeeds] = {"half", "slower", "usual", "faster", "double"};
    const auto yes = [](bool on) { return std::string(on ? "on" : "off"); };
    const std::string names[kOptions] = {"Full screen (Alt + Enter)", "Edge scrolling, in full screen", "Pause when you switch away", "Wheel or trackpad swipe", "Reverse the wheel's zoom", "Zoom speed", "Camera speed, by keys"};
    const std::string values[kOptions] = {yes(isFullScreen()), yes(c.edgeScroll), yes(c.pauseAway), kWheelName[c.wheel], yes(c.wheelReversed), kSpeedName[c.zoomSpeed], kSpeedName[c.cameraSpeed]};
    o.text(px + kPad, y, "Click to change", kPaperDim, size);
    y += row;
    const float top = y, half = (inner - 16) / 2;
    for (int i = 0; i < kOptions; ++i) {
        y = top + row * static_cast<float>(i % optionLines);
        item(px + kPad + (i >= optionLines ? half + 16 : 0), half, i, names[i], values[i], false);
    }
    y = top + row * (static_cast<float>(optionLines) + 0.5f);
    o.text(px + kPad, y, "Keys: click one, then press the key (or a side button of the mouse) you want", kPaperDim, size);
    y += row;
    const float keysTop = y, cw = (inner - 16 * (kColumns - 1)) / kColumns;
    for (int i = 0; i < actionCount(); ++i) {
        y = keysTop + row * static_cast<float>(i % per);
        item(px + kPad + static_cast<float>(i / per) * (cw + 16), cw, kOptions + i, KeyMap::actions()[static_cast<size_t>(i)].name, keyLabel(keyMap().keyOf(static_cast<size_t>(i))),
             keyMap().changed(static_cast<size_t>(i)));
    }
    y = keysTop + row * (static_cast<float>(per) + 0.4f);
    const std::string fixed = "Always: 1-9 and 0 pick a group, Alt + number makes one, Shift + number is a formation, Enter goes to the fight, Esc is the menu.";
    o.text(px + kPad, y, error_.empty() ? fixed : error_, error_.empty() ? kPaperDim : kSeal, fitted(o, error_.empty() ? fixed : error_, size, inner));
    y += row * 1.3f;
    item(px + kPad, half, rowReset(), "Put everything back", "", false);
    item(px + kPad + half + 16, half, rowBack(), "Back (Esc)", "", false);
}

}  // namespace illyria::native
