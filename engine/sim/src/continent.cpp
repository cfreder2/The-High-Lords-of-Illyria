#include "illyria/sim/continent.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include "continent_shapes.h"
#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/noise.h"

namespace illyria::sim {

using namespace continent_shapes;

namespace {

// polylineDist over a river, skipping runs of segments whose boxes are too far.
Fixed riverDist(const Continent::River& rv, Fixed px, Fixed py, Fixed limit, size_t& seg, Fixed& segT) {
    Fixed best = limit * limit;
    bool found = false;
    for (size_t b = 0; b < rv.boxes.size(); ++b) {
        const Continent::River::Box& box = rv.boxes[b];
        if (px < box.minX - limit || px > box.maxX + limit || py < box.minY - limit || py > box.maxY + limit) continue;
        const size_t end = std::min(rv.points.size() - 1, (b + 1) * Continent::River::kSpan);
        for (size_t i = b * Continent::River::kSpan; i < end; ++i) {
            Fixed t;
            const Fixed d = segDistSq(px, py, rv.points[i], rv.points[i + 1], t);
            if (d < best) {
                best = d;
                seg = i;
                segT = t;
                found = true;
            }
        }
    }
    return found ? sqrt(best) : limit;
}

// Normalised elliptical distance: < 1 inside.
Fixed ellipse(const Continent::Area& a, Fixed x, Fixed y) {
    const Fixed dx = (x - a.centre.x) / a.rx, dy = (y - a.centre.y) / a.ry;
    return sqrt(dx * dx + dy * dy);
}

// How far in from its shore an isle is (as `ellipse`, < 1 inside), the outline wandering: the ellipse
// domain-warped at two scales (single octaves of value noise: smooth, so no pinched inlet can close into a puddle) (lobes and headlands over the whole shape, bays and points a sixth of it), so it is
// not a drawn oval. The middle stays put (the warp fades in from it), so what stands at an isle's middle still
// does. The warp keeps the shore within about 1.4 of the ellipse's reach.
Fixed shoreDistance(uint64_t seed, const Continent::Area& a, Fixed x, Fixed y) {
    const Fixed dx = (x - a.centre.x) / a.rx, dy = (y - a.centre.y) / a.ry;
    const Fixed q0 = sqrt(dx * dx + dy * dy);
    if (q0 > Fixed::fromInt(3)) return q0;
    const int64_t reach = std::min(a.rx.floorToInt(), a.ry.floorToInt());
    const int64_t lobes = std::max<int64_t>(20, reach * 2), bays = std::max<int64_t>(10, reach * 2 / 3);
    const Fixed fade = noise::smoothstep(Fixed::zero(), r(3, 5), q0);
    const auto warp = [&](uint64_t sd) {
        return ((noise::value(sd, x, y, lobes) - r(1, 2)) * r(2, 1) + (noise::value(sd ^ 0x9E37, x, y, bays) - r(1, 2)) * r(1, 2)) * fade;
    };
    const Fixed u = dx + warp(seed), v = dy + warp(noise::nextSeed(seed));
    return sqrt(u * u + v * v);
}

// How far in from its shore a lake is (as `ellipse`, < 1 inside). A lake is a calm body of water, not a drawn oval and not a
// ragged pool, and it is made of three smooth things in the ellipse's own units (so a long thin lake and a broad one get
// the same shape, stretched, and the number of lobes does not depend on the size):
//   - a slow swell over the whole body and a gentler one half its size: single-octave value noise (no fbm octaves, so no
//     ragged arms) warping the ellipse into a pebble, a cape or two;
//   - one cove, a round bay bitten into the shore in the direction `bay` and eased into it (a smooth maximum, so its
//     two horns are rounded capes, not cusps): the kidney's dent, and the bay a river mouth might lie in.
// The shore stays one closed curve, within about +-0.6 of the ellipse's reach.
constexpr int64_t kLakeSwell = 700, kLakeBay = 360;  // lattice spacings in the lake's own units (512 = one reach): about 1.4 and 0.7 reaches
constexpr Fixed kLakeSwellAmp = Fixed::fromRatio(7, 10), kLakeBayAmp = Fixed::fromRatio(1, 4);
// Each lake draws its shape from the seed and this salt (chosen so that every lake of the game's continent and of the two design
// seeds the audits check has a cove that shows: deviation from its ellipse over 0.125 and solidity under 0.965).
constexpr uint64_t kLakeSalt = 100;
constexpr Fixed kCoveRadius = Fixed::fromRatio(31, 50), kCoveEase = Fixed::fromRatio(3, 20);
Fixed lakeShoreDistance(uint64_t seed, const Continent::Area& a, Fixed x, Fixed y, Fixed bayX, Fixed bayY, Fixed pinX, Fixed pinY) {
    const Fixed dx = (x - a.centre.x) / a.rx, dy = (y - a.centre.y) / a.ry;
    const Fixed q0 = sqrt(dx * dx + dy * dy);
    if (q0 > Fixed::fromInt(3)) return q0;
    const Fixed fade = noise::smoothstep(Fixed::zero(), r(3, 5), q0);
    // Where the isles lie (pin) the swell dies away, so a spit that was laid out to reach the ellipse's shore reaches the shore.
    Fixed free = Fixed::one();
    if (q0 > r(1, 50) && (pinX != Fixed::zero() || pinY != Fixed::zero()))
        free = Fixed::one() - noise::smoothstep(r(1, 2), r(9, 10), (dx * pinX + dy * pinY) / q0);
    const Fixed px = dx * 512, py = dy * 512;
    const auto warp = [&](uint64_t sd) {
        return ((noise::value(sd, px, py, kLakeSwell) - r(1, 2)) * kLakeSwellAmp + (noise::value(sd ^ 0x9E37, px, py, kLakeBay) - r(1, 2)) * kLakeBayAmp) * fade * free;
    };
    const Fixed u = dx + warp(seed), v = dy + warp(noise::nextSeed(seed));
    const Fixed inside = sqrt(u * u + v * v) - Fixed::one();  // < 0 in the pebble
    // The cove's disc, centred on the shore in the bay's direction, as the depth into it (> 0 inside).
    const Fixed cx = u - bayX * r(11, 10), cy = v - bayY * r(11, 10);  // (in the pebble's own, warped, space: the shore there is at 1)
    const Fixed cove = kCoveRadius - sqrt(cx * cx + cy * cy);
    // Smooth maximum: the pebble less the cove.
    const Fixed gap = abs(inside - cove);
    const Fixed h = max(kCoveEase - gap, Fixed::zero()) / kCoveEase;
    return Fixed::one() + max(inside, cove) + h * h * kCoveEase / 4;
}

constexpr Fixed kValleyReach = scaled(450);
// How far a sample looks for the nearest river (its riverDist goes no
// further): far enough for everything placed by it (towns keep their walls
// clear of the water, the relief and the landmarks keep off its banks).
constexpr Fixed kRiverReach = Fixed::fromInt(300);
constexpr Fixed kValleySlope = Fixed::fromRatio(6, 100);
// A river's surface keeps this far below its lower bank, the bank being sampled out to this many metres past the
// water's own half width; and falls no faster than this (1 in 10) along its course.
constexpr Fixed kRiverMargin = Fixed::fromRatio(7, 20);
// The channel lies this far below the ground along its middle, and cuts a gorge no deeper than this below that.
constexpr Fixed kChannelBelowLand = Fixed::fromRatio(3, 2), kMaxGorge = Fixed::fromInt(3);
constexpr int64_t kRimReach = 6;
// A river that ends in the sea widens up to this many more times its width over its last 140 m (flare).
constexpr Fixed kMouthFlare = Fixed::fromRatio(9, 5);
constexpr Fixed kMouthFlareLength = Fixed::fromInt(140);
constexpr int64_t kPadFade = 24;
constexpr int64_t kLeveeTaper = 160;  // the most a levee takes to taper off into the land (1 in 4: it can stand 40 m)
// A river does not rise nearer the sea than this.
constexpr Fixed kSourceInland = Fixed::fromInt(150);
constexpr Fixed kMaxRiverFall = Fixed::fromRatio(1, 10);
// Cities' walls: half the size they were first drawn (three quarters of what
// they were before the map shrank to a third), the walls themselves, their
// towers, gates and ramps as thick and as wide as ever.
constexpr Fixed kCapitalRadius = Fixed::fromInt(85), kTownRadius = Fixed::fromInt(55);
// A mountain-scale height (Continent::peakHeight).
constexpr Fixed peakM(int64_t v) { return Continent::peakHeight(v); }
// Metres between two towns' walls (their radii): beyond kMaxWallGap the placer
// prefers the better site to the wider gap; it never goes below kMinWallGap.
constexpr int64_t kMaxWallGap = 420;
// A village: houses round a green and a tower house, on a pad a third the size of a town's, with no wall.
constexpr Fixed kVillageRadius = Fixed::fromInt(30);
// Of the 80 places, eight are capitals, some are walled towns and the rest are villages. Walled places
// keep kWalledGap of open country between their walls (three bowshots: two hosts can form up between two towns out of
// reach of both), villages kVillageFromWalls from any wall (beyond a bow's 70 m from the walk) and kVillageGap from
// each other.
// Each of the eight realms has, in its own country (nearer its lord's seat on foot than any other's), kProvinceTowns
// walled towns, those that hold the crossings and passes among them, and kProvinceVillages villages: with the seats,
// the eighty.
constexpr size_t kProvinceTowns = 3, kProvinceVillages = 6;
static_assert(8 * (1 + kProvinceTowns + kProvinceVillages) == 80);
constexpr int64_t kWalledGap = 170, kVillageFromWalls = 85, kVillageGap = 60, kMaxVillageGap = 200;
// A town set to hold a crossing or a pass stands within kNarrowsReach of it, and no nearer than kNarrowsBack from its walls.
constexpr int64_t kNarrowsReach = 260, kPassReach = 420, kNarrowsBack = 25;
// No walled town on the Isle of the Seer (within this of its middle).
constexpr Fixed kIsleClear = Fixed::fromInt(260);
// No town this near Oakhaven Ford: the set battle there is fought on open
// ground (Battle::setUpFord: the two hosts 220 m apart either side of it, on the fair ground).
constexpr Fixed kFordClear = Fixed::fromInt(350);

// The fair ground at Oakhaven (Continent::FairGround): the isle in the ford, on the 4 m grid. The Aldwater runs straight down
// its axis for kFairStraight either way and is back on its own course kFairBend off, kFairRiverHalf from its middle to
// either bank; the ford's bar is shallow out to kFairShoalIn from the isle's middle and the water is at its full depth
// kFairShoalOut off, so between the ford and each bridge it cannot be waded.
constexpr int64_t kFairX = 1656, kFairY = 2420;
constexpr int64_t kFieldX = 1472, kFieldY = 2488;  // the open field's middle (the open ground nearest the ford, clear of the towns)
constexpr Fixed kFairStraight = Fixed::fromInt(204), kFairBend = Fixed::fromInt(272), kFairRiverHalf = Fixed::fromInt(18);
constexpr Fixed kFairShoalIn = Fixed::fromInt(20), kFairShoalOut = Fixed::fromInt(38), kFairFord = Fixed::fromInt(30);
constexpr int64_t kFairBridgeOff = 96;
constexpr size_t kFairRoad = 1;  // the road that crosses there, in the design's order
constexpr Fixed kFairRoadStraight = Fixed::fromInt(200), kFairRoadBend = Fixed::fromInt(300);
constexpr Fixed kFairBridgeHalfWidth = Fixed::fromInt(3);

// Bounding boxes of runs of a river's segments (River::boxes), so a sample skips the far ones.
void boxRiver(Continent::River& rv) {
    rv.boxes.clear();
    for (size_t b = 0; b * Continent::River::kSpan + 1 < rv.points.size(); ++b) {
        Continent::River::Box box{m(1000000), m(1000000), -m(1000000), -m(1000000)};
        const size_t end = std::min(rv.points.size() - 1, (b + 1) * Continent::River::kSpan);
        for (size_t i = b * Continent::River::kSpan; i <= end; ++i) {
            box.minX = min(box.minX, rv.points[i].x);
            box.minY = min(box.minY, rv.points[i].y);
            box.maxX = max(box.maxX, rv.points[i].x);
            box.maxY = max(box.maxY, rv.points[i].y);
        }
        rv.boxes.push_back(box);
    }
}

// A castle whose houses wall men in. A battle's navigation grid closes every 4 m cell a house touches, a wall or a
// tower passes through, or a ramp stands over (NavGrid), so a row of houses with gaps of a few metres is a wall to
// it, and with the keep and the ramps can cut a ramp's foot (or the whole back of the yard) off from the courtyard
// and the gate: men who walked down a ramp stood at its foot for good, and a squad sent in at a broken gate could
// not reach the ramps. This is that closure on the same grid, from the castle's own geometry; while a ramp's foot
// (the open cell nearest it, as a route starts from) is not reached from the courtyard, the house nearest the way
// between them is taken down, as many as it takes; and then the same for any other ground within the walls.
void unsealCastle(Continent::Castle& k) {
    using Castle = Continent::Castle;
    if (k.rings.empty() || k.houses.empty() || k.ramps.empty()) return;
    constexpr int64_t kCell = 4;
    constexpr size_t kPocketCells = 4;  // the least ground worth a house
    const auto cellOf = [&](Fixed v) { return (v / m(kCell)).floorToInt(); };
    Fixed lo[2] = {m(1000000), m(1000000)}, hi[2] = {-m(1000000), -m(1000000)};
    for (const Vec3& q : k.rings.front().corners) {
        lo[0] = min(lo[0], q.x), hi[0] = max(hi[0], q.x);
        lo[1] = min(lo[1], q.y), hi[1] = max(hi[1], q.y);
    }
    const int64_t x0 = cellOf(lo[0]) - 3, y0 = cellOf(lo[1]) - 3;
    const int64_t nx = cellOf(hi[0]) + 3 - x0 + 1, ny = cellOf(hi[1]) + 3 - y0 + 1;
    const auto at = [&](int64_t cx, int64_t cy) { return static_cast<size_t>((cy - y0) * nx + (cx - x0)); };
    const auto inGrid = [&](int64_t cx, int64_t cy) { return cx >= x0 && cy >= y0 && cx < x0 + nx && cy < y0 + ny; };
    const auto middle = [&](int64_t cx, int64_t cy) { return Vec3{m(cx * kCell) + m(kCell) / 2, m(cy * kCell) + m(kCell) / 2, Fixed::zero()}; };
    // A wall's cells: those whose middle is within its half thickness and a half metre of it, and every one its line runs through.
    const auto closeWall = [&](std::vector<uint8_t>& closed, const Vec3& a, const Vec3& b, Fixed halfThick) {
        const Fixed reach = halfThick + r(1, 1);
        const Vec3 ab = (b - a).flat();
        const Fixed len2 = ab.lengthSq();
        for (int64_t cy = cellOf(min(a.y, b.y) - reach) - 1; cy <= cellOf(max(a.y, b.y) + reach) + 1; ++cy)
            for (int64_t cx = cellOf(min(a.x, b.x) - reach) - 1; cx <= cellOf(max(a.x, b.x) + reach) + 1; ++cx) {
                if (!inGrid(cx, cy)) continue;
                const Vec3 p = middle(cx, cy);
                const Fixed t = len2 > Fixed::zero() ? clamp((p - a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
                if ((p - (a + ab * t)).flat().lengthSq() < reach * reach) closed[at(cx, cy)] = 1;
            }
        const int64_t steps = (ab.length() * 2).floorToInt() + 1;
        for (int64_t i = 0; i <= steps; ++i) {
            const Vec3 p = a + ab * Fixed::fromRatio(i, steps);
            if (inGrid(cellOf(p.x), cellOf(p.y))) closed[at(cellOf(p.x), cellOf(p.y))] = 1;
        }
    };
    std::vector<int> tried(k.ramps.size(), 0);
    std::vector<uint8_t> gaveUp(k.ramps.size(), 0);
    std::vector<Castle::Ramp> original(k.ramps.size());
    for (int pass = 0; pass < 96; ++pass) {
        std::vector<uint8_t> closed(static_cast<size_t>(nx * ny), 0);
        for (const Castle::Ring& ring : k.rings)
            for (size_t i = 0; i < ring.corners.size(); ++i) {
                const Vec3 a = ring.corners[i], b = ring.corners[(i + 1) % ring.corners.size()];
                if (!ring.gateOn(i)) {
                    closeWall(closed, a, b, ring.thick / 2);
                    continue;
                }
                // A gate's wall is a wall either side of the gate (the passage in its middle is the way in). Left open from
                // corner to corner, as it was, a second gate in a long side wall let the yard's two halves meet round the
                // outside: Caldermouth, turned to face a new lane, had its keep and three houses across the yard and no ramp
                // a man in the courtyard could get to.
                const Vec3 ab = (b - a).flat();
                const Fixed len = ab.length();
                if (len <= ring.gateWidth) continue;
                const Vec3 along = ab / len, mid = a + ab * r(1, 2);
                closeWall(closed, a, mid - along * (ring.gateWidth / 2), ring.thick / 2);
                closeWall(closed, mid + along * (ring.gateWidth / 2), b, ring.thick / 2);
            }
        {
            const Vec3 ax = k.keepAxis, ay{-ax.y, ax.x, Fixed::zero()};
            const Vec3 corner[4] = {k.keep + (ax + ay) * k.keepHalf, k.keep + (ax - ay) * k.keepHalf, k.keep - (ax + ay) * k.keepHalf, k.keep - (ax - ay) * k.keepHalf};
            for (int i = 0; i < 4; ++i) closeWall(closed, corner[i], corner[(i + 1) % 4], Fixed::one());
        }
        for (const Castle::Tower& t : k.towers) {
            const Fixed reach = t.radius + r(1, 2);
            for (int64_t cy = cellOf(t.pos.y - reach) - 1; cy <= cellOf(t.pos.y + reach) + 1; ++cy)
                for (int64_t cx = cellOf(t.pos.x - reach) - 1; cx <= cellOf(t.pos.x + reach) + 1; ++cx)
                    if (inGrid(cx, cy) && (middle(cx, cy) - t.pos).flat().lengthSq() < reach * reach) closed[at(cx, cy)] = 1;
        }
        // A ramp where it stands more than a metre over the ground, and its landing.
        for (const Castle::Ramp& rp : k.ramps) {
            const Vec3 d = (rp.head - rp.foot).flat();
            const Fixed len = d.length(), rise = rp.head.z - rp.foot.z;
            if (len == Fixed::zero()) continue;
            const Vec3 dir = d / len;
            const Fixed from = rise > Fixed::one() ? len / rise : Fixed::zero(), to = len + Castle::kRampLanding;
            for (int64_t cy = cellOf(min(rp.foot.y, rp.head.y) - to) - 1; cy <= cellOf(max(rp.foot.y, rp.head.y) + to) + 1; ++cy)
                for (int64_t cx = cellOf(min(rp.foot.x, rp.head.x) - to) - 1; cx <= cellOf(max(rp.foot.x, rp.head.x) + to) + 1; ++cx) {
                    if (!inGrid(cx, cy)) continue;
                    const Vec3 rel = (middle(cx, cy) - rp.foot).flat();
                    const Fixed along = rel.dot(dir), across = abs(rel.x * dir.y - rel.y * dir.x);
                    if (along >= from - r(1, 2) && along <= to + r(1, 2) && across <= rp.halfWidth + r(1, 2)) closed[at(cx, cy)] = 1;
                }
        }
        for (const Castle::House& h : k.houses)
            for (int64_t cy = cellOf(h.pos.y - h.halfY); cy <= cellOf(h.pos.y + h.halfY); ++cy)
                for (int64_t cx = cellOf(h.pos.x - h.halfX); cx <= cellOf(h.pos.x + h.halfX); ++cx)
                    if (inGrid(cx, cy)) closed[at(cx, cy)] = 1;
        // The open cell nearest p within four cells (a route starts from it when its own cell is shut).
        const auto nearestOpen = [&](const Vec3& p, int64_t& ox, int64_t& oy) {
            bool found = false;
            Fixed best;
            for (int64_t cy = cellOf(p.y) - 4; cy <= cellOf(p.y) + 4; ++cy)
                for (int64_t cx = cellOf(p.x) - 4; cx <= cellOf(p.x) + 4; ++cx) {
                    if (!inGrid(cx, cy) || closed[at(cx, cy)]) continue;
                    const Fixed dd = (middle(cx, cy) - p).flat().lengthSq();
                    if (!found || dd < best) found = true, best = dd, ox = cx, oy = cy;
                }
            return found;
        };
        int64_t sx = 0, sy = 0;
        if (!nearestOpen(k.courtyard, sx, sy)) return;
        std::vector<uint8_t> reached(closed.size(), 0);
        std::vector<std::pair<int64_t, int64_t>> stack{{sx, sy}};
        reached[at(sx, sy)] = 1;
        while (!stack.empty()) {
            const auto [cx, cy] = stack.back();
            stack.pop_back();
            for (int64_t dy = -1; dy <= 1; ++dy)
                for (int64_t dx = -1; dx <= 1; ++dx) {
                    const int64_t X = cx + dx, Y = cy + dy;
                    if ((dx == 0 && dy == 0) || !inGrid(X, Y) || closed[at(X, Y)] || reached[at(X, Y)]) continue;
                    if (dx != 0 && dy != 0 && (closed[at(cx + dx, cy)] || closed[at(cx, cy + dy)])) continue;
                    reached[at(X, Y)] = 1;
                    stack.push_back({X, Y});
                }
        }
        // A ramp's foot not reached: the nearest reached cell to it, and the house nearest the way between.
        bool cut = false;
        size_t cutRamp = 0;
        Vec3 between;
        for (size_t ri = 0; ri < k.ramps.size(); ++ri) {
            const Castle::Ramp& rp = k.ramps[ri];
            if (gaveUp[ri]) continue;
            int64_t fx = 0, fy = 0;
            if (nearestOpen(rp.foot, fx, fy) && reached[at(fx, fy)]) continue;
            bool have = false;
            Fixed best;
            Vec3 target = k.courtyard;
            for (int64_t cy = y0; cy < y0 + ny; ++cy)
                for (int64_t cx = x0; cx < x0 + nx; ++cx) {
                    if (!reached[at(cx, cy)]) continue;
                    const Fixed dd = (middle(cx, cy) - rp.foot).flat().lengthSq();
                    if (!have || dd < best) have = true, best = dd, target = middle(cx, cy);
                }
            between = (rp.foot + target) * r(1, 2);
            cut = true;
            cutRamp = ri;
            break;
        }
        if (!cut) {
            // Every ramp is reached. Any other ground inside the walls that is not (a yard behind a row of houses): the house in the
            // gap between it and the rest is taken down too. Men sent there, or driven there in a fight, walked at the houses.
            const std::vector<Vec3>& walls = k.rings.front().corners;
            const auto within = [&](const Vec3& p) {
                bool in = false;
                for (size_t i = 0, j = walls.size() - 1; i < walls.size(); j = i++) {
                    const Vec3 &a = walls[i], &b = walls[j];
                    if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * ((p.y - a.y) / (b.y - a.y))) in = !in;
                }
                return in;
            };
            std::vector<uint8_t> seen = reached;
            size_t house = k.houses.size();
            for (int64_t cy = y0; cy < y0 + ny && house == k.houses.size(); ++cy)
                for (int64_t cx = x0; cx < x0 + nx && house == k.houses.size(); ++cx) {
                    if (closed[at(cx, cy)] || seen[at(cx, cy)] || !within(middle(cx, cy)) || (middle(cx, cy) - k.keep).flat().length() < k.keepHalf) continue;
                    std::vector<std::pair<int64_t, int64_t>> pocket{{cx, cy}};
                    seen[at(cx, cy)] = 1;
                    bool outside = false;
                    for (size_t i = 0; i < pocket.size(); ++i) {
                        const auto [px, py] = pocket[i];
                        outside = outside || !within(middle(px, py));
                        for (int64_t dy = -1; dy <= 1; ++dy)
                            for (int64_t dx = -1; dx <= 1; ++dx) {
                                const int64_t X = px + dx, Y = py + dy;
                                if ((dx == 0 && dy == 0) || !inGrid(X, Y) || closed[at(X, Y)] || seen[at(X, Y)]) continue;
                                if (dx != 0 && dy != 0 && (closed[at(px + dx, py)] || closed[at(px, py + dy)])) continue;
                                seen[at(X, Y)] = 1;
                                pocket.push_back({X, Y});
                            }
                    }
                    if (outside || pocket.size() < kPocketCells) continue;
                    // The house that stands nearest both sides of the gap: least way from the pocket to it and from it to the rest.
                    Fixed best = m(24);
                    for (size_t h = 0; h < k.houses.size(); ++h) {
                        Fixed there = m(1000), here = m(1000);
                        for (const auto& [px, py] : pocket) there = min(there, (middle(px, py) - k.houses[h].pos).flat().length());
                        if (there >= best) continue;
                        for (int64_t gy = cellOf(k.houses[h].pos.y) - 6; gy <= cellOf(k.houses[h].pos.y) + 6; ++gy)
                            for (int64_t gx = cellOf(k.houses[h].pos.x) - 6; gx <= cellOf(k.houses[h].pos.x) + 6; ++gx)
                                if (inGrid(gx, gy) && reached[at(gx, gy)] && within(middle(gx, gy))) here = min(here, (middle(gx, gy) - k.houses[h].pos).flat().length());
                        if (there + here < best) best = there + here, house = h;
                    }
                }
            if (house == k.houses.size()) return;
            k.houses.erase(k.houses.begin() + static_cast<std::ptrdiff_t>(house));
            continue;
        }
        size_t nearest = 0;
        Fixed nearestD = m(1000000);
        for (size_t i = 0; i < k.houses.size(); ++i) {
            const Fixed dd = (k.houses[i].pos - between).flat().lengthSq();
            if (dd < nearestD) nearestD = dd, nearest = i;
        }
        if (nearestD < m(40) * m(40)) {
            k.houses.erase(k.houses.begin() + static_cast<std::ptrdiff_t>(nearest));
            continue;
        }
        // No house is in the way: the ramp stands where the grid's cells close round its foot (against the wall and a tower).
        // It moves along its wall a metre or so either way until its foot is open to the yard; if none does, it stays.
        static constexpr int kShift[6] = {1, -1, 2, -2, 3, -3};
        Castle::Ramp& rp = k.ramps[cutRamp];
        if (tried[cutRamp] == 0) original[cutRamp] = rp;
        if (tried[cutRamp] >= 6) {
            rp = original[cutRamp];
            gaveUp[cutRamp] = 1;
            continue;
        }
        const Vec3 dir = unitFlat(original[cutRamp].head - original[cutRamp].foot);
        rp.foot = original[cutRamp].foot + dir * m(kShift[tried[cutRamp]]);
        rp.head = original[cutRamp].head + dir * m(kShift[tried[cutRamp]]);
        ++tried[cutRamp];
    }
}

}  // namespace

Fixed Continent::FairGround::weight(Fixed x, Fixed y) const {
    const Fixed dx = abs(x - centre.x), dy = abs(y - centre.y);
    if (dx >= halfAcross + blend || dy >= halfAlong + blend) return Fixed::zero();
    return (Fixed::one() - noise::smoothstep(halfAcross, halfAcross + blend, dx)) * (Fixed::one() - noise::smoothstep(halfAlong, halfAlong + blend, dy));
}

Fixed Continent::FairGround::isle(Fixed x, Fixed y) const {
    const Fixed dx = abs(x - centre.x), dy = abs(y - centre.y);
    if (dx >= isleAcross || dy >= isleAlong) return Fixed::zero();
    const Fixed u = dx / isleAcross, v = dy / isleAlong;
    const Fixed q = sqrt(u * u + v * v);
    // Its shore shelves up over the outer third; the rest is level.
    return q >= Fixed::one() ? Fixed::zero() : noise::smoothstep(Fixed::zero(), Fixed::one(), (Fixed::one() - q) * 3);
}

Continent::Continent(uint64_t seed, Relief relief) : seed_(seed) {
    fair_ = {{m(kFairX), m(kFairY), Fixed::zero()}, m(200), m(160), m(40), m(13), m(17), r(7, 5), m(kFairBridgeOff), kFairRiverHalf + m(6), m(120), m(40)};
    // The open field (west of Oakhaven Ford, north of the old east road): its hosts form up 32 m west and east of its
    // middle, each some 170 m from end to end. Crow Hill on the line between them to the north, 6.5 m high, its long faces
    // 1 in 8 toward each host and 1 in 6 to the south; the Sump, a bog at the hill's foot on the same line; Crowfoot Wood
    // on each shoulder of the hill, behind each host's northern flank. (Nothing in the south: its eastern half is the
    // Ford's west camp and green, 180 m away, and the image of its middle is the Ford's east camp. The Ford's fair ground
    // mirrors the eastern wood to its east bank: a wood north of each of its camps, beyond the upper bridge.)
    field_ = {m(kFieldX), m(kFieldY), Fixed::zero()};
    using SG = SetGround;
    setGround_.push_back({SG::Kind::Hill, field_.x, Fixed::zero(), field_.y + m(84), m(96), m(70), r(13, 2), "Crow Hill"});
    setGround_.push_back({SG::Kind::Wood, field_.x, m(102), field_.y + m(57), m(28), m(24), {}, "Crowfoot Wood"});
    setGround_.push_back({SG::Kind::Bog, field_.x, Fixed::zero(), field_.y + m(30), m(18), m(11), {}, "The Sump"});
    // The sea along the west coast and around the north-west, and an isle.
    sea_.push_back({N(-100, 0), N(-60, 1000), scaled(2100), false});
    sea_.push_back({N(0, 1080), N(400, 1100), scaled(2000), false});
    sea_.push_back({N(60, 880), N(75, 905), scaled(380), true});

    // Rivers, source to mouth. Branches start where their parent ends.
    rivers_.push_back({"River Aldwater",
                       {N(585, 1000), N(578, 920), N(590, 840), N(575, 760), N(582, 680), N(570, 600), N(576, 520), N(562, 450)},
                       m(16), r(7, 2)});
    rivers_.push_back({"Westrun",
                       {N(562, 450), N(500, 445), N(440, 438), N(370, 430), N(300, 440), N(230, 452), N(160, 462), N(80, 470), N(0, 476)},
                       m(13), m(3)});
    rivers_.push_back({"Sorrow",
                       {N(562, 450), N(566, 380), N(572, 300), N(560, 220), N(566, 140), N(555, 60), N(560, -20)},
                       m(13), m(3)});
    rivers_.push_back({"Emberflow", {N(790, 425), N(780, 390), N(730, 372), N(660, 380), N(600, 386), N(566, 380)}, m(9), r(5, 2)});
    // The Greymere leaves the Aldwater and runs west to the sea, cutting off the
    // north-west country: only Greymere Bridge and Greymere Ford lead in.
    rivers_.push_back({"Greymere",
                       {N(575, 760), N(500, 748), N(420, 735), N(330, 722), N(270, 712), N(210, 705), N(150, 715), N(90, 712), N(0, 710)},
                       m(11), r(11, 4)});
    rivers_.push_back({"Wending", {N(300, 290), N(230, 282), N(170, 268), N(110, 262), N(0, 255)}, m(8), m(2)});
    // (The Coldbrook, a creek that ran from the northern shore up into the Aldwater, is gone: the land falls
    // from the Aldwater's head to the sea over less room than a river may fall in, and water does not run uphill.)

    // Mountain chains. The gaps between them, and the passes, are the chokepoints.
    ridges_.push_back({"Thornspine Mountains", {{N(200, 930), N(260, 905), N(330, 885), N(400, 905), N(470, 880), N(530, 900)}, scaled(700)}, peakM(430)});
    ridges_.push_back({"Graycrown Mountains", {{N(180, 610), N(240, 595), N(300, 615)}, scaled(650)}, peakM(380)});
    ridges_.push_back({"Graycrown Mountains", {{N(375, 620), N(430, 600), N(505, 615)}, scaled(650)}, peakM(400)});
    ridges_.push_back({"Ashen Hills", {{N(250, 360), N(310, 345), N(360, 365)}, scaled(450)}, peakM(170)});
    ridges_.push_back({"Ironveil Range",
                       {{N(950, 1020), N(915, 880), N(935, 760), N(900, 640), N(940, 520), N(905, 400), N(935, 270), N(900, 140), N(930, -20)}, scaled(900)},
                       peakM(460)});
    ridges_.push_back({"Frostfang Spur", {{N(910, 720), N(840, 705), N(770, 715)}, scaled(450)}, peakM(240)});
    ridges_.push_back({"Cinder Spur", {{N(905, 300), N(830, 280), N(760, 290)}, scaled(450)}, peakM(260)});
    ridges_.push_back({"Dragonback Mountains", {{N(60, 90), N(140, 60), N(220, 85), N(290, 55), N(340, 90)}, scaled(650)}, peakM(390)});
    ridges_.push_back({"Northmoor Hills", {{N(700, 940), N(790, 960)}, scaled(600)}, peakM(140)});
    ridges_.push_back({"Southdown Hills", {{N(690, 90), N(790, 70)}, scaled(400)}, peakM(120)});
    // The east is broken mountain country, not open plain.
    ridges_.push_back({"Beren Heights", {{N(640, 775), N(700, 760), N(760, 785)}, scaled(420)}, peakM(190)});
    ridges_.push_back({"Ungoeth Mountains", {{N(790, 925), N(835, 885), N(870, 850)}, scaled(480)}, peakM(330)});
    ridges_.push_back({"Kestrel Fells", {{N(735, 575), N(790, 570), N(845, 545)}, scaled(360)}, peakM(170)});
    ridges_.push_back({"Grimtor Hills", {{N(660, 300), N(700, 330)}, scaled(360)}, peakM(140)});
    ridges_.push_back({"Barrow Downs", {{N(120, 380), N(170, 360)}, scaled(320)}, peakM(90)});
    ridges_.push_back({"Witchmoor Hills", {{N(330, 120), N(380, 160)}, scaled(300)}, peakM(100)});
    // Passes: notches through the ranges (z = radius).
    passes_.push_back({N(905, 640).x, N(905, 640).y, scaled(550)});
    passes_.push_back({N(330, 885).x, N(330, 885).y, scaled(450)});
    passes_.push_back({N(220, 85).x, N(220, 85).y, scaled(420)});

    swamps_.push_back({"Mirefen", N(700, 640), scaled(650), scaled(800)});
    swamps_.push_back({"Saltmarsh", N(120, 225), scaled(400), scaled(320)});
    forests_.push_back({"Darkwood", N(170, 800), scaled(900), scaled(1200)});
    forests_.push_back({"Elderwood", N(400, 520), scaled(700), scaled(600)});
    forests_.push_back({"Thornwood", N(760, 560), scaled(500), scaled(700)});
    forests_.push_back({"Longwood", N(420, 230), scaled(380), scaled(2400)});
    forests_.push_back({"Eastwood", N(700, 200), scaled(600), scaled(500)});
    forests_.push_back({"Northwood", N(700, 820), scaled(500), scaled(400)});
    lakes_.push_back({"Mirrormere", N(200, 275), scaled(300), scaled(220)});
    lakes_.push_back({"Silverlake", N(790, 425), scaled(340), scaled(250)});
    lakes_.push_back({"Longmere", N(420, 235), scaled(110), scaled(1300)});  // the long lake in the Longwood
    // The Heartmere, where the Aldwater meets the Westrun and the Sorrow: a
    // broad lake at the rivers' own level, an isle off its eastern shore with
    // an abbey's ruins, and a narrow spit of land, one company wide, the only
    // way across on foot. It must stay last of the lakes (its surface is the
    // rivers', see below).
    lakes_.push_back({"Heartmere", N(578, 449), scaled(900), scaled(720)});
    isles_.push_back({{"Abbey Isle", N(598, 444), scaled(190), scaled(150)}, lakes_.size() - 1, m(7)});
    isles_.push_back({{"the Spit", N(633, 446), scaled(330), m(16)}, lakes_.size() - 1, r(6, 5), m(38)});
    // (Three rocks and shoals off the isle, Abbey Rock, Gull Rock and the Drowned Ledge, are gone: from the strategic view they were
    // debris, and the pockets of water between them and the isle were puddles smaller than a company.)

    crossings_.push_back({Crossing::Kind::Ford, "Oakhaven Ford", N(582, 680)});
    crossings_.push_back({Crossing::Kind::Ford, "Westrun Ford", N(300, 440)});
    crossings_.push_back({Crossing::Kind::Ford, "Sorrow Ford", N(560, 220)});
    crossings_.push_back({Crossing::Kind::Ford, "Emberflow Ford", N(730, 372)});
    crossings_.push_back({Crossing::Kind::Ford, "Greymere Ford", N(420, 735)});
    crossings_.push_back({Crossing::Kind::Bridge, "Kingsbridge", N(576, 520)});
    crossings_.push_back({Crossing::Kind::Bridge, "Old Bridge", N(160, 462)});
    crossings_.push_back({Crossing::Kind::Bridge, "Southbridge", N(566, 140)});
    crossings_.push_back({Crossing::Kind::Bridge, "Greymere Bridge", N(210, 705)});
    // Footbridges: narrow timber spans away from the roads, a way over for
    // infantry that no cart or column can use quickly. (Heron Bridge is one of the fair ground's two, set square on the straightened river with its twin: meanderRivers.)
    crossings_.push_back({Crossing::Kind::Footbridge, "Heron Bridge", N(583, 702)});
    crossings_.push_back({Crossing::Kind::Footbridge, "Millrace Footbridge", N(568, 300)});
    crossings_.push_back({Crossing::Kind::Footbridge, "Hangman's Span", N(240, 451)});

    // Roads join the realms through the crossings and passes (and keep off
    // the lakes' wandering shores: half a conquest cell clear).
    const Fixed roadHalf = m(3);
    roads_.push_back({{N(80, 560), N(200, 555), N(330, 540), N(450, 530), N(576, 520), N(680, 515), N(790, 540), N(860, 600), N(905, 640), N(1000, 650)}, roadHalf});
    roads_.push_back({{N(300, 760), N(360, 750), N(420, 735), N(500, 700), N(582, 680), N(700, 690), N(760, 690)}, roadHalf});
    roads_.push_back({{N(330, 1000), N(330, 885), N(330, 800), N(250, 760), N(210, 705), N(230, 620), N(300, 560), N(330, 540), N(300, 440),
                       N(320, 330), N(265, 300), N(160, 180), N(220, 85), N(230, 0)}, roadHalf});
    roads_.push_back({{N(680, 515), N(660, 420), N(730, 372), N(700, 250), N(566, 140), N(450, 120), N(330, 90)}, roadHalf});
    roads_.push_back({{N(450, 240), N(560, 220), N(685, 231)}, roadHalf});
    roads_.push_back({{N(300, 440), N(230, 455), N(160, 462), N(100, 470)}, roadHalf});

    labels_ = {{"WESTMARCH", N(250, 790), 0}, {"VALDOR", N(260, 200), 0}, {"EASTREACH", N(790, 530), 0},
               {"Sunderwave Sea", N(40, 600), 2}, {"Isle of the Seer", N(70, 935), 2}, {"River Aldwater", N(600, 780), 2},
               {"Thornspine Mts", N(380, 930), 1}, {"Graycrown Mts", N(330, 645), 1}, {"Ironveil Range", N(940, 830), 1},
               {"Dragonback Mts", N(200, 30), 1}, {"Ashen Hills", N(300, 330), 1}, {"Frostfang Spur", N(840, 740), 1},
               {"Cinder Spur", N(830, 255), 1}, {"Darkwood", N(170, 840), 3}, {"Longwood", N(450, 300), 3},
               {"Mirefen", N(700, 640), 3}, {"Oakhaven Ford", N(582, 680), 4}, {"Kingsbridge", N(576, 520), 4},
               {"Ungoeth Mts", N(830, 930), 1}, {"Beren Heights", N(700, 795), 1}, {"Kestrel Fells", N(790, 600), 1},
               {"Longmere", N(445, 235), 2}};

    shapeRoads();
    // The sea took the old shores: rivers end a little way out to sea (so
    // they meet the water), and roads stop where they come down to it.
    {
        const auto land = [&](const Vec3& p) { return landDistance(p.x, p.y) > Fixed::zero(); };
        const auto coast = [&](Vec3 in, Vec3 out) {  // in on land, out at sea
            for (int k = 0; k < 24; ++k) {
                const Vec3 mid = (in + out) * r(1, 2);
                (land(mid) ? in : out) = mid;
            }
            return out;
        };
        const auto ashore = [&](std::vector<Vec3>& p, bool mouth) {  // trims the sea off the end
            for (size_t i = 1; i < p.size(); ++i) {
                if (land(p[i]) || !land(p[i - 1])) continue;
                Vec3 c = coast(p[i - 1], p[i]);
                if (mouth) {
                    const Vec3 d = (p[i] - p[i - 1]).flat();
                    c = c + d / d.length() * m(80);
                }
                p.resize(i);
                p.push_back(c);
                return;
            }
        };
        for (River& rv : rivers_) {
            // A spring the sea took rises again just inside the coast.
            std::reverse(rv.points.begin(), rv.points.end());
            ashore(rv.points, false);
            std::reverse(rv.points.begin(), rv.points.end());
            if (!rv.points.empty() && !land(rv.points.front()) && rv.points.size() > 1) {
                const Vec3 d = (rv.points[1] - rv.points[0]).flat();
                rv.points.front() = rv.points.front() + d / d.length() * scaled(180);
            }
            ashore(rv.points, true);
        }
        for (Polyline& rd : roads_) {
            // Points and widths trimmed together (the coast point takes its neighbour's width).
            std::vector<Vec3> withW(rd.points.size());
            for (size_t i = 0; i < rd.points.size(); ++i) withW[i] = {rd.points[i].x, rd.points[i].y, rd.widths[i]};
            ashore(withW, false);
            std::reverse(withW.begin(), withW.end());
            ashore(withW, false);
            std::reverse(withW.begin(), withW.end());
            rd.points.clear();
            rd.widths.clear();
            for (const Vec3& p : withW) {
                rd.points.push_back({p.x, p.y, Fixed::zero()});
                rd.widths.push_back(p.z > Fixed::zero() ? p.z : rd.halfWidth);
            }
        }
    }
    bucketRoads();
    if (relief == Relief::Baked) loadBakedRelief();
    planLakeBays();
    computeRiverSurfaces();
    for (const Area& lake : lakes_) {
        Fixed mountain;
        lakeSurfaces_.push_back(reliefHeight(lake.centre.x, lake.centre.y, mountain) - m(3));
    }
    // The Heartmere lies at the level of the rivers that meet in it.
    lakeSurfaces_.back() = rivers_.front().points.back().z;
    keepRoadsDry();
    placeBridges();
    planSetPieces();
    placeCities();
    routeApproaches();
    planCastles();
    layApproaches();
    planOutworks();
    placeSites();
    // Then the battle-scale relief and the landmarks, clear of all of them.
    dress();
    // Last, level the ground each ruin stands on (its platform is a building
    // that sits flat, not a slope; carve).
    for (const Site& s : sites_)
        if (s.kind == Site::Kind::Ruin) ruinPads_.push_back(s.pos);
}

void Continent::bucketRoads() {
    // Roads by bucket, so sampling looks only at the segments near a point.
    bucketNx_ = static_cast<int32_t>(kWidth / kStreamBucket) + 1;
    bucketNy_ = static_cast<int32_t>(kHeight / kStreamBucket) + 1;
    roadBuckets_.assign(static_cast<size_t>(bucketNx_) * bucketNy_, {});
    const Fixed reach = m(66);
    for (uint32_t ri = 0; ri < roads_.size(); ++ri) {
        const Polyline& road = roads_[ri];
        for (uint32_t si = 0; si + 1 < road.points.size(); ++si) {
            const Vec3 &a = road.points[si], &b = road.points[si + 1];
            const int64_t x0 = std::max<int64_t>(0, ((min(a.x, b.x) - reach) / kStreamBucket).floorToInt());
            const int64_t x1 = std::min<int64_t>(bucketNx_ - 1, ((max(a.x, b.x) + reach) / kStreamBucket).floorToInt());
            const int64_t y0 = std::max<int64_t>(0, ((min(a.y, b.y) - reach) / kStreamBucket).floorToInt());
            const int64_t y1 = std::min<int64_t>(bucketNy_ - 1, ((max(a.y, b.y) + reach) / kStreamBucket).floorToInt());
            for (int64_t by = y0; by <= y1; ++by)
                for (int64_t bx = x0; bx <= x1; ++bx) roadBuckets_[static_cast<size_t>(by * bucketNx_ + bx)].push_back({ri, si});
        }
    }
}

void Continent::planCastles() {
    const uint64_t sc = noise::nextSeed(seed_ ^ 0xCA571E);
    for (size_t ci = 0; ci < cities_.size(); ++ci) {
        City& city = cities_[ci];
        Castle& k = city.castle;
        const auto roll = [&](int64_t n) { return noise::lattice(sc, static_cast<int64_t>(ci), n); };
        const Vec3 c = city.pos;
        // The gate faces the nearest road.
        Vec3 toward{Fixed::zero(), -Fixed::one(), Fixed::zero()};
        // (The way its road goes, once it has left the walls; else the nearest road's.)
        const std::vector<Vec3>& way = approach_[ci];
        size_t leaves = 0;
        while (leaves < way.size() && (way[leaves] - c).flat().length() < city.radius + m(8)) ++leaves;
        if (leaves < way.size()) {
            toward = unitFlat(way[leaves] - c);
        } else {
            Fixed best = m(100000);
            for (const Polyline& road : roads_) {
                size_t seg = 0;
                Fixed t;
                const Fixed d = polylineDist(road.points, c.x, c.y, m(3000), seg, t);
                if (d >= best || d < m(1)) continue;
                best = d;
                const Vec3 p = road.points[seg] + (road.points[seg + 1] - road.points[seg]) * t;
                toward = unitFlat(p - c);
            }
        }
        const Vec3 side{-toward.y, toward.x, Fixed::zero()};
        const Fixed R = city.radius * 4 / 5;
        if (!city.walled) {
            // A village: a tower house at the back of a green, the lane from the road running up to the green, and
            // the houses in a loose ring about it. No ring, tower, gate or ramp: it is taken on its green.
            const auto world = [&](const Vec3& l) { return Vec3{c.x + side.x * l.x + toward.x * l.y, c.y + side.y * l.x + toward.y * l.y, c.z}; };
            k.shape = 0;
            k.keepAxis = toward;
            k.keepHalf = m(3) + roll(4);
            k.keepHeight = m(9) + roll(5) * 4;
            k.keep = world({(roll(6) - r(1, 2)) * R * r(1, 2), -R * r(11, 20), Fixed::zero()});
            k.courtyard = c;
            k.courtyardRadius = R * r(2, 5);
            const int n = 7 + static_cast<int>((roll(2) * 4).floorToInt());
            for (int i = 0; i < n; ++i) {
                const Fixed a = Fixed::fromRatio(i, n) * 6283 / 1000 + roll(100 + i) * r(1, 2);
                const Fixed rr = R * (r(13, 20) + roll(200 + i) * r(3, 10));
                const Vec3 l{cos(a) * rr, sin(a) * rr, Fixed::zero()};
                if (abs(l.x) < m(5) && l.y > Fixed::zero()) continue;  // the lane in
                const Vec3 p = world(l);
                if ((p - k.keep).flat().length() < k.keepHalf * 3 / 2 + m(6)) continue;
                const bool turned = roll(3000 + i) < r(1, 2);
                const Fixed hx = m(2) + roll(4000 + i) * 2, hy = Fixed::fromRatio(17, 10) + roll(5000 + i) * Fixed::fromRatio(13, 10);
                bool clear = true;
                for (const Castle::House& o : k.houses) clear = clear && (o.pos - p).flat().length() > m(8);
                if (clear) k.houses.push_back({p, turned ? hy : hx, turned ? hx : hy, m(3) + roll(6000 + i) * 2});
            }
            continue;
        }
        k.shape = city.capital ? 2 : static_cast<uint8_t>((roll(1) * 4).floorToInt());
        // Corners in the frame (side, toward), then into the world.
        std::vector<Vec3> local;
        switch (k.shape) {
            case 0: {  // square
                for (int i = 0; i < 4; ++i) {
                    const Fixed sx = (i == 0 || i == 3) ? -R : R, sy = i < 2 ? R : -R;
                    local.push_back({sx * r(17, 20), sy * r(17, 20), Fixed::zero()});
                }
                break;
            }
            case 1: {  // long: a rectangle stretched along the road
                for (int i = 0; i < 4; ++i) {
                    const Fixed sx = (i == 0 || i == 3) ? -R * r(3, 5) : R * r(3, 5), sy = i < 2 ? R * r(23, 20) : -R * r(23, 20);
                    local.push_back({sx, sy, Fixed::zero()});
                }
                break;
            }
            case 2: {  // polygon, its corners pushed in and out: 8 sides for a capital,
                       // 5 or 6 for a town (any more and its walls are too short for a ramp)
                const int n = city.capital ? 8 : 5 + static_cast<int>((roll(2) * 2).floorToInt());
                for (int i = 0; i < n; ++i) {
                    // Rotate so an edge, not a corner, faces the gate.
                    const Fixed a = Fixed::fromRatio(2 * i + 1, 2 * n) * 6283 / 1000 + Fixed::fromRatio(1571, 1000);
                    const Fixed rr = R * (r(17, 20) + roll(10 + i) * r(1, 4));
                    local.push_back({cos(a) * rr, sin(a) * rr, Fixed::zero()});
                }
                break;
            }
            default: {  // shield: flat front with the gate, pointed back
                local = {{-R, R * r(3, 5), Fixed::zero()}, {R, R * r(3, 5), Fixed::zero()}, {R * r(4, 5), -R * r(1, 2), Fixed::zero()},
                         {Fixed::zero(), -R * r(6, 5), Fixed::zero()}, {-R * r(4, 5), -R * r(1, 2), Fixed::zero()}};
                break;
            }
        }
        const auto world = [&](const Vec3& l) { return Vec3{c.x + side.x * l.x + toward.x * l.y, c.y + side.y * l.x + toward.y * l.y, c.z}; };
        // Thick enough that two men pass on the walk behind the parapet.
        const Fixed wallH = city.capital ? m(11) : m(8) + roll(3) * 3, thick = city.capital ? r(9, 2) : m(4);
        Castle::Ring outer;
        outer.height = wallH;
        outer.thick = thick;
        outer.gateWidth = m(8);
        for (const Vec3& l : local) outer.corners.push_back(world(l));
        // The gate goes in the edge whose middle faces the road best.
        Fixed bestDot = -m(10);
        for (size_t i = 0; i < outer.corners.size(); ++i) {
            const Vec3 mid = (outer.corners[i] + outer.corners[(i + 1) % outer.corners.size()]) * r(1, 2);
            const Fixed dot = unitFlat(mid - c).dot(toward);
            if (dot > bestDot) {
                bestDot = dot;
                outer.gateEdge = i;
            }
        }
        // A capital and a long town have a second gate, a quarter of the way round the wall (the side wall: the inner bailey leaves a
        // capital's back wall no room for a courtyard behind a gate). The road runs to the first; the garrison keeps both, and an
        // attacker chooses between them (World::keepDoors, World::routeToGate).
        if ((city.capital || k.shape == 1) && outer.corners.size() % 4 == 0) outer.gateEdge2 = (outer.gateEdge + outer.corners.size() / 4) % outer.corners.size();
        k.rings.push_back(outer);
        if (city.capital) {
            // An inner bailey: higher walls round the keep, square, so each
            // wall is long enough to take a ramp up to its walk.
            Castle::Ring inner;
            inner.height = wallH * 6 / 5;
            inner.thick = thick;
            inner.gateWidth = m(6);
            for (int i = 0; i < 4; ++i) {
                const Fixed a = Fixed::fromRatio(2 * i + 1, 8) * 6283 / 1000 + Fixed::fromRatio(1571, 1000);
                inner.corners.push_back(world({cos(a) * R / 2, sin(a) * R / 2 - R * r(1, 5), Fixed::zero()}));
            }
            inner.gateEdge = 0;
            Fixed bd = -m(10);
            for (size_t i = 0; i < inner.corners.size(); ++i) {
                const Vec3 mid = (inner.corners[i] + inner.corners[(i + 1) % inner.corners.size()]) * r(1, 2);
                const Fixed dot = unitFlat(mid - c).dot(toward);
                if (dot > bd) {
                    bd = dot;
                    inner.gateEdge = i;
                }
            }
            k.rings.push_back(inner);
        }
        // A pair of towers flanking each gate, and towers at the corners where
        // the wall turns sharply and at about every kTowerSpacing metres of wall
        // between (no more than that: a tower to every corner of a ring of
        // short walls crowds it; and none standing against a gate tower).
        for (Castle::Ring& ring : k.rings) {
            const size_t n = ring.corners.size();
            std::vector<Vec3> gateTower;
            for (const size_t edge : {ring.gateEdge, ring.gateEdge2}) {
                if (edge == Castle::Ring::kNoEdge) continue;
                const Vec3 ea = ring.corners[edge], eb = ring.corners[(edge + 1) % n];
                const Vec3 emid = (ea + eb) * r(1, 2), ealong = unitFlat(eb - ea);
                for (int s = -1; s <= 1; s += 2) gateTower.push_back(emid + ealong * (ring.gateTowerAt() * s));
            }
            // Walking round from the gate's far side: the wall since the last tower.
            ring.towered.assign(n, 0);
            Fixed run = (ring.corners[(ring.gateEdge + 1) % n] - gateTower[1]).flat().length();
            for (size_t step = 1; step <= n; ++step) {
                const size_t i = (ring.gateEdge + step) % n;
                const Vec3 prev = ring.corners[(i + n - 1) % n], next = ring.corners[(i + 1) % n];
                const bool sharp = unitFlat(ring.corners[i] - prev).dot(unitFlat(next - ring.corners[i])) < Castle::kSharpCorner;
                bool clear = true, apart = true;
                for (const Vec3& g : gateTower) {
                    const Fixed d = (ring.corners[i] - g).flat().length();
                    clear = clear && d > ring.thick * 3 + m(8);
                    apart = apart && d > ring.thick * 27 / 10 + m(3);
                }
                const Fixed onward = (next - ring.corners[i]).flat().length();
                if (apart && (sharp || (clear && run >= m(Castle::kTowerSpacing)))) {
                    ring.towered[i] = 1;
                    run = Fixed::zero();
                }
                run += onward;
            }
            for (size_t i = 0; i < n; ++i)
                if (ring.towered[i]) k.towers.push_back({ring.corners[i], ring.thick * 3 / 2, ring.height * 4 / 3, roll(40 + static_cast<int64_t>(i)) < r(2, 5)});
            for (const Vec3& g : gateTower) k.towers.push_back({g, ring.thick * 6 / 5, ring.height * 5 / 4, false});
        }
        // The keep stands back from the gate; the courtyard lies between.
        k.keepAxis = toward;
        k.keepHalf = city.capital ? m(10) : m(5) + roll(4) * 2;
        k.keepHeight = city.capital ? m(28) : m(15) + roll(5) * 6;
        // (A capital's in the middle of its inner bailey.)
        k.keep = city.capital ? world({Fixed::zero(), -R * r(1, 5), Fixed::zero()}) : world({(roll(6) - r(1, 2)) * R * r(2, 5), -R * r(2, 5), Fixed::zero()});
        // (A capital's inner bailey reaches to 0.19 R from the middle, so its courtyard, where the men muster and the
        // militia stand, lies beyond it: between the bailey's wall and the outer wall, which is at 0.78 R or more.)
        k.courtyard = world({Fixed::zero(), R * (city.capital ? r(9, 20) : r(3, 10)), Fixed::zero()});
        k.courtyardRadius = R * (city.capital ? r(1, 4) : r(7, 20));
        // Ramps up the inner faces: three on the outer ring (either side of
        // the gate and the back wall, or the next ones round where the inner
        // bailey is in the way) and one inside the inner bailey. Each starts on
        // the ground and climbs along the wall, 1 in 2.5 (as steep as 1 in 2
        // where the wall is short), to a level landing at the walk.
        for (size_t ri = 0; ri < k.rings.size(); ++ri) {
            const Castle::Ring& ring = k.rings[ri];
            const size_t n = ring.corners.size();
            const Fixed climb = ring.walk();
            const size_t g = ring.gateEdge, back = (g + n / 2) % n;
            const std::vector<size_t> edges = ri == 0 ? std::vector<size_t>{(g + n - 1) % n, (g + 1) % n, back, (back + 1) % n, (back + n - 1) % n}
                                                      : std::vector<size_t>{back, (back + 1) % n, (back + n - 1) % n};
            size_t placed = 0;
            for (size_t e : edges) {
                if (placed == (ri == 0 ? 3u : 1u)) break;
                if (ring.gateOn(e)) continue;
                const Vec3 a = ring.corners[e], b = ring.corners[(e + 1) % n];
                const Vec3 along = unitFlat(b - a);
                Vec3 in{-along.y, along.x, Fixed::zero()};
                if (in.dot(ring.centre() - a) < Fixed::zero()) in = -in;
                const Fixed len = (b - a).flat().length();
                // Clear of the corner towers' galleries at both ends, where
                // there is room; on a short wall the foot goes in under the
                // first one (high overhead), but the landing stays clear of
                // the last by a stretch of the walk to step onto, and of the
                // foot of the tower.
                const Fixed gallery = ring.thick * 3 / 2 + Castle::kGalleryWidth + r(5, 2);
                const Fixed room = len - gallery * 2 - Castle::kRampLanding;
                const Fixed run = min(climb * 5 / 2, max(climb * 2, room));
                const Fixed from = min(len / 2 - (run + Castle::kRampLanding) / 2, len - gallery - run - Castle::kRampLanding);
                if (from < ring.thick * 3 / 2 + m(1)) continue;
                const Vec3 start = a + along * from + in * (ring.thick / 2 + Castle::kRampHalfWidth);
                Castle::Ramp rp{start, start + along * run, Castle::kRampHalfWidth, ri};
                rp.head.z = c.z + climb;
                // Not against another ring's walls or towers (room to walk round it).
                bool clear = true;
                for (size_t oi = 0; oi < k.rings.size() && clear; ++oi) {
                    if (oi == ri) continue;
                    const Castle::Ring& other = k.rings[oi];
                    const Fixed keepOff = other.thick * 3 / 2 + Castle::kRampHalfWidth + m(3);
                    for (int64_t q = 0; q <= 8 && clear; ++q) {
                        const Vec3 p = start + along * ((run + Castle::kRampLanding) * q / 8);
                        for (size_t j = 0; j < other.corners.size() && clear; ++j) {
                            Fixed t;
                            clear = sqrt(segDistSq(p.x, p.y, other.corners[j], other.corners[(j + 1) % other.corners.size()], t)) > keepOff;
                        }
                    }
                }
                if (!clear) continue;
                k.ramps.push_back(rp);
                ++placed;
            }
        }
        // Houses in rows about 11 m apart (none nearer another than 8 m, the
        // longest a house is), clear of the walls and their ramps, the keep,
        // the courtyard and the street to the gate.
        const int rows = city.capital ? 12 : 8;
        const Fixed step = R * 2 / rows;
        for (int iy = 0; iy < rows; ++iy) {
            for (int ix = 0; ix < rows; ++ix) {
                const Fixed lx = -R + step * ix + step / 2 + (roll(1000 + iy * 32 + ix) - r(1, 2)) * step / 4;
                const Fixed ly = -R + step * iy + step / 2 + (roll(2000 + iy * 32 + ix) - r(1, 2)) * step / 4;
                if (abs(lx) < m(6)) continue;  // the high street
                const Vec3 p = world({lx, ly, Fixed::zero()});
                if ((p - k.courtyard).flat().length() < k.courtyardRadius + m(4)) continue;
                if ((p - k.keep).flat().length() < k.keepHalf * 3 / 2 + m(6)) continue;
                // Inside the outer ring with room to spare from its walls.
                bool inside = true;
                const Castle::Ring& ring = k.rings.front();
                for (size_t i = 0; i < ring.corners.size() && inside; ++i) {
                    const Vec3 a = ring.corners[i], b = ring.corners[(i + 1) % ring.corners.size()];
                    const Vec3 e = unitFlat(b - a);
                    Vec3 in{-e.y, e.x, Fixed::zero()};
                    if (in.dot(c - a) < Fixed::zero()) in = -in;
                    inside = (p - a).flat().dot(in) > ring.thick + m(6);
                }
                if (!inside) continue;
                if (k.rings.size() > 1) {
                    // Not across the inner bailey's walls either.
                    const Castle::Ring& in2 = k.rings[1];
                    Vec3 mid{};
                    for (const Vec3& q : in2.corners) mid += q;
                    mid = mid / Fixed::fromInt(static_cast<int64_t>(in2.corners.size()));
                    if ((p - mid).flat().length() < R * r(13, 20)) continue;
                }
                const bool turned = roll(3000 + iy * 32 + ix) < r(1, 2);
                const Fixed hx = m(2) + roll(4000 + iy * 32 + ix) * 2, hy = Fixed::fromRatio(17, 10) + roll(5000 + iy * 32 + ix) * Fixed::fromRatio(13, 10);
                const Fixed halfX = turned ? hy : hx, halfY = turned ? hx : hy;
                // Clear of the galleries round the towers (the walk goes round them).
                bool clear = true;
                for (const Castle::Tower& t : k.towers) {
                    const Fixed dx = max(abs(p.x - t.pos.x) - halfX, Fixed::zero()), dy = max(abs(p.y - t.pos.y) - halfY, Fixed::zero());
                    clear = clear && dx * dx + dy * dy > (t.radius + Castle::kGalleryWidth + r(1, 2)) * (t.radius + Castle::kGalleryWidth + r(1, 2));
                }
                if (!clear) continue;
                k.houses.push_back({p, halfX, halfY, m(3) + roll(6000 + iy * 32 + ix) * 3});
            }
        }
        unsealCastle(k);
    }
}

void Continent::placeBridges(size_t firstRoad, size_t firstCrossing) {
    // Where roads cross creeks: small stone bridges, one per crossing.
    for (size_t roadIndex = firstRoad; roadIndex < roads_.size(); ++roadIndex) {
        const Polyline& road = roads_[roadIndex];
        for (size_t i = 0; i + 1 < road.points.size(); ++i) {
            const Vec3 a = road.points[i], b = road.points[i + 1];
            const Fixed minX = min(a.x, b.x), maxX = max(a.x, b.x), minY = min(a.y, b.y), maxY = max(a.y, b.y);
            for (const River& st : streams_) {
                for (size_t bi = 0; bi < st.boxes.size(); ++bi) {
                    const River::Box& box = st.boxes[bi];
                    if (box.maxX < minX || box.minX > maxX || box.maxY < minY || box.minY > maxY) continue;
                    const size_t end = std::min(st.points.size() - 1, (bi + 1) * River::kSpan);
                    for (size_t k = bi * River::kSpan; k < end; ++k) {
                        const Vec3 p = st.points[k], q = st.points[k + 1];
                        // Segment intersection, in road (t) and stream (u) parameters.
                        const Fixed rx = b.x - a.x, ry = b.y - a.y, sx = q.x - p.x, sy = q.y - p.y;
                        const Fixed den = rx * sy - ry * sx;
                        if (abs(den) < r(1, 100)) continue;
                        const Fixed t = ((p.x - a.x) * sy - (p.y - a.y) * sx) / den;
                        const Fixed u = ((p.x - a.x) * ry - (p.y - a.y) * rx) / den;
                        if (t < Fixed::zero() || t > Fixed::one() || u < Fixed::zero() || u > Fixed::one()) continue;
                        Crossing cr{Crossing::Kind::Bridge, "", {a.x + rx * t, a.y + ry * t, Fixed::zero()}};
                        cr.halfWidth = m(5) / 2;
                        cr.halfSpan = st.widths[k] + m(9);
                        crossings_.push_back(cr);
                    }
                }
            }
        }
    }
    for (size_t crossingIndex = firstCrossing; crossingIndex < crossings_.size(); ++crossingIndex) {
        Crossing& cr = crossings_[crossingIndex];
        if (!cr.bridged()) continue;
        const bool foot = cr.kind == Crossing::Kind::Footbridge;
        // Along the road it carries, or straight across the river it spans.
        size_t seg = 0;
        Fixed t, best = m(1000000);
        for (const Polyline& road : roads_) {
            const Fixed d = polylineDist(road.points, cr.pos.x, cr.pos.y, m(30), seg, t);
            if (!foot && d < best) {
                best = d;
                cr.dir = unitFlat((road.points[seg + 1] - road.points[seg]).flat());
            }
        }
        if (foot || best > m(29)) {
            Fixed nearest = m(400);
            const Vec3 wanted = cr.pos;
            for (const River& rv : rivers_) {
                const Fixed d = riverDist(rv, wanted.x, wanted.y, m(400), seg, t);
                if (d >= nearest) continue;
                nearest = d;
                const Vec3 along = unitFlat((rv.points[seg + 1] - rv.points[seg]).flat());
                cr.pos = rv.points[seg] + (rv.points[seg + 1] - rv.points[seg]) * t;
                cr.dir = {-along.y, along.x, Fixed::zero()};
            }
        }
        spanCrossing(cr);
    }
}

void Continent::spanCrossing(Crossing& cr) {
    const bool foot = cr.kind == Crossing::Kind::Footbridge;
    cr.pos.z = Fixed::zero();
    if (cr.halfWidth == Fixed::zero()) cr.halfWidth = foot ? r(9, 10) : m(4);
    // Span the water to dry banks on both sides: along the axis, metre by metre, to the last wet sample before five dry
    // ones in a row, and 4 m on to land. The deck is centred on that span, wherever the road met the water.
    Fixed surface = -m(1000);
    Fixed reach[2] = {m(6), m(6)};
    bool tooWide = false;
    constexpr int64_t kMaxReach = 100;  // (a bridge reaches 100 m a side at most)
    for (int side = 0; side < 2; ++side) {
        const Vec3 d = side ? -cr.dir : cr.dir;
        int64_t dry = 0, lastWet = 0;
        for (int64_t k = 0; k <= kMaxReach && dry < 5; ++k) {
            const Vec3 p = cr.pos + d * m(k);
            Fixed sf;
            const Sample smp = sample(p.x, p.y);
            // Water, or ground a hand's breadth above it (the battle's finer land puts the shore a metre either way): not yet a bank.
            const bool low = surface > -m(999) && smp.height < surface + r(3, 5);
            if (waterSurfaceOf(smp, sf) || low) {
                if (waterSurfaceOf(smp, sf)) surface = max(surface, sf);
                lastWet = k;
                dry = 0;
            } else {
                ++dry;
            }
        }
        reach[side] = m(std::max<int64_t>(6, lastWet + 10));  // (10 m on to land: the ramp starts well inland of any shore)
        if (dry < 5) tooWide = true;  // (still water at kMaxReach: no bank to stand a bridge on)
    }
    if (tooWide) {
        // Water that wide (an estuary, a lake the road crosses on its causeway) is waded where the road runs, not bridged: a ford.
        cr.kind = Crossing::Kind::Ford;
        cr.halfSpan = cr.halfWidth = cr.deck = cr.rampA = cr.rampB = cr.endA = cr.endB = Fixed::zero();
        return;
    }
    cr.pos = cr.pos + cr.dir * ((reach[0] - reach[1]) / 2);  // (reach[0] is the way ahead: dir)
    cr.pos.z = Fixed::zero();
    cr.halfSpan = (reach[0] + reach[1]) / 2;
    // Level over the water, clear of it, and never below either bank; a ramp each end down to the ground it stands on.
    const Fixed gA = heightAt(cr.pos.x - cr.dir.x * cr.halfSpan, cr.pos.y - cr.dir.y * cr.halfSpan);
    const Fixed gB = heightAt(cr.pos.x + cr.dir.x * cr.halfSpan, cr.pos.y + cr.dir.y * cr.halfSpan);
    cr.deck = surface < -m(999) ? max(max(gA, gB), heightAt(cr.pos.x, cr.pos.y) + Fixed::one()) : max(surface + (foot ? r(3, 2) : m(3)), max(gA, gB));
    for (int side = 0; side < 2; ++side) {
        const Vec3 d = side ? cr.dir : -cr.dir;  // side 0 is behind (-dir), 1 ahead
        Fixed length;
        for (int it = 0; it < 5; ++it) {
            const Vec3 outer = cr.pos + d * (cr.halfSpan + length);
            const Fixed need = cr.deck - heightAt(outer.x, outer.y);
            length = need > r(1, 4) ? min(m(70), need * 100 / Crossing::kRampGradePct) : Fixed::zero();
        }
        const Vec3 outer = cr.pos + d * (cr.halfSpan + length);
        (side ? cr.rampB : cr.rampA) = length;
        (side ? cr.endB : cr.endA) = min(cr.deck, heightAt(outer.x, outer.y));
    }
}

Fixed Continent::landDistance(Fixed x, Fixed y) const {
    Fixed sea = m(100000), island = -m(100000);
    for (const SeaShape& s : sea_) {
        Fixed t;
        Fixed px = x, py = y;
        if (s.land) {
            // An isle is no capsule: its outline is warped at two scales, into lobes, bays and a point or two.
            const int64_t lobes = std::max<int64_t>(20, s.radius.floorToInt() * 2), bays = std::max<int64_t>(10, s.radius.floorToInt() * 2 / 3);
            const uint64_t sw = noise::nextSeed(seed_ ^ 0x15E4);
            px = x + ((noise::fbm(sw, x, y, lobes) - r(1, 2)) * r(8, 5) + (noise::fbm(sw ^ 0x9E37, x, y, bays) - r(1, 2)) * r(3, 5)) * s.radius * r(8, 5);
            py = y + ((noise::fbm(noise::nextSeed(sw), x, y, lobes) - r(1, 2)) * r(8, 5) + (noise::fbm(noise::nextSeed(sw) ^ 0x9E37, x, y, bays) - r(1, 2)) * r(3, 5)) * s.radius * r(8, 5);
        }
        const Fixed d = sqrt(segDistSq(px, py, s.a, s.b, t)) - s.radius;
        if (s.land) island = max(island, -d);
        else sea = min(sea, d);
    }
    const uint64_t s1 = noise::nextSeed(seed_ ^ 0xC0A57), s2 = noise::nextSeed(s1);
    // The open sea all round: Illyria is an island. Its coast runs a third of
    // a kilometre to 1.4 km inside the map's edge, its corners worn round, with bays
    // and headlands at every scale.
    {
        const Fixed hx = m(kWidth / 2), hy = m(kHeight / 2), round = scaled(3200);
        const Fixed qx = abs(x - hx) - (hx - round), qy = abs(y - hy) - (hy - round);
        const Fixed ox = max(qx, Fixed::zero()), oy = max(qy, Fixed::zero());
        const Fixed inside = round - sqrt(ox * ox + oy * oy) - min(max(qx, qy), Fixed::zero());  // metres in from the worn edge
        const uint64_t s3 = noise::nextSeed(s2 ^ 0x15A1D), s4 = noise::nextSeed(s3), s5 = noise::nextSeed(s4);
        const uint64_t s6 = noise::nextSeed(s5);
        Fixed margin = scaled(150) + noise::fbm(s6, x, y, scaledI(7000)) * scaledI(2600) + noise::fbm(s3, x, y, scaledI(2600)) * scaledI(900) +
                       (noise::fbm(s4, x, y, scaledI(1100)) - r(1, 2)) * scaledI(600) + (noise::fbm(s5, x, y, scaledI(340)) - r(1, 2)) * scaledI(220);
        // The mountains run out to the sea as headlands rather than drown.
        for (const Ridge& rg : ridges_) {
            Fixed t;
            for (size_t i = 0; i + 1 < rg.line.points.size(); ++i) {
                const Fixed d = sqrt(segDistSq(x, y, rg.line.points[i], rg.line.points[i + 1], t));
                if (d < scaled(1500)) margin = margin - (scaled(1500) - d) * r(3, 4);
            }
        }
        sea = min(sea, inside - margin);
    }
    const Fixed wobble = (noise::fbm(s1, x, y, scaledI(2400)) - r(1, 2)) * scaledI(900) + (noise::fbm(s2, x, y, scaledI(500)) - r(1, 2)) * scaledI(200);
    return max(sea + wobble, island + wobble / 2);
}

Fixed Continent::massifMask(Fixed x, Fixed y, Fixed& peak) const {
    const uint64_t sBase = noise::nextSeed(seed_ ^ 0xBA5E), sSmall = noise::nextSeed(sBase), sRidge = noise::nextSeed(sSmall);
    Fixed massif;
    peak = Fixed::zero();
    for (const Ridge& rg : ridges_) {
        size_t seg = 0;
        Fixed t;
        const Fixed reach = rg.line.halfWidth * r(11, 5);
        const Fixed d = polylineDist(rg.line.points, x, y, reach, seg, t);
        if (d >= reach) continue;
        const Fixed ragged = d + (noise::fbm(sRidge ^ 0x7A6, x, y, scaledI(700)) - r(1, 2)) * rg.line.halfWidth;
        const Fixed shape = Fixed::one() - noise::smoothstep(Fixed::zero(), reach, max(Fixed::zero(), ragged));
        if (shape * rg.peak > massif * max(peak, Fixed::one())) {
            massif = shape;
            peak = rg.peak;
        }
    }
    return massif;
}

Fixed Continent::reliefHeight(Fixed x, Fixed y, Fixed& mountain) const {
    const Fixed z = baseHeight(x, y, mountain);
    if (!baked_) return z;
    // What the rain did to the design, between the bake's 32 m samples
    // (Catmull-Rom, so no creases run along the grid).
    const Fixed fx = clamp(x / reliefCell_, Fixed::one(), Fixed::fromInt(reliefNx_ - 3));
    const Fixed fy = clamp(y / reliefCell_, Fixed::one(), Fixed::fromInt(reliefNy_ - 3));
    const int64_t ix = fx.floorToInt(), iy = fy.floorToInt();
    const auto weights = [](Fixed t, Fixed w[4]) {
        const Fixed t2 = t * t, t3 = t2 * t;
        w[0] = (-t + t2 * 2 - t3) / 2;
        w[1] = (Fixed::fromInt(2) - t2 * 5 + t3 * 3) / 2;
        w[2] = (t + t2 * 4 - t3 * 3) / 2;
        w[3] = (t3 - t2) / 2;
    };
    Fixed wx[4], wy[4];
    weights(fx - Fixed::fromInt(ix), wx);
    weights(fy - Fixed::fromInt(iy), wy);
    int64_t sum = 0;  // dm, scaled by both weights' raw units
    for (int j = 0; j < 4; ++j) {
        const int16_t* row = &reliefDelta_[static_cast<size_t>((iy - 1 + j) * reliefNx_ + ix - 1)];
        int64_t line = 0;
        for (int i = 0; i < 4; ++i) line += static_cast<int64_t>(row[i]) * wx[i].raw;
        sum += line * wy[j].raw;
    }
    return z + Fixed::fromRaw((sum >> 16) / 10);
}

Fixed Continent::baseHeight(Fixed x, Fixed y, Fixed& mountain) const {
    const uint64_t sBase = noise::nextSeed(seed_ ^ 0xBA5E), sSmall = noise::nextSeed(sBase), sRidge = noise::nextSeed(sSmall);
    const uint64_t sHillMask = noise::nextSeed(sRidge ^ 0x4111), sHill = noise::nextSeed(sHillMask), sRoll = noise::nextSeed(sHill);
    const Fixed east = x / kWidth;
    // Broad swells of the land.
    Fixed z = m(10) + noise::fbm(sBase, x, y, scaledI(2400)) * scaledI(60);
    // Gentle rolling relief everywhere, worn by water (no ground is dead flat).
    z += (noise::eroded(sRoll, x, y, scaledI(650), 6) - r(1, 3)) * scaled(22);
    // Hill country comes and goes in patches kilometres across, rougher eastward.
    const Fixed hilly = noise::smoothstep(r(7, 20), r(7, 10), noise::fbm(sHillMask, x, y, scaledI(2600)) + east / 4);
    z += noise::eroded(sHill, x, y, scaledI(1300), 7) * hilly * (scaled(55) + east * scaledI(60));
    z += (noise::value(sHill ^ 0x77, x, y, 140) - r(1, 2)) * 4;  // hummocks
    // Mountains: each range is a massif whose ragged edge fades into
    // foothills, carved by ridged multifractal crests and ravines.
    mountain = Fixed::zero();
    Fixed peak;
    const Fixed massif = massifMask(x, y, peak);
    if (massif > Fixed::zero()) {
        // Warp the domain a little so ridgelines wander rather than run on a grid.
        const Fixed wx = x + (noise::value(sRidge ^ 0x51, x, y, scaledI(1700)) - r(1, 2)) * scaledI(600);
        const Fixed wy = y + (noise::value(sRidge ^ 0x52, x, y, scaledI(1700)) - r(1, 2)) * scaledI(600);
        const Fixed crests = noise::ridgedMF(sRidge, wx, wy, scaledI(2200), 5);
        const Fixed worn = noise::eroded(sRidge ^ 0xE20D, x, y, scaledI(900), 5);
        const Fixed lift = massif * massif * (Fixed::fromInt(3) - massif * 2);  // smooth foothills
        mountain = peak * lift * (r(1, 5) + crests * r(7, 10) + worn * r(1, 10));
        // Crags, buttresses and gullies tens of metres across, rougher the higher it climbs.
        const Fixed crag = noise::ridgedMF(sRidge ^ 0xC4A6, wx, wy, 240, 3);
        mountain += lift * (crag - r(1, 3)) * (m(6) + mountain / 12);
    }
    for (const Vec3& p : passes_) {
        // A saddle with a ragged outline, not a round notch.
        const Fixed dx = x - p.x, dy = y - p.y;
        const Fixed rr = p.z * (r(4, 5) + noise::value(sRidge ^ 0x9A55, x, y, scaledI(300)) * r(2, 5));
        mountain = mountain * (Fixed::one() - bump(sqrt(dx * dx + dy * dy) / rr) * r(7, 10));
    }
    return z + mountain;
}

void Continent::shapeRoads() {
    // Dirt roads, not ruled lines: a smooth curve through the road's way
    // points, sampled every 40 m, wandering gently from side to side (but
    // straight through its way points, where roads meet, cross rivers and climb
    // passes), and wider or narrower as it goes, from about 2 m to 4.5 m each
    // side of its middle.
    std::vector<Vec3> anchors;  // (x, y), z = radius held straight
    for (const Polyline& rd : roads_)
        for (const Vec3& p : rd.points) anchors.push_back({p.x, p.y, scaled(210)});
    for (const Crossing& c : crossings_) anchors.push_back({c.pos.x, c.pos.y, scaled(240)});
    for (size_t ri = 0; ri < roads_.size(); ++ri) {
        Polyline& rd = roads_[ri];
        const std::vector<Vec3> ctrl = rd.points;
        std::vector<Vec3> curve;
        for (size_t i = 0; i + 1 < ctrl.size(); ++i) {
            const Vec3 p0 = ctrl[i == 0 ? 0 : i - 1], p1 = ctrl[i], p2 = ctrl[i + 1], p3 = ctrl[std::min(i + 2, ctrl.size() - 1)];
            const int64_t steps = std::max<int64_t>(1, ((p2 - p1).flat().length() / 40).floorToInt());
            for (int64_t k = 0; k < steps; ++k) {
                const Fixed t = Fixed::fromRatio(k, steps), t2 = t * t, t3 = t2 * t;
                const Fixed two = m(2), three = m(3), four = m(4), five = m(5);
                const Vec3 a = p1 * two, b = p2 - p0, c = p0 * two - p1 * five + p2 * four - p3, d = p1 * three - p0 - p2 * three + p3;
                curve.push_back((a + b * t + c * t2 + d * t3) * r(1, 2));
            }
        }
        curve.push_back(ctrl.back());
        const uint64_t sr = noise::nextSeed(seed_ ^ (0x40AD + ri * 1013));
        std::vector<Vec3> out(curve.size());
        rd.widths.assign(curve.size(), rd.halfWidth);
        Fixed arc;
        for (size_t i = 0; i < curve.size(); ++i) {
            if (i > 0) arc += (curve[i] - curve[i - 1]).flat().length();
            const Vec3 prev = curve[i == 0 ? 0 : i - 1], next = curve[std::min(i + 1, curve.size() - 1)];
            const Vec3 dir = (next - prev).flat();
            const Fixed len = dir.length();
            Vec3 normal;
            if (len > Fixed::zero()) normal = {-dir.y / len, dir.x / len, Fixed::zero()};
            Fixed calm = Fixed::one();
            for (const Vec3& an : anchors) calm = min(calm, noise::smoothstep(an.z, an.z * 3, (curve[i] - Vec3{an.x, an.y, Fixed::zero()}).flat().length()));
            // Bends round every hillock and copse, and broad sweeps over a few kilometres.
            const Fixed bend = (noise::fbm(sr, arc, m(static_cast<int64_t>(ri) * 6000), 420) - r(1, 2)) * 2 * m(22);
            const Fixed sweep = (noise::value(sr ^ 0x5EE, arc, m(static_cast<int64_t>(ri) * 8000), scaledI(2200)) - r(1, 2)) * 2 * scaled(80);
            out[i] = curve[i] + normal * ((bend + sweep) * calm);
            out[i].z = Fixed::zero();
            rd.widths[i] = m(3) * (r(7, 10) + noise::fbm(sr ^ 0x31D, arc, m(static_cast<int64_t>(ri) * 7000), 700) * r(4, 5));
        }
        // The road over the fair ground (the old east road, through Oakhaven): dead straight east to west through the isle,
        // so each bank has the same road, easing back to its own way beyond.
        if (ri == kFairRoad)
            for (Vec3& p : out) p.y += (fair_.centre.y - p.y) * (Fixed::one() - noise::smoothstep(kFairRoadStraight, kFairRoadBend, abs(p.x - fair_.centre.x)));
        rd.points = std::move(out);
    }
}

void Continent::meanderRivers() {
    // Real rivers wind. Each course becomes a smooth curve through its control
    // points, sampled every 20 m, then swings from side to side by an amount
    // that grows with the river. It runs straight through fords, bridges and
    // junctions, so crossings and branches stay exactly on the water.
    std::vector<Vec3> anchors;  // (x, y), z = radius of calm water
    for (const Crossing& c : crossings_) anchors.push_back({c.pos.x, c.pos.y, &c == &crossings_.front() ? m(110) : m(130)});
    for (const River& rv : rivers_) {
        anchors.push_back({rv.points.front().x, rv.points.front().y, scaled(300)});
        anchors.push_back({rv.points.back().x, rv.points.back().y, scaled(300)});
    }
    for (size_t ri = 0; ri < rivers_.size(); ++ri) {
        River& rv = rivers_[ri];
        const std::vector<Vec3> ctrl = rv.points;
        std::vector<Vec3> curve;
        for (size_t i = 0; i + 1 < ctrl.size(); ++i) {
            const Vec3 p0 = ctrl[i == 0 ? 0 : i - 1], p1 = ctrl[i], p2 = ctrl[i + 1], p3 = ctrl[std::min(i + 2, ctrl.size() - 1)];
            const int64_t steps = std::max<int64_t>(1, ((p2 - p1).flat().length() / 20).floorToInt());
            for (int64_t k = 0; k < steps; ++k) {
                const Fixed t = Fixed::fromRatio(k, steps), t2 = t * t, t3 = t2 * t;
                // Catmull-Rom.
                const Fixed two = m(2), three = m(3), four = m(4), five = m(5);
                const Vec3 a = p1 * two, b = p2 - p0, c = p0 * two - p1 * five + p2 * four - p3, d = p1 * three - p0 - p2 * three + p3;
                curve.push_back((a + b * t + c * t2 + d * t3) * r(1, 2));
            }
        }
        curve.push_back(ctrl.back());
        // Swing sideways along the arc: wavelength and amplitude follow the river's size.
        const uint64_t sm = noise::nextSeed(seed_ ^ (0xBE4D + ri * 977));
        // Two scales: broad wandering over kilometres, and tighter meanders.
        const Fixed amp = rv.halfWidth * 5 + m(6), bigAmp = (rv.halfWidth * 12 + m(40)) * 2 / 9;
        const int64_t wave = (rv.halfWidth * 28).floorToInt() + 160, bigWave = scaledI(2600);
        std::vector<Vec3> out(curve.size());
        rv.widths.assign(curve.size(), rv.halfWidth);
        Fixed arc;
        for (size_t i = 0; i < curve.size(); ++i) {
            if (i > 0) arc += (curve[i] - curve[i - 1]).flat().length();
            const Vec3 prev = curve[i == 0 ? 0 : i - 1], next = curve[std::min(i + 1, curve.size() - 1)];
            Vec3 dir = (next - prev).flat();
            const Fixed len = dir.length();
            Vec3 normal;
            if (len > Fixed::zero()) normal = {-dir.y / len, dir.x / len, Fixed::zero()};
            Fixed calm = Fixed::one(), bigCalm = Fixed::one();
            for (const Vec3& an : anchors) {
                const Fixed dist = (curve[i] - Vec3{an.x, an.y, Fixed::zero()}).flat().length();
                calm = min(calm, noise::smoothstep(an.z, an.z * 2, dist));
                bigCalm = min(bigCalm, noise::smoothstep(an.z, an.z + scaled(800), dist));
            }
            const Fixed swing = (noise::fbm(sm, arc, m(static_cast<int64_t>(ri) * 5000), wave) - r(1, 2)) * 2;
            const Fixed wander = (noise::value(sm ^ 0xB16, arc, m(static_cast<int64_t>(ri) * 9000), bigWave) - r(1, 2)) * 2;
            out[i] = curve[i] + normal * (swing * amp * calm + wander * bigAmp * bigCalm);
            out[i].z = Fixed::zero();
            // Wider in the slow reaches, narrower where it runs fast.
            rv.widths[i] = rv.halfWidth * (r(11, 20) + noise::fbm(sm ^ 0x5157, arc, m(static_cast<int64_t>(ri) * 5000), wave / 2) * r(11, 10));
        }
        // The Aldwater through the fair ground: straight down its axis, one width, easing back to its own course beyond.
        if (ri == 0)
            for (size_t i = 0; i < out.size(); ++i) {
                const Fixed u = Fixed::one() - noise::smoothstep(kFairStraight, kFairBend, abs(out[i].y - fair_.centre.y));
                out[i].x += (fair_.centre.x - out[i].x) * u;
                rv.widths[i] += (kFairRiverHalf - rv.widths[i]) * u;
            }
        // A river that reaches the sea (or flows into a lake) opens out into it: an estuary, not a pipe's end.
        if (landDistance(out.back().x, out.back().y) < m(120) || ri == 0) {
            const Fixed total = arc;
            Fixed along;
            for (size_t i = 0; i < out.size(); ++i) {
                if (i > 0) along += (out[i] - out[i - 1]).flat().length();
                const Fixed toMouth = total - along;
                rv.widths[i] = rv.widths[i] * (Fixed::one() + kMouthFlare * (Fixed::one() - noise::smoothstep(Fixed::zero(), kMouthFlareLength, toMouth)));
            }
        }
        rv.points = std::move(out);
        boxRiver(rv);
    }
    // The fair ground's crossings, set on the straightened river (the design had the ford and a footbridge by it; they were
    // the anchors above, so the river beyond the fair ground runs as it did): the ford at the isle, and a timber bridge a
    // column wide the same distance above and below it, square across the water.
    crossings_.front().pos = fair_.centre;
    for (Crossing& c : crossings_)
        if (c.name == "Heron Bridge") c.pos = fair_.centre + Vec3{Fixed::zero(), fair_.bridgeOff, Fixed::zero()}, c.halfWidth = kFairBridgeHalfWidth;
    crossings_.push_back({Crossing::Kind::Footbridge, "Teal Bridge", fair_.centre - Vec3{Fixed::zero(), fair_.bridgeOff, Fixed::zero()}});
    crossings_.back().halfWidth = kFairBridgeHalfWidth;
}

void Continent::computeRiverSurfaces() {
    // Water surfaces fall monotonically downstream, a little below the land;
    // branches start at their parent's surface; rivers reaching the sea end at 0.
    meanderRivers();
    for (size_t ri = 0; ri < rivers_.size(); ++ri) {
        River& rv = rivers_[ri];
        Fixed start;
        bool joined = false;
        for (const River& parent : rivers_) {
            if (&parent == &rv || parent.points.empty() || parent.points.back().z == Fixed::zero()) continue;
            if ((parent.points.back() - rv.points.front()).flat().lengthSq() < m(1)) {
                start = parent.points.back().z;
                joined = true;
            }
            // Leaving mid-course: start at the parent's surface where they part.
            if (&parent < &rv && !joined) {
                for (const Vec3& p : parent.points) {
                    if ((p - rv.points.front()).flat().lengthSq() < m(2500)) {
                        start = p.z;
                        joined = true;
                    }
                }
            }
        }
        // The surface may not stand above the ground at either bank: the water ends at the cutoff (a river's
        // half width and a little more) wherever the ground is lower than it, a cliff of water. So it is the
        // lowest bank of the section, less a margin, the lowest of the course so far (it never climbs
        // downstream), no steeper in its fall than kMaxRiverFall (it is lowered upstream of a drop: a gorge, not a
        // curtain), and at the sea it is the sea's level.
        // Where it ends: on another river (their level at the meeting), in the sea (zero), or free.
        Fixed outlet = m(100000);
        bool onRiver = false;
        for (size_t oi = 0; oi < ri; ++oi)
            for (const Vec3& p : rivers_[oi].points)
                if ((p - rv.points.back()).flat().lengthSq() < m(2500)) {
                    outlet = onRiver ? max(outlet, p.z) : p.z;
                    onRiver = true;
                }
        if (!onRiver && landDistance(rv.points.back().x, rv.points.back().y) < m(120)) outlet = Fixed::zero();
        // The level the surface may have at vertex i: the course's own ground less a channel's depth, but no lower
        // than the lowest bank (less a margin) unless that would cut a gorge deeper than kMaxGorge: where the land
        // falls away more than that across the course the low bank is built up instead (`carve`, the levee).
        const auto bankAt = [&](size_t i) {
            const size_t count = rv.points.size();
            const Vec3 prev = rv.points[i == 0 ? 0 : i - 1], next = rv.points[std::min(i + 1, count - 1)];
            const Vec3 dir = (next - prev).flat();
            const Fixed len = dir.length();
            Fixed lowest = m(100000);
            Fixed shoal;  // a ford spreads the river
            for (const Crossing& c : crossings_)
                if (c.kind == Crossing::Kind::Ford && (c.pos - rv.points[i]).flat().lengthSq() < m(90) * m(90)) shoal = Fixed::fromInt(6);
            const Fixed reach = rv.widths[i] + shoal + m(kRimReach);
            for (int64_t side = -1; side <= 1; side += 2)
                for (int64_t k = 0; k <= 4; ++k) {
                    Vec3 at = rv.points[i];
                    if (len > Fixed::zero()) {
                        const Fixed o = (rv.widths[i] + (reach - rv.widths[i]) * Fixed::fromRatio(k, 4)) * side;
                        at = {at.x - dir.y / len * o, at.y + dir.x / len * o, Fixed::zero()};
                    }
                    lowest = min(lowest, landform(at.x, at.y).height);
                }
            Fixed centre = landform(rv.points[i].x, rv.points[i].y).height;
            if (landDistance(rv.points[i].x, rv.points[i].y) < Fixed::zero()) lowest = centre = Fixed::zero();
            const Fixed channel = centre - kChannelBelowLand;
            return min(channel, max(lowest - kRiverMargin, channel - kMaxGorge));
        };
        // A river rises where the land stands above where it ends and clear of the shore: a source on the beach
        // (the Aldwater's) is where the sea dips the banks, and water cannot run uphill out of it.
        // The head of the course below that is dropped.
        if (!joined && rv.points.size() > 8) {
            size_t first = 0;
            for (size_t i = 0; i < rv.points.size() / 3; ++i)
                if (landDistance(rv.points[i].x, rv.points[i].y) < kSourceInland || (outlet < m(100000) && landform(rv.points[i].x, rv.points[i].y).height - kChannelBelowLand < outlet)) first = i + 1;
            if (first > 0) {
                rv.points.erase(rv.points.begin(), rv.points.begin() + static_cast<std::ptrdiff_t>(first));
                rv.widths.erase(rv.widths.begin(), rv.widths.begin() + static_cast<std::ptrdiff_t>(first));
                boxRiver(rv);
            }
        }
        const size_t n = rv.points.size();
        Fixed running = joined ? start : m(100000);
        std::vector<Fixed> surf(n);
        for (size_t i = 0; i < n; ++i) {
            running = min(running, bankAt(i));
            surf[i] = max(running, Fixed::fromRatio(1, 10));
        }
        if (joined) surf[0] = start;
        surf[n - 1] = outlet < m(100000) ? outlet : surf[n - 1];
        for (size_t i = n - 1; i-- > 0;) {
            const Fixed step = (rv.points[i + 1] - rv.points[i]).flat().length() * kMaxRiverFall;
            surf[i] = max(min(surf[i], surf[i + 1] + step), surf[i + 1]);
        }
        if (joined) surf[0] = max(surf[0], start);
        for (size_t i = 0; i < n; ++i) rv.points[i].z = surf[i];
    }
}

Continent::Sample Continent::sampleAsIs(Fixed x, Fixed y) const {
    Sample s = landform(x, y);
    carve(s, x, y);
    return s;
}

namespace {
// How far out of a set piece of ground a point is (< 1: in it): its ellipse about either of its two middles.
Fixed setQ(const Continent::SetGround& f, Fixed x, Fixed y) {
    const Fixed dx = (abs(abs(x - f.axis) - f.off)) / f.rx, dy = (y - f.y) / f.ry;
    return sqrt(dx * dx + dy * dy);
}
bool setNear(const Continent::SetGround& f, Fixed x, Fixed y) {
    return abs(x - f.axis) < f.off + f.rx * 2 && abs(y - f.y) < f.ry * 2;
}
}  // namespace

Fixed Continent::setRise(Fixed x, Fixed y) const {
    Fixed rise;
    for (const SetGround& f : setGround_) {
        if (f.kind != SetGround::Kind::Hill || !setNear(f, x, y)) continue;
        // A level top a fifth of the way out, then down to nothing at its foot.
        rise += f.rise * (Fixed::one() - noise::smoothstep(r(1, 5), Fixed::one(), setQ(f, x, y)));
    }
    return rise;
}

bool Continent::setGroundAt(Fixed x, Fixed y, Ground& g) const {
    for (const SetGround& f : setGround_) {
        if (f.kind == SetGround::Kind::Hill || !setNear(f, x, y)) continue;
        // Its edge wanders (by the distance from the line, so the same on both sides of it).
        const Fixed n = noise::fbm(noise::nextSeed(seed_ ^ 0x5E76), abs(x - f.axis), y, 24);
        if (setQ(f, x, y) + (n - r(1, 2)) * r(1, 2) >= Fixed::one()) continue;
        g = f.kind == SetGround::Kind::Wood ? Ground::Forest : Ground::Mud;
        return true;
    }
    return false;
}

Continent::Sample Continent::sample(Fixed x, Fixed y) const {
    Sample s = sampleAsIs(x, y);
    // The fair ground: east of the axis the land is the west bank's, mirrored (the river and its isle are the same both ways).
    if (x > fair_.centre.x) {
        const Fixed w = fair_.weight(x, y);
        if (w > Fixed::zero()) {
            const Sample twin = sampleAsIs(fair_.twinX(x), y);
            s.height += (twin.height - s.height) * w;
            s.relief += (twin.relief - s.relief) * w;
            s.mountain += (twin.mountain - s.mountain) * w;  // (the Graycrown's foot, as the west bank has it: no hill to hold is found on it, mode_places.cpp)
        }
    }
    return s;
}

Continent::Sample Continent::landform(Fixed x, Fixed y) const {
    Sample s;
    s.land = landDistance(x, y);
    Fixed z = reliefHeight(x, y, s.mountain);
    if (s.land < Fixed::zero()) {
        z = max(-m(40), -m(2) + s.land / 60);
    } else {
        // Beaches at the shore, the land rising smoothly behind them (no capped plateau).
        z = r(1, 2) + (z - r(1, 2)) * noise::smoothstep(Fixed::zero(), scaled(700), s.land) + s.land / 200;
    }
    s.height = z;
    return s;
}

void Continent::carve(Sample& s, Fixed x, Fixed y) const {
    Fixed z = s.height;
    // The lowest bed of water here (river, lake or creek): the towns' pads
    // blend over the land around them, never into the water.
    Fixed bed = m(100000);

    // Distance to the nearest road, as if every road were 3 m from its middle
    // to its edge: wider stretches count as nearer, narrow ones farther.
    s.roadDist = m(60);
    if (!roadBuckets_.empty()) {
        const int64_t bx = clamp(x / kStreamBucket, Fixed::zero(), Fixed::fromInt(bucketNx_ - 1)).floorToInt();
        const int64_t by = clamp(y / kStreamBucket, Fixed::zero(), Fixed::fromInt(bucketNy_ - 1)).floorToInt();
        for (const auto& [ri, si] : roadBuckets_[static_cast<size_t>(by * bucketNx_ + bx)]) {
            const Polyline& road = roads_[ri];
            Fixed t;
            const Fixed centre = sqrt(segDistSq(x, y, road.points[si], road.points[si + 1], t));  // sets t first
            const Fixed d = centre - (road.widthAt(si, t) - m(3));
            s.roadDist = min(s.roadDist, max(Fixed::zero(), d));
        }
    } else {
        size_t seg = 0;
        Fixed t;
        for (const Polyline& road : roads_) s.roadDist = min(s.roadDist, polylineDist(road.points, x, y, m(60), seg, t));
    }

    // Rivers: a broad valley, then the channel itself.
    s.riverDist = max(kValleyReach, kRiverReach) + m(1000);
    for (const River& rv : rivers_) {
        size_t seg = 0;
        Fixed t;
        const Fixed d = riverDist(rv, x, y, max(kValleyReach, kRiverReach) + rv.halfWidth * 2, seg, t);
        if (d < s.riverDist) {
            s.riverDist = d;
            s.riverHalfWidth = rv.widths[seg] + (rv.widths[seg + 1] - rv.widths[seg]) * t;
            s.riverDepth = rv.depth;
            s.riverSurface = rv.points[seg].z + (rv.points[seg + 1].z - rv.points[seg].z) * t;
        }
    }
    if (s.riverDist < kValleyReach + s.riverHalfWidth) {
        // Fords: the river spreads wider and shallower over a gravel bar,
        // easing in and out rather than starting at a line.
        Fixed shoal;
        for (const Crossing& c : crossings_) {
            if (c.kind != Crossing::Kind::Ford) continue;
            // (The fair ground's ford is a short bar round its isle, the deep water close above and below it.)
            const bool fair = &c == &crossings_.front();
            const Fixed ford = fair ? kFairFord : m(45), in = fair ? kFairShoalIn : m(30), out = fair ? kFairShoalOut : m(90);
            const Fixed dx = x - c.pos.x, dy = y - c.pos.y;
            const Fixed d2 = dx * dx + dy * dy;
            if (d2 < ford * ford) s.atFord = true;
            if (d2 < out * out) shoal = max(shoal, Fixed::one() - noise::smoothstep(in, out, sqrt(d2)));
        }
        const Fixed hw = s.riverHalfWidth + shoal * 6;
        const Fixed depth = s.riverDepth + (r(3, 5) - s.riverDepth) * shoal;
        if (s.riverDist < hw) {
            const Fixed t = s.riverDist / hw;
            z = min(z, s.riverSurface - depth * (Fixed::one() - t * t));
            // The isle in the ford stands out of the water.
            if (const Fixed top = fair_.isle(x, y); top > Fixed::zero()) z = max(z, s.riverSurface + fair_.isleRise * top);
            bed = min(bed, z);
        } else {
            // The valley floor near the river, its walls blending back into
            // the land's own slopes (no crease where a limit cuts in).
            const Fixed floor = s.riverSurface + r(2, 5) + (s.riverDist - hw) * kValleySlope;
            if (z > floor) z = floor + (z - floor) * noise::smoothstep(kValleyReach * r(3, 10), kValleyReach, s.riverDist - hw);
        }
    }

    // Lakes sit in basins with a flat surface.
    for (size_t i = 0; i < naturalLakes(); ++i) applyLake(i, z, s, x, y);
    // Isles rise out of their lake: a rounded hump, its shore a little above the water.
    for (size_t ii = 0; ii < isles_.size(); ++ii) {
        const Isle& isle = isles_[ii];
        const Fixed q = isleDistance(ii, x, y);
        if (q >= r(3, 2)) continue;
        const Fixed surface = lakeSurfaces_[isle.lake];
        const Fixed hump = max(Fixed::zero(), Fixed::one() - q * q);
        // Its shore shelves into the lake as the lake's own does.
        const Fixed shore = surface + r(1, 2) + (Fixed::one() - q) * max(isle.area.ry / 2, m(8));
        z = max(z, min(surface + r(1, 2) + isle.rise * hump * hump, shore));
        if (z >= surface) s.inLake = false;
    }
    if (s.inLake) bed = min(bed, z);

    // The battle-scale relief: knolls, ridges and the landmarks, then the
    // landmarks' own ponds in the ground they shaped (continent_relief.cpp).
    if (dressed_) {
        const Fixed before = z;
        z += reliefAt(x, y, s);
        shapeLandmarks(z, x, y);
        for (size_t i = naturalLakes(); i < lakes_.size(); ++i) applyLake(i, z, s, x, y);
        s.relief = z - before;
    }

    const Fixed riverGround = z;  // the river's own ground, before the creeks and the towns' pads
    // Streams from the drainage bake: a creek in a small gully of its own.
    if (!streams_.empty()) {
        const int64_t bx = clamp(x / kStreamBucket, Fixed::zero(), Fixed::fromInt(bucketNx_ - 1)).floorToInt();
        const int64_t by = clamp(y / kStreamBucket, Fixed::zero(), Fixed::fromInt(bucketNy_ - 1)).floorToInt();
        constexpr Fixed kGully = Fixed::fromInt(40);
        constexpr Fixed kStreamAbove = Fixed::fromRatio(3, 10);
        for (const auto& [si, bi] : streamBuckets_[static_cast<size_t>(by * bucketNx_ + bx)]) {
            const River& st = streams_[si];
            const River::Box& box = st.boxes[bi];
            const Fixed limit = kGully + st.halfWidth * 2;
            if (x < box.minX - limit || x > box.maxX + limit || y < box.minY - limit || y > box.maxY + limit) continue;
            const size_t end = std::min(st.points.size() - 1, (bi + 1) * River::kSpan);
            for (size_t i = bi * River::kSpan; i < end; ++i) {
                Fixed t;
                const Fixed d2 = segDistSq(x, y, st.points[i], st.points[i + 1], t);
                if (d2 >= s.streamDist * s.streamDist) continue;
                s.streamDist = sqrt(d2);
                s.streamHalfWidth = st.widths[i] + (st.widths[i + 1] - st.widths[i]) * t;
                s.streamSurface = st.points[i].z + (st.points[i + 1].z - st.points[i].z) * t;
            }
        }
        // (A creek runs in the land, not above it: on a seed the bake was not made for, or where the rivers and lakes have
        // lowered the ground since, its surface would stand metres over the bank as a pool.)
        if (s.streamDist < kGully + s.streamHalfWidth * 2) s.streamSurface = min(s.streamSurface, z + kStreamAbove);
        const Fixed hw = s.streamHalfWidth;
        if (s.streamDist < hw) {
            const Fixed t = s.streamDist / hw;
            z = min(z, s.streamSurface - (r(2, 5) + hw / 5) * (Fixed::one() - t * t));
            bed = min(bed, z);
        } else if (s.streamDist < hw + kGully) {
            const Fixed floor = s.streamSurface + r(1, 5) + (s.streamDist - hw) * r(3, 10);
            if (z > floor) z = floor + (z - floor) * noise::smoothstep(kGully * r(1, 5), kGully, s.streamDist - hw);
        }
    }
    // Water pooled in hollows the bake found (its shore follows the land).
    if (baked_ && !reliefBasin_.empty()) {
        const int64_t ix = clamp((x + Fixed::fromInt(reliefCell_ / 2)) / reliefCell_, Fixed::zero(), Fixed::fromInt(reliefNx_ - 1)).floorToInt();
        const int64_t iy = clamp((y + Fixed::fromInt(reliefCell_ / 2)) / reliefCell_, Fixed::zero(), Fixed::fromInt(reliefNy_ - 1)).floorToInt();
        const int16_t b = reliefBasin_[static_cast<size_t>(iy * reliefNx_ + ix)];
        if (b != INT16_MIN && !fair_.holds(x, y)) {  // (no pool on the fair ground)
            s.inBasin = true;
            s.basinSurface = Fixed::fromRatio(b, 10);
        }
    }

    // Cities stand on levelled pads that blend into the land around them. A
    // town's own pad is level out to its radius, whatever its neighbours'
    // blends do (towns stand closer together than their blends reach).
    const City* on = nullptr;
    for (const City& c : cities_) {
        const Fixed dx = abs(x - c.pos.x), dy = abs(y - c.pos.y), reach = c.radius * 2;
        if (dx >= reach || dy >= reach) continue;
        const Fixed d = sqrt(dx * dx + dy * dy);
        if (d >= reach) continue;
        if (d <= c.radius) on = &c;
        const Fixed w = Fixed::one() - noise::smoothstep(c.radius, reach, d);
        z = z + (c.pos.z - z) * w;
    }
    if (on) {
        // Level and dry: no pool or creek of the bake's floods a town's pad
        // (the rain fell on the towns where the design had them).
        z = on->pos.z;
        s.inBasin = false;
        s.streamDist = m(1000);
    } else {
        z = min(z, bed);
    }
    // A creek's gully and a town's pad give way to the river's own ground near the water: the pad is levelled to the
    // town, the river to its course, and a gully or pad lower than the bank would stand the water on the bank as a
    // wall. They fade back in over kPadFade metres from the water's edge. (A ruin's smaller pad, below, does not.)
    if (s.riverDist < s.riverHalfWidth + m(kRimReach + 6 + kPadFade))
        z = riverGround + (z - riverGround) * noise::smoothstep(s.riverHalfWidth + m(kRimReach + 6), s.riverHalfWidth + m(kRimReach + 6 + kPadFade), s.riverDist);
    // So do the ruins, on smaller ones (Site::kRuinPad).
    for (const Vec3& p : ruinPads_) {
        const Fixed inner = m(Site::kRuinPad), reach = inner + m(Site::kRuinPadBlend);
        const Fixed dx = abs(x - p.x), dy = abs(y - p.y);
        if (dx >= reach || dy >= reach) continue;
        const Fixed d = sqrt(dx * dx + dy * dy);
        if (d >= reach) continue;
        const Fixed w = Fixed::one() - noise::smoothstep(inner, reach, d);
        z = z + (p.z - z) * w;
    }
    // A fortified castle's bank and ditch (continent_outworks.cpp); not by a river, which is its moat there. A moat's water
    // stands in its ditch as a pool in a hollow does.
    if (!fortified_.empty() && s.riverDist >= s.riverHalfWidth + m(10))
        for (const size_t ci : fortified_) {
            const City& c = cities_[ci];
            z = c.outworksAt(x, y, z);
            if (c.ditch.wet && c.ditch.holds(x, y)) {
                s.inBasin = true;
                s.basinSurface = c.moatBed + City::kMoatWater;
            }
        }

    // A bank lower than the water beside it is built up to it (a levee, tapering off into the land at 1 in 4): the water stands in
    // its channel, not on a bank. (Not in a lake or the sea: they have their own shores.)
    if (!s.inLake && s.land > Fixed::zero() && s.riverDist >= s.riverHalfWidth && s.riverDist < s.riverHalfWidth + m(kRimReach + 6 + kLeveeTaper)) {
        const Fixed beyond = max(Fixed::zero(), s.riverDist - s.riverHalfWidth - m(kRimReach + 6));
        const Fixed edge = noise::smoothstep(Fixed::zero(), m(2), s.riverDist - s.riverHalfWidth);
        z = max(z, s.riverSurface + kRiverMargin * edge - beyond / 4);
    }
    z += setRise(x, y);  // (a hill set for a battle: on dry land, by where it is put)
    s.height = z;
}

// Where each lake's cove opens: of 24 directions, the one whose nearest neighbour among the rivers that run into the lake and
// the isles in it is farthest (the seed picks among equals), so that a river never meets the cove's horns and a spit keeps
// its far shore. (Whole numbers and fixed point: this is the simulation.)
void Continent::planLakeBays() {
    static constexpr int kDirs[24][2] = {{1000, 0}, {966, 259}, {866, 500}, {707, 707}, {500, 866}, {259, 966}, {0, 1000}, {-259, 966}, {-500, 866}, {-707, 707}, {-866, 500}, {-966, 259}, {-1000, 0}, {-966, -259}, {-866, -500}, {-707, -707}, {-500, -866}, {-259, -966}, {0, -1000}, {259, -966}, {500, -866}, {707, -707}, {866, -500}, {966, -259}};
    lakeBays_.clear();
    lakePins_.clear();
    for (size_t i = 0; i < lakes_.size(); ++i) {
        const Area& lake = lakes_[i];
        std::vector<Vec3> taken;  // flat unit vectors in the lake's own units
        const auto take = [&](const Vec3& p, Fixed from, Fixed to) {
            const Fixed dx = (p.x - lake.centre.x) / lake.rx, dy = (p.y - lake.centre.y) / lake.ry;
            const Fixed d = sqrt(dx * dx + dy * dy);
            if (d > from && d < to) taken.push_back({dx / d, dy / d, Fixed::zero()});
        };
        for (const River& rv : rivers_)
            for (const Vec3& p : rv.points) take(p, r(9, 10), r(22, 10));
        for (const Polyline& rd : roads_)  // (a road along a shore keeps to a causeway, which would fill the cove in)
            for (const Vec3& p : rd.points) take(p, r(8, 10), r(25, 10));
        for (const Isle& isle : isles_)
            if (isle.lake == i) take(isle.area.centre, r(1, 20), Fixed::fromInt(3));
        const size_t turn = static_cast<size_t>(noise::lattice(noise::nextSeed(seed_ ^ (kLakeSalt + i * 131)), 8, 7).raw & 0xFFFF) % 24;
        const bool long_ = lake.ry > lake.rx * 3 || lake.rx > lake.ry * 3;
        Fixed best = Fixed::fromInt(3);
        Vec3 pick{Fixed::one(), Fixed::zero(), Fixed::zero()};
        for (size_t k0 = 0; k0 < 24; ++k0) {
            const auto& d = kDirs[(k0 + turn) % 24];
            const Fixed cx = Fixed::fromRatio(d[0], 1000), cy = Fixed::fromRatio(d[1], 1000);
            if (long_ && abs(cx) < r(85, 100)) continue;  // (a long thin lake's cove is cut in its side, where it shows, not in its end)
            Fixed worst = Fixed::fromInt(-1);  // the largest dot with anything taken: the nearest
            for (const Vec3& t : taken) worst = max(worst, cx * t.x + cy * t.y);
            if (worst < best) best = worst, pick = {cx, cy, Fixed::zero()};
        }
        lakeBays_.push_back(pick);
        // The pin: the mean direction of the isles (zero for a lake without any, and where they cancel).
        Fixed ix, iy;
        for (const Isle& isle : isles_)
            if (isle.lake == i) {
                const Fixed dx = (isle.area.centre.x - lake.centre.x) / lake.rx, dy = (isle.area.centre.y - lake.centre.y) / lake.ry;
                const Fixed d = sqrt(dx * dx + dy * dy);
                if (d > r(1, 50)) ix += dx / d, iy += dy / d;
            }
        const Fixed il = sqrt(ix * ix + iy * iy);
        lakePins_.push_back(il > r(1, 2) ? Vec3{ix / il, iy / il, Fixed::zero()} : Vec3{});
    }
}

void Continent::applyLake(size_t i, Fixed& z, Sample& s, Fixed x, Fixed y) const {
    const Area& lake = lakes_[i];
    if (ellipse(lake, x, y) > m(3)) return;
    // Shores wander: bays, points and coves, not a drawn ellipse.
    const uint64_t lakeSeed = noise::nextSeed(seed_ ^ (kLakeSalt + i * 131));
    // (The ponds made later, in dress(), were not planned: their cove opens to the east, no isles.)
    const Vec3 bay = i < lakeBays_.size() ? lakeBays_[i] : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
    const Vec3 pin = i < lakePins_.size() ? lakePins_[i] : Vec3{};
    Fixed q = lakeShoreDistance(lakeSeed, lake, x, y, bay.x, bay.y, pin.x, pin.y);
    const Fixed surface = lakeSurfaces_[i];
    // A shelving shore, about 1 in 6, that runs on into the basin rim:
    // no step at the waterline, so no band of rock along it.
    const Fixed scale = max(lake.rx / 6, scaled(60));
    // A road along the shore keeps to a low causeway above the water.
    const Fixed causeway = Fixed::one() - noise::smoothstep(m(6), m(16), s.roadDist);
    if (causeway > Fixed::zero()) q = max(q, Fixed::one() + causeway * r(3, 5) / scale);
    const Fixed shelf = (q - Fixed::one()) * scale;
    if (q < Fixed::one()) {
        s.inLake = true;
        s.lakeSurface = surface;
        // Shelving from the waterline (no step at it) to a deep middle, as deep as a river: about 5 m and a
        // thirtieth of the lake's reach.
        z = min(z, max(surface - min(m(5) + lake.rx / 30, m(14)), surface + shelf * 2));
    } else {
        // The basin rim rises fast so nearby hills keep their shape.
        const Fixed beyond = max(Fixed::zero(), q - r(3, 2));
        z = min(z, surface + shelf + beyond * beyond * 600);
    }
}

bool Continent::waterSurfaceOf(const Sample& s, Fixed& surface) const {
    if (s.land < Fixed::zero() && s.height < Fixed::zero()) {
        surface = Fixed::zero();
        return true;
    }
    if (s.inLake && s.height < s.lakeSurface) {
        surface = s.lakeSurface;
        return true;
    }
    if (s.riverDist < s.riverHalfWidth + m(6) && s.height < s.riverSurface) {
        surface = s.riverSurface;
        return true;
    }
    if (s.streamDist < s.streamHalfWidth + m(2) && s.height < s.streamSurface) {
        surface = s.streamSurface;
        return true;
    }
    if (s.inBasin && s.height < s.basinSurface) {
        surface = s.basinSurface;
        return true;
    }
    return false;
}

bool Continent::onBridge(Fixed x, Fixed y, Fixed& deck) const {
    for (const Crossing& c : crossings_) {
        if (!c.bridged()) continue;
        const Fixed dx = x - c.pos.x, dy = y - c.pos.y;
        const Fixed reach = max(c.reachBehind(), c.reachAhead()) + c.halfWidth;
        if (abs(dx) > reach || abs(dy) > reach) continue;
        const Fixed along = dx * c.dir.x + dy * c.dir.y, across = dx * c.dir.y - dy * c.dir.x;
        if (abs(across) > c.halfWidth) continue;
        if (along < -c.reachBehind() || along > c.reachAhead()) continue;
        deck = c.deckAtAlong(along);
        return true;
    }
    return false;
}

Ground Continent::landGround(Fixed x, Fixed y, Fixed height, Fixed mountain, Fixed roadDist) const {
    if (roadDist < m(3)) return Ground::Road;
    // A dry ditch's bottom is trodden mud (a moat's is water: Region and the close-up land see it so).
    for (const size_t ci : fortified_)
        if (cities_[ci].ditch.holds(x, y)) return Ground::Mud;
    for (const City& c : cities_) {
        const Fixed dx = abs(x - c.pos.x), dy = abs(y - c.pos.y);
        if (dx < c.radius && dy < c.radius && dx * dx + dy * dy < c.radius * c.radius) return Ground::Plains;
    }
    // (The Graycrown's foot comes down to Oakhaven: its bare rock stops at the fair ground, which is meadow to its edge.)
    if (((mountain > peakM(70) && height > peakM(70)) || height > peakM(180)) && fair_.weight(x, y) < Fixed::one()) return Ground::Rock;
    // Ground set for a battle: a wood, a bog.
    if (Ground set; setGroundAt(x, y, set)) return set;
    // Beaches: low ground along the sea is sand, wider where the shore is flat.
    if (height < m(5)) {
        const uint64_t sb = noise::nextSeed(seed_ ^ 0xBEAC);
        const Fixed reach = m(50) + noise::fbm(sb, x, y, 400) * 120 - height * 12;
        if (landDistance(x, y) < reach) return Ground::Sand;
    }
    for (const Area& a : swamps_) {
        const uint64_t sw = noise::nextSeed(seed_ ^ 0x5A4);
        if (ellipse(a, x, y) + (noise::fbm(sw, x, y, scaledI(300)) - r(1, 2)) / 2 < Fixed::one()) return Ground::Swamp;
    }
    const uint64_t sf = noise::nextSeed(seed_ ^ 0xF0E57);
    const Fixed n = noise::fbm(sf, x, y, scaledI(600));
    for (const Area& a : forests_) {
        if (ellipse(a, x, y) + (n - r(1, 2)) < Fixed::one()) return Ground::Forest;
    }
    // Scattered woods elsewhere, thinning with height: groves a battlefield
    // holds a few of, as large as they ever were (the forests' edges above
    // wander on the map's own scale).
    if (noise::fbm(sf, x, y, 400) > r(67, 100) && height < peakM(150)) return Ground::Forest;
    return Ground::Plains;
}

bool Continent::waterSurface(Fixed x, Fixed y, Fixed& surface) const { return waterSurfaceOf(sample(x, y), surface); }

Fixed Continent::heightAt(Fixed x, Fixed y) const { return sample(x, y).height; }

Ground Continent::groundAt(Fixed x, Fixed y) const {
    const Sample s = sample(x, y);
    Fixed surface;
    if (waterSurfaceOf(s, surface)) {
        Fixed deck;
        if (onBridge(x, y, deck)) return Ground::Bridge;
        return surface - s.height < r(11, 10) ? Ground::Shallows : Ground::DeepWater;
    }
    return landGround(x, y, s.height, s.mountain, s.roadDist);
}

namespace {

const char* const kCityNames[] = {
    "Abbotsmere", "Alder Cross", "Amberley", "Ashcombe", "Barrowdale", "Beckhollow", "Blackwater", "Brackenford",
    "Bramblegate", "Briarwick", "Brightwell", "Brookhaven", "Cairnmoor", "Caldermouth", "Coldharbour", "Copperhill",
    "Crowmarsh", "Dawnmere", "Deepdale", "Dunmarrow", "Eastwatch", "Elmstead", "Embervale", "Fairhollow",
    "Fallowfield", "Fenwick", "Foxburrow", "Galeshead", "Glenmarsh", "Goldfurrow", "Greywater", "Hallowmere",
    "Harrowgate", "Hawksridge", "Hearthstone", "Highbarrow", "Hollowmere", "Juniper Hill", "Kestrel Point", "Larkspur",
    "Lindenholt", "Lonmere", "Marrowby", "Millbrook", "Mistlow", "Northgate", "Oakenshaw", "Pennyroyal",
    "Quarrystone", "Ravenmoor", "Redcliff", "Rookhaven", "Rowanbury", "Saltcombe", "Silverdale", "Southmere",
    "Stonebridge", "Stormwatch", "Thistledown", "Thornbury", "Tidewater", "Valewick", "Wardenhold", "Westerholm",
    "Whitecliff", "Willowmere", "Windholt", "Wolfsden", "Wyrmhold", "Yarrowby", "Yewdale", "Cindergate",
    "Frosthollow", "Mossbank", "Highmoor", "Larchmont"};
constexpr size_t kCityNameCount = sizeof kCityNames / sizeof kCityNames[0];

const char* const kRuinAdjectives[] = {"Ashen", "Sunken", "Hollow", "Broken", "Black", "Silent",
                                       "Drowned", "Weeping", "Shattered", "Forsaken", "Howling", "Grey"};
const char* const kRuinNouns[] = {"Barrow", "Tomb", "Crypt", "Tower", "Keep", "Shrine",
                                  "Vault", "Halls", "Catacombs", "Spire", "Henge"};
const char* const kTempleNames[] = {"Temple of the Dawn", "Temple of the Tides", "Temple of the Stars", "Temple of the Oak"};

}  // namespace

const std::vector<Continent::Faction>& Continent::factions() {
    static const std::vector<Faction> kFactions = {
        {"The Aurelian Throne", "Kingshold"}, {"The Highcrag Giants", "Highcrag"}, {"The Ironhold Dwarves", "Deepforge"},
        {"The Orcs of Grath", "Grathmaw"},    {"The Sylvaran Elves", "Sylvaris"},   {"The Sunreach Riders", "Sunreach"},
        {"The Moonward Order", "Moonhaven"},  {"Lord Malvoren", "Dreadspire"}};
    return kFactions;
}

bool Continent::buildable(Fixed x, Fixed y, Fixed radius, Fixed maxMountain, Sample& centre, Fixed& slope) const {
    if (x < scaled(250) || y < scaled(250) || x > m(kWidth) - scaled(250) || y > m(kHeight) - scaled(250)) return false;
    centre = sample(x, y);
    Fixed surface;
    if (centre.land < m(40) || centre.height < m(2) || centre.mountain > maxMountain) return false;
    if (waterSurfaceOf(centre, surface)) return false;
    if (centre.riverDist < centre.riverHalfWidth + radius + m(15)) return false;
    if (centre.streamDist < centre.streamHalfWidth + radius / 2 || centre.inBasin) return false;
    // Clear of the lakes' wandering shores, however small the lake.
    for (const Area& lake : lakes_)
        if (ellipse(lake, x, y) < r(9, 5) || ellipse({lake.name, lake.centre, lake.rx * r(6, 5) + radius + m(10), lake.ry * r(6, 5) + radius + m(10)}, x, y) < Fixed::one())
            return false;
    if (landGround(x, y, centre.height, centre.mountain, centre.roadDist) == Ground::Swamp) return false;
    Fixed worst;
    const Fixed dirs[4][2] = {{Fixed::one(), Fixed::zero()}, {-Fixed::one(), Fixed::zero()}, {Fixed::zero(), Fixed::one()}, {Fixed::zero(), -Fixed::one()}};
    for (const auto& d : dirs) {
        const Sample e = sample(x + d[0] * radius, y + d[1] * radius);
        if (waterSurfaceOf(e, surface)) return false;
        worst = max(worst, abs(e.height - centre.height));
    }
    slope = worst / radius;
    return true;
}

void Continent::placeCities() {
    // Beside the roads rather than astride them (every road's edge outside
    // the walls) where there is room.
    const auto offRoads = [&](Fixed x, Fixed y, Fixed radius) {
        for (const Polyline& rd : roads_) {
            size_t seg = 0;
            Fixed t;
            if (polylineDist(rd.points, x, y, radius + m(5), seg, t) < radius + rd.widthAt(seg, t)) return false;
        }
        return true;
    };
    // Capitals: one castle in each faction's homeland, on the flattest spot nearby.
    const Vec3 homes[kFactionCount] = {N(470, 545), N(260, 860), N(250, 150), N(810, 770),
                                       N(460, 290), N(140, 560), N(700, 470), N(740, 215)};
    std::vector<City> cities;
    for (int f = 0; f < kFactionCount; ++f) {
        Fixed bestScore = m(1000000);
        City best{factions()[f].capital, homes[f], kCapitalRadius, static_cast<uint8_t>(f), true};
        for (int64_t dy = -scaledI(700); dy <= scaledI(700); dy += scaledI(50)) {
            for (int64_t dx = -scaledI(700); dx <= scaledI(700); dx += scaledI(50)) {
                const Fixed x = homes[f].x + m(dx), y = homes[f].y + m(dy);
                Sample c;
                Fixed slope;
                if (onSetPiece({x, y, Fixed::zero()}, kCapitalRadius + m(20)) || !buildable(x, y, kCapitalRadius, peakM(60), c, slope)) continue;
                const Fixed score = slope * scaledI(4000) + sqrt(m(dx * dx + dy * dy)) + (offRoads(x, y, kCapitalRadius) ? Fixed::zero() : m(200));
                if (score < bestScore) {
                    bestScore = score;
                    best.pos = {x, y, c.height};
                }
            }
        }
        cities.push_back(best);
    }

    // The neutral places, in two kinds (docs/MAP.md): a few walled towns, far enough apart that open country lies
    // between them and set first where the land narrows (the river crossings and the mountain passes), and many open
    // villages, a third the size, with no wall to shoot from. Both from the best of a jittered grid, preferring
    // roads and river valleys, never crowding each other or the battlefield at the ford.
    struct Candidate {
        Vec3 pos;
        Fixed score;
        int64_t order;
        bool town;  // room for a walled town (else a village only)
    };
    std::vector<Candidate> candidates;
    const uint64_t sj = noise::nextSeed(seed_ ^ 0xC17E5);
    const Vec3 ford = N(582, 680);  // (where the design drew Oakhaven Ford: the isle is two metres off)
    // The Isle of the Seer is too small for walls (a town and its bowshot covered all of it): a fishing village at most.
    const Vec3 seersIsle = N(70, 935);
    int64_t order = 0;
    const int64_t grid = scaledI(100);
    for (int64_t j = 0; j * grid < kHeight; ++j) {
        for (int64_t i = 0; i * grid < kWidth; ++i, ++order) {
            const Fixed x = m(i * grid + grid / 2) + (noise::lattice(sj, i, j) - r(1, 2)) * scaledI(60);
            const Fixed y = m(j * grid + grid / 2) + (noise::lattice(sj ^ 0x77, i, j) - r(1, 2)) * scaledI(60);
            if ((Vec3{x, y, Fixed::zero()} - ford).flat().lengthSq() < kFordClear * kFordClear) continue;
            if (onSetPiece({x, y, Fixed::zero()}, kVillageRadius + m(20))) continue;
            Sample c;
            Fixed slope;
            // Up into the foothills and on slopes to 1 in 5 (the pad levels it).
            if (!buildable(x, y, kVillageRadius, peakM(80), c, slope)) continue;
            if (slope > r(1, 5)) continue;
            Fixed score = noise::lattice(sj ^ 0x5C0, i, j) - slope * 3;
            if (c.roadDist < scaled(250)) score += r(3, 5);
            if (c.riverDist < scaled(600)) score += r(2, 5);
            // (Never astride a road: its walls would run across it, and a road has one gate to lead to.)
            if (!offRoads(x, y, kVillageRadius)) continue;
            Sample ct;
            Fixed slopeT;
            const bool town = (Vec3{x, y, Fixed::zero()} - seersIsle).flat().lengthSq() >= kIsleClear * kIsleClear &&
                              !onSetPiece({x, y, Fixed::zero()}, kTownRadius + m(20)) && buildable(x, y, kTownRadius, peakM(80), ct, slopeT) &&
                              slopeT <= r(1, 5) && offRoads(x, y, kTownRadius);
            candidates.push_back({{x, y, c.height}, score, order, town});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.score != b.score ? a.score > b.score : a.order < b.order;
    });
    std::vector<City> chosen = cities;
    for (size_t f = 0; f < chosen.size() && f < kFactionCount; ++f) chosen[f].realm = static_cast<uint8_t>(f);  // (the seats, in the lords' order)
    // The gap from a candidate's edge to the nearest walls, and to the nearest place of any kind.
    std::vector<Fixed> toWalls(candidates.size(), m(100000)), toAny(candidates.size(), m(100000));
    const auto keepClear = [&](const City& o) {
        for (size_t i = 0; i < candidates.size(); ++i) {
            const Fixed d = (candidates[i].pos - o.pos).flat().length() - o.radius;
            if (o.walled) toWalls[i] = min(toWalls[i], d);
            toAny[i] = min(toAny[i], d);
        }
    };
    for (const City& o : chosen) keepClear(o);
    const auto addTown = [&](size_t i) {
        chosen.push_back({"", candidates[i].pos, kTownRadius, kNeutral, false});
        keepClear(chosen.back());
    };
    // A walled town at each narrow place: the nearest good site to every crossing of the design (but Oakhaven
    // Ford, kept open) and every pass, a bowshot or two back from it, so that who holds the town holds the way.
    std::vector<Vec3> narrows;
    for (size_t i = 1; i < crossings_.size(); ++i)
        if (!crossings_[i].name.empty() && crossings_[i].name != "Teal Bridge") narrows.push_back(crossings_[i].pos);  // (the fair ground has one town's worth of narrows, as it had)
    const size_t firstPass = narrows.size();
    for (const Vec3& p : passes_) narrows.push_back(p);
    // How far each site is from each lord's seat on foot, as the conquest reckons it (Conquest::initTerrain): over its
    // cells, never through the sea, a lake or the high rock, and over a river only at a crossing of the design (the
    // bridges the towns' own roads will need are not built yet). A site no lord can walk to is reckoned as the crow
    // flies and half as far again. A site is in a lord's country when he is the nearest to it, or nearly so (within
    // kSharedPct percent and a field's breadth of the nearest): the marches between two realms belong to both.
    constexpr int64_t cell = Conquest::kCell;
    const int32_t gx = static_cast<int32_t>(kWidth / cell), gy = static_cast<int32_t>(kHeight / cell);
    std::vector<std::vector<int32_t>> steps(kFactionCount, std::vector<int32_t>(static_cast<size_t>(gx) * gy, -1));
    {
        std::vector<uint8_t> open(static_cast<size_t>(gx) * gy, 0), riverEast(open.size(), 0), riverNorth(open.size(), 0);
        for (int32_t y = 0; y < gy; ++y)
            for (int32_t x = 0; x < gx; ++x) {
                const Fixed px = m(x * cell + cell / 2), py = m(y * cell + cell / 2);
                const Sample sm = sample(px, py);
                Fixed surface;
                const bool mountain = landGround(px, py, sm.height, sm.mountain, sm.roadDist) == Ground::Rock && sm.mountain > peakM(90);
                open[static_cast<size_t>(y) * gx + x] = !waterSurfaceOf(sm, surface) && !mountain;
            }
        const auto atCrossing = [&](Fixed x, Fixed y) {
            for (const Crossing& cr : crossings_)
                if (!cr.name.empty() && (Vec3{x, y, Fixed::zero()} - cr.pos).flat().lengthSq() < m(40) * m(40)) return true;
            return false;
        };
        for (int32_t y = 0; y < gy; ++y)
            for (int32_t x = 0; x < gx; ++x)
                for (int dir = 0; dir < 2; ++dir) {
                    const int32_t bx = x + (dir == 0), by = y + (dir == 1);
                    if (bx >= gx || by >= gy) continue;
                    bool river = false;
                    for (int64_t i = 1; i < 10 && !river; ++i) {
                        const Fixed px = m(x * cell + cell / 2 + (bx - x) * cell * i / 10), py = m(y * cell + cell / 2 + (by - y) * cell * i / 10);
                        const Sample sm = sample(px, py);
                        river = sm.riverDist < sm.riverHalfWidth && !sm.atFord && !atCrossing(px, py);
                    }
                    (dir == 0 ? riverEast : riverNorth)[static_cast<size_t>(y) * gx + x] = river;
                }
        for (int f = 0; f < kFactionCount; ++f) {
            std::vector<int32_t>& d = steps[static_cast<size_t>(f)];
            const Vec3& at = cities[static_cast<size_t>(f)].pos;
            std::vector<int32_t> queue{static_cast<int32_t>(at.y.floorToInt() / cell) * gx + static_cast<int32_t>(at.x.floorToInt() / cell)};
            d[static_cast<size_t>(queue.front())] = 0;
            for (size_t head = 0; head < queue.size(); ++head) {
                const int32_t cx = queue[head] % gx, cy = queue[head] / gx;
                constexpr int32_t kStep[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
                for (const auto& st : kStep) {
                    const int32_t x = cx + st[0], y = cy + st[1];
                    if (x < 0 || y < 0 || x >= gx || y >= gy) continue;
                    const size_t k = static_cast<size_t>(y) * gx + x;
                    const bool river = st[0] ? riverEast[static_cast<size_t>(cy) * gx + std::min(cx, x)] : riverNorth[static_cast<size_t>(std::min(cy, y)) * gx + cx];
                    if (d[k] >= 0 || !open[k] || river) continue;
                    d[k] = d[static_cast<size_t>(queue[head])] + 1;
                    queue.push_back(static_cast<int32_t>(k));
                }
            }
        }
    }
    constexpr int64_t kSharedPct = 130, kSharedField = 90;
    // away[i][f]: metres of marching from candidate i to lord f's seat; province[i]: a bit for each lord whose country it is in.
    std::vector<std::array<int64_t, kFactionCount>> away(candidates.size());
    std::vector<uint8_t> province(candidates.size(), 0), onIsle(candidates.size(), 0);
    for (size_t i = 0; i < candidates.size(); ++i) {
        const int32_t x = std::clamp(static_cast<int32_t>(candidates[i].pos.x.floorToInt() / cell), 0, gx - 1);
        const int32_t y = std::clamp(static_cast<int32_t>(candidates[i].pos.y.floorToInt() / cell), 0, gy - 1);
        int64_t nearest = INT64_MAX;
        for (int f = 0; f < kFactionCount; ++f) {
            const int32_t st = steps[static_cast<size_t>(f)][static_cast<size_t>(y) * gx + x];
            away[i][static_cast<size_t>(f)] = st >= 0 ? int64_t{st} * cell : (candidates[i].pos - cities[static_cast<size_t>(f)].pos).flat().length().floorToInt() * 3 / 2;
            nearest = std::min(nearest, away[i][static_cast<size_t>(f)]);
        }
        for (int f = 0; f < kFactionCount; ++f)
            if (away[i][static_cast<size_t>(f)] <= nearest * kSharedPct / 100 + kSharedField) province[i] = static_cast<uint8_t>(province[i] | (1u << f));
        onIsle[i] = (candidates[i].pos - seersIsle).flat().lengthSq() < kIsleClear * kIsleClear;
    }
    // The lord whose seat is nearest a site on foot.
    const auto realmAt = [&](size_t i) {
        int best = 0;
        for (int f = 1; f < kFactionCount; ++f)
            if (away[i][static_cast<size_t>(f)] < away[i][static_cast<size_t>(best)]) best = f;
        return best;
    };
    // Every lord's country is laid out alike, as the realms of Warlords are: besides his seat, kProvinceTowns walled
    // towns and kProvinceVillages villages lie nearer to him on foot than to any other lord, ten places a realm and
    // eighty in all. The towns come first where the land narrows (below), each counted for the realm it stands in;
    // then each realm in turn takes one more place, where the gap to its neighbours is widest (the better site first,
    // while there is room), so that no realm is served before another. A realm with no room left for walls takes a
    // village in a town's stead.
    size_t towns[kFactionCount] = {}, villages[kFactionCount] = {};
    const auto addVillage = [&](size_t i) {
        City v{"", candidates[i].pos, kVillageRadius, kNeutral, false};
        v.walled = false;
        chosen.push_back(v);
        keepClear(chosen.back());
    };
    for (size_t ni = 0; ni < narrows.size(); ++ni) {
        const Vec3& at = narrows[ni];
        size_t best = candidates.size();
        // (A pass lies high in the rock: its town stands at the foot of it, farther off than a ford's.)
        Fixed nearest = m(ni >= firstPass ? kPassReach : kNarrowsReach);
        for (size_t i = 0; i < candidates.size(); ++i) {
            if (!candidates[i].town || onIsle[i] || towns[realmAt(i)] >= kProvinceTowns || toWalls[i] - kTownRadius < m(kWalledGap)) continue;
            const Fixed d = (candidates[i].pos - at).flat().length();
            if (d < kTownRadius + m(kNarrowsBack) || d >= nearest) continue;
            nearest = d;
            best = i;
        }
        if (best == candidates.size()) continue;
        ++towns[realmAt(best)];
        addTown(best);
        chosen.back().realm = static_cast<uint8_t>(realmAt(best));
    }
    // The next place for a realm: in its country, where the gap to its neighbours is widest (the better site first);
    // and with no room left there, the nearest site to its seat that there is room for anywhere.
    const auto widest = [&](int realm, bool town) {
        size_t best = candidates.size(), nearest = candidates.size();
        Fixed most = -m(100000);
        for (size_t i = 0; i < candidates.size(); ++i) {
            if (onIsle[i]) continue;
            Fixed gap;
            if (town) {
                if (!candidates[i].town || toWalls[i] - kTownRadius < m(kWalledGap)) continue;
                gap = min(toWalls[i] - kTownRadius, m(kMaxWallGap));
            } else {
                if (toWalls[i] - kVillageRadius < m(kVillageFromWalls) || toAny[i] - kVillageRadius < m(kVillageGap)) continue;
                gap = min(toAny[i] - kVillageRadius, m(kMaxVillageGap));
            }
            if (nearest == candidates.size() || away[i][static_cast<size_t>(realm)] < away[nearest][static_cast<size_t>(realm)]) nearest = i;
            if (!(province[i] >> realm & 1)) continue;
            if (gap >= most && (gap > most || best == candidates.size())) {
                most = gap;
                best = i;
            }
        }
        return best != candidates.size() ? best : nearest;
    };
    for (size_t round = 0; round < kProvinceTowns; ++round)
        for (int f = 0; f < kFactionCount; ++f) {
            if (towns[f] >= kProvinceTowns) continue;
            const size_t best = widest(f, true);
            if (best == candidates.size()) continue;
            ++towns[f];
            addTown(best);
            chosen.back().realm = static_cast<uint8_t>(f);
        }
    // The Isle of the Seer: one fishing village, the best site it has, counted among the villages of the lord whose
    // seat is nearest over the water (his one place beyond the sea).
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (!onIsle[i] || toAny[i] - kVillageRadius < m(kVillageGap)) continue;
        int nearest = 0;
        for (int f = 1; f < kFactionCount; ++f)
            if ((candidates[i].pos - cities[static_cast<size_t>(f)].pos).flat().lengthSq() < (candidates[i].pos - cities[static_cast<size_t>(nearest)].pos).flat().lengthSq()) nearest = f;
        ++villages[nearest];
        addVillage(i);
        chosen.back().realm = static_cast<uint8_t>(nearest);
        break;
    }
    // (A village for each town a realm had no room for, so that every realm has its ten places.)
    for (size_t round = 0; round < kProvinceTowns + kProvinceVillages; ++round)
        for (int f = 0; f < kFactionCount; ++f) {
            if (towns[f] + villages[f] >= kProvinceTowns + kProvinceVillages) continue;
            const size_t best = widest(f, false);
            if (best == candidates.size()) continue;
            ++villages[f];
            addVillage(best);
            chosen.back().realm = static_cast<uint8_t>(f);
        }
    for (size_t i = kFactionCount; i < chosen.size(); ++i) chosen[i].name = kCityNames[(i - kFactionCount) % kCityNameCount];
    cities_ = std::move(chosen);
}

Fixed Continent::isleDistance(size_t i, Fixed x, Fixed y) const {
    const Isle& isle = isles_[i];
    const uint64_t seed = noise::nextSeed(seed_ ^ (0x151E + i * 211));
    if (isle.wander == Fixed::zero()) return shoreDistance(seed, isle.area, x, y);
    // A spit: along its axis t in [-1, 1]; its middle line swings sideways, its width swells and thins, and it
    // fans out at both roots, where it meets the isle and the shore.
    const Area& a = isle.area;
    const bool alongX = a.rx >= a.ry;
    const Fixed half = alongX ? a.rx : a.ry, thin = alongX ? a.ry : a.rx;
    const Fixed along = (alongX ? x - a.centre.x : y - a.centre.y), across = (alongX ? y - a.centre.y : x - a.centre.x);
    const Fixed t = along / half;
    if (abs(t) > r(3, 2)) return abs(t);
    const int64_t bend = std::max<int64_t>(30, half.floorToInt() * 2 / 3), swell = std::max<int64_t>(12, half.floorToInt() / 3);
    const Fixed sway = (noise::fbm(seed, along, Fixed::zero(), bend) - r(1, 2)) * 2 * isle.wander;
    const Fixed width = thin * clamp(r(3, 5) + (noise::fbm(seed ^ 0x5A1, along, Fixed::zero(), swell) - r(1, 2)) * r(16, 5), r(7, 20), r(6, 5));
    const Fixed root = Fixed::one() + (noise::smoothstep(r(1, 2), Fixed::one(), abs(t))) * r(3, 2);
    const Fixed lateral = (across - sway) / max(width * root, m(2));
    // Ragged edges: the same fine warp as a shore.
    const Fixed ragged = (noise::fbm(seed ^ 0x77, x, y, std::max<int64_t>(6, thin.floorToInt())) - r(1, 2)) * r(2, 5);
    return sqrt(t * t + lateral * lateral) + ragged;
}

std::vector<Continent::Area> Continent::isles() const {
    std::vector<Area> out;
    for (const Isle& isle : isles_) out.push_back(isle.area);
    return out;
}

std::vector<Vec3> Continent::isleWalk() const {
    std::vector<Vec3> out;
    for (size_t i = 0; i < isles_.size(); ++i) {
        const Isle& isle = isles_[i];
        if (!isle.walked) continue;
        const Area& a = isle.area;
        const bool alongX = a.rx >= a.ry;
        const int64_t half = (alongX ? a.rx : a.ry).floorToInt();
        // Every dry point of the isle on a 4 m grid about its middle line (a spit wanders off it).
        const int64_t side = isle.wander == Fixed::zero() ? 0 : isle.wander.floorToInt() + (alongX ? a.ry : a.rx).floorToInt();
        for (int64_t t = -half; t <= half; t += 4)
            for (int64_t o = -side; o <= side; o += 4) {
                const Vec3 p = a.centre + Vec3{alongX ? m(t) : m(o), alongX ? m(o) : m(t), Fixed::zero()};
                Fixed surface;
                if (isleDistance(i, p.x, p.y) < Fixed::one() && !waterSurface(p.x, p.y, surface)) out.push_back({p.x, p.y, Fixed::zero()});
            }
    }
    return out;
}

std::vector<uint8_t> Continent::walkableCells() const {
    // As Conquest::initTerrain has them: water (but a bridge, or land along
    // an isle's middle) and mountain are closed to walkers. Rivers are left
    // open between cells: they are crossed at the fords and bridges.
    constexpr int64_t cell = Conquest::kCell;
    const int32_t nx = static_cast<int32_t>(kWidth / cell), ny = static_cast<int32_t>(kHeight / cell);
    std::vector<uint8_t> open(static_cast<size_t>(nx) * ny, 0), reached(open.size(), 0);
    for (int32_t y = 0; y < ny; ++y)
        for (int32_t x = 0; x < nx; ++x) {
            const Fixed px = m(x * cell + cell / 2), py = m(y * cell + cell / 2);
            const Sample s = sample(px, py);
            Fixed surface, deck;
            const bool wet = waterSurfaceOf(s, surface) && !onBridge(px, py, deck);
            const bool mountain = landGround(px, py, s.height, s.mountain, s.roadDist) == Ground::Rock && s.mountain > peakM(90);
            open[static_cast<size_t>(y) * nx + x] = !wet && !mountain;
        }
    for (const Vec3& p : isleWalk()) open[static_cast<size_t>(p.y.floorToInt() / cell) * nx + p.x.floorToInt() / cell] = 1;
    std::vector<int32_t> queue;
    for (const City& c : cities_) {
        const int32_t k = static_cast<int32_t>(c.pos.y.floorToInt() / cell) * nx + static_cast<int32_t>(c.pos.x.floorToInt() / cell);
        if (!reached[static_cast<size_t>(k)]) queue.push_back(k);
        reached[static_cast<size_t>(k)] = 1;
    }
    for (size_t head = 0; head < queue.size(); ++head) {
        const int32_t cx = queue[head] % nx, cy = queue[head] / nx;
        for (int32_t dy = -1; dy <= 1; ++dy)
            for (int32_t dx = -1; dx <= 1; ++dx) {
                const int32_t x = cx + dx, y = cy + dy;
                if (x < 0 || y < 0 || x >= nx || y >= ny) continue;
                const size_t k = static_cast<size_t>(y) * nx + x;
                if (reached[k] || !open[k]) continue;
                reached[k] = 1;
                queue.push_back(static_cast<int32_t>(k));
            }
    }
    return reached;
}

void Continent::placeSites() {
    const uint64_t sj = noise::nextSeed(seed_ ^ 0x5173);
    // Every site is reached on foot (a hero walks with his stack): on a
    // conquest cell joined to the towns by open ground, the mountains' by
    // their passes.
    const std::vector<uint8_t> walkable = walkableCells();
    const auto onFoot = [&](Fixed x, Fixed y) {
        const int64_t cx = x.floorToInt() / Conquest::kCell, cy = y.floorToInt() / Conquest::kCell, nx = kWidth / Conquest::kCell;
        return cx >= 0 && cy >= 0 && cx < nx && cy < kHeight / Conquest::kCell && walkable[static_cast<size_t>(cy * nx + cx)] != 0;
    };
    const auto farFrom = [&](const Vec3& p, Fixed fromCities, Fixed fromSites) {
        for (const City& c : cities_)
            if ((p - c.pos).flat().lengthSq() < fromCities * fromCities) return false;
        for (const Site& s : sites_)
            if ((p - s.pos).flat().lengthSq() < fromSites * fromSites) return false;
        return true;
    };
    // The best spot within `reach` of a point (twice and three times as far
    // if there is none: in the high mountains, the nearest reached on foot).
    const auto near = [&](const Vec3& at, int64_t reach, Fixed maxMountain, Vec3& out) {
        Fixed bestScore = m(1000000);
        for (int64_t wider = 1; wider <= 3 && bestScore == m(1000000); ++wider) {
            const int64_t far = reach * wider;
            for (int64_t dy = -far; dy <= far; dy += 10) {
                for (int64_t dx = -far; dx <= far; dx += 10) {
                    Sample c;
                    Fixed slope;
                    const Fixed x = at.x + m(dx), y = at.y + m(dy);
                    if (!onFoot(x, y) || !buildable(x, y, m(25), maxMountain, c, slope) || !farFrom({x, y, Fixed::zero()}, scaled(500), scaled(500)) ||
                        onSetPiece({x, y, Fixed::zero()}, m(70)))
                        continue;
                    const Fixed score = slope * scaledI(400) + sqrt(m(dx * dx + dy * dy));
                    if (score < bestScore) {
                        bestScore = score;
                        out = {x, y, c.height};
                    }
                }
            }
        }
        return bestScore < m(1000000);
    };
    // The two sages: one on the Isle of the Seer, one high in the Ironveil.
    Vec3 p;
    if (near(N(66, 893), scaledI(300), peakM(400), p)) sites_.push_back({Site::Kind::Sage, "The Seer's Tower", p});
    if (near(N(880, 560), scaledI(500), peakM(400), p)) sites_.push_back({Site::Kind::Sage, "The Hermit of the Peaks", p});
    // Four temples, one in each quarter of the land.
    const Vec3 temples[4] = {N(400, 800), N(650, 900), N(380, 300), N(650, 330)};
    for (int i = 0; i < 4; ++i)
        if (near(temples[i], scaledI(800), peakM(80), p)) sites_.push_back({Site::Kind::Temple, kTempleNames[i], p});

    // Ruins: in the wild places, away from cities and from each other.
    struct Candidate {
        Vec3 pos;
        Fixed score;
        int64_t order;
    };
    std::vector<Candidate> candidates;
    int64_t order = 0;
    const int64_t grid = scaledI(160);
    for (int64_t j = 0; j * grid < kHeight; ++j) {
        for (int64_t i = 0; i * grid < kWidth; ++i, ++order) {
            const Fixed x = m(i * grid + grid / 2) + (noise::lattice(sj, i, j) - r(1, 2)) * scaledI(100);
            const Fixed y = m(j * grid + grid / 2) + (noise::lattice(sj ^ 0x77, i, j) - r(1, 2)) * scaledI(100);
            Sample c;
            Fixed slope;
            if (fair_.holds(x, y, m(Site::kRuinPad + Site::kRuinPadBlend))) continue;  // (no ruin on the fair ground, nor its pad)
            if (!onFoot(x, y) || !buildable(x, y, m(25), peakM(150), c, slope) || slope > r(1, 3)) continue;
            Fixed score = noise::lattice(sj ^ 0x2A1, i, j);
            if (landGround(x, y, c.height, c.mountain, c.roadDist) == Ground::Forest) score += r(1, 2);
            if (c.mountain > peakM(15)) score += r(2, 5);
            if (c.roadDist > scaled(300)) score += r(3, 10);
            candidates.push_back({{x, y, c.height}, score, order});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.score != b.score ? a.score > b.score : a.order < b.order;
    });
    // The abbey's ruins on Abbey Isle in the Heartmere, reached by the Spit.
    {
        const Vec3 at = isles_.front().area.centre;
        sites_.push_back({Site::Kind::Ruin, "The Drowned Abbey", {at.x, at.y, sample(at.x, at.y).height}});
    }
    // As far from the towns and each other as still leaves room for all of
    // them: the land is crowded since the map shrank to a third.
    constexpr size_t kRuins = 33;
    const size_t before = sites_.size();
    for (int64_t pull = 0; pull <= 8; ++pull) {
        sites_.resize(before);
        size_t ruins = 0;
        for (const Candidate& c : candidates) {
            if (ruins >= kRuins) break;
            if (!farFrom(c.pos, scaled(650 - pull * 40), scaled(950 - pull * 60)) || onSetPiece(c.pos, m(70))) continue;
            std::string name = std::string(kRuinAdjectives[ruins % 12]) + " " + kRuinNouns[(ruins * 7) % 11];
            sites_.push_back({Site::Kind::Ruin, std::move(name), c.pos});
            ++ruins;
        }
        if (ruins >= kRuins) break;
    }
}

uint64_t Continent::checksum() const {
    StateHasher h;
    for (const City& c : cities_) {
        h.addI64(c.pos.x.raw);
        h.addI64(c.pos.y.raw);
        h.addI64(c.pos.z.raw);
        h.addU64(c.owner);
    }
    for (const Site& s : sites_) {
        h.addU64(static_cast<uint64_t>(s.kind));
        h.addI64(s.pos.x.raw);
        h.addI64(s.pos.y.raw);
        h.addI64(s.pos.z.raw);
    }
    for (const River& rv : rivers_)
        for (const Vec3& p : rv.points) h.addI64(p.z.raw);
    for (const Crossing& cr : crossings_) {
        h.addU64(static_cast<uint64_t>(cr.kind));
        for (Fixed v : {cr.pos.x, cr.pos.y, cr.dir.x, cr.dir.y, cr.halfSpan, cr.halfWidth, cr.deck, cr.rampA, cr.rampB, cr.endA, cr.endB}) h.addI64(v.raw);
    }
    h.addU64(streams_.size());
    for (const River& st : streams_)
        for (const Vec3& p : st.points) {
            h.addI64(p.x.raw);
            h.addI64(p.z.raw);
        }
    h.addU64(landmarks_.size());
    for (const Landmark& lm : landmarks_) {
        h.addU64(static_cast<uint64_t>(lm.kind));
        for (Fixed v : {lm.centre.x, lm.centre.y, lm.centre.z, lm.radius, lm.rise, lm.top}) h.addI64(v.raw);
        for (const Vec3& p : lm.line)
            for (Fixed v : {p.x, p.y, p.z}) h.addI64(v.raw);
        for (const Obstacle& o : lm.buildings)
            for (Fixed v : {o.pos.x, o.pos.y, o.pos.z, o.halfX, o.halfY, o.height}) h.addI64(v.raw);
    }
    return h.value();
}

// The baked relief, compiled in from engine/sim/data/illyria_relief.bin
// (generated by tools/terrainbake). Little-endian:
//   "ILRF", u32 version, i32 nx, ny, cell;
//   i16 delta[nx * ny] (dm the land was worn down or built up from the design),
//   i16 basin[nx * ny] (dm water level, INT16_MIN = none);
//   u32 streams; per stream u32 n, then n x {i32 x dm, i32 y dm, i16 surface dm, u16 half width cm}.
namespace data {
extern const unsigned char kRelief[];
extern const size_t kReliefSize;
}  // namespace data

void Continent::loadBakedRelief() {
    size_t at = 0;
    const auto u32 = [&] {
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) v |= static_cast<uint32_t>(data::kRelief[at++]) << (8 * k);
        return v;
    };
    const auto i32 = [&] { return static_cast<int32_t>(u32()); };
    const auto i16 = [&] {
        const uint16_t v = static_cast<uint16_t>(data::kRelief[at] | (data::kRelief[at + 1] << 8));
        at += 2;
        return static_cast<int16_t>(v);
    };
    if (data::kReliefSize < 20 || data::kRelief[0] != 'I' || data::kRelief[1] != 'L' || data::kRelief[2] != 'R' || data::kRelief[3] != 'F') return;
    at = 4;
    if (u32() != 3) return;
    reliefNx_ = i32();
    reliefNy_ = i32();
    reliefCell_ = i32();
    const size_t n = static_cast<size_t>(reliefNx_) * reliefNy_;
    if (data::kReliefSize < at + n * 4 + 4) return;
    reliefDelta_.resize(n);
    reliefBasin_.resize(n);
    for (size_t i = 0; i < n; ++i) reliefDelta_[i] = i16();
    for (size_t i = 0; i < n; ++i) reliefBasin_[i] = i16();
    const uint32_t count = u32();
    for (uint32_t k = 0; k < count; ++k) {
        River st;
        const uint32_t points = u32();
        Fixed widest;
        for (uint32_t i = 0; i < points; ++i) {
            const int32_t xd = i32(), yd = i32();
            const int16_t surf = i16();
            const uint16_t hw = static_cast<uint16_t>(i16());
            st.points.push_back({Fixed::fromRatio(xd, 10), Fixed::fromRatio(yd, 10), Fixed::fromRatio(surf, 10)});
            st.widths.push_back(Fixed::fromRatio(hw, 100));
            widest = max(widest, st.widths.back());
        }
        // No creek runs over the fair ground (one bank would have it and the other not): it ends where it comes to it,
        // its gully's width short.
        for (size_t i = 0; i < st.points.size(); ++i)
            if (fair_.holds(st.points[i].x, st.points[i].y, m(44))) {
                st.points.resize(i);
                st.widths.resize(i);
                break;
            }
        st.halfWidth = widest;
        st.depth = widest / 3 + r(2, 5);
        for (size_t b = 0; b * River::kSpan + 1 < st.points.size(); ++b) {
            River::Box box{m(1000000), m(1000000), -m(1000000), -m(1000000)};
            const size_t end = std::min(st.points.size() - 1, (b + 1) * River::kSpan);
            for (size_t i = b * River::kSpan; i <= end; ++i) {
                box.minX = min(box.minX, st.points[i].x);
                box.minY = min(box.minY, st.points[i].y);
                box.maxX = max(box.maxX, st.points[i].x);
                box.maxY = max(box.maxY, st.points[i].y);
            }
            st.boxes.push_back(box);
        }
        if (st.points.size() >= 2) streams_.push_back(std::move(st));
    }
    // Bucket every box into the 256 m cells it may affect.
    bucketNx_ = static_cast<int32_t>(kWidth / kStreamBucket) + 1;
    bucketNy_ = static_cast<int32_t>(kHeight / kStreamBucket) + 1;
    streamBuckets_.assign(static_cast<size_t>(bucketNx_) * bucketNy_, {});
    for (uint32_t si = 0; si < streams_.size(); ++si) {
        const River& st = streams_[si];
        const Fixed reach = m(40) + st.halfWidth * 2 + m(1);
        for (uint32_t bi = 0; bi < st.boxes.size(); ++bi) {
            const River::Box& box = st.boxes[bi];
            const int64_t x0 = std::max<int64_t>(0, ((box.minX - reach) / kStreamBucket).floorToInt());
            const int64_t x1 = std::min<int64_t>(bucketNx_ - 1, ((box.maxX + reach) / kStreamBucket).floorToInt());
            const int64_t y0 = std::max<int64_t>(0, ((box.minY - reach) / kStreamBucket).floorToInt());
            const int64_t y1 = std::min<int64_t>(bucketNy_ - 1, ((box.maxY + reach) / kStreamBucket).floorToInt());
            for (int64_t by = y0; by <= y1; ++by)
                for (int64_t bx = x0; bx <= x1; ++bx) streamBuckets_[static_cast<size_t>(by * bucketNx_ + bx)].push_back({si, bi});
        }
    }
    baked_ = true;
}

}  // namespace illyria::sim
