// The Long Walk's map (docs/GAME_DESIGN.md §3.7): the real land from the shore they landed on to the castle, with the road over it.
// What is behind them lies in the light; what is ahead is dark, its ground to be seen and its enemy not. The land itself is drawn
// by the engine (illyria_menu_view); the road, its places and the page's strip are drawn here over it.
#include <algorithm>
#include <cmath>

#include "api.h"
#include "hud.h"
#include "hud_parts.h"

namespace illyria::native {

namespace {

enum RoadDoes { kGo, kArmy, kGiveUp, kLeave };
std::vector<int> roadButtons(const Json& st) {
    if (!st.find("stage")) return {kGo, kLeave};
    if (st.flag("over")) return st.flag("won") ? std::vector<int>{kGo, kArmy, kLeave} : std::vector<int>{kGo, kGiveUp};
    return st.flag("fighting") ? std::vector<int>{kGo, kArmy, kLeave} : std::vector<int>{kGo, kArmy, kGiveUp, kLeave};
}

struct Spot {
    float x = 0, y = 0;
    bool on = false;
};
Spot spotOf(const Json& j, float zoom) { return j.items.size() == 2 ? Spot{static_cast<float>(j.items[0].number) / zoom, static_cast<float>(j.items[1].number) / zoom, true} : Spot{}; }

void disc(Overlay& o, float x, float y, float r, Colour c) {
    for (int k = 0; k < 20; ++k) {
        const float a = static_cast<float>(k) * 0.314159f, b = a + 0.314159f;
        o.triangle(x, y, c, x + std::cos(a) * r, y + std::sin(a) * r, c, x + std::cos(b) * r, y + std::sin(b) * r, c);
    }
}

}  // namespace

bool Hud::landPage(Overlay& o, float w, float h, int kind, int n) {
    viewed_ = true;
    const bool shown = illyria_menu_view(kind, n) != 0;
    if (!shown) ui::dim(o, w, h);
    return shown;
}

void Hud::roadAct(int what) {
    const Json st = read(illyria_march_state());
    error_.clear();
    if (what == kLeave) {
        roadPage_ = false;
    } else if (!st.find("stage")) {  // nobody is on the road yet: buy the army for it
        skMarch_ = true;
        skirmishOpen();
    } else if (what == kArmy) {
        marchCamp();
    } else if (what == kGo) {
        if (!marchRetry()) marchAct(kMarchGo);
    } else if (what == kGiveUp) {
        if (sure_ != kRoadHit) {
            sure_ = kRoadHit;
            error_ = "That ends this walk for good. Press it again to be sure.";
            return;
        }
        marchAct(kMarchQuit);
        if (st.flag("over")) roadPage_ = false;
    }
    sure_ = -1;
}

void Hud::roadKey(Key k) {
    const std::vector<int> does = roadButtons(read(illyria_march_state()));
    const int n = static_cast<int>(does.size());
    roadRow_ = std::clamp(roadRow_, 0, n - 1);
    switch (k) {
        case Key::Up:
        case Key::Left: roadRow_ = (roadRow_ + n - 1) % n; break;
        case Key::Down:
        case Key::Right: roadRow_ = (roadRow_ + 1) % n; break;
        case Key::Enter: roadAct(does[static_cast<size_t>(roadRow_)]); break;
        case Key::Back: roadPage_ = false; break;
    }
}

void Hud::drawRoad(Overlay& o, float w, float h) {
    const Json st = read(illyria_march_state());
    const bool begun = st.find("stage") != nullptr, over = st.flag("over"), won = st.flag("won"), fighting = st.flag("fighting");
    const int stage = begun ? static_cast<int>(st.num("stage")) : 0;
    const bool land = landPage(o, w, h, 1, stage);
    const Json road = read(land ? illyria_road() : "{}");
    const std::vector<Json> stages = read(illyria_march_stages()).items;
    const int of = static_cast<int>(stages.size());
    o.shade(0, 0, w, 110, rgba(0x000000, 200), rgba(0x000000, 0));
    const std::string head = won ? "The Long Walk Is Won" : "The Long Walk";
    o.title((w - o.titleWidth(head, 34)) / 2, 22, head, rgba(0xDCD1BA), 34);

    // The places: on the land where they are, or (with a war's land behind) in a row.
    std::vector<Spot> at(static_cast<size_t>(of) + 1);
    std::vector<std::string> names(at.size(), "The Landing");
    for (size_t i = 0; i < at.size(); ++i) {
        at[i] = {w * (0.08f + 0.84f * static_cast<float>(i) / static_cast<float>(of)), h * 0.45f, true};
        if (i) names[i] = stages[i - 1].string;
        if (const std::vector<Json>& s = road.list("stops"); i < s.size()) at[i] = s[i].find("at") ? spotOf(*s[i].find("at"), menuZoom_) : Spot{};
    }
    const Colour lit = rgba(0xFFE2A0), dark = rgba(0x8F93A3), shade = rgba(0x000000, 190);
    for (int pass = 0; pass < 2; ++pass)
        for (size_t k = 0; k + 1 < at.size(); ++k) {
            std::vector<Spot> line;
            if (const std::vector<Json>& legs = road.list("legs"); k < legs.size())
                for (const Json& p : legs[k].items) line.push_back(spotOf(p, menuZoom_));
            else line = {at[k], at[k + 1]};
            const bool walked = static_cast<int>(k) < stage, next = static_cast<int>(k) == stage && !over;
            // Walked: an unbroken line of light. Ahead: dashes, the next march's brighter.
            float run = 0;
            for (size_t i = 1; i < line.size(); ++i) {
                const Spot a = line[i - 1], b = line[i];
                if (!a.on || !b.on) continue;
                const float len = std::hypot(b.x - a.x, b.y - a.y);
                const int parts = walked ? 1 : std::max(1, static_cast<int>(len / 3));
                for (int q = 0; q < parts; ++q) {
                    const float f = static_cast<float>(q) / static_cast<float>(parts), g = static_cast<float>(q + 1) / static_cast<float>(parts);
                    if (walked || std::fmod(run + len * f, 14.0f) < 8.0f) {
                        const float x0 = a.x + (b.x - a.x) * f, y0 = a.y + (b.y - a.y) * f, x1 = a.x + (b.x - a.x) * g, y1 = a.y + (b.y - a.y) * g;
                        if (pass == 0) o.line(x0, y0, x1, y1, walked ? 7.0f : 5.0f, faded(shade, 0.7f));
                        else o.line(x0, y0, x1, y1, walked ? 3.5f : 2.5f, walked ? lit : next ? rgba(0xE9E4D4) : dark);
                    }
                }
                run += len;
            }
        }
    std::vector<Rect> said;  // the names so far: none is laid over another
    if (begun && stage < static_cast<int>(at.size()) && at[static_cast<size_t>(stage)].on) said.push_back({at[static_cast<size_t>(stage)].x - 4, at[static_cast<size_t>(stage)].y - 46, 30, 36, 0});  // (nor over the banner)
    for (size_t i = 0; i < at.size(); ++i) {
        if (!at[i].on) continue;
        const int battle = static_cast<int>(i) - 1;  // (the landing is none)
        const bool past = battle < stage, here = static_cast<int>(i) == stage, next = battle == stage && !over, castle = static_cast<int>(i) == of;
        const float x = at[i].x, y = at[i].y, r = castle ? 11.0f : next ? 10.0f : 7.0f;
        disc(o, x, y, r + 3, shade);
        disc(o, x, y, r, past ? lit : next ? kOrange : rgba(0x2A2B33));
        if (!past) {
            if (!next) disc(o, x, y, r - 2, rgba(0x14141A));
            o.text(x - o.width("?", 13) / 2, y - 6, "?", next ? ui::kDark : rgba(0xB9BCCB), 13);
        }
        if (here && begun) {  // their banner, where the army stands
            const Colour cloth = swatchColour(colour_ >= 0 ? colour_ : lord_);
            o.line(x, y - r, x, y - r - 30, 4, shade), o.line(x, y - r, x, y - r - 30, 2, rgba(0xD8CDB4));
            o.triangle(x + 1, y - r - 30, cloth, x + 1, y - r - 14, cloth, x + 20, y - r - 22, cloth);
        }
        const float size = next || castle ? 16.0f : 14.0f, tw = o.titleWidth(names[i], size);
        // Above it or below, or further off, wherever it is clear of the other names and places.
        const float mid = std::clamp(x - tw / 2, 8.0f, w - tw - 8), up = y - r - (here && begun ? 50.0f : 24.0f), down = y + r + 9;
        const float tries[8][2] = {{mid, i % 2 ? down : up}, {mid, i % 2 ? up : down}, {x + r + 10, y - 8}, {x - r - 10 - tw, y - 8}, {mid, up - 24}, {mid, down + 24}, {mid, up - 48}, {mid, down + 48}};
        float lx = mid, ly = tries[0][1];
        for (const auto& t : tries) {
            bool clear = true;
            for (const Rect& q : said) clear = clear && (t[0] - 8 > q.x + q.w || t[0] + tw + 8 < q.x || t[1] - 4 > q.y + q.h || t[1] + size + 6 < q.y);
            for (size_t k = 0; k < at.size(); ++k) clear = clear && (k == i || !at[k].on || at[k].x < t[0] - 18 || at[k].x > t[0] + tw + 18 || at[k].y < t[1] - 14 || at[k].y > t[1] + size + 16);
            if (!clear) continue;
            lx = t[0], ly = t[1];
            break;
        }
        const bool stores = battle >= 0 && illyria_march_supplies(battle) != 0;
        const float mark = stores ? size + 6 : 0;
        said.push_back({lx - 6, ly - 3, tw + 12 + mark, size + 8, 0});
        o.rect(lx - 6, ly - 3, tw + 12 + mark, size + 8, rgba(0x000000, 130));
        if (stores) supplyMark(o, lx + tw + 5, ly + 1, size - 2);
        o.title(lx, ly, names[i], past ? lit : next ? kOrange : rgba(0xC9CBD6), size);
    }

    // The strip under it: where they stand, in a line or two, and what to do.
    const std::vector<int> does = roadButtons(st);
    roadRow_ = std::clamp(roadRow_, 0, static_cast<int>(does.size()) - 1);
    std::string one, two;
    if (!begun) {
        // (The owner's own words, 2027-01-01.)
        one = "Muster the best men you can, for it is a long journey, and there are many dark things that we may meet along the way. The Lich Eric has taken the twins, a boy and a girl. "
              "The boy is held at Grathmaw, and the girl at Briarwick. You know not what dark fate awaits them. But while we still hold the light, we will protect our kin.";
        two = "Let us go forth, and bring them both home.";
    } else if (won) {
        one = "The frost demon is down, and the twins are themselves again. You are taking them home.";
    } else if (over) {
        one = "You lost the battle at " + stages[static_cast<size_t>(std::min(stage, of - 1))].string + ".";
        two = "Retry fights it again, with the army you brought to it.";
    } else {
        const std::string place = st.str("next");
        one = (fighting ? "Being fought: " : "Next: ") + st.str("next") + ". " + (place == "Briarwick" ? "The girl is held there." : place == "Grathmaw" ? "The girl is safe. Now for her brother." : "Nobody knows what waits there.");
        two = std::to_string(static_cast<int>(st.num("men"))) + " men, " + std::to_string(static_cast<int>(st.num("purse"))) + " gold. " + std::to_string(stage) + " of " + std::to_string(of) + " places in the light.";
    }
    constexpr float pw = 880, line = 21;
    const std::vector<std::string> said1 = wrap(o, one, 15, pw - 56);
    const float told = line * static_cast<float>(said1.size()), ph = 97 + told, px = (w - pw) / 2, py = h - ph - 14;
    ui::panel(o, px, py, pw, ph);
    for (size_t i = 0; i < said1.size(); ++i) o.text(px + 28, py + 22 + line * static_cast<float>(i), said1[i], kInk, 15);
    if (!error_.empty()) two = error_;
    o.text(px + 28, py + 23 + told, two, !error_.empty() ? kRed : begun ? kDim : kOrange, fit(o, two, 15, pw - 56));
    supplyMark(o, px + 28, py + ph - 41, 15);
    o.text(px + 50, py + ph - 41, "Recruit and resupply", kDim, 14);
    float bx = px + pw - 28;
    for (size_t i = does.size(); i-- > 0;) {
        const int d = does[i];
        const std::string label = d == kLeave ? "Back" : d == kArmy ? "The Army" : d == kGiveUp ? (over ? "Quit" : "Give Up") : !begun ? "Choose Your Army" : won ? "The End" : over ? "Retry" : fighting ? "Back To Battle" : "March On";
        const float bw = d == kGo ? 200.0f : 120.0f;
        bx -= bw;
        pageButton(o, bx, py + ph - 46, bw, label, kRoadHit + d, roadRow_ == static_cast<int>(i));
        bx -= 12;
    }
}

}  // namespace illyria::native
