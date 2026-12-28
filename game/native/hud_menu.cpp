// The menu and its pages, in iron and cloth (widgets.h): the title with its list, the Conquest's setup and its three saved
// wars, the Skirmish's, and the Preferences. Every page is laid out on a sheet of points of its own (Hud::draw fits the
// sheet to the window), and is worked by the mouse or by the arrows, Enter and Esc. The other pages: hud_controls.cpp,
// hud_koth.cpp, hud_horde.cpp, and hud.cpp (the March's camp, the Tactics Lab).

#include <SDL3/SDL.h>

#include <cstdio>

#include "api.h"
#include "audio.h"
#include "hud.h"
#include "hud_parts.h"
#include "illyria/game/words.h"
#include "keymap.h"
#include "store.h"

namespace illyria::native {

namespace ig = illyria::game;
namespace palette = illyria::game::palette;

namespace {

struct Entry {
    const char* name;
    const char* about;
};
constexpr Entry kEntries[kRows] = {
    {"Back to the Game", "The fight waits as you left it."},
    {"Continue", ""},
    {"First Battle", "Start here. Two small armies, a river and a flag, and a word at each step: where to stand, when to shoot, when to cross. About four minutes."},
    {"Conquest", "The war for all Illyria. Eight lords, one island. Hold towns, train armies, march them across the land, and fight every battle yourself, man by man."},
    {"Skirmish", "One battle. Choose the field, the side and the gold, buy your army, and fight."},
    {"The March", "Five battles, one army. The dead stay dead, the living learn their trade, and the purse is small."},
    {"Horde", "Hold the hill. Wave after wave of the Red Hand comes at your line, each worse than the last. Between them, rest and buy more men."},
    {"King of the Hill", "One flag in a ring. Hold the ring alone, longer than the others. Two to four teams."},
    {"Tactics Lab", "Short drills, six or twelve men a side. Each shows one thing about winning a fight."},
    {"Sandbox", "Boulders, powder, storms. Set armies down and break them."},
    {"The Muster Roll", "Every kind of soldier and beast, one at a time and close up: standing, walking, fighting, dying."},
    {"Preferences", "Sound, graphics and the screen."},
    {"Controls", "The mouse, the camera, and which key does what."},
    {"Manual", "The book of the game: every unit, every town, every trick. It opens beside this."},
    {"Quit", "Leave Illyria."},
};

// The Skirmish's fields (the engine's scenario numbers) and purses.
struct SkirmishMap {
    const char* name;
    const char* note;
    bool siege;
};
constexpr int kMapCount = 10;
constexpr SkirmishMap kMaps[kMapCount] = {{"Oakhaven Ford", "Two armies, a river, and an isle between them. Raise your flag on the isle, or rout the foe.", false},
                                  {"A Village Siege", "A palisade, a gate and a courtyard to take, or to hold.", true},
                                  {"A Capital Siege", "Stone walls, towers and a keep.", true},
                                  {"Open Field", "Open ground. No walls to hide behind.", false},
                                  // (from here the battlefields with set pieces, game/src/arenas.cpp)
                                  {"Rockfall Pass", "Boulders on both brows. Hold the heights, or run.", false},
                                  {"Loggers' Hill", "Hold the top and roll the logs down.", false},
                                  {"The Powder Mill", "A yard full of powder. One spark will do.", false},
                                  {"The Standing Stones", "Push the first; the rest follow.", false},
                                  {"The Drowned Road", "One bridge, two fords, logs over both.", false},
                                  {"The Giants' Bowl", "Great boulders on the rim. Stay out of the bottom.", false}};
constexpr int kPurses[] = {100, 200, 300, 450, 600, 900, 1200};
constexpr int kPurseCount = sizeof kPurses / sizeof kPurses[0];
// What the computer does at the setting chosen (Battle::kEasyPursePct, kEasyWaitTicks, aiFight).
constexpr const char* kSkillName[3] = {"Easy", "Normal", "Hard"};
constexpr const char* kSkillLine[3] = {"Less gold; it comes late and piecemeal.", "Your gold; bows first, then one wing.", "A quarter more gold, and quicker."};

// The Preferences' boxes: the renderer's switches (Renderer::Feature), then the window's and the page's own.
enum Extra { kFull = -1, kFollow = -2, kScreen = -3, kStats = -4 };
struct Box {
    int bit;
    const char* name;
};
constexpr Box kBoxes[] = {{4, "Shadows"}, {8, "Sharp shadows"}, {1, "Detailed ground"}, {2, "Grass and flowers"}, {64, "Thick grass"}, {16, "Detail in the distance"}, {32, "Sky, haze and clouds"}, {128, "Film look"},
                          {256, "Soldiers in 3D"}, {kFull, "Full resolution"}, {kFollow, "Resolution follows speed"}, {kScreen, "Full screen"}, {kStats, "Show the frame rate"}};
constexpr int kBoxCount = sizeof kBoxes / sizeof kBoxes[0];
constexpr const char* kDetailName[4] = {"Low", "Medium", "High", "Your own"};
constexpr const char* kDetailLine[4] = {"For an old or a small computer.", "Shadows, grass and sky.", "Everything, for a computer with a good graphics card.", "The boxes as you have set them."};
// The rows the keys step through: the volumes, the detail list, the boxes, then the buttons.
constexpr int kSetDetail = kSoundRows, kSetBox = kSetDetail + 1, kSetControls = kSetBox + kBoxCount, kSetCancel = kSetControls + 1, kSetOk = kSetCancel + 1, kSetRows = kSetOk + 1;

// The Conquest page's rows, for the keys.
enum CqRow { kCqrLord, kCqrHard, kCqrSlot, kCqrColour, kCqrLoad, kCqrBegin, kCqrBack, kCqrRows };

}  // namespace

// The rows on show: with a game in play, the way back to it; without one, the war saved last, if there is one.
bool Hud::menuRowShown(int row) const {
    if (row == kResume) return playing_;
    if (row == kContinue) return !playing_ && slotUsed(slot_);
#ifdef __EMSCRIPTEN__
    if (row == kQuit) return false;  // (a page is closed by the browser)
#else
    if (row == kManual) return false;  // (the book is on the site)
#endif
    return row >= 0 && row < kRows;
}

Hud::Rect Hud::page(Overlay& o, float w, float h, float pw, float ph, const std::string& title, float above) {
    if (const float most = std::min(winW_ / (pw + 16), winH_ / (ph + above + 16)); most < menuZoom_) zoomTo(o, most), w = winW_ / most, h = winH_ / most;
    if (playing_) ui::dim(o, w, h);
    else ui::backdrop(o, w, h);
    o.text(8, 7, illyria_version_label(), kInk, 11);
    const float x = (w - pw) / 2, y = (h - ph + above) / 2;
    ui::panel(o, x, y, pw, ph);
    if (!title.empty()) o.title(x + 28, y + 22, title, kOrange, 23);
    return {x, y, pw, ph, 0};
}

void Hud::dialRow(Overlay& o, float x, float y, float w, float h, float valueX, const std::string& name, const std::string& value, bool on, int row, int less, int more) {
    if (on) ui::chosen(o, x, y, w, h);
    else if (over(x, y, w, h)) ui::hover(o, x, y, w, h);
    const Colour ink = on ? ui::kDark : kInk, mark = on ? ui::kDark : kOrange;
    const float ty = y + h / 2 - 7.5f, my = y + h / 2;
    o.text(x + 10, ty, name, on ? ui::kDark : kDim, 15);
    const auto arrow = [&](float ax, float dir) { o.triangle(ax + 4.5f * dir, my, mark, ax - 4.5f * dir, my - 5.5f, mark, ax - 4.5f * dir, my + 5.5f, mark); };
    arrow(valueX, -1);
    arrow(x + w - 14, 1);
    o.text(valueX + 16, ty, value, ink, fit(o, value, 15, x + w - 28 - valueX - 16));
    hits_.push_back({valueX - 10, y, 22, h, less});
    hits_.push_back({x + w - 28, y, 28, h, more});
    hits_.push_back({x, y, w, h, row});  // (last: Hud::click takes the first that holds the point)
}

void Hud::pageButton(Overlay& o, float x, float y, float w, const std::string& label, int what, bool lit, bool off) {
    ui::button(o, x, y, w, 26, label, lit || (!off && over(x, y, w, 26)), off);
    if (!off) hits_.push_back({x, y, w, 26, what});
}

bool Hud::over(float x, float y, float w, float h) const {
    if (!pointerMoved_) return false;
    const float px = pointerX_ / menuZoom_, py = pointerY_ / menuZoom_;
    return px >= x && py >= y && px < x + w && py < y + h;
}

// The palette's twelve, a ring on the one worn (the lord's own, if none is chosen).
void Hud::drawSwatches(Overlay& o, float x, float y, float w, int across) {
    const float step = w / static_cast<float>(across), side = step - 7;
    const int worn = colour_ >= 0 ? colour_ : lord_;
    for (int i = 0; i < palette::kSwatches; ++i) {
        const float sx = x + step * static_cast<float>(i % across), sy = y + 26 * static_cast<float>(i / across);
        o.rect(sx, sy, side, 19, swatchColour(i));
        o.shade(sx, sy, side, 7, rgba(0xFFFFFF, 60), rgba(0xFFFFFF, 0));
        o.frame(sx - 1, sy - 1, side + 2, 21, 1, rgba(0x000000, 220));
        if (i == worn) o.frame(sx - 3, sy - 3, side + 6, 25, 2, rgba(0xEFE8D6));
        hits_.push_back({sx, sy, side, 19, kSwatchHit + i});
    }
}

void Hud::pickSwatch(int i) {
    colour_ = i == lord_ ? -1 : i;  // (the lord's own is no choice)
    saveSettings();
}

void Hud::drawMenu(Overlay& o, float w, float h) {
    if (settingsPage_) return drawSettings(o, w, h);
    if (conquestPage_) return drawConquestPage(o, w, h);
    if (controlsPage_) return drawControls(o, w, h);
    if (labPage_) return drawLabList(o, w, h);
    if (kothPage_) return drawKothPage(o, w, h);
    if (hordePage_) return drawHordePage(o, w, h);
    if (marchPage_) return drawMarch(o, w, h);
    if (skirmishPage_) return drawSkirmish(o, w, h);

    std::vector<int> rows;
    for (int r = 0; r < kRows; ++r)
        if (menuRowShown(r)) rows.push_back(r);
    if (!menuRowShown(row_)) row_ = rows.front();
    constexpr float kButton = 28, kStep = 33, pw = 690;
    const float ph = 96 + kStep * static_cast<float>(rows.size());
    // The name stands over the panel, as over a gate.
    const std::string name = "The High Lords of Illyria";
    const Rect p = page(o, w, h, pw, ph, "", 84);
    const float size = 37;
    o.title(p.x + (pw - o.titleWidth(name, size)) / 2, p.y - 60, name, rgba(0xE08A2C), size);
    float y = p.y + 34;
    const float bx = p.x + 32, bw = 250;
    for (const int r : rows) {
        const bool lit = r == row_ || over(bx, y, bw, kButton);
        ui::button(o, bx, y, bw, kButton, kEntries[r].name, lit, false, 16);
        hits_.push_back({bx, y, bw, kStep, r});
        if (over(bx, y, bw, kButton)) hoverRow_ = r;
        y += kStep;
    }
    // What the row is, beside the list.
    const int shown = hoverRow_ >= 0 ? hoverRow_ : row_;
    const float sx = bx + bw + 26, sw = p.x + pw - 32 - sx, sy = p.y + 34, sh = kStep * static_cast<float>(rows.size()) - 5;
    ui::section(o, sx, sy, sw, sh);
    o.title(sx + 16, sy + 14, kEntries[shown].name, kOrange, 19);
    std::string about = kEntries[shown].about;
    if (shown == kContinue) about = "Your war goes on: " + slotAbout(slot_) + ".";
    float ty = paragraph(o, sx + 16, sy + 46, sw - 32, about, kInk, 14, 20);
    if (!error_.empty()) paragraph(o, sx + 16, ty + 12, sw - 32, error_, kRed, 14, 20);
    const std::string keys = "Arrows and Enter, or the mouse";
    o.text(p.x + 34, p.y + ph - 36, keys, kDim, 11);
    const std::string help = "In a fight, " + keyNow(SDL_SCANCODE_SLASH) + " shows the keys";
    o.text(p.x + pw - 34 - o.width(help, 11), p.y + ph - 36, help, kDim, 11);
}

// --- The Conquest: who you are, who is against you, how hard, your colour, and which of the three wars kept here it is ---

std::string Hud::slotPath(int slot, bool about) const {
    if (savePath_.empty()) return "";
    std::string path = savePath_;
    const size_t dot = path.rfind('.');
    if (slot > 0) path.insert(dot == std::string::npos ? path.size() : dot, std::to_string(slot + 1));  // (the first keeps the old name: campaign.save)
    return about ? path + ".about" : path;
}

bool Hud::slotUsed(int slot) const {
    std::string text;
    const std::string path = slotPath(slot);
    return !path.empty() && storeRead(path, text) && text.size() > 2;
}

std::string Hud::slotAbout(int slot) const {
    if (!slotUsed(slot)) return "Empty";
    std::string text;
    if (!storeRead(slotPath(slot, true), text) || text.empty()) return "A war under way";
    return text.substr(0, text.find('\n'));
}

void Hud::conquestOpen() {
    conquestPage_ = true;
    cqRow_ = kCqrBegin;
    sure_ = -1;
    error_.clear();
    // On a slot that is free, if there is one: a new war should not ask to bury an old one.
    if (slotUsed(slot_))
        for (int k = 0; k < kSaveSlots; ++k)
            if (!slotUsed(k)) {
                slotPick_ = k;
                return;
            }
    slotPick_ = slot_;
}

void Hud::conquestBegin(bool load) {
    const bool live = fightLive(), over = !load && slotUsed(slotPick_);
    if (load && !slotUsed(slotPick_)) return;
    const int ask = load ? 1000 : 1001;
    if ((live || over) && sure_ != ask) {
        sure_ = ask;
        error_ = over ? "A new war takes the place of the one kept there. Press Begin again to go ahead." : "That ends the game you are in. Press it again to go ahead.";
        return;
    }
    sure_ = -1;
    char buf[160];
    std::string save;
    if (load && !loadSave(slotPick_, save)) return;
    slot_ = slotPick_;
    saveSettings();
    conquestPage_ = false;
    if (load) {
        start("conquest", "{\"save\":\"" + save + "\",\"speed\":1}");
        return;
    }
    std::snprintf(buf, sizeof buf, "{\"hard\":%d,\"player\":%d,\"enemies\":%d,\"speed\":1}", hard_ ? 1 : 0, lord_, foes_ & ~(1 << lord_) & 0xFF);
    start("conquest", buf);
}

void Hud::conquestKey(Key k) {
    const int by = k == Key::Left ? -1 : 1;
    if (k == Key::Up || k == Key::Down) sure_ = -1, error_.clear();
    switch (k) {
        case Key::Up: cqRow_ = (cqRow_ + kCqrRows - 1) % kCqrRows; break;
        case Key::Down: cqRow_ = (cqRow_ + 1) % kCqrRows; break;
        case Key::Left: case Key::Right:
            if (cqRow_ == kCqrLord) leadAs((lord_ + 8 + by) % 8);
            else if (cqRow_ == kCqrHard) hard_ = !hard_;
            else if (cqRow_ == kCqrSlot) slotPick_ = (slotPick_ + kSaveSlots + by) % kSaveSlots, sure_ = -1;
            else if (cqRow_ == kCqrColour) menuCycleColour(by);
            else cqRow_ = std::clamp(cqRow_ + by, static_cast<int>(kCqrLoad), static_cast<int>(kCqrBack));
            break;
        case Key::Enter:
            if (cqRow_ == kCqrBack) conquestPage_ = false, error_.clear();
            else conquestBegin(cqRow_ == kCqrLoad);
            break;
        case Key::Back: conquestPage_ = false, error_.clear(); break;
    }
}

void Hud::leadAs(int lord) {
    lord_ = lord;
    foes_ &= ~(1 << lord_);
}

void Hud::conquestClick(int what) {
    if (what >= kCqLord && what < kCqLord + 8) cqRow_ = kCqrLord, leadAs(what - kCqLord);
    else if (what >= kCqFoe && what < kCqFoe + 8) menuDigit(what - kCqFoe + 1);
    else if (what == kCqAll) foes_ = 0xFF & ~(1 << lord_);
    else if (what == kCqNone) foes_ = 0;
    else if (what >= kCqHard && what < kCqHard + 2) cqRow_ = kCqrHard, hard_ = what > kCqHard;
    else if (what >= kCqSlot && what < kCqSlot + kSaveSlots) cqRow_ = kCqrSlot, slotPick_ = what - kCqSlot, sure_ = -1, error_.clear();
    else if (what >= kSwatchHit && what < kSwatchHit + palette::kSwatches) pickSwatch(what - kSwatchHit);
    else if (what >= kCqRow && what < kCqRow + kCqrRows) cqRow_ = what - kCqRow, conquestKey(Key::Enter);
}

// A row of a list: the pale bar when it is the one chosen.
void Hud::listRow(Overlay& o, float x, float y, float w, float h, const std::string& name, const std::string& right, bool on, bool off, int what, float size) {
    if (on) ui::chosen(o, x, y, w, h);
    else if (!off && over(x, y, w, h)) ui::hover(o, x, y, w, h);
    const float ty = y + (h - size) / 2 - 0.5f, rs = size - 1.5f, rw = right.empty() ? 0 : o.width(right, rs) + 8;
    o.text(x + 7, ty, name, on ? ui::kDark : off ? kOff : kInk, fit(o, name, size, w - 14 - rw));
    if (!right.empty()) o.text(x + w - 7 - o.width(right, rs), ty + 1, right, on ? ui::kDarkDim : kDim, rs);
    if (!off && what >= 0) hits_.push_back({x, y, w, h, what});
}

void Hud::drawConquestPage(Overlay& o, float w, float h) {
    constexpr float pw = 856, ph = 560, kRow = 23;
    const Rect p = page(o, w, h, pw, ph, "Conquest of Illyria");
    const float top = p.y + 62, c1 = p.x + 28, w1 = 262, c2 = c1 + w1 + 18, w2 = 258, c3 = c2 + w2 + 18, w3 = p.x + pw - 28 - c3;
    const auto ring = [&](int row, float x, float y, float rw, float rh) {
        if (cqRow_ == row) ui::focus(o, x - 4, y - 4, rw + 8, rh + 8);
    };
    // You lead.
    o.title(c1, top, "You Lead", kOrange, 17);
    ui::section(o, c1, top + 24, w1, kRow * 8 + 102);
    ui::well(o, c1 + 10, top + 34, w1 - 20, kRow * 8);
    for (int i = 0; i < 8; ++i) listRow(o, c1 + 10, top + 34 + kRow * static_cast<float>(i), w1 - 20, kRow, kLords[i].name, "", i == lord_, false, kCqLord + i);
    ring(kCqrLord, c1 + 10, top + 34, w1 - 20, kRow * 8);
    {
        float y = top + 34 + kRow * 8 + 12;
        o.text(c1 + 14, y, std::string("From ") + kLords[lord_].hero + ".", kDim, 13);
        paragraph(o, c1 + 14, y + 20, w1 - 28, kLords[lord_].note, kInk, 13, 18);
    }
    // Against you.
    o.title(c2, top, "Against You", kOrange, 17);
    ui::section(o, c2, top + 24, w2, kRow * 8 + 102);
    int foes = 0;
    for (int i = 0; i < 8; ++i) {
        const float y = top + 36 + kRow * static_cast<float>(i);
        const bool me = i == lord_, in = !me && (foes_ >> i & 1);
        foes += in;
        if (!me && over(c2 + 6, y - 3, w2 - 12, kRow)) ui::hover(o, c2 + 6, y - 3, w2 - 12, kRow);
        ui::check(o, c2 + 12, y + 1, in, me);
        o.text(c2 + 36, y + 2, kLords[i].name, me ? kOff : in ? kInk : kDim, 14);
        if (!me) hits_.push_back({c2 + 6, y - 3, w2 - 12, kRow, kCqFoe + i});
    }
    o.text(c2 + 12, top + 34 + kRow * 8 + 14, foes == 0 ? "Nobody. The land is empty but for free towns." : ig::count(foes, "lord", "lords") + " in the war (keys 1 to 8).", foes ? kDim : kRed, foes ? 13.0f : 11.5f);
    pageButton(o, c2 + 12, top + 34 + kRow * 8 + 40, 108, "All", kCqAll);
    pageButton(o, c2 + w2 - 120, top + 34 + kRow * 8 + 40, 108, "None", kCqNone);
    // How hard.
    o.title(c3, top, "Difficulty Level", kOrange, 17);
    ui::section(o, c3, top + 24, w3, 126);
    ui::well(o, c3 + 10, top + 34, w3 - 20, kRow * 2);
    for (int i = 0; i < 2; ++i) listRow(o, c3 + 10, top + 34 + kRow * static_cast<float>(i), w3 - 20, kRow, i ? "Hard" : "Easy", "", (hard_ ? 1 : 0) == i, false, kCqHard + i);
    ring(kCqrHard, c3 + 10, top + 34, w3 - 20, kRow * 2);
    paragraph(o, c3 + 14, top + 34 + kRow * 2 + 12, w3 - 28, hard_ ? "Warlords: every trick they know, and no mercy." : "Knights: slow, careless and short of gold.", kInk, 13, 18);
    // Your colour.
    o.title(c3, top + 164, "Your Colour", kOrange, 17);
    ui::section(o, c3, top + 188, w3, kRow * 8 + 126 - 188 + 40 + 62 - 62);
    drawSwatches(o, c3 + 14, top + 202, w3 - 21, 6);
    ring(kCqrColour, c3 + 10, top + 198, w3 - 20, 54);
    // Which war of the three.
    const float by = top + 34 + kRow * 8 + 108;
    o.title(c1, by, "Wars Kept Here", kOrange, 17);
    ui::section(o, c1, by + 24, w1 + 18 + w2, kRow * kSaveSlots + 20);
    ui::well(o, c1 + 10, by + 34, w1 + w2 - 2, kRow * kSaveSlots);
    for (int k = 0; k < kSaveSlots; ++k) listRow(o, c1 + 10, by + 34 + kRow * static_cast<float>(k), w1 + w2 - 2, kRow, std::to_string(k + 1) + ".  " + slotAbout(k), k == slot_ && slotUsed(k) ? "played last" : "", k == slotPick_, false, kCqSlot + k);
    ring(kCqrSlot, c1 + 10, by + 34, w1 + w2 - 2, kRow * kSaveSlots);
    const bool used = slotUsed(slotPick_);
    pageButton(o, c3, by + 24, w3, "Go On with This War", kCqRow + kCqrLoad, cqRow_ == kCqrLoad, !used);
    pageButton(o, c3, by + 58, w3, used ? "Begin a New War Here" : "Begin the War", kCqRow + kCqrBegin, cqRow_ == kCqrBegin);
    pageButton(o, c3 + w3 - 110, by + 92, 110, "Back", kCqRow + kCqrBack, cqRow_ == kCqrBack);
    if (!error_.empty()) o.text(c1, p.y + ph - 32, error_, kRed, fit(o, error_, 13, pw - 56));
}

// --- The Skirmish: the field, the side, the gold, how hard, and the army bought ------------------------------------------

void Hud::skirmishOpen() {
    if (offers_.empty()) {
        Json list;
        Json::parse(illyria_skirmish_offers(), list);
        for (const Json& j : list.items) {
            offers_.push_back({static_cast<int>(j.num("type")), j.str("name"), static_cast<int>(j.num("price")), static_cast<int>(j.num("men")), static_cast<int>(j.num("cap"))});
            // (Its fire option, a row of its own under it: how many of those squads carry it.)
            if (j.num("fire") > 0) offers_.push_back({static_cast<int>(j.num("type")), j.str("fireLine"), static_cast<int>(j.num("fire")), 0, 0, true});
        }
        bought_.assign(offers_.size(), 0);
    }
    skirmishPage_ = true;
    skRow_ = 0, skScroll_ = 0;
    skirmishFill();
}

void Hud::skirmishFill() {
    bought_.assign(offers_.size(), 0);
    std::istringstream army(illyria_skirmish_buy(kPurses[skGold_], 1));
    for (std::string item; std::getline(army, item, ',');) {
        const size_t colon = item.find(':');
        if (colon == std::string::npos) continue;
        // ("type:squads" plain, "typef:squads" with the fire option: those count on both rows.)
        const bool fire = colon > 0 && item[colon - 1] == 'f';
        for (size_t i = 0; i < offers_.size(); ++i)
            if (offers_[i].type == std::atoi(item.c_str()) && (fire || !offers_[i].fire)) bought_[i] += std::atoi(item.c_str() + colon + 1);
    }
}

int Hud::skirmishSpent() const {
    int gold = 0;
    for (size_t i = 0; i < offers_.size(); ++i) gold += bought_[i] * offers_[i].price;
    return gold;
}

void Hud::skirmishStep(int row, int by) {
    const int units = static_cast<int>(offers_.size());
    if (skMarch_ && row < 2) return;  // (a march's five battles and their sides are the march's)
    if (row == 0) {
        skMap_ = (skMap_ + by + kMapCount) % kMapCount;
        if (!kMaps[skMap_].siege) skDefend_ = false;
    } else if (row == 1) {
        if (kMaps[skMap_].siege) skDefend_ = !skDefend_;
    } else if (row == 2) {
        skGold_ = std::clamp(skGold_ + by, 0, kPurseCount - 1);
        skirmishFill();
    } else if (row == 3) {
        skSkill_ = (skSkill_ + (by < 0 ? 2 : 1)) % 3;
    } else if (row < 4 + units) {
        const size_t i = static_cast<size_t>(row - 4);
        // (The fire option's row counts squads of the row above it: never more than are bought.)
        const bool room = !offers_[i].fire || (i > 0 && bought_[i] < bought_[i - 1]);
        if (by > 0 && room && skirmishSpent() + offers_[i].price <= kPurses[skGold_] && (offers_[i].cap == 0 || bought_[i] < offers_[i].cap)) ++bought_[i];
        else if (by < 0 && bought_[i] > 0) --bought_[i];
        if (!offers_[i].fire && i + 1 < offers_.size() && offers_[i + 1].fire) bought_[i + 1] = std::min(bought_[i + 1], bought_[i]);
    }
}

void Hud::skirmishStart() {
    std::string army;
    for (size_t i = 0; i < offers_.size(); ++i) {
        // (A kind's squads with the fire option are its own item, "typef:squads"; the rest of them plain.)
        const int with = !offers_[i].fire && i + 1 < offers_.size() && offers_[i + 1].fire ? bought_[i + 1] : 0;
        const int n = offers_[i].fire ? bought_[i] : bought_[i] - with;
        if (n > 0) army += (army.empty() ? "" : ",") + std::to_string(offers_[i].type) + (offers_[i].fire ? "f:" : ":") + std::to_string(n);
    }
    if (army.empty()) {
        error_ = "Buy at least one squad.";
        return;
    }
    char buf[400];
    skirmishPage_ = false;
    if (skMarch_) {
        std::snprintf(buf, sizeof buf, "{\"hard\":%d,\"deploy\":1,\"army\":\"%s\"}", skSkill_ > 0 ? 1 : 0, army.c_str());
        marchSaved_ = -1;
        start("march", buf);
        return;
    }
    std::snprintf(buf, sizeof buf, "{\"scenario\":%d,\"budget\":%d,\"defend\":%d,\"hard\":%d,\"deploy\":1,\"army\":\"%s\"}", skMap_, kPurses[skGold_], skDefend_ ? 1 : 0, skSkill_, army.c_str());
    start("skirmish", buf);
}

void Hud::skirmishKey(Key k) {
    const int rows = skirmishRows(), units = static_cast<int>(offers_.size());
    error_.clear();
    switch (k) {
        case Key::Up: skRow_ = (skRow_ + rows - 1) % rows; break;
        case Key::Down: skRow_ = (skRow_ + 1) % rows; break;
        case Key::Left: skirmishStep(skRow_, -1); break;
        case Key::Right: skirmishStep(skRow_, 1); break;
        case Key::Enter:
            if (skRow_ == 4 + units) skirmishStart();
            else if (skRow_ == 5 + units) skirmishPage_ = false;
            else skirmishStep(skRow_, 1);
            break;
        case Key::Back: skirmishPage_ = false; break;
    }
    // The army's list turns to the row the keys are on.
    if (const int at = skRow_ - 4; at >= 0 && at < units) skScroll_ = std::clamp(skScroll_, std::max(0, at - kSkShown + 1), at);
}

void Hud::skirmishClick(int what) {
    const int units = static_cast<int>(offers_.size());
    error_.clear();
    if (what >= kSkRow && what < kSkArrow) {
        skRow_ = what - kSkRow;
        if (skRow_ == 4 + units) skirmishStart();
        else if (skRow_ == 5 + units) skirmishPage_ = false;
    } else if (what >= kSkArrow && what < kSkMap) {
        skRow_ = (what - kSkArrow) / 2;
        skirmishStep(skRow_, (what - kSkArrow) % 2 ? 1 : -1);
    } else if (what >= kSkMap && what < kSkMap + kMapCount) {
        skRow_ = 0;
        skMap_ = what - kSkMap;
        if (!kMaps[skMap_].siege) skDefend_ = false;
    } else if (what >= kSkSide && what < kSkSide + 2) {
        skRow_ = 1, skDefend_ = what > kSkSide;
    } else if (what >= kSkSkill && what < kSkSkill + 3) {
        skRow_ = 3, skSkill_ = what - kSkSkill;
    } else if (what == kSkUp || what == kSkDown) {
        skScroll_ = std::clamp(skScroll_ + (what == kSkUp ? -1 : 1), 0, std::max(0, units - kSkShown));
    } else if (what >= kSwatchHit && what < kSwatchHit + palette::kSwatches) {
        pickSwatch(what - kSwatchHit);
    }
}

void Hud::drawSkirmish(Overlay& o, float w, float h) {
    constexpr float pw = 856, ph = 580, kRow = 22;
    const Rect p = page(o, w, h, pw, ph, skMarch_ ? "The March" : "Skirmish");
    const int units = static_cast<int>(offers_.size());
    const SkirmishMap& map = kMaps[skMap_];
    const float top = p.y + 60, c1 = p.x + 28, w1 = 300, c2 = c1 + w1 + 20, w2 = p.x + pw - 28 - c2;
    const auto ring = [&](int row, float x, float y, float rw, float rh) {
        if (skRow_ == row) ui::focus(o, x - 4, y - 4, rw + 8, rh + 8);
    };
    float y = top;
    if (skMarch_) {
        o.title(c1, y, "Five Battles", kOrange, 17);
        ui::section(o, c1, y + 24, w1, 306);
        float ty = y + 38;
        static const char* const kStage[5] = {"Open field", "A village's walls", "Oakhaven Ford", "A siege, from within", "The capital"};
        for (int i = 0; i < 5; ++i, ty += 21) o.text(c1 + 16, ty, std::to_string(i + 1) + ".  " + kStage[i], kInk, 14);
        paragraph(o, c1 + 16, ty + 12, w1 - 32, "The army is bought once. The living go on to the next battle, wiser; the dead do not. A lord and three magi march with you. They, and dwarves, are never replaced.", kDim, 13, 18);
        y += 344;
    } else {
        o.title(c1, y, "Battlefield", kOrange, 17);
        ui::section(o, c1, y + 24, w1, kRow * kMapCount + 86);
        ui::well(o, c1 + 10, y + 34, w1 - 20, kRow * kMapCount);
        for (int i = 0; i < kMapCount; ++i) listRow(o, c1 + 10, y + 34 + kRow * static_cast<float>(i), w1 - 20, kRow, kMaps[i].name, "", i == skMap_, false, kSkMap + i);
        ring(0, c1 + 10, y + 34, w1 - 20, kRow * kMapCount);
        const float ny = y + 34 + kRow * kMapCount + 12;
        if (map.siege) {  // which side of the wall
            const float bw = (w1 - 28) / 2;
            for (int i = 0; i < 2; ++i) {
                const float bx = c1 + 10 + (bw + 8) * static_cast<float>(i);
                ui::check(o, bx + 4, ny + 6, skDefend_ == (i == 1));
                o.text(bx + 26, ny + 7, i ? "Hold the walls" : "Storm the walls", skDefend_ == (i == 1) ? kInk : kDim, 13);
                hits_.push_back({bx, ny, bw, 28, kSkSide + i});
            }
            ring(1, c1 + 10, ny + 1, w1 - 20, 24);
        } else {
            paragraph(o, c1 + 14, ny, w1 - 28, map.note, skRow_ == 1 ? kOrange : kInk, 13, 17);
        }
        y += 24 + kRow * kMapCount + 86 + 14;
    }
    o.title(c1, y, "Difficulty Level", kOrange, 17);
    ui::section(o, c1, y + 24, w1, 76);
    for (int i = 0; i < 3; ++i) {
        const float bx = c1 + 10 + (w1 - 20) / 3 * static_cast<float>(i), bw = (w1 - 20) / 3;
        if (i == skSkill_) ui::chosen(o, bx, y + 34, bw, kRow);
        else ui::well(o, bx, y + 34, bw, kRow);
        o.text(bx + (bw - o.width(kSkillName[i], 14)) / 2, y + 37, kSkillName[i], i == skSkill_ ? ui::kDark : kInk, 14);
        hits_.push_back({bx, y + 34, bw, kRow, kSkSkill + i});
    }
    ring(3, c1 + 10, y + 34, w1 - 20, kRow);
    o.text(c1 + 14, y + 68, kSkillLine[std::clamp(skSkill_, 0, 2)], kInk, fit(o, kSkillLine[std::clamp(skSkill_, 0, 2)], 13, w1 - 28));

    // The army.
    const int purse = kPurses[skGold_], left = purse - skirmishSpent();
    o.title(c2, top, "Your Army", kOrange, 17);
    ui::section(o, c2, top + 24, w2, kRow * kSkShown + 64);
    {
        // The purse: a wedge as the volumes are, and the gold left.
        const float gy = top + 36;
        o.text(c2 + 14, gy, "Gold", kInk, 14);
        ui::slider(o, c2 + 58, gy, 170, static_cast<float>(skGold_) / static_cast<float>(kPurseCount - 1));
        hits_.push_back({c2 + 54, gy - 4, 89, 24, kSkArrow + 4});
        hits_.push_back({c2 + 143, gy - 4, 89, 24, kSkArrow + 5});
        ring(2, c2 + 58, gy - 1, 170, 16);
        const std::string say = std::to_string(left) + " of " + std::to_string(purse) + " left";
        o.text(c2 + 246, gy, say, left == 0 ? kDim : kGold, 14);
    }
    const float ly = top + 62, lw = w2 - 20 - ui::kBar;
    ui::well(o, c2 + 10, ly, w2 - 20, kRow * kSkShown);
    skScroll_ = std::clamp(skScroll_, 0, std::max(0, units - kSkShown));
    skListX_ = c2 + 10, skListY_ = ly, skListW_ = w2 - 20, skListH_ = kRow * kSkShown;
    for (int k = 0; k < kSkShown && k + skScroll_ < units; ++k) {
        const int i = k + skScroll_, r = 4 + i;
        const Offer& of = offers_[static_cast<size_t>(i)];
        const bool on = r == skRow_;
        const int n = bought_[static_cast<size_t>(i)];
        const float x = c2 + 10, ry = ly + kRow * static_cast<float>(k);
        const bool dear = n == 0 && of.price > left;
        if (on) ui::chosen(o, x, ry, lw, kRow);
        else if (over(x, ry, lw, kRow)) ui::hover(o, x, ry, lw, kRow);
        const Colour ink = on ? ui::kDark : n > 0 ? kInk : dear ? kOff : kDim, faint = on ? ui::kDarkDim : dear ? kOff : kDim;
        const float cx = x + lw - 86;
        const std::string name = of.fire ? "with " + of.name : of.name;
        std::string info = of.fire ? "" : ig::count(of.men, "man", "men") + ", " + std::to_string(of.price) + " gold" + (of.cap > 0 ? " (" + std::to_string(of.cap) + " at most)" : "");
        const float ix = x + 168;
        o.text(x + (of.fire ? 22 : 7), ry + 3, name, ink, fit(o, name, of.fire ? 12.5f : 14, (of.fire ? cx - 8 : ix - 6) - x - (of.fire ? 22 : 7)));
        if (!info.empty()) o.text(ix, ry + 4, info, faint, fit(o, info, 12.5f, cx - ix - 8));
        // less, how many, more
        const auto arrow = [&](float ax, bool more, bool can) {
            const Colour c = can ? (on ? ui::kDark : kOrange) : (on ? rgba(0x8A8470) : rgba(0x4A4438));
            const float d = more ? 4.0f : -4.0f, ay = ry + kRow / 2;
            o.triangle(ax + d, ay, c, ax - d, ay - 5, c, ax - d, ay + 5, c);
        };
        arrow(cx + 12, false, n > 0);
        arrow(cx + 72, true, of.price <= left);
        const std::string count = std::to_string(n);
        o.text(cx + 42 - o.width(count, 14) / 2, ry + 3, count, ink, 14);
        hits_.push_back({cx, ry, 28, kRow, kSkArrow + 2 * r});
        hits_.push_back({cx + 56, ry, 30, kRow, kSkArrow + 2 * r + 1});
        hits_.push_back({x, ry, lw, kRow, kSkRow + r});
    }
    const float sx = c2 + 10 + lw;
    ui::scrollbar(o, sx, ly, kRow * kSkShown, units > kSkShown ? static_cast<float>(skScroll_) / static_cast<float>(units - kSkShown) : 0, units > kSkShown ? static_cast<float>(kSkShown) / static_cast<float>(units) : 1);
    hits_.push_back({sx, ly, ui::kBar, kRow * kSkShown / 2, kSkUp});
    hits_.push_back({sx, ly + kRow * kSkShown / 2, ui::kBar, kRow * kSkShown / 2, kSkDown});
    const float cy = top + 24 + kRow * kSkShown + 64 + 14;
    o.title(c2, cy, "Your Colour", kOrange, 17);
    drawSwatches(o, c2 + 4, cy + 28, 156, 6);
    const float bx = p.x + pw - 28;
    pageButton(o, bx - 200, p.y + ph - 48, 200, skMarch_ ? "Begin the March" : "To Battle", kSkRow + 4 + units, skRow_ == 4 + units);
    pageButton(o, bx - 308, p.y + ph - 48, 96, "Back", kSkRow + 5 + units, skRow_ == 5 + units);
    if (!error_.empty()) o.text(bx - o.width(error_, 14), p.y + ph - 74, error_, kRed, 14);
}

// --- The Preferences -----------------------------------------------------------------------------------------------------

int Hud::detail() const {
    for (int i = 0; i < 3; ++i)
        if (gfx_ == illyria_graphics_preset(i)) return i;
    return 3;
}

void Hud::applyGraphics() {
    illyria_set_dynamic_resolution(gfxFollow_ ? 1 : 0);
    illyria_set_graphics(gfx_, gfxFull_ ? 3.0 : 2.0);  // (not full: up to two pixels a point, as the frame rate allows)
}

void Hud::settingsOpen() {
    settingsPage_ = true;
    settingsWere_ = settingsText();
    setRow_ = 0;
    error_.clear();
}

void Hud::settingsClose(bool keep) {
    if (!keep) {
        const bool full = fullScreenNow();
        loadSettings(settingsWere_);
        applyGraphics();
        if (controls().fullScreen != full) controls().fullScreen = full, toggleFullScreen();
    }
    settingsPage_ = false;
    saveSettings();
}

bool Hud::boxOn(int bit) const {
    switch (bit) {
        case kFull: return gfxFull_;
        case kFollow: return gfxFollow_;
        case kScreen: return fullScreenNow();
        case kStats: return showStats_;
        default: return (gfx_ & bit) != 0;
    }
}

void Hud::settingsAct(int row, int by) {
    if (row < kSoundRows) {
        if (by) setVolume(row, audio::volume(static_cast<audio::Bus>(row)) + 0.1f * static_cast<float>(by));
    } else if (row == kSetDetail) {
        const int at = detail(), to = at == 3 ? 2 : (at + (by < 0 ? 2 : 1)) % 3;
        gfx_ = illyria_graphics_preset(to);
        applyGraphics();
    } else if (row < kSetControls) {
        const int bit = kBoxes[row - kSetBox].bit;
        if (bit == kFull) gfxFull_ = !gfxFull_;
        else if (bit == kFollow) gfxFollow_ = !gfxFollow_;
        else if (bit == kScreen) toggleFullScreen();
        else if (bit == kStats) showStats_ = !showStats_;
        else gfx_ ^= bit;
        if (bit != kScreen && bit != kStats) applyGraphics();
    }
    saveSettings();
}

void Hud::settingsKey(Key k) {
    switch (k) {
        case Key::Up: setRow_ = (setRow_ + kSetRows - 1) % kSetRows; break;
        case Key::Down: setRow_ = (setRow_ + 1) % kSetRows; break;
        case Key::Left: settingsAct(setRow_, -1); break;
        case Key::Right: settingsAct(setRow_, 1); break;
        case Key::Enter:
            if (setRow_ == kSetControls) controlsOpen(), settingsPage_ = false, fromSettings_ = true;
            else if (setRow_ >= kSetCancel) settingsClose(setRow_ == kSetOk);
            else if (setRow_ >= kSetDetail) settingsAct(setRow_, 1);
            break;
        case Key::Back: settingsClose(true); break;
    }
}

void Hud::settingsClick(int what, float x) {
    if (what < kSetRow) return;
    const int row = what - kSetRow;
    if (row < kSoundRows) {
        setRow_ = row, slide_ = row;
        slideTo(x);
    } else if (row >= 100 && row < 103) {
        setRow_ = kSetDetail;
        gfx_ = illyria_graphics_preset(row - 100);
        applyGraphics();
        saveSettings();
    } else if (row < kSetRows) {
        setRow_ = row;
        settingsKey(Key::Enter);
    }
}

// A volume's knob under the pointer, at x of the page.
void Hud::slideTo(float x) {
    if (slide_ >= 0) setVolume(slide_, (x - slideX_ - 6.5f) / (slideW_ - 13));
}

void Hud::setVolume(int row, float v) {
    audio::setVolume(static_cast<audio::Bus>(row), std::round(std::clamp(v, 0.0f, 1.0f) * 50) / 50);
    saveSettings();
}

void Hud::drawSettings(Overlay& o, float w, float h) {
    constexpr float pw = 800, ph = 500, kRow = 23;
    const Rect p = page(o, w, h, pw, ph, "Preferences");
    const float top = p.y + 60, c1 = p.x + 28, w1 = 340, c2 = c1 + w1 + 22, w2 = p.x + pw - 28 - c2;
    o.title(c1, top, "Sound", kOrange, 18);
    ui::section(o, c1, top + 25, w1, 136);
    slideX_ = c1 + 108, slideW_ = 170;
    for (int i = 0; i < kSoundRows; ++i) {
        const float y = top + 40 + 29 * static_cast<float>(i), v = audio::volume(static_cast<audio::Bus>(i));
        const std::string name = std::string(kVolumeName[i]) + ":";
        o.text(c1 + 96 - o.width(name, 14), y, name, kInk, 14);
        ui::slider(o, slideX_, y, slideW_, v);
        const std::string much = std::to_string(static_cast<int>(std::lround(v * 100)));
        o.text(c1 + w1 - 14 - o.width(much, 13), y + 1, much, kDim, 13);
        if (setRow_ == i) ui::focus(o, slideX_ - 6, y - 5, slideW_ + 12, 24);
        hits_.push_back({slideX_ - 6, y - 6, slideW_ + 12, 27, kSetRow + i});
    }
    const float dy = top + 176;
    o.title(c1, dy, "Detail", kOrange, 18);
    ui::section(o, c1, dy + 25, w1, kRow * 4 + 54);
    ui::well(o, c1 + 10, dy + 35, w1 - 20, kRow * 4);
    const int d = detail();
    for (int i = 0; i < 4; ++i) listRow(o, c1 + 10, dy + 35 + kRow * static_cast<float>(i), w1 - 20, kRow, kDetailName[i], "", i == d, i == 3 && d != 3, i < 3 ? kSetRow + 100 + i : -1);
    if (setRow_ == kSetDetail) ui::focus(o, c1 + 6, dy + 31, w1 - 12, kRow * 4 + 8);
    o.text(c1 + 14, dy + 35 + kRow * 4 + 14, kDetailLine[d], kInk, fit(o, kDetailLine[d], 13, w1 - 28));

    o.title(c2, top, "Graphics", kOrange, 18);
    ui::section(o, c2, top + 25, w2, 24 + 23.0f * kBoxCount);
    for (int i = 0; i < kBoxCount; ++i) {
        const Box& b = kBoxes[i];
        const float y = top + 38 + 23 * static_cast<float>(i);
        const bool off = (b.bit == 8 && !(gfx_ & 4)) || (b.bit == 64 && !(gfx_ & 2)) || (b.bit == kFollow && gfxFull_);
        if (!off && over(c2 + 6, y - 3, w2 - 12, 22)) ui::hover(o, c2 + 6, y - 3, w2 - 12, 22);
        ui::check(o, c2 + 14, y, boxOn(b.bit), off);
        o.text(c2 + 38, y + 1, b.name, off ? kOff : kInk, 14);
        if (setRow_ == kSetBox + i) ui::focus(o, c2 + 6, y - 4, w2 - 12, 23);
        if (!off) hits_.push_back({c2 + 6, y - 3, w2 - 12, 22, kSetRow + kSetBox + i});
    }
    const float by = p.y + ph - 48;
    pageButton(o, c1, by, 180, "Configure Controls...", kSetRow + kSetControls, setRow_ == kSetControls);
    pageButton(o, p.x + pw - 28 - 90, by, 90, "OK", kSetRow + kSetOk, setRow_ == kSetOk);
    pageButton(o, p.x + pw - 28 - 192, by, 90, "Cancel", kSetRow + kSetCancel, setRow_ == kSetCancel);
}

}  // namespace illyria::native
