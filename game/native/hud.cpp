#include "hud.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "api.h"
#include "audio.h"
#include "hud_parts.h"
#include "illyria/game/battle.h"
#include "illyria/game/card_face.h"
#include "illyria/game/card_layout.h"
#include "illyria/game/card_name.h"
#include "illyria/game/words.h"
#include "keymap.h"
#include "store.h"

namespace illyria::native {

namespace ig = illyria::game;

namespace {

// What a press on the open town's screen is (Hud::click): from kTownAct up, the option's number, or one of these.
constexpr int kAfterBattle = 3000;  // + Hud::After
constexpr int kCardPageBack = -2000, kCardPageOn = -2001, kCardPageMore = -2002;  // the "+N more" cell: its arrows, and its middle (the next page, round)
constexpr int kRallyHit = -3000;  // the Rally button over the cards
constexpr int kLayHit = -3001, kDetonateHit = -3002, kHoldFireHit = -3003, kFireballHit = -3004, kMenuHit = -3005, kSplitHit = -3006, kRecruitHit = -3007, kFormHit = -3020 /* ... and the formation's place in the picker */;  // the trap's buttons beside it
constexpr int kTownAct = 7000, kTownStop = 7100, kTownSend = 7101, kTownKeep = 7102, kTownClose = 7103, kTownBoat = 7104;
// The fire option on the town's screen: from kTownFire, an option trained with it (from kTownPlain: plain again); from
// kTownRefit, a squad standing in the town refitted (Hud::townRefits_).
constexpr int kTownFire = 7200, kTownPlain = 7300, kTownRefit = 7400, kTownFireEnd = 7500;
constexpr int kSbHit = -4000;  // (less the row: a press on the sandbox's panel, hud_sandbox.cpp)
constexpr int kLabRow = 9600, kLabSide = 9700, kLabWatch = 9800, kLabAct = 9900;  // presses on the Tactics Lab's list, and its result card's buttons (+ Hud::LabAfter)
constexpr int kMarchSquad = 9000, kMarchFill = 9499, kMarchOn = kMarchGo, kMarchGiveUp = kMarchQuit, kMarchBack = 9502;  // presses on the March's camp
constexpr int kMarchFire = 10000, kMarchFireEnd = 10300;  // ... and a squad's fire option (its own row under the squad's)
constexpr int kMarchStones = 10300, kMarchStonesEnd = 10600;  // ... and a train's stones (a row of their own)
// The camp's buttons under the roll: between battles the purse, the road, giving up; else the one way on.
// (`town`: the camp is in a town, where there are recruits and stores to be had.)
std::vector<int> marchButtons(bool plain, bool town) {
    if (!plain) return {kMarchOn, kMarchBack};
    return town ? std::vector<int>{kMarchFill, kMarchOn, kMarchGiveUp, kMarchBack} : std::vector<int>{kMarchOn, kMarchGiveUp, kMarchBack};
}
// The camp's rows, top to bottom, as what a press on each is: every squad, under it its fire option when there is one to
// buy (given to a plain squad, or spent stores made up), then the buttons.
std::vector<int> marchRows(const Json& st) {
    const bool plain = !st.flag("over") && !st.flag("fighting");
    std::vector<int> rows;
    const std::vector<Json>& squads = st.list("squads");
    for (size_t i = 0; i < squads.size(); ++i) {
        rows.push_back(kMarchSquad + static_cast<int>(i));
        if (plain && squads[i].flag("stones")) rows.push_back(kMarchStones + static_cast<int>(i));
        if (plain && squads[i].num("fireCost") > 0) rows.push_back(kMarchFire + static_cast<int>(i));
    }
    for (const int b : marchButtons(plain, st.flag("supplied"))) rows.push_back(b);
    return rows;
}
// A squad's fire option in camp, in one line: what it gives and costs, or what is left and what making it up costs.
std::string marchFireLine(const Json& q) {
    if (!q.flag("fire")) return q.str("fireLine");
    return q.str("fireName") + ": " + std::to_string(static_cast<int>(q.num("load"))) + " of " + std::to_string(static_cast<int>(q.num("loadFull"))) + " left. Refill: +" +
           std::to_string(static_cast<int>(q.num("fireCost"))) + " gold";
}
// A train's stones in camp, in one line: "Stones: 1 of 8, +18 gold" (full: "Stones: 8 of 8").
std::string marchStonesLine(const Json& q) {
    const int cost = static_cast<int>(q.num("resupply"));
    return "Stones: " + std::to_string(static_cast<int>(q.num("load"))) + " of " + std::to_string(static_cast<int>(q.num("loadFull"))) + (cost > 0 ? ", +" + std::to_string(cost) + " gold" : "");
}
}  // namespace

// Whether the game being played is stopped (a battle's clock, or the conquest's).
static bool gamePaused() {
    Json camp = read(illyria_conquest_state());
    if (camp.find("day")) return camp.flag("paused");
    return read(illyria_hud()).flag("paused");
}
static void togglePause() {
    if (read(illyria_conquest_state()).find("day")) illyria_conquest_pause();
    else illyria_toggle_pause();
}

// A game in play is held while its menu is up, and let go when it closes: nothing steps behind a menu.
bool Hud::paused() const { return gamePaused(); }
void Hud::setPaused(bool on) {
    if (gamePaused() != on) togglePause();
}

bool Hud::fightLive() const {
    if (!playing_) return false;
    const Json hud = read(illyria_hud());
    return !hud.find("result") || read(illyria_conquest_state()).find("day");
}

// Quit (the menu's row, the window's button, Cmd+Q, which lies beside the keys a hand rests on): a fight in play is not
// thrown away on one press.
bool Hud::mayQuit() {
    if (!fightLive() || (menu_ && sure_ == kQuit)) return true;
    openMenu();
    leavePages();
    layer_ = 0;
    row_ = sure_ = kQuit;
    error_ = "That ends the game you are in. Quit again to leave.";
    return false;
}

// A gold arrow bobbing over a place on the ground (`at`: where it is on the screen), unless what stands above `top` would cover it.
// (`w`: never off the screen, which is that wide, but at the edge nearest to it.)
static void placeArrow(Overlay& o, const Json& at, float top, float w = 0, float bottom = 0) {
    float x = static_cast<float>(at.num("x")), y = static_cast<float>(at.num("y"));
    if (w > 0) x = std::clamp(x, 30.0f, w - 30), y = std::clamp(y, top + 50, std::max(top + 50, bottom));
    y -= 6 + 6 * std::fabs(std::sin(static_cast<float>(SDL_GetTicks() % 1257) / 200.0f));
    if (y <= top) return;
    const Colour dark = rgba(0x000000, 200);
    o.triangle(x, y, dark, x - 13, y - 21, dark, x + 13, y - 21, dark);
    o.triangle(x, y - 3, kGold, x - 10, y - 19, kGold, x + 10, y - 19, kGold);
}

void Hud::openMenu() {
    if (menu_) return;
    layer_ = 0;
    row_ = playing_ ? kResume : menuRowShown(row_) && row_ != kResume ? row_ : kConquest;  // (Enter, pressed without looking, goes back to the fight)
    sure_ = -1;
    error_.clear();
    menu_ = true;
    help_ = false;
    if (!film_) audio::uiCue("snd_ui_page_turn");
    if (playing_ && !gamePaused()) {
        togglePause();
        heldByMenu_ = true;
    }
}

void Hud::closeMenu() {
    menu_ = false;
    leavePages();
    sure_ = -1;
    if (heldByMenu_ && gamePaused()) togglePause();
    heldByMenu_ = false;
}

// The war kept in a slot, as the engine wrote it.
bool Hud::loadSave(int slot, std::string& text) const {
    const std::string path = slotPath(slot);
    if (path.empty() || !storeRead(path, text)) return false;
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return !text.empty();
}

void Hud::saveConquest() {
    const std::string text = illyria_conquest_save(), path = slotPath(slot_);
    if (text.empty() || path.empty()) return;
    if (!storeWrite(path, text)) {
        say("The war could not be saved here");
        return;
    }
    char about[160];
    std::snprintf(about, sizeof about, "banner=%d\nplayed=%lld\n", illyria_conquest_saved_lord(text.c_str()), static_cast<long long>(std::time(nullptr)));
    storeWrite(slotPath(slot_, true), about);
}

// What is kept on this device: lines of "key=value".
void Hud::setSettingsFile(std::string path) {
    settingsPath_ = std::move(path);
    std::string text;
    if (settingsPath_.empty() || !storeRead(settingsPath_, text)) return;
    loadSettings(text);
    applyGraphics();
    applyControls();
    if (controls().fullScreen)
        if (SDL_Window* w = SDL_GL_GetCurrentWindow()) SDL_SetWindowFullscreen(w, true);
}

void Hud::loadSettings(const std::string& text) {
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        bool volume = false;
        for (int i = 0; i < kSoundRows; ++i)
            if (key == kVolumeKey[i]) audio::setVolume(static_cast<audio::Bus>(i), static_cast<float>(std::atof(value.c_str()))), volume = true;
        if (volume || keyMap().load(key, value) || controls().load(key, value)) continue;
        if (key == "minimap") minimapOn_ = value != "0";
        else if (key == "hint") hintSeen_ = value != "0";
        else if (key == "first") firstDone_ = value != "0";
        else if (key == "film") filmSeen_ = std::atoi(value.c_str());
        else if (key == "stats") showStats_ = value != "0";
        else if (key == "graphics") {
            // (1024: written since there was a fog to choose, kBogFog's 512. Before, whoever had everything on has it too. 256 is
            // long gone.)
            const int v = std::atoi(value.c_str());
            gfx_ = (v & 0x2FF) | (!(v & 1024) && (v & 0xFF) == 0xFF ? 512 : 0);
        }
        else if (key == "full_resolution") gfxFull_ = value != "0";
        else if (key == "follow_speed") gfxFollow_ = value != "0";
        else if (key == "slot") slot_ = std::clamp(std::atoi(value.c_str()), 0, kSaveSlots - 1);
        else if (key == "banners") {  // who bore each, the last time a campaign was set out: a digit a lord, one of them his
            if (value.size() == who_.size() && std::count(value.begin(), value.end(), '0') <= 1 && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c < '0' + kWhos; }))
                for (size_t k = 0; k < who_.size(); ++k) who_[k] = value[k] - '0';
        } else if (key == "colour") {
            illyria::game::V3 c;
            if (!illyria::game::palette::parseHex(value.c_str(), c)) continue;
            // The swatch it is, or (a colour of an older build's own, say) the nearest.
            colour_ = -1;
            float best = 1e9f;
            for (int i = 0; i < illyria::game::palette::kSwatches; ++i) {
                const float d = illyria::game::palette::distance(c, illyria::game::palette::swatch(i).rgb);
                if (d < best) best = d, colour_ = i;
            }
        }
    }
}

std::string Hud::settingsText() const {
    std::ostringstream f;
    f << "minimap=" << (minimapOn_ ? 1 : 0) << "\n";
    f << "hint=" << (hintSeen_ ? 1 : 0) << "\n";
    f << "first=" << (firstDone_ ? 1 : 0) << "\n";
    f << "film=" << filmSeen_ << "\n";
    f << "stats=" << (showStats_ ? 1 : 0) << "\n";
    f << "graphics=" << (gfx_ | 1024) << "\nfull_resolution=" << (gfxFull_ ? 1 : 0) << "\nfollow_speed=" << (gfxFollow_ ? 1 : 0) << "\n";
    f << "slot=" << slot_ << "\nbanners=";
    for (const int who : who_) f << who;
    f << "\n";
    if (colour_ >= 0) f << "colour=" << illyria::game::palette::hex(illyria::game::palette::swatch(colour_).rgb) << "\n";
    for (int i = 0; i < kSoundRows; ++i) f << kVolumeKey[i] << "=" << std::lround(audio::volume(static_cast<audio::Bus>(i)) * 100) / 100.0 << "\n";
    f << controls().save() << keyMap().save();
    return f.str();
}

void Hud::saveSettings() const {
    if (!settingsPath_.empty()) storeWrite(settingsPath_, settingsText());
}

void Hud::leavePages() {
    controlsPage_ = skirmishPage_ = marchPage_ = roadPage_ = labPage_ = kothPage_ = hordePage_ = conquestPage_ = settingsPage_ = fromSettings_ = false;
    binding_ = slide_ = -1;
}

void Hud::toggleHelp() {
    help_ = !help_;
    if (help_) audio::uiCue("snd_ui_page_turn");
}

std::string Hud::chosenColour() const {
    return colour_ >= 0 ? illyria::game::palette::hex(illyria::game::palette::swatch(colour_).rgb) : "";
}

// C in the menu: through the twelve and back to the lord's own.
void Hud::menuCycleColour(int by) {
    if (!menu_ || conquestPage_) return;
    const int n = illyria::game::palette::kSwatches;
    // (the lord's own swatch is the lord's: it clears the choice)
    int at = colour_ < 0 ? lord_ : colour_;
    at = (at + by + n) % n;
    colour_ = at == lord_ ? -1 : at;
    saveSettings();
}

void Hud::toggleMinimap() {
    minimapOn_ = !minimapOn_;
    saveSettings();
}

void Hud::setMinimapLand(const uint8_t* rgba, int w, int h) {
    miniPixels_.assign(rgba, rgba + static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    miniW_ = w;
    miniH_ = h;
    miniDirty_ = true;
}

bool Hud::start(const std::string& mode, const std::string& options) {
    illyria_set_side_colour(mode == "conquest" ? "" : chosenColour().c_str());  // (a campaign's banners keep their own colours) cosmetic, and the engine's: the sim never sees it
    miniLandStale_ = true;
    modeWas_ = mode;
    // The island's ground is made at the start of a conquest, a few seconds: say so first, as the page does.
    if (rollOn_) illyria_mood(-1);
    rollOn_ = false;
    pendingMode_ = mode;
    pendingOptions_ = options;
    busyFrames_ = 2;
    hidden_ = false;
    notice_ = mode == "conquest" ? "Laying out the island" : "Setting out the battle";
    error_.clear();
    menu_ = false;
    heldByMenu_ = false;  // (a new game starts afresh)
    return true;
}

void Hud::tick() {
    if (busyFrames_ > 0 && --busyFrames_ == 0) {
        const bool ok = illyria_start_mode(pendingMode_.c_str(), pendingOptions_.c_str()) != 0;
        if (!ok) notice_.clear();
        playing_ = ok;
        if (!ok) {
            error_ = illyria_mode_error();
            menu_ = true;
            illyria_start_mode("title", "{}");
        }
        savedDay_ = -1;
    }
    if (busyFrames_ == 0 && !notice_.empty() && !illyria_waiting()) notice_.clear();  // (its soldiers' models are in)
}

void Hud::activate(int row) {
    // What would throw a fight away asks first.
    if ((row == kSandbox || row == kRoll || row == kCtf) && menu_ && fightLive() && sure_ != row) {
        sure_ = row;
        error_ = "That ends the game you are in. Choose it again to go ahead.";
        return;
    }
    sure_ = row == kQuit ? sure_ : -1;
    if (rowLayer(row)) layer_ = rowLayer(row);  // (its page goes back to the layer it is in)
    switch (row) {
        case kResume: if (playing_) closeMenu(); break;
        case kBattle: layer_ = 1, row_ = kSkirmish; break;
        case kSettingsMenu: layer_ = 2, row_ = kSettings; break;
        case kPractice: layer_ = 3, row_ = kLab; break;
        case kLayerBack: row_ = layerRow(layer_), layer_ = 0; break;
        case kCtf: start("ctf", "{}"); break;
        case kConquest: conquestOpen(); break;
        case kSkirmish:
            skMarch_ = false;
            skirmishOpen();
            break;
        case kMarch: marchOpen(); break;
        case kHorde: hordeOpen(); break;
        case kKoth: kothOpen(); break;
        case kLab: labOpen(); break;
        case kSandbox: start("sandbox", "{\"arena\":" + std::to_string(sbArena_) + "}"); break;
        case kRoll: rollBegin(); break;
        case kSettings: settingsOpen(); break;
        case kControls: controlsOpen(); break;
        case kFilm: filmBegin(); break;
        case kManual: SDL_OpenURL("manual.html"); break;
        case kQuit: {
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
            break;
        }
        default: break;
    }
}

void Hud::startSaved() {
    if (std::string save; loadSave(slot_, save)) start("conquest", "{\"save\":\"" + save + "\",\"speed\":1}");
}

bool Hud::deploying() const { return !menu_ && read(illyria_hud()).flag("deploy"); }
// A match (Horde, King of the Hill, Capture the Flag) that is over: its own sheet, drawModeEnd.
static bool matchOver(const Json& mode) { return (mode.str("mode") == "horde" || mode.str("mode") == "koth" || mode.str("mode") == "ctf") && mode.num("outcome") != 0; }
// A war that is over for him: won by somebody, or his own realm at an end.
static bool warOver(const Json& camp) { return camp.num("winner") != 0 || camp.flag("lost"); }
bool Hud::resultOpen() const { return !menu_ && (read(illyria_hud()).find("result") != nullptr || warOver(read(illyria_conquest_state())) || matchOver(read(illyria_mode_hud()))); }

void Hud::afterBattle(After what) {
    if (warOver(read(illyria_conquest_state()))) {  // another war as this one was begun, or the menu
        openMenu();
        if (what == After::Again) conquestOpen();
        return;
    }
    if (read(illyria_hud()).find("march")) {  // a march's battle is fought once: on to its camp (or its end), or the menu
        if (what == After::ChangeArmy) return;  // (its army is bought once)
        openMenu();
        if (what == After::Again && !marchRetry()) marchOpen();
        return;
    }
    if (const Json mode = read(illyria_mode_hud()); matchOver(mode)) {
        if (what == After::Again) {
            start(modeWas_, std::string(pendingOptions_));
            return;
        }
        openMenu();
        if (what == After::ChangeArmy) activate(mode.str("mode") == "koth" ? kKoth : mode.str("mode") == "ctf" ? kBattle : kHorde);
        return;
    }
    if (what == After::Again) {
        illyria_restart();
        return;
    }
    openMenu();
    if (what == After::ChangeArmy) {  // the Skirmish screen as it was left (or filled, if this battle did not come from it)
        if (offers_.empty()) skirmishOpen();
        skirmishPage_ = true;
    }
}

bool Hud::recruitHere() {
    const Json hud = read(illyria_hud());
    if (menu_ || !hud.flag("stays") || !hud.flag("supplied")) return false;
    saveMarch();
    openMenu();
    marchCamp();
    return true;
}

// The army has gone up the road: dark for a moment, and the next place lies ahead.
bool Hud::walkOn(Overlay& o, const Json& hud, float w, float h) {
    constexpr float kFadeMs = 900;
    const uint64_t now = SDL_GetTicks();
    if (leftMs_ == 0 && hud.flag("marched") && !menu_) leftMs_ = now;
    if (leftMs_ != 0) {
        const float f = static_cast<float>(now - leftMs_) / kFadeMs;
        o.rect(0, 0, w, h, rgba(0x000000, static_cast<int>(255 * std::min(f, 1.0f))));
        if (f < 1.1f) return true;
        leftMs_ = 0, cameMs_ = now;
        saveMarch();
        start("march", "{}");
        return true;
    }
    if (cameMs_ != 0) {
        const float f = static_cast<float>(SDL_GetTicks() - cameMs_) / (2 * kFadeMs);
        if (f >= 1) cameMs_ = 0;
        else o.rect(0, 0, w, h, rgba(0x000000, static_cast<int>(255 * (1 - f))));
    }
    return false;
}

bool Hud::marchRetry() {
    if (!illyria_march_retry()) return false;
    saveMarch();
    marchPage_ = roadPage_ = false;
    start("march", "{}");
    return true;
}

void Hud::saveMarch() const {
    if (marchPath_.empty()) return;
    const std::string text = illyria_march_save();
    if (!text.empty()) storeWrite(marchPath_, text);
}

void Hud::marchOpen() {
    error_.clear();
    if (!read(illyria_march_state()).find("stage")) {  // none in the book: the one kept on this device
        std::string text;
        if (!marchPath_.empty() && storeRead(marchPath_, text)) {
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
            illyria_march_load(text.c_str());
        }
    }
    // The road first: where the walk stands on it, and what lies ahead. The army is a page of its own.
    skirmishPage_ = marchPage_ = false;
    roadPage_ = true;
    roadRow_ = 0;
    audio::uiCue("snd_ui_page_turn");
}

void Hud::marchCamp() {
    marchPage_ = true;
    audio::uiCue("snd_ui_page_turn");  // the camp's page
    const std::vector<int> rows = marchRows(read(illyria_march_state()));  // on "March on"
    mRow_ = static_cast<int>(std::find(rows.begin(), rows.end(), kMarchOn) - rows.begin());
}

// What a row of the camp does: a squad is filled from the purse; then March on, Give up, Back.
void Hud::marchAct(int what) {
    const Json st = read(illyria_march_state());
    const bool over = st.flag("over"), fighting = st.flag("fighting");
    if (what >= kMarchSquad && what < kMarchOn) {
        if (over || fighting) return;
        if (!st.flag("supplied")) error_ = "No recruits on the open road.";
        else if (illyria_march_reinforce(what == kMarchFill ? -1 : what - kMarchSquad) > 0) saveMarch();
        else error_ = st.num("purse") <= 0 ? "The purse is empty." : what == kMarchFill ? "No squad can be filled." : "That squad cannot be filled.";
    } else if (what >= kMarchFire && what < kMarchFireEnd) {
        if (over || fighting) return;
        if (!st.flag("supplied")) error_ = "No stores on the open road.";
        else if (illyria_march_fire(what - kMarchFire)) saveMarch();
        else error_ = "Not enough gold in the purse.";
    } else if (what >= kMarchStones && what < kMarchStonesEnd) {
        if (over || fighting) return;
        if (!st.flag("supplied")) error_ = "No stores on the open road.";
        else if (illyria_march_resupply(what - kMarchStones)) saveMarch();
        else error_ = st.list("squads")[static_cast<size_t>(what - kMarchStones)].num("resupply") <= 0 ? "The stones are full." : "Not enough gold in the purse.";
    } else if (what == kMarchOn) {
        if (fighting || (playing_ && read(illyria_hud()).flag("stays"))) {  // (back to the battle being fought, or won)
            marchPage_ = roadPage_ = false;
            closeMenu();
        } else if (over) {  // the march is put away
            illyria_march_end();
            if (!marchPath_.empty()) storeRemove(marchPath_);
            marchPage_ = false;
        } else {
            marchPage_ = roadPage_ = false;
            start("march", "{}");
        }
    } else if (what == kMarchGiveUp) {
        if (fighting) return;
        illyria_march_end();
        if (!marchPath_.empty()) storeRemove(marchPath_);
        marchPage_ = false;
    } else if (what == kMarchBack) {
        marchPage_ = false;
    }
}

void Hud::marchKey(Key k) {
    const Json st = read(illyria_march_state());
    const bool plain = !st.flag("over") && !st.flag("fighting");
    const std::vector<int> acts = marchRows(st);
    const int rows = static_cast<int>(acts.size());
    error_.clear();
    switch (k) {
        case Key::Up: mRow_ = (mRow_ + rows - 1) % rows; break;
        case Key::Down: mRow_ = (mRow_ + 1) % rows; break;
        case Key::Left: break;
        case Key::Right:
        case Key::Enter:
            if (mRow_ >= 0 && mRow_ < rows) {
                const int what = acts[static_cast<size_t>(mRow_)];
                const bool squad = what >= kMarchSquad && what < kMarchFill, fire = (what >= kMarchFire && what < kMarchFireEnd) || (what >= kMarchStones && what < kMarchStonesEnd);
                if (k == Key::Enter || ((squad || fire) && plain)) marchAct(what);
            }
            break;
        case Key::Back: marchPage_ = false; break;
    }
}

// Which page of the menu is up (0: none).
int Hud::pageUp() const {
    int page = menu_ ? 1 + layer_ : 0;
    for (const bool up : {controlsPage_, skirmishPage_ && skMarch_, skirmishPage_, marchPage_, roadPage_, labPage_, kothPage_, hordePage_, conquestPage_, settingsPage_}) page = page * 2 + up;
    return page;
}

void Hud::menuKey(Key k) {
    if (!menu_) return;
    const int before = pageUp();
    menuPress(k);
    if (pageUp() != before) hits_.clear();  // (as in click)
}

void Hud::menuPress(Key k) {
    pointerMoved_ = false;  // (the keys have it now: what lies under a still pointer is not lit)
    const bool page = settingsPage_ || conquestPage_ || skirmishPage_ || marchPage_ || roadPage_ || labPage_ || kothPage_ || hordePage_ || controlsPage_;
    if (k != Key::Back || playing_ || page || layer_) audio::uiCue("snd_ui_click");
    if (settingsPage_) return settingsKey(k);
    if (conquestPage_) return conquestKey(k);
    if (labPage_) return labKey(k);
    if (kothPage_) return kothKey(k);
    if (hordePage_) return hordeKey(k);
    if (marchPage_) return marchKey(k);
    if (roadPage_ && !skirmishPage_) return roadKey(k);
    if (skirmishPage_) return skirmishKey(k);
    if (controlsPage_) return controlsKey(k);
    const auto step = [&](int by) {
        do row_ = (row_ + kRows + by) % kRows;
        while (!menuRowShown(row_));
        sure_ = -1, error_.clear();
    };
    switch (k) {
        case Key::Up: step(-1); break;
        case Key::Down: step(1); break;
        case Key::Left: case Key::Right: break;
        case Key::Enter: activate(row_); break;
        case Key::Back: if (layer_) activate(kLayerBack); else if (playing_) closeMenu(); break;  // (back to the game, if there is one)
    }
}

bool Hud::wheel(float x, float y, float notches) {
    if (menu_) {  // the army's list on the Skirmish page
        const float px = x / menuZoom_, py = y / menuZoom_;
        if (skirmishPage_ && notches != 0 && px >= skListX_ && py >= skListY_ && px < skListX_ + skListW_ && py < skListY_ + skListH_) skirmishClick(notches > 0 ? kSkUp : kSkDown);
        return true;
    }
    if (rollOpen()) return rollZoom(notches);
    if (!stripPaged_ || x < stripX_ || y < stripY_ || x >= stripX_ + stripW_ || y >= stripY_ + stripH_ || notches == 0) return false;
    cardPage_ = std::clamp(cardPage_ + (notches > 0 ? -1 : 1), 0, std::max(0, cardPages_ - 1));  // (a roll away from you: back a page)
    return true;
}

// A press on the open town's screen.
void Hud::townAction(int what) {
    if (town_ < 0) return;
    if (what >= kTownFire && what < kTownPlain) illyria_conquest_produce_fire(town_, what - kTownFire, 1);
    else if (what >= kTownPlain && what < kTownRefit) illyria_conquest_produce_fire(town_, what - kTownPlain, 0);
    else if (what >= kTownRefit && what < kTownFireEnd) {
        if (const size_t k = static_cast<size_t>(what - kTownRefit); k < townRefits_.size()) illyria_conquest_refit(townRefits_[k].first, townRefits_[k].second);
    } else if (what >= kTownAct && what < kTownStop) illyria_conquest_produce(town_, what - kTownAct);
    else if (what == kTownStop) illyria_conquest_produce(town_, -1);
    else if (what == kTownSend) illyria_conquest_vector(town_, 1);
    else if (what == kTownKeep) illyria_conquest_vector(town_, 0);
    else if (what == kTownBoat) illyria_conquest_build_boat(town_);
    else if (what == kTownClose) illyria_conquest_close_city();
}

bool Hud::click(float x, float y, bool left) {
    const int before = pageUp();
    for (const Rect& r : hits_) {
        if (x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h) continue;
        if (r.what >= 1000 && !left) continue;  // (a right click on a town, or on the flag of the men in it, is an order, not a tap)
        if (rollOpen()) {
            rollClick(r.what);
            audio::uiCue("snd_ui_click");
            return true;
        }
        if (!menu_ && r.what <= kSbHit && r.what > kSbHit - 200) {
            if (left) sandboxClick(kSbHit - r.what);
            audio::uiCue("snd_ui_click");
            return true;
        }
        if (!menu_ && r.what >= kLabAct && r.what < kLabAct + 5) {  // a button of the Tactics Lab's result card
            labAfter(static_cast<LabAfter>(r.what - kLabAct));
            return true;
        }
        if (menu_) {
            if (settingsPage_) {
                settingsClick(r.what, x / menuZoom_);
            } else if (conquestPage_) {
                conquestClick(r.what);
            } else if (controlsPage_) {
                if (r.what >= kControlsHit && r.what < kControlsHit + 100) ctRow_ = r.what - kControlsHit, controlsAct(ctRow_);
            } else if (kothPage_) {  // King of the Hill's setup (hud_koth.cpp)
                kothClick(r.what);
            } else if (hordePage_) {
                hordeClick(r.what);
            } else if (labPage_) {  // the Tactics Lab's list: a row plays it, its arrows change the side, its "watch" watches it
                const int n = static_cast<int>(labDrills_.size());
                if (r.what >= kLabSide && r.what < kLabSide + n) labRow_ = r.what - kLabSide, labKey(Key::Right);
                else if (r.what >= kLabWatch && r.what < kLabWatch + n) labRow_ = r.what - kLabWatch, labWatchRow();
                else if (r.what >= kLabRow && r.what <= kLabRow + n) labRow_ = r.what - kLabRow, labKey(Key::Enter);
            } else if (marchPage_) {
                if ((r.what >= kMarchSquad && r.what <= kMarchBack) || (r.what >= kMarchFire && r.what < kMarchStonesEnd)) marchAct(r.what);
            } else if (skirmishPage_) {
                skirmishClick(r.what);
            } else if (roadPage_) {
                if (r.what >= kRoadHit && r.what < kRoadHit + 8) roadAct(r.what - kRoadHit);
            } else if (r.what >= 0 && r.what < kRows) {
                if (row_ != r.what) sure_ = -1;
                row_ = r.what;
                activate(r.what);
            }
        } else if (r.what == 2000) {
            lookAt(x, y);
            return true;
        } else if (r.what == kCardPageBack || r.what == kCardPageOn || r.what == kCardPageMore) {  // the "+N more" cell of a long strip of cards
            illyria::game::CardLayout strip;
            strip.pages = cardPages_;
            using Hit = illyria::game::CardHit;
            cardPage_ = illyria::game::cardPageAfter(strip, cardPage_, r.what == kCardPageBack ? Hit::Back : r.what == kCardPageOn ? Hit::On : Hit::More);
        } else if (r.what >= kFormHit && r.what < kFormHit + illyria::game::kPickerCount) {
            illyria_set_formation(static_cast<int>(illyria::game::kPickerOrder[r.what - kFormHit]));
        } else if (r.what == kSplitHit) {
            split();
        } else if (r.what == kLayHit) {
            illyria_special();
        } else if (r.what == kFireballHit) {
            illyria_set_order_mode(static_cast<int>(read(illyria_hud()).num("mode")) == 1 ? 0 : 1);
        } else if (r.what == kDetonateHit) {
            illyria_detonate();
        } else if (r.what == kMenuHit) {
            openMenu();
        } else if (r.what == kHoldFireHit) {
            illyria_hold_fire();
        } else if (r.what == kRecruitHit) {
            recruitHere();
        } else if (r.what == kRallyHit) {
            illyria_rally();
        } else if (r.what <= -1 && r.what > -1000) {
            if (SDL_GetModState() & SDL_KMOD_SHIFT) illyria_toggle_squad(-1 - r.what);
            else {
                illyria_select_squad(-1 - r.what);
                cardTwice(r.what);
            }
        } else if (r.what >= kAfterBattle && r.what < kAfterBattle + 3) {
            afterBattle(static_cast<After>(r.what - kAfterBattle));
        } else if (r.what >= kTreeNode && r.what < kTreeEnd) {
            treeClick(r.what);
        } else if (r.what >= kWarSearch) {
            warClick(r.what);
        } else if (r.what >= kReinforce) {
            hordePlayClick(r.what);
        } else if (r.what >= kTownAct) {
            townAction(r.what);
        } else if (r.what >= 5000) {
            illyria_conquest_open_city(r.what - 5000);
        } else if (r.what >= 1000) {
            illyria_conquest_select(static_cast<unsigned>(r.what - 1000));
            cardTwice(r.what);
        }
        if (r.what != kTownSwallow) audio::uiCue("snd_ui_click");  // a press the HUD took: a row, a card, a button
        if (pageUp() != before) hits_.clear();  // (another page: what was where on the last is not pressed before the next is drawn)
        return true;
    }
    if (rollOpen()) return rollPress(x, y);
    if (!menu_ && sbOn_) return sandboxPress(x, y, left);
    return false;
}

// The March's camp between battles, and its end (illyria_march_state): the battle to come, the purse, every squad with
// its men, rank, kills and battles and what filling it costs, the squads gone; then March on, Give up, Back.
void Hud::drawMarch(Overlay& o, float w, float h) {
    const Json st = read(illyria_march_state());
    const std::vector<Json>& squads = st.list("squads");
    const bool over = st.flag("over"), won = st.flag("won"), fighting = st.flag("fighting"), plain = !over && !fighting;
    const int stage = static_cast<int>(st.num("stage")), of = static_cast<int>(st.num("of")), purse = static_cast<int>(st.num("purse"));
    constexpr float kPad = 28, kRow = 21, pw = 780, inner = pw - 2 * kPad;
    char buf[200];
    std::vector<std::string> head;  // under the title
    if (won) head.push_back("The boy is free, and the twins are going home. These came through:");
    else if (over) head.push_back("The march ended at battle " + std::to_string(std::min(stage + 1, of)) + " of " + std::to_string(of) + ": " + st.list("stages")[static_cast<size_t>(std::min(stage, of - 1))].string + ".");
    else head.push_back("Battle " + std::to_string(stage + 1) + " of " + std::to_string(of) + ": " + st.str("next") + (fighting ? " (being fought)" : ""));
    // (The last battle's toll is told in the session that fought it: a march carried on from its save has none to tell.)
    if (const Json* last = st.find("last"); last && (stage > 0 || over) && last->num("survivors") + last->num("lost") > 0) {
        std::snprintf(buf, sizeof buf, "Last battle: %d lost, %d came through, %d promoted.", static_cast<int>(last->num("lost")), static_cast<int>(last->num("survivors")), static_cast<int>(last->num("promoted")));
        head.push_back(buf);
    }
    if (plain) {
        // (Recruits and stores are had in the towns alone: on the open road, which comes next.)
        std::string next = "the next town";
        for (int k = stage; k < of; ++k)
            if (illyria_march_supplies(k)) {
                next = st.list("stages")[static_cast<size_t>(k)].string;
                break;
            }
        if (st.flag("supplied")) std::snprintf(buf, sizeof buf, "Purse: %d gold. Enter on a squad fills its gaps; on the line under it, buys that.", purse);
        else std::snprintf(buf, sizeof buf, "Purse: %d gold. No recruits and no stores until %s.", purse, next.c_str());
        head.push_back(buf);
    }
    std::string goneLine;
    for (const Json& g : st.list("gone")) goneLine += (goneLine.empty() ? "Gone for good: " : ", ") + g.string;
    const std::vector<std::string> gone = wrap(o, goneLine, 12, inner);
    const std::vector<int> acts = marchButtons(plain, st.flag("supplied")), rowActs = marchRows(st);
    mRows_ = static_cast<int>(rowActs.size());
    mRow_ = std::clamp(mRow_, 0, mRows_ - 1);
    const int listed = mRows_ - static_cast<int>(acts.size());  // squads, and the fire option's rows under them
    const auto rowOf = [&](int what) { return static_cast<int>(std::find(rowActs.begin(), rowActs.end(), what) - rowActs.begin()); };
    const float ph = 62 + static_cast<float>(head.size()) * 19 + 12 + 22 + kRow * static_cast<float>(listed) + 14 + static_cast<float>(gone.size()) * 17 + 22 + 60;
    const Rect p = page(o, w, h, pw, ph, won ? "The Long Walk Is Won" : over ? "The Long Walk Is Over" : "The Long Walk");
    float y = p.y + 58;
    for (const std::string& l : head) o.text(p.x + kPad, y, l, kInk, fit(o, l, 14, inner)), y += 19;
    y += 10;
    // The roll: squad, men, rank, kills, battles, and what filling it costs.
    const float lx = p.x + kPad, tx = lx + 8, cMen = lx + inner * 0.40f, cRank = lx + inner * 0.53f, cKills = lx + inner * 0.70f, cBattles = lx + inner * 0.78f, cFill = lx + inner * 0.905f;
    o.text(tx, y, "Squad", kOrange, 13);
    o.text(cMen, y, "Men", kOrange, 13);
    o.text(cRank, y, "Rank", kOrange, 13);
    o.text(cKills, y, "Kills", kOrange, 13);
    o.text(cBattles, y, "Battles", kOrange, 13);
    if (plain && st.flag("supplied")) o.text(cFill, y, "Fill", kOrange, 13);
    y += 20;
    ui::well(o, lx, y, inner, kRow * static_cast<float>(listed));
    const auto bar = [&](int what) {
        const bool on = rowOf(what) == mRow_;
        if (on) ui::chosen(o, lx, y, inner, kRow);
        else if (this->over(lx, y, inner, kRow)) ui::hover(o, lx, y, inner, kRow);
        hits_.push_back({lx, y, inner, kRow, what});
        return on;
    };
    for (size_t i = 0; i < squads.size(); ++i, y += kRow) {
        const Json& q = squads[i];
        const bool on = bar(kMarchSquad + static_cast<int>(i));
        const Colour ink = on ? ui::kDark : kInk, faint = on ? ui::kDarkDim : kDim;
        const std::string name = q.str("name");
        // (What it carries of its satchels and missiles, of a full load: made up with the same key, for gold. Smaller,
        // after the name at its own size; shortened, and only then the name made smaller, so neither runs into "Men".
        // A train's stones are a line of their own, below, so not here.)
        const bool stonesRow = rowOf(kMarchStones + static_cast<int>(i)) < mRows_;
        const float nameRoom = cMen - tx - 10;
        std::string load;
        if (const int full = static_cast<int>(q.num("loadFull")); full > 0 && !stonesRow) {
            const int now = static_cast<int>(q.num("load"));
            load = std::to_string(now) + " of " + std::to_string(full) + " left";
            if (o.width(name, 13) + 8 + o.width(load, 11) > nameRoom) load = std::to_string(now) + "/" + std::to_string(full) + " left";
        }
        const float loadW = load.empty() ? 0.0f : o.width(load, 11) + 8, ty = y + 3;
        const float nameSize = fit(o, name, 13, nameRoom - loadW);
        o.text(tx, ty, name, ink, nameSize);
        if (!load.empty()) o.text(tx + o.width(name, nameSize) + 8, ty + 1.5f, load, faint, 11);
        std::snprintf(buf, sizeof buf, "%d / %d", static_cast<int>(q.num("men")), static_cast<int>(q.num("full")));
        o.text(cMen, ty, buf, on ? ui::kDark : q.num("men") < q.num("full") ? kRed : kInk, 13);
        const int rank = static_cast<int>(q.num("rank")), veterans = static_cast<int>(q.num("veterans"));
        std::string rk = q.str("type") == "Hero" ? "level " + std::to_string(rank + 1) : kRankNames[std::clamp(rank, 0, 3)];
        if (q.str("type") != "Hero" && veterans > 0) rk = std::to_string(veterans) + (veterans == 1 ? " veteran" : " veterans");
        o.text(cRank, ty, rk, on ? ui::kDark : rank >= 2 ? kGold : kDim, 13);
        o.text(cKills, ty, std::to_string(static_cast<int>(q.num("kills"))), ink, 13);
        o.text(cBattles, ty, std::to_string(static_cast<int>(q.num("battles"))), ink, 13);
        if (plain && st.flag("supplied")) {
            const int cost = static_cast<int>(q.num("cost"));
            const std::string fill = q.flag("fixed") ? (q.num("men") < q.num("full") ? "never" : "") : cost > 0 ? std::to_string(cost) + " gold" : "";
            o.text(cFill, ty, fill, on ? ui::kDark : cost > purse || q.flag("fixed") ? kOff : kInk, 13);
        }
        // A train's stones, then its fire option: rows of their own, with what is left and what making it up costs (Enter, or a click).
        const auto under = [&](int what, const std::string& line, bool dear, bool low) {
            y += kRow;
            const bool lit = bar(what);
            o.text(tx + 18, y + 3, line, lit ? ui::kDark : dear ? kOff : low ? kRed : kDim, fit(o, line, 12, inner - 40));
        };
        if (stonesRow) under(kMarchStones + static_cast<int>(i), marchStonesLine(q), q.num("resupply") > purse, q.num("load") < q.num("loadFull"));
        if (const int fire = kMarchFire + static_cast<int>(i); rowOf(fire) < mRows_) under(fire, marchFireLine(q), q.num("fireCost") > purse, false);
    }
    y += 14;
    for (const std::string& l : gone) o.text(lx, y, l, kRed, 12), y += 17;
    if (!error_.empty()) o.text(lx, y, error_, kRed, fit(o, error_, 13, inner));
    // The buttons, along the foot, the way on at the right.
    const float by = p.y + ph - 48;
    float right = p.x + pw - kPad, left = lx;
    for (const int what : acts) {
        const std::string label = what == kMarchFill ? "Fill What the Purse Can" : what == kMarchOn ? (fighting ? "Back to the Battle" : over ? "Put It Away" : playing_ && read(illyria_hud()).flag("stays") ? "Back to Your Men" : "March On") : what == kMarchGiveUp ? "Give Up" : "Back";
        const float bw = o.width(label, 15) + 34;
        const bool onRight = what == kMarchOn || what == kMarchBack;
        const float bx = onRight ? right - bw : left;
        pageButton(o, bx, by, bw, label, what, rowOf(what) == mRow_);
        if (onRight) right -= bw + 12;
        else left += bw + 12;
    }
}

// A press on the minimap, at (x, y) points: the camera over that point of the map.
void Hud::lookAt(float x, float y) {
    if (miniW0_ <= 0 || miniH0_ <= 0) return;
    const float u = std::clamp((x - miniX_) / miniW0_, 0.0f, 1.0f), v = std::clamp((y - miniY_) / miniH0_, 0.0f, 1.0f);
    illyria_minimap_look(u * mapW_, (1 - v) * mapH_);
}

bool Hud::drag(float x, float y) {
    if (menu_) {
        slideTo(x / menuZoom_);
        return slide_ >= 0;
    }
    if (rollOpen()) return rollTurn(x, y);
    if (!minimapOn_ || menu_ || miniW0_ <= 0) return false;
    // Only a press that began on the map keeps steering (Input hands every move of a captured press here; a card's press is far off).
    if (x < miniX_ - 40 || x > miniX_ + miniW0_ + 40 || y < miniY_ - 40 || y > miniY_ + miniH0_ + 40) return false;
    lookAt(x, y);
    return true;
}

// The map in the corner (M): the engine's lines (minimap.h) drawn in an iron frame, about 18% of the window's
// height, top right under the status bar. The conquest's island or a battle's field; only what the engine lets the
// viewer see is in the lines. A press on it takes the camera there.
void Hud::drawMinimap(Overlay& o, float w, float h) {
    miniW0_ = miniH0_ = 0;
    const int kind = illyria_minimap_kind();
    if (kind == 0 || !minimapOn_) return;
    if (kind != miniKind_ || miniLandStale_) {
        miniKind_ = kind;
        miniLandStale_ = false;
        illyria_minimap_land();  // (-> setMinimapLand)
    }
    if (miniDirty_ && miniW_ > 0) {
        if (miniTexture_) o.updateImage(miniTexture_, miniPixels_.data(), miniW_, miniH_);
        else miniTexture_ = o.makeImage(miniPixels_.data(), miniW_, miniH_);
        miniDirty_ = false;
    }
    // Ten times a second is plenty.
    if (const unsigned now = static_cast<unsigned>(SDL_GetTicks()); miniText_.empty() || now - miniAt_ > 100) {
        miniText_ = illyria_minimap();
        miniAt_ = now;
        if (kind == 1 && now / 1000 != miniFogAt_) miniFogAt_ = now / 1000, miniLandStale_ = true;  // (what is dark on it changes)
    }
    const float mh = std::clamp(h * 0.18f, 96.0f, 260.0f), mw = kind == 1 ? mh * 0.8f : mh;
    const float x0 = w - mw - 16, y0 = 44;
    miniX_ = x0, miniY_ = y0, miniW0_ = mw, miniH0_ = mh;
    ui::mapFrame(o, x0, y0, mw, mh);
    if (miniTexture_) o.image(miniTexture_, x0, y0, mw, mh, rgba(0xFFFFFF, 235));
    else o.rect(x0, y0, mw, mh, rgba(0x1A2A38, 200));
    // Lines to marks.
    std::istringstream lines(miniText_);
    float mapW = 1, mapH = 1;
    std::vector<std::vector<std::string>> rows;
    for (std::string line; std::getline(lines, line);) {
        std::vector<std::string> f;
        size_t from = 0;
        for (;;) {
            const size_t bar = line.find('|', from);
            f.push_back(line.substr(from, bar == std::string::npos ? std::string::npos : bar - from));
            if (bar == std::string::npos) break;
            from = bar + 1;
        }
        if (f[0] == "m" && f.size() >= 3) mapW = static_cast<float>(std::atof(f[1].c_str())), mapH = static_cast<float>(std::atof(f[2].c_str()));
        else rows.push_back(std::move(f));
    }
    mapW_ = mapW, mapH_ = mapH;
    const auto X = [&](float m) { return x0 + std::clamp(m / mapW, 0.0f, 1.0f) * mw; };
    const auto Y = [&](float m) { return y0 + mh - std::clamp(m / mapH, 0.0f, 1.0f) * mh; };
    const auto at = [&](const std::vector<std::string>& f, size_t i) { return i < f.size() ? static_cast<float>(std::atof(f[i].c_str())) : 0.0f; };
    const Colour ink = rgba(0x000000, 200);
    for (const auto& f : rows) {  // fights glow, then heaps, then men
        if (f[0] != "f") continue;
        const float r = std::min(3.0f + std::sqrt(at(f, 3)), 8.0f);
        o.rect(X(at(f, 1)) - r, Y(at(f, 2)) - r, 2 * r, 2 * r, rgba(0xFF8C28, 150));
    }
    for (const auto& f : rows) {
        if (f[0] == "s") {  // ruins, temples, sages: a pale mark
            const float sx = X(at(f, 1)), sy = Y(at(f, 2));
            o.rect(sx - 2, sy - 2, 4, 4, ink);
            o.rect(sx - 1.2f, sy - 1.2f, 2.4f, 2.4f, rgba(0xF4EAD0));
        } else if (f[0] == "k" && f.size() >= 5) {
            const float r = std::min(1.5f + std::sqrt(at(f, 4)) * 0.3f, 4.5f);
            o.rect(X(at(f, 2)) - r - 0.8f, Y(at(f, 3)) - r - 0.8f, 2 * r + 1.6f, 2 * r + 1.6f, ink);
            o.rect(X(at(f, 2)) - r, Y(at(f, 3)) - r, 2 * r, 2 * r, hexColour(f[1]));
        } else if (f[0] == "d" && f.size() >= 4) {
            o.rect(X(at(f, 2)) - 1.7f, Y(at(f, 3)) - 1.7f, 3.4f, 3.4f, ink);
            o.rect(X(at(f, 2)) - 1.2f, Y(at(f, 3)) - 1.2f, 2.4f, 2.4f, hexColour(f[1]));
        }
    }
    for (const auto& f : rows) {  // the pole fought for: a mast, the flag on it as high as it has climbed, in its side's colour
        if (f[0] != "p" || f.size() < 5) continue;
        const float sx = X(at(f, 1)), sy = Y(at(f, 2)), up = 10.0f, raised = std::clamp(at(f, 4) / 100.0f, 0.0f, 1.0f);
        o.rect(sx - 1.4f, sy - up - 1, 2.8f, up + 2, ink);
        o.rect(sx - 0.6f, sy - up, 1.2f, up, rgba(0xF4EAD0));
        if (raised > 0) {
            const float fy = sy - 4.0f - (up - 4.0f) * raised;
            o.rect(sx + 0.2f, fy - 0.8f, 7.6f, 5.6f, ink);
            o.rect(sx + 1.0f, fy, 6.0f, 4.0f, hexColour(f[3]));
        }
    }
    for (const auto& f : rows) {  // a call for help: a white ring that beats
        if (f[0] != "c" || f.size() < 3) continue;
        const float r = 5.0f + 3.0f * static_cast<float>(std::fmod(SDL_GetTicks() / 500.0, 1.0)), sx = X(at(f, 1)), sy = Y(at(f, 2));
        o.frame(sx - r, sy - r, 2 * r, 2 * r, 1.5f, rgba(0xFFFFFF, 235));
        o.frame(sx - r - 1.5f, sy - r - 1.5f, 2 * r + 3, 2 * r + 3, 1, rgba(0xC8281E, 235));
    }
    for (const auto& f : rows) {  // towns on top: a square in the holder's colour
        if (f[0] != "t" || f.size() < 5) continue;
        const float r = f[4] == "1" ? 3.4f : f[4] == "2" ? 1.7f : 2.6f, sx = X(at(f, 1)), sy = Y(at(f, 2));
        o.rect(sx - r - 0.8f, sy - r - 0.8f, 2 * r + 1.6f, 2 * r + 1.6f, ink);
        o.rect(sx - r, sy - r, 2 * r, 2 * r, hexColour(f[3]));
    }
    // Where the camera looks.
    {
        float px[4], py[4];
        const std::string view = illyria_minimap_view();
        int n = 0;
        std::istringstream corners(view);
        for (std::string c; n < 4 && corners >> c;) {
            const size_t comma = c.find(',');
            if (comma == std::string::npos) break;
            px[n] = X(static_cast<float>(std::atof(c.c_str()))), py[n] = Y(static_cast<float>(std::atof(c.c_str() + comma + 1)));
            ++n;
        }
        if (n == 4)
            for (int i = 0; i < 4; ++i) {
                o.line(px[i], py[i], px[(i + 1) % 4], py[(i + 1) % 4], 3, rgba(0x000000, 150));
                o.line(px[i], py[i], px[(i + 1) % 4], py[(i + 1) % 4], 1.4f, rgba(0xFFFFFF, 235));
            }
    }
    hits_.insert(hits_.begin(), {x0, y0, mw, mh, 2000});
}

// The open town on its sheet, left of the field: who stands in it, what it earns, what it trains and at what price, where
// its new armies go. The numbers are the page's panel's (illyria_conquest_state's "city"); a press is one of the page's calls.
void Hud::drawTown(Overlay& o, const Json& city, int gold, float w, float h) {
    constexpr float kSize = 12.5f, kLine = 18, kPad = 26, kRow = 22;
    const bool mine = city.flag("mine");
    const float pw = std::min(w - 20, 470.0f);
    const float inner = pw - 2 * kPad;
    town_ = static_cast<int>(city.num("index"));
    townRefits_.clear();
    char buf[160];
    // What goes on the sheet, top to bottom: a line of text, or a button row (left text, right text, what a press is).
    struct Line {
        std::string left, right;
        Colour ink;
        int what;  // -1: text; else a press
        bool on;   // the town is training it
        bool dim;  // cannot be afforded
    };
    std::vector<Line> lines;
    const auto text = [&](const std::string& t, Colour ink = kInk) {
        for (const std::string& l : wrap(o, t, kSize, inner)) lines.push_back({l, "", ink, -1, false, false});
    };
    std::snprintf(buf, sizeof buf, "Walls %d  -  %d gold a day  -  treasury %d", static_cast<int>(city.num("defense")), static_cast<int>(city.num("income")), gold);
    text(buf, kDim);
    const int banner = static_cast<int>(city.num("banner"));
    if (banner >= 0) {
        std::snprintf(buf, sizeof buf, "%s is going up over %s", banner == 0 ? "Your banner" : (city.str("bannerBy") + "'s banner").c_str(), city.str("name").c_str());
        text(buf, kOrange);
        text(banner == 0 ? "Stay in the town until it is up; leaving gives it up." : "Drive them out before it is up. The town trains nothing while they hold it.", kDim);
    }
    if (!mine) {
        text(city.num("dark") > 0 ? "The Darkness holds it. Its men feel neither pain nor fear, and will not run." : "Not yet yours.", kDim);
    } else {
        text("In the town", kOrange);
        const std::vector<Json>& garrison = city.list("garrison");
        if (garrison.empty()) text("Nobody. Train armies below.", kDim);
        else text(city.num("frozen") > 0 ? "The dark frost is on it still, and its well is ice. Send a priest or a hero to the well to bless the town."
                                         : "Wounds close here in a day of peace; at the town's well, in moments.", kDim);
        for (const Json& g : garrison) {
            int men = 0, armies = 0;
            for (const Json& a : g.list("armies")) men += static_cast<int>(a.num("men")), ++armies;
            std::snprintf(buf, sizeof buf, "%s in %s", ig::count(men, "man", "men").c_str(), ig::count(armies, "army", "armies").c_str());
            lines.push_back({buf, "send out", kInk, 1000 + static_cast<int>(g.num("stack")), false, false});
            for (const Json& a : g.list("armies")) {
                // Each squad with its history: rank (a hero's level), kills, battles.
                const int rank = static_cast<int>(a.num("rank")), battles = static_cast<int>(a.num("battles"));
                char hist[96];
                std::snprintf(hist, sizeof hist, "%s%s, %d %s, %d %s", a.flag("hero") ? "level " : "", a.flag("hero") ? std::to_string(rank + 1).c_str() : kRankNames[std::clamp(rank, 0, 3)],
                              static_cast<int>(a.num("kills")), a.num("kills") == 1 ? "kill" : "kills", battles, battles == 1 ? "battle" : "battles");
                std::snprintf(buf, sizeof buf, "   %s  %d/%d", a.str("name").c_str(), static_cast<int>(a.num("men")), static_cast<int>(a.num("of")));
                lines.push_back({buf, hist, rank >= 2 ? kGold : kDim, -2, false, false});
                // The fire option, here where it is bought: given to a plain squad; a squad with it, what it has left
                // and what making that up costs.
                const int refit = static_cast<int>(a.num("refit"));
                if (a.flag("fire")) {
                    std::snprintf(buf, sizeof buf, "      %s: %d of %d left%s", a.str("fireName").c_str(), static_cast<int>(a.num("load")), static_cast<int>(a.num("loadFull")), refit > 0 ? ". Refill:" : "");
                    if (refit > 0) {
                        lines.push_back({buf, "+" + std::to_string(refit) + " gold", kInk, kTownRefit + static_cast<int>(townRefits_.size()), false, gold < refit});
                        townRefits_.push_back({static_cast<int>(g.num("stack")), static_cast<int>(a.num("id"))});
                    } else {
                        lines.push_back({buf, "", kDim, -2, false, false});
                    }
                } else if (refit > 0) {
                    lines.push_back({"      " + a.str("fireLine"), "buy", kInk, kTownRefit + static_cast<int>(townRefits_.size()), false, gold < refit});
                    townRefits_.push_back({static_cast<int>(g.num("stack")), static_cast<int>(a.num("id"))});
                }
            }
        }
        const int producing = static_cast<int>(city.num("producing"));
        const std::vector<Json>& options = city.list("options");
        if (producing >= 0 && producing < static_cast<int>(options.size())) {
            // ("Training Light Cavalry with Molotovs", "Training Archers with fire arrows".)
            std::string with = city.flag("fire") && options[static_cast<size_t>(producing)].num("fire") > 0 ? options[static_cast<size_t>(producing)].str("fireName") : std::string();
            if (with == "Fire arrows") with = "fire arrows";
            if (!with.empty()) with = " with " + with;
            std::snprintf(buf, sizeof buf, "Training %s%s: day %d of %d", options[static_cast<size_t>(producing)].str("type").c_str(), with.c_str(), static_cast<int>(city.num("progress")),
                          static_cast<int>(options[static_cast<size_t>(producing)].num("days")));
            text(buf, kOrange);
        } else {
            text("Training nothing. Choose an army:", kOrange);
        }
        for (size_t i = 0; i < options.size(); ++i) {
            const Json& op = options[i];
            const bool levy = op.num("levy") > 0;
            std::string name = op.str("type") + " (" + std::to_string(static_cast<int>(op.num("strength"))) + ")";
            if (levy) name += " levy x" + std::to_string(static_cast<int>(op.num("levy")));
            char cost[64];
            std::snprintf(cost, sizeof cost, "%dd  %dg  %d/day", static_cast<int>(op.num("days")), static_cast<int>(op.num("cost")), static_cast<int>(op.num("upkeep")));
            const bool withFire = static_cast<int>(i) == producing && city.flag("fire") && op.num("fire") > 0;
            lines.push_back({name, cost, levy ? rgba(0xC79BF2) : kInk, kTownAct + static_cast<int>(i), static_cast<int>(i) == producing && !withFire, gold < op.num("cost")});
            // Its fire option, one line under it: a press trains the squad with it (again: plain). It is paid with the
            // squad, so a squad already paid for is not changed.
            if (op.num("fire") > 0) {
                const bool paid = static_cast<int>(i) == producing && city.flag("paid");
                lines.push_back({"   " + op.str("fireLine"), withFire ? (paid ? "paid" : "on") : paid ? "" : "", kInk, (withFire ? kTownPlain : kTownFire) + static_cast<int>(i), withFire,
                                 (paid && !withFire) || gold < op.num("cost") + op.num("fire")});
            }
        }
        lines.push_back({"Stop training", "", kInk, kTownStop, false, false});
        if (city.flag("choosing")) {
            text("Click one of your towns to send its new armies there.", kOrange);
        } else {
            const std::string to = city.str("vectorTo");
            lines.push_back({to.empty() ? "Send new armies to..." : "New armies march to " + to, to.empty() ? "" : "change", kInk, kTownSend, false, false});
            if (!to.empty()) lines.push_back({"Keep new armies here", "", kInk, kTownKeep, false, false});
        }
        if (city.flag("port")) {
            const int boats = static_cast<int>(city.num("boats")), days = static_cast<int>(city.num("boatDays"));
            std::string port = "Port: " + ig::count(boats, "boat", "boats") + " in harbour";
            if (days) port += ", one on the slips, " + ig::count(days, "day", "days") + " to go";
            text(port, kDim);
            if (!days) {
                std::snprintf(buf, sizeof buf, "%dd  %dg  %d/day", static_cast<int>(city.num("boatTime")), static_cast<int>(city.num("boatCost")), static_cast<int>(city.num("boatUpkeep")));
                lines.push_back({"Build a boat (7 armies)", buf, kInk, kTownBoat, false, gold < city.num("boatCost")});
            }
        }
        text("Rare troops are never trained: levies (violet), ruins, temples and heroes for hire bring them.", kDim);
    }
    lines.push_back({"Close", "", kInk, kTownClose, false, false});
    float ph = 2 * kPad + 26;
    for (const Line& l : lines) ph += l.what < 0 ? kLine : kRow;
    // (A long sheet in a low window is drawn smaller, to fit.)
    const float z = std::min(1.0f, (h - 104) / ph), x0 = 10 / z, y0 = 96 / z, mx = pointerX_ / z, my = pointerY_ / z;
    o.setView(z);
    ui::panel(o, x0, y0, pw, ph);
    o.title(x0 + kPad, y0 + kPad - 4, city.str("name"), kOrange, 19);
    float y = y0 + kPad + 26;
    std::vector<Rect> panel;
    for (const Line& l : lines) {
        if (l.what < 0) {
            const float rw = l.right.empty() ? 0 : o.width(l.right, kSize) + 8;
            o.text(x0 + kPad, y + 2, l.left, l.what == -2 ? kDim : l.ink, fit(o, l.left, kSize, inner - rw));
            if (rw > 0) o.text(x0 + pw - kPad + 8 - rw, y + 2, l.right, l.ink, kSize);  // (a squad's history)
            y += kLine;
            continue;
        }
        const float rx = x0 + kPad - 5, rw = inner + 10, rh = kRow - 2;
        const bool under = mx >= rx && mx < rx + rw && my >= y - 1 && my < y - 1 + rh;
        ui::button(o, rx, y - 1, rw, rh, "", under && !l.dim, l.dim);
        if (l.on) ui::chosen(o, rx + 3, y + 2, rw - 6, rh - 6);
        const float right = l.right.empty() ? 0 : o.width(l.right, kSize) + 8;
        o.text(x0 + kPad, y + 2, l.left, l.on ? ui::kDark : l.dim ? kOff : l.ink, fit(o, l.left, kSize, inner - right));
        if (right > 0) o.text(x0 + pw - kPad + 8 - right, y + 2, l.right, l.on ? ui::kDarkDim : l.dim ? kOff : kDim, kSize);
        panel.push_back({rx, y - 1, rw, rh, l.what});
        y += kRow;
    }
    panel.push_back({x0, y0, pw, ph, kTownSwallow});  // (the sheet takes the click: nothing is ordered through it)
    for (Rect& r : panel) r.x *= z, r.y *= z, r.w *= z, r.h *= z;
    o.setView(1);
    hits_.insert(hits_.begin(), panel.begin(), panel.end());
}

// The fight has stopped (illyria_hud: result): the outcome, how it came, the time and the toll, each squad's count,
// who broke, the heroes fallen and the best squad, with what to do next.
void Hud::drawResult(Overlay& o, const Json& hud, float w, float h) {
    const Json* r = hud.find("result");
    if (!r) return;
    const bool won = r->num("outcome") == 1;
    if (won && hud.flag("first") && !firstDone_) firstDone_ = true, saveSettings();
    const std::string line = r->str("line");
    const std::vector<Json>& rows = r->list("rows");
    constexpr float kRow = 18, kPad = 30;
    const size_t room = static_cast<size_t>(std::max(4.0f, (h - 360 - (r->str("advice").empty() ? 0 : 65)) / kRow));
    const size_t shown = std::min(rows.size(), room);
    std::string fallen;
    for (const Json& f : r->list("fallen")) fallen += (fallen.empty() ? "" : ", ") + f.string;
    // What carries over: the men promoted, and in a march who goes on and who is gone for good.
    const Json* march = hud.find("march");
    const bool settled = march && march->flag("settled");
    const float pw = std::min(w - 20, 700.0f);
    std::vector<std::string> carry;
    char cbuf[200];
    if (settled) {
        const Json* last = march->find("last");
        const bool ended = march->flag("over") && !march->flag("won");  // (a lost battle: nobody goes on)
        const int men = static_cast<int>(march->num("men")), promoted = static_cast<int>(last ? last->num("promoted") : 0);
        const std::string who = ig::count(men, "man", "men") + " in " + ig::count(static_cast<int>(march->num("squads")), "squad", "squads");
        const std::string how = march->flag("won") ? " came through." : men == 1 ? " goes on." : " go on.";
        std::snprintf(cbuf, sizeof cbuf, "Battle %d of %d.%s", static_cast<int>(march->num("battle")), static_cast<int>(march->num("of")),
                      ended ? "" : (" " + who + how + " " + std::to_string(promoted) + " promoted.").c_str());
        carry.push_back(cbuf);
        std::string goneLine;
        if (last && !ended)  // (a lost battle is fought again by all who came to it)
            for (const Json& g : last->list("gone")) goneLine += (goneLine.empty() ? "Gone for good: " : ", ") + g.string;
        for (const std::string& l : wrap(o, goneLine, 13, pw - 2 * kPad)) carry.push_back(l);
        if (march->flag("won")) carry.push_back("The march is won.");
        else if (last && !ended) carry.push_back("Next: " + march->str("next") + ". " + std::to_string(static_cast<int>(last->num("gold"))) + " gold for the purse.");
    } else if (const int promoted = static_cast<int>(r->num("promoted")); promoted > 0) {
        // (A skirmish's men each have a rank; a Conquest's squad has one.)
        carry.push_back(std::to_string(promoted) + (promoted == 1 ? " man promoted." : " men promoted."));
    }
    // Lost: what cost him most, and what to do about it.
    const std::vector<std::string> advice = r->str("advice").empty() ? std::vector<std::string>{} : wrap(o, r->str("advice"), 14, pw - 2 * kPad);
    const float adviceH = advice.empty() ? 0.0f : static_cast<float>(advice.size()) * 19 + 8;
    // A battle of few men: those who fell, by name.
    std::string dead;
    for (const Json& m : r->list("men")) dead += (dead.empty() ? "The fallen: " : ", ") + m.string;
    const std::vector<std::string> men = dead.empty() ? std::vector<std::string>{} : wrap(o, dead, 13, pw - 2 * kPad);
    const float ph = 262 + adviceH + static_cast<float>(men.size()) * 18 + static_cast<float>(shown) * kRow + (rows.size() > shown ? kRow : 0) + (fallen.empty() ? 0 : 20) + static_cast<float>(carry.size()) * 18;
    const float x0 = (w - pw) / 2, y0 = std::max(40.0f, (h - ph) / 2 - 20);
    ui::panel(o, x0, y0, pw, ph);
    const std::string title = won ? "Victory" : r->flag("withdrew") ? "Withdrawn" : "Defeat";  // (a siege called off with light losses)
    o.title(x0 + (pw - o.titleWidth(title, 32)) / 2, y0 + kPad - 4, title, won ? kGold : kRed, 32);
    o.text(x0 + (pw - o.width(line, 14)) / 2, y0 + kPad + 40, line, kInk, 14);
    char buf[160];
    const int secs = static_cast<int>(r->num("seconds"));
    std::snprintf(buf, sizeof buf, "Time %d:%02d     Killed %d     Lost %d", secs / 60, secs % 60, static_cast<int>(r->num("killed")), static_cast<int>(r->num("lost")));
    o.text(x0 + (pw - o.width(buf, 14)) / 2, y0 + kPad + 64, buf, kInk, 14);
    // The squads: name, men left of its strength, killed, and whether it broke.
    const float cName = x0 + kPad, cLeft = x0 + pw - 362, cKilled = x0 + pw - 268, cRank = x0 + pw - 208, cBroke = x0 + pw - 72;
    float y = y0 + kPad + 92;
    for (const std::string& l : advice) o.text(x0 + (pw - o.width(l, 14)) / 2, y, l, kGold, 14), y += 19;
    y = y0 + kPad + 96 + adviceH;
    o.text(cName, y, "Squad", kOrange, 12);
    o.text(cLeft, y, "Left", kOrange, 12);
    o.text(cKilled, y, "Killed", kOrange, 12);
    o.text(cRank, y, "Rank", kOrange, 12);
    y += 22;
    ui::well(o, x0 + kPad - 6, y - 4, pw - 2 * kPad + 12, static_cast<float>(shown) * kRow + 6);
    for (size_t i = 0; i < shown; ++i, y += kRow) {
        const Json& q = rows[i];
        const bool other = q.num("total") == 0;  // (the dead no squad is credited with: no men of its own)
        const bool gone = q.num("alive") == 0 && !other;
        const std::string name = q.str("name");
        o.text(cName, y, name, gone ? kOff : kInk, fit(o, name, 12, cLeft - cName - 10));
        std::snprintf(buf, sizeof buf, "%d / %d", static_cast<int>(q.num("alive")), static_cast<int>(q.num("total")));
        if (!other) o.text(cLeft, y, buf, gone ? kRed : kInk, 12);
        std::snprintf(buf, sizeof buf, "%d", static_cast<int>(q.num("kills")));
        o.text(cKilled, y, buf, kInk, 12);
        if (!gone && !other) {  // the survivors' rank, and how many of them rose in this battle
            const int rank = static_cast<int>(q.num("rank")), up = static_cast<int>(q.num("promoted"));
            std::string rk = q.flag("hero") ? "level " + std::to_string(rank) : std::string(kRankNames[std::clamp(rank, 0, 3)]);
            // (A skirmish's men each have a rank: how many rose. A Conquest's squad has one: it rose.)
            if (up > 0) rk += (rk.empty() ? "+" : "  +") + std::to_string(up);
            o.text(cRank, y, rk, up > 0 ? kGold : kDim, 12);
        }
        if (q.flag("broke")) o.text(cBroke, y, "broke", kRed, 12);
    }
    if (rows.size() > shown) {
        std::snprintf(buf, sizeof buf, "and %zu more", rows.size() - shown);
        o.text(cName, y, buf, kDim, 12);
        y += kRow;
    }
    y += 8;
    if (const std::string best = r->str("best"); !best.empty()) {
        int kills = 0;
        for (const Json& q : rows)
            if (q.str("name") == best) kills = std::max(kills, static_cast<int>(q.num("kills")));
        std::snprintf(buf, sizeof buf, "Best squad: %s, %d killed", best.c_str(), kills);
        o.text(cName, y, buf, kInk, 13);
    }
    y += 20;
    if (!fallen.empty()) {
        const std::string t = "Heroes fallen: " + fallen;
        o.text(cName, y, t, kRed, fit(o, t, 13, pw - 2 * kPad));
        y += 20;
    }
    for (const std::string& l : men) {
        o.text(cName, y, l, kRed, 13);
        y += 18;
    }
    for (const std::string& l : carry) {
        o.text(cName, y, l, kInk, fit(o, l, 13, pw - 2 * kPad));
        y += 18;
    }
    // What next: fight it again, change the army, or the menu. A march's battle is fought once: on to the next (its camp), or to its end.
    const bool ends = march && march->flag("over");
    const char* const kActs[3] = {march ? (!ends ? "Next battle (Enter)" : march->flag("won") ? "The end (Enter)" : "Retry (Enter)") : "Again (Enter)", march ? "" : "Change army (C)", ends && !march->flag("won") ? "Quit (Esc)" : "Menu (Esc)"};
    const float bw = (pw - 2 * kPad - 20) / 3, by = y0 + ph - kPad - 26;
    int acts = 0;
    for (int k = 0; k < 3; ++k) {
        if (!*kActs[k]) continue;
        ++acts;
        const float bx = x0 + kPad + static_cast<float>(k) * (bw + 10);
        ui::button(o, bx, by, bw, 28, kActs[k], k == 0 || (pointerX_ >= bx && pointerX_ < bx + bw && pointerY_ >= by && pointerY_ < by + 28), false, 14);
        hits_.insert(hits_.begin(), {bx, by, bw, 28, kAfterBattle + k});
    }
    hits_.insert(hits_.begin() + acts, {x0, y0, pw, ph, kTownSwallow});  // (a press on the sheet is not one on the field under it)
}

// The hour and the gold, with no words: a round window on the sky, the sun or the moon going over it from left to right, and
// a heap of coins that grows with the purse beside the sum. Under the sky an arrow for each step the clock is quickened.
void Hud::split() {
    const int two = illyria_split();
    say(two < 0 ? "Select two soldiers or more" : "Split: groups " + std::to_string(two / 10) + " and " + std::to_string(two % 10));
}

void Hud::act(Overlay& o, art::Pic pic, const std::string& key, const std::string& label, int hit, bool can, bool on, const std::string& badge, bool off) {
    constexpr float kSize = 46;
    const bool lit = pointerX_ >= actX_ && pointerX_ < actX_ + kSize && pointerY_ >= actY_ && pointerY_ < actY_ + kSize;
    ui::signButton(o, actX_, actY_, kSize, pic, key, lit, on, !can || off, badge);
    if (lit) actLabel_ = label;
    if (can) hits_.push_back({actX_, actY_, kSize, kSize, hit});
    actX_ += kSize + 10;
}

// A card pressed twice: the camera goes to them, as it does for a group's number.
void Hud::cardTwice(int what) {
    const Uint64 now = SDL_GetTicks();
    if (lastCard_ == what && now - lastCardMs_ < 450) illyria_focus_selection(), lastCardMs_ = 0;
    else lastCard_ = what, lastCardMs_ = now;
}

void Hud::formations(Overlay& o, int now) {
    // How they are to stand: each button is the formation itself, nine men seen from above, the enemy up the screen.
    namespace g = illyria::game;
    constexpr float kSize = 38, kTall = 46, kStep = 42;  // (the key under the men)
    actX_ += 10;
    const float y = actY_;
    for (int k = 0; k < g::kPickerCount; ++k) {
        const g::Formation f = g::kPickerOrder[k];
        const float x = actX_;
        const bool lit = pointerX_ >= x && pointerX_ < x + kSize && pointerY_ >= y && pointerY_ < y + kTall, on = now == static_cast<int>(f);
        ui::board(o, x, y, kSize, kTall, lit || on);
        const std::vector<g::FormationSlot> men = g::formationLayout(f, 9, 1.0f);
        float lo = 1e9f, hi = -1e9f, left = 1e9f, right = -1e9f;
        for (const g::FormationSlot& m : men) lo = std::min(lo, m.pos.y), hi = std::max(hi, m.pos.y), left = std::min(left, m.pos.x), right = std::max(right, m.pos.x);
        const float scale = std::min((kSize - 15) / std::max({hi - lo, right - left, 1.0f}), 6.0f);
        for (const g::FormationSlot& m : men) {
            const float mx = x + kSize / 2 + (m.pos.x - (left + right) / 2) * scale, my = y + kSize / 2 - (m.pos.y - (lo + hi) / 2) * scale;
            o.rect(mx - 1.5f, my - 1.5f, 3, 3, on ? kGold : kInk);
        }
        ui::keycap(o, x + kSize - 2, y + kTall + 4, "Shift " + std::to_string(k + 1));
        if (lit) actLabel_ = std::string(g::formationName(f)) + "  (Shift " + std::to_string(k + 1) + ").  " + g::formationPurpose(f);
        hits_.push_back({x, y, kSize, kTall, kFormHit + k});
        actX_ += kStep;
    }
}

void Hud::drawSunAndPurse(Overlay& o, const Json& camp, float y) {
    constexpr float kPi = 3.14159265f, kSky = 66, kBand = kSky * 136 / 112;
    const float sun = static_cast<float>(camp.num("sun")), left = 6, x = left + kBand / 2, mid = y + kBand / 2, sx = x - kSky / 2, sy = mid - kSky / 2;
    // (Conquest::kDuskAt and the rest: the sun sets at 0.61 of the round and rises at 0.975.)
    constexpr float kSet = 0.61f, kRise = 0.975f;
    const float round = sun >= kRise ? sun - 1 : sun;
    const bool day = round < kSet;
    const float along = day ? (round - (kRise - 1)) / (kSet - (kRise - 1)) : (round - kSet) / (kRise - kSet);
    const float red = std::clamp(day ? std::max(1 - along / 0.12f, (along - 0.80f) / 0.12f) : std::max(1 - along / 0.10f, (along - 0.92f) / 0.08f), 0.0f, 1.0f);
    o.rect(x - 2, mid - 2, 4, 4, rgba(0x000000, 1));
    o.image(ui::picture(o, day ? art::Pic::SkyDay : art::Pic::SkyNight), sx, sy, kSky, kSky);
    if (red > 0) o.image(ui::picture(o, art::Pic::SkyDusk), sx, sy, kSky, kSky, rgba(0xFFFFFF, static_cast<uint8_t>(255 * red)));
    constexpr float kOrb = 34;
    const float bx = x - std::cos(kPi * along) * (kSky / 2 - 9), by = mid + 15 - std::sin(kPi * along) * (kSky / 2 + 4);
    o.image(ui::picture(o, day ? art::Pic::Sun : art::Pic::Moon), bx - kOrb / 2, by - kOrb / 2, kOrb, kOrb);
    const float light = day ? 1 - 0.45f * red : 0.30f + 0.25f * red;
    const auto part = [&](float f) { return static_cast<unsigned>(std::clamp(255 * f, 0.0f, 255.0f)); };
    o.image(ui::picture(o, art::Pic::Hills), sx, sy, kSky, kSky, rgba(part(light * (1 + 0.25f * red)) << 16 | part(light * (1 - 0.15f * red)) << 8 | part(light * (day ? 1 - 0.3f * red : 1.15f))));
    o.image(ui::picture(o, art::Pic::Ring), x - kBand / 2, mid - kBand / 2, kBand, kBand);
    // A heap of coins: one more for every 25 gold, to fifteen in three piles.
    const int gold = static_cast<int>(camp.num("gold")), coins = std::clamp((gold + 24) / 25, 0, 15);
    const float px = left + kBand + 22, foot = mid + 12;
    static const int kPile[15] = {1, 1, 0, 1, 2, 1, 0, 2, 1, 0, 2, 1, 0, 2, 0};
    int tall[3] = {0, 0, 0};
    for (int i = 0; i < coins; ++i) ++tall[kPile[i]];
    const unsigned coin = ui::picture(o, art::Pic::Coin);
    for (const int pile : {0, 2, 1})
        for (int i = 0; i < tall[pile]; ++i) {
            const float jog = static_cast<float>((i * 7 + pile * 3) % 5) * 0.5f - 1;  // (nobody stacks them straight)
            o.image(coin, px + static_cast<float>(pile) * 16 - 14 + jog, foot - 8 - 4.6f * static_cast<float>(i) + (pile == 1 ? 6.0f : 0.0f), 28, 28.0f * 28 / 44);
        }
    ui::line(o, px + 42, mid - 9, std::to_string(gold), rgba(0xF2D88A), 21);
    const float r = kBand / 2 - 4;
    for (int i = 1, n = static_cast<int>(camp.num("speed")); i < n && i < 6; ++i) {
        const float ax = x - 13 + 11 * static_cast<float>(i - 1), ay = mid + r + 8;
        o.triangle(ax - 1, ay - 1, rgba(0x000000, 160), ax - 1, ay + 13, rgba(0x000000, 160), ax + 11, ay + 6, rgba(0x000000, 160));
        o.triangle(ax, ay + 1, rgba(0xEFE6D2), ax, ay + 11, rgba(0xEFE6D2), ax + 8, ay + 6, rgba(0xEFE6D2));
    }
}

void Hud::draw(Overlay& o, float w, float h) {
    hits_.clear();
    narrate();
    if (film_) {
        drawFilm(o, w, h);
        if (film_) return;
    }
    if (showStats_ && (!notice_.empty() || menu_)) o.text(6, 4, perf_, kGold, 10);  // (in play, the status bar carries it)
    if (!notice_.empty()) {
        ui::backdrop(o, w, h);
        const float tw = o.titleWidth(notice_, 26);
        ui::plate(o, (w - tw) / 2 - 30, h * 0.4f - 18, tw + 60, 62);
        o.title((w - tw) / 2, h * 0.4f, notice_, kOrange, 26);
        return;
    }
    if (menu_) {
        // The pages are laid out on a sheet of about 1000 x 660 points, fitted to the window (page() makes it smaller for a taller one).
        zoomTo(o, std::clamp(std::min(w / 1000, h / 660), 0.5f, 1.6f));
        winW_ = w, winH_ = h;
        hoverRow_ = -1;
        viewed_ = false;
        drawMenu(o, w / menuZoom_, h / menuZoom_);
        if (!viewed_) illyria_menu_view(0, 0);
        for (Rect& r : hits_) r.x *= menuZoom_, r.y *= menuZoom_, r.w *= menuZoom_, r.h *= menuZoom_;
        o.setView(1);
        drawAfterFilm(o, w, h);
        return;
    }
    menuZoom_ = 1;
    if (rollOpen()) return drawRoll(o, w, h);
    if (const Json landing = read(illyria_landing()); landing.find("t")) return drawLanding(o, landing, w, h);
    const Json hud = read(illyria_hud());
    // The clean picture: nothing over the field but what must be answered (a deployment, a result) or read (paused, said).
    if (hidden_ && !hud.flag("deploy") && !hud.find("result") && !help_) {
        drawSaid(o, w, h);
        return;
    }
    const Json camp = read(illyria_conquest_state());
    const bool conquest = camp.find("day") != nullptr;
    const Json lab = read(illyria_mode_hud());  // the Tactics Lab's drill, when one is played (its own cards: drawLabPlay)
    const bool inLab = lab.flag("lab");
    char buf[256];

    // No bar and no words over the field: in a war the sun and the purse are pictures in the corner (the towns and the land are
    // on the small map), a halt is two bars, a quickened clock its arrows. A battle's goal is said at its deployment.
    if (showStats_) o.text(6, 4, perf_, kGold, 10);
    if (conquest) {
        const int day = static_cast<int>(camp.num("day"));
        drawSunAndPurse(o, camp, showStats_ ? 22.0f : 10.0f);
        if (day != savedDay_) {
            savedDay_ = day;
            saveConquest();
        }
        lastDay_ = day;
    }
    if (conquest ? camp.flag("paused") : hud.flag("paused"))
        for (const float x : {w / 2 - 15, w / 2 + 5}) o.rect(x - 1, 13, 12, 32, rgba(0x000000, 150)), o.rect(x, 14, 10, 30, rgba(0xEFE6D2));
    {  // The menu: three strokes on an iron stud in the corner, over the small map.
        const float x = w - 42, y = 6;
        ui::board(o, x, y, 34, 28, pointerX_ >= x && pointerX_ < x + 34 && pointerY_ >= y && pointerY_ < y + 28, 4);
        for (int i = 0; i < 3; ++i) o.rect(x + 9, y + 8 + 5 * static_cast<float>(i), 16, 2.5f, rgba(0xE9CF94));
        hits_.push_back({x, y, 34, 28, kMenuHit});
    }
    if (hud.flag("planning")) {
        char plan[160];
        if (hud.flag("routing")) std::snprintf(plan, sizeof plan, "Laying a route.  Click the last point twice, or let go of Shift, and they go   %s: drop", keyNow(SDL_SCANCODE_BACKSPACE).c_str());
        else std::snprintf(plan, sizeof plan, "PLANNING  %d held   %s: send   Backspace: drop", static_cast<int>(hud.num("planned")), keyNow(SDL_SCANCODE_GRAVE).c_str());
        const float pw = o.width(plan, 14);
        ui::board(o, (w - pw) / 2 - 16, 60, pw + 32, 30);
        o.text((w - pw) / 2, 68, plan, rgba(0xD680FF, 255), 14);
    }

    // A battle's start and end: the deployment and its one-line briefing; a host chased off the field.
    // The box beside the minimap (the flag, a siege's doors: drawn below) and how wide it is; a banner as wide as `bw` stands in the
    // middle of the screen, or as near it as leaves that box clear.
    const auto captureWidth = [&](const Json& cap) {
        float nameW = 0;
        for (const Json& g : cap.list("gates")) nameW = std::max(nameW, o.width(g.str("name") + " 100%", 14));
        return std::max(nameW + 110 + 3 * 8, o.width(cap.str("text"), 14) + 2 * 8);
    };
    const auto clearMid = [&](float bw) {
        const Json* cap = hud.find("capture");
        if (!cap || !cap->flag("on")) return w / 2;
        const float right = w - std::clamp(h * 0.18f, 96.0f, 260.0f) - 30 - captureWidth(*cap) - 8;
        return std::max(8 + bw / 2, std::min(w / 2, right - bw / 2));
    };
    if (inLab) {
        drawLabPlay(o, lab, hud, w, h);
    } else if (const Json* g = hud.find("guide"); g && hud.num("routed", -1) < 0) {
        // The first battle: the step, what to do, and an arrow over the place it is about.
        const std::vector<std::string> lines = wrap(o, g->str("text"), 17, std::min(w - 60, 560.0f));
        std::snprintf(buf, sizeof buf, "First battle  %d of %d", static_cast<int>(g->num("step")), static_cast<int>(g->num("of")));
        float bw = o.width(buf, 13);
        for (const std::string& l : lines) bw = std::max(bw, o.width(l, 17));
        bw += 44;
        const float bh = 40 + 23 * static_cast<float>(lines.size()), mid = clearMid(bw), bx = mid - bw / 2;
        o.rect(bx, 64, bw, bh, rgba(0x000000, 200));
        o.frame(bx, 64, bw, bh, 1.5f, kGold);
        o.text(mid - o.width(buf, 13) / 2, 71, buf, kGold, 13);
        float ty = 92;
        for (const std::string& l : lines) o.text(mid - o.width(l, 17) / 2, ty, l, kInk, 17), ty += 23;
        if (g->find("x")) placeArrow(o, *g, 64 + bh + 24);
    } else if (hud.flag("stays")) {  // won, and the walk goes on: only where the road does
        if (const Json* goal = hud.find("goal")) placeArrow(o, *goal, 60, w, h - 170);
    } else if (hud.flag("deploy")) {
        if (const Json* goal = hud.find("goal")) placeArrow(o, *goal, 130);
        const std::string t = "Place your line. Enter to begin", brief = hud.str("brief");
        const float bw = std::max(o.width(t, 22), o.width(brief, 14)) + 40, mid = clearMid(bw);
        o.rect(mid - bw / 2, 78, bw, brief.empty() ? 40 : 64, rgba(0x000000, 170));
        o.text(mid - o.width(t, 22) / 2, 86, t, kGold, 22);
        if (!brief.empty()) o.text(mid - o.width(brief, 14) / 2, 118, brief, kInk, 14);
    } else if (const std::string brief = hud.str("brief"); hud.flag("opening") && !brief.empty() && hud.num("routed", -1) < 0 && !hud.find("result")) {
        // The fight is on: what it is for, for its first seconds.
        if (const Json* goal = hud.find("goal")) placeArrow(o, *goal, 110);
        const float bw = o.width(brief, 20) + 36, mid = clearMid(bw);
        o.rect(mid - bw / 2, 72, bw, 36, rgba(0x000000, 150));
        o.text(mid - o.width(brief, 20) / 2, 79, brief, kGold, 20);
    } else if (const int routed = static_cast<int>(hud.num("routed", -1)); routed >= 0 && !hud.find("result")) {
        const bool mine = routed == static_cast<int>(hud.num("side"));
        const std::string t = mine ? "Your host has quit the field" : "The enemy has quit the field";
        // The pursuit: the horse and the light foot ride the runners down until it is called.
        const int left = static_cast<int>(hud.num("pursuit"));
        const std::string u = left <= 0 ? "" : (mine ? "They are riding your men down: " : "Ride them down: ") + std::to_string(left) + " s";
        const float bw = std::max(o.width(t, 24), o.width(u, 15)) + 28;
        o.rect((w - bw) / 2, h * 0.24f - 8, bw, u.empty() ? 42 : 66, rgba(0x000000, 170));
        o.text((w - o.width(t, 24)) / 2, h * 0.24f, t, mine ? kRed : kGold, 24);
        if (!u.empty()) o.text((w - o.width(u, 15)) / 2, h * 0.24f + 34, u, kInk, 15);
    } else if (const std::string ending = hud.str("ending"); !ending.empty() && !hud.find("result")) {
        // A battle nobody is fighting, or its limit: who gives way, and the seconds left (Battle::endingLine).
        const float bw = o.width(ending, 20) + 28;
        o.rect((w - bw) / 2, h * 0.24f - 8, bw, 38, rgba(0x000000, 170));
        o.text((w - o.width(ending, 20)) / 2, h * 0.24f, ending, kGold, 20);
    }
    if (lab.str("mode") == "koth") drawKothPlay(o, lab, w, h);
    if (lab.str("mode") == "ctf") drawCtfPlay(o, lab, w, h);
    const bool matchEnd = matchOver(lab);
    if (const Json* cap = hud.find("capture"); !conquest && cap && cap->flag("on")) {
        // A siege's clock, beside the minimap: each door's strength, and the flag (what blocks it, or how far it has climbed).
        const std::vector<Json>& gates = cap->list("gates");
        const float mh = std::clamp(h * 0.18f, 96.0f, 260.0f);
        constexpr float kRowH = 22, kBarW = 110, kPad = 8;
        const std::string line = cap->str("text");
        const float pw = captureWidth(*cap);
        const float ph = kRowH * static_cast<float>(gates.size() + 2) + kPad, px = w - mh - 30 - pw, py = 42;
        o.rect(px, py, pw, ph, rgba(0x000000, 150));
        float y = py + kPad;
        const auto bar = [&](float x, float fill, Colour c) {
            o.rect(x, y + 3, kBarW, 10, rgba(0x000000, 200));
            o.rect(x + 1, y + 4, (kBarW - 2) * std::clamp(fill, 0.0f, 1.0f), 8, c);
        };
        for (const Json& g : gates) {
            const int hp = static_cast<int>(g.num("hp"));
            o.text(px + kPad, y, g.str("name") + (hp > 0 ? " " + std::to_string(hp) + "%" : " down"), hp > 0 ? kInk : kRed, 14);
            bar(px + pw - kPad - kBarW, static_cast<float>(hp) / 100.0f, hp > 30 ? kGold : kRed);
            y += kRowH;
        }
        o.text(px + kPad, y, line, cap->flag("blocked") ? kRed : kInk, 14);
        y += kRowH;
        bar(px + kPad, static_cast<float>(cap->num("p")) / 100.0f, cap->flag("mine") ? kGold : kRed);  // (whose flag is climbing)
    }
    const std::string notice = hud.str("notice");
    if (!notice.empty()) o.text((w - o.width(notice, 16)) / 2, 40, notice, kRed, 16);
    if (conquest && camp.flag("noArmy") && !warOver(camp)) {  // no army anywhere: say so, and what to do
        const std::string t = "Your army has been destroyed";
        const std::string u = camp.num("cities") > 0 ? "Click a town you hold and train new armies there." : "You hold no town to train armies in.";
        const float bw = std::max(o.width(t, 32), o.width(u, 16)) + 40;
        o.rect((w - bw) / 2, h * 0.3f - 12, bw, 82, rgba(0x000000, 170));
        o.text((w - o.width(t, 32)) / 2, h * 0.3f, t, kRed, 32);
        o.text((w - o.width(u, 16)) / 2, h * 0.3f + 44, u, kInk, 16);
    }
    {  // Tidings: the newest, as the film's words are written, coming and going softly. What is plain on the field is not told.
        const std::vector<Json>& events = hud.list("events");
        for (size_t k = events.size(); k-- > 0;) {
            if (!events[k].flag("tidings")) continue;
            const float sec = static_cast<float>(events[k].num("age")) / 30.0f;  // (ticks of the world: 30 a second)
            const float alpha = std::clamp(std::min(sec / 0.5f, (6.0f - sec) / 1.2f), 0.0f, 1.0f);
            const std::vector<std::string> rows = wrap(o, events[k].str("text"), 20, std::min(760.0f, w * 0.6f));
            float ty = h * 0.74f - 34 * static_cast<float>(rows.size());  // (where the film's words stand, clear of the names on the land)
            for (const std::string& row : rows) caption(o, w / 2, ty, row, 22, alpha), ty += 34;
            break;
        }
    }

    // By the cursor, for the squads selected: what a click on a work will do to it ("Fire arrows at the palisade") or
    // why it will do nothing, in gold or red.
    if (pointerX_ >= 0 && !menu_ && pointerY_ > 40 && pointerY_ < h - 120) {
        const std::string said = illyria_hover_words(pointerX_, pointerY_);
        if (said.size() > 1) {
            const std::string words = said.substr(1);
            const float size = 13.0f, gw = o.width(words, size);
            const float gx = std::min(pointerX_ + 14, w - gw - 14);
            o.rect(gx, pointerY_ + 12, gw + 8, size + 5, rgba(0x000000, 190));
            o.text(gx + 4, pointerY_ + 13, words, said[0] == '-' ? kRed : kGold, size);
        }
    }
    // Names of towns and places when the view is high.
    const size_t sel = static_cast<size_t>(hud.num("selCount"));
    const std::vector<Json>& squads = hud.list("squads");
    const bool squadCards = !squads.empty();
    // The squad cards: every squad has one (card_layout.h: one row of full cards, then in a wide window two rows of
    // compact ones, then pages), so the strip's height depends on how many there are. Its top is what the selection
    // line, the names of places and the inspect line keep above. Their order is by role (cardOrder), the lord first.
    std::vector<int> cardRanks;
    for (const Json& q : squads) cardRanks.push_back(ig::cardRoleRank(q.str("type")));
    const std::vector<int> cardOrder = ig::cardOrder(cardRanks);
    const int cardCount = static_cast<int>(squads.size());
    const ig::CardLayout cards = ig::layoutCards(cardCount, w - 16, ig::cardRowsFor(w));
    const float cardsTop = h - 8 - (squadCards ? ig::cardStripHeight(cards) : ig::kCardH);
    cardPage_ = cards.paged ? std::clamp(cardPage_, 0, cards.pages - 1) : 0;
    // A squad newly the selection (Tab, J, a box on the field) on another page: the strip turns to it.
    if (const int now = static_cast<int>(hud.num("selected")); now != cardSelected_) {
        cardSelected_ = now;
        if (cards.paged && now >= 0)
            for (int k = 0; k < cardCount; ++k)
                if (static_cast<int>(squads[static_cast<size_t>(cardOrder[static_cast<size_t>(k)])].num("i")) == now) cardPage_ = k / cards.perPage;
    }
    stripX_ = 0, stripY_ = squadCards ? cardsTop : 0, stripW_ = squadCards ? w : 0, stripH_ = squadCards ? h - cardsTop : 0;
    stripPaged_ = cards.paged;
    cardPages_ = cards.pages;
    std::vector<Rect> townHits;  // taps on towns' markers and names, added after the armies' flags (which come first where they overlap)
    {
        std::istringstream lines(illyria_labels());
        std::string line;
        while (std::getline(lines, line)) {
            std::vector<std::string> f;
            size_t from = 0;
            for (int i = 0; i < 5; ++i) {  // kind|colour|x|y|town|name
                const size_t bar = line.find('|', from);
                if (bar == std::string::npos) break;
                f.push_back(line.substr(from, bar - from));
                from = bar + 1;
            }
            if (f.size() < 5) continue;
            const std::string name = line.substr(from);
            const int townId = std::atoi(f[4].c_str());
            const float x = static_cast<float>(std::atof(f[2].c_str())), y = static_cast<float>(std::atof(f[3].c_str()));
            // A name is drawn whole or not at all: it fades over the last stretch before a screen edge or a strip
            // of the HUD (the bar above; below, the selection line and the cards), and goes when it would be cut.
            const float size = f[0] == "1" ? 13.0f : 11.0f;
            const float nw = name.empty() ? 0.0f : o.width(name, size);
            const float stripTop = squadCards ? cardsTop - (sel > 0 ? 34.0f : 6.0f) : h - (sel > 0 ? 104.0f : 12.0f);
            const bool markerShown = y + 2 < stripTop && x > 6 && x < w - 6;
            const Colour c = hexColour(f[1]);
            if (conquest && markerShown && townId >= 0 && (f[0] == "0" || f[0] == "1")) townHits.push_back({x - 8, y, 16, 16, 5000 + townId});  // (the marker is a tap on its town)
            if (markerShown && (f[0] == "0" || f[0] == "1" || f[0] == "7")) {  // a marker: the holder's colour in a dark frame with a light top edge
                o.rect(x - 6, y + 2, 12, 12, rgba(0x000000, 200));
                o.rect(x - 5, y + 3, 10, 10, c);
                o.rect(x - 5, y + 3, 10, 2, rgba(0xFFFFFF, 70));
            }
            if (name.empty()) continue;
            float lx = x + 8;
            if (conquest && (f[0] == "0" || f[0] == "1")) {  // a town's name clears the flag of an army standing in it
                for (const Json& st : camp.list("stacks")) {
                    if (!st.flag("pennant")) continue;
                    const float sx = static_cast<float>(st.num("x")), sy = static_cast<float>(st.num("y"));
                    if (sy + 9 > y + 2 && sy - 11 < y + 15 && sx - 14 < lx + nw && sx + 14 > lx) lx = std::max(lx, sx + 16);
                }
            }
            if (lx + nw > w - 6 && x - 8 - nw >= 6) lx = x - 8 - nw;  // no room on the right: the left of the marker
            const float room = std::min({lx - 6, w - 6 - (lx + nw), stripTop - (y + 2 + size + 2), y + 2 - 36});
            if (room < 0) continue;
            if (miniW0_ > 0 && lx < miniX_ + miniW0_ + 6 && lx + nw > miniX_ - 6 && y + 2 < miniY_ + miniH0_ + 6 && y + 2 + size > miniY_ - 6) continue;  // (under the minimap)
            const float fade = std::min(1.0f, room / 24.0f);
            const auto alpha = [fade](uint8_t v) { return static_cast<uint8_t>(v * fade); };
            // names carry a dark shadow, so they read over forest, field and water alike
            const Colour ink = f[0] == "2" || f[0] == "7" ? kDim : f[0] == "6" && f[1] != "#ffffff" ? c : kInk;  // (an old battlefield's in its own colour)
            static const float kOutline[5][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 1}};
            if (conquest && townId >= 0 && (f[0] == "0" || f[0] == "1") && fade > 0.5f) townHits.push_back({lx, y + 2, nw, size + 2, 5000 + townId});  // (and so is its name)
            for (const auto& d : kOutline) o.text(lx + d[0], y + 2 + d[1], name, rgba(0x000000, alpha(190)), size);
            o.text(lx, y + 2, name, {ink.r, ink.g, ink.b, alpha(ink.a)}, size);
        }
    }

    // The selection box being dragged.
    {
        float x0, y0, x1, y1;
        if (std::sscanf(illyria_drag_box(), "%f %f %f %f", &x0, &y0, &x1, &y1) == 4)
            o.frame(std::min(x0, x1), std::min(y0, y1), std::abs(x1 - x0), std::abs(y1 - y0), 1.5f, rgba(0xFFFFFF, 220));
    }

    if (conquest) {
        // From high up, where men are specks, each army is a small plain pennant to click; near by, its men are enough.
        const unsigned selected = static_cast<unsigned>(camp.num("selected"));
        for (const Json& s : camp.list("stacks")) {
            if (!s.flag("pennant")) continue;
            const float x = static_cast<float>(s.num("x")), y = static_cast<float>(s.num("y"));
            const unsigned id = static_cast<unsigned>(s.num("id"));
            const Colour c = hexColour(s.str("color"));
            const Colour edge = id == selected ? kGold : rgba(0x000000, 210);
            o.rect(x - 1, y - 14, 2, 16, rgba(0x000000, 220));  // the pole, its foot where the army stands
            for (int i = 0; i < 9; ++i) o.rect(x, y - 15 + static_cast<float>(i), i < 5 ? 5.0f + 2.0f * static_cast<float>(i) : 21.0f - 2.0f * static_cast<float>(i), 1, edge);
            for (int i = 1; i < 8; ++i) o.rect(x + 1, y - 15 + static_cast<float>(i), i < 5 ? 2.0f + 2.0f * static_cast<float>(i) : 18.0f - 2.0f * static_cast<float>(i), 1, c);
            hits_.push_back({x - 6, y - 18, 24, 24, 1000 + static_cast<int>(id)});
        }
        for (const Rect& r : townHits) hits_.push_back(r);
    }

    // The march of the selected stack: when it gets there.
    if (conquest) {
        if (const Json* m = camp.find("march")) {
            const double ticks = m->num("ticks"), perDay = std::max(1.0, m->num("perDay")), perSecond = std::max(1.0, m->num("perSecond"));
            const int speed = camp.flag("paused") ? 1 : std::max(1, static_cast<int>(camp.num("speed")));
            // Days and hours of the game's calendar (a day is perDay ticks), rounded up to the hour so a stack never "arrives in 0h".
            const int hours = std::max(1, static_cast<int>(std::ceil(ticks / perDay * 24.0)));
            const int secs = std::max(1, static_cast<int>(std::lround(ticks / perSecond / speed)));
            char when[64], clock[48];
            if (hours >= 24) std::snprintf(when, sizeof when, "%dd %dh", hours / 24, hours % 24);
            else std::snprintf(when, sizeof when, "%dh", hours);
            if (secs < 60) std::snprintf(clock, sizeof clock, "%d s", secs);
            else if (secs < 600 && secs % 60) std::snprintf(clock, sizeof clock, "%d min %d s", secs / 60, secs % 60);
            else std::snprintf(clock, sizeof clock, "%d min", secs / 60);
            std::snprintf(buf, sizeof buf, "On the march: arrives in %s  (%s at %dx)", when, clock, speed);
            const float mw = o.width(buf, 14), my = !notice.empty() || hud.flag("planning") ? 94.0f : 40.0f;
            o.rect((w - mw) / 2 - 10, my - 4, mw + 20, 24, rgba(0x000000, 170));
            o.text((w - mw) / 2, my, buf, kGold, 14);
        }
    }

    // What waits where the selection is going (illyria_conquest_state: forecast), under the march's line when there is one.
    if (conquest) {
        if (const std::string foe = camp.str("forecast"); !foe.empty()) {
            const float fw = o.width(foe, 14), fy = (camp.find("march") ? (!notice.empty() || hud.flag("planning") ? 94.0f : 40.0f) + 26 : (!notice.empty() || hud.flag("planning") ? 94.0f : 40.0f)) - 4;
            o.rect((w - fw) / 2 - 10, fy, fw + 20, 24, rgba(0x000000, 170));
            o.text((w - fw) / 2, fy + 4, foe, kInk, 14);
        }
    }

    // The selection and the squad cards, bottom left: the cards along the foot, over them a line about the squad under
    // the pointer (else the selection), and over that the orders that can be given now, each a sign with its key.
    const auto under = [&](float x, float y, float bw, float bh) { return pointerX_ >= x && pointerX_ < x + bw && pointerY_ >= y && pointerY_ < y + bh; };
    const auto history = [&](const Json& q) {
        const int battles = static_cast<int>(q.num("battles")), kills = static_cast<int>(q.num("kills"));
        return (q.num("level") > 0 ? "level " + std::to_string(static_cast<int>(q.num("level"))) : std::string(kRankNames[std::clamp(static_cast<int>(q.num("rank")), 0, 3)])) + ", " + std::to_string(kills) +
               (kills == 1 ? " kill" : " kills") + (battles > 0 ? ", " + std::to_string(battles) + (battles == 1 ? " battle" : " battles") : "");
    };
    std::string about;
    if (sel > 0) {
        about = hud.str("selLabel") == "Mixed" ? "" : hud.str("selLabel");
        for (const Json& q : squads)
            if (static_cast<int>(q.num("i")) == static_cast<int>(hud.num("selected")) && hud.num("selected") >= 0) about += "  -  " + history(q) + (q.str("guards").empty() ? "" : "  -  guards " + q.str("guards"));
    }
    const Colour side = hexColour(hud.str("colour"));  // the player's colour (palette.h): the cloth on the cards, and their bars
    const float cw = cards.width, ch = cards.height;
    const std::vector<Json>& marksLow = hud.list("marksLow");
    const Json* guide = hud.find("guide");
    const std::vector<Json> guideSquads = guide ? guide->list("squads") : std::vector<Json>{};
    bool tipDrawn = false;
    for (int k = 0; k < cardCount; ++k) {
        const int cell = ig::cardCell(cards, cardCount, cardPage_, k);
        if (cell < 0) continue;  // (on another page)
        const Json& q = squads[static_cast<size_t>(cardOrder[static_cast<size_t>(k)])];
        const ig::CardRect at = ig::cardCellRect(cards, cell, 8, cardsTop);
        const float x = at.x, y = at.y;
        const int i = static_cast<int>(q.num("i")), sq = static_cast<int>(q.num("sel"));
        const bool mine = q.flag("mine"), lit = under(x, y, cw, ch);
        // A card over one of the selection's ground markers (illyria_hud: marksLow) lets the ground show through.
        const bool overMark = std::any_of(marksLow.begin(), marksLow.end(), [&](const Json& m) { return at.has(static_cast<float>(m.num("x")), static_cast<float>(m.num("y"))); });
        const uint8_t solid = overMark ? 110 : 255;
        ig::CardFacts facts;
        facts.rallyIn = static_cast<int>(q.num("rallyIn"));
        facts.calling = q.flag("calling"), facts.answering = q.flag("answering"), facts.hold = q.flag("hold"), facts.idle = q.flag("idle");
        facts.posted = q.flag("posted");
        facts.holdFire = q.flag("holdFire");
        facts.guarding = !q.str("guards").empty(), facts.guarded = q.flag("guarded");
        facts.lit = q.flag("lit");
        facts.sat = static_cast<int>(q.num("sat")), facts.satMax = static_cast<int>(q.num("satMax"));
        facts.ammo = static_cast<int>(q.num("ammo")), facts.ammoMax = static_cast<int>(q.num("ammoMax"));
        facts.bought = q.flag("bought");
        facts.rank = q.num("level") > 0 ? 0 : static_cast<int>(q.num("rank"));  // (a hero's is his level: the line says it)
        const ig::CardStatus status = ig::cardStatus(facts);
        const bool broken = status == ig::CardStatus::Broken;
        const ig::CardFace face = ig::cardFace(cw, ch);
        if (sq) o.rect(x - 3, y - 3, cw + 6, ch + 6, rgba(0xF2B33C, 110));
        // The first battle's step is about this squad: its card glows until it is picked.
        if (guide && !sq && std::any_of(guideSquads.begin(), guideSquads.end(), [&](const Json& g) { return static_cast<int>(g.number) == i; })) {
            const float beat = 0.5f + 0.5f * std::sin(static_cast<float>(SDL_GetTicks() % 1257) / 200.0f);
            o.rect(x - 4, y - 4, cw + 8, ch + 8, rgba(0xF2B33C, static_cast<uint8_t>(90 + 165 * beat)));
        }
        ui::board(o, x, y, cw, ch, sq != 0, face.rim);
        // His face: grey while they run, dim when they are an ally's.
        const Colour tint = broken ? rgba(0x7A7A80, solid) : !mine ? rgba(0xA09C96, solid) : lit || sq ? rgba(0xFFFFFF, solid) : rgba(0xE2DCD0, solid);
        if (!ui::face(o, q.str("type"), side, x + face.faceX, y + face.faceY, face.face, tint)) o.image(ui::picture(o, art::Pic::Shield), x + face.faceX + 8, y + face.faceY + 8, face.face - 16, face.face - 16, tint);
        o.shade(x + face.rim, y + face.barY - 16, cw - 2 * face.rim, 16, rgba(0x000000, 0), rgba(0x000000, 200));
        o.rect(x + face.rim, y + face.barY, cw - 2 * face.rim, ch - face.barY - face.rim, rgba(0x0B0806, 235));
        ui::strength(o, x + face.barX, y + face.barY + 1, face.barW, face.barH, static_cast<int>(q.num("alive")), static_cast<int>(q.num("total")), static_cast<float>(q.num("health", 100)) / 100.0f, broken ? rgba(0xD8D4CC) : side);
        // Its state, the most urgent one: a sign in the corner; a broken squad's white flag, and the seconds to its rally.
        const auto sign = [&](art::Pic pic, float sx, float sy, float size, Colour c) { o.image(ui::picture(o, pic), sx, sy, size, size, c); };
        const float mark = face.mark, mx = x + cw - face.rim - mark - 1, my = y + face.rim + 1;
        const auto plate = [&] { o.rect(mx, my, mark, mark, rgba(0x000000, 135)); };
        const float beat = 0.6f + 0.4f * std::sin(static_cast<float>(SDL_GetTicks() % 628) / 100.0f);
        switch (status) {
            case ig::CardStatus::Broken: {
                plate(), sign(art::Pic::Flag, mx + 1, my + 1, mark - 2, rgba(0xFFFFFF));
                const std::string left = ig::cardStatusWord(facts);
                o.text(mx - o.width(left, 12) - 3, my + 2, left, rgba(0xFFFFFF), 12);
                break;
            }
            case ig::CardStatus::Lit: plate(), sign(art::Pic::Detonate, mx + 1, my + 1, mark - 2, rgba(0xFF9050, static_cast<uint8_t>(255 * beat))); break;
            case ig::CardStatus::Calling: plate(), sign(art::Pic::Help, mx + 1, my + 1, mark - 2, rgba(0xFF7050, static_cast<uint8_t>(255 * beat))); break;
            case ig::CardStatus::Answering: plate(), sign(art::Pic::Rally, mx + 1, my + 1, mark - 2, rgba(0xFFFFFF)); break;
            case ig::CardStatus::Guarding: case ig::CardStatus::Guarded: plate(), sign(art::Pic::Search, mx + 1, my + 1, mark - 2, rgba(0xFFFFFF)); break;
            case ig::CardStatus::Hold: plate(), sign(art::Pic::Shield, mx + 1, my + 1, mark - 2, rgba(0xFFFFFF)); break;
            case ig::CardStatus::Idle: plate(), sign(art::Pic::Idle, mx + 1, my + 1, mark - 2, rgba(0xCFE4FF)); break;
            case ig::CardStatus::Posted: case ig::CardStatus::None: break;
        }
        // What it has left to throw, over the foot of the picture; its rank, gold studs up the left side.
        float px = x + face.rim + 2;
        const float py = y + face.barY - 15;
        const auto left = [&](art::Pic pic, int n) {
            sign(pic, px, py, 14, n ? rgba(0xFFFFFF) : rgba(0x8A8074));
            o.text(px + 14, py, std::to_string(n), n ? kInk : kRed, 12);
            px += 16 + o.width(std::to_string(n), 12);
        };
        if (facts.holdFire) sign(art::Pic::Hold, px, py, 14, rgba(0xFFFFFF)), px += 15;
        if (ig::cardShowsSatchels(facts)) left(art::Pic::Satchel, facts.sat);
        if (ig::cardShowsAmmo(facts)) left(q.str("type") == "Archers" ? art::Pic::FireArrow : art::Pic::Fireball, facts.ammo);
        for (int p = 0; p < ig::cardRankPips(facts); ++p) {
            const float cx = x + face.rim + 6, cy = y + face.rim + 7 + 9 * static_cast<float>(p);
            for (const auto& [r, c] : {std::pair{5.0f, rgba(0x000000, 190)}, {3.6f, rgba(0xF0CE74)}}) o.triangle(cx - r, cy, c, cx + r, cy, c, cx, cy - r, c), o.triangle(cx - r, cy, c, cx + r, cy, c, cx, cy + r, c);
        }
        hits_.push_back({x, y, cw, ch, -1 - i});
        if (lit) {
            const std::string word = facts.posted && status == ig::CardStatus::Posted ? "" : ig::cardStatusSays(facts);
            const int total = static_cast<int>(q.num("total"));
            about = q.str("name") + (total > 1 ? "  " + std::to_string(static_cast<int>(q.num("alive"))) + " of " + std::to_string(total) : "") + "  -  " + history(q) + (word.empty() ? "" : "  -  " + word);
        }
        // What its kind is for, over the cards, the first time the kind is picked (illyria_hud: tip).
        if (const std::string tip = hud.str("tip"); sq && !tip.empty() && !tipDrawn) {
            tipDrawn = true;
            const float tw = o.width(tip, 13) + 28;
            ui::board(o, 8, cardsTop - 146, tw, 28);
            o.text(22, cardsTop - 139, tip, kInk, 13);
        }
    }
    if (!about.empty()) ui::line(o, 12, cardsTop - 25, about, kGold, 14);
    // The first-order hint, one line for a battle and a Conquest, until the first order is given (then it fades and
    // is not shown again on this device).
    if (!hintSeen_) {
        if (hud.num("orders") > 0 && hintFade_ < 0) hintFade_ = 45;
        if (hintFade_ > 0 && --hintFade_ == 0) {
            hintSeen_ = true;
            saveSettings();
        }
        // Not under a sheet: the results, a town's screen, the keys (the menus and setup pages draw nothing of a battle).
        const bool sheetUp = hud.find("result") != nullptr || hud.find("guide") != nullptr || (conquest && camp.find("city") != nullptr) || hud.find("inspect") != nullptr || help_;
        if (!hintSeen_ && !sheetUp && sel > 0) {
            const std::string hint = conquest ? "Right-click a town to march there, or its gate to attack it." : "Right-click: march or attack. Twice: run there, whatever is in the way.";
            const float hx = std::max((w - o.width(hint, 15)) / 2, about.empty() ? 12.0f : 12 + o.width(about, 14) + 60);
            ui::line(o, hx, cardsTop - 26, hint, rgba(0xEFE8D6, static_cast<uint8_t>(255 * (hintFade_ < 0 ? 1.0f : static_cast<float>(hintFade_) / 45.0f))), 15);
        }
    }
    if (cards.paged) {  // "+N": the last cell. Its ends are the arrows; a press on its middle turns to the next page, round to the first.
        const ig::CardRect at = ig::cardPagerRect(cards, 8, cardsTop);
        const float x = at.x, y = at.y, arrow = ig::kCardPagerArrow, mid = y + ch / 2;
        ui::board(o, x, y, cw, ch, under(x, y, cw, ch));
        const auto point = [&](float tip, float back, bool on) { o.triangle(tip, mid, on ? kGold : kOff, back, mid - 7, on ? kGold : kOff, back, mid + 7, on ? kGold : kOff); };
        point(x + 9, x + 16, cardPage_ > 0), point(x + cw - 9, x + cw - 16, cardPage_ + 1 < cards.pages);
        const std::string more = "+" + std::to_string(ig::cardsElsewhere(cards, cardCount, cardPage_));
        o.text(x + (cw - o.width(more, 13)) / 2, mid - 8, more, kInk, 13);
        hits_.push_back({x, y, arrow, ch, kCardPageBack});
        hits_.push_back({x + cw - arrow, y, arrow, ch, kCardPageOn});
        hits_.push_back({x, y, cw, ch, kCardPageMore});  // (after the arrows: the first rectangle a press is in takes it)
    }

    // The orders that can be given now, one row over the cards.
    actX_ = 8, actY_ = cardsTop - 82, actLabel_.clear(), actNotes_.clear(), hereHit_ = 0;
    // A town of the Long Walk set free: men and stores are to be had in it, for the next battle.
    if (hud.flag("stays") && hud.flag("supplied")) act(o, art::Pic::Coin, "Enter", "Recruit and resupply", kRecruitHit, true, true);
    // The lord's Rally (key Y): ready with broken men in earshot, or counting down.
    if (const Json* rally = hud.find("rally"); rally && rally->flag("chosen") && squadCards) {
        const int cd = static_cast<int>(rally->num("cooldown")), heard = static_cast<int>(rally->num("heard"));
        act(o, art::Pic::Rally, keyNow(SDL_SCANCODE_Y), cd > 0 ? "Rally: " + std::to_string(cd) + " s until he can call again" : heard > 0 ? "Rally " + std::to_string(heard) + " running men" : "Rally: calls back men who run. None in earshot.", kRallyHit, true,
            cd == 0 && heard > 0, cd > 0 ? std::to_string(cd) + "s" : heard > 0 ? std::to_string(heard) : "", cd > 0);
    }
    // The traps' and the fires': shown with a man selected who lays, sparks or carries a store.
    if (squadCards && sel > 0) {
        const int mode = static_cast<int>(hud.num("mode"));
        if (sel > 1) act(o, art::Pic::Split, "Shift " + keyNow(SDL_SCANCODE_G), "Split into two groups", kSplitHit, true);
        if (hud.flag("lays")) act(o, art::Pic::Satchel, keyNow(SDL_SCANCODE_T), "Lay a satchel", kLayHit, true, mode == 3);
        else if (hud.flag("torches")) act(o, art::Pic::FireArrow, keyNow(SDL_SCANCODE_T), "Fire arrows", kLayHit, true, mode == 8);
        if (hud.flag("fireballs")) act(o, art::Pic::Fireball, keyNow(SDL_SCANCODE_Z), "Fireball", kFireballHit, true, mode == 1);
        if (hud.flag("sparks")) act(o, art::Pic::Detonate, keyNow(SDL_SCANCODE_L), "Set off a satchel", kDetonateHit, true, mode == 4);
        if (hud.flag("stores")) act(o, art::Pic::Hold, "Shift " + keyNow(SDL_SCANCODE_K), hud.flag("holdFire") ? "Holding fire: press to loose at will" : "Hold fire", kHoldFireHit, true, hud.flag("holdFire"));
        if (sel > 1) formations(o, static_cast<int>(hud.num("formationId")));
        if (mode == 3 || mode == 4 || mode == 8 || (mode == 1 && hud.flag("fireballs")))
            actNotes_.push_back(mode == 1 ? "Click where the fireball is to burst, or whom it is to strike." : mode == 8 ? "Click the ground to set it alight. Shift+click: again." : mode == 3 ? "Click to lay. Shift+click: a line." : "Click a satchel. Red ring: your men are in it.");
    }

    drawMinimap(o, w, h);
    sbOn_ = !menu_ && lab.str("mode") == "sandbox";
    if (sbOn_) drawSandbox(o, lab, w, h);
    town_ = -1;
    if (conquest && !menu_) {
        drawWar(o, camp, w, h, cardsTop);
        if (const Json* tree = camp.find("tree")) drawTree(o, camp, *tree, w, h, cardsTop);
        else if (const Json* city = camp.find("city")) drawTown(o, *city, static_cast<int>(camp.num("gold")), w, h);
    }
    {  // Over the orders: what the one under the pointer does, else what the one under way wants.
        float ly = actY_ - 26;
        if (!actLabel_.empty()) ui::line(o, 12, ly, actLabel_, kInk, 15);
        else
            for (const std::string& n : actNotes_) ui::line(o, 12, ly, n, kInk, 14), ly -= 24;
    }
    // A sheet laid down: the town's screen, the results.
    const bool townUp = town_ >= 0, resultUp = hud.find("result") != nullptr || matchEnd;
    if ((townUp && !townWas_) || (resultUp && !resultWas_)) audio::uiCue("snd_ui_page_turn");
    townWas_ = townUp;
    resultWas_ = resultUp;

    // Looking at a man or gate that is not ours.
    if (const Json* in = hud.find("inspect")) {
        if (in->str("kind") == "gate") {
            const int swing = static_cast<int>(in->num("swing")), pin = static_cast<int>(in->num("pin"));
            const char* state = swing == 0 ? "shut" : swing == 1000 ? "open" : "swinging";
            if (in->flag("ours"))
                std::snprintf(buf, sizeof buf, "Your gate  %d / %d  %s%s  (%s: open or shut, Shift+%s: let go)", static_cast<int>(in->num("hp")), static_cast<int>(in->num("max")), state,
                              pin == 1 ? ", held open" : pin == 2 ? ", held shut" : "", keyNow(SDL_SCANCODE_O).c_str(), keyNow(SDL_SCANCODE_O).c_str());
            else
                std::snprintf(buf, sizeof buf, "Gate  %d / %d%s", static_cast<int>(in->num("hp")), static_cast<int>(in->num("max")), in->flag("broken") ? "  broken" : "");
        }
        else if (in->num("mountMax") > 0)
            std::snprintf(buf, sizeof buf, "%s  rider %d / %d  mount %d / %d  morale %d", in->str("type").c_str(), static_cast<int>(in->num("hp")), static_cast<int>(in->num("max")),
                          static_cast<int>(in->num("mount")), static_cast<int>(in->num("mountMax")), static_cast<int>(in->num("morale")));
        else if (!in->str("who").empty())
            std::snprintf(buf, sizeof buf, "%s  hp %d / %d", in->str("who").c_str(), static_cast<int>(in->num("hp")), static_cast<int>(in->num("max")));
        else
            std::snprintf(buf, sizeof buf, "%s  hp %d / %d  morale %d", in->str("type").c_str(), static_cast<int>(in->num("hp")), static_cast<int>(in->num("max")),
                          static_cast<int>(in->num("morale")));
        ui::line(o, w - 12, cardsTop - 25, buf, kRed, 14, true);
    }

    if (const Json* march = hud.find("march"); march && march->flag("settled") && marchSaved_ != static_cast<int>(march->num("battle"))) {
        marchSaved_ = static_cast<int>(march->num("battle"));
        saveMarch();  // the book as the battle left it: what "The March" carries on from
    }
    if (lab.str("mode") == "horde" && !matchEnd) drawHordePlay(o, lab, w, h);
    if (matchEnd) drawModeEnd(o, lab, w, h);
    else if (!inLab) drawResult(o, hud, w, h);
    if (walkOn(o, hud, w, h)) return;
    if (!hud.find("result") && !matchEnd && !hud.flag("deploy") && (conquest ? camp.flag("paused") : hud.flag("paused"))) {
        const std::string t = "PAUSED", u = keyNow(SDL_SCANCODE_P) + " to go on. Orders may be given.";
        const float bw = std::max(o.width(t, 22), o.width(u, 13)) + 36, by = h * 0.17f + 40;
        ui::board(o, (w - bw) / 2, by, bw, 54);
        o.text((w - o.width(t, 22)) / 2, by + 7, t, kGold, 22);
        o.text((w - o.width(u, 13)) / 2, by + 34, u, kInk, 13);
    }
    drawSaid(o, w, h);

    if (help_) {
        // Two columns, each a title and rows of "keys  what they do", sized to the words.
        // The keys are the player's own (the Controls page), so the rows are made as they are drawn.
        struct Row { std::string keys, what; };
        struct Section { const char* title; std::vector<Row> rows; };
        const auto k = [](int original) { return keyNow(original); };
        const std::string attack = k(SDL_SCANCODE_Z), march = k(SDL_SCANCODE_V), special = k(SDL_SCANCODE_T), halt = k(SDL_SCANCODE_SPACE), pause = k(SDL_SCANCODE_P), hold = k(SDL_SCANCODE_K);
        const Section kHelp[] = {
            {"Mouse",
             {{"Click", "select (again: all of his kind in view)"},
              {"Drag", "a box (Shift adds)"},
              {"Click a card", "pick that squad (twice: go to it)"},
              {"Shift + click", "add or drop one (or a squad, by its card)"},
              {"Right click", "march there / attack what is there"},
              {"Right hold, drag", "hold still, then drag: march, facing the drag"},
              {"Shift + right click", "queue it after the order in hand"},
              {"Ctrl or Cmd + click", "attack, even a friend or the ground"},
              {"right-click twice", "at a run, till they are blown"},
              {"Alt + click", "march, ignoring the enemy"},
              {"Right drag", "turn the view (start moving at once)"},
              {"Middle drag", "pan"},
              {"Wheel", "zoom (trackpad: swipe pans, pinch zooms)"},
              {"", ""},
              {pause, "pause without the menu, to give orders"},
              {"Enter", "go to the fiercest fighting (or begin the battle)"},
              {"Esc", "PAUSE, and the menu (first lets go of an order in hand)"},
              {k(SDL_SCANCODE_MINUS) + "  " + k(SDL_SCANCODE_EQUALS), "slower, faster"},
              {k(SDL_SCANCODE_BACKSLASH), "a clean picture: hide the screen's text"},
              {"Alt + Enter", "full screen"},
              {k(SDL_SCANCODE_SLASH), "this help (the menu's Controls changes any key)"}}},
            {"Keys",
             {{k(SDL_SCANCODE_W) + " " + k(SDL_SCANCODE_A) + " " + k(SDL_SCANCODE_S) + " " + k(SDL_SCANCODE_D) + ", arrows", "pan"},
              {k(SDL_SCANCODE_Q) + " " + k(SDL_SCANCODE_E) + ", " + k(SDL_SCANCODE_R) + " " + k(SDL_SCANCODE_F) + ", " + k(SDL_SCANCODE_N), "turn, zoom, north"},
              {k(SDL_SCANCODE_C) + ", " + k(SDL_SCANCODE_M), "go to the selected, show or hide the map"},
              {"1-9, Alt + 1-9", "pick a group (twice: go to it), make one"},
              {"Shift + 1-8", "formation"},
              {k(SDL_SCANCODE_G) + ", " + k(SDL_SCANCODE_U), "a new group, break it up"},
              {"Shift + " + k(SDL_SCANCODE_G), "split into two groups"},
              {k(SDL_SCANCODE_TAB) + ", " + k(SDL_SCANCODE_J), "the next squad, the next one idle"},
              {"Ctrl + A, + Shift", "everyone on screen, the whole army"},
              {k(SDL_SCANCODE_H), "the heroes"},
              {attack + ", " + march, "attack mode, force march (one order)"},
              {halt, "STOP: drop the order, stand where they are"},
              {hold + ", Shift + " + hold, "hold: stand fast; hold fire"},
              {k(SDL_SCANCODE_X), "scatter, when a bomb is in the air"},
              {k(SDL_SCANCODE_Y), "the lord rallies broken men within 60 m"},
              {special + ", " + k(SDL_SCANCODE_L), "special (then click: lay a satchel, fire arrows), detonate"},
              {k(SDL_SCANCODE_COMMA) + " + click", "guard that squad (or its card)"},
              {k(SDL_SCANCODE_PERIOD), "send the nearest free squad to a call for help"},
              {k(SDL_SCANCODE_O), "open or shut a gate of yours (Shift: let it go)"},
              {k(SDL_SCANCODE_GRAVE) + ", Backspace", "plan: hold orders, then send them / drop them"}}}};
        constexpr float kSize = 12, kLine = 18, kPad = 28, kGap = 14, kColGap = 28;
        float colW[2] = {};
        float keyW[2] = {};
        size_t rowsMax = 0;
        for (int c = 0; c < 2; ++c) {
            float actW = 0;
            for (const Row& r : kHelp[c].rows) {
                keyW[c] = std::max(keyW[c], o.width(r.keys, kSize));
                actW = std::max(actW, o.width(r.what, kSize));
            }
            colW[c] = keyW[c] + kGap + actW;
            rowsMax = std::max(rowsMax, kHelp[c].rows.size());
        }
        const float pw = std::min(w - 20, colW[0] + kColGap + colW[1] + 2 * kPad);
        // The first minute, under the two columns: the path from a click on your men to a march facing the way you want.
        const std::string kFirst[] = {
            "1  Click one of your men, or drag a box round them. Click him again: all of his kind in view.",
            "2  Right-click the ground (in a Conquest, a town): they march there. Right-click a foe: they attack.",
            "3  To face them too, hold the right button still for a moment, then drag the way they should face.",
            "4  " + pause + " pauses, and you can give orders while it is paused. " + halt + " halts them. Enter takes you to the fight. Esc is the menu."};
        std::vector<std::string> first;
        for (const std::string& l : kFirst)
            for (const std::string& part : wrap(o, l, kSize, pw - 2 * kPad)) first.push_back(part);
        const float ph = 2 * kPad + (static_cast<float>(rowsMax) + 1) * kLine + 4 + 10 + (static_cast<float>(first.size()) + 1) * kLine;
        const float x0 = w / 2 - pw / 2, y0 = std::max(4.0f, std::min(50.0f, (h - ph) / 2));
        ui::panel(o, x0, y0, pw, ph);
        {
            float fy = y0 + kPad + (static_cast<float>(rowsMax) + 1) * kLine + 14;
            o.text(x0 + kPad, fy, "The first minute", kOrange, kSize);
            for (const std::string& l : first) {
                fy += kLine;
                o.text(x0 + kPad, fy, l, kInk, kSize);
            }
        }
        float x = x0 + kPad;
        for (int c = 0; c < 2; ++c) {
            o.text(x, y0 + kPad, kHelp[c].title, kOrange, kSize);
            float y = y0 + kPad + kLine + 4;
            for (const Row& r : kHelp[c].rows) {
                o.text(x, y, r.keys, kOrange, kSize);
                o.text(x + keyW[c] + kGap, y, r.what, kInk, kSize);
                y += kLine;
            }
            x += colW[c] + kColGap;
        }
    }
    if (conquest && warOver(camp)) {  // the end of the war, in a few words, and what next
        const bool lost = camp.flag("lost");
        const std::string t = lost ? "Illyria is lost" : "High Lord of Illyria";
        const std::string by = camp.str("victor");
        const std::string u = !lost ? "The other lords of Illyria lay down their arms before you." : by.empty() ? "No town is left to you, and no lord to lead." : by + (camp.num("winner") != 0 ? " rules Illyria now." : " is the strongest lord in Illyria now.");
        const float bw = std::max(std::max(o.width(t, 40), o.width(u, 17)) + 80, 420.0f), bx = (w - bw) / 2, by0 = h * 0.28f;
        o.rect(0, 0, w, h, rgba(0x000000, 120));
        ui::panel(o, bx, by0 - 6, bw, 172);
        o.text((w - o.width(t, 40)) / 2, by0 + 18, t, lost ? kRed : kGold, 40);
        o.text((w - o.width(u, 17)) / 2, by0 + 74, u, kInk, 17);
        const char* const acts[2] = {"A new war (Enter)", "Menu (Esc)"};
        const int does[2] = {static_cast<int>(After::Again), static_cast<int>(After::Menu)};
        const float each = (bw - 50) / 2;
        for (int k = 0; k < 2; ++k) {
            const float x = bx + 20 + static_cast<float>(k) * (each + 10), y = by0 + 114;
            ui::button(o, x, y, each, 30, acts[k], k == 0 || over(x, y, each, 30), false, 15);
            hits_.insert(hits_.begin(), {x, y, each, 30, kAfterBattle + does[k]});
        }
        hits_.insert(hits_.begin() + 2, {0, 0, w, h, kTownSwallow});  // (nothing is ordered in a war that is over)
    }
}

// --- The Tactics Lab (game/include/illyria/game/mode_lab.h) --------------------------------------------------------
// Its list on the menu (the engine's: illyria_lab_drills), and over a drill being played its own cards from the mode's
// state (illyria_mode_hud): the set-up while the battle waits, the count while it is fought, the result when the lab
// calls it, beside what the runner measured.

void Hud::labOpen() {
    if (labDrills_.empty()) {
        Json list;
        Json::parse(illyria_lab_drills(), list);
        for (const Json& j : list.items) labDrills_.push_back({j.str("name"), j.str("shows"), j.str("you"), j.str("foe"), j.str("men"), static_cast<int>(j.num("side"))});
        labSides_.clear();
        for (const LabDrill& d : labDrills_) labSides_.push_back(d.side);
    }
    labPage_ = true;
    labRow_ = std::clamp(labRow_, 0, static_cast<int>(labDrills_.size()));
    error_.clear();
}

void Hud::labStart(int drill, int side, bool watch) {
    labDrill_ = drill, labSide_ = side, labWatch_ = watch;
    labPage_ = false;
    char buf[120];
    std::snprintf(buf, sizeof buf, "{\"drill\":%d,\"seed\":%u,\"watch\":%d,\"side\":%d}", drill, labSeed_++, watch ? 1 : 0, side);
    start("lab", buf);
}

void Hud::labWatchRow() {
    if (labRow_ < static_cast<int>(labDrills_.size())) labStart(labRow_, kLabOwn, true);
}

void Hud::labKey(Key k) {
    const int n = static_cast<int>(labDrills_.size()), rows = n + 1;  // (the last row: Back)
    switch (k) {
        case Key::Up: labRow_ = (labRow_ + rows - 1) % rows; break;
        case Key::Down: labRow_ = (labRow_ + 1) % rows; break;
        case Key::Left:
        case Key::Right:
            if (labRow_ < n) labSides_[static_cast<size_t>(labRow_)] ^= 1;
            break;
        case Key::Enter:
            if (labRow_ < n) labStart(labRow_, labSides_[static_cast<size_t>(labRow_)], false);
            else labPage_ = false;
            break;
        case Key::Back: labPage_ = false; break;
    }
}

bool Hud::labResultOpen() const {
    if (menu_ || !notice_.empty()) return false;
    const Json lab = read(illyria_mode_hud());
    return lab.flag("lab") && lab.flag("over");
}

void Hud::labAfter(LabAfter what) {
    const Json lab = read(illyria_mode_hud());
    if (!lab.flag("lab")) return;
    const int drill = static_cast<int>(lab.num("drill")), n = std::max(1, static_cast<int>(lab.num("drills"))), side = static_cast<int>(lab.num("side"));
    const bool watch = lab.flag("watch");
    audio::uiCue("snd_ui_click");
    switch (what) {
        case LabAfter::Again: labStart(drill, watch ? kLabOwn : side, watch); break;
        case LabAfter::Swap: labStart(drill, watch ? kLabOwn : 1 - side, false); break;  // (from watching: to play it)
        case LabAfter::Next: labStart((drill + 1) % n, kLabOwn, false); break;
        case LabAfter::Watch: labStart(drill, kLabOwn, true); break;
        case LabAfter::Back:
            openMenu();
            labRow_ = drill;
            labOpen();
            break;
    }
}

void Hud::drawLabList(Overlay& o, float w, float h) {
    constexpr float kPad = 28, kRow = 23, pw = 960, inner = pw - 2 * kPad;
    const int n = static_cast<int>(labDrills_.size());
    const float ph = 62 + 24 + 22 + kRow * static_cast<float>(n) + 20 + 56;
    const Rect p = page(o, w, h, pw, ph, "Tactics Lab");
    float y = p.y + 58;
    o.text(p.x + kPad, y, "Short drills, six or twelve men a side. Each shows one thing about winning a fight.", kInk, 14);
    y += 26;
    // The columns: its name, what it shows, the side commanded (with the men a side), and "watch".
    const float x = p.x + kPad, xName = x + 8, xShows = x + inner * 0.25f, xYou = x + inner * 0.56f, xWatch = x + inner - 62;
    o.text(xName, y, "Drill", kOrange, 13);
    o.text(xShows, y, "It shows", kOrange, 13);
    o.text(xYou + 16, y, "You command", kOrange, 13);
    y += 20;
    ui::well(o, x, y, inner, kRow * static_cast<float>(n));
    for (int r = 0; r < n; ++r, y += kRow) {
        const bool on = r == labRow_;
        if (on) ui::chosen(o, x, y, inner, kRow);
        else if (over(x, y, inner, kRow)) ui::hover(o, x, y, inner, kRow);
        const Colour ink = on ? ui::kDark : kInk, faint = on ? ui::kDarkDim : kDim, mark = on ? ui::kDark : kOrange;
        const LabDrill& d = labDrills_[static_cast<size_t>(r)];
        const bool own = labSides_[static_cast<size_t>(r)] == d.side;
        const std::string name = std::to_string(r + 1) + ".  " + d.name;
        // (The men a side, his first: "6 v 6" as the engine gives it for the drill's own side.)
        std::string men = d.men;
        if (const size_t v = men.find(" v "); !own && v != std::string::npos) men = men.substr(v + 3) + " v " + men.substr(0, v);
        const std::string you = (own ? d.you : d.foe) + "  (" + men + ")";
        const float ty = y + 4;
        o.text(xName, ty, name, ink, fit(o, name, 14, xShows - xName - 8));
        o.text(xShows, ty, d.shows, faint, fit(o, d.shows, 13, xYou - xShows - 8));
        const auto arrow = [&](float ax, float dir) { o.triangle(ax + 4 * dir, y + kRow / 2, mark, ax - 4 * dir, y + kRow / 2 - 5, mark, ax - 4 * dir, y + kRow / 2 + 5, mark); };
        arrow(xYou + 4, -1);
        o.text(xYou + 16, ty, you, ink, fit(o, you, 13, xWatch - xYou - 16 - 26));
        arrow(xWatch - 14, 1);
        o.text(xWatch + 8, ty, "Watch", mark, 13);
        hits_.push_back({xYou - 4, y, xWatch - 4 - (xYou - 4), kRow, kLabSide + r});
        hits_.push_back({xWatch - 4, y, x + inner - (xWatch - 4), kRow, kLabWatch + r});
        hits_.push_back({x, y, inner, kRow, kLabRow + r});  // (last: Hud::click takes the first that holds the point)
    }
    o.text(x, p.y + ph - 42, "Enter: play it.   Left and right: change sides.   W: watch it played.", kDim, 13);
    pageButton(o, x + inner - 90, p.y + ph - 48, 90, "Back", kLabRow + n, labRow_ == n);
}

void Hud::drawLabPlay(Overlay& o, const Json& lab, const Json& hud, float w, float h) {
    const bool watch = lab.flag("watch"), sideB = static_cast<int>(lab.num("side")) == 1;
    const std::string mine = lab.str(sideB ? "b" : "a"), theirs = lab.str(sideB ? "a" : "b");
    const int myLeft = static_cast<int>(lab.num(sideB ? "bLeft" : "aLeft")), myStart = static_cast<int>(lab.num(sideB ? "bStart" : "aStart"));
    const int foeLeft = static_cast<int>(lab.num(sideB ? "aLeft" : "bLeft")), foeStart = static_cast<int>(lab.num(sideB ? "aStart" : "bStart"));
    const int secs = static_cast<int>(lab.num("seconds"));
    char buf[320];
    if (hud.flag("deploy")) {
        // The set-up: what it is, who he commands, what to do. The clock waits for Enter.
        std::vector<std::string> lines;
        std::snprintf(buf, sizeof buf, "Drill %d of %d. It shows: %s", static_cast<int>(lab.num("drill")) + 1, static_cast<int>(lab.num("drills")), lab.str("shows").c_str());
        lines.push_back(buf);
        if (watch) std::snprintf(buf, sizeof buf, "Watching: %s against %s. Both sides are played by script.", mine.c_str(), theirs.c_str());
        else std::snprintf(buf, sizeof buf, "You command: %s. Against: %s.", mine.c_str(), theirs.c_str());
        lines.push_back(buf);
        if (!watch) lines.push_back(lab.str("brief"));
        if (lab.flag("choose")) lines.push_back("Formation: Shift+1 to Shift+8, before or after you begin.");
        const std::string title = lab.str("name"), go = "Enter: begin";
        float bw = std::max(o.width(title, 22), o.width(go, 16));
        for (const std::string& l : lines) bw = std::max(bw, o.width(l, 14));
        bw = std::min(bw + 40, w - 20);
        const float bh = 12 + 28 + 20 * static_cast<float>(lines.size()) + 6 + 22 + 8, bx = (w - bw) / 2;
        float y = 78;
        o.rect(bx, y, bw, bh, rgba(0x000000, 185));
        y += 10;
        o.text((w - o.width(title, 22)) / 2, y, title, kGold, 22);
        y += 30;
        for (const std::string& l : lines) {
            const float size = fit(o, l, 14, bw - 24);
            o.text((w - o.width(l, size)) / 2, y, l, kInk, size);
            y += 20;
        }
        y += 6;
        o.text((w - o.width(go, 16)) / 2, y, go, kGold, 16);
        return;
    }
    if (!lab.flag("over")) {
        // The count, as the lab keeps it: men standing (alive and not broken) a side, and the time against the limit.
        std::snprintf(buf, sizeof buf, watch ? "%s:  unbroken: %s %d of %d, %s %d of %d   %d s of %d" : "%s:  unbroken: you %s%d of %d, them %s%d of %d   %d s of %d", lab.str("name").c_str(),
                      watch ? mine.c_str() : "", myLeft, myStart, watch ? theirs.c_str() : "", foeLeft, foeStart, secs, static_cast<int>(lab.num("limit")));
        const float size = fit(o, buf, 15, w - 40), bw = o.width(buf, size) + 24;
        o.rect((w - bw) / 2, 40, bw, 26, rgba(0x000000, 170));
        o.text((w - bw) / 2 + 12, 45, buf, kInk, size);
        return;
    }
    // The result, on a sheet: the lab's call; the men left unbroken (what it counts: the cards count the broken too)
    // and the time; then one line and a strip: the spread of the fights the runner measured, his own marked on it.
    const std::string winner = lab.str("winner");
    const bool won = winner == (sideB ? "b" : "a"), drawn = winner == "d";
    const std::string title = watch ? (drawn ? std::string("Drawn.") : "Won by: " + (won ? mine : theirs) + ".") : drawn ? "Drawn." : won ? "You won." : "You lost.";
    std::vector<std::string> lines;
    std::snprintf(buf, sizeof buf, watch ? "Unbroken men: %s %d of %d, %s %d of %d. %d s." : "Unbroken men: you %s%d of %d, them %s%d of %d. %d s.", watch ? mine.c_str() : "", myLeft, myStart,
                  watch ? theirs.c_str() : "", foeLeft, foeStart, secs);
    lines.push_back(buf);
    const int margin = myLeft - foeLeft;
    const Json* sp = lab.find("spread");
    const std::vector<Json>* qs = sp ? &sp->list("q") : nullptr;
    const bool strip = qs && qs->size() == 3;
    if (strip) {
        const int fights = static_cast<int>(sp->num("fights"));
        std::snprintf(buf, sizeof buf, "%s margin %+d. Typical %+d; won %d of %d by script%s.", watch ? "This" : "Your", margin, static_cast<int>((*qs)[1].number), static_cast<int>(sp->num("won")),
                      fights, sp->num("drawn") > 0 ? (", drawn " + std::to_string(static_cast<int>(sp->num("drawn")))).c_str() : "");
        lines.push_back(buf);
    } else {
        lines.push_back("Not measured for this side.");
    }
    struct Button {
        const char* label;
        LabAfter what;
    };
    static const Button kButtons[] = {{"Enter: again", LabAfter::Again}, {"S: swap sides", LabAfter::Swap}, {"N: next", LabAfter::Next}, {"W: watch", LabAfter::Watch}, {"Esc: back", LabAfter::Back}};
    constexpr float kPad = 28, kGap = 14, kStripH = 40;
    float buttonsW = -kGap;
    for (const Button& b : kButtons) buttonsW += o.width(b.label, 14) + 16 + kGap;
    const float pw = std::min(w - 20, std::max(560.0f, buttonsW + 2 * kPad));
    // (A narrow window: the buttons a size smaller, and over two rows if need be.)
    const float buttonSize = buttonsW + 2 * kPad <= pw ? 14.0f : 12.0f;
    std::vector<std::vector<const Button*>> buttonRows(1);
    {
        float x = 0;
        for (const Button& b : kButtons) {
            const float bw = o.width(b.label, buttonSize) + 16;
            if (x > 0 && x + bw > pw - 2 * kPad) buttonRows.emplace_back(), x = 0;
            buttonRows.back().push_back(&b);
            x += bw + kGap;
        }
    }
    std::vector<std::string> wrapped;
    for (const std::string& l : lines)
        for (const std::string& part : wrap(o, l, 14, pw - 2 * kPad)) wrapped.push_back(part);
    const std::string head = lab.str("name");
    const float ph = kPad + 16 + 8 + 30 + 8 + 20 * static_cast<float>(wrapped.size()) + (strip ? kStripH + 8 : 0) + 10 + 34 * static_cast<float>(buttonRows.size()) + kPad - 10;
    const float px = (w - pw) / 2, py = std::max(74.0f, h - ph - 14);  // (at the foot of the screen: the men still standing are shown above it, app.cpp labEnded)
    ui::panel(o, px, py, pw, ph);
    float y = py + kPad;
    o.text(px + kPad, y, head, kDim, fit(o, head, 14, pw - 2 * kPad));
    y += 16 + 8;
    o.text(px + kPad, y, title, watch || drawn ? kInk : won ? kGold : kRed, fit(o, title, 26, pw - 2 * kPad));
    y += 30 + 8;
    for (const std::string& l : wrapped) o.text(px + kPad, y, l, kInk, 14), y += 20;
    if (strip) {
        // The strip: margin in men from -N to +N; the middle half of the fights a band, their middle a tick, nought a
        // line, and his margin a red mark with "you" over it.
        const int n = std::max({1, myStart, foeStart});
        const int q1 = static_cast<int>((*qs)[0].number), q2 = static_cast<int>((*qs)[1].number), q3 = static_cast<int>((*qs)[2].number);
        const float sx = px + kPad + 18, sw = pw - 2 * kPad - 36, top = y + 12, bh = 12;
        const auto X = [&](int m) { return sx + sw * (static_cast<float>(std::clamp(m, -n, n) + n) / static_cast<float>(2 * n)); };
        o.rect(sx, top + bh / 2 - 1, sw, 2, kRule);  // the axis
        o.rect(X(q1) - 2, top, std::max(4.0f, X(q3) - X(q1) + 4), bh, rgba(0xB58A2C, 150));  // the middle half
        o.rect(X(q2) - 1, top - 2, 2, bh + 4, kInk);  // their middle
        o.rect(X(0) - 0.5f, top - 4, 1, bh + 8, kDim);  // nought
        const float mx = X(margin);
        o.rect(mx - 3, top - 3, 6, bh + 6, kOrange);  // his
        const std::string you = watch ? "this" : "you";
        o.text(mx - o.width(you, 11) / 2, top - 15, you, kOrange, 11);
        const std::string lo = std::to_string(-n), hi = "+" + std::to_string(n);
        o.text(sx - 4 - o.width(lo, 11), top, lo, kDim, 11);
        o.text(sx + sw + 4, top, hi, kDim, 11);
        const std::string under = "lost by " + std::to_string(n) + "  <  margin in men  >  won by " + std::to_string(n);
        o.text(sx + (sw - o.width(under, 10)) / 2, top + bh + 6, under, kDim, 10);
        y += kStripH + 8;
    }
    y += 10;
    for (const std::vector<const Button*>& row : buttonRows) {
        float x = px + kPad;
        for (const Button* b : row) {
            const float bw = o.width(b->label, buttonSize) + 16;
            ui::button(o, x, y, bw, 26, b->label, pointerX_ >= x && pointerX_ < x + bw && pointerY_ >= y && pointerY_ < y + 26, false, buttonSize);
            hits_.push_back({x, y, bw, 26, kLabAct + static_cast<int>(b->what)});
            x += bw + kGap;
        }
        y += 34;
    }
}


}  // namespace illyria::native
