// Old battlefields that wake (engine/sim/src/conquest_dead.cpp) and the sun's own time.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <set>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// Open ground far from any town: the cell there with plains all round it.
void openCell(const C& c, int32_t& x, int32_t& y) {
    int32_t best = -1;
    for (int32_t cy = 4; cy < c.height() - 4; ++cy)
        for (int32_t cx = 4; cx < c.width() - 4; ++cx) {
            bool plain = true;
            for (int32_t dy = -2; dy <= 2 && plain; ++dy)
                for (int32_t dx = -2; dx <= 2 && plain; ++dx) plain = c.terrainAt(cx + dx, cy + dy) == Lay::Plain;
            if (!plain) continue;
            int32_t near = 1000;
            for (const C::CityState& t : c.cities()) near = std::min(near, std::max(std::abs(t.cx - cx), std::abs(t.cy - cy)));
            if (near > best) best = near, x = cx, y = cy;
        }
}

struct Scene {
    std::unique_ptr<C> c = std::make_unique<C>(continent(), 7, C::Setup{0, 0x02});
    int32_t x = 0, y = 0;
    uint32_t mine = 0, theirs = 0;
    Scene() {
        for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);  // (nobody marches in)
        openCell(*c, x, y);
        mine = c->raise(0, x, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry});
        theirs = c->raise(1, x, y, {UnitType::LightInfantry, UnitType::LightInfantry});
        for (int t = 0; t < 90 * C::kTicksPerSecond && c->findStack(theirs); ++t) c->step();
    }
    const C::Field* field() const { return c->fields().empty() ? nullptr : &c->fields().front(); }
    void steps(int32_t n) { for (int32_t k = 0; k < n; ++k) c->step(); }
    // The clock put on to just before the first moment of this light at or after `from`.
    void until(int32_t at, uint32_t from) {
        const uint32_t round = static_cast<uint32_t>(C::kSunTicks);
        uint32_t t = from / round * round + static_cast<uint32_t>(at);
        if (t < from) t += round;
        ConquestOrders::tick(*c) = t - 1;
    }
};

int32_t menOf(const C& c, uint32_t stack) {
    int32_t n = 0;
    if (const C::Stack* s = c.findStack(stack))
        for (const Army& a : s->armies)
            for (const Man& m : a.men) n += m.alive();
    return n;
}

bool told(const C& c, const char* what) {
    return std::any_of(c.deeds().begin(), c.deeds().end(), [&](const C::Deed& d) { return d.side == 0 && d.text.find(what) != std::string::npos; });
}

}  // namespace

TEST(the_sun_goes_round_in_four_days_of_the_calendar) {
    int32_t in[4] = {};
    C c(continent(), 7, C::Setup{0, 0x02});
    CHECK(c.light() == C::Light::Day);
    for (int32_t t = 0; t < C::kSunTicks; t += 10) {
        ConquestOrders::tick(c) = static_cast<uint32_t>(t);
        in[static_cast<int>(c.light())] += 10;
    }
    std::printf("  day %d s, dusk %d s, night %d s, dawn %d s\n", in[0] / 30, in[1] / 30, in[2] / 30, in[3] / 30);
    CHECK(in[0] > in[2] && in[2] >= 120 * 30 && in[1] > 0 && in[3] > 0);
}

TEST(an_old_battlefield_wakes_at_night_and_its_dead_are_who_they_were) {
    Scene s;
    C& c = *s.c;
    CHECK(s.field() != nullptr);
    if (!s.field()) return;
    std::set<uint32_t> dead;
    for (const C::Fallen& d : s.field()->lie) dead.insert(d.man);
    std::printf("  %zu lie in %zu fields, %d of the victors stand\n", dead.size(), c.fields().size(), menOf(c, s.mine));
    CHECK(static_cast<int32_t>(dead.size()) >= C::kWakeLeast);
    CHECK(c.unrest(*s.field()) == C::Unrest::Quiet);
    // The victors are sent home, so that nobody stands on the field.
    while (c.findStack(s.mine)) ConquestOrders::disband(c, s.mine, c.findStack(s.mine)->armies.front().id);
    // The first night they lie still: it is too soon.
    s.until(C::kNightAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(c.light() == C::Light::Night && s.field() && s.field()->stack == 0);
    // The crows come first.
    ConquestOrders::tick(c) = c.wakesAt(*s.field()) - C::kOmenTicks;
    s.steps(C::kThinkTicks * 2);
    CHECK(c.unrest(*s.field()) == C::Unrest::Uneasy && told(c, "Crows gather"));
    // Then the first nightfall after their time.
    s.until(C::kNightAt, c.wakesAt(*s.field()));
    s.steps(C::kThinkTicks * 2);
    CHECK(c.unrest(*s.field()) == C::Unrest::Risen && told(c, "The dead have risen"));
    const C::Stack* up = c.findStack(s.field()->stack);
    CHECK(up != nullptr);
    if (!up) return;
    CHECK(up->owner == C::kNeutral && static_cast<size_t>(menOf(c, up->id)) == dead.size());
    for (const Army& a : up->armies)
        for (const Man& m : a.men) CHECK(dead.count(m.id) == 1 && a.type == UnitType::Undead);
    // Saved in the middle of the night, and loaded: the same night.
    std::string why;
    const std::string text = c.save();
    std::unique_ptr<C> again = C::load(continent(), text, &why);
    CHECK(again != nullptr);
    if (again) {
        CHECK(again->checksum() == c.checksum());
        for (int t = 0; t < 300; ++t) c.step(), again->step();
        CHECK(again->checksum() == c.checksum());
    }
    // At dawn they lie down, and the next night they are up again.
    s.until(C::kDawnAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(s.field() && s.field()->stack == 0 && s.field()->lie.size() == dead.size());
    for (const C::Stack& st : c.stacks()) CHECK(st.field == 0);
    s.until(C::kNightAt, c.tick());
    s.steps(C::kThinkTicks * 2);
    CHECK(s.field() && s.field()->stack != 0);
    // A strong company comes for them: put down to the last, they never rise again.
    const uint32_t hunters = c.raise(0, s.x, s.y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Warrior, UnitType::Warrior});
    const int32_t before = C::squadSize(UnitType::HeavyInfantry) * 3 + C::squadSize(UnitType::Warrior) * 2;
    int32_t took = 0;
    while (took < C::kDawnAt - C::kNightAt - 200 && s.field() && s.field()->stack) c.step(), ++took;
    std::printf("  %zu risen put down in %d s by %d men, who lost %d\n", dead.size(), took / 30, before, before - menOf(c, hunters));
    CHECK(took > 0 && !(s.field() && s.field()->stack));
    CHECK(menOf(c, hunters) > 0);
}

TEST(the_dead_buried_in_time_never_rise_and_the_burying_takes_time) {
    Scene s;
    C& c = *s.c;
    CHECK(s.field() != nullptr && c.findStack(s.mine) != nullptr);
    if (!s.field() || !c.findStack(s.mine)) return;
    CHECK(c.canBury(s.mine) != nullptr);
    const size_t lie = s.field()->lie.size();
    // Nobody digs without being told.
    s.steps(20 * C::kTicksPerSecond);
    CHECK(s.field() && s.field()->dug == 0);
    C::Order o;
    o.kind = C::Order::Kind::Bury;
    o.side = 1;  // (not his to order)
    o.stack = s.mine;
    c.submit(o);
    s.steps(2);
    CHECK(c.findStack(s.mine)->burying == 0);
    o.side = 0;
    c.submit(o);
    int32_t took = 0;
    while (took < C::kTicksPerDay * 3 && s.field()) c.step(), ++took;
    std::printf("  %d men bury %zu in %d s\n", menOf(c, s.mine), lie, took / 30);
    CHECK(!s.field() && took > 20 * 30 && told(c, "are buried"));
    CHECK(c.findStack(s.mine)->burying == 0);
    s.until(C::kNightAt, c.tick() + 20 * C::kTicksPerDay);
    s.steps(C::kThinkTicks * 2);
    for (const C::Stack& st : c.stacks()) CHECK(st.field == 0);
}
