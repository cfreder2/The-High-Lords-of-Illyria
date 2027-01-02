// Banners raised on the open land (engine/sim/src/conquest_banners.cpp), land left behind going dark (conquest_fog.cpp), a
// computer lord's men under arrows in the field (conquest_garrison.cpp backOff), and a big man among close trunks
// (world_skirt.cpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;
using T = UnitType;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
std::unique_ptr<C> war(bool human1 = true) {
    C::Setup setup{0, 0x02};
    setup.landless = true;
    auto c = std::make_unique<C>(continent(), 7, setup);
    for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, s != 1 || human1);
    c->setFog(true);
    c->prepareWorld();
    return c;
}
// Open, level ground far from every town and stack (mm).
bool openGround(const C& c, int32_t& ox, int32_t& oy) {
    const World& w = *c.world();
    const Vec3 origin = w.region()->origin();
    for (int32_t y = 500; y < Continent::kHeight - 500; y += 90)
        for (int32_t x = 500; x < Continent::kWidth - 500; x += 45) {
            bool good = true;
            for (const auto& t : continent().cities()) good = good && std::hypot(t.pos.x.toDouble() - x, t.pos.y.toDouble() - y) > 260;
            for (const C::Stack& s : c.stacks()) good = good && std::hypot(s.px / 1000.0 - x, s.py / 1000.0 - y) > 260;
            for (int32_t dy = -20; dy <= 20 && good; dy += 10)
                for (int32_t dx = -20; dx <= 160 && good; dx += 10) {
                    const Vec3 p{Fixed::fromInt(x + dx) - origin.x, Fixed::fromInt(y + dy) - origin.y, Fixed::zero()};
                    good = w.standable(p) && w.region()->groundAt(p.x, p.y) != Ground::DeepWater && w.region()->groundAt(p.x, p.y) != Ground::Bridge;
                }
            if (good) return ox = x * 1000, oy = y * 1000, true;
        }
    return false;
}
uint32_t host(C& c, uint8_t side, int32_t x, int32_t y, const std::vector<T>& who) {
    const uint32_t id = c.raise(side, x / 1000 / C::kCell, y / 1000 / C::kCell, who);
    c.prepareWorld();
    ConquestOrders::standAt(c, id, x, y);
    return id;
}
std::vector<uint32_t> menOf(const C& c, uint32_t id) {
    std::vector<uint32_t> men;
    if (const C::Stack* s = c.findStack(id))
        for (const Army& a : s->armies)
            for (const Man& m : a.men)
                if (m.alive() && m.unit) men.push_back(m.unit);
    return men;
}
int32_t raiseWith(C& c, uint32_t stack, size_t men, int32_t x, int32_t y, int32_t most) {
    c.step();
    C::Order o;
    o.kind = C::Order::Kind::RaiseBanner, o.side = 0, o.a = x, o.b = y;
    o.dead = menOf(c, stack);
    o.dead.resize(std::min(men, o.dead.size()));
    c.submit(o);
    for (int32_t t = 0; t < most; ++t) {
        c.step();
        if (!c.landBanners().empty() && c.landBanners().front().flying()) return t;
    }
    return -1;
}
}  // namespace

TEST(a_man_alone_is_half_a_day_raising_a_banner_and_six_are_quick) {
    int32_t took[2];
    for (const int k : {0, 1}) {
        auto c = war();
        int32_t x, y;
        CHECK(openGround(*c, x, y));
        const uint32_t id = host(*c, 0, x, y, {T::HeavyInfantry});
        const size_t men = k ? 6 : 1;
        took[k] = raiseWith(*c, id, men, x + 30000, y, C::kTicksPerDay * 3 / 2);
        const int32_t hex = C::hexOfMetres((x + 30000) / 1000, y / 1000);
        CHECK(took[k] > 0 && c->hexes()[static_cast<size_t>(hex)].owner == 0 && c->hexes()[static_cast<size_t>(hex)].claim > 0);
    }
    std::printf("  one man: %d s, a squad: %d s\n", took[0] / C::kTicksPerSecond, took[1] / C::kTicksPerSecond);
    CHECK(took[0] >= C::kBannerWork && took[0] < C::kBannerWork * 3 / 2 && took[1] * 5 < took[0] * 2);  // (the walk there is in both)
}

TEST(land_left_behind_goes_dark_unless_a_banner_flies_over_it) {
    for (const bool banner : {false, true}) {
        auto c = war();
        int32_t x, y;
        CHECK(openGround(*c, x, y));
        const uint32_t id = host(*c, 0, x, y, {T::HeavyInfantry});
        if (banner) CHECK(raiseWith(*c, id, 12, x + 8000, y, C::kTicksPerDay) > 0);
        else for (int t = 0; t < 60; ++t) c->step();
        const float fx = static_cast<float>(x) / 1000, fy = static_cast<float>(y) / 1000;
        CHECK(c->sightAt(0, fx, fy) == C::Sight::Seen);
        ConquestOrders::begone(*c, id);
        for (int t = 0; t < C::kTicksPerDay / 2; ++t) c->step();
        CHECK(c->sightAt(0, fx, fy) == (banner ? C::Sight::Seen : C::Sight::Known));
        // Saved and carried on alike.
        std::string why;
        const std::unique_ptr<C> b = C::load(continent(), c->save(), &why);
        CHECK(b != nullptr);
        if (b) CHECK(b->landBanners().size() == c->landBanners().size() && b->save() == c->save());
        for (int t = 0; t < C::kTicksPerDay * 2 / 3; ++t) c->step();
        CHECK(c->sightAt(0, fx, fy) == (banner ? C::Sight::Seen : C::Sight::Dark));
    }
}

TEST(a_foe_pulls_down_a_banner_nobody_guards) {
    auto c = war();
    int32_t x, y;
    CHECK(openGround(*c, x, y));
    const uint32_t id = host(*c, 0, x, y, {T::HeavyInfantry});
    CHECK(raiseWith(*c, id, 12, x + 8000, y, C::kTicksPerDay) > 0);
    ConquestOrders::begone(*c, id);
    std::string why;
    CHECK(!c->canRaiseBanner(0, x + 8000, y, &why) && !why.empty() && !c->canRaiseBanner(1, x + 8000, y));
    host(*c, 1, x + 8000, y, {T::HeavyInfantry});
    for (int t = 0; t < 30 * C::kTicksPerSecond; ++t) c->step();
    CHECK(c->landBanners().empty() && c->canRaiseBanner(1, x + 8000, y));
}

TEST(no_banner_is_raised_in_the_water_or_over_a_town) {
    auto c = war();
    int32_t x, y;
    if (openGround(*c, x, y)) {
        CHECK(c->canRaiseBanner(0, x, y));
        ConquestOrders::gold(*c, 0) = C::kBannerPrice - 1;
        CHECK(!c->canRaiseBanner(0, x, y));
        ConquestOrders::gold(*c, 0) = C::kBannerPrice;
        const uint32_t id = host(*c, 0, x, y, {T::HeavyInfantry});
        raiseWith(*c, id, 12, x + 8000, y, 300);
        CHECK(c->sides()[0].gold == 0 && c->landBanners().size() == 1);
    }
    const auto& t = continent().cities().front().pos;
    std::string why;
    CHECK(!c->canRaiseBanner(0, static_cast<int32_t>(t.x.toDouble() * 1000), static_cast<int32_t>(t.y.toDouble() * 1000), &why));
    CHECK(!c->canRaiseBanner(0, 2000, 2000, &why) && !c->canRaiseBanner(0, -5, 0, &why));
}

TEST(a_computers_lord_alone_under_arrows_does_not_stand_there) {
    auto c = war(false);
    int32_t x, y;
    CHECK(openGround(*c, x, y));
    // Two bodies of bowmen, too many for him, and he in their range with nobody near him.
    const uint32_t bows = host(*c, 0, x, y, {T::Archers, T::Archers});
    const uint32_t lord = host(*c, 1, x + 60000, y, {T::Hero});
    c->step();
    const auto far = [&] {
        const std::vector<uint32_t> men = menOf(*c, lord);
        if (men.empty()) return -1.0;
        const Vec3 p = c->world()->findUnit(men.front())->pos + ConquestOrders::origin(*c);
        return std::hypot(p.x.toDouble() - x / 1000.0, p.y.toDouble() - y / 1000.0);
    };
    CHECK(far() > 50);
    double most = 0;
    for (int s = 0; s < 40 && far() >= 0; ++s) {
        for (const uint32_t u : menOf(*c, bows)) {
            if (menOf(*c, lord).empty() || far() > unitStats(T::Archers).ranged.maxRange.toDouble()) break;
            C::Order o;
            o.kind = C::Order::Kind::Command, o.side = 0;
            o.command.player = 0, o.command.unit = u, o.command.type = s % 4 ? Command::Type::Stop : Command::Type::AttackUnit, o.command.targetUnit = menOf(*c, lord).front();
            if (s % 4 == 0) c->submit(o);
        }
        for (int t = 0; t < C::kTicksPerSecond; ++t) c->step();
        most = std::max(most, far());
    }
    std::printf("  he got %.0f m off, and is %s\n", most, far() < 0 ? "dead" : "alive");
    CHECK(most > 85);
}

TEST(a_big_man_between_two_trunks_goes_round_them) {
    constexpr int32_t kCells = 32;
    const auto tree = [](int32_t dx10, int32_t dy10) {
        Obstacle o;
        o.kind = Obstacle::Kind::Pine;
        o.pos = {Fixed::fromInt(60) + Fixed::fromRatio(dx10, 10), Fixed::fromInt(60) + Fixed::fromRatio(dy10, 10), Fixed::zero()};
        o.radius = Fixed::fromRatio(2, 5), o.height = Fixed::fromInt(9), o.solid = true;
        return o;
    };
    // A cup of trunks across his way, open only behind him: each gap too narrow for him.
    const std::vector<Obstacle> wood{tree(0, 0), tree(-4, 16), tree(-4, -16), tree(-16, 28), tree(-16, -28), tree(-30, 32), tree(-30, -32)};
    WorldConfig cfg;
    cfg.region = std::make_shared<const Region>(Region::fromGround(kCells, std::vector<Ground>(kCells * kCells, Ground::Plains), std::vector<Fixed>((kCells + 1) * (kCells + 1), Fixed::zero()), wood));
    for (const T type : {T::Minotaurs, T::HeavyInfantry}) {
        World w(cfg);
        const EntityId id = w.spawnUnit(0, {Fixed::fromInt(50), Fixed::fromInt(60), Fixed::zero()}, {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(type));
        const Command go{0, id, Command::Type::Move, {Fixed::fromInt(72), Fixed::fromInt(60), Fixed::zero()}};
        w.step({&go, 1});
        int32_t t = 0;
        while (t < 40 * kTicksPerSecond && (w.findUnit(id)->pos.x < Fixed::fromInt(70))) w.step({}), ++t;
        std::printf("  %s: %d s\n", unitTypeName(type), t / kTicksPerSecond);
        CHECK(t < 35 * kTicksPerSecond);
    }
}

TEST(men_of_a_small_band_hold_when_they_are_outnumbered) {
    // Eight foot of the player's and twenty-four of a foe's, in a field: how many run, and when the first does.
    int32_t firstRun[2] = {-1, -1}, ran[2] = {0, 0}, fell[2] = {0, 0};
    for (const int stout : {0, 1}) {
        WorldConfig cfg;
        cfg.stout = stout != 0;
        cfg.seed = 5;
        World w(cfg);
        std::vector<EntityId> ours;
        const auto line = [&](PlayerId side, int32_t n, int32_t x, int32_t face) {
            for (int32_t k = 0; k < n; ++k) {
                const EntityId id = w.spawnUnit(side, {Fixed::fromInt(x - face * (k / 12) * 2), Fixed::fromInt(60 + k % 12 * 2), Fixed::zero()}, {Fixed::fromInt(face), Fixed::zero(), Fixed::zero()}, unitStats(T::HeavyInfantry));
                if (side == 0) ours.push_back(id);
            }
        };
        line(0, 8, 60, 1);
        line(1, 24, 72, -1);
        std::vector<Command> go;
        for (const Unit& u : w.units())
            if (u.owner == 1) go.push_back({1, u.id, Command::Type::AttackUnit, {}, {}}), go.back().targetUnit = ours[u.id % ours.size()];
        w.step(go);
        std::vector<uint8_t> broke(ours.size(), 0);
        for (int32_t t = 0; t < 60 * kTicksPerSecond; ++t) {
            w.step({});
            for (size_t k = 0; k < ours.size(); ++k)
                if (const Unit* u = w.findUnit(ours[k]); u && u->routed && !broke[k]) {
                    broke[k] = 1;
                    if (firstRun[stout] < 0) firstRun[stout] = t / kTicksPerSecond;
                }
        }
        for (size_t k = 0; k < ours.size(); ++k) ran[stout] += broke[k], fell[stout] += !w.findUnit(ours[k]) || !w.findUnit(ours[k])->alive();
    }
    std::printf("  eight against twenty-four: before %d ran (the first at %d s), %d fell; now %d ran (at %d s), %d fell\n", ran[0], firstRun[0], fell[0], ran[1], firstRun[1], fell[1]);
    CHECK(ran[0] >= 6 && ran[1] * 2 <= ran[0]);
}

TEST(a_lord_with_no_town_and_no_hero_is_out_of_the_war_at_once) {
    // The last town gone and the lord dead: the war is over for him there and then, not at the next dawn, and not while a
    // few of his men still stand in a field (Conquest::endRealms). With his lord alive he fights on, and is told so.
    auto c = war();
    const auto town = [&] {
        for (size_t i = 0; i < c->cities().size(); ++i)
            if (c->cities()[i].owner == C::kNeutral && !continent().cities()[i].walled) return static_cast<int32_t>(i);
        return -1;
    }();
    CHECK(town >= 0);
    if (town < 0) return;
    for (int k = 0; k < 20; ++k) c->step();
    CHECK(c->sides()[0].alive && c->winner() == 0);  // (landed, no town yet, his lord with him)
    ConquestOrders::transfer(*c, town, 0);
    ConquestOrders::transfer(*c, town, 1);
    const auto told = [&](const char* what) { return std::any_of(c->deeds().begin(), c->deeds().end(), [&](const C::Deed& d) { return d.side == 0 && d.text.find(what) != std::string::npos; }); };
    CHECK(told("Our last town has fallen"));
    for (int k = 0; k < 40; ++k) c->step();
    CHECK(c->sides()[0].alive && c->winner() == 0);
    for (const C::Stack& s : c->stacks())
        if (s.owner == 0)
            for (const Army& a : s.armies)
                if (a.hero())
                    for (const Man& m : a.men)
                        if (m.unit) const_cast<Unit*>(c->world()->findUnit(m.unit))->hp = 0;
    int steps = 0;
    while (c->sides()[0].alive && ++steps < 120) c->step();
    std::printf("  out of the war %d ticks after his lord fell\n", steps);
    CHECK(steps < 60 && !c->sides()[0].alive);
    CHECK(c->winner() == 2 && told("the war is over for us"));
    CHECK(std::none_of(c->stacks().begin(), c->stacks().end(), [](const C::Stack& s) { return s.owner == 0; }));
}

TEST(nobody_stands_in_a_raised_banner) {
    auto c = war();
    int32_t x, y;
    CHECK(openGround(*c, x, y));
    const uint32_t id = host(*c, 0, x, y, {T::HeavyInfantry});
    CHECK(raiseWith(*c, id, 12, x + 8000, y, C::kTicksPerDay) > 0);
    // Every man of them sent to the very foot of the pole, and then clean across it.
    const Vec3 o = c->world()->region()->origin();
    const Vec3 pole{Fixed::fromRatio(x + 8000, 1000) - o.x, Fixed::fromRatio(y, 1000) - o.y, Fixed::zero()};
    const std::vector<uint32_t> men = menOf(*c, id);
    Fixed nearest = Fixed::fromInt(1000);
    for (const int leg : {0, 1}) {
        for (const uint32_t man : men) {
            C::Order go;
            go.kind = C::Order::Kind::Command, go.side = 0;
            go.command.player = 0, go.command.unit = man, go.command.type = Command::Type::Move;
            go.command.target = pole + Vec3{Fixed::fromInt(leg * 12), Fixed::zero(), Fixed::zero()};
            c->submit(go);
        }
        for (int t = 0; t < 12 * kTicksPerSecond; ++t) {
            c->step();
            for (const uint32_t man : men)
                if (const Unit* u = c->world()->findUnit(man); u && u->alive()) nearest = min(nearest, (u->pos - pole).flat().length() - u->stats.radius);
        }
    }
    int past = 0;
    for (const uint32_t man : men)
        if (const Unit* u = c->world()->findUnit(man)) past += u->pos.x > pole.x + Fixed::fromInt(5);
    std::printf("  the nearest came %.2f m from the middle of the pole; %d of %zu got past it\n", nearest.toDouble(), past, men.size());
    CHECK(nearest > Fixed::fromRatio(1, 5));
    CHECK(past == static_cast<int>(men.size()));
}
