// Fliers are out of the game for now (units.h kFliersInPlay): no game a player can start raises one, on either side. The
// one switch is consulted by every roster, muster, buying list, levy, reward, wave and drill; an old save's fliers keep
// their wings. The fliers' own rules are tested where they always were (test_fliers.cpp and the rest), on fliers built
// directly.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>

#include "illyria/game/battle.h"
#include "illyria/game/lab.h"
#include "illyria/game/march.h"
#include "illyria/sim/conquest.h"
#include "illyria/sim/mode_rules.h"
#include "test.h"

extern const char* const kConquestLive;

using namespace illyria;
using sim::Army;
using sim::Conquest;
using sim::UnitType;

namespace {

const sim::Continent& continent() {
    static const sim::Continent c(20261027);
    return c;
}

// Whatever of a Conquest could raise or offer a flier: its armies, those at sea, what its towns train or hold as a levy,
// the heroes for hire's companions. Counts them; `where` says what was looked at.
int conquestFliers(const Conquest& c, const char* where) {
    int n = 0;
    const auto saw = [&](UnitType t, const char* what) {
        if (!sim::winged(t)) return;
        ++n;
        std::printf("  %s: %s (%s)\n", where, sim::unitTypeName(t), what);
    };
    for (const Conquest::Stack& s : c.stacks())
        for (const Army& a : s.armies) saw(a.type, "an army");
    for (const Conquest::Transit& t : c.transits()) saw(t.army.type, "at sea");
    for (const Conquest::CityState& cs : c.cities())
        for (const Conquest::Option& o : cs.options) saw(o.type, "a town's option");
    for (uint8_t s = 0; s < c.sides().size(); ++s)
        if (c.offer(s).companion != UnitType::Count) saw(c.offer(s).companion, "a hero's companion");
    return n;
}

int battleFliers(const game::Battle& b) {
    int n = 0;
    for (const game::Squad& s : b.squads()) n += sim::winged(s.type);
    for (const sim::Unit& u : b.world().units()) n += u.stats.flyAltitude > sim::Fixed::zero();
    return n;
}

int countOf(const Conquest& c, uint8_t side, UnitType t) {
    int n = 0;
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == side)
            for (const Army& a : s.armies) n += a.type == t;
    return n;
}

}  // namespace

TEST(the_one_switch_holds_every_flier_out_and_names_a_ground_stand_in) {
    for (int k = 0; k < sim::kUnitTypeCount; ++k) {
        const UnitType t = static_cast<UnitType>(k);
        // The winged are exactly those with a flight gait; the switch takes them out (and only them, with the legion).
        CHECK(sim::winged(t) == (sim::unitStats(t).flyAltitude > sim::Fixed::zero()));
        CHECK(sim::unitAvailable(t) == (!sim::retired(t) && (sim::kFliersInPlay || !sim::winged(t))));
        CHECK(sim::fielded(t) == (sim::unitAvailable(t) ? t : sim::groundStandIn(t)));
        // A stand-in is on the ground and in the game, and as strong as a ground soldier can be (no ground 9).
        const UnitType g = sim::groundStandIn(t);
        if (!sim::winged(t)) continue;
        std::printf("  %s (strength %d) -> %s (strength %d)\n", sim::unitTypeName(t), sim::warlordsStrength(t), sim::unitTypeName(g), sim::warlordsStrength(g));
        CHECK(sim::unitAvailable(g) && !sim::winged(g));
        CHECK(sim::warlordsStrength(g) == std::min(sim::warlordsStrength(t), 8));
    }
    CHECK(sim::fielded(UnitType::Dwarves) == UnitType::DwarfGrenadier);  // (the retired legion, as the save loads it)
}

TEST(no_skirmish_buying_list_or_computer_purchase_holds_a_flier) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    for (UnitType t : game::skirmishTypes()) CHECK(!sim::winged(t) && sim::unitAvailable(t));
    for (int budget : {60, 150, 300, 600, 1500})
        for (bool engines : {false, true})
            for (sim::FireUse use : {sim::FireUse::None, sim::FireUse::Sortie, sim::FireUse::BurnWorks})
                for (const game::Buy& b : game::buyArmy(budget, engines, engines ? game::kSiegeEngines : game::kFieldEngines, 99, use)) CHECK(!sim::winged(b.type));
    // A page that sends fliers gets the ground squads in their places, at their strength (Battle::playerBuys).
    game::SkirmishSetup setup;
    setup.army = {{UnitType::Griffins, 1}, {UnitType::Pegasi, 1}, {UnitType::HeavyInfantry, 2}};
    const game::Battle b(3, game::Scenario::Field, setup);
    CHECK(battleFliers(b) == 0);
    int minotaurs = 0, unicorns = 0;
    for (const game::Squad& s : b.squads()) minotaurs += s.type == UnitType::Minotaurs, unicorns += s.type == UnitType::Unicorns;
    CHECK(minotaurs >= 1 && unicorns >= 1);
}

TEST(the_classic_musters_have_ground_squads_where_their_fliers_stood) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    // (The title's Oakhaven host had pegasi, griffins and archons, the Red Hand its dragon; the classic siege its griffins.)
    const game::Battle ford(42);
    CHECK(battleFliers(ford) == 0);
    bool lancers = false, wyrm = false;
    for (const game::Squad& s : ford.squads()) {
        lancers = lancers || (s.name == "Silverhorn Unicorns" && s.type == UnitType::Unicorns);
        wyrm = wyrm || s.name == "Ashen Wyrm";
    }
    CHECK(lancers && !wyrm);
    const game::Battle siege(1, game::Scenario::Siege);
    CHECK(battleFliers(siege) == 0);
}

TEST(no_march_army_camp_or_stage_holds_a_flier) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    // What the screen sent, fliers and all, is mustered as fielded; and every stage's foe is bought without them.
    game::March m = game::March::begin({{UnitType::Archons, 1}, {UnitType::Archers, 2}, {UnitType::HeavyInfantry, 2}}, false);
    for (const game::March::Squad& q : m.squads) CHECK(!sim::winged(q.type));
    for (m.stage = 0; m.stage < game::March::kBattles; ++m.stage) {
        const game::Battle b(7, m.scenario(), m.setup());
        std::printf("  stage %d: %zu squads, no fliers: %s\n", m.stage, b.squads().size(), battleFliers(b) == 0 ? "yes" : "NO");
        CHECK(battleFliers(b) == 0);
    }
}

TEST(no_horde_wave_or_match_offer_holds_a_flier) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    for (const sim::Offer& o : sim::squadOffers()) CHECK(!sim::winged(o.type));
    int bosses = 0;
    for (int wave = 1; wave <= 40; ++wave)
        for (int difficulty = 0; difficulty < 3; ++difficulty)
            for (int holders = 1; holders <= 4; ++holders) {
                const sim::WavePlan plan = sim::hordeWave(wave, difficulty, holders, 1234);
                for (const sim::WaveGroup& g : plan.groups) {
                    CHECK(!sim::winged(g.type));
                    bosses += g.boss;
                }
            }
    CHECK(bosses == 8 * 3 * 4);  // (a champion every fifth wave still: a demon)
}

TEST(no_tactics_lab_drill_fields_a_flier_and_the_table_keeps_them_by_name) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    for (const game::lab::Drill& d : game::lab::drills()) {
        const game::lab::Scenario* sc = game::lab::table().find(d.group, d.scenario);
        CHECK(sc != nullptr);
        if (sc) CHECK(game::lab::offered(*sc));
    }
    // The slopes' wings are kept for the runner, asked for by name.
    const game::lab::Scenario* wings = game::lab::table().find("slopes", "3 griffins at 6 light foot, level");
    CHECK(wings != nullptr);
    if (wings) CHECK(!game::lab::offered(*wings));
}

TEST(no_conquest_realm_town_temple_ruin_or_hero_offers_a_flier) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    for (uint64_t seed : {1u, 2u, 3u, 77u}) {
        const Conquest c(continent(), seed);
        CHECK(conquestFliers(c, "the first day") == 0);
    }
    for (int k = 0; k < sim::kUnitTypeCount; ++k)
        if (sim::winged(static_cast<UnitType>(k))) CHECK(Conquest::sources(static_cast<UnitType>(k)) == 0);
    for (uint8_t bit = 1; bit != 0 && bit <= 8; bit = static_cast<uint8_t>(bit << 1)) {
        int32_t n = 0;
        CHECK(!sim::winged(Conquest::templeGuard(bit, n)));
    }
    // The realms that had wings (conquest_rare.cpp): the Aurelian Throne's knights ride unicorns, the Ironhold Dwarves keep
    // minotaurs, the Sylvaran Elves two of unicorns.
    const Conquest c(continent(), 1);
    CHECK(countOf(c, 0, UnitType::Unicorns) == 1);
    CHECK(countOf(c, 2, UnitType::Minotaurs) == 2);
    CHECK(countOf(c, 4, UnitType::Unicorns) == 2);
}

TEST(a_conquest_of_computer_lords_raises_no_flier) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    // Every side the computer's, four days: what the lords train and muster, the heroes they hire, the ruins searched.
    Conquest c(continent(), 5);
    int fliers = 0;
    for (int d = 0; d < 4 && !c.winner(); ++d) {
        for (int t = 0; t < Conquest::kTicksPerDay; ++t) c.step();
        fliers += conquestFliers(c, ("day " + std::to_string(c.day())).c_str());
    }
    std::printf("  day %u: %zu stacks, no fliers: %s\n", c.day(), c.stacks().size(), fliers == 0 ? "yes" : "NO");
    CHECK(fliers == 0);
}

TEST(an_old_save_with_fliers_loads_and_keeps_its_wings_but_offers_none) {
    if (sim::kFliersInPlay) return;  // (fliers back in the game: nothing is held out)
    // The live build's save of 15 November (tests/fixtures): its realms started with pegasi and griffins, and its capitals
    // hold levies of them.
    std::string why;
    std::unique_ptr<Conquest> c = Conquest::load(continent(), kConquestLive, &why);
    CHECK(c != nullptr);
    if (!c) {
        std::printf("  refused: %s\n", why.c_str());
        return;
    }
    int winged = 0, airborne = 0;
    for (const Conquest::Stack& s : c->stacks()) {
        for (const Army& a : s.armies) winged += sim::winged(a.type);
        airborne += Conquest::airborne(s);
    }
    std::printf("  %d armies of fliers kept (%d stacks of wings alone)\n", winged, airborne);
    CHECK(winged > 0);  // kept, and fighting with what they have
    for (const Conquest::CityState& cs : c->cities())
        for (const Conquest::Option& o : cs.options) CHECK(!sim::winged(o.type));  // what is offered is of today's
    // A save of a game with a flier raised in it (as a tool or an old build could) loads with him, and plays on.
    Conquest fresh(continent(), 9);
    size_t home = 0;
    while (home + 1 < fresh.cities().size() && fresh.cities()[home].owner != 0) ++home;
    fresh.raise(0, fresh.cities()[home].cx, fresh.cities()[home].cy, {UnitType::Griffins, UnitType::Dragons});
    std::unique_ptr<Conquest> back = Conquest::load(continent(), fresh.save(), &why);
    CHECK(back != nullptr);
    if (!back) return;
    CHECK(back->checksum() == fresh.checksum());
    int kept = 0;
    for (const Conquest::Stack& s : back->stacks())
        for (const Army& a : s.armies) kept += a.type == UnitType::Griffins || a.type == UnitType::Dragons;
    CHECK(kept == 2);
    for (int t = 0; t < Conquest::kTicksPerDay / 4; ++t) back->step();
    CHECK(back->day() == 0 || back->day() == 1);
}
