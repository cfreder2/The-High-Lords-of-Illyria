// Where to fight a match (mode.h): named places read from the continent, and
// on the battlefield cut there, the hill to hold and firm ground to stand on.
// Fixed point throughout: every peer picks the same field and the same hill.
#include <algorithm>

#include "illyria/game/mode.h"

namespace illyria::game {

using sim::Fixed;
using sim::Vec3;

namespace {

Fixed m(int64_t metres) { return Fixed::fromInt(metres); }

// How far the ground here stands above the land around it (at `reach`), by
// the land's broad shape: a knoll on the way is not a hill.
Fixed prominence(const sim::Continent& c, Fixed x, Fixed y, Fixed h, int64_t reach) {
    static constexpr int kDirs[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
    Fixed sum;
    for (const auto& d : kDirs) {
        const int64_t k = d[0] != 0 && d[1] != 0 ? reach * 7 / 10 : reach;  // the diagonals as far out
        const sim::Continent::Sample s = c.sample(x + m(d[0] * k), y + m(d[1] * k));
        sum += s.height - s.relief;
    }
    return h - sum / 8;
}

// Dry, open land a battle can be fought on.
bool fieldable(const sim::Continent& c, Fixed x, Fixed y, sim::Continent::Sample& s) {
    s = c.sample(x, y);
    Fixed surface;
    if (s.land <= Fixed::zero() || c.waterSurfaceOf(s, surface)) return false;
    const sim::Ground g = c.landGround(x, y, s.height, s.mountain, s.roadDist);
    return g != sim::Ground::Rock && g != sim::Ground::Swamp;
}

// Clear of the towns (their walls make another kind of battle). The towns
// stand close together since the map shrank to a third, so a field may have
// some at its edge; the place keeps kTownGap from their walls, as far out as
// the Horde's waves form up (HordeMode::kSpawnM) and CTF's flags stand.
constexpr int64_t kTownGap = 150;
bool clearOfTowns(const sim::Continent& c, const Vec3& p, int64_t gap) {
    for (const sim::Continent::City& city : c.cities())
        if ((city.pos - p).flat().length() < city.radius + m(gap)) return false;
    return true;
}

const sim::Continent::City* nearestCity(const sim::Continent& c, const Vec3& p) {
    const sim::Continent::City* best = nullptr;
    for (const sim::Continent::City& city : c.cities())
        if (!best || (city.pos - p).flat().lengthSq() < (best->pos - p).flat().lengthSq()) best = &city;
    return best;
}

// Inside the continent with room for a field round it (a match's field
// reaches about 270 m from its middle; beyond the coast is sea).
bool roomFor(const Vec3& p) {
    const int64_t kMargin = 300;
    return p.x > m(kMargin) && p.y > m(kMargin) && p.x < m(sim::Continent::kWidth - kMargin) &&
           p.y < m(sim::Continent::kHeight - kMargin);
}

bool openGround(sim::Ground g) {
    return g == sim::Ground::Plains || g == sim::Ground::Road || g == sim::Ground::Sand || g == sim::Ground::Mud;
}

}  // namespace

bool narrowPlace(const std::string& name) {
    // (The ruin on its isle in the lake: capture the flag's western flag stands in a pocket of land closed by creeks
    // crossed only by footbridges.)
    static constexpr const char* kNarrow[] = {"The Drowned Abbey"};
    for (const char* n : kNarrow)
        if (name == n) return true;
    return false;
}

const char* placeKindName(Place::Kind k) {
    switch (k) {
        case Place::Kind::Hill: return "hill";
        case Place::Kind::Ford: return "ford";
        case Place::Kind::Bridge: return "bridge";
        case Place::Kind::Pass: return "pass";
        case Place::Kind::Ruin: return "ruin";
        case Place::Kind::Temple: return "temple";
    }
    return "place";
}

std::vector<Place> battlePlaces(const sim::Continent& c, bool narrow) {
    std::vector<Place> out;
    sim::Continent::Sample s;
    // Hills: the most prominent dry high ground, well apart, away from the towns.
    {
        struct Rise {
            Vec3 pos;
            Fixed prom;
        };
        std::vector<Rise> rises;
        const int64_t kStep = 107;
        for (int64_t y = 300; y < sim::Continent::kHeight - 300; y += kStep)
            for (int64_t x = 300; x < sim::Continent::kWidth - 300; x += kStep) {
                // Not a mountain: a hill a horde can climb. (The landmarks come by name, below.)
                if (!fieldable(c, m(x), m(y), s) || s.height < sim::Continent::peakHeight(15) || s.height > sim::Continent::peakHeight(165) ||
                    s.mountain > sim::Continent::peakHeight(55))
                    continue;
                if (c.landmarkAt(m(x), m(y))) continue;
                const Vec3 p{m(x), m(y), s.height};
                if (!clearOfTowns(c, p, kTownGap)) continue;
                const Fixed prom = prominence(c, m(x), m(y), s.height - s.relief, 260);
                if (prom >= m(4) && prom <= m(60)) rises.push_back({p, prom});
            }
        std::stable_sort(rises.begin(), rises.end(), [](const Rise& a, const Rise& b) { return a.prom > b.prom; });
        std::vector<Vec3> taken;
        for (const Rise& r : rises) {
            bool apart = true;
            for (const Vec3& t : taken) apart = apart && (t - r.pos).flat().length() > m(400);
            if (!apart) continue;
            taken.push_back(r.pos);
            const sim::Continent::City* city = nearestCity(c, r.pos);
            Place pl;
            pl.kind = Place::Kind::Hill;
            pl.name = city ? "Hill above " + city->name : "The Hill";
            pl.pos = r.pos;
            pl.score = 100 + static_cast<int32_t>(r.prom.floorToInt());
            out.push_back(pl);
            if (taken.size() >= 8) break;
        }
    }
    // The river crossings: fords to hold, bridges to keep.
    for (const sim::Continent::Crossing& x : c.crossings()) {
        if (!roomFor(x.pos) || !clearOfTowns(c, x.pos, kTownGap)) continue;
        Place pl;
        pl.kind = x.kind == sim::Continent::Crossing::Kind::Ford ? Place::Kind::Ford : Place::Kind::Bridge;
        pl.name = x.name;
        pl.pos = x.pos;
        pl.score = pl.kind == Place::Kind::Ford ? 80 : 60;
        out.push_back(pl);
    }
    // The passes through the mountains, named for their range.
    for (const Vec3& p : c.passes()) {
        const Vec3 at{p.x, p.y, Fixed::zero()};
        if (!roomFor(at)) continue;
        const sim::Continent::Ridge* ridge = nullptr;
        Fixed best = m(1000000);
        for (const sim::Continent::Ridge& r : c.ridges())
            for (const Vec3& q : r.line.points)
                if (const Fixed d = (q - at).flat().length(); d < best) {
                    best = d;
                    ridge = &r;
                }
        Place pl;
        pl.kind = Place::Kind::Pass;
        pl.name = ridge ? "Pass of the " + ridge->name : "The Pass";
        pl.pos = at;
        pl.score = 70;
        out.push_back(pl);
    }
    // The landmarks: the hills made by hand to hold, and the gorges.
    for (const sim::Continent::Landmark& lm : c.landmarks()) {
        if (!roomFor(lm.centre)) continue;
        Place pl;
        const bool hill = lm.kind != sim::Continent::Landmark::Kind::Gorge;
        pl.kind = hill ? Place::Kind::Hill : Place::Kind::Pass;
        const sim::Continent::City* city = nearestCity(c, lm.centre);
        pl.name = !lm.name.empty() ? lm.name : city ? "Gorge by " + city->name : "The Gorge";
        pl.pos = {lm.centre.x, lm.centre.y, hill ? lm.top : lm.centre.z};
        // A hill made by hand that a horde can climb from every side (the
        // Terraces' stepped fields) ranks as a hill found by search does, by
        // its height; Church Hill's crags strand men, so it ranks below.
        const bool climbable = lm.kind == sim::Continent::Landmark::Kind::Terraces;
        pl.score = climbable ? 100 + static_cast<int32_t>(lm.rise.floorToInt()) : lm.name.empty() ? 50 : 66;
        out.push_back(pl);
    }
    // Ruins and temples, the higher the better.
    for (const sim::Continent::Site& site : c.sites()) {
        if (site.kind == sim::Continent::Site::Kind::Sage || !roomFor(site.pos) || !clearOfTowns(c, site.pos, kTownGap)) continue;
        if (!fieldable(c, site.pos.x, site.pos.y, s)) continue;
        Place pl;
        pl.kind = site.kind == sim::Continent::Site::Kind::Ruin ? Place::Kind::Ruin : Place::Kind::Temple;
        pl.name = site.name;
        pl.pos = site.pos;
        const Fixed prom = prominence(c, site.pos.x, site.pos.y, s.height - s.relief, 300);
        pl.score = (pl.kind == Place::Kind::Ruin ? 72 : 55) + std::clamp<int32_t>(static_cast<int32_t>(prom.floorToInt()), -10, 20);
        out.push_back(pl);
    }
    if (!narrow) std::erase_if(out, [](const Place& p) { return narrowPlace(p.name); });
    // The recommended: the two best hills, the best ford, pass and ruin.
    std::stable_sort(out.begin(), out.end(), [](const Place& a, const Place& b) { return a.score > b.score; });
    int hills = 0;
    bool ford = false, pass = false, ruin = false;
    for (Place& pl : out) {
        if (pl.kind == Place::Kind::Hill && hills < 2) pl.recommended = ++hills > 0;
        else if (pl.kind == Place::Kind::Ford && !ford) pl.recommended = ford = true;
        else if (pl.kind == Place::Kind::Pass && !pass) pl.recommended = pass = true;
        else if (pl.kind == Place::Kind::Ruin && !ruin) pl.recommended = ruin = true;
    }
    std::stable_sort(out.begin(), out.end(), [](const Place& a, const Place& b) { return a.recommended > b.recommended; });
    return out;
}

sim::Vec3 highGround(const sim::Region& r, const sim::Vec3& near, int32_t searchM) {
    const sim::Terrain& t = r.terrain();
    const Fixed cell = t.cellSize();
    const int32_t n = t.cells();
    const int32_t reach = std::max(1, searchM / static_cast<int32_t>(cell.floorToInt()));
    const int32_t cx = static_cast<int32_t>((near.x / cell).floorToInt()), cy = static_cast<int32_t>((near.y / cell).floorToInt());
    struct Spot {
        Fixed score;
        int32_t ix, iy;
    };
    // Cells no one can fight on well: rock, water, or a face steeper than
    // about 25 degrees (2 m over a 4 m cell). The hilltop keeps clear of them
    // over the hill's whole radius, so it can be climbed from every side.
    const int32_t ring = 6;  // cells: about the hill rule's radius
    const auto rough = [&](int32_t ix, int32_t iy) {
        if (ix < 1 || iy < 1 || ix >= n || iy >= n) return true;
        const Fixed x = cell * ix, y = cell * iy;
        if (r.underWater(x, y) || r.groundAt(x, y) == sim::Ground::Rock) return true;
        return abs(t.sample(ix + 1, iy) - t.sample(ix, iy)) > m(2) || abs(t.sample(ix, iy + 1) - t.sample(ix, iy)) > m(2);
    };
    const int32_t x0 = std::max(1, cx - reach - ring), y0 = std::max(1, cy - reach - ring);
    const int32_t w = std::min(n - 1, cx + reach + ring) - x0 + 1, hgt = std::min(n - 1, cy + reach + ring) - y0 + 1;
    std::vector<uint8_t> bad(static_cast<size_t>(std::max(0, w * hgt)), 0);
    for (int32_t j = 0; j < hgt; ++j)
        for (int32_t i = 0; i < w; ++i) bad[static_cast<size_t>(j * w + i)] = rough(x0 + i, y0 + j);
    const auto gentle = [&](int32_t ix, int32_t iy) {
        for (int32_t dy = -ring; dy <= ring; ++dy)
            for (int32_t dx = -ring; dx <= ring; ++dx) {
                if (dx * dx + dy * dy > ring * ring) continue;
                const int32_t i = ix + dx - x0, j = iy + dy - y0;
                if (i < 0 || j < 0 || i >= w || j >= hgt || bad[static_cast<size_t>(j * w + i)]) return false;
            }
        return true;
    };
    std::vector<Spot> spots;
    for (int32_t iy = std::max(4, cy - reach); iy <= std::min(n - 4, cy + reach); ++iy)
        for (int32_t ix = std::max(4, cx - reach); ix <= std::min(n - 4, cx + reach); ++ix) {
            const int64_t dx = ix - cx, dy = iy - cy;
            if (dx * dx + dy * dy > static_cast<int64_t>(reach) * reach) continue;
            const Fixed x = cell * ix, y = cell * iy;
            if (r.underWater(x, y) || !openGround(r.groundAt(x, y))) continue;
            // Not a cliff: the samples a cell either side within 3 m.
            const Fixed h = t.sample(ix, iy);
            if (!gentle(ix, iy)) continue;
            // A metre of height is worth 40 m nearer the centre.
            const Fixed dist = Vec3{cell * dx, cell * dy, Fixed::zero()}.length();
            spots.push_back({h - dist / 40, ix, iy});
        }
    std::stable_sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.score > b.score; });
    // The best clear of trees, rocks and houses, that can be climbed to from
    // at least six of the eight compass edges of the field (where waves form up).
    int tries = 0;
    for (size_t k = 0; k < spots.size() && k < 400 && tries < 16; ++k) {
        const Vec3 p{cell * spots[k].ix, cell * spots[k].iy, Fixed::zero()};
        bool clear = true;
        for (const sim::Obstacle& o : r.obstacles())
            if (o.solid && (o.pos - p).flat().lengthSq() < m(6) * m(6)) {
                clear = false;
                break;
            }
        if (!clear) continue;
        ++tries;
        const std::vector<uint8_t> reached = reachFrom(r, p);
        int open = 0;
        for (int e = 0; e < 8; ++e) {
            const Vec3 edge = insideField(p + compass(e) * m(150), static_cast<int32_t>((cell * n).floorToInt()), 30);
            const Vec3 q = nearestReached(r, reached, edge, 30);
            open += !(q == edge) || reached[static_cast<size_t>((edge.y / cell).floorToInt() * (n + 1) + (edge.x / cell).floorToInt())];
        }
        if (open >= 6) return {p.x, p.y, t.heightAt(p.x, p.y)};
    }
    return firmGround(r, {near.x, near.y, Fixed::zero()}, searchM);
}

std::vector<uint8_t> reachFrom(const sim::Region& r, const sim::Vec3& from) {
    const sim::Terrain& t = r.terrain();
    const Fixed cell = t.cellSize();
    const int32_t n = t.cells() + 1;
    std::vector<uint8_t> seen(static_cast<size_t>(n) * n, 0);
    const auto walkable = [&](int32_t ix, int32_t iy) {
        const Fixed x = cell * ix, y = cell * iy;
        return !r.underWater(x, y) && sim::groundSpeed(r.groundAt(x, y)) > Fixed::zero();
    };
    const int32_t sx = std::clamp(static_cast<int32_t>((from.x / cell).floorToInt()), 0, n - 1);
    const int32_t sy = std::clamp(static_cast<int32_t>((from.y / cell).floorToInt()), 0, n - 1);
    std::vector<int32_t> queue{sy * n + sx};
    seen[static_cast<size_t>(sy * n + sx)] = 1;
    static constexpr int kSteps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (size_t head = 0; head < queue.size(); ++head) {
        const int32_t ix = queue[head] % n, iy = queue[head] / n;
        for (const auto& d : kSteps) {
            const int32_t jx = ix + d[0], jy = iy + d[1];
            if (jx < 0 || jy < 0 || jx >= n || jy >= n || seen[static_cast<size_t>(jy * n + jx)]) continue;
            // Steeper than about 37 degrees between samples: a cliff (the world's walls start at 45).
            if (abs(t.sample(jx, jy) - t.sample(ix, iy)) > m(3) || !walkable(jx, jy)) continue;
            seen[static_cast<size_t>(jy * n + jx)] = 1;
            queue.push_back(jy * n + jx);
        }
    }
    return seen;
}

sim::Vec3 nearestReached(const sim::Region& r, const std::vector<uint8_t>& reached, const sim::Vec3& p, int32_t searchM,
                         int32_t clearM) {
    const sim::Terrain& t = r.terrain();
    const Fixed cell = t.cellSize();
    const int32_t n = t.cells() + 1;
    if (reached.size() != static_cast<size_t>(n) * n) return p;
    const int32_t cx = std::clamp(static_cast<int32_t>((p.x / cell).floorToInt()), 0, n - 1);
    const int32_t cy = std::clamp(static_cast<int32_t>((p.y / cell).floorToInt()), 0, n - 1);
    const int32_t reach = std::max(1, searchM / static_cast<int32_t>(cell.floorToInt()));
    for (int32_t ring = 0; ring <= reach; ++ring)
        for (int32_t k = -ring; k <= ring; ++k) {
            const int32_t cand[4][2] = {{cx + k, cy - ring}, {cx + ring, cy + k}, {cx - k, cy + ring}, {cx - ring, cy - k}};
            for (const auto& c2 : cand) {
                if (c2[0] < 2 || c2[1] < 2 || c2[0] >= n - 2 || c2[1] >= n - 2 || !reached[static_cast<size_t>(c2[1] * n + c2[0])]) continue;
                const Fixed x = cell * c2[0], y = cell * c2[1];
                if (clearM > 0) {
                    if (!openGround(r.groundAt(x, y))) continue;
                    const Vec3 q{x, y, Fixed::zero()};
                    bool clear = true;
                    for (const sim::Obstacle& o : r.obstacles())
                        if (o.solid && (o.pos - q).flat().lengthSq() < m(clearM) * m(clearM)) {
                            clear = false;
                            break;
                        }
                    if (!clear) continue;
                }
                return {x, y, t.heightAt(x, y)};
            }
        }
    return p;
}

sim::Vec3 firmGround(const sim::Region& r, const sim::Vec3& p, int32_t searchM) {
    const sim::Terrain& t = r.terrain();
    const Fixed cell = t.cellSize();
    const int32_t n = t.cells();
    const int32_t cx = std::clamp(static_cast<int32_t>((p.x / cell).floorToInt()), 3, n - 3);
    const int32_t cy = std::clamp(static_cast<int32_t>((p.y / cell).floorToInt()), 3, n - 3);
    const auto good = [&](int32_t ix, int32_t iy) {
        if (ix < 3 || iy < 3 || ix > n - 3 || iy > n - 3) return false;
        const Fixed x = cell * ix, y = cell * iy;
        const sim::Ground g = r.groundAt(x, y);
        if (r.underWater(x, y) || g == sim::Ground::Rock || g == sim::Ground::DeepWater || sim::groundSpeed(g) == Fixed::zero()) return false;
        const Vec3 q{x, y, Fixed::zero()};
        for (const sim::Obstacle& o : r.obstacles()) {
            if (!o.solid) continue;
            // Clear of a building's walls (its footprint and 2 m round it), else 4 m from its middle.
            if (o.kind == sim::Obstacle::Kind::House ? abs(x - o.pos.x) < o.halfX + m(2) && abs(y - o.pos.y) < o.halfY + m(2)
                                                     : (o.pos - q).flat().lengthSq() < m(4) * m(4))
                return false;
        }
        for (const sim::Rampart& rp : r.ramparts())
            if ((rp.centre - q).flat().lengthSq() < m(90) * m(90)) return false;  // not in a castle
        for (const sim::Floor& f : r.floors()) {  // nor on a ruin's platform, its base or its stair, nor against them
            if (x > f.baseLo.x - m(2) && x < f.baseHi.x + m(2) && y > f.baseLo.y - m(2) && y < f.baseHi.y + m(2)) return false;
            const sim::Deck& d = r.decks()[f.stair];
            if (sim::Deck{d.centre, d.dir, d.halfSpan + m(2), d.halfWidth + m(2)}.contains(x, y)) return false;
        }
        return true;
    };
    // The point itself when its cell is good (not the cell's corner: a squad set out at a start mirrored round a flag is
    // set at its mirror image, not at the corner of a grid that is not mirrored; snapped down to it, the hosts at the
    // low corners of the field stood farther from the flag than the others, and lost: docs/BALANCE.md, "King of the Hill").
    if (good(cx, cy) && cx == (p.x / cell).floorToInt() && cy == (p.y / cell).floorToInt()) return {p.x, p.y, t.heightAt(p.x, p.y)};
    // Else rings outward, each in one order: the first good cell found.
    const int32_t reach = std::max(1, searchM / static_cast<int32_t>(cell.floorToInt()));
    for (int32_t ring = 0; ring <= reach; ++ring)
        for (int32_t k = -ring; k <= ring; ++k) {
            const int32_t cand[4][2] = {{cx + k, cy - ring}, {cx + ring, cy + k}, {cx - k, cy + ring}, {cx - ring, cy - k}};
            for (const auto& c2 : cand)
                if (good(c2[0], c2[1])) {
                    const Fixed x = cell * c2[0], y = cell * c2[1];
                    return {x, y, t.heightAt(x, y)};
                }
        }
    return {cell * cx, cell * cy, t.heightAt(cell * cx, cell * cy)};
}

}  // namespace illyria::game
