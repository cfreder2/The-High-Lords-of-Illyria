// Battle mechanics of the melee and the missile: facing (flanks and the rear),
// riders' charges, veterans' drill, and height for archers
// (docs/GAME_DESIGN.md, battle).
#include <algorithm>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

constexpr Vec3 up(Fixed z) { return {Fixed::zero(), Fixed::zero(), z}; }

// Where a blow lands: the front is the 120 degree cone the target faces (as
// its shield covers), the rear the 120 degrees behind it, flanks between.
constexpr Fixed kFrontCos = Fixed::fromRatio(1, 2);
// Extra damage by where a blow or missile lands, in percent. A blow in the
// back is a backstab; a missile in the back finds less armour, but less so.
constexpr int32_t kFlankBlowPct = 150, kRearBlowPct = 200;
constexpr int32_t kFlankMissilePct = 130, kRearMissilePct = 160;
// Turning on the spot, degrees a tick at 30 Hz (World::turnDegrees): a man with a sword 9 (270 a second), a horse, an
// elephant or anything as heavy 4 (120 a second). cos and sin of 3 to 12 degrees.
constexpr int32_t kLeastTurn = 3, kMostTurn = 12, kQuickTurn = 9, kSlowTurn = 4;
constexpr Fixed kTurnCos[] = {Fixed::fromRatio(99863, 100000), Fixed::fromRatio(99756, 100000), Fixed::fromRatio(99619, 100000), Fixed::fromRatio(99452, 100000), Fixed::fromRatio(99255, 100000), Fixed::fromRatio(99027, 100000), Fixed::fromRatio(98769, 100000), Fixed::fromRatio(98481, 100000), Fixed::fromRatio(98163, 100000), Fixed::fromRatio(97815, 100000)};
constexpr Fixed kTurnSin[] = {Fixed::fromRatio(5234, 100000), Fixed::fromRatio(6976, 100000), Fixed::fromRatio(8716, 100000), Fixed::fromRatio(10453, 100000), Fixed::fromRatio(12187, 100000), Fixed::fromRatio(13917, 100000), Fixed::fromRatio(15643, 100000), Fixed::fromRatio(17365, 100000), Fixed::fromRatio(19081, 100000), Fixed::fromRatio(20791, 100000)};
constexpr Fixed kLongArm = Fixed::fromInt(2);  // a weapon that reaches this far is a pike
constexpr Fixed kHeavyMass = Fixed::fromInt(4);
// A blow can be struck only within 45 degrees of facing the foe.
constexpr Fixed kStrikeCos = Fixed::fromRatio(7071, 10000);
// Closing in, soldiers step this far inside their reach.
constexpr Fixed kCloseIn = Fixed::fromRatio(1, 10);
// A foe is kept while within this much more than reach (bodies jostle).
constexpr Fixed kFoeSlack = Fixed::fromRatio(1, 2);
// Myth's rule: no man is ringed by a crowd. A foe takes only so many men's blows at once (meleeCap); the rest take another
// foe within kFlankSlack of the nearest, or, with none, stand off this far from his reach and wait for a place.
constexpr Fixed kFlankSlack = Fixed::fromInt(3);
// A man with no order lets a broken, running foe go beyond this of his reach (meleeTarget).
constexpr Fixed kLetGo = Fixed::fromInt(2);
constexpr Fixed kStandOff = Fixed::fromInt(2);
// Closing on a foe, within this of his reach a man heads for a free place on his ring (ringSlot) rather than for his middle; a friend
// within kFlankCrowd of a place counts kCrowdCost metres against it.
constexpr Fixed kSlotRange = Fixed::fromInt(4), kFlankCrowd = Fixed::fromRatio(5, 2), kCrowdCost = Fixed::fromRatio(3, 4);
constexpr Fixed kRingShare = Fixed::fromRatio(3, 1);  // of the ring round a foe, a third is the front
constexpr Fixed kSlotBehind = Fixed::fromRatio(1, 4);  // (cos of about 105 degrees: how far round a foe a man looks for his place)
// Closed ranks (coveredFrom): a man formed in them is covered against anyone who comes at him from the side a formed
// squad-mate stands on: a mate within kShoulderGap of his body, the way to him within about 110 degrees of the way the
// attacker comes (kCoverCos). The place face to face with him (within about 25 degrees of his facing) is always open, and
// so is his back.
constexpr Fixed kShoulderGap = Fixed::fromRatio(17, 10), kCoverCos = Fixed::fromRatio(-34, 100), kFrontPlaceCos = Fixed::fromRatio(9, 10);
// Melee blows are blocked less often than arrows: the attacker can work round the shield.
constexpr Fixed kMeleeBlockScale = Fixed::fromRatio(7, 10);
// The time between a man's blows varies by one part in this many either way (landBlow).
constexpr int32_t kBlowSwayShare = 8;
// Charges. Momentum builds toward the rider's speed by this share a tick
// (most of the way in about a second at the gallop) and is lost below a walk.
constexpr Fixed kMomentumGain = Fixed::fromRatio(1, 16);
constexpr Fixed kMomentumStop = Fixed::one();
constexpr Fixed kMomentumShed = Fixed::fromInt(8);  // m/s lost per second when slowing
// A man on foot breaks into a run this near his foe, if there is room for a run at all (Unit::closing).
// (12 m and six light foot beat six bowmen 116 times in 300, where they won 23 with no run at all; at 10 m, 31.)
constexpr Fixed kRushFrom = Fixed::fromInt(10), kRushLeast = Fixed::fromInt(3);
// A charge needs this much momentum, and at least this share of its own speed.
constexpr Fixed kChargeMinSpeed = Fixed::fromRatio(5, 2);
constexpr Fixed kChargeSpeedShare = Fixed::fromRatio(3, 5);
// Impact damage per m/s of momentum per unit of mass (heavy cavalry at the
// gallop on the flat: 5.5 x 4 x 1.2 = 26 on top of its blow), and the throw.
constexpr Fixed kChargeDamage = Fixed::fromRatio(6, 5);
constexpr Fixed kChargeKnock = Fixed::fromRatio(1, 3);
// ... never faster than this (m/s): off his feet and down three or four metres away (at 12, until 2027-01-01, a light
// footman flew 22). A giant's club throws farther.
constexpr Fixed kChargeThrowMost = Fixed::fromInt(5);
// (What a charge does to the nerve of the man ridden down, by where it lands: chargeShock, world_tactics.cpp.)
// Braced pikes: their blow on the horse that runs onto them, in percent, and what it does to the rider's nerve.
constexpr int32_t kBracedPct = 150, kBracedShock = 250;
// A pike against horse and rider, of a hundred thrusts: so many go by, so many find the horse, and the rest the rider. One
// braced for a charge meets them as they come, and goes by oftener; of its hits this share only score (two fifths of the harm: as a
// rule he keeps his saddle). Veterans and the elite miss less.
constexpr uint32_t kPikeMissPct = 20, kBracedMissPct = 25, kVeteranMissLess = 10, kPikeHorsePct = 45, kBracedGrazePct = 40;
constexpr int32_t kGrazeShare = 40;
// Any other foot standing formed (bracedFoot) and met head on: this share of the impact lands, and of the pike's shock on the rider.
constexpr int32_t kBracedFootImpactPct = 25;
// A lord on foot is not ridden down: this share of a charge lands on him, and it does not throw him off his feet.
constexpr int32_t kHeroChargePct = 75;
// ... and the rider whose charge broke on them is out of order this long (kChargeDisorder after any other charge).
constexpr int32_t kStuckDisorder = 8 * kTicksPerSecond;
// The front of closed ranks, to a charge: the way the man's squad-mates within this of him face together.
constexpr Fixed kLineReach = Fixed::fromInt(6);
// A blow from this much above (hundredths of grade: 0.06, about 1 in 16) is told as the high ground's.
constexpr int32_t kHighToldGrade = 6;
// A man wading, struck by a man on dry ground: what each such blow does to his nerve.
constexpr int32_t kFordShock = 40;
// Striking up a slope steeper than kHighToldGrade he is slower to strike again, by this share (the climb tires him).
constexpr int32_t kUphillSlowPct = 25;
// A rider who has charged home is out of order this long, and wheels away this long to come again (not one told to hold).
constexpr int32_t kChargeDisorder = 3 * kTicksPerSecond, kWheelTicks = 5 * kTicksPerSecond / 2;
// A charge down a slope is told when the slope added this much (percent).
constexpr int32_t kDownhillTold = 20;
// The run in: each unit of grade downhill adds 200% (a 1 in 3 slope: x1.67, at
// most x2); uphill takes 250% a unit (a 1 in 3 slope: x0.17, at least x0.25).
constexpr int32_t kChargeDownhillPctPerGrade = 200, kChargeDownhillPctMax = 100;
constexpr int32_t kChargeUphillPctPerGrade = 250, kChargeUphillPctMin = -75;
// Veterans, per step of veterancy (a soldier's rank, a hero's level in thirds,
// each blessing): back on their feet 15% sooner. Each blessing (the gods'
// favour, and the artifacts the conquest counts with them; not a rank, whose
// worth in a fight is a small edge: world_edges.cpp): blows and reloads 7%
// quicker and 6% less damage taken. At most five steps.
// (kFew*: a battle of few men, WorldConfig::fewMen. Each rank's blows and reloads so much quicker, and what a blow in a
// melee does, but for the blows of what throws men about: giants and their like.)
constexpr int32_t kFewRankQuickPct = 9, kFewBlowPct = 50;
constexpr Fixed kFewGiantKnock = Fixed::fromInt(6);
constexpr int32_t kVetQuickPct = 7, kVetRecoverPct = 15, kVetDefencePct = 6, kVetMaxSteps = 5;
// Ticks a thrown soldier needs to get back up (a recruit).
constexpr int32_t kRecoverTicks = kTicksPerSecond * 2 / 3;
// ... and how long one thrown hard lies winded before he starts to (a recruit).
constexpr int32_t kWindedTicks = kTicksPerSecond;
// Missiles reach a metre farther for each metre the shooter stands above the
// target (up to half again), and fall short by as much shooting up (a quarter at most).
constexpr Fixed kHeightRangePerMetre = Fixed::one();
// A plunging arrow: +1% damage per 0.01 of the sine of its fall beyond 0.25
// (about 15 degrees, a long flat shot), at most +25%.
constexpr Fixed kPlungeSine = Fixed::fromRatio(1, 4);
constexpr int32_t kPlungePctMax = 25;

// A moving mark: the shooter leads a man by his pace times the missile's flight, misjudging it (kLeadLowPct to
// kLeadHighPct of the true lead, evenly), and aims within a circle wider by kMovingSpreadPct of the way the man goes
// while it flies; never more than kMaxLead ahead. A stone flies its steep arc, a third longer than a bowshot's time.
constexpr int32_t kLeadLowPct = 60, kLeadHighPct = 110, kMovingSpreadPct = 30;
constexpr Fixed kMaxLead = Fixed::fromInt(15);
constexpr Fixed kWalkPace = Fixed::fromRatio(5, 2);  // (m/s: foot at a march; above it a mark is a runner or a rider)

int32_t floorPct(Fixed v) { return static_cast<int32_t>(v.floorToInt()); }

}  // namespace

HitSide hitSide(const Vec3& targetFacing, const Vec3& travel) {
    const Vec3 t = travel.flat();
    const Fixed len = t.length();
    if (len == Fixed::zero()) return HitSide::Front;
    // Against the way the target faces is the front.
    const Fixed d = -(targetFacing.dot(t) / len);
    return d >= kFrontCos ? HitSide::Front : d <= -kFrontCos ? HitSide::Rear : HitSide::Flank;
}

int32_t veteranGrade(const Unit& u) {
    if (u.stats.type == static_cast<uint8_t>(UnitType::Hero)) return std::min(3, (u.rank + 2) / 3);
    return std::clamp(u.rank, 0, 3);
}

int32_t World::veteranSteps(const Unit& u) const { return std::min(kVetMaxSteps, veteranGrade(u) + u.blessings); }

int32_t World::attackTicks(const Unit& u, int32_t baseTicks) const {
    // A wavering soldier hangs back: a quarter slower.
    const int32_t ticks = u.wavering() ? baseTicks * 5 / 4 : baseTicks;
    const int32_t seasoned = config_.fewMen ? kFewRankQuickPct * veteranGrade(u) : 0;
    return std::max(1, ticks * (100 - kVetQuickPct * std::min(kVetMaxSteps, u.blessings) - seasoned) / 100);
}

bool World::readyToLoose(Unit& u) {
    if (const int32_t draw = u.stats.ranged.drawTicks; draw > 0) {
        // Drawn on if he held this mark last tick, else drawn afresh: after a
        // march, a melee or a lull his reload may be long done, but not his draw.
        u.drawn = u.drawTick + 1 == tick_ ? std::min(u.drawn + 1, draw) : 1;
        u.drawTick = tick_;
        if (u.drawn < draw) return false;
    }
    return u.reloadRemaining == 0;
}

int32_t World::downTicks(const Unit& u) const { return Unit::kRiseTicks + kWindedTicks * (100 - kVetRecoverPct * veteranSteps(u)) / 100; }

int32_t World::recoverTicks(const Unit& u) const { return kRecoverTicks * (100 - kVetRecoverPct * veteranSteps(u)) / 100; }

int32_t World::defendedDamage(const Unit& u, int32_t amount) const {
    if (amount <= 0) return amount;
    return std::max(1, amount * (100 - kVetDefencePct * std::min(kVetMaxSteps, u.blessings)) / 100);
}

int32_t World::sidePct(HitSide side, bool missile) {
    switch (side) {
        case HitSide::Front: return 100;
        case HitSide::Flank: return missile ? kFlankMissilePct : kFlankBlowPct;
        case HitSide::Rear: return missile ? kRearMissilePct : kRearBlowPct;
    }
    return 100;
}

Vec3 World::leadMark(const Unit& u, const Unit& t, Fixed& spread) {
    spread = Fixed::zero();
    if ((t.stride * Fixed::fromInt(kTicksPerSecond)).length() == Fixed::zero() || u.stats.ranged.muzzleSpeed <= Fixed::zero()) return t.pos;
    const int32_t judged = kLeadLowPct + static_cast<int32_t>(rng_.nextBelow(static_cast<uint32_t>(kLeadHighPct - kLeadLowPct + 1)));
    return leadMark(u, t, spread, judged);
}

Vec3 World::leadMark(const Unit& u, const Unit& t, Fixed& spread, int32_t judged) const {
    spread = Fixed::zero();
    const Vec3 vel = t.stride * Fixed::fromInt(kTicksPerSecond);
    const Fixed speed = vel.length(), muzzle = u.stats.ranged.muzzleSpeed;
    if (speed == Fixed::zero() || muzzle <= Fixed::zero()) return t.pos;
    const Fixed dist = (t.pos - u.pos).flat().length();
    const Fixed flight = dist / muzzle * (u.stats.ranged.kind == ProjectileKind::Stone ? Fixed::fromRatio(5, 3) : Fixed::fromRatio(11, 10));
    Vec3 lead = vel * (flight * judged / 100);
    if (lead.length() > kMaxLead) lead = lead / lead.length() * kMaxLead;
    // (A man at a walk: only what he moves across the line of the shot widens the circle. Coming straight on, or going
    // straight away, he is as easy as a man standing; misjudging his pace puts the arrow in him a moment sooner or later. A
    // runner or a horse is hard to judge whichever way he goes.)
    const Vec3 line = (t.pos - u.pos).flat();
    const Fixed across = dist > Fixed::zero() && speed <= kWalkPace ? abs(vel.x * line.y - vel.y * line.x) / dist : speed;
    spread = across * flight * kMovingSpreadPct / 100;
    return t.pos + lead;
}

Vec3 World::chestOf(const Unit& u, const Unit& t, const Vec3& at) {
    return u.stats.ranged.kind == ProjectileKind::Arrow ? at + up(t.stats.height * 3 / 5) : at;
}

Fixed World::shotRange(const Unit& u, Fixed base, const Vec3& target) const {
    const Fixed above = heightOver(u, u.pos.z, target);
    return base + clamp(above * kHeightRangePerMetre, -base / 4, base / 2);
}

int32_t World::plungePct(const Vec3& vel) {
    const Fixed speed = vel.length();
    if (speed == Fixed::zero()) return 100;
    const Fixed sine = -vel.z / speed;
    return 100 + std::clamp(floorPct((sine - kPlungeSine) * 100), 0, kPlungePctMax);
}

int32_t World::turnDegrees(const Unit& u) const {
    // Horse, an elephant or anything as heavy: all alike.
    if (u.stats.mounted || u.stats.mass >= kHeavyMass) return kSlowTurn;
    int32_t deg = kQuickTurn;
    switch (static_cast<UnitType>(u.stats.type)) {
        case UnitType::Hero: deg = 11; break;
        case UnitType::Berserker: deg = 10; break;
        case UnitType::Dwarves: case UnitType::DwarfGrenadier: case UnitType::Journeyman: deg = 7; break;
        case UnitType::HeavyInfantry: case UnitType::Undead: deg = 7; break;  // (mail and a great shield; old bones)
        case UnitType::Wight: deg = 5; break;
        default: break;
    }
    // (A long pike comes round no faster than a closed rank does, in the ranks or out of them.)
    if (u.stats.melee.reach >= kLongArm || turnsSlowly(u)) deg = kSlowTurn;
    // Veterans and the elite are quicker to it; and no two men are alike: a squad struck from behind does not turn as one.
    if (veteranGrade(u) >= 2) ++deg;
    // (In closed ranks none is slower than the rank: it wheels together.)
    const int32_t own = static_cast<int32_t>((u.id * 2654435761u >> 16) % 3) - 1;
    deg += turnsSlowly(u) ? std::max(0, own) : own;
    if (u.stats.nimble) deg *= 2;
    return std::clamp(deg, kLeastTurn, kMostTurn);
}

bool World::turnToward(Unit& u, const Vec3& dir) const {
    const int32_t deg = turnDegrees(u);
    const Fixed c = kTurnCos[deg - kLeastTurn], s = kTurnSin[deg - kLeastTurn];
    if (u.facing.dot(dir) >= c) {
        u.facing = dir;
        return true;
    }
    // Rotate a step the shorter way round (left when straight behind).
    const Fixed cross = u.facing.x * dir.y - u.facing.y * dir.x;
    const Fixed sn = cross >= Fixed::zero() ? s : -s;
    const Vec3 f = u.facing;
    Vec3 turned{f.x * c - f.y * sn, f.y * c + f.x * sn, Fixed::zero()};
    const Fixed len = turned.length();
    if (len > Fixed::zero()) turned = turned / len;
    u.facing = turned;
    return u.facing.dot(dir) >= kStrikeCos;
}

HitSide World::sideStruck(Unit& target, const Vec3& dir, EntityId by, bool& busy, bool& behind, bool charge) {
    HitSide side = hitSide(target.facing, dir);
    const bool closed = charge && formed(target) && formationRule(target.formation).tight;
    if (side != HitSide::Front && allRound(target)) {
        // A square has no flank.
        side = HitSide::Front;
        tell(TacticEvent::Kind::Square, target);
    } else if (side != HitSide::Front && closed) {
        // A charge into closed ranks from anywhere ahead of the line meets its front: the men at his shoulder cover him. The
        // line's front is the way its men face together (his squad-mates in his ranks, he among them): one man turned to
        // strike at a rider who got past is not the line turned about.
        Vec3 front = target.facing;
        nearby(target.pos.x, target.pos.y, kLineReach, [&](uint32_t i) {
            const Unit& o = units_[i];
            if (o.id == target.id || o.owner != target.owner || o.squad != target.squad || !o.alive() || o.routed || !formed(o)) return;
            if ((o.pos - target.pos).flat().lengthSq() < kLineReach * kLineReach) front += o.facing;
        });
        if (front.dot(dir) < Fixed::zero()) side = HitSide::Front;
    }
    behind = side == HitSide::Rear;  // truly at his back
    // Busy with someone else, he is off guard: a flank is as open as his back (a rider's charge excepted into closed ranks).
    busy = target.foe != kNoEntity && target.foe != by;
    if (side == HitSide::Flank && busy && !closed) side = HitSide::Rear;
    return side;
}

int32_t World::meleeCap(const Unit& u, const Unit& foe) const {
    // The men that stand shoulder to shoulder across a third of the ring at which `u` strikes `foe`: three on a man, a few more
    // on a giant, never fewer than two (a pike's long reach rings a wider circle but a rank still strikes past its friends).
    const Fixed ring = foe.stats.radius + u.stats.radius + u.stats.melee.reach;
    Fixed abreast = ring * kPi / (kRingShare * u.stats.radius);
    // A long weapon (a pike) is struck past the friend in front: the rank behind adds nothing, so fewer stand in the front.
    if (u.stats.melee.reach > Fixed::one()) abreast = abreast / u.stats.melee.reach;
    const int64_t slots = abreast.floorToInt();
    return static_cast<int32_t>(std::clamp<int64_t>(slots, 2, 6));
}

bool World::meleeFull(const Unit& u, const Unit& foe) const {
    // Men of the other side now striking him (each man's `foe` is his latest: this tick's for those already moved).
    const int32_t cap = meleeCap(u, foe);
    int32_t on = 0;
    const Fixed look = foe.stats.radius + u.stats.melee.reach + u.stats.radius + kFoeSlack + Fixed::fromInt(1);
    bool full = false;
    nearby(foe.pos.x, foe.pos.y, look, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (full || o.id == u.id || o.owner == foe.owner || !o.alive() || o.foe != foe.id) return;
        full = ++on >= cap;
    });
    return full;
}

int32_t World::coverMates(const Unit& foe, Vec3 mates[kCoverMates]) const {
    if (!formed(foe) || !formationRule(foe.formation).tight) return 0;
    int32_t n = 0;
    const Fixed reach = foe.stats.radius * 2 + kShoulderGap;
    nearby(foe.pos.x, foe.pos.y, reach, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (n >= kCoverMates || o.id == foe.id || o.owner != foe.owner || o.squad != foe.squad || !formed(o)) return;
        const Vec3 rel = (o.pos - foe.pos).flat();
        const Fixed len = rel.length();
        if (len == Fixed::zero() || len > reach) return;
        mates[n++] = rel / len;
    });
    return n;
}

bool World::coveredBy(const Unit& foe, const Vec3& from, const Vec3* mates, int32_t n) {
    const Fixed ahead = from.dot(foe.facing);
    if (ahead >= kFrontPlaceCos || ahead < -kSlotBehind) return false;  // face to face with him, or round at his back
    for (int32_t k = 0; k < n; ++k)
        if (from.dot(mates[k]) >= kCoverCos) return true;  // a squad-mate of his on the side this man comes from
    return false;
}

bool World::coveredFrom(const Unit& foe, const Vec3& from) const {
    const Fixed ahead = from.dot(foe.facing);
    if (ahead >= kFrontPlaceCos || ahead < -kSlotBehind) return false;

    Vec3 mates[kCoverMates];
    return coveredBy(foe, from, mates, coverMates(foe, mates));
}

bool World::ringSlot(const Unit& u, const Unit& foe, Vec3& slot) const {
    // Eight places round the foe at his reach (evenly by angle), the nearest to him that no friend holds or crowds, so that a line
    // closing on one man wraps him instead of piling at the point it met him.
    static constexpr Fixed kD = Fixed::fromRatio(7071, 10000);
    static const Vec3 dirs[8] = {{Fixed::one(), Fixed::zero(), Fixed::zero()}, {kD, kD, Fixed::zero()},
                                 {Fixed::zero(), Fixed::one(), Fixed::zero()}, {-kD, kD, Fixed::zero()},
                                 {-Fixed::one(), Fixed::zero(), Fixed::zero()}, {-kD, -kD, Fixed::zero()},
                                 {Fixed::zero(), -Fixed::one(), Fixed::zero()}, {kD, -kD, Fixed::zero()}};
    const Fixed radius = foe.stats.radius + u.stats.radius + u.stats.melee.reach - kCloseIn;
    // (A place a friend's body and his room are in is taken.)
    const Fixed width = u.stats.radius * 2 + Fixed::fromRatio(2, 5);
    // Only the places on his own side of the foe (within about 100 degrees of the way he comes from): the ends of a wider line
    // wrap a foe's flank, the ranks behind a front wait their turn behind it; nobody walks round a man to his back.
    const Vec3 from = (u.pos - foe.pos).flat();
    const Fixed fromLen = from.length();
    const Vec3 bearing = fromLen > Fixed::zero() ? from / fromLen : -foe.facing;
    Vec3 at[8];
    Fixed crowd[8] = {};
    bool taken[8] = {};
    for (int k = 0; k < 8; ++k) at[k] = foe.pos + dirs[k] * radius;
    nearby(foe.pos.x, foe.pos.y, radius + kFlankCrowd, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (o.id == u.id || o.id == foe.id || !o.alive() || o.inAir()) return;
        if (o.owner == u.owner) {
            for (int k = 0; k < 8; ++k) {
                const Fixed d = (o.pos - at[k]).flat().length();
                if (d < width) taken[k] = true;
                if (d < kFlankCrowd) crowd[k] += Fixed::one();
            }
            return;
        }
        // Another foe's body is in a place: nobody stands inside their rank.
        for (int k = 0; k < 8; ++k)
            if ((o.pos - at[k]).flat().lengthSq() < (o.stats.radius + u.stats.radius) * (o.stats.radius + u.stats.radius)) taken[k] = true;
    });
    // Closed ranks cover each other (coveredFrom): the second man finds a place only at an open shoulder or behind him.
    Vec3 mates[kCoverMates];
    if (const int32_t n = coverMates(foe, mates); n > 0)
        for (int k = 0; k < 8; ++k)
            if (coveredBy(foe, dirs[k], mates, n)) taken[k] = true;
    int best = -1;
    Fixed bestScore;
    // (Of two places as good, the one more nearly on his own side of the foe, then the one to his left: by where he stands,
    // never by the compass, so that a fight turned end for end is the same fight.)
    const auto nearer = [&](int k, int than) {
        const Fixed a = dirs[k].dot(bearing), b = dirs[than].dot(bearing);
        if (a != b) return a > b;
        return bearing.x * dirs[k].y - bearing.y * dirs[k].x > bearing.x * dirs[than].y - bearing.y * dirs[than].x;
    };
    for (int k = 0; k < 8; ++k) {
        if (taken[k] || dirs[k].dot(bearing) < -kSlotBehind) continue;
        const Fixed score = (at[k] - u.pos).flat().length() + crowd[k] * kCrowdCost;
        if (best < 0 || score < bestScore || (score == bestScore && nearer(k, best))) best = k, bestScore = score;
    }
    if (best < 0) return false;
    slot = at[best];
    return true;
}

Unit* World::meleeTarget(Unit& u, EntityId lastFoe) {
    if (lastFoe != kNoEntity) {
        Unit* f = mutableUnit(lastFoe);
        if (f != nullptr && f->alive() && !f->inAir() && f->owner != u.owner) {
            const Fixed gap = (f->pos - u.pos).flat().length() - u.stats.radius - f->stats.radius;
            if (gap <= u.stats.melee.reach + kFoeSlack) return f;
        }
    }
    Unit* near = nearestEnemy(u, u.stats.aggroRange);
    if (near == nullptr) return nullptr;
    // A man who has broken and runs is let go once he is out of reach (a man of the same pace never catches him, and
    // followed him for ever): the nearest who still stands, if there is one.
    const auto ran = [&](const Unit& o) {
        return o.fleeing() && (o.pos - u.pos).flat().length() - u.stats.radius - o.stats.radius > u.stats.melee.reach + kLetGo;
    };
    if (ran(*near)) {
        Unit* stands = nullptr;
        Fixed best;
        uint32_t bestIndex = 0;
        nearbyNotOf(u.owner, u.pos.x, u.pos.y, u.stats.aggroRange, [&](uint32_t i) {
            Unit& o = units_[i];
            if (!o.alive() || o.inAir() || o.owner == u.owner || o.fleeing() || concealed(o, u.owner)) return;
            const Fixed d = (o.pos - u.pos).flat().lengthSq();
            if (d > u.stats.aggroRange * u.stats.aggroRange || (stands != nullptr && (d > best || (d == best && i > bestIndex)))) return;
            stands = &o, best = d, bestIndex = i;
        });
        if (stands == nullptr) return nullptr;
        near = stands;
    }
    const Fixed nearGap = (near->pos - u.pos).flat().length() - u.stats.radius - near->stats.radius;
    if (nearGap > u.stats.melee.reach + kFlankSlack || !noPlace(u, *near, nearGap)) return near;
    // His nearest is ringed already: the nearest of the rest that is not, within a few strides more.
    Unit* open = openFoe(u, *near, std::min(u.stats.aggroRange, nearGap + u.stats.radius + near->stats.radius + kFlankSlack));
    return open != nullptr ? open : near;  // none: he waits on the nearest, standing off (fight)
}

bool World::noPlace(const Unit& u, const Unit& o, Fixed gap) const {
    // Ringed by his share of men, or no place by him that this man could take: closed ranks cover him.
    if (meleeFull(u, o)) return true;
    const Vec3 from = (u.pos - o.pos).flat();
    const Fixed len = from.length();
    if (gap <= u.stats.melee.reach && (len == Fixed::zero() || !coveredFrom(o, from / len))) return false;  // (he is on him already)
    Vec3 slot;
    return !ringSlot(u, o, slot);
}

Unit* World::openFoe(Unit& u, const Unit& taken, Fixed range) {
    Unit* open = nullptr;
    Fixed openDist;
    uint32_t openIndex = 0;
    nearbyNotOf(u.owner, u.pos.x, u.pos.y, range, [&](uint32_t i) {
        Unit& o = units_[i];
        if (!o.alive() || o.inAir() || o.owner == u.owner || o.id == taken.id || o.fleeing()) return;
        const Fixed d = (o.pos - u.pos).flat().length();
        if (open != nullptr && (d > openDist || (d == openDist && i > openIndex))) return;
        if (noPlace(u, o, d - u.stats.radius - o.stats.radius)) return;
        open = &o;
        openDist = d;
        openIndex = i;
    });
    return open;
}

int32_t World::blowPct(const Unit& u, const Unit& enemy, Fixed dist, Fixed dz) const {
    // The weapon against riders, a hero's levels and blessings, and the
    // small edges (world_edges.cpp): the ground, the rank, a hero near, and
    // the high ground over this foe.
    // ... and position (world_tactics.cpp): wading, and the slope between them.
    int32_t pct = gracePct(u) + edgesOf(u, dist, dz * slopeBetween(u, enemy) / 100).total() + positionPct(u, enemy, dist, dz);
    if (enemy.stats.mounted) pct += u.stats.melee.bonusVsMountedPct;
    return std::max(10, pct);
}

void World::chargeOn(Unit& u) {
    if (u.stats.windTicks <= 0 || missileTroop(u.stats) || u.forceMarch || u.stationed || u.layOrdered || u.scav.fetching ||
        shieldWall(u)) {  // (shields locked: the wall goes on at its own pace, and holds)
        u.onrush = false;
        return;
    }
    // (Looked for five times a second: he runs on meanwhile.)
    if ((tick_ + u.id) % 6 == 0) {
        u.onrush = false;
        const Vec3 way = (u.path.empty() ? u.moveTarget : u.path[std::min<size_t>(u.pathIndex, u.path.size() - 1)]) - u.pos;
        const Fixed far = way.flat().length();
        if (far > Fixed::zero()) {
            const Vec3 ahead = way.flat() / far;
            nearbyNotOf(u.owner, u.pos.x, u.pos.y, kRushFrom, [&](uint32_t i) {
                const Unit& o = units_[i];
                if (u.onrush || !o.alive() || o.fleeing() || o.inAir()) return;
                const Vec3 to = (o.pos - u.pos).flat();
                const Fixed dist = to.length();
                if (dist >= kRushFrom || dist == Fixed::zero() || (to / dist).dot(ahead) < Fixed::fromRatio(4, 5)) return;
                if (abs(o.pos.z - u.pos.z) > Fixed::fromInt(4) || shutGateBetween(u, o.pos) || (nav_ && !nav_->clearLine(u.pos, o.pos, u.stats.gait))) return;
                u.onrush = true;
            });
        }
    }
    u.closing = u.onrush;
}

void World::fight(Unit& u, Unit& enemy) {
    const Vec3 delta = (enemy.pos - u.pos).flat();
    const Fixed dist = delta.length();
    const Vec3 dir = dist > Fixed::zero() ? delta / dist : u.facing;
    const MeleeWeapon& m = u.stats.melee;
    const Fixed gap = dist - u.stats.radius - enemy.stats.radius;
    // A rider at the gallop rides straight at his man: a charge is no place in the ring, and wheeling to one at the last
    // stride would lose it (he must be facing his man to strike: turnToward, below).
    const bool charging = chargeReady(u);
    // In reach of him, but at the shoulder his rank covers: no blow from here. A place face to face or at an open
    // shoulder, if there is one; else he waits his turn.
    const bool barred = gap <= m.reach && !charging && coveredFrom(enemy, -dir);
    if (gap > m.reach || barred) {
        // The last of the way he runs, blade first; a bowman drawing steel does not. (Already running, to within a stride.)
        u.closing = !missileTroop(u.stats) && gap < kRushFrom && gap > m.reach + (u.running ? Fixed::one() : kRushLeast);
        if (shutGateBetween(u, enemy.pos)) return;  // not at a foe the other side of a shut gate (he holds his place)
        // A foe near him at his back: he comes round to him before he goes at him (a step never spins a man about). Not one at
        // his side: a man stepping round a foe to a free place by him has him there, and is not to stop for it.
        if (!u.stats.mounted && !u.inAir() && gap < kRushFrom && u.facing.dot(dir) < -kFrontCos) {
            turnToward(u, dir);
            return;
        }
        // A foe ringed by his full share: no pushing in behind them. He closes to a stand-off and waits his turn, facing him.
        if (!charging && gap <= m.reach + kStandOff && meleeFull(u, enemy)) {
            turnToward(u, dir);
            return;
        }
        // Near him, to a free place on his ring: the line wraps him (and the foe of the next man is not the same man's front).
        if (!charging && gap <= m.reach + kSlotRange) {
            if (Vec3 slot; ringSlot(u, enemy, slot)) {
                walk(u, slot);
                return;
            }
            // No place by him (his rank covers him, or friends hold them all): a stride off, waiting for one.
            if (gap <= m.reach + kStandOff) {
                turnToward(u, dir);
                return;
            }
        }
        if (barred) {
            turnToward(u, dir);
            return;
        }
        // A little inside reach: closing on the exact edge of it never quite arrives.
        walk(u, u.pos + dir * min(gap - m.reach + kCloseIn, u.stats.moveSpeed));
        return;
    }
    u.engaged = true;
    u.foe = enemy.id;
    noteAttack(enemy, u);
    // Out of reach vertically (a flier still diving, or one above a ground unit).
    const Fixed dz = enemy.pos.z - u.pos.z;
    if (dz > u.stats.height + m.reach || -dz > enemy.stats.height + m.reach) return;
    // Squaring up to a foe at one's side or back takes a moment: no blow meanwhile.
    if (!turnToward(u, dir)) return;
    if (chargeReady(u)) {
        charge(u, enemy, dir, dist, dz);
        return;
    }
    if (u.meleeCooldown > 0) return;
    landBlow(u, enemy, dir, dist, dz);
}

void World::partingBlow(Unit& u) {
    // Two blows that fall in one tick both land: the man cut down a moment before his own turn still strikes, if his blow
    // was due and his foe is where he was fighting him. (Else whoever is first in the tick's order wins every even trade.)
    if (u.meleeCooldown > 1 || u.offHisFeet() || u.foe == kNoEntity || u.stats.melee.damage <= 0) return;
    Unit* enemy = mutableUnit(u.foe);
    if (enemy == nullptr || !enemy->alive() || enemy->inAir() || enemy->owner == u.owner) return;
    const Vec3 delta = (enemy->pos - u.pos).flat();
    const Fixed dist = delta.length();
    if (dist == Fixed::zero() || dist - u.stats.radius - enemy->stats.radius > u.stats.melee.reach) return;
    const Vec3 dir = delta / dist;
    const Fixed dz = enemy->pos.z - u.pos.z;
    if (u.facing.dot(dir) < kStrikeCos || dz > u.stats.height + u.stats.melee.reach || -dz > enemy->stats.height + u.stats.melee.reach) return;
    landBlow(u, *enemy, dir, dist, dz);
}

bool World::pikeFinds(const Unit& pikeman, const Unit& rider, uint32_t missPct, Blow::Takes& takes) {
    const uint32_t miss = missPct - (veteranGrade(pikeman) >= 2 ? kVeteranMissLess : 0), luck = rng_.nextBelow(100);
    takes = luck < miss + kPikeHorsePct ? Blow::Takes::Mount : Blow::Takes::Rider;
    if (rider.stats.barded && takes == Blow::Takes::Mount && luck >= miss && rng_.nextBelow(2) == 0) return false;  // (it slides off the horse's armour)
    return luck >= miss;
}

void World::landBlow(Unit& u, Unit& enemy, const Vec3& dir, Fixed dist, Fixed dz) {
    const MeleeWeapon& m = u.stats.melee;
    // The time to the next blow is never quite the same (an eighth either way): two men trading blows do not strike on the
    // same tick for ever, so no fight is settled by which of them the tick takes first.
    const int32_t between = attackTicks(u, m.cooldownTicks), sway = between / kBlowSwayShare;
    u.meleeCooldown = std::max(1, between - sway + static_cast<int32_t>(rng_.nextBelow(static_cast<uint32_t>(2 * sway + 1))));
    // Up a slope: weaker (positionPct) and slower to strike again.
    // (As much as the slope is to the two of them: nothing to a flier or a man striking at one, a rider's share to a rider.)
    const int32_t slopeShare = slopeBetween(u, enemy);
    if (slopeShare > 0 && dist > Fixed::zero() && dz * 100 >= dist * kHighToldGrade) {
        u.meleeCooldown = u.meleeCooldown * (100 + kUphillSlowPct * slopeShare / 100) / 100;
        tell(TacticEvent::Kind::Uphill, u);
    }

    const Vec3 at = enemy.pos + up(enemy.stats.height * 3 / 5);
    bool busyAside = false, behind = false;
    const HitSide side = sideStruck(enemy, dir, u.id, busyAside, behind, false);
    // Position, told (world_tactics.cpp): a man caught wading or mired, a blow from well above.
    const Footing his = footing(enemy), mine = footing(u);
    if (his == Footing::Ford && mine != Footing::Ford) {
        tell(TacticEvent::Kind::Ford, enemy);
        shakeMorale(enemy, kFordShock);  // struck from the bank with the water round his knees
    } else if (his == Footing::Mire && mine == Footing::Firm) {
        tell(TacticEvent::Kind::Mire, enemy);
    } else if (slopeShare > 0 && dist > Fixed::zero() && -dz * 100 >= dist * kHighToldGrade) {
        tell(TacticEvent::Kind::HighGround, enemy);
    }
    ambush(u, enemy);
    // A wedge driven at a single rank goes through it: the man it strikes from the front, formed one rank deep (a line, a
    // V), is out of his order (no shoulder covers him or is covered by him, his blows and his nerve the worse for it) until
    // he re-forms. Two ranks hold it: the man behind keeps the front man in his place.
    if (side == HitSide::Front && formed(u) && formationRule(u.formation).breaks && formed(enemy) && formationRule(enemy.formation).thin)
        brokenThrough(enemy);
    // (A man in the water cannot keep his shield up.)
    // (Nor a man out of his order: his shield is where the press has left it. Heavy foot broken through die as light do.)
    // (A pike at a rider: past him, into his horse, or at himself. His shield is no cover to the horse.)
    Blow::Takes takes = Blow::Takes::ByWeapon;
    if (m.bonusVsMountedPct > 0 && enemy.mountHp > 0 && !pikeFinds(u, enemy, kPikeMissPct, takes)) return;
    if (takes != Blow::Takes::Mount && shieldBlocks(enemy, dir, his == Footing::Ford || enemy.disorder > 0 ? kMeleeBlockScale / 2 : kMeleeBlockScale)) {
        impacts_.push_back({ImpactEvent::Kind::Blocked, at, dir, kNoEntity, enemy.id, false, {}, -1, m.damageType});
        return;
    }
    // ... and the formations (world_formation.cpp): his own where the blow lands, and the one it lands on.
    const int32_t share = config_.fewMen && m.knockback < kFewGiantKnock ? kFewBlowPct : 100;
    const int32_t amount = scaledDamage(m.damage, std::max(10, blowPct(u, enemy, dist, dz) + formBlowPct(u, side) + formBluntedPct(u, enemy)),
                                        sidePct(side, false) * (100 + formStruckPct(enemy, side, false)) / 100 * share / 100);
    const bool killed = damage(enemy, amount, &u, {m.damageType, dir, at, false, false, takes});
    if (killed) felled_.push_back(enemy.id);
    if (side != HitSide::Front) enemy.flankTick = tick_ + 1;
    shakeBySide(enemy, side, false);
    // Struck in the flank or back while he fights another to his front: his whole squad feels it (world_tactics.cpp).
    // (His back is his back: a blow at the side of a busy man is hurt as one in the back, but his squad sees a flank.)
    // ... and a second body that has come in at the flank or back of the front his squad fights on (though he himself has
    // turned to meet it) is the flank attack proper.
    if (HitSide aside; takenAside(enemy, u, dir, aside)) flankedInMelee(enemy, aside, true);
    else if (side != HitSide::Front && busyAside) flankedInMelee(enemy, behind ? HitSide::Rear : HitSide::Flank, false);
    // (A man already on the ground is trodden into it, not thrown again.)
    if (m.knockback > Fixed::zero() && (killed || enemy.down == 0)) {
        const Fixed downhill = dist > Fixed::zero() ? clamp(-dz / dist, Fixed::zero(), Fixed::fromRatio(1, 2)) : Fixed::zero();
        knockOutOfFight(enemy, dir, m.knockback * (Fixed::one() + downhill));
    }
    impacts_.push_back({ImpactEvent::Kind::Hit, at, dir, kNoEntity, enemy.id, killed, {}, -1, m.damageType});
}

bool World::bracedFoot(const Unit& u) const {
    // On foot, standing (not on the march), in closed ranks that hold (formed, a tight formation), on firm ground.
    return !u.stats.mounted && u.stats.melee.damage > 0 && !u.offHisFeet() && formed(u) && formationRule(u.formation).tight && footing(u) == Footing::Firm &&
           (!u.hasMoveTarget || u.engageFoe != kNoEntity) && u.stride.lengthSq() * 4 < Fixed::fromRatio(1, 100);
}

bool World::standsToHorse(const Unit& u) const {
    // Closed foot standing formed, or pikes in order on firm ground and not on the march (as charge() takes them): men who
    // meet horse on their points and shields. In a melee they are still such: the ranks that stood.
    if (u.stats.mounted || u.stats.melee.damage <= 0 || !u.alive() || u.inAir() || u.offHisFeet() || u.routed) return false;
    if (bracedFoot(u)) return true;
    const bool standing = !u.hasMoveTarget || u.engageFoe != kNoEntity;
    if (u.stats.melee.bonusVsMountedPct > 0 && u.disorder == 0 && footing(u) == Footing::Firm && standing) return true;
    return u.engaged && formed(u) && formationRule(u.formation).tight && footing(u) == Footing::Firm;
}

bool World::chargeReady(const Unit& u) const {
    return u.stats.mounted && u.momentum >= max(kChargeMinSpeed, u.stats.moveSpeed * kChargeSpeedShare);
}

void World::charge(Unit& u, Unit& enemy, const Vec3& dir, Fixed dist, Fixed dz) {
    const Fixed speed = u.momentum;
    const Fixed grade = u.chargeGrade;
    u.momentum = Fixed::zero();
    u.chargeGrade = Fixed::zero();
    u.meleeCooldown = attackTicks(u, u.stats.melee.cooldownTicks);
    // Down a slope the weight of horse and rider multiplies the blow; up one it is sapped.
    const int32_t slopePct =
        100 + (grade < Fixed::zero() ? std::min(kChargeDownhillPctMax, floorPct(-grade * kChargeDownhillPctPerGrade))
                                     : std::max(kChargeUphillPctMin, -floorPct(grade * kChargeUphillPctPerGrade)) * sim::slopePct(u.stats) / 100);
    const Fixed weight = speed * u.stats.mass * slopePct / 100;
    const int32_t impact = floorPct(weight * kChargeDamage);
    // (A square's front meets it all round, and its pikes are braced.)
    bool busy = false, behind = false;
    const HitSide side = sideStruck(enemy, dir, u.id, busy, behind, true);
    tell(TacticEvent::Kind::Charge, enemy, static_cast<int32_t>(side));
    if (slopePct >= 100 + kDownhillTold) tell(TacticEvent::Kind::Downhill, enemy);
    ambush(u, enemy);
    // Charged home: out of order. He does not stand in the melee to die: away to re-form and come again (unless told to
    // hold). Only a front that stood braced for him (below) holds him there, where he has made his bed.
    disorder(u, kChargeDisorder);
    const bool braced = side == HitSide::Front && bracedFoot(enemy);
    // Among bowmen he stays and cuts them down: wheeling out and back is a ride under their arrows for nothing.
    const bool amongBows = enemy.stats.ranged.autoRange > Fixed::zero() && !enemy.stats.mounted;
    if (!u.hold && !braced && !amongBows) {
        u.wheel = kWheelTicks;
        u.wheelDir = -dir;
    }

    // Braced pikes, met head on: the charge runs onto their points.
    const MeleeWeapon& pike = enemy.stats.melee;
    // (Not pikes out of order, nor in water, mud or woods: no brace without firm ground and closed ranks.)
    // (Nor a pike already spent: it stops one horse, and must be drawn back before it stops the next.)
    const bool met = side == HitSide::Front && pike.bonusVsMountedPct > 0 && pike.damage > 0 && enemy.meleeCooldown <= 0 && !enemy.inAir() && !enemy.offHisFeet() && enemy.disorder == 0 && footing(enemy) == Footing::Firm &&
        (!enemy.hasMoveTarget || enemy.engageFoe != kNoEntity);
    bool slidBy = false, grazed = false;
    Blow::Takes takes = Blow::Takes::ByWeapon;
    if (met) {
        enemy.meleeCooldown = attackTicks(enemy, pike.cooldownTicks);  // (his blow, as any other: seen, and spent)
        enemy.foe = u.id;
        slidBy = !pikeFinds(enemy, u, kBracedMissPct, takes);
        grazed = !slidBy && rng_.nextBelow(100) < kBracedGrazePct;
    }
    if (met && !slidBy) {
        // The horse's own weight is what drives it on: the whole of the impact, and the pike's blow half again. The
        // charge is stopped cold (thrown back, his nerve shaken), and the pikeman takes nothing.
        const int32_t amount = scaledDamage(pike.damage, blowPct(enemy, u, dist, -dz), kBracedPct) + impact;
        const Vec3 at = u.pos + up(u.stats.height * 3 / 5);
        const bool killed = damage(u, grazed ? amount * kGrazeShare / 100 : amount, &enemy, {pike.damageType, -dir, at, false, false, takes});
        if (!u.airborne) knock(u, -dir, min(weight * kChargeKnock, kChargeThrowMost * u.stats.mass));  // (out of the saddle is throw enough)
        shakeMorale(u, kBracedShock);
        tell(TacticEvent::Kind::Braced, enemy);
        impacts_.push_back({ImpactEvent::Kind::Hit, at, -dir, kNoEntity, u.id, killed, {}, -1, pike.damageType});
        u.wheel = 0;  // (stopped cold: nothing to wheel)
        return;
    }

    const Vec3 at = enemy.pos + up(enemy.stats.height * 3 / 5);
    if (braced) {
        // Foot standing formed to meet him: the charge breaks on the front rank. His blow lands, the weight behind it
        // half, and he is shaken and stuck in the press (a body that marched, or stood loose or broken, is ridden through).
        tell(TacticEvent::Kind::Braced, enemy);
        const bool caught = shieldBlocks(enemy, dir, kMeleeBlockScale);
        const int32_t amount = (caught ? 0 : scaledDamage(u.stats.melee.damage, blowPct(u, enemy, dist, dz))) + impact * kBracedFootImpactPct / 100;
        const bool killed = damage(enemy, amount, &u, {u.stats.melee.damageType, dir, at});
        // (No shock to the man who stood: he has stopped a charge. The rider is in the press, his horse standing among
        // closed ranks: out of order for as long as that fight is likely to last.)
        if (!u.airborne) knock(u, -dir, weight * kChargeKnock / 2);  // (thrown back off the shields: he does not ride through)
        shakeMorale(u, kBracedShock);
        disorder(u, kStuckDisorder);
        impacts_.push_back({caught ? ImpactEvent::Kind::Blocked : ImpactEvent::Kind::Hit, at, dir, kNoEntity, enemy.id, killed, {}, -1, u.stats.melee.damageType});
        return;
    }
    // A shield turns the lance or sword but not the weight behind it.
    const bool blocked = shieldBlocks(enemy, dir, kMeleeBlockScale);
    const int32_t blow = blocked ? 0 : scaledDamage(u.stats.melee.damage, blowPct(u, enemy, dist, dz));
    // (A wedge strikes harder; a wedge struck in the flank takes more: world_formation.cpp. The rider's own disorder, just
    // set, is not counted against this blow.)
    const int32_t formPct = (formed(enemy) ? 100 + formStruckPct(enemy, side, false) : 100) * (100 + formationRule(u.formation).blowPct * (u.ranked >= 2 && u.formation != FormationKind::None)) / 100;
    const bool lord = enemy.stats.type == static_cast<uint8_t>(UnitType::Hero);
    const int32_t amount = (blow + (blocked ? impact / 2 : impact)) * sidePct(side, false) / 100 * formPct / 100 * (lord ? kHeroChargePct : 100) / 100;
    const bool killed = damage(enemy, amount, &u, {u.stats.melee.damageType, dir, at});
    chargeShock(enemy, side, busy && behind);
    if (killed || (enemy.down == 0 && !lord))
        knockOutOfFight(enemy, dir, min(weight * kChargeKnock * (blocked ? Fixed::fromRatio(1, 2) : Fixed::one()) + u.stats.melee.knockback, kChargeThrowMost * enemy.stats.mass));
    impacts_.push_back({blocked ? ImpactEvent::Kind::Blocked : ImpactEvent::Kind::Hit, at, dir, kNoEntity, enemy.id, killed, {}, -1,
                        u.stats.melee.damageType});
}

void World::trackMomentum(Unit& u, const Vec3& before) {
    if (!u.stats.mounted) return;
    const Fixed moved = (u.pos - before).flat().length();
    const Fixed speed = moved * kTicksPerSecond;
    if (!u.alive() || u.inAir() || u.engaged || speed < kMomentumStop) {
        u.momentum = Fixed::zero();
        u.chargeGrade = Fixed::zero();
        return;
    }
    // Speeding up builds it over a second or so; reining in sheds it quickly.
    if (speed > u.momentum) u.momentum += (speed - u.momentum) * kMomentumGain;
    else u.momentum = max(speed, u.momentum - kMomentumShed * kTickDt);
    u.momentum = min(u.momentum, u.stats.moveSpeed * Fixed::fromRatio(6, 5));
    u.chargeGrade += ((u.pos.z - before.z) / moved - u.chargeGrade) * kMomentumGain;
    if (chargeReady(u)) ontoPoints(u, u.pos - before);
}

void World::ontoPoints(Unit& u, const Vec3& going) {
    // A rider at the gallop who comes within the reach of foot standing braced for horse, to their front, has run onto them,
    // whomever he meant to strike: pikes posted before bowmen are not ridden past at a pike's length. The nearest such man
    // (of equals the lowest id); the charge is then as if made at him (charge: stopped cold on pikes, broken on closed ranks).
    Unit* met = nullptr;
    Fixed best;
    nearbyNotOf(u.owner, u.pos.x, u.pos.y, Fixed::fromInt(5), [&](uint32_t i) {
        Unit& o = units_[i];
        if (!o.alive() || o.inAir() || o.routed || o.owner == u.owner || o.stats.mounted) return;
        const bool pikes = o.stats.melee.bonusVsMountedPct > 0 && o.stats.melee.damage > 0 && o.meleeCooldown <= 0 && o.disorder == 0 && footing(o) == Footing::Firm &&
                           (!o.hasMoveTarget || o.engageFoe != kNoEntity);
        if (!pikes && !bracedFoot(o)) return;
        const Vec3 rel = (u.pos - o.pos).flat();
        const Fixed dist = rel.length();
        if (dist == Fixed::zero() || dist - u.stats.radius - o.stats.radius > o.stats.melee.reach) return;
        if (o.facing.dot(rel) < dist * kFrontCos) return;  // (only to their front: round the end of the line he rides free)
        if (going.dot(rel) > Fixed::zero()) return;        // (riding away from them)
        if (met == nullptr || dist < best || (dist == best && o.id < met->id)) met = &o, best = dist;
    });
    if (met == nullptr) return;
    const Vec3 delta = (met->pos - u.pos).flat();
    u.engaged = true;
    u.foe = met->id;
    noteAttack(*met, u);
    charge(u, *met, delta / best, best, met->pos.z - u.pos.z);
}

}  // namespace illyria::sim
