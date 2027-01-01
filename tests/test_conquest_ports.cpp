// The ports a landless war's lords come ashore at (engine/sim/src/conquest_ports.cpp): eight, on the sea, dry, to be come at by
// land, fairly spread, the same in every war; their piers bear a man; an old save has none.
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

C::Setup landless(uint8_t player = 0, uint8_t enemies = 0xFF) {
    C::Setup s{player, enemies};
    s.landless = s.wild = true;
    return s;
}

double metres(const C::Port& a, const C::Port& b) { return std::hypot(a.x - b.x, a.y - b.y) / 1000.0; }
Vec3 at(double x, double y) { return {Fixed::fromRatio(static_cast<int64_t>(x * 1000), 1000), Fixed::fromRatio(static_cast<int64_t>(y * 1000), 1000), Fixed::zero()}; }

const C::Stack* bandOf(const C& c, uint8_t side) {
    for (const C::Stack& s : c.stacks())
        if (s.owner == side) return &s;
    return nullptr;
}

}  // namespace

TEST(every_nation_lands_at_a_port_of_its_own_on_the_sea) {
    C c(continent(), 3, landless());
    const Region& land = *c.presentedWorld()->region();
    const Vec3 o = land.origin();
    CHECK(c.ports().size() == 8);
    std::set<int> sides;
    for (const C::Port& p : c.ports()) {
        sides.insert(p.side);
        const double fx = p.x / 1000.0, fy = p.y / 1000.0, ox = p.ox / 1000.0, oy = p.oy / 1000.0;
        CHECK(std::fabs(std::hypot(ox, oy) - 1) < 0.01);
        // Its foot dry, its head over the sea: the sea of the map's own coast, open a long way out, no lake and no river.
        const Vec3 foot = at(fx, fy) - o, head = at(fx + ox * p.length, fy + oy * p.length) - o;
        CHECK(!land.underWater(foot.x, foot.y) && land.underWater(head.x, head.y));
        for (const int far : {60, 120, 180}) {
            const Vec3 q = at(fx + ox * far, fy + oy * far);
            CHECK(continent().landform(q.x, q.y).land < Fixed::zero());
        }
        const Continent::Sample s = continent().sample(at(fx, fy).x, at(fx, fy).y);
        CHECK(!s.inLake && s.riverDist > s.riverHalfWidth + Fixed::fromInt(25));
        // On no town and no ruin.
        double town = 1e9, walls = 1e9, site = 1e9;
        for (const Continent::City& k : continent().cities()) town = std::min(town, std::hypot(k.pos.x.toDouble() - fx, k.pos.y.toDouble() - fy) - k.radius.toDouble());
        for (const Continent::City& k : continent().cities())
            if (k.walled) walls = std::min(walls, std::hypot(k.pos.x.toDouble() - p.bx / 1000.0, k.pos.y.toDouble() - p.by / 1000.0) - k.radius.toDouble());
        for (const Continent::Site& k : continent().sites()) site = std::min(site, std::hypot(k.pos.x.toDouble() - fx, k.pos.y.toDouble() - fy));
        CHECK(town > 30 && site > 80);
        CHECK(walls > 94);  // (nor its band in reach of a garrison's bows)
        // The ship's berth is deep enough to float her, and her water is not under the pier.
        const double hand = p.left ? 4.5 : -4.5;
        const Vec3 berth = at(fx + ox * (p.length - 8) - oy * hand, fy + oy * (p.length - 8) + ox * hand) - o;
        CHECK(land.waterSurfaceAt(berth.x, berth.y) - land.terrain().heightAt(berth.x, berth.y) > Fixed::fromRatio(9, 10));
        std::printf("  %s: foot %.0f, %.0f; pier %d m; %.0f m from a town, its band %.0f m from walls, %.0f m from a ruin or shrine\n", c.portName(p).c_str(), fx, fy, p.length, town, walls, site);
    }
    CHECK(sides.size() == 8);
}

TEST(a_band_lands_dry_and_stays_dry) {
    C::Setup quiet = landless();
    quiet.wild = false;  // (nothing comes at them: a fight goes where it goes)
    C c(continent(), 5, quiet);
    for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, true);
    c.prepareWorld();
    const World& w = *c.presentedWorld();
    const auto check = [&](bool landed) {
        for (const C::Port& p : c.ports()) {
            const C::Stack* band = bandOf(c, p.side);
            CHECK(band != nullptr);
            if (!band) continue;
            int32_t men = 0, dry = 0, all = 0;
            double far = 0;
            for (const Army& a : band->armies)
                for (const Man& m : a.men) {
                    ++all;
                    const Unit* u = w.findUnit(m.unit);
                    if (!u || !u->alive()) continue;
                    ++men;
                    dry += (!landed || w.standable(u->pos)) && !w.region()->underWater(u->pos.x, u->pos.y) && !w.lostToWater(u->pos);
                    far = std::max(far, std::hypot(m.ax - p.x, m.ay - p.y) / 1000.0);
                }
            CHECK(men >= 13 && men == all && dry == men);  // (and none has been hurt to death by a town's bows)
            CHECK(far < 75);  // (all of them by their ship)
        }
    };
    check(true);
    for (int32_t t = 0; t < 120 * C::kTicksPerSecond; ++t) c.step();
    check(false);  // (about their own business: a beast grazes where it will, but none of them in the sea)
}

TEST(the_ports_are_fairly_spread_and_can_be_marched_from) {
    C c(continent(), 1, landless());
    double least = 1e9, most = 0;
    int32_t near = INT32_MAX, far = 0;
    for (const C::Port& p : c.ports()) {
        double mine = 1e9;
        for (const C::Port& q : c.ports())
            if (&q != &p) mine = std::min(mine, metres(p, q));
        least = std::min(least, mine), most = std::max(most, mine);
        // By land to every nation's old capital, so to each other and the whole of the main island; a village not far off, the
        // farthest first march no more than four minutes of a footman's.
        int32_t village = INT32_MAX;
        const size_t cell = static_cast<size_t>(p.cy) * static_cast<size_t>(c.width()) + static_cast<size_t>(p.cx);
        for (size_t i = 0; i < c.cities().size(); ++i) {
            const int32_t d = ConquestOrders::march(c, static_cast<int32_t>(i))[cell];
            if (continent().cities()[i].capital) CHECK(d != UINT16_MAX);
            if (!continent().cities()[i].walled) village = std::min(village, d);
        }
        near = std::min(near, village), far = std::max(far, village);
    }
    std::printf("  the nearest neighbour of each: %.0f to %.0f m; its first village %d to %d m of marching\n", least, most, near, far);
    CHECK(least > 350);  // (eight cells, as the camps were)
    CHECK(near >= 85 && far <= 550);
    // A band can be ordered there and gets there.
    const C::Stack* band = bandOf(c, 0);
    int32_t town = -1, best = INT32_MAX;
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const int32_t d = std::max(std::abs(c.cities()[i].cx - band->cx), std::abs(c.cities()[i].cy - band->cy));
        if (!continent().cities()[i].walled && d < best) best = d, town = static_cast<int32_t>(i);
    }
    CHECK(town >= 0 && ConquestOrders::move(c, band->id, c.cities()[static_cast<size_t>(town)].cx, c.cities()[static_cast<size_t>(town)].cy));
}

TEST(every_band_can_march_from_its_port_to_its_first_village) {
    C::Setup quiet = landless();
    quiet.wild = false;
    C c(continent(), 2, quiet);
    for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, true);
    c.prepareWorld();
    std::vector<int32_t> goal(8, -1), when(8, -1);
    for (const C::Port& p : c.ports()) {
        // The village the lord names to the men as they land.
        const std::string* told = nullptr;
        for (const C::Deed& d : c.deeds())
            if (d.side == p.side && !told) told = &d.text;
        CHECK(told && told->find("We have landed.") == 0);
        goal[p.side] = p.village;
        CHECK(goal[p.side] >= 0 && std::count(goal.begin(), goal.end(), goal[p.side]) == 1);  // (nobody else's)
        if (goal[p.side] < 0) return;
        const C::CityState& t = c.cities()[static_cast<size_t>(goal[p.side])];
        CHECK(!continent().cities()[static_cast<size_t>(goal[p.side])].walled);
        CHECK(ConquestOrders::move(c, bandOf(c, p.side)->id, t.cx, t.cy));
    }
    // The most of each at the village (within 90 m of its middle, fighting for it or in it) before three days are out.
    for (int32_t t = 0; t < 3 * C::kTicksPerDay; ++t) {
        c.step();
        if (t % 150 != 0) continue;
        for (uint8_t side = 0; side < 8; ++side) {
            const C::Stack* s = when[side] < 0 ? bandOf(c, side) : nullptr;
            if (!s) continue;
            const Vec3 at = continent().cities()[static_cast<size_t>(goal[side])].pos;
            int32_t men = 0, there = 0;
            for (const Army& a : s->armies)
                for (const Man& m : a.men) ++men, there += std::hypot(m.ax / 1000.0 - at.x.toDouble(), m.ay / 1000.0 - at.y.toDouble()) < 90;
            if (there * 4 >= men * 3) when[side] = t;
        }
        if (std::none_of(when.begin(), when.end(), [](int32_t w) { return w < 0; })) break;
    }
    for (const C::Port& p : c.ports()) {
        std::printf("  %s: at %s after %d s\n", c.portName(p).c_str(), continent().cities()[static_cast<size_t>(goal[p.side])].name.c_str(), when[p.side] / C::kTicksPerSecond);
        CHECK(when[p.side] >= 0 && when[p.side] < 330 * C::kTicksPerSecond);
    }
}

TEST(a_nation_lands_at_the_same_port_in_every_war) {
    C a(continent(), 1, landless()), b(continent(), 99, landless(6, 0x03));
    CHECK(b.ports().size() == 3);  // (his own and two computer lords'; the lands of the rest have no port)
    const auto of = [](const C& c, uint8_t faction) -> const C::Port* {
        for (const C::Port& p : c.ports())
            if (c.factionOf(p.side) == faction) return &p;
        return nullptr;
    };
    for (const uint8_t f : {uint8_t{0}, uint8_t{1}, uint8_t{6}}) {
        const C::Port *p = of(a, f), *q = of(b, f);
        CHECK(p && q && p->x == q->x && p->y == q->y && p->ox == q->ox && p->oy == q->oy && p->length == q->length && p->left == q->left);
        if (p && q) CHECK(a.portName(*p) == b.portName(*q));
    }
    // From the land anew, on another copy of the island.
    const Continent again(20261027);
    C d(again, 1, landless());
    CHECK(d.checksum() == a.checksum());
    for (size_t k = 0; k < 8; ++k) CHECK(d.ports()[k].x == a.ports()[k].x && d.ports()[k].y == a.ports()[k].y);
}

TEST(a_man_can_walk_out_along_a_pier_and_does_not_drown) {
    C::Setup quiet = landless();
    quiet.wild = false;
    C c(continent(), 7, quiet);
    for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, true);
    c.prepareWorld();
    World& w = ConquestOrders::world(c);
    const Vec3 o = w.region()->origin();
    for (const C::Port& p : c.ports()) {
        const double ox = p.ox / 1000.0, oy = p.oy / 1000.0;
        const uint32_t id = bandOf(c, p.side)->id;
        const Man man = ConquestOrders::man(c, id, 1, 0);
        const Vec3 end = at(p.x / 1000.0 + ox * (p.length - 2), p.y / 1000.0 + oy * (p.length - 2)) - o;
        C::Order go;
        go.kind = C::Order::Kind::Command, go.side = p.side, go.stack = id;
        go.command.type = Command::Type::Move, go.command.player = p.side, go.command.unit = man.unit, go.command.target = end;
        c.submit(go);
        for (int32_t t = 0; t < 60 * C::kTicksPerSecond; ++t) c.step();
        const Unit* u = w.findUnit(man.unit);
        CHECK(u && u->alive());
        if (!u) continue;
        const double off = std::hypot(u->pos.x.toDouble() - end.x.toDouble(), u->pos.y.toDouble() - end.y.toDouble());
        const Deck deck = C::pierOf(p, *w.region());
        std::printf("  %s: he stands %.1f m from its end, %.2f m over its boards\n", c.portName(p).c_str(), off, u->pos.z.toDouble() - deck.centre.z.toDouble());
        CHECK(off < 2.5 && std::fabs(u->pos.z.toDouble() - deck.centre.z.toDouble()) < 0.1);
        CHECK(!w.lostToWater(u->pos));
    }
    // Saved with men at the ends of the piers, and loaded: they are where they were, and the war goes on alike.
    std::string why;
    const std::unique_ptr<C> b = C::load(continent(), c.save(), &why);
    CHECK(b != nullptr);
    if (!b) return;
    CHECK(b->ports().size() == c.ports().size() && b->checksum() == c.checksum());
    for (int32_t t = 0; t < 20 * C::kTicksPerSecond; ++t) b->step(), c.step();
    CHECK(b->checksum() == c.checksum());
}

TEST(a_save_from_before_the_ports_keeps_its_camps) {
    C c(continent(), 7, landless(0, 0x02));
    for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, true);
    c.prepareWorld();
    for (int32_t t = 0; t < 30; ++t) c.step();
    // (Written as the last layout before them was; the band sent inland first, as its lord's camp then was.)
    const uint32_t id = bandOf(c, 0)->id;
    const C::CityState& home = c.cities()[static_cast<size_t>(c.homeOf(0))];
    ConquestOrders::standAt(c, id, (C::centre(home.cx) + 200) * 1000, (C::centre(home.cy) + 200) * 1000);
    std::string why;
    const std::unique_ptr<C> old = C::load(continent(), c.save(19), &why);
    CHECK(old != nullptr);
    if (!old) return;
    CHECK(old->ports().empty());
    const C::Stack *was = c.findStack(id), *is = old->findStack(id);
    CHECK(is && was && is->cx == was->cx && is->cy == was->cy && std::hypot(is->px - was->px, is->py - was->py) < 3000);
    // And from there on it is saved as today's, still with none.
    old->step();
    const std::unique_ptr<C> next = C::load(continent(), old->save(), &why);
    CHECK(next && next->ports().empty() && next->checksum() == old->checksum());
}
