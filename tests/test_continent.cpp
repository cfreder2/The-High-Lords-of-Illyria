#include <cstdio>
#include <memory>

#include "illyria/sim/continent.h"
#include "illyria/sim/nav.h"
#include "illyria/sim/region.h"
#include "illyria/sim/scenario.h"
#include "test.h"

using namespace illyria::sim;

namespace {
constexpr uint64_t kSeed = 20261027;

const Continent& continent() {
    static const Continent c(kSeed);
    return c;
}
// A small window at Oakhaven Ford keeps the test fast.
std::shared_ptr<const Region> fordWindow() {
    static const auto region =
        std::make_shared<const Region>(Region::fromContinent(continent(), continent().crossings().front().pos, 128));
    return region;
}
}  // namespace

TEST(continent_rivers_run_downhill_to_the_sea) {
    for (const Continent::River& r : continent().rivers()) {
        CHECK(r.points.size() >= 2);
        for (size_t i = 0; i + 1 < r.points.size(); ++i) CHECK(r.points[i + 1].z <= r.points[i].z);
    }
    // The western sea, the eastern mountains.
    CHECK(continent().heightAt(Fixed::fromInt(44), Fixed::fromInt(1778)) < Fixed::zero());
    Fixed highest = Fixed::zero();
    for (int y = 222; y < Continent::kHeight; y += 111)
        highest = std::max(highest, continent().heightAt(Fixed::fromInt(Continent::kWidth - 133), Fixed::fromInt(y)));
    CHECK(highest > Continent::peakHeight(150));
}

TEST(continent_crossings_are_passable) {
    for (const Continent::Crossing& c : continent().crossings()) {
        const Ground g = continent().groundAt(c.pos.x, c.pos.y);
        if (g == Ground::DeepWater) std::printf("  %s (%d) is deep water\n", c.name.c_str(), static_cast<int>(c.kind));
        CHECK(g != Ground::DeepWater);
    }
    const Region& r = *fordWindow();
    // The window is centred on the ford, which is shallow enough to wade.
    const Fixed mid = Fixed::fromInt(128 * 4 / 2);
    CHECK(r.groundAt(mid, mid) != Ground::DeepWater);
    int wet = 0;
    for (Fixed w : r.waterSurfaces()) wet += w.raw != Region::kDryRaw;
    CHECK(wet > 100);
}

TEST(continent_window_is_deterministic_and_pinned) {
    const Region again = Region::fromContinent(continent(), continent().crossings().front().pos, 128);
    CHECK(again.checksum() == fordWindow()->checksum());
    // Every platform must generate exactly this world. (It holds a ruin: its
    // stones, floor, stair and stepped base come from the ruin's model, on levelled ground.)
    constexpr uint64_t kGolden = 0xed1be3784fd08e01;  // (was 0x1611fb46107f14c6 before ground was set for a battle on the open field west of the Ford (Crow Hill, Crowfoot Wood, the Sump: Continent::setGround), whose eastern wood and hill's end this window holds; was 0x2b93c1e6e2dd9083 before the siege defence (outworks: a ditch, bank, palisade, abatis, watchtowers and ballistas at a fair share of the castles, nothing grown on them; light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0xf05e81046d0c9052 before Oakhaven Ford was made fair ground (the Aldwater straight there, the isle in the ford, a bridge up and down stream, the east bank the west's image: docs/GAME_DESIGN.md 4.1.4); was 0x5f01a28f4f2a4b41 before the lakes became calm pebbles with one cove, rivers ended at their shores and the Heartmere lost its three rocks (docs/TERRAIN_AUDIT.md); was 0x710601d63dc9595c before every realm was given the same share of the land (three walled towns and six villages drafted from its own country: docs/MAP.md); was 0xa08d0a20c1545202 before the land was opened (walled towns and villages, the lords' seats moved: docs/MAP.md); was 0xd198797459ab51c0 before rocks and boulders stood in the water, on top of the raised gates, the roads and the lakes; was 0xcfc93f2b944829e5 before gates raised for giants: the lintel at least 5.8 m, neutral walls at least 8 m; was 0xa7d6a45fbe64f32b before the roads (classes, junctions, bridges that meet the ground) and the lakes (natural shores, level river surfaces) were merged, with the castles' houses no longer walling their ramps off; was 0xc99f5d588c1bbf5b before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall; was 0x3343cdcad97e5671 before the glade round ruins (nothing grows within 46 m); was 0x39dd9c7350e9e73c before roads laid to every castle's gate, the gates facing their roads, no town astride a road and a rule for towers)
    if (fordWindow()->checksum() != kGolden)
        std::printf("  continent window checksum: 0x%016llx\n", static_cast<unsigned long long>(fordWindow()->checksum()));
    CHECK(fordWindow()->checksum() == kGolden);
}

TEST(oakhaven_battle_is_deterministic_and_pinned) {
    const auto run = [](uint64_t seed) {
        const Replay r = scenarios::Oakhaven::replay(seed);
        World w(r.config);
        scenarios::Oakhaven::setup(w);
        runReplay(w, r, scenarios::Oakhaven::kTicks);
        int dead = 0;
        for (const Unit& u : w.units()) dead += !u.alive();
        CHECK(dead > 5);  // they actually meet
        return w.checksum();
    };
    const uint64_t a = run(1234);
    CHECK(a == run(1234));
    constexpr uint64_t kGolden = 0x4880596a937d5395;  // (was 0x590b338f2fde3fd9 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends")) (was 0x5aaf85e6d640449f before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0x516745f7ddc9d26b before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (Oakhaven's archers have no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0x6ef6bce7e6266676 before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0xa551f78a142cad67 before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xa56ed110575db92c before the merge with the field plan: the computer reads the field, posted men help the next squad, broken men run for their lord, Unit::struckBy is hashed) (was 0xf228eea1b336af04 before the merge with fire that spreads: world_fire.cpp, a bottle's pool grows from 1.5 m to 4.5 to 6 m, men get out of it and go back, a fireball lights the ground under it) (was 0xfc85f3bb0757ac44 before the merge with endings-works: a blast's and a stone's kills counted to the hand that threw or laid it (Unit::kills is hashed; no rank is earned by them: docs/BALANCE.md, "Every battle ends; outworks that cost"); was 0xd3b3481b3aa47354 before the ground pass (docs/BALANCE.md, "Ground and the triangle": riders charge with the blade, braced foot stand to horse, the shield wall, pikes that guard, bowmen that fall back, woods and mud) and the ground set for a battle on the open field (Crow Hill, Crowfoot Wood, the Sump: Continent::setGround), whose eastern wood and hill's end this window holds; was 0xffcd87cdc85b9eb8 before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0x5f04a1ef2c9be8f9 before the orders pass: men keep room, depth, the flank of a busy squad, braced foot, arrows led, aimed at the body and lofted over their own, the census by weight, the men stepping in turn; was 0x78ab2b785dd55552 before the river flag level met merge-master (the water bearing the dead, the tactics and land rules, the rolling boulder), and a castle's gate edge was walled either side of its gate when its houses are checked (Continent unsealCastle); was 0xce3199cdabe641ec before Oakhaven Ford was made fair ground (the Aldwater straight there, the isle in the ford, a bridge up and down stream, the east bank the west's image: docs/GAME_DESIGN.md 4.1.4); was 0xc82d1deae94ce481 before battle endings, the tactics pass (position, support stance, rally) and the Conquest seat and council rules were merged; earlier was 0xa433dc5c0960a849 before capitals and long towns were given a second gate in a side wall; was 0xded5b708887e9ed7 before the melee cap and wrap, the idle garrison's stations and the blast throwers' aim were merged; was 0x841cc1f3b77bf367 before a foe was struck by no more than his share of men at once (meleeCap), the rest wrapping him by free places on his ring (ringSlot) or taking another foe; was 0xba4c775d3b969690 before every realm was given the same share of the land (three walled towns and six villages drafted from its own country: docs/MAP.md); was 0xe9778f49da3937dc before the land was opened (walled towns and villages, the lords' seats moved: docs/MAP.md); was 0x8f6c6648f0c4c0e2 before rocks and boulders stood in the water (Region::waterRockAt: in lakes, rivers and the sea, some breaking the surface and solid, some just under it); was was 0xd50623761ef8d74b before the roads (classes, junctions, bridges that meet the ground) and the lakes (natural shores, level river surfaces) were merged, with the castles' houses no longer walling their ramps off; was 0xedd577b00cdc845c before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall; was 0x63757b655730c08f before roads laid to every castle's gate, the gates facing their roads, no town astride a road and a rule for towers; was 0x9aa2d45873d4c28f before every gate's fields were hashed always)
    if (a != kGolden) std::printf("  Oakhaven checksum: 0x%016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == kGolden);
}

TEST(continent_has_cities_castles_and_places_to_explore) {
    const Continent& c = continent();
    CHECK(c.cities().size() == 80);
    int capitals[Continent::kFactionCount] = {};
    for (const Continent::City& city : c.cities()) {
        if (city.capital) ++capitals[city.owner];
        else CHECK(city.owner == Continent::kNeutral);
        // On dry land, and at least 30 m from another city's walls.
        Fixed surface;
        CHECK(!c.waterSurface(city.pos.x, city.pos.y, surface));
        CHECK(c.heightAt(city.pos.x, city.pos.y) == city.pos.z);  // the levelled pad
        for (const Continent::City& other : c.cities())
            if (&other != &city) CHECK((other.pos - city.pos).flat().length() - other.radius - city.radius >= Fixed::fromInt(30));
    }
    for (int f = 0; f < Continent::kFactionCount; ++f) CHECK(capitals[f] == 1);
    int kinds[3] = {};
    for (const Continent::Site& s : c.sites()) {
        ++kinds[static_cast<int>(s.kind)];
        Fixed surface;
        CHECK(!c.waterSurface(s.pos.x, s.pos.y, surface));
    }
    CHECK(kinds[0] == 34 && kinds[1] == 4 && kinds[2] == 2);  // ruins, temples, sages
    constexpr uint64_t kGolden = 0xdb71255f40e17dd7;  // (was 0x9b99730465333506 before Oakhaven Ford was made fair ground (the Aldwater straight there, the isle in the ford, a bridge up and down stream, the east bank the west's image: docs/GAME_DESIGN.md 4.1.4); was 0x1767b50f5c8f81ab before the lakes became calm pebbles with one cove, rivers ended at their shores and the Heartmere lost its three rocks (docs/TERRAIN_AUDIT.md); was 0xc74f0f8904fbb5c8 before every realm was given the same share of the land (three walled towns and six villages drafted from its own country: docs/MAP.md); was 0xb1d368e873a52b14 before the land was opened (walled towns and villages, the lords' seats moved: docs/MAP.md); was 0xe77402f751ea576e before the roads (classes, junctions, bridges that meet the ground) and the lakes (natural shores, level river surfaces) were merged, with the castles' houses no longer walling their ramps off; was 0x84c2eca1f008d047 before roads of classes by traffic (a lane to four wide, `Polyline::widths` read by the ground and the drawing), clean junctions (no spurs or loops), bends round boulders, bridges with ramps to the ground and no bridge under a castle's wall; was 0x898fe2f7beec6015 before roads laid to every castle's gate, the gates facing their roads, no town astride a road and a rule for towers)
    if (c.checksum() != kGolden) std::printf("  continent checksum: 0x%016llx\n", static_cast<unsigned long long>(c.checksum()));
    CHECK(c.checksum() == kGolden);
}

TEST(battlefield_is_varied_not_open_grass) {
    // The full 1 km battlefield: ponds, fallen logs, groves and rock outcrops, not empty grass.
    static const Region r = Region::fromContinent(continent(), continent().crossings().front().pos, 256);
    // (where the drainage leaves the ground dry and gentle enough to hold one,
    // and clear of the towns, which on a map a third the size stand all
    // round the ford's open ground)
    CHECK(r.ponds().size() >= 1);
    int logs = 0, trees = 0, boulders = 0;
    for (const Obstacle& o : r.obstacles()) {
        logs += o.kind == Obstacle::Kind::Log;
        trees += o.kind == Obstacle::Kind::Oak || o.kind == Obstacle::Kind::Pine;
        boulders += o.kind == Obstacle::Kind::Boulder;
        CHECK(o.kind != Obstacle::Kind::Log || !o.solid);  // stepped over
    }
    std::printf("  %zu ponds, %d logs, %d trees, %d boulders\n", r.ponds().size(), logs, trees, boulders);
    // (A dozen towns' walls and pads stand in it too, on a map a third the size.)
    CHECK(logs > 100);
    CHECK(trees > 1500);
    CHECK(boulders > 200);
    // Every pond holds water.
    for (const Vec3& p : r.ponds()) {
        const Ground g = r.groundAt(p.x, p.y);
        CHECK(g == Ground::Shallows || g == Ground::DeepWater);
    }
}

TEST(landmarks_are_shaped_and_can_be_walked) {
    // The set pieces made by hand, and the gorges found where there is room.
    const Continent& c = continent();
    const Continent::Landmark *church = nullptr, *narrows = nullptr, *terraces = nullptr;
    int gorges = 0;
    for (const Continent::Landmark& lm : c.landmarks()) {
        if (lm.name == "Church Hill") church = &lm;
        if (lm.name == "The Narrows") narrows = &lm;
        if (lm.name == "The Terraces") terraces = &lm;
        gorges += lm.kind == Continent::Landmark::Kind::Gorge;
    }
    CHECK(church && narrows && terraces);
    // (Gorges found by search need room the 80 towns leave none of on this
    // map, a third the size it was: the Narrows may be the only one.)
    CHECK(gorges >= 1);
    if (!church || !narrows || !terraces) return;
    const auto local = [](const Region& rg, const Vec3& p) { return Vec3{p.x - rg.origin().x, p.y - rg.origin().y, Fixed::zero()}; };
    std::vector<Vec3> path;

    // Church Hill: its road climbs no steeper than 1 in 10 (a walk, not a
    // scramble), its top stands 40 m over the land with the church and a pond
    // on it, and from the foot of the road a soldier can walk up to the church.
    for (size_t i = 0; i + 1 < church->line.size(); ++i) {
        const Fixed run = (church->line[i + 1] - church->line[i]).flat().length(), rise = church->line[i + 1].z - church->line[i].z;
        CHECK(rise >= Fixed::zero() && rise <= run / 10 + Fixed::fromRatio(1, 20));
    }
    CHECK(church->buildings.size() >= 2);
    CHECK(c.heightAt(church->line.back().x, church->line.back().y) > church->centre.z + Fixed::fromInt(35));
    bool pond = false;
    for (const Continent::Area& lake : c.lakes()) {
        Fixed surface;
        if (lake.name == "Church Hill Pond") pond = c.waterSurface(lake.centre.x, lake.centre.y, surface);
    }
    CHECK(pond);
    {
        const Region rg = Region::fromContinent(c, church->centre, 256);
        const NavGrid nav(rg);
        CHECK(nav.findPath(local(rg, church->line.front()), local(rg, church->line.back()), path));
        CHECK(!nav.blocked(local(rg, church->line[church->line.size() / 2])));  // the road itself is open
    }

    // The Narrows: its floor, the road, lies in a cleft 15 m and more below the
    // tableland either side, and stays open end to end.
    {
        const Region rg = Region::fromContinent(c, narrows->centre, 256);
        const NavGrid nav(rg);
        const Vec3 mid = local(rg, narrows->centre), side{-narrows->axis.y, narrows->axis.x, Fixed::zero()};
        const Fixed floor = rg.terrain().heightAt(mid.x, mid.y);
        for (int s = -1; s <= 1; s += 2) {
            const Vec3 rim = mid + side * (narrows->floor * 2 + Fixed::fromInt(30)) * Fixed::fromInt(s);
            CHECK(rg.terrain().heightAt(rim.x, rim.y) > floor + Fixed::fromInt(15));
        }
        for (const Vec3& p : narrows->line)
            if ((p - narrows->centre).flat().length() < narrows->halfLength) CHECK(!nav.blocked(local(rg, p)));
        CHECK(nav.findPath(local(rg, narrows->line.front()), local(rg, narrows->line.back()), path));
    }

    // The Terraces: their top can be walked up to from the fields below.
    {
        const Region rg = Region::fromContinent(c, terraces->centre, 256);
        const NavGrid nav(rg);
        const Vec3 top = local(rg, terraces->centre), below = top + Vec3{terraces->radius + Fixed::fromInt(40), Fixed::zero(), Fixed::zero()};
        CHECK(rg.terrain().heightAt(top.x, top.y) > terraces->centre.z + Fixed::fromInt(12));
        CHECK(nav.findPath(below, top, path));
    }
}
