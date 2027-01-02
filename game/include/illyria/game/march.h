#pragma once

// The March, the menu's Long Walk (docs/GAME_DESIGN.md §3.7): six battles along one road against the Darkness, by one army. The army is bought
// once. After each battle the men left alive go on to the next with their wounds half mended, their kills and their
// rank; a squad with no man left is gone for good; a small purse fills gaps in the squads that can be filled. The
// lord, the wizards and the dwarves cannot be replaced. Lose a battle and it is fought again with the army that came to it (retry), or the march is over.
//
// Each battle is an ordinary skirmish (Battle, SkirmishSetup): the March only says which map, which side of the walls,
// how much gold the other side raises, and who stands in the player's army (SkirmishSetup::roster). Nothing here steps
// a world or reads a clock; it is the book kept between battles, saved as one line of text.

#include <string>
#include <vector>

#include "illyria/game/battle.h"

namespace illyria::game {

struct March {
    static constexpr int kBattles = 6;
    static constexpr int kPursePct = 14;      // gold won with each battle, as a share of what the army cost
    static constexpr int kHealShare = 2;      // a wound mends by one part in this many between battles
    static constexpr int kSeasonedBattles = 2, kVeteranBattles = 4;  // battles lived through that make a regular, a veteran
    struct Stage {
        const char* name;
        Scenario scenario;
        bool defend;
        int foePct;        // the other side's gold, as a share of what the player's army cost
        int siegeSeconds;  // a siege the player lays: the time he has to take the town (0: none)
        const char* town;  // the town's name on the map ("": out on the road between two)
        bool road() const { return town[0] == 0; }
    };
    static const Stage& stageInfo(int stage);

    struct Man {
        int hp = 1000;  // thousandths of his full health
        int rank = 0, kills = 0, battles = 0;
        int satchels = -1, ammo = -1;  // what he still carries (-1: his full load); made up in camp for gold (resupply)
        int arrows = -1;               // his fire arrows left (an archer of a squad with the fire option; -1: full)
        bool afoot = false;            // a rider who has lost his mount, for good
    };
    struct Squad {
        std::string name;
        sim::UnitType type = sim::UnitType::LightInfantry;
        int full = 0;
        std::vector<Man> men;       // the living
        int kills = 0, battles = 0;  // all the squad has killed (its dead men's kills too), and the battles it has fought
        bool fire = false;           // it has the fire option (bought with the army, or in camp: buyFire)
    };
    // What the last battle did, for the results sheet and the camp.
    struct Report {
        int survivors = 0, lost = 0, promoted = 0, gold = 0;
        std::vector<std::string> promotions;  // "Archers 1: 3 promoted"
        std::vector<std::string> gone;        // the squads wiped out in it
    };

    int budget = 0;  // what the army cost: each purse is a share of it
    static constexpr int kHost = 450;  // the gold the other side's hosts are measured against, whatever was bought: more gold is an easier walk
    bool easy = false;
    int stage = 0;   // the battle to fight next (0-5); kBattles when all are won
    int purse = 0;
    bool lost = false;
    std::vector<Squad> squads;      // those with a man left, in the order bought
    std::vector<std::string> gone;  // the squads wiped out, with where: "Pikemen 2 (the Ford)"
    Report last;

    // A new march: the army bought, with its lord and a company of wizards.
    static March begin(const std::vector<Buy>& army, bool easy);
    bool over() const { return lost || stage >= kBattles; }
    bool won() const { return !lost && stage >= kBattles; }
    int men() const;
    // The next battle, as a skirmish.
    Scenario scenario() const { return stageInfo(stage).scenario; }
    SkirmishSetup setup() const;
    // A battle fought (1 won, 2 lost) and what is left of each squad (Battle::carried; matched by the squads' names).
    void settle(int outcome, const std::vector<CarriedSquad>& after);
    // A lost battle fought again, by the army as it came to it (false: none was lost).
    bool retry();
    // Recruits and stores are had in a town that has just been freed or held, and nowhere on the open road (the owner, 2027-01-01):
    // after Brackenford, Ashcombe and Briarwick. `suppliesAfter`: whether the camp after that battle is in one; `supplied`: this camp is.
    static bool suppliesAfter(int stage) { return stage >= 0 && stage + 1 < kBattles && !stageInfo(stage).road(); }
    bool supplied() const { return !over() && suppliesAfter(stage - 1); }
    // Never replaced: the lord, the wizards, the dwarves and every rare kind.
    static bool irreplaceable(sim::UnitType type);
    // Gold to bring a squad back to its full strength (0: it is full, or cannot be filled), and doing it: as many men
    // as the purse pays for, recruits of no rank. How many joined.
    // The cost is for both: the men missing (never for the irreplaceable) and the squad's spent satchels and missiles.
    int reinforceCost(size_t squad) const;
    int reinforce(size_t squad);
    // The camp's powder and oil: gold to make up what a squad has laid and thrown (half its price for a whole load, in
    // proportion), and doing it (all or nothing). What it carries, and what a full load is, for the camp's list.
    // (Not the fire option's stores: a squad with it has none of these, and its bottles and fire arrows are bought again
    // by buyFire, never by the purse spent as far as it goes.)
    int resupplyCost(size_t squad) const;
    bool resupply(size_t squad);
    void load(size_t squad, int& carried, int& full) const;
    // The fire option in camp (sim units.h fireOption), a choice of its own: gold to give a plain squad of light cavalry
    // or archers the option (Conquest::firePrice in proportion to its men: 5 gold a man), or to make up what a squad with
    // it has thrown or loosed, each bottle and each fire arrow at the price it was bought at (Conquest::refillPrice).
    // 0: neither (another kind, a full load). Doing it is all or nothing.
    int fireCost(size_t squad) const;
    bool buyFire(size_t squad);
    // The purse spent as far as it goes. Before a battle at walls (the village, the defence, the capital) the siege
    // train's stones first, each train in the book's order (siegeTrain); then the squad with the smallest share of its
    // men left, again and again (its satchels and missiles first, then its men: reinforce). Squads filled, a train's
    // stones counted as one.
    int reinforceAll();
    // The squad is a siege train: what it carries is stones (the camp's "Stones" line).
    bool siegeTrain(size_t squad) const;

    // One line of text, with no quote in it; load is false for anything it did not write. A line written before the
    // fire option ("march1") is of an army whose riders all carried a bottle and whose archers fire arrows: its light
    // cavalry and archers load with the option.
    std::string save() const;
    static bool load(const std::string& text, March& out);
};

}  // namespace illyria::game
