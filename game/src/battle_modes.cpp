// A battle as a match's field (battle.h, mode.h): an empty field the mode
// fills, squads raised mid-battle, allies' squads the player cannot order,
// and the computer's orders for the squads of the computer's seats.
#include <algorithm>
#include <climits>
#include <cmath>

#include "illyria/game/battle.h"
#include "illyria/game/mode.h"

namespace illyria::game {

using sim::UnitType;

Battle::Battle(uint64_t seed, const sim::Vec3& centre, std::shared_ptr<const sim::Continent> continent, float farReachM)
    : scenario_(Scenario::Mode) {
    continent_ = continent ? std::move(continent) : std::make_shared<const sim::Continent>(kRegionSeed);
    foeName_.clear();
    build(seed, centre, farReachM);
    finish();
}

Battle::Battle(uint64_t seed, const sim::Vec3& centre, std::shared_ptr<const sim::Continent> continent, float farReachM, const sim::MadeGround& ground)
    : scenario_(Scenario::Mode) {
    continent_ = continent ? std::move(continent) : std::make_shared<const sim::Continent>(kRegionSeed);
    foeName_.clear();
    build(seed, centre, farReachM, &ground);
    finish();
}

Battle::Battle(uint64_t seed, const sim::Vec3& centre, std::shared_ptr<const sim::Continent> continent, float farReachM, const sim::SiteGround& site)
    : scenario_(Scenario::Mode) {
    continent_ = continent ? std::move(continent) : std::make_shared<const sim::Continent>(kRegionSeed);
    foeName_.clear();
    build(seed, centre, farReachM, nullptr, &site);
    finish();
}

void Battle::setZone(V3 centre, float radius, int32_t pctPerSecond) {
    zoneCentre_ = {centre.x, centre.y, 0};
    zoneRadius_ = std::max(0.0f, radius);
    world_->setZone(toSim(zoneCentre_), sim::Fixed::fromInt(static_cast<int64_t>(zoneRadius_)), pctPerSecond);
}

Battle::~Battle() = default;

void Battle::setMode(std::unique_ptr<BattleMode> mode) { mode_ = std::move(mode); }

void Battle::growUnits() {
    const size_t n = world_->units().size();
    if (squadOfUnit_.size() < n) squadOfUnit_.resize(n, -1);  // (some are of none)
    if (deathTick_.size() >= n) return;
    const size_t old = prevUnitPos_.size();
    deathTick_.resize(n, UINT32_MAX);
    attackTick_.resize(n, UINT32_MAX);
    hitTick_.resize(n, UINT32_MAX);
    selectedFlag_.resize(n, 0);
    prevUnitPos_.resize(n);
    seenGen_.resize(n, 0);
    for (size_t i = old; i < n; ++i) prevUnitPos_[i] = toV3(world_->units()[i].pos), seenGen_[i] = world_->generation(world_->units()[i].id);
    if (!foreign_.empty()) foreign_.resize(n, 0);
}

int Battle::addSquad(const std::string& name, sim::PlayerId owner, UnitType type, int count, V3 centre, V3 facing, int rank, bool fire) {
    spawnSquad(name, owner, type, std::max(1, count), centre, facing.normalized(), fire);
    if (rank > 0)
        for (sim::EntityId id : squads_.back().members) world_->setVeterancy(id, rank, 0);
    growUnits();
    return static_cast<int>(squads_.size()) - 1;
}

int Battle::adoptSquad(const std::string& name, sim::PlayerId owner, UnitType type, const std::vector<sim::EntityId>& men, Formation formation, V3 facing) {
    Squad s{name, owner, type, men};
    s.formation = formation;
    s.facing = facing.normalized();
    const int index = static_cast<int>(squads_.size());
    for (sim::EntityId id : men) {
        world_->setSquad(id, static_cast<uint32_t>(index) + 1, simFormation(formation));
        if (squadOfUnit_.size() < id) squadOfUnit_.resize(id, -1);
        squadOfUnit_[id - 1] = index;
    }
    squads_.push_back(std::move(s));
    growUnits();
    return index;
}

V3 Battle::clearSpot(UnitType type, int count, V3 centre, V3 facing, float reachM) const {
    facing = facing.normalized();
    const V3 right{facing.y, -facing.x, 0};
    const std::vector<V3> slots = formationSlots(defaultFormation(type), std::max(1, count), formationSpacing(type));
    const auto fits = [&](V3 c) {
        if (c.x < 2 || c.y < 2 || c.x > kWorldSize - 2 || c.y > kWorldSize - 2) return false;
        for (const V3& s : slots)
            if (!world_->standable(toSim(c + right * s.x + facing * s.y))) return false;
        return true;
    };
    if (fits(centre)) return centre;
    // Out in rings, a few metres at a time, the way round taken in turn.
    for (float r = 4; r <= reachM; r += 4)
        for (int k = 0; k < 24; ++k) {
            const float a = static_cast<float>(k) * 0.2617994f;
            const V3 c = centre + V3{std::cos(a), std::sin(a), 0} * r;
            if (fits(c)) return c;
        }
    return centre;
}

void Battle::setLocalSide(sim::PlayerId side) {
    local_ = side;
    voice_.setPlayer(side);
    sfx_.setPlayer(side);
    dropUncontrollable();
}

void Battle::dropUncontrollable() {
    std::erase_if(selection_, [&](sim::EntityId id) {
        const sim::Unit* u = world_->findUnit(id);  // (an id not of this world is not his to keep)
        return u == nullptr || !controllable(*u);
    });
    refreshSelection();
}

void Battle::setForeign(size_t squad, bool foreign) {
    if (squad >= squads_.size()) return;
    foreign_.resize(world_->units().size(), 0);
    for (sim::EntityId id : squads_[squad].members)
        if (id >= 1 && id <= foreign_.size()) foreign_[id - 1] = foreign ? 1 : 0;
    // Nobody keeps an ally's men selected.
    dropUncontrollable();
}

bool Battle::holdsOnlyItsUnits() const {
    const size_t n = world_->units().size();
    const auto of = [&](sim::EntityId id) { return id >= 1 && id <= n; };
    for (const Squad& q : squads_)
        for (sim::EntityId id : q.members)
            if (!of(id)) return false;
    for (sim::EntityId id : selection_)
        if (!of(id)) return false;
    if (inspectedUnit_ != 0 && !of(inspectedUnit_)) return false;
    return squadOfUnit_.size() <= n && manOfUnit_.size() <= n && selectedFlag_.size() <= n;
}

sim::EntityId Battle::returnFallen(size_t squad, sim::EntityId fallen, V3 at, V3 facing, int32_t hpPct) {
    if (squad >= squads_.size()) return sim::kNoEntity;
    Squad& s = squads_[squad];
    const auto place = std::find(s.members.begin(), s.members.end(), fallen);
    if (place == s.members.end()) return sim::kNoEntity;
    const sim::EntityId id = world_->raiseFallen(fallen, toSim(at), toSim(facing.normalized()), hpPct);
    if (id == sim::kNoEntity) return id;
    // He takes the fallen one's place in the squad (its card, its banner).
    *place = id;
    if (squadOfUnit_.size() < id) squadOfUnit_.resize(id, -1);
    squadOfUnit_[id - 1] = static_cast<int>(squad);
    const bool wasForeign = fallen <= foreign_.size() && foreign_[fallen - 1];
    growUnits();
    if (wasForeign) foreign_[id - 1] = 1;
    return id;
}

void Battle::aiSteer(size_t squad, const V3& to) {
    if (squad < squads_.size()) steerSquad(squads_[squad], to);
}

void Battle::aiForceMarch(size_t squad, const V3& to) {
    if (squad >= squads_.size()) return;
    const Squad& s = squads_[squad];
    std::vector<sim::EntityId> alive;
    for (sim::EntityId id : s.members)
        if (world_->units()[id - 1].alive()) alive.push_back(id);
    s.goal = to;
    s.hasGoal = true;
    moveGroup(s.owner, std::move(alive), s.formation, to, nullptr, s.facing, true);
}

void Battle::aiAttack(size_t squad, sim::EntityId target) {
    if (squad >= squads_.size()) return;
    const sim::Unit* t = world_->findUnit(target);
    if (t == nullptr || !t->alive()) return;
    const Squad& s = squads_[squad];
    s.hasGoal = false;
    // The foot go at a squad as the player's do, all of it at once; so do horse, unless his pikes stand by their mark (sent at
    // a whole squad, each rider takes whom he meets, and that would be the pikes).
    const auto pikesBy = [&] {
        for (const sim::Unit& u : world_->units())
            if (u.alive() && !u.routed && u.owner == t->owner && u.stats.melee.bonusVsMountedPct > 0 && (toV3(u.pos) - toV3(t->pos)).length() < 30.0f) return true;
        return false;
    };
    if (t->owner != s.owner && roleOf(s.type) == Role::Melee && s.type != sim::UnitType::Hero && (!sim::unitStats(s.type).mounted || !pikesBy())) return aiEngage(s, *t);
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive() || u.routed) continue;
        // Each goes for a foe at hand before the squad's (in a crowd, one
        // target for all leaves most of them pushing past the men striking them).
        const V3 at = toV3(u.pos);
        const sim::EntityId near = nearestFoe(s.owner, at, 4.0f);
        const sim::EntityId pick = near != sim::kNoEntity ? near : target;
        if (u.targetUnit == pick) continue;
        // Already after someone still standing his ground, and near: let him finish.
        if (u.targetUnit != sim::kNoEntity) {
            const sim::Unit* cur = world_->findUnit(u.targetUnit);
            if (cur && cur->alive() && !cur->routed && (near == sim::kNoEntity || (toV3(cur->pos) - at).length() < 4.0f)) continue;
        }
        const sim::Unit& p = world_->units()[pick - 1];
        sim::Command c{s.owner, id, sim::Command::Type::AttackUnit, p.pos};
        c.targetUnit = pick;
        pending_.push_back(c);
    }
}

void Battle::aiEngage(const Squad& s, const sim::Unit& target) {
    // The player's own Engage (orderEngage): the squad at his whole squad, each man at whom he meets of it, kept together by
    // their heart. Once at a squad they stay at it while any of it stands near them: a look every two seconds that sent them
    // at another each time would have them always walking.
    const V3 c = squadCentre(s, false);
    const sim::Unit* prey = &target;
    uint32_t band = 0;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive() || u.routed || !u.engaging || u.targetUnit == sim::kNoEntity) continue;
        const sim::Unit* at = world_->findUnit(u.targetUnit);
        if (at == nullptr || !at->alive() || at->fleeing() || (toV3(at->pos) - c).length() > 30.0f) continue;
        prey = at, band = u.band;
        break;
    }
    if (band == 0) band = ++marches_;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive() || u.routed || u.helping != sim::kNoEntity) continue;
        if (u.engaging && u.targetUnit != sim::kNoEntity && u.preyOwner == prey->owner && (prey->squad != 0 ? u.preySquad == prey->squad : u.preyMan == prey->id)) continue;
        sim::Command cmd{s.owner, id, sim::Command::Type::AttackUnit, prey->pos};
        cmd.targetUnit = prey->id;
        cmd.engage = true;
        cmd.band = band;
        pending_.push_back(cmd);
    }
}

void Battle::aiHalt(size_t squad) {
    if (squad >= squads_.size()) return;
    const Squad& s = squads_[squad];
    s.hasGoal = false;
    if (!s.garrison && roleOf(s.type) == Role::Melee && !sim::unitStats(s.type).mounted && s.type != sim::UnitType::Hero) {
        // Foot told to stand hold the ground they stand on, in their ranks and facing the foe: the order the player's own men
        // end every march with (they fight what comes near and go back to their places; nobody is drawn off after it).
        std::vector<sim::EntityId> alive;
        size_t posted = 0;
        bool busy = false;
        for (sim::EntityId id : s.members) {
            const sim::Unit& u = world_->units()[id - 1];
            if (!u.alive() || u.routed) continue;
            alive.push_back(id);
            posted += u.posted && !u.hasMoveTarget;
            busy = busy || u.engaged || u.helping != sim::kNoEntity;
        }
        if (alive.size() >= 4 && !busy) {
            if (posted * 4 >= alive.size() * 3) return;
            const V3 c = centreOf(alive);
            const sim::EntityId foe = nearestFoe(s.owner, c, 1e4f);
            const V3 face = foe != sim::kNoEntity ? flat(toV3(world_->units()[foe - 1].pos) - c).normalized() : s.facing;
            moveGroup(s.owner, std::move(alive), s.formation, c, &face, s.facing);
            return;
        }
    }
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (u.alive() && u.helping == sim::kNoEntity && (u.hasMoveTarget || u.targetUnit != sim::kNoEntity || u.posted)) issue(s.owner, id, sim::Command::Type::Stop, {});  // (not a man answering a call: that march is his own)
    }
}

void Battle::aiRaid(size_t squad, const V3& goal) {
    // From the simulation's state only, like the rest of the computer's orders.
    if (squad >= squads_.size()) return;
    const Squad& s = squads_[squad];
    if (aiMemo_.size() < squads_.size()) aiMemo_.resize(squads_.size());
    AiMemo& memo = aiMemo_[squad];
    std::vector<sim::EntityId> alive;
    bool raiding = false;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive() || u.routed) continue;
        alive.push_back(id);
        raiding = raiding || u.scav.raiding;
    }
    if (alive.empty()) return;
    // Raiding: theirs to run. Just over: back out of it a way, and a rest before the next.
    const uint32_t now = world_->tick();
    if (raiding) {
        memo.raiding = true;
        return;
    }
    const V3 c = squadCentre(s, false);
    if (memo.raiding) {
        memo.raiding = false;
        memo.restUntil = now + kRaidRestTicks;
        if (const sim::EntityId foe = nearestFoe(s.owner, c, kRaidCallM); foe != sim::kNoEntity) {
            const V3 fp = toV3(world_->units()[foe - 1].pos);
            const V3 away = V3{c.x - fp.x, c.y - fp.y, 0}.normalized();
            steerSquad(s, c + away * kRaidCallM);
        }
        return;
    }
    if (now < memo.restUntil) return;
    // Near enough to see the foe: let loose. Else on toward him.
    if (nearestFoe(s.owner, c, kRaidCallM) != sim::kNoEntity) {
        s.hasGoal = false;
        for (sim::EntityId id : alive) issue(s.owner, id, sim::Command::Type::Raid, {});
        memo.raiding = true;
        return;
    }
    if (V3{goal.x - c.x, goal.y - c.y, 0}.length() > 6.0f) steerSquad(s, goal);
}

sim::EntityId Battle::nearestFoe(sim::PlayerId owner, const V3& at, float reach) const {
    sim::EntityId best = sim::kNoEntity;
    float bestD2 = reach * reach;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner == owner || u.routed || u.inAir() || world_->concealed(u, owner)) continue;  // (not men unseen in a wood)
        if (aiDryFoes_ && world_->wading(u)) continue;
        const V3 d = toV3(u.pos) - at;
        const float d2 = d.x * d.x + d.y * d.y;
        if (d2 < bestD2) {
            bestD2 = d2;
            best = u.id;
        }
    }
    return best;
}

namespace {
float dot2(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y; }
V3 dir2(const V3& from, const V3& to) {
    V3 d{to.x - from.x, to.y - from.y, 0};
    return d.length() > 0.001f ? d.normalized() : V3{1, 0, 0};
}
// Casualties that make a squad of this many men shattered: a third left.
bool shatteredSelf(int alive, int total, int wavering) {
    return alive > 0 && ((total >= 4 && alive * 3 <= total) || wavering * 2 >= alive);
}
}  // namespace

bool Battle::aiShattered(const Squad& s) const {
    const auto broken = [&](const Squad& q, int& alive) {
        alive = 0;
        int wavering = 0;
        for (sim::EntityId id : q.members) {
            const sim::Unit& u = world_->units()[id - 1];
            if (!u.alive()) continue;
            ++alive;
            wavering += u.routed || u.wavering();
        }
        return shatteredSelf(alive, static_cast<int>(q.members.size()), wavering);
    };
    int alive;
    if (!broken(s, alive)) return false;
    // Only with someone to fall back on; cornered, they fight on.
    for (const Squad& f : squads_) {
        if (f.owner != s.owner || &f == &s || f.garrison) continue;
        const Role r = roleOf(f.type);
        if (r == Role::Siege || r == Role::Healer) continue;
        int fa;
        if (!broken(f, fa) && fa > 0) return true;
    }
    return false;
}

sim::EntityId Battle::pickFoe(sim::PlayerId owner, const V3& around, float reach, bool mounted) const {
    if (aiSkill_ == AiSkill::Easy) return nearestFoe(owner, around, reach);
    sim::EntityId best = sim::kNoEntity;
    float bestScore = reach;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner == owner || u.routed || u.inAir() || world_->concealed(u, owner)) continue;  // (not men unseen in a wood)
        if (aiDryFoes_ && world_->wading(u)) continue;
        const V3 d = toV3(u.pos) - around;
        const float d2 = d.x * d.x + d.y * d.y;
        if (d2 >= reach * reach) continue;
        // The softer the target, the nearer it counts: horse ride for the
        // archers and the healers, foot only prefer them a little.
        float f = 1.0f;
        if (u.stats.type == static_cast<uint8_t>(UnitType::Hero)) f = 0.7f;
        else
            switch (roleOf(static_cast<UnitType>(u.stats.type))) {
                case Role::Healer: f = 0.45f; break;
                // The one dwarf, the one wizard: the foe's whole blast. Horse ride for them before anyone (foot as before).
                case Role::Caster: f = mounted ? 0.3f : 0.5f; break;
                case Role::Bomber: f = mounted ? 0.3f : 0.55f; break;
                case Role::Siege: f = 0.5f; break;
                case Role::Ranged: f = 0.55f; break;
                default: break;
            }
        if (!mounted) f = (1.0f + f) * 0.5f;
        f *= 0.6f + 0.4f * static_cast<float>(u.hp) / static_cast<float>(std::max(1, u.stats.maxHp));  // the wounded first
        const float score = std::sqrt(d2) * f;
        if (score < bestScore) {
            bestScore = score;
            best = u.id;
        }
    }
    return best;
}

bool Battle::footFront(sim::PlayerId owner, const Squad& except, const V3& dir, float& front) const {
    bool any = false;
    front = -1e30f;
    for (const Squad& f : squads_) {
        if (f.owner != owner || &f == &except || f.garrison || aliveCount(f) == 0) continue;
        if (roleOf(f.type) != Role::Melee || f.type == UnitType::Hero || aiShattered(f)) continue;
        const V3 fc = squadCentre(f, false);
        const float p = dot2(fc, dir);
        if (p > front) {
            front = p;
            any = true;
        }
    }
    return any;
}

bool Battle::armyStrung(const Squad& s, const V3& dir) const {
    // A friend within reach of the army that is well behind this squad: it
    // would arrive piecemeal, alone, ahead of the rest.
    const V3 c = squadCentre(s, false);
    const float mine = dot2(c, dir);
    for (const Squad& f : squads_) {
        if (f.owner != s.owner || &f == &s || f.garrison || aliveCount(f) == 0) continue;
        const Role r = roleOf(f.type);
        if (r == Role::Siege || r == Role::Healer || r == Role::Flier) continue;
        const V3 fc = squadCentre(f, false);
        if ((fc - c).length() < 150.0f && dot2(fc, dir) < mine - 35.0f && !aiShattered(f)) return true;
    }
    return false;
}


bool Battle::aiSiege(sim::PlayerId owner, const V3& from, V3& engines, V3& gate) const {
    // While any of its engines is at work on a standing gate (aimEngines has sent it, and it has a stone left:
    // World::battering), the siege is on: the battery nearest `from` (a camp before each door, or one before the gate and
    // one before a side wall), and the gate being battered. In a town with a flag, only a door of the ring now fought for
    // counts: with the courtyard's doors down the host goes in, whatever its engines still throw at the keep's.
    int at = -1;
    float best = 1e30f;
    const int ring = capture_.active() && !capture_.neutral() ? capture_.stages()[capture_.stage()].ring : CapturePoint::kNoRing;
    for (const Squad& s : squads_) {
        if (s.owner != owner || roleOf(s.type) != Role::Siege || aliveCount(s) == 0) continue;
        for (sim::EntityId id : s.members) {
            const sim::Unit& u = world_->units()[id - 1];
            if (world_->battering(u) && (ring == CapturePoint::kNoRing || worldRegion().gates()[static_cast<size_t>(u.attackGate)].ring == ring)) at = u.attackGate;
        }
        const V3 c = squadCentre(s, false);
        const float d = V3{c.x - from.x, c.y - from.y, 0}.length();
        if (d < best) best = d, engines = c;
    }
    if (at < 0) return false;
    gate = toV3(worldRegion().gates()[static_cast<size_t>(at)].a + worldRegion().gates()[static_cast<size_t>(at)].b) * 0.5f;
    return true;
}

bool Battle::siegeGate(size_t gate) const {
    if (!capture_.active()) return true;
    for (const CapturePoint::Stage& stage : capture_.stages())
        if (worldRegion().gates()[gate].ring == stage.ring) return true;
    return false;
}

bool Battle::aiShellsWalls(const Squad& s) const {
    // A second battery (another of its side's is nearer the gate, and has that work) with the foe's men on a wall-walk within
    // the reach it creeps to (World::creepToWall): left to itself it shells them (World::autoTarget), which is its work, and
    // the gate is battered by one train, not two (a keeper's clock is the gate's strength: battle_capture.h).
    const sim::Region& rg = worldRegion();
    const V3 c = squadCentre(s, false);
    int gate = -1;
    float best = kSiegeScope;
    for (size_t i = 0; i < rg.gates().size(); ++i) {
        const sim::GateState& gs = world_->gates()[i];
        if (gs.broken() || gs.holder == s.owner || gs.holder == sim::GateState::kNoHolder || !siegeGate(i)) continue;
        const V3 g = toV3(rg.gates()[i].a + rg.gates()[i].b) * 0.5f;
        const float d = V3{g.x - c.x, g.y - c.y, 0}.length();
        if (d < best) best = d, gate = static_cast<int>(i);
    }
    if (gate < 0) return false;
    const V3 g = toV3(rg.gates()[static_cast<size_t>(gate)].a + rg.gates()[static_cast<size_t>(gate)].b) * 0.5f;
    bool second = false;
    for (const Squad& o : squads_) {
        if (&o == &s || o.owner != s.owner || roleOf(o.type) != Role::Siege || aliveCount(o) == 0) continue;
        const V3 oc = squadCentre(o, false);
        second = second || V3{oc.x - g.x, oc.y - g.y, 0}.length() < best;
    }
    if (!second) return false;
    for (const sim::Unit& o : world_->units()) {
        if (!o.alive() || o.owner == s.owner || o.inAir() || rg.rampartAt(o.pos.x, o.pos.y, o.pos.z) < 0) continue;
        const V3 p = toV3(o.pos);
        if (V3{p.x - c.x, p.y - c.y, 0}.length() <= kWallReachM) return true;
    }
    return false;
}

bool Battle::aiStorm(size_t q) {
    if (!capture_.active() || capture_.neutral() || capture_.attacker() != kEnemy) return false;
    const Squad& s = squads_[q];
    const V3 c = squadCentre(s, false), pole = toV3(capture_.at());
    if (aiMemo_.size() < squads_.size()) aiMemo_.resize(squads_.size());
    AiMemo& memo = aiMemo_[q];
    // On the pole's ground: at the nearest man who still holds it (the flag climbs when none does), else to the pole.
    if (capture_.onGround(*world_, toSim(c))) {
        const sim::Unit* near = nullptr;
        float best = 1e30f;
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner != capture_.defender() || u.routed || u.inAir() || !capture_.onGround(*world_, u.pos)) continue;
            const V3 p = toV3(u.pos);
            const float d = V3{p.x - c.x, p.y - c.y, 0}.length();
            if (d < best) best = d, near = &u;
        }
        const V3 at = near ? toV3(near->pos) : pole;
        aiFight(q, at, at, 25.0f);
        return true;
    }
    // The door: of the ring now fought for, the one it chose when it set out (it does not change its mind between two
    // doors under the walls' bows). Choosing: the nearest, a door counting kStormWeakM nearer for what it has lost, so
    // that each camp goes in by its own door, both at once, unless its own stands whole and another is down.
    const int ring = capture_.stages()[capture_.stage()].ring;
    int door = memo.stormDoor >= 0 && worldRegion().gates()[static_cast<size_t>(memo.stormDoor)].ring == ring ? memo.stormDoor : -1;
    float bestD = 1e30f;
    const bool chosen = door >= 0;
    for (size_t i = 0; i < worldRegion().gates().size() && !chosen; ++i) {
        const sim::Gate& g = worldRegion().gates()[i];
        if (g.ring != ring) continue;
        const sim::GateState& gs = world_->gates()[i];
        const V3 mid = toV3(g.a + g.b) * 0.5f;
        const float failing = static_cast<float>(g.maxHp - gs.hp) / static_cast<float>(std::max(1, g.maxHp));
        const float d = V3{mid.x - c.x, mid.y - c.y, 0}.length() - kStormWeakM * failing;
        if (d < bestD) bestD = d, door = static_cast<int>(i);
    }
    if (door < 0) return false;
    memo.stormDoor = door;
    bool busy = false;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        busy = busy || (u.alive() && !u.routed && (u.hasMoveTarget || u.engaged || u.foe != sim::kNoEntity || u.targetUnit != sim::kNoEntity));
    }
    const uint32_t now = world_->tick();
    // A door that is not the one it camped before: round to the ground before it first, outside the walls' bowshot (not
    // along the ditch under them, where a host broke before it reached the breach), then in.
    {
        const sim::Gate& g = worldRegion().gates()[static_cast<size_t>(door)];
        const V3 mid = toV3(g.a + g.b) * 0.5f, out = toV3(g.out);
        const V3 rel{c.x - mid.x, c.y - mid.y, 0};
        const float along = rel.dot(out), across = std::abs(rel.x * out.y - rel.y * out.x);
        const bool before = along > 0 && across < std::max(40.0f, along * 0.6f);
        if (!before && memo.stormGate != door) {
            const V3 stage = mid + out * kStormStageM;
            if (V3{stage.x - c.x, stage.y - c.y, 0}.length() > 20.0f) {
                if (!busy || now >= memo.stormAgain) {
                    memo.stormAgain = now + 10 * sim::kTicksPerSecond;
                    // Round the town, not across it: a leg at a time (35 degrees of the circle through the forming-up
                    // place, or its own distance out if that is farther), until the place is in front of it.
                    const V3 mine{c.x - siegeCentre_.x, c.y - siegeCentre_.y, 0}, theirs{stage.x - siegeCentre_.x, stage.y - siegeCentre_.y, 0};
                    const float r = std::max(mine.length(), theirs.length());
                    const V3 u = mine.normalized(), v = theirs.normalized();
                    V3 to = stage;
                    if (u.dot(v) < 0.8f) {
                        const float turn = u.x * v.y - u.y * v.x >= 0 ? 1.0f : -1.0f;
                        constexpr float kCos = 0.819f, kSin = 0.574f;  // (no libm: peers march alike)
                        to = siegeCentre_ + V3{u.x * kCos - u.y * kSin * turn, u.x * kSin * turn + u.y * kCos, 0} * r;
                    }
                    aiForceMarch(q, {std::clamp(to.x, 40.0f, kWorldSize - 40.0f), std::clamp(to.y, 40.0f, kWorldSize - 40.0f), 0});
                }
                return true;
            }
        }
    }
    if (memo.stormGate == door && (busy || now < memo.stormAgain)) return true;  // on its way in
    memo.stormGate = door;
    memo.stormAgain = now + 20 * sim::kTicksPerSecond;
    attackGate(s, door);
    return true;
}

bool Battle::aiBreakOff() {
    if (besiegers_ == 0) return false;
    if (!brokeOff_) {
        // Spent: so few of its fighting men still stand that the storm cannot be made, or has failed. Or of the foot and
        // horse it came with, who make a storm (its bowmen take no courtyard: a host of broken foot behind sixty whole
        // bowmen ground on for twelve minutes before this).
        int standing = 0, storming = 0;
        for (const sim::Unit& u : world_->units()) {
            if (u.owner != kEnemy || !u.alive() || u.routed) continue;
            const Role role = roleOf(static_cast<UnitType>(u.stats.type));
            standing += role != Role::Siege;
            storming += role == Role::Melee;
        }
        if (standing * 100 > besiegers_ * kSpentPct && (stormers_ == 0 || storming * 100 > stormers_ * kSpentPct)) return false;
        brokeOff_ = true;
    }
    // Away from the town, deaf to the foe.
    for (size_t q = 0; q < squads_.size(); ++q) {
        const Squad& s = squads_[q];
        if (s.owner != kEnemy || aliveCount(s) == 0) continue;
        const V3 c = squadCentre(s, false);
        const V3 to = c + dir2(siegeCentre_, c) * 150.0f;
        aiForceMarch(q, {std::clamp(to.x, 40.0f, kWorldSize - 40.0f), std::clamp(to.y, 40.0f, kWorldSize - 40.0f), 0});
    }
    return true;
}

bool Battle::aiBurn(size_t squad) {
    if (squad >= squads_.size()) return false;
    const Squad& s = squads_[squad];
    if (!s.fire || s.garrison || world_->works().empty()) return false;
    const bool bows = s.type == UnitType::Archers;
    const V3 c = squadCentre(s, false);
    // The foe's timber in reach, not yet alight, the nearest first: for bows any work, for bottles what bars horse.
    struct Mark {
        size_t work;
        float d;
        int men;
    };
    std::vector<Mark> marks;
    const auto& works = world_->works();
    for (size_t k = 0; k < works.size(); ++k) {
        const sim::WorkState& w = works[k];
        const sim::PlayerId holder = world_->workHolder(k);
        if (!w.standing() || w.fire > 0 || holder == s.owner || holder == sim::GateState::kNoHolder) continue;
        if (!bows && w.def.kind != sim::Work::Kind::Palisade && w.def.kind != sim::Work::Kind::Abatis) continue;
        const V3 at = toV3((w.def.a + w.def.b) * sim::Fixed::fromRatio(1, 2));
        if (world_->douses(w.def.a)) continue;
        const float d = flat(at - c).length();
        if (d <= kBurnReachM) marks.push_back({k, d, 0});
    }
    std::sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.d < b.d || (a.d == b.d && a.work < b.work); });
    const auto markOf = [&](int32_t work) -> Mark* {
        for (Mark& m : marks)
            if (work >= 0 && m.work == static_cast<size_t>(work)) return &m;
        return nullptr;
    };
    // The men with a store left: those already at an unlit work stay at it; those at one now alight, or down, come off it.
    std::vector<sim::EntityId> free;
    bool busy = false;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive() || u.routed) continue;
        if (bows) {
            if (u.fireArrows <= 0) continue;
            if (Mark* m = markOf(u.attackWork)) {
                ++m->men, busy = true;
            } else {
                if (u.attackWork >= 0) pending_.push_back({s.owner, id, sim::Command::Type::Stop, u.pos});
                free.push_back(id);
            }
        } else if (u.ammo > 0) {
            if (u.hasAttackTarget) busy = true;  // (on his way to throw)
            else free.push_back(id);
        }
    }
    // Stalled (men sent, nothing loosed or thrown for a while: they cannot get to it): given up for a time.
    if (aiBurnWatch_.size() < squads_.size()) aiBurnWatch_.resize(squads_.size());
    BurnWatch& watch = aiBurnWatch_[squad];
    int left = 0;
    for (sim::EntityId id : s.members)
        if (const sim::Unit& u = world_->units()[id - 1]; u.alive()) left += bows ? u.fireArrows : u.ammo;
    const uint32_t now = world_->tick();
    if (now < watch.restUntil) return false;
    if (marks.empty() || (free.empty() && !busy)) {
        watch.since = 0;
        return false;
    }
    if (watch.since == 0 || left != watch.left) watch.since = now, watch.left = left;
    if (now - watch.since > kBurnStallTicks) {
        watch.since = 0, watch.restUntil = now + kBurnRestTicks;
        for (sim::EntityId id : s.members)
            if (const sim::Unit& u = world_->units()[id - 1]; u.alive() && (u.attackWork >= 0 || (!bows && u.hasAttackTarget))) pending_.push_back({s.owner, id, sim::Command::Type::Stop, u.pos});
        return false;
    }
    size_t next = 0;
    for (Mark& m : marks) {
        // Two bowmen to a work (a fire arrow catches two times in three); one bottle to a run, and only to every
        // other run (the fire spreads along the stakes).
        const int want = bows ? 2 : 1;
        if (!bows && (&m - marks.data()) % 2 == 1) continue;
        while (m.men < want && next < free.size()) {
            const sim::EntityId id = free[next++];
            const sim::WorkState& w = works[m.work];
            const sim::Vec3 at = (w.def.a + w.def.b) * sim::Fixed::fromRatio(1, 2);
            sim::Command cmd{s.owner, id, bows ? sim::Command::Type::AttackObject : sim::Command::Type::AttackGround, at};
            if (bows) cmd.object = sim::Command::Object::Work, cmd.objectIndex = static_cast<int32_t>(m.work);
            pending_.push_back(cmd);
            ++m.men, busy = true;
        }
    }
    return busy;
}

void Battle::aiEscort(size_t squad, const V3& engines, const V3& gate) {
    // The engines work from their own reach, and their men keep the line in front of them (World::escortSpot): come up to them, then stand.
    const V3 c = squadCentre(squads_[squad], false);
    if (V3{c.x - engines.x, c.y - engines.y, 0}.length() > 50.0f) aiSteer(squad, engines + dir2(engines, gate) * 12.0f);
    else aiHalt(squad);
}

void Battle::aiFight(size_t squad, const V3& goal, const V3& around, float reach) {
    // As runEnemyAi, for any side, from the simulation's state only.
    if (squad >= squads_.size()) return;
    const Squad& s = squads_[squad];
    const int alive = aliveCount(s);
    if (alive == 0 || standing(s).broken == alive) return;  // routed: beyond orders
    if (onGuard(s)) return;                                 // on guard duty: its own (world_guard.cpp)
    if (aiFormation(squad)) return;       // in a ring, foes on every side: it stands
    const V3 c = squadCentre(s, false);
    const Role role = roleOf(s.type);
    const auto go = [&](const V3& to) {
        if (V3{to.x - c.x, to.y - c.y, 0}.length() > 6.0f) aiSteer(squad, to);
    };
    if (role == Role::Siege) return;  // engines throw from where they stand
    if (role == Role::Scout) {
        aiRaid(squad, goal);  // the hyena-folk are let loose near the foe (world_scavenge.cpp)
        return;
    }
    if (role == Role::Healer) {
        // A little behind the nearest friendly fighting squad.
        float best = 1e30f;
        V3 at = goal;
        for (const Squad& f : squads_) {
            if (f.owner != s.owner || &f == &s || aliveCount(f) == 0 || roleOf(f.type) == Role::Healer) continue;
            const V3 fc = squadCentre(f, false);
            const float d = (fc - c).length();
            if (d < best) {
                best = d;
                at = fc;
            }
        }
        if (best > 15.0f) go(at + (c - at).normalized() * 8.0f);
        return;
    }
    // Stuck (not moving, not fighting) while after a foe: the foe cannot be
    // reached from here (a cliff, a wood packed with men); march to the goal
    // deaf to him for a few looks.
    if (aiMemo_.size() < squads_.size()) aiMemo_.resize(squads_.size());
    AiMemo& memo = aiMemo_[squad];
    bool fighting = false, ordered = false;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        fighting = fighting || u.engaged || u.reloadRemaining > 0;
        ordered = ordered || u.targetUnit != sim::kNoEntity || u.hasMoveTarget;
    }
    const float moved = V3{c.x - memo.last.x, c.y - memo.last.y, 0}.length();
    memo.last = c;
    memo.still = !fighting && ordered && moved < 1.0f ? memo.still + 1 : 0;
    if (memo.still >= 3) {
        memo.still = 0;
        memo.detour = 4;
        aiForceMarch(squad, goal);
        return;
    }
    if (memo.detour > 0) {
        --memo.detour;
        if (V3{goal.x - c.x, goal.y - c.y, 0}.length() > 6.0f) return;  // still on the way round
        memo.detour = 0;
    }
    const bool smart = aiSkill_ != AiSkill::Easy;
    if (memo.rested > 0) --memo.rested;
    const sim::UnitStats stats = sim::unitStats(s.type);
    if (smart) {
        // The shattered fall back on their friends to mend, deaf to the foe,
        // and stay out a few looks before they come back.
        if (memo.retreat > 0) {
            --memo.retreat;
            return;
        }
        const sim::EntityId threat = nearestFoe(s.owner, c, 60.0f);
        if (threat != sim::kNoEntity && aiShattered(s)) {
            const V3 away = dir2(toV3(world_->units()[threat - 1].pos), c);
            const Squad* friendly = nullptr;
            float best = 1e30f;
            for (const Squad& f : squads_) {
                if (f.owner != s.owner || &f == &s || f.garrison || aliveCount(f) == 0 || aiShattered(f)) continue;
                const Role r = roleOf(f.type);
                if (r == Role::Siege) continue;
                const float d = (squadCentre(f, false) - c).length();
                if (d < best) {
                    best = d;
                    friendly = &f;
                }
            }
            if (friendly) {
                // Behind them: on their far side from the foe.
                aiForceMarch(squad, squadCentre(*friendly, false) + away * 14.0f);
                memo.retreat = 4;
                return;
            }
        }
    }
    // The dwarf and the wizard are kept, not spent (battle_satchels.cpp): out of a foe's way, at their mining, behind the foot.
    if (aiPrecious(squad, goal)) return;
    const sim::EntityId foe = pickFoe(s.owner, around, reach, stats.mounted);
    if (foe == sim::kNoEntity) {
        go(goal);
        return;
    }
    const V3 fp = toV3(world_->units()[foe - 1].pos);
    const float dist = V3{fp.x - c.x, fp.y - c.y, 0}.length();
    const float range = static_cast<float>(stats.ranged.autoRange.toDouble());
    const V3 fdir = dir2(c, fp);
    if (smart && dist > 60.0f && role != Role::Flier && role != Role::Ranged && role != Role::Caster && s.type != UnitType::Hero) {
        // Mass before engaging: nobody marches in ahead of the army, for a while.
        bool joined = false;
        for (const Squad& f : squads_)
            for (sim::EntityId id : f.members)
                if (f.owner == s.owner && world_->units()[id - 1].alive() && world_->units()[id - 1].engaged) joined = true;
        if (!joined && memo.rested == 0 && armyStrung(s, fdir)) {
            if (++memo.waited <= 8) {
                aiHalt(squad);
                return;
            }
            memo.waited = 0;
            memo.rested = 10;  // the laggard is not coming: go
        } else if (!armyStrung(s, fdir)) {
            memo.waited = 0;
        }
    }
    V3 flank;
    const bool covered = (smart && (role == Role::Ranged || s.type == UnitType::Hero)) || role == Role::Caster || role == Role::Bomber;
    float front = 0;
    if (covered && footFront(s.owner, s, fdir, front)) {
        // Behind the foot: the archers and the lord never stand ahead of it.
        const float gap = s.type == UnitType::Hero ? 10.0f : 7.0f;
        const float limit = front - gap;
        const float mine = dot2(c, fdir);
        const float keep = range > 0 ? range * 0.8f : 0.0f;
        if (mine > limit + 2.0f) {
            aiSteer(squad, c - fdir * (mine - limit));  // back through the line
        } else if (range > 0 && dist > keep) {
            const float room = limit - mine;
            if (room > 3.0f) aiSteer(squad, c + fdir * std::min(dist - keep + 4, room));  // on with the foot, not past
            else aiHalt(squad);
        } else if (s.type == UnitType::Hero && dist > 20.0f) {
            const float room = limit - mine;
            if (room > 3.0f) aiSteer(squad, c + fdir * room);
            else aiHalt(squad);
        } else if (range > 0) {
            aiHalt(squad);
        }
        if (range > 0 || s.type == UnitType::Hero) return;
    }
    if (stats.mounted && role == Role::Melee && flankPoint(s, flank)) {
        aiSteer(squad, flank);  // round a foe locked in melee, into its flank or rear
    } else if (range > 0 && (role != Role::Flier || aiArmed(s))) {
        // A good bowshot off, then they shoot on their own (a dragon too, while it has fire: left to itself it breathes on
        // a knot of men, not on one, and an order to attack would spend its six breaths on the first man it met).
        const float keep = range * 0.8f;
        if (dist > keep) aiSteer(squad, c + (fp - c) * ((dist - keep + 4) / dist));
        else if (role != Role::Bomber) aiHalt(squad);  // (a grenadier in range lays a satchel and steps back from it: no halt)
    } else if (dist < (stats.mounted ? 90.0f : 30.0f)) {  // (horse from farther off: an attack is ridden at the gallop, a march is not)
        aiAttack(squad, foe);
    } else {
        aiSteer(squad, fp);
    }
}

}  // namespace illyria::game
