// The Long Walk as a map (road_map.h).
#include "illyria/game/road_map.h"

#include <algorithm>
#include <cmath>
#include <queue>

#include "illyria/game/march.h"

namespace illyria::game {

namespace {

constexpr int kStep = 10;  // metres to a square of the way-finding
constexpr int kCols = sim::Continent::kWidth / kStep, kRows = sim::Continent::kHeight / kStep;

float segmentAway(RoadPoint p, RoadPoint a, RoadPoint b) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
    const float t = len > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len, 0.0f, 1.0f) : 0;
    return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

// What a step on each square costs a marching army: little on a road, more over the fields, most through water.
// (`pass`: the last march, from Briarwick over the mountain to the castle. Not by the roads, which would take them back the way
// they came: straight over, where the mountain is lowest.)
std::vector<float> groundCost(const sim::Continent& c, bool pass) {
    std::vector<float> cost(static_cast<size_t>(kCols) * kRows, 0);
    for (int y = 0; y < kRows; ++y)
        for (int x = 0; x < kCols; ++x) {
            const sim::Fixed fx = sim::Fixed::fromInt(x * kStep + kStep / 2), fy = sim::Fixed::fromInt(y * kStep + kStep / 2);
            sim::Fixed surface;
            cost[static_cast<size_t>(y) * kCols + static_cast<size_t>(x)] = c.waterSurface(fx, fy, surface) ? 60.0f : 3.0f;
            if (pass && x > kCols / 2) {
                const float m = static_cast<float>(c.landform(fx, fy).mountain.toDouble());
                cost[static_cast<size_t>(y) * kCols + static_cast<size_t>(x)] *= 1 + m / 90 + (m > 50 ? 6.0f : 0.0f);
            }
        }
    if (pass) return cost;
    for (const sim::Polyline& r : c.roads())
        for (size_t i = 0; i + 1 < r.points.size(); ++i) {
            const double ax = r.points[i].x.toDouble(), ay = r.points[i].y.toDouble(), bx = r.points[i + 1].x.toDouble(), by = r.points[i + 1].y.toDouble();
            const int n = std::max(1, static_cast<int>(std::hypot(bx - ax, by - ay) / (kStep * 0.5)));
            for (int k = 0; k <= n; ++k) {
                const int x = static_cast<int>((ax + (bx - ax) * k / n) / kStep), y = static_cast<int>((ay + (by - ay) * k / n) / kStep);
                if (x >= 0 && y >= 0 && x < kCols && y < kRows) cost[static_cast<size_t>(y) * kCols + static_cast<size_t>(x)] = 1.0f;  // (bridges and fords too)
            }
        }
    return cost;
}

std::vector<RoadPoint> way(const std::vector<float>& cost, RoadPoint from, RoadPoint to) {
    const auto cellOf = [](RoadPoint p) { return std::clamp(static_cast<int>(p.y) / kStep, 0, kRows - 1) * kCols + std::clamp(static_cast<int>(p.x) / kStep, 0, kCols - 1); };
    const int a = cellOf(from), b = cellOf(to);
    std::vector<float> best(cost.size(), 1e30f);
    std::vector<int> back(cost.size(), -1);
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> open;
    const auto guess = [&](int k) { return std::hypot(static_cast<float>(k % kCols - b % kCols), static_cast<float>(k / kCols - b / kCols)); };
    best[static_cast<size_t>(a)] = 0;
    open.push({guess(a), a});
    while (!open.empty()) {
        const auto [sum, k] = open.top();
        open.pop();
        if (k == b) break;
        if (sum > best[static_cast<size_t>(k)] + guess(k) + 1e-3f) continue;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = k % kCols + dx, y = k / kCols + dy;
                if ((!dx && !dy) || x < 0 || y < 0 || x >= kCols || y >= kRows) continue;
                const int n = y * kCols + x;
                const float d = best[static_cast<size_t>(k)] + (dx && dy ? 1.41421f : 1.0f) * (cost[static_cast<size_t>(k)] + cost[static_cast<size_t>(n)]) / 2;
                if (d >= best[static_cast<size_t>(n)]) continue;
                best[static_cast<size_t>(n)] = d;
                back[static_cast<size_t>(n)] = k;
                open.push({d + guess(n), n});
            }
    }
    std::vector<RoadPoint> line;
    for (int k = b; k >= 0; k = back[static_cast<size_t>(k)]) line.push_back({static_cast<float>(k % kCols * kStep + kStep / 2), static_cast<float>(k / kCols * kStep + kStep / 2)});
    std::reverse(line.begin(), line.end());
    line.front() = from, line.back() = to;
    // (The squares' corners rounded off.)
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<RoadPoint> s = line;
        for (size_t i = 1; i + 1 < line.size(); ++i) s[i] = {(line[i - 1].x + line[i].x * 2 + line[i + 1].x) / 4, (line[i - 1].y + line[i].y * 2 + line[i + 1].y) / 4};
        line = std::move(s);
    }
    return line;
}

RoadMap make(const sim::Continent& c) {
    RoadMap m;
    const auto pointOf = [](const sim::Vec3& v) { return RoadPoint{static_cast<float>(v.x.toDouble()), static_cast<float>(v.y.toDouble())}; };
    for (int k = 0; k < March::kBattles; ++k) {
        const March::Stage& st = March::stageInfo(k);
        RoadMap::Stop s{st.name, {}, !st.road(), st.scenario == Scenario::Capital};
        if (!st.road()) {
            for (const sim::Continent::City& t : c.cities())
                if (t.name == st.town) s.at = pointOf(t.pos);
        } else {
            s.at = pointOf(st.scenario == Scenario::Field ? c.field() : c.crossings().front().pos);
        }
        m.stops.push_back(s);
    }
    // They land on the shore west of the first town.
    RoadPoint shore = m.stops.front().at;
    while (shore.x > 20 && c.landDistance(sim::Fixed::fromInt(static_cast<int>(shore.x) - 20), sim::Fixed::fromInt(static_cast<int>(shore.y))) > sim::Fixed::zero()) shore.x -= 4;
    m.stops.insert(m.stops.begin(), {"The Landing", shore, false, false});
    const std::vector<float> cost = groundCost(c, false), over = groundCost(c, true);
    for (size_t k = 0; k + 1 < m.stops.size(); ++k) m.legs.push_back(way(k + 2 == m.stops.size() ? over : cost, m.stops[k].at, m.stops[k + 1].at));
    return m;
}

}  // namespace

const RoadMap& roadMap(const sim::Continent& c) {
    static RoadMap kept;
    static uint64_t of = 0;
    if (kept.stops.empty() || of != c.seed()) kept = make(c), of = c.seed();
    return kept;
}

std::vector<uint8_t> RoadMap::light(const RoadMap& road, int won, int& cols, int& rows) {
    cols = sim::Continent::kWidth / kCell, rows = sim::Continent::kHeight / kCell;
    std::vector<uint8_t> out(static_cast<size_t>(cols) * static_cast<size_t>(rows), kDark);
    constexpr float kFull = 190, kEdge = 150;  // metres to each side of the way in full light, and over which it fails
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < cols; ++x) {
            const RoadPoint p{(static_cast<float>(x) + 0.5f) * kCell, (static_cast<float>(y) + 0.5f) * kCell};
            float away = std::hypot(p.x - road.stops[0].at.x, p.y - road.stops[0].at.y);  // (where they landed is always in the light)
            for (int k = 0; k < won && k < static_cast<int>(road.legs.size()); ++k) {
                const std::vector<RoadPoint>& leg = road.legs[static_cast<size_t>(k)];
                for (size_t i = 0; i + 4 < leg.size(); i += 4) away = std::min(away, segmentAway(p, leg[i], leg[i + 4]));
                const RoadPoint end = road.stops[static_cast<size_t>(k) + 1].at;
                away = std::min(away, std::hypot(p.x - end.x, p.y - end.y));
            }
            const float lit = std::clamp(1 - (away - kFull) / kEdge, 0.0f, 1.0f);
            out[static_cast<size_t>(y) * static_cast<size_t>(cols) + static_cast<size_t>(x)] = static_cast<uint8_t>(static_cast<float>(kDark) + static_cast<float>(255 - kDark) * lit);
        }
    if (won >= static_cast<int>(road.legs.size())) std::fill(out.begin(), out.end(), uint8_t{255});  // the castle down: all of it
    return out;
}

}  // namespace illyria::game
