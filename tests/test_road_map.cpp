// The Long Walk's map (road_map.h): the way runs place to place over land, and the light follows the battles won.
#include <cmath>
#include <cstdio>

#include "illyria/game/march.h"
#include "illyria/game/road_map.h"
#include "test.h"

using namespace illyria;
using game::RoadMap;

TEST(road_map_runs_from_the_shore_to_the_castle_by_land) {
    const sim::Continent c(20261027);
    const RoadMap& m = game::roadMap(c);
    CHECK(m.stops.size() == static_cast<size_t>(game::March::kBattles) + 1 && m.legs.size() + 1 == m.stops.size());
    CHECK(m.stops.back().castle && m.stops[1].town && !m.stops[3].town);
    for (size_t k = 0; k < m.legs.size(); ++k) {
        const auto& leg = m.legs[k];
        float length = 0;
        int wet = 0;
        for (size_t i = 0; i < leg.size(); ++i) {
            sim::Fixed s;
            wet += c.waterSurface(sim::Fixed::fromInt(static_cast<int>(leg[i].x)), sim::Fixed::fromInt(static_cast<int>(leg[i].y)), s);
            if (i) length += std::hypot(leg[i].x - leg[i - 1].x, leg[i].y - leg[i - 1].y);
        }
        const float straight = std::hypot(m.stops[k + 1].at.x - m.stops[k].at.x, m.stops[k + 1].at.y - m.stops[k].at.y);
        std::printf("  %s (%.0f, %.0f) to %s: %.0f m by the way, %.0f straight, %d of %zu points in water\n", m.stops[k].name.c_str(), static_cast<double>(m.stops[k].at.x), static_cast<double>(m.stops[k].at.y),
                    m.stops[k + 1].name.c_str(), static_cast<double>(length), static_cast<double>(straight), wet, leg.size());
        CHECK(length < straight * 2.2f + 60 && wet * 8 < static_cast<int>(leg.size()) + 24);
    }
}

TEST(road_map_light_follows_the_battles_won) {
    const sim::Continent c(20261027);
    const RoadMap& m = game::roadMap(c);
    const auto at = [&](int won, size_t stop) {
        int cols = 0, rows = 0;
        const std::vector<uint8_t> l = RoadMap::light(m, won, cols, rows);
        return l[static_cast<size_t>(m.stops[stop].at.y) / RoadMap::kCell * static_cast<size_t>(cols) + static_cast<size_t>(m.stops[stop].at.x) / RoadMap::kCell];
    };
    CHECK(at(0, 0) == 255 && at(0, 3) == RoadMap::kDark && at(0, 6) == RoadMap::kDark);
    CHECK(at(3, 3) == 255 && at(3, 6) == RoadMap::kDark);
    CHECK(at(6, 6) == 255);
}
