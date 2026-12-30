// What a blast does to the land, the woods and the dead (engine/sim/src/world_blast.cpp, World::explode): it digs a hole
// that every height has and a man climbs out of, throws trees down away from it, sweeps shrubs away, tears up the dead who
// lie near, and flings arrows, blades and limbs that hurt whom they strike; and a saved Conquest keeps the land so.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#include "illyria/sim/conquest.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }
const Vec3 kEast{Fixed::one(), {}, {}};
constexpr int32_t kCells = 64;
const Vec3 kMid{Fixed::fromInt(128), Fixed::fromInt(128), {}};

const Explosive& charge() {
    static const Explosive c = unitStats(UnitType::DwarfGrenadier).satchels.charge;
    return c;
}
// Level grass (rising `slope` a metre to the east), with what is set on it.
std::shared_ptr<const Region> field(const std::vector<Obstacle>& things = {}, Fixed slope = {}, Ground kind = Ground::Plains) {
    std::vector<Fixed> heights;
    for (int32_t y = 0; y <= kCells; ++y)
        for (int32_t x = 0; x <= kCells; ++x) heights.push_back(slope * (x * 4));
    return std::make_shared<const Region>(Region::fromGround(kCells, std::vector<Ground>(static_cast<size_t>(kCells) * kCells, kind), heights, things));
}
World worldOn(std::shared_ptr<const Region> rg, uint64_t seed = 7) {
    WorldConfig cfg;
    cfg.seed = seed;
    cfg.region = std::move(rg);
    return World(cfg);
}
Obstacle thing(Obstacle::Kind kind, const Vec3& at, Fixed radius, Fixed height) {
    Obstacle o;
    o.kind = kind;
    o.pos = at;
    o.radius = radius;
    o.height = height;
    o.solid = kind != Obstacle::Kind::Bush;
    return o;
}
UnitStats idle(UnitType type) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.melee.damage = 0;
    s.ranged.muzzleSpeed = Fixed::zero();
    s.shield.blockChance = Fixed::zero();
    s.satchels = {};
    return s;
}
void blast(World& w, const Vec3& at, int ticks = 4) {
    w.placeSatchel(0, at, charge(), 1);
    for (int t = 0; t < ticks; ++t) w.step({});
}

}  // namespace

TEST(a_blast_digs_a_hole_and_blast_upon_blast_only_so_deep) {
    World w = worldOn(field());
    const uint32_t before = w.cratersDug();
    blast(w, kMid);
    CHECK(w.craters().size() == 1 && w.cratersDug() != before);
    const Fixed middle = w.groundHeight(kMid.x, kMid.y), lip = w.groundHeight(kMid.x + r(29, 10), kMid.y), beyond = w.groundHeight(kMid.x + m(5), kMid.y);
    std::printf("  one satchel: %.2f m deep, its lip %.2f m high, %.2f m five metres off\n", -middle.toDouble(), lip.toDouble(), beyond.toDouble());
    CHECK(middle < -r(9, 10) && middle > -r(13, 10) && lip > r(1, 20) && beyond == Fixed::zero());
    for (int k = 0; k < 12; ++k) blast(w, kMid);
    const Fixed deepest = w.groundHeight(kMid.x, kMid.y);
    std::printf("  thirteen on one spot: %.2f m, %zu holes\n", -deepest.toDouble(), w.craters().size());
    CHECK(deepest < middle && deepest >= -r(8, 5));
}

TEST(water_and_stone_are_not_dug) {
    World sea = worldOn(field({}, {}, Ground::Shallows));
    blast(sea, kMid);
    CHECK(sea.craters().empty());
    World by = worldOn(field({thing(Obstacle::Kind::Boulder, kMid + kEast * m(2), Fixed::one(), m(2))}));
    blast(by, kMid);
    const Fixed under = by.groundHeight(kMid.x + r(11, 10), kMid.y);
    std::printf("  a boulder a metre off: %zu hole, %.2f m deep at the stone\n", by.craters().size(), -under.toDouble());
    CHECK(under > -r(1, 10));
}

TEST(a_man_walks_down_into_a_hole_and_out_again) {
    // On the level and across a hillside of 3 in 5, where the hole's upper wall is at its steepest.
    for (const Fixed slope : {Fixed::zero(), r(3, 5)}) {
        World w = worldOn(field({}, slope));
        const auto on = [&](const Vec3& p) { return Vec3{p.x, p.y, w.groundHeight(p.x, p.y)}; };
        for (int k = 0; k < 3; ++k) blast(w, on(kMid));
        const EntityId id = w.spawnUnit(0, on(kMid - kEast * m(9)), kEast, idle(UnitType::Warrior));
        const Command go{0, id, Command::Type::Move, on(kMid + kEast * m(9))};
        w.step(std::span(&go, 1));
        Fixed lowest = m(1000);
        int ticks = 0;
        for (; ticks < 60 * kTicksPerSecond && (w.findUnit(id)->pos - go.target).flat().length() > m(1); ++ticks) {
            w.step({});
            const Unit& u = *w.findUnit(id);
            lowest = min(lowest, u.pos.z - slope * u.pos.x);
            CHECK(u.pos.z == w.groundHeight(u.pos.x, u.pos.y));
        }
        std::printf("  slope %.1f: across in %.1f s, %.2f m down at the lowest\n", slope.toDouble(), ticks / 30.0, -lowest.toDouble());
        CHECK(ticks < 25 * kTicksPerSecond && lowest < -r(1, 2));
    }
}

TEST(a_blast_throws_down_trees_away_from_it_and_sweeps_shrubs_away) {
    const Vec3 tree = kMid + kEast * m(3), bush = kMid - kEast * m(3), far = kMid + kEast * m(30);
    World w = worldOn(field({thing(Obstacle::Kind::Pine, tree, r(2, 5), m(12)), thing(Obstacle::Kind::Bush, bush, Fixed::one(), Fixed::one()),
                             thing(Obstacle::Kind::Oak, far, r(1, 2), m(12))}));
    const EntityId under = w.spawnUnit(1, kMid + kEast * m(10), kEast, idle(UnitType::LightInfantry));
    const int32_t whole = w.findUnit(under)->hp;
    blast(w, kMid);
    CHECK(w.sceneryFire(0) != nullptr && w.sceneryFire(0)->blown && w.sceneryFire(1) != nullptr && w.sceneryFire(1)->state == SceneryFire::State::Gone);
    CHECK(w.sceneryFire(2) == nullptr);
    if (!w.sceneryFire(0)) return;
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) w.step({});
    const SceneryFire& s = *w.sceneryFire(0);
    std::printf("  the pine lies %.1f m east of its foot; the man it fell on lost %d of %d\n", (s.top - s.foot).x.toDouble(), whole - w.findUnit(under)->hp, whole);
    CHECK(s.stage == 2 && s.state == SceneryFire::State::Out && (s.top - s.foot).x > m(8));
    CHECK(w.findUnit(under)->hp < whole);
    CHECK(w.fireCells().empty() && w.burntGround().empty());  // (green wood: nothing burns)
}

TEST(the_dead_near_a_blast_are_torn_up_and_what_it_flings_wounds) {
    int hurt = 0, blades = 0, arrows = 0, lost = 0, kills = 0, foes = 0;
    for (uint64_t seed = 1; seed <= 12; ++seed) {
        World w = worldOn(field(), seed);
        const EntityId hand = w.spawnUnit(0, kMid - kEast * m(60), kEast, idle(UnitType::DwarfGrenadier));
        const EntityId dead = w.spawnUnit(1, kMid + kEast, kEast, idle(UnitType::Warrior));
        UnitStats bow = unitStats(UnitType::Archers);
        bow.aggroRange = Fixed::zero();
        const EntityId archer = w.spawnUnit(1, kMid - kEast, kEast, bow);
        // Killed by a part thrown at them: whole bodies.
        for (const EntityId id : {dead, archer}) {
            for (int k = 0; k < 400 && w.findUnit(id)->alive(); ++k) {
                w.launchPart(RemainKind::Torso, 0, w.findUnit(id)->pos + Vec3{-m(2), {}, Fixed::one()}, {m(24), {}, Fixed::one()});
                for (int t = 0; t < 4; ++t) w.step({});
            }
            CHECK(!w.findUnit(id)->alive() && !w.findUnit(id)->gibbed);
        }
        // A ring of men beyond the blast's own reach.
        std::vector<EntityId> ring;
        for (int k = 0; k < 24; ++k) {
            const Fixed a = r(k * 6283, 24000);
            ring.push_back(w.spawnUnit(1, kMid + Vec3{cos(a), sin(a), {}} * m(7), kEast, idle(UnitType::LightInfantry)));
        }
        const int32_t each = w.findUnit(ring[0])->hp;
        for (int t = 0; t < 30; ++t) w.step({});
        w.placeSatchel(0, kMid, charge(), 1);
        for (int t = 0; t < 4; ++t) {
            w.step({});
            for (const Projectile& p : w.projectiles())
                if (t == 2 && p.flung) blades += p.remain == RemainKind::Blade, arrows += p.remain == RemainKind::Arrow;
        }
        CHECK(w.findUnit(dead)->gibbed && w.findUnit(archer)->gibbed);
        for (int t = 0; t < 5 * kTicksPerSecond; ++t) w.step({});
        for (const EntityId id : ring) {
            const int32_t took = each - w.findUnit(id)->hp;
            hurt += took > 0, lost += took, foes += !w.findUnit(id)->alive();
        }
        kills += w.findUnit(hand)->kills;
    }
    std::printf("  12 blasts between two dead men: %d blades and %d arrows flung, %d of 288 men round about hurt, %.1f hit points each, %d killed\n", blades, arrows, hurt, hurt ? static_cast<double>(lost) / hurt : 0.0, foes);
    CHECK(blades >= 6 && arrows >= 18 && hurt >= 12);
    CHECK(lost < 24 * 12 * 8);  // (wounds, not a second blast)
}

TEST(holes_and_blasts_are_the_same_on_every_machine) {
    const auto run = [] {
        World w = worldOn(field({thing(Obstacle::Kind::Pine, kMid + kEast * m(3), r(2, 5), m(12))}), 99);
        for (int k = 0; k < 10; ++k) w.spawnUnit(k % 2, kMid + Vec3{m(k % 5 - 2), m(k / 5 * 2 - 1), {}}, kEast, unitStats(UnitType::LightInfantry));
        for (int k = 0; k < 4; ++k) blast(w, kMid + Vec3{m(k), m(k % 2), {}}, 20);
        return w.checksum();
    };
    CHECK(run() == run());
}

TEST(a_saved_conquest_keeps_the_holes_and_the_trees_thrown_down) {
    static const Continent land(20261027);
    Conquest c(land, 77);
    c.prepareWorld();
    for (int t = 0; t < kTicksPerSecond; ++t) c.step();
    World& w = *c.presentedWorld();
    const Region& rg = *w.region();
    size_t tree = 0;
    // A tree on dry land clear of anything built.
    for (size_t k = 0; k < rg.obstacles().size() && w.craters().empty(); k += 37) {
        const Obstacle& o = rg.obstacles()[k];
        if (o.kind != Obstacle::Kind::Pine && o.kind != Obstacle::Kind::Oak) continue;
        const Vec3 at = o.pos + kEast * m(2);
        w.placeSatchel(0, {at.x, at.y, w.groundHeight(at.x, at.y)}, charge(), 1);
        for (int t = 0; t < 4; ++t) c.step();
        tree = k;
    }
    CHECK(!w.craters().empty() && w.sceneryFire(tree) != nullptr && w.sceneryFire(tree)->blown);
    if (w.craters().empty() || !w.sceneryFire(tree)) return;
    for (int t = 0; t < 12 * kTicksPerSecond; ++t) c.step();
    const Vec3 hole = w.craters()[0].at;
    const std::string text = c.save();
    const Fixed deep = w.groundHeight(hole.x, hole.y);
    std::string why;
    std::unique_ptr<Conquest> back = Conquest::load(land, text, &why);
    CHECK(back != nullptr);
    if (!back) {
        std::printf("  load refused: %s\n", why.c_str());
        return;
    }
    const World& bw = *back->world();
    std::printf("  %zu holes, the first %.2f m below the land; loaded again the same\n", w.craters().size(), (rg.terrain().heightAt(hole.x, hole.y) - deep).toDouble());
    CHECK(back->checksum() == c.checksum() && bw.craterSum() == w.craterSum() && bw.craterSum() != 0);
    CHECK(bw.groundHeight(hole.x, hole.y) == deep && bw.sceneryFire(tree) != nullptr && bw.sceneryFire(tree)->blown);
    CHECK(back->save() == text);
    // A save of the layout before (13) loads with the land whole.
    std::unique_ptr<Conquest> older = Conquest::load(land, c.save(13), &why);
    CHECK(older != nullptr && older->world()->craters().empty());
}
