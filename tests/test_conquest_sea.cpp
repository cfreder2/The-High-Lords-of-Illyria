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

TEST(ports_are_found_on_the_coast) {
    const Conquest c(continent(), 1);
    int ports = 0, sea = 0;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& s = c.cities()[i];
        bool near = false;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const int x = s.cx + dx, y = s.cy + dy;
                near = near || (x >= 0 && y >= 0 && x < c.width() && y < c.height() && c.navigable(x, y));
            }
        CHECK(s.port == near);
        if (!s.port) continue;
        ++ports;
        CHECK(c.navigable(s.hx, s.hy));
        const Continent::Sample smp = continent().sample(Fixed::fromInt(Conquest::centre(s.hx)), Fixed::fromInt(Conquest::centre(s.hy)));
        sea += smp.land < Fixed::zero();
    }
    std::printf("  %d ports, %d on the open sea\n", ports, sea);
    CHECK(ports >= 5);
    CHECK(sea >= 5);
    // Navigable water is water.
    for (int y = 0; y < c.height(); ++y)
        for (int x = 0; x < c.width(); ++x)
            if (c.navigable(x, y)) CHECK(c.terrainAt(x, y) == Lay::Water);
}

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

TEST(the_computer_takes_to_the_boats) {
    Conquest c(continent(), 7);
    runDays(c, 46);  // (day 25 before gates swung and garrisons kept them: the computer's war went another way, and its first voyage came on day 35; day 41 since the roads were widened by their traffic and the bridges laid to the ground)
    std::set<uint8_t> sailors;
    for (const Conquest::Boat& b : c.boats()) sailors.insert(b.owner);
    std::printf("  day 46: %zu boats, %d voyages, %zu sides afloat\n", c.boats().size(), c.voyages(), sailors.size());
    CHECK(!c.boats().empty());
    CHECK(c.voyages() > 0);
    // Every boat lies in a port, rides at anchor on navigable water, or carries a stack.
    for (const Conquest::Boat& b : c.boats()) {
        if (b.port >= 0) CHECK(c.cities()[static_cast<size_t>(b.port)].owner == b.owner);
        else if (!b.stack) CHECK(c.navigable(b.cx, b.cy));
        if (b.stack) {
            const Conquest::Stack* s = c.findStack(b.stack);
            CHECK(s && s->boat == b.id && static_cast<int32_t>(s->armies.size()) <= Conquest::kBoatCapacity);
        }
    }
}

TEST(boats_are_deterministic) {
    const auto run = [] {
        Conquest c(continent(), 11);
        c.setHuman(0, true);
        const int32_t port = farPorts(c).first;
        const uint32_t id = c.grant(port, 0, UnitType::HeavyCavalry, 6);
        buildOne(c, port);
        ConquestOrders::embark(c, id);
        const Conquest::CityState& to = c.cities()[static_cast<size_t>(farPorts(c).second)];
        ConquestOrders::move(c, id, to.cx, to.cy);
        runDays(c, 12);
        return c.checksum();
    };
    const uint64_t a = run();
    CHECK(a == run());
    constexpr uint64_t kGolden = 0xe4a0ef7f3308650d;  // (was 0xa19f55e276b92457 before bowmen holding for friends, fliers left out and King of the Hill's fair set-out met in one tree) (was 0x0868d9c2ab5d5701 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends")) (was 0xf1ca4dd8cefbd3af before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0xe1150d316ef21f09 before red-tests met merge-master: on the fire option, the slopes and the 90 m engines, a file closing up at a gate's mouth (World::filing), a station ending a post (Unit::posted) and a flier on the wing passing over the works (World::worksTick); was 0x996eb0de316ca04c before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the realms' riders and bowmen fight plain, and dawn in a home town makes up no bottle: docs/BALANCE.md, "Fire is bought"); was 0x5f5c9fe1fc3d84c1 before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0xe76efc0292a455e8 before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xa129db18894ef164 before the field plan: a posted line keeps its line (neighbours, reserve and wing horse help within a tether and go back), answers that help, a broken man cut down is helped, who last struck a man is kept for every man and hashed (Unit::struckBy), broken men fall back on their lord, the Rally waits half a minute: docs/BALANCE.md; was 0x7d5f3134c78c2e16 before the merge with endings-works: outworks that cost and lords who weigh them (iron-bound outer doors, a barrier on every causeway and every door's watchtowers manned at a place with outworks; men behind outworks counted four times in a lord's sums: docs/BALANCE.md, "Every battle ends; outworks that cost"); was 0xe054dc8516086d6b before the ground pass (docs/BALANCE.md, "Ground and the triangle": riders charge with the blade, braced foot stand to horse, the shield wall, pikes that guard, bowmen that fall back, woods and mud) and the ground set for a battle on the open field (Crow Hill, Crowfoot Wood, the Sump: Continent::setGround); was 0xada159ab437279f2 before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0xc13d6d48f52bae88 before the siege defence (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows: docs/GAME_DESIGN.md §4.2.2.1); was 0xb8d436aa69cbf2ce before a train carried 8 stones, squads guarded the dwarves (Command::Guard), dwarves and wizards answered no calls, and a Molotov became burning ground with no blast (world_fire.cpp); was 0xe571dcb0f29e17da before Oakhaven Ford was made fair ground (docs/GAME_DESIGN.md 4.1.4) and a castle's gate edge was walled either side of its gate when its houses are checked (Continent unsealCastle); was 0xfb9210d597194218 before the water bore the dead: a body or a part of one that falls in water stays, floats where it is deep enough and goes down a river (world_drift.cpp), where parts used to be dropped and bodies lay where they fell; that was what merge-master 0a54c74 gave, though the pin still read 0x2f21fd37f25706e9, from before whatever was merged there without pinning it again; was 0x210941322c01f21f before a garrison stopped going out through its doors or a breach to a host of more than two to a man of its foot (world_keep.cpp, docs/BALANCE.md: sieges with a second act); was 0x8dd695a30b2e64d4 before a stack beaten in a fight quit the field for its nearest town (Conquest::quitFields); was 0x91b848846d333f39 before the computer lords' stacks played the battle AI and planned to meet 90% of the men they face; earlier was 0xe380adc57a57106b before the village levies shrank to eight men, on top of 0x10bb042ec03b7ec9 before two-door castles, the battle AI and the balance pass were merged; earlier was 0x1dc3f4d26107be62 before the balance pass: the horse's price and pace of the stack, docs/BALANCE.md; earlier 0x51cf2962cd45f171 before a big group marched as a block in parallel lanes, with a frontage cap, and engines no longer set its pace; was 0x7bfd7aca8a4cb34c before the central lake was redrawn as one smooth body with the rivers ending at its shore, on top of the merged melee, garrison and aiming changes; was 0x397dc7d8809ba179 before the lakes became calm pebbles with one cove, rivers ended at their shores and the Heartmere lost its three rocks (docs/TERRAIN_AUDIT.md); was 0x84973f217900ed65 before a garrison at rest was stationed as one: bowmen on the walk at the embrasures, foot in ranks behind the gate, the rest behind them; was 0xbd551b01ce28f587 before master (the realm layout, the land painted as Myth's) was merged with the roads, lakes, water and underwater work; was 0x27a212d6eb73821f before the home-land edge was felt in the fight (a man on land his side holds), a march could be given quicker than a man's pace (the Winged Sandals), and a lord with no hope of winning a town back went in to hold its banner up; was 0xd8427d0a93440509 before every realm was given the same share of the land (three walled towns and six villages drafted from its own country: docs/MAP.md); was 0x910a1c989629d744 before the land was opened (walled towns and villages, the lords' seats moved: docs/MAP.md); was 0xd05c93381dec5eb6 before rocks and boulders stood in the water, on top of the raised gates, the roads and the lakes; was 0xe7b598fa489fd29f before gates raised for giants: the lintel at least 5.8 m, neutral walls at least 8 m; was 0xd02820a3fdabafa0 before the roads (classes, junctions, bridges that meet the ground) and the lakes (natural shores, level river surfaces) were merged, with the castles' houses no longer walling their ramps off; was 0x1cf280b530b703f8 before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall; was 0x97cca409dfa1645e before broken men who stand (cornered, or none near to run from) no longer being passed over by their foes; 0x2b2dae8e767173ae before the men snapped to the millimetre where a blocked slot moved them, and the glade round ruins; was 0x61b877ad55c6bf95 before roads laid to every castle's gate, the gates facing their roads, no town astride a road and a rule for towers; was 0x0ab45466173fa4a6 before every gate's fields were hashed always and the keepers met and recalled men; was 0x91e12578ff9e4f40 before gates swung and garrisons kept them; was 0xf890e20e88726753 before the same two changes; was 0x82c2a1bb6dc30f79 before every man became a unit of the world at all times)
    if (a != kGolden) std::printf("  boats checksum: 0x%016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == kGolden);
}
