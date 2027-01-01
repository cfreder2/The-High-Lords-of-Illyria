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
    // The wild (conquest_wild.cpp): nobody's soldiers. In the sandbox too.
    Wight,  // the drowned dead: heavy, slow, never breaking, walking the beds of deep water
    Bear,   // one beast
    Ghost,  // light and frail; what it touches loses heart (UnitStats::dread)
    Count
};

inline constexpr int kUnitTypeCount = static_cast<int>(UnitType::Count);

// A soldier of this type as he is raised: plain. `fire`: with the fire option (fireOption), bought for his squad.
UnitStats unitStats(UnitType type, bool fire = false);
// A rider of this kind on foot, his mount gone: his own life, arms and nerve, a footman's legs and reach.
UnitStats unhorsed(const UnitStats& rider);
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
// A type no longer raised anywhere: kept so its number (in
// conquest saves) keeps its meaning. The Dwarven Legion is retired: the
// grenadiers are the one dwarf, and old saves' legions load as grenadiers.
constexpr bool retired(UnitType type) { return type == UnitType::Dwarves; }
// The winged: griffins, pegasi, dragons and archons, every type with a flight gait (UnitStats::flyAltitude).
constexpr bool winged(UnitType type) {
    return type == UnitType::Griffins || type == UnitType::Pegasi || type == UnitType::Dragons || type == UnitType::Archons;
}
// The beasts: every kind that is no man and no thing of hell. Any of them may be its natural self or the Darkness's
// (Conquest::darkened): corrupted, and past fear.
constexpr bool beast(UnitType type) {
    return type == UnitType::WolfRiders || type == UnitType::Giants || type == UnitType::Minotaurs || type == UnitType::Spiders || type == UnitType::Griffins ||
           type == UnitType::Pegasi || type == UnitType::Elephants || type == UnitType::Unicorns || type == UnitType::Dragons || type == UnitType::Hyena || type == UnitType::Bear;
}
// FLIERS ARE OUT OF THE GAME FOR NOW, until they can be balanced better (docs/UNITS.md, "Fliers"). This is the one switch:
// nothing a player can start raises a flier, on either side, because every roster, muster, buying list, levy, reward,
// wave and drill asks unitAvailable or fielded. Their rules, models and tests stay in the tree, and tests build them
// directly. Set it true and they are back everywhere, in the places they had. (The sandbox and the Muster Roll, where
// nothing is won or lost, offer them all the same: game/app/app.cpp, illyria_sandbox_types.)
inline constexpr bool kFliersInPlay = false;
// Whether any game offers or fields this type: not retired, and not a flier while fliers are out.
constexpr bool unitAvailable(UnitType type) { return !retired(type) && (kFliersInPlay || !winged(type)); }
// Who stands on the ground in an unavailable type's place, at its price (the same Warlords strength, so the same levy, and
// the same men to a squad where the ground has it): griffins -> minotaurs (a beast of the hills, four to a squad), pegasi
// -> unicorns (a horse, four to a squad), archons -> devils (strength 8, three to a squad), a dragon -> demons (the other
// mighty one of the ruins and the horde's other champion; there is no ground 9), the retired legion -> grenadiers.
constexpr UnitType groundStandIn(UnitType type) {
    switch (type) {
        case UnitType::Griffins: return UnitType::Minotaurs;
        case UnitType::Pegasi: return UnitType::Unicorns;
        case UnitType::Archons: return UnitType::Devils;
        case UnitType::Dragons: return UnitType::Demons;
        case UnitType::Dwarves: return UnitType::DwarfGrenadier;
        default: return type;
    }
}
// What a roster that names `type` fields: `type` while it is available, else `ground` (a roster's own choice, where its
// character asks for one), else its stand-in.
constexpr UnitType fielded(UnitType type, UnitType ground) { return unitAvailable(type) ? type : ground; }
constexpr UnitType fielded(UnitType type) { return fielded(type, groundStandIn(type)); }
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
