// Formations and the ground under a formed body (docs/BALANCE.md, "Land, formations, calls").
// - Each formation is a choice with a cost (kRules): the double line holds its nerve, the square has no flank and is
//   slow, weak in attack and a fat mark for arrows, the wedge strikes hard and dies in the flank, loose order lets arrows
//   by and fights poorly, the V and the crescent strike best into a flank, the
//   circle is a square with no corners: steadier still, as weak in attack (less so at its post: postBlow), a mark for arrows.
// - A formation is its men together and in order: a man with no squad-mates by him, or disordered (after a charge,
//   struck in the flank or back, in woods, mud or water), has none until he has re-formed.
// - Woods: arrows are stopped among the trees, and a man in them is unseen by a side with nobody near him; the first
//   blow out of hiding is an ambush.
// All of it from the men's own state, Fixed and integers only, the same for every side and for Skirmish and Conquest.
#include <algorithm>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

// (struckFront: closed ranks cover each other's front, two ranks best; an open order covers nobody.)
//                                        blow aside shock flankShock struckAside struckFront shot spare allRound tight breaks thin postBlow
constexpr World::FormationRule kRules[kFormationKinds] = {
    /* None       */ {0, 0, 0, 0, 0, 0, 0, 0, false, false, false, false},
    /* Line       */ {0, 0, 0, 25, 0, -25, 0, 0, false, true, false, true},
    /* DoubleLine */ {0, 0, -30, 75, 0, -35, 15, 0, false, true, false, false},
    /* Box        */ {-40, 0, -15, 0, 0, -25, 40, 0, true, true, false, false},
    /* Wedge      */ {25, 0, 0, 50, 30, -15, 0, 0, false, true, true, false},
    /* Loose      */ {-20, 0, 0, 0, 0, 0, 0, 50, false, false, false, false},
    /* Encircle   */ {0, 25, 30, 0, 0, 0, 0, 20, false, false, false, false},
    /* Vee        */ {0, 25, 0, 0, 0, -15, 0, 0, false, true, false, false},
    /* Crescent   */ {0, 50, -15, 0, 0, -30, 0, 0, false, true, false, false},
    /* Circle     */ {-40, 0, -25, 0, 0, -20, 30, 0, true, true, false, false, -20},
};
// A man out of his formation: his blows this much weaker, shocks this much worse, for as long as it takes to re-form.
constexpr int32_t kDisorderBlowPct = -20, kDisorderShockPct = 30;
// Loose order: a blast hurts a man in it this much less.
constexpr int32_t kLooseBlastPct = -50;
// Squad-mates within this of him make a formation (kRankMates of them at least).
constexpr Fixed kRankReach = Fixed::fromInt(6);
constexpr int32_t kRankMates = 2;
// Depth: squad-mates within kBackReach at his back (within 60 degrees of straight behind), counted to kBackedMost ranks;
// each takes kBackedShockPct off the shocks to his nerve while he is formed: a deep body holds where a thin line breaks.
constexpr Fixed kBackReach = Fixed::fromRatio(7, 2);
constexpr int32_t kBackedMost = 2, kBackedShockPct = 15;
// ... and the weight of the ranks behind is in his blows (the press), kBackedBlowPct a rank.
constexpr int32_t kBackedBlowPct = 10;
// A man within this of his post stands at it (the circle: FormationRule::postBlowPct).
constexpr Fixed kAtHisPost = Fixed::fromInt(3);
// Bad ground keeps a formation broken this long after he last stood on it.
constexpr int32_t kGroundDisorder = 2 * kTicksPerSecond;
// Among the trees: this share of the arrows meant for a man are stopped.
constexpr int32_t kWoodsSparePct = 60;  // (40 before: bowmen still beat foot among trees)
// A man on the move faster than a march: this share of the arrows that would strike him go by for each metre a second of
// his speed above kSparedFrom, at most kSparedMostPct (foot walking or running: none; a horse at the gallop, 7 m/s, six in ten).
constexpr Fixed kSparedFrom = Fixed::fromRatio(5, 2);
constexpr int32_t kSparedPerMps = 14, kSparedMostPct = 70;
constexpr Fixed kSparedNear = Fixed::fromInt(8), kSparedFar = Fixed::fromInt(24);
// An ambush: the shock of the first blow from men unseen; it counts for this long after they break cover.
constexpr int32_t kAmbushShock = 250;
constexpr uint32_t kAmbushTicks = 5 * kTicksPerSecond;
constexpr int32_t kCensusTicks = 10;  // (with the morale census: world_morale.cpp)
// The shield wall: shields of this chance or better lock in closed ranks; locked, they catch this share of the arrows from the
// front that the man's own shield let by; they cover a friend within kWallCover behind them, within kWallBreadth of the
// arrow's line; not at more than a walk (kWallPace, m/s), and not an arrow falling steeper than kWallPlungePct (sine, %).
constexpr Fixed kWallShield = Fixed::fromRatio(3, 10);
constexpr int32_t kWallCatchPct = 85, kWallPlungePct = 50;
constexpr Fixed kWallCover = Fixed::fromInt(3), kWallBreadth = Fixed::fromRatio(3, 5), kWallPace = Fixed::fromRatio(5, 2);

}  // namespace

const World::FormationRule& World::formationRule(FormationKind f) { return kRules[std::min<size_t>(static_cast<size_t>(f), kFormationKinds - 1)]; }

void World::setSquad(EntityId id, uint32_t squad, FormationKind formation) {
    Unit* u = mutableUnit(id);
    if (u == nullptr) return;
    u->squad = squad;
    u->formation = formation;
    u->ranked = kRankMates;  // raised in his place among them (the first census counts)
}

World::Footing World::footing(const Unit& u) const {
    if (!config_.region || !u.alive() || u.inAir()) return Footing::Firm;
    const Ground g = groundAt(u.pos.x, u.pos.y);
    if (g != Ground::Shallows && g != Ground::Swamp && g != Ground::Mud && g != Ground::Forest) return Footing::Firm;
    if (familiarGround(u.stats.gait, g)) return Footing::Firm;
    return g == Ground::Shallows ? Footing::Ford : g == Ground::Forest ? Footing::Woods : Footing::Mire;
}

bool World::inWoods(const Unit& u) const {
    // (Not where the trees about him have burnt: world_fire.cpp.)
    return config_.region && u.alive() && !u.inAir() && groundAt(u.pos.x, u.pos.y) == Ground::Forest && !woodsBurnt(u.pos);
}

bool World::concealed(const Unit& u, PlayerId side) const {
    return side != u.owner && side < 8 && (u.seenBy & (1u << side)) == 0;
}

bool World::formed(const Unit& u) const {
    return u.formation != FormationKind::None && u.disorder == 0 && !u.routed && u.ranked >= kRankMates && u.alive() && !u.inAir() && !u.offHisFeet();
}

int32_t World::formBluntedPct(const Unit& u, const Unit& target) const {
    // A wedge is for going through one rank: closed ranks that are not one rank deep by their drill (two ranks, a square)
    // take the edge off it.
    if (!formed(u) || !formationRule(u.formation).breaks || !formed(target)) return 0;
    const FormationRule& t = formationRule(target.formation);
    return t.tight && !t.thin ? -formationRule(u.formation).blowPct : 0;
}

int32_t World::formBlowPct(const Unit& u, HitSide side) const {
    if (u.disorder > 0) return footing(u) == Footing::Firm || footing(u) == Footing::Woods ? kDisorderBlowPct : 0;  // (water and mud take their own)
    if (!formed(u)) return 0;
    const FormationRule& r = formationRule(u.formation);
    const bool athome = r.postBlowPct != 0 && !u.hasMoveTarget && (u.hold || (u.posted && (u.pos - u.postAt).flat().lengthSq() < kAtHisPost * kAtHisPost));
    return (athome ? r.postBlowPct : r.blowPct) + (side == HitSide::Front ? 0 : r.asidePct) + kBackedBlowPct * u.backed;
}

int32_t World::formStruckPct(const Unit& target, HitSide side, bool missile) const {
    if (!formed(target)) return 0;
    const FormationRule& r = formationRule(target.formation);
    if (missile) return r.shotPct;
    return side == HitSide::Front ? r.struckFrontPct : r.struckAsidePct;
}

int32_t World::formBlastPct(const Unit& u) const {
    // Spread out, half the men a blast finds are not where it bursts (loose order: half the hurt); packed close, a blast
    // finds them as missiles do (a square's and a double line's price).
    if (!formed(u)) return 0;
    return u.formation == FormationKind::Loose ? kLooseBlastPct : formationRule(u.formation).shotPct;
}

int32_t World::formShockPct(const Unit& u) const {
    if (u.disorder > 0) return kDisorderShockPct;
    return formed(u) ? formationRule(u.formation).shockPct - kBackedShockPct * u.backed : 0;
}

int32_t World::formFlankShockPct(const Unit& u) const { return formed(u) ? formationRule(u.formation).flankShockPct : 0; }

bool World::allRound(const Unit& u) const { return formed(u) && formationRule(u.formation).allRound; }

bool World::turnsSlowly(const Unit& u) const { return formed(u) && formationRule(u.formation).tight; }

bool World::shieldWall(const Unit& u) const {
    // A real shield (three in ten or better: heavy foot, warriors, the dwarven legion; not a buckler), on foot, in closed ranks
    // that hold, on firm ground, standing or at a walk: locked with the shields either side of it.
    return u.stats.shield.blockChance >= kWallShield && !u.stats.mounted && formed(u) && formationRule(u.formation).tight && footing(u) == Footing::Firm &&
           u.stride.lengthSq() * (kTicksPerSecond * kTicksPerSecond) <= kWallPace * kWallPace;
}

bool World::wallCatches(const Unit& hit, const Vec3& vel) {
    // Locked shields, from the front, an arrow not plunging over their rims: the man's own wall, or the wall of a man
    // standing close in front of him (toward the bow) who covers him.
    const Vec3 in = vel.flat();
    const Fixed len = in.length();
    if (len == Fixed::zero() || -vel.z * 100 > vel.length() * kWallPlungePct) return false;
    const Vec3 dir = in / len;
    const auto faces = [&](const Unit& o) { return o.facing.dot(dir) <= -o.stats.shield.arcCos && hitSide(o.facing, in) != HitSide::Rear; };
    bool walled = shieldWall(hit) && faces(hit);
    if (!walled) {
        nearby(hit.pos.x, hit.pos.y, kWallCover, [&](uint32_t i) {
            const Unit& o = units_[i];
            if (walled || o.id == hit.id || o.owner != hit.owner || !o.alive() || o.inAir()) return;
            const Vec3 rel = (o.pos - hit.pos).flat();
            // (Toward the bow of him, within the cover's depth, and no farther off the arrow's line than a shield's breadth.)
            const Fixed ahead = -rel.dot(dir);
            if (ahead <= Fixed::zero() || ahead > kWallCover || abs(rel.x * dir.y - rel.y * dir.x) > o.stats.radius + kWallBreadth) return;
            walled = shieldWall(o) && faces(o);
        });
    }
    return walled && static_cast<int32_t>(rng_.nextBelow(100)) < kWallCatchPct;
}

Fixed World::arrowRange(const Projectile& p, const Unit& hit) const {
    const Unit* shooter = findUnit(p.shooter);
    return shooter != nullptr ? (shooter->pos - hit.pos).flat().length() : Fixed::fromInt(1000);
}

bool World::arrowSpared(const Unit& u, bool& covered, Fixed range) {
    const int32_t pct = std::max(inWoods(u) ? kWoodsSparePct : 0, formed(u) ? formationRule(u.formation).sparePct : 0);
    covered = pct > 0 && static_cast<int32_t>(rng_.nextBelow(100)) < pct;
    if (covered) return true;
    // Going fast, he is past before it lands square: a galloping horse is hard to hit, a man standing is not. That is the
    // arrow's flight: loosed from kSparedNear or nearer there is none to speak of (a rider among the bowmen is a big mark),
    // and it is whole from kSparedFar.
    const int32_t moving = std::clamp(static_cast<int32_t>(((u.stride.length() * kTicksPerSecond - kSparedFrom) * kSparedPerMps).floorToInt()), 0, kSparedMostPct);
    const int32_t byRange = range >= kSparedFar ? moving : range <= kSparedNear ? 0 : static_cast<int32_t>((Fixed::fromInt(moving) * (range - kSparedNear) / (kSparedFar - kSparedNear)).floorToInt());
    return byRange > 0 && static_cast<int32_t>(rng_.nextBelow(100)) < byRange;
}

void World::disorder(Unit& u, int32_t ticks) {
    if (!u.alive() || ticks <= 0) return;
    // Told when a formed body loses its order (not of a man who had none, nor again while it lasts).
    if (u.disorder == 0 && u.formation != FormationKind::None && formationRule(u.formation).tight && u.ranked >= kRankMates && !u.routed)
        tell(TacticEvent::Kind::Disordered, u);
    u.disorder = std::max(u.disorder, ticks);
}

void World::ambush(Unit& striker, Unit& struck) {
    if (striker.hidTick == 0 || tick_ + 1 - striker.hidTick > kAmbushTicks || striker.owner == struck.owner) return;
    striker.hidTick = 0;  // the surprise is spent
    shakeMorale(struck, kAmbushShock);
    disorder(struck, kGroundDisorder);
    tell(TacticEvent::Kind::Ambush, struck);
}

void World::updateRanks() {
    for (Unit& u : units_) {
        if (!u.alive() || (tick_ + u.id) % kCensusTicks != 0) continue;  // (each man on his own tick, a few times a second)
        // Re-forming, unless the ground forbids: closed ranks and horse among trees, anyone in mud or water.
        const Footing f = footing(u);
        const bool broken = f == Footing::Ford || f == Footing::Mire ||
                            (f == Footing::Woods && (u.stats.mounted || (u.formation != FormationKind::None && formationRule(u.formation).tight)));
        if (broken) disorder(u, kGroundDisorder);
        else u.disorder = std::max(0, u.disorder - kCensusTicks);
        // Squad-mates by him, and those at his back (a rank behind him within kBackReach, in the half behind his facing).
        if (u.squad != 0) {
            int32_t mates = 0, behind = 0;
            nearby(u.pos.x, u.pos.y, kRankReach, [&](uint32_t i) {
                const Unit& o = units_[i];
                if (o.id == u.id || !o.alive() || o.owner != u.owner || o.squad != u.squad || o.routed) return;
                const Vec3 rel = (o.pos - u.pos).flat();
                if (rel.lengthSq() >= kRankReach * kRankReach) return;
                ++mates;
                if (rel.lengthSq() < kBackReach * kBackReach && rel.dot(u.facing) * 2 < -rel.length()) ++behind;
            });
            u.ranked = mates;
            u.backed = std::min(kBackedMost, behind);
        }
        // Who sees him among the trees.
        if (!inWoods(u)) {
            u.seenBy = 0xFF;
            continue;
        }
        uint8_t seen = static_cast<uint8_t>(u.owner < 8 ? 1u << u.owner : 0);
        nearby(u.pos.x, u.pos.y, kSpotReach, [&](uint32_t i) {
            const Unit& o = units_[i];
            if (o.alive() && o.owner != u.owner && o.owner < 8 && (o.pos - u.pos).flat().lengthSq() < kSpotReach * kSpotReach) seen = static_cast<uint8_t>(seen | (1u << o.owner));
        });
        u.seenBy = seen;
        if (seen == (u.owner < 8 ? 1u << u.owner : 0)) u.hidTick = tick_ + 1;  // (never 0: that is "never")
    }
}

}  // namespace illyria::sim
