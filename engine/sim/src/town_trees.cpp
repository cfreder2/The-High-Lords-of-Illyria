// The table of the trees (town_trees.h), and what a squad's drill does to its men.
#include "illyria/sim/town_trees.h"

#include "illyria/sim/world.h"

namespace illyria::sim {

namespace {
struct Tree {
    const char* name;
    const char* line;
    int32_t price;
    int32_t branches;
    TreeStep steps[3][2];
};
const Tree kTrees[kTrades] = {
    {"House", "Pays gold every day. It can become a workshop, and then it pays no more", 0, 0, {}},
    {"Keep", "What is this town for? Choose one", 0, 3,
     {{{"Stronghold", "A new gate, half as strong again, and six men who guard the town for no pay", 60},
       {"Archers on the walls", "Six archers keep the town too, for no pay", 120}},
      {{"Market town", "Half as much gold again", 50}, {"Great market", "Twice the gold", 100}},
      {{"Hall of Lords", "Heroes come to you twice as often, and the town sees further. You may have one", 80},
       {"Hall of the Fallen", "Your next hero to fall comes back here after three days, once", 150}}}},
    {"Barracks", "Trains light infantry", 0, 2,
     {{{"Muster", "Everything here trains in half the time", 40}, {"Double muster", "Two squads at once, both paid for", 80}},
      {{"Drill yard", "New squads start as regulars", 50}, {"Old soldiers", "New squads start as veterans", 100}}}},
    {"Archery range", "Trains archers", 50, 2,
     {{{"Fire arrows", "Every new squad of archers has fire arrows, and fills them here each dawn", 60}, {"Pitch store", "Twice as many", 100}},
      {{"Longbows", "New archers shoot a fifth further", 60}, {"Quick draw", "... and a quarter faster", 100}}}},
    {"Stables", "Trains light cavalry", 60, 2,
     {{{"Raiders", "Every new light rider carries a Molotov, and fills it here each dawn", 50}, {"Saddlebags", "Two each", 90}},
      {{"Lancers", "Trains heavy cavalry", 80}, {"Armoured horses", "A pike finds a new lancer's horse half as often", 120}}}},
    {"Smithy", "Trains heavy infantry", 70, 2,
     {{{"Plate", "Arrows hurt new heavy infantry a quarter less", 60}, {"Full plate", "... and so do blows", 110}},
      {{"Pikes", "Trains pikemen", 50}, {"Light shafts", "New pikemen turn to face a charge twice as fast", 90}}}},
    {"Workshop", "Its carpenters halve the time of all building here", 40, 2,
     {{{"Engines", "Builds catapults", 90}, {"Windlass", "New catapults load a third faster", 140}},
      {{"Powder", "Trains dwarven grenadiers", 80}, {"Powder store", "New grenadiers carry twice the charges", 120}}}},
};
const Tree& tree(Trade t) { return kTrees[static_cast<size_t>(t)]; }
}  // namespace

const char* tradeName(Trade t) { return tree(t).name; }
const char* tradeLine(Trade t) { return tree(t).line; }
int32_t branchesOf(Trade t) { return tree(t).branches; }
int32_t tradePrice(Trade t) { return tree(t).price; }
const TreeStep& treeStep(Trade t, int32_t branch, int32_t step) { return tree(t).steps[branch - 1][step - 1]; }

UnitStats unitStats(UnitType type, bool fire, uint16_t drill) {
    UnitStats s = unitStats(type, fire);
    if (drill == 0) return s;
    if (drill & kDrillFireTwice) {
        s.fireArrows *= 2;
        if (type == UnitType::LightCavalry) s.ranged.ammo *= 2;
    }
    if (drill & kDrillLongbow)
        for (Fixed* f : {&s.ranged.autoRange, &s.ranged.maxRange}) *f = *f * 6 / 5;
    // (Speed for the longer flight: the range goes with the square of it.)
    if (drill & kDrillLongbow) s.ranged.muzzleSpeed = s.ranged.muzzleSpeed * 11 / 10;
    if (drill & kDrillQuickDraw) s.ranged.reloadTicks = s.ranged.reloadTicks * 3 / 4, s.ranged.drawTicks = s.ranged.drawTicks * 3 / 4;
    if (drill & kDrillCrew) s.ranged.reloadTicks = s.ranged.reloadTicks * 2 / 3;
    if (drill & kDrillCharges) s.satchels.count *= 2, s.ranged.ammo *= 2;
    s.barded = (drill & kDrillBarded) != 0;
    s.nimble = (drill & kDrillNimble) != 0;
    if (drill & kDrillPlate) s.arrowPct = 75;
    if (drill & kDrillFullPlate) s.blowPct = 75;
    return s;
}

}  // namespace illyria::sim
