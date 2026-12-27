// Outworks (docs/MAP.md "Outworks", docs/GAME_DESIGN.md "Outworks and timber"): a fair share of the castles have a ditch,
// a bank with a palisade, abatis and watchtowers; the ditch bars horse and wheels and slows foot.
#include <algorithm>
#include <cstdio>

#include "illyria/sim/continent.h"
#include "illyria/sim/region.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
}  // namespace

// ---------------------------------------------------------------- in battle, at the skirmish's capital

#include <memory>

#include "illyria/game/battle.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace {
Fixed mm(int64_t v) { return Fixed::fromInt(v); }
const Continent::City& capital() { return illyria::game::capitalTown(continent()); }
std::shared_ptr<const Region> capitalGround() {
    static const auto r = std::make_shared<const Region>(Region::fromContinent(continent(), capital().pos, 256));
    return r;
}
World capitalWorld(uint64_t seed = 1) {
    WorldConfig c;
    c.seed = seed;
    c.region = capitalGround();
    return World(c);
}
// The outer ring's road door, its middle and the way out.
struct Door {
    size_t gate;
    Vec3 mid, out;
};
Door roadDoor(const World& w) {
    const size_t g = w.gateOfTown(capital().pos - w.region()->origin());
    const Gate& gt = w.region()->gates()[g];
    return {g, (gt.a + gt.b) * Fixed::fromRatio(1, 2), gt.out};
}
const Ditch& theDitch(const World& w) { return w.region()->ditches().front(); }
void runFor(World& w, int seconds, std::vector<Command> first = {}) {
    w.step(first);
    for (int t = 1; t < seconds * kTicksPerSecond; ++t) w.step({});
}
}  // namespace

TEST(outworks_in_battle_a_ditch_bars_horse_and_wheels_off_the_causeway_and_foot_cross_it_slowly) {
    World w = capitalWorld();
    CHECK(!w.region()->ditches().empty());
    CHECK(!w.works().empty());
    const Ditch& d = theDitch(w);
    const Door door = roadDoor(w);
    // Two places either side of the ditch, a quarter turn round from the door (off every causeway).
    const Vec3 side{-door.out.y, door.out.x, Fixed::zero()};
    const Vec3 outside = d.centre + side * (d.outer + mm(14)), inside = d.centre + side * (d.bankIn - mm(1));
    CHECK(!d.causeway(outside.x, outside.y));
    UnitStats horse = unitStats(UnitType::LightCavalry), foot = unitStats(UnitType::LightInfantry);
    horse.aggroRange = foot.aggroRange = Fixed::zero();
    Vec3 a = outside, b = outside + door.out * mm(4);
    a.z = w.groundHeight(a.x, a.y);
    b.z = w.groundHeight(b.x, b.y);
    const EntityId rider = w.spawnUnit(0, a, -side, horse), man = w.spawnUnit(0, b, -side, foot);
    int inDitch = 0;
    const std::vector<Command> go{{0, rider, Command::Type::Move, inside}, {0, man, Command::Type::Move, inside + door.out * mm(4)}};
    w.step(go);
    for (int t = 0; t < 40 * kTicksPerSecond; ++t) {
        w.step({});
        const Unit& r = *w.findUnit(rider);
        inDitch += w.region()->inDitch(r.pos.x, r.pos.y);
    }
    const Unit& r = *w.findUnit(rider);
    const Unit& f = *w.findUnit(man);
    const double rd = (r.pos - d.centre).flat().length().toDouble(), fd = (f.pos - d.centre).flat().length().toDouble();
    std::printf("  ditch %.0f-%.0f m: the rider ended %.0f m out (ticks in the cut %d), the foot %.0f m out\n", d.inner.toDouble(), d.outer.toDouble(), rd, inDitch, fd);
    CHECK(inDitch == 0);
    CHECK(fd < d.inner.toDouble());
}

TEST(outworks_in_battle_a_battered_gate_gets_a_barricade_behind_it_and_the_horseshoe_behind_that) {
    World w = capitalWorld(2);
    const Door door = roadDoor(w);
    w.keepGate(door.gate, 0, false);
    std::vector<const UnitStats*> stats;
    const UnitStats foot = unitStats(UnitType::HeavyInfantry);
    for (int i = 0; i < 18; ++i) stats.push_back(&foot);
    for (const World::GarrisonPost& p : w.garrisonPosts(door.gate, stats)) w.spawnUnit(0, p.pos, p.face, foot);
    // A foe at the doors; the doors battered to 70%.
    for (int i = 0; i < 4; ++i) {
        Vec3 p = door.mid + door.out * mm(30) + Vec3{mm(i * 2), Fixed::zero(), Fixed::zero()};
        p.z = w.groundHeight(p.x, p.y);
        UnitStats s = unitStats(UnitType::LightInfantry);
        s.aggroRange = Fixed::zero();
        w.spawnUnit(1, p, -door.out, s);
    }
    w.setGateHp(door.gate, w.region()->gates()[door.gate].maxHp * 7 / 10);
    runFor(w, 25);
    int barricade = -1;
    for (size_t i = 0; i < w.works().size(); ++i)
        if (w.works()[i].def.kind == Work::Kind::Barricade) barricade = static_cast<int>(i);
    CHECK(barricade >= 0);
    if (barricade < 0) return;
    const WorkState& b = w.works()[static_cast<size_t>(barricade)];
    std::printf("  barricade %d of %d hp, barring %d\n", b.hp, b.def.maxHp, b.barring);
    CHECK(b.barring);
    // Behind the doors: between them and the horseshoe.
    const Fixed depth = (door.mid - (b.def.a + b.def.b) * Fixed::fromRatio(1, 2)).flat().dot(door.out);
    CHECK(depth > mm(4) && depth < mm(9));
    // On the gateway's floor, not up on the wall's walk over it (it was drawn there, 10 m over the men who hacked at it).
    CHECK(abs(b.def.a.z - w.region()->gates()[door.gate].a.z) < Fixed::one() && abs(b.def.b.z - w.region()->gates()[door.gate].a.z) < Fixed::one());
    // The gate broken, a foe ordered in comes up against it and hacks at it.
    w.setGateHp(door.gate, 0);
    Vec3 p = door.mid + door.out * mm(6);
    p.z = w.groundHeight(p.x, p.y);
    const EntityId giant = w.spawnUnit(1, p, -door.out, unitStats(UnitType::Giants));
    const int before = b.hp;
    const Rampart& ring = w.region()->ramparts()[static_cast<size_t>(w.region()->gates()[door.gate].ring)];
    runFor(w, 15, {{1, giant, Command::Type::Move, door.mid - door.out * mm(20)}});
    // (Not through it: the way in is round by the other door, or through the barricade.)
    const bool in = Gate::inside(ring, w.findUnit(giant)->pos);
    std::printf("  a giant ordered through: %s\n", in ? "inside" : "kept out");
    CHECK(!in);
    // Foot ordered at it hack it down.
    std::vector<Command> hack;
    for (int i = 0; i < 6; ++i) {
        Vec3 q = door.mid + door.out * mm(8) + Vec3{mm(i - 3), Fixed::zero(), Fixed::zero()};
        q.z = w.groundHeight(q.x, q.y);
        Command c{1, w.spawnUnit(1, q, -door.out, unitStats(UnitType::LightInfantry)), Command::Type::AttackObject, (b.def.a + b.def.b) * Fixed::fromRatio(1, 2)};
        c.object = Command::Object::Work;
        c.objectIndex = barricade;
        hack.push_back(c);
    }
    w.step(hack);
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) {
        w.step({});
    }
    std::printf("  hacked at: the barricade %d -> %d\n", before, w.works()[static_cast<size_t>(barricade)].hp);
    CHECK(w.works()[static_cast<size_t>(barricade)].hp < before);
}

TEST(outworks_in_battle_a_column_at_a_barrier_spreads_along_it_and_strikes) {
    World w = capitalWorld(5);
    const Door door = roadDoor(w);
    for (size_t g = 0; g < w.gates().size(); ++g) w.keepGate(g, 0, false);
    int k = -1;
    for (size_t i = 0; i < w.works().size(); ++i) {
        const Work& d = w.works()[i].def;
        if (d.kind == Work::Kind::Barricade && w.works()[i].gate < 0 && ((d.a + d.b) * Fixed::fromRatio(1, 2) - door.mid).flat().length() < mm(40)) k = static_cast<int>(i);
    }
    CHECK(k >= 0);
    if (k < 0) return;
    const WorkState& bar = w.works()[static_cast<size_t>(k)];
    const Vec3 on = (bar.def.a + bar.def.b) * Fixed::fromRatio(1, 2), side{-door.out.y, door.out.x, Fixed::zero()};
    UnitStats foot = unitStats(UnitType::HeavyInfantry);
    foot.aggroRange = Fixed::zero();
    std::vector<EntityId> men;
    std::vector<Command> go;
    for (int i = 0; i < 24; ++i) {
        Vec3 p = on + door.out * mm(16 + i / 8 * 2) + side * mm(i % 8 * 2 - 7);
        p.z = w.groundHeight(p.x, p.y);
        men.push_back(w.spawnUnit(1, p, -door.out, foot));
        go.push_back({1, men.back(), Command::Type::Move, on - door.out * mm(12)});
    }
    w.step(go);
    int tick = 0, most = 0;
    for (; tick < 60 * kTicksPerSecond && bar.standing(); ++tick) {
        w.step({});
        int striking = 0;
        for (const EntityId id : men) striking += w.findUnit(id)->meleeCooldown > 0;
        most = std::max(most, striking);
    }
    std::printf("  the barrier fell to twenty-four at %d s, %d of them striking at once\n", tick / kTicksPerSecond, most);
    CHECK(most >= 12);  // (3 of the 24, and 51 s)
    CHECK(tick < 25 * kTicksPerSecond);
}

TEST(outworks_in_battle_men_sent_in_by_a_barricaded_breach_cut_their_way_through_it_and_do_not_march_round_the_castle) {
    World w = capitalWorld(7);
    const Door door = roadDoor(w);
    for (size_t g = 0; g < w.gates().size(); ++g) w.keepGate(g, 0, false);
    const Vec3 side{-door.out.y, door.out.x, Fixed::zero()};
    const auto on = [&](Vec3 p) {
        p.z = w.region()->gates()[door.gate].a.z;
        return p;
    };
    // Four of the garrison heap it up and are sent away.
    std::vector<Command> away;
    UnitStats foot = unitStats(UnitType::HeavyInfantry);
    for (int i = 0; i < 4; ++i) away.push_back({0, w.spawnUnit(0, on(door.mid - door.out * mm(9) + side * mm(i * 2 - 3)), door.out, foot), Command::Type::Move, on(door.mid - door.out * mm(60))});
    w.setGateHp(door.gate, w.region()->gates()[door.gate].maxHp * 7 / 10);
    runFor(w, 30);
    int bar = -1;
    for (size_t i = 0; i < w.works().size(); ++i)
        if (w.works()[i].gate == static_cast<int32_t>(door.gate)) bar = static_cast<int>(i);
    CHECK(bar >= 0);
    if (bar < 0) return;
    const WorkState& b = w.works()[static_cast<size_t>(bar)];
    CHECK(b.barring);
    runFor(w, 25, away);
    w.setGateHp(door.gate, 0);
    std::vector<EntityId> men;
    std::vector<Command> in;
    for (int i = 0; i < 12; ++i) {
        men.push_back(w.spawnUnit(1, on(door.mid + door.out * mm(12 + 2 * (i / 6)) + side * mm(i % 6 * 2 - 5)), -door.out, foot));
        in.push_back({1, men.back(), Command::Type::Move, on(door.mid - door.out * mm(20) + side * mm(i % 6 * 2 - 5))});
    }
    w.step(in);
    int fell = -1, strayed = 0;
    for (int t = 0; t < 60 * kTicksPerSecond; ++t) {
        w.step({});
        if (fell < 0 && !b.standing()) fell = t;
        if (fell < 0)
            for (const EntityId id : men) strayed = std::max(strayed, static_cast<int>(abs((w.findUnit(id)->pos - door.mid).flat().dot(side)).floorToInt()));
    }
    int through = 0;
    for (const EntityId id : men) through += (w.findUnit(id)->pos - door.mid).flat().dot(door.out) < -mm(9);
    std::printf("  a barricade of %d fell to twelve at %d s, none further than %d m aside; %d through at 60 s\n", b.def.maxHp, fell / kTicksPerSecond, strayed, through);
    CHECK(fell > 8 * kTicksPerSecond && fell < 45 * kTicksPerSecond);  // (157 s: three hacked and nine marched round the walls)
    CHECK(strayed < 15);
    CHECK(through >= 10);
}

TEST(outworks_in_battle_a_body_of_men_goes_through_a_gap_without_a_jam_and_by_the_gates_whole_breadth) {
    World w = capitalWorld(5);
    const Door door = roadDoor(w);
    for (size_t g = 0; g < w.gates().size(); ++g) {
        w.keepGate(g, 0, false);
        w.setGateHp(g, 0);
    }
    // (Nobody holds the barrier against them: they are its holder's.)
    const Vec3 side{-door.out.y, door.out.x, Fixed::zero()};
    UnitStats foot = unitStats(UnitType::HeavyInfantry);
    foot.aggroRange = Fixed::zero();
    // By the gateway's side a man stands where the stone is drawn, a body's breadth off it.
    Vec3 by = door.mid - door.out * mm(1) + side * mm(3);
    by.z = w.region()->gates()[door.gate].a.z;
    const EntityId man = w.spawnUnit(0, by, door.out, foot);
    w.step({});
    CHECK((w.findUnit(man)->pos - by).flat().length() < Fixed::fromRatio(1, 5));  // (thrust in to 1.3 m from the middle)
    const Vec3 home = door.mid - door.out * mm(45);
    std::vector<EntityId> men;
    std::vector<Command> go{{0, man, Command::Type::Move, home}};
    for (int i = 0; i < 72; ++i) {
        const Vec3 across = side * mm(i % 12 * 2 - 11);
        Vec3 p = door.mid + door.out * mm(42 + i / 12 * 2) + across;
        p.z = w.groundHeight(p.x, p.y);
        men.push_back(w.spawnUnit(0, p, -door.out, foot));
        go.push_back({0, men.back(), Command::Type::Move, door.mid - door.out * mm(34 - i / 12 * 2) + across});
    }
    const auto in = [&](EntityId id) { return (w.findUnit(id)->pos - door.mid).flat().dot(door.out) < -mm(2); };
    w.step(go);
    int tick = 0;
    long through = 0;
    for (; tick < 60 * kTicksPerSecond && through < 72; ++tick) {
        w.step({});
        through = std::count_if(men.begin(), men.end(), in);
    }
    std::printf("  %ld of seventy-two through the gate at %d s\n", through, tick / kTicksPerSecond);
    // (52 s: some hewed down the watchtower by the causeway to get past its corner. One alone from the back is 26 s about it.)
    CHECK(through == 72);
    CHECK(tick < 38 * kTicksPerSecond);
    long towers = 0;
    for (const WorkState& k : w.works()) towers += k.def.kind == Work::Kind::Watchtower && k.hp < k.def.maxHp;
    CHECK(towers == 0);
}

TEST(outworks_in_battle_a_garrisons_light_horse_sally_against_an_unguarded_engine) {
    // (was one world, the engine destroyed in it. The riders throw their oil and ride home when it is alight: whether the
    // fire finishes it is the dice, and the tactics lab moved them (the men's turn in a tick by the toss of a coin). In
    // that world the engine now stands with 10 hp of its 380. So four worlds: the sally goes out in each, and the engine
    // is destroyed in most and never left with a quarter of its strength.)
    int went = 0, destroyed = 0, most = 0;
    for (uint64_t seed = 4; seed < 8; ++seed) {
        World w = capitalWorld(seed);
        const Door door = roadDoor(w);
        w.keepGate(door.gate, 0, false);
        // A computer's garrison: its gates recall, its horse sally.
        for (size_t g = 0; g < w.gates().size(); ++g) w.keepGate(g, 0, false);
        for (size_t g = 0; g < w.gates().size(); ++g) w.setGateGarrisoned(g, true, true);
        std::vector<const UnitStats*> stats;
        const UnitStats lc = unitStats(UnitType::LightCavalry, true), foot = unitStats(UnitType::HeavyInfantry);  // (riders with the fire option: a bottle each)
        for (int i = 0; i < 6; ++i) stats.push_back(&lc);
        for (int i = 0; i < 12; ++i) stats.push_back(&foot);
        std::vector<EntityId> riders;
        const std::vector<World::GarrisonPost> posts = w.garrisonPosts(door.gate, stats);
        for (size_t i = 0; i < posts.size(); ++i) {
            const EntityId id = w.spawnUnit(0, posts[i].pos, posts[i].face, *stats[i]);
            if (i < 6) riders.push_back(id);
        }
        // (The tower engines are down: the horse are what is tried.)
        for (size_t i = 0; i < w.works().size(); ++i)
            if (w.works()[i].def.kind == Work::Kind::Engine) w.damageWork(i, 1000, w.works()[i].def.a, door.out, false);
        // An engine of the foe's 130 m before the road's door, alone.
        Vec3 p = door.mid + door.out * mm(130);
        p.z = w.groundHeight(p.x, p.y);
        UnitStats cat = unitStats(UnitType::Catapult);
        cat.ranged.autoRange = Fixed::zero();
        const EntityId engine = w.spawnUnit(1, p, -door.out, cat);
        int out = 0;
        for (int t = 0; t < 90 * kTicksPerSecond; ++t) {
            w.step({});
            for (const EntityId id : riders) out = std::max(out, static_cast<int>(w.findUnit(id)->sortie));
        }
        std::printf("  world %d: engine %s (%d hp of %d); the sortie went out: %d\n", static_cast<int>(seed), w.findUnit(engine)->alive() ? "standing" : "destroyed", w.findUnit(engine)->hp,
                    cat.maxHp, out);
        went += out >= 1, destroyed += !w.findUnit(engine)->alive(), most = std::max(most, std::max(0, w.findUnit(engine)->hp) * 100 / cat.maxHp);
    }
    CHECK(went == 4);
    CHECK(destroyed >= 2 && most < 25);
}

// The keep's last stand: the bailey's doors are opened and the garrison sent through them. (Not yet: that they all get in.
// Most still stop in the open doorway, as the first try's did: docs/BALANCE.md, "Not done". This pins what holds.)
TEST(outworks_in_battle_a_capitals_garrison_falls_back_to_the_keep_through_the_baileys_open_doors) {
    World w = capitalWorld(5);
    const Door door = roadDoor(w);
    for (size_t g = 0; g < w.gates().size(); ++g) w.keepGate(g, 0, false);
    for (size_t g = 0; g < w.gates().size(); ++g) w.setGateGarrisoned(g, true, true);
    std::vector<const UnitStats*> stats;
    const UnitStats foot = unitStats(UnitType::HeavyInfantry);
    for (int i = 0; i < 24; ++i) stats.push_back(&foot);
    std::vector<EntityId> mine;
    for (const World::GarrisonPost& p : w.garrisonPosts(door.gate, stats)) mine.push_back(w.spawnUnit(0, p.pos, p.face, foot));
    // The outer doors down, and a host in the outer ward.
    const Rampart& ward = w.region()->ramparts()[static_cast<size_t>(w.region()->gates()[door.gate].ring)];
    for (size_t g = 0; g < w.gates().size(); ++g)
        if (w.region()->gates()[g].ring == w.region()->gates()[door.gate].ring) w.setGateHp(g, 0);
    UnitStats foe = unitStats(UnitType::LightInfantry);
    foe.aggroRange = Fixed::zero();
    for (int i = 0; i < 60; ++i) {
        Vec3 p = door.mid - door.out * mm(14 + (i / 10) * 2) + Vec3{mm(i % 10 - 5) * 2, Fixed::zero(), Fixed::zero()};
        p.z = w.groundHeight(p.x, p.y);
        w.spawnUnit(1, p, door.out, foe);
    }
    size_t bailey = 0;
    for (size_t g = 0; g < w.gates().size(); ++g)
        if (w.region()->gates()[g].ring != w.region()->gates()[door.gate].ring && Gate::inside(ward, w.region()->ramparts()[static_cast<size_t>(w.region()->gates()[g].ring)].centre)) bailey = g;
    const Rampart& keep = w.region()->ramparts()[static_cast<size_t>(w.region()->gates()[bailey].ring)];
    runFor(w, 45);
    int in = 0, sent = 0, alive = 0;
    for (const EntityId id : mine) {
        const Unit& u = *w.findUnit(id);
        alive += u.alive();
        in += u.alive() && Gate::inside(keep, u.pos);
        sent += u.alive() && (Gate::inside(keep, u.pos) || (u.hasMoveTarget && Gate::inside(keep, u.moveTarget)));
    }
    std::printf("  %d of %d alive sent to the keep, %d in the bailey after 45 s; its doors %s\n", sent, alive, in, w.gates()[bailey].opened() ? "open" : "shut");
    CHECK(sent * 20 >= alive * 13);  // (of worlds 1 to 8, 16 to 18 of 24, before men ran and since)
    CHECK(w.gates()[bailey].opened());
}

TEST(outworks_every_door_of_a_fortified_place_has_two_watchtowers_and_a_barrier_and_a_seats_doors_an_engine_each) {
    for (const Continent::City& c : continent().cities()) {
        if (!c.fortified()) continue;
        const Continent::Castle::Ring& ring = c.castle.rings.front();
        const size_t nc = ring.corners.size();
        int doors = 0;
        for (const size_t e : {ring.gateEdge, ring.gateEdge2}) {
            if (e == Continent::Castle::Ring::kNoEdge) continue;
            ++doors;
            const Vec3 mid = (ring.corners[e] + ring.corners[(e + 1) % nc]) * Fixed::fromRatio(1, 2);
            const Vec3 out = (mid - c.pos).flat() / (mid - c.pos).flat().length();
            // On the door's way out, at the palisade's line: the barrier, across it; the towers either side of it on the bank.
            const Vec3 at = c.pos + out * (c.ditch.inner - Fixed::fromRatio(4, 5));
            int barriers = 0, towers = 0, engines = 0;
            for (const Work& w : c.works) {
                const Vec3 wm = (w.a + w.b) * Fixed::fromRatio(1, 2);
                if (w.kind == Work::Kind::Barricade && (wm - at).flat().length() < Fixed::fromInt(3)) {
                    ++barriers;
                    CHECK(w.maxHp == 600 && w.ring == 0);
                    CHECK((w.b - w.a).flat().length() >= Fixed::fromInt(12));  // (the causeway's ten metres, and the lap)
                }
                towers += w.kind == Work::Kind::Watchtower && (w.a - at).flat().length() < Fixed::fromInt(14);
                engines += w.kind == Work::Kind::Engine && (w.a - mid).flat().length() < ring.gateTowerAt() + Fixed::fromInt(2);
            }
            if (barriers != 1 || towers < 1) std::printf("  %s door %d: %d barriers, %d towers, %d engines\n", c.name.c_str(), doors, barriers, towers, engines);
            CHECK(barriers == 1);
            CHECK(towers >= 1 && towers <= 2);  // (two, but for a place where the bank is wet)
            if (c.capital && ring.gateEdge2 != Continent::Castle::Ring::kNoEdge) CHECK(engines >= 1);
        }
        CHECK(doors >= 1);
    }
}

TEST(outworks_in_battle_a_barrier_stops_a_foe_until_he_has_hacked_it_down_and_its_holders_men_pass) {
    World w = capitalWorld(5);
    const Door door = roadDoor(w);
    // The capital is side 0's: every door of its outer ring.
    for (size_t g = 0; g < w.region()->gates().size(); ++g)
        if (w.region()->gates()[g].ring == w.region()->gates()[door.gate].ring) w.keepGate(g, 0, false);
    // The barrier on the road door's causeway.
    int barrier = -1;
    for (size_t i = 0; i < w.works().size(); ++i) {
        const WorkState& k = w.works()[i];
        if (k.def.kind != Work::Kind::Barricade || k.gate >= 0) continue;
        if (((k.def.a + k.def.b) * Fixed::fromRatio(1, 2) - door.mid).flat().length() < Fixed::fromInt(40)) barrier = static_cast<int>(i);
    }
    CHECK(barrier >= 0);
    if (barrier < 0) return;
    CHECK(w.workHolder(static_cast<size_t>(barrier)) == 0);
    const Vec3 on = (w.works()[static_cast<size_t>(barrier)].def.a + w.works()[static_cast<size_t>(barrier)].def.b) * Fixed::fromRatio(1, 2);
    const Vec3 outside = on + door.out * mm(14), inside = on - door.out * mm(8);
    const auto ground = [&](Vec3 p) {
        p.z = w.groundHeight(p.x, p.y);
        return p;
    };
    UnitStats foot = unitStats(UnitType::HeavyInfantry);
    foot.aggroRange = Fixed::zero();
    // Its holder's man walks out through it; then six of the foe's sent in by the causeway are stopped at it.
    const Vec3 side{-door.out.y, door.out.x, Fixed::zero()};
    // How far out beyond the barrier's line a man is (negative: inside it), and how far off the causeway's middle.
    const auto beyond = [&](EntityId id) { return (w.findUnit(id)->pos - on).flat().dot(door.out); };
    const auto off = [&](EntityId id) { return abs((w.findUnit(id)->pos - on).flat().dot(side)); };
    const EntityId own = w.spawnUnit(0, ground(inside), door.out, foot);
    const std::vector<Command> out{{0, own, Command::Type::Move, ground(outside + side * mm(30))}};
    w.step(out);
    int passed = -1;
    for (int t = 0; t < 20 * kTicksPerSecond && passed < 0; ++t) {
        w.step({});
        if (beyond(own) > mm(3)) passed = t;
    }
    std::vector<EntityId> foes;
    std::vector<Command> go;
    for (int i = 0; i < 6; ++i) {
        foes.push_back(w.spawnUnit(1, ground(outside + side * mm(i - 3) + door.out * mm(4)), -door.out, foot));
        go.push_back({1, foes.back(), Command::Type::Move, ground(inside - door.out * mm(4))});
    }
    w.step(go);
    bool through = false;
    int tick = 0;
    // (Each takes a place of his own along the timber: they went in a column for the route's one point at it, 70 to 156 s.)
    for (; tick < 60 * kTicksPerSecond && w.works()[static_cast<size_t>(barrier)].standing(); ++tick) {
        w.step({});
        // (By the causeway: a man may climb the palisade beside it, slowly, as he always could.)
        for (const EntityId id : foes) through = through || (beyond(id) < -mm(1) && off(id) < mm(4));
    }
    std::printf("  the holder's man was through at %d s; the barrier (600) fell to six axes at %d s, no foe inside it before\n", passed / kTicksPerSecond, tick / kTicksPerSecond);
    CHECK(passed >= 0 && passed < 20 * kTicksPerSecond);
    CHECK(!through);
    CHECK(!w.works()[static_cast<size_t>(barrier)].standing());
    CHECK(tick > 10 * kTicksPerSecond);
    // Down, the way is open: they go in.
    for (int t = 0; t < 20 * kTicksPerSecond; ++t) w.step({});
    int in = 0;
    for (const EntityId id : foes) in += beyond(id) < -mm(1);
    CHECK(in >= 4);
}

TEST(outworks_in_battle_the_escorts_shield_bearers_close_up_before_an_engine_at_work_and_their_shields_lock) {
    // (The besieger's answer to the bows that reach his crews now: the mantlet. world_siege.cpp escortSpot.)
    World w = capitalWorld(7);
    const Door door = roadDoor(w);
    for (size_t g = 0; g < w.region()->gates().size(); ++g)
        if (w.region()->gates()[g].ring == w.region()->gates()[door.gate].ring) w.keepGate(g, 0, false);
    Vec3 at = door.mid + door.out * mm(80);
    at.z = w.groundHeight(at.x, at.y);
    const EntityId engine = w.spawnUnit(1, at, -door.out, unitStats(UnitType::Catapult));
    // A squad of heavy foot in double line standing 20 m behind it, given no order.
    const Vec3 side{-door.out.y, door.out.x, Fixed::zero()};
    std::vector<EntityId> foot;
    for (int i = 0; i < 12; ++i) {
        Vec3 p = at + door.out * mm(20 + (i / 6) * 2) + side * (mm(i % 6) * 3 / 2 - mm(4));
        p.z = w.groundHeight(p.x, p.y);
        foot.push_back(w.spawnUnit(1, p, -door.out, unitStats(UnitType::HeavyInfantry)));
        w.setSquad(foot.back(), 7, FormationKind::DoubleLine);
    }
    const Command batter{1, engine, Command::Type::AttackGate, door.mid};
    w.step(std::span(&batter, 1));
    // (Looked at while it is at work: the wall's ballista has it down in some 36 s.)
    for (int t = 0; t < 34 * kTicksPerSecond; ++t) w.step({});
    const Unit& e = *w.findUnit(engine);
    int before = 0, locked = 0;
    for (const EntityId id : foot) {
        const Unit& u = *w.findUnit(id);
        const Vec3 rel = (u.pos - e.pos).flat();
        const Fixed ahead = -rel.dot(door.out);  // (toward the door)
        if (!u.alive() || ahead <= Fixed::zero() || ahead > mm(3) || abs(rel.dot(side)) > mm(3)) continue;
        ++before;
        locked += w.shieldWall(u);
    }
    std::printf("  %d of 12 heavy foot within 3 m before the engine, %d of them with shields locked\n", before, locked);
    CHECK(w.battering(e));
    CHECK(before >= 3);
    CHECK(locked >= 2);
}
