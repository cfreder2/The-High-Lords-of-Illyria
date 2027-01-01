// Where a landless war's lords come ashore: eight ports on the sea, one to a nation, spread round Illyria's coast. They are
// found from the land itself (no place is typed in here): every stretch of open shore is tried, what will not do is thrown out
// (berthAt), of the rest the eight are kept that lie farthest from each other with a first village about as far from each
// (landings), and the nations are given theirs so that all of them land as near their old countries as can be.
// Deterministic: integers and fixed point, cells in their order; the same in every war on this island, whoever plays.
#include <algorithm>
#include <climits>
#include <map>
#include <queue>

#include "illyria/sim/conquest.h"

namespace illyria::sim {

namespace {

constexpr int32_t kDirs[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};  // (in the order of Conquest::efforts)

constexpr int32_t kNations = static_cast<int32_t>(Continent::kFactionCount);

Fixed fromMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }
int32_t mmOf(Fixed v) { return static_cast<int32_t>((v.raw * 1000) >> Fixed::kFracBits); }
Fixed half(int64_t n) { return Fixed::fromRatio(n, 2); }

// What stands in the way on the island: trees, rocks, houses, in squares of 16 m.
struct Standing {
    static constexpr int32_t kSquare = 16;
    std::map<std::pair<int32_t, int32_t>, std::vector<const Obstacle*>> squares;
    static int32_t of(Fixed v) { return static_cast<int32_t>((v / kSquare).floorToInt()); }
    explicit Standing(const Region& land) {
        for (const Obstacle& o : land.obstacles())
            if (o.solid) squares[{of(o.pos.x), of(o.pos.y)}].push_back(&o);
    }
    // How many stand within `reach` of the line from a to b.
    int32_t near(const Vec3& a, const Vec3& b, Fixed reach) const {
        const Vec3 d = (b - a).flat();
        const Fixed len2 = d.lengthSq();
        int32_t n = 0;
        for (int32_t y = of(min(a.y, b.y) - reach) - 1; y <= of(max(a.y, b.y) + reach) + 1; ++y)
            for (int32_t x = of(min(a.x, b.x) - reach) - 1; x <= of(max(a.x, b.x) + reach) + 1; ++x) {
                const auto it = squares.find({x, y});
                if (it == squares.end()) continue;
                for (const Obstacle* o : it->second) {
                    const Vec3 to = (o->pos - a).flat();
                    const Fixed t = len2 > Fixed::zero() ? min(max(to.dot(d) / len2, Fixed::zero()), Fixed::one()) : Fixed::zero();
                    const Fixed keep = reach + max(o->radius, max(o->halfX, o->halfY) * (o->kind == Obstacle::Kind::House ? 1 : 0));
                    n += (to - d * t).lengthSq() < keep * keep;
                }
            }
        return n;
    }
};

}  // namespace

const std::vector<Conquest::Cargo>& Conquest::cargo() {
    // (Clear of the pier's foot and of the way inland from it.)
    static const std::vector<Cargo> all = {{-250, 420, 75, 110, false}, {-400, 470, 75, 110, false}, {-330, 590, 60, 80, false}, {-130, 560, 40, 90, true},
                                           {-200, -400, 40, 90, true}, {-290, -400, 40, 90, true}, {-245, -480, 40, 90, true}, {-420, -470, 75, 110, false}};
    return all;
}

Deck Conquest::pierOf(const Port& p, const Region& land) {
    Deck d;
    d.dir = {Fixed::fromRatio(p.ox, 1000), Fixed::fromRatio(p.oy, 1000), Fixed::zero()};
    const Vec3 foot = Vec3{fromMm(p.x), fromMm(p.y), Fixed::zero()} - land.origin().flat();
    d.halfSpan = half(p.length);
    d.halfWidth = fromMm(kPierHalfWidthMm);
    d.centre = foot + d.dir * d.halfSpan;
    d.centre.z = land.terrain().heightAt(foot.x, foot.y);
    d.foot = true;
    return d;
}

std::string Conquest::Port::way(int32_t toX, int32_t toY) const {
    const int32_t dx = toX - cx, dy = toY - cy;
    const std::string ns = 2 * std::abs(dy) > std::abs(dx) ? (dy > 0 ? "north" : "south") : "";
    return ns + (2 * std::abs(dx) > std::abs(dy) ? (dx > 0 ? "east" : "west") : "");
}

std::string Conquest::portName(const Port& p) const {
    const uint8_t faction = factionOf(p.side);
    for (const Continent::City& c : continent_.cities())
        if (c.capital && c.owner == faction) return c.name + " Landing";
    return "Landing";
}

std::vector<Obstacle> Conquest::portStones() const {
    std::vector<Obstacle> out;
    const Vec3 origin = region_->origin().flat();
    for (const Port& p : ports_) {
        const Vec3 foot = Vec3{fromMm(p.x), fromMm(p.y), Fixed::zero()} - origin, sea{Fixed::fromRatio(p.ox, 1000), Fixed::fromRatio(p.oy, 1000), Fixed::zero()}, left{-sea.y, sea.x, Fixed::zero()};
        for (const Cargo& g : cargo()) {
            Obstacle o;
            o.kind = Obstacle::Kind::Pillar;
            o.variant = Obstacle::kSiteStone;
            o.pos = foot + sea * Fixed::fromRatio(g.out, 100) + left * Fixed::fromRatio(g.left, 100);
            o.pos.z = region_->terrain().heightAt(o.pos.x, o.pos.y);
            o.radius = o.halfX = o.halfY = Fixed::fromRatio(g.r, 100);
            o.height = Fixed::fromRatio(g.h, 100);
            out.push_back(o);
        }
    }
    return out;
}

std::vector<Conquest::Port> Conquest::landings() const {
    // (Found once for an island: every war on it lands at the same.)
    static std::map<const Continent*, std::pair<uint64_t, std::vector<Port>>> found;
    const uint64_t print = continent_.seed() * 2 + continent_.baked();
    if (const auto it = found.find(&continent_); it != found.end() && it->second.first == print) return it->second.second;

    const std::shared_ptr<const Region> ground = land(continent_);
    const Region& rg = *ground;
    const Standing standing(rg);
    const Vec3 origin = rg.origin().flat();
    const auto at = [&](int32_t cx, int32_t cy) { return static_cast<size_t>(cy) * nx_ + cx; };
    const auto inland = [&](const Vec3& p) { return continent_.landform(p.x + origin.x, p.y + origin.y).land; };  // (metres from the sea's edge; at sea less than none)
    const auto wet = [&](const Vec3& p) { return rg.underWater(p.x, p.y); };

    // A pier and a berth on the shore by a cell in which a band can stand, if there is room for them.
    constexpr int32_t kWallsMetres = 95;  // (a longbow is loosed at men within fifty-five, half as far again from a height)
    constexpr int32_t kPassMetres = 40;
    const auto berthFrom = [&](int32_t cx, int32_t cy, int32_t east, int32_t north, Port& port) {
        const Vec3 mid = Vec3{Fixed::fromInt(centre(cx) + east), Fixed::fromInt(centre(cy) + north), Fixed::zero()} - origin;
        // Out of the bowshot of every wall, from its towers too: a garrison shoots at whoever stands in reach of it.
        for (const Continent::City& c : continent_.cities())
            if (c.walled && (c.pos.flat() - origin - mid).length() < c.radius + Fixed::fromInt(kWallsMetres)) return false;
        // The band: dry about it, hardly a tree among them, no deep water a man might be jostled into, no hillside.
        const Fixed most = Fixed::fromRatio(6, 5);  // (in two metres)
        int32_t rough = 0;
        for (int32_t y = -12; y <= 12; y += 2)
            for (int32_t x = -12; x <= 12; x += 2) {
                const Vec3 p = mid + Vec3{Fixed::fromInt(x), Fixed::fromInt(y), Fixed::zero()};
                if (rg.groundAt(p.x, p.y) == Ground::DeepWater || (std::max(std::abs(x), std::abs(y)) <= 10 && wet(p))) return false;
                const Fixed h = rg.terrain().heightAt(p.x, p.y);
                if (abs(rg.terrain().heightAt(p.x + Fixed::fromInt(2), p.y) - h) > most || abs(rg.terrain().heightAt(p.x, p.y + Fixed::fromInt(2)) - h) > most) ++rough;
            }
        if (rough > 17) return false;
        if (standing.near(mid, mid, Fixed::fromInt(10)) > 3) return false;
        // Straight out to sea: the way the shore falls.
        const Fixed step = Fixed::fromInt(24);
        const Vec3 rise{inland(mid + Vec3{step, {}, {}}) - inland(mid - Vec3{step, {}, {}}), inland(mid + Vec3{{}, step, {}}) - inland(mid - Vec3{{}, step, {}}), Fixed::zero()};
        const Fixed steep = rise.length();
        if (steep < Fixed::fromInt(12)) return false;
        const Vec3 sea = -rise / steep, left{-sea.y, sea.x, Fixed::zero()};
        for (const int32_t aside : {0, 6, -6, 12, -12, 18, -18, 24, -24}) {
            const Vec3 from = mid + left * Fixed::fromInt(aside);
            int32_t edge = 0;  // (half metres)
            while (edge < 110 && !wet(from + sea * half(edge))) ++edge;
            if (edge < 22 || edge == 110) continue;
            const Fixed water = rg.waterSurfaceAt((from + sea * half(edge + 4)).x, (from + sea * half(edge + 4)).y);
            if (water.raw == Region::kDryRaw) continue;
            // Its foot: where the shore stands as high over the sea as its deck will.
            int32_t foot = edge;
            const auto over = [&](int32_t k) { const Vec3 p = from + sea * half(k); return rg.terrain().heightAt(p.x, p.y) - water; };
            while (foot > 0 && edge - foot < 32 && over(foot) < Fixed::fromRatio(9, 10)) --foot;
            if (foot < 26 || edge - foot == 32 || over(foot) > Fixed::fromRatio(8, 5) || over(foot - 12) > Fixed::fromInt(5)) continue;
            const Vec3 root = from + sea * half(foot);
            // Out to where a ship floats, and room for one there.
            int32_t length = 14;
            const auto deep = [&](const Vec3& p) { return wet(p) ? water - rg.terrain().heightAt(p.x, p.y) : Fixed::zero(); };
            while (length <= 40 && deep(root + sea * Fixed::fromInt(length - 5)) < Fixed::fromRatio(5, 4)) length += 2;
            if (length > 40) continue;
            length += 6;
            const Vec3 end = root + sea * Fixed::fromInt(length);
            if (standing.near(root - sea * Fixed::fromInt(2), end, Fixed::fromRatio(5, 2)) > 0) continue;
            bool ok = true;
            for (int32_t k = 0; k <= 2 * length && ok; ++k) {  // (no land, and nothing higher than its deck, under it on the way)
                const Vec3 p = root + sea * half(k);
                ok = k <= edge - foot || wet(p);
            }
            for (const int32_t far : {60, 100, 140, 180}) ok = ok && inland(root + sea * Fixed::fromInt(far)) < Fixed::zero();
            // The sea, not a river's mouth nor a lake by it.
            for (const Vec3& p : {root, end}) {
                const Continent::Sample s = continent_.sample(p.x + origin.x, p.y + origin.y);
                ok = ok && !s.inLake && !s.inBasin && s.riverDist > s.riverHalfWidth + Fixed::fromInt(30) && s.streamDist > s.streamHalfWidth + Fixed::fromInt(12);
            }
            // The stores on the beach: on dry ground, among nothing.
            for (const Cargo& g : cargo()) {
                const Vec3 p = root + sea * Fixed::fromRatio(g.out, 100) + left * Fixed::fromRatio(g.left, 100);
                ok = ok && !wet(p) && standing.near(p, p, Fixed::fromRatio(g.r + 60, 100)) == 0 && abs(rg.terrain().heightAt(p.x, p.y) - water) < Fixed::fromInt(4);
            }
            if (!ok) continue;
            for (const bool hand : {true, false}) {
                const Vec3 berth = root + left * (hand ? Fixed::fromRatio(9, 2) : -Fixed::fromRatio(9, 2));
                const Vec3 stern = berth + sea * Fixed::fromInt(length - 16), bow = berth + sea * Fixed::fromInt(length);
                if (standing.near(stern, bow, Fixed::fromInt(3)) > 0 || !wet(stern) || deep((stern + bow) * Fixed::fromRatio(1, 2)) < Fixed::one()) continue;
                const Vec3 out = root + origin;
                port.cx = cx, port.cy = cy;
                port.bx = mmOf(mid.x + origin.x), port.by = mmOf(mid.y + origin.y);
                port.x = mmOf(out.x), port.y = mmOf(out.y);
                port.ox = mmOf(sea.x), port.oy = mmOf(sea.y);
                port.length = length;
                port.left = hand;
                return true;
            }
        }
        return false;
    };

    const auto berthAt = [&](int32_t cx, int32_t cy, Port& port) {
        // (From the cell's middle outward: every ten metres, to near its edges.)
        for (int32_t ring = 0; ring <= 2; ++ring)
            for (int32_t north = -ring; north <= ring; ++north)
                for (int32_t east = -ring; east <= ring; ++east)
                    if (std::max(std::abs(north), std::abs(east)) == ring && berthFrom(cx, cy, east * 10, north * 10, port)) return true;
        return false;
    };

    // For every cell the march to the nearest village, the first town a lord with a warband can take, by a way such a band can
    // go: not through a walled town nor by it under its bows (marchField walks in at any gate), nor by a mountain pass (a road
    // one man wide between the peaks, where a whole band is a day in a jam).
    std::vector<int32_t> homes(kNations, -1);
    std::vector<uint8_t> closed(static_cast<size_t>(nx_) * ny_, 0);
    for (int32_t cy = 0; cy < ny_; ++cy)
        for (int32_t cx = 0; cx < nx_; ++cx) {
            int32_t peaks = 0;
            for (int32_t y = std::max(0, cy - 1); y <= std::min(ny_ - 1, cy + 1); ++y)
                for (int32_t x = std::max(0, cx - 1); x <= std::min(nx_ - 1, cx + 1); ++x) peaks += terrain_[at(x, y)] == Lay::Mountain;
            bool shut = peaks >= 4;
            const Vec3 here{Fixed::fromInt(centre(cx)), Fixed::fromInt(centre(cy)), Fixed::zero()};
            for (const Continent::City& c : continent_.cities()) shut = shut || (c.walled && (c.pos.flat() - here).length() < c.radius + Fixed::fromInt(kPassMetres));
            closed[at(cx, cy)] = shut;
        }
    std::vector<int64_t> village(closed.size(), INT64_MAX);  // (mm)
    std::vector<int32_t> whose(closed.size(), -1);           // ... and which it is
    using Node = std::pair<int64_t, int32_t>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;
    for (size_t i = 0; i < cities_.size(); ++i) {
        const Continent::City& city = continent_.cities()[i];
        if (city.capital && city.owner < kNations) homes[city.owner] = static_cast<int32_t>(i);
        if (city.walled) continue;
        const int32_t cell = static_cast<int32_t>(at(cities_[i].cx, cities_[i].cy));
        village[static_cast<size_t>(cell)] = 0, whose[static_cast<size_t>(cell)] = static_cast<int32_t>(i);
        open.push({0, cell});
    }
    const std::vector<int32_t>& effort = efforts(Gait::Foot);
    while (!open.empty()) {
        const auto [d, cur] = open.top();
        open.pop();
        if (d > village[static_cast<size_t>(cur)]) continue;
        for (int32_t k = 0; k < 8; ++k) {
            const int32_t x = cur % nx_ + kDirs[k][0], y = cur / nx_ + kDirs[k][1];
            if (x < 0 || y < 0 || x >= nx_ || y >= ny_ || closed[at(x, y)]) continue;
            const int32_t step = effort[at(x, y) * 8 + static_cast<size_t>((k + 4) % 8)];  // (from there to here)
            if (step == kClosed || d + step >= village[at(x, y)]) continue;
            village[at(x, y)] = d + step, whose[at(x, y)] = whose[static_cast<size_t>(cur)];
            open.push({d + step, static_cast<int32_t>(at(x, y))});
        }
    }
    struct Shore {
        Port port;
        int32_t village = 0, whose = -1;
    };
    std::vector<Shore> shores;
    for (int32_t cy = 2; cy < ny_ - 2; ++cy)
        for (int32_t cx = 2; cx < nx_ - 2; ++cx) {
            const size_t k = at(cx, cy);
            if (terrain_[k] != Lay::Plain && terrain_[k] != Lay::Hill && terrain_[k] != Lay::Forest && terrain_[k] != Lay::Road) continue;
            // By land from every nation's old capital, and a village within a march, but out of its sight and every wall's bowshot.
            if (std::any_of(homes.begin(), homes.end(), [&](int32_t home) { return home < 0 || marchField(home)[k] == UINT16_MAX; })) continue;
            if (village[k] < 85000 || village[k] > 1200000) continue;
            bool clear = false;
            for (int32_t y = -2; y <= 2; ++y)
                for (int32_t x = -2; x <= 2; ++x)
                    clear = clear || (navigable(cx + x, cy + y) && continent_.landform(Fixed::fromInt(centre(cx + x)), Fixed::fromInt(centre(cy + y))).land < Fixed::zero());
            for (size_t i = 0; i < cities_.size() && clear; ++i) {
                const int32_t dx = cities_[i].cx - cx, dy = cities_[i].cy - cy, off = continent_.cities()[i].walled ? 12 : 5;
                clear = dx * dx + dy * dy >= off;
            }
            for (const SiteState& s : sites_) clear = clear && std::max(std::abs(s.cx - cx), std::abs(s.cy - cy)) >= 3;
            Shore s;
            if (!clear || !berthAt(cx, cy, s.port)) continue;
            s.village = static_cast<int32_t>(village[k] / 1000), s.whose = whose[k];
            shores.push_back(s);
        }
    std::vector<Port> ports;
    if (shores.size() >= static_cast<size_t>(kNations)) {
        // The eight: as far from each other as may be, and no lord's first village much farther off than another's. From every
        // shore in turn the farthest from those chosen is added; then one is changed for another as long as that is better.
        using Eight = std::vector<int32_t>;
        const int32_t n = static_cast<int32_t>(shores.size());
        std::vector<int32_t> gap(static_cast<size_t>(n) * n);
        for (int32_t a = 0; a < n; ++a)
            for (int32_t b = 0; b < n; ++b)
                gap[static_cast<size_t>(a) * n + b] = static_cast<int32_t>(Vec3{Fixed::fromInt((shores[a].port.x - shores[b].port.x) / 1000), Fixed::fromInt((shores[a].port.y - shores[b].port.y) / 1000), Fixed::zero()}.length().floorToInt());
        const auto worth = [&](const Eight& e) {
            int32_t least = INT32_MAX, near = INT32_MAX, far = 0;
            int64_t sum = 0, rivals = 0;
            for (size_t i = 0; i < e.size(); ++i) {
                near = std::min(near, shores[e[i]].village), far = std::max(far, shores[e[i]].village);
                int32_t mine = INT32_MAX;
                for (size_t j = 0; j < e.size(); ++j)
                    if (j != i) mine = std::min(mine, gap[static_cast<size_t>(e[i]) * n + e[j]]), rivals += shores[e[i]].whose == shores[e[j]].whose;
                least = std::min(least, mine), sum += mine;
            }
            return int64_t{least} * 16 + sum - int64_t{far - near} * 8 - rivals * 100000;  // (and no two at the gate of one village)
        };
        Eight best;
        int64_t most = INT64_MIN;
        for (int32_t first = 0; first < n; ++first) {
            Eight e{first};
            while (e.size() < static_cast<size_t>(kNations)) {
                int32_t pick = 0, off = -1;
                for (int32_t k = 0; k < n; ++k) {
                    int32_t d = INT32_MAX;
                    for (const int32_t i : e) d = std::min(d, gap[static_cast<size_t>(k) * n + i]);
                    if (d > off) off = d, pick = k;
                }
                e.push_back(pick);
            }
            int64_t have = worth(e);
            for (bool better = true; better;) {
                better = false;
                for (size_t i = 0; i < e.size(); ++i)
                    for (int32_t k = 0; k < n; ++k) {
                        if (std::find(e.begin(), e.end(), k) != e.end()) continue;
                        const int32_t was = e[i];
                        e[i] = k;
                        if (const int64_t w = worth(e); w > have) have = w, better = true;
                        else e[i] = was;
                    }
            }
            if (have > most) most = have, best = e;
        }
        std::sort(best.begin(), best.end());
        // Whose is which: the least of all their marches home together, each squared (nobody pays for the others' ease).
        constexpr int32_t kAll = 1 << kNations;
        std::vector<int64_t> cost(kAll, INT64_MAX);
        std::vector<int32_t> took(kAll, -1);
        cost[0] = 0;
        for (int32_t mask = 0; mask + 1 < kAll; ++mask) {
            if (cost[mask] == INT64_MAX) continue;
            const int32_t nation = __builtin_popcount(static_cast<unsigned>(mask));
            const std::vector<uint16_t>& home = marchField(homes[nation]);
            for (int32_t k = 0; k < kNations; ++k) {
                if (mask >> k & 1) continue;
                const int64_t d = home[at(shores[best[k]].port.cx, shores[best[k]].port.cy)];
                if (const int64_t c = cost[mask] + d * d; c < cost[mask | 1 << k]) cost[mask | 1 << k] = c, took[mask | 1 << k] = k;
            }
        }
        ports.resize(kNations);
        for (int32_t nation = kNations - 1, mask = kAll - 1; nation >= 0; --nation) {
            const int32_t k = took[mask];
            ports[nation] = shores[best[k]].port;
            ports[nation].side = static_cast<uint8_t>(nation);
            mask &= ~(1 << k);
        }
    }
    found[&continent_] = {print, ports};
    return ports;
}

void Conquest::initWarbands() {
    const std::vector<Port> all = landings();
    ports_.clear();
    for (uint8_t side = 0; side < sides_.size(); ++side) {
        const uint8_t faction = factionOf(side);
        if (homeOf(side) < 0 || !inGame(faction) || faction >= all.size()) continue;
        Port p = all[faction];
        p.side = side;
        ports_.push_back(p);
        const std::string& of = continent_.cities()[static_cast<size_t>(homeOf(side))].name;
        startWarband(side, faction, p.cx, p.cy, of);
        // (With their backs to the sea.)
        stacks_.back().hx = -p.ox, stacks_.back().hy = -p.oy;
        // The village this band would come to first, by the way it would go itself (round the walled towns).
        int32_t v = -1, soon = kClosed;
        std::vector<std::pair<int32_t, int32_t>> way;
        for (size_t i = 0; i < cities_.size(); ++i) {
            if (continent_.cities()[i].walled || marchField(static_cast<int32_t>(i))[static_cast<size_t>(p.cy) * nx_ + p.cx] > 1500) continue;
            if (!planRoute(stacks_.back(), cities_[i].cx, cities_[i].cy, way) || way.empty()) continue;
            if (const int32_t t = routeTime(stacks_.back(), way); t < soon) soon = t, v = static_cast<int32_t>(i);
        }
        ports_.back().village = v;
        deed(side, "We have landed. The darkness has corrupted portions of this land. We must secure shelter before the night.");
    }
}

}  // namespace illyria::sim
