// What a town's buildings become (engine/sim/src/conquest_trees.cpp, town_trees.cpp; docs/BUILDING_TREES.md).
#include <algorithm>
#include <cstdio>
#include <memory>

#include "conquest_orders.h"
#include "illyria/game/battle.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;
using T = UnitType;
using O = ConquestOrders;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
std::unique_ptr<C> war() {
    C::Setup setup{0, 0x02};
    auto c = std::make_unique<C>(continent(), 7, setup);
    for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);
    c->prepareWorld();
    O::gold(*c, 0) = 5000;
    return c;
}
enum class Kind { Village, Walled, Capital };
// A neutral town of the kind, made ours, its garrison gone.
int32_t town(C& c, Kind k, int32_t after = -1) {
    for (size_t i = static_cast<size_t>(after + 1); i < c.cities().size(); ++i) {
        const Continent::City& t = continent().cities()[i];
        if (c.cities()[i].owner != C::kNeutral || t.capital != (k == Kind::Capital) || (k == Kind::Village) == t.walled) continue;
        std::vector<uint32_t> out;
        for (const C::Stack& s : c.stacks())
            if (s.owner == C::kNeutral && s.cx == c.cities()[i].cx && s.cy == c.cities()[i].cy)
                out.push_back(s.id);
        for (uint32_t id : out)
            while (c.findStack(id) && !c.findStack(id)->armies.empty()) O::lose(c, id, c.findStack(id)->armies.front().id);
        O::transfer(c, static_cast<int32_t>(i), 0);
        O::bless(c, static_cast<int32_t>(i));
        return static_cast<int32_t>(i);
    }
    return -1;
}
int32_t plainHouse(const C& c, int32_t city) {
    const size_t n = continent().cities()[static_cast<size_t>(city)].castle.houses.size();
    for (size_t h = 0; h < n; ++h)
        if (!c.buildingAt(city, static_cast<int32_t>(h))) return static_cast<int32_t>(h);
    return -1;
}
int32_t houseOf(const C& c, int32_t city, Trade t) {
    for (const C::Building& b : c.cities()[static_cast<size_t>(city)].buildings)
        if (b.trade == t) return b.house;
    return -2;
}
bool trains(const C& c, int32_t city, T t) {
    const auto& o = c.cities()[static_cast<size_t>(city)].options;
    return std::any_of(o.begin(), o.end(), [&](const C::Option& x) { return x.type == t && x.left <= 0; });
}
// Ordered and finished at once.
bool made(C& c, int32_t city, int32_t house, Trade to, int32_t branch) {
    if (!O::build(c, 0, city, house, to, branch)) return false;
    O::finish(c, city, house);
    return true;
}
const C::Stack* watchOf(const C& c, int32_t city) {
    const C::CityState& t = c.cities()[static_cast<size_t>(city)];
    for (const C::Stack& s : c.stacks())
        if (s.garrison && s.owner == t.owner && s.cx == t.cx && s.cy == t.cy) return &s;
    return nullptr;
}
}  // namespace

TEST(every_town_has_a_keep_a_barracks_and_houses_and_trains_what_its_workshops_teach) {
    auto c = war();
    int32_t least = 99;
    for (size_t i = 0; i < c->cities().size(); ++i) {
        const C::CityState& t = c->cities()[i];
        const int32_t city = static_cast<int32_t>(i);
        const int32_t houses = static_cast<int32_t>(continent().cities()[i].castle.houses.size());
        int32_t shops = 0;
        for (const C::Building& b : t.buildings) shops += workshopTrade(b.trade);
        least = std::min(least, houses);
        CHECK(t.buildings.size() >= 2 && t.buildings[0].trade == Trade::Keep && t.buildings[1].trade == Trade::Barracks && shops <= c->workshopsMost(city) && plainHouse(*c, city) >= 0);
        CHECK(trains(*c, city, T::Archers) == (houseOf(*c, city, Trade::Range) >= 0) && trains(*c, city, T::HeavyInfantry) == (houseOf(*c, city, Trade::Smithy) >= 0));
        CHECK(trains(*c, city, T::Pikemen) == (c->stepAt(city, Trade::Smithy, kPikes) > 0) && trains(*c, city, T::Catapult) == (c->stepAt(city, Trade::Workshop, kEngines) > 0));
    }
    std::printf("  the fewest houses of a town: %d\n", least);
}

TEST(a_branch_taken_closes_the_others_and_undoing_it_gives_half_back) {
    auto c = war();
    const int32_t v = town(*c, Kind::Village), w = town(*c, Kind::Walled);
    CHECK(v >= 0 && w >= 0);
    std::string why;
    const int32_t barracks = houseOf(*c, w, Trade::Barracks);
    const int32_t gold = c->sides()[0].gold;
    CHECK(made(*c, w, barracks, Trade::Barracks, kMuster) && c->sides()[0].gold == gold - 40);
    CHECK(!c->canBuild(0, w, barracks, Trade::Barracks, kVeterans, &why));
    std::printf("  \"%s\"\n", why.c_str());
    CHECK(made(*c, w, barracks, Trade::Barracks, kMuster) && c->stepAt(w, Trade::Barracks, kMuster) == 2 && !c->canBuild(0, w, barracks, Trade::Barracks, kMuster));
    CHECK(O::unbuild(*c, 0, w, barracks) && c->sides()[0].gold == gold - 120 + 60 && c->canBuild(0, w, barracks, Trade::Barracks, kVeterans));
    CHECK(!O::unbuild(*c, 0, w, barracks));  // (a barracks is never a house)
    // A village: one step of each, and one workshop.
    CHECK(made(*c, v, -1, Trade::Keep, kMarket) && !c->canBuild(0, v, -1, Trade::Keep, kMarket, &why));
    std::printf("  \"%s\"\n", why.c_str());
    if (houseOf(*c, v, Trade::Range) < 0) CHECK(made(*c, v, plainHouse(*c, v), Trade::Range, 0));
    CHECK(!c->canBuild(0, v, plainHouse(*c, v), Trade::Smithy, 0, &why));
    std::printf("  \"%s\"\n", why.c_str());
    // Not another's, not for nothing.
    CHECK(!c->canBuild(1, w, -1, Trade::Keep, kMarket));
    O::gold(*c, 0) = 10;
    CHECK(!c->canBuild(0, w, -1, Trade::Keep, kMarket, &why) && why == "Not enough gold");
}

TEST(a_house_pays_until_it_is_a_workshop_and_a_market_pays_twice) {
    auto c = war();
    const int32_t w = town(*c, Kind::Walled);
    Trade t = Trade::Range;
    while (houseOf(*c, w, t) >= 0) t = static_cast<Trade>(static_cast<int32_t>(t) + 1);
    const int32_t pays = c->pays(w), all = c->income(0), h = plainHouse(*c, w);
    CHECK(made(*c, w, h, t, 0) && c->pays(w) == pays - 4 && c->income(0) == all - 4);
    CHECK(O::unbuild(*c, 0, w, h) && c->pays(w) == pays && !c->buildingAt(w, h));
    // (Its price is by what it brings: paid back in about ten days, a rich town's as a poor one's.)
    for (size_t i = 0; i < c->cities().size(); ++i) {
        const int32_t price = c->stepPrice(static_cast<int32_t>(i), Trade::Keep, kMarket, 1), brings = c->cities()[i].income / 2;
        CHECK(price >= 8 * brings && price <= 12 * brings + 10);
    }
    CHECK(made(*c, w, -1, Trade::Keep, kMarket) && c->pays(w) == pays * 3 / 2);
    CHECK(made(*c, w, -1, Trade::Keep, kMarket) && c->pays(w) == pays * 2);
}

TEST(soldiers_do_the_work_and_more_of_them_are_quicker) {
    int32_t took[2];
    for (const int k : {0, 1}) {
        auto c = war();
        const int32_t v = town(*c, Kind::Village);
        const C::CityState& t = c->cities()[static_cast<size_t>(v)];
        c->raise(0, t.cx, t.cy, k ? std::vector<T>{T::LightInfantry, T::LightInfantry} : std::vector<T>{T::LightInfantry});
        c->prepareWorld();
        for (int i = 0; i < 30; ++i) c->step();
        C::Order o;
        o.kind = C::Order::Kind::Build, o.side = 0, o.a = v, o.b = C::buildCode(-1, Trade::Keep, kMarket);
        c->submit(o);
        took[k] = -1;
        for (int32_t i = 0; i < 2 * C::kTicksPerDay && took[k] < 0; ++i) {
            c->step();
            if (c->stepAt(v, Trade::Keep, kMarket) == 1) took[k] = i;
        }
        CHECK(took[k] > 0);
        // Nobody there: the work waits.
        if (k == 0) {
            auto e = war();
            const int32_t u = town(*e, Kind::Village);
            e->submit(o);
            for (int32_t i = 0; i < C::kTicksPerDay / 2; ++i) e->step();
            CHECK(e->buildingAt(u, -1)->working && e->buildingAt(u, -1)->work == 0 && e->unbuildGold(u, -1) == e->stepPrice(u, Trade::Keep, kMarket, 1));
        }
    }
    std::printf("  a squad: %d s, two: %d s\n", took[0] / C::kTicksPerSecond, took[1] / C::kTicksPerSecond);
    CHECK(took[1] < took[0] * 3 / 4);
}

TEST(a_stronghold_has_its_own_watch_which_nobody_orders_off_and_stronger_gates) {
    auto c = war();
    const int32_t w = town(*c, Kind::Walled);
    CHECK(made(*c, w, -1, Trade::Keep, kStronghold));
    c->prepareWorld();
    const C::Stack* s = watchOf(*c, w);
    CHECK(s && s->armies.size() == 1 && s->armies[0].soldiers == 6 && s->armies[0].ally);
    if (!s) return;
    CHECK(!O::move(*c, s->id, s->cx + 4, s->cy));
    bool strong = false;
    for (const GateState& g : c->world()->gates()) strong = strong || g.strongPct == 150;
    CHECK(strong);
    // One is lost, and made good at dawn; the second step sets archers beside them.
    O::man(*c, s->id, 0, 2).hp = 0;
    O::stack(*c, s->id).armies[0].soldiers = 5;
    O::treesDawn(*c);
    CHECK(watchOf(*c, w)->armies[0].soldiers == 6);
    CHECK(made(*c, w, -1, Trade::Keep, kStronghold) && watchOf(*c, w)->armies.size() == 2 && watchOf(*c, w)->armies[1].type == T::Archers);
    CHECK(O::unbuild(*c, 0, w, -1) && !watchOf(*c, w));
}

TEST(a_strongholds_watch_cannot_be_picked_by_its_lord) {
    using illyria::game::Battle;
    auto c = war();
    const int32_t w = town(*c, Kind::Walled);
    CHECK(made(*c, w, -1, Trade::Keep, kStronghold));
    c->prepareWorld();
    const C::Stack* s = watchOf(*c, w);
    CHECK(s);
    if (!s) return;
    const Vec3 ro = c->presentedWorld()->region()->origin();
    Battle b(1, Vec3{ro.x + Fixed::fromInt(512), ro.y + Fixed::fromInt(512), Fixed::zero()}, std::shared_ptr<const Continent>(&continent(), [](const Continent*) {}));
    b.borrow(c.get());
    std::vector<C::Soldier> men;
    c->visibleSoldiers(0, 0, men);
    b.presentConquest(men);
    std::vector<EntityId> watch, others;
    for (const C::Soldier& m : men)
        if (m.alive && m.owner == 0 && m.unitId) (m.stack == s->id ? watch : others).push_back(m.unitId);
    CHECK(watch.size() == 6 && !others.empty());
    b.select(watch);
    CHECK(b.selectionSize() == 0);
    b.select(others);
    CHECK(b.selectionSize() == others.size());
}

TEST(a_lord_has_one_hall_which_sees_further_and_gives_a_fallen_hero_back_once) {
    auto c = war();
    const int32_t a = town(*c, Kind::Walled), b = town(*c, Kind::Walled, a);
    const int32_t sight = c->sightFrom(a);
    CHECK(made(*c, a, -1, Trade::Keep, kHall) && c->sightFrom(a) > sight && c->hallOf(0) == a);
    std::string why;
    CHECK(!c->canBuild(0, b, -1, Trade::Keep, kHall, &why));
    std::printf("  \"%s\"\n", why.c_str());
    CHECK(made(*c, a, -1, Trade::Keep, kHall));
    const C::CityState& t = c->cities()[static_cast<size_t>(a)];
    for (int k = 0; k < 2; ++k) {
        const uint32_t id = c->raise(0, t.cx, t.cy, {T::Hero, T::LightInfantry});
        c->prepareWorld();
        O::fall(*c, id, 0);
        CHECK(c->returns().size() == (k == 0 ? 1u : 0u));
        if (k) break;
        O::tick(*c) += 3 * C::kTicksPerDay;
        O::treesDawn(*c);
        int32_t heroes = 0;
        for (const C::Stack& s : c->stacks())
            if (s.owner == 0 && s.cx == t.cx && s.cy == t.cy)
                for (const Army& x : s.armies) heroes += x.hero() && x.soldiers > 0;
        CHECK(c->returns().empty() && heroes == 1);
    }
}

TEST(squads_are_trained_as_their_towns_buildings_teach) {
    auto c = war();
    const int32_t w = town(*c, Kind::Walled);
    const auto shop = [&](Trade t, int32_t branch) {
        int32_t h = houseOf(*c, w, t);
        if (h < 0) {
            h = plainHouse(*c, w);
            CHECK(made(*c, w, h, t, 0));
        }
        const C::Building* b = c->buildingAt(w, h);
        if (b->step && b->branch != branch) O::unbuild(*c, 0, w, h);
        while (c->stepAt(w, t, static_cast<uint8_t>(branch)) < 2) {
            const bool did = made(*c, w, h, t, branch);
            CHECK(did);
            if (!did) return;
        }
    };
    shop(Trade::Range, kLongbows);
    shop(Trade::Smithy, kPlateArmour);
    CHECK(c->drillAt(w, T::Archers) == (kDrillLongbow | kDrillQuickDraw) && c->drillAt(w, T::HeavyInfantry) == (kDrillPlate | kDrillFullPlate) && c->drillAt(w, T::LightInfantry) == 0);
    shop(Trade::Barracks, kVeterans);
    const auto& opts = c->cities()[static_cast<size_t>(w)].options;
    int32_t k = 0;
    while (opts[static_cast<size_t>(k)].type != T::Archers) ++k;
    CHECK(O::produce(*c, w, k));
    for (int32_t i = 0; i < 6 * C::kTicksPerDay; ++i) c->step();
    const Army* got = nullptr;
    for (const C::Stack& s : c->stacks())
        if (s.owner == 0)
            for (const Army& a : s.armies)
                if (a.type == T::Archers && a.drill) got = &a;
    CHECK(got && got->drill == (kDrillLongbow | kDrillQuickDraw) && got->rank >= 2);
    const UnitStats plain = unitStats(T::Archers), better = unitStats(T::Archers, false, kDrillLongbow | kDrillQuickDraw);
    std::printf("  bow: %.0f m -> %.0f m, %d -> %d ticks\n", plain.ranged.maxRange.toDouble(), better.ranged.maxRange.toDouble(), plain.ranged.reloadTicks, better.ranged.reloadTicks);
    CHECK(better.ranged.maxRange > plain.ranged.maxRange && better.ranged.reloadTicks < plain.ranged.reloadTicks);
    // Saved, and as it was.
    CHECK(O::build(*c, 0, w, -1, Trade::Keep, kMarket));
    std::string why;
    const std::unique_ptr<C> again = C::load(continent(), c->save(), &why);
    if (!again) std::printf("  %s\n", why.c_str());
    CHECK(again && again->checksum() == c->checksum() && again->buildingAt(w, -1)->working);
    // A save from before the trees: a workshop for each kind a town trains.
    const std::unique_ptr<C> old = C::load(continent(), c->save(23), &why);
    CHECK(old && houseOf(*old, w, Trade::Range) >= 0 && old->stepAt(w, Trade::Barracks, kVeterans) == 0);
}

TEST(a_captor_gets_what_was_built_and_not_what_was_being_built) {
    auto c = war();
    const int32_t w = town(*c, Kind::Walled);
    const int32_t barracks = houseOf(*c, w, Trade::Barracks);
    CHECK(made(*c, w, -1, Trade::Keep, kMarket) && O::build(*c, 0, w, barracks, Trade::Barracks, kMuster));
    O::transfer(*c, w, 1);
    CHECK(c->stepAt(w, Trade::Keep, kMarket) == 1 && !c->buildingAt(w, barracks)->working && c->stepAt(w, Trade::Barracks, kMuster) == 0);
}

TEST(what_the_smithy_and_the_stables_add_is_felt_in_a_fight) {
    // The same arrows at plain mail and at plate: fewer fall.
    int32_t left[2] = {};
    for (const int k : {0, 1})
        for (uint64_t seed = 1; seed <= 6; ++seed) {
            WorldConfig cfg;
            cfg.seed = seed;
            World w(cfg);
            std::vector<EntityId> mail;
            for (int i = 0; i < 12; ++i) w.spawnUnit(1, {Fixed::fromInt(i * 2), Fixed::fromInt(45), Fixed::zero()}, {Fixed::zero(), -Fixed::one(), Fixed::zero()}, unitStats(T::Archers));
            for (int i = 0; i < 12; ++i) mail.push_back(w.spawnUnit(0, {Fixed::fromInt(i * 2), Fixed::zero(), Fixed::zero()}, {Fixed::zero(), Fixed::one(), Fixed::zero()}, unitStats(T::HeavyInfantry, false, k ? kDrillPlate : 0)));
            for (int t = 0; t < 30 * kTicksPerSecond; ++t) w.step({});
            for (EntityId id : mail)
                if (const Unit* u = w.findUnit(id)) left[k] += std::max(0, u->hp);
        }
    std::printf("  blood left under arrows: mail %d, plate %d\n", left[0], left[1]);
    CHECK(left[1] > left[0]);
}
