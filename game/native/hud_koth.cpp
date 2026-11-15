// King of the Hill on the desktop (game/include/illyria/game/mode_koth.h): its setup on the menu (the site, the teams,
// the player's colour and start, an ally, the points, the time limit and the hold that wins), and over a match the hold
// of every team beside the minimap, the line for the player's own ("Hold the flag", "You hold: 1:12 of 3:00",
// "Contested", "Red holds: 0:40 of 3:00") and the alarm when a foe comes into the circle the player holds. The same
// state the page's modes.js reads (illyria_koth_sites, illyria_mode_hud), started with the same options.
#include <algorithm>
#include <cstdio>
#include <string>

#include "api.h"
#include "audio.h"
#include "hud.h"

namespace illyria::native {

namespace {

constexpr int kKothRow = 8100, kKothLess = 8200, kKothMore = 8300;  // presses on the page: a row, its arrows
constexpr int kRowSite = 0, kRowTeams = 1, kRowColour = 2, kRowStart = 3, kRowAlly = 4, kRowPoints = 5, kRowTime = 6, kRowHold = 7, kRowBegin = 8, kRowBack = 9,
              kKothRows = 10;
constexpr const char* kTeams[4] = {"Blue", "Red", "Gold", "Green"};
// The starts round the flag, as capture the flag names its flags' places (mode_koth_sites.cpp startStep).
constexpr const char* kStarts[3][4] = {{"West", "East", "", ""}, {"West", "North-east", "South-east", ""}, {"South-west", "North-east", "North-west", "South-east"}};
constexpr int kPoints[] = {24, 36, 48}, kTimes[] = {720, 900, 0}, kHolds[] = {120, 180, 300};

constexpr Colour kPaperInk = rgba(0x2B1E10), kPaperDim = rgba(0x5A4326), kSeal = rgba(0x8B2B20);
constexpr Colour kInk = rgba(0xF2EBD8), kDim = rgba(0xB9B0A0), kGold = rgba(0xE8C25A), kRed = rgba(0xFF7060);

Colour hexColour(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return rgba(0xCCCCCC);
    return rgba(static_cast<unsigned>(std::strtoul(s.c_str() + 1, nullptr, 16)));
}

std::string clock(int seconds) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d:%02d", seconds / 60, std::max(0, seconds) % 60);
    return buf;
}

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
    constexpr float kPad = 24, kRow = 26;
    const float pw = std::min(640.0f, w - 20), inner = pw - 2 * kPad;
    const std::string blurb = "One flag in a marked circle. Each second your men are in it and no enemy is, you score a second. One enemy in the circle stops every clock. First to the hold time wins; at the time limit, the longest hold.";
    std::vector<std::string> lines;
    {  // (wrapped by hand: the page's own words)
        std::string line;
        size_t at = 0;
        while (at < blurb.size()) {
            size_t sp = blurb.find(' ', at);
            if (sp == std::string::npos) sp = blurb.size();
            const std::string word = blurb.substr(at, sp - at);
            const std::string tried = line.empty() ? word : line + " " + word;
            if (o.width(tried, 13) > inner && !line.empty()) lines.push_back(line), line = word;
            else line = tried;
            at = sp + 1;
        }
        if (!line.empty()) lines.push_back(line);
    }
    const std::string siteName = kothSite_ < 0 || kothSite_ >= static_cast<int>(kothSites_.size()) ? "Any fair site" : kothSites_[static_cast<size_t>(kothSite_)].name;
    const std::string siteNote = kothSite_ < 0 || kothSite_ >= static_cast<int>(kothSites_.size()) ? "A site that takes that many teams, at random" : kothSites_[static_cast<size_t>(kothSite_)].ground;
    const float ph = kPad + 28 + 8 + static_cast<float>(lines.size()) * 16 + 10 + kRow * kKothRows + 18 + 16 + 16 + 16 + kPad;
    const float px = (w - pw) / 2, py = std::max(6.0f, (h - ph) / 2);
    o.paper(px, py, pw, ph, 7);
    float y = py + kPad;
    o.text(px + kPad, y, "KING OF THE HILL", kSeal, 26);
    y += 28 + 8;
    for (const std::string& l : lines) o.text(px + kPad, y, l, kPaperDim, 13), y += 16;
    y += 10;
    const float xValue = px + kPad + inner * 0.36f;
    for (int r = 0; r < kKothRows; ++r, y += kRow) {
        const bool on = r == kothRow_;
        if (on) {
            o.rect(px + 12, y - 4, pw - 24, kRow - 2, rgba(0xB89A5A, 120));
            o.frame(px + 12, y - 4, pw - 24, kRow - 2, 1.5f, kSeal);
        }
        const Colour ink = on ? kSeal : kPaperInk;
        hits_.push_back({px + 12, y - 4, pw - 24, kRow - 2, kKothRow + r});
        if (r == kRowBegin || r == kRowBack) {
            o.text(px + kPad, y, r == kRowBegin ? "Begin" : "Back", ink, 16);
            continue;
        }
        static const char* kLabel[] = {"Site", "Teams", "Your colour", "Your start", "Your team", "Army points", "Time limit", "Hold to win"};
        std::string value;
        switch (r) {
            case kRowSite: value = siteName; break;
            case kRowTeams: value = std::to_string(kothTeams_); break;
            case kRowColour: value = kTeams[kothColour_]; break;
            case kRowStart: value = kStarts[kothTeams_ - 2][kothStart_]; break;
            case kRowAlly: value = kothAlly_ ? "You + a computer ally" : "You alone"; break;
            case kRowPoints: value = std::to_string(kPoints[kothPoints_]) + " each team"; break;
            case kRowTime: value = kTimes[kothTime_] ? std::to_string(kTimes[kothTime_] / 60) + " min" : "None"; break;
            case kRowHold: value = clock(kHolds[kothHold_]); break;
            default: break;
        }
        o.text(px + kPad, y, kLabel[r], ink, 15);
        o.text(xValue, y, "<", kPaperDim, 15);
        o.text(xValue + 18, y, value, ink, 15);
        o.text(px + pw - kPad - 10, y, ">", kPaperDim, 15);
        // (The arrows in front of the row's own press: Hud::click takes the first that holds the point.)
        hits_.insert(hits_.end() - 1, {xValue - 6, y - 4, 22, kRow - 2, kKothLess + r});
        hits_.insert(hits_.end() - 1, {px + pw - kPad - 16, y - 4, 26, kRow - 2, kKothMore + r});
    }
    y += 6;
    o.text(px + kPad, y, siteNote, kPaperDim, 13);
    y += 18;
    o.text(px + kPad, y, "Up / down, left / right, Enter or a click.  Esc: back.", kPaperDim, 12);
    y += 16;
    o.text(px + kPad, y, "Your army: a balanced one for the points, as every team's.", kPaperDim, 12);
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
    o.rect(px, py, pw, ph, rgba(0x000000, 160));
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
        const std::string right = clock(held) + " of " + clock(target) + (state.empty() ? "" : "  " + state);
        o.text(px + pw - kPad - o.width(right, 13), y + 1, right, out ? kDim : kInk, 13);
        o.rect(px + kPad, y + 19, pw - 2 * kPad, 8, rgba(0x000000, 200));
        o.rect(px + kPad + 1, y + 20, (pw - 2 * kPad - 2) * std::clamp(static_cast<float>(held) / static_cast<float>(target), 0.0f, 1.0f), 6, out ? kDim : c);
        y += kRowH;
    }
    o.text(px + kPad, y + 4, line, contested ? kRed : kInk, 15);
    if (m.flag("alert") && m.num("outcome") == 0) {
        const std::string t = "Contested: an enemy is in the circle";
        const float bw = o.width(t, 20) + 28;
        o.rect((w - bw) / 2, h * 0.16f - 8, bw, 38, rgba(0x701010, 200));
        o.text((w - o.width(t, 20)) / 2, h * 0.16f, t, kInk, 20);
    }
}

}  // namespace illyria::native
