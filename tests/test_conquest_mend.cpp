// Wounds close in a man's own town and at a town's well (engine/sim/src/conquest_mend.cpp), and men go up watchtowers
// (world_works.cpp) when told to.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// A squad of one side in the first neutral town with a well, its garrison gone, every man of it hurt; -1: none.
int32_t hurtInTown(Conquest& c, bool own, uint32_t& stack) {
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& t = c.cities()[i];
        Vec3 well;
        bool held = t.owner != Conquest::kNeutral || !continent().wellOf(i, well);
        if (held) continue;
        for (const Conquest::Stack& s : std::vector<Conquest::Stack>(c.stacks()))  // (its garrison sent home)
            if (std::abs(s.cx - t.cx) < 8 && std::abs(s.cy - t.cy) < 8) ConquestOrders::stack(c, s.id).armies.clear();
        if (own) ConquestOrders::transfer(c, static_cast<int32_t>(i), 0), ConquestOrders::bless(c, static_cast<int32_t>(i));  // (its well runs)
        stack = c.raise(0, t.cx, t.cy, {UnitType::LightInfantry});
        c.step();
        for (const auto& a : c.findStack(stack)->armies)
            for (const auto& m : a.men) const_cast<Unit*>(c.world()->findUnit(m.unit))->hp = 20;
        return static_cast<int32_t>(i);
    }
    return -1;
}

int32_t blood(const Conquest& c, uint32_t stack) {
    int32_t n = 0;
    for (const auto& a : c.findStack(stack)->armies)
        for (const auto& m : a.men) n += m.alive() ? c.world()->findUnit(m.unit)->hp : 0;
    return n;
}
}  // namespace

TEST(wounds_close_in_a_town_of_ones_own_and_not_in_anothers) {
    for (const bool own : {true, false}) {
        Conquest c(continent(), 7, Conquest::Setup{0, 0x02});
        for (uint8_t s = 0; s < c.sides().size(); ++s) c.setHuman(s, true);
        uint32_t id = 0;
        const int32_t town = hurtInTown(c, own, id);
        CHECK(town >= 0);
        if (town < 0) return;
        const int32_t before = blood(c, id);
        for (int t = 0; t < 9 * Conquest::kTicksPerSecond; ++t) c.step();
        CHECK(blood(c, id) == before);  // (not so soon after a blow)
        for (int t = 0; t < 30 * Conquest::kTicksPerSecond; ++t) c.step();
        Vec3 well;
        continent().wellOf(static_cast<size_t>(town), well);
        int32_t men = 0, rested = 0;  // (whoever happens to stand by the well is another matter)
        for (const auto& a : c.findStack(id)->armies)
            for (const auto& m : a.men) {
                const Unit* u = c.world()->findUnit(m.unit);
                if ((u->pos + ConquestOrders::origin(c) - well).flat().length() <= Fixed::fromInt(6)) continue;
                ++men;
                rested += u->hp >= 32 && u->hp <= 37;  // half his 60 in a minute: 14 or 15 in the thirty seconds
                if (!own && c.cities()[static_cast<size_t>(town)].owner != 0) CHECK(u->hp == 20);
            }
        std::printf("  own %d: %d of %d men mending\n", own, rested, men);
        if (own) CHECK(men > 0 && rested == men);
    }
}

TEST(a_man_who_drinks_at_a_town_well_is_soon_whole) {
    Conquest c(continent(), 7, Conquest::Setup{0, 0x02});
    for (uint8_t s = 0; s < c.sides().size(); ++s) c.setHuman(s, true);
    uint32_t id = 0;
    const int32_t town = hurtInTown(c, true, id);  // (its gates open to him)
    CHECK(town >= 0);
    if (town < 0) return;
    Vec3 well;
    CHECK(continent().wellOf(static_cast<size_t>(town), well));
    const uint32_t man = c.findStack(id)->armies.front().men.front().unit;
    Command go{0, man, Command::Type::Move, well - ConquestOrders::origin(c) + Vec3{Fixed::fromInt(2), Fixed::zero(), Fixed::zero()}};
    Conquest::Order order;
    order.kind = Conquest::Order::Kind::Command;
    order.command = go;
    c.submit(order);
    const auto there = [&] {
        const Unit* u = c.world()->findUnit(man);
        return !u->hasMoveTarget && (u->pos + ConquestOrders::origin(c) - well).flat().length() <= Fixed::fromInt(4);
    };
    for (int t = 0; t < 150 * Conquest::kTicksPerSecond && !there(); ++t) c.step();
    CHECK(there());
    const_cast<Unit*>(c.world()->findUnit(man))->hp = 20;
    int32_t whole = -1;
    for (int t = 0; t < 40 * Conquest::kTicksPerSecond && whole < 0; ++t) {
        c.step();
        if (c.world()->findUnit(man)->hp == c.world()->findUnit(man)->stats.maxHp) whole = t / Conquest::kTicksPerSecond;
    }
    std::printf("  whole after %d s\n", whole);
    CHECK(whole >= 10 && whole <= 21);  // ten seconds of quiet, then ten of drinking at most; by rest alone, eighty
}
