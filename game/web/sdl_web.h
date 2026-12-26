#pragma once

// The browser's keyboard and mouse as the shell last saw them, for the calls of sdl_web.cpp.

#include <SDL3/SDL.h>

namespace illyria::web {

extern SDL_Keymod gMods;
extern float gMouseX, gMouseY;
SDL_Scancode scancodeOf(const char* code);  // of a KeyboardEvent.code; SDL_SCANCODE_UNKNOWN for a key the game has no use for

}  // namespace illyria::web
