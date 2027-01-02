// Attacks and the markers that show orders (docs/GAME_DESIGN.md §4.1.2):
// going after one soldier (of either side), at a gate, wall, house or tree,
// at the ground; the force march; what lies under the finger and what a tap
// there would do (the desktop's cursor); and where everyone is going.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

#include "illyria/game/battle.h"

namespace illyria::game {

using sim::UnitType;

namespace {

constexpr float kSquadTapRadiusPx = 48.0f;
// Within this of a wall's line on the ground, the tap is on the wall.
constexpr float kWallPickMetres = 2.5f;
// A house or tree: the ground within this of it, or its middle within this many pixels.
constexpr float kObstaclePickMetres = 1.0f;
constexpr float kObstaclePickPx = 26.0f;
// Order markers show this long after an order even when not selected.
constexpr uint32_t kMarkTicks = sim::kTicksPerSecond * 5 / 2;
// Closer than this to his marker, a soldier is there (it is hidden).
constexpr float kArrivedMetres = 0.6f;
// Higher than this above the ground, a point is on (or over) a deck.
constexpr float kOnDeck = 0.12f;

bool attackable(sim::Obstacle::Kind k) {
    return k == sim::Obstacle::Kind::House || k == sim::Obstacle::Kind::Pine || k == sim::Obstacle::Kind::Oak;
}

float segDist(const V3& p, const V3& a, const V3& b) {
    const V3 ab{b.x - a.x, b.y - a.y, 0};
    const float len2 = ab.x * ab.x + ab.y * ab.y;
    const float t = len2 > 0 ? std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2, 0.0f, 1.0f) : 0.0f;
    const float dx = p.x - (a.x + ab.x * t), dy = p.y - (a.y + ab.y * t);
    return std::sqrt(dx * dx + dy * dy);
}

}  // namespace

void Battle::settleOrders(size_t first) {
    if (appending_) {
        for (size_t i = first; i < pending_.size(); ++i) {
            sim::Command& c = pending_[i];
            if (c.player != local_) continue;
            switch (c.type) {
                case sim::Command::Type::Move:
                case sim::Command::Type::AttackUnit:
                case sim::Command::Type::AttackGround:
                case sim::Command::Type::AttackGate:
                case sim::Command::Type::AttackObject:
                case sim::Command::Type::Detonate:
                case sim::Command::Type::TakeSatchel:
                case sim::Command::Type::Spring:
                case sim::Command::Type::LaySatchel: c.queue = true; break;
                case sim::Command::Type::LightFuse:  // (lit at once, never waiting)
                case sim::Command::Type::Stop:
                case sim::Command::Type::Raid:
                case sim::Command::Type::SetGate:
                case sim::Command::Type::SetStance:
                case sim::Command::Type::Rally:
                case sim::Command::Type::HoldFire:
                case sim::Command::Type::Guard:
                case sim::Command::Type::SetFormation:
                case sim::Command::Type::Sortie:  // (a sortie is begun at once: its ride back is its own)
                case sim::Command::Type::Answer: break;
            }
        }
    }
    if (!planning_) return;
    // Held, not sent: every order of a man of ours (a gate's pin is not a man's order and goes at once).
    std::vector<sim::Command> kept(pending_.begin() + static_cast<std::ptrdiff_t>(first), pending_.end());
    pending_.resize(first);
    for (const sim::Command& c : kept) {
        if (c.player != local_ || c.type == sim::Command::Type::SetGate || c.type == sim::Command::Type::Stop) {
            pending_.push_back(c);
            continue;
        }
        if (!c.queue) {
            // As it would replace them when sent.
            std::erase_if(plan_, [&](const Planned& p) { return !p.far && p.cmd.unit == c.unit; });
        }
        Planned p;
        p.cmd = c;
        p.man = conquest_ && c.unit != sim::kNoEntity && c.unit <= manOfUnit_.size() ? manOfUnit_[c.unit - 1] : 0;
        p.seq = ++planSeq_;
        plan_.push_back(std::move(p));
    }
}

void Battle::setPlanning(bool on) {
    if (on == planning_) return;
    if (!on) return releasePlan();
    planning_ = true;
}

sim::EntityId Battle::unitOfPlanned(const Planned& p) const {
    if (!conquest_) return p.cmd.unit;
    for (size_t i = 0; i < manOfUnit_.size(); ++i)
        if (manOfUnit_[i] == p.man && p.man != 0) return static_cast<sim::EntityId>(i + 1);
    return sim::kNoEntity;
}

void Battle::releasePlan() {
    planning_ = false;
    std::vector<Planned> held;
    held.swap(plan_);
    std::stable_sort(held.begin(), held.end(), [](const Planned& a, const Planned& b) { return a.seq < b.seq; });
    for (Planned& p : held) {
        if (p.far) {
            marchArmies(p.armies, p.to);
            continue;
        }
        const sim::EntityId id = unitOfPlanned(p);
        if (id == sim::kNoEntity || id > world_->units().size() || !world_->units()[id - 1].alive()) continue;  // dead before the release
        p.cmd.unit = id;
        pending_.push_back(p.cmd);
    }
}

void Battle::discardPlan() {
    plan_.clear();
    planning_ = false;
}

void Battle::markOrdered(const std::vector<sim::EntityId>& units) {
    ++ordersGiven_;
    if (orderTick_.size() < world_->units().size()) orderTick_.resize(world_->units().size(), UINT32_MAX);
    for (sim::EntityId id : units)
        if (controllable(world_->units()[id - 1])) orderTick_[id - 1] = world_->tick();  // an ally's orders are his own business
}

void Battle::say(const std::string& notice) {
    notice_ = notice;
    noticeTick_ = world_->tick();
}

sim::EntityId Battle::nearestOf(const std::vector<sim::EntityId>& ids, const V3& p) const {
    sim::EntityId best = sim::kNoEntity;
    float bestD = 1e30f;
    for (sim::EntityId id : ids) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        const V3 d = toV3(u.pos) - p;
        const float d2 = d.x * d.x + d.y * d.y;
        if (d2 < bestD) {
            bestD = d2;
            best = id;
        }
    }
    return best;
}

// Engage: at that man's whole squad, together, each man at whom he meets of it (World::engageStep). The plain click on a foe.
void Battle::orderEngage(sim::EntityId target) {
    const sim::Unit* t = world_->findUnit(target);
    if (t == nullptr || !t->alive()) return;
    if (t->owner == local_) return orderAttackUnit(target);
    if (marchOrder(toV3(t->pos))) return answer(Situation::Attack, selection_);
    const std::vector<sim::EntityId> mine = selectedAlive();
    if (mine.empty()) return;
    // Not at hands' reach yet: the men on foot go up together, in their formation, and the march gives way to the fight as
    // each comes near (World::engageNow). Horse go in at the gallop, each his own way.
    std::vector<sim::EntityId> together;
    if ((toV3(world_->units()[nearestOf(mine, toV3(t->pos)) - 1].pos) - toV3(t->pos)).length() > kEngageMetres)
        for (sim::EntityId id : mine)
            if (!world_->units()[id - 1].stats.mounted) together.push_back(id);
    if (!together.empty()) marchSelection(together, toV3(t->pos), nullptr, false);
    else ++marches_;
    for (sim::EntityId id : mine) {
        sim::Command c{local_, id, sim::Command::Type::AttackUnit, t->pos};
        c.targetUnit = target;
        c.engage = true;
        c.band = marches_;
        c.queue = c.march = std::find(together.begin(), together.end(), id) != together.end();
        pending_.push_back(c);
    }
    markOrdered(mine);
    answer(Situation::Attack, mine);
}

// That one man, whatever it costs (Attack, then a click on him; Ctrl + click): deaf to everyone else on the way.
void Battle::orderAttackUnit(sim::EntityId target) {
    const sim::Unit* t = world_->findUnit(target);
    if (t == nullptr || !t->alive()) return;
    std::vector<sim::EntityId> mine = selectedAlive();
    std::erase(mine, target);
    // Out of the men's reach: they march against his place, and the fight is where they meet.
    if (marchOrder(toV3(t->pos))) return answer(Situation::Attack, selection_);
    if (mine.empty()) return;
    // A foe a good way off: the men who close with him go together at the slowest's pace, as for a march, and fight whom
    // they meet; else the hero and the healers (the quickest) arrive first, alone, and the rest come in one at a time.
    // (Missile troops keep to the order: they stop at a bowshot and loose.)
    std::vector<sim::EntityId> together;
    if (t->owner != local_ && (centreOf(mine) - toV3(t->pos)).length() > kGatherMetres) {
        // (Not horse: riders ordered at a foe go for him at the gallop and strike with it, each his own way in; a march at
        // the squad's pace would bring them up at a walk to stop in front of him.)
        for (sim::EntityId id : mine)
            if (world_->units()[id - 1].stats.ranged.muzzleSpeed <= sim::Fixed::zero() && !world_->units()[id - 1].stats.mounted) together.push_back(id);
        std::erase_if(mine, [&](sim::EntityId id) { return std::find(together.begin(), together.end(), id) != together.end(); });
        marchSelection(together, toV3(t->pos), nullptr, t->owner != local_);
    }
    const auto attack = [&](sim::EntityId id, bool afterTheMarch) {
        const sim::Unit& u = world_->units()[id - 1];
        sim::Command c{local_, id, sim::Command::Type::AttackUnit, t->pos};
        c.targetUnit = target;
        c.queue = c.march = afterTheMarch;
        // The squad-mate left behind (nearest him) is whom he goes back to.
        if (const int s = squadOfUnit_[id - 1]; s >= 0) {
            std::vector<sim::EntityId> stay;
            for (sim::EntityId m : squads_[static_cast<size_t>(s)].members)
                if (m != target && !isSelected(m)) stay.push_back(m);
            c.rally = nearestOf(stay, toV3(u.pos));
        }
        pending_.push_back(c);
    };
    // The march is to where he stood when they were sent, and he may not wait there: the order to go for him stands behind it
    // (Command::queue), so that they come up together and it is still him they are after.
    for (sim::EntityId id : together) attack(id, true);
    for (sim::EntityId id : mine) attack(id, false);
    mine.insert(mine.end(), together.begin(), together.end());
    markOrdered(mine);
    answer(Situation::Attack, mine);
    if (t->owner == local_) say("Attacking our own!");
}

void Battle::orderAttackGround(const V3& at, bool powers) {
    if (marchOrder(at)) return answer(Situation::Attack, selection_);
    std::vector<sim::EntityId> mine = selectedAlive();
    if (mine.empty()) return;
    // One shot each, and it is done (the owner, 2027-01-02: "it keeps attacking it and uses all your special units' powers"). Who
    // throws fire (a wizard, a dwarf, a rider with a bottle) is left out of it unless that is what was asked for.
    if (!powers) {
        std::erase_if(mine, [&](sim::EntityId id) {
            const auto& r = world_->units()[id - 1].stats.ranged;
            return r.muzzleSpeed > sim::Fixed::zero() && r.kind != sim::ProjectileKind::Arrow && r.kind != sim::ProjectileKind::Stone;
        });
        if (mine.empty()) return refuse("Press Z, then click, to throw fire");
    }
    std::vector<sim::EntityId> march;
    for (sim::EntityId id : mine) {
        if (world_->units()[id - 1].stats.ranged.muzzleSpeed > sim::Fixed::zero()) issue(local_, id, sim::Command::Type::AttackGround, at), pending_.back().engage = true;
        else march.push_back(id);
    }
    // The rest march there, fighting whoever they meet on the way.
    marchSelection(march, at, nullptr, false);
    markOrdered(mine);
    answer(Situation::Attack, mine);
}

bool Battle::selectionHasFireArrows() const {
    for (sim::EntityId id : selectedAlive())
        if (world_->units()[id - 1].fireArrows > 0) return true;
    return false;
}

void Battle::orderFireArrows(const V3& at, bool queue) {
    std::vector<sim::EntityId> bows;
    for (sim::EntityId id : selectedAlive())
        if (world_->units()[id - 1].fireArrows > 0) bows.push_back(id);
    if (bows.empty()) return refuse("No fire arrows left");
    if (world_->douses(toSim(at))) {
        say("Nothing burns in water");
        return;
    }
    for (sim::EntityId id : bows) {
        issue(local_, id, sim::Command::Type::AttackGround, at);
        pending_.back().force = true;
        pending_.back().queue = queue;
    }
    markOrdered(bows);
    answer(Situation::Attack, bows);
}

void Battle::orderLaySatchels(const V3& at, bool queue) {
    // What a dwarf has been told to lay and has not yet been handed to the world (a deployment's clicks wait in pending_).
    const auto promised = [&](sim::EntityId id) {
        int n = 0;
        for (const sim::Command& c : pending_) n += c.unit == id && c.type == sim::Command::Type::LaySatchel;
        for (const Planned& p : plan_) n += p.cmd.unit == id && p.cmd.type == sim::Command::Type::LaySatchel;
        return n;
    };
    const std::vector<sim::EntityId> mine = selectedAlive();
    std::vector<sim::EntityId> layers;
    for (sim::EntityId id : mine)
        if (world_->units()[id - 1].satchels > 0) layers.push_back(id);
    if (layers.empty()) {
        refuse("No satchels to lay");
        return;
    }
    // One charge a click, laid by the dwarf of them who carries the most (the nearer of equals): his fellow keeps his
    // place, and his bottles. Water: a satchel there is dead, and none is laid.
    if (world_->douses(toSim(at))) {
        say("Not in water");
        return;
    }
    sim::EntityId who = layers.front();
    for (sim::EntityId id : layers) {
        const sim::Unit& u = world_->units()[id - 1];
        const sim::Unit& best = world_->units()[who - 1];
        // (Counting what he is already bound to lay: a line is shared out between them.)
        const int left = u.satchels - static_cast<int>(u.queue.size()) - (u.layOrdered ? 1 : 0) - promised(id);
        const int bestLeft = best.satchels - static_cast<int>(best.queue.size()) - (best.layOrdered ? 1 : 0) - promised(who);
        if (left > bestLeft || (left == bestLeft && (toV3(u.pos) - at).length() < (toV3(best.pos) - at).length())) who = id;
    }
    issue(local_, who, sim::Command::Type::LaySatchel, at);
    pending_.back().queue = queue;
    // The deployment: the charges are laid before the battle begins (within 160 m of him, clear of the foe), and lie
    // there when it does. Farther off he walks there once it has begun.
    pending_.back().force = deploy_ && !conquest_;
    layers = {who};
    markOrdered(layers);
    answer(Situation::Attack, layers);
}

V3 Battle::headedFor(const Squad& s) const {
    V3 sum;
    int n = 0;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        V3 at = toV3(u.hasMoveTarget ? u.moveTarget : u.pos);
        for (const sim::Command& c : pending_)
            if (c.unit == id && c.type == sim::Command::Type::Move) at = toV3(c.target);
        sum = sum + at;
        ++n;
    }
    return n ? sum * (1.0f / static_cast<float>(n)) : sum;
}

bool Battle::selectionRaids() const {
    for (sim::EntityId id : selectedAlive())
        if (world_->units()[id - 1].stats.scavenge.sight > sim::Fixed::zero()) return true;
    return false;
}

bool Battle::selectionLaysSatchels() const {
    for (sim::EntityId id : selectedAlive())
        if (world_->units()[id - 1].satchels > 0) return true;
    return false;
}

bool Battle::orderRaid() {
    OrderScope scope(*this, false);
    std::vector<sim::EntityId> raiders;
    for (sim::EntityId id : selectedAlive())
        if (world_->units()[id - 1].stats.scavenge.sight > sim::Fixed::zero()) raiders.push_back(id);
    if (raiders.empty()) {
        refuse("Only the hyena-folk raid");
        return false;
    }
    // At once, from where they stand: a raid needs no target.
    for (sim::EntityId id : raiders) issue(local_, id, sim::Command::Type::Raid, {});
    markOrdered(raiders);
    answer(Situation::Attack, raiders);
    return true;
}

void Battle::detonateAction() {
    if (orderMode_ == OrderMode::Detonate) {
        orderMode_ = OrderMode::Normal;  // pressed again: let go
        return;
    }
    if (selectionSparks()) orderMode_ = OrderMode::Detonate;
    else say("Select a dwarf or a wizard");
}

void Battle::specialAction() {
    if (orderMode_ == OrderMode::LaySatchel || orderMode_ == OrderMode::FireArrows) {
        orderMode_ = OrderMode::Normal;  // pressed again: let go
        return;
    }
    const bool raid = selectionRaids(), satchels = selectionLaysSatchels();
    if (raid) orderRaid();
    if (satchels) orderMode_ = OrderMode::LaySatchel;
    if (raid || satchels) return;
    if (selectionHasFireArrows()) {
        orderMode_ = OrderMode::FireArrows;
        return;
    }
    // Archers without them: why, and where they are to be had.
    for (sim::EntityId id : selectedAlive()) {
        const sim::UnitStats& st = world_->units()[id - 1].stats;
        if (static_cast<UnitType>(st.type) != UnitType::Archers) continue;
        return refuse(st.fireArrows > 0 ? "No fire arrows left" : "These archers have no fire arrows: buy them with the squad, or in a town");
    }
    refuse("Nothing special to do: grenadiers lay satchels, archers loose fire arrows, the hyena-folk raid");
}

void Battle::orderForceMarch(const V3& to, const V3* facing) {
    if (marchOrder(to)) return answer(Situation::Move, selection_);
    const std::vector<sim::EntityId> mine = selectedAlive();
    if (mine.empty()) return;
    marchSelection(mine, to, facing, true);
    answer(Situation::Move, mine);
}

bool Battle::selectionRides() const {
    const std::vector<sim::EntityId> mine = selectedAlive();
    for (sim::EntityId id : mine) {
        const sim::UnitStats& s = world_->units()[id - 1].stats;
        if (!s.mounted || s.melee.damage == 0) return false;
    }
    return !mine.empty();
}

bool Battle::workIsFoes(int index) const {
    if (index < 0 || static_cast<size_t>(index) >= world_->works().size()) return false;
    const sim::PlayerId holder = world_->workHolder(static_cast<size_t>(index));
    if (holder == sim::GateState::kNoHolder) return world_->works()[static_cast<size_t>(index)].def.kind != sim::Work::Kind::Watchtower;
    return holder != local_;
}

bool Battle::onDeck(const Camera& camera, int index, float x, float y, float pixelScale) const {
    const sim::WorkState& w = world_->works()[static_cast<size_t>(index)];
    if (!w.standing() || w.def.kind != sim::Work::Kind::Watchtower) return false;
    // Inside the platform and its railing as they stand on the screen, or (from far off) near its middle.
    const V3 top = toV3(w.def.a) + V3{0, 0, static_cast<float>(w.def.height.toDouble())}, out = toV3(w.def.out), side{-out.y, out.x, 0};
    const float half = static_cast<float>(w.def.halfThick.toDouble());
    float px, py, x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int k = 0; k < 8; ++k) {
        if (!camera.project(top + out * (k & 1 ? half : -half) + side * (k & 2 ? half : -half) + V3{0, 0, k & 4 ? 1.1f : 0.0f}, px, py)) return false;
        x0 = std::min(x0, px), x1 = std::max(x1, px), y0 = std::min(y0, py), y1 = std::max(y1, py);
    }
    if (x >= x0 && x <= x1 && y >= y0 && y <= y1) return true;
    if (!camera.project(top + V3{0, 0, 0.5f}, px, py)) return false;
    return (px - x) * (px - x) + (py - y) * (py - y) < kObstaclePickPx * pixelScale * kObstaclePickPx * pixelScale;
}

bool Battle::canClimbTo(int index) const {
    if (index < 0 || static_cast<size_t>(index) >= world_->works().size()) return false;
    const sim::WorkState& w = world_->works()[static_cast<size_t>(index)];
    if (!w.standing() || w.def.kind != sim::Work::Kind::Watchtower || w.fire > 0 || world_->perchedOn(static_cast<size_t>(index)) >= sim::World::kPerchPlaces) return false;
    for (const sim::Unit& u : world_->units())
        if (u.alive() && u.owner != local_ && u.perch == index) return false;
    for (sim::EntityId id : selectedAlive())
        if (sim::World::canClimb(world_->units()[id - 1])) return true;
    return false;
}

void Battle::orderClimb(int index) {
    const V3 at = toV3(world_->works()[static_cast<size_t>(index)].def.a);
    std::vector<sim::EntityId> able;
    for (sim::EntityId id : selectedAlive())
        if (const sim::Unit& u = world_->units()[id - 1]; sim::World::canClimb(u) && u.perch != index) able.push_back(id);
    const auto bow = [&](sim::EntityId id) { return world_->units()[id - 1].stats.ranged.kind == sim::ProjectileKind::Arrow && world_->units()[id - 1].stats.ranged.muzzleSpeed > sim::Fixed::zero(); };
    std::stable_sort(able.begin(), able.end(), [&](sim::EntityId a, sim::EntityId b) {
        if (bow(a) != bow(b)) return bow(a);
        return (toV3(world_->units()[a - 1].pos) - at).length() < (toV3(world_->units()[b - 1].pos) - at).length();
    });
    able.resize(std::min(able.size(), static_cast<size_t>(std::max(0, sim::World::kPerchPlaces - world_->perchedOn(static_cast<size_t>(index))))));
    if (able.empty()) return;
    for (sim::EntityId id : able) {
        issue(local_, id, sim::Command::Type::Move, at);
        pending_.back().occupy = true;
    }
    markOrdered(able);
    answer(Situation::Move, able);
}

bool Battle::isEngine(sim::EntityId id) const {
    const sim::Unit* u = world_->findUnit(id);
    return u && u->alive() && roleOf(static_cast<UnitType>(u->stats.type)) == Role::Siege;
}

void Battle::orderSortie(sim::EntityId engine) {
    const std::vector<sim::EntityId> mine = selectedAlive();
    if (mine.empty()) return;
    const sim::Unit* e = world_->findUnit(engine);
    if (!e) return;
    // The light horse ride the sortie (out, the bottle, the sword, and home: world_sortie.cpp); heavier horse in the
    // selection go at the engine as at any foe. The line says which, with the count.
    int riders = 0, others = 0;
    for (sim::EntityId id : mine) {
        const bool rides = sim::World::sortieRider(world_->units()[id - 1].stats);
        sim::Command c{local_, id, rides ? sim::Command::Type::Sortie : sim::Command::Type::AttackUnit, e->pos};
        c.targetUnit = engine;
        pending_.push_back(c);
        ++(rides ? riders : others);
    }
    markOrdered(mine);
    answer(Situation::Attack, mine);
    if (riders > 0) say("Sortie at the engine: " + std::to_string(riders) + (riders == 1 ? " rider" : " riders") + (others > 0 ? ", " + std::to_string(others) + " more attack it" : ""));
    else say("Only light horse ride a sortie. " + std::to_string(others) + " attack the engine");
}

sim::EntityId Battle::engineNear(const V3& at, float reach) const {
    sim::EntityId best = sim::kNoEntity;
    float bestD = reach;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner == local_ || roleOf(static_cast<UnitType>(u.stats.type)) != Role::Siege) continue;
        const V3 p = toV3(u.pos);
        const float d = V3{p.x - at.x, p.y - at.y, 0}.length();
        if (d < bestD) bestD = d, best = u.id;
    }
    return best;
}

void Battle::orderAttackObject(const Pick& pick) {
    if (marchOrder(pick.at)) return answer(Situation::Attack, selection_);
    const std::vector<sim::EntityId> mine = selectedAlive();
    if (mine.empty()) return;
    if (pick.kind == Pick::Kind::Work) {
        // Timber: engines and bombers smash it, bowmen loose fire arrows at it (those with none cannot), the rest hack it.
        std::vector<sim::EntityId> able;
        for (sim::EntityId id : mine) {
            const sim::Unit& u = world_->units()[id - 1];
            const bool bow = u.stats.ranged.kind == sim::ProjectileKind::Arrow && u.stats.ranged.muzzleSpeed > sim::Fixed::zero();
            if ((bow && u.fireArrows <= 0) || (!bow && !sim::World::canBatter(u.stats) && u.stats.melee.damage == 0)) continue;
            able.push_back(id);
        }
        if (able.empty()) {
            refuse("Plain arrows do nothing to timber");
            return;
        }
        for (sim::EntityId id : able) {
            sim::Command c{local_, id, sim::Command::Type::AttackObject, toSim(pick.at)};
            c.object = sim::Command::Object::Work;
            c.objectIndex = pick.index;
            pending_.push_back(c);
        }
        markOrdered(able);
        answer(Situation::Attack, able);
        return;
    }
    if (pick.kind == Pick::Kind::Gate) {
        // Missile troops shoot the doors; the rest go through, hacking at them.
        const sim::Gate& g = worldRegion().gates()[static_cast<size_t>(pick.index)];
        if (!world_->gates()[static_cast<size_t>(pick.index)].broken() &&
            std::all_of(mine.begin(), mine.end(), [&](sim::EntityId id) { return isEngine(id) && !sim::World::armed(world_->units()[id - 1]); })) {
            refuse(mine.size() == 1 ? "The catapult has no stones left" : "The catapults have no stones left");
            return;
        }
        std::vector<sim::EntityId> through;
        for (sim::EntityId id : mine) {
            const bool down = world_->gates()[static_cast<size_t>(pick.index)].broken();  // (a breach: nothing to shoot at)
            if (down && sim::World::canBatter(world_->units()[id - 1].stats) && roleOf(static_cast<UnitType>(world_->units()[id - 1].stats.type)) == Role::Siege) continue;
            if (!down && world_->units()[id - 1].stats.ranged.muzzleSpeed > sim::Fixed::zero()) {
                sim::Command c{local_, id, sim::Command::Type::AttackObject, g.a};
                c.object = sim::Command::Object::Gate;
                c.objectIndex = pick.index;
                pending_.push_back(c);
            } else {
                through.push_back(id);
            }
        }
        stormGate(local_, through, selFormation_, pick.index);
        markOrdered(mine);
        answer(Situation::Attack, mine);
        return;
    }
    // A wall, a house or a tree: only what flies and bursts harms anyone there.
    std::vector<sim::EntityId> able;
    for (sim::EntityId id : mine)
        if (sim::World::canBatter(world_->units()[id - 1].stats)) able.push_back(id);
    if (able.empty()) {
        refuse(pick.kind == Pick::Kind::Wall ? "Only engines, grenadiers and wizards can strike at a wall"
                                          : "Only engines, grenadiers and wizards can strike at that");
        return;
    }
    for (sim::EntityId id : able) {
        sim::Command c{local_, id, sim::Command::Type::AttackObject, toSim(pick.at)};
        c.object = pick.kind == Pick::Kind::Wall ? sim::Command::Object::Wall : sim::Command::Object::Obstacle;
        c.objectIndex = pick.index;
        pending_.push_back(c);
    }
    markOrdered(able);
    answer(Situation::Attack, able);
}

bool Battle::pickFloor(const Camera& camera, float x, float y, V3& hit) const {
    V3 o, d;
    camera.ray(x, y, o, d);
    // Solid: below the ground, inside a wall's stone (below its top), or just
    // under a deck's floor (a wall-walk, a ramp, a bridge: not far under a
    // bridge, where a ray may pass beneath it).
    constexpr float kDeckSlab = 1.5f;
    const auto& walls = worldRegion().walls();
    const auto solid = [&](const V3& p) {
        if (p.z <= heightAt(p.x, p.y)) return true;
        if (!inWorld(p.x, p.y)) return false;
        for (const sim::WallSeg& w : walls)
            if (p.z <= static_cast<float>(w.top.toDouble()) &&
                segDist(p, toV3(w.a), toV3(w.b)) <= static_cast<float>(w.halfThick.toDouble()))
                return true;
        sim::Fixed deck;
        return worldRegion().deckBelow(toFixed(p.x), toFixed(p.y), toFixed(p.z + kDeckSlab), deck) && static_cast<float>(deck.toDouble()) >= p.z;
    };
    const float maxT = camera.distance() * 6.0f + 2000.0f;
    const float step = std::max(0.25f, camera.distance() * 0.004f);
    float prevT = 0;
    for (float t = step; t < maxT; t += step) {
        if (!solid(o + d * t)) {
            prevT = t;
            continue;
        }
        float lo = prevT, hi = t;
        for (int i = 0; i < 16; ++i) {
            const float mid = (lo + hi) / 2;
            (solid(o + d * mid) ? hi : lo) = mid;
        }
        hit = o + d * hi;
        // A wall's stone struck (its face, its parapet): onto its walk, at that
        // point along it.
        bool onWall = false;
        for (const sim::WallSeg& w : walls) {
            const V3 wa = toV3(w.a), wb = toV3(w.b);
            if (hit.z > static_cast<float>(w.top.toDouble()) + 0.05f || segDist(hit, wa, wb) > static_cast<float>(w.halfThick.toDouble()) + 0.05f)
                continue;
            const V3 ab{wb.x - wa.x, wb.y - wa.y, 0};
            const float len2 = ab.x * ab.x + ab.y * ab.y;
            const float t = len2 > 0 ? std::clamp(((hit.x - wa.x) * ab.x + (hit.y - wa.y) * ab.y) / len2, 0.0f, 1.0f) : 0.0f;
            hit.x = wa.x + ab.x * t;
            hit.y = wa.y + ab.y * t;
            onWall = true;
            break;
        }
        // On what a man would stand there: the deck over the spot (a wall-walk,
        // a ramp, a bridge), else the ground.
        sim::Fixed deck;
        const float ground = heightAt(hit.x, hit.y);
        if (inWorld(hit.x, hit.y) && worldRegion().deckBelow(toFixed(hit.x), toFixed(hit.y), toFixed(hit.z + 40.0f), deck) &&
            static_cast<float>(deck.toDouble()) > ground + 0.3f && (onWall || static_cast<float>(deck.toDouble()) >= hit.z - 0.3f))
            hit.z = static_cast<float>(deck.toDouble());
        else
            hit.z = std::max(hit.z, ground);
        return true;
    }
    return false;
}

Battle::Pick Battle::pickAt(const Camera& camera, float x, float y, float pixelScale) const {
    Pick p;
    const auto& units = world_->units();
    const ManPick man = manPick(camera, x, y, pixelScale);
    // Engines alone, on a foe's doors: the doors, whoever stands over or before them.
    const auto enginesAtDoors = [&] {
        const int g = gateAt(camera, x, y, pixelScale);
        if (g < 0 || gateIsOurs(g) || world_->gates()[static_cast<size_t>(g)].broken() || !onDoors(camera, static_cast<size_t>(g), x, y, pixelScale)) return false;
        const std::vector<sim::EntityId> mine = selectedAlive();
        return !mine.empty() && std::all_of(mine.begin(), mine.end(), [&](sim::EntityId id) { return isEngine(id); });
    };
    if (man.kind == ManPick::Kind::Unit && !(units[man.index].owner != local_ && enginesAtDoors())) {
        const size_t u = man.index;
        p.kind = units[u].owner == local_ ? Pick::Kind::Own : Pick::Kind::Enemy;
        p.index = static_cast<int>(u);
        p.squad = squadOfUnit_[u];
        p.at = unitPosition(u);
        return p;
    }
    if (const int g = gateAt(camera, x, y, pixelScale); g >= 0) {
        p.kind = Pick::Kind::Gate;
        p.index = g;
        p.at = toV3(worldRegion().gates()[static_cast<size_t>(g)].a + worldRegion().gates()[static_cast<size_t>(g)].b) * 0.5f;
        return p;
    }
    // Zoomed far out, soldiers are specks: the nearest squad centre.
    {
        float best = kSquadTapRadiusPx * pixelScale * kSquadTapRadiusPx * pixelScale;
        for (size_t s = 0; s < squads_.size(); ++s) {
            if (aliveCount(squads_[s]) == 0) continue;
            float px, py;
            if (!camera.project(squadCentre(squads_[s]), px, py)) continue;
            const float d2 = (px - x) * (px - x) + (py - y) * (py - y);
            if (d2 < best) {
                best = d2;
                p.kind = squads_[s].owner == local_ ? Pick::Kind::Own : Pick::Kind::Enemy;
                p.squad = static_cast<int>(s);
                p.at = squadCentre(squads_[s]);
            }
        }
        if (p.kind != Pick::Kind::None) return p;
    }
    V3 ground;
    if (!pickFloor(camera, x, y, ground)) return p;
    p.kind = Pick::Kind::Ground;
    p.at = ground;
    if (!conquest_ && pickPiece(camera, x, y, ground, pixelScale, p)) return p;
    // A timber work at the tap: its footprint, or a watchtower's platform on the screen.
    // (Foes up on a watchtower are what a click on it means, its platform or its legs: the one nearest the pointer. Its timber
    // is for those who can do nothing to a man up there, for a click on its legs in attack mode, and for fire arrows.)
    const auto manUp = [&](int w, bool deck) {
        const sim::WorkState& t = world_->works()[static_cast<size_t>(w)];
        const OrderMode mode = forceKey_ ? OrderMode::Attack : orderMode_;
        if (!t.standing() || t.def.kind != sim::Work::Kind::Watchtower || mode == OrderMode::FireArrows || (mode == OrderMode::Attack && !deck)) return false;
        const std::vector<sim::EntityId> mine = selectedAlive();
        if (std::none_of(mine.begin(), mine.end(), [&](sim::EntityId id) { return units[id - 1].stats.ranged.muzzleSpeed > sim::Fixed::zero() && !isEngine(id); })) return false;
        float best = 1e30f;
        for (size_t i = 0; i < units.size(); ++i) {
            const sim::Unit& u = units[i];
            if (!u.present() || !u.alive() || u.owner == local_ || !sees(u.owner, static_cast<float>(u.pos.x.toDouble()), static_cast<float>(u.pos.y.toDouble()))) continue;
            const V3 off = toV3(u.pos) - toV3(t.def.a);
            if (off.z < 2.0f || flat(off).length() > static_cast<float>(t.def.halfThick.toDouble()) * 1.5f + 0.5f) continue;
            float px, py;
            if (!camera.project(unitPosition(i) + V3{0, 0, 1.0f}, px, py)) continue;
            const float d2 = (px - x) * (px - x) + (py - y) * (py - y);
            if (d2 >= best) continue;
            best = d2;
            p.kind = Pick::Kind::Enemy, p.index = static_cast<int>(i), p.squad = squadOfUnit_[i], p.at = unitPosition(i);
        }
        return best < 1e30f;
    };
    if (const int32_t w = world_->workAt(toSim(ground), sim::Fixed::fromRatio(3, 2)); w >= 0) {
        const bool deck = onDeck(camera, w, x, y, pixelScale);
        if (manUp(w, deck)) return p;
        p.kind = Pick::Kind::Work;
        p.index = w;
        p.deck = deck;
        return p;
    }
    for (size_t i = 0; i < world_->works().size(); ++i) {
        if ((toV3(world_->works()[i].def.a) - ground).length() > 40.0f || !onDeck(camera, static_cast<int>(i), x, y, pixelScale)) continue;
        if (manUp(static_cast<int>(i), true)) return p;
        p.kind = Pick::Kind::Work;
        p.index = static_cast<int>(i);
        p.deck = true;
        return p;
    }
    // The castle walls: the tap lands on its walk (struck in the face or on top), or at its foot.
    const auto& rings = worldRegion().ramparts();
    for (size_t r = 0; r < rings.size(); ++r) {
        const auto& cs = rings[r].corners;
        const float reach = static_cast<float>(rings[r].halfThick.toDouble()) + kWallPickMetres;
        for (size_t e = 0; e < cs.size(); ++e) {
            if (segDist(ground, toV3(cs[e]), toV3(cs[(e + 1) % cs.size()])) <= reach) {
                p.kind = Pick::Kind::Wall;
                p.index = static_cast<int>(r);
                return p;
            }
        }
    }
    // Houses and trees: the ground at them, or the middle of them on the screen.
    const auto& obs = worldRegion().obstacles();
    float bestPx = kObstaclePickPx * pixelScale * kObstaclePickPx * pixelScale;
    for (size_t i = 0; i < obs.size(); ++i) {
        const sim::Obstacle& o = obs[i];
        if (!attackable(o.kind) || o.variant == sim::Obstacle::kSiteStone) continue;  // not the old stones
        const V3 c = toV3(o.pos);
        const float dx = ground.x - c.x, dy = ground.y - c.y;
        bool on;
        if (o.kind == sim::Obstacle::Kind::House)
            on = std::abs(dx) <= static_cast<float>(o.halfX.toDouble()) + kObstaclePickMetres &&
                 std::abs(dy) <= static_cast<float>(o.halfY.toDouble()) + kObstaclePickMetres;
        else
            on = dx * dx + dy * dy <= std::pow(static_cast<float>(o.radius.toDouble()) + kObstaclePickMetres, 2.0f);
        float d2 = on ? 0.0f : 1e30f;
        if (!on) {
            float px, py;
            if (dx * dx + dy * dy < 900.0f && camera.project(c + V3{0, 0, static_cast<float>(o.height.toDouble()) * 0.6f}, px, py))
                d2 = (px - x) * (px - x) + (py - y) * (py - y);
        }
        if (d2 < bestPx || on) {
            bestPx = d2;
            p.kind = Pick::Kind::Obstacle;
            p.index = static_cast<int>(i);
            if (on) break;
        }
    }
    return p;
}

Battle::Intent Battle::intentAt(const Camera& camera, float x, float y, float pixelScale) const {
    const Pick p = pickAt(camera, x, y, pixelScale);
    const std::vector<sim::EntityId> mine = selectedAlive();
    const OrderMode mode = forceKey_ ? OrderMode::Attack : marchKey_ ? OrderMode::ForceMarch : orderMode_;
    if (p.kind == Pick::Kind::Gate && mode == OrderMode::Normal && gateIsOurs(p.index)) return Intent::GateSwing;
    if (selectionSize() == 0) return p.kind == Pick::Kind::Own ? Intent::Select : Intent::None;
    using K = Pick::Kind;
    if (mode == OrderMode::ForceMarch) return p.kind == K::None ? Intent::None : Intent::ForceMarch;
    if (mode == OrderMode::LaySatchel || mode == OrderMode::FireArrows) {
        if (p.kind == K::None) return Intent::None;
        return p.kind == K::Ground && world_->douses(toSim(p.at)) ? Intent::Cannot : Intent::AttackGround;  // (not in water)
    }
    if (mode == OrderMode::RaiseBanner) return p.kind == K::Ground ? Intent::Move : p.kind == K::None ? Intent::None : Intent::Cannot;
    if (mode == OrderMode::Detonate || mode == OrderMode::TakeSatchel) return p.kind == K::None ? Intent::None : Intent::AttackGround;
    if (mode == OrderMode::LightRun) return p.kind == K::None ? Intent::None : p.kind == K::Own || p.kind == K::Enemy ? Intent::Attack : Intent::AttackGround;
    if (mode == OrderMode::Guard) return p.kind == K::Own ? Intent::Select : Intent::Cannot;
    if (mode == OrderMode::Attack) {
        switch (p.kind) {
            case K::Own:
            case K::Enemy: return Intent::Attack;
            case K::Gate: return Intent::AttackObject;
            case K::Wall:
            case K::Obstacle:
                for (sim::EntityId id : mine)
                    if (sim::World::canBatter(world_->units()[id - 1].stats)) return Intent::AttackObject;
                return Intent::Cannot;
            case K::Piece:
            case K::Keg:
            case K::Work: return Intent::AttackObject;
            case K::Ground: return Intent::AttackGround;
            case K::None: return Intent::None;
        }
    }
    switch (p.kind) {
        case K::Own: return Intent::Select;
        case K::Enemy: return Intent::Attack;
        case K::Gate: return Intent::AttackObject;
        case K::Piece:
        case K::Keg: return Intent::AttackObject;
        case K::Work: return workIsFoes(p.index) && !(p.deck && canClimbTo(p.index)) ? Intent::AttackObject : Intent::Move;
        case K::Wall:
        case K::Obstacle:
        case K::Ground: return Intent::Move;
        case K::None: break;
    }
    return Intent::None;
}

std::string Battle::intentWords(const Camera& camera, float x, float y, float pixelScale, bool& cannot) const {
    cannot = false;
    const std::vector<sim::EntityId> mine = selectedAlive();
    const OrderMode mode = forceKey_ ? OrderMode::Attack : marchKey_ ? OrderMode::ForceMarch : orderMode_;
    if (mine.empty() || (mode != OrderMode::Normal && mode != OrderMode::Attack)) return "";
    const Pick p = pickAt(camera, x, y, pixelScale);
    using K = Pick::Kind;
    if (p.kind == K::Piece || p.kind == K::Keg) return pieceWords(p);
    if (p.kind == K::Wall || p.kind == K::Obstacle) {  // (as an order only in attack mode: else a march to it)
        if (mode != OrderMode::Attack) return "";
        for (sim::EntityId id : mine)
            if (sim::World::canBatter(world_->units()[id - 1].stats)) return p.kind == K::Wall ? "Strike at the wall" : "Strike at it";
        cannot = true;
        return p.kind == K::Wall ? "Only engines, grenadiers and wizards can strike at a wall" : "Only engines, grenadiers and wizards can strike at that";
    }
    if (mode == OrderMode::Normal && p.kind == K::Work && p.deck && canClimbTo(p.index)) return "Climb the watchtower";
    if (mode == OrderMode::Normal && p.kind == K::Ground && conquest_)
        for (size_t i = 0; i < conquest_->continent().cities().size(); ++i) {
            sim::Vec3 well;
            if (!conquest_->continent().wellOf(i, well) || std::hypot(toV3(well).x - origin().x - p.at.x, toV3(well).y - origin().y - p.at.y) > 2.5f) continue;
            if (const auto& town = conquest_->cities()[i]; town.frozen) {
                if (town.owner != local_) return "Its well is ice: the town is not free";
                for (sim::EntityId id : mine)
                    if (sim::Conquest::canBless(static_cast<sim::UnitType>(world_->units()[id - 1].stats.type))) return "Bless the town, and break its frost";
                return "Its well is ice: a priest or a hero can bless the town";
            }
            for (sim::EntityId id : mine)
                if (const sim::Unit& u = world_->units()[id - 1]; u.hp < u.stats.maxHp && u.stats.gait != sim::Gait::Wheeled) return "Drink at the well";
        }
    if (p.kind != K::Work || p.index < 0 || static_cast<size_t>(p.index) >= world_->works().size()) return "";
    if (mode == OrderMode::Normal && !workIsFoes(p.index)) return "";  // (one's own: a march there)
    const sim::WorkState& w = world_->works()[static_cast<size_t>(p.index)];
    if (!w.standing()) return "";
    static const char* const kNames[] = {"palisade", "felled trees", "watchtower", "barricade", "ballista"};
    const std::string name = kNames[std::min<size_t>(static_cast<size_t>(w.def.kind), 4)];
    // Who does what to timber (orderAttackObject, World::orderAtWork): engines and bombers throw at it, bowmen with
    // fire arrows loose them, plain bowmen do nothing, the rest hack it (not a ballista up on its tower).
    int fire = 0, plain = 0, hack = 0, stones = 0, bottles = 0, bombs = 0, fireballs = 0, spent = 0, unreached = 0;
    for (sim::EntityId id : mine) {
        const sim::Unit& u = world_->units()[id - 1];
        if (sim::World::canBatter(u.stats)) {
            if (u.stats.ranged.ammo > 0 && u.ammo <= 0) ++spent;
            else
                switch (u.stats.ranged.kind) {
                    case sim::ProjectileKind::Stone: ++stones; break;
                    case sim::ProjectileKind::Molotov: ++bottles; break;
                    case sim::ProjectileKind::Fireball: ++fireballs; break;
                    default: ++bombs; break;
                }
        } else if (u.stats.ranged.kind == sim::ProjectileKind::Arrow && u.stats.ranged.muzzleSpeed > sim::Fixed::zero()) {
            ++(u.fireArrows > 0 ? fire : plain);
        } else if (u.stats.melee.damage > 0) {
            ++(w.def.kind == sim::Work::Kind::Engine ? unreached : hack);
        }
    }
    std::vector<std::string> verbs;  // "<verb> the <name>" for the first, "<verb> it" for the rest
    if (fire) verbs.push_back("fire arrows at");
    if (bottles) verbs.push_back("throw bottles at");
    if (stones) verbs.push_back("throw stones at");
    if (bombs) verbs.push_back("bomb");
    if (fireballs) verbs.push_back("cast fireballs at");
    if (hack) verbs.push_back("hack");
    if (verbs.empty()) {
        cannot = true;
        return plain ? "Plain arrows do nothing to timber" : spent ? "Nothing left to throw" : unreached ? "Out of reach of their blades" : "They cannot harm timber";
    }
    std::string s = verbs[0] + " the " + name;
    s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    for (size_t i = 1; i < verbs.size(); ++i) s += ", " + verbs[i] + " it";
    if (plain) s += "; plain arrows do nothing";
    return s;
}

void Battle::orderTap(const Camera& camera, float x, float y, float pixelScale, bool append) {
    if (selectionSize() == 0) return;
    OrderScope scope(*this, append);
    // As usual a tap on one of ours picks him: a right click marches there instead.
    const OrderMode mode = forceKey_ ? OrderMode::Attack : marchKey_ ? OrderMode::ForceMarch : orderMode_;
    if (mode == OrderMode::Normal && pickAt(camera, x, y, pixelScale).kind == Pick::Kind::Own) {
        if (V3 ground; camera.pickGround(x, y, ground)) orderMove(ground);
        return;
    }
    // Everything else a tap does with soldiers selected is an order (a tap on
    // nothing does nothing), so it is the tap's own, shift or no shift.
    tap(camera, x, y, pixelScale, false);
}

float Battle::floorAt(const V3& p) const {
    // The ground, or a deck (a wall-walk, a stair, a bridge) he stands on or is above.
    const float ground = heightAt(p.x, p.y);
    sim::Fixed deck;
    if (p.z > ground + kOnDeck && inWorld(p.x, p.y) &&
        worldRegion().deckBelow(toFixed(p.x), toFixed(p.y), toFixed(p.z + 0.5f), deck))
        return std::max(ground, static_cast<float>(deck.toDouble()));
    return ground;
}

float Battle::markOpacity(size_t index) const {
    if (isSelected(static_cast<sim::EntityId>(index + 1))) return 1.0f;
    if (index >= orderTick_.size() || orderTick_[index] == UINT32_MAX) return 0.0f;
    const uint32_t since = world_->tick() - orderTick_[index];
    if (since >= kMarkTicks) return 0.0f;
    // Full at first, fading out over the last second.
    return std::min(1.0f, static_cast<float>(kMarkTicks - since) / static_cast<float>(sim::kTicksPerSecond));
}

std::vector<Battle::OrderMark> Battle::orderMarks() const {
    std::vector<OrderMark> out;
    const auto& units = world_->units();
    // Whose orders show: each soldier selected (not the rest of his squad or
    // group), and for a moment, fading, anyone just ordered. Only his current
    // order: a new one, or his arrival, takes the old marker away.
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive() || u.owner != local_ || u.routed) continue;
        const float opacity = markOpacity(i);
        if (opacity <= 0.0f) continue;
        const V3 at = unitPosition(i);
        // Whom he is after: his quarry, or the one he marches against with the rest (Battle::orderAttackUnit: the attack waits
        // behind the march), so that a tap on a far foe rings the foe as a tap on a near one does.
        sim::EntityId quarry = u.targetUnit;
        if (quarry == sim::kNoEntity && u.hasMoveTarget && !u.queue.empty() && u.queue.front().type == sim::Command::Type::AttackUnit) quarry = u.queue.front().targetUnit;
        if (quarry != sim::kNoEntity) {
            const sim::Unit& t = units[quarry - 1];
            if (!t.alive()) continue;
            const V3 tp = unitPosition(quarry - 1);
            OrderMark m{OrderMark::Kind::Target, u.id, {tp.x, tp.y, floorAt(tp)}, {}, at};
            m.size = static_cast<float>(t.stats.radius.toDouble()) * 2.0f + 0.5f;
            m.opacity = opacity;
            out.push_back(m);
        } else if (u.hasAttackTarget) {
            const V3 aim = toV3(u.attackTarget);
            OrderMark m{OrderMark::Kind::Spot, u.id, {aim.x, aim.y, floorAt(aim)}, {}, at, u.attackGate >= 0 ? 2.2f : 1.6f};
            m.opacity = opacity;
            out.push_back(m);
        } else if (u.hasMoveTarget) {
            // (Where each will stand shows for a moment after the order; then the one line says where they go.)
            const uint32_t since = i < orderTick_.size() && orderTick_[i] != UINT32_MAX ? world_->tick() - orderTick_[i] : kMarkTicks;
            if (since >= kMarkTicks) continue;
            const V3 dest = toV3(u.moveTarget);
            const float size = std::max(0.7f, static_cast<float>(u.stats.radius.toDouble()) * 1.6f);
            // As good as there (jostled just off his place): no marker.
            const float dx = dest.x - at.x, dy = dest.y - at.y;
            if (dx * dx + dy * dy < kArrivedMetres * kArrivedMetres && std::abs(dest.z - at.z) < 1.0f) continue;
            V3 face = toV3(u.arriveFacing);
            if (face.length() < 0.5f) face = V3{dest.x - at.x, dest.y - at.y, 0}.normalized();
            if (face.length() < 0.5f) face = toV3(u.facing);
            // A flier that flies there lands on the topmost deck there (a
            // wall-walk), whatever height his slot was given.
            const bool flies = u.stats.flyAltitude > sim::Fixed::zero() &&
                               (u.flight != sim::Unit::Flight::Grounded ||
                                dx * dx + dy * dy >= static_cast<float>((u.stats.minFlight * u.stats.minFlight).toDouble()));
            const float floor = floorAt(flies ? V3{dest.x, dest.y, dest.z + 1000.0f} : dest);
            OrderMark m{OrderMark::Kind::Slot, u.id, {dest.x, dest.y, floor}, face, at};
            m.size = size;
            m.opacity = opacity * std::min(1.0f, static_cast<float>(kMarkTicks - since) / static_cast<float>(sim::kTicksPerSecond));
            out.push_back(m);
        }
    }
    return out;
}

void Battle::aimHover(const Camera& camera, float x, float y, float pixelScale) {
    stoneAimed_ = intentAt(camera, x, y, pixelScale) == Intent::AttackGround;
    if (stoneAimed_) stoneAim_ = pickAt(camera, x, y, pixelScale).at;
}

std::vector<Battle::StoneForecast> Battle::stoneForecasts() const {
    constexpr size_t kMost = 6;
    constexpr size_t kStride = 3;  // a point each tenth of a second of its roll
    std::vector<StoneForecast> out;
    const auto& units = world_->units();
    for (const sim::EntityId id : selectedAlive()) {
        const sim::Unit& u = units[id - 1];
        if (u.owner != local_ || u.stats.ranged.kind != sim::ProjectileKind::Stone) continue;
        sim::Vec3 mark;
        if (stoneAimed_ && (forceKey_ || orderMode_ == OrderMode::Attack)) mark = toSim(stoneAim_);  // (still the next click)
        else if (u.hasAttackTarget && u.attackGate < 0 && u.targetUnit == sim::kNoEntity) mark = u.attackTarget;
        else continue;
        const sim::Fixed away = (mark - u.pos).flat().length();
        if (away < u.stats.ranged.minRange || away > u.stats.ranged.maxRange) continue;
        const sim::StonePath path = world_->stonePath(u, mark);
        StoneForecast f;
        f.landing = toV3(path.landing);
        for (size_t i = 0; i + 1 < path.roll.size(); i += kStride) f.roll.push_back(toV3(path.roll[i].pos));
        if (!path.roll.empty()) f.roll.push_back(toV3(path.roll.back().pos));
        out.push_back(std::move(f));
        if (out.size() >= kMost) break;
    }
    return out;
}

// Whether all who are picked are of one kind: only then is their reach ringed (with a whole army picked every kind's ring lay over
// the next: "there are just rings everywhere", the owner, 2027-01-02).
bool Battle::oneKindPicked() const {
    int kind = -1;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner != local_ || !isSelected(u.id)) continue;
        if (kind >= 0 && kind != u.stats.type) return false;
        kind = u.stats.type;
    }
    return kind >= 0;
}

std::vector<Battle::RangeRing> Battle::leadRings() const {
    std::vector<RangeRing> out;
    if (!oneKindPicked()) return out;
    const auto& units = world_->units();
    for (size_t i = 0; i < units.size(); ++i)
        if (const sim::Unit& u = units[i]; u.alive() && u.owner == local_ && u.stats.type == static_cast<uint8_t>(UnitType::Hero) && isSelected(u.id))
            out.push_back({unitPosition(i), static_cast<float>(sim::kLeadReach.toDouble()), 0});
    return out;
}

std::vector<Battle::RangeRing> Battle::rangeRings() const {
    std::vector<RangeRing> out;
    if (!oneKindPicked()) return out;
    std::vector<int> count;
    std::vector<uint8_t> kind;
    const auto& units = world_->units();
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive() || u.owner != local_ || !isSelected(u.id) || u.stats.ranged.muzzleSpeed <= sim::Fixed::zero()) continue;
        const V3 at = unitPosition(i);
        size_t k = 0;
        while (k < kind.size() && kind[k] != u.stats.type) ++k;
        if (k == kind.size()) {
            kind.push_back(u.stats.type);
            count.push_back(0);
            out.push_back({{0, 0, 0}, static_cast<float>(u.stats.ranged.maxRange.toDouble()), static_cast<float>(u.stats.ranged.minRange.toDouble())});
        }
        out[k].centre = out[k].centre + at;
        ++count[k];
    }
    for (size_t k = 0; k < out.size(); ++k) {
        out[k].centre = out[k].centre * (1.0f / static_cast<float>(count[k]));
        out[k].centre.z = floorAt(out[k].centre);
    }
    return out;
}

// From one point of a route to the next as he will walk it, round whatever is in the way: found when the point is set and kept
// (the sim finds it again, the same, when he sets out on that leg).
std::vector<V3> Battle::wayFor(const sim::Unit& u, const V3& from, const V3& to) const {
    if (u.stats.flyAltitude > sim::Fixed::zero()) return {from, to};
    const auto half = [](float v) { return static_cast<int32_t>(std::lround(v * 2.0f)); };
    const std::array<int32_t, 5> key{half(from.x), half(from.y), half(to.x), half(to.y), static_cast<int32_t>(u.stats.gait)};
    if (wayWorld_ != world_ || world_->tick() - wayTick_ > 10 * sim::kTicksPerSecond || ways_.size() > 600) ways_.clear(), wayWorld_ = world_, wayTick_ = world_->tick();
    auto it = ways_.find(key);
    if (it == ways_.end()) {
        std::vector<V3> way{from};
        for (const sim::Vec3& p : world_->wayBetween({toFixed(from.x), toFixed(from.y), sim::Fixed::zero()}, {toFixed(to.x), toFixed(to.y), sim::Fixed::zero()}, u.stats.gait)) {
            V3 q = toV3(p);
            q.z = floorAt(q);
            way.push_back(q);
        }
        way.back() = to;
        it = ways_.emplace(key, std::move(way)).first;
    }
    std::vector<V3> out = it->second;
    out.front() = from, out.back() = to;
    return out;
}

// The legs of the queues behind the orders in hand, one per queued order, each in the look of its own stance (sim::World::stanceOfOrder)
// and numbered from 1. They start where the order before ends (the end of his route now, or where he stands), and go the way he
// will (wayFor). The player's own men only; a leg after a quarry the player cannot see
// is not drawn (nor any after it), as the line to a hunted foe is not.
void Battle::queuedRoutes(std::vector<RouteIn>& routes) const {
    const auto& units = world_->units();
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (u.owner != local_ || !u.alive() || u.queue.empty()) continue;
        const float opacity = isSelected(u.id) ? 1.0f : 0.0f;
        if (opacity <= 0.0f) continue;
        V3 from = unitPosition(i);
        for (const RouteIn& r : routes)
            if (r.unit == u.id && r.number == 0 && !r.points.empty()) from = r.points.back();
        if (u.hasAttackTarget && !u.hasMoveTarget && u.targetUnit == sim::kNoEntity) from = toV3(u.attackTarget);
        int number = 0;
        for (const sim::Command& c : u.queue) {
            V3 to;
            RouteIn r;
            r.unit = u.id;
            r.stance = sim::World::stanceOfOrder(c);
            r.opacity = opacity;
            r.squad = i < squadOfUnit_.size() ? squadOfUnit_[i] : -1;
            r.number = ++number;
            if (c.type == sim::Command::Type::AttackUnit) {
                const sim::Unit* q = world_->findUnit(c.targetUnit);
                if (q == nullptr || !q->alive() || (q->owner != local_ && !sees(q->owner, static_cast<float>(q->pos.x.toDouble()), static_cast<float>(q->pos.y.toDouble())))) break;
                r.quarry = q->id;
                to = unitPosition(q->id - 1);
            } else if (r.stance == sim::World::Stance::Idle) {
                continue;
            } else {
                to = toV3(c.target);
            }
            to.z = floorAt(to);
            r.points = wayFor(u, from, to);
            from = to;
            routes.push_back(std::move(r));
        }
    }
}

// Orders held in the planning mode, for every man that has any (not only the selected): the same straight legs as the queue's,
// from where the man's route in hand and his queue end (or where he stands, if the first held order replaces them), numbered
// from 1 (after the queue's own, for an order that will be added). A conquest's held far march is one line from its squads.
void Battle::plannedRoutes(std::vector<RouteIn>& routes) const {
    std::map<sim::EntityId, V3> end;
    std::map<sim::EntityId, int> number;
    std::map<sim::EntityId, bool> seen;
    for (const Planned& p : plan_) {
        RouteIn r;
        r.pending = true;
        r.opacity = 1.0f;
        V3 to;
        if (p.far) {
            if (p.armies.empty()) continue;
            const int sq = squadOfArmy(p.armies.front());
            if (sq < 0) continue;
            r.unit = sim::kNoEntity;
            r.stance = sim::World::Stance::Patrol;
            to = p.to;
            to.z = floorAt(to);
            r.number = 1;
            r.points = {squadCentre(squads_[static_cast<size_t>(sq)], false), to};
            routes.push_back(std::move(r));
            continue;
        }
        const sim::EntityId id = unitOfPlanned(p);
        if (id == sim::kNoEntity || id > world_->units().size()) continue;
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive() || u.owner != local_) continue;
        const size_t i = id - 1;
        if (!seen[id]) {
            seen[id] = true;
            end[id] = unitPosition(i);
            number[id] = 0;
            // After the order in hand and the queue, if the first held one is added to them.
            if (p.cmd.queue) {
                for (const RouteIn& q : routes)
                    if (q.unit == id && !q.pending && !q.points.empty()) end[id] = q.points.back(), number[id] = std::max(number[id], q.number);
                if (u.hasAttackTarget && !u.hasMoveTarget && u.targetUnit == sim::kNoEntity && number[id] == 0) end[id] = toV3(u.attackTarget);
            }
        }
        r.unit = id;
        r.stance = sim::World::stanceOfOrder(p.cmd);
        r.squad = i < squadOfUnit_.size() ? squadOfUnit_[i] : -1;
        r.number = ++number[id];
        if (p.cmd.type == sim::Command::Type::AttackUnit) {
            const sim::Unit* q = world_->findUnit(p.cmd.targetUnit);
            if (q == nullptr || !q->alive() || (q->owner != local_ && !sees(q->owner, static_cast<float>(q->pos.x.toDouble()), static_cast<float>(q->pos.y.toDouble())))) continue;
            r.quarry = q->id;
            to = unitPosition(q->id - 1);
        } else if (r.stance == sim::World::Stance::Idle) {
            continue;  // (a raid: nowhere to draw)
        } else {
            to = toV3(p.cmd.target);
        }
        to.z = floorAt(to);
        r.points = wayFor(u, end[id], to);
        end[id] = to;
        routes.push_back(std::move(r));
    }
}

std::vector<RouteLine> Battle::pathLines(bool perMan, bool faintMarches) const {
    using Stance = sim::World::Stance;
    // Routes ending this close (and a fiftieth of their length more) are one line: a whole army sent to one place is one, not one for
    // each squad ("paths upon paths", the owner, 2027-01-02). Only for those picked.
    constexpr float kMergeMetres = 30.0f;
    constexpr float kFaint = 0.3f;
    const auto& units = world_->units();
    std::vector<RouteIn> routes;
    std::vector<sim::Vec3> waypoints;
    // A stack marching on the conquest's grid is one line from the middle of it through its cells (the men's own routes
    // are only the leg to the next cell); its men need no line of their own.
    std::map<uint32_t, float> stacks;  // the stacks to draw, by id, and how strongly
    const auto marching = [&](uint32_t id) -> const sim::Conquest::Stack* {
        const sim::Conquest::Stack* s = conquest_ ? conquest_->findStack(id) : nullptr;
        return s != nullptr && !s->path.empty() && !s->commanded && s->owner == local_ ? s : nullptr;
    };
    // A stack in a fight has no march to show: its men are at their own business.
    const auto fighting = [&](const sim::Conquest::Stack& s) {
        for (const sim::Army& a : s.armies)
            for (const sim::Man& m : a.men)
                if (m.alive() && m.unit && conquest_->tick() - m.fightTick < 5 * sim::Conquest::kTicksPerSecond) return true;
        return false;
    };
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (u.owner != local_ || !(u.hasMoveTarget || u.targetUnit != sim::kNoEntity)) continue;
        const Stance stance = sim::World::stanceOf(u);
        if (stance == Stance::Idle) continue;
        const float opacity = isSelected(u.id) ? 1.0f : 0.0f;
        if (opacity <= 0.0f) continue;
        if (stance != Stance::Hunt && i < squadOfUnit_.size() && squadOfUnit_[i] >= 0)
            if (const uint32_t stack = squads_[static_cast<size_t>(squadOfUnit_[i])].stack; marching(stack) != nullptr) {
                float& o = stacks[stack];
                o = std::max(o, opacity);
                continue;
            }
        RouteIn r;
        r.unit = u.id;
        r.stance = stance;
        r.opacity = opacity;
        r.squad = i < squadOfUnit_.size() ? squadOfUnit_[i] : -1;
        if (stance == Stance::Hunt) {
            // Only what the player can see of the quarry: a route to a foe in the fog would tell where he is.
            const sim::Unit& q = units[u.targetUnit - 1];
            if (!q.alive() || (q.owner != local_ && !sees(q.owner, static_cast<float>(q.pos.x.toDouble()), static_cast<float>(q.pos.y.toDouble())))) continue;
            r.quarry = q.id;
            // The way he is going (the path planned to the quarry), ending on the quarry as he is drawn now, or at the
            // shut gate that stops him short of it.
            world_->routeOf(u, waypoints);
            r.points.push_back(unitPosition(i));
            const bool reaches = !waypoints.empty() && waypoints.back().x == q.pos.x && waypoints.back().y == q.pos.y;
            for (size_t k = 0; k + (reaches ? 1 : 0) < waypoints.size(); ++k) {  // (the quarry's own place is drawn from him below)
                const V3 p = toV3(waypoints[k]);
                r.points.push_back({p.x, p.y, floorAt(p)});
            }
            if (reaches) {
                const V3 at = unitPosition(u.targetUnit - 1);
                r.points.push_back({at.x, at.y, floorAt(at)});
            }
        } else {
            world_->routeOf(u, waypoints);
            r.points.push_back(unitPosition(i));
            for (const sim::Vec3& w : waypoints) {
                const V3 p = toV3(w);
                r.points.push_back({p.x, p.y, floorAt(p)});
            }
            // As good as there: no line.
            if (r.points.size() < 2 || (r.points.back() - r.points.front()).length() < kArrivedMetres) continue;
        }
        routes.push_back(std::move(r));
    }
    queuedRoutes(routes);
    plannedRoutes(routes);
    std::vector<RouteLine> lines = mergeRoutes(routes, perMan ? -1.0f : kMergeMetres);
    if (conquest_ && faintMarches)
        for (const sim::Conquest::Stack& s : conquest_->stacks())
            if (marching(s.id) != nullptr && !fighting(s)) stacks.try_emplace(s.id, kFaint);
    const V3 o = origin();
    for (const auto& [id, opacity] : stacks) {
        const sim::Conquest::Stack& s = *conquest_->findStack(id);
        RouteLine line;
        line.stance = s.forceUntil > conquest_->tick() ? Stance::Move : Stance::Patrol;
        line.opacity = opacity;
        const auto add = [&](float x, float y) { line.points.push_back({x, y, floorAt({x, y, 0})}); };
        add(static_cast<float>(s.px) * 0.001f - o.x, static_cast<float>(s.py) * 0.001f - o.y);
        for (const auto& [cx, cy] : s.path)
            add(static_cast<float>(sim::Conquest::centre(cx)) - o.x, static_cast<float>(sim::Conquest::centre(cy)) - o.y);
        lines.push_back(std::move(line));
    }
    return lines;
}

}  // namespace illyria::game
