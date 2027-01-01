#pragma once

// The intro film (tools/intro; docs/INTRO.md), played inside the game's own window: the machine decodes it and keeps its sound
// and picture together, and each picture is handed over as a texture for the HUD to draw (hud_film.cpp). macOS plays it with
// AVFoundation (film_mac.mm), the browser with a <video> of its own that is never on the page (web/film_web.cpp). Elsewhere there
// is no film (film_none.cpp), and the game opens on its menu.

namespace illyria::native::film {

enum class State {
    Opening,  // being fetched or got ready: nothing to show yet
    Held,     // a browser gives no sound until a key or a button is pressed: it waits for resume()
    Playing,
    Over,     // at its end, closed, or it could not be played
};

bool available();
void setMuted(bool muted);  // (--no-sound) before open()
void open(float volume);    // from the start
void resume();              // from a press the browser saw: Held becomes Playing
void close();
State state();
// The picture for this moment as a GL texture, rows from the top, and its size; 0 until there is one. The frame's own thread.
unsigned picture(int& w, int& h);

}  // namespace illyria::native::film
