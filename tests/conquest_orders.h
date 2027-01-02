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
    static void questsDawn(Conquest& c) { c.questsNewDay(); }  // (purses, and a hero for hire now and then)
    static bool build(Conquest& c, uint8_t side, int32_t city, int32_t house, Trade to, int32_t branch) { return c.build(side, city, house, to, branch); }
    static bool unbuild(Conquest& c, uint8_t side, int32_t city, int32_t house) { return c.unbuild(side, city, house); }
    static void finish(Conquest& c, int32_t city, int32_t house) { c.finish(city, *c.building(city, house)); }  // (the work on hand, done)
    static void fall(Conquest& c, uint32_t stack, size_t army) {  // the first man of an army killed, as release tells it
        Conquest::Stack& s = *c.stackById(stack);
        c.fell(s, s.armies[army], s.armies[army].men[0]);
        lose(c, stack, s.armies[army].id);
    }
    static void treesDawn(Conquest& c) { c.treesNewDay(); }
    static void council(Conquest& c) { c.council(); }  // (as at a tenth dawn)
    // A side's chest, and a man of a stack's army, to set a scene (tests/test_fire_option.cpp).
    static int32_t& gold(Conquest& c, uint8_t side) { return c.sides_[side].gold; }
    static Vec3 origin(const Conquest& c) { return c.region_->origin(); }
    static World& world(Conquest& c) { return *c.world_; }
    static uint32_t& tick(Conquest& c) { return c.tick_; }  // (the clock put on by whole days, for a rule that waits for a day of the war)
    // The wild (tests/test_conquest_wild.cpp): a place to change, its taking, a roll of what is met on the march, a stack gone.
    static Conquest::Place& place(Conquest& c, size_t i) { return c.places_[i]; }
    static Conquest::Stack& stack(Conquest& c, uint32_t id) { return *c.stackById(id); }
    static void take(Conquest& c, size_t i, uint8_t side) { c.take(c.places_[i], side); }
    static void encounter(Conquest& c) { c.encounter(); }
    static void join(Conquest& c, uint32_t stack, UnitType type) { c.stackById(stack)->armies.push_back(c.makeArmy(type, "Joined")); }
    static void peace(Conquest& c, uint8_t side, uint32_t until) { c.sides_[side].peace = until; }
    static void bless(Conquest& c, int32_t city) { c.cities_[static_cast<size_t>(city)].frozen = false; }
    static void lose(Conquest& c, uint32_t stack, uint32_t army) {  // (an army gone, a hero too: no order does that)
        std::vector<Army>& armies = c.stackById(stack)->armies;
        for (size_t k = 0; k < armies.size(); ++k)
            if (armies[k].id == army) {
                c.release(armies[k]);
                armies.erase(armies.begin() + static_cast<long>(k));
                return;
            }
    }
    static void begone(Conquest& c, uint32_t stack) {
        if (Conquest::Stack* s = c.stackById(stack))
            while (c.findStack(stack) && !s->armies.empty() && c.disband(stack, s->armies.front().id)) {}
    }
    // A stack's men taken up and stood about a place (mm on the continent), on ground that will take them, at rest.
    static void standAt(Conquest& c, uint32_t stack, int32_t px, int32_t py) {
        Conquest::Stack& s = *c.stackById(stack);
        const Vec3 origin = c.region_->origin();
        for (Army& a : s.armies) c.release(a);
        s.px = px, s.py = py, s.cx = px / 1000 / Conquest::kCell, s.cy = py / 1000 / Conquest::kCell;
        s.path.clear(), s.orderCell = -1, s.commanded = false;
        int32_t k = 0;
        for (Army& a : s.armies)
            for (Man& m : a.men)
                for (;; ++k) {
                    const int32_t x = px + (k % 9 - 4) * 1700, y = py + (k / 9 % 9 - 4) * 1700;
                    if (k < 81 && !c.world_->standable({Fixed::fromRatio(x, 1000) - origin.x, Fixed::fromRatio(y, 1000) - origin.y, Fixed::zero()})) continue;
                    m.placed = true, m.ax = m.bx = x, m.ay = m.by = y;
                    ++k;
                    break;
                }
    }
    static const std::vector<uint16_t>& march(const Conquest& c, int32_t city) { return c.marchField(city); }  // (metres of marching to a town, by cell)
    static Man& man(Conquest& c, uint32_t stack, size_t army, size_t man) { return c.stackById(stack)->armies[army].men[man]; }
};

}  // namespace illyria::sim
