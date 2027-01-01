// Common and rare troops (docs/GAME_DESIGN.md §4.2.4, "Every soldier counts").
// Cities train only common troops, slowly and dearly. Rare ones (heroes,
// beasts, monsters, the allies of the ruins, Myth's specialists) are never
// trained: they march with each realm's hero at the start, wait in a few
// cities as a one-off levy, guard the temples, ride with heroes for hire and
// join heroes from the ruins. Each that falls is gone for good.
#include <algorithm>

#include "illyria/sim/conquest.h"
#include "illyria/sim/noise.h"

namespace illyria::sim {

namespace {

using T = UnitType;

// Each realm's rare troops: those beside its hero at the start, and the levy
// its capital holds (that many armies, mustered once each). While fliers are out of the game (units.h kFliersInPlay) a
// realm's wings are the ground troops named beside them (fielded), at the same strength and levy price: the Aurelian
// Throne's knights ride unicorns, the Ironhold Dwarves keep minotaurs in their deep halls, the Sylvaran Elves ride
// unicorns only. Every other table of this file names a flier with fielded() and its stand-in (units.h groundStandIn).
struct RealmRare {
    std::vector<UnitType> start;
    UnitType levy;
    int32_t levies;
};
const RealmRare& realmRare(uint8_t side) {
    static const RealmRare kRealms[] = {
        // Aurelian Throne: knights on winged horses (on unicorns, while fliers are out)
        {{fielded(T::Pegasi, T::Unicorns)}, fielded(T::Pegasi, T::Unicorns), 1},
        {{T::Giants, T::Giants}, T::Giants, 1},  // Highcrag Giants
        // Ironhold Dwarves: griffin riders (the minotaurs of their deep halls, while fliers are out; their grenadiers are trained)
        {{fielded(T::Griffins, T::Minotaurs), fielded(T::Griffins, T::Minotaurs)}, fielded(T::Griffins, T::Minotaurs), 1},
        {{T::Minotaurs, T::Berserker}, T::Berserker, 2},                      // Orcs of Grath
        {{T::Unicorns, fielded(T::Pegasi, T::Unicorns)}, T::Unicorns, 1},  // Sylvaran Elves (two of unicorns, while fliers are out)
        {{T::Elephants}, T::Elephants, 1},                // Sunreach Riders
        {{T::Wizards, T::Journeyman}, T::Journeyman, 2},  // Moonward Order: mages and healers
        {{T::Spiders, T::Minotaurs}, T::Spiders, 2},      // Lord Malvoren
    };
    return kRealms[side % 8];
}

// The levies a town may hold, after the land around it; about one town in twelve has one.
constexpr UnitType kHillLevies[] = {T::Giants, fielded(T::Griffins), T::Minotaurs};
constexpr UnitType kWoodLevies[] = {T::Spiders, T::Unicorns, T::Berserker};
constexpr UnitType kPlainLevies[] = {T::Elephants, fielded(T::Pegasi), T::Unicorns};
constexpr int32_t kLevyOdds = 12;

// The rare troops who come with a hero for hire (one time in three; else common ones, offerCompanions), and the temples' guards.
constexpr UnitType kCompanions[] = {fielded(T::Griffins), fielded(T::Pegasi), T::Unicorns, T::Wizards, T::Berserker, T::Journeyman};
constexpr int32_t kCompanionCount = static_cast<int32_t>(sizeof kCompanions / sizeof kCompanions[0]);
struct Guard {
    UnitType type;
    int32_t count;
};
// (While fliers are out, the archons' temple is kept by its white elephants, strength 7, not by the archons' stand-in from
// the pit; the pegasi's by unicorns.)
constexpr Guard kTempleGuards[] = {{fielded(T::Archons, T::Elephants), 1}, {T::Journeyman, 2}, {T::Unicorns, 1}, {fielded(T::Pegasi), 1}};
// The allies found in ruins (Conquest::search), for sources().
constexpr UnitType kRuinAllies[] = {T::Undead, T::Wizards, T::Devils, fielded(T::Archons), fielded(T::Dragons), T::Demons};

Conquest::Option levy(UnitType t, int32_t count) {
    // Three days and five gold a point of strength to muster each army.
    Conquest::Option o{t, 3, 5 * warlordsStrength(t)};
    o.left = count;
    return o;
}

}  // namespace

bool Conquest::trainable(UnitType t) {
    switch (t) {
        case T::LightInfantry:
        case T::HeavyInfantry:
        case T::Archers:
        case T::Pikemen:
        case T::LightCavalry:
        case T::HeavyCavalry:
        case T::DwarfGrenadier:  // the one dwarf, where the legion was
        case T::WolfRiders:
        case T::Warrior:
        case T::Catapult: return true;  // siege engines: built at three capitals, or no wall would ever fall
        default: return false;
    }
}

uint8_t Conquest::sources(UnitType t) {
    if (t == T::Hero) return kFromStart | kFromHire;
    if (trainable(t)) return 0;
    uint8_t m = 0;
    for (uint8_t s = 0; s < 8; ++s) {
        const RealmRare& r = realmRare(s);
        for (UnitType u : r.start) m |= u == t ? kFromStart : 0;
        m |= r.levy == t ? kFromLevy : 0;
    }
    for (UnitType u : kHillLevies) m |= u == t ? kFromLevy : 0;
    for (UnitType u : kWoodLevies) m |= u == t ? kFromLevy : 0;
    for (UnitType u : kPlainLevies) m |= u == t ? kFromLevy : 0;
    for (UnitType u : kRuinAllies) m |= u == t ? kFromRuin : 0;
    for (const Guard& g : kTempleGuards) m |= g.type == t ? kFromTemple : 0;
    for (UnitType u : kCompanions) m |= u == t ? kFromHire : 0;
    return m;
}

UnitType Conquest::templeGuard(uint8_t bit, int32_t& count) {
    int32_t k = 0;
    while (bit > 1) {
        bit = static_cast<uint8_t>(bit >> 1);
        ++k;
    }
    const Guard& g = kTempleGuards[k % 4];
    count = g.count;
    return g.type;
}

std::vector<UnitType> Conquest::rareStart(uint8_t faction) {
    const RealmRare& r = realmRare(faction);
    return {std::begin(r.start), std::end(r.start)};
}

void Conquest::initRare() {
    const uint64_t sl = noise::nextSeed(continent_.seed() ^ 0x1E7F);
    for (size_t i = 0; i < cities_.size(); ++i) {
        CityState& st = cities_[i];
        const Continent::City& c = continent_.cities()[i];
        if (c.capital) {
            if (setup_.landless && inGame(c.owner)) {  // (his rare troops ride with him: initWarbands. Its levy is whoever's takes it)
                const RealmRare& r = realmRare(c.owner);
                st.options.push_back(levy(r.levy, r.levies));
                continue;
            }
            if (st.owner == kNeutral) continue;
            const RealmRare& r = realmRare(factionOf(st.owner));
            for (Stack& s : stacks_) {
                if (s.owner != st.owner || s.cx != st.cx || s.cy != st.cy) continue;
                for (UnitType t : r.start) s.armies.push_back(makeArmy(t, std::string(unitTypeName(t)) + " of " + c.name));
                break;
            }
            st.options.push_back(levy(r.levy, r.levies));
            continue;
        }
        if ((noise::lattice(sl, static_cast<int64_t>(i), 1) * kLevyOdds).floorToInt() != 0) continue;
        // The land decides what the levy is, as it does the town's training.
        const Continent::Sample s = continent_.sample(c.pos.x, c.pos.y);
        const Ground g = continent_.landGround(c.pos.x + Fixed::fromInt(67), c.pos.y, s.height, s.mountain, s.roadDist);
        const int32_t pick = static_cast<int32_t>((noise::lattice(sl, static_cast<int64_t>(i), 2) * 3).floorToInt());
        const UnitType t = s.mountain > Continent::peakHeight(15) ? kHillLevies[pick] : g == Ground::Forest ? kWoodLevies[pick] : kPlainLevies[pick];
        st.options.push_back(levy(t, warlordsStrength(t) >= 7 ? 1 : 2));
    }
}

void Conquest::templeGift(Stack& s, SiteState& site, const std::string& where) {
    if (site.gifted) return;
    const Army* hero = nullptr;
    for (const Army& a : s.armies)
        if (a.hero() && !hero) hero = &a;
    if (!hero) return;
    int32_t count = 0;
    const UnitType t = templeGuard(site.bit, count);
    const std::string who = hero->name.empty() ? std::string("a hero") : hero->name;
    const int32_t n = std::min(count, kMaxStack - static_cast<int32_t>(s.armies.size()));
    if (n <= 0) return;
    site.gifted = true;
    for (int32_t k = 0; k < n; ++k) {
        Army a = makeArmy(t, std::string(unitTypeName(t)) + " of " + where);
        a.ally = true;  // they serve the cause, not for pay
        a.temples = site.bit;  // and carry their temple's blessing
        a.blessings = 1;
        s.armies.push_back(a);
    }
    deed(s.owner, "the guard of " + where + " (" + unitTypeName(t) + ") went with " + who);
}

void Conquest::offerCompanions(Offer& o) {
    // None comes alone: a beginner brings a squad of common foot, a hero of the second level better men, one of the third
    // two squads of them. One time in three it is rare troops instead, for 50 gold more.
    constexpr UnitType kFirst[] = {T::LightInfantry, T::Archers, T::Pikemen}, kBetter[] = {T::HeavyInfantry, T::LightCavalry, T::Warrior};
    o.companions = 1;
    if (rng_.nextBelow(3) == 0) {
        o.companion = kCompanions[rng_.nextBelow(static_cast<uint32_t>(kCompanionCount))];
        o.price += 50;
        return;
    }
    o.companion = (o.rank > 0 ? kBetter : kFirst)[rng_.nextBelow(3)];
    if (o.rank >= 2) o.companions = 2;
}

void Conquest::hireCompanions(Stack*& home, uint8_t side, const Offer& o, int32_t city) {
    const CityState& c = cities_[static_cast<size_t>(city)];
    for (int32_t k = 0; k < o.companions; ++k) {
        if (home->armies.size() >= static_cast<size_t>(kMaxStack)) home = &newStack(side, c.cx, c.cy);
        Army a = makeArmy(o.companion, std::string(unitTypeName(o.companion)) + " of " + o.name);
        a.ally = true;  // they follow the hero, not the purse
        home->armies.push_back(a);
    }
}

}  // namespace illyria::sim
