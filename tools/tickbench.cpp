// Times the Conquest tick with the whole population in one World (docs/ONE_WORLD.md, "What it costs"): an all-computer
// conquest from the start, then the same with stacks added in every town until the island holds about 3,000 and
// 6,800 men. Prints ms a tick for each size and the checksum of the world after the timed ticks, so an optimisation
// can be shown to change speed and not the result.
//   illyria_tickbench [ticks=200] [men ...]        (default sizes: 0 3000 6800)
// And what a burning wood costs (world_fire.cpp): the tick with about 3,000 men in the world, before and while a wood
// burns that `bottles` Molotovs broken at once have set alight (81: well past the cap on what fallen trees may light).
//   illyria_tickbench fire [bottles=81] [men=3000]
#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <vector>

#include "illyria/sim/conquest.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/units.h"

using namespace illyria::sim;

namespace {

// (The process's own CPU time: a machine busy with other work disturbs it less than the wall clock.)
double msSince(std::clock_t t0) { return 1000.0 * static_cast<double>(std::clock() - t0) / CLOCKS_PER_SEC; }

int fireBench(int bottles, int32_t want) {
    // Two conquests the same, stepped turn about: one has the fire, the other is the measure of the tick without it.
    const Continent continent(20261027);
    Conquest burning(continent, 7), plain(continent, 7);
    for (Conquest* c : {&burning, &plain}) {
        c->prepareWorld();
        c->step();
        for (size_t town = 0; c->menInWorld() < want; ++town) {
            const Conquest::CityState& cs = c->cities()[town % c->cities().size()];
            c->raise(cs.owner == Conquest::kNeutral ? 0 : cs.owner, cs.cx, cs.cy, std::vector<UnitType>(8, UnitType::LightInfantry));
            if (town % 8 == 7) c->step();
        }
    }
    World& w = *burning.presentedWorld();
    const Region& rg = *w.region();
    // The tree with the most woods about it (forest 60 m every way, the most trees within 40 m).
    Vec3 wood;
    int most = -1;
    for (size_t k = 0; k < rg.obstacles().size(); k += 11) {
        const Obstacle& o = rg.obstacles()[k];
        if (o.kind != Obstacle::Kind::Pine && o.kind != Obstacle::Kind::Oak) continue;
        bool deep = true;
        for (int64_t dy = -60; dy <= 60 && deep; dy += 12)
            for (int64_t dx = -60; dx <= 60 && deep; dx += 12) deep = rg.groundAt(o.pos.x + Fixed::fromInt(dx), o.pos.y + Fixed::fromInt(dy)) == Ground::Forest;
        if (!deep) continue;
        int trees = 0;
        for (const Obstacle& t : rg.obstacles())
            trees += (t.kind == Obstacle::Kind::Pine || t.kind == Obstacle::Kind::Oak) && (t.pos - o.pos).flat().lengthSq() < Fixed::fromInt(1600);
        if (trees > most) most = trees, wood = o.pos;
    }
    if (most < 0) {
        std::printf("no wood found\n");
        return 1;
    }
    struct Timed {
        double mean = 0, worst = 0;
    };
    int peak = 0;
    const auto time = [&](int ticks, Timed& fire, Timed& none) {
        fire = {}, none = {}, peak = 0;
        for (int k = 0; k < ticks; ++k) {
            std::clock_t t0 = std::clock();
            burning.step();
            double ms = msSince(t0);
            fire.mean += ms / ticks, fire.worst = std::max(fire.worst, ms);
            t0 = std::clock();
            plain.step();
            ms = msSince(t0);
            none.mean += ms / ticks, none.worst = std::max(none.worst, ms);
            peak = std::max(peak, static_cast<int>(w.fireCells().size()));
        }
    };
    Timed fire, none;
    time(300, fire, none);  // (warm)
    time(600, fire, none);
    std::printf("%d men, before the fire: %.3f ms a tick (worst %.2f); its twin %.3f (worst %.2f)\n", burning.menInWorld(), fire.mean, fire.worst, none.mean, none.worst);
    const std::clock_t t0 = std::clock();
    const int side = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(bottles)))));
    int lit = 0;
    for (int k = 0; k < bottles; ++k) lit += w.lightFire(wood + Vec3{Fixed::fromInt((k % side - side / 2) * 11), Fixed::fromInt((k / side - side / 2) * 11), Fixed::zero()}) != 0;
    std::printf("%d bottles broken in a wood (%d trees within 40 m): %.2f ms to light them (the first fire sorts the island's %zu obstacles by place)\n", lit, most, msSince(t0), rg.obstacles().size());
    for (const int secs : {10, 10, 20, 60, 120}) {
        time(secs * kTicksPerSecond, fire, none);
        std::printf("  the next %3d s: %.3f ms a tick with the fire, %.3f without: %+.3f (worst tick %.2f, without %.2f); %d squares alight at most, %zu now; %zu m2 burnt, %zu trees and shrubs caught\n", secs, fire.mean,
                    none.mean, fire.mean - none.mean, fire.worst, none.worst, peak, w.fireCells().size(), w.burntGround().size(), w.sceneryFires().size());
    }
    std::printf("checksum %016" PRIx64 "\n", burning.checksum());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "fire") return fireBench(argc > 2 ? std::atoi(argv[2]) : 81, argc > 3 ? std::atoi(argv[3]) : 3000);
    const int ticks = argc > 1 ? std::atoi(argv[1]) : 200;
    std::vector<int32_t> sizes;
    for (int i = 2; i < argc; ++i) sizes.push_back(std::atoi(argv[i]));
    if (sizes.empty()) sizes = {0, 3000, 6800};
    const Continent continent(20261027);
    Conquest c(continent, 7);
    c.prepareWorld();
    c.step();
    size_t town = 0;
    for (const int32_t want : sizes) {
        while (c.menInWorld() < want) {
            const Conquest::CityState& cs = c.cities()[town++ % c.cities().size()];
            c.raise(cs.owner == Conquest::kNeutral ? 0 : cs.owner, cs.cx, cs.cy, std::vector<UnitType>(8, UnitType::LightInfantry));
            if (town % 8 == 0) c.step();
        }
        c.step();
        const int32_t men = c.menInWorld();
        // In batches of 20 ticks: the mean, and the quickest batch (a machine shared with other work is noisy).
        // (and the quickest batch by the process's CPU time, which a machine busy with other work disturbs less)
        double total = 0, best = 1e30, bestCpu = 1e30;
        int done = 0;
        while (done < ticks) {
            const int n = std::min(20, ticks - done);
            const auto t0 = std::chrono::steady_clock::now();
            const std::clock_t c0 = std::clock();
            for (int k = 0; k < n; ++k) c.step();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            bestCpu = std::min(bestCpu, 1000.0 * static_cast<double>(std::clock() - c0) / CLOCKS_PER_SEC / n);
            total += ms;
            best = std::min(best, ms / n);
            done += n;
        }
        const double ms = total / ticks;
        std::printf("%d men: %.3f ms a tick (best batch %.3f, cpu %.3f), %.2f us a man, checksum %016" PRIx64 "\n", men, ms, best, bestCpu,
                    ms * 1000.0 / std::max(1, men), c.checksum());
        std::fflush(stdout);
    }
    return 0;
}
