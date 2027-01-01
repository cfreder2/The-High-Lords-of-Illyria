// Houses and wells are solid, and a man's way goes round them (engine/sim/src/nav.cpp roundHouses, World::wayBetween).
// The owner: "Path finding does not consider buildings." "I can stand in a well."
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
}  // namespace

TEST(a_route_past_a_house_goes_round_it_and_never_through) {
    Conquest c(continent(), 7);
    c.prepareWorld();
    const World& w = *c.world();
    const Vec3 o = w.region()->origin();
    const auto& all = w.region()->obstacles();
    int asked = 0, through = 0, villages = 0;
    for (size_t i = 0; i < continent().cities().size() && villages < 60; ++i) {
        const Continent::City& t = continent().cities()[i];
        if (t.walled) continue;
        ++villages;
        std::vector<const Obstacle*> near;
        for (const Obstacle& h : all)
            if (h.kind == Obstacle::Kind::House && std::hypot((h.pos.x + o.x - t.pos.x).toDouble(), (h.pos.y + o.y - t.pos.y).toDouble()) < 60) near.push_back(&h);
        CHECK(!near.empty());
        for (const Obstacle* h : near) {
            const Fixed off = Fixed::fromInt(4);
            const Vec3 ends[2][2] = {{{h->pos.x - h->halfX - off, h->pos.y, Fixed::zero()}, {h->pos.x + h->halfX + off, h->pos.y, Fixed::zero()}},
                                     {{h->pos.x, h->pos.y - h->halfY - off, Fixed::zero()}, {h->pos.x, h->pos.y + h->halfY + off, Fixed::zero()}}};
            for (const auto& e : ends) {
                if (!w.standable(e[0]) || !w.standable(e[1])) continue;
                ++asked;
                Vec3 at = e[0];
                bool in = false;
                for (const Vec3& p : w.wayBetween(e[0], e[1], Gait::Foot)) {
                    const double len = (p - at).flat().length().toDouble();
                    for (double d = 0; d <= len; d += 0.2) {
                        const double x = at.x.toDouble() + (p.x - at.x).toDouble() * (len > 0 ? d / len : 0), y = at.y.toDouble() + (p.y - at.y).toDouble() * (len > 0 ? d / len : 0);
                        for (const Obstacle* b : near) in = in || (std::abs(x - b->pos.x.toDouble()) < b->halfX.toDouble() - 0.05 && std::abs(y - b->pos.y.toDouble()) < b->halfY.toDouble() - 0.05);
                    }
                    at = p;
                }
                through += in;
            }
        }
    }
    std::printf("  %d ways past houses in %d villages, %d of them through a wall\n", asked, villages, through);
    CHECK(asked > 100);
    CHECK(through == 0);
}

TEST(nobody_stands_in_a_well) {
    Conquest c(continent(), 7);
    c.prepareWorld();
    const World& w = *c.world();
    const Vec3 o = w.region()->origin();
    int wells = 0, open = 0;
    for (size_t i = 0; i < continent().cities().size(); ++i) {
        Vec3 at;
        if (!continent().wellOf(i, at)) continue;
        ++wells;
        open += w.standable({at.x - o.x, at.y - o.y, Fixed::zero()});
    }
    std::printf("  %d wells, %d a man can stand in\n", wells, open);
    CHECK(wells > 40);
    CHECK(open == 0);
}
