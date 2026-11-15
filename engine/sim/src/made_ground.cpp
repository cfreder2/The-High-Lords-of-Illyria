#include "illyria/sim/made_ground.h"

#include <algorithm>

namespace illyria::sim {

std::shared_ptr<const Region> makeGround(const MadeGround& g) {
    constexpr int32_t kCell = 4;  // (Region's cell)
    const int32_t cells = std::max(8, g.metres / kCell), mid = cells * kCell / 2;
    std::vector<Ground> ground(static_cast<size_t>(cells) * static_cast<size_t>(cells), Ground::Plains);
    std::vector<Fixed> heights(static_cast<size_t>(cells + 1) * static_cast<size_t>(cells + 1), Fixed::zero());
    // A cell is of a patch when its middle is in the box (later patches over earlier).
    for (const MadeGround::Patch& p : g.patches)
        for (int32_t iy = 0; iy < cells; ++iy)
            for (int32_t ix = 0; ix < cells; ++ix) {
                const int32_t x = ix * kCell + kCell / 2 - mid, y = iy * kCell + kCell / 2 - mid;
                if (x >= p.x0 && x < p.x1 && y >= p.y0 && y < p.y1) ground[static_cast<size_t>(iy * cells + ix)] = p.ground;
            }
    for (const MadeGround::Slope& s : g.slopes)
        for (int32_t iy = 0; iy <= cells; ++iy)
            for (int32_t ix = 0; ix <= cells; ++ix) {
                const int32_t run = std::clamp(ix * kCell - mid, s.x0, s.x1) - s.x0;
                heights[static_cast<size_t>(iy * (cells + 1) + ix)] += Fixed::fromRatio(static_cast<int64_t>(run) * s.per1000, 1000);
            }
    return std::make_shared<const Region>(Region::fromGround(cells, ground, std::move(heights)));
}

}  // namespace illyria::sim
