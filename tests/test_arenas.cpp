// The battlefields with set pieces (game/src/arenas.cpp): each is dry where the hosts stand, its pieces can be reached, it is
// fought to blows from both sides, the pieces get used, and the same battle twice is the same world. And the sandbox: every
// power works on an arena, and its fields open on dry ground.
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>

#include "illyria/game/arena.h"
#include "illyria/game/battle.h"
#include "illyria/game/mode_sandbox.h"
#include "../game/native/playscript.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;

namespace {

std::unique_ptr<Battle> fight(int arena, uint64_t seed = 5) {
    SkirmishSetup s;
    s.budget = 300;
    s.arena = arena;
    return std::make_unique<Battle>(seed, Scenario::Field, s);
}
int alive(const Battle& b, sim::PlayerId side) {
    int n = 0;
    for (const sim::Unit& u : b.world().units()) n += u.alive() && u.owner == side;
    return n;
}
void run(Battle& b, double seconds) {
    b.beginBattle();
    for (double t = 0; t < seconds; t += 0.1) b.advance(0.1);
}

void playable(int arena) {
    const std::unique_ptr<Battle> b = fight(arena);
    const sim::World& w = b->world();
    CHECK(b->arena() == arena);
    for (const sim::Unit& u : w.units()) {
        const sim::Ground g = b->region().groundAt(u.pos.x, u.pos.y);
        CHECK(g != sim::Ground::DeepWater && g != sim::Ground::Shallows);
    }
    CHECK(w.traps().size() >= 4);
    for (const sim::Trap& t : w.traps()) {
        CHECK(t.ready());
        const sim::Vec3 l = t.lever();
        const sim::Ground g = b->region().groundAt(l.x, l.y);
        CHECK(g != sim::Ground::DeepWater && g != sim::Ground::Shallows);
    }
    const int us = alive(*b, 0), them = alive(*b, 1);
    CHECK(us > 40 && them > 40);
    b->beginBattle();
    b->chargeAll();
    run(*b, 75);
    int sprung = 0;
    for (const sim::Trap& t : w.traps()) sprung += !t.ready();
    std::printf("  %s: %d of %zu pieces used; %d of %d and %d of %d standing after 75 s\n", arenaInfo(arena).name, sprung, w.traps().size(), alive(*b, 0), us, alive(*b, 1), them);
    CHECK(alive(*b, 0) < us && alive(*b, 1) < them);  // (they met)
    if (sprung == 0) {  // (one battle in four comes to them later than that)
        run(*b, 75);
        for (const sim::Trap& t : w.traps()) sprung += !t.ready();
    }
    // (Some battles go by without: at the mill three in twelve, 2026-12-31. Then in the next one.)
    for (uint64_t seed = 6; sprung == 0 && seed < 9; ++seed) {
        const std::unique_ptr<Battle> again = fight(arena, seed);
        again->beginBattle();
        again->chargeAll();
        run(*again, 150);
        for (const sim::Trap& t : again->world().traps()) sprung += !t.ready();
    }
    CHECK(sprung > 0);  // (the computer, or the fight itself, used what stands there)
}

}  // namespace

TEST(arena_rockfall_pass_is_playable) { playable(1); }
TEST(arena_loggers_hill_is_playable) { playable(2); }
TEST(arena_powder_mill_is_playable) { playable(3); }
TEST(arena_standing_stones_is_playable) { playable(4); }
TEST(arena_drowned_road_is_playable) { playable(5); }
TEST(arena_giants_bowl_is_playable) { playable(6); }

TEST(an_arena_battle_is_the_same_battle_twice) {
    uint64_t sums[2];
    for (uint64_t& sum : sums) {
        const std::unique_ptr<Battle> b = fight(3, 9);
        b->beginBattle();
        b->chargeAll();
        run(*b, 30);
        sum = b->world().checksum();
    }
    CHECK(sums[0] == sums[1]);
}

TEST(every_power_of_the_sandbox_does_something) {
    const auto continent = std::make_shared<const sim::Continent>(Battle::kRegionSeed);
    for (const char* what : {"boulder", "logs", "meteor", "lightning", "whirlwind", "shove", "keg", "kegs", "rockslide", "logpile", "kegrack", "stone", "giant"}) {
        SandboxOptions o;
        o.arena = 4;
        o.centre = arenaCentre(*continent, 4);
        Battle b(3, o.centre, continent, 1500, arenaGround(4));
        SandboxMode& m = SandboxMode::start(b, o);
        const V3 at = b.zoneCentre() + V3{0, 30, 0};
        m.spawn(b, sim::UnitType::HeavyInfantry, 1, 24, at);
        const uint64_t before = b.world().checksum();
        CHECK(SandboxMode::cast(b, what, at, {1, 0, 0}));
        const size_t traps = b.world().traps().size(), things = b.world().projectiles().size();
        CHECK(b.world().checksum() != before || traps + things > 0);
        CHECK(!SandboxMode::cast(b, "nonsense", at, {1, 0, 0}));
        run(b, 1.5);
    }
}
