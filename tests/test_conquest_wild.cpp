// The landless war and the wild (engine/sim/src/conquest_wild.cpp, docs/WILD_ILLYRIA.md).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "conquest_orders.h"
#include "illyria/sim/conquest.h"
#include "test.h"

using namespace illyria::sim;
using C = Conquest;
using K = C::Place::Kind;

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

C::Setup wildSetup(uint8_t enemies = 0xFF) {
    C::Setup s{0, enemies};
    s.landless = s.wild = true;
    return s;
}

int32_t apart(int32_t ax, int32_t ay, int32_t bx, int32_t by) { return std::max(std::abs(ax - bx), std::abs(ay - by)); }

int32_t menOf(const C& c, uint32_t stack) {
    int32_t n = 0;
    if (const C::Stack* s = c.findStack(stack))
        for (const Army& a : s->armies)
            for (const Man& m : a.men) n += m.alive();
    return n;
}

bool told(const C& c, uint8_t side, const char* what) {
    return std::any_of(c.deeds().begin(), c.deeds().end(), [&](const C::Deed& d) { return d.side == side && d.text.find(what) != std::string::npos; });
}

const C::Stack* bandOf(const C& c, uint8_t side) {
    for (const C::Stack& s : c.stacks())
        if (s.owner == side) return &s;
    return nullptr;
}

// A war of two lords both sat still by their players, the first one's band standing on the `n`th place of a kind.
struct AtPlace {
    std::unique_ptr<C> c = std::make_unique<C>(continent(), 7, wildSetup(0x02));
    size_t at = 0;
    uint32_t band = 0;
    explicit AtPlace(K kind, int32_t guard = -1) {
        for (uint8_t s = 0; s < c->sides().size(); ++s) c->setHuman(s, true);
        while (at < c->places().size() && (c->places()[at].kind != kind || (guard >= 0 && c->sites()[static_cast<size_t>(c->places()[at].site)].guardian != guard))) ++at;
        const C::Place& p = place();
        band = bandOf(*c, 0)->id;
        C::Stack& s = ConquestOrders::stack(*c, band);
        const Vec3 origin = c->presentedWorld() ? c->presentedWorld()->region()->origin() : Vec3{};
        // Standing about it, on ground that will take them.
        int32_t k = 0;
        s.px = s.wx = p.x, s.py = s.wy = p.y;
        s.cx = p.x / 1000 / C::kCell, s.cy = p.y / 1000 / C::kCell;
        for (Army& a : s.armies)
            for (Man& m : a.men)
                for (;; ++k) {
                    const int32_t x = p.x + (k % 13 - 6) * 1700, y = p.y + (k / 13 % 13 - 6) * 1700;
                    const Vec3 v{Fixed::fromRatio(x, 1000) - origin.x, Fixed::fromRatio(y, 1000) - origin.y, Fixed::zero()};
                    if (k < 169 && !c->presentedWorld()->standable(v)) continue;
                    m.placed = true, m.ax = m.bx = x, m.ay = m.by = y;
                    ++k;
                    break;
                }
    }
    const C::Place& place() const { return c->places()[at]; }
    void keepersGone() {
        if (place().stack) ConquestOrders::begone(*c, place().stack);
    }
    void steps(int32_t n) { for (int32_t i = 0; i < n; ++i) c->step(); }
};

}  // namespace

TEST(nobody_begins_with_a_castle_and_the_camps_are_apart) {
    for (const uint64_t seed : {1ull, 2ull, 3ull, 20261027ull}) {
        C c(continent(), seed, wildSetup());
        std::vector<const C::Stack*> camps;
        for (const C::CityState& t : c.cities()) CHECK(t.owner == C::kNeutral);
        for (uint8_t side = 0; side < 8; ++side) {
            int32_t stacks = 0;
            for (const C::Stack& s : c.stacks()) stacks += s.owner == side;
            CHECK(stacks == 1 && c.sides()[side].seat == -1 && c.sides()[side].alive);
            const C::Stack* s = bandOf(c, side);
            if (!s) continue;
            CHECK(std::any_of(s->armies.begin(), s->armies.end(), [](const Army& a) { return a.hero(); }));
            CHECK(menOf(c, s->id) >= 12);
            int32_t walled = 1000, village = 1000;
            for (size_t i = 0; i < c.cities().size(); ++i) {
                int32_t& d = continent().cities()[i].walled ? walled : village;
                d = std::min(d, apart(s->cx, s->cy, c.cities()[i].cx, c.cities()[i].cy));
            }
            CHECK(walled >= 3 && village >= 2 && village <= 16);  // (by the ports: tests/test_conquest_ports.cpp measures them in metres)
            for (const C::Stack* o : camps) CHECK(apart(s->cx, s->cy, o->cx, o->cy) >= 8);
            camps.push_back(s);
        }
    }
}

TEST(a_first_town_a_seat_and_a_lord_in_the_field_outlives_its_loss) {
    C c(continent(), 7, wildSetup(0x02));
    for (uint8_t s = 0; s < c.sides().size(); ++s) c.setHuman(s, true);
    int32_t walled = -1, village = -1;
    for (size_t i = 0; i < c.cities().size(); ++i) (continent().cities()[i].walled ? walled : village) = static_cast<int32_t>(i);
    ConquestOrders::transfer(c, village, 0);
    CHECK(c.cities()[static_cast<size_t>(village)].owner == 0);
    ConquestOrders::transfer(c, walled, 0);
    CHECK(c.seatOf(0) == walled);
    ConquestOrders::transfer(c, walled, 1);
    CHECK(c.sides()[0].alive);  // (his hero is in the field with his band)
    CHECK(c.cities()[static_cast<size_t>(walled)].owner == 1 && bandOf(c, 0) != nullptr);
}

TEST(the_wild_is_laid_out_fairly_and_a_man_can_come_at_what_is_in_it) {
    for (const uint64_t seed : {1ull, 2ull, 3ull}) {
        C c(continent(), seed, wildSetup());
        std::map<K, int32_t> n;
        const Vec3 origin = c.presentedWorld()->region()->origin();
        for (const C::Place& p : c.places()) {
            ++n[p.kind];
            CHECK(!p.taken && p.found == 0 && (p.gold > 0) == (p.kind != K::Mill && p.kind != K::Well && p.kind != K::Ruin));
            for (const Continent::City& t : continent().cities()) {
                const double dx = p.x / 1000.0 - t.pos.x.toDouble(), dy = p.y / 1000.0 - t.pos.y.toDouble();
                CHECK(dx * dx + dy * dy > t.radius.toDouble() * t.radius.toDouble());
            }
            // Ground for a man within reach of it.
            int32_t room = 0;
            for (int32_t dx = -9; dx <= 9; dx += 3)
                for (int32_t dy = -9; dy <= 9; dy += 3)
                    room += c.presentedWorld()->standable({Fixed::fromRatio(p.x, 1000) - origin.x + Fixed::fromInt(dx), Fixed::fromRatio(p.y, 1000) - origin.y + Fixed::fromInt(dy), Fixed::zero()});
            CHECK(room >= 12);
            if (p.kind == K::Ruin) CHECK(p.stack == 0 && p.wave == 0 && p.site >= 0 && c.ruinAt(p.site) == &p);
            if (p.kind == K::BearCave || p.kind == K::Wreck || p.kind == K::Mill) CHECK(p.stack != 0 && menOf(c, p.stack) > 0);
            if (p.kind == K::Well) CHECK(p.stack == 0);
        }
        std::printf("  seed %d: %zu places, %d caves %d boats %d mills %d hoards %d caches %d wells %d ruins\n", static_cast<int>(seed), c.places().size(), n[K::BearCave], n[K::Wreck], n[K::Mill], n[K::Hoard], n[K::Cache], n[K::Well], n[K::Ruin]);
        CHECK(n[K::Ruin] == 34);
        CHECK(n.size() == static_cast<size_t>(C::kPlaceKinds) && c.places().size() >= 30);
    }
}

TEST(a_hoard_is_found_and_its_gold_carried_off_once) {
    AtPlace s(K::Hoard);
    s.keepersGone();
    const int32_t before = s.c->sides()[0].gold, gold = s.place().gold;
    s.steps(C::kHoldTicks + 3 * C::kThinkTicks);
    CHECK(s.place().taken && (s.place().found & 1) && !(s.place().found & 2));
    CHECK(s.c->sides()[0].gold == before + gold);
    CHECK(told(*s.c, 0, "come on a buried hoard") && told(*s.c, 0, "We dug up a hoard") && !told(*s.c, 1, "hoard"));
    s.steps(2 * C::kHoldTicks);
    CHECK(s.c->sides()[0].gold == before + gold);
}

TEST(what_is_guarded_is_not_taken_while_its_keepers_stand) {
    AtPlace s(K::Wreck);
    CHECK(s.place().stack != 0);
    const int32_t before = s.c->sides()[0].gold;
    s.steps(C::kHoldTicks + 2 * C::kThinkTicks);
    CHECK(s.c->findStack(s.place().stack) == nullptr || (!s.place().taken && s.c->sides()[0].gold == before));
}

TEST(the_book_in_the_mill_makes_better_soldiers_of_those_who_hear_it) {
    AtPlace s(K::Mill);
    s.keepersGone();
    std::map<uint32_t, int32_t> was;
    for (const Army& a : s.c->findStack(s.band)->armies) was[a.id] = a.rank;
    s.steps(C::kHoldTicks + 3 * C::kThinkTicks);
    CHECK(s.place().taken && told(*s.c, 0, "read aloud"));
    for (const Army& a : s.c->findStack(s.band)->armies) CHECK(a.rank == was[a.id] + 1);
}

TEST(a_well_of_life_makes_a_band_whole_and_is_dry_a_while) {
    AtPlace s(K::Well);
    C::Stack& band = ConquestOrders::stack(*s.c, s.band);
    // (Nobody hurt: it is not spent.)
    s.steps(C::kHoldTicks + 3 * C::kThinkTicks);
    CHECK(s.place().dry == 0);
    size_t foot = 0;
    while (band.armies[foot].hero() || band.armies[foot].fullStrength < 6) ++foot;
    const int32_t full = band.armies[foot].fullStrength;
    for (size_t k = 0; k < 3; ++k) ConquestOrders::man(*s.c, s.band, foot, k).hp = 0;  // three of them dead
    ConquestOrders::man(*s.c, s.band, foot, 4).hp = 5;
    ConquestOrders::stack(*s.c, s.band).armies[foot].soldiers = full - 3;
    ConquestOrders::take(*s.c, s.at, 0);
    CHECK(s.place().dry > s.c->tick() && told(*s.c, 0, "made our men whole"));
    const Army& a = s.c->findStack(s.band)->armies[foot];
    CHECK(a.soldiers == full && std::count_if(a.men.begin(), a.men.end(), [](const Man& m) { return m.alive(); }) == full);
    CHECK(std::all_of(a.men.begin(), a.men.end(), [](const Man& m) { return m.hp < 0; }));
    CHECK(!s.place().taken);  // (it fills again)
    std::set<uint32_t> ids;
    for (const Man& m : a.men) CHECK(m.id != 0 && ids.insert(m.id).second);
}

// On the march in the open: something is met by day now and then, by night more often and worse; by the water, the drowned.
TEST(what_is_met_by_day_is_met_oftener_by_night) {
    int32_t met[2] = {}, drowned[2] = {}, dead[2] = {}, brigands[2] = {}, heavy = 0, all = 0;
    for (int night = 0; night < 2; ++night) {
        C c(continent(), 11, wildSetup(0x02));
        for (uint8_t s = 0; s < c.sides().size(); ++s) c.setHuman(s, true);
        // (Out in the open country, far from any town: by the shore of the first broken boat, whose wights are gone.)
        C::Stack& band = ConquestOrders::stack(c, bandOf(c, 0)->id);
        int32_t best = -1;
        for (int32_t cy = 3; cy < c.height() - 3; ++cy)
            for (int32_t cx = 3; cx < c.width() - 3; ++cx) {
                if (c.terrainAt(cx, cy) != Lay::Plain) continue;
                bool wet = false;
                for (int32_t dy = -2; dy <= 2; ++dy)
                    for (int32_t dx = -2; dx <= 2; ++dx) wet = wet || c.terrainAt(cx + dx, cy + dy) == Lay::Water;
                int32_t near = 1000;
                for (const C::CityState& t : c.cities()) near = std::min(near, apart(t.cx, t.cy, cx, cy));
                for (const C::Stack& o : c.stacks())
                    if (o.id != band.id) near = std::min(near, apart(o.cx, o.cy, cx, cy));
                if (wet && near > best) best = near, band.cx = cx, band.cy = cy;
            }
        band.px = C::centre(band.cx) * 1000, band.py = C::centre(band.cy) * 1000;
        CHECK(best >= 4);
        const uint32_t from = static_cast<uint32_t>(night ? C::kNightAt + 300 : 600);
        for (int32_t roll = 0; roll < 1500; ++roll) {
            ConquestOrders::tick(c) = from;
            ConquestOrders::peace(c, 0, 0);
            ConquestOrders::peace(c, 1, UINT32_MAX);
            std::set<uint32_t> were;
            for (const C::Stack& s : c.stacks()) were.insert(s.id);
            ConquestOrders::encounter(c);
            uint32_t came = 0;
            for (const C::Stack& s : c.stacks())
                if (!were.count(s.id)) came = s.id;
            if (!came) continue;
            ++met[night], ++all;
            const C::Stack& foe = *c.findStack(came);
            CHECK(foe.wild == C::Stack::Wild::Roamer && foe.owner == C::kNeutral);
            const UnitType t = foe.armies.front().type;
            drowned[night] += t == UnitType::Wight;
            dead[night] += t == UnitType::Undead || t == UnitType::Ghost;
            brigands[night] += t == UnitType::LightInfantry;
            heavy += menOf(c, came) >= menOf(c, bandOf(c, 0)->id);
            ConquestOrders::begone(c, came);
        }
    }
    std::printf("  of 1500 rolls: by day %d (%d drowned, %d dead, %d brigands), by night %d (%d drowned, %d dead, %d brigands)\n", met[0], drowned[0], dead[0], brigands[0], met[1], drowned[1], dead[1], brigands[1]);
    CHECK(met[0] > 10 && met[1] * 10 > met[0] * 13);  // (by the water, where the days are the worst: one in 34, and by night one in 20)
    CHECK(dead[0] == 0 && dead[1] > 0 && brigands[1] == 0);
    CHECK(heavy == 0);  // (never as many as they are)
}

// The Darkness's beasts are met now and then: wolves, spiders in the woods, a giant or a minotaur alone in the hills; rarer than the rest.
TEST(corrupted_beasts_are_met_seldom_and_each_in_its_own_country) {
    const Lay grounds[3] = {Lay::Plain, Lay::Forest, Lay::Hill};
    for (int night = 0; night < 2; ++night)
        for (const Lay ground : grounds) {
            C c(continent(), 11, wildSetup(0x02));
            for (uint8_t s = 0; s < c.sides().size(); ++s) c.setHuman(s, true);
            C::Stack& band = ConquestOrders::stack(c, bandOf(c, 0)->id);
            std::vector<std::pair<int32_t, int32_t>> spots;  // (all over the land: a beast cannot come at men on every crag)
            for (int32_t cy = 3; cy < c.height() - 3; ++cy)
                for (int32_t cx = 3; cx < c.width() - 3; ++cx) {
                    if (c.terrainAt(cx, cy) != ground) continue;
                    int32_t near = 1000;
                    for (const C::CityState& t : c.cities()) near = std::min(near, apart(t.cx, t.cy, cx, cy));
                    for (const C::Stack& o : c.stacks())
                        if (o.id != band.id) near = std::min(near, apart(o.cx, o.cy, cx, cy));
                    if (near >= 4) spots.push_back({cx, cy});
                }
            CHECK(spots.size() > 10);
            int32_t all = 0, wolves = 0, spiders = 0, great = 0;
            for (size_t roll = 0; roll < 6000; ++roll) {
                const auto [cx, cy] = spots[roll * 7919 % spots.size()];
                band.cx = cx, band.cy = cy, band.px = C::centre(cx) * 1000, band.py = C::centre(cy) * 1000;
                ConquestOrders::tick(c) = static_cast<uint32_t>(night ? C::kNightAt + 300 : 600);
                ConquestOrders::peace(c, 0, 0);
                ConquestOrders::peace(c, 1, UINT32_MAX);
                std::set<uint32_t> were;
                for (const C::Stack& s : c.stacks()) were.insert(s.id);
                ConquestOrders::encounter(c);
                uint32_t came = 0;
                for (const C::Stack& s : c.stacks())
                    if (!were.count(s.id)) came = s.id;
                if (!came) continue;
                ++all;
                const UnitType t = c.findStack(came)->armies.front().type;
                const int32_t n = menOf(c, came);
                if (t == UnitType::WolfRiders) CHECK(n >= 1 && n <= 3);
                if (t == UnitType::Spiders) CHECK(n >= 1 && n <= 4);
                if (t == UnitType::Giants || t == UnitType::Minotaurs) CHECK(n == 1);
                wolves += t == UnitType::WolfRiders, spiders += t == UnitType::Spiders, great += t == UnitType::Giants || t == UnitType::Minotaurs;
                ConquestOrders::begone(c, came);
            }
            const int32_t beasts = wolves + spiders + great;
            std::printf("  %s, %s (%zu spots): %d met, %d wolves, %d spiders, %d great\n", night ? "night" : "day", ground == Lay::Plain ? "plain" : ground == Lay::Forest ? "woods" : "hills", spots.size(), all, wolves, spiders, great);
            CHECK(all > 50 && beasts * 3 < all);
            CHECK(night || ground != Lay::Plain ? beasts > 0 : beasts == 0);
            CHECK(ground == Lay::Forest ? wolves == 0 : spiders == 0);
            CHECK(ground == Lay::Hill || great == 0);
            CHECK(great <= wolves);
        }
}

TEST(a_wild_war_is_deterministic_and_saved_whole) {
    C a(continent(), 5, wildSetup(0x07));
    for (int32_t t = 0; t < 900; ++t) a.step();
    std::string why;
    const std::string text = a.save();
    std::unique_ptr<C> b = C::load(continent(), text, &why);
    CHECK(b != nullptr);
    if (!b) return;
    CHECK(b->setup() == a.setup() && b->places().size() == a.places().size());
    for (size_t i = 0; i < a.places().size(); ++i) {
        const C::Place &p = a.places()[i], &q = b->places()[i];
        CHECK(p.kind == q.kind && p.x == q.x && p.y == q.y && p.gold == q.gold && p.stack == q.stack && p.found == q.found && p.taken == q.taken && p.dry == q.dry && p.site == q.site && p.wave == q.wave);
    }
    for (int32_t t = 0; t < 900; ++t) a.step(), b->step();
    CHECK(a.save() == b->save());
}

namespace {
// The ruin whose guardian is `guard`: AtPlace stands the first lord's band before the first of them.
struct AtRuin : AtPlace {
    explicit AtRuin(int32_t guard) : AtPlace(K::Ruin, guard) {}
    const C::SiteState& site() const { return c->sites()[static_cast<size_t>(place().site)]; }
    int32_t waves() const { return C::ruinWaves(site().guardian); }
    // The band stood so many metres from it, before its stair.
    void standOff(int32_t metres) {
        int32_t x, y;
        c->ruinSpot(place(), 0, -metres * 100, x, y);
        ConquestOrders::standAt(*c, band, x, y);
    }
    void openTomb() {
        C::Order o;
        o.kind = C::Order::Kind::OpenTomb, o.side = 0, o.stack = band;
        c->submit(o);
        steps(1);
    }
};
}  // namespace

TEST(a_ruins_guard_is_at_its_posts_before_anybody_is_near_and_some_stand_on_its_walls) {
    AtRuin s(3);  // (the restless dead: 7 about it, 8 in the tomb)
    CHECK(s.waves() == 2 && !s.c->canSearch(s.band) && !ConquestOrders::search(*s.c, s.band));  // (no dice here)
    // Come up from a long way off, as an army does.
    s.standOff(300);
    s.steps(2 * C::kThinkTicks);
    CHECK(s.place().stack != 0 && s.place().wave == 1 && s.place().open == 0);
    const C::Stack* guard = s.c->findStack(s.place().stack);
    CHECK(guard && guard->owner == C::kNeutral && guard->wild == C::Stack::Wild::Keeper && menOf(*s.c, s.place().stack) == 7);
    if (!guard) return;
    const World& w = *s.c->presentedWorld();
    int32_t high = 0;
    std::map<uint32_t, Vec3> was;
    for (const Army& a : guard->armies)
        for (const Man& m : a.men) {
            const Unit* u = m.unit ? w.findUnit(m.unit) : nullptr;
            CHECK(u && m.post);
            if (!u) continue;
            was[m.id] = u->pos;
            high += (u->pos.z - w.region()->terrain().heightAt(u->pos.x, u->pos.y)).toDouble() > 3;
        }
    CHECK(high >= 5);
    // There they stay, up on the stone, while nobody comes near.
    s.steps(200);
    guard = s.c->findStack(s.place().stack);
    CHECK(guard != nullptr);
    for (const Army& a : guard->armies)
        for (const Man& m : a.men) CHECK(w.findUnit(m.unit)->pos == was[m.id]);
    // The army comes: they are down off the walls on their own feet, unhurt, and at it.
    s.standOff(28);
    s.steps(240);
    guard = s.c->findStack(s.place().stack);
    CHECK(guard != nullptr && told(*s.c, 0, "has seen us"));
    if (guard)
        for (const Army& a : guard->armies)
            for (const Man& m : a.men) CHECK(!m.post || !m.alive());
}

TEST(what_is_in_a_ruins_tomb_waits_for_its_door_and_the_light_brings_the_allies) {
    AtRuin s(3);
    const int32_t gold = s.c->sides()[0].gold;
    s.standOff(28);
    s.steps(2 * C::kThinkTicks);
    CHECK(s.place().stack != 0);
    s.keepersGone();
    s.steps(C::kLullTicks + 200);
    // The guard down, the tomb is shut, and stays so till the player says.
    CHECK(s.place().stack == 0 && s.place().open == 0 && !s.place().taken && told(*s.c, 0, "Its tomb is shut"));
    CHECK(s.c->tombFor(s.band) == &s.place());
    s.openTomb();
    CHECK(s.place().opener == 0);
    for (int32_t t = 0; t < 1500 && !s.place().open; ++t) s.steps(1);
    CHECK(s.place().open != 0 && s.place().stack != 0 && s.place().wave == 2 && !s.c->tombFor(s.band));
    CHECK(menOf(*s.c, s.place().stack) == 8 && told(*s.c, 0, "The tomb is opening"));
    // All of them behind the door while it grinds; then out, one after another, and nobody left on the way.
    const World& w = *s.c->presentedWorld();
    const auto rushing = [&] {
        int32_t n = 0;
        if (const C::Stack* out = s.c->findStack(s.place().stack))
            for (const Army& a : out->armies)
                for (const Man& m : a.men) n += m.unit && w.findUnit(m.unit) && w.findUnit(m.unit)->errand.kind == Unit::Errand::Kind::Rush;
        return n;
    };
    CHECK(rushing() == 8);
    s.steps(C::kDoorTicks - C::kThinkTicks);
    CHECK(rushing() == 8);
    // (No longer than they take to come out: left to it, the band beats the eight of them and takes the place by itself.)
    for (int32_t t = 0; t < 400 && rushing() > 0; ++t) s.steps(1);
    CHECK(rushing() == 0);
    s.keepersGone();
    s.steps(2 * C::kThinkTicks);
    CHECK(s.place().glow != 0 && !s.place().taken && s.c->sides()[0].gold == gold);
    s.standOff(18);
    for (int32_t t = 0; t < 900 && !s.place().taken; ++t) s.steps(1);
    CHECK(s.place().taken && s.place().light != 0 && s.site().searched && s.c->sides()[0].gold >= gold + 200);
    // Those the light brings: over the court, then on their feet in it, the player's own.
    s.steps(2);
    const C::Stack* band = s.c->findStack(s.band);
    const Army* ally = nullptr;
    for (const Army& a : band->armies) if (a.ally) ally = &a;
    CHECK(ally != nullptr);
    if (!ally) return;
    for (const Man& m : ally->men) {
        const Unit* u = m.unit ? w.findUnit(m.unit) : nullptr;
        CHECK(u && u->errand.kind == Unit::Errand::Kind::Descend);
    }
    s.steps(C::kComeDownTicks + 60);
    for (const Army& a : s.c->findStack(s.band)->armies)
        if (a.ally)
            for (const Man& m : a.men) {
                const Unit* u = m.unit ? w.findUnit(m.unit) : nullptr;
                CHECK(u && u->alive() && u->owner == 0 && !u->errand.on() && !m.post);
                if (u) CHECK(std::abs((u->pos.z - w.region()->terrain().heightAt(u->pos.x, u->pos.y)).toDouble()) < 3.2);
            }
    // Once.
    const int32_t after = s.c->sides()[0].gold;
    s.steps(C::kLullTicks + C::kHoldTicks);
    CHECK(s.c->sides()[0].gold == after && s.place().stack == 0);
}

TEST(what_bursts_out_of_a_tomb_throws_aside_whoever_stands_before_the_door) {
    for (const int32_t guard : {2, 5, 6, 7}) {
        AtRuin s(guard);
        s.standOff(28);
        s.steps(2 * C::kThinkTicks);
        s.keepersGone();
        s.steps(C::kLullTicks);
        s.openTomb();
        for (int32_t t = 0; t < 1500 && !s.place().open; ++t) s.steps(1);
        CHECK(s.place().open != 0);
        const World& w = *s.c->presentedWorld();
        int32_t thrown = 0;
        for (int32_t t = 0; t < C::kDoorTicks + 240; ++t) {
            s.steps(1);
            for (const Army& a : s.c->findStack(s.band)->armies)
                for (const Man& m : a.men)
                    if (const Unit* u = m.unit ? w.findUnit(m.unit) : nullptr) thrown += u->alive() && u->offHisFeet();
        }
        CHECK(thrown > 0);  // (whoever opened it stood at the door)
        if (const C::Stack* out = s.c->findStack(s.place().stack))
            for (const Army& a : out->armies)
                for (const Man& m : a.men) {
                    CHECK(!m.post);
                    if (const Unit* u = m.unit ? w.findUnit(m.unit) : nullptr; u && u->alive()) CHECK(w.standable(u->pos));  // (none left in the stone)
                }
    }
}

TEST(a_ruin_gives_nothing_to_men_without_a_hero_and_lets_a_marching_army_by) {
    AtRuin s(0);
    s.standOff(60);
    C::Stack& band = ConquestOrders::stack(*s.c, s.band);
    // On its way elsewhere, well clear of the stones: nothing stirs.
    band.path = {{band.cx, band.cy}, {band.cx + 1, band.cy}};
    band.progress = 0;
    s.steps(2 * C::kThinkTicks);
    CHECK(s.place().stack != 0 && s.place().wave == 1);
    for (const Army& a : s.c->findStack(s.place().stack)->armies)
        for (const Man& m : a.men) CHECK(m.post != 0);
    ConquestOrders::stack(*s.c, s.band).path.clear();
    // Everything beaten; but the hero is dead.
    s.keepersGone();
    s.standOff(25);
    s.steps(C::kLullTicks);
    s.openTomb();
    for (int32_t t = 0; t < 1500 && !s.place().open; ++t) s.steps(1);
    s.steps(2);
    s.keepersGone();
    const C::Stack& left = *s.c->findStack(s.band);
    for (size_t a = 0; a < left.armies.size(); ++a)
        if (left.armies[a].hero()) ConquestOrders::man(*s.c, s.band, a, 0).hp = 0;
    s.steps(3 * C::kHoldTicks);
    CHECK(s.place().open != 0 && !s.place().taken && !s.site().searched);
}

TEST(those_within_a_ruin_stand_on_its_floor_and_come_out_to_fight) {
    AtRuin s(6);  // (9 about it, 5 wights within)
    s.standOff(300);
    s.steps(2 * C::kThinkTicks);
    const World& w = *s.c->presentedWorld();
    const double ground = continent().sites()[static_cast<size_t>(s.place().site)].pos.z.toDouble();
    int32_t within = 0;
    for (const Army& a : s.c->findStack(s.place().stack)->armies)
        for (const Man& m : a.men)
            if (a.type == UnitType::Wight) within += std::abs(w.findUnit(m.unit)->pos.z.toDouble() - ground - 2.64) < 0.1;
    CHECK(within == 5);
    s.standOff(28);
    int32_t down = 0;
    std::set<uint32_t> left;
    for (int32_t t = 0; t < 1500; ++t) {
        s.steps(1);
        if (const C::Stack* g = s.c->findStack(s.place().stack))
            for (const Army& a : g->armies)
                for (const Man& m : a.men)
                    if (const Unit* u = m.unit ? w.findUnit(m.unit) : nullptr; u && a.type == UnitType::Wight && u->pos.z.toDouble() < ground + 1.2) left.insert(m.id);
    }
    down = static_cast<int32_t>(left.size());
    std::printf("  %d of 5 came down into the court\n", down);
    CHECK(down >= 4 || s.c->findStack(s.band) == nullptr);
}

TEST(a_ruins_guard_nobody_troubled_is_gone_when_the_army_is) {
    AtRuin s(3);
    s.standOff(300);
    s.steps(2 * C::kThinkTicks);
    CHECK(s.place().stack != 0);
    s.standOff(600);
    s.steps(2 * C::kThinkTicks);
    CHECK(s.place().stack == 0 && s.place().wave == 0);
}

TEST(a_fight_at_a_ruin_is_saved_at_every_turn_of_it_and_an_older_save_keeps_its_dice) {
    AtRuin s(5);
    std::string why;
    const auto alike = [&](const char* when) {
        std::unique_ptr<C> b = C::load(continent(), s.c->save(), &why);
        CHECK(b != nullptr);
        if (!b) return;
        const C::Place &p = s.place(), &q = b->places()[s.at];
        CHECK(q.wave == p.wave && q.stack == p.stack && q.site == p.site && q.open == p.open && q.glow == p.glow && q.light == p.light && q.opener == p.opener);
        s.steps(90);
        for (int32_t t = 0; t < 90; ++t) b->step();
        const bool same = s.c->save() == b->save();
        if (!same) std::printf("  not alike %s\n", when);
        CHECK(same);
    };
    s.standOff(300);
    s.steps(30);
    alike("at their posts");
    s.standOff(28);
    s.steps(24);
    alike("coming down off the walls");
    s.keepersGone();
    s.steps(C::kLullTicks);
    s.openTomb();
    alike("on the way to the door");
    for (int32_t t = 0; t < 1500 && !s.place().open; ++t) s.steps(1);
    s.steps(20);
    alike("the door opening");
    alike("coming out");
    s.keepersGone();
    s.steps(30);
    alike("in the light");
    s.standOff(18);
    for (int32_t t = 0; t < 900 && !s.place().taken; ++t) s.steps(1);
    CHECK(s.place().taken);
    s.steps(45);
    alike("allies coming down");
    const std::unique_ptr<C> old = C::load(continent(), s.c->save(14), &why);
    CHECK(old != nullptr);
    if (old) CHECK(old->ruinAt(s.place().site) == nullptr && old->places().size() + 34 == s.c->places().size());
}
