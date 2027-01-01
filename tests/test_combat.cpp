// Facing, charges, veterans and height in battle (world_combat.cpp).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <tuple>
#include <vector>

#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;
const Vec3 kNorth{Fixed::zero(), Fixed::one(), Fixed::zero()};

// A tough, still target: it never fights back or turns, and has no shield.
UnitStats dummy(UnitType type = UnitType::HeavyInfantry) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.ranged.autoRange = Fixed::zero();
    s.shield.blockChance = Fixed::zero();
    s.maxHp = 5000;
    return s;
}

// Damage dealt by the first blow that lands on `target`, within `ticks`.
int32_t firstBlow(World& w, EntityId target, int ticks = 20 * kTicksPerSecond) {
    const int32_t before = w.findUnit(target)->hp;
    for (int i = 0; i < ticks; ++i) {
        w.step({});
        for (const ImpactEvent& e : w.impacts())
            if (e.hitUnit == target && e.kind == ImpactEvent::Kind::Hit) return before - w.findUnit(target)->hp;
    }
    return 0;
}
}  // namespace

TEST(hit_sides_follow_the_targets_facing) {
    CHECK(hitSide(kEast, kWest) == HitSide::Front);  // coming at its face
    CHECK(hitSide(kEast, kEast) == HitSide::Rear);   // travelling the way it faces
    CHECK(hitSide(kEast, kNorth) == HitSide::Flank);
}

TEST(blows_in_the_rear_hurt_more_than_in_the_flank_more_than_the_front) {
    // A berserker strikes a still soldier from in front, from the side and from behind.
    const auto blow = [](const Vec3& from) {
        World w(WorldConfig{});
        w.spawnUnit(0, from * m(2), -from, unitStats(UnitType::Berserker));
        const EntityId t = w.spawnUnit(1, {}, kEast, dummy());
        return firstBlow(w, t);
    };
    const int32_t front = blow(kEast), flank = blow(kNorth), rear = blow(kWest);
    std::printf("  berserker blow: front %d, flank %d, rear %d\n", front, flank, rear);
    CHECK(front > 0);
    CHECK(flank > front && rear > flank);
    CHECK_NEAR(static_cast<double>(rear) / front, 2.0, 0.1);
    CHECK_NEAR(static_cast<double>(flank) / front, 1.5, 0.1);
}

TEST(shields_never_block_from_behind_and_a_busy_soldier_is_off_guard) {
    // Two warriors trade blows; a berserker comes up behind the first.
    World w(WorldConfig{});
    const EntityId a = w.spawnUnit(0, {}, kEast, unitStats(UnitType::Warrior));
    w.spawnUnit(1, {r(13, 10), m(0), m(0)}, kWest, unitStats(UnitType::Warrior));
    int fromBehind = 0, blockedBehind = 0, blockedFront = 0;
    for (int i = 0; i < 9 * kTicksPerSecond && w.findUnit(a)->alive(); ++i) {
        if (i == 3 * kTicksPerSecond) w.spawnUnit(1, {-m(4), m(0), m(0)}, kEast, unitStats(UnitType::Berserker));
        w.step({});
        const Unit* u = w.findUnit(a);
        for (const ImpactEvent& e : w.impacts()) {
            if (e.hitUnit != a || e.projectile != kNoEntity) continue;
            const bool behind = e.dir.dot(u->facing) > Fixed::zero();
            fromBehind += behind && e.kind == ImpactEvent::Kind::Hit;
            blockedBehind += behind && e.kind == ImpactEvent::Kind::Blocked;
            blockedFront += !behind && e.kind == ImpactEvent::Kind::Blocked;
        }
    }
    std::printf("  hits from behind %d (blocked %d), blocked in front %d\n", fromBehind, blockedBehind, blockedFront);
    CHECK(fromBehind > 0);
    CHECK(blockedBehind == 0);
    CHECK(blockedFront > 0);
    // Busy with the man in front, he never turned to face the one behind.
    CHECK(!w.findUnit(a)->alive() || w.findUnit(a)->facing.x > Fixed::zero());
}

TEST(arrows_caught_on_a_shield_stay_in_it) {
    // A shieldman who never moves or strikes, shot at from the front: every arrow he catches stands in his shield, until
    // it holds as many as it can.
    World w(WorldConfig{});
    for (int i = 0; i < 6; ++i) w.spawnUnit(0, {m(40), m(3 * i - 8), m(0)}, kWest, unitStats(UnitType::Archers));
    UnitStats s = dummy(UnitType::HeavyInfantry);
    s.maxHp = 100000;
    s.shield.blockChance = Fixed::one();
    const EntityId t = w.spawnUnit(1, {}, kEast, s);
    int blocked = 0;
    for (int i = 0; i < 60 * kTicksPerSecond && blocked < kMaxShieldArrows + 3; ++i) {
        w.step({});
        for (const ImpactEvent& e : w.impacts()) blocked += e.kind == ImpactEvent::Kind::Blocked && e.hitUnit == t && e.projectile != kNoEntity;
        CHECK(w.findUnit(t)->shieldArrows == std::min<int>(blocked, kMaxShieldArrows));
    }
    std::printf("  caught %d, in the shield %d\n", blocked, static_cast<int>(w.findUnit(t)->shieldArrows));
    CHECK(blocked > kMaxShieldArrows);
}

TEST(a_charge_into_the_rear_hurts_more_than_into_the_front) {
    const auto chargeBlow = [](bool rear) {
        World w(WorldConfig{});
        w.spawnUnit(0, {m(28), m(0), m(0)}, kWest, unitStats(UnitType::LightCavalry));
        const EntityId t = w.spawnUnit(1, {}, rear ? kWest : kEast, dummy());
        return firstBlow(w, t);
    };
    const int32_t front = chargeBlow(false), rear = chargeBlow(true);
    std::printf("  light cavalry charge: front %d, rear %d\n", front, rear);
    CHECK(rear > front * 9 / 5);
}

TEST(a_charge_onto_braced_pikes_goes_badly) {
    // A pikeman who stands his ground (still, never turning) meets a charge head on or from behind.
    const auto run = [](bool facingIt) {
        World w(WorldConfig{});
        const EntityId knight = w.spawnUnit(0, {m(28), m(0), m(0)}, kWest, unitStats(UnitType::HeavyCavalry));
        UnitStats pike = dummy(UnitType::Pikemen);
        const EntityId p = w.spawnUnit(1, {}, facingIt ? kEast : kWest, pike);
        bool thrown = false;
        for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
            w.step({});
            thrown = thrown || w.findUnit(knight)->airborne;
            bool struck = false;
            for (const ImpactEvent& e : w.impacts()) struck = struck || e.kind == ImpactEvent::Kind::Hit;
            if (struck) break;
        }
        // (Man and horse: a pike may find either.)
        const UnitStats whole = unitStats(UnitType::HeavyCavalry);
        const int32_t knightLoss = whole.maxHp - w.findUnit(knight)->hp + whole.mountHp - w.findUnit(knight)->mountHp;
        const int32_t pikeLoss = pike.maxHp - w.findUnit(p)->hp;
        return std::tuple{knightLoss, pikeLoss, thrown};
    };
    const auto [kFront, pFront, thrownFront] = run(true);
    const auto [kRear, pRear, thrownRear] = run(false);
    std::printf("  charge on pikes' front: knight loses %d, pikeman %d; on their rear: knight %d, pikeman %d\n", kFront, pFront,
                kRear, pRear);
    CHECK(kFront >= 30);
    CHECK(pFront == 0);
    CHECK(thrownFront);
    CHECK(kRear == 0);
    CHECK(pRear > 50);
    (void)thrownRear;
}

TEST(a_falling_hero_is_reported) {
    World w(WorldConfig{});
    const EntityId hero = w.spawnUnit(0, {}, kEast, unitStats(UnitType::Hero));
    for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(i < 3 ? 3 : -3), m(i % 3 * 2 - 2), m(0)}, i < 3 ? kWest : kEast, unitStats(UnitType::Berserker));
    bool reported = false;
    for (int i = 0; i < 60 * kTicksPerSecond && !reported; ++i) {
        w.step({});
        for (const HeroDeath& d : w.heroDeaths()) {
            reported = d.hero == hero && d.owner == 0 && d.killer != kNoEntity;
            CHECK(!w.findUnit(hero)->alive());
        }
    }
    CHECK(reported);
}

TEST(combat_is_deterministic) {
    // Riders charge a line of pikes and infantry on rolling hills, archers shoot.
    const auto run = [] {
        WorldConfig cfg;
        cfg.seed = 99;
        cfg.terrain = std::make_shared<const Terrain>(Terrain::generate(3, 64, m(4), m(20)));
        World w(cfg);
        for (int i = 0; i < 6; ++i) {
            w.spawnUnit(0, {m(60), m(100 + i * 4), m(0)}, kEast, unitStats(UnitType::HeavyCavalry));
            w.spawnUnit(0, {m(50), m(100 + i * 4), m(0)}, kEast, unitStats(UnitType::Archers));
            w.spawnUnit(1, {m(110), m(100 + i * 4), m(0)}, kWest, unitStats(i % 2 ? UnitType::Pikemen : UnitType::Warrior));
            w.spawnUnit(1, {m(125), m(100 + i * 4), m(0)}, kWest, unitStats(UnitType::LightCavalry));
        }
        for (int i = 0; i < 40 * kTicksPerSecond; ++i) w.step({});
        return w.checksum();
    };
    const uint64_t a = run();
    CHECK(a == run());
    // Some broke and ran in that fight, and the same ones every time.
    std::printf("  combat checksum 0x%016llx\n", static_cast<unsigned long long>(a));
}

namespace {
// The harsher rule of fear (WorldConfig::stout off): what breaking, running and rallying are is tried with men who do break.
// In the game, where men hold, one shock such as this does not do it.
WorldConfig fearful() {
    WorldConfig c;
    c.stout = false;
    return c;
}

// A frail, shieldless hero standing 12 m from an archer who shoots only that
// far, his men 20 m behind him: an arrow soon kills him in front of them.
struct HeroFalls {
    World w;
    std::vector<EntityId> men;
    explicit HeroFalls(UnitType type, const WorldConfig& rules = fearful()) : w(rules) {
        UnitStats hero = unitStats(UnitType::Hero);
        hero.maxHp = 1;
        hero.aggroRange = Fixed::zero();
        hero.shield.blockChance = Fixed::zero();
        w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, hero);
        for (int i = 0; i < 8; ++i) men.push_back(w.spawnUnit(0, {m(-20 - i % 2 * 2), m(i - 4), m(0)}, kEast, unitStats(type)));
        UnitStats bow = unitStats(UnitType::Archers);
        bow.aggroRange = Fixed::zero();
        bow.ranged.autoRange = m(12);
        w.spawnUnit(1, {m(12), m(0), m(0)}, kWest, bow);
    }
    int routed() const {
        int n = 0;
        for (EntityId id : men) n += w.findUnit(id)->routed;
        return n;
    }
    // Steps until the hero falls; false if he never does.
    bool untilHeroFalls() {
        for (int i = 0; i < 30 * kTicksPerSecond; ++i) {
            w.step({});
            if (!w.heroDeaths().empty()) return true;
        }
        return false;
    }
};
}  // namespace

TEST(a_heros_death_breaks_nearby_green_troops) {
    HeroFalls s(UnitType::LightInfantry);
    CHECK(s.routed() == 0);
    CHECK(s.untilHeroFalls());
    CHECK(s.routed() == 8);
    // Broken, they still obey an order (and run only when they have none).
    const Command go{0, s.men[0], Command::Type::Move, {m(-80), m(0), m(0)}};
    s.w.step(std::span(&go, 1));
    CHECK(s.w.findUnit(s.men[0])->hasMoveTarget && s.w.findUnit(s.men[0])->routed);
    const illyria::sim::Vec3 from = s.w.findUnit(s.men[0])->pos;
    for (int t = 0; t < kTicksPerSecond; ++t) s.w.step({});
    CHECK(s.w.findUnit(s.men[0])->pos.x < from.x);  // toward the spot he was sent to (west)
}

TEST(undead_never_break) {
    HeroFalls s(UnitType::Undead);
    CHECK(s.untilHeroFalls());
    CHECK(s.routed() == 0);
    CHECK(s.w.findUnit(s.men[0])->morale == kMoraleFull);
}

TEST(men_hold_when_their_hero_falls) {
    HeroFalls s(UnitType::LightInfantry, WorldConfig{});  // (as every mode of the game is)
    CHECK(s.untilHeroFalls());
    CHECK(s.routed() == 0);
}

TEST(broken_troops_rally_when_safe_and_take_orders_again) {
    HeroFalls s(UnitType::LightInfantry);
    CHECK(s.untilHeroFalls());
    CHECK(s.routed() == 8);
    int ticks = 0;
    while (s.routed() > 0 && ticks < 40 * kTicksPerSecond) {
        s.w.step({});
        ++ticks;
    }
    std::printf("  rallied after %.1f s\n", static_cast<double>(ticks) / kTicksPerSecond);
    CHECK(s.routed() == 0);
    const Command go{0, s.men[0], Command::Type::Move, {m(-80), m(0), m(0)}};
    s.w.step(std::span(&go, 1));
    CHECK(s.w.findUnit(s.men[0])->hasMoveTarget);
}

TEST(broken_troops_flee_from_the_enemy) {
    // A green soldier sees his hero cut down by berserkers, and runs.
    World w(fearful());
    const EntityId man = w.spawnUnit(0, {}, kEast, unitStats(UnitType::LightInfantry));
    UnitStats frail = unitStats(UnitType::Hero);
    frail.maxHp = 1;
    const EntityId hero = w.spawnUnit(0, {m(2), m(0), m(0)}, kEast, frail);
    for (int i = 0; i < 3; ++i) w.spawnUnit(1, {m(18), m(i * 2 - 2), m(0)}, kWest, unitStats(UnitType::Berserker));
    bool broke = false;
    for (int i = 0; i < 10 * kTicksPerSecond && !broke; ++i) {
        w.step({});
        broke = w.findUnit(man)->routed;
    }
    CHECK(!w.findUnit(hero)->alive());
    CHECK(broke);
    const Fixed x0 = w.findUnit(man)->pos.x;
    for (int i = 0; i < kTicksPerSecond; ++i) w.step({});
    CHECK(!w.findUnit(man)->alive() || w.findUnit(man)->pos.x < x0 - Fixed::one());  // running west, away from them
}

namespace {
}  // namespace

TEST(men_a_giant_or_an_elephant_throws_are_winded_and_get_up_to_fight) {
    for (const UnitType beast : {UnitType::Giants, UnitType::Elephants}) {
        World w(WorldConfig{});
        UnitStats big = unitStats(beast);
        big.moraleShockPct = 0, big.maxHp = 3000;  // (they stand their ground)
        for (int i = 0; i < 4; ++i) w.spawnUnit(0, {m(12), m(5 * i - 8), m(0)}, kWest, big);
        UnitStats foot = unitStats(UnitType::HeavyInfantry);
        foot.moraleShockPct = 0, foot.maxHp = 600;  // (and men who live through it)
        std::vector<EntityId> men;
        for (int i = 0; i < 24; ++i) men.push_back(w.spawnUnit(1, {m(-(i / 8) * 2), m(2 * (i % 8) - 7), m(0)}, kEast, foot));
        int thrown = 0, rose = 0, fought = 0, longest = 0;
        std::vector<int> state(men.size()), lay(men.size());
        for (int t = 0; t < 60 * kTicksPerSecond; ++t) {
            w.step({});
            for (size_t i = 0; i < men.size(); ++i) {
                const Unit& u = *w.findUnit(men[i]);
                if (!u.alive()) { state[i] = 0; continue; }
                if (u.tumbling && state[i] != 1) fought += state[i] == 3, state[i] = 1, ++thrown;  // (thrown again on his way back: he was in it)
                if (u.down > 0) {
                    CHECK(!u.engaged);
                    lay[i] = state[i] == 2 ? lay[i] + 1 : 1, state[i] = 2;
                    longest = std::max(longest, lay[i]);
                } else if (state[i] == 2) state[i] = t < 50 * kTicksPerSecond ? 3 : 0, rose += state[i] == 3;  // (one who rises at the very end has no time to get back)
                bool close = u.engaged || (state[i] == 3 && !u.rallyBack);  // (or back at the place he was thrown from, the beast gone on)  // (elephants ride off to come again: a man who has gone up to one is back in it)
                for (int k = 0; k < 4; ++k) close = close || (w.units()[static_cast<size_t>(k)].pos - u.pos).flat().length() < m(6);
                if (state[i] == 3 && close) state[i] = 0, ++fought;
            }
        }
        std::printf("  %s: %d thrown alive, %d got up, %d of them back at the foe; down %.1f s at most\n", beast == UnitType::Giants ? "giants" : "elephants", thrown, rose, fought,
                    static_cast<double>(longest) / kTicksPerSecond);
        CHECK(thrown > 0);
        CHECK(rose > 0);
        CHECK(fought * 4 >= rose * 3);
        CHECK(longest <= 3 * kTicksPerSecond);
    }
}
