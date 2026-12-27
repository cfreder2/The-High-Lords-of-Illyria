// Riders and their mounts: two lives, one soldier. A blow takes the one it can reach: an arrow or a blade the beast, a spear or a
// pike the man in the saddle, a giant (and a blast, fire, a fall, whatever is too big to choose) both. When either dies they
// part: the mount falls and throws him, and he gets up and fights on on foot; or he falls, and it runs from
// the field and fights nobody. Neither has the other again: he who has lost his mount stays on foot.

#include <algorithm>

#include "illyria/sim/hash.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {
constexpr Vec3 up(Fixed z) { return {Fixed::zero(), Fixed::zero(), z}; }
Vec3 normalized(const Vec3& v) {
    const Fixed len = v.length();
    return len == Fixed::zero() ? v : v / len;
}
constexpr Fixed kHugeMass = Fixed::fromInt(8);          // a giant's: his blow takes horse and man together
constexpr Fixed kSaddle = Fixed::fromRatio(9, 10);      // how high he sits
constexpr Fixed kThrownFrom = Fixed::fromRatio(5, 2);   // m/s he leaves it with
constexpr int32_t kParted = 120;                        // his nerve, thousandths
constexpr uint32_t kLooseTicks = 25 * kTicksPerSecond;  // it runs so long, and is gone
constexpr uint32_t kCarcassTicks = 600 * kTicksPerSecond;
constexpr size_t kMostMounts = 240;                     // lying and loose; past it the oldest go
}  // namespace

Blow::Takes World::struckOf(const Unit& target, const Unit* attacker, const Blow& blow) const {
    (void)target;
    using Takes = Blow::Takes;
    if (blow.takes != Takes::ByWeapon) return blow.takes;
    if (blow.blast || blow.type == DamageType::Fire || blow.type == DamageType::Explosive) return Takes::Both;
    if (blow.missile) return Takes::Mount;
    if (attacker == nullptr || attacker->stats.mass >= kHugeMass) return Takes::Both;
    return attacker->stats.melee.spear ? Takes::Rider : Takes::Mount;
}

void World::part(Unit& u, const Blow& blow, bool mountFell) {
    if (mounts_.size() >= kMostMounts) mounts_.erase(mounts_.begin());
    LooseMount m;
    m.id = nextMount_++;
    m.type = u.stats.type;
    m.owner = u.owner;
    m.rider = u.id;
    m.pos = u.pos;
    m.facing = u.facing;
    m.fallen = mountFell;
    m.since = m.fellTick = tick_;
    m.cause = blow.type;
    mounts_.push_back(m);

    const Vec3 flat = blow.dir.flat();
    const Vec3 way = flat == Vec3{} ? u.facing : normalized(flat);
    u.afoot = true;
    u.mountHp = 0;
    u.stats = unhorsed(u.stats);
    u.flight = Unit::Flight::Grounded;
    u.stamina = 0;
    u.momentum = u.chargeGrade = Fixed::zero();
    u.wheel = 0;
    u.running = false;
    u.wind = wholeWind(u);
    // Out of the saddle: over its shoulder and on to the ground, where he lies till he has his breath (World::updateAirborne).
    u.pos.z += kSaddle;
    u.vel = way * kThrownFrom + up(kThrownFrom);
    u.airborne = u.tumbling = true;
    if (!u.tossed && !u.routed && !u.rallyBack) u.tossed = true, u.brokeAt = m.pos;
    if (mountFell) shakeMorale(u, kParted);
}

void World::restoreMount(EntityId id, int32_t mountHp) {
    Unit* u = mutableUnit(id);
    if (!u || !u->alive()) return;
    const UnitStats fresh = unitStats(static_cast<UnitType>(u->stats.type));
    if (fresh.mountHp <= 0) return;
    if (mountHp == 0 && !u->afoot) {
        u->afoot = true;
        u->mountHp = 0;
        u->stats = unhorsed(u->stats);
        u->wind = wholeWind(*u);
    } else if (mountHp != 0 && !u->afoot) {  // (nobody mounts again)
        u->mountHp = mountHp < 0 ? fresh.mountHp : std::min(mountHp, fresh.mountHp);
    }
    broadValid_ = false;
}

void World::stepMounts() {
    if (mounts_.empty()) return;
    std::erase_if(mounts_, [&](const LooseMount& m) { return tick_ - m.since > (m.fallen ? kCarcassTicks : kLooseTicks); });
    for (LooseMount& m : mounts_) {
        if (m.fallen) continue;
        const UnitStats ridden = unitStats(static_cast<UnitType>(m.type));
        if ((tick_ + m.id) % 6 == 0) {
            // Away from whoever is about, on the way it is already going, and round what is in its way.
            Vec3 from{};
            nearby(m.pos.x, m.pos.y, Fixed::fromInt(18), [&](uint32_t i) {
                const Unit& o = units_[i];
                if (!o.alive()) return;
                const Vec3 off = (m.pos - o.pos).flat();
                const Fixed d = off.length();
                if (d > Fixed::zero()) from += off / (d * max(d, Fixed::one()));
            });
            const Vec3 want = normalized(m.facing + from * Fixed::fromInt(2)), side{-want.y, want.x, Fixed::zero()};
            const int32_t hand = m.id % 2 ? 1 : -1;
            for (const int32_t turn : {0, 1, -1, 2, -2, 4, -4, 9, -9}) {
                const Vec3 way = normalized(want * Fixed::fromRatio(turn == 9 || turn == -9 ? -1 : 2, 2) + side * Fixed::fromRatio(turn * hand, 2));
                const Vec3 ahead = m.pos + way * Fixed::fromInt(5);
                if (isWater(ahead.x, ahead.y) || (nav_ && !nav_->clearLine(m.pos, ahead, ridden.gait))) continue;
                m.facing = way;
                break;
            }
        }
        m.going = {};
        const Vec3 next = m.pos + m.facing * (ridden.moveSpeed * kTickDt);
        if (isWater(next.x, next.y) || (nav_ && !nav_->clearLine(m.pos, next, ridden.gait))) continue;
        m.pos = {next.x, next.y, groundHeight(next.x, next.y)};
        m.going = m.facing * ridden.moveSpeed;
    }
}

void World::hashMounts(StateHasher& h) const {
    if (mounts_.empty()) return;  // (battles without them hash as before)
    h.addU64(nextMount_);
    for (const LooseMount& m : mounts_) {
        h.addU64(m.id);
        h.addU64(m.type);
        h.addU64(m.owner);
        h.addU64(m.fallen);
        h.addU64(m.since);
        for (const Vec3* v : {&m.pos, &m.facing}) h.addI64(v->x.raw), h.addI64(v->y.raw), h.addI64(v->z.raw);
    }
}

}  // namespace illyria::sim
