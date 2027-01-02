// `illyria_balance endings` and `illyria_balance sieges` (docs/BALANCE.md, "Every battle ends; outworks that cost"): whole
// battles of every kind, headless, through the Battle's own orders, as the play scripts of review 6 gave them.
//   endings [name ...]   the scripts that stalled or tailed (the Ford by the bridges, a capital and a village kept with no
//                        orders, the capital stormed, the Ford and the field with no orders): deaths every 30 s, the result
//                        and when, the works standing at the end. END_DIAG=1 prints what each squad of the computer's is at.
//   sieges [seeds]       the attacker's win rate and price at an even purse and at the game's own (half as much again),
//                        against a fortified capital, the same capital with its outworks taken away, and a village.
//                        SIEGE_ONLY="place purse side" runs one row; SIEGE_PLAN=1 has the player storm with a plan,
//                        SIEGE_PLAN=2 with review 7's (plan2Orders); SIEGE_PURSE the purse (450; the menu's is 300);
//                        SIEGE_ODDS=N the besiegers' purse in percent of the keepers'.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "illyria/game/arena.h"
#include "illyria/game/battle.h"
#include "illyria/game/march.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"

using namespace illyria;
using namespace illyria::game;

namespace {

constexpr int kTps = sim::kTicksPerSecond;

struct Count {
    int mine = 0, foe = 0;
};
Count living(const Battle& b) {
    Count c;
    for (const sim::Unit& u : b.world().units())
        if (u.present() && u.alive()) (u.owner == Battle::kPlayer ? c.mine : c.foe) += 1;
    return c;
}

V3 gateMid(const Battle& b, size_t g) { return toV3(b.worldRegion().gates()[g].a + b.worldRegion().gates()[g].b) * 0.5f; }

// The doors of the siege, by what the HUD calls them: the road's, the side wall's, the keep's (-1: none).
struct Doors {
    int road = -1, side = -1, keep = -1;
};
Doors doorsOf(const Battle& b) {
    Doors d;
    const CapturePoint& cp = b.capturePoint();
    if (!cp.active() || cp.neutral()) return d;
    const auto& gates = b.worldRegion().gates();
    const int outer = cp.stages().front().ring;
    for (size_t i = 0; i < gates.size(); ++i) {
        bool ours = false;
        for (const CapturePoint::Stage& s : cp.stages()) ours = ours || gates[i].ring == s.ring;
        if (!ours) continue;
        if (gates[i].ring != outer) d.keep = static_cast<int>(i);
        else if (gates[i].side) d.side = static_cast<int>(i);
        else d.road = static_cast<int>(i);
    }
    return d;
}

void selectAll(Battle& b, bool engines) {
    std::vector<sim::EntityId> all;
    for (const Squad& s : b.squads()) {
        if (s.owner != Battle::kPlayer || s.garrison || (!engines && roleOf(s.type) == Role::Siege)) continue;
        for (sim::EntityId id : s.members)
            if (b.world().units()[id - 1].alive()) all.push_back(id);
    }
    b.select(all);
}

std::string worksLine(const Battle& b) {
    static const char* kNames[] = {"palisade", "abatis", "watchtower", "barricade", "ballista", "barrier"};
    int standing[6] = {0, 0, 0, 0, 0, 0}, all[6] = {0, 0, 0, 0, 0, 0}, hurt[6] = {0, 0, 0, 0, 0, 0};
    for (const sim::WorkState& w : b.world().works()) {
        const int k = std::min(5, static_cast<int>(w.def.kind));
        ++all[k];
        standing[k] += w.standing();
        hurt[k] += w.standing() && w.hp < w.def.maxHp;
    }
    std::string out;
    char buf[80];
    for (int k = 0; k < 6; ++k) {
        if (all[k] == 0) continue;
        std::snprintf(buf, sizeof buf, "%s%s %d/%d%s", out.empty() ? "" : ", ", kNames[k], standing[k], all[k], hurt[k] ? (" (" + std::to_string(hurt[k]) + " hurt)").c_str() : "");
        out += buf;
    }
    return out.empty() ? "none" : out;
}

std::string gatesLine(const Battle& b) {
    std::string out;
    for (const Battle::SiegeGate& g : b.siegeGates()) out += (out.empty() ? "" : ", ") + std::string(g.name) + " " + std::to_string(g.hpPct) + "%";
    return out;
}

void diag(const Battle& b, int second) {
    std::printf("    -- %d s: %s | %s | %s\n", second, b.siegeLine().c_str(), gatesLine(b).c_str(), b.endingLine().c_str());
    for (size_t i = 0; i < b.world().works().size(); ++i) {
        const sim::WorkState& w = b.world().works()[i];
        if (w.def.kind != sim::Work::Kind::Barricade) continue;
        std::printf("       barricade %zu: %d/%d barring %d at %.0f,%.0f .. %.0f,%.0f\n", i, w.hp, w.def.maxHp, w.barring, w.def.a.x.toDouble(), w.def.a.y.toDouble(), w.def.b.x.toDouble(), w.def.b.y.toDouble());
    }
    const char* men = std::getenv("END_MEN");
    for (size_t q = 0; q < b.squads().size(); ++q) {
        const Squad& s = b.squads()[q];
        const int alive = b.aliveCount(s);
        if (alive == 0) continue;
        const V3 c = b.squadCentre(s, false);
        int moving = 0, fighting = 0, routed = 0, gate = -1, stones = 0, held = 0;
        for (sim::EntityId id : s.members) {
            const sim::Unit& u = b.world().units()[id - 1];
            if (!u.alive()) continue;
            moving += u.hasMoveTarget, fighting += u.engaged || u.reloadRemaining > 0, routed += u.routed, held += u.hold;
            if (u.hasAttackTarget && u.attackGate >= 0) gate = u.attackGate;
            stones += u.ammo;
        }
        if (men && s.name == men)
            for (sim::EntityId id : s.members) {
                const sim::Unit& u = b.world().units()[id - 1];
                if (!u.alive()) continue;
                std::printf("         man %u at %.1f,%.1f z %.1f -> %.1f,%.1f move %d path %zu/%zu engaged %d work %d gate %d foe %u target %u routed %d\n", id, u.pos.x.toDouble(), u.pos.y.toDouble(), u.pos.z.toDouble(),
                            u.moveTarget.x.toDouble(), u.moveTarget.y.toDouble(), u.hasMoveTarget, static_cast<size_t>(u.pathIndex), u.path.size(), u.engaged, u.attackWork, u.attackGate, u.foe, u.targetUnit, u.routed);
            }
        std::printf("       %c %-18s %2d at %4.0f,%4.0f  moving %d fighting %d routed %d hold %d%s%s\n", s.owner == Battle::kPlayer ? 'P' : 'E', s.name.c_str(), alive, c.x, c.y, moving,
                    fighting, routed, held, gate >= 0 ? (" gate " + std::to_string(gate)).c_str() : "", roleOf(s.type) == Role::Siege ? (" stones " + std::to_string(stones)).c_str() : "");
    }
}

struct Run {
    int outcome = 0, seconds = 0, killed = 0, lost = 0;
    int worstWindow = -1;   // the fewest deaths (both sides) in any 4 minutes of the battle (-1: shorter than that)
    int firstGate = -1;     // the second the first gate of the siege fell (-1: none did)
    int engines = 0, enginesLost = 0;  // the besiegers' engines at the start, and those lost when the first gate fell (or at the end)
    std::string how, works;
};

// One battle to its result or `limit` seconds. `orders(b, second)` is called once a second before the step (the script).
template <class Orders>
Run play(Battle& b, int limit, Orders&& orders, bool print) {
    const bool verbose = std::getenv("END_DIAG") != nullptr;
    const Count start = living(b);
    Run r;
    const auto enginesAlive = [&] {
        int n = 0;
        for (const sim::Unit& u : b.world().units()) n += u.present() && u.alive() && u.stats.ranged.kind == sim::ProjectileKind::Stone;
        return n;
    };
    r.engines = enginesAlive();
    std::vector<int> deaths;  // per second
    Count prev = start;
    int binLost = 0, binKilled = 0;
    for (int tick = 0; tick < limit * kTps; ++tick) {
        if (tick % kTps == 0) orders(b, tick / kTps);
        b.advance(1.0 / kTps + 1e-6);
        if ((tick + 1) % kTps == 0) {
            const Count now = living(b);
            deaths.push_back(prev.mine - now.mine + prev.foe - now.foe);
            binLost += prev.mine - now.mine, binKilled += prev.foe - now.foe;
            prev = now;
            const int second = (tick + 1) / kTps;
            if (r.firstGate < 0)
                for (const Battle::SiegeGate& g : b.siegeGates())
                    if (g.hpPct == 0 && r.firstGate < 0) r.firstGate = second, r.enginesLost = r.engines - enginesAlive();
            if (second % 30 == 0) {
                if (print) std::printf("    %3d-%3d s  lost %3d killed %3d   %s%s%s\n", second - 30, second, binLost, binKilled, b.siegeLine().c_str(), b.endingLine().empty() ? "" : "  |  ", b.endingLine().c_str());
                binLost = binKilled = 0;
                if (verbose && second % 60 == 0) diag(b, second);
            }
        }
        r.seconds = (tick + 1) / kTps;
        if (b.outcome() != 0) break;
        // (The Long Walk's last foe: three minutes of it, and a word on who is left. tools only.)
        if (b.frostDemon() != sim::kNoEntity && !b.twinsFreed() && b.sinceRisen() > 180) {
            const V3 at = toV3(b.world().units()[b.frostDemon() - 1].pos);
            std::printf("  demon at %.0f,%.0f after three minutes; still standing:", at.x, at.y);
            for (const sim::Unit& u : b.world().units())
                if (u.owner == Battle::kPlayer && u.alive()) std::printf(" %s(%.0f m%s)", sim::unitTypeName(static_cast<sim::UnitType>(u.stats.type)), static_cast<double>((toV3(u.pos) - at).length()), u.routed ? ", broken" : "");
            std::printf("\n");
            break;
        }
    }
    const Count end = living(b);
    if (r.firstGate < 0) r.enginesLost = r.engines - enginesAlive();
    r.outcome = b.outcome();
    r.killed = start.foe - end.foe, r.lost = start.mine - end.mine;
    const Battle::Result res = b.result();
    r.how = !b.endingResult().empty() ? b.endingResult() : !b.siegeResult().empty() ? b.siegeResult() : res.how == Battle::Result::How::Rout ? "A host quit the field." : res.how == Battle::Result::How::Flag ? "The flag." : "";
    r.works = worksLine(b);
    if (print) {
        // Who did the killing (the results sheet's rows), and what killed the player's men, by cause.
        std::string rows;
        for (const Battle::Result::Row& row : res.rows)
            if (row.kills > 0) rows += (rows.empty() ? "" : ", ") + row.name + " " + std::to_string(row.kills);
        std::printf("  kills: %s\n", rows.c_str());
    }
    for (size_t i = 0; i + 240 <= deaths.size(); ++i) {
        int sum = 0;
        for (size_t k = i; k < i + 240; ++k) sum += deaths[k];
        if (r.worstWindow < 0 || sum < r.worstWindow) r.worstWindow = sum;
    }
    if (print) {
        std::printf("  engines lost before the first door fell (or at the end): %d of %d\n", r.enginesLost, r.engines);
        std::printf("  => %s at %d:%02d, lost %d of %d, killed %d of %d. %s  quietest 4 min: %s deaths. first gate down: %s. works: %s\n", r.outcome == 1 ? "WON" : r.outcome == 2 ? "LOST" : "UNDECIDED",
                    r.seconds / 60, r.seconds % 60, r.lost, start.mine, r.killed, start.foe, r.how.c_str(), r.worstWindow < 0 ? "n/a" : std::to_string(r.worstWindow).c_str(),
                    r.firstGate < 0 ? "never" : (std::to_string(r.firstGate) + " s").c_str(), r.works.c_str());
    }
    return r;
}

constexpr uint64_t kMenuSeed = 20261027;  // (the app's own: game/app/app.cpp kBattleSeed)

// The storm of review 5 and 6 (`c1-capital-keep`): the engines open on their own; everyone at the road's door at 90 s, at
// the keep's gate at 270 s and 450 s (a village: everyone at the gate at 90 s).
void stormOrders(Battle& b, int second) {
    const Doors d = doorsOf(b);
    if (second == 90 && d.road >= 0) {
        selectAll(b, false);
        b.orderAtGate(d.road);
        b.select({});
    }
    if ((second == 270 || second == 450) && d.keep >= 0) {
        selectAll(b, false);
        b.orderAtGate(d.keep);
        b.select({});
    }
}

// The Ford by the bridges (`g3-ford-bridges`, its clicks read off its frames): the five squads of bowmen in a line on the
// water's edge of their own bank beside the isle; half the foot and the heavy horse over one bridge, half and the light
// horse over the other, to the far bank beyond the bridges' ends; at 80 s all of those on to the middle of the far bank.
// Nobody on the isle; the third pikes, the lord and the dwarves are given no order.
void bridgeOrders(Battle& b, int second) {
    Battle::Isle g;
    if (!b.isle(g) || (second != 0 && second != 80)) return;
    const int up = g.bridges[0].y < g.bridges[1].y ? 0 : 1;
    int nFoot = 0, nBow = 0, nPike = 0;
    for (size_t i = 0; i < b.squads().size(); ++i) {
        const Squad& s = b.squads()[i];
        if (s.owner != Battle::kPlayer || b.aliveCount(s) == 0) continue;
        const Role role = roleOf(s.type);
        if (s.type == sim::UnitType::Hero || role == Role::Bomber || role == Role::Healer || role == Role::Caster) continue;
        if (s.type == sim::UnitType::Pikemen && ++nPike == 3) continue;
        b.selectSquad(static_cast<int>(i));
        if (role == Role::Ranged) {
            if (second == 0) b.orderMove({g.pole.x - 22.0f, g.pole.y + static_cast<float>(nBow - 2) * 14.0f, 0});
            ++nBow;
        } else if (role == Role::Melee) {
            const int bridge = s.type == sim::UnitType::HeavyCavalry ? up : s.type == sim::UnitType::LightCavalry ? 1 - up : nFoot++ % 2 == 0 ? up : 1 - up;
            if (second == 0) b.orderMove({g.pole.x + g.bridges[bridge].reach + 60.0f, g.bridges[bridge].y, 0});
            else b.orderMove({g.pole.x + 92.0f, g.pole.y, 0});
        }
    }
    b.select({});
}

// A storm with a plan for a place with outworks: both trains at the side door from the start (the second marches round
// to it); the host forms up before that door out of bowshot at 30 s and goes in when it is down, or at 150 s (the
// stones are thrown by then, and a host that stands a minute longer has its siege called off: LullRule); then the keep's
// gate at 420 s and 600 s. A place with one door: as stormOrders.
void planOrders(Battle& b, int second) {
    const Doors d = doorsOf(b);
    if (d.side < 0) return stormOrders(b, second);
    static bool sent = false;
    if (second == 0) {
        sent = false;
        for (size_t i = 0; i < b.squads().size(); ++i) {
            const Squad& s = b.squads()[i];
            if (s.owner != Battle::kPlayer || roleOf(s.type) != Role::Siege) continue;
            b.selectSquad(static_cast<int>(i));
            b.orderAtGate(d.side);
        }
        b.select({});
    }
    const sim::Gate& g = b.worldRegion().gates()[static_cast<size_t>(d.side)];
    if (second == 30) {
        selectAll(b, false);
        b.orderMove(gateMid(b, static_cast<size_t>(d.side)) + toV3(g.out) * 120.0f);
        b.select({});
    }
    if (!sent && second > 30 && (b.world().gates()[static_cast<size_t>(d.side)].broken() || second == 150)) {
        sent = true;
        selectAll(b, false);
        b.orderAtGate(d.side);
        b.select({});
    }
    if ((second == 420 || second == 600) && d.keep >= 0) {
        selectAll(b, false);
        b.orderAtGate(d.keep);
        b.select({});
    }
}

// A storm with a plan of review 7's terms (SIEGE_PLAN=2): both trains on one door (the side's, else the road's); the
// shield-bearers (foot with shields of three in ten or better) sent to stand before the engines (at the door they stand
// as its mantlet: World::escortSpot); the bowmen at the bowmen in the door's watchtowers, one man at a time, until both
// are down; the rest formed 120 m out; everyone in when the door is down or the stones are spent (or at 360 s), and at
// the keep's gate when the courtyard is taken (or at 600 s). (Sent at the keep two minutes after going in, it did worse:
// 0 of 6 at both purses, against 5 of 6 and 2 of 6.)
bool shieldBearer(const Squad& s) {
    const sim::UnitStats st = sim::unitStats(s.type, s.fire);
    return st.melee.damage > 0 && !st.mounted && st.ranged.muzzleSpeed == sim::Fixed::zero() && st.shield.blockChance >= sim::Fixed::fromRatio(3, 10) && s.type != sim::UnitType::Hero;
}
void selectWhere(Battle& b, bool (*pick)(const Squad&)) {
    std::vector<sim::EntityId> all;
    for (const Squad& s : b.squads()) {
        if (s.owner != Battle::kPlayer || s.garrison || !pick(s)) continue;
        for (sim::EntityId id : s.members)
            if (b.world().units()[id - 1].alive()) all.push_back(id);
    }
    b.select(all);
}
bool isEngine(const Squad& s) { return roleOf(s.type) == Role::Siege; }
bool isBow(const Squad& s) { return roleOf(s.type) == Role::Ranged; }
bool isRest(const Squad& s) { return !isEngine(s) && !shieldBearer(s) && !isBow(s); }
bool notEngine(const Squad& s) { return !isEngine(s); }
void planOnDoor(Battle& b, int second, bool road) {
    const Doors d = doorsOf(b);
    const int door = d.side >= 0 && !road ? d.side : d.road;
    if (door < 0) return;
    static int phase = 0;  // 0 the door, 1 in, 2 the keep
    static sim::EntityId mark = sim::kNoEntity;
    const V3 mid = gateMid(b, static_cast<size_t>(door));
    const V3 out = toV3(b.worldRegion().gates()[static_cast<size_t>(door)].out);
    // The trains: the one camped before the door at it; another marched round to that camp first, then at it.
    V3 camp{0, 0, 0};
    float nearest = 1e9f;
    for (const Squad& s : b.squads())
        if (s.owner == Battle::kPlayer && isEngine(s) && b.aliveCount(s) > 0)
            if (const V3 c = b.squadCentre(s, false); V3{c.x - mid.x, c.y - mid.y, 0}.length() < nearest) nearest = V3{c.x - mid.x, c.y - mid.y, 0}.length(), camp = c;
    static std::vector<int> sentTrain;
    if (second == 0) sentTrain.assign(b.squads().size(), 0);
    for (size_t i = 0; i < b.squads().size(); ++i) {
        const Squad& s = b.squads()[i];
        if (s.owner != Battle::kPlayer || !isEngine(s) || b.aliveCount(s) == 0 || sentTrain[i] == 2) continue;
        const V3 c = b.squadCentre(s, false);
        b.selectSquad(static_cast<int>(i));
        if (V3{c.x - camp.x, c.y - camp.y, 0}.length() < 20.0f) b.orderAtGate(door), sentTrain[i] = 2;
        else if (sentTrain[i] == 0) b.orderMove(camp + toV3(b.worldRegion().gates()[static_cast<size_t>(door)].out) * 6.0f), sentTrain[i] = 1;
        b.select({});
    }
    if (second == 0) {
        phase = 0, mark = sim::kNoEntity;
        selectWhere(b, shieldBearer);
        b.orderMove(mid + out * 70.0f);
        selectWhere(b, isRest);
        b.orderMove(mid + out * 120.0f);
        b.select({});
    }
    // The bowmen in the door's watchtowers, the nearest first; when both are down, the bowmen go back to the host.
    if (phase == 0 && (mark == sim::kNoEntity || !b.world().units()[mark - 1].alive())) {
        sim::EntityId next = sim::kNoEntity;
        float best = 1e9f;
        for (const sim::Unit& u : b.world().units()) {
            if (!u.alive() || u.owner == Battle::kPlayer || u.perch == -1) continue;
            const float dist = V3{toV3(u.pos).x - mid.x, toV3(u.pos).y - mid.y, 0}.length();
            if (dist < 30.0f && dist < best) best = dist, next = u.id;
        }
        if (next != mark) {
            selectWhere(b, isBow);
            if (next != sim::kNoEntity) b.orderAttackUnit(next);
            else b.orderMove(mid + out * 120.0f);
            b.select({});
            mark = next;
        }
    }
    int stones = 0;
    for (const sim::Unit& u : b.world().units()) stones += u.owner == Battle::kPlayer && u.alive() && u.stats.ranged.kind == sim::ProjectileKind::Stone ? u.ammo : 0;
    if (phase == 0 && (b.world().gates()[static_cast<size_t>(door)].broken() || stones == 0 || second == 360)) {
        phase = 1;
        selectWhere(b, notEngine);
        b.orderAtGate(door);
        b.select({});
    }
    if (phase == 1 && d.keep >= 0 && (b.capturePoint().stage() >= 1 || second == 600)) {
        phase = 2;
        selectAll(b, true);
        b.orderAtGate(d.keep);
        b.select({});
    }
}

void plan2Orders(Battle& b, int second) { planOnDoor(b, second, false); }
// The same on the road's door (SIEGE_PLAN=3): the nearer the courtyard's pole, and the second train's march the longer.
void plan3Orders(Battle& b, int second) { planOnDoor(b, second, true); }

void noOrders(Battle&, int) {}

// The defence: everyone told to hold (review 7's s4-siege-defend-hold).
void holdOrders(Battle& b, int second) {
    if (second != 0) return;
    selectAll(b, true);
    b.holdSelected();
    b.select({});
}

// A March's battle after the first, with a sensible plan for its stage: a siege laid, review 7's plan on the road's door
// (plan3Orders: the village has no other); the
// Ford, by the bridges (bridgeOrders); the defence, everyone held.
void marchOrders(Battle& b, int second) {
    if (b.defending()) return holdOrders(b, second);
    if (b.arena() == kPassArena) {  // the pass: everyone holds its west end, and a man goes to whatever has foes under it
        holdOrders(b, second);
        if (second == 1 && std::getenv("PASS_NO_PIECES") == nullptr) {
            // A bowman to every lever (of the pillars, to the first of each row): he works it himself once the foe is under it.
            std::vector<sim::EntityId> sent;
            for (const sim::Trap& t : b.world().traps()) {
                if (t.kind == sim::Trap::Kind::Column && toV3(t.pos).x > 512.0f - 28.0f) continue;
                const V3 at = toV3(t.lever());
                sim::EntityId who = sim::kNoEntity;
                float best = 1e9f;
                for (const sim::Unit& u : b.world().units())
                    if (const float d = (toV3(u.pos) - at).length(); u.owner == Battle::kPlayer && u.alive() && u.stats.type == static_cast<uint8_t>(sim::UnitType::Archers) && d < best && std::find(sent.begin(), sent.end(), u.id) == sent.end()) best = d, who = u.id;
                if (who == sim::kNoEntity) break;
                sent.push_back(who);
                b.select({who});
                b.orderMove(at);
            }
            b.select({});
        }
        if (std::getenv("MARCH_BINS") != nullptr && second % 10 == 0) {
            int foes = 0, mine = 0;
            float front = 1e9f;
            for (const sim::Unit& u : b.world().units())
                if (u.alive()) (u.owner == Battle::kPlayer ? mine : foes)++, front = u.owner == Battle::kPlayer ? front : std::min(front, toV3(u.pos).x - 512.0f);
            std::printf("    %3d s: %d against %d, their first man at %.0f; worked:", second, mine, foes, static_cast<double>(front));
            for (const sim::Trap& t : b.world().traps()) std::printf("%c", t.ready() ? '.' : trapName(t.kind)[0]);
            int kegs = 0;
            for (const sim::Projectile& k : b.world().projectiles()) kegs += Battle::isKeg(k);
            std::printf(" kegs %d holes %zu\n", kegs, b.world().craters().size());
        }
        return;
    }
    const CapturePoint& cp = b.capturePoint();
    if (cp.active() && !cp.neutral()) return plan3Orders(b, second);
    if (cp.active()) return bridgeOrders(b, second);
}

struct Script {
    const char* name;
    const char* what;
    Scenario scenario;
    bool defend;
    int budget;
    int limit;
    void (*orders)(Battle&, int);
};
const Script kScripts[] = {
    {"g3", "Oakhaven Ford, 450 gold, by the bridges, nobody on the isle (g3-ford-bridges)", Scenario::Ford, false, 450, 900, bridgeOrders},
    {"g0", "Oakhaven Ford, 450 gold, no orders (g0-ford-none-normal)", Scenario::Ford, false, 450, 900, noOrders},
    {"c2", "the capital kept, no orders (c2-capital-defend-nothing)", Scenario::Capital, true, 0, 900, noOrders},
    {"s3b", "the village kept, no orders (s3b-siege-defend-long)", Scenario::Siege, true, 0, 900, noOrders},
    {"c1", "the capital stormed, review 5's orders (c1-capital-keep)", Scenario::Capital, false, 0, 900, stormOrders},
    {"c1p", "the capital stormed with a plan: both trains on the side door, everyone in by it when it falls", Scenario::Capital, false, 0, 900, planOrders},
    {"c1q", "the capital stormed with review 7's plan: both trains on the side door, its towers first, shields before them", Scenario::Capital, false, 0, 900, plan2Orders},
    {"c1r", "the capital stormed with review 7's plan on the road's door", Scenario::Capital, false, 0, 900, plan3Orders},
    {"c0", "the capital besieged, no orders (the besieger who does nothing)", Scenario::Capital, false, 0, 1300, noOrders},
    {"s0", "the village besieged at 300 gold, no orders", Scenario::Siege, false, 300, 1300, noOrders},
    {"s2", "the village stormed at 300 gold, everyone at the gate at 90 s", Scenario::Siege, false, 300, 900, stormOrders},
    {"f0", "the open field, 450 gold, no orders (f0-none)", Scenario::Field, false, 450, 900, noOrders},
};

}  // namespace

// Where everything of a siege stands at its start: the doors, the ditch, the works by the doors, both hosts.
void siegeGeometry(Scenario scenario, bool defend) {
    SkirmishSetup setup;
    setup.defend = defend;
    Battle b(kMenuSeed, scenario, setup);
    const sim::Region& rg = b.worldRegion();
    const Doors d = doorsOf(b);
    const V3 pole = toV3(b.capturePoint().stages().front().at);
    std::printf("pole %.0f,%.0f\n", pole.x, pole.y);
    for (const sim::Ditch& dt : rg.ditches()) {
        const V3 c = toV3(dt.centre);
        std::printf("ditch centre %.0f,%.0f bankIn %.1f inner %.1f outer %.1f wet %d causeways %zu (%.0f m from the pole)\n", c.x, c.y, dt.bankIn.toDouble(), dt.inner.toDouble(), dt.outer.toDouble(), dt.wet,
                    dt.causeways.size(), (c - pole).length());
    }
    for (const int g : {d.road, d.side, d.keep}) {
        if (g < 0) continue;
        const V3 m = gateMid(b, static_cast<size_t>(g));
        const sim::Gate& gate = rg.gates()[static_cast<size_t>(g)];
        std::printf("gate %d %s at %.0f,%.0f out %.2f,%.2f hp %d width %.1f top %.1f\n", g, g == d.road ? "road" : g == d.side ? "side" : "keep", m.x, m.y, gate.out.x.toDouble(), gate.out.y.toDouble(), gate.maxHp,
                    (gate.b - gate.a).flat().length().toDouble(), (gate.top - gate.a.z).toDouble());
        for (size_t i = 0; i < b.world().works().size(); ++i) {
            const sim::WorkState& w = b.world().works()[i];
            const V3 at = toV3(w.def.a);
            const float dist = V3{at.x - m.x, at.y - m.y, 0}.length();
            if (dist > 45.0f || w.def.kind == sim::Work::Kind::Palisade || w.def.kind == sim::Work::Kind::Abatis) continue;
            std::printf("    work %zu kind %d at %.0f,%.0f (%.0f m from the gate) hp %d\n", i, static_cast<int>(w.def.kind), at.x, at.y, dist, w.hp);
        }
    }
    for (const Squad& s : b.squads()) {
        const V3 c = b.squadCentre(s, false);
        float best = 1e9f;
        int gate = -1;
        for (const int g : {d.road, d.side}) {
            if (g < 0) continue;
            const V3 m = gateMid(b, static_cast<size_t>(g));
            if (const float dist = V3{c.x - m.x, c.y - m.y, 0}.length(); dist < best) best = dist, gate = g;
        }
        int walk = 0, perch = 0, bank = 0;
        for (sim::EntityId id : s.members) {
            const sim::Unit& u = b.world().units()[id - 1];
            walk += rg.rampartAt(u.pos.x, u.pos.y, u.pos.z) >= 0;
            perch += u.perch != -1;
            for (const sim::Ditch& dt : rg.ditches()) {
                const double r = (u.pos - dt.centre).flat().length().toDouble();
                bank += r >= dt.bankIn.toDouble() - 2 && r <= dt.outer.toDouble();
            }
        }
        std::printf("  %c %-18s %2d at %4.0f,%4.0f  %3.0f m from gate %d; on walks %d, towers %d, bank %d\n", s.owner == Battle::kPlayer ? 'P' : 'E', s.name.c_str(), b.aliveCount(s), c.x, c.y, best, gate, walk,
                    perch, bank);
    }
}

void endings(int argc, char** argv) {
    if (argc > 0 && !std::strcmp(argv[0], "geo")) {
        siegeGeometry(argc > 1 && !std::strcmp(argv[1], "village") ? Scenario::Siege : Scenario::Capital, argc > 2);
        return;
    }
    for (const Script& s : kScripts) {
        bool wanted = argc == 0;
        for (int i = 0; i < argc; ++i) wanted = wanted || !std::strcmp(argv[i], s.name);
        if (!wanted) continue;
        std::printf("\n%s: %s\n", s.name, s.what);
        SkirmishSetup setup;
        setup.budget = std::getenv("END_PURSE") ? std::atoi(std::getenv("END_PURSE")) : s.budget;  // (END_PURSE=N: another purse)
        setup.defend = s.defend;
        // (END_SEED=N: the menu's seed and N more, as `sieges` numbers its seeds.)
        Battle b(kMenuSeed + (std::getenv("END_SEED") ? std::strtoull(std::getenv("END_SEED"), nullptr, 10) : 0), s.scenario, setup);
        b.setAiSkill(Battle::AiSkill::Normal);
        play(b, s.limit, s.orders, true);
        std::fflush(stdout);
    }
}

// The attacker's win rate and price: the player storms (the engines first, everyone in at 90 s, at the keep at 270 s and
// 450 s) and the computer keeps the walls; then the computer besieges and the walls are kept by a garrison given no
// order (the World's own keepers). `evenPurse`: both sides the same gold; else the game's (besiegers 150%).
void sieges(int seeds) {
    struct Place {
        const char* name;
        Scenario scenario;
        bool bare;  // the outworks taken away (SIEGE_BARE: World::Config::noOutworks)
    };
    const Place places[] = {{"capital, fortified", Scenario::Capital, false}, {"capital, outworks removed", Scenario::Capital, true}, {"village (Eastwatch)", Scenario::Siege, false}};
    const int kPurse = std::getenv("SIEGE_PURSE") ? std::atoi(std::getenv("SIEGE_PURSE")) : 450;  // (300: the menu's muster)
    // (SIEGE_ONLY="place purse side", each 0 or 1 (place 0 to 2), runs that one row: the rows are run side by side.)
    int only[3] = {-1, -1, -1};
    if (const char* e = std::getenv("SIEGE_ONLY")) std::sscanf(e, "%d %d %d", &only[0], &only[1], &only[2]);
    else std::printf("Sieges, Normal, %d seeds, %d gold. Attacker's wins, his men lost (mean), the keepers' lost (mean), seconds (mean)\n", seeds, kPurse);
    for (const Place& p : places)
        for (const bool even : {true, false})
            for (const bool playerAttacks : {true, false}) {
                if ((only[0] >= 0 && &p - places != only[0]) || (only[1] >= 0 && even != (only[1] == 0)) || (only[2] >= 0 && playerAttacks != (only[2] == 0))) continue;
                int won = 0, lost = 0, undecided = 0, aLost = 0, kLost = 0, secs = 0, aMen = 0, kMen = 0, eng = 0, engLost = 0, doors = 0, doorSecs = 0;
                for (int s = 0; s < seeds; ++s) {
                    SkirmishSetup setup;
                    setup.budget = kPurse;
                    setup.defend = !playerAttacks;
                    setup.bareWalls = p.bare;
                    // Even: the computer's purse is set so that after the game's own odds both sides have kPurse.
                    const int odds = p.scenario == Scenario::Capital && !p.bare ? Battle::kFortifiedOddsPct : Battle::kSiegeOddsPct;  // (the game's: Battle::setUpSiege)
                    if (even) setup.foePurse = playerAttacks ? kPurse * odds / 100 : kPurse * 100 / odds;
                    // (SIEGE_ODDS=N: the game's-purse rows at N percent for the besiegers instead of the game's own.)
                    else if (const char* n = std::getenv("SIEGE_ODDS"); n && std::atoi(n) > 0) setup.foePurse = playerAttacks ? kPurse * odds / std::atoi(n) : kPurse * std::atoi(n) / odds;
                    Battle b(kMenuSeed + static_cast<uint64_t>(s), p.scenario, setup);
                    b.setAiSkill(Battle::AiSkill::Normal);
                    const Count start = living(b);
                    // (SIEGE_PLAN=1: the player storms by planOrders, both trains on the side door.)
                    const char* plan = std::getenv("SIEGE_PLAN");
                    const Run r = play(b, 720, !playerAttacks ? noOrders : !plan ? stormOrders : !std::strcmp(plan, "2") ? plan2Orders : !std::strcmp(plan, "3") ? plan3Orders : planOrders, false);
                    const bool attackerWon = playerAttacks ? r.outcome == 1 : r.outcome == 2;
                    won += attackerWon, lost += r.outcome != 0 && !attackerWon, undecided += r.outcome == 0;
                    aLost += playerAttacks ? r.lost : r.killed, kLost += playerAttacks ? r.killed : r.lost;
                    aMen += playerAttacks ? start.mine : start.foe, kMen += playerAttacks ? start.foe : start.mine;
                    secs += r.seconds;
                    eng += r.engines, engLost += r.enginesLost;
                    if (r.firstGate >= 0) ++doors, doorSecs += r.firstGate;
                }
                std::printf("  %-26s %-11s %-18s attacker won %d of %d (undecided %d)  attackers lost %3d of %3d  keepers lost %3d of %3d  %3d s;  engines lost before a door fell %d of %d;  a door fell in %d of %d, at %d s\n",
                            p.name, even ? "even purse" : "game's purse", playerAttacks ? (!std::getenv("SIEGE_PLAN") ? "player storms" : !std::strcmp(std::getenv("SIEGE_PLAN"), "2") ? "player, plan 2" : !std::strcmp(std::getenv("SIEGE_PLAN"), "3") ? "player, plan 3" : "player, a plan") : "computer besieges", won, seeds, undecided,
                            aLost / seeds, aMen / seeds, kLost / seeds, kMen / seeds, secs / seeds, engLost, eng, doors, seeds, doors ? doorSecs / doors : 0);
                std::fflush(stdout);
            }
}

// A march battle's setup; ILLYRIA_MARCH_PCT=40,40,... sets the other side's share at each place, as the app's does (docs/PLAYTEST.md).
SkirmishSetup marchSetup(const March& m) {
    SkirmishSetup s = m.setup();
    const char* q = std::getenv("ILLYRIA_MARCH_PCT");
    for (int at = 0; q && *q; ++at) {
        if (at == m.stage && std::atoi(q) > 0) s.foePurse = std::max(1, March::kHost * std::atoi(q) / 100);
        q = std::strchr(q, ',');
        if (q) ++q;
    }
    return s;
}

// PLAY_MARCH=1 (balance_play.cpp): the March carried on headless from the battle a script fought, each next battle with
// marchOrders, the camp's "Fill what the purse can" between them; a line a battle and a line a camp.
void marchCarryOn(March& m, std::unique_ptr<Battle>& b, uint64_t seed) {
    const auto stonesLine = [&](const March& mm) {
        std::string out;
        for (size_t i = 0; i < mm.squads.size(); ++i) {
            if (!mm.siegeTrain(i)) continue;
            int carried = 0, full = 0;
            mm.load(i, carried, full);
            out += (out.empty() ? "" : ", ") + std::string("stones ") + std::to_string(carried) + " of " + std::to_string(full);
        }
        return out.empty() ? std::string("no train") : out;
    };
    for (;;) {
        const Count left = living(*b);
        int lost = 0, all = 0;
        for (const sim::Unit& u : b->world().units())
            if (u.owner == Battle::kPlayer && u.present()) ++all, lost += !u.alive();
        const int outcome = b->outcome() == 0 ? 2 : b->outcome();
        std::printf("  march battle %d (%s): %s at %d:%02d, lost %d of %d (%d left). %s %s\n", m.stage + 1, March::stageInfo(m.stage).name, b->outcome() == 1 ? "WON" : b->outcome() == 2 ? "LOST" : "UNDECIDED",
                    b->result().seconds / 60, b->result().seconds % 60, lost, all, left.mine, b->siegeResult().empty() ? b->endingResult().c_str() : b->siegeResult().c_str(), b->siegeWithdrew() ? "(withdrew)" : "");
        m.settle(outcome, b->carried());
        if (m.over()) {
            std::printf("  march %s at battle %d of %d\n", m.won() ? "WON" : "ENDS", std::min(m.stage + 1, March::kBattles), March::kBattles);
            break;
        }
        const int before = m.purse;
        const std::string was = stonesLine(m);
        m.reinforceAll();
        std::printf("  camp: %d men, purse %d, filled %d gold; %s -> %s\n", m.men(), before, before - m.purse, was.c_str(), stonesLine(m).c_str());
        b = std::make_unique<Battle>(seed + static_cast<uint64_t>(m.stage), m.scenario(), marchSetup(m));
        b->setAiSkill(m.easy ? Battle::AiSkill::Easy : Battle::AiSkill::Normal);
        play(*b, 1500, marchOrders, std::getenv("MARCH_BINS") != nullptr);
    }
}

// `illyria_balance walk [seed] [gold] [easy]`: the whole Long Walk by one script (marchOrders in every battle, the camp's purse
// spent), from the first town to the castle. WALK_ONLY=N: battle N alone, with the army fresh.
void longWalk(uint64_t seed, int gold, bool easy) {
    March m = March::begin(buyArmy(gold, true, kSiegeEngines), easy);
    const char* only = std::getenv("WALK_ONLY");
    if (only) m.stage = std::clamp(std::atoi(only) - 1, 0, March::kBattles - 1);
    auto b = std::make_unique<Battle>(kMenuSeed + seed * 100 + static_cast<uint64_t>(m.stage), m.scenario(), marchSetup(m));
    b->setAiSkill(easy ? Battle::AiSkill::Easy : Battle::AiSkill::Normal);
    std::printf("walk: seed %d, %d men for %d gold\n", static_cast<int>(seed), m.men(), gold);
    const Run r = play(*b, 1500, marchOrders, std::getenv("MARCH_BINS") != nullptr);
    if (only) {
        if (b->frostDemon() != sim::kNoEntity) {
            const sim::Unit& d = b->world().units()[b->frostDemon() - 1];
            std::printf("  the frost demon: %s, %d of %d left, killed %d; %.0f s after it rose\n", d.alive() ? "stands" : "fell", d.hp, d.stats.maxHp, d.kills, static_cast<double>(b->sinceRisen() - b->sinceFreed()));
        }
        std::printf("  battle %d (%s) seed %d: %s at %d s, lost %d, killed %d\n", m.stage + 1, March::stageInfo(m.stage).name, static_cast<int>(seed), r.outcome == 1 ? "WON" : "LOST", r.seconds, r.lost, r.killed);
        return;
    }
    marchCarryOn(m, b, kMenuSeed + seed * 100);
}
