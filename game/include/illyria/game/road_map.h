#pragma once

// The Long Walk as a map (docs/GAME_DESIGN.md §3.7): where each of its battles lies on the island, the way between them over
// the real land, and how far the light has been brought along it. For the menu's page alone: nothing a battle reads.

#include <cstdint>
#include <string>
#include <vector>

#include "illyria/sim/continent.h"

namespace illyria::game {

struct RoadPoint {
    float x = 0, y = 0;  // metres on the continent
};
struct RoadMap {
    struct Stop {
        std::string name;
        RoadPoint at;
        bool town = false, castle = false;
    };
    std::vector<Stop> stops;                   // the landing, then a place for each battle (March::stageInfo)
    std::vector<std::vector<RoadPoint>> legs;  // legs[k]: the way from stops[k] to stops[k + 1], by road where there is one, never over water but at a crossing
    // The land's light, a square kCell m wide each, rows from the south: 255 in the light, kDark where the Darkness lies (dim, and its ground still to be read), with `won` battles won.
    static constexpr int kCell = 32;
    static constexpr uint8_t kDark = 176;
    static std::vector<uint8_t> light(const RoadMap& road, int won, int& cols, int& rows);
};
// Worked out once for a continent (a few milliseconds), and kept.
const RoadMap& roadMap(const sim::Continent& c);

}  // namespace illyria::game
