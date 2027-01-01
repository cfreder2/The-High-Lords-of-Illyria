// The Darkness's men in the towns nobody holds, and the frost on them (engine/sim/src/conquest_darkness.cpp).
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;
using T = UnitType;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
double m(Fixed v) { return v.toDouble(); }

// The `nth` village with its levy, and a band of the player's `off` metres from it (toward the open).
struct Village {
    std::unique_ptr<C> c;
    int32_t town = -1;
    uint32_t band = 0, guard = 0;
    Village(int32_t nth, const std::vector<T>& who, int32_t off) {
        C::Setup setup{0, 0x02};
        setup.landless = true;
        c = std::make_unique<C>(continent(), 7, setup);
        for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);
        c->prepareWorld();
        const Vec3 origin = c->presentedWorld()->region()->origin();
        for (size_t i = 0; i < c->cities().size() && town < 0; ++i) {
            if (continent().cities()[i].walled) continue;
            const C::Stack* there = nullptr;
            for (const C::Stack& s : c->stacks())
                if (s.garrison && s.cx == c->cities()[i].cx && s.cy == c->cities()[i].cy) there = &s;
            if (!there) continue;
            for (int32_t k = 0; k < 8 && town < 0; ++k) {
                const int32_t x = there->px + static_cast<int32_t>(std::lround(std::cos(k * 0.7853981634) * off)) * 1000;
                const int32_t y = there->py + static_cast<int32_t>(std::lround(std::sin(k * 0.7853981634) * off)) * 1000;
                bool open = true;
                for (int32_t d = -6; d <= 6; d += 3) {
                    const Vec3 p{Fixed::fromInt(x / 1000 + d) - origin.x, Fixed::fromInt(y / 1000 + d) - origin.y, Fixed::zero()};
                    open = open && c->presentedWorld()->standable(p) && c->presentedWorld()->region()->groundAt(p.x, p.y) != Ground::DeepWater;
                }
                if (!open) continue;
                if (nth-- > 0) break;
                town = static_cast<int32_t>(i), guard = there->id;
                band = c->raise(0, x / 1000 / C::kCell, y / 1000 / C::kCell, who);
                c->prepareWorld();
                ConquestOrders::standAt(*c, band, x, y);
            }
        }
        c->step();
    }
    std::vector<const Unit*> men(uint32_t stack) const {
        std::vector<const Unit*> out;
        if (const C::Stack* s = c->findStack(stack))
            for (const Army& a : s->armies)
                for (const Man& n : a.men)
                    if (const Unit* u = n.alive() && n.unit ? c->presentedWorld()->findUnit(n.unit) : nullptr; u && u->alive()) out.push_back(u);
        return out;
    }
    void run(int32_t seconds) {
        for (int32_t t = 0; t < seconds * C::kTicksPerSecond; ++t) c->step();
    }
};
}  // namespace

TEST(the_men_of_a_town_of_the_darkness_walk_its_rounds) {
    Village v(0, {T::LightInfantry}, 260);
    CHECK(v.town >= 0);
    if (v.town < 0) return;
    const Vec3 home = continent().cities()[static_cast<size_t>(v.town)].pos - ConquestOrders::origin(*v.c);
    std::set<int> eighths;
    double far = 0;
    for (int32_t s = 0; s < 120; ++s) {
        v.run(1);
        for (const Unit* u : v.men(v.guard)) {
            const double x = m(u->pos.x - home.x), y = m(u->pos.y - home.y);
            far = std::max(far, std::hypot(x, y));
            if (std::hypot(x, y) > 8) eighths.insert(static_cast<int>((std::atan2(y, x) + 3.14159265) / 0.7853981634) % 8);
        }
    }
    std::printf("  seen on %zu of 8 sides of the town, %.0f m out at most\n", eighths.size(), far);
    CHECK(eighths.size() >= 6 && far < 60);
}

TEST(they_go_for_whoever_comes_near_and_never_run) {
    int32_t towns = 0, met = 0, fell = 0, cost = 0, blood = 0;
    for (int32_t nth : {0, 1, 2}) {
        Village v(nth, {T::Hero, T::LightInfantry, T::Archers}, 80);
        if (v.town < 0) continue;
        ++towns;
        const size_t ours = v.men(v.band).size(), theirs = v.men(v.guard).size();
        bool ran = false, touched = false;
        for (int32_t s = 0; s < 90 && !v.men(v.guard).empty() && !v.men(v.band).empty(); ++s) {
            v.run(1);
            for (const Unit* u : v.men(v.guard)) ran = ran || u->routed, touched = touched || u->engaged;
        }
        CHECK(!ran);
        met += touched || v.men(v.band).size() < ours;
        fell += v.men(v.guard).empty();
        cost += static_cast<int32_t>(ours - v.men(v.band).size());
        int32_t hurt = 0;
        for (const Unit* u : v.men(v.band)) hurt += u->stats.maxHp - u->hp;
        blood += hurt;
        std::printf("  (%d points of blood lost by those yet standing)\n", hurt);
        std::printf("  village %d: theirs %zu to %zu, a warband standing its ground %zu to %zu\n", v.town, theirs, v.men(v.guard).size(), ours, v.men(v.band).size());
    }
    CHECK(towns == 3 && met >= 1 && fell == 3);
    CHECK(cost <= 6 && (cost >= 1 || blood >= 200));  // (of 39: the first march is won with wounds or a few losses, and not for nothing)
}

TEST(fewer_than_their_foe_they_form_a_line_facing_him_before_they_close) {
    Village v(0, {T::HeavyInfantry, T::HeavyInfantry, T::HeavyInfantry, T::HeavyInfantry}, 95);
    CHECK(v.town >= 0);
    if (v.town < 0) return;
    v.run(11);
    const auto men = v.men(v.guard), foes = v.men(v.band);
    CHECK(men.size() == static_cast<size_t>(C::kLevyMen));
    double mx = 0, my = 0, fx = 0, fy = 0, facing = 0, wide = 0, deep = 0;
    for (const Unit* u : men) mx += m(u->pos.x) / static_cast<double>(men.size()), my += m(u->pos.y) / static_cast<double>(men.size());
    for (const Unit* u : foes) fx += m(u->pos.x) / static_cast<double>(foes.size()), fy += m(u->pos.y) / static_cast<double>(foes.size());
    const double d = std::hypot(fx - mx, fy - my), ax = (fx - mx) / d, ay = (fy - my) / d;
    for (const Unit* u : men) {
        facing += (m(u->facing.x) * ax + m(u->facing.y) * ay) / static_cast<double>(men.size());
        wide = std::max(wide, std::fabs(-(m(u->pos.x) - mx) * ay + (m(u->pos.y) - my) * ax));
        deep = std::max(deep, std::fabs((m(u->pos.x) - mx) * ax + (m(u->pos.y) - my) * ay));
    }
    std::printf("  %zu men, %.0f m from him: facing %.2f, %.1f m to a side, %.1f m deep\n", men.size(), d, facing, wide, deep);
    CHECK(facing > 0.7 && wide > 1.5 && wide < 5 && deep < 3);
    // He does not come: they do.
    bool in = false;
    for (int32_t s = 0; s < 50 && !in; ++s) {
        v.run(1);
        for (const Unit* u : v.men(v.guard)) in = in || u->engaged;
    }
    CHECK(in);
}

TEST(a_freed_town_is_frozen_until_a_hero_or_a_priest_blesses_it) {
    for (const T who : {T::LightInfantry, T::Hero, T::Journeyman}) {
        Village v(0, {who}, 200);
        CHECK(v.town >= 0);
        if (v.town < 0) return;
        const size_t town = static_cast<size_t>(v.town);
        CHECK(v.c->cities()[town].frozen);
        ConquestOrders::begone(*v.c, v.guard);
        ConquestOrders::stack(*v.c, v.guard).armies.clear();
        ConquestOrders::transfer(*v.c, v.town, 0);
        CHECK(v.c->cities()[town].frozen);  // (a banner alone does not thaw it)
        Vec3 heart = continent().cities()[town].pos;
        continent().wellOf(town, heart);
        ConquestOrders::standAt(*v.c, v.band, static_cast<int32_t>(m(heart.x) * 1000) + 2500, static_cast<int32_t>(m(heart.y) * 1000));
        v.run(4);
        CHECK(v.c->cities()[town].frozen);
        std::string why;
        std::unique_ptr<C> kept = C::load(continent(), v.c->save(), &why);
        CHECK(kept && kept->cities()[town].frozen && kept->cities()[town].blessing == v.c->cities()[town].blessing);
        v.run(10);
        CHECK(v.c->cities()[town].frozen == (who == T::LightInfantry));
        CHECK((v.c->cities()[town].thawed != 0) == (who != T::LightInfantry));
    }
}

// (They once forgot their town when a chase took them out of its cell, and stood in a field while it was taken.)
TEST(men_of_the_darkness_drawn_far_out_go_home_again_and_defend_it) {
    Village v(0, {T::HeavyInfantry}, 260);
    CHECK(v.town >= 0);
    if (v.town < 0) return;
    v.run(3);
    const C::Stack* g = v.c->findStack(v.guard);
    const C::Stack* b = v.c->findStack(v.band);
    const Vec3 home = continent().cities()[static_cast<size_t>(v.town)].pos;
    const double hx = m(home.x) * 1000, hy = m(home.y) * 1000, bx = b->px - hx, by = b->py - hy, d = std::hypot(bx, by);
    const Vec3 origin = ConquestOrders::origin(*v.c);
    bool put = false;
    for (int32_t k = 2; k < 7 && !put; ++k) {  // a hundred and forty metres out, away from the band
        const double a = std::atan2(by, bx) + k * 0.7853981634, x = hx + std::cos(a) * 140000, y = hy + std::sin(a) * 140000;
        const Vec3 p{Fixed::fromInt(static_cast<int32_t>(x / 1000)) - origin.x, Fixed::fromInt(static_cast<int32_t>(y / 1000)) - origin.y, Fixed::zero()};
        if (!v.c->presentedWorld()->standable(p) || v.c->presentedWorld()->region()->groundAt(p.x, p.y) == Ground::DeepWater) continue;
        ConquestOrders::standAt(*v.c, v.guard, static_cast<int32_t>(x), static_cast<int32_t>(y)), put = true;
    }
    v.run(1);
    const auto out = [&] { g = v.c->findStack(v.guard); return g ? std::hypot(g->px - hx, g->py - hy) / 1000 : 0.0; };
    const double before = out();
    std::string why;
    std::unique_ptr<C> kept = C::load(continent(), v.c->save(), &why);
    CHECK(kept && kept->findStack(v.guard) && kept->findStack(v.guard)->wx == g->wx && g->wx != 0);
    v.run(100);
    std::printf("  a band %.0f m off; put %.0f m out, %.0f m from home after 100 s\n", d / 1000, before, out());
    CHECK(put && before > 100 && out() < 45);
}

TEST(darkness_beasts_serve_it_or_are_their_own_selves) {
    // In its towns and ruins they are corrupted; a lord's are not, nor a temple's guards, nor what is only wild.
    for (T t : {T::WolfRiders, T::Spiders, T::Minotaurs, T::Giants}) CHECK(beast(t) && C::darkened(C::kNeutral, t) && !C::darkened(0, t));
    for (T t : {T::Unicorns, T::Elephants, T::Griffins, T::Pegasi, T::Dragons, T::Bear, T::Hyena}) CHECK(beast(t) && !C::darkened(C::kNeutral, t));
    for (T t : {T::Hero, T::Undead, T::Demons, T::Devils, T::HeavyCavalry}) CHECK(!beast(t) && !C::darkened(C::kNeutral, t));
    // Some of the towns that have five armies have a pack in them, and some have pikes; and the pack knows no fear.
    C::Setup setup{0, 0x02};
    setup.landless = true;
    C c(continent(), 7, setup);
    int packs = 0, pikes = 0;
    for (const C::Stack& s : c.stacks()) {
        if (!s.garrison || s.armies.size() != 5) continue;
        if (beast(s.armies.back().type)) ++packs;
        else ++pikes;
        for (size_t k = 0; k < 4; ++k) CHECK(!beast(s.armies[k].type));
    }
    std::printf("    %d towns with a pack, %d with pikes\n", packs, pikes);
    CHECK(packs > 0 && pikes > 0);
}
