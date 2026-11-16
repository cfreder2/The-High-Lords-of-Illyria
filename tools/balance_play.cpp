// `illyria_balance play SCRIPT [seed] [shift]`: a play script of the desktop harness (docs/PLAYTEST.md) run headless
// through the game's own Battle, its camera and its taps, with no window and no frames (docs/BALANCE.md, "The field
// plan"). The desktop harness lands a key or a click on whichever frame follows its wait, so two runs of one script
// differ by a few ticks; here every wait is exact, and `shift` delays every input given after Enter by that many ticks
// (the same script, its timing moved). Only what a battle's scripts use is read: size, start skirmish (budget, deploy, defend), camera,
// select, click right/left, mouse, key return/period/y/z/b/k, wait_ticks, stats, quit; shots, speeds and real-time
// waits are skipped.
//   PLAY_SKILL=0|1|2  Easy, Normal (default), Hard        PLAY_LOG=1  every notice and event, with its tick
//   PLAY_MARCH=1      after a script that began `start march`, the March carried on headless (balance_siege.cpp, marchCarryOn)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/camera.h"
#include "illyria/game/march.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/units.h"

using namespace illyria;
using namespace illyria::game;

// PLAY_MARCH=1, after a script that began `start march`: the March carried on from its first battle, headless, with
// the plan of each stage (balance_siege.cpp).
void marchCarryOn(March& m, std::unique_ptr<Battle>& b, uint64_t seed);

namespace {

struct Played {
    int outcome = 0, seconds = 0, killed = 0, lost = 0;
    int rallies = 0, rallied = 0, rallyRefused = 0;  // presses of Y: that turned men back, the men, and refused
    // The refusals: the battle was over (or his host had quit the field: nobody of it rallies again); nobody of his was broken; broken men, none in his call; men in his call, but he had just called.
    int rallyOver = 0, rallyNone = 0, rallyFar = 0, rallyWait = 0;
    int rallyNoLord = 0;                             // ... or his lord was dead
    int answers = 0, answerNone = 0;                 // presses of the full stop: a squad sent, and nobody calling or free
    int foeIn = 0, foeWing = 0;                      // when the computer's host went in (s; 0: never), and on which wing
    std::vector<std::pair<int, int>> every15;        // the living of each side every 15 s
    int brokenDead[2] = {}, brokenToHorse[2] = {};   // men cut down while broken (mine, the foe's), and of those by riders
    int engineKills[2] = {};                         // kills credited to engines (mine, the foe's)
    int stones = 0, stonesFull = 0;                  // the stones my engines have left, of their carts
};

// PLAY_DIAG=1: what the battle was made of. Every death by who dealt it and what the dead man was doing, in 15 s bins
// and by squad; arrows loosed and landed by side; when each squad first broke.
struct Diag {
    enum Killer { Bow, Foot, Horse, Engine, Nobody, kKillers };
    enum State { Fighting, Marching, Posted, Standing, Broken, kStates };
    static constexpr int kBin = 15, kBins = 40;
    int deaths[2][kBins][kKillers] = {};
    int states[2][kKillers][kStates] = {};
    int arrows[2][kBins] = {}, arrowHits[2][kBins] = {}, arrowOwn[2] = {};
    // Arrows that wounded a man of the shooter's own side (Hit, not caught on a shield), and bowman-seconds spent holding
    // a shot for a friend in the way (Unit::heldFor; docs/BALANCE.md, "Bowmen hold for friends").
    int arrowOwnHit[2] = {}, holdSeconds[2] = {};
    int flankWords[2] = {};
    int bowSeconds[2][kBins][4] = {};  // a side's bowmen, each second: marching, standing with a foe in reach, standing with none, broken
    std::vector<int> squadLost[kKillers];
    std::vector<int> squadBroke;
    std::map<sim::EntityId, sim::PlayerId> arrowOwner;
    std::vector<std::string> lines;
    // Broken men cut down, by side: [after his host had quit][the killer horse, foot, other][secs since he broke: <5, 5-15, 15+]
    // and how far from where he broke; the killer on an order of his commander's or of his own.
    std::map<sim::EntityId, uint32_t> brokeTick;
    // Each man of foot at his first blow given or taken in a melee: in his formation (World::formed), out of it, or out of order.
    std::set<sim::EntityId> met;
    int meetFormed[2] = {}, meetLoose[2] = {}, meetDisordered[2] = {};
    int cut[2][2][3][3] = {}, cutOrdered[2] = {}, cutFar[2][3] = {}, cutLordNear[2] = {};

    void observe(const Battle& b) {
        const sim::World& w = b.world();
        const size_t n = b.squads().size();
        for (auto& v : squadLost) v.resize(n, 0);
        squadBroke.resize(n, -1);
        const int sec = static_cast<int>(w.tick() / sim::kTicksPerSecond), bin = std::min(kBins - 1, sec / kBin);
        for (const sim::Projectile& p : w.projectiles())
            if (p.kind == sim::ProjectileKind::Arrow && !p.thrown && !arrowOwner.count(p.id)) arrowOwner[p.id] = p.owner, ++arrows[p.owner == Battle::kPlayer ? 0 : 1][bin];
        for (const sim::ImpactEvent& e : w.impacts()) {
            if ((e.kind != sim::ImpactEvent::Kind::Hit && e.kind != sim::ImpactEvent::Kind::Blocked) || e.projectile == sim::kNoEntity || e.hitUnit == sim::kNoEntity) continue;
            const auto it = arrowOwner.find(e.projectile);
            if (it == arrowOwner.end()) continue;
            const int side = it->second == Battle::kPlayer ? 0 : 1;
            if (w.units()[e.hitUnit - 1].owner == it->second) ++arrowOwn[side], arrowOwnHit[side] += e.kind == sim::ImpactEvent::Kind::Hit;
            else if (e.kind == sim::ImpactEvent::Kind::Hit) ++arrowHits[side][bin];
        }
        for (const sim::TacticEvent& e : w.tactics())
            if (e.kind == sim::TacticEvent::Kind::Flanked || e.kind == sim::TacticEvent::Kind::Rear || e.kind == sim::TacticEvent::Kind::Broken) ++flankWords[e.owner == Battle::kPlayer ? 0 : 1];
        for (const sim::Unit& u : w.units()) {
            if (u.alive() && u.engaged && !u.stats.mounted && u.stats.melee.damage > 0 && !sim::missileTroop(u.stats) && met.insert(u.id).second) {
                const int side = u.owner == Battle::kPlayer ? 0 : 1;
                if (u.disorder > 0) ++meetDisordered[side];
                else if (w.formed(u)) ++meetFormed[side];
                else ++meetLoose[side];
            }
            if (u.alive() && u.routed && !brokeTick.count(u.id)) brokeTick[u.id] = w.tick();
            else if (u.alive() && !u.routed) brokeTick.erase(u.id);
        }
        for (const sim::DeathEvent& d : w.deathEvents()) {
            const sim::Unit& v = w.units()[d.unit - 1];
            const sim::Unit* k = d.killer != sim::kNoEntity ? w.findUnit(d.killer) : nullptr;
            if (v.routed && (d.owner == Battle::kPlayer || d.owner == Battle::kEnemy)) {
                const int side = d.owner == Battle::kPlayer ? 0 : 1;
                const uint32_t since = brokeTick.count(v.id) ? (w.tick() - brokeTick.at(v.id)) / sim::kTicksPerSecond : 0;
                const int kind = k == nullptr ? 2 : k->stats.mounted ? 0 : k->stats.ranged.muzzleSpeed > sim::Fixed::zero() ? 2 : 1;
                ++cut[side][w.sideBroken(d.owner) ? 1 : 0][kind][since < 5 ? 0 : since < 15 ? 1 : 2];
                cutOrdered[side] += k != nullptr && sim::World::hasOrder(*k);
                const double far = (v.pos - v.brokeAt).flat().length().toDouble();
                ++cutFar[side][far < 15 ? 0 : far < 40 ? 1 : 2];
                for (const sim::Unit& l : w.units())
                    if (l.alive() && l.owner == d.owner && l.stats.type == static_cast<uint8_t>(sim::UnitType::Hero) && (l.pos - v.pos).flat().length() < sim::Fixed::fromInt(40)) {
                        ++cutLordNear[side];
                        break;
                    }
            }
            const Killer by = k == nullptr ? Nobody
                              : k->stats.gait == sim::Gait::Wheeled ? Engine
                              : (k->stats.ranged.muzzleSpeed > sim::Fixed::zero() && d.cause == sim::DamageType::Pierce && (k->pos - v.pos).flat().lengthSq() > sim::Fixed::fromInt(25)) ? Bow
                              : k->stats.mounted ? Horse : Foot;
            const State st = v.routed ? Broken : (v.engaged || v.foe != sim::kNoEntity) ? Fighting : v.hasMoveTarget ? Marching : v.posted ? Posted : Standing;
            const int side = d.owner == Battle::kPlayer ? 0 : 1;
            ++deaths[side][bin][by];
            ++states[side][by][st];
            if (const int q = b.squadOfNumber(v.squad); q >= 0) ++squadLost[by][static_cast<size_t>(q)];
        }
        if (w.tick() % sim::kTicksPerSecond == 0)
            for (const sim::Unit& u : w.units()) {
                if (!u.alive() || u.stats.ranged.autoRange <= sim::Fixed::zero() || u.stats.gait == sim::Gait::Wheeled || u.stats.ranged.muzzleSpeed <= sim::Fixed::zero()) continue;
                bool inReach = false;
                for (const sim::Unit& o : w.units())
                    if (o.alive() && o.owner != u.owner && !o.routed && (o.pos - u.pos).flat().lengthSq() <= u.stats.ranged.autoRange * u.stats.ranged.autoRange) {
                        inReach = true;
                        break;
                    }
                ++bowSeconds[u.owner == Battle::kPlayer ? 0 : 1][bin][u.routed ? 3 : u.hasMoveTarget ? 0 : inReach ? 1 : 2];
                holdSeconds[u.owner == Battle::kPlayer ? 0 : 1] += u.heldFor > 0;
            }
        if (w.tick() % sim::kTicksPerSecond == 0)
            for (size_t i = 0; i < n; ++i) {
                int alive = 0, routed = 0;
                for (sim::EntityId id : b.squads()[i].members) alive += w.units()[id - 1].alive(), routed += w.units()[id - 1].alive() && w.units()[id - 1].routed;
                if (squadBroke[i] < 0 && alive > 0 && routed * 2 >= alive) squadBroke[i] = sec;
            }
    }

    void print(const Battle& b) const {
        // One line to grep: arrows loosed, that wounded a foe, that wounded a friend (and caught on a friend's shield), and
        // bowman-seconds held for friends; mine, then the foe's.
        std::printf("  arrows");
        for (int side = 0; side < 2; ++side) {
            int loosed = 0, hit = 0, inReach = 0;
            for (int bin = 0; bin < kBins; ++bin) loosed += arrows[side][bin], hit += arrowHits[side][bin], inReach += bowSeconds[side][bin][1];
            std::printf(" %s loosed %d foe %d own %d blocked %d held %d reach %d;", side == 0 ? "mine" : "foe", loosed, hit, arrowOwnHit[side], arrowOwn[side] - arrowOwnHit[side],
                        holdSeconds[side], inReach);
        }
        std::printf("\n");
        static const char* kBy[] = {"arrows", "foot", "horse", "engines", "nobody"};
        static const char* kSt[] = {"fighting", "marching", "posted", "standing", "broken"};
        for (int side = 0; side < 2; ++side) {
            std::printf("  %s dead, by who killed them (15 s bins: arrows/foot/horse/engines/nobody):\n   ", side == 0 ? "mine" : "the foe's");
            int total[kKillers] = {};
            for (int bin = 0; bin < kBins; ++bin) {
                int any = 0;
                for (int k = 0; k < kKillers; ++k) any += deaths[side][bin][k], total[k] += deaths[side][bin][k];
                if (any) std::printf(" %d:%d/%d/%d/%d/%d", bin * kBin, deaths[side][bin][0], deaths[side][bin][1], deaths[side][bin][2], deaths[side][bin][3], deaths[side][bin][4]);
            }
            std::printf("\n    total");
            for (int k = 0; k < kKillers; ++k) std::printf(" %s %d", kBy[k], total[k]);
            std::printf("\n    what the dead were doing:");
            for (int st = 0; st < kStates; ++st) {
                int sum = 0;
                for (int k = 0; k < kKillers; ++k) sum += states[side][k][st];
                std::printf(" %s %d (to arrows %d)", kSt[st], sum, states[side][Bow][st]);
            }
            std::printf("\n    by killer and what the dead man was doing (fighting/marching/posted/standing/broken):");
            for (int k = 0; k < kKillers; ++k)
                std::printf(" %s %d/%d/%d/%d/%d", kBy[k], states[side][k][0], states[side][k][1], states[side][k][2], states[side][k][3], states[side][k][4]);
            int loosed = 0, hit = 0;
            for (int bin = 0; bin < kBins; ++bin) loosed += arrows[side][bin], hit += arrowHits[side][bin];
            std::printf("\n    its arrows: %d loosed, %d wounded a foe, %d struck its own; told flanked or hit from behind %d times\n    arrows loosed by 15 s:", loosed, hit, arrowOwn[side], flankWords[side]);
            for (int bin = 0; bin < kBins; ++bin)
                if (arrows[side][bin]) std::printf(" %d:%d", bin * kBin, arrows[side][bin]);
            std::printf("\n    its bowmen each second (marching/standing in reach/standing out of reach/broken), by 15 s:");
            for (int bin = 0; bin < kBins; ++bin)
                if (bowSeconds[side][bin][0] + bowSeconds[side][bin][1] + bowSeconds[side][bin][2] + bowSeconds[side][bin][3])
                    std::printf(" %d:%d/%d/%d/%d", bin * kBin, bowSeconds[side][bin][0] / kBin, bowSeconds[side][bin][1] / kBin, bowSeconds[side][bin][2] / kBin, bowSeconds[side][bin][3] / kBin);
            std::printf("\n    broken men cut down (by horse/foot/other, <5 s/5-15 s/15+ s since they broke): in the battle");
            for (int q = 0; q < 2; ++q) {
                if (q == 1) std::printf("; after the host quit");
                for (int kk = 0; kk < 3; ++kk) std::printf(" %d/%d/%d", cut[side][q][kk][0], cut[side][q][kk][1], cut[side][q][kk][2]);
            }
            std::printf("; foot at their first melee: formed %d, out of formation %d, out of order %d", meetFormed[side], meetLoose[side], meetDisordered[side]);
            std::printf("; the killer on an order %d; from where he broke <15/15-40/40+ m %d/%d/%d; within 40 m of his lord %d\n", cutOrdered[side], cutFar[side][0], cutFar[side][1], cutFar[side][2], cutLordNear[side]);
        }
        for (size_t i = 0; i < b.squads().size(); ++i) {
            const Squad& q = b.squads()[i];
            int lost = 0;
            for (int k = 0; k < kKillers; ++k) lost += squadLost[k][i];
            std::printf("    %-5s %-18s %2d of %2zu lost (arrows %d, foot %d, horse %d, engines %d, nobody %d)%s\n", q.owner == Battle::kPlayer ? "mine" : "foe", q.name.c_str(), lost,
                        q.members.size(), squadLost[0][i], squadLost[1][i], squadLost[2][i], squadLost[3][i], squadLost[4][i],
                        squadBroke[i] >= 0 ? (" broke at " + std::to_string(squadBroke[i]) + " s").c_str() : "");
        }
    }
};

Played playScript(const std::string& path, uint64_t seed, int shift, bool quiet) {
    Played out;
    std::ifstream in(path);
    if (!in) {
        std::fprintf(stderr, "play: cannot read %s\n", path.c_str());
        return out;
    }
    const int skill = std::getenv("PLAY_SKILL") ? std::atoi(std::getenv("PLAY_SKILL")) : 1;
    const bool log = std::getenv("PLAY_LOG") != nullptr, diagOn = std::getenv("PLAY_DIAG") != nullptr;
    const int mapEvery = std::getenv("PLAY_MAP") ? std::atoi(std::getenv("PLAY_MAP")) : 0;
    Diag diag;
    std::unique_ptr<Battle> b;
    std::unique_ptr<March> march;  // `start march`
    Camera camera;
    float w = 1600, h = 900;
    int startMine = 0, startFoe = 0;
    bool begun = false;
    uint32_t eventSeen = 0, noticeSeen = 0;
    std::string eventText;
    const auto count = [&](int& mine, int& foe) {
        mine = foe = 0;
        for (const sim::Unit& u : b->world().units())
            if (u.present() && u.alive()) (u.owner == Battle::kPlayer ? mine : foe) += 1;
    };
    const auto tell = [&] {
        if (!log || !b) return;
        // (The strip forgets old lines: what is new is what follows the last line told.)
        size_t from = 0;
        for (size_t i = b->events().size(); i-- > 0;)
            if (b->events()[i].at == eventSeen && b->events()[i].text == eventText) {
                from = i + 1;
                break;
            }
        for (size_t i = from; i < b->events().size(); ++i) {
            if (from == 0 && !eventText.empty() && b->events()[i].at < eventSeen) continue;
            std::printf("  %5u event  %s\n", b->world().tick(), b->events()[i].text.c_str());
            eventSeen = b->events()[i].at, eventText = b->events()[i].text;
        }
        if (b->noticeTick() != noticeSeen && !b->notice().empty()) noticeSeen = b->noticeTick(), std::printf("  %5u notice %s\n", b->world().tick(), b->notice().c_str());
    };
    const auto run = [&](int ticks) {
        for (int t = 0; t < ticks && b && !b->over(); ++t) {
            b->advance(1.0 / sim::kTicksPerSecond + 1e-6);
            if (diagOn) diag.observe(*b);
            for (const sim::DeathEvent& d : b->world().deathEvents()) {
                const sim::Unit& v = b->world().units()[d.unit - 1];
                if (!v.routed || (d.owner != Battle::kPlayer && d.owner != Battle::kEnemy)) continue;
                const sim::Unit* k = d.killer != sim::kNoEntity ? b->world().findUnit(d.killer) : nullptr;
                const int side = d.owner == Battle::kPlayer ? 0 : 1;
                ++out.brokenDead[side], out.brokenToHorse[side] += k != nullptr && k->stats.mounted;
            }
            if (b->world().tick() % (15 * sim::kTicksPerSecond) == 0) {
                int mine, foe;
                count(mine, foe);
                out.every15.push_back({mine, foe});
            }
            tell();
            if (mapEvery > 0 && b->world().tick() % static_cast<uint32_t>(mapEvery * sim::kTicksPerSecond) == 0) {
                // PLAY_MAP=N: where every squad is each N seconds (x, y from the field's middle; living, broken, fighting,
                // posted, marching).
                std::printf("  map at %u s\n", b->world().tick() / sim::kTicksPerSecond);
                for (const Squad& q : b->squads()) {
                    int alive = 0, broken = 0, fighting = 0, posted = 0, marching = 0;
                    double x = 0, y = 0;
                    for (sim::EntityId id : q.members) {
                        const sim::Unit& u = b->world().units()[id - 1];
                        if (!u.alive()) continue;
                        ++alive, broken += u.routed, fighting += u.engaged || u.foe != sim::kNoEntity, posted += u.posted, marching += u.hasMoveTarget;
                        x += u.pos.x.toDouble(), y += u.pos.y.toDouble();
                    }
                    if (alive == 0) continue;
                    const V3 o = b->origin();
                    std::printf("    %-4s %-18s %4.0f %4.0f  %2d alive, %2d broken, %2d fighting, %2d posted, %2d marching\n", q.owner == Battle::kPlayer ? "mine" : "foe", q.name.c_str(),
                                x / alive - o.x, y / alive - o.y, alive, broken, fighting, posted, marching);
                }
            }
        }
    };
    bool shifted = false;
    // An input after Enter lands `shift` ticks late; the wait that follows it is shorter by as much, so the script keeps its clock.
    int owed = 0;
    const auto late = [&] {
        if (!begun || shift <= 0 || shifted) return;
        run(shift);
        owed += shift;
        shifted = true;
    };
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string verb;
        if (!(ss >> verb) || verb[0] == '#') continue;
        if (verb == "size") {
            ss >> w >> h;
        } else if (verb == "start") {
            std::string mode, map, word;
            ss >> mode;
            if (mode != "march") ss >> map;  // (`start march budget N deploy`: no map)
            SkirmishSetup setup;
            bool deploy = false;
            while (ss >> word) {
                if (word == "budget") ss >> setup.budget;
                else if (word == "deploy") deploy = true;
                else if (word == "defend") setup.defend = true;
            }
            setup.easy = skill == 0, setup.hard = skill == 2;
            if (mode == "march") {
                // The app's: the army a lord buys for the purse (450 unless said), each battle seeded by its stage.
                march = std::make_unique<March>(March::begin(buyArmy(setup.budget > 0 ? setup.budget : 450, true), skill == 0));
                b = std::make_unique<Battle>(seed + static_cast<uint64_t>(march->stage), march->scenario(), march->setup());
            } else {
            const Scenario scenario = map == "ford" ? Scenario::Ford : map == "siege" ? Scenario::Siege : map == "capital" ? Scenario::Capital : Scenario::Field;
            if (scenario == Scenario::Ford && setup.budget == 0) setup.budget = kFordPurse;
            b = std::make_unique<Battle>(seed, scenario, setup);
            }
            b->setAiSkill(static_cast<Battle::AiSkill>(skill));
            b->setDeploying(deploy);
            b->setMouseScheme(true);
            begun = !deploy;
            const V3 o = b->origin();
            camera = Camera();
            camera.setBounds(-o.x, -o.y, sim::Continent::kWidth - o.x, sim::Continent::kHeight - o.y);
            Battle* raw = b.get();
            camera.setHeightFn([raw](float x, float y) { return raw->heightAt(x, y); });
            camera.setViewport(w, h);
            count(startMine, startFoe);
        } else if (!b) {
            continue;
        } else if (verb == "camera") {
            float x, y, d, yaw;
            ss >> x >> y >> d >> yaw;
            camera.lookAt(x, y, d);
            camera.rotate(yaw - camera.yaw());
        } else if (verb == "select") {
            std::string which;
            ss >> which;
            late();
            if (which == "all") {
                std::vector<sim::EntityId> all;
                for (const Squad& q : b->squads())
                    if (b->controllable(q)) all.insert(all.end(), q.members.begin(), q.members.end());
                b->select(all);
            } else {
                b->selectSquad(std::atoi(which.c_str()));
            }
        } else if (verb == "click") {
            std::string which;
            float x = 0, y = 0;
            ss >> which >> x >> y;
            late();
            camera.settle();
            if (which == "right") b->orderTap(camera, x, y, 1.0f, false);
            else b->selectTap(camera, x, y, 1.0f, false);
            tell();
        } else if (verb == "key") {
            std::string key;
            ss >> key;
            if (key == "return") {
                if (b->deploying()) b->beginBattle(), begun = true;
                continue;
            }
            late();
            if (key == "period") {
                V3 at;
                // (PLAY_KEEP_CAMERA: the view stays, so the clicks that follow land where the script's author saw them;
                // the game takes the player to the caller, and a script's fixed clicks then land somewhere else.)
                if (b->answerCall(at) && std::getenv("PLAY_KEEP_CAMERA") == nullptr) camera.lookAt(at.x, at.y, camera.distance());
                (b->notice().find("answer the call") != std::string::npos && b->noticeTick() == b->world().tick() ? out.answers : out.answerNone) += 1;
            } else if (key == "y") {
                const int heard = b->rallyState().heard;
                if (log) {
                    // Where the broken men are from the lord, at the press.
                    const sim::Unit* lord = nullptr;
                    for (const sim::Unit& u : b->world().units())
                        if (u.alive() && u.owner == Battle::kPlayer && u.stats.type == static_cast<uint8_t>(sim::UnitType::Hero)) lord = &u;
                    int broken = 0, in40 = 0, in60 = 0, in80 = 0, in120 = 0;
                    double nearest = 1e9;
                    for (const sim::Unit& u : b->world().units()) {
                        if (!u.alive() || u.owner != Battle::kPlayer || !u.routed || lord == nullptr) continue;
                        const double d = (u.pos - lord->pos).flat().length().toDouble();
                        ++broken, in40 += d < 40, in60 += d < 60, in80 += d < 80, in120 += d < 120;
                        nearest = std::min(nearest, d);
                    }
                    std::printf("  %5u rally  broken %d: within 40 m %d, 60 m %d, 80 m %d, 120 m %d; nearest %.0f m; cooldown %d s\n", b->world().tick(), broken, in40, in60, in80, in120,
                                broken ? nearest : 0.0, b->rallyState().cooldown);
                }
                int broken = 0, inCall = 0;
                bool lordLives = false;
                {
                    const sim::Unit* lord = nullptr;
                    for (const sim::Unit& u : b->world().units())
                        if (u.alive() && u.owner == Battle::kPlayer && u.stats.type == static_cast<uint8_t>(sim::UnitType::Hero)) lord = &u;
                    for (const sim::Unit& u : b->world().units()) {
                        if (!u.alive() || u.owner != Battle::kPlayer || !u.routed) continue;
                        ++broken;
                        inCall += lord != nullptr && (u.pos - lord->pos).flat().length() < sim::World::kRallyEarshot;
                    }
                    lordLives = lord != nullptr;
                }
                if (b->orderRally()) ++out.rallies, out.rallied += heard;
                else ++out.rallyRefused, ++(b->decided() || b->world().sideBroken(Battle::kPlayer) ? out.rallyOver : !lordLives ? out.rallyNoLord : broken == 0 ? out.rallyNone : inCall == 0 ? out.rallyFar : out.rallyWait);
            } else if (key == "z") {
                b->setOrderMode(b->orderMode() == Battle::OrderMode::Attack ? Battle::OrderMode::Normal : Battle::OrderMode::Attack);
            } else if (key == "b") {
                b->stopSelected();
            } else if (key == "k") {
                b->holdSelected();
            }
            tell();
        } else if (verb == "wait_ticks") {
            int n = 0;
            ss >> n;
            const int less = std::min(owed, n);
            owed -= less;
            run(n - less);
            shifted = false;
        } else if (verb == "stats" && !quiet) {
            int mine, foe;
            count(mine, foe);
            std::printf("stats tick=%u mine=%d/%d foe=%d/%d outcome=%d\n", b->world().tick(), mine, startMine, foe, startFoe, b->outcome());
        } else if (verb == "quit") {
            break;
        }
    }
    if (!b) return out;
    if (march && std::getenv("PLAY_MARCH")) marchCarryOn(*march, b, seed);
    int mine, foe;
    count(mine, foe);
    out.outcome = b->outcome();
    out.seconds = b->result().seconds;
    out.killed = startFoe - foe, out.lost = startMine - mine;
    for (const Squad& q : b->squads())
        if (roleOf(q.type) == Role::Siege && (q.owner == Battle::kPlayer || q.owner == Battle::kEnemy)) out.engineKills[q.owner == Battle::kPlayer ? 0 : 1] += b->standing(q).kills;
    for (const sim::Unit& u : b->world().units())
        if (u.owner == Battle::kPlayer && u.present() && u.stats.ranged.kind == sim::ProjectileKind::Stone) out.stones += u.alive() ? u.ammo : 0, out.stonesFull += u.stats.ranged.ammo;
    out.foeIn = static_cast<int>(b->aiPlan().assaultTick / sim::kTicksPerSecond), out.foeWing = b->aiPlan().wing;
    if (diagOn) diag.print(*b);
    return out;
}

}  // namespace

// One script on each seed and each shift: a line a run, then the spread of the losses over the shifts of each seed.
void playScripts(const char* path, const std::vector<uint64_t>& seeds, int shifts) {
    std::printf("%s\n", path);
    int worst = 0, total = 0, runs = 0, won = 0;
    for (const uint64_t seed : seeds) {
        int lo = 1 << 30, hi = 0;
        const int first = std::getenv("PLAY_FIRST_SHIFT") ? std::atoi(std::getenv("PLAY_FIRST_SHIFT")) : 0;  // (one shift alone, for a log of it)
        for (int shift = first; shift < first + shifts; ++shift) {
            const Played p = playScript(path, seed, shift, shifts > 1 || seeds.size() > 1);
            std::printf("  seed %llu shift %d: %s %d:%02d, lost %d, killed %d", static_cast<unsigned long long>(seed), shift, p.outcome == 1 ? "won" : p.outcome == 2 ? "lost" : "undecided",
                        p.seconds / 60, p.seconds % 60, p.lost, p.killed);
            if (p.rallies + p.rallyRefused > 0)
                std::printf("; Rally pressed %d: %d turned men back (%d men), %d refused (battle over %d, nobody broken %d, none in his call %d, he had just called %d, his lord dead %d)",
                            p.rallies + p.rallyRefused, p.rallies, p.rallied, p.rallyRefused, p.rallyOver, p.rallyNone, p.rallyFar, p.rallyWait, p.rallyNoLord);
            if (p.answers + p.answerNone > 0) std::printf("; full stop %d: %d sent", p.answers + p.answerNone, p.answers);
            std::printf("; engines killed: mine %d, the foe's %d", p.engineKills[0], p.engineKills[1]);
            if (p.stonesFull > 0) std::printf("; my stones left %d of %d", p.stones, p.stonesFull);
            std::printf("; cut down broken: mine %d (%d by horse), the foe's %d (%d by horse)", p.brokenDead[0], p.brokenToHorse[0], p.brokenDead[1], p.brokenToHorse[1]);
            std::printf("; the foe went in at %d s, wing %d\n", p.foeIn, p.foeWing);
            if (std::getenv("PLAY_TRACK")) {
                std::printf("    mine/foe by 15 s:");
                for (const auto& [mine, foe] : p.every15) std::printf(" %d/%d", mine, foe);
                std::printf("\n");
            }
            std::fflush(stdout);
            lo = std::min(lo, p.lost), hi = std::max(hi, p.lost);
            total += p.lost, ++runs, won += p.outcome == 1;
        }
        if (shifts > 1) std::printf("  seed %llu: lost %d to %d, spread %d\n", static_cast<unsigned long long>(seed), lo, hi, hi - lo);
        worst = std::max(worst, hi - lo);
    }
    if (runs > 1) std::printf("  mean lost %.1f, won %d of %d, widest spread on one seed %d\n", static_cast<double>(total) / runs, won, runs, worst);
}
