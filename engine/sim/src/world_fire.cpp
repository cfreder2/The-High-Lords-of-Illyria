// Fire on the ground (the owner's rule: "Fire should spread outward in uneven rates making it pool more naturally. Start at
// say a 5 foot radius and spread to 15 - 20 feet unevenly over time, and it should char the ground black, shrubs should
// catch fire, plants should disappear, and trees should catch fire and fall. A fallen tree has a 35% chance to catch the
// ground where it falls on fire, restarting the fire. Molotovs should not explode, it's oil burning coating things.").
//
// The ground burns a square metre at a time (FireCell). A pool (FirePool) is lit by a bottle of oil, a fireball or a
// fallen burning tree: a small disc alight at once, then a front that runs out from its middle along twelve spokes, each
// with its own reach and its own speed (the world's seeded RNG), blended between spokes and roughened square by square,
// so its edge is ragged. A square catches when the front has reached it, the ground there can burn, and a square next
// to it has caught already: fire does not jump a road or a stream. Each square burns for its own time and goes out, the
// first lit first: the middle is out while the edge still burns. What is left is burnt ground (BurntCell), which does not
// burn again.
//
// What the ground is: grass and woods burn (a little further and longer in woods); water, shallows, swamp, mud, bare
// rock, sand, a made road and a bridge do not. Oil is the exception for its first splash only: it burns where it lies on
// anything dry, and spreads only onto what can burn. Slope: fire climbs. A spoke that runs uphill gets to its reach
// sooner and one that runs downhill later (half as fast again at most, either way); how far it gets is the same.
//
// A man in a burning square is burned each second, his nerve shaken, his pace halved (World::walk). Timber catches:
// engines in or beside it, works (world_works.cpp), a gate. A satchel in it goes off, and one in a man's hands. Shrubs
// and logs in it burn; a tree in it or touching it catches, burns for a quarter to half a minute, falls, and one time
// in three (35%) sets the ground alight where its top comes down: a new pool. That is how a wood burns. In water nothing
// burns (World::explode, World::douses).
//
// All of it Fixed and integers, in a fixed order; the same in a Skirmish and a Conquest; nothing here knows who threw it.
#include <algorithm>

#include "gate_geometry.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

constexpr int32_t kSec = kTicksPerSecond;
// Timber alight (an engine): how long it burns once lit, and its hurt a second.
constexpr int32_t kTimberBurnTicks = 15 * kSec;
constexpr int32_t kTimberBurnPerSec = 20;
// A gate with fire against it: hit points a second (a town gate has 2000: oak burns slowly; satchels and stones break it).
// A square burns 8 to 12 s where it burned 8: the rate is lower by as much, so a bottle still takes about 200 off a gate.
constexpr int32_t kGateBurnPerSec = 18;
// A man in the fire: his nerve a second, and how much slower he walks through it.
constexpr int32_t kFirePanic = 60;
constexpr int32_t kFireWalkPct = 50;
// Timber beside the first splash catches at once: this much beyond its edge. A work catches from a square within this of it.
constexpr Fixed kCatchBeside = Fixed::fromInt(1);
constexpr Fixed kWorkCatch = Fixed::fromRatio(6, 5);

// A pool, by what lit it: the radius alight at once, how far it runs (least and most along a spoke), how long it takes
// to get there (least and most), hit points a second, and how long a square burns.
struct PoolRule {
    Fixed start, reachLeast, reachMost;
    int32_t growLeast, growMost, burn, burnTicks;
};
// Oil: 5 feet at once, 15 to 20 feet in the end (the owner's figures); its burn and burn time are the bottle's own (units.cpp).
constexpr PoolRule kOil = {Fixed::fromRatio(3, 2), Fixed::fromRatio(9, 2), Fixed::fromInt(6), 8 * kSec, 16 * kSec, 10, 8 * kSec};
// A fireball's flash on dry ground: a small pool (no oil to feed it).
constexpr PoolRule kFlash = {Fixed::fromInt(1), Fixed::fromInt(2), Fixed::fromRatio(7, 2), 5 * kSec, 10 * kSec, 10, 6 * kSec};
// A fire arrow's: tow and pitch in the grass. One is little; a squad's volley is a patch of ground nobody can stand on.
constexpr PoolRule kTow = {Fixed::fromInt(1), Fixed::fromRatio(3, 2), Fixed::fromRatio(5, 2), 4 * kSec, 8 * kSec, 10, 6 * kSec};
// A burning tree come down on unburnt ground: its crown alight, the grass and litter under it.
constexpr PoolRule kCrown = {Fixed::fromRatio(3, 2), Fixed::fromRatio(9, 2), Fixed::fromInt(6), 8 * kSec, 16 * kSec, 10, 8 * kSec};
// In woods the litter carries it this much further and a square burns this much longer.
constexpr Fixed kWoodsFurther = Fixed::fromRatio(3, 4);
constexpr int32_t kWoodsLonger = 4 * kSec;
// Square by square: the front is this much nearer or further (either way), and a square burns up to this much longer.
constexpr Fixed kCellRagged = Fixed::fromRatio(7, 20);
constexpr int32_t kCellLonger = 4 * kSec;
// Fire climbs: over this run of ground a spoke's grade is taken; a grade of kGradeMost or more is half as fast again.
constexpr Fixed kGradeRun = Fixed::fromInt(5), kGradeMost = Fixed::fromRatio(3, 10);
// The front is looked at this often.
constexpr int32_t kSpreadEvery = 5;

// Scenery. A tree whose trunk is within this of a burning square's middle catches (in the fire, or touching it); a shrub
// or a log within this of its own edge.
constexpr Fixed kTreeCatch = Fixed::fromRatio(5, 2), kShrubCatch = Fixed::fromRatio(7, 10);
// A tree burns standing 15 to 30 s, each its own; down, its trunk burns 10 to 20 s more. A shrub burns 4 to 8 s, a log 12 to 22.
constexpr int32_t kTreeBurnLeast = 15 * kSec, kTreeBurnSpan = 15 * kSec, kTrunkBurnLeast = 10 * kSec, kTrunkBurnSpan = 10 * kSec;
constexpr int32_t kShrubBurnLeast = 4 * kSec, kShrubBurnSpan = 4 * kSec, kLogBurnLeast = 12 * kSec, kLogBurnSpan = 10 * kSec;
// A fallen tree sets the ground alight where its top comes down this often (the owner's figure), at this share of its length.
constexpr int32_t kRekindlePct = 35;
constexpr Fixed kRekindleAlong[] = {Fixed::fromRatio(3, 4), Fixed::one(), Fixed::fromRatio(1, 2), Fixed::fromRatio(1, 4)};
// A burning tree's heat: timber within this of its foot (or of the middle of its fallen trunk) catches.
constexpr Fixed kTreeHeat = Fixed::fromRatio(5, 2);
// A falling tree on a man: within this of its trunk's line (and his own radius), this hurt, and his nerve.
constexpr Fixed kTrunkHalf = Fixed::fromRatio(3, 5);
constexpr int32_t kTreeCrush = 80, kTreeCrushPanic = 100;
// A tree's fall (World::fellTree). Its fall takes this long for a tree of no height and this much more a metre of trunk
// (a twenty metre pine: two and a half seconds), less from a lean. It is looked at every so far as it tips (a thirty-second
// of a radian, then closer where it first touches) and goes no further than this past upright (down a steep bank its top
// lies below its foot).
constexpr int32_t kFallLeast = 36;
constexpr Fixed kFallPerMetre = Fixed::fromRatio(12, 5);
constexpr Fixed kTipStep = Fixed::fromRatio(1, 32), kTipMost = Fixed::fromRatio(13, 5);
// It hangs on a standing tree within this of that tree's trunk (its boughs).
constexpr Fixed kBoughs = Fixed::fromRatio(7, 20);
// Lying across ground steeper than 1 in 3 it rolls downhill, a quarter metre at a time (a metre in ten ticks), passing
// this high over the ground's own roughness, until the ground across it is gentler than 1 in 5; never more than 16 m.
// (A log does not roll across level ground, nor on a gentle hillside: a grade of 1 in 3 is about 18 degrees.)
constexpr Fixed kRollGrade = Fixed::fromRatio(1, 3), kRollStop = Fixed::fromRatio(1, 5), kRollStep = Fixed::fromRatio(1, 4), kRollMost = Fixed::fromInt(16);
constexpr Fixed kRollTicksPerMetre = Fixed::fromInt(10), kRollClear = Fixed::fromRatio(3, 10);
// What a trunk leans on that is not an obstacle of the region: a wall, a gate, a timber work, another trunk.
constexpr int32_t kLeansOnWork = -2;
// A man is in the fire on the ground, not on a wall or a tower over it.
constexpr Fixed kFireTall = Fixed::fromInt(2);
// A man in the fire looks this many squares about him for the nearest that is clear of it.
constexpr int32_t kLeaveLook = 10;
// Burned, a man is wary of fire this long.
constexpr int32_t kWaryTicks = 30 * kSec;
// Back at the place fire drove him from: within this of it. He goes back when nothing burns within kHomeClear squares of it.
constexpr Fixed kHomeNear = Fixed::one();
constexpr int32_t kHomeClear = 7;
// A burning square's entry in the ground's table: its burn in the low byte, its pool above.
int32_t packFire(int32_t burn, uint32_t pool) { return std::clamp(burn, 1, 255) | static_cast<int32_t>((pool & 0x7FFFFF) << 8); }
// When fire takes a new piece of ground, the men marching within this of it whose way crosses it plan again.
constexpr Fixed kReplanReach = Fixed::fromInt(48);

bool timber(const Unit& u) { return u.stats.gait == Gait::Wheeled; }
constexpr Vec3 up(Fixed z) { return {Fixed::zero(), Fixed::zero(), z}; }
Vec3 flatDirection(const Vec3& from, const Vec3& to, const Vec3& fallback) {
    const Vec3 d = (to - from).flat();
    const Fixed len = d.length();
    return len == Fixed::zero() ? fallback : d / len;
}
int32_t cellOf(Fixed v) { return static_cast<int32_t>(v.floorToInt()); }
Vec3 cellMiddle(int32_t x, int32_t y) { return {Fixed::fromInt(x) + Fixed::fromRatio(1, 2), Fixed::fromInt(y) + Fixed::fromRatio(1, 2), Fixed::zero()}; }

// Which way a flat offset points, as a number that goes once round from 0 to 4 with the angle (no arctangent: the
// diamond's angle, even enough for twelve spokes).
Fixed turnOf(Fixed dx, Fixed dy) {
    const Fixed sum = abs(dx) + abs(dy);
    if (sum == Fixed::zero()) return Fixed::zero();
    Fixed p = dy / sum;                           // -1 to 1
    if (dx < Fixed::zero()) p = Fixed::fromInt(2) - p;  // 1 to 3
    else if (p < Fixed::zero()) p += Fixed::fromInt(4);  // 3 to 4
    return min(p, Fixed::fromRaw(4 * Fixed::kOneRaw - 1));
}

// A square's own number from the pool's seed, 0 to 65535 (integer mixing: the same everywhere).
uint32_t cellRoll(uint32_t seed, int32_t x, int32_t y, uint32_t salt) {
    uint64_t h = (static_cast<uint64_t>(seed) << 32) ^ (static_cast<uint64_t>(static_cast<uint32_t>(x)) * 0x9E3779B1u) ^ (static_cast<uint64_t>(static_cast<uint32_t>(y)) * 0x85EBCA77u) ^ (static_cast<uint64_t>(salt) << 48);
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDULL;
    h ^= h >> 33;
    h *= 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 33;
    return static_cast<uint32_t>(h & 0xFFFF);
}

bool isTree(const Obstacle& o) { return o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak; }
// What of the region's scenery can burn: trees, shrubs (not the reeds at the water's edge) and fallen logs.
bool fuel(const Obstacle& o) {
    if (isTree(o) || o.kind == Obstacle::Kind::Log) return true;
    return o.kind == Obstacle::Kind::Bush && o.variant != 3;
}

// A point `s` metres up a trunk from its foot, tipped `sa`, `ca` (the sine and cosine of its angle from upright) the way it falls.
Vec3 trunkPoint(const Vec3& foot, const Vec3& dir, Fixed s, Fixed sa, Fixed ca) { return foot + dir * (s * sa) + Vec3{Fixed::zero(), Fixed::zero(), s * ca}; }
// A burnt trunk's half-thickness, by the tree's foot.
Fixed trunkGirth(const Obstacle& o) { return clamp(o.radius, Fixed::fromRatio(1, 5), Fixed::fromRatio(3, 5)); }
// The nearest approach of segments p1-q1 and p2-q2: its square, and where it is on the first (0..1, in `s`).
Fixed segmentsApart(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2, Fixed& s) {
    const Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const Fixed a = d1.dot(d1), e = d2.dot(d2), f = d2.dot(r), tiny = Fixed::fromRaw(16);
    const Fixed zero = Fixed::zero(), one = Fixed::one();
    Fixed t;
    s = zero;
    if (a <= tiny && e <= tiny) {
    } else if (a <= tiny) {
        t = clamp(f / e, zero, one);
    } else {
        const Fixed c = d1.dot(r);
        if (e <= tiny) {
            s = clamp(-c / a, zero, one);
        } else {
            const Fixed b = d1.dot(d2), denom = a * e - b * b;
            s = denom > tiny ? clamp((b * f - c * e) / denom, zero, one) : zero;
            t = (b * s + f) / e;
            if (t < zero) t = zero, s = clamp(-c / a, zero, one);
            else if (t > one) t = one, s = clamp((b - c) / a, zero, one);
        }
    }
    return (p1 + d1 * s - (p2 + d2 * t)).lengthSq();
}
// Still to be looked at each tick: alight, or a tree's trunk still coming down or rolling.
bool stillMoving(const SceneryFire& s, const Obstacle& o) {
    return s.state == SceneryFire::State::Burning || s.state == SceneryFire::State::Fallen || (isTree(o) && s.state == SceneryFire::State::Out && s.stage < 2);
}

const PoolRule& ruleOf(FirePool::Source s) { return s == FirePool::Source::Oil ? kOil : s == FirePool::Source::Fireball ? kFlash : s == FirePool::Source::Arrow ? kTow : kCrown; }

}  // namespace

Vec3 World::fireSpoke(int k) {
    // (turnOf's inverse at k quarter-turns over three.)
    const Fixed a = Fixed::fromRatio(((k % FirePool::kSpokes) + FirePool::kSpokes) % FirePool::kSpokes * 4, FirePool::kSpokes);
    const Fixed one = Fixed::one();
    Vec3 d;
    if (a < one) d = {one - a, a, Fixed::zero()};
    else if (a < one * 2) d = {one - a, one * 2 - a, Fixed::zero()};
    else if (a < one * 3) d = {a - one * 3, one * 2 - a, Fixed::zero()};
    else d = {a - one * 3, a - one * 4, Fixed::zero()};
    return d / d.length();
}

const SceneryFire* World::sceneryFire(size_t obstacle) const {
    if (sceneryFires_.empty()) return nullptr;
    const auto it = sceneryIndex_.find(static_cast<uint32_t>(obstacle));
    return it == sceneryIndex_.end() ? nullptr : &sceneryFires_[it->second];
}

bool World::inFire(const Vec3& p) const {
    if (fireCells_.empty()) return false;
    const int32_t x = cellOf(p.x), y = cellOf(p.y);
    if (x < fireX0_ || x > fireX1_ || y < fireY0_ || y > fireY1_) return false;
    return groundFire(x, y) > 0;
}

bool World::burntAt(const Vec3& p) const { return !fireGround_.empty() && groundFire(cellOf(p.x), cellOf(p.y)) == kBurnt; }

int32_t World::fireWalkPct(const Vec3& p) const { return inFire(p) ? kFireWalkPct : 100; }

bool World::canBurn(const Vec3& p) const {
    const Ground g = groundAt(p.x, p.y);
    if (g != Ground::Plains && g != Ground::Forest) return false;
    if (!fireGround_.empty() && groundFire(cellOf(p.x), cellOf(p.y)) != 0) return false;
    return !douses(p);
}

void World::markFireNav(int32_t x, int32_t y, bool on, bool replan) {
    if (!nav_) return;
    const int32_t cell = nav_->cellAt(cellMiddle(x, y));
    if (cell < 0) return;
    if (on) {
        if (++fireNav_[cell] != 1) return;
        nav_->setFire(cell, true);
        pathCache_.clear(), bodyRoutes_.clear();  // (routes planned this tick did not know of it)
        if (!replan) return;
        // Men on the march whose way runs through it think again (the planner prices it: NavGrid::kFireCost).
        const Vec3 c = nav_->cellCentre(cell);
        std::vector<uint32_t> through;
        nearby(c.x, c.y, kReplanReach, [&](uint32_t i) {
            const Unit& u = units_[i];
            if (!u.alive() || u.inAir() || !u.hasMoveTarget || u.path.empty() || u.flight != Unit::Flight::Grounded || u.scav.lit) return;
            Vec3 from = u.pos;
            Fixed gone;
            for (size_t k = std::min<size_t>(u.pathIndex, u.path.size() - 1); k < u.path.size() && gone < kReplanReach; ++k) {
                if (u.path[k].z != Fixed::zero()) return;  // (a way by a ramp or a wall-walk: left as planned)
                const Vec3 leg = (u.path[k] - from).flat();
                const Fixed len = leg.length();
                const int64_t steps = (len / 2).floorToInt() + 1;
                for (int64_t n = 1; n <= steps; ++n)
                    if (nav_->cellAt(from + leg * Fixed::fromRatio(n, steps)) == cell) {
                        through.push_back(i);
                        return;
                    }
                gone += len;
                from = u.path[k];
            }
        });
        std::sort(through.begin(), through.end());
        for (const uint32_t i : through) {
            Unit& u = units_[i];
            const Vec3 goal = u.path.back();
            u.path.clear();
            u.pathIndex = 0;
            groundPath(u.pos, goal, u.path, u.stats.gait);
        }
    } else if (const auto it = fireNav_.find(cell); it != fireNav_.end() && --it->second <= 0) {
        fireNav_.erase(it);
        nav_->setFire(cell, false);
        pathCache_.clear(), bodyRoutes_.clear();
    }
}

bool World::shunsFire(const Unit& u) { return !u.hasMoveTarget && u.targetUnit == kNoEntity && !u.scav.lit; }

bool World::leaveFire(Unit& u) {
    // A man standing in burning ground with no order taking him through it gets out by the nearest way. Once it has
    // burned him he is wary for a while: he gets clear of it, and steps back from it when it comes to his feet (a square
    // beside his alight). A man it has not touched stands his ground until it does.
    if (fireCells_.empty() || !shunsFire(u)) return false;
    const int32_t x0 = cellOf(u.pos.x), y0 = cellOf(u.pos.y);
    if (x0 < fireX0_ - 1 || x0 > fireX1_ + 1 || y0 < fireY0_ - 1 || y0 > fireY1_ + 1) return false;
    const auto hot = [&](int32_t x, int32_t y) {
        for (int32_t n = 0; n < 9; ++n)
            if (groundFire(x + n % 3 - 1, y + n / 3 - 1) > 0) return true;
        return false;
    };
    const bool wary = u.burnedTick != 0 && tick_ + 1 - u.burnedTick < static_cast<uint32_t>(kWaryTicks);
    if (!(groundFire(x0, y0) > 0 || (wary && hot(x0, y0))) || u.pos.z > groundHeight(u.pos.x, u.pos.y) + kFireTall) return false;
    bool found = false;
    Fixed best;
    Vec3 to;
    for (int32_t ring = 1; ring <= kLeaveLook && !found; ++ring)
        for (int32_t dy = -ring; dy <= ring; ++dy)
            for (int32_t dx = -ring; dx <= ring; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != ring || hot(x0 + dx, y0 + dy)) continue;
                const Vec3 mid = cellMiddle(x0 + dx, y0 + dy);
                if (groundAt(mid.x, mid.y) == Ground::DeepWater) continue;
                const Fixed d2 = (mid - u.pos).flat().lengthSq();
                if (!found || d2 < best) found = true, best = d2, to = mid;
            }
    if (!found) return false;
    if (!u.fireAway) u.fireAway = true, u.fireHome = u.pos;  // (where he stood: he goes back when it is out)
    fireLeaving_ = true;  // (World::walk: this walk is the way out, not a walk into it)
    walk(u, to);
    fireLeaving_ = false;
    return true;
}

bool World::returnFromFire(Unit& u) {
    // (Reached only by a man with nothing else to do: World::updateUnit.)
    const Vec3 to = (u.fireHome - u.pos).flat();
    if (to.lengthSq() < kHomeNear * kHomeNear) {
        u.fireAway = false;
        return false;
    }
    // Not while anything burns within kHomeClear squares of it: the pool that drove him off is out, all of it.
    const int32_t x = cellOf(u.fireHome.x), y = cellOf(u.fireHome.y);
    if (!fireCells_.empty() && x + kHomeClear >= fireX0_ && x - kHomeClear <= fireX1_ && y + kHomeClear >= fireY0_ && y - kHomeClear <= fireY1_)
        for (int32_t dy = -kHomeClear; dy <= kHomeClear; ++dy)
            for (int32_t dx = -kHomeClear; dx <= kHomeClear; ++dx)
                if (groundFire(x + dx, y + dy) > 0) return false;
    walk(u, {u.fireHome.x, u.fireHome.y, u.pos.z});  // (round what still burns on the way, or waiting for it: World::walk)
    return true;
}

void World::creditFire(EntityId by, PlayerId victimSide) {
    if (Unit* hand = by != kNoEntity ? mutableUnit(by) : nullptr; hand != nullptr && hand->owner != victimSide) ++hand->kills;
}

void World::forgetFireHand(EntityId id) {
    for (FirePool& p : pools_)
        if (p.by == id) p.by = kNoEntity;
    for (SceneryFire& s : sceneryFires_)
        if (s.by == id) s.by = kNoEntity;
}

bool World::woodsBurnt(const Vec3& p) const {
    if (sceneryFires_.empty() || !config_.region) return false;
    const auto& obstacles = config_.region->obstacles();
    bool standing = false, burnt = false;
    obstacleGrid_.query(p.x, p.y, kCoverTrees, [&](uint32_t k) {
        const Obstacle& o = obstacles[k];
        if (standing || !isTree(o) || (o.pos - p).flat().lengthSq() >= kCoverTrees * kCoverTrees) return;
        if (sceneryFire(k) != nullptr) burnt = true;
        else standing = true;
    });
    return burnt && !standing;
}

void World::flashGround(const Vec3& at, PlayerId owner, EntityId by) {
    // (Not one that burst on a wall-walk or a tower, well over the ground.)
    if (at.z > groundHeight(at.x, at.y) + kFireTall * 2 || douses(at)) return;
    lightPool(at, FirePool::Source::Fireball, owner, kFlash.burn, kFlash.burnTicks, by);
}

void World::torchGround(const Vec3& at, PlayerId owner, EntityId by) {
    if (at.z > groundHeight(at.x, at.y) + kFireTall || douses(at)) return;
    lightPool(at, FirePool::Source::Arrow, owner, kTow.burn, kTow.burnTicks, by);
}

uint32_t World::lightFire(const Vec3& at, PlayerId owner, EntityId by) {
    if (douses(at)) return 0;
    return lightPool(at, FirePool::Source::Oil, owner, kOil.burn, kOil.burnTicks, by);
}

void World::kindle(const Vec3& at, const Explosive& ex, PlayerId owner, EntityId by) {
    impacts_.push_back({ImpactEvent::Kind::Burst, at, up(Fixed::one()), kNoEntity, kNoEntity, false, kOil.start, -1, DamageType::Fire});
    lightPool(at, FirePool::Source::Oil, owner, ex.damage > 0 ? ex.damage : kOil.burn, ex.fuseTicks > 0 ? ex.fuseTicks : kOil.burnTicks, by);
    // Timber on or beside the splash catches at once.
    const Fixed reach = kOil.start + kCatchBeside;
    for (Unit& u : units_)
        if (u.alive() && timber(u) && (u.pos - at).flat().length() - u.stats.radius < reach) u.burning = kTimberBurnTicks;
    igniteWorksNear(at, reach);  // palisades, abatis, watchtowers, barricades (world_works.cpp)
    // The bottle throws burning oil as far as its weapon's reach (Explosive::radius), though the ground takes hold only
    // in the middle: a satchel that far off is set alight at once (the chain's spark), and one in a man's hands.
    const Fixed r2 = ex.radius * ex.radius;
    for (Projectile& p : projectiles_) {
        if (p.kind != ProjectileKind::Bomb || p.fuse != 0 || (p.resting && douses(p.pos))) continue;
        if ((p.pos - at).flat().lengthSq() >= r2 || p.pos.z > at.z + kFireTall) continue;
        p.fuse = 4 + static_cast<int32_t>(rng_.nextBelow(8));
    }
    for (Unit& u : units_) {
        if (!u.alive() || !u.scav.satchel || u.inAir() || (u.scav.lit && u.scav.fuse <= 2) || (u.pos - at).flat().lengthSq() >= r2) continue;
        u.scav.fuse = 2;
        u.scav.lit = true;
    }
}

uint32_t World::lightPool(const Vec3& at, FirePool::Source source, PlayerId owner, int32_t burn, int32_t burnTicks, EntityId by) {
    const PoolRule& rule = ruleOf(source);
    FirePool pool;
    pool.id = nextPool_;
    pool.source = source;
    pool.owner = owner;
    pool.by = by;
    pool.at = {at.x, at.y, groundHeight(at.x, at.y)};
    pool.lit = static_cast<int32_t>(tick_);
    pool.ends = pool.lit;
    pool.burn = burn;
    pool.burnTicks = burnTicks;
    pool.start = rule.start;
    // Each spoke its own reach and its own time to get there; uphill sooner, downhill later.
    for (int k = 0; k < FirePool::kSpokes; ++k) {
        pool.reach[static_cast<size_t>(k)] = rule.reachLeast + (rule.reachMost - rule.reachLeast) * rng_.nextUnit();
        int32_t grow = rule.growLeast + static_cast<int32_t>(rng_.nextBelow(static_cast<uint32_t>(rule.growMost - rule.growLeast + 1)));
        if (config_.terrain) {
            const Vec3 d = fireSpoke(k);
            const Fixed grade = clamp((groundHeight(at.x + d.x * kGradeRun, at.y + d.y * kGradeRun) - pool.at.z) / kGradeRun, -kGradeMost, kGradeMost);
            grow = static_cast<int32_t>((Fixed::fromInt(grow) * (Fixed::one() - grade / kGradeMost / 3)).floorToInt());  // (a third off its time: half as fast again)
        }
        pool.grow[static_cast<size_t>(k)] = std::max(kSec, grow);
    }
    pool.seed = rng_.nextU32();
    pools_.push_back(pool);
    FirePool& lit = pools_.back();
    spreadPool(lit);  // the first splash
    if (lit.alight == 0) {
        pools_.pop_back();  // (nothing there could burn)
        return 0;
    }
    ++nextPool_;
    const FireEvent::Kind kind = source == FirePool::Source::Oil ? FireEvent::Kind::Shatter : source == FirePool::Source::Fireball ? FireEvent::Kind::Flash : FireEvent::Kind::Rekindle;
    fireEvents_.push_back({kind, lit.at, up(Fixed::one()), -1, lit.start, kNoEntity, lit.id});
    return lit.id;
}

void World::spreadPool(FirePool& pool) {
    const int32_t age = static_cast<int32_t>(tick_) - pool.lit;
    const int32_t x0 = cellOf(pool.at.x) - FirePool::kHalf, y0 = cellOf(pool.at.y) - FirePool::kHalf;
    const Fixed far = *std::max_element(pool.reach.begin(), pool.reach.end()) + kWoodsFurther + kCellRagged;
    const auto reached = [&](int32_t i, int32_t j) {
        return i >= 0 && j >= 0 && i < FirePool::kSpan && j < FirePool::kSpan && pool.reached[static_cast<size_t>(j * FirePool::kSpan + i)] == 1;
    };
    for (int32_t j = 0; j < FirePool::kSpan; ++j) {
        for (int32_t i = 0; i < FirePool::kSpan; ++i) {
            uint8_t& mark = pool.reached[static_cast<size_t>(j * FirePool::kSpan + i)];
            if (mark != 0) continue;  // (1: lit by it; 2: nothing there to burn)
            const int32_t x = x0 + i, y = y0 + j;
            const Vec3 mid = cellMiddle(x, y);
            const Fixed dx = mid.x - pool.at.x, dy = mid.y - pool.at.y;
            const Fixed d2 = dx * dx + dy * dy;
            if (d2 > far * far) {
                mark = 2;
                continue;
            }
            const Fixed d = sqrt(d2);
            const bool splash = d <= pool.start;
            if (!splash) {
                // How far the front has come this way: between the two spokes it lies between, roughened for this square.
                const Fixed turn = turnOf(dx, dy) * FirePool::kSpokes / 4;
                const size_t k = static_cast<size_t>(turn.floorToInt()) % FirePool::kSpokes, k1 = (k + 1) % FirePool::kSpokes;
                const Fixed f = turn - Fixed::fromInt(turn.floorToInt());
                Fixed reach = pool.reach[k] + (pool.reach[k1] - pool.reach[k]) * f;
                const Fixed grow = Fixed::fromInt(pool.grow[k]) + Fixed::fromInt(pool.grow[k1] - pool.grow[k]) * f;
                reach = min(reach + kCellRagged * (Fixed::fromRatio(cellRoll(pool.seed, x, y, 1), 32768) - Fixed::one()), ruleOf(pool.source).reachMost);
                if (groundAt(mid.x, mid.y) == Ground::Forest) reach += kWoodsFurther;
                // At a steady pace along each spoke (a third to a half of a metre a second for oil: a man walks out of it).
                const Fixed t = min(Fixed::one(), Fixed::fromInt(age) / max(grow, Fixed::one()));
                if (d > pool.start + max(Fixed::zero(), reach - pool.start) * t) continue;
                // It runs over the ground: a square beside it must have caught already.
                bool beside = false;
                for (int32_t n = 0; n < 9 && !beside; ++n) beside = reached(i + n % 3 - 1, j + n / 3 - 1);
                if (!beside) continue;
            }
            mark = lightCell(pool, x, y, splash && pool.source == FirePool::Source::Oil) ? 1 : 2;
        }
    }
}

bool World::lightCell(FirePool& pool, int32_t x, int32_t y, bool oil) {
    const Vec3 mid = cellMiddle(x, y);
    const int32_t was = groundFire(x, y);
    if (was > 0) return true;  // (alight already, of another pool: this one's fire runs on through it)
    // Oil burns where it lies on anything dry, burnt ground too; fire takes only what can burn.
    if (oil ? douses(mid) || groundAt(mid.x, mid.y) == Ground::DeepWater : !canBurn(mid)) return false;
    FireCell c;
    c.x = x;
    c.y = y;
    c.lit = static_cast<int32_t>(tick_);
    c.out = c.lit + pool.burnTicks + static_cast<int32_t>(cellRoll(pool.seed, x, y, 2)) * kCellLonger / 65536 + (groundAt(mid.x, mid.y) == Ground::Forest ? kWoodsLonger : 0);
    c.pool = pool.id;
    c.again = was == kBurnt;
    fireCells_.push_back(c);
    fireGround_[fireKey(x, y)] = packFire(pool.burn, pool.id);
    ++pool.alight;
    pool.ends = std::max(pool.ends, c.out);
    if (fireX1_ < fireX0_) fireX0_ = fireX1_ = x, fireY0_ = fireY1_ = y;
    fireX0_ = std::min(fireX0_, x), fireX1_ = std::max(fireX1_, x), fireY0_ = std::min(fireY0_, y), fireY1_ = std::max(fireY1_, y);
    markFireNav(x, y, true, true);
    // What stands in it or touches it catches: shrubs, logs, trees; and timber works.
    catchScenery(mid, kTreeCatch, pool.by);
    if (!works_.empty()) igniteWorksNear({mid.x, mid.y, groundHeight(mid.x, mid.y)}, kWorkCatch);
    return true;
}

const World::ObstacleGrid& World::fuelGrid() {
    if (!fuelBuilt_) {
        fuelGrid_.build(config_.region->obstacles(), fuel);
        fuelBuilt_ = true;
    }
    return fuelGrid_;
}

void World::catchScenery(const Vec3& at, Fixed reach, EntityId by) {
    if (!config_.region) return;
    const auto& obstacles = config_.region->obstacles();
    // (A log's `radius` is half its length: 3.5 m at most; a shrub's 1.7.)
    fuelGrid().queryNear(at, reach + Fixed::fromInt(4), reach, [&](uint32_t k) {
        const Obstacle& o = obstacles[k];
        const Fixed d2 = (o.pos - at).flat().lengthSq();
        const Fixed within = isTree(o) ? kTreeCatch : (o.kind == Obstacle::Kind::Log ? o.radius / 2 : o.radius) + kShrubCatch;
        if (d2 < within * within) igniteScenery(k, by);
    });
}

void World::igniteObstacle(size_t obstacle) {
    if (config_.region && obstacle < config_.region->obstacles().size() && fuel(config_.region->obstacles()[obstacle])) igniteScenery(static_cast<uint32_t>(obstacle), kNoEntity);
}

void World::setFall(size_t obstacle, const Vec3& flatUnit, int32_t inTicks) {
    const auto it = sceneryIndex_.find(static_cast<uint32_t>(obstacle));
    if (it == sceneryIndex_.end() || sceneryFires_[it->second].state != SceneryFire::State::Burning) return;
    SceneryFire& s = sceneryFires_[it->second];
    s.dir = flatUnit;
    if (inTicks <= 0) return;
    const int32_t trunk = s.out - s.falls;
    s.falls = static_cast<int32_t>(tick_) + inTicks;
    s.out = s.falls + trunk;
}

void World::igniteScenery(uint32_t obstacle, EntityId by) {
    if (sceneryIndex_.count(obstacle) != 0) return;
    const Obstacle& o = config_.region->obstacles()[obstacle];
    if (douses(o.pos)) return;
    SceneryFire s;
    s.obstacle = obstacle;
    s.by = by;
    s.lit = static_cast<int32_t>(tick_);
    if (isTree(o)) {
        s.falls = s.lit + kTreeBurnLeast + static_cast<int32_t>(rng_.nextBelow(kTreeBurnSpan + 1));
        s.out = s.falls + kTrunkBurnLeast + static_cast<int32_t>(rng_.nextBelow(kTrunkBurnSpan + 1));
        const Fixed turn = rng_.nextUnit() * kTwoPi;
        s.dir = {cos(turn), sin(turn), Fixed::zero()};
    } else if (o.kind == Obstacle::Kind::Log) {
        s.falls = s.out = s.lit + kLogBurnLeast + static_cast<int32_t>(rng_.nextBelow(kLogBurnSpan + 1));
    } else {
        s.falls = s.out = s.lit + kShrubBurnLeast + static_cast<int32_t>(rng_.nextBelow(kShrubBurnSpan + 1));
    }
    sceneryIndex_[obstacle] = static_cast<uint32_t>(sceneryFires_.size());
    sceneryAlight_.push_back(static_cast<uint32_t>(sceneryFires_.size()));
    sceneryFires_.push_back(s);
    fireEvents_.push_back({FireEvent::Kind::Catch, o.pos, s.dir, static_cast<int32_t>(obstacle), o.radius, kNoEntity, 0});
}

// A tree's fall. It is a long rigid log hinged at its foot: it tips the way it leans (chosen as it caught), slowly and
// then fast, until its trunk first meets the land or something solid. Up a slope it ends leaning with its top on the
// rising ground; down one it goes on past level and lies along the slope; into a standing tree, a rock, a house, a wall
// or a timber work it hangs there, leaning on it (and a tree it leans on catches, or burns down sooner). Down, lying
// across ground steeper than 1 in 3 it rolls downhill until the ground across it eases, something stops it, or it is in
// water (where it is out). Where it comes to rest is where it strikes men, where it may light the ground, and what
// stops a missile along its length.
Fixed World::fallRest(const Obstacle& o, uint32_t self, const Vec3& dir, Fixed from, int32_t& leans) const {
    const Fixed len = o.height * SceneryFire::kTrunkLength;
    const Vec3 foot{o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)};
    leans = -1;
    if (len <= Fixed::one()) return kHalfPi;
    // 0: free; 1: the land under some length of it; 2: something solid in its way (`what`).
    const auto touches = [&](Fixed a, int32_t& what) {
        const Fixed sa = sin(a), ca = cos(a);
        for (Fixed s = Fixed::one();; s += Fixed::one()) {
            const Fixed at = min(s, len);
            const Vec3 p = trunkPoint(foot, dir, at, sa, ca);
            if (p.z <= groundHeight(p.x, p.y)) return 1;
            if (at >= len) break;
        }
        return trunkBlocked(trunkPoint(foot, dir, Fixed::one(), sa, ca), trunkPoint(foot, dir, len, sa, ca), self, what) ? 2 : 0;
    };
    Fixed a = from;
    while (a < kTipMost) {
        const Fixed next = min(a + kTipStep, kTipMost);
        int32_t what = -1;
        int hit = touches(next, what);
        if (hit == 0) {
            a = next;
            continue;
        }
        // Between the last free angle and this one: where it first touches (it rests on the free side of it).
        Fixed lo = a, hi = next;
        for (int k = 0; k < 6; ++k) {
            const Fixed mid = (lo + hi) / 2;
            int32_t w = -1;
            const int h = touches(mid, w);
            if (h == 0) lo = mid;
            else hi = mid, hit = h, what = w;
        }
        leans = hit == 2 ? (what >= 0 ? what : kLeansOnWork) : -1;
        return lo;
    }
    return a;
}

bool World::trunkBlocked(const Vec3& a, const Vec3& b, uint32_t self, int32_t& what) const {
    if (!config_.region) return false;
    const auto& obstacles = config_.region->obstacles();
    const Vec3 seg = b - a, segFlat = seg.flat();
    const Fixed lenSq = segFlat.lengthSq();
    const Vec3 mid = a + seg * Fixed::fromRatio(1, 2);
    Fixed best = Fixed::fromInt(2);
    obstacleGrid_.query(mid.x, mid.y, sqrt(lenSq) / 2 + obstacleReach_, [&](uint32_t k) {
        if (k == self) return;
        const Obstacle& o = obstacles[k];
        Fixed radius = o.radius;
        if (o.kind == Obstacle::Kind::Bush || o.kind == Obstacle::Kind::Log) return;  // (low: it comes down on them)
        if (isTree(o)) {
            if (const SceneryFire* f = sceneryFire(k); f && f->state != SceneryFire::State::Burning) return;  // (down already)
            radius = o.radius + kBoughs;
        } else if (o.kind == Obstacle::Kind::House) {
            radius = min(o.halfX, o.halfY) + Fixed::fromRatio(1, 2);
        }
        Fixed t;
        if (lenSq > Fixed::zero()) t = clamp((o.pos - a).flat().dot(segFlat) / lenSq, Fixed::zero(), Fixed::one());
        const Vec3 p = a + seg * t;
        if ((p - o.pos).flat().lengthSq() > radius * radius || p.z < o.pos.z || p.z > o.pos.z + o.height) return;
        if (t < best) best = t, what = static_cast<int32_t>(k);
    });
    if (best <= Fixed::one()) return true;
    int32_t work = -1;
    if (wallHit(a, b, Fixed::one()) >= Fixed::zero() || gateHit(a, b, Fixed::one()) >= Fixed::zero() || workHit(a, b, Fixed::one(), &work) >= Fixed::zero() ||
        lyingTrunkHit(a, b, Fixed::one(), self) >= Fixed::zero()) {
        what = -1;
        return true;
    }
    return false;
}

Fixed World::lyingTrunkHit(const Vec3& a, const Vec3& b, Fixed limitT, uint32_t skip, int32_t* which) const {
    if (lying_.empty() || !config_.region) return -Fixed::one();
    const auto& obstacles = config_.region->obstacles();
    const Fixed low = min(a.z, b.z), x0 = min(a.x, b.x), x1 = max(a.x, b.x), y0 = min(a.y, b.y), y1 = max(a.y, b.y);
    Fixed best = limitT;
    bool hit = false;
    for (const uint32_t idx : lying_) {
        const SceneryFire& s = sceneryFires_[idx];
        if (s.obstacle == skip) continue;
        const Obstacle& o = obstacles[s.obstacle];
        const Fixed girth = trunkGirth(o);
        const Vec3 f = s.stage == 1 ? Vec3{o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)} : s.foot, t = s.stage == 1 ? s.landTop : s.top;
        // (Over it, or nowhere near it: most missiles, at once.)
        if (low > max(f.z, t.z) + girth * 2 || x1 < min(f.x, t.x) - girth || x0 > max(f.x, t.x) + girth || y1 < min(f.y, t.y) - girth || y0 > max(f.y, t.y) + girth) continue;
        const Vec3 rise = up(girth);  // (the line from foot to top is its underside: its middle is a girth higher)
        Fixed along;
        if (segmentsApart(a, b, f + rise, t + rise, along) > girth * girth || along >= best) continue;
        best = along;
        hit = true;
        if (which) *which = static_cast<int32_t>(s.obstacle);
    }
    return hit ? best : -Fixed::one();
}

void World::layTrunk(SceneryFire& s, const Obstacle& o) const {
    s.foot = {o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)};
    s.top = s.landTop;
    s.settles = s.lands;
    if (s.leansOn != -1) return;  // (held up: it does not roll)
    const Vec3 along = (s.top - s.foot).flat();
    const Fixed len = along.length();
    if (len < Fixed::fromInt(2)) return;
    const Vec3 d = along / len, across{-d.y, d.x, Fixed::zero()};
    // The ground's grade square across the trunk, under its middle.
    const auto grade = [&](const Vec3& f, const Vec3& t) {
        const Vec3 m = (f + t) * Fixed::fromRatio(1, 2);
        return (groundHeight(m.x + across.x, m.y + across.y) - groundHeight(m.x - across.x, m.y - across.y)) / 2;
    };
    const Fixed g0 = grade(s.foot, s.top);
    if (abs(g0) < kRollGrade) return;
    const Vec3 down = g0 > Fixed::zero() ? -across : across;
    // Laid on the land where it is: its ends on the ground, and lifted where the ground between them rises above the line.
    const auto lay = [&](Vec3& f, Vec3& t) {
        f.z = groundHeight(f.x, f.y);
        t.z = groundHeight(t.x, t.y);
        Fixed lift;
        for (Fixed k = Fixed::one(); k < len; k += Fixed::one()) {
            const Vec3 p = f + (t - f) * (k / len);
            lift = max(lift, groundHeight(p.x, p.y) - p.z);
        }
        f.z += lift, t.z += lift;
    };
    Vec3 f = s.foot, t = s.top;
    Fixed moved;
    while (moved < kRollMost) {
        Vec3 nf = f + down * kRollStep, nt = t + down * kRollStep;
        lay(nf, nt);
        int32_t what = -1;
        if (trunkBlocked(nf + up(kRollClear), nt + up(kRollClear), s.obstacle, what)) break;  // (against a tree, a rock, a wall)
        f = nf, t = nt, moved += kRollStep;
        const Vec3 m = (f + t) * Fixed::fromRatio(1, 2);
        if (douses(m)) break;  // (into water: there it stops, and is out)
        const Fixed g = grade(f, t);
        if ((g > Fixed::zero()) != (g0 > Fixed::zero()) || abs(g) < kRollStop) break;  // (the slope eases, or it is in the bottom)
    }
    if (moved == Fixed::zero()) return;
    s.foot = f, s.top = t;
    s.settles = s.lands + std::max(1, static_cast<int32_t>((moved * kRollTicksPerMetre).floorToInt()));
}

void World::fellTree(uint32_t idx, Fixed from) {
    const auto& obstacles = config_.region->obstacles();
    const int32_t now = static_cast<int32_t>(tick_);
    {
        SceneryFire& s = sceneryFires_[idx];
        const Obstacle& o = obstacles[s.obstacle];
        if (s.state == SceneryFire::State::Burning) s.state = SceneryFire::State::Fallen;
        std::erase(lying_, idx);
        s.stage = 0;
        s.tipFrom = from;
        s.falls = now;
        s.lean = fallRest(o, s.obstacle, s.dir, from, s.leansOn);
        const Fixed len = o.height * SceneryFire::kTrunkLength;
        const Vec3 foot{o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)};
        s.landTop = trunkPoint(foot, s.dir, len, sin(s.lean), cos(s.lean));
        s.foot = foot, s.top = s.landTop;
        // A slow start and then fast: as long for a tall tree as two and a half seconds, less from a lean.
        const Fixed share = clamp((s.lean - from) / kHalfPi, Fixed::zero(), Fixed::one());
        const int32_t whole = kFallLeast + static_cast<int32_t>((len * kFallPerMetre).floorToInt());
        s.lands = s.settles = now + std::max(6, static_cast<int32_t>((Fixed::fromInt(whole) * (Fixed::fromRatio(1, 2) + share / 2)).floorToInt()));
        if (!std::binary_search(sceneryAlight_.begin(), sceneryAlight_.end(), idx)) sceneryRejoin_.push_back(idx);  // (a cold trunk falling again moves)
        fireEvents_.push_back({FireEvent::Kind::Fall, o.pos, s.dir, static_cast<int32_t>(s.obstacle), len, kNoEntity, 0});
    }
    // What leaned on it comes down again from its lean.
    const int32_t me = static_cast<int32_t>(sceneryFires_[idx].obstacle);
    for (uint32_t j = 0; j < sceneryFires_.size(); ++j)
        if (j != idx && sceneryFires_[j].leansOn == me && sceneryFires_[j].stage == 2) fellTree(j, sceneryFires_[j].lean);
}

// A man the trunk comes down on (it hurts him and shakes him; it does not pin or throw him): within kTrunkHalf of its
// line, where it passes lower than his height; or, rolling, in the ground it rolled over.
void World::crushUnder(uint32_t idx, const Vec3& from, const Vec3& to, const Vec3& rolled) {
    const SceneryFire s = sceneryFires_[idx];
    const Fixed len = max(Fixed::one(), (to - from).flat().length());
    const Vec3 d = (to - from).flat() / len;
    const Fixed roll = rolled.flat().length();
    const Vec3 rd = roll > Fixed::zero() ? rolled.flat() / roll : Vec3{};
    const Vec3 mid = (from + to) * Fixed::fromRatio(1, 2);
    std::vector<uint32_t> under;
    nearby(mid.x, mid.y, len / 2 + roll + Fixed::fromInt(3), [&](uint32_t i) {
        const Unit& u = units_[i];
        if (!u.alive() || u.inAir()) return;
        const Fixed reach = kTrunkHalf + u.stats.radius;
        if (roll > Fixed::zero()) {
            // The ground it rolled over: from its line as it came down to where it stopped.
            const Vec3 rel = (u.pos - mid).flat();
            const Fixed over = rel.dot(rd), side = abs(rel.dot(d));
            if (over > reach && over <= roll + reach && side <= len / 2 + reach && u.pos.z < groundHeight(u.pos.x, u.pos.y) + kFireTall) under.push_back(i);
            return;
        }
        const Vec3 rel = (u.pos - from).flat();
        const Fixed along = clamp(rel.dot(d), Fixed::zero(), len);
        if ((rel - d * along).lengthSq() >= reach * reach) return;
        const Vec3 p = from + (to - from) * (along / len);
        if (p.z - u.pos.z < u.stats.height) under.push_back(i);
    });
    std::sort(under.begin(), under.end());
    for (const uint32_t i : under) {
        Unit& u = units_[i];
        fireEvents_.push_back({FireEvent::Kind::Crush, u.pos, d, static_cast<int32_t>(s.obstacle), len, u.id, 0});
        const PlayerId side = u.owner;
        if (damage(u, kTreeCrush, nullptr, {DamageType::Blunt, d, u.pos + up(u.stats.height * 3 / 4), false, false})) creditFire(s.by, side);
        if (u.alive()) shakeMorale(u, kTreeCrushPanic);
    }
}

void World::landTree(uint32_t idx) {
    const auto& obstacles = config_.region->obstacles();
    const int32_t now = static_cast<int32_t>(tick_);
    SceneryFire& s = sceneryFires_[idx];
    const Obstacle& o = obstacles[s.obstacle];
    s.stage = 1;
    layTrunk(s, o);
    lying_.insert(std::lower_bound(lying_.begin(), lying_.end(), idx), idx);
    const Vec3 foot{o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)}, landTop = s.landTop;
    const Fixed len = max(Fixed::one(), (landTop - foot).length());
    fireEvents_.push_back({FireEvent::Kind::Land, (foot + landTop) * Fixed::fromRatio(1, 2), (landTop - foot) / len, static_cast<int32_t>(s.obstacle), len, kNoEntity, 0});
    const int32_t leans = s.leansOn;
    const bool rolls = s.settles > s.lands;
    // From a metre up its trunk to its top (its foot is where it stood).
    crushUnder(idx, foot + (landTop - foot) / len, landTop, {});
    // A tree it leans on catches from it, or burns down the sooner.
    if (!sceneryFires_[idx].blown && leans >= 0 && static_cast<size_t>(leans) < obstacles.size() && isTree(obstacles[static_cast<size_t>(leans)])) {
        const auto held = sceneryIndex_.find(static_cast<uint32_t>(leans));
        if (held == sceneryIndex_.end()) {
            igniteScenery(static_cast<uint32_t>(leans), sceneryFires_[idx].by);
        } else if (SceneryFire& h = sceneryFires_[held->second]; h.state == SceneryFire::State::Burning && h.falls > now) {
            h.falls = std::max(now + 1, h.falls - (h.falls - now) / 3);
        }
    }
    if (!rolls) settleTree(idx);
}

void World::settleTree(uint32_t idx) {
    const auto& obstacles = config_.region->obstacles();
    const int32_t now = static_cast<int32_t>(tick_);
    {
        SceneryFire& s = sceneryFires_[idx];
        const Obstacle& o = obstacles[s.obstacle];
        s.stage = 2;
        if (s.settles > s.lands) {
            const Vec3 foot{o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)};
            const Vec3 rolled = (s.foot + s.top - foot - s.landTop) * Fixed::fromRatio(1, 2);
            const Fixed len = max(Fixed::one(), (s.top - s.foot).length());
            fireEvents_.push_back({FireEvent::Kind::Settle, (s.foot + s.top) * Fixed::fromRatio(1, 2), (s.top - s.foot) / len, static_cast<int32_t>(s.obstacle), len, kNoEntity, 0});
            crushUnder(idx, foot, s.landTop, rolled);
        }
    }
    SceneryFire& s = sceneryFires_[idx];
    // In water it is out.
    if (s.state == SceneryFire::State::Fallen && douses((s.foot + s.top) * Fixed::fromRatio(1, 2))) {
        s.state = SceneryFire::State::Out;
        s.out = now;
        return;
    }
    if (s.state != SceneryFire::State::Fallen) return;
    // One time in three (35%) it sets the ground alight where it lies: under its burning top, or, where that ground
    // cannot burn (it is burnt already, or bare, or wet), under the nearest length of its trunk over ground that can
    // (held up, the embers drop from it to the ground beneath).
    const bool spark = static_cast<int32_t>(rng_.nextBelow(100)) < kRekindlePct;
    if (!spark || static_cast<int32_t>(fireCells_.size()) >= kFireCellsMost) return;
    const Vec3 foot = s.foot, top = s.top;
    const EntityId by = s.by;
    for (const Fixed along : kRekindleAlong) {
        Vec3 at = foot + (top - foot) * along;
        at.z = groundHeight(at.x, at.y);
        if (!canBurn(at)) continue;
        const bool lit = lightPool(at, FirePool::Source::Tree, GateState::kNoHolder, kCrown.burn, kCrown.burnTicks, by) != 0;
        sceneryFires_[idx].rekindled = lit;  // (lightPool may have added to sceneryFires_: looked up again)
        if (lit) return;
    }
}

void World::updateScenery() {
    if (sceneryAlight_.empty() && sceneryRejoin_.empty()) return;
    const int32_t now = static_cast<int32_t>(tick_);
    const auto& obstacles = config_.region->obstacles();
    bool done = false;
    // (By index: a tree that falls may light a pool that catches more, which are added at the end.)
    for (size_t n = 0; n < sceneryAlight_.size(); ++n) {
        const uint32_t idx = sceneryAlight_[n];
        const Obstacle& o = obstacles[sceneryFires_[idx].obstacle];
        const bool tree = isTree(o);
        if (sceneryFires_[idx].state == SceneryFire::State::Burning && now >= sceneryFires_[idx].falls) {
            if (tree) {
                fellTree(idx, Fixed::zero());
            } else if (o.kind == Obstacle::Kind::Log) {
                sceneryFires_[idx].state = SceneryFire::State::Out;
            } else {
                sceneryFires_[idx].state = SceneryFire::State::Gone;
                fireEvents_.push_back({FireEvent::Kind::Gone, o.pos, {}, static_cast<int32_t>(sceneryFires_[idx].obstacle), o.radius, kNoEntity, 0});
            }
        }
        if (tree && sceneryFires_[idx].state != SceneryFire::State::Burning) {
            if (sceneryFires_[idx].stage == 0 && now >= sceneryFires_[idx].lands) landTree(idx);
            if (sceneryFires_[idx].stage == 1 && now >= sceneryFires_[idx].settles) settleTree(idx);
        }
        SceneryFire& s = sceneryFires_[idx];
        if (s.state == SceneryFire::State::Fallen && now >= s.out) s.state = SceneryFire::State::Out;
        if (!stillMoving(s, o)) {
            done = true;
            continue;
        }
        // Its heat: timber beside a burning tree catches (a work, an engine).
        if (!tree || (s.state != SceneryFire::State::Burning && s.state != SceneryFire::State::Fallen) || (tick_ + s.obstacle) % kSec != 0) continue;
        const Vec3 at = s.state == SceneryFire::State::Fallen ? (s.foot + s.top) * Fixed::fromRatio(1, 2) : o.pos;
        if (!works_.empty()) igniteWorksNear(at, kTreeHeat);
        nearby(at.x, at.y, kTreeHeat + Fixed::fromInt(2), [&](uint32_t i) {
            Unit& u = units_[i];
            if (u.alive() && timber(u) && !douses(u.pos) && (u.pos - at).flat().length() - u.stats.radius < kTreeHeat) u.burning = std::max(u.burning, kTimberBurnTicks);
        });
    }
    if (done)
        std::erase_if(sceneryAlight_, [&](uint32_t idx) { return !stillMoving(sceneryFires_[idx], obstacles[sceneryFires_[idx].obstacle]); });
    if (!sceneryRejoin_.empty()) {
        sceneryAlight_.insert(sceneryAlight_.end(), sceneryRejoin_.begin(), sceneryRejoin_.end());
        std::sort(sceneryAlight_.begin(), sceneryAlight_.end());
        sceneryAlight_.erase(std::unique(sceneryAlight_.begin(), sceneryAlight_.end()), sceneryAlight_.end());
        sceneryRejoin_.clear();
    }
}

void World::updateFires() {
    const int32_t now = static_cast<int32_t>(tick_);
    if (!pools_.empty() || !fireCells_.empty()) {
        // The fronts run on.
        for (size_t k = 0; k < pools_.size(); ++k) {
            FirePool& pool = pools_[k];
            const int32_t age = now - pool.lit;
            if (age <= 0 || age % kSpreadEvery != 0 || age > *std::max_element(pool.grow.begin(), pool.grow.end()) + kSpreadEvery) continue;
            spreadPool(pool);
        }
        // Squares that have burnt out: burnt ground.
        bool gone = false;
        for (const FireCell& c : fireCells_) gone = gone || now >= c.out;
        if (gone) {
            size_t keep = 0;
            fireX0_ = 0, fireX1_ = -1, fireY0_ = 0, fireY1_ = -1;
            for (size_t i = 0; i < fireCells_.size(); ++i) {
                const FireCell c = fireCells_[i];
                if (now < c.out) {
                    if (fireX1_ < fireX0_) fireX0_ = fireX1_ = c.x, fireY0_ = fireY1_ = c.y;
                    fireX0_ = std::min(fireX0_, c.x), fireX1_ = std::max(fireX1_, c.x), fireY0_ = std::min(fireY0_, c.y), fireY1_ = std::max(fireY1_, c.y);
                    fireCells_[keep++] = c;
                    continue;
                }
                fireGround_[fireKey(c.x, c.y)] = kBurnt;
                if (!c.again) burnt_.push_back({c.x, c.y, now}), burntPlaces_ += placeSum(c.x, c.y);
                markFireNav(c.x, c.y, false, false);
                const auto it = std::lower_bound(pools_.begin(), pools_.end(), c.pool, [](const FirePool& p, uint32_t id) { return p.id < id; });
                if (it != pools_.end() && it->id == c.pool) --it->alight;
            }
            fireCells_.resize(keep);
            // No more are remembered than kBurntMost: the oldest tenth forgotten (the grass is back, and can burn).
            if (burnt_.size() > kBurntMost) {
                const size_t drop = kBurntMost / 10;
                for (size_t i = 0; i < drop; ++i) {
                    burntPlaces_ -= placeSum(burnt_[i].x, burnt_[i].y);
                    if (groundFire(burnt_[i].x, burnt_[i].y) == kBurnt) fireGround_.erase(fireKey(burnt_[i].x, burnt_[i].y));
                }
                burnt_.erase(burnt_.begin(), burnt_.begin() + static_cast<long>(drop));
                ++burntEpoch_;
            }
        }
        // A pool is over when it has run as far as it will and its last square is out.
        std::erase_if(pools_, [&](const FirePool& p) { return p.alight <= 0 && now - p.lit > *std::max_element(p.grow.begin(), p.grow.end()); });
    }
    updateScenery();
    // The pools as discs (fires()): each one's furthest burning square.
    fires_.clear();
    if (!pools_.empty()) {
        for (FirePool& p : pools_) p.extent = Fixed::zero();
        for (const FireCell& c : fireCells_) {
            const auto it = std::lower_bound(pools_.begin(), pools_.end(), c.pool, [](const FirePool& p, uint32_t id) { return p.id < id; });
            if (it == pools_.end() || it->id != c.pool) continue;
            const Fixed d = (cellMiddle(c.x, c.y) - it->at).flat().length() + Fixed::fromRatio(1, 2);
            it->extent = max(it->extent, d);
        }
        for (const FirePool& p : pools_)
            if (p.alight > 0) fires_.push_back({p.at, p.extent, p.burn, std::max(1, p.ends - now), p.owner});
    }
    if (!fireCells_.empty()) {
        // Satchels in it (laid, or rolled into it) go up a moment later: the chain's spark.
        for (Projectile& p : projectiles_) {
            if (p.kind != ProjectileKind::Bomb || p.fuse != 0 || (p.resting && douses(p.pos)) || !inFire(p.pos)) continue;
            if (p.pos.z > groundHeight(p.pos.x, p.pos.y) + kFireTall) continue;
            p.fuse = 4 + static_cast<int32_t>(rng_.nextBelow(8));
        }
        const bool second = tick_ % kSec == 0;
        for (Unit& u : units_) {
            if (!u.alive() || u.inAir()) continue;
            const int32_t x = cellOf(u.pos.x), y = cellOf(u.pos.y);
            if (x < fireX0_ - 1 || x > fireX1_ + 1 || y < fireY0_ - 1 || y > fireY1_ + 1) continue;
            if (u.pos.z > groundHeight(u.pos.x, u.pos.y) + kFireTall) continue;  // (on a wall or a tower over it)
            const int32_t here = groundFire(x, y), burn = here > 0 ? here & 0xFF : 0;
            // A satchel in a man's hands goes up in them (the satchel run's end: a Molotov at the carrier).
            if (burn > 0 && u.scav.satchel && !(u.scav.lit && u.scav.fuse <= 2)) {
                u.scav.fuse = 2;
                u.scav.lit = true;
            }
            // Timber in it or beside it catches (looked at once a second, each on its own tick).
            if (timber(u) && (tick_ + u.id) % kSec == 0) {
                bool beside = burn > 0;
                for (int32_t n = 0; n < 9 && !beside; ++n) beside = groundFire(x + n % 3 - 1, y + n / 3 - 1) > 0;
                if (beside) u.burning = std::max(u.burning, kTimberBurnTicks);
            }
            // In it: burned and frightened, as it takes the ground under him and each second he stays.
            if (burn <= 0 || (u.burnedTick != 0 && tick_ + 1 - u.burnedTick < static_cast<uint32_t>(kSec))) continue;
            u.burnedTick = tick_ + 1;
            const PlayerId side = u.owner;
            if (damage(u, burn, nullptr, {DamageType::Fire, u.facing, u.pos + up(u.stats.height / 3), false, false})) {
                // His death is the kill of whoever lit the pool.
                const auto it = std::lower_bound(pools_.begin(), pools_.end(), static_cast<uint32_t>(here >> 8), [](const FirePool& p, uint32_t id) { return p.id < id; });
                if (it != pools_.end() && it->id == static_cast<uint32_t>(here >> 8)) creditFire(it->by, side);
            }
            if (u.alive()) shakeMorale(u, kFirePanic);
        }
        // A gate with fire against it burns (once, however many pools lie against it).
        if (second && config_.region && !gates_.empty()) {
            const auto& gs = config_.region->gates();
            std::vector<uint32_t> near;
            for (const FirePool& f : pools_) {
                if (f.alight <= 0) continue;
                const auto g = config_.region->gatesNear(f.at.x, f.at.y);
                near.insert(near.end(), g.begin(), g.end());
            }
            std::sort(near.begin(), near.end());
            near.erase(std::unique(near.begin(), near.end()), near.end());
            for (const uint32_t i : near) {
                if (gates_[i].broken()) continue;
                // (A square alight at the doors, or just before them on either side, anywhere along them.)
                const Gate& g = gs[i];
                const Vec3 along = g.b - g.a;
                const int32_t steps = std::max(1, static_cast<int32_t>(along.flat().length().floorToInt()));
                bool alight = false;
                Vec3 where;
                for (int32_t k = 0; k <= steps && !alight; ++k) {
                    const Vec3 q = g.a + along * Fixed::fromRatio(k, steps);
                    for (const int32_t side : {0, 1, -1}) {
                        const Vec3 p = q + g.out * ((g.halfThick + Fixed::fromRatio(1, 2)) * side);
                        if (inFire(p)) alight = true, where = q;
                    }
                }
                if (alight) damageGate(static_cast<int>(i), kGateBurnPerSec, where, g.out * -Fixed::one());
            }
        }
    }
    // Timber alight burns on (the crew do not beat it out).
    for (Unit& u : units_) {
        if (u.burning <= 0) continue;
        if (!u.alive() || douses(u.pos)) {
            u.burning = 0;
            continue;
        }
        --u.burning;
        if ((tick_ + u.id) % kSec == 0) damage(u, kTimberBurnPerSec, nullptr, {DamageType::Fire, u.facing, u.pos + up(u.stats.height / 2), false, false});
    }
}

void World::rebuildFireIndex() {
    fireGround_.clear();
    burntPlaces_ = 0;
    for (const BurntCell& b : burnt_) fireGround_[fireKey(b.x, b.y)] = kBurnt, burntPlaces_ += placeSum(b.x, b.y);
    if (nav_)
        for (const auto& [cell, n] : fireNav_) nav_->setFire(cell, false);
    fireNav_.clear();
    fireX0_ = 0, fireX1_ = -1, fireY0_ = 0, fireY1_ = -1;
    nextPool_ = 1;
    for (FirePool& p : pools_) {
        p.alight = 0;
        nextPool_ = std::max(nextPool_, p.id + 1);
    }
    for (const FireCell& c : fireCells_) {
        const auto it = std::lower_bound(pools_.begin(), pools_.end(), c.pool, [](const FirePool& p, uint32_t id) { return p.id < id; });
        const bool mine = it != pools_.end() && it->id == c.pool;
        if (mine) ++it->alight;
        fireGround_[fireKey(c.x, c.y)] = packFire(mine ? it->burn : kOil.burn, c.pool);
        if (fireX1_ < fireX0_) fireX0_ = fireX1_ = c.x, fireY0_ = fireY1_ = c.y;
        fireX0_ = std::min(fireX0_, c.x), fireX1_ = std::max(fireX1_, c.x), fireY0_ = std::min(fireY0_, c.y), fireY1_ = std::max(fireY1_, c.y);
        markFireNav(c.x, c.y, true, false);
    }
    sceneryIndex_.clear();
    sceneryAlight_.clear();
    lying_.clear();
    sceneryRejoin_.clear();
    for (uint32_t i = 0; i < sceneryFires_.size(); ++i) {
        const SceneryFire& s = sceneryFires_[i];
        sceneryIndex_[s.obstacle] = i;
        const Obstacle* o = config_.region && s.obstacle < config_.region->obstacles().size() ? &config_.region->obstacles()[s.obstacle] : nullptr;
        if (s.state == SceneryFire::State::Burning || s.state == SceneryFire::State::Fallen || (o && stillMoving(s, *o))) sceneryAlight_.push_back(i);
        if (o && isTree(*o) && s.state != SceneryFire::State::Burning && (s.stage == 1 || s.stage == 2)) lying_.push_back(i);
    }
    fires_.clear();
    for (const FirePool& p : pools_)
        if (p.alight > 0) fires_.push_back({p.at, p.extent, p.burn, std::max(1, p.ends - static_cast<int32_t>(tick_)), p.owner});
    ++burntEpoch_;
}

void World::restoreFire(std::vector<FirePool> pools, std::vector<FireCell> cells, std::vector<BurntCell> burnt, std::vector<SceneryFire> scenery) {
    pools_ = std::move(pools);
    fireCells_ = std::move(cells);
    burnt_ = std::move(burnt);
    sceneryFires_ = std::move(scenery);
    std::sort(pools_.begin(), pools_.end(), [](const FirePool& a, const FirePool& b) { return a.id < b.id; });
    fireEvents_.clear();
    rebuildFireIndex();
    // A save made before trees fell as logs: each tree down is laid where it would have come to rest, as it lies now
    // (in the order they caught; nothing struck, nothing lit: that was done when it fell).
    bool posed = false;
    for (uint32_t i = 0; i < sceneryFires_.size() && config_.region; ++i) {
        SceneryFire& s = sceneryFires_[i];
        if (s.stage != SceneryFire::kUnposed) continue;
        const Obstacle& o = config_.region->obstacles()[s.obstacle];
        s.stage = 0;
        if (!isTree(o) || s.state == SceneryFire::State::Burning) continue;
        s.tipFrom = Fixed::zero();
        s.lean = fallRest(o, s.obstacle, s.dir, Fixed::zero(), s.leansOn);
        const Vec3 foot{o.pos.x, o.pos.y, groundHeight(o.pos.x, o.pos.y)};
        s.landTop = trunkPoint(foot, s.dir, o.height * SceneryFire::kTrunkLength, sin(s.lean), cos(s.lean));
        s.lands = s.falls;
        layTrunk(s, o);
        s.lands = s.settles = s.falls;
        s.stage = 2;
        lying_.insert(std::lower_bound(lying_.begin(), lying_.end(), i), i);
        posed = true;
    }
    if (posed) rebuildFireIndex();
}

void World::rebaseFires(int32_t by) {
    fireEvents_.clear();
    // (The next pool's number follows the last still alight, as it does in a game loaded from a save.)
    nextPool_ = 1;
    for (const FirePool& p : pools_) nextPool_ = std::max(nextPool_, p.id + 1);
    // (And whose hand lit it is forgotten: the men are put into the world anew, under other numbers.)
    for (FirePool& p : pools_) p.by = kNoEntity;
    for (SceneryFire& s : sceneryFires_) s.by = kNoEntity;
    for (FirePool& p : pools_) p.lit -= by, p.ends -= by;
    for (FireCell& c : fireCells_) c.lit -= by, c.out -= by;
    for (SceneryFire& s : sceneryFires_) {
        s.lit = std::max(BurntCell::kLongAgo, s.lit - by), s.falls = std::max(BurntCell::kLongAgo, s.falls - by), s.out = std::max(BurntCell::kLongAgo, s.out - by);
        s.lands = std::max(BurntCell::kLongAgo, s.lands - by), s.settles = std::max(BurntCell::kLongAgo, s.settles - by);
    }
    if (burnt_.empty()) return;
    // Burnt ground is kept as the land's own: cold, and row by row (as a save writes it and a load reads it, so the
    // game that goes on from a save and the one loaded from it hold the same).
    for (BurntCell& b : burnt_) b.since = BurntCell::kLongAgo;
    std::sort(burnt_.begin(), burnt_.end(), [](const BurntCell& a, const BurntCell& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    ++burntEpoch_;
}

uint64_t World::fireSum() const {
    if (pools_.empty() && fireCells_.empty() && burnt_.empty() && sceneryFires_.empty()) return 0;
    StateHasher h;
    for (const FirePool& f : pools_) {
        h.addU64(f.id);
        h.addU64(static_cast<uint64_t>(f.source) | (static_cast<uint64_t>(f.owner) << 8));
        h.addI64(f.at.x.raw);
        h.addI64(f.at.y.raw);
        h.addI64(f.lit);
        h.addI64(f.ends);
        h.addI64(f.burn);
        h.addI64(f.burnTicks);
        h.addI64(f.start.raw);
        for (const Fixed v : f.reach) h.addI64(v.raw);
        for (const int32_t v : f.grow) h.addI64(v);
        h.addU64(f.seed);
        h.addU64(f.by);
        h.addI64(f.alight);
        for (const uint8_t v : f.reached) h.addU64(v);
    }
    h.addU64(fireCells_.size());
    for (const FireCell& c : fireCells_) {
        h.addU64(fireKey(c.x, c.y));
        h.addI64(c.lit);
        h.addI64(c.out);
        h.addU64(c.pool | (c.again ? uint64_t{1} << 40 : 0));
    }
    // (Burnt ground by its count and the sum of its places, kept as it is added to: the same in whatever order it is held.)
    h.addU64(burnt_.size());
    h.addU64(burntPlaces_);
    h.addU64(sceneryFires_.size());
    for (const SceneryFire& s : sceneryFires_) {
        h.addU64(s.obstacle);
        h.addU64(static_cast<uint64_t>(s.state) | (s.rekindled ? 16u : 0u) | (s.blown ? 32u : 0u));
        h.addI64(s.lit);
        h.addI64(s.falls);
        h.addI64(s.out);
        h.addI64(s.dir.x.raw);
        h.addI64(s.dir.y.raw);
        h.addU64(s.by);
        // (Its fall: the pose it came down to and lies in, and when.)
        h.addI64(s.tipFrom.raw);
        h.addI64(s.lean.raw);
        for (const Vec3* v : {&s.landTop, &s.foot, &s.top}) h.addI64(v->x.raw), h.addI64(v->y.raw), h.addI64(v->z.raw);
        h.addI64(s.lands);
        h.addI64(s.settles);
        h.addI64(s.leansOn);
        h.addU64(s.stage);
    }
    return h.value() == 0 ? 1 : h.value();
}

bool World::burnGate(Unit& u) {
    // A thrower of fire with no foe worth a bottle: a foe's gate within his throw, not burning already, takes one.
    if (u.stats.ranged.kind != ProjectileKind::Molotov || !armed(u) || u.holdFire || !config_.region || keepsBottle(u)) return false;
    if (u.stats.satchels.count > 0 && u.ammo <= 1) return false;  // (the last bottle is for his satchels)
    const auto& gs = config_.region->gates();
    const Fixed reach = autoReach(u);
    int best = -1;
    Fixed bestD;
    Vec3 mark;
    for (size_t i = 0; i < gs.size(); ++i) {
        const GateState& st = gates_[i];
        if (st.broken() || st.holder == GateState::kNoHolder || st.holder == u.owner) continue;
        const Vec3 q = nearestOnGate(gs[i], u.pos);
        const Fixed d = (q - u.pos).flat().length();
        if (d > reach || douses(q)) continue;
        // (Burning already: fire at the doors, or just before them on his side.)
        const Vec3 toward = flatDirection(q, u.pos, {});
        if (inFire(q) || inFire(q + toward * (gs[i].halfThick + Fixed::fromRatio(1, 2)))) continue;
        if (best < 0 || d < bestD) best = static_cast<int>(i), bestD = d, mark = q;
    }
    if (best < 0) return false;
    u.facing = flatDirection(u.pos, mark, u.facing);
    if (readyToLoose(u)) fireAt(u, mark, false);
    return true;
}

}  // namespace illyria::sim
