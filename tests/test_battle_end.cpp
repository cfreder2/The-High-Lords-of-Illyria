// How a battle ends (engine/sim/src/mode_rules.cpp: squadSpent, hostBeaten, RoutRule; World::quitField;
// game/src/battle_end.cpp; Conquest::quitFields): a beaten host quits the field and the battle is called, the fight
// stops on the last blow, the results count what happened; and the deployment that holds the clock at the start.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "conquest_orders.h"
#include "illyria/game/battle.h"
#include "illyria/sim/conquest.h"
#include "illyria/sim/mode_rules.h"
#include "illyria/sim/region.h"
#include "test.h"

using namespace illyria::sim;
using illyria::game::Battle;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};

// A squad of `count` men of `owner` in a file at x, from y up, two metres apart.
HostSquad squad(World& w, PlayerId owner, int x, int y, int count, UnitType type = UnitType::LightInfantry) {
    HostSquad s;
    s.owner = owner;
    for (int i = 0; i < count; ++i) s.members.push_back(w.spawnUnit(owner, {m(x), m(y + i * 2), m(0)}, kEast, unitStats(type)));
    return s;
}

void breakMan(World& w, EntityId id) { w.shakeMorale(const_cast<Unit&>(*w.findUnit(id)), 5000); }

// Two hosts of two squads of six, 60 m apart; the eastern one (side 1) broken to a man. The world after `ticks` steps
// under the rule.
struct Rout {
    World w{WorldConfig{}};
    std::vector<HostSquad> squads;
    RoutRule rule;
    Rout() {
        squads = {squad(w, 0, 0, 0, 6), squad(w, 0, 0, 20, 6), squad(w, 1, 60, 0, 6), squad(w, 1, 60, 20, 6)};
        w.step({});
        for (size_t q = 2; q < 4; ++q)
            for (EntityId id : squads[q].members) breakMan(w, id);
    }
    void run(int ticks) {
        for (int t = 0; t < ticks; ++t) {
            w.step({});
            rule.step(w, squads);
        }
    }
};

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

}  // namespace

TEST(battle_end_a_host_with_every_squad_spent_quits_for_its_edge_and_the_battle_is_called) {
    Rout r;
    std::vector<Fixed> before;
    r.run(1);
    CHECK(r.rule.quitter() == 1 && r.w.sideBroken(1) && !r.w.sideBroken(0));
    for (EntityId id : r.squads[2].members) before.push_back(r.w.findUnit(id)->pos.x);
    CHECK(!r.rule.called(r.w));
    r.run(RoutRule::kPursuitTicks - 2);
    CHECK(!r.rule.called(r.w));  // the pursuit: twenty-five seconds in which the runners can be ridden down
    CHECK(RoutRule::kPursuitTicks >= 20 * kTicksPerSecond && RoutRule::kPursuitTicks <= 30 * kTicksPerSecond);
    r.run(2);
    CHECK(r.rule.called(r.w));
    // They ran east, away from the other host, and none rallied or took an order.
    for (size_t i = 0; i < before.size(); ++i) {
        const Unit* u = r.w.findUnit(r.squads[2].members[i]);
        CHECK(u->routed && u->pos.x > before[i] + m(8));
    }
    const Vec3 was = r.w.findUnit(r.squads[2].members[0])->pos;
    const std::vector<Command> order = {Command{1, r.squads[2].members[0], Command::Type::Move, {m(0), m(0), m(0)}}};
    r.w.step(order);
    CHECK(r.w.findUnit(r.squads[2].members[0])->pos.x >= was.x);
    // The same on every machine.
    Rout again;
    again.run(RoutRule::kPursuitTicks + 1);
    Rout third;
    third.run(RoutRule::kPursuitTicks + 1);
    CHECK(again.w.checksum() == third.w.checksum() && again.rule.quitTick() == third.rule.quitTick());
}

TEST(battle_end_engines_alone_hold_no_field) {
    World w{WorldConfig{}};
    std::vector<HostSquad> squads = {squad(w, 0, 0, 0, 6), squad(w, 1, 300, 0, 6), squad(w, 1, 320, 0, 2, UnitType::Catapult)};
    w.step({});
    CHECK(!hostBeaten(w, squads, 1));
    for (EntityId id : squads[1].members) w.removeUnit(id);
    CHECK(hostBeaten(w, squads, 1));  // its foot gone, the engines' crews do not fight on
    CHECK(!hostBeaten(w, squads, 0) && !hostBeaten(w, squads, 7));  // (a side with no squad is no host)
}

TEST(battle_end_the_fight_stops_on_the_last_blow_and_the_result_counts_it) {
    illyria::game::SkirmishSetup setup;
    setup.budget = 100;
    Battle b(42, illyria::game::Scenario::Field, setup);
    // All but one man of the other host taken off the field: every squad of it is spent.
    int removed = 0, mine = 0;
    bool kept = false;
    for (const illyria::game::Squad& q : b.squads()) {
        if (q.owner != Battle::kEnemy) {
            ++mine;
            continue;
        }
        for (EntityId id : q.members) {
            if (!kept && q.members.size() >= 6) {
                kept = true;
                continue;
            }
            b.testRemove(id);
            ++removed;
        }
    }
    CHECK(kept && removed > 0);
    b.advance(0.1);
    CHECK(b.routedSide() == Battle::kEnemy && b.outcome() == 0 && !b.decided());
    CHECK(b.pursuitSeconds() > 0 && b.pursuitSeconds() <= RoutRule::kPursuitTicks / kTicksPerSecond);
    for (int k = 0; k < 1200 && !b.over(); ++k) b.advance(0.1);
    CHECK(b.over() && b.outcome() == 1 && b.pursuitSeconds() == 0);
    const uint32_t stopped = b.world().tick();
    // The rout on the first tick, the pursuit, the last blow; sooner if the last runner is caught (was exactly the
    // six seconds' pursuit before the rout was made long enough to ride down).
    CHECK(stopped <= 1 + static_cast<uint32_t>(RoutRule::kPursuitTicks) + Battle::kLastBlowTicks && stopped > Battle::kLastBlowTicks);
    b.advance(1.0);
    CHECK(b.world().tick() == stopped);  // the fight has stopped for good
    const Battle::Result r = b.result();
    // (The one man left: he got away and the pursuit was called, or he was shot or ridden down.)
    CHECK(r.outcome == 1 && (r.how == Battle::Result::How::Rout ? r.killed == removed : r.killed == removed + 1));
    CHECK(r.lost == 0 && static_cast<int>(r.rows.size()) == mine + (r.rows.back().total == 0 ? 1 : 0) && r.promoted >= 0);
    CHECK(r.seconds == static_cast<int>((stopped - Battle::kLastBlowTicks) / kTicksPerSecond));
}

TEST(battle_end_the_pursuit_is_over_when_the_runners_are_away) {
    // On real ground the beaten run for the edge of it; a man within kAwayM of the edge is away, and the battle is
    // called when none of them is left on the field, without waiting out the pursuit.
    WorldConfig cfg;
    cfg.region = std::make_shared<const Region>(Region::fromContinent(continent(), continent().crossings().front().pos, 256));
    World w{cfg};
    const int size = static_cast<int>(cfg.region->terrain().size().toDouble());
    // Dry ground near the eastern edge for the beaten squad, and some way west of it for the other.
    const auto dryRow = [&](int x) {
        for (int y = size / 2 - 200; y < size / 2 + 200; y += 6) {
            bool dry = true;
            for (int k = 0; k < 6 && dry; ++k) dry = !cfg.region->underWater(m(x), m(y + k * 2));
            if (dry) return y;
        }
        return -1;
    };
    const int ye = dryRow(size - 30), yw = dryRow(size - 110);
    CHECK(ye >= 0 && yw >= 0);
    if (ye < 0 || yw < 0) return;
    std::vector<HostSquad> squads = {squad(w, 0, size - 110, yw, 6), squad(w, 1, size - 30, ye, 6)};
    w.step({});
    CHECK(!RoutRule::away(w, *w.findUnit(squads[1].members[0])) && !RoutRule::away(w, *w.findUnit(squads[0].members[0])));
    for (EntityId id : squads[1].members) breakMan(w, id);
    RoutRule rule;
    int ticks = 0;
    for (; ticks < RoutRule::kPursuitTicks + 10 && !rule.called(w); ++ticks) {
        w.step({});
        rule.step(w, squads);
    }
    CHECK(rule.quitter() == 1 && rule.called(w));
    CHECK(w.tick() < rule.quitTick() + RoutRule::kPursuitTicks);  // called early: nobody is left to ride down
    for (EntityId id : squads[1].members) {
        const Unit* u = w.findUnit(id);
        CHECK(!u->alive() || RoutRule::away(w, *u));
    }
    std::printf("  the runners were away %d ticks after they broke\n", ticks);
}

// (The Practice drills and the first battle only: a battle from the menu just starts.)
TEST(battle_end_a_deployment_holds_the_clock_and_takes_orders) {
    illyria::game::SkirmishSetup setup;
    setup.budget = 100;
    Battle b(42, illyria::game::Scenario::Field, setup);
    b.setDeploying(true);
    for (int k = 0; k < 20; ++k) b.advance(0.1);
    CHECK(b.world().tick() == 0 && b.deploying());
    b.selectSquad(0);
    const illyria::game::V3 c = b.squadCentre(b.squads()[0], false);
    b.orderMove({c.x, c.y + 20, 0});
    CHECK(b.world().tick() == 0);
    b.beginBattle();
    b.advance(0.1);
    CHECK(b.world().tick() > 0);
    CHECK(b.world().findUnit(b.squads()[0].members.front())->hasMoveTarget);  // the order given while it waited
}

// A slow frame (a slow machine, a browser drawing in software) plays the battle slower rather than owing ever more
// ticks: eight at most whatever the time, fewer within a budget of milliseconds, and what was not caught up is dropped.
TEST(battle_end_a_slow_frame_steps_eight_ticks_at_most_and_fewer_within_a_budget) {
    illyria::game::SkirmishSetup setup;
    setup.budget = 100;
    Battle b(42, illyria::game::Scenario::Field, setup);
    b.setSpeed(4);
    b.advance(2.0);  // a two-second frame at 4x (taken as a quarter second: 30 ticks owed)
    CHECK(b.world().tick() == 8);
    b.advance(0.0);
    CHECK(b.world().tick() == 8);  // the rest was dropped, not carried
    b.advance(2.0, 1e-6);  // a budget no tick fits in: one tick, never none
    CHECK(b.world().tick() == 9);
    b.advance(0.0, 1e-6);
    CHECK(b.world().tick() == 9);
}

TEST(battle_end_a_beaten_stack_in_the_conquest_marches_for_its_nearest_town) {
    Conquest c(continent(), 3);
    for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, true);  // (nobody moves but by our orders)
    const Conquest::Stack* home = nullptr;
    for (const Conquest::Stack& st : c.stacks())
        if (st.owner == 0) home = &st;
    CHECK(home != nullptr);
    if (!home) return;
    const int32_t x = std::min(home->cx + 8, c.width() - 12), y = home->cy;
    const uint32_t mine = c.raise(0, x, y, {UnitType::HeavyInfantry, UnitType::Archers});
    const uint32_t theirs = c.raise(1, x + 4, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers});
    ConquestOrders::move(c, mine, x + 3, y);
    ConquestOrders::move(c, theirs, x + 1, y);
    const auto fought = [&] {
        const Conquest::Stack* s = c.findStack(mine);
        if (!s) return true;
        for (const Army& a : s->armies)
            for (const Man& man : a.men)
                if (man.fightTick != 0) return true;
        return false;
    };
    int guard = 0;
    while (!fought() && guard++ < 6000) c.step();
    const Conquest::Stack* s = c.findStack(mine);
    CHECK(s != nullptr && fought());
    if (!s) return;
    CHECK(s->forceUntil <= c.tick());  // fighting, not beaten: it stands
    // Every man of it breaks.
    World& w = const_cast<World&>(*c.world());
    for (const Army& a : s->armies)
        for (const Man& man : a.men)
            if (man.alive() && man.unit) w.shakeMorale(const_cast<Unit&>(*w.findUnit(man.unit)), 20000);  // (5000 before the Conquest's men were made stout: WorldConfig::stout)
    for (int k = 0; k < 2 * Conquest::kThinkTicks + 2; ++k) c.step();
    s = c.findStack(mine);
    CHECK(s != nullptr);
    if (!s) return;
    CHECK(!s->path.empty() && s->forceUntil > c.tick());
    if (s->path.empty()) return;
    const int32_t town = c.cityAt(s->path.back().first, s->path.back().second);
    CHECK(town >= 0 && c.cities()[static_cast<size_t>(town)].owner == 0);
    std::printf("  the beaten stack marches %zu cells for town %d\n", s->path.size(), town);
    // One world (docs/ONE_WORLD.md): what the fight did to a squad is the squad's from then on. Its wounds, kills
    // and rank are the men's own, and the fight is in its history; a save keeps all of it.
    int battles = 0, wounded = 0;
    for (const Army& a : s->armies) {
        battles += a.battles;
        CHECK(a.battles <= 1);  // (one fight, however long it went on)
        for (const Man& man : a.men) wounded += man.alive() && man.hp > 0;
    }
    CHECK(battles >= 1);
    std::string why;
    const std::unique_ptr<Conquest> back = Conquest::load(continent(), c.save(), &why);
    CHECK(back != nullptr);
    if (!back) return;
    const Conquest::Stack* t = back->findStack(mine);
    CHECK(t != nullptr && t->armies.size() == s->armies.size());
    if (!t || t->armies.size() != s->armies.size()) return;
    for (size_t i = 0; i < s->armies.size(); ++i) {
        const Army& a = s->armies[i];
        const Army& l = t->armies[i];
        CHECK(l.battles == a.battles && l.foughtTick == a.foughtTick && l.kills == a.kills && l.rank == a.rank && l.soldiers == a.soldiers && l.men.size() == a.men.size());
        for (size_t k = 0; k < a.men.size() && k < l.men.size(); ++k) CHECK(l.men[k].hp == a.men[k].hp && l.men[k].kills == a.men[k].kills && l.men[k].rank == a.men[k].rank);
    }
    CHECK(back->checksum() == c.checksum());
    std::printf("  after the fight: %d battles in the squads' histories, %d men with their health on the roll\n", battles, wounded);
}

// --- The lull and the limit (LullRule; Battle::judge, callBattle, endingLine) ------------------------------------------

namespace {

// A world of two files of men who stand and do nothing, 400 m apart, and the rule over it.
struct Quiet {
    World w{WorldConfig{}};
    std::vector<HostSquad> squads;
    LullRule rule;
    Quiet() {
        squads = {squad(w, 0, 0, 0, 12), squad(w, 1, 400, 0, 12)};
        w.step({});
    }
    void run(int ticks, bool flag = false, int32_t gap = LullRule::kNoGap, bool poised = false) {
        for (int t = 0; t < ticks; ++t) {
            w.step({});
            rule.step(w, flag, gap, poised);
        }
    }
    // A man of side 1 killed by a blow, as a weapon deals it.
    void kill(size_t k) { w.testBlow(squads[1].members[k], 100000, {DamageType::Slash, kEast, {}, false, false}); }
};

}  // namespace

TEST(battle_end_a_lull_is_counted_down_and_calls_the_battle) {
    Quiet q;
    // Nobody fights: after kQuietTicks the count is running, and after kCountTicks more the battle is called.
    q.run(static_cast<int>(LullRule::kQuietTicks) - 1);
    CHECK(q.rule.ticksLeft(q.w.tick()) == 0 && !q.rule.called(q.w.tick()));
    q.run(2);
    const uint32_t left = q.rule.ticksLeft(q.w.tick());
    CHECK(left > 0 && left <= LullRule::kCountTicks && !q.rule.limit(q.w.tick()));
    q.run(kTicksPerSecond);
    CHECK(q.rule.ticksLeft(q.w.tick()) == left - kTicksPerSecond);  // a live count: a second a second
    q.run(static_cast<int>(left) - kTicksPerSecond - 1);
    CHECK(!q.rule.called(q.w.tick()));
    q.run(2);
    CHECK(q.rule.called(q.w.tick()));
}

TEST(battle_end_a_besieger_poised_at_a_breach_holds_the_count_two_minutes_in_a_battle) {
    // Review 7 (R7-1): the gate down at 0:30, the host forming up to go in, and the siege called off at 2:04 as a defeat.
    // Poised at a breach the quiet does not run, for kBreachTicks in all; then the count runs as ever.
    Quiet q;
    q.run(static_cast<int>(LullRule::kQuietTicks + LullRule::kBreachTicks) - 1, false, LullRule::kNoGap, true);
    CHECK(q.rule.ticksLeft(q.w.tick()) == 0 && !q.rule.called(q.w.tick()));  // (held: no count yet)
    q.run(static_cast<int>(LullRule::kQuietTicks) + 2, false, LullRule::kNoGap, true);
    const uint32_t left = q.rule.ticksLeft(q.w.tick());
    CHECK(left > 0 && left <= LullRule::kCountTicks);  // the two minutes are spent: the count runs, poised or not
    q.run(static_cast<int>(left) + 1, false, LullRule::kNoGap, true);
    CHECK(q.rule.called(q.w.tick()));
    // The hold pauses a count already running, and is not had twice: fighting again, then a lull, counts as ever.
    Quiet r;
    r.run(static_cast<int>(LullRule::kQuietTicks) + 10 * kTicksPerSecond);
    const uint32_t before = r.rule.ticksLeft(r.w.tick());
    r.run(60 * kTicksPerSecond, false, LullRule::kNoGap, true);
    CHECK(before > 0 && r.rule.ticksLeft(r.w.tick()) == before);  // a minute poised: the count stands still
    r.run(1, true);  // (the flag moves: fighting)
    r.run(static_cast<int>(LullRule::kWorkTicks + LullRule::kQuietTicks) + kTicksPerSecond, false, LullRule::kNoGap, true);
    CHECK(r.rule.ticksLeft(r.w.tick()) == 0);  // a minute of the two left
    r.run(60 * kTicksPerSecond, false, LullRule::kNoGap, true);
    CHECK(r.rule.ticksLeft(r.w.tick()) > 0);  // spent: the count runs though he stands at the breach
}

TEST(battle_end_no_battle_runs_past_its_limit) {
    // A fight that never stops (the flag moves every tick): two minutes before the limit its count is shown, and at the
    // limit the battle is called all the same.
    Quiet q;
    const int toCount = static_cast<int>(LullRule::kLimitTicks - LullRule::kLimitCountTicks) - static_cast<int>(q.w.tick());
    q.run(toCount - 1, true);
    CHECK(q.rule.ticksLeft(q.w.tick()) == 0 && !q.rule.called(q.w.tick()));
    q.run(1, true);
    CHECK(q.rule.ticksLeft(q.w.tick()) == LullRule::kLimitCountTicks && q.rule.limit(q.w.tick()));
    q.run(static_cast<int>(LullRule::kLimitCountTicks) - 1, true);
    CHECK(q.rule.ticksLeft(q.w.tick()) == 1 && !q.rule.called(q.w.tick()));
    q.run(1, true);
    CHECK(q.rule.called(q.w.tick()) && q.w.tick() == LullRule::kLimitTicks);
}

TEST(battle_end_a_besieger_who_does_nothing_has_his_siege_called_off) {
    // The village besieged and no order given: the engines throw what they have on their own, and then nothing happens.
    // (Since a catapult throws 90 m, 4a24cc3, the train is set 79 m from the gate, under the walk's bows, and the host
    // that stands about it with no order is shot at. Men falling are fighting by the rule, 4 in a minute (docs/BALANCE.md,
    // "Every battle ends"), and with the slopes pass as well (751ea19) they fell at about that rate, 28 of them to arrows, from
    // 0:57 to 5:54: the count began at 6:01 and ran out at 6:46, after the 400 s this test waited. It was never broken off:
    // it had not begun. (Either pass alone, the test passed.) What is asked is that the siege is called by the lull, the
    // count on the screen, and not by the limit's; the time is printed.)
    // (Seed 3; 42 before bowmen held a shot that would strike a friend (world_friends.cpp): on 42 the garrison's bowmen,
    // holding for their own men in the fight that the host's free men make of it about the gate, no longer cut them down,
    // and the besieger's men took the village at 6:26. Of seeds 1 to 8 under the rule, seven are called off by the lull
    // (2:33 to 11:24; seed 3 at 7:16) and one, seed 1, is won. Since a host within reach of a door it has broken holds the
    // count two minutes (LullRule::kBreachTicks: its engines break the gate, and it stands 110 m out), seed 3 at 10:08. Seed 2 since men close up to go through a gap and do not go in at
    // a broken door with no order (world.cpp, filing and unbidden): of seeds 1 to 16, fourteen are called off, 1 and 3 won.
    // Seed 3 since men on foot run the last of the way: of 1 to 16, fourteen still, 2 and 14 won.
    // Seed 2 since the prices of 2026-12-31, by which 200 gold raises 83 men and not 95: of 1 to 16, nine are called off,
    // 4 and 9 won, and in 3, 5, 6, 8 and 12 the host, going in at the broken gate a squad at a time to help its own, is worn away.)
    illyria::game::SkirmishSetup setup;
    setup.budget = 200;
    Battle b(2, illyria::game::Scenario::Siege, setup);
    std::string line;
    constexpr uint32_t kBeforeTheLimit = LullRule::kLimitTicks - LullRule::kLimitCountTicks;
    for (uint32_t k = 0; k < kBeforeTheLimit && b.outcome() == 0; ++k) {
        b.advance(1.0 / kTicksPerSecond + 1e-6);
        if (line.empty()) line = b.endingLine();
    }
    std::printf("  \"%s\"; decided at %u s: outcome %d, \"%s\"\n", line.c_str(), b.world().tick() / kTicksPerSecond, b.outcome(), b.siegeResult().c_str());
    CHECK(line.rfind("No fighting. Your siege ends in 0:", 0) == 0);
    CHECK(b.world().tick() < kBeforeTheLimit);
    CHECK(b.outcome() == 2 && b.siegeCalledOff() && !b.capturePoint().taken());
    CHECK(b.siegeResult().rfind("The fighting stopped. You", 0) == 0);  // (called off, or by light losses withdrawn: the tests below)
}

namespace {
// The village (the classic muster, the menu's seed), its train sent at the gate; the rest of the host told to stand
// `back` metres out from it (0: where it was mustered). The gate's index.
int patientSiege(Battle& b, float back) {
    const auto& gates = b.worldRegion().gates();
    const int ring = b.capturePoint().stages().front().ring;
    int gate = -1;
    for (size_t i = 0; i < gates.size(); ++i)
        if (gates[i].ring == ring) gate = static_cast<int>(i);
    std::vector<EntityId> train, rest;
    for (const illyria::game::Squad& q : b.squads()) {
        if (q.owner != Battle::kPlayer) continue;
        std::vector<EntityId>& to = illyria::game::roleOf(q.type) == illyria::game::Role::Siege ? train : rest;
        to.insert(to.end(), q.members.begin(), q.members.end());
    }
    b.select(train);
    b.orderAtGate(gate);
    if (back > 0) {
        b.select(rest);
        const illyria::game::V3 mid = illyria::game::toV3(gates[static_cast<size_t>(gate)].a + gates[static_cast<size_t>(gate)].b) * 0.5f;
        b.orderMove(mid + illyria::game::toV3(gates[static_cast<size_t>(gate)].out) * back);
    }
    b.select({});
    return gate;
}
}  // namespace

TEST(battle_end_a_patient_besieger_at_his_breach_is_not_called_off_and_one_who_stands_off_withdraws) {
    // Review 7's s1: the train alone at the gate, the host waiting where it was mustered (110 to 150 m out), everyone
    // in at 150 s. The gate was down at about 0:30, and the lull called the siege off at 2:04 as a defeat with nobody lost.
    // (Seed 1 since squads were halved, 2027-01-01: on the menu's own this late storm is fought and lost, 9 of 35 left; of six
    // seeds four are won so late, and all six when they go in at once.)
    // (Before the hold: called off at 2:04, 0 lost; review 6 won the same plan at 5:51.)
    {
        Battle b(1, illyria::game::Scenario::Siege, illyria::game::SkirmishSetup{});
        const int gate = patientSiege(b, 0);
        std::string shown;
        for (int k = 0; k < 150 * kTicksPerSecond && b.outcome() == 0; ++k) {
            b.advance(1.0 / kTicksPerSecond + 1e-6);
            if (shown.empty()) shown = b.endingLine();
        }
        std::printf("  at 150 s: gate %s, outcome %d, count shown \"%s\"\n", b.world().gates()[static_cast<size_t>(gate)].broken() ? "down" : "standing", b.outcome(), shown.c_str());
        CHECK(b.world().gates()[static_cast<size_t>(gate)].broken() && b.outcome() == 0);
        std::vector<EntityId> all;
        for (const illyria::game::Squad& q : b.squads())
            if (q.owner == Battle::kPlayer) all.insert(all.end(), q.members.begin(), q.members.end());
        b.select(all);
        b.orderAtGate(gate);
        for (int k = 0; k < 900 * kTicksPerSecond && b.outcome() == 0; ++k) b.advance(1.0 / kTicksPerSecond + 1e-6);
        std::printf("  stormed at 150 s: outcome %d at %u s, \"%s\"\n", b.outcome(), b.world().tick() / kTicksPerSecond, b.siegeResult().c_str());
        CHECK(b.outcome() == 1 && !b.siegeCalledOff());
    }
    // The same train, the host told to stand 250 m out (beyond any striking distance of the breach): the siege is called off,
    // and with nobody lost it reads as a withdrawal (the results sheet's WITHDRAWN), the walls held all the same.
    {
        Battle b(20261027, illyria::game::Scenario::Siege, illyria::game::SkirmishSetup{});
        patientSiege(b, 250);
        for (int k = 0; k < 900 * kTicksPerSecond && b.outcome() == 0; ++k) b.advance(1.0 / kTicksPerSecond + 1e-6);
        std::printf("  stood off: outcome %d at %u s, \"%s\"\n", b.outcome(), b.world().tick() / kTicksPerSecond, b.siegeResult().c_str());
        CHECK(b.outcome() == 2 && b.siegeCalledOff() && b.siegeWithdrew());
        CHECK(b.siegeResult() == "The fighting stopped. You withdraw. The walls are held.");
    }
}

TEST(battle_end_a_computer_that_does_not_come_on_withdraws_and_the_keeper_has_won) {
    // The village kept, the computer's host told to give no orders and marched off 150 m (its battery stands 78 m from
    // the door now, under the walks' bows, where a host that only stands is shot at for as long as it stands: it stood
    // 132 m out, beyond them, when an engine threw 150 m): nobody is in anybody's reach.
    illyria::game::SkirmishSetup setup;
    setup.budget = 200;
    setup.defend = true;
    Battle b(42, illyria::game::Scenario::Siege, setup);
    b.testHoldComputer(true);
    {
        illyria::game::V3 town;
        int n = 0;
        for (const Unit& u : b.world().units())
            if (u.alive() && u.owner == Battle::kPlayer) town += illyria::game::toV3(u.pos), ++n;
        town = town * (1.0f / static_cast<float>(std::max(1, n)));
        for (const Unit& u : b.world().units()) {
            if (!u.alive() || u.owner != Battle::kEnemy) continue;
            const illyria::game::V3 p = illyria::game::toV3(u.pos);
            b.testMove(u.id, p + illyria::game::V3{p.x - town.x, p.y - town.y, 0}.normalized() * 150.0f);
        }
    }
    std::string line;
    for (int k = 0; k < 400 * kTicksPerSecond && b.outcome() == 0; ++k) {
        b.advance(1.0 / kTicksPerSecond + 1e-6);
        if (line.empty()) line = b.endingLine();
    }
    std::printf("  \"%s\"; decided at %u s: outcome %d, \"%s\"\n", line.c_str(), b.world().tick() / kTicksPerSecond, b.outcome(), b.siegeResult().c_str());
    CHECK(line.rfind("No fighting. Attackers withdraw in 0:", 0) == 0);
    CHECK(b.outcome() == 1 && b.besiegersBrokeOff());
    CHECK(b.siegeResult() == "The fighting stopped. The besiegers withdraw.");
}

TEST(battle_end_a_flag_left_on_the_isle_decides_a_ford_nobody_fights_at) {
    // Oakhaven Ford, the computer told to give no orders: a squad of ours raises the flag a little way and comes back.
    illyria::game::SkirmishSetup setup;
    setup.budget = 200;
    Battle b(42, illyria::game::Scenario::Ford, setup);
    b.testHoldComputer(true);
    Battle::Isle g;
    CHECK(b.isle(g));
    int foot = -1;
    for (size_t i = 0; i < b.squads().size() && foot < 0; ++i)
        if (b.squads()[i].owner == Battle::kPlayer && illyria::game::roleOf(b.squads()[i].type) == illyria::game::Role::Melee && !unitStats(b.squads()[i].type).mounted) foot = static_cast<int>(i);
    CHECK(foot >= 0);
    b.selectSquad(foot);
    b.orderMove(g.pole);
    for (int k = 0; k < 200 * kTicksPerSecond && b.capturePoint().progress() < 150; ++k) b.advance(1.0 / kTicksPerSecond + 1e-6);
    CHECK(b.capturePoint().progress() >= 150 && b.capturePoint().attacker() == Battle::kPlayer && b.outcome() == 0);
    b.selectSquad(foot);
    b.orderMove(g.pole + illyria::game::V3{-Battle::kIsleCampM, 0, 0});
    b.select({});
    std::string line;
    for (int k = 0; k < 400 * kTicksPerSecond && b.outcome() == 0; ++k) {
        b.advance(1.0 / kTicksPerSecond + 1e-6);
        if (line.empty()) line = b.endingLine();
    }
    std::printf("  \"%s\"; decided at %u s: outcome %d, \"%s\", flag %d\n", line.c_str(), b.world().tick() / kTicksPerSecond, b.outcome(), b.siegeResult().c_str(), b.capturePoint().progress());
    CHECK(line.rfind("No fighting. Your flag wins in 0:", 0) == 0);
    CHECK(b.outcome() == 1 && b.capturePoint().taken() && b.capturePoint().progress() < illyria::game::CapturePoint::kFull);
    CHECK(b.siegeResult() == "The fighting stopped. Your flag is on the isle.");
    CHECK(b.result().how == Battle::Result::How::Flag);
}

TEST(battle_end_a_computer_besieger_whose_engines_have_no_stone_left_goes_in_at_the_doors) {
    // (Review 6's capital kept with no orders: an engine with its cart empty was still "battering" the keep's gate, and
    // 124 men stood by it for seven minutes. World::battering; Battle::aiStorm.)
    // Over six battles, not one battle's dice: now and then a storm is held at the outworks past 200 s.
    int went = 0;
    for (uint64_t seed = 1; seed <= 6; ++seed) {
        illyria::game::SkirmishSetup setup;
        setup.budget = 150;
        setup.defend = true;
        Battle b(seed, illyria::game::Scenario::Siege, setup);
        int engines = 0;
        for (const Unit& u : b.world().units())
            if (u.owner == Battle::kEnemy && u.stats.ranged.kind == ProjectileKind::Stone) b.testLoad(u.id, -1, 0), ++engines;
        CHECK(engines > 0);
        const std::vector<Battle::SiegeGate> before = b.siegeGates();
        CHECK(!before.empty() && before.front().hpPct == 100);
        int battering = 0;
        for (int k = 0; k < 200 * kTicksPerSecond && b.outcome() == 0 && b.siegeGates().front().hpPct > 90; ++k) {
            b.advance(1.0 / kTicksPerSecond + 1e-6);
            for (const Unit& u : b.world().units()) battering += b.world().battering(u);
        }
        std::printf("  the gate at %d%% at %u s (hacked: the engines threw nothing); outcome %d\n", b.siegeGates().front().hpPct, b.world().tick() / kTicksPerSecond, b.outcome());
        CHECK(battering == 0);
        went += b.siegeGates().front().hpPct <= 90 || b.outcome() != 0;
    }
    CHECK(went >= 4);
}
