// The few SDL calls the HUD and the input make (native/hud*.cpp, native/input.cpp), done with the browser's own means, so that
// both are the same code here as on the desktop. SDL itself is not linked: only its headers are used, for the events' and the
// keys' types. The events are made from the browser's in platform_web.cpp.

#include <SDL3/SDL.h>
#include <emscripten/emscripten.h>

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

#include "sdl_web.h"

namespace illyria::web {
SDL_Keymod gMods = SDL_KMOD_NONE;
float gMouseX = 0, gMouseY = 0;

namespace {
// KeyboardEvent.code of the keys that are not a letter or a digit, and their names on a US keyboard.
struct KeyRow {
    const char* code;
    SDL_Scancode scan;
    const char* name;
};
constexpr KeyRow kKeys[] = {
    {"Enter", SDL_SCANCODE_RETURN, "Return"}, {"Escape", SDL_SCANCODE_ESCAPE, "Escape"}, {"Backspace", SDL_SCANCODE_BACKSPACE, "Backspace"},
    {"Tab", SDL_SCANCODE_TAB, "Tab"}, {"Space", SDL_SCANCODE_SPACE, "Space"}, {"Minus", SDL_SCANCODE_MINUS, "-"}, {"Equal", SDL_SCANCODE_EQUALS, "="},
    {"BracketLeft", SDL_SCANCODE_LEFTBRACKET, "["}, {"BracketRight", SDL_SCANCODE_RIGHTBRACKET, "]"}, {"Backslash", SDL_SCANCODE_BACKSLASH, "\\"},
    {"Semicolon", SDL_SCANCODE_SEMICOLON, ";"}, {"Quote", SDL_SCANCODE_APOSTROPHE, "'"}, {"Backquote", SDL_SCANCODE_GRAVE, "`"},
    {"Comma", SDL_SCANCODE_COMMA, ","}, {"Period", SDL_SCANCODE_PERIOD, "."}, {"Slash", SDL_SCANCODE_SLASH, "/"}, {"CapsLock", SDL_SCANCODE_CAPSLOCK, "CapsLock"},
    {"IntlBackslash", SDL_SCANCODE_NONUSBACKSLASH, "<"}, {"Insert", SDL_SCANCODE_INSERT, "Insert"}, {"Home", SDL_SCANCODE_HOME, "Home"},
    {"PageUp", SDL_SCANCODE_PAGEUP, "PageUp"}, {"Delete", SDL_SCANCODE_DELETE, "Delete"}, {"End", SDL_SCANCODE_END, "End"}, {"PageDown", SDL_SCANCODE_PAGEDOWN, "PageDown"},
    {"ArrowRight", SDL_SCANCODE_RIGHT, "Right"}, {"ArrowLeft", SDL_SCANCODE_LEFT, "Left"}, {"ArrowDown", SDL_SCANCODE_DOWN, "Down"}, {"ArrowUp", SDL_SCANCODE_UP, "Up"},
    {"NumpadDivide", SDL_SCANCODE_KP_DIVIDE, "Keypad /"}, {"NumpadMultiply", SDL_SCANCODE_KP_MULTIPLY, "Keypad *"}, {"NumpadSubtract", SDL_SCANCODE_KP_MINUS, "Keypad -"},
    {"NumpadAdd", SDL_SCANCODE_KP_PLUS, "Keypad +"}, {"NumpadEnter", SDL_SCANCODE_KP_ENTER, "Keypad Enter"}, {"NumpadDecimal", SDL_SCANCODE_KP_PERIOD, "Keypad ."},
    {"ControlLeft", SDL_SCANCODE_LCTRL, "Left Ctrl"}, {"ShiftLeft", SDL_SCANCODE_LSHIFT, "Left Shift"}, {"AltLeft", SDL_SCANCODE_LALT, "Left Alt"}, {"MetaLeft", SDL_SCANCODE_LGUI, "Left Cmd"},
    {"ControlRight", SDL_SCANCODE_RCTRL, "Right Ctrl"}, {"ShiftRight", SDL_SCANCODE_RSHIFT, "Right Shift"}, {"AltRight", SDL_SCANCODE_RALT, "Right Alt"}, {"MetaRight", SDL_SCANCODE_RGUI, "Right Cmd"},
};
}  // namespace

SDL_Scancode scancodeOf(const char* code) {
    if (std::strncmp(code, "Key", 3) == 0 && code[3] >= 'A' && code[3] <= 'Z' && !code[4]) return static_cast<SDL_Scancode>(SDL_SCANCODE_A + (code[3] - 'A'));
    const auto digit = [](char c, SDL_Scancode one, SDL_Scancode zero) { return c == '0' ? zero : static_cast<SDL_Scancode>(one + (c - '1')); };
    if (std::strncmp(code, "Digit", 5) == 0 && std::isdigit(static_cast<unsigned char>(code[5]))) return digit(code[5], SDL_SCANCODE_1, SDL_SCANCODE_0);
    if (std::strncmp(code, "Numpad", 6) == 0 && std::isdigit(static_cast<unsigned char>(code[6]))) return digit(code[6], SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_0);
    if (code[0] == 'F' && std::isdigit(static_cast<unsigned char>(code[1])))
        if (const int n = std::atoi(code + 1); n >= 1 && n <= 12) return static_cast<SDL_Scancode>(SDL_SCANCODE_F1 + n - 1);
    for (const KeyRow& k : kKeys)
        if (std::strcmp(code, k.code) == 0) return k.scan;
    return SDL_SCANCODE_UNKNOWN;
}
}  // namespace illyria::web

using namespace illyria::web;

// clang-format off
EM_JS(int, js_full_screen, (), { return document.fullscreenElement || document.webkitFullscreenElement ? 1 : 0; });
EM_JS(int, js_focused, (), { return document.hasFocus() ? 1 : 0; });
// In full screen Chrome and Edge let the game have the keys a browser keeps (Ctrl + W, beside the hand's; Esc, the menu).
EM_JS(void, js_set_full_screen, (int on), {
    const d = document, e = d.documentElement;
    if (!on) { if (d.fullscreenElement) d.exitFullscreen(); else if (d.webkitFullscreenElement) d.webkitExitFullscreen(); return; }
    if (navigator.userActivation && !navigator.userActivation.isActive) return;  // (a browser grants it to a press only)
    const ask = e.requestFullscreen || e.webkitRequestFullscreen;
    if (!ask) return;
    Promise.resolve(ask.call(e)).then(() => navigator.keyboard && navigator.keyboard.lock && navigator.keyboard.lock()).catch(() => {});
});
EM_JS(void, js_cursor, (const char* css), { document.getElementById("canvas").style.cursor = UTF8ToString(css); });
// A cursor drawn by the game, as the CSS that shows it (kept: a cursor is made once).
EM_JS(char*, js_cursor_css, (const uint8_t* rgba, int w, int h, int x, int y), {
    const c = document.createElement("canvas");
    c.width = w; c.height = h;
    c.getContext("2d").putImageData(new ImageData(new Uint8ClampedArray(HEAPU8.slice(rgba, rgba + w * h * 4)), w, h), 0, 0);
    return stringToNewUTF8("url(" + c.toDataURL() + ") " + x + " " + y + ", crosshair");
});
EM_JS(void, js_open_url, (const char* url), { window.open(UTF8ToString(url), "_blank", "noopener"); });
// clang-format on

struct SDL_Cursor {
    std::string css;
};

extern "C" {

Uint64 SDL_GetTicks(void) { return static_cast<Uint64>(emscripten_get_now()); }
SDL_Keymod SDL_GetModState(void) { return gMods; }
SDL_MouseButtonFlags SDL_GetMouseState(float* x, float* y) {
    if (x) *x = gMouseX;
    if (y) *y = gMouseY;
    return 0;
}

SDL_Window* SDL_GL_GetCurrentWindow(void) {
    static int one;
    return reinterpret_cast<SDL_Window*>(&one);
}
SDL_WindowFlags SDL_GetWindowFlags(SDL_Window*) { return (js_full_screen() ? SDL_WINDOW_FULLSCREEN : 0) | (js_focused() ? SDL_WINDOW_INPUT_FOCUS : 0); }
bool SDL_SetWindowFullscreen(SDL_Window*, bool on) {
    js_set_full_screen(on ? 1 : 0);
    return true;
}
bool SDL_GetWindowSize(SDL_Window*, int* w, int* h) {
    if (w) *w = EM_ASM_INT({ return window.innerWidth; });
    if (h) *h = EM_ASM_INT({ return window.innerHeight; });
    return true;
}
bool SDL_SetWindowMouseGrab(SDL_Window*, bool) { return true; }  // (a browser has no such thing)
bool SDL_PushEvent(SDL_Event*) { return true; }                   // (the only one pushed is "quit": the browser's own to do)
bool SDL_OpenURL(const char* url) {
    js_open_url(url);
    return true;
}

SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode scancode, SDL_Keymod, bool) { return static_cast<SDL_Keycode>(scancode); }
const char* SDL_GetKeyName(SDL_Keycode key) { return SDL_GetScancodeName(static_cast<SDL_Scancode>(key)); }
const char* SDL_GetScancodeName(SDL_Scancode s) {
    static char buf[16];
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return buf[0] = static_cast<char>('A' + s - SDL_SCANCODE_A), buf[1] = 0, buf;
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_0) return buf[0] = s == SDL_SCANCODE_0 ? '0' : static_cast<char>('1' + s - SDL_SCANCODE_1), buf[1] = 0, buf;
    if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_0) return std::snprintf(buf, sizeof buf, "Keypad %d", s == SDL_SCANCODE_KP_0 ? 0 : s - SDL_SCANCODE_KP_1 + 1), buf;
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return std::snprintf(buf, sizeof buf, "F%d", s - SDL_SCANCODE_F1 + 1), buf;
    for (const auto& k : kKeys)
        if (k.scan == s) return k.name;
    return "";
}

SDL_Surface* SDL_CreateSurface(int w, int h, SDL_PixelFormat format) {
    SDL_Surface* s = static_cast<SDL_Surface*>(std::calloc(1, sizeof(SDL_Surface)));
    s->format = format;
    s->w = w, s->h = h, s->pitch = w * 4;
    s->pixels = std::calloc(static_cast<size_t>(w * h), 4);
    return s;
}
void SDL_DestroySurface(SDL_Surface* s) {
    if (s) std::free(s->pixels);
    std::free(s);
}
SDL_Cursor* SDL_CreateColorCursor(SDL_Surface* s, int x, int y) {
    char* css = js_cursor_css(static_cast<const uint8_t*>(s->pixels), s->w, s->h, x, y);
    SDL_Cursor* c = new SDL_Cursor{css};
    std::free(css);
    return c;
}
SDL_Cursor* SDL_CreateSystemCursor(SDL_SystemCursor id) { return new SDL_Cursor{id == SDL_SYSTEM_CURSOR_POINTER ? "pointer" : id == SDL_SYSTEM_CURSOR_NOT_ALLOWED ? "not-allowed" : "default"}; }
SDL_Cursor* SDL_GetDefaultCursor(void) {
    static SDL_Cursor arrow{"default"};
    return &arrow;
}
bool SDL_SetCursor(SDL_Cursor* c) {
    static SDL_Cursor* shown = nullptr;
    if (c && c != shown) js_cursor(c->css.c_str()), shown = c;
    return true;
}

}  // extern "C"
