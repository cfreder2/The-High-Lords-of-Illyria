// Orders beyond walking and shooting (docs/GAME_DESIGN.md §4.1.2): going
// after one soldier (of either side: a force attack on a friend only when
// ordered), attacking gates, walls and scenery, marching with initiative (on
// a leash from the route), the force march that ignores the enemy, and the
// choice a soldier makes when his target falls.
#include <algorithm>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

// Marching with initiative. An enemy within this gap of a marching fighter is
// engaged (he takes the initiative); whoever struck at him in the last two
// seconds is answered within the wider reach. Neither is followed farther
// than the leash from the leg of the route he is on, and a foe that breaks
// and runs is let go once it is this far beyond his reach.
constexpr Fixed kInitiativeReach = Fixed::fromInt(8);
// (One beside him or behind him, only this near: a man ordered away does not turn back for them.)
constexpr Fixed kInitiativeBehind = Fixed::fromInt(5);
constexpr Fixed kRetaliateReach = Fixed::fromInt(10);
// On the march, a foe this near who is fighting a man of his own squad is his to take (closesOn: a line's wings turn in).
constexpr Fixed kCloseOn = Fixed::fromInt(12);
constexpr uint32_t kAttackedMemory = 2 * kTicksPerSecond;
constexpr Fixed kLeash = Fixed::fromInt(15);
constexpr Fixed kFleeChase = Fixed::fromInt(2);
// Ordered on out of a melee, he gets this long to break away before he
// answers blows again (a force march ignores them altogether).
constexpr int32_t kGraceTicks = 2 * kTicksPerSecond;
// Pursuit: within this gap (and a clear line) he closes straight in; farther,
// he follows a route, re-planned every half second once the target has moved
// a quarter of the way (at least 3 m) from its end.
constexpr Fixed kCloseIn = Fixed::fromInt(6);
constexpr uint32_t kReplanTicks = kTicksPerSecond / 2;
// Ordered at a man who has no place for him, he takes a foe within this much farther than the quarry (pursue).
constexpr Fixed kBesideQuarry = Fixed::fromInt(4);
constexpr Fixed kReplanSlack = Fixed::fromInt(3);
// Missile troops after a soldier keep to 90% of their reach (and aim ahead of him: World::leadMark).
constexpr int32_t kKeepRangePct = 90;
// After the target falls: foes within this reach are a fighter's candidates
// (missile troops: their own reach), and the odds count the friends and foes
// within kSupportReach of the candidate (friends at half weight: they are
// busy). Going back is worth the troop's own odds there when it is fighting,
// kSafeBack when it is not; a marcher's mission is worth kMission.
constexpr Fixed kPressReach = Fixed::fromInt(15);
constexpr Fixed kSupportReach = Fixed::fromInt(10);
constexpr Fixed kTroopReach = Fixed::fromInt(12);
constexpr int32_t kSafeBack = 600;
constexpr int32_t kMission = 700;
// The dice: he sees his odds give or take a uniform error that narrows with
// veterancy: a recruit +-700 per mille, each step 150 less, never under 100.
constexpr int32_t kNoiseRecruit = 700, kNoisePerStep = 150, kNoiseMin = 100;
// His old place beside the friend he rejoins, at most this far from him.
constexpr Fixed kRallyOffsetMax = Fixed::fromInt(20);

Vec3 flatDir(const Vec3& from, const Vec3& to, const Vec3& fallback) {
    const Vec3 d = (to - from).flat();
    const Fixed len = d.length();
    return len == Fixed::zero() ? fallback : d / len;
}

Fixed gapBetween(const Unit& a, const Unit& b) { return (b.pos - a.pos).flat().length() - a.stats.radius - b.stats.radius; }

// Real fighters take the initiative; missile troops, wizards and healers only
// defend themselves.
bool takesInitiative(const UnitStats& s) {
    return s.melee.damage > 0 && !missileTroop(s) && s.healing.amount == 0;
}

// The flat distance from p to the segment a-b.
Fixed toSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = (b - a).flat();
    const Fixed len2 = ab.lengthSq();
    const Fixed t = len2 > Fixed::zero() ? clamp((p - a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
    return (p - (a + ab * t)).flat().length();
}

Fixed cross2(const Vec3& a, const Vec3& b) { return a.x * b.y - a.y * b.x; }

// Where the flat stretch p-q meets the stretch a-b, if it does (t: how far along p-q).
bool meets(const Vec3& p, const Vec3& q, const Vec3& a, const Vec3& b, Fixed& t) {
    const Vec3 d1 = q - p, d2 = b - a, pa = a - p;
    const Fixed denom = cross2(d1, d2);
    if (denom == Fixed::zero()) return false;
    t = cross2(pa, d2) / denom;
    const Fixed u = cross2(pa, d1) / denom;
    return t >= Fixed::zero() && t <= Fixed::one() && u >= Fixed::zero() && u <= Fixed::one();
}

}  // namespace

bool World::precious(const UnitStats& s) {
    return s.type == static_cast<uint8_t>(UnitType::DwarfGrenadier) || s.type == static_cast<uint8_t>(UnitType::Wizards);
}

bool World::canBatter(const UnitStats& s) {
    if (s.ranged.muzzleSpeed == Fixed::zero()) return false;
    const ProjectileKind k = s.ranged.kind;
    return k == ProjectileKind::Stone || k == ProjectileKind::Bomb || k == ProjectileKind::Fireball || k == ProjectileKind::Molotov;
}

int64_t World::fightingPower(const Unit& u) const {
    // Blows (or missiles) a second, in thousandths, times hit points and prowess.
    const auto rate = [](int32_t damage, int32_t ticks) -> int64_t {
        return ticks > 0 ? int64_t{damage} * 1000 * kTicksPerSecond / ticks : 0;
    };
    const RangedWeapon& r = u.stats.ranged;
    int64_t dps = rate(u.stats.melee.damage, u.stats.melee.cooldownTicks);
    // (A store of missiles is spent thriftily, so it counts for half; spent, he has his hands: world_satchels.cpp.)
    if (armed(u)) dps = std::max(dps, rate(std::max(r.damage, r.explosive.damage), r.reloadTicks) / (r.ammo > 0 ? 2 : 1));
    const int64_t prowess = 100 + 10 * (u.rank + u.blessings);
    return std::max<int64_t>(1, dps * u.hp / 1000 * prowess / 100);
}

int32_t World::oddsAgainst(const Unit& u, const Unit& foe) const {
    int64_t mine = fightingPower(u), theirs = 0;
    const Fixed reachSq = kSupportReach * kSupportReach;
    for (const Unit& o : units_) {
        if (!o.alive() || o.routed || o.id == u.id) continue;
        if ((o.pos - foe.pos).flat().lengthSq() > reachSq) continue;
        if (o.owner == u.owner) mine += fightingPower(o) / 2;
        else if (o.owner == foe.owner) theirs += fightingPower(o);
    }
    return static_cast<int32_t>(mine * 1000 / std::max<int64_t>(1, mine + theirs));
}

void World::noteAttack(Unit& target, const Unit& by) {
    if (by.owner != target.owner) target.struckBy = by.id, target.struckTick = tick_;
    // Only a marcher needs the rest (an idle soldier fights whoever is nearest).
    if (!target.hasMoveTarget || target.forceMarch || by.owner == target.owner) return;
    target.lastAttacker = by.id;
    target.attackedTick = tick_;
}

void World::applyOrder(Unit& u, const Command& cmd) {
    // Every order replaces the last: no pursuit, no fight on the march.
    const bool inMelee = u.foe != kNoEntity || u.engaged;
    u.targetUnit = kNoEntity;
    u.targetChosen = false;
    u.engaging = u.rejoining = u.settling = false;
    u.behind = 0;
    u.rally = kNoEntity;
    u.rallyOffset = {};
    u.engageFoe = kNoEntity;
    u.lastAttacker = kNoEntity;
    u.attackedTick = 0;
    u.forceMarch = false;
    u.graceTicks = 0;
    // (Among few men a force march is a run: walked, the foe walks beside him cutting him down, and nobody is ever pulled out.)
    u.hurrying = (cmd.run || (config_.fewMen && cmd.force)) && (cmd.type == Command::Type::Move || cmd.type == Command::Type::AttackUnit);
    switch (cmd.type) {
        case Command::Type::Move:
            u.forceMarch = cmd.force;
            if (cmd.band != 0) u.band = cmd.band;
            u.routeFrom = u.pos;
            if (inMelee) u.graceTicks = kGraceTicks;
            break;
        case Command::Type::LaySatchel:  // a walk there, then the satchel (World::applyCommand)
        case Command::Type::Detonate:    // into reach, then the one shot (world_satchels.cpp)
        case Command::Type::TakeSatchel:  // a walk there, then he takes it up (World::startOrder)
        case Command::Type::LightFuse:    // he lights it and runs (World::lightAndRun)
        case Command::Type::Spring:       // a walk to a set piece, then he works it (world_traps.cpp)
            u.routeFrom = u.pos;
            if (inMelee) u.graceTicks = kGraceTicks;
            break;
        case Command::Type::AttackUnit: {
            const Unit* t = findUnit(cmd.targetUnit);
            if (t == nullptr || !t->alive() || t->id == u.id) return;
            if (u.stats.melee.damage == 0 && u.stats.ranged.muzzleSpeed == Fixed::zero()) return;
            u.targetUnit = t->id;
            if (cmd.engage && t->owner != u.owner) {
                u.engaging = true;
                u.preyOwner = t->owner;
                u.preySquad = t->squad;
                u.preyMan = t->id;
            }
            if (cmd.band != 0) u.band = cmd.band;
            u.hasMoveTarget = false;
            u.hasAttackTarget = false;
            u.attackGate = -1;
            u.path.clear();
            u.pathIndex = 0;
            if (const Unit* r = findUnit(cmd.rally); r != nullptr && r->alive() && r->owner == u.owner && r->id != u.id) {
                u.rally = r->id;
                Vec3 off = (u.pos - r->pos).flat();
                if (off.length() > kRallyOffsetMax) off = off / off.length() * kRallyOffsetMax;
                u.rallyOffset = off;
            }
            break;
        }
        case Command::Type::AttackObject: {
            if (!config_.region) return;
            const Region& rg = *config_.region;
            if (cmd.object == Command::Object::Work) {
                orderAtWork(u, cmd);  // (world_works.cpp)
                return;
            }
            if (cmd.object == Command::Object::Gate) {
                if (cmd.objectIndex < 0 || static_cast<size_t>(cmd.objectIndex) >= rg.gates().size()) return;
                const size_t gi = static_cast<size_t>(cmd.objectIndex);
                if (gates_[gi].broken()) return;
                const Gate& g = rg.gates()[gi];
                if (u.stats.ranged.muzzleSpeed > Fixed::zero()) {
                    // Missile troops and engines shoot at the doors.
                    u.hasAttackTarget = true;
                    u.hasMoveTarget = false;
                    u.attackGate = cmd.objectIndex;
                    u.attackTarget = gateAimPoint(cmd.objectIndex, u.pos);
                } else if (u.stats.melee.damage > 0) {
                    // The rest go at it: ordered through, they hack at it until it gives.
                    const Vec3 centre = (g.a + g.b) * Fixed::fromRatio(1, 2);
                    const bool outside = (u.pos - centre).flat().dot(g.out) >= Fixed::zero();
                    u.hasMoveTarget = true;
                    u.hasAttackTarget = false;
                    u.attackGate = -1;
                    u.moveTarget = centre + g.out * Fixed::fromInt(outside ? -6 : 6);
                    u.moveTarget.z = groundHeight(u.moveTarget.x, u.moveTarget.y);
                    u.marchSpeed = Fixed::zero();
                    u.arriveFacing = {};
                    u.routeFrom = u.pos;
                    planPath(u, u.moveTarget);
                }
                return;
            }
            // Walls, houses and trees: only stones, satchels and fireballs harm
            // anything there (the men on the wall-walk, those sheltering behind
            // the house or under the trees). The masonry and timber stand.
            if (!canBatter(u.stats)) return;
            Vec3 aim = cmd.target;
            if (cmd.object == Command::Object::Wall) {
                if (cmd.objectIndex < 0 || static_cast<size_t>(cmd.objectIndex) >= rg.ramparts().size()) return;
                const Rampart& ring = rg.ramparts()[static_cast<size_t>(cmd.objectIndex)];
                // The point of the wall-walk nearest the spot shown.
                Fixed best = Fixed::fromInt(1000000);
                for (size_t e = 0; e < ring.corners.size(); ++e) {
                    const Vec3& a = ring.corners[e];
                    const Vec3& b = ring.corners[(e + 1) % ring.corners.size()];
                    const Vec3 ab = (b - a).flat();
                    const Fixed len2 = ab.lengthSq();
                    const Fixed t = len2 > Fixed::zero() ? clamp((cmd.target - a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
                    const Vec3 p = a + ab * t;
                    const Fixed d = (p - cmd.target).flat().length();
                    if (d < best) {
                        best = d;
                        aim = {p.x, p.y, a.z};
                    }
                }
            } else {
                if (cmd.objectIndex < 0 || static_cast<size_t>(cmd.objectIndex) >= rg.obstacles().size()) return;
                const Obstacle& o = rg.obstacles()[static_cast<size_t>(cmd.objectIndex)];
                // Its near side, at the ground: a stone or satchel falls among those beside it.
                const Vec3 toward = flatDir(o.pos, u.pos, u.facing);
                const Fixed reach = o.kind == Obstacle::Kind::House ? max(o.halfX, o.halfY) : o.radius;
                aim = o.pos + toward * reach;
                aim.z = groundHeight(aim.x, aim.y);
            }
            u.hasAttackTarget = true;
            u.hasMoveTarget = false;
            u.attackGate = -1;
            u.attackTarget = aim;
            break;
        }
        case Command::Type::AttackGround:
        case Command::Type::AttackGate:
        case Command::Type::Stop:
        case Command::Type::Raid:  // let loose (World::applyCommand)
            break;
    }
}

bool World::hasOrder(const Unit& u) {
    return u.hasMoveTarget || u.hasAttackTarget || u.targetUnit != kNoEntity || u.scav.raiding || u.engaging;
}

World::Stance World::stanceOfOrder(const Command& c) {
    switch (c.type) {
        case Command::Type::Move: return c.force ? Stance::Move : Stance::Patrol;
        case Command::Type::LaySatchel:
        case Command::Type::TakeSatchel: return Stance::Patrol;
        case Command::Type::Spring:
        case Command::Type::LightFuse: return Stance::Move;
        case Command::Type::AttackUnit:
        case Command::Type::AttackGround:
        case Command::Type::AttackGate:
        case Command::Type::Detonate:
        case Command::Type::Sortie:
        case Command::Type::AttackObject: return Stance::Hunt;
        case Command::Type::Stop:
        case Command::Type::Raid:
        case Command::Type::SetGate:
        case Command::Type::SetStance:
        case Command::Type::HoldFire:
        case Command::Type::Guard:
        case Command::Type::SetFormation:
        case Command::Type::Answer:
        case Command::Type::Rally: break;
    }
    return Stance::Idle;
}

// The orders queued behind the one in hand (Command::queue). When the order in hand is over, whether he did it, found it
// could not be done (no way through a shut gate, a quarry dead, a target that cannot be struck), or it is a standing
// attack that never ends of itself, the next begins. An order that turns out impossible when it begins is passed over
// within the same tick, so a queue never stalls on one.
void World::advanceQueue(Unit& u) {
    if (!u.alive()) {
        u.queue.clear();
        return;
    }
    if (u.hasAttackTarget && !u.hasMoveTarget && u.targetUnit == kNoEntity) {
        const bool gateDown = u.attackGate >= 0 && static_cast<size_t>(u.attackGate) < gates_.size() && gates_[static_cast<size_t>(u.attackGate)].broken();
        if (gateDown || tick_ - u.orderTick >= kStandingAttackTicks) {
            u.hasAttackTarget = false;
            u.attackGate = -1;
        }
    }
    if (engageNow(u)) {
        u.hasMoveTarget = false;
        u.engageFoe = kNoEntity;
        u.path.clear();
        u.pathIndex = 0;
    }
    while (!u.queue.empty() && !hasOrder(u)) {
        const Command next = u.queue.front();
        u.queue.erase(u.queue.begin());
        if (sideBroken(u.owner)) continue;
        startOrder(u, next);
    }
}

World::Stance World::stanceOf(const Unit& u) {
    if (!u.alive() || u.routed) return Stance::Idle;
    if (u.targetUnit != kNoEntity) return Stance::Hunt;
    if (!u.hasMoveTarget) return Stance::Idle;
    return u.forceMarch ? Stance::Move : Stance::Patrol;
}

void World::routeOf(const Unit& u, std::vector<Vec3>& out, const std::vector<uint8_t>* hidden) const {
    out.clear();
    switch (stanceOf(u)) {
        case Stance::Idle: return;
        case Stance::Hunt: {
            // The path he is on to the quarry (pursue plans it with the march's own planPath, and again as the quarry
            // moves off it; its last point is where the quarry stood then), then the quarry where he stands now.
            for (size_t i = std::min<size_t>(u.pathIndex, u.path.size()); i + 1 < u.path.size(); ++i) out.push_back(u.path[i]);
            const Unit* q = findUnit(u.targetUnit);
            if (q != nullptr && q->alive()) out.push_back(q->pos);
            break;
        }
        case Stance::Patrol:
        case Stance::Move:
            for (size_t i = std::min<size_t>(u.pathIndex, u.path.size()); i < u.path.size(); ++i) out.push_back(u.path[i]);
            // (The path ends where he can get to; a shut gate may stop it short of the place he was sent.)
            if (out.empty()) out.push_back(u.moveTarget);
            break;
    }
    stopAtShutGate(u, out, hidden);
}

void World::stopAtShutGate(const Unit& u, std::vector<Vec3>& way, const std::vector<uint8_t>* hidden) const {
    if (!config_.region || gates_.empty()) return;
    const Region& rg = *config_.region;
    const auto& doors = rg.gates();
    constexpr int64_t kSampleMetres = 40;  // (a gate is found from within Region::kGateReach, 60 m, of a point)
    Vec3 from = u.pos;
    std::vector<uint32_t> near;
    for (size_t i = 0; i < way.size(); ++i) {
        // Only the doors near the stretch: sampled along it, rather than every gate of the island tried.
        near.clear();
        const Fixed len = (way[i] - from).flat().length();
        const int64_t n = std::min<int64_t>(64, len.floorToInt() / kSampleMetres + 1);
        for (int64_t k = 0; k <= n; ++k) {
            const Vec3 p = from + (way[i] - from) * Fixed::fromRatio(k, n);
            for (uint32_t g : rg.gatesNear(p.x, p.y))
                if (std::find(near.begin(), near.end(), g) == near.end()) near.push_back(g);
        }
        // The nearest door across this stretch that is shut to him (open or broken, it lets the line through).
        Fixed best = Fixed::fromInt(2);
        for (uint32_t g : near) {
            if (g >= gates_.size()) continue;
            const bool shut = !gates_[g].passable() || (hidden != nullptr && g < hidden->size() && (*hidden)[g] != 0);
            Fixed t;
            if (shut && meets(from, way[i], doors[g].a, doors[g].b, t) && t < best) best = t;
        }
        if (best <= Fixed::one()) {
            const Vec3 at = from + (way[i] - from) * best;
            way.resize(i);
            way.push_back(at);
            return;
        }
        from = way[i];
    }
}

Fixed World::offRoute(const Unit& u, const Vec3& p) const {
    const Vec3 to = u.path.empty() ? u.moveTarget : u.path[std::min<size_t>(u.pathIndex, u.path.size() - 1)];
    return toSegment(p, u.routeFrom, to);
}

Unit* World::crosser(Unit& u, Fixed reach) {
    const bool groundBound = u.stats.ranged.muzzleSpeed == Fixed::zero();
    const Fixed reachUp = u.stats.height + u.stats.melee.reach;
    const Vec3 way = ((u.path.empty() ? u.moveTarget : u.path[std::min<size_t>(u.pathIndex, u.path.size() - 1)]) - u.pos).flat();
    Unit* best = nullptr;
    Fixed bestGap;
    // The nearest, and of those as near the lowest id (the soldiers come in any order).
    uint32_t bestIndex = 0;
    nearby(u.pos.x, u.pos.y, reach + Fixed::fromInt(8), [&](uint32_t i) {
        Unit& o = units_[i];
        if (!o.alive() || o.owner == u.owner || o.fleeing() || o.inAir()) return;
        if (groundBound && o.pos.z - u.pos.z > reachUp) return;
        const Fixed gap = gapBetween(u, o);
        if (gap > reach || (best != nullptr && (gap > bestGap || (gap == bestGap && i > bestIndex)))) return;
        if (gap > kInitiativeBehind && way.dot((o.pos - u.pos).flat()) <= Fixed::zero()) return;
        if (offRoute(u, o.pos) > kLeash) return;
        best = &o;
        bestGap = gap;
        bestIndex = i;
    });
    return best;
}

Unit* World::closesOn(Unit& u) {
    if (u.squad == 0) return nullptr;
    Unit* best = nullptr;
    Fixed bestGap;
    uint32_t bestIndex = 0;
    nearbyNotOf(u.owner, u.pos.x, u.pos.y, kCloseOn + Fixed::fromInt(8), [&](uint32_t i) {
        Unit& o = units_[i];
        if (!o.alive() || o.fleeing() || o.inAir() || o.foe == kNoEntity || overhead(u, o)) return;
        const Unit* mate = findUnit(o.foe);
        if (mate == nullptr || mate->owner != u.owner || mate->squad != u.squad || mate->id == u.id) return;
        const Fixed gap = gapBetween(u, o);
        if (gap > kCloseOn || (best != nullptr && (gap > bestGap || (gap == bestGap && i > bestIndex)))) return;
        if (offRoute(u, o.pos) > kLeash) return;
        best = &o;
        bestGap = gap;
        bestIndex = i;
    });
    return best;
}

bool World::marchInitiative(Unit& u) {
    if (u.forceMarch || u.stats.melee.damage == 0 || u.inAir() || u.flight != Unit::Flight::Grounded) return false;
    if (u.graceTicks > 0) {
        --u.graceTicks;
        return false;
    }
    Unit* foe = u.engageFoe != kNoEntity ? mutableUnit(u.engageFoe) : nullptr;
    if (foe != nullptr) {
        // Mission first: never beyond the leash, never after a foe that runs.
        const Fixed gap = gapBetween(u, *foe);
        // (Nor a foe on the wall over him: a storming squad stood for ever in the gate under a bowman it could not reach.)
        bool keep = foe->alive() && !foe->inAir() && !overhead(u, *foe) && gap <= kRetaliateReach && offRoute(u, u.pos) <= kLeash;
        if (keep && foe->fleeing() && gap > u.stats.melee.reach + kFleeChase) keep = false;
        if (!keep) {
            const bool fell = !foe->alive();
            u.engageFoe = kNoEntity;
            foe = nullptr;
            if (fell) {
                targetDown(u, true);
                if (u.engageFoe != kNoEntity) foe = mutableUnit(u.engageFoe);
            }
            if (foe == nullptr) {
                // Back to the march: the way to the route may now be round something.
                if (nav_ && !u.path.empty() && !nav_->clearLine(u.pos, u.path[std::min<size_t>(u.pathIndex, u.path.size() - 1)], u.stats.gait))
                    planPath(u, u.moveTarget);
                return false;
            }
        }
    }
    if (foe == nullptr) {
        // Struck at: answer him. Else whoever crosses his path, if he is a fighter.
        if (u.lastAttacker != kNoEntity && tick_ - u.attackedTick <= kAttackedMemory) {
            Unit* a = mutableUnit(u.lastAttacker);
            if (a != nullptr && a->alive() && !a->routed && !a->inAir() && !overhead(u, *a) && gapBetween(u, *a) <= kRetaliateReach &&
                offRoute(u, a->pos) <= kLeash)
                foe = a;
        }
        if (foe == nullptr && takesInitiative(u.stats)) foe = crosser(u, kInitiativeReach);
        if (foe == nullptr && takesInitiative(u.stats)) foe = closesOn(u);
        if (foe == nullptr) return false;
        u.engageFoe = foe->id;
    }
    // Waiting for a place by his man while another strikes him: he answers the man who strikes him (a man in a rank does
    // not stand to be cut at while he looks past his attacker at someone else's fight).
    if (u.lastAttacker != kNoEntity && u.lastAttacker != foe->id && tick_ - u.attackedTick <= kAttackedMemory) {
        Unit* a = mutableUnit(u.lastAttacker);
        if (a != nullptr && a->alive() && !a->routed && !a->inAir() && a->owner != u.owner && !overhead(u, *a) && gapBetween(u, *a) <= kRetaliateReach &&
            noPlace(u, *foe, gapBetween(u, *foe)) && !noPlace(u, *a, gapBetween(u, *a))) {
            foe = a;
            u.engageFoe = a->id;
        }
    }
    fight(u, *foe);
    return true;
}

void World::targetDown(Unit& u, bool marching) {
    const bool ranged = !marching && missileTroop(u.stats);
    const Fixed reach = marching ? kRetaliateReach : ranged ? max(u.stats.ranged.autoRange, kPressReach) : kPressReach;
    // The nearest foe still standing (a fighter on the march: within his leash).
    Unit* cand = nullptr;
    Fixed bestGap;
    for (Unit& o : units_) {
        if (!o.alive() || o.owner == u.owner || o.fleeing() || o.inAir()) continue;
        const Fixed gap = gapBetween(u, o);
        if (gap > reach || (cand != nullptr && gap >= bestGap)) continue;
        if (marching ? offRoute(u, o.pos) > kLeash || overhead(u, o) : astray(u, o)) continue;
        cand = &o;
        bestGap = gap;
    }
    // Going back: to the march, to the friend he left (his old place beside
    // him), or, with neither, standing his ground.
    const Unit* rally = !marching && u.rally != kNoEntity ? findUnit(u.rally) : nullptr;
    if (rally != nullptr && !rally->alive()) rally = nullptr;
    int32_t back = marching ? kMission : kSafeBack;
    Vec3 home;
    if (rally != nullptr) {
        home = rally->pos + u.rallyOffset;
        int64_t mine = fightingPower(u), theirs = 0;
        for (const Unit& o : units_) {
            if (!o.alive() || o.routed || o.id == u.id || (o.pos - home).flat().lengthSq() > kTroopReach * kTroopReach) continue;
            if (o.owner == u.owner) mine += fightingPower(o);
            else theirs += fightingPower(o);
        }
        // The troop is fighting: helping it is worth its odds with him.
        if (theirs > 0) back = static_cast<int32_t>(mine * 1000 / (mine + theirs));
    }
    OrderDecision d{u.id, u.owner, false, kNoEntity, 0};
    if (cand != nullptr) {
        d.odds = oddsAgainst(u, *cand);
        // The dice: what he makes of his chances.
        const int32_t noise = std::max(kNoiseMin, kNoiseRecruit - kNoisePerStep * veteranSteps(u));
        const int32_t seen = d.odds + static_cast<int32_t>(rng_.nextBelow(static_cast<uint32_t>(2 * noise + 1))) - noise;
        d.pressOn = seen > back;
        if (d.pressOn) d.target = cand->id;
    }
    if (!marching || cand != nullptr) decisions_.push_back(d);
    u.targetUnit = kNoEntity;
    u.targetChosen = false;
    if (d.pressOn) {
        if (marching) {
            u.engageFoe = cand->id;
        } else {
            u.targetUnit = cand->id;
            u.targetChosen = true;
            u.path.clear();
            u.pathIndex = 0;
        }
        return;
    }
    if (marching) return;  // marches on
    u.settling = u.heart >= 0;
    u.path.clear();
    u.pathIndex = 0;
    if (rally != nullptr) {
        // Back to his place beside the friend he left.
        u.hasMoveTarget = true;
        u.moveTarget = {home.x, home.y, groundHeight(home.x, home.y)};
        u.marchSpeed = Fixed::zero();
        u.arriveFacing = rally->facing;
        u.routeFrom = u.pos;
        planPath(u, u.moveTarget);
    }
    u.rally = kNoEntity;
}

void World::pursue(Unit& u) {
    Unit* t = mutableUnit(u.targetUnit);
    if (t == nullptr || !t->alive()) {
        // With orders waiting, the hunt is over with the quarry: no choosing another foe, the next order begins (advanceQueue).
        if (!u.queue.empty()) {
            u.targetUnit = kNoEntity;
            u.targetChosen = false;
            u.rally = kNoEntity;
            return;
        }
        targetDown(u, false);
        if (u.targetUnit == kNoEntity) return;
        t = mutableUnit(u.targetUnit);
    }
    const Vec3 delta = (t->pos - u.pos).flat();
    const Fixed dist = delta.length();
    const Fixed gap = dist - u.stats.radius - t->stats.radius;
    // One he chose himself he lets go once it breaks and runs.
    // (Or once he is too far from his band to go after: world_band.cpp.)
    if (u.targetChosen && ((t->fleeing() && gap > u.stats.melee.reach + kFleeChase) || astray(u, *t))) {
        u.targetUnit = kNoEntity;
        u.targetChosen = false;
        return;
    }
    const Vec3 dir = dist > Fixed::zero() ? delta / dist : u.facing;
    const auto approach = [&] {
        const bool due = (tick_ + u.id) % kReplanTicks == 0;
        if (u.path.empty() || (due && (u.path.back() - t->pos).flat().length() > max(kReplanSlack, dist / 4))) {
            planPath(u, t->pos);
            u.routeFrom = u.pos;
        }
        if (followPath(u, Fixed::one())) u.path.clear();  // there, and he has moved on: plan afresh
    };
    if (u.stats.ranged.muzzleSpeed > Fixed::zero() && !bladeFirst(u, *t)) {
        // Missile troops keep to a good bowshot and loose at him (not a rider with a blade, nor a man with nothing left to
        // throw: they close, world_tactics.cpp).
        const Fixed range = shotRange(u, u.stats.ranged.maxRange, t->pos) * kKeepRangePct / 100;
        if (dist > range) {
            approach();
        } else if (dist < u.stats.ranged.minRange) {
            if (u.stats.melee.damage > 0) fight(u, *t);
            else walk(u, u.pos - dir * Fixed::fromInt(4));  // too near for the engine: back off
        } else {
            u.facing = dir;
            if (u.stepTicks > 0 && stepToClear(u)) {
                // Held for friends in the way a while: aside or up, to a clear shot at him (world_friends.cpp).
            } else if (readyToLoose(u) && !stillHolding(u)) {
                Fixed spread;
                const Vec3 aim = chestOf(u, *t, leadMark(u, *t, spread));
                // The player's mark, and still held for a friend where it would come down, shot by shot.
                if (holdsForFriends(u) && friendsInShot(u, u.pos, aim, false, spread, t->id) && holdsShot(u)) heldFire(u, t, true);
                else if (!fireAt(u, aim, false, spread)) approach();  // no clear shot from here (a wall, a house): closer
            }
        }
        return;
    }
    if (gap <= kCloseIn && (!nav_ || nav_->clearLine(u.pos, t->pos, u.stats.gait))) {
        u.path.clear();
        // His quarry has no place for him (others of his squad are on him, his rank covers him): the man beside the
        // quarry who has one, the order standing. A squad sent at one man fights that man's squad, not a queue for him.
        Unit* man = t;
        if (!chargeReady(u) && noPlace(u, *t, gap))
            if (Unit* other = openFoe(u, *t, dist + kBesideQuarry)) man = other;
        fight(u, *man);
    } else {
        approach();
    }
}

}  // namespace illyria::sim
