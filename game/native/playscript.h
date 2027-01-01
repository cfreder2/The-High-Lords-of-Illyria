#pragma once

// The --play script (docs/PLAYTEST.md): one command a line, "#" comments. This file is only the reader, with no SDL
// or game in it, so tests/test_playscript.cpp can check the grammar on every platform. The runner that feeds the
// commands into the game's own input path is playrun.h (a build with -DILLYRIA_DEV_HOOKS=ON only).

#include <string>
#include <vector>

namespace illyria::native::play {

enum class Op {
    Size,       // size W H            (window, in points)
    Start,      // start conquest | skirmish ford | skirmish siege | march | horde | ctf | koth [site N] [teams N] [watch]  [lord N] [easy]
    Key,        // key NAME [down|up|SECONDS]
    Mouse,      // mouse X Y
    Click,      // click left|right|middle [X Y]
    Drag,       // drag left|right|middle X1 Y1 X2 Y2 [SECONDS [HOLD]]
    Wheel,      // wheel DY            (notches; SDL's wheel.y: positive rolls the wheel away from you, which zooms in)
    Select,     // select all | N      (all: the soldiers on screen, as Ctrl+A; N: the squad card of that index)
    Shot,       // shot NAME [full]
    Stats,      // stats
    Spread,     // spread             (one line: the local side's men: count, bounding box, 5-95 percent extent)
    Cards,     // cards              (one line: each squad card's index, name, men alive; the `select N` numbers)
    Wait,       // wait SECONDS        (wall clock)
    WaitTicks,  // wait_ticks N        (simulation ticks, 30 a second)
    Speed,      // speed N
    CameraLand, // camera_land X Y DISTANCE YAW   (metres on the continent: a conquest)
    Camera,     // camera X Y DISTANCE YAW   (battle metres, as --camera)
    Deaths,     // deaths spawn X Y | melee X Y | blast | fell | burn | cut | shot   (the death demo: every unit type in a grid, then killed that way; or two lines set to fight there)
    Boulder,    // boulder men X Y DX DY N [own] | throw X Y TX TY | count | ground X Y   (the boulder demo: standing men, a stone thrown, the toll)
    Works,      // works squad SIDE TYPE N X Y TX TY [garrison] | count   (the works demo: a squad raised where it is wanted; the works' state)
    Sandbox,    // sandbox squad SIDE TYPE N DX DY | fight SIDE 0|1 | cast WHAT DX DY [DIRX DIRY]   (set pieces: a squad set down DX, DY metres from the field's middle)
    Focus,      // focus away | back    (the window loses the keyboard, or has it again)
    Mood,       // mood N | place        (the sky: Renderer::setMood)
    Lab,        // lab menu | list | drill N [side 0|1] [watch]   (the Tactics Lab: the title menu, its list, or drill N (from 1) begun and waiting for Enter)
    Print,      // print TEXT...       (a line to stdout, to mark a place in the log)
    Quit,       // quit
};

enum class KeyAction { Press, Down, Up };

// The number of a battlefield with set pieces by its key (game/src/arenas.cpp: pass 1 .. bowl 6; 0: no such).
int arenaNumber(const std::string& key);

struct Command {
    Op op = Op::Quit;
    int line = 0;  // in the script, from 1
    double a = 0, b = 0, c = 0, d = 0, seconds = 0, hold = 0;  // the numbers, in the order written
    int button = 1;         // 1 left, 2 middle, 3 right (SDL's numbering)
    bool hasPoint = false;  // Click: X Y given; Camera: UP and PITCH given
    double up = 0, pitch = 0;
    bool all = false;       // Select all
    bool full = false;      // Shot: the drawable's pixels, not the window's points
    bool easy = false;      // Start
    int lord = -1;          // Start
    int arena = 0;          // Start sandbox: a battlefield with set pieces (arenaNumber; 0: a place)
    std::string word;       // Sandbox cast: what
    int place = -1;         // Start sandbox (or another match): which of the continent's places (-1: the first recommended)
    int site = -1;          // Start koth: which of King of the Hill's sites (-1: a fair one at random)
    int teams = 2;          // Start koth: 2 to 4
    bool landing = false;  // a conquest: the ship coming in first (else at once in play)
    bool watch = false;     // Start koth: every team the computer's (the person at seat 0 watches blue)
    int seed = 1;           // Start koth: the match's seed
    int budget = 0;         // Start skirmish: the gold each side raises (0: the classic muster of the Ford and the village siege)
    bool defend = false;    // Start skirmish siege or capital: the player keeps the walls
    bool deploy = false;    // Start skirmish: with the deployment pause and the opening glide (else the clock runs at once)
    int scancode = 0;       // Key: the USB usage id, which is SDL's scancode
    KeyAction action = KeyAction::Press;
    std::string text;  // Start: the mode ("conquest", "skirmish ford", ...); Shot: the name; Key: the name; Print: the text
};

struct Script {
    std::vector<Command> commands;
    std::vector<std::string> errors;  // "line N: what is wrong"; a script with any error is not run
    bool ok() const { return errors.empty(); }
};

Script parse(const std::string& text);

// The USB usage id (SDL's scancode) of a key name, or 0 if it has none here: a-z, 0-9, space, tab, return, escape,
// backspace, backtick, slash, minus, equals, left/right/up/down, shift, ctrl, alt, cmd.
int scancodeOf(const std::string& name);

}  // namespace illyria::native::play
