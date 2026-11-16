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
Work tower(const Vec3& p) {
    Work w;
    w.kind = Work::Kind::Watchtower;
    w.a = w.b = p;
    w.halfThick = r(3, 2);
    w.height = m(6);
    w.out = -kEast;
    w.maxHp = 280;
    return w;
}
void run(World& w, int seconds, std::vector<Command> first = {}) {
    w.step(first);
    for (int t = 1; t < seconds * kTicksPerSecond; ++t) w.step({});
}
// A squad in two ranks about `centre`, facing east.
std::vector<EntityId> squad(World& w, PlayerId owner, UnitType type, bool fire, int men, const Vec3& centre, Fixed gap = Fixed::fromInt(2)) {
    std::vector<EntityId> ids;
    const int across = (men + 1) / 2;
    for (int i = 0; i < men; ++i)
        ids.push_back(w.spawnUnit(owner, centre + Vec3{-gap * (i / across), gap * (i % across) - gap * (across - 1) / 2, Fixed::zero()}, kEast, unitStats(type, fire)));
    return ids;
}
int standing(const World& w) {
    int n = 0;
    for (const WorkState& ws : w.works()) n += ws.standing();
    return n;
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

// The set pieces the price is reckoned from. Each prints its figures (docs/BALANCE.md, "Fire is bought", has them); the
// CHECKs hold the reasons for the price: a squad's store burns more than the squad costs, and without it burns nothing.
// The cursor's words over a foe's timber (Battle::intentWords): fire arrows say they will be loosed at it, foot that they
// will hack it, plain bowmen that their arrows do nothing (the order a click would give, before it is given).
TEST(fire_option_the_cursor_says_what_a_click_on_timber_will_do_and_why_plain_arrows_will_not) {
    illyria::game::Battle b(1, illyria::game::Scenario::Siege);
    using illyria::game::V3;
    int k = -1;
    for (size_t i = 0; i < b.world().works().size() && k < 0; ++i) {
        const WorkState& w = b.world().works()[i];
        if (w.standing() && w.def.kind != Work::Kind::Engine && w.def.kind != Work::Kind::Watchtower && b.workIsFoes(static_cast<int>(i))) k = static_cast<int>(i);
    }
    CHECK(k >= 0);
    if (k < 0) return;
    const Work& def = b.world().works()[static_cast<size_t>(k)].def;
    V3 mid = (illyria::game::toV3(def.a) + illyria::game::toV3(def.b)) * 0.5f;
    mid.z = b.heightAt(mid.x, mid.y);
    const V3 back = mid + illyria::game::toV3(def.out) * 30.0f;
    illyria::game::Camera cam;
    cam.setBounds(illyria::game::Battle::kWorldSize);
    cam.setViewport(800, 600);
    cam.setHeightFn([&b](float x, float y) { return b.heightAt(x, y); });
    cam.lookAt(mid.x, mid.y, 30);
    float px, py;
    CHECK(cam.project(mid, px, py));
    const auto said = [&](UnitType type, bool fire, bool& cannot) {
        b.demoSquad(b.localSide(), type, 6, back, illyria::game::toV3(def.out) * -1.0f, false, fire);
        b.selectSquad(static_cast<int>(b.squads().size()) - 1);
        const std::string s = b.intentWords(cam, px, py, 1.0f, cannot);
        std::printf("  %s%s over the work: \"%s\"%s\n", unitTypeName(type), fire ? " with fire" : "", s.c_str(), cannot ? " (cannot)" : "");
        return s;
    };
    bool cannot = false;
    CHECK(said(UnitType::Archers, false, cannot) == "Plain arrows do nothing to timber" && cannot);
    CHECK(said(UnitType::Archers, true, cannot).rfind("Fire arrows at the ", 0) == 0 && !cannot);
    CHECK(said(UnitType::HeavyInfantry, false, cannot).rfind("Hack the ", 0) == 0 && !cannot);
}

TEST(fire_option_measured_eight_riders_at_an_unescorted_train_with_bottles_and_with_swords) {
    for (const bool fire : {true, false}) {
        World w = field(5);
        UnitStats cat = unitStats(UnitType::Catapult);
        cat.ranged.autoRange = Fixed::zero();
        const EntityId e1 = w.spawnUnit(1, at(230, 186), -kEast, cat), e2 = w.spawnUnit(1, at(230, 198), -kEast, cat);
        const std::vector<EntityId> riders = squad(w, 0, UnitType::LightCavalry, fire, 8, at(100, 192), m(4));
        std::vector<Command> orders;
        for (size_t i = 0; i < riders.size(); ++i) {
            Command c{0, riders[i], Command::Type::Sortie, at(230, 192)};
            c.targetUnit = i % 2 ? e2 : e1;
            orders.push_back(c);
        }
        w.step(orders);
        int down1 = -1, down2 = -1;
        for (int t = 1; t < 90 * kTicksPerSecond; ++t) {
            w.step({});
            if (down1 < 0 && !w.findUnit(e1)->alive()) down1 = t / kTicksPerSecond;
            if (down2 < 0 && !w.findUnit(e2)->alive()) down2 = t / kTicksPerSecond;
        }
        int alive = 0, bottles = 0, hp = 0;
        for (const EntityId id : riders) alive += w.findUnit(id)->alive(), bottles += w.findUnit(id)->ammo, hp += std::max(0, w.findUnit(id)->hp);
        std::printf("  %s: engines down at %d s and %d s (-1: standing; hp %d, %d of 380); riders alive %d of 8 (%d hit points of %d), bottles left %d\n", fire ? "with bottles" : "plain, swords",
                    down1, down2, std::max(0, w.findUnit(e1)->hp), std::max(0, w.findUnit(e2)->hp), alive, hp, 8 * unitStats(UnitType::LightCavalry).maxHp, bottles);
        if (fire) CHECK(!w.findUnit(e1)->alive() && !w.findUnit(e2)->alive());
    }
}

TEST(fire_option_measured_eight_riders_bottles_at_a_palisade_and_the_same_gold_in_foot_hacking_it) {
    // Eight bottles thrown along 48 m of palisade (eight 6 m runs, 500 hit points each).
    World w = field(3);
    fence(w, Work::Kind::Palisade, 200, 168, 216);
    const std::vector<EntityId> riders = squad(w, 0, UnitType::LightCavalry, true, 8, at(150, 192), m(4));
    std::vector<Command> orders;
    for (size_t i = 0; i < riders.size(); ++i) orders.push_back({0, riders[i], Command::Type::AttackGround, at(200, 171 + static_cast<int64_t>(i) * 6)});
    w.step(orders);
    int first = -1, all = -1;
    for (int t = 1; t < 150 * kTicksPerSecond; ++t) {
        w.step({});
        const int up = standing(w);
        if (first < 0 && up < 8) first = t / kTicksPerSecond;
        if (all < 0 && up == 0) all = t / kTicksPerSecond;
    }
    std::printf("  eight bottles on eight runs: the first down at %d s, all down at %d s (-1: not in 150 s); %d of 8 standing\n", first, all, standing(w));
    CHECK(standing(w) <= 2);
    // The gold of the option (40) in plain men: two squads of heavy infantry (34 gold, 24 men) ordered through it.
    World x = field(3);
    fence(x, Work::Kind::Palisade, 200, 168, 216);
    std::vector<Command> march;
    for (int k = 0; k < 2; ++k)
        for (const EntityId id : squad(x, 0, UnitType::HeavyInfantry, false, 12, at(180, 180 + k * 24))) march.push_back({0, id, Command::Type::Move, at(230, 180 + k * 24)});
    x.step(march);
    int hacked = -1;
    for (int t = 1; t < 150 * kTicksPerSecond; ++t) {
        x.step({});
        if (hacked < 0 && standing(x) < 8) hacked = t / kTicksPerSecond;
    }
    std::printf("  24 heavy infantry marched through it: the first run down at %d s (-1: none in 150 s); %d of 8 standing\n", hacked, standing(x));
}

TEST(fire_option_measured_a_squad_of_archers_fire_arrows_at_a_watchtower_an_abatis_a_palisade_and_an_engine) {
    for (const int piece : {0, 1, 2, 3}) {
        for (const bool fire : {true, false}) {
            World w = field(7);
            const char* name = "";
            if (piece == 0) {
                name = "a watchtower (280)";
                w.placeWork(tower(at(200, 192)), 1);
            } else if (piece == 1) {
                name = "30 m of abatis (five runs, 400 each)";
                fence(w, Work::Kind::Abatis, 200, 177, 207);
            } else if (piece == 2) {
                name = "48 m of palisade (eight runs, 500 each)";
                fence(w, Work::Kind::Palisade, 200, 168, 216);
            } else {
                name = "a train of two engines at 50 m (380 each)";
                UnitStats cat = unitStats(UnitType::Catapult);
                cat.ranged.autoRange = Fixed::zero();
                w.spawnUnit(1, at(190, 186), -kEast, cat);
                w.spawnUnit(1, at(190, 198), -kEast, cat);
            }
            const std::vector<EntityId> bows = squad(w, 0, UnitType::Archers, fire, 12, at(140, 192));
            std::vector<Command> orders;
            const int works = static_cast<int>(w.works().size());
            for (size_t i = 0; i < bows.size(); ++i) {
                if (piece == 3) continue;  // (an engine in their reach is taken of their own accord: World::fireAtTimber)
                Command c{0, bows[i], Command::Type::AttackObject, at(200, 192)};
                c.object = Command::Object::Work;
                c.objectIndex = static_cast<int32_t>(i % static_cast<size_t>(works));
                orders.push_back(c);
            }
            w.step(orders);
            int first = -1, last = -1;
            const auto left = [&] {
                if (piece != 3) return standing(w);
                int n = 0;
                for (const Unit& u : w.units()) n += u.owner == 1 && u.alive();
                return n;
            };
            const int whole = left();
            for (int t = 1; t < 150 * kTicksPerSecond; ++t) {
                w.step({});
                const int up = left();
                if (first < 0 && up < whole) first = t / kTicksPerSecond;
                if (last < 0 && up == 0) last = t / kTicksPerSecond;
            }
            int arrows = 0;
            for (const EntityId id : bows) arrows += w.findUnit(id)->fireArrows;
            std::printf("  %s, %s: the first down at %d s, all down at %d s (-1: not in 150 s); %d of %d standing; fire arrows left %d of %d\n", name, fire ? "fire arrows" : "plain arrows", first, last,
                        left(), whole, arrows, fire ? 60 : 0);
            // Plain arrows burn no timber. An engine is another matter: a bowman takes one in his reach as he takes any
            // foe, and plain arrows wreck it; with the option the same, and no fire arrow is loosed at it.
            if (!fire && piece != 3) CHECK(left() == whole);
            if (fire && piece != 2) CHECK(left() == 0);
            if (piece == 3) CHECK(left() == 0 && (!fire || arrows == 60));
        }
    }
}

// A train with a guard before it: what the option buys the riders that the same gold in plain riders does not. Sixteen
// pikes stand before two engines. Eight riders with bottles (60 gold) are sent round the guard's flank at the engines,
// throw from a bottle's reach and are ordered away; eight plain riders (20 gold) and twenty-four (60 gold) are sent at
// the engines the same way and must close with their swords.
TEST(fire_option_measured_a_guarded_train_riders_with_bottles_and_the_same_gold_in_plain_riders) {
    struct Case {
        const char* name;
        bool fire;
        int riders;
    };
    for (const Case& k : {Case{"8 riders with bottles (60 gold)", true, 8}, Case{"8 plain riders (20 gold)", false, 8}, Case{"24 plain riders (60 gold)", false, 24}}) {
        World w = field(9);
        const EntityId e1 = w.spawnUnit(1, at(230, 186), -kEast, unitStats(UnitType::Catapult)), e2 = w.spawnUnit(1, at(230, 198), -kEast, unitStats(UnitType::Catapult));
        std::vector<EntityId> pikes;
        for (int i = 0; i < 16; ++i) pikes.push_back(w.spawnUnit(1, at(214 + (i % 2) * 2, 178 + (i / 2) * 4), -kEast, unitStats(UnitType::Pikemen)));
        for (const EntityId id : pikes) w.setSquad(id, 9, FormationKind::DoubleLine);
        std::vector<EntityId> riders;
        for (int s = 0; s < k.riders / 8; ++s)
            for (const EntityId id : squad(w, 0, UnitType::LightCavalry, k.fire, 8, at(120, 110 + s * 14), m(4))) riders.push_back(id);
        // Round the flank: to a place north of the train, then at the engines.
        std::vector<Command> orders;
        for (const EntityId id : riders) orders.push_back({0, id, Command::Type::Move, at(246, 140)});
        w.step(orders);
        for (int t = 1; t < 22 * kTicksPerSecond; ++t) w.step({});
        orders.clear();
        for (size_t i = 0; i < riders.size(); ++i) {
            Command c{0, riders[i], Command::Type::AttackUnit, w.findUnit(i % 2 ? e2 : e1)->pos};
            c.targetUnit = i % 2 ? e2 : e1;
            orders.push_back(c);
        }
        w.step(orders);
        int down = -1;
        for (int t = 1; t < 60 * kTicksPerSecond; ++t) {
            // With bottles: away as soon as the last is thrown (the fire does the rest).
            std::vector<Command> away;
            if (k.fire && t % 15 == 0)
                for (const EntityId id : riders)
                    if (const Unit* u = w.findUnit(id); u->alive() && u->ammo == 0 && !u->hasMoveTarget) away.push_back({0, id, Command::Type::Move, at(246, 110)});
            w.step(away);
            if (down < 0 && !w.findUnit(e1)->alive() && !w.findUnit(e2)->alive()) down = t / kTicksPerSecond;
        }
        int alive = 0, hp = 0, pikesAlive = 0;
        for (const EntityId id : riders) alive += w.findUnit(id)->alive(), hp += std::max(0, w.findUnit(id)->hp);
        for (const EntityId id : pikes) pikesAlive += w.findUnit(id)->alive();
        const int engines = w.findUnit(e1)->alive() + w.findUnit(e2)->alive();
        std::printf("  %s: engines standing %d of 2 (both down at %d s); riders alive %d of %d (%d of %d hit points); pikes alive %d of 16\n", k.name, engines, down, alive, k.riders, hp,
                    k.riders * unitStats(UnitType::LightCavalry).maxHp, pikesAlive);
        if (k.fire) CHECK(engines == 0);
    }
}

// A watchtower with two bowmen up it (out of reach of swords) and its foot held. Twelve archers with fire arrows (90
// gold) burn it from their bowshot; thirty-six plain archers (90 gold) can only shoot at the men on it.
TEST(fire_option_measured_a_manned_watchtower_fire_arrows_and_the_same_gold_in_plain_archers) {
    struct Case {
        const char* name;
        bool fire;
        int bows;
    };
    for (const Case& k : {Case{"12 archers with fire arrows (90 gold)", true, 12}, Case{"12 plain archers (30 gold)", false, 12}, Case{"36 plain archers (90 gold)", false, 36}}) {
        World w = field(11);
        const size_t t = w.placeWork(tower(at(200, 192)), 1);
        std::vector<Command> up;
        std::vector<EntityId> watch;
        for (int i = 0; i < 2; ++i) {
            watch.push_back(w.spawnUnit(1, at(206, 190 + i * 4), -kEast, unitStats(UnitType::Archers)));
            up.push_back({1, watch.back(), Command::Type::Move, at(200, 192)});
        }
        w.step(up);
        for (int s = 1; s < 20 * kTicksPerSecond; ++s) w.step({});
        const int perched = w.perchedOn(t);
        std::vector<EntityId> bows;
        for (int s = 0; s < k.bows / 12; ++s)
            for (const EntityId id : squad(w, 0, UnitType::Archers, k.fire, 12, at(136, 168 + s * 24))) bows.push_back(id);
        std::vector<Command> orders;
        for (const EntityId id : bows) {
            if (k.fire) {
                Command c{0, id, Command::Type::AttackObject, at(200, 192)};
                c.object = Command::Object::Work;
                c.objectIndex = static_cast<int32_t>(t);
                orders.push_back(c);
            } else {
                Command c{0, id, Command::Type::AttackUnit, w.findUnit(watch[0])->pos};
                c.targetUnit = watch[0];
                orders.push_back(c);
            }
        }
        w.step(orders);
        int down = -1, silent = -1;
        for (int s = 1; s < 90 * kTicksPerSecond; ++s) {
            w.step({});
            if (down < 0 && !w.works()[t].standing()) down = s / kTicksPerSecond;
            if (silent < 0 && !w.findUnit(watch[0])->alive() && !w.findUnit(watch[1])->alive()) silent = s / kTicksPerSecond;
        }
        int alive = 0, hp = 0, watchAlive = 0;
        for (const EntityId id : bows) alive += w.findUnit(id)->alive(), hp += std::max(0, w.findUnit(id)->hp);
        for (const EntityId id : watch) watchAlive += w.findUnit(id)->alive();
        std::printf("  %s: %d bowmen up the tower; tower down at %d s (-1: standing), its bowmen both dead at %d s (-1: not), %d alive; ours alive %d of %d (%d of %d hit points)\n", k.name, perched, down,
                    silent, watchAlive, alive, k.bows, hp, k.bows * unitStats(UnitType::Archers).maxHp);
        if (k.fire) CHECK(down >= 0);
        if (!k.fire) CHECK(down < 0);
    }
}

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
    CHECK(paid == Conquest::price(UnitType::LightCavalry, true) && paid == 60);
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
    CHECK(carried == 8 && full == 8);
    c.prepareWorld();
    for (const Man& m : with->men) CHECK(m.unit && c.world()->findUnit(m.unit)->ammo == 1 && c.world()->findUnit(m.unit)->stats.ranged.kind == ProjectileKind::Molotov);
    CHECK(Conquest::upkeep(UnitType::LightCavalry) == 5);  // (as a plain squad's: the store eats nothing)
    // The next squad is plain unless it is asked for again: the plain price, and no bottle.
    order(c, Conquest::Order::Kind::Produce, 0, town, optionOf(c, town, UnitType::Archers));
    c.step();
    CHECK(!c.cities()[static_cast<size_t>(town)].fire);
    before = c.sides()[0].gold;
    while (c.tick() % Conquest::kTicksPerDay != 0) c.step();
    CHECK(before + c.income(0) - c.upkeepOf(0) - c.sides()[0].gold == Conquest::price(UnitType::Archers) && Conquest::price(UnitType::Archers) == 30);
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
    CHECK(c.refitPrice(stack, id) == 60);  // twelve archers, five gold a man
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
    // bought again at a gold each.
    World* w = c.presentedWorld();
    w->restoreLoad(with->men[0].unit, -1, -1, 2);
    w->restoreLoad(with->men[1].unit, -1, -1, 1);
    for (int t = 0; t < Conquest::kTicksPerDay + 30; ++t) c.step();
    with = armyOf(c, 0, UnitType::Archers, true);
    CHECK(with->men[0].arrows == 2 && with->men[1].arrows == 1 && with->men[2].arrows == -1);
    int32_t carried = 0, full = 0;
    Conquest::fireLoad(*with, carried, full);
    CHECK(carried == 53 && full == 60 && c.refitPrice(stack, id) == 7 && Conquest::refillPrice(UnitType::Archers, 7) == 7);
    CHECK(Conquest::refillPrice(UnitType::LightCavalry, 3) == 15 && Conquest::refillPrice(UnitType::LightCavalry, 8) == 40);
    const int32_t gold = c.sides()[0].gold;
    order(c, Conquest::Order::Kind::Refit, stack, static_cast<int32_t>(id));
    c.step();
    with = armyOf(c, 0, UnitType::Archers, true);
    CHECK(c.sides()[0].gold == gold - 7 && with->men[0].arrows == -1 && c.world()->findUnit(with->men[0].unit)->fireArrows == kFireArrows);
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
    w->restoreLoad(find(UnitType::LightCavalry)->men[5].unit, -1, 0);
    w->restoreLoad(find(UnitType::Archers)->men[3].unit, -1, -1, 1);
    for (int t = 0; t < 40; ++t) c.step();
    // Out of the world and back, as between fights and on a boat: the same men with the same stores.
    c.reseatAll();
    for (int t = 0; t < 40; ++t) c.step();
    const Army* a = find(UnitType::Archers);
    const Army* r = find(UnitType::LightCavalry);
    CHECK(a->fire && r->fire && r->men[0].ammo == 0 && r->men[5].ammo == 0 && r->men[1].ammo == -1 && a->men[3].arrows == 1);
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
    CHECK(ba && br && ba->id == a->id && br->men[0].ammo == 0 && br->men[5].ammo == 0 && br->men[1].ammo == -1 && ba->men[3].arrows == 1 && ba->men[2].arrows == -1);
    if (!ba || !br) return;
    CHECK(back->world()->findUnit(br->men[0].unit)->ammo == 0 && back->world()->findUnit(ba->men[3].unit)->fireArrows == 1);
    int32_t carried = 0, full = 0;
    Conquest::fireLoad(*br, carried, full);
    CHECK(carried == 6 && full == 8 && back->refitPrice(horse, riders) == 10);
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
    CHECK(armyCost({{UnitType::LightCavalry, 1}}) == 20 && armyCost({{UnitType::LightCavalry, 1, true}}) == 60);
    CHECK(armyCost({{UnitType::Archers, 2}}) == 60 && armyCost({{UnitType::Archers, 2, true}}) == 180);
    CHECK(armyCost({{UnitType::HeavyInfantry, 1, true}}) == armyCost({{UnitType::HeavyInfantry, 1}}));  // (no such option: nothing charged, nothing given)
    SkirmishSetup setup;
    setup.budget = 300;
    setup.army = {{UnitType::HeavyInfantry, 2}, {UnitType::Archers, 1}, {UnitType::Archers, 1, true}, {UnitType::LightCavalry, 1}, {UnitType::LightCavalry, 1, true}};
    CHECK(armyCost(setup.army) == 34 + 30 + 90 + 20 + 60);
    Battle b(1, Scenario::Field, setup);
    const FireCount mine = fireOf(b, Battle::kPlayer);
    CHECK(mine.bows == 1 && mine.horse == 1 && mine.plainWithStore == 0);
    for (const Squad& s : b.squads()) {
        if (s.owner != Battle::kPlayer) continue;
        const Battle::Load load = b.squadLoad(s);
        if (s.type == UnitType::Archers) CHECK(s.fire ? (load.ammo == 60 && load.ammoMax == 60 && load.bought) : (load.ammoMax == 0 && !load.bought));
        if (s.type == UnitType::LightCavalry) CHECK(s.fire ? (load.ammo == 8 && load.ammoMax == 8) : load.ammoMax == 0);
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

TEST(fire_option_a_conquest_lord_raises_bottles_in_a_fortified_seat_when_a_foe_keeps_engines_and_fire_arrows_for_timber) {
    // The Sylvaran Elves played by the computer (side 4 when the player leads the first faction): their seat trains
    // archers and light cavalry.
    Conquest c(continent(), 31, Conquest::Setup{0, static_cast<uint8_t>((1u << 4) | (1u << 3))});
    c.setHuman(0, true);
    const uint8_t elf = 4;
    const int32_t seat = capitalOf(c, elf);
    CHECK(seat >= 0 && optionOf(c, seat, UnitType::LightCavalry) >= 0 && optionOf(c, seat, UnitType::Archers) >= 0);
    if (seat < 0) return;
    const bool fortified = c.continent().cities()[static_cast<size_t>(seat)].fortified();
    CHECK(fortified);  // (every realm's seat has outworks)
    const auto training = [&](UnitType& type, bool& fire) {
        const Conquest::CityState& cs = c.cities()[static_cast<size_t>(seat)];
        type = cs.producing >= 0 ? cs.options[static_cast<size_t>(cs.producing)].type : UnitType::Count;
        fire = cs.fire;
    };
    UnitType type;
    bool fire;
    const auto pay = [&](UnitType t) {  // the dawn it is paid for, then the days until the squad stands
        while (c.tick() % Conquest::kTicksPerDay != 0 || c.cities()[static_cast<size_t>(seat)].progress == 0) c.step();
        for (int d = 0; d < 6 && !armyOf(c, elf, t, true); ++d)
            for (int k = 0; k < Conquest::kTicksPerDay; ++k) c.step();
        return armyOf(c, elf, t, true) != nullptr;
    };
    // A poor lord buys none; nor does one with 250 gold and no foe who keeps engines (fire arrows want 300).
    for (const int32_t gold : {150, 250}) {
        ConquestOrders::gold(c, elf) = gold;
        ConquestOrders::runAi(c, elf);
        training(type, fire);
        CHECK(!fire);
    }
    // A foe who keeps a siege train: the fortified seat raises light cavalry with bottles for its sortie (from 200 gold).
    const int32_t foeSeat = capitalOf(c, 0);
    c.raise(0, c.cities()[static_cast<size_t>(foeSeat)].cx, c.cities()[static_cast<size_t>(foeSeat)].cy, {UnitType::Catapult});
    ConquestOrders::gold(c, elf) = 250;
    ConquestOrders::runAi(c, elf);
    training(type, fire);
    std::printf("  250 gold, a foe keeps a siege train: training %s%s\n", type == UnitType::Count ? "nothing" : unitTypeName(type), fire ? " with fire" : "");
    CHECK(type == UnitType::LightCavalry && fire);
    // Paid for at dawn, the squad and the option.
    const int32_t before = c.sides()[elf].gold;
    CHECK(pay(UnitType::LightCavalry));
    std::printf("  his chest went from %d to %d by the time it stood (income %d a day, upkeep %d): the squad with its bottles is %d\n", before, c.sides()[elf].gold, c.income(elf), c.upkeepOf(elf),
                Conquest::price(UnitType::LightCavalry, true));
    CHECK(c.keptFire(elf, UnitType::LightCavalry) == 1);
    // With that squad he asks for no second; under 500 gold in all, no fire arrows either (a fifth of his chest at most).
    ConquestOrders::gold(c, elf) = 450;
    ConquestOrders::runAi(c, elf);
    training(type, fire);
    CHECK(!fire);
    // Rich, with walled places not his within a march (timber to burn): no fire arrows in the first weeks, which are
    // the villages'; from the fortieth day, when the walled towns are worked at, one squad of archers with them.
    ConquestOrders::gold(c, elf) = 600;
    ConquestOrders::runAi(c, elf);
    training(type, fire);
    CHECK(!fire && c.day() < 40);
    ConquestOrders::tick(c) += 40 * Conquest::kTicksPerDay;
    ConquestOrders::gold(c, elf) = 600;
    ConquestOrders::runAi(c, elf);
    training(type, fire);
    std::printf("  600 gold and timber within a march: training %s%s\n", type == UnitType::Count ? "nothing" : unitTypeName(type), fire ? " with fire" : "");
    CHECK(type == UnitType::Archers && fire);
    CHECK(pay(UnitType::Archers));
    // One of each is all he ever keeps, however rich.
    ConquestOrders::gold(c, elf) = 5000;
    ConquestOrders::runAi(c, elf);
    training(type, fire);
    CHECK(!fire && c.keptFire(elf, UnitType::Archers) == 1 && c.keptFire(elf, UnitType::LightCavalry) == 1);
}

TEST(fire_option_on_the_march_is_bought_with_the_army_or_in_camp_and_its_stores_are_bought_again) {
    const std::vector<Buy> army = {{UnitType::HeavyInfantry, 2}, {UnitType::Archers, 1}, {UnitType::Archers, 1, true}, {UnitType::LightCavalry, 1}};
    March m = March::begin(army, false);
    CHECK(m.budget == illyria::game::armyCost(army) && m.budget == 34 + 30 + 90 + 20);  // (the option is part of what the army cost: the foe is measured against it)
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
    // In camp: the plain riders may be given it, five gold a man; the archers with a full load have nothing to buy.
    CHECK(m.fireCost(horse) == 40 && m.fireCost(plainBows) == 60 && m.fireCost(fireBows) == 0 && m.fireCost(find("Heavy Infantry 1")) == 0);
    m.purse = 39;
    CHECK(!m.buyFire(horse) && !m.squads[horse].fire && m.purse == 39);
    m.purse = 50;
    CHECK(m.buyFire(horse) && m.squads[horse].fire && m.purse == 10 && m.fireCost(horse) == 0);
    // A battle: three bottles thrown, seven fire arrows loosed, two riders dead. The stores stay spent; the purse spent
    // as far as it goes fills the men and leaves the stores; they are bought again at the price they were bought at.
    std::vector<illyria::game::CarriedSquad> after = m.setup().roster;
    for (illyria::game::CarriedSquad& sq : after) {
        if (sq.name == "Light Cavalry") {
            CHECK(sq.fire);
            sq.men[0].ammo = sq.men[1].ammo = sq.men[2].ammo = 0;
            sq.men.resize(6);
        }
        if (sq.name == "Archers 2") sq.men[0].arrows = 0, sq.men[1].arrows = 3;
    }
    m.settle(1, after);
    const size_t h = find("Light Cavalry"), f = find("Archers 2");
    int carried = 0, full = 0;
    m.load(h, carried, full);
    CHECK(carried == 3 && full == 6 && m.fireCost(h) == 15 && m.resupplyCost(h) == 0);
    m.load(f, carried, full);
    CHECK(carried == 53 && full == 60 && m.fireCost(f) == 7);
    {  // (the next battle seats them with what they have left)
        const Battle b(4, m.scenario(), m.setup());
        int bottles = 0, arrows = 0;
        for (const Squad& s : b.squads())
            if (s.owner == Battle::kPlayer && s.fire)
                for (const EntityId id : s.members) bottles += b.world().units()[id - 1].ammo, arrows += b.world().units()[id - 1].fireArrows;
        CHECK(bottles == 3 && arrows == 53);
        for (const illyria::game::CarriedSquad& sq : b.carried())
            if (sq.name == "Archers 2") CHECK(sq.fire && sq.men[0].arrows == 0 && sq.men[1].arrows == 3 && sq.men[2].arrows == -1);
    }
    m.purse = 100;
    const int men = m.reinforceCost(h);
    CHECK(men == (60 * 2 + 7) / 8);  // two recruits to a squad with fire come with their bottles: (20 + 40) / 8 a man
    m.reinforceAll();
    m.load(h, carried, full);
    CHECK(m.squads[h].men.size() == 8 && carried == 5 && full == 8 && m.fireCost(h) == 15 && m.purse == 100 - men);
    const int purse = m.purse;
    CHECK(m.buyFire(h) && m.purse == purse - 15 && m.fireCost(h) == 0);
    CHECK(m.buyFire(f) && m.purse == purse - 15 - 7);
    // The line of text keeps the option and the fire arrows left; a line from before the option gives its riders and
    // archers the option.
    after = m.setup().roster;
    for (illyria::game::CarriedSquad& sq : after)
        if (sq.name == "Archers 2") sq.men[4].arrows = 2;
    m.settle(1, after);
    March back;
    CHECK(March::load(m.save(), back) && back.save() == m.save() && m.save().compare(0, 7, "march2;") == 0);
    CHECK(back.squads[find("Archers 2")].fire && back.squads[find("Archers 2")].men[4].arrows == 2 && !back.squads[find("Archers 1")].fire && back.squads[find("Light Cavalry")].fire);
    March old;
    CHECK(March::load("march1;300;0;1;40;0;S|Archers|2|12|0|1|1000.0.0.1,1000.0.0.1;S|Light Cavalry|4|8|0|1|1000.0.0.1.0.0,900.0.0.1;S|Pikemen|3|12|0|1|1000.0.0.1", old));
    CHECK(old.squads.size() == 3 && old.squads[0].fire && old.squads[1].fire && !old.squads[2].fire && old.squads[1].men[0].ammo == 0 && old.squads[1].men[1].ammo == -1);
    CHECK(old.fireCost(1) == 5);  // (the bottle he had thrown is still thrown: five gold makes it up)
}

// What the computer buys it uses, by orders a player could give (Battle::aiBurn): its besieging archers with fire
// arrows are sent at the keeper's timber, two to a work, and taken off a work once it burns.
TEST(fire_option_the_computers_besiegers_burn_the_timber_they_bought_fire_for) {
    for (const Scenario scenario : {Scenario::Capital}) {  // (a village has no outworks, and its besieger buys no fire: above)
        SkirmishSetup setup;
        setup.budget = 450;
        setup.defend = true;
        Battle b(1, scenario, setup);
        const auto works = [&](int& standing, int& alight) {
            standing = alight = 0;
            for (size_t k = 0; k < b.world().works().size(); ++k) {
                const WorkState& w = b.world().works()[k];
                if (b.world().workHolder(k) != Battle::kPlayer) continue;
                standing += w.standing(), alight += w.standing() && w.fire > 0;
            }
        };
        const auto arrows = [&] {
            int n = 0;
            for (const Squad& s : b.squads())
                if (s.owner == Battle::kEnemy && s.fire && s.type == UnitType::Archers)
                    for (const EntityId id : s.members) n += b.world().units()[id - 1].alive() ? b.world().units()[id - 1].fireArrows : 0;
            return n;
        };
        // The works that stood at the start, and how many of them have fallen (a barricade raised behind a battered gate
        // is a work too, so the count standing is not the measure).
        std::vector<size_t> stood;
        for (size_t k = 0; k < b.world().works().size(); ++k)
            if (b.world().workHolder(k) == Battle::kPlayer && b.world().works()[k].standing()) stood.push_back(k);
        const auto fallen = [&] {
            int n = 0;
            for (const size_t k : stood) n += !b.world().works()[k].standing();
            return n;
        };
        int standing0, alight, standing;
        works(standing0, alight);
        const int arrows0 = arrows();
        int firstLit = -1;
        for (int i = 0; i < 1500; ++i) {  // two and a half minutes
            b.advance(0.1);
            works(standing, alight);
            if (firstLit < 0 && (alight > 0 || fallen() > 0)) firstLit = i / 10;
            if (std::getenv("FIRE_DIAG") && i % 100 == 0) {
                int at = 0, kinds[5] = {};
                V3 c{};
                for (const Squad& sq : b.squads())
                    if (sq.owner == Battle::kEnemy && sq.fire && sq.type == UnitType::Archers) {
                        c = b.squadCentre(sq, false);
                        for (const EntityId id : sq.members) at += b.world().units()[id - 1].attackWork >= 0;
                    }
                float nearest = 1e9f;
                for (size_t k = 0; k < b.world().works().size(); ++k) {
                    const WorkState& w = b.world().works()[k];
                    if (!w.standing() || b.world().workHolder(k) == Battle::kEnemy) continue;
                    ++kinds[static_cast<int>(w.def.kind)];
                    nearest = std::min(nearest, illyria::game::flat(illyria::game::toV3(w.def.a) - c).length());
                }
                std::printf("    %3d s: fire bows at works %d, arrows %d, alight %d, standing %d; nearest work %.0f m; palisade %d abatis %d towers %d barricades %d engines %d\n", i / 10, at, arrows(), alight, standing, nearest,
                            kinds[0], kinds[1], kinds[2], kinds[3], kinds[4]);
            }
        }
        std::printf("  %s, the computer besieging with 675 gold: the keeper's timber works %d, %d of them down after 150 s (%d standing, alight %d); the first lit at %d s; fire arrows %d of %d left\n",
                    scenario == Scenario::Siege ? "the village" : "the capital", standing0, fallen(), standing, alight, firstLit, arrows(), arrows0);
        CHECK(arrows0 == 60);
        CHECK(standing0 > 0 && firstLit >= 0 && fallen() > 0);
    }
}
