// Calls for help, and answers (docs/BALANCE.md, "Land, formations, calls").
// - A squad in trouble calls: outnumbered in its melee, struck in the flank or back, wavering, under missiles it cannot
//   answer, or its lord fallen beside it. No sooner than kCallAgainTicks after its last, and one call a side every
//   kSideCallGap, so that it is not noise.
// - The nearest squad of its side that is free (no order, nobody to fight, not holding) answers, by its kind: foot to the
//   caller's side, horse round to the flank of the foe pressing him, bowmen to a bowshot of that foe. The answer is a
//   march of the squad's own (Unit::helping), not an order: any order ends it. Command::Answer sets the same march by hand
//   (the computer's squads, which always have an order, answer so).
// - With no call at all a man with no order still helps (World::supportFoe): here are the parts of that which are not
//   a melee: pikes that stand to receive horse, healers who go to the wounded.
// All of it from the men's own state, Fixed and integers only, the same for every side and for Skirmish and Conquest.
#include <algorithm>
#include <map>
#include <tuple>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

constexpr uint32_t kCallLook = kTicksPerSecond;          // squads are looked over once a second
constexpr uint32_t kSideCallGap = 4 * kTicksPerSecond;   // a side's calls are this far apart at least
// ... its calls about a blade (flanked, outnumbered, wavering, hunted, the lord down) this far apart, and not held up by
// a call about arrows. (One gap of 4 s for every call: a line of four squads struck together got one call out in four
// seconds, a squad shot at took the turn of a squad flanked, and the line broke in ten with its reserve unasked.)
constexpr uint32_t kSideBladeGap = 2 * kTicksPerSecond;
constexpr uint32_t kRecent = 3 * kTicksPerSecond;        // "lately" struck in the flank, or shot
// How far a free squad comes from: foot, bowmen, horse (and anything as quick).
// (70, 90 and 160 at first, with horse riding for the flank of themselves: an army nobody commanded then fought as well
// as one that was commanded. Of itself a squad reacts to what is near; the reach and the flank are the commander's.)
constexpr Fixed kFootAnswer = Fixed::fromInt(50), kBowAnswer = Fixed::fromInt(60), kHorseAnswer = Fixed::fromInt(100);
constexpr int64_t kWordFarthest = 200;                   // ... and at most this much farther as the fight goes on
constexpr Fixed kPressReach = Fixed::fromInt(10);        // friends and foes within this of a man fighting are his melee
constexpr Fixed kFoeNear = Fixed::fromInt(30);           // the foe pressing a caller is looked for this far from him
// Horse answering ride for a place this far out to the side of the foe and this far behind him (then in: World::support).
constexpr Fixed kWingOut = Fixed::fromInt(24), kWingBehind = Fixed::fromInt(10);
constexpr uint32_t kWingReplan = 2 * kTicksPerSecond;
constexpr uint32_t kAnswerLong = 60 * kTicksPerSecond;   // an answer not there by then is given up
// Horse at the gallop behind a man braced for it: seen within this, when it is all but on him (to face about takes 1.5 s).
constexpr Fixed kHeardBehind = Fixed::fromInt(5), kVeteranHeard = Fixed::fromInt(2);
// Pikes stand to receive horse coming faster than this.
constexpr Fixed kGallop = Fixed::fromRatio(5, 2);
constexpr Fixed kWoundedReach = Fixed::fromInt(40);
constexpr Fixed kShootersWithin = Fixed::fromInt(110);
constexpr Fixed kBareBows = Fixed::fromInt(25);          // bowmen with no blade of their side within this are bare

bool isHero(const Unit& u) { return u.stats.type == static_cast<uint8_t>(UnitType::Hero); }
bool shooter(const Unit& u) { return missileTroop(u.stats); }
bool quick(const Unit& u) { return u.stats.mounted || u.stats.flyAltitude > Fixed::zero(); }
bool recent(uint32_t when, uint32_t now) { return when != 0 && now + 1 - when <= kRecent; }

struct SquadSum {
    int32_t alive = 0, engaged = 0, pressed = 0, shaken = 0, routed = 0, shot = 0, flanked = 0, free = 0, loosing = 0;
    int32_t reserve = 0;  // its men posted with nobody to fight (World::postedReserve)
    Vec3 sum;
    uint32_t called = 0;
    bool calledShot = false;
    EntityId man = kNoEntity, fighter = kNoEntity, freeMan = kNoEntity;
    bool hero = false, shooters = false, quick = false;
    Fixed reach;  // its bows' own reach (shooters)
    EntityId shotBy = kNoEntity;  // who last struck a man of it that a missile has lately struck, and when
    uint32_t shotAt = 0;
    int32_t hunted = 0;  // dwarves and wizards of it with the foe's horse coming, or under arrows (World::hunted)
};

}  // namespace

bool World::freeToAnswer(const Unit& u) const {
    if (!u.alive() || u.routed || u.hold || hasOrder(u) || !u.queue.empty() || u.engaged || u.foe != kNoEntity || u.helping != kNoEntity || u.stationed ||
        u.occupying || u.posted || u.guard != kNoEntity || u.inAir())
        return false;
    // (Nor a dwarf or a wizard: never into the melee of his own accord, World::shyAway.)
    if (isHero(u) || precious(u.stats) || u.stats.gait == Gait::Wheeled || u.stats.scavenge.sight > Fixed::zero() || u.stats.healing.amount > 0) return false;
    return u.stats.melee.damage > 0 || shooter(u);
}

bool World::postedReserve(const Unit& u) const {
    if (!u.posted || keepsRing(u) || !u.alive() || u.routed || u.hold || hasOrder(u) || !u.queue.empty() || u.engaged || u.foe != kNoEntity || u.helping != kNoEntity ||
        u.support != kNoEntity || u.stationed || u.occupying || u.guard != kNoEntity || u.inAir())
        return false;
    // Foot and horse only: a posted bowman answers with his bow, from his post (closeToShoot).
    if (isHero(u) || precious(u.stats) || u.stats.gait == Gait::Wheeled || u.stats.scavenge.sight > Fixed::zero() || u.stats.healing.amount > 0 || shooter(u) ||
        u.stats.melee.damage <= 0)
        return false;
    // Not a man with a foe before his post: that is his own fight coming.
    bool near = false;
    nearbyNotOf(u.owner, u.postAt.x, u.postAt.y, kPostLeash, [&](uint32_t i) {
        const Unit& o = units_[i];
        near = near || (o.alive() && !o.routed && !o.inAir() && (o.pos - u.postAt).flat().lengthSq() <= kPostLeash * kPostLeash);
    });
    return !near;
}

void World::callForHelp() {
    if (tick_ % kCallLook != 0 && heroDeaths_.empty()) return;
    // The squads, in the order of their side and number (a map by key: the same on every machine).
    std::map<std::pair<PlayerId, uint32_t>, SquadSum> squads;
    std::map<PlayerId, uint32_t> sideCalled, sideBlade;  // when each side last called at all, and about a blade
    for (const Unit& u : units_) {
        if (!u.alive() || u.squad == 0) continue;
        SquadSum& s = squads[{u.owner, u.squad}];
        ++s.alive;
        s.sum += u.pos;
        if (u.called >= s.called) s.calledShot = u.calledShot;
        s.called = std::max(s.called, u.called);
        uint32_t& side = sideCalled[u.owner];
        side = std::max(side, u.called);
        if (!u.calledShot) sideBlade[u.owner] = std::max(sideBlade[u.owner], u.called);
        if (s.man == kNoEntity) s.man = u.id;
        s.hero = s.hero || isHero(u);
        s.shooters = s.shooters || shooter(u);
        if (shooter(u)) s.reach = max(s.reach, u.stats.ranged.autoRange);
        s.quick = s.quick || quick(u);
        s.routed += u.routed;
        s.shaken += u.routed || u.wavering();
        s.shot += recent(u.shotTick, tick_);
        if (recent(u.shotTick, tick_) && u.struckBy != kNoEntity && u.struckTick >= s.shotAt) s.shotBy = u.struckBy, s.shotAt = u.struckTick;
        s.flanked += recent(u.flankTick, tick_);
        s.loosing += u.reloadRemaining > 0;
        s.hunted += hunted(u);
        if (freeToAnswer(u) && !gateKeeper(u)) {
            ++s.free;
            if (s.freeMan == kNoEntity) s.freeMan = u.id;
        } else if (postedReserve(u) && !gateKeeper(u)) {
            ++s.reserve;
            if (s.freeMan == kNoEntity) s.freeMan = u.id;
        }
        if (u.engaged || u.foe != kNoEntity) {
            ++s.engaged;
            if (s.fighter == kNoEntity) s.fighter = u.id;
            int32_t friends = 1, foes = 0;
            nearby(u.pos.x, u.pos.y, kPressReach, [&](uint32_t i) {
                const Unit& o = units_[i];
                if (!o.alive() || o.id == u.id || o.routed || o.inAir() || (o.pos - u.pos).flat().lengthSq() >= kPressReach * kPressReach) return;
                (o.owner == u.owner ? friends : foes) += 1;
            });
            s.pressed += foes > friends;
        }
    }
    // The calls about a blade first, then those about arrows.
    for (const bool shotPass : {false, true})
    for (auto& [key, s] : squads) {
        const PlayerId owner = key.first;
        if (s.alive == 0 || s.routed == s.alive || sideBroken(owner)) continue;
        const Vec3 centre = s.sum / Fixed::fromInt(s.alive);
        // Why it calls, the worst first.
        bool trouble = false;
        HelpCall::Why why = HelpCall::Why::Outnumbered;
        for (const HeroDeath& d : heroDeaths_)
            if (d.owner == owner && (d.pos - centre).flat().lengthSq() < kFoeNear * kFoeNear && (s.engaged > 0 || s.shot > 0)) trouble = true, why = HelpCall::Why::HeroDown;
        if (!trouble && tick_ % kCallLook != 0) continue;
        if (!trouble && s.hunted > 0) trouble = true, why = HelpCall::Why::Hunted;
        if (!trouble && s.flanked > 0) trouble = true, why = HelpCall::Why::Flanked;
        if (!trouble && s.engaged > 0 && s.pressed * 2 >= s.engaged) trouble = true, why = HelpCall::Why::Outnumbered;
        if (!trouble && s.shaken * 3 >= s.alive && (s.engaged > 0 || s.shot > 0)) trouble = true, why = HelpCall::Why::Wavering;
        if (!trouble && s.shot >= 2 && s.engaged == 0 && s.loosing == 0) trouble = true, why = HelpCall::Why::Shot;
        if (!trouble) continue;
        // Not noise: the squad has not called lately, nor has its side just now. (A call about arrows does not spend the
        // squad's voice for a blade: a line that called "under arrows" and was struck in the flank five seconds later
        // stood mute for twenty more, and its reserve, 45 m behind it, never heard.)
        const bool shotCall = why == HelpCall::Why::Shot;
        if (shotCall != shotPass) continue;
        if (s.called != 0 && tick_ + 1 - s.called < kCallAgainTicks && !(s.calledShot && !shotCall)) continue;
        if (const uint32_t side = shotCall ? sideCalled[owner] : sideBlade[owner]; side != 0 && tick_ + 1 - side < (shotCall ? kSideCallGap : kSideBladeGap)) continue;
        sideCalled[owner] = tick_ + 1;
        if (!shotCall) sideBlade[owner] = tick_ + 1;
        // The longer the side has been fighting, the farther the word has gone: a metre a second on every reach, so that
        // the far wing comes late (an army nobody commands is slow, and arrives piecemeal) but nobody sits a battle out.
        if (owner < firstCall_.size() && firstCall_[owner] == 0) firstCall_[owner] = tick_ + 1;
        const Fixed word = owner < firstCall_.size() ? Fixed::fromInt(std::min<int64_t>((tick_ + 1 - firstCall_[owner]) / kTicksPerSecond, kWordFarthest)) : Fixed::zero();
        for (Unit& u : units_)
            if (u.alive() && u.owner == owner && u.squad == key.second) u.called = tick_ + 1, u.calledShot = shotCall;
        HelpCall call{s.fighter != kNoEntity ? s.fighter : s.man, owner, key.second, centre, why, 0, kNoEntity, {}};
        // Who answers: the nearest free squad of the side within its kind's reach (horse count nearer: they are there
        // first). Against missiles, horse or bowmen only; to a melee (outnumbered, flanked, wavering, the lord down), foot
        // or horse, and bowmen only when none is free (they go to a bowshot of the foe, never into the press).
        // Under missiles the answer is a bow that is not yet in reach of the shooters: it walks up to shoot back. Horse
        // do not answer arrows of themselves: those that came to stand beside the men shot at were only more men shot
        // at, and those sent straight at the bowmen died on the way or on the foot behind them (the ride at bowmen
        // nobody guards is a commander's: the full stop key, the computer's own answers).
        // A posted squad with nobody to fight answers a melee call from its own part of the line when no free squad can
        // (`reserve`), and goes back to its post after.
        const bool shot = shotCall;
        const Unit* shotBy = shot ? findUnit(s.shotBy) : nullptr;
        if (shotBy != nullptr && (!shotBy->alive() || shotBy->owner == owner || !shooter(*shotBy))) shotBy = nullptr;
        // The bowmen shooting it stand bare: no blade of their side within kBareBows of the one who shot last.
        bool bare = false;
        if (shotBy != nullptr) {
            bare = true;
            nearbyNotOf(owner, shotBy->pos.x, shotBy->pos.y, kBareBows, [&](uint32_t i) {
                const Unit& o = units_[i];
                if (o.owner != shotBy->owner || !o.alive() || o.routed || o.inAir() || shooter(o) || o.stats.melee.damage <= 0 || o.stats.gait == Gait::Wheeled) return;
                bare = bare && (o.pos - shotBy->pos).flat().lengthSq() > kBareBows * kBareBows;
            });
        }
        const auto pick = [&](bool shot, bool bowsToo, bool reserve) {
            const SquadSum* best = nullptr;
            uint32_t bestSquad = 0;
            Fixed bestScore;
            for (const auto& [k2, t] : squads) {
                const int32_t ready = reserve ? t.reserve : t.free;
                if (k2.first != owner || k2.second == key.second || t.hero || ready == 0 || ready * 2 < t.alive) continue;
                if (shot && !t.shooters) continue;
                // (Bowmen with the shooters in their reach already are shooting back.)
                if (shot && t.shooters && shotBy != nullptr && (t.sum / Fixed::fromInt(t.alive) - shotBy->pos).flat().length() <= t.reach) continue;
                if (!shot && t.shooters && !bowsToo) continue;
                const Fixed dist = (t.sum / Fixed::fromInt(t.alive) - centre).flat().length();
                if (dist > (reserve ? (t.quick ? kHorseAnswer : kPostAnswer) : (t.quick ? kHorseAnswer : t.shooters ? kBowAnswer : kFootAnswer) + word)) continue;
                const Fixed score = t.quick ? dist / 2 : dist;
                if (best == nullptr || score < bestScore) best = &t, bestScore = score, bestSquad = k2.second;
            }
            return std::pair{best, bestSquad};
        };
        // Under arrows: free bowmen. To a melee: free foot or horse, then a posted squad, then free bowmen.
        // Under arrows from bowmen nobody guards, with no bow to answer them: free foot or horse go at them, and with
        // none of those the squad itself, if it has no order (men with no order stood to be shot down by three squads
        // of bowmen who had nobody left before them).
        auto [best, bestSquad] = pick(shot, shot, false);
        bool reserve = false;
        if (best == nullptr && shot && bare) std::tie(best, bestSquad) = pick(false, false, false);
        if (best == nullptr && (!shot || bare)) std::tie(best, bestSquad) = pick(false, false, true), reserve = best != nullptr;
        if (best == nullptr && !shot) std::tie(best, bestSquad) = pick(false, true, false);
        if (best == nullptr && shot && bare && s.free > 0 && s.free * 2 >= s.alive && !s.shooters && !s.hero) {
            const Unit* first = nullptr;
            const Unit* second = nullptr;
            for (const Unit& u : units_) {
                if (!u.alive() || u.owner != owner || u.squad != key.second || u.routed) continue;
                if (first == nullptr) first = &u;
                else if (second == nullptr) second = &u;
            }
            if (first != nullptr && second != nullptr) {
                call.answer = key.second;
                call.answerer = s.freeMan;
                call.answerPos = centre;
                const EntityId a = first->id, b = second->id;
                for (Unit& u : units_)
                    if (u.owner == owner && u.squad == key.second && freeToAnswer(u) && !gateKeeper(u)) answerCall(u, *findUnit(u.id == a ? b : a));
            }
        }
        if (best != nullptr) {
            call.answer = bestSquad;
            call.answerer = best->freeMan;
            call.answerPos = best->sum / Fixed::fromInt(best->alive);
            const Unit* caller = findUnit(call.caller);
            for (Unit& u : units_)
                if (u.owner == owner && u.squad == bestSquad && (reserve ? postedReserve(u) : freeToAnswer(u)) && !gateKeeper(u))
                    answerCall(u, *caller);
        }
        helpCalls_.push_back(call);
    }
}

constexpr uint32_t kStandOut = kTicksPerSecond;
constexpr Fixed kBroad = Fixed::fromRatio(4, 5);  // (an engine, a giant, an elephant)

bool World::placeTaken(const Unit& u, const Vec3& place) const {
    if (u.stats.radius < kBroad) return false;
    bool taken = false;
    nearby(place.x, place.y, u.stats.radius * 2 + Fixed::fromInt(2), [&](uint32_t i) {
        const Unit& o = units_[i];
        if (taken || o.id == u.id || !o.alive() || o.inAir() || o.hasMoveTarget) return;
        const Fixed room = u.stats.radius + o.stats.radius + Fixed::fromRatio(1, 2);
        taken = (o.pos - place).flat().lengthSq() < room * room;
    });
    return taken;
}

bool World::returnToPost(Unit& u) {
    if (!u.posted || u.hold) return false;
    const Fixed off = (u.postAt - u.pos).flat().lengthSq();
    // (A shooter who has come up to a bowshot of a foe stays there while there is one, though a friend or a wall is in his
    // way just now: he went back, came up again, and turned about every tick.)
    if (armed(u) && !u.holdFire && !u.stats.mounted && u.stats.ranged.autoRange > Fixed::zero() && off < kPostLeash * kPostLeash)
        if (const Unit* foe = nearestEnemy(u, autoReach(u)); foe != nullptr && !foe->routed) return false;
    bool there = off < Fixed::fromRatio(4, 25);
    if (!there && off < Fixed::fromInt(4)) {
        // A step or two off it, pushed by those who came to theirs after him: back into it, so the rank is straight and the
        // ring round; unless another stands there, who would only push him off again, or a friend is still on his way to a
        // place by them: they stand as he shoved them until he is through (stepping back, they shut the last man out).
        const Fixed by = u.stats.radius * 2 + Fixed::fromInt(2);
        nearby(u.postAt.x, u.postAt.y, by, [&](uint32_t i) {
            const Unit& o = units_[i];
            there = there || (o.id != u.id && o.owner == u.owner && o.alive() && !o.inAir() && o.hasMoveTarget && (o.pos - u.pos).flat().lengthSq() < by * by);
            there = there || (o.id != u.id && o.alive() && !o.inAir() && (o.pos - u.postAt).flat().lengthSq() < u.stats.radius * u.stats.radius * 2);
        });
    }
    // What is as broad as an engine is pushed off farther than that by one that stands there, or too near it: then here is its
    // post. (Two trains sent to one place ground at each other for good, turning about every tick.)
    if (!there && off < Fixed::fromInt(64) && placeTaken(u, u.postAt)) u.postAt = u.pos, there = true;
    if (there) {
        // Back at his post with nothing to fight: to his order's front again. (A posted man who had turned to help the
        // man beside him stood turned for good: a line that had helped once faced every way.)
        u.homing = false;
        if (u.postFacing != Vec3{} && u.facing != u.postFacing) turnToward(u, u.postFacing);
        return false;
    }
    // Gone out to a friend's help and the foe down: he waits a moment for the next before he turns his back, and then goes all the
    // way. (Each step back put him where he might go out again, each step out where he might not: a whole line turned about many
    // times a second. The owner, 2027-01-02: "all units did that, like, shimmying dance".)
    if (u.engaged) u.homing = false;
    if (!u.homing && off >= Fixed::fromInt(4)) {
        if (u.idleTick + 1 != tick_) u.idleSince = tick_;
        u.idleTick = tick_;
        if (tick_ - u.idleSince < kStandOut) return true;
        u.homing = true;
    }
    walk(u, u.postAt);
    return true;
}

void World::answerCall(Unit& u, const Unit& caller, bool flank) {
    if (!u.alive() || !caller.alive() || caller.owner != u.owner || caller.id == u.id) return;
    // The foe pressing the caller: the man he fights, the man who last struck him, or the nearest to him.
    const Unit* foe = caller.foe != kNoEntity ? findUnit(caller.foe) : nullptr;
    if (foe == nullptr || !foe->alive()) foe = caller.struckBy != kNoEntity && recent(caller.struckTick, tick_) ? findUnit(caller.struckBy) : nullptr;
    if (foe == nullptr || !foe->alive()) foe = caller.lastAttacker != kNoEntity ? findUnit(caller.lastAttacker) : nullptr;
    if ((foe == nullptr || !foe->alive()) && caller.squad != 0) {
        // Whoever last struck a man of his squad (the bowmen shooting it, when the caller himself was not the mark).
        // (Not only lately: a rider sent at bowmen is not turned back because their last volley was all caught on shields.)
        uint32_t latest = 0;
        for (const Unit& o : units_) {
            if (o.owner != caller.owner || o.squad != caller.squad || !o.alive() || o.struckBy == kNoEntity || o.struckTick < latest) continue;
            if (const Unit* by = findUnit(o.struckBy); by != nullptr && by->alive() && by->owner != u.owner) foe = by, latest = o.struckTick;
        }
    }
    if (foe == nullptr || !foe->alive() || foe->owner == u.owner) foe = nearestEnemy(caller, kFoeNear);
    if (foe == nullptr && (flank || shooter(u)) && caller.shotTick != 0) {
        // Shot at, and nobody of his squad hurt yet to say by whom (the arrows caught on shields): the bowmen nearest him
        // within two bowshots are the ones.
        Fixed best = kShootersWithin * kShootersWithin;
        for (const Unit& o : units_) {
            if (!o.alive() || o.owner == u.owner || o.routed || o.inAir() || !missileTroop(o.stats) || o.stats.gait == Gait::Wheeled) continue;
            const Fixed d = (o.pos - caller.pos).flat().lengthSq();
            if (d < best) best = d, foe = &o;
        }
    }
    // (A bowman with no foe to shoot at stays where he is: sent to the caller's own place, a squad of them crowded on
    // the one point, could not reach it for the men standing there, and stood on the march 22 to 24 s without loosing.)
    Vec3 spot = foe == nullptr && shooter(u) ? u.pos : caller.pos;
    const auto dry = [&](const Vec3& p) { return standable(p) && !isWater(p.x, p.y); };
    if (foe != nullptr) {
        const Vec3 along = (foe->pos - caller.pos).flat();
        const Fixed len = along.length();
        const Vec3 toMe = (u.pos - foe->pos).flat();
        const Fixed far = toMe.length();
        if (shooter(u)) {
            // A good bowshot from the foe, on his own side of him: the squad's middle to that, each man keeping his
            // place from it. (Each man for his own bowshot of the one foe sent a squad to one point: it crowded a
            // stride short of it and stood, on the march still, 22 to 24 s without loosing an arrow.)
            const Fixed keep = autoReach(u) * 4 / 5;
            Vec3 sum;
            int32_t n = 0;
            for (const Unit& o : units_)
                if (o.alive() && o.owner == u.owner && o.squad == u.squad && u.squad != 0 && !o.routed) sum += o.pos, ++n;
            const Vec3 middle = n > 0 ? sum / Fixed::fromInt(n) : u.pos;
            const Vec3 toMiddle = (middle - foe->pos).flat();
            const Fixed farMiddle = toMiddle.length();
            if (far <= keep) spot = u.pos;  // (in reach already: he shoots from where he stands)
            else if (farMiddle > keep) spot = u.pos + (foe->pos + toMiddle / farMiddle * keep - middle);
            else spot = foe->pos + toMe / far * keep;
        } else if ((flank ? u.stats.mounted : len > kFoeNear) && missileTroop(foe->stats) && foe->foe == kNoEntity) {
            // Bowmen shooting, with nobody at their throats: there is no flank to take, he rides at them (and fights whom
            // he finds there). Of itself, foot too: the call was "under arrows" and they stand bare (callForHelp).
            spot = foe->pos;
        } else if (flank && u.stats.mounted && len > Fixed::zero()) {
            // Round to the wing: out to the side of the foe (his own side of it), a little behind him.
            const Vec3 axis = along / len;
            const Vec3 side{-axis.y, axis.x, Fixed::zero()};
            const Fixed sign = toMe.dot(side) >= Fixed::zero() ? Fixed::one() : -Fixed::one();
            const Vec3 wing = foe->pos + side * (kWingOut * sign) + axis * kWingBehind;
            const Vec3 other = foe->pos - side * (kWingOut * sign) + axis * kWingBehind;
            spot = dry(wing) ? wing : dry(other) ? other : caller.pos;
            // Already out there (or behind him): in at once (World::support takes him).
            if ((toMe.dot(axis) > Fixed::zero() && far < kFoeNear) || (wing - u.pos).flat().lengthSq() < Fixed::fromInt(36)) spot = u.pos;
        }
    }
    // Not in through a foe's walls, unless the man who calls is in there on an order. (A caller in the mouth of a breach drew
    // in the next squad, that one's calls the next, and a host given no order at all took a village three times in four.)
    if (config_.region) {
        const bool sent = caller.posted || caller.occupying || (caller.hasMoveTarget && caller.helping == kNoEntity) || (caller.targetUnit != kNoEntity && !caller.targetChosen);
        const auto& gs = config_.region->gates();
        for (size_t i = 0; i < gs.size() && i < gates_.size(); ++i) {
            if (gates_[i].holder == u.owner || gates_[i].holder == GateState::kNoHolder || gs[i].side) continue;
            const Rampart& ring = config_.region->ramparts()[static_cast<size_t>(gs[i].ring)];
            if (!Gate::inside(ring, spot) || Gate::inside(ring, u.pos) || (sent && Gate::inside(ring, caller.pos))) continue;
            if (u.helping != kNoEntity) {
                u.hasMoveTarget = false;
                u.path.clear();
                u.pathIndex = 0;
            }
            u.helping = kNoEntity;
            u.helpSince = 0;
            return;
        }
    }
    u.helping = caller.id;
    u.helpFlank = flank;
    if (u.helpSince == 0) u.helpSince = tick_ + 1;
    if ((spot - u.pos).flat().lengthSq() < Fixed::fromInt(9)) {
        // There already: nothing to march (support and his bow do the rest).
        u.hasMoveTarget = false;
        u.path.clear();
        u.pathIndex = 0;
        u.helping = kNoEntity;
        u.helpSince = 0;
        return;
    }
    u.forceMarch = false;
    u.engageFoe = kNoEntity;
    u.routeFrom = u.pos;
    beginMove(u, spot, Fixed::zero(), {});
    planPath(u, spot);
}

bool World::answering(Unit& u) {
    const auto over = [&] {
        u.helping = kNoEntity;
        u.helpSince = 0;
        u.hasMoveTarget = false;
        u.path.clear();
        u.pathIndex = 0;
        return false;
    };
    const Unit* caller = findUnit(u.helping);
    if (caller == nullptr || tick_ + 1 - u.helpSince > kAnswerLong) return over();
    if (!caller->alive()) {
        // He has fallen: to the nearest of his squad still standing where he stood, if any.
        const Unit* next = nullptr;
        Fixed best;
        nearby(caller->pos.x, caller->pos.y, kFoeNear, [&](uint32_t i) {
            const Unit& o = units_[i];
            if (!o.alive() || o.owner != u.owner || o.squad != caller->squad || o.squad == 0 || o.id == u.id) return;
            const Fixed d = (o.pos - caller->pos).flat().lengthSq();
            if (d < kFoeNear * kFoeNear && (next == nullptr || d < best)) next = &o, best = d;
        });
        if (next == nullptr) {
            // None of them is left: he rides on to where he was bound, as a man marching, and fights what he finds there.
            u.helping = kNoEntity;
            u.helpSince = 0;
            return true;
        }
        answerCall(u, *next, u.helpFlank);
        return u.helping != kNoEntity;
    }
    // Horse ride for where the foe's flank is now, not where it was.
    if (u.helpFlank && u.stats.mounted && (tick_ + u.id) % kWingReplan == 0 && u.engageFoe == kNoEntity) {
        answerCall(u, *caller, u.helpFlank);
        return u.helping != kNoEntity;
    }
    return true;
}

bool World::comeUpToThrow(Unit& u) {
    // (An engine mustered in the rear rank with no order sat out the battle beyond its throw: two catapults, one kill.)
    if (u.stats.gait != Gait::Wheeled || u.stats.ranged.autoRange <= Fixed::zero() || !armed(u) || u.hold || u.posted || u.stationed || u.occupying || u.routed ||
        hasOrder(u) || !u.queue.empty() || u.guard != kNoEntity)
        return false;
    const Fixed reach = autoReach(u);
    const Unit* foe = nearestEnemy(u, reach + kEngineComesUp);
    if (foe == nullptr || foe->routed || foe->inAir()) return false;
    const Vec3 to = (foe->pos - u.pos).flat();
    const Fixed dist = to.length();
    if (dist <= reach * 9 / 10 || dist == Fixed::zero()) return false;
    const Vec3 step = u.pos + to / dist * min(dist - reach * 9 / 10, u.stats.moveSpeed);
    if (isWater(step.x, step.y) || !standable(step)) return false;
    // Behind its line: a man of its side with a blade, on foot or mounted, nearer that foe than the engine would be.
    const Fixed after = (foe->pos - step).flat().length();
    bool covered = false;
    nearby(step.x, step.y, kEngineLine, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (covered || o.owner != u.owner || !o.alive() || o.routed || o.inAir() || o.stats.melee.damage <= 0 || shooter(o) || o.stats.gait == Gait::Wheeled || isHero(o)) return;
        if ((o.pos - step).flat().lengthSq() > kEngineLine * kEngineLine) return;
        covered = (foe->pos - o.pos).flat().length() + kEngineBehind <= after;
    });
    if (!covered) return false;
    walk(u, step);
    return true;
}

bool World::braceFor(Unit& u, const Unit& foe) {
    // (Pikes, and any foot in closed ranks that hold: World::bracedFoot.)
    const bool closed = formed(u) && formationRule(u.formation).tight;
    if ((u.stats.melee.bonusVsMountedPct <= 0 && !closed) || u.stats.mounted || !foe.stats.mounted || foe.momentum < kGallop || u.disorder > 0 || footing(u) != Footing::Firm) return false;
    const Vec3 to = (foe.pos - u.pos).flat();
    const Fixed dist = to.length();
    if (dist == Fixed::zero() || dist - u.stats.radius - foe.stats.radius <= u.stats.melee.reach) return false;  // (in reach: he strikes)
    // (Horse coming up behind him he hears only when it is near: a ride round to the back of a hedge of pikes is worth making.)
    // (Veterans look about them: they see it sooner. And one man of a squad always sees it before the next.)
    const Fixed seen = kHeardBehind + (veteranGrade(u) >= 2 ? kVeteranHeard : Fixed::zero()) + Fixed::fromRatio((u.id * 2654435761u >> 20) % 3, 2);
    if (u.facing.dot(to) < Fixed::zero() && dist > seen) return true;
    turnToward(u, to / dist);
    return true;
}

bool World::seekWounded(Unit& u) {
    const Healing& h = u.stats.healing;
    if (h.amount == 0 || u.healCharges == 0 || u.hold || u.stationed) return false;
    const Unit* best = nullptr;
    Fixed bestD;
    nearby(u.pos.x, u.pos.y, kWoundedReach, [&](uint32_t i) {
        const Unit& o = units_[i];
        if (!o.alive() || o.owner != u.owner || o.id == u.id || o.inAir() || o.routed || o.hp > o.stats.maxHp - h.amount / 2) return;
        const Fixed d = (o.pos - u.pos).flat().lengthSq();
        if (d < kWoundedReach * kWoundedReach && (best == nullptr || d < bestD)) best = &o, bestD = d;
    });
    if (best == nullptr) return false;
    const Vec3 to = (best->pos - u.pos).flat();
    const Fixed dist = to.length();
    if (dist == Fixed::zero()) return false;
    walk(u, u.pos + to / dist * min(dist, u.stats.moveSpeed));
    return true;
}

}  // namespace illyria::sim
