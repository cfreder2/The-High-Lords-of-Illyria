#include <algorithm>
#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

#include "illyria/sim/nav.h"
#include "illyria/sim/region.h"
#include "illyria/sim/scenario.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;

std::shared_ptr<const Region> illyriaRegion() {
    static const auto region = std::make_shared<const Region>(Region::generateIllyria(20261027));
    return region;
}
WorldConfig regionConfig() {
    WorldConfig cfg;
    cfg.region = illyriaRegion();
    return cfg;
}
}  // namespace

TEST(region_is_deterministic_and_pinned) {
    CHECK(Region::generateIllyria(20261027).checksum() == illyriaRegion()->checksum());
    CHECK(Region::generateIllyria(1).checksum() != illyriaRegion()->checksum());
    // Every platform must generate exactly this world (its temple pillars as wide as their drawn feet).
    constexpr uint64_t kGolden = 0x01e3e4745061101b;  // (was 0xdd6cd009aa0f3da1 before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall)
    if (illyriaRegion()->checksum() != kGolden) std::printf("  region checksum: 0x%016llx\n", static_cast<unsigned long long>(illyriaRegion()->checksum()));
    CHECK(illyriaRegion()->checksum() == kGolden);
}

TEST(soldiers_cross_the_river_by_the_ford) {
    World w(regionConfig());
    // West bank, north of the ford, ordered straight across to the east bank.
    const EntityId u = w.spawnUnit(0, {m(500), m(600), m(0)}, kEast, unitStats(UnitType::LightInfantry));
    const Vec3 goal{m(620), m(600), m(0)};
    const Command go{0, u, Command::Type::Move, goal};
    w.step(std::span(&go, 1));
    CHECK(w.findUnit(u)->path.size() > 1);  // not a straight line
    bool waded = false;
    for (int i = 0; i < 150 * kTicksPerSecond && w.findUnit(u)->hasMoveTarget; ++i) {
        w.step({});
        const Vec3 p = w.findUnit(u)->pos;
        CHECK(w.region()->groundAt(p.x, p.y) != Ground::DeepWater);
        waded = waded || w.region()->groundAt(p.x, p.y) == Ground::Shallows;
    }
    CHECK(waded);
    CHECK((w.findUnit(u)->pos - goal).flat().length() < m(2));
}

TEST(bodies_do_not_overlap_and_heavier_ones_push_harder) {
    World w(WorldConfig{});
    const EntityId small = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::LightInfantry));
    const EntityId big = w.spawnUnit(0, {Fixed::fromRatio(1, 2), m(0), m(0)}, kWest, unitStats(UnitType::Elephants));
    w.step({});
    const Unit* a = w.findUnit(small);
    const Unit* b = w.findUnit(big);
    const Fixed gap = (b->pos - a->pos).flat().length();
    CHECK(gap >= a->stats.radius + b->stats.radius - Fixed::fromRatio(1, 100));
    // The man was shoved much farther than the elephant.
    CHECK(abs(a->pos.x) > abs(b->pos.x - Fixed::fromRatio(1, 2)) * 3);
}

TEST(scenery_blocks_soldiers) {
    const Region& r = *illyriaRegion();
    const Obstacle* boulder = nullptr;
    for (const Obstacle& o : r.obstacles())
        if (o.kind == Obstacle::Kind::Boulder && o.radius > m(2) && r.groundAt(o.pos.x - m(10), o.pos.y) != Ground::DeepWater) {
            boulder = &o;
            break;
        }
    CHECK(boulder != nullptr);
    if (!boulder) return;
    World w(regionConfig());
    const EntityId u = w.spawnUnit(0, {boulder->pos.x - m(10), boulder->pos.y, m(0)}, kEast, unitStats(UnitType::LightInfantry));
    const Command go{0, u, Command::Type::Move, {boulder->pos.x + m(10), boulder->pos.y, m(0)}};
    w.step(std::span(&go, 1));
    Fixed closest = m(100);
    for (int i = 0; i < 30 * kTicksPerSecond; ++i) {
        w.step({});
        closest = min(closest, (w.findUnit(u)->pos - boulder->pos).flat().length());
    }
    CHECK(closest >= boulder->radius + w.findUnit(u)->stats.radius - Fixed::fromRatio(1, 10));
}

TEST(arrows_go_over_a_lone_tree_but_stick_in_one_by_the_mark) {
    const Region& r = *illyriaRegion();
    const Obstacle* oak = nullptr;
    for (const Obstacle& o : r.obstacles())
        if (o.kind == Obstacle::Kind::Oak && r.groundAt(o.pos.x - m(25), o.pos.y) == Ground::Plains) {
            oak = &o;
            break;
        }
    CHECK(oak != nullptr);
    if (!oak) return;
    // Six archers 25 m short of the oak, shooting at a spot `past` beyond it:
    // the arrows left stuck up in that tree.
    const auto stuck = [&](Fixed past) {
        World w(regionConfig());
        for (int i = 0; i < 6; ++i)
            w.spawnUnit(0, {oak->pos.x - m(25), oak->pos.y + Fixed::fromRatio(i - 3, 3), m(0)}, kEast, unitStats(UnitType::Archers));
        std::vector<Command> fire;
        for (EntityId id = 1; id <= 6; ++id) fire.push_back({0, id, Command::Type::AttackGround, {oak->pos.x + past, oak->pos.y, m(0)}});
        w.step(fire);
        for (int i = 0; i < 12 * kTicksPerSecond; ++i) w.step({});
        int inTree = 0;
        for (const Remain& rm : w.remains())
            inTree += rm.kind == RemainKind::Arrow && rm.pos.z > w.groundHeight(rm.pos.x, rm.pos.y) + Fixed::fromRatio(1, 2) &&
                      (rm.pos - oak->pos).flat().length() < Fixed::fromRatio(3, 2);
        return inTree;
    };
    // A lone tree well short of the mark is shot over; one just in front of it shelters him.
    CHECK(stuck(m(30)) == 0);
    CHECK(stuck(m(3)) > 0);
}

TEST(crossing_scenario_is_deterministic_and_pinned) {
    const auto run = [](uint64_t seed) {
        const Replay r = scenarios::Crossing::replay(seed);
        World w(r.config);
        scenarios::Crossing::setup(w);
        runReplay(w, r, scenarios::Crossing::kTicks);
        return w.checksum();
    };
    const uint64_t a = run(1234);
    CHECK(a == run(1234));
    // (was 0xcaf821d1dae71634 before men held in every mode, a flank shock counted in full and a marching man passed a foe over his head, 2026-12-31: docs/BALANCE.md, "Men hold")
    // (was 0xf17010f1db8291d4 before two bodies sent to one place stood still, and men back from a fight went all the way home, 2027-01-02)
    constexpr uint64_t kGolden = 0x40bbe87123f397d9;  // (was 0x2a167b03e54f13b3 before a heap of spilled satchels went up as one, blasts and boulders dented the ground more, and giants hurled boulders, 2027-01-01: docs/GAME_DESIGN.md, §4.1.5) (was 0x609f429707e83106 before squads marched as one body, the crescent and the circle, and the computer learning the new orders, 2026-12-31: docs/ORDERS_PLAN.md, steps 2 and 3; docs/BALANCE.md, "The computer's new orders") (was 0x6e14a43cbb3355b9 before men on foot ran, each with his own pace and wind, and arrows hurt a running man more: docs/GAME_DESIGN.md, "Running and Wind") (was 0x133b90d736bfefa0 before men closed up to go through a gap, held a breach they were not ordered through and planned their way anew when they got nowhere (Unit::stallAt is hashed), and an arrow a shield catches stayed in it: docs/GAME_DESIGN.md, "A crowd at a gap") (was 0x9f1039a9397e5094 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends")) (was 0x20411389aaf1d64a before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0xc560d94335e6eaa2 before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the Crossing's archers have no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0xb2fa17785887d016 before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0x008d3dd99c296d2c before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xa72a1ef965498222 before the field plan: a posted line keeps its line (neighbours, reserve and wing horse help within a tether and go back), answers that help, a broken man cut down is helped, who last struck a man is kept for every man and hashed (Unit::struckBy), broken men fall back on their lord, the Rally waits half a minute: docs/BALANCE.md; was 0x0a2801b19bd368a0 before the ground pass (docs/BALANCE.md, "Ground and the triangle": riders charge with the blade, braced foot stand to horse, the shield wall, pikes that guard, bowmen that fall back, woods and mud) and the ground set for a battle on the open field (Crow Hill, Crowfoot Wood, the Sump: Continent::setGround), whose eastern wood and hill's end this window holds; was 0x2c34623e95c5cbd0 before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0x1e3039eaea17f6e0 before the orders pass: men keep room, depth, the flank of a busy squad, braced foot, arrows led, aimed at the body and lofted over their own, the census by weight, the men stepping in turn; was 0x909adcbe1f845e1d before a train carried 8 stones, squads guarded the dwarves (Command::Guard), dwarves and wizards answered no calls, and a Molotov became burning ground with no blast (world_fire.cpp); was 0xd2a85affe1eb6ef7 before explosives became rare and counted (one dwarf, one wizard, stores of missiles and their thrift, satchels of 5 m and 150, water, the dwarf and the wizard kept out of the melee: world_satchels.cpp); was 0x5b50949e4c1b5c94 before battle endings, the tactics pass (position, support stance, rally) and the Conquest seat and council rules were merged; earlier was 0x698eb5b5e3e3bbad before a foe was struck by no more than his share of men at once (meleeCap), the rest wrapping him by free places on his ring (ringSlot) or taking another foe; was 0x76618e3a101c1b5e before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall; was 0x95f17af2982566da before broken men who stand (cornered, or none near to run from) no longer being passed over by their foes)
    if (a != kGolden) std::printf("  Crossing checksum: 0x%016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == kGolden);
}

// A body part flying fast hurts the first man it strikes, a little and once;
// one kicked along (slow) hurts no one.
TEST(flying_body_parts_hurt_once_and_kicks_never) {
    World w(WorldConfig{});
    UnitStats dummy = unitStats(UnitType::LightInfantry);
    dummy.melee.damage = 0;
    dummy.shield.blockChance = Fixed::zero();
    dummy.aggroRange = Fixed::zero();
    const EntityId front = w.spawnUnit(1, {m(0), m(0), m(0)}, kWest, dummy);
    const EntityId behind = w.spawnUnit(1, {m(2), m(0), m(0)}, kWest, dummy);
    const EntityId kicked = w.spawnUnit(1, {m(0), m(10), m(0)}, kWest, dummy);
    w.launchPart(RemainKind::Head, 0, {m(-5), m(0), Fixed::fromRatio(6, 5)}, {m(14), m(0), Fixed::one()}, static_cast<uint8_t>(UnitType::HeavyInfantry));
    w.launchPart(RemainKind::Arm, 0, {-Fixed::fromRatio(6, 5), m(10), Fixed::fromRatio(1, 2)}, {m(3), m(0), Fixed::fromRatio(1, 2)});
    for (int i = 0; i < 2 * kTicksPerSecond; ++i) w.step({});
    const int32_t hurt = dummy.maxHp - w.findUnit(front)->hp;
    std::printf("  struck: %d hp; the man behind %d; the kicked-at %d\n", hurt, dummy.maxHp - w.findUnit(behind)->hp,
                dummy.maxHp - w.findUnit(kicked)->hp);
    CHECK(hurt >= 2 && hurt <= 8);
    CHECK(w.findUnit(behind)->hp == dummy.maxHp);
    CHECK(w.findUnit(kicked)->hp == dummy.maxHp);
    // It came to rest as a piece of the soldier it came from.
    bool kept = false;
    for (const Remain& r : w.remains()) kept = kept || (r.kind == RemainKind::Head && r.source == static_cast<uint8_t>(UnitType::HeavyInfantry));
    CHECK(kept);
}
