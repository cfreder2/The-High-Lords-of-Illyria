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

TEST(attacks_on_gates_walls_and_scenery_go_to_those_who_can_harm_them) {
    CHECK(World::canBatter(unitStats(UnitType::Catapult)));
    CHECK(World::canBatter(unitStats(UnitType::DwarfGrenadier)));
    CHECK(World::canBatter(unitStats(UnitType::Wizards)));
    CHECK(!World::canBatter(unitStats(UnitType::Archers)));
    CHECK(!World::canBatter(unitStats(UnitType::HeavyInfantry)));
}

TEST(the_catapults_boulder_forecast_is_shown_for_the_ground_they_are_ordered_to_shell) {
    // The siege's two engines, selected and ordered to shell open ground 70 m off (well inside their reach): for each a place it would come down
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
    const V3 mark = at - front * 70.0f;
    // (An order at the ground is one stone each: loaded, they throw it at once and there is no more to show. The next is
    // shown for as long as they wind for it.)
    b.orderAttackGround(mark);
    b.advance(0.1);
    CHECK(b.stoneForecasts().empty());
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
    constexpr uint64_t kGolden = 0x6e0d20da8db25e19;  // (was 0x28b9d0a0bf4ad199 before squads marched as one body, the crescent and the circle, and the computer learning the new orders, 2026-12-31: docs/ORDERS_PLAN.md, steps 2 and 3; docs/BALANCE.md, "The computer's new orders") (was 0x8fc07ea23e745b39 before men on foot ran, each with his own pace and wind, and arrows hurt a running man more: docs/GAME_DESIGN.md, "Running and Wind") (was 0x30c7d5949b3ce239 before men closed up to go through a gap, held a breach they were not ordered through and planned their way anew when they got nowhere (Unit::stallAt is hashed), and an arrow a shield catches stayed in it: docs/GAME_DESIGN.md, "A crowd at a gap") (was 0x730f7d4d7c645fc6 before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the scene's one archer has no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0x9e76becec350c7ef before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, softer squad shocks for a flank, a running man let go: docs/BALANCE.md); was 0xa13807e3b5d2af5c before bowmen carried fire arrows: docs/GAME_DESIGN.md §4.2.2.1; the first with a queue)
    if (play(true) != kGolden) std::printf("  queue checksum: 0x%016llx\n", static_cast<unsigned long long>(play(true)));
    CHECK(play(true) == kGolden);
}

TEST(a_click_on_the_ground_is_one_shot_each_and_spends_no_fire) {
    Battle b(11);
    std::vector<EntityId> men;
    size_t bows = 0, throwers = 0;
    for (const Unit& u : b.world().units())
        if (u.owner == 0 && u.alive() && u.stats.ranged.muzzleSpeed > Fixed::zero()) {
            men.push_back(u.id);
            (u.stats.ranged.kind == ProjectileKind::Arrow || u.stats.ranged.kind == ProjectileKind::Stone ? bows : throwers) += 1;
        }
    CHECK(bows > 0);
    CHECK(throwers > 0);
    V3 at{};
    for (const EntityId id : men) at = at + illyria::game::toV3(b.world().units()[id - 1].pos) * (1.0f / static_cast<float>(men.size()));
    b.select(men);
    b.orderAttackGround(at - illyria::game::toV3(b.world().units()[men[0] - 1].facing) * 60.0f, false);
    b.advance(0.1);
    size_t told = 0;
    for (const EntityId id : men) {
        const Unit& u = b.world().units()[id - 1];
        const bool plain = u.stats.ranged.kind == ProjectileKind::Arrow || u.stats.ranged.kind == ProjectileKind::Stone;
        CHECK(plain || !u.hasAttackTarget);
        told += u.hasAttackTarget;
    }
    CHECK(told == bows);
    for (int k = 0; k < 200; ++k) b.advance(0.1);
    for (const EntityId id : men) {
        const Unit& u = b.world().units()[id - 1];
        if (u.hasAttackTarget) std::printf("  still at it: type %d, %.0f m from the mark, loosed %d\n", static_cast<int>(u.stats.type), (u.attackTarget - u.pos).flat().length().toDouble(), static_cast<int>(u.shotTick));
        CHECK(!u.hasAttackTarget);
    }
}

TEST(a_click_on_a_watchtower_is_at_the_men_up_on_it) {
    // (The owner: "I'm trying to attack the archers up on archer towers, but it's just picking the tower?")
    Battle b(11, illyria::game::Scenario::Siege);
    auto& w = const_cast<illyria::sim::World&>(b.world());
    int tower = -1;
    for (size_t i = 0; i < w.works().size() && tower < 0; ++i)
        if (w.works()[i].def.kind == illyria::sim::Work::Kind::Watchtower && w.works()[i].standing()) tower = static_cast<int>(i);
    CHECK(tower >= 0);
    if (tower < 0) return;
    const auto& def = w.works()[static_cast<size_t>(tower)].def;
    // One foe of theirs up there, and everyone else of theirs off it.
    EntityId foe = kNoEntity;
    std::vector<EntityId> bows, swords;
    for (const Unit& u : w.units()) {
        if (!u.alive()) continue;
        if (u.owner != Battle::kPlayer && foe == kNoEntity) foe = u.id;
        if (u.owner == Battle::kPlayer && u.stats.ranged.muzzleSpeed > illyria::sim::Fixed::zero() && u.stats.ranged.kind == illyria::sim::ProjectileKind::Arrow) bows.push_back(u.id);
        if (u.owner == Battle::kPlayer && u.stats.ranged.muzzleSpeed <= illyria::sim::Fixed::zero()) swords.push_back(u.id);
    }
    CHECK(foe != kNoEntity && !bows.empty() && !swords.empty());
    for (const Unit& u : w.units())
        if (u.owner != Battle::kPlayer && u.id != foe && (u.pos - def.a).flat().length() < illyria::sim::Fixed::fromInt(4)) const_cast<Unit&>(u).hp = 0;
    Unit& man = const_cast<Unit&>(w.units()[foe - 1]);
    man.pos = def.a, man.pos.z = def.a.z + def.height, man.perch = tower;
    const V3 foot = illyria::game::toV3(def.a), top = foot + V3{0, 0, static_cast<float>(def.height.toDouble())};
    illyria::game::Camera cam;
    cam.setBounds(Battle::kWorldSize);
    cam.setViewport(800, 600);
    cam.setHeightFn([&b](float x, float y) { return b.heightAt(x, y); });
    cam.lookAt(foot.x, foot.y, 45);
    float tx, ty, fx, fy;
    CHECK(cam.project(top + V3{0.8f, 0, 0.1f}, tx, ty) && cam.project(foot + V3{0, 0, 0.3f}, fx, fy));
    using K = Battle::Pick::Kind;
    b.select(bows);
    CHECK(b.pickAt(cam, tx, ty, 1.0f).index == static_cast<int>(foe) - 1);
    CHECK(b.pickAt(cam, fx, fy, 1.0f).kind == K::Enemy);  // its legs: him too, for those who can shoot him
    b.select(swords);
    CHECK(b.pickAt(cam, fx, fy, 1.0f).kind == K::Work);   // those who cannot go at the timber
}
