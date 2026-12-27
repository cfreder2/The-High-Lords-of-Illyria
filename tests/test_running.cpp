// Running (World::breaksIntoRun): sent at a run he runs until he is blown, then walks until he has his wind back; he runs
// the last of the way to his foe of himself; nobody runs for ever, the dead not at all, and no two are quite alike.

#include <algorithm>
#include <vector>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Vec3 at(int x, int y) { return {Fixed::fromInt(x), Fixed::fromInt(y), Fixed::zero()}; }

EntityId man(World& w, UnitType type, int owner, int x, int y) {
    return w.spawnUnit(static_cast<PlayerId>(owner), at(x, y), {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(type));
}

Command go(EntityId id, int owner, int x, int y, bool run) {
    Command c{static_cast<PlayerId>(owner), id, Command::Type::Move, at(x, y)};
    c.run = run;
    return c;
}

double x(const World& w, EntityId id) { return w.findUnit(id)->pos.x.toDouble(); }

}  // namespace

TEST(a_man_sent_at_a_run_runs_until_he_is_blown_then_walks) {
    World w{WorldConfig{}};
    const EntityId fast = man(w, UnitType::LightInfantry, 0, 0, 0), slow = man(w, UnitType::LightInfantry, 0, 0, 20);
    std::vector<Command> orders{go(fast, 0, 400, 0, true), go(slow, 0, 400, 20, false)};
    w.step(orders);
    for (int t = 0; t < 5 * kTicksPerSecond; ++t) w.step({});
    CHECK(w.findUnit(fast)->running);
    CHECK(!w.findUnit(slow)->running);
    CHECK(x(w, fast) > 1.4 * x(w, slow));
    CHECK(w.findUnit(fast)->windShare() < Fixed::fromRatio(7, 10));
    CHECK(w.findUnit(slow)->windShare() == Fixed::one());
    // Within a quarter of a minute he has run himself out, and goes at his own pace again.
    int walked = 0, ran = 0, spells = 0;
    bool before = true;
    for (int t = 0; t < 60 * kTicksPerSecond; ++t) {
        w.step({});
        const bool now = w.findUnit(fast)->running;
        ++(now ? ran : walked);
        spells += now && !before;
        before = now;
    }
    CHECK(walked > ran);  // (more of it walked than run)
    CHECK(spells >= 1 && spells <= 6);  // a second wind, and no stuttering between the two
}

TEST(wind_comes_back_faster_standing_than_walking) {
    World w{WorldConfig{}};
    const EntityId a = man(w, UnitType::HeavyInfantry, 0, 0, 0), b = man(w, UnitType::HeavyInfantry, 0, 0, 20);
    std::vector<Command> orders{go(a, 0, 300, 0, true), go(b, 0, 300, 20, true)};
    w.step(orders);
    for (int t = 0; t < 4 * kTicksPerSecond; ++t) w.step({});
    std::vector<Command> next{Command{0, a, Command::Type::Stop, {}}, go(b, 0, 300, 20, false)};
    w.step(next);
    const Fixed a0 = w.findUnit(a)->windShare(), b0 = w.findUnit(b)->windShare();
    for (int t = 0; t < 4 * kTicksPerSecond; ++t) w.step({});
    const Fixed rested = w.findUnit(a)->windShare() - a0, walked = w.findUnit(b)->windShare() - b0;
    CHECK(rested > walked);
    CHECK(walked > Fixed::zero());
}

TEST(he_runs_the_last_of_the_way_to_his_foe) {
    World w{WorldConfig{}};
    const EntityId a = man(w, UnitType::LightInfantry, 0, 0, 0), b = man(w, UnitType::HeavyInfantry, 1, 16, 0);
    bool ran = false, ranInReach = false;
    for (int t = 0; t < 8 * kTicksPerSecond && w.findUnit(a)->alive(); ++t) {
        w.step({});
        const Unit& u = *w.findUnit(a);
        ran |= u.running;
        ranInReach |= u.running && u.engaged;
    }
    CHECK(ran);
    CHECK(!ranInReach);
    CHECK(w.findUnit(b)->hp < w.findUnit(b)->stats.maxHp || !w.findUnit(a)->alive());
}

TEST(the_dead_do_not_run_and_horse_have_their_own_pace) {
    World w{WorldConfig{}};
    for (const UnitType t : {UnitType::Undead, UnitType::Wizards, UnitType::HeavyCavalry, UnitType::Elephants}) {
        const EntityId id = man(w, t, 0, 0, 30 * static_cast<int>(t));
        std::vector<Command> orders{go(id, 0, 200, 30 * static_cast<int>(t), true)};
        w.step(orders);
        for (int k = 0; k < kTicksPerSecond; ++k) w.step({});
        CHECK(!w.findUnit(id)->running);
        CHECK(w.findUnit(id)->windShare() == Fixed::one());
    }
}

TEST(no_two_men_run_alike) {
    World w{WorldConfig{}};
    std::vector<EntityId> men;
    std::vector<Command> orders;
    for (int k = 0; k < 12; ++k) men.push_back(man(w, UnitType::Archers, 0, 0, 10 * k)), orders.push_back(go(men.back(), 0, 300, 10 * k, true));
    w.step(orders);
    for (int t = 0; t < 6 * kTicksPerSecond; ++t) w.step({});
    double lo = 1e9, hi = 0;
    for (const EntityId id : men) lo = std::min(lo, x(w, id)), hi = std::max(hi, x(w, id));
    CHECK(hi - lo > 0.5);
    CHECK(hi - lo < 4);
}
