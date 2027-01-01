#include "illyria/sim/made_ground.h"

#include <algorithm>
#include <cstdlib>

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

std::shared_ptr<const Region> laidGround(const Region& window, const MadeGround& g) {
    constexpr int32_t kCell = 4;
    Region rg = window;
    const int32_t cells = rg.terrain_.cells(), mid = cells * kCell / 2, half = std::min(g.metres / 2, mid - kLaidMargin - kCell);
    const auto sampleAt = [&](int32_t ix, int32_t iy) -> size_t { return static_cast<size_t>(iy) * static_cast<size_t>(cells + 1) + static_cast<size_t>(ix); };
    std::vector<Fixed> heights = rg.terrain_.samples();
    const Fixed level = heights[sampleAt(cells / 2, cells / 2)];
    // How far outside the square a point is (0 inside), in metres.
    const auto outside = [&](int32_t x, int32_t y) { return std::max({std::abs(x) - half, std::abs(y) - half, 0}); };
    for (int32_t iy = 0; iy <= cells; ++iy)
        for (int32_t ix = 0; ix <= cells; ++ix) {
            const int32_t x = ix * kCell - mid, y = iy * kCell - mid, out = outside(x, y);
            if (out >= kLaidMargin) continue;
            Fixed made = level;
            for (const MadeGround::Slope& s : g.slopes) made += Fixed::fromRatio(static_cast<int64_t>(std::clamp(x, s.x0, s.x1) - s.x0) * s.per1000, 1000);
            Fixed& h = heights[sampleAt(ix, iy)];
            h = made + (h - made) * Fixed::fromRatio(out, kLaidMargin);
            rg.water_[sampleAt(ix, iy)] = Fixed::fromRaw(Region::kDryRaw);
        }
    for (int32_t iy = 0; iy < cells; ++iy)
        for (int32_t ix = 0; ix < cells; ++ix) {
            const int32_t x = ix * kCell + kCell / 2 - mid, y = iy * kCell + kCell / 2 - mid;
            Ground& cell = rg.ground_[static_cast<size_t>(iy) * static_cast<size_t>(cells) + static_cast<size_t>(ix)];
            if (outside(x, y) > 0) {
                // (Round it: no water or road left half made in the margin, nor a mountain's bare foot cleared of its stones.)
                if (outside(x, y) < kLaidMargin && cell != Ground::Forest) cell = Ground::Plains;
                continue;
            }
            cell = Ground::Plains;
            for (const MadeGround::Patch& p : g.patches)
                if (x >= p.x0 && x < p.x1 && y >= p.y0 && y < p.y1) cell = p.ground;
        }
    rg.terrain_ = Terrain::fromSamples(cells, rg.terrain_.cellSize(), std::move(heights));
    // Nothing stands on it, nor in the margin; no road, river or pond crosses it.
    const auto near = [&](const Vec3& p) { return outside(static_cast<int32_t>(p.x.toDouble()) - mid, static_cast<int32_t>(p.y.toDouble()) - mid) < kLaidMargin; };
    std::erase_if(rg.obstacles_, [&](const Obstacle& o) { return near(o.pos); });
    const auto crosses = [&](const Polyline& line) {
        for (size_t i = 0; i + 1 < line.points.size(); ++i)
            for (int k = 0; k <= 16; ++k)
                if (near(line.points[i] + (line.points[i + 1] - line.points[i]) * Fixed::fromRatio(k, 16))) return true;
        return line.points.size() == 1 && near(line.points[0]);
    };
    std::erase_if(rg.roads_, crosses);
    std::erase_if(rg.rivers_, crosses);
    std::erase_if(rg.berms_, crosses);
    std::erase_if(rg.ponds_, near);
    return std::make_shared<const Region>(std::move(rg));
}

// The window with these roads trodden into it (the Long Walk's): dry open ground under them is Ground::Road, and no tree, bush
// or boulder stands on them. Water, bridges, rock and a castle's ditch stay as they are.
std::shared_ptr<const Region> wornRoads(const Region& window, const std::vector<Polyline>& ways) {
    Region rg = window;
    const int32_t cells = rg.terrain_.cells();
    const Fixed cell = rg.terrain_.cellSize();
    const auto edge = [&](Fixed x, Fixed y) {  // metres outside the nearest way's edge (negative: on it)
        Fixed best = Fixed::fromInt(1000);
        for (const Polyline& way : ways)
            for (size_t i = 0; i + 1 < way.points.size(); ++i) {
                const Vec3 a = way.points[i], ab = (way.points[i + 1] - a).flat(), ap = (Vec3{x, y, a.z} - a).flat();
                if (abs(ap.x) > abs(ab.x) + Fixed::fromInt(20) || abs(ap.y) > abs(ab.y) + Fixed::fromInt(20)) continue;
                const Fixed len2 = ab.dot(ab);
                const Fixed t = len2 > Fixed::zero() ? max(Fixed::zero(), min(Fixed::one(), ap.dot(ab) / len2)) : Fixed::zero();
                best = min(best, (ap - ab * t).flat().length() - way.widthAt(i, t));
            }
        return best;
    };
    for (int32_t iy = 0; iy < cells; ++iy)
        for (int32_t ix = 0; ix < cells; ++ix) {
            Ground& g = rg.ground_[static_cast<size_t>(iy) * static_cast<size_t>(cells) + static_cast<size_t>(ix)];
            if (g != Ground::Plains && g != Ground::Forest && g != Ground::Sand) continue;
            if (edge(cell * ix + cell / 2, cell * iy + cell / 2) < Fixed::zero()) g = Ground::Road;
        }
    std::erase_if(rg.obstacles_, [&](const Obstacle& o) {
        const bool grows = o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak || o.kind == Obstacle::Kind::Bush || (o.kind == Obstacle::Kind::Boulder && !o.standingStone());
        return grows && edge(o.pos.x, o.pos.y) < o.radius + Fixed::one();
    });
    rg.roads_.insert(rg.roads_.end(), ways.begin(), ways.end());
    return std::make_shared<const Region>(std::move(rg));
}

}  // namespace illyria::sim
