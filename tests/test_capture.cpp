// Raising a banner (engine/sim/src/conquest_capture.cpp): a town changes hands
// only when the victors' banner has risen over it while they hold it; and
// the siege battle's capture point (game/src/battle_capture.cpp).
#include <cstdio>
#include <memory>
#include <string>

#include "illyria/game/battle.h"
#include "illyria/game/owner_look.h"
#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// A conquest where nobody moves but by our orders.
Conquest still(uint64_t seed) {
    Conquest c(continent(), seed);
    for (uint8_t s = 0; s < Continent::kFactionCount; ++s) c.setHuman(s, true);
    return c;
}

// The neutral town of the lowest walls nearest side 0's capital.
int32_t nearTown(const Conquest& c) {
    int32_t home = -1;
    for (size_t i = 0; i < c.cities().size(); ++i)
        if (c.cities()[i].owner == 0) home = static_cast<int32_t>(i);
    const Conquest::CityState& h = c.cities()[static_cast<size_t>(home)];
    int32_t best = -1, bestD = 1 << 30;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& t = c.cities()[i];
        const int32_t d = std::abs(t.cx - h.cx) + std::abs(t.cy - h.cy) + 1000 * (t.defense - 3);
        if (t.owner == Conquest::kNeutral && d < bestD) {
            bestD = d;
            best = static_cast<int32_t>(i);
        }
    }
    return best;
}

// A stack of side 0 one step from the town, ordered into it: from open
// ground if there is any (a quick step in and out). 0 if no cell fits.
uint32_t besiege(Conquest& c, int32_t city, const std::vector<UnitType>& types, int32_t* fromX = nullptr, int32_t* fromY = nullptr) {
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(city)];
    for (int pass = 0; pass < 2; ++pass)
    for (int32_t dy = -1; dy <= 1; ++dy)
        for (int32_t dx = -1; dx <= 1; ++dx) {
            const int32_t x = t.cx + dx, y = t.cy + dy;
            if ((dx == 0 && dy == 0) || c.terrainAt(x, y) == Lay::Water || c.terrainAt(x, y) == Lay::Mountain || c.cityAt(x, y) >= 0) continue;
            if (pass == 0 && c.terrainAt(x, y) != Lay::Plain && c.terrainAt(x, y) != Lay::Road) continue;
            const uint32_t id = c.raise(0, x, y, types);
            if (ConquestOrders::move(c, id, t.cx, t.cy) && c.findStack(id)->path.size() == 1) {
                if (fromX) *fromX = x;
                if (fromY) *fromY = y;
                return id;
            }
            for (const Army& a : std::vector<Army>(c.findStack(id)->armies)) ConquestOrders::disband(c, id, a.id);
        }
    return 0;
}

// Side 1's capital with nobody to hold it: every army but the hero's disbanded, and the hero's stack
// sent off. The index of the city. (It is his seat: a banner climbs over it at a third of the pace,
// Conquest::kSeatBannerSlow, and his realm falls with it.)
int32_t emptyCapital(Conquest& c) {
    int32_t cap = -1;
    for (size_t i = 0; i < c.cities().size(); ++i)
        if (c.cities()[i].owner == 1) cap = static_cast<int32_t>(i);
    for (const Conquest::Stack& s : std::vector<Conquest::Stack>(c.stacks()))
        if (s.owner == 1)
            for (const Army& a : s.armies) ConquestOrders::disband(c, s.id, a.id);
    // Heroes cannot be disbanded: send the hero's stack off a little way.
    for (const Conquest::Stack& s : std::vector<Conquest::Stack>(c.stacks()))
        if (s.owner == 1 && !s.armies.empty()) {
            const Conquest::CityState& t = c.cities()[static_cast<size_t>(cap)];
            bool sent = false;
            for (int32_t r = 8; r < 24 && !sent; ++r)
                for (const auto& d : {std::make_pair(r, 0), std::make_pair(-r, 0), std::make_pair(0, r), std::make_pair(0, -r)}) {
                    const int32_t x = t.cx + d.first, y = t.cy + d.second;
                    if (x < 0 || y < 0 || x >= c.width() || y >= c.height() || c.cityAt(x, y) >= 0) continue;
                    if (ConquestOrders::move(c, s.id, x, y)) {
                        sent = true;
                        break;
                    }
                }
        }
    // A day for him to be well away (a stack within a long bowshot of another wakes to fight it).
    for (int k = 0; k < Conquest::kTicksPerDay; ++k) c.step();
    return cap;
}

// A stack of side 0 raised on open ground two cells from the town, with a way in; its id, and where it stands.
uint32_t raiseNear(Conquest& c, int32_t city, const std::vector<UnitType>& types, int32_t* fromX = nullptr, int32_t* fromY = nullptr) {
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(city)];
    for (int32_t r = 2; r <= 3; ++r)
        for (int32_t dy = -r; dy <= r; ++dy)
            for (int32_t dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                const int32_t x = t.cx + dx, y = t.cy + dy;
                if (x < 0 || y < 0 || x >= c.width() || y >= c.height() || c.cityAt(x, y) >= 0) continue;
                if (c.terrainAt(x, y) != Lay::Plain && c.terrainAt(x, y) != Lay::Road) continue;
                const uint32_t id = c.raise(0, x, y, types);
                if (ConquestOrders::move(c, id, t.cx, t.cy)) {
                    if (fromX) *fromX = x;
                    if (fromY) *fromY = y;
                    return id;
                }
                for (const Army& a : std::vector<Army>(c.findStack(id)->armies)) ConquestOrders::disband(c, id, a.id);
            }
    return 0;
}

// Ticks until the town is ours (or `most`).
int32_t untilTaken(Conquest& c, int32_t city, int32_t most = Conquest::kSeatBannerSlow * Conquest::kTicksPerDay) {
    int32_t t = 0;
    while (t < most && c.cities()[static_cast<size_t>(city)].owner != 0) {
        c.step();
        ++t;
    }
    return t;
}

// Orders the stack in and times the banner: from the moment it goes up (it may already be rising before the stack
// has marched in) to the town's fall; -1 if either does not happen in four days.
int32_t bannerTime(Conquest& c, uint32_t id, int32_t city) {
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(city)];
    if (!id || !ConquestOrders::move(c, id, t.cx, t.cy)) return -1;
    int32_t first = -1, taken = -1;
    for (int32_t k = 0; k < 4 * Conquest::kTicksPerDay; ++k) {
        if (first < 0 && t.banner != Conquest::kNeutral) first = k;
        if (t.owner == 0) {
            taken = k;
            break;
        }
        c.step();
    }
    return first < 0 || taken < 0 ? -1 : taken - first;
}
}  // namespace

TEST(a_town_is_taken_only_when_the_banner_has_risen) {
    Conquest c = still(3);
    const int32_t town = emptyCapital(c);
    const UnitType hc = UnitType::HeavyCavalry;
    const uint32_t id = raiseNear(c, town, {hc, hc, hc, hc, hc, hc});
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(town)];
    CHECK(t.owner == 1);  // nobody held it, and it is not ours until the banner is up
    const int32_t armies = static_cast<int32_t>(c.findStack(id)->armies.size());
    const int32_t ticks = bannerTime(c, id, town);
    std::printf("  %s: %d armies raised the banner in %d ticks (%.1f hours)\n", continent().cities()[static_cast<size_t>(town)].name.c_str(), armies,
                ticks, ticks * 24.0 / Conquest::kTicksPerDay);
    CHECK(t.owner == 0);
    CHECK(t.banner == Conquest::kNeutral);
    // Kept up by the armies standing there: the full banner over (2 + armies) a tick, seen every half second; over a seat, a third of that.
    const int32_t whole = Conquest::kSeatBannerSlow * Conquest::kBannerFull / (Conquest::kBannerBase + armies);
    // (The men come in through the gate one after another, and the banner counts armies with a man inside the wall. Was
    // within a third of `whole` either way, 2895 ticks, before a seat's outer doors were iron-bound (three times a plain
    // gate's strength) with a barrier on each causeway: the squads that go round to the other door are a day longer at
    // it, 4350 ticks, with nobody on the walls.)
    CHECK(ticks >= whole - whole / 3 - 2 * Conquest::kThinkTicks && ticks <= whole * 5 / 2);
    bool news = false;
    for (const Conquest::Deed& d : c.deeds()) news = news || (d.side == 0 && d.text.find("Our banner flies over") != std::string::npos);
    CHECK(news);
    CHECK(c.fights().size() == 1 && c.fights().back().city == town);
}

TEST(more_troops_raise_the_banner_faster) {
    const auto raiseWith = [](int extra) {
        Conquest c = still(3);
        const int32_t town = emptyCapital(c);
        std::vector<UnitType> types{UnitType::Dragons};
        for (int k = 0; k < extra; ++k) types.push_back(UnitType::HeavyCavalry);
        return bannerTime(c, raiseNear(c, town, types), town);
    };
    const int32_t one = raiseWith(0), eight = raiseWith(7);
    std::printf("  a lone dragon raises the banner in %d ticks, a full stack in %d\n", one, eight);
    CHECK(one > 0 && eight > 0);
    // (Not eight times as fast: a banner counts the armies with a man inside the wall, and a full stack comes in
    // through the gate one after another, where the dragon flies straight in.)
    CHECK(one * 2 >= eight * 3);
    CHECK(one <= 2 * Conquest::kTicksPerDay);  // a seat: a day and a half for one army (an ordinary town: half a day)
}

TEST(a_banner_does_not_rise_while_the_towns_men_stand_in_it) {
    // Storm a neutral town: from one look to the next, with a man of the garrison standing in it at both, the banner
    // neither goes up nor climbs.
    Conquest c = still(3);
    const int32_t town = nearTown(c);
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(town)];
    const Continent::City& city = continent().cities()[static_cast<size_t>(town)];
    const uint32_t id = besiege(c, town, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry});
    CHECK(id != 0);
    CHECK(!city.walled);  // (Silverdale, a village: "in it" is its pad and the ten metres about it, conquest_capture.cpp)
    // (Was: at every look with the banner up and a man of the garrison alive within 40 m of the middle, its progress is
    // nothing. That is the rule only while the garrison never leaves. Its broken men run out of the village and come
    // back, and the rule for men who come into a town under a banner is that it stops climbing, or comes down, not that
    // it falls to nothing (bannerStep): here three of them walk back to the pad's edge with the banner at 945 and it
    // stands at 945. Whether any does is the battle's dice, and the test was red in about half of the builds since
    // 11-15 00:06 with no change to the banner. And 40 m is the edge itself: a man there is in the town by one measure
    // and out of it by the other. A man within five metres inside the edge at two looks running was in it for the
    // banner's own look between them.)
    const float in = static_cast<float>(city.radius.toDouble()) + 5.0f;
    std::vector<Conquest::Soldier> men;
    bool raised = false, never = true, wasIn = false;
    uint8_t wasBanner = t.banner;
    int32_t wasProgress = t.bannerProgress, looksHeld = 0;
    for (int k = 0; k < Conquest::kTicksPerDay * 4 && t.owner != 0; ++k) {
        c.step();
        if (k % Conquest::kThinkTicks) continue;
        raised = raised || t.banner == 0;
        bool isIn = false;
        c.soldiers(0, men);
        for (const Conquest::Soldier& m : men) {
            const float dx = m.x - static_cast<float>(city.pos.x.toDouble()), dy = m.y - static_cast<float>(city.pos.y.toDouble());
            isIn = isIn || (m.owner == Conquest::kNeutral && m.alive && dx * dx + dy * dy < in * in);
        }
        if (wasIn && isIn) {
            ++looksHeld;
            never = never && !(wasBanner != 0 && t.banner == 0);  // it did not go up
            never = never && !(wasBanner == 0 && t.banner == 0 && t.bannerProgress > wasProgress);  // nor climb
        }
        wasIn = isIn, wasBanner = t.banner, wasProgress = t.bannerProgress;
    }
    CHECK(never);
    CHECK(looksHeld > 10);  // (the garrison did stand in it: the test measured something)
    std::printf("  banner rose over %s: %s, owner %d; %d looks with the garrison in it\n", city.name.c_str(), raised ? "yes" : "no", t.owner, looksHeld);
}

TEST(leaving_the_town_abandons_the_banner) {
    Conquest c = still(3);
    const int32_t town = emptyCapital(c);
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(town)];
    const UnitType hc = UnitType::HeavyCavalry;
    int32_t fx = 0, fy = 0;
    const uint32_t id = raiseNear(c, town, {hc, hc, hc}, &fx, &fy);
    CHECK(ConquestOrders::move(c, id, t.cx, t.cy));
    // (the men funnel in through the gate: the banner goes up when the first are in the courtyard, before the middle of them)
    // (They must first get in. Was within a day: the doors of an emptied seat were a plain gate's, 2000 points, down in
    // 3000 ticks under three squads of horse. A seat has outworks since 616a04c, which bar horse from everything but the
    // causeway, and its outer doors are iron-bound since c83658c, three times a plain gate's: 6000 points, down after
    // 9660 ticks, two days and two thirds, with nobody on the walls. Four days are allowed.)
    int32_t in = 0;
    for (; in < 4 * Conquest::kTicksPerDay && t.bannerProgress == 0; ++in) c.step();
    std::printf("  the banner began to climb after %d ticks (a day is %d)\n", in, Conquest::kTicksPerDay);
    CHECK(t.bannerProgress > 0);
    CHECK(ConquestOrders::move(c, id, fx, fy));
    for (int k = 0; k < Conquest::kTicksPerDay && (c.findStack(id)->cx != fx || c.findStack(id)->cy != fy); ++k) c.step();
    for (int k = 0; k < 2 * Conquest::kThinkTicks; ++k) c.step();
    CHECK(t.banner == Conquest::kNeutral);
    CHECK(t.bannerProgress == 0);
    CHECK(t.owner == 1);
    // Marching back in: nobody defends it now, so the banner starts again from nothing.
    CHECK(ConquestOrders::move(c, id, t.cx, t.cy));
    for (int k = 0; k < Conquest::kTicksPerDay && t.banner == Conquest::kNeutral; ++k) c.step();
    CHECK(t.banner == 0);
    CHECK(untilTaken(c, town) < 2 * Conquest::kTicksPerDay);
}

TEST(a_town_being_taken_trains_nothing) {
    // Side 1's capital, emptied, with side 0 raising its banner in it.
    Conquest c = still(4);
    const int32_t cap = emptyCapital(c);
    ConquestOrders::produce(c, cap, 0);
    const UnitType hc = UnitType::HeavyCavalry;
    const uint32_t id = raiseNear(c, cap, {hc, hc, hc, hc, hc, hc, hc, hc});
    CHECK(ConquestOrders::move(c, id, c.cities()[static_cast<size_t>(cap)].cx, c.cities()[static_cast<size_t>(cap)].cy));
    for (int t = 0; t < Conquest::kTicksPerDay && c.cities()[static_cast<size_t>(cap)].banner != 0; ++t) c.step();
    const Conquest::CityState& t = c.cities()[static_cast<size_t>(cap)];
    CHECK(t.banner == 0);
    CHECK(t.owner == 1);
    CHECK(c.defendersAt(0, t.cx, t.cy).empty());  // nobody of theirs appeared in it
    const int32_t gold = c.sides()[1].gold;
    untilTaken(c, cap);
    CHECK(t.owner == 0);
    CHECK(c.sides()[1].gold <= gold);  // the treasury's share went with it
}

TEST(banners_are_deterministic) {
    const auto run = [] {
        Conquest c(continent(), 9);
        for (uint8_t s = 0; s < Continent::kFactionCount; ++s) c.setHuman(s, true);
        const int32_t town = emptyCapital(c);
        const UnitType hc = UnitType::HeavyCavalry;
        const uint32_t id = raiseNear(c, town, {hc, hc, hc, hc});
        ConquestOrders::move(c, id, c.cities()[static_cast<size_t>(town)].cx, c.cities()[static_cast<size_t>(town)].cy);
        // (Was a day at the most before a seat's outer doors were iron-bound, three times a plain gate's strength, with
        // a barrier on each causeway: four squads of horse are more than a day at an empty seat's doors now.)
        for (int k = 0; k < 4 * Conquest::kTicksPerDay && c.cities()[static_cast<size_t>(town)].bannerProgress == 0; ++k) c.step();
        for (int k = 0; k < 40; ++k) c.step();
        return std::make_pair(c.checksum(), c.cities()[static_cast<size_t>(town)].bannerProgress);
    };
    const auto a = run(), b = run();
    CHECK(a == b);
    CHECK(a.second > 0);
}

// ---------------------------------------------------------------- the 3D capture point

namespace {
using illyria::game::CapturePoint;
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};

// Soldiers who stand still where they are put.
UnitStats statue() {
    UnitStats s = unitStats(UnitType::LightInfantry);
    s.aggroRange = Fixed::zero();
    return s;
}
}  // namespace

TEST(the_flag_climbs_only_while_no_defender_holds_the_ground) {
    // Review 3, item 7: a capital fell in nine seconds with 95 of its 142 defenders alive, because six men at the pole
    // outnumbered two. Now one unbroken defender on the ground stops the flag, however many stand at the pole.
    World w(WorldConfig{});
    CapturePoint cap;
    cap.place({m(50), m(50), m(0)}, 1, 0);
    for (int k = 0; k < 6; ++k) w.spawnUnit(0, {m(46 + k), m(48), m(0)}, kEast, statue());
    std::vector<EntityId> def;
    for (int k = 0; k < 2; ++k) def.push_back(w.spawnUnit(1, {m(48 + k), m(53), m(0)}, kEast, statue()));
    w.spawnUnit(1, {m(80), m(50), m(0)}, kEast, statue());  // one far off: he does not count
    w.step({});
    for (int t = 0; t < 100; ++t) cap.step(w);
    CHECK(cap.attackersIn() == 6 && cap.defendersIn() == 2);
    CHECK(cap.blocked());
    CHECK(cap.progress() == 0);
    // One of the two breaks and the other falls: nobody holds it, and it climbs 1 + 6 / 4 a tick.
    const_cast<Unit&>(*w.findUnit(def[0])).routed = true;
    const_cast<Unit&>(*w.findUnit(def[1])).hp = 0;
    cap.step(w);
    CHECK(!cap.blocked() && cap.defendersIn() == 0);
    CHECK(cap.progress() == CapturePoint::kBase + 6 / CapturePoint::kMenPerPoint);
    int ticks = 1;
    while (!cap.taken() && ticks < 2000) {
        cap.step(w);
        ++ticks;
    }
    std::printf("  six at the pole, nobody holding it: the courtyard is taken in %.1f s\n", ticks / 30.0);
    CHECK(cap.taken());
    CHECK(ticks == CapturePoint::kFull / (CapturePoint::kBase + 6 / CapturePoint::kMenPerPoint));
    // (No town falls in under ten seconds, whatever the crowd at the pole.)
    CHECK(CapturePoint::kFull / (CapturePoint::kBase + CapturePoint::kMostMen / CapturePoint::kMenPerPoint) >= 10 * kTicksPerSecond);
}

TEST(the_flag_stays_where_it_is_while_they_fight_for_it_and_sinks_when_the_attackers_leave) {
    World w(WorldConfig{});
    CapturePoint cap;
    cap.place({m(50), m(50), m(0)}, 1, 0);
    std::vector<EntityId> att;
    for (int k = 0; k < 4; ++k) att.push_back(w.spawnUnit(0, {m(46 + k), m(48), m(0)}, kEast, statue()));
    w.step({});
    for (int t = 0; t < 50; ++t) cap.step(w);
    const int32_t up = cap.progress();
    CHECK(up == 50 * (CapturePoint::kBase + 4 / CapturePoint::kMenPerPoint));
    // A defender comes back to the ground: held, neither up nor down, though four stand against one.
    const EntityId back = w.spawnUnit(1, {m(50), m(55), m(0)}, kEast, statue());
    w.step({});
    for (int t = 0; t < 50; ++t) cap.step(w);
    CHECK(cap.progress() == up);
    // The attackers walk off (review 3, item 6: the storm that went home): it sinks a point a tick, to nothing.
    const_cast<Unit&>(*w.findUnit(back)).hp = 0;
    for (EntityId id : att) const_cast<Unit&>(*w.findUnit(id)).pos.x += m(60);
    for (int t = 0; t < 20; ++t) cap.step(w);
    CHECK(cap.progress() == up - 20 * CapturePoint::kBase);
    for (int t = 0; t < 200; ++t) cap.step(w);
    CHECK(cap.progress() == 0 && !cap.taken());
}

TEST(a_second_pole_must_be_taken_after_the_first) {
    // A capital's keep: the courtyard's flag at the top is not the town.
    World w(WorldConfig{});
    CapturePoint cap;
    cap.place({m(50), m(50), m(0)}, 1, 0);
    cap.addStage({m(150), m(50), m(0)}, CapturePoint::kNoRing);
    std::vector<EntityId> att;
    for (int k = 0; k < 8; ++k) att.push_back(w.spawnUnit(0, {m(46 + k), m(48), m(0)}, kEast, statue()));
    const EntityId keeper = w.spawnUnit(1, {m(150), m(52), m(0)}, kEast, statue());  // one man at the keep
    w.step({});
    for (int t = 0; t < 600; ++t) cap.step(w);
    CHECK(cap.stage() == 1);      // the courtyard is theirs (the man at the keep is not on its ground)
    CHECK(!cap.taken());          // ... and the town is not
    CHECK(cap.progress() == 0);
    CHECK((cap.at() - Vec3{m(150), m(50), m(0)}).flat().length() < m(1));
    // To the keep: its one defender holds it against eight, until he falls.
    for (EntityId id : att) const_cast<Unit&>(*w.findUnit(id)).pos.x += m(100);
    for (int t = 0; t < 200; ++t) cap.step(w);
    CHECK(cap.blocked() && cap.progress() == 0 && !cap.taken());
    const_cast<Unit&>(*w.findUnit(keeper)).hp = 0;
    for (int t = 0; t < 600; ++t) cap.step(w);
    CHECK(cap.taken());
}

TEST(a_capitals_keep_is_a_second_pole_behind_the_baileys_doors_and_a_towns_ground_is_inside_its_walls) {
    illyria::game::Battle capital(5, illyria::game::Scenario::Capital);
    const CapturePoint& cap = capital.capturePoint();
    CHECK(cap.stages().size() == 2);
    const Region& rg = capital.region();
    const int outer = cap.stages()[0].ring, inner = cap.stages()[1].ring;
    CHECK(outer >= 0 && inner >= 0 && outer != inner);
    const Rampart& walls = rg.ramparts()[static_cast<size_t>(outer)];
    const Rampart& bailey = rg.ramparts()[static_cast<size_t>(inner)];
    Vec3 pole = cap.stages()[1].at;
    pole.z = capital.world().groundHeight(pole.x, pole.y);
    CHECK(Gate::inside(bailey, pole));
    CHECK(capital.world().standable(pole));
    // The courtyard's ground is the outer ward: not the bailey, not the walks, not the field.
    Vec3 yard = cap.stages()[0].at;
    yard.z = capital.world().groundHeight(yard.x, yard.y);
    CHECK(cap.onGround(capital.world(), yard));
    CHECK(!cap.onGround(capital.world(), pole));
    CHECK(!cap.onGround(capital.world(), walls.embrasures.front().pos));
    CHECK(!cap.onGround(capital.world(), walls.centre + Vec3{m(400), m(0), m(0)}));
    // Its doors are told to the HUD: two in the outer wall and the keep's.
    const std::vector<illyria::game::Battle::SiegeGate> gates = capital.siegeGates();
    CHECK(gates.size() == 3);
    CHECK(std::string(gates.back().name) == "Keep gate" && gates.front().hpPct == 100);
    // A town of one ring has one pole and one gate.
    illyria::game::Battle town(5, illyria::game::Scenario::Siege);
    CHECK(town.capturePoint().stages().size() == 1);
    CHECK(town.siegeGates().size() == 1);
    CHECK(town.siegeLine() == "Take the courtyard");
}

TEST(a_siege_has_a_capture_point_in_the_courtyard) {
    illyria::game::Battle siege(5, illyria::game::Scenario::Siege);
    const CapturePoint& cap = siege.capturePoint();
    CHECK(cap.active());
    CHECK(cap.progress() == 0);
    CHECK(siege.outcome() == 0);
    // In the courtyard: within the town's walls, at its courtyard.
    const Continent::City& town = illyria::game::siegeTown(siege.continent());
    const Vec3 local = town.castle.courtyard - siege.region().origin();
    CHECK(((cap.at() - local).flat()).length() < m(1));
    // Its defenders hold it to begin with.
    siege.advance(0.5);
    CHECK(cap.defendersIn() > 0 && cap.attackersIn() == 0);
    // The open field has none (Oakhaven Ford's is the bare pole on its isle: tests/test_isle.cpp).
    illyria::game::Battle field(5, illyria::game::Scenario::Field);
    CHECK(!field.capturePoint().active());
}

// A town's roofs, flags and cones in its holder's colours (game/include/illyria/game/owner_look.h): one table.
namespace {
float apart(const illyria::game::V3& a, const illyria::game::V3& b) {
    return std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z);
}
bool same(const illyria::game::OwnerLook& a, const illyria::game::OwnerLook& b) { return apart(a.roof, b.roof) + apart(a.flag, b.flag) + apart(a.cone, b.cone) == 0; }
}  // namespace

TEST(each_lord_and_nobody_has_their_own_roof_flag_and_cone_colours) {
    using illyria::game::ownerLook;
    for (uint8_t a = 0; a <= Continent::kFactionCount; ++a)
        for (uint8_t b = a + 1; b <= Continent::kFactionCount; ++b) {
            // (the ninth is nobody's: kNeutral, or any side that does not exist)
            const uint8_t x = a, y = b == Continent::kFactionCount ? Continent::kNeutral : b;
            if (x == Continent::kFactionCount) continue;
            const auto la = ownerLook(x), lb = ownerLook(y);
            if (!(apart(la.roof, lb.roof) > 0.2f)) std::printf("  roofs %d and %d: %.3f\n", x, y, apart(la.roof, lb.roof));
            CHECK(apart(la.roof, lb.roof) > 0.2f);
            CHECK(apart(la.flag, lb.flag) > 0.25f);
            CHECK(apart(la.cone, lb.cone) > 0.1f);
        }
    for (uint8_t s = 0; s < Continent::kFactionCount; ++s) {
        // A lord's flag is his banner's colour and his roof is a shade of it, never lost against grass or sun.
        CHECK(apart(ownerLook(s).flag, illyria::game::factionColor(s)) == 0);
        const auto l = ownerLook(s);
        for (float v : {l.roof.x, l.roof.y, l.roof.z}) CHECK(v >= 0.17f && v <= 0.74f);
        for (float v : {l.cone.x, l.cone.y, l.cone.z}) CHECK(v >= 0.1f);
        CHECK(l.cone.x <= l.roof.x && l.cone.y <= l.roof.y && l.cone.z <= l.roof.z);
    }
    CHECK(same(ownerLook(Continent::kNeutral), ownerLook(200)));
}

TEST(a_towns_colours_follow_its_holder_as_far_as_the_viewer_knows) {
    using namespace illyria::game;
    Conquest c = still(3);
    const int32_t town = emptyCapital(c);
    CHECK(c.cities()[static_cast<size_t>(town)].owner == 1);
    // The holder sees his own town in his own colours; a side that cannot see it has it as nobody's.
    CHECK(c.seesCity(1, town));
    CHECK(same(townLooks(knownOwners(c, 1))[static_cast<size_t>(town)], ownerLook(1)));
    // Through the seam of sight (Conquest::setSight), with side 2 hidden from side 0: its town is nobody's to side 0.
    Conquest war(continent(), 3);
    war.setSight([](uint8_t viewer, uint8_t owner, float, float) { return owner == viewer || owner != 2; });
    int32_t hidden = -1;
    for (size_t i = 0; i < war.cities().size(); ++i)
        if (war.cities()[i].owner == 2) hidden = static_cast<int32_t>(i);
    CHECK(hidden >= 0);
    CHECK(!war.seesCity(0, hidden));
    CHECK(same(townLooks(knownOwners(war, 0))[static_cast<size_t>(hidden)], ownerLook(Continent::kNeutral)));
    CHECK(same(townLooks(knownOwners(war, 2))[static_cast<size_t>(hidden)], ownerLook(2)));
    // Taken by side 0: the town changes from side 1's colours to side 0's, and no other town changes for the viewer
    // that sees both.
    const UnitType hc = UnitType::HeavyCavalry;
    const uint32_t id = raiseNear(c, town, {hc, hc, hc, hc, hc, hc});
    CHECK(bannerTime(c, id, town) > 0);
    CHECK(c.cities()[static_cast<size_t>(town)].owner == 0);
    CHECK(c.seesCity(0, town));
    const std::vector<OwnerLook> after = townLooks(knownOwners(c, 0));
    CHECK(same(after[static_cast<size_t>(town)], ownerLook(0)));
    CHECK(!same(after[static_cast<size_t>(town)], ownerLook(1)));
    CHECK(same(townLooks(knownOwners(c, 1))[static_cast<size_t>(town)], ownerLook(0)) || !c.seesCity(1, town));
}
