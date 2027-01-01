// Heroes, ruins, temples and sages in the conquest, after Warlords.
#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;

namespace {
const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

using Kind = Continent::Site::Kind;

// Side 0's hero stack (its first stack with a hero).
const Conquest::Stack* heroStack(const Conquest& c, uint8_t side = 0) {
    for (const Conquest::Stack& s : c.stacks())
        if (s.owner == side && !s.garrison)
            for (const Army& a : s.armies)
                if (a.hero()) return &s;
    return nullptr;
}

// The nearest site of a kind the stack can walk to.
int32_t nearestSite(Conquest& c, const Conquest::Stack& s, Kind kind) {
    int32_t best = 1 << 30, which = -1;
    for (size_t k = 0; k < c.sites().size(); ++k) {
        const Conquest::SiteState& st = c.sites()[k];
        if (st.kind != kind || st.searched) continue;
        const int32_t d = std::max(std::abs(st.cx - s.cx), std::abs(st.cy - s.cy));
        if (d < best) {
            best = d;
            which = static_cast<int32_t>(k);
        }
    }
    return which;
}

// Marches a stack to a cell and waits until it is there (or the days run out).
bool march(Conquest& c, uint32_t id, int32_t cx, int32_t cy) {
    if (!ConquestOrders::move(c, id, cx, cy)) return false;
    for (int t = 0; t < Conquest::kTicksPerDay * 40; ++t) {
        const Conquest::Stack* s = c.findStack(id);
        if (!s) return false;
        if (s->cx == cx && s->cy == cy && s->path.empty()) return true;
        c.step();
    }
    return false;
}
}  // namespace

TEST(every_site_is_reached_on_foot) {
    // A hero walks with his stack: every site's cell is open to walkers
    // (neither water nor mountain) and a stack on foot can march there from
    // some town (the mountains' sites by their passes, the Drowned Abbey by
    // the Spit, the Seer's Tower from the towns on its isle).
    Conquest c(continent(), 1);
    std::vector<uint32_t> walkers;
    for (const Conquest::CityState& t : c.cities()) walkers.push_back(c.raise(0, t.cx, t.cy, {UnitType::LightInfantry}));
    int reached = 0;
    for (size_t i = 0; i < c.sites().size(); ++i) {
        const Conquest::SiteState& s = c.sites()[i];
        const Lay lay = c.terrainAt(s.cx, s.cy);
        bool there = false;
        for (size_t k = 0; k < walkers.size() && !there; ++k) there = ConquestOrders::move(c, walkers[k], s.cx, s.cy);
        if (lay == Lay::Water || lay == Lay::Mountain || !there)
            std::printf("  %s (cell %d, %d): %s\n", continent().sites()[i].name.c_str(), s.cx, s.cy, there ? "on a closed cell" : "no way there on foot");
        CHECK(lay != Lay::Water && lay != Lay::Mountain);
        CHECK(there);
        reached += there;
    }
    CHECK(reached == 40);
}

TEST(a_ruin_is_searched_once_and_its_hero_may_fall) {
    // Some conquests: march side 0's hero to the nearest ruin and search it. (The road is fought for, and a hero often does
    // not arrive, and with roads to every town the computer lords' heroes reach the nearest ruin first more often: over 60 seeds 6 won before the roads (the hero dead on the road in 54, the walk 12 days), 3 after (46 beaten to it, 10 dead, 9 days), so conquests are taken, up to 120, until three have.)
    int won = 0, fell = 0, artifacts = 0, allies = 0, gold = 0;
    // (Each seed a realm's hero in turn: side 0's alone before fliers were left out of the game. The Throne's lord now rides
    // with unicorns where his pegasi were, and on the way to his nearest ruin, past the village at 25,43, its levy cuts him
    // down on every seed while his stack stands by; the other realms' heroes are sent as well.)
    for (uint64_t seed = 1; seed <= 120 && won < 3; ++seed) {
        const uint8_t side = static_cast<uint8_t>((seed - 1) % 8);
        Conquest c(continent(), seed);
        c.setHuman(side, true);
        const Conquest::Stack* s = heroStack(c, side);
        CHECK(s != nullptr);
        if (!s) return;
        const uint32_t id = s->id;
        const int32_t ruin = nearestSite(c, *s, Kind::Ruin);
        CHECK(ruin >= 0);
        const Conquest::SiteState site = c.sites()[static_cast<size_t>(ruin)];
        CHECK(!c.canSearch(id));  // nothing to search at home
        if (!march(c, id, site.cx, site.cy) || c.sites()[static_cast<size_t>(ruin)].searched) continue;  // beaten to it
        if (!c.findStack(id)) continue;
        bool alive = false;  // (the road is fought for now: a hero may not arrive)
        for (const Army& a : c.findStack(id)->armies) alive = alive || a.hero();
        if (!alive) continue;
        CHECK(c.canSearch(id));
        const Conquest::Stack before = *c.findStack(id);
        const int32_t goldBefore = c.sides()[side].gold;
        CHECK(ConquestOrders::search(c, id));
        const Conquest::Stack* after = c.findStack(id);
        const Army* hero = nullptr;
        for (const Army& a : after->armies)
            if (a.hero()) hero = &a;
        if (!hero) {
            // Fallen: the ruin keeps its guardian for the next hero.
            ++fell;
            CHECK(!c.sites()[static_cast<size_t>(ruin)].searched);
            CHECK(!c.canSearch(id));
            continue;
        }
        ++won;
        CHECK(c.sites()[static_cast<size_t>(ruin)].searched);
        CHECK(hero->kills > 0);
        const bool gotGold = c.sides()[side].gold > goldBefore, gotArtifact = !hero->artifacts.empty(),
                   gotAllies = after->armies.size() > before.armies.size();
        CHECK(gotGold + gotArtifact + gotAllies == 1);  // one reward
        gold += gotGold;
        artifacts += gotArtifact;
        allies += gotAllies;
        // (a battle or command item; sandals and the purse help elsewhere)
        if (gotArtifact && Conquest::artifacts()[hero->artifacts.back()].battle + Conquest::artifacts()[hero->artifacts.back()].command > 0)
            CHECK(Conquest::strength(*hero) + Conquest::command(*hero) > 4 + hero->rank);
        for (const Army& a : after->armies)
            if (!a.hero() && a.ally) CHECK(a.type == UnitType::Undead || a.type == UnitType::Wizards || a.type == UnitType::Devils ||
                                           a.type == UnitType::Archons || a.type == UnitType::Dragons ||
                                           a.type == UnitType::Demons);
        // Once: the ruin is empty now.
        const int32_t g = c.sides()[side].gold;
        CHECK(!c.canSearch(id));
        CHECK(!ConquestOrders::search(c, id));
        CHECK(c.sides()[side].gold == g);
        CHECK(!c.deeds().empty());
    }
    std::printf("  ruins: %d won (%d gold, %d artifacts, %d allies), %d heroes fell\n", won, gold, artifacts, allies, fell);
    CHECK(won > 0);
}

TEST(a_temple_blesses_each_army_once) {
    Conquest c(continent(), 2);
    // Nobody else moves: a computer hero standing on the temple would make it a battle.
    for (size_t s = 0; s < c.sides().size(); ++s) c.setHuman(static_cast<uint8_t>(s), true);
    // A stack in the city nearest a temple, marched there (any stack is
    // blessed, hero or not; mountains close some routes, so try each temple).
    uint32_t id = 0;
    int32_t temple = -1;
    for (size_t k = 0; k < c.sites().size() && temple < 0; ++k) {
        const Conquest::SiteState st = c.sites()[k];
        if (st.kind != Kind::Temple) continue;
        int32_t best = 1 << 30, city = -1;
        for (size_t i = 0; i < c.cities().size(); ++i) {
            const int32_t d = std::max(std::abs(c.cities()[i].cx - st.cx), std::abs(c.cities()[i].cy - st.cy));
            if (d < best) best = d, city = static_cast<int32_t>(i);
        }
        id = c.grant(city, 0, UnitType::LightInfantry, 2);
        if (march(c, id, st.cx, st.cy)) temple = static_cast<int32_t>(k);
    }
    CHECK(temple >= 0);
    if (temple < 0) return;
    std::vector<int32_t> before;
    for (const Army& a : c.findStack(id)->armies) before.push_back(Conquest::strength(a));
    CHECK(c.canSearch(id));
    CHECK(ConquestOrders::search(c, id));
    const Conquest::Stack* after = c.findStack(id);
    CHECK(after->armies.size() == before.size());
    for (size_t k = 0; k < after->armies.size() && k < before.size(); ++k) {
        CHECK(after->armies[k].blessings == 1);
        CHECK(Conquest::strength(after->armies[k]) == std::min(9, before[k] + 1));
    }
    // Only once per temple.
    CHECK(!c.canSearch(id));
    CHECK(!ConquestOrders::search(c, id));
    for (const Army& a : c.findStack(id)->armies) CHECK(a.blessings == 1);
}

TEST(the_computer_explores_and_hires_heroes) {
    Conquest c(continent(), 4);
    for (int t = 0; t < Conquest::kTicksPerDay * 20; ++t) c.step();
    int searched = 0, hired = 0, blessed = 0, found = 0, fell = 0;
    for (const Conquest::SiteState& s : c.sites()) searched += s.kind == Kind::Ruin && s.searched;
    for (const Conquest::Deed& d : c.deeds()) {
        hired += d.text.find("took service") != std::string::npos;
        blessed += d.text.find("blessed") != std::string::npos;
        found += d.text.find(" found the ") != std::string::npos;
        fell += d.text.find(" fell to ") != std::string::npos;
    }
    std::printf("  20 days: %d ruins searched (%d artifacts), %d heroes fell, %d hired, %d blessings\n", searched, found, fell, hired, blessed);
    CHECK(searched >= 4);
    CHECK(hired >= 1);
}

TEST(the_player_is_offered_a_hero_for_gold) {
    // Side 0 takes two more towns (heroes serve lords of more than two cities
    // each), then waits for a hero to offer their sword.
    Conquest c(continent(), 3);
    c.setHuman(0, true);
    const Conquest::Stack* home = heroStack(c);
    CHECK(home != nullptr);
    if (!home) return;
    const uint32_t id = home->id;
    // (Two neutral towns handed over: how they are taken is the fights' own business.)
    for (int town = 0; town < 2; ++town) {
        const Conquest::Stack* s = c.findStack(id);
        int32_t target = -1, best = 1 << 30;
        for (size_t i = 0; i < c.cities().size(); ++i) {
            const Conquest::CityState& city = c.cities()[i];
            const int32_t d = std::abs(city.cx - s->cx) + std::abs(city.cy - s->cy);
            if (city.owner == Conquest::kNeutral && d < best) {
                best = d;
                target = static_cast<int32_t>(i);
            }
        }
        CHECK(target >= 0);
        c.grant(target, 0, UnitType::LightInfantry, 1);
    }
    CHECK(c.citiesOwned(0) == 3);
    // The other lords hold still meanwhile (else one may retake a town).
    for (uint8_t side = 1; side < Continent::kFactionCount; ++side) c.setHuman(side, true);
    for (int t = 0; t < Conquest::kTicksPerDay * 60 && !c.offer(0).open; ++t) c.step();
    CHECK(c.offer(0).open);
    if (!c.offer(0).open) return;
    const Conquest::Offer o = c.offer(0);
    std::printf("  day %u: %s offers their sword for %d gold\n", c.day() + 1, o.name.c_str(), o.price);
    CHECK(o.price >= 250 + 60 * o.rank);  // dearer with a hero already on the payroll, and for each level behind them
    CHECK(o.rank >= 0 && o.rank <= 2);
    CHECK(o.companions >= 1 && o.companion != UnitType::Count);  // nobody comes alone
    const auto heroes = [&] {
        int n = 0;
        for (const Conquest::Stack& s : c.stacks())
            if (s.owner == 0)
                for (const Army& a : s.armies) n += a.hero();
        return n;
    };
    const int32_t gold = c.sides()[0].gold;
    const int n = heroes();
    if (gold < o.price) {
        CHECK(!ConquestOrders::hire(c, 0, true));  // cannot afford it
        CHECK(ConquestOrders::hire(c, 0, false));
        CHECK(!c.offer(0).open);
        return;
    }
    CHECK(ConquestOrders::hire(c, 0, true));
    CHECK(heroes() == n + 1);
    int found = 0, squads = 0;
    for (const Conquest::Stack& s : c.stacks())
        for (const Army& a : s.armies) {
            if (s.owner != 0) continue;
            if (a.hero() && a.name == o.name) {
                ++found;
                CHECK(a.rank == o.rank && a.kills == heroRankKills(o.rank));
                for (const Man& m : a.men) CHECK(m.rank == o.rank && m.kills == a.kills);
            }
            squads += a.type == o.companion && a.ally && a.name.find(" of " + o.name) != std::string::npos;
        }
    CHECK(found == 1 && squads == o.companions);
    CHECK(c.sides()[0].gold == gold - o.price);
    CHECK(!c.offer(0).open);
    CHECK(!ConquestOrders::hire(c, 0, true));
}

TEST(a_lord_with_no_hero_left_is_offered_one_sooner_and_some_have_fought_before) {
    // Dawns alone. With his one town and his hero living a lord is offered nobody; with no hero, one about one dawn in
    // four. What is offered is of the first to third level, dearer for it, and never comes alone.
    Conquest c(continent(), 3);
    c.setHuman(0, true);
    for (int k = 0; k < 100; ++k) {
        ConquestOrders::questsDawn(c);
        CHECK(!c.offer(0).open);
    }
    std::vector<std::pair<uint32_t, uint32_t>> lords;
    for (const Conquest::Stack& s : c.stacks())
        for (const Army& a : s.armies)
            if (s.owner == 0 && a.hero()) lords.push_back({s.id, a.id});
    CHECK(!lords.empty());
    for (const auto& [stack, army] : lords) ConquestOrders::lose(c, stack, army);
    int offers = 0, level[3] = {}, two = 0;
    constexpr int kDawns = 800;
    for (int k = 0; k < kDawns; ++k) {
        ConquestOrders::questsDawn(c);
        const Conquest::Offer& o = c.offer(0);
        if (!o.open) continue;
        ++offers;
        CHECK(o.rank >= 0 && o.rank <= 2 && o.companions >= 1 && o.companion != UnitType::Count);
        CHECK(o.price >= 150 + 60 * o.rank && o.price <= 250 + 60 * o.rank);
        ++level[std::clamp(o.rank, 0, 2)];
        two += o.companions == 2;
    }
    std::printf("  %d dawns with no hero: %d offers (level 1: %d, 2: %d, 3: %d; %d with two squads)\n", kDawns, offers, level[0], level[1], level[2], two);
    CHECK(offers > kDawns / 5 && offers < kDawns * 3 / 10);
    CHECK(level[0] > level[1] && level[1] > 0 && level[2] > 0 && two > 0);
}
