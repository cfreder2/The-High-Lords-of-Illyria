#pragma once

// The tests' way into what an Order does (Conquest's private mutators), where a test is about the thing itself and
// wants its answer at once (is there a route? may the hero search here?). The game never does: it submits Orders
// (Conquest::submit), which are applied inside step(); the tests of that path are in test_conquest_save.cpp.
#include "illyria/sim/conquest.h"

namespace illyria::sim {

struct ConquestOrders {
    static bool move(Conquest& c, uint32_t stack, int32_t cx, int32_t cy) { return c.move(stack, cx, cy); }
    static bool produce(Conquest& c, int32_t city, int32_t option) { return c.produce(city, option); }
    static bool vectorProduction(Conquest& c, int32_t city, int32_t to) { return c.vectorProduction(city, to); }
    static bool disband(Conquest& c, uint32_t stack, uint32_t army) { return c.disband(stack, army); }
    static bool buildBoat(Conquest& c, int32_t city) { return c.buildBoat(city); }
    static bool embark(Conquest& c, uint32_t stack) { return c.embark(stack); }
    static bool land(Conquest& c, uint32_t stack) { return c.land(stack); }
    static bool search(Conquest& c, uint32_t stack) { return c.search(stack); }
    static bool hire(Conquest& c, uint8_t side, bool accept) { return c.hire(side, accept); }
    // A town changing hands as when a banner reaches the top, and a computer lord's dawn (tests/test_conquest_realm.cpp).
    static void transfer(Conquest& c, int32_t city, uint8_t side) { c.transfer(city, side); }
    static void runAi(Conquest& c, uint8_t side) { c.runAi(side); }
    static void council(Conquest& c) { c.council(); }  // (as at a tenth dawn)
    // A side's chest, and a man of a stack's army, to set a scene (tests/test_fire_option.cpp).
    static int32_t& gold(Conquest& c, uint8_t side) { return c.sides_[side].gold; }
    static uint32_t& tick(Conquest& c) { return c.tick_; }  // (the clock put on by whole days, for a rule that waits for a day of the war)
    static Man& man(Conquest& c, uint32_t stack, size_t army, size_t man) { return c.stackById(stack)->armies[army].men[man]; }
};

}  // namespace illyria::sim
