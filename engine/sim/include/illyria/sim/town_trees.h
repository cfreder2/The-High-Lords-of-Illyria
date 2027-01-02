#pragma once

// The trees of a town's buildings (docs/BUILDING_TREES.md): what each building can become, what a step of it costs and does.
// Every building asks one question: its tree forks, taking a branch closes the others, and a branch has two steps. What the
// Conquest does with them is conquest_trees.cpp; this is the table alone, for the rules, the computer lords and the page.

#include <cstdint>

#include "illyria/sim/units.h"

namespace illyria::sim {

enum class Trade : uint8_t { House, Keep, Barracks, Range, Stables, Smithy, Workshop };
inline constexpr int kTrades = 7;

// The branches of each, from 1 (0: at its fork).
enum : uint8_t { kStronghold = 1, kMarket = 2, kHall = 3 };   // the keep
enum : uint8_t { kMuster = 1, kVeterans = 2 };                // the barracks
enum : uint8_t { kFireBows = 1, kLongbows = 2 };              // the archery range
enum : uint8_t { kRaiders = 1, kLancers = 2 };                // the stables
enum : uint8_t { kPlateArmour = 1, kPikes = 2 };              // the smithy
enum : uint8_t { kEngines = 1, kPowder = 2 };                 // the workshop

struct TreeStep {
    const char* name;
    const char* line;  // what it does, in one short line
    int32_t price;
};
const char* tradeName(Trade t);
const char* tradeLine(Trade t);
int32_t branchesOf(Trade t);                                  // how many its tree forks into (a house: none of its own)
const TreeStep& treeStep(Trade t, int32_t branch, int32_t step);  // branch from 1, step 1 or 2
int32_t tradePrice(Trade t);                                  // to make a house into it (0: not had that way)
constexpr bool workshopTrade(Trade t) { return t >= Trade::Range; }

// What a squad was taught where it was raised (Army::drill, a bit each): the second nature of its town's workshops.
enum Taught : uint16_t {
    kDrillFireTwice = 1,   // twice the fire arrows, or a second bottle
    kDrillLongbow = 2,     // shoots a fifth further
    kDrillQuickDraw = 4,   // ... and a quarter quicker
    kDrillBarded = 8,      // armoured horses: a pike finds one half as often
    kDrillPlate = 16,      // arrows hurt a quarter less
    kDrillFullPlate = 32,  // ... and blows too
    kDrillNimble = 64,     // pikes that come round twice as fast
    kDrillCrew = 128,      // engines loaded a third faster
    kDrillCharges = 256,   // twice the charges
};
inline constexpr uint16_t kDrillAll = 511;
// The stats of a soldier of this type so taught.
UnitStats unitStats(UnitType type, bool fire, uint16_t drill);

}  // namespace illyria::sim
