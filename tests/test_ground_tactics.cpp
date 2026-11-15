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

TEST(made_ground_is_what_its_description_says) {
    MadeGround g;
    g.patches.push_back({Ground::Forest, 20, 60, -40, 40});
    g.patches.push_back({Ground::Mud, -16, 0});
    g.slopes.push_back({-24, 24, 125});
    const std::shared_ptr<const Region> rg = makeGround(g);
    const Fixed mid = m(160);
    CHECK(rg->groundAt(mid + m(30), mid) == Ground::Forest);
    CHECK(rg->groundAt(mid + m(30), mid + m(60)) == Ground::Plains);  // (beside the wood)
    CHECK(rg->groundAt(mid - m(6), mid + m(100)) == Ground::Mud);     // (right across the field)
    CHECK(rg->groundAt(mid + m(6), mid) == Ground::Plains);
    CHECK(rg->terrain().heightAt(mid - m(40), mid) == Fixed::zero());
    CHECK_NEAR(rg->terrain().heightAt(mid, mid).toDouble(), 3.0, 0.01);        // 24 m up a 1 in 8 slope
    CHECK_NEAR(rg->terrain().heightAt(mid + m(80), mid).toDouble(), 6.0, 0.01);  // level beyond its top
    CHECK(MadeGround{}.flat());
}

TEST(a_rider_runs_onto_braced_pikes_he_meant_to_ride_past) {
    // Three pikemen stand formed before a bowman; a rider is ordered at the bowman behind them. He runs onto their points
    // (Braced), and the bowman is not touched. With the pikes 6 m to one side, he rides past and strikes the bowman.
    for (int aside = 0; aside < 2; ++aside) {
        World w(WorldConfig{});
        std::vector<EntityId> pikes;
        for (int i = 0; i < 3; ++i) {
            pikes.push_back(w.spawnUnit(1, {m(30), r(16 * (i - 1), 10) + m(aside ? 7 : 0), m(0)}, kWest, unitStats(UnitType::Pikemen)));
            w.setSquad(pikes.back(), 7, FormationKind::Line);
        }
        UnitStats mark = unitStats(UnitType::Archers);
        mark.ranged.autoRange = Fixed::zero();
        const EntityId bowman = w.spawnUnit(1, {m(35), m(0), m(0)}, kWest, mark);
        const EntityId rider = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::LightCavalry));
        Command c = order(0, rider, Command::Type::AttackUnit);
        c.targetUnit = bowman;
        bool braced = false;
        for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
            w.step(i == 0 ? std::span(&c, 1) : std::span<const Command>{});
            braced = braced || told(w, TacticEvent::Kind::Braced);
        }
        const int32_t riderHp = w.findUnit(rider)->hp, bowHp = w.findUnit(bowman)->hp;
        std::printf("  pikes %s: braced %d, rider %d of 85, bowman %d of 45\n", aside ? "aside" : "in front", braced, riderHp, bowHp);
        if (aside) {
            CHECK(!braced && bowHp < 45);
        } else {
            CHECK(braced);
            CHECK(riderHp < 30);
            CHECK(bowHp == 45);
        }
    }
}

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

TEST(a_man_on_firm_ground_does_not_step_into_mud_to_meet_a_foe) {
    WorldConfig cfg;
    MadeGround g;
    g.patches.push_back({Ground::Mud, -16, 0});
    cfg.region = makeGround(g);
    World w(cfg);
    // He stands a metre from the mud's edge, no order; a foe stands 6 m into it, doing nothing.
    const EntityId man = w.spawnUnit(0, {m(161), m(160), m(0)}, kWest, unitStats(UnitType::LightInfantry));
    UnitStats st = unitStats(UnitType::LightInfantry);
    st.aggroRange = Fixed::zero();
    w.spawnUnit(1, {m(154), m(160), m(0)}, kEast, st);
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) w.step({});
    CHECK(cfg.region->groundAt(w.findUnit(man)->pos.x, w.findUnit(man)->pos.y) == Ground::Plains);
    CHECK(w.findUnit(man)->pos.x >= m(160));
    // Ordered, he goes in.
    Command c = order(0, man, Command::Type::Move);
    c.target = {m(156), m(160), m(0)};
    for (int i = 0; i < 4 * kTicksPerSecond; ++i) w.step(i == 0 ? std::span(&c, 1) : std::span<const Command>{});
    CHECK(w.findUnit(man)->pos.x < m(160));
}

TEST(the_triangle_holds_in_small_battles) {
    // Fast beats ranged; a guard of pikes in front beats the same riders; ranged beats foot in the open; a shield wall
    // beats ranged; braced foot beats fast.
    CHECK(fights("fast-ranged", "3 light horse at 6 bowmen").a >= 9);
    CHECK(fights("fast-ranged", "6 light horse at 6 bowmen, 3 pikes in front").b >= 9);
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

TEST(the_open_field_has_a_hill_a_wood_each_and_a_bog_the_same_for_both_hosts) {
    // The Skirmish's open field (Continent::field): Crow Hill north of the middle on the line between the hosts, the Sump at
    // its foot on the same line, Crowfoot Wood on each of its shoulders. Each piece is its own image in that line.
    const Continent c(20261027);
    const Vec3 f = c.field();
    const auto ground = [&](int64_t east, int64_t north) { return c.groundAt(f.x + m(east), f.y + m(north)); };
    const auto height = [&](int64_t east, int64_t north) { return c.heightAt(f.x + m(east), f.y + m(north)); };
    CHECK(c.setGround().size() == 3);
    // The hill: its top well over the hosts' ground, 90 m from each, and a slope of 1 in 10 or steeper up from each host.
    CHECK(height(0, 84) > height(-32, 0) + m(4) && height(0, 84) > height(32, 0) + m(4));
    CHECK(height(0, 84) - height(-60, 84) > m(3) && height(0, 84) - height(60, 84) > m(3));
    // The woods and the bog, and the open ground the hosts form up on.
    int wood[2] = {}, bog[2] = {}, differ = 0;
    for (int64_t north = -80; north <= 100; north += 4)
        for (int64_t east = 2; east <= 138; east += 4) {
            const Ground west = ground(-east, north), eastG = ground(east, north);
            wood[0] += west == Ground::Forest, wood[1] += eastG == Ground::Forest;
            bog[0] += west == Ground::Mud, bog[1] += eastG == Ground::Mud;
            // (The set ground is the same both sides; what differs is the land's own: the road on the west.)
            differ += (west == Ground::Forest || west == Ground::Mud || eastG == Ground::Forest || eastG == Ground::Mud) && west != eastG;
        }
    std::printf("  the open field, 4 m cells west / east of the line: wood %d / %d, bog %d / %d, set ground not its image in %d\n", wood[0], wood[1], bog[0], bog[1], differ);
    CHECK(wood[0] >= 120 && wood[0] == wood[1]);
    CHECK(bog[0] >= 12 && bog[0] == bog[1]);
    CHECK(differ == 0);
    CHECK(ground(-102, 57) == Ground::Forest && ground(102, 57) == Ground::Forest);
    CHECK(ground(-2, 30) == Ground::Mud && ground(2, 30) == Ground::Mud);
    // The hosts form up on open grass (their fronts 29 m from the line, 170 m from end to end).
    for (int64_t north = -80; north <= 80; north += 10) CHECK(ground(-32, north) != Ground::Forest && ground(-32, north) != Ground::Mud && ground(32, north) != Ground::Forest && ground(32, north) != Ground::Mud);
    // Nothing set on the Ford's camps or its green, 180 m to the east.
    const Vec3 ford = c.fairGround().centre;
    for (int64_t east = -120; east <= -20; east += 10)
        for (int64_t north = -90; north <= 90; north += 10) {
            const Ground g = c.groundAt(ford.x + m(east), ford.y + m(north));
            CHECK(g != Ground::Forest);
            const Ground image = c.groundAt(ford.x - m(east), ford.y + m(north));
            CHECK(image != Ground::Forest);
        }
}
