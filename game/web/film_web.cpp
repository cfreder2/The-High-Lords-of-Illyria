// The intro film in the browser (native/film.h): a <video> that is never put on the page plays film/intro.mp4, and its pictures
// are copied into a texture of the game's. A browser lets no page make a sound before it is pressed or typed at: play() is then
// refused, and the film is Held until a press calls resume().

#include <emscripten/emscripten.h>

#include "../native/film.h"
#include "../render/gl.h"

// clang-format off
EM_JS(void, js_film_open, (double volume), {
    const v = document.createElement("video");
    const f = { v: v, state: 0, shown: -1, begun: performance.now(), away: false };
    v.playsInline = true;
    v.preload = "auto";
    v.volume = Math.max(0, Math.min(1, volume));
    v.src = Module.locateFile ? Module.locateFile("film/intro.mp4") : "film/intro.mp4";
    v.onended = v.onerror = () => { f.state = 3; };
    f.play = () => {
        const p = v.play();
        if (p) p.then(() => { if (f.state < 3) f.state = 2; }, (e) => {
            if (f.state === 3 || f.away) return;
            if (e.name === "NotAllowedError") f.state = 1;
            else if (e.name !== "AbortError") f.state = 3;
        });
    };
    // In another tab it waits, as the game's own sound does (audio.js).
    f.hidden = () => {
        if (f.state !== 2) return;
        f.away = document.hidden;
        if (f.away) v.pause(); else f.play();
    };
    document.addEventListener("visibilitychange", f.hidden);
    window.illyriaFilm = f;
    f.play();
});
EM_JS(void, js_film_resume, (), { const f = window.illyriaFilm; if (f && f.state === 1) { f.begun = performance.now(); f.state = 0; f.play(); } });
EM_JS(void, js_film_close, (), {
    const f = window.illyriaFilm;
    if (!f) return;
    f.state = 3;
    document.removeEventListener("visibilitychange", f.hidden);
    f.v.onended = f.v.onerror = null;
    f.v.pause();
    f.v.removeAttribute("src");
    f.v.load();
    window.illyriaFilm = null;
});
EM_JS(int, js_film_state, (), {
    const f = window.illyriaFilm;
    if (!f) return 3;
    if (f.state === 0 && performance.now() - f.begun > 20000) f.state = 3;  // (it will not come: the menu, rather than the dark)
    return f.state;
});
// The picture, if it is another than the texture has: its width and height as w * 65536 + h, else 0.
EM_JS(int, js_film_picture, (unsigned texture), {
    const f = window.illyriaFilm;
    if (!f || f.v.readyState < 2) return 0;
    const at = Math.floor(f.v.currentTime * 24);  // (the film's pictures a second: its clock runs finer than that)
    if (at === f.shown) return 0;
    f.shown = at;
    const gl = GL.currentContext.GLctx;
    gl.bindTexture(gl.TEXTURE_2D, GL.textures[texture]);
    try { gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, f.v); }
    catch (e) { f.state = 3; }
    gl.bindTexture(gl.TEXTURE_2D, null);
    return f.v.videoWidth * 65536 + f.v.videoHeight;
});
// clang-format on

namespace illyria::native::film {

namespace {
GLuint texture = 0;
int texW = 0, texH = 0;
}  // namespace

bool available() { return true; }
void setMuted(bool) {}
void open(float volume) {
    close();
    js_film_open(volume);
}
void resume() { js_film_resume(); }
void close() {
    js_film_close();
    if (texture) glDeleteTextures(1, &texture);
    texture = 0, texW = texH = 0;
}
State state() { return static_cast<State>(js_film_state()); }

unsigned picture(int& w, int& h) {
    if (!texture) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    if (const int size = js_film_picture(texture)) texW = size >> 16, texH = size & 0xFFFF;
    w = texW, h = texH;
    return texW ? texture : 0;
}

}  // namespace illyria::native::film
