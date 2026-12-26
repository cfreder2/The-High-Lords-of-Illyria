// Castle ramps and the wide wall-walk (docs/GAME_DESIGN.md, castles): ramps
// start on the ground inside the walls and reach the walk, men on foot climb
// them to any embrasure and horses do not, two men pass each other on the
// walk, and a town's garrison wakes inside its walls.
#include <cstdio>
#include <memory>
#include <span>

#include "illyria/sim/conquest.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/nav.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
using Castle = Continent::Castle;
Fixed m(int64_t v) { return Fixed::fromInt(v); }

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
// The first neutral town and the first capital, each with its battle window.
const Continent::City& town() { return continent().cities()[Continent::kFactionCount]; }
const Continent::City& capital() { return continent().cities().front(); }
std::shared_ptr<const Region> window(const Continent::City& city) {
    return std::make_shared<const Region>(Region::fromContinent(continent(), city.pos, 256));
}
std::shared_ptr<const Region> townWindow() {
    static const auto r = window(town());
    return r;
}
// The rampart round this point (the town's outer ring is the one whose centre
// is nearest; its rings share the centre, and the outer one comes first).
const Rampart& outer(const Region& r, const Vec3& centre) {
    const Rampart* best = &r.ramparts().front();
    for (const Rampart& rp : r.ramparts())
        if ((rp.centre - centre).flat().length() < (best->centre - centre).flat().length()) best = &rp;
    return *best;
}
Vec3 local(const Region& r, const Vec3& p) { return {p.x - r.origin().x, p.y - r.origin().y, p.z}; }

// Walks the unit until it stops (or the time runs out); true if it got within 1 m.
bool reach(World& w, EntityId id, const Vec3& to, int seconds, Fixed* lowest = nullptr) {
    const Command go{0, id, Command::Type::Move, to};
    w.step(std::span(&go, 1));
    for (int t = 0; t < seconds * kTicksPerSecond; ++t) {
        w.step({});
        const Unit* u = w.findUnit(id);
        if (lowest) *lowest = min(*lowest, u->pos.z);
        if (!u->hasMoveTarget) break;
    }
    return (w.findUnit(id)->pos - to).flat().length() < Fixed::one();
}
}  // namespace

TEST(men_climb_the_ramps_to_any_embrasure_and_horses_stay_below) {
    for (const Continent::City* city : {&town(), &capital()}) {
        const auto r = window(*city);
        WorldConfig cfg;
        cfg.region = r;
        World w(cfg);
        const Vec3 yard = local(*r, city->castle.courtyard);
        // The embrasure farthest round the walls from the gate, on every ring
        // of its own (its neighbours' stand in the window too).
        for (const Rampart& rp : r->ramparts()) {
            if (rp.embrasures.empty() || rp.ramps.empty() || (rp.centre - local(*r, city->pos)).flat().length() > Fixed::one()) continue;
            Vec3 post = rp.embrasures.front().pos;
            for (const Rampart::Embrasure& e : rp.embrasures)
                if ((e.pos - yard).flat().length() > (post - yard).flat().length()) post = e.pos;
            // From the courtyard (or, inside an inner bailey, from the foot of its ramp).
            const Vec3 middle = local(*r, city->pos);
            const bool inner = &rp != &outer(*r, middle);
            const Vec3 from = inner ? rp.ramps.front().first : yard;
            for (UnitType type : {UnitType::LightInfantry, UnitType::Archers, UnitType::Dwarves}) {
                const EntityId id = w.spawnUnit(0, from, {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(type));
                const bool there = reach(w, id, post, 240);
                if (!there)
                    std::printf("  %s: %s did not reach the embrasure (%.1f, %.1f) of its %s, from (%.1f, %.1f), stopping at (%.1f, %.1f, %.1f)\n", city->name.c_str(),
                                unitTypeName(type), post.x.toDouble(), post.y.toDouble(), inner ? "inner bailey" : "outer walls", from.x.toDouble(),
                                from.y.toDouble(), w.findUnit(id)->pos.x.toDouble(), w.findUnit(id)->pos.y.toDouble(), (w.findUnit(id)->pos.z - city->pos.z).toDouble());
                CHECK(there);
                CHECK(w.findUnit(id)->pos.z > post.z - Fixed::fromRatio(1, 2));
            }
        }
        // Cavalry ordered onto the walls stays on the ground.
        const Vec3 centre = local(*r, city->pos);
        const Rampart& rp = outer(*r, centre);
        const EntityId horse = w.spawnUnit(0, yard, {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(UnitType::HeavyCavalry));
        reach(w, horse, rp.embrasures.front().pos, 60);
        CHECK(w.findUnit(horse)->pos.z < city->pos.z + m(1));
    }
}

TEST(nobody_walks_through_a_ramp) {
    // The ramp is solid: the nav grid closes the ground under its high end, and
    // a man walking at its side cannot step into it.
    const Region& r = *townWindow();
    const NavGrid nav(r);
    const Vec3 centre = local(r, town().pos);
    const Rampart& rp = outer(r, centre);
    const auto& [foot, head] = rp.ramps.front();
    const Vec3 dir = (head - foot).flat() / (head - foot).flat().length();
    const Vec3 high = foot + dir * ((head - foot).flat().length() * 3 / 4);
    CHECK(r.inRamp(high.x, high.y, town().pos.z + Fixed::one()));
    CHECK(!r.inRamp(foot.x, foot.y, town().pos.z + Fixed::one()));
    // Beside the ramp (its open side), walking past along it, he stays on the ground.
    const Vec3 side{-dir.y, dir.x, Fixed::zero()};
    Vec3 in = side;
    if ((foot + side * m(4) - rp.centre).flat().length() > (foot - side * m(4) - rp.centre).flat().length()) in = -side;
    WorldConfig cfg;
    cfg.region = townWindow();
    World w(cfg);
    const Vec3 start = foot - dir * m(4) + in * m(4), end = head + in * m(4);
    const EntityId id = w.spawnUnit(0, {start.x, start.y, town().pos.z}, dir, unitStats(UnitType::LightInfantry));
    CHECK(reach(w, id, {end.x, end.y, town().pos.z}, 60));
    CHECK(w.findUnit(id)->pos.z < town().pos.z + Fixed::one());
}
