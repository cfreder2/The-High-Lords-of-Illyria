// Satchel charges and Molotovs (engine/sim/src/world_satchels.cpp): laid
// satchels wait for a spark and chain, a Molotov's fire is one, a grenadier
// killed by fire or a blast goes up with all he carries, and left to himself
// he lays them in the enemy's path. The trap as an order (lay a line, Detonate),
// the stores (nothing that bursts is carried without end, and a man is thrifty
// with his), and water (oil and powder are dead in it, a fireball is steam).
#include <cstdio>
#include <memory>
#include <vector>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "illyria/sim/region.h"

#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;

const Explosive& charge() {
    static const Explosive c = unitStats(UnitType::DwarfGrenadier).satchels.charge;
    return c;
}

// A man who stands where he is put and does nothing.
UnitStats dummy(UnitType type) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.ranged = {};
    s.melee.damage = 0;
    s.shield.blockChance = Fixed::zero();
    s.satchels = {};
    return s;
}

int count(const World& w, ImpactEvent::Kind kind) {
    int n = 0;
    for (const ImpactEvent& e : w.impacts()) n += e.kind == kind;
    return n;
}

int laidSatchels(const World& w) {
    int n = 0;
    for (const Projectile& p : w.projectiles()) n += p.kind == ProjectileKind::Bomb && p.fuse == 0;
    return n;
}

}  // namespace

TEST(laid_satchels_wait_for_a_spark_and_chain) {
    World w(WorldConfig{});
    // Three in a row, each within the next one's blast; a fourth well apart.
    for (int x : {0, 3, 6}) w.placeSatchel(0, {m(x), m(0), m(0)}, charge());
    w.placeSatchel(0, {m(20), m(0), m(0)}, charge());
    int explosions = 0;
    for (int i = 0; i < 20 * kTicksPerSecond; ++i) {
        w.step({});
        explosions += count(w, ImpactEvent::Kind::Explosion);
    }
    CHECK(explosions == 0 && laidSatchels(w) == 4);  // never by themselves

    // One set off beside the row: the row goes, one after another; the fourth lies on.
    w.placeSatchel(0, {m(-3), m(0), m(0)}, charge(), kTicksPerSecond);
    int first = -1, last = -1;
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) {
        w.step({});
        const int n = count(w, ImpactEvent::Kind::Explosion);
        if (n > 0 && first < 0) first = i;
        if (n > 0) last = i;
        explosions += n;
    }
    std::printf("  %d blasts over %.2f s; %d left lying\n", explosions, (last - first) / static_cast<double>(kTicksPerSecond), laidSatchels(w));
    CHECK(explosions >= 3 && explosions <= 4);  // (four, or two that were thrown together go as one)
    CHECK(last > first);  // a chain, not one blast
    CHECK(laidSatchels(w) == 1);
}

TEST(a_molotov_burst_sets_off_a_satchel_it_reaches) {
    World w(WorldConfig{});
    const EntityId dwarf = w.spawnUnit(0, {m(-14), m(0), m(0)}, kEast, unitStats(UnitType::DwarfGrenadier));
    w.placeSatchel(1, {m(0), m(0), m(0)}, charge());
    const Command fire{0, dwarf, Command::Type::AttackGround, {m(0), m(0), m(0)}};
    w.step(std::span(&fire, 1));
    int burstAt = -1, blastAt = -1;
    bool fiery = false;
    Vec3 blast;
    for (int i = 0; i < 4 * kTicksPerSecond && blastAt < 0; ++i) {
        w.step({});
        for (const ImpactEvent& e : w.impacts()) {
            if (e.kind == ImpactEvent::Kind::Burst && burstAt < 0) {
                burstAt = i;
                fiery = e.cause == DamageType::Fire;
            }
            if (e.kind == ImpactEvent::Kind::Explosion && blastAt < 0) {
                blastAt = i;
                blast = e.pos;
            }
        }
    }
    std::printf("  the bottle burst at %.2f s, the satchel went %.2f s later\n", burstAt / static_cast<double>(kTicksPerSecond),
                (blastAt - burstAt) / static_cast<double>(kTicksPerSecond));
    CHECK(burstAt >= 0 && fiery);
    CHECK(blastAt > burstAt);
    CHECK((blast - Vec3{}).flat().length() < m(3));
    CHECK(laidSatchels(w) == 0);
}

TEST(a_grenadier_killed_by_a_blast_goes_up_with_all_his_satchels) {
    const auto run = [](bool byBlast, Fixed& biggest, int& spilled, int32_t& bystanderHurt) {
        World w(WorldConfig{});
        UnitStats dwarf = unitStats(UnitType::DwarfGrenadier);
        dwarf.maxHp = 1;
        const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, dwarf);
        // Friends standing 6 m off: beyond one satchel's blast, inside five's.
        std::vector<EntityId> near;
        for (int k = 0; k < 4; ++k)
            near.push_back(w.spawnUnit(0, {m(k == 0 ? 6 : k == 1 ? -6 : 0), m(k == 2 ? 6 : k == 3 ? -6 : 0), m(0)}, kEast, dummy(UnitType::HeavyInfantry)));
        if (byBlast) {
            w.placeSatchel(1, {m(1), m(0), m(0)}, charge(), 5);  // a burning satchel at his feet
        } else {
            w.launchPart(RemainKind::Head, 1, {m(-4), m(0), Fixed::one()}, {m(14), m(0), Fixed::one()});  // a blow, not a blast
        }
        biggest = Fixed::zero();
        for (int i = 0; i < 3 * kTicksPerSecond; ++i) {
            w.step({});
            for (const ImpactEvent& e : w.impacts())
                if (e.kind == ImpactEvent::Kind::Explosion) biggest = max(biggest, e.radius);
        }
        CHECK(!w.findUnit(g)->alive());
        CHECK(w.findUnit(g)->satchels == 0);
        spilled = laidSatchels(w);
        bystanderHurt = 0;
        for (EntityId id : near) bystanderHurt += w.findUnit(id)->stats.maxHp - w.findUnit(id)->hp;
    };
    Fixed blastBig, blowBig;
    int blastSpilled = 0, blowSpilled = 0;
    int32_t blastHurt = 0, blowHurt = 0;
    run(true, blastBig, blastSpilled, blastHurt);
    run(false, blowBig, blowSpilled, blowHurt);
    const int n = unitStats(UnitType::DwarfGrenadier).satchels.count;
    std::printf("  blown up: a %.1f m blast, %d hp off the men 6 m away; struck down: %d satchels spilled, no blast (%.1f m)\n",
                blastBig.toDouble(), blastHurt, blowSpilled, blowBig.toDouble());
    CHECK(blastBig == charge().radius * (3 + n) / 4);
    CHECK(blastHurt > 0 && blastSpilled == 0);
    CHECK(blowBig == Fixed::zero() && blowSpilled == n && blowHurt == 0);
}

TEST(a_heap_of_spilled_satchels_goes_up_as_one_and_strays_fly_off) {
    // A dead dwarf's satchels lie in a ring about him, and something sets one off: one great blast, not five small ones; and
    // over many such heaps some satchels are flung clear, to burst well away from it.
    int strays = 0;
    Fixed farthest, biggest;
    for (uint64_t seed = 1; seed <= 24; ++seed) {
        WorldConfig c;
        c.seed = seed;
        World w(c);
        const Vec3 ring[] = {{Fixed::fromRatio(3, 5), {}, {}}, {-Fixed::fromRatio(3, 5), {}, {}}, {{}, Fixed::fromRatio(3, 5), {}}, {{}, -Fixed::fromRatio(3, 5), {}}};
        for (const Vec3& at : ring) w.placeSatchel(0, at, charge());
        w.placeSatchel(0, {}, charge(), 5);
        int blasts = 0;
        for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
            w.step({});
            for (const ImpactEvent& e : w.impacts()) {
                if (e.kind != ImpactEvent::Kind::Explosion) continue;
                ++blasts;
                biggest = max(biggest, e.radius);
                const Fixed off = e.pos.flat().length();
                strays += off > m(6);
                farthest = max(farthest, off);
            }
        }
        CHECK(blasts >= 1 && blasts <= 5 && laidSatchels(w) == 0);
    }
    std::printf("  24 heaps of five: the greatest blast %.1f m, %d flung clear, the farthest %.1f m off\n", biggest.toDouble(), strays, farthest.toDouble());
    CHECK(biggest == charge().radius * 8 / 4);
    CHECK(strays >= 6 && strays <= 48);
    CHECK(farthest > m(8) && farthest < m(40));
}

TEST(grenadiers_lay_satchels_in_the_enemys_path) {
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::DwarfGrenadier));
    std::vector<EntityId> foes;
    for (int i = 0; i < 6; ++i) foes.push_back(w.spawnUnit(1, {m(40 + (i / 3) * 2), m((i % 3) * 2 - 2), m(0)}, kWest, unitStats(UnitType::LightInfantry)));
    std::vector<Command> march;
    for (EntityId id : foes) march.push_back({1, id, Command::Type::Move, {m(-30), m(0), m(0)}});
    w.step(march);
    int laidMost = 0, explosions = 0, bursts = 0;
    for (int i = 0; i < 25 * kTicksPerSecond; ++i) {
        w.step({});
        laidMost = std::max(laidMost, laidSatchels(w));
        explosions += count(w, ImpactEvent::Kind::Explosion);
        bursts += count(w, ImpactEvent::Kind::Burst);
    }
    int dead = 0;
    for (EntityId id : foes) dead += !w.findUnit(id)->alive();
    std::printf("  %d satchel(s) laid, %d left to carry; %d Molotov bursts, %d blasts; %d of 6 dead\n",
                unitStats(UnitType::DwarfGrenadier).satchels.count - w.findUnit(g)->satchels, w.findUnit(g)->satchels, bursts, explosions, dead);
    CHECK(laidMost >= 1);
    CHECK(w.findUnit(g)->satchels < unitStats(UnitType::DwarfGrenadier).satchels.count);
    CHECK(explosions >= 1);  // set off under them by his own fire
}

// --- The trap as the player's play, the stores, and water --------------------

namespace {

Command order(EntityId unit, Command::Type type, const Vec3& at, bool queue = false) {
    Command c{0, unit, type, at};
    c.queue = queue;
    return c;
}

int alive(const World& w, const std::vector<EntityId>& ids) {
    int n = 0;
    for (EntityId id : ids) n += w.findUnit(id)->alive();
    return n;
}

// A dwarf who does only what he is told.
UnitStats sapper() {
    UnitStats s = unitStats(UnitType::DwarfGrenadier);
    s.aggroRange = Fixed::zero();
    return s;
}

// A foe who stands where he is put whatever is done to him.
UnitStats post(int32_t hp = 5000) {
    UnitStats s = dummy(UnitType::HeavyInfantry);
    s.maxHp = hp;
    s.moraleShockPct = 0;
    return s;
}

std::shared_ptr<const Region> fordRegion() {
    static const auto region = std::make_shared<const Region>(Region::generateIllyria(20261027));
    return region;
}
// The middle of the ford (water), and the bank west of it: 3 m back from the last place where water stands (World::douses).
void fordPlaces(Vec3& water, Vec3& bank) {
    WorldConfig cfg;
    cfg.region = fordRegion();
    const World w(cfg);
    water = fordRegion()->ford();
    Fixed x = water.x;
    while (w.douses({x, water.y, m(0)}) || w.douses({x - m(1), water.y, m(0)}) || w.douses({x - m(2), water.y, m(0)})) x -= Fixed::one();
    bank = {x - m(3), water.y, m(0)};
}

}  // namespace

TEST(explosives_are_carried_in_counts_and_none_is_made_in_battle) {
    // What each carries: the unit sheet's numbers, pinned here as the rule (no thrower without a count).
    // (A dwarf is one of a pair: the pair carries six bottles and six satchels.)
    CHECK(unitStats(UnitType::DwarfGrenadier).ranged.ammo == 3 && unitStats(UnitType::DwarfGrenadier).satchels.count == 3);
    CHECK(unitStats(UnitType::Wizards).ranged.ammo == 4);
    CHECK(unitStats(UnitType::Dragons).ranged.ammo == 6);
    CHECK(unitStats(UnitType::Catapult).ranged.ammo == 4);  // four an engine: eight a train
    for (int t = 0; t < static_cast<int>(UnitType::Count); ++t) {
        const UnitStats s = unitStats(static_cast<UnitType>(t));
        if (s.ranged.muzzleSpeed > Fixed::zero() && s.ranged.explosive.radius > Fixed::zero()) CHECK(s.ranged.ammo > 0);
    }
    // A wizard ordered to burn a patch of ground throws four fireballs, and then no more for as long as he stands.
    World w(WorldConfig{});
    const EntityId wizard = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Wizards));
    const Command burn = order(wizard, Command::Type::AttackGround, {m(30), m(0), m(0)});
    w.step(std::span(&burn, 1));
    int blasts = 0;
    for (int i = 0; i < 90 * kTicksPerSecond; ++i) {
        w.step({});
        blasts += count(w, ImpactEvent::Kind::Explosion);
    }
    std::printf("  a wizard's store: %d fireballs thrown in 90 s, %d left\n", blasts, w.findUnit(wizard)->ammo);
    CHECK(blasts == 4 && w.findUnit(wizard)->ammo == 0);
    CHECK(!World::armed(*w.findUnit(wizard)));
}

TEST(hold_fire_keeps_bottles_and_charges_for_orders) {
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, sapper());
    Command hold = order(g, Command::Type::HoldFire, {});
    hold.hold = true;
    w.step(std::span(&hold, 1));
    for (int k = 0; k < 4; ++k) w.spawnUnit(1, {m(13 + k % 2), m(k / 2), m(0)}, kWest, dummy(UnitType::HeavyInfantry));
    for (int i = 0; i < 15 * kTicksPerSecond; ++i) w.step({});
    const UnitStats s = unitStats(UnitType::DwarfGrenadier);
    CHECK(w.findUnit(g)->ammo == s.ranged.ammo && w.findUnit(g)->satchels == s.satchels.count);
    // An order is still obeyed.
    const Command fire = order(g, Command::Type::Detonate, {m(13), m(0), m(0)});
    w.step(std::span(&fire, 1));
    for (int i = 0; i < 3 * kTicksPerSecond; ++i) w.step({});
    CHECK(w.findUnit(g)->ammo == s.ranged.ammo - 1);
}

TEST(a_queue_of_lay_orders_makes_a_line_and_he_moves_on) {
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, sapper());
    std::vector<Command> orders;
    for (int k = 0; k < 3; ++k) orders.push_back(order(g, Command::Type::LaySatchel, {m(20), m(k * 4 - 4), m(0)}, k > 0));
    orders.push_back(order(g, Command::Type::Move, {m(0), m(0), m(0)}, true));
    w.step(orders);
    for (int i = 0; i < 60 * kTicksPerSecond; ++i) w.step({});
    int inLine = 0;
    for (const Projectile& p : w.projectiles())
        if (p.kind == ProjectileKind::Bomb)
            for (int k = 0; k < 3; ++k) inLine += (p.pos - Vec3{m(20), m(k * 4 - 4), m(0)}).flat().length() < m(2);
    const Unit& u = *w.findUnit(g);
    std::printf("  %d of 3 laid in the line, %d carried; he stands %.1f m from the nearest\n", inLine, u.satchels, (u.pos - Vec3{m(20), m(0), m(0)}).flat().length().toDouble());
    CHECK(inLine == 3 && laidSatchels(w) == 3);
    CHECK(u.satchels == unitStats(UnitType::DwarfGrenadier).satchels.count - 3);
    CHECK((u.pos - Vec3{}).flat().length() < m(2));  // gone on to his next order, not standing on his own trap
}

TEST(detonate_fires_at_once_with_a_friend_in_the_blast_and_the_line_goes_in_sequence) {
    // Three satchels 4 m apart with foes among them and one of his own men standing in the blast: left to himself the
    // dwarf waits on his friend (tests/test_friendly_fire.cpp: 5 s); ordered, he throws at once, and the friend pays.
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, sapper());
    for (int k = 0; k < 3; ++k) w.placeSatchel(0, {m(14), m(k * 4 - 4), m(0)}, charge());
    std::vector<EntityId> foes;
    for (int k = 0; k < 6; ++k) foes.push_back(w.spawnUnit(1, {m(15 + k % 2), m((k / 2) * 4 - 4), m(0)}, kWest, dummy(UnitType::LightInfantry)));
    const EntityId friendly = w.spawnUnit(0, {m(12), m(1), m(0)}, kEast, dummy(UnitType::LightInfantry));
    const Command fire = order(g, Command::Type::Detonate, {m(15), m(1), m(0)});  // (beside the middle one: it is taken)
    w.step(std::span(&fire, 1));
    int first = -1, last = -1, blasts = 0;
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) {
        w.step({});
        const int n = count(w, ImpactEvent::Kind::Explosion);
        if (n > 0 && first < 0) first = i;
        if (n > 0) last = i;
        blasts += n;
    }
    std::printf("  ordered: first blast at %.2f s, the line over %.2f s, %d blasts; %d of 6 foes down, the friend %s\n", first / 30.0,
                (last - first) / 30.0, blasts, 6 - alive(w, foes), w.findUnit(friendly)->alive() ? "lives" : "dead");
    // (was < 3 s, with the first blast at 2.77 s. The bottle bursts at 2.6 to 2.7 s and the charge goes as its fire reaches
    // it, 0.2 to 0.4 s after by where the bottle fell: 2.77 to 3.07 s over eight worlds. The tactics lab moved the dice.)
    CHECK(first >= 0 && first < 4 * kTicksPerSecond);  // no five-second wait
    CHECK(blasts == 3 && last > first);                // a ripple, not one bang
    CHECK(alive(w, foes) <= 1);
    CHECK(!w.findUnit(friendly)->alive());             // friendly fire is real
    CHECK(w.findUnit(g)->ammo == unitStats(UnitType::DwarfGrenadier).ranged.ammo - 1);  // one bottle for the whole line
    CHECK(!w.findUnit(g)->hasAttackTarget);            // one shot, and the order is done
}

TEST(water_puts_out_molotovs_and_satchels_and_turns_a_fireball_to_steam) {
    Vec3 water, bank;
    fordPlaces(water, bank);
    WorldConfig cfg;
    cfg.region = fordRegion();
    // A Molotov thrown into the ford: doused, no burst; the men standing there unhurt.
    {
        World w(cfg);
        const EntityId g = w.spawnUnit(0, bank, kEast, sapper());
        const EntityId foe = w.spawnUnit(1, water, kWest, dummy(UnitType::LightInfantry));
        CHECK(w.douses(water) && !w.douses(bank));
        const Command fire = order(g, Command::Type::Detonate, water);
        w.step(std::span(&fire, 1));
        int doused = 0, bursts = 0;
        for (int i = 0; i < 4 * kTicksPerSecond; ++i) {
            w.step({});
            doused += count(w, ImpactEvent::Kind::Doused);
            bursts += count(w, ImpactEvent::Kind::Burst);
        }
        CHECK(doused == 1 && bursts == 0);
        CHECK(w.findUnit(foe)->hp == w.findUnit(foe)->stats.maxHp);
    }
    // A satchel is not laid in water (the order is refused), and one lying there is dead: a blast beside it does not set it off.
    {
        World w(cfg);
        const EntityId g = w.spawnUnit(0, bank, kEast, sapper());
        const Command lay = order(g, Command::Type::LaySatchel, water);
        w.step(std::span(&lay, 1));
        for (int i = 0; i < 20 * kTicksPerSecond; ++i) w.step({});
        CHECK(laidSatchels(w) == 0 && w.findUnit(g)->satchels == unitStats(UnitType::DwarfGrenadier).satchels.count);
        CHECK(!w.wading(*w.findUnit(g)));
    }
    {
        World w(cfg);
        Vec3 wetSpot = bank + Vec3{m(3), m(0), m(0)};
        while (!w.douses(wetSpot)) wetSpot.x += Fixed::fromRatio(1, 2);
        wetSpot.x += Fixed::fromRatio(1, 2);
        CHECK(w.douses(wetSpot) && (wetSpot - bank).flat().length() < m(8));
        w.placeSatchel(0, wetSpot, charge());                           // one that ended up in the water
        w.placeSatchel(0, wetSpot - Vec3{m(3), m(0), m(0)}, charge(), 5);  // and one burning on the bank, 3 m from it
        CHECK(!w.douses(wetSpot - Vec3{m(3), m(0), m(0)}));
        int blasts = 0;
        for (int i = 0; i < 5 * kTicksPerSecond; ++i) {
            w.step({});
            blasts += count(w, ImpactEvent::Kind::Explosion);
        }
        CHECK(blasts == 1 && laidSatchels(w) == 1);
    }
    // A fireball on a man standing in the ford: steam, a third as wide and a third as hard.
    {
        const auto hurt = [&](const Vec3& at, int& steam) {
            World w(cfg);
            const EntityId wizard = w.spawnUnit(0, at - Vec3{m(25), m(0), m(0)}, kEast, unitStats(UnitType::Wizards));
            const EntityId foe = w.spawnUnit(1, at, kWest, post());
            Command hold = order(wizard, Command::Type::HoldFire, {});  // (the one ordered fireball, and no more of his own)
            hold.hold = true;
            const Command both[] = {hold, order(wizard, Command::Type::Detonate, at)};
            w.step(both);
            steam = 0;
            Fixed radius;
            for (int i = 0; i < 9 * kTicksPerSecond; ++i) {  // (an ordered fireball is lobbed: four seconds in the air)
                w.step({});
                for (const ImpactEvent& e : w.impacts())
                    if (e.kind == ImpactEvent::Kind::Steam) ++steam, radius = e.radius;
            }
            if (steam) CHECK(radius == unitStats(UnitType::Wizards).ranged.explosive.radius / 3);
            return 5000 - w.findUnit(foe)->hp;
        };
        int steamWet = 0, steamDry = 0;
        const int wet = hurt(water, steamWet), dry = hurt(bank - Vec3{m(10), m(0), m(0)}, steamDry);
        std::printf("  a fireball on a man: in the ford %d hp (steam), on the bank %d hp\n", wet, dry);
        CHECK(steamWet == 1 && steamDry == 0);
        CHECK(wet > 0 && wet * 5 <= dry * 2);  // a third of the blast, and nearer its edge
    }
}

// --- Precious: kept out of the melee, guarded, hunted, and few --------------------------------------------------

TEST(a_catapult_has_four_boulders_and_no_more) {
    // Ordered at a patch of ground for six minutes (a stone every 14 s: twenty-five if there were no end of them).
    // Four an engine: a train of two has eight.
    World w(WorldConfig{});
    const EntityId engine = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Catapult));
    const Command shell = order(engine, Command::Type::AttackGround, {m(100), m(0), m(0)});
    w.step(std::span(&shell, 1));
    int smashes = 0;
    for (int i = 0; i < 360 * kTicksPerSecond; ++i) {
        w.step({});
        smashes += count(w, ImpactEvent::Kind::Smash);
    }
    std::printf("  %d boulders came down in six minutes, %d left on the cart\n", smashes, w.findUnit(engine)->ammo);
    CHECK(smashes == 4 && w.findUnit(engine)->ammo == 0);
}

TEST(a_charge_laid_in_the_deployment_lies_there_when_the_battle_begins) {
    // Two lay orders marked as laid beforehand (Command::force, the deployment's): 30 m from him, with the foe 100 m off,
    // they lie there at the first tick and he has not moved. One 200 m away, or within 50 m of the foe, he walks to as ever.
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, sapper());
    w.spawnUnit(1, {m(100), m(0), m(0)}, kWest, dummy(UnitType::LightInfantry));
    std::vector<Command> orders;
    for (int k = 0; k < 2; ++k) {
        Command c = order(g, Command::Type::LaySatchel, {m(30), m(k * 4 - 4), m(0)}, k > 0);
        c.force = true;
        orders.push_back(c);
    }
    w.step(orders);
    CHECK(laidSatchels(w) == 2 && w.findUnit(g)->satchels == 1);
    CHECK((w.findUnit(g)->pos - Vec3{}).flat().length() < Fixed::one() && !w.findUnit(g)->hasMoveTarget);
    Command far = order(g, Command::Type::LaySatchel, {m(-200), m(0), m(0)});
    far.force = true;
    CHECK(!w.canPrepare(*w.findUnit(g), far.target));
    CHECK(!w.canPrepare(*w.findUnit(g), {m(55), m(0), m(0)}));  // within 50 m of the foe
    w.step(std::span(&far, 1));
    CHECK(laidSatchels(w) == 2 && w.findUnit(g)->hasMoveTarget);  // on his way there on foot
}

// --- Guard: you have to protect the dwarves ---------------------------------------------------------------------

namespace {

// A pair of dwarves with nothing left to throw at the origin (squad 1), a squad of twelve pikes 25 m west of them (squad 2), and four
// heavy horse 70 m east ordered at a dwarf. `guard`: the pikes are told to guard the dwarves.
struct Hunt {
    int dwarvesLeft = 0, horseLeft = 0;
    Fixed guardGap;      // the pikes' middle from the dwarves' at the end
    bool called = false; // the dwarves called for help, hunted
    int calledAt = -1, firstBlow = -1;
};

}  // namespace

// --- The Molotov: burning ground, no blast (world_fire.cpp) -------------------------------------------------------

TEST(a_molotov_burns_the_ground_where_it_falls_and_has_no_blast) {
    // A bottle at four men standing together 14 m off; a fifth 9 m beyond them. No blast: nobody is thrown, nobody is
    // hurt at the burst. The oil burns: 1.5 m at once, spreading (tests/test_fire.cpp); the four are burned as they get
    // out of it (they do, with no order holding them there), and the man beyond its reach is untouched.
    World w(WorldConfig{});
    const EntityId dwarf = w.spawnUnit(0, {m(-14), m(0), m(0)}, kEast, unitStats(UnitType::DwarfGrenadier));
    std::vector<EntityId> in;
    for (int k = 0; k < 4; ++k) in.push_back(w.spawnUnit(1, {m(k % 2), m(k / 2), m(0)}, kWest, dummy(UnitType::LightInfantry)));
    const EntityId beyond = w.spawnUnit(1, {m(9), m(0), m(0)}, kWest, dummy(UnitType::LightInfantry));
    const Command fire{0, dwarf, Command::Type::AttackGround, {m(0), m(0), m(0)}};
    w.step(std::span(&fire, 1));
    int bursts = 0, blasts = 0, burnedFor = 0, thrown = 0;
    for (int i = 0; i < 4 * kTicksPerSecond && bursts == 0; ++i) {
        w.step({});
        bursts += count(w, ImpactEvent::Kind::Burst);
    }
    // (One bottle, then no more: the dwarf is told to stop.)
    const Command stop{0, dwarf, Command::Type::Stop, {}};
    w.step(std::span(&stop, 1));
    const int hpAtBurst = w.findUnit(in[0])->hp;
    for (int i = 0; i < 70 * kTicksPerSecond; ++i) {
        w.step({});
        blasts += count(w, ImpactEvent::Kind::Explosion);
        burnedFor += !w.fires().empty();
        for (EntityId id : in) thrown += w.findUnit(id)->airborne;
    }
    int lost = 0, alive = 0;
    for (EntityId id : in) lost += unitStats(UnitType::LightInfantry).maxHp - std::max(0, w.findUnit(id)->hp), alive += w.findUnit(id)->alive();
    std::printf("  a bottle among four: %d hp lost by them getting out of it, %d of 4 alive (the first lost %d at the burst), the man 9 m off %d; burned %.1f s; blasts %d\n", lost, alive,
                unitStats(UnitType::LightInfantry).maxHp - hpAtBurst, unitStats(UnitType::LightInfantry).maxHp - w.findUnit(beyond)->hp, burnedFor / 30.0, blasts);
    CHECK(bursts == 1 && blasts == 0 && thrown == 0);
    CHECK(hpAtBurst > unitStats(UnitType::LightInfantry).maxHp - 15);  // no blast: the hurt comes as it burns
    CHECK(lost >= 4 * 10);                                             // and it burns: 10 a second to each while he is in it
    CHECK(alive == 4);                                                 // a man who walks out lives
    CHECK(w.findUnit(beyond)->hp == unitStats(UnitType::LightInfantry).maxHp);
    // (was 18 to 30 s within 40 s, in the one world where it burned 25 s. How far the oil spreads is the dice: over eight
    // worlds it burns 22 to 49 s and is out by 55 s. The tactics lab moved the dice (the men's turn in a tick by the toss
    // of a coin): this world now burns 35 s.)
    CHECK(burnedFor >= 18 * kTicksPerSecond && burnedFor <= 60 * kTicksPerSecond);  // (it burned 8 s when it was one round patch)
    CHECK(w.fires().empty());
}

TEST(a_molotov_sets_an_engine_alight_and_it_burns_down) {
    // A thrower of Molotovs left to himself (a dwarf with no satchels: any unit may carry the bottles), a foe's engine
    // 15 m off and nobody else: it is his mark, and one bottle sets it burning.
    World w(WorldConfig{});
    UnitStats bottles3 = unitStats(UnitType::DwarfGrenadier);
    bottles3.satchels = {};
    const EntityId dwarf = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, bottles3);
    UnitStats engine = unitStats(UnitType::Catapult);
    engine.ranged = {};
    const EntityId cat = w.spawnUnit(1, {m(15), m(0), m(0)}, kWest, engine);
    int bottles = 0, burnt = -1;
    for (int i = 0; i < 60 * kTicksPerSecond && burnt < 0; ++i) {
        w.step({});
        bottles += count(w, ImpactEvent::Kind::Burst);
        if (!w.findUnit(cat)->alive()) burnt = i;
    }
    std::printf("  the engine: %d bottle(s), burned to nothing at %.1f s; %d left in his bag\n", bottles, burnt / 30.0, w.findUnit(dwarf)->ammo);
    CHECK(bottles >= 1 && bottles <= 2);
    CHECK(burnt > 0);
}

namespace {
// The satchel run's ground: a satchel laid at (0, 0), a hyena beside it, a knot of six foes (bowmen) 20 m on.
struct Run {
    World w{WorldConfig{}};
    EntityId hyena = kNoEntity;
    std::vector<EntityId> bows;
    Run() {
        w.placeSatchel(0, {m(0), m(0), m(0)}, charge());
        hyena = w.spawnUnit(0, {m(-6), m(0), m(0)}, kEast, unitStats(UnitType::Hyena));
        for (int i = 0; i < 6; ++i) bows.push_back(w.spawnUnit(1, {m(20 + (i % 2) * 2), m((i / 2) * 2 - 2), m(0)}, kWest, dummy(UnitType::Archers)));
    }
    void order(Command c) {
        c.player = 0;
        c.unit = hyena;
        w.step(std::span(&c, 1));
    }
    int bowsHurt() const {
        int n = 0;
        for (EntityId id : bows) n += w.findUnit(id)->hp < w.findUnit(id)->stats.maxHp;
        return n;
    }
};
}  // namespace

TEST(a_hyena_takes_up_a_laid_satchel_and_lit_runs_it_into_the_bowmen) {
    // Command::TakeSatchel: he walks to it and takes it up (it lies on the ground no more). Command::LightFuse: lit, he
    // runs at the man shown, deaf to all else, and it goes off where he is: among them, and he with it.
    Run r;
    r.order({0, 0, Command::Type::TakeSatchel, {m(0), m(0), m(0)}});
    for (int i = 0; i < 5 * kTicksPerSecond && !r.w.findUnit(r.hyena)->scav.satchel; ++i) r.w.step({});
    CHECK(r.w.findUnit(r.hyena)->scav.satchel);
    CHECK(laidSatchels(r.w) == 0);
    Command light{0, 0, Command::Type::LightFuse, r.w.findUnit(r.bows[0])->pos};
    light.targetUnit = r.bows[0];
    r.order(light);
    CHECK(r.w.findUnit(r.hyena)->scav.lit);
    int blasts = 0;
    Vec3 where;
    for (int i = 0; i < 8 * kTicksPerSecond && blasts == 0; ++i) {
        r.w.step({});
        for (const ImpactEvent& e : r.w.impacts())
            if (e.kind == ImpactEvent::Kind::Explosion) ++blasts, where = e.pos;
    }
    std::printf("  went off %.1f m from the bowmen's middle; %d of 6 hurt; the runner %s\n", (where - Vec3{m(21), m(0), m(0)}).flat().length().toDouble(), r.bowsHurt(),
                r.w.findUnit(r.hyena)->alive() ? "lives" : "is dead");
    CHECK(blasts == 1);
    CHECK((where - Vec3{m(21), m(0), m(0)}).flat().length() < m(5));
    CHECK(r.bowsHurt() >= 3);
    CHECK(!r.w.findUnit(r.hyena)->alive());
}
