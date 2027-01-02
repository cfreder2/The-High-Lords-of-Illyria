#include "illyria/sim/world.h"

#include <algorithm>
#include <functional>
#include <limits>

#include "illyria/sim/ballistics.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/units.h"

namespace illyria::sim {

namespace {

constexpr int32_t kMaxProjectileAgeTicks = 30 * kTicksPerSecond;
// Arrows leave the bow at 80% of the archer's height.
constexpr Fixed kMuzzleHeightFraction = Fixed::fromRatio(4, 5);
// Each rank shrinks the dispersion circle by 15%, down to 40% of the base size.
constexpr Fixed kDispersionPerRank = Fixed::fromRatio(3, 20);
constexpr Fixed kMinDispersionFactor = Fixed::fromRatio(2, 5);
// Fliers climb and descend at these rates; they land this many cruise heights short of the goal.
constexpr Fixed kClimbRate = Fixed::fromInt(3);
constexpr Fixed kDescentRate = Fixed::fromRatio(5, 2);
constexpr int64_t kLandingGlide = 3;
// A flier who lands this near his goal walks the rest of the way straight.
constexpr Fixed kLandedReach = Fixed::fromInt(6);
// Waypoints count as reached within this distance.
constexpr Fixed kWaypointReach = Fixed::fromRatio(3, 2);
// Near a waypoint, one already closer to the next with the way clear moves on
// (soldiers jostling on a road need not all touch the same spot).
constexpr Fixed kWaypointNear = Fixed::fromInt(4);
// A waypoint on a castle's ramps or walk counts as reached this near.
constexpr Fixed kRaisedReach = Fixed::fromRatio(1, 2);
// Marching soldiers keep their files this far either side of the squad's route.
constexpr Fixed kMarchFile = Fixed::fromInt(2);
// This near a turn of their way men bound for it close up (filing).
constexpr Fixed kFileNear = Fixed::fromInt(8);
// How often a man on the march is looked at for getting nowhere (followPath).
constexpr int32_t kStallTicks = 2 * kTicksPerSecond;
// Personal space: men of a side keep this much room between their bodies (the press of a melee is a line, not a ball).
constexpr Fixed kPersonalSpace = Fixed::fromRatio(1, 2);
// A man running with a satchel's fuse lit goes this much faster than his run (World::lightAndRun).
constexpr int32_t kSprintPct = 130;
// The files' way has a point at least this often.
constexpr Fixed kMarchStage = Fixed::fromInt(12);
// ... and on open ground as far as this: a block's width, not a column's (planMarch).
constexpr Fixed kMarchFileWide = Fixed::fromInt(40);
// Bodies walking through loose remains kick them along.
constexpr Fixed kKickReach = Fixed::fromRatio(1, 4);
constexpr int kMaxKicksPerTick = 2;
// No one walks up or down a face steeper than 45 degrees: cliffs are walls.
constexpr Fixed kCliffGrade = Fixed::one();
// No one steps up a ledge higher than this, or down a drop deeper than this
// (a wall-walk's edge, the side of a stair).
constexpr Fixed kMaxStepUp = Fixed::fromRatio(9, 10);
constexpr Fixed kMaxStepDown = Fixed::fromRatio(3, 2);
// Soldiers this far below a wall's top are blocked by it; above, they walk its top.
constexpr Fixed kWallClear = Fixed::fromInt(2);
// Shot blind over a wall, at a mark the archer cannot see, arrows scatter this much wider.
constexpr Fixed kBlindDispersion = Fixed::fromInt(2);
// A missile's path is checked for obstacles up to this short of its mark
// (what stands at it is the mark); at a defender on a wall-walk, right up to
// him, so the parapet in front of him counts.
constexpr Fixed kClearShort = Fixed::fromInt(2);
constexpr Fixed kClearShortAtWalk = Fixed::fromRatio(3, 10);
// A missile lofted over the highest thing in its way clears it by this; a
// wall or gate this near the bow is the parapet he shoots through (walkShot's).
constexpr Fixed kLoftClear = Fixed::fromRatio(3, 10);
constexpr Fixed kOwnParapet = Fixed::fromInt(2);
// Trees and bushes this near the mark are the wood he stands in: shot into, not over.
constexpr Fixed kWoodCover = Fixed::fromInt(6);
// An arrow glancing off stone keeps this share of its speed, and drops.
constexpr int64_t kGlanceDivisor = 24;
// Veterancy. A soldier is promoted at these kill counts (regular, veteran,
// elite); a hero gains a level at these (levels 2 to 9).
constexpr int32_t kSoldierRanks[] = {2, 5, 10};
constexpr int32_t kFewArrowPct = 55;  // what an arrow does among few men (its bursting kin do all of theirs)
constexpr int32_t kFewRanks[] = {1, 3, 6};  // (a battle of few men: WorldConfig::fewMen)
constexpr int32_t kHeroLevels[] = {3, 7, 12, 18, 25, 33, 42, 52};
// Each blessing adds this much to a soldier's damage, and each rank or
// blessing to the chance his shield turns a blow; a hero level adds damage
// and hit points. (A rank's damage is a small edge: world_edges.cpp.)
constexpr int32_t kBlessingDamagePct = 10;
constexpr Fixed kMarchQuickest = Fixed::fromRatio(3, 2);
constexpr int32_t kHeroLevelDamagePct = 13;
constexpr Fixed kRankBlockBonus = Fixed::fromRatio(3, 100);

// Largest obstacle extent, for grid queries (more where a region has larger:
// a sage's tower, a church's nave; World::obstacleReach_).
constexpr Fixed kMaxObstacleExtent = Fixed::fromInt(7);
// Bodies thrown by explosions and blows.
constexpr Fixed kLiftFraction = Fixed::fromRatio(7, 10);
// Thrown this fast (m/s) a man is off his feet: a giant's club, an elephant, a horse at the gallop, a blast.
constexpr Fixed kTumbleSpeed = Fixed::fromInt(4);
constexpr Fixed kGroundFriction = Fixed::fromRatio(11, 20);
constexpr Fixed kRestSpeed = Fixed::fromRatio(6, 5);
constexpr Fixed kDebrisRestitution = Fixed::fromRatio(1, 4);
// Flung body parts (see World::tumble): what they keep at each strike, how hard
// the ground drags them while skidding, and how far apart their blood marks fall.
constexpr Fixed kTumbleRestitution = Fixed::fromRatio(3, 10);
constexpr Fixed kTumbleKeep = Fixed::fromRatio(4, 5);
constexpr Fixed kStrikeSpeed = Fixed::fromRatio(3, 2);
constexpr Fixed kSkidDecel = Fixed::fromInt(7);
constexpr Fixed kTumbleRest = Fixed::fromRatio(1, 2);
constexpr Fixed kSmearSpacing = Fixed::fromRatio(9, 20);
// Parts roll down slopes only in their first seconds (then they lodge somewhere).
constexpr int32_t kRollTicks = 12 * kTicksPerSecond;
// A satchel is a heavy bag: it bounces less and drags more than loose debris.
constexpr Fixed kBombFriction = Fixed::fromRatio(2, 5);
// Grenadiers throw short to allow for the bounce and roll.
constexpr Fixed kBombAimFraction = Fixed::fromRatio(7, 10);
// An arrow falling faster than this sticks into the ground; slower, it lies flat.
constexpr Fixed kStickSpeed = Fixed::fromInt(9);
// A body part flying faster than this hurts whoever it strikes (a kick is far slower).
constexpr Fixed kDebrisHurtSpeed = Fixed::fromInt(6);
// A fall hurts above this speed of landing (a drop of about 4 m), by this much more for each m/s (from 6 m: about 30).
constexpr Fixed kFallHurtSpeed = Fixed::fromInt(9);
constexpr int32_t kFallHurtPerMps = 12;
// Timber that strikes a man hurts by its weight and speed: hit points for each m/s of a beam, a plank, a splinter; and
// splinters stop lying on the field past this many pieces of timber.
// A man killed by a blast, or lying dead, is torn apart where it has this much of its force left.
constexpr Fixed kTears = Fixed::fromRatio(1, 3);
bool isEngine(const Unit& u) { return u.stats.type == static_cast<uint8_t>(UnitType::Catapult); }
constexpr int32_t kBeamHurt = 5, kPlankHurt = 2, kSplinterHurt = 1;
constexpr uint32_t kTimberBudget = 600;
// Healers look this far for wounded friends.
constexpr Fixed kHealSeekRange = Fixed::fromInt(25);
// An engine ordered to a place this near a foe's gate batters the gate from its own reach instead of walking up to the doors.
constexpr Fixed kEngineGrab = Fixed::fromInt(40);

constexpr Vec3 up(Fixed z) { return {Fixed::zero(), Fixed::zero(), z}; }

void hashVec(StateHasher& h, const Vec3& v) {
    h.addI64(v.x.raw);
    h.addI64(v.y.raw);
    h.addI64(v.z.raw);
}

void hashExplosive(StateHasher& h, const Explosive& e) {
    h.addI64(e.radius.raw);
    h.addI64(e.damage);
    h.addI64(e.impulse.raw);
    h.addI64(e.fuseTicks);
    h.addI64(e.bounce.raw);
}

// No two men alike: from 85 to 115 in the hundred of his kind's wind, and 95 to 105 of its speed, by the dice thrown for
// him as he takes the field (Unit::dice: the battle's own, so that no side has the quicker men every time).
int32_t ownMeasure(const Unit& u, uint32_t salt, int32_t spread) {
    const uint32_t h = ((u.dice ^ salt) * 2654435761u) >> 16;
    return 100 - spread + static_cast<int32_t>(h % static_cast<uint32_t>(2 * spread + 1));
}
int32_t fullWind(const Unit& u) { return u.stats.windTicks * ownMeasure(u, 0x51ED27u, 15) / 100; }

void hashStats(StateHasher& h, const UnitStats& s) {
    h.addU64(s.type);
    h.addI64(s.radius.raw);
    h.addI64(s.height.raw);
    h.addI64(s.moveSpeed.raw);
    h.addI64(s.maxHp);
    h.addI64(s.ranged.muzzleSpeed.raw);
    h.addI64(s.ranged.reloadTicks);
    h.addI64(s.ranged.damage);
    h.addI64(s.ranged.dispersionAt100m.raw);
    h.addI64(s.ranged.autoRange.raw);
    h.addI64(s.ranged.maxRange.raw);
    h.addI64(s.ranged.minRange.raw);
    h.addU64(static_cast<uint64_t>(s.ranged.kind));
    h.addU64(static_cast<uint64_t>(s.ranged.damageType));
    hashExplosive(h, s.ranged.explosive);
    h.addI64(s.melee.damage);
    h.addI64(s.melee.reach.raw);
    h.addI64(s.melee.cooldownTicks);
    h.addI64(s.melee.knockback.raw);
    h.addI64(s.melee.bonusVsMountedPct);
    h.addU64(static_cast<uint64_t>(s.melee.damageType));
    h.addI64(s.aggroRange.raw);
    h.addI64(s.shield.blockChance.raw);
    h.addI64(s.shield.arcCos.raw);
    h.addI64(s.healing.amount);
    h.addI64(s.healing.range.raw);
    h.addI64(s.healing.cooldownTicks);
    h.addI64(s.healing.charges);
    h.addI64(s.terrain.openPct);
    h.addI64(s.terrain.hillsPct);
    h.addU64(static_cast<uint64_t>(s.gait));
    h.addI64(s.flyAltitude.raw);
    h.addI64(s.flySpeed.raw);
    h.addI64(s.takeoffRun.raw);
    h.addI64(s.minFlight.raw);
    h.addI64(s.staminaTicks);
    h.addI64(s.runSpeed.raw);
    h.addI64(s.windTicks);
    h.addI64(s.mass.raw);
    h.addU64(s.mounted);
    if (s.mountHp > 0) h.addI64(s.mountHp);
    h.addU64(s.bleeds);
    h.addI64(s.moraleShockPct);
    if (s.dread > 0) h.addI64(s.dread);
    // Only for bowmen who draw, so battles without them hash as before.
    if (s.ranged.drawTicks > 0) h.addI64(s.ranged.drawTicks);
    // Only for those who carry satchels to lay, so battles without them hash as before.
    if (s.satchels.count > 0) {
        h.addI64(s.satchels.count);
        hashExplosive(h, s.satchels.charge);
        h.addI64(s.satchels.layTicks);
    }
    // Only for those with a store of missiles, so battles without them hash as before.
    if (s.ranged.ammo > 0) h.addI64(s.ranged.ammo);
    if (s.arrowPct != 100 || s.blowPct != 100 || s.barded || s.nimble) h.addI64(s.arrowPct * 1000 + s.blowPct * 4 + s.barded * 2 + s.nimble);
    if (s.fireArrows > 0) h.addI64(s.fireArrows + 0xF1A0);  // (bowmen with fire arrows: world_works.cpp)
    // Only for scavengers, so battles without them hash as before.
    if (s.scavenge.sight > Fixed::zero()) {
        h.addI64(s.scavenge.sight.raw);
        h.addI64(s.scavenge.throwSpeed.raw);
        h.addI64(s.scavenge.throwRange.raw);
        h.addI64(s.scavenge.dispersionAt100m.raw);
        h.addI64(s.scavenge.windupTicks);
    }
}

void hashScavenger(StateHasher& h, const Scavenger& c) {
    h.addU64(static_cast<uint64_t>(c.mind));
    h.addU64(static_cast<uint64_t>(c.prize));
    h.addU64(c.prizeRef);
    hashVec(h, c.goal);
    h.addU64(c.mark);
    hashVec(h, c.markSeen);
    h.addI64(c.timer);
    h.addU64(static_cast<uint64_t>(c.held));
    h.addU64(c.heldOwner);
    h.addU64(c.satchel);
    h.addI64(c.fuse);
    hashExplosive(h, c.blast);
    h.addU64(c.raiding);
    h.addU64(c.wary);
    h.addU64(c.pack);
    h.addI64(c.packMen);
    hashVec(h, c.home);
    h.addI64(c.quiet);
    h.addI64(c.replan);
    h.addU64(c.shotBy);
    if (c.fetching || c.lit) h.addU64(0x5A7C + c.fetching * 2 + c.lit);  // (only once a satchel run is ordered)
}

// Unit-length horizontal direction from `from` to `to`, or `fallback` if they coincide.
Vec3 flatDirection(const Vec3& from, const Vec3& to, const Vec3& fallback) {
    const Vec3 d = (to - from).flat();
    const Fixed len = d.length();
    return len == Fixed::zero() ? fallback : d / len;
}

Vec3 normalized(const Vec3& v) {
    const Fixed len = v.length();
    return len == Fixed::zero() ? v : v / len;
}

// How wide an obstacle stands to a missile: trees catch them in their crowns as well as their trunks.
Fixed missileRadius(const Obstacle& o) {
    if (o.kind == Obstacle::Kind::Pine) return Fixed::fromRatio(9, 10);
    if (o.kind == Obstacle::Kind::Oak) return Fixed::fromRatio(6, 5);
    if (o.kind == Obstacle::Kind::House) return min(o.halfX, o.halfY) + Fixed::fromRatio(1, 2);
    return o.radius;
}

// The tangent of a launch velocity's elevation.
Fixed elevationTan(const Vec3& v) {
    const Fixed flat = v.flat().length();
    return flat > Fixed::zero() ? v.z / flat : Fixed::fromInt(1000);
}

// 2D cross product of two flat vectors.
Fixed cross(const Vec3& a, const Vec3& b) { return a.x * b.y - a.y * b.x; }

// Puts p `keep` out from a box (middle c, half sizes hx, hy; from inside, by
// the shallower side) or a disc (middle c, radius r). True if it moved.
bool outOfBox(Vec3& p, const Vec3& c, Fixed hx, Fixed hy, Fixed keep) {
    const Fixed cx = clamp(p.x, c.x - hx, c.x + hx);
    const Fixed cy = clamp(p.y, c.y - hy, c.y + hy);
    const Vec3 d{p.x - cx, p.y - cy, Fixed::zero()};
    const Fixed distSq = d.lengthSq();
    if (distSq >= keep * keep) return false;
    if (distSq > Fixed::zero()) {
        const Fixed dist = sqrt(distSq);
        p += d / dist * (keep - dist);
    } else {
        const Fixed px = hx - abs(p.x - c.x), py = hy - abs(p.y - c.y);
        if (px < py) p.x += (p.x < c.x ? -(px + keep) : px + keep);
        else p.y += (p.y < c.y ? -(py + keep) : py + keep);
    }
    return true;
}
bool outOfDisc(Vec3& p, const Vec3& c, Fixed r, Fixed keep) {
    const Vec3 d = (p - c).flat();
    const Fixed reach = keep + r;
    const Fixed distSq = d.lengthSq();
    if (distSq >= reach * reach) return false;
    const Fixed dist = sqrt(distSq);
    const Vec3 n = dist > Fixed::zero() ? d / dist : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
    p += n * (reach - dist);
    return true;
}

}  // namespace

World::World(const WorldConfig& config) : config_(config), rng_(config.seed, 0) {
    if (config_.region) {
        // The region owns the terrain; share it without copying.
        config_.terrain = std::shared_ptr<const Terrain>(config_.region, &config_.region->terrain());
        nav_ = std::make_unique<NavGrid>(*config_.region);
        const auto& obstacles = config_.region->obstacles();
        obstacleReach_ = kMaxObstacleExtent;
        for (uint32_t i = 0; i < obstacles.size(); ++i) {
            if (!obstacles[i].solid) continue;
            const Obstacle& o = obstacles[i];
            obstacleReach_ = max(obstacleReach_, o.kind == Obstacle::Kind::House ? max(o.halfX, o.halfY) : o.radius);
        }
        obstacleGrid_.build(obstacles);
        // (Measured with the works left out, a place's doors are plain doors too: WorldConfig::noWorks.)
        for (const Gate& g : config_.region->gates()) gates_.push_back({config_.noWorks ? g.plainHp : g.maxHp});
        initWorks();
    }
}

void World::ObstacleGrid::build(const std::vector<Obstacle>& obstacles, bool (*keep)(const Obstacle&)) {
    const auto in = [&](const Obstacle& o) { return keep ? keep(o) : o.solid; };
    int64_t cx0 = INT64_MAX, cx1 = INT64_MIN, cy0 = INT64_MAX, cy1 = INT64_MIN;
    for (const Obstacle& o : obstacles) {
        if (!in(o)) continue;
        cx0 = std::min(cx0, cellOf(o.pos.x));
        cx1 = std::max(cx1, cellOf(o.pos.x));
        cy0 = std::min(cy0, cellOf(o.pos.y));
        cy1 = std::max(cy1, cellOf(o.pos.y));
    }
    x0_ = cx0 > cx1 ? 0 : cx0;
    y0_ = cy0 > cy1 ? 0 : cy0;
    w_ = cx0 > cx1 ? 0 : cx1 - cx0 + 1;
    h_ = cy0 > cy1 ? 0 : cy1 - cy0 + 1;
    const auto slot = [&](const Obstacle& o) { return static_cast<size_t>((cellOf(o.pos.y) - y0_) * w_ + cellOf(o.pos.x) - x0_); };
    start_.assign(static_cast<size_t>(w_ * h_) + 1, 0);
    for (const Obstacle& o : obstacles)
        if (in(o)) ++start_[slot(o) + 1];
    for (size_t c = 0; c + 1 < start_.size(); ++c) start_[c + 1] += start_[c];
    recs_.resize(start_.back());
    std::vector<uint32_t> fill(start_.begin(), start_.end() - 1);
    for (uint32_t i = 0; i < obstacles.size(); ++i) {
        const Obstacle& o = obstacles[i];
        if (!in(o)) continue;
        const Fixed extent = o.kind == Obstacle::Kind::House ? max(o.halfX, o.halfY) : o.radius;
        recs_[fill[slot(o)]++] = {o.pos.x, o.pos.y, extent, i};
    }
}

EntityId World::spawnUnit(PlayerId owner, const Vec3& pos, const Vec3& facing,
                          const UnitStats& stats) {
    // A soldier's id is his place in units_ plus one (the game indexes by it),
    // even when he joins once missiles are flying (they take ids from the
    // same counter, but are never looked up among the soldiers). A place a man
    // was taken out of (removeUnit) is given to the next man, the lowest first.
    Unit u;
    if (!freeSlots_.empty()) {
        u.id = freeSlots_.back();  // (descending: the lowest is the last, taken in O(1))
        freeSlots_.pop_back();
    } else {
        u.id = nextUnitId_++;
    }
    nextId_ = std::max(nextId_, u.id + 1);
    u.owner = owner;
    u.stats = stats;
    u.hp = stats.maxHp;
    u.mountHp = stats.mountHp;
    u.healCharges = stats.healing.charges;
    u.stamina = stats.staminaTicks;
    uint64_t throwOf = (config_.seed + 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull + u.id;
    throwOf = (throwOf ^ (throwOf >> 30)) * 0x94D049BB133111EBull;
    u.dice = static_cast<uint32_t>(throwOf >> 32);
    u.wind = fullWind(u);
    u.satchels = stats.satchels.count;
    u.ammo = stats.ranged.ammo;
    u.fireArrows = stats.fireArrows;
    u.pos = pos;
    if (config_.terrain) u.pos.z = groundHeight(pos.x, pos.y);
    u.facing = facing;
    if (u.id <= units_.size()) {
        units_[u.id - 1] = u;
        ++spawns_[u.id - 1];
    } else {
        units_.push_back(u);
        spawns_.push_back(1);
    }
    broadValid_ = false;
    return u.id;
}

void World::removeUnit(EntityId id) {
    // (The conquest puts a squad's men in the world to fight and takes them out when it is over. His place stays, empty:
    // erasing it would move every unit after him, and everything that presents the world indexes by id.)
    Unit* u = mutableUnit(id);
    if (!u || u->removed) return;
    u->removed = true;
    u->hp = 0;
    u->hasMoveTarget = false;
    u->hasAttackTarget = false;
    u->targetUnit = kNoEntity;
    u->foe = kNoEntity;
    u->engaged = false;
    u->airborne = u->tumbling = false;  // (nothing of his is stepped any more)
    u->down = 0;
    u->tossed = false;
    u->flight = Unit::Flight::Grounded;
    u->vel = Vec3{};
    u->routed = false;
    // Nobody keeps him as a foe, a mark, a rally point or a shooter: the next man in his place is not he (and the places of
    // the dead go on being reused, so a stale id would be taken for the newcomer).
    const auto forget = [id](EntityId& ref) {
        if (ref == id) ref = kNoEntity;
    };
    for (Unit& o : units_) {
        forget(o.targetUnit);
        forget(o.rally);
        forget(o.engageFoe);
        forget(o.preyMan);
        forget(o.lastAttacker);
        forget(o.thrower);
        forget(o.foe);
        forget(o.scav.mark);
        forget(o.scav.shotBy);
    }
    forgetFireHand(id);  // (world_fire.cpp: the pools he lit)
    for (Projectile& p : projectiles_) forget(p.shooter);
    for (Projectile& p : spawned_) forget(p.shooter);
    freeSlots_.insert(std::lower_bound(freeSlots_.begin(), freeSlots_.end(), id, std::greater<EntityId>()), id);
    broadValid_ = false;
    pathCache_.clear(), bodyRoutes_.clear();
}

void World::clearFight(uint64_t seed) {
    // The empty places (freeSlots_) and the generations (spawns_) go with the men: a fight starts with neither. They are not
    // saved, and a save restores the same checksum all the same: Conquest::save settles every stack asleep first
    // (settleAll), which ends the fight and clears the world here, as it does in the game that goes on from the save; and
    // Conquest::checksum hashes the world only while a fight is on. freeSlots_ is state (it says whose id the next man has)
    // and is in World::checksum; spawns_ is not, for no step reads it: it is only what presentations (Battle, the renderer,
    // Voice) key what they keep by place on, and a loaded game presents from nothing.
    units_.clear();
    freeSlots_.clear();
    spawns_.clear();
    projectiles_.clear();
    spawned_.clear();
    traps_.clear();
    whirls_.clear();
    called_.clear();
    impacts_.clear();
    heroDeaths_.clear();
    rallyCalls_.clear();
    tactics_.clear();
    firstCall_ = {};
    decisions_.clear();
    deathEvents_.clear();
    deaths_.clear();
    remains_.clear();
    changedRemains_.clear();
    afloat_.clear();
    pendingExplosions_.clear();
    rebaseCraters(static_cast<int32_t>(tick_));
    rebaseFires(static_cast<int32_t>(tick_));  // (what burns goes on burning, and burnt ground stays burnt: world_fire.cpp)
    brokenSides_.clear();
    remainGrid_.clear();
    initWorks();  // (the garrisons mend their works between fights: docs/GAME_DESIGN.md, "Outworks and timber")
    unitGrid_.clear();
    broadValid_ = false;
    pathCache_.clear(), bodyRoutes_.clear();
    mounts_.clear();
    nextMount_ = 1;
    remainsAdded_ = 0;
    packs_ = 0;
    tick_ = 0;
    for (size_t i = 0; i < gates_.size(); ++i) {
        GateState& g = gates_[i];
        if (g.mode != GateState::Mode::Shut && nav_) nav_->shutGate(i);  // (a gate swung open is shut again: it is no one's business who was going through it)
        g.mode = GateState::Mode::Shut;  // (the pins and the garrisons are the holders' business and stay)
        g.since = 0;
        g.openUntil = 0;
        if (g.broken()) g.brokenTick = 0;
    }  // (when it broke is no one's business once the clock is back at nothing)
    nextId_ = 1;
    nextUnitId_ = 1;
    rng_ = Rng(seed, 0);
}

void World::restoreUnit(EntityId id, int32_t hp, int32_t kills, int32_t morale) {
    Unit* u = mutableUnit(id);
    if (!u) return;
    u->hp = std::clamp(hp, 1, u->stats.maxHp);
    u->kills = kills;
    u->morale = std::clamp(morale, 0, kMoraleFull);
}

void World::restoreLoad(EntityId id, int32_t satchels, int32_t ammo, int32_t fireArrows) {
    Unit* u = mutableUnit(id);
    if (!u) return;
    if (satchels >= 0) u->satchels = std::min(satchels, u->stats.satchels.count);
    if (ammo >= 0) u->ammo = std::min(ammo, u->stats.ranged.ammo);
    if (fireArrows >= 0) u->fireArrows = std::min(fireArrows, u->stats.fireArrows);
}

void World::armFire(EntityId id, const UnitStats& with) {
    Unit* u = mutableUnit(id);
    if (!u) return;
    u->stats.ranged = with.ranged;
    u->stats.fireArrows = with.fireArrows;
    u->ammo = with.ranged.ammo;
    u->fireArrows = with.fireArrows;
}

void World::restoreQueue(EntityId id, std::vector<Command> queue) {
    Unit* u = mutableUnit(id);
    if (!u) return;
    if (queue.size() > kMaxQueuedOrders) queue.resize(kMaxQueuedOrders);
    for (Command& c : queue) {
        c.unit = id;
        c.queue = false;
    }
    u->queue = std::move(queue);
    u->orderTick = tick_;
}

const Unit* World::findUnit(EntityId id) const {
    // Units are only ever appended, so the vector is sorted by id (and a unit's place is his id less one). One taken
    // out of the world (removeUnit) is no longer found.
    if (id >= 1 && id <= units_.size() && units_[id - 1].id == id) return units_[id - 1].removed ? nullptr : &units_[id - 1];
    auto it = std::lower_bound(units_.begin(), units_.end(), id,
                               [](const Unit& u, EntityId i) { return u.id < i; });
    return it != units_.end() && it->id == id && !it->removed ? &*it : nullptr;
}

Unit* World::mutableUnit(EntityId id) {
    return const_cast<Unit*>(static_cast<const World*>(this)->findUnit(id));
}

Fixed World::groundHeight(Fixed x, Fixed y) const {
    const Fixed ground = config_.terrain ? config_.terrain->heightAt(x, y) + dugAt(x, y) : Fixed::zero();
    // On a bridge, the deck is the ground.
    Fixed deck;
    if (config_.region && !config_.region->decks().empty() && config_.region->deckAt(x, y, deck)) return max(ground, deck);
    return ground;
}

Fixed World::standingHeight(Fixed x, Fixed y, Fixed z) const {
    const Fixed ground = config_.terrain ? config_.terrain->heightAt(x, y) + dugAt(x, y) : Fixed::zero();
    Fixed deck;
    if (config_.region && !config_.region->decks().empty() && config_.region->deckBelow(x, y, z + kMaxStepUp, deck)) return max(ground, deck);
    return ground;
}

Ground World::groundAt(Fixed x, Fixed y) const {
    return config_.region ? config_.region->groundAt(x, y) : Ground::Plains;
}

bool World::isWater(Fixed x, Fixed y) const {
    const Ground g = groundAt(x, y);
    return g == Ground::Shallows || g == Ground::DeepWater;
}

Fixed World::slopeSquared(Fixed x, Fixed y) const {
    const Fixed d = Fixed::one();
    const Fixed gx = (groundHeight(x + d, y) - groundHeight(x - d, y)) / 2;
    const Fixed gy = (groundHeight(x, y + d) - groundHeight(x, y - d)) / 2;
    return gx * gx + gy * gy;
}

Fixed World::slopeAt(Fixed x, Fixed y) const {
    if (!config_.terrain) return Fixed::zero();
    return sqrt(slopeSquared(x, y));
}

bool World::steeperThan(Fixed x, Fixed y, Fixed limit) const {
    if (!config_.terrain) return Fixed::zero() > limit;
    return sqrtExceeds(slopeSquared(x, y), limit);
}

void World::step(std::span<const Command> commands) {
    impacts_.clear();
    heroDeaths_.clear();
    rallyCalls_.clear();
    tactics_.clear();
    helpCalls_.clear();
    decisions_.clear();
    deathEvents_.clear();
    deaths_.clear();
    felled_.clear();
    fireEvents_.clear();
    changedRemains_.clear();
    for (const TestBlow& t : testBlows_)
        if (Unit* u = mutableUnit(t.id); u && u->alive()) {
            // Announced as a weapon's blow is (world_combat.cpp), so the presentation sees him struck and fall.
            Blow blow = t.blow;
            if (blow.takes == Blow::Takes::ByWeapon) blow.takes = Blow::Takes::Both;
            const bool killed = damage(*u, t.amount, nullptr, blow);
            impacts_.push_back({ImpactEvent::Kind::Hit, t.blow.at, t.blow.dir, kNoEntity, u->id, killed, {}, -1, t.blow.type});
        }
    testBlows_.clear();

    // Peers may receive one tick's commands from different players in any
    // order; applying them grouped by player keeps the outcome identical.
    // Each player's own commands keep the order they were issued in.
    std::vector<Command> ordered(commands.begin(), commands.end());
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const Command& a, const Command& b) { return a.player < b.player; });
    bool raids = false;
    for (const Command& cmd : ordered) {
        applyCommand(cmd);
        raids = raids || cmd.type == Command::Type::Raid;
    }
    // Those let loose together go as packs (world_scavenge.cpp).
    if (raids) formPacks();
    buildBroad();
    updateHearts();
    keepRanks();
    updateRanks();
    updateGates();
    keepGates();
    updateSiege();

    // The men act in turn, first to last or last to first by the toss of a coin each tick: whoever is raised first (a
    // side's army, or the player's seat) is first to act in half the ticks, and in no pattern. (Turn about by the tick's
    // number was a pattern: two lines that met on an even tick were the same fight every time, won by the side raised
    // first; docs/BALANCE.md, "The tactics lab".)
    const bool forward = rng_.nextBelow(2) == 0;
    for (size_t k = 0; k < units_.size(); ++k) {
        Unit& u = units_[forward ? k : units_.size() - 1 - k];
        if (!u.present()) continue;
        if (!u.queue.empty()) advanceQueue(u);
        const Vec3 before = u.pos;
        updateUnit(u);
        trackMomentum(u, before);
        // (Thrown, or a jump of more than a metre a tick: not a pace to lead him by.)
        u.stride = u.inAir() || (u.pos - before).flat().lengthSq() > Fixed::one() ? Vec3{} : (u.pos - before).flat();
    }
    separateBodies();
    drown();
    updateTraps();
    updateProjectiles();
    settleDents();
    stepMounts();
    updateFires();
    driftAfloat();
    updateWorks();
    updateMorale();
    callForHelp();
    applyZone();
    pathCache_.clear(), bodyRoutes_.clear();
    ++tick_;
}

void World::beginMove(Unit& u, const Vec3& target, Fixed speed, const Vec3& face) {
    u.hasMoveTarget = true;
    u.moveTarget = target;
    u.marchSpeed = max(Fixed::zero(), speed);
    u.arriveFacing = face.flat() == Vec3{} ? Vec3{} : normalized(face.flat());
    u.hasAttackTarget = false;
    u.attackGate = -1;
}

void World::applyCommand(const Command& cmd) {
    if (cmd.type == Command::Type::SetGate) {
        applyGateOrder(cmd);
        return;
    }
    Unit* u = mutableUnit(cmd.unit);
    // A broken unit too: orders always win (it runs only when it has none; updateUnit).
    // Not a side that is out of the match (its flag fallen: sideBroken).
    if (u == nullptr || !u->alive() || u->owner != cmd.player || sideBroken(u->owner)) return;
    if (cmd.type != Command::Type::SetStance && cmd.type != Command::Type::HoldFire && cmd.type != Command::Type::SetFormation) u->waiting = false;  // (his first order)
    // A stance and the lord's Rally are no order of his own: what he has in hand, and what waits, stand.
    if (cmd.type == Command::Type::SetStance) {
        u->hold = cmd.hold;
        if (u->hold) u->support = kNoEntity;
        return;
    }
    if (cmd.type == Command::Type::Rally) {
        orderRally(*u);
        return;
    }
    if (cmd.type == Command::Type::HoldFire) {
        u->holdFire = cmd.hold;
        return;
    }
    if (cmd.type == Command::Type::Guard) {
        // His guard duty: what he was about is dropped (as a Stop), and he goes to his ward of himself (guardStep).
        const Unit* ward = findUnit(cmd.targetUnit);
        if (ward == nullptr || !ward->alive() || ward->owner != u->owner || ward->id == u->id || (ward->squad != 0 && ward->squad == u->squad)) return;
        u->queue.clear();
        Command stop = cmd;
        stop.type = Command::Type::Stop;
        startOrder(*u, stop);
        u->guard = ward->id;
        u->guardSquad = ward->squad;
        return;
    }
    if (cmd.type == Command::Type::SetFormation) {
        u->formation = cmd.formation;
        return;
    }
    if (cmd.type == Command::Type::Answer) {
        // To a friend's help, as a free man goes of himself (world_help.cpp): it replaces what he was about.
        const Unit* caller = findUnit(cmd.targetUnit);
        if (caller == nullptr || !caller->alive() || caller->owner != u->owner || u->routed) return;
        u->queue.clear();
        // (A posted man keeps his post through it: he goes back when the answer is done. returnToPost.)
        const bool posted = u->posted;
        const Vec3 postAt = u->postAt, postFacing = u->postFacing;
        Command stop = cmd;
        stop.type = Command::Type::Stop;
        startOrder(*u, stop);
        u->posted = posted;
        u->postAt = postAt;
        u->postFacing = postFacing;
        answerCall(*u, *caller, true);  // (commanded: horse ride for the flank)
        return;
    }
    // Only a scavenger raids; to anyone else the order means nothing.
    if (cmd.type == Command::Type::Raid && u->stats.scavenge.sight == Fixed::zero()) return;
    // Shift: after the order in hand (or the ones already waiting). A soldier with nothing in hand and nothing waiting begins it now.
    if (cmd.queue && cmd.type != Command::Type::Stop && cmd.type != Command::Type::Raid) {
        if (hasOrder(*u) || !u->queue.empty()) {
            if (u->queue.size() < kMaxQueuedOrders) {
                u->queue.push_back(cmd);
                u->queue.back().queue = false;
            }
            return;
        }
    }
    u->queue.clear();  // an order that is not added replaces the last, and the ones to come
    startOrder(*u, cmd);
}

void World::startOrder(Unit& unit, const Command& cmd) {
    Unit* u = &unit;
    u->orderTick = tick_;
    u->layOrdered = false;  // every order replaces the last
    u->scav.fetching = false;
    u->detonate = false;
    u->torch = u->single = false;
    u->stationed = false;   // ... and an order is not a garrison's station
    u->occupying = false;   // ... nor ground to occupy, unless it says so (Move, below)
    u->homing = false;
    u->posted = false;       // ... nor a post: the next order's end is the next post (Stop: none, he is free)
    u->stepTicks = 0;        // ... nor a step aside for a clear shot (world_friends.cpp)
    u->heldFor = 0;
    u->guard = kNoEntity;    // ... nor a guard duty (Command::Guard sets it again after its own Stop)
    u->guardSquad = 0;
    u->helping = kNoEntity;  // ... nor an answer to a friend's call
    u->helpSince = 0;
    u->wheel = 0;
    u->sortie = Unit::Sortie::None;  // ... nor a sortie (world_sortie.cpp), nor an attack on a work
    u->attackWork = -1;
    u->trap = -1;  // ... nor a set piece to work (world_traps.cpp)
    u->keg = kNoEntity;
    if (u->perch < -1) u->perch = -1;  // ... nor a climb he was bound for
    if (u->scav.raiding) endRaid(*u);  // a raid too
    // Pursuits, force marches and attacks on things (world_orders.cpp).
    applyOrder(*u, cmd);
    switch (cmd.type) {
        case Command::Type::AttackUnit:
        case Command::Type::AttackObject:
            break;
        case Command::Type::Raid: {
            // Let loose from where he stands, keeping what he holds (world_scavenge.cpp).
            u->hasMoveTarget = false;
            u->hasAttackTarget = false;
            u->attackGate = -1;
            u->path.clear();
            u->pathIndex = 0;
            Scavenger& s = u->scav;
            s.raiding = true;
            s.wary = false;
            s.pack = 0;
            s.packMen = 0;
            s.home = u->pos;
            s.quiet = 0;
            s.replan = 0;
            s.shotBy = kNoEntity;
            s.mind = Scavenger::Mind::Scout;
            s.prize = Scavenger::Prize::None;
            s.prizeRef = 0;
            s.mark = kNoEntity;
            s.timer = 0;
            s.goal = u->pos;
            break;
        }
        case Command::Type::LaySatchel:
            // There, and lay one (world_satchels.cpp); at hand, at once.
            if (u->satchels <= 0 || douses(cmd.target)) return;  // (none is laid in water)
            u->hasAttackTarget = false;
            u->attackGate = -1;
            if (cmd.force && canPrepare(*u, cmd.target)) {
                // Laid before the battle began: it lies there, and he stands where he stood.
                placeSatchel(u->owner, cmd.target, u->stats.satchels.charge, 0);
                --u->satchels;
                break;
            }
            if ((cmd.target - u->pos).flat().length() <= Fixed::fromRatio(3, 2)) {
                u->hasMoveTarget = false;
                laySatchel(*u, cmd.target);
                break;
            }
            u->hasMoveTarget = true;
            u->moveTarget = cmd.target;
            u->marchSpeed = Fixed::zero();
            u->arriveFacing = {};
            u->layOrdered = true;
            planPath(*u, cmd.target);
            break;
        case Command::Type::Detonate:
            if (!sparks(u->stats) || !armed(*u)) return;
            startDetonate(*u, cmd.target);
            break;
        case Command::Type::TakeSatchel:
            // To the satchel shown, and he takes it up there (world_scavenge.cpp): only a scavenger with his hands empty.
            if (u->stats.scavenge.sight == Fixed::zero() || u->scav.holding()) return;
            beginMove(*u, cmd.target, Fixed::zero(), {});
            planPath(*u, cmd.target);
            u->scav.fetching = true;
            break;
        case Command::Type::LightFuse:
            lightAndRun(*u, cmd);
            break;
        case Command::Type::Move: {
            Vec3 target = insideParapet(clearOfStone(cmd.target, u->stats), u->stats.radius);
            if (nav_ && target.z <= groundHeight(target.x, target.y) + Fixed::one()) target = nav_->besideHouse(target, u->stats.radius + Fixed::fromRatio(1, 10));
            beginMove(*u, target, cmd.speed, cmd.face);
            if (cmd.march) planMarch(*u, target, cmd.marchFrom, cmd.marchTo, cmd.marchMen);
            else planPath(*u, target);
            // Sent onto a watchtower: a bowman climbs it when he gets there (world_works.cpp), and any man on foot told to take
            // it for his place (Command::occupy: a click on its platform).
            if (const int32_t t = workAt(cmd.target, Fixed::fromRatio(1, 2)); t >= 0 && works_[static_cast<size_t>(t)].def.kind == Work::Kind::Watchtower &&
                                                                       ((u->stats.ranged.kind == ProjectileKind::Arrow && u->stats.ranged.muzzleSpeed > Fixed::zero() && !u->stats.mounted) || (cmd.occupy && canClimb(*u)))) {
                if (cmd.occupy && u->perch == t) {  // (up there already: he stays)
                    u->hasMoveTarget = false;
                    u->path.clear();
                } else {
                    u->perch = u->perch >= 0 ? u->perch : -2 - t;
                    if (cmd.occupy && u->perch == -2 - t) planPath(*u, u->moveTarget = ladderFoot(static_cast<size_t>(t), *u));
                }
            } else {
                u->occupying = cmd.occupy;
                u->occupyAt = target;
            }
            break;
        }
        case Command::Type::AttackGate:
        case Command::Type::AttackGround:
            if (cmd.type == Command::Type::AttackGround && cmd.force) {  // (with fire: Unit::torch)
                if (u->fireArrows <= 0) return;
                u->torch = true;
            }
            u->single = cmd.type == Command::Type::AttackGround && cmd.engage;
            if (!armed(*u)) return;  // (nothing to throw, or nothing left: a rider whose one bottle is gone is a swordsman)
            u->hasAttackTarget = true;
            u->hasMoveTarget = false;
            u->attackGate = -1;
            if (cmd.type == Command::Type::AttackGate && config_.region) {
                // The standing gate nearest the spot shown.
                const auto& gs = config_.region->gates();
                Fixed best = Fixed::fromInt(12);
                for (size_t i = 0; i < gs.size(); ++i) {
                    const Fixed d = (cmd.target - (gs[i].a + gs[i].b) * Fixed::fromRatio(1, 2)).flat().length();
                    if (gates_[i].broken() || d >= best) continue;
                    best = d;
                    u->attackGate = static_cast<int32_t>(i);
                }
                if (u->attackGate >= 0) {
                    u->attackTarget = gateAimPoint(u->attackGate, u->pos);
                    break;
                }
            }
            // "Attack ground" means the ground: never aim into or above the hillside.
            u->attackTarget = {cmd.target.x, cmd.target.y, groundHeight(cmd.target.x, cmd.target.y)};
            u->hasMoveTarget = false;
            break;
        case Command::Type::Stop:
            u->hasMoveTarget = false;
            u->hasAttackTarget = false;
            u->attackGate = -1;
            break;
        case Command::Type::Sortie:
            startSortie(*u, cmd);
            break;
        case Command::Type::Spring:
            startSpring(*u, cmd);
            break;
        case Command::Type::SetGate:
        case Command::Type::SetStance:
        case Command::Type::HoldFire:
        case Command::Type::Guard:
        case Command::Type::SetFormation:
        case Command::Type::Answer:
        case Command::Type::Rally: break;  // (applyCommand's own)
    }
}

bool World::roomAt(const Vec3& p, Fixed room) const {
    if (!standable(p)) return false;
    for (const Vec3& post : posts_)
        if ((p - post).flat().length() < kPostRadius + room) return false;
    bool clear = true;
    if (config_.region)
        obstacleGrid_.query(p.x, p.y, room + obstacleReach_, [&](uint32_t k) {
            const Obstacle& o = config_.region->obstacles()[k];
            const Vec3 d = (p - o.pos).flat();
            if (o.kind == Obstacle::Kind::House) clear = clear && !(abs(d.x) < o.halfX + room && abs(d.y) < o.halfY + room);
            else clear = clear && d.length() >= o.radius + room;
        });
    return clear;
}

Vec3 World::clearOfStone(const Vec3& told, const UnitStats& stats) const {
    Vec3 p = told;
    for (const Vec3& post : posts_) outOfDisc(p, post, kPostRadius, stats.radius + Fixed::fromRatio(1, 10));
    if (!config_.region || !nav_ || !nav_->nearSite(p) || nav_->floorAt(p, false) >= 0) return p;
    const Fixed keep = stoneStandoff(stats.radius);
    const auto& obstacles = config_.region->obstacles();
    // As the push-out has it (separateBodies), a few times over for stones side by side.
    Vec3 q = p;
    for (int pass = 0; pass < 3; ++pass) {
        for (const Floor& f : config_.region->floors())
            outOfBox(q, (f.baseLo + f.baseHi) * Fixed::fromRatio(1, 2), (f.baseHi.x - f.baseLo.x) / 2, (f.baseHi.y - f.baseLo.y) / 2, keep);
        obstacleGrid_.query(q.x, q.y, keep + obstacleReach_, [&](uint32_t k) {
            const Obstacle& o = obstacles[k];
            if (!o.standingStone()) return;
            if (o.kind == Obstacle::Kind::House) outOfBox(q, o.pos, o.halfX, o.halfY, keep);
            else outOfDisc(q, o.pos, o.radius, keep);
        });
    }
    return q;
}

void World::planPath(Unit& u, const Vec3& to) {
    u.path.clear();
    u.pathIndex = 0;
    if (config_.region && !config_.region->ramparts().empty() && planRampartPath(u, to)) return;
    groundPath(u.pos, to, u.path, u.stats.gait);
    if (nav_) nav_->roundHouses(u.pos, u.path, u.stats.gait);
}

// The way a man would go from one place to another, as planPath would have it: for showing the legs of a route before he walks them.
std::vector<Vec3> World::wayBetween(const Vec3& from, const Vec3& to, Gait gait) const {
    std::vector<Vec3> out;
    if (!nav_ || !nav_->findPath(from, to, out, gait) || out.empty()) out = {to};
    out.back() = to;
    if (nav_) nav_->roundHouses(from, out, gait);
    return out;
}

// Whether the way from a to b is clear of stone and water and runs over ground a man walks at his pace
// (plains, road, sand): no wood, bog, rock or ford to slow him or narrow the way, and no site's
// stone near (there the squad's one route, planned round it, stays).
bool World::openStraight(const Vec3& a, const Vec3& b, Gait gait) const {
    if (!nav_->clearLine(a, b, gait)) return false;
    const Vec3 d = (b - a).flat();
    const int64_t steps = (d.length() / 4).floorToInt() + 1;
    for (int64_t i = 0; i <= steps; ++i) {
        const Vec3 p = a + d * Fixed::fromRatio(i, steps);
        const Ground g = groundAt(p.x, p.y);
        if ((g != Ground::Plains && g != Ground::Road && g != Ground::Sand) || nav_->nearSite(p)) return false;
    }
    return true;
}

void World::planMarch(Unit& u, const Vec3& to, const Vec3& from, const Vec3& goal, int32_t men) {
    marchPath(u, to, from, goal, men);
    if (nav_) nav_->roundHouses(u.pos, u.path, u.stats.gait);
}

void World::marchPath(Unit& u, const Vec3& to, const Vec3& from, const Vec3& goal, int32_t men) {
    if (!nav_) {
        planPath(u, to);
        return;
    }
    // By a castle's walls (or any site's stone) each man's own way; across open plain in
    // front of them, on the ground at both ends, he marches with the group like anywhere.
    if (!config_.region->ramparts().empty()) {
        if (nav_->nearSite(u.pos) || nav_->nearSite(to) || nav_->nearSite(from) || nav_->nearSite(goal) || !openStraight(from, goal, u.stats.gait)) {
            planPath(u, to);
            return;
        }
        u.path.clear();
        u.pathIndex = 0;
        if (planRampartPath(u, to)) return;
    }
    // Onto or off a ruin's platform each man finds his own way, by its stair.
    if (!config_.region->floors().empty() && (nav_->floorAt(u.pos, true) >= 0 || nav_->floorAt(to, false) >= 0 ||
                                              nav_->floorAt(from, false) >= 0 || nav_->floorAt(goal, false) >= 0)) {
        planPath(u, to);
        return;
    }
    u.path.clear();
    u.pathIndex = 0;
    // One route for the squad (planned once a tick for all of them).
    std::vector<Vec3> route = bodyRoute(from, goal, u.stats.gait, men);
    if (!route.empty()) {
        // (Round a narrow place: chosen for them all.)
    } else if (openStraight(from, goal, u.stats.gait)) {
        // Across open ground the group takes the straight line, not the road's: a marching
        // soldier is held to the group's pace (Command::speed), so a road saves him nothing,
        // and the cheapest way for everyone is one lane down it (a column of the whole army).
        route = {(from + goal) * Fixed::fromRatio(1, 2), goal};
    } else {
        groundPath(from, goal, route, u.stats.gait);
    }
    if (route.size() <= 1) {
        groundPath(u.pos, to, u.path, u.stats.gait);
        return;
    }
    // A point every so often along it: the files keep their width up to a narrow place, fold there, and open out again past
    // it. (With only the route's own turns they drew together from the first stride, and were apart again only at the end.)
    bool byStone = nav_->nearSite(from) || nav_->nearSite(to);
    for (const Vec3& r : route) byStone = byStone || nav_->nearSite(r);
    if (!byStone) {
        std::vector<Vec3> close;
        Vec3 last = from;
        for (const Vec3& r : route) {
            const Vec3 leg = (r - last).flat();
            const int64_t n = r.z != Fixed::zero() || last.z != Fixed::zero() ? 1 : (leg.length() / kMarchStage).floorToInt() + 1;
            for (int64_t i = 1; i < n; ++i) close.push_back(last.flat() + leg * Fixed::fromRatio(i, n));
            close.push_back(r);
            last = r;
        }
        route = std::move(close);
    }
    // Each soldier keeps his file, to the side of the route by his own place's
    // offset from the group's goal. On open ground the whole width of the
    // group is kept (a block advancing, each man on a line parallel to the
    // route); where the route runs on a road, a bridge, a ford or other
    // narrow ground he keeps within the ground the route is on, so the group
    // narrows to the width that ground allows and spreads again after.
    const Vec3 dir = flatDirection(route[route.size() - 2], goal, flatDirection(from, goal, u.facing));
    const Fixed want = clamp((to - goal).flat().dot(Vec3{dir.y, -dir.x, Fixed::zero()}), -kMarchFileWide, kMarchFileWide);
    // A route that passes a site's stone keeps the narrow file all the way (the way round it was planned for that).
    bool stoneNear = nav_->nearSite(from) || nav_->nearSite(to);
    for (const Vec3& r : route) stoneNear = stoneNear || nav_->nearSite(r);
    const auto open = [](Ground g) { return g == Ground::Plains || g == Ground::Forest || g == Ground::Sand; };
    for (size_t k = 0; k + 1 < route.size(); ++k) {
        const Vec3 w = route[k];
        const Vec3 d = flatDirection(k == 0 ? from : route[k - 1], route[k + 1], dir);
        const Vec3 side{d.y, -d.x, Fixed::zero()};
        const Ground onRoute = groundAt(w.x, w.y);
        Vec3 chosen = w;
        // The widest file the ground allows: his own, then halved, down to the old narrow file.
        for (Fixed file = want;; file = file / 2) {
            // (By a site's stone only the narrow file: the squad's way round it was planned for that.)
            const bool wide = abs(file) > kMarchFile && !stoneNear;
            if (!wide) file = clamp(want, -kMarchFile, kMarchFile);
            const Vec3 p = w + side * file;
            const Ground g = groundAt(p.x, p.y);
            bool ok = !nav_->blocked(p) && (g == onRoute || (wide && open(onRoute) && (open(g) || g == Ground::Road)));
            if (ok && wide && (nav_->nearSite(p) || !nav_->clearLine(p, route[k + 1], u.stats.gait) ||
                                (!u.path.empty() && !nav_->clearLine(u.path.back(), p, u.stats.gait)))) ok = false;
            // (His narrow file too must be there to be walked to: else the route's own point, which his last one was chosen in sight of.)
            if (ok && !wide && !stoneNear && !u.path.empty() && !nav_->clearLine(u.path.back(), p, u.stats.gait)) ok = false;
            // By a site's stone his file's way must stay as clear of it as the
            // route's: from his last point and on to the route's next, else he
            // closes on the route there (a file on the inside of a corner).
            if (ok && (nav_->nearSite(w) || nav_->nearSite(p))) {
                const Vec3 next = route[k + 1];
                ok = nav_->clearLine(w, p, u.stats.gait) && nav_->clearLine(p, next, u.stats.gait) &&
                     (u.path.empty() || nav_->clearLine(u.path.back(), p, u.stats.gait));
            }
            if (ok) {
                chosen = p;
                break;
            }
            if (!wide) break;
        }
        u.path.push_back(chosen);
    }
    // Skip waypoints already behind him, and join the route where he can.
    size_t skip = 0;
    while (skip + 1 < u.path.size() &&
           (u.path[skip + 1] - u.pos).flat().lengthSq() <= (u.path[skip + 1] - u.path[skip]).flat().lengthSq())
        ++skip;
    u.path.erase(u.path.begin(), u.path.begin() + static_cast<long>(skip));
    if (!nav_->clearLine(u.pos, u.path.front(), u.stats.gait)) {
        std::vector<Vec3> join;
        groundPath(u.pos, u.path.front(), join, u.stats.gait);
        u.path.insert(u.path.begin(), join.begin(), join.end() - 1);
    }
    // His own place at the end may lie round a site's stone from the route's.
    if ((nav_->nearSite(to) || nav_->nearSite(u.path.back())) && !nav_->clearLine(u.path.back(), to, u.stats.gait)) {
        const Vec3 last = u.path.back();
        groundPath(last, to, u.path, u.stats.gait);
        return;
    }
    u.path.push_back(to);
}

void World::groundPath(const Vec3& from, const Vec3& to, std::vector<Vec3>& out, Gait gait) {
    if (!nav_) {
        out.push_back(to);
        return;
    }
    // Units of a squad start and end in neighbouring cells; plan once per cell
    // pair (on a ruin's platform, per cell of its finer grid: NavGrid::floorCell).
    const int64_t cs = nav_->cellSize();
    const auto cell = [&](const Vec3& p, bool byHeight) {
        const int32_t f = nav_->floorCell(p, byHeight);
        return f >= 0 ? (int64_t{1} << 40) + f : (p.x.floorToInt() / cs) * 4096 + p.y.floorToInt() / cs;
    };
    const auto key = std::make_tuple(static_cast<int>(gait), cell(from, true), cell(to, false));
    auto it = pathCache_.find(key);
    if (it == pathCache_.end() && config_.region && !config_.region->ramparts().empty()) {
        // Round a castle a squad's men, come down the same ramp, share one
        // route: one planned this tick from the same cell to a goal a few
        // metres from this one, its last leg turned to this goal (in plain
        // sight of the waypoint before it).
        constexpr Fixed kShare = Fixed::fromInt(8);
        for (auto j = pathCache_.lower_bound(std::make_tuple(std::get<0>(key), std::get<1>(key), std::numeric_limits<int64_t>::min()));
             j != pathCache_.end() && std::get<0>(j->first) == std::get<0>(key) && std::get<1>(j->first) == std::get<1>(key); ++j) {
            const std::vector<Vec3>& r = j->second;
            if (r.size() < 2 || (r.back() - to).flat().lengthSq() > kShare * kShare || !nav_->clearLine(r[r.size() - 2], to, gait)) continue;
            out.insert(out.end(), r.begin(), r.end());
            out.back() = to;
            return;
        }
    }
    if (it == pathCache_.end()) {
        std::vector<Vec3> route;
        if (!nav_->findPath(from, to, route, gait) && !routeToGate(from, to, route, gait)) route = {to};
        it = pathCache_.emplace(key, std::move(route)).first;
    } else if (nav_->nearSite(from) || nav_->nearSite(to)) {
        // By a site's stone a route shared across the cell may set off (or end)
        // round the stone from this man: then his own, shared by the metre.
        const std::vector<Vec3>& r = it->second;
        const Vec3 before = r.size() >= 2 ? r[r.size() - 2] : from;
        if (!nav_->clearLine(from, r.front(), gait) || !nav_->clearLine(before, to, gait)) {
            const auto fine = [](const Vec3& p) { return (int64_t{1} << 41) + p.x.floorToInt() * 4096 + p.y.floorToInt(); };
            const auto own = std::make_tuple(static_cast<int>(gait), fine(from), fine(to));
            it = pathCache_.find(own);
            if (it == pathCache_.end()) {
                std::vector<Vec3> route;
                if (!nav_->findPath(from, to, route, gait) && !routeToGate(from, to, route, gait)) route = {to};
                it = pathCache_.emplace(own, std::move(route)).first;
            }
        }
    }
    out.insert(out.end(), it->second.begin(), it->second.end());
    out.back() = to;
}

namespace {
// Where a point lies along a rampart's way round (Rampart::way): the leg's
// index and the distance from its start.
struct RingPos {
    size_t edge = 0;
    Fixed along;
};
RingPos ringPos(const Rampart& rp, const Vec3& p) {
    RingPos best;
    Fixed bestD = Fixed::fromInt(1000000);
    const size_t n = rp.way.size();
    for (size_t e = 0; e < n; ++e) {
        const Vec3 a = rp.way[e], b = rp.way[(e + 1) % n];
        const Vec3 ab = (b - a).flat();
        const Fixed len = ab.length();
        if (len == Fixed::zero()) continue;
        const Fixed t = clamp((p - a).flat().dot(ab) / len, Fixed::zero(), len);
        const Vec3 q = a + ab * (t / len);
        const Fixed d = (p - q).flat().length();
        if (d < bestD) {
            bestD = d;
            best = {e, t};
        }
    }
    return best;
}
// The point on the way round nearest p.
Vec3 onWalk(const Rampart& rp, const Vec3& p) {
    const RingPos rpos = ringPos(rp, p);
    const Vec3 a = rp.way[rpos.edge], b = rp.way[(rpos.edge + 1) % rp.way.size()];
    const Fixed len = (b - a).flat().length();
    return len > Fixed::zero() ? a + (b - a) * (rpos.along / len) : a;
}
// The shorter way round the ring from one point to another: the bends passed
// (the corners, and round each tower on its gallery).
std::vector<Vec3> ringRoute(const Rampart& rp, const Vec3& from, const Vec3& to, Fixed* length) {
    const size_t n = rp.way.size();
    const RingPos a = ringPos(rp, from), b = ringPos(rp, to);
    std::vector<Fixed> lens(n);
    Fixed total;
    for (size_t e = 0; e < n; ++e) {
        lens[e] = (rp.way[(e + 1) % n] - rp.way[e]).flat().length();
        total += lens[e];
    }
    // Forward distance from a to b.
    Fixed fwd;
    if (a.edge == b.edge && b.along >= a.along) {
        fwd = b.along - a.along;
    } else {
        fwd = lens[a.edge] - a.along;
        for (size_t e = (a.edge + 1) % n; e != b.edge; e = (e + 1) % n) fwd += lens[e];
        fwd += b.along;
    }
    std::vector<Vec3> out;
    if (fwd <= total - fwd) {
        if (!(a.edge == b.edge && b.along >= a.along))
            for (size_t e = (a.edge + 1) % n;; e = (e + 1) % n) {
                out.push_back(rp.way[e]);
                if (e == b.edge) break;
            }
        if (length) *length = fwd;
    } else {
        if (!(a.edge == b.edge && b.along <= a.along))
            for (size_t e = a.edge;; e = (e + n - 1) % n) {
                out.push_back(rp.way[e]);
                if (e == (b.edge + 1) % n) break;
            }
        if (length) *length = total - fwd;
    }
    out.push_back(to);
    return out;
}
// Along a walk, keep to the right of it: the walk is wide enough for two
// lanes, so men going opposite ways pass instead of meeting head on. The
// route's corners are mitred onto the lane, and lane points are added a
// metre into the first and last legs (the destination stays where it is).
std::vector<Vec3> keepRight(const Rampart& rp, const Vec3& from, std::vector<Vec3> route) {
    if (route.empty()) return route;
    // Lanes either side of the middle of the walk (inside the parapet).
    const Fixed parapet = Continent::Castle::kParapetThick;
    const Fixed lane = (rp.halfThick * 2 - parapet) / 4, shift = parapet / 2;
    const auto unit = [](const Vec3& v) {
        const Fixed len = v.flat().length();
        return len > Fixed::zero() ? v.flat() / len : Vec3{};
    };
    const auto rightOf = [](const Vec3& d) { return Vec3{d.y, -d.x, Fixed::zero()}; };
    // The lane's offset from the middle of the wall for a leg running `dir` past p.
    const auto laneAt = [&](const Vec3& right, const Vec3& p) {
        const bool outward = right.dot((p - rp.centre).flat()) > Fixed::zero();
        return outward ? lane - shift : lane + shift;
    };
    std::vector<Vec3> pts{from};
    pts.insert(pts.end(), route.begin(), route.end());
    std::vector<Vec3> out;
    const size_t n = pts.size();
    for (size_t i = 1; i + 1 < n; ++i) {  // the corners
        const Vec3 rin = rightOf(unit(pts[i] - pts[i - 1])), rout = rightOf(unit(pts[i + 1] - pts[i]));
        const Vec3 b = rin + rout;
        const Fixed b2 = b.flat().lengthSq();
        if (i == 1 && (pts[1] - from).flat().length() > Fixed::fromInt(3)) {
            const Vec3 d = unit(pts[1] - from), mid = onWalk(rp, from + d);
            out.push_back(mid + rightOf(d) * laneAt(rightOf(d), mid));
        }
        out.push_back(b2 > Fixed::fromRatio(1, 10) ? pts[i] + b * (laneAt(rin, pts[i]) * 2 / b2) : pts[i]);
    }
    // The last leg: onto the lane, then off it to the destination.
    const Vec3 to = pts[n - 1], prev = out.empty() ? from : out.back();
    if ((to - prev).flat().length() > Fixed::fromInt(3)) {
        const Vec3 d = unit(to - prev), first = onWalk(rp, prev + d), last = onWalk(rp, to - d);
        if (out.empty()) out.push_back(first + rightOf(d) * laneAt(rightOf(d), first));
        out.push_back(last + rightOf(d) * laneAt(rightOf(d), last));
    }
    for (Vec3& p : out) p.z = to.z;
    out.push_back(to);
    return out;
}
// Men on foot (and dwarves, elves, giants, the dead) climb castle ramps to
// the walls; horses, wolves, engines and beasts too big for the walk do not.
bool climbsRamps(const UnitStats& s) {
    return s.gait != Gait::Horse && s.gait != Gait::Wolf && s.gait != Gait::Wheeled && s.radius <= Fixed::fromRatio(6, 5);
}
// Where a point is among the castles' walls: up a ring's ramp (its slope or
// the landing at its head), on a ring's walk, or on the ground.
struct Perch {
    int ring = -1;  // -1: on the ground
    int ramp = -1;  // up that ring's ramp; -1: on its walk
    Fixed along;    // up a ramp: how far from its foot
};
// A soldier is placed by his height (beside the upper slope of a ramp, the
// walk stands higher than it); where an order sends him, by the map alone.
Perch perchOf(const Region& rg, const Vec3& p, bool byHeight) {
    const Fixed landing = Continent::Castle::kRampLanding, halfWidth = Continent::Castle::kRampHalfWidth;
    for (size_t i = 0; i < rg.ramparts().size(); ++i) {
        const Rampart& rp = rg.ramparts()[i];
        for (size_t s = 0; s < rp.ramps.size(); ++s) {
            // The slope and the landing, one strip from the foot to the
            // landing's end (the head is half a metre short of it).
            const auto& [foot, head] = rp.ramps[s];
            const Vec3 run = (head - foot).flat();
            const Fixed len = run.length();
            if (len <= Fixed::zero()) continue;
            const Vec3 dir = run / len, d = (p - foot).flat();
            const Fixed along = d.dot(dir), end = len + Fixed::fromRatio(1, 2);
            if (along < Fixed::zero() || along > end || abs(d.x * dir.y - d.y * dir.x) > halfWidth) continue;
            if (byHeight) {
                const Fixed slope = max(Fixed::one(), end - landing);
                const Fixed surface = foot.z + (head.z - foot.z) * min(along, slope) / slope;
                if (abs(p.z - surface) > Fixed::fromRatio(1, 2)) continue;
            }
            return {static_cast<int>(i), static_cast<int>(s), along};
        }
    }
    if (byHeight) {
        if (const int ring = rg.rampartAt(p.x, p.y, p.z); ring >= 0) return {ring, -1, {}};
        // Up at a walk's height beside its way round (on the walk where the
        // way bends round a tower, or on a gallery's outer part): on that walk.
        for (size_t i = 0; i < rg.ramparts().size(); ++i) {
            const Rampart& rp = rg.ramparts()[i];
            if (rp.way.empty() || abs(p.z - rp.way.front().z) > Fixed::one() || !Gate::inside(rp, p)) continue;
            const Fixed reach = rp.halfThick + Continent::Castle::kGalleryWidth;
            for (size_t e = 0; e < rp.way.size(); ++e) {
                const Vec3 a = rp.way[e], ab = (rp.way[(e + 1) % rp.way.size()] - a).flat();
                const Fixed len2 = ab.lengthSq();
                const Fixed t = len2 > Fixed::zero() ? clamp((p - a).flat().dot(ab) / len2, Fixed::zero(), Fixed::one()) : Fixed::zero();
                if ((p - (a + ab * t)).flat().lengthSq() <= reach * reach) return {static_cast<int>(i), -1, {}};
            }
        }
        return {};
    }
    for (size_t i = 0; i < rg.ramparts().size(); ++i)
        if (rg.rampartAt(p.x, p.y, rg.ramparts()[i].corners.front().z) == static_cast<int>(i)) return {static_cast<int>(i), -1, {}};
    return {};
}
// The ground just off a ramp's foot, in line with it: men step on and off a
// ramp there, by its end, never up or down its sides.
constexpr Fixed kRampApron = Fixed::fromRatio(3, 2);
Vec3 apronOf(const Rampart& rp, size_t s) {
    const auto& [foot, head] = rp.ramps[s];
    const Vec3 run = (head - foot).flat();
    const Fixed len = run.length();
    return len > Fixed::zero() ? foot - run * (kRampApron / len) : foot;
}
// Between the apron and a point on the ground beside the ramp (past its
// foot), the way goes round the foot's corner, not over the ramp's side:
// that corner, if there is one to go round.
bool footCorner(const Rampart& rp, size_t s, const Vec3& p, Vec3& corner) {
    const auto& [foot, head] = rp.ramps[s];
    const Vec3 run = (head - foot).flat();
    const Fixed len = run.length();
    if (len <= Fixed::zero()) return false;
    const Vec3 dir = run / len, side{dir.y, -dir.x, Fixed::zero()}, d = (p - foot).flat();
    const Fixed across = d.dot(side), wide = Continent::Castle::kRampHalfWidth + Fixed::fromRatio(1, 2);
    if (d.dot(dir) <= Fixed::zero() || abs(across) <= Continent::Castle::kRampHalfWidth) return false;
    corner = foot - dir * kRampApron + side * (across < Fixed::zero() ? -wide : wide);
    corner.z = foot.z;
    return true;
}
// A way between a perch and the ground: where it meets the ground (the apron
// of the ramp taken, or the point itself, on the ground), how far it is from
// there by the walk and the ramp, and the ramp.
struct RampWay {
    Vec3 foot;
    Fixed cost;
    int ramp = -1;
};
std::vector<RampWay> rampWays(const Region& rg, const Perch& p, const Vec3& at) {
    if (p.ring < 0) return {{at, Fixed::zero(), -1}};
    const Rampart& rp = rg.ramparts()[static_cast<size_t>(p.ring)];
    if (p.ramp >= 0) return {{apronOf(rp, static_cast<size_t>(p.ramp)), p.along + kRampApron, p.ramp}};
    std::vector<RampWay> out;
    for (size_t s = 0; s < rp.ramps.size(); ++s) {
        const auto& [foot, head] = rp.ramps[s];
        const Vec3 side = onWalk(rp, head);
        Fixed along;
        ringRoute(rp, at, side, &along);
        out.push_back({apronOf(rp, s), along + (head - side).flat().length() + (head - foot).flat().length() + kRampApron, static_cast<int>(s)});
    }
    return out;
}
// Roughly how far it is on foot from x to y: straight, but out or in by the
// gate of each ring of walls between them (the nearest first).
Fixed groundEstimate(const Region& rg, Vec3 x, const Vec3& y) {
    const auto& gs = rg.gates();
    const size_t n = std::min<size_t>(gs.size(), 64);
    Fixed total;
    uint64_t used = 0;
    for (size_t k = 0; k < n; ++k) {
        size_t best = n;
        Fixed bestD;
        for (size_t i = 0; i < n; ++i) {
            if ((used >> i & 1) != 0) continue;
            const Rampart& ring = rg.ramparts()[static_cast<size_t>(gs[i].ring)];
            if (Gate::inside(ring, x) == Gate::inside(ring, y)) continue;
            const Fixed d = ((gs[i].a + gs[i].b) * Fixed::fromRatio(1, 2) - x).flat().length();
            if (best == n || d < bestD) {
                best = i;
                bestD = d;
            }
        }
        if (best == n) break;
        used |= uint64_t{1} << best;
        // Through it: out beyond the doors, or in past the passage.
        const Gate& g = gs[best];
        const Rampart& ring = rg.ramparts()[static_cast<size_t>(g.ring)];
        const Vec3 c = (g.a + g.b) * Fixed::fromRatio(1, 2);
        const Fixed through = Gate::inside(ring, x) ? Fixed::one() : -(ring.halfThick * 2 + Fixed::one());
        total += bestD + abs(through);
        x = c + g.out * through;
    }
    return total + (y - x).flat().length();
}
}  // namespace

bool World::planRampartPath(Unit& u, const Vec3& to) {
    // Up the ramps to the wall-walks, along them and down again, and round by
    // the gates on the ground between: never off a walk but down a ramp.
    // Horses, wolves, wheels and the largest beasts do not go up on the walls.
    const Region& rg = *config_.region;
    if (!climbsRamps(u.stats)) return false;
    const Vec3 from = u.pos;
    const Perch a = perchOf(rg, from, true), b = perchOf(rg, to, false);
    if (a.ring < 0 && b.ring < 0) return false;
    if (a.ring >= 0 && a.ring == b.ring && a.ramp < 0 && b.ramp < 0) {
        // Along the walk.
        const Rampart& rp = rg.ramparts()[static_cast<size_t>(a.ring)];
        u.path = keepRight(rp, from, ringRoute(rp, from, to, nullptr));
        return true;
    }
    // Up on the same ring at both ends, a ramp at one or both: by its walk,
    // unless down one ramp and over the ground to another is shorter.
    Fixed upper = -Fixed::one();
    if (a.ring >= 0 && a.ring == b.ring) {
        const Rampart& rp = rg.ramparts()[static_cast<size_t>(a.ring)];
        if (a.ramp >= 0 && a.ramp == b.ramp) {
            upper = (to - from).flat().length();
        } else {
            Vec3 p = from, q = to;
            Fixed cost;
            if (a.ramp >= 0) {
                const Vec3 head = rp.ramps[static_cast<size_t>(a.ramp)].second;
                p = onWalk(rp, head);
                cost += (head - from).flat().length() + (p - head).flat().length();
            }
            if (b.ramp >= 0) {
                const Vec3 head = rp.ramps[static_cast<size_t>(b.ramp)].second;
                q = onWalk(rp, head);
                cost += (head - q).flat().length() + (to - head).flat().length();
            }
            Fixed along;
            ringRoute(rp, p, q, &along);
            upper = cost + along;
        }
    }
    // Down to the ground and up again: the ramp to go down by (along the walk
    // to it, or the one he is on) and the one to go up by, the pair that makes
    // the whole way shortest, the ground between reckoned through the gates.
    const std::vector<RampWay> downs = rampWays(rg, a, from), ups = rampWays(rg, b, to);
    size_t down = 0, up = 0;
    Fixed lower = -Fixed::one();
    for (size_t i = 0; i < downs.size(); ++i) {
        for (size_t j = 0; j < ups.size(); ++j) {
            const Fixed cost = downs[i].cost + groundEstimate(rg, downs[i].foot, ups[j].foot) + ups[j].cost;
            if (lower >= Fixed::zero() && cost >= lower) continue;
            lower = cost;
            down = i;
            up = j;
        }
    }
    if (upper < Fixed::zero() && lower < Fixed::zero()) return false;
    if (upper >= Fixed::zero() && (lower < Fixed::zero() || upper <= lower)) {
        const Rampart& rp = rg.ramparts()[static_cast<size_t>(a.ring)];
        if (a.ramp >= 0 && a.ramp == b.ramp) {
            u.path = {to};  // along the ramp
            return true;
        }
        Vec3 p = from;
        if (a.ramp >= 0) {
            // Up the ramp he is on, and onto the walk.
            const Vec3 head = rp.ramps[static_cast<size_t>(a.ramp)].second;
            p = onWalk(rp, head);
            u.path.push_back(head);
            u.path.push_back(p);
        }
        const Vec3 q = b.ramp >= 0 ? onWalk(rp, rp.ramps[static_cast<size_t>(b.ramp)].second) : to;
        const std::vector<Vec3> walk = keepRight(rp, p, ringRoute(rp, p, q, nullptr));
        u.path.insert(u.path.end(), walk.begin(), walk.end());
        if (b.ramp >= 0) {
            // Off the walk onto the ramp, and down it.
            u.path.push_back(rp.ramps[static_cast<size_t>(b.ramp)].second);
            u.path.push_back(to);
        }
        return true;
    }
    const RampWay& off = downs[down];
    const RampWay& on = ups[up];
    if (a.ring >= 0) {
        // Along the walk to the head of a ramp, down it, and off its foot.
        const Rampart& rp = rg.ramparts()[static_cast<size_t>(a.ring)];
        const auto& [foot, head] = rp.ramps[static_cast<size_t>(off.ramp)];
        if (a.ramp < 0) {
            const Vec3 side = onWalk(rp, head);
            u.path = keepRight(rp, from, ringRoute(rp, from, side, nullptr));
            u.path.push_back(head);
        }
        u.path.push_back(foot);
        u.path.push_back(off.foot);
    }
    // Over the ground, out and in by the gates (and round a ramp's foot).
    const size_t leg = u.path.size();
    groundPath(off.foot, on.foot, u.path, u.stats.gait);
    if (Vec3 corner; a.ring >= 0 && footCorner(rg.ramparts()[static_cast<size_t>(a.ring)], static_cast<size_t>(off.ramp), u.path[leg], corner))
        u.path.insert(u.path.begin() + static_cast<long>(leg), corner);
    if (b.ring >= 0) {
        // Onto the ramp by its foot, up it (and along the walk).
        const Rampart& tr = rg.ramparts()[static_cast<size_t>(b.ring)];
        const auto& [foot, head] = tr.ramps[static_cast<size_t>(on.ramp)];
        const Vec3 before = u.path.size() >= 2 ? u.path[u.path.size() - 2] : from;
        if (Vec3 corner; footCorner(tr, static_cast<size_t>(on.ramp), before, corner)) u.path.insert(u.path.end() - 1, corner);
        u.path.push_back(foot);
        if (b.ramp >= 0) {
            u.path.push_back(to);
        } else {
            const Vec3 side = onWalk(tr, head);
            u.path.push_back(head);
            u.path.push_back(side);
            const std::vector<Vec3> walk = keepRight(tr, side, ringRoute(tr, side, to, nullptr));
            u.path.insert(u.path.end(), walk.begin(), walk.end());
        }
    }
    return true;
}

namespace {
// Ground he runs on: not through water, mud or thick wood (gait.h's share of his speed there).
// An arrow hurts a running man this much more, and he turns half as many on his shield: he cannot keep it before him.
constexpr int32_t kRunShotPct = 150;
constexpr Fixed kRunFooting = Fixed::fromRatio(3, 5);
constexpr int32_t kWindRestWalking = 4, kWindRestStanding = 2;  // a tick of wind got back every so many ticks
constexpr int32_t kSecondWindPct = 40;                          // blown, he walks until he has this much of it back

}  // namespace

int32_t World::wholeWind(const Unit& u) { return fullWind(u); }

Fixed Unit::windShare() const {
    const int32_t full = fullWind(*this);
    return full > 0 ? min(Fixed::one(), Fixed::fromRatio(wind, full)) : Fixed::one();
}

bool World::breaksIntoRun(Unit& u, Fixed footing) {
    if (u.stats.windTicks <= 0) return false;
    if (u.runTick == tick_ + 1) return u.running;  // (a second step in one tick: the same pace, no more wind)
    const bool ran = u.running;
    u.running = false;
    u.runTick = tick_ + 1;
    if (!u.hasMoveTarget && u.targetUnit == kNoEntity) u.hurrying = false;
    // (Not a broken man: he goes stumbling, looking behind him, and whoever comes after him at a run has him.)
    const bool eager = u.hurrying || u.closing;
    if (!eager || footing < kRunFooting || u.wind <= 0) return false;
    if (!ran && u.wind * 100 < fullWind(u) * kSecondWindPct) return false;
    --u.wind;
    return u.running = true;
}

bool World::walk(Unit& u, const Vec3& bound, Fixed speedScale) {
    // Going round a trunk he could not get by: the points of his way about it first (skirtTrunks).
    Vec3 to = bound;
    if (!u.skirt.empty()) {
        if ((bound - u.skirtTo).flat().lengthSq() > Fixed::fromInt(36) || tick_ - u.trunkTick > 12 * kTicksPerSecond) u.skirt.clear();
        while (!u.skirt.empty() && (u.skirt.front() - u.pos).flat().lengthSq() < Fixed::fromRatio(9, 100)) u.skirt.erase(u.skirt.begin());
        if (!u.skirt.empty()) to = u.skirt.front();
    }
    const bool skirting = !u.skirt.empty();
    const Vec3 delta = (to - u.pos).flat();
    const Fixed dist = delta.length();
    const Ground under = groundAt(u.pos.x, u.pos.y);
    Fixed speed = u.stats.moveSpeed * speedScale * gaitSpeed(u.stats.gait, under);
    if (breaksIntoRun(u, gaitSpeed(u.stats.gait, under)))
        speed = u.stats.runSpeed * ownMeasure(u, 0x2F6E1u, 5) / 100 * gaitSpeed(u.stats.gait, under);  // each man for himself
    if (speed == Fixed::zero()) speed = u.stats.moveSpeed / 4;  // wading out of deep water
    else if (onOwnLand(u, under)) speed = speed * (100 + kRealmPacePct) / 100;  // his realm's own kind of country
    // (A slope is nothing to wings: a flier on his feet hops what a man climbs. units.h slopePct.)
    const bool winged = u.stats.flyAltitude > Fixed::zero();
    if (!winged && steeperThan(u.pos.x, u.pos.y, kSteepSlope)) speed *= kSteepSpeed;
    if (!fireCells_.empty()) speed = speed * fireWalkPct(u.pos) / 100;  // through burning ground (world_fire.cpp)
    if (!works_.empty()) speed = speed * workPacePct(u) / 100;  // over a palisade, through abatis (world_works.cpp)
    if (u.scav.lit) speed = speed * kSprintPct / 100;  // a fuse burning in his hands: he sprints (the satchel run)
    if (dist == Fixed::zero()) return true;
    u.facing = delta / dist;
    // Uphill is slow going; downhill a little quicker.
    const Fixed here = standingHeight(u.pos.x, u.pos.y, u.pos.z);
    if (!winged) {
        const Fixed probe = Fixed::one();
        const Fixed grade = standingHeight(u.pos.x + u.facing.x * probe, u.pos.y + u.facing.y * probe, u.pos.z) - here;
        if (grade > Fixed::zero()) speed = speed / (Fixed::one() + grade * kClimbCost * gaitClimbPct(u.stats.gait) / 100);
        else speed = speed * (Fixed::one() + min(kDescentMax, -grade * kDescentGain));
    }
    const Fixed stepLen = speed * kTickDt;
    Vec3 next = dist <= stepLen ? Vec3{to.x, to.y, u.pos.z} : u.pos + u.facing * stepLen;
    // Deep water and cliffs stop walkers: slide along if one axis is clear.
    const auto barred = [&](Fixed x, Fixed y) {
        if (workBars(u, x, y) || ditchBars(u, x, y)) return true;  // timber, and a ditch to horse and wheels (world_works.cpp)
        const Ground g = groundAt(x, y);
        if (g == Ground::DeepWater && !gaitWades(u.stats.gait) && groundAt(u.pos.x, u.pos.y) != Ground::DeepWater) return true;
        // Over the water beside a narrow deck: off the edge is the river.
        Fixed deck;
        if (g == Ground::Bridge && config_.region && !config_.region->deckAt(x, y, deck) && config_.region->underWater(x, y)) return true;
        const Fixed dh = standingHeight(x, y, u.pos.z) - here;
        // Off the end of a bridge deck onto the bank is a step down, never a ledge.
        const auto offDeckEnd = [&] {
            if (!config_.region || dh < -kMaxStepDown * 2) return false;
            for (const uint32_t ki : config_.region->decksAt(u.pos.x, u.pos.y)) {
                const Deck& k = config_.region->decks()[ki];
                if (k.raised || !k.contains(u.pos.x, u.pos.y)) continue;
                const Fixed dx = x - k.centre.x, dy = y - k.centre.y;
                if (abs(dx * k.dir.x + dy * k.dir.y) > k.halfSpan && abs(dx * k.dir.y - dy * k.dir.x) <= k.halfWidth) return true;
            }
            return false;
        };
        const bool deckEnd = offDeckEnd();
        if (dh > kMaxStepUp || (dh < -kMaxStepDown && !deckEnd)) return true;  // a ledge: off a wall-walk, up the side of a ramp
        if (deckEnd) return false;  // off a bridge's end onto its bank: a step down, never a cliff
        if (config_.region && config_.region->inRamp(x, y, u.pos.z + kMaxStepUp)) return true;  // into a ramp's side, below its slope
        // Onto or along a deck is never a cliff, whatever lies below its edges.
        if (g == Ground::Bridge || (config_.region && config_.region->deckBelow(x, y, u.pos.z + kMaxStepUp, deck))) return false;
        const Fixed run = (Vec3{x, y, Fixed::zero()} - u.pos).flat().length();
        if (run <= Fixed::zero() || abs(dh) <= run * kCliffGrade || !steeperThan(x, y, kCliffGrade)) return false;
        // (A blast's hole is no cliff, however it lies on a hillside: a man climbs out of it. The land's own grade is asked.)
        return craters_.empty() || abs(dh - dugAt(x, y) + dugAt(u.pos.x, u.pos.y)) > run * kCliffGrade;
    };
    // Of his own accord a man does not step into burning ground (world_fire.cpp): he goes round its edge, a half turn
    // or a quarter to one side or the other, or stands; a man running for his life goes through if there is no other way.
    bool aside = false;
    if (!fireCells_.empty() && shunsFire(u) && !fireLeaving_ && !inFire(u.pos)) {
        // (He keeps a stride from it: it is spreading.)
        constexpr Fixed kHalfTurn = Fixed::fromRatio(7071, 10000), kFireBerth = Fixed::one();
        const auto burns = [&](const Vec3& p, const Vec3& dir) { return inFire(p) || inFire(p + dir * kFireBerth); };
        const Vec3 f = u.facing, side{-f.y, f.x, Fixed::zero()};
        if (burns(next, f)) {
            const Fixed first = (u.id & 1) != 0 ? Fixed::one() : -Fixed::one();
            for (int k = 0; k < 4 && !aside; ++k) {
                const Fixed way = k % 2 == 0 ? first : -first;
                const Vec3 dir = k < 2 ? (f + side * way) * kHalfTurn : side * way;
                const Vec3 cand = u.pos + dir * stepLen;
                if (burns(cand, dir) || barred(cand.x, cand.y)) continue;
                next = cand;
                aside = true;
            }
            if (!aside && !u.routed) return false;
        }
    }
    // A step into a tree's trunk or a rock is turned along its side, the side toward his way unless a stride along it runs
    // him into another, then the other side. (Pushed straight out of each in turn, a man walked into the notch between a
    // boulder and a rock beside it, his way behind the boulder, stood there for minutes: tests/test_horde.cpp.)
    if (config_.region && !winged && !aside) {
        const auto& obstacles = config_.region->obstacles();
        const auto inside = [&](const Vec3& p, Vec3& centre) {
            bool found = false;
            obstacleGrid_.queryNear(p, u.stats.radius + obstacleReach_, u.stats.radius, [&](uint32_t k) {
                const Obstacle& o = obstacles[k];
                if (found || !o.solid || o.kind == Obstacle::Kind::House || o.standingStone()) return;
                if (!sceneryFires_.empty())
                    if (const SceneryFire* burnt = sceneryFire(k); burnt && burnt->state != SceneryFire::State::Burning) return;
                const Fixed reach = o.radius + u.stats.radius;
                if ((p - o.pos).flat().lengthSq() >= reach * reach) return;
                found = true;
                centre = o.pos;
            });
            for (const Vec3& post : posts_) {
                const Fixed reach = kPostRadius + u.stats.radius;
                if (!found && (p - post).flat().lengthSq() < reach * reach) found = true, centre = post;
            }
            return found;
        };
        Vec3 c;
        if (inside(next, c)) {
            // Slipping by it takes a man a second or so. One who has got nowhere by then stands in a notch between two of
            // them, or goes to and fro between them: he looks for the way round them all. (A minotaur walked into a birch
            // for good, an oak at his other shoulder.)
            constexpr uint32_t kTry = 3 * kTicksPerSecond / 2;
            if (u.trunkSince == 0 || tick_ - u.trunkTick > kTicksPerSecond) u.trunkSince = static_cast<uint32_t>(tick_) + 1, u.trunkAt = u.pos;
            if (!skirting) u.trunkTick = static_cast<uint32_t>(tick_);
            if (tick_ + 1 - u.trunkSince >= kTry) {
                if ((u.pos - u.trunkAt).flat().lengthSq() < Fixed::fromRatio(9, 4)) u.skirt = skirtTrunks(u, bound), u.skirtTo = bound, u.trunkTick = static_cast<uint32_t>(tick_);
                u.trunkSince = static_cast<uint32_t>(tick_) + 1, u.trunkAt = u.pos;
            }
            Vec3 n = (u.pos - c).flat();
            const Fixed len = n.length();
            if (len > Fixed::zero()) {
                n = n / len;
                const Vec3 toward{-n.y, n.x, Fixed::zero()};
                const Vec3 first = toward.dot(u.facing) >= Fixed::zero() ? toward : -toward;
                const Fixed stride = max(stepLen, u.stats.radius * 3);
                for (const Vec3& t : {first, -first}) {
                    Vec3 other;
                    if (inside(u.pos + t * stepLen, other) || inside(u.pos + t * stride, other)) continue;
                    next = u.pos + t * stepLen;
                    break;
                }
            }
        }
    }
    if (Vec3 way; !works_.empty() && !aside && roundTower(u, next, way)) next = u.pos + way * stepLen;
    if (unbidden(u, next)) return false;
    if (barred(next.x, next.y)) {
        if (!barred(next.x, u.pos.y)) next.y = u.pos.y;
        else if (!barred(u.pos.x, next.y)) next.x = u.pos.x;
        else return false;
    }
    const Vec3 moved = (next - u.pos).flat();
    u.pos = next;
    if (moved.lengthSq() > Fixed::zero()) kickRemains(u, u.facing);
    return dist <= stepLen && !aside && !skirting;
}

void World::stickInShield(Unit& u, const Projectile& p, const Vec3& at) {
    // It stands in the wood, till the shield is as full of them as it holds; past that (or caught for him by the shield of the
    // man in front, who has his own) it glances off and falls.
    if (u.stats.shield.blockChance > Fixed::zero() && u.shieldArrows < kMaxShieldArrows) {
        ++u.shieldArrows;
        return;
    }
    spawnDebris(RemainKind::Arrow, p.owner, at, {-p.vel.x / 5, -p.vel.y / 5, abs(p.vel.z) / 5 + Fixed::fromInt(2)});
}

bool World::unbidden(const Unit& u, const Vec3& next) const {
    // A man with no order does not go in by a foe's broken door after the fight: he holds the breach and strikes who comes in
    // reach. (A host that was given no order won three village sieges in four, its free men drawn in one after another.)
    if (!config_.region || gates_.empty() || u.hasMoveTarget || u.occupying || u.routed || u.scav.raiding || u.attackGate >= 0 || u.attackWork >= 0 || u.hasAttackTarget ||
        (u.targetUnit != kNoEntity && !u.targetChosen))
        return false;
    const auto& gs = config_.region->gates();
    for (const size_t i : config_.region->gatesNear(next.x, next.y)) {
        if (!gates_[i].passable() || gates_[i].holder == u.owner || gates_[i].holder == GateState::kNoHolder || next.z >= gs[i].top) continue;
        // (All through the gateway's depth: one shoved a stride in by the men behind him goes no farther of himself.)
        const Rampart& ring = config_.region->ramparts()[static_cast<size_t>(gs[i].ring)];
        const Vec3 mid = (gs[i].a + gs[i].b) * Fixed::fromRatio(1, 2), along{-gs[i].out.y, gs[i].out.x, Fixed::zero()};
        const Fixed now = (u.pos - mid).flat().dot(gs[i].out), then = (next - mid).flat().dot(gs[i].out);
        if (abs((next - mid).flat().dot(along)) > (gs[i].b - gs[i].a).flat().length() / 2 + Fixed::one()) continue;
        if (then < now && then < Fixed::zero() && then > -ring.halfThick * 2 - Fixed::fromInt(3)) return true;
    }
    return false;
}

bool World::filing(const Unit& u) {
    // (As followPath has it: a waypoint on his way with its height given. Not the last: where he is going he takes his
    // place, with room.)
    if (!u.hasMoveTarget || u.pathIndex + 1 >= u.path.size()) return false;
    const Vec3& w = u.path[u.pathIndex];
    // (And near any turn of a way: a gate, a causeway, the end of a wall. A body of men closes up to go through a gap.)
    return w.z != Fixed::zero() || (w - u.pos).flat().lengthSq() < kFileNear * kFileNear;
}

bool World::followPath(Unit& u, Fixed pace) {
    if (u.path.empty()) return true;
    const Vec3& waypoint = u.path[std::min<size_t>(u.pathIndex, u.path.size() - 1)];
    const bool last = u.pathIndex + 1 >= u.path.size();
    const bool arrived = walk(u, waypoint, pace);
    bool onward = false;
    // A ramp's foot and the walk's lanes (their heights given) are reached,
    // not cut: beside a ramp is not on it.
    const bool raised = waypoint.z != Fixed::zero();
    // The end of a bridge's deck is reached, not cut: a deck may be no wider than a man and a corner cut to the next waypoint
    // from beside it leaves the deck's width (the water beside it is a drop).
    bool deckEnd = false;
    if (!raised && !last && config_.region && !config_.region->decks().empty()) {
        for (const uint32_t ki : config_.region->decksAt(waypoint.x, waypoint.y)) {
            const Deck& k = config_.region->decks()[ki];
            if (k.raised || !k.contains(waypoint.x, waypoint.y) || k.contains(u.pos.x, u.pos.y)) continue;  // (not for a man already on that deck)
            const Vec3 d = (waypoint - k.centre).flat();
            deckEnd = deckEnd || abs(d.x * k.dir.x + d.y * k.dir.y) > k.halfSpan - Fixed::fromRatio(3, 5);
        }
    }
    if (deckEnd && !arrived && (waypoint - u.pos).flat().lengthSq() < Fixed::one()) onward = true;
    // (A body wider than the walk's lane is held off the parapet and cannot centre on it: his own breadth is near enough.)
    const Fixed raisedReach = max(kRaisedReach, u.stats.radius);
    if (raised && !last && !arrived && (waypoint - u.pos).flat().lengthSq() < raisedReach * raisedReach) onward = true;
    if (!last && !arrived && !raised && !deckEnd && (waypoint - u.pos).flat().lengthSq() < kWaypointNear * kWaypointNear) {
        const Vec3& next = u.path[u.pathIndex + 1];
        onward = (waypoint - u.pos).flat().lengthSq() < kWaypointReach * kWaypointReach ||
                 (next - u.pos).flat().lengthSq() < (next - waypoint).flat().lengthSq();
        if (onward && nav_) {
            // ... unless that cuts over slower ground than the way by the waypoint.
            Fixed slowest = Fixed::fromInt(100), via = Fixed::fromInt(100);
            nav_->travelTime(u.pos, next, u.stats.gait, &slowest);
            nav_->travelTime(waypoint, next, u.stats.gait, &via);
            onward = slowest >= via && nav_->clearLine(u.pos, next, u.stats.gait);
            // By a site's stone the next leg may be clear only from the
            // waypoint itself, which a file's men cannot all stand on: within
            // a man's breadth of it is there.
            // (Anywhere else too: of two men whose one point it was, each held the other off it for good.)
            const Fixed breadth = u.stats.radius * 2;
            if (!onward && slowest >= via && (waypoint - u.pos).flat().lengthSq() < breadth * breadth) onward = true;
        }
    }
    if (!last && (arrived || onward)) {
        // The next leg of the route begins (the leash is measured from it).
        const Vec3 passed = waypoint;  // (a copy: a new plan clears the path)
        u.routeFrom = passed;
        ++u.pathIndex;
        // In a gateway whose doors were shut when he set out: the way beyond them was not known, only where he is bound
        // (routeToGate). Now it is. (Sent out by the front gate to the field behind the castle, they turned about in it and
        // walked back through the yard to the far wall.)
        if (nav_ && raised && u.pathIndex + 1 == u.path.size()) {
            const auto& gs = config_.region->gates();
            for (const size_t i : config_.region->gatesNear(passed.x, passed.y)) {
                if (((gs[i].a + gs[i].b) * Fixed::fromRatio(1, 2) - passed).flat().lengthSq() > Fixed::fromRatio(1, 100) || !gates_[i].passable()) continue;
                planPath(u, u.moveTarget);
                break;
            }
        }
        return false;
    }
    // Shoved out of sight of his next point and going nowhere (into the stone beside a gateway): his way anew from here.
    if (nav_ && !arrived && !raised && (tick_ + u.id) % kStallTicks == 0) {
        const bool stalled = (u.pos - u.stallAt).flat().lengthSq() < Fixed::fromRatio(1, 4);
        u.stallAt = u.pos;
        if (stalled && !nav_->clearLine(u.pos, waypoint, u.stats.gait)) planPath(u, u.moveTarget);
    }
    return last && arrived;
}

void World::updateUnit(Unit& u) {
    // A satchel in a scavenger's hands burns on whatever he is doing.
    if (u.scav.satchel) burnHeld(u);
    // Not raiding, he throws it before it goes off in his hands.
    if (u.scav.satchel && !u.scav.lit && !u.scav.raiding && u.targetUnit == kNoEntity && u.alive() && !u.inAir()) shedBurning(u);
    if (u.airborne) {
        updateAirborne(u);
        return;
    }
    if (u.shelter > 0) --u.shelter;
    if (u.errand.on() && !u.alive()) {  // (struck down off the stone he stood on: he falls from it)
        u.errand = {};
        u.airborne = true;
        return;
    }
    if (u.hurl > 0 && (!u.alive() || u.down > 0)) dropBoulder(u);
    if (!u.alive()) {
        // Cut down in a melee this very tick, before his turn came: the blow he was about to strike (world_combat.cpp).
        if (std::find(felled_.begin(), felled_.end(), u.id) != felled_.end()) partingBlow(u);
        return;
    }
    // A man the garrison has stationed is the garrison's: the post an earlier order of the player's left him (Unit::posted)
    // is over, as the next order would end it. (Kept, it walked him back from his embrasure or his place in the horseshoe
    // to where the order had left him, and the keepers sent him up again, to and fro for as long as a foe was near.)
    if (u.stationed) u.posted = false;
    if (u.reloadRemaining > 0) --u.reloadRemaining;
    if (u.heldShot > 0) --u.heldShot;
    if (u.heldFor > 0 && u.heldTick + 1 < tick_) u.heldFor = 0;  // (he held no shot last tick: the wait is over)
    if (u.meleeCooldown > 0) --u.meleeCooldown;
    if (u.healCooldown > 0) --u.healCooldown;
    if (u.layCooldown > 0) --u.layCooldown;
    if (u.stats.windTicks > 0) {
        // He gets his wind back, but not with a blade at his throat; and he runs on only if he steps out again this tick.
        const bool ran = u.runTick == tick_;
        if (!ran) u.running = false;
        if (!u.running && !u.engaged && u.wind < fullWind(u) && (tick_ + u.id) % (u.stride == Vec3{} ? kWindRestStanding : kWindRestWalking) == 0) ++u.wind;
        u.closing = false;
    }
    u.engaged = false;
    const EntityId lastFoe = u.foe;
    u.foe = kNoEntity;
    // Thrown and winded: on the ground, then getting up; his orders wait for him.
    if (u.down > 0) {
        --u.down;
        u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
        // (He was carried off his road: a new one from where he lies.)
        if (u.down == 0 && u.hasMoveTarget && nav_) planPath(u, u.moveTarget);
        // With nothing else to do, back to the fight he was thrown out of.
        if (u.down == 0) u.tossed = u.rallyBack = u.tossed && !u.routed && !u.posted && !u.stationed && !u.occupying && u.guard == kNoEntity && !hasOrder(u);
        return;
    }
    if (u.errand.on()) {
        errandTick(u);
        return;
    }
    // On a watchtower, at a work, on a sortie (world_works.cpp, world_sortie.cpp).
    if (worksTick(u)) return;

    const bool flier = u.stats.flyAltitude > Fixed::zero();
    if (flier && u.flight != Unit::Flight::Grounded) {
        updateFlight(u);
        return;
    }
    // Resting on the ground restores a flier at half the rate flying spends it.
    if (flier && u.stamina < u.stats.staminaTicks && tick_ % kFlierRestTicks == 0) ++u.stamina;

    // In burning ground with no order taking him through it: out of it first (world_fire.cpp).
    if (u.fireAway && (hasOrder(u) || u.routed)) u.fireAway = false;
    if (u.rallyBack && (hasOrder(u) || u.routed || u.posted)) u.rallyBack = u.tossed = false;
    if (!fireCells_.empty() && leaveFire(u)) {
        u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
        return;
    }
    // Broken, he runs from the foes near him; but an order given him since is obeyed.
    if (u.routed && !u.hasMoveTarget && !u.hasAttackTarget && u.targetUnit == kNoEntity && u.attackGate < 0) {
        flee(u);
        u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
        return;
    }
    // A rider who has just charged home wheels away to re-form (world_combat.cpp); then he comes again.
    if (u.wheel > 0) {
        --u.wheel;
        walk(u, u.pos + u.wheelDir * Fixed::fromInt(10));
        u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
        return;
    }
    // Answering a friend's call (world_help.cpp): the march below is the answer, while it stands.
    if (u.helping != kNoEntity && !answering(u)) {
        u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
        return;
    }

    if (hurlStep(u)) {
        // A giant with a boulder over his head (world_hurl.cpp).
    } else if (const int gate = gateToHack(u); gate >= 0) {
        // At a shut gate on the way in: hack at the timbers.
        hackGate(u, gate);
    } else if (u.engaging && engageStep(u)) {
        // At a foe's squad: the nearest of it, and whoever comes between (world_band.cpp).
    } else if (u.targetUnit != kNoEntity) {
        // Ordered at one soldier: after him, wherever he goes (a scavenger
        // with something in hand throws it at him instead). A flier goes over the walls and the miles as for a move.
        const Unit* quarry = findUnit(u.targetUnit);
        if (flier && quarry != nullptr && quarry->alive() && !quarry->inAir() && takesWing(u, quarry->pos)) {
            u.flight = Unit::Flight::TakingOff;
            u.runway = Fixed::zero();
            updateFlight(u);
            return;
        }
        if (!scavengeOrdered(u)) pursue(u);
    } else if (u.hasMoveTarget) {
        // Marching with initiative: he answers whoever strikes him or
        // crosses his path, on a leash from his route (world_orders.cpp).
        if (marchInitiative(u) || marchShot(u)) {
            u.behind = std::min(u.behind + 1, 10 * static_cast<int32_t>(kTicksPerSecond));
            u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
            return;
        }
        // An engine ordered up to a gate stops at its own throw and batters it from there, out of the archers' reach.
        if (const int gate = engineGateInReach(u, u.moveTarget, kEngineGrab); gate >= 0) {
            batterGate(u, gate);
            return;
        }
        if (flier && takesWing(u, u.moveTarget)) {
            u.flight = Unit::Flight::TakingOff;
            u.runway = Fixed::zero();
            updateFlight(u);
            return;
        }
        // Bound through a breach: he waits outside it for his side to gather, and shoots whatever is in reach meanwhile.
        if (rallyHold(u)) {
            shootNearby(u);
            u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
            return;
        }
        if (Vec3 spot; placeAtGate(u, spot)) {
            walk(u, spot);  // up to the doors beside the others, to hack at them too
            u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
            return;
        }
        const GateHold held = heldAtGate(u);
        if (held == GateHold::Wait) {
            u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);  // (the doors are swinging open for him)
            return;
        }
        if (held == GateHold::Halt) {
            // As near as he can get: the gate is shut to him.
            u.hasMoveTarget = false;
            u.layOrdered = false;
            u.path.clear();
            u.pathIndex = 0;
            u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
            return;
        }
        if (u.path.empty()) u.path.push_back(u.moveTarget);
        chargeOn(u);
        // A squad marches at its slowest member's pace, keeping its formation; and a march that is given quicker
        // than a man's own pace (a hero's Winged Sandals carry his whole stack) takes him with it, half as fast again at most.
        Fixed pace = u.marchSpeed > Fixed::zero() ? min(u.marchSpeed / u.stats.moveSpeed, kMarchQuickest) : Fixed::one();
        if (u.inStep > Fixed::zero()) pace = u.inStep;  // keeping rank with the rest (world_band.cpp, keepRanks)
        // (Stopped to fight or to shoot on the way: he makes it up at his own pace.)
        if (u.behind > 0) --u.behind, pace = max(pace, Fixed::one());
        // (A broad one bound for a place where another stands already is there when he comes up to him.)
        if (followPath(u, pace) || ((u.moveTarget - u.pos).flat().lengthSq() < Fixed::fromInt(36) && u.errand.kind == Unit::Errand::Kind::None && placeTaken(u, u.moveTarget))) {
            u.hasMoveTarget = false;
            u.path.clear();
            // Where an order sent him is ground he keeps (world_tactics.cpp, "posted"). Not an answer's end: he is there to
            // go in as any free man does. Not a garrison's station or ground to occupy: those have their own rules.
            if (u.helping == kNoEntity && !u.stationed && !u.occupying) {
                u.posted = true;
                u.postAt = u.pos;
            }
            u.helping = kNoEntity;
            u.helpSince = 0;
            if (u.arriveFacing != Vec3{}) u.facing = u.arriveFacing;
            if (u.posted) u.postFacing = u.facing;
            // Sent to take up a satchel: here (world_scavenge.cpp).
            if (u.scav.fetching) takeUp(u);
            // Sent to lay a satchel: here, the way he came (world_satchels.cpp).
            if (u.layOrdered) {
                u.layOrdered = false;
                laySatchel(u, u.pos + u.facing);
            }
        }
    } else if (u.hasAttackTarget && !armed(u)) {
        // His store is spent: the order to throw is over (he does not stand at the mark with empty hands).
        u.hasAttackTarget = false;
        u.attackGate = -1;
        u.detonate = false;
    } else if (u.hasAttackTarget && u.detonate) {
        if (detonateStep(u)) {
            u.hasAttackTarget = false;
            u.detonate = false;
        }
    } else if (u.hasAttackTarget) {
        u.facing = flatDirection(u.pos, u.attackTarget, u.facing);
        const Fixed range = (u.attackTarget - u.pos).flat().length();
        if (range > shotRange(u, u.stats.ranged.maxRange, u.attackTarget)) {
            walk(u, u.attackTarget);  // close to range before loosing
        } else if (range >= u.stats.ranged.minRange && readyToLoose(u) && !stillHolding(u)) {
            // (One shot, and friends in the way of it all this while: he lets it be.)
            if (u.single && tick_ - u.orderTick > 10 * kTicksPerSecond) u.hasAttackTarget = u.single = false;
            Vec3 aim = u.attackTarget;
            const bool atWalk = u.attackGate < 0 && aimHigh(u, aim, Fixed::fromRatio(9, 5));  // a man up there
            // Ordered there, and still held for a friend where it would come down, shot by shot (world_friends.cpp).
            if (holdsForFriends(u) && friendsInShot(u, u.pos, aim, atWalk, {}) && holdsShot(u)) heldFire(u, nullptr, true);
            else if (const size_t before = projectiles_.size(); fireAt(u, aim, atWalk) && (u.torch || u.single) && projectiles_.size() > before) {
                if (u.torch) projectiles_.back().fire = projectiles_.back().kindles = true, --u.fireArrows;
                u.hasAttackTarget = u.torch = u.single = false;  // (one, and he is back to his own marks)
            }
        }
    } else if (u.waiting && awaitOrders(u)) {
        // Drawn up and not yet told anything: he stands.
    } else if (u.scav.raiding) {
        // A scavenger let loose runs his own fight (world_scavenge.cpp); else
        // he holds and fights like anyone.
        raid(u);
    } else if (sparks(u.stats) && armed(u) && !u.holdFire && shootSatchel(u)) {
        // Fire on a satchel lying among the enemy, before any one man, and before another is laid.
    } else if (u.satchels > 0 && !u.holdFire && layInPath(u)) {
        // The enemy coming: a satchel in their path, then back from it (world_satchels.cpp).
    } else if (precious(u.stats) && shyAway(u)) {
        // A foe closing on a dwarf or a wizard: behind the foot, not into the melee.
    } else if (tryHeal(u)) {
        // Healing a wounded friend takes priority over fighting.
    } else if (Unit* sortie = escortFoe(u)) {
        // A sortie against the engines he guards: he meets it.
        fight(u, *sortie);
    } else if (u.guard != kNoEntity && guardStep(u)) {
        // On guard: by his ward, between him and what threatens him (world_guard.cpp).
    } else if (kite(u)) {
        // Slower foot closing while he reloads: back a stride, to loose again (world_tactics.cpp).
    } else if (Unit* enemy = u.stats.melee.damage > 0 ? meleeTarget(u, lastFoe) : nullptr;
               enemy != nullptr && !outruns(u, *enemy) && (!(u.hold || keepsRing(u)) || withinHold(u, *enemy) || holdsBy(u, *enemy)) &&
               (!u.posted || withinPost(u, *enemy) || (outFromPost(u, *enemy) && !enemy->fleeing())) &&
               (u.posted || !astray(u, *enemy)) && !shootsInstead(u, *enemy)) {
        // (Not one he cannot catch: shieldTarget, below. A man told to hold strikes only what comes to him.)
        u.support = kNoEntity;
        // (A bowman with a foe on him draws his knife: `support` would have him keep his distance, and he stood there and died.)
        if (missileTroop(u.stats) && withinHold(u, *enemy)) fight(u, *enemy);
        else support(u, *enemy);  // (horse round to the flank of a man busy with a friend; anyone else straight in)
    } else if (u.stepTicks > 0 && stepToClear(u)) {
        // Held for friends in the way a while: a few metres aside or up, to a clear shot (world_friends.cpp).
    } else if (armed(u) && !u.holdFire && shootNearby(u)) {
        // (From high ground the bow carries farther: shotRange; the walls' shooters first: autoTarget.)
    } else if (armed(u) && !u.holdFire && closeToShoot(u)) {
        // Posted, a foe just out of his reach: up to a bowshot of him, never farther than his post's leash (world_tactics.cpp).
    } else if (burnGate(u)) {
        // A thrower of fire: a foe's gate in his reach, alight (world_fire.cpp).
    } else if (creepToWall(u)) {
        // (Closer to the walls' men, to be within the throw.)
    } else if (const int gate = engineGateInReach(u, u.pos, u.stats.ranged.autoRange); gate >= 0) {
        // An engine with no foe in reach throws at a gate of a foe's that is (never walking up to it).
        batterGate(u, gate);
    } else if (comeUpToThrow(u)) {
        // An engine with no order and no gate in its throw: up behind its own line until a foe is in it (world_help.cpp).
    } else if (occupyGround(u)) {
        // Back to the ground he was sent to occupy (world_siege.cpp).
    } else if (escortSpot(u)) {
        // Idle near engines at a gate: the line in front of them (world_siege.cpp).
    } else if (Unit* helped = supportFoe(u)) {
        // No spectators: to the help of a friend fighting near him (world_tactics.cpp).
        support(u, *helped);
    } else if (u.fireAway && returnFromFire(u)) {
        // Back to where fire drove him from, now it is out there (world_fire.cpp).
    } else if (u.rallyBack && returnFromRout(u)) {
        // Turned back from a rout: to his squad's place (world_tactics.cpp).
    } else if (returnToPost(u)) {
        // Back to the ground he was posted on (world_tactics.cpp).
    } else if (rejoin(u)) {
        // Parted from his band with nothing to fight: back to it (world_band.cpp).
    } else if (lordKeepsUp(u)) {
        // A lord with no order keeps within his call of his host's foot (world_tactics.cpp).
    } else if (seekWounded(u)) {
        // A healer: to the wounded (world_help.cpp).
    } else if (Unit* t = shieldTarget(u, enemy)) {
        // Struck at by one he cannot reach, or one he cannot catch at hand:
        // his shield to him, holding his place (world_scavenge.cpp).
        turnToward(u, flatDirection(u.pos, t->pos, u.facing));
    }
    u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
}

bool World::awaitOrders(Unit& u) {
    // Until a foe is on him, or a friend near by is hand to hand with one: then he is as any man with no order. (Looked for
    // twice a second, each man on his own tick.)
    if ((tick_ + u.id) % (kTicksPerSecond / 2) == 0) {
        const Fixed near = Fixed::fromInt(25), help = Fixed::fromInt(50);
        for (const Unit& o : units_) {
            if (!o.alive() || o.id == u.id) continue;
            const bool friendly = o.owner == u.owner;
            if (friendly && !o.engaged) continue;
            const Fixed reach = friendly ? help : near;
            const Vec3 d = o.pos - u.pos;
            if (abs(d.x) > reach || abs(d.y) > reach || d.flat().length() > reach) continue;
            u.waiting = false;
            return false;
        }
    }
    if (u.stats.gait != Gait::Wheeled && armed(u) && !u.holdFire && u.satchels <= 0) shootNearby(u);
    return true;
}

bool World::shootNearby(Unit& u) {
    if (counterBattery(u)) return true;  // (an engine answers a foe's tower engine first: world_works.cpp)
    Unit* target = autoTarget(u);
    if (target == nullptr || (target->pos - u.pos).flat().length() > shotRange(u, autoReach(u), target->pos)) return false;
    // A store of missiles is not spent on a mark not worth one: he watches it, and does what else he can.
    if (u.stats.ranged.ammo > 0 && !worthAShot(u, *target)) return false;
    u.facing = flatDirection(u.pos, target->pos, u.facing);
    if ((target->pos - u.pos).flat().length() >= u.stats.ranged.minRange && readyToLoose(u) && !stillHolding(u)) {
        Fixed spread;
        Vec3 aim = leadMark(u, *target, spread);
        const bool atWalk = aimHigh(u, aim, target->stats.height);
        if (!atWalk) aim = chestOf(u, *target, aim);
        // A friend where it could come down: held 95 times in 100 (another mark, or he waits: world_friends.cpp).
        if (holdsForFriends(u) && friendsInShot(u, u.pos, aim, atWalk, spread, target->id) && holdsShot(u)) heldFire(u, target, false);
        else if (fireAt(u, aim, atWalk, spread)) u.lastMark = target->id;
    }
    return true;
}

bool World::takesWing(const Unit& u, const Vec3& goal) const {
    if (u.stamina * 2 < u.stats.staminaTicks) return false;
    if ((goal - u.pos).flat().length() >= u.stats.minFlight) return true;  // a long way
    if (!config_.region || config_.region->ramparts().empty()) return false;
    const Region& rg = *config_.region;
    const bool goalOnWalk = rg.rampartAt(goal.x, goal.y, groundHeight(goal.x, goal.y)) >= 0;
    const bool onWalk = rg.rampartAt(u.pos.x, u.pos.y, u.pos.z) >= 0;
    // Up onto a wall-walk from below, and down off it (they do not use the ramps: a wall is a hop, not a mile of stairs).
    if (goalOnWalk != onWalk) return true;
    // Over a curtain wall, in or out (a flier does not queue at a gate, or stop at one that is shut to him).
    for (const Vec3& end : {u.pos, goal})
        for (const uint32_t gi : rg.gatesNear(end.x, end.y)) {
            const Rampart& ring = rg.ramparts()[static_cast<size_t>(rg.gates()[gi].ring)];
            if (Gate::inside(ring, u.pos) != Gate::inside(ring, goal)) return true;
        }
    return false;
}

void World::updateFlight(Unit& u) {
    // His goal: the place he was sent to, or the man he is after (stopping a few metres short of him).
    const Unit* quarry = u.hasMoveTarget || u.targetUnit == kNoEntity ? nullptr : findUnit(u.targetUnit);
    if (quarry != nullptr && !quarry->alive()) quarry = nullptr;
    const bool hasGoal = u.hasMoveTarget || quarry != nullptr;
    Vec3 goal = u.hasMoveTarget ? u.moveTarget : u.pos;
    if (quarry != nullptr) {
        const Vec3 to = (quarry->pos - u.pos).flat();
        const Fixed len = to.length();
        const Fixed standoff = min(len, u.stats.melee.reach + u.stats.radius + quarry->stats.radius);
        goal = len > Fixed::zero() ? quarry->pos - to * (standoff / len) : quarry->pos;
    }
    const Vec3 delta = (goal - u.pos).flat();
    const Fixed dist = delta.length();
    if (dist > Fixed::zero()) u.facing = delta / dist;
    const Fixed ground = groundHeight(u.pos.x, u.pos.y);
    switch (u.flight) {
        case Unit::Flight::Grounded:
            break;
        case Unit::Flight::TakingOff: {
            // A ground run, faster than a walk, before the wings can lift.
            const Vec3 before = u.pos;
            walk(u, u.pos + u.facing * Fixed::fromInt(50), kTakeoffRunPace);
            const Fixed ran = (u.pos - before).flat().length();
            u.runway += ran;
            // Up on a wall-walk (or any deck) he needs no runway: he steps off the parapet and the air takes him. And a run
            // that is blocked outright (a wall at his beak, a crowd) lifts him where he stands, rather than leaving him
            // running at it for ever (the flier "stuck" on the walk, running at the merlons).
            const bool onDeck = u.pos.z > (config_.terrain ? config_.terrain->heightAt(u.pos.x, u.pos.y) : Fixed::zero()) + kKickReach * 4;
            u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
            if (u.runway >= u.stats.takeoffRun || onDeck || ran == Fixed::zero()) u.flight = Unit::Flight::Flying;
            break;
        }
        case Unit::Flight::Flying: {
            u.pos += u.facing * min(u.stats.flySpeed * kTickDt, dist);
            const Fixed below = groundHeight(u.pos.x, u.pos.y);
            u.pos.z = min(u.pos.z + kClimbRate * kTickDt, below + u.stats.flyAltitude);
            u.pos.z = max(u.pos.z, below);
            --u.stamina;
            if (u.stamina <= 0 || dist < u.stats.flyAltitude * kLandingGlide || !hasGoal) {
                u.flight = Unit::Flight::Landing;
            }
            break;
        }
        case Unit::Flight::Landing: {
            u.pos += u.facing * min(u.stats.flySpeed / 2 * kTickDt, dist);
            const Fixed below = groundHeight(u.pos.x, u.pos.y);
            u.pos.z = max(u.pos.z - kDescentRate * kTickDt, below);
            if (u.stamina > 0) --u.stamina;
            // Come down over a wall or a tower on the way (a deck, not the ground), he skims it and goes on: he lands on his goal,
            // not on the first battlement he crosses (from which he would only rise again for the ground beyond).
            const auto onDeck = [&](const Vec3& p, Fixed height) {
                return height > (config_.terrain ? config_.terrain->heightAt(p.x, p.y) : Fixed::zero()) + kLandedReach / 6;
            };
            // Nor on a deck that is not his goal's: bound for a wall-walk, he came down on the slope of a ramp built against
            // that wall a few metres short of it, could not walk on from there, rose, and came down on it again, for ever.
            const Fixed goalFloor = groundHeight(goal.x, goal.y);
            const bool skimming = onDeck(u.pos, below) && (!onDeck(goal, goalFloor) || abs(goalFloor - below) > kLandedReach / 6);
            if (u.pos.z <= below && !skimming) {
                u.flight = Unit::Flight::Grounded;
                // Walk the rest of the way (a tired flier may have come down early).
                // Come down on his goal, he steps the last few metres straight (no ramps and gates for a man who has just
                // dropped onto a wall-walk, where the walker's route would lead him round by the stairs).
                if (u.hasMoveTarget) {
                    if ((u.moveTarget - u.pos).flat().length() <= kLandedReach) u.path = {u.moveTarget}, u.pathIndex = 0;
                    else planPath(u, u.moveTarget);
                } else {
                    u.path.clear();  // (after a man, pursue plans afresh)
                    u.pathIndex = 0;
                }
            }
            break;
        }
    }
    (void)ground;
}

void World::separateBodies() {
    // Bodies have size and mass: living soldiers push each other apart (the
    // lighter gives way) and are kept out of scenery. The dead lie where they
    // fell and are walked over; only a blast or a blow moves them (knock).
    unitGrid_.clear();
    for (uint32_t i = 0; i < units_.size(); ++i) {
        const Unit& u = units_[i];
        if (u.alive() && !u.inAir() && !u.errand.aloft() && u.flight == Unit::Flight::Grounded) unitGrid_.insert(i, u.pos.x, u.pos.y);
    }
    unitGrid_.build();
    // The pairs: where each stands and how wide, in the grid's order and in step with the soldiers (a push moves both),
    // so that the many that are near but not touching are told apart by reading one run of numbers, not the soldiers.
    const Fixed maxRadius = Fixed::fromInt(3) + kPersonalSpace;
    const std::vector<uint32_t>& items = unitGrid_.items();
    if (config_.region) {
        stoodAt_.resize(units_.size());
        for (size_t i = 0; i < units_.size(); ++i) stoodAt_[i] = units_[i].pos;
    }
    bodies_.resize(items.size());
    bodyOf_.resize(units_.size());
    for (uint32_t m = 0; m < items.size(); ++m) {
        const Unit& u = units_[items[m]];
        bodies_[m] = {u.pos.x, u.pos.y, u.stats.radius, items[m]};
        bodyOf_[items[m]] = m;
    }
    for (uint32_t i = 0; i < units_.size(); ++i) {
        Unit& a = units_[i];
        if (!a.alive() || a.inAir() || a.perch >= 0 || a.climb > 0 || a.errand.aloft()) continue;  // (a man on a watchtower stands on its platform: world_works.cpp)
        const Fixed radius = a.stats.radius;
        const bool aFiles = filing(a);
        unitGrid_.queryRuns(a.pos.x, a.pos.y, radius + maxRadius, [&](uint32_t first, uint32_t last) {
            for (uint32_t m = first; m < last; ++m) {
                const Body& body = bodies_[m];
                const uint32_t j = body.index;
                const Vec3 d{body.x - a.pos.x, body.y - a.pos.y, Fixed::zero()};
                // Men of one side keep a stride of room between them (they fight as a line or block, never a ball); a foe
                // is kept off by his body alone.
                Unit& b = units_[j];
                const bool friends = b.owner == a.owner;
                // ... but a file closes up: two men bound for the same gate's mouth, ramp's foot or place on the walk (a
                // waypoint that must be reached, followPath) are kept apart by their bodies alone, as all men were before
                // there was room between them. With the room, men who came to such a place together stood round it, each
                // kept out of reach of it by the others for good (of four pikemen sent in through their own gate, one got in).
                const bool file = friends && aFiles && filing(b) && a.path[a.pathIndex] == b.path[b.pathIndex];
                // ... and a man on his way slips between two who stand in their places (into a ring or a square that has closed).
                const bool slips = friends && ((a.hasMoveTarget && b.posted && !b.hasMoveTarget) || (b.hasMoveTarget && a.posted && !a.hasMoveTarget));
                const Fixed reach = radius + body.radius + (friends && !file && !slips ? kPersonalSpace : Fixed::zero());
                const Fixed distSq = d.lengthSq();
                if (j <= i || distSq >= reach * reach) continue;  // each pair once, and only the touching
                Fixed dist = sqrt(distSq);
                Vec3 n = dist > Fixed::zero() ? d / dist : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
                // (Room is made over a few ticks; bodies that overlap are put apart at once.)
                const Fixed bodies = radius + body.radius;
                const Fixed overlap = dist < bodies ? bodies - dist + (reach - bodies) / 2 : (reach - dist) / 2;
                // (Foe against foe, the ranks at a man's back push with him: a deep body drives a thin one back.)
                const Fixed ma = friends ? a.stats.mass : a.stats.mass * (Fixed::one() + Fixed::fromRatio(a.backed, 2));
                const Fixed mb = friends ? b.stats.mass : b.stats.mass * (Fixed::one() + Fixed::fromRatio(b.backed, 2));
                const Fixed total = ma + mb;
                a.pos -= n * (overlap * mb / total);
                b.pos += n * (overlap * ma / total);
                bodies_[m].x = b.pos.x;
                bodies_[m].y = b.pos.y;
            }
        });
    }
    if (!config_.region) return;
    const auto& obstacles = config_.region->obstacles();
    std::vector<uint32_t> nearWalls, nearFloors;
    for (Unit& u : units_) {
        if (!u.present() || u.inAir() || u.errand.aloft() || u.flight != Unit::Flight::Grounded) continue;
        // From standing stone he keeps his drawn breadth, from the rest his radius.
        const Fixed standoff = stoneStandoff(u.stats.radius);
        bool offStone = false;  // pushed off standing stone (or a ruin's base)
        const auto offObstacles = [&](bool stoneOnly) {
            obstacleGrid_.queryNear(u.pos, standoff + obstacleReach_, max(standoff, u.stats.radius), [&](uint32_t k) {
                const Obstacle& o = obstacles[k];
                if (stoneOnly && !o.standingStone()) return;
                if (!sceneryFires_.empty())
                    if (const SceneryFire* burnt = sceneryFire(k); burnt && burnt->state != SceneryFire::State::Burning) return;  // (a tree burnt down is stepped over, as a log is)
                const Fixed keep = o.standingStone() ? standoff : u.stats.radius;
                const bool moved = o.kind == Obstacle::Kind::House ? outOfBox(u.pos, o.pos, o.halfX, o.halfY, keep) : outOfDisc(u.pos, o.pos, o.radius, keep);
                offStone = offStone || (moved && o.standingStone());
            });
        };
        // A ruin's platform stands on its stepped base, solid to the ground:
        // one on the ground keeps his standoff from the base (one on the
        // stair is climbing into it).
        const auto offBases = [&] {
            // (None within reach of him: nothing to do; else every one in turn, for a push can bring him within reach of the next.)
            config_.region->floorBasesNear(u.pos.x - standoff, u.pos.y - standoff, u.pos.x + standoff, u.pos.y + standoff, nearFloors);
            if (nearFloors.empty()) return;
            for (const Floor& f : config_.region->floors()) {
                if (u.pos.z + kMaxStepUp >= f.baseHi.z || config_.region->decks()[f.stair].contains(u.pos.x, u.pos.y)) continue;
                offStone = outOfBox(u.pos, (f.baseLo + f.baseHi) * Fixed::fromRatio(1, 2), (f.baseHi.x - f.baseLo.x) / 2, (f.baseHi.y - f.baseLo.y) / 2, standoff) || offStone;
            }
        };
        offObstacles(false);
        for (const Vec3& post : posts_) outOfDisc(u.pos, post, kPostRadius, u.stats.radius);
        keepOutOfGates(u);
        // Castle walls: out of the slab, unless walking along its top (or
        // under the stone over a gate passage).
        config_.region->wallsNear(u.pos.x - Fixed::fromInt(4), u.pos.y - Fixed::fromInt(4), u.pos.x + Fixed::fromInt(4), u.pos.y + Fixed::fromInt(4), nearWalls);
        for (const uint32_t wi : nearWalls) {
            const WallSeg& wl = config_.region->walls()[wi];
            if (wl.walk > Fixed::zero() ? u.pos.z >= wl.walk - Fixed::fromRatio(1, 2) : u.pos.z > wl.top - kWallClear) continue;
            if (u.pos.z + u.stats.height <= wl.a.z) continue;
            const Fixed reach = wl.halfThick + u.stats.radius;
            if (u.pos.x < min(wl.a.x, wl.b.x) - reach || u.pos.x > max(wl.a.x, wl.b.x) + reach ||
                u.pos.y < min(wl.a.y, wl.b.y) - reach || u.pos.y > max(wl.a.y, wl.b.y) + reach)
                continue;
            Vec3 n;
            Fixed push;
            if (wl.within(u.pos, u.stats.radius, n, push)) u.pos += n * push;
        }
        // Nobody is in a keep: it has no door. Put out of it by the nearest side, whoever was set down there.
        for (const Region::KeepBlock& k : config_.region->keeps()) {
            if (abs(u.pos.x - k.centre.x) > k.half * 2 || abs(u.pos.y - k.centre.y) > k.half * 2 || u.pos.z > k.top - Fixed::one()) continue;
            Vec3 way;
            if (k.depth(u.pos, Fixed::zero(), way) > Fixed::zero()) u.pos += way * k.depth(u.pos, Fixed::one() + u.stats.radius, way);
        }
        offBases();
        // A ruin's stair is solid to the ground too: one shoved in under it is
        // put back out by the nearest side.
        const bool stairHere = !config_.region->floorStairsAt(u.pos.x, u.pos.y).empty();
        for (const Floor& f : config_.region->floors()) {
            if (!stairHere) break;  // (none holds him: and if one does, all are asked in turn, a push can bring another to hold him)
            const Deck& d = config_.region->decks()[f.stair];
            if (!d.contains(u.pos.x, u.pos.y) || u.pos.z + kMaxStepUp >= d.heightAt(u.pos.x, u.pos.y)) continue;
            const Vec3 across{-d.dir.y, d.dir.x, Fixed::zero()}, rel = (u.pos - d.centre).flat();
            const Fixed along = rel.dot(d.dir), side = rel.dot(across);
            if (d.halfSpan - abs(along) < d.halfWidth - abs(side))
                u.pos += d.dir * ((along < Fixed::zero() ? -d.halfSpan - standoff : d.halfSpan + standoff) - along);
            else
                u.pos += across * ((side < Fixed::zero() ? -d.halfWidth - standoff : d.halfWidth + standoff) - side);
        }
        // Pushed off one stone into another's way (rubble by the base, a
        // column by a wall): once more off them all.
        if (offStone) {
            offObstacles(true);
            offBases();
        }
    }
    // Nobody is jostled off the bank into deep water (or off a bridge's side): there he holds his ground.
    for (size_t i = 0; i < units_.size(); ++i) {
        Unit& u = units_[i];
        if (!u.alive() || u.inAir() || u.offHisFeet() || u.flight != Unit::Flight::Grounded || gaitWades(u.stats.gait)) continue;
        if (u.pos.flat() == stoodAt_[i].flat() || groundAt(u.pos.x, u.pos.y) != Ground::DeepWater) continue;
        if (groundAt(stoodAt_[i].x, stoodAt_[i].y) != Ground::DeepWater) u.pos.x = stoodAt_[i].x, u.pos.y = stoodAt_[i].y;
    }
    for (Unit& u : units_) {
        if (u.present()) keepOnWalk(u);  // the thrown too
    }
    for (Unit& u : units_) {
        if (u.present() && !u.inAir() && u.flight == Unit::Flight::Grounded && u.perch < 0 && u.climb == 0 && !u.errand.aloft()) u.pos.z = standingHeight(u.pos.x, u.pos.y, u.pos.z);
    }
}

void World::kickRemains(Unit& u, const Vec3& moveDir) {
    const Fixed reach = u.stats.radius + kKickReach;
    // Collect first: kicking edits the grid being searched.
    std::vector<uint32_t> touched;
    remainGrid_.query(u.pos.x, u.pos.y, reach, [&](uint32_t slot) {
        if (touched.size() >= static_cast<size_t>(kMaxKicksPerTick)) return;
        const Remain& r = remains_[slot];
        // Arrows stay where they fell, stuck or lying (only explosions move
        // them); body parts get nudged along.
        if (r.kind == RemainKind::None || r.kind == RemainKind::Arrow) return;
        if ((r.pos - u.pos).flat().lengthSq() > reach * reach) return;
        touched.push_back(slot);
    });
    for (uint32_t slot : touched) {
        const Remain& r = remains_[slot];
        // A nudge and a short roll, not a launch.
        const Fixed push = u.stats.moveSpeed * (Fixed::fromRatio(1, 4) + rng_.nextUnit() / 4) * min(u.stats.mass, Fixed::fromInt(2));
        const Fixed side = rng_.nextSigned() / 2;
        const Fixed lift = Fixed::fromRatio(3, 10) + rng_.nextUnit() * 3 / 10;
        const Vec3 vel = moveDir * push + Vec3{-moveDir.y * side, moveDir.x * side, lift};
        spawnDebris(r.kind, r.owner, r.pos + up(Fixed::fromRatio(1, 10)), vel, r.source, r.whose);
        clearRemain(slot);
    }
}

Fixed World::obstacleHit(const Vec3& a, const Vec3& b, Fixed limitT, bool masonryOnly, bool* stone, int32_t* what) const {
    if (!config_.region) return -Fixed::one();
    const auto& obstacles = config_.region->obstacles();
    const Vec3 seg = b - a;
    const Vec3 segFlat = seg.flat();
    const Fixed lenSq = segFlat.lengthSq();
    const Vec3 mid = a + seg * Fixed::fromRatio(1, 2);
    Fixed best = limitT;
    bool hit = false;
    obstacleGrid_.query(mid.x, mid.y, sqrt(lenSq) / 2 + obstacleReach_, [&](uint32_t k) {
        const Obstacle& o = obstacles[k];
        if (masonryOnly && o.kind != Obstacle::Kind::House && o.kind != Obstacle::Kind::Tower && o.kind != Obstacle::Kind::Pillar) return;
        Fixed radius = missileRadius(o);
        // A tree alight has no crown to catch a missile, only its trunk; one that has fallen is not in the way (world_fire.cpp).
        if (!sceneryFires_.empty())
            if (const SceneryFire* burnt = sceneryFire(k)) {
                if (burnt->state != SceneryFire::State::Burning) return;
                radius = o.radius;
            }
        Fixed t;
        if (lenSq > Fixed::zero()) t = clamp((o.pos - a).flat().dot(segFlat) / lenSq, Fixed::zero(), Fixed::one());
        if (t >= best) return;
        const Vec3 p = a + seg * t;
        if ((p - o.pos).flat().lengthSq() > radius * radius) return;
        if (p.z < o.pos.z || p.z > o.pos.z + o.height) return;
        best = t;
        hit = true;
        if (stone) *stone = o.kind != Obstacle::Kind::Pine && o.kind != Obstacle::Kind::Oak && o.kind != Obstacle::Kind::Log;
        if (what) *what = static_cast<int32_t>(k);
    });
    // Castle walls: their stone, open at the embrasures (world_walls.cpp).
    const Fixed wall = wallHit(a, b, best);
    if (wall >= Fixed::zero()) {
        best = wall;
        hit = true;
        if (stone) *stone = true;
        if (what) *what = kHitWall;
    }
    const Fixed gate = gateHit(a, b, best);
    if (gate >= Fixed::zero()) {
        best = gate;
        hit = true;
        if (stone) *stone = false;  // oak
        if (what) *what = kHitGate;
    }
    // Timber works (world_works.cpp).
    int32_t work = -1;
    const Fixed timber = workHit(a, b, best, &work);
    if (timber >= Fixed::zero()) {
        if (stone) *stone = false;
        if (what) *what = kHitWork - work;
        return timber;
    }
    return hit ? best : -Fixed::one();
}

void World::clearRemain(uint32_t slot) {
    Remain& r = remains_[slot];
    if (r.kind == RemainKind::None) return;
    remainGrid_.remove(slot, r.pos.x, r.pos.y);
    r.kind = RemainKind::None;
    changedRemains_.push_back(slot);
}

void World::gather(uint32_t whose) {
    if (!whose) return;
    for (uint32_t slot = 0; slot < remains_.size(); ++slot)
        if (remains_[slot].whose == whose) clearRemain(slot);
}

void World::SpatialHash::remove(uint32_t index, Fixed x, Fixed y) {
    Slot* found = find(key(cellOf(x), cellOf(y)));
    if (found == nullptr) return;
    auto& v = found->items;
    auto pos = std::find(v.begin(), v.end(), index);
    if (pos != v.end()) v.erase(pos);
}

void World::updateAirborne(Unit& u) {
    u.vel.z -= config_.gravity * kTickDt;
    u.pos += u.vel * kTickDt;
    // Living fliers catch themselves once they start to fall.
    if (u.alive() && u.stats.flyAltitude > Fixed::zero() && u.vel.z < Fixed::zero()) {
        u.vel = {};
        u.airborne = u.tumbling = false;
        return;
    }
    const Fixed ground = standingHeight(u.pos.x, u.pos.y, u.pos.z);
    if (u.pos.z > ground) return;
    u.pos.z = ground;
    // Down from where he leapt, and on his feet (world_errand.cpp).
    if (u.errand.kind == Unit::Errand::Kind::Leap) {
        u.errand = {};
        if (u.alive()) {
            u.vel = {};
            u.airborne = u.tumbling = false;
            return;
        }
    }
    // A fall from a height hurts (off a watchtower going over, off a wall-walk): by how hard he lands, above a jump's.
    if (u.alive() && u.vel.z < -kFallHurtSpeed) {
        const int32_t hurt = static_cast<int32_t>(((-u.vel.z - kFallHurtSpeed) * kFallHurtPerMps).floorToInt());
        if (hurt > 0) damage(u, hurt, nullptr, {DamageType::Blunt, normalized(u.vel.flat()), u.pos, false, false});
    }
    if (u.vel.z < -Fixed::fromInt(4)) {
        // A hard landing bounces a little.
        u.vel.z = -u.vel.z * kDebrisRestitution;
        u.vel.x *= kGroundFriction;
        u.vel.y *= kGroundFriction;
        return;
    }
    u.vel = {};
    u.airborne = false;
    if (!u.alive()) floatBody(u);  // a body thrown into the water
    if (u.alive()) {
        u.reloadRemaining = std::max(u.reloadRemaining, recoverTicks(u));
        u.meleeCooldown = std::max(u.meleeCooldown, recoverTicks(u));
        if (u.tumbling && u.stats.gait != Gait::Wheeled) {
            u.down = downTicks(u);
            u.engaged = false;
            u.foe = kNoEntity;
        }
    }
    u.tumbling = false;
}

void World::buildBroad() {
    int64_t x0 = kBroadCells, x1 = -1, y0 = kBroadCells, y1 = -1;
    for (const Unit& u : units_) {
        if (!u.alive()) continue;
        const int64_t cx = broadCell(u.pos.x.floorToInt()), cy = broadCell(u.pos.y.floorToInt());
        x0 = std::min(x0, cx);
        x1 = std::max(x1, cx);
        y0 = std::min(y0, cy);
        y1 = std::max(y1, cy);
    }
    broadX0_ = x0 > x1 ? 0 : x0;
    broadY0_ = y0 > y1 ? 0 : y0;
    broadW_ = x0 > x1 ? 0 : x1 - x0 + 1;
    broadH_ = y0 > y1 ? 0 : y1 - y0 + 1;
    const auto slot = [&](const Unit& u) {
        return static_cast<size_t>((broadCell(u.pos.y.floorToInt()) - broadY0_) * broadW_ + broadCell(u.pos.x.floorToInt()) - broadX0_);
    };
    broadStart_.assign(static_cast<size_t>(broadW_ * broadH_) + 1, 0);
    uint32_t count = 0;
    for (const Unit& u : units_)
        if (u.alive()) {
            ++broadStart_[slot(u) + 1];
            ++count;
        }
    for (size_t c = 0; c + 1 < broadStart_.size(); ++c) broadStart_[c + 1] += broadStart_[c];
    broadItems_.resize(count);
    broadSide_.resize(count);
    broadFill_.assign(broadStart_.begin(), broadStart_.end() - 1);
    for (uint32_t i = 0; i < units_.size(); ++i)
        if (units_[i].alive()) {
            const uint32_t k = broadFill_[slot(units_[i])]++;
            broadItems_[k] = i;
            broadSide_[k] = units_[i].owner;
        }
    broadValid_ = true;
}

Unit* World::nearestEnemy(const Unit& u, Fixed range) {
    if (range <= Fixed::zero()) return nullptr;
    // Melee-only units ignore enemies flying above their reach (giants can swat low fliers).
    const bool groundBound = u.stats.ranged.muzzleSpeed == Fixed::zero();
    const Fixed reachUp = u.stats.height + u.stats.melee.reach;
    Unit* best = nullptr;
    Fixed bestDistSq = range * range;
    uint32_t bestIndex = 0;
    // The nearest, and of those as near the lowest id (the soldiers come in any order).
    nearbyNotOf(u.owner, u.pos.x, u.pos.y, range, [&](uint32_t i) {
        Unit& other = units_[i];
        if (!other.alive() || other.owner == u.owner) return;
        const Fixed d = (other.pos - u.pos).flat().lengthSq();
        if (d > bestDistSq) return;  // (too far: no need to look at the height)
        if (concealed(other, u.owner)) return;  // (unseen among the trees: world_formation.cpp)
        // (Above the land itself, or above the soldier: a foe up a hillside is fair game.)
        if (groundBound) {
            const Fixed land = config_.terrain ? config_.terrain->heightAt(other.pos.x, other.pos.y) : Fixed::zero();
            if (other.pos.z - max(u.pos.z, land) > reachUp) return;
        }
        if (best == nullptr || d < bestDistSq || i < bestIndex) {
            best = &other;
            bestDistSq = d;
            bestIndex = i;
        }
    });
    return best;
}

bool World::shieldBlocks(const Unit& target, const Vec3& incomingDir, Fixed chanceScale) {
    if (target.stats.shield.blockChance == Fixed::zero() || !target.alive() || target.airborne || target.offHisFeet()) return false;
    const Vec3 in = incomingDir.flat();
    const Fixed len = in.length();
    if (len == Fixed::zero()) return false;
    // The blow comes from the front if it travels against the way the target faces.
    const Fixed facingDot = -(target.facing.dot(in) / len);
    // Never from behind, however wide the shield's arc.
    if (facingDot < target.stats.shield.arcCos || hitSide(target.facing, in) == HitSide::Rear) return false;
    return rng_.nextUnit() < (target.stats.shield.blockChance + kRankBlockBonus * (target.rank + target.blessings)) * chanceScale;
}

void World::knock(Unit& target, const Vec3& dir, Fixed impulse) {
    const Fixed v = impulse / target.stats.mass;
    if (v <= Fixed::one()) return;
    target.vel += dir * v + up(v * kLiftFraction);
    target.airborne = true;
    if (v < kTumbleSpeed) return;
    target.tumbling = true;
}

void World::knockOutOfFight(Unit& target, const Vec3& dir, Fixed impulse) {
    // (Not a man blown out of a bombardment: he has no fight there to go back to.)
    knock(target, dir, impulse);
    if (target.tumbling && target.alive() && !target.tossed && !target.routed && !target.rallyBack) target.tossed = true, target.brokeAt = target.pos;
}

bool World::tryHeal(Unit& u) {
    const Healing& h = u.stats.healing;
    if (h.amount == 0 || u.healCharges == 0) return false;
    Unit* best = nullptr;
    Fixed bestDistSq = kHealSeekRange * kHealSeekRange;
    uint32_t bestIndex = 0;
    nearby(u.pos.x, u.pos.y, kHealSeekRange, [&](uint32_t i) {
        Unit& other = units_[i];
        if (!other.alive() || other.owner != u.owner || other.id == u.id || other.inAir()) return;
        if (other.hp > other.stats.maxHp - h.amount / 2 && (other.mountHp == 0 || other.mountHp > other.stats.mountHp - h.amount / 2)) return;
        const Fixed d = (other.pos - u.pos).flat().lengthSq();
        if (d < bestDistSq || (best != nullptr && d == bestDistSq && i < bestIndex)) {
            best = &other;
            bestDistSq = d;
            bestIndex = i;
        }
    });
    if (best == nullptr) return false;
    const Vec3 delta = (best->pos - u.pos).flat();
    const Fixed dist = delta.length();
    if (dist > Fixed::zero()) u.facing = delta / dist;
    const Fixed gap = dist - u.stats.radius - best->stats.radius;
    if (gap > h.range) {
        walk(u, u.pos + u.facing * min(gap - h.range, u.stats.moveSpeed));
    } else if (u.healCooldown == 0) {
        best->hp = std::min(best->stats.maxHp, best->hp + h.amount);
        if (best->mountHp > 0) best->mountHp = std::min(best->stats.mountHp, best->mountHp + h.amount);
        --u.healCharges;
        u.healCooldown = h.cooldownTicks;
        impacts_.push_back({ImpactEvent::Kind::Heal, best->pos + up(best->stats.height / 2), u.facing,
                            kNoEntity, best->id, false, {}});
    }
    return true;
}

bool World::damage(Unit& target, int32_t amount, Unit* attacker, const Blow& blow) {
    if (!target.alive()) return false;
    if (attacker != nullptr) noteAttack(target, *attacker);
    if (attacker != nullptr && attacker->stats.dread > 0 && attacker->owner != target.owner) shakeMorale(target, attacker->stats.dread);
    // A raider shot at knows where from, seen or not (world_scavenge.cpp).
    if (target.scav.raiding && blow.missile && attacker != nullptr && attacker->owner != target.owner) target.scav.shotBy = attacker->id;
    // (Plate: an arrow, or a blow, for so much of its harm. Not a blast nor a fire.)
    const int32_t through = blow.blast || blow.type == DamageType::Explosive || blow.type == DamageType::Fire ? 100 : blow.missile ? target.stats.arrowPct : target.stats.blowPct;
    const int32_t dealt = defendedDamage(target, through == 100 ? amount : std::max(1, amount * through / 100));
    if (target.mountHp > 0) {
        // A rider: the blow is his, his mount's or both's; and if it is the end of either, they part.
        const Blow::Takes takes = struckOf(target, attacker, blow);
        if (takes != Blow::Takes::Rider) target.mountHp = std::max(target.mountHp - dealt, 0);
        const bool dies = takes != Blow::Takes::Mount && dealt >= target.hp;
        // (Both blown to pieces are blown to pieces together.)
        const bool torn = dies && target.mountHp == 0 && (blow.blast || dealt - target.hp >= kObliterateOverkill);
        if (torn) target.mountHp = 0;
        else if (dies || target.mountHp == 0) part(target, blow, target.mountHp == 0);
        if (takes == Blow::Takes::Mount) return false;
    }
    const int32_t overkill = dealt - target.hp;
    target.hp = std::max(target.hp - dealt, 0);
    if (target.alive()) return false;
    target.hasMoveTarget = false;
    target.hasAttackTarget = false;
    target.targetUnit = kNoEntity;
    target.engageFoe = kNoEntity;
    deaths_.push_back({target.owner, target.pos});
    if (target.stats.scavenge.sight > Fixed::zero()) dropHeld(target);  // what a scavenger held falls from his hands
    // The satchels a grenadier still carries: fire or a blast sets them all
    // off at once; any other death spills them where he falls (world_satchels.cpp).
    if (target.satchels > 0) packBlast(target, blow.type == DamageType::Explosive || blow.type == DamageType::Fire);
    if (target.stats.type == static_cast<uint8_t>(UnitType::Hero))
        heroDeaths_.push_back({target.id, target.owner, target.pos, attacker != nullptr ? attacker->id : kNoEntity});
    if (attacker != nullptr && attacker->owner != target.owner) creditKill(*attacker);
    resolveDeath(target, blow, overkill, attacker);
    return true;
}

void World::setVeterancy(EntityId id, int32_t rank, int32_t blessings) {
    Unit* u = mutableUnit(id);
    if (!u) return;
    u->rank = std::max<int32_t>(0, rank);
    u->blessings = std::max<int32_t>(0, blessings);
    if (u->stats.type == static_cast<uint8_t>(UnitType::Hero)) {
        const int32_t gain = unitStats(UnitType::Hero).maxHp * kHeroLevelHpPct / 100 * u->rank;
        u->stats.maxHp += gain;
        u->hp += gain;
    }
}

int32_t heroRankKills(int32_t rank) { return rank <= 0 ? 0 : kHeroLevels[std::min(rank, 8) - 1]; }

void World::creditKill(Unit& killer) {
    ++killer.kills;
    if (killer.stats.type == static_cast<uint8_t>(UnitType::Hero)) {
        while (killer.rank < 8 && killer.kills >= kHeroLevels[killer.rank]) {
            ++killer.rank;
            // Tougher with every level, and the new strength shows at once.
            const int32_t gain = unitStats(UnitType::Hero).maxHp * kHeroLevelHpPct / 100;
            killer.stats.maxHp += gain;
            if (killer.alive()) killer.hp += gain;
        }
        return;
    }
    while (killer.rank < 3 && killer.kills >= (config_.fewMen ? kFewRanks : kSoldierRanks)[killer.rank]) ++killer.rank;
}

int32_t World::gracePct(const Unit& u) const {
    // A hero's levels are his strength; blessings (and the artifacts the
    // conquest counts with them) the gods' favour. A soldier's rank is an
    // edge instead (world_edges.cpp), and so is a hero leading him.
    const bool hero = u.stats.type == static_cast<uint8_t>(UnitType::Hero);
    return 100 + (hero ? u.rank * kHeroLevelDamagePct : 0) + u.blessings * kBlessingDamagePct;
}

int32_t World::prowessPct(const Unit& u) const { return gracePct(u) + edgesOf(u).total(); }

bool World::clearFlight(const Vec3& origin, const Vec3& velocity, const Vec3& target, Fixed shortOf) const {
    const Vec3 flat = velocity.flat();
    const Fixed speed = flat.length();
    if (speed <= Fixed::zero()) return true;
    const Fixed reach = max(Fixed::zero(), (target - origin).flat().length() - shortOf);
    const Fixed flight = reach / speed;
    constexpr int kSteps = 16;
    Vec3 prev = origin;
    for (int i = 1; i <= kSteps; ++i) {
        const Fixed t = flight * Fixed::fromRatio(i, kSteps);
        const Vec3 at = origin + velocity * t + up(-config_.gravity * (t * t / 2));
        if (obstacleHit(prev, at, Fixed::one(), true) >= Fixed::zero()) return false;
        prev = at;
    }
    return true;
}

Fixed World::clearingTan(const Vec3& origin, const Vec3& mark, Fixed shortOf, PlayerId friendsOf) const {
    const Vec3 flat = (mark - origin).flat();
    const Fixed dist = flat.length();
    Fixed need = -Fixed::fromInt(1000);
    const Fixed reach = dist - shortOf;
    if (reach <= Fixed::one()) return need;
    const Vec3 dir = flat / dist;
    const Fixed rise = mark.z - origin.z;
    // An arc through the mark at elevation e stands x tan(e) (1 - x/d) + rise (x/d)^2
    // above the bow x along the way: so over `top` there when tan(e) is at least this.
    const auto over = [&](Fixed x, Fixed top) {
        if (x <= Fixed::zero() || x >= reach) return;
        const Fixed f = x / dist;
        need = max(need, (top + kLoftClear - origin.z - rise * f * f) / (x * (Fixed::one() - f)));
    };
    // The ground, about every metre.
    const int steps = static_cast<int>(clamp(dist, Fixed::fromInt(2), Fixed::fromInt(96)).floorToInt());
    for (int i = 1; i < steps; ++i) {
        const Fixed x = dist * Fixed::fromRatio(i, steps);
        const Vec3 p = origin + dir * x;
        over(x, groundHeight(p.x, p.y));
    }
    // The shooter's own men standing in the way (his own rank, the line he shoots over), but not within kFriendNearMark of
    // the mark: a friend fighting the man shot at takes his chance, as a friend stepping into the line does.
    if (friendsOf != 0xFF) {
        constexpr Fixed kFriendNearMark = Fixed::fromInt(4);
        nearby(origin.x + flat.x / 2, origin.y + flat.y / 2, dist / 2 + Fixed::fromInt(2), [&](uint32_t k) {
            const Unit& o = units_[k];
            if (o.owner != friendsOf || !o.alive() || o.inAir()) return;
            const Vec3 rel = (o.pos - origin).flat();
            const Fixed along = rel.dot(dir);
            if (along <= Fixed::zero() || along >= dist - kFriendNearMark) return;
            if (abs(cross(rel, dir)) >= o.stats.radius + kLoftClear) return;
            over(along, o.pos.z + o.stats.height);
        });
    }
    if (!config_.region) return need;
    // Rocks, trees and houses across the way: over their near edge, middle and
    // far edge; but not the wood around the mark, which shelters him.
    const auto& obstacles = config_.region->obstacles();
    const Vec3 mid = origin + flat * Fixed::fromRatio(1, 2);
    obstacleGrid_.query(mid.x, mid.y, dist / 2 + obstacleReach_, [&](uint32_t k) {
        const Obstacle& o = obstacles[k];
        const bool green = o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak || o.kind == Obstacle::Kind::Bush;
        if (green && (o.pos - mark).flat().lengthSq() < kWoodCover * kWoodCover) return;
        if (!sceneryFires_.empty())
            if (const SceneryFire* burnt = sceneryFire(k); burnt && burnt->state != SceneryFire::State::Burning) return;  // (a tree burnt down: nothing to clear)
        const Fixed radius = missileRadius(o);
        const Vec3 rel = (o.pos - origin).flat();
        const Fixed across = abs(cross(rel, dir));
        if (across >= radius) return;
        const Fixed along = rel.dot(dir), half = sqrt(radius * radius - across * across), top = o.pos.z + o.height;
        over(along - half, top);
        over(along, top);
        over(along + half, top);
    });
    // Walls and standing gates the way crosses (not the parapet he shoots through).
    const auto crossing = [&](const Vec3& a, const Vec3& b, Fixed halfThick, Fixed top) {
        const Vec3 ab = (b - a).flat();
        const Fixed turn = cross(dir, ab);
        if (abs(turn) < Fixed::fromRatio(1, 100)) return;  // along the way, not across it
        const Vec3 rel = (a - origin).flat();
        const Fixed x = cross(rel, ab) / turn, s = cross(rel, dir) / turn;
        if (s < Fixed::zero() || s > Fixed::one() || x < kOwnParapet) return;
        over(x - halfThick, top);
        over(x + halfThick, top);
    };
    thread_local std::vector<uint32_t> nearWalls;
    config_.region->wallsNear(min(origin.x, mark.x) - Fixed::one(), min(origin.y, mark.y) - Fixed::one(), max(origin.x, mark.x) + Fixed::one(),
                              max(origin.y, mark.y) + Fixed::one(), nearWalls);
    for (const uint32_t wi : nearWalls) {
        const WallSeg& wl = config_.region->walls()[wi];
        crossing(wl.a, wl.b, wl.halfThick, wl.top);
    }
    const auto& gs = config_.region->gates();
    for (size_t i = 0; i < gs.size() && i < gates_.size(); ++i)
        if (!gates_[i].broken()) crossing(gs[i].a, gs[i].b, gs[i].halfThick, gs[i].top);
    return need;
}

Fixed World::shotSpread(const Unit& u, Fixed range, Fixed widen) const {
    Fixed rankFactor = max(Fixed::one() - kDispersionPerRank * u.rank, kMinDispersionFactor);
    if (u.wavering()) rankFactor = rankFactor * 3 / 2;  // shaken hands shoot wide
    return u.stats.ranged.dispersionAt100m * range / 100 * rankFactor + widen;
}

bool World::friendsInShot(const Unit& u, const Vec3& from, const Vec3& aim, bool atWalk, Fixed widen, EntityId mark) const {
    const RangedWeapon& w = u.stats.ranged;
    const Vec3 origin = from + up(u.stats.height * kMuzzleHeightFraction);
    const Fixed range = (aim - origin).flat().length();
    if (range < Fixed::one() || w.muzzleSpeed <= Fixed::zero()) return false;
    const Fixed spread = shotSpread(u, range, widen);
    // The arc fire() would loose it by (an arrow, at a man, not placed): the flat one; over what is in the way by the high
    // one; lofted over his own men in the way (clearingTan). No arc: no shot, and nothing to judge.
    const LaunchSolution low = solveLowArc(origin, aim, w.muzzleSpeed, config_.gravity);
    if (!low.inRange) return false;
    Vec3 vel = low.velocity;
    const Vec3 over = atWalk ? aim : aim + up(Fixed::one());
    const Fixed shortOf = atWalk ? kClearShortAtWalk : kClearShort;
    if (!clearFlight(origin, solveLowArc(origin, over, w.muzzleSpeed, config_.gravity).velocity, over, shortOf)) {
        if (atWalk) return false;
        const LaunchSolution high = solveHighArc(origin, over, w.muzzleSpeed, config_.gravity);
        if (!high.inRange || !clearFlight(origin, high.velocity, over, shortOf)) return false;
        vel = solveHighArc(origin, aim, w.muzzleSpeed, config_.gravity).velocity;
        if (vel.lengthSq() == Fixed::zero()) vel = high.velocity;
    }
    if (!atWalk) {
        const Fixed need = clearingTan(origin, aim, kClearShort, u.owner);
        if (need > elevationTan(low.velocity)) {
            const LaunchSolution steep = solveHighArc(origin, aim, w.muzzleSpeed, config_.gravity);
            if (steep.inRange && need <= elevationTan(steep.velocity)) vel = solveFixedElevation(origin, aim, need, w.muzzleSpeed, config_.gravity).velocity;
        }
    }
    // The flight, tick by tick (as updateProjectiles flies it, the wind with it), to the ground, four seconds at most.
    thread_local std::vector<Vec3> path;
    path.clear();
    const Vec3 accel = config_.wind + up(-config_.gravity);
    Vec3 p = origin, v = vel;
    path.push_back(p);
    for (int i = 0; i < 4 * kTicksPerSecond; ++i) {
        const Fixed z = p.z;
        p += v * kTickDt + accel * (kTickDt * kTickDt / 2);
        v += accel * kTickDt;
        path.push_back(p);
        if (p.z <= surfaceBelow(p.x, p.y, z)) break;
    }
    const Vec3 dir = (aim - origin).flat() / range;
    const Vec3 end = path.back();
    const Vec3 mid = (origin + end) * Fixed::fromRatio(1, 2);
    const Fixed farthest = (end - origin).flat().length();
    // (The spread at the far end, and a man's girth: no friend farther off the way than that can be reached.)
    const Fixed widest = spread * max(Fixed::one(), farthest / range) + Fixed::fromInt(2);
    bool hit = false;
    nearby(mid.x, mid.y, farthest / 2 + widest, [&](uint32_t k) {
        if (hit) return;
        const Unit& o = units_[k];
        if (o.owner != u.owner || o.id == u.id || o.id == mark || !o.alive() || o.removed) return;
        const Fixed top = o.pos.z + o.stats.height;
        for (size_t i = 1; i < path.size(); ++i) {
            const Vec3 a = path[i - 1], seg = path[i] - a, segFlat = seg.flat();
            const Fixed lenSq = segFlat.lengthSq();
            const Fixed t = lenSq > Fixed::zero() ? clamp((o.pos - a).flat().dot(segFlat) / lenSq, Fixed::zero(), Fixed::one()) : Fixed::zero();
            const Vec3 at = a + seg * t;
            if (at.z < o.pos.z || at.z > top) continue;  // over his head, or not yet down to him
            // The circle about the mark, fanned from the bow: an arrow aimed a metre off at the mark is a metre off there.
            const Fixed along = max(Fixed::zero(), (at - origin).flat().dot(dir));
            const Fixed reach = spread * along / range + o.stats.radius;
            if ((at - o.pos).flat().lengthSq() <= reach * reach) {
                hit = true;
                return;
            }
        }
    });
    return hit;
}

bool World::canLob(const Unit& u, const Vec3& origin, const Vec3& target, Vec3* velocity) const {
    const LaunchSolution high = solveHighArc(origin, target, u.stats.ranged.muzzleSpeed, config_.gravity);
    if (!high.inRange) return false;
    // The first second of the climb, as updateProjectiles will fly it: boughs.
    Vec3 prev = origin;
    for (int i = 1; i <= 8; ++i) {
        const Fixed t = Fixed::fromRatio(i, 8);
        const Vec3 at = origin + high.velocity * t + up(-config_.gravity * (t * t / 2));
        if (obstacleHit(prev, at, Fixed::one(), false) >= Fixed::zero()) return false;
        prev = at;
    }
    if (!clearFlight(origin, high.velocity, target, kClearShort)) return false;
    if (velocity) *velocity = high.velocity;
    return true;
}

bool World::fire(Unit& u, const Vec3& target, bool atWalk, Placed placed, Fixed spread) {
    const RangedWeapon& w = u.stats.ranged;
    if (!armed(u)) return false;
    Vec3 origin = u.pos + up(u.stats.height * kMuzzleHeightFraction);
    // From a wall-walk, out over the wall only through an embrasure.
    if (!walkShot(u, target, origin)) return false;

    // Pick the aim point uniformly inside the dispersion circle around the target.
    const Fixed range = (target - origin).flat().length();
    Fixed radius = shotSpread(u, range, spread);
    // Arrows and fireballs go over what is in the way when the flat shot
    // would strike it; shot blind (the mark itself hidden), they scatter more.
    Vec3 lob;
    bool lobbed = false;
    if (placed == Placed::Lobbed && !atWalk) {
        lobbed = canLob(u, origin, target, &lob);
    }
    if (!lobbed && (w.kind == ProjectileKind::Arrow || w.kind == ProjectileKind::Fireball || w.kind == ProjectileKind::Molotov)) {
        // A defender on a wall-walk is shot at direct, over the parapet, or not at all.
        const Vec3 mark = atWalk ? target : target + up(Fixed::one());
        const Fixed shortOf = atWalk ? kClearShortAtWalk : kClearShort;
        if (!clearFlight(origin, solveLowArc(origin, mark, w.muzzleSpeed, config_.gravity).velocity, mark, shortOf)) {
            if (atWalk) return false;
            const LaunchSolution high = solveHighArc(origin, mark, w.muzzleSpeed, config_.gravity);
            if (!high.inRange || !clearFlight(origin, high.velocity, mark, shortOf)) return false;
            lobbed = true;
            lob = high.velocity;
            if (obstacleHit(origin, mark, Fixed::one(), true) >= Fixed::zero()) radius = radius * kBlindDispersion;
        }
    }
    Fixed dx, dy;
    do {
        dx = rng_.nextSigned();
        dy = rng_.nextSigned();
    } while (dx * dx + dy * dy >= Fixed::one());
    Vec3 aim = target + Vec3{dx * radius, dy * radius, Fixed::zero()};
    if (w.kind == ProjectileKind::Bomb) {
        aim = origin + (aim - origin).flat() * kBombAimFraction;
        aim.z = groundHeight(aim.x, aim.y);
    }

    Projectile p;
    p.id = nextId_++;
    p.shooter = u.id;
    p.owner = u.owner;
    p.kind = w.kind;
    p.pos = origin;
    if (w.kind == ProjectileKind::Stone) {
        p.vel = solveFixedElevation(origin, aim, kStoneElevation, w.muzzleSpeed, config_.gravity).velocity;
    } else if (lobbed) {
        p.vel = solveHighArc(origin, aim, w.muzzleSpeed, config_.gravity).velocity;
        if (p.vel.lengthSq() == Fixed::zero()) p.vel = lob;
    } else {
        p.vel = solveLowArc(origin, aim, w.muzzleSpeed, config_.gravity).velocity;
    }
    // Over the highest thing in the way (a brow, a tree, a house, a wall) at
    // the lowest elevation that clears it, drawn short of full for the range.
    // When no arc the bow reaches clears it, as chosen above: into the wood,
    // or the full lob over masonry; a defender on a wall-walk is shot direct.
    if (!atWalk && (w.kind == ProjectileKind::Arrow || w.kind == ProjectileKind::Fireball || w.kind == ProjectileKind::Molotov)) {
        const LaunchSolution flat = solveLowArc(origin, aim, w.muzzleSpeed, config_.gravity);
        const Fixed need = clearingTan(origin, aim, kClearShort, u.owner);
        if (flat.inRange && need > elevationTan(flat.velocity)) {
            const LaunchSolution steep = solveHighArc(origin, aim, w.muzzleSpeed, config_.gravity);
            if (steep.inRange && need <= elevationTan(steep.velocity))
                p.vel = solveFixedElevation(origin, aim, need, w.muzzleSpeed, config_.gravity).velocity;
        }
    }
    // A missile ordered at a place is thrown with the wind allowed for: where this throw would come down is reckoned as it
    // will fly (updateProjectiles), and the aim moved back by the miss, twice over.
    if (placed != Placed::No && w.kind != ProjectileKind::Stone) {
        const Vec3 drift = config_.wind + up(-config_.gravity);
        Vec3 at = aim;
        for (int pass = 0; pass < 2; ++pass) {
            Vec3 q = origin, v = p.vel;
            for (int i = 0; i < 20 * kTicksPerSecond && !(v.z < Fixed::zero() && q.z <= aim.z); ++i) {
                q += v * kTickDt + drift * (kTickDt * kTickDt / 2);
                v += drift * kTickDt;
            }
            at = at - (q - aim).flat();
            const LaunchSolution again = lobbed ? solveHighArc(origin, at, w.muzzleSpeed, config_.gravity) : solveLowArc(origin, at, w.muzzleSpeed, config_.gravity);
            if (!again.inRange) break;
            p.vel = again.velocity;
        }
    }
    // (From a height over the mark the shot tells more: world_tactics.cpp.)
    p.damage = scaledDamage(w.damage, prowessPct(u), heightShotPct(heightOver(u, origin.z, target)) * loosePct(u) / 100);
    if (config_.fewMen && w.explosive.radius == Fixed::zero()) p.damage = std::max(1, p.damage * kFewArrowPct / 100);
    p.explosive = w.explosive;
    p.fuse = w.explosive.fuseTicks;
    p.cause = w.damageType;
    projectiles_.push_back(p);
    if (w.ammo > 0) --u.ammo;
    u.heldShot = 0;  // (a shot loosed: the next is judged afresh, world_friends.cpp)
    u.heldFor = 0;
    return true;
}

bool World::bounce(Projectile& p, Fixed restitution, Fixed friction) {
    if (p.resting) return true;
    const Vec3 before = p.pos;
    p.pos += p.vel * kTickDt + up(-config_.gravity * (kTickDt * kTickDt / 2));
    p.vel.z -= config_.gravity * kTickDt;
    // Rocks, trees and walls send bouncing things back the way they came.
    if (obstacleHit(before, p.pos, Fixed::one()) >= Fixed::zero()) {
        p.pos.x = before.x;
        p.pos.y = before.y;
        p.vel.x = -p.vel.x * restitution;
        p.vel.y = -p.vel.y * restitution;
    }
    const Fixed ground = surfaceBelow(p.pos.x, p.pos.y, before.z);
    if (p.pos.z > ground) return false;
    p.pos.z = ground;
    if (p.vel.z < Fixed::zero()) p.vel.z = -p.vel.z * restitution;
    p.vel.x *= friction;
    p.vel.y *= friction;
    if (p.vel.lengthSq() < kRestSpeed * kRestSpeed) {
        p.vel = {};
        p.resting = true;
    }
    return p.resting;
}

bool World::tumble(Projectile& p) {
    if (p.resting) return true;
    const Vec3 before = p.pos;
    p.pos += p.vel * kTickDt + up(-config_.gravity * (kTickDt * kTickDt / 2));
    p.vel.z -= config_.gravity * kTickDt;
    if (obstacleHit(before, p.pos, Fixed::one()) >= Fixed::zero()) {
        p.pos.x = before.x;
        p.pos.y = before.y;
        p.vel.x = -p.vel.x * kTumbleRestitution;
        p.vel.y = -p.vel.y * kTumbleRestitution;
    }
    const Fixed ground = surfaceBelow(p.pos.x, p.pos.y, before.z);
    if (p.pos.z > ground) return false;
    p.pos.z = ground;
    bool rolling = false;
    const Vec3 travel = p.vel.flat();
    const auto bleed = [&](Fixed size) {
        if (!p.bleeding || isWater(p.pos.x, p.pos.y)) return;
        impacts_.push_back({ImpactEvent::Kind::Bleed, p.pos, normalized(travel), p.id, kNoEntity, false, size});
    };
    if (p.vel.z < -kStrikeSpeed) {
        // A strike: it hops on, keeping most of its speed; blood where it hit.
        const Fixed speed = -p.vel.z;
        p.vel.z = speed * kTumbleRestitution;
        p.vel.x *= kTumbleKeep;
        p.vel.y *= kTumbleKeep;
        bleed(clamp(speed * Fixed::fromRatio(1, 15), Fixed::fromRatio(1, 6), Fixed::fromRatio(1, 2)));
        p.smear = Fixed::zero();
    } else {
        // Skidding: the ground drags it to a stop, smearing as it goes;
        // on a slope too steep for it to grip, it rolls on down instead.
        p.vel.z = Fixed::zero();
        const Fixed speed = travel.length();
        rolling = p.ageTicks < kRollTicks && rollDownhill(p);
        if (!rolling) {
            const Fixed slower = max(Fixed::zero(), speed - kSkidDecel * kTickDt);
            if (speed > Fixed::zero()) {
                p.vel.x = p.vel.x * slower / speed;
                p.vel.y = p.vel.y * slower / speed;
            }
        }
        p.smear += speed * kTickDt;
        if (p.smear >= kSmearSpacing) {
            bleed(Fixed::fromRatio(1, 10) + min(speed, Fixed::fromInt(6)) / 50);
            p.smear = Fixed::zero();
        }
    }
    if (!rolling && p.vel.lengthSq() < kTumbleRest * kTumbleRest) {
        p.vel = {};
        p.resting = true;
    }
    return p.resting;
}

void World::updateProjectiles() {
    const Vec3 accel = config_.wind + up(-config_.gravity);
    // spawned_ may already hold debris kicked up by walkers this tick.
    pendingExplosions_.clear();
    std::vector<uint8_t> removed(projectiles_.size(), 0);

    for (size_t i = 0; i < projectiles_.size(); ++i) {
        Projectile& p = projectiles_[i];
        ++p.ageTicks;

        if (p.body == Projectile::Body::Keg) {
            // A keg of powder rolls as a stone does (world_traps.cpp), and goes up with its fuse, or where it is stove in.
            if (rollKeg(p) || (p.fuse > 0 && --p.fuse <= 0)) {
                pendingExplosions_.push_back({p.pos + up(Fixed::fromRatio(1, 2)), p.explosive, p.owner, p.kind, p.cause, p.shooter});
                p.fuse = -1;
                removed[i] = 1;
            }
            continue;
        }

        if (p.kind == ProjectileKind::Bomb) {
            const Vec3 prev = p.pos;
            bounce(p, p.explosive.bounce, kBombFriction);
            // Hurled by a scavenger, it bursts where it strikes: a man, or the ground.
            if (p.thrown && (debrisHit(prev, p.pos, p.shooter) != nullptr || p.pos.z <= surfaceBelow(p.pos.x, p.pos.y, p.pos.z))) {
                pendingExplosions_.push_back({p.pos, p.explosive, p.owner, p.kind, p.cause, p.shooter});
                p.fuse = -1;  // going off: no blast sets it off again
                removed[i] = 1;
                continue;
            }
            // Laid, with no fuse burning, it waits for a blast or fire (explode).
            if (p.fuse > 0 && --p.fuse <= 0) {
                pendingExplosions_.push_back({p.pos, p.explosive, p.owner, p.kind, p.cause, p.shooter});
                p.fuse = -1;
                removed[i] = 1;
            }
            continue;
        }

        if (p.kind == ProjectileKind::Debris) {
            // An arrow coming down hard sticks; everything else bounces to rest.
            const Fixed nextZ = p.pos.z + p.vel.z * kTickDt;
            const Fixed below = surfaceBelow(p.pos.x, p.pos.y, p.pos.z);
            if (p.remain == RemainKind::Arrow && p.vel.z < -kStickSpeed && nextZ <= below) {
                placeRemain(RemainKind::Arrow, p.owner, {p.pos.x, p.pos.y, below}, normalized(p.vel));
                removed[i] = 1;
                continue;
            }
            const Vec3 travel = p.vel.flat();
            const Vec3 prev = p.pos;
            const Fixed speedSq = p.vel.lengthSq();
            // Into the water: it does not bounce along the bed, it is the water's (world_drift.cpp).
            const bool done = tumble(p) || p.ageTicks >= kMaxProjectileAgeTicks || plunge(p, prev);
            // A body part flying fast (thrown by a blast, or by a hand) hurts
            // the first man it strikes, a little, once; a kick never does.
            if (!done && (p.remain != RemainKind::Arrow || p.flung) && p.damage == 0 && speedSq >= kDebrisHurtSpeed * kDebrisHurtSpeed) {
                Unit* hit = debrisHit(prev, p.pos, p.thrown ? p.shooter : kNoEntity);
                if (hit != nullptr && p.thrown) {
                    // Thrown by a hand: he remembers who threw it (World::shieldTarget),
                    // and a shield facing the throw catches it as it would an arrow.
                    if (const Unit* thrower = findUnit(p.shooter); thrower != nullptr && thrower->owner != hit->owner) {
                        hit->thrower = thrower->id;
                        hit->thrownTick = tick_;
                    }
                    if (shieldBlocks(*hit, p.vel, Fixed::one())) {
                        impacts_.push_back({ImpactEvent::Kind::Blocked, p.pos, p.vel, p.id, hit->id, false, {}});
                        p.damage = 1;  // spent on the shield
                        p.vel = -p.vel.flat() / Fixed::fromInt(6) + up(Fixed::one());
                        hit = nullptr;
                    }
                }
                if (hit != nullptr) {
                    const Fixed speed = sqrt(speedSq);
                    int32_t amount = std::clamp<int32_t>((speed / 3).floorToInt(), 2, 8);
                    if (p.remain == RemainKind::Torso) amount = amount * 3 / 2;
                    // Timber hurts by its weight: a beam at speed kills, a plank knocks a man down, a splinter cuts.
                    if (isTimber(p.remain)) {
                        const int32_t per = p.remain == RemainKind::Beam ? kBeamHurt : p.remain == RemainKind::Plank ? kPlankHurt : kSplinterHurt;
                        amount = std::max<int32_t>(2, static_cast<int32_t>((speed * per).floorToInt()));
                        if (p.remain != RemainKind::Splinter) knock(*hit, normalized(p.vel.flat()), speed * (p.remain == RemainKind::Beam ? Fixed::fromRatio(3, 5) : Fixed::fromRatio(1, 4)));
                    }
                    Blow blow;
                    blow.type = DamageType::Blunt;
                    blow.dir = normalized(p.vel);
                    blow.at = p.pos;
                    // A blade cuts, and deeper (it is only ever thrown by a hand, or blown off the ground again).
                    if (p.remain == RemainKind::Blade) {
                        blow.type = DamageType::Slash;
                        amount = static_cast<int32_t>(std::clamp<int64_t>((speed * 3 / 4).floorToInt(), 5, 14));
                    }
                    // An arrow a blast has thrown tumbles: it pricks more than it pierces.
                    if (p.remain == RemainKind::Arrow) {
                        blow.type = DamageType::Pierce;
                        amount = static_cast<int32_t>(std::clamp<int64_t>((speed / 2).floorToInt(), 3, 7));
                    }
                    // Thrown by a hand: the thrower's blow (his kill, if it kills).
                    Unit* thrower = p.thrown ? mutableUnit(p.shooter) : nullptr;
                    if (thrower != nullptr && thrower->owner == hit->owner) thrower = nullptr;
                    const PlayerId side = hit->owner;
                    const bool killed = damage(*hit, amount, thrower, blow);
                    if (p.flung) {
                        // (Whose blast threw it has the kill, as he has the blast's own: explode.)
                        if (Unit* hand = killed && p.shooter != kNoEntity ? mutableUnit(p.shooter) : nullptr; hand != nullptr && hand->owner != side) ++hand->kills;
                        impacts_.push_back({ImpactEvent::Kind::Hit, p.pos, p.vel, p.id, hit->id, killed, {}, -1, blow.type});
                    }
                    if (p.thrown) {
                        // A head hurled into a man's face breaks him (those who never break excepted).
                        if (p.remain == RemainKind::Head && hit->alive() && hit->stats.moraleShockPct > 0) {
                            hit->morale = 0;
                            hit->calmTicks = 0;
                        }
                        impacts_.push_back({ImpactEvent::Kind::Hit, p.pos, p.vel, p.id, hit->id, killed, {}, -1, blow.type});
                    }
                    p.damage = amount;  // spent: it strikes no one else
                    p.vel = p.vel / Fixed::fromInt(p.remain == RemainKind::Beam ? 2 : 4);  // and drops (a beam goes on)
                }
            }
            if (done) {
                Vec3 lie = normalized(travel);
                if (lie.lengthSq() == Fixed::zero()) lie = {Fixed::one(), Fixed::zero(), Fixed::zero()};
                // (Splinters past the field's budget of timber are trodden in.)
                if (p.remain != RemainKind::Splinter || timberLying_ < kTimberBudget) placeRemain(p.remain, p.owner, p.pos, lie, p.source, p.whose);
                if (isTimber(p.remain)) ++timberLying_;
                removed[i] = 1;
            }
            continue;
        }

        // A boulder come down goes on over the ground (world_boulder.cpp).
        if (p.kind == ProjectileKind::Stone && p.landed) {
            removed[i] = rollStone(p);
            continue;
        }

        // Arrows, fireballs and stones: ballistic flight, hitting the first thing in their path.
        const Vec3 prev = p.pos;
        // Exact for constant acceleration, so flight paths match the aiming solution.
        // A stone is too heavy for the wind to carry.
        const Vec3 a = p.kind == ProjectileKind::Stone ? up(-config_.gravity) : accel;
        p.pos += p.vel * kTickDt + a * (kTickDt * kTickDt / 2);
        p.vel += a * kTickDt;
        const Vec3 seg = p.pos - prev;

        // Fraction of this tick's path at which the projectile reaches the
        // ground, treating the ground as linear along the path.
        // (Not the wall-walk overhead while it flies through a gate passage.)
        const Fixed abovePrev = prev.z - surfaceBelow(prev.x, prev.y, prev.z);
        const Fixed aboveNow = p.pos.z - surfaceBelow(p.pos.x, p.pos.y, prev.z);
        Fixed groundT = Fixed::one() + Fixed::one();
        if (abovePrev <= Fixed::zero()) {
            groundT = Fixed::zero();
        } else if (aboveNow <= Fixed::zero()) {
            groundT = abovePrev / (abovePrev - aboveNow);
        }

        // Earliest unit whose cylinder the path passes through before the ground.
        Unit* hit = nullptr;
        Fixed hitT = groundT;
        const Vec3 segFlat = seg.flat();
        const Fixed segFlatLenSq = segFlat.lengthSq();
        uint32_t hitIndex = 0;
        nearby(prev.x + seg.x / 2, prev.y + seg.y / 2, sqrt(segFlatLenSq) / 2 + Fixed::fromInt(6), [&](uint32_t k) {
            Unit& u = units_[k];
            if (!u.alive() || u.id == p.shooter) return;
            Fixed t = Fixed::zero();
            if (segFlatLenSq != Fixed::zero()) {
                t = clamp((u.pos - prev).flat().dot(segFlat) / segFlatLenSq, Fixed::zero(), Fixed::one());
            }
            if (t > hitT || (t == hitT && (hit == nullptr || k > hitIndex))) return;  // (the earliest, and of those the lowest id)
            if (t == hitT && hit == nullptr) return;
            const Vec3 closest = prev + seg * t;
            const Fixed r = u.stats.radius;
            if ((closest - u.pos).flat().lengthSq() > r * r) return;
            if (closest.z < u.pos.z || closest.z > u.pos.z + u.stats.height) return;
            hit = &u;
            hitT = t;
            hitIndex = k;
        });

        // Trees, rocks and walls in the way stop it first.
        bool stone = false;
        int32_t what = 0;
        Fixed obstacleT = obstacleHit(prev, p.pos, hitT, false, &stone, &what);
        // A burnt tree lying along the ground (or leaning) stops it too, along its whole trunk (world_fire.cpp): timber.
        if (int32_t trunk = -1; !lying_.empty()) {
            const Fixed trunkT = lyingTrunkHit(prev, p.pos, obstacleT >= Fixed::zero() ? obstacleT : hitT, UINT32_MAX, &trunk);
            if (trunkT >= Fixed::zero()) obstacleT = trunkT, stone = false, what = trunk;
        }
        // What bursts is spent where it strikes; a boulder smashes there and goes on (false: it is gone too).
        const auto burst = [&](const Vec3& at, StoneFall how) {
            pendingExplosions_.push_back({at, p.explosive, p.owner, p.kind, p.cause, p.shooter});
            return p.kind != ProjectileKind::Stone || !landStone(p, at, how, what);
        };
        bool spent = true;
        if (obstacleT >= Fixed::zero()) {
            const Vec3 at = prev + seg * obstacleT;
            if (burstsOnImpact(p.kind)) {
                spent = burst(at, StoneFall::Obstacle);
            } else if (stone) {
                // Off stone it glances back and drops to the foot of it.
                impacts_.push_back({ImpactEvent::Kind::Ground, at, p.vel, p.id, kNoEntity, false, {}});
                spawnDebris(RemainKind::Arrow, p.owner, at - normalized(seg) * Fixed::fromRatio(1, 20), -p.vel.flat() / Fixed::fromInt(kGlanceDivisor));
            } else {
                // Stuck in the wood; not in a tree's leaves, which it goes through to the ground beyond.
                if (const Obstacle* o = what >= 0 ? &config_.region->obstacles()[static_cast<size_t>(what)] : nullptr;
                    o && (o->kind == Obstacle::Kind::Pine || o->kind == Obstacle::Kind::Oak || o->kind == Obstacle::Kind::Bush) && (at - o->pos).flat().length() > o->radius + Fixed::fromRatio(1, 5))
                    groundArrow(p, at);
                else
                    placeRemain(RemainKind::Arrow, p.owner, at, normalized(p.vel));
                impacts_.push_back({ImpactEvent::Kind::Ground, at, p.vel, p.id, kNoEntity, false, {}});
                arrowInWork(p, what);  // (a fire arrow in timber: world_works.cpp)
            }
            removed[i] = spent;
        } else if (hit != nullptr) {
            const Vec3 at = prev + seg * hitT;
            if (!burstsOnImpact(p.kind)) hit->shotTick = tick_ + 1;
            if (burstsOnImpact(p.kind)) {
                spent = burst(at, StoneFall::Man);
            } else if (bool covered = false; p.kind == ProjectileKind::Arrow && !p.thrown && arrowSpared(*hit, covered, arrowRange(p, *hit))) {
                // Stopped by a trunk, stepped aside from in loose order, or past a man going too fast (world_formation.cpp):
                // it sticks in the ground by him.
                if (covered) tell(TacticEvent::Kind::Cover, *hit);
                groundArrow(p, at);
                impacts_.push_back({ImpactEvent::Kind::Ground, at, p.vel, p.id, kNoEntity, false, {}});
            } else if (shieldBlocks(*hit, p.vel, wading(*hit) || hit->running ? Fixed::fromRatio(1, 2) : Fixed::one())) {  // (a man wading or running cannot keep his shield up)
                // Caught: the arrow stays in the shield.
                impacts_.push_back({ImpactEvent::Kind::Blocked, at, p.vel, p.id, hit->id, false, {}});
                stickInShield(*hit, p, at);
            } else if (p.kind == ProjectileKind::Arrow && !p.thrown && !wading(*hit) && wallCatches(*hit, p.vel)) {
                // Caught on locked shields: his own wall's, or the wall in front of him (world_formation.cpp).
                tell(TacticEvent::Kind::Wall, *hit);
                impacts_.push_back({ImpactEvent::Kind::Blocked, at, p.vel, p.id, hit->id, false, {}});
                stickInShield(*hit, p, at);
            } else {
                // Worse in the flank or back, and from a plunging shot from above.
                const HitSide side = hitSide(hit->facing, p.vel);
                const int32_t amount = p.damage * sidePct(side, true) / 100 * plungePct(p.vel) / 100 * wadeShotPct(*hit) / 100 * (hit->running ? kRunShotPct : 100) / 100 * (100 + formStruckPct(*hit, side, true)) / 100;
                if (wading(*hit)) tell(TacticEvent::Kind::Volley, *hit);
                Unit* shooter = mutableUnit(p.shooter);
                if (shooter != nullptr && shooter->alive()) ambush(*shooter, *hit);
                const bool killed = damage(*hit, amount, shooter, {p.cause, p.vel, at, true});
                shakeBySide(*hit, side, true);
                // A fire arrow in an engine's timber sets it alight (world_fire.cpp burns it).
                if (p.fire && hit->alive() && hit->stats.gait == Gait::Wheeled && !douses(hit->pos)) hit->burning = std::max(hit->burning, 10 * kTicksPerSecond);
                impacts_.push_back({ImpactEvent::Kind::Hit, at, p.vel, p.id, hit->id, killed, {}, -1, DamageType::Blunt, p.kind == ProjectileKind::Arrow && !p.thrown});
            }
            if (p.kindles) torchGround({at.x, at.y, groundHeight(at.x, at.y)}, p.owner, p.shooter);  // (it drops at his feet)
            removed[i] = spent;
        } else if (groundT <= Fixed::one()) {
            const Vec3 at = prev + seg * groundT;
            if (burstsOnImpact(p.kind)) {
                spent = burst(at, StoneFall::Ground);
            } else {
                placeRemain(RemainKind::Arrow, p.owner, at, normalized(p.vel));
                impacts_.push_back({ImpactEvent::Kind::Ground, at, p.vel, p.id, kNoEntity, false, {}});
                if (p.fire) jolt(at, Fixed::fromRatio(5, 4), {}, false, p.shooter);  // (a fire arrow in a powder keg)
                if (p.kindles) torchGround(at, p.owner, p.shooter);
            }
            removed[i] = spent;
        } else if (p.ageTicks >= kMaxProjectileAgeTicks) {
            removed[i] = 1;
        }
    }

    // By index: a blast may set off another (a satchel in a man's hands).
    for (size_t k = 0; k < pendingExplosions_.size(); ++k) {
        const PendingExplosion e = pendingExplosions_[k];
        explode(e.at, e.ex, e.owner, e.kind, e.cause, e.by);
    }

    size_t keep = 0;
    for (size_t i = 0; i < projectiles_.size(); ++i) {
        // (A satchel gone up with the heap it lay in, heapBlast, is gone too.)
        const bool spent = removed[i] || (projectiles_[i].kind == ProjectileKind::Bomb && projectiles_[i].fuse < 0);
        if (!spent) projectiles_[keep++] = projectiles_[i];
    }
    projectiles_.resize(keep);
    projectiles_.insert(projectiles_.end(), spawned_.begin(), spawned_.end());
    spawned_.clear();
}

void World::explode(const Vec3& at, const Explosive& burst, PlayerId owner, ProjectileKind kind, DamageType cause, EntityId by) {
    // In water a Molotov goes out and a satchel is dead: no fire, no blast, nothing set off. A fireball there
    // goes up in steam, a third as wide and a third as hard.
    Explosive ex = burst;
    const bool wet = douses(at);
    if (wet && (kind == ProjectileKind::Molotov || kind == ProjectileKind::Bomb)) {
        impacts_.push_back({ImpactEvent::Kind::Doused, at, up(Fixed::one()), kNoEntity, kNoEntity, false, ex.radius, -1, cause});
        return;
    }
    // A Molotov has no blast: burning ground (world_fire.cpp).
    if (kind == ProjectileKind::Molotov) {
        kindle(at, ex, owner, by);
        return;
    }
    const bool steam = wet && kind == ProjectileKind::Fireball;
    if (steam) {
        ex.radius = ex.radius / 3;
        ex.damage = ex.damage / 3;
        ex.impulse = ex.impulse / 3;
    }
    // A stone smashes and scatters, without fire.
    const ImpactEvent::Kind event = kind == ProjectileKind::Stone ? ImpactEvent::Kind::Smash
                                    : steam                       ? ImpactEvent::Kind::Steam
                                                                  : ImpactEvent::Kind::Explosion;
    if (kind == ProjectileKind::Bomb) ex = heapBlast(at, ex);
    impacts_.push_back({event, at, up(Fixed::one()), kNoEntity, kNoEntity, false, ex.radius, -1, cause});
    blastGates(at, ex, kind);
    blastWorks(at, ex, kind);
    if (kind == ProjectileKind::Bomb) blastShock(at, ex);
    if (!traps_.empty()) jolt(at, ex.radius * Fixed::fromRatio(3, 5), {}, true, by);  // (what stands ready beside it goes: world_traps.cpp)
    const auto awayFrom = [&](const Vec3& p) {
        Vec3 d = flatDirection(at, p, {});
        if (d.lengthSq() == Fixed::zero()) {
            const Fixed x = rng_.nextSigned();
            const Fixed y = rng_.nextSigned();
            d = normalized(Vec3{x, y, Fixed::zero()});
        }
        return d;
    };

    // Soldiers, living and dead: hurt, thrown, and torn apart.
    for (Unit& u : units_) {
        if (!u.present()) continue;
        const Vec3 centre = u.pos + up(u.stats.height / 2);
        const Fixed d = (centre - at).length();
        if (d >= ex.radius) continue;
        const Fixed f = Fixed::one() - d / ex.radius;
        const Vec3 dir = awayFrom(u.pos);
        if (u.scav.satchel) setOffHeld(u);  // the satchel in his hands goes off too
        if (u.alive()) {
            const PlayerId side = u.owner;
            const bool killed = damage(u, static_cast<int32_t>((f * ex.damage * (100 + formBlastPct(u)) / 100).floorToInt()), nullptr, {cause, dir, centre, false, true});
            // The kill is the hand's that threw or laid it (the results sheet's row: "Catapults 7"), living or not: counted,
            // and no more (no rank is earned from a blast: an engine's crew of veterans would throw tighter, and the field
            // battle changed with them).
            if (Unit* hand = killed && by != kNoEntity ? mutableUnit(by) : nullptr; hand != nullptr && hand->owner != side) ++hand->kills;
            impacts_.push_back({ImpactEvent::Kind::Hit, centre, dir, kNoEntity, u.id, killed, {}, -1, cause});
            // Blown far past death, he is torn to pieces (world_death.cpp decides).
            // Near enough, whoever powder or a fireball kills it tears apart (a stone breaks him, no more).
            if (killed && u.death.kind == DeathKind::Fell && f >= kTears && !isEngine(u) && kind != ProjectileKind::Stone) {
                u.death.kind = DeathKind::Gibbed;
                if (!deathEvents_.empty() && deathEvents_.back().unit == u.id) deathEvents_.back().kind = DeathKind::Gibbed;
            }
            if (killed && u.death.kind == DeathKind::Gibbed) spawnGibs(u, at, ex.impulse * f, true, by);
        } else if (!u.gibbed && f >= kTears && !isEngine(u) && kind != ProjectileKind::Stone) {
            // The dead who lie near are torn up as the living are.
            u.death.kind = DeathKind::Gibbed;
            u.death.dir = dir;
            u.death.tick = tick_;
            spawnGibs(u, at, ex.impulse * f, true, by);
        }
        knock(u, dir, ex.impulse * f);
    }

    // Remains on the ground are thrown back into the air.
    std::vector<uint32_t> nearby;
    remainGrid_.query(at.x, at.y, ex.radius, [&](uint32_t slot) { nearby.push_back(slot); });
    for (uint32_t i : nearby) {
        Remain& r = remains_[i];
        if (r.kind == RemainKind::None) continue;
        const Fixed d = (r.pos - at).length();
        if (d >= ex.radius) continue;
        const Fixed f = Fixed::one() - d / ex.radius;
        const Fixed v = ex.impulse * f;
        const Fixed jx = rng_.nextSigned() * 2;
        const Fixed jy = rng_.nextSigned() * 2;
        const Fixed jz = rng_.nextUnit() * 2;
        const Vec3 jitter{jx, jy, jz};
        const Vec3 away = awayFrom(r.pos);
        spawnDebris(r.kind, r.owner, r.pos + up(Fixed::fromRatio(1, 10)), away * v + up(v) + jitter, r.source, r.whose);
        spawned_.back().flung = kind != ProjectileKind::Stone;
        spawned_.back().shooter = by;
        clearRemain(i);
    }

    // Satchels nearby (laid, burning or flying) are thrown and set off a
    // moment later, or sooner: chain reactions. (A Molotov's fire does it too: world_fire.cpp.)
    for (Projectile& p : projectiles_) {
        if (p.kind != ProjectileKind::Bomb || p.fuse < 0 || p.thrown) continue;  // (going off already, or flung and to burst where it falls)
        if (p.resting && douses(p.pos)) continue;  // (lying in water: dead)
        const Fixed d = (p.pos - at).length();
        if (d >= ex.radius) continue;
        // (Now and then one is thrown clear instead, and goes off wherever it comes down.)
        if (kind == ProjectileKind::Bomb && p.body != Projectile::Body::Keg && p.resting && rng_.nextBelow(kStrayOneIn) == 0) {
            strew(p, at);
            continue;
        }
        const Fixed v = ex.impulse * (Fixed::one() - d / ex.radius);
        p.vel += awayFrom(p.pos) * v + up(v * kLiftFraction);
        p.resting = false;
        // (A satchel set off by another waits a little longer than one a bottle lit, so a line goes up one after another.)
        const int32_t fuse = (kind == ProjectileKind::Bomb ? 8 : 4) + static_cast<int32_t>(rng_.nextBelow(8));
        p.fuse = p.fuse > 0 ? std::min(p.fuse, fuse) : fuse;
    }
    blastScenery(at, ex, kind, by);
    dig(at, ex, kind);
    // A fireball's flash sets dry grass or woods alight where it bursts: a small pool (world_fire.cpp). On water, steam and no more.
    if (kind == ProjectileKind::Fireball && !steam) flashGround(at, owner, by);
}

void World::spawnGibs(Unit& victim, const Vec3& from, Fixed strength, bool blast, EntityId by) {
    // Torn apart: head, torso, both arms and legs, and gobbets of flesh.
    // Bigger bodies make more gobbets and fly less far.
    victim.gibbed = true;
    std::vector<RemainKind> parts = {RemainKind::Head, RemainKind::Torso, RemainKind::Arm, RemainKind::Arm,
                                     RemainKind::Leg,  RemainKind::Leg};
    // A limb already cut off is not there to fly.
    if (victim.death.severed != RemainKind::None) parts.erase(std::find(parts.begin(), parts.end(), victim.death.severed));
    const int64_t chunks = std::clamp<int64_t>(victim.stats.mass.floorToInt() + 1, 2, 6);
    for (int64_t i = 0; i < chunks; ++i) parts.push_back(RemainKind::Chunk);
    const size_t flesh = parts.size();
    if (blast) {
        // His blade goes too, if nobody has had it off him, and what was in his quiver.
        if (!victim.looted && bearsBlade(static_cast<UnitType>(victim.stats.type))) parts.push_back(RemainKind::Blade);
        if (victim.stats.ranged.kind == ProjectileKind::Arrow && victim.stats.ranged.muzzleSpeed > Fixed::zero()) parts.insert(parts.end(), 3, RemainKind::Arrow);
    }
    strength = strength * sqrt(Fixed::fromInt(2) / (Fixed::one() + min(victim.stats.mass, Fixed::fromInt(15))));
    const Vec3 origin = victim.pos + up(victim.stats.height * 3 / 5);
    const Vec3 away = flatDirection(from, victim.pos, victim.facing);
    const uint32_t whose = partsOf(victim);
    for (size_t i = 0; i < parts.size(); ++i) {
        const RemainKind part = parts[i];
        const RemainKind kind = victim.stats.bleeds || i >= flesh ? part : RemainKind::Bone;
        // One RNG draw per statement: the evaluation order of operands within
        // an expression is unspecified and differs between compilers.
        // Flung long and low, so they strike, hop and skid away from the blast.
        const Fixed outward = Fixed::fromRatio(9, 10) + rng_.nextUnit() * 3 / 5;
        const Fixed lift = Fixed::fromRatio(7, 20) + rng_.nextUnit() * 7 / 20;
        const Fixed sideX = rng_.nextSigned() * 3;
        const Fixed sideY = rng_.nextSigned() * 3;
        const Fixed heft = part == RemainKind::Torso ? Fixed::fromRatio(3, 5) : Fixed::one();  // the trunk flies less far
        const Vec3 vel = away * (strength * outward * heft) + up(strength * lift * heft) + Vec3{sideX, sideY, Fixed::zero()};
        spawnDebris(kind, victim.owner, origin, vel, i < flesh ? static_cast<uint8_t>(victim.stats.type) : kNoSource, i < flesh ? whose : 0);
        spawned_.back().bleeding = victim.stats.bleeds && i < flesh;
        spawned_.back().flung = blast;
        if (blast) spawned_.back().shooter = by;
    }
}

// The first living man a flying body part passes through between two points
// (his upright cylinder, as an arrow finds him), or null.
Unit* World::debrisHit(const Vec3& a, const Vec3& b, EntityId ignore) {
    const Vec3 seg = b - a;
    const Vec3 segFlat = seg.flat();
    const Fixed lenSq = segFlat.lengthSq();
    Unit* hit = nullptr;
    Fixed hitT = Fixed::fromInt(2);
    uint32_t hitIndex = 0;
    nearby(a.x + seg.x / 2, a.y + seg.y / 2, sqrt(lenSq) / 2 + Fixed::fromInt(6), [&](uint32_t k) {
        Unit& u = units_[k];
        if (!u.alive() || u.inAir() || (ignore != kNoEntity && u.id == ignore)) return;
        const Fixed t = lenSq != Fixed::zero() ? clamp((u.pos - a).flat().dot(segFlat) / lenSq, Fixed::zero(), Fixed::one()) : Fixed::zero();
        if (t > hitT || (t == hitT && (hit == nullptr || k > hitIndex))) return;
        const Vec3 closest = a + seg * t;
        if ((closest - u.pos).flat().lengthSq() > u.stats.radius * u.stats.radius) return;
        if (closest.z < u.pos.z || closest.z > u.pos.z + u.stats.height) return;
        hit = &u;
        hitT = t;
        hitIndex = k;
    });
    return hit;
}

void World::spawnDebris(RemainKind kind, PlayerId owner, const Vec3& pos, const Vec3& vel, uint8_t source, uint32_t whose) {
    Projectile p;
    p.id = nextId_++;
    p.owner = owner;
    p.source = source;
    p.whose = whose;
    p.kind = ProjectileKind::Debris;
    p.remain = kind;
    p.pos = pos;
    p.vel = vel;
    spawned_.push_back(p);
}

EntityId World::placeSatchel(PlayerId owner, const Vec3& pos, const Explosive& ex, int32_t fuseTicks) {
    Projectile p;
    p.id = nextId_++;
    p.owner = owner;
    p.kind = ProjectileKind::Bomb;
    p.pos = {pos.x, pos.y, surfaceBelow(pos.x, pos.y, pos.z + Fixed::one())};
    p.resting = true;
    p.explosive = ex;
    p.fuse = fuseTicks;
    p.cause = DamageType::Explosive;
    projectiles_.push_back(p);
    return p.id;
}

// An arrow past whom or what it might have struck at `at`: into the ground beyond, where it was coming down, or a few metres on if
// it flew flat. (Left where it was, it hung in the air.)
void World::groundArrow(const Projectile& p, const Vec3& at) {
    const Vec3 flat = p.vel.flat();
    const Fixed over = at.z - surfaceBelow(at.x, at.y, at.z), speed = flat.length();
    Fixed on = Fixed::fromInt(5);
    if (p.vel.z < Fixed::zero()) on = min(on, max(Fixed::zero(), over) * speed / -p.vel.z);
    Vec3 to = speed > Fixed::zero() ? at + flat * (on / speed) : at;
    if (config_.region) {
        const Fixed edge = Fixed::fromInt(int64_t{config_.region->terrain().cells()}) * config_.region->terrain().cellSize() - Fixed::one();
        to.x = clamp(to.x, Fixed::one(), edge), to.y = clamp(to.y, Fixed::one(), edge);
    }
    to.z = surfaceBelow(to.x, to.y, at.z);
    Vec3 way = p.vel;
    way.z = min(way.z, -speed / 3);
    placeRemain(RemainKind::Arrow, p.owner, to, normalized(way));
}

void World::placeRemain(RemainKind kind, PlayerId owner, const Vec3& pos, const Vec3& dir, uint8_t source, uint32_t whose) {
    // In the water an arrow, a blade or a bone sinks out of sight; a part of a body stays, and floats if there is
    // water enough under it (world_drift.cpp).
    const bool wet = isWater(pos.x, pos.y) && (pos.z <= groundHeight(pos.x, pos.y) + Fixed::fromRatio(1, 2) || pos.z <= config_.region->waterSurfaceAt(pos.x, pos.y));
    if (wet && sinksInWater(kind)) return;
    const uint32_t slot = static_cast<uint32_t>(remainsAdded_ % config_.maxRemains);
    const Remain r{kind, owner, pos, dir, tick_, source, false, whose};
    if (remains_.size() < config_.maxRemains) {
        remains_.push_back(r);
    } else {
        if (remains_[slot].kind != RemainKind::None) remainGrid_.remove(slot, remains_[slot].pos.x, remains_[slot].pos.y);
        remains_[slot] = r;
    }
    remainGrid_.insert(slot, pos.x, pos.y);
    ++remainsAdded_;
    changedRemains_.push_back(slot);
    if (wet) remains_[slot].afloat = floatRemain(slot);
}

uint64_t World::checksum() const {
    StateHasher h;
    h.addU64(tick_);
    h.addU64(nextId_);
    h.addU64(rng_.state());
    h.addU64(rng_.increment());
    for (const uint32_t first : firstCall_)
        if (first != 0) h.addU64(first);  // (only once a side has called for help)
    // Only once a pack has been let loose to raid, so battles without one hash as before.
    if (packs_ > 0) h.addU64(packs_);
    // Only for a match with a field's edge, so battles without one hash as before.
    if (zoneRadius_ > Fixed::zero()) {
        hashVec(h, zoneCentre_);
        h.addI64(zoneRadius_.raw);
        h.addI64(zonePct_);
    }
    // (The men taken out of the world are not in it: they are no part of its state, but the places they left are, once
    // there are any, for they say whose id the next man has. spawns_ is not hashed: see clearFight.)
    for (EntityId free : freeSlots_) h.addU64(free);  // (in the order kept: descending)
    h.addU64(std::count_if(units_.begin(), units_.end(), [](const Unit& u) { return u.present(); }));
    for (const Unit& u : units_) {
        if (!u.present()) continue;
        h.addU64(u.id);
        h.addU64(u.owner);
        hashStats(h, u.stats);
        h.addI64(u.hp);
        h.addI64(u.rank);
        h.addI64(u.kills);
        h.addI64(u.blessings);
        h.addI64(u.stats.maxHp);
        hashVec(h, u.pos);
        hashVec(h, u.facing);
        hashVec(h, u.vel);
        h.addU64(u.airborne);
        if (u.offHisFeet()) {  // (only then, so battles without hash as before)
            h.addU64(u.tumbling);
            h.addI64(u.down);
        }
        h.addU64(u.engaged);
        h.addU64(u.foe);
        h.addI64(u.momentum.raw);
        h.addI64(u.chargeGrade.raw);
        h.addI64(u.morale);
        h.addU64(u.routed);
        if (u.cornered) h.addU64(0xC0A7);  // (only once one stands broken, so battles without any hash as before)
        h.addI64(u.calmTicks);
        // Only once some veteran steadies him, so battles without any hash as before.
        if (u.steady != 0 || u.callCooldown != 0) {
            h.addI64(u.steady);
            h.addI64(u.callCooldown);
        }
        // Only once a man holds, has gone to a friend's help or a lord has called the Rally, so battles without hash as before.
        if (u.hold || u.support != kNoEntity || u.rallyCooldown != 0) {
            h.addU64(u.hold);
            h.addU64(u.support);
            h.addI64(u.rallyCooldown);
        }
        // Only for a man of a squad (formations, calls: world_formation.cpp, world_help.cpp), and the rest only once it has
        // happened, so battles of men in no squad hash as before.
        if (u.squad != 0) {
            h.addU64(u.squad);
            h.addU64(static_cast<uint64_t>(u.formation));
            h.addI64(u.ranked);
            h.addU64(u.called);
            if (u.calledShot) h.addU64(1);
        }
        if (u.disorder != 0) h.addI64(u.disorder);
        if (u.backed != 0 || u.flankShock != 0) {
            h.addI64(u.backed);
            h.addU64(u.flankShock);
        }
        if (u.helping != kNoEntity) {
            h.addU64(u.helping);
            h.addU64(u.helpSince);
        }
        if (u.shotTick != 0 || u.flankTick != 0) {
            h.addU64(u.shotTick);
            h.addU64(u.flankTick);
        }
        if (u.seenBy != 0xFF || u.hidTick != 0) {
            h.addU64(u.seenBy);
            h.addU64(u.hidTick);
        }
        if (u.wheel != 0) {
            h.addI64(u.wheel);
            hashVec(h, u.wheelDir);
        }
        if (u.posted) hashVec(h, u.postAt), hashVec(h, u.postFacing);
        if (u.homing) h.addU64(u.homing);
        if (u.helpFlank) h.addU64(0xF1A);
        h.addU64(u.hasMoveTarget);
        hashVec(h, u.moveTarget);
        h.addI64(u.marchSpeed.raw);
        // Only when ordered, so battles without facing orders hash as before.
        if (u.arriveFacing != Vec3{}) hashVec(h, u.arriveFacing);
        h.addU64(u.gibbed);
        if (u.stats.mountHp > 0) h.addI64(u.mountHp);  // only for riders
        if (u.afoot) h.addU64(0xAF007);
        // Only once someone has died or caught an arrow in his shield, so older battles hash alike.
        if (u.death.kind != DeathKind::None) {
            h.addU64(static_cast<uint64_t>(u.death.kind));
            h.addU64(static_cast<uint64_t>(u.death.cause));
            hashVec(h, u.death.dir);
            h.addI64(u.death.overkill);
            h.addU64(static_cast<uint64_t>(u.death.severed));
            h.addU64(u.death.tick);
            h.addU64(u.death.arrowPinned);
            hashVec(h, u.death.arrowDir);
            h.addI64(u.death.arrowHeight.raw);
        }
        if (u.shieldArrows != 0) h.addI64(u.shieldArrows);
        // Only once a scavenger is about, so battles without one hash as before.
        if (u.looted) h.addU64(u.looted);
        if (u.afloat) h.addU64(0xAF10A7);  // only while the water bears him (world_drift.cpp), likewise
        // Only for those who carry satchels, so battles without them hash as before.
        if (u.stats.satchels.count > 0) {
            h.addI64(u.satchels);
            h.addI64(u.layCooldown);
            h.addU64(u.layOrdered);
        }
        if (u.stats.ranged.ammo > 0) h.addI64(u.ammo);
        if (u.waiting) h.addU64(0xA3A17);
        if (u.hurl != 0 || u.hurlCooldown != 0) {
            h.addI64(u.hurl);
            h.addI64(u.hurlCooldown);
            hashVec(h, u.hurlAt);
        }
        if (u.holdFire || u.detonate || u.torch || u.single) h.addU64((static_cast<uint64_t>(u.single) << 3) | static_cast<uint64_t>(u.holdFire) | (static_cast<uint64_t>(u.detonate) << 1) | (static_cast<uint64_t>(u.torch) << 2));
        if (u.menacedBy != kNoEntity) h.addU64(u.menacedBy);
        if (u.guard != kNoEntity) {
            h.addU64(u.guard);
            h.addU64(u.guardSquad);
        }
        if (u.burning != 0) h.addI64(u.burning);
        if (u.drowning != 0) h.addI64(0xD20 + u.drowning);  // (only once one is in deep water)
        if (u.burnedTick != 0) h.addU64(u.burnedTick);  // (only once fire has burned him)
        if (u.fireAway) {
            h.addU64(0xF12E);
            hashVec(h, u.fireHome);
        }
        if (u.routed || u.rallyBack) {
            h.addU64(u.rallyBack ? 0xBAC2 : 0xBAC1);
            hashVec(h, u.brokeAt);
            if (u.tossed) h.addU64(0x7055);
        }
        // The works and sorties (world_works.cpp, world_sortie.cpp): only once a man has them, so battles without hash as before.
        if (u.stats.fireArrows > 0) h.addI64(u.fireArrows);
        if (u.shelter > 0) h.addI64(u.shelter + 0x5E0000);
        if (u.errand.on()) {
            h.addU64(static_cast<uint64_t>(u.errand.kind) | 0xE00);
            h.addI64(u.errand.wait);
            h.addI64(u.errand.speed.raw);
            h.addU64(u.errand.at);
            for (const Vec3& p : u.errand.way) hashVec(h, p);
        }
        if (u.perch != -1 || u.climb != 0 || u.attackWork != -1) {
            h.addI64(u.perch);
            h.addI64(u.perchSlot);
            h.addI64(u.climb);
            h.addI64(u.attackWork);
        }
        if (u.sortie != Unit::Sortie::None) {
            h.addU64(static_cast<uint64_t>(u.sortie));
            h.addU64(u.sortieMark);
            hashVec(h, u.sortieHome);
            h.addU64(u.sortieTick);
        }
        // Only while a blast thrower is waiting on a friend in his way.
        if (u.aoeHeld != 0) {
            h.addI64(u.aoeHeld);
            h.addU64(u.aoeHeldTick);
        }
        if (u.sparkHeld != 0) {
            h.addI64(u.sparkHeld);
            h.addU64(u.sparkHeldTick);
        }
        if (u.stats.scavenge.sight > Fixed::zero()) hashScavenger(h, u.scav);
        // Only once a scavenger's throw has struck him, so battles without one hash as before.
        if (u.thrower != kNoEntity) {
            h.addU64(u.thrower);
            h.addU64(u.thrownTick);
        }
        if (u.stationed) h.addU64(u.stationed);  // only once a garrison has stationed him, so battles without one hash as before
        if (u.occupying) hashVec(h, u.occupyAt);  // only while he occupies ground, likewise
        h.addU64(u.hasAttackTarget);
        hashVec(h, u.attackTarget);
        h.addI64(u.reloadRemaining);
        if (u.stats.ranged.drawTicks > 0) {  // only for bowmen who draw, so battles without them hash as before
            h.addI64(u.drawn);
            h.addU64(u.drawTick);
        }
        h.addI64(u.meleeCooldown);
        h.addI64(u.healCooldown);
        h.addI64(u.healCharges);
        h.addU64(static_cast<uint64_t>(u.flight));
        h.addI64(u.runway.raw);
        h.addI64(u.stamina);
        h.addI64(u.wind);
        h.addU64((u.running ? 1u : 0u) | (u.hurrying ? 2u : 0u) | (u.onrush ? 4u : 0u));
        h.addU64(u.path.size());
        for (const Vec3& w : u.path) hashVec(h, w);
        h.addU64(u.pathIndex);
        h.addI64(u.attackGate);
        // Orders (world_orders.cpp): only once given, so battles without them hash as before.
        if (u.targetUnit != kNoEntity || u.rally != kNoEntity || u.forceMarch || u.engageFoe != kNoEntity ||
            u.graceTicks != 0 || u.lastAttacker != kNoEntity) {
            h.addU64(u.targetUnit);
            h.addU64(u.targetChosen);
            hashVec(h, u.stride);
            h.addU64(u.rally);
            hashVec(h, u.rallyOffset);
            h.addU64(u.forceMarch);
            h.addU64(u.engageFoe);
            h.addI64(u.graceTicks);
            h.addU64(u.lastAttacker);
            h.addU64(u.attackedTick);
        }
        if (u.band != 0 || u.rejoining || u.engaging || u.settling || u.behind != 0) {
            h.addU64(u.band);
            h.addU64((u.rejoining ? 1u : 0u) | (u.engaging ? 2u : 0u) | (u.settling ? 4u : 0u));
            h.addU64(u.preyOwner);
            h.addU64(u.preySquad);
            h.addU64(u.preyMan);
            h.addI64(u.behind);
            h.addI64(u.inStep.raw);
        }
        if (u.struckBy != kNoEntity) {
            h.addU64(u.struckBy);
            h.addU64(u.struckTick);
        }
        // Friends in the way (world_friends.cpp): only once a bowman has loosed at a man or held a shot.
        if (u.lastMark != kNoEntity || u.heldShot != 0 || u.heldFor != 0 || u.stepTicks != 0) {
            h.addU64(u.lastMark);
            h.addI64(u.heldShot);
            h.addI64(u.heldFor);
            h.addU64(u.heldTick);
            h.addI64(u.stepTicks);
            if (u.stepTicks != 0) hashVec(h, u.clearSpot);
        }
        // Where his leg of the route began, for the leash.
        if (u.hasMoveTarget) hashVec(h, u.routeFrom);
        if (u.hasMoveTarget) hashVec(h, u.stallAt);
        // Only for one who has found himself against a trunk or a rock.
        if (u.trunkSince != 0) {
            h.addU64(u.trunkSince), h.addU64(u.trunkTick), hashVec(h, u.trunkAt);
            for (const Vec3& p : u.skirt) hashVec(h, p);
        }
        // The orders waiting (Command::queue): only while there are any, so battles without a queue hash as before.
        if (!u.queue.empty()) {
            h.addU64(u.queue.size());
            h.addU64(u.orderTick);
            for (const Command& c : u.queue) {
                h.addU64(static_cast<uint64_t>(c.type));
                hashVec(h, c.target);
                h.addI64(c.speed.raw);
                h.addU64(c.march);
                hashVec(h, c.marchFrom);
                hashVec(h, c.marchTo);
                hashVec(h, c.face);
                h.addU64((c.force ? 1u : 0u) | (c.occupy ? 2u : 0u) | (c.run ? 4u : 0u) | (c.engage ? 8u : 0u));
                h.addU64(c.band), h.addI64(c.marchMen);
                h.addU64(c.targetUnit);
                h.addU64(c.rally);
                h.addU64(static_cast<uint64_t>(c.object));
                h.addI64(c.objectIndex);
            }
        }
    }
    hashMounts(h);
    h.addU64(gates_.size());
    // The timber works (world_works.cpp): only once one has been touched or a barricade raised, so battles without hash as before.
    for (size_t i = 0; i < works_.size(); ++i) {
        const WorkState& w = works_[i];
        if (w.hp == w.def.maxHp && w.fire == 0 && w.gate < 0 && w.reload == 0 && (w.def.kind != Work::Kind::Engine || w.ammo == kEngineBolts)) continue;
        h.addU64(i);
        h.addI64(w.hp);
        h.addI64(w.fire);
        h.addU64(w.fellTick);
        h.addI64(w.gate);
        h.addU64(w.barring);
        h.addI64(w.ammo);
        h.addI64(w.reload);
        h.addU64(w.mark);
    }
    if (timberLying_ != 0) h.addU64(timberLying_);
    for (const GateState& g : gates_) {
        h.addI64(g.hp);
        h.addU64(g.holder);
        h.addU64(g.brokenTick);
        h.addU64(static_cast<uint64_t>(g.mode));
        h.addU64(g.since);
        h.addU64(g.openUntil);
        if (g.stungSince != 0) h.addU64(g.stungSince), h.addU64(g.stungTick), h.addU64(g.outTick);
        h.addU64(static_cast<uint64_t>(g.pin) | (g.garrisoned ? 4u : 0u) | (g.garrisoned && !g.recalls ? 8u : 0u));
    }
    // (Only where there has been fire: a world with none hashes as it did before there was any.)
    if (const uint64_t fire = fireSum()) h.addU64(fire);
    if (const uint64_t dug = craterSum()) h.addU64(dug);
    h.addU64(projectiles_.size());
    for (const Projectile& p : projectiles_) {
        h.addU64(p.id);
        h.addU64(p.shooter);
        h.addU64(p.owner);
        h.addU64(static_cast<uint64_t>(p.kind));
        h.addU64(static_cast<uint64_t>(p.remain));
        hashVec(h, p.pos);
        hashVec(h, p.vel);
        h.addI64(p.damage);
        h.addI64(p.ageTicks);
        h.addI64(p.fuse);
        h.addU64(p.resting);
        h.addU64(p.bleeding);
        h.addI64(p.smear.raw);
        h.addU64(static_cast<uint64_t>(p.cause));
        hashExplosive(h, p.explosive);
        if (p.thrown) h.addU64(p.thrown);
        if (p.kindles) h.addU64(0xF1AE);
        if (p.flung) h.addU64(0xF1C6);
        // (Only once a boulder is on the ground, so a world with none hashes as before.)
        if (p.landed) {
            h.addU64(p.landed);
            h.addI64(p.rolled.raw);
        }
        if (p.body != Projectile::Body::Plain) h.addU64(static_cast<uint64_t>(p.body));
    }
    // The set pieces and the whirlwinds, and who is bound for one: only where there are any.
    for (const Trap& t : traps_) {
        h.addU64(static_cast<uint64_t>(t.kind));
        hashVec(h, t.pos);
        hashVec(h, t.dir);
        h.addI64(t.count);
        h.addI64(t.sprung);
        h.addI64(t.loosed);
        h.addU64(t.fallen);
    }
    for (const Whirl& t : whirls_) {
        hashVec(h, t.pos);
        hashVec(h, t.vel);
        h.addI64(t.ticks);
    }
    for (const Unit& u : units_)
        if (u.trap >= 0 || u.keg != kNoEntity) {
            h.addI64(u.trap);
            h.addU64(u.keg);
        }
    // Only once a side is out of a match, so battles without one hash as before.
    if (!brokenSides_.empty()) {
        h.addU64(brokenSides_.size());
        for (PlayerId o : brokenSides_) h.addU64(o);
    }
    h.addU64(remainsAdded_);
    h.addU64(remains_.size());
    for (const Remain& r : remains_) {
        h.addU64(static_cast<uint64_t>(r.kind));
        if (r.kind == RemainKind::None) continue;
        h.addU64(r.owner);
        hashVec(h, r.pos);
        hashVec(h, r.dir);
        h.addU64(r.tick);
        if (r.afloat) h.addU64(0xAF10A7);  // only while the water bears it, so battles with nothing afloat hash as before
    }
    // What the water carries, in the order it took them: only while there is any.
    if (!afloat_.empty()) {
        h.addU64(afloat_.size());
        for (const Floater& f : afloat_) h.addU64((static_cast<uint64_t>(f.unit) << 32) | f.ref);
    }
    return h.value();
}

}  // namespace illyria::sim
