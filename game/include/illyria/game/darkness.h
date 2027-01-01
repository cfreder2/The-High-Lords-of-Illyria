#pragma once

// The Darkness's men, as they are shown (docs/STORY.md XIII): corrupted, frostbitten, cold lights for eyes, and what they bleed all
// but black. Who they are is the simulation's to say (Conquest::darkened).
#include "illyria/game/factions.h"
#include "illyria/sim/conquest.h"

namespace illyria::game {

// (In the Campaign, whoever holds a town that is no lord's; on the Long Walk, the whole of the other side: factions.h darkSide.)
inline bool darkMan(uint8_t owner, sim::UnitType t) {
    if (owner == darkSide() && sim::beast(t)) return true;  // (any beast: a host of its own takes what it finds)
    return sim::Conquest::darkened(owner == darkSide() ? sim::Continent::kNeutral : owner, t);
}
inline bool darkMan(const sim::Unit& u) { return darkMan(u.owner, static_cast<sim::UnitType>(u.stats.type)); }

}  // namespace illyria::game
