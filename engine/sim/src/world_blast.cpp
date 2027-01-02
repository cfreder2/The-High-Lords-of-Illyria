// What a blast does to the land and what stands on it (docs/GAME_DESIGN.md, "Explosions"): powder digs a hole, throws
// down the trees about it, sweeps away the shrubs and logs, and tears up the dead and the dying, whose limbs, blades and
// arrows hurt whoever they strike (World::explode, spawnGibs, updateProjectiles). A crater is the land's own from then
// on: every height the world asks for (groundHeight, standingHeight, surfaceBelow) has it, and a Conquest saves it.
#include <algorithm>

#include "illyria/sim/hash.h"
#include "illyria/sim/region.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {

constexpr Fixed r(int64_t a, int64_t b) { return Fixed::fromRatio(a, b); }

// How wide a hole is over all (its lip and all) for the blast's reach, and how deep: powder, and a fireball's scorched dish.
constexpr Fixed kPowderWide = r(4, 5), kPowderDeep = r(11, 50);
constexpr Fixed kFireWide = r(1, 2), kFireDeep = r(3, 50);
// The deepest the land is ever dug, blast upon blast, the highest lips are ever heaped, and the least hole worth the name.
constexpr Fixed kDeepest = r(8, 5), kHighest = r(2, 5), kLeastWide = r(6, 5), kLeastDeep = r(2, 25);
constexpr Fixed kSteepestHole = r(9, 25);  // depth for its width: its sides stay a slope a man can climb
// What is heavy and comes down hard presses a dish into the earth: from this fast (m/s), so deep for its speed, and no more.
constexpr Fixed kDentBlow = Fixed::fromInt(4), kDentDeep = r(1, 40), kDentMost = r(7, 20);
// The dish is there once the stone that made it has gone on out of it, under its dust: it rolls as it was foretold to (stonePath).
constexpr uint32_t kDentAfter = kTicksPerSecond / 2;
constexpr int32_t kCellM = 8;

// Of a blast's reach: the trees it throws down, the shrubs and logs it sweeps away.
constexpr Fixed kFells = Fixed::one(), kSweeps = r(11, 10), kFireSweeps = r(1, 2);

bool isTree(const Obstacle& o) { return o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak; }

int64_t cellKey(int64_t cx, int64_t cy) { return (cy << 32) ^ (cx & 0xFFFFFFFF); }
int64_t cellOf(Fixed v) { return (v / kCellM).floorToInt(); }

}  // namespace

// The bowl and its lip: with t the square of the distance over the square of the reach, depth * (1 - t)^2 * (3t - 1).
// Deepest in the middle, level with the land at 0.58 of the reach, a lip of an eighth of the depth beyond, nothing at the edge.
Fixed Crater::heightAt(Fixed x, Fixed y) const {
    const Fixed dx = x - at.x, dy = y - at.y;
    if (abs(dx) >= reach || abs(dy) >= reach) return Fixed::zero();
    const Fixed t = (dx * dx + dy * dy) / (reach * reach);
    if (t >= Fixed::one()) return Fixed::zero();
    const Fixed in = Fixed::one() - t;
    return depth * (in * in) * (t * 3 - Fixed::one());
}

Fixed World::dugAt(Fixed x, Fixed y) const {
    if (craters_.empty()) return Fixed::zero();
    const auto it = craterGrid_.find(cellKey(cellOf(x), cellOf(y)));
    if (it == craterGrid_.end()) return Fixed::zero();
    Fixed sum;
    for (const uint32_t k : it->second) sum += craters_[k].heightAt(x, y);
    return clamp(sum, -kDeepest, kHighest);
}

void World::gridCrater(uint32_t k) {
    const Crater& c = craters_[k];
    for (int64_t cy = cellOf(c.at.y - c.reach); cy <= cellOf(c.at.y + c.reach); ++cy)
        for (int64_t cx = cellOf(c.at.x - c.reach); cx <= cellOf(c.at.x + c.reach); ++cx) craterGrid_[cellKey(cx, cy)].push_back(k);
}

void World::restoreCraters(std::vector<Crater> craters) {
    craters_ = std::move(craters);
    craterGrid_.clear();
    for (uint32_t k = 0; k < craters_.size(); ++k) gridCrater(k);
    ++cratersDug_;
}

void World::rebaseCraters(int32_t by) {
    for (Crater& c : craters_) c.tick = std::max(BurntCell::kLongAgo, c.tick - by);
}

uint64_t World::craterSum() const {
    if (craters_.empty()) return 0;
    StateHasher h;
    h.addU64(craters_.size());
    for (const Crater& c : craters_) {
        for (const Fixed v : {c.at.x, c.at.y, c.reach, c.depth}) h.addI64(v.raw);
        h.addI64(c.tick);
    }
    return h.value() == 0 ? 1 : h.value();
}

void World::dig(const Vec3& at, const Explosive& ex, ProjectileKind kind) {
    if (!config_.terrain || (kind != ProjectileKind::Bomb && kind != ProjectileKind::Fireball)) return;
    const bool powder = kind == ProjectileKind::Bomb;
    Fixed reach = ex.radius * (powder ? kPowderWide : kFireWide);
    Fixed depth = min(ex.radius * (powder ? kPowderDeep : kFireDeep), kDeepest);
    // Up in the air it digs the less; on a wall, a deck or a bridge it digs nothing.
    const Fixed ground = groundHeight(at.x, at.y);
    if (abs(surfaceBelow(at.x, at.y, at.z) - ground) > r(1, 10)) return;
    const Fixed over = max(at.z - ground - Fixed::one(), Fixed::zero());
    if (over >= reach) return;
    hollow(at, reach, depth * (Fixed::one() - over / reach));
}

void World::dent(const Vec3& at, Fixed blow, Fixed wide) {
    if (!config_.terrain || blow < kDentBlow) return;
    if (abs(surfaceBelow(at.x, at.y, at.z + Fixed::one()) - groundHeight(at.x, at.y)) > r(1, 10)) return;  // (on a wall, a deck)
    dents_.push_back({at, wide, min(blow * kDentDeep, kDentMost), tick_ + kDentAfter});
}

void World::settleDents() {
    size_t k = 0;
    for (; k < dents_.size() && dents_[k].due <= tick_; ++k) hollow(dents_[k].at, dents_[k].wide, dents_[k].deep);
    dents_.erase(dents_.begin(), dents_.begin() + static_cast<std::ptrdiff_t>(k));
}

void World::hollow(const Vec3& at, Fixed reach, Fixed depth) {
    if (config_.region) {
        const Region& rg = *config_.region;
        // What is built, and standing rock, keeps its footing: the hole is the smaller beside it (its bowl is 0.58 of its reach).
        const auto keepOff = [&](Fixed away) { reach = min(reach, max(away, Fixed::zero()) * r(17, 10)); };
        for (const WallSeg& w : rg.walls()) {
            const Fixed pad = reach + w.halfThick;
            if (at.x < min(w.a.x, w.b.x) - pad || at.x > max(w.a.x, w.b.x) + pad || at.y < min(w.a.y, w.b.y) - pad || at.y > max(w.a.y, w.b.y) + pad) continue;
            const Vec3 ab = (w.b - w.a).flat(), ap = (at - w.a).flat();
            const Fixed sq = ab.lengthSq();
            const Fixed t = sq > Fixed::zero() ? clamp(ap.dot(ab) / sq, Fixed::zero(), Fixed::one()) : Fixed::zero();
            keepOff((ap - ab * t).length() - w.halfThick);
        }
        for (const Gate& g : rg.gates()) {
            if (abs(g.a.x - at.x) > reach * 4 || abs(g.a.y - at.y) > reach * 4) continue;
            const Vec3 ab = (g.b - g.a).flat(), ap = (at - g.a).flat();
            const Fixed sq = ab.lengthSq();
            const Fixed t = sq > Fixed::zero() ? clamp(ap.dot(ab) / sq, Fixed::zero(), Fixed::one()) : Fixed::zero();
            keepOff((ap - ab * t).length() - g.halfThick);
        }
        obstacleGrid_.query(at.x, at.y, reach + obstacleReach_, [&](uint32_t k) {
            const Obstacle& o = rg.obstacles()[k];
            if (isTree(o) || o.kind == Obstacle::Kind::Bush || o.kind == Obstacle::Kind::Log) return;
            if (o.kind == Obstacle::Kind::House) {
                const Fixed dx = max(abs(at.x - o.pos.x) - o.halfX, Fixed::zero()), dy = max(abs(at.y - o.pos.y) - o.halfY, Fixed::zero());
                keepOff(sqrt(dx * dx + dy * dy));
            } else {
                keepOff((at - o.pos).flat().length() - o.radius);
            }
        });
        // Neither the water's bed nor its bank is dug (the river would stand over the hole), nor the ground under a deck.
        for (int32_t dy = -1; dy <= 1; ++dy)
            for (int32_t dx = -1; dx <= 1; ++dx) {
                const Fixed x = at.x + reach * dx, y = at.y + reach * dy;
                Fixed deck;
                if (isWater(x, y) || (!rg.decks().empty() && rg.deckAt(x, y, deck))) return;
            }
    }
    if (reach < kLeastWide) return;
    depth = min(depth, reach * kSteepestHole);
    // Where the land is dug already there is the less to dig.
    const Fixed had = max(-dugAt(at.x, at.y), Fixed::zero());
    depth = depth * max(Fixed::one() - had / kDeepest, Fixed::zero());
    if (depth < kLeastDeep) return;
    // (The oldest hole of a great many fills in.)
    if (craters_.size() >= kCratersMost) {
        craters_.erase(craters_.begin());
        restoreCraters(std::move(craters_));
    }
    craters_.push_back({{at.x, at.y, Fixed::zero()}, reach, depth, static_cast<int32_t>(tick_)});
    gridCrater(static_cast<uint32_t>(craters_.size() - 1));
    ++cratersDug_;
}

void World::blastScenery(const Vec3& at, const Explosive& ex, ProjectileKind kind, EntityId by) {
    if (!config_.region || (kind != ProjectileKind::Bomb && kind != ProjectileKind::Fireball)) return;
    const bool powder = kind == ProjectileKind::Bomb;
    const auto& obstacles = config_.region->obstacles();
    std::vector<uint32_t> near;
    fuelGrid().query(at.x, at.y, ex.radius * kSweeps + Fixed::fromInt(4), [&](uint32_t k) { near.push_back(k); });
    std::sort(near.begin(), near.end());
    near.erase(std::unique(near.begin(), near.end()), near.end());
    const int32_t now = static_cast<int32_t>(tick_);
    for (const uint32_t k : near) {
        const Obstacle& o = obstacles[k];
        const bool tree = isTree(o);
        if (!tree && o.kind != Obstacle::Kind::Bush && o.kind != Obstacle::Kind::Log) continue;
        if (tree && !powder) continue;  // (a fireball sets it alight, if anything)
        const Fixed reach = ex.radius * (tree ? kFells : powder ? kSweeps : kFireSweeps);
        const Vec3 off = (o.pos - at).flat();
        const Fixed d = max(off.length() - o.radius, Fixed::zero());
        if (d >= reach || at.z > o.pos.z + o.height) continue;
        const auto had = sceneryIndex_.find(k);
        // Down or gone already; or alight, and then it only comes down the sooner.
        if (had != sceneryIndex_.end() && sceneryFires_[had->second].state != SceneryFire::State::Burning) continue;
        const Vec3 away = off.lengthSq() > r(1, 100) ? off / off.length() : Vec3{Fixed::one(), Fixed::zero(), Fixed::zero()};
        uint32_t idx = 0;
        if (had != sceneryIndex_.end()) {
            idx = had->second;
        } else {
            SceneryFire s;
            s.obstacle = k;
            s.by = by;
            s.blown = true;
            s.state = tree ? SceneryFire::State::Out : SceneryFire::State::Gone;
            s.lit = s.falls = s.out = s.lands = s.settles = now;
            idx = static_cast<uint32_t>(sceneryFires_.size());
            sceneryIndex_[k] = idx;
            sceneryFires_.push_back(s);
        }
        if (tree) {
            sceneryFires_[idx].dir = away;
            fellTree(idx, Fixed::zero());
            throwTimber(o.pos + Vec3{Fixed::zero(), Fixed::zero(), Fixed::one()}, away, Fixed::fromInt(9), 4, 12);
        } else {
            sceneryFires_[idx].state = SceneryFire::State::Gone;
            fireEvents_.push_back({FireEvent::Kind::Gone, o.pos, away, static_cast<int32_t>(k), o.radius, kNoEntity, 0});
            throwTimber(o.pos + Vec3{Fixed::zero(), Fixed::zero(), r(1, 2)}, away, Fixed::fromInt(8), o.kind == Obstacle::Kind::Log ? 5 : 2, o.kind == Obstacle::Kind::Log ? 40 : 0);
        }
    }
}

}  // namespace illyria::sim
