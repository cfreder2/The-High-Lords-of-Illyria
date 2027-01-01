// The band and its heart (docs/ORDERS_PLAN.md, step 1). Men of one squad under one order are a band, and the band has a
// heart: the middle of its men, those who have strayed not counted.
// - Chasing: a foe near the heart is anyone's to fight; the farther from it, the fewer go, and nobody goes beyond the end of
//   the leash. How far each man will go after each foe is his own, and does not change from tick to tick.
// - A man parted from his band with nothing to fight goes back to it.
// - Engage (Command::engage): a band goes at a foe's whole squad, each man at the nearest of it, or at whoever comes in between.
// All of it from the men's own state, Fixed and integers only.
#include <algorithm>

#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

// The leash from the heart: every man fights within kFree of it (more for a wide band: Heart::spread), fewer and fewer to
// kFade beyond that, nobody farther. Riders cover more ground.
constexpr Fixed kFree = Fixed::fromInt(15), kFreeRide = Fixed::fromInt(25), kFreeMost = Fixed::fromInt(30);
constexpr Fixed kFade = Fixed::fromInt(15), kFadeRide = Fixed::fromInt(25);
// A man farther than this from the middle man of his band has strayed: he does not pull the heart after him.
constexpr Fixed kStrayed = Fixed::fromInt(30);
// A foe at a man's throat is fought wherever he is: within this gap, and fighting him.
constexpr Fixed kAtThroat = Fixed::fromInt(3);
// Engaging: he looks again for the nearest foe this often; a foe of another squad this near is his to fight too; one who
// breaks and runs is let go once this far out of reach.
constexpr uint32_t kLookTicks = kTicksPerSecond / 2;
// A bowman on an advance holds a shot for a friend in the way this long, then walks on.
constexpr int32_t kHoldOn = kTicksPerSecond / 2;
constexpr Fixed kInBetween = Fixed::fromInt(12), kRunsOff = Fixed::fromInt(2);

// Keeping rank on the march (keepRanks): looked at this often; a man this far ahead of the rest goes at nothing, but never
// under the short stride, and one behind no quicker than the long one, nor than this much over his own pace; one who is
// farther than this from the middle man's distance is not waited for.
constexpr uint32_t kStepTicks = 5;
constexpr Fixed kStepGive = Fixed::fromInt(5), kOutOfRank = Fixed::fromInt(20);
constexpr Fixed kShortStride = Fixed::fromRatio(2, 5), kLongStride = Fixed::fromRatio(3, 2), kHurry = Fixed::fromRatio(5, 4);

// A way this wide is wide enough for any body; a quarter of it is narrow. Fewer men than this go by the way one man would.
constexpr Fixed kWideWay = Fixed::fromInt(48);
constexpr int32_t kFewEnough = 8;

Fixed gapOf(const Unit& a, const Unit& b) { return (b.pos - a.pos).flat().length() - a.stats.radius - b.stats.radius; }

Vec3 toward(const Unit& u, const Vec3& to) {
    const Vec3 d = (to - u.pos).flat();
    const Fixed len = d.length();
    return len == Fixed::zero() ? u.facing : d / len;
}

}  // namespace

void World::updateHearts() {
    hearts_.clear();
    std::vector<uint32_t> men;
    for (uint32_t i = 0; i < units_.size(); ++i) {
        Unit& u = units_[i];
        u.heart = -1;
        if (u.squad != 0 && u.present() && u.alive() && !u.routed && !u.inAir()) men.push_back(i);
    }
    const auto key = [&](uint32_t i) { return std::tuple(units_[i].owner, units_[i].squad, units_[i].band); };
    std::sort(men.begin(), men.end(), [&](uint32_t a, uint32_t b) { return std::tuple_cat(key(a), std::tuple(a)) < std::tuple_cat(key(b), std::tuple(b)); });
    std::vector<Fixed> xs, ys, ds;
    for (size_t from = 0; from < men.size();) {
        size_t to = from;
        while (to < men.size() && key(men[to]) == key(men[from])) ++to;
        const size_t n = to - from;
        if (n >= 2) {
            // The middle man each way (a stray cannot pull it), then the mean of those near him.
            xs.clear(), ys.clear(), ds.clear();
            for (size_t k = from; k < to; ++k) xs.push_back(units_[men[k]].pos.x), ys.push_back(units_[men[k]].pos.y);
            std::sort(xs.begin(), xs.end()), std::sort(ys.begin(), ys.end());
            const Vec3 middle{xs[n / 2], ys[n / 2], Fixed::zero()};
            Vec3 sum;
            int32_t near = 0;
            for (size_t k = from; k < to; ++k) {
                const Vec3 p = units_[men[k]].pos.flat();
                if ((p - middle).lengthSq() <= kStrayed * kStrayed) sum += p, ++near;
            }
            Heart h;
            h.pos = near > 0 ? sum / Fixed::fromInt(near) : middle;
            for (size_t k = from; k < to; ++k) ds.push_back((units_[men[k]].pos - h.pos).flat().length());
            std::sort(ds.begin(), ds.end());
            h.spread = ds[n / 2];
            h.men = static_cast<int32_t>(n);
            for (size_t k = from; k < to; ++k) units_[men[k]].heart = static_cast<int32_t>(hearts_.size());
            hearts_.push_back(h);
        }
        from = to;
    }
}

Fixed World::squeeze(const Vec3& from, const std::vector<Vec3>& route, Gait gait, int32_t men, std::vector<int32_t>* narrow) const {
    // What a narrow place on the way costs a body of men, in metres of marching: the length of the column they must draw out
    // into to go through it (two metres of ground a man), less the depth they march in anyway.
    Fixed least = kWideWay;
    Vec3 last = from;
    for (const Vec3& r : route) {
        const Vec3 leg = (r - last).flat();
        const Fixed len = leg.length();
        const int64_t n = (len / 4).floorToInt() + 1;
        const Vec3 side = len > Fixed::zero() ? Vec3{-leg.y / len, leg.x / len, Fixed::zero()} : Vec3{};
        for (int64_t i = 1; i <= n && len > Fixed::zero(); ++i) {
            const Vec3 p = last.flat() + leg * Fixed::fromRatio(i, n);
            Fixed wide = Fixed::fromInt(2);
            for (const int32_t s : {1, -1})
                for (Fixed out = Fixed::fromInt(2); out <= kWideWay / 2; out += Fixed::fromInt(2)) {
                    const Vec3 q = p + side * (out * s);
                    if (nav_->blocked(q) || !nav_->clearLine(p, q, gait)) break;
                    wide += Fixed::fromInt(2);
                }
            if (wide * 4 <= kWideWay && narrow != nullptr) {
                // This cell and those beside it, across the gap.
                for (Fixed out = -wide; out <= wide; out += Fixed::fromInt(2))
                    if (const int32_t c = nav_->cellAt(p + side * out); c >= 0) narrow->push_back(c);
            }
            least = min(least, wide);
        }
        last = r;
    }
    if (narrow != nullptr) std::sort(narrow->begin(), narrow->end()), narrow->erase(std::unique(narrow->begin(), narrow->end()), narrow->end());
    return max(Fixed::zero(), Fixed::fromInt(men * 4) / least - Fixed::fromInt(men * 4) / kWideWay - Fixed::fromInt(4));
}

bool World::giveRoom(const Vec3& from, std::vector<Vec3>& route, Gait gait, int32_t men) const {
    const Fixed half = min(Fixed::fromInt(men), kWideWay / 2), step = Fixed::fromInt(2);
    bool moved = false;
    for (size_t k = 0; k + 1 < route.size(); ++k) {
        const Vec3 p = route[k], before = k == 0 ? from : route[k - 1], after = route[k + 1];
        const Ground g = groundAt(p.x, p.y);
        if (p.z != Fixed::zero() || nav_->nearSite(p) || (g != Ground::Plains && g != Ground::Forest && g != Ground::Sand)) continue;
        const Vec3 d = (after - before).flat();
        const Fixed len = d.length();
        if (len == Fixed::zero()) continue;
        const Vec3 side{-d.y / len, d.x / len, Fixed::zero()};
        const auto free = [&](int32_t s) {
            Fixed out;
            while (out < half * 2 && !nav_->blocked(p + side * ((out + step) * s)) && nav_->clearLine(p, p + side * ((out + step) * s), gait)) out += step;
            return out;
        };
        const Fixed left = free(1), right = free(-1);
        if (left >= half && right >= half) continue;
        const Fixed room = min(half, (left + right) / 2);  // on each side, at best
        const Vec3 q = left < right ? p - side * (room - left) : p + side * (room - right);
        if (room <= min(left, right) || !nav_->clearLine(before, q, gait) || !nav_->clearLine(q, after, gait)) continue;
        route[k] = q;
        moved = true;
    }
    return moved;
}

std::vector<Vec3> World::bodyRoute(const Vec3& from, const Vec3& goal, Gait gait, int32_t men) {
    // Empty: the way anyone would go. (A few men fold through anything as fast as they would go round it; by a castle or any
    // site's stone each finds his own way.)
    if (men < kFewEnough || !nav_ || nav_->nearSite(from) || nav_->nearSite(goal)) return {};
    const auto key = std::make_tuple(static_cast<int>(gait), men, from.x.raw, from.y.raw, goal.x.raw, goal.y.raw);
    if (const auto it = bodyRoutes_.find(key); it != bodyRoutes_.end()) return it->second;
    std::vector<Vec3>& chosen = bodyRoutes_[key];
    std::vector<Vec3> way;
    if (openStraight(from, goal, gait)) way = {goal};
    else groundPath(from, goal, way, gait);
    std::vector<int32_t> narrow;
    const Fixed held = squeeze(from, way, gait, men, &narrow);
    std::vector<Vec3> eased = way;
    if (giveRoom(from, eased, gait, men)) chosen = std::move(eased);
    if (held <= Fixed::zero() || narrow.empty()) return chosen;
    std::vector<Vec3> round;
    if (!nav_->findPathRound(from, goal, narrow, round, gait)) return chosen;
    const Fixed through = nav_->travelTime(from, way, gait) + held;
    const Fixed about = nav_->travelTime(from, round, gait) + squeeze(from, round, gait, men, nullptr);
    if (about < through) giveRoom(from, round, gait, men), chosen = std::move(round);
    return chosen;
}

void World::keepRanks() {
    // Men sent off together march as one body: each looks at how far he has still to go and how far the rest have; who is
    // ahead shortens his stride, who is behind lengthens it. So a body bent round a house, or drawn out through a gap, closes
    // up again past it, and one that set off ragged is in its ranks after a few strides.
    // (Not at a run (Command::force), not the engines, and not a man who stopped to fight: he comes on as he can.)
    if (tick_ % kStepTicks != 0) return;
    std::vector<uint32_t> men;
    for (uint32_t i = 0; i < units_.size(); ++i) {
        Unit& u = units_[i];
        u.inStep = Fixed::zero();
        if (u.band != 0 && u.hasMoveTarget && !u.forceMarch && u.marchSpeed > Fixed::zero() && u.behind == 0 && u.present() && u.alive() && !u.routed && !u.inAir() &&
            !u.path.empty() && u.helping == kNoEntity && u.stats.gait != Gait::Wheeled && u.stats.flyAltitude == Fixed::zero())
            men.push_back(i);
    }
    const auto key = [&](uint32_t i) { return std::pair(units_[i].owner, units_[i].band); };
    std::sort(men.begin(), men.end(), [&](uint32_t a, uint32_t b) { return std::pair(key(a), a) < std::pair(key(b), b); });
    std::vector<Fixed> left, sorted;
    for (size_t from = 0; from < men.size();) {
        size_t to = from;
        while (to < men.size() && key(men[to]) == key(men[from])) ++to;
        if (to - from >= 2) {
            left.clear();
            Fixed pace;
            for (size_t k = from; k < to; ++k) {
                const Unit& u = units_[men[k]];
                size_t at = std::min<size_t>(u.pathIndex, u.path.size() - 1);
                Fixed way = (u.path[at] - u.pos).flat().length();
                for (; at + 1 < u.path.size(); ++at) way += (u.path[at + 1] - u.path[at]).flat().length();
                left.push_back(way);
                pace = max(pace, u.marchSpeed);  // (the order's: the farthest man's share of it is the whole)
            }
            sorted = left;
            std::sort(sorted.begin(), sorted.end());
            const Fixed middle = sorted[sorted.size() / 2];
            // One held up far from the rest does not hold them all.
            Fixed sum;
            int32_t near = 0;
            for (const Fixed& w : left)
                if (abs(w - middle) <= kOutOfRank) sum += w, ++near;
            const Fixed mean = near > 0 ? sum / near : middle;
            for (size_t k = from; k < to; ++k) {
                Unit& u = units_[men[k]];
                const Fixed ahead = mean - left[k - from];
                const Fixed own = pace / u.stats.moveSpeed;
                const Fixed share = clamp(Fixed::one() - ahead / kStepGive, kShortStride, kLongStride);
                u.inStep = min(own * share, max(own, kHurry));
            }
        }
        from = to;
    }
}

Fixed World::freeReach(const Unit& u) const {
    // (Twice the middle man's distance reaches the ends of a line; but a few men strewn over the field are no line: a metre a
    // man at most.)
    const Heart& h = hearts_[static_cast<size_t>(u.heart)];
    const Fixed wide = min(h.spread * 2, Fixed::fromInt(h.men)) + Fixed::fromInt(5);
    return max(u.stats.mounted ? kFreeRide : kFree, min(wide, kFreeMost));
}

bool World::astray(const Unit& u, const Unit& foe) const {
    if (u.heart < 0) return false;
    const Vec3& heart = hearts_[static_cast<size_t>(u.heart)].pos;
    const Fixed far = (foe.pos - heart).flat().length(), free = freeReach(u);
    if (far <= free) return false;
    if (foe.foe == u.id && gapOf(u, foe) <= kAtThroat) return false;
    // His own mind about this foe: a number from the two of them, the same every tick (never a new throw of the dice, which
    // would have him turn to and fro).
    const uint32_t mind = ((u.id * 2654435761u) ^ (foe.id * 2246822519u)) >> 16;
    const Fixed fade = u.stats.mounted ? kFadeRide : kFade;
    return far > free + fade * static_cast<int32_t>(mind % 1000) / 1000;
}

bool World::rejoin(Unit& u) {
    if (u.heart < 0 || u.posted || u.hold || u.stationed || u.occupying || u.guard != kNoEntity || u.perch >= 0 || u.stats.gait == Gait::Wheeled || gateKeeper(u)) {
        u.rejoining = false;
        return false;
    }
    const Vec3 to = (hearts_[static_cast<size_t>(u.heart)].pos - u.pos).flat();
    // Once he has set out he goes well in, not just over the edge; and so he does after an attack, before they dig in.
    const Fixed free = freeReach(u), near = u.rejoining || u.settling ? free * 3 / 5 : free;
    if (to.lengthSq() <= near * near) {
        u.rejoining = false;
        if (u.settling) {  // every order ends in a defence
            u.settling = false;
            u.posted = true;
            u.postAt = u.pos;
            u.postFacing = u.facing;
        }
        return false;
    }
    if (WalkSpot spot; walkSpot(u.pos, spot)) return false;  // (a man on a wall keeps it)
    if (!u.rejoining || u.path.empty() || (tick_ + u.id) % (2 * kTicksPerSecond) == 0) {
        planPath(u, u.pos + to);
        u.routeFrom = u.pos;
    }
    u.rejoining = true;
    if (followPath(u, Fixed::one())) u.path.clear();
    return true;
}

bool World::isPrey(const Unit& u, const Unit& o) const {
    return o.owner == u.preyOwner && (u.preySquad != 0 ? o.squad == u.preySquad : o.id == u.preyMan);
}

Unit* World::nearestPrey(Unit& u) {
    Unit* best = nullptr;
    Fixed bestGap;
    for (Unit& o : units_) {
        if (!o.present() || !o.alive() || o.owner == u.owner || o.fleeing() || o.inAir()) continue;
        const bool prey = isPrey(u, o);
        // (Cheap first: a man of another squad only if he is close by.)
        if (!prey && (o.pos - u.pos).flat().lengthSq() > (kInBetween + Fixed::fromInt(3)) * (kInBetween + Fixed::fromInt(3))) continue;
        const Fixed gap = gapOf(u, o);
        if ((!prey && gap > kInBetween) || (best != nullptr && gap >= bestGap) || concealed(o, u.owner)) continue;
        best = &o;
        bestGap = gap;
    }
    return best;
}

bool World::engageStep(Unit& u) {
    const Unit* t = u.targetUnit != kNoEntity ? findUnit(u.targetUnit) : nullptr;
    const bool lost = t == nullptr || !t->alive() || t->inAir() || (t->fleeing() && gapOf(u, *t) > u.stats.melee.reach + kRunsOff);
    // (A man at blows with his foe does not look about for another.)
    if (lost || ((tick_ + u.id) % kLookTicks == 0 && gapOf(u, *t) > u.stats.melee.reach + kRunsOff)) {
        Unit* next = nearestPrey(u);
        const EntityId id = next != nullptr ? next->id : kNoEntity;
        if (id != u.targetUnit) u.targetUnit = id, u.path.clear(), u.pathIndex = 0;
        t = next;
    }
    if (t == nullptr) {
        // Nobody of it stands: the order is done. The next one waiting, or he keeps with his band.
        u.engaging = false;
        u.settling = u.heart >= 0;
        u.targetUnit = kNoEntity;
        return false;
    }
    // Run out ahead of the rest: he waits for them to come up (never while a foe is on him).
    if (u.heart >= 0 && !(t->foe == u.id && gapOf(u, *t) <= kAtThroat)) {
        const Vec3& heart = hearts_[static_cast<size_t>(u.heart)].pos;
        const Fixed out = (u.pos - heart).flat().length();
        const Fixed end = freeReach(u) + (u.stats.mounted ? kFadeRide : kFade) / 2;
        if (out > end && (t->pos - heart).flat().length() > out) {
            turnToward(u, toward(u, t->pos));
            return true;
        }
    }
    pursue(u);
    return true;
}

bool World::engageNow(const Unit& u) {
    // Marching up together with the attack behind it: the march is over once the foe is near (a shooter: in his reach).
    if (!u.hasMoveTarget || u.queue.empty() || !u.queue.front().march || u.queue.front().type != Command::Type::AttackUnit) return false;
    const bool all = u.queue.front().engage;
    const Unit* t = findUnit(u.queue.front().targetUnit);
    if (t == nullptr) return false;
    const Fixed near = missileTroop(u.stats) ? max(autoReach(u), kInBetween) : kFree;
    for (const Unit& o : units_)
        if (o.present() && o.alive() && !o.fleeing() && o.owner == t->owner && (all && t->squad != 0 ? o.squad == t->squad : o.id == t->id) && (o.pos - u.pos).flat().lengthSq() <= near * near)
            return true;
    return false;
}

bool World::marchShot(Unit& u) {
    // A bowman on an advance (not a force march) with a foe in his reach, and not behind him: he stops to draw and loose, and
    // walks on while he nocks the next. He does not stop for a shot he cannot take.
    if (u.forceMarch || u.stationed || u.stats.mounted || u.stats.gait == Gait::Wheeled || !missileTroop(u.stats) || u.stats.ranged.drawTicks <= 0 || u.layOrdered || u.scav.fetching ||
        u.helping != kNoEntity || !armed(u) || u.holdFire || u.reloadRemaining > 0 || (u.heldTick != 0 && tick_ - u.heldTick < 2 * kTicksPerSecond && (u.heldFor == 0 || u.heldFor > kHoldOn)) || isWater(u.pos.x, u.pos.y))
        return false;
    const Unit* mark = autoTarget(u);
    if (mark == nullptr) return false;
    const Vec3 way = ((u.path.empty() ? u.moveTarget : u.path[std::min<size_t>(u.pathIndex, u.path.size() - 1)]) - u.pos).flat();
    if (way.dot((mark->pos - u.pos).flat()) < Fixed::zero()) return false;
    return shootNearby(u);
}

}  // namespace illyria::sim
