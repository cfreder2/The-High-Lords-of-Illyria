// Fire on the ground (engine/sim/src/world_fire.cpp): a pool that grows unevenly and burns out from its middle, burnt
// ground, what the ground lets burn, scenery that burns, trees that fall and relight the ground, a wood that carries a
// fire, men who keep out of it, and a Conquest saved in mid-fire.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
Fixed r(int64_t n, int64_t d) { return Fixed::fromRatio(n, d); }

// What one pool did: its squares, how far its furthest and (over twelve directions) its nearest edge ran, how long it burned.
struct Shape {
    int cells = 0, peak = 0;
    double furthest = 0, nearest = 0, mean = 0;
    int ticks = 0;
};

Shape burnOut(World& w, const Vec3& at, bool draw = false) {
    Shape s;
    while (!w.fireCells().empty() && s.ticks < 120 * kTicksPerSecond) {
        w.step({});
        ++s.ticks;
        s.peak = std::max(s.peak, static_cast<int>(w.fireCells().size()));
    }
    double edge[12] = {};
    for (const BurntCell& b : w.burntGround()) {
        const Vec3 d = Vec3{m(b.x) + r(1, 2), m(b.y) + r(1, 2), {}} - at;
        const double len = d.flat().length().toDouble();
        ++s.cells;
        s.furthest = std::max(s.furthest, len);
        int best = 0;
        Fixed dot = -m(2);
        for (int k = 0; k < 12; ++k)
            if (const Fixed v = d.flat().dot(World::fireSpoke(k)); v > dot) dot = v, best = k;
        if (len > 0) edge[best] = std::max(edge[best], len);
    }
    s.nearest = 1e9;
    for (double e : edge) s.nearest = std::min(s.nearest, e), s.mean += e / 12;
    if (draw) {
        for (int y = 8; y >= -8; --y) {
            std::printf("    ");
            for (int x = -8; x <= 8; ++x) std::printf("%c", w.burntAt({at.x + m(x), at.y + m(y), {}}) ? '#' : '.');
            std::printf("\n");
        }
    }
    return s;
}

}  // namespace

TEST(a_pool_of_oil_starts_small_grows_ragged_to_fifteen_or_twenty_feet_and_burns_out_from_the_middle) {
    double least = 1e9, most = 0, life0 = 1e9, life1 = 0;
    int cells0 = 1 << 30, cells1 = 0;
    for (uint64_t seed = 1; seed <= 40; ++seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        const Vec3 at{m(0) + r(1, 2), m(0) + r(1, 2), m(0)};
        CHECK(w.lightFire(at) != 0);
        const int first = static_cast<int>(w.fireCells().size());
        CHECK(first >= 5 && first <= 9);  // 1.5 m at once: seven square metres
        const Shape s = burnOut(w, at, seed == 1);
        if (seed <= 3) std::printf("  seed %llu: %d squares (most alight at once %d), edge %.1f to %.1f m (mean %.1f), burned %.1f s\n", static_cast<unsigned long long>(seed), s.cells, s.peak, s.nearest, s.furthest, s.mean, s.ticks / 30.0);
        least = std::min(least, s.nearest), most = std::max(most, s.furthest);
        life0 = std::min(life0, s.ticks / 30.0), life1 = std::max(life1, s.ticks / 30.0);
        cells0 = std::min(cells0, s.cells), cells1 = std::max(cells1, s.cells);
        CHECK(s.furthest <= 6.01);          // no further than 20 feet
        CHECK(s.mean >= 4.0);               // about 15 to 20 feet all round
        CHECK(s.furthest - s.nearest >= 0.7);  // ragged, not round
        CHECK(w.fires().empty() && w.firePools().empty());
    }
    std::printf("  40 seeds: %d to %d squares, edge %.1f to %.1f m, burned %.1f to %.1f s\n", cells0, cells1, least, most, life0, life1);
}

namespace {

// The Illyria battle region and a place deep in its woods (forest for `deep` metres every way).
std::shared_ptr<const Region> woodland() {
    static const std::shared_ptr<const Region> region = std::make_shared<const Region>(Region::generateIllyria(20261027));
    return region;
}
// The four places deepest in its woods (forest for the most metres every way) with trees standing thick about them.
Vec3 deepWoods(const Region& rg, int nth) {
    static std::vector<std::pair<int64_t, Vec3>> spots;
    if (spots.empty()) {
        const int32_t n = rg.terrain().cells();
        for (int32_t y = 12; y < n - 12; y += 4)
            for (int32_t x = 12; x < n - 12; x += 4) {
                int64_t deep = 0;
                for (bool all = true; all && deep < 120; deep += 4)
                    for (int64_t k = -deep; k <= deep && all; k += 4)
                        all = rg.groundAt(m(x * 4 + k), m(y * 4 - deep)) == Ground::Forest && rg.groundAt(m(x * 4 + k), m(y * 4 + deep)) == Ground::Forest &&
                              rg.groundAt(m(x * 4 - deep), m(y * 4 + k)) == Ground::Forest && rg.groundAt(m(x * 4 + deep), m(y * 4 + k)) == Ground::Forest;
                if (deep < 40) continue;
                const Vec3 at{m(x * 4) + r(1, 2), m(y * 4) + r(1, 2), rg.terrain().heightAt(m(x * 4), m(y * 4))};
                int trees = 0;
                for (const Obstacle& o : rg.obstacles())
                    trees += (o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak) && (o.pos - at).flat().lengthSq() < m(25) * m(25);
                if (trees >= 24) spots.push_back({-deep, at});
            }
        std::stable_sort(spots.begin(), spots.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        // (Apart from one another.)
        std::vector<std::pair<int64_t, Vec3>> apart;
        for (const auto& sp : spots) {
            bool near = false;
            for (const auto& q : apart) near = near || (q.second - sp.second).flat().lengthSq() < m(80) * m(80);
            if (!near) apart.push_back(sp);
        }
        spots = apart;
        for (size_t k = 0; k < spots.size() && k < 4; ++k) std::printf("  wood %zu: forest %lld m every way\n", k, static_cast<long long>(-spots[k].first));
    }
    return spots.empty() ? Vec3{} : spots[static_cast<size_t>(nth) % std::min<size_t>(4, spots.size())].second;
}

struct WoodFire {
    int pools = 0, caught = 0, fell = 0, relit = 0, shrubs = 0, burnt = 0, peak = 0, ticks = 0;
    double reach = 0;
};
WoodFire burnWood(World& w, const Region& rg, const Vec3& at) {
    WoodFire f;
    const auto& obs = rg.obstacles();
    bool alight = true;
    while (alight && f.ticks < 30 * 60 * kTicksPerSecond) {
        w.step({});
        ++f.ticks;
        for (const FireEvent& e : w.fireEvents()) {
            f.pools += e.kind == FireEvent::Kind::Shatter || e.kind == FireEvent::Kind::Rekindle;
            f.relit += e.kind == FireEvent::Kind::Rekindle;
            f.fell += e.kind == FireEvent::Kind::Fall;
            if (e.kind == FireEvent::Kind::Catch) {
                const Obstacle::Kind k = obs[static_cast<size_t>(e.obstacle)].kind;
                f.caught += k == Obstacle::Kind::Pine || k == Obstacle::Kind::Oak;
                f.shrubs += k == Obstacle::Kind::Bush;
            }
        }
        f.peak = std::max(f.peak, static_cast<int>(w.fireCells().size()));
        alight = !w.fireCells().empty();
        for (const SceneryFire& s : w.sceneryFires()) alight = alight || s.state == SceneryFire::State::Burning || s.state == SceneryFire::State::Fallen;
    }
    f.burnt = static_cast<int>(w.burntGround().size());
    for (const BurntCell& b : w.burntGround()) f.reach = std::max(f.reach, (Vec3{m(b.x), m(b.y), {}} - at).flat().length().toDouble());
    return f;
}

}  // namespace

TEST(a_wood_can_carry_a_fire_and_it_ends) {
    const auto rg = woodland();
    std::vector<double> reach;
    std::vector<int> pools, secs, burnt;
    int relit = 0, fell = 0, peak = 0;
    for (uint64_t seed = 1; seed <= 40; ++seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        cfg.region = rg;
        World w(cfg);
        const Vec3 at = deepWoods(*rg, static_cast<int>(seed % 4));
        CHECK(at.x > Fixed::zero());
        // (The bottle with its pool's share of fire: the one that counts as a pool here.)
        CHECK(w.lightFire(at) != 0);
        WoodFire f = burnWood(w, *rg, at);
        f.pools += 1;
        reach.push_back(f.reach), pools.push_back(f.pools), secs.push_back(f.ticks / kTicksPerSecond), burnt.push_back(f.burnt);
        relit += f.relit, fell += f.fell, peak = std::max(peak, f.peak);
        if (seed <= 6) std::printf("  seed %llu: %d pools, %d trees caught, %d fell, %d relit the ground, %d shrubs; %d m2 burnt, %.0f m from the bottle, %d s, %d squares alight at most\n", static_cast<unsigned long long>(seed), f.pools, f.caught, f.fell, f.relit, f.shrubs, f.burnt, f.reach, f.ticks / 30, f.peak);
        CHECK(w.fireCells().empty());  // it ends
    }
    std::sort(reach.begin(), reach.end()), std::sort(pools.begin(), pools.end()), std::sort(secs.begin(), secs.end()), std::sort(burnt.begin(), burnt.end());
    int alone = 0;
    for (const int p : pools) alone += p == 1;
    std::printf("  %d of 40 went no further than the bottle's own pool\n", alone);
    std::printf("  travel by tenths:");
    for (int k = 0; k < 40; k += 4) std::printf(" %.0f", reach[static_cast<size_t>(k)]);
    std::printf(" .. %.0f %.0f %.0f\n", reach[37], reach[38], reach[39]);
    std::printf("  40 fires in a wood: travelled %.0f m (median), %.0f m (worst); pools %d median, %d worst; burnt %d m2 median, %d worst; burned %d s median, %d worst; %d of %d fallen trees relit the ground (%.0f%%); %d squares alight at most\n",
                reach[20], reach[39], pools[20], pools[39], burnt[20], burnt[39], secs[20], secs[39], relit, fell, 100.0 * relit / std::max(1, fell), peak);
}

namespace {

const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;
constexpr int32_t kCells = 64;  // 256 m of test ground

// A test ground whose kind at each 4 m cell is `kind(cx, cy)`, level or with `rise` metres of height a cell eastward.
template <typename Kind>
std::shared_ptr<const Region> groundOf(Kind&& kind, Fixed rise = {}) {
    std::vector<Ground> cells(static_cast<size_t>(kCells) * kCells);
    for (int32_t y = 0; y < kCells; ++y)
        for (int32_t x = 0; x < kCells; ++x) cells[static_cast<size_t>(y) * kCells + x] = kind(x, y);
    std::vector<Fixed> heights;
    if (rise != Fixed::zero())
        for (int32_t y = 0; y <= kCells; ++y)
            for (int32_t x = 0; x <= kCells; ++x) heights.push_back(rise * x);
    return std::make_shared<const Region>(Region::fromGround(kCells, cells, heights));
}
World worldOn(std::shared_ptr<const Region> rg, uint64_t seed = 1) {
    WorldConfig cfg;
    cfg.seed = seed;
    cfg.region = std::move(rg);
    return World(cfg);
}
const Vec3 kMid{m(128) + r(1, 2), m(128) + r(1, 2), {}};

// A man who stands where he is put and does nothing of himself.
UnitStats dummy(UnitType type) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.ranged = {};
    s.melee.damage = 0;
    s.shield.blockChance = Fixed::zero();
    s.satchels = {};
    return s;
}
int count(const World& w, FireEvent::Kind kind) {
    int n = 0;
    for (const FireEvent& e : w.fireEvents()) n += e.kind == kind;
    return n;
}
bool isTree(const Obstacle& o) { return o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak; }
// The obstacle of a kind nearest a place (-1: none within `reach`).
template <typename Is>
int32_t nearest(const Region& rg, const Vec3& at, Fixed reach, Is&& is) {
    int32_t best = -1;
    Fixed d2 = reach * reach;
    for (size_t k = 0; k < rg.obstacles().size(); ++k) {
        const Obstacle& o = rg.obstacles()[k];
        if (!is(o) || (o.pos - at).flat().lengthSq() >= d2) continue;
        d2 = (o.pos - at).flat().lengthSq();
        best = static_cast<int32_t>(k);
    }
    return best;
}

}  // namespace

TEST(fire_does_not_enter_water_swamp_mud_rock_sand_or_a_road_and_does_not_jump_them) {
    for (const Ground g : {Ground::Road, Ground::Shallows, Ground::DeepWater, Ground::Swamp, Ground::Mud, Ground::Rock, Ground::Sand, Ground::Bridge}) {
        // A strip of it 4 m wide, its near edge 3 m east of the bottle; grass on both sides.
        World w = worldOn(groundOf([&](int32_t x, int32_t) { return x == 33 ? g : Ground::Plains; }), 5);
        const Vec3 at{m(129), m(128) + r(1, 2), {}};
        CHECK(w.lightFire(at) != 0);
        burnOut(w, at);
        int west = 0, on = 0, beyond = 0;
        for (const BurntCell& b : w.burntGround()) west += b.x < 132, on += b.x >= 132 && b.x < 136, beyond += b.x >= 136;
        if (g == Ground::Road) std::printf("  a road 3 m from the bottle: %d squares burnt on the near side, %d on it, %d beyond\n", west, on, beyond);
        CHECK(west > 30 && on == 0 && beyond == 0);
    }
    // A bottle that breaks on bare ground: the oil burns where it lies and goes nowhere. A fireball there lights nothing.
    for (const Ground g : {Ground::Road, Ground::Swamp, Ground::Mud, Ground::Rock, Ground::Sand}) {
        World w = worldOn(groundOf([&](int32_t, int32_t) { return g; }), 5);
        CHECK(w.lightFire(kMid) != 0);
        const Shape s = burnOut(w, kMid);
        CHECK(s.cells >= 5 && s.cells <= 9 && s.furthest <= 1.6 && s.ticks <= 13 * kTicksPerSecond);
        CHECK(!w.canBurn(kMid + Vec3{m(10), {}, {}}));
    }
}

TEST(burnt_ground_does_not_burn_again) {
    World w(WorldConfig{});
    const Vec3 at{r(1, 2), r(1, 2), {}};
    w.lightFire(at);
    burnOut(w, at);
    const size_t once = w.burntGround().size();
    CHECK(once > 60 && !w.canBurn(at));
    // A second bottle on the black: its oil burns where it lies and spreads nowhere; nothing more is burnt.
    CHECK(w.lightFire(at) != 0);
    const size_t splash = w.fireCells().size();
    bool again = true;
    for (const FireCell& c : w.fireCells()) again = again && c.again;
    int ticks = 0, most = 0;
    while (!w.fireCells().empty() && ticks < 60 * kTicksPerSecond) w.step({}), ++ticks, most = std::max(most, static_cast<int>(w.fireCells().size()));
    std::printf("  a second bottle on burnt ground: %zu squares of oil, never more than %d, out in %.1f s; burnt ground %zu before, %zu after\n", splash, most, ticks / 30.0, once, w.burntGround().size());
    CHECK(again && splash <= 9 && most == static_cast<int>(splash) && ticks <= 13 * kTicksPerSecond);
    CHECK(w.burntGround().size() == once);
    // A third beside it, 6 m off: its fire takes the grass and keeps out of the black.
    w.lightFire(at + Vec3{m(6), {}, {}});
    while (!w.fireCells().empty()) w.step({});
    const size_t more = w.burntGround().size() - once;
    std::printf("  a bottle 6 m from the first: %zu squares more (a whole pool is %zu)\n", more, once);
    CHECK(more > 20 && more < once);
}

TEST(a_man_where_the_bottle_breaks_walks_out_of_the_fire_and_lives) {
    for (const UnitType type : {UnitType::LightInfantry, UnitType::HeavyInfantry, UnitType::Archers, UnitType::HeavyCavalry}) {
        int worst = 0, dead = 0;
        double secs = 0;
        for (uint64_t seed = 1; seed <= 10; ++seed) {
            WorldConfig cfg;
            cfg.seed = seed;
            World w(cfg);
            const EntityId man = w.spawnUnit(0, {r(1, 2), r(1, 2), {}}, kEast, unitStats(type));
            w.lightFire({r(1, 2), r(1, 2), {}});
            int in = 0;
            for (int t = 0; t < 35 * kTicksPerSecond; ++t) {
                w.step({});
                in += w.inFire(w.findUnit(man)->pos);
            }
            worst = std::max(worst, unitStats(type).maxHp - std::max(0, w.findUnit(man)->hp));
            dead += !w.findUnit(man)->alive();
            secs += in / 30.0 / 10;
        }
        std::printf("  %s (%d hp) at the middle of a pool: in it %.1f s, loses %d hp at worst over 10 seeds, %d dead\n", type == UnitType::LightInfantry ? "light foot" : type == UnitType::HeavyInfantry ? "heavy foot" : type == UnitType::Archers ? "a bowman" : "heavy horse", unitStats(type).maxHp, secs, worst, dead);
        CHECK(dead == 0 && worst > 0 && worst * 10 <= unitStats(type).maxHp * 7);
    }
}

TEST(men_with_no_order_go_round_a_fire_and_a_routed_man_does_not_run_through_it) {
    // A foe 16 m east of a man, a pool between them: he goes round it to the foe and is not burned.
    {
        World w(WorldConfig{});
        UnitStats keen = unitStats(UnitType::LightInfantry);
        keen.aggroRange = m(40);
        keen.moraleShockPct = 0;
        w.lightFire({r(1, 2), r(1, 2), {}});
        for (int t = 0; t < 10 * kTicksPerSecond; ++t) w.step({});
        const EntityId man = w.spawnUnit(0, {m(-9), r(1, 2), {}}, kEast, keen);
        const EntityId foe = w.spawnUnit(1, {m(9), r(1, 2), {}}, kWest, dummy(UnitType::HeavyInfantry));
        int reached = -1, inFire = 0;
        for (int t = 0; t < 40 * kTicksPerSecond && reached < 0; ++t) {
            w.step({});
            inFire += w.inFire(w.findUnit(man)->pos);
            if (w.findUnit(foe)->hp < w.findUnit(foe)->stats.maxHp) reached = t;
        }
        std::printf("  round the fire to a foe 18 m off: his first blow at %.1f s, %d ticks in the fire, %d hp lost\n", reached / 30.0, inFire, keen.maxHp - w.findUnit(man)->hp);
        CHECK(reached > 0 && inFire == 0 && w.findUnit(man)->hp == keen.maxHp);
    }
    // A broken man with a foe behind him and the fire before him: he runs, round it.
    {
        World w(WorldConfig{});
        const EntityId man = w.spawnUnit(0, {m(-9), r(1, 2), {}}, kEast, unitStats(UnitType::LightInfantry));
        w.spawnUnit(1, {m(-13), r(1, 2), {}}, kEast, dummy(UnitType::HeavyInfantry));
        w.lightFire({r(1, 2), r(1, 2), {}});
        for (int t = 0; t < 3 * kTicksPerSecond; ++t) w.step({});
        w.shakeMorale(const_cast<Unit&>(*w.findUnit(man)), 5000);
        int inFire = 0, ran = 0;
        for (int t = 0; t < 12 * kTicksPerSecond; ++t) {
            w.step({});
            inFire += w.inFire(w.findUnit(man)->pos);
            ran += w.findUnit(man)->routed;
        }
        const Vec3 end = w.findUnit(man)->pos;
        std::printf("  a routed man, the fire in his way: %d ticks in it, %d hp lost, ended %.0f m from where he broke\n", inFire, unitStats(UnitType::LightInfantry).maxHp - w.findUnit(man)->hp, (end - Vec3{m(-9), r(1, 2), {}}).flat().length().toDouble());
        CHECK(ran > 0 && inFire == 0 && w.findUnit(man)->hp == unitStats(UnitType::LightInfantry).maxHp);
        CHECK((end - Vec3{m(-9), r(1, 2), {}}).flat().length() > m(4));  // he did run
    }
}

TEST(a_march_is_planned_round_burning_ground_and_one_ordered_into_it_goes_in) {
    const auto rg = groundOf([](int32_t, int32_t) { return Ground::Plains; });
    UnitStats walker = dummy(UnitType::HeavyInfantry);
    walker.moraleShockPct = 0;
    int ticks[4] = {}, lost[4] = {};
    // 0: no fire. 1: a pool burning across the way before the order. 2: the bottle breaks in his way after he has set out. 3: ordered to its middle.
    for (int k = 0; k < 4; ++k) {
        World w = worldOn(rg, 3);
        const EntityId man = w.spawnUnit(1, kMid - Vec3{m(k == 3 ? 12 : 30), {}, {}}, kEast, walker);
        if (k == 1 || k == 3) {
            w.lightFire(kMid);
            for (int t = 0; t < (k == 3 ? 3 : 6) * kTicksPerSecond; ++t) w.step({});
        }
        const Command go{1, man, Command::Type::Move, k == 3 ? kMid - Vec3{m(1), {}, {}} : kMid + Vec3{m(30), {}, {}}};
        w.step(std::span(&go, 1));
        if (k == 2) {
            for (int t = 0; t < 4 * kTicksPerSecond; ++t) w.step({});
            w.lightFire(kMid);
        }
        while (w.findUnit(man)->hasMoveTarget && ticks[k] < 90 * kTicksPerSecond) w.step({}), ++ticks[k];
        lost[k] = walker.maxHp - w.findUnit(man)->hp;
    }
    std::printf("  60 m: open ground %.1f s; a pool across the way %.1f s and %d hp; lit in his way as he marched %.1f s and %d hp; ordered into its middle %d hp\n", ticks[0] / 30.0, ticks[1] / 30.0,
                lost[1], ticks[2] / 30.0, lost[2], lost[3]);
    CHECK(lost[0] == 0 && lost[1] == 0 && lost[2] == 0);
    CHECK(ticks[1] > ticks[0] && ticks[1] < ticks[0] * 3 / 2);  // round it: a little longer, not through it at half pace
    CHECK(lost[3] > 0);                                       // the player's order is obeyed
}

TEST(shrubs_burn_away_logs_char_and_trees_catch_burn_and_fall) {
    const auto rg = woodland();
    const Vec3 wood = deepWoods(*rg, 0);
    const int32_t tree = nearest(*rg, wood, m(40), isTree);
    CHECK(tree >= 0);
    const Obstacle& o = rg->obstacles()[static_cast<size_t>(tree)];
    World w = worldOn(rg, 2);
    // A bottle at its foot.
    w.lightFire(o.pos + Vec3{Fixed::one(), {}, {}});
    CHECK(count(w, FireEvent::Kind::Shatter) == 1 && count(w, FireEvent::Kind::Catch) >= 1);
    const SceneryFire* s = w.sceneryFire(static_cast<size_t>(tree));
    CHECK(s != nullptr);
    if (!s) return;
    CHECK(s->state == SceneryFire::State::Burning);
    CHECK(s->falls - s->lit >= 15 * kTicksPerSecond && s->falls - s->lit <= 30 * kTicksPerSecond);
    CHECK(abs(s->dir.length() - Fixed::one()) < r(1, 100));
    const int32_t falls = s->falls, out = s->out;
    int fellAt = -1, shrubs = 0, shrubsGone = 0, logs = 0;
    for (int t = 0; t < 70 * kTicksPerSecond; ++t) {
        w.step({});
        for (const FireEvent& e : w.fireEvents()) {
            if (e.kind == FireEvent::Kind::Fall && e.obstacle == tree) fellAt = static_cast<int>(w.tick()) - 1;
            shrubsGone += e.kind == FireEvent::Kind::Gone;
            if (e.kind == FireEvent::Kind::Catch) {
                shrubs += rg->obstacles()[static_cast<size_t>(e.obstacle)].kind == Obstacle::Kind::Bush;
                logs += rg->obstacles()[static_cast<size_t>(e.obstacle)].kind == Obstacle::Kind::Log;
            }
        }
        const SceneryFire::State st = w.sceneryFire(static_cast<size_t>(tree))->state;
        const int32_t now = static_cast<int32_t>(w.tick()) - 1;  // (the tick just stepped)
        CHECK(st == (now < falls ? SceneryFire::State::Burning : now < out ? SceneryFire::State::Fallen : SceneryFire::State::Out));
    }
    std::printf("  a tree %.1f m tall caught at once, fell at %.1f s, its trunk out at %.1f s; %d shrubs caught, %d burnt away; %d logs\n", o.height.toDouble(), fellAt / 30.0, out / 30.0, shrubs, shrubsGone, logs);
    CHECK(fellAt == falls);
    for (const SceneryFire& sf : w.sceneryFires()) {
        const Obstacle::Kind k = rg->obstacles()[sf.obstacle].kind;
        if (sf.lit + 40 * kTicksPerSecond > static_cast<int32_t>(w.tick())) continue;  // (caught late, from a second pool: still about it)
        CHECK(sf.state == (k == Obstacle::Kind::Bush ? SceneryFire::State::Gone : SceneryFire::State::Out));
        if (k == Obstacle::Kind::Bush) CHECK(sf.falls - sf.lit >= 4 * kTicksPerSecond && sf.falls - sf.lit <= 8 * kTicksPerSecond);
    }
}

TEST(a_falling_tree_hurts_the_man_it_lands_on_and_no_one_else) {
    const auto rg = woodland();
    const int32_t tree = nearest(*rg, deepWoods(*rg, 1), m(40), isTree);
    const Obstacle& o = rg->obstacles()[static_cast<size_t>(tree)];
    for (uint64_t seed = 1; seed <= 6; ++seed) {
        World w = worldOn(rg, seed);
        w.igniteObstacle(static_cast<size_t>(tree));
        const Vec3 dir = w.sceneryFire(static_cast<size_t>(tree))->dir;
        const EntityId under = w.spawnUnit(0, o.pos + dir * (o.height / 2), kEast, dummy(UnitType::HeavyInfantry));
        const EntityId beside = w.spawnUnit(0, o.pos + dir * (o.height / 2) + Vec3{-dir.y, dir.x, {}} * m(3), kEast, dummy(UnitType::HeavyInfantry));
        const EntityId behind = w.spawnUnit(0, o.pos - dir * m(3), kEast, dummy(UnitType::HeavyInfantry));
        int crushed = 0;
        bool rekindled = false;
        // (was 31 s: the tree came down the tick it fell. Now it takes up to 2.5 s to come down, and lands then.)
        for (int t = 0; t < 34 * kTicksPerSecond; ++t) {
            w.step({});
            for (const FireEvent& e : w.fireEvents()) crushed += e.kind == FireEvent::Kind::Crush && e.unit == under, rekindled = rekindled || e.kind == FireEvent::Kind::Rekindle;
        }
        const int full = unitStats(UnitType::HeavyInfantry).maxHp;
        const SceneryFire& sf = *w.sceneryFire(static_cast<size_t>(tree));
        std::printf("  seed %d: under a falling tree %d hp lost; 3 m to its side %d; behind it %d; it came down at %.0f degrees from upright%s\n", static_cast<int>(seed), full - w.findUnit(under)->hp,
                    full - w.findUnit(beside)->hp, full - w.findUnit(behind)->hp, sf.lean.toDouble() * 57.2958, sf.leansOn >= 0 ? ", hung on a tree beside it" : "");
        CHECK(sf.stage == 2);
        // (was: always crushed once. A tree that hangs on its neighbour passes over his head, several metres up.)
        if (sf.leansOn != -1) {
            CHECK(crushed == 0);
            continue;
        }
        CHECK(crushed == 1);
        if (!rekindled) CHECK(w.findUnit(under)->hp == full - 80);  // (was 40: the owner, 2026-12-30; and what the fire it lit then did to him is another matter)
        else CHECK(w.findUnit(under)->hp <= full - 80);
        if (!rekindled) CHECK(w.findUnit(beside)->hp == full && w.findUnit(behind)->hp == full);
    }
}

TEST(a_burning_tree_sets_an_engine_beside_it_alight_and_fire_reaching_a_satchel_sets_it_off) {
    const auto rg = woodland();
    const int32_t tree = nearest(*rg, deepWoods(*rg, 1), m(40), isTree);
    const Obstacle& o = rg->obstacles()[static_cast<size_t>(tree)];
    {
        World w = worldOn(rg, 1);
        UnitStats engine = unitStats(UnitType::Catapult);
        engine.ranged = {};
        engine.aggroRange = Fixed::zero();
        const EntityId cat = w.spawnUnit(1, o.pos + Vec3{m(3), {}, {}}, kWest, engine);
        w.igniteObstacle(static_cast<size_t>(tree));
        int caught = -1;
        for (int t = 0; t < 5 * kTicksPerSecond && caught < 0; ++t) {
            w.step({});
            if (w.findUnit(cat)->burning > 0) caught = t;
        }
        std::printf("  a catapult 3 m from a burning tree: alight after %.1f s\n", caught / 30.0);
        CHECK(caught >= 0);
    }
    // A satchel 4 m from where the bottle breaks, beyond its first splash and its oil: it goes off when the fire has run to it.
    {
        World w(WorldConfig{});
        w.placeSatchel(0, {m(4) + r(1, 2), r(1, 2), {}}, unitStats(UnitType::DwarfGrenadier).satchels.charge);
        w.placeSatchel(0, {m(12), r(1, 2), {}}, unitStats(UnitType::DwarfGrenadier).satchels.charge);
        w.lightFire({r(1, 2), r(1, 2), {}});
        int blasts = 0, first = -1;
        for (int t = 0; t < 40 * kTicksPerSecond; ++t) {
            w.step({});
            for (const ImpactEvent& e : w.impacts())
                if (e.kind == ImpactEvent::Kind::Explosion) ++blasts, first = first < 0 ? t : first;
        }
        std::printf("  a satchel 4 m from the bottle: off at %.1f s, when the fire reached it; the one 12 m off lies still (%d blast)\n", first / 30.0, blasts);
        CHECK(blasts == 1 && first > kTicksPerSecond / 2);
    }
}

TEST(a_wood_alight_past_the_cap_lets_no_fallen_tree_light_more_and_the_fire_is_the_same_twice) {
    const auto rg = woodland();
    const Vec3 wood = deepWoods(*rg, 0);
    uint64_t sums[2] = {};
    for (int run = 0; run < 2; ++run) {
        World w = worldOn(rg, 9);
        // Eighty bottles at once over the wood, 11 m apart.
        for (int k = 0; k < 80; ++k) w.lightFire(wood + Vec3{m((k % 9 - 4) * 11), m((k / 9 - 4) * 11), {}});
        int over = 0, relitOver = 0, relit = 0, peak = 0, ticks = 0;
        bool alight = true;
        while (alight && ticks < 20 * 60 * kTicksPerSecond) {
            const bool capped = static_cast<int32_t>(w.fireCells().size()) >= World::kFireCellsMost;
            w.step({});
            ++ticks;
            over += capped;
            relit += count(w, FireEvent::Kind::Rekindle);
            if (capped) relitOver += count(w, FireEvent::Kind::Rekindle);
            peak = std::max(peak, static_cast<int>(w.fireCells().size()));
            alight = !w.fireCells().empty();
            for (const SceneryFire& s : w.sceneryFires()) alight = alight || s.state == SceneryFire::State::Burning || s.state == SceneryFire::State::Fallen;
            if (ticks % 30 == 0) sums[run] = sums[run] * 31 + w.checksum();
        }
        if (run == 0) std::printf("  80 bottles in a wood: %d squares alight at most; over the cap for %.0f s, %d trees lit the ground then (%d after); out at %.0f s; %zu m2 burnt, %zu trees and shrubs\n", peak, over / 30.0, relitOver, relit - relitOver,
                                  ticks / 30.0, w.burntGround().size(), w.sceneryFires().size());
        CHECK(peak >= World::kFireCellsMost && over > 0 && relitOver == 0);
        CHECK(w.fireCells().empty() && w.firePools().empty());
    }
    CHECK(sums[0] == sums[1]);
}

TEST(men_driven_from_their_place_by_fire_go_back_when_it_is_out_and_so_does_a_man_on_hold) {
    World w(WorldConfig{});
    const Vec3 at{r(1, 2), r(1, 2), {}};
    std::vector<EntityId> men;
    std::vector<Vec3> stood;
    for (int k = 0; k < 4; ++k) {
        stood.push_back(at + Vec3{m(k % 2 * 2 - 1), m(k / 2 * 2 - 1), {}});
        men.push_back(w.spawnUnit(0, stood.back(), kEast, unitStats(UnitType::HeavyInfantry)));
    }
    // (The last two are told to hold their ground.)
    for (int k = 2; k < 4; ++k) {
        Command hold{0, men[static_cast<size_t>(k)], Command::Type::SetStance, {}};
        hold.hold = true;
        w.step(std::span(&hold, 1));
    }
    w.lightFire(at);
    double furthest = 0;
    int back = -1;
    for (int t = 0; t < 70 * kTicksPerSecond && back < 0; ++t) {
        w.step({});
        bool home = w.fireCells().empty();
        for (size_t k = 0; k < men.size(); ++k) {
            const double d = (w.findUnit(men[k])->pos - stood[k]).flat().length().toDouble();
            furthest = std::max(furthest, d);
            home = home && d < 1.5;
        }
        if (home) back = t;
    }
    for (int t = 0; t < 3 * kTicksPerSecond; ++t) w.step({});  // (the last stride to their places)
    int lost = 0;
    for (const EntityId id : men) {
        lost += unitStats(UnitType::HeavyInfantry).maxHp - w.findUnit(id)->hp;
        CHECK(w.findUnit(id)->alive() && !w.findUnit(id)->fireAway);
    }
    std::printf("  four heavy foot (two on hold) with a bottle among them: driven %.1f m off at the furthest, back in their places at %.1f s; %d hp lost between them\n", furthest, back / 30.0, lost);
    CHECK(furthest > 3 && back > 20 * kTicksPerSecond);
    CHECK(w.findUnit(men[2])->hold && w.findUnit(men[3])->hold);
}

TEST(a_man_the_fire_kills_is_the_kill_of_whoever_lit_it) {
    // A dwarf's bottle on a foe near death and on one of his own side as near it: the foe's death is his kill, the friend's is not.
    {
        World w(WorldConfig{});
        const EntityId dwarf = w.spawnUnit(0, {m(-14), m(0), m(0)}, kEast, dummy(UnitType::DwarfGrenadier));
        UnitStats weak = dummy(UnitType::LightInfantry);
        weak.maxHp = 8;
        const EntityId foe = w.spawnUnit(1, {m(0), m(0), m(0)}, kWest, weak);
        const EntityId friendly = w.spawnUnit(0, {m(0), m(1), m(0)}, kWest, weak);
        w.lightFire({r(1, 4), r(1, 2), {}}, 0, dwarf);  // (his bottle, broken between them)
        for (int t = 0; t < 2 * kTicksPerSecond; ++t) w.step({});
        std::printf("  a bottle on a foe and a friend, both near death: foe %s, friend %s; the dwarf's kills %d\n", w.findUnit(foe)->alive() ? "lives" : "dead", w.findUnit(friendly)->alive() ? "lives" : "dead",
                    w.findUnit(dwarf)->kills);
        CHECK(!w.findUnit(foe)->alive() && !w.findUnit(friendly)->alive());
        CHECK(w.findUnit(dwarf)->kills == 1);
    }
    // The same by a bottle he throws (the thrower's hand comes down with the bottle: World::explode's `by`), and by the pool a
    // wizard's fireball leaves (a foe who comes into it after the blast).
    for (const UnitType type : {UnitType::DwarfGrenadier, UnitType::Wizards}) {
        World w(WorldConfig{});
        const bool ball = type == UnitType::Wizards;
        const EntityId thrower = w.spawnUnit(0, {m(ball ? -24 : -14), m(0), m(0)}, kEast, unitStats(type));
        UnitStats weak = dummy(UnitType::LightInfantry);
        weak.maxHp = 8;
        EntityId foe = ball ? kNoEntity : w.spawnUnit(1, {m(0), m(0), m(0)}, kWest, weak);
        const Command fire{0, thrower, Command::Type::AttackGround, {r(1, 2), r(1, 2), m(0)}};
        w.step(std::span(&fire, 1));
        bool lit = false;
        for (int t = 0; t < 30 * kTicksPerSecond && (foe == kNoEntity || w.findUnit(foe)->alive()); ++t) {
            w.step({});
            for (const FireEvent& e : w.fireEvents()) {
                if (lit || (e.kind != FireEvent::Kind::Shatter && e.kind != FireEvent::Kind::Flash)) continue;
                lit = true;
                if (ball) foe = w.spawnUnit(1, e.pos, kWest, weak);  // (into the pool, the blast over)
                const Command stop{0, thrower, Command::Type::Stop, {}};
                w.step(std::span(&stop, 1));
            }
        }
        const bool dead = foe != kNoEntity && !w.findUnit(foe)->alive();
        std::printf("  a %s and a foe near death in it: he is %s; the thrower's kills %d\n", ball ? "fireball's pool" : "thrown bottle's", dead ? "dead" : "alive", w.findUnit(thrower)->kills);
        CHECK(lit && dead && w.findUnit(thrower)->kills == 1);
    }
    // And the man a tree kills, that his fire felled.
    {
        const auto rg = woodland();
        int32_t tree = -1;
        for (int nth = 0; nth < 4 && tree < 0; ++nth)
            tree = nearest(*rg, deepWoods(*rg, nth), m(40), [](const Obstacle& o) { return isTree(o) && o.height > m(10); });
        CHECK(tree >= 0);
        if (tree < 0) return;
        const Obstacle& o = rg->obstacles()[static_cast<size_t>(tree)];
        World w = worldOn(rg, 6);
        // (His bottle broken at its foot, as his throw would break it: trees stand in the way of a throw here.)
        const EntityId dwarf = w.spawnUnit(0, o.pos + Vec3{m(-30), {}, {}}, kEast, dummy(UnitType::DwarfGrenadier));
        w.lightFire(o.pos + Vec3{-Fixed::one(), {}, {}}, 0, dwarf);
        EntityId under = kNoEntity;
        bool crushed = false;
        for (int t = 0; t < 45 * kTicksPerSecond && !crushed; ++t) {
            w.step({});
            const SceneryFire* s = w.sceneryFire(static_cast<size_t>(tree));
            if (s && under == kNoEntity) {
                // Where its top will come down, a foe near death who does not move.
                UnitStats weak = dummy(UnitType::LightInfantry);
                weak.maxHp = 30;
                weak.moveSpeed = Fixed::zero();
                under = w.spawnUnit(1, o.pos + s->dir * (o.height - r(1, 2)), kWest, weak);
            }
            for (const FireEvent& e : w.fireEvents()) crushed = crushed || (e.kind == FireEvent::Kind::Crush && e.unit == under);
        }
        std::printf("  a tree his bottle set alight fell on a foe: %s; the dwarf's kills %d\n", crushed ? "struck" : "missed", w.findUnit(dwarf)->kills);
        CHECK(crushed);
        if (under != kNoEntity && !w.findUnit(under)->alive()) CHECK(w.findUnit(dwarf)->kills >= 1);
    }
}

// ---------------------------------------------------------------- a tree's fall, as a long rigid log (world_fire.cpp)
// The owner: "trees that fall seem to fall into the landscape and hills, instead of reacting like long pieces of timber."

namespace {

// Woods everywhere, the land `rise` metres higher for each 4 m cell east of `from` (level west of it), and these trees.
std::shared_ptr<const Region> hillside(Fixed rise, int32_t from, const std::vector<Obstacle>& trees) {
    std::vector<Ground> cells(static_cast<size_t>(kCells) * kCells, Ground::Forest);
    std::vector<Fixed> heights;
    for (int32_t y = 0; y <= kCells; ++y)
        for (int32_t x = 0; x <= kCells; ++x) heights.push_back(rise * std::max(0, x - from));
    return std::make_shared<const Region>(Region::fromGround(kCells, cells, heights, trees));
}
Fixed hillAt(Fixed rise, int32_t from, Fixed x) { return max(Fixed::zero(), x / 4 - m(from)) * rise; }
Obstacle pine(Fixed x, Fixed y, Fixed z, Fixed height) {
    Obstacle o;
    o.kind = Obstacle::Kind::Pine;
    o.pos = {x, y, z};
    o.radius = r(2, 5);
    o.height = height;
    return o;
}
// The first seed whose tree, set alight, will fall within eight degrees of `want` (the way a tree falls is the dice's).
uint64_t seedFalling(const std::shared_ptr<const Region>& rg, size_t tree, const Vec3& want) {
    for (uint64_t seed = 1; seed < 3000; ++seed) {
        World w = worldOn(rg, seed);
        w.igniteObstacle(tree);
        if (w.sceneryFire(tree)->dir.dot(want) > r(99, 100)) return seed;
    }
    return 0;
}
// Burns it until it lies still (or `seconds` pass).
const SceneryFire& fallen(World& w, size_t tree, int seconds = 40) {
    for (int t = 0; t < seconds * kTicksPerSecond && w.sceneryFire(tree)->stage != 2; ++t) w.step({});
    return *w.sceneryFire(tree);
}
// No part of it under the land: its underside from foot to top, every twentieth of it.
bool aboveLand(const World& w, const SceneryFire& s) {
    for (int k = 0; k <= 20; ++k) {
        const Vec3 p = s.foot + (s.top - s.foot) * r(k, 20);
        if (p.z < w.groundHeight(p.x, p.y) - r(1, 20)) return false;
    }
    return true;
}
double deg(Fixed a) { return a.toDouble() * 57.2958; }
const Vec3 kEastward{Fixed::one(), {}, {}};

}  // namespace

TEST(a_fallen_tree_from_a_save_made_before_trees_fell_as_logs_is_laid_where_it_would_have_come_to_rest) {
    // (A save of layout 9 keeps a fallen tree's way and times but not its pose: conquest_save.cpp marks it unposed and
    // World::restoreFire lays it.) Up a 1 in 2 slope, as it fell in this game and as such a save would bring it back.
    const Fixed rise = m(2);
    const int32_t from = 20;
    const auto rg = hillside(rise, from, {pine(kMid.x, kMid.y, hillAt(rise, from, kMid.x), m(14))});
    const uint64_t seed = seedFalling(rg, 0, kEastward);
    World w = worldOn(rg, seed);
    w.igniteObstacle(0);
    const SceneryFire fell = fallen(w, 0);
    SceneryFire old = fell;
    old.stage = SceneryFire::kUnposed;
    old.tipFrom = old.lean = Fixed::zero();
    old.landTop = old.foot = old.top = Vec3{};
    old.lands = old.settles = 0;
    old.leansOn = -1;
    World loaded = worldOn(rg, seed);
    loaded.restoreFire({}, {}, {}, {old});
    const SceneryFire& s = *loaded.sceneryFire(0);
    std::printf("  laid as it loads at %.0f degrees (it fell at %.0f), its top %.2f m from where it came to rest\n", deg(s.lean), deg(fell.lean), (s.top - fell.top).length().toDouble());
    CHECK(s.stage == 2 && s.lands == s.falls && s.settles == s.falls);
    CHECK(abs(s.lean - fell.lean) < r(1, 50) && (s.top - fell.top).length() < r(1, 10));
    CHECK(aboveLand(loaded, s));
}
