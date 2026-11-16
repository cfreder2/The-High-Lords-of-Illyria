// Bowmen hold for friends in the way (docs/GAME_DESIGN.md, "Friendly fire"; engine/sim/src/world_friends.cpp): a shot
// judged to strike one of his own is held 95 times in 100 and loosed anyway 5, by the world's dice. Held, he takes a clear
// mark in his reach, or waits, and after a few seconds steps aside or up to a spot from which a foe is clear. The player's
// orders are held the same way; engines, bottles, satchels and fireballs have their own rules (world_aoe.cpp).
#include <algorithm>
#include <cstdio>
#include <vector>

#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;

// A man who stands where he is put and does nothing (and lasts, and does not break and run).
UnitStats stander(UnitType type, int32_t hp = 5000) {
    UnitStats s = unitStats(type);
    s.moraleShockPct = 0;
    s.aggroRange = Fixed::zero();
    s.ranged = {};
    s.melee.damage = 0;
    s.shield.blockChance = Fixed::zero();
    s.satchels = {};
    s.maxHp = hp;
    return s;
}

WorldConfig config(uint64_t seed) {
    WorldConfig c;
    c.seed = seed;
    return c;
}

// A bowman of side `side` 40 m west of a foe at the origin; a friend of his `friendAt` (none when x is 1000); and a
// second foe at `otherAt` (none when x is 1000).
struct Scene {
    World w;
    EntityId bow = kNoEntity, foe = kNoEntity, mate = kNoEntity, other = kNoEntity;
    Scene(uint64_t seed, Vec3 friendAt, Vec3 otherAt = {m(1000), m(0), m(0)}, PlayerId side = 0) : w(config(seed)) {
        const PlayerId them = side == 0 ? 1 : 0;
        bow = w.spawnUnit(side, {m(-40), m(0), m(0)}, kEast, unitStats(UnitType::Archers));
        foe = w.spawnUnit(them, {m(0), m(0), m(0)}, kWest, stander(UnitType::HeavyInfantry));
        if (friendAt.x != m(1000)) mate = w.spawnUnit(side, friendAt, kEast, stander(UnitType::HeavyInfantry));
        if (otherAt.x != m(1000)) other = w.spawnUnit(them, otherAt, kWest, stander(UnitType::HeavyInfantry));
    }
};

// What came of `secs` seconds: arrows loosed, and those that struck the friend, the foe and the other foe.
struct Count {
    int loosed = 0, onFriend = 0, onFoe = 0, onOther = 0, held = 0, heldOrdered = 0;
    int atOther = 0;  // loosed toward the other foe (more than ten degrees off the line to the first)
};
Count run(Scene& s, int secs, const Command* order = nullptr) {
    Count c;
    if (order != nullptr) s.w.step(std::span(order, 1));
    std::vector<EntityId> seen;
    for (int i = 0; i < secs * kTicksPerSecond; ++i) {
        s.w.step({});
        for (const Projectile& p : s.w.projectiles())
            if (p.kind == ProjectileKind::Arrow && p.shooter == s.bow && std::find(seen.begin(), seen.end(), p.id) == seen.end()) {
                seen.push_back(p.id), ++c.loosed;
                c.atOther += abs(p.vel.y) * 6 > abs(p.vel.x);
            }
        for (const ImpactEvent& e : s.w.impacts()) {
            if (e.kind != ImpactEvent::Kind::Hit && e.kind != ImpactEvent::Kind::Blocked) continue;
            c.onFriend += e.hitUnit == s.mate && s.mate != kNoEntity;
            c.onFoe += e.hitUnit == s.foe;
            c.onOther += e.hitUnit == s.other && s.other != kNoEntity;
        }
        for (const TacticEvent& e : s.w.tactics())
            if (e.kind == TacticEvent::Kind::HeldFire && e.unit == s.bow) ++c.held, c.heldOrdered += e.detail == 1;
    }
    return c;
}

const Vec3 kNone{m(1000), m(0), m(0)};
const Vec3 kLocked{r(-12, 10), m(0), m(0)};  // a friend at the foe's shoulder, hand to hand with him

}  // namespace

TEST(the_footprint_is_the_spread_the_sim_draws_and_the_arrow_s_low_flight) {
    // The circle about the mark a recruit's arrow falls within, by range (World::shotSpread: 6 m at 100 m), and which
    // friends a shot at a man standing 40 m off (aimed at his chest) would put in it.
    Scene s(1, kNone);
    const Unit& bow = *s.w.findUnit(s.bow);
    std::printf("  the spread's radius about the mark: 20 m %.2f, 40 m %.2f, 55 m %.2f, 70 m %.2f (metres)\n", s.w.shotSpread(bow, m(20), {}).toDouble(),
                s.w.shotSpread(bow, m(40), {}).toDouble(), s.w.shotSpread(bow, m(55), {}).toDouble(), s.w.shotSpread(bow, m(70), {}).toDouble());
    CHECK(s.w.shotSpread(bow, m(40), {}) == r(24, 10));
    const Vec3 chest{m(0), m(0), unitStats(UnitType::HeavyInfantry).height * 3 / 5};
    const auto judged = [&](Vec3 at) {
        Scene t(1, at);
        const Unit& b = *t.w.findUnit(t.bow);
        return t.w.friendsInShot(b, b.pos, chest, false, {}, t.foe);
    };
    struct Case {
        const char* what;
        Vec3 at;
        bool in;
    };
    const Case cases[] = {
        {"at the foe's shoulder (1.2 m short)", kLocked, true},
        {"beside the foe, 2 m to his side", {m(0), m(2), m(0)}, true},
        {"6 m beyond the foe on the line", {m(6), m(0), m(0)}, true},
        {"3 m short of the foe on the line", {m(-3), m(0), m(0)}, true},
        {"6 m in front of the bowman (shot over)", {m(-34), m(0), m(0)}, false},
        {"20 m short of the foe on the line (shot over)", {m(-20), m(0), m(0)}, false},
        {"5 m to the foe's side", {m(0), m(5), m(0)}, false},
        {"beside the bowman", {m(-40), m(2), m(0)}, false},
        {"behind the bowman", {m(-43), m(0), m(0)}, false},
    };
    for (const Case& c : cases) {
        const bool in = judged(c.at);
        std::printf("  a friend %s: %s\n", c.what, in ? "in the way" : "clear");
        CHECK(in == c.in);
    }
}

TEST(a_bowman_behind_a_friend_locked_with_his_foe_holds_95_in_100) {
    // Four hundred worlds, each the first shot the bowman draws: loosed anyway in about 5 of 100.
    int loosed = 0;
    constexpr int kWorlds = 400;
    for (uint64_t seed = 1; seed <= kWorlds; ++seed) {
        Scene s(seed, kLocked);
        for (int i = 0; i < 4 * kTicksPerSecond; ++i) {
            s.w.step({});
            const Unit& b = *s.w.findUnit(s.bow);
            if (!s.w.projectiles().empty()) {
                ++loosed;
                break;
            }
            if (b.heldShot > 0) break;
        }
    }
    std::printf("  first shots loosed anyway: %d of %d\n", loosed, kWorlds);
    CHECK(loosed >= 8 && loosed <= 36);  // (5% of 400 is 20)
}

TEST(a_held_bowman_looses_the_five_in_a_hundred_when_no_other_mark_exists) {
    // Twenty worlds of two minutes: with nobody in the way he looses every reload; behind the friend, a twentieth as often.
    Count clear, held;
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        Scene a(seed, kNone), b(seed, kLocked);
        const Count ca = run(a, 120), cb = run(b, 120);
        clear.loosed += ca.loosed, clear.onFoe += ca.onFoe;
        held.loosed += cb.loosed, held.onFriend += cb.onFriend, held.onFoe += cb.onFoe;
    }
    std::printf("  nobody in the way: %d loosed, %d struck the foe | the friend at the foe's shoulder: %d loosed, %d struck him, %d the foe\n", clear.loosed,
                clear.onFoe, held.loosed, held.onFriend, held.onFoe);
    CHECK(clear.loosed >= 20 * 25);
    CHECK(held.loosed > 0);  // (5 in 100: not never)
    CHECK(held.loosed * 100 <= clear.loosed * 12 && held.loosed * 100 >= clear.loosed * 1);
}

TEST(a_held_bowman_shoots_the_clear_foe_beside_them_instead) {
    // A second foe 14 m to the side of the first, nobody near him: the held shot goes to him, at once and every reload.
    Count c;
    for (uint64_t seed = 1; seed <= 10; ++seed) {
        Scene s(seed, kLocked, {m(0), m(14), m(0)});
        const Count one = run(s, 40);
        c.loosed += one.loosed, c.onFriend += one.onFriend, c.onFoe += one.onFoe, c.onOther += one.onOther, c.held += one.held, c.atOther += one.atOther;
    }
    std::printf("  %d loosed, %d of them at the clear foe: %d struck the friend, %d his foe, %d the clear foe (held %d times)\n", c.loosed, c.atOther, c.onFriend,
                c.onFoe, c.onOther, c.held);
    CHECK(c.loosed >= 10 * 8);
    CHECK(c.atOther * 100 >= c.loosed * 85);
    CHECK(c.onOther > 0 && c.onFriend * 20 <= c.loosed);
}

TEST(a_bowman_held_a_while_with_no_clear_mark_steps_up_to_one) {
    // The only clear foe is 58 m off, beyond the 55 m he takes a mark at of himself: held 3 s, he steps up 3 or 4 m and
    // looses at him. Never within 10 m of a foe.
    int stepped = 0, shotOther = 0;
    Fixed nearest = m(1000);
    for (uint64_t seed = 1; seed <= 10; ++seed) {
        Scene s(seed, kLocked, {m(-4), m(42), m(0)});
        const Vec3 start = s.w.findUnit(s.bow)->pos;
        const Count c = run(s, 20);
        const Unit& b = *s.w.findUnit(s.bow);
        stepped += (b.pos - start).flat().length() > m(2);
        shotOther += c.atOther > 0;
        for (const EntityId f : {s.foe, s.other}) nearest = min(nearest, (s.w.findUnit(f)->pos - b.pos).flat().length());
        if (seed == 1) std::printf("  seed 1: moved %.1f m, %d loosed, %d at the far foe, %d struck him\n", (b.pos - start).flat().length().toDouble(), c.loosed, c.atOther, c.onOther);
    }
    std::printf("  stepped up in %d of 10 worlds; loosed at the far foe in %d; nearest a foe he came %.1f m\n", stepped, shotOther, nearest.toDouble());
    CHECK(stepped >= 8);
    CHECK(shotOther >= 8);
    CHECK(nearest >= m(10));
}

TEST(the_players_attack_order_is_held_for_friends_in_the_way) {
    // Ordered at the foe himself, or at the ground he stands on: each shot is judged as his own are. He holds, he says so
    // (HeldFire, told as ordered), and he does not walk in to the melee.
    Count atMan, atGround, free;
    Fixed closest = m(1000);
    for (uint64_t seed = 1; seed <= 12; ++seed) {
        Scene a(seed, kLocked), b(seed, kLocked), c(seed, kNone);
        Command man{0, a.bow, Command::Type::AttackUnit, {}};
        man.targetUnit = a.foe;
        const Command ground{0, b.bow, Command::Type::AttackGround, {m(0), m(0), m(0)}};
        Command clear{0, c.bow, Command::Type::AttackUnit, {}};
        clear.targetUnit = c.foe;
        const Count ca = run(a, 60, &man), cb = run(b, 60, &ground), cc = run(c, 60, &clear);
        atMan.loosed += ca.loosed, atMan.onFriend += ca.onFriend, atMan.heldOrdered += ca.heldOrdered;
        atGround.loosed += cb.loosed, atGround.onFriend += cb.onFriend, atGround.heldOrdered += cb.heldOrdered;
        free.loosed += cc.loosed;
        closest = min(closest, (a.w.findUnit(a.bow)->pos - a.w.findUnit(a.foe)->pos).flat().length());
    }
    std::printf("  ordered at the man: %d loosed (%d on the friend), told %d times | at the ground: %d loosed (%d on the friend), told %d | nobody in the way: %d loosed; "
                "nearest the melee %.1f m\n",
                atMan.loosed, atMan.onFriend, atMan.heldOrdered, atGround.loosed, atGround.onFriend, atGround.heldOrdered, free.loosed, closest.toDouble());
    CHECK(free.loosed >= 12 * 12);
    CHECK(atMan.loosed * 100 <= free.loosed * 15);
    CHECK(atGround.loosed * 100 <= free.loosed * 15);
    CHECK(atMan.heldOrdered >= 12 && atGround.heldOrdered >= 12);
    CHECK(closest >= m(30));
}

TEST(the_computers_bowmen_hold_as_the_players_do) {
    // One rule for every side: the same scene with the bowman the second side's (the computer's in a battle).
    Count mine, theirs;
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        Scene a(seed, kLocked, kNone, 0), b(seed, kLocked, kNone, 1);
        const Count ca = run(a, 120), cb = run(b, 120);
        mine.loosed += ca.loosed, mine.held += ca.held;
        theirs.loosed += cb.loosed, theirs.held += cb.held;
    }
    std::printf("  the first side's bowman: %d loosed, held %d times | the second's: %d loosed, held %d times\n", mine.loosed, mine.held, theirs.loosed, theirs.held);
    CHECK(theirs.held >= 20 && mine.held >= 20);
    CHECK(theirs.loosed * 100 <= 20 * 30 * 12);  // (a twentieth of his 30 shots in two minutes, give or take)
}

TEST(engines_bottles_and_fireballs_keep_their_own_rules) {
    CHECK(World::holdsForFriends(Unit{0, 0, unitStats(UnitType::Archers)}));
    for (const UnitType t : {UnitType::Catapult, UnitType::Wizards, UnitType::DwarfGrenadier, UnitType::LightCavalry, UnitType::HeavyInfantry})
        CHECK(!World::holdsForFriends(Unit{0, 0, unitStats(t)}));
}
