// The Controls page (from the menu, a battle's or the title's): how the mouse and the camera behave, and which key does
// what, each changed by choosing it and pressing the new key. Kept in settings.ini (keymap.h). And the short lines the
// game says back to a key (Hud::say), which a player who cannot look away from the fight needs.

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

#include "api.h"
#include "audio.h"
#include "hud.h"
#include "hud_parts.h"
#include "keymap.h"

namespace illyria::native {

namespace {

enum Option { kFullScreen, kEdge, kAway, kWheel, kReverse, kZoomSpeed, kCameraSpeed, kOptions };
constexpr int kColumns = 3;

int actionCount() { return static_cast<int>(KeyMap::actions().size()); }
int rowReset() { return kOptions + actionCount(); }
int rowBack() { return rowReset() + 1; }

}  // namespace

bool Hud::fullScreenNow() {
    SDL_Window* w = SDL_GL_GetCurrentWindow();
    return w && (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN) != 0;
}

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
    controls().fullScreen = !fullScreenNow();
    SDL_SetWindowFullscreen(w, controls().fullScreen);
    saveSettings();
}

void Hud::applyControls() {
    illyria_camera_speed(ControlSettings::speedOf(controls().cameraSpeed));
}

void Hud::controlsOpen() {
    error_.clear();
    fromSettings_ = false;
    controlsPage_ = true;
    ctRow_ = 0;
    binding_ = -1;
    audio::uiCue("snd_ui_page_turn");
}

// Back to where it was opened from: the Preferences, or the menu.
void Hud::controlsClose() {
    controlsPage_ = false;
    settingsPage_ = fromSettings_;
    if (fromSettings_) settingsWere_ = settingsText();  // (the keys changed here stay, whatever Cancel puts back there)
    fromSettings_ = false;
    error_.clear();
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
        controlsClose();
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
        case Key::Back: controlsClose(); break;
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
    constexpr float pw = 960, kRow = 20, kPad = 28, kSize = 13, inner = pw - 2 * kPad, kGap = 14;
    const int per = (actionCount() + kColumns - 1) / kColumns, optionLines = (kOptions + 1) / 2;
    const float ph = 60 + 24 + kRow * static_cast<float>(optionLines) + 20 + 40 + kRow * static_cast<float>(per) + 20 + 30 + 50;
    const Rect p = page(o, w, h, pw, ph, "Controls");
    const float x0 = p.x + kPad;
    float y = p.y + 58;
    const auto item = [&](float x, float iw, int what, const std::string& name, const std::string& value, bool changed) {
        const bool waits = binding_ >= 0 && what == kOptions + binding_, at = ctRow_ == what || waits;
        if (at) ui::chosen(o, x, y, iw, kRow);
        else if (over(x, y, iw, kRow)) ui::hover(o, x, y, iw, kRow);
        const std::string v = waits ? "press a key" : value;
        const float vs = fit(o, v, kSize, iw * 0.45f), vw = o.width(v, vs);
        o.text(x + 7, y + 3, name, at ? ui::kDark : kInk, fit(o, name, kSize, iw - vw - 26));
        o.text(x + iw - 8 - vw, y + 3, v, waits ? rgba(0x8B2010) : at ? ui::kDark : changed ? kGold : kDim, vs);
        hits_.push_back({x, y, iw, kRow, kControlsHit + what});
    };
    const ControlSettings& c = controls();
    static const char* const kWheelName[3] = {"automatic", "always zooms", "always pans"};
    static const char* const kSpeedName[ControlSettings::kSpeeds] = {"half", "slower", "usual", "faster", "double"};
    const auto yes = [](bool on) { return std::string(on ? "on" : "off"); };
    const std::string names[kOptions] = {"Full screen (Alt + Enter)", "Edge scrolling, in full screen", "Pause when you switch away", "Wheel or trackpad swipe", "Reverse the wheel's zoom", "Zoom speed", "Camera speed, by keys"};
    const std::string values[kOptions] = {yes(fullScreenNow()), yes(c.edgeScroll), yes(c.pauseAway), kWheelName[c.wheel], yes(c.wheelReversed), kSpeedName[c.zoomSpeed], kSpeedName[c.cameraSpeed]};
    o.title(x0, y, "Mouse and Camera", kOrange, 16);
    y += 24;
    const float top = y, half = (inner - kGap) / 2;
    ui::well(o, x0, top, half, kRow * static_cast<float>(optionLines));
    ui::well(o, x0 + half + kGap, top, half, kRow * static_cast<float>(optionLines));
    for (int i = 0; i < kOptions; ++i) {
        y = top + kRow * static_cast<float>(i % optionLines);
        item(x0 + (i >= optionLines ? half + kGap : 0), half, i, names[i], values[i], false);
    }
    y = top + kRow * static_cast<float>(optionLines) + 16;
    const float tw = o.title(x0, y, "Keys", kOrange, 16);
    o.text(x0 + tw + 14, y + 2, "Choose one, then press the key you want for it (or a side button of the mouse).", kDim, 13);
    y += 24;
    const float keysTop = y, cw = (inner - kGap * (kColumns - 1)) / kColumns;
    for (int k = 0; k < kColumns; ++k) ui::well(o, x0 + static_cast<float>(k) * (cw + kGap), keysTop, cw, kRow * static_cast<float>(per));
    for (int i = 0; i < actionCount(); ++i) {
        y = keysTop + kRow * static_cast<float>(i % per);
        item(x0 + static_cast<float>(i / per) * (cw + kGap), cw, kOptions + i, KeyMap::actions()[static_cast<size_t>(i)].name, keyLabel(keyMap().keyOf(static_cast<size_t>(i))), keyMap().changed(static_cast<size_t>(i)));
    }
    y = keysTop + kRow * static_cast<float>(per) + 14;
    const std::string line = error_.empty() ? "Always: 1 to 9 and 0 pick a group, Alt + number makes one, Shift + number is a formation, Enter goes to the fight, Esc is the menu." : error_;
    o.text(x0, y, line, error_.empty() ? kDim : kRed, fit(o, line, 13, inner));
    const float by = p.y + ph - 46;
    pageButton(o, x0, by, 210, "Put Everything Back", kControlsHit + rowReset(), ctRow_ == rowReset());
    pageButton(o, x0 + inner - 90, by, 90, "OK", kControlsHit + rowBack(), ctRow_ == rowBack());
}

}  // namespace illyria::native
