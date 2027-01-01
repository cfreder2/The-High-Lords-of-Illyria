// Formations that hold (docs/ORDERS_PLAN.md, step 2): a squad marches as one body, parts round trees and houses and closes
// again, folds through a gap and opens out past it, goes round a narrow place when that is as quick for so many; the crescent
// and the circle; and a squad sent where another stands takes the ground beside it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <vector>
#include "illyria/game/battle.h"
#include "illyria/sim/units.h"
#include "test.h"
using namespace illyria::sim;
using illyria::game::Battle;
using illyria::game::Formation;
using illyria::game::FormationSlot;
using illyria::game::V3;
namespace {
constexpr int kCells = 96;  // 384 m
Fixed fx(double v) { return Fixed::fromRatio(static_cast<int64_t>(std::lround(v * 1000)), 1000); }
Vec3 pt(double x, double y) { return {fx(x), fx(y), Fixed::zero()}; }
Obstacle tree(double x, double y, double r = 0.5) { Obstacle o; o.kind = Obstacle::Kind::Oak; o.pos = pt(x, y); o.radius = fx(r); o.height = Fixed::fromInt(9); return o; }
Obstacle house(double x, double y, double hx, double hy) { Obstacle o; o.kind = Obstacle::Kind::House; o.pos = pt(x, y); o.halfX = fx(hx); o.halfY = fx(hy); o.height = Fixed::fromInt(6); return o; }
using Cells = std::vector<Ground>;
Cells plain() { return Cells(kCells * kCells, Ground::Plains); }
std::shared_ptr<const Region> land(const Cells& g, const std::vector<Obstacle>& things = {}) { return std::make_shared<const Region>(Region::fromGround(kCells, g, std::vector<Fixed>((kCells + 1) * (kCells + 1), Fixed::zero()), things)); }
struct Seen { double worst = 0, mean = 0, end = 0, home = 0; };
// A squad (or several) set out in a shape, marched to `to`: how far its men stood from their places in it, on the way.
struct March {
    World w;
    std::vector<EntityId> ids;
    std::vector<V3> want;
    std::vector<double> pace;
    explicit March(std::shared_ptr<const Region> r) : w([&] { WorldConfig c; c.region = r; return c; }()) {}
    void raise(Formation f, UnitType type, int n, const V3& c, const V3& front, uint32_t squad = 1, uint32_t seed = 0) {
        const float gap = illyria::game::formationSpacing(type);
        const V3 right{front.y, -front.x, 0};
        uint32_t h = seed;
        for (const FormationSlot& s : illyria::game::formationLayout(f, n, gap)) {
            V3 p = c + right * s.pos.x + front * s.pos.y;
            if (seed) { h = h * 1664525u + 1013904223u; p.x += ((h >> 16) % 100) * 0.08f - 4; h = h * 1664525u + 1013904223u; p.y += ((h >> 16) % 100) * 0.08f - 4; }
            ids.push_back(w.spawnUnit(0, pt(p.x, p.y), Vec3{fx(front.x), fx(front.y), {}}, unitStats(type)));
            w.setSquad(ids.back(), squad, FormationKind::Line);
        }
    }
    void go(const std::vector<V3>& places, const V3& to, const V3& front, uint32_t band = 5) {
        want = places;
        V3 from;
        double slow = 1e9, far = 0;
        const auto at = [&](EntityId id) { const Unit& u = *w.findUnit(id); return V3{static_cast<float>(u.pos.x.toDouble()), static_cast<float>(u.pos.y.toDouble()), 0}; };
        for (size_t i = 0; i < ids.size(); ++i) { from = from + at(ids[i]) * (1.0f / ids.size()); slow = std::min(slow, w.findUnit(ids[i])->stats.moveSpeed.toDouble()); far = std::max(far, double((places[i] - at(ids[i])).length())); }
        std::vector<Command> c;
        for (size_t i = 0; i < ids.size(); ++i) {
            Command m{0, ids[i], Command::Type::Move, pt(places[i].x, places[i].y)};
            m.march = true; m.marchMen = int(ids.size()); m.marchFrom = pt(from.x, from.y); m.marchTo = pt(to.x, to.y);
            m.speed = fx(slow * 0.9 * std::clamp((places[i] - at(ids[i])).length() / far, 0.35, 1.0));
            m.face = Vec3{fx(front.x), fx(front.y), {}}; m.band = band;
            c.push_back(m);
        }
        w.step(c);
    }
    double off() const {
        double mx = 0, my = 0, wx = 0, wy = 0; const double n = double(ids.size());
        for (size_t i = 0; i < ids.size(); ++i) { const Vec3 p = w.findUnit(ids[i])->pos; mx += p.x.toDouble() / n; my += p.y.toDouble() / n; wx += want[i].x / n; wy += want[i].y / n; }
        double c = 0, s = 0;
        for (size_t i = 0; i < ids.size(); ++i) { const Vec3 p = w.findUnit(ids[i])->pos; const double ax = want[i].x - wx, ay = want[i].y - wy, bx = p.x.toDouble() - mx, by = p.y.toDouble() - my; c += ax * bx + ay * by; s += ax * by - ay * bx; }
        const double l = std::hypot(c, s); if (l > 0) c /= l, s /= l; else c = 1;
        double sum = 0;
        for (size_t i = 0; i < ids.size(); ++i) { const Vec3 p = w.findUnit(ids[i])->pos; const double ax = want[i].x - wx, ay = want[i].y - wy, bx = p.x.toDouble() - mx, by = p.y.toDouble() - my; const double dx = ax * c - ay * s - bx, dy = ax * s + ay * c - by; sum += dx * dx + dy * dy; }
        return std::sqrt(sum / n);
    }
    int there(double r = 1.6) const { int k = 0; for (size_t i = 0; i < ids.size(); ++i) { const Vec3 p = w.findUnit(ids[i])->pos; k += std::hypot(p.x.toDouble() - want[i].x, p.y.toDouble() - want[i].y) < r; } return k; }
    Seen run(const char* name, int seconds) {
        Seen s; int n = 0;
        for (int t = 0; t < seconds * int(kTicksPerSecond); ++t) {
            w.step({});
            if (t % 15) continue;
            const double o = off(); s.mean += o; ++n; s.worst = std::max(s.worst, o); s.end = o;
            if (s.home == 0 && there() == int(ids.size())) { s.home = t / double(kTicksPerSecond); s.mean /= n; n = 1; break; }
        }
        if (n > 1) s.mean /= n;
        std::printf("  %-34s off: mean %.1f worst %.1f m, end %.1f; home %d of %zu%s %.0f s\n", name, s.mean, s.worst, s.end, there(), ids.size(), s.home > 0 ? " at" : ", not all by", s.home > 0 ? s.home : seconds);
        return s;
    }
};
std::vector<V3> places(Formation f, UnitType type, int n, const V3& to, const V3& front) {
    std::vector<V3> out; const V3 right{front.y, -front.x, 0};
    for (const FormationSlot& s : illyria::game::formationLayout(f, n, illyria::game::formationSpacing(type))) out.push_back(to + right * s.pos.x + front * s.pos.y);
    return out;
}
std::vector<Obstacle> wood(double x0, double x1, double y0, double y1, double gap) {
    std::vector<Obstacle> t; uint32_t h = 7;
    for (double x = x0; x < x1; x += gap) for (double y = y0; y < y1; y += gap) { h = h * 1664525u + 1013904223u; const double a = ((h >> 16) % 100) / 100.0 - .5; h = h * 1664525u + 1013904223u; const double b = ((h >> 16) % 100) / 100.0 - .5; t.push_back(tree(x + a * gap * .7, y + b * gap * .7)); }
    return t;
}
// A river of deep water across the way at x 160 to 168, with gaps (cell rows) over it.
Cells barrier(std::vector<std::pair<int, int>> gaps) {
    Cells g = plain();
    for (int y = 0; y < kCells; ++y) { bool open = false; for (auto [a, b] : gaps) open = open || (y >= a && y < b); if (!open) for (int x = 40; x < 42; ++x) g[size_t(y * kCells + x)] = Ground::DeepWater; }
    return g;
}
const V3 kE{1, 0, 0}, kN{0, 1, 0};
}  // namespace

TEST(a_squad_keeps_its_ranks_on_the_march) {
    const V3 a{80, 190, 0}, b{250, 190, 0};
    const auto marched = [&](const char* name, Formation f, std::shared_ptr<const Region> r, uint32_t ragged) {
        March m(r);
        m.raise(f, UnitType::HeavyInfantry, 12, a, kE, 1, ragged);
        m.go(places(f, UnitType::HeavyInfantry, 12, b, kE), b, kE);
        return m.run(name, 130);
    };
    for (const Formation f : {Formation::Line, Formation::Wedge, Formation::Crescent, Formation::Circle}) {
        // Set off ragged (men up to 4 m out of place), it is in its ranks soon after: over the whole way half a metre out at most.
        const Seen ragged = marched("begun ragged", f, land(plain()), 3);
        CHECK(ragged.worst > 1.5 && ragged.mean < 0.5 && ragged.home > 0);
        // Through a wood: each man round his trunks, and level again.
        const Seen trees = marched("through a wood", f, land(plain(), wood(130, 200, 150, 230, 5)), 0);
        CHECK(trees.worst < 1.5 && trees.end < 0.4 && trees.home > 0);
        // Round a house in the way: it parts and closes. (Before: a line was 1.2 m out for the rest of the way.)
        const Seen home = marched("a house in the way", f, land(plain(), {house(160, 192, 6, 6)}), 0);
        CHECK(home.worst < 5.0 && home.end < 0.4 && home.home > 0);
        // Through an 8 m gap.
        const Seen gap = marched("through a gap", f, land(barrier({{46, 48}})), 0);
        CHECK(gap.mean < 1.6 && gap.end < 0.4 && gap.home > 0);
    }
}

TEST(a_host_goes_round_a_narrow_gap_and_a_squad_goes_through_it) {
    // An 8 m gap on the way, and one of 40 m a little to the side of it.
    const auto crossed = [&](int squads, std::vector<std::pair<int, int>> gaps) {
        March m(land(barrier(gaps)));
        std::vector<V3> want;
        for (int q = 0; q < squads; ++q) {
            const float y = 190 + (static_cast<float>(q) - static_cast<float>(squads - 1) / 2) * 24.0f;
            m.raise(Formation::Line, UnitType::HeavyInfantry, 12, V3{80, y, 0}, kE, static_cast<uint32_t>(q + 1));
            for (const V3& p : places(Formation::Line, UnitType::HeavyInfantry, 12, V3{250, y, 0}, kE)) want.push_back(p);
        }
        m.go(want, V3{250, 190, 0}, kE);
        std::set<EntityId> wide;
        for (int t = 0; t < 125 * static_cast<int>(kTicksPerSecond); ++t) {
            m.w.step({});
            for (EntityId id : m.ids)
                if (const Vec3& p = m.w.findUnit(id)->pos; p.x > fx(160) && p.x < fx(168) && p.y > fx(200)) wide.insert(id);
        }
        CHECK(m.there() == static_cast<int>(m.ids.size()));
        return static_cast<int>(wide.size());
    };
    const int few = crossed(1, {{46, 48}, {52, 62}}), many = crossed(3, {{46, 48}, {52, 62}}), far = crossed(3, {{46, 48}, {70, 80}});
    std::printf("  by the wide gap: %d of 12, %d of 36; when it is far off %d of 36\n", few, many, far);
    CHECK(few == 0 && many >= 34 && far == 0);
}

TEST(the_circle_keeps_the_bowmen_inside_and_the_crescent_behind) {
    Battle b(42);
    b.clearSelection();
    const V3 at{400, 515, 0};
    std::vector<EntityId> foot, bows, all;
    for (const auto& [type, ids, y] : {std::tuple{UnitType::HeavyInfantry, &foot, 0.0f}, {UnitType::Archers, &bows, 12.0f}}) {
        const int q = b.addSquad("Mixed", Battle::kPlayer, type, 8, at + V3{0, y, 0}, kE);
        *ids = b.squads()[static_cast<size_t>(q)].members;
        all.insert(all.end(), ids->begin(), ids->end());
    }
    b.select(all);
    const auto placed = [&](EntityId id) { const Unit& u = *b.world().findUnit(id); const Vec3 p = u.hasMoveTarget ? u.moveTarget : u.pos; return V3{static_cast<float>(p.x.toDouble()), static_cast<float>(p.y.toDouble()), 0}; };
    const auto settle = [&] { for (int i = 0; i < 4; ++i) b.advance(1.0 / kTicksPerSecond + 1e-6); };
    b.setFormation(Formation::Circle);
    settle();
    V3 mid;
    for (EntityId id : foot) mid += placed(id) * (1.0f / 8);
    float ring = 1e9f, inner = 0;
    for (EntityId id : foot) ring = std::min(ring, (placed(id) - mid).length());
    for (EntityId id : bows) inner = std::max(inner, (placed(id) - mid).length());
    std::printf("  the ring %.1f m from the middle, the farthest bowman %.1f m\n", ring, inner);
    CHECK(inner + 1.0f < ring);
    b.setFormation(Formation::Crescent);
    settle();
    const V3 front = kE;
    float back = 1e9f, first = -1e9f;
    for (EntityId id : foot) back = std::min(back, placed(id).dot(front));
    for (EntityId id : bows) first = std::max(first, placed(id).dot(front));
    CHECK(first < back);
}

TEST(two_squads_sent_to_one_place_stand_side_by_side) {
    Battle b(42);
    std::vector<int> qs;
    for (float y : {-30.0f, 30.0f}) qs.push_back(b.addSquad("Pair", Battle::kPlayer, UnitType::HeavyInfantry, 8, V3{380, 515 + y, 0}, kE));
    const V3 to{420, 515, 0};
    for (int q : qs) {
        b.clearSelection();
        b.selectSquad(q);
        b.orderMoveFacing(to, kE);
        for (int i = 0; i < 4; ++i) b.advance(1.0 / kTicksPerSecond + 1e-6);
    }
    float least = 1e9f;
    std::vector<V3> at[2];
    for (int k = 0; k < 2; ++k)
        for (EntityId id : b.squads()[static_cast<size_t>(qs[static_cast<size_t>(k)])].members) {
            const Unit& u = *b.world().findUnit(id);
            at[k].push_back(V3{static_cast<float>(u.moveTarget.x.toDouble()), static_cast<float>(u.moveTarget.y.toDouble()), 0});
        }
    for (const V3& p : at[0])
        for (const V3& q : at[1]) least = std::min(least, (p - q).length());
    std::printf("  the nearest places of the two squads are %.1f m apart\n", least);
    CHECK(least > 1.0f);
}
