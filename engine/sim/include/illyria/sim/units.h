#pragma once

#include <cstdint>

#include "illyria/sim/world.h"

namespace illyria::sim {

// Every unit type in the game. The Warlords roster (regular armies and
// allies, with Warlords II's terrain bonuses) plus the Myth units.
enum class UnitType : uint8_t {
    // Warlords: regular armies
    LightInfantry,
    HeavyInfantry,
    Archers,
    Pikemen,
    LightCavalry,
    HeavyCavalry,
    Dwarves,  // the Dwarven Legion: retired (retired()), its number kept
    WolfRiders,
    Giants,
    Minotaurs,
    Spiders,
    Griffins,
    Pegasi,
    Elephants,
    Unicorns,
    // Warlords: allies
    Wizards,
    Dragons,
    Devils,
    Demons,
    Undead,
    Archons,
    Hero,
    // Myth
    DwarfGrenadier,
    Journeyman,
    Warrior,
    Berserker,
    // Siege engines
    Catapult,
    // Scavengers
    Hyena,  // the hyena-folk: fast, weak, throwing what lies about the field
    Count
};

inline constexpr int kUnitTypeCount = static_cast<int>(UnitType::Count);

// A soldier of this type as he is raised: plain. `fire`: with the fire option (fireOption), bought for his squad.
UnitStats unitStats(UnitType type, bool fire = false);
// The fire option (docs/GAME_DESIGN.md, "Fire is bought"): a squad of light cavalry or of archers may be raised, or refitted
// in a town of its own, with fire, for gold (Conquest::firePrice). It is the same squad with a store: one Molotov a rider,
// kFireArrows fire arrows an archer. A plain squad carries none: a plain rider has his sword, a plain archer his arrows.
// It is the squad's, all of its men or none (Army::fire, game Squad::fire); no other type takes it.
inline constexpr int32_t kFireBottles = 1, kFireArrows = 5;
bool fireOption(UnitType type);
// What a man of a squad with the option carries of it (a rider's bottles, an archer's fire arrows; 0: no such option).
int32_t fireStores(UnitType type);
// "Molotovs" or "Fire arrows" (nullptr: the type takes no option): what the buying screens and the camp call it.
const char* fireStoreName(UnitType type);
// How hard morale shocks shake this type, in percent of a man's; 0 never breaks.
int32_t moraleShockPct(UnitType type);
// Strength on the Warlords scale of 1 to 9 for a fresh unit of this type:
// what the conquest map and the HUD show (ranks, levels and blessings add to it).
int warlordsStrength(UnitType type);
const char* unitTypeName(UnitType type);
// How this type gets over the ground (gait.h).
Gait gaitOf(UnitType type);
// A type no longer raised anywhere: kept so its number (sprite sheets,
// conquest saves) keeps its meaning. The Dwarven Legion is retired: the
// grenadiers are the one dwarf, and old saves' legions load as grenadiers.
bool retired(UnitType type);
// What a squad of this type forms unless told otherwise (the computer's choice too): two ranks for foot, loose order for
// missile troops, healers, fliers and the hyena-folk, a wedge for horse, a line for engines; a lone lord has none.
FormationKind musterFormation(UnitType type);
// Whether his body keeps a blade (a sword, axe or spear) a scavenger can take.
bool bearsBlade(UnitType type);
// Armoured, or too big and strong for a scavenger to stand up to in melee:
// he throws at them but keeps out of their reach (world_scavenge.cpp).
bool armoured(const UnitStats& s);
// What a slope does to him, in percent of what it does to a man on foot (docs/BALANCE.md, "Slopes"): 0 for a flier, in the
// air or on the ground (wings), a rider's share for a horse's gait or a wolf's (gait.h), 100 for everyone else.
int32_t slopePct(const UnitStats& s);
// Whether he fights with his missile (a bowman, a wizard, a dwarf with his bottles, an engine): not a rider with a blade, whose
// one bottle of oil is for an engine, for timber or for the ground he is ordered to throw it at (World::bladeFirst). Riders
// charge, keep the initiative on a march and answer calls as horse do.
bool missileTroop(const UnitStats& s);

}  // namespace illyria::sim
