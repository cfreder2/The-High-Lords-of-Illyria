// The fire option (units.h fireOption; docs/GAME_DESIGN.md, "Fire is bought"; docs/BALANCE.md, "Fire is bought"): light
// cavalry and archers are raised plain, and a squad is given fire for gold: one Molotov a rider, five fire arrows an
// archer. The rules of it in the simulation, and the set pieces its price is reckoned from (what a squad's store burns).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/camera.h"
#include "illyria/game/card_face.h"
#include "illyria/game/march.h"
#include "illyria/sim/ballistics.h"
#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }
constexpr int32_t kCells = 96;  // 384 m
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};

World field(uint64_t seed = 1) {
    std::vector<Ground> cells(static_cast<size_t>(kCells) * kCells, Ground::Plains);
    WorldConfig c;
    c.seed = seed;
    c.region = std::make_shared<const Region>(Region::fromGround(kCells, cells));
    return World(c);
}
Vec3 at(int64_t x, int64_t y) { return {m(x), m(y), Fixed::zero()}; }

// A run of palisade (or abatis) along y at x, from y0 to y1, facing west, in 6 m runs: as tests/test_works.cpp builds it.
void fence(World& w, Work::Kind kind, int64_t x, int64_t y0, int64_t y1, PlayerId holder = 1) {
    for (int64_t y = y0; y < y1; y += 6) {
        Work k;
        k.kind = kind;
        k.a = at(x, y);
        k.b = at(x, y + 6);
        k.halfThick = kind == Work::Kind::Abatis ? r(7, 5) : r(3, 10);
        k.height = kind == Work::Kind::Abatis ? r(8, 5) : r(13, 10);
        k.out = -kEast;
        k.maxHp = kind == Work::Kind::Abatis ? 400 : 500;
        w.placeWork(k, holder);
    }
}
void run(World& w, int seconds, std::vector<Command> first = {}) {
    w.step(first);
    for (int t = 1; t < seconds * kTicksPerSecond; ++t) w.step({});
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------ the rules

TEST(fire_option_a_plain_rider_has_no_bottle_and_a_plain_archer_no_fire_arrows) {
    const UnitStats rider = unitStats(UnitType::LightCavalry), archer = unitStats(UnitType::Archers);
    CHECK(rider.ranged.muzzleSpeed == Fixed::zero() && rider.ranged.ammo == 0);
    CHECK(archer.fireArrows == 0 && archer.ranged.muzzleSpeed > Fixed::zero());
    // With the option: one bottle, five fire arrows; nothing else of the man changes.
    const UnitStats fireRider = unitStats(UnitType::LightCavalry, true), fireArcher = unitStats(UnitType::Archers, true);
    CHECK(fireRider.ranged.kind == ProjectileKind::Molotov && fireRider.ranged.ammo == 1 && kFireBottles == 1);
    CHECK(fireArcher.fireArrows == 5 && kFireArrows == 5);
    CHECK(fireRider.maxHp == rider.maxHp && fireRider.melee.damage == rider.melee.damage && fireRider.moveSpeed == rider.moveSpeed);
    CHECK(fireArcher.maxHp == archer.maxHp && fireArcher.ranged.damage == archer.ranged.damage && fireArcher.ranged.maxRange == archer.ranged.maxRange);
    // Only those two take it.
    for (int t = 0; t < kUnitTypeCount; ++t) {
        const UnitType type = static_cast<UnitType>(t);
        const bool takes = type == UnitType::LightCavalry || type == UnitType::Archers;
        CHECK(fireOption(type) == takes);
        CHECK((fireStores(type) > 0) == takes && (fireStoreName(type) != nullptr) == takes);
        CHECK((Conquest::firePrice(type) > 0) == takes);
        if (!takes) {
            const UnitStats a = unitStats(type), b = unitStats(type, true);
            CHECK(a.ranged.ammo == b.ranged.ammo && a.fireArrows == b.fireArrows && a.satchels.count == b.satchels.count);
        }
    }
    World w = field();
    const EntityId p = w.spawnUnit(0, at(100, 100), kEast, rider), f = w.spawnUnit(0, at(100, 110), kEast, fireRider);
    const EntityId pa = w.spawnUnit(0, at(100, 120), kEast, archer), fa = w.spawnUnit(0, at(100, 130), kEast, fireArcher);
    CHECK(w.findUnit(p)->ammo == 0 && !World::armed(*w.findUnit(p)));
    CHECK(w.findUnit(f)->ammo == 1 && World::armed(*w.findUnit(f)));
    CHECK(w.findUnit(pa)->fireArrows == 0 && w.findUnit(fa)->fireArrows == 5);
    // A plain rider is horse like any other: no missile troop, a sortie's rider all the same.
    CHECK(!missileTroop(rider) && !missileTroop(fireRider) && World::sortieRider(rider) && World::sortieRider(fireRider));
}

TEST(fire_option_a_plain_rider_ordered_at_the_ground_or_at_timber_throws_nothing_and_a_plain_archer_is_refused_at_timber) {
    World w = field();
    fence(w, Work::Kind::Palisade, 160, 186, 198);
    const EntityId rider = w.spawnUnit(0, at(140, 192), kEast, unitStats(UnitType::LightCavalry));
    const EntityId bow = w.spawnUnit(0, at(120, 180), kEast, unitStats(UnitType::Archers));
    Command g{0, rider, Command::Type::AttackGround, at(160, 192)};
    Command c{0, bow, Command::Type::AttackObject, at(160, 192)};
    c.object = Command::Object::Work;
    c.objectIndex = 0;
    w.step(std::vector<Command>{g, c});
    CHECK(w.findUnit(bow)->attackWork == -1);  // (plain arrows do nothing to timber: the order is not taken)
    size_t thrown = 0;
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) {
        w.step({});
        for (const Projectile& p : w.projectiles()) thrown += p.kind == ProjectileKind::Molotov || p.fire;
    }
    bool lit = false;
    for (const WorkState& ws : w.works()) lit = lit || ws.fire > 0 || !ws.standing();
    CHECK(thrown == 0 && !lit && w.firePools().empty());
    // The same two with the option: the palisade is alight.
    World x = field();
    fence(x, Work::Kind::Palisade, 160, 186, 198);
    const EntityId fr = x.spawnUnit(0, at(140, 192), kEast, unitStats(UnitType::LightCavalry, true));
    const EntityId fb = x.spawnUnit(0, at(120, 180), kEast, unitStats(UnitType::Archers, true));
    g.unit = fr, c.unit = fb;
    run(x, 20, {g, c});
    lit = false;
    for (const WorkState& ws : x.works()) lit = lit || ws.fire > 0 || !ws.standing();
    CHECK(lit && x.findUnit(fr)->ammo == 0 && x.findUnit(fb)->fireArrows < kFireArrows);
}

// ----------------------------------------------------------------------------------------- what a squad's store burns

// -------------------------------------------------------------------------------------------- bought, kept, saved

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
// A conquest in which the player leads the Sylvaran Elves (their towns train archers and light cavalry), against two lords.
Conquest elves(uint64_t seed = 31) {
    Conquest c(continent(), seed, Conquest::Setup{4, static_cast<uint8_t>((1u << 0) | (1u << 3))});
    c.setHuman(0, true);
    return c;
}
int32_t capitalOf(const Conquest& c, uint8_t side) {
    for (size_t i = 0; i < c.cities().size(); ++i)
        if (c.cities()[i].owner == side && c.continent().cities()[i].capital) return static_cast<int32_t>(i);
    return -1;
}
int32_t optionOf(const Conquest& c, int32_t city, UnitType t) {
    const auto& options = c.cities()[static_cast<size_t>(city)].options;
    for (size_t o = 0; o < options.size(); ++o)
        if (options[o].type == t) return static_cast<int32_t>(o);
    return -1;
}
const Army* armyOf(const Conquest& c, uint8_t side, UnitType t, bool fire, uint32_t* stack = nullptr) {
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == side)
            for (const Army& a : s.armies)
                if (a.type == t && a.fire == fire) {
                    if (stack) *stack = s.id;
                    return &a;
                }
    return nullptr;
}
void order(Conquest& c, Conquest::Order::Kind kind, uint32_t stack, int32_t a, int32_t b = 0) {
    Conquest::Order o;
    o.kind = kind;
    o.side = 0;
    o.stack = stack;
    o.a = a;
    o.b = b;
    c.submit(o);
}

}  // namespace

// "The Archers are able to fire a secondary fire arrow that can set the targeted area aflame damaging nearby units."
TEST(fire_arrows_ordered_at_the_ground_set_it_alight_and_burn_who_stands_there) {
    World w = field();
    std::vector<Command> orders;
    std::vector<EntityId> bows, foes;
    for (int k = 0; k < 12; ++k) bows.push_back(w.spawnUnit(0, at(100, 180 + k), kEast, unitStats(UnitType::Archers, true)));
    const EntityId plain = w.spawnUnit(0, at(100, 194), kEast, unitStats(UnitType::Archers));
    for (int k = 0; k < 4; ++k) foes.push_back(w.spawnUnit(1, at(140 + k % 2, 185 + k / 2), -kEast, unitStats(UnitType::HeavyInfantry)));
    for (const EntityId id : bows) {
        Command c{0, id, Command::Type::AttackGround, at(140, 186)};
        c.force = true;
        orders.push_back(c);
    }
    Command none{0, plain, Command::Type::AttackGround, at(140, 186)};
    none.force = true;
    orders.push_back(none);
    w.step(orders);
    CHECK(!w.findUnit(plain)->hasAttackTarget);  // (he has none: the order is not taken)
    CHECK(w.findUnit(bows[0])->torch && w.findUnit(bows[0])->hasAttackTarget);
    size_t pools = 0, cells = 0;
    int burned = 0;
    for (int t = 0; t < 12 * kTicksPerSecond; ++t) {
        w.step({});
        pools = std::max(pools, w.firePools().size());
        cells = std::max(cells, w.fireCells().size());
        for (const FirePool& f : w.firePools()) CHECK(f.source == FirePool::Source::Arrow && f.owner == 0);
    }
    for (const EntityId id : bows) CHECK(w.findUnit(id)->fireArrows == kFireArrows - 1 && !w.findUnit(id)->torch);  // one each, and no more
    for (const EntityId id : foes) burned += w.findUnit(id)->hp < w.findUnit(id)->stats.maxHp ? 1 : 0;
    std::printf("  a volley of twelve: %zu fires, %zu square metres at once, %d of 4 men hurt\n", pools, cells, burned);
    CHECK(pools >= 5 && cells >= 25 && burned >= 3);
    // Over in good time, and not in water: nothing is left burning half a minute on.
    for (int t = 0; t < 25 * kTicksPerSecond; ++t) w.step({});
    CHECK(w.firePools().empty());
}

TEST(fire_option_in_a_conquest_town_is_paid_with_the_squad_and_plain_is_the_plain_price) {
    Conquest c = elves();
    const int32_t town = capitalOf(c, 0);
    const int32_t riders = optionOf(c, town, UnitType::LightCavalry);
    CHECK(town >= 0 && riders >= 0);
    if (town < 0 || riders < 0) return;
    ConquestOrders::gold(c, 0) = 500;
    // Light cavalry with Molotovs: two orders, as the town's screen gives them.
    order(c, Conquest::Order::Kind::Produce, 0, town, riders);
    order(c, Conquest::Order::Kind::Fire, 0, town, 1);
    c.step();
    CHECK(c.cities()[static_cast<size_t>(town)].producing == riders && c.cities()[static_cast<size_t>(town)].fire);
    int32_t before = c.sides()[0].gold;
    while (c.tick() % Conquest::kTicksPerDay != 0) c.step();  // dawn: it is paid for
    const int32_t paid = before + c.income(0) - c.upkeepOf(0) - c.sides()[0].gold;
    std::printf("  light cavalry with Molotovs: %d gold at the dawn it began (the squad %d, the option %d)\n", paid, Conquest::price(UnitType::LightCavalry), Conquest::firePrice(UnitType::LightCavalry));
    CHECK(paid == Conquest::price(UnitType::LightCavalry, true) && paid == 55);
    // Paid for: the option is not changed now.
    order(c, Conquest::Order::Kind::Fire, 0, town, 0);
    c.step();
    CHECK(c.cities()[static_cast<size_t>(town)].fire);
    CHECK(c.keptFire(0, UnitType::LightCavalry) == 1 && c.keptFire(0, UnitType::Archers) == 0);
    for (int d = 0; d < 6 && !armyOf(c, 0, UnitType::LightCavalry, true); ++d)
        for (int t = 0; t < Conquest::kTicksPerDay; ++t) c.step();
    const Army* with = armyOf(c, 0, UnitType::LightCavalry, true);
    CHECK(with != nullptr);
    if (!with) return;
    int32_t carried = 0, full = 0;
    Conquest::fireLoad(*with, carried, full);
    CHECK(carried == 4 && full == 4);
    c.prepareWorld();
    for (const Man& m : with->men) CHECK(m.unit && c.world()->findUnit(m.unit)->ammo == 1 && c.world()->findUnit(m.unit)->stats.ranged.kind == ProjectileKind::Molotov);
    CHECK(Conquest::upkeep(UnitType::LightCavalry) == 4);  // (as a plain squad's: the store eats nothing)
    // The next squad is plain unless it is asked for again: the plain price, and no bottle.
    order(c, Conquest::Order::Kind::Produce, 0, town, optionOf(c, town, UnitType::Archers));
    c.step();
    CHECK(!c.cities()[static_cast<size_t>(town)].fire);
    before = c.sides()[0].gold;
    while (c.tick() % Conquest::kTicksPerDay != 0) c.step();
    CHECK(before + c.income(0) - c.upkeepOf(0) - c.sides()[0].gold == Conquest::price(UnitType::Archers) && Conquest::price(UnitType::Archers) == 26);
    // The guard the capital began with is plain: no fire arrows on any of its bowmen.
    const Army* guard = armyOf(c, 0, UnitType::Archers, false);
    CHECK(guard != nullptr && armyOf(c, 0, UnitType::Archers, true) == nullptr);
    if (guard)
        for (const Man& m : guard->men) CHECK(m.unit && c.world()->findUnit(m.unit)->fireArrows == 0);
}

TEST(fire_option_a_refit_in_a_home_town_gives_it_or_makes_up_what_was_spent_and_dawn_does_not) {
    Conquest c = elves();
    c.prepareWorld();
    uint32_t stack = 0;
    const Army* guard = armyOf(c, 0, UnitType::Archers, false, &stack);
    CHECK(guard != nullptr);
    if (!guard) return;
    const uint32_t id = guard->id;
    ConquestOrders::gold(c, 0) = 59;
    CHECK(c.refitPrice(stack, id) == 60);  // twelve archers, ten gold a man
    order(c, Conquest::Order::Kind::Refit, stack, static_cast<int32_t>(id));
    c.step();
    CHECK(armyOf(c, 0, UnitType::Archers, true) == nullptr && c.sides()[0].gold == 59);  // (not the gold: nothing)
    ConquestOrders::gold(c, 0) = 100;
    order(c, Conquest::Order::Kind::Refit, stack, static_cast<int32_t>(id));
    c.step();
    const Army* with = armyOf(c, 0, UnitType::Archers, true);
    CHECK(with != nullptr && with->id == id && c.sides()[0].gold == 40);
    if (!with) return;
    for (const Man& m : with->men) CHECK(c.world()->findUnit(m.unit)->fireArrows == kFireArrows);
    CHECK(c.refitPrice(stack, id) == 0);  // (a full load: nothing to buy)
    // Seven fire arrows loosed (one man three, another four): they stay spent through a dawn in his own town, and are
    // bought again at two gold each.
    World* w = c.presentedWorld();
    w->restoreLoad(with->men[0].unit, -1, -1, 2);
    w->restoreLoad(with->men[1].unit, -1, -1, 1);
    for (int t = 0; t < Conquest::kTicksPerDay + 30; ++t) c.step();
    with = armyOf(c, 0, UnitType::Archers, true);
    CHECK(with->men[0].arrows == 2 && with->men[1].arrows == 1 && with->men[2].arrows == -1);
    int32_t carried = 0, full = 0;
    Conquest::fireLoad(*with, carried, full);
    CHECK(carried == 23 && full == 30 && c.refitPrice(stack, id) == 14 && Conquest::refillPrice(UnitType::Archers, 7) == 14);
    CHECK(Conquest::refillPrice(UnitType::LightCavalry, 3) == 30 && Conquest::refillPrice(UnitType::LightCavalry, 4) == 40);
    const int32_t gold = c.sides()[0].gold;
    order(c, Conquest::Order::Kind::Refit, stack, static_cast<int32_t>(id));
    c.step();
    with = armyOf(c, 0, UnitType::Archers, true);
    CHECK(c.sides()[0].gold == gold - 14 && with->men[0].arrows == -1 && c.world()->findUnit(with->men[0].unit)->fireArrows == kFireArrows);
    // Away from a town of its own there is nothing to buy.
    uint32_t far = c.raise(0, c.cities()[static_cast<size_t>(capitalOf(c, 0))].cx + 2, c.cities()[static_cast<size_t>(capitalOf(c, 0))].cy, {UnitType::LightCavalry});
    CHECK(c.refitPrice(far, c.findStack(far)->armies[0].id) == 0);
}

// A squad keeps the option and what it has spent from fight to fight (its men taken out of the world and put back),
// and through a save; and a save of the layout before the option loads its riders and archers with it.

TEST(fire_option_and_spent_stores_are_kept_from_fight_to_fight_and_in_a_save) {
    Conquest c = elves();
    c.prepareWorld();
    ConquestOrders::gold(c, 0) = 400;
    const int32_t home = capitalOf(c, 0);
    const uint32_t horse = c.raise(0, c.cities()[static_cast<size_t>(home)].cx, c.cities()[static_cast<size_t>(home)].cy, {UnitType::LightCavalry});
    uint32_t stack = 0;
    const uint32_t bows = armyOf(c, 0, UnitType::Archers, false, &stack)->id, riders = c.findStack(horse)->armies[0].id;
    order(c, Conquest::Order::Kind::Refit, stack, static_cast<int32_t>(bows));
    order(c, Conquest::Order::Kind::Refit, horse, static_cast<int32_t>(riders));
    c.step();
    CHECK(c.sides()[0].gold == 400 - 60 - 40);
    // Two bottles thrown and four fire arrows loosed.
    const auto find = [&](UnitType t) { return armyOf(c, 0, t, true); };
    CHECK(find(UnitType::Archers) && find(UnitType::LightCavalry));
    if (!find(UnitType::Archers) || !find(UnitType::LightCavalry)) return;
    World* w = c.presentedWorld();
    w->restoreLoad(find(UnitType::LightCavalry)->men[0].unit, -1, 0);
    w->restoreLoad(find(UnitType::LightCavalry)->men[3].unit, -1, 0);
    w->restoreLoad(find(UnitType::Archers)->men[3].unit, -1, -1, 1);
    for (int t = 0; t < 40; ++t) c.step();
    // Out of the world and back, as between fights and on a boat: the same men with the same stores.
    c.reseatAll();
    for (int t = 0; t < 40; ++t) c.step();
    const Army* a = find(UnitType::Archers);
    const Army* r = find(UnitType::LightCavalry);
    CHECK(a->fire && r->fire && r->men[0].ammo == 0 && r->men[3].ammo == 0 && r->men[1].ammo == -1 && a->men[3].arrows == 1);
    CHECK(c.world()->findUnit(r->men[0].unit)->ammo == 0 && c.world()->findUnit(r->men[1].unit)->ammo == 1 && c.world()->findUnit(a->men[3].unit)->fireArrows == 1 &&
          c.world()->findUnit(a->men[4].unit)->fireArrows == kFireArrows);
    // A town training with the option, too.
    order(c, Conquest::Order::Kind::Produce, 0, home, optionOf(c, home, UnitType::LightCavalry));
    order(c, Conquest::Order::Kind::Fire, 0, home, 1);
    c.step();
    // Saved and loaded: the same game, option, stores and all; and it plays on the same.
    const std::string text = c.save();
    std::string why;
    std::unique_ptr<Conquest> back = Conquest::load(continent(), text, &why);
    CHECK(back != nullptr);
    if (!back) {
        std::printf("  refused: %s\n", why.c_str());
        return;
    }
    CHECK(back->checksum() == c.checksum() && back->save() == text);
    CHECK(back->cities()[static_cast<size_t>(home)].fire);
    const Army* ba = armyOf(*back, 0, UnitType::Archers, true);
    const Army* br = armyOf(*back, 0, UnitType::LightCavalry, true);
    CHECK(ba && br && ba->id == a->id && br->men[0].ammo == 0 && br->men[3].ammo == 0 && br->men[1].ammo == -1 && ba->men[3].arrows == 1 && ba->men[2].arrows == -1);
    if (!ba || !br) return;
    CHECK(back->world()->findUnit(br->men[0].unit)->ammo == 0 && back->world()->findUnit(ba->men[3].unit)->fireArrows == 1);
    int32_t carried = 0, full = 0;
    Conquest::fireLoad(*br, carried, full);
    CHECK(carried == 2 && full == 4 && back->refitPrice(horse, riders) == 20);
    for (int t = 0; t < Conquest::kTicksPerDay / 2; ++t) c.step(), back->step();
    CHECK(back->checksum() == c.checksum());
}

TEST(fire_option_a_save_from_before_it_loads_its_riders_and_archers_with_the_option_and_what_they_had_spent) {
    // A game of today with nobody given the option, one of its riders with his bottle marked thrown (as the old game
    // kept it: Man::ammo), written as the layout before the option wrote it.
    Conquest was = elves(33);
    const int32_t home = capitalOf(was, 0);
    const uint32_t horse = was.raise(0, was.cities()[static_cast<size_t>(home)].cx, was.cities()[static_cast<size_t>(home)].cy, {UnitType::LightCavalry});
    for (int t = 0; t < 60; ++t) was.step();
    ConquestOrders::man(was, horse, 0, 2).ammo = 0;
    const std::string today = was.save(), old = was.save(9);  // (was made from today's bytes by hand, and broke when the layout moved on)
    CHECK(old.size() > 10000 && old != today);
    std::string why;
    std::unique_ptr<Conquest> c = Conquest::load(continent(), old, &why);
    CHECK(c != nullptr);
    if (!c) {
        std::printf("  the old save was refused: %s\n", why.c_str());
        return;
    }
    int bows = 0, riders = 0, others = 0;
    for (const Conquest::Stack& s : c->stacks())
        for (const Army& a : s.armies) {
            CHECK(a.fire == fireOption(a.type));
            bows += a.type == UnitType::Archers, riders += a.type == UnitType::LightCavalry, others += !fireOption(a.type);
            for (const Man& m : a.men) {
                if (!m.alive() || !m.unit) continue;
                const Unit* u = c->world()->findUnit(m.unit);
                if (a.type == UnitType::Archers) CHECK(u->fireArrows == kFireArrows);  // (the old three, made up to the option's five)
                if (a.type == UnitType::LightCavalry) CHECK(u->ammo == (m.ammo == 0 ? 0 : 1));
            }
        }
    std::printf("  an old save: %d squads of archers and %d of light cavalry loaded with the option, %d other squads as they were\n", bows, riders, others);
    CHECK(bows >= 3 && riders >= 1 && others > 10);
    const Army& r = c->findStack(horse)->armies[0];
    CHECK(r.fire && r.men[2].ammo == 0 && r.men[1].ammo == -1 && c->world()->findUnit(r.men[2].unit)->ammo == 0 && c->world()->findUnit(r.men[1].unit)->ammo == 1);
    // It plays on, and is saved in today's layout, which loads to the same game.
    for (int t = 0; t < Conquest::kTicksPerDay; ++t) c->step();
    const std::string now = c->save();
    std::unique_ptr<Conquest> again = Conquest::load(continent(), now, &why);
    CHECK(again != nullptr && again->checksum() == c->checksum() && again->save() == now);
    if (again) CHECK(again->findStack(horse)->armies[0].fire && again->findStack(horse)->armies[0].men[2].ammo == 0);
    // Today's own save of the plain game loads plain.
    std::unique_ptr<Conquest> plain = Conquest::load(continent(), today, &why);
    CHECK(plain != nullptr && plain->checksum() == was.checksum() && !plain->findStack(horse)->armies[0].fire);
}

// ----------------------------------------------------------------------------- the muster, the camp, the computer

namespace {
using illyria::game::Battle;
using illyria::game::Buy;
using illyria::game::March;
using illyria::game::Scenario;
using illyria::game::SkirmishSetup;
using illyria::game::Squad;
using illyria::game::V3;

// A side's squads with the option, by kind, and whether any plain squad of those kinds carries a store.
struct FireCount {
    int bows = 0, horse = 0, plainWithStore = 0;
};
FireCount fireOf(const Battle& b, PlayerId owner) {
    FireCount n;
    for (const Squad& s : b.squads()) {
        if (s.owner != owner || !fireOption(s.type)) continue;
        n.bows += s.fire && s.type == UnitType::Archers;
        n.horse += s.fire && s.type == UnitType::LightCavalry;
        for (const EntityId id : s.members) {
            const Unit& u = b.world().units()[id - 1];
            if (s.fire) CHECK(s.type == UnitType::Archers ? u.fireArrows == kFireArrows : u.ammo == kFireBottles);
            else n.plainWithStore += u.fireArrows > 0 || u.stats.ranged.ammo > 0;
        }
    }
    return n;
}
}  // namespace

TEST(fire_option_at_the_skirmish_muster_is_charged_and_fielded_and_a_plain_squad_shows_no_store) {
    using illyria::game::armyCost;
    CHECK(armyCost({{UnitType::LightCavalry, 1}}) == 15 && armyCost({{UnitType::LightCavalry, 1, true}}) == 55);
    CHECK(armyCost({{UnitType::Archers, 2}}) == 52 && armyCost({{UnitType::Archers, 2, true}}) == 172);
    CHECK(armyCost({{UnitType::HeavyInfantry, 1, true}}) == armyCost({{UnitType::HeavyInfantry, 1}}));  // (no such option: nothing charged, nothing given)
    SkirmishSetup setup;
    setup.budget = 300;
    setup.army = {{UnitType::HeavyInfantry, 2}, {UnitType::Archers, 1}, {UnitType::Archers, 1, true}, {UnitType::LightCavalry, 1}, {UnitType::LightCavalry, 1, true}};
    CHECK(armyCost(setup.army) == 42 + 26 + 86 + 15 + 55);
    Battle b(1, Scenario::Field, setup);
    const FireCount mine = fireOf(b, Battle::kPlayer);
    CHECK(mine.bows == 1 && mine.horse == 1 && mine.plainWithStore == 0);
    for (const Squad& s : b.squads()) {
        if (s.owner != Battle::kPlayer) continue;
        const Battle::Load load = b.squadLoad(s);
        if (s.type == UnitType::Archers) CHECK(s.fire ? (load.ammo == 30 && load.ammoMax == 30 && load.bought) : (load.ammoMax == 0 && !load.bought));
        if (s.type == UnitType::LightCavalry) CHECK(s.fire ? (load.ammo == 4 && load.ammoMax == 4) : load.ammoMax == 0);
        if (s.type == UnitType::Archers || s.type == UnitType::LightCavalry) CHECK(s.name == std::string(unitTypeName(s.type)) + (s.fire ? " 2" : " 1"));
    }
    // The card shows a bought store however large, and none for a plain squad.
    illyria::game::CardFacts facts;
    facts.ammo = 60, facts.ammoMax = 60;
    CHECK(!illyria::game::cardShowsAmmo(facts));
    facts.bought = true;
    CHECK(illyria::game::cardShowsAmmo(facts));
    // On an open field with no timber the computer has bought none.
    const FireCount foe = fireOf(b, Battle::kEnemy);
    CHECK(foe.bows == 0 && foe.horse == 0 && foe.plainWithStore == 0);
}

TEST(fire_option_the_computer_buys_fire_for_timber_and_for_a_fortified_keep_and_none_for_an_open_field) {
    using illyria::game::armyCost;
    using illyria::game::buyArmy;
    const auto fire = [](const std::vector<Buy>& army, UnitType t) {
        int n = 0;
        for (const Buy& b : army) n += b.fire && b.type == t ? b.squads : 0;
        return n;
    };
    for (const int purse : {100, 200, 300, 450, 600, 900, 1200}) {
        const std::vector<Buy> open = buyArmy(purse, false), siege = buyArmy(purse, true, illyria::game::kSiegeEngines, 2, FireUse::BurnWorks),
                               keep = buyArmy(purse, false, illyria::game::kFieldEngines, 99, FireUse::Sortie);
        std::printf("  purse %4d: open field fire squads %d; besieger fire archers %d, riders %d (%d gold); keeper riders with bottles %d (%d gold)\n", purse,
                    fire(open, UnitType::Archers) + fire(open, UnitType::LightCavalry), fire(siege, UnitType::Archers), fire(siege, UnitType::LightCavalry), armyCost(siege),
                    fire(keep, UnitType::LightCavalry), armyCost(keep));
        CHECK(fire(open, UnitType::Archers) == 0 && fire(open, UnitType::LightCavalry) == 0);
        CHECK(armyCost(siege) <= purse && armyCost(keep) <= purse && armyCost(open) <= purse);
        // A fifth of the purse at most: fire arrows from 300, bottles as well from 500; a keeper's bottles from 200.
        CHECK(fire(siege, UnitType::Archers) == (purse >= 300 ? 1 : 0) && fire(siege, UnitType::LightCavalry) == (purse >= 500 ? 1 : 0));
        CHECK(fire(keep, UnitType::LightCavalry) == (purse >= 200 ? 1 : 0) && fire(keep, UnitType::Archers) == 0);
    }
    // The judgement itself (Conquest::wantsFire), which the Conquest's lords share.
    CHECK(!Conquest::wantsFire(UnitType::Archers, FireUse::None, 10000, 0, 0) && !Conquest::wantsFire(UnitType::LightCavalry, FireUse::None, 10000, 0, 0));
    CHECK(Conquest::wantsFire(UnitType::Archers, FireUse::BurnWorks, 300, 0, 0) && !Conquest::wantsFire(UnitType::Archers, FireUse::BurnWorks, 299, 0, 0));
    CHECK(!Conquest::wantsFire(UnitType::Archers, FireUse::BurnWorks, 10000, 0, 1));  // never a second squad of a kind
    CHECK(!Conquest::wantsFire(UnitType::LightCavalry, FireUse::BurnWorks, 10000, 0, 0) && Conquest::wantsFire(UnitType::LightCavalry, FireUse::BurnWorks, 500, 60, 0));
    CHECK(Conquest::wantsFire(UnitType::LightCavalry, FireUse::Sortie, 200, 0, 0) && !Conquest::wantsFire(UnitType::Archers, FireUse::Sortie, 10000, 0, 0));
    CHECK(!Conquest::wantsFire(UnitType::HeavyInfantry, FireUse::BurnWorks, 10000, 0, 0));
    // In the battles themselves, at 450 gold: the computer besieging the village (its watchtowers are timber) has one
    // squad of archers with fire arrows; keeping the capital (a fortified place) one squad of light horse with bottles;
    // on the open field and at the Ford neither.
    SkirmishSetup setup;
    setup.budget = 450;
    {
        Battle b(1, Scenario::Field, setup);
        const FireCount n = fireOf(b, Battle::kEnemy);
        CHECK(n.bows == 0 && n.horse == 0);
    }
    {
        Battle b(1, Scenario::Ford, setup);
        const FireCount n = fireOf(b, Battle::kEnemy);
        CHECK(n.bows == 0 && n.horse == 0);
    }
    {
        Battle b(1, Scenario::Capital, setup);  // (the player storms it: the computer keeps a fortified place)
        const FireCount n = fireOf(b, Battle::kEnemy);
        std::printf("  the capital's keeper: %d squads of light horse with bottles, %d of archers with fire arrows\n", n.horse, n.bows);
        CHECK(n.horse == 1 && n.bows == 0 && n.plainWithStore == 0);
        const FireCount mine = fireOf(b, Battle::kPlayer);  // (an army bought for the player is plain: fire is his to ask for)
        CHECK(mine.horse == 0 && mine.bows == 0);
    }
    setup.defend = true;
    for (const int purse : {300, 450}) {
        setup.budget = purse;
        // The player holds the capital: the computer besieges its outworks, with 175% of his gold (kFortifiedOddsPct; half
        // as much again, kSiegeOddsPct, before review 7's R7-2).
        Battle b(1, Scenario::Capital, setup);
        const FireCount n = fireOf(b, Battle::kEnemy);
        std::printf("  the capital's besieger, %d gold: %d squads of archers with fire arrows, %d of light horse with bottles\n", purse * Battle::kFortifiedOddsPct / 100, n.bows, n.horse);
        CHECK(n.bows == 1 && n.horse == (purse * Battle::kFortifiedOddsPct / 100 >= 500 ? 1 : 0) && n.plainWithStore == 0);
        // The village has a watchtower by its lane and no outworks: no mark for sixty gold of fire arrows.
        Battle v(1, Scenario::Siege, setup);
        const FireCount m = fireOf(v, Battle::kEnemy);
        std::printf("  the village's besieger, %d gold: %d squads of archers with fire arrows, %d of light horse with bottles\n", purse * Battle::kSiegeOddsPct / 100, m.bows, m.horse);
        CHECK(m.bows == 0 && m.horse == 0);
    }
}

TEST(fire_option_on_the_march_is_bought_with_the_army_or_in_camp_and_its_stores_are_bought_again) {
    const std::vector<Buy> army = {{UnitType::HeavyInfantry, 2}, {UnitType::Archers, 1}, {UnitType::Archers, 1, true}, {UnitType::LightCavalry, 1}};
    March m = March::begin(army, false);
    CHECK(m.budget == illyria::game::armyCost(army) && m.budget == 42 + 26 + 86 + 15);  // (the option is part of what the army cost: the foe is measured against it)
    const auto find = [&](const std::string& name) -> size_t {
        for (size_t i = 0; i < m.squads.size(); ++i)
            if (m.squads[i].name == name) return i;
        return m.squads.size();
    };
    const size_t plainBows = find("Archers 1"), fireBows = find("Archers 2"), horse = find("Light Cavalry");
    CHECK(plainBows < m.squads.size() && fireBows < m.squads.size() && horse < m.squads.size());
    CHECK(!m.squads[plainBows].fire && m.squads[fireBows].fire && !m.squads[horse].fire);
    // The roster seats them so in a battle: fire arrows on the one squad only, no bottle on the plain riders.
    {
        const Battle b(3, m.scenario(), m.setup());
        const FireCount n = fireOf(b, Battle::kPlayer);
        CHECK(n.bows == 1 && n.horse == 0 && n.plainWithStore == 0);
    }
    // In camp: the plain riders may be given it, ten gold a man; the archers with a full load have nothing to buy.
    m.stage = 1;  // (Brackenford freed: only a town has anything to sell, March::supplied)
    CHECK(m.fireCost(horse) == 40 && m.fireCost(plainBows) == 60 && m.fireCost(fireBows) == 0 && m.fireCost(find("Heavy Infantry 1")) == 0);
    m.purse = 39;
    CHECK(!m.buyFire(horse) && !m.squads[horse].fire && m.purse == 39);
    m.purse = 50;
    CHECK(m.buyFire(horse) && m.squads[horse].fire && m.purse == 10 && m.fireCost(horse) == 0);
    m.stage = 0;
    // A battle: two bottles thrown, seven fire arrows loosed, a rider dead. The stores stay spent; the purse spent
    // as far as it goes fills the men and leaves the stores; they are bought again at the price they were bought at.
    std::vector<illyria::game::CarriedSquad> after = m.setup().roster;
    for (illyria::game::CarriedSquad& sq : after) {
        if (sq.name == "Light Cavalry") {
            CHECK(sq.fire);
            sq.men[0].ammo = sq.men[1].ammo = 0;
            sq.men.resize(3);
        }
        if (sq.name == "Archers 2") sq.men[0].arrows = 0, sq.men[1].arrows = 3;
    }
    m.settle(1, after);
    const size_t h = find("Light Cavalry"), f = find("Archers 2");
    int carried = 0, full = 0;
    m.load(h, carried, full);
    CHECK(carried == 1 && full == 3 && m.fireCost(h) == 20 && m.resupplyCost(h) == 0);
    m.load(f, carried, full);
    CHECK(carried == 23 && full == 30 && m.fireCost(f) == 14);
    {  // (the next battle seats them with what they have left)
        const Battle b(4, m.scenario(), m.setup());
        int bottles = 0, arrows = 0;
        for (const Squad& s : b.squads())
            if (s.owner == Battle::kPlayer && s.fire)
                for (const EntityId id : s.members) bottles += b.world().units()[id - 1].ammo, arrows += b.world().units()[id - 1].fireArrows;
        CHECK(bottles == 1 && arrows == 23);
        for (const illyria::game::CarriedSquad& sq : b.carried())
            if (sq.name == "Archers 2") CHECK(sq.fire && sq.men[0].arrows == 0 && sq.men[1].arrows == 3 && sq.men[2].arrows == -1);
    }
    m.purse = 100;
    const int men = m.reinforceCost(h);
    CHECK(men == (55 + 3) / 4);  // a recruit to a squad with fire comes with his bottle: (15 + 40) / 4 a man
    m.reinforceAll();
    m.load(h, carried, full);
    CHECK(m.squads[h].men.size() == 4 && carried == 2 && full == 4 && m.fireCost(h) == 20 && m.purse == 100 - men);
    const int purse = m.purse;
    CHECK(m.buyFire(h) && m.purse == purse - 20 && m.fireCost(h) == 0);
    CHECK(m.buyFire(f) && m.purse == purse - 20 - 14);
    // The line of text keeps the option and the fire arrows left; a line from before the option gives its riders and
    // archers the option.
    after = m.setup().roster;
    for (illyria::game::CarriedSquad& sq : after)
        if (sq.name == "Archers 2") sq.men[4].arrows = 2;
    m.settle(1, after);
    March back;
    CHECK(March::load(m.save(), back) && back.save() == m.save() && m.save().compare(0, 7, "march3;") == 0);
    CHECK(back.squads[find("Archers 2")].fire && back.squads[find("Archers 2")].men[4].arrows == 2 && !back.squads[find("Archers 1")].fire && back.squads[find("Light Cavalry")].fire);
    March old;
    CHECK(March::load("march1;300;0;1;40;0;S|Archers|2|12|0|1|1000.0.0.1,1000.0.0.1;S|Light Cavalry|4|8|0|1|1000.0.0.1.0.0,900.0.0.1;S|Pikemen|3|12|0|1|1000.0.0.1", old));
    CHECK(old.squads.size() == 3 && old.squads[0].fire && old.squads[1].fire && !old.squads[2].fire && old.squads[1].men[0].ammo == 0 && old.squads[1].men[1].ammo == -1);
    CHECK(old.fireCost(1) == 10);  // (the bottle he had thrown is still thrown: ten gold makes it up)
}

TEST(a_siege_the_player_lays_is_at_fairer_odds_on_normal_than_on_easy_and_the_marchs_purse_is_its_own) {
    const auto keepers = [](bool easy, int foePurse) {
        SkirmishSetup s;
        s.budget = 450;
        s.easy = easy;
        s.foePurse = foePurse;
        const Battle b(1, Scenario::Siege, s);
        int n = 0;
        for (const illyria::sim::Unit& u : b.world().units()) n += u.owner != Battle::kPlayer;
        return n;
    };
    const int normal = keepers(false, 0), easy = keepers(true, 0), named = keepers(false, 450);
    std::printf("  a village's keepers against 450 gold: %d on Normal, %d on Easy, %d at a named purse\n", normal, easy, named);
    CHECK(easy < named);
    CHECK(named < normal);
}

TEST(an_archer_with_a_foe_on_him_fights_with_his_knife) {
    // He stood where he was, bow in hand, and was cut down without a blow: a last resort, but a fight.
    int32_t dealt = 0;
    for (uint64_t seed = 1; seed <= 8; ++seed) {
        World w = field(seed);
        const EntityId a = w.spawnUnit(0, at(100, 100), kEast, unitStats(UnitType::Archers));
        const EntityId f = w.spawnUnit(1, at(102, 100), Vec3{-Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(UnitType::LightInfantry));
        const int32_t arrows = w.findUnit(a)->ammo, whole = w.findUnit(f)->hp;
        for (int t = 0; t < 120; ++t) w.step({});
        CHECK(w.findUnit(a)->ammo == arrows);  // (not a shot loosed at arm's length)
        CHECK(w.findUnit(a)->hp < w.findUnit(f)->hp);  // (he loses it, as a bowman should)
        dealt += whole - w.findUnit(f)->hp;
    }
    std::printf("  eight archers in four seconds of it: %d hurt dealt\n", dealt);
    CHECK(dealt >= 40);
}
