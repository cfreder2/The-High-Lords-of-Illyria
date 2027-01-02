// The conquest, after Warlords: a capital and a hero to start, neutral towns
// with small garrisons, gold from cities, armies that cost upkeep.
#include <algorithm>
#include <cstdio>

#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
}  // namespace

TEST(each_side_starts_with_a_capital_a_hero_and_gold) {
    const Conquest c(continent(), 1);
    for (size_t s = 0; s < c.sides().size(); ++s) {
        CHECK(c.citiesOwned(static_cast<uint8_t>(s)) == 1);
        CHECK(c.sides()[s].gold > 0);
        int heroes = 0;
        for (const Conquest::Stack& st : c.stacks())
            if (st.owner == s)
                for (const Army& a : st.armies) heroes += a.hero();
        CHECK(heroes == 1);
    }
    // The other 72 are neutral, each with a garrison.
    int neutral = 0, garrisons = 0;
    for (const Conquest::CityState& city : c.cities()) neutral += city.owner == Conquest::kNeutral;
    for (const Conquest::Stack& st : c.stacks()) garrisons += st.garrison && !st.armies.empty();
    CHECK(neutral == 72);
    CHECK(garrisons == 72);
}

TEST(cities_pay_gold_and_train_armies_that_cost_upkeep) {
    Conquest c(continent(), 1);
    c.setHuman(0, true);  // the hero stays home rather than going off exploring
    const int32_t capital = [&] {
        for (size_t i = 0; i < c.cities().size(); ++i)
            if (c.cities()[i].owner == 0) return static_cast<int32_t>(i);
        return -1;
    }();
    const int32_t before = c.sides()[0].gold;
    CHECK(ConquestOrders::produce(c, capital, 0));  // light infantry: two days, 12 gold
    for (int t = 0; t < Conquest::kTicksPerDay * 3; ++t) c.step();
    int armies = 0;
    for (const Conquest::Stack& st : c.stacks())
        if (st.owner == 0) armies += static_cast<int>(st.armies.size());
    CHECK(armies >= 4);  // hero, escort, the realm's rare troops and a recruit
    CHECK(c.sides()[0].gold > before);  // the capital's 30 a day outpaces a few recruits
}

namespace {
// The player's stack and the nearest neutral town to it (of at most the given defence).
struct Siege {
    uint32_t stack = 0;
    int32_t town = -1;
};
Siege nearestNeutralTown(const Conquest& c, int32_t defence) {
    Siege out;
    const Conquest::Stack* home = nullptr;
    for (const Conquest::Stack& st : c.stacks())
        if (st.owner == 0) home = &st;
    if (!home) return out;
    out.stack = home->id;
    int32_t best = 1 << 30;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Conquest::CityState& city = c.cities()[i];
        if (city.owner != Conquest::kNeutral || city.defense > defence) continue;
        const int32_t d = std::abs(city.cx - home->cx) + std::abs(city.cy - home->cy);
        if (d < best) {
            best = d;
            out.town = static_cast<int32_t>(i);
        }
    }
    return out;
}
int32_t menOf(const Conquest& c, uint8_t owner) {
    int32_t n = 0;
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == owner)
            for (const Army& a : s.armies) n += a.soldiers;
    return n;
}
}  // namespace

TEST(a_stack_marches_on_a_neutral_town_and_takes_it_by_fighting_there) {
    Conquest c(continent(), 3);
    c.setHuman(0, true);
    for (uint8_t side = 1; side < Continent::kFactionCount; ++side) c.setHuman(side, true);  // (nobody else moves)
    const Siege s = nearestNeutralTown(c, 4);
    CHECK(s.stack != 0 && s.town >= 0);
    if (!s.stack || s.town < 0) return;
    const Conquest::CityState& town = c.cities()[static_cast<size_t>(s.town)];
    // A strong force to take it: heavy foot and archers beside the hero, raised where the hero stands.
    const Conquest::Stack* home = c.findStack(s.stack);
    c.raise(0, home->cx, home->cy, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers, UnitType::Archers});
    const int32_t before = menOf(c, Conquest::kNeutral);
    for (const Conquest::Stack& st : std::vector<Conquest::Stack>(c.stacks()))
        if (st.owner == 0 && !st.garrison) CHECK(ConquestOrders::move(c, st.id, town.cx, town.cy));
    bool fought = false;
    for (int t = 0; t < Conquest::kTicksPerDay * 15 && c.cities()[static_cast<size_t>(s.town)].owner != 0; ++t) {
        c.step();
        fought = fought || menOf(c, Conquest::kNeutral) < before;
    }
    // Their men are in the world while they fight, and the town is ours when its defenders are dead and our banner is up.
    CHECK(fought);
    CHECK(c.cities()[static_cast<size_t>(s.town)].owner == 0);
    CHECK(!c.fights().empty());
    if (c.fights().empty()) return;
    const Conquest::Fight& f = c.fights().front();
    std::printf("  day %u: %s fell; the neutral garrisons lost %d men\n", f.day, continent().cities()[static_cast<size_t>(f.city)].name.c_str(),
                before - menOf(c, Conquest::kNeutral));
    CHECK(f.city == s.town);
    CHECK(menOf(c, Conquest::kNeutral) < before);  // men died: nothing was settled by a roll
}

TEST(men_who_fought_come_out_of_it_with_their_wounds_kills_and_ranks) {
    Conquest c(continent(), 3);
    c.setHuman(0, true);
    for (uint8_t side = 1; side < Continent::kFactionCount; ++side) c.setHuman(side, true);
    const Siege s = nearestNeutralTown(c, 4);
    if (!s.stack || s.town < 0) return;
    const Conquest::CityState& town = c.cities()[static_cast<size_t>(s.town)];
    const Conquest::Stack* home = c.findStack(s.stack);
    c.raise(0, home->cx, home->cy, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry});
    for (const Conquest::Stack& st : std::vector<Conquest::Stack>(c.stacks()))
        if (st.owner == 0 && !st.garrison) ConquestOrders::move(c, st.id, town.cx, town.cy);
    int32_t kills = 0;
    for (int t = 0; t < Conquest::kTicksPerDay * 15 && c.cities()[static_cast<size_t>(s.town)].owner != 0; ++t) c.step();
    for (uint32_t t = 0; t < 3 * 10 * Conquest::kTicksPerSecond; ++t) c.step();  // and the fighting is over
    int32_t wounded = 0, men = 0;
    for (const Conquest::Stack& st : c.stacks())
        for (const Army& a : st.armies) {
            if (st.owner != 0) continue;
            kills += a.kills;
            for (const Man& m : a.men) {
                men += m.alive();
                wounded += m.alive() && m.hp > 0;  // hurt, not whole (-1)
            }
            CHECK(a.soldiers == static_cast<int32_t>(std::count_if(a.men.begin(), a.men.end(), [](const Man& m) { return m.alive(); })));
        }
    std::printf("  %d men stand, %d wounded, %d kills between them\n", men, wounded, kills);
    CHECK(kills > 0);
    CHECK(men > 0);
}

TEST(conquest_is_deterministic) {
    const auto run = [](uint64_t seed) {
        Conquest c(continent(), seed);
        for (size_t i = 0; i < c.cities().size(); ++i)
            if (c.cities()[i].owner != Conquest::kNeutral) ConquestOrders::produce(c, static_cast<int32_t>(i), 0);
        for (const Conquest::Stack& st : std::vector<Conquest::Stack>(c.stacks()))
            if (!st.garrison) ConquestOrders::move(c, st.id, std::min(c.width() - 1, st.cx + 10), st.cy);
        for (int t = 0; t < Conquest::kTicksPerDay * 10; ++t) c.step();
        return c.checksum();
    };
    const uint64_t a = run(5);
    CHECK(a == run(5));
    // (2026-12-31: advancing men fight from 8 m, bowmen shoot on the way, chasing fades from the squad's heart: world_band.cpp.)
    // (was 0x689ee532b2c38b54 before men held in every mode, a flank shock counted in full and a marching man passed a foe over his head, 2026-12-31: docs/BALANCE.md, "Men hold")
    // (was 0xc83784117f91a3d7 before a whole man was always written as whole, never as so many of so many, 2026-12-31: Conquest's tick, conquest_world.cpp)
    // (was 0xeb4e25443bde52af before pikes could miss, or find the horse, and spent a blow on each rider, men turned each at his own pace and a charge threw men less far, 2027-01-01)
    // (was 0x6930910c56c46bbd before squads were halved, 2027-01-01: docs/BALANCE.md, "Half the men")
    // (was 0x67418c21a0662211 before some of the Darkness's towns kept beasts, and its beasts knew no fear, 2027-01-01)
    // (was 0xa22216f2a42a39ed before two bodies sent to one place stood still, and men back from a fight went all the way home, 2027-01-02)
    // (was 0x7a22d1bc9395e984 before nobody and nothing stood inside a keep, and new men were set down on clear ground, 2027-01-02)
    // (was 0x008326f5d42965bf before a town's buildings had trees, and the computer lords built: 2027-01-02, docs/BUILDING_TREES.md)
    constexpr uint64_t kGolden = 0xc2277ed1fb6d8e85;  // (was 0x606de726824df215 before a heap of spilled satchels went up as one, blasts and boulders dented the ground more, and giants hurled boulders, 2027-01-01: docs/GAME_DESIGN.md, §4.1.5) (was 0x2d9706cabcc6ddcd before squads marched as one body, the crescent and the circle, and the computer learning the new orders, 2026-12-31: docs/ORDERS_PLAN.md, steps 2 and 3; docs/BALANCE.md, "The computer's new orders") (was 0x5e6a5fe320aa78ed before a hero had 360 of health and not 260: that alone, checked by putting it back) (was 0x72f03857b87f7b30 before the pass of 2026-12-31, not traced change by change: men of the Conquest hold longer (WorldConfig::stout), a way round every house (NavGrid::roundHouses) and out from among close trunks (World::skirtTrunks), a missed arrow on the ground, a computer's stack that backs off from bows it cannot reach (Conquest::backOff)) (was 0x887b3454964fa1a6 before wounds closed in towns and at wells (conquest_mend.cpp), a man went up a watchtower he was sent to, and the men of a town nobody holds were the Darkness's: fearless, on their rounds, in line, their town frozen till blessed (conquest_darkness.cpp)) (was 0x682754e18d38a4de before the dead blown apart lay where their heads do, those the deep water has could not be buried, and either counted as three toward waking a field (Conquest::followDead)) (was 0x02989c1dcd01d6da before each grave kept the tick it was filled in (Conquest::Mound::at)) (was 0xc807d2be8773e28b before a ruin's guards stood at their posts and its master behind a door (conquest_ruins.cpp), and a garrison shot at from afar answered (conquest_garrison.cpp)) (was 0x76010d09a598a565 before the great beasts knew no fear, men dug each of the dead a grave of his own (conquest_dead.cpp), and a place in the world was emptied of the long dead before the new men took theirs) (was 0xeaf22cc76ae55a84 before a bowman with a foe on him fought with his knife) (was 0x7b80bc673972b79d before old battlefields woke at night and deep water drowned the living, and 0xbb38f0dafa1eb537 before a garrison opened its doors only to a host it clearly outnumbers, and shut them on foes who come for them: docs/BALANCE.md, "Doors kept shut") (was 0xba424452fd9f2ee6 before men on foot ran, each with his own pace and wind, and arrows hurt a running man more: docs/GAME_DESIGN.md, "Running and Wind") (was 0x6d7e5bc475f0e0f6 before a man thrown by a blow lay winded, got up and went back to the fight; was 0x6e6125a289187f3d before men closed up to go through a gap, held a breach they were not ordered through and planned their way anew when they got nowhere (Unit::stallAt is hashed), and an arrow a shield catches stayed in it: docs/GAME_DESIGN.md, "A crowd at a gap") (was 0x63fc789e72eb4693 before men spread along a barrier and struck timber twice as hard, a barricade stood on its gateway's floor and let routes through, routes went round great boulders, no yard inside a castle's walls was shut off by its houses, and a garrison sent into the keep stayed there) (was 0x1c06bbb1fdb6aa8d before a second stack in a walled town was given posts of its own, not the first's) (was 0xb50e5978b26bf9e2 before a limb came off any size of body, from 8 overkill for a slash and 5 for a cleave, by dice of the dead man's own (world_death.cpp; docs/DEATH_AUDIT.md, "In 3D")) (was 0x3c48f7f2ad9eab83 before bowmen holding for friends, fliers left out and King of the Hill's fair set-out met in one tree) (was 0x444b279ebbfc3b46 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends")) (was 0x5b146f07f8274164 before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0x87233fef79597ff1 before red-tests met merge-master: on the fire option, the slopes and the 90 m engines, a file closing up at a gate's mouth (World::filing), a station ending a post (Unit::posted) and a flier on the wing passing over the works (World::worksTick); was 0x0abe295c607c6a0a before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the realms' riders and bowmen fight plain, dawn in a home town makes up no bottle, and a lord raises a squad with fire only for timber or engines: docs/BALANCE.md, "Fire is bought"); was 0x4120add920078e7e before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0xc5949f93c6f68007 before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xba3dc778b2f2a394 before the field plan: a posted line keeps its line (neighbours, reserve and wing horse help within a tether and go back), answers that help, a broken man cut down is helped, who last struck a man is kept for every man and hashed (Unit::struckBy), broken men fall back on their lord, the Rally waits half a minute: docs/BALANCE.md; was 0x5e582e7eca5ceb2a before the merge with endings-works: outworks that cost and lords who weigh them (iron-bound outer doors, a barrier on every causeway and every door's watchtowers manned at a place with outworks; men behind outworks counted four times in a lord's sums: docs/BALANCE.md, "Every battle ends; outworks that cost"); was 0x68ffe72d57d2b2a9 before the ground pass (docs/BALANCE.md, "Ground and the triangle": riders charge with the blade, braced foot stand to horse, the shield wall, pikes that guard, bowmen that fall back, woods and mud) and the ground set for a battle on the open field (Crow Hill, Crowfoot Wood, the Sump: Continent::setGround); was 0x8f2ad87574582261 before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0x3d46530d8119840f before the siege defence (outworks: a ditch, bank, palisade, abatis, watchtowers and ballistas at a fair share of the castles, nothing grown on them; light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0xb987561d5cdf29e6 before a train carried 8 stones, squads guarded the dwarves (Command::Guard), dwarves and wizards answered no calls, and a Molotov became burning ground with no blast (world_fire.cpp); was 0x3f9a7bf5e2cd4d4f before the river flag level met merge-master (the water bearing the dead, the tactics and land rules, the rolling boulder), and a castle's gate edge was walled either side of its gate when its houses are checked (Continent unsealCastle); was 0xb2275f698dc004db before Oakhaven Ford was made fair ground (the Aldwater straight there, the isle in the ford, a bridge up and down stream, the east bank the west's image: docs/GAME_DESIGN.md 4.1.4); was 0xa073c32d65908218 before a garrison stopped going out through its doors or a breach to a host of more than two to a man of its foot (world_keep.cpp, docs/BALANCE.md: sieges with a second act); was 0x09264d20d24b2bc2 before a stack beaten in a fight quit the field for its nearest town (Conquest::quitFields); was 0x7083ab8773372498 before the computer lords' stacks played the battle AI and planned to meet 90% of the men they face; earlier was 0x93d7265e70298ebd before the village levies shrank to eight men, on top of 0x44ac14cf0f2096ed before two-door castles, the battle AI and the balance pass were merged; earlier was 0x06e3d83a396ca376 before the balance pass: prices and the engines' pace, docs/BALANCE.md; earlier 0x85481f50cb9ff887 before a big group marched as a block in parallel lanes, with a frontage cap, and engines no longer set its pace; was 0xb6d38567ab9e3b8c before the central lake was redrawn as one smooth body with the rivers ending at its shore, on top of the merged melee, garrison and aiming changes; was 0x55aae7c458e0fb8e before the lakes became calm pebbles with one cove, rivers ended at their shores and the Heartmere lost its three rocks (docs/TERRAIN_AUDIT.md); was 0xf137a04f0fe52458 before a garrison at rest was stationed as one: bowmen on the walk at the embrasures, foot in ranks behind the gate, the rest behind them; was 0x6026df4dee138226 before master (the realm layout, the land painted as Myth's) was merged with the roads, lakes, water and underwater work; was 0x1307c679b04d87a8 before the home-land edge was felt in the fight (a man on land his side holds), a march could be given quicker than a man's pace (the Winged Sandals), and a lord with no hope of winning a town back went in to hold its banner up; was 0x21d6e65de67b519c before every realm was given the same share of the land (three walled towns and six villages drafted from its own country: docs/MAP.md); was 0x9fd766763f6404bf before the land was opened (walled towns and villages, the lords' seats moved: docs/MAP.md), the garrisons, the capitals' guard and pace, the realms' own country; was 0x4660436c60562524 before gates raised for giants: the lintel at least 5.8 m, neutral walls at least 8 m; was 0x2cd385e8e22a2982 before the roads (classes, junctions, bridges that meet the ground) and the lakes (natural shores, level river surfaces) were merged, with the castles' houses no longer walling their ramps off; was 0xebab373fbcb96054 before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall; was 0x901f7b381440612a before broken men who stand (cornered, or none near to run from) no longer being passed over by their foes; 0x617fc67865b3b931 before the men snapped to the millimetre where a blocked slot moved them, and the glade round ruins; was 0xd724054dae09f288 before roads laid to every castle's gate, the gates facing their roads, no town astride a road and a rule for towers; was 0xfa8f2c062fbfab2f before every gate's fields were hashed always and the keepers met and recalled men; was 0x45f28a2ecb24c218 before gates swung (three seconds, blocking) and garrisons kept them; was 0xcb1630541ad9f9db before the capitals courtyards moved beyond their inner baileys (step 3d) on top of one mode (step 3e); was 0xdc2856c0768135f5 before every man became a unit of the world at all times: no sleeping, no waking, the march the world's own steps)
    if (a != kGolden) std::printf("  conquest checksum: 0x%016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == kGolden);
}
