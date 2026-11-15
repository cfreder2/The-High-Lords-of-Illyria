// Fire on the ground (engine/sim/src/world_fire.cpp): a pool that grows unevenly and burns out from its middle, burnt
// ground, what the ground lets burn, scenery that burns, trees that fall and relight the ground, a wood that carries a
// fire, men who keep out of it, and a Conquest saved in mid-fire.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }

// What one pool did: its squares, how far its furthest and (over twelve directions) its nearest edge ran, how long it burned.
struct Shape {
    int cells = 0, peak = 0;
    double furthest = 0, nearest = 0, mean = 0;
    int ticks = 0;
};

Shape burnOut(World& w, const Vec3& at, bool draw = false) {
    Shape s;
    while (!w.fireCells().empty() && s.ticks < 120 * kTicksPerSecond) {
        w.step({});
        ++s.ticks;
        s.peak = std::max(s.peak, static_cast<int>(w.fireCells().size()));
    }
    double edge[12] = {};
    for (const BurntCell& b : w.burntGround()) {
        const Vec3 d = Vec3{m(b.x) + r(1, 2), m(b.y) + r(1, 2), {}} - at;
        const double len = d.flat().length().toDouble();
        ++s.cells;
        s.furthest = std::max(s.furthest, len);
        int best = 0;
        Fixed dot = -m(2);
        for (int k = 0; k < 12; ++k)
            if (const Fixed v = d.flat().dot(World::fireSpoke(k)); v > dot) dot = v, best = k;
        if (len > 0) edge[best] = std::max(edge[best], len);
    }
    s.nearest = 1e9;
    for (double e : edge) s.nearest = std::min(s.nearest, e), s.mean += e / 12;
    if (draw) {
        for (int y = 8; y >= -8; --y) {
            std::printf("    ");
            for (int x = -8; x <= 8; ++x) std::printf("%c", w.burntAt({at.x + m(x), at.y + m(y), {}}) ? '#' : '.');
            std::printf("\n");
        }
    }
    return s;
}

}  // namespace

TEST(a_pool_of_oil_starts_small_grows_ragged_to_fifteen_or_twenty_feet_and_burns_out_from_the_middle) {
    double least = 1e9, most = 0, life0 = 1e9, life1 = 0;
    int cells0 = 1 << 30, cells1 = 0;
    for (uint64_t seed = 1; seed <= 40; ++seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        const Vec3 at{m(0) + r(1, 2), m(0) + r(1, 2), m(0)};
        CHECK(w.lightFire(at) != 0);
        const int first = static_cast<int>(w.fireCells().size());
        CHECK(first >= 5 && first <= 9);  // 1.5 m at once: seven square metres
        const Shape s = burnOut(w, at, seed == 1);
        if (seed <= 3) std::printf("  seed %llu: %d squares (most alight at once %d), edge %.1f to %.1f m (mean %.1f), burned %.1f s\n", static_cast<unsigned long long>(seed), s.cells, s.peak, s.nearest, s.furthest, s.mean, s.ticks / 30.0);
        least = std::min(least, s.nearest), most = std::max(most, s.furthest);
        life0 = std::min(life0, s.ticks / 30.0), life1 = std::max(life1, s.ticks / 30.0);
        cells0 = std::min(cells0, s.cells), cells1 = std::max(cells1, s.cells);
        CHECK(s.furthest <= 6.01);          // no further than 20 feet
        CHECK(s.mean >= 4.0);               // about 15 to 20 feet all round
        CHECK(s.furthest - s.nearest >= 0.7);  // ragged, not round
        CHECK(w.fires().empty() && w.firePools().empty());
    }
    std::printf("  40 seeds: %d to %d squares, edge %.1f to %.1f m, burned %.1f to %.1f s\n", cells0, cells1, least, most, life0, life1);
}
