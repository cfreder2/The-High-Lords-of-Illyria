#pragma once

// What stands high enough to be in the way of the camera's eye: houses, keeps, towers and walls. Each is a hill to it, steep
// sided, so that the eye rises over a roof as it comes to it and never passes through one.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "illyria/game/gmath.h"
#include "illyria/sim/region.h"

namespace illyria::game {

class Roofs {
public:
    void build(const sim::Region& region) {
        blocks_.clear();
        cells_.clear();
        const auto f = [](sim::Fixed v) { return static_cast<float>(v.toDouble()); };
        for (const sim::Obstacle& o : region.obstacles()) {
            if (o.kind != sim::Obstacle::Kind::House && o.kind != sim::Obstacle::Kind::Tower) continue;
            if (f(o.height) < 2.2f) continue;  // (an altar, a wood pile)
            const bool box = o.kind == sim::Obstacle::Kind::House;
            add({f(o.pos.x), f(o.pos.y), 1, 0, box ? f(o.halfX) : f(o.radius), box ? f(o.halfY) : f(o.radius), f(o.pos.z), f(o.pos.z + o.height)});
        }
        for (const sim::Region::KeepBlock& k : region.keeps()) add({f(k.centre.x), f(k.centre.y), f(k.axis.x), f(k.axis.y), f(k.half) + 0.5f, f(k.half) + 0.5f, f(k.centre.z), f(k.top) + 1.5f});
        for (const sim::WallSeg& w : region.walls()) {
            const float ax = f(w.a.x), ay = f(w.a.y), dx = f(w.b.x) - ax, dy = f(w.b.y) - ay, len = std::hypot(dx, dy);
            if (len < 0.1f || f(w.top) - f(w.a.z) < 2.2f) continue;
            add({ax + dx / 2, ay + dy / 2, dx / len, dy / len, len / 2, f(w.halfThick), f(w.a.z), f(w.top)});
        }
    }
    // The height the eye keeps above at (x, y): half a metre off what is there, far below everything where nothing is.
    float at(float x, float y) const {
        float best = -1e9f;
        const auto it = cells_.find(key(cell(x), cell(y)));
        if (it == cells_.end()) return best;
        for (const uint32_t i : it->second) {
            const Block& b = blocks_[i];
            const float dx = x - b.x, dy = y - b.y;
            const float out = std::hypot(std::max(0.0f, std::fabs(dx * b.ax + dy * b.ay) - b.hx), std::max(0.0f, std::fabs(dy * b.ax - dx * b.ay) - b.hy));
            const float over = b.top + kOff - std::max(0.0f, out - kOff) * kSlope;
            if (over > b.foot) best = std::max(best, over);
        }
        return best;
    }

private:
    struct Block {
        float x, y, ax, ay, hx, hy, foot, top;
    };
    static constexpr float kCell = 32, kOff = 0.5f, kSlope = 4;
    static int32_t cell(float v) { return static_cast<int32_t>(std::floor(v / kCell)); }
    static uint64_t key(int32_t x, int32_t y) { return static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y); }
    void add(const Block& b) {
        const float r = std::hypot(b.hx, b.hy) + kOff * 2 + (b.top - b.foot) / kSlope;
        for (int32_t cy = cell(b.y - r); cy <= cell(b.y + r); ++cy)
            for (int32_t cx = cell(b.x - r); cx <= cell(b.x + r); ++cx) cells_[key(cx, cy)].push_back(static_cast<uint32_t>(blocks_.size()));
        blocks_.push_back(b);
    }
    std::vector<Block> blocks_;
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells_;
};

}  // namespace illyria::game
