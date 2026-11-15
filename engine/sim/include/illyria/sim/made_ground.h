#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "illyria/sim/region.h"

namespace illyria::sim {

// Ground made to a description, for a set piece (the tactics lab's scenarios, game/src/lab/ground.cpp; tests): level grass
// `metres` square but for what is listed, in whole metres from its middle. x runs along the fight, from side A's end to
// side B's; y across it. All of it data: the game can build the same ground from the same description (makeGround).
struct MadeGround {
    // A stretch of one kind of ground (a wood, mud, a swamp, shallows): the box x0..x1, y0..y1.
    struct Patch {
        Ground ground = Ground::Forest;
        int32_t x0 = 0, x1 = 0, y0 = -kAcross, y1 = kAcross;
    };
    // A slope rising toward +x from x0 to x1, level before it and (at its top's height) after it: `per1000` metres of rise
    // in a thousand of run (125: 1 in 8). Slopes add.
    struct Slope {
        int32_t x0 = 0, x1 = 0, per1000 = 0;
    };
    std::vector<Patch> patches;
    std::vector<Slope> slopes;
    int32_t metres = 320;
    static constexpr int32_t kAcross = 1000;  // (a patch right across the field: y0, y1 left as they are)
    bool flat() const { return patches.empty() && slopes.empty(); }
};

// The region of that description: Region::fromGround's bare ground (no water surface, roads or scenery; a wood is its
// ground, which is what hides men and stops arrows: World::inWoods). Its middle is at (metres / 2, metres / 2).
std::shared_ptr<const Region> makeGround(const MadeGround& g);

}  // namespace illyria::sim
