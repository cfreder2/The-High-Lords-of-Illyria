#pragma once

// The desktop's mouse and keyboard, turned into the calls the page's script makes (api.pointer, api.wheel,
// api.cameraKeys, api.stop ...: game/web/index.html). The key map is the page's, key for key
// (see Hud's help for the list). Touch is not handled.

#include <SDL3/SDL.h>

#include <set>
#include <string>
#include <vector>

#include "hud.h"

namespace illyria::native {

class Input {
public:
    explicit Input(Hud& hud) : hud_(hud) {}
    void handle(const SDL_Event& e);
    // Once a frame: the pointer at the edge of a full screen moves the view, and is kept on it while a game is played.
    void frame(SDL_Window* window);
    // The program runs by itself (a bench, a picture): switching away from it does not stop the battle.
    void setUnattended() { unattended_ = true; }

private:
    void pointer(int type, const SDL_Event& e, float x, float y, int button);
    void key(const SDL_KeyboardEvent& k);
    void sendCameraKeys(bool shift);
    void setMode(int mode);
    void pickFormation(int n);
    void stepPace(int by);
    void letGo();  // everything held: the menu came up, or another window took the keyboard
    static void modifiers(SDL_Keymod mod);

    Hud& hud_;
    std::set<SDL_Scancode> held_;  // camera keys down
    bool rallyHeld_ = false;       // Y is down: the Rally's ring shows, and the call goes out when it is let go
    int button_ = 0;               // the mouse button the game has down (SDL's number); another pressed meanwhile is not its
    int edgeX_ = 0, edgeY_ = 0;    // the pointer at the screen's edge: pan right, ahead
    bool wasMenu_ = false, awayPaused_ = false, unattended_ = false, grabbed_ = false;
    bool captured_ = false;        // a press the HUD took: its moves and release are not the game's
    int orderMode_ = 0;
    int lastGroup_ = -1;
    Uint64 lastGroupMs_ = 0;
    bool trackpad_ = false;
    Uint64 wheelMs_ = 0;
    std::string formations_;
    std::vector<int> formationIds_;
};

}  // namespace illyria::native
