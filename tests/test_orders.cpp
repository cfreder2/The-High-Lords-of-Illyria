// Orders (world_orders.cpp, battle_orders.cpp): going after one soldier,
// force attacks, marching with initiative on a leash, the force march, the
// choice after a kill, the V, and the markers that show where they go.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/camera.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;
using illyria::game::Battle;
using illyria::game::Formation;
using illyria::game::FormationSlot;
using illyria::game::V3;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
Vec3 at(int64_t x, int64_t y) { return {m(x), m(y), Fixed::zero()}; }

// Cannot strike back and will not come at anyone.
UnitStats harmless(UnitType type, int32_t hp) {
    UnitStats s = unitStats(type);
    s.melee.damage = 0;
    s.ranged = {};
    s.aggroRange = Fixed::zero();
    s.shield.blockChance = Fixed::zero();
    s.maxHp = hp;
    return s;
}

void steps(World& w, int ticks) {
    for (int i = 0; i < ticks; ++i) w.step({});
}
void order(World& w, const Command& c) { w.step(std::vector<Command>{c}); }

Command move(PlayerId p, EntityId id, const Vec3& to, bool force = false) {
    Command c{p, id, Command::Type::Move, to};
    c.force = force;
    return c;
}
Command attack(PlayerId p, EntityId id, EntityId target, EntityId rally = kNoEntity) {
    Command c{p, id, Command::Type::AttackUnit, {}};
    c.targetUnit = target;
    c.rally = rally;
    return c;
}

int squadNamed(const Battle& b, const char* name) {
    for (size_t i = 0; i < b.squads().size(); ++i)
        if (b.squads()[i].name == name) return static_cast<int>(i);
    return -1;
}
void run(Battle& b, double seconds) {
    for (double t = 0; t < seconds; t += 0.1) b.advance(0.1);
}
}  // namespace

TEST(attack_unit_runs_down_a_moving_target_and_kills_it) {
    World w(WorldConfig{});
    const EntityId hunter = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Berserker));
    const EntityId prey = w.spawnUnit(1, at(20, 0), kEast, harmless(UnitType::LightInfantry, 60));
    // The prey walks off north-east; the berserker is told to get him.
    w.step(std::vector<Command>{move(1, prey, at(70, 40)), attack(0, hunter, prey)});
    int t = 0;
    while (w.findUnit(prey)->alive() && t < 60 * kTicksPerSecond) w.step({}), ++t;
    std::printf("  prey down after %.1f s, %.0f m from the start\n", t / 30.0,
                (w.findUnit(prey)->pos - at(20, 0)).flat().length().toDouble());
    CHECK(!w.findUnit(prey)->alive());
    CHECK(w.findUnit(hunter)->kills == 1);
    CHECK((w.findUnit(prey)->pos - at(20, 0)).flat().length() > m(5));  // he was caught on the move

    // Missile troops keep to a bowshot and shoot him down (a big target: a
    // few recruits' arrows mostly miss a man at 60 m).
    World v(WorldConfig{});
    const EntityId bow = v.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Archers));
    const EntityId bow2 = v.spawnUnit(0, at(0, 3), kEast, unitStats(UnitType::Archers));
    const EntityId bow3 = v.spawnUnit(0, at(0, -3), kEast, unitStats(UnitType::Archers));
    const EntityId far = v.spawnUnit(1, at(110, 0), kEast, harmless(UnitType::Elephants, 60));
    v.step(std::vector<Command>{move(1, far, at(140, 30)), attack(0, bow, far), attack(0, bow2, far), attack(0, bow3, far)});
    Fixed nearest = m(1000);
    for (int i = 0; i < 90 * kTicksPerSecond && v.findUnit(far)->alive(); ++i) {
        v.step({});
        nearest = min(nearest, (v.findUnit(far)->pos - v.findUnit(bow)->pos).flat().length());
    }
    CHECK(!v.findUnit(far)->alive());
    CHECK(nearest > m(40));  // he never needed to close to sword's reach
    CHECK(v.findUnit(bow)->pos.x > m(20));  // but closed to range
}

TEST(a_force_attack_on_a_friend_only_when_ordered) {
    World w(WorldConfig{});
    const EntityId a = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Berserker));
    const EntityId b = w.spawnUnit(0, at(2, 0), -kEast, unitStats(UnitType::LightInfantry));
    steps(w, 10 * kTicksPerSecond);
    CHECK(w.findUnit(b)->hp == w.findUnit(b)->stats.maxHp);  // friends side by side leave each other be
    order(w, attack(0, a, b));
    steps(w, 10 * kTicksPerSecond);
    CHECK(w.findUnit(b)->hp < w.findUnit(b)->stats.maxHp);
    CHECK(w.findUnit(a)->hp == w.findUnit(a)->stats.maxHp);  // and the friend does not answer
    // A kill of one's own earns no rank.
    CHECK(w.findUnit(a)->kills == 0);
    // Nobody may order the other side's men about.
    World x(WorldConfig{});
    const EntityId p = x.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Berserker));
    const EntityId q = x.spawnUnit(0, at(2, 0), -kEast, unitStats(UnitType::LightInfantry));
    order(x, attack(1, p, q));
    steps(x, 5 * kTicksPerSecond);
    CHECK(x.findUnit(q)->hp == x.findUnit(q)->stats.maxHp);
}

TEST(marching_soldiers_take_on_crossers_then_march_on) {
    // An enemy within reach of the road is engaged and cut down, then the march goes on.
    const auto march = [](int64_t offset, bool force, EntityId* engagedWith) {
        World w(WorldConfig{});
        const EntityId walker = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::HeavyInfantry));
        const EntityId foe = w.spawnUnit(1, at(30, offset), -kEast, harmless(UnitType::LightInfantry, 40));
        order(w, move(0, walker, at(80, 0), force));
        *engagedWith = kNoEntity;
        int t = 0;
        while (w.findUnit(walker)->hasMoveTarget && t < 90 * kTicksPerSecond) {
            w.step({});
            ++t;
            if (w.findUnit(walker)->engageFoe != kNoEntity) *engagedWith = w.findUnit(walker)->engageFoe;
        }
        CHECK(!w.findUnit(walker)->hasMoveTarget);
        CHECK((w.findUnit(walker)->pos - at(80, 0)).flat().length() < m(2));  // he got there
        return w.findUnit(foe)->alive();
    };
    EntityId with = kNoEntity;
    CHECK(!march(3, false, &with));  // 3 m off the road: killed on the way
    CHECK(with == 2);
    CHECK(march(14, false, &with));  // 14 m off: not worth leaving the road for
    CHECK(with == kNoEntity);
    CHECK(march(3, true, &with));  // a force march ignores him
    CHECK(with == kNoEntity);
}

TEST(marching_soldiers_fight_back_when_attacked) {
    World w(WorldConfig{});
    const EntityId walker = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Giants));
    // A berserker waits beside the road and goes for him as he passes.
    UnitStats bers = unitStats(UnitType::Berserker);
    bers.aggroRange = m(25);
    const EntityId foe = w.spawnUnit(1, at(40, 12), -kEast, bers);
    order(w, move(0, walker, at(100, 0)));
    bool answered = false;
    for (int t = 0; t < 60 * kTicksPerSecond && w.findUnit(foe)->alive(); ++t) {
        w.step({});
        answered = answered || w.findUnit(walker)->engageFoe == foe;
    }
    CHECK(answered);
    CHECK(!w.findUnit(foe)->alive());
    // Then on to where he was going.
    steps(w, 40 * kTicksPerSecond);
    CHECK((w.findUnit(walker)->pos - at(100, 0)).flat().length() < m(2));
    // Forced, he takes the blows and marches on.
    World f(WorldConfig{});
    const EntityId g = f.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Giants));
    const EntityId b = f.spawnUnit(1, at(40, 12), -kEast, bers);
    order(f, move(0, g, at(100, 0), true));
    steps(f, 30 * kTicksPerSecond);
    CHECK(f.findUnit(b)->hp == f.findUnit(b)->stats.maxHp);
}

TEST(the_march_keeps_its_leash_and_lets_runners_go) {
    // He engages a crosser; the crosser runs off sideways (ordered, or broken):
    // he follows no farther than the leash, and marches on.
    for (int routed = 0; routed < 2; ++routed) {
        World w(WorldConfig{});
        const EntityId walker = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightCavalry));
        const EntityId foe = w.spawnUnit(1, at(40, 3), -kEast, harmless(UnitType::WolfRiders, 5000));
        order(w, move(0, walker, at(120, 0)));
        int t = 0;
        while (w.findUnit(walker)->engageFoe != foe && t < 30 * kTicksPerSecond) w.step({}), ++t;
        CHECK(w.findUnit(walker)->engageFoe == foe);
        if (routed) {
            w.shakeMorale(*const_cast<Unit*>(w.findUnit(foe)), 5000);
            steps(w, 1);
        } else {
            order(w, move(1, foe, at(40, 90), true));
        }
        Fixed widest;
        int engagedTicks = 0;
        for (int i = 0; i < 60 * kTicksPerSecond && w.findUnit(walker)->hasMoveTarget; ++i) {
            w.step({});
            widest = max(widest, abs(w.findUnit(walker)->pos.y));
            engagedTicks += w.findUnit(walker)->engageFoe == foe;
        }
        std::printf("  %s: strayed %.1f m from the road, %d ticks after him\n", routed ? "broken foe" : "runner", widest.toDouble(),
                    engagedTicks);
        CHECK(widest <= m(17));
        CHECK(w.findUnit(foe)->alive());
        CHECK((w.findUnit(walker)->pos - at(120, 0)).flat().length() < m(2));
        if (routed) CHECK(engagedTicks < 3 * kTicksPerSecond);
    }
}

TEST(after_a_kill_veterans_choose_the_better_odds_more_often) {
    // His man falls. Beside it stands either a demon (press on: hopeless) or a
    // lone wounded archer (press on: an easy kill); his friend waits 30 m back (his place 20 m back).
    // Over many seeds veterans make the better choice more often than recruits.
    const auto trial = [](uint64_t seed, int rank, bool demon) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        const EntityId me = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
        const EntityId friendly = w.spawnUnit(0, at(-30, 0), kEast, harmless(UnitType::LightInfantry, 60));
        const EntityId victim = w.spawnUnit(1, at(1, 0), -kEast, harmless(UnitType::LightInfantry, 1));
        UnitStats next = demon ? unitStats(UnitType::Demons) : unitStats(UnitType::Archers);
        next.aggroRange = Fixed::zero();
        next.ranged = {};
        if (!demon) next.maxHp = 10;
        w.spawnUnit(1, at(6, 4), -kEast, next);
        w.setVeterancy(me, rank, 0);
        order(w, attack(0, me, victim, friendly));
        for (int t = 0; t < 10 * kTicksPerSecond; ++t) {
            w.step({});
            for (const OrderDecision& d : w.orderDecisions())
                if (d.unit == me) return std::pair<bool, int32_t>{d.pressOn, d.odds};
        }
        return std::pair<bool, int32_t>{false, -1};
    };
    const int kSeeds = 200;
    int good[2] = {0, 0}, pressedDemon[2] = {0, 0};
    int32_t oddsDemon = 0, oddsArcher = 0;
    for (int vet = 0; vet < 2; ++vet) {
        for (uint64_t s = 1; s <= kSeeds; ++s) {
            const auto [vsDemon, od] = trial(s, vet ? 3 : 0, true);
            const auto [vsArcher, oa] = trial(s + 1000, vet ? 3 : 0, false);
            CHECK(od >= 0 && oa >= 0);
            oddsDemon = od, oddsArcher = oa;
            good[vet] += !vsDemon;
            good[vet] += vsArcher;
            pressedDemon[vet] += vsDemon;
        }
    }
    std::printf("  odds: demon %d, archer %d per mille; better choices: recruits %d, elites %d of %d; at the demon: %d, %d\n",
                oddsDemon, oddsArcher, good[0], good[1], 2 * kSeeds, pressedDemon[0], pressedDemon[1]);
    CHECK(oddsDemon < 300 && oddsArcher > 700);
    CHECK(good[1] > good[0]);
    CHECK(pressedDemon[0] > 0);  // some green men think one on one with a demon is a fine idea
    CHECK(pressedDemon[1] == 0);  // elites never do
    // Deterministic: the same seed, the same choice.
    CHECK(trial(7, 0, true) == trial(7, 0, true));
}

TEST(going_back_takes_him_to_his_old_place_beside_his_friend) {
    WorldConfig cfg;
    cfg.seed = 3;
    World w(cfg);
    const EntityId me = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightCavalry));
    const EntityId friendly = w.spawnUnit(0, at(-4, 3), kEast, harmless(UnitType::LightInfantry, 60));
    const EntityId victim = w.spawnUnit(1, at(30, 10), -kEast, harmless(UnitType::LightInfantry, 30));
    order(w, attack(0, me, victim, friendly));
    steps(w, 40 * kTicksPerSecond);
    CHECK(!w.findUnit(victim)->alive());
    CHECK(w.findUnit(me)->targetUnit == kNoEntity);
    // Nobody else to fight: back beside his friend where he stood.
    CHECK((w.findUnit(me)->pos - at(0, 0)).flat().length() < m(2));
}

TEST(attacks_on_gates_walls_and_scenery_go_to_those_who_can_harm_them) {
    CHECK(World::canBatter(unitStats(UnitType::Catapult)));
    CHECK(World::canBatter(unitStats(UnitType::DwarfGrenadier)));
    CHECK(World::canBatter(unitStats(UnitType::Wizards)));
    CHECK(!World::canBatter(unitStats(UnitType::Archers)));
    CHECK(!World::canBatter(unitStats(UnitType::HeavyInfantry)));
}

TEST(the_v_has_its_point_at_the_back_and_its_arms_forward) {
    const float spacing = 2.0f;
    const std::vector<FormationSlot> v = illyria::game::formationLayout(Formation::Vee, 9, spacing);
    const std::vector<FormationSlot> wedge = illyria::game::formationLayout(Formation::Wedge, 9, spacing);
    CHECK(v.size() == 9);
    const auto back = [](const std::vector<FormationSlot>& s) {
        return std::min_element(s.begin(), s.end(), [](const FormationSlot& a, const FormationSlot& b) { return a.pos.y < b.pos.y; });
    };
    const auto front = [](const std::vector<FormationSlot>& s) {
        return std::max_element(s.begin(), s.end(), [](const FormationSlot& a, const FormationSlot& b) { return a.pos.y < b.pos.y; });
    };
    // One man alone at the back, in the middle; the arms widen as they go forward.
    CHECK_NEAR(back(v)->pos.x, 0.0, 1e-4);
    int atBack = 0;
    for (const FormationSlot& s : v) atBack += s.pos.y < back(v)->pos.y + 0.01f;
    CHECK(atBack == 1);
    for (const FormationSlot& s : v) CHECK(std::abs(s.pos.x) - (s.pos.y - back(v)->pos.y) < 0.01f);
    CHECK(std::abs(front(v)->pos.x) > spacing * 2);  // the front is the arms' tips, wide apart
    // The wedge is the other way round: its lone man is at the front.
    CHECK_NEAR(front(wedge)->pos.x, 0.0, 1e-4);
    float minGap = 1e9f;
    for (size_t i = 0; i < v.size(); ++i)
        for (size_t j = i + 1; j < v.size(); ++j) minGap = std::min(minGap, (v[i].pos - v[j].pos).length());
    CHECK(minGap >= spacing * 0.99f);
    CHECK(std::string(illyria::game::formationName(Formation::Vee)) == "V");
    CHECK(illyria::game::kFormationOrder[illyria::game::kFormationCount - 1] == Formation::Vee);
}

TEST(the_destination_markers_are_where_they_end_up) {
    Battle b(42);
    const int watch = squadNamed(b, "The Grey Watch");
    b.selectSquad(watch);
    b.setFormation(Formation::Vee);
    run(b, 1);
    const V3 to = b.squadCentre(b.squads()[static_cast<size_t>(watch)], false) + V3{-25, 6, 0};
    b.orderMove(to);
    b.advance(0.05);
    std::vector<Battle::OrderMark> slots;
    for (const Battle::OrderMark& mk : b.orderMarks())
        if (mk.kind == Battle::OrderMark::Kind::Slot) slots.push_back(mk);
    CHECK(slots.size() == b.selectedAlive().size());
    // Each as he arrives (the way he faces afterwards is the battle's business: the Red Hand's bowmen come within their
    // reach of the wizard standing by this place before the 45 s are out, and a man shot at turns his shield to them).
    std::vector<V3> stood(slots.size()), faced(slots.size());
    std::vector<bool> there(slots.size(), false);
    for (int t = 0; t < 45 * kTicksPerSecond; ++t) {
        b.advance(1.0 / kTicksPerSecond + 1e-6);
        for (size_t k = 0; k < slots.size(); ++k) {
            const Unit& u = b.world().units()[slots[k].unit - 1];
            if (there[k] || u.hasMoveTarget) continue;
            there[k] = true;
            stood[k] = illyria::game::toV3(u.pos);
            faced[k] = illyria::game::toV3(u.facing);
        }
    }
    float worst = 0;
    for (size_t k = 0; k < slots.size(); ++k) {
        const Battle::OrderMark& mk = slots[k];
        CHECK(there[k]);
        const V3 p = stood[k];
        worst = std::max(worst, V3{p.x - mk.pos.x, p.y - mk.pos.y, 0}.length());
        CHECK(faced[k].dot(mk.face) > 0.95f);
    }
    std::printf("  %zu soldiers, at most %.2f m from their markers\n", slots.size(), worst);
    CHECK(worst < 1.0f);
    // Arrived: the markers are gone.
    for (const Battle::OrderMark& mk : b.orderMarks()) CHECK(mk.kind != Battle::OrderMark::Kind::Slot);
    // Shown while selected, and for a moment after an order when not.
    b.orderMove(to + V3{-25, 0, 0});
    b.clearSelection();
    b.advance(0.05);
    CHECK(!b.orderMarks().empty());
    run(b, 4);
    bool any = false;
    for (const Battle::OrderMark& mk : b.orderMarks()) any = any || mk.kind == Battle::OrderMark::Kind::Slot;
    CHECK(!any);
    b.selectSquad(watch);
    for (const Battle::OrderMark& mk : b.orderMarks()) any = any || mk.kind == Battle::OrderMark::Kind::Slot;
    CHECK(any);
}

TEST(the_catapults_boulder_forecast_is_shown_for_the_ground_they_are_ordered_to_shell) {
    // The siege's two engines, selected and ordered to shell open ground 90 m off: for each a place it would come down
    // and a line of where it would roll (Battle::stoneForecasts, drawn by pushStoneForecasts). Nothing for other men.
    Battle b(42, illyria::game::Scenario::Siege);
    std::vector<EntityId> engines;
    V3 at{};
    for (const Unit& u : b.world().units())
        if (u.owner == 0 && u.alive() && u.stats.ranged.kind == ProjectileKind::Stone) engines.push_back(u.id), at = illyria::game::toV3(u.pos);
    CHECK(!engines.empty());
    if (engines.empty()) return;
    b.select(engines);
    CHECK(b.stoneForecasts().empty());  // no order, no aim: nothing to show
    // (Away from the town, which lies ahead of them: back the way they came.)
    const V3 front = illyria::game::toV3(b.world().units()[engines[0] - 1].facing);
    const V3 mark = at - front * 90.0f;
    b.orderAttackGround(mark);
    b.advance(0.1);
    const std::vector<Battle::StoneForecast> shown = b.stoneForecasts();
    CHECK(shown.size() == engines.size());
    for (const Battle::StoneForecast& f : shown) {
        CHECK((V3{f.landing.x - mark.x, f.landing.y - mark.y, 0}).length() < 1.0f);
        CHECK(f.roll.size() >= 2);
        if (f.roll.size() < 2) continue;
        const V3 lies = f.roll.back();
        std::printf("  comes down at %.0f,%.0f and would lie %.1f m on\n", f.landing.x, f.landing.y, (V3{lies.x - f.landing.x, lies.y - f.landing.y, 0}).length());
    }
    b.clearSelection();
    CHECK(b.stoneForecasts().empty());
}

TEST(tapping_an_enemy_sends_the_selection_after_him) {
    // (Seed 11, 42 before fliers were out of the game: the classic muster has no dragon now to fall on the Watch as it
    // goes, and at 42 the berserker it is sent at comes to meet it and falls before any man's march is over.)
    Battle b(11);
    const int watch = squadNamed(b, "The Grey Watch");
    b.selectSquad(watch);
    // The enemy soldier nearest them.
    const V3 c = b.squadCentre(b.squads()[static_cast<size_t>(watch)], false);
    EntityId foe = kNoEntity;
    float best = 1e9f;
    for (const Unit& u : b.world().units()) {
        if (u.owner != Battle::kEnemy || !u.alive()) continue;
        const float d = (illyria::game::toV3(u.pos) - c).length();
        if (d < best) best = d, foe = u.id;
    }
    illyria::game::Camera cam;
    cam.setBounds(Battle::kWorldSize);
    cam.setViewport(800, 600);
    cam.setHeightFn([&b](float x, float y) { return b.heightAt(x, y); });
    const V3 fp = b.unitPosition(foe - 1);
    cam.lookAt(fp.x, fp.y, 60);
    float px, py;
    CHECK(cam.project(fp + V3{0, 0, 0.9f}, px, py));
    CHECK(b.intentAt(cam, px, py, 1.0f) == Battle::Intent::Attack);
    b.tap(cam, px, py, 1.0f);
    b.advance(0.05);
    // He is a long way off (past Battle::kGatherMetres): they do not each run at him, the quickest to arrive alone. They
    // march against his place as one body, at one pace, and the order to go for him waits behind the march.
    const std::vector<EntityId> sent = b.selectedAlive();
    CHECK((c - fp).length() > Battle::kGatherMetres);
    CHECK(!sent.empty());
    for (EntityId id : sent) {
        const Unit& u = b.world().units()[id - 1];
        CHECK(u.targetUnit == kNoEntity);
        CHECK(u.hasMoveTarget);
        CHECK(u.marchSpeed > illyria::sim::Fixed::zero());
        CHECK(u.marchSpeed == b.world().units()[sent.front() - 1].marchSpeed);
        CHECK((illyria::game::toV3(u.moveTarget) - fp).length() < 12.0f);
        CHECK(u.queue.size() == 1 && u.queue.front().type == illyria::sim::Command::Type::AttackUnit && u.queue.front().targetUnit == foe);
    }
    int rings = 0;
    for (const Battle::OrderMark& mk : b.orderMarks()) rings += mk.kind == Battle::OrderMark::Kind::Target;
    CHECK(rings == static_cast<int>(b.selectedAlive().size()));
    // Attack mode: the ground is attack-ground, and it lasts one order.
    b.setOrderMode(Battle::OrderMode::Attack);
    V3 ground;
    CHECK(cam.pickGround(400, 560, ground));
    CHECK(b.intentAt(cam, 400, 560, 1.0f) == Battle::Intent::AttackGround);
    b.tap(cam, 400, 560, 1.0f);
    CHECK(b.orderMode() == Battle::OrderMode::Normal);
    // Ctrl over one of ours: a force attack.
    b.setKeys(true, false);
    const EntityId other = b.squads()[static_cast<size_t>(squadNamed(b, "Ferry Pikes"))].members.front();
    const V3 op = b.unitPosition(other - 1);
    cam.lookAt(op.x, op.y, 60);
    CHECK(cam.project(op + V3{0, 0, 0.9f}, px, py));
    CHECK(b.intentAt(cam, px, py, 1.0f) == Battle::Intent::Attack);
    b.setKeys(false, false);
    CHECK(b.intentAt(cam, px, py, 1.0f) == Battle::Intent::Select);
    // The march done, it is the man they were sent after that each goes for, wherever he has got to: the moment a soldier's
    // march is over (and he is not already fighting someone met on the way), the tapped foe is his quarry.
    const V3 again = b.unitPosition(foe - 1);
    cam.lookAt(again.x, again.y, 60);
    CHECK(cam.project(again + V3{0, 0, 0.9f}, px, py));
    CHECK(b.pickAt(cam, px, py, 1.0f).kind == Battle::Pick::Kind::Enemy);
    b.tap(cam, px, py, 1.0f);  // (the Watch, at the far foe again)
    b.advance(0.05);
    for (EntityId id : sent) CHECK(b.world().units()[id - 1].queue.size() == 1);
    int wentForHim = 0;
    std::vector<uint8_t> marching(b.world().units().size(), 1);
    for (int tick = 0; tick < 20 * 240 && wentForHim == 0 && b.world().units()[foe - 1].alive(); ++tick) {
        b.advance(0.05);
        for (EntityId id : sent) {
            const Unit& u = b.world().units()[id - 1];
            if (!u.alive() || !marching[id - 1] || !u.queue.empty()) continue;
            marching[id - 1] = 0;
            CHECK(u.targetUnit == foe);
            wentForHim += u.targetUnit == foe;
        }
    }
    CHECK(wentForHim > 0);
    // A foe near at hand (within kGatherMetres of them) is each man's quarry at once, as it always was.
    const std::vector<EntityId> left = b.selectedAlive();
    CHECK(!left.empty());
    if (left.empty()) return;
    V3 mid{};
    for (EntityId id : left) mid = mid + illyria::game::toV3(b.world().units()[id - 1].pos) * (1.0f / static_cast<float>(left.size()));
    EntityId near = kNoEntity;
    best = 1e9f;
    for (const Unit& u : b.world().units()) {
        if (u.owner != Battle::kEnemy || !u.alive() || u.id == foe) continue;
        const float d = (illyria::game::toV3(u.pos) - mid).length();
        if (d < best) best = d, near = u.id;
    }
    CHECK(best < Battle::kGatherMetres);
    // (The order itself, not a tap: by now the Watch may be hand to hand with him, and a tap on a man in a melee lands on
    // whichever man's picture is nearest the finger, one of our own as often as not. The tap is tested above, on a foe
    // who stands apart. With the field plan's changes the Ford's first minute brings them together sooner.)
    b.orderAttackUnit(near);
    b.advance(0.05);
    const EntityId picked = b.world().units()[left.front() - 1].targetUnit;
    CHECK(picked != kNoEntity && picked != foe && b.world().units()[picked - 1].owner == Battle::kEnemy);
    for (EntityId id : left) {
        if (!b.world().units()[id - 1].alive()) continue;
        CHECK(b.world().units()[id - 1].targetUnit == picked);
        CHECK(b.world().units()[id - 1].queue.empty());
    }
}

TEST(orders_replay_identically) {
    const auto play = [](uint64_t seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        std::vector<EntityId> red, blue;
        for (int i = 0; i < 6; ++i) {
            blue.push_back(w.spawnUnit(0, at(0, i * 3), kEast, unitStats(i % 2 ? UnitType::LightCavalry : UnitType::LightInfantry)));
            red.push_back(w.spawnUnit(1, at(50, i * 3 + 10), -kEast, unitStats(i % 2 ? UnitType::Archers : UnitType::Warrior)));
        }
        std::vector<Command> cmds;
        for (int i = 0; i < 6; ++i) {
            if (i < 2) cmds.push_back(attack(0, blue[static_cast<size_t>(i)], red[5], blue[5]));
            else cmds.push_back(move(0, blue[static_cast<size_t>(i)], at(80, i * 3), i == 4));
            cmds.push_back(move(1, red[static_cast<size_t>(i)], at(-20, i * 3)));
        }
        w.step(cmds);
        steps(w, 40 * kTicksPerSecond);
        return w.checksum();
    };
    CHECK(play(11) == play(11));
    CHECK(play(11) != play(12));
}

// --- The order queue (Command::queue, Unit::queue, world_orders.cpp advanceQueue) ----------------------------------

namespace {
Command queued(Command c) {
    c.queue = true;
    return c;
}
Fixed apart(const World& w, EntityId id, const Vec3& p) { return (w.findUnit(id)->pos - p).flat().length(); }
}  // namespace

TEST(a_man_given_a_then_b_arrives_at_a_then_goes_on_to_b) {
    World w(WorldConfig{});
    const EntityId id = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
    const Vec3 a = at(40, 0), b = at(40, 40);
    w.step(std::vector<Command>{move(0, id, a), queued(move(0, id, b))});
    CHECK(w.findUnit(id)->queue.size() == 1);  // B waits behind A
    bool reachedA = false;
    int whenA = -1, whenB = -1;
    for (int t = 0; t < 40 * kTicksPerSecond && whenB < 0; ++t) {
        w.step({});
        if (!reachedA && apart(w, id, a) < m(2)) reachedA = true, whenA = t;
        if (reachedA && apart(w, id, b) < m(2)) whenB = t;
        if (!reachedA) CHECK(w.findUnit(id)->moveTarget.x == a.x && w.findUnit(id)->moveTarget.y == a.y);  // still bound for A
    }
    std::printf("  at A after %.1f s, at B after %.1f s\n", whenA / 30.0, whenB / 30.0);
    CHECK(reachedA);
    CHECK(whenB > whenA);
    CHECK(w.findUnit(id)->queue.empty());
    CHECK(apart(w, id, b) < m(2));
}

TEST(a_plain_order_replaces_the_orders_in_hand_and_the_queue) {
    World w(WorldConfig{});
    const EntityId id = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
    w.step(std::vector<Command>{move(0, id, at(60, 0)), queued(move(0, id, at(60, 60))), queued(move(0, id, at(0, 60)))});
    CHECK(w.findUnit(id)->queue.size() == 2);
    const Vec3 d = at(-40, 0);
    order(w, move(0, id, d));  // not queued: replaces A and clears B and C
    CHECK(w.findUnit(id)->queue.empty());
    steps(w, 40 * kTicksPerSecond);
    CHECK(apart(w, id, d) < m(2));
    CHECK(!w.findUnit(id)->hasMoveTarget);  // and has not gone on to B or C
}

TEST(halt_clears_the_queue_too) {
    World w(WorldConfig{});
    const EntityId id = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
    w.step(std::vector<Command>{move(0, id, at(80, 0)), queued(move(0, id, at(80, 80)))});
    steps(w, 60);
    CHECK(w.findUnit(id)->queue.size() == 1);
    order(w, Command{0, id, Command::Type::Stop, {}});
    CHECK(w.findUnit(id)->queue.empty());
    const Vec3 stopped = w.findUnit(id)->pos;
    steps(w, 10 * kTicksPerSecond);
    CHECK(apart(w, id, stopped) < Fixed::fromRatio(1, 10));
}

TEST(a_hunt_that_ends_with_its_quarry_goes_on_to_the_next_order_and_not_to_another_foe) {
    World w(WorldConfig{});
    const EntityId hunter = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::Berserker));
    const EntityId prey = w.spawnUnit(1, at(14, 0), kEast, harmless(UnitType::LightInfantry, 30));
    const EntityId other = w.spawnUnit(1, at(18, 6), kEast, harmless(UnitType::LightInfantry, 400));  // a foe he would choose
    const Vec3 home = at(-50, 0);
    w.step(std::vector<Command>{attack(0, hunter, prey), queued(move(0, hunter, home))});
    int t = 0;
    while (w.findUnit(prey)->alive() && t++ < 30 * kTicksPerSecond) w.step({});
    CHECK(!w.findUnit(prey)->alive());
    steps(w, 30 * kTicksPerSecond);
    CHECK(w.findUnit(other)->hp == w.findUnit(other)->stats.maxHp);  // not touched: he did not choose him
    CHECK(apart(w, hunter, home) < m(3));
}

TEST(the_queue_is_bounded_and_an_order_that_cannot_be_done_is_passed_over) {
    World w(WorldConfig{});
    const EntityId id = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
    const EntityId dead = w.spawnUnit(1, at(5, 5), kEast, harmless(UnitType::LightInfantry, 1));
    std::vector<Command> cs{move(0, id, at(30, 0))};
    for (int k = 0; k < 12; ++k) cs.push_back(queued(move(0, id, at(30, 5 + k))));
    w.step(cs);
    CHECK(w.findUnit(id)->queue.size() == World::kMaxQueuedOrders);
    // A queued attack on a man who is dead by then is passed over within the tick: the next begins.
    World v(WorldConfig{});
    const EntityId a = v.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
    const EntityId gone = v.spawnUnit(1, at(5, 5), kEast, harmless(UnitType::LightInfantry, 1));
    v.step(std::vector<Command>{move(0, a, at(10, 0)), queued(attack(0, a, gone)), queued(move(0, a, at(10, 30)))});
    steps(v, 1);
    v.step({});
    (void)dead;
    steps(v, 40 * kTicksPerSecond);
    CHECK(v.findUnit(a)->queue.empty());
}

TEST(a_battle_with_a_queue_is_deterministic_and_hashes_the_queue_only_while_there_is_one) {
    const auto play = [](bool withQueue) {
        World w(WorldConfig{});
        const EntityId id = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::LightInfantry));
        const EntityId two = w.spawnUnit(0, at(0, 4), kEast, unitStats(UnitType::Archers));
        w.spawnUnit(1, at(90, 20), kEast, unitStats(UnitType::HeavyInfantry));
        std::vector<Command> cs{move(0, id, at(40, 0)), move(0, two, at(40, 4))};
        if (withQueue) {
            cs.push_back(queued(move(0, id, at(40, 40))));
            cs.push_back(queued(move(0, id, at(80, 40), true)));
            cs.push_back(queued(Command{0, two, Command::Type::AttackGround, at(70, 20)}));
        }
        w.step(cs);
        steps(w, 5 * kTicksPerSecond);
        return w.checksum();
    };
    CHECK(play(true) == play(true));
    CHECK(play(false) == play(false));
    CHECK(play(true) != play(false));
    constexpr uint64_t kGolden = 0x30c7d5949b3ce239;  // (was 0x730f7d4d7c645fc6 before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the scene's one archer has no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0x9e76becec350c7ef before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, softer squad shocks for a flank, a running man let go: docs/BALANCE.md); was 0xa13807e3b5d2af5c before bowmen carried fire arrows: docs/GAME_DESIGN.md §4.2.2.1; the first with a queue)
    if (play(true) != kGolden) std::printf("  queue checksum: 0x%016llx\n", static_cast<unsigned long long>(play(true)));
    CHECK(play(true) == kGolden);
}

TEST(every_formation_has_exactly_a_place_a_man) {
    // (A square of five had six places: a march went to a man who was not there.)
    for (int f = 0; f < illyria::game::kFormationCount; ++f)
        for (int n = 1; n <= 40; ++n) CHECK(illyria::game::formationLayout(illyria::game::kFormationOrder[f], n, 1.5f).size() == static_cast<size_t>(n));
}

TEST(horse_ordered_at_the_middle_of_a_foes_engines_or_the_ground_beside_one_ride_a_sortie) {
    // (Review 6: a right-click with the Light Cavalry selected, the camera centred on the two engines of a train, sent no
    // rider out. The click fell between the engines: a pick of their squad, which was a plain attack. battle_command.cpp.)
    illyria::game::SkirmishSetup setup;
    setup.defend = true;
    Battle b(42, illyria::game::Scenario::Capital, setup);
    int horse = -1, train = -1;
    for (size_t i = 0; i < b.squads().size(); ++i) {
        const illyria::game::Squad& s = b.squads()[i];
        if (s.owner == Battle::kPlayer && s.type == UnitType::LightCavalry) horse = static_cast<int>(i);
        if (s.owner == Battle::kEnemy && s.type == UnitType::Catapult && train < 0) train = static_cast<int>(i);
    }
    CHECK(horse >= 0 && train >= 0);
    if (horse < 0 || train < 0) return;
    const auto riding = [&] {
        int n = 0;
        for (EntityId id : b.squads()[static_cast<size_t>(horse)].members) n += b.world().units()[id - 1].sortie != Unit::Sortie::None;
        return n;
    };
    illyria::game::Camera cam;
    cam.setBounds(Battle::kWorldSize);
    cam.setViewport(1600, 900);
    cam.setHeightFn([&b](float x, float y) { return b.heightAt(x, y); });
    // The middle of the train (between its two engines), as the reviewer aimed.
    const V3 mid = b.squadCentre(b.squads()[static_cast<size_t>(train)], false);
    cam.lookAt(mid.x, mid.y, 25);
    float px, py;
    CHECK(cam.project(mid, px, py));
    b.selectSquad(horse);
    b.tap(cam, px, py, 1.0f);
    b.advance(0.1);
    const int first = riding();
    std::printf("  a click on the train's middle: %d riders out (\"%s\")\n", first, b.notice().c_str());
    CHECK(first > 0 && first == b.aliveCount(b.squads()[static_cast<size_t>(horse)]));
    CHECK(b.notice().rfind("Sortie at the engine: ", 0) == 0);
    // And the ground a few paces beside an engine.
    CHECK(b.engineNear(mid + V3{6, 0, 0}) != kNoEntity && b.engineNear(mid + V3{60, 0, 0}) == kNoEntity);
}
