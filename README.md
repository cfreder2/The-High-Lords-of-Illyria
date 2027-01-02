# The High Lords of Illyria

A real-time strategy game in two layers. Above, a conquest of a continent after *Warlords*: eight lords, castles and towns, armies marching on roads, heroes, gold. Below, wherever two armies meet, a battle after *Myth: The Fallen Lords*: every soldier is a figure on real ground, arrows fly and can miss. The land you march over is the land you fight on. It also has skirmishes (a flag to raise on the isle at Oakhaven Ford, two sieges, open ground), Horde, King of the Hill and a sandbox. The simulation is a custom C++ engine, deterministic for lockstep play.

**Play the live build:** https://cfreder2.github.io/The-High-Lords-of-Illyria/ (a desktop browser). Every push to `master` deploys it; the version is at the top left.

**Status:** playable, and still changing. The Mac app and the browser build are the same game: the engine draws the menus, the HUD and every screen itself, and the page is one canvas.

## Documents

- [Manual](docs/manual/) (the same text the game's Manual page shows; the controls table is in `docs/manual/21-tables.md`)
- [Game design](docs/GAME_DESIGN.md), [art direction](docs/ART_DIRECTION.md), [units](docs/UNITS.md), [one world](docs/ONE_WORLD.md), [netcode](docs/NETCODE.md), [architecture rules](docs/ARCHITECTURE_RULES.md)
- [Devlog](https://github.com/cfreder2/The-High-Lords-of-Illyria/tree/devlog): screenshots and videos of each build (the `devlog` branch)

## Controls

Press `/` in a battle for the keys; the menu's Controls page lists every key and changes any of them. In short: click to select, right-click the ground to march, drag a box to select several, wheel to zoom, `Space` stops the men selected, `Enter` goes to the fight, `M` shows the map, `Esc` pauses and opens the menu (`P` pauses without it). The frame rate line is off until asked for: `I`, or `--stats` on the desktop.

## Layout

| Path | Contents |
|---|---|
| `engine/sim/` | Deterministic gameplay simulation: fixed-point math, RNG, region generation, pathfinding, ballistics, melee, flight, collisions, remains. No engine, platform or floating-point dependencies. |
| `game/` | Client logic shared by all platforms: camera, touch/mouse gestures, battle flow, remains. |
| `game/render/` | OpenGL ES 3 / WebGL 2 renderer. |
| `game/web/` | Browser entry point: a page of one canvas, and the scripts for sound and pictures. |
| `game/native/` | The menus, HUD and input (desktop and browser alike), and the desktop's window and sound. |
| `tests/` | Unit tests, including a pinned "golden" checksum every platform must reproduce. |
| `tools/simcheck` | Headless runner that prints a simulation checksum trace; CI diffs it across platforms. |
| `tools/models` | Turns a set piece's 3D model into what the game loads (`game/web/models/`) and derives its battle stones from the same mesh (`engine/sim/src/site_ruin.inc`): `<bpy-python> -I tools/models/ruin.py -- <ruin.fbx>`. |

## Building

Requires CMake 3.20+ and a C++20 compiler (GCC 11+, Clang 14+, Apple Clang 14+).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/tools/illyria_simcheck
```

WebAssembly (requires the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html)):

```sh
emcmake cmake -S . -B build-wasm -DCMAKE_BUILD_TYPE=Release
cmake --build build-wasm
node build-wasm/tools/illyria_simcheck.js
# The playable site is assembled in build-wasm/site:
python3 -m http.server -d build-wasm/site 8000
```

Desktop (SDL 3, OpenGL 4.1 core; macOS first, built to compile on Linux and Windows). SDL 3.4.20 and libwebp 1.6.0 are fetched at configure time (pinned tags) unless installed:

```sh
cmake -S . -B build-app -DCMAKE_BUILD_TYPE=Release -DILLYRIA_BUILD_APP=ON
cmake --build build-app --target illyria_app
open build-app/game/native/Illyria.app            # macOS bundle, files in Contents/Resources
build-app/game/native/Illyria.app/Contents/MacOS/Illyria --conquest   # or from a shell, with options
```

With no option the program opens its main menu (the first time, the intro film before it; `--film` shows it again). `--conquest [--lord N --foes MASK --easy]`, `--continue`, `--skirmish`, `--siege`, `--stats`, `--size WxH`, `--no-sound`, `--shot FILE.tga:N`, `--help`. On Linux and Windows the build puts an `assets/` folder beside the program. The game loop, renderer and asset files are the web build's; `game/app/platform.h` is the one seam (`game/web/platform_web.cpp`, `game/native/`). In play, `/` lists the keys and `I` shows the frame rate line.

Deploys: every push to `master` runs `.github/workflows/deploy.yml`, which builds the site and publishes it to GitHub Pages as version `VERSION.<run number>`.

## Determinism rules for `engine/sim`

Lockstep multiplayer requires every machine to compute identical results, so code in `engine/sim` must:

- use `Fixed` / `Vec3`, never `float` or `double` (except `toDouble()` for display);
- draw randomness only from the world's `Rng`, **at most one draw per expression** (C++ leaves the order of `a() + b()` unspecified, and GCC and Clang really do differ);
- iterate containers in a defined order (no `unordered_map` iteration, no pointer-keyed ordering);
- include any new state in `World::checksum()`.
