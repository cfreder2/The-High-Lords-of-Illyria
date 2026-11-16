// King of the Hill's sites (mode_koth.h): the Ford's isle on the continent's own fair ground, and ground shaped round a
// flag on open country (sim::SiteGround): an isle in a shallow mere, a vale between two ridges, a ruin, a bridge over a
// long water with fords above and below it, a hilltop, a glade in a wood. Each is laid alike for every team (turned
// about the flag, or mirrored), so every start is the same way from the flag on foot. Integers and Fixed throughout:
// every peer lays the same ground. Also the footbridge rule's check (wideWay).
#include <algorithm>
#include <array>
#include <cstdio>

#include "illyria/game/battle.h"
#include "illyria/game/mode_koth.h"
#include "illyria/sim/nav.h"

namespace illyria::game {

using sim::Fixed;
using sim::Ground;
using sim::SiteGround;
using sim::Vec3;

namespace {

Fixed m(int64_t metres) { return Fixed::fromInt(metres); }

constexpr int32_t kSiteRadius = 140;  // the made ground round the flag (SiteGround::radius)
constexpr int32_t kSiteMargin = 32;   // ... and the ground over which it eases back into the land (SiteGround::margin)
constexpr int32_t kStartM = 95;       // each start this far from the flag
// A site keeps this far from a town's walls, a bridge, a ruin or a temple and a landmark, for its ground and its margin.
constexpr int64_t kKeepClear = kSiteRadius + kSiteMargin + 8;

// Exact turns in thousandths, by the quarter of a right angle (15 degrees): cos and sin of k * 15.
constexpr int32_t kCos[24] = {1000, 966, 866, 707, 500, 259, 0, -259, -500, -707, -866, -966, -1000, -966, -866, -707, -500, -259, 0, 259, 500, 707, 866, 966};
int32_t cosOf(int k) { return kCos[((k % 24) + 24) % 24]; }
int32_t sinOf(int k) { return cosOf(k - 6); }
// (x, y) metres turned by k * 15 degrees.
std::array<int32_t, 2> turn(int32_t x, int32_t y, int k) { return {(x * cosOf(k) - y * sinOf(k)) / 1000, (x * sinOf(k) + y * cosOf(k)) / 1000}; }
SiteGround::Image turnImage(int k) { return {cosOf(k), -sinOf(k), sinOf(k), cosOf(k)}; }

// The images of a site for `teams` teams: turns of a whole round over the teams (2: a half turn, 3: a third, 4: a
// quarter), or for the long sites (the vale, the bridge) the mirrors across and along the line.
std::vector<SiteGround::Image> turns(int teams) {
    std::vector<SiteGround::Image> out;
    for (int t = 0; t < teams; ++t) out.push_back(turnImage(t * 24 / teams));
    return out;
}
std::vector<SiteGround::Image> mirrors() { return {{1000, 0, 0, 1000}, {-1000, 0, 0, 1000}, {1000, 0, 0, -1000}, {-1000, 0, 0, -1000}}; }

// Where team t starts (in fifteen-degree steps from east): as capture the flag places its flags (mode_ctf.cpp startOf):
// west and east; west, north-east and south-east; south-west, north-east, north-west and south-east.
int startStep(int teams, int t) {
    static constexpr int kTwo[2] = {12, 0}, kThree[3] = {12, 4, 20}, kFour[4] = {15, 3, 9, 21};
    return teams == 2 ? kTwo[t % 2] : teams == 3 ? kThree[t % 3] : kFour[t % 4];
}

SiteGround::Shape disc(int32_t x, int32_t y, int32_t r, int32_t ragged = 0) {
    SiteGround::Shape s;
    s.x = x, s.y = y, s.rx = r, s.ry = r, s.ragged = ragged;
    return s;
}
SiteGround::Shape oval(int32_t x, int32_t y, int32_t rx, int32_t ry, int k = 0, int32_t ragged = 0, bool box = false) {
    SiteGround::Shape s;
    s.x = x, s.y = y, s.rx = rx, s.ry = ry, s.dx = cosOf(k), s.dy = sinOf(k), s.ragged = ragged, s.box = box;
    return s;
}
// The way in from team 0's start (at step `k`), kept open: the start's own ground cleared, and a lane of clearings.
void clearStart(SiteGround& g, int k, int32_t from = kStartM - 30, int32_t to = kStartM + 40, int32_t r = 26) {
    for (int32_t d = from; d <= to; d += 20) {
        const auto p = turn(d, 0, k);
        g.clears.push_back({p[0], p[1], r});
    }
}

void hillGround(SiteGround& g, int teams) {
    // A broad hill, its top level and the flag on it; the rises from each start are long and open, with a copse on
    // either hand of each way up (the same copses at every start) and a few boulders on the slopes.
    g.images = turns(teams);
    g.reliefPct = 60;
    g.rises.push_back({disc(0, 0, 64, 6), 800, 24, false});
    const int k = startStep(teams, 0);
    for (int side : {-1, 1}) {
        const auto w = turn(66, side * 44, k);
        g.patches.push_back({oval(w[0], w[1], 20, 12, k + side * 3, 25), Ground::Forest});
    }
    for (const auto& [x, y] : {std::array<int32_t, 2>{36, 24}, {42, -18}, {30, -32}}) {
        const auto p = turn(x, y, k);
        g.stones.push_back({sim::Obstacle::Kind::Boulder, p[0], p[1], 140, 170});
    }
    g.clears.push_back({0, 0, 30});
    clearStart(g, k);
}

void gladeGround(SiteGround& g, int teams) {
    // A round clearing in a wood, the flag in the middle; from each start a ride 16 m wide runs through the wood into
    // it, and the wood between the rides hides men and stops arrows.
    g.images = turns(teams);
    g.reliefPct = 50;
    g.patches.push_back({disc(0, 0, 96, 10), Ground::Forest});
    g.patches.push_back({disc(0, 0, 30, 10), Ground::Plains});
    const int k = startStep(teams, 0);
    const auto ride = turn(66, 0, k);
    g.patches.push_back({oval(ride[0], ride[1], 46, 8, k, 0, true), Ground::Plains});
    for (int32_t d = 24; d <= 116; d += 8) {
        const auto p = turn(d, 0, k);
        g.clears.push_back({p[0], p[1], 9});
    }
    g.clears.push_back({0, 0, 32});
    clearStart(g, k);
}

void isleGround(SiteGround& g, int teams) {
    // A shallow mere 96 m across the middle, waded from every side, and an isle in it a metre and a half out of the
    // water with the flag on it; a copse on either hand of each start.
    g.images = turns(teams);
    g.reliefPct = 50;
    g.waterCm = -25;
    g.waters.push_back({disc(0, 0, 48, 10), 75, 9, false});
    g.rises.push_back({disc(0, 0, 19, 8), 150, 45, true});
    const int k = startStep(teams, 0);
    for (int side : {-1, 1}) {
        const auto w = turn(76, side * 54, k);
        g.patches.push_back({oval(w[0], w[1], 18, 24, k, 25), Ground::Forest});
    }
    g.clears.push_back({0, 0, 22});
    clearStart(g, k);
}

void valeGround(SiteGround& g, int teams) {
    // A vale running east and west, the flag on its floor; a ridge on either side, 9 m high and 40 m off, from whose
    // crests the floor is a bowshot down; a wood on each ridge's far slope. Two teams start at its two mouths, four at
    // the corners beyond the ridges (each over a ridge or round its end).
    g.images = teams == 2 ? turns(2) : mirrors();
    g.reliefPct = 40;
    g.rises.push_back({oval(0, 42, 128, 28, 0, 8), 900, 18, false});
    g.rises.push_back({oval(0, 0, 160, 18, 0, 0), -120, 30, false});  // the floor, a little hollowed
    g.patches.push_back({oval(24, 70, 46, 10, 0, 25), Ground::Forest});
    g.clears.push_back({0, 0, 28});
    clearStart(g, startStep(teams, 0));
}

void ruinGround(SiteGround& g, int teams) {
    // A ruined round keep: a ring of broken walls 27 m out, twelve sides of them, the side facing each start fallen
    // (a breach 12 m wide) and the others cracked through (a man's gap) and of uneven height; inside, the stump of an
    // inner hall's wall and a pillar on each start's side, cover from arrows; rubble outside, and an outer ring of
    // stones 44 m out.
    g.images = turns(teams);
    g.reliefPct = 50;
    const int k0 = startStep(teams, 0), offset = teams == 4 ? 1 : 0;  // (four teams: the sides' middles on the diagonals)
    constexpr int32_t kRing = 27;
    for (int s = 0; s < 12; ++s) {
        const int k = offset + s * 2;  // the side's middle, in fifteen-degree steps
        bool breach = false;
        for (int t = 0; t < teams; ++t) breach = breach || ((k - startStep(teams, t)) % 24 + 24) % 24 == 0;
        if (breach) continue;
        const auto a = turn(kRing, 0, k - 1), b = turn(kRing, 0, k + 1);
        // Cracked through near its middle; the halves of different heights.
        const int32_t gx = (a[0] + b[0]) / 2, gy = (a[1] + b[1]) / 2;
        const int32_t ex = (b[0] - a[0]) / 6, ey = (b[1] - a[1]) / 6;
        const int32_t tall = s % 2 ? 260 : 180;
        g.walls.push_back({a[0], a[1], gx - ex / 2, gy - ey / 2, 100, tall});
        g.walls.push_back({gx + ex / 2, gy + ey / 2, b[0], b[1], 100, 410 - tall});
    }
    const auto h0 = turn(10, 3, k0), h1 = turn(10, 11, k0);
    g.walls.push_back({h0[0], h0[1], h1[0], h1[1], 80, 170});
    const auto p = turn(5, 11, k0);
    g.stones.push_back({sim::Obstacle::Kind::Pillar, p[0], p[1], 70, 520});
    for (int s = 0; s < 4; ++s) {
        const auto r = turn(kRing + 7 + s % 2 * 4, 0, k0 + 3 + s * 2);
        g.stones.push_back({sim::Obstacle::Kind::Boulder, r[0], r[1], 90 + s * 15, 110});
    }
    for (int s = 0; s < 24; ++s) {
        if (s % 4 == 0 || s % 4 == 1) continue;
        const auto r = turn(44, 0, s);
        g.stones.push_back({sim::Obstacle::Kind::Rock, r[0], r[1], 90, 90});
    }
    g.clears.push_back({0, 0, 50});
    clearStart(g, k0);
}

void bridgeGround(SiteGround& g, int teams) {
    // A long water running north and south through the middle, 26 m wide and too deep to wade, with a stone bridge
    // 6 m wide across its middle and the flag on the bridge; 60 m above and below it a ford 18 m wide, and round its
    // ends dry land: nobody has to go over the bridge. Two teams start on its two banks, four at its corners.
    g.images = teams == 2 ? turns(2) : mirrors();
    g.reliefPct = 40;
    g.waterCm = -40;
    g.waters.push_back({oval(0, 0, 13, 140, 0, 4), 260, 5, false});
    g.waters.push_back({oval(0, 60, 22, 9, 0, 0, true), 60, 4, true});
    g.bridges.push_back({0, 0, 1000, 0, 13, 3, 120, 7});
    g.patches.push_back({oval(-50, 112, 24, 30, 0, 25), Ground::Forest});
    g.clears.push_back({0, 0, 26});
    g.clears.push_back({0, 60, 24});
    clearStart(g, startStep(teams, 0));
}

// A place on open ground for a made site: clear of the towns (their walls and houses stand on the ground) and of the
// Ford's fair ground, fieldable (no more than a fifth of it rock or bog), the flatter and the drier the better, and better
// with no bridge, ruin or temple on it (the site is laid over them, and they are not drawn: Battle::siteCovers). A river
// or a creek under it is filled; siteGround keeps the water only past its margin. The continent is crowded, towns every
// few hundred metres and rivers between them: there are few such places.
struct Anchor {
    Vec3 pos;
    int64_t score;
};
std::vector<Anchor> anchors(const sim::Continent& c) {
    std::vector<Anchor> out;
    const int64_t edge = 520;
    const Vec3 ford = c.fairGround().centre;
    for (int64_t y = edge; y <= sim::Continent::kHeight - edge; y += 40)
        for (int64_t x = edge; x <= sim::Continent::kWidth - edge; x += 40) {
            const Vec3 p{m(x), m(y), Fixed::zero()};
            const auto within = [&](const Vec3& q, Fixed gap) { return (q - p).flat().lengthSq() < gap * gap; };
            bool clear = !within(ford, c.fairGround().halfAcross + c.fairGround().blend + m(kKeepClear));
            for (const sim::Continent::City& city : c.cities()) clear = clear && !within(city.pos, city.radius + m(kKeepClear));
            if (!clear) continue;
            int64_t covered = 0;
            for (const sim::Continent::Crossing& cr : c.crossings()) covered += within(cr.pos, m(kKeepClear));
            for (const sim::Continent::Site& s : c.sites()) covered += within(s.pos, m(kKeepClear));
            for (const sim::Continent::Landmark& lm : c.landmarks()) covered += within(lm.centre, lm.radius + m(kKeepClear));
            Fixed lo = m(100000), hi = -m(100000);
            int samples = 0, rough = 0, wet = 0;
            for (int64_t dy = -kKeepClear; dy <= kKeepClear; dy += 16)
                for (int64_t dx = -kKeepClear; dx <= kKeepClear; dx += 16) {
                    if (dx * dx + dy * dy > kKeepClear * kKeepClear) continue;
                    const sim::Continent::Sample s = c.sample(m(x + dx), m(y + dy));
                    Fixed surface;
                    if (s.land < m(20)) clear = false;
                    const Ground g = c.landGround(m(x + dx), m(y + dy), s.height, s.mountain, s.roadDist);
                    ++samples;
                    rough += g == Ground::Rock || g == Ground::Swamp;
                    wet += c.waterSurfaceOf(s, surface) || s.streamDist < s.streamHalfWidth + m(4);
                    lo = min(lo, s.height);
                    hi = max(hi, s.height);
                }
            if (!clear || rough * 5 > samples) continue;
            out.push_back({{p.x, p.y, c.heightAt(p.x, p.y)}, (hi - lo).floorToInt() * 4 + rough * 400 / samples + wet * 400 / samples + covered * 60});
        }
    std::stable_sort(out.begin(), out.end(), [](const Anchor& a, const Anchor& b) { return a.score < b.score; });
    // Apart: each site's middle off the others' ground (their fields may overlap: one match is fought at a time).
    std::vector<Anchor> apart;
    for (const Anchor& a : out) {
        bool ok = true;
        for (const Anchor& b : apart) ok = ok && (a.pos - b.pos).flat().length() > m(kKeepClear + 60);
        if (ok) apart.push_back(a);
    }
    return apart;
}

std::string nearTown(const sim::Continent& c, const Vec3& p) {
    const sim::Continent::City* best = nullptr;
    for (const sim::Continent::City& city : c.cities())
        if (!best || (city.pos - p).flat().lengthSq() < (best->pos - p).flat().lengthSq()) best = &city;
    return best ? best->name : "the road";
}

// Whether a point of the region can be stood on by a column (no wall or deep water: rock and the shallows are slow, not
// closed), and its floor.
uint8_t openAt(const sim::Region& r, Fixed x, Fixed y, Fixed& z) {
    const Ground g = r.groundAt(x, y);
    Fixed deck;
    if (r.deckAt(x, y, deck)) {
        z = deck;
        return true;
    }
    if (g == Ground::DeepWater || sim::groundSpeed(g) <= Fixed::zero()) return false;
    for (uint32_t w : r.wallsAt(x, y)) {
        const sim::WallSeg& wl = r.walls()[w];
        const Vec3 p{x, y, Fixed::zero()}, ab = (wl.b - wl.a).flat();
        const Fixed len2 = ab.lengthSq();
        const Fixed s = len2 > Fixed::zero() ? clamp((p - wl.a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
        const Fixed keep = wl.halfThick + Fixed::fromRatio(2, 5);
        if ((p - (wl.a + ab * s)).flat().lengthSq() < keep * keep) return false;
    }
    z = r.terrain().heightAt(x, y);
    return true;
}

}  // namespace

const char* kothKindName(KothSite::Kind k) {
    switch (k) {
        case KothSite::Kind::Ford: return "ford";
        case KothSite::Kind::Isle: return "isle";
        case KothSite::Kind::Vale: return "vale";
        case KothSite::Kind::Ruin: return "ruin";
        case KothSite::Kind::Bridge: return "bridge";
        case KothSite::Kind::Hill: return "hill";
        case KothSite::Kind::Glade: return "glade";
    }
    return "site";
}

std::vector<KothSite> kothSites(const sim::Continent& c) {
    // (Read once for each continent: the search for open ground takes a moment.)
    static uint64_t cachedSeed = 0;
    static std::vector<KothSite> cached;
    if (!cached.empty() && cachedSeed == c.seed()) return cached;
    std::vector<KothSite> out;
    // The Ford: the continent's own fair ground, its isle in the ford, a river to wade or two timber bridges to go round by.
    {
        KothSite s;
        s.kind = KothSite::Kind::Ford;
        s.name = "Oakhaven Ford";
        s.ground = "An isle in the ford of a river; deep water above and below, a bridge up and down stream";
        s.centre = c.fairGround().centre;
        s.sides = 1 << 2;
        out.push_back(s);
    }
    struct Made {
        KothSite::Kind kind;
        const char* word;
        const char* ground;
        uint8_t sides;
    };
    static constexpr Made kMade[] = {
        {KothSite::Kind::Hill, "Hill", "A broad hill in open country, the flag on its level top", 1 << 2 | 1 << 3 | 1 << 4},
        {KothSite::Kind::Isle, "Mere", "An isle in a shallow mere, waded from every side", 1 << 2 | 1 << 3 | 1 << 4},
        {KothSite::Kind::Ruin, "Ruin", "A ruined round keep, breached on every side; walls stop arrows", 1 << 2 | 1 << 3 | 1 << 4},
        {KothSite::Kind::Vale, "Vale", "A vale between two ridges; the ridges look down on the flag", 1 << 2 | 1 << 4},
        {KothSite::Kind::Bridge, "Bridge", "A stone bridge over deep water, fords above and below it", 1 << 2 | 1 << 4},
        {KothSite::Kind::Glade, "Glade", "A clearing in a wood; rides lead in, the wood hides men", 1 << 2 | 1 << 3 | 1 << 4},
    };
    // Each on a place of its own while there are enough; else a place holds more than one (as the Tactics Lab's drills
    // share one field), each match fought on its own ground there.
    std::vector<Anchor> places = anchors(c);
    if (places.size() > 6) places.resize(6);
    for (size_t i = 0; i < sizeof kMade / sizeof kMade[0] && !places.empty(); ++i) {
        const Anchor& at = places[i % places.size()];
        KothSite s;
        s.kind = kMade[i].kind;
        s.name = std::string(kMade[i].word) + " by " + nearTown(c, at.pos);
        s.ground = kMade[i].ground;
        s.centre = at.pos;
        s.sides = kMade[i].sides;
        out.push_back(s);
    }
    cachedSeed = c.seed();
    cached = out;
    return out;
}

bool kothGround(const KothSite& s, int teams, SiteGround& out) {
    out = {};
    out.radius = kSiteRadius;
    out.margin = kSiteMargin;
    out.open = 80;
    switch (s.kind) {
        case KothSite::Kind::Ford: return false;
        case KothSite::Kind::Hill: hillGround(out, teams); break;
        case KothSite::Kind::Glade: gladeGround(out, teams); break;
        case KothSite::Kind::Isle: isleGround(out, teams); break;
        case KothSite::Kind::Vale: valeGround(out, teams); break;
        case KothSite::Kind::Ruin: ruinGround(out, teams); break;
        case KothSite::Kind::Bridge: bridgeGround(out, teams); break;
    }
    return true;
}

KothLayout kothLayout(const KothSite& s, int teams, const sim::Region& r) {
    KothLayout l;
    const Fixed mid = m(Battle::kTerrainCells * 4 / 2);
    Vec3 flag{mid, mid, Fixed::zero()};
    int32_t reach = kStartM;
    if (s.kind == KothSite::Kind::Ford) {
        flag = s.centre - r.origin();  // the isle's middle
        reach = 100;                   // on the green, short of the woods
    }
    Fixed deck;
    flag.z = r.deckAt(flag.x, flag.y, deck) ? deck : r.terrain().heightAt(flag.x, flag.y);
    l.flag = flag;
    for (int t = 0; t < teams && t < 4; ++t) {
        const int k = startStep(teams, t);
        const Vec3 p{flag.x + Fixed::fromRatio(static_cast<int64_t>(reach) * cosOf(k), 1000), flag.y + Fixed::fromRatio(static_cast<int64_t>(reach) * sinOf(k), 1000), Fixed::zero()};
        l.starts[static_cast<size_t>(t)] = {p.x, p.y, r.terrain().heightAt(p.x, p.y)};
    }
    return l;
}

bool kothMirrored(const KothSite& s, int teams, int start) {
    // (mirrors(): across and along take the first start, south-west, to the south-east and the north-west. The Ford's
    // fair ground is the continent's own mirror across the river: its east start is the west's image.)
    if (s.kind == KothSite::Kind::Ford) return start == 1;
    return teams == 4 && (s.kind == KothSite::Kind::Vale || s.kind == KothSite::Kind::Bridge) && (start == 2 || start == 3);
}

std::string kothSitesJson(const std::vector<KothSite>& sites) {
    std::string s = "[";
    char buf[512];
    for (size_t i = 0; i < sites.size(); ++i) {
        const KothSite& k = sites[i];
        std::string sides;
        for (int n = 2; n <= 4; ++n)
            if (k.takes(n)) sides += (sides.empty() ? "" : ",") + std::to_string(n);
        std::snprintf(buf, sizeof buf, "%s{\"i\":%zu,\"name\":\"%s\",\"kind\":\"%s\",\"ground\":\"%s\",\"sides\":[%s]}", i ? "," : "", i, k.name.c_str(),
                      kothKindName(k.kind), k.ground.c_str(), sides.c_str());
        s += buf;
    }
    return s + "]";
}

WideWays::WideWays(const sim::Region& r) {
    // The points a column can stand on, then those with nothing closed within kHalf of them.
    const int32_t size = r.terrain().cells() * static_cast<int32_t>(r.terrain().cellSize().floorToInt());
    n_ = size / kStep;
    const size_t count = static_cast<size_t>(n_) * static_cast<size_t>(n_);
    std::vector<uint8_t> open(count, 0);
    floor_.assign(count, Fixed::zero());
    for (int32_t j = 0; j < n_; ++j)
        for (int32_t i = 0; i < n_; ++i) open[static_cast<size_t>(j * n_ + i)] = openAt(r, m(i * kStep + 1), m(j * kStep + 1), floor_[static_cast<size_t>(j * n_ + i)]);
    std::vector<std::array<int32_t, 2>> disc;
    for (int32_t dy = -kHalf / kStep - 1; dy <= kHalf / kStep + 1; ++dy)
        for (int32_t dx = -kHalf / kStep - 1; dx <= kHalf / kStep + 1; ++dx)
            if ((dx * dx + dy * dy) * kStep * kStep < kHalf * kHalf) disc.push_back({dx, dy});
    wide_.assign(count, 0);
    for (int32_t j = 0; j < n_; ++j)
        for (int32_t i = 0; i < n_; ++i) {
            bool ok = open[static_cast<size_t>(j * n_ + i)] != 0;
            for (size_t k = 0; k < disc.size() && ok; ++k) {
                const int32_t x = i + disc[k][0], y = j + disc[k][1];
                ok = x >= 0 && y >= 0 && x < n_ && y < n_ && open[static_cast<size_t>(y * n_ + x)];
            }
            wide_[static_cast<size_t>(j * n_ + i)] = ok;
        }
}

bool WideWays::reaches(const Vec3& from, const Vec3& to, int32_t arriveM) const {

    // From the nearest wide point to `from` (within 20 m), walked to any within arriveM of `to`, no step up or down
    // steeper than about 37 degrees.
    const auto cellOf = [&](Fixed v) { return std::clamp(static_cast<int32_t>(v.floorToInt()) / kStep, 0, n_ - 1); };
    int32_t start = -1;
    {
        const int32_t ci = cellOf(from.x), cj = cellOf(from.y);
        int64_t best = INT64_MAX;
        for (int32_t dj = -10; dj <= 10; ++dj)
            for (int32_t di = -10; di <= 10; ++di) {
                const int32_t i = ci + di, j = cj + dj;
                if (i < 0 || j < 0 || i >= n_ || j >= n_ || !wide_[static_cast<size_t>(j * n_ + i)]) continue;
                const int64_t d = static_cast<int64_t>(di) * di + static_cast<int64_t>(dj) * dj;
                if (d < best) best = d, start = j * n_ + i;
            }
    }
    if (start < 0) return false;
    std::vector<uint8_t> seen(wide_.size(), 0);
    std::vector<int32_t> queue{start};
    seen[static_cast<size_t>(start)] = 1;
    const Fixed arrive2 = m(arriveM) * m(arriveM), climb = Fixed::fromRatio(3, 2);
    static constexpr int kSteps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (size_t head = 0; head < queue.size(); ++head) {
        const int32_t i = queue[head] % n_, j = queue[head] / n_;
        const Vec3 p{m(i * kStep + 1), m(j * kStep + 1), Fixed::zero()};
        if ((p - to).flat().lengthSq() <= arrive2) return true;
        for (const auto& d : kSteps) {
            const int32_t x = i + d[0], y = j + d[1];
            if (x < 0 || y < 0 || x >= n_ || y >= n_) continue;
            const size_t k = static_cast<size_t>(y * n_ + x);
            if (seen[k] || !wide_[k] || abs(floor_[k] - floor_[static_cast<size_t>(queue[head])]) > climb) continue;
            seen[k] = 1;
            queue.push_back(y * n_ + x);
        }
    }
    return false;
}

}  // namespace illyria::game
