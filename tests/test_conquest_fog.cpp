// The fog of war (engine/sim/src/conquest_fog.cpp): what a side's men have seen of the land.
#include <algorithm>
#include <cstdio>
#include <memory>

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
std::unique_ptr<C> war() {
    auto c = std::make_unique<C>(continent(), 7, C::Setup{0, 0x02});
    for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);
    c->setFog(true);
    return c;
}
const C::Stack* first(const C& c, uint8_t side) {
    for (const C::Stack& s : c.stacks())
        if (s.owner == side && !s.armies.empty()) return &s;
    return nullptr;
}
size_t known(const C& c, uint8_t side) {
    const auto& all = c.sightOf(side);
    return static_cast<size_t>(std::count_if(all.begin(), all.end(), [](C::Sight s) { return s != C::Sight::Dark; }));
}
}  // namespace

TEST(land_nobody_has_seen_is_dark_and_what_his_men_see_is_not) {
    auto c = war();
    for (int t = 0; t < 2 * C::kThinkTicks; ++t) c->step();
    const C::Stack* s = first(*c, 0);
    CHECK(s != nullptr);
    if (!s) return;
    const float x = static_cast<float>(s->px) / 1000, y = static_cast<float>(s->py) / 1000;
    CHECK(c->sightAt(0, x, y) == C::Sight::Seen && c->canSee(0, 1, x, y));
    size_t dark = 0;
    for (C::Sight k : c->sightOf(0)) dark += k == C::Sight::Dark;
    std::printf("  dark at the start: %zu of %zu squares\n", dark, c->sightOf(0).size());
    CHECK(dark * 10 > c->sightOf(0).size() * 8);
    // Another's men in the dark are not seen; one's own always are.
    const C::Stack* foe = first(*c, 1);
    CHECK(foe != nullptr);
    if (foe) {
        const float fx = static_cast<float>(foe->px) / 1000, fy = static_cast<float>(foe->py) / 1000;
        CHECK(c->sightAt(0, fx, fy) == C::Sight::Dark && !c->canSee(0, 1, fx, fy) && c->canSee(1, 1, fx, fy));
    }
}

TEST(land_seen_once_is_remembered_and_saved) {
    auto c = war();
    const C::Stack* home = first(*c, 0);
    CHECK(home != nullptr);
    if (!home) return;
    // (Riders in the open by his seat: the garrison keeps to its walls.)
    int32_t bx = -1, by = -1;
    for (int32_t r = 3; r < 7 && bx < 0; ++r)
        for (int32_t dy = -r; dy <= r && bx < 0; ++dy)
            for (int32_t dx = -r; dx <= r && bx < 0; ++dx)
                if (std::max(std::abs(dx), std::abs(dy)) == r && c->terrainAt(home->cx + dx, home->cy + dy) == Lay::Plain) bx = home->cx + dx, by = home->cy + dy;
    CHECK(bx >= 0);
    const uint32_t id = c->raise(0, bx, by, {UnitType::LightCavalry});
    for (int t = 0; t < 2 * C::kThinkTicks; ++t) c->step();
    const C::Stack* s = c->findStack(id);
    if (!s) return;
    const float x = static_cast<float>(s->px) / 1000, y = static_cast<float>(s->py) / 1000;
    const size_t before = known(*c, 0);
    // To the nearest village, and past what they saw from where they stood.
    int32_t best = -1, near = INT32_MAX;
    for (size_t i = 0; i < c->cities().size(); ++i)
        if (const int32_t d = std::max(std::abs(c->cities()[i].cx - s->cx), std::abs(c->cities()[i].cy - s->cy)); d > 4 && d < near) near = d, best = static_cast<int32_t>(i);
    CHECK(best >= 0);
    C::Order go;
    go.side = 0, go.stack = id, go.a = c->cities()[static_cast<size_t>(best)].cx, go.b = c->cities()[static_cast<size_t>(best)].cy;
    c->submit(go);
    // (There, and no longer: eight riders alone at a held town fight its garrison and fall within two minutes.)
    for (int t = 0; t < 60 * C::kTicksPerSecond; ++t) c->step();
    s = c->findStack(id);
    CHECK(s && known(*c, 0) > before);
    if (!s) return;
    std::printf("  %zu squares known, %zu after a march of %d cells\n", before, known(*c, 0), near);
    std::string why;
    const std::unique_ptr<C> b = C::load(continent(), c->save(), &why);
    CHECK(b != nullptr);
    if (!b) return;
    b->setFog(true);
    CHECK(known(*b, 0) == known(*c, 0) && b->sightAt(0, x, y) != C::Sight::Dark);
}
