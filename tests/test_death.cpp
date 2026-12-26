// The death matrix (engine/sim/src/world_death.cpp): how the killing blow
// decides the body left behind.
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

#include "illyria/sim/terrain.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest{-Fixed::one(), Fixed::zero(), Fixed::zero()};

struct Outcome {
    std::vector<DeathEvent> deaths;
    uint64_t checksum = 0;
    int count(DeathKind k) const {
        int n = 0;
        for (const DeathEvent& d : deaths) n += d.kind == k;
        return n;
    }
};

// Pairs (or groups) far enough apart to fight separately, run to the end.
Outcome run(World& w, int seconds, const std::vector<Command>& first = {}) {
    Outcome o;
    w.step(first);
    for (int i = 0; i < seconds * kTicksPerSecond; ++i) {
        w.step({});
        for (const DeathEvent& d : w.deathEvents()) o.deaths.push_back(d);
    }
    o.checksum = w.checksum();
    return o;
}

// Each of `a` against each foe in turn: blows land in whole numbers, so the
// overkill depends on the foe's health.
Outcome duels(UnitType a, std::vector<UnitType> foes, int pairs, int seconds, uint64_t seed = 1) {
    WorldConfig cfg;
    cfg.seed = seed;
    World w(cfg);
    for (int i = 0; i < pairs; ++i) {
        w.spawnUnit(0, {m(0), m(i * 120), m(0)}, kEast, unitStats(a));
        w.spawnUnit(1, {m(3), m(i * 120), m(0)}, kWest, unitStats(foes[static_cast<size_t>(i) % foes.size()]));
    }
    return run(w, seconds);
}

// What the matrix should have made of each death.
DeathKind expected(const DeathEvent& d, bool arrow) {
    if (d.type == static_cast<uint8_t>(UnitType::Catapult)) return d.cause == DamageType::Fire ? DeathKind::Charred : DeathKind::Fell;
    if (d.cause == DamageType::Fire) return DeathKind::Charred;
    if (d.cause == DamageType::Pierce && arrow) return DeathKind::Pierced;
    if (d.overkill >= kObliterateOverkill) return DeathKind::Gibbed;
    switch (d.cause) {
        case DamageType::Explosive: return d.overkill >= kGibOverkillBlast ? DeathKind::Gibbed : DeathKind::Fell;
        case DamageType::Slash: return d.overkill >= kSeverOverkillSlash ? DeathKind::Severed : DeathKind::Fell;
        case DamageType::Cleave: return d.overkill >= kSeverOverkillCleave ? DeathKind::Severed : DeathKind::Fell;
        default: return DeathKind::Fell;
    }
}

int mismatches(const Outcome& o, bool arrows) {
    int bad = 0;
    for (const DeathEvent& d : o.deaths)
        if (d.kind != expected(d, arrows)) {
            std::printf("  unexpected: %s by %s, overkill %d\n", deathKindName(d.kind), damageTypeName(d.cause), d.overkill);
            ++bad;
        }
    return bad;
}
}  // namespace

TEST(weapons_have_the_damage_types_of_their_kind) {
    CHECK(unitStats(UnitType::Warrior).melee.damageType == DamageType::Slash);
    CHECK(unitStats(UnitType::Berserker).melee.damageType == DamageType::Cleave);
    CHECK(unitStats(UnitType::Dwarves).melee.damageType == DamageType::Cleave);
    CHECK(unitStats(UnitType::Giants).melee.damageType == DamageType::Blunt);
    CHECK(unitStats(UnitType::Pikemen).melee.damageType == DamageType::Pierce);
    CHECK(unitStats(UnitType::Archers).ranged.damageType == DamageType::Pierce);
    CHECK(unitStats(UnitType::DwarfGrenadier).ranged.damageType == DamageType::Fire);  // the Molotov (its satchels blast)
    CHECK(unitStats(UnitType::Wizards).ranged.damageType == DamageType::Fire);
    CHECK(unitStats(UnitType::Catapult).ranged.damageType == DamageType::Blunt);
}

TEST(cuts_past_the_threshold_sever_a_limb_or_the_head) {
    // Heroes' swords and berserkers' great blades against light infantry.
    const std::vector<UnitType> foes = {UnitType::Archers, UnitType::Journeyman, UnitType::Pikemen, UnitType::LightInfantry,
                                        UnitType::Undead, UnitType::Warrior};
    const Outcome slash = duels(UnitType::Hero, foes, 18, 40);
    const Outcome cleave = duels(UnitType::Berserker, foes, 18, 40);
    std::printf("  slash: %zu deaths, %d severed; cleave: %zu deaths, %d severed\n", slash.deaths.size(),
                slash.count(DeathKind::Severed), cleave.deaths.size(), cleave.count(DeathKind::Severed));
    CHECK(slash.count(DeathKind::Severed) > 0);
    CHECK(slash.count(DeathKind::Fell) > 0);  // a blow just enough leaves him whole
    CHECK(cleave.count(DeathKind::Severed) > 0);
    CHECK(mismatches(slash, false) == 0);
    CHECK(mismatches(cleave, false) == 0);
    int heads = 0, limbs = 0;
    for (const Outcome* o : {&slash, &cleave})
        for (const DeathEvent& d : o->deaths) {
            if (d.kind != DeathKind::Severed) continue;
            const int32_t threshold = d.cause == DamageType::Cleave ? kSeverOverkillCleave : kSeverOverkillSlash;
            if (d.severed == RemainKind::Head) {
                ++heads;
                CHECK(d.overkill >= threshold * 2);
            } else {
                ++limbs;
                CHECK(d.severed == RemainKind::Arm || d.severed == RemainKind::Leg);
                CHECK(d.overkill < threshold * 2);
            }
        }
    CHECK(heads > 0 && limbs > 0);
}

TEST(arrows_leave_whole_bodies_with_the_arrow_pinned) {
    WorldConfig cfg;
    World w(cfg);
    for (int i = 0; i < 8; ++i) w.spawnUnit(0, {m(0), m(i * 2), m(0)}, kEast, unitStats(UnitType::Archers));
    // Beyond their own reach to charge, they stand and die.
    for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(50), m(i * 2), m(0)}, kWest, unitStats(UnitType::LightInfantry));
    const Outcome o = run(w, 60);
    std::printf("  %zu deaths, %d pierced\n", o.deaths.size(), o.count(DeathKind::Pierced));
    CHECK(o.count(DeathKind::Pierced) > 0);
    CHECK(mismatches(o, true) == 0);
    for (const Unit& u : w.units()) {
        if (u.alive() || u.death.kind != DeathKind::Pierced) continue;
        CHECK(u.death.arrowPinned);
        CHECK(!u.gibbed);
        // Shot from the west, the arrow points east, and he falls the way it flew.
        CHECK(u.death.arrowDir.x > Fixed::zero());
        CHECK(u.death.dir.x > Fixed::fromRatio(1, 2));
        CHECK(u.death.arrowHeight > Fixed::zero() && u.death.arrowHeight < u.stats.height);
    }
}

TEST(blasts_gib_past_the_threshold_and_throw_the_rest_whole) {
    int gibbed = 0, whole = 0;
    for (uint64_t seed = 1; seed <= 4; ++seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        // A satchel in their midst, its fuse burning.
        for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(i % 3), m(i / 3 * 2 - 1), m(0)}, kWest, unitStats(UnitType::Archers));
        w.placeSatchel(0, {m(1), m(0), m(0)}, unitStats(UnitType::DwarfGrenadier).satchels.charge, kTicksPerSecond);
        const Outcome o = run(w, 30);
        CHECK(mismatches(o, true) == 0);
        gibbed += o.count(DeathKind::Gibbed);
        whole += o.count(DeathKind::Fell);
        for (const Unit& u : w.units())
            if (!u.alive() && u.death.kind == DeathKind::Gibbed) CHECK(u.gibbed);
    }
    std::printf("  %d gibbed, %d thrown whole\n", gibbed, whole);
    CHECK(gibbed > 0);
}

TEST(massive_overkill_obliterates_whatever_the_weapon) {
    // A catapult's stone lands on a knot of healers: crushed to pieces.
    WorldConfig cfg;
    World w(cfg);
    w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Catapult));
    for (int i = 0; i < 9; ++i) w.spawnUnit(1, {m(60 + i % 3), m(i / 3), m(0)}, kWest, unitStats(UnitType::Archers));
    const Outcome o = run(w, 90);
    int crushed = 0;
    for (const DeathEvent& d : o.deaths) crushed += d.cause == DamageType::Blunt && d.kind == DeathKind::Gibbed;
    std::printf("  %zu dead, %d obliterated\n", o.deaths.size(), crushed);
    CHECK(crushed > 0);
    CHECK(mismatches(o, true) == 0);
}

TEST(the_death_matrix_is_deterministic) {
    const auto battle = [](uint64_t seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        const UnitType ours[] = {UnitType::Berserker, UnitType::Archers, UnitType::Wizards, UnitType::DwarfGrenadier, UnitType::Hero};
        for (int i = 0; i < 10; ++i) w.spawnUnit(0, {m(0), m(i * 3), m(0)}, kEast, unitStats(ours[i % 5]));
        for (int i = 0; i < 14; ++i) w.spawnUnit(1, {m(30), m(i * 2), m(0)}, kWest, unitStats(UnitType::LightInfantry));
        return run(w, 60);
    };
    const Outcome a = battle(5), b = battle(5);
    CHECK(a.checksum == b.checksum);
    CHECK(a.deaths.size() == b.deaths.size());
    std::map<DeathKind, int> kinds;
    for (size_t i = 0; i < a.deaths.size() && i < b.deaths.size(); ++i) {
        CHECK(a.deaths[i].unit == b.deaths[i].unit && a.deaths[i].kind == b.deaths[i].kind && a.deaths[i].overkill == b.deaths[i].overkill);
        ++kinds[a.deaths[i].kind];
    }
    std::printf("  %zu deaths:", a.deaths.size());
    for (const auto& [k, n] : kinds) std::printf(" %s %d", deathKindName(k), n);
    std::printf("\n");
    CHECK(kinds.size() >= 3);
    CHECK(battle(6).checksum != a.checksum);
}
