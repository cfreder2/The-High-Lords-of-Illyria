// The band and its heart (world_band.cpp, docs/ORDERS_PLAN.md): chasing that fades with the distance from the squad, strays
// who come back, an attack on a whole squad, bowmen who shoot on an advance, the run that is deaf to the enemy, and the split.
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;
using illyria::game::Battle;
using illyria::game::V3;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
Vec3 at(int64_t x, int64_t y) { return {m(x), m(y), Fixed::zero()}; }
void steps(World& w, int ticks) {
    for (int i = 0; i < ticks; ++i) w.step({});
}
UnitStats meek(UnitType type, int32_t hp) {
    UnitStats s = unitStats(type);
    s.melee.damage = 0;
    s.ranged = {};
    s.aggroRange = Fixed::zero();
    s.shield.blockChance = Fixed::zero();
    s.maxHp = hp;
    return s;
}
// A rank of n men, two metres apart, about `c`.
std::vector<EntityId> rank(World& w, PlayerId p, uint32_t squad, const Vec3& c, int n, const UnitStats& s) {
    std::vector<EntityId> ids;
    for (int i = 0; i < n; ++i) {
        ids.push_back(w.spawnUnit(p, c + Vec3{Fixed::zero(), m(2 * i - n + 1), Fixed::zero()}, p == 0 ? kEast : -kEast, s));
        w.setSquad(ids.back(), squad, FormationKind::Line);
    }
    return ids;
}
Command move(PlayerId p, EntityId id, const Vec3& to, uint32_t band = 0) {
    Command c{p, id, Command::Type::Move, to};
    c.band = band;
    return c;
}
double apart(const World& w, EntityId a, const Vec3& p) { return (w.findUnit(a)->pos - p).flat().length().toDouble(); }
}  // namespace

TEST(nobody_chases_a_foe_who_backs_away_out_of_sight_of_his_squad) {
    World w(WorldConfig{});
    const std::vector<EntityId> men = rank(w, 0, 1, at(0, 0), 6, unitStats(UnitType::LightInfantry));
    // He stands where they will go for him, and walks off (not broken) as fast as they come.
    const EntityId bait = w.spawnUnit(1, at(12, 0), kEast, meek(UnitType::LightInfantry, 100000));
    std::vector<Command> off{move(1, bait, at(300, 0))};
    off[0].force = true;
    off[0].speed = unitStats(UnitType::LightInfantry).moveSpeed * 3 / 4;
    // (Posted where they stand, as a squad is in play once its order is done. He does not take fright at their numbers and run.)
    for (EntityId id : men) off.push_back(move(0, id, w.findUnit(id)->pos));
    w.step(off);
    double farthest = 0;
    for (int t = 0; t < 60 * static_cast<int>(kTicksPerSecond); ++t) {
        w.step({});
        for (EntityId id : men) farthest = std::max(farthest, apart(w, id, at(0, 0)));
    }
    std::printf("  farthest any man went: %.0f m; at the end:", farthest);
    for (EntityId id : men) std::printf(" %.0f", apart(w, id, at(0, 0)));
    std::printf("\n");
    CHECK(farthest < 60.0);  // (the band's heart moves a little with them; the bait went 200 m and more)
    for (EntityId a : men)
        for (EntityId b : men) CHECK(apart(w, a, w.findUnit(b)->pos) < 32.0);  // together again
}

TEST(a_man_parted_from_his_squad_comes_back_to_it) {
    World w(WorldConfig{});
    const std::vector<EntityId> men = rank(w, 0, 1, at(0, 0), 6, unitStats(UnitType::LightInfantry));
    const EntityId stray = w.spawnUnit(0, at(70, 20), kEast, unitStats(UnitType::LightInfantry));
    w.setSquad(stray, 1, FormationKind::Line);
    // One of another squad stays where he is.
    const EntityId other = w.spawnUnit(0, at(70, -20), kEast, unitStats(UnitType::LightInfantry));
    w.setSquad(other, 2, FormationKind::Line);
    steps(w, 60 * kTicksPerSecond);
    std::printf("  the stray is %.0f m from his squad\n", apart(w, stray, at(0, 0)));
    CHECK(apart(w, stray, at(0, 0)) < 12.0);
    CHECK(apart(w, other, at(70, -20)) < 1.0);
    for (EntityId id : men) CHECK(apart(w, id, at(0, 0)) < 8.0);  // (he did not draw them out)
}

TEST(a_man_sent_off_alone_keeps_the_ground_he_was_sent_to) {
    World w(WorldConfig{});
    const std::vector<EntityId> men = rank(w, 0, 1, at(0, 0), 6, unitStats(UnitType::LightInfantry));
    w.step(std::vector<Command>{move(0, men[0], at(80, 0), 7)});
    steps(w, 60 * kTicksPerSecond);
    CHECK(apart(w, men[0], at(80, 0)) < 3.0);
}

TEST(an_attack_on_a_squad_spreads_over_its_men_and_ends_with_them) {
    World w(WorldConfig{});
    const std::vector<EntityId> men = rank(w, 0, 1, at(0, 0), 8, unitStats(UnitType::HeavyInfantry));
    const std::vector<EntityId> foes = rank(w, 1, 2, at(24, 0), 8, meek(UnitType::LightInfantry, 100));
    std::vector<Command> go;
    for (EntityId id : men) {
        Command c{0, id, Command::Type::AttackUnit, {}};
        c.targetUnit = foes[0];
        c.engage = true;
        c.band = 3;
        go.push_back(c);
    }
    w.step(go);
    std::set<EntityId> struck;
    int t = 0;
    const auto standing = [&] { return std::count_if(foes.begin(), foes.end(), [&](EntityId f) { return w.findUnit(f)->alive() && !w.findUnit(f)->routed; }); };
    for (; t < 90 * static_cast<int>(kTicksPerSecond) && standing() > 0; ++t) {
        w.step({});
        if (t < 12 * static_cast<int>(kTicksPerSecond))
            for (EntityId id : men)
                if (w.findUnit(id)->foe != kNoEntity) struck.insert(w.findUnit(id)->foe);
    }
    std::printf("  %zu of 8 fought in the first 12 s, all down after %.0f s\n", struck.size(), t / 30.0);
    CHECK(struck.size() >= 5);
    CHECK(standing() == 0);
    // The order is done with the squad (once those who ran and turned back are down too), and the ground is theirs to hold.
    const auto done = [&] { return standing() == 0 && std::all_of(men.begin(), men.end(), [&](EntityId id) { return !World::hasOrder(*w.findUnit(id)); }); };
    for (int k = 0; k < 90 * static_cast<int>(kTicksPerSecond) && !done(); ++k) w.step({});
    CHECK(done());
    steps(w, 20 * kTicksPerSecond);
    for (EntityId a : men) {
        CHECK(w.findUnit(a)->posted);
        for (EntityId o : men) CHECK(apart(w, a, w.findUnit(o)->pos) < 32.0);
    }
}

TEST(at_all_costs_is_after_that_one_man_past_all_the_rest) {
    World w(WorldConfig{});
    const EntityId hunter = w.spawnUnit(0, at(0, 0), kEast, unitStats(UnitType::HeavyInfantry));
    const std::vector<EntityId> screen = rank(w, 1, 2, at(15, 6), 3, meek(UnitType::LightInfantry, 1000));
    const EntityId mark = w.spawnUnit(1, at(40, 0), kEast, meek(UnitType::LightInfantry, 60));
    Command c{0, hunter, Command::Type::AttackUnit, {}};
    c.targetUnit = mark;
    w.step(std::vector<Command>{c});
    for (int t = 0; t < 40 * static_cast<int>(kTicksPerSecond) && w.findUnit(mark)->alive(); ++t) w.step({});
    CHECK(!w.findUnit(mark)->alive());
    for (EntityId id : screen) CHECK(w.findUnit(id)->hp == w.findUnit(id)->stats.maxHp);
}

TEST(bowmen_shoot_on_an_advance_and_still_arrive_and_not_when_told_to_go) {
    int arrows[2] = {};
    double took[2] = {};
    for (const int go : {0, 1}) {
        World w(WorldConfig{});
        const std::vector<EntityId> bows = rank(w, 0, 1, at(0, 0), 4, unitStats(UnitType::Archers));
        rank(w, 1, 2, at(70, 30), 6, meek(UnitType::HeavyInfantry, 100000));
        std::vector<Command> march;
        for (size_t i = 0; i < bows.size(); ++i) {
            march.push_back(move(0, bows[i], at(60, static_cast<int64_t>(i) * 2 - 3), 5));
            march.back().force = go == 1;
        }
        const int32_t before = w.findUnit(bows[0])->ammo;
        w.step(march);
        int t = 0;
        const auto there = [&] { return std::all_of(bows.begin(), bows.end(), [&](EntityId id) { return !w.findUnit(id)->hasMoveTarget; }); };
        size_t flying = 0;
        for (; t < 120 * static_cast<int>(kTicksPerSecond) && !there(); ++t) {
            w.step({});
            if (w.projectiles().size() > flying) arrows[go] += static_cast<int>(w.projectiles().size() - flying);
            flying = w.projectiles().size();
        }
        (void)before;
        took[go] = t / 30.0;
        CHECK(there());
    }
    std::printf("  advance: %d arrows, there in %.0f s; go: %d arrows, there in %.0f s\n", arrows[0], took[0], arrows[1], took[1]);
    CHECK(arrows[0] >= 4);
    CHECK(arrows[1] == 0);
    CHECK(took[1] < took[0]);
    CHECK(took[0] < took[1] * 3);  // (he shoots on the way, he does not stand there)
}

TEST(a_split_shares_every_kind_and_keeps_neighbours_together) {
    Battle b(42);
    std::vector<EntityId> mine;
    for (const Unit& u : b.world().units())
        if (u.owner == b.localSide() && u.alive()) mine.push_back(u.id);
    b.select(mine);
    const std::vector<EntityId> all = b.selectedAlive();
    const auto [one, two] = b.splitSelection();
    CHECK(one >= 0 && two >= 0 && one != two);
    std::map<int, int> kinds[2];
    std::set<EntityId> seen;
    size_t size[2] = {};
    int h = 0;
    for (const int slot : {one, two}) {
        CHECK(b.recallGroup(slot));
        for (EntityId id : b.selectedAlive()) {
            ++kinds[h][static_cast<int>(b.world().units()[id - 1].stats.type)];
            CHECK(seen.insert(id).second);  // nobody in both
        }
        size[h++] = b.selectedAlive().size();
    }
    std::printf("  %zu men: %zu and %zu\n", all.size(), size[0], size[1]);
    CHECK(seen.size() == all.size());
    CHECK(size[0] - size[1] + 1 <= 2);
    for (const auto& [kind, n] : kinds[0]) CHECK(std::abs(n - kinds[1][kind]) <= 1);
    // One half split again: its group gives way to its two halves, and one man cannot be split.
    CHECK(b.recallGroup(one));
    const auto [three, four] = b.splitSelection();
    CHECK(three >= 0 && four >= 0);
    b.select({all[0]});
    CHECK(b.splitSelection().first == -1);
}

TEST(after_a_real_fight_whoever_is_left_is_together_again) {
    // Two squads of foot, one sent at the other, men breaking and running on both sides; and a minute after it is over.
    int fights = 0, scattered = 0;
    double worst = 0;
    for (uint64_t seed = 1; seed <= 24; ++seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        const std::vector<EntityId> men = rank(w, 0, 1, at(0, 0), 12, unitStats(UnitType::LightInfantry));
        const std::vector<EntityId> foes = rank(w, 1, 2, at(40, 0), 10, unitStats(UnitType::LightInfantry));
        std::vector<Command> go;
        for (EntityId id : men) {
            Command c{0, id, Command::Type::AttackUnit, {}};
            c.targetUnit = foes[4];
            c.engage = true;
            c.band = 9;
            go.push_back(c);
        }
        w.step(go);
        steps(w, 150 * kTicksPerSecond);
        std::vector<EntityId> left;
        bool busy = false;
        for (EntityId id : men) {
            const Unit& u = *w.findUnit(id);
            if (!u.alive() || u.routed) continue;
            left.push_back(id);
            busy = busy || u.foe != kNoEntity || u.targetUnit != kNoEntity;
        }
        if (left.size() < 2 || busy) continue;
        ++fights;
        double far = 0;
        for (EntityId a : left)
            for (EntityId b : left) far = std::max(far, apart(w, a, w.findUnit(b)->pos));
        worst = std::max(worst, far);
        scattered += far > 30.0;
    }
    std::printf("  %d fights won, %d left scattered; the widest %.0f m across\n", fights, scattered, worst);
    CHECK(fights >= 8);
    CHECK(scattered == 0);
}
