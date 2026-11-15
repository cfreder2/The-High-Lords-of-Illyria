// Position, support and the Rally (engine/sim/src/world_tactics.cpp): what makes a plan pay.
#include <cstdio>
#include <memory>
#include <vector>

#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;

std::shared_ptr<const Region> illyriaRegion() {
    static const auto region = std::make_shared<const Region>(Region::generateIllyria(20261027));
    return region;
}

// A still target: it never fights back or turns, and has no shield.
UnitStats dummy(UnitType type = UnitType::HeavyInfantry) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.ranged.autoRange = Fixed::zero();
    s.shield.blockChance = Fixed::zero();
    s.maxHp = 5000;
    return s;
}

void shake(World& w, EntityId id, int32_t points) { w.shakeMorale(const_cast<Unit&>(*w.findUnit(id)), points); }

bool told(const World& w, TacticEvent::Kind kind, EntityId unit) {
    for (const TacticEvent& e : w.tactics())
        if (e.kind == kind && e.unit == unit) return true;
    return false;
}
}  // namespace

TEST(a_man_wading_strikes_weaker_and_is_struck_harder) {
    WorldConfig cfg;
    cfg.region = illyriaRegion();
    World w(cfg);
    const Vec3 ford = cfg.region->ford();
    const EntityId wet = w.spawnUnit(0, ford, kEast, unitStats(UnitType::HeavyInfantry));
    const EntityId dry = w.spawnUnit(1, {m(500), m(600), m(0)}, kWest, unitStats(UnitType::HeavyInfantry));
    const EntityId giant = w.spawnUnit(0, ford + Vec3{m(2), m(0), m(0)}, kEast, unitStats(UnitType::Giants));
    CHECK(w.wading(*w.findUnit(wet)));
    CHECK(!w.wading(*w.findUnit(dry)));
    CHECK(!w.wading(*w.findUnit(giant)));  // a giant wades as he walks
    // On the level (no height between them): the wader half as strong, the man on the bank half again as strong against him.
    CHECK(w.positionPct(*w.findUnit(wet), *w.findUnit(dry), m(1), m(0)) == -50);
    CHECK(w.positionPct(*w.findUnit(dry), *w.findUnit(wet), m(1), m(0)) == 50);
    CHECK(w.positionPct(*w.findUnit(dry), *w.findUnit(giant), m(1), m(0)) == 0);
    // Missiles: three quarters more on a man in the water.
    CHECK(w.wadeShotPct(*w.findUnit(wet)) == 175);
    CHECK(w.wadeShotPct(*w.findUnit(dry)) == 100);
}

TEST(the_high_ground_tells_in_a_melee_and_a_volley) {
    World w{WorldConfig{}};
    const EntityId a = w.spawnUnit(0, {}, kEast, unitStats(UnitType::HeavyInfantry));
    const EntityId b = w.spawnUnit(1, {m(2), m(0), m(0)}, kWest, unitStats(UnitType::HeavyInfantry));
    const Unit& ua = *w.findUnit(a);
    const Unit& ub = *w.findUnit(b);
    CHECK(w.positionPct(ua, ub, m(10), m(0)) == 0);
    CHECK(w.positionPct(ua, ub, m(10), -m(1)) == 30);   // a 1 in 10 slope, striking down (was 20 before the land pass)
    CHECK(w.positionPct(ua, ub, m(10), -m(3)) == 40);   // at most (was 30)
    CHECK(w.positionPct(ua, ub, m(10), Fixed::fromRatio(1, 2)) == -15);  // striking up (was -10)
    CHECK(w.positionPct(ua, ub, m(10), m(5)) == -35);   // at most (was -20)
    CHECK(World::heightShotPct(m(0)) == 100);
    CHECK(World::heightShotPct(m(1)) == 100);
    CHECK(World::heightShotPct(m(5)) == 120);
    CHECK(World::heightShotPct(m(30)) == 150);
    CHECK(World::heightShotPct(-m(8)) == 65);  // shooting up a hill loses as much (was 100: nothing, before the land pass)
    CHECK(World::heightShotPct(-m(30)) == 60);
}

TEST(a_charge_into_the_back_of_men_fighting_breaks_them_on_the_spot) {
    // Two foot face a friend of the riders' and trade blows with him; light horse rides into their backs. Met head on by
    // the same two foot with nobody else on them, the charge breaks no one.
    const auto run = [](bool fromBehind, int& broken, bool& word) {
        World w(WorldConfig{});
        UnitStats foe = unitStats(UnitType::LightInfantry);
        foe.maxHp = 5000;
        const EntityId f1 = w.spawnUnit(1, {m(0), m(0), m(0)}, kEast, foe);
        const EntityId f2 = w.spawnUnit(1, {m(0), m(2), m(0)}, kEast, foe);
        UnitStats anvil = unitStats(UnitType::HeavyInfantry);
        anvil.maxHp = 5000;
        anvil.melee.damage = 1;
        if (fromBehind) w.spawnUnit(0, {m(2), m(1), m(0)}, kWest, anvil);
        w.spawnUnit(0, {fromBehind ? -m(30) : m(34), m(0), m(0)}, fromBehind ? kEast : kWest, unitStats(UnitType::LightCavalry));
        w.spawnUnit(0, {fromBehind ? -m(30) : m(34), m(2), m(0)}, fromBehind ? kEast : kWest, unitStats(UnitType::LightCavalry));
        broken = 0;
        word = false;
        for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
            w.step({});
            word = word || told(w, TacticEvent::Kind::Broken, f1) || told(w, TacticEvent::Kind::Broken, f2);
        }
        broken = w.findUnit(f1)->routed + w.findUnit(f2)->routed;
    };
    int rear, front;
    bool rearWord, frontWord;
    run(true, rear, rearWord);
    run(false, front, frontWord);
    std::printf("  light horse on two foot busy with another: from behind %d broken, from the front %d\n", rear, front);
    CHECK(rear == 2);
    CHECK(rearWord);
    CHECK(front == 0);
    CHECK(!frontWord);
}

TEST(braced_pikes_stop_horse_cold_and_say_so) {
    World w(WorldConfig{});
    const EntityId knight = w.spawnUnit(0, {m(28), m(0), m(0)}, kWest, unitStats(UnitType::HeavyCavalry));
    UnitStats pike = dummy(UnitType::Pikemen);
    const EntityId p = w.spawnUnit(1, {}, kEast, pike);
    bool braced = false;
    for (int i = 0; i < 8 * kTicksPerSecond && !braced; ++i) {
        w.step({});
        braced = told(w, TacticEvent::Kind::Braced, p);
    }
    CHECK(braced);
    const Unit& k = *w.findUnit(knight);
    std::printf("  heavy horse on braced pikes: loses %d of %d, morale %d\n", k.stats.maxHp - k.hp, k.stats.maxHp, k.morale);
    CHECK(k.stats.maxHp - k.hp >= 60);
    CHECK(k.morale < kMoraleFull);
    CHECK(w.findUnit(p)->hp == pike.maxHp);
}

TEST(a_man_with_no_order_goes_to_the_help_of_a_friend_fighting_near_him) {
    // A friend and a foe trade blows 32 m from a man with no order (beyond his own aggro reach of 30 m at most).
    const auto run = [](bool hold) {
        World w(WorldConfig{});
        UnitStats tough = unitStats(UnitType::HeavyInfantry);
        tough.maxHp = 5000;
        w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, tough);
        const EntityId foe = w.spawnUnit(1, {m(2), m(0), m(0)}, kWest, tough);
        const EntityId idle = w.spawnUnit(0, {-m(34), m(0), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
        if (hold) {
            Command c{0, idle, Command::Type::SetStance, {}};
            c.hold = true;
            w.step(std::span(&c, 1));
            CHECK(w.findUnit(idle)->hold);
        }
        bool struck = false;
        for (int i = 0; i < 40 * kTicksPerSecond && !struck; ++i) {
            w.step({});
            struck = w.findUnit(idle)->foe == foe;
        }
        return std::pair{struck, w.findUnit(idle)->pos.x};
    };
    const auto [helped, x] = run(false);
    const auto [heldHelped, heldX] = run(true);
    CHECK(helped);
    CHECK(x > -m(6));
    CHECK(!heldHelped);
    CHECK(heldX == -m(34));  // a man told to hold has not moved a step
}

TEST(horse_sent_to_help_rides_round_to_the_flank_and_free_horse_rides_straight_in) {
    // The ride round to the foe's flank is a commander's (Command::Answer); of himself a rider goes straight to his friend.
    const auto run = [](bool commanded) {
        World w(WorldConfig{});
        UnitStats tough = unitStats(UnitType::HeavyInfantry);
        tough.maxHp = 5000;
        const EntityId friendly = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, tough);
        const EntityId foe = w.spawnUnit(1, {m(2), m(0), m(0)}, kWest, tough);
        const EntityId horse = w.spawnUnit(0, {-m(30), m(3), m(0)}, kEast, unitStats(UnitType::LightCavalry));
        if (commanded) {
            for (int i = 0; i < kTicksPerSecond; ++i) w.step({});  // (the two locked first)
            Command c{0, horse, Command::Type::Answer, {}};
            c.targetUnit = friendly;
            w.step(std::span(&c, 1));
        }
        bool word = false;
        Fixed widest = Fixed::zero();
        for (int i = 0; i < 30 * kTicksPerSecond && !word; ++i) {
            w.step({});
            widest = max(widest, abs(w.findUnit(horse)->pos.y));
            word = told(w, TacticEvent::Kind::Rear, foe) || told(w, TacticEvent::Kind::Flanked, foe) || told(w, TacticEvent::Kind::Broken, foe);
        }
        return std::pair{widest, word};
    };
    const auto [sentWide, sentWord] = run(true);
    const auto [freeWide, freeWord] = run(false);
    std::printf("  sent: swung %.1f m wide; free: %.1f m\n", sentWide.toDouble(), freeWide.toDouble());
    CHECK(sentWide > m(8));  // out to the wing, not in at the front past his friend
    CHECK(sentWord);         // and his charge landed in the flank or the back
    CHECK(freeWide < m(6));  // of himself, straight in
}

TEST(the_lords_rally_brings_back_every_broken_man_in_earshot_and_then_waits) {
    World w{WorldConfig{}};
    const EntityId lord = w.spawnUnit(0, {}, kEast, unitStats(UnitType::Hero));
    std::vector<EntityId> near, far;
    for (int i = 0; i < 4; ++i) near.push_back(w.spawnUnit(0, {m(25), m(i * 2), m(0)}, kEast, unitStats(UnitType::LightInfantry)));
    far.push_back(w.spawnUnit(0, {m(90), m(0), m(0)}, kEast, unitStats(UnitType::LightInfantry)));
    for (EntityId id : near) shake(w, id, 2000);
    shake(w, far[0], 2000);
    w.step({});
    for (EntityId id : near) CHECK(w.findUnit(id)->routed);
    CHECK(w.canRally(*w.findUnit(lord)));
    CHECK(w.rallyHeard(*w.findUnit(lord)) == 4);
    const uint64_t before = w.checksum();
    const Command call{0, lord, Command::Type::Rally, {}};
    // Not another side's to give.
    Command theirs = call;
    theirs.player = 1;
    w.step(std::span(&theirs, 1));
    CHECK(w.findUnit(near[0])->routed);
    (void)before;
    w.step(std::span(&call, 1));
    CHECK(w.rallyCalls().size() == 1);
    CHECK(w.rallyCalls()[0].kind == RallyCall::Kind::Order);
    CHECK(w.rallyCalls()[0].rallied == 4);
    for (EntityId id : near) CHECK(!w.findUnit(id)->routed);
    CHECK(w.findUnit(far[0])->routed);  // out of earshot (60 m; 40 m before the field plan's second pass)
    CHECK(!w.canRally(*w.findUnit(lord)));
    CHECK(w.findUnit(lord)->rallyCooldown > 12 * kTicksPerSecond);  // (a quarter of a minute; a minute before the field plan, half of one after its first pass)
    CHECK(w.findUnit(lord)->rallyCooldown <= 15 * kTicksPerSecond);
    // Called again at once: nothing.
    shake(w, near[0], 2000);
    w.step({});
    w.step(std::span(&call, 1));
    CHECK(w.rallyCalls().empty());
    CHECK(w.findUnit(near[0])->routed);
}

TEST(a_broken_mans_rally_countdown_is_halved_by_his_lord_within_20_m) {
    const auto ticks = [](int lordAt, int& real) {
        World w{WorldConfig{}};
        const EntityId man = w.spawnUnit(0, {}, kEast, unitStats(UnitType::LightInfantry));
        if (lordAt > 0) {
            UnitStats lord = unitStats(UnitType::Hero);
            w.spawnUnit(0, {m(lordAt), m(0), m(0)}, kEast, lord);
        }
        const_cast<Unit&>(*w.findUnit(man)).callCooldown = 0;
        shake(w, man, 2000);
        w.step({});
        const int32_t told = w.rallyTicks(*w.findUnit(man));
        real = -1;
        for (int t = 1; t < 90 * kTicksPerSecond; ++t) {
            // (The lord's own "Hold the line!" would bring him back at once: this is the countdown without it.)
            for (const Unit& u : w.units()) const_cast<Unit&>(u).callCooldown = 100;
            w.step({});
            if (!w.findUnit(man)->routed) {
                real = t;
                break;
            }
        }
        return told;
    };
    int aloneReal, closeReal, farReal;
    const int32_t alone = ticks(0, aloneReal), close = ticks(15, closeReal), far = ticks(28, farReal);
    std::printf("  rally countdown: alone %d ticks (took %d), lord at 15 m %d (took %d), lord at 28 m %d (took %d)\n", alone, aloneReal, close, closeReal, far,
                farReal);
    CHECK(alone > 0 && aloneReal > 0);
    CHECK(std::abs(alone - aloneReal) <= 12);  // the card's countdown is the truth, to a census
    CHECK(std::abs(close - closeReal) <= 12);
    CHECK(close * 2 <= far + 12);              // within 20 m: half the time of a lord who only leads from 28 m
    CHECK(close < alone);
    // A foe within his safe reach: no countdown at all.
    World w{WorldConfig{}};
    const EntityId man = w.spawnUnit(0, {}, kEast, unitStats(UnitType::LightInfantry));
    w.spawnUnit(1, {m(10), m(0), m(0)}, kWest, dummy());
    shake(w, man, 2000);
    w.step({});
    CHECK(w.rallyTicks(*w.findUnit(man)) == -1);
}

TEST(idle_means_no_order_nothing_to_fight_and_not_holding) {
    World w{WorldConfig{}};
    const EntityId a = w.spawnUnit(0, {}, kEast, unitStats(UnitType::HeavyInfantry));
    w.step({});
    CHECK(World::standsIdle(*w.findUnit(a)));
    const Command go{0, a, Command::Type::Move, {m(30), m(0), m(0)}};
    w.step(std::span(&go, 1));
    CHECK(!World::standsIdle(*w.findUnit(a)));
    Command hold{0, a, Command::Type::SetStance, {}};
    hold.hold = true;
    w.step(std::span(&hold, 1));
    CHECK(w.findUnit(a)->hasMoveTarget);  // a stance touches no order in hand
    const Command stop{0, a, Command::Type::Stop, {}};
    w.step(std::span(&stop, 1));
    CHECK(!World::standsIdle(*w.findUnit(a)));  // holding is meant, not idle
    hold.hold = false;
    w.step(std::span(&hold, 1));
    CHECK(World::standsIdle(*w.findUnit(a)));
}

TEST(a_man_with_no_order_keeps_the_bank_and_an_ordered_one_wades_in) {
    WorldConfig cfg;
    cfg.region = illyriaRegion();
    const Region& r = *cfg.region;
    const Vec3 ford = r.ford();
    // The first dry ground west of the ford, and a place 4 m back from the water's edge.
    Fixed x = ford.x;
    const auto wet = [&](Fixed at) { return r.groundAt(at, ford.y) == Ground::Shallows || r.groundAt(at, ford.y) == Ground::DeepWater; };
    while (wet(x)) x -= Fixed::one();
    const Vec3 bank{x - m(4), ford.y, m(0)};
    const auto run = [&](bool ordered) {
        World w(cfg);
        const EntityId foe = w.spawnUnit(1, {x + m(6), ford.y, m(0)}, kWest, dummy());  // standing in the ford
        CHECK(w.wading(*w.findUnit(foe)));
        const EntityId man = w.spawnUnit(0, bank, kEast, unitStats(UnitType::HeavyInfantry));
        CHECK(!w.wading(*w.findUnit(man)));
        if (ordered) {
            Command c{0, man, Command::Type::AttackUnit, w.findUnit(foe)->pos};
            c.targetUnit = foe;
            w.step(std::span(&c, 1));
        }
        bool waded = false;
        for (int t = 0; t < 15 * kTicksPerSecond; ++t) {
            w.step({});
            waded = waded || w.wading(*w.findUnit(man));
        }
        return waded;
    };
    CHECK(!run(false));  // on his own he lets the foe come to the bank
    CHECK(run(true));    // an order takes him across
}

TEST(a_line_on_the_bank_is_not_cowed_by_the_numbers_wading_at_it) {
    // One man, told to hold, with six foes standing within 15 m of him: in the water they count as three (he is shaken
    // by two more than his own number, not five), on open ground as six.
    const auto moraleAfter = [](bool ford) {
        WorldConfig cfg;
        if (ford) cfg.region = illyriaRegion();
        World w(cfg);
        Vec3 bank{}, first{m(5), m(0), m(0)};
        if (ford) {
            const Region& r = *cfg.region;
            Fixed x = r.ford().x;
            while (r.groundAt(x, r.ford().y) == Ground::Shallows || r.groundAt(x, r.ford().y) == Ground::DeepWater) x -= Fixed::one();
            bank = {x - m(2), r.ford().y, m(0)};
            first = {x + m(3), r.ford().y, m(0)};
        }
        const EntityId man = w.spawnUnit(0, bank, kEast, unitStats(UnitType::HeavyInfantry));
        Command hold{0, man, Command::Type::SetStance, {}};
        hold.hold = true;
        int wet = 0;
        for (int k = 0; k < 6; ++k) {
            const EntityId foe = w.spawnUnit(1, first + Vec3{m(k / 2), m(k % 2 ? 2 : -2), m(0)}, kWest, dummy());
            wet += w.wading(*w.findUnit(foe));
        }
        CHECK(wet == (ford ? 6 : 0));
        w.step(std::span(&hold, 1));
        for (int t = 0; t < 3 * kTicksPerSecond; ++t) w.step({});
        return w.findUnit(man)->morale;
    };
    const int32_t bank = moraleAfter(true), open = moraleAfter(false);
    std::printf("  morale after 3 s before six foes: on the bank, they in the water %d; on open ground %d\n", bank, open);
    CHECK(bank > open + 150);
    CHECK(open < kMoraleFull - 300);
}

TEST(tactics_replay_to_the_same_checksum) {
    const auto run = [] {
        World w(WorldConfig{});
        std::vector<EntityId> mine;
        for (int i = 0; i < 6; ++i) mine.push_back(w.spawnUnit(0, {m(0), m(i * 2), m(0)}, kEast, unitStats(UnitType::HeavyInfantry)));
        for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(20), m(i * 2), m(0)}, kWest, unitStats(UnitType::LightInfantry));
        for (int i = 0; i < 4; ++i) w.spawnUnit(0, {-m(30), m(i * 2), m(0)}, kEast, unitStats(UnitType::LightCavalry));
        for (int i = 0; i < 4; ++i) w.spawnUnit(0, {-m(20), m(20 + i * 2), m(0)}, kEast, unitStats(UnitType::Pikemen));
        const EntityId lord = w.spawnUnit(0, {-m(10), m(4), m(0)}, kEast, unitStats(UnitType::Hero));
        for (int t = 0; t < 20 * kTicksPerSecond; ++t) {
            std::vector<Command> cmds;
            if (t == 5) {
                Command c{0, mine[0], Command::Type::SetStance, {}};
                c.hold = true;
                cmds.push_back(c);
            }
            if (t == 300) cmds.push_back({0, lord, Command::Type::Rally, {}});
            w.step(cmds);
        }
        return w.checksum();
    };
    CHECK(run() == run());
}

// --- Land, formations, calls (world_formation.cpp, world_help.cpp) ---

namespace {
// A squad of `n` raised in a rank across y at x, of one formation.
std::vector<EntityId> squadAt(World& w, PlayerId owner, uint32_t squad, FormationKind f, const UnitStats& stats, int n, Fixed x, Fixed y0, const Vec3& facing) {
    std::vector<EntityId> ids;
    for (int i = 0; i < n; ++i) {
        ids.push_back(w.spawnUnit(owner, {x, y0 + Fixed::fromRatio(3 * i, 2), m(0)}, facing, stats));
        w.setSquad(ids.back(), squad, f);
    }
    return ids;
}
int toldCount(const World& w, TacticEvent::Kind kind) {
    int n = 0;
    for (const TacticEvent& e : w.tactics()) n += e.kind == kind;
    return n;
}
bool findGround(const Region& r, Ground want, Vec3& at) {
    for (int y = 40; y < 980; y += 4)
        for (int x = 40; x < 980; x += 4) {
            bool all = true;
            for (int dy = -8; dy <= 8 && all; dy += 4)
                for (int dx = -8; dx <= 8 && all; dx += 4) all = r.groundAt(m(x + dx), m(y + dy)) == want;
            if (all) {
                at = {m(x), m(y), m(0)};
                return true;
            }
        }
    return false;
}
}  // namespace

TEST(every_formation_has_a_price) {
    // The table the manual prints: none of them is free, none is useless.
    const auto& line = World::formationRule(FormationKind::Line);
    const auto& two = World::formationRule(FormationKind::DoubleLine);
    const auto& box = World::formationRule(FormationKind::Box);
    const auto& wedge = World::formationRule(FormationKind::Wedge);
    const auto& loose = World::formationRule(FormationKind::Loose);
    CHECK(line.flankShockPct > 0);                       // a line's flanks are weak
    CHECK(two.shockPct < 0 && two.shotPct > 0);          // two ranks hold their nerve, and are a deeper mark
    CHECK(box.allRound && box.blowPct < 0 && box.shotPct > two.shotPct);  // no flank; poor attack; the arrows' best mark
    CHECK(wedge.blowPct > 0 && wedge.struckAsidePct > 0);                 // strikes hard, dies in the flank
    CHECK(loose.sparePct > 0 && loose.blowPct < 0 && !loose.tight);       // arrows pass; fights worse, and no rank covers a man
    // (Its shocks were +30% before the tactics lab: under arrows that undid what it is for, the more so the bigger the body.)
    CHECK(World::formationRule(FormationKind::None).blowPct == 0);
}

TEST(a_formation_is_its_men_together_and_in_order) {
    World w(WorldConfig{});
    const auto ids = squadAt(w, 0, 1, FormationKind::DoubleLine, dummy(), 4, m(0), m(0), kEast);
    const EntityId alone = w.spawnUnit(0, {m(60), m(0), m(0)}, kEast, dummy());
    w.setSquad(alone, 2, FormationKind::Box);
    for (int i = 0; i < 12; ++i) w.step({});
    CHECK(w.formed(*w.findUnit(ids[0])));
    CHECK(!w.formed(*w.findUnit(alone)));  // a man by himself is no square
    // Struck in the back by a charge, the men there are out of order until they re-form.
    const EntityId rider = w.spawnUnit(1, {-m(30), m(1), m(0)}, kEast, unitStats(UnitType::LightCavalry));
    Command at{1, rider, Command::Type::AttackUnit, {}};
    at.targetUnit = ids[1];
    w.step(std::vector<Command>{at});
    bool disordered = false, lost = false;
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) {
        w.step({});
        disordered = disordered || toldCount(w, TacticEvent::Kind::Disordered) > 0;
        lost = lost || !w.formed(*w.findUnit(ids[0])) || !w.formed(*w.findUnit(ids[1]));
    }
    CHECK(disordered);
    CHECK(lost);
}

TEST(a_square_has_no_flank_and_a_line_has) {
    // Light horse rides into the back of four pikemen. In a square the charge meets a front, and its pikes; in a line it
    // lands in their backs.
    const auto run = [](FormationKind f, bool& braced, bool& square, bool& rear) {
        World w(WorldConfig{});
        const auto ids = squadAt(w, 1, 1, f, dummy(UnitType::Pikemen), 4, m(0), m(0), kEast);
        for (int i = 0; i < 12; ++i) w.step({});
        const EntityId rider = w.spawnUnit(0, {-m(30), m(2), m(0)}, kEast, unitStats(UnitType::LightCavalry));
        Command c{0, rider, Command::Type::AttackUnit, {}};
        c.targetUnit = ids[1];
        w.step(std::vector<Command>{c});
        braced = square = rear = false;
        for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
            w.step({});
            braced = braced || toldCount(w, TacticEvent::Kind::Braced) > 0;
            square = square || toldCount(w, TacticEvent::Kind::Square) > 0;
            rear = rear || toldCount(w, TacticEvent::Kind::Rear) + toldCount(w, TacticEvent::Kind::Broken) + toldCount(w, TacticEvent::Kind::Flanked) > 0;
        }
    };
    bool braced, square, rear;
    run(FormationKind::Box, braced, square, rear);
    CHECK(braced && square && !rear);
    run(FormationKind::Line, braced, square, rear);
    CHECK(!braced && !square && rear);
}

TEST(loose_order_lets_arrows_by) {
    // Twelve bowmen loose at six men for twenty seconds: in loose order the six take well under what two ranks take.
    const auto hurt = [](FormationKind f) {
        WorldConfig cfg;
        cfg.seed = 7;
        World w(cfg);
        const auto marks = squadAt(w, 1, 1, f, dummy(), 6, m(45), m(0), kWest);
        for (int i = 0; i < 12; ++i) w.spawnUnit(0, {m(0), Fixed::fromRatio(3 * i, 2), m(0)}, kEast, unitStats(UnitType::Archers));
        for (int i = 0; i < 20 * kTicksPerSecond; ++i) w.step({});
        int lost = 0;
        for (EntityId id : marks) lost += w.findUnit(id)->stats.maxHp - w.findUnit(id)->hp;
        return lost;
    };
    const int loose = hurt(FormationKind::Loose), two = hurt(FormationKind::DoubleLine);
    std::printf("  arrows on six men in 20 s: loose order %d, two ranks %d\n", loose, two);
    CHECK(two > 0);
    CHECK(loose * 100 < two * 80);
}

TEST(a_rider_who_has_charged_wheels_away_to_come_again) {
    World w(WorldConfig{});
    const EntityId foe = w.spawnUnit(1, {m(0), m(0), m(0)}, kEast, dummy());  // (his back to the rider: a charge into a front that stands is fought out where it lands)
    const EntityId rider = w.spawnUnit(0, {-m(30), m(0), m(0)}, kEast, unitStats(UnitType::LightCavalry));
    Command c{0, rider, Command::Type::AttackUnit, {}};
    c.targetUnit = foe;
    w.step(std::vector<Command>{c});
    int charges = 0;
    Fixed farthest;
    bool struck = false;
    for (int i = 0; i < 20 * kTicksPerSecond; ++i) {
        w.step({});
        if (toldCount(w, TacticEvent::Kind::Charge) > 0) ++charges, struck = true;
        if (struck) farthest = max(farthest, (w.findUnit(rider)->pos - w.findUnit(foe)->pos).flat().length());
    }
    std::printf("  one rider on one man in 20 s: %d charges home, wheeled out to %.1f m\n", charges, farthest.toDouble());
    CHECK(charges >= 2);              // not one charge and then a standing melee
    CHECK(farthest > m(8));           // he rides clear between them
    CHECK(w.findUnit(rider)->alive());
}

TEST(a_squad_that_called_about_arrows_calls_again_at_once_when_a_blade_is_at_it) {
    // Six pikes under arrows from bowmen 45 m off call ("under arrows"). Nine foot then fall on them: the squad calls
    // again within a few seconds, not kCallAgainTicks (25 s) later. (The line plan's line called about arrows, was struck
    // in the flank five seconds after and stood mute for twenty: its reserve, 45 m behind it, never heard.)
    World w(WorldConfig{});
    UnitStats pike = unitStats(UnitType::Pikemen);
    pike.maxHp = 4000;
    pike.aggroRange = m(3);
    squadAt(w, 0, 1, FormationKind::DoubleLine, pike, 6, m(0), m(0), kEast);
    UnitStats bow = unitStats(UnitType::Archers);
    bow.maxHp = 4000;
    for (int i = 0; i < 6; ++i) w.setSquad(w.spawnUnit(1, {m(45), Fixed::fromInt(2 * i) - m(5), m(0)}, kWest, bow), 1, FormationKind::Loose);
    uint32_t shot = 0, blade = 0;
    for (int i = 0; i < 60 * kTicksPerSecond && blade == 0; ++i) {
        std::vector<Command> cmds;
        if (shot != 0 && w.tick() == shot + 2 * kTicksPerSecond)
            for (int k = 0; k < 9; ++k) {
                const EntityId f = w.spawnUnit(1, {m(4), m(12) + Fixed::fromRatio(3 * k, 2), m(0)}, kWest, unitStats(UnitType::LightInfantry));
                w.setSquad(f, 2, FormationKind::Line);
                cmds.push_back({1, f, Command::Type::Move, {m(0), m(1), m(0)}});
            }
        w.step(cmds);
        for (const HelpCall& c : w.helpCalls()) {
            if (c.owner != 0 || c.squad != 1) continue;
            if (c.why == HelpCall::Why::Shot && shot == 0) shot = w.tick();
            else if (c.why != HelpCall::Why::Shot && shot != 0) blade = w.tick();
        }
    }
    std::printf("  called about arrows at %.1f s, about the blades at %.1f s\n", shot / 30.0, blade / 30.0);
    CHECK(shot != 0);
    CHECK(blade != 0 && blade - shot < 15 * kTicksPerSecond);
}

TEST(free_horse_go_at_bowmen_nobody_guards_and_leave_guarded_ones) {
    // Twelve pikes shot at by six bowmen 45 m off, with no bow of their own; eight horse of theirs stand free 40 m behind.
    // The bowmen with six foot of their side beside them: the pikes call and nobody goes. The bowmen bare (no blade of
    // their side within 25 m): the horse answer of themselves and are among them.
    const auto run = [](bool guarded, int& answered, Fixed& nearest) {
        World w(WorldConfig{});
        UnitStats pike = unitStats(UnitType::Pikemen);
        pike.maxHp = 4000;
        squadAt(w, 0, 1, FormationKind::DoubleLine, pike, 12, m(0), -m(9), kEast);
        UnitStats rider = unitStats(UnitType::HeavyCavalry);
        rider.maxHp = 4000;
        const auto horse = squadAt(w, 0, 2, FormationKind::Wedge, rider, 8, -m(40), -m(6), kEast);
        UnitStats bow = unitStats(UnitType::Archers);
        bow.maxHp = 4000;
        std::vector<EntityId> bows;
        for (int i = 0; i < 6; ++i) {
            bows.push_back(w.spawnUnit(1, {m(45), Fixed::fromInt(2 * i) - m(5), m(0)}, kWest, bow));
            w.setSquad(bows.back(), 1, FormationKind::Loose);
        }
        if (guarded) {
            UnitStats guard = unitStats(UnitType::HeavyInfantry);
            guard.maxHp = 4000;
            guard.aggroRange = m(3);
            for (int i = 0; i < 6; ++i) w.setSquad(w.spawnUnit(1, {m(50), Fixed::fromInt(2 * i) - m(5), m(0)}, kWest, guard), 2, FormationKind::Line);
        }
        answered = 0;
        nearest = m(1000);
        for (int i = 0; i < 40 * kTicksPerSecond; ++i) {
            w.step({});
            for (const HelpCall& c : w.helpCalls())
                if (c.owner == 0 && c.squad == 1 && c.why == HelpCall::Why::Shot) answered += c.answer == 2;
            for (EntityId id : horse)
                if (w.findUnit(id)->alive()) nearest = min(nearest, (w.findUnit(id)->pos - w.findUnit(bows[2])->pos).flat().length());
        }
    };
    int guardedAnswers, bareAnswers;
    Fixed guardedNear, bareNear;
    run(true, guardedAnswers, guardedNear);
    run(false, bareAnswers, bareNear);
    std::printf("  under arrows: bowmen guarded, %d answers, horse no nearer than %.0f m; bare, %d answers, %.0f m\n", guardedAnswers, guardedNear.toDouble(), bareAnswers,
                bareNear.toDouble());
    CHECK(guardedAnswers == 0);
    CHECK(guardedNear > m(60));
    CHECK(bareAnswers >= 1);
    CHECK(bareNear < m(6));
}

TEST(a_bowman_struck_at_his_bow_is_helped_by_the_foot_behind_him) {
    // Six bowmen shooting at foot 50 m off, six of their own foot standing free 15 m behind them, and two riders who come
    // in on the bowmen from the side. The bowmen fight nobody (they are at their bows), and are struck: the foot go to them.
    // (Sixty bowmen were ridden down with their own foot standing behind them.)
    World w(WorldConfig{});
    UnitStats bow = unitStats(UnitType::Archers);
    bow.maxHp = 4000;
    const auto bows = squadAt(w, 0, 1, FormationKind::Line, bow, 6, m(0), m(0), kEast);
    const auto foot = squadAt(w, 0, 2, FormationKind::DoubleLine, unitStats(UnitType::HeavyInfantry), 6, -m(15), m(0), kEast);
    UnitStats mark = unitStats(UnitType::HeavyInfantry);
    mark.maxHp = 4000;
    mark.aggroRange = m(3);
    for (int i = 0; i < 6; ++i) w.setSquad(w.spawnUnit(1, {m(50), Fixed::fromInt(2 * i) - m(5), m(0)}, kWest, mark), 1, FormationKind::Line);
    UnitStats rider = unitStats(UnitType::HeavyCavalry);
    rider.maxHp = 4000;
    std::vector<Command> cmds;
    for (int i = 0; i < 2; ++i) {
        const EntityId r = w.spawnUnit(1, {m(2 * i), m(45), m(0)}, kWest, rider);
        w.setSquad(r, 2, FormationKind::Line);
        Command c{1, r, Command::Type::AttackUnit, {}};
        c.targetUnit = bows[static_cast<size_t>(i)];
        cmds.push_back(c);
    }
    w.step(cmds);
    int fought = 0;
    for (int i = 0; i < 45 * kTicksPerSecond; ++i) {
        w.step({});
        for (EntityId id : foot) fought += w.findUnit(id)->alive() && w.findUnit(id)->engaged;
    }
    std::printf("  the foot behind the bowmen: %d man-ticks fighting the riders\n", fought);
    CHECK(fought > 0);
}

TEST(a_man_turned_back_goes_to_his_squads_place) {
    // Six light foot with no order, their lord 45 m behind them. Two of them break and fall back on him; the Rally turns
    // them, and they walk back to the four who stand. All six break: turned back, they go to where the squad stood. With
    // foes on that ground they stay by their lord.
    const auto run = [](int breaks, bool held, Fixed& fromPlace, bool& turned) {
        World w(WorldConfig{});
        const EntityId lord = w.spawnUnit(0, {-m(45), m(0), m(0)}, kEast, unitStats(UnitType::Hero));
        const auto men = squadAt(w, 0, 1, FormationKind::Line, unitStats(UnitType::LightInfantry), 6, m(0), m(0), kEast);
        w.step({});
        for (int i = 0; i < breaks; ++i) shake(w, men[static_cast<size_t>(i)], 5000);
        for (int i = 0; i < 25 * kTicksPerSecond; ++i) {
            for (int k = 0; k < breaks; ++k) shake(w, men[static_cast<size_t>(k)], 5000);  // (kept broken until the Rally)
            w.step({});
        }
        if (held) {
            UnitStats foe = unitStats(UnitType::HeavyInfantry);
            foe.aggroRange = m(3);
            for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(2), Fixed::fromInt(2 * i) - m(5), m(0)}, kWest, foe);
        }
        const Command call{0, lord, Command::Type::Rally, {}};
        w.step(std::span(&call, 1));
        turned = !w.findUnit(men[0])->routed;
        for (int i = 0; i < 40 * kTicksPerSecond; ++i) w.step({});
        fromPlace = w.findUnit(men[0])->pos.flat().length();
    };
    Fixed some, all, held;
    bool turned;
    run(2, false, some, turned);
    CHECK(turned);
    run(6, false, all, turned);
    CHECK(turned);
    run(6, true, held, turned);
    std::printf("  40 s after the Rally, from where the squad stood: two of six broke %.0f m; all six %.0f m; all six with foes on the ground %.0f m\n", some.toDouble(), all.toDouble(),
                held.toDouble());
    CHECK(some < m(10));
    CHECK(all < m(10));
    CHECK(held > m(20));
}

TEST(a_squad_in_trouble_calls_and_the_nearest_free_squad_answers) {
    // Three foot beset by nine, a squad of six friends 45 m off (beyond the 40 m at which a man goes of himself): the
    // three call, the six answer and march. Told to hold, the six stay, and the call goes unanswered.
    const auto run = [](bool hold, int& calls, int& answered, int& fought, uint64_t& sum) {
        World w(WorldConfig{});
        UnitStats tough = unitStats(UnitType::HeavyInfantry);
        tough.maxHp = 4000;
        tough.aggroRange = m(3);  // (they stand where they are and take what comes)
        squadAt(w, 0, 1, FormationKind::DoubleLine, tough, 3, m(0), m(0), kEast);
        const auto friends = squadAt(w, 0, 2, FormationKind::DoubleLine, unitStats(UnitType::HeavyInfantry), 6, -m(45), m(0), kEast);
        std::vector<Command> cmds;
        for (int i = 0; i < 9; ++i) {
            const EntityId f = w.spawnUnit(1, {m(22), Fixed::fromRatio(3 * i, 2) - m(5), m(0)}, kWest, unitStats(UnitType::LightInfantry));
            w.setSquad(f, 1, FormationKind::Line);
            cmds.push_back({1, f, Command::Type::Move, {m(0), m(1), m(0)}});
        }
        if (hold)
            for (EntityId id : friends) {
                Command c{0, id, Command::Type::SetStance, {}};
                c.hold = true;
                cmds.push_back(c);
            }
        w.step(cmds);
        calls = answered = fought = 0;
        for (int i = 0; i < 75 * kTicksPerSecond; ++i) {
            w.step({});
            for (const HelpCall& c : w.helpCalls())
                if (c.owner == 0) {
                    calls += c.squad == 1;
                    if (c.answer != 0) {
                        ++answered;
                        CHECK(c.answer == 2);
                    }
                }
            for (EntityId id : friends) fought += w.findUnit(id)->engaged;
        }
        sum = w.checksum();
    };
    int calls, answered, fought;
    uint64_t sum, again;
    run(false, calls, answered, fought, sum);
    std::printf("  three beset for 75 s: %d calls, %d answered, the six fought %d man-ticks\n", calls, answered, fought);
    CHECK(calls >= 1 && calls <= 3);  // it calls, and not every second (kCallAgainTicks)
    CHECK(answered >= 1);
    CHECK(fought > 0);
    run(false, calls, answered, fought, again);
    CHECK(sum == again);  // the same every time: no clock, no chance outside the world's dice
    run(true, calls, answered, fought, sum);
    CHECK(calls >= 1);
    CHECK(answered == 0);
    CHECK(fought == 0);  // hold means hold
}

TEST(horse_that_answer_take_the_flank) {
    // Twelve foot hold twenty-four; eight light horse stand 90 m behind their own line with no order. They are called,
    // and come round: their charges land in flanks and backs, not on the front.
    // (Four worlds, summed: one world's count is the dice. Before the tactics lab it was the first world alone, which then
    // had 8 charges aside; that world now has none, and the next three have 8, 6 and 4.)
    int front = 0, aside = 0, answers = 0, left = 0;
    for (uint64_t seed = 0; seed < 4; ++seed) {
    WorldConfig config;
    config.seed = seed;
    World w(config);
    UnitStats line = unitStats(UnitType::HeavyInfantry);
    line.maxHp = 600;  // (they stand long enough to be helped)
    squadAt(w, 0, 1, FormationKind::DoubleLine, line, 12, m(0), -m(9), kEast);
    const auto horse = squadAt(w, 0, 2, FormationKind::Wedge, unitStats(UnitType::LightCavalry), 8, -m(90), -m(6), kEast);
    std::vector<Command> cmds;
    for (int i = 0; i < 24; ++i) {
        const EntityId f = w.spawnUnit(1, {m(40 + (i / 12) * 2), Fixed::fromRatio(3 * (i % 12), 2) - m(9), m(0)}, kWest, unitStats(UnitType::LightInfantry));
        w.setSquad(f, 1, FormationKind::DoubleLine);
        cmds.push_back({1, f, Command::Type::Move, {m(0), Fixed::fromRatio(3 * (i % 12), 2) - m(9), m(0)}});
    }
    w.step(cmds);
    for (int i = 0; i < 60 * kTicksPerSecond; ++i) {
        w.step({});
        // (The commander sends them: of themselves they would ride straight to their friends; the flank is an order.)
        std::vector<Command> send;
        for (const HelpCall& c : w.helpCalls()) {
            if (c.owner != 0 || c.squad != 1) continue;
            ++answers;
            for (EntityId id : horse) {
                Command a{0, id, Command::Type::Answer, {}};
                a.targetUnit = c.caller;
                send.push_back(a);
            }
        }
        if (!send.empty()) w.step(send);
        for (const TacticEvent& e : w.tactics())
            if (e.kind == TacticEvent::Kind::Charge && e.owner == 1) (e.detail == 0 ? front : aside) += 1;
    }
    for (EntityId id : horse) left += w.findUnit(id)->alive();
    }
    std::printf("  horse called from 90 m, four worlds: %d answers, charges %d in the flank or back, %d on the front, %d of 32 riders left\n", answers, aside, front, left);
    CHECK(answers >= 4);
    CHECK(aside >= 12);
    CHECK(left >= 16);  // (20 before a man waiting for a place answered the man who struck him: riders stuck in a line pay for it)
}

TEST(answering_is_a_march_of_his_own_that_any_order_ends) {
    World w(WorldConfig{});
    const EntityId caller = w.spawnUnit(0, {m(60), m(0), m(0)}, kEast, dummy());
    const EntityId man = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    CHECK(w.freeToAnswer(*w.findUnit(man)));
    Command c{0, man, Command::Type::Answer, {}};
    c.targetUnit = caller;
    w.step(std::vector<Command>{c});
    CHECK(w.findUnit(man)->helping == caller);
    CHECK(!w.freeToAnswer(*w.findUnit(man)));
    for (int i = 0; i < 2 * kTicksPerSecond; ++i) w.step({});
    CHECK(w.findUnit(man)->pos.x > m(2));  // on his way
    w.step(std::vector<Command>{{0, man, Command::Type::Stop, {}}});
    CHECK(w.findUnit(man)->helping == kNoEntity);
    // ... and he is there when he arrives: free again.
    w.step(std::vector<Command>{c});
    for (int i = 0; i < 40 * kTicksPerSecond && w.findUnit(man)->helping != kNoEntity; ++i) w.step({});
    CHECK(w.findUnit(man)->helping == kNoEntity);
    CHECK((w.findUnit(man)->pos - w.findUnit(caller)->pos).flat().length() < m(6));
}

TEST(woods_hide_men_and_stop_arrows_and_mud_mires) {
    WorldConfig cfg;
    cfg.region = illyriaRegion();
    Vec3 wood, mud;
    if (!findGround(*cfg.region, Ground::Forest, wood)) {
        std::printf("  (no wood on this ground: not tested)\n");
        return;
    }
    {
        World w(cfg);
        const EntityId hidden = w.spawnUnit(0, wood, kEast, dummy());
        const EntityId far = w.spawnUnit(1, wood + Vec3{m(50), m(0), m(0)}, kWest, unitStats(UnitType::Archers));
        for (int i = 0; i < 3 * kTicksPerSecond; ++i) w.step({});
        CHECK(w.inWoods(*w.findUnit(hidden)));
        CHECK(w.concealed(*w.findUnit(hidden), 1));
        CHECK(!w.concealed(*w.findUnit(hidden), 0));     // never from his own side
        CHECK(w.findUnit(far)->reloadRemaining == 0);    // the bowman has not loosed at a man he cannot see
        w.spawnUnit(1, wood + Vec3{m(12), m(0), m(0)}, kWest, dummy());
        for (int i = 0; i < kTicksPerSecond; ++i) w.step({});
        CHECK(!w.concealed(*w.findUnit(hidden), 1));     // a foe within 25 m sees him
    }
    if (findGround(*cfg.region, Ground::Mud, mud) || findGround(*cfg.region, Ground::Swamp, mud)) {
        World w(cfg);
        const EntityId stuck = w.spawnUnit(0, mud, kEast, unitStats(UnitType::HeavyInfantry));
        const EntityId dry = w.spawnUnit(1, {m(500), m(600), m(0)}, kWest, unitStats(UnitType::HeavyInfantry));
        CHECK(w.footing(*w.findUnit(stuck)) == World::Footing::Mire);
        CHECK(w.positionPct(*w.findUnit(stuck), *w.findUnit(dry), m(1), m(0)) == -25);
        CHECK(w.positionPct(*w.findUnit(dry), *w.findUnit(stuck), m(1), m(0)) == 25);
        CHECK(w.wadeShotPct(*w.findUnit(stuck)) == 130);
    }
}

TEST(a_squad_keeps_the_ground_it_was_ordered_to) {
    // A man marched to a place by an order is posted there: a friend fighting 55 m off (beyond his post's tether of 40 m)
    // does not draw him away. Stop frees him: he is a man with no order again.
    // (30 m before the field plan: a posted man then helped nobody beyond 20 m of his post, his own line's next squad included.)
    World w(WorldConfig{});
    UnitStats tough = unitStats(UnitType::HeavyInfantry);
    tough.maxHp = 5000;
    const EntityId posted = w.spawnUnit(0, {m(0), m(8), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    w.step(std::vector<Command>{{0, posted, Command::Type::Move, {m(0), m(0), m(0)}}});
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) w.step({});
    CHECK(w.findUnit(posted)->posted);
    CHECK(!w.freeToAnswer(*w.findUnit(posted)));
    w.spawnUnit(0, {m(55), m(0), m(0)}, kEast, tough);
    UnitStats weak = tough;
    weak.melee.damage = 1;
    const EntityId foe = w.spawnUnit(1, {m(57), m(0), m(0)}, kWest, weak);
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) w.step({});
    CHECK((w.findUnit(posted)->pos - Vec3{m(0), m(0), m(0)}).flat().length() < m(3));  // he kept his ground
    (void)foe;
    w.step(std::vector<Command>{{0, posted, Command::Type::Stop, {}}});
    CHECK(!w.findUnit(posted)->posted);
    CHECK(w.freeToAnswer(*w.findUnit(posted)));
}

TEST(a_posted_man_helps_the_next_squad_of_his_line_and_goes_back_to_his_post) {
    // Posted, with a friend fighting 28 m along the line (a foe within 40 m of his post): he goes to him, fights, and
    // when the foe is dead walks back to where he was put.
    World w(WorldConfig{});
    UnitStats tough = unitStats(UnitType::HeavyInfantry);
    tough.maxHp = 5000;
    const EntityId posted = w.spawnUnit(0, {m(0), m(8), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    w.step(std::vector<Command>{{0, posted, Command::Type::Move, {m(0), m(0), m(0)}}});
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) w.step({});
    CHECK(w.findUnit(posted)->posted);
    w.spawnUnit(0, {m(0), m(28), m(0)}, kEast, tough);
    UnitStats weak = unitStats(UnitType::LightInfantry);
    weak.melee.damage = 1;
    weak.maxHp = 400;
    weak.moraleShockPct = 0;  // (he stands: a man who ran would be let run)
    const EntityId foe = w.spawnUnit(1, {m(2), m(28), m(0)}, kWest, weak);
    bool fought = false;
    Fixed out;
    for (int i = 0; i < 40 * kTicksPerSecond && w.findUnit(foe)->alive(); ++i) {
        w.step({});
        fought = fought || w.findUnit(posted)->engaged;
        out = max(out, w.findUnit(posted)->pos.flat().length());
    }
    CHECK(fought);
    CHECK(out > m(20) && out < m(36));
    CHECK(w.findUnit(posted)->posted);  // the post is still his
    const_cast<Unit&>(*w.findUnit(foe)).hp = 0;
    for (int i = 0; i < 20 * kTicksPerSecond; ++i) w.step({});
    std::printf("  posted man: out to %.0f m to help, back to %.1f m of his post\n", out.toDouble(), w.findUnit(posted)->pos.flat().length().toDouble());
    CHECK(w.findUnit(posted)->pos.flat().length() < m(3));
}

TEST(a_posted_reserve_answers_its_line_when_no_free_squad_can_and_keeps_its_post) {
    // Three foot beset by nine; six friends posted 50 m behind them with nothing near (beyond the 40 m of their tether):
    // no free squad is on the field, so the posted six answer the call, fight, and are still posted where they were put.
    // A posted squad with a foe before its own post does not leave it.
    const auto run = [](bool pressed, int& answered, int& fought, bool& posted) {
        World w(WorldConfig{});
        UnitStats tough = unitStats(UnitType::HeavyInfantry);
        tough.maxHp = 4000;
        tough.aggroRange = m(3);
        squadAt(w, 0, 1, FormationKind::DoubleLine, tough, 3, m(0), m(0), kEast);
        const auto reserve = squadAt(w, 0, 2, FormationKind::DoubleLine, unitStats(UnitType::HeavyInfantry), 6, -m(52), m(0), kEast);
        std::vector<Command> cmds;
        for (EntityId id : reserve) cmds.push_back({0, id, Command::Type::Move, {w.findUnit(id)->pos.x + m(2), w.findUnit(id)->pos.y, m(0)}});
        w.step(cmds);
        for (int i = 0; i < 4 * kTicksPerSecond; ++i) w.step({});
        cmds.clear();
        for (int i = 0; i < 9; ++i) {
            const EntityId f = w.spawnUnit(1, {m(22), Fixed::fromRatio(3 * i, 2) - m(5), m(0)}, kWest, unitStats(UnitType::LightInfantry));
            w.setSquad(f, 1, FormationKind::Line);
            cmds.push_back({1, f, Command::Type::Move, {m(0), m(1), m(0)}});
        }
        // (A foe standing 12 m before the reserve's own post, who never comes on: its own fight is there.)
        if (pressed) {
            UnitStats still = dummy();
            still.melee.damage = 0;
            still.moraleShockPct = 0;
            w.spawnUnit(1, {-m(38), m(4), m(0)}, kWest, still);
        }
        w.step(cmds);
        answered = fought = 0;
        posted = true;
        for (int i = 0; i < 60 * kTicksPerSecond; ++i) {
            w.step({});
            for (const HelpCall& c : w.helpCalls())
                if (c.owner == 0 && c.squad == 1 && c.answer == 2) ++answered;
            for (EntityId id : reserve) {
                const Unit& u = *w.findUnit(id);
                fought += u.alive() && u.engaged && u.pos.x > -m(20);
                posted = posted && (!u.alive() || u.posted);
            }
        }
    };
    int answered, fought;
    bool posted;
    run(false, answered, fought, posted);
    std::printf("  posted reserve 50 m behind its line: %d answers, fought %d man-ticks at the line, still posted %d\n", answered, fought, posted);
    CHECK(answered >= 1);
    CHECK(fought > 0);
    CHECK(posted);
    run(true, answered, fought, posted);
    CHECK(answered == 0);  // a foe before its own post: it stays
}

TEST(under_arrows_horse_do_not_answer_of_themselves_and_ride_at_the_bowmen_when_sent) {
    // Twelve foot shot at by six bowmen 45 m off, with no bow of their own; eight horse of theirs stand free 40 m behind.
    // The foot call; no rider leaves his place for it (before, they rode up to stand beside the foot, under the same
    // arrows). Sent by command (Command::Answer), they ride for the bowmen who shot and are among them.
    // (Every arrow here is caught on a shield, so nobody is known to have shot. Bowmen who have wounded a man and stand
    // with no blade of their side within 25 m are gone at by free horse of themselves, since the field plan's second
    // pass: free_horse_go_at_bowmen_nobody_guards_and_leave_guarded_ones.)
    const auto run = [](bool sent, int& calls, int& answered, Fixed& nearest) {
        World w(WorldConfig{});
        UnitStats shield = unitStats(UnitType::HeavyInfantry);
        shield.maxHp = 4000;
        squadAt(w, 0, 1, FormationKind::DoubleLine, shield, 12, m(0), -m(9), kEast);
        UnitStats rider = unitStats(UnitType::HeavyCavalry);
        rider.maxHp = 4000;
        const auto horse = squadAt(w, 0, 2, FormationKind::Wedge, rider, 8, -m(40), -m(6), kEast);
        UnitStats bow = unitStats(UnitType::Archers);
        bow.maxHp = 4000;
        std::vector<EntityId> bows;
        for (int i = 0; i < 6; ++i) {
            bows.push_back(w.spawnUnit(1, {m(45), Fixed::fromInt(2 * i) - m(5), m(0)}, kWest, bow));
            w.setSquad(bows.back(), 1, FormationKind::Loose);
        }
        calls = answered = 0;
        nearest = m(1000);
        for (int i = 0; i < 40 * kTicksPerSecond; ++i) {
            w.step({});
            std::vector<Command> send;
            for (const HelpCall& c : w.helpCalls()) {
                if (c.owner != 0 || c.squad != 1 || c.why != HelpCall::Why::Shot) continue;
                ++calls;
                answered += c.answer != 0;
                if (sent)
                    for (EntityId id : horse) {
                        Command a{0, id, Command::Type::Answer, {}};
                        a.targetUnit = c.caller;
                        send.push_back(a);
                    }
            }
            if (!send.empty()) w.step(send);
            for (EntityId id : horse)
                if (w.findUnit(id)->alive()) nearest = min(nearest, (w.findUnit(id)->pos - w.findUnit(bows[2])->pos).flat().length());
        }
    };
    int calls, answered;
    Fixed nearest;
    run(false, calls, answered, nearest);
    std::printf("  under arrows, horse free 40 m behind: %d calls, %d answered, the horse no nearer the bowmen than %.0f m\n", calls, answered, nearest.toDouble());
    CHECK(calls >= 1);
    CHECK(answered == 0);
    CHECK(nearest > m(80));
    run(true, calls, answered, nearest);
    std::printf("  ... sent by command: within %.0f m of them\n", nearest.toDouble());
    CHECK(nearest < m(6));
}

TEST(a_rider_posted_near_the_foe_waits_for_his_order_and_helps_the_line_beside_him) {
    // A rider posted, a foe standing 30 m from his post who troubles nobody: the rider stays where he was put (a posted
    // rider who rode at whatever stood within 45 m of his post was tried: horse taken round the foe's end to wait there
    // went in alone). A friend of his fighting that foe 30 m from his post: he rides to his help (a rider's tether is
    // 70 m), and goes back to his post when the foe is dead.
    const auto run = [](bool friendFights, Fixed& nearest, Fixed& back) {
        World w(WorldConfig{});
        const EntityId posted = w.spawnUnit(0, {m(0), m(6), m(0)}, kEast, unitStats(UnitType::HeavyCavalry));
        w.step(std::vector<Command>{{0, posted, Command::Type::Move, {m(0), m(0), m(0)}}});
        for (int i = 0; i < 6 * kTicksPerSecond; ++i) w.step({});
        UnitStats still = unitStats(UnitType::LightInfantry);
        still.maxHp = 2000;
        still.melee.damage = 1;
        still.aggroRange = m(3);
        still.moraleShockPct = 0;
        const EntityId foe = w.spawnUnit(1, {m(30), m(0), m(0)}, kWest, still);
        if (friendFights) {
            UnitStats tough = unitStats(UnitType::HeavyInfantry);
            tough.maxHp = 5000;
            tough.melee.damage = 1;
            w.spawnUnit(0, {m(28), m(0), m(0)}, kEast, tough);
        }
        nearest = m(1000);
        for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
            w.step({});
            nearest = min(nearest, (w.findUnit(posted)->pos - w.findUnit(foe)->pos).flat().length());
        }
        const_cast<Unit&>(*w.findUnit(foe)).hp = 0;
        for (int i = 0; i < 40 * kTicksPerSecond; ++i) w.step({});
        back = w.findUnit(posted)->pos.flat().length();
    };
    Fixed nearest, back;
    run(false, nearest, back);
    CHECK(nearest > m(27));  // he never left his post
    run(true, nearest, back);
    std::printf("  rider posted, a friend fighting 30 m off: he came within %.1f m of the foe, and is %.1f m from his post after\n", nearest.toDouble(), back.toDouble());
    CHECK(nearest < m(4));
    CHECK(back < m(4));
}

TEST(a_broken_man_with_a_blade_at_his_back_is_helped) {
    // A broken friend struck from behind 25 m from a man with no order: the man goes for the striker. (Before: only a
    // friend still fighting drew help, so bowmen ridden down were left to it by horse standing a charge away.)
    World w(WorldConfig{});
    UnitStats tough = unitStats(UnitType::LightInfantry);
    tough.maxHp = 5000;
    const EntityId victim = w.spawnUnit(0, {m(25), m(0), m(0)}, kWest, tough);
    UnitStats striker = unitStats(UnitType::HeavyInfantry);
    striker.maxHp = 5000;
    striker.melee.damage = 1;
    const EntityId foe = w.spawnUnit(1, {m(27), m(0), m(0)}, kWest, striker);
    const EntityId helper = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    for (int i = 0; i < kTicksPerSecond; ++i) w.step({});
    shake(w, victim, 5000);
    bool reached = false;
    for (int i = 0; i < 20 * kTicksPerSecond; ++i) {
        // (He is kept broken and where he is, so that the blade stays at his back.)
        Unit& v = const_cast<Unit&>(*w.findUnit(victim));
        v.morale = 0;
        v.pos = {m(25), m(0), m(0)};
        w.step({});
        reached = reached || (w.findUnit(helper)->pos - w.findUnit(foe)->pos).flat().length() < m(4);
    }
    CHECK(w.findUnit(victim)->routed);
    CHECK(reached);
}

TEST(a_broken_man_falls_back_on_his_lord_and_the_rally_finds_him_there) {
    // Broken 90 m from his lord with no foe near: he walks back to within 15 m of him and stops, where the Rally (40 m)
    // reaches him. With no lord on the field he stands where he stopped.
    const auto run = [](bool lordThere, Fixed& from, int& heard) {
        World w(WorldConfig{});
        const EntityId lord = lordThere ? w.spawnUnit(0, {}, kEast, unitStats(UnitType::Hero)) : kNoEntity;
        const EntityId man = w.spawnUnit(0, {m(90), m(0), m(0)}, kEast, unitStats(UnitType::LightInfantry));
        heard = 0;
        for (int i = 0; i < 40 * kTicksPerSecond; ++i) {
            const_cast<Unit&>(*w.findUnit(man)).morale = 0;  // (kept broken: this is about where he goes)
            for (const Unit& u : w.units()) const_cast<Unit&>(u).callCooldown = 100;
            w.step({});
        }
        from = w.findUnit(man)->pos.flat().length();
        if (lordThere) heard = w.rallyHeard(*w.findUnit(lord));
    };
    Fixed from;
    int heard;
    run(true, from, heard);
    std::printf("  broken 90 m from his lord: after 40 s %.0f m from him, %d in the Rally's earshot\n", from.toDouble(), heard);
    CHECK(from < m(17) && from > m(8));
    CHECK(heard == 1);
    run(false, from, heard);
    CHECK(from > m(85));
}

TEST(a_lord_with_no_order_keeps_within_his_call_of_his_foot_and_a_posted_one_keeps_his_post) {
    // Twelve foot 100 m before their lord, nobody else on the field. With no order he walks up to within 45 m of their
    // middle, where his Rally (60 m) covers them; sent to stand where he is (a march that ends: posted) he stays.
    const auto run = [](bool posted, Fixed& moved, Fixed& left) {
        World w(WorldConfig{});
        const EntityId lord = w.spawnUnit(0, {}, kEast, unitStats(UnitType::Hero));
        for (int i = 0; i < 12; ++i) w.spawnUnit(0, {m(100), m(i * 2 - 11), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
        if (posted) w.step(std::vector<Command>{{0, lord, Command::Type::Move, {m(1), m(0), m(0)}}});
        for (int i = 0; i < 60 * kTicksPerSecond; ++i) w.step({});
        moved = w.findUnit(lord)->pos.flat().length();
        left = (Vec3{m(100), m(0), m(0)} - w.findUnit(lord)->pos).flat().length();
    };
    Fixed moved, left;
    run(false, moved, left);
    std::printf("  no order: the lord walked %.0f m, %.0f m from his foot's middle\n", moved.toDouble(), left.toDouble());
    CHECK(left <= World::kLordKeep + m(6));
    CHECK(left >= World::kLordKeep - m(2));
    run(true, moved, left);
    std::printf("  posted: the lord walked %.0f m\n", moved.toDouble());
    CHECK(moved < m(3));
}

TEST(an_engine_with_no_order_comes_up_into_its_throw_behind_its_own_line) {
    // A catapult 110 m from a foe, its own foot 60 m from him. With no order it comes up toward the reach at which it
    // throws of itself (72 m), staying 10 m behind its foot; with no foot of its side before it, it stays where it is.
    // (An engine mustered in the rear rank with no order sat out the battle beyond its throw: two catapults, one kill.)
    const auto run = [](bool foot, Fixed& toFoe) {
        World w(WorldConfig{});
        const EntityId engine = w.spawnUnit(0, {}, kEast, unitStats(UnitType::Catapult));
        if (foot)
            for (int i = 0; i < 6; ++i) w.spawnUnit(0, {m(50), m(i * 2 - 5), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
        for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(110), m(i * 2 - 5), m(0)}, -kEast, dummy());
        Fixed least = m(1000);
        for (int i = 0; i < 90 * kTicksPerSecond; ++i) {
            w.step({});
            least = min(least, (Vec3{m(110), m(0), m(0)} - w.findUnit(engine)->pos).flat().length());
        }
        toFoe = least;
    };
    Fixed with, without;
    run(true, with);
    run(false, without);
    std::printf("  engine with no order: nearest the foe %.0f m behind its foot, %.0f m with no foot before it\n", with.toDouble(), without.toDouble());
    CHECK(with < m(74));
    CHECK(with >= m(69));  // (its foot 60 m from him, and 10 m before it)
    CHECK(without > m(109));
}

TEST(a_posted_man_back_at_his_post_turns_to_his_orders_front) {
    // Posted where his march ended, facing the way he came; turned away by a fight that is over (here by hand), with
    // nothing to fight he turns back to that front. (He stood turned for good: a line that had helped once faced every way.)
    World w(WorldConfig{});
    const EntityId man = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    w.step(std::vector<Command>{{0, man, Command::Type::Move, {m(6), m(0), m(0)}}});
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) w.step({});
    CHECK(w.findUnit(man)->posted);
    const Vec3 front = w.findUnit(man)->postFacing;
    CHECK(front.dot(kEast) > Fixed::fromRatio(9, 10));
    const_cast<Unit&>(*w.findUnit(man)).facing = Vec3{Fixed::zero(), Fixed::one(), Fixed::zero()};
    for (int i = 0; i < 3 * kTicksPerSecond; ++i) w.step({});
    std::printf("  turned north by hand: after 3 s his facing is %.2f along his front\n", w.findUnit(man)->facing.dot(front).toDouble());
    CHECK(w.findUnit(man)->facing.dot(front) > Fixed::fromRatio(99, 100));
}

TEST(an_answer_by_command_keeps_the_post) {
    World w(WorldConfig{});
    const EntityId caller = w.spawnUnit(0, {m(50), m(0), m(0)}, kEast, dummy());
    const EntityId man = w.spawnUnit(0, {m(0), m(6), m(0)}, kEast, unitStats(UnitType::HeavyInfantry));
    w.step(std::vector<Command>{{0, man, Command::Type::Move, {m(0), m(0), m(0)}}});
    for (int i = 0; i < 6 * kTicksPerSecond; ++i) w.step({});
    CHECK(w.findUnit(man)->posted);
    CHECK(w.postedReserve(*w.findUnit(man)));
    Command c{0, man, Command::Type::Answer, {}};
    c.targetUnit = caller;
    w.step(std::vector<Command>{c});
    CHECK(w.findUnit(man)->helping == caller);
    CHECK(w.findUnit(man)->posted);
    Fixed out;
    for (int i = 0; i < 60 * kTicksPerSecond; ++i) {
        w.step({});
        out = max(out, w.findUnit(man)->pos.flat().length());
    }
    CHECK(out > m(40));                                    // he went
    CHECK(w.findUnit(man)->pos.flat().length() < m(3));    // and with nothing to fight there came back
}

TEST(a_rider_goes_in_with_his_blade_and_keeps_his_bottle) {
    // Light horse with the fire option carry one bottle of oil, for an engine or for timber. Ordered at a bowman he rides him
    // down: he does not halt at a bowshot to throw it. And with no order he goes for a foe in his reach of sight as other horse do.
    for (int ordered = 0; ordered < 2; ++ordered) {
        World w(WorldConfig{});
        const EntityId rider = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::LightCavalry, true));
        UnitStats mark = unitStats(UnitType::Archers);
        mark.ranged.autoRange = Fixed::zero();  // (he does not shoot back: the test is the rider's)
        const EntityId bowman = w.spawnUnit(1, {m(ordered ? 45 : 28), m(0), m(0)}, kWest, mark);
        Command c;
        c.player = 0, c.unit = rider, c.type = Command::Type::AttackUnit, c.targetUnit = bowman;
        bool struck = false, thrown = false;
        for (int i = 0; i < 10 * kTicksPerSecond && !struck; ++i) {
            w.step(i == 0 && ordered ? std::span(&c, 1) : std::span<const Command>{});
            thrown = thrown || !w.projectiles().empty();
            for (const ImpactEvent& e : w.impacts()) struck = struck || (e.hitUnit == bowman && e.projectile == kNoEntity);
        }
        CHECK(struck);
        CHECK(!thrown);
        CHECK(w.findUnit(rider)->ammo == 1);
    }
    CHECK(!missileTroop(unitStats(UnitType::LightCavalry)) && !missileTroop(unitStats(UnitType::LightCavalry, true)));
    CHECK(missileTroop(unitStats(UnitType::Archers)) && missileTroop(unitStats(UnitType::DwarfGrenadier)));
}

TEST(a_light_rider_has_one_bottle_ever) {
    // One Molotov for the whole battle (a rider of a squad with the fire option; a plain rider has none). Ordered to throw it
    // at a place he throws it, once; then he is a swordsman: no second bottle from a new order, no standing at the mark, no
    // wait to make another ready, and he rides down the man he is sent at.
    CHECK(unitStats(UnitType::LightCavalry, true).ranged.ammo == 1 && unitStats(UnitType::LightCavalry).ranged.ammo == 0);
    World w(WorldConfig{});
    const EntityId rider = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::LightCavalry, true));
    CHECK(w.findUnit(rider)->ammo == 1);
    Command at;
    at.player = 0, at.unit = rider, at.type = Command::Type::AttackGround, at.target = {m(12), m(0), m(0)};
    int bottles = 0;
    const auto run = [&](int seconds, const Command* first) {
        for (int i = 0; i < seconds * kTicksPerSecond; ++i) {
            w.step(i == 0 && first ? std::span(first, 1) : std::span<const Command>{});
            for (const Projectile& p : w.projectiles()) bottles += p.kind == ProjectileKind::Molotov && p.ageTicks == 1 && p.shooter == rider;
        }
    };
    run(4, &at);
    CHECK(bottles == 1);
    const Unit* u = w.findUnit(rider);
    CHECK(u->ammo == 0);
    CHECK(!World::armed(*u));
    CHECK(u->reloadRemaining == 0);  // (nothing to make ready)
    CHECK(!u->hasAttackTarget);      // (the order is over: he does not stand at the mark)
    // Ordered to throw again, and again by a new order after a march: nothing, and the order is not kept.
    run(8, &at);
    Command go;
    go.player = 0, go.unit = rider, go.type = Command::Type::Move, go.target = {m(4), m(6), m(0)};
    run(3, &go);
    run(8, &at);
    CHECK(bottles == 1);
    CHECK(w.findUnit(rider)->ammo == 0);
    CHECK(!w.findUnit(rider)->hasAttackTarget);
    // What he carried into the battle is what he has: a load restored as it was (a save, a battle begun again) is still
    // spent, and no count restores more than the one.
    w.restoreLoad(rider, -1, -1);
    CHECK(w.findUnit(rider)->ammo == 0);
    // A swordsman now: sent at a man 30 m off he strikes him with the blade within 8 s.
    UnitStats mark = unitStats(UnitType::Archers);
    mark.ranged.autoRange = Fixed::zero();
    const EntityId bowman = w.spawnUnit(1, {m(34), m(6), m(0)}, kWest, mark);
    Command hunt;
    hunt.player = 0, hunt.unit = rider, hunt.type = Command::Type::AttackUnit, hunt.targetUnit = bowman;
    bool struck = false;
    for (int i = 0; i < 8 * kTicksPerSecond && !struck; ++i) {
        w.step(i == 0 ? std::span(&hunt, 1) : std::span<const Command>{});
        for (const ImpactEvent& e : w.impacts()) struck = struck || (e.hitUnit == bowman && e.projectile == kNoEntity);
    }
    CHECK(struck);
    CHECK(bottles == 1);
    // (A resupply, where the campaign's store rules give one, fills the load to its one bottle and no more.)
    w.restoreLoad(rider, 0, 99);
    CHECK(w.findUnit(rider)->ammo == 1);
}
TEST(foot_braced_for_horse_is_not_cowed_by_its_weight) {
    // Six heavy foot stand formed with six knights standing 9 m off (holding: nobody strikes): their nerve holds. In loose
    // order the same six are shaken by the horses' weight in the census of numbers.
    const auto nerve = [](FormationKind form) {
        World w(WorldConfig{});
        std::vector<EntityId> foot;
        std::vector<Command> c;
        const auto holds = [&](PlayerId p, EntityId id) {
            Command h;
            h.player = p, h.unit = id, h.type = Command::Type::SetStance, h.hold = true;
            c.push_back(h);
        };
        for (int i = 0; i < 6; ++i) {
            foot.push_back(w.spawnUnit(0, {-Fixed::fromRatio(18 * (i / 3), 10), Fixed::fromRatio(18 * (i % 3), 10), m(0)}, kEast, unitStats(UnitType::HeavyInfantry)));
            w.setSquad(foot.back(), 1, form);
            holds(0, foot.back());
        }
        for (int i = 0; i < 6; ++i) holds(1, w.spawnUnit(1, {m(9), Fixed::fromRatio(26 * (i % 3), 10), m(0)}, kWest, unitStats(UnitType::HeavyCavalry)));
        w.step(c);
        for (int i = 0; i < 4 * kTicksPerSecond; ++i) w.step({});
        int32_t least = kMoraleFull;
        for (EntityId id : foot) least = std::min(least, w.findUnit(id)->morale);
        return least;
    };
    const int32_t closed = nerve(FormationKind::DoubleLine), loose = nerve(FormationKind::Loose);
    std::printf("  nerve of 6 heavy foot with 6 horse 9 m off, after 4 s: closed %d, loose %d\n", closed, loose);
    CHECK(closed == kMoraleFull);
    CHECK(loose < kMoraleFull - 200);
}

TEST(a_charge_into_closed_ranks_reads_the_lines_front_not_one_mans) {
    // Six heavy foot stand in two ranks facing east; the middle man of the front rank has turned to look behind him. A knight
    // charges him from the east: it is the line's front he meets (Braced, charge told as front), not a man's back.
    World w(WorldConfig{});
    std::vector<EntityId> foot;
    for (int i = 0; i < 6; ++i) {
        const bool turned = i == 1;
        foot.push_back(w.spawnUnit(1, {-Fixed::fromRatio(18 * (i / 3), 10), Fixed::fromRatio(18 * (i % 3 - 1), 10), m(0)}, turned ? kWest : kEast, unitStats(UnitType::HeavyInfantry)));
        w.setSquad(foot.back(), 1, FormationKind::DoubleLine);
    }
    UnitStats still = unitStats(UnitType::HeavyInfantry);
    (void)still;
    const EntityId knight = w.spawnUnit(0, {m(30), m(0), m(0)}, kWest, unitStats(UnitType::HeavyCavalry));
    Command c;
    c.player = 0, c.unit = knight, c.type = Command::Type::AttackUnit, c.targetUnit = foot[1];
    int front = 0, aside = 0;
    bool braced = false;
    for (int i = 0; i < 8 * kTicksPerSecond && front + aside == 0; ++i) {
        // (He keeps his back turned until the charge lands: the test is where it is read to land.)
        const_cast<Unit*>(w.findUnit(foot[1]))->facing = kWest;
        w.step(i == 0 ? std::span(&c, 1) : std::span<const Command>{});
        for (const TacticEvent& e : w.tactics()) {
            if (e.kind == TacticEvent::Kind::Charge) (e.detail == 0 ? front : aside) += 1;
            braced = braced || e.kind == TacticEvent::Kind::Braced;
        }
    }
    CHECK(front == 1 && aside == 0);
    CHECK(braced);
    CHECK(!w.findUnit(foot[1])->routed);
}
