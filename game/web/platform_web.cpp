// The browser's side of platform.h: the canvas, the scripts that play the sound (voice.js, sfx.js), and fetch for the sprite
// sheets and models. Also the entry point, and the browser's mouse and keyboard made into the events the desktop's window
// gives (native/input.cpp): the HUD and the menus are the engine's own, the same code as the desktop's (native/hud.h), drawn
// into the canvas over the frame. The page (index.html) is the canvas and nothing else.

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "../app/platform.h"
#include "../native/api.h"
#include "../native/hud.h"
#include "../native/input.h"
#include "../native/overlay.h"
#include "../render/gl.h"
#include "illyria/game/underwater_audio.h"
#include "sdl_web.h"

namespace {

illyria::native::Hud* gHud = nullptr;  // where the minimap's picture goes (platform::minimapLand)

// Hands a voice cue to the page (game/web/voice.js), which plays it.
EM_JS(void, js_voice_cue, (const char* set, const char* situation, int enemy, float pan, float gain, int priority, int speaker, int tick), {
    if (window.IllyriaVoice) window.IllyriaVoice.cue(UTF8ToString(set), UTF8ToString(situation), !!enemy, pan, gain, priority, speaker, tick);
});

// Hands a sound effect cue, and the ambience, to the page (game/web/sfx.js).
EM_JS(void, js_sfx_cue, (const char* id, float gain, float pan, float dist, float delay, float doppler, int priority, int count, int tick), {
    if (window.IllyriaSfx) window.IllyriaSfx.cue(UTF8ToString(id), gain, pan, dist, delay, doppler, priority, count, tick);
});
EM_JS(void, js_sfx_ambience, (float wm, float wv, float sw, float swp, float fl, float flp, float dr, float drp, float rain), {
    if (window.IllyriaSfx) window.IllyriaSfx.ambience(wm, wv, sw, swp, fl, flp, dr, drp, rain);
});

// The world heard from under water, and its two cues (game/web/sfx.js, audio.js). The sounds themselves are synthesised here
// (game/underwater_audio.h, the one recipe the desktop plays too) and handed over as stereo float buffers.
EM_JS(void, js_sfx_layer, (const char* id, float level, float pan), {
    if (window.IllyriaSfx && window.IllyriaSfx.gameLayer) window.IllyriaSfx.gameLayer(UTF8ToString(id), level, pan);
});
EM_JS(void, js_sfx_paused, (int paused), {
    if (window.IllyriaSfx && window.IllyriaSfx.paused) window.IllyriaSfx.paused(!!paused);
    if (window.IllyriaVoice && window.IllyriaVoice.paused) window.IllyriaVoice.paused(!!paused);
});
EM_JS(void, js_sfx_underwater, (float cutoff, float gain, float wobble, float ambience), {
    if (window.IllyriaSfx && window.IllyriaSfx.underwater) window.IllyriaSfx.underwater(cutoff, gain, wobble, ambience);
});
EM_JS(void, js_sfx_synth, (const char* id, const float* stereo, int frames, int rate, int loop), {
    if (window.IllyriaSfx && window.IllyriaSfx.synth)
        window.IllyriaSfx.synth(UTF8ToString(id), HEAPF32.slice(stereo >> 2, (stereo >> 2) + frames * 2), rate, !!loop);
});
EM_JS(void, js_sfx_underwater_cue, (int entering), {
    if (window.IllyriaSfx && window.IllyriaSfx.underwaterCue) window.IllyriaSfx.underwaterCue(!!entering);
});

// The site's sprites/index.json maps unit type numbers to sheet names; for each type a battle needs, the page
// fetches <name>.json (the cell table) and <name>.webp (the atlas), decodes the picture and hands both to the
// renderer, which swaps them in for the sheet it baked meanwhile. Types without a sheet, or whose fetch fails,
// keep the baked one. sprites/index_hd.json lists the close-up sheets with their sizes.
// clang-format off
EM_JS(void, js_request_sheet, (int type, int closeup, int standIn), {
    const at = (path) => (Module.locateFile ? Module.locateFile(path) : path);
    if (!Module.illyriaSheetIndex)
        Module.illyriaSheetIndex = fetch(at('sprites/index.json')).then(r => (r.ok ? r.json() : {})).catch(() => ({}));
    if (!Module.illyriaCloseupIndex) {
        // Tell the renderer which close-up sheets exist, and how big they are.
        Module.illyriaCloseupIndex = fetch(at('sprites/index_hd.json')).then(r => (r.ok ? r.json() : {})).catch(() => ({}));
        Module.illyriaCloseupIndex.then(index => {
            for (const k in index) _illyria_sheet_closeup_listed(+k, index[k].size[0], index[k].size[1], index[k].ppm);
        });
    }
    (closeup ? Module.illyriaCloseupIndex : Module.illyriaSheetIndex).then(index => {
        // Its own sheet once the index lists it, else its stand-in's (sprite_layout.h sheetStandIn).
        const entry = index[type] !== undefined ? index[type] : index[standIn];
        const name = closeup ? (entry && entry.name) : entry;
        if (!name) return;
        return Promise.all([
            fetch(at('sprites/' + name + '.json')).then(r => r.json()),
            fetch(at('sprites/' + name + '.webp')).then(r => r.blob()).then(b => createImageBitmap(b, {premultiplyAlpha: 'none', colorSpaceConversion: 'none'})),
        ]).then(([meta, bmp]) => {
            const canvas = document.createElement('canvas');
            canvas.width = bmp.width;
            canvas.height = bmp.height;
            const g = canvas.getContext('2d', {willReadFrequently: true});
            g.drawImage(bmp, 0, 0);
            const px = g.getImageData(0, 0, bmp.width, bmp.height).data;
            const cells = new Float32Array(meta.cells.flat());
            // A sheet of its own clips lists them (tools/sprites/import.py): a clip a line,
            // "name first frames seconds loop stride release [times...]" (sprite_clips.h parseClips).
            const num = (v, none) => (typeof v === 'number' && isFinite(v) ? v : none);
            const clips = (meta.clips || []).map(k => [k.name, k.first, k.frames, num(k.seconds, 0), k.loop ? 1 : 0, num(k.stride, 0),
                                                      num(k.release, -1)].concat(k.times || []).join(' ')).join('\n');
            const text = new TextEncoder().encode(clips + '\0');
            const p = _malloc(px.length), c = _malloc(cells.length * 4), t = _malloc(text.length);
            HEAPU8.set(px, p);
            HEAPF32.set(cells, c >> 2);
            HEAPU8.set(text, t);
            // Old sheets have 26 frames a view and say nothing; new ones say 44 (sprite_layout.h), or as their clips list.
            if (!_illyria_sheet_loaded3(type, p, bmp.width, bmp.height, c, meta.cells.length, meta.framesPerView || 26, closeup, t))
                console.warn('sprite sheet ' + name + ' rejected');
            _free(p);
            _free(c);
            _free(t);
        });
    }).catch(e => console.warn('sprite sheet ' + type + ': ' + e));
});
// clang-format on

// The 3D models made by tools/models: the site's models/<name>.bin (the mesh) and models/<name>.webp (its
// texture), decoded and handed to the renderer (renderer_models.cpp). Until a model arrives, or if its fetch
// fails, the renderer draws its stand-in built in code.
// clang-format off
EM_JS(void, js_request_model, (int kind), {
    const name = ['ruin', 'light_infantry', 'archers', 'light_cavalry', 'heavy_cavalry', 'giants', 'minotaurs', 'hero', 'dwarf_grenadier', 'journeyman', 'berserker', 'heavy_infantry', 'pikemen', 'wolf_riders', 'spiders', 'elephants', 'unicorns', 'wizards', 'devils', 'demons', 'undead', 'warrior', 'catapult', 'hyena', 'dwarves', 'griffins', 'pegasi', 'dragons', 'archons'][kind];  // (Renderer::ModelKind)
    if (!name) return;
    const at = (path) => (Module.locateFile ? Module.locateFile(path) : path);
    const ok = (r) => { if (!r.ok) throw new Error(r.status + ' ' + r.url); return r; };
    Promise.all([
        fetch(at('models/' + name + '.bin')).then(ok).then(r => r.arrayBuffer()),
        fetch(at('models/' + name + '.webp')).then(ok).then(r => r.blob())
            .then(b => createImageBitmap(b, {premultiplyAlpha: 'none', colorSpaceConversion: 'none'})),
    ]).then(([bin, bmp]) => {
        const canvas = document.createElement('canvas');
        canvas.width = bmp.width;
        canvas.height = bmp.height;
        const g = canvas.getContext('2d', {willReadFrequently: true});
        g.drawImage(bmp, 0, 0);
        const px = g.getImageData(0, 0, bmp.width, bmp.height).data;
        const mesh = new Uint8Array(bin);
        const m = _malloc(mesh.length), p = _malloc(px.length);
        HEAPU8.set(mesh, m);
        HEAPU8.set(px, p);
        if (!_illyria_model_loaded(kind, m, mesh.length, p, bmp.width, bmp.height)) console.warn('model ' + name + ' rejected');
        _free(m);
        _free(p);
    }).catch(e => console.warn('model ' + name + ': ' + e));
});
// clang-format on

}  // namespace

namespace illyria::platform {

double nowMs() { return emscripten_get_now(); }

Canvas canvas() {
    Canvas c{0, 0, emscripten_get_device_pixel_ratio()};
    emscripten_get_element_css_size("#canvas", &c.cssW, &c.cssH);
    return c;
}

// The canvas has the display's own pixels, so that the HUD is sharp. The frame is drawn straight into it when it is as fine,
// else into a framebuffer of its own that present() scales up (dynamic resolution), as on the desktop (platform_sdl.cpp).
namespace {
struct Offscreen {
    GLuint fbo = 0, color = 0, depth = 0;
    int w = 0, h = 0;
} off;
bool useOffscreen = false;
int canvasW = 0, canvasH = 0;
}  // namespace

bool resizeCanvas(int w, int h) {
    const Canvas c = canvas();
    const int cw = std::max(1, static_cast<int>(c.cssW * c.pixelRatio)), ch = std::max(1, static_cast<int>(c.cssH * c.pixelRatio));
    if (cw != canvasW || ch != canvasH) emscripten_set_canvas_element_size("#canvas", canvasW = cw, canvasH = ch);
    useOffscreen = w < cw || h < ch;
    if (!useOffscreen) return true;
    if (!off.fbo) {
        glGenFramebuffers(1, &off.fbo);
        glGenTextures(1, &off.color);
        glGenRenderbuffers(1, &off.depth);
    }
    if (off.w != w || off.h != h) {
        off.w = w;
        off.h = h;
        glBindTexture(GL_TEXTURE_2D, off.color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindRenderbuffer(GL_RENDERBUFFER, off.depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, off.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, off.color, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, off.depth);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    return true;
}

unsigned screenFramebuffer() { return useOffscreen ? off.fbo : 0; }

void present() {
    if (!useOffscreen) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, off.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, off.w, off.h, 0, 0, canvasW, canvasH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void voiceCue(const char* set, const char* situation, bool enemy, float pan, float gain, int priority, int speaker, int tick) {
    js_voice_cue(set, situation, enemy, pan, gain, priority, speaker, tick);
}
void sfxCue(const char* id, float gain, float pan, float dist, float delay, float doppler, int priority, int count, int tick) {
    js_sfx_cue(id, gain, pan, dist, delay, doppler, priority, count, tick);
}
void sfxAmbience(float wm, float wv, float sw, float swp, float fl, float flp, float dr, float drp, float rain) {
    js_sfx_ambience(wm, wv, sw, swp, fl, flp, dr, drp, rain);
}
void sfxLayer(const char* id, float level, float pan) { js_sfx_layer(id, level, pan); }
void sfxPaused(bool paused) { js_sfx_paused(paused ? 1 : 0); }
void sfxUnderwater(float cutoffHz, float gain, float wobble, float ambience) {
    // The page makes its sounds from the one recipe, the first time the water is entered.
    static bool sent = false;
    if (!sent && ambience > 0.01f) {
        sent = true;
        const std::vector<float> loop = illyria::game::synthUnderwaterAmbience(44100), plunge = illyria::game::synthPlunge(44100), surfacing = illyria::game::synthSurfacing(44100);
        js_sfx_synth("underwater_loop", loop.data(), static_cast<int>(loop.size() / 2), 44100, 1);
        js_sfx_synth("underwater_in", plunge.data(), static_cast<int>(plunge.size() / 2), 44100, 0);
        js_sfx_synth("underwater_out", surfacing.data(), static_cast<int>(surfacing.size() / 2), 44100, 0);
    }
    js_sfx_underwater(cutoffHz, gain, wobble, ambience);
}
void sfxUnderwaterCue(bool entering) { js_sfx_underwater_cue(entering ? 1 : 0); }
void minimapLand(const uint8_t* rgba, int w, int h) {
    if (gHud != nullptr && rgba != nullptr && w > 0 && h > 0) gHud->setMinimapLand(rgba, w, h);
}
void modeStarted(const char*) {}
void requestSheet(int type, bool closeup, int standIn) { js_request_sheet(type, closeup ? 1 : 0, standIn); }
void requestModel(int kind) { js_request_model(kind); }

}  // namespace illyria::platform

// Which set of context attributes was taken, and what draws: a first visit starts a software or fallback context on a lighter
// preset (store_web.cpp).
EM_JS(void, js_gl_taken, (int ctx, int set, const char* name), {
    let renderer = "";
    try {
        const gl = GL.getContext(ctx).GLctx;
        const info = gl.getExtension("WEBGL_debug_renderer_info");
        renderer = String(info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER));
    } catch (e) {}
    const software = /swiftshader|llvmpipe|softpipe|software|basic render/i.test(renderer);
    window.illyriaGL = { set: set, name: UTF8ToString(name), renderer: renderer, software: software };
    console.log("WebGL 2 context: set " + set + " (" + UTF8ToString(name) + ")" + (renderer ? ", " + renderer : ""));
});
EM_JS(void, js_gl_refused, (int set, const char* name), {
    console.warn("WebGL 2 context refused: set " + set + " (" + UTF8ToString(name) + ")");
});
// No set was taken: why, as plainly as the browser lets us tell.
EM_JS(void, js_gl_fatal, (), {
    let why = "The browser refused every WebGL 2 setting the game tried.";
    try {
        if (!window.WebGL2RenderingContext) why = "This browser does not support WebGL 2.";
        else if (!document.createElement("canvas").getContext("webgl2")) {
            why = document.createElement("canvas").getContext("webgl")
                      ? "This device's graphics driver offers WebGL 1 but not WebGL 2."
                      : "WebGL is turned off or blocked here (check that hardware acceleration is on in the browser's settings).";
        }
    } catch (e) {}
    console.error("Cannot start: " + why);
    if (window.illyriaFatal) window.illyriaFatal(why);
});

namespace {

// The WebGL 2 context, asked for as the game would like it and then more plainly, one wish given up at a time: some
// browsers and drivers (a blocklisted GPU, a software renderer, Chrome's new headless mode) refuse the first sets. The
// renderer needs no extension (anisotropic filtering is used when there; float textures are sampled unfiltered), so any
// WebGL 2 context will do.
struct ContextWish {
    const char* name;
    bool highPerformance, failIfSlow, plain;
};
constexpr ContextWish kContextWishes[] = {
    {"preferred: high-performance", true, true, false},
    {"default power, software allowed", false, false, false},
    {"browser defaults", false, false, true},
};

EMSCRIPTEN_WEBGL_CONTEXT_HANDLE createContext() {
    int set = 0;
    for (const ContextWish& w : kContextWishes) {
        EmscriptenWebGLContextAttributes attrs;
        emscripten_webgl_init_context_attributes(&attrs);  // (depth on, stencil off, no preserved buffer, default power)
        attrs.majorVersion = 2;
        attrs.minorVersion = 0;
        attrs.antialias = false;  // (the film look smooths edges in a buffer of its own, renderer_post.cpp; the scaled frame is copied, present())
        attrs.failIfMajorPerformanceCaveat = w.failIfSlow;
        if (!w.plain) {
            attrs.alpha = false;
            attrs.depth = true;
            attrs.stencil = false;
            attrs.preserveDrawingBuffer = false;
            attrs.powerPreference = w.highPerformance ? EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE : EM_WEBGL_POWER_PREFERENCE_DEFAULT;
        }
        const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
        if (ctx > 0) {
            js_gl_taken(static_cast<int>(ctx), set, w.name);
            return ctx;
        }
        js_gl_refused(set, w.name);
        ++set;
    }
    return 0;
}

}  // namespace

// --- The mouse, the wheel and the keyboard, as SDL's events ------------------------------------------------------------

namespace {

using namespace illyria;

struct Shell {
    native::Overlay overlay;
    native::Hud hud;
    native::Input input{hud};
};
Shell* shell = nullptr;

template <class E>
void setMods(const E& e) {
    web::gMods = static_cast<SDL_Keymod>((e.shiftKey ? SDL_KMOD_LSHIFT : 0) | (e.ctrlKey ? SDL_KMOD_LCTRL : 0) | (e.altKey ? SDL_KMOD_LALT : 0) | (e.metaKey ? SDL_KMOD_LGUI : 0));
}

bool onMouse(int type, const EmscriptenMouseEvent* m, void*) {
    setMods(*m);
    web::gMouseX = static_cast<float>(m->clientX), web::gMouseY = static_cast<float>(m->clientY);
    SDL_Event e{};
    if (type == EMSCRIPTEN_EVENT_MOUSEMOVE) {
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.x = web::gMouseX, e.motion.y = web::gMouseY;
        // (the browser's bits: 1 left, 2 right, 4 middle)
        e.motion.state = (m->buttons & 1 ? SDL_BUTTON_LMASK : 0) | (m->buttons & 2 ? SDL_BUTTON_RMASK : 0) | (m->buttons & 4 ? SDL_BUTTON_MMASK : 0);
    } else {
        const bool down = type == EMSCRIPTEN_EVENT_MOUSEDOWN;
        if (down) EM_ASM({ window.focus(); });  // (in a frame of another page the press, kept from the browser, would not give it the keyboard)
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = static_cast<Uint8>(m->button + 1);  // (left, middle, right, back, forward: the same order)
        e.button.down = down;
        e.button.x = web::gMouseX, e.button.y = web::gMouseY;
    }
    shell->input.handle(e);
    return type != EMSCRIPTEN_EVENT_MOUSEMOVE;
}

bool onKey(int type, const EmscriptenKeyboardEvent* k, void*) {
    setMods(*k);
    SDL_Event e{};
    e.type = type == EMSCRIPTEN_EVENT_KEYDOWN ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.scancode = web::scancodeOf(k->code);
    e.key.mod = web::gMods;
    e.key.down = type == EMSCRIPTEN_EVENT_KEYDOWN;
    e.key.repeat = k->repeat;
    if (e.key.scancode == SDL_SCANCODE_UNKNOWN) return false;
    shell->input.handle(e);
    // The browser keeps its F keys and its shortcuts, but for those the game has a use for (select all, make a group).
    if (e.key.scancode >= SDL_SCANCODE_F1 && e.key.scancode <= SDL_SCANCODE_F12) return false;
    if (k->ctrlKey || k->metaKey) return e.key.scancode == SDL_SCANCODE_A || (e.key.scancode >= SDL_SCANCODE_1 && e.key.scancode <= SDL_SCANCODE_0);
    return true;
}

bool onFocus(int type, const EmscriptenFocusEvent*, void*) {
    SDL_Event e{};
    e.type = type == EMSCRIPTEN_EVENT_BLUR ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED;
    if (type == EMSCRIPTEN_EVENT_BLUR) web::gMods = SDL_KMOD_NONE;
    shell->input.handle(e);
    return false;
}

// Ctrl is the attack and W the camera: together they close a browser's tab. It asks first while a game is being played; and
// the war is kept, whatever the answer.
const char* onLeave(int, const void*, void*) {
    shell->hud.saveConquest();
    return shell->hud.fightLive() ? "The game you are in will end." : "";
}

void frame() {
    Shell& s = *shell;
    s.input.frame(SDL_GL_GetCurrentWindow());
    s.hud.tick();
    if (!run::frame()) return;
    platform::present();
    const platform::Canvas cv = platform::canvas();
    s.hud.setPerf(illyria_perf());
    s.overlay.begin(platform::canvasW, platform::canvasH, static_cast<float>(cv.pixelRatio));
    s.hud.draw(s.overlay, static_cast<float>(cv.cssW), static_cast<float>(cv.cssH));
    s.overlay.end();
}

}  // namespace

extern "C" {
// The wheel (js_listen_wheel): `kind` 0 a mouse's, dy in the pixels the browser would scroll; 1 a trackpad's swipe; 2 its pinch.
EMSCRIPTEN_KEEPALIVE void illyria_web_wheel(int kind, float dx, float dy, float x, float y, int flipped) {
    if (!shell) return;
    if (kind == 2) {
        if (!shell->hud.menuOpen()) illyria_pinch_wheel(dy, x, y);
        return;
    }
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.mouse_x = x, e.wheel.mouse_y = y;
    e.wheel.direction = flipped ? SDL_MOUSEWHEEL_FLIPPED : SDL_MOUSEWHEEL_NORMAL;
    if (kind == 0) {  // whole notches, away from the hand positive (Input::handle tells a mouse by that)
        e.wheel.y = dy == 0 ? 0 : std::copysign(std::max(1.0f, std::round(std::abs(dy) / 100)), -dy);
    } else {
        e.wheel.x = dx == 0 ? 1e-4f : dx / 10, e.wheel.y = -dy / 10;
    }
    shell->input.handle(e);
}
EMSCRIPTEN_KEEPALIVE void illyria_web_pinch(float scale, float turn, float x, float y) {
    if (shell && !shell->hud.menuOpen()) illyria_pinch(scale, turn, x, y);
}
}

// The wheel. A mouse's zooms; a trackpad's two-finger swipe pans (in pixels), and its pinch zooms about the cursor. No browser
// says which it is, so the usual clues:
//  - Chrome, Edge and Safari give a trackpad's events a wheelDeltaY (X) of -3 times deltaY (X); a mouse's notch is 120 (or a
//    multiple) against a deltaY that is not a third of it (100, 4, 53...).
//  - Firefox scrolls a mouse wheel by lines (deltaMode 1) and a trackpad by pixels (0). It reports lines only to a page that
//    reads deltaMode before the deltas, so deltaMode is read first.
//  - Pixels with neither clue: a trackpad.
// Chrome, Edge and Firefox send a pinch as a wheel with ctrlKey (Ctrl and a mouse wheel zooms too); Safari sends gesture
// events. The verdict is kept for a burst (events under 300 ms apart), so that one gesture, momentum and all, is never split.
// clang-format off
EM_JS(void, js_listen_wheel, (), {
    const canvas = document.getElementById("canvas");
    let kind = "", last = -1e9, pinch = null;
    const trackpad = (e, mode) => {
        if (mode !== 0) return false;
        if (navigator.userAgent.includes("Firefox/")) return true;
        const wy = e.wheelDeltaY || 0, wx = e.wheelDeltaX || 0;
        if (wy || wx) return Math.abs(wy + 3 * e.deltaY) <= 3 && Math.abs(wx + 3 * e.deltaX) <= 3;
        return true;
    };
    canvas.addEventListener("wheel", (e) => {
        e.preventDefault();
        const mode = e.deltaMode;
        if (!kind || e.timeStamp - last > 300) kind = trackpad(e, mode) ? "trackpad" : "mouse";
        last = e.timeStamp;
        const scale = mode === 1 ? 16 : mode === 2 ? 400 : 1;
        if (kind === "trackpad" && e.ctrlKey) { if (!pinch) _illyria_web_wheel(2, 0, e.deltaY * scale, e.clientX, e.clientY, 0); }
        else _illyria_web_wheel(kind === "mouse" ? 0 : 1, e.deltaX * scale, e.deltaY * scale, e.clientX, e.clientY, e.webkitDirectionInvertedFromDevice ? 1 : 0);
    }, { passive: false });
    // Safari: a trackpad's pinch and twist on a Mac, as scale and rotation (in degrees, clockwise) since the gesture began.
    document.addEventListener("gesturestart", (e) => { e.preventDefault(); pinch = { scale: 1, rotation: 0 }; });
    document.addEventListener("gesturechange", (e) => {
        e.preventDefault();
        if (!pinch) return;
        const scale = e.scale > 0 ? e.scale : 1, rotation = e.rotation || 0;
        _illyria_web_pinch(scale / pinch.scale, -(rotation - pinch.rotation) * Math.PI / 180, e.clientX, e.clientY);
        pinch = { scale, rotation };
    });
    document.addEventListener("gestureend", (e) => { e.preventDefault(); pinch = null; });
});
// clang-format on

int main() {
    const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = createContext();
    if (ctx <= 0) {
        js_gl_fatal();
        return 1;
    }
    emscripten_webgl_make_context_current(ctx);
    if (!illyria::run::start()) {
        EM_ASM({ if (window.illyriaFatal) window.illyriaFatal("Graphics initialisation failed."); });
        return 1;
    }
    shell = new Shell;
    if (!shell->overlay.init()) {
        EM_ASM({ if (window.illyriaFatal) window.illyriaFatal("The menus could not be drawn."); });
        return 1;
    }
    gHud = &shell->hud;
    shell->hud.setMarchFile("march.save");  // (the names in the browser's storage: store_web.cpp)
    shell->hud.setSaveFile("campaign.save");
    shell->hud.setSettingsFile("settings.ini");
    illyria_start_mode("title", "{}");
    shell->hud.openMenu();
    emscripten_set_mousedown_callback("#canvas", nullptr, true, onMouse);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onMouse);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onMouse);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onKey);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onKey);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onFocus);
    emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onFocus);
    emscripten_set_beforeunload_callback(nullptr, onLeave);
    js_listen_wheel();
    EM_ASM({ if (window.illyriaReady) window.illyriaReady(); });
    emscripten_set_main_loop(frame, 0, false);
    return 0;
}
