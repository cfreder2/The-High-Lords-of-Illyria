// What a man is about where no order goes and no ground bears him (Unit::Errand): the dead that stand on a ruin's walls and
// leap down from them, what bursts out of its tomb, and those who come down in the light over it (conquest_wild.cpp).
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {
constexpr Fixed r(int64_t num, int64_t den) { return Fixed::fromRatio(num, den); }
constexpr int32_t kThrownAside = 8;  // m/s: whoever stands in the way of a charge out goes aside so fast, over and over
}  // namespace

void World::post(EntityId id, const Vec3& at, const Vec3& facing) {
    Unit* u = mutableUnit(id);
    if (!u || !u->alive()) return;
    u->errand = {};
    u->errand.kind = Unit::Errand::Kind::Post;
    u->pos = at;
    u->facing = facing;
    broadValid_ = false;
}

void World::standDown(EntityId id) {
    if (Unit* u = mutableUnit(id)) u->errand = {};
    broadValid_ = false;
}

void World::leap(EntityId id, const Vec3& to) {
    Unit* u = mutableUnit(id);
    if (!u || !u->alive() || u->airborne) return;
    u->errand = {};
    // Up a hand's breadth or two, and down on the spot: the time it takes is that of the fall.
    const Fixed drop = max(u->pos.z - to.z, Fixed::zero()), rise = r(1, 2), g = config_.gravity;
    const Fixed time = sqrt(rise * 2 / g) + sqrt((drop + rise) * 2 / g);
    u->vel = (to - u->pos).flat() / time + Vec3{Fixed::zero(), Fixed::zero(), sqrt(rise * 2 * g)};
    if (const Vec3 way = (to - u->pos).flat(); way.lengthSq() > r(1, 100)) u->facing = way / way.length();
    u->errand.kind = Unit::Errand::Kind::Leap;
    u->airborne = true;
}

void World::rush(EntityId id, std::vector<Vec3> way, Fixed speed, int32_t wait) {
    Unit* u = mutableUnit(id);
    if (!u || !u->alive() || way.empty()) return;
    u->errand = {};
    u->errand.kind = Unit::Errand::Kind::Rush;
    u->errand.wait = wait;
    u->errand.speed = speed;
    u->errand.way = std::move(way);
    u->pos = u->errand.way.front();
    if (u->errand.way.size() > 1)
        if (const Vec3 to = (u->errand.way[1] - u->pos).flat(); to.lengthSq() > r(1, 100)) u->facing = to / to.length();
    broadValid_ = false;
}

void World::descend(EntityId id, Fixed height, int32_t wait) {
    Unit* u = mutableUnit(id);
    if (!u || !u->alive()) return;
    u->errand = {};
    u->errand.kind = Unit::Errand::Kind::Descend;
    u->errand.wait = wait;
    u->errand.way = {u->pos};
    u->pos.z += height;
    broadValid_ = false;
}

bool World::sheltered(const Vec3& at, const Vec3& from) const {
    const auto chest = [](const Vec3& p) { return p + Vec3{Fixed::zero(), Fixed::zero(), r(6, 5)}; };
    return clearingTan(chest(from), chest(at), r(1, 4), 0xFF) > r(11, 10);
}

void World::shelter(EntityId id, int32_t ticks) {
    if (Unit* u = mutableUnit(id)) u->shelter = ticks;
}

void World::errandTick(Unit& u) {
    Unit::Errand& e = u.errand;
    if (e.wait > 0) {
        --e.wait;
        return;
    }
    switch (e.kind) {
        case Unit::Errand::Kind::None:
        case Unit::Errand::Kind::Post: return;
        case Unit::Errand::Kind::Leap:  // (caught up before he landed)
            e = {};
            return;
        case Unit::Errand::Kind::Descend: {
            // Slower the nearer the ground, and set down on it without a jar.
            const Fixed left = u.pos.z - e.way.front().z;
            u.pos.z -= (r(6, 5) + left * r(2, 5)) * kTickDt;
            if (u.pos.z > e.way.front().z) return;
            u.pos.z = e.way.front().z;
            e = {};
            return;
        }
        case Unit::Errand::Kind::Rush: break;
    }
    Fixed step = e.speed * kTickDt;
    Vec3 along = u.facing;
    while (e.at < e.way.size() && step > Fixed::zero()) {
        const Vec3 to = e.way[e.at] - u.pos;
        const Fixed far = to.flat().length();
        if (far <= step) {
            u.pos = e.way[e.at++];
            step -= far;
            continue;
        }
        along = to.flat() / far;
        u.pos += to * (step / far);
        step = Fixed::zero();
    }
    u.facing = along;
    // Whoever is in the way is thrown out of it, to the side he stands on.
    const Vec3 across{-along.y, along.x, Fixed::zero()};
    const Fixed reach = u.stats.radius + r(7, 10);
    for (Unit& o : units_) {
        if (!o.alive() || o.owner == u.owner || o.inAir() || o.offHisFeet() || o.errand.on()) continue;
        const Vec3 off = o.pos - u.pos;
        if (abs(off.z) > Fixed::fromInt(3)) continue;
        const Fixed room = reach + o.stats.radius;
        if (abs(off.x) > room || abs(off.y) > room || off.flat().lengthSq() > room * room) continue;
        const Vec3 out = across * (off.dot(across) < Fixed::zero() ? -Fixed::one() : Fixed::one()) + along * r(2, 5);
        const Fixed v = Fixed::fromInt(kThrownAside) * (o.stats.mass > Fixed::fromInt(6) ? r(1, 2) : Fixed::one());
        knock(o, out / out.length(), v * o.stats.mass);
    }
    if (e.at >= e.way.size()) e = {};
}

}  // namespace illyria::sim
