// Horde (game/include/illyria/game/mode_horde.h): its setup on the menu (the hill, how hard, how many waves, who stands with
// him); over a match the wave, the hill and the hero, and between waves the reinforcements his points buy. And, for Horde and
// King of the Hill both, the sheet a match ends on.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "api.h"
#include "hud.h"
#include "hud_parts.h"
#include "illyria/game/words.h"

namespace illyria::native {

namespace ig = illyria::game;

namespace {

enum HordeRow { kPlace, kSkill, kWaves, kAllies, kSeat, kBegin, kBack, kHordeRows };
constexpr int kWaveCounts[4] = {5, 10, 20, 0};
constexpr const char* kSkills[3] = {"Easy", "Normal", "Hard"};
constexpr const char* kAllyWords[4] = {"None", "One", "Two", "Three"};
// Each hero's side of the hill (mode_horde.cpp, sector).
constexpr const char* kSeats[4] = {"East, Lord Aldric", "North, Lady Wren", "West, Sir Corvin", "South, Dame Isolde"};

}  // namespace

void Hud::hordeOpen() {
    if (places_.empty())
        for (const Json& j : read(illyria_mode_places()).items) places_.push_back({static_cast<int>(j.num("i")), j.str("name"), j.str("kind"), j.flag("recommended")});
    // (The hills first, the best of them at the head; then every other place.)
    std::stable_sort(places_.begin(), places_.end(), [](const Place& a, const Place& b) {
        const auto rank = [](const Place& p) { return (p.kind == "hill" ? 0 : 2) + (p.recommended ? 0 : 1); };
        return rank(a) < rank(b);
    });
    hordePage_ = true;
    hordeRow_ = kBegin;
    error_.clear();
}

void Hud::hordeStep(int row, int by) {
    const auto cycle = [by](int v, int n) { return n > 0 ? ((v + by) % n + n) % n : 0; };
    if (row == kPlace) hordePlace_ = cycle(hordePlace_, static_cast<int>(places_.size()));
    else if (row == kSkill) hordeSkill_ = cycle(hordeSkill_, 3);
    else if (row == kWaves) hordeWaves_ = cycle(hordeWaves_, 4);
    else if (row == kAllies) hordeAllies_ = cycle(hordeAllies_, 4);
    else if (row == kSeat && hordeAllies_ > 0) hordeSeat_ = cycle(hordeSeat_, 4);
}

void Hud::hordeStart() {
    if (places_.empty()) return;
    const int seat = hordeAllies_ > 0 ? hordeSeat_ : 0;
    std::string seats;
    for (int k = 0, allies = 0; k < 4; ++k) {
        const bool ally = k != seat && allies < hordeAllies_;
        allies += ally;
        seats += std::string(k ? "," : "") + (k == seat ? "\"human\"" : ally ? "\"computer\"" : "\"empty\"");
    }
    char buf[256];
    std::snprintf(buf, sizeof buf, "{\"place\":%d,\"difficulty\":%d,\"waves\":%d,\"seats\":[%s],\"local\":%d}", places_[static_cast<size_t>(hordePlace_)].i, hordeSkill_, kWaveCounts[hordeWaves_], seats.c_str(), seat);
    hordePage_ = false;
    start("horde", buf);
}

void Hud::hordeKey(Key k) {
    const auto step = [&](int by) {
        do hordeRow_ = (hordeRow_ + kHordeRows + by) % kHordeRows;
        while (hordeRow_ == kSeat && hordeAllies_ == 0);
    };
    switch (k) {
        case Key::Up: step(-1); break;
        case Key::Down: step(1); break;
        case Key::Left: hordeStep(hordeRow_, -1); break;
        case Key::Right: hordeStep(hordeRow_, 1); break;
        case Key::Enter:
            if (hordeRow_ == kBack) hordePage_ = false;
            else if (hordeRow_ == kBegin) hordeStart();
            else hordeStep(hordeRow_, 1);
            break;
        case Key::Back: hordePage_ = false; break;
    }
}

void Hud::hordeClick(int what) {
    if (what >= kHordeMore && what < kHordeMore + kHordeRows) hordeRow_ = what - kHordeMore, hordeStep(hordeRow_, 1);
    else if (what >= kHordeLess && what < kHordeLess + kHordeRows) hordeRow_ = what - kHordeLess, hordeStep(hordeRow_, -1);
    else if (what >= kHordeRow && what < kHordeRow + kHordeRows) hordeRow_ = what - kHordeRow, hordeKey(Key::Enter);
}

void Hud::drawHordePage(Overlay& o, float w, float h) {
    constexpr float pw = 430, kRow = 27, kPad = 26, inner = pw - 2 * kPad;
    const bool any = !places_.empty();
    const Place none{0, "", "", false};
    const Place& at = any ? places_[static_cast<size_t>(hordePlace_)] : none;
    const Json ground = [&] {
        landPage(o, w, h, 2, at.i);
        return read(illyria_horde_ground(at.i, hordeSkill_, 1 + hordeAllies_, kWaveCounts[hordeWaves_]));
    }();
    // On the land itself: the ground to hold, and the ways they will come up to it.
    const auto spots = [&](const Json& list) {
        std::vector<std::pair<float, float>> out;
        for (const Json& p : list.items)
            if (p.items.size() == 2) out.push_back({static_cast<float>(p.items[0].number) / menuZoom_, static_cast<float>(p.items[1].number) / menuZoom_});
        return out;
    };
    const auto stroke = [&](const std::vector<std::pair<float, float>>& l, float thick, Colour c) {
        for (size_t i = 1; i < l.size(); ++i) o.line(l[i - 1].first, l[i - 1].second, l[i].first, l[i].second, thick, c);
    };
    if (const Json* ring = ground.find("ring")) {
        const auto l = spots(*ring);
        stroke(l, 6, rgba(0x000000, 150)), stroke(l, 3, kGold);
    }
    for (const Json& way : ground.list("ways")) {
        const auto l = spots(way.find("line") ? *way.find("line") : Json{});
        if (l.size() < 2) continue;
        const Colour c = way.flag("first") ? kRed : rgba(0xB46A5A, 200);
        stroke(l, 7, rgba(0x000000, 130)), stroke(l, way.flag("first") ? 4.0f : 2.5f, c);
        const auto [ax, ay] = l[l.size() - 2];
        const auto [bx, by] = l.back();
        const float len = std::max(1.0f, std::hypot(bx - ax, by - ay)), ux = (bx - ax) / len, uy = (by - ay) / len;
        o.triangle(bx + ux * 12, by + uy * 12, c, bx - uy * 8, by + ux * 8, c, bx + uy * 8, by - ux * 8, c);
    }
    o.shadeAcross(0, 0, pw + 120, h, rgba(0x000000, 150), rgba(0x000000, 0));

    const std::vector<Json>& waves = ground.list("waves");
    std::vector<std::vector<std::string>> bands;  // who is in each wave, in lines
    float tall = 0;
    for (const Json& v : waves) {
        std::string who;
        for (const Json& g : v.list("groups")) who += (who.empty() ? "" : ", ") + std::to_string(static_cast<int>(g.num("count"))) + " " + g.str("name");
        bands.push_back(wrap(o, who, 12.5f, inner - 12));
        tall += 26 + 15 * static_cast<float>(bands.back().size());
    }
    const float ph = 58 + kRow * 5 + 20 + 40 + tall + 88;
    if (const float most = winH_ / (ph + 16); most < menuZoom_) zoomTo(o, most), w = winW_ / most, h = winH_ / most;
    const float px = 16, py = std::max(8.0f, (h - ph) / 2), x = px + kPad;
    ui::panel(o, px, py, pw, ph);
    o.title(x, py + 22, "Hold Your Ground", kOrange, 23);
    float y = py + 58;
    ui::section(o, x, y, inner, kRow * 5 + 20);
    ui::well(o, x + 10, y + 10, inner - 20, kRow * 5);
    const std::string names[5] = {"The ground", "Difficulty", "Waves", "Allies", "Your side"};
    const std::string values[5] = {at.name, kSkills[hordeSkill_], kWaveCounts[hordeWaves_] ? std::to_string(kWaveCounts[hordeWaves_]) : "Without end", kAllyWords[hordeAllies_], hordeAllies_ > 0 ? kSeats[hordeSeat_] : "All of it"};
    for (int r = 0; r < 5; ++r) dialRow(o, x + 10, y + 10 + kRow * static_cast<float>(r), inner - 20, kRow, x + 132, names[r], values[r], hordeRow_ == r, kHordeRow + r, kHordeLess + r, kHordeMore + r);
    y += kRow * 5 + 20 + 14;
    // What is coming: the very waves the match will send.
    o.title(x, y, "What Is Coming", kOrange, 17);
    y += 26;
    for (size_t k = 0; k < waves.size(); ++k) {
        const Json& v = waves[k];
        const bool boss = v.flag("boss"), hard = v.flag("elite");
        const int sides = static_cast<int>(v.num("sides"));
        const std::string name = "Wave " + std::to_string(static_cast<int>(v.num("n"))) + (boss ? ", led by a champion" : hard ? ", hardened" : "");
        const std::string from = std::to_string(static_cast<int>(v.num("men"))) + " from " + (sides == 1 ? "one side" : std::to_string(sides) + " sides");
        o.text(x, y, name, boss ? kRed : hard ? kGold : kInk, 14);
        o.text(x + inner - o.width(from, 13), y + 1, from, kDim, 13);
        y += 18;
        for (const std::string& l : bands[k]) o.text(x + 12, y, l, kDim, 12.5f), y += 15;
        y += 8;
    }
    o.text(x, y, "Lose the hill, or your men, and it ends.", kInk, 13);
    const float by = py + ph - 48;
    pageButton(o, px + pw - kPad - 150, by, 150, "Start", kHordeRow + kBegin, hordeRow_ == kBegin);
    pageButton(o, px + pw - kPad - 256, by, 92, "Back", kHordeRow + kBack, hordeRow_ == kBack);
}

void Hud::drawHordePlay(Overlay& o, const Json& m, float w, float h) {
    const int waves = static_cast<int>(m.num("waves")), points = static_cast<int>(m.num("points")), toWave = static_cast<int>(m.num("toWave"));
    const std::string phase = m.str("phase"), of = waves ? " of " + std::to_string(waves) : "";
    const Json none;
    const Json& hill = m.find("hill") ? *m.find("hill") : none;
    const Json& hero = m.find("hero") ? *m.find("hero") : none;
    const std::string name = hero.str("name");
    const bool up = hero.flag("alive");
    const int level = static_cast<int>(hero.num("level"));
    // Under the bar: the wave, and how the hill stands.
    std::string line;
    if (phase == "muster") line = "The first wave comes in " + clockText(toWave);
    else if (phase == "break") line = "Wave " + std::to_string(static_cast<int>(m.num("survived"))) + of + " is beaten. The next comes in " + clockText(toWave);
    else line = "Wave " + std::to_string(static_cast<int>(m.num("wave"))) + of + (m.flag("boss") ? ", led by a champion" : m.flag("elite") ? ", hardened men" : "") + ": " + std::to_string(static_cast<int>(m.num("enemies"))) + " of the horde left";
    const double contested = hill.num("contested"), lose = std::max(1.0, hill.num("lose"));
    const bool danger = contested > 0 || hill.flag("lost");
    const int foes = static_cast<int>(hill.num("foes"));
    std::string stand = hill.flag("lost") ? std::string("The hill is lost") : contested > 0 ? "Retake the hill! " + std::to_string(static_cast<int>(std::ceil(lose - contested))) + " s"
                                                                              : "On the hill: " + std::to_string(static_cast<int>(hill.num("holders"))) + " of ours" + (foes ? ", " + std::to_string(foes) + " of theirs" : "");
    std::string rest = std::to_string(static_cast<int>(m.num("kills"))) + " slain" + (name.empty() ? "" : up ? "    " + name + ", level " + std::to_string(level) : "    " + name + " has fallen");
    const float pw = std::max({o.width(line, 15), o.width(stand, 14) + 30 + o.width(rest, 14), 300.0f}) + 28, px = (w - pw) / 2, py = 42;
    ui::plate(o, px, py, pw, 62);
    o.text((w - o.width(line, 15)) / 2, py + 8, line, kGold, 15);
    o.text(px + 14, py + 29, stand, danger ? kRed : kInk, 14);
    o.text(px + pw - 14 - o.width(rest, 14), py + 29, rest, !name.empty() && !up ? kRed : kDim, 14);
    o.rect(px + 14, py + 50, pw - 28, 5, rgba(0x000000, 220));
    o.rect(px + 14, py + 50, (pw - 28) * static_cast<float>(std::clamp(1 - contested / lose, 0.0, 1.0)), 5, danger ? kRed : kGold);

    // Between waves: what the points buy.
    if (phase != "break" || m.flag("ready") || m.num("outcome") != 0) return;
    const std::vector<Json>& offers = m.list("offers");
    const bool recall = !name.empty() && !up;
    constexpr float kRow = 22, sw = 430, kPad = 26;
    const std::string how = recall ? name + " lies where he fell. He comes back when wave " + std::to_string(static_cast<int>(hero.num("returnsAfter"))) + " is beaten, or now, for points." : "The wounded mend while it is quiet.";
    const std::vector<std::string> words = wrap(o, how, 13, sw - 2 * kPad);
    const float sh = 58 + 17 * static_cast<float>(words.size()) + 10 + kRow * static_cast<float>(offers.size() + (recall ? 1 : 0)) + 14 + 28 + kPad;
    const float sx = 10, sy = std::max(112.0f, std::min(112.0f, h - sh - 8));
    ui::panel(o, sx, sy, sw, sh);
    o.title(sx + kPad, sy + 22, "Reinforcements", kOrange, 19);
    const std::string purse = std::to_string(points) + (points == 1 ? " point" : " points");
    o.text(sx + sw - kPad - o.width(purse, 15), sy + 25, purse, kGold, 15);
    float y = sy + 52;
    for (const std::string& l : words) o.text(sx + kPad, y, l, kInk, 13), y += 17;
    y += 10;
    std::vector<Rect> sheet;
    ui::well(o, sx + kPad, y, sw - 2 * kPad, kRow * static_cast<float>(offers.size() + (recall ? 1 : 0)));
    const auto offer = [&](const std::string& what, const std::string& cost, bool dear, int hit) {
        const float rx = sx + kPad, rw = sw - 2 * kPad;
        if (!dear && pointerX_ >= rx && pointerX_ < rx + rw && pointerY_ >= y && pointerY_ < y + kRow) ui::hover(o, rx, y, rw, kRow);
        o.text(rx + 8, y + 3, what, dear ? kOff : kInk, 14);
        o.text(rx + rw - 8 - o.width(cost, 13), y + 4, cost, dear ? kOff : kGold, 13);
        if (!dear) sheet.push_back({rx, y, rw, kRow, hit});
        y += kRow;
    };
    if (recall) offer(name + ", back now", std::to_string(static_cast<int>(hero.num("recall"))) + " points", hero.num("recall") > points, kReinforceRecall);
    for (const Json& f : offers) {
        const int cost = static_cast<int>(f.num("cost")), men = static_cast<int>(f.num("count"));
        offer(f.str("type") + ", " + ig::count(men, "man", "men"), std::to_string(cost) + (cost == 1 ? " point" : " points"), cost > points, kReinforce + static_cast<int>(f.num("i")));
    }
    y += 14;
    const float bw = 200, bx = sx + sw - kPad - bw;
    ui::button(o, bx, y, bw, 28, "Bring Them On", pointerX_ >= bx && pointerX_ < bx + bw && pointerY_ >= y && pointerY_ < y + 28);
    sheet.push_back({bx, y, bw, 28, kReinforceReady});
    sheet.push_back({sx, sy, sw, sh, kTownSwallow});
    hits_.insert(hits_.begin(), sheet.begin(), sheet.end());
}

void Hud::hordePlayClick(int what) {
    if (what == kModeAgain) afterBattle(After::Again);
    else if (what == kModeMenu) afterBattle(After::Menu);
    else if (what == kReinforceReady) illyria_mode_act(1, 0);
    else if (what == kReinforceRecall) illyria_mode_act(2, 0);
    else if (what >= kReinforce && what < kReinforceReady) illyria_mode_act(0, what - kReinforce);
}

// Horde's end, and King of the Hill's.
void Hud::drawModeEnd(Overlay& o, const Json& m, float w, float h) {
    const int outcome = static_cast<int>(m.num("outcome"));
    std::string title;
    std::vector<std::string> lines;
    if (m.str("mode") == "horde") {
        const int survived = static_cast<int>(m.num("survived")), waves = static_cast<int>(m.num("waves"));
        title = outcome == 1 ? "The Hill Holds" : "The Hill Has Fallen";
        lines.push_back(ig::count(survived, "wave", "waves") + " beaten" + (waves ? " of " + std::to_string(waves) : ""));
        lines.push_back(std::to_string(static_cast<int>(m.num("kills"))) + " of the horde slain");
        lines.push_back(clockText(static_cast<int>(m.num("held"))) + " on the hill");
        if (const Json* hero = m.find("hero"); hero && !hero->str("name").empty()) {
            const std::string deeds = "level " + std::to_string(static_cast<int>(hero->num("level"))) + ", " + std::to_string(static_cast<int>(hero->num("kills"))) + " slain by his own hand";
            lines.push_back(hero->str("name") + (hero->flag("alive") ? ": " + deeds : " fell: " + deeds));
        }
    } else if (m.str("mode") == "ctf") {
        title = outcome == 1 ? "Victory" : m.flag("draw") ? "A Draw" : "Defeat";
        for (const Json& t : m.list("teams")) {
            std::string by;
            for (const Json& f : m.list("teams"))
                if (f.num("team") == t.num("takenBy", -1)) by = f.str("name");
            lines.push_back(t.str("name") + (t.flag("flag") ? " kept its flag" : by.empty() ? " lost its flag" : " lost its flag to " + by));
        }
        lines.push_back(clockText(static_cast<int>(m.num("time"))) + " of battle");
    } else {
        const std::vector<Json>& teams = m.list("teams");
        const int target = static_cast<int>(m.num("target"));
        std::string winner;
        for (const Json& t : teams)
            if (t.num("team") == m.num("winner", -1)) winner = t.str("name");
        title = outcome == 1 ? "Victory" : m.flag("draw") ? "A Draw" : "Defeat";
        lines.push_back(winner.empty() ? "No team held longest" : m.str("end") == "hold" ? winner + " held the flag " + clockText(target) : m.str("end") == "time" ? "Time is up. " + winner + " held longest" : winner + " is the last army on the field");
        for (const Json& t : teams) lines.push_back(t.str("name") + ": " + clockText(static_cast<int>(t.num("held"))) + " held" + (t.flag("out") ? ", broke" : ""));
        lines.push_back(clockText(static_cast<int>(m.num("time"))) + " of battle");
    }
    float pw = std::max(460.0f, o.titleWidth(title, 32) + 90);
    for (const std::string& l : lines) pw = std::max(pw, o.width(l, 15) + 90);
    const float ph = 84 + 24 * static_cast<float>(lines.size()) + 68, x = (w - pw) / 2, y0 = std::max(44.0f, (h - ph) / 2 - 30);
    ui::panel(o, x, y0, pw, ph);
    o.title((w - o.titleWidth(title, 32)) / 2, y0 + 26, title, outcome == 1 ? kGold : m.flag("draw") ? kInk : kRed, 32);
    float y = y0 + 80;
    for (const std::string& l : lines) o.text((w - o.width(l, 15)) / 2, y, l, kInk, 15), y += 24;
    const float bw = 160, by = y0 + ph - 54;
    const std::string label[2] = {"Again (Enter)", "Menu (Esc)"};
    for (int k = 0; k < 2; ++k) {
        const float bx = w / 2 + (k ? 8 : -8 - bw);
        ui::button(o, bx, by, bw, 28, label[k], k == 0 || (pointerX_ >= bx && pointerX_ < bx + bw && pointerY_ >= by && pointerY_ < by + 28), false, 14);
        hits_.insert(hits_.begin(), {bx, by, bw, 28, k ? kModeMenu : kModeAgain});
    }
    hits_.insert(hits_.begin() + 2, {x, y0, pw, ph, kTownSwallow});
}

}  // namespace illyria::native
