// A rider and his mount are two lives (engine/sim/src/world_mounts.cpp): the weapon says which of them it hurts, and when one of
// them is gone the other goes on.

#include <vector>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Vec3 at(int x, int y) { return {Fixed::fromInt(x), Fixed::fromInt(y), Fixed::zero()}; }

EntityId man(World& w, UnitType type, int owner, int x, int y, int facing = 1) {
    return w.spawnUnit(static_cast<PlayerId>(owner), at(x, y), {Fixed::fromInt(facing), Fixed::zero(), Fixed::zero()}, unitStats(type));
}

// Both stand where they are put, a stride apart, till the rider or his mount has been hurt.
Unit fought(UnitType type, UnitType rider = UnitType::LightCavalry) {
    World w{WorldConfig{}};
    const EntityId a = man(w, type, 0, 0, 0), b = man(w, rider, 1, 2, 0, -1);
    const UnitStats whole = unitStats(rider);
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) {
        w.step({});
        const Unit& u = *w.findUnit(b);
        if (u.hp < whole.maxHp || u.mountHp < whole.mountHp || !w.findUnit(a)->alive()) break;
    }
    return *w.findUnit(b);
}

void strike(World& w, EntityId id, int32_t amount, Blow::Takes takes, DamageType type = DamageType::Slash) {
    Blow b;
    b.type = type, b.dir = {Fixed::one(), Fixed::zero(), Fixed::zero()}, b.takes = takes;
    w.testBlow(id, amount, b);
    w.step({});
}

}  // namespace

TEST(a_sword_takes_the_horse_a_pike_either_and_a_giant_both) {
    const UnitStats whole = unitStats(UnitType::LightCavalry);
    CHECK(whole.mountHp > 0);
    const Unit sword = fought(UnitType::Warrior), pike = fought(UnitType::Pikemen), giant = fought(UnitType::Giants);
    CHECK(sword.mountHp < whole.mountHp && sword.hp == whole.maxHp);
    CHECK(!pike.alive() || (pike.hp < whole.maxHp) != (pike.mountHp < whole.mountHp));
    CHECK(giant.hp < whole.maxHp && giant.mountHp < whole.mountHp);
}

TEST(a_pike_braced_for_a_rider_misses_or_finds_the_horse_or_the_man) {
    // A rider on to one braced pike, four hundred times: what the first meeting comes to.
    for (const UnitType type : {UnitType::LightCavalry, UnitType::HeavyCavalry}) {
        const UnitStats whole = unitStats(type);
        int missed = 0, horse = 0, rider = 0, unhorsed = 0;
        for (uint64_t seed = 1; seed <= 400; ++seed) {
            WorldConfig cfg;
            cfg.seed = seed;
            World w(cfg);
            const EntityId p = man(w, UnitType::Pikemen, 0, 0, 0), r = man(w, type, 1, 40, 0, -1);
            w.setSquad(p, 1, FormationKind::Line);
            Command c{1, r, Command::Type::AttackUnit, {}};
            c.targetUnit = p;
            for (int t = 0; t < 20 * kTicksPerSecond; ++t) {
                w.step(t == 0 ? std::vector<Command>{c} : std::vector<Command>{});
                if (w.findUnit(p)->meleeCooldown > 0 || w.findUnit(r)->meleeCooldown > 0) break;
            }
            const Unit& u = *w.findUnit(r);
            if (u.hp < whole.maxHp) ++rider;
            else if (u.mountHp < whole.mountHp) ++horse;
            else ++missed;
            unhorsed += !u.alive() || u.mountHp == 0;
        }
        std::printf("  of 400 thrusts at %s: %d miss, %d find the horse, %d the rider; %d are out of the saddle\n", type == UnitType::LightCavalry ? "light horse" : "heavy horse", missed, horse, rider, unhorsed);
        CHECK(missed > 72 && missed < 130);
        CHECK(horse > 140 && horse < 225);
        CHECK(rider > 85 && rider < 160);
        CHECK(unhorsed > 130 && unhorsed < 220);
    }
}

TEST(an_arrow_takes_the_horse) {
    World w{WorldConfig{}};
    for (int k = 0; k < 6; ++k) man(w, UnitType::Archers, 0, 0, k * 2);
    const EntityId b = man(w, UnitType::LightCavalry, 1, 45, 5, -1);
    const UnitStats whole = unitStats(UnitType::LightCavalry);
    for (int t = 0; t < 20 * kTicksPerSecond && w.findUnit(b)->mountHp == whole.mountHp; ++t) {
        std::vector<Command> stay{Command{1, b, Command::Type::Stop, {}}};
        w.step(stay);
    }
    CHECK(w.findUnit(b)->mountHp < whole.mountHp);
    CHECK(w.findUnit(b)->hp == whole.maxHp);
}

TEST(a_rider_whose_horse_is_killed_gets_up_and_fights_on_foot) {
    World w{WorldConfig{}};
    const EntityId a = man(w, UnitType::HeavyCavalry, 0, 0, 0);
    const UnitStats whole = unitStats(UnitType::HeavyCavalry);
    strike(w, a, whole.mountHp + 5, Blow::Takes::Mount);
    CHECK(w.findUnit(a)->alive() && w.findUnit(a)->afoot);
    CHECK(w.findUnit(a)->offHisFeet());
    CHECK(!w.findUnit(a)->stats.mounted);
    CHECK(w.looseMounts().size() == 1 && w.looseMounts()[0].fallen);
    for (int t = 0; t < 8 * kTicksPerSecond; ++t) w.step({});
    CHECK(!w.findUnit(a)->offHisFeet());
    // He goes at a man's pace, and he fights.
    CHECK(w.findUnit(a)->stats.moveSpeed < whole.moveSpeed);
    CHECK(w.findUnit(a)->hp > whole.maxHp / 2);
    const EntityId foe = man(w, UnitType::LightInfantry, 1, static_cast<int>(w.findUnit(a)->pos.x.toDouble()) + 4, 0, -1);
    for (int t = 0; t < 15 * kTicksPerSecond && w.findUnit(foe)->hp == w.findUnit(foe)->stats.maxHp; ++t) w.step({});
    CHECK(w.findUnit(foe)->hp < w.findUnit(foe)->stats.maxHp);
}

TEST(a_horse_whose_rider_is_killed_runs_from_the_field) {
    World w{WorldConfig{}};
    const EntityId a = man(w, UnitType::LightCavalry, 0, 0, 0);
    man(w, UnitType::HeavyInfantry, 0, 6, 0);
    strike(w, a, 500, Blow::Takes::Rider);
    CHECK(!w.findUnit(a)->alive());
    CHECK(w.looseMounts().size() == 1 && !w.looseMounts()[0].fallen);
    for (int t = 0; t < 6 * kTicksPerSecond; ++t) w.step({});
    CHECK(w.looseMounts().size() == 1 && w.looseMounts()[0].pos.flat().length() > Fixed::fromInt(25));
    for (int t = 0; t < 30 * kTicksPerSecond; ++t) w.step({});
    CHECK(w.looseMounts().empty());
}

TEST(a_mount_hurt_is_kept_and_one_lost_is_never_given_back) {
    World w{WorldConfig{}};
    const EntityId a = man(w, UnitType::WolfRiders, 0, 0, 0);
    w.restoreMount(a, 7);
    CHECK(w.findUnit(a)->mountHp == 7 && !w.findUnit(a)->afoot);
    w.restoreMount(a, 0);
    CHECK(w.findUnit(a)->afoot && w.findUnit(a)->mountHp == 0);
    w.restoreMount(a, -1);
    CHECK(w.findUnit(a)->afoot && w.findUnit(a)->mountHp == 0 && !w.findUnit(a)->stats.mounted);
}
