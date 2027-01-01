// The sandbox's panel on the desktop (game/include/illyria/game/mode_sandbox.h): powers to call down, things to set on the
// ground, squads for either side, who fights on his own, the pace, and which battlefield. A row is taken in hand; every press
// on the field then does it there, going the way the camera looks, until Esc or a right click puts it away.

#include <algorithm>
#include <cstdio>
#include <string>

#include "api.h"
#include "hud.h"
#include "hud_parts.h"

namespace illyria::native {

namespace {

constexpr int kSbHit = -4000;  // (as hud.cpp's: a press on row n is kSbHit - n)
struct Tool {
    const char* cast;
    const char* name;
    const char* how;
    unsigned dot;  // its colour
};
constexpr Tool kTools[] = {
    {"boulder", "Great boulder", "Click: a boulder comes down there and rolls on, away from you", 0xB9B4A8},
    {"logs", "Rolling logs", "Click: four logs go rolling away from you", 0x9A6B3C},
    {"meteor", "Meteor", "Click: a burning stone out of the sky", 0xFF7A3A},
    {"lightning", "Lightning", "Click: a stroke of lightning", 0xBFD8FF},
    {"whirlwind", "Whirlwind", "Click: a whirlwind, wandering away from you", 0xC9BFA0},
    {"shove", "Shock wave", "Click: everything near is thrown outward", 0xE8C25A},
    {"keg", "Powder keg", "Click: a keg. Fire, a blast or a soldier sets it off", 0xD9402F},
    {"kegs", "Heap of powder", "Click: seven kegs", 0xD9402F},
    {"rockslide", "Rockslide", "Click: chocked boulders, facing away from you", 0xB9B4A8},
    {"logpile", "Log pile", "Click: stacked logs, facing away from you", 0x9A6B3C},
    {"kegrack", "Keg rack", "Click: kegs on a rack, facing away from you", 0xD9402F},
    {"giant", "Chocked giant", "Click: a great boulder held by a chock", 0xB9B4A8},
    {"stone", "Standing stone", "Click: a tall stone. Set them in a row", 0xD8D2C0},
    {"spring", "Set it off", "Click a rockslide, a pile, a rack or a stone: it goes", 0x9FD77A},
};
constexpr int kToolCount = sizeof kTools / sizeof kTools[0], kPowers = 6;
constexpr int kSbSquad = 40;  // the squad in hand
constexpr int kRowType = 41, kRowSide = 43, kRowCount = 45, kRowFight = 47, kRowPace = 51, kRowArena = 54, kRowGo = 56, kRowSky = 57, kRowLead = 59, kRowDark = 61;
constexpr int kCounts[] = {1, 6, 12, 24, 40};
constexpr float kPaces[] = {0.15f, 0.4f, 1.0f};
constexpr const char* kPaceName[] = {"Slowest", "Slow", "Normal"};
constexpr const char* kSkyName[] = {"Its own", "Clear noon", "Golden evening", "Misty dawn", "Storm", "Snowfall", "Moonlit night"};
constexpr const char* kSideName[4] = {"Blue", "Red", "Gold", "Green"};
constexpr unsigned kSideColour[4] = {0x4A78E6, 0xD9402F, 0xE0B43A, 0x4CAF50};

Json parsed(const char* text) {
    Json j;
    if (text) Json::parse(text, j);
    return j;
}

}  // namespace

void Hud::drawSandbox(Overlay& o, const Json& mode, float w, float h) {
    if (sbTypes_.empty()) {
        // ("": a kind not offered.) The names, in the engine's order.
        const std::string all = illyria_sandbox_types();
        int index = 0;
        for (size_t at = all.find('"'); at != std::string::npos; ++index) {
            const size_t end = all.find('"', at + 1);
            if (end == std::string::npos) break;
            if (end > at + 1) sbTypes_.push_back({index, all.substr(at + 1, end - at - 1)});
            at = all.find('"', end + 1);
        }
        for (size_t i = 0; i < sbTypes_.size(); ++i)
            if (sbTypes_[i].second.find("eavy") != std::string::npos) {
                sbType_ = static_cast<int>(i);
                break;
            }
    }
    const std::vector<Json>& fights = mode.list("fights");
    for (size_t i = 0; i < 4 && i < fights.size(); ++i) sbFights_[i] = fights[i].number != 0;
    if (const int at = static_cast<int>(mode.num("arena")); at != sbAt_) {  // (the field it opened on)
        sbAt_ = at;
        if (at > 0) sbArena_ = at;
        sbPace_ = 2, sbSky_ = -1, sbLead_ = 0, sbDark_ = -1;
    }
    const Json arenas = parsed(illyria_arenas());
    const bool tight = h < 760;
    const float row = tight ? 16.0f : 19.0f, size = tight ? 11.0f : 12.5f, pw = 212, px = 8, py = 58;
    float y = py + 8;
    const float ph = 8 + row * (kToolCount + 19) + 7 * 8 + 6;
    sbX_ = px, sbY_ = py, sbW_ = pw, sbH_ = ph;
    ui::plate(o, px, py, pw, ph);
    const auto head = [&](const char* s) {
        o.text(px + 9, y + 1, s, kOrange, size);
        y += row;
    };
    const auto press = [&](float x, float width, int what) { hits_.push_back({x, y - 1, width, row, kSbHit - what}); };
    const auto item = [&](int i) {
        const bool on = sbHand_ == i;
        if (on) ui::chosen(o, px + 4, y - 1, pw - 8, row);
        o.rect(px + 10, y + row / 2 - 5, 7, 7, rgba(kTools[i].dot));
        o.text(px + 24, y + 1, kTools[i].name, on ? ui::kDark : kInk, size);
        press(px + 4, pw - 8, i);
        y += row;
    };
    // A value between two arrows.
    const auto dial = [&](const std::string& value, int what, Colour c) {
        o.text(px + 10, y + 1, "<", kGold, size);
        o.text(px + pw - 18, y + 1, ">", kGold, size);
        o.text(px + (pw - o.width(value, size)) / 2, y + 1, value, c, size);
        press(px + 4, pw / 2 - 4, what);
        press(px + pw / 2, pw / 2 - 4, what + 1);
        y += row;
    };
    head("CALL DOWN");
    for (int i = 0; i < kPowers; ++i) item(i);
    y += 8;
    head("SET ON THE GROUND");
    for (int i = kPowers; i < kToolCount; ++i) item(i);
    y += 8;
    head("SOLDIERS");
    dial(sbTypes_.empty() ? "" : sbTypes_[static_cast<size_t>(sbType_)].second, kRowType, kInk);
    dial(kSideName[sbSide_], kRowSide, rgba(kSideColour[sbSide_]));
    dial(std::to_string(kCounts[sbCount_]) + (kCounts[sbCount_] == 1 ? " man" : " men"), kRowCount, kInk);
    {
        const bool on = sbHand_ == kSbSquad;
        ui::button(o, px + 8, y, pw - 16, row, on ? "Click the field" : "Place this squad", on, false, size);
        press(px + 8, pw - 16, kSbSquad);
        y += row;
    }
    y += 8;
    head("YOU COMMAND");
    dial(kSideName[sbLead_], kRowLead, rgba(kSideColour[sbLead_]));
    y += 8;
    head("CORRUPTED");
    dial(sbDark_ < 0 ? "Nobody" : kSideName[sbDark_], kRowDark, sbDark_ < 0 ? kInk : rgba(kSideColour[sbDark_]));
    y += 8;
    head("FIGHT ON THEIR OWN");
    const std::vector<Json>& men = mode.list("sides");
    for (int s = 0; s < 4; ++s) {
        const float cw = (pw - 16) / 4, x = px + 8 + cw * static_cast<float>(s);
        if (sbFights_[s]) o.rect(x + 1, y - 1, cw - 2, row, rgba(kSideColour[s], 190));
        o.frame(x + 1, y - 1, cw - 2, row, 1.2f, rgba(kSideColour[s]));
        const std::string n = std::to_string(static_cast<size_t>(s) < men.size() ? static_cast<int>(men[static_cast<size_t>(s)].number) : 0);
        o.text(x + (cw - o.width(n, size)) / 2, y + 1, n, kInk, size);
        press(x + 1, cw - 2, kRowFight + s);
    }
    y += row;
    for (int s = 0; s < 3; ++s) {
        const float cw = (pw - 16) / 3, x = px + 8 + cw * static_cast<float>(s);
        if (sbPace_ == s) ui::chosen(o, x + 1, y + 2, cw - 2, row - 2);
        o.text(x + (cw - o.width(kPaceName[s], size - 1)) / 2, y + 3, kPaceName[s], sbPace_ == s ? ui::kDark : kDim, size - 1);
        press(x + 1, cw - 2, kRowPace + s);
    }
    y += row + 8;
    head("SKY");
    dial(kSkyName[sbSky_ + 1], kRowSky, kInk);
    y += 8;
    head("BATTLEFIELD");
    dial(static_cast<size_t>(sbArena_) <= arenas.items.size() ? arenas.items[static_cast<size_t>(sbArena_ - 1)].str("name") : "", kRowArena, kInk);
    {
        ui::button(o, px + 8, y, pw - 16, row, static_cast<int>(mode.num("arena")) == sbArena_ ? "Start it afresh" : "Go there", false, false, size);
        press(px + 8, pw - 16, kRowGo);
    }
    hits_.push_back({px, py, pw, ph, kSbHit - 199});  // (the panel itself: a press between the rows is not one on the field)
    if (sbHand_ >= 0) {
        const std::string how = sbHand_ == kSbSquad ? "Click: the squad stands there" : kTools[sbHand_].how;
        const std::string line = how + "   (Esc: put it away)";
        const float lw = o.width(line, 14) + 24;
        ui::plate(o, (w - lw) / 2, 58, lw, 26);
        o.text((w - lw) / 2 + 12, 63, line, kGold, 14);
    }
}

void Hud::sandboxClick(int what) {
    const auto turn = [](int v, int by, int n) { return ((v + by) % n + n) % n; };
    if (what < kToolCount || what == kSbSquad) sbHand_ = sbHand_ == what ? -1 : what;
    else if (what == kRowType || what == kRowType + 1) sbType_ = turn(sbType_, what == kRowType ? -1 : 1, std::max(1, static_cast<int>(sbTypes_.size())));
    else if (what == kRowSide || what == kRowSide + 1) sbSide_ = turn(sbSide_, what == kRowSide ? -1 : 1, 4);
    else if (what == kRowCount || what == kRowCount + 1) sbCount_ = turn(sbCount_, what == kRowCount ? -1 : 1, 5);
    else if (what >= kRowFight && what < kRowFight + 4) illyria_sandbox_fight(what - kRowFight, sbFights_[what - kRowFight] ? 0 : 1);
    else if (what >= kRowPace && what < kRowPace + 3) sbPace_ = what - kRowPace, illyria_sandbox_slow(kPaces[sbPace_]);
    else if (what == kRowArena || what == kRowArena + 1) sbArena_ = 1 + turn(sbArena_ - 1, what == kRowArena ? -1 : 1, 6);
    else if (what == kRowSky || what == kRowSky + 1) sbSky_ = turn(sbSky_ + 1, what == kRowSky ? -1 : 1, 7) - 1, illyria_mood(sbSky_);
    else if (what == kRowLead || what == kRowLead + 1) sbLead_ = turn(sbLead_, what == kRowLead ? -1 : 1, 4), illyria_sandbox_side(sbLead_);
    else if (what == kRowDark || what == kRowDark + 1) sbDark_ = turn(sbDark_ + 1, what == kRowDark ? -1 : 1, 5) - 1, illyria_sandbox_dark(sbDark_);
    else if (what == kRowGo) sbHand_ = -1, sbDark_ = -1, sbPace_ = 2, sbSky_ = -1, sbLead_ = 0, start("sandbox", "{\"arena\":" + std::to_string(sbArena_) + "}");
}

bool Hud::sandboxPress(float x, float y, bool left) {
    if (sbHand_ < 0) return false;
    if (!left) return sandboxPutAway();
    if (sbHand_ == kSbSquad) {
        if (!sbTypes_.empty()) illyria_sandbox_spawn(sbTypes_[static_cast<size_t>(sbType_)].first, sbSide_, kCounts[sbCount_], x, y);
    } else {
        illyria_sandbox_cast(kTools[sbHand_].cast, x, y);
    }
    return true;
}

bool Hud::sandboxPutAway() {
    if (!sbOn_ || sbHand_ < 0) return false;
    sbHand_ = -1;
    return true;
}

}  // namespace illyria::native
