// A town's men shot at from farther off than they would go to meet anybody (engine/sim/src/conquest_garrison.cpp): they go out
// at the bowmen if they are strong enough, and get out of the arrows' way if they are not. They do not stand there.
#include <cmath>
#include <cstdio>
#include <memory>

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

// A neutral town, walled or not, and an army of the player's `off` metres from the middle of it, told to shoot its men.
struct Raid {
    std::unique_ptr<C> c;
    int32_t town = -1;
    uint32_t band = 0, guard = 0;
    Raid(bool walled, const std::vector<T>& who, int32_t off) {
        C::Setup setup{0, 0x02};
        setup.landless = true;
        c = std::make_unique<C>(continent(), 7, setup);
        for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);
        c->prepareWorld();
        const World& w = *c->presentedWorld();
        const Vec3 origin = w.region()->origin();
        for (size_t i = 0; i < c->cities().size() && town < 0; ++i) {
            if (continent().cities()[i].walled != walled) continue;
            const C::Stack* there = nullptr;
            for (const C::Stack& s : c->stacks())
                if (s.garrison && s.cx == c->cities()[i].cx && s.cy == c->cities()[i].cy) there = &s;
            if (!there) continue;
            // Dry, open ground to shoot from, on one side of it or another.
            for (int32_t k = 0; k < 8 && town < 0; ++k) {
                const double a = k * 0.7853981634;
                const int32_t x = there->px + static_cast<int32_t>(std::lround(std::cos(a) * off)) * 1000, y = there->py + static_cast<int32_t>(std::lround(std::sin(a) * off)) * 1000;
                bool open = true;
                for (int32_t dx = -6; dx <= 6; dx += 3)
                    for (int32_t dy = -6; dy <= 6; dy += 3) {
                        const Vec3 p{Fixed::fromInt(x / 1000 + dx) - origin.x, Fixed::fromInt(y / 1000 + dy) - origin.y, Fixed::zero()};
                        open = open && w.standable(p) && w.region()->groundAt(p.x, p.y) != Ground::DeepWater;
                    }
                if (!open) continue;
                town = static_cast<int32_t>(i), guard = there->id;
                band = c->raise(0, x / 1000 / C::kCell, y / 1000 / C::kCell, who);
                c->prepareWorld();
                ConquestOrders::standAt(*c, band, x, y);
            }
        }
        c->step();
    }
    const C::Stack& garrison() const { return *c->findStack(guard); }
    int32_t men(uint32_t stack) const {
        int32_t n = 0;
        if (const C::Stack* s = c->findStack(stack))
            for (const Army& a : s->armies)
                for (const Man& m : a.men) n += m.alive();
        return n;
    }
    // The bowmen keep shooting whoever they can see nearest, as a player has them do.
    void shoot(int32_t ticks) {
        for (int32_t t = 0; t < ticks; ++t) {
            if (t % 60 == 0) order();
            c->step();
        }
    }
    void order() {
        const World& w = *c->presentedWorld();
        const C::Stack* s = c->findStack(band);
        const C::Stack* g = c->findStack(guard);
        if (!s || !g) return;
        for (const Army& a : s->armies)
            for (const Man& m : a.men) {
                const Unit* u = m.alive() && m.unit ? w.findUnit(m.unit) : nullptr;
                if (!u || !missileTroop(u->stats) || u->routed) continue;
                const Unit* mark = nullptr;
                for (const Army& b : g->armies)
                    for (const Man& n : b.men)
                        if (const Unit* o = n.alive() && n.unit ? w.findUnit(n.unit) : nullptr; o && !o->routed && (!mark || (o->pos - u->pos).flat().lengthSq() < (mark->pos - u->pos).flat().lengthSq())) mark = o;
                // (He stands and shoots: he is not sent after them.)
                if (!mark || (mark->pos - u->pos).flat().length() > u->stats.ranged.autoRange) continue;
                C::Order o;
                o.kind = C::Order::Kind::Command, o.side = 0;
                o.command.player = 0, o.command.unit = u->id, o.command.type = Command::Type::AttackUnit, o.command.targetUnit = mark->id;
                c->submit(o);
            }
    }
};
}  // namespace

TEST(a_strong_garrison_goes_out_at_a_few_bowmen_who_shoot_at_it) {
    Raid r(true, {T::Archers}, 85);
    CHECK(r.town >= 0);
    if (r.town < 0) return;
    const int32_t bows = r.men(r.band), guards = r.men(r.guard);
    bool out = false;
    for (int32_t s = 0; s < 60 && r.men(r.band) > 0; ++s) r.shoot(30), out = out || r.garrison().answer == C::Stack::Answer::Sally;
    std::printf("  bowmen %d of %d, guards %d of %d\n", r.men(r.band), bows, r.men(r.guard), guards);
    CHECK(out && r.men(r.band) < bows && r.men(r.guard) * 10 > guards * 8);
}

TEST(a_towns_men_too_weak_to_go_out_get_out_of_the_arrows_way) {
    Raid r(true, {T::Archers, T::Archers, T::HeavyInfantry, T::HeavyInfantry, T::HeavyInfantry, T::HeavyInfantry}, 85);  // (a village's do not hide: test_conquest_darkness.cpp)
    CHECK(r.town >= 0);
    if (r.town < 0) return;
    bool cover = false;
    for (int32_t s = 0; s < 30; ++s) r.shoot(30), cover = cover || r.garrison().answer == C::Stack::Answer::Cover;
    const int32_t settled = r.men(r.guard);
    CHECK(settled >= 4);  // (of eight, two bodies of bowmen shooting at them: standing where they were, two were left)
    r.shoot(1200);
    std::printf("  guards: %d when under cover, %d forty seconds on\n", settled, r.men(r.guard));
    CHECK(cover && settled > 0 && r.men(r.guard) * 10 >= settled * 7);
    // Saved while they are at it, and carried on alike.
    std::string why;
    std::unique_ptr<C> b = C::load(continent(), r.c->save(), &why);
    CHECK(b != nullptr);
    if (!b) return;
    for (int32_t t = 0; t < 150; ++t) r.c->step(), b->step();
    CHECK(r.c->save() == b->save());
}

TEST(when_nobody_shoots_any_more_a_towns_men_go_back_to_their_places) {
    Raid r(true, {T::Archers, T::Archers, T::HeavyInfantry, T::HeavyInfantry, T::HeavyInfantry, T::HeavyInfantry}, 85);  // (a village's do not hide: test_conquest_darkness.cpp)
    if (r.town < 0) return;
    r.shoot(600);
    ConquestOrders::begone(*r.c, r.band);
    for (int32_t t = 0; t < 2400; ++t) r.c->step();
    CHECK(r.garrison().answer == C::Stack::Answer::None);
}
