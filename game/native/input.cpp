#include "input.h"

#include <algorithm>
#include <cmath>

#include "api.h"
#include "../app/platform.h"
#include "json.h"
#include "keymap.h"

namespace illyria::native {

namespace {

// The camera keys, as the page's kPanKeys / kTurnKeys / kZoomKeys.
struct Pan {
    SDL_Scancode code;
    int across, ahead;
    bool arrow;
};
constexpr Pan kPan[] = {{SDL_SCANCODE_LEFT, -1, 0, true}, {SDL_SCANCODE_RIGHT, 1, 0, true}, {SDL_SCANCODE_UP, 0, 1, true}, {SDL_SCANCODE_DOWN, 0, -1, true},
                        {SDL_SCANCODE_A, -1, 0, false},   {SDL_SCANCODE_D, 1, 0, false},    {SDL_SCANCODE_W, 0, 1, false}, {SDL_SCANCODE_S, 0, -1, false}};

bool isCameraKey(SDL_Scancode c) {
    for (const Pan& p : kPan)
        if (p.code == c) return true;
    return c == SDL_SCANCODE_Q || c == SDL_SCANCODE_E || c == SDL_SCANCODE_R || c == SDL_SCANCODE_F;
}

// 0-9 on the main row or the keypad: the digit, or -1.
int digitOf(SDL_Scancode c) {
    if (c >= SDL_SCANCODE_1 && c <= SDL_SCANCODE_9) return c - SDL_SCANCODE_1 + 1;
    if (c == SDL_SCANCODE_0) return 0;
    if (c >= SDL_SCANCODE_KP_1 && c <= SDL_SCANCODE_KP_9) return c - SDL_SCANCODE_KP_1 + 1;
    if (c == SDL_SCANCODE_KP_0) return 0;
    return -1;
}

bool keypad(SDL_Scancode c) { return c >= SDL_SCANCODE_KP_1 && c <= SDL_SCANCODE_KP_0; }

// The desktop cursor says what a click would do, as the page's kCursors do (Battle::Intent order):
// None, Select, Attack, AttackObject, AttackGround, Cannot, Move, ForceMarch, GateSwing.
struct Shape {
    enum Kind { Line, Ring } kind;
    float a, b, c, d;  // Line: x0 y0 x1 y1. Ring: cx cy radius (d unused)
};

// Draws shapes each as a black stroke 4 wide under a colour stroke 2 wide, into a 32 x 32 cursor.
SDL_Cursor* drawnCursor(const std::vector<Shape>& shapes, Uint8 r, Uint8 g, Uint8 b) {
    SDL_Surface* s = SDL_CreateSurface(32, 32, SDL_PIXELFORMAT_RGBA32);
    if (s == nullptr) return nullptr;
    auto* px = static_cast<Uint8*>(s->pixels);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            float best = 1e9f;
            for (const Shape& sh : shapes) {
                float d;
                if (sh.kind == Shape::Ring) {
                    d = std::abs(std::hypot(x + 0.5f - sh.a, y + 0.5f - sh.b) - sh.c);
                } else {
                    const float vx = sh.c - sh.a, vy = sh.d - sh.b;
                    const float len2 = vx * vx + vy * vy;
                    const float t = len2 > 0 ? std::clamp(((x + 0.5f - sh.a) * vx + (y + 0.5f - sh.b) * vy) / len2, 0.0f, 1.0f) : 0.0f;
                    d = std::hypot(x + 0.5f - (sh.a + t * vx), y + 0.5f - (sh.b + t * vy));
                }
                best = std::min(best, d);
            }
            Uint8* p = px + y * s->pitch + x * 4;
            if (best <= 1.0f) p[0] = r, p[1] = g, p[2] = b, p[3] = 255;
            else if (best <= 2.0f) p[0] = p[1] = p[2] = 0, p[3] = 255;
            else p[0] = p[1] = p[2] = p[3] = 0;
        }
    SDL_Cursor* c = SDL_CreateColorCursor(s, 16, 16);
    SDL_DestroySurface(s);
    return c;
}

SDL_Cursor* cursorFor(int intent) {
    static SDL_Cursor* cache[9] = {};
    static bool made[9] = {};
    if (intent < 0 || intent > 8) intent = 0;
    if (!made[intent]) {
        made[intent] = true;
        using S = Shape;
        switch (intent) {
            case 1: cache[1] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER); break;
            case 2: cache[2] = drawnCursor({{S::Line, 6, 6, 22, 22}, {S::Line, 18, 26, 26, 18}, {S::Line, 24, 24, 28, 28}}, 255, 74, 58); break;
            case 3: cache[3] = drawnCursor({{S::Ring, 16, 16, 10, 0}, {S::Ring, 16, 16, 4, 0}}, 255, 74, 58); break;
            case 4: cache[4] = drawnCursor({{S::Line, 16, 3, 16, 12}, {S::Line, 16, 20, 16, 29}, {S::Line, 3, 16, 12, 16}, {S::Line, 20, 16, 29, 16}, {S::Line, 16, 16, 16, 16}}, 255, 74, 58); break;
            case 5: cache[5] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NOT_ALLOWED); break;
            case 7: cache[7] = drawnCursor({{S::Line, 8, 6, 18, 16}, {S::Line, 18, 16, 8, 26}, {S::Line, 16, 6, 26, 16}, {S::Line, 26, 16, 16, 26}}, 255, 211, 110); break;
            case 8: cache[8] = drawnCursor({{S::Line, 6, 26, 6, 8}, {S::Line, 6, 8, 16, 4}, {S::Line, 16, 4, 26, 8}, {S::Line, 26, 8, 26, 26}, {S::Line, 16, 4, 16, 26}}, 255, 211, 110); break;
            default: break;  // None and Move: the arrow
        }
    }
    return cache[intent] != nullptr ? cache[intent] : SDL_GetDefaultCursor();
}

}  // namespace

// Ctrl (or Cmd) with a click: attack whatever is under it; Alt: force march.
void Input::modifiers(SDL_Keymod mod) { illyria_set_keys((mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) ? 1 : 0, (mod & SDL_KMOD_ALT) ? 1 : 0); }

void Input::pointer(int type, const SDL_Event& e, float x, float y, int button) {
    (void)e;
    illyria_set_mouse(1);  // left selects, right orders, middle pans (Gestures)
    // The clock the frame's own Gestures::update reads (platform::nowMs): a press's time must be on it, or a right press
    // looks held for 300 ms the moment the next frame runs and every right drag with men selected is a march.
    illyria_pointer(type, 1, x, y, button, platform::nowMs());
}

void Input::sendCameraKeys(bool shift) {
    int across = edgeX_, ahead = edgeY_, turn = 0, zoom = 0;
    for (SDL_Scancode code : held_) {
        bool panned = false;
        for (const Pan& p : kPan) {
            if (p.code != code) continue;
            panned = true;
            // Shift turns the view with the arrows (W A S D keep panning: shift is the box's).
            if (shift && p.arrow) turn -= p.across;
            else across += p.across;
            ahead += p.ahead;
        }
        if (panned) continue;
        if (code == SDL_SCANCODE_Q) turn += 1;
        if (code == SDL_SCANCODE_E) turn -= 1;
        if (code == SDL_SCANCODE_R) zoom += 1;
        if (code == SDL_SCANCODE_F) zoom -= 1;
    }
    const auto one = [](int v) { return std::clamp(v, -1, 1); };
    illyria_camera_keys(one(across), one(ahead), one(turn), one(zoom));
}

void Input::setMode(int mode) {
    illyria_set_order_mode(mode);
    orderMode_ = mode;
}

void Input::pickFormation(int n) {
    if (formationIds_.empty()) {
        Json f;
        if (Json::parse(illyria_formations(), f))
            for (const Json& x : f.items) formationIds_.push_back(static_cast<int>(x.num("id")));
    }
    if (n == 0) illyria_scatter();
    else if (static_cast<size_t>(n) <= formationIds_.size()) illyria_set_formation(formationIds_[static_cast<size_t>(n) - 1]);
}

void Input::stepPace(int by) {
    static const float kPaces[] = {0.25f, 0.5f, 1, 2, 4};
    Json hud;
    Json::parse(illyria_hud(), hud);
    const float slow = static_cast<float>(hud.num("slow", 1));
    const float pace = slow < 0.999f ? slow : static_cast<float>(hud.num("speed", 1));
    size_t at = 0;
    for (size_t i = 0; i < 5; ++i)
        if (std::abs(kPaces[i] - pace) < std::abs(kPaces[at] - pace)) at = i;
    static const char* const kNames[] = {"Quarter speed", "Half speed", "Normal speed", "Double speed", "Four times speed"};
    const int to = std::clamp(static_cast<int>(at) + by, 0, 4);
    illyria_set_pace(kPaces[to]);
    hud_.say(kNames[to]);
}

void Input::letGo() {
    if (button_) illyria_pointer(3, 1, 0, 0, 0, platform::nowMs());  // (a box or a facing in hand is dropped, not given)
    button_ = 0;
    captured_ = false;
    if (rallyHeld_) illyria_rally_aim(0);
    rallyHeld_ = false;
    illyria_set_shift(0);
    illyria_set_keys(0, 0);
    held_.clear();
    edgeX_ = edgeY_ = 0;
    sendCameraKeys(false);
}

void Input::frame(SDL_Window* window) {
    const bool menu = hud_.menuOpen();
    if (menu && !wasMenu_) {
        letGo();
        SDL_SetCursor(SDL_GetDefaultCursor());
    }
    wasMenu_ = menu;
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    const bool edges = (flags & SDL_WINDOW_FULLSCREEN) && (flags & SDL_WINDOW_INPUT_FOCUS) && controls().edgeScroll && hud_.playing() && !menu;
    if (edges != grabbed_) {
        grabbed_ = edges;
        SDL_SetWindowMouseGrab(window, edges);  // (on two screens the pointer would run off onto the other)
    }
    int x = 0, y = 0;
    if (edges && !button_ && !captured_) {
        float mx = 0, my = 0;
        int w = 0, h = 0;
        SDL_GetMouseState(&mx, &my);
        SDL_GetWindowSize(window, &w, &h);
        constexpr float kEdge = 2;
        x = mx <= kEdge ? -1 : mx >= static_cast<float>(w) - 1 - kEdge ? 1 : 0;
        y = my <= kEdge ? 1 : my >= static_cast<float>(h) - 1 - kEdge ? -1 : 0;
    }
    if (x != edgeX_ || y != edgeY_) {
        edgeX_ = x, edgeY_ = y;
        sendCameraKeys((SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
    }
}

void Input::key(const SDL_KeyboardEvent& k) {
    const SDL_Scancode pressed = k.scancode;
    // On the menu's pages a key is itself; in play it is whatever the player has given it to do (keymap.h).
    const bool itself = k.down && (hud_.menuOpen() || hud_.labResultOpen());
    const SDL_Scancode c = itself ? pressed : static_cast<SDL_Scancode>(keyMap().meaning(pressed));
    const bool shift = (k.mod & SDL_KMOD_SHIFT) != 0;
    const bool ctrl = (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0, alt = (k.mod & SDL_KMOD_ALT) != 0;

    if (!k.down) {
        // The Rally: the key held shows how far the lord's call carries; let go, he calls.
        if (c == SDL_SCANCODE_Y && rallyHeld_) {
            rallyHeld_ = false;
            illyria_rally_aim(0);
            illyria_rally();
        }
        if (c == SDL_SCANCODE_LSHIFT || c == SDL_SCANCODE_RSHIFT) illyria_set_shift(0);
        if (c == SDL_SCANCODE_LCTRL || c == SDL_SCANCODE_RCTRL || c == SDL_SCANCODE_LGUI || c == SDL_SCANCODE_RGUI || c == SDL_SCANCODE_LALT ||
            c == SDL_SCANCODE_RALT)
            modifiers(k.mod);
        if (c == SDL_SCANCODE_LGUI || c == SDL_SCANCODE_RGUI) held_.clear();  // (a Mac sends no key up for a key let go while Cmd is down)
        if (held_.erase(c) || c == SDL_SCANCODE_LSHIFT || c == SDL_SCANCODE_RSHIFT || c == SDL_SCANCODE_LGUI || c == SDL_SCANCODE_RGUI) sendCameraKeys(shift);
        return;
    }

    if (hud_.bindingKey()) {
        if (!k.repeat) hud_.bindKey(pressed);
        return;
    }
    if ((pressed == SDL_SCANCODE_RETURN || pressed == SDL_SCANCODE_KP_ENTER) && alt) {
        if (!k.repeat) hud_.toggleFullScreen();
        return;
    }
    if (hud_.menuOpen()) {
        if (k.repeat && c != SDL_SCANCODE_UP && c != SDL_SCANCODE_DOWN) return;
        switch (c) {
            case SDL_SCANCODE_UP: hud_.menuKey(Key::Up); break;
            case SDL_SCANCODE_DOWN: hud_.menuKey(Key::Down); break;
            case SDL_SCANCODE_LEFT: hud_.menuKey(Key::Left); break;
            case SDL_SCANCODE_RIGHT: hud_.menuKey(Key::Right); break;
            case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: hud_.menuKey(Key::Enter); break;
            case SDL_SCANCODE_ESCAPE: hud_.menuKey(Key::Back); break;
            case SDL_SCANCODE_W:
                if (hud_.labListOpen()) hud_.labWatchRow();  // the Tactics Lab's list: watch the drill under the cursor
                break;
            case SDL_SCANCODE_C: hud_.menuCycleColour(shift ? -1 : 1); break;
            default: break;
        }
        return;
    }

    if (hud_.rollOpen() && c != SDL_SCANCODE_P) {  // (the pause is the game's own)
        switch (c) {
            case SDL_SCANCODE_UP: case SDL_SCANCODE_W: hud_.rollKey(Key::Up); break;
            case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: hud_.rollKey(Key::Down); break;
            case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: hud_.rollKey(Key::Left); break;
            case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: hud_.rollKey(Key::Right); break;
            case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: hud_.rollKey(Key::Enter); break;
            case SDL_SCANCODE_ESCAPE: hud_.openMenu(); break;
            case SDL_SCANCODE_TAB: hud_.rollMen(); break;
            case SDL_SCANCODE_MINUS: case SDL_SCANCODE_EQUALS: hud_.rollPace(); break;
            default: break;
        }
        return;
    }

    // The Tactics Lab's result card is up: its own keys (before the camera's, which W and S are while a fight runs).
    if (hud_.labResultOpen() && !k.repeat && !ctrl && !alt) {
        switch (c) {
            case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: hud_.labAfter(Hud::LabAfter::Again); return;
            case SDL_SCANCODE_S: hud_.labAfter(Hud::LabAfter::Swap); return;
            case SDL_SCANCODE_N: hud_.labAfter(Hud::LabAfter::Next); return;
            case SDL_SCANCODE_W: hud_.labAfter(Hud::LabAfter::Watch); return;
            case SDL_SCANCODE_ESCAPE: hud_.labAfter(Hud::LabAfter::Back); return;
            default: break;
        }
    }

    if (c == SDL_SCANCODE_LSHIFT || c == SDL_SCANCODE_RSHIFT) {
        illyria_set_shift(1);
        sendCameraKeys(true);
    }
    if (c == SDL_SCANCODE_LCTRL || c == SDL_SCANCODE_RCTRL || c == SDL_SCANCODE_LGUI || c == SDL_SCANCODE_RGUI || c == SDL_SCANCODE_LALT ||
        c == SDL_SCANCODE_RALT)
        modifiers(k.mod);
    if (isCameraKey(c) && !ctrl) {  // (with Alt too: the view moves while a force march is being given)
        held_.insert(c);
        sendCameraKeys(shift);
        return;
    }
    if (c == SDL_SCANCODE_N && !k.repeat && !ctrl && !alt) {
        illyria_north_up();
        return;
    }
    if (k.repeat) return;
    if (c == SDL_SCANCODE_RETURN || c == SDL_SCANCODE_KP_ENTER) {
        // A battle waiting on its deployment begins; one that is over is fought again (a march's: on to its camp); in a
        // fight, the camera goes to where it is fiercest.
        if (hud_.deploying()) illyria_begin_battle();
        else if (hud_.resultOpen()) hud_.afterBattle(Hud::After::Again);
        else if (hud_.recruitHere()) return;
        else if (hud_.actHere()) return;  // (a Conquest: what the sign with Enter on it does)
        else if (!illyria_hot_spot()) hud_.say("No fighting to see yet");
        return;
    }
    if (hud_.resultOpen() && (pressed == SDL_SCANCODE_C || pressed == SDL_SCANCODE_ESCAPE) && !ctrl && !alt) {
        hud_.afterBattle(pressed == SDL_SCANCODE_C ? Hud::After::ChangeArmy : Hud::After::Menu);
        return;
    }
    if (c == SDL_SCANCODE_SLASH) {
        hud_.toggleHelp();
        return;
    }
    if (const int d = digitOf(c); d >= 0) {
        if (keypad(c) || shift) pickFormation(d);
        else if (alt || ctrl) {
            Json st;
            Json::parse(illyria_hud(), st);
            if (st.num("selCount") > 0) illyria_group(1, d), hud_.say("Group " + std::to_string(d) + " made");
            else hud_.say("Select soldiers first");
        }
        else if (illyria_group(0, d) >= 0) {
            const Uint64 now = SDL_GetTicks();
            if (lastGroup_ == d && now - lastGroupMs_ < 450) illyria_focus_selection();
            lastGroup_ = d;
            lastGroupMs_ = now;
        } else {
            hud_.say("No group " + std::to_string(d) + " yet: Alt + " + std::to_string(d) + " makes it");
        }
        return;
    }
    if (c == SDL_SCANCODE_A && ctrl && !alt) {
        if (shift) illyria_select_all();
        else illyria_select_on_screen();
        return;
    }
    if (ctrl || alt) return;  // (the system's shortcuts)
    switch (c) {
        case SDL_SCANCODE_X: illyria_scatter(); break;
        case SDL_SCANCODE_LEFTBRACKET: hud_.bannerKey(); break;
        case SDL_SCANCODE_Z: setMode(orderMode_ == 1 ? 0 : 1); break;
        case SDL_SCANCODE_G: {
            if (shift) {
                hud_.split();
                break;
            }
            Json st;
            Json::parse(illyria_hud(), st);
            const int slot = st.num("selCount") > 0 ? illyria_group(2, 0) : -2;
            hud_.say(slot == -2 ? "Select soldiers first" : slot < 0 ? "All ten groups are in use" : "Group " + std::to_string(slot) + " made");
            break;
        }
        case SDL_SCANCODE_V: setMode(orderMode_ == 2 ? 0 : 2); break;
        case SDL_SCANCODE_M: hud_.toggleMinimap(); break;  // the map in the corner
        case SDL_SCANCODE_BACKSLASH:  // the screen's text away, for a clean picture
            hud_.toggleHud();
            break;
        case SDL_SCANCODE_I: hud_.toggleStats(); break;    // the developer line: frame rate and where the frame went
        case SDL_SCANCODE_T: illyria_special(); break;   // archers: the next click is where their fire arrows go; a grenadier's next tap lays a satchel (Shift+tap: a line); the hyena-folk raid
        case SDL_SCANCODE_L: illyria_detonate(); break;  // the next tap is the satchel to set off
        case SDL_SCANCODE_SPACE: illyria_stop(); break;  // they drop what they were told and stand where they are
        case SDL_SCANCODE_K:  // Hold: keep their place (again: back to support). With Shift: hold fire (again: at will)
            if (shift) illyria_hold_fire();
            else illyria_hold();
            break;
        case SDL_SCANCODE_Y:  // the lord's Rally: its ring on the ground while the key is held, the call when it is let go
            rallyHeld_ = true;
            illyria_rally_aim(1);
            break;
        case SDL_SCANCODE_J:  // the next squad standing idle
            if (!illyria_next_idle()) hud_.say("No squad is idle");
            break;
        case SDL_SCANCODE_COMMA: illyria_guard(); break;  // the next click is the squad of yours to guard
        case SDL_SCANCODE_SEMICOLON: illyria_take(); break;     // hyena-folk: the next click is the satchel to take up
        case SDL_SCANCODE_APOSTROPHE: illyria_light(); break;   // a satchel carrier: the next click is whom he runs at, fuse lit
        case SDL_SCANCODE_PERIOD:  // to a call for help, the nearest free squad picked
            if (!illyria_answer_call()) hud_.say("Nobody is calling for help");
            break;
        case SDL_SCANCODE_O: illyria_gate(shift ? 1 : 0); break;
        case SDL_SCANCODE_C: illyria_focus_selection(); break;
        case SDL_SCANCODE_U: hud_.say(illyria_ungroup() ? "Group broken up" : "No whole group is selected"); break;
        case SDL_SCANCODE_H: illyria_select_heroes(); break;
        case SDL_SCANCODE_GRAVE: illyria_plan(0); break;      // ` : planning on; again releases what is held
        case SDL_SCANCODE_BACKSPACE: illyria_plan(2); break;  // drops what is held and leaves planning
        case SDL_SCANCODE_TAB: illyria_cycle_group(shift ? -1 : 1); break;  // the next group of units (Shift: the previous)
        case SDL_SCANCODE_ESCAPE:
            // Puts away what is up or in hand (the help, a tool, a clean picture, an order mode); else pauses the game and
            // brings up the menu (Esc again: back).
            if (hud_.helpOpen()) {
                hud_.toggleHelp();
                break;
            }
            if (hud_.sandboxPutAway()) break;
            if (hud_.hudHidden()) {
                hud_.toggleHud();
                break;
            }
            if (orderMode_ || illyria_order_mode()) setMode(0);
            else hud_.openMenu();
            break;
        case SDL_SCANCODE_P: {  // (Esc pauses too, with the menu)
            const bool on = !hud_.paused();
            hud_.setPaused(on);
            awayPaused_ = false;
            if (!on) hud_.say("Fight on");
            else if (hud_.hudHidden()) hud_.say("Paused");
            break;
        }
        case SDL_SCANCODE_MINUS: case SDL_SCANCODE_KP_MINUS: stepPace(-1); break;
        case SDL_SCANCODE_EQUALS: case SDL_SCANCODE_KP_PLUS: stepPace(1); break;
        default: break;
    }
}

void Input::handle(const SDL_Event& e) {
    if (hud_.filmUp()) {  // any key or button is for the film, but a modifier by itself and the full screen's Alt+Enter
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) hud_.filmPress(false), captured_ = true;
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            const SDL_Scancode c = e.key.scancode;
            if ((c == SDL_SCANCODE_RETURN || c == SDL_SCANCODE_KP_ENTER) && (e.key.mod & SDL_KMOD_ALT)) key(e.key);
            else if ((c < SDL_SCANCODE_LCTRL || c > SDL_SCANCODE_RGUI) && !(e.key.mod & (SDL_KMOD_GUI | SDL_KMOD_ALT | SDL_KMOD_CTRL))) hud_.filmPress(c == SDL_SCANCODE_ESCAPE);
        }
        if (e.type != SDL_EVENT_WINDOW_FOCUS_LOST && e.type != SDL_EVENT_MOUSE_BUTTON_UP) return;
    }
    if (hud_.landingUp()) {  // the same for the ship coming in
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) illyria_landing_end(), captured_ = true;
        if (e.type == SDL_EVENT_FINGER_DOWN) illyria_landing_end();
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            const SDL_Scancode c = e.key.scancode;
            if ((c == SDL_SCANCODE_RETURN || c == SDL_SCANCODE_KP_ENTER) && (e.key.mod & SDL_KMOD_ALT)) key(e.key);
            else if ((c < SDL_SCANCODE_LCTRL || c > SDL_SCANCODE_RGUI) && !(e.key.mod & (SDL_KMOD_GUI | SDL_KMOD_ALT | SDL_KMOD_CTRL))) illyria_landing_end();
        }
        if (e.type != SDL_EVENT_WINDOW_FOCUS_LOST && e.type != SDL_EVENT_MOUSE_BUTTON_UP) return;
    }
    switch (e.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            if (e.button.which == SDL_TOUCH_MOUSEID) break;
            if (e.button.button > SDL_BUTTON_RIGHT) {  // a side button: a key, if the player has given it something to do
                const int key = kMouseKey + e.button.button;
                if (!hud_.bindingKey() && keyMap().meaning(key) == key) break;
                SDL_KeyboardEvent k{};
                k.scancode = static_cast<SDL_Scancode>(key);
                k.mod = SDL_GetModState();
                k.down = true;
                this->key(k);
                break;
            }
            if (button_ || captured_) break;  // (one button at a time: a second would end the first one's drag)
            if (hud_.click(e.button.x, e.button.y, e.button.button == SDL_BUTTON_LEFT)) {
                captured_ = true;
                break;
            }
            if (hud_.menuOpen()) break;
            modifiers(SDL_GetModState());
            button_ = e.button.button;
            pointer(0, e, e.button.x, e.button.y, e.button.button - 1);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (e.button.button > SDL_BUTTON_RIGHT) {
                const int key = kMouseKey + e.button.button;
                if (keyMap().meaning(key) == key) break;
                SDL_KeyboardEvent k{};
                k.scancode = static_cast<SDL_Scancode>(key);
                k.mod = SDL_GetModState();
                this->key(k);
                break;
            }
            if (captured_) {
                captured_ = false;
                hud_.release();
                break;
            }
            if (e.button.button != button_) break;
            button_ = 0;
            pointer(2, e, e.button.x, e.button.y, e.button.button - 1);
            break;
        }
        case SDL_EVENT_MOUSE_MOTION: {
            if (hud_.menuOpen()) hud_.setPointer(e.motion.x, e.motion.y);
            if (captured_) {
                hud_.drag(e.motion.x, e.motion.y);  // (a press on the minimap goes on steering the camera)
                break;
            }
            if (hud_.menuOpen()) break;
            pointer(1, e, e.motion.x, e.motion.y, 0);
            hud_.setPointer(e.motion.x, e.motion.y);
            if (!e.motion.state && !hud_.rollOpen()) SDL_SetCursor(cursorFor(illyria_hover(e.motion.x, e.motion.y)));
            else if (e.motion.state & SDL_BUTTON_RMASK) SDL_SetCursor(SDL_GetDefaultCursor());
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            const float x = e.wheel.mouse_x, y = e.wheel.mouse_y;
            if (hud_.wheel(x, y, e.wheel.y) || hud_.menuOpen()) break;  // (over a strip of cards with pages, or a list: the wheel turns them)
            const Uint64 now = SDL_GetTicks();
            // A mouse's wheel zooms; a trackpad's two-finger swipe pans (the page tells them apart the same way: whole notches or not).
            const bool fine = e.wheel.x != 0 || std::abs(e.wheel.y - std::round(e.wheel.y)) > 1e-3f;
            if (fine || now - wheelMs_ > 300) trackpad_ = fine;
            wheelMs_ = now;
            // (A mouse whose wheel scrolls smoothly looks like a trackpad: the Controls page says which it is.)
            if (controls().wheel == ControlSettings::Zoom) trackpad_ = false;
            else if (controls().wheel == ControlSettings::Pan) trackpad_ = true;
            if (trackpad_) illyria_scroll(e.wheel.x * 10.0f, -e.wheel.y * 10.0f, x, y);
            else {
                // Rolled away from you is nearer, whichever way the system scrolls its pages.
                const float away = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                illyria_wheel((controls().wheelReversed ? away : -away) * 100.0f * ControlSettings::speedOf(controls().zoomSpeed), x, y);
            }
            break;
        }
        case SDL_EVENT_PINCH_UPDATE: {
            if (hud_.menuOpen()) break;
            float x = 0, y = 0;
            SDL_GetMouseState(&x, &y);
            illyria_pinch(e.pinch.scale, 0, x, y);
            break;
        }
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: key(e.key); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            letGo();
            // The battle waits while the player is in another window (the chat, the recorder), and goes on when they are back.
            if (controls().pauseAway && !unattended_ && hud_.playing() && !hud_.menuOpen() && !hud_.deploying() && !hud_.resultOpen() && !hud_.paused()) {
                hud_.setPaused(true);
                awayPaused_ = true;
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            if (awayPaused_ && !hud_.menuOpen()) hud_.setPaused(false);
            awayPaused_ = false;
            break;
        default: break;
    }
}

}  // namespace illyria::native
