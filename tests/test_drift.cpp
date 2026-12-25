// What the water does with the dead (engine/sim/src/world_drift.cpp): bodies and parts float down a river, ground
// in the shallows, sink in armour, and it is all the simulation's own (fixed point, in the checksum).
#include <chrono>
#include <cstdio>
#include <memory>

#include "illyria/sim/continent.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};

// The Ford's ground: the river runs south from (552, 600) to the ford at (560, 512), 3.2 m deep but for the ford's
// 0.6 m, and on to the lake about (215, 155).
std::shared_ptr<const Region> ground() {
    static const auto region = std::make_shared<const Region>(Region::generateIllyria(20261027));
    return region;
}
const Vec3 kMidstream{m(555), m(570), m(0)};
const Vec3 kLake{m(170), m(120), m(0)};  // (out of the river's reach)

World world(uint64_t seed = 7) {
    WorldConfig cfg;
    cfg.seed = seed;
    cfg.region = ground();
    return World(cfg);
}

// A man put in the water there and struck dead where he stands.
EntityId drown(World& w, UnitType type, Vec3 at) {
    at.z = w.groundHeight(at.x, at.y);
    const EntityId id = w.spawnUnit(0, at, kEast, unitStats(type));
    Blow blow;
    blow.type = DamageType::Blunt;
    blow.dir = kEast;
    blow.at = at;
    // (Blow by blow: one far past death would tear him apart, and there would be no body.)
    while (w.findUnit(id)->alive()) {
        w.testBlow(id, 8, blow);
        w.step({});
    }
    return id;
}

void run(World& w, int seconds) {
    for (int i = 0; i < seconds * kTicksPerSecond; ++i) w.step({});
}

}  // namespace

TEST(a_body_in_a_river_floats_downstream) {
    World w = world();
    CHECK(w.waterDepth(kMidstream.x, kMidstream.y) > m(2));
    const Vec3 flow = w.flowAt(kMidstream.x, kMidstream.y);
    CHECK(flow.y < -Fixed::one());  // south, toward the ford, at a walking pace
    const EntityId id = drown(w, UnitType::Archers, kMidstream);
    const Unit& u = *w.findUnit(id);
    CHECK(!u.alive());
    CHECK(u.afloat);
    const Vec3 from = u.pos;
    run(w, 10);
    std::printf("  ten seconds: %.1f m downstream, %.1f m across\n", (from.y - u.pos.y).toDouble(), (u.pos.x - from.x).toDouble());
    CHECK(u.afloat);
    CHECK(from.y - u.pos.y > m(8));
    CHECK(from.y - u.pos.y < m(20));
    // He rides at the surface, over water all the way.
    CHECK(u.pos.z == ground()->waterSurfaceAt(u.pos.x, u.pos.y));
    CHECK(w.waterDepth(u.pos.x, u.pos.y) >= World::draughtOf(u.stats));
}

TEST(a_man_killed_on_dry_land_lies_where_he_fell) {
    World w = world();
    const Vec3 dry{m(300), m(600), m(0)};
    const EntityId id = drown(w, UnitType::Archers, dry);
    const Unit& u = *w.findUnit(id);
    const Vec3 fell = u.pos;
    run(w, 5);
    CHECK(!u.afloat);
    CHECK(u.pos == fell);
}
