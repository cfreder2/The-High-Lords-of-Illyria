// Each realm's own country (edges.h realmLand): its men strike harder and march quicker on it, in the battle
// (World::onOwnLand) and on the conquest map (Conquest::landAt, the march); and the three kinds of place the
// continent has (docs/MAP.md): capitals, walled towns set at the narrow places, and open villages.
#include <algorithm>
#include <cstdio>

#include "illyria/sim/conquest.h"
#include "illyria/sim/edges.h"
#include "illyria/sim/world.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}
// How far a light infantryman of this side walks east over a level plain in ten seconds.
Fixed walked(uint8_t land) {
    WorldConfig cfg;
    cfg.seed = 3;
    cfg.sideLand[0] = land;
    World w(cfg);
    const EntityId id = w.spawnUnit(0, {m(100), m(100), Fixed::zero()}, {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(UnitType::LightInfantry));
    const Command go{0, id, Command::Type::Move, {m(400), m(100), Fixed::zero()}};
    w.step(std::span(&go, 1));
    for (int t = 0; t < 10 * kTicksPerSecond; ++t) w.step({});
    return w.findUnit(id)->pos.x - m(100);
}
}  // namespace

TEST(a_man_marches_quicker_and_strikes_harder_on_his_realms_country) {
    const Fixed plain = walked(0), own = walked(kLandOpen), other = walked(kLandForest);
    std::printf("  ten seconds over a level plain: %.1f m with no country, %.1f m in his own, %.1f m in another's\n", plain.toDouble(), own.toDouble(),
                other.toDouble());
    CHECK(other == plain);
    // kRealmPacePct quicker, to the centimetre a tick allows.
    CHECK(abs(own * 100 - plain * (100 + kRealmPacePct)) < m(20));
    WorldConfig cfg;
    cfg.sideLand[0] = kLandOpen;
    cfg.sideLand[1] = kLandForest;
    World w(cfg);
    const EntityId a = w.spawnUnit(0, {m(50), m(50), Fixed::zero()}, {Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(UnitType::LightInfantry));
    const EntityId b = w.spawnUnit(1, {m(60), m(50), Fixed::zero()}, {-Fixed::one(), Fixed::zero(), Fixed::zero()}, unitStats(UnitType::LightInfantry));
    CHECK(w.edgesOf(*w.findUnit(a)).realm == kEdgeRealmPct);
    CHECK(w.edgesOf(*w.findUnit(b)).realm == 0);
    CHECK(w.edgesOf(*w.findUnit(a)).total() <= kEdgeCapPct);
}

TEST(the_conquest_reckons_a_realms_country_as_the_battle_does) {
    Conquest c(continent(), 5);
    // The Sylvaran Elves (faction 4) in a wood, and on a plain; the Aurelian Throne (0) the other way about.
    int32_t wood[2] = {-1, -1}, plain[2] = {-1, -1};
    for (int32_t y = 0; y < c.height(); ++y)
        for (int32_t x = 0; x < c.width(); ++x) {
            // (A wood with more wood east of it, to march through.)
            if (c.terrainAt(x, y) == Lay::Forest && wood[0] < 0 && x + 1 < c.width() && c.terrainAt(x + 1, y) == Lay::Forest) wood[0] = x, wood[1] = y;
            if (c.terrainAt(x, y) == Lay::Plain && plain[0] < 0) plain[0] = x, plain[1] = y;
        }
    CHECK(wood[0] >= 0 && plain[0] >= 0);
    const uint32_t elves = c.raise(4, wood[0], wood[1], {UnitType::LightInfantry});
    const uint32_t knights = c.raise(0, wood[0], wood[1], {UnitType::LightInfantry});
    const auto edge = [&](uint32_t stack, uint8_t owner, const int32_t at[2]) {
        const Conquest::Stack* s = c.findStack(stack);
        std::vector<const Army*> armies;
        for (const Army& a : s->armies) armies.push_back(&a);
        return c.stackEdges(armies, owner, at[0], at[1], false).realm;
    };
    CHECK(edge(elves, 4, wood) == kEdgeRealmPct);
    CHECK(edge(elves, 4, plain) == 0);
    CHECK(edge(knights, 0, wood) == 0);
    CHECK(edge(knights, 0, plain) == kEdgeRealmPct);
    // And they march it quicker: the same step into a wood takes the elves less time.
    const Conquest::Stack& e = *c.findStack(elves);
    const Conquest::Stack& k = *c.findStack(knights);
    int32_t quicker = 0, steps = 0;
    for (int32_t dy = -1; dy <= 1; ++dy)
        for (int32_t dx = -1; dx <= 1; ++dx) {
            const int32_t x = wood[0] + dx, y = wood[1] + dy;
            if ((!dx && !dy) || c.terrainAt(x, y) != Lay::Forest) continue;
            const int32_t te = c.stepTime(e, wood[0], wood[1], x, y), tk = c.stepTime(k, wood[0], wood[1], x, y);
            if (te == Conquest::kClosed || tk == Conquest::kClosed) continue;
            ++steps;
            quicker += te < tk;
        }
    std::printf("  %d of %d steps through the wood are quicker for the elves\n", quicker, steps);
    CHECK(steps > 0 && quicker == steps);
}

TEST(no_two_lords_start_side_by_side_and_none_starts_poor) {
    // Each neutral place counted for the capital nearest it (as the crow flies): every lord has a handful, and
    // the richest start is no more than three times the poorest.
    const auto& cs = continent().cities();
    Conquest c(continent(), 5);
    int32_t places[8] = {}, gold[8] = {};
    Fixed closest = m(100000);
    for (size_t i = 0; i < cs.size(); ++i) {
        if (cs[i].capital) {
            for (size_t j = 0; j < i; ++j)
                if (cs[j].capital) closest = min(closest, (cs[i].pos - cs[j].pos).flat().length());
            continue;
        }
        size_t best = 0;
        for (size_t k = 0; k < 8; ++k)
            if ((cs[k].pos - cs[i].pos).flat().lengthSq() < (cs[best].pos - cs[i].pos).flat().lengthSq()) best = k;
        ++places[cs[best].owner];
        gold[cs[best].owner] += c.cities()[i].income;
    }
    for (int f = 0; f < 8; ++f) std::printf("  %-22s %2d places, %3d gold a day\n", Continent::factions()[static_cast<size_t>(f)].name.c_str(), places[f], gold[f]);
    std::printf("  the nearest two capitals are %.0f m apart\n", closest.toDouble());
    CHECK(closest >= m(450));
    CHECK(*std::min_element(places, places + 8) >= 5);
    CHECK(*std::max_element(gold, gold + 8) <= *std::min_element(gold, gold + 8) * 3);
}

TEST(a_capital_whose_lord_is_not_in_the_war_trains_its_own_realms_kinds) {
    // The player is the Aurelian Throne; the Ironhold Dwarves (faction 2) are left out: Deepforge stands neutral, and
    // what it would train is the dwarves' (grenadiers), not the player's.
    Conquest c(continent(), 5, Conquest::Setup{0, static_cast<uint8_t>(0xFF & ~(1u << 2))});
    for (size_t i = 0; i < c.cities().size(); ++i) {
        const Continent::City& city = continent().cities()[i];
        if (!city.capital || city.owner != 2) continue;
        CHECK(c.cities()[i].owner == Conquest::kNeutral);
        bool grenadiers = false, knights = false;
        for (const Conquest::Option& o : c.cities()[i].options) grenadiers = grenadiers || o.type == UnitType::DwarfGrenadier, knights = knights || o.type == UnitType::HeavyCavalry;
        CHECK(grenadiers && !knights);
    }
}
