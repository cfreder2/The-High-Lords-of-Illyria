#include "illyria/sim/region.h"

#include <algorithm>

#include "illyria/sim/continent.h"
#include "illyria/sim/gait.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/noise.h"
#include "illyria/sim/rng.h"

namespace illyria::sim {

namespace {

constexpr Fixed m(int64_t v) { return Fixed::fromInt(v); }
constexpr Fixed r(int64_t num, int64_t den) { return Fixed::fromRatio(num, den); }
constexpr int32_t kCells = 256;
constexpr int64_t kCellSize = 4;
// The glade round a ruin where nothing grows (metres): past the 40 m its marches reach out to, with a hand to spare.
constexpr int64_t kRuinGlade = 46;
constexpr Fixed kWater = m(8);
// A gate holds 250 hit points a metre of its width: an 8 m town gate takes
// about a minute of hacking by a squad, or three or four good catapult stones.
constexpr int32_t kGateHpPerMetre = 250;
// The outer doors of a place with outworks (Continent::planOutworks) are double-leaved and iron-bound: this share of a
// plain gate's strength (percent), and a stone does them this share of what it does a plain gate. A siege train's whole
// load (eight stones: 600 a stone square on such doors, 4800 at the very most) does not open one: its men must come to
// the doors, through the works, or two trains be massed before one door (docs/BALANCE.md, "Outworks that cost").
// (Tried: twice the strength, a train left 6% and 13% of the two doors and the first fell at 66 s; three times, one
// train of four had its door down in 48 s with every stone square on it; four times, a planned storm with both trains on
// one door was still outside at fifteen minutes. Twice again on review 7, the engines at 90 m under the towers' bows: a
// door fell to two trains at 47 s, and at 450 gold the naive storm won 6 of 6; left at three times, and the besiegers'
// purse before such a place turned instead: Battle::kFortifiedOddsPct.)
constexpr int32_t kFortifiedGatePct = 300, kFortifiedStonePct = 67;

Vec3 P(int64_t x, int64_t y) { return {m(x), m(y), Fixed::zero()}; }

// Squared flat distance from (px, py) to segment ab.
Fixed segmentDistSq(Fixed px, Fixed py, const Vec3& a, const Vec3& b) {
    const Fixed dx = b.x - a.x, dy = b.y - a.y;
    const Fixed len2 = dx * dx + dy * dy;
    Fixed t;
    if (len2 > Fixed::zero()) t = clamp(((px - a.x) * dx + (py - a.y) * dy) / len2, Fixed::zero(), Fixed::one());
    const Fixed cx = a.x + dx * t - px, cy = a.y + dy * t - py;
    return cx * cx + cy * cy;
}

// Flat distance to a set of polylines, or `limit` if all are at least that far.
Fixed distanceTo(const std::vector<Polyline>& lines, Fixed px, Fixed py, Fixed limit) {
    Fixed best = limit * limit;
    for (const Polyline& l : lines) {
        for (size_t i = 0; i + 1 < l.points.size(); ++i) {
            const Vec3& a = l.points[i];
            const Vec3& b = l.points[i + 1];
            // Cheap bounding-box rejection before the exact test.
            if (px < min(a.x, b.x) - limit || px > max(a.x, b.x) + limit || py < min(a.y, b.y) - limit ||
                py > max(a.y, b.y) + limit) {
                continue;
            }
            best = min(best, segmentDistSq(px, py, a, b));
        }
    }
    return best >= limit * limit ? limit : sqrt(best);
}

// As Continent::Sample::roadDist: the metres from the nearest road's middle, less that road's half width there plus 3
// (a road's ground is where this is under 3), or `limit` if all are that far.
Fixed roadDistance(const std::vector<Polyline>& lines, Fixed px, Fixed py, Fixed limit) {
    Fixed best = limit;
    for (const Polyline& l : lines) {
        for (size_t i = 0; i + 1 < l.points.size(); ++i) {
            const Vec3& a = l.points[i];
            const Vec3& b = l.points[i + 1];
            const Fixed reach = limit + m(8);  // (a road is up to 7 m a side: its edge is nearer than its middle)
            if (px < min(a.x, b.x) - reach || px > max(a.x, b.x) + reach || py < min(a.y, b.y) - reach || py > max(a.y, b.y) + reach) continue;
            const Fixed dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
            Fixed t;
            if (len2 > Fixed::zero()) t = clamp(((px - a.x) * dx + (py - a.y) * dy) / len2, Fixed::zero(), Fixed::one());
            const Fixed cx = a.x + dx * t - px, cy = a.y + dy * t - py;
            const Fixed d = sqrt(cx * cx + cy * cy) - (l.widthAt(i, t) - m(3));
            best = min(best, max(Fixed::zero(), d));
        }
    }
    return best;
}

// Smooth bump: 1 at t = 0, 0 at |t| >= 1.
Fixed bump(Fixed t) {
    const Fixed a = abs(t);
    if (a >= Fixed::one()) return Fixed::zero();
    const Fixed s = Fixed::one() - a * a;
    return s * s;
}

Fixed flatDist(Fixed x, Fixed y, const Vec3& c) {
    const Fixed dx = x - c.x, dy = y - c.y;
    return sqrt(dx * dx + dy * dy);
}

}  // namespace

Fixed groundSpeed(Ground g) { return gaitSpeed(Gait::Foot, g); }

// A site's stones as the renderer's model of it has them: each a box (its
// middle and half sizes) or a column (round: its middle and radius), with
// its top, in thousandths of the site's size, unturned. Columns are pillars,
// the rest are blocks; men keep their standoff from both and routes go round
// them exactly (NavGrid), so a ring of columns does not wall in the ground
// it stands round.
struct SiteStone {
    int64_t x, y, hx, hy, top;
    bool round;
};

// The ruin: derived from its 3D model's own mesh (tools/models/ruin_stones.py,
// run by tools/models/ruin.py, which writes the model the renderer loads,
// game/web/models/ruin.bin): its floor, stair, base and stones.
#include "site_ruin.inc"
static_assert(kRuinModelSize == Continent::Site::kRuinSize, "the ruin's stones were derived at another size: rerun tools/models/ruin_stones.py");

const std::vector<SiteStone>& siteStones(Continent::Site::Kind k) {
    // The temple and the sage's tower follow the renderer's models of them
    // (game/render/meshes.cpp temple, sageTower; keep them together).
    // Two rows of six square columns either side of the hall, as drawn; the
    // hall (600 x 360) in fifteen blocks, none wider than a man looks round
    // him for stone (World::obstacleReach_).
    static const std::vector<SiteStone> temple = [] {
        std::vector<SiteStone> t;
        for (int side = 1; side >= -1; side -= 2)
            for (int i = 0; i < 6; ++i) t.push_back({-420 + i * 168, side * 250, 30, 30, 500, false});
        for (int j = -1; j <= 1; ++j)
            for (int i = -2; i <= 2; ++i) t.push_back({i * 120, j * 120, 60, 60, 450, false});
        return t;
    }();
    // The tower is a twelve-sided frustum, 0.3 of the site's size to its
    // corners at the foot: the circle through them.
    static const std::vector<SiteStone> sage = {{0, 0, 300, 300, 1150, true}};
    return k == Continent::Site::Kind::Ruin ? kRuinStones : k == Continent::Site::Kind::Temple ? temple : sage;
}

// A point of a site's model (thousandths of its size, unturned) where it
// stands: scaled and turned by its quarter turns, as the renderer turns it.
Vec3 sitePoint(int64_t x, int64_t y, Fixed size, int turns) {
    Fixed px = Fixed::fromRatio(x, 1000) * size, py = Fixed::fromRatio(y, 1000) * size;
    for (int k = 0; k < turns; ++k) {
        const Fixed t = px;
        px = -py;
        py = t;
    }
    return {px, py, Fixed::zero()};
}

bool Deck::contains(Fixed x, Fixed y) const {
    const Fixed dx = x - centre.x, dy = y - centre.y;
    if (abs(dx) > halfSpan + halfWidth || abs(dy) > halfSpan + halfWidth) return false;
    if (arc) {
        // Between the tower's face and the gallery's edge, and no further
        // round from dir than the gallery goes.
        const Fixed d2 = dx * dx + dy * dy;
        if (d2 > halfSpan * halfSpan || d2 < inner * inner) return false;
        const Fixed m = dx * dir.x + dy * dir.y, edge = d2 * cosHalf * cosHalf;
        return m >= Fixed::zero() ? cosHalf <= Fixed::zero() || m * m >= edge : cosHalf < Fixed::zero() && m * m <= edge;
    }
    return abs(dx * dir.x + dy * dir.y) <= halfSpan && abs(dx * dir.y - dy * dir.x) <= halfWidth;
}

Fixed Deck::heightAt(Fixed x, Fixed y) const {
    if (rampLo > Fixed::zero() || rampHi > Fixed::zero()) {
        const Fixed along = (x - centre.x) * dir.x + (y - centre.y) * dir.y;
        const auto clamp01 = [](Fixed v) { return v < Fixed::zero() ? Fixed::zero() : v > Fixed::one() ? Fixed::one() : v; };
        if (rampLo > Fixed::zero() && along < rampLo - halfSpan) return endLo + (centre.z - endLo) * clamp01((along + halfSpan) / rampLo);
        if (rampHi > Fixed::zero() && along > halfSpan - rampHi) return endHi + (centre.z - endHi) * clamp01((halfSpan - along) / rampHi);
        return centre.z;
    }
    if (rise == Fixed::zero() || halfSpan == Fixed::zero()) return centre.z;
    const Fixed along = (x - centre.x) * dir.x + (y - centre.y) * dir.y;
    return centre.z + rise * along / (halfSpan * 2);
}

namespace {
constexpr int64_t kGridCell = 16;
int32_t gridCell(Fixed v, int32_t n) {
    const int64_t f = v.floorToInt();
    return static_cast<int32_t>(std::clamp<int64_t>((f >= 0 ? f : f - kGridCell + 1) / kGridCell, 0, n - 1));
}
}  // namespace

void Region::buildGrids() const {
    if (deckGrid_.built) return;
    const int32_t n = std::max<int32_t>(1, static_cast<int32_t>((terrain_.size().floorToInt() + kGridCell - 1) / kGridCell));
    struct Box {
        Fixed x0, y0, x1, y1;
    };
    const auto build = [&](BoxGrid& g, const std::vector<Box>& boxes) {
        g.n = n;
        g.start.assign(static_cast<size_t>(n) * n + 1, 0);
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<uint32_t> fill(g.start.begin(), g.start.end() - 1);
            for (size_t k = 0; k < boxes.size(); ++k)
                for (int32_t y = gridCell(boxes[k].y0, n); y <= gridCell(boxes[k].y1, n); ++y)
                    for (int32_t x = gridCell(boxes[k].x0, n); x <= gridCell(boxes[k].x1, n); ++x) {
                        const size_t c = static_cast<size_t>(y) * n + x;
                        if (pass == 0) ++g.start[c + 1];
                        else g.items[fill[c]++] = static_cast<uint32_t>(k);
                    }
            if (pass == 0) {
                for (size_t c = 0; c < static_cast<size_t>(n) * n; ++c) g.start[c + 1] += g.start[c];
                g.items.assign(g.start.back(), 0);
            }
        }
        g.built = true;
    };
    std::vector<Box> boxes;
    for (const Deck& d : decks_) {
        const Fixed reach = d.halfSpan + d.halfWidth;
        deckReach_.push_back({d.centre.x, d.centre.y, reach});
        boxes.push_back({d.centre.x - reach, d.centre.y - reach, d.centre.x + reach, d.centre.y + reach});
    }
    build(deckGrid_, boxes);
    boxes.clear();
    for (const WallSeg& w : walls_) {
        const Fixed pad = w.halfThick + Fixed::one();
        boxes.push_back({min(w.a.x, w.b.x) - pad, min(w.a.y, w.b.y) - pad, max(w.a.x, w.b.x) + pad, max(w.a.y, w.b.y) + pad});
    }
    build(wallGrid_, boxes);
    boxes.clear();
    for (const Rampart& rp : ramparts_) {
        const Fixed big = Fixed::fromInt(1 << 20);
        Box b{big, big, -big, -big};
        const Fixed pad = rp.halfThick + Fixed::fromInt(2);
        for (const std::vector<Vec3>* pts : {&rp.way, &rp.corners})
            for (const Vec3& q : *pts) b = {min(b.x0, q.x - pad), min(b.y0, q.y - pad), max(b.x1, q.x + pad), max(b.y1, q.y + pad)};
        if (b.x0 > b.x1) b = {Fixed::zero(), Fixed::zero(), Fixed::zero(), Fixed::zero()};
        boxes.push_back(b);
    }
    build(rampGrid_, boxes);
    boxes.clear();
    for (const Gate& g : gates_) boxes.push_back({g.a.x - kGateReach, g.a.y - kGateReach, g.a.x + kGateReach, g.a.y + kGateReach});
    build(gateGrid_, boxes);
    boxes.clear();
    for (const Floor& f : floors_) boxes.push_back({f.baseLo.x, f.baseLo.y, f.baseHi.x, f.baseHi.y});
    build(floorBaseGrid_, boxes);
    boxes.clear();
    for (const Floor& f : floors_) {
        const Deck& d = decks_[f.stair];
        const Fixed reach = d.halfSpan + d.halfWidth;
        boxes.push_back({d.centre.x - reach, d.centre.y - reach, d.centre.x + reach, d.centre.y + reach});
    }
    build(floorStairGrid_, boxes);
}

void Region::cellsOf(const BoxGrid& g, Fixed x0, Fixed y0, Fixed x1, Fixed y1, std::vector<uint32_t>& out) {
    out.clear();
    const int32_t cx0 = gridCell(x0, g.n), cx1 = gridCell(x1, g.n), cy0 = gridCell(y0, g.n), cy1 = gridCell(y1, g.n);
    int32_t filled = 0;  // the cells that gave something
    for (int32_t y = cy0; y <= cy1; ++y)
        for (int32_t x = cx0; x <= cx1; ++x) {
            const size_t c = static_cast<size_t>(y) * g.n + x;
            if (g.start[c] == g.start[c + 1]) continue;
            out.insert(out.end(), g.items.begin() + g.start[c], g.items.begin() + g.start[c + 1]);
            ++filled;
        }
    if (filled > 1) {  // (one cell's list is already in order, and has none twice)
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
}

std::span<const uint32_t> Region::cellOf(const BoxGrid& g, Fixed x, Fixed y) {
    const size_t c = static_cast<size_t>(gridCell(y, g.n)) * g.n + gridCell(x, g.n);
    return {g.items.data() + g.start[c], g.items.data() + g.start[c + 1]};
}

std::span<const uint32_t> Region::decksAt(Fixed x, Fixed y) const {
    buildGrids();
    return cellOf(deckGrid_, x, y);
}

bool WallSeg::within(const Vec3& p, Fixed keep, Vec3& way, Fixed& push) const {
    const Vec3 ab = (b - a).flat();
    const Fixed len2 = ab.lengthSq();
    const Fixed t = len2 > Fixed::zero() ? (p - a).flat().dot(ab) / len2 : Fixed::zero();
    const Vec3 q = a + ab * clamp(t, Fixed::zero(), Fixed::one());
    const Vec3 d = (p - q).flat();
    const Fixed distSq = d.lengthSq();
    const Fixed reach = halfThick + keep;
    if (distSq >= reach * reach) return false;
    // By a gateway's side: flat, as it is built. (Rounded like the ends that run into towers it stood out half the wall's
    // thickness into the gateway from either side, and an eight-metre gate let men through three and a half metres of it.)
    if ((jambA && t < Fixed::fromRatio(1, 2)) || (jambB && t > Fixed::fromRatio(1, 2))) {
        const Fixed len = sqrt(len2);
        const Vec3 u = ab / len, end = t < Fixed::fromRatio(1, 2) ? a : b, off = t < Fixed::fromRatio(1, 2) ? -u : u;
        const Vec3 n{-u.y, u.x, Fixed::zero()}, rel = (p - end).flat();
        const Fixed past = rel.dot(off), across = rel.dot(n);
        if (past >= Fixed::zero()) {
            const Vec3 e = rel - n * clamp(across, -halfThick, halfThick);
            const Fixed far = e.length();
            if (far >= keep) return false;
            way = far > Fixed::zero() ? e / far : off;
            push = keep - far;
            return true;
        }
        if (-past < halfThick - abs(across)) {  // (just within the side's face: back out by it, not through the wall)
            way = off;
            push = keep - past;
            return true;
        }
    }
    const Fixed dist = sqrt(distSq);
    way = dist > Fixed::zero() ? d / dist : Vec3{-ab.y, ab.x, Fixed::zero()} / sqrt(len2);
    push = reach - dist;
    return true;
}

void Region::wallsNear(Fixed x0, Fixed y0, Fixed x1, Fixed y1, std::vector<uint32_t>& out) const {
    buildGrids();
    cellsOf(wallGrid_, x0, y0, x1, y1, out);
}

std::span<const uint32_t> Region::gatesNear(Fixed x, Fixed y) const {
    buildGrids();
    return cellOf(gateGrid_, x, y);
}

void Region::floorBasesNear(Fixed x0, Fixed y0, Fixed x1, Fixed y1, std::vector<uint32_t>& out) const {
    buildGrids();
    cellsOf(floorBaseGrid_, x0, y0, x1, y1, out);
}

std::span<const uint32_t> Region::floorStairsAt(Fixed x, Fixed y) const {
    buildGrids();
    return cellOf(floorStairGrid_, x, y);
}

std::span<const uint32_t> Region::wallsAt(Fixed x, Fixed y) const {
    buildGrids();
    return cellOf(wallGrid_, x, y);
}

std::span<const uint32_t> Region::rampartsAt(Fixed x, Fixed y) const {
    buildGrids();
    return cellOf(rampGrid_, x, y);
}

bool Region::deckHolds(uint32_t k, Fixed x, Fixed y) const {
    const DeckReach& r = deckReach_[k];
    return abs(x - r.x) <= r.reach && abs(y - r.y) <= r.reach && decks_[k].contains(x, y);
}

bool Region::deckAt(Fixed x, Fixed y, Fixed& height) const {
    bool found = false;
    for (const uint32_t k : decksAt(x, y)) {
        if (!deckHolds(k, x, y)) continue;
        const Deck& d = decks_[k];
        const Fixed h = d.heightAt(x, y);
        if (!found || h > height) height = h;
        found = true;
    }
    return found;
}

bool Region::deckBelow(Fixed x, Fixed y, Fixed ceiling, Fixed& height) const {
    bool found = false;
    for (const uint32_t k : decksAt(x, y)) {
        if (!deckHolds(k, x, y)) continue;
        const Deck& d = decks_[k];
        const Fixed h = d.heightAt(x, y);
        if (h > ceiling || (found && h <= height)) continue;
        height = h;
        found = true;
    }
    return found;
}

bool Region::inRamp(Fixed x, Fixed y, Fixed z) const {
    for (const uint32_t k : decksAt(x, y)) {
        const Deck& d = decks_[k];
        if (d.ramp && deckHolds(k, x, y) && d.heightAt(x, y) > z) return true;
    }
    return false;
}

bool Gate::inside(const Rampart& ring, const Vec3& p) {
    // Crossing number: a ray east from p crosses the walls an odd number of times.
    bool in = false;
    const size_t n = ring.corners.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const Vec3& a = ring.corners[i];
        const Vec3& b = ring.corners[j];
        if ((a.y > p.y) == (b.y > p.y)) continue;
        if (p.x < a.x + (b.x - a.x) * ((p.y - a.y) / (b.y - a.y))) in = !in;
    }
    return in;
}

int Region::rampartAt(Fixed x, Fixed y, Fixed z) const {
    // Near the way round (the walk's middle, or round a tower on its gallery).
    for (const uint32_t i : rampartsAt(x, y)) {
        const Rampart& rp = ramparts_[i];
        const size_t n = rp.way.size();
        for (size_t e = 0; e < n; ++e) {
            const Vec3& a = rp.way[e];
            const Vec3& b = rp.way[(e + 1) % n];
            if (abs(z - a.z) > Fixed::fromInt(2)) continue;
            Fixed t;
            const Vec3 ab = (b - a).flat();
            const Fixed len2 = ab.lengthSq();
            t = len2 > Fixed::zero() ? clamp((Vec3{x, y, Fixed::zero()} - a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
            const Vec3 p = a + ab * t;
            if ((Vec3{x - p.x, y - p.y, Fixed::zero()}).lengthSq() <= (rp.halfThick + Fixed::fromRatio(1, 2)) * (rp.halfThick + Fixed::fromRatio(1, 2))) return static_cast<int>(i);
        }
    }
    return -1;
}

bool Region::underWater(Fixed x, Fixed y) const {
    const int32_t n = terrain_.cells() + 1;
    const Fixed cs = terrain_.cellSize();
    const int64_t ix = std::clamp<int64_t>((x / cs).floorToInt(), 0, n - 2), iy = std::clamp<int64_t>((y / cs).floorToInt(), 0, n - 2);
    Fixed surface = -Fixed::fromInt(100000);
    for (int64_t k = 0; k < 4; ++k) {
        const Fixed w = water_[static_cast<size_t>((iy + k / 2) * n + ix + k % 2)];
        if (w.raw != kDryRaw) surface = max(surface, w);
    }
    return terrain_.heightAt(x, y) < surface;
}

bool Region::nearDitch(Fixed x, Fixed y) const {
    for (const Ditch& d : ditches_) {
        const Fixed dx = x - d.centre.x, dy = y - d.centre.y, reach = d.outer + m(3);
        if (abs(dx) > reach || abs(dy) > reach) continue;
        const Fixed r2 = dx * dx + dy * dy;
        if (r2 <= reach * reach && r2 >= (d.bankIn - m(1)) * (d.bankIn - m(1))) return true;
    }
    return false;
}

bool Region::inDitch(Fixed x, Fixed y) const {
    for (const Ditch& d : ditches_)
        if (d.holds(x, y)) return true;
    return false;
}

Ground Region::groundAt(Fixed x, Fixed y) const {
    const int32_t n = terrain_.cells();
    const int32_t ix = static_cast<int32_t>(std::clamp<int64_t>((x / terrain_.cellSize()).floorToInt(), 0, n - 1));
    const int32_t iy = static_cast<int32_t>(std::clamp<int64_t>((y / terrain_.cellSize()).floorToInt(), 0, n - 1));
    return cellGround(ix, iy);
}

Region Region::with(const std::vector<Obstacle>& more, const std::vector<Deck>& piers) const {
    Region r = *this;
    r.obstacles_.insert(r.obstacles_.end(), more.begin(), more.end());
    if (piers.empty()) return r;
    r.decks_.insert(r.decks_.end(), piers.begin(), piers.end());
    r.deckGrid_ = r.wallGrid_ = r.rampGrid_ = r.gateGrid_ = r.floorBaseGrid_ = r.floorStairGrid_ = {};  // (built anew, with them in it)
    r.deckReach_.clear();
    const Fixed quarter = Fixed::one() / 4;
    const int32_t n = terrain_.cells();
    for (const Deck& d : piers)
        for (Fixed along = -d.halfSpan; along <= d.halfSpan; along = along + quarter)
            for (Fixed across = -d.halfWidth; across <= d.halfWidth; across = across + quarter) {
                const Fixed x = d.centre.x + d.dir.x * along - d.dir.y * across, y = d.centre.y + d.dir.y * along + d.dir.x * across;
                const int64_t ix = (x / terrain_.cellSize()).floorToInt(), iy = (y / terrain_.cellSize()).floorToInt();
                if (ix < 0 || iy < 0 || ix >= n || iy >= n) continue;
                Ground& g = r.ground_[static_cast<size_t>(iy) * static_cast<size_t>(n) + static_cast<size_t>(ix)];
                if (g == Ground::DeepWater) g = Ground::Bridge;
            }
    return r;
}

Region Region::fromGround(int32_t cells, const std::vector<Ground>& ground, std::vector<Fixed> heights, std::vector<Obstacle> scenery) {
    Region rg;
    const size_t samples = static_cast<size_t>(cells + 1) * static_cast<size_t>(cells + 1);
    if (heights.size() != samples) heights.assign(samples, Fixed::zero());
    rg.terrain_ = Terrain::fromSamples(cells, m(kCellSize), std::move(heights));
    rg.water_.assign(samples, Fixed::fromRaw(kDryRaw));
    rg.ground_ = ground;
    rg.ground_.resize(static_cast<size_t>(cells) * static_cast<size_t>(cells), Ground::Plains);
    rg.obstacles_ = std::move(scenery);
    return rg;
}

Region Region::generateIllyria(uint64_t seed) {
    Region rg;
    rg.waterLevel_ = kWater;

    // The river runs south from the mountains, through the ford, into the lake.
    rg.rivers_.push_back({{P(650, 1030), P(615, 930), P(585, 820), P(560, 700), P(552, 600), P(560, 512),
                           P(548, 430), P(505, 340), P(430, 265), P(330, 205), P(250, 172)},
                          m(11)});
    const Vec3 lake = P(215, 155);
    const Fixed lakeRadius = m(85);
    rg.ford_ = P(560, 512);
    // The old east-west road crosses at the ford; another runs north past the
    // village into the mountains; a track climbs to the temple.
    rg.roads_.push_back({{P(-10, 522), P(150, 508), P(300, 526), P(440, 515), P(560, 512), P(660, 506),
                          P(790, 536), P(1034, 528)},
                         r(7, 2)});
    rg.roads_.push_back({{P(345, -10), P(360, 150), P(342, 300), P(318, 420), P(300, 526), P(305, 640),
                          P(290, 760), P(262, 900), P(250, 1034)},
                         r(7, 2)});
    rg.roads_.push_back({{P(790, 536), P(828, 610), P(858, 690)}, m(3)});
    // An earthwork above the ford.
    rg.berms_.push_back({{P(455, 440), P(462, 590)}, r(7, 2)});
    const Vec3 temple = P(870, 705);

    const int32_t n = kCells + 1;
    const Fixed cell = m(kCellSize);
    std::vector<Fixed> h(static_cast<size_t>(n) * n);
    const uint64_t sBase = noise::nextSeed(seed), sRoll = noise::nextSeed(sBase), sPeak = noise::nextSeed(sRoll),
                   sForest = noise::nextSeed(sPeak), sWet = noise::nextSeed(sForest);

    // Pass 1: hills, mountains, the temple hill, and the river valley and lake.
    for (int32_t iy = 0; iy < n; ++iy) {
        for (int32_t ix = 0; ix < n; ++ix) {
            const Fixed x = cell * ix, y = cell * iy;
            Fixed z = m(11) + noise::fbm(sBase, x, y, 260) * 20 + (noise::fbm(sRoll, x, y, 60) - r(1, 2)) * 3;
            const Fixed mountains = max(noise::smoothstep(m(690), m(900), y),
                                        noise::smoothstep(m(820), m(1000), x) * noise::smoothstep(m(600), m(780), y));
            if (mountains > Fixed::zero()) {
                z += mountains * (m(15) + noise::ridged(sPeak, x, y, 180) * 110);
            }
            z += m(16) * bump(flatDist(x, y, temple) / 70);

            const Fixed dRiver = distanceTo(rg.rivers_, x, y, m(400));
            const bool atFord = flatDist(x, y, rg.ford_) < m(26);
            // The river narrows and widens along its course.
            const Fixed wobble = (noise::value(sWet, x, y, 90) - r(1, 2)) * 8;
            const Fixed hw = atFord ? m(14) : rg.rivers_[0].halfWidth + wobble;
            const Fixed bed = atFord ? kWater - r(3, 5) : kWater - r(16, 5);
            const Fixed t = dRiver / hw;
            const Fixed riverProfile = dRiver < hw ? bed + (kWater + r(3, 10) - bed) * t * t
                                                   : kWater + r(3, 10) + (dRiver - hw) * r(8, 25);
            z = min(z, riverProfile);

            const Fixed dLake = flatDist(x, y, lake) - lakeRadius - (noise::fbm(sRoll, x, y, 70) - r(1, 2)) * 50;
            const Fixed lakeProfile = dLake < Fixed::zero()
                                          ? kWater - Fixed::one() - noise::smoothstep(Fixed::zero(), m(60), -dLake) * 4
                                          : kWater + r(3, 10) + dLake / 4;
            z = min(z, lakeProfile);
            h[static_cast<size_t>(iy) * n + ix] = z;
        }
    }

    // Pass 2: roads settle into smoothed, slightly sunken beds; the berm rises.
    std::vector<Fixed> shaped = h;
    for (int32_t iy = 0; iy < n; ++iy) {
        for (int32_t ix = 0; ix < n; ++ix) {
            const Fixed x = cell * ix, y = cell * iy;
            Fixed& z = shaped[static_cast<size_t>(iy) * n + ix];
            const Fixed dRoad = roadDistance(rg.roads_, x, y, m(7));
            if (dRoad < m(7) && z >= kWater) {
                Fixed sum;
                int32_t count = 0;
                for (int32_t dy = -2; dy <= 2; ++dy) {
                    for (int32_t dx = -2; dx <= 2; ++dx) {
                        const int32_t sx = std::clamp(ix + dx, 0, n - 1), sy = std::clamp(iy + dy, 0, n - 1);
                        sum += h[static_cast<size_t>(sy) * n + sx];
                        ++count;
                    }
                }
                const Fixed smooth = sum / count;
                const Fixed w = noise::smoothstep(m(2), m(7), dRoad);
                z = smooth + (z - smooth) * w - (Fixed::one() - w) * r(3, 10);
                z = max(z, kWater + r(1, 5));
            }
            const Fixed dBerm = distanceTo(rg.berms_, x, y, m(5));
            if (dBerm < m(5)) z += r(9, 5) * bump(dBerm / 5);
        }
    }
    rg.terrain_ = Terrain::fromSamples(kCells, cell, shaped);
    rg.water_.resize(shaped.size());
    for (size_t i = 0; i < shaped.size(); ++i) rg.water_[i] = shaped[i] < kWater ? kWater : Fixed::fromRaw(kDryRaw);

    // Ground types per cell, from the cell centre.
    rg.ground_.resize(static_cast<size_t>(kCells) * kCells);
    for (int32_t iy = 0; iy < kCells; ++iy) {
        for (int32_t ix = 0; ix < kCells; ++ix) {
            const Fixed a = shaped[static_cast<size_t>(iy) * n + ix], b = shaped[static_cast<size_t>(iy) * n + ix + 1];
            const Fixed c = shaped[static_cast<size_t>(iy + 1) * n + ix], d = shaped[static_cast<size_t>(iy + 1) * n + ix + 1];
            const Fixed z = (a + b + c + d) / 4;
            const Fixed slope = max(max(abs(a - b), abs(c - d)), max(abs(a - c), abs(b - d))) / kCellSize;
            const Fixed x = cell * ix + cell / 2, y = cell * iy + cell / 2;
            Ground g = Ground::Plains;
            if (z < kWater) {
                g = kWater - z < r(11, 10) ? Ground::Shallows : Ground::DeepWater;
            } else if (roadDistance(rg.roads_, x, y, m(4)) < m(3)) {
                g = Ground::Road;
            } else if (slope > r(3, 5) || z > m(70)) {
                g = Ground::Rock;
            } else if (z < kWater + r(11, 5) && flatDist(x, y, lake) < lakeRadius + m(45) &&
                       noise::fbm(sWet, x, y, 50) > r(2, 5)) {
                g = Ground::Swamp;
            } else {
                const Fixed foothills = noise::smoothstep(m(600), m(760), y);
                const Fixed nearFord = bump(flatDist(x, y, rg.ford_) / 210);
                if (noise::fbm(sForest, x, y, 140) + foothills * 3 / 20 - nearFord / 4 > r(29, 50)) g = Ground::Forest;
            }
            rg.ground_[static_cast<size_t>(iy) * kCells + ix] = g;
        }
    }

    // The village along the north road, and the temple ruin on its hill.
    for (int i = 0; i < 10; ++i) {
        Obstacle o;
        o.kind = Obstacle::Kind::House;
        const Fixed y = m(560 + i * 18);
        const Fixed x = m(300 + (i % 2 == 0 ? -15 : 15) + (i % 3));
        o.pos = {x, y, rg.terrain_.heightAt(x, y)};
        o.halfX = r(13, 5);
        o.halfY = r(18, 5);
        o.height = r(9, 2);
        o.variant = static_cast<uint8_t>(i % 3);
        rg.obstacles_.push_back(o);
    }
    for (int i = 0; i < 8; ++i) {
        Obstacle o;
        o.kind = Obstacle::Kind::Pillar;
        const Fixed angle = kTwoPi * i / 8;
        const Fixed x = temple.x + cos(angle) * 10, y = temple.y + sin(angle) * 10;
        o.pos = {x, y, rg.terrain_.heightAt(x, y)};
        o.radius = r(39, 50);  // its foot, as drawn: the shaft is 0.6 m round, flaring to 0.78
        // Some pillars still stand; others are broken stumps.
        o.height = i % 3 == 1 ? r(8, 5) : r(11, 2);
        o.variant = static_cast<uint8_t>(i % 3);
        rg.obstacles_.push_back(o);
    }
    {
        Obstacle altar;
        altar.kind = Obstacle::Kind::House;
        altar.pos = {temple.x, temple.y, rg.terrain_.heightAt(temple.x, temple.y)};
        altar.halfX = r(3, 2);
        altar.halfY = r(3, 2);
        altar.height = r(6, 5);
        altar.variant = Obstacle::kAltar;
        rg.obstacles_.push_back(altar);
    }
    const size_t buildings = rg.obstacles_.size();

    rg.scatterScenery(seed, buildings, temple, m(15));
    return rg;
}

Region::SceneryPoint Region::sceneryPoint(uint64_t seed, int64_t gx, int64_t gy) {
    SceneryPoint p;
    p.x = m(gx * kSceneryStep) + noise::lattice(seed ^ 0x51, gx, gy) * 4;
    p.y = m(gy * kSceneryStep) + noise::lattice(seed ^ 0x52, gx, gy) * 4;
    p.roll = noise::lattice(seed ^ 0x53, gx, gy);
    p.variant = static_cast<uint32_t>((noise::lattice(seed ^ 0x54, gx, gy) * 4).floorToInt());
    p.size = noise::lattice(seed ^ 0x55, gx, gy);
    return p;
}

bool Region::sceneryAt(uint64_t seed, const SceneryPoint& p, Ground g, bool byWater, Fixed z, Obstacle& o) {
    const Fixed roll = p.roll, size = p.size;
    const uint32_t variant = p.variant;
    o.variant = static_cast<uint8_t>(variant);
    o.solid = true;
    const auto tree = [&](bool pine) {
        o.kind = pine ? Obstacle::Kind::Pine : Obstacle::Kind::Oak;
        o.radius = pine ? r(7, 20) + size * 3 / 20 : r(9, 20) + size / 5;
        o.height = pine ? m(9) + size * 6 : m(7) + size * 4;
    };
    const auto bush = [&] {
        o.kind = Obstacle::Kind::Bush;
        o.radius = r(9, 10) + size * 4 / 5;
        o.height = r(4, 5) + size * 4 / 5;
        o.solid = false;
    };
    const auto rock = [&](bool boulder) {
        o.kind = boulder ? Obstacle::Kind::Boulder : Obstacle::Kind::Rock;
        o.radius = boulder ? r(7, 5) + size * 8 / 5 : r(1, 2) + size * 3 / 5;
        o.height = boulder ? r(6, 5) + size * 2 : r(1, 2) + size * 3 / 5;
    };
    const auto log = [&] {
        // A fallen trunk: radius is half its length, height its girth.
        o.kind = Obstacle::Kind::Log;
        o.radius = r(3, 2) + size * 2;
        o.height = r(2, 5) + size * r(2, 5);
        o.solid = false;
    };
    const auto reeds = [&] {
        bush();
        o.variant = 3;
    };
    // The open country is not uniform: groves, rocky outcrops and bare meadow
    // come in patches (noise fields over the continent).
    const Fixed grove = noise::value(seed ^ 0x6A0E, p.x, p.y, 70);
    const Fixed outcrop = noise::value(seed ^ 0x0C7, p.x, p.y, 55);
    switch (g) {
        case Ground::Forest:
            if (roll < r(2, 5)) tree(z > m(30) || variant < 2);
            else if (roll < r(31, 50)) bush();
            else if (roll < r(33, 50)) log();
            else if (roll < r(67, 100) && outcrop > r(3, 4)) rock(variant == 0);
            else return false;
            return true;
        case Ground::Plains:
            if (byWater) {
                // Only reeds at the water's edge: nothing solid to shove waders in.
                if (roll < r(2, 5)) reeds();
                else return false;
            } else if (grove > r(18, 25)) {
                if (roll < r(1, 3)) tree(variant == 0);
                else if (roll < r(1, 2)) bush();
                else if (roll < r(53, 100)) log();
                else return false;
            } else if (outcrop > r(4, 5)) {
                if (roll < r(3, 25)) rock(true);
                else if (roll < r(8, 25)) rock(false);
                else if (roll < r(9, 25)) bush();
                else return false;
            } else {
                if (roll < r(6, 1000)) tree(false);
                else if (roll < r(2, 50)) bush();
                else if (roll < r(27, 500)) rock(false);
                else if (roll < r(28, 500)) log();
                else return false;
            }
            return true;
        case Ground::Rock:
            if (roll < r(1, 10)) rock(true);
            else if (roll < r(13, 50)) rock(false);
            else if (roll < r(3, 10) && z < m(90)) tree(true);
            else return false;
            return true;
        case Ground::Swamp:
            if (roll < r(2, 25)) {
                reeds();
                return true;
            }
            return false;
        default:
            return false;
    }
}

bool Region::waterRockAt(uint64_t seed, const SceneryPoint& p, Fixed depth, int shore, Obstacle& o) {
    // Few in the open, more along shores and about isles and bends (the shore band), in clusters where a patch noise runs high.
    const auto frac = [](Fixed v) { return Fixed::fromRaw(v.raw & (Fixed::kOneRaw - 1)); };
    const Fixed d = Fixed::fromRatio((depth * 10).floorToInt(), 10);  // (a tenth of a metre: the two paths' beds differ by less)
    if (d < r(1, 10) || d > r(11, 5)) return false;
    Fixed rate = shore == kShoreNear ? r(12, 100) : shore == kShoreMid ? r(5, 100) : r(3, 250);
    const Fixed field = noise::value(seed ^ 0x5EA5, p.x, p.y, 36);
    rate = field > r(5, 8) ? rate * 3 : field > r(9, 20) ? rate : rate / 5;
    if (p.roll >= rate) return false;
    const Fixed w = p.roll / rate;  // (uniform again, the rest of the choices)
    const bool boulder = w < r(14, 100);
    const Fixed size = p.size, size2 = frac(p.size * 97);
    const bool sunk = frac(p.size * 31) < r(2, 5);
    Fixed height;
    if (!sunk) {
        // Breaks the surface: a rock by the shallows, a boulder to two metres of water.
        if (!boulder && d > r(4, 5)) return false;
        const Fixed fresh = boulder ? r(7, 20) + size2 * r(11, 10) : r(1, 8) + size2 / 2;
        height = (d + fresh) / r(17, 20);
        // Not under a boat: the conquest's boats sit on the 44 m cells' middles (Conquest::centre).
        const Fixed cx = Fixed::fromInt((p.x.floorToInt() / 44) * 44 + 22) - p.x, cy = Fixed::fromInt((p.y.floorToInt() / 44) * 44 + 22) - p.y;
        if (cx * cx + cy * cy < m(100)) return false;
    } else {
        // Just under it: its top a few decimetres down, seen through the water as a dark shape.
        if (d < r(2, 5) || d > r(8, 5)) return false;
        const Fixed top = d - (r(1, 10) + size2 * r(9, 20));
        if (top < r(3, 20)) return false;
        height = top / r(17, 20);
    }
    o.kind = boulder ? Obstacle::Kind::Boulder : Obstacle::Kind::Rock;
    o.radius = max(boulder ? r(11, 10) + size * r(6, 5) : r(7, 20) + size / 2, height / 2);
    o.height = height;
    o.halfX = d;
    o.variant = sunk ? Obstacle::kSunkenRock : Obstacle::kWaterRock;
    o.solid = !sunk;
    return true;
}

bool Region::keepsRockOut(const std::vector<Vec3>& keepouts, Fixed x, Fixed y) {
    for (const Vec3& k : keepouts) {
        if (abs(x - k.x) >= k.z || abs(y - k.y) >= k.z) continue;
        if ((x - k.x) * (x - k.x) + (y - k.y) * (y - k.y) < k.z * k.z) return true;
    }
    return false;
}

Fixed Region::waterSurfaceAt(Fixed x, Fixed y) const {
    const int32_t n = terrain_.cells() + 1;
    const Fixed cs = terrain_.cellSize();
    const int64_t ix = std::clamp<int64_t>((x / cs).floorToInt(), 0, n - 2), iy = std::clamp<int64_t>((y / cs).floorToInt(), 0, n - 2);
    Fixed surface = Fixed::fromRaw(kDryRaw);
    for (int64_t k = 0; k < 4; ++k) {
        const Fixed w = water_[static_cast<size_t>((iy + k / 2) * n + ix + k % 2)];
        if (w.raw != kDryRaw && (surface.raw == kDryRaw || w > surface)) surface = w;
    }
    return surface;
}

void Region::scatterScenery(uint64_t seed, size_t buildings, const Vec3& clearCentre, Fixed clearRadius,
                            const std::vector<Vec3>& clearings, const std::vector<Vec3>* waterKeepouts) {
    // Trees, undergrowth and rocks on the continent's jittered 5 m grid.
    const int64_t extent = terrain_.size().floorToInt();
    const int64_t ox = origin_.x.floorToInt(), oy = origin_.y.floorToInt();
    const auto first = [](int64_t v) { return (v >= 0 ? v / kSceneryStep : -((-v + kSceneryStep - 1) / kSceneryStep)) - 1; };
    std::vector<Fixed> castleReach(ramparts_.size());  // how far each castle's corners stand from its middle
    for (size_t k = 0; k < ramparts_.size(); ++k)
        for (const Vec3& q : ramparts_[k].corners) castleReach[k] = max(castleReach[k], flatDist(q.x, q.y, ramparts_[k].centre));
    for (int64_t gy = first(oy); gy * kSceneryStep < oy + extent; ++gy) {
        for (int64_t gx = first(ox); gx * kSceneryStep < ox + extent; ++gx) {
            const SceneryPoint pt = sceneryPoint(seed, gx, gy);
            const Fixed x = pt.x - origin_.x, y = pt.y - origin_.y;
            if (x < Fixed::zero() || y < Fixed::zero() || x >= m(extent) || y >= m(extent)) continue;
            // Fair ground: what grows and lies east of the axis is the west side's, mirrored (below).
            const bool fair = mirror_.holds(x, y);
            if (fair && x > mirror_.axis) continue;
            Ground g = groundAt(x, y);
            if (g == Ground::Bridge) continue;
            const bool wet = g == Ground::Shallows || g == Ground::DeepWater;
            Obstacle o;
            const Fixed z = terrain_.heightAt(x, y);
            if (wet) {
                if (!waterKeepouts) continue;  // (the Ford's own river: a set piece, left clear)
                // A rock in the water (waterRockAt): the shore band from the ground about it, wet where it is water or a deck.
                const Fixed surface = waterSurfaceAt(x, y);
                if (surface.raw == kDryRaw) continue;
                const auto wetAt = [&](int dx, int dy) {
                    const Ground w = groundAt(x + m(dx), y + m(dy));
                    return w == Ground::Shallows || w == Ground::DeepWater || w == Ground::Bridge;
                };
                if (!waterRockAt(seed, pt, surface - z, shoreBandOf(wetAt), o)) continue;
                if (o.breaksSurface() && keepsRockOut(*waterKeepouts, x, y)) continue;
            }
            if (g == Ground::Road) g = Ground::Plains;  // (the cell's middle is on a road; this point may not be: roadClears decides)
            if (!wet && mirror_.green(x, y)) continue;  // the fair ground's green is open meadow
            if (flatDist(x, y, clearCentre) < clearRadius) continue;
            bool cleared = false;
            for (const Vec3& c : clearings) cleared = cleared || flatDist(x, y, {c.x, c.y, Fixed::zero()}) < c.z;
            if (cleared || inKeep({x, y, Fixed::zero()}, m(5))) continue;  // (nor in a keep, nor its boughs through the wall)
            // (Each test first rules out the far ones by a box round them, which
            // changes nothing but the time: a window of the whole continent has
            // eighty castles, a thousand decks and thousands of houses to test.)
            bool inCastle = false;  // nothing grows inside the walls or right against them
            for (size_t k = 0; k < ramparts_.size() && !inCastle; ++k) {
                const Rampart& rp = ramparts_[k];
                const Fixed range = castleReach[k] + m(12);
                if (abs(x - rp.centre.x) >= range || abs(y - rp.centre.y) >= range) continue;
                inCastle = flatDist(x, y, rp.centre) < range;
            }
            // Nor on a castle's outworks: its bank, its ditch and the open ground before them (kept clear for a field of shot).
            for (size_t k = 0; k < ditches_.size() && !inCastle; ++k) {
                const Fixed range = ditches_[k].outer + kDitchClearing;
                if (abs(x - ditches_[k].centre.x) >= range || abs(y - ditches_[k].centre.y) >= range) continue;
                inCastle = flatDist(x, y, ditches_[k].centre) < range;
            }
            if (inCastle) continue;
            bool nearDeck = false;  // keep bridge approaches open
            for (size_t k = 0; k < decks_.size() && !nearDeck; ++k) {
                const Deck& d = decks_[k];
                const Fixed range = d.halfSpan + d.halfWidth + m(11);
                if (abs(x - d.centre.x) > range || abs(y - d.centre.y) > range) continue;
                nearDeck = Deck{d.centre, d.dir, d.halfSpan + m(8), d.halfWidth + m(3)}.contains(x, y);
            }
            if (nearDeck) continue;
            bool nearBuilding = false;
            for (size_t b = 0; b < buildings && !nearBuilding; ++b) {
                const Vec3& at = obstacles_[b].pos;
                if (abs(x - at.x) >= m(8) || abs(y - at.y) >= m(8)) continue;
                nearBuilding = flatDist(x, y, at) < m(8);
            }
            if (nearBuilding) continue;
            if (!wet) {
                bool byWater = false;
                for (int k = 0; k < 4 && !byWater; ++k) {
                    const Ground w = groundAt(x + m(k == 0 ? 4 : k == 1 ? -4 : 0), y + m(k == 2 ? 4 : k == 3 ? -4 : 0));
                    byWater = w == Ground::Shallows || w == Ground::DeepWater;
                }
                if (!sceneryAt(seed, pt, g, byWater, z, o)) continue;
            }
            bool onRoad = false;
            for (const Polyline& rd : roads_) {
                for (size_t i = 0; i + 1 < rd.points.size() && !onRoad; ++i) {
                    const Vec3& a = rd.points[i];
                    const Vec3& b = rd.points[i + 1];
                    const Fixed reach = m(12);
                    if (x < min(a.x, b.x) - reach || x > max(a.x, b.x) + reach || y < min(a.y, b.y) - reach || y > max(a.y, b.y) + reach) continue;
                    const Fixed dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
                    Fixed t;
                    if (len2 > Fixed::zero()) t = clamp(((x - a.x) * dx + (y - a.y) * dy) / len2, Fixed::zero(), Fixed::one());
                    const Fixed cx = a.x + dx * t - x, cy = a.y + dy * t - y;
                    onRoad = roadClears(o, sqrt(cx * cx + cy * cy), rd.widthAt(i, t));
                }
                if (onRoad) break;
            }
            if (onRoad) continue;
            o.pos = {x, y, z};
            obstacles_.push_back(o);
            if (fair && x < mirror_.axis && mirror_.axis * 2 - x < m(extent)) {
                o.pos.x = mirror_.axis * 2 - x;
                obstacles_.push_back(o);
            }
        }
    }
}

bool Region::roadClears(const Obstacle& o, Fixed centreDist, Fixed halfWidth) {
    // (A rock in the water keeps three metres more off a road: where it wades, a ford's whole width is a clear way.)
    if (o.kind == Obstacle::Kind::Rock || o.kind == Obstacle::Kind::Boulder) return centreDist < halfWidth + o.radius + (o.inWater() ? m(3) : r(1, 5));
    return centreDist < max(r(9, 2), halfWidth + r(5, 2));
}

bool Region::worthDodging(const Obstacle& o) {
    return o.kind == Obstacle::Kind::Boulder || (o.kind == Obstacle::Kind::Rock && o.radius >= r(9, 10));
}

Fixed Region::siteClearing(bool ruin, Fixed size) {
    return ruin ? m(kRuinGlade) : size * 3 / 4;
}

Region Region::fromContinent(const Continent& c, const Vec3& centre, int32_t cells) {
    Region rg;
    const Fixed cell = m(kCellSize);
    const Fixed size = cell * cells;
    // Align the window to the 4 m grid.
    const int64_t ox = ((centre.x - size / 2).floorToInt() / kCellSize) * kCellSize;
    const int64_t oy = ((centre.y - size / 2).floorToInt() / kCellSize) * kCellSize;
    rg.origin_ = {m(ox), m(oy), Fixed::zero()};
    const Fixed OX = rg.origin_.x, OY = rg.origin_.y;
    const auto toLocal = [&](const Vec3& p) { return Vec3{p.x - OX, p.y - OY, p.z}; };

    // Coast and mountains change slowly: sample them every 16 m and interpolate.
    const int32_t macroStep = 4;  // samples
    const int32_t mn = cells / macroStep + 1;
    std::vector<Continent::Sample> macro(static_cast<size_t>(mn) * mn);
    for (int32_t my = 0; my < mn; ++my)
        for (int32_t mx = 0; mx < mn; ++mx)
            macro[static_cast<size_t>(my) * mn + mx] = c.landform(OX + cell * (mx * macroStep), OY + cell * (my * macroStep));

    const int32_t n = cells + 1;
    std::vector<Fixed> h(static_cast<size_t>(n) * n), roadDist(h.size()), mountain(h.size());
    rg.water_.assign(h.size(), Fixed::fromRaw(kDryRaw));
    const uint64_t sDetail = noise::nextSeed(c.seed() ^ 0xDE7A11);
    for (int32_t iy = 0; iy < n; ++iy) {
        for (int32_t ix = 0; ix < n; ++ix) {
            const int32_t mx = std::min(ix / macroStep, mn - 2), my = std::min(iy / macroStep, mn - 2);
            const Fixed tx = Fixed::fromRatio(ix - mx * macroStep, macroStep), ty = Fixed::fromRatio(iy - my * macroStep, macroStep);
            const auto lerp2 = [&](auto field) {
                const Fixed a = field(macro[static_cast<size_t>(my) * mn + mx]), b = field(macro[static_cast<size_t>(my) * mn + mx + 1]);
                const Fixed cc = field(macro[static_cast<size_t>(my + 1) * mn + mx]), d = field(macro[static_cast<size_t>(my + 1) * mn + mx + 1]);
                const Fixed top = a + (b - a) * tx, bottom = cc + (d - cc) * tx;
                return top + (bottom - top) * ty;
            };
            Continent::Sample s;
            s.height = lerp2([](const Continent::Sample& q) { return q.height; });
            s.land = lerp2([](const Continent::Sample& q) { return q.land; });
            s.mountain = lerp2([](const Continent::Sample& q) { return q.mountain; });
            const Fixed x = OX + cell * ix, y = OY + cell * iy;
            // Fine detail, faded out at the window's edge so it meets the coarse continent.
            const Fixed edge = m(std::min(std::min(ix, iy), std::min(cells - ix, cells - iy)) * kCellSize);
            const Fixed fade = min(Fixed::one(), edge / 48);
            s.height += (noise::fbm(sDetail, x, y, 48) - r(1, 2)) * (m(2) + s.mountain / 20) * fade;
            s.height += (noise::value(sDetail ^ 0xB0B, x, y, 14) - r(1, 2)) * r(4, 5) * fade;  // tussocks and dips
            c.carve(s, x, y);
            const size_t i = static_cast<size_t>(iy) * n + ix;
            h[i] = s.height;
            roadDist[i] = s.roadDist;
            mountain[i] = s.mountain;
            Fixed surface;
            if (c.waterSurfaceOf(s, surface)) rg.water_[i] = surface;
        }
    }

    // Roads settle into smoothed, slightly sunken beds (not under water, nor
    // on a town's level pad, which a road may cross).
    std::vector<Fixed> shaped = h;
    std::vector<const Continent::City*> towns;
    for (const Continent::City& city : c.cities()) {
        const Vec3 at = toLocal(city.pos);
        if (at.x > -city.radius && at.y > -city.radius && at.x < size + city.radius && at.y < size + city.radius) towns.push_back(&city);
    }
    for (int32_t iy = 0; iy < n; ++iy) {
        for (int32_t ix = 0; ix < n; ++ix) {
            const size_t i = static_cast<size_t>(iy) * n + ix;
            if (roadDist[i] >= m(7) || rg.water_[i].raw != kDryRaw) continue;
            bool padded = false;
            // (Nor across a fortified castle's bank and ditch, whose causeways carry the roads level over them.)
            for (const Continent::City* city : towns)
                padded = padded || flatDist(OX + cell * ix, OY + cell * iy, city->pos) <= (city->fortified() ? max(city->radius, city->ditch.outer + m(10)) : city->radius);
            if (padded) continue;
            Fixed sum;
            for (int32_t dy = -2; dy <= 2; ++dy)
                for (int32_t dx = -2; dx <= 2; ++dx)
                    sum += h[static_cast<size_t>(std::clamp(iy + dy, 0, n - 1)) * n + std::clamp(ix + dx, 0, n - 1)];
            const Fixed smooth = sum / 25;
            const Fixed w = noise::smoothstep(m(2), m(7), roadDist[i]);
            shaped[i] = smooth + (h[i] - smooth) * w - (Fixed::one() - w) * r(3, 10);
        }
    }

    // The ford: an earthwork berm on the west bank, a road through it.
    Vec3 ford = c.crossings().front().pos;
    Fixed best = m(1000000);
    for (const Continent::Crossing& cr : c.crossings()) {
        const Fixed d = (cr.pos - centre).flat().length();
        if (d < best) {
            best = d;
            ford = cr.pos;
        }
    }
    rg.ford_ = toLocal(ford);
    for (const Continent::Crossing& cr : c.crossings()) {
        if (!cr.bridged()) continue;
        const Vec3 local = toLocal(cr.pos);
        const Fixed reach = max(cr.reachBehind(), cr.reachAhead()) + cr.halfWidth;
        const Fixed size = cell * cells;
        if (local.x < -reach || local.y < -reach || local.x > size + reach || local.y > size + reach) continue;
        // One deck for the whole bridge: level over the water, a ramp down to the ground at each end.
        Deck d{{local.x + cr.dir.x * cr.spanMiddle(), local.y + cr.dir.y * cr.spanMiddle(), cr.deck}, cr.dir, cr.spanHalf(), cr.halfWidth,
               cr.kind == Continent::Crossing::Kind::Footbridge};
        d.rampLo = cr.rampA;
        d.rampHi = cr.rampB;
        d.endLo = cr.endA;
        d.endHi = cr.endB;
        rg.decks_.push_back(d);
    }
    // Castles: walls and towers that block, a walk along the top, ramps up to it.
    for (const Continent::City& city : c.cities()) {
        const Vec3 at = toLocal(city.pos);
        const Fixed size = cell * cells, reach = city.radius * 2;
        if (at.x < -reach || at.y < -reach || at.x > size + reach || at.y > size + reach) continue;
        const Continent::Castle& k = city.castle;
        const auto unit = [](const Vec3& v) {
            const Fixed len = v.flat().length();
            return len > Fixed::zero() ? v.flat() / len : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
        };
        for (const Continent::Castle::Ring& ring : k.rings) {
            Rampart rp;
            rp.halfThick = ring.thick / 2;
            rp.centre = at;
            using Castle = Continent::Castle;
            const Fixed walk = city.pos.z + ring.walk();
            const size_t nc = ring.corners.size();
            for (size_t e = 0; e < nc; ++e) {
                const Vec3 a = toLocal(ring.corners[e]), b = toLocal(ring.corners[(e + 1) % nc]);
                rp.corners.push_back({a.x, a.y, walk});
                const Vec3 along = unit(b - a);
                const Fixed len = (b - a).flat().length();
                const Fixed top = walk + Castle::kMerlonTop;
                Vec3 outward{along.y, -along.x, Fixed::zero()};
                if (outward.dot((a - at).flat()) < Fixed::zero()) outward = -outward;
                // The embrasures, each with its archer's place behind the parapet.
                const std::vector<Fixed> crenels = ring.crenels(e);
                for (const Fixed c : crenels) {
                    Vec3 p = a + along * c + outward * (ring.thick / 2 - Castle::kParapetThick - r(9, 20));
                    p.z = walk;
                    rp.embrasures.push_back({p, outward});
                }
                // Those of [from, to) along the edge, measured from `from`.
                const auto within = [&](Fixed from, Fixed to) {
                    std::vector<Fixed> out;
                    for (const Fixed c : crenels)
                        if (c >= from && c < to) out.push_back(c - from);
                    return out;
                };
                if (ring.gateOn(e)) {
                    const Vec3 mid = a + along * (len / 2);
                    const Fixed g0 = len / 2 - ring.gateWidth / 2, g1 = len / 2 + ring.gateWidth / 2;
                    rg.walls_.push_back({a, mid - along * (ring.gateWidth / 2), ring.thick / 2, top, walk, outward, within(Fixed::zero(), g0), false, true});
                    rg.walls_.push_back({mid + along * (ring.gateWidth / 2), b, ring.thick / 2, top, walk, outward, within(g1, len + m(1)), true, false});
                    // The doors hang across the gap under the lintel, flush with the
                    // wall's outer face (the walk overhead shelters nothing in front
                    // of them); a quarter of a metre of oak and iron either side.
                    Gate g;
                    g.out = Vec3{-along.y, along.x, Fixed::zero()};
                    if (g.out.dot((mid - at).flat()) < Fixed::zero()) g.out = -g.out;
                    g.halfThick = r(1, 4);
                    const Vec3 face = g.out * (ring.thick / 2 - g.halfThick);
                    g.a = mid - along * (ring.gateWidth / 2) + face;
                    g.b = mid + along * (ring.gateWidth / 2) + face;
                    g.a.z = g.b.z = city.pos.z;
                    // Up to the lintel: 31/50 of the wall, and never lower than a giant (5.5 m) walks under with a
                    // hand's clearance (walls are 8 m and up, so the stone over the doors keeps 0.7 m under the walk).
                    g.top = city.pos.z + std::max(ring.height * 31 / 50, Fixed::fromRatio(58, 10));
                    g.maxHp = g.plainHp = static_cast<int32_t>((ring.gateWidth * kGateHpPerMetre).floorToInt());
                    if (city.fortified() && &ring == &k.rings.front()) g.maxHp = g.maxHp * kFortifiedGatePct / 100, g.stonePct = kFortifiedStonePct;
                    g.ring = static_cast<int32_t>(rg.ramparts_.size());
                    g.side = e != ring.gateEdge;
                    rg.gates_.push_back(g);
                    // The stone over the passage, from the doors' lintel up to the walk.
                    Vec3 la = mid - along * (ring.gateWidth / 2), lb = mid + along * (ring.gateWidth / 2);
                    la.z = lb.z = g.top;
                    rg.walls_.push_back({la, lb, ring.thick / 2, top, walk, outward, within(g0, g1)});
                } else {
                    rg.walls_.push_back({a, b, ring.thick / 2, top, walk, outward, crenels});
                }
                // The walk runs the whole edge, over the gate too, up to the corner towers.
                Deck d{{(a.x + b.x) / 2, (a.y + b.y) / 2, walk}, along, len / 2 + ring.thick / 2, ring.thick / 2};
                d.raised = true;
                rg.decks_.push_back(d);
            }
            // Round each tower on its gallery: the towers are shut, and the way
            // round the ring goes from gallery to gallery along the walk.
            for (const Castle::Gallery& gl : ring.galleries()) {
                Vec3 c = toLocal(gl.pos);
                c.z = walk;
                Deck d{c, gl.mid, gl.radius + Castle::kGalleryWidth, Fixed::zero()};
                d.raised = true;
                d.arc = true;
                d.inner = gl.radius;
                d.cosHalf = gl.from.dot(gl.mid);
                rg.decks_.push_back(d);
            }
            for (const Vec3& p : ring.way()) {
                Vec3 q = toLocal(p);
                q.z = walk;
                rp.way.push_back(q);
            }
            rg.ramparts_.push_back(rp);
        }
        for (const Continent::Castle::Tower& t : k.towers) {
            Obstacle o;
            o.kind = Obstacle::Kind::Tower;
            o.pos = toLocal(t.pos);
            o.pos.z = city.pos.z;
            o.radius = t.radius;
            o.height = t.height;
            rg.obstacles_.push_back(o);
        }
        {
            // The keep: four walls nobody walks on.
            const Vec3 kc = toLocal(k.keep), ax = k.keepAxis, ay{-ax.y, ax.x, Fixed::zero()};
            const Fixed hk = k.keepHalf;
            rg.keeps_.push_back({{kc.x, kc.y, city.pos.z}, ax, hk, city.pos.z + k.keepHeight});
            const Vec3 corner[4] = {kc + (ax + ay) * hk, kc + (ax - ay) * hk, kc - (ax + ay) * hk, kc - (ax - ay) * hk};
            for (int i = 0; i < 4; ++i) {
                Vec3 a = corner[i], b = corner[(i + 1) % 4];
                a.z = b.z = city.pos.z;
                rg.walls_.push_back({a, b, Fixed::one(), city.pos.z + k.keepHeight});
            }
        }
        const size_t firstRampart = rg.ramparts_.size() - k.rings.size();
        for (const Continent::Castle::Ramp& rp : k.ramps) {
            // The slope starts on the pad's ground (which the courtyard is,
            // exactly) and rises evenly to the landing.
            const Vec3 foot = toLocal(rp.foot), head = toLocal(rp.head);
            const Vec3 dir = unit(head - foot);
            Deck d{{(foot.x + head.x) / 2, (foot.y + head.y) / 2, (city.pos.z + rp.head.z) / 2}, dir, (head - foot).flat().length() / 2, rp.halfWidth};
            d.rise = rp.head.z - city.pos.z;
            d.raised = true;
            d.ramp = true;
            rg.decks_.push_back(d);
            // A level landing at the top, beside the walk.
            const Fixed landing = Continent::Castle::kRampLanding;
            Deck top{{head.x + dir.x * landing / 2, head.y + dir.y * landing / 2, rp.head.z}, dir, landing / 2, rp.halfWidth};
            top.raised = true;
            top.ramp = true;
            rg.decks_.push_back(top);
            const Vec3 end = head + dir * (landing - Fixed::fromRatio(1, 2));
            rg.ramparts_[firstRampart + rp.ring].ramps.push_back({{foot.x, foot.y, city.pos.z}, {end.x, end.y, rp.head.z}});
        }
        for (const Continent::Castle::House& hs : k.houses) {
            Obstacle o;
            o.kind = Obstacle::Kind::House;
            o.variant = Obstacle::kTownHouse;
            o.pos = toLocal(hs.pos);
            o.pos.z = city.pos.z;
            o.halfX = hs.halfX;
            o.halfY = hs.halfY;
            o.height = hs.height;
            rg.obstacles_.push_back(o);
        }
        // Its timber works and its ditch (continent_outworks.cpp), held by the garrison of its outer ring (the feet set on
        // the battle's own ground below, once it is made).
        for (const Work& w0 : city.works) {
            Work w = w0;
            w.a = toLocal(w.a);
            w.b = toLocal(w.b);
            if (w.ring >= 0) w.ring = static_cast<int32_t>(firstRampart) + w.ring;
            rg.works_.push_back(w);
        }
        if (city.fortified()) {
            Ditch d = city.ditch;
            d.centre = toLocal(d.centre);
            rg.ditches_.push_back(d);
        }
    }
    rg.berms_.push_back({{Vec3{rg.ford_.x - m(57), rg.ford_.y - m(72), Fixed::zero()},
                          Vec3{rg.ford_.x - m(50), rg.ford_.y + m(78), Fixed::zero()}}, r(7, 2)});
    for (int32_t iy = 0; iy < n; ++iy) {
        for (int32_t ix = 0; ix < n; ++ix) {
            const size_t i = static_cast<size_t>(iy) * n + ix;
            const Fixed d = distanceTo(rg.berms_, cell * ix, cell * iy, m(5));
            if (d < m(5) && rg.water_[i].raw == kDryRaw) shaped[i] += r(9, 5) * bump(d / 5);
        }
    }
    // Ponds: hollows in the open country holding still water, some shallow
    // enough to wade, some not. One candidate per 96 m block.
    {
        const uint64_t sp = noise::nextSeed(c.seed() ^ 0x90D5);
        const int64_t block = 96;
        const int64_t bx0 = ox / block, by0 = oy / block;
        for (int64_t by = by0; by * block < oy + cells * kCellSize; ++by) {
            for (int64_t bx = bx0; bx * block < ox + cells * kCellSize; ++bx) {
                if (noise::lattice(sp, bx, by) > r(1, 4)) continue;
                const Fixed px = m(bx * block + 20) + noise::lattice(sp ^ 1, bx, by) * 56 - OX;
                const Fixed py = m(by * block + 20) + noise::lattice(sp ^ 2, bx, by) * 56 - OY;
                const Fixed radius = m(6) + noise::lattice(sp ^ 3, bx, by) * 12;
                const Fixed depth = r(3, 5) + noise::lattice(sp ^ 4, bx, by) * r(6, 5);
                const int32_t ci = static_cast<int32_t>((px / cell).floorToInt()), cj = static_cast<int32_t>((py / cell).floorToInt());
                const int32_t reach = static_cast<int32_t>((radius * 2 / cell).floorToInt()) + 1;
                if (ci - reach < 2 || cj - reach < 2 || ci + reach > cells - 2 || cj + reach > cells - 2) continue;
                if (flatDist(px, py, rg.ford_) < m(140)) continue;
                if (c.landmarkAt(px + OX, py + OY) || c.fairGround().weight(px + OX, py + OY) > Fixed::zero()) continue;  // its ground is shaped already
                bool town = false;  // not inside a city's walls
                for (const Continent::City& city : c.cities()) town = town || flatDist(px + OX, py + OY, city.pos) < city.radius * 2;
                if (town) continue;
                // Dry, gentle, open ground well clear of rivers, roads and the berm.
                bool ok = true;
                Fixed rim = m(100000), top = -m(100000);
                for (int32_t j = cj - reach; j <= cj + reach && ok; ++j) {
                    for (int32_t i = ci - reach; i <= ci + reach && ok; ++i) {
                        const size_t k = static_cast<size_t>(j) * n + i;
                        ok = rg.water_[k].raw == kDryRaw && roadDist[k] > m(12) && mountain[k] < Continent::peakHeight(30);
                        const Fixed d = flatDist(cell * i, cell * j, {px, py, Fixed::zero()});
                        if (d >= radius && d < radius + cell) rim = min(rim, shaped[k]);
                        if (d < radius) top = max(top, shaped[k]);
                    }
                }
                if (!ok || rim > m(99999) || top - rim > m(3)) continue;
                if (distanceTo(rg.berms_, px, py, radius + m(10)) < radius + m(8)) continue;
                const Fixed surface = rim - r(1, 4);
                for (int32_t j = cj - reach; j <= cj + reach; ++j) {
                    for (int32_t i = ci - reach; i <= ci + reach; ++i) {
                        const size_t k = static_cast<size_t>(j) * n + i;
                        const Fixed t = flatDist(cell * i, cell * j, {px, py, Fixed::zero()}) / radius;
                        if (t >= Fixed::one()) continue;
                        shaped[k] = min(shaped[k], surface - r(1, 5) - depth * (Fixed::one() - t * t));
                        rg.water_[k] = surface;
                    }
                }
                rg.ponds_.push_back({px, py, radius});
            }
        }
    }
    // The fair ground (Continent::FairGround): each sample east of its axis takes the height of its image in the west
    // (the fine detail and the berm with it), wholly inside it and by less and less across its blend; inside it the water
    // and the road are the image's too. The axis is a line of the grid, so the image of a sample is a sample.
    const Continent::FairGround& fair = c.fairGround();
    const int64_t axisIx = ((fair.centre.x - OX) / cell).floorToInt();
    if (fair.centre.x - OX == cell * axisIx) {
        rg.mirror_ = {true, fair.centre.x - OX, fair.halfAcross, fair.centre.y - fair.halfAlong - OY, fair.centre.y + fair.halfAlong - OY, fair.greenAcross, fair.greenAlong};
        for (int32_t iy = 0; iy < n; ++iy)
            for (int64_t ix = std::max<int64_t>(axisIx + 1, 0); ix < n; ++ix) {
                const int64_t tx = axisIx * 2 - ix;
                if (tx < 0) break;
                const Fixed w = fair.weight(OX + cell * ix, OY + cell * iy);
                if (w == Fixed::zero()) continue;
                const size_t i = static_cast<size_t>(iy) * n + static_cast<size_t>(ix), t = static_cast<size_t>(iy) * n + static_cast<size_t>(tx);
                shaped[i] += (shaped[t] - shaped[i]) * w;
                if (w < Fixed::one()) continue;
                shaped[i] = shaped[t];
                rg.water_[i] = rg.water_[t];
                roadDist[i] = roadDist[t];
                mountain[i] = mountain[t];
            }
    }
    rg.terrain_ = Terrain::fromSamples(cells, cell, shaped);
    for (Work& w : rg.works_) {
        if (w.kind == Work::Kind::Engine) continue;  // (on its tower's top)
        w.a.z = rg.terrain_.heightAt(w.a.x, w.a.y);
        w.b.z = rg.terrain_.heightAt(w.b.x, w.b.y);
    }
    // The level below which things look drowned: the lowest water in the
    // window (a town far from the ford may stand below the ford's river).
    rg.waterLevel_ = -m(1000);
    for (const Fixed w : rg.water_)
        if (w.raw != kDryRaw && (rg.waterLevel_ == -m(1000) || w < rg.waterLevel_)) rg.waterLevel_ = w;

    for (const Polyline& road : c.roads()) {
        Polyline local{{}, road.halfWidth, road.widths};
        for (const Vec3& p : road.points) local.points.push_back(toLocal(p));
        rg.roads_.push_back(local);
    }
    for (const std::vector<Continent::River>* list : {&c.rivers(), &c.streams()}) {
        for (const Continent::River& rv : *list) {
            Polyline local{{}, rv.halfWidth};
            for (const Vec3& p : rv.points) local.points.push_back(toLocal(p));
            rg.rivers_.push_back(local);
        }
    }

    // Ground types per cell, from the cell's four corners.
    rg.ground_.resize(static_cast<size_t>(cells) * cells);
    for (int32_t iy = 0; iy < cells; ++iy) {
        for (int32_t ix = 0; ix < cells; ++ix) {
            const size_t i00 = static_cast<size_t>(iy) * n + ix, i10 = i00 + 1, i01 = i00 + n, i11 = i01 + 1;
            const Fixed a = shaped[i00], b = shaped[i10], cc = shaped[i01], d = shaped[i11];
            const Fixed z = (a + b + cc + d) / 4;
            const Fixed slope = max(max(abs(a - b), abs(cc - d)), max(abs(a - cc), abs(b - d))) / kCellSize;
            const Fixed x = OX + cell * ix + cell / 2, y = OY + cell * iy + cell / 2;
            int wet = 0;
            Fixed surface;
            for (size_t k : {i00, i10, i01, i11}) {
                if (rg.water_[k].raw == kDryRaw) continue;
                ++wet;
                surface += rg.water_[k];
            }
            const Fixed road = (roadDist[i00] + roadDist[i10] + roadDist[i01] + roadDist[i11]) / 4;
            Ground g;
            // Any cell the deck passes through, however narrow the deck.
            bool decked = false;
            Fixed deck;
            for (const Deck& dk : rg.decks_) {
                const Fixed range = dk.halfSpan + dk.halfWidth + cell;  // (a box round it first: the whole continent has over a thousand)
                if (abs(x - OX - dk.centre.x) > range || abs(y - OY - dk.centre.y) > range) continue;
                if (Deck{dk.centre, dk.dir, dk.halfSpan, dk.halfWidth + cell * 3 / 4}.contains(x - OX, y - OY)) {
                    const Fixed top = dk.heightAt(x - OX, y - OY);
                    if (!decked || top > deck) deck = top;
                    decked = true;
                }
            }
            if (decked && deck > z + r(1, 2)) {
                g = Ground::Bridge;
            } else if (wet >= 2 && surface / wet > z) {
                g = surface / wet - z < r(11, 10) ? Ground::Shallows : Ground::DeepWater;
            } else if (slope > r(3, 5) && road >= m(3) && !rg.nearDitch(x - OX, y - OY)) {
                g = Ground::Rock;
            } else {
                const Fixed mtn = (mountain[i00] + mountain[i10] + mountain[i01] + mountain[i11]) / 4;
                g = c.landGround(x, y, z, mtn, road);
            }
            rg.ground_[static_cast<size_t>(iy) * cells + ix] = g;
        }
    }

    // Mud: the trodden margins of the water, where the ground sits barely above
    // it, in patches; and the churned approaches to the ford.
    {
        const uint64_t sm = noise::nextSeed(c.seed() ^ 0x3D0D);
        std::vector<Ground> muddy = rg.ground_;
        for (int32_t iy = 2; iy + 2 < cells; ++iy) {
            for (int32_t ix = 2; ix + 2 < cells; ++ix) {
                const size_t k = static_cast<size_t>(iy) * cells + ix;
                const Ground g = rg.ground_[k];
                if (g != Ground::Plains && g != Ground::Road) continue;
                const Fixed x = cell * ix + cell / 2, y = cell * iy + cell / 2;
                const Fixed z = shaped[static_cast<size_t>(iy) * n + ix];
                const bool margin = muddyShore(sm, x, y, z, [&](int dx, int dy) { return rg.water_[static_cast<size_t>(iy + dy) * n + ix + dx]; });
                const bool ford = g == Ground::Road && flatDist(x, y, rg.ford_) < m(40);
                if (margin || ford) muddy[k] = Ground::Mud;
            }
        }
        rg.ground_.swap(muddy);
    }
    // The fair ground's cells east of the axis are their images' (wood, mud and road alike).
    if (rg.mirror_.on)
        for (int32_t iy = 0; iy < cells; ++iy)
            for (int64_t ix = std::max<int64_t>(axisIx, 0); ix < cells; ++ix) {
                const int64_t tx = axisIx * 2 - 1 - ix;
                if (tx < 0) break;
                if (rg.mirror_.holds(cell * ix + cell / 2, cell * iy + cell / 2))
                    rg.ground_[static_cast<size_t>(iy) * cells + static_cast<size_t>(ix)] = rg.ground_[static_cast<size_t>(iy) * cells + static_cast<size_t>(tx)];
            }

    // A hamlet along the road west of the ford.
    {
        const Polyline* road = nullptr;
        Fixed nearest = m(1000000);
        for (const Polyline& rd : rg.roads_) {
            const Fixed d = distanceTo({rd}, rg.ford_.x, rg.ford_.y, m(1000000));
            if (d < nearest) {
                nearest = d;
                road = &rd;
            }
        }
        int placed = 0;
        for (int64_t along = 120; road && along <= 330 && placed < 9; along += 24) {
            // Walk west from the ford along the road's general direction.
            const Fixed px = rg.ford_.x - m(along);
            Fixed bestD = m(1000000), py = rg.ford_.y;
            for (int64_t dy = -200; dy <= 200; dy += 2) {
                const Fixed d = distanceTo({*road}, px, rg.ford_.y + m(dy), m(1000));
                if (d < bestD) {
                    bestD = d;
                    py = rg.ford_.y + m(dy);
                }
            }
            const Fixed side = (placed % 2 == 0) ? m(15) : -m(15);
            const Fixed hx = px, hy = py + side;
            if (rg.groundAt(hx, hy) == Ground::DeepWater || rg.groundAt(hx, hy) == Ground::Shallows) continue;
            if (fair.weight(hx + OX, hy + OY) > Fixed::zero()) continue;  // (the fair ground has no house on one bank that the other lacks)
            Obstacle o;
            o.kind = Obstacle::Kind::House;
            o.pos = {hx, hy, rg.terrain_.heightAt(hx, hy)};
            o.halfX = r(18, 5);
            o.halfY = r(13, 5);
            o.height = r(9, 2);
            o.variant = static_cast<uint8_t>(placed % 3);
            rg.obstacles_.push_back(o);
            ++placed;
        }
    }
    // The landmarks' buildings: Church Hill's church, its tower and graves.
    for (const Continent::Landmark& lm : c.landmarks()) {
        for (const Obstacle& b : lm.buildings) {
            Obstacle o = b;
            o.pos = toLocal(b.pos);
            const Fixed reach = max(max(o.halfX, o.halfY), o.radius);
            if (o.pos.x < reach || o.pos.y < reach || o.pos.x > cell * cells - reach || o.pos.y > cell * cells - reach) continue;
            rg.obstacles_.push_back(o);
        }
    }
    // The sites' stones (Continent::Site; the renderer draws each site as one
    // model, and these follow it): a ruin's columns, walls, rubble and the
    // pit in its floor, a temple's columns and hall, a sage's tower. Solid, so
    // no one stands inside them. A ruin's platform is a raised floor on a
    // stepped base, solid to the ground, that men climb to by its stair (Floor).
    std::vector<Vec3> clearings;  // nothing grows on a site (x, y, radius)
    for (size_t si = 0; si < c.sites().size(); ++si) {
        const Continent::Site& st = c.sites()[si];
        const Vec3 at = toLocal(st.pos);
        const Fixed size = m(Continent::Site::size(st.kind));
        if (at.x < -size || at.y < -size || at.x > cell * cells + size || at.y > cell * cells + size) continue;
        // Out to the corners of its footprint (a ruin's paving reaches them).
        clearings.push_back({at.x, at.y, siteClearing(st.kind == Continent::Site::Kind::Ruin, size)});
        const int turns = Continent::Site::turns(si);
        for (const SiteStone& s : siteStones(st.kind)) {
            // Its middle and half sizes in the model (thousandths), turned and scaled.
            const Vec3 p = sitePoint(s.x, s.y, size, turns);
            Fixed hx = r(s.hx, 1000) * size, hy = r(s.hy, 1000) * size;
            if (turns & 1) std::swap(hx, hy);
            Obstacle o;
            o.kind = s.round ? Obstacle::Kind::Pillar : Obstacle::Kind::House;
            o.variant = Obstacle::kSiteStone;
            o.pos = {at.x + p.x, at.y + p.y, Fixed::zero()};
            if (o.pos.x < hx || o.pos.y < hy || o.pos.x > cell * cells - hx || o.pos.y > cell * cells - hy) continue;
            o.pos.z = rg.terrain_.heightAt(o.pos.x, o.pos.y);
            o.radius = s.round ? hx : Fixed::zero();  // a column's (hx its radius)
            o.halfX = hx;
            o.halfY = hy;
            o.height = r(s.top, 1000) * size;
            // (The tomb stands over the pit, on the kerb about it: game/render/renderer_tomb.cpp.)
            if (st.kind == Continent::Site::Kind::Ruin && s.x > -140 && s.x < 155 && s.y > 15 && s.y < 295) o.height = max(o.height, m(9));
            rg.obstacles_.push_back(o);
        }
        if (st.kind != Continent::Site::Kind::Ruin) continue;
        // The ruin's platform, on the levelled ground it stands on (Continent
        // carve: st.pos.z all over its footprint), and the stair up to it.
        const Vec3 a = sitePoint(kRuinFloor[0], kRuinFloor[1], size, turns), b = sitePoint(kRuinFloor[2], kRuinFloor[3], size, turns);
        const Fixed floorZ = st.pos.z + r(kRuinFloor[4], 1000) * size;
        Deck floor{{at.x + (a.x + b.x) / 2, at.y + (a.y + b.y) / 2, floorZ}, {Fixed::one(), Fixed::zero(), Fixed::zero()},
                   abs(b.x - a.x) / 2, abs(b.y - a.y) / 2};
        floor.raised = true;
        floor.ramp = true;
        const Vec3 foot = at + sitePoint(kRuinStair[0], kRuinStair[1], size, turns), head = at + sitePoint(kRuinStair[2], kRuinStair[3], size, turns);
        const Vec3 run = (head - foot).flat();
        const Fixed len = run.length();
        const Vec3 dir = run / len;
        Deck stair{{(foot.x + head.x) / 2, (foot.y + head.y) / 2, st.pos.z + (floorZ - st.pos.z) / 2}, dir, len / 2, r(kRuinStair[4], 1000) * size};
        stair.rise = floorZ - st.pos.z;
        stair.raised = true;
        stair.ramp = true;
        Floor f;
        f.deck = rg.decks_.size();
        f.stair = f.deck + 1;
        // Before the stair on the paving, and on its lowest step.
        f.foot = foot - dir * r(3, 2);
        f.foot.z = st.pos.z;
        f.bottom = foot + dir * r(2, 5);
        f.bottom.z = st.pos.z + stair.rise * r(2, 5) / len;
        // The stepped base it stands on, out to the plinth's foot.
        const Vec3 ba = at + sitePoint(kRuinBase[0], kRuinBase[1], size, turns), bb = at + sitePoint(kRuinBase[2], kRuinBase[3], size, turns);
        f.baseLo = {min(ba.x, bb.x), min(ba.y, bb.y), st.pos.z};
        f.baseHi = {max(ba.x, bb.x), max(ba.y, bb.y), floorZ};
        rg.decks_.push_back(floor);
        rg.decks_.push_back(stair);
        rg.floors_.push_back(f);
    }
    // A shrine of standing pillars on the highest dry ground in the window
    // (not on a landmark with buildings of its own).
    Vec3 shrine{m(200), m(800), Fixed::zero()};
    {
        Fixed top = -m(1000);
        for (int32_t iy = 32; iy < cells - 32; iy += 4) {
            for (int32_t ix = 32; ix < cells - 32; ix += 4) {
                const Fixed z = shaped[static_cast<size_t>(iy) * n + ix];
                const Ground g = rg.cellGround(ix, iy);
                const Continent::Landmark* lm = c.landmarkAt(OX + cell * ix, OY + cell * iy);
                if (lm && !lm->buildings.empty()) continue;
                if (fair.weight(OX + cell * ix, OY + cell * iy) > Fixed::zero()) continue;  // (nor on the fair ground)
                bool onSite = false;  // nor on a ruin's levelled ground, nor a temple's
                for (const Vec3& s : clearings) onSite = onSite || flatDist(cell * ix, cell * iy, {s.x, s.y, Fixed::zero()}) < s.z + m(16);
                if (onSite) continue;
                if (z > top && g != Ground::Rock && g != Ground::Shallows && g != Ground::DeepWater) {
                    top = z;
                    shrine = {cell * ix, cell * iy, z};
                }
            }
        }
        for (int i = 0; i < 8; ++i) {
            Obstacle o;
            o.kind = Obstacle::Kind::Pillar;
            const Fixed angle = kTwoPi * i / 8;
            const Fixed x = shrine.x + cos(angle) * 10, y = shrine.y + sin(angle) * 10;
            o.pos = {x, y, rg.terrain_.heightAt(x, y)};
            o.radius = r(39, 50);  // its foot, as drawn (the shaft is 0.6 m round)
            o.height = i % 3 == 1 ? r(8, 5) : r(11, 2);
            o.variant = static_cast<uint8_t>(i % 3);
            rg.obstacles_.push_back(o);
        }
        Obstacle altar;
        altar.kind = Obstacle::Kind::House;
        altar.pos = {shrine.x, shrine.y, rg.terrain_.heightAt(shrine.x, shrine.y)};
        altar.halfX = r(3, 2);
        altar.halfY = r(3, 2);
        altar.height = r(6, 5);
        altar.variant = Obstacle::kAltar;
        rg.obstacles_.push_back(altar);
    }
    // The same trees wherever the window is cut (see sceneryPoint).
    std::vector<Vec3> keepouts;  // where no rock that breaks the surface stands (in the window's coordinates)
    for (const Vec3& k : c.waterKeepouts()) {
        const Vec3 at = toLocal(k);
        if (at.x > -k.z && at.y > -k.z && at.x < cell * cells + k.z && at.y < cell * cells + k.z) keepouts.push_back({at.x, at.y, k.z});
    }
    // What stands about the towns' houses (Continent::yardOf): low, and solid like the houses.
    for (size_t ci = 0; ci < c.cities().size(); ++ci) {
        const Vec3 at = toLocal(c.cities()[ci].pos);
        const Fixed size = c.cities()[ci].radius * 2;
        if (at.x < -size || at.y < -size || at.x > cell * cells + size || at.y > cell * cells + size) continue;
        for (const Continent::YardThing& t : c.yardOf(ci)) {
            Obstacle o;
            o.kind = t.round ? Obstacle::Kind::Pillar : Obstacle::Kind::House;
            o.variant = Obstacle::kSiteStone;
            o.pos = toLocal(t.middle);
            if (o.pos.x < t.halfX || o.pos.y < t.halfY || o.pos.x > cell * cells - t.halfX || o.pos.y > cell * cells - t.halfY) continue;
            o.pos.z = c.cities()[ci].pos.z;
            o.radius = t.round ? t.halfX : Fixed::zero();
            o.halfX = t.halfX, o.halfY = t.halfY, o.height = t.height;
            rg.obstacles_.push_back(o);
        }
    }
    rg.scatterScenery(sceneryContinentSeed(c.seed()), rg.obstacles_.size(), shrine, m(15), clearings, &keepouts);
    return rg;
}

uint64_t Region::checksum() const {
    StateHasher h;
    for (Fixed s : terrain_.samples()) h.addI64(s.raw);
    for (Ground g : ground_) h.addU64(static_cast<uint64_t>(g));
    h.addI64(origin_.x.raw);
    h.addI64(origin_.y.raw);
    for (Fixed w : water_) h.addI64(w.raw);
    h.addU64(obstacles_.size());
    for (const Obstacle& o : obstacles_) {
        h.addU64(static_cast<uint64_t>(o.kind));
        h.addI64(o.pos.x.raw);
        h.addI64(o.pos.y.raw);
        h.addI64(o.pos.z.raw);
        h.addI64(o.radius.raw);
        h.addI64(o.height.raw);
        h.addI64(o.halfX.raw);
        h.addI64(o.halfY.raw);
        h.addU64(o.variant);
        h.addU64(o.solid);
    }
    for (const Deck& d : decks_)
        for (Fixed v : {d.centre.x, d.centre.y, d.centre.z, d.dir.x, d.dir.y, d.halfSpan, d.halfWidth, d.rise, d.rampLo, d.rampHi, d.endLo, d.endHi}) h.addI64(v.raw);
    for (const Floor& f : floors_) {
        h.addU64(f.deck);
        h.addU64(f.stair);
        for (Fixed v : {f.foot.x, f.foot.y, f.foot.z, f.bottom.x, f.bottom.y, f.bottom.z, f.baseLo.x, f.baseLo.y, f.baseHi.x, f.baseHi.y}) h.addI64(v.raw);
    }
    for (const WallSeg& w : walls_) {
        for (Fixed v : {w.a.x, w.a.y, w.a.z, w.b.x, w.b.y, w.halfThick, w.top, w.walk, w.out.x, w.out.y}) h.addI64(v.raw);
        for (Fixed c : w.crenels) h.addI64(c.raw);
    }
    for (const Rampart& rp : ramparts_)
        for (const Rampart::Embrasure& e : rp.embrasures)
            for (Fixed v : {e.pos.x, e.pos.y, e.pos.z}) h.addI64(v.raw);
    for (const Gate& g : gates_) {
        for (Fixed v : {g.a.x, g.a.y, g.a.z, g.b.x, g.b.y, g.halfThick, g.top, g.out.x, g.out.y}) h.addI64(v.raw);
        h.addI64(g.maxHp);
        h.addI64(g.ring);
    }
    for (const Work& w : works_) {
        h.addU64(static_cast<uint64_t>(w.kind));
        for (Fixed v : {w.a.x, w.a.y, w.a.z, w.b.x, w.b.y, w.b.z, w.halfThick, w.height, w.out.x, w.out.y}) h.addI64(v.raw);
        h.addI64(w.maxHp);
        h.addI64(w.ring);
    }
    for (const Ditch& d : ditches_) {
        for (Fixed v : {d.centre.x, d.centre.y, d.bankIn, d.inner, d.outer}) h.addI64(v.raw);
        h.addU64(d.wet);
        for (const Vec3& c : d.causeways)
            for (Fixed v : {c.x, c.y, c.z}) h.addI64(v.raw);
    }
    return h.value();
}

}  // namespace illyria::sim
