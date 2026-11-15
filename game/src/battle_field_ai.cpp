// The computer's host in the open, on Normal and Hard: what it reads of the field at each look, and what it does about
// it (docs/BALANCE.md, "The field plan"). It reads what a commander across the field would see, never a map's name or a
// tuned place: whose bows reach whom and how the exchange of arrows is going, which of the foe's bowmen have nobody
// before them, which end of his line no horse keeps, where the ground is higher. From that:
// - it shoots first while shooting pays (its bows up to a bowshot, standing; its shielded foot a wall before them, the
//   rest behind them out of the arrows, all of it in front the moment the foe comes on), and stops standing under his
//   bows the moment it is losing the exchange;
// - it rides at bowmen nobody guards and comes on behind its horse, every squad of foot together on one end of his line,
//   the end his horse does not keep;
// - its bowmen walk up once and stand to shoot (a bowman marching looses nothing);
// - its horse wait behind its own bowmen (their guard: his horse coming at them is met) until there is a flank or a bare
//   bow squad to ride at, and each ride is told on the strip ("Their Heavy Cavalry ride at Archers 1");
// - its engines stand beyond his bows and throw from there, and come into their own reach once his bows are busy;
// - ground: its bowmen take the higher ground within reach of their mark, its shielded foot stands before them in closed
//   ranks (a shield wall), it goes in on the end of his line that is not up a slope, and its horse do not ride at
//   bowmen through a wood, a bog or water, nor past the front of standing pikes or closed foot.
// The squads' own handling (aiFight, aiFormation, aiRally) is the one every computer seat uses, a Conquest's lords too;
// the reading of bowmen (aiBowsGuarded) and of a place to shoot from (aiShootStand) is theirs as well.
#include <algorithm>
#include <cmath>

#include "illyria/game/battle.h"

namespace illyria::game {

using sim::UnitType;

namespace {

// A squad of foot within this of a bow squad, level with it or before it, guards it; pikes or horse from farther off.
constexpr float kGuardNear = 24.0f, kGuardRides = 30.0f, kGuardComing = 40.0f;
// Horse ride at a bare bow squad within this of them.
constexpr float kRideReach = 120.0f;
// ... and not when standing pikes or closed foot of his stand within this of the straight way there.
constexpr float kRideBeside = 9.0f;
// Bowmen: they stand while a foe is within this share of their reach, walk up to this share of it, and give ground to
// a blade within kBowsThreat of them. They may stand before their own foot only while no blade is within kBowsLead.
constexpr float kBowsHold = 0.94f, kBowsStand = 0.82f, kBowsThreat = 26.0f, kBowsLead = 50.0f;
// The foot, while the bows shoot: this far behind the bow line; before it by this much when the foe comes on.
constexpr float kFootBehind = 8.0f, kFootBefore = 5.0f, kWallBefore = 4.0f;
// Its horse: they wait this far behind the nearest of their own bowmen, and meet his horse coming within kMeetHorse of them.
constexpr float kHorseBehind = 18.0f, kMeetHorse = 70.0f;
// ... when it is within kMeetGuard of one of their bow squads, or within kMeetSelf of the riders themselves.
constexpr float kMeetGuard = 45.0f, kMeetSelf = 30.0f;
// The exchange of arrows is being lost: this many men down, and a third more than the foe has lost.
constexpr int kDuelLosing = 8;
// The ends of his line: an end his horse is within this of is kept. Two ends this near alike in distance are alike.
constexpr float kEndKept = 40.0f, kEndAlike = 12.0f, kSlopeRun = 30.0f;
// Going in, the foot make for the end of his line until a foe is this near, then close with what is before them (70 m
// at first: from a hundred metres off they had not reached the end, and met the middle of his line).
constexpr float kWingClose = 45.0f;
// His blades coming on in a body: a third of them (eight men at least) on the march within kChargeSeen of its front.
// Its squads off the ends of that body go in at its flank when its head is within kFlankGo of the front (a flank that
// lands with the front wins; one that lands late finds the front beaten: docs/BALANCE.md, the tactics lab).
constexpr float kChargeSeen = 100.0f, kFlankGo = 14.0f, kMassBeside = 6.0f, kChargeCome = 25.0f;
// Higher ground worth walking to, to shoot from: this much above the place straight ahead, within this far to a side.
constexpr float kHillWorth = 1.5f, kHillAside = 16.0f;

// Ground worth a walk (aiGround): looked for this far about its host, a point every kGroundStep. A crest: this much
// higher than the ground kCrestRun before it toward the foe. Each metre of the walk costs kWalkCost of the worth; it
// goes for nothing worth less than kGroundLeast. Its foot march at kMyPace, and he is taken to come at kHisPace.
constexpr float kGroundAbout = 108.0f, kGroundStep = 12.0f, kCrestRun = 25.0f, kCrestUp = 2.0f, kWalkCost = 0.25f, kGroundLeast = 6.0f;
constexpr float kCrestWorth = 20.0f, kCrestPerMetre = 4.0f, kBogWorth = 24.0f, kWoodWorth = 14.0f, kMyPace = 2.0f, kHisPace = 3.0f;
constexpr int kStandIdleLooks = 15;
// Its engines: this far inside the reach at which they throw of themselves; this far beyond his bowmen's reach while
// those stand free; this far behind the foremost of its own foot.
constexpr float kEngineInside = 4.0f, kEngineClear = 8.0f, kEngineBehindFoot = 8.0f;

float dot2(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y; }
V3 flat2(const V3& v) { return {v.x, v.y, 0}; }
// A bowman: a man on foot whose trade is the bow (not a rider with a bottle to throw, a dwarf or an engine).
bool bowman(const sim::UnitStats& s) {
    return sim::missileTroop(s) && s.ranged.autoRange > sim::Fixed::zero() && !s.mounted && roleOf(static_cast<UnitType>(s.type)) == Role::Ranged;
}
bool blade(const sim::Unit& u) { return u.stats.melee.damage > 0 && !bowman(u.stats); }

}  // namespace

bool Battle::aiBowsGuarded(size_t squad, const V3& toward) const {
    if (squad >= squads_.size()) return true;
    const Squad& b = squads_[squad];
    const V3 bc = squadCentre(b, false);
    // In a wood: horse are out of their order among the trees (world_formation.cpp).
    if (inWorld(bc.x, bc.y) && worldRegion().groundAt(toFixed(bc.x), toFixed(bc.y)) == sim::Ground::Forest) return true;
    const V3 dir = flat2(toward).length() > 0.001f ? flat2(toward).normalized() : V3{1, 0, 0};
    for (const Squad& g : squads_) {
        if (g.owner != b.owner || &g == &b || g.garrison || g.type == UnitType::Hero || roleOf(g.type) != Role::Melee) continue;
        const int alive = aliveCount(g);
        if (alive < 3 || standing(g).broken * 2 >= alive) continue;  // (a handful, or men running, guard nobody)
        const sim::UnitStats st = sim::unitStats(g.type);
        const V3 rel = flat2(squadCentre(g, false) - bc);
        const float d = rel.length();
        if (st.mounted || st.melee.bonusVsMountedPct > 0) {
            if (d <= kGuardRides) return true;  // horse to meet horse, pikes to stop it
        } else if (d <= kGuardNear && dot2(rel, dir) >= -4.0f) {
            return true;  // foot beside it or before it
        } else if (d <= kGuardComing) {
            // Foot on the march near it: a line being set (it may be coming to stand before them).
            for (sim::EntityId id : g.members)
                if (world_->units()[id - 1].alive() && world_->units()[id - 1].hasMoveTarget) return true;
        }
    }
    return false;
}

bool Battle::aiRideClear(sim::PlayerId rider, const V3& from, const V3& to, int mark) const {
    // The straight way from the riders to their mark: no wood, bog or water on it (horse are out of their order in a wood
    // and cannot charge through soft ground), and no standing pikes or closed foot of the foe's beside it whose front they
    // would pass (braced, those stop horse cold: World::bracedFoot).
    const V3 way = flat2(to - from);
    const float len = way.length();
    if (len < 1.0f) return true;
    const V3 dir = way * (1.0f / len);
    for (float d = 4.0f; d < len; d += 4.0f) {
        const V3 p = from + dir * d;
        if (!inWorld(p.x, p.y)) return false;
        const sim::Ground g = worldRegion().groundAt(toFixed(p.x), toFixed(p.y));
        if (g == sim::Ground::Forest || g == sim::Ground::Swamp || g == sim::Ground::Mud || g == sim::Ground::Shallows || g == sim::Ground::DeepWater) return false;
    }
    for (size_t i = 0; i < squads_.size(); ++i) {
        const Squad& t = squads_[i];
        if (t.owner == rider || static_cast<int>(i) == mark || t.garrison || roleOf(t.type) != Role::Melee || t.type == UnitType::Hero) continue;
        const sim::UnitStats st = sim::unitStats(t.type);
        const int alive = aliveCount(t);
        if (st.mounted || alive < 3 || standing(t).broken * 2 >= alive) continue;
        const bool closed = t.formation != Formation::Loose && t.formation != Formation::Line;
        if (st.melee.bonusVsMountedPct <= 0 && !closed) continue;
        bool marching = false;
        for (sim::EntityId id : t.members) marching = marching || (world_->units()[id - 1].alive() && world_->units()[id - 1].hasMoveTarget);
        if (marching) continue;  // (on the march they are not braced)
        const V3 rel = flat2(squadCentre(t, false) - from);
        const float along = dot2(rel, dir);
        if (along > 0 && along < len && std::fabs(rel.x * dir.y - rel.y * dir.x) < kRideBeside) return false;
    }
    return true;
}

V3 Battle::aiShootStand(const V3& from, const V3& mark, float range) const {
    const V3 to = flat2(mark - from);
    const float dist = to.length();
    if (dist < 0.001f) return from;
    const V3 dir = to * (1.0f / dist), side{-dir.y, dir.x, 0};
    const V3 ahead = mark - dir * (range * kBowsStand);
    // The higher ground within a few strides to a side, if it is worth the walk (a volley from above carries farther and
    // strikes harder: world_tactics.cpp); never water, never out of the mark's reach.
    // (The farther to a side, the more it must be worth: 1.5 m up within 16 m, a metre more for each 10 m beyond.)
    V3 best = ahead;
    float bestGain = 0;
    const float base = heightAt(ahead.x, ahead.y);
    for (const float aside : {-2 * kHillAside, -1.5f * kHillAside, -kHillAside, -kHillAside / 2, kHillAside / 2, kHillAside, 1.5f * kHillAside, 2 * kHillAside}) {
        const V3 p = ahead + side * aside;
        if (!inWorld(p.x, p.y) || flat2(mark - p).length() > range * kBowsHold) continue;
        const sim::Ground g = worldRegion().groundAt(toFixed(p.x), toFixed(p.y));
        if (g == sim::Ground::Shallows || g == sim::Ground::DeepWater || g == sim::Ground::Swamp || g == sim::Ground::Mud || !world_->standable(toSim(p))) continue;
        const float gain = heightAt(p.x, p.y) - base - kHillWorth - std::max(0.0f, std::fabs(aside) - kHillAside) * 0.1f;
        if (gain > bestGain) bestGain = gain, best = p;
    }
    return best;
}

int Battle::aiGround(const AiField& f, float myReach, V3& at) const {
    const auto ground = [&](const V3& p) { return worldRegion().groundAt(toFixed(p.x), toFixed(p.y)); };
    const auto soft = [](sim::Ground g) { return g == sim::Ground::Swamp || g == sim::Ground::Mud || g == sim::Ground::Shallows; };
    // His squad nearest a place, and his foremost man coming on.
    const auto hisNearest = [&](const V3& p) {
        float best = 1e30f;
        for (const Squad& t : squads_)
            if (t.owner == kPlayer && aliveCount(t) > 0 && !t.garrison) best = std::min(best, flat2(squadCentre(t, false) - p).length());
        return best;
    };
    // (What it stands on now, so that it does not walk for ground no better.)
    // (Soft ground before its line is worth something only while he must cross it to come at it: to a host that will
    // have to go in itself it is in its own way. Counted for every stand at first, it drew the host up to one side of a
    // line that stood still, for a bog nobody was going to cross.)
    const auto worth = [&](const V3& p, int& kind, bool defend) {
        kind = 0;
        if (!inWorld(p.x, p.y) || !world_->standable(toSim(p))) return 0.0f;
        const sim::Ground g = ground(p);
        if (soft(g) || g == sim::Ground::DeepWater) return 0.0f;
        const V3 to = flat2(f.foeAt - p);
        const float far = to.length();
        if (far < 30.0f) return 0.0f;
        const V3 dir = to * (1.0f / far);
        float w = 0;
        const V3 below = p + dir * kCrestRun;
        if (inWorld(below.x, below.y)) {
            const float up = heightAt(p.x, p.y) - heightAt(below.x, below.y);
            if (up >= kCrestUp) w += kCrestWorth + std::min(up - kCrestUp, 4.0f) * kCrestPerMetre, kind = 1;
        }
        int wet = 0;
        for (float d = 6.0f; d <= 30.0f; d += 6.0f) {
            const V3 q = p + dir * d;
            wet += inWorld(q.x, q.y) && soft(ground(q));
        }
        if (defend && wet >= 2) w += kBogWorth, kind = kind == 0 ? 2 : kind;
        const V3 out = p + dir * 8.0f, in = p - dir * 8.0f;
        if (g == sim::Ground::Forest && inWorld(out.x, out.y) && ground(out) != sim::Ground::Forest && inWorld(in.x, in.y) && ground(in) == sim::Ground::Forest)
            w += kWoodWorth, kind = kind == 0 ? 3 : kind;
        return w;
    };
    int hereKind = 0;
    const float here = worth(f.armyAt, hereKind, f.charge);
    float best = kGroundLeast;
    int bestKind = 0;
    for (float dx = -kGroundAbout; dx <= kGroundAbout; dx += kGroundStep)
        for (float dy = -kGroundAbout; dy <= kGroundAbout; dy += kGroundStep) {
            const V3 p = f.armyAt + f.axis * dx + f.across * dy;
            const float walk = std::sqrt(dx * dx + dy * dy);
            if (walk < kGroundStep) continue;
            // Nearer to it than to him.
            if (walk + 10.0f >= flat2(f.foeAt - p).length()) continue;
            // Of use: its bows reach him from there, or he is coming on and it is there first.
            const float his = hisNearest(p);
            const bool shoots = myReach > 0 && his <= myReach * kBowsHold;
            const bool first = f.charge && walk / kMyPace + 6.0f < his / kHisPace;
            if (!shoots && !first) continue;
            int kind = 0;
            const float w = worth(p, kind, first) - here - walk * kWalkCost;
            if (kind == 0 || w <= best) continue;
            best = w, bestKind = kind, at = p;
        }
    return bestKind;
}

int Battle::aiGroundAt(const V3& army, const V3& foe, bool charge, float myReach, V3& at) const {
    AiField f;
    f.on = true, f.armyAt = army, f.foeAt = foe, f.receive = f.charge = charge;
    f.axis = flat2(foe - army).length() > 0.001f ? flat2(foe - army).normalized() : V3{1, 0, 0};
    f.across = {-f.axis.y, f.axis.x, 0};
    return aiGround(f, myReach, at);
}

Battle::AiField Battle::aiReadField(bool siege) {
    AiField f;
    if (aiSkill_ == AiSkill::Easy || siege || capture_.active()) return f;
    int mine = 0, mineAll = 0, hisAll = 0, myBows = 0, hisBows = 0, hisBowsAll = 0, hisBowsFree = 0, fighting = 0, loosing = 0;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive()) continue;
        if (u.owner == kEnemy) ++mineAll;
        else if (u.owner == kPlayer) ++hisAll;
        if (u.owner == kPlayer && bowman(u.stats)) ++hisBowsAll, hisBowsFree += !u.routed && !u.engaged;
        if (u.routed) continue;
        const bool bow = bowman(u.stats);
        if (u.owner != kEnemy) {
            if (u.owner == kPlayer && bow) ++hisBows, f.hisReach = std::max(f.hisReach, static_cast<float>(u.stats.ranged.autoRange.toDouble()));
            continue;
        }
        ++mine;
        myBows += bow;
        fighting += u.engaged || u.foe != sim::kNoEntity;
        loosing += bow && u.reloadRemaining > 0;
        f.armyAt += toV3(u.pos);
    }
    if (mine == 0) return f;
    if (aiBowsFirst_ < hisBowsAll) aiBowsFirst_ = hisBowsAll;
    f.hisBowsBusy = hisBowsFree * 2 <= aiBowsFirst_;
    f.armyAt = f.armyAt * (1.0f / static_cast<float>(mine));
    int foes = 0;
    for (const Squad& t : squads_)
        if (t.owner == kPlayer && aliveCount(t) > 0 && !t.garrison) f.foeAt += squadCentre(t, false), ++foes;
    if (foes == 0) return f;
    f.foeAt = f.foeAt * (1.0f / static_cast<float>(foes));
    f.on = true;
    f.axis = flat2(f.foeAt - f.armyAt).length() > 0.001f ? flat2(f.foeAt - f.armyAt).normalized() : V3{1, 0, 0};
    f.across = {-f.axis.y, f.axis.x, 0};

    // His bowmen that nobody guards, and the horse it has to ride at them.
    f.bare.assign(squads_.size(), 0);
    bool bare = false, horse = false;
    f.bowFront = -1e30f;
    for (size_t i = 0; i < squads_.size(); ++i) {
        const Squad& t = squads_[i];
        const int alive = aliveCount(t);
        if (alive == 0 || t.garrison || standing(t).broken == alive) continue;
        const sim::UnitStats st = sim::unitStats(t.type);
        if (t.owner == kEnemy) {
            horse = horse || (st.mounted && roleOf(t.type) == Role::Melee && !aiShattered(t));
            if (bowman(st)) f.bowFront = std::max(f.bowFront, dot2(squadCentre(t, false), f.axis)), f.bows = true;
        } else if (t.owner == kPlayer && bowman(st) && alive >= 3 && !aiBowsGuarded(i, f.axis * -1.0f)) {
            bool marching = false;  // (bowmen on the march will be somewhere else when the horse get there)
            for (sim::EntityId id : t.members) marching = marching || (world_->units()[id - 1].alive() && world_->units()[id - 1].hasMoveTarget);
            if (marching) continue;
            f.bare[i] = 1;
            bare = true;

        }
    }
    // His blades coming on: one within a charge of its bow line.
    if (f.bows)
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner != kPlayer || u.routed || u.inAir() || !blade(u) || world_->concealed(u, kEnemy)) continue;
            if (f.bowFront - dot2(toV3(u.pos), f.axis) > -kBowsLead) {
                f.foeComes = true;
                break;
            }
        }

    // His blades coming on in a body: it stands to receive them (men who stand posted beat the same men marching on
    // them two fights in three, and the squads off the ends of his body take it in the flank as it lands).
    {
        const float front = f.bows ? f.bowFront : dot2(f.armyAt, f.axis);
        int blades = 0, coming = 0;
        float lo = 1e30f, hi = -1e30f, headAt = 1e30f;
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner != kPlayer || u.routed || u.inAir() || !blade(u) || u.stats.type == static_cast<uint8_t>(UnitType::Hero)) continue;
            ++blades;
            const float ahead = dot2(toV3(u.pos), f.axis) - front;
            if (!u.hasMoveTarget || u.engaged || ahead > kChargeSeen || world_->concealed(u, kEnemy)) continue;
            ++coming;
            f.head = std::min(f.head, ahead);
            headAt = std::min(headAt, dot2(toV3(u.pos), f.axis));
            const float lat = dot2(toV3(u.pos), f.across);
            lo = std::min(lo, lat), hi = std::max(hi, lat);
        }
        f.receive = coming >= 8 && coming * 3 >= blades;
        f.massLo = lo, f.massHi = hi;
        // (By where his head is on the field, not by how far it is from a front that is itself walking up.)
        if (!f.receive) aiHeadSeen_ = false;
        else if (!aiHeadSeen_) aiHeadSeen_ = true, aiHeadFirst_ = headAt;
        f.charge = f.receive && aiHeadFirst_ - headAt >= kChargeCome;
        aiReceive_ = f.receive, aiCharge_ = f.charge;
    }
    f.letGo = world_->sideBroken(kPlayer);

    // Ground worth a walk: weighed until it has gone in or has chosen; told once.
    {
        float myReach = 0;
        for (const Squad& t : squads_)
            if (t.owner == kEnemy && aliveCount(t) > 0 && bowman(sim::unitStats(t.type))) myReach = std::max(myReach, static_cast<float>(sim::unitStats(t.type).ranged.autoRange.toDouble()));
        if (!aiAssault_ && aiStandKind_ == 0 && f.bows && world_->tick() >= 2 * sim::kTicksPerSecond) {
            V3 at;
            // (Bows that are shooting already do not leave their stand for a better one: `myReach` 0.)
            if (const int kind = aiGround(f, loosing > 0 ? 0.0f : myReach, at); kind > 0) {
                aiStandKind_ = kind, aiStand_ = at, aiStandIdle_ = 0;
                if (local_ == kPlayer && sees(kEnemy, f.armyAt.x, f.armyAt.y))
                    announce(kind == 1 ? "Their host makes for the high ground" : kind == 2 ? "Their host draws up behind the soft ground" : "Their bowmen make for the wood's edge");
            }
        }
        if (aiStandKind_ > 0) {
            const bool walking = flat2(f.armyAt - aiStand_).length() > 20.0f;
            aiStandIdle_ = f.charge || loosing > 0 || walking ? 0 : aiStandIdle_ + 1;
            if (aiAssault_ || aiStandIdle_ > kStandIdleLooks) aiStandKind_ = -1;
        }
        f.stand = aiStandKind_ > 0, f.standAt = aiStand_;
    }

    // Shoot, or go in. It shoots while shooting pays: it has bows, his do not out-number them by much, and the exchange
    // of arrows is not being lost. It goes in when his bowmen stand bare and it has horse to ride at them; when his bows
    // are beaten; when the fight is joined anyway; and when the bows have had their time.
    const uint32_t now = world_->tick();
    if (aiDuelMine_ == 0) aiDuelMine_ = mineAll, aiDuelHis_ = hisAll;
    if (loosing > 0 && aiDuelSince_ == 0) aiDuelSince_ = now;
    const int myLost = aiDuelMine_ - mineAll, hisLost = aiDuelHis_ - hisAll;
    const uint32_t duel = (aiSkill_ == AiSkill::Hard ? 40u : 60u) * sim::kTicksPerSecond;
    const bool losing = myLost >= kDuelLosing && myLost * 3 >= hisLost * 4;
    // (Bare at two looks running: a line being set at the first moment is not yet read.)
    aiBareLooks_ = bare ? aiBareLooks_ + 1 : 0;
    bare = aiBareLooks_ >= 2 && world_->tick() >= 3 * sim::kTicksPerSecond;
    // (While he comes on it does not go to meet him: the fight will be joined where it stands.)
    if (!aiAssault_ && !f.receive && (myBows == 0 || hisBows * 3 <= myBows || myBows * 5 < hisBows * 4 || fighting * 5 >= mine || losing || (bare && horse) ||
                                      (aiDuelSince_ != 0 && now - aiDuelSince_ > duel)))
        aiAssault_ = true, aiAssaultTick_ = now;
    f.goIn = aiAssault_;
    if (!f.goIn) return f;

    // Going in, it goes in on one end of his line, every squad of foot together, and rolls the line up from there (the
    // end squad of what is left, look by look). The end: the one his horse does not keep; alike in that, the nearer; alike
    // in that too, the one with fewer men about it. Chosen once.
    float lo = 0, hi = 0;
    V3 loAt = f.foeAt, hiAt = f.foeAt;
    for (const Squad& t : squads_) {
        if (t.owner != kPlayer || aliveCount(t) == 0 || t.garrison || standing(t).broken == aliveCount(t)) continue;
        // (His line is his foot and his bowmen: a rider out on his own is not its end.)
        if (sim::unitStats(t.type).mounted || t.type == UnitType::Hero || roleOf(t.type) == Role::Siege) continue;
        const V3 tc = squadCentre(t, false);
        const float lat = dot2(flat2(tc - f.foeAt), f.across);
        if (lat < lo) lo = lat, loAt = tc;
        if (lat > hi) hi = lat, hiAt = tc;
    }
    if (aiWing_ == 0) {
        const auto kept = [&](const V3& end) {
            for (const Squad& t : squads_) {
                if (t.owner != kPlayer || !sim::unitStats(t.type).mounted || roleOf(t.type) != Role::Melee) continue;
                const int alive = aliveCount(t);
                if (alive >= 3 && standing(t).broken * 2 < alive && flat2(squadCentre(t, false) - end).length() <= kEndKept) return true;
            }
            return false;
        };
        const auto about = [&](const V3& end) {
            int n = 0;
            for (const sim::Unit& u : world_->units())
                n += u.alive() && u.owner == kPlayer && !u.routed && flat2(toV3(u.pos) - end).length() <= kEndKept;
            return n;
        };
        // An end that must be come at up a slope (1 in 12 or steeper over the last 30 m) is not attacked while the other
        // end is not: men striking uphill lose to the same men above them.
        const auto uphill = [&](const V3& end) {
            const V3 from = end + flat2(f.armyAt - end).normalized() * kSlopeRun;
            return heightAt(end.x, end.y) - heightAt(from.x, from.y) >= kSlopeRun / 12.0f;
        };
        const bool upLo = uphill(loAt), upHi = uphill(hiAt);
        const bool keptLo = kept(loAt), keptHi = kept(hiAt);
        const float dLo = flat2(loAt - f.armyAt).length(), dHi = flat2(hiAt - f.armyAt).length();
        if (upLo != upHi) aiWing_ = upLo ? 1 : -1;
        else if (keptLo != keptHi) aiWing_ = keptLo ? 1 : -1;
        else if (std::fabs(dLo - dHi) > kEndAlike) aiWing_ = dLo < dHi ? -1 : 1;
        else aiWing_ = about(hiAt) < about(loAt) ? 1 : -1;
    }
    f.wingAt = aiWing_ < 0 ? loAt : hiAt;
    f.wing = true;
    return f;
}

bool Battle::aiFieldSquad(size_t q, const AiField& f) {
    if (!f.on || q >= squads_.size()) return false;
    const Squad& s = squads_[q];
    const Role role = roleOf(s.type);
    if (s.garrison || s.type == UnitType::Hero || (role != Role::Melee && role != Role::Ranged && role != Role::Siege)) return false;
    const sim::UnitStats stats = sim::unitStats(s.type);
    const V3 c = squadCentre(s, false);
    const sim::EntityId near = nearestFoe(kEnemy, c, 1e4f);
    if (near == sim::kNoEntity) return false;
    const V3 fp = toV3(world_->units()[near - 1].pos);
    const float gap = flat2(fp - c).length();
    // `fighting`: a man of it has a foe who stands. `chasing`: the only foes its men have are running.
    bool answering = false, marching = false, fighting = false, chasing = false;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        answering = answering || u.helping != sim::kNoEntity;
        marching = marching || u.hasMoveTarget;
        const sim::Unit* foe = u.foe != sim::kNoEntity ? world_->findUnit(u.foe) : u.targetUnit != sim::kNoEntity ? world_->findUnit(u.targetUnit) : nullptr;
        if (foe != nullptr && foe->alive() && foe->fleeing()) chasing = true;
        else fighting = fighting || u.engaged || u.foe != sim::kNoEntity;
    }
    chasing = chasing && !fighting;
    if (answering) return true;  // (gone to a call: left to it)
    // Riders called off running men ride back 20 m toward its host to re-form: a halt left them at the runners' heels,
    // and a rider's blow reaches a man on foot who runs (World::meleeTarget lets go only one who is out of reach).
    const auto reform = [&] {
        const V3 back = flat2(f.armyAt - c);
        const float len = back.length();
        aiSteer(q, len > 1.0f ? c + back * (20.0f / len) : c - flat2(fp - c) * (20.0f / std::max(gap, 0.001f)));
    };
    // His host has quit the field: it is let go. Nobody is sent after running men, and its riders are called off them.
    if (f.letGo && role != Role::Siege) {
        if (stats.mounted && chasing) reform();
        else if (marching || chasing) aiHalt(q);
        return true;
    }

    if (role == Role::Siege) {
        // An engine stands beyond his bowmen's reach while they stand free, and throws by order from there; when they are
        // fighting, broken or gone, or the host has gone in, it comes into the reach at which it throws of itself. Never
        // before its own foot: 8 m behind the foremost of it at the nearest. One squad of its foot is told to guard it,
        // once (pikes before others). (It came up to three quarters of its throw: with a throw of 90 m, 67 m from his
        // line, inside his bows' 70 m.)
        if (stats.ranged.maxRange <= sim::Fixed::zero()) return false;
        if (aiMemo_.size() < squads_.size()) aiMemo_.resize(squads_.size());
        if (!aiMemo_[q].guardAsked) {
            aiMemo_[q].guardAsked = true;
            const Squad* pick = nullptr;
            float best = 120.0f;
            for (const Squad& t : squads_) {
                if (t.owner != kEnemy || &t == &s || t.garrison || aliveCount(t) == 0 || roleOf(t.type) != Role::Melee || t.type == UnitType::Hero || sim::unitStats(t.type).mounted || onGuard(t)) continue;
                const float d = flat2(squadCentre(t, false) - c).length() * (sim::unitStats(t.type).melee.bonusVsMountedPct > 0 ? 0.5f : 1.0f);
                if (d < best) best = d, pick = &t;
            }
            sim::EntityId ward = sim::kNoEntity;
            for (sim::EntityId id : s.members)
                if (ward == sim::kNoEntity && world_->units()[id - 1].alive()) ward = id;
            if (pick != nullptr && ward != sim::kNoEntity)
                for (sim::EntityId id : pick->members) {
                    if (!world_->units()[id - 1].alive()) continue;
                    sim::Command cmd{kEnemy, id, sim::Command::Type::Guard, {}};
                    cmd.targetUnit = ward;
                    pending_.push_back(cmd);
                }
        }
        // Where it stands: a little inside the reach at which it throws of itself (four fifths of its throw), and while
        // his bowmen stand free beyond their reach, where it throws by order at the nearest of his squads within nine
        // tenths of its throw (World::pursue keeps that distance).
        const float full = static_cast<float>(stats.ranged.maxRange.toDouble()) * 0.9f, of = full * 8.0f / 9.0f;
        const bool shy = !f.goIn && !f.hisBowsBusy && f.hisReach > 0 && f.hisReach + kEngineClear < full;
        const float stand = shy ? f.hisReach + kEngineClear : of - kEngineInside;
        const V3 fdir = flat2(fp - c) * (1.0f / std::max(gap, 0.001f));
        float advance = gap - stand;  // (forward if positive)
        // (Its foot, not the squad that guards it: that one walks with it, and the engine waited on it for ever.)
        float front = -1e30f;
        for (const Squad& t : squads_)
            if (t.owner == kEnemy && !t.garrison && aliveCount(t) > 0 && roleOf(t.type) == Role::Melee && t.type != UnitType::Hero && !aiShattered(t) && !onGuard(t))
                front = std::max(front, dot2(squadCentre(t, false), fdir));
        if (front > -1e29f) advance = std::min(advance, front - kEngineBehindFoot - dot2(c, fdir));
        if (advance > 4.0f || (shy && gap < stand - 6.0f)) {
            aiSteer(q, c + fdir * (advance > 4.0f ? advance : gap - stand));
            return true;
        }
        if (marching) aiHalt(q);
        if (shy && gap <= full) {
            aiAttack(q, near);
            return true;
        }
        return false;
    }
    // Far off yet: the march as ever, massed (aiFight).
    if (gap > 130.0f) return false;

    if (role == Role::Ranged) {
        const float range = static_cast<float>(stats.ranged.autoRange.toDouble());
        if (range <= 0 || stats.mounted) return false;
        // A blade at their throats: back behind the foot (the foot before them, they shoot over it).
        sim::EntityId threat = sim::kNoEntity;
        float threatD = kBowsLead;
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner == kEnemy || u.routed || u.inAir() || !blade(u) || world_->concealed(u, kEnemy)) continue;
            const float d = flat2(toV3(u.pos) - c).length();
            if (d < threatD) threatD = d, threat = u.id;
        }
        const V3 fdir = flat2(fp - c) * (1.0f / std::max(gap, 0.001f));
        float front = 0;
        const bool foot = footFront(kEnemy, s, fdir, front);
        const float mineAt = dot2(c, fdir), limit = front - 7.0f;
        if (threat != sim::kNoEntity && foot && mineAt > limit + 2.0f && (threatD <= kBowsThreat || f.goIn || marching)) {
            aiSteer(q, c - fdir * (mineAt - limit));
            return true;
        }
        if (gap <= range * kBowsHold) {
            if (marching && threatD > kBowsThreat) aiHalt(q);  // in reach: they stand and shoot
            return true;
        }
        // Out of reach: up to a bowshot, on the higher ground if there is some; or to the ground the host has chosen to
        // stand on, each squad keeping its place across the line. Not past the foot when a blade would be within a charge
        // of them there (with only his bowmen before them they go up and shoot at once, and the foot comes through them).
        V3 stand = aiShootStand(c, fp, range);
        if (f.stand) stand = f.standAt + f.across * std::clamp(dot2(c - f.armyAt, f.across), -60.0f, 60.0f);
        bool exposed = threat != sim::kNoEntity;
        for (const sim::Unit& u : world_->units()) {
            if (exposed) break;
            if (!u.alive() || u.owner == kEnemy || u.routed || u.inAir() || !blade(u) || world_->concealed(u, kEnemy)) continue;
            exposed = flat2(toV3(u.pos) - stand).length() < kBowsLead;
        }
        if (exposed && foot && (f.goIn || threatD <= kBowsThreat)) {
            const float room = limit - mineAt;
            if (room <= 3.0f) {
                if (marching) aiHalt(q);
                return true;
            }
            const float want = dot2(stand, fdir) - mineAt;
            if (want > room) stand = c + fdir * room;
        }
        if (flat2(stand - c).length() > 3.0f) aiSteer(q, stand);
        return true;
    }

    if (stats.mounted) {
        if (aiShattered(s)) return false;  // (it falls back to mend: aiFight)
        if (fighting) return true;         // (in it: theirs to fight, and to wheel out of)
        if (aiMemo_.size() < squads_.size()) aiMemo_.resize(squads_.size());
        const auto stands = [&](int i) {
            const Squad& t = squads_[static_cast<size_t>(i)];
            const int n = aliveCount(t);
            return n > 0 && standing(t).broken < n;
        };
        // Told once, so that the player can see why his bowmen or his riders are in trouble.
        const auto rideAt = [&](int mark, int was) {
            const Squad& t = squads_[static_cast<size_t>(mark)];
            if (mark != was && local_ == kPlayer && sees(kEnemy, c.x, c.y)) announce("Their " + s.name + " ride at " + t.name);
            aiAttack(q, nearestOf(t.members, c));
        };
        // A bow squad nobody guards: at it, at the gallop; and on at it until it is broken or somebody comes to guard it
        // (bowmen stepping back a pace are still the mark).
        if (f.goIn) {
            int& ride = aiMemo_[q].ride;
            const int was = ride;
            if (ride >= 0 && (ride >= static_cast<int>(squads_.size()) || !stands(ride) || aiBowsGuarded(static_cast<size_t>(ride), c - squadCentre(squads_[static_cast<size_t>(ride)], false)) ||
                              !aiRideClear(kEnemy, c, squadCentre(squads_[static_cast<size_t>(ride)], false), ride)))
                ride = -1;
            if (ride < 0) {
                float best = kRideReach;
                for (size_t i = 0; i < squads_.size() && i < f.bare.size(); ++i) {
                    if (!f.bare[i] || !stands(static_cast<int>(i))) continue;
                    const V3 at = squadCentre(squads_[i], false);
                    const float d = flat2(at - c).length();
                    if (d < best && aiRideClear(kEnemy, c, at, static_cast<int>(i))) best = d, ride = static_cast<int>(i);
                }
            }
            if (ride >= 0) {
                rideAt(ride, was);
                return true;
            }
        }
        // His horse coming at its bowmen (within a charge of one of its bow squads, or of these riders themselves) and not
        // yet locked with anybody: it is met. Horse to meet horse is what guards its bowmen (aiBowsGuarded); it is a guard,
        // not a hunt: his horse riding wide round its end is left until it turns in. (With no guard, everyone at its middle
        // at the first second won six battles of six, its bowmen ridden down before its foot had formed; with a hunt, his
        // horse taken round its ends as a plan would have it was ridden at and broken before it had struck a blow.)
        {
            int& meet = aiMemo_[q].meet;
            const int was = meet;
            meet = -1;
            float best = kMeetHorse;
            const auto threatens = [&](const V3& at) {
                if (flat2(at - c).length() <= kMeetSelf) return true;
                for (const Squad& b : squads_)
                    if (b.owner == kEnemy && bowman(sim::unitStats(b.type)) && aliveCount(b) > 0 && flat2(squadCentre(b, false) - at).length() <= kMeetGuard) return true;
                return false;
            };
            for (size_t i = 0; i < squads_.size(); ++i) {
                const Squad& t = squads_[i];
                if (t.owner != kPlayer || !sim::unitStats(t.type).mounted || roleOf(t.type) != Role::Melee || !stands(static_cast<int>(i))) continue;
                bool locked = false, coming = false;
                for (sim::EntityId id : t.members) {
                    const sim::Unit& u = world_->units()[id - 1];
                    if (!u.alive()) continue;
                    locked = locked || u.engaged;
                    coming = coming || u.hasMoveTarget || u.targetUnit != sim::kNoEntity || u.helping != sim::kNoEntity;
                }
                if (locked || !coming) continue;  // (horse that stands where it was put is left there)
                if (!threatens(squadCentre(t, false))) continue;
                const float d = flat2(squadCentre(t, false) - c).length();
                if (d < best) best = d, meet = static_cast<int>(i);
            }
            if (meet >= 0) {
                rideAt(meet, was);
                return true;
            }
        }
        // A foe locked with its foot: round to his flank or back.
        if (V3 flank; flankPoint(s, flank)) {
            aiSteer(q, flank);
            return true;
        }
        // Else it waits behind the nearest of its own bowmen, a charge from them (their guard), or with no bowmen where
        // his bows do not reach, until there is something to ride at.
        int guard = -1;
        float nearestBows = 1e30f;
        for (size_t i = 0; i < squads_.size(); ++i) {
            const Squad& t = squads_[i];
            if (t.owner != kEnemy || !bowman(sim::unitStats(t.type)) || !stands(static_cast<int>(i))) continue;
            const float d = flat2(squadCentre(t, false) - c).length();
            if (d < nearestBows) nearestBows = d, guard = static_cast<int>(i);
        }
        if (guard >= 0) {
            const V3 post = squadCentre(squads_[static_cast<size_t>(guard)], false) - f.axis * kHorseBehind;
            if (flat2(post - c).length() > 8.0f) aiSteer(q, post);
            else if (chasing) reform();
            else if (marching) aiHalt(q);
            return true;
        }
        // (Riders with only running men before them are called off: they re-form, and the broken are left to run.)
        if (chasing) {
            reform();
            return true;
        }
        const float keep = std::max(60.0f, f.hisReach + 8.0f);
        if (gap < keep - 4.0f) aiSteer(q, c - flat2(fp - c) * ((keep - gap) / std::max(gap, 0.001f)));
        else if (f.goIn && gap > keep + 30.0f) aiSteer(q, c + flat2(fp - c) * ((gap - keep) / gap));
        else if (marching) aiHalt(q);
        return true;
    }

    // The foot.
    if (f.receive && !f.goIn && !fighting) {
        // He comes on: it stands to receive him, every squad in the line before the bows, posted where its march ends
        // (a posted man fights what comes within 20 m of his post, of himself). A squad off the end of his body goes in
        // at its flank as his head reaches the line.
        const float lat = dot2(c, f.across);
        const bool beside = lat < f.massLo - kMassBeside || lat > f.massHi + kMassBeside;
        if (beside && f.head <= kFlankGo && gap <= 60.0f) {
            aiAttack(q, near);
            return true;
        }
        if (f.bows) {
            const float want = f.bowFront + kFootBefore, at = dot2(c, f.axis);
            if (std::fabs(want - at) > 4.0f && gap > 16.0f) aiSteer(q, c + f.axis * (want - at));
        } else if (marching && gap < 40.0f) {
            aiHalt(q);
        }
        return true;
    }
    if (chasing && !f.goIn) {
        aiHalt(q);
        return true;
    }
    if (!f.goIn) {
        // Whoever comes within a charge of it is met (below, as the foot going in meets him).
        if (gap > 32.0f) {
            if (!f.bows) return false;
            // While the bows shoot: men with a real shield a few strides before them in closed ranks (a shield wall takes his
            // arrows: World::shieldWall, aiFormation); its pikes level with the bows (their guard against horse); the rest
            // behind them, out of the arrows. All of it before the bows when his blades come on.
            const bool pikes = stats.melee.bonusVsMountedPct > 0, wall = stats.shield.blockChance >= sim::Fixed::fromRatio(3, 10);
            // (On ground it has taken, its pikes stand before the bowmen with the shields: horse come up a slope as fast
            // as over the level.)
            const float want = f.bowFront + (f.foeComes ? kFootBefore : wall || (pikes && f.stand) ? kWallBefore : pikes ? 0.0f : -kFootBehind), at = dot2(c, f.axis);
            if (std::fabs(want - at) > 4.0f) aiSteer(q, c + f.axis * (want - at));
            else if (marching) aiHalt(q);
            return true;
        }
    }
    if (!f.wing && f.goIn) return false;
    // To the end of his line together; once there its men are let go, and fight as men with no order do (they close with
    // what is near, go to the help of friends, answer calls: world_tactics.cpp, world_help.cpp). The computer's hand on
    // each squad in a melee did worse than that.
    const float close = 20.0f;
    if (gap > 120.0f || aiShattered(s)) return false;  // (far off: the march as ever, massed; shattered: it falls back to mend)
    if (gap <= close) aiHalt(q);
    else aiSteer(q, gap < kWingClose || !f.wing ? c + (fp - c) * ((gap - close + 4.0f) / gap) : f.wingAt);
    return true;
}

}  // namespace illyria::game
