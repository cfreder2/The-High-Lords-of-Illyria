// The March (game/src/march.cpp, docs/GAME_DESIGN.md §4.5.3): one army through five skirmishes. What carries from a
// battle to the next (the living, their wounds half mended, their kills and rank), what does not (a squad wiped out),
// the purse and what it can and cannot buy, the save, and the roster seated in a real Battle by the one setup code.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "illyria/game/arena.h"
#include "illyria/game/darkness.h"
#include "illyria/game/march.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::game;
using illyria::sim::Conquest;
using illyria::sim::UnitType;

namespace {

March fresh() { return March::begin({{UnitType::HeavyInfantry, 2}, {UnitType::Archers, 1}, {UnitType::LightCavalry, 1}, {UnitType::DwarfGrenadier, 1}}, false); }

// What a battle would hand back if nobody had been touched.
std::vector<CarriedSquad> untouched(const March& m) { return m.setup().roster; }

const March::Squad* find(const March& m, const std::string& name) {
    for (const March::Squad& s : m.squads)
        if (s.name == name) return &s;
    return nullptr;
}

}  // namespace

TEST(march_begins_with_the_army_bought_a_lord_and_the_magi) {
    const March m = fresh();
    CHECK(m.squads.size() == 7 && m.stage == 0 && m.purse == 0 && !m.over());
    CHECK(m.budget == 2 * Conquest::price(UnitType::HeavyInfantry) + Conquest::price(UnitType::Archers) + Conquest::price(UnitType::LightCavalry) + Conquest::price(UnitType::DwarfGrenadier));
    CHECK(find(m, "Heavy Infantry 1") && find(m, "Heavy Infantry 2") && find(m, "Archers") && find(m, "The Lord") && find(m, "Magus of the Tower"));
    CHECK(find(m, "The Lord")->men.size() == 1 && find(m, "Archers")->men.size() == static_cast<size_t>(Conquest::squadSize(UnitType::Archers)));
    // One road from the western shore to the castle: two towns, the field and the Ford between, a third town, the castle; every
    // town is one on the map, the road runs east, and the foe is the Darkness all the way.
    CHECK(March::kBattles == 6 && m.setup().dark && m.setup().town == "Brackenford");
    const illyria::sim::Continent land(Battle::kRegionSeed);
    double x = 0;
    int towns = 0;
    for (int k = 0; k < March::kBattles; ++k) {
        const March::Stage& st = March::stageInfo(k);
        const auto* town = townNamed(land, st.town);
        CHECK(st.road() == (st.scenario == Scenario::Field || st.scenario == Scenario::Ford) && (st.road() || (town && town->walled)));
        const double at = (town ? town->pos.x : st.scenario == Scenario::Field ? land.field().x : land.fairGround().centre.x).toDouble();
        CHECK(at > x);
        x = at, towns += town != nullptr;
    }
    CHECK(towns == 4 && March::stageInfo(1).defend && March::stageInfo(5).scenario == Scenario::Capital && capitalTown(land).name == March::stageInfo(5).town);
    CHECK(m.setup().foePurse == March::kHost * March::stageInfo(0).foePct / 100 && m.setup().roster.size() == m.squads.size() && m.setup().siegeSeconds == 8 * 60);
    for (int k = 0; k < March::kBattles; ++k) {
        const March::Stage& st = March::stageInfo(k);
        const bool storm = (st.scenario == Scenario::Siege || st.scenario == Scenario::Capital) && !st.defend;
        CHECK(st.foePct >= 20 && st.foePct <= 200);
        CHECK(storm ? st.siegeSeconds >= 5 * 60 : st.siegeSeconds == 0);  // a storm has its time; nothing else has
    }
    CHECK(March::stageInfo(5).siegeSeconds > March::stageInfo(0).siegeSeconds);  // (a capital has two walls)
}

TEST(march_survivors_carry_their_wounds_half_mended_their_kills_and_rank_and_a_wiped_squad_is_gone) {
    March m = fresh();
    std::vector<CarriedSquad> after = untouched(m);
    // Heavy Infantry 1: three men left; the first at a fifth of his health with six kills and a rank; the others whole.
    after[0].men = {{200, 1, 6, 0}, {1000, 0, 0, 2}, {1000, 0, 1, 5}};
    after[2].men.clear();  // the Archers: to a man
    m.settle(1, after);
    CHECK(m.stage == 1 && !m.lost && m.squads.size() == 6);
    CHECK(!find(m, "Archers") && m.gone.size() == 1 && m.gone[0] == "Archers (Brackenford)");
    const March::Squad* h = find(m, "Heavy Infantry 1");
    CHECK(h && h->men.size() == 3 && h->full == Conquest::squadSize(UnitType::HeavyInfantry) && h->battles == 1 && h->kills == 7);
    CHECK(h->men[0].hp == 600 && h->men[0].rank == 1 && h->men[0].kills == 6 && h->men[0].battles == 1);  // 200, and half of the 800 missing
    CHECK(h->men[1].hp == 1000 && h->men[2].kills == 1);
    CHECK(m.last.lost == Conquest::squadSize(UnitType::HeavyInfantry) - 3 + Conquest::squadSize(UnitType::Archers));
    CHECK(m.last.survivors == m.men() && m.last.promoted == 1 && m.last.gone.size() == 1 && m.last.gone[0] == "Archers");
    CHECK(m.last.promotions.size() == 1 && m.last.promotions[0] == "Heavy Infantry 1: 1 promoted");
    // The purse: a share of what the army cost, never enough to buy it again.
    CHECK(m.purse == m.budget * March::kPursePct / 100 && m.purse * 4 < m.budget);
    // The next battle's roster is what is left, as it stands.
    const SkirmishSetup s = m.setup();
    CHECK(s.roster.size() == 6 && s.roster[0].name == "Heavy Infantry 1" && s.roster[0].men.size() == 3 && s.roster[0].men[0].hp == 600 && s.roster[0].men[0].kills == 6);
    CHECK(s.roster[0].full == Conquest::squadSize(UnitType::HeavyInfantry));
}

TEST(march_a_lost_battle_ends_it_and_six_won_finish_it) {
    March m = fresh();
    m.settle(1, untouched(m));
    const int purse = m.purse;
    m.settle(2, untouched(m));
    CHECK(m.lost && m.over() && !m.won() && m.stage == 1 && m.purse == purse);
    CHECK(!fresh().retry());
    m.settle(1, untouched(m));  // (nothing is fought after the end)
    CHECK(m.lost && m.stage == 1);
    CHECK(m.reinforceCost(0) == 0 && m.reinforce(0) == 0);

    March w = fresh();
    for (int k = 0; k < March::kBattles; ++k) {
        CHECK(!w.over());
        w.settle(1, untouched(w));
    }
    CHECK(w.won() && w.over() && w.stage == March::kBattles && w.squads.size() == 7);
    CHECK(w.purse == 5 * (w.budget * March::kPursePct / 100));  // (no purse after the last: there is nothing left to buy for)
    // Won with nobody left standing is no win.
    March e = fresh();
    std::vector<CarriedSquad> none = untouched(e);
    for (CarriedSquad& c : none) c.men.clear();
    e.settle(1, none);
    CHECK(e.lost && e.last.gone.size() == 7 && e.gone.empty());
    // ... and it is fought again by the army that came to it, every man of it.
    CHECK(e.retry() && !e.over() && e.stage == 0 && e.squads.size() == 7 && e.men() == fresh().men() && !e.retry());
}

TEST(march_the_purse_fills_gaps_a_man_at_a_time_and_never_the_irreplaceable) {
    March m = fresh();
    std::vector<CarriedSquad> after = untouched(m);
    const int full = Conquest::squadSize(UnitType::HeavyInfantry), price = Conquest::price(UnitType::HeavyInfantry);
    after[0].men.resize(static_cast<size_t>(full - 4));  // four gone from Heavy Infantry 1
    after[4].men.resize(2);                              // the dwarves cut to two
    after[6].men.resize(1);                              // one magus left
    m.settle(1, after);
    CHECK(March::irreplaceable(UnitType::Hero) && March::irreplaceable(UnitType::Wizards) && March::irreplaceable(UnitType::DwarfGrenadier) && March::irreplaceable(UnitType::Giants));
    CHECK(!March::irreplaceable(UnitType::HeavyInfantry) && !March::irreplaceable(UnitType::LightCavalry));
    CHECK(m.reinforceCost(4) == 0 && m.reinforceCost(6) == 0 && m.reinforceCost(5) == 0 && m.reinforce(4) == 0 && m.reinforce(6) == 0);
    CHECK(m.reinforceCost(1) == 0);  // (a full squad)
    CHECK(m.reinforceCost(0) == (price * 4 + full - 1) / full);
    // A purse too small for all four buys what it can.
    m.purse = (price * 2 + full - 1) / full;  // what two men cost
    const int joined = m.reinforce(0);
    CHECK(joined == 2 && m.purse == 0 && m.squads[0].men.size() == static_cast<size_t>(full - 2));
    CHECK(m.squads[0].men.back().rank == 0 && m.squads[0].men.back().kills == 0 && m.squads[0].men.back().hp == 1000);  // recruits
    m.purse = 0;
    CHECK(m.reinforce(0) == 0);
    m.purse = 1000;
    const int cost = m.reinforceCost(0);
    CHECK(m.reinforce(0) == 2 && m.purse == 1000 - cost && m.reinforceCost(0) == 0 && m.squads[0].men.size() == static_cast<size_t>(full));
}

TEST(march_saves_to_one_line_and_loads_the_same) {
    March m = fresh();
    std::vector<CarriedSquad> after = untouched(m);
    after[0].men = {{200, 1, 6, 0}, {1000, 0, 0, 4}};
    after[3].men.clear();
    m.settle(1, after);
    m.reinforce(0);
    const std::string text = m.save();
    CHECK(text.find('"') == std::string::npos && text.find('\n') == std::string::npos && text.find('\\') == std::string::npos);
    March back;
    CHECK(March::load(text, back));
    CHECK(back.save() == text);
    // A rider who has lost his mount is on foot in every battle after, saved or not.
    for (March::Squad& q : m.squads)
        if (illyria::sim::unitStats(q.type).mountHp > 0) {
            q.men[0].afoot = true;
            CHECK(March::load(m.save(), back) && back.save() == m.save());
            for (size_t i = 0; i < m.squads.size(); ++i)
                if (&m.squads[i] == &q) CHECK(back.squads[i].men[0].afoot && back.squads[i].men[0].hp == q.men[0].hp);
            q.men[0].afoot = false;
            CHECK(March::load(text, back));
            break;
        }
    CHECK(back.stage == m.stage && back.purse == m.purse && back.budget == m.budget && back.squads.size() == m.squads.size() && back.gone == m.gone);
    CHECK(back.squads[0].men[0].hp == 600 && back.squads[0].men[0].kills == 6 && back.squads[0].kills == m.squads[0].kills && back.squads[0].battles == 1);
    CHECK(back.setup().roster[0].men.size() == m.setup().roster[0].men.size());
    // A lost march loads as lost; rubbish does not load, and leaves what was there.
    m.settle(2, untouched(m));
    March ended;
    CHECK(March::load(m.save(), ended) && ended.lost && ended.over());
    for (const char* bad : {"", "march2;300;0;0;0;0", "march1;300;0;9;0;0;S|A|1|12|0|0|1000.0.0.0", "march1;300;0;0;0;0;S|A|1|2|0|0|1000.0.0.0,1000.0.0.0,1000.0.0.0",
                            "march1;300;0;0;0;0;S|A\"b|1|12|0|0|1000.0.0.0", "march1;300;0;0;0;0;S|A|999|12|0|0|1000.0.0.0", "march1;300;0;0;0;0;S|A|1|12|0|0|0.0.0.0", "march1;300;0;0;0;0"})
        CHECK(!March::load(bad, back));
    CHECK(back.save() == text);
    // The older march was five battles: one won is won, one under way goes on from as many battles fought.
    const auto older = [](std::string t, int stage) { return "march2" + t.substr(6, t.find(';', t.find(';', 7) + 1) - 5) + std::to_string(stage) + t.substr(t.find(';', t.find(';', t.find(';', 7) + 1) + 1)); };
    March was;
    CHECK(March::load(older(fresh().save(), 5), was) && was.won());
    CHECK(March::load(older(fresh().save(), 3), was) && was.stage == 3);
}

TEST(march_recruits_and_stores_are_had_in_the_three_freed_towns_and_nowhere_else) {
    March m = fresh();
    m.purse = 1000;
    m.squads[0].men.resize(4);
    std::string towns;
    for (m.stage = 0; m.stage < March::kBattles; ++m.stage) {
        const bool sold = m.reinforceCost(0) > 0;
        CHECK(sold == m.supplied());
        if (sold) towns += std::string(March::stageInfo(m.stage - 1).town) + " ";
        else CHECK(m.reinforce(0) == 0 && m.purse == 1000 && m.squads[0].men.size() == 4);
    }
    CHECK(towns == "Brackenford Ashcombe Briarwick ");
}

// The end of the walk (battle_finale.cpp): the castle falls silent, the twins meet, the frost demon rises out of them, and only
// its fall wins. An army wiped out by it has lost.
TEST(march_the_last_castle_is_won_by_the_frost_demons_fall_and_not_before) {
    for (const bool wins : {true, false}) {
        March m = fresh();
        m.stage = 5;
        Battle b(42, m.scenario(), m.setup());
        CHECK(!b.finaleBegun() && !b.frostDemon());
        b.testFinale();
        b.advance(0.1);
        CHECK(b.finaleBegun() && b.outcome() == 0 && b.children().size() == 2 && !b.twinsFreed());
        for (int k = 0; k < 95 && !b.frostDemon(); ++k) b.advance(0.1);
        CHECK(b.frostDemon() != 0 && b.outcome() == 0 && b.frostDemonPct() == 100 && b.children().empty());
        if (!b.frostDemon()) continue;
        for (int k = 0; k < 5; ++k) b.advance(0.1);
        CHECK(!b.world().units()[b.frostDemon() - 1].airborne);  // (it is not thrown by its own rising)
        const_cast<illyria::sim::World&>(b.world()).forsake(wins ? Battle::kEnemy : Battle::kPlayer);
        for (int k = 0; k < 5; ++k) b.advance(0.1);
        CHECK(b.twinsFreed() == wins);
        for (int k = 0; k < 100 && !b.over(); ++k) b.advance(0.1);
        CHECK(b.outcome() == (wins ? 1 : 2));
        if (wins) CHECK(b.children().size() == 2 && b.siegeResult() == "The twins are free.");
    }
}

TEST(march_roster_is_seated_in_a_battle_by_the_skirmish_setup_and_read_back) {
    March m = fresh();
    std::vector<CarriedSquad> after = untouched(m);
    after[0].men = {{400, 2, 6, 0}, {1000, 0, 0, 2}, {1000, 1, 2, 5}};
    after[2].men.clear();
    m.settle(1, after);  // (the men stand at 700, 1000, 1000 after the road)
    for (int stage : {2, 1, 5}) {  // open field, the town held (the keepers' stations), the capital stormed (two camps)
        m.stage = stage;
        const SkirmishSetup setup = m.setup();
        const Battle b(42, m.scenario(), setup);
        CHECK(b.defending() == March::stageInfo(stage).defend);
        // Every squad of the roster, by name, once; no second lord; the squad wiped out is not there.
        std::vector<CarriedSquad> now = b.carried();
        CHECK(now.size() == m.squads.size());
        int lords = 0, mine = 0;
        for (const illyria::sim::Unit& u : b.world().units()) {
            if (u.owner != Battle::kPlayer) continue;
            ++mine;
            lords += u.stats.type == static_cast<uint8_t>(UnitType::Hero);
        }
        CHECK(lords == 1 && mine == m.men());
        // The order may differ (ranks by kind, the keepers by station): match by name.
        for (const March::Squad& q : m.squads) {
            const auto it = std::find_if(now.begin(), now.end(), [&](const CarriedSquad& c) { return c.name == q.name; });
            CHECK(it != now.end());
            if (it == now.end()) continue;
            CHECK(it->men.size() == q.men.size() && it->full == q.full && it->type == q.type);
            for (size_t i = 0; i < q.men.size() && i < it->men.size(); ++i) {
                CHECK(it->men[i].slot == static_cast<int>(i) && it->men[i].rank == q.men[i].rank && it->men[i].kills == q.men[i].kills);
                CHECK(std::abs(it->men[i].hp - q.men[i].hp) <= 20);  // (whole hit points: within a point or two in a thousand)
            }
        }
        // The card counts the men against the squad's full strength; the result against what it brought.
        for (const Squad& q : b.squads())
            if (q.name == "Heavy Infantry 1" && q.owner == Battle::kPlayer) {  // (the other host may have a squad of the name)
                CHECK(b.aliveCount(q) == 3 && b.totalCount(q) == Conquest::squadSize(UnitType::HeavyInfantry) && b.standing(q).kills == 8);
            }
        const Battle::Result r = b.result();
        CHECK(r.lost == 0 && r.promoted == 0);
        // The result's Killed column is this battle's: the eight they brought are not counted again.
        for (const Battle::Result::Row& row : r.rows)
            if (row.name == "Heavy Infantry 1") CHECK(row.kills == 0);
        // The other side raised what the stage says, not the player's purse.
        int foes = 0;
        for (const illyria::sim::Unit& u : b.world().units()) foes += u.owner == Battle::kEnemy;
        CHECK(foes > 0 && b.darkFoe() && illyria::game::darkSide() == Battle::kEnemy);
        // The Darkness's: the men it took, who fear nothing, and the dead; beasts with them, as corrupted; no horse, no magi, no lord.
        for (const illyria::sim::Unit& u : b.world().units()) {
            const auto t = static_cast<UnitType>(u.stats.type);
            if (u.owner == Battle::kEnemy) CHECK(t == UnitType::Undead || t == UnitType::Catapult || (illyria::game::darkMan(u) && u.stats.moraleShockPct == 0));
            else CHECK(!illyria::game::darkMan(u));
        }
        CHECK(b.siegeSecondsLeft() == (stage == 5 ? March::stageInfo(5).siegeSeconds : -1) && !b.siegeTimedOut());
    }
}

TEST(march_a_siege_the_player_lays_is_lost_when_its_time_runs_out) {
    SkirmishSetup setup;
    setup.budget = 100;
    setup.siegeSeconds = 20;
    Battle b(42, Scenario::Siege, setup);
    CHECK(b.siegeSecondsLeft() == 20 && b.outcome() == 0);
    CHECK(b.siegeLine().find("0:20 left") != std::string::npos);
    for (int k = 0; k < 190; ++k) b.advance(0.1);
    CHECK(b.outcome() == 0 && b.siegeSecondsLeft() > 0 && b.siegeSecondsLeft() <= 2);
    for (int k = 0; k < 40 && !b.over(); ++k) b.advance(0.1);
    CHECK(b.siegeTimedOut() && b.outcome() == 2 && b.over() && b.siegeResult() == "The siege ran out of time.");
    // The keeper of a wall has no such clock, nor has a plain skirmish's besieger.
    setup.defend = true;
    CHECK(Battle(42, Scenario::Siege, setup).siegeSecondsLeft() == -1);
    setup.defend = false;
    setup.siegeSeconds = 0;
    const Battle plain(42, Scenario::Siege, setup);
    CHECK(plain.siegeSecondsLeft() == -1 && plain.siegeLine().find("left") == std::string::npos);
}

TEST(march_settles_by_the_squads_names_whatever_order_the_battle_tells_them_in) {
    March m = fresh();
    std::vector<CarriedSquad> after = untouched(m);
    after[0].men.resize(5);
    std::reverse(after.begin(), after.end());
    after.erase(after.begin());  // (the magi are not told of: gone)
    m.settle(1, after);
    CHECK(m.squads.size() == 6 && m.squads[0].name == "Heavy Infantry 1" && m.squads[0].men.size() == 5 && m.squads[5].name == "The Lord");
    CHECK(m.gone.size() == 1 && m.gone[0] == "Magus of the Tower (Brackenford)");
}

TEST(march_stores_stay_spent_between_battles_and_the_camp_makes_them_up_for_gold) {
    // One dwarf of the pair comes out of a battle with two of his three satchels and one of his three bottles; the wizard
    // with one fireball.
    March m = fresh();
    std::vector<CarriedSquad> after = untouched(m);
    for (CarriedSquad& c : after) {
        if (c.type == UnitType::DwarfGrenadier) c.men[0].satchels = 2, c.men[0].ammo = 1;
        if (c.type == UnitType::Wizards) c.men[0].ammo = 1;
    }
    m.settle(1, after);
    const size_t dwarf = static_cast<size_t>(find(m, "Dwarven Grenadiers") - m.squads.data());
    CHECK(m.squads[dwarf].men[0].satchels == 2 && m.squads[dwarf].men[0].ammo == 1);
    int carried = 0, full = 0;
    m.load(dwarf, carried, full);
    CHECK(carried == 9 && full == 12);  // (his fellow's three and three untouched)
    // The next battle's roster says so, and the battle seats him so; a line of text keeps it.
    for (const CarriedSquad& c : m.setup().roster)
        if (c.type == UnitType::DwarfGrenadier) CHECK(c.men[0].satchels == 2 && c.men[0].ammo == 1);
    Battle b(3, m.scenario(), m.setup());
    int seen = 0;
    for (const illyria::sim::Unit& u : b.world().units()) {
        if (u.owner != Battle::kPlayer) continue;
        if (static_cast<UnitType>(u.stats.type) == UnitType::DwarfGrenadier) seen += u.satchels == 2 && u.ammo == 1;
        if (static_cast<UnitType>(u.stats.type) == UnitType::Wizards) seen += u.ammo == 1;
    }
    CHECK(seen == 2);  // (the one dwarf who had spent, and the wizard; his fellow has his full load)
    for (const CarriedSquad& c : b.carried())
        if (c.type == UnitType::DwarfGrenadier) CHECK(c.men[0].satchels == 2 && c.men[0].ammo == 1);
    March again;
    CHECK(March::load(m.save(), again) && again.save() == m.save());
    CHECK(find(again, "Dwarven Grenadiers")->men[0].satchels == 2 && find(again, "Dwarven Grenadiers")->men[0].ammo == 1);
    // A line written before loads were kept (four numbers a man) reads as a full load.
    March old;
    CHECK(March::load(fresh().save(), old) && old.squads[0].men[0].satchels == -1);
    // The camp: 3 of the pair's 12 spent is 3/24 of their price, with the men (they cannot be replaced) costing nothing.
    const int cost = m.resupplyCost(dwarf);
    std::printf("  the dwarf's load made up for %d gold of a purse of %d (his price %d)\n", cost, m.purse, Conquest::price(UnitType::DwarfGrenadier));
    CHECK(cost == (Conquest::price(UnitType::DwarfGrenadier) * 3 + 23) / 24 && m.reinforceCost(dwarf) == cost);
    m.purse = 30;
    const int purse = m.purse;
    CHECK(m.reinforce(dwarf) > 0 && m.purse == purse - cost);
    CHECK(m.squads[dwarf].men[0].satchels == -1 && m.squads[dwarf].men[0].ammo == -1 && m.resupplyCost(dwarf) == 0);
    // An empty purse makes up nothing.
    m.purse = 0;
    const size_t wizard = static_cast<size_t>(find(m, "Magus of the Tower") - m.squads.data());
    CHECK(m.resupplyCost(wizard) > 0 && m.reinforce(wizard) == 0 && m.squads[wizard].men[0].ammo == 1);
}

// The owner, 2027-01-01: the army stands close on the Long Walk's road, and stands still until it is told something.
TEST(march_every_battle_opens_with_the_army_close_on_a_worn_road_and_standing_still) {
    for (int k = 0; k < March::kBattles; ++k) {
        March m = March::begin({{UnitType::HeavyInfantry, 3}, {UnitType::Pikemen, 2}, {UnitType::Archers, 3}, {UnitType::LightCavalry, 1}, {UnitType::Catapult, 2}}, false);
        m.stage = k;
        Battle b(7 + static_cast<uint64_t>(k), m.scenario(), m.setup());
        CHECK(b.longWalk() && !b.walk().empty());
        std::vector<V3> at;
        std::vector<illyria::sim::EntityId> ours;
        for (const auto& u : b.world().units())
            if (u.owner == Battle::kPlayer) ours.push_back(u.id), at.push_back(toV3(u.pos));
        if (!March::stageInfo(k).defend) {
            // Each man has another squad's or his own within a few strides, and some of them stand on the road itself.
            int onRoad = 0;
            float lonely = 0;
            for (size_t i = 0; i < at.size(); ++i) {
                float near = 1e9f;
                for (size_t j = 0; j < at.size(); ++j)
                    if (b.world().findUnit(ours[i])->squad != b.world().findUnit(ours[j])->squad) near = std::min(near, (at[i] - at[j]).length());
                lonely = std::max(lonely, near);
                onRoad += b.region().groundAt(toFixed(at[i].x), toFixed(at[i].y)) == illyria::sim::Ground::Road;
            }
            std::printf("  %s: %d of %zu on the road, the farthest man %.0f m from another squad\n", March::stageInfo(k).name, onRoad, at.size(), static_cast<double>(lonely));
            CHECK(onRoad >= 4);
            CHECK(lonely < 45);
        }
        for (int i = 0; i < 60; ++i) b.advance(0.1);
        int strayed = 0;
        for (size_t i = 0; i < at.size(); ++i) {
            const auto* u = b.world().findUnit(ours[i]);
            strayed += u != nullptr && u->alive() && u->waiting && (toV3(u->pos) - at[i]).length() > 7;
        }
        CHECK(strayed == 0);
        // Told to go, he goes.
        b.selectSquad(0);
        const V3 c = b.squadCentre(b.squads()[0], false);
        b.orderMove({c.x + 6, c.y, 0});
        b.advance(0.2);
        CHECK(!b.world().findUnit(b.squads()[0].members.front())->waiting);
    }
}

TEST(march_the_pass_is_held_against_a_host_by_bringing_its_pillars_down) {
    // Battle three: a host more than twice the walk's own comes down an old road lined with pillars. Nothing goes off by
    // itself; the first of a row pushed, the whole row falls east down the road, one on the next, and lights the powder by it.
    March m = March::begin({{UnitType::HeavyInfantry, 4}, {UnitType::Pikemen, 2}, {UnitType::Archers, 4}}, false);
    m.stage = 2;
    Battle b(11, m.scenario(), m.setup());
    CHECK(b.arena() == illyria::game::kPassArena);
    illyria::sim::World& w = b.mutableWorld();
    const auto standing = [&](illyria::sim::PlayerId side) {
        int n = 0;
        for (const auto& u : w.units()) n += u.owner == side && u.alive();
        return n;
    };
    const auto kegs = [&] {
        int n = 0;
        for (const auto& p : w.projectiles()) n += Battle::isKeg(p);
        return n;
    };
    const int host = standing(Battle::kEnemy), ours = standing(Battle::kPlayer), powder = kegs();
    size_t first = 0;
    float west = 1e9f;
    for (size_t i = 0; i < w.traps().size(); ++i)
        if (const auto& t = w.traps()[i]; t.kind == illyria::sim::Trap::Kind::Column && toV3(t.pos).x < west) west = toV3(t.pos).x, first = i;
    const float row = toV3(w.traps()[first].pos).y;
    for (int i = 0; i < 600 && std::none_of(w.units().begin(), w.units().end(), [&](const auto& u) { return u.owner == Battle::kEnemy && u.alive() && toV3(u.pos).x < west + 15; }); ++i) b.advance(0.1);
    const int before = standing(Battle::kEnemy);
    w.springTrap(first, nullptr);
    for (int i = 0; i < 200; ++i) b.advance(0.1);
    int fell = 0, of = 0;
    for (const auto& t : w.traps())
        if (t.kind == illyria::sim::Trap::Kind::Column && std::fabs(toV3(t.pos).y - row) < 1) ++of, fell += t.fallen;
    std::printf("  %d against %d; one row pushed: %d of %d pillars down, %d of %d kegs gone, %d of the host dead in 20 s\n", ours, host, fell, of, powder - kegs(), powder, before - standing(Battle::kEnemy));
    CHECK(host > ours * 2);
    CHECK(fell == of && of == 8);
    CHECK(powder - kegs() >= 6);
    CHECK(before - standing(Battle::kEnemy) >= 15);
}

TEST(march_an_army_that_waits_for_orders_is_not_called_off_the_field) {
    // (The siege of the first town was lost at 1:00 by a player who was still looking about him.)
    March m = March::begin({{UnitType::HeavyInfantry, 4}, {UnitType::Archers, 3}, {UnitType::Catapult, 1}}, false);
    Battle b(5, m.scenario(), m.setup());
    std::string line;
    for (int i = 0; i < 1800 && b.outcome() == 0; ++i) {
        b.advance(0.1);
        if (line.empty()) line = b.endingLine();
    }
    std::printf("  %u s, outcome %d, \"%s\"\n", b.world().tick() / illyria::sim::kTicksPerSecond, b.outcome(), line.c_str());
    CHECK(b.outcome() == 0 && !b.siegeCalledOff());
    CHECK(line.empty());
}

TEST(march_engines_drawn_back_from_a_wall_stay_there_and_two_trains_sent_to_one_place_stand_still) {
    March m = March::begin({{UnitType::HeavyInfantry, 4}, {UnitType::Archers, 3}, {UnitType::Catapult, 2}}, false);
    Battle b(5, m.scenario(), m.setup());
    std::vector<std::vector<illyria::sim::EntityId>> trains;
    for (const auto& s : b.squads())
        if (s.owner == Battle::kPlayer && s.type == UnitType::Catapult) trains.push_back(s.members);
    CHECK(trains.size() == 2);
    if (trains.size() != 2) return;
    std::vector<illyria::sim::EntityId> all = trains[0];
    all.insert(all.end(), trains[1].begin(), trains[1].end());
    const auto at = [&](illyria::sim::EntityId id) { return toV3(b.world().findUnit(id)->pos); };
    const auto run = [&](int tenths) { for (int i = 0; i < tenths; ++i) b.advance(0.1); };
    run(20);
    const int ring = b.capturePoint().stages().front().ring;
    int gate = 0;
    for (size_t i = 0; i < b.worldRegion().gates().size(); ++i)
        if (b.worldRegion().gates()[i].ring == ring) gate = static_cast<int>(i);
    b.select(all);
    b.orderAtGate(gate);
    for (int i = 0; i < 900 && !b.world().gates()[static_cast<size_t>(gate)].broken(); ++i) b.advance(0.1);
    V3 middle;
    for (const auto id : all) middle = middle + at(id) * (1.0f / static_cast<float>(all.size()));
    V3 away = middle - toV3(b.worldRegion().gates()[static_cast<size_t>(gate)].a);
    away.z = 0;
    const V3 back = middle + away * (25 / away.length());
    for (const auto& train : trains) b.select(train), b.orderMove(back);  // (each on the same spot)
    run(350);
    std::vector<V3> was;
    for (const auto id : all) was.push_back(at(id));
    std::vector<float> walked(all.size());
    float drift = 0, most = 0;
    std::vector<V3> last = was;
    for (int i = 0; i < 400; ++i) {
        b.advance(0.1);
        for (size_t k = 0; k < all.size(); ++k) walked[k] += (at(all[k]) - last[k]).length(), last[k] = at(all[k]);
    }
    for (size_t k = 0; k < all.size(); ++k) drift = std::max(drift, (last[k] - was[k]).length()), most = std::max(most, walked[k]);
    std::printf("  in 40 s the worst moved %.1f m, and rolled %.1f m to do it\n", static_cast<double>(drift), static_cast<double>(most));
    CHECK(drift < 3);
    CHECK(most < 4);
}

// The owner, 2027-01-02: "the enemy just sits behind the gate and I just shoot them with arrows", "why don't they just leave the
// keep and attack me?" and, of his bowmen hitting them, "it says no fighting".
TEST(march_a_garrison_shot_at_through_its_broken_gate_comes_out) {
    March m = March::begin({{UnitType::HeavyInfantry, 4}, {UnitType::Archers, 4}, {UnitType::Catapult, 2}}, false);
    Battle b(5, m.scenario(), m.setup());
    std::vector<illyria::sim::EntityId> bows, engines;
    for (const auto& s : b.squads()) {
        if (s.owner != Battle::kPlayer) continue;
        if (s.type == UnitType::Catapult) engines.insert(engines.end(), s.members.begin(), s.members.end());
        if (s.type == UnitType::Archers) bows.insert(bows.end(), s.members.begin(), s.members.end());
    }
    const int ring = b.capturePoint().stages().front().ring;
    size_t gate = 0;
    for (size_t i = 0; i < b.worldRegion().gates().size(); ++i)
        if (b.worldRegion().gates()[i].ring == ring) gate = i;
    const auto& g = b.worldRegion().gates()[gate];
    const V3 mid = (toV3(g.a) + toV3(g.b)) * 0.5f, out = toV3(g.out);
    b.select(engines);
    b.orderAtGate(static_cast<int>(gate));
    for (int i = 0; i < 900 && !b.world().gates()[gate].broken(); ++i) b.advance(0.1);
    CHECK(b.world().gates()[gate].broken());
    b.select(bows);
    b.orderMove(mid + out * 35);
    size_t most = 0;
    for (int i = 0; i < 1500 && b.outcome() == 0; ++i) {
        b.advance(0.1);
        size_t outside = 0;
        for (const auto& u : b.world().units())
            if (u.owner == Battle::kEnemy && u.alive()) {
                const V3 d = toV3(u.pos) - mid;
                outside += d.x * out.x + d.y * out.y > 5;
            }
        most = std::max(most, outside);
    }
    std::printf("  %zu of the garrison came out\n", most);
    CHECK(most >= 8);
}

// The owner, 2027-01-02: "after you take a castle, you can't actually regroup, see what's going on ... you literally just walk out
// and keep going".
TEST(march_a_battle_won_goes_on_until_the_army_walks_up_the_road) {
    March m = March::begin({{UnitType::HeavyInfantry, 6}, {UnitType::Pikemen, 4}, {UnitType::Archers, 4}, {UnitType::Catapult, 2}}, false);
    Battle b(5, m.scenario(), m.setup());
    const auto mine = [&](bool engines) {
        std::vector<illyria::sim::EntityId> out;
        for (const auto& u : b.world().units())
            if (u.owner == Battle::kPlayer && u.alive() && (u.stats.type == static_cast<uint8_t>(UnitType::Catapult)) == engines) out.push_back(u.id);
        return out;
    };
    const int ring = b.capturePoint().stages().front().ring;
    size_t gate = 0;
    for (size_t i = 0; i < b.worldRegion().gates().size(); ++i)
        if (b.worldRegion().gates()[i].ring == ring) gate = i;
    b.select(mine(true));
    b.orderAtGate(static_cast<int>(gate));
    for (int i = 0; i < 900 && !b.world().gates()[gate].broken(); ++i) b.advance(0.1);
    const V3 pole = toV3(b.capturePoint().at());
    for (int i = 0; i < 2400 && !b.stays(); ++i) {
        if (i % 200 == 0) b.select(mine(false)), b.orderMove(pole);
        b.advance(0.1);
    }
    CHECK(b.stays() && b.over() && !b.stopped() && b.outcome() == 1 && !b.marchedOn());
    if (!b.stays()) return;
    // The dark is purged, the clock runs, and for as long as they stay nothing calls them away.
    const uint32_t won = b.world().tick();
    for (int i = 0; i < 600; ++i) b.advance(0.1);
    int foes = 0;
    for (const auto& u : b.world().units()) foes += u.owner == Battle::kEnemy && u.alive();
    CHECK(foes == 0 && b.world().tick() >= won + 1500 && !b.marchedOn() && b.outcome() == 1);
    // Out of the castle and up the road.
    b.select(mine(false));
    b.orderMove(b.walkOn());
    int took = 0;
    for (; took < 3000 && !b.marchedOn(); ++took) b.advance(0.1);
    std::printf("  up the road, %.0f m from the pole, in %d s\n", static_cast<double>((b.walkOn() - pole).length()), took / 10);
    CHECK(b.marchedOn());
}
