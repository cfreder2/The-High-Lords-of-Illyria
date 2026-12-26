// Marching on the conquest map at the battle's speeds, on the battle's clock
// (engine/sim/src/conquest_march.cpp, docs/ONE_WORLD.md): a step takes its
// distance over the slowest army's speed on that ground, roads double it,
// climbs slow it, and fliers alone go at their flight cycle's pace over
// anything.
#include <cstdio>
#include <cstdlib>

#include "illyria/sim/conquest.h"
#include "illyria/sim/nav.h"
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

// Two plain cells side by side at the same height, no river between them and
// nobody near, from which a man on foot can reach a town: (x, y) and (x + 1, y).
bool levelPlain(Conquest& c, int32_t& x, int32_t& y) {
    Conquest::Stack probe;
    probe.armies.push_back(Army{});
    for (y = 1; y < c.height() - 1; ++y)
        for (x = 1; x < c.width() - 2; ++x) {
            if (c.terrainAt(x, y) != Lay::Plain || c.terrainAt(x + 1, y) != Lay::Plain || c.cellHeight(x, y) != c.cellHeight(x + 1, y)) continue;
            if (c.stepTime(probe, x, y, x + 1, y) == Conquest::kClosed) continue;
            bool empty = true;
            for (const Conquest::Stack& s : c.stacks()) empty = empty && std::abs(s.cx - x) + std::abs(s.cy - y) > 3;
            if (!empty) continue;
            // Not a pocket walled in by water, peaks and rivers.
            const uint32_t id = c.raise(0, x, y, {UnitType::LightInfantry});
            bool out = false;
            for (const Conquest::CityState& t : c.cities()) out = out || ConquestOrders::move(c, id, t.cx, t.cy);
            ConquestOrders::disband(c, id, c.findStack(id)->armies.front().id);
            if (out) return true;
        }
    return false;
}

// Hundredths of a tick to cover mm at mm a second.
int64_t ticksFor(int64_t mm, int64_t speed) { return mm * Conquest::kTicksPerSecond * Conquest::kTimeScale / speed; }

// Ticks until the stack stands on (x, y), or -1.
int32_t ticksTo(Conquest& c, uint32_t id, int32_t x, int32_t y, int32_t most) {
    for (int32_t t = 1; t <= most; ++t) {
        c.step();
        const Conquest::Stack* s = c.findStack(id);
        if (!s) return -1;
        if (s->cx == x && s->cy == y && s->path.empty()) return t;
    }
    return -1;
}
}  // namespace

TEST(the_conquest_runs_on_the_battles_clock_with_two_minute_days) {
    CHECK(Conquest::kTicksPerSecond == kTicksPerSecond);
    CHECK(Conquest::kTicksPerDay == 120 * kTicksPerSecond);
    // What is reckoned in days keeps its days: the land ten times a day, a lone army's banner in about half of one.
    CHECK(Conquest::kTerritoryTicks * 10 == Conquest::kTicksPerDay);
    const int32_t lone = Conquest::kBannerFull / (Conquest::kBannerBase + 1);
    CHECK(lone * 2 > Conquest::kTicksPerDay && lone < Conquest::kTicksPerDay);
}

TEST(a_step_takes_its_distance_over_the_speed_and_a_road_halves_it) {
    // Level plains: the cell's width at the unit's own speed, as in battle.
    const int32_t plain = Conquest::effort(Gait::Foot, Ground::Plains, Ground::Plains, 0, false);
    CHECK(plain == Conquest::kCell * 1000);
    CHECK(Conquest::groundSpeed(UnitType::HeavyInfantry) == 1900);  // UNITS.md: 1.9 m/s
    // A road doubles every gait's pace; half a step on road, half off, is in between.
    for (int g = 0; g < kGaitCount; ++g) {
        const Gait gait = static_cast<Gait>(g);
        const int32_t road = Conquest::effort(gait, Ground::Road, Ground::Road, 0, false);
        CHECK(std::abs(road * 2 - Conquest::effort(gait, Ground::Plains, Ground::Plains, 0, false)) <= 1);
        CHECK(std::abs(Conquest::effort(gait, Ground::Road, Ground::Plains, 0, false) - road * 3 / 2) <= 1);
    }
    // A diagonal step is the square root of two steps.
    CHECK(std::abs(Conquest::effort(Gait::Foot, Ground::Plains, Ground::Plains, 0, true) - Conquest::kCell * 1414) <= Conquest::kCell);
    // A wood slows a man to 70%, a horse to half.
    CHECK(std::abs(Conquest::effort(Gait::Foot, Ground::Forest, Ground::Forest, 0, false) * 7 - plain * 10) <= 10);
    CHECK(std::abs(Conquest::effort(Gait::Horse, Ground::Forest, Ground::Forest, 0, false) - plain * 2) <= 2);
    // Water closes the way to every walker.
    for (int g = 0; g < kGaitCount; ++g) CHECK(Conquest::effort(static_cast<Gait>(g), Ground::Plains, Ground::DeepWater, 0, false) == Conquest::kClosed);

    // On the map: heavy infantry over one level cell of plain take 70 s (133 m at 1.9 m/s), to the tick.
    Conquest c = still(1);
    int32_t x = 0, y = 0;
    CHECK(levelPlain(c, x, y));
    // (The Highcrag Giants' men: the plain is not their realm's own country, which they would cross quicker.)
    const uint32_t id = c.raise(1, x, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry});
    const int64_t want = ticksFor(int64_t{Conquest::kCell} * 1000, 1900);
    CHECK(c.stepTime(*c.findStack(id), x, y, x + 1, y) == want);
    CHECK(ConquestOrders::move(c, id, x + 1, y));
    CHECK(c.timeLeft(*c.findStack(id)) == want);
    const int32_t ticks = ticksTo(c, id, x + 1, y, Conquest::kTicksPerDay);
    std::printf("  heavy infantry over %d m of level plain: %d ticks (%.1f s)\n", Conquest::kCell, ticks, ticks / double(Conquest::kTicksPerSecond));
    // (the men walk it in the world, by the battle's own steps: the planner's time is the estimate the lords and the
    // route use, and the walk lands within a fifth of it)
    const int64_t planned = (want + Conquest::kTimeScale - 1) / Conquest::kTimeScale;
    CHECK(ticks > planned * 8 / 10 && ticks < planned * 15 / 10);
}

TEST(the_slowest_army_sets_the_pace) {
    Conquest c = still(2);
    int32_t x = 0, y = 0;
    CHECK(levelPlain(c, x, y));
    const uint32_t horse = c.raise(0, x, y, {UnitType::LightCavalry});
    const uint32_t foot = c.raise(0, x, y, {UnitType::HeavyInfantry});
    const uint32_t both = c.raise(0, x, y, {UnitType::LightCavalry, UnitType::HeavyInfantry, UnitType::LightCavalry});
    const uint32_t engine = c.raise(0, x, y, {UnitType::LightCavalry, UnitType::Catapult});
    // On every step anywhere, the mixed stack takes as long as the slower of the two on that ground.
    const Conquest::Stack &h = *c.findStack(horse), &f = *c.findStack(foot), &b = *c.findStack(both), &e = *c.findStack(engine);
    int32_t steps = 0, mismatched = 0;
    for (int32_t cy = 0; cy < c.height(); cy += 3)
        for (int32_t cx = 0; cx < c.width(); cx += 3)
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx) {
                    if (!dx && !dy) continue;
                    const int32_t th = c.stepTime(h, cx, cy, cx + dx, cy + dy), tf = c.stepTime(f, cx, cy, cx + dx, cy + dy);
                    if (th == Conquest::kClosed || tf == Conquest::kClosed) continue;
                    ++steps;
                    mismatched += c.stepTime(b, cx, cy, cx + dx, cy + dy) != std::max(th, tf);
                    CHECK(th < tf);  // the horse is quicker anywhere a man is
                    CHECK(c.stepTime(e, cx, cy, cx + dx, cy + dy) > th);
                }
    std::printf("  %d steps: a stack of horse and foot takes the foot's time on each\n", steps);
    CHECK(steps > 1000);
    CHECK(mismatched == 0);
    // The catapult rolls on wheels: a wood holds it up far more than it does a man.
    CHECK(gaitOf(UnitType::Catapult) == Gait::Wheeled);
    // And sent the same way, horse and foot together arrive with the foot.
    // (To the nearest town they can reach.)
    int32_t tx = -1, ty = -1;
    for (int32_t r = 1; r < c.width() && tx < 0; ++r)
        for (const Conquest::CityState& t : c.cities())
            if (tx < 0 && std::max(std::abs(t.cx - x), std::abs(t.cy - y)) == r && ConquestOrders::move(c, foot, t.cx, t.cy)) tx = t.cx, ty = t.cy;
    CHECK(tx >= 0);
    CHECK(ConquestOrders::move(c, both, tx, ty) && ConquestOrders::move(c, horse, tx, ty));
    CHECK(c.findStack(both)->path == c.findStack(foot)->path);
    CHECK(c.timeLeft(*c.findStack(both)) == c.timeLeft(*c.findStack(foot)));
    CHECK(c.timeLeft(*c.findStack(horse)) * 2 < c.timeLeft(*c.findStack(foot)));
}
