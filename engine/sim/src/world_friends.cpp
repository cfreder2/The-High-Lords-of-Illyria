// Friends in the way (docs/GAME_DESIGN.md, "Friendly fire"; docs/BALANCE.md, "Bowmen hold for friends"). A bowman who
// judges that his arrow would strike one of his own holds it 95 times in 100 and looses anyway 5 times in 100, by the
// world's dice. The judgement is the shot the sim would loose (World::friendsInShot: the spread it draws from, the arc it
// flies, lofted over the men in the way). Held, he takes another mark in his reach whose shot is clear, the nearest, a
// squad-mate's mark at a tie; with none he waits, the arrow drawn, and after a few seconds he steps a few metres aside or
// up to a spot from which a foe is clear, never nearer a foe than kStepFromFoe and never off his post's leash. A man told
// to hold keeps his place. The player's attack orders are held the same way, shot by shot: he cannot make his bowmen pour
// arrows into his own melee. The engines, bottles, satchels and fireballs weigh their own (world_aoe.cpp).
#include <algorithm>
#include <vector>

#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

// Loosed anyway, of a hundred shots judged to strike a friend.
constexpr uint32_t kLooseAnywayPct = 5;
// Held, he looks for another mark this often (a fifth of a second: a melee moves a metre or two in that).
constexpr int32_t kLookAgainTicks = kTicksPerSecond / 5;
// The marks he weighs, nearest first, and how much farther than the nearest clear one a squad-mate's mark may be.
constexpr int kMarksTried = 6;
constexpr Fixed kTie = Fixed::fromInt(2);
// The lead he judges a mark by when weighing it (the middle of leadMark's misjudging, 60 to 110%).
constexpr int32_t kJudgedLeadPct = 85;
// Held this long with no clear mark, he looks for a spot aside or up; and again as often while he still holds.
constexpr int32_t kLookAside = 3 * kTicksPerSecond;
// The step: at most this long on the way, never to a spot within kStepFromFoe of a foe.
constexpr int32_t kStepTicks = 4 * kTicksPerSecond;
constexpr Fixed kStepFromFoe = Fixed::fromInt(10);
constexpr Fixed kStepArrive = Fixed::fromRatio(1, 2);
// The spots tried, metres to his side and toward the mark: the nearest first, each man trying his own side first.
struct Offset {
    int32_t side, ahead;
};
constexpr Offset kSpots[] = {{3, 0}, {-3, 0}, {3, 3}, {-3, 3}, {6, 0}, {-6, 0}, {0, 4}, {6, 3}, {-6, 3}};

Vec3 flatDirection(const Vec3& from, const Vec3& to, const Vec3& fallback) {
    const Vec3 d = (to - from).flat();
    const Fixed len = d.length();
    return len == Fixed::zero() ? fallback : d / len;
}

}  // namespace

bool World::holdsForFriends(const Unit& u) { return u.stats.ranged.kind == ProjectileKind::Arrow && u.stats.ranged.muzzleSpeed > Fixed::zero(); }

bool World::holdsShot(Unit& u) {
    if (u.heldShot > 0) return true;  // the shot he holds already: no fresh throw for it
    if (rng_.nextBelow(100) < kLooseAnywayPct) return false;
    u.heldShot = attackTicks(u, u.stats.ranged.reloadTicks);
    return true;
}

bool World::stillHolding(Unit& u) {
    // Holding last tick, and this is not one of the ticks he looks again on: he holds on, the arrow drawn.
    if (u.heldShot <= 0 || u.heldTick + 1 != tick_ || (tick_ + u.id) % kLookAgainTicks == 0) return false;
    ++u.heldFor;
    u.heldTick = tick_;
    return true;
}

void World::heldFire(Unit& u, Unit* mark, bool ordered) {
    u.heldFor = u.heldTick + 1 == tick_ ? u.heldFor + 1 : 1;
    u.heldTick = tick_;
    if (u.heldFor == 1) tell(TacticEvent::Kind::HeldFire, u, ordered ? 1 : 0);
    // Another mark in his reach, clear of friends: loosed at now (his own choice of mark, not the player's).
    if (!ordered && (u.heldFor == 1 || (tick_ + u.id) % kLookAgainTicks == 0)) {
        Vec3 judged;
        bool atWalk = false;
        Fixed spread;
        if (Unit* other = clearMark(u, u.pos, mark, nullptr, judged, atWalk, spread)) {
            // The shot itself, led as ever (the dice): still clear, it goes.
            Vec3 aim = leadMark(u, *other, spread);
            atWalk = aimHigh(u, aim, other->stats.height);
            if (!atWalk) aim = chestOf(u, *other, aim);
            if (!friendsInShot(u, u.pos, aim, atWalk, spread, other->id)) {
                u.facing = flatDirection(u.pos, other->pos, u.facing);
                if (fireAt(u, aim, atWalk, spread)) u.lastMark = other->id;
                return;
            }
        }
    }
    // Held a while: aside or up, to a clear shot (at the player's mark, when it was his); every kLookAside while he holds.
    // (He is here on the ticks he looks again, kLookAgainTicks apart: once as each kLookAside is passed.)
    const bool passed = u.heldFor >= kLookAside && u.heldFor / kLookAside > (u.heldFor - kLookAgainTicks) / kLookAside;
    if (passed && mark != nullptr) lookAside(u, mark, ordered ? mark : nullptr);
}

Unit* World::clearMark(const Unit& u, const Vec3& from, const Unit* skip, const Unit* only, Vec3& aim, bool& atWalk, Fixed& spread) {
    const RangedWeapon& w = u.stats.ranged;
    const Fixed reach = autoReach(u);
    thread_local std::vector<std::pair<Fixed, uint32_t>> marks;
    marks.clear();
    const auto consider = [&](const Unit& o, uint32_t i) {
        if (!o.alive() || o.owner == u.owner || &o == skip || concealed(o, u.owner)) return;
        const Fixed d = (o.pos - from).flat().length();
        if (d < w.minRange || d > shotRange(u, only != nullptr ? w.maxRange : reach, o.pos)) return;
        if (only == nullptr && w.ammo > 0 && !worthAShot(u, o)) return;
        marks.push_back({d, i});
    };
    if (only != nullptr) consider(*only, only->id - 1);
    else nearbyNotOf(u.owner, from.x, from.y, reach * 3 / 2, [&](uint32_t i) { consider(units_[i], i); });
    if (marks.empty()) return nullptr;
    std::sort(marks.begin(), marks.end());  // (by the distance, and of those as near by their place in the list)
    // His squad-mates' marks, for a tie.
    thread_local std::vector<EntityId> squadMarks;
    squadMarks.clear();
    if (u.squad != 0 && only == nullptr)
        nearby(u.pos.x, u.pos.y, reach / 2, [&](uint32_t k) {
            const Unit& o = units_[k];
            if (o.owner == u.owner && o.squad == u.squad && o.id != u.id && o.alive() && o.lastMark != kNoEntity) squadMarks.push_back(o.lastMark);
        });
    const auto squads = [&](const Unit& o) { return std::find(squadMarks.begin(), squadMarks.end(), o.id) != squadMarks.end(); };
    Unit* best = nullptr;
    Fixed bestD;
    int tried = 0;
    for (const auto& [d, i] : marks) {
        if (++tried > kMarksTried || (best != nullptr && d > bestD + kTie)) break;
        Unit& o = units_[i];
        if (best != nullptr && !squads(o)) continue;
        Fixed s;
        Vec3 a = leadMark(u, o, s, kJudgedLeadPct);
        const bool high = aimHigh(u, a, o.stats.height);
        if (!high) a = chestOf(u, o, a);
        if (friendsInShot(u, from, a, high, s, o.id)) continue;
        best = &o, bestD = d, aim = a, atWalk = high, spread = s;
        if (squads(o) || squadMarks.empty()) break;
    }
    return best;
}

void World::lookAside(Unit& u, const Unit* toward, const Unit* only) {
    if (u.hold || u.stats.mounted || u.stats.gait == Gait::Wheeled) return;  // (a man told to hold keeps his place)
    const Vec3 to = (toward->pos - u.pos).flat();
    const Fixed len = to.length();
    if (len == Fixed::zero()) return;
    const Vec3 ahead = to / len, side{-ahead.y, ahead.x, Fixed::zero()};
    const Fixed hand = (u.id & 1) != 0 ? Fixed::one() : -Fixed::one();  // (half the men try their left first, half their right)
    for (const Offset& o : kSpots) {
        Vec3 spot = u.pos + side * (hand * o.side) + ahead * Fixed::fromInt(o.ahead);
        spot.z = groundHeight(spot.x, spot.y);
        if (u.posted && (spot - u.postAt).flat().lengthSq() > kPostLeash * kPostLeash) continue;
        if (!standable(spot) || isWater(spot.x, spot.y)) continue;
        bool nearFoe = false;
        nearbyNotOf(u.owner, spot.x, spot.y, kStepFromFoe, [&](uint32_t k) {
            const Unit& f = units_[k];
            nearFoe = nearFoe || (f.alive() && f.owner != u.owner && !f.routed && (f.pos - spot).flat().lengthSq() < kStepFromFoe * kStepFromFoe);
        });
        if (nearFoe) continue;
        Vec3 aim;
        bool atWalk = false;
        Fixed spread;
        if (clearMark(u, spot, nullptr, only, aim, atWalk, spread) == nullptr) continue;
        u.clearSpot = spot;
        u.stepTicks = kStepTicks;
        return;
    }
}

bool World::stepToClear(Unit& u) {
    if (u.stepTicks <= 0) return false;
    --u.stepTicks;
    if ((u.clearSpot - u.pos).flat().lengthSq() <= kStepArrive * kStepArrive) {
        u.stepTicks = 0;
        return false;
    }
    walk(u, u.clearSpot);
    return true;
}

}  // namespace illyria::sim
