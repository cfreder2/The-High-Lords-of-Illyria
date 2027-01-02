// Position, support and the Rally: what makes a plan pay (docs/BALANCE.md, "Tactics").
// - Position: a man wading strikes weaker and is struck harder, by blades and by missiles; the high ground tells in a
//   melee and in a volley; a charge into a flank or a back shakes the man struck and the friends at his shoulder, and
//   into the back of men already fighting it breaks them on the spot; pikes braced to the front stop horse cold.
//   Each is told (TacticEvent) so that the presentation can say so over the squad.
// - Support: a man with no order goes to the help of a friend fighting within kSupportReach (horse round to the
//   flank); a man told to Hold keeps his place.
// - The Rally: a lord's order that brings back every broken man in earshot, on a cooldown.
// All of it from the men's own state, Fixed and integers only, the same for every side and for Skirmish and Conquest.
#include <algorithm>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

// Wading (whichever side he is on): his blows are this much weaker; a man on firm ground strikes him this much harder; a
// missile this much; and what he looses from the water himself is this much weaker.
// (35, 35 and 50 were tried first: the held bank then paid no better than before, docs/BALANCE.md.)
constexpr int32_t kWadeBlowPct = 50, kWadeStruckPct = 50, kWadeShotPct = 75, kWadeLoosePct = 40;
// Mired (mud, swamp): the same, less.
constexpr int32_t kMireBlowPct = 25, kMireStruckPct = 25, kMireShotPct = 30;
// A rider among trees: his blows this much weaker, and he is struck this much harder (by anyone).
constexpr int32_t kWoodsHorseBlowPct = 25, kWoodsHorseStruckPct = 25;
// The high ground in a melee: for each 0.01 of grade between the two, 3% more striking down (at most kHighMaxPct) and
// 3% less striking up (at most kLowMaxPct). A 1 in 8 slope is the whole of it. (2%, +30 and -20 before.)
constexpr int32_t kHighPctPerGrade = 300, kHighMaxPct = 40, kLowMaxPct = 35;
// A volley from above: 5% more for each metre over the mark beyond the first, at most half again; from below as much
// less, at most kShotLowMaxPct.
constexpr int32_t kShotPctPerMetre = 5, kShotMaxPct = 50, kShotLowMaxPct = 40;
// The men a charge takes in the flank or back are out of order this long (the rider's own: world_combat.cpp).
constexpr int32_t kFlankedDisorder = 4 * kTicksPerSecond;
// A charge's shock in morale points (of 1000, a man breaks under 200): met head on as ever; in the flank; in the back; in
// the back of a man busy with another (broken on the spot unless a hero or veterans steady him). The friends within
// kShoulder of him take kShoulderPct of it.
constexpr int32_t kChargeFront = 150, kChargeFlank = 400, kChargeRear = 600, kChargeRearBusy = 950;
constexpr Fixed kShoulder = Fixed::fromInt(6);
constexpr int32_t kShoulderPct = 50;
// A squad fighting to its front and struck in its flank or back (flankedInMelee): what it does to the nerve of every man of
// it within kFlankedReach of the man struck, and how often (a squad is shaken once in this long, however many blows land).
// By a second body (a squad other than the one he is fighting): the flank attack. By the squad he is fighting, lapping
// round: less (kLapped; before the tactics lab every such blow was the whole 160 or 260 and one at the side of a busy man
// counted as his back, so two blows aside broke a squad of six whatever its shape; docs/BALANCE.md).
constexpr int32_t kFlankedSquad = 250, kRearSquad = 400, kLappedFlank = 100, kLappedRear = 180;
constexpr Fixed kFlankedReach = Fixed::fromInt(12);
constexpr uint32_t kFlankedEvery = 3 * kTicksPerSecond;
// A wedge's blow on a single rank (brokenThrough): the man struck is out of his order this long, and what it does to the
// nerve of his squad within kFlankedReach.
constexpr int32_t kBrokenThrough = 5 * kTicksPerSecond, kPiercedSquad = 300;
// Support: an idle man looks this far for a friend who is fighting, every kSupportLook ticks (each man on his own
// tick), and gives the foe up beyond kSupportLeash.
constexpr Fixed kSupportReach = Fixed::fromInt(40), kSupportLeash = Fixed::fromInt(60);
constexpr int32_t kSupportLook = 10;
// A broken friend struck within this long by a foe within this of him is being cut down: he is helped as a friend fighting is.
constexpr uint32_t kCutDownTicks = 2 * kTicksPerSecond;
constexpr Fixed kCutDownReach = Fixed::fromInt(8);
// A man turned back from a rout is with his squad again within this of its middle; with none of it standing he goes back
// to where it stood only if no foe is within kRallyBackClear of that ground.
constexpr Fixed kRallyBackNear = Fixed::fromInt(8), kRallyBackClear = Fixed::fromInt(25);
// A man holding meets a foe within this of his reach, and no farther.
constexpr Fixed kHoldStride = Fixed::fromInt(3);
// ... and a foe who is fighting a squad-mate within this of him (holdsBy).
constexpr Fixed kHoldBy = Fixed::fromInt(7);
// Horse coming to help swing round: to a place this far out to the side of the foe and this far behind him, then in.
constexpr Fixed kFlankOut = Fixed::fromInt(12), kFlankBehind = Fixed::fromInt(5), kFlankArrive = Fixed::fromInt(5);
// A man come to help (or to meet a foe on his own) stops this short of the water's edge.
constexpr Fixed kBankProbe = Fixed::fromRatio(3, 2);
// The Rally: how far the lord's order carries, the morale it leaves a broken man with (well clear of wavering: he comes
// back to a fight, and must not break again at the first blow) and lifts a shaken one by.
constexpr int32_t kRallyLift = 400, kRalliedMorale = 800;

bool isHero(const Unit& u) { return u.stats.type == static_cast<uint8_t>(UnitType::Hero); }

}  // namespace

bool World::wading(const Unit& u) const {
    if (!config_.region || !u.alive() || u.inAir()) return false;
    if (groundAt(u.pos.x, u.pos.y) != Ground::Shallows) return false;
    // (Giants and their like wade as they walk.)
    return !familiarGround(u.stats.gait, Ground::Shallows);
}

bool World::miry(const Unit& u, const Vec3& at) const {
    if (!config_.region || u.inAir()) return false;
    const Ground g = groundAt(at.x, at.y);
    return (g == Ground::Swamp || g == Ground::Mud) && !familiarGround(u.stats.gait, g);
}

int32_t World::slopeBetween(const Unit& a, const Unit& b) {
    if (a.inAir() || b.inAir()) return 0;
    return std::min(slopePct(a.stats), slopePct(b.stats));
}

Fixed World::heightOver(const Unit& shooter, Fixed from, const Vec3& mark) const {
    // How far a missile's start stands over its mark, as high ground: a flier's height is not ground. A shooter in the air is
    // reckoned from the surface under him, and a mark more than kAloft over the surface under it (a flier's chest) from
    // that surface.
    constexpr Fixed kAloft = Fixed::fromInt(4), kChest = Fixed::one();
    if (shooter.inAir()) from = surfaceBelow(shooter.pos.x, shooter.pos.y, shooter.pos.z) + (from - shooter.pos.z);
    Fixed to = mark.z;
    if (const Fixed under = surfaceBelow(mark.x, mark.y, mark.z); to - under > kAloft) to = under + kChest;
    return from - to;
}

int32_t World::positionPct(const Unit& u, const Unit& enemy, Fixed dist, Fixed dz) const {
    int32_t pct = 0;
    const Footing mine = footing(u), his = footing(enemy);
    if (mine == Footing::Ford) pct -= kWadeBlowPct;
    else if (mine == Footing::Mire) pct -= kMireBlowPct;
    else if (his == Footing::Ford) pct += kWadeStruckPct;
    else if (his == Footing::Mire) pct += kMireStruckPct;
    // Horse among trees: no room to swing or to turn.
    if (mine == Footing::Woods && u.stats.mounted) pct -= kWoodsHorseBlowPct;
    if (his == Footing::Woods && enemy.stats.mounted) pct += kWoodsHorseStruckPct;
    // The slope between them: as much as it is to the one of them it is least to (nothing to a flier or to those who
    // strike at him; a rider's share to a rider and to those who strike at him: units.h slopePct).
    if (const int32_t share = slopeBetween(u, enemy); dist > Fixed::zero() && share > 0) {
        const int32_t grade = static_cast<int32_t>((-dz * kHighPctPerGrade / dist).floorToInt());
        pct += std::clamp(grade, -kLowMaxPct, kHighMaxPct) * share / 100;
    }
    return pct;
}

int32_t World::heightShotPct(Fixed above) {
    if (above < Fixed::zero()) return 100 - std::clamp(static_cast<int32_t>(((-above - Fixed::one()) * kShotPctPerMetre).floorToInt()), 0, kShotLowMaxPct);
    return 100 + std::clamp(static_cast<int32_t>(((above - Fixed::one()) * kShotPctPerMetre).floorToInt()), 0, kShotMaxPct);
}

int32_t World::wadeShotPct(const Unit& mark) const {
    const Footing f = footing(mark);
    return f == Footing::Ford ? 100 + kWadeShotPct : f == Footing::Mire ? 100 + kMireShotPct : 100;
}

int32_t World::loosePct(const Unit& shooter) const { return wading(shooter) ? 100 - kWadeLoosePct : 100; }

bool World::standsIdle(const Unit& u) {
    return u.alive() && !u.routed && !u.hold && !hasOrder(u) && u.queue.empty() && !u.engaged && u.foe == kNoEntity && u.support == kNoEntity &&
           u.reloadRemaining == 0 && !u.stationed;
}

void World::chargeShock(Unit& enemy, HitSide side, bool busy) {
    int32_t shock = side == HitSide::Front ? kChargeFront : side == HitSide::Flank ? kChargeFlank : busy ? kChargeRearBusy : kChargeRear;
    const bool stood = !enemy.routed && enemy.morale >= kMoraleBreak;
    if (side != HitSide::Front) shock = shock * (100 + formFlankShockPct(enemy)) / 100;  // (a line and a wedge have weak flanks)
    shakeMorale(enemy, shock, side != HitSide::Front);
    if (side == HitSide::Front) return;
    enemy.flankTick = tick_ + 1;
    disorder(enemy, kFlankedDisorder);
    // The friends at his shoulder see it come in behind them.
    nearby(enemy.pos.x, enemy.pos.y, kShoulder, [&](uint32_t i) {
        Unit& o = units_[i];
        if (o.owner != enemy.owner || o.id == enemy.id || !o.alive() || o.inAir()) return;
        if ((o.pos - enemy.pos).flat().lengthSq() >= kShoulder * kShoulder) return;
        shakeMorale(o, shock * kShoulderPct / 100, true);
        disorder(o, kFlankedDisorder);
    });
    if (!enemy.alive()) return;
    tell(stood && enemy.morale < kMoraleBreak ? TacticEvent::Kind::Broken : side == HitSide::Rear ? TacticEvent::Kind::Rear : TacticEvent::Kind::Flanked, enemy);
}

Unit* World::supportFoe(Unit& u) {
    const auto none = [&]() -> Unit* {
        u.support = kNoEntity;
        return nullptr;
    };
    // Not a man told to hold, a garrison at its station, a lord, a healer (seekWounded), a scavenger or an engine. A bowman
    // goes too: to where he can shoot the foe pressing his friend (support).
    const bool shooter = missileTroop(u.stats);
    if (u.hold || keepsRing(u) || u.stationed || u.guard != kNoEntity || isHero(u) || (u.stats.melee.damage <= 0 && !shooter) || u.stats.gait == Gait::Wheeled || u.stats.healing.amount > 0 ||
        u.stats.scavenge.sight > Fixed::zero() || (shooter && u.stats.ranged.autoRange <= Fixed::zero()))
        return none();
    if ((tick_ + u.id) % kSupportLook == 0) {
        u.support = kNoEntity;
        // Nobody comes down off a wall-walk to it, and a gate's keepers keep their gate.
        if (WalkSpot spot; walkSpot(u.pos, spot)) return nullptr;
        if (gateKeeper(u)) return nullptr;
        Fixed best = kSupportLeash * kSupportLeash;
        nearby(u.pos.x, u.pos.y, kSupportReach, [&](uint32_t i) {
            const Unit& o = units_[i];
            // (A dwarf or a wizard with a foe closing on him is a friend to go to, though he strikes no blow: World::shyAway.)
            // A broken friend with a blade at his back this moment is one too: men ridden down are not left to it. And a
            // friend who is struck and fights nobody (a bowman at his bow with a rider among his squad: sixty bowmen were
            // ridden down with their own foot standing fifteen metres behind them).
            // (His `foe` may be the mark he is shooting at, fifty metres off: the man who struck him is the one.)
            const bool cutDown = (o.routed || o.foe != o.struckBy) && o.struckBy != kNoEntity && tick_ - o.struckTick <= kCutDownTicks;
            const EntityId against = cutDown ? o.struckBy : o.foe != kNoEntity ? o.foe : o.menacedBy;
            if (o.owner != u.owner || o.id == u.id || !o.alive() || (o.routed && !cutDown) || against == kNoEntity) return;
            if ((o.pos - u.pos).flat().lengthSq() > kSupportReach * kSupportReach) return;
            const Unit* f = findUnit(against);
            if (f == nullptr || !f->alive() || f->inAir() || f->owner == u.owner || f->fleeing()) return;
            if (cutDown && (f->pos - o.pos).flat().lengthSq() > kCutDownReach * kCutDownReach) {
                // (An arrow in his back is not a blade: the man he fights, if any, as before.)
                if (o.routed || o.foe == kNoEntity) return;
                f = findUnit(o.foe);
                if (f == nullptr || !f->alive() || f->inAir() || f->owner == u.owner || f->fleeing()) return;
            }
            // Posted: only against a foe within his post's tether, or one who has this friend in the flank or back.
            if (u.posted && !withinTether(u, *f) && !(o.flankShock != 0 && tick_ + 1 - o.flankShock < kFlankedEvery)) return;
            const Fixed d = (f->pos - u.pos).flat().lengthSq();
            if (d < best || (d == best && f->id < u.support)) {
                best = d;
                u.support = f->id;
            }
        });
    }
    if (u.support == kNoEntity) return nullptr;
    Unit* f = mutableUnit(u.support);
    if (f == nullptr || !f->alive() || f->inAir() || f->owner == u.owner || f->fleeing()) return none();
    if ((f->pos - u.pos).flat().lengthSq() > kSupportLeash * kSupportLeash || shutGateBetween(u, f->pos)) return none();
    // Posted, he keeps his ground: he helps against a foe who is within the tether of it (a bowman shoots from it anyway),
    // or against one who has a friend of his in the flank or back this moment (the line closes on a flank attack).
    if (u.posted && !withinTether(u, *f)) {
        const Unit* friendly = f->foe != kNoEntity ? findUnit(f->foe) : nullptr;
        const bool flanked = friendly != nullptr && friendly->owner == u.owner && friendly->flankShock != 0 && tick_ + 1 - friendly->flankShock < kFlankedEvery;
        if (!flanked) return none();
    }
    return f;
}

bool World::withinHold(const Unit& u, const Unit& foe) const {
    const Fixed gap = (foe.pos - u.pos).flat().length() - u.stats.radius - foe.stats.radius;
    return gap <= u.stats.melee.reach + kHoldStride;
}

void World::brokenThrough(Unit& struck) {
    disorder(struck, kBrokenThrough);
    // His squad sees its rank pierced (once in kFlankedEvery, with the flank's own shock: flankedInMelee).
    if (!struck.alive() || struck.squad == 0 || (struck.flankShock != 0 && tick_ + 1 - struck.flankShock < kFlankedEvery)) return;
    nearby(struck.pos.x, struck.pos.y, kFlankedReach, [&](uint32_t i) {
        Unit& o = units_[i];
        if (o.owner != struck.owner || o.squad != struck.squad || !o.alive() || (o.pos - struck.pos).flat().lengthSq() >= kFlankedReach * kFlankedReach) return;
        o.flankShock = tick_ + 1;
        shakeMorale(o, o.id == struck.id ? kPiercedSquad : kPiercedSquad * 3 / 4);
    });
}

bool World::holdsBy(const Unit& u, const Unit& foe) const {
    if (u.squad == 0 || foe.foe == kNoEntity) return false;
    const Unit* mate = findUnit(foe.foe);
    return mate != nullptr && mate->alive() && mate->owner == u.owner && mate->squad == u.squad && (mate->pos - u.pos).flat().lengthSq() <= kHoldBy * kHoldBy;
}

bool World::takenAside(const Unit& struck, const Unit& by, const Vec3& dir, HitSide& side) const {
    // By where the bodies stand, not by how one man has turned. His squad's line: from him to its man farthest from him
    // (within kFlankedReach). The first body: the foes of other squads than `by`'s that its men near him are fighting.
    // `by`'s squad (its men about him) is then before the line with the first body (no flank attack: a squad fighting
    // beside another and lapping the line's end is still at its front), behind it (the back), or off its end (the flank).
    (void)dir;
    if (struck.squad == 0) return false;
    Vec3 far = struck.pos, first;
    Fixed farSq;
    int32_t firstN = 0, matesN = 0;
    constexpr int32_t kMates = 32;
    Vec3 mates[kMates];
    nearby(struck.pos.x, struck.pos.y, kFlankedReach, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (o.id == struck.id || o.owner != struck.owner || o.squad != struck.squad || !o.alive() || o.routed) return;
        const Fixed d = (o.pos - struck.pos).flat().lengthSq();
        if (d >= kFlankedReach * kFlankedReach) return;
        if (matesN < kMates) mates[matesN++] = (o.pos - struck.pos).flat();
        if (d > farSq) farSq = d, far = o.pos;
        const Unit* f = o.foe != kNoEntity ? findUnit(o.foe) : nullptr;
        if (f == nullptr || !f->alive() || f->owner == struck.owner || (f->owner == by.owner && f->squad == by.squad)) return;
        first += f->pos;
        ++firstN;
    });
    if (firstN == 0 || farSq == Fixed::zero()) return false;
    Vec3 middle = by.pos;
    int32_t n = 1;
    if (by.squad != 0)
        nearby(by.pos.x, by.pos.y, kFlankedReach, [&](uint32_t i) {
            const Unit& o = units_[i];
            if (o.id == by.id || o.owner != by.owner || o.squad != by.squad || !o.alive() || o.routed) return;
            if ((o.pos - by.pos).flat().lengthSq() >= kFlankedReach * kFlankedReach) return;
            middle += o.pos;
            ++n;
        });
    const Vec3 line = (far - struck.pos).flat() / sqrt(farSq);
    const Vec3 across{-line.y, line.x, Fixed::zero()};
    const Vec3 theirs = (middle / Fixed::fromInt(n) - struck.pos).flat(), firsts = (first / Fixed::fromInt(firstN) - struck.pos).flat();
    // The line's ends as he sees them (his squad's men near him, along it), a metre's grace: off an end is the flank.
    Fixed lo, hi;
    for (int32_t k = 0; k < matesN; ++k) lo = min(lo, mates[k].dot(line)), hi = max(hi, mates[k].dot(line));
    const Fixed along = theirs.dot(line), over = theirs.dot(across), firstOver = firsts.dot(across);
    if (along < lo - Fixed::one() || along > hi + Fixed::one()) {
        side = HitSide::Flank;
        return true;
    }
    if ((over > Fixed::zero()) == (firstOver > Fixed::zero())) return false;  // before the line, with the first body
    side = HitSide::Rear;
    return true;
}

void World::flankedInMelee(Unit& struck, HitSide side, bool second) {
    // (Men who face out all round, a square or a circle, are fighting on no one front that a second body could come in beside.)
    if (allRound(struck)) return;
    if (!struck.alive() || struck.squad == 0 || (struck.flankShock != 0 && tick_ + 1 - struck.flankShock < kFlankedEvery)) return;
    // `second`: a second body come in at the flank or back of the front his squad is fighting on (takenAside): the flank
    // attack proper. Else it is the squad he is fighting, lapping round his end: the lesser thing.
    const int32_t base = side == HitSide::Rear ? (second ? kRearSquad : kLappedRear) : (second ? kFlankedSquad : kLappedFlank);
    const int32_t shock = base * (100 + formFlankShockPct(struck)) / 100;
    // Taken by a second body while he fights the first, he is out of his order (no rank covers him, nor he his neighbour):
    // a line is rolled up from the man the flankers reach.
    nearby(struck.pos.x, struck.pos.y, kFlankedReach, [&](uint32_t i) {
        Unit& o = units_[i];
        if (o.owner != struck.owner || o.squad != struck.squad || !o.alive() || (o.pos - struck.pos).flat().lengthSq() >= kFlankedReach * kFlankedReach) return;
        o.flankShock = tick_ + 1;
        o.flankTick = tick_ + 1;
        shakeMorale(o, o.id == struck.id ? shock : shock * 3 / 4, second);
        // Taken by a second body while it fights the first, the squad about the man struck is out of its order (no rank
        // covers a man, nor he his neighbour): a line is rolled up from where the flankers reach it.
        if (second) disorder(o, kFlankedDisorder);
    });
    if (struck.alive()) tell(side == HitSide::Rear ? TacticEvent::Kind::Rear : TacticEvent::Kind::Flanked, struck);
}

bool World::kite(Unit& u) {
    constexpr Fixed kKiteReach = Fixed::fromInt(12), kKiteLeash = Fixed::fromInt(15), kKitePace = Fixed::fromRatio(3, 4);
    // (Not among trees: there is no falling back in order through a wood, and no seeing the foe to loose at him as he goes.)
    if (!armed(u) || u.hold || u.holdFire || u.stats.ranged.autoRange <= Fixed::zero() || u.reloadRemaining == 0 || u.stats.mounted || inWoods(u)) return false;
    const Unit* near = nullptr;
    Fixed best = kKiteReach * kKiteReach;
    nearbyNotOf(u.owner, u.pos.x, u.pos.y, kKiteReach, [&](uint32_t i) {
        const Unit& o = units_[i];
        // (From foot no faster than himself: a man as quick gains on him only while he draws; a quicker one rides him down.)
        if (!o.alive() || o.routed || o.inAir() || o.stats.melee.damage <= 0 || o.stats.moveSpeed > u.stats.moveSpeed) return;
        const Fixed d = (o.pos - u.pos).flat().lengthSq();
        if (d < best) best = d, near = &o;
    });
    if (near == nullptr) return false;
    const Vec3 away = (u.pos - near->pos).flat();
    const Fixed len = away.length();
    if (len == Fixed::zero()) return false;
    const Vec3 to = u.pos + away / len * u.stats.moveSpeed;
    if (u.posted && (to - u.postAt).flat().lengthSq() > kKiteLeash * kKiteLeash) return false;
    if (!standable(to) || isWater(to.x, to.y)) return false;
    walk(u, to, kKitePace);  // (backing away with his eye on them: slower than a march, so even slow foot gain on him)
    u.facing = -away / len;  // (looking at them, to loose again)
    return true;
}

bool World::closeToShoot(Unit& u) {
    if (!u.posted || u.hold || u.stats.ranged.autoRange <= Fixed::zero() || u.stats.mounted) return false;
    const Fixed reach = autoReach(u);
    const Unit* foe = nearestEnemy(u, reach + kPostLeash);
    if (foe == nullptr || foe->routed) return false;
    const Vec3 to = (foe->pos - u.pos).flat();
    const Fixed dist = to.length();
    if (dist <= reach * 19 / 20 || dist == Fixed::zero()) return false;
    // (Only if he can come within a bowshot of him on his leash: else he went to the end of it and turned back, over and over.)
    if ((foe->pos - u.postAt).flat().length() > reach * 9 / 10 + kPostLeash) return false;
    const Vec3 step = u.pos + to / dist * min(dist - reach * 9 / 10, u.stats.moveSpeed);
    if ((step - u.postAt).flat().lengthSq() > kPostLeash * kPostLeash || isWater(step.x, step.y) || !standable(step)) return false;
    walk(u, step);
    return true;
}

bool World::bladeFirst(const Unit& u, const Unit& foe) {
    // Bottle or blade. A rider with a blade rides his man down: the one bottle of oil he carries is thrown at an engine he
    // is ordered at, at the ground, the gate or the timber he is ordered to throw it at, and by a sortie at its mark
    // (world_sortie.cpp); never of his own accord (keepsBottle: with one bottle ever, it is the player's to spend), and
    // never instead of a charge. And any man whose store of missiles is spent has his blade.
    if (u.stats.melee.damage <= 0) return false;
    return !armed(u) || (!missileTroop(u.stats) && foe.stats.gait != Gait::Wheeled);
}

bool World::keepsBottle(const Unit& u) { return u.stats.ranged.kind == ProjectileKind::Molotov && u.stats.ranged.muzzleSpeed > Fixed::zero() && !missileTroop(u.stats); }

bool World::shootsInstead(const Unit& u, const Unit& foe) const {
    return armed(u) && !u.holdFire && u.stats.ranged.autoRange > Fixed::zero() && !withinHold(u, foe) && !bladeFirst(u, foe);
}

void World::support(Unit& u, Unit& foe) {
    // A bowman: up to a good bowshot of the foe pressing his friend, never into the water, and no nearer; then he looses
    // on his own (shootNearby).
    if (missileTroop(u.stats)) {
        const Vec3 to = (foe.pos - u.pos).flat();
        const Fixed dist = to.length(), keep = autoReach(u) * 4 / 5;
        if (dist <= keep || dist == Fixed::zero()) return;
        const Vec3 step = u.pos + to / dist * kBankProbe;
        if (isWater(step.x, step.y) && !isWater(u.pos.x, u.pos.y)) return;
        walk(u, u.pos + to / dist * min(dist - keep, u.stats.moveSpeed));
        return;
    }
    if (braceFor(u, foe)) return;
    // Horse sent by a commander (Command::Answer) does not ride in at the front: round to the side of the man his friend is
    // fighting, then in at his flank. Of himself a rider goes straight in: the flank is the commander's.
    const Unit* busyWith = u.stats.mounted && u.helpFlank && foe.foe != kNoEntity ? findUnit(foe.foe) : nullptr;
    if (busyWith != nullptr && busyWith->alive() && busyWith->owner == u.owner && busyWith->id != u.id) {
        const Vec3 along = (foe.pos - busyWith->pos).flat();  // from the friend to the foe
        const Fixed len = along.length();
        const Vec3 rel = (u.pos - foe.pos).flat();
        // Still on his friend's side of the foe: out to the wing first.
        if (len > Fixed::zero() && rel.dot(along) < Fixed::zero() && rel.lengthSq() > kFlankArrive * kFlankArrive * 4) {
            const Vec3 axis = along / len;
            const Vec3 side{-axis.y, axis.x, Fixed::zero()};
            const Vec3 wing = foe.pos + side * (rel.dot(side) >= Fixed::zero() ? kFlankOut : -kFlankOut) + axis * kFlankBehind;
            if ((wing - u.pos).flat().lengthSq() > kFlankArrive * kFlankArrive && standable(wing)) {
                walk(u, wing);
                return;
            }
        }
    }
    // On his own he does not wade in after a foe, nor step off firm ground into mud or swamp to meet him: he keeps the good
    // ground and lets him come (an order takes him across).
    const Vec3 to = (foe.pos - u.pos).flat();
    const Fixed dist = to.length();
    if (dist - u.stats.radius - foe.stats.radius > u.stats.melee.reach && !isWater(u.pos.x, u.pos.y)) {
        const Vec3 step = u.pos + to / dist * kBankProbe;
        if (isWater(step.x, step.y) || (footing(u) == Footing::Firm && miry(u, step))) {
            turnToward(u, to / dist);
            return;
        }
    }
    fight(u, foe);
}

int32_t World::recoveryGain(const Unit& u, int32_t friends, bool heroLeads, bool lordClose) const {
    // A base, more with a hero leading (within his reach), more for each friend near (up to six), and half his steadiness.
    constexpr int32_t kRecoverBase = 15, kRecoverHero = 15, kRecoverPerFriend = 2, kRecoverFriendsMax = 6, kVetRecoverPct = 25;
    int32_t gain = kRecoverBase + (heroLeads ? kRecoverHero : 0) + std::min(std::max(friends - 1, 0), kRecoverFriendsMax) * kRecoverPerFriend + u.steady / 2;
    // A broken man with his lord close by comes back in half the time.
    if (u.routed && lordClose) gain *= 2;
    return gain * (100 + kVetRecoverPct * veteranSteps(u)) / 100;
}

int32_t World::rallyTicks(const Unit& u) const {
    // (As updateMorale's census reckons it: world_morale.cpp.)
    constexpr int32_t kCensusTicks = 10, kCalmTicks = 2 * kTicksPerSecond;
    constexpr Fixed kCensusReach = Fixed::fromInt(15);
    if (!u.alive() || !u.routed) return 0;
    if (sideBroken(u.owner)) return -1;
    const Fixed safe = safeReach(u);
    int32_t friends = 1, foes = 0;
    bool lead = false, close = false, pressed = false;
    nearby(u.pos.x, u.pos.y, kLeadReach, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (!o.alive() || o.id == u.id) return;
        const Fixed d2 = (o.pos - u.pos).flat().lengthSq();
        if (o.owner == u.owner && isHero(o)) {
            lead = lead || d2 < kLeadReach * kLeadReach;
            close = close || d2 < kRallyLordReach * kRallyLordReach;
        }
        if (o.owner != u.owner && d2 <= safe * safe) pressed = true;
        if (d2 < kCensusReach * kCensusReach) (o.owner == u.owner ? friends : foes) += 1;
    });
    if (pressed || foes > friends) return -1;
    const int32_t need = std::max(0, rallyMorale(u) - u.morale);
    const int32_t gain = std::max(1, recoveryGain(u, friends, lead, close));
    return std::max(0, kCalmTicks - u.calmTicks) + (need + gain - 1) / gain * kCensusTicks + 1;
}

const Unit* World::lordToFallBackOn(const Unit& u) const {
    if (sideBroken(u.owner)) return nullptr;
    const Unit* lord = nullptr;
    Fixed best = kFallBackReach * kFallBackReach;
    for (const Unit& o : units_) {
        if (o.owner != u.owner || !o.alive() || !isHero(o) || o.routed || o.inAir() || o.id == u.id) continue;
        const Fixed d = (o.pos - u.pos).flat().lengthSq();
        if (d < best) best = d, lord = &o;
    }
    return lord;
}

bool World::fallBackOnLord(Unit& u) {
    const Unit* lord = lordToFallBackOn(u);
    if (lord == nullptr || (lord->pos - u.pos).flat().lengthSq() <= kFallBackNear * kFallBackNear) return false;
    const Vec3 from = u.pos;
    walk(u, lord->pos);
    return (u.pos - from).flat().lengthSq() != Fixed::zero();
}

bool World::lordKeepsUp(Unit& u) {
    if (!isHero(u) || u.routed || u.hold || u.posted || u.stationed || u.occupying || u.guard != kNoEntity || hasOrder(u) || !u.queue.empty() || u.inAir() ||
        u.engaged || u.foe != kNoEntity || sideBroken(u.owner))
        return false;
    Vec3 sum;
    int32_t n = 0;
    for (const Unit& o : units_) {
        if (o.owner != u.owner || !o.alive() || o.routed || o.inAir() || isHero(o) || o.stats.mounted || missileTroop(o.stats) || o.stats.melee.damage <= 0 ||
            o.stats.gait == Gait::Wheeled || o.stationed || o.occupying)
            continue;
        if ((o.pos - u.pos).flat().lengthSq() > kFallBackReach * kFallBackReach) continue;
        sum += o.pos, ++n;
    }
    if (n == 0) return false;
    const Vec3 middle = sum / Fixed::fromInt(n);
    const Vec3 to = (middle - u.pos).flat();
    const Fixed far = to.length();
    if (far <= kLordKeep + Fixed::fromInt(5)) return false;
    const Vec3 step = u.pos + to / far * min(far - kLordKeep, u.stats.moveSpeed);
    if (isWater(step.x, step.y) || !standable(step)) return false;
    // (Not at a town: a garrison at its stations within his reach, his or the foe's, is a siege, not a line. Walked up
    // to the battery, the lord of a besieger who gave no order drew the walls' men out and took the courtyard; a keeper's
    // lord walked out into the horseshoe of his own gate.)
    bool walls = false;
    nearby(u.pos.x, u.pos.y, kFallBackReach, [&](uint32_t i) { walls = walls || (units_[i].alive() && units_[i].stationed); });
    if (walls) return false;
    bool near = false;
    nearbyNotOf(u.owner, step.x, step.y, kLordClear, [&](uint32_t i) {
        const Unit& o = units_[i];
        near = near || (o.alive() && !o.routed && !o.inAir() && (o.pos - step).flat().lengthSq() <= kLordClear * kLordClear);
    });
    if (near) return false;
    walk(u, step);
    return true;
}

bool World::returnFromRout(Unit& u) {
    // The men of his squad who stand (not broken, not on their own way back): their middle is the squad's place.
    Vec3 sum;
    int32_t n = 0;
    if (u.squad != 0)
        for (const Unit& o : units_)
            if (o.alive() && o.owner == u.owner && o.squad == u.squad && o.id != u.id && !o.routed && !o.rallyBack) sum += o.pos, ++n;
    const Vec3 place = n > 0 ? sum / Fixed::fromInt(n) : u.brokeAt;
    const Fixed near = n > 0 ? kRallyBackNear : Fixed::fromInt(3);
    if ((place - u.pos).flat().lengthSq() <= near * near) {
        u.rallyBack = u.tossed = false;
        return false;
    }
    if (n == 0 && !u.tossed) {
        // Nobody of his squad stands: back to where it stood, unless the foe holds that ground now.
        bool held = false;
        nearbyNotOf(u.owner, place.x, place.y, kRallyBackClear, [&](uint32_t i) {
            const Unit& o = units_[i];
            held = held || (o.alive() && !o.routed && !o.inAir() && (o.pos - place).flat().lengthSq() <= kRallyBackClear * kRallyBackClear);
        });
        if (held) return false;  // (he waits by his lord; he looks again at every step)
    }
    const Vec3 from = u.pos;
    walk(u, place);
    return (u.pos - from).flat().lengthSq() != Fixed::zero();
}

bool World::canRally(const Unit& lord) const {
    return lord.alive() && isHero(lord) && !lord.routed && !lord.inAir() && lord.rallyCooldown == 0 && !sideBroken(lord.owner);
}

int32_t World::rallyHeard(const Unit& lord) const {
    int32_t heard = 0;
    nearby(lord.pos.x, lord.pos.y, kRallyEarshot, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (o.owner == lord.owner && o.alive() && o.routed && (o.pos - lord.pos).flat().lengthSq() < kRallyEarshot * kRallyEarshot) ++heard;
    });
    return heard;
}

void World::orderRally(Unit& lord) {
    if (!canRally(lord)) return;
    RallyCall call{lord.id, lord.owner, lord.pos, RallyCall::Kind::Order, 0, 0};
    nearby(lord.pos.x, lord.pos.y, kRallyEarshot, [&](uint32_t i) {
        Unit& o = units_[i];
        if (o.owner != lord.owner || o.id == lord.id || !o.alive() || o.stats.moraleShockPct == 0) return;
        if ((o.pos - lord.pos).flat().lengthSq() >= kRallyEarshot * kRallyEarshot) return;
        if (o.routed) {
            o.routed = false;
            o.cornered = false;
            o.rallyBack = !o.posted;
            o.morale = std::max(o.morale, kRalliedMorale);
            ++call.rallied;
            ++call.heard;
        } else if (o.morale < kMoraleFull) {
            o.morale = std::min(kMoraleFull, o.morale + kRallyLift);
            ++call.heard;
        }
    });
    lord.rallyCooldown = kRallyCooldownTicks;
    rallyCalls_.push_back(call);
}

}  // namespace illyria::sim
