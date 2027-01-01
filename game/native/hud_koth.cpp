// King of the Hill on the desktop (game/include/illyria/game/mode_koth.h): its setup on the menu (the site, the teams,
// the player's colour and start, an ally, the points, the time limit and the hold that wins), and over a match the hold
// of every team beside the minimap, the line for the player's own ("Hold the flag", "You hold: 1:12 of 3:00",
// "Contested", "Red holds: 0:40 of 3:00") and the alarm when a foe comes into the circle the player holds. The same
// state of illyria_koth_sites and illyria_mode_hud. Its end: hud_horde.cpp.
#include <algorithm>
#include <cstdio>
#include <string>

#include "api.h"
#include "audio.h"
#include "hud.h"
#include "hud_parts.h"

namespace illyria::native {

namespace {

constexpr int kKothRow = 8100, kKothLess = 8200, kKothMore = 8300;  // presses on the page: a row, its arrows
constexpr int kRowSite = 0, kRowTeams = 1, kRowColour = 2, kRowStart = 3, kRowAlly = 4, kRowPoints = 5, kRowTime = 6, kRowHold = 7, kRowBegin = 8, kRowBack = 9,
              kKothRows = 10;
constexpr const char* kTeams[4] = {"Blue", "Red", "Gold", "Green"};
// The starts round the flag, as capture the flag names its flags' places (mode_koth_sites.cpp startStep).
constexpr const char* kStarts[3][4] = {{"West", "East", "", ""}, {"West", "North-east", "South-east", ""}, {"South-west", "North-east", "North-west", "South-east"}};
constexpr int kPoints[] = {24, 36, 48}, kTimes[] = {720, 900, 0}, kHolds[] = {120, 180, 300};

}  // namespace

void Hud::kothOpen() {
    if (kothSites_.empty()) {
        Json list;
        Json::parse(illyria_koth_sites(), list);
        for (const Json& j : list.items) {
            KothSite s{j.str("name"), j.str("kind"), j.str("ground"), 0};
            for (const Json& n : j.list("sides")) s.sides |= 1 << static_cast<int>(n.number);
            kothSites_.push_back(s);
        }
    }
    kothPage_ = true;
    kothRow_ = kRowBegin;
    error_.clear();
}

bool Hud::kothSiteTakes(int site) const { return site < 0 || (site < static_cast<int>(kothSites_.size()) && (kothSites_[static_cast<size_t>(site)].sides >> kothTeams_ & 1)); }

void Hud::kothStep(int row, int by) {
    const auto cycle = [by](int v, int n) { return ((v + by) % n + n) % n; };
    switch (row) {
        case kRowSite: {
            // Round the sites that take this many teams, and "any fair site" (-1).
            const int n = static_cast<int>(kothSites_.size());
            for (int k = 0; k <= n; ++k) {
                kothSite_ = cycle(kothSite_ + 1, n + 1) - 1;
                if (kothSiteTakes(kothSite_)) break;
            }
            break;
        }
        case kRowTeams:
            kothTeams_ = 2 + cycle(kothTeams_ - 2, 3);
            if (kothTeams_ == 4) kothAlly_ = false;
            kothColour_ = std::min(kothColour_, kothTeams_ - 1);
            kothStart_ = std::min(kothStart_, kothTeams_ - 1);
            if (!kothSiteTakes(kothSite_)) kothSite_ = -1;
            break;
        case kRowColour: kothColour_ = cycle(kothColour_, kothTeams_); break;
        case kRowStart: kothStart_ = cycle(kothStart_, kothTeams_); break;
        case kRowAlly: kothAlly_ = kothTeams_ < 4 && !kothAlly_; break;
        case kRowPoints: kothPoints_ = cycle(kothPoints_, 3); break;
        case kRowTime: kothTime_ = cycle(kothTime_, 3); break;
        case kRowHold: kothHold_ = cycle(kothHold_, 3); break;
        default: break;
    }
}

void Hud::kothStart() {
    // The person at seat 0 on his colour, an ally of the computer's beside him if asked, the computer on every other
    // team; his start where he chose it (the team that stood there takes his).
    const int teams = kothTeams_, me = kothColour_;
    std::string seats = "\"human\"", seatTeams = std::to_string(me);
    int n = 1;
    if (kothAlly_) seats += ",\"computer\"", seatTeams += "," + std::to_string(me), ++n;
    for (int t = 0; t < teams && n < 4; ++t)
        if (t != me) seats += ",\"computer\"", seatTeams += "," + std::to_string(t), ++n;
    int starts[4] = {0, 1, 2, 3};
    for (int t = 0; t < teams; ++t)
        if (starts[t] == kothStart_) starts[t] = starts[me];
    starts[me] = kothStart_;
    std::string st;
    for (int t = 0; t < teams; ++t) st += (t ? "," : "") + std::to_string(starts[t]);
    char buf[512];
    std::snprintf(buf, sizeof buf, "{\"site\":%d,\"teams\":%d,\"seats\":[%s],\"seatTeams\":[%s],\"starts\":[%s],\"local\":0,\"budget\":%d,\"time\":%d,\"hold\":%d,\"seed\":%u}",
                  kothSite_, teams, seats.c_str(), seatTeams.c_str(), st.c_str(), kPoints[kothPoints_], kTimes[kothTime_], kHolds[kothHold_], kothSeed_++);
    kothPage_ = false;
    start("koth", buf);
}

void Hud::kothKey(Key k) {
    switch (k) {
        case Key::Up: kothRow_ = (kothRow_ + kKothRows - 1) % kKothRows; break;
        case Key::Down: kothRow_ = (kothRow_ + 1) % kKothRows; break;
        case Key::Left: kothStep(kothRow_, -1); break;
        case Key::Right: kothStep(kothRow_, 1); break;
        case Key::Enter:
            if (kothRow_ == kRowBack) kothPage_ = false;
            else if (kothRow_ == kRowBegin) kothStart();
            else kothStep(kothRow_, 1);
            break;
        case Key::Back: kothPage_ = false; break;
    }
}

bool Hud::kothClick(int what) {
    if (what >= kKothRow && what < kKothRow + kKothRows) {
        kothRow_ = what - kKothRow;
        kothKey(Key::Enter);
    } else if (what >= kKothLess && what < kKothLess + kKothRows) {
        kothRow_ = what - kKothLess;
        kothStep(kothRow_, -1);
    } else if (what >= kKothMore && what < kKothMore + kKothRows) {
        kothRow_ = what - kKothMore;
        kothStep(kothRow_, 1);
    } else {
        return false;
    }
    return true;
}

void Hud::drawKothPage(Overlay& o, float w, float h) {
    constexpr float pw = 680, ph = 458, kRow = 27, kPad = 28, inner = pw - 2 * kPad;
    const Rect p = page(o, w, h, pw, ph, "King of the Hill");
    float y = paragraph(o, p.x + kPad, p.y + 60, inner,
                        "One flag in a marked ring. Each second your men are in it and no enemy is, you score a second. One enemy in the ring stops every clock. First to the hold time wins; when the time runs out, the longest hold.", kInk, 14, 20);
    y += 12;
    const bool any = kothSite_ < 0 || kothSite_ >= static_cast<int>(kothSites_.size());
    const std::string names[8] = {"The ground", "Teams", "Your colour", "Your start", "Your team", "Army points", "Time limit", "Hold to win"};
    const std::string values[8] = {any ? "Any fair ground" : kothSites_[static_cast<size_t>(kothSite_)].name, std::to_string(kothTeams_), kTeams[kothColour_], kStarts[kothTeams_ - 2][kothStart_], kothAlly_ ? "You and a computer ally" : "You alone",
                                   std::to_string(kPoints[kothPoints_]) + " to each team", kTimes[kothTime_] ? std::to_string(kTimes[kothTime_] / 60) + " minutes" : "None", clockText(kHolds[kothHold_])};
    const float x = p.x + kPad;
    ui::section(o, x, y, inner, kRow * 8 + 20);
    ui::well(o, x + 10, y + 10, inner - 20, kRow * 8);
    for (int r = 0; r < 8; ++r) dialRow(o, x + 10, y + 10 + kRow * static_cast<float>(r), inner - 20, kRow, x + 200, names[r], values[r], kothRow_ == r, kKothRow + r, kKothLess + r, kKothMore + r);
    y += kRow * 8 + 32;
    const std::string note = any ? "Ground that takes that many teams, by lot." : kothSites_[static_cast<size_t>(kothSite_)].ground;
    o.text(x, y, note, kDim, fit(o, note, 13, inner));
    const float by = p.y + ph - 48;
    pageButton(o, p.x + pw - kPad - 130, by, 130, "To the Hill", kKothRow + kRowBegin, kothRow_ == kRowBegin);
    pageButton(o, p.x + pw - kPad - 236, by, 92, "Back", kKothRow + kRowBack, kothRow_ == kRowBack);
}

// Capture the flag: beside the minimap, every team's flag (standing, or whose it is now) and its men; the alarm when foes are at his.
void Hud::drawCtfPlay(Overlay& o, const Json& m, float w, float h) {
    const std::vector<Json>& teams = m.list("teams");
    const float mh = std::clamp(h * 0.18f, 96.0f, 260.0f), pw = 210, ph = 26 * static_cast<float>(teams.size()) + 48, px = w - mh - 30 - pw, py = 42;
    ui::board(o, px, py, pw, ph);
    float y = py + 13;
    for (const Json& t : teams) {
        const bool me = t.flag("local"), up = t.flag("flag");
        o.image(ui::picture(o, art::Pic::Flag), px + 12, y - 2, 20, 20, up ? hexColour(t.str("colour")) : rgba(0x5A544A));
        o.text(px + 38, y, t.str("name") + (me ? " (you)" : ""), up ? (me ? kGold : kInk) : kOff, 14);
        const std::string men = up ? std::to_string(static_cast<int>(t.num("alive"))) : "taken";
        o.text(px + pw - 16 - o.width(men, 14), y, men, up ? kInk : kRed, 14);
        y += 26;
    }
    const int limit = static_cast<int>(m.num("limit"));
    if (limit > 0) o.text(px + 14, y + 2, clockText(limit - static_cast<int>(m.num("time"))) + " left", kDim, 13);
    if (m.flag("alert") && m.num("outcome") == 0) caption(o, w / 2, h * 0.16f, "Foes at your flag", 24, 1, kRed);
}

void Hud::drawKothPlay(Overlay& o, const Json& m, float w, float h) {
    // Beside the minimap: every team's hold, a bar of the time held of the time to win in its colour, and its state;
    // under them the line for the player's own team. The alarm over the field when a foe comes into the circle he holds.
    const std::vector<Json>& teams = m.list("teams");
    const int target = std::max(1, static_cast<int>(m.num("target")));
    const float mh = std::clamp(h * 0.18f, 96.0f, 260.0f);
    constexpr float kRowH = 34, kBarW = 150, kPad = 8;
    const std::string line = m.str("line");
    const bool contested = m.flag("contested");
    float nameW = 0;
    for (const Json& t : teams) nameW = std::max(nameW, o.width(t.str("name") + " (you)", 14) + 16 + o.width("0:00 of 0:00  holds", 13) + 20);
    const float pw = std::max({kBarW + 2 * kPad, nameW + 2 * kPad, o.width(line, 15) + 2 * kPad});
    const float ph = kRowH * static_cast<float>(teams.size()) + 30 + kPad, px = w - mh - 30 - pw, py = 42;
    ui::board(o, px - 6, py - 4, pw + 12, ph + 8);
    float y = py + kPad;
    const int holder = static_cast<int>(m.num("holder", -1));
    for (const Json& t : teams) {
        const bool me = t.flag("local"), out = t.flag("out");
        const int held = static_cast<int>(t.num("held")), in = static_cast<int>(t.num("in"));
        const std::string name = t.str("name") + (me ? " (you)" : "");
        const std::string state = out ? "broke" : static_cast<int>(t.num("team")) == holder ? "holds" : in > 0 ? std::to_string(in) + " in" : "";
        const Colour c = hexColour(t.str("colour"));
        o.rect(px + kPad, y + 2, 10, 10, c);
        o.text(px + kPad + 16, y, name, out ? kDim : me ? kGold : kInk, 14);
        const std::string right = clockText(held) + " of " + clockText(target) + (state.empty() ? "" : "  " + state);
        o.text(px + pw - kPad - o.width(right, 13), y + 1, right, out ? kDim : kInk, 13);
        o.rect(px + kPad, y + 19, pw - 2 * kPad, 8, rgba(0x000000, 200));
        o.rect(px + kPad + 1, y + 20, (pw - 2 * kPad - 2) * std::clamp(static_cast<float>(held) / static_cast<float>(target), 0.0f, 1.0f), 6, out ? kDim : c);
        y += kRowH;
    }
    o.text(px + kPad, y + 4, line, contested ? kRed : kInk, 15);
    if (m.flag("alert") && m.num("outcome") == 0) {
        caption(o, w / 2, h * 0.16f, "An enemy is in the circle", 24, 1, kRed);
    }
}

}  // namespace illyria::native
