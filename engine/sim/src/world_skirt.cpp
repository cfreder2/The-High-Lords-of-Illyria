// The way round the trees. Routes (nav.cpp) are laid over cells two metres wide and more, and a wood is only slower ground to
// them: a man slips past each trunk as he comes to it (World::walk). Where trunks stand closer than his breadth there is no
// slipping past, and a man between two of them has to go back and round. That way is found here, over a fine grid about him,
// when he has been against a trunk for a while and got nowhere. Deterministic: integers and Fixed, ties by the cell's number.
#include <algorithm>
#include <array>
#include <climits>
#include <functional>
#include <queue>
#include <vector>

#include "illyria/sim/world.h"

namespace illyria::sim {

std::vector<Vec3> World::skirtTrunks(const Unit& u, const Vec3& to) const {
    constexpr int32_t kHalf = 24, kSide = kHalf * 2 + 1;  // cells to each side of him, half a metre each: 12 m
    const Fixed cell = Fixed::fromRatio(1, 2), room = Fixed::fromRatio(1, 10);
    if (!config_.region) return {};
    std::vector<uint8_t> shut(static_cast<size_t>(kSide * kSide), 0);
    const auto at = [&](int32_t k) { return u.pos + Vec3{cell * (k % kSide - kHalf), cell * (k / kSide - kHalf), Fixed::zero()}; };
    const auto& obstacles = config_.region->obstacles();
    const Fixed span = cell * kHalf;
    obstacleGrid_.queryNear(u.pos, span * Fixed::fromRatio(3, 2) + obstacleReach_, span * Fixed::fromRatio(3, 2), [&](uint32_t i) {
        const Obstacle& o = obstacles[i];
        if (!o.solid) return;
        if (!sceneryFires_.empty())
            if (const SceneryFire* burnt = sceneryFire(i); burnt && burnt->state != SceneryFire::State::Burning) return;
        const Fixed keep = (o.standingStone() ? stoneStandoff(u.stats.radius) : u.stats.radius) + room;
        for (int32_t k = 0; k < kSide * kSide; ++k) {
            const Vec3 d = (at(k) - o.pos).flat();
            if (o.kind == Obstacle::Kind::House ? abs(d.x) < o.halfX + keep && abs(d.y) < o.halfY + keep : d.lengthSq() < (o.radius + keep) * (o.radius + keep)) shut[static_cast<size_t>(k)] = 1;
        }
    });
    for (int32_t k = 0; k < kSide * kSide; ++k)
        if (!shut[static_cast<size_t>(k)] && nav_ && !nav_->clearLine(at(k), at(k), u.stats.gait)) shut[static_cast<size_t>(k)] = 1;
    // Dijkstra from where he stands. (Pressed against a trunk he stands in cells that are shut: he may leave them, not enter them.)
    std::vector<int32_t> cost(shut.size(), INT32_MAX), from(shut.size(), -1);
    using Node = std::pair<int32_t, int32_t>;
    std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
    const int32_t start = kHalf * kSide + kHalf;
    cost[static_cast<size_t>(start)] = 0;
    open.push({0, start});
    const Vec3 goal = to.flat();
    int32_t best = -1;
    Fixed bestScore;
    while (!open.empty()) {
        const auto [c, k] = open.top();
        open.pop();
        if (c != cost[static_cast<size_t>(k)]) continue;
        const int32_t x = k % kSide, y = k / kSide;
        const Fixed left = (goal - at(k).flat()).length();
        // The place itself, or the edge of what he looked at: the way there and what is left of it after.
        if (!shut[static_cast<size_t>(k)] && (left < cell || x == 0 || y == 0 || x == kSide - 1 || y == kSide - 1)) {
            const Fixed score = Fixed::fromRatio(c, 20) + left;
            if (best < 0 || score < bestScore) best = k, bestScore = score;
        }
        for (int32_t dy = -1; dy <= 1; ++dy)
            for (int32_t dx = -1; dx <= 1; ++dx) {
                const int32_t nx = x + dx, ny = y + dy, n = ny * kSide + nx;
                if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= kSide || ny >= kSide) continue;
                const bool near = std::abs(nx - kHalf) <= 1 && std::abs(ny - kHalf) <= 1;
                if (shut[static_cast<size_t>(n)] && !near) continue;
                const int32_t next = c + (dx != 0 && dy != 0 ? 14 : 10) + (shut[static_cast<size_t>(n)] ? 30 : 0);
                if (next >= cost[static_cast<size_t>(n)]) continue;
                cost[static_cast<size_t>(n)] = next;
                from[static_cast<size_t>(n)] = k;
                open.push({next, n});
            }
    }
    if (best < 0 || best == start) return {};
    std::vector<Vec3> way;
    for (int32_t k = best; k != start && k >= 0; k = from[static_cast<size_t>(k)]) way.push_back(at(k));
    std::reverse(way.begin(), way.end());
    // Only the corners of it.
    std::vector<Vec3> corners;
    for (size_t i = 0; i < way.size(); ++i)
        if (i + 1 == way.size() || (way[i + 1] - way[i]).flat() != (way[i] - (i ? way[i - 1] : u.pos)).flat()) corners.push_back(way[i]);
    return corners;
}

}  // namespace illyria::sim
