// Set pieces (engine/sim/src/world_traps.cpp; docs/GAME_DESIGN.md, "Set pieces"): a rockslide, a pile of logs, a rack of
// kegs and a standing stone, set going by a man sent to them, by a man who stands at the lever with the foe below, by a
// blast, or by one another; the powder keg; the sandbox's powers; and the same scene twice is the same world.
#include <cstdio>
#include <memory>
#include <vector>

#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};

UnitStats stander(UnitType type = UnitType::LightInfantry) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.ranged = {};
    s.melee.damage = 0;
    return s;
}

World field(int64_t gradePct = 0, uint64_t seed = 7) {
    constexpr int32_t n = 96;
    std::vector<Fixed> heights;
    for (int64_t y = 0; y <= n; ++y)
        for (int64_t x = 0; x <= n; ++x) heights.push_back(m(40) - Fixed::fromRatio(x * 4 * gradePct, 100));
    WorldConfig c;
    c.seed = seed;
    c.region = std::make_shared<const Region>(Region::fromGround(n, std::vector<Ground>(static_cast<size_t>(n) * n, Ground::Plains), heights));
    return World(c);
}

// `n` men of `side` in a block across the way of a thing going east from x.
std::vector<EntityId> block(World& w, PlayerId side, int n, int64_t x, int64_t y = 192) {
    std::vector<EntityId> ids;
    for (int i = 0; i < n; ++i) ids.push_back(w.spawnUnit(side, {m(x + i / 6 * 2), m(y - 5 + i % 6 * 2), w.groundHeight(m(x), m(y))}, -kEast, stander()));
    return ids;
}
int dead(const World& w, const std::vector<EntityId>& ids) {
    int n = 0;
    for (EntityId id : ids) n += !w.findUnit(id)->alive();
    return n;
}
Trap trap(Trap::Kind k, int64_t x, int64_t y = 192, const Vec3& dir = kEast) {
    Trap t;
    t.kind = k;
    t.pos = {m(x), m(y), m(0)};
    t.dir = dir;
    return t;
}
void run(World& w, int ticks) {
    for (int i = 0; i < ticks; ++i) w.step({});
}

}  // namespace

TEST(a_man_sent_to_a_set_piece_works_it_and_what_comes_off_it_ploughs_through_the_men_below) {
    for (Trap::Kind k : {Trap::Kind::Rocks, Trap::Kind::Logs, Trap::Kind::Kegs}) {
        World w = field(20);
        const size_t i = w.placeTrap(trap(k, 100));
        const EntityId hand = w.spawnUnit(0, {m(85), m(192), m(30)}, kEast, stander());
        const std::vector<EntityId> foes = block(w, 1, 24, 122);
        run(w, 60);
        CHECK(w.traps()[i].ready());  // nobody at it, nothing goes
        Command c{0, hand, Command::Type::Spring};
        c.objectIndex = static_cast<int32_t>(i);
        w.step({&c, 1});
        run(w, 15 * kTicksPerSecond);
        std::printf("  set piece %d: %d of 24 below it dead\n", static_cast<int>(k), dead(w, foes));
        CHECK(!w.traps()[i].ready());
        CHECK(w.traps()[i].loosed == w.traps()[i].count);
        CHECK(dead(w, foes) >= 5);
        CHECK(w.findUnit(hand)->alive());
    }
}

TEST(a_man_at_the_lever_lets_it_go_at_the_foe_but_never_at_his_own) {
    World foe = field(20), own = field(20);
    for (World* w : {&foe, &own}) {
        w->placeTrap(trap(Trap::Kind::Rocks, 100));
        w->spawnUnit(0, {m(97), m(192), m(20)}, kEast, stander());
        block(*w, 1, 12, 125);
    }
    block(own, 0, 1, 135);
    run(foe, 40);
    run(own, 40);
    CHECK(!foe.traps()[0].ready());
    CHECK(own.traps()[0].ready());
}

TEST(standing_stones_fall_one_on_the_next_and_crush_who_is_under_them) {
    World w = field();
    for (int i = 0; i < 5; ++i) {
        // (Each would fall north of itself: struck, it goes the way it is struck.)
        Trap t = trap(Trap::Kind::Column, 100 + i * 10, 192, i ? Vec3{Fixed::zero(), Fixed::one(), Fixed::zero()} : kEast);
        t.height = m(12);
        w.placeTrap(t);
    }
    std::vector<EntityId> under, beside;
    for (int i = 0; i < 5; ++i) {
        under.push_back(w.spawnUnit(1, {m(105 + i * 10), m(192), m(40)}, kEast, stander()));
        beside.push_back(w.spawnUnit(1, {m(105 + i * 10), m(202), m(40)}, kEast, stander()));
    }
    w.springTrap(0);
    run(w, 12 * kTicksPerSecond);
    for (const Trap& t : w.traps()) CHECK(t.fallen);
    std::printf("  five stones: %d of 5 under them dead, %d of 5 beside them\n", dead(w, under), dead(w, beside));
    CHECK(dead(w, under) >= 4);
    CHECK(dead(w, beside) == 0);
}

TEST(kegs_wait_for_a_spark_and_then_go_up_one_after_another) {
    World w = field();
    for (int i = 0; i < 6; ++i) w.placeKeg({m(100 + i * 6), m(192), m(40)});
    const std::vector<EntityId> foes = block(w, 1, 12, 128);
    run(w, 90);
    CHECK(w.projectiles().size() == size_t{6});
    // Lit by hand: it rolls off the way he came at it, and he is out of its blast.
    const EntityId hand = w.spawnUnit(0, {m(92), m(192), m(40)}, kEast, stander());
    Command c{0, hand, Command::Type::Spring};
    c.targetUnit = w.projectiles()[0].id;
    w.step({&c, 1});
    int blasts = 0;
    for (int i = 0; i < 12 * kTicksPerSecond; ++i) {
        w.step({});
        for (const ImpactEvent& e : w.impacts()) blasts += e.kind == ImpactEvent::Kind::Explosion;
    }
    std::printf("  %d blasts, %d of 12 dead\n", blasts, dead(w, foes));
    CHECK(blasts == 6);
    CHECK(dead(w, foes) >= 6);
    CHECK(w.findUnit(hand)->alive());
}

TEST(a_blast_or_a_boulder_sets_a_set_piece_going) {
    World w = field();
    w.placeTrap(trap(Trap::Kind::Rocks, 100));
    w.placeTrap(trap(Trap::Kind::Logs, 160));
    w.placeKeg({m(96), m(192), m(40)}, {}, 5);
    const EntityId stone = w.launchBody(Projectile::Body::Giant, 0, {m(160), m(172), m(41)}, {m(0), m(16), m(0)});
    CHECK(stone != kNoEntity);
    run(w, 6 * kTicksPerSecond);
    CHECK(!w.traps()[0].ready());
    CHECK(!w.traps()[1].ready());
}

TEST(the_sandboxs_powers_strike_where_they_are_called) {
    World w = field();
    const std::vector<EntityId> a = block(w, 1, 12, 60), b = block(w, 1, 12, 120), c = block(w, 1, 12, 180), d = block(w, 1, 12, 250);
    w.callMeteor({m(62), m(192), m(0)});
    w.callLightning({m(121), m(192), m(0)});
    w.shove({m(178), m(192), m(0)}, m(14), m(14));
    w.callWhirl({m(248), m(192), m(0)}, {m(2), m(0), m(0)});
    Fixed highest;
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) {
        w.step({});
        for (EntityId id : d) highest = max(highest, w.findUnit(id)->pos.z - m(40));
    }
    std::printf("  meteor %d, lightning %d, shove %d, whirlwind %d dead of 12 each; lifted %.1f m\n", dead(w, a), dead(w, b), dead(w, c), dead(w, d), highest.toDouble());
    CHECK(dead(w, a) >= 8);
    CHECK(dead(w, b) >= 3);
    CHECK(w.findUnit(c[8])->pos.x > m(182));  // (thrown, not where he stood)
    CHECK(highest > m(5) && highest < m(40));
}

TEST(set_pieces_are_the_same_world_twice) {
    uint64_t sums[2];
    for (uint64_t& sum : sums) {
        World w = field(15);
        w.placeTrap(trap(Trap::Kind::Rocks, 100));
        w.placeTrap(trap(Trap::Kind::Kegs, 100, 210));
        block(w, 1, 24, 130);
        w.springTrap(0);
        w.springTrap(1);
        w.callWhirl({m(130), m(192), m(0)}, {m(3), m(0), m(0)});
        run(w, 10 * kTicksPerSecond);
        sum = w.checksum();
    }
    CHECK(sums[0] == sums[1]);
}
