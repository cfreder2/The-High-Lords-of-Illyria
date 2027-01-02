#pragma once

// The battlefields with set pieces on them (game/src/arenas.cpp; docs/GAME_DESIGN.md, "Set pieces"): ground shaped over open
// country (sim::SiteGround), alike for both hosts by a half turn, with rockslides, log piles, powder kegs, standing stones
// and great boulders stood ready on it (sim::Trap). Fought as a Skirmish in the open, or played with in the sandbox.

#include <memory>

#include "illyria/game/gmath.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/made_ground.h"
#include "illyria/sim/world.h"

namespace illyria::game {

struct ArenaInfo {
    const char* key;   // for scripts and the page ("pass")
    const char* name;  // "Rockfall Pass"
    const char* note;  // a line on what is there
    float halfGapM;    // each host's front rank, from the middle
    int mood;          // the sky it is fought under (Renderer::setMood; game/render/sky_moods.h). Cosmetic
};
inline constexpr int kArenaCount = 6;  // those a skirmish may choose
// The Long Walk's own, for its battle on the road (march.cpp): a pass held against a host far too great for the field.
inline constexpr int kPassArena = 7;
const ArenaInfo& arenaInfo(int arena);     // 1 .. kArenaCount, or kPassArena
int arenaByKey(const std::string& key);    // 0: no such
sim::Vec3 arenaCentre(const sim::Continent& c, int arena);
sim::SiteGround arenaGround(int arena);
// Its set pieces and kegs, about `mid` (the middle of the field).
void arenaPieces(int arena, sim::World& w, const sim::Vec3& mid);

const char* trapName(sim::Trap::Kind k);

}  // namespace illyria::game
