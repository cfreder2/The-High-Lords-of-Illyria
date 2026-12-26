// Ports and boats in the conquest, after Warlords' navies: built in coastal
// cities, carrying up to seven armies over the water at their own speed.
#include <cstdio>
#include <set>

#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// The port furthest to the north-west (the fishing village on the Isle of the Seer, which no road reaches) and the one
// furthest south.
std::pair<int32_t, int32_t> farPorts(const Conquest& c) {
    int32_t north = -1, south = -1;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& s = c.cities()[i];
        if (!s.port) continue;
        if (north < 0 || s.cy - s.cx > c.cities()[static_cast<size_t>(north)].cy - c.cities()[static_cast<size_t>(north)].cx) north = static_cast<int32_t>(i);
        if (south < 0 || s.cy < c.cities()[static_cast<size_t>(south)].cy) south = static_cast<int32_t>(i);
    }
    return {north, south};
}

void runDays(Conquest& c, int days) {
    for (int t = 0; t < days * Conquest::kTicksPerDay; ++t) c.step();
}

// A boat for side 0 in this port, built the honest way.
const Conquest::Boat* buildOne(Conquest& c, int32_t port) {
    if (!ConquestOrders::buildBoat(c, port)) return nullptr;
    runDays(c, Conquest::kBoatDays + 1);
    return c.boatInPort(port);
}
}  // namespace

TEST(a_boat_carries_at_most_its_capacity) {
    Conquest c(continent(), 2);
    c.setHuman(0, true);  // nobody else gives side 0 orders
    const int32_t port = farPorts(c).first;
    CHECK(port >= 0);
    if (port < 0) return;
    const uint32_t id = c.grant(port, 0, UnitType::HeavyInfantry, 8);
    CHECK(!ConquestOrders::buildBoat(c, -1));
    const Conquest::Boat* boat = buildOne(c, port);
    CHECK(boat != nullptr);
    if (!boat) return;
    const uint32_t boatId = boat->id;
    CHECK(ConquestOrders::embark(c, id));
    const Conquest::Stack* aboard = c.findStack(id);
    CHECK(aboard && aboard->boat == boatId);
    if (!aboard) return;
    CHECK(static_cast<int32_t>(aboard->armies.size()) == Conquest::kBoatCapacity);
    // The eighth stays on the quay.
    int ashore = 0;
    const Conquest::CityState& city = c.cities()[static_cast<size_t>(port)];
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == 0 && s.cx == city.cx && s.cy == city.cy && !s.boat) ashore += static_cast<int>(s.armies.size());
    CHECK(ashore == 1);
    CHECK(c.voyages() == 1);
    // Out to the harbour, then ashore again: the boat ties up in port.
    runDays(c, 1);
    aboard = c.findStack(id);
    CHECK(aboard && aboard->cx == city.hx && aboard->cy == city.hy);
    CHECK(c.findBoat(boatId) && c.findBoat(boatId)->stack == id);
    CHECK(ConquestOrders::land(c, id));
    runDays(c, 1);
    aboard = c.findStack(id);
    CHECK(aboard && !aboard->boat);
    CHECK(c.findBoat(boatId) && c.findBoat(boatId)->port == port);
}

TEST(a_stack_sails_to_a_far_coast_faster_than_it_walks) {
    const std::pair<int32_t, int32_t> ends = [] {
        const Conquest c(continent(), 3);
        return farPorts(c);
    }();
    const int32_t from = ends.first, to = ends.second;
    CHECK(from >= 0 && to >= 0 && from != to);
    if (from < 0 || to < 0) return;
    // The same stack, the same order: once with a boat in port, once without.
    // Every side is left to the players, who give no orders: nobody gets in the way.
    const auto voyage = [&](bool boat, bool& sailed) {
        Conquest c(continent(), 3);
        for (size_t side = 0; side < c.sides().size(); ++side) c.setHuman(static_cast<uint8_t>(side), true);
        const uint32_t id = c.grant(from, 0, UnitType::LightInfantry, 4);
        c.grant(to, 0, UnitType::LightInfantry, 0);  // ours, and empty
        if (boat) CHECK(buildOne(c, from) != nullptr);
        const Conquest::CityState& dest = c.cities()[static_cast<size_t>(to)];
        const uint32_t start = c.day();
        if (!ConquestOrders::move(c, id, dest.cx, dest.cy)) return -1;
        sailed = false;
        for (int t = 0; t < 120 * Conquest::kTicksPerDay; ++t) {
            c.step();
            const Conquest::Stack* s = c.findStack(id);
            if (!s) return 3000;
            sailed = sailed || s->boat;
            if (s->cx == dest.cx && s->cy == dest.cy) return static_cast<int>(c.day() - start);
            if (s->path.empty() && !ConquestOrders::move(c, id, dest.cx, dest.cy)) return 1000;
        }
        return 2000;
    };
    bool sailed = false, walkedSailed = false;
    const int bySea = voyage(true, sailed), byLand = voyage(false, walkedSailed);
    std::printf("  %s to %s: %d days by sea, %d on foot\n", continent().cities()[static_cast<size_t>(from)].name.c_str(),
                continent().cities()[static_cast<size_t>(to)].name.c_str(), bySea, byLand);
    CHECK(sailed);
    CHECK(!walkedSailed);
    CHECK(bySea >= 0 && bySea < 1000);
    CHECK(byLand < 0 || bySea * 2 < byLand);
}
