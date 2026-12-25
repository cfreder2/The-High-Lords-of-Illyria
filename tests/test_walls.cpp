// The top of a castle wall in battle: a walk with a parapet, one archer to
// each embrasure, defenders exposed by the angle of the shot, bodies lying on
// the walk, and missiles passing a broken gate (docs/GAME_DESIGN.md, castles).
#include <cstdio>
#include <memory>

#include "illyria/sim/continent.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {
using Castle = Continent::Castle;
Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t a, int64_t b) { return Fixed::fromRatio(a, b); }

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
// The neutral town (not a capital) with the most open fields round its
// walls, out to where engines stand (the towns stand close together: its
// battle window holds some of theirs too), and the window on it.
const Continent::City& town() {
    static const Continent::City* chosen = [] {
        const auto& cs = continent().cities();
        const Continent::City* best = &cs[Continent::kFactionCount];
        int most = -1;
        for (size_t i = Continent::kFactionCount; i < cs.size(); ++i) {
            if (!cs[i].walled) continue;  // (a village has no walls)
            int open = 0;
            for (int a = 0; a < 24; ++a) {
                const Fixed angle = kTwoPi * a / 24;
                for (int64_t d = 40; d <= 130; d += 30) {
                    const Vec3 p = cs[i].pos + Vec3{cos(angle), sin(angle), Fixed::zero()} * (cs[i].radius + Fixed::fromInt(d));
                    bool clear = true;
                    for (size_t k = 0; k < cs.size(); ++k)
                        clear = clear && (k == i || (cs[k].pos - p).flat().length() > cs[k].radius + Fixed::fromInt(15));
                    const Ground g = continent().groundAt(p.x, p.y);
                    open += clear && (g == Ground::Plains || g == Ground::Road || g == Ground::Mud || g == Ground::Sand);
                }
            }
            if (open > most) {
                most = open;
                best = &cs[i];
            }
        }
        return best;
    }();
    return *chosen;
}
std::shared_ptr<const Region> siege() {
    static const auto rg = std::make_shared<const Region>(Region::fromContinent(continent(), town().pos, 256));
    return rg;
}

// A stretch of curtain wall: the longest with embrasures, its way along and out.
struct Wall {
    const WallSeg* seg = nullptr;
    Vec3 dir, out;
    Fixed len;
    Fixed along(const Vec3& p) const { return (p - seg->a).flat().dot(dir); }
    Fixed across(const Vec3& p) const { return (p - seg->a).flat().dot(out); }
    Vec3 at(Fixed s, Fixed v) const {
        Vec3 p = seg->a + dir * s + out * v;
        p.z = Fixed::zero();
        return p;
    }
    // Inside the walk, short of the parapet, for a body of this radius.
    Fixed inner(Fixed radius) const { return seg->halfThick - Castle::kParapetThick - radius; }
};
// The town's own (its neighbours' stand in the window too), and of those with
// open fields 120 m out, where engines stand, the longest.
Wall longestWall() {
    const Region& rg = *siege();
    const Vec3 middle{town().pos.x - rg.origin().x, town().pos.y - rg.origin().y, Fixed::zero()};
    Wall best;
    bool bestOpen = false;
    for (const WallSeg& w : rg.walls()) {
        if (w.walk <= Fixed::zero() || w.crenels.size() < 3) continue;
        if (((w.a + w.b) * r(1, 2) - middle).flat().length() > town().radius) continue;
        const Fixed len = (w.b - w.a).flat().length();
        const Vec3 front = (w.a + w.b) * r(1, 2) + w.out * m(120);
        const Ground g = rg.groundAt(front.x, front.y);
        bool open = g == Ground::Plains || g == Ground::Road || g == Ground::Mud;
        for (const Rampart& rp : rg.ramparts()) open = open && !Gate::inside(rp, front);
        if (best.seg && ((bestOpen && !open) || (open == bestOpen && len <= best.len))) continue;
        best.seg = &w;
        best.len = len;
        best.dir = (w.b - w.a).flat() / len;
        best.out = w.out;
        bestOpen = open;
    }
    return best;
}
// The embrasure nearest the wall's middle: where its archer stands.
Vec3 middleEmbrasure(const Wall& w) {
    Fixed best = m(100000);
    Vec3 spot;
    for (const Fixed c : w.seg->crenels) {
        const Fixed d = abs(c - w.len / 2);
        if (d >= best) continue;
        best = d;
        spot = w.at(c, w.seg->halfThick - Castle::kParapetThick - r(9, 20));
    }
    return spot;
}
// A target that takes a lot of killing and does not shoot back.
UnitStats dummy() {
    UnitStats s = unitStats(UnitType::Archers);
    s.maxHp = 1000000;
    s.ranged = {};
    s.aggroRange = Fixed::zero();
    return s;
}
// Inside a wall's stone (not on its walk, not under the stone over a gate)?
bool inStone(const Unit& u) {
    for (const WallSeg& w : siege()->walls()) {
        if (w.walk <= Fixed::zero()) continue;
        const Vec3 ab = (w.b - w.a).flat();
        const Fixed len = ab.length();
        const Fixed s = (u.pos - w.a).flat().dot(ab) / len, v = (u.pos - w.a).flat().dot(w.out);
        if (s < Fixed::zero() || s > len || abs(v) >= w.halfThick) continue;
        if (u.pos.z + u.stats.height <= w.a.z) continue;  // in the gate passage
        if (u.pos.z < w.walk - r(1, 10)) return true;    // in the slab
        if (u.pos.z < w.walk + Castle::kMerlonTop && v > w.halfThick - Castle::kParapetThick + r(1, 100)) return true;  // in the parapet
    }
    return false;
}
// Fraction of hits on a defender at the middle embrasure, by six archers this far out.
struct Volley {
    int hits = 0, shots = 0;
    uint64_t checksum = 0;
};
Volley shootAtEmbrasure(Fixed distance, uint64_t seed) {
    WorldConfig cfg;
    cfg.region = siege();
    cfg.seed = seed;
    World w(cfg);
    const Wall wall = longestWall();
    const Vec3 spot = middleEmbrasure(wall);
    const EntityId target = w.spawnUnit(1, spot, wall.out, dummy());
    for (int i = 0; i < 6; ++i)
        w.spawnUnit(0, spot + wall.out * distance + wall.dir * m(i * 2 - 5), -wall.out, unitStats(UnitType::Archers));
    Volley v;
    for (int t = 0; t < 40 * kTicksPerSecond; ++t) {
        w.step({});
        for (const ImpactEvent& e : w.impacts()) v.hits += e.kind == ImpactEvent::Kind::Hit && e.hitUnit == target;
        for (const Projectile& p : w.projectiles()) v.shots += p.kind == ProjectileKind::Arrow && p.ageTicks == 1;
    }
    v.checksum = w.checksum();
    return v;
}
}  // namespace

TEST(a_wall_walk_holds_one_archer_to_each_embrasure) {
    const Region& rg = *siege();
    const Continent::Castle::Ring& ring = town().castle.rings.front();
    Fixed perimeter;
    for (size_t e = 0; e < ring.corners.size(); ++e) {
        perimeter += (ring.corners[(e + 1) % ring.corners.size()] - ring.corners[e]).flat().length();
        const std::vector<Fixed> c = ring.crenels(e);
        for (size_t k = 1; k < c.size(); ++k) CHECK(c[k] - c[k - 1] >= Castle::kCrenelPitch - r(1, 100));
    }
    const Vec3 middle{town().pos.x - rg.origin().x, town().pos.y - rg.origin().y, Fixed::zero()};
    const Rampart* own = &rg.ramparts().front();  // the town's own walls, among its neighbours'
    for (const Rampart& rp : rg.ramparts())
        if ((rp.centre - middle).flat().length() < (own->centre - middle).flat().length()) own = &rp;
    const size_t places = own->embrasures.size();
    std::printf("  %zu embrasures round %.0f m of wall\n", places, perimeter.toDouble());
    // A modest number: no more than one every pitch, but not a bare wall either.
    CHECK(Fixed::fromInt(static_cast<int64_t>(places)) * Castle::kCrenelPitch <= perimeter);
    CHECK(Fixed::fromInt(static_cast<int64_t>(places)) * Castle::kCrenelPitch * 3 >= perimeter);

    // Archers all along one wall's walk, a foe out in front: only those at
    // an embrasure can shoot; the rest stand behind merlons.
    WorldConfig cfg;
    cfg.region = siege();
    cfg.seed = 5;
    World w(cfg);
    const Wall wall = longestWall();
    std::vector<EntityId> line;
    for (Fixed s = m(6); s < wall.len - m(6); s += r(3, 2)) line.push_back(w.spawnUnit(1, wall.at(s, Fixed::zero()), wall.out, unitStats(UnitType::Archers)));
    for (int i = 0; i < 4; ++i) w.spawnUnit(0, wall.at(wall.len / 2 + m(i * 3), m(40)), -wall.out, dummy());
    std::vector<EntityId> shooters;
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) {
        w.step({});
        for (const Projectile& p : w.projectiles()) {
            if (p.ageTicks != 1 || p.kind != ProjectileKind::Arrow) continue;
            bool seen = false;
            for (EntityId id : shooters) seen = seen || id == p.shooter;
            if (!seen) shooters.push_back(p.shooter);
        }
    }
    std::printf("  %zu archers on a %.0f m wall with %zu embrasures: %zu shot\n", line.size(), wall.len.toDouble(), wall.seg->crenels.size(), shooters.size());
    CHECK(!shooters.empty());
    CHECK(shooters.size() <= wall.seg->crenels.size());
    CHECK(shooters.size() * 2 < line.size());
}

TEST(a_defender_at_an_embrasure_is_hit_more_from_afar_than_from_below) {
    const Volley far = shootAtEmbrasure(m(45), 3), near = shootAtEmbrasure(m(5), 3);
    std::printf("  from 45 m: %d hits of %d arrows; from under the wall: %d of %d\n", far.hits, far.shots, near.hits, near.shots);
    CHECK(far.hits >= 3);
    CHECK(far.hits > near.hits * 2);
}

TEST(defenders_walk_the_wall_walk_inside_the_parapet) {
    WorldConfig cfg;
    cfg.region = siege();
    World w(cfg);
    const Wall wall = longestWall();
    const Fixed walk = wall.seg->walk;
    const EntityId id = w.spawnUnit(1, wall.at(m(7), Fixed::zero()), wall.dir, unitStats(UnitType::Archers));
    const Vec3 end = wall.at(wall.len - m(7), wall.inner(r(2, 5)));  // right up against the parapet
    const Command go{1, id, Command::Type::Move, end};
    w.step(std::span(&go, 1));
    bool onTop = true, inside = true, arrived = false;
    for (int t = 0; t < 60 * kTicksPerSecond && !arrived; ++t) {
        w.step({});
        const Unit& u = *w.findUnit(id);
        onTop = onTop && abs(u.pos.z - walk) < r(1, 10);
        inside = inside && wall.across(u.pos) <= wall.inner(u.stats.radius) + r(1, 100) && !inStone(u);
        arrived = (u.pos - end).flat().length() < m(1);
    }
    CHECK(arrived);
    CHECK(onTop);
    CHECK(inside);
}

TEST(arrows_fly_through_a_broken_gate_and_fall_to_the_ground) {
    WorldConfig cfg;
    cfg.region = siege();
    cfg.seed = 6;
    World w(cfg);
    const Region& rg = *siege();
    // The town's own gate: the one nearest its middle.
    const Vec3 middle{town().pos.x - rg.origin().x, town().pos.y - rg.origin().y, Fixed::zero()};
    size_t gate = 0;
    for (size_t i = 1; i < rg.gates().size(); ++i)
        if (((rg.gates()[i].a + rg.gates()[i].b) * r(1, 2) - middle).flat().length() < ((rg.gates()[gate].a + rg.gates()[gate].b) * r(1, 2) - middle).flat().length()) gate = i;
    const Gate& g = rg.gates()[gate];
    const Vec3 centre = (g.a + g.b) * r(1, 2);
    w.setGateHolder(gate, 1);
    // First at the shut doors: arrows stick in the oak.
    std::vector<Command> orders;
    for (int i = 0; i < 8; ++i) {
        const EntityId a = w.spawnUnit(0, centre + g.out * m(30) + Vec3{m(i % 4 - 2), m(i / 4), m(0)}, -g.out, unitStats(UnitType::Archers));
        orders.push_back({0, a, Command::Type::AttackGate, centre});
    }
    w.step(orders);
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) w.step({});
    const Terrain& land = rg.terrain();
    const auto hanging = [&] {
        // Arrows above the ground in the gateway, in or before the doors.
        int n = 0;
        const Vec3 ab = (g.b - g.a).flat();
        for (const Remain& rm : w.remains()) {
            if (rm.kind != RemainKind::Arrow) continue;
            const Vec3 rel = (rm.pos - g.a).flat();
            if (rel.dot(ab) < Fixed::zero() || rel.dot(ab) > ab.lengthSq() || abs(rel.dot(g.out)) > m(3)) continue;
            n += rm.pos.z > land.heightAt(rm.pos.x, rm.pos.y) + r(3, 10);
        }
        return n;
    };
    const int stuck = hanging();
    // Broken: what was stuck in it falls, and what is shot through flies on into the town.
    w.setGateHp(gate, 0);
    orders.clear();
    for (const Unit& u : w.units()) orders.push_back({0, u.id, Command::Type::AttackGround, centre - g.out * m(25)});
    w.step(orders);
    for (int t = 0; t < 30 * kTicksPerSecond; ++t) w.step({});
    int through = 0;
    for (const Remain& rm : w.remains()) {
        if (rm.kind != RemainKind::Arrow || (rm.pos - g.a).flat().dot(g.out) > -m(6)) continue;
        through += rm.pos.z < land.heightAt(rm.pos.x, rm.pos.y) + r(3, 10);
    }
    std::printf("  stuck in the shut gate %d; after it broke: %d hanging, %d flew through into the town\n", stuck, hanging(), through);
    CHECK(stuck >= 3);
    CHECK(hanging() == 0);
    CHECK(through >= 10);
}

namespace {
// The town's own gate (the one nearest its middle), as the siege scenario's.
size_t townGate() {
    const Region& rg = *siege();
    const Vec3 middle{town().pos.x - rg.origin().x, town().pos.y - rg.origin().y, Fixed::zero()};
    size_t best = 0;
    for (size_t i = 1; i < rg.gates().size(); ++i)
        if (((rg.gates()[i].a + rg.gates()[i].b) * r(1, 2) - middle).flat().length() < ((rg.gates()[best].a + rg.gates()[best].b) * r(1, 2) - middle).flat().length()) best = i;
    return best;
}
}  // namespace

TEST(engines_batter_a_gate_from_their_reach_and_open_it_in_a_few_stones) {
    for (const int mode : {0, 1, 2}) {  // ordered at the gate; marched to the foot of it; left alone in reach
        WorldConfig cfg;
        cfg.region = siege();
        cfg.seed = 5;
        World w(cfg);
        const Region& rg = *siege();
        const size_t gi = townGate();
        const Gate& g = rg.gates()[gi];
        const Vec3 centre = (g.a + g.b) * r(1, 2);
        w.setGateHolder(gi, 1);
        std::vector<Command> orders;
        std::vector<EntityId> cats;
        for (int i = 0; i < 2; ++i) {
            // (120 m and 136 m out, and never within 90 m of the doors, when an engine threw 150 m.)
            const Vec3 at = centre + g.out * m(mode == 2 ? 80 : 100) + (g.b - g.a).flat() * r(i * 3 - 2, 8);
            cats.push_back(w.spawnUnit(0, at, -g.out, unitStats(UnitType::Catapult)));
            if (mode == 0) orders.push_back({0, cats.back(), Command::Type::AttackGate, centre});
            if (mode == 1) orders.push_back({0, cats.back(), Command::Type::Move, centre + g.out * m(4)});
        }
        w.step(orders);
        int opened = -1;
        for (int t = 0; t < 120 * kTicksPerSecond; ++t) {
            w.step({});
            if (opened < 0 && w.gates()[gi].broken()) opened = t / kTicksPerSecond;
        }
        float nearest = 1e9f;
        for (EntityId id : cats) nearest = std::min(nearest, static_cast<float>((w.findUnit(id)->pos - centre).flat().length().toDouble()));
        std::printf("  mode %d: gate open at %d s, hp %d, nearest engine %.0f m from the doors\n", mode, opened, w.gates()[gi].hp, nearest);
        CHECK(opened >= 0 && opened <= 90);
        CHECK(nearest > 70.0f);  // from its own reach, which the walks' and the towers' bows now reach too
    }
}
