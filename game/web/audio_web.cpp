// The HUD's sounds and the four volumes (native/audio.h) in the browser: audio.js, sfx.js and voice.js play, and keep the volumes.
// The battle's own cues go to them from platform_web.cpp.

#include <emscripten/emscripten.h>

#include "../native/audio.h"

// clang-format off
EM_JS(void, js_ui_cue, (const char* id), { if (window.IllyriaSfx) window.IllyriaSfx.ui(UTF8ToString(id)); });
EM_JS(double, js_volume, (int bus), {
    const m = window.IllyriaAudio, s = window.IllyriaSfx, v = window.IllyriaVoice;
    if (!m || !s || !v) return 1;
    return bus === 0 ? m.settings.master : bus === 1 ? (s.settings.on ? s.settings.volume : 0) : bus === 2 ? (v.settings.on ? v.settings.volume : 0)
                     : s.settings.ambience ? s.settings.ambienceVolume : 0;
});
EM_JS(void, js_set_volume, (int bus, double to), {
    const m = window.IllyriaAudio, s = window.IllyriaSfx, v = window.IllyriaVoice;
    if (!m || !s || !v) return;
    if (bus === 0) m.setMaster(to);
    else if (bus === 1) s.set({ on: true, volume: to });
    else if (bus === 2) v.set({ on: to > 0, volume: to });
    else s.set({ ambience: to > 0, ambienceVolume: to });
});
EM_JS(void, js_speak, (const char* name), {
    const v = window.IllyriaVoice, m = window.IllyriaAudio;
    if (window.illyriaSpoken) window.illyriaSpoken.pause();
    window.illyriaSpoken = null;
    const file = UTF8ToString(name);
    if (!file || (v && !v.settings.on)) return;
    const a = new Audio("voice/spoken/" + file + ".mp3");
    a.volume = Math.min(1, (v ? v.settings.volume : 1) * (m ? m.settings.master : 1));
    a.play().catch(() => {});
    window.illyriaSpoken = a;
});
// clang-format on

namespace illyria::native::audio {

void uiCue(const char* id) { js_ui_cue(id); }
void speak(const std::string& name) { js_speak(name.c_str()); }
void speakStop() { js_speak(""); }
void setVolume(Bus bus, float v) { js_set_volume(static_cast<int>(bus), v); }
float volume(Bus bus) { return static_cast<float>(js_volume(static_cast<int>(bus))); }

}  // namespace illyria::native::audio
