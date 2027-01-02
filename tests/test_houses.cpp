// Houses and wells are solid, and a man's way goes round them (engine/sim/src/nav.cpp roundHouses, World::wayBetween).
// The owner: "Path finding does not consider buildings." "I can stand in a well."
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "illyria/game/roofs.h"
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

TEST(nobody_stands_in_a_wood_pile_or_anything_else_about_a_house) {
    Conquest c(continent(), 7);
    c.prepareWorld();
    const World& w = *c.world();
    const Vec3 o = w.region()->origin();
    int things[6] = {}, open = 0;
    for (size_t i = 0; i < continent().cities().size(); ++i)
        for (const Continent::YardThing& t : continent().yardOf(i)) {
            ++things[static_cast<int>(t.kind)];
            open += w.standable({t.middle.x - o.x, t.middle.y - o.y, Fixed::zero()});
        }
    std::printf("  %d wells, %d wood piles, %d carts, %d stalls, %d fences, %d barrels; %d a man can stand in\n", things[0], things[1], things[2], things[3], things[4], things[5], open);
    for (const int n : things) CHECK(n > 5);
    CHECK(open == 0);
}

TEST(nobody_and_nothing_is_in_a_keep) {
    // No tree grows in one (the owner found one, and his new men about it with no way out), and nobody can be set down there.
    Conquest c(continent(), 7);
    c.prepareWorld();
    const World& w = *c.world();
    const Region& r = *w.region();
    CHECK(r.keeps().size() > 40);
    int trees = 0, open = 0;
    for (const Obstacle& o : r.obstacles()) trees += (o.kind == Obstacle::Kind::Pine || o.kind == Obstacle::Kind::Oak) && r.inKeep(o.pos, Fixed::fromInt(2));
    for (const Region::KeepBlock& k : r.keeps())
        for (int x = -2; x <= 2; ++x)
            for (int y = -2; y <= 2; ++y) open += w.standable(k.centre + Vec3{k.half * Fixed::fromRatio(x, 4), k.half * Fixed::fromRatio(y, 4), Fixed::zero()});
    CHECK(trees == 0);
    CHECK(open == 0);
    // One who is in one all the same (an old save) is put outside it at once.
    WorldConfig cfg;
    cfg.region = std::shared_ptr<const Region>(std::shared_ptr<const Region>{}, w.region());  // (the Conquest keeps it)
    World old(cfg);
    std::vector<EntityId> men;
    for (size_t i = 0; i < 12; ++i) men.push_back(old.spawnUnit(0, r.keeps()[i].centre, {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(UnitType::HeavyInfantry)));
    for (int t = 0; t < 5; ++t) old.step({});
    for (const EntityId id : men) CHECK(!r.inKeep(old.units()[id - 1].pos, Fixed::one()));
}

TEST(the_cameras_eye_goes_over_a_keep_and_never_into_one) {
    Conquest c(continent(), 7);
    c.prepareWorld();
    const Region& r = *c.world()->region();
    illyria::game::Roofs roofs;
    roofs.build(r);
    for (const Region::KeepBlock& k : r.keeps()) {
        const float x = static_cast<float>(k.centre.x.toDouble()), y = static_cast<float>(k.centre.y.toDouble()), top = static_cast<float>(k.top.toDouble());
        const float half = static_cast<float>(k.half.toDouble()), ax = static_cast<float>(k.axis.x.toDouble()), ay = static_cast<float>(k.axis.y.toDouble());
        CHECK(roofs.at(x, y) > top);
        CHECK(roofs.at(x + ax * half, y + ay * half) > top);
        // (Up by steps as it comes to one, not at a jump.)
        float last = roofs.at(x, y);
        for (float d = 0; d < 12; d += 0.25f) {
            const float h = roofs.at(x + ax * d, y + ay * d);
            if (h < -1e8f) break;
            CHECK(std::fabs(h - last) < 24);
            last = h;
        }
    }
}
