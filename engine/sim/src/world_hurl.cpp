// A giant hurls boulders (docs/GAME_DESIGN.md, "Set pieces"). With foes crowded at a distance he takes up a boulder that
// lies near him, a rockslide's or a catapult's, or wrenches one out of the earth and leaves the hole; he raises it over
// his head, which takes him kHurlTicks and is plain to see, and throws it. It smashes where it comes down and rolls on,
// as any stone (world_boulder.cpp). Struck down or thrown off his feet with it raised, he drops it.
#include <algorithm>

#include "illyria/sim/ballistics.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

constexpr Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }
constexpr Fixed m(int64_t v) { return Fixed::fromInt(v); }
constexpr Vec3 up(Fixed z) { return {Fixed::zero(), Fixed::zero(), z}; }

// He throws at foes this far off and no nearer, at a crowd of so many within kCrowd of the one he aims at (or one great
// foe), with no friend of his that near the mark; and not with a foe already at his feet.
constexpr Fixed kNear = m(13), kFar = m(40), kCrowd = m(4), kFeet = m(7), kFriends = m(6);
constexpr int32_t kCrowdLeast = 3, kGreatHp = 200;
// A boulder lying this near he goes to; within his reach he lifts it.
constexpr Fixed kFetch = m(12), kReach = r(5, 2);
// Then this long before the next. (One torn from the ground costs him as long again.)
constexpr int32_t kBetween = 20 * kTicksPerSecond;
constexpr int32_t kLookEvery = kTicksPerSecond / 2;
// The throw: flatter than an engine's, and with a good deal less behind it.
constexpr Fixed kElevation = r(4, 5), kThrowMost = m(24), kBlast = m(2);
constexpr int32_t kHarm = 60;

Vec3 flatDir(const Vec3& from, const Vec3& to, const Vec3& fallback) {
    const Vec3 d = (to - from).flat();
    const Fixed len = d.length();
    return len == Fixed::zero() ? fallback : d / len;
}

}  // namespace

bool World::hurlMark(const Unit& u, Vec3& mark) const {
    Fixed best = kFar * kFar;
    bool found = false, crowded = false;
    nearby(u.pos.x, u.pos.y, kFar, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (crowded || !o.alive() || o.owner == u.owner || o.inAir() || o.fleeing()) return;
        const Fixed d = (o.pos - u.pos).flat().lengthSq();
        if (d < kFeet * kFeet) crowded = true;
        if (d < kNear * kNear || d >= best) return;
        // (On the march he throws at what is before him, and does not turn about for what he has passed.)
        if (u.hasMoveTarget && u.facing.dot(o.pos - u.pos) <= Fixed::zero()) return;
        int32_t foes = 0;
        bool friends = false;
        nearby(o.pos.x, o.pos.y, kFriends, [&](uint32_t k) {
            const Unit& x = units_[k];
            if (!x.alive() || x.inAir()) return;
            const Fixed near = (x.pos - o.pos).flat().lengthSq();
            if (x.owner == u.owner) friends = friends || near < kFriends * kFriends;
            else foes += near < kCrowd * kCrowd;
        });
        if (friends || (foes < kCrowdLeast && o.stats.maxHp < kGreatHp)) return;
        best = d;
        mark = o.pos;
        found = true;
    });
    return found && !crowded;
}

bool World::hurlStep(Unit& u) {
    if (u.stats.type != static_cast<uint8_t>(UnitType::Giants)) return false;
    if (u.hurl > 0) {  // it is over his head, or on its way there
        u.facing = flatDir(u.pos, u.hurlAt, u.facing);
        if (--u.hurl > 0) return true;
        // Where they are now, if they have only moved a little: he watches them.
        if (Vec3 now; hurlMark(u, now) && (now - u.hurlAt).flat().lengthSq() < kCrowd * kCrowd * 4) u.hurlAt = now;
        const Vec3 from = u.pos + u.facing + up(u.stats.height);
        throwBoulder(u, from, solveFixedElevation(from, u.hurlAt, kElevation, kThrowMost, config_.gravity).velocity);
        u.hurlCooldown += kBetween;
        return true;
    }
    if (u.hurlCooldown > 0) {
        --u.hurlCooldown;
        return false;
    }
    if (u.holdFire || u.routed || (tick_ + u.id) % kLookEvery != 0) return false;
    Vec3 mark;
    if (!hurlMark(u, mark)) return false;
    // The nearest boulder lying by.
    Projectile* stone = nullptr;
    Fixed nearest = kFetch * kFetch;
    for (Projectile& p : projectiles_) {
        if (p.kind != ProjectileKind::Stone || !p.resting || (p.body != Projectile::Body::Plain && p.body != Projectile::Body::Rock)) continue;
        if (abs(p.pos.z - u.pos.z) > m(3) || isWater(p.pos.x, p.pos.y)) continue;
        const Fixed d = (p.pos - u.pos).flat().lengthSq();
        if (d < nearest) nearest = d, stone = &p;
    }
    if (stone != nullptr && nearest <= kReach * kReach) {
        stone->ageTicks = kStoneTaken;  // gone from the ground (rollStone)
    } else if (stone != nullptr && !u.hasMoveTarget && !(u.hold || u.posted || u.stationed)) {
        u.hasMoveTarget = true;
        u.moveTarget = stone->pos;
        u.path.clear();
        u.pathIndex = 0;
        if (nav_) planPath(u, u.moveTarget);
        return false;
    } else {
        const Ground ground = groundAt(u.pos.x, u.pos.y);
        if (ground == Ground::Bridge || isWater(u.pos.x, u.pos.y) || surfaceBelow(u.pos.x, u.pos.y, u.pos.z + Fixed::one()) > groundHeight(u.pos.x, u.pos.y) + r(1, 2)) return false;
        const Vec3 at = u.pos + flatDir(u.pos, mark, u.facing) * m(2);
        hollow({at.x, at.y, groundHeight(at.x, at.y)}, r(8, 5), r(2, 5));
        u.hurlCooldown = kBetween;
    }
    u.hurlAt = mark;
    u.hurl = kHurlTicks;
    return true;
}

void World::throwBoulder(Unit& u, const Vec3& from, const Vec3& vel) {
    launchStone(u.owner, from, vel);
    Projectile& p = projectiles_.back();
    p.shooter = u.id;
    p.body = Projectile::Body::Rock;
    p.explosive.radius = kBlast;
    p.explosive.damage = kHarm;
}

void World::dropBoulder(Unit& u) {
    if (u.hurl <= 0) return;
    u.hurl = 0;
    u.hurlCooldown += kBetween;
    throwBoulder(u, u.pos + u.facing + up(u.stats.height * 2 / 3), u.facing);
}

}  // namespace illyria::sim
