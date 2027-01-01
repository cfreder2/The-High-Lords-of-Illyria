// Ground and the triangle (docs/BALANCE.md): fast against ranged, ranged against foot, the shield wall, woods, soft ground.
// The rules one by one through the World, and the small battles of the lab's ground groups (game/src/lab/ground.cpp), a
// few fights of each, as the proof that each rule is big enough to plan round.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "illyria/game/lab.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/made_ground.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t a, int64_t b) { return Fixed::fromRatio(a, b); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;
const Vec3 kNorth{Fixed::zero(), Fixed::one(), Fixed::zero()};

bool told(const World& w, TacticEvent::Kind kind) {
    for (const TacticEvent& e : w.tactics())
        if (e.kind == kind) return true;
    return false;
}

Command order(PlayerId p, EntityId unit, Command::Type type) {
    Command c;
    c.player = p, c.unit = unit, c.type = type;
    return c;
}

// A's wins of `fights` (seeds 1.., both ways round) of a lab scenario, and B's.
struct Tally {
    int a = 0, b = 0, n = 0;
};
Tally fights(const char* group, const char* scenario, int seeds = 5) {
    Tally t;
    const illyria::game::lab::Scenario* sc = illyria::game::lab::table().find(group, scenario);
    CHECK(sc != nullptr);
    if (sc == nullptr) return t;
    for (int seed = 1; seed <= seeds; ++seed)
        for (int swapped = 0; swapped < 2; ++swapped) {
            const illyria::game::lab::Result res = illyria::game::lab::fight(*sc, static_cast<uint64_t>(seed), swapped == 1);
            t.a += res.winner == 'a', t.b += res.winner == 'b', ++t.n;
        }
    std::printf("  %s / %s: A %d, B %d of %d\n", group, scenario, t.a, t.b, t.n);
    return t;
}
}  // namespace

TEST(locked_shields_catch_arrows_from_the_front_and_not_from_the_flank) {
    // Six heavy foot who cannot die stand 30 m from twelve bowmen for 20 s: in a closed line facing them, in loose order, and
    // in a closed line with their flank to the bows. Hit points lost.
    const auto lost = [](FormationKind form, bool flank, bool* wall) {
        World w(WorldConfig{});
        std::vector<EntityId> men;
        UnitStats st = unitStats(UnitType::HeavyInfantry);
        st.maxHp = 100000;
        st.moraleShockPct = 0;
        st.aggroRange = Fixed::zero();
        const Fixed gap = form == FormationKind::Loose ? m(3) : r(13, 10);
        for (int i = 0; i < 6; ++i) {
            // (Facing the bows, a line across their fire; flank to them, the same line turned end on.)
            const Fixed off = gap * (2 * i - 5) / 2;
            men.push_back(w.spawnUnit(1, flank ? Vec3{m(30) + off, m(0), m(0)} : Vec3{m(30), off, m(0)}, flank ? kNorth : kWest, st));
            w.setSquad(men.back(), 9, form);
        }
        for (int i = 0; i < 12; ++i) w.setSquad(w.spawnUnit(0, {m(-(i / 6) * 2), r(25 * (i % 6 * 2 - 5), 20), m(0)}, kEast, unitStats(UnitType::Archers)), 3, FormationKind::Loose);
        for (int i = 0; i < 20 * kTicksPerSecond; ++i) {
            w.step({});
            if (wall) *wall = *wall || told(w, TacticEvent::Kind::Wall);
        }
        int32_t total = 0;
        for (EntityId id : men) total += 100000 - w.findUnit(id)->hp;
        return total;
    };
    bool wall = false, none = false;
    const int32_t closed = lost(FormationKind::Line, false, &wall), loose = lost(FormationKind::Loose, false, &none), flank = lost(FormationKind::Line, true, nullptr);
    std::printf("  hit points lost to 12 bowmen in 20 s: closed line facing %d, loose order %d, closed line flank on %d\n", closed, loose, flank);
    CHECK(wall && !none);
    CHECK(closed < loose);  // (standing still, loose order's stepping aside is nearly worth the wall; marching under twice the arrows it is not: the lab)
    CHECK(closed * 4 < flank);
    // The wall is the shield, the ranks and the firm ground.
    World w(WorldConfig{});
    const EntityId heavy = w.spawnUnit(0, {}, kEast, unitStats(UnitType::HeavyInfantry));
    const EntityId heavy2 = w.spawnUnit(0, {m(0), r(13, 10), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    const EntityId heavy3 = w.spawnUnit(0, {m(0), r(26, 10), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    const EntityId light = w.spawnUnit(0, {m(0), m(20), m(0)}, kEast, unitStats(UnitType::LightInfantry));
    const EntityId light2 = w.spawnUnit(0, {m(0), m(21), m(0)}, kEast, unitStats(UnitType::LightInfantry));
    const EntityId light3 = w.spawnUnit(0, {m(0), m(22), m(0)}, kEast, unitStats(UnitType::LightInfantry));
    for (EntityId id : {heavy, heavy2, heavy3}) w.setSquad(id, 1, FormationKind::Line);
    for (EntityId id : {light, light2, light3}) w.setSquad(id, 2, FormationKind::Line);
    w.step({});
    CHECK(w.shieldWall(*w.findUnit(heavy)));
    CHECK(!w.shieldWall(*w.findUnit(light)));  // (a buckler does not lock)
    w.setSquad(heavy, 1, FormationKind::Loose);
    CHECK(!w.shieldWall(*w.findUnit(heavy)));
}

TEST(bowmen_fall_back_before_foot_in_the_open_and_not_among_trees) {
    for (int trees = 0; trees < 2; ++trees) {
        WorldConfig cfg;
        MadeGround g;
        if (trees) g.patches.push_back({Ground::Forest, -160, 160});
        cfg.region = makeGround(g);
        World w(cfg);
        const EntityId bow = w.spawnUnit(0, {m(160), m(160), m(0)}, kEast, unitStats(UnitType::Archers));
        UnitStats st = unitStats(UnitType::LightInfantry);
        st.maxHp = 5000;
        const EntityId foot = w.spawnUnit(1, {m(180), m(160), m(0)}, kWest, st);
        Command c = order(1, foot, Command::Type::AttackUnit);
        c.targetUnit = bow;
        Fixed back;
        for (int i = 0; i < 9 * kTicksPerSecond && w.findUnit(bow)->alive() && !w.findUnit(bow)->engaged; ++i) {
            w.step(i == 0 ? std::span(&c, 1) : std::span<const Command>{});
            back = max(back, m(160) - w.findUnit(bow)->pos.x);
        }
        std::printf("  a bowman before light foot, %s: fell back %.1f m\n", trees ? "among trees" : "in the open", back.toDouble());
        if (trees) CHECK(back < m(1));
        else CHECK(back > m(3));
    }
}

TEST(the_triangle_holds_in_small_battles) {
    // Fast beats ranged; a guard of pikes in front beats the same riders; ranged beats foot in the open; a shield wall
    // beats ranged; braced foot beats fast.
    CHECK(fights("fast-ranged", "3 light horse at 6 bowmen").a >= 9);
    CHECK(fights("fast-ranged", "6 light horse at 6 bowmen, 3 pikes in front").b >= 5);  // (2 in 3 of 200 since a pike can miss, 2027-01-01)
    CHECK(fights("ranged-foot", "6 light foot at 6 bowmen, 60 m").b >= 8);
    CHECK(fights("ranged-foot", "13 light foot at 6 bowmen, 60 m (equal gold)").a >= 8);
    CHECK(fights("ranged-foot", "11 heavy foot at 6 bowmen, 60 m (equal gold)").a >= 9);
    CHECK(fights("braced", "6 light horse at 6 pikes, standing").b >= 9);
    CHECK(fights("braced", "6 light horse at 10 heavy foot, standing closed (equal gold)").b >= 9);
    CHECK(fights("braced", "6 light horse at 6 heavy foot, in loose order").a >= 9);
}

TEST(the_ground_decides_small_battles) {
    // Woods turn bowmen against foot about; a slope and the water's edge decide a fight between equals; mud stops a few riders.
    CHECK(fights("woods", "6 light foot at 6 bowmen, in woods").a >= 8);
    CHECK(fights("woods", "6 light horse at 10 light foot, in woods (equal gold)").b >= 9);
    CHECK(fights("high-ground", "6 light foot attack 6 up a 1 in 8 slope").b >= 8);
    // (On level ground the posted side is no longer cut down a man at a time: it was `.a >= 7` before the tactics lab's
    // closed ranks and the step-up of men who stand; now the men posted win about two in three.)
    CHECK(fights("high-ground", "6 light foot attack 6 posted, level").b >= 5);
    CHECK(fights("soft-ground", "6 light foot attack through water 6 holding its edge").b >= 9);
    CHECK(fights("soft-ground", "3 light horse at 6 bowmen over 30 m of mud").b >= 9);
    // The shield wall: of twelve who set out behind shields nearly all arrive; of six with none, nearly none.
    const illyria::game::lab::Scenario* behind = illyria::game::lab::table().find("shield-wall", "6 bowmen behind 6 shields, closed");
    const illyria::game::lab::Scenario* bare = illyria::game::lab::table().find("shield-wall", "6 bowmen walk up, no shields");
    CHECK(behind != nullptr && bare != nullptr);
    if (behind == nullptr || bare == nullptr) return;
    int withShields = 0, without = 0;
    for (int seed = 1; seed <= 5; ++seed) {
        withShields += illyria::game::lab::fight(*behind, static_cast<uint64_t>(seed), false).aLeft;
        without += illyria::game::lab::fight(*bare, static_cast<uint64_t>(seed), false).aLeft;
    }
    std::printf("  shield wall, 5 marches: %d of 60 arrive behind shields, %d of 30 with none\n", withShields, without);
    CHECK(withShields >= 50);
    CHECK(without <= 5);
}

// ---------------------------------------------------------------------------------------------------------------- slopes

namespace {
}  // namespace
