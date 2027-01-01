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
    const UnitStats kWhole = unitStats(UnitType::HeavyCavalry);
    std::printf("  heavy horse on braced pikes: man and horse lose %d of %d, morale %d\n", kWhole.maxHp - k.hp + kWhole.mountHp - k.mountHp, kWhole.maxHp + kWhole.mountHp, k.morale);
    // (2027-01-01: the pike finds the man or his horse, and may only score it: test_mounts.cpp counts how often.)
    CHECK(kWhole.maxHp - k.hp + kWhole.mountHp - k.mountHp >= 30);
    CHECK(!k.alive() || k.morale < kMoraleFull);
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