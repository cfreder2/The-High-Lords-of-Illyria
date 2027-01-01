// Territory (engine/sim/src/conquest_territory.cpp) and the small edges of
// battle (edges.h): in the conquest's dice (conquest_rules.cpp) and in the 3D
// battle (world_edges.cpp).
#include <cstdio>

#include "illyria/sim/conquest.h"
#include "illyria/sim/edges.h"
#include "illyria/sim/rng.h"
#include "illyria/sim/world.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
Conquest still(uint64_t seed) {
    Conquest c(continent(), seed);
    for (uint8_t s = 0; s < Continent::kFactionCount; ++s) c.setHuman(s, true);
    return c;
}
// A land hex nobody holds, with no town or outpost in it or round it, and
// one of its cells open ground.
int32_t emptyHex(const Conquest& c, int32_t& cx, int32_t& cy) {
    for (int32_t y = 5; y < c.height() - 5; ++y)
        for (int32_t x = 5; x < c.width() - 5; ++x) {
            const int32_t h = c.hexAt(x, y);
            if (c.terrainAt(x, y) != Lay::Plain || c.hexes()[static_cast<size_t>(h)].owner != Conquest::kNeutral) continue;
            std::vector<int32_t> ring{h};
            Conquest::hexNeighbours(h, ring);
            bool quiet = true;
            for (const Conquest::CityState& t : c.cities())
                for (int32_t n : ring) quiet = quiet && c.hexAt(t.cx, t.cy) != n;
            for (int32_t n : ring) quiet = quiet && c.hexes()[static_cast<size_t>(n)].outpost < 0;
            if (!quiet) continue;
            // (and out of a garrison's bowshot: its archers stand on the walls, and an army of ours near them would be shot at and driven off)
            int32_t hx, hy;
            Conquest::hexCentre(h, hx, hy);
            for (const Continent::City& t : c.continent().cities()) quiet = quiet && std::hypot(t.pos.x.toDouble() - hx, t.pos.y.toDouble() - hy) > t.radius.toDouble() + 150.0;
            // (and another dry cell in the hex, for the tests that put a rival in it)
            bool second = false;
            for (int32_t oy = y - 1; oy <= y + 1; ++oy)
                for (int32_t ox = x - 1; ox <= x + 1; ++ox) second = second || ((ox != x || oy != y) && c.hexAt(ox, oy) == h && c.terrainAt(ox, oy) != Lay::Water);
            if (!quiet || !second) continue;
            cx = x;
            cy = y;
            return h;
        }
    return -1;
}
void reckon(Conquest& c, int times) {
    for (int t = 0; t < times * Conquest::kTerritoryTicks; ++t) c.step();
}
}  // namespace

TEST(another_lord_wears_the_claim_away_and_two_lords_stall_it) {
    Conquest c = still(1);
    int32_t cx = 0, cy = 0;
    const int32_t hex = emptyHex(c, cx, cy);
    CHECK(hex >= 0);
    if (hex < 0) return;
    const Conquest::Hex& h = c.hexes()[static_cast<size_t>(hex)];
    const uint32_t ours = c.raise(0, cx, cy, {UnitType::LightInfantry, UnitType::LightInfantry, UnitType::LightInfantry});
    reckon(c, 8);
    const int32_t held = h.claim;
    CHECK(h.owner == 0 && held >= 100);
    // A rival stack in another cell of the same hex. A hex is two cells across, so the two meet and fight where
    // they stand (docs/ONE_WORLD.md: no dice, no battle windows): the hex is contested for as long as both stand
    // in it, and the claim does not move; when one side is gone, the other wears it away and takes it.
    int32_t ox = -1, oy = -1;
    for (int32_t y = cy - 1; y <= cy + 1 && ox < 0; ++y)
        for (int32_t x = cx - 1; x <= cx + 1 && ox < 0; ++x)
            if ((x != cx || y != cy) && c.hexAt(x, y) == hex && c.terrainAt(x, y) != Lay::Water) ox = x, oy = y;
    CHECK(ox >= 0);
    if (ox < 0) return;
    // (One company against three: the fight has a winner, whose claim this test is about.)
    const uint32_t theirs = c.raise(3, ox, oy, {UnitType::LightInfantry});
    const auto standing = [&](uint32_t id) {
        const Conquest::Stack* s = c.findStack(id);
        return s != nullptr && !s->armies.empty() && c.hexAt(s->cx, s->cy) == hex;
    };
    int32_t contested = 0;
    while (standing(ours) && standing(theirs) && contested < 40) {
        reckon(c, 1);
        ++contested;
        if (standing(ours) && standing(theirs)) CHECK(h.owner == 0 && h.claim == held);
    }
    CHECK(contested > 0 && contested < 40);
    CHECK(standing(ours) != standing(theirs));
    const uint8_t winner = standing(ours) ? 0 : 3;
    int32_t worn = 0;
    while (h.owner != winner && worn < 20) {
        reckon(c, 1);
        ++worn;
    }
    CHECK(h.owner == winner && worn < 20);
}

TEST(the_land_pays_a_little_gold) {
    Conquest c = still(1);
    const int32_t before = c.income(0);
    const int32_t held = c.hexesHeld(0);
    CHECK(held >= 5);
    int32_t cities = 0;
    for (const Conquest::CityState& t : c.cities())
        if (t.owner == 0) cities += t.income;
    CHECK(before == cities + held / Conquest::kHexesPerGold);
    std::printf("  side 0: %d hexes, %d gold a day from them, %d from its city\n", held, held / Conquest::kHexesPerGold, cities);
}

// ---------------------------------------------------------------- the small edges

TEST(each_edge_is_small_and_together_they_are_capped) {
    for (const int32_t pct : {kEdgeHomePct, kEdgeGroundPct, kEdgeRankPct * 3, kEdgeHeightPct, kEdgeHoldPct}) CHECK(pct > 0 && pct < 10);
    CHECK(heroLeadPct(3) == 0 && heroLeadPct(4) == 10 && heroLeadPct(9) == 20);  // (a lord is worth more than the rest: 2 to 6 until 2026-12-31)
    Edges all{kEdgeHomePct, kEdgeGroundMaxPct, kEdgeRankPct * 3, heroLeadPct(9), kEdgeHeightPct, kEdgeHoldPct};
    CHECK(all.total() == kEdgeCapPct);
    std::printf("  every edge: %s\n", all.describe().c_str());
    CHECK(Edges{}.describe().empty());
    const Edges two{3, 0, 0, 0, 4, 0};
    CHECK(two.describe() == "home land +3% \xC2\xB7 high ground +4%");
    // Ground a kind of soldier knows.
    CHECK(familiarGround(Gait::Woodland, Ground::Forest));
    CHECK(familiarGround(Gait::Dwarf, Ground::Rock));
    CHECK(familiarGround(Gait::Undead, Ground::Swamp));
    CHECK(!familiarGround(Gait::Foot, Ground::Forest));
    CHECK(!familiarGround(Gait::Horse, Ground::Plains));
}
