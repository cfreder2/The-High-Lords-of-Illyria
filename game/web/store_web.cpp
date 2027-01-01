// What the game keeps on this device (native/store.h), in the browser: local storage, under the names it has always had there,
// so that a war, a march and the settings kept by an older build, whose menus were a page's, are found again.
//   campaign.save, campaign2.save, campaign3.save   illyria.save.1 .. 3 (an older build's: JSON with the war under "game")
//   <the same>.about                                illyria.save.N.about: the slot's line on the Conquest's page
//   march.save                                      illyria.march
//   settings.ini                                    illyria.settings.ini; the first time, made of the older build's settings

#include <emscripten/emscripten.h>

#include <cstdlib>

#include "../native/store.h"

// clang-format off
#pragma clang diagnostic ignored "-Wdollar-in-identifier-extension"
EM_JS(char*, js_store_read, (const char* pathPtr), {
    const path = UTF8ToString(pathPtr);
    const get = (k) => { try { return localStorage.getItem(k); } catch (e) { return null; } };
    const json = (t) => { try { return JSON.parse(t); } catch (e) { return null; } };
    let text = null;
    const war = /^campaign([0-9]*)[.]save([.]about)?$/.exec(path);
    if (war) {
        const key = "illyria.save." + (war[1] || "1"), kept = get(key), old = kept && kept[0] === "{" ? json(kept) : null;
        if (!war[2]) text = old ? old.game || null : kept;
        else if (old) text = "Day " + (old.day || 1) + ", " + (old.gold || 0) + " gold, " + (old.cities || 0) + (old.cities === 1 ? " town, " : " towns, ") + (old.hard ? "Hard" : "Easy");
        else text = get(key + ".about");
    } else if (path === "march.save") {
        text = get("illyria.march");
    } else if (path === "settings.ini") {
        text = get("illyria.settings.ini");
        if (text === null) {
            const gl = window.illyriaGL || { set: 0, software: false };
            const gfx = json(get("illyria.graphics.v1")) || { preset: gl.software ? 0 : gl.set > 0 ? 1 : 2, fullRes: false };
            const lines = [];
            lines.push("graphics=" + (gfx.preset >= 0 ? _illyria_graphics_preset(gfx.preset) : gfx.features | 0));
            // (not full: a retina screen at full resolution is four times the pixels, and in a browser on a Mac the land's shaders
            // cost several times what they do on the desktop)
            lines.push("full_resolution=" + (gfx.fullRes ? 1 : 0), "follow_speed=" + (gfx.dynamicRes === false ? 0 : 1), "stats=" + (gfx.perfAsked && gfx.showPerf ? 1 : 0));
            lines.push("minimap=" + (get("illyria.minimap.hidden") === "1" ? 0 : 1));
            const colour = get("illyria.colour.v1");
            if (colour) lines.push("colour=" + colour);
            text = lines.join("\n") + "\n";
        }
    } else {
        text = get("illyria." + path);
    }
    return text === null ? 0 : stringToNewUTF8(text);
});
EM_JS(int, js_store_write, (const char* pathPtr, const char* textPtr), {
    const path = UTF8ToString(pathPtr), war = /^campaign([0-9]*)[.]save([.]about)?$/.exec(path);
    const key = war ? "illyria.save." + (war[1] || "1") + (war[2] ? ".about" : "") : path === "march.save" ? "illyria.march" : "illyria." + path;
    try {
        if (textPtr) localStorage.setItem(key, UTF8ToString(textPtr));
        else { localStorage.removeItem(key); if (war) localStorage.removeItem(key + ".about"); }
        return 1;
    } catch (e) { return 0; }
});
// clang-format on

namespace illyria::native {

bool storeRead(const std::string& path, std::string& out) {
    char* text = js_store_read(path.c_str());
    if (!text) return false;
    out = text;
    std::free(text);
    return true;
}
bool storeWrite(const std::string& path, const std::string& text) { return js_store_write(path.c_str(), text.c_str()) != 0; }
void storeRemove(const std::string& path) { js_store_write(path.c_str(), nullptr); }
long long storeTime(const std::string&) { return 0; }  // (local storage does not say)

}  // namespace illyria::native
