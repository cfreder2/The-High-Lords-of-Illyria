#pragma once

// The HUD and every menu, drawn by the engine over the frame (overlay.h, widgets.h) on the desktop and in the browser alike,
// from the game's state: illyria_hud, illyria_conquest_state, illyria_labels, illyria_mode_hud. The menu's pages are hud_menu.cpp
// (the list, the Conquest, the Skirmish, the Preferences), hud_controls.cpp, hud_koth.cpp and hud_horde.cpp; over a fight,
// hud.cpp (the status line, the squad cards, the town's screen, the results), hud_war.cpp and hud_sandbox.cpp.
// The HUD's own sounds (a click for a press it takes, a page turned for a sheet laid down) are played from here.

#include <string>
#include <vector>

#include "ui_pic.h"
#include "json.h"
#include "overlay.h"

namespace illyria::native {

enum class Key { Up, Down, Left, Right, Enter, Back };

class Hud {
public:
    bool actHere();    // Enter in a Conquest: search, open, bury, bless or board, as the sign over the cards says; false: nothing to do here
    bool recruitHere();  // in a town set free on the Long Walk: the page where men are had (false: not there)
    void bannerKey();  // raise a banner (again: no)
    // Where the conquest is kept between runs (empty: not saved).
    void setSaveFile(std::string path) { savePath_ = std::move(path); }
    // Where the March's book is kept between its battles (empty: not saved).
    void setMarchFile(std::string path) { marchPath_ = std::move(path); }
    // The March's page, opened: the camp of the march in the book (or of the saved one), else the army to buy for a new one.
    void marchOpen();
    // Where the choices kept on this device are (the player's colour, the minimap shown): read now, written when they change.
    void setSettingsFile(std::string path);
    void openMenu();
    // The intro film (film.h; hud_film.cpp), over everything while it is up: shown by itself until it has once been seen (or
    // skipped) on this device, and from the menu. A press on it ends it (or, held by the browser, begins it; `leave`: not even that).
    void filmFirst();
    void filmBegin();
    bool filmUp() const { return film_; }
    bool landingUp() const;  // the ship is coming in at the start of a conquest (landing.h), and any key ends it
    void filmPress(bool leave);
    void closeMenu();
    bool start(const std::string& mode, const std::string& options);  // illyria_start_mode, with the busy notice
    void startSaved();  // carry on the saved conquest
    bool menuOpen() const { return menu_; }
    void setPointer(float x, float y) { pointerMoved_ = pointerMoved_ || x != pointerX_ || y != pointerY_, pointerX_ = x, pointerY_ = y; }
    bool fightLive() const;  // a battle or a war in play, not yet over
    void release() { slide_ = -1; }  // the press it took is let go
    bool helpOpen() const { return help_; }
    void toggleHelp();

    // The frame rate and where the frame went, a line top left: a developer's, shown when asked for (I, or --stats).
    void setPerf(std::string line) { perf_ = std::move(line); }
    void setShowStats(bool on) { showStats_ = on; }
    void toggleStats() { showStats_ = !showStats_; }
    void draw(Overlay& o, float w, float h);
    // A click at (x, y) points: true if the HUD took it (a card, a banner, a menu row).
    bool click(float x, float y, bool left = true);
    // The wheel over a strip of cards too long for one page, or a list too long for its box, turns it (true: taken).
    bool wheel(float x, float y, float notches);
    // The start and the end of a battle (illyria_hud: deploy, result). Enter begins a battle waiting on its deployment;
    // with the results up, Enter fights it again, C changes the army and Esc is the menu.
    bool deploying() const;
    bool resultOpen() const;
    enum class After { Again, ChangeArmy, Menu };
    void afterBattle(After what);
    void menuKey(Key k);
    void menuCycleColour(int by);  // C in the menu: the next colour of the palette (Shift: the last)
    // The minimap (M): the map in the corner, from the engine's lines (minimap.h); a press on it takes the camera there.
    void toggleMinimap();
    bool drag(float x, float y);  // a press that began on the minimap (or on a volume of the menu), moved
    void setMinimapLand(const uint8_t* rgba, int w, int h);  // platform::minimapLand
    // The Tactics Lab (game/include/illyria/game/mode_lab.h): its list on the menu, a drill begun, and what the keys on
    // its result card do. `side`: the side commanded (0 or 1), or kLabOwn for the drill's own.
    static constexpr int kLabOwn = -2;
    void labOpen();
    bool labListOpen() const { return menu_ && labPage_; }
    void labWatchRow();  // W on the list: the drill under the cursor, both sides played by the scenario
    void labStart(int drill, int side, bool watch);
    bool labResultOpen() const;  // a drill's fight is over and its card is up
    enum class LabAfter { Again, Swap, Next, Watch, Back };
    void labAfter(LabAfter what);
    // King of the Hill (game/include/illyria/game/mode_koth.h; hud_koth.cpp): its setup on the menu, and its hold beside the minimap.
    void kothOpen();
    // The sandbox (game/include/illyria/game/mode_sandbox.h; hud_sandbox.cpp): its panel over the field, and a press on the
    // field while a power, a thing or a squad is in hand (true: taken). Esc or a right click puts it away.
    bool sandboxPress(float x, float y, bool left);
    bool sandboxPutAway();
    // The Muster Roll (hud_roll.cpp): every kind of soldier close up, and all he can do. A page over a bare field; its keys are its own.
    void rollBegin();
    bool rollOpen() const;
    void rollKey(Key k);
    void rollMen();                  // one of them, or a rank
    void rollPace();                 // slower, and back
    // The Controls page (hud_controls.cpp): the mouse, the camera, and which key does what.
    void controlsOpen();
    bool bindingKey() const { return menu_ && controlsPage_ && binding_ >= 0; }  // the page waits for a key
    void bindKey(int key);
    void toggleFullScreen();
    void toggleHud();  // the screen's text and cards away, for a clean picture; again: back
    bool hudHidden() const { return hidden_; }
    void split();  // the selected into two groups
    void say(std::string line);  // a short line over the field, gone in two seconds: what a key just did
    // Whether a fight is under way that leaving would lose, and the question put before it is: true when it may close.
    bool mayQuit();
    bool playing() const { return playing_; }
    bool paused() const;
    void setPaused(bool on);
    void saveConquest();  // the conquest being played, to the file
    void tick();           // once a frame, before drawing: a start asked for, now begun

private:
    struct Rect {
        float x, y, w, h;
        int what;  // a menu row, or a card (-1 - squad), or a banner (1000 + stack)
    };
    void drawMenu(Overlay& o, float w, float h);
    void filmEnd();
    void drawFilm(Overlay& o, float w, float h);
    void drawLanding(Overlay& o, const Json& landing, float w, float h);
    void drawAfterFilm(Overlay& o, float w, float h);
    // A page's frame: the backdrop, a panel of pw x ph in the middle of the sheet with its title (`above`: room kept over it).
    // One too big for the window is made smaller with everything on it. Returns where the panel is.
    Rect page(Overlay& o, float w, float h, float pw, float ph, const std::string& title, float above = 0);
    void zoomTo(Overlay& o, float zoom) { menuZoom_ = zoom, o.setView(zoom); }
    void pageButton(Overlay& o, float x, float y, float w, const std::string& label, int what, bool lit = false, bool off = false);
    void listRow(Overlay& o, float x, float y, float w, float h, const std::string& name, const std::string& right, bool on, bool off, int what, float size = 14);
    // A page's row of a name and a value between two arrows; hits: `row`, and `less` / `more` on the arrows.
    void dialRow(Overlay& o, float x, float y, float w, float h, float valueX, const std::string& name, const std::string& value, bool on, int row, int less, int more);
    bool over(float x, float y, float w, float h) const;  // the pointer, if it was the last to speak (not a key), is on this of the page
    void drawSwatches(Overlay& o, float x, float y, float w, int across);
    void pickSwatch(int i);
    bool menuRowShown(int row) const;
    void leavePages();
    void menuPress(Key k);
    int pageUp() const;
    // The Campaign's page: who bears each of the eight banners, and the three saved games.
    void drawConquestPage(Overlay& o, float w, float h);
    void conquestOpen();
    void conquestKey(Key k);
    void conquestClick(int what);
    void conquestBegin(bool load);
    void setWho(int lord, int who);
    int human() const;     // the banner that is the player's (-1: none)
    bool canStart() const;
    void readSlots();
    int freeSlot() const;  // -1: all three are taken
    bool slotLive(int slot) const;
    bool overList(float x, float y, float w, float h) const;
    std::string slotPath(int slot, bool about = false) const;
    // The Preferences: the volumes, the graphics; kept as they are changed, put back by Cancel.
    void drawSettings(Overlay& o, float w, float h);
    void settingsOpen();
    void settingsClose(bool keep);
    void settingsKey(Key k);
    void settingsClick(int what, float x);
    void settingsAct(int row, int by);
    void slideTo(float x);
    void setVolume(int row, float v);
    bool boxOn(int bit) const;
    int detail() const;  // 0 low, 1 medium, 2 high, 3 the player's own
    void applyGraphics();
    static bool fullScreenNow();
    void loadSettings(const std::string& text);
    std::string settingsText() const;
    // The Skirmish screen: the map, which side, the purse, the difficulty, the squads bought at the Conquest's prices, the colour.
    void drawSkirmish(Overlay& o, float w, float h);
    void skirmishOpen();
    void skirmishKey(Key k);
    void skirmishClick(int what);
    void skirmishStep(int row, int by);  // Left / Right on a row (or a click on its arrows)
    void skirmishFill();                 // buy the purse's army as a lord would (the starting point to change)
    // The March (march.h): its camp between battles and its end; the keys and presses on it.
    void drawMarch(Overlay& o, float w, float h);
    void marchKey(Key k);
    void marchAct(int what);
    void marchCamp();
    void saveMarch() const;
    bool walkOn(Overlay& o, const Json& hud, float w, float h);
    uint64_t leftMs_ = 0, cameMs_ = 0;
    bool marchRetry();  // the lost battle again (false: there is none)
    // The Long Walk's map (hud_road.cpp): the real land from the shore to the castle, over which the walk is shown.
    void drawRoad(Overlay& o, float w, float h);
    void roadKey(Key k);
    void roadAct(int what);
    bool landPage(Overlay& o, float w, float h, int kind, int n);  // the land itself behind this page (false: a war is in play)
    void skirmishStart();
    int skirmishPurse() const;  // the gold to spend: the slider's, or on the Long Walk the level's
    int skirmishSpent() const;
    int skirmishRows() const { return 4 + static_cast<int>(offers_.size()) + 2; }  // map, side, gold, difficulty, each squad, start, back
    void townAction(int what);  // a press on the open town's screen
    void drawTree(Overlay& o, const Json& camp, const Json& tree, float w, float h, float floor);  // what the building picked can become (hud_tree.cpp)
    void treeClick(int what);
    unsigned long long undoMs_ = 0;  // its undo pressed once
    void drawTown(Overlay& o, const Json& city, int gold, float w, float h);  // the open town's sheet
    void drawMinimap(Overlay& o, float w, float h);
    void act(Overlay& o, art::Pic pic, const std::string& key, const std::string& label, int hit, bool can, bool on = false, const std::string& badge = "", bool off = false);  // one order's sign in the row over the cards
    void formations(Overlay& o, int now);  // the formations' buttons after them, `now` the one they are in
    float actX_ = 8, actY_ = 0;            // where the next one goes
    std::string actLabel_;                 // what the one under the pointer does
    std::vector<std::string> actNotes_;    // what is to be said there with none under it
    int hereHit_ = 0;                      // what Enter does where the armies selected stand (kWarSearch and the like; 0: nothing)
    void drawSunAndPurse(Overlay& o, const Json& camp, float y);
    void drawResult(Overlay& o, const Json& hud, float w, float h);  // the results sheet, when the fight has stopped
    void lookAt(float x, float y);
    void saveSettings() const;
    std::string chosenColour() const;  // "#rrggbb" for the engine, "" when each lord keeps his own
    void activate(int row);
    bool loadSave(int slot, std::string& text) const;

    // The Tactics Lab: the list, and the card over a drill (its set-up, its count, its result).
    void labKey(Key k);
    void drawLabList(Overlay& o, float w, float h);
    void drawLabPlay(Overlay& o, const Json& lab, const Json& hud, float w, float h);
    struct LabDrill {
        std::string name, shows, you, foe, men;
        int side = 0;
    };
    std::vector<LabDrill> labDrills_;  // the engine's list (illyria_lab_drills), read on first opening
    std::vector<int> labSides_;        // the side chosen for each on the list
    bool labPage_ = false, labWatch_ = false;
    int labRow_ = 0, labDrill_ = 0, labSide_ = kLabOwn;
    unsigned labSeed_ = 1;  // a new fight each time: the next seed

    // King of the Hill: its setup page (the site, -1 any fair one; the teams, the player's colour and start, an ally, and the
    // indices of the points, the time limit and the hold), and over a match its panel.
    void kothKey(Key k);
    void kothStep(int row, int by);
    void kothStart();
    bool kothClick(int what);
    bool kothSiteTakes(int site) const;
    void drawKothPage(Overlay& o, float w, float h);
    void drawCtfPlay(Overlay& o, const Json& m, float w, float h);
    void drawKothPlay(Overlay& o, const Json& mode, float w, float h);
    struct KothSite {
        std::string name, kind, ground;
        int sides = 0;  // bit n: takes n teams
    };
    std::vector<KothSite> kothSites_;
    bool kothPage_ = false, kothAlly_ = false;
    int kothRow_ = 0, kothSite_ = -1, kothTeams_ = 2, kothColour_ = 0, kothStart_ = 0, kothPoints_ = 1, kothTime_ = 0, kothHold_ = 0;
    unsigned kothSeed_ = 1;

    // Horde (game/include/illyria/game/mode_horde.h; hud_horde.cpp): its setup, and over a match the wave, the hill and,
    // between waves, the reinforcements. drawModeEnd: how a match of either mode ended, and again or the menu.
    void hordeOpen();
    void hordeKey(Key k);
    void hordeClick(int what);
    void hordeStep(int row, int by);
    void hordeStart();
    void drawHordePage(Overlay& o, float w, float h);
    void drawHordePlay(Overlay& o, const Json& mode, float w, float h);
    void hordePlayClick(int what);
    void drawModeEnd(Overlay& o, const Json& mode, float w, float h);
    struct Place {
        int i;
        std::string name, kind;
        bool recommended;
    };
    std::vector<Place> places_;
    bool hordePage_ = false;
    int hordeRow_ = 0, hordePlace_ = 0, hordeSkill_ = 1, hordeWaves_ = 1, hordeAllies_ = 0, hordeSeat_ = 0;
    std::string modeWas_;  // the mode begun last, with pendingOptions_ as it was begun: "again"

    // The Conquest's war over the island (hud_war.cpp): the news, a hero for hire, and what the armies selected can do.
    void drawWar(Overlay& o, const Json& camp, float w, float h, float floor);
    void warClick(int what);
    std::string disband_;  // the armies Disband was pressed for once
    uint64_t disbandMs_ = 0;

    static constexpr int kSkShown = 14;  // rows of the Skirmish page's army on show
    int skScroll_ = 0;
    float skListX_ = 0, skListY_ = 0, skListW_ = 0, skListH_ = 0;
    bool conquestPage_ = false, settingsPage_ = false, fromSettings_ = false;
    int cqRow_ = 0, slot_ = 0, slotPick_ = -1, slotDelete_ = -1;  // (the slot whose bin was pressed once)
    int cqOpen_ = -1, cqPick_ = 0;  // the banner whose list is down, and the line of it under the bar
    struct Slot {
        bool used = false;
        int lord = -1;
        std::string date;  // last played
    };
    std::array<Slot, 3> slots_;
    std::array<int, 8> who_{2, 2, 2, 2, 2, 2, 0, 2};  // (hud_parts.h Who: the Moonward Order yours, the rest Normal)
    int setRow_ = 0, slide_ = -1;  // slide_: the volume whose knob is held
    float slideX_ = 0, slideW_ = 1;
    int gfx_ = 0x2FF;  // Renderer::kHigh, as the renderer starts
    bool gfxFull_ = true, gfxFollow_ = true;
    std::string settingsWere_;
    float menuZoom_ = 1, winW_ = 1, winH_ = 1;
    int hoverRow_ = -1;
    bool pointerMoved_ = false;

    static constexpr int kControlsHit = 8000;  // (+ the row: hud_controls.cpp)
    void drawControls(Overlay& o, float w, float h);
    void drawSaid(Overlay& o, float w, float h);
    void controlsKey(Key k);
    void controlsStep(int row, int by);
    void controlsAct(int row);
    void controlsClose();
    void applyControls();
    bool controlsPage_ = false, hidden_ = false;
    int ctRow_ = 0, binding_ = -1;
    int sure_ = -1;  // the menu's row that asked "sure?": chosen again, it goes ahead
    std::string said_;
    uint64_t saidMs_ = 0;
    void drawRoll(Overlay& o, float w, float h);
    void rollShow(int by);
    void rollDo(int act);
    void rollClick(int what);
    bool rollPress(float x, float y);
    bool rollTurn(float x, float y);
    bool rollZoom(float notches);
    std::vector<std::pair<std::string, std::string>> rollActs() const;  // what he can do: its name, and its clip (or "!n": a death)
    bool rollOn_ = false, rollStale_ = false;  // the field is the Muster Roll's; nobody has been set on it yet
    std::vector<std::pair<int, std::string>> rollTypes_;
    std::vector<std::string> rollClips_;  // what the one shown can play
    bool rollDead_ = false;
    bool rollRides_ = false;  // two lives: a rider and his mount
    int rollAt_ = 0, rollAct_ = 0, rollCount_ = 1, rollPace_ = 0;
    bool rollDark_ = false;  // as the Darkness has him
    float rollRound_ = 0.5f, rollPitch_ = 0.08f, rollNear_ = 1, rollX_ = 0, rollY_ = 0;
    void drawSandbox(Overlay& o, const Json& mode, float w, float h);
    void sandboxClick(int what);
    bool sbOn_ = false, sbFights_[4] = {};
    int sbDark_ = -1;  // the side that is the Darkness's, or nobody (-1)
    int sbHand_ = -1;  // what is in hand: a row of the panel's list, kSbSquad, or nothing (-1)
    int sbType_ = 1, sbSide_ = 1, sbCount_ = 2, sbArena_ = 1, sbAt_ = 0, sbSky_ = -1, sbPace_ = 2, sbLead_ = 0;
    float sbX_ = 0, sbY_ = 0, sbW_ = 0, sbH_ = 0;
    std::vector<std::pair<int, std::string>> sbTypes_;

    std::string savePath_, marchPath_, perf_;
    bool roadPage_ = false, viewed_ = false;
    int roadRow_ = 0;
    void narrate();
    std::string speaking_;  // voice/spoken/NAME.mp3, being said
    bool walkTold_ = false;
    bool marchPage_ = false, skMarch_ = false;  // the March's camp is up; the Skirmish screen is buying a march's army
    int mRow_ = 0, mRows_ = 1;
    std::vector<std::pair<int, int>> townRefits_;  // the open town's refit rows: stack, army (drawTown fills it)
    int marchSaved_ = -1;  // the battle of the march whose end was last written to the file
    bool showStats_ = false;
    bool menu_ = false, help_ = false, playing_ = false, heldByMenu_ = false;
    int row_ = 0;
    int layer_ = 0;  // 0 the front, 1 Battle Mode, 2 Settings, 3 Practice (hud_parts.h: rowLayer)
    int lord_ = 6;      // the Moonward Order, the skirmish's blue
    int skSkill_ = 1;  // a skirmish: 0 Easy, 1 Normal, 2 Hard
    float pointerX_ = -1, pointerY_ = -1;  // where the mouse is (points), for the ground's word by the cursor
    std::string settingsPath_;
    struct Offer {
        int type;
        std::string name;
        int price, men;
        int cap = 0;  // the most squads of it an army may have (0: no limit)
        // The fire option of the offer above it (light cavalry, archers): `name` is its line ("Molotovs: 1 each, +40
        // gold"), `price` what it adds to a squad, and its count is how many of those squads are bought with it.
        bool fire = false;
    };
    std::vector<Offer> offers_;  // what a skirmish may buy (the engine's list, read on first opening)
    std::vector<int> bought_;    // squads of each offer bought
    bool skirmishPage_ = false;
    int skRow_ = 0, skMap_ = 0, skGold_ = 2;  // skGold_: the purse, an index into the page's list
    bool skDefend_ = false;
    int colour_ = -1;        // the palette's swatch chosen for the player (-1: the lord's own)
    bool minimapOn_ = true;  // M
    // The minimap's picture (RGBA, one pixel a cell of the map) waits here until the overlay can make a texture of it.
    std::vector<uint8_t> miniPixels_;
    int miniW_ = 0, miniH_ = 0, miniKind_ = -1;
    unsigned miniFogAt_ = 0;
    bool miniDirty_ = false, miniLandStale_ = true;
    unsigned miniTexture_ = 0;
    std::string miniText_;
    unsigned miniAt_ = 0;
    float miniX_ = 0, miniY_ = 0, miniW0_ = 0, miniH0_ = 0, mapW_ = 1, mapH_ = 1;
    std::string pendingMode_, pendingOptions_, notice_, error_;
    int busyFrames_ = 0;
    int savedDay_ = -1;
    std::vector<Rect> hits_;
    int town_ = -1;  // the town whose screen is open (drawTown), for the presses on it
    int cardSelected_ = -1;  // the squad selected last frame: a new one turns the strip to its page
    int lastCard_ = 0;  // the card last pressed, and when (cardTwice)
    uint64_t lastCardMs_ = 0;
    void cardTwice(int what);
    int cardPage_ = 0, cardPages_ = 1;  // the page of squad cards shown when there are too many for the strip
    bool stripPaged_ = false;
    float stripX_ = 0, stripY_ = 0, stripW_ = 0, stripH_ = 0;  // the strip of cards, for the wheel
    int lastDay_ = 0;
    // The first-order hint: shown until the first order is given (kept on the device), fading over the frames after.
    bool hintSeen_ = false;
    static constexpr int kFilmCut = 3;  // raise it when the film is new enough that everyone should be shown it again
    int filmSeen_ = 0;                  // the cut last seen on this device
    bool film_ = false;
    uint64_t filmAt_ = 0, filmDoneMs_ = 0;
    bool firstDone_ = false;  // the first battle has been won on this device (until then the menu opens on it)
    int hintFade_ = -1;
    bool townWas_ = false, resultWas_ = false;  // a sheet that was up last frame (its opening turns a page)
};

}  // namespace illyria::native
