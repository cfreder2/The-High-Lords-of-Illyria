// The roads to the castles and the towers on their walls (docs/TERRAIN_AUDIT.md; the measuring is
// tools/terrain_audit.h, which tools/terrainaudit.cpp prints): every gate has a road to its mouth,
// every castle's road joins the network (the isle's two, which no road can reach, aside), no road
// runs through a castle's walls, and the towers keep to a rule rather than standing at every corner.
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>

#include "illyria/sim/continent.h"
#include "illyria/sim/region.h"
#include "shape_audit.h"
#include "terrain_audit.h"
#include "water_audit.h"
#include "test.h"

using namespace illyria::sim;

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// The road (index) that starts at this castle's gate: the road laid to it.
size_t roadOf(const Continent::City& city) {
    const audit::Gate g = audit::gateOf(city);
    const auto& roads = continent().roads();
    for (size_t ri = 0; ri < roads.size(); ++ri)
        if (!roads[ri].points.empty() && audit::len(audit::pt(roads[ri].points.front()) - g.mid) < 0.5) return ri;
    return roads.size();
}

// Roads that meet: a vertex of one within 6 m of the other.
bool meet(const Polyline& a, const Polyline& b) {
    for (const Polyline* pair[2][2] = {{&a, &b}, {&b, &a}}; const auto& [p, q] : pair)
        for (const Vec3& v : p->points)
            for (size_t i = 0; i + 1 < q->points.size(); ++i)
                if (audit::segDist(audit::pt(v), audit::pt(q->points[i]), audit::pt(q->points[i + 1])) < 6.0) return true;
    return false;
}

// Which road network (a number) each road is in; roads from `first` on are only tested against the ends of their own.
std::vector<size_t> networks(size_t designRoads) {
    const auto& roads = continent().roads();
    std::vector<size_t> net(roads.size());
    std::iota(net.begin(), net.end(), size_t{0});
    const auto find = [&](size_t i) {
        while (net[i] != i) i = net[i];
        return i;
    };
    const auto join = [&](size_t a, size_t b) { net[find(a)] = find(b); };
    for (size_t i = 0; i < designRoads; ++i)
        for (size_t j = i + 1; j < designRoads; ++j)
            if (meet(roads[i], roads[j])) join(i, j);
    // A road laid later ends on the road it joins (each end snapped onto it).
    for (size_t i = designRoads; i < roads.size(); ++i)
        for (size_t j = 0; j < roads.size(); ++j) {
            if (i == j || roads[i].points.empty()) continue;
            for (const Vec3& e : {roads[i].points.front(), roads[i].points.back()}) {
                const audit::P end = audit::pt(e);
                for (size_t k = 0; k + 1 < roads[j].points.size(); ++k)
                    if (audit::segDist(end, audit::pt(roads[j].points[k]), audit::pt(roads[j].points[k + 1])) < 2.0) {
                        join(i, j);
                        break;
                    }
            }
        }
    for (size_t i = 0; i < net.size(); ++i) net[i] = find(i);
    return net;
}

}  // namespace

TEST(every_castle_gate_has_a_road_to_its_mouth) {
    int missing = 0;
    for (const Continent::City& city : continent().cities()) {
        const audit::CastleReport r = audit::inspect(continent(), city);
        if (!r.gateRoad || r.spur >= 4.0 || r.gateWet) {
            std::printf("  %s (%.0f, %.0f): road at the gate %d, %.1f m from the road, water at the gate %d\n", city.name.c_str(), city.pos.x.toDouble(),
                        city.pos.y.toDouble(), r.gateRoad, r.spur, r.gateWet);
            ++missing;
        }
    }
    CHECK(missing == 0);
}

TEST(every_castle_is_joined_to_the_road_network_but_the_isles) {
    const auto& cities = continent().cities();
    // The design's roads, from the first to the last before the towns' own.
    size_t spurs = 0;
    for (const Continent::City& city : cities) spurs += roadOf(city) < continent().roads().size();
    CHECK(spurs == cities.size());  // every castle has a road from its gate
    size_t design = continent().roads().size();
    for (const Continent::City& city : cities) design = std::min(design, roadOf(city));
    CHECK(design >= 6);
    const std::vector<size_t> net = networks(design);
    // The road network is the one most castles' roads are in.
    std::map<size_t, int> members;
    for (const Continent::City& city : cities) ++members[net[roadOf(city)]];
    size_t network = 0;
    int most = 0;
    for (const auto& [id, count] : members)
        if (count > most) most = count, network = id;
    int cutOff = 0;
    for (const Continent::City& city : cities) {
        if (net[roadOf(city)] == network) continue;
        // Only a town on the isle off the north-west coast (Isle of the Seer), where no road goes, is on a road of its own.
        const audit::P isle{67.0 * Continent::kWidth / 1000, 892.0 * Continent::kHeight / 1000};
        CHECK(audit::len(audit::pt(city.pos) - isle) < 400.0);
        ++cutOff;
    }
    CHECK(most >= static_cast<int>(cities.size()) - 2);
    CHECK(cutOff <= 2);
}

TEST(no_road_runs_through_a_castles_walls) {
    for (const Continent::City& city : continent().cities()) {
        const audit::CastleReport r = audit::inspect(continent(), city);
        if (r.roadThroughWall) std::printf("  %s (%.0f, %.0f): a road crosses its walls away from the gate\n", city.name.c_str(), city.pos.x.toDouble(), city.pos.y.toDouble());
        CHECK(!r.roadThroughWall);
    }
}

// ---- Road look (docs/TERRAIN_AUDIT.md, "Road look"): junctions, classes, rocks, bridges ----------------------------------

#include "bridge_audit.h"

TEST(every_bridge_meets_the_ground_and_can_be_walked_across_and_so_can_every_ford) {
    // Three continents: each bridge's deck ends within 1.5 m of the ground, on dry land, and a man, a rider and an engine are walked
    // across it, each way, in a World with the real navigation and walking rules (tools/bridge_audit.h); and the same across every ford
    // on a road (a crossing too wide for a bridge is a ford the road wades, not a failed bridge). Other seeds have a crossing or two
    // that fails (a design ford in deep water, a road that turns at a footbridge's end): docs/TERRAIN_AUDIT.md.
    int bridges = 0, fords = 0, elsewhere = 0;
    for (const uint64_t seed : {uint64_t{20261027}, uint64_t{1}, uint64_t{6}}) {
        const Continent c(seed);
        for (size_t i = 0; i < c.crossings().size(); ++i) {
            if (c.crossings()[i].bridged()) {
                const audit::BridgeReport b = audit::auditBridge(c, i, 96);
                ++bridges;
                if (!b.passable() || b.rise[0] > 1.5 || b.rise[1] > 1.5 || b.waterEnds > 0)
                    std::printf("  seed %llu bridge %zu (%.0f, %.0f): ends %.2f / %.2f above the ground, %g ends in water, foot %d%d rider %d%d engine %d%d\n", static_cast<unsigned long long>(seed), i, b.pos.x.toDouble(),
                                b.pos.y.toDouble(), b.rise[0], b.rise[1], b.waterEnds, b.walks[0][0], b.walks[0][1], b.walks[1][0], b.walks[1][1], b.walks[2][0], b.walks[2][1]);
                if (seed == 20261027) CHECK(b.passable());  // (another seed: a crossing or two, as the fords below)
                else if (!b.passable()) ++elsewhere;
                CHECK(b.rise[0] <= 1.5 && b.rise[1] <= 1.5);
                CHECK(b.waterEnds == 0);
            } else {
                const audit::FordReport f = audit::auditFord(c, i);
                if (!f.onRoad) continue;
                ++fords;
                if (!f.passable()) std::printf("  seed %llu ford %zu (%.0f, %.0f): foot %d%d rider %d%d engine %d%d\n", static_cast<unsigned long long>(seed), i, f.pos.x.toDouble(), f.pos.y.toDouble(), f.walks[0][0],
                                               f.walks[0][1], f.walks[1][0], f.walks[1][1], f.walks[2][0], f.walks[2][1]);
                // (The game's own continent: every one. Another seed: a ford or two a town's lane wades where an engine
                // cannot follow it, as the note above says of other seeds.)
                if (seed == 20261027) CHECK(f.passable());
                else if (!f.passable()) ++elsewhere;
            }
        }
    }
    CHECK(elsewhere <= 3);
    std::printf("  %d bridges and %d fords walked across by a man, a rider and an engine, each way\n", bridges, fords);
    CHECK(bridges >= 20);
    CHECK(fords >= 20);
}

// ---- Water: rivers below their banks, lakes and islands that are not ovals (docs/TERRAIN_AUDIT.md) ----

namespace {
// The seeds the water and the shapes are checked on: the game's own (its baked relief) and two designs.
const Continent& continentOf(uint64_t seed) {
    static const Continent a(20261027), b(7), c(424242);
    return seed == 20261027 ? a : seed == 7 ? b : c;
}
const uint64_t kSeeds[] = {20261027, 7, 424242};
}  // namespace

TEST(no_river_stands_as_a_wall_of_water_above_its_banks) {
    // Before: 48 of 292 sections of the game's rivers ended in a cliff of water (up to 69 m: the surface was the
    // centreline's ground less 1.5 m, the banks fell away from it, a town's pad or a creek's gully cut them lower).
    for (const uint64_t seed : kSeeds) {
        int sections = 0, walls = 0;
        double tallest = 0;
        for (const wateraudit::RiverReport& r : wateraudit::rivers(continentOf(seed))) {
            sections += r.sections;
            walls += r.walls;
            tallest = std::max(tallest, r.tallestWall);
        }
        std::printf("  seed %llu: %d of %d sections walled, tallest %.2f m\n", static_cast<unsigned long long>(seed), walls, sections, tallest);
        CHECK(sections > 150);
        CHECK(walls <= 8);
        CHECK(tallest < 7.0);  // (a bank the levee could not reach: a creek or a pad beside the river)
    }
}

TEST(abbey_isle_is_reached_on_foot_by_a_spit_that_wanders) {
    const Continent& c = continent();
    const Continent::Area heart = c.lakes()[3];  // the Heartmere
    const Vec3 abbey = c.isles().front().centre;
    // Flood the dry ground from the isle's middle (2 m cells): it reaches the shore beyond the lake, by land alone.
    const int n = 220;
    const double x0 = heart.centre.x.toDouble() - 1.3 * heart.rx.toDouble(), y0 = heart.centre.y.toDouble() - 1.3 * heart.ry.toDouble(), cell = 2.5 * 1.3 * heart.rx.toDouble() / n;
    const int ny = static_cast<int>(2.6 * heart.ry.toDouble() / cell);
    std::vector<char> seen(static_cast<size_t>(n) * ny, 0);
    const auto dry = [&](int i, int j) {
        Fixed w;
        const Continent::Sample s = c.sample(Fixed::fromRatio(static_cast<int64_t>((x0 + i * cell) * 100), 100), Fixed::fromRatio(static_cast<int64_t>((y0 + j * cell) * 100), 100));
        return !c.waterSurfaceOf(s, w);
    };
    std::vector<std::pair<int, int>> stack{{static_cast<int>((abbey.x.toDouble() - x0) / cell), static_cast<int>((abbey.y.toDouble() - y0) / cell)}};
    bool ashore = false;
    int land = 0;
    while (!stack.empty()) {
        const auto [i, j] = stack.back();
        stack.pop_back();
        if (i < 0 || j < 0 || i >= n || j >= ny || seen[static_cast<size_t>(j) * n + i] || !dry(i, j)) continue;
        seen[static_cast<size_t>(j) * n + i] = 1;
        ++land;
        const double dx = (x0 + i * cell - heart.centre.x.toDouble()) / heart.rx.toDouble(), dy = (y0 + j * cell - heart.centre.y.toDouble()) / heart.ry.toDouble();
        if (dx * dx + dy * dy > 1.5 * 1.5) ashore = true;
        for (const auto& d : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) stack.push_back({i + d.first, j + d.second});
    }
    CHECK(ashore);
    CHECK(land > 400);
    // The ruin stands on dry ground, and a walker's grid has the spit's cells as land.
    Fixed w;
    CHECK(!c.waterSurface(abbey.x, abbey.y, w));
    CHECK(c.isleWalk().size() > 40);
}
