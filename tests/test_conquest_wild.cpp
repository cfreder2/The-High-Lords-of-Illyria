// The landless war and the wild (engine/sim/src/conquest_wild.cpp, docs/WILD_ILLYRIA.md).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>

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
            CHECK(walled >= 5 && village >= 3 && village <= 16);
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
    CHECK(met[0] > 10 && met[1] > 2 * met[0]);
    CHECK(dead[0] == 0 && dead[1] > 0 && brigands[1] == 0);
    CHECK(heavy == 0);  // (never as many as they are)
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
};
}  // namespace

TEST(a_ruin_is_fought_for_band_after_band_and_a_hero_claims_it) {
    AtRuin s(3);  // (the restless dead: two bands)
    CHECK(s.waves() == 2 && !s.c->canSearch(s.band));  // (no dice here)
    CHECK(!ConquestOrders::search(*s.c, s.band));
    const int32_t gold = s.c->sides()[0].gold;
    int32_t came = 0;
    for (int32_t w = 1; w <= 2; ++w) {
        for (int32_t t = 0; t < C::kLullTicks + 260 && !s.place().stack; ++t) s.steps(1);
        CHECK(s.place().stack != 0 && s.place().wave == w);
        const C::Stack* out = s.c->findStack(s.place().stack);
        CHECK(out && out->owner == C::kNeutral && out->wild == C::Stack::Wild::Keeper);
        came += menOf(*s.c, s.place().stack);
        CHECK(!s.place().taken && s.c->sides()[0].gold == gold);
        // (Beaten.) The next does not come at once.
        s.keepersGone();
        s.steps(2 * C::kThinkTicks);
        if (w == 1) CHECK(s.place().stack == 0 && s.place().dry > s.c->tick());
    }
    CHECK(came == 30);
    s.steps(C::kHoldTicks + 3 * C::kThinkTicks);
    CHECK(s.place().taken && s.site().searched && s.c->sides()[0].gold >= gold + 200);
    const C::Stack* band = s.c->findStack(s.band);
    bool prize = false;
    for (const Army& a : band->armies) prize = prize || !a.artifacts.empty() || a.ally;
    CHECK(prize && told(*s.c, 0, " and found ") && told(*s.c, 0, "stirs in "));
    // Once.
    const int32_t after = s.c->sides()[0].gold;
    s.steps(C::kLullTicks + C::kHoldTicks);
    CHECK(s.c->sides()[0].gold == after && s.place().stack == 0);
}

TEST(a_ruins_guards_come_out_clear_of_the_men_who_woke_them_and_with_a_warning) {
    for (int32_t guard : {0, 3, 5}) {
        AtRuin s(guard);
        int32_t warned = -1, out = -1;
        for (int32_t t = 0; t < 400 && out < 0; ++t) {
            s.steps(1);
            if (warned < 0 && told(*s.c, 0, "stirs in ")) warned = t;
            if (s.place().stack) out = t;
        }
        CHECK(warned >= 0 && out - warned >= 5 * C::kTicksPerSecond);
        const C::Stack* them = s.c->findStack(s.place().stack);
        const C::Stack* us = s.c->findStack(s.band);
        CHECK(them && us);
        if (!them || !us) continue;
        double near = 1e9;
        for (const Army& a : them->armies)
            for (const Man& m : a.men)
                for (const Army& b : us->armies)
                    for (const Man& n : b.men)
                        if (n.alive()) near = std::min(near, std::hypot(m.ax - n.ax, m.ay - n.ay) / 1000.0);
        std::printf("  guard %d: warned %.1f s before, nearest %.1f m off\n", guard, (out - warned) / 30.0, near);
        CHECK(near > 10);
    }
}

TEST(a_ruin_gives_nothing_to_men_without_a_hero_and_lets_a_marching_army_by) {
    AtRuin s(0);
    C::Stack& band = ConquestOrders::stack(*s.c, s.band);
    // On its way elsewhere: nothing stirs.
    band.path = {{band.cx, band.cy}, {band.cx + 1, band.cy}};
    band.progress = 0;
    s.steps(C::kThinkTicks);
    CHECK(s.place().wave == 0 && s.place().stack == 0);
    ConquestOrders::stack(*s.c, s.band).path.clear();
    // Halted there, and the guard beaten; but the hero is dead.
    for (int32_t t = 0; t < 300 && !s.place().stack; ++t) s.steps(1);
    CHECK(s.place().wave == 1);
    s.keepersGone();
    const C::Stack& left = *s.c->findStack(s.band);
    for (size_t a = 0; a < left.armies.size(); ++a)
        if (left.armies[a].hero()) ConquestOrders::man(*s.c, s.band, a, 0).hp = 0;
    s.steps(3 * C::kHoldTicks);
    CHECK(!s.place().taken && !s.site().searched);
}

TEST(a_fight_at_a_ruin_is_saved_in_its_midst_and_an_older_save_keeps_its_dice) {
    AtRuin s(5);
    s.steps(240);
    CHECK(s.place().wave == 1);
    std::string why;
    std::unique_ptr<C> b = C::load(continent(), s.c->save(), &why);
    CHECK(b != nullptr);
    if (!b) return;
    CHECK(b->places()[s.at].wave == 1 && b->places()[s.at].stack == s.place().stack && b->places()[s.at].site == s.place().site);
    s.steps(300);
    for (int32_t t = 0; t < 300; ++t) b->step();
    CHECK(s.c->save() == b->save());
    const std::unique_ptr<C> old = C::load(continent(), s.c->save(14), &why);
    CHECK(old != nullptr);
    if (old) CHECK(old->ruinAt(s.place().site) == nullptr && old->places().size() + 34 == s.c->places().size());
}
