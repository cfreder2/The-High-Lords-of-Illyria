// The game: its loop and the C functions the page's JavaScript (or the native
// shell) calls for input and HUD state. The machine it runs on is behind
// platform.h.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../render/renderer.h"
#include "platform.h"
#include "illyria/game/landing.h"
#include "illyria/game/roofs.h"
#include "illyria/game/first_battle.h"
#include "illyria/game/arena.h"
#include "illyria/game/battle.h"
#include "illyria/game/darkness.h"
#include "illyria/game/camera.h"
#include "illyria/game/factions.h"
#include "illyria/game/flag_poles.h"
#include "illyria/game/minimap.h"
#include "illyria/game/words.h"
#include "illyria/game/gestures.h"
#include "illyria/game/march.h"
#include "illyria/game/road_map.h"
#include "illyria/game/mode.h"
#include "illyria/game/mode_horde.h"
#include "illyria/game/mode_koth.h"
#include "illyria/game/mode_lab.h"
#include "illyria/game/mode_sandbox.h"
#include "illyria/game/underwater.h"
#include "illyria/sim/conquest.h"

#ifndef ILLYRIA_VERSION
#define ILLYRIA_VERSION "0.0.0-dev"
#endif

using namespace illyria::game;
namespace platform = illyria::platform;

namespace illyria::game {
void fetchModels(Renderer& renderer);  // models.cpp
}

namespace {

void play_voice_cue(const char* set, const char* situation, int enemy, float pan, float gain, int priority, int speaker, int tick) {
    platform::voiceCue(set, situation, enemy != 0, pan, gain, priority, speaker, tick);
}
void play_sfx_cue(const char* id, float gain, float pan, float dist, float delay, float doppler, int priority, int count, int tick) {
    platform::sfxCue(id, gain, pan, dist, delay, doppler, priority, count, tick);
}
// What the game last asked of the surface soundscape, and how much of it is let through now: under water the wind, the birds
// and the clamour of the surface are muffled further (underwater.h surfaceScale), sent again as that changes.
float ambienceAsked[7] = {0, 0, 0, 0, 0, 0, 0};
float ambienceScale = 1, ambienceScaleSent = 1;
void sendAmbience() {
    const float* a = ambienceAsked;
    const float k = ambienceScale;  // (levels only: the pans, a[3] and a[5], stay)
    platform::sfxAmbience(a[0] * k, a[1] * k, a[2] * k, a[3], a[4] * k, a[5], a[6] * k);
    ambienceScaleSent = k;
}
void set_sfx_ambience(float wm, float wv, float sw, float swp, float dr, float drp, float rain) {
    const float v[7] = {wm, wv, sw, swp, dr, drp, rain};
    std::copy(v, v + 7, ambienceAsked);
    sendAmbience();
}

// The battle's sounds since the last frame, and the ambience when it changed.
void playSounds(Sfx& sfx, uint32_t& ambienceSeen) {
    for (const SfxCue& c : sfx.take())
        play_sfx_cue(soundName(c.sound), c.gain, c.pan, c.distance, c.delay, c.doppler, c.priority, c.count, static_cast<int>(c.tick));
    if (sfx.ambienceVersion() != ambienceSeen) {
        ambienceSeen = sfx.ambienceVersion();
        const Ambience& a = sfx.ambience();
        set_sfx_ambience(a.windMountain, a.windValley, a.swamp, a.swampPan, a.drums, a.drumsPan, a.rain);
        // The loops sent by name (sfx.h kLayerNames): the far battle, the columns, the day's air, fire, a big fire's roar.
        const float level[5] = {a.battle, a.march, a.bed, a.fire, a.roar}, pan[5] = {a.battlePan, a.marchPan, 0, a.firePan, a.firePan};
        for (int i = 0; i < 5; ++i) platform::sfxLayer(kLayerNames[i], level[i] * ambienceScale, pan[i]);
    }
}
// The player's pause, told to the sound when it changes: nothing new starts and what is in flight fades (platform.h).
bool soundPaused = false;
void pauseSounds(bool paused) {
    if (paused == soundPaused) return;
    soundPaused = paused;
    platform::sfxPaused(paused);
}

constexpr uint64_t kBattleSeed = 20261027;
// Which faction each seat plays outside a conquest: the colours of a skirmish (factions.h).
using illyria::game::kSkirmishSeats;
constexpr double kMaxPixelRatio = 3.0;
constexpr float kNorthUp = 1.5707963f;  // camera yaw looking north
// The whole continent in view (2.8 x 3.6 km), and a conquest stack with the
// towns round it.
constexpr float kOverviewDistance = 4233.0f;
constexpr float kStackView = 583.0f;
constexpr float kStartView = 38.0f;  // a war begins among his own men, near enough to tell one from another

struct App {
    illyria::game::Roofs roofs;  // what the camera's eye goes over (roofs.h)
    std::unique_ptr<Battle> battle;
    Camera camera;
    std::unique_ptr<Gestures> gestures;
    Renderer renderer;
    PoleSet poles;  // the flag poles' changeovers (flag_poles.h)
    // A banner going up on the land, as it is shown: the hole dug (to kPoleDug), the pole drawn up by ropes (to kPoleUp), the
    // banner hauled up it. Never quicker than ten seconds from first to last, however many men are at it.
    static constexpr float kPoleDug = 0.36f, kPoleUp = 0.60f, kPoleTall = 8.0f;
    std::unordered_map<uint32_t, float> landPoles;
    float landPole(uint32_t id, int32_t up, float dt = 0) {
        const float is = std::clamp(static_cast<float>(up) / illyria::sim::Conquest::kBannerWork, 0.0f, 1.0f);
        const auto [it, fresh] = landPoles.try_emplace(id, is < 0.15f ? 0.0f : is);
        // (The count comes twice a second: shown a little behind it, so that it runs on evenly.)
        const float rate = std::clamp(std::fabs(is - it->second) * 1.2f, 0.004f, 0.1f) * dt;
        it->second += std::clamp(is - it->second, -rate, rate);
        return it->second;
    }
    // How far over the pole lies: on the ground to the west of its hole till that is dug, and up with a last sway.
    float poleLean(const V3& foot, float done) const {
        const float t = std::clamp((done - kPoleDug) / (kPoleUp - kPoleDug), 0.0f, 1.0f);
        const float flat = 1.5f - std::atan2(battle->heightAt(foot.x - kPoleTall, foot.y) - battle->heightAt(foot.x, foot.y), kPoleTall);
        return flat * (1 - t * t * (3 - 2 * t)) + (done > kPoleUp && done < 0.9f ? 0.012f * std::sin(done * 90) : 0.0f);
    }
    double lastMs = 0;
    float pixelRatio = 1;
    double maxPixelRatio = kMaxPixelRatio;  // lowered by the graphics settings
    // Dynamic resolution: as sharp as the device can draw at a steady rate,
    // between the settings' floor and ceiling (see adaptResolution).
    double minPixelRatio = 1.0, ratio = 1.5;
    bool dynamicResolution = true;  // off: always the settings' ceiling
    double slowSince = -1, fastSince = -1;
    double ceiling = 99, ceilingUntil = -1;  // the finest ratio worth trying again, until then (adaptResolution)
    double fps = 60;
    // Where a frame's time goes (smoothed over about half a second of wall time, however few frames that is): the time
    // from one frame to the next, the simulation's share (every tick of the frame, its computer players included) and
    // how many ticks it ran. A frame far longer than its sim and draw is the browser or the GPU, not the game's code.
    double frameMs = 1000.0 / 60, simMs = 0, ticksPerFrame = 0;
    float rain = 0;              // weather hook (illyria_set_rain)
    uint32_t ambienceSeen = ~0u;  // the ambience last sent to the page
    bool hushed = false;          // ambience silenced on the conquest map
    // Under water (underwater.h): what the eye is in, the sound's latched state and its glided values.
    Underwater under;
    SoundLatch underLatch;
    UnderwaterSound underSound;
    double drawMs = 0;  // CPU time preparing and issuing a frame's drawing (smoothed)
    std::string hud, labels;
    bool shift = false;  // held on the desktop
    bool routing = false;  // a route is being laid with Shift: held till its last point is clicked twice, or Shift let go
    double orderedAt = -1e9;  // when and where the mouse last gave an order: a second click at once there is "at a run"
    float orderedX = 0, orderedY = 0;
    bool mouse = false;  // the pointer is a mouse: left selects, right orders (Gestures)
    bool boxPress = false;  // the press in hand began as a selection box
    float pressX = 0, pressY = 0;
    // The conquest, when playing it: the war on the continent map.
    struct ConquestView {
        std::unique_ptr<illyria::sim::Conquest> c;
        std::shared_ptr<const illyria::sim::Continent> continent;  // outlives restarts of the battle
        bool on = false, paused = false;
        int speed = 1;
        illyria::sim::Conquest::Setup setup{0, 0xFF};  // who plays, as the last conquest was started (a restart keeps it)
        int city = -1;  // the city whose panel is open
        int house = -1;  // the building in it that was clicked (the ground's obstacles; -1: none)
        int overCity = -1, overHouse = -1;  // what the pointer is over, if a click there would open it
        uint32_t panelStack = 0;  // the stack the panel was last opened for (the selection's: Battle::selectedStack)
        double acc = 0;
        std::string json;
        bool hard = true;  // how the computer lords play (the player picks at the start)
        int vectorFrom = -1;  // choosing where this city sends its new armies: the next city tapped
        // Ports: where each city's pier runs out to the water (battle-local), and its heading.
        std::vector<V3> pier;
        std::vector<float> pierYaw;
        std::map<uint32_t, float> heading;  // each boat's last course, so it turns smoothly
        // What the renderer was last given: the towns' holders (tower banners) and the land's reckoning.
        std::vector<std::vector<Renderer::Trim>> trims;  // what each town's buildings wear, as he last saw them (townTrims)
        std::vector<V3> forges;                          // and the chimneys of the smithies among them, on the land
        std::vector<int32_t> forgeCity;
        uint64_t trimsShown = 0;
        float forgeWait = 0;
        std::vector<uint8_t> owners, keepsBare;
        int64_t territoryTick = -1;
        std::vector<uint32_t> bodies;  // the dead picked out to be buried (Conquest::Fallen::man)
        std::unordered_map<uint32_t, float> dug;  // by the same: how far his grave is drawn
        // The ruins' tombs and their light, as they were last shown (placeTombs): what has been told of each, and the shafts the
        // allies come down in (by the man's unit), each fading when he is down.
        struct Shown {
            uint32_t beat = 0;
            bool burst = false, lit = false;
        };
        std::unordered_map<int32_t, Shown> tombs;
        struct Beam {
            V3 at;
            float strength = 0;
            uint32_t tick = 0;
            bool down = false;
        };
        std::unordered_map<uint32_t, Beam> beams;
        uint32_t soulsHeard = 0;                  // the last grave filled in whose soul has been heard to go
        std::vector<uint8_t> fog;  // what the renderer was last told of each square (showFog)
        std::vector<illyria::sim::Conquest::Soldier> men;  // every man of the conquest, as it says he stands (for picking, the minimap and the tests)
        double layoutMs = 0;  // smoothed
        // The minimap: its land, drawn once (RGBA, one pixel to 22 m), and the text handed to the page.
        std::vector<uint8_t> miniLand;
        std::string mini;
    } camp;
    int digDemo = 0;  // `deaths dig` (1) and `deaths lean` (2)
    // A battle's minimap: its ground (drawn once per battle) and the text handed to the page or the overlay.
    std::vector<uint8_t> battleMiniLand;
    const Battle* battleMiniFor = nullptr;
    uint32_t battleMiniTick = 0;
    std::string battleMini;
    // The title screen: the battlefield, still, the camera slowly circling it
    // (cheaply: low resolution, every other frame) behind the page's menu.
    bool title = false;
    V3 titleAt;
    // The land behind a page of the menu (illyria_menu_view): 1 the Long Walk's road from above, 2 a hill to hold; 0 none.
    struct MenuView {
        int kind = 0, place = 0, won = 0;
        bool fresh = true;        // the camera goes straight there, not in a glide
        std::optional<Camera> was;  // the battle's own, to go back to
        V3 at;
        float distance = 0, yaw = 0, pitch = 0;
        int lit = -1;             // the light laid for so many battles won (-1: none)
        float goalW = 0, goalH = 0, goalDistance = 0;
        V3 goalAt;
    } view;
    unsigned frameCount = 0;
    std::unique_ptr<illyria::game::Landing> landing;  // the ship coming in at the start of a conquest, while it is shown
    size_t landingPort = 0;                           // ... and which port it is at
    double waitingTill = 0;  // the game just begun stands still till its soldiers' models are in, and no longer than this (0: it does not)
    std::string saved, error;  // the last save written, and why the last load failed
    // The opening swoop from the whole continent down to the battle.
    bool labShown = false;  // a drill that is over: the view has been taken to the men still standing (labEnded)
    double introStartMs = -1;
    V3 introFrom, introTo;
    float introFromDist = 0, introToDist = 0, introToYaw = 0;
    float introFromYaw = kNorthUp;
    double introHoldMs = 1200, introMoveMs = 5000;
    bool introSettles = false;  // a press during it puts the camera where it was going (a skirmish's opening)
};

App* app = nullptr;
// What the camera stands on: the ground, and over the roofs and the walls of this battle's land.
void standCamera() {
    app->roofs.build(app->battle->region());
    app->camera.setHeightFn([](float x, float y) { return app->battle->heightAt(x, y); });
    app->camera.setRoofFn([](float x, float y) { return app->roofs.at(x, y); });
}
#ifdef ILLYRIA_DEV_HOOKS
double shaderTimeSkew = 0;  // illyria_set_shader_time
#endif

// The whole of the player's host in the view, and (`goal`) the pole it fights for, looking toward the foe: as near as they all fit into the band of
// the screen the bars above and the cards below leave clear.
void frameHost(bool goal) {
    const Battle& b = *app->battle;
    std::vector<V3> in;
    V3 mid;
    for (const illyria::sim::Unit& u : b.world().units())
        if (u.alive() && u.owner == b.localSide()) in.push_back(toV3(u.pos)), mid = mid + in.back();
    if (in.empty()) return;
    mid = mid * (1.0f / static_cast<float>(in.size()));
    if (goal && b.capturePoint().active() && b.capturePoint().neutral()) {
        V3 pole = toV3(b.capturePoint().at());
        pole.z = b.heightAt(pole.x, pole.y) + 18;  // (its top, and the arrow over it: clear of the banner)
        in.push_back(pole);
    }
    V3 foes;
    int nFoes = 0;
    for (const illyria::sim::Unit& u : b.world().units())
        if (u.alive() && u.owner != b.localSide()) foes = foes + toV3(u.pos), ++nFoes;
    if (goal && nFoes > 0) app->camera.rotate(std::atan2(foes.y / static_cast<float>(nFoes) - mid.y, foes.x / static_cast<float>(nFoes) - mid.x) - app->camera.yaw());
    const float vw = app->camera.width(), vh = app->camera.height();
    const V3 ahead{std::cos(app->camera.yaw()), std::sin(app->camera.yaw()), 0};
    if (vw > 1 && vh > 1)
        for (float d = 45; d <= 330; d *= 1.05f)
            for (float k = -0.3f; k <= 0.81f; k += 0.05f) {
                app->camera.lookAt(mid.x + ahead.x * d * k, mid.y + ahead.y * d * k, d);
                if (std::all_of(in.begin(), in.end(), [&](const V3& p) {
                        float x, y;
                        return app->camera.project(p, x, y) && x > vw * 0.05f && x < vw * 0.95f && y > vh * 0.26f && y < vh * 0.82f;
                    }))
                    return;
            }
    app->camera.lookAt(mid.x + ahead.x * 10, mid.y + ahead.y * 10, 160);
}

void frameCamera() {
    const Battle& b = *app->battle;
    // A siege: over the castle from the road's side, high enough for the whole wall (a capital's two doors both in view) and
    // the armies before them.
    V3 at, out;
    float distance;
    if (b.siegeFocus(at, distance, out)) {
        app->camera.lookAt(at.x, at.y, distance);
        app->camera.rotate(std::atan2(-out.y, -out.x) - app->camera.yaw());
        return;
    }
    // Behind the player's line, looking toward the other host.
    frameHost(true);
}

// Start over the whole continent and swoop down to the battle.
void startIntro() {
    const Battle& b = *app->battle;
    frameCamera();
    app->introTo = app->camera.target();
    app->introToDist = app->camera.distance();
    const V3 o = b.origin();
    app->introFrom = {illyria::sim::Continent::kWidth * 0.5f - o.x, illyria::sim::Continent::kHeight * 0.5f - o.y, 0};
    app->introFromDist = kOverviewDistance;
    app->introToYaw = app->camera.yaw();
    // North up over the continent, like the conquest map.
    app->introFromYaw = kNorthUp;
    app->introHoldMs = 1200, app->introMoveMs = 5000;
    app->introSettles = false;
    app->camera.rotate(kNorthUp - app->camera.yaw());
    app->camera.lookAt(app->introFrom.x, app->introFrom.y, app->introFromDist);
    app->introStartMs = 0;  // set on the first frame
}

// A skirmish opens on the other host, then glides to the player's own (the same glide as the intro's).
void startOpening() {
    const Battle& b = *app->battle;
    frameCamera();
    V3 sum;
    int n = 0;
    for (const Squad& q : b.squads())
        if (q.owner != b.localSide() && b.aliveCount(q) > 0) sum = sum + b.squadCentre(q), ++n;
    if (n == 0) return;
    app->introTo = app->camera.target();
    app->introToDist = app->camera.distance();
    app->introToYaw = app->introFromYaw = app->camera.yaw();
    app->introFrom = sum * (1.0f / static_cast<float>(n));
    app->introFromDist = 110;
    app->introHoldMs = 1800, app->introMoveMs = 2600;
    app->introSettles = true;
    app->camera.lookAt(app->introFrom.x, app->introFrom.y, app->introFromDist);
    app->introStartMs = 0;
}

// A battle that just starts: the view on his own men, the horn, and the clock running.
void startAtOnce() {
    frameCamera();
    app->battle->setDeploying(true);
    app->battle->beginBattle();
}

// A short glide to a place, the view's height and heading kept (the first battle's next step is out of sight).
void glideTo(const V3& at) {
    app->introFrom = app->camera.target();
    app->introTo = {at.x, at.y, 0};
    app->introFromDist = app->introToDist = app->camera.distance();
    app->introFromYaw = app->introToYaw = app->camera.yaw();
    app->introHoldMs = 0, app->introMoveMs = 900;
    app->introSettles = false;  // (a press leaves the view where it is)
    app->introStartMs = 0;
}

// The camera where the glide was taking it (a press during a skirmish's opening).
void settleIntro() {
    if (app->introStartMs >= 0 && app->introSettles) {
        app->camera.lookAt(app->introTo.x, app->introTo.y, app->introToDist);
        app->camera.rotate(app->introToYaw - app->camera.yaw());
    }
    app->introStartMs = -1;
}

void stepIntro(double now) {
    if (app->introStartMs < 0) return;
    if (app->introStartMs == 0) app->introStartMs = now;
    const double t = std::clamp((now - app->introStartMs - app->introHoldMs) / app->introMoveMs, 0.0, 1.0);
    const float s = static_cast<float>(t * t * (3 - 2 * t));
    // Pan early, descend on a log scale so the zoom feels even all the way down.
    const float pan = std::min(1.0f, s * 1.6f);
    const float x = app->introFrom.x + (app->introTo.x - app->introFrom.x) * pan;
    const float y = app->introFrom.y + (app->introTo.y - app->introFrom.y) * pan;
    const float d = app->introFromDist * std::pow(app->introToDist / app->introFromDist, s);
    app->camera.lookAt(x, y, d);
    app->camera.rotate(app->introFromYaw + (app->introToYaw - app->introFromYaw) * s - app->camera.yaw());
    if (t >= 1) app->introStartMs = -1;
}

Scenario gScenario = Scenario::Ford;
illyria::game::SkirmishSetup gSetup;  // the Skirmish screen's army and side, kept for a restart
Battle::AiSkill gSkill = Battle::AiSkill::Normal;
bool gDeploy = false;  // a battle that waits for the player to begin it ("deploy":1): the first battle and scripts only; from the menu a battle just starts
// The March (march.h): the book kept between its battles; whether the battle on the screen is one of them, which, and
// whether its end has been written into the book (settleMarch). A march's battle is fought once: there is no Again.
std::unique_ptr<March> gMarch;
bool gMarchBattle = false, gMarchSettled = false;
int gMarchStage = 0;
// The first battle (first_battle.h): whether the battle on the screen is it, and the step it is at.
bool gFirst = false;
illyria::game::FirstBattle gGuide;

void newBattle() {
    gGuide = {};
    app->battle = std::make_unique<Battle>(kBattleSeed + (gMarchBattle ? static_cast<uint64_t>(gMarchStage) : 0), gScenario, gSetup);
    app->battle->setAiSkill(gSkill);
    app->battle->setDeploying(gDeploy);
    app->battleMiniLand.clear();
    // The whole continent, in battle-local coordinates.
    const V3 o = app->battle->origin();
    app->camera.setBounds(-o.x, -o.y, illyria::sim::Continent::kWidth - o.x, illyria::sim::Continent::kHeight - o.y);
    standCamera();
}

// A march's battle has stopped: the survivors, their wounds and ranks go into the book, once.
void settleMarch() {
    if (!gMarchBattle || gMarchSettled || !gMarch || !app->battle->over()) return;
    gMarch->settle(app->battle->outcome(), app->battle->carried());
    gMarchSettled = true;
}

// A march's battle is fought under the Darkness: a night that is paler the further the light has been brought, and its town in
// frost. Won, the day breaks over it and the frost goes out from its heart; lost, the night closes.
void walkLight() {
    static float since = 0;  // seconds since it was decided
    static double last = 0;
    const double now = platform::nowMs();
    const float dt = static_cast<float>(std::clamp(now - last, 0.0, 100.0) / 1000);
    last = now;
    illyria::game::Renderer& r = app->renderer;
    if (!gMarchBattle || app->title || app->view.kind) {
        r.setBattleHour(false);
        r.setFrost({}, {});
        return;
    }
    constexpr int kNoon = 0, kDawn = 2, kNight = 5;
    const Battle& b = *app->battle;
    const int outcome = b.twinsFreed() ? 1 : b.over() ? b.outcome() : 0;  // (the twins free: the day breaks before it is called)
    since = b.twinsFreed() ? b.sinceFreed() : outcome ? since + dt : 0;
    const float dim = 0.28f + 0.03f * static_cast<float>(gMarchStage), t = std::min(since / 7, 1.0f), ease = t * t * (3 - 2 * t);
    r.setBattleHour(true);
    if (outcome != 1) r.setSunSky(kNight, kDawn, dim * (1 - ease));
    else if (ease < 0.5f) r.setSunSky(kNight, kDawn, dim + (1 - dim) * ease * 2);
    else r.setSunSky(kDawn, kNoon, ease * 2 - 1);
    std::vector<illyria::game::Renderer::Frost> frost;
    const March::Stage& st = March::stageInfo(gMarchStage);
    const V3 o = app->battle->origin();
    for (const illyria::sim::Continent::City& c : app->battle->continent().cities()) {
        if (st.defend || st.road() || c.name != st.town) continue;
        const float reach = static_cast<float>(c.radius.toDouble()) * 1.25f + 10.0f;
        const float broken = outcome == 1 ? illyria::game::thawReach(static_cast<uint32_t>(since * 30)) : 0.0f;
        if (broken < reach * 1.5f + 60.0f) frost.push_back({static_cast<float>(c.pos.x.toDouble()) - o.x, static_cast<float>(c.pos.y.toDouble()) - o.y, reach, broken});
    }
    // As the twins see each other, and again when they are free (wherever the demon fell), the view goes to them in two
    // seconds; then it is the player's again.
    static V3 from;
    static float fromFar = 0, turn = 0, turned = 0;
    static const Battle* gliding = nullptr;
    if (const float t2 = b.twinsFreed() ? b.sinceFreed() : b.sinceRisen() ? 0 : b.finaleSeconds(); t2 > 0 && t2 < 2.2f) {
        if (gliding != &b) {
            gliding = &b, from = app->camera.target(), fromFar = app->camera.distance(), turn = b.twinsFreed() ? 0 : 10, turned = 0;
            // (The court has houses and walls about it: the nearest of the sides it can be seen into from.)
            for (const float open : {-0.18f, 2.035f, -1.195f})
                if (const float by = std::remainder(open - app->camera.yaw(), 6.2831853f); std::abs(by) < std::abs(turn)) turn = by;
        }
        const float u = std::min(1.0f, t2 / 2.0f), k = u * u * (3 - 2 * u);
        const V3 to = b.twinsFreed() ? b.twinsFreedAt() : b.heart();
        app->camera.lookAt(from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, fromFar + (14.0f - fromFar) * k);
        app->camera.rotate(turn * k - turned), turned = turn * k;
    } else {
        gliding = nullptr;
    }
    // The frost demon goes in a ring of its own frost, which spreads before each burst of cold (Battle::frostReach).
    if (const float reach = b.frostReach(); reach > 0 && frost.size() < 8) {
        const V3 at = b.unitPosition(b.frostDemon() - 1);
        frost.insert(frost.begin(), {at.x, at.y, reach * 1.25f, 0});
    }
    r.setFrost(frost, app->camera.target());
}

// Light on the twins: cold, up out of the ground as they join hands, and the sun's when they are free.
void finaleLight(std::vector<Renderer::Beam>& shafts) {
    const Battle& b = *app->battle;
    if (!b.finaleBegun()) return;
    const auto ease = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
    Renderer::Beam s;
    if (b.twinsFreed()) {
        const float t = b.sinceFreed();
        s.at = b.twinsFreedAt(), s.tall = 80, s.leanX = 0.16f, s.leanY = 0.1f;
        s.at.z = b.heightAt(s.at.x, s.at.y);
        s.wide = 7.5f, s.strength = 0.5f * ease(t / 2.5f);
        shafts.push_back(s);
        s.wide = 2.6f, s.strength = 0.9f * ease((t - 0.6f) / 2.0f);
        shafts.push_back(s);
    } else if (const float t = b.finaleSeconds(); b.sinceRisen() < 1.6f && t > 5.5f) {
        s.at = b.heart(), s.tall = 40;
        s.at.z = b.heightAt(s.at.x, s.at.y);
        s.wide = 1.0f + 3.5f * ease((t - 5.5f) / 2.5f), s.strength = ease((t - 5.5f) / 2.3f) * (1 - ease(b.sinceRisen() / 1.5f)) * -1.3f;  // (below nought: cold)
        shafts.push_back(s);
    }
}

// The most of a frame the simulation may take (a battle's ticks and a Conquest's alike): past it the frame draws and the
// game runs slower than its clock, rather than every frame waiting on more ticks (and fewer frames owing still more).
constexpr double kSimBudgetMs = 14.0;
// The share of a smoothed reading a frame `dtMs` long replaces: about half a second of wall time to settle, however
// many frames that is (63% of the way in 0.4 s).
double smoothing(double dtMs) { return 1.0 - std::exp(-std::max(dtMs, 0.0) / 400.0); }

// Aims at 60: under 56 frames a second for a second (under 28 for half of one): a quarter step coarser, and that
// ratio is not tried again for half a minute; at 58 or more for four seconds: a quarter step finer (the display
// holds the rate at its own, so "fast" can only be read as "keeping up"). Phones differ by ten times in speed.
void adaptResolution(double now) {
    if (app->fps < 56) {
        app->fastSince = -1;
        if (app->slowSince < 0) app->slowSince = now;
        if (now - app->slowSince > (app->fps < 48 ? 400 : 1000) && app->ratio > app->minPixelRatio) {
            const double step = app->fps < 48 ? 0.5 : 0.25;  // (a blast among hundreds: at once, not a step a second)
            app->ceiling = std::max(app->minPixelRatio, app->ratio - step);  // (this one was too much for now)
            app->ceilingUntil = now + 30000;
            app->ratio = std::max(app->minPixelRatio, app->ratio - step);
            app->slowSince = now;
        }
    } else if (app->fps > 58) {
        app->slowSince = -1;
        if (app->fastSince < 0) app->fastSince = now;
        const double most = std::min(app->maxPixelRatio, platform::canvas().pixelRatio);
        const double cap = now < app->ceilingUntil ? std::min(most, app->ceiling) : most;
        if (now - app->fastSince > 4000 && app->ratio < cap) {
            app->ratio = std::min(cap, app->ratio + 0.25);
            app->fastSince = now;
        }
    } else {
        app->slowSince = app->fastSince = -1;
    }
}

void resizeCanvas() {
    const platform::Canvas cv = platform::canvas();
    app->pixelRatio = static_cast<float>(std::min({cv.pixelRatio, app->maxPixelRatio, std::max(app->ratio, app->minPixelRatio)}));
    if (app->title) app->pixelRatio = std::min(app->pixelRatio, 1.0f);  // behind the menu: cheap
    int w = std::max(1, static_cast<int>(cv.cssW * app->pixelRatio));
    int h = std::max(1, static_cast<int>(cv.cssH * app->pixelRatio));
    if (!platform::resizeCanvas(w, h)) {  // a window's own drawable: drawn at its own ratio
        app->pixelRatio = static_cast<float>(cv.pixelRatio);
        w = std::max(1, static_cast<int>(cv.cssW * cv.pixelRatio));
        h = std::max(1, static_cast<int>(cv.cssH * cv.pixelRatio));
    }
    app->camera.setViewport(static_cast<float>(w), static_cast<float>(h));
    app->gestures->setPixelScale(app->pixelRatio);
    app->renderer.setScreenHeight(static_cast<float>(cv.cssH * std::min(cv.pixelRatio, 2.0)));
}

// The ground, or the water over it, at a battle-local point.
float surfaceAt(float x, float y) {
    const V3 o = app->battle->origin();
    float z = app->battle->heightAt(x, y);
    illyria::sim::Fixed w;
    if (app->battle->continent().waterSurface(illyria::sim::Fixed::fromInt(static_cast<int64_t>(x + o.x)),
                                              illyria::sim::Fixed::fromInt(static_cast<int64_t>(y + o.y)), w))
        z = std::max(z, static_cast<float>(w.toDouble()));
    return z;
}

// The share of a tick the clock has run since the last, in the stacks' hundredths
// of a tick: between ticks everything glides on by it, so nothing steps.
double mapAhead() {
    using C = illyria::sim::Conquest;
    const App::ConquestView& cv = app->camp;
    return cv.paused ? 0.0 : std::clamp(cv.acc, 0.0, 1.0) * C::kTimeScale;
}

// Where a conquest stack stands now, in battle-local metres: the middle of its men (Conquest::bodyOf), or, afloat, its
// boat along its route.
V3 stackPosition(const illyria::sim::Conquest& c, const illyria::sim::Conquest::Stack& s) {
    const V3 o = app->battle->origin();
    int32_t bx, by;
    c.bodyOf(s, static_cast<int32_t>(mapAhead()), bx, by);
    V3 p{static_cast<float>(bx) / 1000.0f - o.x, static_cast<float>(by) / 1000.0f - o.y, 0};
    p.z = s.boat ? surfaceAt(p.x, p.y) : app->battle->heightAt(p.x, p.y);
    return p;
}

// The fog of war, for the renderer: each square eased from what it was to what the player's men see of it now, over a second.
void showFog(float dt) {
    using C = illyria::sim::Conquest;
    App::ConquestView& cv = app->camp;
    const std::vector<C::Sight>& sight = cv.c->sightOf(cv.c->localSide());
    if (!cv.c->fog() || sight.empty()) {
        app->renderer.setFog({}, 0, 0, 0, 0, 0);
        return;
    }
    const bool fresh = cv.fog.size() != sight.size();
    if (fresh) cv.fog.assign(sight.size(), 0);
    const int by = fresh ? 255 : std::max(1, static_cast<int>(dt * 255));
    bool moved = fresh;
    for (size_t i = 0; i < sight.size(); ++i) {
        const int want = sight[i] == C::Sight::Seen ? 255 : sight[i] == C::Sight::Known ? 128 : 0, have = cv.fog[i];
        if (want == have) continue;
        cv.fog[i] = static_cast<uint8_t>(have < want ? std::min(want, have + by) : std::max(want, have - by));
        moved = true;
    }
    const V3 o = app->battle->origin();
    if (moved) app->renderer.setFog(cv.fog, C::kSightCols, C::kSightRows, static_cast<float>(C::kSightCell), -o.x, -o.y);
}

// The conquest's men for this frame: as the conquest says they stand (cv.men, for the minimap and the hot spot) and
// as the field presents them: its squads, its selection (Battle::
// presentConquest). The field's effects, sounds, voices and gates are its own presentation of the conquest's world; here
// it is only told how far between ticks the clock is, and moves on.
void presentConquest(float dt) {
    App::ConquestView& cv = app->camp;
    const double started = platform::nowMs();
    cv.c->visibleSoldiers(cv.c->localSide(), static_cast<int32_t>(mapAhead()), cv.men);
    showFog(dt);
    app->battle->presentConquest(cv.men);
    cv.layoutMs = cv.layoutMs * 0.9 + (platform::nowMs() - started) * 0.1;
    app->battle->setAlpha(static_cast<float>(std::clamp(cv.acc, 0.0, 1.0)));
    app->battle->stepEffects(dt);
}

void placePiers() {
    using C = illyria::sim::Conquest;
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const V3 o = app->battle->origin();
    cv.pier.assign(c.cities().size(), V3{});
    cv.pierYaw.assign(c.cities().size(), 0);
    std::vector<Renderer::Prop> piers;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const C::CityState& cs = c.cities()[i];
        if (!cs.port) continue;
        const V3 from = toV3(c.continent().cities()[i].pos) - V3{o.x, o.y, 0};
        V3 dir = V3{C::centre(cs.hx) - o.x - from.x, C::centre(cs.hy) - o.y - from.y, 0};
        const float len = dir.length();
        dir = dir * (1.0f / std::max(len, 1.0f));
        // Walk out to the water's edge.
        V3 shore = from;
        for (float d = 0; d < len + 200; d += 6) {
            shore = from + dir * d;
            const illyria::sim::Continent::Sample smp = c.continent().sample(illyria::sim::Fixed::fromInt(static_cast<int64_t>(shore.x + o.x)),
                                                                             illyria::sim::Fixed::fromInt(static_cast<int64_t>(shore.y + o.y)));
            illyria::sim::Fixed w;
            if (c.continent().waterSurfaceOf(smp, w) && smp.height + illyria::sim::Fixed::fromRatio(1, 2) < w) break;
        }
        shore = shore - dir * 12.0f;
        const float yaw = std::atan2(dir.y, dir.x);
        shore.z = surfaceAt(shore.x + dir.x * 20, shore.y + dir.y * 20) + 2.0f;
        piers.push_back({shore, yaw, 70.0f, {1, 1, 1}});
        cv.pier[i] = shore + dir * 62.0f;
        cv.pierYaw[i] = yaw;
    }
    app->renderer.setPiers(piers);
}

// The boats, every frame: with their stacks as they sail, along a pier in
// port, or riding at anchor.
void placeBoats() {
    using C = illyria::sim::Conquest;
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const V3 o = app->battle->origin();
    std::vector<Renderer::Prop> out;
    std::map<int32_t, int> moored;  // boats already at each pier
    for (const C::Boat& b : c.boats()) {
        Renderer::Prop p;
        p.scale = std::clamp(app->camera.distance() / 80.0f, 26.0f, 80.0f);  // larger than life, to read on the map
        p.tint = factionColor(b.owner);
        float& yaw = cv.heading.try_emplace(b.id, 0.0f).first->second;
        if (const C::Stack* s = b.stack ? c.findStack(b.stack) : nullptr) {
            p.pos = stackPosition(c, *s);
            p.pos.z = surfaceAt(p.pos.x, p.pos.y);
            if (!s->path.empty()) {
                const float want = std::atan2(C::centre(s->path.front().second) - o.y - p.pos.y, C::centre(s->path.front().first) - o.x - p.pos.x);
                float turn = std::remainder(want - yaw, 6.2831853f);
                yaw += turn * 0.15f;
            }
        } else if (b.port >= 0 && static_cast<size_t>(b.port) < cv.pier.size()) {
            const int k = moored[b.port]++;
            const float py = cv.pierYaw[static_cast<size_t>(b.port)];
            const V3 side{-std::sin(py), std::cos(py), 0};
            p.pos = cv.pier[static_cast<size_t>(b.port)] + side * (k % 2 ? -22.0f : 22.0f) - V3{std::cos(py), std::sin(py), 0} * (20.0f * static_cast<float>(k / 2));
            p.pos.z = surfaceAt(p.pos.x, p.pos.y);
            yaw = py;
        } else {
            p.pos = {C::centre(b.cx) - o.x, C::centre(b.cy) - o.y, 0};
            p.pos.z = surfaceAt(p.pos.x, p.pos.y);
        }
        p.yaw = yaw;
        out.push_back(p);
    }
    app->renderer.setBoats(out);
}

#ifdef ILLYRIA_DEV_HOOKS
// Test hook, for pictures of towns in colours the war has not given them yet (presentation only: the sim is
// untouched). ILLYRIA_LIST_CITIES=1 prints every town (number, name, holder, place in battle metres);
// ILLYRIA_DEMO_OWNERS="town:side,town:side" shows those towns held by those sides (255: nobody); with
// ILLYRIA_DEMO_FROM_TICK=N it starts at tick N, so a picture before and after a capture can be had in one run.
void devOwners(std::vector<uint8_t>& owners, const illyria::sim::Conquest& c) {
    static bool listed = false;
    if (!listed && std::getenv("ILLYRIA_LIST_CITIES")) {
        listed = true;
        const V3 o = app->battle->origin();
        for (size_t i = 0; i < owners.size(); ++i)
            std::fprintf(stderr, "CITY %zu %s holder=%d at %.1f,%.1f\n", i, c.continent().cities()[i].name.c_str(), static_cast<int>(owners[i]),
                         c.continent().cities()[i].pos.x.toDouble() - o.x, c.continent().cities()[i].pos.y.toDouble() - o.y);
    }
    const char* from = std::getenv("ILLYRIA_DEMO_FROM_TICK");
    if (from && c.tick() < std::atoll(from)) return;
    const char* spec = std::getenv("ILLYRIA_DEMO_OWNERS");
    int town, side, used = 0;
    while (spec && std::sscanf(spec, "%d:%d%n", &town, &side, &used) == 2) {
        if (town >= 0 && static_cast<size_t>(town) < owners.size()) owners[static_cast<size_t>(town)] = static_cast<uint8_t>(side);
        spec += used;
        if (*spec == ',') ++spec;
    }
}
#endif

// Where one of the fallen lies as he is drawn: his body where it came to rest, or his bones where he fell.
V3 placeOf(const illyria::sim::Conquest::Fallen& d) {
    const V3 o = app->battle->origin();
    V3 at{static_cast<float>(d.x) / 1000.0f - o.x, static_cast<float>(d.y) / 1000.0f - o.y, 0};
    if (V3 body; d.unit && !d.blown && app->renderer.bodyAt(d.unit - 1, body) && std::hypot(body.x - at.x, body.y - at.y) < 12) at = body;
    at.z = app->battle->heightAt(at.x, at.y);
    return at;
}

// Every body the player could pick out: lying still, on land in his men's sight.
template <class F>
void eachBody(F&& f) {
    using C = illyria::sim::Conquest;
    if (!app->camp.on) return;
    const C& c = *app->camp.c;
    for (const C::Field& field : c.fields())
        if (!field.stack)
            for (const C::Fallen& d : field.lie)
                if (!d.by && !d.lost && (!c.fog() || c.sightAt(c.localSide(), static_cast<float>(d.x) / 1000.0f, static_cast<float>(d.y) / 1000.0f) == C::Sight::Seen)) f(d);
}
bool bodyMarked(uint32_t man) { return std::find(app->camp.bodies.begin(), app->camp.bodies.end(), man) != app->camp.bodies.end(); }

// The body under a click (its Fallen::man), or 0.
uint32_t bodyUnder(float px, float py) {
    uint32_t best = 0;
    float near = 1;
    eachBody([&](const auto& d) {
        float x, y, ex = 0, ey = 0, nx = 0, ny = 0;
        const V3 at = placeOf(d) + V3{0, 0, 0.2f};
        if (!app->camera.project(at, x, y) || !app->camera.project(at + V3{1, 0, 0}, ex, ey) || !app->camera.project(at + V3{0, 1, 0}, nx, ny)) return;
        // Within his own length of his middle as he is seen, or a finger's breadth from far off.
        const float reach = std::max(20.0f * app->pixelRatio, std::max(std::hypot(ex - x, ey - y), std::hypot(nx - x, ny - y)));
        if (const float away = std::hypot(x - px, y - py) / reach; away < near) near = away, best = d.man;
    });
    return best;
}

// A box with none of the player's living in it picks out the dead there, and leaves his soldiers picked as they were.
bool boxBodies(float x0, float y0, float x1, float y1, bool more) {
    if (!app->camp.on) return false;
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    const auto inside = [&](const V3& p) {
        float x, y;
        return app->camera.project(p, x, y) && x >= x0 && x <= x1 && y >= y0 && y <= y1;
    };
    const auto& units = app->battle->world().units();
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].alive() && units[i].owner == app->camp.c->localSide() && inside(app->battle->unitPosition(i))) return false;
    std::vector<uint32_t> in;
    eachBody([&](const auto& d) {
        if (inside(placeOf(d))) in.push_back(d.man);
    });
    if (in.empty()) return false;
    if (!more) app->camp.bodies.clear();
    for (uint32_t man : in)
        if (!bodyMarked(man)) app->camp.bodies.push_back(man);
    return true;
}

// The dead about the selected stack's men, near enough to be looked at.
std::vector<uint32_t> bodiesHere(const illyria::sim::Conquest::Stack& s) {
    std::vector<uint32_t> out;
    eachBody([&](const auto& d) {
        if (std::hypot(static_cast<float>(d.x - s.px), static_cast<float>(d.y - s.py)) < 60000) out.push_back(d.man);
    });
    return out;
}

void showTownPick();  // (below, with the taps on a town)

// The hour's light over a Conquest, and the unburied dead of its old battlefields (Conquest::Field).
void placeDead() {
    using C = illyria::sim::Conquest;
    std::vector<Renderer::Grave> graves;
    std::unordered_map<size_t, Renderer::Digger> diggers;
    for (const Renderer::Spill& s : app->renderer.takeSpills()) app->battle->spadeful(s.at, s.speed);
    if (app->camp.on) {
        const C& c = *app->camp.c;
        enum { kNoon = 0, kEvening = 1, kDawn = 2, kNight = 5 };  // sky_moods.h
        const float t = static_cast<float>(c.tick() % static_cast<uint32_t>(C::kSunTicks));
        const auto along = [t](int32_t from, int32_t to) { return (t - static_cast<float>(from)) / static_cast<float>(to - from); };
        const int32_t sunset = (C::kDuskAt + C::kNightAt) / 2, sunrise = (C::kDawnAt + C::kSunTicks) / 2;
        C::Light light = c.light();
#ifdef ILLYRIA_DEV_HOOKS
        if (std::getenv("ILLYRIA_NIGHT")) light = C::Light::Night;  // test hook: the sky of night, whatever the hour
#endif
        if (light == C::Light::Day) app->renderer.setSunSky(kNoon, kNoon, 0);
        else if (light == C::Light::Night) app->renderer.setSunSky(kNight, kNight, 0);
        else if (light == C::Light::Dusk) t < static_cast<float>(sunset) ? app->renderer.setSunSky(kNoon, kEvening, along(C::kDuskAt, sunset)) : app->renderer.setSunSky(kEvening, kNight, along(sunset, C::kNightAt));
        else t < static_cast<float>(sunrise) ? app->renderer.setSunSky(kNight, kDawn, along(C::kDawnAt, sunrise)) : app->renderer.setSunSky(kDawn, kNoon, along(sunrise, C::kSunTicks));
        const V3 o = app->battle->origin();
        const V3 eye = app->camera.target();
        if (c.fields().empty()) app->camp.dug.clear(), app->camp.bodies.clear();
        for (const C::Mound& m : c.mounds()) {
            Renderer::Grave g;
            g.at = {static_cast<float>(m.x) / 1000.0f - o.x, static_cast<float>(m.y) / 1000.0f - o.y, 0};
            if (std::hypot(g.at.x - eye.x, g.at.y - eye.y) > 340.0f) continue;
            g.at.z = app->battle->heightAt(g.at.x, g.at.y);
            g.seed = m.man * 2654435761u >> 8;
            g.mound = true;
            g.days = static_cast<float>(c.tick() - m.at) / static_cast<float>(C::kTicksPerDay);
#ifdef ILLYRIA_DEV_HOOKS
            // Test hook: the graves so many days older than they are (ILLYRIA_GRAVE_DAYS=2.5), each a little more than the one before.
            if (const char* days = std::getenv("ILLYRIA_GRAVE_DAYS")) g.days += static_cast<float>(std::atof(days)) * static_cast<float>(&m - c.mounds().data());
#endif
            graves.push_back(g);
        }
#ifdef ILLYRIA_DEV_HOOKS
        // Test hook: the first dead of the war blown to pieces, so many of them (ILLYRIA_BLOW=4), once four have fallen.
        static bool blew = false;
        if (const char* n = std::getenv("ILLYRIA_BLOW"); n && !blew && !c.fields().empty() && c.fields()[0].lie.size() >= 4) {
            blew = true;
            auto& w = const_cast<illyria::sim::World&>(app->battle->world());
            for (size_t k = 0; k < std::min<size_t>(static_cast<size_t>(std::atoi(n)), c.fields()[0].lie.size()); ++k)
                if (const auto* u = w.findUnit(c.fields()[0].lie[k].unit)) w.placeSatchel(0, u->pos, illyria::sim::unitStats(illyria::sim::UnitType::DwarfGrenadier).satchels.charge, 1);
        }
#endif
        for (const C::Field& f : c.fields()) {
            const float fx = static_cast<float>(f.x) / 1000.0f - o.x, fy = static_cast<float>(f.y) / 1000.0f - o.y;
            if (std::hypot(fx - eye.x, fy - eye.y) > 340.0f) continue;
            const C::Unrest unrest = c.unrest(f);
            const bool dark = light == C::Light::Night || light == C::Light::Dusk;
            for (const C::Fallen& d : f.lie) {
                // (While his body itself still lies there, ten minutes, there are no bones to see.)
                const illyria::sim::Unit* body = d.unit ? app->battle->world().findUnit(d.unit) : nullptr;
#ifdef ILLYRIA_DEV_HOOKS
                if (std::getenv("ILLYRIA_BONES")) body = nullptr;  // (test hook: the bones at once)
#endif
                Renderer::Grave g;
                g.at = placeOf(d);
                g.seed = d.man * 2654435761u >> 8;
                // (Of a man blown apart there is his head to find, and a pale light over it in the dark; of one the water has, nothing.)
                const bool up = unrest == C::Unrest::Risen;
                g.bones = !up && !body && !d.blown && !d.lost;
                g.skull = !up && d.blown && !d.lost && !d.parts;
                g.light = dark && !d.lost && (unrest != C::Unrest::Quiet || (d.blown && !up));
                g.marked = bodyMarked(d.man);
                g.unit = d.unit;
                if (d.dug > 0) {
                    const int32_t x = d.gx, y = d.gy;
                    g.pit = {static_cast<float>(x) / 1000.0f - o.x, static_cast<float>(y) / 1000.0f - o.y, 0};
                    g.pit.z = app->battle->heightAt(g.pit.x, g.pit.y);
                    // (The digging is counted twice a second: between, it is drawn a little behind.)
                    float& shown = app->camp.dug[d.man];
                    const float is = static_cast<float>(d.dug) / static_cast<float>(C::kGraveTicks);
                    shown = std::min(is, shown + std::max(0.0f, is - shown) * 0.12f + 0.0005f);
                    g.dug = shown;
                    if (d.by) {
                        // The hole dug, its earth on the heap; then they stand by while he is laid in it; then the heap goes back.
                        const V3 heap = Renderer::heapOf(g);
                        const bool filling = g.dug > 0.72f;
                        const Renderer::Digger how{filling ? heap : g.pit, filling ? g.pit : heap, g.dug >= 0.5f && !filling};
                        if (const C::Stack* s = c.findStack(d.by))
                            for (const auto& a : s->armies)
                                for (const auto& m : a.men)
                                    if (m.alive() && m.unit && std::hypot(static_cast<float>(m.ax - x), static_cast<float>(m.ay - y)) < 2600)
                                        if (const auto* u = app->battle->world().findUnit(m.unit); u && !u->hasMoveTarget && !u->engaged) diggers[m.unit - 1] = how;
                    }
                }
                graves.push_back(g);
            }
        }
    }
    // Those raising a banner: the hole for its pole first, then they stand by while it goes up.
    if (app->camp.on && app->camp.c) {
        const V3 o = app->battle->origin();
        for (const auto& b : app->camp.c->landBanners()) {
            const float done = app->landPole(b.id, b.up);
            if (done >= 1 || b.hands == 0) continue;
            const V3 pole{static_cast<float>(b.x) / 1000.0f - o.x, static_cast<float>(b.y) / 1000.0f - o.y, 0};
            int spades = 0;
            for (const auto& u : app->battle->world().units()) {
                if (spades >= 3) break;
                if (!u.alive() || u.owner != b.owner || u.hasMoveTarget || u.engaged) continue;
                const V3 d{static_cast<float>(u.pos.x.toDouble()) - pole.x, static_cast<float>(u.pos.y.toDouble()) - pole.y, 0};
                const float far = std::hypot(d.x, d.y);
                if (far > 3.0f || far < 0.2f) continue;
                if (done < App::kPoleDug) {
                    diggers[u.id - 1] = {pole + d * (0.6f / far), pole + V3{-d.y, d.x, 0} * (1.6f / far) + d * (1.2f / far), false};
                } else {
                    // The pole drawn up by ropes, then its banner hauled up it.
                    const V3 foot{pole.x, pole.y, app->battle->heightAt(pole.x, pole.y)};
                    const float lean = app->poleLean(foot, done);
                    const float up = 0.92f * App::kPoleTall;
                    diggers[u.id - 1] = {pole, foot + V3{-std::sin(lean) * up, 0, std::cos(lean) * up}, false, true};
                }
                ++spades;
            }
        }
    }
    // Those at work on a town's building (Conquest::buildStep): some haul the timbers up its wall on ropes, others dig its footings.
    if (app->camp.on && app->camp.c) {
        const C& c = *app->camp.c;
        const V3 o = app->battle->origin(), eye = app->camera.target();
        for (size_t i = 0; i < c.cities().size(); ++i)
            for (const C::Building& b : c.cities()[i].buildings) {
                if (!b.working || b.hands == 0) continue;
                const C::Site3 w = c.siteOf(static_cast<int32_t>(i), b.house);
                const V3 mid{static_cast<float>(w.x) / 1000.0f - o.x, static_cast<float>(w.y) / 1000.0f - o.y, 0};
                if (std::hypot(mid.x - eye.x, mid.y - eye.y) > 300.0f) continue;
                const V3 ux{static_cast<float>(w.ux) / 1000.0f, static_cast<float>(w.uy) / 1000.0f, 0}, uy{-ux.y, ux.x, 0};
                const float hx = static_cast<float>(w.hx) / 1000.0f, hy = static_cast<float>(w.hy) / 1000.0f;
                const auto& castle = c.continent().cities()[i].castle;
                const float tall = b.house < 0 ? 0.55f * static_cast<float>(castle.keepHeight.toDouble()) : 0.9f * static_cast<float>(castle.houses[static_cast<size_t>(b.house)].height.toDouble());
                for (const auto& u : app->battle->world().units()) {
                    if (!u.alive() || u.owner != c.cities()[i].owner || u.hasMoveTarget || u.engaged || illyria::sim::NavGrid::mountedGait(u.stats.gait)) continue;
                    const V3 p{static_cast<float>(u.pos.x.toDouble()), static_cast<float>(u.pos.y.toDouble()), 0}, d = p - mid;
                    const float x = d.x * ux.x + d.y * ux.y, y = d.x * uy.x + d.y * uy.y;
                    const float wx = std::clamp(x, -hx, hx), wy = std::clamp(y, -hy, hy), off = std::hypot(x - wx, y - wy);
                    if (off > 4.5f || off < 0.1f) continue;
                    const V3 wall = mid + ux * wx + uy * wy, out = (p - wall) * (1.0f / off);
                    if (u.id % 2) diggers[u.id - 1] = {wall, wall + V3{0, 0, app->battle->heightAt(p.x, p.y) + tall}, false, true};
                    else if (off < 2.0f) diggers[u.id - 1] = {p - out * 0.7f, p + V3{-out.y, out.x, 0} * 1.5f, false};
                }
            }
    }
    if (app->digDemo)  // (`deaths dig`: every man of the player's digs where he stands)
        for (const auto& u : app->battle->world().units())
            if (u.alive() && u.owner == 0) {
                const V3 at{static_cast<float>(u.pos.x.toDouble()), static_cast<float>(u.pos.y.toDouble()), 0};
                diggers[u.id - 1] = {at + V3{1.3f, 0, 0}, at + V3{1.2f, u.id % 2 ? 1.6f : -1.6f, 0}, app->digDemo > 1};
            }
    app->renderer.setDiggers(std::move(diggers));
    // Those who came to the ruins before: their bones about the foot of the stones, till the place is emptied and after.
    if (app->camp.on) {
        const V3 o = app->battle->origin(), eye = app->camera.target();
        for (const C::Place& p : app->camp.c->places()) {
            const float x = static_cast<float>(p.x) / 1000.0f - o.x, y = static_cast<float>(p.y) / 1000.0f - o.y;
            if (p.kind != C::Place::Kind::Ruin || std::hypot(x - eye.x, y - eye.y) > 340.0f) continue;
            uint32_t dice = static_cast<uint32_t>(p.site) * 2654435761u + 9u;
            const auto roll = [&dice] { return dice = dice * 1664525u + 1013904223u, static_cast<float>(dice >> 16 & 0xFFFF) / 65535.0f; };
            for (int k = 0, n = 5 + static_cast<int>(roll() * 7); k < n; ++k) {
                const float a = roll() * 6.2832f, r = 14.2f + 3.6f * roll();  // (clear of the stone, on the levelled ground)
                V3 at{x + r * std::cos(a), y + r * std::sin(a), 0};
                at.z = app->battle->heightAt(at.x, at.y);
                Renderer::Grave g;
                g.at = at, g.seed = dice >> 8;
                graves.push_back(g);
            }
        }
    }
    app->renderer.setGraves(std::move(graves));
}

// The places of the wild (Conquest::places): the mills, the wells and the rest, standing whether or not anybody has found them.
void placeWild() {
    using C = illyria::sim::Conquest;
    std::vector<Renderer::StillPlace> shown;
    if (app->camp.on) {
        const C& c = *app->camp.c;
        const V3 o = app->battle->origin(), eye = app->camera.target();
        const float reach = std::max(700.0f, app->camera.distance() * 2.0f);
        for (const C::Place& p : c.places()) {
            if (p.kind == C::Place::Kind::Ruin) continue;  // (drawn as the land's own)
            Renderer::StillPlace s;
            s.kind = static_cast<int>(p.kind);
            s.at = {static_cast<float>(p.x) / 1000.0f - o.x, static_cast<float>(p.y) / 1000.0f - o.y, 0};
            if (std::hypot(s.at.x - eye.x, s.at.y - eye.y) > reach) continue;
            s.turn = static_cast<float>(c.placeTurn(p)) * 0.78539816f;
            // Its foot at the lowest of the ground about it, less a hand: no corner hangs in the air.
            const float half = p.kind == C::Place::Kind::Mill || p.kind == C::Place::Kind::BearCave ? 3.4f : p.kind == C::Place::Kind::Wreck ? 2.6f : 1.0f;
            s.at.z = app->battle->heightAt(s.at.x, s.at.y);
            const float middle = s.at.z;
            for (int k = 0; k < 8; ++k)
                s.at.z = std::min(s.at.z, std::max(middle - 0.7f, app->battle->heightAt(s.at.x + half * std::cos(static_cast<float>(k) * 0.785398f), s.at.y + half * std::sin(static_cast<float>(k) * 0.785398f))));
            if (p.kind == C::Place::Kind::Hoard) s.at.z = middle + 0.08f;  // (thrown earth, higher than the grass about it)
            s.spent = p.taken || c.tick() < p.dry;
            shown.push_back(s);
        }
    }
    app->renderer.setPlaces(shown);
}

// The ports the lords landed at (Conquest::ports): the pier where the conquest's own deck is, the ship by it, the stores.
void placePorts() {
    using C = illyria::sim::Conquest;
    std::vector<Renderer::PortView> shown;
    float seconds = 0;
    if (app->camp.on && app->camp.c->presentedWorld()) {
        C& c = *app->camp.c;
        const illyria::sim::Region& land = *c.presentedWorld()->region();
        const V3 o = app->battle->origin();
        seconds = static_cast<float>((static_cast<double>(c.tick()) + std::clamp(app->camp.acc, 0.0, 1.0)) / C::kTicksPerSecond);
        for (const C::Port& p : c.ports()) {
            const illyria::sim::Deck d = C::pierOf(p, land);
            Renderer::PortView v;
            illyria::game::Berth& b = v.berth;
            b.foot = {static_cast<float>(p.x) / 1000.0f - o.x, static_cast<float>(p.y) / 1000.0f - o.y, static_cast<float>(d.centre.z.toDouble())};
            b.yaw = std::atan2(static_cast<float>(p.oy), static_cast<float>(p.ox));
            b.length = static_cast<float>(p.length);
            const illyria::sim::Fixed sea = land.waterSurfaceAt(d.centre.x + d.dir.x * d.halfSpan, d.centre.y + d.dir.y * d.halfSpan);
            b.water = sea.raw == illyria::sim::Region::kDryRaw ? b.foot.z - 1.0f : static_cast<float>(sea.toDouble());
            b.left = p.left;
            v.plank = true;
            if (app->landing && p.side == c.localSide()) v.out = app->landing->shipOut(), v.plank = app->landing->plank();
            v.colour = factionColor(p.side);
            const V3 out{std::cos(b.yaw), std::sin(b.yaw), 0}, left{-out.y, out.x, 0};
            for (const C::Cargo& g : C::cargo()) {
                V3 at = b.foot + out * (static_cast<float>(g.out) / 100.0f) + left * (static_cast<float>(g.left) / 100.0f);
                at.z = app->battle->heightAt(at.x, at.y) - 0.05f;
                v.goods.push_back({at, g.barrel ? 1.0f : static_cast<float>(g.h) / 110.0f, g.barrel});
            }
            shown.push_back(std::move(v));
        }
    }
    app->renderer.setPorts(shown, seconds);
}

// The tombs of the ruins, whose doors open and whose masters come out (Conquest::Place::open), and the light on a ruin won.
void placeTombs(float dt) {
    using C = illyria::sim::Conquest;
    std::vector<Renderer::Tomb> tombs;
    std::vector<Renderer::Beam> shafts;
    if (!app->camp.on) {
        finaleLight(shafts);
        app->renderer.setTombs(tombs, shafts);
        return;
    }
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const V3 o = app->battle->origin(), eye = app->camera.target();
    const float now = static_cast<float>(c.tick());
    const auto ease = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
    for (const C::Place& p : c.places()) {
        if (p.kind != C::Place::Kind::Ruin || !p.open) continue;
        const auto& site = c.continent().sites()[static_cast<size_t>(p.site)];
        const V3 mid{static_cast<float>(site.pos.x.toDouble()) - o.x, static_cast<float>(site.pos.y.toDouble()) - o.y, static_cast<float>(site.pos.z.toDouble())};
        if (std::hypot(mid.x - eye.x, mid.y - eye.y) > 900.0f) continue;
        App::ConquestView::Shown& shown = cv.tombs[p.site];
        const float since = (now - static_cast<float>(p.open)) / 30.0f, grind = static_cast<float>(C::kDoorTicks) / 30.0f;
        Renderer::Tomb t;
        t.at = mid;
        // It grinds ajar by jerks, and is thrown wide.
        const float jerk = since + 0.16f * std::sin(since * 9.0f);
        t.swing = since < grind ? 0.17f * ease(jerk / grind) : 0.17f + 0.83f * (1 - std::pow(1 - std::clamp((since - grind + 0.08f) / 0.30f, 0.0f, 1.0f), 3.0f));
        t.ember = p.glow ? 0.0f : since < grind ? ease(since / grind) : std::max(0.25f, 1.0f - (since - grind) * 0.12f);
        tombs.push_back(t);
        // Its door, and the way out of it.
        int32_t dx, dy;
        c.ruinSpot(p, 0, 30, dx, dy);
        const float turn = static_cast<float>(illyria::sim::Continent::Site::turns(static_cast<size_t>(p.site))) * 1.5707963f;
        const V3 out{std::sin(turn), -std::cos(turn), 0}, door{static_cast<float>(dx) / 1000.0f - o.x, static_cast<float>(dy) / 1000.0f - o.y, mid.z + 2.7f};
        if (since < grind && since > 0 && c.tick() / 10 != shown.beat) shown.beat = c.tick() / 10, app->battle->ruinShown(Battle::Ruin::Grind, door, out);
        if (since >= grind && !shown.burst) {
            shown.burst = true;
            if (since < grind + 1.0f) app->battle->ruinShown(Battle::Ruin::Burst, door, out);
        }
        if (!p.glow) continue;
        const float lit = (now - static_cast<float>(p.glow)) / 30.0f, gone = p.taken ? p.light ? (now - static_cast<float>(p.light)) / 30.0f - 11.0f : 100.0f : 0.0f;
        const float strength = ease(lit / 3.5f) * (1 - ease(gone / 6.0f));
        if (strength <= 0) continue;
        if (!shown.lit) {
            shown.lit = true;
            if (lit < 1.0f) app->battle->ruinShown(Battle::Ruin::Light, mid, out);
        }
        // Shafts all leaning one way, as through a break in cloud, each brightening and dimming in its own time.
        uint32_t dice = static_cast<uint32_t>(p.site) * 2654435761u + 41u;
        const auto roll = [&dice] { return dice = dice * 1664525u + 1013904223u, static_cast<float>(dice >> 16 & 0xFFFF) / 65535.0f; };
        const float lean = roll() * 6.2832f;
        {
            // The whole place brightens, and the shafts stand in that.
            Renderer::Beam all;
            all.at = mid, all.leanX = std::cos(lean) * 0.34f, all.leanY = std::sin(lean) * 0.34f, all.wide = 17, all.strength = strength * 0.26f, all.tall = 80;
            shafts.push_back(all);
        }
        for (int k = 0; k < 18; ++k) {
            const float a = roll() * 6.2832f, r = 13.0f * std::sqrt(roll()), breathe = 0.72f + 0.28f * std::sin(now / 30.0f * (0.25f + 0.35f * roll()) + roll() * 6.2832f);
            Renderer::Beam s;
            s.at = {mid.x + r * std::cos(a), mid.y + r * std::sin(a), 0};
            s.at.z = app->battle->heightAt(s.at.x, s.at.y);
            s.leanX = std::cos(lean) * 0.34f + (roll() - 0.5f) * 0.05f, s.leanY = std::sin(lean) * 0.34f + (roll() - 0.5f) * 0.05f;
            s.wide = 1.4f + 3.2f * roll() * roll();
            s.strength = strength * breathe * (0.45f + 0.45f * roll());
            s.tall = 70;
            shafts.push_back(s);
        }
    }
    // Each ally in a beam of his own, there a moment before him, and gone a moment after he is on his feet.
    for (const illyria::sim::Unit& u : app->battle->world().units()) {
        if (u.errand.kind != illyria::sim::Unit::Errand::Kind::Descend || u.errand.way.empty()) continue;
        const illyria::sim::Vec3& at = u.errand.way.front();
        App::ConquestView::Beam& b = cv.beams[u.id];
        b.at = {static_cast<float>(at.x.toDouble()), static_cast<float>(at.y.toDouble()), static_cast<float>(at.z.toDouble())};
        b.tick = c.tick();
        b.down = false;
        if (u.errand.wait < 45) b.strength = std::min(1.0f, b.strength + dt * 1.1f);
    }
    for (auto it = cv.beams.begin(); it != cv.beams.end();) {
        App::ConquestView::Beam& b = it->second;
        if (b.tick != c.tick()) {
            if (!b.down) b.down = true, app->battle->ruinShown(Battle::Ruin::Alight, b.at, {0, 0, 0});
            b.strength -= dt * 0.55f;
        }
        if (b.strength <= 0 && b.down) {
            it = cv.beams.erase(it);
            continue;
        }
        Renderer::Beam s;
        s.at = b.at, s.wide = 2.3f, s.strength = std::max(0.0f, b.strength) * 1.7f, s.tall = 80;
        shafts.push_back(s);
        ++it;
    }
    // Over a grave just filled in the sun breaks through, by day or night, and he who lay there goes up in it.
    uint32_t heard = cv.soulsHeard;
    for (const C::Mound& m : c.mounds()) {
        const float s = (now - static_cast<float>(m.at)) / 30.0f;
        if (!m.at || s < 0 || s > 10.0f) continue;
        V3 at{static_cast<float>(m.x) / 1000.0f - o.x, static_cast<float>(m.y) / 1000.0f - o.y, 0};
        if (std::hypot(at.x - eye.x, at.y - eye.y) > 900.0f || !c.canSee(c.localSide(), C::kNeutral, static_cast<float>(m.x) / 1000.0f, static_cast<float>(m.y) / 1000.0f)) continue;
        at.z = app->battle->heightAt(at.x, at.y);
        if (m.at > cv.soulsHeard) heard = std::max(heard, m.at), app->battle->ruinShown(Battle::Ruin::Light, at, {0, 0, 0});
        const float strength = ease(s / 1.4f) * (1 - ease((s - 7.0f) / 3.0f)), lean = static_cast<float>(m.man * 2654435761u >> 22) * 0.0061f;
        Renderer::Beam ray;
        ray.at = at, ray.leanX = std::cos(lean) * 0.10f, ray.leanY = std::sin(lean) * 0.10f, ray.tall = 80;
        ray.wide = 3.6f, ray.strength = strength * 0.55f;
        shafts.push_back(ray);
        ray.wide = 1.5f, ray.strength = strength * 1.0f;
        shafts.push_back(ray);
        // He stands up out of the earth, is still a moment, and then is drawn away, faster and faster.
        const float gone = std::max(0.0f, s - 3.0f), up = -1.3f + 1.7f * ease((s - 1.0f) / 2.0f) + 0.42f * gone * gone;
        Renderer::Beam soul;
        soul.at = {at.x + ray.leanX * up, at.y + ray.leanY * up, at.z + up};
        soul.tall = -2.3f, soul.wide = 1.15f, soul.strength = ease((s - 1.0f) / 1.2f) * (1 - ease((s - 7.2f) / 2.2f));
        if (soul.strength > 0) shafts.push_back(soul);
    }
    cv.soulsHeard = heard;
    app->renderer.setTombs(tombs, shafts);
}

// What the towns' buildings wear (docs/BUILDING_TREES.md): a range its targets, a stronghold its timber galleries. Each
// piece goes up as the men work at it; a town out of sight is left as it was last seen.
void townTrims(App* app, float dt) {
    using Trim = Renderer::Trim;
    namespace sim = illyria::sim;
    using C = sim::Conquest;
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const auto num = [](const auto& f) { return static_cast<float>(f.toDouble()); };
    const size_t n = c.cities().size();
    if (cv.trims.size() != n) cv.trims.assign(n, {}), cv.forges.clear(), cv.forgeCity.clear();
    for (size_t i = 0; i < n; ++i) {
        const C::CityState& cs = c.cities()[i];
        if (cs.owner != c.localSide() && !c.seesCity(c.localSide(), static_cast<int32_t>(i))) continue;
        std::vector<Trim>& out = cv.trims[i];
        out.clear();
        for (size_t f = cv.forges.size(); f-- > 0;)
            if (cv.forgeCity[f] == static_cast<int32_t>(i)) cv.forges.erase(cv.forges.begin() + static_cast<long>(f)), cv.forgeCity.erase(cv.forgeCity.begin() + static_cast<long>(f));
        const sim::Continent::Castle& k = c.continent().cities()[i].castle;
        const V3 cloth = factionColor(cs.owner);
        for (const C::Building& b : cs.buildings) {
            const int32_t need = c.workNeeded(static_cast<int32_t>(i), b);
            const float done = b.working ? std::clamp(static_cast<float>(b.work) / static_cast<float>(std::max(1, need)), 0.0f, 1.0f) : 0.0f;
            // How much stands of the shop itself (0), of its first step (1) and its second (2).
            const auto stands = [&](int step) {
                if (step == 0) return b.made ? 1.0f : done;
                if (b.step >= step) return 1.0f;
                return b.made && b.working && b.step + 1 == step ? done : 0.0f;
            };
            const auto put = [&](Trim::Kind kind, V3 at, float yaw, float up, float wide = 1, float tall = 1) {
                if (up > 0.01f) out.push_back({kind, at, yaw, wide, tall, up, kind == Trim::Banner ? cloth : V3{1, 1, 1}});
            };
            if (b.house < 0) {
                const int way = b.step ? b.branch : b.next;
                const float half = num(k.keepHalf), high = num(k.keepHeight), turn = std::atan2(num(k.keepAxis.y), num(k.keepAxis.x));
                const V3 mid{num(k.keep.x), num(k.keep.y), num(k.keep.z)};
                for (int side = 0; side < 4; ++side) {
                    const float up = stands(side % 2 ? 2 : 1), yaw = turn + 1.5707963f * static_cast<float>(side);
                    const V3 o{std::cos(yaw), std::sin(yaw), 0}, u{-o.y, o.x, 0};
                    const V3 face = mid + o * (half * 0.965f);
                    if (way == sim::kMarket) put(Trim::Awning, face, yaw, up, half * 0.8f);
                    if (way == sim::kStronghold) put(Trim::Hoarding, face + V3{0, 0, high * 0.8f}, yaw, up, half * 0.72f, high * 0.05f);
                    if (way == sim::kHall)
                        for (float s : {-0.68f, 0.68f}) put(Trim::Banner, face + u * (half * s) + V3{0, 0, high * 0.8f}, yaw, up, half * 0.14f, high * 0.5f);
                }
                continue;
            }
            if (b.house >= static_cast<int32_t>(k.houses.size())) continue;
            const sim::Continent::Castle::House& h = k.houses[static_cast<size_t>(b.house)];
            const float hx = num(h.halfX), hy = num(h.halfY), high = num(h.height);
            const float lengthwise = std::max(hx, hy), across = std::min(hx, hy), front = (hx > hy ? 1.5707963f : 0.0f) + 3.1415927f;  // (the side away from its door first)
            const V3 mid{num(h.pos.x), num(h.pos.y), num(h.pos.z)};
            Trim::Kind kind = Trim::Arms;
            float span = 1.7f;  // half its own width
            switch (b.trade) {
                case sim::Trade::Range: kind = Trim::Targets, span = 1.7f; break;
                case sim::Trade::Stables: kind = Trim::Tack, span = 2.45f; break;
                case sim::Trade::Smithy: kind = Trim::Forge, span = 1.85f; break;
                case sim::Trade::Workshop: kind = Trim::Wheels, span = 2.1f; break;
                default: break;
            }
            const auto wall = [&](float yaw, float far) { return mid + V3{std::cos(yaw), std::sin(yaw), 0} * far; };
            const float fit = std::min(1.25f, lengthwise * 0.92f / span), tall = std::min(1.0f, high * 0.86f / 2.9f);
            put(kind, wall(front, across), front, stands(0), fit, tall);
            // Its first step dresses the gables (a smithy's with the arms it makes); its second hangs the lord's cloth by its door.
            const bool arms = b.trade == sim::Trade::Smithy;
            for (float s : {-1.5707963f, 1.5707963f}) put(arms ? Trim::Arms : kind, wall(front + s, lengthwise), front + s, stands(1), std::min(1.1f, across * 0.92f / (arms ? 1.7f : span)), tall);
            const float door = front + 3.1415927f;
            for (float s : {-0.72f, 0.72f}) put(Trim::Banner, wall(door, across) + V3{-std::sin(door), std::cos(door), 0} * (lengthwise * s) + V3{0, 0, high * 0.86f}, door, stands(2), 0.5f, high * 0.62f);
            if (b.trade == sim::Trade::Smithy && b.made) {
                const V3 off = hx > hy ? V3{-0.47f * hx, 0.34f * hy, 0} : V3{0.34f * hx, 0.47f * hy, 0};  // (meshes::house: its chimney)
                cv.forges.push_back(mid + off + V3{0, 0, high * 1.95f}), cv.forgeCity.push_back(static_cast<int32_t>(i));
            }
        }
    }
    const V3 o = app->battle->origin(), eye = app->camera.target();
    std::vector<Trim> shown;
    uint64_t sum = 1469598103934665603ull;
    const auto mix = [&sum](float v) {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        sum = (sum ^ bits) * 1099511628211ull;
    };
    for (const auto& town : cv.trims)
        for (Trim t : town) {
            t.at = t.at - V3{o.x, o.y, 0};
            for (float v : {t.at.x, t.at.y, t.at.z, t.yaw, t.wide, t.tall, t.up, t.tint.x, t.tint.y, t.tint.z, static_cast<float>(t.kind)}) mix(v);
            shown.push_back(t);
        }
    if (sum != cv.trimsShown) cv.trimsShown = sum, app->renderer.setTrims(shown);
    // The smithies' chimneys smoke.
    cv.forgeWait += dt;
    if (cv.forgeWait < 0.28f) return;
    cv.forgeWait = 0;
    for (const V3& f : cv.forges) {
        const V3 at = f - V3{o.x, o.y, 0};
        if (std::hypot(at.x - eye.x, at.y - eye.y) < 260.0f) app->battle->smoke(at, {0.35f, 0.15f, 1.5f}, 3.4f, 0.5f);
    }
}

// The flags on poles, every frame: on the conquest map the banners rising
// over towns being taken (the old colours coming down as the new go up) and
// the outposts' flags, with the towns' tower banners and the land in their
// holders' colours; in a siege, the capture point's pole.
void placeFlags(float dt) {
    using C = illyria::sim::Conquest;
    std::vector<Renderer::Flag> flags;
    // One flag to a pole: the old holder's comes down, then the new one's goes up (flag_poles.h). Presentation
    // only, on the frame's real time; the sim's state is untouched.
    enum : uint64_t { kModePole = 1ull << 32, kCityPole = 2ull << 32, kOutpostPole = 3ull << 32, kSiegePole = 4ull << 32, kPortPole = 5ull << 32, kLandPole = 6ull << 32 };
    const auto put = [&](uint64_t key, Renderer::Flag f) {
        const PoleShown s = app->poles.advance(key, dt, {f.colour, f.raised});
        f.colour = s.colour;
        f.raised = s.raised;
        if (s.visible()) flags.push_back(f);
    };
    const V3 o = app->battle->origin();
    if (app->camp.on) {
        App::ConquestView& cv = app->camp;
        const C& c = *cv.c;
        std::vector<uint8_t> owners = knownOwners(c, c.localSide());  // (as the viewer knows them)
#ifdef ILLYRIA_DEV_HOOKS
        devOwners(owners, c);
#endif
        // A town whose banner is going up has its tall pole on the keep: the keep's own small banner stands
        // aside meanwhile, so the pole carries one flag (the moment it is done, the keep's flies the new colours).
        std::vector<uint8_t> flying(c.cities().size(), 0);
        for (size_t i = 0; i < flying.size(); ++i)
            flying[i] = c.cities()[i].banner != C::kNeutral && c.seesCity(c.localSide(), static_cast<int32_t>(i));
        if (owners != cv.owners || flying != cv.keepsBare) {
            cv.owners = owners;
            cv.keepsBare = flying;
            app->renderer.setCityColours(townLooks(owners), flying);
        }
        townTrims(app, dt);
        std::vector<illyria::game::Renderer::Frost> frost;
        for (size_t i = 0; i < c.cities().size(); ++i) {
            const C::CityState& cs = c.cities()[i];
            const illyria::sim::Continent::City& town = c.continent().cities()[i];
            const float reach = static_cast<float>(town.radius.toDouble()) * 1.25f + 10.0f;
            const float broken = cs.frozen ? 0.0f : cs.thawed == 0 ? 1e9f : illyria::game::thawReach(c.tick() - cs.thawed);
            if (broken < reach * 1.5f + 60.0f) frost.push_back({static_cast<float>(town.pos.x.toDouble()) - o.x, static_cast<float>(town.pos.y.toDouble()) - o.y, reach, broken});
        }
#ifdef ILLYRIA_DEV_HOOKS
        if (std::getenv("ILLYRIA_NO_FROST")) frost.clear();  // test hook: what the frost costs to draw
#endif
        app->renderer.setFrost(frost, app->camera.target());
        const int64_t reckoned = c.tick() / C::kTerritoryTicks;
        if (reckoned != cv.territoryTick) {
            cv.territoryTick = reckoned;
            std::vector<uint8_t> rgba(c.hexes().size() * 4, 0);
            for (size_t k = 0; k < c.hexes().size(); ++k) {
                const C::Hex& h = c.hexes()[k];
                if (h.owner >= C::kNeutral) continue;
                const V3 col = factionColor(h.owner);
                rgba[k * 4] = static_cast<uint8_t>(col.x * 255);
                rgba[k * 4 + 1] = static_cast<uint8_t>(col.y * 255);
                rgba[k * 4 + 2] = static_cast<uint8_t>(col.z * 255);
                rgba[k * 4 + 3] = static_cast<uint8_t>(90 + 165 * h.claim / C::kClaimFull);  // firmer, stronger
            }
            app->renderer.setTerritory(rgba, C::kHexCols, C::kHexRows, 1.0f);
        }
        // Larger than life from high up, so they read on a phone.
        const float s = std::clamp(app->camera.distance() / 867.0f, 0.4f, 3.0f);
        for (size_t i = 0; i < c.cities().size(); ++i) {
            const C::CityState& cs = c.cities()[i];
            if (!flying[i]) continue;  // (no banner going up, or over a town the viewer cannot see)
            const illyria::sim::Continent::Castle& k = c.continent().cities()[i].castle;
            V3 base = toV3(k.keep) - V3{o.x, o.y, 0};
            base.z = app->battle->heightAt(base.x, base.y) + static_cast<float>(k.keepHeight.toDouble());
            const float p = static_cast<float>(cs.bannerProgress) / C::kBannerFull;
            const PoleTarget t = contestedPole(bannerColor(c.knownOwner(c.localSide(), static_cast<int32_t>(i))), bannerColor(cs.banner), p);
            put(kCityPole + i, {base, 70 * s, t.level, 26 * s, t.colour});
        }
        for (const C::Outpost& op : c.outposts()) {
            V3 base{C::centre(op.cx) - o.x, C::centre(op.cy) - o.y, 0};
            // The flag stands on the dry bank at the bridge's head, beside the road, not mid-river on the cell's middle (the
            // conquest's own position of the outpost is the cell's).
            const illyria::sim::Continent::Crossing* span = nullptr;
            float nearest = 1e9f;
            for (const illyria::sim::Continent::Crossing& k : app->battle->continent().crossings()) {
                if (k.name != op.name) continue;
                const float d = std::hypot(static_cast<float>(k.pos.x.toDouble()) - (base.x + o.x), static_cast<float>(k.pos.y.toDouble()) - (base.y + o.y));
                if (d < nearest) nearest = d, span = &k;
            }
            if (span && span->bridged()) {
                const illyria::sim::Vec3 head = span->bridgehead();
                base.x = static_cast<float>(head.x.toDouble()) - o.x;
                base.y = static_cast<float>(head.y.toDouble()) - o.y;
            } else if (span) {
                // A ford: the nearest dry ground on a ring round it (not mid-stream).
                const illyria::sim::Continent& cont = app->battle->continent();
                bool placed = false;
                for (int radius = 6; radius <= 90 && !placed; radius += 6) {
                    for (int k = 0; k < 16 && !placed; ++k) {
                        const float a = 6.2831853f * static_cast<float>(k) / 16.0f;
                        const illyria::sim::Vec3 q = span->pos + illyria::sim::Vec3{illyria::sim::Fixed::fromRatio(static_cast<int64_t>(std::cos(a) * radius * 100), 100),
                                                                                       illyria::sim::Fixed::fromRatio(static_cast<int64_t>(std::sin(a) * radius * 100), 100), illyria::sim::Fixed::zero()};
                        const illyria::sim::Ground g = cont.groundAt(q.x, q.y);
                        if (g == illyria::sim::Ground::Plains || g == illyria::sim::Ground::Road || g == illyria::sim::Ground::Forest || g == illyria::sim::Ground::Sand) {
                            base.x = static_cast<float>(q.x.toDouble()) - o.x;
                            base.y = static_cast<float>(q.y.toDouble()) - o.y;
                            placed = true;
                        }
                    }
                }
            }
            base.z = app->battle->heightAt(base.x, base.y);
            const C::Hex& h = c.hexes()[static_cast<size_t>(op.hex)];
            put(kOutpostPole + static_cast<uint64_t>(&op - c.outposts().data()), {base, 40 * s, 1.0f, 16 * s, bannerColor(h.owner)});
        }
        // Banners raised on the open land: a man's pole close to, larger than life from high up; the cloth climbs as the men work.
        for (const C::LandBanner& b : c.landBanners()) {
            const float wx = static_cast<float>(b.x) / 1000.0f, wy = static_cast<float>(b.y) / 1000.0f;
            if (!c.canSee(c.localSide(), b.owner, wx, wy)) continue;
            V3 base{wx - o.x, wy - o.y, 0};
            base.z = app->battle->heightAt(base.x, base.y);
            const float tall = std::max(8.0f, 40 * s * (s > 0.41f ? 1.0f : 0.0f));
            // The hole dug, the pole drawn up into it, the banner hauled up that, and shaken out at the top.
            const float done = app->landPole(b.id, b.up, dt), dug = App::kPoleDug, up = App::kPoleUp;
            Renderer::Flag f{base, tall, std::clamp((done - up) / (0.94f - up), 0.0f, 1.0f), tall * 0.4f, bannerColor(b.owner)};
            f.girth = tall < 8.5f ? 0.55f : 1.0f;
            f.mound = std::clamp(done / dug, 0.0f, 1.0f);
            f.lean = app->poleLean(base, done), f.leanTo = 3.1415927f;
            f.fly = done < up ? 0.0f : 0.16f + 0.84f * std::clamp((done - 0.9f) / 0.1f, 0.0f, 1.0f);
            flags.push_back(f);
        }
        // Whose ship lies at each port: its nation's banner by the pier's foot, a man's height or five of cloth and pole.
        for (const C::Port& p : c.ports()) {
            const float ox = static_cast<float>(p.ox) / 1000.0f, oy = static_cast<float>(p.oy) / 1000.0f;
            V3 base{static_cast<float>(p.x) / 1000.0f - o.x - ox * 1.2f - oy * 2.7f, static_cast<float>(p.y) / 1000.0f - o.y - oy * 1.2f + ox * 2.7f, 0};
            base.z = app->battle->heightAt(base.x, base.y);
            put(kPortPole + p.side, {base, 9.5f, 1.0f, 3.6f, bannerColor(p.side)});
        }
    } else {
        app->renderer.setTerritory({}, 0, 0, 0);
        walkLight();
        // (Over the Long Walk's map: the light as far as it has been brought, the land ahead in the dark.)
        if (const int lit = app->view.kind == 1 ? app->view.won : -1; lit < 0) {
            app->renderer.setFog({}, 0, 0, 0, 0, 0);
            app->view.lit = -1;
        } else if (lit != app->view.lit) {
            int cols = 0, rows = 0;
            const std::vector<uint8_t> land = illyria::game::RoadMap::light(illyria::game::roadMap(app->battle->continent()), lit, cols, rows);
            app->renderer.setFog(land, cols, rows, static_cast<float>(illyria::game::RoadMap::kCell), -o.x, -o.y);
            app->view.lit = lit;
        }
        // A match's flags: Horde's hill, capture the flag's (mode.h).
        if (const BattleMode* mode = app->battle->mode()) {
            const std::vector<ModeFlag> poles = mode->flags(*app->battle);
            for (size_t k = 0; k < poles.size(); ++k) put(kModePole + k, {poles[k].base, poles[k].height, poles[k].raised, poles[k].size, poles[k].colour});
        }
        // ... and the stakes round its field's edge.
        for (const ModeFlag& f : zoneStakes(*app->battle)) flags.push_back({f.base, f.height, f.raised, f.size, f.colour});
        const CapturePoint& cap = app->battle->capturePoint();
        if (cap.active()) {
            V3 base = toV3(cap.at());
            base.z = app->battle->heightAt(base.x, base.y);
            const float p = static_cast<float>(cap.progress()) / CapturePoint::kFull;
            // the battle's colours (factions.h: the defenders are the second seat, the player the first); a bare pole's
            // flag (the isle's) is its raiser's, as high as he has got it
            const PoleTarget t = cap.neutral() ? PoleTarget{illyria::game::factionColor(static_cast<uint8_t>(cap.attacker())), p}
                                               : contestedPole(illyria::game::factionColor(1), illyria::game::factionColor(0), p);
            put(kSiegePole, {base, 14, t.level, 3.4f, t.colour});
            // (The pole stands there whether or not a flag is on it: a bare one is what both hosts are after.)
            if (flags.empty()) flags.push_back({base, 14, 0, 0, t.colour});
            for (Renderer::Flag& f : flags) f.girth = 1.8f;
        }
        // The first battle: a gold flag where the step sends them (the isle has its pole).
        if (V3 at; gFirst && gGuide.step() != illyria::game::FirstBattle::Step::Isle && gGuide.mark(*app->battle, at)) {
            at.z = app->battle->heightAt(at.x, at.y);
            flags.push_back({at, 11, 1, 6.0f, {0.95f, 0.70f, 0.16f}});
        }
    }
    app->poles.endFrame();
    app->renderer.setFlags(flags);
    placeDead();
    showTownPick();
    placeWild();
    placePorts();
    placeTombs(dt);
}

// The buying screens' one line for the fire option: what it gives and what it costs ("Molotovs: 1 each, +40 gold").
static std::string fireLine(illyria::sim::UnitType t, int gold) {
    return std::string(illyria::sim::fireStoreName(t)) + ": " + std::to_string(illyria::sim::fireStores(t)) + " each, +" + std::to_string(gold) + " gold";
}
// What the player asks of the conquest is an Order, stamped and applied inside the next step (Conquest::submit); the
// page never calls the conquest's own mutators. It takes effect with the next step (a paused clock holds it).
void submitOrder(illyria::sim::Conquest::Order::Kind kind, uint32_t stack = 0, int32_t a = 0, int32_t b = 0) {
    illyria::sim::Conquest::Order o;
    o.kind = kind;
    o.side = app->camp.c->localSide();
    o.stack = stack;
    o.a = a;
    o.b = b;
    app->camp.c->submit(o);
}

// A tap on a town of the player's (its ground, its marker or its name): the army standing in it is picked, as a tap on its
// banner picks it (the view stays), and the town's panel opens with it. One army there: that one; several: the one with the
// lord (a hero), if only one has a hero. False when no army can be picked (none there, or the choice is not clear): the
// caller opens the panel alone or leaves the tap to the battle.
bool pickStackIn(int town) {
    using C = illyria::sim::Conquest;
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const C::Stack* only = nullptr;
    const C::Stack* lord = nullptr;
    int standing = 0, lords = 0;
    for (const C::Stack& st : c.stacks()) {
        if (st.owner != c.localSide() || st.garrison || st.armies.empty() || c.cityAt(st.cx, st.cy) != town) continue;
        ++standing;
        only = &st;
        if (std::any_of(st.armies.begin(), st.armies.end(), [](const illyria::sim::Army& a) { return a.hero(); })) ++lords, lord = &st;
    }
    const C::Stack* pick = standing == 1 ? only : lords == 1 ? lord : nullptr;
    if (!pick) return false;
    if (app->battle->selectedStack() != pick->id) app->battle->selectStack(pick->id);
    cv.panelStack = pick->id;  // (so the panel stays: it shuts only when the selection moves to another stack)
    cv.city = town;
    return true;
}

// Sending a city's new armies (the town screen's "Send new armies to..."): the next city of ours chosen (a tap on the
// ground in it, or on its marker) receives them; anything else gives the choice up.
void sendNewArmiesTo(int town) {
    App::ConquestView& cv = app->camp;
    const int from = cv.vectorFrom;
    cv.vectorFrom = -1;
    if (from >= 0 && town >= 0) submitOrder(illyria::sim::Conquest::Order::Kind::VectorProduction, 0, from, town);
}

// The player's town at a point of the ground (the field's), or -1: a cell about it, or anywhere inside its walls.
int32_t townAt(const V3& hit) {
    using C = illyria::sim::Conquest;
    const C& c = *app->camp.c;
    const uint8_t me = c.localSide();
    const V3 o = app->battle->origin();
    const int32_t tx = std::clamp(C::cellOf(static_cast<int32_t>(hit.x + o.x)), 0, c.width() - 1);
    const int32_t ty = std::clamp(C::cellOf(static_cast<int32_t>(hit.y + o.y)), 0, c.height() - 1);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int32_t k = c.cityAt(std::clamp(tx + dx, 0, c.width() - 1), std::clamp(ty + dy, 0, c.height() - 1));
            if (k >= 0 && c.cities()[static_cast<size_t>(k)].owner == me) return k;
        }
    // (a capital's walls stand two cells out from its middle)
    for (size_t k = 0; k < c.cities().size(); ++k) {
        const illyria::sim::Continent::City& ct = c.continent().cities()[k];
        const double dx = hit.x + o.x - ct.pos.x.toDouble(), dy = hit.y + o.y - ct.pos.y.toDouble();
        if (c.cities()[k].owner == me && std::sqrt(dx * dx + dy * dy) <= ct.radius.toDouble()) return static_cast<int32_t>(k);
    }
    return -1;
}

// The house of a town under a point of the screen (pixels), or -1: the nearest to the eye of those whose walls or roof are there.
int houseUnder(int32_t town, float px, float py) {
    const illyria::sim::Region* ground = app->battle->world().region();
    if (!ground || town < 0) return -1;
    const illyria::sim::Continent::City& ct = app->camp.c->continent().cities()[static_cast<size_t>(town)];
    const V3 o = app->battle->origin();
    const auto& all = ground->obstacles();
    int best = -1;
    float near = 1e9f;
    for (size_t i = 0; i < all.size(); ++i) {
        const illyria::sim::Obstacle& h = all[i];
        if (h.kind != illyria::sim::Obstacle::Kind::House) continue;
        const float x = static_cast<float>(h.pos.x.toDouble()), y = static_cast<float>(h.pos.y.toDouble()), z = static_cast<float>(h.pos.z.toDouble());
        if (std::hypot(x + o.x - ct.pos.x.toDouble(), y + o.y - ct.pos.y.toDouble()) > ct.radius.toDouble() + 40) continue;
        const float hx = static_cast<float>(h.halfX.toDouble()), hy = static_cast<float>(h.halfY.toDouble()), tall = static_cast<float>(h.height.toDouble());
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        bool seen = true;
        for (int k = 0; k < 8 && seen; ++k) {
            float sx, sy;
            seen = app->camera.project({x + (k & 1 ? hx : -hx), y + (k & 2 ? hy : -hy), z + (k & 4 ? tall : 0)}, sx, sy);
            x0 = std::min(x0, sx), x1 = std::max(x1, sx), y0 = std::min(y0, sy), y1 = std::max(y1, sy);
        }
        if (!seen || px < x0 || px > x1 || py < y0 || py > y1) continue;
        const float d = std::hypot(px - (x0 + x1) / 2, py - (y0 + y1) / 2);
        if (d < near) near = d, best = static_cast<int>(i);
    }
    return best;
}

// The keep of a town, among the houses' numbers (App::ConquestView::house).
constexpr int kKeepPicked = 1 << 28;

// What of a town is under a point of the screen: a house (its obstacle), its keep, or -1.
int buildingUnder(int32_t town, float px, float py) {
    const illyria::sim::Region* ground = app->battle->world().region();
    if (!ground || town < 0) return -1;
    const illyria::sim::Continent::City& ct = app->camp.c->continent().cities()[static_cast<size_t>(town)];
    const V3 o = app->battle->origin();
    const float kx = static_cast<float>(ct.castle.keep.x.toDouble()) - o.x, ky = static_cast<float>(ct.castle.keep.y.toDouble()) - o.y, z = app->battle->heightAt(kx, ky);
    const float half = static_cast<float>(ct.castle.keepHalf.toDouble()), tall = static_cast<float>(ct.castle.keepHeight.toDouble());
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    bool seen = true;
    for (int k = 0; k < 8 && seen; ++k) {
        float sx, sy;
        seen = app->camera.project({kx + (k & 1 ? half : -half), ky + (k & 2 ? half : -half), z + (k & 4 ? tall : 0)}, sx, sy);
        x0 = std::min(x0, sx), x1 = std::max(x1, sx), y0 = std::min(y0, sy), y1 = std::max(y1, sy);
    }
    const int house = houseUnder(town, px, py);
    if (!seen || px < x0 || px > x1 || py < y0 || py > y1) return house;
    // (Both there: the one whose middle is nearer.)
    if (house >= 0) {
        const illyria::sim::Obstacle& h = ground->obstacles()[static_cast<size_t>(house)];
        float hx, hy;
        if (app->camera.project({static_cast<float>(h.pos.x.toDouble()), static_cast<float>(h.pos.y.toDouble()), static_cast<float>((h.pos.z + h.height / 2).toDouble())}, hx, hy) &&
            std::hypot(px - hx, py - hy) < std::hypot(px - (x0 + x1) / 2, py - (y0 + y1) / 2))
            return house;
    }
    return kKeepPicked;
}

// Which of the town's buildings that is, as the Conquest counts them (-1: the keep; -2: none of them).
int32_t pickedHouse(int32_t town, int picked) {
    if (picked == kKeepPicked) return -1;
    const auto& all = app->battle->world().region()->obstacles();
    if (picked < 0 || picked >= static_cast<int>(all.size())) return -2;
    const auto& houses = app->camp.c->continent().cities()[static_cast<size_t>(town)].castle.houses;
    const illyria::sim::Vec3 at = all[static_cast<size_t>(picked)].pos + app->battle->world().region()->origin();
    for (size_t k = 0; k < houses.size(); ++k)
        if (std::fabs((houses[k].pos.x - at.x).toDouble()) < 0.5 && std::fabs((houses[k].pos.y - at.y).toDouble()) < 0.5) return static_cast<int32_t>(k);
    return -2;
}

// What is picked or pointed at in the player's towns, for the renderer: its houses warm, the one clicked bright.
void showTownPick() {
    Renderer::TownPick p;
    if (app->camp.on) {
        App::ConquestView& cv = app->camp;
        const auto& all = app->battle->world().region()->obstacles();
        const V3 o = app->battle->origin();
        const auto town = [&](int32_t k, float strength) {
            const illyria::sim::Continent::City& ct = cv.c->continent().cities()[static_cast<size_t>(k)];
            const float r = std::max(26.0f, static_cast<float>(ct.radius.toDouble()));
            return Renderer::Glow{static_cast<float>(ct.pos.x.toDouble()) - o.x, static_cast<float>(ct.pos.y.toDouble()) - o.y, r, r, strength};
        };
        const auto house = [&](int i, float strength, int32_t city) {
            if (i == kKeepPicked) {
                const illyria::sim::Continent::Castle& k = cv.c->continent().cities()[static_cast<size_t>(city)].castle;
                const float r = static_cast<float>(k.keepHalf.toDouble()) + 1.2f;
                return Renderer::Glow{static_cast<float>(k.keep.x.toDouble()) - o.x, static_cast<float>(k.keep.y.toDouble()) - o.y, r, r, strength};
            }
            const illyria::sim::Obstacle& h = all[static_cast<size_t>(i)];
            return Renderer::Glow{static_cast<float>(h.pos.x.toDouble()), static_cast<float>(h.pos.y.toDouble()), static_cast<float>(h.halfX.toDouble()) + 0.7f, static_cast<float>(h.halfY.toDouble()) + 0.7f, strength};
        };
        if (cv.city < 0) cv.house = -1;
        if (cv.city >= 0) {
            if (cv.house < 0) p.glow[0] = town(cv.city, 0.3f);
            if (cv.house == kKeepPicked || (cv.house >= 0 && cv.house < static_cast<int>(all.size()))) p.glow[2] = house(cv.house, cv.house == kKeepPicked ? 0.35f : 0.8f, cv.city);
        }
        if (cv.overCity >= 0 && (cv.overHouse == kKeepPicked || (cv.overHouse >= 0 && cv.overHouse < static_cast<int>(all.size())))) p.glow[1] = house(cv.overHouse, cv.overHouse == kKeepPicked ? 0.2f : 0.5f, cv.overCity);
        else if (cv.overCity >= 0 && cv.overCity != cv.city) p.glow[1] = town(cv.overCity, 0.3f);
    }
    app->renderer.setTownPick(p);
}

// The town screens are the conquest's own (what a town trains, its boats, where its new armies go), and a tap that
// belongs to them is theirs: the tap that says which town new armies go to, and a tap on one of the player's towns
// with nothing selected, which opens its panel. Every other tap is the battle's (Battle::tap).
bool townTap(float px, float py) {
    using C = illyria::sim::Conquest;
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const bool holding = cv.vectorFrom < 0 && app->battle->selectionSize() > 0;  // (men selected: only a town of ours with its stack in it is the town's)
    V3 hit;
    if (!app->camera.pickGround(px, py, hit)) return cv.vectorFrom >= 0 && (cv.vectorFrom = -1, true);
    const int32_t town = townAt(hit);
    if (cv.vectorFrom >= 0) {
        sendNewArmiesTo(town);
        return true;
    }
    // Nothing of ours under the tap, but a town: its panel. (A man or a gate under it is the battle's to select or look at.)
    const Battle::Pick pick = app->battle->pickAt(app->camera, px, py, app->pixelRatio);
    if (town < 0 || (pick.kind != Battle::Pick::Kind::Ground && pick.kind != Battle::Pick::Kind::Wall && pick.kind != Battle::Pick::Kind::Obstacle && pick.kind != Battle::Pick::Kind::Work)) return false;
    // A building: what it can become, whoever is selected (they are the hands for it).
    const int house = buildingUnder(town, px, py);
    if (house >= 0 && (app->mouse || !holding)) {
        cv.city = town;
        cv.house = house;
        return true;
    }
    cv.house = -1;
    // The army standing in the town is picked with the tap (pickStackIn).
    if (pickStackIn(town)) return true;
    if (holding) return false;
    cv.city = town;
    return true;
}

// A click or tap on the battlefield: the town's, or a battle tap. A mouse's left click only selects (right clicks order).
void clickAt(float x, float y) {
    if (::app->camp.on) {
        // One of the dead: picked out to be buried (again: not), whoever is selected still selected.
        const Battle::Pick pick = ::app->battle->pickAt(::app->camera, x, y, ::app->pixelRatio);
        if (pick.kind != Battle::Pick::Kind::Own && pick.kind != Battle::Pick::Kind::Enemy && ::app->battle->orderMode() == Battle::OrderMode::Normal)
            if (const uint32_t man = bodyUnder(x, y)) {
                std::vector<uint32_t>& picked = ::app->camp.bodies;
                const bool was = bodyMarked(man), only = was && picked.size() == 1;
                if (!::app->shift) picked.clear();
                if (was && (::app->shift || only)) std::erase(picked, man);
                else picked.push_back(man);
                return;
            }
        if (!::app->shift && pick.kind == Battle::Pick::Kind::Ground) ::app->camp.bodies.clear();
    }
    if (::app->camp.on && ::app->camp.house >= 0) {  // (a click past a building's tree shuts it, and may open another's; it does nothing else)
        const int32_t town = ::app->camp.city;
        ::app->camp.city = ::app->camp.house = -1;
        if (town >= 0 && ::app->mouse && buildingUnder(town, x, y) < 0) return;
    }
    if (::app->camp.on && townTap(x, y)) return;
    if (::app->mouse) ::app->battle->selectTap(::app->camera, x, y, ::app->pixelRatio, ::app->shift);
    else ::app->battle->tap(::app->camera, x, y, ::app->pixelRatio, ::app->shift);
}

// The town's panel opens only when the player taps the town (townTap above, or its marker on the map: illyria_conquest_open_city),
// never by itself, and shuts when the selection comes to be of another stack.
void syncTownPanel() {
    App::ConquestView& cv = app->camp;
    const uint32_t stack = app->battle->selectedStack();
    if (stack == cv.panelStack) return;
    cv.panelStack = stack;
    cv.city = -1;
}

// A new conquest, or one read back from a save.
void startConquest(std::unique_ptr<illyria::sim::Conquest> conquest) {
    using C = illyria::sim::Conquest;
    App::ConquestView& cv = app->camp;
    cv.c = std::move(conquest);
    for (uint8_t side = 0; side < illyria::sim::Continent::kFactionCount; ++side) illyria::game::sideFactions()[side] = cv.c->factionOf(side);
    illyria::game::palette::bind(cv.c->factionOf(cv.c->localSide()));  // (the player's own colour, before anything is drawn in it)
    cv.c->prepareWorld();  // the island's ground for the fights, a few seconds, once (the page has said so)
    // The field is made on the island's own origin and presents the conquest's world as it presents any battle's.
    {
        const illyria::sim::Vec3 ro = cv.c->presentedWorld()->region()->origin();
        const illyria::sim::Vec3 centre{ro.x + illyria::sim::Fixed::fromInt(Battle::kTerrainCells * 2), ro.y + illyria::sim::Fixed::fromInt(Battle::kTerrainCells * 2), illyria::sim::Fixed::zero()};
        app->battle = std::make_unique<Battle>(kBattleSeed, centre, cv.continent);
        const V3 o = app->battle->origin();
        app->camera.setBounds(-o.x, -o.y, illyria::sim::Continent::kWidth - o.x, illyria::sim::Continent::kHeight - o.y);
        standCamera();
        app->renderer.reset(*app->battle);
        app->battle->borrow(cv.c.get());
        cv.c->onWorldStep([] { app->battle->beforeWorldStep(); }, [] { app->battle->afterWorldStep(); }, [] { app->battle->forgetMen(); });
    }
    cv.hard = false;
    for (const auto& side : cv.c->sides()) cv.hard |= !side.human && side.difficulty == illyria::sim::Difficulty::Hard;
    // (The battle AI plays the computer lords' men standing in the field, each as his lord plays: Battle::conquestAi.)
    {
        uint8_t computers = 0;
        for (uint8_t side = 0; side < cv.c->sides().size(); ++side) computers |= static_cast<uint8_t>(!cv.c->sides()[side].human) << side;
        cv.c->setThinker(computers, [](std::vector<illyria::sim::Command>& out) { app->battle->conquestAi(out); });
    }
    cv.fog.clear();
    cv.bodies.clear();
    cv.dug.clear();
    cv.tombs.clear();
    cv.beams.clear();
    cv.soulsHeard = cv.c->tick();
    cv.c->setFog(true);
#ifdef ILLYRIA_DEV_HOOKS
    // Test hook: a neighbour's levy to fight at once, beside the player's own band (ILLYRIA_FOE_NEAR=1), for its dead.
    if (std::getenv("ILLYRIA_FOE_NEAR"))
        for (const C::Stack& s : std::vector<C::Stack>(cv.c->stacks()))
            if (s.owner == cv.c->localSide()) {
                cv.c->raise(static_cast<uint8_t>(s.owner == 0), s.cx, s.cy, {illyria::sim::UnitType::LightInfantry});
                break;
            }
#endif
    uint32_t first = 0;  // the stack looked at to begin with (0: the first of ours)
#ifdef ILLYRIA_DEV_HOOKS
    // Test hook: a band of the player's, wounded, inside the first village, its garrison gone and a banner to go up (ILLYRIA_AT_TOWN=1).
    // (=2: its men alive on their rounds, and the band 90 m to the east; =5: the band close by; =6: and more of them, of each kind. =3: a walled town of theirs. =4: freed, and frozen yet.
    // ILLYRIA_TOWN=name: that one.)
    if (const char* how = std::getenv("ILLYRIA_AT_TOWN"))
        for (size_t i = 0; i < cv.c->cities().size(); ++i) {
            const C::CityState& town = cv.c->cities()[i];
            if (town.owner != C::kNeutral || cv.c->continent().cities()[i].walled != (*how == '3' || *how == '7')) continue;
            if (const char* named = std::getenv("ILLYRIA_TOWN"); named && cv.c->continent().cities()[i].name != named) continue;
            for (const C::Stack& s : cv.c->stacks())
                if ((*how == '1' || *how == '4' || *how == '7') && std::abs(s.cx - town.cx) < 6 && std::abs(s.cy - town.cy) < 6) const_cast<C::Stack&>(s).armies.clear();
            using T = illyria::sim::UnitType;
            first = cv.c->raise(cv.c->localSide(), town.cx + (*how == '1' || *how == '4' || *how == '7' ? 0 : *how == '5' || *how == '6' ? 1 : 90 / C::kCell), town.cy, {T::Hero, T::HeavyInfantry, T::Warrior});
            if (*how == '1') for (const auto& a : cv.c->findStack(first)->armies)
                for (const auto& m : a.men) const_cast<int32_t&>(m.hp) = 25;
            const auto& at = cv.c->continent().cities()[i];
            if (*how == '4') const_cast<C::CityState&>(cv.c->cities()[i]).owner = cv.c->localSide();  // (freed, and frozen yet: to be blessed)
            if (*how == '7') {  // (=7: a walled town of ours, thawed, and gold to build with)
                C::CityState& ours = const_cast<C::CityState&>(cv.c->cities()[i]);
                ours.owner = cv.c->localSide(), ours.frozen = false;
                if (const char* grown = std::getenv("ILLYRIA_GROWN")) {  // (its keep's branch, and every trade in its houses, all at their second step)
                    ours.buildings.clear();
                    for (int t = 1, at = -1; t < illyria::sim::kTrades; ++t, ++at) {
                        C::Building b;
                        b.house = at, b.trade = static_cast<illyria::sim::Trade>(t), b.step = 2, b.branch = t == 1 ? static_cast<uint8_t>(*grown - '0') : 1;
                        ours.buildings.push_back(b);
                        if (at >= 0) {
                            const auto& h = cv.c->continent().cities()[i].castle.houses[static_cast<size_t>(at)];
                            std::printf("house %d at %.1f %.1f, %.1f by %.1f, %.1f high\n", at, h.pos.x.toDouble(), h.pos.y.toDouble(), h.halfX.toDouble(), h.halfY.toDouble(), h.height.toDouble());
                        }
                    }
                }
                const_cast<C::Side&>(cv.c->sides()[cv.c->localSide()]).gold = 900;
            }
            std::printf("town at %.0f %.0f\n", at.pos.x.toDouble(), at.pos.y.toDouble());
            for (const C::Stack& s : cv.c->stacks())
                if (*how == '6' && s.garrison && s.cx == town.cx && s.cy == town.cy) {  // (=6: with one more of each kind, to be looked at)
                    const uint32_t more = cv.c->raise(C::kNeutral, town.cx, town.cy, {T::LightInfantry, T::HeavyInfantry, T::Archers});
                    std::printf("more of them: %u\n", more);
                    break;
                }
            for (const auto& w : at.works) std::printf("tower at %.1f %.1f\n", w.a.x.toDouble(), w.a.y.toDouble());
            if (illyria::sim::Vec3 well; cv.c->continent().wellOf(i, well)) std::printf("well at %.1f %.1f\n", well.x.toDouble(), well.y.toDouble());
            break;
        }
    // Test hook: the player's band stands before the ruin of this guardian (ILLYRIA_AT_RUIN=6), with an army to win there.
    if (const char* at = std::getenv("ILLYRIA_AT_RUIN"))
        for (const C::Place& p : cv.c->places())
            if (p.kind == C::Place::Kind::Ruin && cv.c->sites()[static_cast<size_t>(p.site)].guardian == std::atoi(at)) {
                using T = illyria::sim::UnitType;
                int32_t x, y;
                cv.c->ruinSpot(p, 0, -9000, x, y);
                first = cv.c->raise(cv.c->localSide(), x / 1000 / C::kCell, y / 1000 / C::kCell, {T::Hero, T::HeavyInfantry, T::HeavyInfantry, T::Warrior, T::Warrior, T::Warrior, T::Berserker});
                std::printf("ruin at %d %d, band by %d %d\n", p.x / 1000, p.y / 1000, x / 1000, y / 1000);
                break;
            }
#endif
    cv.owners.clear();
    cv.territoryTick = -1;
    cv.vectorFrom = -1;
    cv.acc = 0;
    app->title = false;
    cv.on = true;
    cv.paused = false;
    cv.speed = 1;
    cv.city = -1;
    cv.panelStack = 0;
    app->renderer.setShowUnits(true);
    cv.heading.clear();
    placePiers();
    presentConquest(0);
    // Close over your army, the army selected.
    for (const C::Stack& s : cv.c->stacks()) {
        if (s.owner != cv.c->localSide() || (first && s.id != first)) continue;
        app->battle->selectStack(s.id);
        const V3 p = stackPosition(*cv.c, s);
        // Looking from the courtyard to the keep (the men in front of it, not hidden behind it) when it stands in a town, else north.
        float yaw = kNorthUp;
        if (const int town = cv.c->cityAt(s.cx, s.cy); town >= 0) {
            const V3 keep = toV3(cv.c->continent().cities()[static_cast<size_t>(town)].castle.keep) - V3{app->battle->origin().x, app->battle->origin().y, 0};
            yaw = std::atan2(keep.y - p.y, keep.x - p.x);
        }
        app->introStartMs = -1;
        app->camera.lookAt(p.x + std::cos(yaw) * 3, p.y + std::sin(yaw) * 3, kStartView);
        app->camera.rotate(yaw - app->camera.yaw());
        break;
    }
}

// The landing (landing.h), at the start of a new war: the band's ship comes in, its lord speaks, they go ashore. The view the
// war has just been given is where it ends.
void beginLanding() {
    using C = illyria::sim::Conquest;
    C& c = *app->camp.c;
    const auto& ports = c.ports();
    const auto port = std::find_if(ports.begin(), ports.end(), [&](const C::Port& p) { return p.side == c.localSide(); });
    if (port == ports.end()) return;
    const illyria::sim::Region& land = *c.presentedWorld()->region();
    const V3 o = app->battle->origin();
    const illyria::sim::Deck d = C::pierOf(*port, land);
    illyria::game::Berth b;
    b.foot = {static_cast<float>(port->x) / 1000.0f - o.x, static_cast<float>(port->y) / 1000.0f - o.y, static_cast<float>(d.centre.z.toDouble())};
    b.yaw = std::atan2(static_cast<float>(port->oy), static_cast<float>(port->ox));
    b.length = static_cast<float>(port->length);
    const illyria::sim::Fixed sea = land.waterSurfaceAt(d.centre.x + d.dir.x * d.halfSpan, d.centre.y + d.dir.y * d.halfSpan);
    b.water = sea.raw == illyria::sim::Region::kDryRaw ? b.foot.z - 1.0f : static_cast<float>(sea.toDouble());
    b.left = port->left;
    std::vector<illyria::game::Landing::Man> men;
    const auto& units = app->battle->world().units();
    for (size_t i = 0; i < units.size(); ++i) {
        const illyria::sim::Unit& u = units[i];
        if (!u.alive() || !u.present() || u.owner != c.localSide()) continue;
        men.push_back({u.id, u.stats.type == static_cast<int>(illyria::sim::UnitType::Hero), static_cast<float>(u.stats.radius.toDouble()), app->battle->unitPosition(i), app->battle->unitYaw(i)});
    }
    if (std::none_of(men.begin(), men.end(), [](const auto& m) { return m.lord; })) return;
    std::string village = "The nearest village", way = "inland";
    if (port->village >= 0) {
        const C::CityState& v = c.cities()[static_cast<size_t>(port->village)];
        village = c.continent().cities()[static_cast<size_t>(port->village)].name, way = port->way(v.cx, v.cy);
    }
    Camera last = app->camera;
    app->landingPort = static_cast<size_t>(port - ports.begin());
    app->landing = std::make_unique<illyria::game::Landing>(b, std::move(men), c.factionOf(c.localSide()), village, way,
                                                            illyria::game::Landing::Shot{last.target(), last.distance(), last.yaw(), last.pitch()});
    app->battle->clearSelection();
}

void endLanding() {
    if (!app->landing) return;
    const illyria::game::Landing::Shot last = app->landing->last();
    app->landing.reset();
    app->battle->stage({});
    app->renderer.liftFog(0);
    app->camera.lookAt(last.centre.x, last.centre.y, last.distance);
    app->camera.rotate(last.yaw - app->camera.yaw());
    for (const illyria::sim::Conquest::Stack& s : app->camp.c->stacks())
        if (s.owner == app->camp.c->localSide()) {
            app->battle->selectStack(s.id);
            break;
        }
}

void stepLanding(float dt) {
    if (!app->landing) return;
    if (!app->camp.on || app->camp.c->winner() != 0) return endLanding();
    illyria::game::Landing& l = *app->landing;
    if (!app->camp.paused) l.step(std::min(dt, 0.25f));
    if (l.over()) return endLanding();
    const float clock = static_cast<float>((static_cast<double>(app->camp.c->tick()) + std::clamp(app->camp.acc, 0.0, 1.0)) / illyria::sim::Conquest::kTicksPerSecond);
    const float phase = illyria::game::portPhase(app->landingPort);
    std::unordered_map<illyria::sim::EntityId, Battle::Staged> staged;
    const auto ground = [](float x, float y) { return app->battle->heightAt(x, y); };
    for (size_t i = 0; i < l.men().size(); ++i) {
        const illyria::game::Landing::Place p = l.place(i, clock, phase, ground);
        staged[l.men()[i].id] = {p.at, p.yaw, p.moving};
    }
    app->battle->stage(std::move(staged));
    // The water her bow throws off while she has way on.
    if (const float way = l.shipSpeed(); way > 0.6f && !app->camp.paused) {
        const illyria::game::ShipPose ship = l.ship(clock, phase);
        const V3 fore{std::cos(ship.yaw), std::sin(ship.yaw), 0}, left{-fore.y, fore.x, 0};
        static uint32_t dice = 1;
        const auto roll = [] { return dice = dice * 1664525u + 1013904223u, static_cast<float>(dice >> 16) / 65536.0f; };
        for (int k = 0; k < static_cast<int>(way * dt * 60 + roll()); ++k) {
            const float hand = roll() < 0.5f ? -1.0f : 1.0f, x = 7.4f - 3.0f * roll();
            V3 at = ship.point({x, hand * (0.25f + (7.4f - x) * 0.42f), 0});
            at.z = l.berth().water + 0.03f;
            app->battle->spray(at, left * (hand * way * (0.15f + 0.25f * roll())) + fore * (way * 0.4f) + V3{0, 0, 0.5f + 0.28f * way * roll()}, 0.8f, 0.04f + 0.07f * roll());
        }
    }
    const illyria::game::Landing::Shot s = l.shot(clock, phase);
    app->renderer.liftFog(l.fogLift());
    app->camera.shoot(s.centre, s.distance, s.yaw, s.pitch);
}

// `levels`: how well each lord is played, a decimal digit a faction from the lowest (0 Easy, 1 Normal, 2 Hard).
void startConquest(int levels, illyria::sim::Conquest::Setup setup, uint64_t seed = kBattleSeed) {
    App::ConquestView& cv = app->camp;
    cv.continent = app->battle->continentShared();
    cv.setup = setup;
    auto c = std::make_unique<illyria::sim::Conquest>(*cv.continent, seed, setup);
    c->setHuman(0, true);
    for (uint8_t f = 0; f < illyria::sim::Continent::kFactionCount; ++f, levels /= 10) {
        using D = illyria::sim::Difficulty;
        const uint8_t side = c->factionOf(f);  // (the swap is its own undoing)
        if (side != 0 && side < c->sides().size()) c->setDifficulty(side, levels % 10 == 0 ? D::Easy : levels % 10 == 1 ? D::Normal : D::Hard);
    }
    startConquest(std::move(c));
}

// Out of whatever is being played (a conquest, its 3D battle, a skirmish), back
// to a battlefield to show behind the title screen.
void stopPlaying() {
    if (app->view.kind) app->renderer.setShowUnits(true);
    app->view = {};
    app->camera.setCircle(0, 0, 0, 0);  // a match's field no longer holds the camera
    if (app->landing) app->landing.reset(), app->battle->stage({}), app->renderer.liftFog(0);
    App::ConquestView& cv = app->camp;
    for (uint8_t side = 0; side < illyria::sim::Continent::kFactionCount; ++side) illyria::game::sideFactions()[side] = kSkirmishSeats[side];
    if (cv.on && cv.c) cv.c->onWorldStep({}, {}, {}), cv.c->setThinker(0, {});
    if (app->battle->borrowing()) {
        app->battle->borrow(nullptr);
        newBattle();
        app->renderer.reset(*app->battle);
    }
    if (cv.on) {
        cv.on = false;
        cv.city = -1;
        cv.panelStack = 0;
        app->renderer.setTerritory({}, 0, 0, 0);
        app->renderer.setFrost({}, {});
        app->renderer.setBoats({});
        app->renderer.setPiers({});
    }
    app->renderer.setShowUnits(true);
    app->battle->voice().take();
    app->battle->sfx().take();
    set_sfx_ambience(0, 0, 0, 0, 0, 0, 0);
    app->ambienceSeen = ~0u;
}

void startTitle() {
    stopPlaying();
    app->title = true;
    app->introStartMs = -1;
    // Circle the player's army, near enough to see men and banners.
    const Battle& b = *app->battle;
    V3 sum{0, 0, 0};
    int n = 0;
    for (const Squad& q : b.squads()) {
        if (q.owner != Battle::kPlayer || b.aliveCount(q) == 0) continue;
        sum = sum + b.squadCentre(q);
        ++n;
    }
    app->titleAt = n ? sum * (1.0f / static_cast<float>(n)) : V3{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
    app->camera.lookAt(app->titleAt.x, app->titleAt.y, 95);
}

const std::vector<Place>& modePlaces();

// The land as a page of the menu shows it: the whole road of the Long Walk from the south, or a hill close by, turning slowly.
V3 menuPoint(float x, float y) {
    const V3 o = app->battle->origin();
    return {x - o.x, y - o.y, app->battle->heightAt(x - o.x, y - o.y)};
}
bool stepMenuView(double dtMs) {
    App::MenuView& v = app->view;
    if (v.kind == 0) return false;
    Camera& cam = app->camera;
    const float w = cam.width(), h = cam.height();
    if (w <= 0 || h <= 0) return false;
    float yaw = 1.5708f, pitch = 1.02f;
    V3 at;
    float distance;
    if (v.kind == 1) {
        const illyria::game::RoadMap& road = illyria::game::roadMap(app->battle->continent());
        if (v.goalW != w || v.goalH != h) {
            // As near as shows every place on it, clear of the title above and the page's strip below.
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            for (const auto& s : road.stops) x0 = std::min(x0, s.at.x), x1 = std::max(x1, s.at.x), y0 = std::min(y0, s.at.y), y1 = std::max(y1, s.at.y);
            v.goalW = w, v.goalH = h;
            for (float d = 700; d < 6000; d *= 1.05f) {
                v.goalAt = menuPoint((x0 + x1) / 2, (y0 + y1) / 2 - d * 0.03f);
                cam.shoot(v.goalAt, d, yaw, pitch);
                v.goalDistance = d;
                bool all = true;
                for (const auto& s : road.stops) {
                    float px, py;
                    all = all && cam.project(menuPoint(s.at.x, s.at.y), px, py) && px > w * 0.07f && px < w * 0.93f && py > h * 0.20f && py < h * 0.70f;
                }
                if (all) break;
            }
        }
        at = v.goalAt, distance = v.goalDistance;
    } else {
        const std::vector<Place>& places = modePlaces();
        if (v.place < 0 || v.place >= static_cast<int>(places.size())) return false;
        const illyria::sim::Vec3& p = places[static_cast<size_t>(v.place)].pos;
        at = menuPoint(static_cast<float>(p.x.toDouble()), static_cast<float>(p.y.toDouble()));
        distance = 430, pitch = 0.62f;
        yaw = (v.fresh ? 1.1f : v.yaw) + static_cast<float>(dtMs / 1000.0 * 0.03);
        // (The page stands on the left: the hill in the middle of what is left of the window.)
        const float aside = distance * 0.24f;
        at.x -= std::sin(yaw) * aside, at.y += std::cos(yaw) * aside;
    }
    // (Another hill, far over the land: straight there, not over the country between.)
    if (std::hypot(at.x - v.at.x, at.y - v.at.y) > 300) v.fresh = true;
    const float k = v.fresh ? 1.0f : 1 - std::exp(-static_cast<float>(std::min(dtMs, 100.0)) / 350.0f);
    v.at = v.at + (at - v.at) * k;
    v.distance += (distance - v.distance) * k;
    v.pitch += (pitch - v.pitch) * k;
    v.yaw = v.kind == 2 ? yaw : v.yaw + (yaw - v.yaw) * k;
    v.fresh = false;
    cam.shoot(v.at, v.distance, v.yaw, v.pitch);
    return true;
}

void stepTitle(double dtMs) {
    app->camera.rotate(static_cast<float>(dtMs / 1000.0 * 0.035));  // a full turn in three minutes
    app->camera.lookAt(app->titleAt.x, app->titleAt.y, 95);
}

// The other game modes (Horde, King of the Hill, Capture the Flag: game/src/mode_*.cpp) are
// listed and started here: otherModeAvailable says whether one is built in,
// startOtherMode starts it (stopPlaying() first) and is true when it has. See
// docs/GAME_DESIGN.md §4.6 for the contract; until a mode is built in, the
// title screen marks it "coming soon". (Capture the flag is built in but off the
// title menu: King of the Hill took its place, §4.5.2.)
bool otherModeAvailable(const std::string& id) { return id == "horde" || id == "koth" || id == "ctf" || id == "sandbox"; }


// The places a match can be fought over, read once from the continent.
const std::vector<Place>& modePlaces() {
    static std::vector<Place> places;
    if (places.empty() && app) places = battlePlaces(app->battle->continent());
    return places;
}

bool startOtherMode(const std::string& id, const std::string& options) {
    if (!otherModeAvailable(id)) return false;
    // Without a place (the title's button pressed before the setup page): the
    // first recommended one (a hill for Horde).
    std::string opts = options;
    if (opts.find("\"place\"") == std::string::npos) {
        int place = 0;
        for (size_t i = 0; i < modePlaces().size(); ++i)
            if (modePlaces()[i].recommended && (id != "horde" || modePlaces()[i].kind == Place::Kind::Hill)) {
                place = static_cast<int>(i);
                break;
            }
        const size_t brace = opts.find('{');
        const std::string rest = brace == std::string::npos ? "}" : opts.substr(brace + 1);
        opts = "{\"place\":" + std::to_string(place) + (rest.find_first_not_of(" }") == std::string::npos ? "}" : "," + rest);
    }
    const std::shared_ptr<const illyria::sim::Continent> continent = app->battle->continentShared();
    std::unique_ptr<Battle> b = makeMatch(id, opts, modePlaces(), continent);
    if (!b) {
        app->error = "That place cannot be fought over.";
        return false;
    }
    stopPlaying();
    app->introStartMs = -1;
    app->battle = std::move(b);
    const V3 o = app->battle->origin();
    app->camera.setBounds(-o.x, -o.y, illyria::sim::Continent::kWidth - o.x, illyria::sim::Continent::kHeight - o.y);
    // A match's field: the camera stays over it, and no further out than it needs to see all of it.
    if (const float r = app->battle->zoneRadius(); r > 0) {
        const V3 z = app->battle->zoneCentre();
        app->camera.setCircle(z.x, z.y, r + 30, std::max(300.0f, r * 2.6f));
    }
    standCamera();
    app->renderer.reset(*app->battle);
    app->renderer.setShowUnits(true);
    // Over the local player's army.
    V3 c{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
    for (const Squad& q : app->battle->squads())
        if (app->battle->controllable(q)) {
            c = app->battle->squadCentre(q);
            break;
        }
    if (id == "sandbox") app->camera.lookAt(c.x, c.y, 60);  // near enough to watch them move
    else frameHost(false);
    platform::modeStarted(id.c_str());
    return true;
}

// A number in a flat JSON object of options, or the fallback.
double optionNumber(const std::string& json, const char* key, double fallback) {
    const std::string k = std::string("\"") + key + "\":";
    const size_t at = json.find(k);
    if (at == std::string::npos) return fallback;
    return std::atof(json.c_str() + at + k.size());
}

// The Tactics Lab (mode_lab.h): one drill of the lab's list in a battle that waits at its first tick. {"drill":N,
// "seed":N,"side":0|1 (the side commanded; none: the drill's own),"watch":1 (both sides by the scenario's orders)}.
bool startLab(const std::string& opts) {
    illyria::game::LabOptions o;
    o.drill = static_cast<int>(optionNumber(opts, "drill", 0));
    o.seed = static_cast<uint64_t>(std::max(1.0, optionNumber(opts, "seed", 1)));
    o.side = optionNumber(opts, "watch", 0) != 0 ? illyria::game::LabOptions::kWatch : static_cast<int>(optionNumber(opts, "side", illyria::game::LabOptions::kOwn));
    std::unique_ptr<Battle> b = illyria::game::LabMode::make(o, app->battle->continentShared());
    if (!b) {
        app->error = "No such drill.";
        return false;
    }
    stopPlaying();
    app->introStartMs = -1;
    app->battle = std::move(b);
    const illyria::game::LabMode& lab = static_cast<const illyria::game::LabMode&>(*app->battle->mode());
    app->labShown = false;
    const V3 org = app->battle->origin();
    app->camera.setBounds(-org.x, -org.y, illyria::sim::Continent::kWidth - org.x, illyria::sim::Continent::kHeight - org.y);
    // The camera stays over the made ground, framed on the two set-ups from behind the side he commands.
    const V3 mid = lab.middle();
    app->camera.setCircle(Battle::kWorldSize / 2, Battle::kWorldSize / 2, 190, 420);
    standCamera();
    app->renderer.reset(*app->battle);
    app->renderer.setShowUnits(true);
    // From behind the side he commands, turned up to half a right angle if that brings the view nearer, and as near as
    // both set-ups allow: every man of them inside the band of the screen the set-up card (over the top) and the cards
    // (along the foot) leave clear, the view's centre slid along the line between them to put them in its middle.
    const float behind = -app->camera.yaw() + (lab.view() == 1 ? 3.14159265f : 0.0f);
    std::vector<V3> men;
    for (const illyria::sim::Unit& u : app->battle->world().units())
        if (u.alive()) men.push_back(toV3(u.pos));
    const float fwd = lab.view() == 1 ? -1.0f : 1.0f, span = lab.span();
    float bestD = std::clamp(span * 1.2f + 22.0f, 40.0f, 180.0f), bestK = 0.12f, bestTurn = 0;
    const float vw = app->camera.width(), vh = app->camera.height();
    const auto holds = [&](float k, float d) {
        app->camera.lookAt(mid.x + fwd * k * span, mid.y, d);
        for (const V3& p : men) {
            float px, py;
            if (!app->camera.project(p, px, py) || px < vw * 0.06f || px > vw * 0.94f || py < vh * 0.27f || py > vh * 0.83f) return false;
        }
        return true;
    };
    if (!men.empty() && vw > 1 && vh > 1) {
        const float yaw0 = app->camera.yaw();
        for (const float turn : {0.0f, 0.4f, -0.4f, 0.785f, -0.785f}) {
            app->camera.rotate(yaw0 + behind + turn - app->camera.yaw());
            float k = 0, d = 0;
            for (float dd = 20.0f; dd <= 180.0f && d == 0; dd *= 1.04f)
                for (float kk = -0.3f; kk <= 0.31f && d == 0; kk += 0.05f)
                    if (holds(kk, dd)) d = dd, k = kk;
            // (Straight behind him unless a turn brings the view a good deal nearer.)
            if (d > 0 && d < bestD * (turn == 0.0f ? 1.0f : 0.85f)) bestD = d, bestK = k, bestTurn = turn;
        }
        app->camera.rotate(yaw0 + behind + bestTurn - app->camera.yaw());
    } else {
        app->camera.rotate(behind);
    }
    app->camera.lookAt(mid.x + fwd * bestK * span, mid.y, bestD);
    platform::modeStarted("lab");
    return true;
}

// A drill is over: a glide to the men still standing, near enough to see them, in the part of the screen above the result
// card (at its foot: Hud::drawLabPlay). Once: after it the view is the player's.
void labEnded() {
    const auto* lab = app->battle && app->battle->mode() != nullptr && std::string(app->battle->mode()->id()) == "lab" ? static_cast<const illyria::game::LabMode*>(app->battle->mode()) : nullptr;
    if (lab == nullptr || app->labShown || !lab->finished()) return;
    app->labShown = true;
    std::vector<V3> men;
    for (const illyria::sim::Unit& u : app->battle->world().units())
        if (u.alive() && !u.routed) men.push_back(toV3(u.pos));
    if (men.empty() || app->camera.height() <= 1) return;
    V3 lo = men[0], hi = men[0];
    for (const V3& p : men) lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), 0}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), 0};
    const V3 mid{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, 0}, was = app->camera.target(), eye = app->camera.eye();
    const V3 fwd = V3{was.x - eye.x, was.y - eye.y, 0}.normalized();
    const float from = app->camera.distance(), vw = app->camera.width(), vh = app->camera.height();
    V3 to = mid;
    float dist = from;
    bool found = false;
    for (float d = 24; d <= 180 && !found; d *= 1.06f)
        for (float back = 0; back <= 0.51f && !found; back += 0.05f) {  // (the view's centre short of them: they stand higher on the screen)
            const V3 at = mid - fwd * (back * d);
            app->camera.lookAt(at.x, at.y, d);
            found = true;
            for (const V3& p : men) {
                float px, py;
                if (!app->camera.project(p, px, py) || px < vw * 0.08f || px > vw * 0.84f || py < vh * 0.12f || py > vh * 0.5f) found = false;
            }
            if (found) to = at, dist = d;
        }
    app->camera.lookAt(was.x, was.y, from);
    glideTo(to);
    app->introToDist = dist;
}

// The soldiers are heard from the view centre, the camera's right to the right: before the world steps (the sounds
// are made in the steps), for a skirmish and a conquest alike.
void listenFromCamera() {
    const V3 eye = app->camera.eye(), at = app->camera.target();
    const V3 fwd = V3{at.x - eye.x, at.y - eye.y, 0}.normalized();
    app->battle->voice().setListener(at, V3{fwd.y, -fwd.x, 0}, app->camera.distance());
    app->battle->sfx().setListener(at, V3{fwd.y, -fwd.x, 0}, app->camera.distance());
}

// What the battle made during the steps: its shouts and its sounds, to the page.
void playCues() {
    for (const VoiceCue& c : app->battle->voice().take())
        play_voice_cue(voiceSetName(c.set), situationName(c.situation), c.enemy, c.pan, c.gain, c.priority, static_cast<int>(c.speaker), static_cast<int>(c.tick));
    for (const SfxCue& c : app->battle->sfx().take())
        play_sfx_cue(soundName(c.sound), c.gain, c.pan, c.distance, c.delay, c.doppler, c.priority, c.count, static_cast<int>(c.tick));
}

// The eye in the water, once a frame, for the picture and the sound alike (underwater.h). The camera is not the simulation's:
// nothing here is read by it.
void updateUnderwater(float dt) {
    Underwater u;
    if (app->battle && !app->title) {
        const V3 o = app->battle->origin();
        const illyria::sim::Continent& c = app->battle->continent();
        u = underwaterAt(app->camera.eye(), [&](float x, float y) { return continentWater(c, o.x, o.y, x, y); });
    }
    app->under = u;
    app->renderer.setUnderwater(u.blend, u.depth, u.murk, u.surface);
    const bool was = app->underLatch.in(), now = app->underLatch.update(u.below);
    app->underSound = glideUnderwaterSound(app->underSound, now, u.depth, dt);
    const UnderwaterSound e = effectiveUnderwaterSound(app->underSound);
    platform::sfxUnderwater(e.cutoffHz, e.gain, e.wobble, e.ambience);
    if (now != was) platform::sfxUnderwaterCue(now);
    ambienceScale = e.surfaceScale;
    if (std::abs(ambienceScale - ambienceScaleSent) > 0.02f || (ambienceScale == 1 && ambienceScaleSent != 1)) sendAmbience();
}

// False when this frame drew nothing (the title screen draws every other).
bool frame() {
    const double now = platform::nowMs();
    // The blows sound on the frame that shows them: the attack clips' lengths, as the models loaded so far give them.
    if (app->battle && app->frameCount % 60 == 0)
        for (int t = 0; t < illyria::sim::kUnitTypeCount; ++t) app->battle->sfx().setBlowSeconds(t, app->renderer.blowSeconds(t));
    double dtMs = app->lastMs > 0 ? now - app->lastMs : 16.7;
    app->lastMs = now;
    // Smoothed by time, not by frames: at two frames a second a per-frame average takes a minute to say so.
    const double blend = smoothing(dtMs);
    app->frameMs += (std::min(dtMs, 5000.0) - app->frameMs) * blend;
    app->fps = 1000.0 / std::max(app->frameMs, 1.0);
    double simMs = 0;
    int ticks = 0;
    adaptResolution(now);
    ++app->frameCount;
    if (app->waitingTill > 0) {
        if (now > app->waitingTill || app->renderer.awaitModels(*app->battle) == 0) app->waitingTill = 0;
        else dtMs = 0;
    }
    if (app->title) {
        // Behind the menu: half the frames, and no sharper than a pixel a point.
        if (app->view.kind == 0) stepTitle(dtMs);
        if (app->frameCount % 2) return false;
    }
    resizeCanvas();
    stepMenuView(dtMs * (app->title ? 2 : 1));
    labEnded();
    stepIntro(now);
    if (gFirst && !app->battle->over() && app->introStartMs < 0 && gGuide.update(*app->battle)) {
        V3 at;
        float x = 0, y = 0;
        if (gGuide.mark(*app->battle, at)) {
            at.z = app->battle->heightAt(at.x, at.y);
            const float w = app->camera.width(), h = app->camera.height();
            if (!app->camera.project(at, x, y) || x < w * 0.1f || x > w * 0.9f || y < h * 0.22f || y > h * 0.75f) glideTo(at);
        }
    }
    app->gestures->update(now);
    if (app->battle) app->battle->takeIn();
    {
        // The eye is kept out of whoever stands (or walks) where it is.
        std::vector<Camera::Body> bodies;
        if (app->battle && app->camera.distance() < 80) {
            const V3 eye = app->camera.eye();
            const auto& units = app->battle->world().units();
            for (size_t i = 0; i < units.size(); ++i) {
                if (!units[i].alive()) continue;
                const V3 p = app->battle->unitPosition(i);
                if (std::fabs(p.x - eye.x) > 8 || std::fabs(p.y - eye.y) > 8) continue;
                bodies.push_back({p, static_cast<float>(units[i].stats.radius.toDouble()), static_cast<float>(units[i].stats.height.toDouble())});
            }
        }
        app->camera.keepClear(bodies, static_cast<float>(std::min(dtMs, 100.0) / 1000));
    }
    if (app->camp.on) {
        // The battle's thirty ticks a second, times the speed (8x: 240 a second).
        App::ConquestView& cv = app->camp;
        listenFromCamera();
        app->battle->flushOrders();  // (what was ordered since the last frame: the clock, paused or not, applies it with its next step)
        app->battle->sfx().setSpeed(static_cast<float>(cv.speed));
        if (!cv.paused && cv.c->winner() == 0) {
            cv.acc += dtMs / 1000.0 * illyria::sim::Conquest::kTicksPerSecond * cv.speed;
            // As many ticks as the clock owes, within a share of the frame: a big fight on may not keep up, and
            // then the game runs slower than the clock (docs/ONE_WORLD.md, the fast-forward limit, step 4).
            const double began = platform::nowMs();
            for (int k = 0; k < 40 && cv.acc >= 1 && platform::nowMs() - began < kSimBudgetMs; ++k, cv.acc -= 1, ++ticks) cv.c->step();
            cv.acc = std::min(cv.acc, 1.0);
            simMs = platform::nowMs() - began;
        }
        stepLanding(static_cast<float>(dtMs / 1000.0));
        placeBoats();
        presentConquest(static_cast<float>(dtMs / 1000.0));
        syncTownPanel();
        // The Conquest sounds as a battle does, from its own camera heights (sfx.h hear): the land's air, the far fight's
        // rumble and the columns' tramp, and its own events: dawn, a town taken or lost, a squad trained, a lord fallen,
        // the war won or lost.
        {
            using C = illyria::sim::Conquest;
            const C& c = *cv.c;
            ConquestPulse p;
            p.day = (c.tick() + static_cast<uint32_t>(C::kSunTicks - C::kDawnAt)) / static_cast<uint32_t>(C::kSunTicks);  // (the dawn told is the sun's)
            p.side = c.localSide();
            p.winner = c.winner() == 0 ? 0 : c.winner() - 1 == static_cast<int32_t>(p.side) || c.winner() == static_cast<int32_t>(p.side) + 1 ? 1 : 2;
            for (const C::CityState& cs : c.cities()) p.cityOwner.push_back(cs.owner);
            for (const C::Stack& s : c.stacks()) {
                if (s.owner != p.side) continue;
                for (const illyria::sim::Army& a : s.armies) {
                    if (a.soldiers <= 0) continue;
                    ++p.squads;
                    p.lords += a.hero();
                }
            }
            app->battle->sfx().conquest(p);
        }
        playCues();
        playSounds(app->battle->sfx(), app->ambienceSeen);
        pauseSounds(cv.paused);
    } else if (!app->title) {
        listenFromCamera();
        app->battle->sfx().setRain(app->rain);
        const uint32_t tick0 = app->battle->world().tick();
        const double began = platform::nowMs();
        app->battle->advance(dtMs / 1000.0, kSimBudgetMs);
        simMs = platform::nowMs() - began;
        ticks = static_cast<int>(app->battle->world().tick() - tick0);
        settleMarch();
        playCues();
        playSounds(app->battle->sfx(), app->ambienceSeen);
        pauseSounds(app->battle->paused() && !app->battle->stopped());
    }
    app->simMs += (simMs - app->simMs) * blend;
    app->ticksPerFrame += (ticks - app->ticksPerFrame) * blend;
    placeFlags(static_cast<float>(dtMs / 1000.0));
    updateUnderwater(static_cast<float>(dtMs / 1000.0));
    const double drawStart = platform::nowMs();
    app->renderer.setScreenFramebuffer(platform::screenFramebuffer());
#ifdef ILLYRIA_DEV_HOOKS
    app->renderer.draw(*app->battle, app->camera, now / 1000.0 + shaderTimeSkew);
#else
    app->renderer.draw(*app->battle, app->camera, now / 1000.0);
#endif
    app->drawMs += (platform::nowMs() - drawStart - app->drawMs) * blend;
    return true;
}

}  // namespace

extern "C" {

ILLYRIA_API const char* illyria_version() { return ILLYRIA_VERSION; }
// The version as a player sees it: "v0.1.42", or "dev build" for a build not given one (CMake's default ends "-dev";
// the deploy workflow passes VERSION and its run number).
ILLYRIA_API const char* illyria_version_label() {
    static const std::string label = [] {
        const std::string v = ILLYRIA_VERSION;
        return v.empty() || (v.size() >= 4 && v.compare(v.size() - 4, 4, "-dev") == 0) ? std::string("dev build") : "v" + v;
    }();
    return label.c_str();
}
// The simulation's milliseconds a tick, over the last half second (0 while nothing steps).
ILLYRIA_API double illyria_sim_ms_per_tick() { return app && app->ticksPerFrame > 0.05 ? app->simMs / app->ticksPerFrame : 0.0; }

// The frame rate and where a frame's time goes, for the title panel (battle and conquest alike).
// How many particles the battle has alive (fire, smoke, sparks...): --play's `stats`.
ILLYRIA_API int illyria_particles() { return app && app->battle ? static_cast<int>(app->battle->particles().size()) : 0; }

ILLYRIA_API const char* illyria_perf() {
    static char buf[128];
    if (!app) return "";
    // fps, then a frame's milliseconds: from one frame to the next, the simulation's (and its ticks) and the drawing's
    // own (the CPU's: a GPU, or a browser drawing in software, waits after it), and the pixels drawn a CSS pixel.
    std::snprintf(buf, sizeof buf, "%.0f fps \u00b7 frame %.0f \u00b7 sim %.1f/%.1ft \u00b7 draw %.1f ms \u00b7 %.2gx", app->fps, app->frameMs,
                  app->simMs, app->ticksPerFrame, app->drawMs, static_cast<double>(app->pixelRatio));
    return buf;
}

// The last frame's drawing, counted per kind ("name draws triangles" lines; Renderer::Part), for the desktop's --stats.
ILLYRIA_API const char* illyria_draw_counts() {
    static std::string out;
    out.clear();
    if (!app) return "";
    for (int i = 0; i < static_cast<int>(Renderer::Part::Count); ++i) {
        const auto part = static_cast<Renderer::Part>(i);
        out += std::string(Renderer::partName(part)) + " " + std::to_string(app->renderer.partCount(part).draws) + " " +
               std::to_string(app->renderer.partCount(part).triangles) + "\n";
    }
    return out.c_str();
}
// Leaves out the drawing of the kinds in the mask (a bit for each Renderer::Part), to time what each costs.
ILLYRIA_API void illyria_hide_parts(unsigned mask) {
    if (app) app->renderer.hideParts(mask);
}

// Test hook: the last `n` voice cues the battle made (JSON), with how many
// were made and held back in all.
ILLYRIA_API const char* illyria_voice_log(int n) {
    static std::string out;
    if (!app || !app->battle) return "{}";
    const Voice& v = app->battle->voice();
    out = "{\"emitted\":" + std::to_string(v.emitted()) + ",\"dropped\":" + std::to_string(v.dropped()) +
          ",\"tick\":" + std::to_string(app->battle->world().tick()) +
          ",\"cues\":" + v.logJson(static_cast<size_t>(std::max(n, 0))) + "}";
    return out.c_str();
}

// Test hook: the last `n` sound effect cues (JSON), with how many were made
// and held back, how many of each sound, and the ambience now.
ILLYRIA_API const char* illyria_sfx_log(int n) {
    static std::string out;
    if (!app || !app->battle) return "{}";
    const Sfx& s = app->battle->sfx();
    const Ambience& a = s.ambience();
    char amb[320];
    std::snprintf(amb, sizeof amb,
                  "{\"windMountain\":%.2f,\"windValley\":%.2f,\"swamp\":%.2f,\"drums\":%.2f,\"rain\":%.2f}",
                  a.windMountain, a.windValley, a.swamp, a.drums, a.rain);
    std::string counts = "{";
    for (int i = 0; i < kSoundCount; ++i) {
        const int k = s.emittedOf(static_cast<Sound>(i));
        if (k == 0) continue;
        if (counts.size() > 1) counts += ",";
        counts += "\"" + std::string(soundName(static_cast<Sound>(i))) + "\":" + std::to_string(k);
    }
    out = "{\"emitted\":" + std::to_string(s.emitted()) + ",\"dropped\":" + std::to_string(s.dropped()) +
          ",\"tick\":" + std::to_string(app->battle->world().tick()) + ",\"ambience\":" + amb + ",\"counts\":" + counts +
          "},\"cues\":" + s.logJson(static_cast<size_t>(std::max(n, 0))) + "}";
    return out.c_str();
}
// Weather hook (none is simulated yet): rain from 0 to 1, thunder above a half.
ILLYRIA_API void illyria_set_rain(float rain) {
    if (app) app->rain = std::clamp(rain, 0.0f, 1.0f);
}

// type: 0 down, 1 move, 2 up, 3 cancel. Coordinates in CSS pixels.
ILLYRIA_API void illyria_pointer(int type, int id, float x, float y, int button, double timeMs) {
    if (!app) return;
    const float s = app->pixelRatio;
    if (type == 0) settleIntro();  // any touch takes the camera
    app->gestures->pointer(static_cast<PointerEvent>(type), id, x * s, y * s, button, timeMs);
}

ILLYRIA_API void illyria_wheel(float deltaY, float x, float y) {
    if (app) app->introStartMs = -1;
    if (app) app->gestures->wheel(deltaY, x * app->pixelRatio, y * app->pixelRatio);
}
ILLYRIA_API void illyria_pinch_wheel(float deltaY, float x, float y) {
    if (app) app->introStartMs = -1;
    if (app) app->gestures->pinchWheel(deltaY, x * app->pixelRatio, y * app->pixelRatio);
}
// A trackpad (the page tells it from a mouse wheel): a two-finger swipe of
// (dx, dy) CSS pixels pans; a pinch zooms by `factor` about (x, y) and a
// twist turns by `radians`.
ILLYRIA_API void illyria_scroll(float dx, float dy, float x, float y) {
    if (!app) return;
    const float s = app->pixelRatio;
    app->introStartMs = -1;
    app->gestures->scroll(dx * s, dy * s, x * s, y * s);
}
ILLYRIA_API void illyria_pinch(float factor, float radians, float x, float y) {
    if (!app) return;
    app->introStartMs = -1;
    app->gestures->pinch(factor, radians, x * app->pixelRatio, y * app->pixelRatio);
}
// The camera keys held (desktop), each -1, 0 or 1: W A S D (the arrows)
// pan right and forward, Q E (shift + left and right) turn (1: to the left),
// R F zoom (1: in).
ILLYRIA_API void illyria_camera_keys(int right, int forward, int turn, int zoom) {
    if (!app) return;
    if (right || forward || turn || zoom) app->introStartMs = -1;
    app->gestures->setKeys(right, forward, turn, zoom);
}
// How fast those keys move it, against the usual pace (1).
ILLYRIA_API void illyria_camera_speed(float speed) {
    if (app) app->gestures->setKeySpeed(std::clamp(speed, 0.25f, 4.0f));
}
// N, or the compass: the view turns north up.
ILLYRIA_API void illyria_north_up() {
    if (!app) return;
    app->introStartMs = -1;
    app->gestures->turnTo(kNorthUp);
}
// The way the view looks, in radians anticlockwise from north (for the
// compass: north is that much clockwise of straight up the screen).
ILLYRIA_API float illyria_heading() {
    return app ? std::remainder(app->camera.yaw() - kNorthUp, 6.2831853f) : 0.0f;
}
// Test hook: where the camera looks, as JSON.
// Test hook: the eye's place in the water, as JSON (metres below the surface; negative above or on dry land), and the sound's amount.
ILLYRIA_API const char* illyria_underwater_state() {
    static char buf[160];
    if (!app) return "{}";
    const V3 e = app->camera.eye();
    std::snprintf(buf, sizeof buf, "{\"eyeZ\":%.2f,\"below\":%.2f,\"blend\":%.2f,\"murk\":%.2f,\"sound\":%.2f}", e.z, app->under.below > -1e8f ? app->under.below : -999.0f,
                  app->under.blend, app->under.murk, app->underSound.amount);
    return buf;
}
ILLYRIA_API const char* illyria_camera_state() {
    static char buf[160];
    if (!app) return "{}";
    const V3 t = app->camera.target();
    std::snprintf(buf, sizeof buf, "{\"x\":%.3f,\"y\":%.3f,\"distance\":%.3f,\"yaw\":%.5f,\"heading\":%.5f,\"turning\":%s}", t.x, t.y,
                  app->camera.distance(), app->camera.yaw(), illyria_heading(), app->gestures->turning() ? "true" : "false");
    return buf;
}

ILLYRIA_API void illyria_toggle_squad(int index) {
    if (app) app->battle->toggleSquad(index);
}
ILLYRIA_API void illyria_select_squad(int index) {
    if (app) app->battle->selectSquad(index);
}

// Commanding (game/src/battle_command.cpp). Shift held: a press starts a
// selection box at once, and a tap adds to the selection.
// The pointers that go down from now on are a mouse's (1) or a finger's or pen's (0).
ILLYRIA_API void illyria_set_mouse(int mouse) {
    if (!app) return;
    app->mouse = mouse != 0;
    app->gestures->setMouse(app->mouse);
    app->battle->setMouseScheme(app->mouse);
}
ILLYRIA_API void illyria_set_shift(int down) {
    if (!app) return;
    app->shift = down != 0;
    app->gestures->setShift(app->shift);
    if (!app->shift && app->routing) app->routing = false, app->battle->releasePlan();
}
// Ctrl (or Cmd) and Alt held: the next click is an attack on whatever is
// under it (a friend too), or a force march (battle_orders.cpp).
ILLYRIA_API void illyria_set_keys(int force, int march) {
    if (app) app->battle->setKeys(force != 0, march != 0);
}
// 0 as usual, 1 attack, 2 force march, 3 lay satchels, 4 detonate: for one order (the phone's attack button, Z, V, T, L).
ILLYRIA_API void illyria_set_order_mode(int mode) {
    if (app && (mode >= 0 && mode <= 5 || mode == 9)) app->battle->setOrderMode(static_cast<Battle::OrderMode>(mode));
}
// The order mode in hand (a key of the battle's own may have set it: T, L), so that Esc lets go of it.
ILLYRIA_API int illyria_order_mode() { return app ? static_cast<int>(app->battle->orderMode()) : 0; }
// What a click at (x, y) CSS pixels would do, for the desktop cursor (Battle::Intent).
ILLYRIA_API int illyria_hover(float x, float y) {
    if (!app) return 0;
    const float s = app->pixelRatio;
    app->battle->aimHover(app->camera, x * s, y * s, s);  // (the catapults' forecast follows the pointer)
    if (app->camp.on) {  // (the town of ours under the pointer, if a click would open it)
        App::ConquestView& cv = app->camp;
        V3 hit;
        cv.overCity = cv.overHouse = -1;
        if (app->camera.pickGround(x * s, y * s, hit)) {
            cv.overCity = townAt(hit);
            cv.overHouse = buildingUnder(cv.overCity, x * s, y * s);
            if (cv.overHouse < 0 && app->battle->selectionSize() > 0) cv.overCity = -1;
        }
    }
    return static_cast<int>(app->battle->intentAt(app->camera, x * s, y * s, s));
}
ILLYRIA_API void illyria_clear_selection() {
    if (app) app->battle->clearSelection();
}
ILLYRIA_API void illyria_select_heroes() {
    if (app) app->battle->selectHeroes();
}
// Everyone of ours in view (Ctrl/⌘ + A).
ILLYRIA_API void illyria_select_on_screen() {
    if (app) app->battle->selectInRect(app->camera, 0, 0, app->camera.width(), app->camera.height());
}
// The whole army, on screen or off it (Ctrl/⌘ + Shift + A).
ILLYRIA_API void illyria_select_all() {
    if (!app) return;
    std::vector<illyria::sim::EntityId> all;
    for (const Squad& q : app->battle->squads())
        if (app->battle->controllable(q)) all.insert(all.end(), q.members.begin(), q.members.end());
    app->battle->select(all);
}
// A formation for the selection, by Formation value; kKeepShapeId: as they stand.
ILLYRIA_API void illyria_set_formation(int f) {
    if (app && f >= 0 && f < kFormationCount) app->battle->setFormation(static_cast<Formation>(f));
    else if (app && f == kKeepShapeId) app->battle->keepShape();
}
ILLYRIA_API void illyria_scatter() {
    if (app) app->battle->scatter();
}
// Groups, by slot (the key 0-9): 0 recall, 1 assign the selection, 2 save
// the selection in the first free slot (returns it), 3 forget.
ILLYRIA_API int illyria_group(int op, int slot) {
    if (!app) return -1;
    Battle& b = *app->battle;
    switch (op) {
        case 0: return b.recallGroup(slot) ? slot : -1;
        case 1: b.assignGroup(slot); return slot;
        case 2: return b.saveGroup();
        case 3: b.clearGroup(slot); return slot;
    }
    return -1;
}
// Ungroup: forgets every group wholly selected; how many went.
// Splits the selected men into two groups: the first's number * 10 + the second's, or -1.
ILLYRIA_API int illyria_split() {
    if (!app) return -1;
    const auto [a, b] = app->battle->splitSelection();
    return a < 0 ? -1 : a * 10 + b;
}

ILLYRIA_API int illyria_ungroup() {
    return app ? app->battle->ungroupSelection() : 0;
}
// The camera to the selection (only when `onlyIfOffScreen`: when its middle is out of view).
static void focusSelection(bool onlyIfOffScreen) {
    if (!app) return;
    const std::vector<illyria::sim::EntityId> alive = app->battle->selectedAlive();
    if (alive.empty()) return;
    V3 c;
    for (illyria::sim::EntityId id : alive) c += app->battle->unitPosition(id - 1);
    c = c * (1.0f / static_cast<float>(alive.size()));
    if (onlyIfOffScreen) {
        float px, py;
        if (app->camera.project(c, px, py) && px >= 0 && py >= 0 && px <= app->camera.width() && py <= app->camera.height()) return;
    }
    app->introStartMs = -1;
    app->camera.lookAt(c.x, c.y, std::min(app->camera.distance(), 160.0f));
}
ILLYRIA_API void illyria_focus_selection() {
    focusSelection(false);
}
// Tab (dir 1) and Shift+Tab (-1): the next or previous group of units (Battle::cycleGroup), and the camera to it if it is off
// screen. 1 when the selection moved.
ILLYRIA_API int illyria_cycle_group(int dir) {
    if (!app || !app->battle->cycleGroup(dir)) return 0;
    focusSelection(true);
    return 1;
}
// Every formation's shape for the picker's glyphs, in picker order, then as
// they stand (any shape: a face drawn in men): [{"id","name","purpose","slots":[[x,y],...]}]. `purpose`: what it is for,
// in six words or fewer (formationPurpose), for the picker to show as it is.
ILLYRIA_API const char* illyria_formations() {
    static std::string out;
    out = "[";
    char buf[192];
    for (int k = 0; k < kPickerCount; ++k) {
        const Formation f = kPickerOrder[k];
        std::snprintf(buf, sizeof buf, "%s{\"id\":%d,\"name\":\"%s\",\"purpose\":\"%s\",\"slots\":[", k ? "," : "", static_cast<int>(f), formationName(f),
                      formationPurpose(f));
        out += buf;
        const std::vector<FormationSlot> slots = formationLayout(f, 9, 1.0f);
        for (size_t i = 0; i < slots.size(); ++i) {
            std::snprintf(buf, sizeof buf, "%s[%.2f,%.2f]", i ? "," : "", slots[i].pos.x, slots[i].pos.y);
            out += buf;
        }
        out += "]}";
    }
    std::snprintf(buf, sizeof buf, ",{\"id\":%d,\"name\":\"%s\",\"slots\":", kKeepShapeId, kKeepShapeName);
    out += buf;
    out += "[[-1,1.4],[1,1.4],[0,0.4],[-2,-0.2],[-1.3,-1.1],[-0.45,-1.5],[0.45,-1.5],[1.3,-1.1],[2,-0.2]]}]";
    return out.c_str();
}
// The selection box being drawn, in CSS pixels: "x0 y0 x1 y1", or "" when none.
ILLYRIA_API const char* illyria_drag_box() {
    static char buf[96];
    buf[0] = 0;
    if (!app) return buf;
    const Battle::Drag& d = app->battle->drag();
    if (d.mode != Battle::Drag::Mode::Box) return buf;
    const float s = app->pixelRatio;
    std::snprintf(buf, sizeof buf, "%.0f %.0f %.0f %.0f", d.x0 / s, d.y0 / s, d.x1 / s, d.y1 / s);
    return buf;
}
// Test hooks for screenshots: a press held and dragged but not let go. From
// the squad's centre (dx, dy) metres to the destination, then (fx, fy) metres
// on for the facing line; or a selection box in CSS pixels.
ILLYRIA_API void illyria_test_press_facing(int squad, float dx, float dy, float fx, float fy, float distance) {
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return;
    Battle& b = *app->battle;
    b.selectSquad(squad);
    const V3 c = b.squadCentre(b.squads()[static_cast<size_t>(squad)], false);
    V3 at{c.x + dx, c.y + dy, 0}, tip{c.x + dx + fx, c.y + dy + fy, 0};
    at.z = b.heightAt(at.x, at.y);
    tip.z = b.heightAt(tip.x, tip.y);
    app->introStartMs = -1;
    app->camera.lookAt((c.x + at.x) / 2, (c.y + at.y) / 2, distance);
    float px, py, qx, qy;
    if (!app->camera.project(at, px, py) || !app->camera.project(tip, qx, qy)) return;
    b.pressBegin(app->camera, px, py, app->pixelRatio, false);
    b.pressMove(app->camera, qx, qy);
}
ILLYRIA_API void illyria_test_press_box(float x0, float y0, float x1, float y1) {
    if (!app) return;
    const float s = app->pixelRatio;
    app->battle->pressBegin(app->camera, x0 * s, y0 * s, s, true);
    app->battle->pressMove(app->camera, x1 * s, y1 * s);
}
ILLYRIA_API void illyria_test_press_end() {
    if (app) app->battle->pressEnd(app->camera, app->battle->drag().x1, app->battle->drag().y1, false);
}

// Test hooks for screenshots of orders: a squad sent (dx, dy) metres from
// where it stands, or after the soldier of squad `foe` nearest it, the
// camera looking on from `distance`.
ILLYRIA_API void illyria_test_move(int squad, float dx, float dy, float distance) {
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return;
    Battle& b = *app->battle;
    b.selectSquad(squad);
    const V3 c = b.squadCentre(b.squads()[static_cast<size_t>(squad)], false);
    V3 at{c.x + dx, c.y + dy, 0};
    at.z = b.heightAt(at.x, at.y);
    b.orderMove(at);
    app->introStartMs = -1;
    app->camera.lookAt((c.x + at.x) / 2, (c.y + at.y) / 2, distance);
}
ILLYRIA_API void illyria_test_attack(int squad, int foe, float distance) {
    const int n = app ? static_cast<int>(app->battle->squads().size()) : 0;
    if (!app || squad < 0 || squad >= n || foe < 0 || foe >= n) return;
    Battle& b = *app->battle;
    b.selectSquad(squad);
    const V3 c = b.squadCentre(b.squads()[static_cast<size_t>(squad)], false);
    illyria::sim::EntityId best = 0;
    float bestD = 1e30f;
    for (illyria::sim::EntityId id : b.squads()[static_cast<size_t>(foe)].members) {
        if (!b.world().units()[id - 1].alive()) continue;
        const V3 d = b.unitPosition(id - 1) - c;
        if (d.length() < bestD) {
            bestD = d.length();
            best = id;
        }
    }
    if (best == 0) return;
    b.orderAttackUnit(best);
    const V3 t = b.unitPosition(best - 1);
    app->introStartMs = -1;
    // Nearer the attackers: their lines run off toward the ring.
    app->camera.lookAt(c.x + (t.x - c.x) * 0.4f, c.y + (t.y - c.y) * 0.4f, distance);
}

// Kills each of them still standing in one way, as the sim's own blows would (World::testBlow): 1 a satchel's blast beside him, 2 a club's
// blow, 3 fire, 4 a cleaving cut, 5 an arrow. How many were struck.
static int strikeDead(illyria::sim::World& w, const std::vector<illyria::sim::EntityId>& ids, int stage) {
    using namespace illyria::sim;
    int struck = 0;
    for (EntityId id : ids) {
        if (id < 1 || id > w.units().size()) continue;
        const Unit& u = w.units()[id - 1];
        if (!u.alive()) continue;
        ++struck;
        Blow b;
        b.dir = Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
        b.at = u.pos + Vec3{Fixed::zero(), Fixed::zero(), u.stats.height / 2};
        const int32_t hp = u.hp;  // (a little past it: far past, any blow but fire tears the body apart)
        switch (stage) {
            case 1: {
                Explosive ex;
                ex.radius = Fixed::fromInt(3);
                ex.damage = 30000;
                ex.impulse = Fixed::fromInt(9);
                w.placeSatchel(1, u.pos + Vec3{-Fixed::fromRatio(1, 2), Fixed::zero(), Fixed::zero()}, ex, 2);
                break;
            }
            case 2: b.type = DamageType::Blunt, w.testBlow(id, hp + 4, b); break;
            case 3: b.type = DamageType::Fire, w.testBlow(id, hp * 3, b); break;
            // A rider and his mount apart (the roll's): the mount killed under him, or he out of the saddle.
            case 8: b.type = DamageType::Slash, b.takes = Blow::Takes::Mount, w.testBlow(id, std::max(u.mountHp, 0) + 4, b); break;
            case 9: b.type = DamageType::Pierce, b.takes = Blow::Takes::Rider, w.testBlow(id, hp + 4, b); break;
            case 4: b.type = DamageType::Cleave, w.testBlow(id, hp + 9 + static_cast<int32_t>(id % 2) * 12, b); break;  // a limb, or the head
            default: b.type = DamageType::Pierce, b.missile = true, b.dir = b.dir * Fixed::fromInt(40), w.testBlow(id, hp + 4, b); break;
        }
    }
    return struck;
}

#ifdef ILLYRIA_DEV_HOOKS
// Test hook (--paths-demo on the desktop): the player's first three squads sent three ways at once and all
// selected, to see the three path styles side by side: the first goes after the nearest foe (a hunt), the
// second marches (a patrol), the third force marches. Does not move the camera.
ILLYRIA_API void illyria_paths_demo() {
    if (!app) return;
    Battle& b = *app->battle;
    std::vector<size_t> mine;
    size_t foe = SIZE_MAX;
    for (size_t i = 0; i < b.squads().size(); ++i) {
        if (b.squads()[i].owner == Battle::kPlayer && mine.size() < 3) mine.push_back(i);
        else if (b.squads()[i].owner != Battle::kPlayer && foe == SIZE_MAX && b.aliveCount(b.squads()[i]) > 0) foe = i;
    }
    if (mine.size() < 3 || foe == SIZE_MAX) return;
    std::vector<illyria::sim::EntityId> all;
    const auto centre = [&](size_t s) { return b.squadCentre(b.squads()[s], false); };
    const auto at = [&](V3 p) { p.z = b.heightAt(p.x, p.y); return p; };
    b.selectSquad(static_cast<int>(mine[0]));
    illyria::sim::EntityId nearest = 0;
    float bestD = 1e30f;
    for (illyria::sim::EntityId id : b.squads()[foe].members) {
        const float d = (b.unitPosition(id - 1) - centre(mine[0])).length();
        if (b.world().units()[id - 1].alive() && d < bestD) bestD = d, nearest = id;
    }
    if (nearest != 0) b.orderAttackUnit(nearest);
    b.selectSquad(static_cast<int>(mine[1]));
    b.orderMove(at(centre(mine[1]) + V3{40, -14, 0}));
    b.selectSquad(static_cast<int>(mine[2]));
    b.orderForceMarch(at(centre(mine[2]) + V3{38, 30, 0}));
    for (size_t s : mine)
        for (illyria::sim::EntityId id : b.squads()[s].members) all.push_back(id);
    b.select(all);
    app->introStartMs = -1;
}

// Test hook (--garrison-demo on the desktop, in a conquest): four giants of the second side stand 60 m outside the doors of the
// player's capital, to see its idle garrison take its stations (World::keepGates).
ILLYRIA_API void illyria_garrison_demo() {
    using namespace illyria::sim;
    if (!app || !app->camp.on || !app->camp.c || !app->camp.c->presentedWorld()) return;
    Conquest& c = *app->camp.c;
    World& w = *c.presentedWorld();
    for (size_t i = 0; i < c.cities().size(); ++i) {
        if (c.cities()[i].owner != 0 || !c.continent().cities()[i].capital) continue;
        const size_t gate = w.gateOfTown(c.continent().cities()[i].pos - w.region()->origin());
        if (gate == World::kNoGate) return;
        const Gate& g = w.region()->gates()[gate];
        const Vec3 mid = (g.a + g.b) * Fixed::fromRatio(1, 2);
        for (int k = 0; k < 4; ++k) {
            Vec3 p = mid + g.out * Fixed::fromInt(60) + Vec3{Fixed::fromInt(k * 3 - 4), Fixed::zero(), Fixed::zero()};
            p.z = w.groundHeight(p.x, p.y);
            const EntityId id = w.spawnUnit(1, p, -g.out, unitStats(UnitType::Giants));
            if (k == 1) std::fprintf(stderr, "garrison-demo: gate at continent %.1f %.1f, out %.3f %.3f\n", (mid.x + w.region()->origin().x).toDouble(), (mid.y + w.region()->origin().y).toDouble(), g.out.x.toDouble(), g.out.y.toDouble());
            (void)id;
        }
        return;
    }
}

// Test hook (--queue-demo on the desktop): the first squad given a march and two queued after it (Shift + right-click), the
// second given the same while planning (held: dashed, violet, numbered), the third a plain march; none selected, the camera
// above them. Right clicks are made through the camera, as the player's are.
ILLYRIA_API void illyria_queue_demo() {
    if (!app) return;
    Battle& b = *app->battle;
    std::vector<size_t> mine;
    for (size_t i = 0; i < b.squads().size(); ++i)
        if (b.squads()[i].owner == Battle::kPlayer && mine.size() < 3) mine.push_back(i);
    if (mine.size() < 3) return;
    const V3 c0 = b.squadCentre(b.squads()[mine[0]], false);
    app->introStartMs = -1;
    app->camera.lookAt(c0.x + 10, c0.y, 110.0f);
    const auto rightClick = [&](size_t squad, float dx, float dy, bool shift) {
        const V3 c = b.squadCentre(b.squads()[squad], false);
        V3 at{c.x + dx, c.y + dy, 0};
        at.z = b.heightAt(at.x, at.y);
        float px = 0, py = 0;
        if (app->camera.project(at, px, py)) b.orderTap(app->camera, px, py, 1.0f, shift);
    };
    b.selectSquad(static_cast<int>(mine[0]));
    rightClick(mine[0], 30, -10, false);
    rightClick(mine[0], 30, 25, true);
    rightClick(mine[0], 70, 25, true);
    b.selectSquad(static_cast<int>(mine[2]));
    rightClick(mine[2], 40, 8, false);
    b.selectSquad(static_cast<int>(mine[1]));
    b.setPlanning(true);
    rightClick(mine[1], 25, 12, false);
    rightClick(mine[1], 25, 40, true);
    rightClick(mine[1], 60, 45, true);
    b.clearSelection();
}

// Test hook (the --play script's `deaths tree X Y [DEG]` and `deaths trees X Y`, docs/PLAYTEST.md): the tree nearest (x, y)
// set alight, to fall toward DEG (degrees anticlockwise from east) 4 s later (without DEG the dice's way and time, World::setFall);
// or the trees within 30 m listed with the ground's grade at each and the way it rises, for finding a tree on a slope.
ILLYRIA_API const char* illyria_tree_demo(float x, float y, float degrees, int list) {
    using namespace illyria::sim;
    static std::string out;
    if (!app || !app->battle) return "deaths: no battle";
    World& w = app->battle->mutableWorld();
    const auto& obstacles = app->battle->worldRegion().obstacles();
    const auto h = [&](float px, float py) { return static_cast<float>(w.groundHeight(Fixed::fromRatio(static_cast<int64_t>(px * 100), 100), Fixed::fromRatio(static_cast<int64_t>(py * 100), 100)).toDouble()); };
    out.clear();
    long best = -1;
    float bestD = 1e9f;
    char line[200];
    for (size_t k = 0; k < obstacles.size(); ++k) {
        const Obstacle& o = obstacles[k];
        if (o.kind != Obstacle::Kind::Pine && o.kind != Obstacle::Kind::Oak) continue;
        const float ox = static_cast<float>(o.pos.x.toDouble()), oy = static_cast<float>(o.pos.y.toDouble()), d = std::hypot(ox - x, oy - y);
        if (list && d < 30.0f) {
            const float gx = (h(ox + 2, oy) - h(ox - 2, oy)) / 4, gy = (h(ox, oy + 2) - h(ox, oy - 2)) / 4;
            std::snprintf(line, sizeof line, "  tree %zu at %.1f,%.1f %.1f m tall%s: grade %.2f rising toward %.0f deg\n", k, ox, oy, o.height.toDouble(), w.sceneryFire(k) ? " (burnt)" : "", std::hypot(gx, gy),
                          std::atan2(gy, gx) * 57.2958);
            out += line;
        }
        if (d < bestD && !w.sceneryFire(k)) bestD = d, best = static_cast<long>(k);
    }
    if (list) return out.c_str();
    if (best < 0) return "deaths: no tree";
    w.igniteObstacle(static_cast<size_t>(best));
    if (degrees > -999.0f) {
        // (Given a way, it comes down in 4 s, so a script knows when to look.)
        const float a = degrees / 57.2958f;
        w.setFall(static_cast<size_t>(best), Vec3{Fixed::fromRatio(static_cast<int64_t>(std::cos(a) * 65536.0f), 65536), Fixed::fromRatio(static_cast<int64_t>(std::sin(a) * 65536.0f), 65536), Fixed::zero()},
                  4 * kTicksPerSecond);
    }
    const Obstacle& o = obstacles[static_cast<size_t>(best)];
    std::snprintf(line, sizeof line, "deaths: tree %ld at %.1f,%.1f (%.1f m tall) alight, to fall toward %.0f deg", best, o.pos.x.toDouble(), o.pos.y.toDouble(), o.height.toDouble(), degrees);
    out = line;
    return out.c_str();
}

// Test hook (the --play script's `deaths`, docs/PLAYTEST.md): the death demo. Stage 0 stands one soldier of every unit type
// in a grid at (x, y), seven to a row, 10 m apart, of the player's side and facing south; the later stages kill every one of
// them still standing in one way, as the sim's own blows would (World::testBlow): 1 a satchel's blast beside him, 2 a club's
// blow that only fells him, 3 fire, 4 a cleaving cut far past death (a limb or the head off, for those a cut can), 5 an arrow.
// Stage 6 (`deaths melee X Y`) is a fight to watch instead: two lines of foot, the player's and a foe's, four metres apart
// either side of (x, y) along the north-south line through it, with a few horse behind each to ride in: for looking at a
// fight where it stands (in a ford: tools/playtest/ford-water.txt). Stage 7 (`deaths foes X Y`) stands the same grid of the
// foe's side (the other team colour), added to stage 0's so the later stages fell both.
ILLYRIA_API const char* illyria_death_demo(int stage, float x, float y) {
    using namespace illyria::sim;
    static std::vector<EntityId> men;
    static char line[160];
    if (!app || !app->battle) return "deaths: no battle";
    World& w = app->battle->mutableWorld();
    if (stage == 6) {
        static constexpr UnitType kFoot[2][4] = {{UnitType::LightInfantry, UnitType::Warrior, UnitType::HeavyInfantry, UnitType::Pikemen},
                                                 {UnitType::Berserker, UnitType::LightInfantry, UnitType::HeavyInfantry, UnitType::Warrior}};
        const auto stand = [&](int side, UnitType type, int64_t dxTenths, int64_t dyTenths) {
            Vec3 p{Fixed::fromInt(static_cast<int64_t>(x)) + Fixed::fromRatio(dxTenths, 10), Fixed::fromInt(static_cast<int64_t>(y)) + Fixed::fromRatio(dyTenths, 10), Fixed::zero()};
            p.z = w.groundHeight(p.x, p.y);
            w.spawnUnit(static_cast<PlayerId>(side), p, Vec3{side == 0 ? Fixed::one() : -Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(type));
        };
        for (int side = 0; side < 2; ++side) {
            const int64_t sign = side == 0 ? -1 : 1;
            for (int i = 0; i < 14; ++i) stand(side, kFoot[side][i % 4], sign * (20 + (i % 2) * 14), (i - 7) * 13);
            for (int i = 0; i < 3; ++i) stand(side, UnitType::LightCavalry, sign * 160, (i - 1) * 40);
        }
        std::snprintf(line, sizeof line, "deaths: a melee of 17 a side at %.0f,%.0f", x, y);
        return line;
    }
    if (stage >= 100) {
        // `deaths one TYPE X Y`: one soldier alone, for the later stages to kill by himself (tools/playtest/deaths-show.txt).
        const int type = stage - 100;
        if (type >= kUnitTypeCount) return "deaths: no such type";
        Vec3 p{Fixed::fromInt(static_cast<int64_t>(x)), Fixed::fromInt(static_cast<int64_t>(y)), Fixed::zero()};
        p.z = w.groundHeight(p.x, p.y);
        men.assign(1, w.spawnUnit(0, p, Vec3{Fixed::zero(), -Fixed::one(), Fixed::zero()}, unitStats(static_cast<UnitType>(type))));
        std::snprintf(line, sizeof line, "deaths: one of type %d at %.0f,%.0f", type, x, y);
        return line;
    }
    if (stage == 12 || stage == 13) {
        app->digDemo = stage - 11;
        return stage == 12 ? "deaths: they dig" : "deaths: they lean on their spades";
    }
    if (stage >= 8) {
        // For looking at a blast and a fire where the script wants them (tools/playtest/fire-look.txt): a satchel with its
        // fuse lit (8), one laid and waiting for a blast or fire (9: a line of them goes up as a chain), and a dwarf of the
        // player's with bottles only (10), who throws at the foe in his reach as any grenadier does; and a bottle's pool
        // of fire lit where it says (11: World::lightFire).
        Vec3 p{Fixed::fromRatio(static_cast<int64_t>(x * 10.0f), 10), Fixed::fromRatio(static_cast<int64_t>(y * 10.0f), 10), Fixed::zero()};
        p.z = w.groundHeight(p.x, p.y);
        UnitStats dwarf = unitStats(UnitType::DwarfGrenadier);
        if (stage == 11) {
            const uint32_t pool = w.lightFire(p);
            std::snprintf(line, sizeof line, "deaths: fire %s at %.1f,%.1f", pool ? "lit" : "would not take", x, y);
            return line;
        }
        if (stage == 10) {
            dwarf.satchels.count = 0;
            w.spawnUnit(0, p, Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()}, dwarf);
        } else {
            w.placeSatchel(0, p, dwarf.satchels.charge, stage == 8 ? 15 : 0);
        }
        std::snprintf(line, sizeof line, "deaths: %s at %.1f,%.1f", stage == 8 ? "a lit satchel" : stage == 9 ? "a satchel laid" : "a dwarf with bottles", x, y);
        return line;
    }
    if (stage == 0 || stage == 7) {
        if (stage == 0) men.clear();
        for (int t = 0; t < kUnitTypeCount; ++t) {
            Vec3 p{Fixed::fromInt(static_cast<int64_t>(x) + (t % 7) * 10), Fixed::fromInt(static_cast<int64_t>(y) - (t / 7) * 10), Fixed::zero()};
            p.z = w.groundHeight(p.x, p.y);
            men.push_back(w.spawnUnit(stage == 7 ? 1 : 0, p, Vec3{Fixed::zero(), -Fixed::one(), Fixed::zero()}, unitStats(static_cast<UnitType>(t))));
        }
        std::snprintf(line, sizeof line, "deaths: %d types at %.0f,%.0f, rows 10 m apart to the south", kUnitTypeCount, x, y);
        return line;
    }
    const int struck = strikeDead(w, men, stage);
    std::snprintf(line, sizeof line, "deaths: stage %d, %d struck", stage, struck);
    return line;
}

// Test hook (the --play script's `works`, docs/PLAYTEST.md): "squad TYPE" raises a squad of `count` of that type (its name
// lower case, words joined by _) for `side` at (x, y) facing (tx, ty), a garrison's with `garrison`; "count" tells the
// works: each kind standing and broken, burning, the tower engines' bolts, the engines of each side and their strength,
// the riders out on a sortie, and the timber lying and flying.
ILLYRIA_API const char* illyria_works_demo(const char* what, int side, int count, float x, float y, float tx, float ty, int garrison) {
    using namespace illyria::sim;
    static char line[600];
    if (!app || !app->battle) return "works: no battle";
    const std::string w = what;
    World& world = app->battle->mutableWorld();
    if (w.rfind("squad ", 0) == 0) {
        // ("light_cavalry_fire", "archers_fire": the squad with the fire option, a bottle or five fire arrows a man.)
        std::string name = w.substr(6);
        const bool fire = name.size() > 5 && name.compare(name.size() - 5, 5, "_fire") == 0;
        if (fire) name.resize(name.size() - 5);
        for (int t = 0; t < kUnitTypeCount; ++t) {
            std::string n = unitTypeName(static_cast<UnitType>(t));
            for (char& ch : n) ch = ch == ' ' || ch == '-' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (n != name) continue;
            const illyria::game::V3 at{x, y, 0}, face = illyria::game::V3{tx - x, ty - y, 0}.normalized();
            if (fire && !fireOption(static_cast<UnitType>(t))) return "works: only light_cavalry and archers take _fire";
            app->battle->demoSquad(static_cast<PlayerId>(side), static_cast<UnitType>(t), count, at, face, garrison != 0, fire);
            std::snprintf(line, sizeof line, "works: %d %s%s for side %d at %.0f,%.0f%s", count, name.c_str(), fire ? " with fire" : "", side, x, y, garrison ? " (garrison)" : "");
            return line;
        }
        return "works: no such unit type";
    }
    if (w.rfind("remove ", 0) == 0) {
        // Every man of that type of the side's taken out of the battle (a scene cleared for a demonstration).
        const std::string name = w.substr(7);
        int gone = 0;
        for (const Unit& u : world.units()) {
            if (!u.alive() || u.owner != side) continue;
            std::string n = unitTypeName(static_cast<UnitType>(u.stats.type));
            for (char& ch : n) ch = ch == ' ' || ch == '-' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (n != name) continue;
            world.removeUnit(u.id);
            ++gone;
        }
        std::snprintf(line, sizeof line, "works: %d %s of side %d taken out", gone, name.c_str(), side);
        return line;
    }
    if (w == "sortie") {
        // The player's riders out at the nearest engine of the foe's, as a right-click on it with them selected orders.
        const auto& units = world.units();
        std::vector<Command> orders;
        for (const Unit& u : units) {
            if (!u.alive() || u.owner != 0 || !u.stats.mounted || u.stats.melee.damage == 0) continue;
            const Unit* best = nullptr;
            for (const Unit& e : units)
                if (e.alive() && e.owner != 0 && e.stats.type == static_cast<uint8_t>(UnitType::Catapult) && (!best || (e.pos - u.pos).flat().lengthSq() < (best->pos - u.pos).flat().lengthSq())) best = &e;
            if (!best) continue;
            Command c{0, u.id, Command::Type::Sortie, best->pos};
            c.targetUnit = best->id;
            orders.push_back(c);
        }
        for (const Command& c : orders) app->battle->issueCommand(c);
        std::snprintf(line, sizeof line, "works: %zu riders sent out", orders.size());
        return line;
    }
    int standing[5] = {}, broken[5] = {}, burning = 0, bolts = 0, flying = 0, lying = 0, out = 0;
    for (const WorkState& s : world.works()) {
        const int k = static_cast<int>(s.def.kind);
        (s.standing() ? standing : broken)[k] += 1;
        burning += s.fire > 0 && s.standing();
        if (s.def.kind == Work::Kind::Engine && s.standing()) bolts += s.ammo;
    }
    for (const Projectile& p : world.projectiles()) flying += p.kind == ProjectileKind::Debris && isTimber(p.remain);
    for (const Remain& r : world.remains()) lying += isTimber(r.kind);
    std::string engines;
    for (const Unit& u : world.units()) {
        if (u.alive() && u.sortie != Unit::Sortie::None) {
            ++out;
            if (const Unit* m = world.findUnit(u.sortieMark); m && out == 1) {
                char e[96];
                std::snprintf(e, sizeof e, " [first rider %d at %.0f,%.0f, at the engine at %.0f,%.0f]", static_cast<int>(u.sortie), u.pos.x.toDouble(), u.pos.y.toDouble(), m->pos.x.toDouble(), m->pos.y.toDouble());
                engines += e;
            }
        }
        if (u.present() && u.stats.type == static_cast<uint8_t>(UnitType::Catapult)) {
            char e[64];
            std::snprintf(e, sizeof e, " %d:%d%s@%.0f,%.0f", u.owner, u.hp, u.burning > 0 ? "*" : "", u.pos.x.toDouble(), u.pos.y.toDouble());
            engines += e;
        }
    }
    std::snprintf(line, sizeof line, "works: palisade %d/%d, abatis %d/%d, towers %d/%d, barricades %d/%d, engines %d/%d (%d bolts); %d burning; sortie %d riders; timber %d lying, %d flying; catapults (side:hp@x,y)%s",
                  standing[0], standing[0] + broken[0], standing[1], standing[1] + broken[1], standing[2], standing[2] + broken[2], standing[3], standing[3] + broken[3],
                  standing[4], standing[4] + broken[4], bolts, burning, out, lying, flying, engines.c_str());
    return line;
}

// Test hook (the --play script's `boulder`, docs/PLAYTEST.md): the boulder demo. Stage 0 stands `n` light infantry who do
// nothing from (a, b), each (c, d) metres on from the last, of the player's side (`own`) or the other; stage 1 throws a
// stone as a catapult standing at (a, b) would at the mark (c, d), with no scatter, and says where it will come down and
// lie (World::stonePath); stage 2 counts: the men standing, hurt and dead, where the stone lies, every held gate's strength and place;
// stage 3 says what the ground is at (a, b).
ILLYRIA_API const char* illyria_boulder_demo(int stage, float a, float b, float c, float d, int n, int own) {
    using namespace illyria::sim;
    static std::vector<EntityId> men;
    static EntityId stone = kNoEntity;
    static Vec3 landing;
    static char line[400];
    if (!app || !app->battle) return "boulder: no battle";
    World& w = app->battle->mutableWorld();
    const auto at = [&](float x, float y) {
        Vec3 p{toFixed(x), toFixed(y), Fixed::zero()};
        p.z = w.groundHeight(p.x, p.y);
        return p;
    };
    static const char* kGround[] = {"plains", "road", "forest", "swamp", "shallows", "deep water", "rock", "bridge", "mud", "sand"};
    if (stage == 0) {
        UnitStats s = unitStats(UnitType::LightInfantry);
        s.aggroRange = Fixed::zero();
        s.melee.damage = 0;
        const float len = std::sqrt(c * c + d * d);
        const Vec3 face = len > 0 ? Vec3{toFixed(-c / len), toFixed(-d / len), Fixed::zero()} : Vec3{Fixed::zero(), -Fixed::one(), Fixed::zero()};
        for (int k = 0; k < n; ++k) men.push_back(w.spawnUnit(own ? 0 : 1, at(a + c * static_cast<float>(k), b + d * static_cast<float>(k)), face, s));
        std::snprintf(line, sizeof line, "boulder: %d men from %.0f,%.0f, %.1f,%.1f apart (%s)", n, a, b, c, d, own ? "ours" : "theirs");
        return line;
    }
    if (stage == 1) {
        Unit engine;
        engine.stats = unitStats(UnitType::Catapult);
        engine.pos = at(a, b);
        const Vec3 mark = at(c, d);
        const StonePath path = w.stonePath(engine, mark);
        stone = w.throwStone(engine, path.landing);
        landing = path.landing;
        const Vec3 rest = path.roll.empty() ? path.landing : path.roll.back().pos;
        std::snprintf(line, sizeof line, "boulder: thrown from %.0f,%.0f (z %.1f) at %.0f,%.0f (z %.1f, %s), %.0f m; forecast: rolls %.1f m to %.1f,%.1f (z %.1f)", a, b,
                      engine.pos.z.toDouble(), c, d, mark.z.toDouble(), kGround[static_cast<int>(w.region()->groundAt(mark.x, mark.y))],
                      (mark - engine.pos).flat().length().toDouble(), (rest - path.landing).flat().length().toDouble(), rest.x.toDouble(), rest.y.toDouble(), rest.z.toDouble());
        return line;
    }
    if (stage == 3) {
        const Vec3 p = at(a, b);
        std::snprintf(line, sizeof line, "boulder: at %.0f,%.0f the ground is %s, z %.2f (10 m east %.2f, west %.2f, north %.2f, south %.2f)", a, b,
                      kGround[static_cast<int>(w.region()->groundAt(p.x, p.y))], p.z.toDouble(), at(a + 10, b).z.toDouble(), at(a - 10, b).z.toDouble(),
                      at(a, b + 10).z.toDouble(), at(a, b - 10).z.toDouble());
        return line;
    }
    int standing = 0, hurt = 0, dead = 0;
    for (const EntityId id : men) {
        const Unit* u = w.findUnit(id);
        if (u == nullptr) continue;
        if (!u->alive()) ++dead;
        else if (u->hp < u->stats.maxHp) ++hurt;
        else ++standing;
    }
    int used = std::snprintf(line, sizeof line, "boulder: men %d unhurt, %d hurt, %d dead", standing, hurt, dead);
    bool found = false;
    for (const Projectile& p : w.projectiles()) {
        if (p.id != stone) continue;
        found = true;
        used += std::snprintf(line + used, sizeof line - static_cast<size_t>(used), "; stone %s at %.1f,%.1f, %.1f m from where it came down (%.1f m rolled)",
                              p.resting ? "lies" : p.landed ? "rolling" : "in the air", p.pos.x.toDouble(), p.pos.y.toDouble(), (p.pos - landing).flat().length().toDouble(),
                              p.rolled.toDouble());
    }
    if (!found && stone != kNoEntity) used += std::snprintf(line + used, sizeof line - static_cast<size_t>(used), "; stone gone (sunk, or shattered on a wall-walk)");
    for (size_t g = 0; g < w.gates().size() && used < static_cast<int>(sizeof line) - 60; ++g) {
        const Gate& gate = w.region()->gates()[g];
        if (w.gates()[g].holder == GateState::kNoHolder) continue;  // (a neighbour's, in nobody's battle)
        used += std::snprintf(line + used, sizeof line - static_cast<size_t>(used), "; gate %zu %d/%d at %.0f,%.0f (out %.1f,%.1f)", g, w.gates()[g].hp, gate.maxHp,
                              ((gate.a.x + gate.b.x) / 2).toDouble(), ((gate.a.y + gate.b.y) / 2).toDouble(), gate.out.x.toDouble(), gate.out.y.toDouble());
    }
    return line;
}

// The --play script's `select all`: every soldier of every squad the local side commands, on screen or not (Ctrl+A
// takes only the ones on screen). Selection only: nothing the simulation reads.
ILLYRIA_API const char* illyria_army_spread() {
    static char line[256];
    std::vector<float> xs, ys;
    if (app)
        for (const Squad& q : app->battle->squads()) {
            if (!app->battle->controllable(q)) continue;
            for (illyria::sim::EntityId id : q.members) {
                const illyria::sim::Unit& u = app->battle->world().units()[id - 1];
                if (!u.alive()) continue;
                xs.push_back(static_cast<float>(u.pos.x.toDouble()));
                ys.push_back(static_cast<float>(u.pos.y.toDouble()));
            }
        }
    if (xs.empty()) return "spread n=0";
    const auto pct = [](std::vector<float> v, double q) {
        std::sort(v.begin(), v.end());
        return v[static_cast<size_t>(q * static_cast<double>(v.size() - 1))];
    };
    const float x0 = pct(xs, 0), x1 = pct(xs, 1), y0 = pct(ys, 0), y1 = pct(ys, 1);
    std::snprintf(line, sizeof line, "spread n=%zu x=%.1f..%.1f (w %.1f, 5-95 %.1f) y=%.1f..%.1f (w %.1f, 5-95 %.1f) mid=%.1f,%.1f", xs.size(), x0, x1, x1 - x0,
                  pct(xs, 0.95) - pct(xs, 0.05), y0, y1, y1 - y0, pct(ys, 0.95) - pct(ys, 0.05), pct(xs, 0.5), pct(ys, 0.5));
    return line;
}

#endif

ILLYRIA_API void illyria_focus_squad(int index) {
    if (!app || index < 0 || index >= static_cast<int>(app->battle->squads().size())) return;
    const V3 c = app->battle->squadCentre(app->battle->squads()[index]);
    app->camera.lookAt(c.x, c.y, std::min(app->camera.distance(), 160.0f));
}

// Test hook: a squad's soldiers promoted to a rank (0..3), to see their shield pips.
ILLYRIA_API void illyria_test_promote(int squad, int rank) {
    if (app && squad >= 0) app->battle->promoteSquad(static_cast<size_t>(squad), rank);
}

// Test hook: the camera close on the first squad of a unit type (0 if none in the battle).
ILLYRIA_API int illyria_test_focus_type(int type, float distance, float yaw) {
    if (!app) return 0;
    for (const Squad& s : app->battle->squads())
        if (static_cast<int>(s.type) == type) {
            const V3 c = app->battle->squadCentre(s);
            app->introStartMs = -1;
            app->camera.lookAt(c.x, c.y, distance);
            app->camera.rotate(yaw - app->camera.yaw());
            return 1;
        }
    return 0;
}

int nearestGate();
// Test hook: the first squad of ours of a unit type sent `inside` metres in
// through the nearest gate, or (onWall) to the wall-walk beside it (2: its
// first soldier alone); the squad's index, or -1.
ILLYRIA_API int illyria_test_send_type_in(int type, float inside, int onWall) {
    const int g = nearestGate();
    if (!app || g < 0) return -1;
    Battle& b = *app->battle;
    for (size_t i = 0; i < b.squads().size(); ++i) {
        const Squad& s = b.squads()[i];
        if (s.owner != Battle::kPlayer || static_cast<int>(s.type) != type) continue;
        const illyria::sim::Gate& gate = b.region().gates()[static_cast<size_t>(g)];
        V3 to = toV3(gate.a + gate.b) * 0.5f - toV3(gate.out) * inside;
        to.z = b.heightAt(to.x, to.y);
        if (onWall) {
            // The embrasure nearest the gate but clear of its towers.
            const V3 from = to;
            float best = 1e30f;
            for (const illyria::sim::Rampart& rp : b.region().ramparts())
                for (const illyria::sim::Rampart::Embrasure& e : rp.embrasures) {
                    const V3 p = toV3(e.pos) - toV3(e.out) * 0.6f;
                    const float d = (p.x - from.x) * (p.x - from.x) + (p.y - from.y) * (p.y - from.y);
                    if (d > 18.0f * 18.0f && d < best) best = d, to = p;
                }
        }
        b.selectSquad(static_cast<int>(i));
        // onWall 2: only its first soldier (his place is the spot itself).
        if (onWall == 2)
            for (illyria::sim::EntityId id : s.members)
                if (b.world().units()[id - 1].alive()) {
                    b.select({id});
                    break;
                }
        b.orderMove(to);
        return static_cast<int>(i);
    }
    return -1;
}
// Test hook: for each living soldier of a squad, how high he stands above the
// ground and what Battle::floorAt gives there ("z-ground/floor-ground;...").
ILLYRIA_API const char* illyria_test_heights(int squad) {
    static std::string out;
    out.clear();
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return out.c_str();
    const Battle& b = *app->battle;
    for (illyria::sim::EntityId id : b.squads()[static_cast<size_t>(squad)].members) {
        if (!b.world().units()[id - 1].alive()) continue;
        const V3 p = b.unitPosition(id - 1);
        const float g = b.heightAt(p.x, p.y);
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.2f/%.2f;", p.z - g, b.floorAt(p) - g);
        out += buf;
    }
    return out.c_str();
}
// Test hook: for each living soldier of a squad, where he stands, the way he
// faces, and where he is bound if anywhere ("x,y fx,fy -> tx,ty;").
ILLYRIA_API const char* illyria_test_facing(int squad) {
    static std::string out;
    out.clear();
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return out.c_str();
    const Battle& b = *app->battle;
    // The view the unit shader picks (kUnitVs): d 0 front, 2 his right side, 4 back; past 4 mirrored.
    const float toViewer = std::atan2(-std::sin(app->camera.yaw()), -std::cos(app->camera.yaw()));
    for (illyria::sim::EntityId id : b.squads()[static_cast<size_t>(squad)].members) {
        const illyria::sim::Unit& u = b.world().units()[id - 1];
        if (!u.alive()) continue;
        const V3 p = b.unitPosition(id - 1);
        const float yaw = std::atan2(static_cast<float>(u.facing.y.toDouble()), static_cast<float>(u.facing.x.toDouble()));
        const int d = static_cast<int>(std::floor(-(toViewer - yaw) / 0.7853982f + 0.5f)) & 7;
        char buf[128];
        std::snprintf(buf, sizeof buf, "%.2f,%.2f %.2f,%.2f -> %s%.1f,%.1f cam %.2f d %d;", p.x, p.y, u.facing.x.toDouble(),
                      u.facing.y.toDouble(), u.hasMoveTarget ? "" : "(none) ", u.moveTarget.x.toDouble(), u.moveTarget.y.toDouble(),
                      app->camera.yaw(), d);
        out += buf;
    }
    return out.c_str();
}
// Test hook: one soldier picked out of a squad (its first living one).
ILLYRIA_API void illyria_test_select_one(int squad) {
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return;
    for (illyria::sim::EntityId id : app->battle->squads()[static_cast<size_t>(squad)].members)
        if (app->battle->world().units()[id - 1].alive()) return app->battle->select({id});
}
// Test hook: the camera close on a squad's first living soldier.
ILLYRIA_API void illyria_test_view_squad(int squad, float distance, float yaw) {
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return;
    for (illyria::sim::EntityId id : app->battle->squads()[static_cast<size_t>(squad)].members) {
        if (!app->battle->world().units()[id - 1].alive()) continue;
        const V3 p = app->battle->unitPosition(id - 1);
        app->introStartMs = -1;
        app->camera.lookAt(p.x, p.y, distance);
        app->camera.rotate(yaw - app->camera.yaw());
        return;
    }
}

// Test hook: the camera on a squad's first living soldier from inside the
// town, looking out over him (turned by `turn`), as illyria_test_view_walk.
ILLYRIA_API void illyria_test_view_squad_from_town(int squad, float distance, float turn) {
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size()) || app->battle->region().ramparts().empty()) return;
    for (illyria::sim::EntityId id : app->battle->squads()[static_cast<size_t>(squad)].members) {
        if (!app->battle->world().units()[id - 1].alive()) continue;
        const V3 p = app->battle->unitPosition(id - 1);
        // The walls of the town he is in (towns stand close together).
        V3 c = toV3(app->battle->region().ramparts().front().centre);
        for (const illyria::sim::Rampart& rp : app->battle->region().ramparts()) {
            const V3 q = toV3(rp.centre);
            if ((q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y) < (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y)) c = q;
        }
        const float yaw = std::atan2(p.y - c.y, p.x - c.x) + turn;
        app->introStartMs = -1;
        app->camera.lookAt(p.x + std::cos(yaw) * distance * 0.1f, p.y + std::sin(yaw) * distance * 0.1f, distance);
        app->camera.rotate(yaw - app->camera.yaw());
        return;
    }
}

// The camera to the fiercest fighting the player can see (the Fight! button, Enter). 1 when there is any.
ILLYRIA_API int illyria_hot_spot() {
    V3 at;
    if (!app || !app->battle->hotSpot(at)) return 0;
    app->introStartMs = -1;
    app->camera.lookAt(at.x, at.y, std::clamp(app->camera.distance(), 30.0f, 70.0f));
    return 1;
}

// The O key: open or shut the gate looked at (else our nearest) and hold it so; with `release`, let it go.
ILLYRIA_API void illyria_gate(int release) {
    if (app) app->battle->swingGateByKey(release != 0);
}
// The planning mode (`): 0 toggles it (off releases what is held), 1 releases, 2 discards (Backspace). The count held after.
ILLYRIA_API int illyria_plan(int op) {
    if (!app) return 0;
    Battle& b = *app->battle;
    app->routing = false;
    switch (op) {
        case 0: b.togglePlanning(); break;
        case 1: b.releasePlan(); break;
        case 2: b.discardPlan(); break;
    }
    return static_cast<int>(b.plannedCount());
}
ILLYRIA_API void illyria_stop() {
    if (app) app->battle->stopSelected();
}
// Hold (K): the selection keeps its place with no order in hand; again: back to support.
ILLYRIA_API void illyria_hold() {
    if (app) app->battle->holdSelected();
}
// The lord's Rally (Y): 1 when he called.
ILLYRIA_API int illyria_rally() {
    return app && app->battle->orderRally() ? 1 : 0;
}
// The Rally key held (1) or let go (0): while it is held the lord's call is drawn on the ground as far as it carries.
ILLYRIA_API void illyria_rally_aim(int on) {
    if (app) app->battle->setRallyAim(on != 0);
}
// Answer a call for help by hand (the full stop): the camera to the squad that called, the nearest free squad selected.
// 1 when somebody is calling.
ILLYRIA_API int illyria_answer_call() {
    V3 at;
    if (!app || !app->battle->answerCall(at)) return 0;
    app->introStartMs = -1;
    app->camera.lookAt(at.x, at.y, app->camera.distance());
    return 1;
}
// What a click at (x, y) CSS pixels would do to a work, a wall or a house, in words for beside the cursor (Battle::
// intentWords): "+" and what will happen ("+Fire arrows at the palisade"), "-" and why nothing will; "" for none.
ILLYRIA_API const char* illyria_hover_words(float x, float y) {
    static std::string out;
    out.clear();
    if (!app || app->title) return "";
    const float s = app->pixelRatio;
    bool cannot = false;
    const std::string words = app->battle->intentWords(app->camera, x * s, y * s, s, cannot);
    if (!words.empty()) out = (cannot ? "-" : "+") + words;
    return out.c_str();
}
// The next squad standing idle (J), and the camera to it if it is off screen. 1 when there was one.
ILLYRIA_API int illyria_next_idle() {
    if (!app || app->battle->selectNextIdle() < 0) return 0;
    focusSelection(true);
    return 1;
}
// The selected hyena-folk let loose to raid from where they stand (the Raid button).
ILLYRIA_API void illyria_raid() {
    if (app) app->battle->orderRaid();
}
// The special action (T): the hyena-folk raid at once; a grenadier's next tap lays a satchel (Shift: a line of them).
ILLYRIA_API void illyria_special() {
    if (app) app->battle->specialAction();
}
// Detonate (L): with a grenadier or a wizard selected, the next tap is the satchel (or the ground) to set off.
ILLYRIA_API void illyria_detonate() {
    if (app) app->battle->detonateAction();
}
// Take (;): with hyena-folk selected, the next tap is the satchel lying on the ground that one of them goes to take up.
ILLYRIA_API void illyria_take() {
    if (app) app->battle->takeAction();
}
// Light ('): with a satchel carrier selected, the next tap is the man (or place) he runs at with its fuse lit.
ILLYRIA_API void illyria_light() {
    if (app) app->battle->lightAction();
}
// Guard (,): the next tap is the squad of yours the selection is to guard.
ILLYRIA_API void illyria_guard() {
    if (app) app->battle->guardAction();
}
// Hold fire (Shift+K): the selected shoot, throw and lay only when ordered; again, at will.
ILLYRIA_API void illyria_hold_fire() {
    if (app) app->battle->holdFireSelected();
}
ILLYRIA_API void illyria_charge() {
    if (app) app->battle->chargeAll();
}
ILLYRIA_API void illyria_cycle_formation() {
    if (app) app->battle->cycleFormation();
}
ILLYRIA_API void illyria_toggle_pause() {
    if (app) app->battle->togglePause();
}
// 1×, 2×, 4×, and from slow motion back to 1×.
ILLYRIA_API void illyria_cycle_speed() {
    if (!app) return;
    if (app->battle->slowMotion() < 1) app->battle->setSlowMotion(1);
    else app->battle->cycleSpeed();
}
// The battle's pace: 0.25 or 0.5 (slow motion), 1, 2 or 4.
ILLYRIA_API void illyria_set_pace(float pace) {
    if (!app) return;
    // Single player only. Once battles are played over the network
    // (docs/NETCODE.md), every seat must agree to a change of pace: check here.
    app->battle->setSlowMotion(std::min(pace, 1.0f));
    app->battle->setSpeed(static_cast<int>(std::max(pace, 1.0f)));
}
// Switch battle: 0 Oakhaven Ford, 1 the siege of a neutral town (the classic musters).
ILLYRIA_API void illyria_set_scenario(int scenario) {
    gScenario = scenario == 1 ? Scenario::Siege : Scenario::Ford;
    gSetup = {};
    gDeploy = false;
    gMarchBattle = false;
    if (!app) return;
    app->title = false;
    newBattle();
    app->renderer.reset(*app->battle);
    frameCamera();
}
ILLYRIA_API void illyria_restart() {
    if (!app || gMarchBattle) return;  // (a march's battle is fought once)
    app->title = false;
    newBattle();
    app->renderer.reset(*app->battle);
    if (gDeploy) startOpening();
    else startAtOnce();
}
// The deployment is done: the battle's clock starts (Enter on the desktop, the page's Begin).
ILLYRIA_API void illyria_begin_battle() {
    if (app) app->battle->beginBattle();
}
// Test hook: run the simulation forward instantly.
ILLYRIA_API void illyria_fast_forward(double seconds) {
    if (!app) return;
    app->battle->beginBattle();
    for (double t = 0; t < seconds; t += 0.1) app->battle->advance(0.1);
    settleMarch();
    app->battle->voice().take();  // what was said while skipping ahead goes unheard
    app->battle->sfx().take();
}
// Test hooks for sieges: the battlefield's gate nearest the player's first squad.
int nearestGate() {
    if (!app || app->battle->squads().empty()) return -1;
    const V3 c = app->battle->squadCentre(app->battle->squads().back());
    int best = -1;
    float bestD = 1e30f;
    const auto& gates = app->battle->region().gates();
    for (size_t i = 0; i < gates.size(); ++i) {
        const V3 g = toV3(gates[i].a + gates[i].b) * 0.5f;
        const float d = (g - c).length();
        if (d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}
// The squad's orders at that gate, as if the player tapped the squad, then the gate.
ILLYRIA_API void illyria_test_order_gate(int squad) {
    if (!app) return;
    app->battle->selectSquad(squad);
    app->battle->orderAtGate(nearestGate());
}
// Hit points left in that gate (-1: none).
ILLYRIA_API int illyria_test_gate_hp() {
    const int g = nearestGate();
    return g < 0 ? -1 : app->battle->world().gates()[static_cast<size_t>(g)].hp;
}
// That gate battered down at once.
ILLYRIA_API void illyria_test_break_gate() {
    const int g = nearestGate();
    if (g >= 0) app->battle->breakGate(g);
}
// Camera on a defender up on the walls, living (dead = 0) or dead (1): the
// first such, seen from inside the town looking out over him (turned by
// `turn` radians); returns 1 when there is one.
ILLYRIA_API int illyria_test_view_walk(int dead, float distance, float turn) {
    if (!app) return 0;
    const illyria::sim::Region& rg = app->battle->region();
    for (const illyria::sim::Unit& u : app->battle->world().units()) {
        if (!u.present() || u.owner == illyria::game::Battle::kPlayer || u.alive() == (dead != 0) || u.airborne) continue;
        if (u.pos.z < rg.terrain().heightAt(u.pos.x, u.pos.y) + illyria::sim::Fixed::fromInt(3)) continue;
        const V3 p = toV3(u.pos);
        V3 c{};
        float best = 1e30f;
        for (const illyria::sim::Rampart& rp : rg.ramparts()) {
            const V3 q = toV3(rp.centre);
            const float d = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y);
            if (d < best) {
                best = d;
                c = q;
            }
        }
        const float yaw = std::atan2(p.y - c.y, p.x - c.x) + turn;
        const float ahead = distance * 0.1f;
        app->introStartMs = -1;
        app->camera.lookAt(p.x + std::cos(yaw) * ahead, p.y + std::sin(yaw) * ahead, distance);
        app->camera.rotate(yaw - app->camera.yaw());
        return 1;
    }
    return 0;
}
// The player's archers loose at the defender up on the walls nearest them.
ILLYRIA_API void illyria_test_shoot_walk() {
    if (!app) return;
    const illyria::sim::Region& rg = app->battle->region();
    const auto& units = app->battle->world().units();
    V3 from{};
    int n = 0;
    for (const illyria::sim::Unit& u : units) {
        if (!u.present() || u.owner != illyria::game::Battle::kPlayer || u.stats.type != static_cast<uint8_t>(illyria::sim::UnitType::Archers)) continue;
        from = from + toV3(u.pos);
        ++n;
    }
    if (n == 0) return;
    from = from * (1.0f / static_cast<float>(n));
    const illyria::sim::Unit* best = nullptr;
    float bestD = 1e30f;
    for (const illyria::sim::Unit& u : units) {
        if (u.owner == illyria::game::Battle::kPlayer || !u.alive()) continue;
        if (u.pos.z < rg.terrain().heightAt(u.pos.x, u.pos.y) + illyria::sim::Fixed::fromInt(3)) continue;
        const V3 p = toV3(u.pos);
        const float d = (p.x - from.x) * (p.x - from.x) + (p.y - from.y) * (p.y - from.y);
        if (d < bestD) {
            bestD = d;
            best = &u;
        }
    }
    if (best) app->battle->testShootAt(toV3(best->pos));
}
// The player's archers loose at a spot this far inside the town, through its gate.
ILLYRIA_API void illyria_test_shoot_through_gate(float inside) {
    const int g = nearestGate();
    if (!app || g < 0) return;
    const illyria::sim::Gate& gate = app->battle->region().gates()[static_cast<size_t>(g)];
    const V3 at = toV3(gate.a + gate.b) * 0.5f - toV3(gate.out) * inside;
    app->battle->testShootAt(at);
}
// Camera on that gate, from outside the town.
ILLYRIA_API void illyria_test_view_gate(float distance, float yaw) {
    const int g = nearestGate();
    if (g < 0) return;
    const illyria::sim::Gate& gate = app->battle->region().gates()[static_cast<size_t>(g)];
    const V3 c = toV3(gate.a + gate.b) * 0.5f;
    app->introStartMs = -1;
    app->camera.lookAt(c.x, c.y, distance);
    app->camera.rotate(yaw - app->camera.yaw());
}
// Test hook (screenshots of the ramps): the town's militia sent up the
// ramp nearest its courtyard onto the walk, half to each side, and the two
// archers on the walk nearest its head sent the other way past them; the
// camera on the ramp from inside the town. Returns 1 when there is a ramp.
ILLYRIA_API int illyria_test_ramp(float distance, float yaw) {
    if (!app) return 0;
    const illyria::sim::Region& rg = app->battle->region();
    // The town the militia holds (the outer ring nearest them).
    V3 militia{};
    int n = 0;
    for (const illyria::game::Squad& s : app->battle->squads())
        if (s.owner != illyria::game::Battle::kPlayer && s.type == illyria::sim::UnitType::LightInfantry)
            for (illyria::sim::EntityId id : s.members) {
                militia = militia + toV3(app->battle->world().findUnit(id)->pos);
                ++n;
            }
    if (n == 0) return 0;
    militia = militia * (1.0f / static_cast<float>(n));
    const illyria::sim::Rampart* rp = nullptr;
    float best = 1e30f;
    for (const illyria::sim::Rampart& r : rg.ramparts()) {
        const V3 q = toV3(r.centre);
        const float d = (q.x - militia.x) * (q.x - militia.x) + (q.y - militia.y) * (q.y - militia.y);
        if (!r.ramps.empty() && (d < best - 1 || (d < best + 1 && rp && r.ramps.size() > rp->ramps.size()))) {
            best = std::min(best, d);
            rp = &r;
        }
    }
    if (!rp) return 0;
    const V3 foot = toV3(rp->ramps.front().first), head = toV3(rp->ramps.front().second), centre = toV3(rp->centre);
    V3 dir{head.x - foot.x, head.y - foot.y, 0};
    dir = dir * (1.0f / dir.length());
    V3 in{-dir.y, dir.x, 0};
    if (in.dot(V3{centre.x - head.x, centre.y - head.y, 0}) < 0) in = in * -1.0f;
    const float half = static_cast<float>(rp->halfThick.toDouble());
    const V3 walk = head - in * (half + 1.5f);
    const V3 c = foot + (head - foot) * 0.5f;
    int sent = 0, archers = 0;
    for (const illyria::game::Squad& s : app->battle->squads()) {
        if (s.owner == illyria::game::Battle::kPlayer) continue;
        if (s.type == illyria::sim::UnitType::LightInfantry)
            for (illyria::sim::EntityId id : s.members) {
                const float side = sent % 2 ? 1.0f : -1.0f;
                app->battle->testMove(id, walk + dir * side * (6.0f + 1.5f * static_cast<float>(sent / 2)));
                ++sent;
            }
        if (s.type == illyria::sim::UnitType::Archers)
            for (illyria::sim::EntityId id : s.members) {
                const V3 p = toV3(app->battle->world().findUnit(id)->pos);
                if (archers < 2 && (p - walk).length() < 16) {
                    app->battle->testMove(id, walk - dir * ((p - walk).dot(dir) > 0 ? 18.0f : -18.0f));
                    ++archers;
                }
            }
    }
    app->introStartMs = -1;
    app->camera.lookAt(c.x + in.x * 4, c.y + in.y * 4, distance);
    app->camera.rotate(yaw + std::atan2(-in.y, -in.x) - app->camera.yaw());
    return 1;
}
// Test hook: march a squad to a spot on a road 200-320 m off whose straight
// way lies mostly over the fields (it should make for the road), and look on
// from above the middle of the way.
ILLYRIA_API int illyria_test_march_road(int squad, float distance) {
    if (!app || squad < 0 || squad >= static_cast<int>(app->battle->squads().size())) return 0;
    const illyria::game::Squad& sq = app->battle->squads()[static_cast<size_t>(squad)];
    V3 c{};
    int n = 0;
    for (illyria::sim::EntityId id : sq.members) {
        c = c + toV3(app->battle->world().units()[id - 1].pos);
        ++n;
    }
    if (n == 0) return 0;
    c = c * (1.0f / static_cast<float>(n));
    // Away from the enemy, so the march is not a charge.
    V3 foe{};
    int foes = 0;
    for (const illyria::sim::Unit& u : app->battle->world().units()) {
        if (u.owner == sq.owner || !u.alive()) continue;
        foe = foe + toV3(u.pos);
        ++foes;
    }
    if (foes > 0) foe = foe * (1.0f / static_cast<float>(foes));
    const illyria::sim::Region& rg = app->battle->region();
    const auto ground =[&](const V3& p) { return rg.groundAt(illyria::sim::Fixed::fromRatio(static_cast<int64_t>(p.x * 1000), 1000), illyria::sim::Fixed::fromRatio(static_cast<int64_t>(p.y * 1000), 1000)); };
    for (const illyria::sim::Polyline& road : rg.roads()) {
        for (size_t k = 0; k + 1 < road.points.size(); ++k) {
            const V3 a = toV3(road.points[k]), b = toV3(road.points[k + 1]);
            const int steps = static_cast<int>((b - a).length() / 8.0f) + 1;
            for (int i = 0; i < steps; ++i) {
                const V3 g = a + (b - a) * (static_cast<float>(i) / static_cast<float>(steps));
                const float d = V3{g.x - c.x, g.y - c.y, 0}.length();
                if (d < 200 || d > 320 || g.x < 40 || g.y < 40 || g.x > 984 || g.y > 984) continue;
                if (foes > 0 && (g.x - c.x) * (c.x - foe.x) + (g.y - c.y) * (c.y - foe.y) < 0) continue;
                if (ground(g) != illyria::sim::Ground::Road) continue;
                int onRoad = 0, wet = 0;
                for (int q = 0; q <= 40; ++q) {
                    const illyria::sim::Ground gr = ground(c + (g - c) * (static_cast<float>(q) / 40.0f));
                    onRoad += gr == illyria::sim::Ground::Road;
                    wet += gr == illyria::sim::Ground::DeepWater;
                }
                if (onRoad > 6 || wet > 0) continue;
                app->battle->selectSquad(squad);
                app->battle->orderMove(g);
                const V3 mid = (c + g) * 0.5f;
                app->introStartMs = -1;
                app->camera.lookAt(mid.x, mid.y, distance);
                return 1;
            }
        }
    }
    return 0;
}
ILLYRIA_API void illyria_set_camera(float x, float y, float distance, float yaw) {
    if (!app) return;
    app->introStartMs = -1;
    app->camera.lookAt(x, y, distance);
    app->camera.rotate(yaw - app->camera.yaw());
    app->camera.portrait(0, -1);
}
// Test hook: a portrait of the man nearest (x, y), of a point so far above his feet, from as near as this; `round` is the turn about
// him from straight before him (radians), `pitch` how far above level the view is.
ILLYRIA_API void illyria_portrait(float x, float y, float distance, float round, float up, float pitch) {
    if (!app || !app->battle) return;
    const auto& units = app->battle->world().units();
    float best = 1e9f;
    for (size_t i = 0; i < units.size(); ++i) {
        if (!units[i].alive()) continue;
        const V3 p = app->battle->unitPosition(static_cast<uint32_t>(i));
        const float d = V3{p.x - x, p.y - y, 0}.length();
        if (d >= best) continue;
        best = d;
        const float faces = std::atan2(static_cast<float>(units[i].facing.y.toDouble()), static_cast<float>(units[i].facing.x.toDouble()));
        illyria_set_camera(p.x, p.y, distance, faces + 3.14159265f + round);
    }
    app->camera.portrait(up, pitch, distance);
}

// The sky the battle is seen under (Renderer::setMood: 0 clear noon, 1 golden evening, 2 misty dawn, 3 storm, 4 snowfall,
// 5 moonlit night; -1: the one its place has). Returns "mood N name", the one now shown.
ILLYRIA_API const char* illyria_mood(int mood) {
    static char line[64];
    if (!app) return "mood -1 none";
    app->renderer.setMood(mood);
    std::snprintf(line, sizeof line, "mood %d %s", app->renderer.mood(), Renderer::moodName(app->renderer.mood()));
    return line;
}

// Test hook (screenshots): the camera at continent metres, not the battle window's.
ILLYRIA_API void illyria_set_camera_world(float x, float y, float distance, float yaw) {
    if (!app || !app->battle) return;
    const V3 o = app->battle->origin();
    illyria_set_camera(x - o.x, y - o.y, distance, yaw);
}

// Test hook: the camera close on the `nth` body that died this way (sim::DeathKind:
// 1 fell, 2 severed, 3 gibbed, 4 pierced, 5 charred); 0 if there is none.
ILLYRIA_API int illyria_view_death(int kind, int nth, float distance) {
    if (!app || !app->battle) return 0;
    for (const illyria::sim::Unit& u : app->battle->world().units()) {
        if (!u.present() || u.alive() || static_cast<int>(u.death.kind) != kind || nth-- > 0) continue;
        const V3 p = toV3(u.pos);
        illyria_set_camera(p.x, p.y, distance, app->camera.yaw());
        return 1;
    }
    return 0;
}

#ifdef ILLYRIA_DEV_HOOKS
// Test hook: moves the renderer's clock (the water's animation) on, to take pictures of it some seconds apart.
ILLYRIA_API void illyria_set_shader_time(double seconds) { shaderTimeSkew = seconds; }
#endif

// Test hook: build the close-up land around the camera at once (screenshots).
ILLYRIA_API void illyria_finish_detail() {
    if (app) app->renderer.finishDetail(*app->battle, app->camera);
}

// Graphics settings from the page: Renderer::Feature bits and a resolution cap.
// Purely cosmetic: the simulation never sees them.
ILLYRIA_API void illyria_set_graphics(int features, double maxPixelRatio) {
    if (!app) return;
    app->renderer.setFeatures(features);
    // "Full resolution" pins the device's own; otherwise the frame rate decides, up to 2.
    app->maxPixelRatio = std::clamp(maxPixelRatio, 0.5, kMaxPixelRatio);
    app->minPixelRatio = maxPixelRatio >= kMaxPixelRatio || !app->dynamicResolution ? app->maxPixelRatio : 1.0;
}
// Dynamic resolution on or off (Settings, Graphics); takes effect with the next illyria_set_graphics.
ILLYRIA_API void illyria_set_dynamic_resolution(int on) {
    if (app) app->dynamicResolution = on != 0;
}
ILLYRIA_API int illyria_graphics_preset(int level) {
    return level <= 0 ? Renderer::kLow : level == 1 ? Renderer::kMedium : Renderer::kHigh;
}

// Test hook: look down on the whole continent.
ILLYRIA_API void illyria_overview() {
    if (!app) return;
    app->introStartMs = -1;
    app->camera.rotate(kNorthUp - app->camera.yaw());
    const V3 o = app->battle->origin();
    app->camera.lookAt(illyria::sim::Continent::kWidth * 0.5f - o.x, illyria::sim::Continent::kHeight * 0.5f - o.y, kOverviewDistance);
}

// --- The minimap (the page draws it over a canvas from what these hand over) ---

// The land from above, north at the top: sea, water, and land shaded by its
// height and lit from the north-west, dark under the woods (the cover of the trees the battlefield is drawn with,
// Renderer::farForest, so the map and the view show the same forest); roads pale. Drawn once, a pixel to 22 m.
constexpr int kMiniW = 128, kMiniH = 160;
void buildMiniLand() {
    using illyria::sim::Fixed;
    App::ConquestView& cv = app->camp;
    const illyria::sim::Continent& land = cv.c->continent();
    std::vector<float> height(static_cast<size_t>(kMiniW) * kMiniH);
    std::vector<uint8_t> kind(height.size(), 0);  // 0 land, 1 sea, 2 fresh water, 3 road
    for (int j = 0; j < kMiniH; ++j)
        for (int i = 0; i < kMiniW; ++i) {
            const int64_t x = illyria::sim::Continent::kWidth * (2 * i + 1) / (2 * kMiniW);
            const int64_t y = illyria::sim::Continent::kHeight - illyria::sim::Continent::kHeight * (2 * j + 1) / (2 * kMiniH);
            const illyria::sim::Continent::Sample smp = land.sample(Fixed::fromInt(x), Fixed::fromInt(y));
            const size_t at = static_cast<size_t>(j) * kMiniW + i;
            height[at] = static_cast<float>(smp.height.toDouble());
            if (smp.land.toDouble() < 0) kind[at] = 1;
            else if (smp.inLake || smp.inBasin || smp.riverDist.toDouble() < smp.riverHalfWidth.toDouble() + 6) kind[at] = 2;
            else if (smp.roadDist.toDouble() < 10) kind[at] = 3;
        }
    cv.miniLand.assign(height.size() * 4, 255);
    for (int j = 0; j < kMiniH; ++j)
        for (int i = 0; i < kMiniW; ++i) {
            const size_t at = static_cast<size_t>(j) * kMiniW + i;
            const auto h = [&](int di, int dj) { return height[static_cast<size_t>(std::clamp(j + dj, 0, kMiniH - 1)) * kMiniW + std::clamp(i + di, 0, kMiniW - 1)]; };
            // Lit from the north-west: higher to the south-east than to the north-west means facing the sun.
            const float lit = std::clamp(0.5f + (h(-1, -1) - h(1, 1)) * 0.03f, 0.0f, 1.0f);
            const float elev = std::clamp(height[at] / 120.0f, 0.0f, 1.0f);
            V3 c;
            if (kind[at] == 1) c = {0.10f, 0.22f, 0.34f};
            else if (kind[at] == 2) c = {0.20f, 0.40f, 0.58f};
            else {
                const V3 low{0.30f, 0.43f, 0.24f}, mid{0.48f, 0.44f, 0.28f}, high{0.74f, 0.72f, 0.68f};
                c = elev < 0.5f ? low + (mid - low) * (elev * 2) : mid + (high - mid) * ((elev - 0.5f) * 2);
                c = c * (0.62f + 0.7f * lit);
                // The cover over the pixel's 22 m: nine samples of the 8 m cover map.
                float cover = 0;
                const illyria::game::V3 origin = app->battle->origin();
                for (int k = 0; k < 9; ++k)
                    cover += app->renderer.farForest().densityAt(static_cast<float>(illyria::sim::Continent::kWidth * (2 * i + 1) / (2 * kMiniW)) - origin.x + static_cast<float>(k % 3 - 1) * 7.0f,
                                                                 static_cast<float>(illyria::sim::Continent::kHeight - illyria::sim::Continent::kHeight * (2 * j + 1) / (2 * kMiniH)) - origin.y + static_cast<float>(k / 3 - 1) * 7.0f);
                c = c + (V3{0.10f, 0.22f, 0.09f} * (0.62f + 0.5f * lit) - c) * std::clamp(cover / 9.0f * 2.0f, 0.0f, 0.85f);
                if (kind[at] == 3) c = c * 0.55f + V3{0.78f, 0.7f, 0.5f} * 0.45f;
            }
            for (int k = 0; k < 3; ++k) cv.miniLand[at * 4 + k] = static_cast<uint8_t>(std::clamp((&c.x)[k], 0.0f, 1.0f) * 255);
        }
}

// Map labels for the page to draw: one line per visible label,
// "kind|colour|x|y|town|name" in CSS pixels (town: the city's number, for a tap on its marker, else -1). Kinds: 0 city,
// 1 capital, 2 ruin, 3 temple, 4 sage, 5 realm, 6 landmark. Which appear depends on the zoom.
ILLYRIA_API const char* illyria_labels() {
    if (!app) return "";
    std::string& out = app->labels;
    out.clear();
    const Camera& cam = app->camera;
    const float d = cam.distance();
    if (d < 400) return out.c_str();
    const illyria::sim::Continent& c = app->battle->continent();
    const V3 o = app->battle->origin();
    char buf[160];
    // Every label of the frame is collected, then thinned (below): names that would print over another label, a town's
    // marker or an army's box are left off, the least important first, so the map reads at any zoom. A marker is never
    // dropped (it is the tap on its town), only its name.
    struct Entry {
        int kind, town;
        V3 colour;
        float px, py, priority;
        std::string name;
        bool yields = false;  // a port's: it moves aside for the flag of the army that stands by it
    };
    std::vector<Entry> entries;
    const auto add = [&](int kind, const V3& colour, const illyria::sim::Vec3& at, const std::string& name, int town = -1, float priority = 0) {
        // (What stands on land nobody of his has seen has no name on the map.)
        if (app->camp.on && app->camp.c->fog() && app->camp.c->sightAt(app->camp.c->localSide(), static_cast<float>(at.x.toDouble()), static_cast<float>(at.y.toDouble())) == illyria::sim::Conquest::Sight::Dark) return;
        V3 p = toV3(at) - V3{o.x, o.y, 0};
        p.z = app->battle->heightAt(p.x, p.y) + 10;
        float px, py;
        if (!cam.project(p, px, py)) return;
        px /= app->pixelRatio;
        py /= app->pixelRatio;
        // A town's marker stands above its men's dots, never over them (a dot reaches dotReachPx from his place; the marker is 12 px).
        if (kind <= 1) py -= app->renderer.dotReachPx() / app->pixelRatio + 8.0f;
        if (px < -80 || py < -40 || px > cam.width() / app->pixelRatio + 80 || py > cam.height() / app->pixelRatio + 40) return;
        entries.push_back({kind, town, colour, px, py, priority, name});
    };
    for (size_t ci = 0; ci < c.cities().size(); ++ci) {
        const auto& city = c.cities()[ci];
        // In the conquest, cities fly the colours of whoever holds them now, as far as the viewer knows.
        const uint8_t owner = app->camp.on ? app->camp.c->knownOwner(app->camp.c->localSide(), static_cast<int32_t>(ci)) : city.owner;
        if (!city.capital && d > 2000) {
            add(0, factionColor(owner), city.pos, "", static_cast<int>(ci));  // a marker only
            continue;
        }
        add(city.capital ? 1 : 0, factionColor(owner), city.pos, city.name, static_cast<int>(ci), (city.capital ? 100.0f : 60.0f) + static_cast<float>(city.radius.toDouble()) * 0.05f);
    }
    if (d < 2000) {
        for (size_t k = 0; k < c.sites().size(); ++k) {
            const auto& site = c.sites()[k];
            // In the conquest, a ruin whose guardian is slain lies empty.
            const bool explored = app->camp.on && site.kind == illyria::sim::Continent::Site::Kind::Ruin && app->camp.c->sites()[k].searched;
            // A ruin that is fought for, once his men have seen it: what keeps it, or that only its treasure is left.
            std::string name = explored ? site.name + " (explored)" : site.name;
            V3 colour = explored ? V3{0.6f, 0.6f, 0.6f} : V3{1, 1, 1};
            if (const illyria::sim::Conquest::Place* p = app->camp.on && !explored ? app->camp.c->ruinAt(static_cast<int32_t>(k)) : nullptr; p && (p->found >> app->camp.c->localSide() & 1)) {
                const int32_t guard = app->camp.c->sites()[k].guardian;
                const bool held = p->stack || p->wave < illyria::sim::Conquest::ruinWaves(guard);
                name += held ? std::string(": ") + illyria::sim::Conquest::ruinGuard(guard) : ": cleared, unclaimed";
                colour = held ? V3{1.0f, 0.62f, 0.5f} : V3{1.0f, 0.86f, 0.5f};
            }
            add(2 + static_cast<int>(site.kind), colour, site.pos, name, -1,
                site.kind == illyria::sim::Continent::Site::Kind::Ruin ? 20.0f : 35.0f);
        }
    }
    // The conquest's outpost towers (kind 7), in the colours of whoever holds their land.
    if (app->camp.on && d < 2000) {
        const illyria::sim::Conquest& cc = *app->camp.c;
        for (const illyria::sim::Conquest::Outpost& op : cc.outposts()) {
            const uint8_t w = cc.hexes()[static_cast<size_t>(op.hex)].owner;
            const illyria::sim::Vec3 at{illyria::sim::Fixed::fromInt(illyria::sim::Conquest::centre(op.cx)),
                                        illyria::sim::Fixed::fromInt(illyria::sim::Conquest::centre(op.cy)), {}};
            add(7, w < illyria::sim::Conquest::kNeutral ? factionColor(w) : V3{0.85f, 0.85f, 0.85f}, at, d < 1000 && !op.name.empty() ? op.name + " tower" : "", -1, 30.0f);
        }
    }
    // The places of the wild his men have found, till there is nothing left in them (kind 6, a plain name).
    if (app->camp.on && d < 2667) {
        const illyria::sim::Conquest& cc = *app->camp.c;
        using P = illyria::sim::Conquest::Place;
        for (const P& p : cc.places()) {
            if (p.kind == P::Kind::Ruin) continue;  // (a site of the land, named above)
            if (!(p.found >> cc.localSide() & 1) || p.taken) continue;
            std::string n = illyria::sim::Conquest::placeName(p.kind);
            n[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(n[0])));
            const bool dry = cc.tick() < p.dry;
            if (dry) n += ", dry for " + std::to_string((p.dry - cc.tick()) / static_cast<uint32_t>(illyria::sim::Conquest::kTicksPerDay) + 1) + " days";
            else if (p.stack) n += ", guarded";
            const V3 colour = dry ? V3{0.6f, 0.6f, 0.6f} : p.kind == P::Kind::Well ? V3{0.62f, 1.0f, 0.75f} : p.stack ? V3{1.0f, 0.62f, 0.5f} : V3{1.0f, 0.86f, 0.5f};
            add(6, colour, {illyria::sim::Fixed::fromRatio(p.x, 1000), illyria::sim::Fixed::fromRatio(p.y, 1000), {}}, n, -1, 55.0f);
        }
    }
    // The ports, by whose they are (a plain name in his colour): the player's own from the first, another's once his men have seen its shore.
    if (app->camp.on && d < 2667)
        for (const illyria::sim::Conquest::Port& p : app->camp.c->ports()) {
            const size_t before = entries.size();
            add(6, factionColor(p.side), {illyria::sim::Fixed::fromRatio(p.x, 1000), illyria::sim::Fixed::fromRatio(p.y, 1000), {}}, app->camp.c->portName(p), -1, 58.0f);
            if (entries.size() > before) entries.back().yields = true;
        }
    // Old battlefields: whose dead lie unburied, and whether they stir (kind 6, a plain name).
    if (app->camp.on && d < 1400) {
        const illyria::sim::Conquest& cc = *app->camp.c;
        for (const illyria::sim::Conquest::Field& f : cc.fields()) {
            if (!f.stack && !f.woke && illyria::sim::Conquest::torment(f) < illyria::sim::Conquest::kWakeLeast) continue;
            const auto unrest = cc.unrest(f);
            std::string n = std::to_string(f.lie.size());
            const auto lost = std::count_if(f.lie.begin(), f.lie.end(), [](const auto& o) { return o.lost; });
            const auto blown = std::count_if(f.lie.begin(), f.lie.end(), [](const auto& o) { return o.blown && !o.lost; });
            if (blown) n += ", " + std::to_string(blown) + " blown apart";
            if (lost) n += ", " + std::to_string(lost) + " lost to the water";
            const illyria::sim::Vec3 at{illyria::sim::Fixed::fromRatio(f.x, 1000), illyria::sim::Fixed::fromRatio(f.y, 1000), {}};
            if (unrest == illyria::sim::Conquest::Unrest::Risen) add(6, {0.62f, 1.0f, 0.86f}, at, "The dead walk", -1, 70.0f);
            else if (unrest == illyria::sim::Conquest::Unrest::Uneasy) add(6, {0.95f, 0.72f, 0.4f}, at, "Restless dead: " + n, -1, 65.0f);
            else add(6, {0.8f, 0.78f, 0.72f}, at, "Unburied dead: " + n, -1, 25.0f);
        }
    }
    for (const auto& l : c.labels()) {
        if (l.kind == 0 && d > 667) add(5, {1, 1, 1}, l.pos, l.name, -1, 50.0f);
        else if (l.kind != 0 && l.kind != 4 && d > 450 && d < 2667) add(6, {1, 1, 1}, l.pos, l.name, -1, 40.0f);
    }
    // Thinning. Text is about 0.6 of its height wide a letter (the page's 14 px capital, 22 px realm, 11 px the rest).
    struct Box {
        float x0, y0, x1, y1;
    };
    const auto overlaps = [](const Box& a, const Box& b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; };
    std::vector<Box> taken;
    for (const Entry& e : entries)
        if (e.kind <= 1 || e.kind == 7) taken.push_back({e.px - 6, e.py + 1, e.px + 5.5f, e.py + 15});  // every marker keeps its square
    std::vector<Box> flags;
    if (app->camp.on) {  // and every army its flag (the native HUD's box, 18 x 14 about the stack's point, with its ring)
        const illyria::sim::Conquest& cc = *app->camp.c;
        for (const illyria::sim::Conquest::Stack& st : cc.stacks()) {
            if (st.armies.empty()) continue;
            V3 p = stackPosition(cc, st);
            if (!cc.canSee(cc.localSide(), st.owner, p.x + o.x, p.y + o.y)) continue;
            p.z += 30;
            float px, py;
            if (!cam.project(p, px, py)) continue;
            px /= app->pixelRatio;
            py /= app->pixelRatio;
            flags.push_back({px - 12, py - 11, px + 12, py + 9});
        }
    }
    std::vector<size_t> order(entries.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return entries[a].priority > entries[b].priority; });
    for (const size_t i : order) {
        Entry& e = entries[i];
        if (e.name.empty()) continue;
        const float size = e.kind == 1 ? 14.0f : e.kind == 5 ? 22.0f : 11.0f;
        const float w = static_cast<float>(e.name.size()) * size * (e.kind == 5 ? 0.78f : 0.62f) + 8.0f;
        if (e.yields)  // (below the flag, then above it, then to the left of its own place)
            for (const auto& [dx, dy] : {std::pair{0.0f, 0.0f}, {0.0f, 20.0f}, {0.0f, -24.0f}, {-w - 12.0f, 0.0f}}) {
                const Box at{e.px + dx + 6, e.py + dy + 1, e.px + dx + 6 + w, e.py + dy + 3 + size + 2};
                if (std::any_of(flags.begin(), flags.end(), [&](const Box& t) { return overlaps(at, t); }) || std::any_of(taken.begin(), taken.end(), [&](const Box& t) { return overlaps(at, t); })) continue;
                e.px += dx, e.py += dy;
                break;
            }
        const Box b{e.px + 6, e.py + 1, e.px + 6 + w, e.py + 3 + size + 2};
        bool clear = true;
        for (const Box& t : taken) {
            // (a town's own marker is the square at its left: its name is clear of it by the 6 px)
            if (overlaps(b, t)) {
                clear = false;
                break;
            }
        }
        if (e.kind > 1 && e.kind != 7)  // (a town's name outranks an army's flag; the lesser names keep clear of them)
            for (const Box& t : flags) clear = clear && !overlaps(b, t);
        if (clear) {
            taken.push_back(b);
        } else if (e.kind <= 1 || e.kind == 7) {
            e.name.clear();  // the marker stays, the name goes
        } else {
            e.kind = -1;  // not drawn
        }
    }
    for (const Entry& e : entries) {
        if (e.kind < 0) continue;
        std::snprintf(buf, sizeof buf, "%d|#%02x%02x%02x|%.0f|%.0f|%d|%s\n", e.kind, static_cast<int>(e.colour.x * 255),
                      static_cast<int>(e.colour.y * 255), static_cast<int>(e.colour.z * 255), e.px, e.py, e.town, e.name.c_str());
        out += buf;
    }
    return out.c_str();
}


// What the minimap shows: 0 nothing (the title), 1 the conquest's island, 2 a battle's field. The page and the
// desktop's overlay ask first, and again for the land when it changes.
ILLYRIA_API int illyria_minimap_kind() {
    if (!app || app->title) return 0;
    return app->camp.on ? 1 : 2;
}
constexpr int kBattleMiniSize = 128;
// The minimap's land, to the page (IllyriaMinimap.land): RGBA, rows from the north. A conquest's island, or the field.
ILLYRIA_API void illyria_minimap_land() {
    if (!app || app->title) return;
    if (app->camp.on) {
        if (app->camp.miniLand.empty()) buildMiniLand();
        // Under the fog: black where nobody has been, dim where nobody is.
        using C = illyria::sim::Conquest;
        std::vector<uint8_t> land = app->camp.miniLand;
        if (const C& c = *app->camp.c; c.fog())
            for (int j = 0; j < kMiniH; ++j)
                for (int i = 0; i < kMiniW; ++i) {
                    const C::Sight s = c.sightAt(c.localSide(), (static_cast<float>(i) + 0.5f) * static_cast<float>(illyria::sim::Continent::kWidth) / kMiniW,
                                                 (static_cast<float>(kMiniH - 1 - j) + 0.5f) * static_cast<float>(illyria::sim::Continent::kHeight) / kMiniH);
                    const int share = s == C::Sight::Seen ? 256 : s == C::Sight::Known ? 110 : 8;
                    for (size_t k = 0; k < 3; ++k) {
                        uint8_t& v = land[static_cast<size_t>(j * kMiniW + i) * 4 + k];
                        v = static_cast<uint8_t>(v * share / 256);
                    }
                }
        platform::minimapLand(land.data(), kMiniW, kMiniH);
        return;
    }
    const Battle& b = *app->battle;
    if (app->battleMiniLand.empty() || app->battleMiniFor != &b || b.world().tick() < app->battleMiniTick) {
        app->battleMiniLand = illyria::game::battleMinimapLand(b, kBattleMiniSize, kBattleMiniSize);
        app->battleMiniFor = &b;
    }
    app->battleMiniTick = b.world().tick();
    platform::minimapLand(app->battleMiniLand.data(), kBattleMiniSize, kBattleMiniSize);
}
// The minimap's contents, a line each, in metres from the map's south-west corner (minimap.h):
//   m|width|height          the map's size
//   t|x|y|colour|capital    every town, in its holder's colour (a conquest)
//   s|x|y|kind              every ruin (0), temple (1) and sage (2) (a conquest)
//   k|colour|x|y|count      a heap of soldiers too close to tell apart: a heat blob
//   d|colour|x|y            a soldier (or two) standing apart, a point
//   f|x|y|men               men fighting there now (the page glows it)
// Only what the viewer is allowed to see (Conquest::canSee; a battle's Battle::sees).
ILLYRIA_API const char* illyria_minimap() {
    if (!app || app->title) return "";
    if (app->camp.on) {
        app->camp.mini = minimapText(*app->camp.c, app->camp.c->localSide());
        return app->camp.mini.c_str();
    }
    app->battleMini = illyria::game::battleMinimapText(*app->battle);
    return app->battleMini.c_str();
}
// The ground the camera sees, as four corners in the map's metres (top left,
// top right, bottom right, bottom left of the screen), "x,y x,y x,y x,y"; "" if the sky shows.
ILLYRIA_API const char* illyria_minimap_view() {
    static char buf[160];
    buf[0] = 0;
    if (!app || app->title) return buf;
    const V3 o = app->camp.on ? app->battle->origin() : V3{};
    const float w = app->camera.width(), h = app->camera.height();
    const float corners[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
    int n = 0;
    for (const auto& c : corners) {
        V3 hit;
        // The corners that look at the sky are brought down to the horizon's ground.
        float py = c[1];
        bool ok = app->camera.pickGround(c[0], py, hit);
        for (int tries = 0; !ok && tries < 24; ++tries) ok = app->camera.pickGround(c[0], py += h * 0.04f, hit);
        if (!ok) return buf;
        n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "%s%.0f,%.0f", n ? " " : "", hit.x + o.x, hit.y + o.y);
    }
    return buf;
}
// A tap on the minimap: the camera over that point, as high as it was.
ILLYRIA_API void illyria_minimap_look(float x, float y) {
    if (!app || app->title) return;
    app->introStartMs = -1;
    if (app->camp.on) {
        const V3 o = app->battle->origin();
        app->camera.lookAt(x - o.x, y - o.y, app->camera.distance());
    } else {
        const float size = Battle::kWorldSize;
        app->camera.lookAt(std::clamp(x, 0.0f, size), std::clamp(y, 0.0f, size), app->camera.distance());
    }
}
// Test hook: how many soldiers the conquest holds, how many are drawn themselves and
// as dots, and what laying them out and drawing a frame cost (milliseconds, smoothed).
ILLYRIA_API const char* illyria_conquest_map_stats() {
    static char buf[200];
    buf[0] = 0;
    if (!app || !app->camp.on) return buf;
    std::snprintf(buf, sizeof buf, "{\"soldiers\":%zu,\"menInWorld\":%d,\"near\":%zu,\"dots\":%d,\"layoutMs\":%.3f,\"drawMs\":%.3f}",
                  app->camp.men.size(), app->camp.c->menInWorld(), app->renderer.mapNear(), app->renderer.mapDots(),
                  app->camp.layoutMs, app->drawMs);
    return buf;
}

// The conquest: start it (0: Easy computer lords, 1: Hard), give orders, and read its state.
ILLYRIA_API void illyria_conquest_start(int hard) {
    if (app) startConquest(hard != 0, app->camp.setup);
    if (app) app->title = false;
}
// Test hook: the 3D siege's capture point stormed (the title's set battle).
ILLYRIA_API void illyria_test_finale() {  // the Long Walk's last castle fallen silent and the boy found, at once (the play script's `lab finale`)
    if (app && !app->camp.on) app->battle->testFinale();
}
ILLYRIA_API void illyria_test_storm() {
    if (app && !app->camp.on) app->battle->testStorm();
}
// Heroes: search the ruin (or sage) the selected stack stands on, or be
// blessed at a temple; take or turn down a hero offering their sword.
ILLYRIA_API int illyria_conquest_search() {
    if (!app || !app->camp.on) return 0;
    const uint32_t stack = app->battle->selectedStack();
    if (!app->camp.c->canSearch(stack)) return 0;
    submitOrder(illyria::sim::Conquest::Order::Kind::Search, stack);
    return 1;
}
// The selected stack buries the dead picked out; with none picked out, those about it are.
ILLYRIA_API int illyria_conquest_bury() {
    if (!app || !app->camp.on) return 0;
    const uint32_t stack = app->battle->selectedStack();
    const illyria::sim::Conquest::Stack* s = app->camp.c->findStack(stack);
    if (!s) return 0;
    if (app->camp.bodies.empty()) return app->camp.bodies = bodiesHere(*s), !app->camp.bodies.empty();
    illyria::sim::Conquest::Order o;
    o.kind = illyria::sim::Conquest::Order::Kind::Bury;
    o.side = app->camp.c->localSide();
    o.stack = stack;
    for (uint32_t man : app->camp.bodies)
        if (app->camp.c->canBury(stack, man)) o.dead.push_back(man);
    if (o.dead.empty()) return 0;
    app->camp.c->submit(o);
    app->camp.bodies.clear();
    return 1;
}
// The nearest priest or hero (a selected one first) goes to the frozen town's well and blesses it.
ILLYRIA_API int illyria_conquest_bless(int town) {
    return app && app->camp.on && town >= 0 && app->battle->orderBless(static_cast<size_t>(town)) ? 1 : 0;
}
// A man of the selected stack goes to the door of the ruin's tomb and opens it.
ILLYRIA_API int illyria_conquest_open_tomb() {
    if (!app || !app->camp.on) return 0;
    const uint32_t stack = app->battle->selectedStack();
    const auto* p = app->camp.c->tombFor(stack);
    if (!p || p->opener == app->camp.c->localSide()) return 0;
    submitOrder(illyria::sim::Conquest::Order::Kind::OpenTomb, stack);
    return 1;
}
ILLYRIA_API int illyria_conquest_hire(int accept) {
    if (!app || !app->camp.on) return 0;
    if (!app->camp.c->offer(app->camp.c->localSide()).open) return 0;
    submitOrder(illyria::sim::Conquest::Order::Kind::Hire, 0, accept != 0);
    return 1;
}
ILLYRIA_API void illyria_conquest_produce(int city, int option) {
    if (app && app->camp.on) submitOrder(illyria::sim::Conquest::Order::Kind::Produce, 0, city, option);
}
// A town trains an option with the fire option (light cavalry with Molotovs, archers with fire arrows), paid with the
// squad; `on` 0: plain again. Nothing changes of a squad already paid for (Conquest::produceFire).
ILLYRIA_API void illyria_conquest_produce_fire(int city, int option, int on) {
    if (!app || !app->camp.on || city < 0 || city >= static_cast<int>(app->camp.c->cities().size())) return;
    if (app->camp.c->cities()[static_cast<size_t>(city)].producing != option) submitOrder(illyria::sim::Conquest::Order::Kind::Produce, 0, city, option);
    submitOrder(illyria::sim::Conquest::Order::Kind::Fire, 0, city, on != 0);
}
// A squad standing in a town of ours is given the fire option, or its spent bottles or fire arrows are made up, for
// gold (Conquest::refit; the town's panel says the price: "refit" of each of its garrison's armies).
ILLYRIA_API void illyria_conquest_refit(int stack, int army) {
    if (app && app->camp.on && stack > 0 && army > 0) submitOrder(illyria::sim::Conquest::Order::Kind::Refit, static_cast<uint32_t>(stack), army);
}
// Where a city sends its new armies: start choosing (the next city tapped), or -1 to keep them home.
ILLYRIA_API void illyria_conquest_vector(int city, int choose) {
    if (!app || !app->camp.on) return;
    if (choose) app->camp.vectorFrom = city;
    else submitOrder(illyria::sim::Conquest::Order::Kind::VectorProduction, 0, city, -1), app->camp.vectorFrom = -1;
}
// Sends an army of the selected stack home for good (no more upkeep).
ILLYRIA_API void illyria_conquest_disband(int army) {
    if (!app || !app->camp.on) return;
    for (const Squad& q : app->battle->squads())
        if (q.army == static_cast<uint32_t>(army) && app->battle->controllable(q)) submitOrder(illyria::sim::Conquest::Order::Kind::Disband, q.stack, army);
}
// Boats: lay one down in the open city's port; board or leave one with the selected stack.
ILLYRIA_API void illyria_conquest_build_boat(int city) {
    if (app && app->camp.on) submitOrder(illyria::sim::Conquest::Order::Kind::BuildBoat, 0, city);
}
ILLYRIA_API void illyria_conquest_embark() {
    if (app && app->camp.on && app->battle->selectedStack()) submitOrder(illyria::sim::Conquest::Order::Kind::Embark, app->battle->selectedStack());
}
ILLYRIA_API void illyria_conquest_land() {
    if (app && app->camp.on && app->battle->selectedStack()) submitOrder(illyria::sim::Conquest::Order::Kind::Land, app->battle->selectedStack());
}
// A tap on a town's marker: the panel of the player's town, whatever is selected.
ILLYRIA_API void illyria_conquest_open_city(int city) {
    if (!app || !app->camp.on || city < 0 || city >= static_cast<int>(app->camp.c->cities().size())) return;
    const bool ours = app->camp.c->cities()[static_cast<size_t>(city)].owner == app->camp.c->localSide();
    if (app->camp.vectorFrom >= 0) return sendNewArmiesTo(ours ? city : -1);
    if (!ours) return;
    app->camp.house = -1;
    if (!pickStackIn(city)) app->camp.city = city;
}
ILLYRIA_API void illyria_conquest_close_city() {
    if (app) app->camp.city = app->camp.house = -1;
}
// The building picked becomes `trade`, or goes on along `branch`; whoever is selected does the work, else the town's idle men.
// (illyria_conquest_state's "tree" says what can be had.)
ILLYRIA_API void illyria_conquest_build(int trade, int branch) {
    if (!app || !app->camp.on || app->camp.city < 0) return;
    const int32_t house = pickedHouse(app->camp.city, app->camp.house);
    if (house < -1) return;
    illyria::sim::Conquest::Order o;
    o.kind = illyria::sim::Conquest::Order::Kind::Build;
    o.side = app->camp.c->localSide();
    o.a = app->camp.city;
    o.b = illyria::sim::Conquest::buildCode(house, static_cast<illyria::sim::Trade>(trade), branch);
    for (const Squad& q : app->battle->squads())
        if (app->battle->controllable(q))
            for (const auto id : q.members)
                if (app->battle->isSelected(id)) o.dead.push_back(id);
    app->camp.c->submit(o);
}
ILLYRIA_API void illyria_conquest_unbuild() {
    if (!app || !app->camp.on || app->camp.city < 0) return;
    if (const int32_t house = pickedHouse(app->camp.city, app->camp.house); house >= -1) submitOrder(illyria::sim::Conquest::Order::Kind::Unbuild, 0, app->camp.city, house);
}
ILLYRIA_API void illyria_conquest_pause() {
    if (app) app->camp.paused = !app->camp.paused;
}
ILLYRIA_API void illyria_conquest_speed() {
    if (app) app->camp.speed = app->camp.speed >= 8 ? 1 : app->camp.speed * 2;
}
ILLYRIA_API void illyria_conquest_select(unsigned id) {
    if (!app || !app->camp.on) return;
    app->battle->selectStack(id);
    if (const illyria::sim::Conquest::Stack* s = app->camp.c->findStack(id)) {
        const V3 p = stackPosition(*app->camp.c, *s);
        app->camera.lookAt(p.x, p.y, std::min(app->camera.distance(), kStackView));
    }
}
// The time (in the conquest's hundredths of a tick) a marching stack still has to go. The sim's own reckoning (timeLeft) is
// the route from the stack's cell, and it is closed when the cell the men have walked to is not next to the route's first
// step (the men run ahead of or beside the grid's steps in the one world): then it is the route's own steps summed, and the
// way from the men to its first step at the pace of the route's average step.
static int32_t marchTimeLeft(const illyria::sim::Conquest& c, const illyria::sim::Conquest::Stack& s) {
    using C = illyria::sim::Conquest;
    const int32_t left = c.timeLeft(s);
    if (left != C::kClosed || s.path.empty()) return left;
    int64_t total = 0;
    for (size_t i = 0; i + 1 < s.path.size(); ++i) {
        const int32_t step = c.stepTime(s, s.path[i].first, s.path[i].second, s.path[i + 1].first, s.path[i + 1].second);
        if (step == C::kClosed) return C::kClosed;
        total += step;
    }
    const int64_t legs = static_cast<int64_t>(s.path.size()) - 1;
    const int64_t cells = std::max(std::abs(s.path[0].first - s.cx), std::abs(s.path[0].second - s.cy));
    if (legs > 0) total += total / legs * cells;
    else if (cells == 1) total = std::max<int64_t>(0, c.stepTime(s, s.cx, s.cy, s.path[0].first, s.path[0].second));
    return static_cast<int32_t>(std::min<int64_t>(total, C::kClosed - 1));
}

// What the building picked is, can become and trains ("tree" of illyria_conquest_state): where its roof is on the screen;
// "nodes", each {"to": trade, "branch", "step", "name", "line", "price", "state": built, doing, can, dear, closed or no,
// "why"}; "trains", the kinds of soldiers that are its own.
static void treeJson(std::string& s) {
    using C = illyria::sim::Conquest;
    using illyria::sim::Trade;
    using T = illyria::sim::UnitType;
    const App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    const C::CityState& cs = c.cities()[static_cast<size_t>(cv.city)];
    const int32_t house = pickedHouse(cv.city, cv.house);
    if (house < -1 || cs.owner != c.localSide()) return;
    const uint8_t me = c.localSide();
    const illyria::sim::Continent::City& town = c.continent().cities()[static_cast<size_t>(cv.city)];
    const C::Site3 at = c.siteOf(cv.city, house);
    const V3 o = app->battle->origin();
    V3 top{static_cast<float>(at.x) / 1000 - o.x, static_cast<float>(at.y) / 1000 - o.y, 0};
    top.z = app->battle->heightAt(top.x, top.y) + static_cast<float>((house < 0 ? town.castle.keepHeight : town.castle.houses[static_cast<size_t>(house)].height).toDouble()) + 1.5f;
    float x = 0, y = 0;
    if (!app->camera.project(top, x, y)) return;
    const C::Building* b = c.buildingAt(cv.city, house);
    const Trade trade = b ? b->trade : Trade::House;
    char buf[400];
    std::snprintf(buf, sizeof buf, ",\"tree\":{\"x\":%.1f,\"y\":%.1f,\"trade\":%d,\"name\":\"%s\",\"line\":\"%s\",\"undo\":%d,\"undoes\":\"%s\",\"working\":%s", x / app->pixelRatio, y / app->pixelRatio,
                  static_cast<int>(trade), illyria::sim::tradeName(trade), illyria::sim::tradeLine(trade), c.canUnbuild(me, cv.city, house) ? c.unbuildGold(cv.city, house) : -1,
                  !b ? "" : b->working ? "Stop the work" : b->step > 0 ? "Undo the branch" : "Make it a house again", b && b->working ? "true" : "false");
    s += buf;
    if (b && b->working) {
        const int32_t whole = c.workNeeded(cv.city, *b);
        // Nobody at it yet, but men with their way to it: they are coming.
        int coming = 0;
        if (b->hands == 0) {
            const C::Site3 w = c.siteOf(cv.city, house);
            const double near = 6.0 + static_cast<double>(std::max(w.hx, w.hy)) / 1000.0 * 1.45;
            const V3 o = app->battle->origin();
            for (const auto& u : app->battle->world().units())
                coming += u.alive() && u.owner == me && u.hasMoveTarget && std::hypot(u.moveTarget.x.toDouble() + o.x - static_cast<double>(w.x) / 1000.0, u.moveTarget.y.toDouble() + o.y - static_cast<double>(w.y) / 1000.0) < near;
        }
        std::snprintf(buf, sizeof buf, ",\"coming\":%d,\"share\":%d,\"hands\":%d,\"left\":%d", coming, 100 * b->work / whole, b->hands, b->hands ? ((whole - b->work) / b->hands + illyria::sim::kTicksPerSecond - 1) / illyria::sim::kTicksPerSecond : 0);
        s += buf;
    }
    s += ",\"nodes\":[";
    bool first = true;
    const auto node = [&](Trade to, int32_t branch, int32_t step, const char* name, const char* line, int32_t price) {
        std::string why;
        const bool built = b && b->made && branch > 0 && b->branch == branch && b->step >= step;
        const bool doing = b && b->working && (b->made ? b->next == branch && b->step + 1 == step : branch == 0);
        const bool gone = b && b->step > 0 && branch > 0 && b->branch != branch;
        const bool later = b && !built && step == 2 && !(b->branch == branch && b->step == 1);  // (the first step comes first)
        if (later && !town.walled) why = "Only a walled town can build this";
        const bool can = !built && !doing && !gone && !later && c.canBuild(me, cv.city, house, to, branch, &why);
        const char* state = built ? "built" : doing ? "doing" : gone ? "closed" : can ? "can" : later ? "later" : why == "Not enough gold" ? "dear" : "no";
        std::snprintf(buf, sizeof buf, "%s{\"to\":%d,\"branch\":%d,\"step\":%d,\"name\":\"%s\",\"line\":\"%s\",\"price\":%d,\"state\":\"%s\",\"why\":\"%s\"}", first ? "" : ",", static_cast<int>(to), branch, step, name, line,
                      price, state, can || built || doing ? "" : gone ? "Closed: this building went another way" : why.c_str());
        s += buf;
        first = false;
    };
    if (!b || !b->made) {
        for (int32_t t = static_cast<int32_t>(Trade::Range); t < illyria::sim::kTrades; ++t)
            if (!b || b->trade == static_cast<Trade>(t)) node(static_cast<Trade>(t), 0, 0, illyria::sim::tradeName(static_cast<Trade>(t)), illyria::sim::tradeLine(static_cast<Trade>(t)), illyria::sim::tradePrice(static_cast<Trade>(t)));
    } else {
        for (int32_t k = 1; k <= illyria::sim::branchesOf(trade); ++k)
            for (int32_t step = 1; step <= 2; ++step) {
                const illyria::sim::TreeStep& st = illyria::sim::treeStep(trade, k, step);
                node(trade, k, step, st.name, st.line, c.stepPrice(cv.city, trade, k, step));
            }
    }
    s += "],\"trains\":[";
    first = true;
    for (size_t k = 0; b && b->made && k < cs.options.size(); ++k) {
        const C::Option& op = cs.options[k];
        const Trade of = op.type == T::Archers ? Trade::Range : op.type == T::LightCavalry || op.type == T::HeavyCavalry ? Trade::Stables : op.type == T::HeavyInfantry || op.type == T::Pikemen ? Trade::Smithy
                         : op.type == T::DwarfGrenadier || op.type == T::Catapult ? Trade::Workshop : Trade::Barracks;
        if (of != trade) continue;
        const int pace = town.capital ? 2 : 1, half = op.left <= 0 && c.stepAt(cv.city, Trade::Barracks, illyria::sim::kMuster) > 0 ? 2 : 1;
        std::snprintf(buf, sizeof buf, "%s{\"option\":%zu,\"type\":\"%s\",\"cost\":%d,\"days\":%d,\"on\":%s,\"share\":%d,\"levy\":%d}", first ? "" : ",", k, illyria::sim::unitTypeName(op.type), op.cost,
                      (op.days + pace * half - 1) / (pace * half), cs.producing == static_cast<int32_t>(k) ? "true" : "false", cs.producing == static_cast<int32_t>(k) ? 100 * cs.progress / std::max(1, op.days) : 0, std::max(0, op.left));
        s += buf;
        first = false;
    }
    s += "]}";
}

// Everything the conquest HUD shows, as JSON: the day and the treasury, every
// banner on screen, the selected stack's armies and the open city's panel.
ILLYRIA_API const char* illyria_conquest_state() {
    using C = illyria::sim::Conquest;
    if (!app || !app->camp.on) return "{}";
    App::ConquestView& cv = app->camp;
    const C& c = *cv.c;
    std::string& s = cv.json;
    char buf[1024];
    const uint8_t me = c.localSide();
    // The stack the selection is of (Battle::selectedStack): its march, its boat, the site it stands on.
    const C::Stack* sel = c.findStack(app->battle->selectedStack());
    std::snprintf(buf, sizeof buf, "{\"day\":%u,\"gold\":%d,\"cities\":%d,\"speed\":%d,\"paused\":%s,\"winner\":%d,\"lost\":%s,\"selected\":%u,\"hard\":%s,\"stacks\":[",
                  c.day() + 1, c.sides()[me].gold, c.citiesOwned(me), cv.speed, cv.paused ? "true" : "false", c.winner(), !c.sides()[me].alive || (c.winner() != 0 && c.winner() - 1 != static_cast<int32_t>(me)) ? "true" : "false", sel ? sel->id : 0,
                  cv.hard ? "true" : "false");
    s = buf;
    if (c.winner() != 0 || !c.sides()[me].alive) {  // whose Illyria is: the winner, or the lord with the most towns
        int32_t who = c.winner() - 1, most = 0;
        for (uint8_t k = 0; who < 0 && k < c.sides().size(); ++k)
            if (k != me && c.sides()[k].alive && c.citiesOwned(k) > most) most = c.citiesOwned(k);
        for (uint8_t k = 0; who < 0 && most > 0 && k < c.sides().size(); ++k)
            if (k != me && c.sides()[k].alive && c.citiesOwned(k) == most) who = k;
        if (who >= 0 && who != me) s.insert(1, "\"victor\":\"" + c.sides()[static_cast<size_t>(who)].name + "\",");
    }
    bool first = true;
    for (const C::Stack& st : c.stacks()) {
        if (st.armies.empty()) continue;
        V3 p = stackPosition(c, st);
        if (!c.canSee(app->camp.c->localSide(), st.owner, p.x + app->battle->origin().x, p.y + app->battle->origin().y)) continue;
        // Its men mark it from near by; from high up, where they are specks, a small pennant does.
        const bool pennant = app->camera.distance() > 350;
        p.z += pennant ? 6 : 0;
        float px, py;
        if (!app->camera.project(p, px, py)) continue;
        px /= app->pixelRatio;
        py /= app->pixelRatio;
        if (px < -40 || py < -40 || px > app->camera.width() / app->pixelRatio + 40 || py > app->camera.height() / app->pixelRatio + 40) continue;
        int32_t strongest = 0, vets = 0, men = 0;
        bool hero = false;
        for (const illyria::sim::Army& a : st.armies) {
            men += a.soldiers;
            strongest = std::max(strongest, C::strength(a));
            hero = hero || a.hero();
            vets += !a.hero() && a.rank >= 2;  // veterans and elites
        }
        const V3 col = factionColor(st.owner);
        // Standing in a town while its banner goes up: the stack's flag says so.
        const int32_t town = c.cityAt(st.cx, st.cy);
        const int raising = st.path.empty() && town >= 0 && c.cities()[static_cast<size_t>(town)].banner == st.owner
                                ? 100 * c.cities()[static_cast<size_t>(town)].bannerProgress / C::kBannerFull : -1;
        std::snprintf(buf, sizeof buf, "%s{\"id\":%u,\"owner\":%d,\"x\":%.0f,\"y\":%.0f,\"strength\":%d,\"count\":%zu,\"men\":%d,\"hero\":%s,\"vets\":%d,\"moving\":%s,\"boat\":%s,\"raising\":%d,\"pennant\":%s,\"color\":\"#%02x%02x%02x\"}",
                      first ? "" : ",", st.id, st.owner, px, py, strongest, st.armies.size(), men, hero ? "true" : "false", vets,
                      st.path.empty() ? "false" : "true", st.boat ? "true" : "false", raising, pennant ? "true" : "false", static_cast<int>(col.x * 255),
                      static_cast<int>(col.y * 255), static_cast<int>(col.z * 255));
        s += buf;
        first = false;
    }
    // Banners going up over towns: where, whose, how far, and whether enemies near have stopped them.
    s += "],\"banners\":[";
    {
        bool any = false;
        const V3 o = app->battle->origin();
        const auto hex = [](const V3& col) {
            char h[8];
            std::snprintf(h, sizeof h, "#%02x%02x%02x", static_cast<int>(col.x * 255), static_cast<int>(col.y * 255), static_cast<int>(col.z * 255));
            return std::string(h);
        };
        for (size_t i = 0; i < c.cities().size(); ++i) {
            const C::CityState& cs = c.cities()[i];
            if (cs.banner == C::kNeutral || !c.seesCity(me, static_cast<int32_t>(i))) continue;
            const illyria::sim::Continent::City& town = c.continent().cities()[i];
            V3 at = toV3(town.pos) - V3{o.x, o.y, 0};
            at.z = app->battle->heightAt(at.x, at.y) + 10;
            float px, py;
            if (!app->camera.project(at, px, py)) continue;
            px /= app->pixelRatio;
            py /= app->pixelRatio;
            int32_t raisers = 0;
            for (const C::Stack& st : c.stacks())
                if (st.owner == cs.banner && st.cx == cs.cx && st.cy == cs.cy) raisers += static_cast<int32_t>(st.armies.size());
            std::snprintf(buf, sizeof buf,
                          "%s{\"city\":%zu,\"name\":\"%s\",\"x\":%.0f,\"y\":%.0f,\"p\":%d,\"by\":%d,\"owner\":%d,\"byColor\":\"%s\",\"ownerColor\":\"%s\","
                          "\"foes\":%d,\"raisers\":%d,\"byName\":\"%s\"}",
                          any ? "," : "", i, town.name.c_str(), px, py, 100 * cs.bannerProgress / C::kBannerFull, cs.banner, c.knownOwner(me, static_cast<int32_t>(i)),
                          hex(factionColor(cs.banner)).c_str(), hex(factionColor(c.knownOwner(me, static_cast<int32_t>(i)))).c_str(), c.bannerContest(static_cast<int32_t>(i), cs.banner),
                          raisers, c.sides()[cs.banner].name.c_str());
            s += buf;
            any = true;
        }
    }
    // No army of the local side stands anywhere (all destroyed, or sent home): the HUD says so and points at recruiting.
    bool noArmy = true;
    for (const C::Stack& st : c.stacks()) noArmy = noArmy && (st.owner != me || st.armies.empty());
    std::snprintf(buf, sizeof buf, "],\"land\":%d,\"landGold\":%d,\"noArmy\":%s", c.hexesHeld(me), c.hexesHeld(me) / C::kHexesPerGold, noArmy ? "true" : "false");
    s += buf;
    // The squads wholly selected that can be sent home (a hero cannot): the Disband button's.
    s += ",\"armies\":[";
    {
        bool any = false;
        for (const Squad& q : app->battle->squads()) {
            if (q.owner != me || q.type == illyria::sim::UnitType::Hero || !app->battle->controllable(q) || app->battle->squadSelection(q) != 2) continue;
            std::snprintf(buf, sizeof buf, "%s{\"id\":%u,\"name\":\"%s\",\"rare\":%s,\"rank\":%d}", any ? "," : "", q.army, q.name.c_str(),
                          q.rare ? "true" : "false", q.standing.rank);
            s += buf;
            any = true;
        }
    }
    s += "]";
    // The selected stack on the march: how long until it is there, in ticks (the page puts it in days and minutes).
    if (sel && !sel->path.empty()) {
        const int32_t left = marchTimeLeft(c, *sel);
        if (left != C::kClosed) {
            std::snprintf(buf, sizeof buf, ",\"march\":{\"ticks\":%d,\"perDay\":%d,\"perSecond\":%d}", (left + C::kTimeScale - 1) / C::kTimeScale, C::kTicksPerDay,
                          C::kTicksPerSecond);
            s += buf;
        }
    }
    // The forecast for where the selection is headed: the end of its march, or (men sent on their own feet, a town
    // near the keep) the place of the first order marker. Who stands there that is not ours (as far as we can see),
    // against the selection's own men, said in a word: one sentence for both HUDs.
    {
        // The armies selected, wherever they stand (an order given to men on their own feet splits a stack).
        bool any = false;
        int32_t ownMen = 0, fromX = -1, fromY = -1;
        for (const Squad& q : app->battle->squads()) {
            if (q.owner != me || !q.army || !app->battle->controllable(q) || app->battle->squadSelection(q) == 0) continue;
            for (const C::Stack& st : c.stacks())
                for (const illyria::sim::Army& a : st.armies)
                    if (st.owner == me && a.id == q.army) any = true, ownMen += a.soldiers, fromX = st.cx, fromY = st.cy;
        }
        int32_t gx = -1, gy = -1;
        if (any && sel && !sel->path.empty()) {
            gx = sel->path.back().first, gy = sel->path.back().second;
        } else if (any) {
            // (the middle of the places the selection is sent to; its men spread over a few cells)
            double sx = 0, sy = 0;
            int n = 0;
            for (const Battle::OrderMark& m : app->battle->orderMarks())
                if (m.opacity >= 0.99f) sx += m.pos.x, sy += m.pos.y, ++n;
            if (n > 0) {
                const V3 o = app->battle->origin();
                gx = C::cellOf(static_cast<int32_t>(sx / n + o.x)), gy = C::cellOf(static_cast<int32_t>(sy / n + o.y));
            }
        }
        int32_t foeMen = 0, foeArmies = 0;
        bool foe = false, seen = true;
        const int32_t aimX = gx, aimY = gy;
        if (gx >= 0)
            for (const C::Stack& o : c.stacks()) {
                // (a stack on the cell, or next to it: the men are sent to the green, not to the cell's middle)
                if (o.owner == me || o.armies.empty() || std::abs(o.cx - aimX) > 1 || std::abs(o.cy - aimY) > 1 || (o.cx == fromX && o.cy == fromY)) continue;
                foe = true;
                seen = seen && c.canSee(me, o.owner, static_cast<float>(C::centre(o.cx)), static_cast<float>(C::centre(o.cy)));
                gx = o.cx, gy = o.cy;
                for (const illyria::sim::Army& a : o.armies) foeMen += a.soldiers, ++foeArmies;
            }
        if (foe) {
            const int32_t at = c.cityAt(gx, gy);
            const char* place = at >= 0 ? c.continent().cities()[static_cast<size_t>(at)].name.c_str() : "There";
            char text[256];
            if (!seen) {
                std::snprintf(text, sizeof text, "%s: defenders not in sight", place);
            } else {
                // By numbers, men against men, the walls counting twice for the defenders (the Warlords dice, attackOdds, call a
                // handful of armies against a walled town "good" and the fight in the world is not so kind).
                const bool walled = at >= 0 && c.continent().cities()[static_cast<size_t>(at)].walled;
                const int64_t ratio = static_cast<int64_t>(ownMen) * 100 / std::max<int64_t>(1, static_cast<int64_t>(foeMen) * (walled ? 2 : 1));
                const char* verdict = ratio >= 250 ? "good" : ratio >= 140 ? "fair" : ratio >= 80 ? "even" : "poor";
                namespace ig = illyria::game;
                std::snprintf(text, sizeof text, "%s: %s in %s%s against your %s. Forecast: %s", place, ig::count(foeMen, "defender", "defenders").c_str(), ig::count(foeArmies, "army", "armies").c_str(),
                              walled ? " behind walls" : "", ig::count(ownMen, "man", "men").c_str(), verdict);
            }
            std::snprintf(buf, sizeof buf, ",\"forecast\":\"%s\"", text);
            s += buf;
        }
    }
    // The ruin, temple or sage the selected stack stands on, and whether it can search there.
    if (sel && sel->path.empty()) {
        const int32_t site = c.siteAt(sel->cx, sel->cy);
        if (site >= 0) {
            static const char* kKinds[] = {"ruin", "temple", "sage"};
            const C::SiteState& st = c.sites()[static_cast<size_t>(site)];
            bool hero = false;
            for (const illyria::sim::Army& a : sel->armies) hero = hero || a.hero();
            std::snprintf(buf, sizeof buf, ",\"site\":{\"name\":\"%s\",\"kind\":\"%s\",\"can\":%s,\"searched\":%s,\"hero\":%s}",
                          c.continent().sites()[static_cast<size_t>(site)].name.c_str(), kKinds[static_cast<int>(st.kind)],
                          c.canSearch(sel->id) ? "true" : "false", st.searched ? "true" : "false", hero ? "true" : "false");
            s += buf;
            // A ruin that is fought for: whether a band of it is out, more are to come, or it lies open to a hero.
            if (const C::Place* p = c.ruinAt(site); p && !p->taken) {
                s.pop_back();
                s += std::string(",\"ruin\":\"") + (p->stack ? p->open ? c.tick() < p->open + C::kDoorTicks ? "door" : "fight" : "guard" : p->open ? "open" : p->opener == c.localSide() ? "opening" : "tomb") + "\"}";
            }
        }
    }
    if (const C::Place* p = sel ? c.tombFor(sel->id) : nullptr; p && p->opener != c.localSide())
        s += ",\"tomb\":\"" + c.continent().sites()[static_cast<size_t>(p->site)].name + "\"";
    // The dead: how many are picked out to be buried, and whether the stack selected can get to them; how many lie about it
    // to be picked; how many it has still to bury.
    {
        size_t able = 0, left = 0, heads = 0;
        eachBody([&](const auto& d) { heads += d.blown && bodyMarked(d.man); });
        for (uint32_t man : app->camp.bodies) able += sel && c.canBury(sel->id, man);
        if (sel && sel->burying)
            for (const C::Field& f : c.fields())
                for (const C::Fallen& d : f.lie) left += d.by == sel->id;
        const size_t here = sel ? bodiesHere(*sel).size() : 0;
        if (!app->camp.bodies.empty() || here || left) {
            std::snprintf(buf, sizeof buf, ",\"dead\":{\"picked\":%zu,\"able\":%zu,\"stack\":%s,\"here\":%zu,\"left\":%zu,\"heads\":%zu}", app->camp.bodies.size(), able, sel ? "true" : "false", here, left, heads);
            s += buf;
        }
    }
    // Raising a banner: whether those selected may be sent to do it, and those half raised that he can see.
    if (app->battle->canOrderBanner()) s += ",\"canBanner\":true,\"bannerPrice\":" + std::to_string(C::kBannerPrice);
    s += ",\"poles\":[";
    {
        bool first = true;
        const V3 o = app->battle->origin();
        for (const C::LandBanner& b : c.landBanners()) {
            if (b.owner != c.localSide() || b.flying()) continue;
            V3 at{static_cast<float>(b.x) / 1000.0f - o.x, static_cast<float>(b.y) / 1000.0f - o.y, 0};
            at.z = app->battle->heightAt(at.x, at.y) + 9.0f;
            float x = 0, y = 0;
            if (!app->camera.project(at, x, y)) continue;
            std::snprintf(buf, sizeof buf, "%s{\"x\":%.1f,\"y\":%.1f,\"hands\":%d,\"share\":%d,\"left\":%d}", first ? "" : ",", x / app->pixelRatio, y / app->pixelRatio, b.hands,
                          100 * b.up / C::kBannerWork, b.hands ? ((C::kBannerWork - b.up) / b.hands + illyria::sim::kTicksPerSecond - 1) / illyria::sim::kTicksPerSecond : 0);
            s += buf;
            first = false;
        }
    }
    s += "]";
    // A town of his still under the frost, the nearest to where he looks: where its well stands on the screen, who could bless it.
    {
        const V3 o = app->battle->origin(), eye = app->camera.target();
        float best = 260.0f;
        int town = -1;
        V3 at;
        for (size_t i = 0; i < c.cities().size(); ++i) {
            illyria::sim::Vec3 well;
            if (!c.cities()[i].frozen || c.cities()[i].owner != c.localSide() || !c.continent().wellOf(i, well)) continue;
            const V3 w{static_cast<float>(well.x.toDouble()) - o.x, static_cast<float>(well.y.toDouble()) - o.y, static_cast<float>(well.z.toDouble()) + 3.0f};
            if (const float d = std::hypot(w.x - eye.x, w.y - eye.y); d < best) best = d, town = static_cast<int>(i), at = w;
        }
        if (town >= 0) {
            const auto& state = c.cities()[static_cast<size_t>(town)];
            bool any = false;
            for (const C::Stack& st : c.stacks())
                if (st.owner == c.localSide() && !st.boat && std::hypot(static_cast<float>(st.px) / 1000.0f - o.x - at.x, static_cast<float>(st.py) / 1000.0f - o.y - at.y) < 400.0f)
                    for (const illyria::sim::Army& a : st.armies) any = any || (C::canBless(a.type) && a.soldiers > 0);
            float x = 0, y = 0;
            const bool on = app->camera.project(at, x, y);
            std::snprintf(buf, sizeof buf, ",\"bless\":{\"town\":%d,\"name\":\"%s\",\"on\":%s,\"x\":%.1f,\"y\":%.1f,\"any\":%s,\"chosen\":%s,\"share\":%d,\"left\":%d}", town,
                          c.continent().cities()[static_cast<size_t>(town)].name.c_str(), on ? "true" : "false", x / app->pixelRatio, y / app->pixelRatio, any ? "true" : "false",
                          app->battle->selectionBlesses() ? "true" : "false", 100 * state.blessing / C::kBlessTicks,
                          (C::kBlessTicks - state.blessing + illyria::sim::kTicksPerSecond - 1) / illyria::sim::kTicksPerSecond);
            s += buf;
        }
    }
    static const char* kLights[] = {"", "dusk", "night", "dawn"};
    s += std::string(",\"light\":\"") + kLights[static_cast<int>(c.light())] + "\"";
    std::snprintf(buf, sizeof buf, ",\"sun\":%.4f", static_cast<double>(c.tick() % static_cast<uint32_t>(C::kSunTicks)) / C::kSunTicks);  // how far round the sun is: the dial
    s += buf;
    // A hero offering their sword.
    if (c.offer(me).open) {
        const C::Offer& o = c.offer(me);
        std::snprintf(buf, sizeof buf, ",\"offer\":{\"name\":\"%s\",\"price\":%d,\"city\":\"%s\",\"companion\":\"%s\",\"squads\":%d,\"level\":%d}", o.name.c_str(), o.price,
                      c.continent().cities()[static_cast<size_t>(o.city)].name.c_str(), o.companions ? illyria::sim::unitTypeName(o.companion) : "", o.companions, o.rank + 1);
        s += buf;
    }
    // The selected stack's boat, or the boat it could board here.
    if (sel) {
        if (const C::Boat* b = sel->boat ? c.findBoat(sel->boat) : nullptr) {
            std::snprintf(buf, sizeof buf, ",\"aboard\":{\"name\":\"%s\",\"count\":%zu,\"cap\":%d,\"canLand\":%s}", b->name.c_str(), sel->armies.size(),
                          C::kBoatCapacity, c.navigable(sel->cx, sel->cy) ? "true" : "false");
            s += buf;
        } else if (const C::Boat* p = c.boatInPort(c.cityAt(sel->cx, sel->cy)); p && p->owner == sel->owner) {
            std::snprintf(buf, sizeof buf, ",\"embark\":{\"name\":\"%s\",\"cap\":%d}", p->name.c_str(), C::kBoatCapacity);
            s += buf;
        }
    }
    if (cv.city >= 0) {
        const C::CityState& cs = c.cities()[static_cast<size_t>(cv.city)];
        int docked = 0;
        for (const C::Boat& b : c.boats()) docked += b.port == cv.city && !b.stack;
        // A capital drills two days in one (Conquest::newDay): the panel counts its days as they pass there.
        const bool capitalPace = c.continent().cities()[static_cast<size_t>(cv.city)].capital;
        std::snprintf(buf, sizeof buf,
                      ",\"city\":{\"index\":%d,\"name\":\"%s\",\"defense\":%d,\"income\":%d,\"producing\":%d,\"progress\":%d,\"fire\":%s,\"paid\":%s,"
                      "\"port\":%s,\"boatDays\":%d,\"boats\":%d,\"boatCost\":%d,\"boatTime\":%d,\"boatUpkeep\":%d,"
                      "\"vectorTo\":\"%s\",\"choosing\":%s,\"options\":[",
                      cv.city, c.continent().cities()[static_cast<size_t>(cv.city)].name.c_str(), cs.defense, c.pays(cv.city), cs.producing, capitalPace ? cs.progress / 2 : cs.progress,
                      cs.fire ? "true" : "false", cs.progress > 0 ? "true" : "false",
                      cs.port ? "true" : "false", cs.boatDays, docked, C::kBoatCost, C::kBoatDays, C::kBoatUpkeep,
                      cs.vectorTo >= 0 ? c.continent().cities()[static_cast<size_t>(cs.vectorTo)].name.c_str() : "",
                      cv.vectorFrom == cv.city ? "true" : "false");
        s += buf;
        for (size_t k = 0; k < cs.options.size(); ++k) {
            const C::Option& op = cs.options[k];
            std::snprintf(buf, sizeof buf, "%s{\"type\":\"%s\",\"days\":%d,\"cost\":%d,\"upkeep\":%d,\"strength\":%d,\"levy\":%d}", k ? "," : "",
                          illyria::sim::unitTypeName(op.type), capitalPace ? (op.days + 1) / 2 : op.days, op.cost, C::upkeep(op.type), illyria::sim::warlordsStrength(op.type), op.left);
            s += buf;
            if (illyria::sim::fireOption(op.type)) {  // (the fire option: its price over the squad's, and the screen's line for it)
                s.pop_back();
                std::snprintf(buf, sizeof buf, ",\"fire\":%d,\"fireName\":\"%s\",\"fireLine\":\"%s\"}", C::firePrice(op.type), illyria::sim::fireStoreName(op.type),
                              fireLine(op.type, C::firePrice(op.type)).c_str());
                s += buf;
            }
        }
        // The rare troops no city trains, and where each can be had.
        s += "],\"rare\":[";
        bool any = false;
        for (int k = 0; k < illyria::sim::kUnitTypeCount; ++k) {
            const auto t = static_cast<illyria::sim::UnitType>(k);
            if (!C::rare(t) || t == illyria::sim::UnitType::Hero || !illyria::sim::unitAvailable(t)) continue;  // (no fliers while they are out)
            static const char* kFrom[] = {"start", "levy", "ruins", "temples", "heroes"};
            std::string from;
            for (int b = 0; b < 5; ++b)
                if (C::sources(t) & (1 << b)) from += std::string(from.empty() ? "" : ",") + kFrom[b];
            std::snprintf(buf, sizeof buf, "%s{\"type\":\"%s\",\"strength\":%d,\"from\":\"%s\"}", any ? "," : "", illyria::sim::unitTypeName(t),
                          illyria::sim::warlordsStrength(t), from.c_str());
            s += buf;
            any = true;
        }
        s += "]";
        // The armies of ours standing in the town, stack by stack (a stack's id is what selecting it takes): its garrison.
        // Only a town of ours tells: what stands in another's is not the viewer's to read (fog).
        s += ",\"garrison\":[";
        if (cs.owner == me) {
            bool anyStack = false;
            for (const C::Stack& st : c.stacks()) {
                if (st.owner != me || st.armies.empty() || c.cityAt(st.cx, st.cy) != cv.city) continue;
                std::snprintf(buf, sizeof buf, "%s{\"stack\":%u,\"armies\":[", anyStack ? "," : "", st.id);
                s += buf;
                anyStack = true;
                for (size_t k = 0; k < st.armies.size(); ++k) {
                    const illyria::sim::Army& a = st.armies[k];
                    std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"men\":%d,\"of\":%d,\"rank\":%d,\"kills\":%d,\"battles\":%d,\"hero\":%s}", k ? "," : "",
                                  a.name.empty() ? illyria::sim::unitTypeName(a.type) : a.name.c_str(), a.soldiers, a.fullStrength, a.rank, a.kills, a.battles, a.hero() ? "true" : "false");
                    s += buf;
                    if (illyria::sim::fireOption(a.type)) {
                        // The fire option, here in a town of its own: what the squad carries of it, and what a refit is
                        // and costs ("fireLine": given it; else "refit" gold makes up what is spent; 0: a full load).
                        int carried = 0, full = 0;
                        C::fireLoad(a, carried, full);
                        const int refit = c.refitPrice(st.id, a.id);
                        s.pop_back();
                        std::snprintf(buf, sizeof buf, ",\"id\":%u,\"fire\":%s,\"fireName\":\"%s\",\"load\":%d,\"loadFull\":%d,\"refit\":%d,\"fireLine\":\"%s\"}", a.id, a.fire ? "true" : "false",
                                      illyria::sim::fireStoreName(a.type), carried, full, refit, a.fire ? "" : fireLine(a.type, refit).c_str());
                        s += buf;
                    }
                }
                s += "]}";
            }
        }
        s += "]";
        const uint8_t land = c.landOwner(cs.cx, cs.cy);
        std::snprintf(buf, sizeof buf, ",\"mine\":%s,\"dark\":%d,\"frozen\":%d,\"landOwner\":\"%s\",\"banner\":%d,\"bannerP\":%d,\"bannerBy\":\"%s\",\"bannerFoes\":%d}", cs.owner == me ? "true" : "false",
                      cs.owner == C::kNeutral && c.seesCity(me, cv.city) ? 1 : 0, cs.frozen ? 1 : 0, land < C::kNeutral ? c.sides()[land].name.c_str() : "", cs.banner == C::kNeutral ? -1 : cs.banner,
                      100 * cs.bannerProgress / C::kBannerFull, cs.banner < C::kNeutral ? c.sides()[cs.banner].name.c_str() : "",
                      cs.banner < C::kNeutral ? c.bannerContest(cv.city, cs.banner) : 0);
        s += buf;
    }
    if (cv.city >= 0) treeJson(s);
    s += "}";
    return s.c_str();
}

// --- Matches: Horde and capture the flag (mode.h), started by startOtherMode ---

// The match's HUD as JSON ("{}" when none).
ILLYRIA_API const char* illyria_mode_hud() {
    static std::string s;
    s = app && app->battle->mode() ? app->battle->mode()->hudJson(*app->battle) : "{}";
    return s.c_str();
}
// The Tactics Lab's list (lab.h, drills()), in order: [{"name":..,"shows":..,"brief":..,"side":0|1,"you":"the side he
// commands, in the scenario's words","foe":"the other","men":"6 v 6","choose":true|false}].
ILLYRIA_API const char* illyria_lab_drills() {
    static std::string s;
    s = "[";
    for (const illyria::game::lab::Drill& d : illyria::game::lab::drills()) {
        const illyria::game::lab::Scenario* sc = illyria::game::lab::table().find(d.group, d.scenario);
        if (sc == nullptr) continue;
        int men[2] = {0, 0};
        for (const auto& q : sc->a.squads) men[0] += q.n;
        for (const auto& q : sc->b.squads) men[1] += q.n;
        char buf[600];
        std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"shows\":\"%s\",\"brief\":\"%s\",\"side\":%d,\"you\":\"%s\",\"foe\":\"%s\",\"men\":\"%d v %d\",\"choose\":%s}",
                      s.size() > 1 ? "," : "", d.name.c_str(), d.shows.c_str(), d.brief.c_str(), d.side, illyria::game::lab::sideWords(*sc, d.side).c_str(),
                      illyria::game::lab::sideWords(*sc, 1 - d.side).c_str(), men[d.side], men[1 - d.side], d.choose ? "true" : "false");
        s += buf;
    }
    return (s += "]").c_str();
}
// The local player's action: 0 recruit offer `option`, 1 ready, 2 recall the fallen hero.
ILLYRIA_API void illyria_mode_act(int kind, int option) {
    if (!app || !app->battle->mode()) return;
    using K = illyria::sim::MatchAction::Kind;
    app->battle->mode()->act({kind == 1 ? K::Ready : kind == 2 ? K::Recall : K::Recruit,
                              static_cast<uint8_t>(std::clamp(option, 0, 255))});
}
// The places to fight over, for the setup panel.
ILLYRIA_API const char* illyria_mode_places() {
    static std::string s;
    s = placesJson(modePlaces());
    return s.c_str();
}
// The land behind a page of the menu: 1 the Long Walk's road with `n` of its battles won, 2 the place `n` of illyria_mode_places, 0 back
// to what was there. 1 when it shows (not over a war in play, whose land wears its own fog).
ILLYRIA_API int illyria_menu_view(int kind, int n) {
    if (!app || !app->battle) return 0;
    App::MenuView& v = app->view;
    if (app->camp.on) kind = 0;
    if (kind == v.kind && (kind == 0 || (kind == 1 ? v.won : v.place) == n)) return kind != 0;
    app->renderer.setShowUnits(kind != 1);  // (the road's map shows the ground, and nobody on it)
    if (kind == 0) {
        if (v.was) app->camera = *v.was;
        v = {};
        return 0;
    }
    if (app->battle->onLaidGround()) {
        // A drill's levelled field is no part of the island: the map would show it as a square in the land. The drill is put away.
        gScenario = Scenario::Field;
        gSetup = {};
        newBattle();
        app->renderer.reset(*app->battle);
        startTitle();
        app->renderer.setShowUnits(kind != 1);
    }
    if (v.kind == 0) v.was = app->camera;
    if (v.kind != kind) v.fresh = true, v.goalW = 0;
    v.kind = kind;
    (kind == 1 ? v.won : v.place) = n;
    return 1;
}
namespace {
void putPoint(std::string& s, float x, float y) {  // where a place on the continent is on the screen, in points ("null": behind the eye)
    float px, py;
    char buf[48];
    if (!app->camera.project(menuPoint(x, y), px, py)) {
        s += "null";
        return;
    }
    std::snprintf(buf, sizeof buf, "[%.1f,%.1f]", static_cast<double>(px / app->pixelRatio), static_cast<double>(py / app->pixelRatio));
    s += buf;
}
}  // namespace
// The road on the screen, while it is shown: {"stops":[{"name","town","castle","at":[x,y]}],"legs":[[[x,y],...],...]}.
ILLYRIA_API const char* illyria_road() {
    static std::string s;
    if (!app || app->view.kind != 1) return "{}";
    const illyria::game::RoadMap& road = illyria::game::roadMap(app->battle->continent());
    s = "{\"stops\":[";
    for (size_t i = 0; i < road.stops.size(); ++i) {
        const auto& t = road.stops[i];
        s += std::string(i ? "," : "") + "{\"name\":\"" + t.name + "\",\"town\":" + (t.town ? "true" : "false") + ",\"castle\":" + (t.castle ? "true" : "false") + ",\"at\":";
        putPoint(s, t.at.x, t.at.y);
        s += "}";
    }
    s += "],\"legs\":[";
    for (size_t k = 0; k < road.legs.size(); ++k) {
        s += k ? ",[" : "[";
        const auto& leg = road.legs[k];
        for (size_t i = 0; i < leg.size(); i = i + 2 < leg.size() || i + 1 == leg.size() ? i + 2 : leg.size() - 1) s += i ? "," : "", putPoint(s, leg[i].x, leg[i].y);
        s += "]";
    }
    s += "]}";
    return s.c_str();
}
// What comes at a hill held so (the waves as the match will send them), and, while it is shown, the hill's edge and the ways up on
// the screen: {"ring":[[x,y]...],"ways":[{"from":[x,y],"to":[x,y],"first":bool}],"waves":[{"n","boss","elite","sides","men","groups":[{"name","count"}]}]}.
ILLYRIA_API const char* illyria_horde_ground(int place, int difficulty, int holders, int waves) {
    static std::string s;
    if (!app) return "{}";
    constexpr uint64_t kSeed = 20261029;  // (makeMatch's own, when no seed is asked for)
    const int shown = std::min(5, waves > 0 ? waves : 5);
    uint32_t sides = 0, first = 0;
    std::string list;
    for (int n = 1; n <= shown; ++n) {
        const illyria::sim::WavePlan plan = illyria::sim::hordeWave(n, difficulty, holders, kSeed);
        uint32_t from = 0;
        int men = 0;
        std::vector<std::pair<std::string, int>> groups;
        for (const illyria::sim::WaveGroup& g : plan.groups) {
            from |= 1u << (g.edge & 7), men += g.count;
            const std::string name = g.boss ? "champion" : illyria::game::hordeName(g.type);
            const auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& x) { return x.first == name; });
            if (it == groups.end()) groups.push_back({name, g.count});
            else it->second += g.count;
        }
        sides |= from;
        if (n == 1) first = from;
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s{\"n\":%d,\"boss\":%s,\"elite\":%s,\"sides\":%d,\"men\":%d,\"groups\":[", n > 1 ? "," : "", n, plan.boss ? "true" : "false", plan.elite ? "true" : "false", std::popcount(from), men);
        list += buf;
        for (size_t i = 0; i < groups.size(); ++i) list += std::string(i ? "," : "") + "{\"name\":\"" + groups[i].first + "\",\"count\":" + std::to_string(groups[i].second) + "}";
        list += "]}";
    }
    s = "{\"waves\":[" + list + "]";
    if (app->view.kind == 2 && place >= 0 && place < static_cast<int>(modePlaces().size())) {
        const illyria::sim::Vec3& p = modePlaces()[static_cast<size_t>(place)].pos;
        const float x = static_cast<float>(p.x.toDouble()), y = static_cast<float>(p.y.toDouble()), r = static_cast<float>(illyria::sim::HillRule::kRadiusM);
        s += ",\"ring\":[";
        for (int k = 0; k <= 48; ++k) s += k ? "," : "", putPoint(s, x + r * std::cos(static_cast<float>(k) * 0.1309f), y + r * std::sin(static_cast<float>(k) * 0.1309f));
        s += "],\"ways\":[";
        bool any = false;
        for (uint32_t k = 0; k < 8; ++k) {
            if (!(sides >> k & 1)) continue;
            const float dx = std::cos(static_cast<float>(k) * 0.7854f), dy = std::sin(static_cast<float>(k) * 0.7854f), far = static_cast<float>(illyria::game::HordeMode::kSpawnM);
            s += std::string(any ? "," : "") + "{\"first\":" + (first >> k & 1 ? "true" : "false") + ",\"line\":[";
            for (int i = 0; i <= 8; ++i) {
                const float d = far + (r + 8 - far) * static_cast<float>(i) / 8;
                s += i ? "," : "", putPoint(s, x + dx * d, y + dy * d);
            }
            s += "]}";
            any = true;
        }
        s += "]";
    }
    s += "}";
    return s.c_str();
}
// King of the Hill's sites, for its setup: [{"i","name","kind","ground","sides":[...]}].
ILLYRIA_API const char* illyria_koth_sites() {
    static std::string s;
    s = app ? illyria::game::kothSitesJson(illyria::game::kothSites(app->battle->continent())) : "[]";
    return s.c_str();
}
// The squads on offer (Horde's reinforcements, capture the flag's and King of the Hill's armies).
ILLYRIA_API const char* illyria_mode_offers() {
    static std::string s;
    s = "[";
    char buf[160];
    const auto& offers = illyria::sim::squadOffers();
    static const char* kRoles[] = {"melee", "ranged", "bomber", "caster", "healer", "flier", "siege", "scout"};
    for (size_t i = 0; i < offers.size(); ++i) {
        std::snprintf(buf, sizeof buf, "%s{\"i\":%zu,\"type\":\"%s\",\"role\":\"%s\",\"count\":%d,\"cost\":%d}", i ? "," : "", i,
                      illyria::sim::unitTypeName(offers[i].type), kRoles[static_cast<int>(roleOf(offers[i].type))], offers[i].count,
                      offers[i].cost);
        s += buf;
    }
    s += "]";
    return s.c_str();
}
// While choosing: the camera over a spot on the continent (metres), high
// enough to see the land around it.
static void previewAt(float x, float y) {
    app->introStartMs = -1;
    // Off the title's slow circling, the battlefield behind it held still.
    if (app->title) {
        app->title = false;
        if (!app->battle->paused()) app->battle->togglePause();
    }
    const V3 o = app->battle->origin();
    app->camera.lookAt(x - o.x, y - o.y, 2200);
}
ILLYRIA_API void illyria_mode_preview(int place) {
    if (!app || place < 0 || place >= static_cast<int>(modePlaces().size())) return;
    const V3 p = toV3(modePlaces()[static_cast<size_t>(place)].pos);
    previewAt(p.x, p.y);
}
ILLYRIA_API void illyria_mode_preview_at(int x, int y) {
    if (app) previewAt(static_cast<float>(x), static_cast<float>(y));
}
// The continent's size in metres ("width,height"), for the setup map.
ILLYRIA_API const char* illyria_continent_extent() {
    static std::string s;
    s = std::to_string(illyria::sim::Continent::kWidth) + "," + std::to_string(illyria::sim::Continent::kHeight);
    return s.c_str();
}
// The continent from above for the sandbox's setup map: `w` pixels wide and
// as tall as the land is, RGBA, north at the top. Sea and lakes, then the
// ground by kind, shaded by its slope (lit from the north-west) and paling
// toward the peaks. Rows j0 to j1 are drawn now (the page asks for a band at
// a time, top first, so it is not held up); the whole picture is returned.
ILLYRIA_API const uint8_t* illyria_continent_map(int w, int j0, int j1) {
    using illyria::sim::Continent;
    using illyria::sim::Fixed;
    static std::vector<uint8_t> px;
    static std::vector<float> north;  // the row above's heights, for the shading
    if (!app || w < 16 || w > 1024) return nullptr;
    const Continent& c = app->battle->continent();
    const int h = static_cast<int>(std::lround(static_cast<double>(w) * Continent::kHeight / Continent::kWidth));
    const double step = static_cast<double>(Continent::kWidth) / w;
    if (j0 <= 0 || px.size() != static_cast<size_t>(w) * h * 4) {
        px.assign(static_cast<size_t>(w) * h * 4, 255);
        north.assign(static_cast<size_t>(w), 0.0f);
        j0 = 0;
    }
    for (int j = j0; j < std::min(j1, h); ++j) {
        float west = 0;
        for (int i = 0; i < w; ++i) {
            const Fixed x = Fixed::fromInt(static_cast<int64_t>((i + 0.5) * step));
            const Fixed y = Fixed::fromInt(static_cast<int64_t>(Continent::kHeight - (j + 0.5) * step));
            const Continent::Sample s = c.sample(x, y);
            const float z = static_cast<float>(s.height.toDouble());
            float col[3];
            Fixed surface;
            if (c.waterSurfaceOf(s, surface)) {
                const bool sea = s.land < Fixed::zero();
                col[0] = sea ? 0.17f : 0.24f, col[1] = sea ? 0.31f : 0.44f, col[2] = sea ? 0.43f : 0.58f;
            } else {
                static const float kinds[][3] = {{0.48f, 0.60f, 0.31f}, {0.70f, 0.61f, 0.43f}, {0.25f, 0.42f, 0.21f}, {0.36f, 0.42f, 0.27f},
                                                 {0.36f, 0.56f, 0.68f}, {0.17f, 0.31f, 0.43f}, {0.55f, 0.52f, 0.47f}, {0.60f, 0.52f, 0.38f},
                                                 {0.48f, 0.42f, 0.30f}, {0.79f, 0.72f, 0.50f}};
                const int k = std::min(9, static_cast<int>(c.landGround(x, y, s.height, s.mountain, s.roadDist)));
                const float lit = std::clamp(1.0f + 0.9f * ((z - (i ? west : z)) + (z - (j ? north[static_cast<size_t>(i)] : z))) / static_cast<float>(step),
                                             0.55f, 1.35f);
                const float pale = std::clamp((z - 50.0f) / 233.0f, 0.0f, 0.6f);  // the mountains' scale of height
                for (int q = 0; q < 3; ++q) col[q] = (kinds[k][q] * (1 - pale) + 0.86f * pale) * lit;
            }
            uint8_t* p = &px[(static_cast<size_t>(j) * w + i) * 4];
            for (int q = 0; q < 3; ++q) p[q] = static_cast<uint8_t>(std::clamp(col[q] * 255.0f, 0.0f, 255.0f));
            west = z;
            north[static_cast<size_t>(i)] = z;
        }
    }
    return px.data();
}
// Test hook: Horde's muster or break ends now.
ILLYRIA_API void illyria_mode_test_skip() {
    if (!app) return;
    if (auto* h = dynamic_cast<HordeMode*>(app->battle->mode())) h->skipBreak();
}
// Test hook (the manual's pictures of a fallen hero): the local seat's first
// squad after its hero turns on him, an order like any other.
ILLYRIA_API void illyria_mode_test_strike_hero() {
    if (!app) return;
    auto* h = dynamic_cast<HordeMode*>(app->battle->mode());
    if (!h || h->heroSquad(h->localSeat()) < 0) return;
    app->battle->selectSquad(h->heroSquad(h->localSeat()) + 1);
    app->battle->orderAttackUnit(h->hero(*app->battle, h->localSeat()));
    app->battle->clearSelection();
}
// Test hook: the camera over a flag of the match (capture the flag's, or the hill's).
ILLYRIA_API void illyria_mode_test_view_flag(int index, float distance, float yaw) {
    if (!app || !app->battle->mode()) return;
    const std::vector<ModeFlag> f = app->battle->mode()->flags(*app->battle);
    if (f.empty()) return;
    const V3 p = f[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(f.size()) - 1))].base;
    app->camera.rotate(yaw - app->camera.yaw());
    app->camera.lookAt(p.x, p.y, distance);
}

// The sandbox (mode_sandbox.h); nothing when another mode runs.
static SandboxMode* sandbox() {
    if (!app || !app->battle->mode() || std::string(app->battle->mode()->id()) != "sandbox") return nullptr;
    return static_cast<SandboxMode*>(app->battle->mode());
}
// Every unit type's name, by type number, for the page's picker.
ILLYRIA_API const char* illyria_sandbox_types() {
    static std::string s;
    s = "[";
    for (int i = 0; i < illyria::sim::kUnitTypeCount; ++i) {
        const auto t = static_cast<illyria::sim::UnitType>(i);
        s += (i ? ",\"" : "\"") + std::string(illyria::sim::retired(t) ? "" : illyria::sim::unitTypeName(t)) + "\"";  // ("": not offered. The fliers are, here alone)
    }
    s += "]";
    return s.c_str();
}
// A squad of `count` of `type` for `side` where the page was clicked (CSS
// pixels); 1 when it was set down (on the field, inside its edge).
ILLYRIA_API int illyria_sandbox_spawn(int type, int side, int count, float x, float y) {
    SandboxMode* m = sandbox();
    if (!m || type < 0 || type >= illyria::sim::kUnitTypeCount) return 0;
    V3 at;
    if (!app->camera.pickGround(x * app->pixelRatio, y * app->pixelRatio, at)) return 0;
    const V3 c = app->battle->zoneCentre();
    if (V3{at.x - c.x, at.y - c.y, 0}.length() > app->battle->zoneRadius() || !app->battle->inBattlefield(at.x, at.y)) return 0;
    // (Every type but the retired legion: the sandbox is for playing with them all, so the fliers, out of every other game
    // until they are balanced (units.h kFliersInPlay), are here.)
    const auto asked = static_cast<illyria::sim::UnitType>(type);
    m->spawn(*app->battle, illyria::sim::retired(asked) ? illyria::sim::fielded(asked) : asked, static_cast<illyria::sim::PlayerId>(side & 3),
             std::clamp(count, 1, 60), at);
    return 1;
}
// Test hook (the --play script's `sandbox squad`, docs/PLAYTEST.md): a squad set down `dx`, `dy` metres from the field's
// middle (battle coordinates), as a click would set it; says where, in battle metres, for the script's camera.
ILLYRIA_API const char* illyria_sandbox_place(int type, int side, int count, float dx, float dy) {
    static char line[160];
    SandboxMode* m = sandbox();
    if (!m || type < 0 || type >= illyria::sim::kUnitTypeCount) return "sandbox: no sandbox, or no such type";
    const V3 c = app->battle->zoneCentre();
    const int q = m->spawn(*app->battle, static_cast<illyria::sim::UnitType>(type), static_cast<illyria::sim::PlayerId>(side & 3), std::clamp(count, 1, 60), c + V3{dx, dy, 0});
    const V3 at = app->battle->squadCentre(app->battle->squads()[static_cast<size_t>(q)], false);
    std::snprintf(line, sizeof line, "sandbox: squad %d, %d %s of side %d at %.1f,%.1f", q, count, illyria::sim::unitTypeName(static_cast<illyria::sim::UnitType>(type)), side, at.x, at.y);
    return line;
}
// The sandbox's hand (SandboxMode::cast): a power, or a thing set down, where the page was clicked, going the way the camera
// looks; 1 when it was done.
ILLYRIA_API int illyria_sandbox_cast(const char* what, float x, float y) {
    V3 at;
    if (!sandbox() || !what || !app->camera.pickGround(x * app->pixelRatio, y * app->pixelRatio, at)) return 0;
    if (!app->battle->inBattlefield(at.x, at.y)) return 0;
    const V3 look = app->camera.target() - app->camera.eye();
    return SandboxMode::cast(*app->battle, what, at, look) ? 1 : 0;
}
// Test hook (the --play script's `sandbox cast`): the same, `dx`, `dy` metres from the field's middle.
ILLYRIA_API int illyria_sandbox_cast_at(const char* what, float dx, float dy, float dirX, float dirY) {
    if (!sandbox() || !what) return 0;
    return SandboxMode::cast(*app->battle, what, app->battle->zoneCentre() + V3{dx, dy, 0}, {dirX, dirY, 0}) ? 1 : 0;
}
// The battlefields with set pieces (arena.h), for the menus: [{"i":1,"key":..,"name":..,"note":..}, ..].
ILLYRIA_API const char* illyria_arenas() {
    static std::string s;
    s = "[";
    for (int i = 1; i <= illyria::game::kArenaCount; ++i) {
        const illyria::game::ArenaInfo& a = illyria::game::arenaInfo(i);
        s += std::string(i > 1 ? "," : "") + "{\"i\":" + std::to_string(i) + ",\"key\":\"" + a.key + "\",\"name\":\"" + a.name + "\",\"note\":\"" + a.note + "\"}";
    }
    s += "]";
    return s.c_str();
}
// The side commanded from this screen.
ILLYRIA_API void illyria_sandbox_side(int side) {
    if (sandbox()) app->battle->setLocalSide(static_cast<illyria::sim::PlayerId>(side & 3));
}
// The side that is the Darkness's: its foot and its beasts corrupted, and past fear (darkness.h); below 0, none is. Those on
// the field change with it.
ILLYRIA_API void illyria_sandbox_dark(int side) {
    if (!sandbox()) return;
    illyria::game::darkSide() = side < 0 ? 255 : static_cast<uint8_t>(side & 3);
    for (int s = 0; s < 4; ++s)
        for (int t = 0; t < illyria::sim::kUnitTypeCount; ++t) {
            const auto type = static_cast<illyria::sim::UnitType>(t);
            app->battle->mutableWorld().setShock(static_cast<illyria::sim::PlayerId>(s), static_cast<uint8_t>(t), illyria::game::darkMan(static_cast<uint8_t>(s), type) ? 0 : illyria::sim::moraleShockPct(type));
        }
}
// Whether `side` fights on its own.
ILLYRIA_API void illyria_sandbox_fight(int side, int on) {
    if (SandboxMode* m = sandbox()) m->setFights(static_cast<illyria::sim::PlayerId>(side & 3), on != 0);
}
// Time: `share` of its pace (1 as usual), and, paused, one tick on.
ILLYRIA_API void illyria_sandbox_slow(float share) {
    if (sandbox()) app->battle->setSlowMotion(share);
}
ILLYRIA_API void illyria_sandbox_speed(int speed) {
    if (sandbox()) app->battle->setSpeed(speed);
}
ILLYRIA_API void illyria_sandbox_step() {
    if (sandbox()) app->battle->stepOnce();
}
// A unit type's fighting numbers (SandboxMode::statsJson), and tuning them (tune; "{}": the unit sheet's).
ILLYRIA_API const char* illyria_sandbox_stats(int type) {
    static std::string s;
    SandboxMode* m = sandbox();
    s = m && type >= 0 && type < illyria::sim::kUnitTypeCount ? m->statsJson(static_cast<illyria::sim::UnitType>(type)) : "{}";
    return s.c_str();
}
ILLYRIA_API void illyria_sandbox_tune(int type, const char* json) {
    SandboxMode* m = sandbox();
    if (m && type >= 0 && type < illyria::sim::kUnitTypeCount)
        m->tune(*app->battle, static_cast<illyria::sim::UnitType>(type), json ? json : "{}");
}
// Every clip the selected soldiers can be made to play, as a JSON array of
// {"name", "as"}: each the game plays (motion::kKnownClips), then any other
// a selected model has of its own; "as" when a selected model has none of
// that name and plays another in its place (the first such model's).
ILLYRIA_API const char* illyria_sandbox_clips() {
    static std::string s;
    std::vector<std::string> names(std::begin(illyria::game::motion::kKnownClips), std::end(illyria::game::motion::kKnownClips));
    std::vector<int> types;
    if (sandbox())
        for (illyria::sim::EntityId id : app->battle->selectedAlive())
            if (const illyria::sim::Unit* u = app->battle->world().findUnit(id);
                u && std::find(types.begin(), types.end(), u->stats.type) == types.end()) {
                types.push_back(u->stats.type);
                for (const std::string& n : app->renderer.clipNames(u->stats.type))
                    if (std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
            }
    s = "[";
    for (size_t i = 0; i < names.size(); ++i) {
        std::string as;
        for (int t : types)
            if (const std::string p = app->renderer.clipPlayed(t, names[i]); p != names[i]) {
                as = p.empty() ? "nothing" : p;
                break;
            }
        s += (i ? ",{\"name\":\"" : "{\"name\":\"") + names[i] + "\"" + (as.empty() ? "" : ",\"as\":\"" + as + "\"") + "}";
    }
    s += "]";
    return s.c_str();
}
// The selected soldiers play the clip of that name (or what stands in for it
// on a model without it), once or looped; "" hands them back.
ILLYRIA_API void illyria_sandbox_play(const char* clip, int loop) {
    if (sandbox()) app->renderer.playClip(app->battle->selectedAlive(), std::string(clip ? clip : ""), loop != 0);
}

// The Muster Roll (hud_roll.cpp): a sandbox with nothing in it but the kind of soldier being looked at, `count` of them (one, or
// a rank), facing south in the middle of the field. Whoever stood there before, or fell there, is taken away.
static struct { int type = -1, count = 1; std::vector<illyria::sim::EntityId> men; V3 at; int fallen = 0; V3 look; float over = 0; } roll;  // (over: 0 .. 1, seen from above, the grass hiding who lies in it)
ILLYRIA_API void illyria_roll_show(int type, int count) {
    using namespace illyria::sim;
    if (!sandbox() || type < 0 || type >= kUnitTypeCount) return;
    World& w = app->battle->mutableWorld();
    std::vector<EntityId> old;
    for (const Unit& u : w.units())
        if (u.present()) old.push_back(u.id);
    for (const EntityId id : old) w.removeUnit(id);
    const UnitStats stats = unitStats(static_cast<UnitType>(type));
    // (Where men have died there is blood and worse: the next stands a little way off, on clean grass.)
    const int fallen = roll.fallen % 8;
    // (Of the field, the flattest places, as near the middle as may be.)
    std::vector<std::pair<float, V3>> spots;
    const V3 mid = app->battle->zoneCentre();
    for (int i = -7; i <= 7; ++i)
        for (int j = -7; j <= 7; ++j) {
            const V3 p = mid + V3{static_cast<float>(i) * 18, static_cast<float>(j) * 18, 0};
            float low = 1e9f, high = -1e9f;
            for (int k = 0; k < 9; ++k) {
                const float z = app->battle->heightAt(p.x + static_cast<float>(k % 3 - 1) * 9, p.y + static_cast<float>(k / 3 - 1) * 9);
                low = std::min(low, z), high = std::max(high, z);
            }
            const V3 clear = app->battle->clearSpot(UnitType::Giants, 12, p, {0, -1, 0});
            if (V3{clear.x - p.x, clear.y - p.y, 0}.length() < 1.5f) spots.push_back({high - low + (p - mid).length() * 0.004f, p});
        }
    std::sort(spots.begin(), spots.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const V3 at = spots.empty() ? mid : spots[static_cast<size_t>(fallen) % spots.size()].second;
    roll = {type, std::clamp(count, 1, 12), {}, at, fallen, at};
    const float gap = std::max(1.6f, static_cast<float>(stats.radius.toDouble()) * 2.6f);
    const auto fx = [](float v) { return Fixed::fromRatio(static_cast<int64_t>(v * 100), 100); };
    for (int i = 0; i < roll.count; ++i) {
        Vec3 p{fx(roll.at.x + (static_cast<float>(i) - 0.5f * static_cast<float>(roll.count - 1)) * gap), fx(roll.at.y), Fixed::zero()};
        p.z = w.groundHeight(p.x, p.y);
        roll.men.push_back(w.spawnUnit(0, p, Vec3{Fixed::zero(), -Fixed::one(), Fixed::zero()}, stats));
    }
    app->battle->takeIn();  // (now: the mouse may be over them before the next frame)
}
// What is shown: {"type","name","height","radius","count","standing","clips":[..]}; the clips are his model's (empty till it is loaded).
ILLYRIA_API const char* illyria_roll_state() {
    static std::string s;
    s = "{}";
    if (!sandbox() || roll.type < 0) return s.c_str();
    const illyria::sim::UnitStats stats = illyria::sim::unitStats(static_cast<illyria::sim::UnitType>(roll.type));
    int standing = 0;
    for (const auto id : roll.men)
        if (const illyria::sim::Unit* u = app->battle->world().findUnit(id); u && u->alive()) ++standing;
    s = "{\"type\":" + std::to_string(roll.type) + ",\"name\":\"" + illyria::sim::unitTypeName(static_cast<illyria::sim::UnitType>(roll.type)) + "\",\"height\":" + std::to_string(stats.height.toDouble()) +
        ",\"radius\":" + std::to_string(stats.radius.toDouble()) + ",\"count\":" + std::to_string(roll.count) + ",\"standing\":" + std::to_string(standing) + ",\"rides\":" + (stats.mountHp > 0 ? "true" : "false") + ",\"clips\":[";
    bool first = true;
    for (const std::string& n : app->renderer.clipNames(roll.type)) s += (first ? "\"" : ",\"") + n + "\"", first = false;
    s += "]}";
    return s.c_str();
}
// That kind's model is sent for, to be there when he is shown.
ILLYRIA_API void illyria_roll_fetch(int type) {
    if (sandbox()) app->renderer.clipNames(type);
}
// They play that clip, over and over; "": what they please, standing about.
ILLYRIA_API void illyria_roll_play(const char* clip) {
    if (sandbox()) app->renderer.playClip(roll.men, std::string(clip ? clip : ""), true);
}
// They are killed (strikeDead's ways).
ILLYRIA_API void illyria_roll_kill(int way) {
    if (!sandbox()) return;
    app->renderer.playClip(roll.men, std::string(), false);
    if (strikeDead(app->battle->mutableWorld(), roll.men, way) > 0) ++roll.fallen;
}
// The view of them: `round` from straight before, `pitch` above level (radians), of a point `up` metres over their feet.
ILLYRIA_API void illyria_roll_view(float round, float pitch, float up, float distance) {
    if (!sandbox() || roll.type < 0) return;
    // (A rider parted from his mount is followed, from a little further off.)
    V3 want = roll.at;
    bool parted = false, standing = false;
    for (const auto id : roll.men)
        if (const illyria::sim::Unit* u = app->battle->world().findUnit(id)) {
            standing = standing || u->alive();
            if (u->afoot && !parted) want = app->battle->unitPosition(id - 1), parted = true;
        }
    roll.over += ((standing ? 0.0f : 1.0f) - roll.over) * (standing ? 0.15f : 0.03f);
    pitch += (std::max(pitch, 0.95f) - pitch) * roll.over;
    up *= 1 - 0.8f * roll.over;
    roll.look = roll.look + (want - roll.look) * 0.08f;
    distance *= 1 + 0.12f * std::min(4.0f, V3{roll.look.x - roll.at.x, roll.look.y - roll.at.y, 0}.length());
    illyria_set_camera(roll.look.x, roll.look.y, std::max(distance, 2.0f), -1.5707963f + 3.14159265f + round);
    app->camera.portrait(up, pitch, distance);
}

// One line on a kind of soldier, shown on his squad's card the first time the kind is picked ("" for none).
static const char* squadTip(illyria::sim::UnitType t) {
    using T = illyria::sim::UnitType;
    switch (t) {
        case T::LightInfantry: return "quick foot, small shields";
        case T::HeavyInfantry: return "the shield wall, slow";
        case T::Archers: return "a 70 m bowshot, keep them behind the foot";
        case T::Pikemen: return "long reach, strong against horse";
        case T::LightCavalry: return "fast, ride down archers and broken men";
        case T::HeavyCavalry: return "charge a flank or the rear, not the front";
        case T::WolfRiders: return "the fastest riders, lightly armed";
        case T::Giants: return "slow, their blows throw men back, and they hurl boulders at a crowd";
        case T::Minotaurs: return "heavy blows, hard to break";
        case T::Spiders: return "fast, hard to break";
        case T::Griffins:
        case T::Pegasi:
        case T::Archons:
        case T::Dragons: return "fly over walls and water, tire in the air";
        case T::Elephants: return "huge and strong, quick to panic";
        case T::Unicorns: return "fast, hard to break";
        case T::Wizards: return "";  // (what he has left is said live: storeLeft)
        case T::Devils:
        case T::Demons: return "strong, hard to break";
        case T::Undead: return "slow, never break";
        case T::Hero: return "steadies the men near him, they waver if he falls";
        case T::DwarfGrenadier: return "";  // (as the wizard)
        case T::Journeyman: return "heal the wounded near them";
        case T::Warrior: return "big shields, steady";
        case T::Berserker: return "fast, hard hitting, no shield";
        case T::Catapult: return "break gates from far off, guard them";
        case T::Hyena: return "T lets them loose to raid";
        case T::Wight: return "the drowned, slow and hard to put down, at home in deep water";
        case T::Bear: return "very strong, charges, leaves when badly hurt";
        case T::Ghost: return "steel hardly touches her, fire does, men lose heart near her";
        default: return "";
    }
}

// The start and the end of a battle, for both HUDs (appended to illyria_hud): the deployment and its one-line
// briefing, a kind's tip the first time it is picked, the side being chased off, and the results once the fight has stopped.
static void endState(const Battle& b, std::string& s) {
    char buf[512];
    const bool siege = b.scenario() == Scenario::Siege || b.scenario() == Scenario::Capital;
    const std::string brief = b.mode() || b.borrowing() ? "" : siege ? (b.defending() ? "Hold the courtyard." : "Take the courtyard.")
                              : b.capturePoint().neutral() ? "Raise your flag on the isle, or rout the " + b.foeName() + "."
                              : b.arena() == illyria::game::kPassArena ? "Hold the pass. Send men to the pillars, the rocks and the powder."
                                                           : "Rout the " + b.foeName() + ".";
    // (`ending`: the count of a battle nobody is fighting, or of its limit, in the battle's own words: Battle::endingLine.)
    std::snprintf(buf, sizeof buf, ",\"deploy\":%s,\"brief\":\"%s\",\"routed\":%d,\"pursuit\":%d,\"over\":%s,\"ending\":\"%s\"", b.deploying() ? "true" : "false", brief.c_str(),
                  b.stays() || b.routedSide() == illyria::sim::RoutRule::kNobody ? -1 : static_cast<int>(b.routedSide()), b.pursuitSeconds(), b.over() ? "true" : "false", b.endingLine().c_str());
    s += buf;
    if (gFirst) s += ",\"first\":true";
    // The first seconds of a battle: its objective in a line, and where the flag is to go up.
    const bool opening = b.deploying() || (b.world().tick() < 8 * static_cast<uint32_t>(illyria::sim::kTicksPerSecond) && !b.over());
    s += std::string(",\"opening\":") + (opening ? "true" : "false");
    if (!gFirst && !b.mode() && !b.borrowing() && opening && b.capturePoint().active() && b.capturePoint().neutral()) {
        V3 at = toV3(b.capturePoint().at());
        at.z = b.heightAt(at.x, at.y) + 15.0f;
        float x = 0, y = 0;
        if (app->camera.project(at, x, y)) {
            std::snprintf(buf, sizeof buf, ",\"goal\":{\"x\":%.0f,\"y\":%.0f}", static_cast<double>(x / app->pixelRatio), static_cast<double>(y / app->pixelRatio));
            s += buf;
        }
    }
    if (gFirst && !b.over()) {  // the first battle's step: what to do, the cards it is about, where on the screen it sends them
        std::snprintf(buf, sizeof buf, ",\"guide\":{\"step\":%d,\"of\":%d,\"text\":\"%s\",\"squads\":[", static_cast<int>(gGuide.step()) + 1, static_cast<int>(illyria::game::FirstBattle::Step::Count),
                      gGuide.text().c_str());
        s += buf;
        bool first = true;
        for (const int i : gGuide.squads(b)) s += (first ? "" : ",") + std::to_string(i), first = false;
        s += "]";
        V3 at;
        float x = 0, y = 0;
        if (gGuide.mark(b, at)) {
            at.z = b.heightAt(at.x, at.y) + (gGuide.step() == illyria::game::FirstBattle::Step::Isle ? 15.0f : 12.0f);
            if (app->camera.project(at, x, y)) {
                std::snprintf(buf, sizeof buf, ",\"x\":%.0f,\"y\":%.0f", static_cast<double>(x / app->pixelRatio), static_cast<double>(y / app->pixelRatio));
                s += buf;
            }
        }
        s += "}";
    }
    {  // The tip: the kind selected (one kind only), the first time it is picked since the game was opened; shown eight seconds.
        static uint64_t seen = 0;
        static int tipType = -1;
        static double tipMs = 0;
        int type = -1;
        for (illyria::sim::EntityId id : b.selectedAlive()) {
            const int t = b.world().units()[id - 1].stats.type;
            if (type >= 0 && t != type) {
                type = -2;
                break;
            }
            type = t;
        }
        const double now = platform::nowMs();
        if (type >= 0 && !(seen >> type & 1) && *squadTip(static_cast<illyria::sim::UnitType>(type))) {
            seen |= uint64_t{1} << type;
            tipType = type;
            tipMs = now;
        }
        if (const std::string left = type >= 0 ? b.storeLeft() : std::string(); !left.empty()) {
            // Those who carry a store: what is left of it, counted now, for as long as they are selected.
            s += ",\"tip\":\"" + left + "\"";
        } else if (type >= 0 && type == tipType && now - tipMs < 8000) {
            const auto t = static_cast<illyria::sim::UnitType>(type);
            std::snprintf(buf, sizeof buf, ",\"tip\":\"%s: %s\"", illyria::sim::unitTypeName(t), squadTip(t));
            s += buf;
        }
    }
    if (!b.stopped()) return;
    const Battle::Result r = b.result();
    static const char* kHow[] = {"wiped", "rout", "flag"};
    // How it came, in a line (both HUDs print it under the word).
    static const char* kLine[3][2] = {{"No foe is left standing.", "None of yours is left standing."},
                                      {"The enemy quit the field.", "Your host quit the field."},
                                      {"The courtyard is taken.", "The courtyard is lost."}};
    // (A siege says it in its own words: the keep taken, the besiegers gone. Battle::siegeResult.)
    const std::string siegeWhy = b.mode() && !b.mode()->resultLine().empty() ? b.mode()->resultLine() : b.siegeResult();  // (or a match's: BattleMode::resultLine)
    const char* line = kLine[static_cast<int>(r.how)][r.outcome == 1 ? 0 : 1];
    std::snprintf(buf, sizeof buf, ",\"result\":{\"outcome\":%d,\"how\":\"%s\",\"line\":\"%s\",\"seconds\":%d,\"killed\":%d,\"lost\":%d,\"promoted\":%d,\"best\":\"%s\",\"withdrew\":%s,\"advice\":\"%s\",\"fallen\":[", r.outcome,
                  kHow[static_cast<int>(r.how)], siegeWhy.empty() ? line : siegeWhy.c_str(), r.seconds, r.killed, r.lost, r.promoted, r.best.c_str(),
                  b.siegeWithdrew() ? "true" : "false", r.advice.c_str());
    s += buf;
    for (size_t i = 0; i < r.fallen.size(); ++i) s += (i ? ",\"" : "\"") + r.fallen[i] + "\"";
    s += "],\"men\":[";
    for (size_t i = 0; i < r.men.size(); ++i) s += (i ? ",\"" : "\"") + r.men[i] + "\"";
    s += "],\"rows\":[";
    for (size_t i = 0; i < r.rows.size(); ++i) {
        const Battle::Result::Row& row = r.rows[i];
        std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"alive\":%d,\"total\":%d,\"kills\":%d,\"broke\":%s,\"rank\":%d,\"promoted\":%d,\"hero\":%s}", i ? "," : "", row.name.c_str(), row.alive, row.total,
                      row.kills, row.broke ? "true" : "false", row.rank, row.promoted, row.hero ? "true" : "false");
        s += buf;
    }
    s += "]}";
}

static void jsonList(std::string& s, const char* key, const std::vector<std::string>& items) {
    s += std::string("\"") + key + "\":[";
    for (size_t i = 0; i < items.size(); ++i) s += (i ? ",\"" : "\"") + items[i] + "\"";
    s += "]";
}

// What the last battle of the march left (March::Report), for the results sheet and the camp.
static void marchReport(std::string& s) {
    const March::Report& r = gMarch->last;
    char buf[160];
    std::snprintf(buf, sizeof buf, "\"last\":{\"survivors\":%d,\"lost\":%d,\"promoted\":%d,\"gold\":%d,", r.survivors, r.lost, r.promoted, r.gold);
    s += buf;
    jsonList(s, "promotions", r.promotions);
    s += ",";
    jsonList(s, "gone", r.gone);
    s += "}";
}

// The march this battle is of (appended to illyria_hud): which battle of the five, and once it is settled what
// carries over and what comes next.
static void marchHud(std::string& s) {
    if (!gMarchBattle || !gMarch) return;
    char buf[256];
    std::snprintf(buf, sizeof buf, ",\"march\":{\"battle\":%d,\"of\":%d,\"name\":\"%s\",\"settled\":%s,\"over\":%s,\"won\":%s,\"purse\":%d,\"men\":%d,\"squads\":%zu,\"next\":\"%s\",",
                  gMarchStage + 1, March::kBattles, March::stageInfo(gMarchStage).name, gMarchSettled ? "true" : "false", gMarch->over() ? "true" : "false",
                  gMarch->won() ? "true" : "false", gMarch->purse, gMarch->men(), gMarch->squads.size(), gMarch->over() ? "" : March::stageInfo(gMarch->stage).name);
    s += buf;
    marchReport(s);
    s += "}";
    // Won, and the army still on the field: whether men are to be had here, whether it has gone on up the road, and, once it has had a
    // moment to look about it, where the road goes on.
    const Battle& b = *app->battle;
    if (!b.stays()) return;
    s += std::string(",\"stays\":true,\"supplied\":") + (gMarch->supplied() ? "true" : "false") + ",\"marched\":" + (b.marchedOn() ? "true" : "false");
    static const Battle* whose = nullptr;
    static double since = 0;
    if (whose != &b || b.outcome() != 1) whose = &b, since = platform::nowMs();
    V3 at = b.walkOn();
    at.z += 12;
    float x = 0, y = 0;
    bool there = app->camera.project(at, x, y);
    if (!there) {  // (behind the view: toward the foot of the screen, on its own side)
        const V3 over = app->camera.target() * 2.0f - at;
        if (app->camera.project({over.x, over.y, at.z}, x, y)) y = 1e5f, there = true;
    }
    if (platform::nowMs() - since > 6000 && there) {
        std::snprintf(buf, sizeof buf, ",\"goal\":{\"x\":%.0f,\"y\":%.0f}", static_cast<double>(x / app->pixelRatio), static_cast<double>(y / app->pixelRatio));
        s += buf;
    }
}

// HUD state as JSON, polled by the page a few times a second.
ILLYRIA_API const char* illyria_hud() {
    if (!app) return "{}";
    const Battle& b = *app->battle;
    std::string& s = app->hud;
    char buf[1024];
    std::snprintf(buf, sizeof buf,
                  "{\"version\":\"%s\",\"tick\":%u,\"paused\":%s,\"speed\":%d,\"slow\":%.3g,\"outcome\":%d,\"fps\":%.0f,"
                  "\"stepMs\":%.3f,\"frameMs\":%.1f,\"simMs\":%.2f,\"ticksPerFrame\":%.2f,\"drawMs\":%.2f,\"pixelRatio\":%.2f,\"zoom\":%.0f,\"selected\":%d,\"scenario\":%d,\"arena\":\"%s\",\"defend\":%s,\"foe\":\"%s\",\"side\":%d,\"colour\":\"%s\",",
                  ILLYRIA_VERSION, b.world().tick(), b.paused() ? "true" : "false", b.speed(), b.slowMotion(), b.outcome(), app->fps,
                  b.stepMs(), app->frameMs, app->simMs, app->ticksPerFrame, app->drawMs, static_cast<double>(app->pixelRatio), app->camera.distance(), b.selectedSquad(), static_cast<int>(b.scenario()), b.arena() > 0 ? illyria::game::arenaInfo(b.arena()).name : "", b.defending() ? "true" : "false", b.foeName().c_str(),
                  b.localSide(), illyria::game::palette::hex(illyria::game::factionColor(static_cast<uint8_t>(b.localSide()))).c_str());
    s = buf;
    // The town's capture point, and the selection's small edges.
    {
        const CapturePoint& cap = b.capturePoint();
        const std::string edges = b.selectionEdges();
        // (`mine`: the flag on the pole is the viewer's side's, so the bar is his colour: a siege's attacker, the isle's raiser.)
        std::snprintf(buf, sizeof buf, "\"capture\":{\"on\":%s,\"p\":%d,\"att\":%d,\"def\":%d,\"taken\":%s,\"blocked\":%s,\"mine\":%s,\"text\":\"%s\",\"gates\":[",
                      cap.active() && !b.stays() ? "true" : "false", b.finaleBegun() ? b.frostDemonPct() : cap.progress() * 100 / CapturePoint::kFull, cap.attackersIn(), cap.defendersIn(),
                      cap.taken() ? "true" : "false", cap.blocked() && !b.finaleBegun() ? "true" : "false", !b.finaleBegun() && cap.attacker() == b.localSide() || cap.bare() ? "true" : "false", b.siegeLine().c_str());
        s += buf;
        // The doors of the besieged town, with what is left of each.
        bool firstGate = true;
        for (const Battle::SiegeGate& g : b.siegeGates()) {
            std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"hp\":%d}", firstGate ? "" : ",", g.name, g.hpPct);
            s += buf;
            firstGate = false;
        }
        std::snprintf(buf, sizeof buf, "]},\"edges\":\"%s\",", edges.c_str());
        s += buf;
    }
    // The selection (how many, in what formation, of what kind) and the saved groups.
    {
        // The order mode, and a refused order's reason while fresh (3 s).
        const bool fresh = !b.notice().empty() && b.world().tick() - b.noticeTick() < 3 * illyria::sim::kTicksPerSecond;
        // Hyena-folk among them: the Raid button shows.
        std::snprintf(buf, sizeof buf, "\"mode\":%d,\"batter\":%s,\"raid\":%s,\"planning\":%s,\"planned\":%zu,\"notice\":\"%s\",", static_cast<int>(b.orderMode()),
                      b.selectionBatters() ? "true" : "false", b.selectionRaids() ? "true" : "false", b.planning() ? "true" : "false", b.plannedCount(),
                      fresh ? b.notice().c_str() : "");
        s += buf;
        // The strip of what happened to the player's own, newest last, those still fresh (Battle::events), and how many
        // orders have been given (the first-order hint goes with the first).
        s += "\"events\":[";
        {
            bool any = false;
            for (const Battle::Event& e : b.events()) {
                if (b.eventClock() - e.at >= Battle::kEventShown) continue;
                std::snprintf(buf, sizeof buf, "%s{\"text\":\"%s\",\"age\":%u%s}", any ? "," : "", e.text.c_str(), b.eventClock() - e.at, e.tidings ? ",\"tidings\":true" : "");
                s += buf;
                any = true;
            }
        }
        std::snprintf(buf, sizeof buf, "],\"orders\":%u,", b.ordersGiven());
        s += buf;
        {
            const Battle::RallyState r = b.rallyState();
            std::snprintf(buf, sizeof buf, "\"rally\":{\"chosen\":%s,\"lord\":%s,\"cooldown\":%d,\"heard\":%d},\"holding\":%s,", r.chosen ? "true" : "false", r.lord ? "true" : "false", r.cooldown, r.heard,
                          b.selectionHolds() ? "true" : "false");
            s += buf;
            // The trap's buttons: someone selected lays satchels, can spark one, carries a store; and whether they hold their fire.
            s += b.selectionHasFireArrows() ? "\"torches\":true," : "";
            s += b.selectionThrowsFire() ? "\"fireballs\":true," : "";
            s += app->routing ? "\"routing\":true," : "";
            std::snprintf(buf, sizeof buf, "\"lays\":%s,\"sparks\":%s,\"stores\":%s,\"holdFire\":%s,", b.selectionLaysSatchels() ? "true" : "false",
                          b.selectionSparks() ? "true" : "false", b.selectionStores() ? "true" : "false", b.selectionHoldsFire() ? "true" : "false");
            s += buf;
        }
        // The selection's ground markers that fall at the foot of the screen, where the squad cards stand: the HUD
        // lets the ground show through a card that is over one (hud.cpp), so an order's end is never hidden by it.
        s += "\"marksLow\":[";
        {
            int n = 0;
            const float foot = static_cast<float>(app->camera.height()) - 110.0f * app->pixelRatio;
            for (const Battle::OrderMark& m : b.orderMarks()) {
                if (m.opacity < 1 || n >= 64) continue;
                float px, py;
                if (!app->camera.project(m.pos, px, py) || py < foot || px < 0 || px > static_cast<float>(app->camera.width())) continue;
                std::snprintf(buf, sizeof buf, "%s{\"x\":%.0f,\"y\":%.0f}", n ? "," : "", px / app->pixelRatio, py / app->pixelRatio);
                s += buf;
                ++n;
            }
        }
        s += "],";
        const bool asTheyStand = b.keepingShape();
        const std::string man = b.selectionMan();  // (one man of a battle of few: his name, rank and kills)
        std::snprintf(buf, sizeof buf, "\"selCount\":%zu,\"selLabel\":\"%s\",\"formation\":\"%s\",\"formationId\":%d,\"groups\":[",
                      b.selectionSize(), man.empty() ? b.selectionLabel() : man.c_str(), asTheyStand ? kKeepShapeName : formationName(b.selectionFormation()),
                      asTheyStand ? kKeepShapeId : static_cast<int>(b.selectionFormation()));
        s += buf;
        bool first = true;
        for (int k = 1; k <= Battle::kGroupSlots; ++k) {
            const int slot = k % Battle::kGroupSlots;
            if (b.groupSize(slot) == 0) continue;
            std::snprintf(buf, sizeof buf, "%s{\"slot\":%d,\"alive\":%d,\"total\":%zu,\"label\":\"%s\",\"sel\":%d}", first ? "" : ",", slot,
                          b.groupMen(slot).alive(), b.groupSize(slot), b.groupLabel(slot), b.groupSelection(slot));
            s += buf;
            first = false;
        }
        s += "],\"squads\":[";
    }
    // The squads that are the local side's (its own to command, or an ally's), as cards; the others, in all, as the foe.
    int foeAlive = 0, foeTotal = 0;
    bool firstSquad = true;
    for (size_t i = 0; i < b.squads().size(); ++i) {
        const Squad& q = b.squads()[i];
        static const char* kRoles[] = {"melee", "ranged", "bomber", "caster", "healer", "flier", "siege", "scout"};
        const bool friendly = q.owner == b.localSide();
        if (!friendly) {
            foeAlive += b.aliveCount(q);
            foeTotal += b.totalCount(q);
            continue;
        }
        const Standing st = b.standing(q);
        // Whose it is, seen from the local side (Battle::localSide): mine to order, or an ally's (my side, another seat).
        const bool mine = b.controllable(q);
        const Battle::SquadState state = b.squadState(q);
        const Battle::Load load = b.squadLoad(q);  // satchels and missiles left of a store (the card's counters)
        std::snprintf(buf, sizeof buf,
                      "%s{\"i\":%zu,\"key\":\"%s%u\",\"name\":\"%s\",\"type\":\"%s\",\"owner\":%d,\"role\":\"%s\",\"formation\":\"%s\",\"alive\":%d,\"total\":%d,"
                      "\"strength\":%d,\"rank\":%d,\"level\":%d,\"blessings\":%d,\"kills\":%d,\"battles\":%d,\"broken\":%d,\"sel\":%d,\"mine\":%s,"
                      "\"ally\":%s,\"rare\":%s,\"hired\":%s,\"command\":%d,\"arms\":\"%s\",\"idle\":%s,\"hold\":%s,\"posted\":%s,\"rallyIn\":%d,\"calling\":%s,\"answering\":%s,"
                      "\"sat\":%d,\"satMax\":%d,\"ammo\":%d,\"ammoMax\":%d,\"holdFire\":%s,\"lit\":%s,\"guards\":\"%s\",\"guarded\":%s}",
                      firstSquad ? "" : ",", i, q.army ? "a" : "s", q.army ? q.army : static_cast<uint32_t>(i), q.name.c_str(), illyria::sim::unitTypeName(q.type), q.owner,
                      kRoles[static_cast<int>(roleOf(q.type))], formationName(q.formation), b.aliveCount(q), b.totalCount(q), st.strength, st.rank,
                      st.level, st.blessings, st.kills, st.battles, st.broken, mine ? b.squadSelection(q) : 0, mine ? "true" : "false", !mine ? "true" : "false",
                      q.rare ? "true" : "false", q.hired ? "true" : "false", q.command, q.arms.c_str(), mine && state.idle ? "true" : "false",
                      state.hold ? "true" : "false", state.posted ? "true" : "false", state.rally, state.calling ? "true" : "false", state.answering ? "true" : "false", load.satchels, load.satchelsMax, load.ammo, load.ammoMax, load.holdFire ? "true" : "false", load.lit ? "true" : "false",
                      b.guards(q).c_str(), b.guarded(q) ? "true" : "false");
        s += buf;
        if (q.members.size() == 1) {  // (one man: his card's bar is his health)
            const auto& u = b.world().units()[q.members.front() - 1];
            s.pop_back(), s += ",\"health\":" + std::to_string(u.alive() ? static_cast<int>(std::ceil(100.0 * static_cast<double>(u.hp) / std::max(1.0, static_cast<double>(u.stats.maxHp)))) : 0) + "}";
        }
        if (load.bought) s.pop_back(), s += ",\"bought\":true}";  // (the fire option's arrows: the card counts them always)
        firstSquad = false;
    }
    std::snprintf(buf, sizeof buf, "],\"foeAlive\":%d,\"foeTotal\":%d", foeAlive, foeTotal);
    s += buf;
    endState(b, s);
    marchHud(s);
    // What is looked at and cannot be ordered (a man not ours, or a gate): view-only.
    if (const Battle::Glance g = b.glance(); g.any) {
        if (g.gate)
            std::snprintf(buf, sizeof buf, ",\"inspect\":{\"kind\":\"gate\",\"hp\":%d,\"max\":%d,\"broken\":%s,\"ours\":%s,\"opens\":%s,\"swing\":%d,\"pin\":%d}", g.hp, g.max,
                          g.broken ? "true" : "false", g.ours ? "true" : "false", g.opens ? "true" : "false", g.swing, g.pin);
        else
            std::snprintf(buf, sizeof buf,
                          ",\"inspect\":{\"kind\":\"man\",\"type\":\"%s\",\"owner\":%d,\"hp\":%d,\"max\":%d,\"mount\":%d,\"mountMax\":%d,\"rank\":%d,\"morale\":%d,\"awake\":%s,\"stack\":%d,\"who\":\"%s\"}",
                          g.type, g.owner, g.hp, g.max, g.mount, g.mountMax, g.rank, g.morale, g.awake ? "true" : "false", g.stack, g.who.c_str());
        s += buf;
    }
    s += "}";
    return s.c_str();
}

// The game modes (docs/GAME_DESIGN.md §4.6): one entry for all of them, so
// the title screen starts each the same way. Ids: "title" (the menu's
// backdrop: the last battlefield, still), "skirmish" ({"scenario":0} Ford,
// 1 Siege), "conquest" ({"hard":1} new, {"hard":0} Easy lords, "player" the faction to start as and "enemies" a bit for each
// computer lord in the game, or
// {"save":"ILC2...."} to carry on a saved one), and the modes built into
// startOtherMode ("horde", "ctf"). 1 when started, 0 when the mode is not
// built in or could not start (illyria_mode_error says why).
static int startMode(const char* id, const char* options);
ILLYRIA_API int illyria_start_mode(const char* id, const char* options) {
    if (app) app->renderer.setMood(-1);  // (a sky chosen in the sandbox is that game's)
    const int ok = startMode(id, options);
    // The player's colour follows the side they lead in what began (palette.h); nothing the simulation reads.
    if (ok && app) illyria::game::palette::bind(illyria::game::sideFactions()[app->battle->localSide() & 7]);
    if (app) app->waitingTill = ok && !app->title ? platform::nowMs() + 12000 : 0;
    return ok;
}
// The landing at the start of a conquest, while it is shown ({} else): who speaks, the line being said and how plainly it
// stands (0 to 1). illyria_landing_end: enough of it.
ILLYRIA_API const char* illyria_landing() {
    static std::string out;
    if (!app || !app->landing) return "{}";
    const illyria::game::Landing& l = *app->landing;
    char buf[400];
    const int k = l.line();
    std::snprintf(buf, sizeof buf, "{\"t\":%.2f,\"who\":\"%s\",\"of\":\"%s\",\"line\":\"%s\",\"shown\":%.2f,\"voice\":\"%s\"}", static_cast<double>(l.seconds()), l.speech().who, l.speech().of,
                  k >= 0 ? l.words(k).c_str() : "", static_cast<double>(l.shown()), k >= 0 ? (std::string(l.voice()) + "_" + std::to_string(k + 1)).c_str() : "");
    return (out = buf).c_str();
}
ILLYRIA_API void illyria_landing_end() {
    if (app) endLanding();
}
ILLYRIA_API int illyria_waiting() { return app && app->waitingTill > 0; }
// What a skirmish may buy, at the Conquest's prices: [{"type":N,"name":"...","price":gold,"men":N,"cap":N}] (cap: the most squads of
// it an army may have, 0 for no limit: Conquest::keepCap), and an army bought for a
// purse as the page's starting point ("type:squads,...", the "army" option of a skirmish; engines: with catapults).
// A kind that takes the fire option (light cavalry, archers) has it too: "fire" the gold a squad's costs over the plain
// squad, "fireName" what it carries ("Molotovs", "Fire arrows"), "fireEach" how many a man, and "fireLine" the buying
// screens' one line for it ("Molotovs: 1 each, +40 gold"). In an army a squad with it is "typef:squads" ("4f:1").
ILLYRIA_API const char* illyria_skirmish_offers() {
    static std::string out;
    out = "[";
    for (illyria::sim::UnitType t : illyria::game::skirmishTypes()) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s{\"type\":%d,\"name\":\"%s\",\"price\":%d,\"men\":%d,\"cap\":%d}", out.size() > 1 ? "," : "", static_cast<int>(t),
                      illyria::sim::unitTypeName(t), illyria::sim::Conquest::price(t), illyria::sim::Conquest::squadSize(t), illyria::sim::Conquest::keepCap(t));
        out += buf;
        if (illyria::sim::fireOption(t)) {
            out.pop_back();
            std::snprintf(buf, sizeof buf, ",\"fire\":%d,\"fireName\":\"%s\",\"fireEach\":%d,\"fireLine\":\"%s\"}", illyria::sim::Conquest::firePrice(t), illyria::sim::fireStoreName(t),
                          illyria::sim::fireStores(t), fireLine(t, illyria::sim::Conquest::firePrice(t)).c_str());
            out += buf;
        }
    }
    return (out += "]").c_str();
}
ILLYRIA_API const char* illyria_skirmish_buy(int budget, int engines) {
    static std::string out;
    out.clear();
    for (const illyria::game::Buy& b : illyria::game::buyArmy(budget, engines != 0))
        out += (out.empty() ? "" : ",") + std::to_string(static_cast<int>(b.type)) + (b.fire ? "f:" : ":") + std::to_string(b.squads);
    return out.c_str();
}
// The colour the player chose for their side ("#rrggbb"; "" for each lord's own), kept by the shell on the device.
ILLYRIA_API void illyria_set_side_colour(const char* hex) {
    illyria::game::V3 c;
    if (illyria::game::palette::parseHex(hex, c)) illyria::game::palette::choose(c);
    else illyria::game::palette::clear();
}
// What a colour would become for the side led (the swatch itself, a colour apart from the others, or the nearest swatch).
ILLYRIA_API const char* illyria_snap_colour(const char* hex, int faction) {
    static std::string out;
    illyria::game::V3 c;
    out = illyria::game::palette::parseHex(hex, c) ? illyria::game::palette::hex(illyria::game::palette::snap(c, static_cast<uint8_t>(faction & 7))) : "";
    return out.c_str();
}
// The army of a start's options: "army":"type:squads,..." of the kinds a town trains ("typef:squads": those squads with the fire option).
static std::vector<Buy> armyOption(const std::string& opts) {
    std::vector<Buy> army;
    const size_t at = opts.find("\"army\":\"");
    if (at == std::string::npos) return army;
    const char* p = opts.c_str() + at + 8;
    while (*p && *p != '"') {
        char* end = nullptr;
        const long type = std::strtol(p, &end, 10);
        const bool fire = *end == 'f';
        if (fire) ++end;
        if (*end != ':') break;
        const long squads = std::strtol(end + 1, &end, 10);
        if (type >= 0 && type < static_cast<long>(illyria::sim::UnitType::Count) && squads > 0 && illyria::sim::Conquest::trainable(static_cast<illyria::sim::UnitType>(type)))
            army.push_back({static_cast<illyria::sim::UnitType>(type), static_cast<int>(std::min(squads, 40L)), fire && illyria::sim::fireOption(static_cast<illyria::sim::UnitType>(type))});
        p = *end == ',' ? end + 1 : end;
    }
    return army;
}

static int startMode(const char* id, const char* options) {
    if (!app) return 0;
    const std::string mode = id ? id : "", opts = options ? options : "{}";
    app->error.clear();
    gFirst = false;
    if (mode == "march") {
        // {"army":"type:squads,...","hard":0|1}: a new march, and its first battle. {}: the next battle of the march in
        // the book (illyria_march_load puts a saved one there). Each battle is a skirmish set up by the book (March::setup).
        if (const std::vector<Buy> army = armyOption(opts); !army.empty()) gMarch = std::make_unique<March>(March::begin(army, optionNumber(opts, "hard", 1) == 0)), gMarch->stage = std::clamp(static_cast<int>(optionNumber(opts, "stage", 0)), 0, March::kBattles - 1);  // (`stage`: the play script's)
        if (!gMarch || gMarch->over()) {
            app->error = gMarch ? "This march is over." : "Buy at least one squad.";
            return 0;
        }
        stopPlaying();
        app->title = false;
        gMarchBattle = true;
        gMarchSettled = false;
        gMarchStage = gMarch->stage;
        gScenario = gMarch->scenario();
        gSetup = gMarch->setup();
#ifdef ILLYRIA_DEV_HOOKS
        // Tuning (docs/PLAYTEST.md): ILLYRIA_MARCH_PCT="85,120,60,55,75" plays the stages against those purses instead
        // of the table's (March::stageInfo), so a curve can be tried by script without a build.
        if (const char* pct = std::getenv("ILLYRIA_MARCH_PCT")) {
            int at = 0, value = 0;
            for (const char* q = pct; *q && at <= gMarchStage; ++at) {
                value = std::atoi(q);
                while (*q && *q != ',') ++q;
                if (*q == ',') ++q;
            }
            if (at == gMarchStage + 1 && value > 0) gSetup.foePurse = std::max(1, March::kHost * value / 100);
        }
#endif
        gSkill = gMarch->easy ? Battle::AiSkill::Easy : Battle::AiSkill::Normal;
        gDeploy = optionNumber(opts, "deploy", 0) != 0;
        newBattle();
        app->renderer.reset(*app->battle);
        if (gDeploy) startOpening();
        else startAtOnce();
        return 1;
    }
    gMarchBattle = false;
    if (mode == "title") {
        startTitle();
        return 1;
    }
    if (mode == "first") {
        stopPlaying();
        app->title = false;
        gFirst = true;
        gScenario = Scenario::Ford;
        gSetup = illyria::game::FirstBattle::setup();
        gSkill = Battle::AiSkill::Easy;
        gDeploy = true;
        newBattle();
        app->renderer.reset(*app->battle);
        startOpening();
        return 1;
    }
    if (mode == "skirmish") {
        stopPlaying();
        app->title = false;
        // The map (0 the Ford, 1 a village's siege, 2 a capital's, 3 open ground), the purse, what was bought ("type:squads,..."),
        // which side keeps the walls, and how the computer plays (hard 0: Easy).
        static const Scenario maps[] = {Scenario::Ford, Scenario::Siege, Scenario::Capital, Scenario::Field};
        gScenario = maps[std::clamp(static_cast<int>(optionNumber(opts, "scenario", 0)), 0, 3)];
        gSetup = {};
        // (4 and up: the battlefields with set pieces, arena.h, fought as open ground.)
        gSetup.arena = std::clamp(static_cast<int>(optionNumber(opts, "scenario", 0)) - 3, 0, illyria::game::kArenaCount);
        gSetup.budget = std::clamp(static_cast<int>(optionNumber(opts, "budget", 0)), 0, 2000);
        gSetup.defend = optionNumber(opts, "defend", 0) != 0 && (gScenario == Scenario::Siege || gScenario == Scenario::Capital);
        gSetup.army = armyOption(opts);
        if (!gSetup.army.empty() && gSetup.budget == 0) gSetup.budget = 1;  // (bought armies are the generic musters)
        // Oakhaven Ford is fought on fair ground by two hosts alike: it always buys (its classic muster is the title's backdrop).
        if (gScenario == Scenario::Ford && gSetup.budget == 0) gSetup.budget = illyria::game::kFordPurse;
        gSkill = static_cast<Battle::AiSkill>(std::clamp(static_cast<int>(optionNumber(opts, "hard", 1)), 0, 2));  // 0 Easy, 1 Normal, 2 Hard
        gDeploy = optionNumber(opts, "deploy", 0) != 0;
        gSetup.easy = gSkill == Battle::AiSkill::Easy;
        gSetup.hard = gSkill == Battle::AiSkill::Hard;
        newBattle();
        app->renderer.reset(*app->battle);
        if (gDeploy) startOpening();
        else startAtOnce();
        return 1;
    }
    if (mode == "conquest") {
        const size_t at = opts.find("\"save\":\"");
        if (at != std::string::npos) {
            const size_t from = at + 8, to = opts.find('"', from);
            std::string why;
            const std::shared_ptr<const illyria::sim::Continent> continent = app->battle->continentShared();
            std::unique_ptr<illyria::sim::Conquest> c = illyria::sim::Conquest::load(*continent, opts.substr(from, to - from), &why);
            if (!c) {
                app->error = "This save cannot be read: " + why + ".";
                return 0;
            }
            stopPlaying();
            app->camp.continent = continent;
            startConquest(std::move(c));
        } else {
            stopPlaying();
            // Who plays: the faction the player starts as, and a bit for each computer lord in the game (all, by default).
            illyria::sim::Conquest::Setup setup;
            setup.player = static_cast<uint8_t>(std::clamp(static_cast<int>(optionNumber(opts, "player", 0)), 0, 7));
            setup.enemies = static_cast<uint8_t>(std::clamp(static_cast<int>(optionNumber(opts, "enemies", 255)), 0, 255));
            // Every lord begins with a warband and no walls, in a land with things of its own in it (docs/WILD_ILLYRIA.md); and no two
            // wars alike, unless one is asked for by its number.
            setup.landless = setup.wild = true;
            const double asked = optionNumber(opts, "seed", 0);
            const uint64_t seed = asked >= 1 ? static_cast<uint64_t>(asked) : static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count()) >> 10 & 0xFFFFFFFF;
            startConquest(static_cast<int>(optionNumber(opts, "levels", optionNumber(opts, "hard", 1) != 0 ? 22222222 : 0)), setup, seed);
            if (optionNumber(opts, "landing", 0) != 0) beginLanding();
        }
        app->title = false;
        app->camp.speed = std::clamp(static_cast<int>(optionNumber(opts, "speed", 1)), 1, 8);
        return 1;
    }
    if (mode == "lab") {
        if (!startLab(opts)) return 0;
        app->title = false;
        return 1;
    }
    if (startOtherMode(mode, opts)) {
        app->title = false;
        return 1;
    }
    if (app->error.empty()) app->error = "Not built yet.";
    return 0;
}
ILLYRIA_API const char* illyria_mode_error() { return app ? app->error.c_str() : ""; }
// Whether a mode is built into this version (the title screen asks, to mark the rest "coming soon").
ILLYRIA_API int illyria_mode_available(const char* id) {
    const std::string mode = id ? id : "";
    return mode == "title" || mode == "skirmish" || mode == "march" || mode == "conquest" || mode == "lab" || otherModeAvailable(mode) ? 1 : 0;
}

// The March (march.h). Its book as JSON for the camp between battles and the end: {} when there is none; else which
// battle is next, the purse, every squad (men, full strength, the survivors' rank, veterans among them, kills, battles,
// what filling it costs, whether it can be filled), the squads gone, and the last battle's report.
ILLYRIA_API const char* illyria_march_state() {
    static std::string s;
    if (!gMarch) return "{}";
    const March& m = *gMarch;
    char buf[320];
    std::snprintf(buf, sizeof buf, "{\"stage\":%d,\"of\":%d,\"next\":\"%s\",\"over\":%s,\"won\":%s,\"lost\":%s,\"supplied\":%s,\"purse\":%d,\"budget\":%d,\"men\":%d,\"easy\":%s,\"fighting\":%s,\"squads\":[",
                  m.stage, March::kBattles, m.over() ? "" : March::stageInfo(m.stage).name, m.over() ? "true" : "false", m.won() ? "true" : "false", m.lost ? "true" : "false",
                  m.supplied() ? "true" : "false", m.purse, m.budget, m.men(), m.easy ? "true" : "false", gMarchBattle && !gMarchSettled ? "true" : "false");
    s = buf;
    for (size_t i = 0; i < m.squads.size(); ++i) {
        const March::Squad& q = m.squads[i];
        int rank = 0, veterans = 0, hp = 0;
        for (const March::Man& man : q.men) rank = std::max(rank, man.rank), veterans += man.rank >= 2, hp += man.hp;
        std::snprintf(buf, sizeof buf, "%s{\"i\":%zu,\"name\":\"%s\",\"type\":\"%s\",\"men\":%zu,\"full\":%d,\"rank\":%d,\"veterans\":%d,\"health\":%d,\"kills\":%d,\"battles\":%d,\"cost\":%d,\"fixed\":%s}",
                      i ? "," : "", i, q.name.c_str(), illyria::sim::unitTypeName(q.type), q.men.size(), q.full, rank, veterans, hp / std::max<int>(1, static_cast<int>(q.men.size())) / 10, q.kills,
                      q.battles, m.reinforceCost(i), March::irreplaceable(q.type) && m.reinforceCost(i) == 0 ? "true" : "false");
        s += buf;
        // What it carries of its satchels and missiles (those with a load: a dwarf, a wizard, an engine), for the camp's list.
        int carried = 0, full = 0;
        m.load(i, carried, full);
        if (full > 0) {
            s.pop_back();
            std::snprintf(buf, sizeof buf, ",\"load\":%d,\"loadFull\":%d,\"resupply\":%d,\"stones\":%s}", carried, full, m.resupplyCost(i), m.siegeTrain(i) ? "true" : "false");
            s += buf;
        }
        // The fire option in camp (March::fireCost): a plain squad that may be given it ("fireLine": what and for how much),
        // or one with it and stores spent ("fire": it has it; "fireCost": gold to make them up; "fireName": what they are).
        if (illyria::sim::fireOption(q.type)) {
            s.pop_back();
            const int cost = m.fireCost(i);
            std::snprintf(buf, sizeof buf, ",\"fire\":%s,\"fireCost\":%d,\"fireName\":\"%s\",\"fireLine\":\"%s\"}", q.fire ? "true" : "false", cost, illyria::sim::fireStoreName(q.type),
                          q.fire ? "" : fireLine(q.type, cost).c_str());
            s += buf;
        }
    }
    s += "],";
    jsonList(s, "gone", m.gone);
    s += ",\"stages\":[";
    for (int k = 0; k < March::kBattles; ++k) s += std::string(k ? ",\"" : "\"") + March::stageInfo(k).name + "\"";
    s += "],";
    marchReport(s);
    s += "}";
    return s.c_str();
}
// A saved march put in the book (not yet fought on: illyria_start_mode("march", "{}") fights its next battle). 0: unreadable.
ILLYRIA_API int illyria_march_load(const char* save) {
    March m;
    if (!save || !March::load(save, m)) return 0;
    gMarch = std::make_unique<March>(std::move(m));
    return 1;
}
// The book as a line of text to keep ("" with no march, or while a battle of it is being fought: the save is of the camp).
ILLYRIA_API const char* illyria_march_stages() {
    static std::string s;
    s = "[";
    for (int k = 0; k < March::kBattles; ++k) s += std::string(k ? ",\"" : "\"") + March::stageInfo(k).name + "\"";
    s += "]";
    return s.c_str();
}
// Whether the army can recruit and resupply after battle `stage` of the walk (March::suppliesAfter).
ILLYRIA_API int illyria_march_supplies(int stage) { return March::suppliesAfter(stage) ? 1 : 0; }
ILLYRIA_API const char* illyria_march_save() {
    static std::string s;
    s = gMarch && !(gMarchBattle && !gMarchSettled) ? gMarch->save() : "";
    return s.c_str();
}
// The purse fills a squad's gaps (as many men as it pays for); -1: every squad it can, the most worn first. How many joined.
ILLYRIA_API int illyria_march_reinforce(int squad) {
    if (!gMarch || (gMarchBattle && !gMarchSettled)) return 0;
    return squad < 0 ? gMarch->reinforceAll() : gMarch->reinforce(static_cast<size_t>(squad));
}
// A squad's satchels and missiles made up from the purse, and nothing else (a train's stones: March::resupply). 1: done.
ILLYRIA_API int illyria_march_resupply(int squad) {
    if (!gMarch || (gMarchBattle && !gMarchSettled) || squad < 0) return 0;
    return gMarch->resupply(static_cast<size_t>(squad)) ? 1 : 0;
}
// The fire option in camp: the squad is given it, or its spent bottles or fire arrows are made up (March::buyFire). 1: done.
ILLYRIA_API int illyria_march_fire(int squad) {
    if (!gMarch || (gMarchBattle && !gMarchSettled) || squad < 0) return 0;
    return gMarch->buyFire(static_cast<size_t>(squad)) ? 1 : 0;
}
// The lost battle again, with the army as it came to it (then illyria_start "march" {}): 0 when there is none to fight.
ILLYRIA_API int illyria_march_retry() { return gMarch && gMarch->retry() ? 1 : 0; }
// The march given up, or put away once over.
ILLYRIA_API void illyria_march_end() {
    gMarch.reset();
    gMarchBattle = false;
}

// The conquest as text, to keep in a save slot ("" when none is being played).
ILLYRIA_API const char* illyria_conquest_save() {
    if (!app || !app->camp.c || !app->camp.on) return "";
    app->saved = app->camp.c->save();
    return app->saved.c_str();
}
// The lord whose war a save is (0-7; -1: not a save), for the list of saved games.
ILLYRIA_API int illyria_conquest_saved_lord(const char* save) { return illyria::sim::Conquest::savedPlayer(save ? save : ""); }
ILLYRIA_API void illyria_conquest_set_speed(int speed) {
    if (app) app->camp.speed = std::clamp(speed, 1, 8);
}

}  // extern "C"

namespace illyria::run {

namespace {
// Whether this click follows on the last one's heels, in its place.
bool twice(float x, float y) {
    constexpr double kTwiceMs = 420;
    const double now = platform::nowMs();
    const float near = 14.0f * ::app->pixelRatio;
    const bool again = now - ::app->orderedAt < kTwiceMs && std::abs(x - ::app->orderedX) < near && std::abs(y - ::app->orderedY) < near;
    ::app->orderedAt = now, ::app->orderedX = x, ::app->orderedY = y;
    return again;
}
}  // namespace

bool start() {
    ::app = new App();
    ::app->gestures = std::make_unique<Gestures>(::app->camera, [](float x, float y) { clickAt(x, y); });
    // A right click on the battlefield: an order, never a selection.
    // Clicked twice it is run, not walked.
    ::app->gestures->setSecondaryTap([](float x, float y) {
        // On one of the dead picked out: bury them.
        if (::app->camp.on && !::app->camp.bodies.empty())
            if (const uint32_t man = bodyUnder(x, y); man && bodyMarked(man) && illyria_conquest_bury()) return;
        // On the tomb of a ruin whose guard is down: open it.
        if (::app->camp.on)
            if (const auto* p = ::app->camp.c->tombFor(::app->battle->selectedStack())) {
                const auto& at = ::app->camp.c->continent().sites()[static_cast<size_t>(p->site)].pos;
                const V3 o = ::app->battle->origin();
                // (Its house is 9 m high: a click on its roof falls on the ground behind it. By where it stands on the screen.)
                int32_t mx, my;
                ::app->camp.c->ruinSpot(*p, 0, 300, mx, my);
                bool on = false;
                for (float up = 2.6f; up < 9.0f && !on; up += 1.2f) {
                    float sx = 0, sy = 0;
                    const V3 mid{static_cast<float>(mx) / 1000.0f - o.x, static_cast<float>(my) / 1000.0f - o.y, static_cast<float>(at.z.toDouble()) + up};
                    const float px = static_cast<float>(::app->camera.height()) / (2.0f * std::tan(Camera::kFovY / 2)) / std::max(1.0f, (mid - ::app->camera.eye()).length());
                    on = ::app->camera.project(mid, sx, sy) && std::hypot(sx - x, sy - y) < 3.2f * px;
                }
                if (on && illyria_conquest_open_tomb()) return;
            }
        const bool again = twice(x, y);
        // Shift: a route laid point by point. The men wait while it is laid; its last point clicked twice, they go (or when
        // Shift is let go: illyria_set_shift).
        if (::app->routing && again) {
            ::app->routing = false;
            ::app->battle->releasePlan();
            return;
        }
        if (::app->mouse && ::app->shift && !::app->battle->planning() && ::app->battle->selectionSize() > 0) ::app->routing = true, ::app->battle->setPlanning(true);
        ::app->battle->setHurry(again && !::app->routing);
        ::app->battle->orderTap(::app->camera, x, y, ::app->pixelRatio, ::app->shift);
        ::app->battle->setHurry(false);
    });
    // A press held on the battlefield: a selection box, or a move's facing line.
    ::app->gestures->setHold(
        [](float x, float y, bool box) {
            // A mouse's right button held: a facing line, and only with men to order.
            if (::app->mouse && !box && ::app->battle->selectionSize() == 0) return false;
            ::app->pressX = x, ::app->pressY = y;
            ::app->boxPress = box;
            return ::app->battle->pressBegin(::app->camera, x, y, ::app->pixelRatio, box);
        },
        [](float x, float y) { ::app->battle->pressMove(::app->camera, x, y); },
        [](float x, float y, bool cancelled) {
            // A mouse's click is a press that never became a box: the town's, or a selection's.
            const bool click = ::app->mouse && ::app->boxPress && !cancelled &&
                               std::abs(x - ::app->pressX) < 12.0f * ::app->pixelRatio && std::abs(y - ::app->pressY) < 12.0f * ::app->pixelRatio;
            ::app->boxPress = false;
            if (click) {
                ::app->battle->pressEnd(::app->camera, x, y, true, ::app->shift);
                clickAt(::app->pressX, ::app->pressY);
                return;
            }
            const bool dead = !cancelled && ::app->battle->drag().mode == Battle::Drag::Mode::Box && boxBodies(::app->pressX, ::app->pressY, x, y, ::app->shift);
            ::app->battle->pressEnd(::app->camera, x, y, cancelled || dead, ::app->shift);
        });
    newBattle();
    resizeCanvas();
    if (!::app->renderer.init(*::app->battle)) return false;
    fetchModels(::app->renderer);
    startIntro();
    return true;
}

bool frame() { return ::frame(); }

}  // namespace illyria::run
