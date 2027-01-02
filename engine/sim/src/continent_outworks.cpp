// Outworks and timber (docs/MAP.md, "Outworks"; docs/GAME_DESIGN.md, "Outworks and timber"). Some castles, not all, and
// fairly: every realm's seat and one walled town of its country (the first drafted for it: the one at its crossing or pass,
// if it has one) have a ditch dug round their walls, a bank thrown up inside it with a low palisade along its lip, a belt of
// abatis before it across the approaches, watchtowers on the bank beside the causeways, and an engine on a gate tower (two at
// a seat). A ditch holds water (a moat) where the town stands low by a river or lake on level ground. Every other walled town
// has a watchtower beside its road before the gate, and every village one at the end of its lane.
//
// Everything here is the continent's own fixed-point plan, the same on every machine; the land is cut by carve
// (City::outworksAt), and the works are handed to the battle's Region as they stand.
#include <algorithm>

#include "continent_shapes.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/noise.h"

namespace illyria::sim {

using namespace continent_shapes;

namespace {

// From the outermost stone of the walls (a corner tower's face): the bank begins kBankFrom out, the ditch kDitchFrom out,
// kDitchWide across, kDitchDepth deep with sides kDitchSide wide; the bank stands kBankRise.
constexpr Fixed kBankFrom = Fixed::fromInt(3), kDitchFrom = Fixed::fromInt(10), kDitchWide = Fixed::fromInt(8);
constexpr Fixed kDitchDepth = Fixed::fromRatio(12, 5), kDitchSide = Fixed::fromRatio(5, 2), kBankRise = Fixed::fromRatio(6, 5);
// The palisade stands on the bank's lip, this far inside the ditch's edge; the abatis this far beyond the ditch, across the
// approaches within kAbatisArc (a cosine: 75 degrees) of a door's way out.
constexpr Fixed kPalisadeIn = Fixed::fromRatio(4, 5), kAbatisOut = Fixed::fromRatio(11, 2);
constexpr Fixed kAbatisArc = Fixed::fromRatio(26, 100);
constexpr Fixed kPalisadeRun = Fixed::fromInt(6), kAbatisRun = Fixed::fromInt(5);
// A causeway: a door's is this half wide; a road's its own half width and this much more.
constexpr Fixed kDoorCauseway = Fixed::fromInt(5), kRoadCausewayMore = Fixed::fromInt(3);
// The way toward a crossing near the walls is left open this far either side.
constexpr Fixed kCrossingClear = Fixed::fromInt(25);
// A moat: the town within this of a river's or a lake's water, on a ring no more uneven than this.
constexpr Fixed kMoatNear = Fixed::fromInt(160), kMoatLevel = Fixed::fromRatio(6, 5);
// The works' strength (hit points) and size.
constexpr int32_t kPalisadeHp = 500, kAbatisHp = 400, kTowerHp = 280, kEngineHp = 260;  // (a watchtower: one good stone)
// The barrier: beams and stakes across a causeway at the palisade's line. Its holder's men lift the bar and pass; nobody
// else does until it is down (World::workBars): two stones, or a minute or two of axes under the towers' bows (six men
// had one down in 109 s: tests/test_outworks.cpp), or the palisade beside it climbed.
constexpr int32_t kBarrierHp = 600;
constexpr Fixed kBarrierHeight = Fixed::fromRatio(8, 5), kBarrierHalf = Fixed::fromRatio(3, 5), kBarrierLap = Fixed::fromRatio(3, 2);
// A causeway wider than this (half its width) is a crossing's open ground, not a road's or a door's: it has no barrier.
constexpr Fixed kBarrierMost = Fixed::fromInt(9);
constexpr Fixed kPalisadeHeight = Fixed::fromRatio(13, 10), kAbatisHeight = Fixed::fromRatio(8, 5);
constexpr Fixed kTowerPlatform = Fixed::fromInt(6), kTowerHalf = Fixed::fromRatio(3, 2);

Vec3 radial(Fixed a) { return {cos(a), sin(a), Fixed::zero()}; }

}  // namespace

bool Ditch::causeway(Fixed x, Fixed y) const {
    const Vec3 p{x - centre.x, y - centre.y, Fixed::zero()};
    for (const Vec3& c : causeways) {
        if (p.x * c.x + p.y * c.y <= Fixed::zero()) continue;
        if (abs(p.x * c.y - p.y * c.x) < c.z) return true;
    }
    return false;
}

bool Ditch::holds(Fixed x, Fixed y) const {
    const Fixed dx = x - centre.x, dy = y - centre.y;
    if (abs(dx) > outer || abs(dy) > outer) return false;
    const Fixed d2 = dx * dx + dy * dy;
    return d2 >= inner * inner && d2 <= outer * outer && !causeway(x, y);
}

Fixed Continent::City::outworksAt(Fixed x, Fixed y, Fixed land) const {
    if (!fortified()) return land;
    const Fixed dx = x - ditch.centre.x, dy = y - ditch.centre.y;
    const Fixed reach = ditch.outer + Fixed::one();
    if (abs(dx) > reach || abs(dy) > reach) return land;
    const Fixed d = sqrt(dx * dx + dy * dy);
    if (d < ditch.bankIn || d > reach) return land;
    // The bank: up over its first 3 m, level to the ditch's lip.
    const Fixed bank = bankRise * noise::smoothstep(ditch.bankIn, ditch.bankIn + m(3), d) * (Fixed::one() - noise::smoothstep(ditch.inner - r(1, 2), ditch.inner + r(1, 2), d));
    if (ditch.causeway(x, y)) return land + bank;
    // The cut: sloping sides, a level bottom.
    const Fixed cut = noise::smoothstep(ditch.inner - r(1, 2), ditch.inner + kDitchSide, d) * (Fixed::one() - noise::smoothstep(ditch.outer - kDitchSide, ditch.outer + r(1, 2), d));
    if (ditch.wet) return min(land + bank, land + (moatBed - land) * cut);
    return land + bank - ditchDepth * cut;
}

void Continent::planOutworks() {
    fortified_.clear();
    const uint64_t sw = noise::nextSeed(seed_ ^ 0x0B7E0);
    // Fair: each realm's seat, and the first walled town drafted for it.
    std::vector<uint8_t> chosen(cities_.size(), 0), townTaken(kFactionCount, 0);
    for (size_t ci = 0; ci < cities_.size(); ++ci) {
        const City& c = cities_[ci];
        if (!c.walled || c.realm >= kFactionCount || c.castle.rings.empty()) continue;
        if (c.capital) chosen[ci] = 1;
        else if (!townTaken[c.realm]) chosen[ci] = townTaken[c.realm] = 1;
    }
    for (size_t ci = 0; ci < cities_.size(); ++ci) {
        City& city = cities_[ci];
        city.works.clear();
        const Vec3 c = city.pos;
        const Castle& k = city.castle;
        const auto ground = [&](const Vec3& p) { return Vec3{p.x, p.y, sample(p.x, p.y).height}; };
        const auto tower = [&](const Vec3& at, const Vec3& out, int32_t ring, uint8_t variant) {
            Work w;
            w.kind = Work::Kind::Watchtower;
            w.a = w.b = at;
            w.halfThick = kTowerHalf;
            w.height = kTowerPlatform;
            w.out = out;
            w.maxHp = kTowerHp;
            w.ring = ring;
            w.variant = variant;
            city.works.push_back(w);
        };
        const auto clearOfHouses = [&](const Vec3& p, Fixed room) {
            for (const Castle::House& h : k.houses)
                if ((h.pos - p).flat().length() < max(h.halfX, h.halfY) + room) return false;
            return (k.keep - p).flat().length() > k.keepHalf * 3 / 2 + room;
        };
        const auto dry = [&](const Vec3& p) {
            Fixed surface;
            const Sample s = sample(p.x, p.y);
            return !waterSurfaceOf(s, surface) && s.riverDist > s.riverHalfWidth + m(8);
        };
        if (!city.walled) {
            // A village: a watchtower at the end of its lane, beside it, clear of the houses.
            const Vec3 toward = k.keepAxis, side{-toward.y, toward.x, Fixed::zero()};
            for (const Fixed s : {m(7), -m(7), m(11), -m(11)}) {
                const Vec3 p = c + toward * (city.radius - m(3)) + side * s;
                if (!clearOfHouses(p, m(3)) || !dry(p)) continue;
                tower(ground(p), toward, -1, static_cast<uint8_t>(ci & 3));
                break;
            }
            continue;
        }
        if (k.rings.empty()) continue;
        const Castle::Ring& ring = k.rings.front();
        const size_t nc = ring.corners.size();
        // The doors' ways out.
        std::vector<Vec3> doors, doorMids;
        for (const size_t e : {ring.gateEdge, ring.gateEdge2}) {
            if (e == Castle::Ring::kNoEdge) continue;
            const Vec3 mid = (ring.corners[e] + ring.corners[(e + 1) % nc]) * r(1, 2);
            doors.push_back(unitFlat(mid - c));
            doorMids.push_back(mid);
        }
        if (!chosen[ci]) {
            // An ordinary walled town: a watchtower beside its road before the gate.
            const Vec3 out = doors.front(), side{-out.y, out.x, Fixed::zero()};
            for (const Fixed s : {m(8), -m(8)}) {
                const Vec3 p = doorMids.front() + out * m(16) + side * s;
                if (!dry(p)) continue;
                tower(ground(p), out, 0, static_cast<uint8_t>(ci & 3));
                break;
            }
            continue;
        }
        // The outworks: the ditch round the outermost stone (a corner tower's face), the bank inside it.
        Fixed reach;
        for (const Vec3& q : ring.corners) reach = max(reach, (q - c).flat().length());
        for (const Castle::Tower& t : k.towers) reach = max(reach, (t.pos - c).flat().length() + t.radius);
        Ditch& d = city.ditch;
        d.centre = c;
        d.bankIn = reach + kBankFrom;
        d.inner = reach + kDitchFrom;
        d.outer = d.inner + kDitchWide;
        d.causeways.clear();
        for (const Vec3& out : doors) d.causeways.push_back({out.x, out.y, kDoorCauseway});
        // Every road that crosses the ditch's line crosses it on a causeway.
        const Fixed mid = (d.inner + d.outer) / 2;
        for (const Polyline& road : roads_) {
            for (size_t si = 0; si + 1 < road.points.size(); ++si) {
                const Fixed da = (road.points[si] - c).flat().length(), db = (road.points[si + 1] - c).flat().length();
                if ((da < mid) == (db < mid)) continue;
                const Fixed t = (mid - da) / (db - da);
                const Vec3 at = road.points[si] + (road.points[si + 1] - road.points[si]) * t;
                const Vec3 out = unitFlat(at - c);
                d.causeways.push_back({out.x, out.y, road.widthAt(si, t) + kRoadCausewayMore});
            }
        }
        // A crossing near the walls keeps its way open: the ground toward it is not dug, staked or felled (a ford's
        // riders and wheels come up from the water off any road).
        for (const Crossing& cr : crossings_) {
            const Fixed far = (cr.pos - c).flat().length();
            if (far > d.outer + kCrossingClear * 3 || far < m(1)) continue;
            const Vec3 out = unitFlat(cr.pos - c);
            d.causeways.push_back({out.x, out.y, kCrossingClear});
        }
        city.ditchDepth = kDitchDepth;
        city.bankRise = kBankRise;
        // A moat where the land allows: near a river's or a lake's water, on a level ring, every point of it dry land now.
        {
            Fixed lo = m(100000), hi = -m(100000);
            bool dryRing = true;
            for (int i = 0; i < 24; ++i) {
                const Vec3 p = c + radial(kTwoPi * i / 24) * mid;
                const Sample s = sample(p.x, p.y);
                lo = min(lo, s.height);
                hi = max(hi, s.height);
                dryRing = dryRing && dry(p);
            }
            const Sample at = sample(c.x, c.y);
            const bool nearWater = at.riverDist < at.riverHalfWidth + city.radius + kMoatNear || at.inLake;
            d.wet = dryRing && nearWater && hi - lo <= kMoatLevel;
            city.moatBed = lo - kDitchDepth;
        }
        fortified_.push_back(ci);
        const int32_t outer = 0;  // the ring whose holder holds them: the outer one
        // The palisade along the bank's lip, in runs, broken at every causeway (and where the water comes near).
        {
            const Fixed pr = d.inner - kPalisadeIn;
            const int64_t n = std::max<int64_t>(8, (kTwoPi * pr / kPalisadeRun).floorToInt());
            for (int64_t i = 0; i < n; ++i) {
                const Fixed a0 = kTwoPi * i / n, a1 = kTwoPi * (i + 1) / n;
                const Vec3 p0 = c + radial(a0) * pr, p1 = c + radial(a1) * pr, pm = c + radial((a0 + a1) / 2) * pr;
                if (d.causeway(p0.x, p0.y) || d.causeway(p1.x, p1.y) || d.causeway(pm.x, pm.y) || !dry(pm)) continue;
                Work w;
                w.kind = Work::Kind::Palisade;
                w.a = ground(p0);
                w.b = ground(p1);
                w.halfThick = r(3, 10);
                w.height = kPalisadeHeight;
                w.out = radial((a0 + a1) / 2);
                w.maxHp = kPalisadeHp;
                w.ring = outer;
                w.variant = static_cast<uint8_t>(noise::lattice(sw, static_cast<int64_t>(ci), i).raw & 0xFF);
                city.works.push_back(w);
            }
        }
        // The abatis: a belt of felled trees beyond the ditch across each door's approach, the causeways left open.
        {
            const Fixed ar = d.outer + kAbatisOut;
            const int64_t n = std::max<int64_t>(8, (kTwoPi * ar / kAbatisRun).floorToInt());
            for (int64_t i = 0; i < n; ++i) {
                const Fixed a0 = kTwoPi * i / n, a1 = kTwoPi * (i + 1) / n;
                const Vec3 dir = radial((a0 + a1) / 2);
                bool facing = false;
                for (const Vec3& out : doors) facing = facing || dir.dot(out) > kAbatisArc;
                if (!facing) continue;
                const Vec3 p0 = c + radial(a0) * ar, p1 = c + radial(a1) * ar, pm = c + dir * ar;
                // (Clear of the causeways by a cart's width more, so the way in is a way in.)
                bool open = false;
                const Vec3 side{-dir.y, dir.x, Fixed::zero()};
                for (const Fixed s : {-m(4), Fixed::zero(), m(4)}) {
                    const Vec3 q = pm + side * s;
                    open = open || d.causeway(q.x, q.y);
                }
                if (open || d.causeway(p0.x, p0.y) || d.causeway(p1.x, p1.y) || !dry(pm)) continue;
                Work w;
                w.kind = Work::Kind::Abatis;
                w.a = ground(p0);
                w.b = ground(p1);
                w.halfThick = r(7, 5);
                w.height = kAbatisHeight;
                w.out = dir;
                w.maxHp = kAbatisHp;
                w.ring = outer;
                w.variant = static_cast<uint8_t>(noise::lattice(sw ^ 0xAB, static_cast<int64_t>(ci), i).raw & 0xFF);
                city.works.push_back(w);
            }
        }
        // Watchtowers on the bank either side of every door's causeway (one beside each other door's before: the sally
        // port was the way in nobody watched).
        for (size_t di = 0; di < doors.size(); ++di) {
            const Vec3 out = doors[di], side{-out.y, out.x, Fixed::zero()};
            for (const Fixed s : {kDoorCauseway + m(5), -(kDoorCauseway + m(5))}) {
                const Vec3 p = c + out * (d.inner - m(3)) + side * s;
                if (!dry(p)) continue;
                tower(ground(p), out, outer, static_cast<uint8_t>((ci + di) & 3));
            }
        }
        // A barrier across every causeway a road or a door goes out by, at the palisade's line, lapping its ends: the
        // works stand between whoever comes and the doors.
        {
            const Fixed pr = d.inner - kPalisadeIn;
            for (size_t wi = 0; wi < d.causeways.size(); ++wi) {
                const Vec3& cw = d.causeways[wi];
                if (cw.z > kBarrierMost) continue;
                const Vec3 out{cw.x, cw.y, Fixed::zero()}, side{-out.y, out.x, Fixed::zero()};
                const Vec3 mid = c + out * pr;
                if (!dry(mid)) continue;
                // (One barrier a causeway: a road that goes out by a door's shares it.)
                bool have = false;
                for (const Work& o : city.works) have = have || (o.kind == Work::Kind::Barricade && ((o.a + o.b) * r(1, 2) - mid).flat().length() < cw.z + kBarrierLap + m(6));
                if (have) continue;
                Work w;
                w.kind = Work::Kind::Barricade;
                w.a = ground(mid - side * (cw.z + kBarrierLap));
                w.b = ground(mid + side * (cw.z + kBarrierLap));
                w.halfThick = kBarrierHalf;
                w.height = kBarrierHeight;
                w.out = out;
                w.maxHp = kBarrierHp;
                w.ring = outer;
                w.variant = static_cast<uint8_t>(noise::lattice(sw ^ 0xBA, static_cast<int64_t>(ci), static_cast<int64_t>(wi)).raw & 0xFF);
                city.works.push_back(w);
            }
        }
        // The engines, at the tops of the doors' flanking towers: one at a town's main gate; at a seat one at each door,
        // and its second by the main gate when it has one door or the other's towers are roofed. (Both stood by the
        // main gate before, and the train before the sally port was shot at by nobody.)
        {
            const int total = city.capital ? 2 : 1;
            int placed = 0;
            std::vector<uint8_t> used(k.towers.size(), 0);
            const auto place = [&](size_t di) {
                for (size_t ti = 0; ti < k.towers.size(); ++ti) {
                    const Castle::Tower& t = k.towers[ti];
                    if (used[ti] || t.roofed || (t.pos - doorMids[di]).flat().length() > ring.gateTowerAt() + m(1)) continue;
                    Work w;
                    w.kind = Work::Kind::Engine;
                    w.a = w.b = Vec3{t.pos.x, t.pos.y, c.z + t.height};
                    w.halfThick = r(6, 5);
                    w.height = t.height;
                    w.out = doors[di];
                    w.maxHp = kEngineHp;
                    w.ring = outer;
                    city.works.push_back(w);
                    used[ti] = 1;
                    ++placed;
                    return;
                }
            };
            for (size_t di = 0; di < doorMids.size() && placed < total; ++di) place(di);
            for (int more = 0; more < 2 && placed < total; ++more) place(0);
        }
    }
}

bool Continent::wellOf(size_t city, Vec3& at) const {
    const Castle& k = cities_[city].castle;
    if (k.houses.empty()) return false;
    const Castle::House& house = k.houses.front();
    const Vec3 way = (house.pos - k.keep).flat();
    const Fixed len = way.length(), keep = k.keepHalf * Fixed::fromRatio(71, 50), reach = max(house.halfX, house.halfY);
    if (len <= keep + reach + Fixed::fromInt(5)) return false;
    const Vec3 dir = way / len;
    at = k.keep + dir * (keep + (len - keep - reach) / 2) + Vec3{-dir.y, dir.x, Fixed::zero()} * Fixed::fromRatio(5, 2);
    at.z = house.pos.z;
    return true;
}

namespace {
// A roll of a house's own, 0 to 1 (the game drew its yard by the same dice before the yard was solid).
Fixed rollOf(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    v ^= v >> 16;
    return Fixed::fromRatio(v & 0xFFFF, 65535);
}
}  // namespace

std::vector<Continent::YardThing> Continent::yardOf(size_t city) const {
    using K = YardThing::Kind;
    std::vector<YardThing> out;
    const City& c = cities_[city];
    const Castle& k = c.castle;
    const auto f = [](int64_t a, int64_t b) { return Fixed::fromRatio(a, b); };
    // Nothing is set where it would shut a way: between houses, at the foot of a ramp, against the wall or the keep.
    const auto room = [&](const YardThing& t, size_t own) {
        const Fixed reach = max(t.halfX, t.halfY), pass = f(8, 5);
        for (size_t i = 0; i < k.houses.size(); ++i) {
            const Castle::House& h = k.houses[i];
            if (i != own && abs(t.middle.x - h.pos.x) < h.halfX + t.halfX + pass && abs(t.middle.y - h.pos.y) < h.halfY + t.halfY + pass) return false;
        }
        if ((t.middle - k.keep).flat().length() < k.keepHalf * f(71, 50) + reach + pass) return false;
        Fixed at;
        for (const Castle::Ramp& r : k.ramps)
            if (sqrt(segDistSq(t.middle.x, t.middle.y, r.foot, r.head, at)) < r.halfWidth + reach + f(5, 2)) return false;
        for (const Castle::Ring& r : k.rings)
            for (size_t i = 0; i < r.corners.size(); ++i)
                if (sqrt(segDistSq(t.middle.x, t.middle.y, r.corners[i], r.corners[(i + 1) % r.corners.size()], at)) < r.thick / 2 + reach + f(5, 2)) return false;
        for (const YardThing& o : out)
            if (o.kind != K::Barrel && abs(t.middle.x - o.middle.x) < t.halfX + o.halfX && abs(t.middle.y - o.middle.y) < t.halfY + o.halfY) return false;
        return true;
    };
    for (size_t hi = 0; hi < k.houses.size(); ++hi) {
        const Castle::House& h = k.houses[hi];
        // Its door looks out of a long side; `ridge` runs along the house.
        const bool wideX = h.halfX > h.halfY;
        const Vec3 door = wideX ? Vec3{Fixed::zero(), Fixed::one(), Fixed::zero()} : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
        const Vec3 ridge = wideX ? Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()} : Vec3{Fixed::zero(), Fixed::one(), Fixed::zero()};
        const Fixed deep = min(h.halfX, h.halfY), wide = max(h.halfX, h.halfY);
        const uint32_t id = static_cast<uint32_t>(city) * 7919u + static_cast<uint32_t>(hi) * 104729u;
        const auto roll = [&](uint32_t n) { return rollOf(id + n * 2654435761u); };
        // `a` out from the wall, `b` along it: its half sizes.
        const auto put = [&](K kind, Vec3 pos, Vec3 along, Vec3 middle, Fixed a, Fixed b, Fixed height, Fixed size, bool round) {
            YardThing t{kind, pos, along, middle, wideX ? b : a, wideX ? a : b, height, size, round};
            t.pos.z = t.middle.z = h.pos.z;
            if (room(t, hi)) out.push_back(t);
        };
        if (roll(2) < f(1, 2)) {
            const Vec3 at = h.pos - door * deep + ridge * ((roll(3) - f(1, 2)) * (wide - f(6, 5)));
            put(K::Woodpile, at, -door, at - door * f(63, 100), f(63, 100), f(3, 5), f(4, 5), Fixed::one(), false);
        }
        if (roll(4) < f(11, 20)) {
            const Fixed end = roll(5) < f(1, 2) ? -Fixed::one() : Fixed::one();
            const auto barrel = [&](Fixed off, Fixed along, uint32_t turn, Fixed size) {
                const Vec3 at = h.pos + door * (deep + off) + ridge * (end * along);
                put(K::Barrel, at, roll(turn) < f(1, 2) ? door : ridge, at, f(19, 50) * size, f(19, 50) * size, f(9, 10) * size, size, true);
            };
            barrel(f(21, 50), wide * f(18, 25), 6, Fixed::one());
            if (roll(7) < f(1, 2)) barrel(f(9, 20), wide * f(18, 25) - f(4, 5), 8, f(17, 20));
        }
        if (roll(9) < f(2, 5)) {  // a length of fence from a back corner, along the house's line
            const Fixed end = roll(10) < f(1, 2) ? -Fixed::one() : Fixed::one();
            const Vec3 at = h.pos - door * deep + ridge * (end * (wide + Fixed::fromInt(2)));
            put(K::Fence, at, ridge, at, f(2, 25), Fixed::fromInt(2), Fixed::one(), Fixed::fromInt(2), false);
        }
        if (roll(11) < (c.walled ? f(3, 25) : f(3, 10))) {
            const Vec3 at = h.pos - door * (deep + f(13, 10)) + ridge * ((roll(12) - f(1, 2)) * wide);
            const Vec3 way = ridge + door * ((roll(13) - f(1, 2)) / 2);
            put(K::Cart, at, way / way.length(), at + ridge * f(3, 10), f(4, 5), f(3, 2), f(6, 5), Fixed::one(), false);
        }
    }
    Vec3 well;
    if (wellOf(city, well)) {
        const Castle::House& first = k.houses.front();
        const Vec3 way = (first.pos - k.keep).flat();
        const Fixed len = way.length();
        const Vec3 dir = way / len, across{-dir.y, dir.x, Fixed::zero()};
        out.push_back({K::Well, well, dir, well, Fixed::one(), Fixed::one(), f(17, 20), Fixed::one(), true});
        if (c.walled && len > k.keepHalf * f(71, 50) + max(first.halfX, first.halfY) + Fixed::fromInt(9)) {
            const Vec3 at = well - across * f(11, 2);
            YardThing t{K::Stall, at, across, at, f(23, 20), f(23, 20), Fixed::fromInt(2), Fixed::one(), true};
            if (room(t, k.houses.size())) out.push_back(t);
        }
    }
    return out;
}

}  // namespace illyria::sim
