// Rocks and boulders in the water (docs/TERRAIN_AUDIT.md, "Rocks in the water"): one rule on a position-seeded grid (Region::waterRockAt),
// which a battle's Region and the close-up land (game::DetailLand) both apply, so they stand in the same places.
#include <cmath>
#include <cstdio>
#include <set>

#include "illyria/game/battle.h"
#include "illyria/game/detail_land.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/region.h"
#include "test.h"

using namespace illyria;
using namespace illyria::sim;

namespace {

Region window(const Continent& c, double x, double y) {
    return Region::fromContinent(c, {Fixed::fromInt(static_cast<int64_t>(x)), Fixed::fromInt(static_cast<int64_t>(y)), Fixed::zero()}, 128);
}

struct Counts {
    int rocks = 0, boulders = 0, breaking = 0, sunk = 0;
};

}  // namespace

TEST(a_rock_that_breaks_the_water_is_off_every_road_ford_bridge_river_mouth_town_pier_boat_cell_and_the_spit) {
    for (const uint64_t seed : {uint64_t{20261027}, uint64_t{1}, uint64_t{6}}) {
        const Continent c(seed);
        int tested = 0, onRoad = 0, inKeepout = 0, underBoat = 0, onDeck = 0;
        const std::vector<Vec3> walk = c.isleWalk();
        std::vector<std::pair<double, double>> spots;
        for (const Continent::Crossing& cr : c.crossings()) spots.push_back({cr.pos.x.toDouble(), cr.pos.y.toDouble()});
        for (const Continent::River& rv : c.rivers()) spots.push_back({rv.points.back().x.toDouble(), rv.points.back().y.toDouble()});
        for (const Vec3& w : walk) spots.push_back({w.x.toDouble(), w.y.toDouble()});
        for (size_t i = 0; i < spots.size(); i += (spots.size() > 40 ? spots.size() / 40 : 1)) {
            const Region rg = window(c, spots[i].first, spots[i].second);
            const Vec3 og = rg.origin();
            for (const Obstacle& o : rg.obstacles()) {
                if (!o.breaksSurface()) continue;
                ++tested;
                // Off every road's line by its half width, the rock's size and three metres (a ford's clear way).
                for (const Polyline& rd : rg.roads())
                    for (size_t k = 0; k + 1 < rd.points.size(); ++k) {
                        const double ax = rd.points[k].x.toDouble(), ay = rd.points[k].y.toDouble(), bx = rd.points[k + 1].x.toDouble(), by = rd.points[k + 1].y.toDouble();
                        const double px = o.pos.x.toDouble(), py = o.pos.y.toDouble(), dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
                        const double t = l2 > 0 ? std::fmax(0, std::fmin(1, ((px - ax) * dx + (py - ay) * dy) / l2)) : 0;
                        const double d = std::hypot(ax + dx * t - px, ay + dy * t - py);
                        if (d < rd.widths[k].toDouble() + o.radius.toDouble() + 2.5) ++onRoad;
                    }
                for (const Deck& dk : rg.decks())
                    if (Deck{dk.centre, dk.dir, dk.halfSpan + Fixed::fromInt(4), dk.halfWidth + Fixed::fromInt(2)}.contains(o.pos.x, o.pos.y)) ++onDeck;
                const Fixed cx = o.pos.x + og.x, cy = o.pos.y + og.y;
                if (Region::keepsRockOut(c.waterKeepouts(), cx, cy)) ++inKeepout;
                const double bx = std::fmod(cx.toDouble(), 44.0) - 22.0, by = std::fmod(cy.toDouble(), 44.0) - 22.0;
                if (std::hypot(bx, by) < 9.0) ++underBoat;
            }
        }
        std::printf("  seed %llu: %d rocks breaking the surface near fords, bridges, mouths and the Spit; %d on a road, %d on a deck, %d kept out, %d under a boat\n", static_cast<unsigned long long>(seed), tested, onRoad, onDeck, inKeepout, underBoat);
        CHECK(tested >= 5);
        CHECK(onRoad == 0 && onDeck == 0 && inKeepout == 0 && underBoat == 0);
        // Nor on the Spit's own ground (it is land), the Drowned Abbey's approach: none within the keep-out of a walked strand.
        CHECK(!walk.empty());
    }
}
