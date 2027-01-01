// The intro film over everything (film.h): shown by itself the first time the game is opened on a device, and again from the
// menu's row. Any key or button ends it, and it gives way to the menu under it.

#include <SDL3/SDL.h>

#include <algorithm>

#include "api.h"
#include "audio.h"
#include "film.h"
#include "hud.h"
#include "hud_parts.h"

namespace illyria::native {

namespace {
constexpr Uint64 kHintMs = 6000, kMenuInMs = 900;  // how long the word about skipping stands; how long the menu takes to come up after
}

void Hud::filmFirst() {
    if (filmSeen_ < kFilmCut && film::available()) filmBegin();
}

void Hud::filmBegin() {
    if (!film::available()) return;
    film::open(audio::volume(audio::Bus::Master));
    film_ = true;
    filmAt_ = 0;
}

void Hud::filmEnd() {
    film::close();
    film_ = false;
    filmDoneMs_ = SDL_GetTicks();
    if (filmSeen_ < kFilmCut) filmSeen_ = kFilmCut, saveSettings();
}

void Hud::filmPress(bool leave) {
    if (film::state() == film::State::Held && !leave) film::resume();  // (the browser's: this press is what lets it be heard)
    else filmEnd();
}

void Hud::drawFilm(Overlay& o, float w, float h) {
    const film::State now = film::state();
    if (now == film::State::Over) return filmEnd();
    o.rect(0, 0, w, h, rgba(0x000000));
    if (now == film::State::Held) {
        const std::string name = "The High Lords of Illyria", ask = "Press any key to begin";
        const float size = std::min(40.0f, w / 18);
        o.title((w - o.titleWidth(name, size)) / 2, h * 0.42f, name, rgba(0xDCD1BA), size);
        o.text((w - o.width(ask, 16)) / 2, h * 0.42f + size + 26, ask, kDim, 16);
        return;
    }
    int pw = 0, ph = 0;
    if (const unsigned picture = film::picture(pw, ph); picture && pw > 0 && ph > 0) {
        const float k = std::min(w / static_cast<float>(pw), h / static_cast<float>(ph)), fw = static_cast<float>(pw) * k, fh = static_cast<float>(ph) * k;
        o.image(picture, (w - fw) / 2, (h - fh) / 2, fw, fh);
    }
    if (!filmAt_) filmAt_ = SDL_GetTicks();
    const Uint64 t = SDL_GetTicks() - filmAt_;
    if (t < kHintMs) {
        const float a = std::min({1.0f, static_cast<float>(t) / 800, static_cast<float>(kHintMs - t) / 800});
        const std::string hint = "Any key to skip";
        o.text(w - 22 - o.width(hint, 13), h - 34, hint, faded(rgba(0xDCD1BA, 200), a), 13);
    }
}

// What is spoken to the player just now: the lord's line at the landing, or Maren telling of the twins as the Long Walk is first
// opened (once a visit: not again on coming back from choosing the army).
void Hud::narrate() {
    std::string now;
    if (film_ || !notice_.empty()) now.clear();
    else if (menu_) {
        if (!roadPage_ && !skirmishPage_) walkTold_ = false;
        const bool telling = roadPage_ && !skirmishPage_ && !marchPage_ && !read(illyria_march_state()).find("stage");
        if (telling && (!walkTold_ || speaking_ == "long_walk")) now = "long_walk", walkTold_ = true;
    } else if (landingUp()) {
        now = read(illyria_landing()).str("voice");
    }
    if (now == speaking_) return;
    speaking_ = now;
    now.empty() ? audio::speakStop() : audio::speak(now);
}

bool Hud::landingUp() const { return !menu_ && notice_.empty() && illyria_landing()[1] != '}'; }

// The landing at the start of a Conquest: the picture between two bars, who speaks and what they say on the lower one.
void Hud::drawLanding(Overlay& o, const Json& landing, float w, float h) {
    const float t = static_cast<float>(landing.num("t")), bar = std::max(h * 0.11f, 74.0f);
    o.rect(0, 0, w, bar * 0.6f, rgba(0x000000));
    o.rect(0, h - bar, w, bar, rgba(0x000000));
    if (t < 1.2f) o.rect(0, 0, w, h, rgba(0x000000, static_cast<uint8_t>(255 * (1 - t / 1.2f))));
    if (const std::string line = landing.str("line"); !line.empty()) {
        const float a = static_cast<float>(landing.num("shown")), size = std::clamp(w / 64, 15.0f, 22.0f);
        const std::string who = landing.str("who") + ", " + landing.str("of");
        const std::vector<std::string> rows = wrap(o, line, size, std::min(w - 60, 1150.0f));
        float y = h - bar + 9;
        o.text((w - o.width(who, 13)) / 2, y, who, faded(kGold, a), 13);
        y += 19;
        for (const std::string& r : rows) o.text((w - o.width(r, size)) / 2, y, r, faded(rgba(0xE8DFCB), a), size), y += size + 4;
    }
    const std::string hint = "Any key to go on";
    if (t < 7) o.text(w - 22 - o.width(hint, 13), bar * 0.3f - 8, hint, faded(rgba(0xDCD1BA, 200), std::min({1.0f, t / 1.2f, 7 - t})), 13);
}

// Over the menu just after: the dark the film ended in, lifting.
void Hud::drawAfterFilm(Overlay& o, float w, float h) {
    if (!filmDoneMs_) return;
    const Uint64 t = SDL_GetTicks() - filmDoneMs_;
    if (t >= kMenuInMs) filmDoneMs_ = 0;
    else o.rect(0, 0, w, h, rgba(0x000000, static_cast<uint8_t>(255 * (1 - static_cast<float>(t) / kMenuInMs))));
}

}  // namespace illyria::native
