// Set pieces (docs/GAME_DESIGN.md, "Set pieces"): the things a battlefield has standing ready. A rockslide chocked on a
// brow, a stack of logs on a slope, a rack of powder kegs, a tall standing stone. A man sent to one (Command::Spring), or
// one who comes to stand at its lever with the foe in its way and his friends out of it, sets it going; so does a blast
// beside it or a boulder rolled into it. What comes off it is the boulder's own physics (world_boulder.cpp): it knows no
// side. A column brings down the next column it falls on, and a keg the kegs near it: they chain.
//
// Also the powder keg itself, and the sandbox's powers (a meteor, lightning, a shove, a whirlwind).
//
// All integers and Fixed; the only chance is the world's own dice.
#include <algorithm>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

constexpr Vec3 up(Fixed z) { return {Fixed::zero(), Fixed::zero(), z}; }
constexpr Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }
constexpr Fixed m(int64_t v) { return Fixed::fromInt(v); }

Vec3 flatUnit(const Vec3& v, const Vec3& fallback) {
    const Vec3 f = v.flat();
    const Fixed len = f.length();
    return len == Fixed::zero() ? fallback : f / len;
}
Vec3 across(const Vec3& d) { return {-d.y, d.x, Fixed::zero()}; }

// He works it from this near its lever.
constexpr Fixed kLeverReach = r(5, 2);
// Of himself, a man at the lever sets it going with this many foes in its way, and none of his own.
constexpr int32_t kOwnAccordFoes = 4;
// The pieces of a set piece go this many ticks apart, at this speed (a slope does the rest).
constexpr int32_t kRockGap = 5, kLogGap = 9, kKegGap = 12;
constexpr Fixed kRockSpeed = m(8), kLogSpeed = m(7), kKegSpeed = m(8);
constexpr int32_t kRackFuse = 3 * kTicksPerSecond;
// A keg lit by hand: long enough to be away from it.
constexpr int32_t kHandFuse = 7 * kTicksPerSecond / 2;
constexpr Fixed kHandRoll = m(9);
// A keg that strikes something standing this hard is stove in, and goes up if it is lit.
constexpr Fixed kStoveIn = m(5);
// A column's half width, and what falls with it.
constexpr Fixed kColumnHalf = r(6, 5);
constexpr int32_t kColumnWound = 260;
// Set pieces are solid: a man is put out of this much of them.
Fixed bodyOf(const Trap& t) { return t.kind == Trap::Kind::Column ? kColumnHalf : r(8, 5); }

}  // namespace

Vec3 Trap::lever() const { return pos - dir * (kind == Kind::Column ? r(11, 5) : m(3)); }
Fixed Trap::reach() const { return kind == Kind::Column ? height : kind == Kind::Kegs ? m(34) : m(60); }
Fixed Trap::halfWide() const { return kind == Kind::Column ? m(2) : kind == Kind::Giant ? m(3) : kind == Kind::Logs ? m(4) : m(6); }

Explosive World::kegBlast() {
    Explosive e;
    e.radius = m(9);
    e.damage = 170;
    e.impulse = m(17);
    e.bounce = r(1, 5);
    return e;
}

EntityId World::placeKeg(const Vec3& pos, const Vec3& vel, int32_t fuse, PlayerId owner) {
    Projectile p;
    p.id = nextId_++;
    p.owner = owner;
    p.kind = ProjectileKind::Bomb;
    p.body = Projectile::Body::Keg;
    p.pos = pos;
    p.vel = vel;
    p.explosive = kegBlast();
    p.fuse = fuse;
    p.cause = DamageType::Explosive;
    if (vel == Vec3{} && pos.z <= surfaceBelow(pos.x, pos.y, pos.z + Fixed::one()) + r(1, 10)) {
        p.resting = true;
        p.pos.z = surfaceBelow(pos.x, pos.y, pos.z + Fixed::one());
    }
    projectiles_.push_back(p);
    return p.id;
}

EntityId World::launchBody(Projectile::Body body, PlayerId owner, const Vec3& pos, const Vec3& vel) {
    const EntityId id = launchStone(owner, pos, vel);
    projectiles_.back().body = body;
    if (body == Projectile::Body::Giant) {
        projectiles_.back().explosive.radius = m(5);
        projectiles_.back().explosive.damage = 220;
    }
    return id;
}

bool World::rollKeg(Projectile& p) {
    if (p.resting) return false;
    const Vec3 prev = p.pos;
    const StoneStep step = stepStone(p);
    if (step.met == StoneStep::Met::Water) impacts_.push_back({ImpactEvent::Kind::Splash, step.at, up(Fixed::one()), p.id, kNoEntity, false, step.blow});
    if (step.met == StoneStep::Met::Bounce) impacts_.push_back({ImpactEvent::Kind::Bounce, step.at, p.vel, p.id, kNoEntity, false, step.blow / 2});
    if (step.met == StoneStep::Met::Obstacle && step.blow > kStoveIn && p.fuse > 0) return true;
    // Whom it bowls over: knocked down more than hurt.
    const Fixed speed = p.vel.flat().length();
    if (speed < m(4) || p.landed) return false;
    const Vec3 dir = p.vel.flat() / speed;
    const Vec3 mid = (prev + p.pos) * r(1, 2);
    Unit* hit = nullptr;
    nearby(mid.x, mid.y, m(3), [&](uint32_t k) {
        Unit& u = units_[k];
        if (!u.alive() || u.inAir() || (hit != nullptr && hit->id < u.id)) return;
        const Fixed reach = u.stats.radius + r(1, 2);
        if ((u.pos - mid).flat().lengthSq() > reach * reach || p.pos.z > u.pos.z + u.stats.height || u.id == p.shooter) return;
        hit = &u;
    });
    if (hit == nullptr) return false;
    const bool killed = damage(*hit, static_cast<int32_t>((speed * 3 / 2).floorToInt()), nullptr, {DamageType::Blunt, p.vel, hit->pos + up(hit->stats.height / 2)});
    impacts_.push_back({ImpactEvent::Kind::Hit, hit->pos + up(hit->stats.height / 2), dir, p.id, hit->id, killed, {}, -1, DamageType::Blunt});
    knock(*hit, dir, speed * r(4, 5));
    p.vel = p.vel * r(3, 4);
    return false;
}

void World::jolt(const Vec3& at, Fixed radius, const Vec3& dir, bool traps, EntityId by) {
    const bool blast = traps && dir == Vec3{};  // (a blast throws and lights the kegs near it itself: World::explode)
    for (Projectile& p : projectiles_) {
        if (blast || p.body != Projectile::Body::Keg || p.fuse < 0 || (p.fuse > 0 && p.fuse <= 6)) continue;
        if ((p.pos - at).lengthSq() >= radius * radius || (p.resting && douses(p.pos))) continue;
        p.fuse = 4;
        if (p.shooter == kNoEntity) p.shooter = by;
    }
    for (size_t i = 0; traps && i < traps_.size(); ++i) {
        const Trap& t = traps_[i];
        const Fixed reach = radius + bodyOf(t);
        if (!t.ready() || (t.pos - at).flat().lengthSq() >= reach * reach || abs(t.pos.z - at.z) > m(6)) continue;
        // A column goes the way it is struck; away from a blast.
        const Vec3 way = dir.flat() == Vec3{} ? flatUnit(t.pos - at, t.dir) : flatUnit(dir, t.dir);
        springTrap(i, t.kind == Trap::Kind::Column && !t.leans ? &way : nullptr);
    }
}

size_t World::placeTrap(Trap t) {
    t.dir = flatUnit(t.dir, {Fixed::one(), Fixed::zero(), Fixed::zero()});
    t.pos.z = groundHeight(t.pos.x, t.pos.y);
    if (t.kind == Trap::Kind::Column && t.height <= Fixed::zero()) t.height = m(12);
    t.count = t.kind == Trap::Kind::Giant ? 1 : std::clamp(t.count, 1, 9);
    traps_.push_back(t);
    return traps_.size() - 1;
}

void World::springTrap(size_t i, const Vec3* dir) {
    if (i >= traps_.size() || !traps_[i].ready()) return;
    traps_[i].sprung = static_cast<int32_t>(tick_);
    if (dir != nullptr) traps_[i].dir = flatUnit(*dir, traps_[i].dir);
    impacts_.push_back({ImpactEvent::Kind::Struck, traps_[i].pos + up(Fixed::one()), traps_[i].dir, kNoEntity, kNoEntity, false, m(60), static_cast<int32_t>(traps_[i].kind == Trap::Kind::Column ? Structure::Rock : Structure::Timber)});
}

void World::trapToll(size_t i, PlayerId side, int32_t& foes, int32_t& friends) const {
    foes = friends = 0;
    const Trap& t = traps_[i];
    const Fixed reach = t.reach(), half = t.halfWide();
    const Vec3 mid = t.pos + t.dir * (reach / 2);
    nearby(mid.x, mid.y, reach / 2 + half, [&](uint32_t k) {
        const Unit& u = units_[k];
        if (!u.alive() || u.inAir()) return;
        const Vec3 rel = (u.pos - t.pos).flat();
        const Fixed along = rel.dot(t.dir), wide = abs(rel.dot(across(t.dir)));
        if (along < Fixed::one() || along > reach || wide > half + along / 10) return;
        ++(u.owner == side ? friends : foes);
    });
}

void World::startSpring(Unit& u, const Command& cmd) {
    Vec3 to;
    if (cmd.objectIndex >= 0) {
        if (static_cast<size_t>(cmd.objectIndex) >= traps_.size() || !traps_[static_cast<size_t>(cmd.objectIndex)].ready()) return;
        to = traps_[static_cast<size_t>(cmd.objectIndex)].lever();
    } else {
        const Projectile* keg = nullptr;
        for (const Projectile& p : projectiles_)
            if (p.id == cmd.targetUnit && p.body == Projectile::Body::Keg) keg = &p;
        if (keg == nullptr) return;
        to = keg->pos + flatUnit(u.pos - keg->pos, u.facing) * r(6, 5);
    }
    to.z = groundHeight(to.x, to.y);
    beginMove(u, to, Fixed::zero(), {});
    planPath(u, to);
    if (cmd.objectIndex >= 0) u.trap = cmd.objectIndex;
    else u.keg = cmd.targetUnit;
}

void World::loose(Trap& t) {
    const int32_t gap = t.kind == Trap::Kind::Rocks ? kRockGap : t.kind == Trap::Kind::Logs ? kLogGap : kKegGap;
    if (t.loosed >= t.count || static_cast<int32_t>(tick_) - t.sprung < 6 + t.loosed * gap) return;
    const int32_t k = t.loosed++;
    // Fanned out across its front, each a little its own way.
    const Fixed side = m((k % 3) - 1) * (t.kind == Trap::Kind::Rocks ? r(17, 10) : r(6, 5));
    const Fixed skew = rng_.nextSigned() / 12, pace = r(9, 10) + rng_.nextUnit() / 5;
    const Vec3 way = flatUnit(t.dir + across(t.dir) * (skew + side / 30), t.dir);
    Vec3 at = t.pos + t.dir * r(3, 2) + across(t.dir) * (t.kind == Trap::Kind::Logs || t.kind == Trap::Kind::Giant ? Fixed::zero() : side);
    at.z = surfaceBelow(at.x, at.y, at.z + m(3)) + r(1, 5);
    if (t.kind == Trap::Kind::Kegs) {
        placeKeg(at, way * (kKegSpeed * pace), kRackFuse + k * 6);
        return;
    }
    const bool logs = t.kind == Trap::Kind::Logs;
    launchBody(logs ? Projectile::Body::Log : t.kind == Trap::Kind::Giant ? Projectile::Body::Giant : Projectile::Body::Rock, GateState::kNoHolder, at, way * ((logs ? kLogSpeed : kRockSpeed) * pace));
    projectiles_.back().landed = true;  // (off its chock and rolling: no smash where it starts)
}

void World::fellColumn(Trap& t) {
    t.fallen = true;
    const Vec3 side = across(t.dir);
    const Vec3 mid = t.pos + t.dir * (t.height / 2);
    // Dust along the whole of it.
    for (int32_t k = 1; k <= 4; ++k) {
        Vec3 at = t.pos + t.dir * (t.height * k / 4);
        at.z = groundHeight(at.x, at.y);
        impacts_.push_back({ImpactEvent::Kind::Smash, at, up(Fixed::one()), kNoEntity, kNoEntity, false, m(3), -1, DamageType::Blunt});
        dent(at, m(2 + 3 * k), r(5, 2));  // (its head comes down the hardest)
    }
    nearby(mid.x, mid.y, t.height / 2 + m(4), [&](uint32_t k) {
        Unit& u = units_[k];
        if (!u.alive()) return;
        const Vec3 rel = (u.pos - t.pos).flat();
        const Fixed along = rel.dot(t.dir), off = rel.dot(side);
        if (along < -u.stats.radius || along > t.height + u.stats.radius || u.pos.z > t.pos.z + m(5)) return;
        const Vec3 out = side * (off < Fixed::zero() ? -Fixed::one() : Fixed::one());
        if (abs(off) > kColumnHalf + u.stats.radius) {
            if (abs(off) < kColumnHalf + m(3)) {  // beside it: off his feet, and shaken
                knock(u, out, m(4));
                shakeMorale(u, 80);
            }
            return;
        }
        const Vec3 centre = u.pos + up(u.stats.height / 2);
        const bool killed = damage(u, kColumnWound, nullptr, {DamageType::Blunt, out - up(Fixed::one()), centre, false, true});
        impacts_.push_back({ImpactEvent::Kind::Hit, centre, out, kNoEntity, u.id, killed, {}, -1, DamageType::Blunt});
        if (killed && u.death.kind == DeathKind::Gibbed) spawnGibs(u, u.pos - out, m(7));
    });
    // The next stone it falls on, and any keg under it.
    for (int32_t k = 1; k <= 6; ++k) {
        Vec3 at = t.pos + t.dir * (t.height * k / 6);
        at.z = groundHeight(at.x, at.y);
        jolt(at, m(2), t.dir, true);
    }
    // Its head breaks off and rolls on.
    Vec3 head = t.pos + t.dir * (t.height + Fixed::one());
    head.z = groundHeight(head.x, head.y) + r(1, 5);
    launchBody(Projectile::Body::Rock, GateState::kNoHolder, head, t.dir * m(9));
    projectiles_.back().landed = true;
}

void World::updateTraps() {
    const std::vector<Called> called = std::move(called_);
    called_.clear();
    for (const Called& c : called) strikeCalled(c);
    updateWhirls();
    // Men come to what they were sent to work.
    for (Unit& u : units_) {
        if (u.trap < 0 && u.keg == kNoEntity) continue;
        if (!u.alive() || u.routed) {
            u.trap = -1;
            u.keg = kNoEntity;
            continue;
        }
        if (u.trap >= 0) {
            const size_t i = static_cast<size_t>(u.trap);
            if (i >= traps_.size() || !traps_[i].ready()) {
                u.trap = -1;
            } else if ((u.pos - traps_[i].lever()).flat().lengthSq() <= kLeverReach * kLeverReach) {
                u.facing = traps_[i].dir;
                u.hasMoveTarget = false;
                u.trap = -1;
                springTrap(i);
            } else if (!u.hasMoveTarget) {
                u.trap = -1;  // (no way there)
            }
            continue;
        }
        Projectile* keg = nullptr;
        for (Projectile& p : projectiles_)
            if (p.id == u.keg) keg = &p;
        if (keg == nullptr || keg->fuse != 0) {
            u.keg = kNoEntity;
        } else if ((keg->pos - u.pos).flat().lengthSq() <= m(4)) {
            // Lit, and off it goes the way he came at it; and he away from it.
            const Vec3 way = flatUnit(keg->pos - u.pos, u.facing);
            keg->fuse = kHandFuse;
            keg->shooter = u.id;
            keg->owner = u.owner;
            keg->vel = way * kHandRoll;
            keg->resting = false;
            keg->ageTicks = 0;
            u.keg = kNoEntity;
            u.facing = way;
            const Vec3 back = u.pos - way * m(14);
            beginMove(u, standable(back) ? back : u.pos, Fixed::zero(), way);
        } else if (!u.hasMoveTarget) {
            u.keg = kNoEntity;
        }
    }
    for (size_t i = 0; i < traps_.size(); ++i) {
        if (traps_[i].ready()) {
            const Trap t = traps_[i];
            // Solid; and a man who stands at its lever sets it going himself when it will hurt the foe and none of his own.
            const Vec3 lever = t.lever();
            const Fixed body = bodyOf(t);
            Unit* hand = nullptr;
            nearby(t.pos.x, t.pos.y, m(6), [&](uint32_t k) {
                Unit& u = units_[k];
                if (!u.alive() || u.inAir() || abs(u.pos.z - t.pos.z) > m(5)) return;
                const Vec3 off = (u.pos - t.pos).flat();
                const Fixed keep = body + u.stats.radius;
                if (off.lengthSq() < keep * keep) {
                    const Vec3 to = t.pos + flatUnit(off, -t.dir) * keep;
                    if (standable(to)) u.pos = {to.x, to.y, surfaceBelow(to.x, to.y, u.pos.z + Fixed::one())};
                }
                if (u.routed || u.stats.gait == Gait::Wheeled || (u.pos - lever).flat().lengthSq() > kLeverReach * kLeverReach) return;
                if (hand == nullptr || u.id < hand->id) hand = &u;
            });
            if (hand != nullptr && (tick_ + i) % 15 == 0) {
                int32_t foes = 0, friends = 0;
                trapToll(i, hand->owner, foes, friends);
                if (foes >= kOwnAccordFoes && friends == 0) springTrap(i);
            }
            continue;
        }
        if (traps_[i].kind != Trap::Kind::Column) {
            loose(traps_[i]);
        } else if (!traps_[i].fallen && static_cast<int32_t>(tick_) - traps_[i].sprung >= kColumnFallTicks) {
            Trap t = traps_[i];
            fellColumn(t);
            traps_[i] = t;
        }
    }
}

void World::callMeteor(const Vec3& at) {
    Projectile p;
    p.id = nextId_++;
    p.owner = GateState::kNoHolder;
    p.kind = ProjectileKind::Fireball;
    p.body = Projectile::Body::Giant;
    p.pos = {at.x - m(28), at.y - m(16), groundHeight(at.x, at.y) + m(90)};
    // It is to be at `at` in a second and a half.
    const Fixed t = r(3, 2);
    p.vel = {m(28) / t, m(16) / t, -(m(90) / t) + config_.gravity * t / 2};
    p.explosive = kegBlast();
    p.explosive.radius = m(13);
    p.explosive.damage = 260;
    p.explosive.impulse = m(24);
    p.cause = DamageType::Fire;
    projectiles_.push_back(p);
}

void World::callLightning(const Vec3& at) { called_.push_back({0, at, {}, {}}); }
void World::shove(const Vec3& at, Fixed radius, Fixed speed, EntityId spare) { called_.push_back({1, at, radius, speed, spare}); }

void World::forsake(PlayerId owner) { called_.push_back({3, {}, Fixed::fromInt(owner), {}}); }

void World::frostBurst(EntityId by, Fixed radius, int32_t harm) { called_.push_back({4, {}, radius, Fixed::fromInt(harm), by}); }

void World::strikeCalled(const Called& c) {
    if (c.kind == 4) {
        const Unit* from = findUnit(c.by);
        if (!from || !from->alive()) return;
        const Vec3 at = from->pos;
        const PlayerId owner = from->owner;
        for (size_t i = 0; i < units_.size(); ++i) {
            Unit& u = units_[i];
            if (!u.present() || !u.alive() || u.owner == owner) continue;
            const Fixed d = (u.pos - at).flat().length();
            if (d >= c.a) continue;
            const Fixed share = Fixed::one() - d / c.a * r(2, 3);
            const Vec3 way = flatUnit(u.pos - at, u.facing);
            knock(u, way, m(7) * share * u.stats.mass);
            Blow blow;
            blow.type = DamageType::Blunt;
            blow.dir = way;
            damage(u, std::max<int32_t>(1, static_cast<int32_t>((c.b * share).floorToInt())), mutableUnit(c.by), blow);
        }
        impacts_.push_back({ImpactEvent::Kind::Smash, {at.x, at.y, groundHeight(at.x, at.y)}, up(Fixed::one()), kNoEntity, kNoEntity, false, c.a / 2, -1, DamageType::Blunt});
        return;
    }
    if (c.kind == 3) {
        Blow blow;
        blow.type = DamageType::Blunt;
        for (size_t i = 0; i < units_.size(); ++i) {
            if (Fixed::fromInt(units_[i].owner) != c.a) continue;
            // (A rider's mount first, it may be: then himself.)
            for (int k = 0; k < 4 && units_[i].alive(); ++k) units_[i].hp = 1, damage(units_[i], 40, nullptr, blow);
        }
        std::erase_if(brokenSides_, [&](PlayerId p) { return Fixed::fromInt(p) == c.a; });  // (whoever comes after them has given nothing up, and takes orders)
        return;
    }
    const Vec3 at = c.at;
    if (c.kind == 0) {
    const Vec3 on{at.x, at.y, groundHeight(at.x, at.y) + r(1, 2)};
    Explosive e;
    e.radius = m(5);
    e.damage = 150;
    e.impulse = m(11);
    explode(on, e, GateState::kNoHolder, ProjectileKind::Fireball, DamageType::Fire);
    impacts_.push_back({ImpactEvent::Kind::Bolt, on, up(Fixed::one()), kNoEntity, kNoEntity, false, e.radius, -1, DamageType::Fire});
        return;
    }
    const Fixed radius = c.a, speed = c.b;
    for (Unit& u : units_) {
        if (!u.present() || (c.by != kNoEntity && u.id == c.by)) continue;
        const Fixed d = (u.pos - at).flat().length();
        if (d >= radius) continue;
        // (By speed, whatever he weighs, but the greatest beasts and engines half of it.)
        const Fixed v = speed * (Fixed::one() - d / radius / 2) * (u.stats.mass > m(6) ? r(1, 2) : Fixed::one());
        knock(u, flatUnit(u.pos - at, u.facing), v * u.stats.mass);
    }
    for (Projectile& p : projectiles_) {
        const Fixed d = (p.pos - at).flat().length();
        if (d >= radius || !p.resting) continue;
        p.resting = false;
        p.vel = flatUnit(p.pos - at, {Fixed::one(), Fixed::zero(), Fixed::zero()}) * speed + up(speed / 3);
    }
    impacts_.push_back({ImpactEvent::Kind::Smash, {at.x, at.y, groundHeight(at.x, at.y)}, up(Fixed::one()), kNoEntity, kNoEntity, false, radius / 2, -1, DamageType::Blunt});
}

void World::callWhirl(const Vec3& at, const Vec3& vel) {
    whirls_.push_back({{at.x, at.y, groundHeight(at.x, at.y)}, vel.flat(), m(8), 14 * kTicksPerSecond});
    if (whirls_.size() > 4) whirls_.erase(whirls_.begin());
}

void World::updateWhirls() {
    for (Whirl& w : whirls_) {
        --w.ticks;
        // It wanders.
        const Fixed turn = rng_.nextSigned() / 12;
        w.vel = w.vel + across(w.vel) * turn;
        w.pos += w.vel * kTickDt;
        w.pos.z = groundHeight(w.pos.x, w.pos.y);
        for (Unit& u : units_) {
            if (!u.present() || u.stats.mass > m(20)) continue;
            const Vec3 off = (u.pos - w.pos).flat();
            const Fixed d2 = off.lengthSq();
            if (d2 >= w.radius * w.radius || u.pos.z > w.pos.z + m(16)) continue;
            // Round and up, and in toward its eye; thrown clear once he is high.
            const Vec3 out = flatUnit(off, u.facing);
            const bool high = u.pos.z > w.pos.z + m(11);
            const Vec3 want = across(out) * m(11) + out * (high ? m(9) : -m(3)) + up(high ? m(2) : m(7)) + w.vel;
            u.vel += (want - u.vel) * r(1, 5);
            u.airborne = u.tumbling = true;
            if (u.alive() && (tick_ + u.id) % 20 == 0) damage(u, 4, nullptr, {DamageType::Blunt, across(out), u.pos + up(u.stats.height / 2)});
        }
        for (Projectile& p : projectiles_) {
            const Vec3 off = (p.pos - w.pos).flat();
            if (off.lengthSq() >= w.radius * w.radius || p.body == Projectile::Body::Giant || p.pos.z > w.pos.z + m(14)) continue;
            p.resting = false;
            p.vel += across(flatUnit(off, w.vel)) * r(3, 2) + up(r(9, 10));
        }
    }
    std::erase_if(whirls_, [](const Whirl& w) { return w.ticks <= 0; });
}

}  // namespace illyria::sim
