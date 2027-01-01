// The menu and its pages, in iron and cloth (widgets.h): the title with its list, the Campaign's banners and its three saved
// games, the Skirmish's, and the Preferences. Every page is laid out on a sheet of points of its own (Hud::draw fits the
// sheet to the window), and is worked by the mouse or by the arrows, Enter and Esc. The other pages: hud_controls.cpp,
// hud_koth.cpp, hud_horde.cpp, and hud.cpp (the March's camp, the Tactics Lab).

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <ctime>
#include <sstream>

#include "api.h"
#include "audio.h"
#include "film.h"
#include "hud.h"
#include "hud_parts.h"
#include "illyria/game/words.h"
#include "keymap.h"
#include "store.h"

namespace illyria::native {

namespace ig = illyria::game;
namespace palette = illyria::game::palette;

namespace {

// A row: its name; for a game in Battle Mode or Practice how long it takes (the front has no times: the owner's
// word); and (four of them) a line of what it is.
// (The times: docs/BALANCE.md, "How long a game takes".)
struct Entry {
    const char* name;
    const char* time = "";
    const char* about = "";
};
constexpr Entry kEntries[kRows] = {
    {"Back to the Game"},
    {"Campaign", "", "Free all of Illyria from the Dark Lich, Eric, and unite the land under your banner."},
    {"Battle Mode", "", "Play a single battle in Skirmish, King of the Hill, or Capture the Flag."},
    {"Horde Mode", "", "Fight against waves of enemies."},
    {"The Long Walk", "", "March one army across Illyria, and drive back the darkness."},
    {"Practice"},
    {"Settings"},
    {"Skirmish", "5-15 m"},
    {"King of the Hill", "5 m"},
    {"Capture the Flag", "15 m"},
    {"Tactics Lab", "1 m"},
    {"Sandbox"},
    {"Sound and Picture"},
    {"Controls"},
    {"The Story"},
    {"Manual"},
    {"The Muster Roll"},
    {"Back"},
    {"Quit"},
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
// The Long Walk: the level is the gold, and nothing else is to be set beside it. (The foe is measured against 450 whatever is bought:
// March::kHost.)
constexpr int kWalkPurse[3] = {600, 450, 425};
constexpr const char* kWalkLevel[3] = {"Peasant", "Soldier", "Lord"};
constexpr const char* kSkillName[3] = {"Easy", "Normal", "Hard"};
constexpr const char* kSkillLine[3] = {"Less gold; it comes late and piecemeal.", "Your gold; bows first, then one wing.", "A quarter more gold, and quicker."};

// The Preferences' boxes: the renderer's switches (Renderer::Feature), then the window's and the page's own.
enum Extra { kFull = -1, kFollow = -2, kScreen = -3, kStats = -4 };
struct Box {
    int bit;
    const char* name;
};
constexpr Box kBoxes[] = {{4, "Shadows"}, {8, "Sharp shadows"}, {1, "Detailed ground"}, {2, "Grass and flowers"}, {64, "Thick grass"}, {16, "Detail in the distance"}, {32, "Sky, haze and clouds"}, {128, "Film look"},
                          {512, "Fog over bogs"}, {kFull, "Full resolution"}, {kFollow, "Resolution follows speed"}, {kScreen, "Full screen"}, {kStats, "Show the frame rate"}};
constexpr int kBoxCount = sizeof kBoxes / sizeof kBoxes[0];
constexpr const char* kDetailName[4] = {"Low", "Medium", "High", "Your own"};
constexpr const char* kDetailLine[4] = {"For an old or a small computer.", "Shadows, grass and sky.", "Everything, for a computer with a good graphics card.", "The boxes as you have set them."};
// The rows the keys step through: the volumes, the detail list, the boxes, then the buttons.
constexpr int kSetDetail = kSoundRows, kSetBox = kSetDetail + 1, kSetControls = kSetBox + kBoxCount, kSetCancel = kSetControls + 1, kSetOk = kSetCancel + 1, kSetRows = kSetOk + 1;

// The Campaign page's rows, for the keys.
// (0 to 7: the banners.)
enum CqRow { kCqrStart = 8, kCqrSlot, kCqrLoad = kCqrSlot + kSaveSlots, kCqrBack, kCqrRows };

}  // namespace

// The rows on show: with a game in play, the way back to it.
bool Hud::menuRowShown(int row) const {
    if (row == kLayerBack) return layer_ != 0;
    if (rowLayer(row) != layer_) return false;
    if (row == kResume) return playing_;
    if (row == kFilm) return film::available();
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
    return !(conquestPage_ && cqOpen_ >= 0) && overList(x, y, w, h);  // (a list that is down covers the page)
}

bool Hud::overList(float x, float y, float w, float h) const {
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
    if (roadPage_) return drawRoad(o, w, h);

    std::vector<int> rows;
    for (int r = 0; r < kRows; ++r)
        if (menuRowShown(r)) rows.push_back(r);
    if (!menuRowShown(row_)) row_ = rows.front();
    constexpr float kButton = 30, kStep = 36, pw = 470, kPad = 32;
    const float bw = layer_ == 0 || layer_ == 2 ? pw - 2 * kPad : 270;  // (the whole width where no row has a time)
    // Under the list, room for two lines: what the row is, if it says (the front's only), or what went wrong.
    const float head = layer_ ? 30.0f : 0.0f, list = kStep * static_cast<float>(rows.size()), ph = 34 + head + list + (layer_ && error_.empty() ? 24.0f : 70.0f);
    const std::string name = "The High Lords of Illyria";  // over the panel, as over a gate
    const Rect p = page(o, w, h, pw, ph, "", 84);
    const float size = 37;
    if (layer_) o.title(p.x + kPad, p.y + 24, kEntries[layerRow(layer_)].name, kOrange, 21);
    o.title(p.x + (pw - o.titleWidth(name, size)) / 2, p.y - 60, name, rgba(0xDCD1BA), size);  // bone, as the intro film ends
    float y = p.y + 34 + head;
    const float bx = p.x + kPad;
    for (const int r : rows) {
        const bool lit = r == row_ || over(bx, y, pw - 2 * kPad, kButton);
        ui::button(o, bx, y, bw, kButton, kEntries[r].name, lit, false, 16);
        const std::string time = kEntries[r].time;
        if (!time.empty()) {  // a clock's face, and the minutes: the clocks in one column
            const Colour c = lit ? kGold : kDim;
            const float mx = bx + bw + 34, my = y + kButton / 2, rOut = 8, rIn = 6.3f;
            for (int k = 0; k < 24; ++k) {
                const float a = static_cast<float>(k) * 0.2617994f, b = a + 0.2617994f;
                const float ax = std::cos(a), ay = std::sin(a), ex = std::cos(b), ey = std::sin(b);
                o.triangle(mx + ax * rOut, my + ay * rOut, c, mx + ex * rOut, my + ey * rOut, c, mx + ax * rIn, my + ay * rIn, c);
                o.triangle(mx + ex * rOut, my + ey * rOut, c, mx + ex * rIn, my + ey * rIn, c, mx + ax * rIn, my + ay * rIn, c);
            }
            o.rect(mx - 0.75f, my - 4.5f, 1.5f, 5.25f, c), o.rect(mx - 0.75f, my - 0.75f, 4.25f, 1.5f, c);
            o.text(mx + 16, y + 7, time, c, 15);
        }
        hits_.push_back({bx, y, pw - 2 * kPad, kStep, r});
        if (over(bx, y, pw - 2 * kPad, kButton)) hoverRow_ = r;
        y += kStep;
    }
    const int shown = hoverRow_ >= 0 ? hoverRow_ : row_;
    if (!error_.empty()) paragraph(o, bx, y + 6, pw - 2 * kPad, error_, kRed, 14, 20);
    else if (!layer_) paragraph(o, bx, y + 6, pw - 2 * kPad, kEntries[shown].about, kInk, 14, 20);
}

// --- The Campaign: who bears each banner (you, a computer lord and how good, or nobody), and the three saved games --------

std::string Hud::slotPath(int slot, bool about) const {
    if (savePath_.empty()) return "";
    std::string path = savePath_;
    const size_t dot = path.rfind('.');
    if (slot > 0) path.insert(dot == std::string::npos ? path.size() : dot, std::to_string(slot + 1));  // (the first keeps the old name: campaign.save)
    return about ? path + ".about" : path;
}

// What the page says of each slot, read when it opens and when one changes (not every frame: a save is long).
void Hud::readSlots() {
    for (int k = 0; k < kSaveSlots; ++k) {
        Slot& s = slots_[static_cast<size_t>(k)];
        s = {};
        std::string text, about;
        if (!loadSave(k, text)) continue;
        s.used = true;
        long long when = 0;
        if (storeRead(slotPath(k, true), about)) {
            std::istringstream lines(about);
            for (std::string line; std::getline(lines, line);) {
                if (line.rfind("banner=", 0) == 0) s.lord = std::atoi(line.c_str() + 7);
                if (line.rfind("played=", 0) == 0) when = std::atoll(line.c_str() + 7);
            }
        }
        // (A save of an older build says neither: the war itself knows its lord, and the file its day.)
        if (s.lord < 0 || s.lord > 7) s.lord = illyria_conquest_saved_lord(text.c_str());
        if (when <= 0) when = storeTime(slotPath(k));
        if (when > 0) {
            const std::time_t t = static_cast<std::time_t>(when);
            char buf[64] = "";
            if (const std::tm* d = std::localtime(&t)) {
                static constexpr const char* kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
                std::snprintf(buf, sizeof buf, "%s %d, %d", kMonths[std::clamp(d->tm_mon, 0, 11)], d->tm_mday, d->tm_year + 1900);
            }
            s.date = buf;
        }
    }
}

int Hud::freeSlot() const {
    for (int k = 0; k < kSaveSlots; ++k)
        if (!slots_[static_cast<size_t>(k)].used) return k;
    return -1;
}

// A slot whose war is the one being played: it is not deleted from under him.
bool Hud::slotLive(int slot) const { return slot == slot_ && playing_ && read(illyria_conquest_state()).find("day"); }

void Hud::conquestOpen() {
    if (playing_) saveConquest();  // (the war in hand is among those shown, as it stands)
    conquestPage_ = true;
    cqRow_ = kCqrStart;
    cqOpen_ = slotPick_ = slotDelete_ = sure_ = -1;
    error_.clear();
    readSlots();
}

int Hud::human() const {
    for (int k = 0; k < 8; ++k)
        if (who_[static_cast<size_t>(k)] == kHuman) return k;
    return -1;
}

// One banner is yours: taking another gives the computer the one you had, played as the other was.
void Hud::setWho(int lord, int who) {
    int& it = who_[static_cast<size_t>(lord)];
    if (who == kHuman && it != kHuman) {
        if (const int was = human(); was >= 0) who_[static_cast<size_t>(was)] = it;
        lord_ = lord;
    }
    it = who;
    sure_ = -1;
    error_.clear();
    saveSettings();
}

bool Hud::canStart() const { return human() >= 0 && freeSlot() >= 0; }

void Hud::conquestBegin(bool load) {
    if (load ? slotPick_ < 0 || !slots_[static_cast<size_t>(slotPick_)].used : !canStart()) return;
    const int ask = load ? 1000 : 1001;
    if (fightLive() && sure_ != ask) {
        sure_ = ask;
        error_ = load ? "That ends the game you are in. Press Continue again to go ahead." : "That ends the game you are in. Press Start again to go ahead.";
        return;
    }
    sure_ = -1;
    std::string save;
    if (load && !loadSave(slotPick_, save)) return;
    slot_ = load ? slotPick_ : freeSlot();
    saveSettings();
    conquestPage_ = false;
    if (load) {
        start("conquest", "{\"save\":\"" + save + "\",\"speed\":1}");
        return;
    }
    int foes = 0, levels = 0;
    for (int k = 7; k >= 0; --k) {
        const int who = who_[static_cast<size_t>(k)];
        if (who != kHuman && who != kNobody) foes |= 1 << k;
        levels = levels * 10 + (who == kEasyLord ? 0 : who == kHardLord ? 2 : 1);  // (a digit a lord, the first the last: app.cpp)
    }
    char buf[160];
    std::snprintf(buf, sizeof buf, "{\"levels\":%d,\"player\":%d,\"enemies\":%d,\"speed\":1,\"landing\":1}", levels, human(), foes);
    start("conquest", buf);
}

void Hud::conquestKey(Key k) {
    if (cqOpen_ >= 0) {  // a list is down: the keys are its
        switch (k) {
            case Key::Up: cqPick_ = (cqPick_ + kWhos - 1) % kWhos; break;
            case Key::Down: cqPick_ = (cqPick_ + 1) % kWhos; break;
            case Key::Enter: setWho(cqOpen_, cqPick_); cqOpen_ = -1; break;
            case Key::Back: cqOpen_ = -1; break;
            default: break;
        }
        return;
    }
    const bool banner = cqRow_ < 8, slot = cqRow_ >= kCqrSlot && cqRow_ < kCqrSlot + kSaveSlots;
    if (k != Key::Enter) sure_ = slotDelete_ = -1, error_.clear();
    switch (k) {
        // Two columns of four banners; then Start, the slots, Continue and Back.
        case Key::Up: cqRow_ = cqRow_ == kCqrStart ? 7 : banner && cqRow_ % 4 == 0 ? (cqRow_ ? 3 : kCqrBack) : cqRow_ - 1; break;
        case Key::Down: cqRow_ = cqRow_ == 3 ? 4 : (cqRow_ + 1) % kCqrRows; break;
        case Key::Left: case Key::Right:
            if (banner) cqRow_ = (cqRow_ + 4) % 8;
            break;
        case Key::Enter:
            if (banner) cqOpen_ = cqRow_, cqPick_ = who_[static_cast<size_t>(cqRow_)];
            else if (slot) conquestClick(kCqSlot + cqRow_ - kCqrSlot);
            else if (cqRow_ == kCqrBack) conquestPage_ = false, error_.clear();
            else conquestBegin(cqRow_ == kCqrLoad);
            break;
        case Key::Back: conquestPage_ = false, error_.clear(); break;
    }
}

void Hud::conquestClick(int what) {
    if (what == kTownSwallow) return;
    if (what == kCqShut) {
        cqOpen_ = -1;
    } else if (what >= kCqPick && what < kCqPick + kWhos) {
        if (cqOpen_ >= 0) setWho(cqOpen_, what - kCqPick);
        cqOpen_ = -1;
    } else if (what >= kCqLord && what < kCqLord + 8) {
        cqRow_ = cqOpen_ = what - kCqLord, cqPick_ = who_[static_cast<size_t>(cqOpen_)];
    } else if (what >= kCqSlot && what < kCqSlot + kSaveSlots) {
        const int k = what - kCqSlot;
        cqRow_ = kCqrSlot + k, sure_ = slotDelete_ = -1, error_.clear();
        if (slots_[static_cast<size_t>(k)].used) slotPick_ = k;
    } else if (what >= kCqDelete && what < kCqDelete + kSaveSlots) {  // once: is he sure; twice: gone
        const int k = what - kCqDelete;
        sure_ = -1, error_.clear();
        if (slotDelete_ != k) {
            slotDelete_ = k;
            return;
        }
        slotDelete_ = -1;
        if (slotPick_ == k) slotPick_ = -1;
        storeRemove(slotPath(k));
        storeRemove(slotPath(k, true));
        readSlots();
    } else if (what >= kCqRow && what < kCqRow + kCqrRows) {
        cqRow_ = what - kCqRow, slotDelete_ = -1, conquestKey(Key::Enter);
    }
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

// A small bin: a lid with its handle, and a ribbed pail.
static void bin(Overlay& o, float x, float y, Colour c) {
    o.rect(x + 5, y, 6, 1.5f, c);
    o.rect(x + 1, y + 2, 14, 2, c);
    o.frame(x + 2.5f, y + 5, 11, 12, 1.5f, c);
    for (const float k : {5.5f, 7.5f, 9.5f}) o.rect(x + k, y + 7.5f, 1, 7, c);
}

void Hud::drawConquestPage(Overlay& o, float w, float h) {
    constexpr float pw = 856, ph = 612, kCell = 54, kListW = 108, kListH = 24, kSlotH = 38;
    const Rect p = page(o, w, h, pw, ph, "Campaign");
    const float x = p.x + 28, wide = pw - 56, top = p.y + 60;
    static constexpr const char* kWho[kWhos] = {"Human", "Peasant", "Soldier", "Lord", "None"};
    const auto arrow = [&](float ax, float ay, Colour c) { o.triangle(ax - 5, ay - 3, c, ax + 5, ay - 3, c, ax, ay + 3.5f, c); };

    // Who plays a banner: a computer (its screen on its stand) before the three it plays as, nothing before the others.
    const auto whoText = [&](float lx, float ly, int who, Colour c) {
        if (who != kHuman && who != kNobody) {
            const float ix = lx + 8, iy = ly + 6;
            o.rect(ix, iy, 14, 1.5f, c), o.rect(ix, iy + 7.5f, 14, 1.5f, c);
            o.rect(ix, iy, 1.5f, 9, c), o.rect(ix + 12.5f, iy, 1.5f, 9, c);
            o.rect(ix + 6, iy + 9, 2, 2, c), o.rect(ix + 3, iy + 11, 8, 1.5f, c);
        }
        o.text(lx + 28, ly + 5.5f, kWho[who], c, 13);
    };

    // New Game: the eight banners, two columns of four, and who bears each.
    o.title(x, top, "New Game", kOrange, 17);
    ui::section(o, x, top + 24, wide, kCell * 4 + 78);
    o.text(x + 14, top + 36, "Select your banner", kInk, 14);
    const float col = (wide - 28) / 2;
    float openX = 0, openY = 0;
    for (int i = 0; i < 8; ++i) {
        const float cx = x + 14 + static_cast<float>(i / 4) * (col + 10), cy = top + 60 + static_cast<float>(i % 4) * kCell, cw = col - 10;
        const int who = who_[static_cast<size_t>(i)];
        const bool mine = who == kHuman, none = who == kNobody;
        if (mine) o.shadeAcross(cx, cy, cw, kCell - 4, rgba(0xE8C25A, 60), rgba(0xE8C25A, 0));
        ui::banner(o, i, cx + 6, cy + 1, 36, 48, none ? 90 : 255);
        o.text(cx + 54, cy + 16, kLords[i].name, none ? kOff : mine ? kGold : kInk, fit(o, kLords[i].name, 15, cw - 54 - kListW - 14));
        const float lx = cx + cw - kListW - 6, ly = cy + 13;
        ui::well(o, lx, ly, kListW, kListH);
        if (over(lx, ly, kListW, kListH)) ui::hover(o, lx, ly, kListW, kListH);
        if (cqRow_ == i && !pointerMoved_) ui::focus(o, lx - 3, ly - 3, kListW + 6, kListH + 6);
        whoText(lx, ly, who, none ? kOff : mine ? kGold : kInk);
        arrow(lx + kListW - 11, ly + kListH / 2, kOrange);
        hits_.push_back({lx, ly, kListW, kListH, kCqLord + i});
        if (i == cqOpen_) openX = lx, openY = ly;
    }
    const float sy = top + 64 + kCell * 4;
    const char* const why = human() < 0 ? "Pick Human for the banner you will lead." : freeSlot() < 0 ? "All three slots are full. Delete a saved game to start a new one." : nullptr;
    if (why) o.text(x + 14, sy + 7, why, kDim, 13);
    pageButton(o, x + wide - 14 - 150, sy, 150, "Start", kCqRow + kCqrStart, cqRow_ == kCqrStart && !pointerMoved_, why != nullptr);

    // Saved Games.
    const float gy = top + kCell * 4 + 116, listW = wide - 14 - 150 - 28;
    o.title(x, gy, "Saved Games", kOrange, 17);
    ui::section(o, x, gy + 24, wide, kSlotH * kSaveSlots + 20);
    ui::well(o, x + 10, gy + 34, listW, kSlotH * kSaveSlots);
    for (int k = 0; k < kSaveSlots; ++k) {
        const Slot& s = slots_[static_cast<size_t>(k)];
        const float ry = gy + 34 + kSlotH * static_cast<float>(k), rx = x + 10, mid = ry + kSlotH / 2;
        const bool on = k == slotPick_, sure = k == slotDelete_;
        if (!s.used) {
            o.text(rx + 46, mid - 7, "Empty", kOff, 14);
        } else {
            if (on) ui::chosen(o, rx, ry, listW, kSlotH);
            else if (over(rx, ry, listW - 40, kSlotH)) ui::hover(o, rx, ry, listW, kSlotH);
            if (s.lord >= 0) ui::banner(o, s.lord, rx + 10, ry + 2, 25.5f, 34);
            const std::string name = s.lord >= 0 ? kLords[s.lord].name : "A war under way";
            o.text(rx + 46, mid - 8, name, on ? ui::kDark : kInk, 15);
            const std::string right = sure ? "Press again to delete" : s.date;
            o.text(rx + listW - 48 - o.width(right, 13.5f), mid - 7, right, sure ? (on ? rgba(0x8A1408) : kRed) : on ? ui::kDarkDim : kDim, 13.5f);
            if (!slotLive(k)) {
                const bool lit = sure || over(rx + listW - 38, ry, 38, kSlotH);
                bin(o, rx + listW - 27, mid - 8.5f, lit ? (on ? rgba(0x8A1408) : kRed) : on ? ui::kDarkDim : kDim);
                hits_.push_back({rx + listW - 38, ry, 38, kSlotH, kCqDelete + k});
            }
            hits_.push_back({rx, ry, listW, kSlotH, kCqSlot + k});
        }
        if (cqRow_ == kCqrSlot + k && !pointerMoved_) ui::focus(o, rx + 1, ry + 1, listW - 2, kSlotH - 2);
    }
    pageButton(o, x + wide - 14 - 150, gy + 34 + kSlotH * kSaveSlots - 26, 150, "Continue", kCqRow + kCqrLoad, cqRow_ == kCqrLoad && !pointerMoved_, slotPick_ < 0);

    pageButton(o, x + wide - 14 - 150, p.y + ph - 50, 150, "Back", kCqRow + kCqrBack, cqRow_ == kCqrBack && !pointerMoved_);
    if (!error_.empty()) o.text(x, p.y + ph - 44, error_, kRed, fit(o, error_, 13, wide - 190));

    // The list that is down, over everything: a press off it puts it away.
    if (cqOpen_ >= 0) {
        const float ly = openY + kListH + 2, lh = kListH * kWhos;
        o.rect(openX - 2, ly - 2, kListW + 4, lh + 4, rgba(0x6A6152));
        o.rect(openX, ly, kListW, lh, rgba(0x0B0907));
        std::vector<Rect> list;
        for (int k = 0; k < kWhos; ++k) {
            const float ry = ly + kListH * static_cast<float>(k);
            if (overList(openX, ry, kListW, kListH)) cqPick_ = k;
            if (k == cqPick_) ui::chosen(o, openX, ry, kListW, kListH);
            whoText(openX, ry, k, k == cqPick_ ? ui::kDark : kInk);
            list.push_back({openX, ry, kListW, kListH, kCqPick + k});
        }
        list.push_back({0, 0, w, h, kCqShut});
        hits_.insert(hits_.begin(), list.begin(), list.end());
    }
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
    skRow_ = skMarch_ ? 3 : 0, skScroll_ = 0;
    skirmishFill();
}

void Hud::skirmishFill() {
    bought_.assign(offers_.size(), 0);
    std::istringstream army(illyria_skirmish_buy(skirmishPurse(), 1));
    for (std::string item; std::getline(army, item, ',');) {
        const size_t colon = item.find(':');
        if (colon == std::string::npos) continue;
        // ("type:squads" plain, "typef:squads" with the fire option: those count on both rows.)
        const bool fire = colon > 0 && item[colon - 1] == 'f';
        for (size_t i = 0; i < offers_.size(); ++i)
            if (offers_[i].type == std::atoi(item.c_str()) && (fire || !offers_[i].fire)) bought_[i] += std::atoi(item.c_str() + colon + 1);
    }
}

int Hud::skirmishPurse() const { return skMarch_ ? kWalkPurse[std::clamp(skSkill_, 0, 2)] : kPurses[skGold_]; }

int Hud::skirmishSpent() const {
    int gold = 0;
    for (size_t i = 0; i < offers_.size(); ++i) gold += bought_[i] * offers_[i].price;
    return gold;
}

void Hud::skirmishStep(int row, int by) {
    const int units = static_cast<int>(offers_.size());
    if (skMarch_ && row < 3) return;  // (a walk's battles and their sides are the walk's, and its gold is the level's)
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
        if (skMarch_) skirmishFill();
    } else if (row < 4 + units) {
        const size_t i = static_cast<size_t>(row - 4);
        // (The fire option's row counts squads of the row above it: never more than are bought.)
        const bool room = !offers_[i].fire || (i > 0 && bought_[i] < bought_[i - 1]);
        if (by > 0 && room && skirmishSpent() + offers_[i].price <= skirmishPurse() && (offers_[i].cap == 0 || bought_[i] < offers_[i].cap)) ++bought_[i];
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
        case Key::Up: skRow_ = skMarch_ && skRow_ <= 3 ? rows - 1 : (skRow_ + rows - 1) % rows; break;
        case Key::Down: skRow_ = skMarch_ && skRow_ + 1 >= rows ? 3 : (skRow_ + 1) % rows; break;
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
        if (skMarch_) skirmishFill();
    } else if (what == kSkUp || what == kSkDown) {
        skScroll_ = std::clamp(skScroll_ + (what == kSkUp ? -1 : 1), 0, std::max(0, units - kSkShown));
    } else if (what >= kSwatchHit && what < kSwatchHit + palette::kSwatches) {
        pickSwatch(what - kSwatchHit);
    }
}

void Hud::drawSkirmish(Overlay& o, float w, float h) {
    constexpr float pw = 856, ph = 580, kRow = 22;
    const Rect p = page(o, w, h, pw, ph, skMarch_ ? "Choose Your Army" : "Skirmish");
    const int units = static_cast<int>(offers_.size());
    const SkirmishMap& map = kMaps[skMap_];
    const float top = p.y + 60, c1 = p.x + 28, w1 = 300, c2 = c1 + w1 + 20, w2 = p.x + pw - 28 - c2;
    const auto ring = [&](int row, float x, float y, float rw, float rh) {
        if (skRow_ == row) ui::focus(o, x - 4, y - 4, rw + 8, rh + 8);
    };
    float y = top;
    if (skMarch_) {
        o.title(c1, y, "The Road", kOrange, 17);
        ui::section(o, c1, y + 24, w1, 306);
        float ty = y + 38;
        const std::vector<Json>& stages = read(illyria_march_stages()).items;
        for (size_t i = 0; i < stages.size(); ++i, ty += 34) {
            o.text(c1 + 16, ty, std::to_string(i + 1) + ".  " + stages[i].string, kInk, 16);
            if (illyria_march_supplies(static_cast<int>(i))) supplyMark(o, c1 + w1 - 36, ty, 16);
        }
        supplyMark(o, c1 + 16, ty + 22, 16);
        o.text(c1 + 40, ty + 23, "Recruit and resupply", kDim, 14);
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
        const char* level = skMarch_ ? kWalkLevel[i] : kSkillName[i];
        o.text(bx + (bw - o.width(level, 14)) / 2, y + 37, level, i == skSkill_ ? ui::kDark : kInk, 14);
        hits_.push_back({bx, y + 34, bw, kRow, kSkSkill + i});
    }
    ring(3, c1 + 10, y + 34, w1 - 20, kRow);
    const std::string means = skMarch_ ? std::to_string(kWalkPurse[std::clamp(skSkill_, 0, 2)]) + " gold" : kSkillLine[std::clamp(skSkill_, 0, 2)];
    o.text(c1 + 14, y + 68, means, kInk, fit(o, means, 13, w1 - 28));

    // The army.
    const int purse = skirmishPurse(), left = purse - skirmishSpent();
    o.title(c2, top, "Your Army", kOrange, 17);
    ui::section(o, c2, top + 24, w2, kRow * kSkShown + 64);
    {
        // The purse: a wedge as the volumes are, and the gold left.
        const float gy = top + 36;
        o.text(c2 + 14, gy, "Gold", kInk, 14);
        if (!skMarch_) {
            ui::slider(o, c2 + 58, gy, 170, static_cast<float>(skGold_) / static_cast<float>(kPurseCount - 1));
            hits_.push_back({c2 + 54, gy - 4, 89, 24, kSkArrow + 4});
            hits_.push_back({c2 + 143, gy - 4, 89, 24, kSkArrow + 5});
            ring(2, c2 + 58, gy - 1, 170, 16);
        }
        const std::string say = std::to_string(left) + " of " + std::to_string(purse) + " left";
        o.text(c2 + (skMarch_ ? 58 : 246), gy, say, left == 0 ? kDim : kGold, 14);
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
    // The eight banners, as the Campaign shows them; the one borne stands in the light.
    o.title(c2, cy, "Your Banner", kOrange, 17);
    const int worn = colour_ >= 0 ? colour_ : lord_;
    for (int i = 0; i < 8; ++i) {
        const float ex = c2 + 150 + 32 * static_cast<float>(i), ey = cy - 8;
        ui::banner(o, i, ex, ey, 24, 32, i == worn ? 255 : 150);
        if (i == worn) o.frame(ex - 3, ey - 3, 30, 38, 2, rgba(0xEFE8D6));
        hits_.push_back({ex - 3, ey - 4, 30, 40, kSwatchHit + i});
    }
    const float bx = p.x + pw - 28;
    pageButton(o, bx - 200, p.y + ph - 48, 200, skMarch_ ? "Start" : "To Battle", kSkRow + 4 + units, skRow_ == 4 + units);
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
    const Rect p = page(o, w, h, pw, ph, "Sound and Picture");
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
