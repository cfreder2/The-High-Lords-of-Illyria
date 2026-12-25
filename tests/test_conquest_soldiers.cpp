// The conquest's soldiers on the land (engine/sim/src/conquest_world.cpp, docs/ONE_WORLD.md): a man for every soldier of
// every stack, placed from the conquest's state alone, along the stack's route and in
// its town's courtyard, and none of it written back into the simulation.
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "illyria/game/battle.h"
#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// A conquest a few days old, the computer lords' stacks out on the march.
Conquest started(uint64_t seed, int days) {
    Conquest c(continent(), seed);
    c.setHuman(0, true);
    for (int t = 0; t < days * Conquest::kTicksPerDay; ++t) c.step();
    return c;
}
}  // namespace

TEST(every_living_soldier_of_every_stack_on_land_is_drawn_once_where_his_stack_is) {
    Conquest c = started(7, 3);
    std::vector<Conquest::Soldier> men;
    c.soldiers(static_cast<int32_t>(0), men);
    size_t want = 0;
    for (const Conquest::Stack& s : c.stacks())
        if (!s.boat)
            for (const Army& a : s.armies) want += static_cast<size_t>(a.soldiers);
    size_t alive = 0;
    std::set<uint32_t> ids;
    for (const Conquest::Soldier& m : men) {
        alive += m.alive;
        CHECK(ids.insert(m.id).second);  // each man once
    }
    CHECK(alive == want);
    CHECK(want > 1000);  // every town's garrison, and the lords' armies
    // Each of the living stands near his stack's middle (a column of squads is a hundred metres at most; the dead lie where
    // they fell, and in a stack that has fought a survivor may be a few hundred metres behind, catching up).
    std::map<uint32_t, std::pair<double, double>> middle;
    std::map<uint32_t, int> count;
    std::set<uint32_t> bloodied;  // stacks that have lost a man: a survivor may be catching up on the march
    for (const Conquest::Soldier& m : men)
        if (!m.alive) bloodied.insert(m.stack);
    for (const Conquest::Soldier& m : men) {
        if (!m.alive) continue;
        middle[m.stack].first += m.x, middle[m.stack].second += m.y, ++count[m.stack];
    }
    // (But a stack that has fought: its broken men run, and a village's levy has no wall to run behind.)
    std::set<uint32_t> fought;
    for (const Conquest::Soldier& m : men)
        if (m.fightTick != 0 || m.hurtTick != 0) fought.insert(m.stack);
    for (const Conquest::Soldier& m : men) {
        if (!m.alive) continue;
        const Conquest::Stack* st = c.findStack(m.stack);
        CHECK(st != nullptr);
        if (!st) continue;
        CHECK(m.owner == st->owner);
        if (fought.count(m.stack)) continue;
        const double dx = m.x - middle[m.stack].first / count[m.stack], dy = m.y - middle[m.stack].second / count[m.stack];
        if (std::hypot(dx, dy) >= 150.0) std::printf("  a man of stack %u (owner %d, cell %d, %d) stands %.0f m from its middle\n", st->id, st->owner, st->cx, st->cy, std::hypot(dx, dy));
        CHECK(std::hypot(dx, dy) < (bloodied.count(m.stack) ? 400.0 : 150.0));
    }
}

TEST(laying_out_the_soldiers_changes_nothing_in_the_conquest) {
    Conquest c = started(11, 2);
    const uint64_t before = c.checksum();
    std::vector<Conquest::Soldier> men;
    for (int k = 0; k < 5; ++k) c.soldiers(static_cast<int32_t>(50.0 * k), men);
    CHECK(c.checksum() == before);
    // Nor does it depend on anything but the conquest: a man's place is the same on every call.
    std::vector<Conquest::Soldier> again;
    c.soldiers(static_cast<int32_t>(25.0), men);
    c.soldiers(static_cast<int32_t>(25.0), again);
    CHECK(men.size() == again.size());
    for (size_t i = 0; i < men.size() && i < again.size(); ++i) CHECK(men[i].x == again[i].x && men[i].y == again[i].y && men[i].id == again[i].id);
}

namespace {
// Whether a point (metres on the continent) is on a building of a town's defences: its keep, a tower, a wall or a house.
bool onBuilding(const Continent::Castle& k, double x, double y) {
    const auto d = [](const Vec3& a) { return std::pair<double, double>{a.x.toDouble(), a.y.toDouble()}; };
    {
        const auto [kx, ky] = d(k.keep);
        const auto [ax, ay] = d(k.keepAxis);
        const double len = std::max(1e-9, std::hypot(ax, ay)), u = ((x - kx) * ax + (y - ky) * ay) / len, v = (-(x - kx) * ay + (y - ky) * ax) / len;
        const double h = k.keepHalf.toDouble() + 0.5;
        if (std::fabs(u) < h && std::fabs(v) < h) return true;
    }
    for (const Continent::Castle::Tower& t : k.towers) {
        const auto [tx, ty] = d(t.pos);
        if (std::hypot(x - tx, y - ty) < t.radius.toDouble() + 0.3) return true;
    }
    for (const Continent::Castle::House& h : k.houses) {
        const auto [hx, hy] = d(h.pos);
        if (std::fabs(x - hx) < h.halfX.toDouble() + 0.3 && std::fabs(y - hy) < h.halfY.toDouble() + 0.3) return true;
    }
    for (const Continent::Castle::Ring& r : k.rings)
        for (size_t i = 0; i < r.corners.size(); ++i) {
            const auto [ax, ay] = d(r.corners[i]);
            const auto [bx, by] = d(r.corners[(i + 1) % r.corners.size()]);
            const double ex = bx - ax, ey = by - ay, t = std::clamp(((x - ax) * ex + (y - ay) * ey) / std::max(1e-9, ex * ex + ey * ey), 0.0, 1.0);
            if (std::hypot(x - (ax + ex * t), y - (ay + ey * t)) < r.thick.toDouble() / 2 + 0.3) return true;
        }
    return false;
}
// Whether a point is within the corners of the outer wall.
bool insideOuter(const Continent::Castle& k, double x, double y) {
    // (A village has no wall: on and about its green.)
    if (k.rings.empty()) return std::hypot(x - k.courtyard.x.toDouble(), y - k.courtyard.y.toDouble()) < 40.0;
    const auto& c = k.rings.front().corners;
    bool in = false;
    for (size_t i = 0, j = c.size() - 1; i < c.size(); j = i++) {
        const double xi = c[i].x.toDouble(), yi = c[i].y.toDouble(), xj = c[j].x.toDouble(), yj = c[j].y.toDouble();
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}
}  // namespace

// A man asleep in a town stands in the open, inside the walls, never in a keep, a tower, a wall or a house: the
// start of every faction, at every town of the island (a capital's inner bailey once ran along its courtyard's edge).
TEST(men_asleep_in_a_town_stand_in_open_ground_inside_its_walls) {
    int men = 0, towns = 0, bad = 0;
    for (uint8_t player = 0; player < 8; ++player) {
        Conquest c(continent(), 5, Conquest::Setup{player, 0xFF});
        c.setHuman(0, true);
        c.prepareWorld();
        std::vector<Conquest::Soldier> all;
        c.soldiers(0, all);
        for (const Conquest::Soldier& m : all) {
            const Conquest::Stack* s = c.findStack(m.stack);
            const int32_t town = s ? c.cityAt(s->cx, s->cy) : -1;
            if (!s || !s->path.empty() || town < 0) continue;
            const Continent::City& city = c.continent().cities()[static_cast<size_t>(town)];
            // (A garrison's bowmen stand up on the wall-walk, at the embrasures: on the wall by design, and above the ground.)
            if (m.unit && m.unit->pos.z > city.pos.z + Fixed::fromInt(4)) continue;
            // (Nor are a fortified castle's forward bowmen, on its bank over the ditch, or up its watchtowers.)
            if (city.fortified() && m.unit && m.unit->stats.ranged.kind == ProjectileKind::Arrow) {
                const double r = std::hypot(m.x - city.ditch.centre.x.toDouble(), m.y - city.ditch.centre.y.toDouble());
                if (r > city.ditch.bankIn.toDouble() - 2 && r < city.ditch.outer.toDouble()) continue;
            }
            ++men;
            const bool wrong = onBuilding(city.castle, m.x, m.y) || !insideOuter(city.castle, m.x, m.y);
            if (wrong) ++bad;
            int here = 0;
            for (const Conquest::Stack& o : c.stacks()) here += o.path.empty() && o.cx == s->cx && o.cy == s->cy;
            if (wrong && bad <= 6) std::printf("  %s (faction %d, %d stacks there): a man at %.1f, %.1f (courtyard %.1f, %.1f r %.1f) is in a building (%d) or outside the walls\n", city.name.c_str(), player, here, m.x, m.y, city.castle.courtyard.x.toDouble(), city.castle.courtyard.y.toDouble(), city.castle.courtyardRadius.toDouble(), onBuilding(city.castle, m.x, m.y));
        }
        towns += static_cast<int>(c.cities().size());
    }
    std::printf("  %d men in %d towns, %d out of the open\n", men, towns, bad);
    CHECK(towns == 8 * 80);
    CHECK(men > 8 * 80 * 12);
    CHECK(bad == 0);
}

TEST(stacks_standing_in_one_town_stand_side_by_side_not_on_each_other) {
    Conquest c(continent(), 3);
    c.setHuman(0, true);
    const Conquest::CityState& home = c.cities()[0];
    const uint32_t a = c.raise(0, home.cx, home.cy, {UnitType::HeavyInfantry});
    const uint32_t b = c.raise(0, home.cx, home.cy, {UnitType::HeavyInfantry});
    c.prepareWorld();
    std::vector<Conquest::Soldier> men;
    c.soldiers(static_cast<int32_t>(0), men);
    // (In a walled town both stand at a garrison's posts, among each other: what counts is a place for every man.)
    int na = 0, nb = 0, shared = 0;
    for (const Conquest::Soldier& m : men) {
        na += m.stack == a, nb += m.stack == b;
        if (m.stack != b) continue;
        for (const Conquest::Soldier& o : men) shared += o.stack != b && std::hypot(m.x - o.x, m.y - o.y) < 0.9;
    }
    CHECK(na == 12 && nb == 12);
    CHECK(shared == 0);
}

// Sight has one seam (Conquest::canSee): what a side is shown that is not its own goes through it. With a stub that
// hides side 2, no list of men, no picking and no drawing reports a man of side 2; the side's own men still show.
TEST(a_side_hidden_by_sight_is_in_no_list_of_men_and_cannot_be_picked) {
    Conquest c(continent(), 3);
    for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, true);
    c.prepareWorld();
    std::vector<Conquest::Soldier> all, seen;
    c.soldiers(0, all);
    c.visibleSoldiers(0, 0, seen);
    CHECK(seen.size() == all.size());  // until sight is built, everyone is seen
    c.setSight([](uint8_t viewer, uint8_t owner, float, float) { return owner == viewer || owner != 2; });
    c.visibleSoldiers(0, 0, seen);
    size_t two = 0, mine = 0, hidden = 0;
    for (const Conquest::Soldier& m : all) two += m.owner == 2;
    for (const Conquest::Soldier& m : seen) {
        hidden += m.owner == 2;
        mine += m.owner == 0;
    }
    CHECK(two > 0);
    CHECK(hidden == 0);
    CHECK(mine > 0);
    CHECK(!c.canSee(0, 2, 100.0f, 100.0f));
    CHECK(c.canSee(2, 2, 100.0f, 100.0f));
    CHECK(c.canSee(0, 1, 100.0f, 100.0f));
    // The field the page draws and picks from asks the same (it presents the conquest): a man of side 2 is not picked.
    c.prepareWorld();
    const Vec3 ro = c.presentedWorld()->region()->origin();
    illyria::game::Battle field(1, Vec3{ro.x + Fixed::fromInt(512), ro.y + Fixed::fromInt(512), Fixed::zero()},
                                std::shared_ptr<const Continent>(&continent(), [](const Continent*) {}));
    field.borrow(&c);
    CHECK(field.sees(0, 10, 10));
    CHECK(!field.sees(2, 10, 10));
}
