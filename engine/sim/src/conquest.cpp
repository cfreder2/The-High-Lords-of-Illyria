#include "illyria/sim/conquest.h"
#include "illyria/sim/isqrt.h"

#include <algorithm>
#include <climits>

#include "illyria/sim/hash.h"
#include "illyria/sim/noise.h"

namespace illyria::sim {

namespace {

using T = UnitType;

// What each side trains at its capital (light infantry is everywhere), and
// the gold it starts with, after the empires of Warlords. Only common troops:
// each realm's rare ones march with its hero from the start, and its capital
// holds a one-off levy of more (conquest_rare.cpp).
struct Realm {
    std::vector<UnitType> specialties;
    int32_t gold;
};
const Realm& realm(uint8_t side) {
    static const Realm kRealms[] = {
        {{T::HeavyCavalry, T::HeavyInfantry, T::Catapult}, 300},  // Aurelian Throne: knights and engines
        {{T::HeavyInfantry, T::Pikemen}, 200},                   // Highcrag Giants
        {{T::DwarfGrenadier, T::HeavyInfantry, T::Catapult}, 450},  // Ironhold Dwarves: rich, and engineers
        {{T::WolfRiders, T::Warrior}, 250},                      // Orcs of Grath
        {{T::Archers, T::LightCavalry}, 250},                    // Sylvaran Elves
        {{T::LightCavalry, T::HeavyCavalry}, 300},               // Sunreach Riders
        {{T::Archers, T::Pikemen}, 300},                         // Moonward Order
        {{T::HeavyInfantry, T::WolfRiders, T::Catapult}, 350},   // Lord Malvoren
    };
    return kRealms[side % 8];
}

// Training time (days) and cost (gold): the Warlords city table made slow
// and dear (about twice the days, three to five times the gold), so that an
// army lost is not soon replaced. Rare types are never trained; a levy of
// them takes three days and five gold a point of strength to muster.
Conquest::Option trained(UnitType t) {
    switch (t) {
        // Priced by what each is worth in a fight, man for man, and a little more for horse (their pace): docs/BALANCE.md,
        // "The spectrum" (2026-12-31).
        case T::LightInfantry: return {t, 2, 17};
        case T::HeavyInfantry: return {t, 4, 21};
        case T::Archers: return {t, 4, 26};
        case T::Pikemen: return {t, 4, 18};
        case T::LightCavalry: return {t, 5, 15};
        case T::HeavyCavalry: return {t, 6, 20};
        case T::DwarfGrenadier: return {t, 6, 60};  // a pair of dwarves and their charges: dear, slow, and few are kept (keepCap)
        case T::WolfRiders: return {t, 5, 15};
        case T::Warrior: return {t, 4, 25};
        case T::Catapult: return {t, 6, 40};  // dear and slow to build, as Warlords II's siege engines
        // The levies, dearer or cheaper than a point of strength is worth (docs/BALANCE.md).
        case T::Berserker: return {t, 3, 26};
        case T::Archons: return {t, 3, 60};
        case T::Wizards: return {t, 3, 70};  // one wizard
        case T::Elephants: return {t, 3, 25};
        case T::Demons: return {t, 3, 26};
        case T::Dragons: return {t, 3, 40};
        case T::Unicorns: return {t, 3, 24};
        default: return {t, 3, 5 * warlordsStrength(t)};  // a levy
    }
}

}  // namespace

int32_t Conquest::strength(const Army& a) {
    int32_t battle = 0;
    for (uint8_t k : a.artifacts) battle += artifacts()[k].battle;  // a hero's swords and staves
    // A hero's level is his strength, as in Warlords; a soldier's rank is a
    // small edge in the fight instead (edges.h), not more strength.
    return std::min(9, warlordsStrength(a.type) + (a.hero() ? a.rank : 0) + a.blessings + battle);
}

// FEW MEN, AND EACH OF THEM MATTERS (the owner's word, 2027-01-01): six on foot and four riders, where there were twelve and
// eight, at the same price a squad; the creatures halved with them. Those who throw a blast and the engines are as many as they were.
int32_t Conquest::squadSize(UnitType t) {
    switch (t) {
        case T::LightCavalry:
        case T::HeavyCavalry:
        case T::WolfRiders: return 4;
        case T::Giants:
        case T::Archons:
        case T::Devils:
        case T::Griffins:
        case T::Pegasi:
        case T::Minotaurs:
        case T::Unicorns:
        case T::Journeyman: return 2;
        case T::Elephants:
        case T::Demons: return 1;
        // Those who throw a blast are few (docs/GAME_DESIGN.md, "Explosives are rare"): a wizard and a dragon alone, the
        // dwarves a pair.
        case T::Wizards:
        case T::Dragons:
        case T::Hero: return 1;
        case T::DwarfGrenadier: return 2;
        case T::Catapult: return 2;
        case T::Dwarves:
        case T::Berserker: return 5;
        case T::Spiders: return 3;
        default: return 6;
    }
}

int32_t Conquest::price(UnitType t) { return trained(t).cost; }

// THE FIRE OPTION'S PRICE, all of it (docs/BALANCE.md, "Fire is bought", has the measurements): 10 gold a bottle, 2 gold
// a fire arrow. Four riders' bottles 40 gold (a squad of light cavalry 15: 55 with them); six archers' thirty fire
// arrows 60 (a squad of archers 26: 86 with them). Each squad with fire costs more than three times the plain one.
int32_t Conquest::firePrice(UnitType t) {
    switch (t) {
        case T::LightCavalry: return 40;
        case T::Archers: return 60;
        default: return 0;
    }
}

int32_t Conquest::refillPrice(UnitType t, int32_t spent) {
    const int32_t whole = squadSize(t) * fireStores(t);  // (a store twice the size: each at the same price)
    if (spent > whole && whole > 0) return firePrice(t) + refillPrice(t, spent - whole);
    return whole <= 0 || spent <= 0 ? 0 : (firePrice(t) * std::min(spent, whole) + whole - 1) / whole;
}

bool Conquest::wantsFire(UnitType t, FireUse use, int32_t purse, int32_t spent, int32_t have) {
    if (use == FireUse::None || !fireOption(t) || have > 0) return false;
    if (use == FireUse::Sortie && t != T::LightCavalry) return false;  // (a keeper's plain arrows do as much to an engine in their reach)
    if (use == FireUse::BurnWorks && t == T::LightCavalry && spent < firePrice(T::Archers)) return false;  // (a besieger's fire arrows first)
    return (spent + firePrice(t)) * 5 <= purse;
}

int32_t Conquest::keptFire(uint8_t side, UnitType t) const {
    int32_t n = 0;
    for (const Stack& s : stacks_)
        if (s.owner == side)
            for (const Army& a : s.armies) n += a.type == t && a.fire;
    for (const Transit& tr : transits_) n += tr.owner == side && tr.army.type == t && tr.army.fire;
    for (const CityState& c : cities_)
        n += c.owner == side && c.fire && c.producing >= 0 && c.progress > 0 && c.options[static_cast<size_t>(c.producing)].type == t;
    return n;
}

void Conquest::fireLoad(const Army& a, int32_t& carried, int32_t& full) {
    carried = full = 0;
    if (!a.fire) return;
    const int32_t each = fireStores(a.type) * (a.drill & kDrillFireTwice ? 2 : 1);
    const bool bottles = a.type == T::LightCavalry;  // (a rider's store is his missile, Man::ammo; an archer's his fire arrows)
    for (const Man& m : a.men) {
        if (!m.alive()) continue;
        const int32_t left = bottles ? m.ammo : m.arrows;
        full += each;
        carried += left < 0 ? each : std::min(left, each);
    }
}

int32_t Conquest::refitPrice(uint32_t stackId, uint32_t armyId) const {
    const Stack* s = findStack(stackId);
    if (!s || s->boat) return 0;
    const int32_t city = cityAt(s->cx, s->cy);
    if (city < 0 || cities_[static_cast<size_t>(city)].owner != s->owner) return 0;
    for (const Army& a : s->armies) {
        if (a.id != armyId || !fireOption(a.type)) continue;
        if (!a.fire) {
            int32_t alive = 0;
            for (const Man& m : a.men) alive += m.alive();
            const int32_t whole = std::max(1, squadSize(a.type));
            return alive <= 0 ? 0 : (firePrice(a.type) * std::min(alive, whole) + whole - 1) / whole;
        }
        int32_t carried, full;
        fireLoad(a, carried, full);
        return refillPrice(a.type, full - carried);
    }
    return 0;
}

bool Conquest::refit(uint32_t stackId, uint32_t armyId) {
    const int32_t cost = refitPrice(stackId, armyId);
    if (cost <= 0) return false;
    for (Stack& s : stacks_) {
        if (s.id != stackId) continue;
        if (sides_[s.owner].gold < cost) return false;
        for (Army& a : s.armies) {
            if (a.id != armyId) continue;
            sides_[s.owner].gold -= cost;
            // Given the option, or its stores made up: either way every man of it now carries his full load. His unit
            // in the world is made again with it (a plain rider has no bottle to fill).
            const bool given = !a.fire;
            a.fire = true;
            for (Man& m : a.men) {
                (a.type == T::LightCavalry ? m.ammo : m.arrows) = -1;
                if (!m.unit || !world_) continue;
                if (given) world_->armFire(m.unit, statsOf(a));
                world_->restoreLoad(m.unit, -1, INT32_MAX, INT32_MAX);
            }
            return true;
        }
    }
    return false;
}

bool Conquest::produceFire(int32_t city, bool on) {
    if (city < 0 || city >= static_cast<int32_t>(cities_.size())) return false;
    CityState& c = cities_[static_cast<size_t>(city)];
    if (c.producing < 0 || c.progress > 0 || !fireOption(c.options[static_cast<size_t>(c.producing)].type)) return false;
    c.fire = on;
    return true;
}

int32_t Conquest::keepCap(UnitType t) {
    switch (t) {
        case T::DwarfGrenadier: return 2;
        case T::Wizards:
        case T::Dragons: return 1;
        case T::Catapult: return 3;
        default: return 0;
    }
}

int32_t Conquest::kept(uint8_t side, UnitType t) const {
    int32_t n = 0;
    for (const Stack& s : stacks_)
        if (s.owner == side)
            for (const Army& a : s.armies) n += a.type == t;
    for (const Transit& tr : transits_) n += tr.owner == side && tr.army.type == t;
    for (const CityState& c : cities_)
        n += c.owner == side && c.producing >= 0 && c.progress > 0 && c.options[static_cast<size_t>(c.producing)].type == t;
    return n;
}

void Conquest::resupply() {
    for (Stack& s : stacks_) {
        const int32_t city = cityAt(s.cx, s.cy);
        if (city < 0 || cities_[static_cast<size_t>(city)].owner != s.owner) continue;
        for (Army& a : s.armies) {
            if (a.fire) {  // (a rider's bottle and an archer's fire arrows are bought again, refit, but where a range or a stable makes them)
                const bool free = (a.type == T::Archers && stepAt(city, Trade::Range, kFireBows) > 0) || (a.type == T::LightCavalry && stepAt(city, Trade::Stables, kRaiders) > 0);
                if (!free) continue;
                for (Man& m : a.men) {
                    int32_t& left = a.type == T::LightCavalry ? m.ammo : m.arrows;
                    if (left < 0) continue;
                    left = -1;
                    if (m.unit && world_) world_->restoreLoad(m.unit, -1, INT32_MAX, INT32_MAX);
                }
                continue;
            }
            for (Man& m : a.men) {
                if (m.satchels < 0 && m.ammo < 0) continue;
                m.satchels = m.ammo = -1;
                if (m.unit && world_) world_->restoreLoad(m.unit, INT32_MAX, INT32_MAX);
            }
        }
    }
}

int32_t Conquest::upkeep(UnitType t) {
    // Common troops: a quarter of their training price a day. Rare ones what
    // Warlords asked for them (half their price in its city table).
    if (t == T::Hero) return 0;
    if (trainable(t)) return (trained(t).cost + 3) / 4;
    switch (t) {
        case T::Giants:
        case T::Minotaurs:
        case T::DwarfGrenadier: return 4;
        case T::Spiders:
        case T::Journeyman:
        case T::Berserker: return 3;
        case T::Griffins:
        case T::Pegasi: return 8;
        case T::Elephants: return 6;
        case T::Unicorns: return 7;
        default: return 10;  // the allies of the ruins (who mostly serve for nothing)
    }
}

Conquest::Conquest(const Continent& continent, uint64_t seed, Setup setup) : continent_(continent), seed_(seed), setup_(setup), rng_(seed, 0xCA4A16), aiRng_(seed, 0xA1) {
    nx_ = static_cast<int32_t>(Continent::kWidth / kCell);
    ny_ = static_cast<int32_t>(Continent::kHeight / kCell);
    initTerrain();
    // Side s plays faction factionOf(s); one that is not in the game is out of it (dead, with nothing to its name).
    for (size_t side = 0; side < Continent::factions().size(); ++side) {
        const uint8_t faction = factionOf(static_cast<uint8_t>(side));
        sides_.push_back({Continent::factions()[faction].name, 0, inGame(faction)});
    }
    armiesRaised_.assign(sides_.size(), 0);
    initCities();
    initRare();
    initTrees();
    initSites();
    initSea();
    if (setup_.landless) initWarbands();
    initTerritory();  // after the cities: they claim the land around them
    if (setup_.wild) initWild();  // (it wants the ground as men stand on it: ensureWorld)
}

void Conquest::initTerrain() {
    terrain_.assign(static_cast<size_t>(nx_) * ny_, Lay::Plain);
    roadCell_.assign(terrain_.size(), 0);
    riverEast_.assign(terrain_.size(), 0);
    riverNorth_.assign(terrain_.size(), 0);
    std::vector<uint8_t> nearRiver(terrain_.size(), 0);
    cellHeight_.assign(terrain_.size(), 0);
    // Road cells: every cell a road passes through, walked every 4 m (the
    // samples' road distance only reaches 60 m, short of a cell's corners;
    // and a road may clip a cell's corner for a few metres).
    std::vector<uint8_t> road(terrain_.size(), 0);
    for (const Polyline& r : continent_.roads()) {
        for (size_t k = 0; k + 1 < r.points.size(); ++k) {
            const Vec3 a = r.points[k], d = r.points[k + 1] - r.points[k];
            const int32_t steps = std::max(1, static_cast<int32_t>((d.flat().length() / 4).floorToInt()));
            for (int32_t i = 0; i <= steps; ++i) {
                const Vec3 p = a + d * Fixed::fromRatio(i, steps);
                const int32_t x = cellOf(static_cast<int32_t>(p.x.floorToInt())), y = cellOf(static_cast<int32_t>(p.y.floorToInt()));
                if (x >= 0 && y >= 0 && x < nx_ && y < ny_) road[static_cast<size_t>(y) * nx_ + x] = 1;
            }
        }
    }
    for (int32_t y = 0; y < ny_; ++y) {
        for (int32_t x = 0; x < nx_; ++x) {
            const Fixed px = Fixed::fromInt(centre(x)), py = Fixed::fromInt(centre(y));
            const Continent::Sample s = continent_.sample(px, py);
            Fixed surface;
            Lay t = Lay::Plain;
            Fixed deck;
            const bool open = (s.land < Fixed::zero() && s.height < Fixed::zero()) || (s.inLake && s.height < s.lakeSurface);
            if (road[static_cast<size_t>(y) * nx_ + x] && !open) {  // a road crosses the cell (rivers it bridges or fords)
                t = Lay::Road;
            } else if (continent_.waterSurfaceOf(s, surface) && !continent_.onBridge(px, py, deck)) {
                t = Lay::Water;
            } else {
                switch (continent_.landGround(px, py, s.height, s.mountain, s.roadDist)) {
                    case Ground::Forest: t = Lay::Forest; break;
                    case Ground::Swamp: t = Lay::Marsh; break;
                    case Ground::Rock: t = s.mountain > Continent::peakHeight(90) ? Lay::Mountain : Lay::Hill; break;
                    default: t = s.mountain > Continent::peakHeight(25) ? Lay::Hill : Lay::Plain; break;
                }
            }
            terrain_[static_cast<size_t>(y) * nx_ + x] = t;
            roadCell_[static_cast<size_t>(y) * nx_ + x] = road[static_cast<size_t>(y) * nx_ + x] && !open;  // kept under a town's cell
            nearRiver[static_cast<size_t>(y) * nx_ + x] = s.riverDist < Fixed::fromInt(58);
            cellHeight_[static_cast<size_t>(y) * nx_ + x] = static_cast<int16_t>(std::clamp<int64_t>(s.height.floorToInt(), -2000, 4000));
        }
    }
    // Land in the lakes too narrow for its cells' middles to fall on (the
    // Spit out to Abbey Isle, the only way there on foot): every cell its
    // middle line crosses dry is land.
    for (const Vec3& p : continent_.isleWalk()) {
        const int32_t x = cellOf(static_cast<int32_t>(p.x.floorToInt())), y = cellOf(static_cast<int32_t>(p.y.floorToInt()));
        if (x >= 0 && y >= 0 && x < nx_ && y < ny_ && terrain_[static_cast<size_t>(y) * nx_ + x] == Lay::Water) terrain_[static_cast<size_t>(y) * nx_ + x] = Lay::Plain;
    }
    // Rivers run between cells: walking from one cell centre to the next must
    // not wade deep water, except over a bridge or through a ford.
    const auto wet = [&](Fixed x, Fixed y) {
        const Continent::Sample s = continent_.sample(x, y);
        if (s.riverDist >= s.riverHalfWidth || s.atFord) return false;
        Fixed deck;
        return !continent_.onBridge(x, y, deck);
    };
    for (int32_t y = 0; y < ny_; ++y) {
        for (int32_t x = 0; x < nx_; ++x) {
            const size_t k = static_cast<size_t>(y) * nx_ + x;
            for (int dir = 0; dir < 2; ++dir) {
                const int32_t bx = x + (dir == 0), by = y + (dir == 1);
                if (bx >= nx_ || by >= ny_) continue;
                const size_t kb = static_cast<size_t>(by) * nx_ + bx;
                if (!nearRiver[k] && !nearRiver[kb]) continue;
                bool blocked = false;
                for (int32_t i = 1; i < 10 && !blocked; ++i) {
                    const Fixed px = Fixed::fromInt(centre(x) + (bx - x) * kCell * i / 10);
                    const Fixed py = Fixed::fromInt(centre(y) + (by - y) * kCell * i / 10);
                    blocked = wet(px, py);
                }
                (dir == 0 ? riverEast_ : riverNorth_)[k] = blocked;
            }
        }
    }
}

Conquest::Option Conquest::optionFor(UnitType t) { return trained(t); }

void Conquest::initCities() {
    const uint64_t sc = noise::nextSeed(continent_.seed() ^ 0xC17E5);
    for (size_t i = 0; i < continent_.cities().size(); ++i) {
        const Continent::City& c = continent_.cities()[i];
        CityState st;
        st.owner = c.owner == kNeutral || !inGame(c.owner) || setup_.landless ? kNeutral : factionOf(c.owner);  // (the faction's side)
        st.frozen = st.owner == kNeutral;
        st.cx = cellOf(static_cast<int32_t>(c.pos.x.floorToInt()));
        st.cy = cellOf(static_cast<int32_t>(c.pos.y.floorToInt()));
        terrain_[static_cast<size_t>(st.cy) * nx_ + st.cx] = Lay::City;
        const auto roll = [&](int64_t k) { return noise::lattice(sc, static_cast<int64_t>(i), k); };
        if (c.capital) {
            // A capital is worth two towns: the seat of the realm's trade, and the one place its own kinds are trained.
            st.defense = 6;
            st.income = 50;
            st.options.push_back(trained(T::LightInfantry));
            // (Its own realm's kinds, whether its lord is in the war or it stands neutral.)
            for (UnitType t : realm(c.owner).specialties) st.options.push_back(trained(t));
        } else if (!c.walled) {
            // A village: a little gold, and a levy of light infantry. No walls, so Warlords' lowest defence.
            st.defense = 1;
            st.income = 8 + static_cast<int32_t>((roll(2) * 5).floorToInt());
            st.options.push_back(trained(T::LightInfantry));
        } else {
            st.defense = 3 + static_cast<int32_t>((roll(1) * 3).floorToInt());
            st.income = 15 + st.defense * 2 + static_cast<int32_t>((roll(2) * 6).floorToInt());
            // What the land around it raises: light infantry everywhere, then
            // one or two more after the ground (hills, woods, plains).
            st.options.push_back(trained(T::LightInfantry));
            const Continent::Sample s = continent_.sample(c.pos.x, c.pos.y);
            const Ground g = continent_.landGround(c.pos.x + Fixed::fromInt(67), c.pos.y, s.height, s.mountain, s.roadDist);
            const UnitType hills[] = {T::DwarfGrenadier, T::HeavyInfantry, T::Pikemen}, woods[] = {T::Archers, T::WolfRiders, T::Warrior},
                           plains[] = {T::HeavyInfantry, T::LightCavalry, T::Pikemen, T::HeavyCavalry};
            const int32_t extra = 1 + (roll(3) < Fixed::fromRatio(1, 2));
            for (int32_t k = 0; k < extra; ++k) {
                const Fixed r = roll(10 + k);
                UnitType t;
                if (s.mountain > Continent::peakHeight(15)) t = hills[(r * 3).floorToInt()];
                else if (g == Ground::Forest) t = woods[(r * 3).floorToInt()];
                else t = plains[(r * 4).floorToInt()];
                bool dup = false;
                for (const Option& o : st.options) dup = dup || o.type == t;
                if (!dup) st.options.push_back(trained(t));
            }
        }
        cities_.push_back(st);
    }
    cityCell_.assign(static_cast<size_t>(nx_) * ny_, -1);  // which city a cell holds, for cityAt
    for (size_t i = 0; i < cities_.size(); ++i) cityCell_[static_cast<size_t>(cities_[i].cy) * nx_ + cities_[i].cx] = static_cast<int16_t>(i);
    // Every side: its capital, a hero and a war chest. Neutral towns: a small
    // garrison, a little stronger where the walls are.
    for (size_t i = 0; i < cities_.size(); ++i) {
        const CityState& st = cities_[i];
        const Continent::City& c = continent_.cities()[i];
        if (st.owner != kNeutral) {
            sides_[st.owner].gold = realm(factionOf(st.owner)).gold;
            Stack& s = newStack(st.owner, st.cx, st.cy);
            Army hero = makeArmy(T::Hero, "Lord of " + c.name);
            s.armies.push_back(hero);
            s.armies.push_back(makeArmy(T::LightInfantry, ""));
            // The capital's own guard, there from the first day: bows for its walls and shields for its gate, so
            // that the lord can ride out with his host and not leave his seat empty behind him. (Of his stack, to
            // stand with it in the courtyard: he leaves them by marching the rest. A computer lord keeps his
            // weakest at home, ConquestAi::reorganize.)
            s.armies.push_back(makeArmy(T::Archers, "Guard of " + c.name));
            s.armies.push_back(makeArmy(T::HeavyInfantry, "Guard of " + c.name));
            continue;
        }
        Stack& g = newStack(kNeutral, st.cx, st.cy);
        g.garrison = true;
        if (!c.walled) {
            // A village's own men: a levy on its green, with spears as often as not (no wall keeps the horsemen
            // out of a village; a hedge of pikes does).
            const bool pikes = noise::lattice(sc, static_cast<int64_t>(i), 77) < Fixed::fromRatio(1, 2);
            // A levy is a squad: the first march, the starting stack against the nearest green, is won with wounds and a loss
            // or two, and not for nothing.
            Army levy = makeArmy(pikes ? T::Pikemen : T::LightInfantry, "Levy of " + c.name);
            levy.soldiers = levy.fullStrength = kLevyMen;
            levy.men.resize(static_cast<size_t>(kLevyMen));
            g.armies.push_back(std::move(levy));
            continue;
        }
        // A walled town's garrison is one for its walls: two companies of bows (the first up over the gate), and
        // foot for the horseshoe behind the doors, more of them where the defence is higher.
        const UnitType order[] = {T::Archers, T::LightInfantry, T::Archers, T::HeavyInfantry, T::Pikemen};
        const int32_t armies = c.capital ? 5 : st.defense;
        // Where there is a fifth, it is as often as not beasts, corrupted like the men (darkened).
        const bool beasts = noise::lattice(sc, static_cast<int64_t>(i), 78) < Fixed::fromRatio(1, 2);
        const UnitType pack = noise::lattice(sc, static_cast<int64_t>(i), 79) < Fixed::fromRatio(1, 2) ? T::Spiders : T::WolfRiders;
        for (int32_t k = 0; k < armies; ++k) g.armies.push_back(makeArmy(k == 4 && beasts ? pack : order[k % 5], "Garrison of " + c.name));
    }
}

// What a landless lord has in the world: himself, a squad of foot, a squad of bows, his realm's rare troops, and a chest.
void Conquest::startWarband(uint8_t side, uint8_t faction, int32_t cx, int32_t cy, const std::string& of) {
    sides_[side].gold = realm(faction).gold;
    std::vector<Army> band;
    band.push_back(makeArmy(T::Hero, "Lord of " + of));
    band.push_back(makeArmy(T::LightInfantry, "Exiles of " + of));
    band.push_back(makeArmy(T::Archers, "Exiles of " + of));
    for (UnitType t : rareStart(faction)) band.push_back(makeArmy(t, std::string(unitTypeName(t)) + " of " + of));
    newStack(side, cx, cy).armies = std::move(band);
}

Army Conquest::makeArmy(UnitType type, const std::string& name) {
    Army a;
    a.id = nextId_++;
    a.type = type;
    a.name = name;
    a.soldiers = a.fullStrength = squadSize(type);
    a.bornDay = day();
    a.men.resize(static_cast<size_t>(a.soldiers));
    for (Man& m : a.men) m.id = nextId_++;
    return a;
}

Conquest::Stack& Conquest::newStack(uint8_t owner, int32_t cx, int32_t cy) {
    Stack s;
    s.id = nextId_++;
    s.owner = owner;
    s.cx = cx;
    s.cy = cy;
    stacks_.push_back(s);
    return stacks_.back();
}

const Conquest::Stack* Conquest::findStack(uint32_t id) const {
    for (const Stack& s : stacks_)
        if (s.id == id) return &s;
    return nullptr;
}

int32_t Conquest::cityAt(int32_t cx, int32_t cy) const {
    if (cx < 0 || cy < 0 || cx >= nx_ || cy >= ny_) return -1;
    return cityCell_[static_cast<size_t>(cy) * nx_ + cx];
}

int32_t Conquest::citiesOwned(uint8_t side) const {
    int32_t n = 0;
    for (const CityState& c : cities_) n += c.owner == side;
    return n;
}

bool Conquest::produce(int32_t city, int32_t option) {
    if (city < 0 || city >= static_cast<int32_t>(cities_.size())) return false;
    CityState& c = cities_[static_cast<size_t>(city)];
    if (option >= static_cast<int32_t>(c.options.size())) return false;
    if (option >= 0 && option != c.producing && c.owner != kNeutral && atCap(c.owner, c.options[static_cast<size_t>(option)].type)) return false;
    c.fire = false;  // (plain unless fire is asked for after it: Order::Kind::Fire)
    c.producing = option;
    c.progress = 0;
    return true;
}

bool Conquest::edgeOpen(int32_t ax, int32_t ay, int32_t bx, int32_t by) const {
    const auto river = [&](int32_t x, int32_t y, bool east) {
        return (east ? riverEast_ : riverNorth_)[static_cast<size_t>(y) * nx_ + x] != 0;
    };
    if (ay == by) return !river(std::min(ax, bx), ay, true);
    if (ax == bx) return !river(ax, std::min(ay, by), false);
    // Diagonals: open if either way round is.
    const bool viaX = !river(std::min(ax, bx), ay, true) && !river(bx, std::min(ay, by), false);
    const bool viaY = !river(ax, std::min(ay, by), false) && !river(std::min(ax, bx), by, true);
    return viaX || viaY;
}

bool Conquest::move(uint32_t stackId, int32_t cx, int32_t cy) {
    for (Stack& s : stacks_) {
        if (s.id != stackId || s.garrison) continue;
        std::vector<std::pair<int32_t, int32_t>> path;
        if (!planRoute(s, cx, cy, path)) return false;  // by land, or by boat where that is quicker
        // Still bound for the same next cell: the way already made there counts.
        if (s.path.empty() || path.empty() || s.path.front() != path.front()) s.progress = 0;
        s.path = std::move(path);
        return true;
    }
    return false;
}

void Conquest::submit(Order order) {
    if (order.tick == 0) order.tick = tick_ + 1;
    pending_.push_back(order);
}

Conquest::Stack* Conquest::stackFor(const Order& o, bool splitting) {
    for (size_t i = 0; i < stacks_.size(); ++i) {
        if (stacks_[i].id != o.stack) continue;
        Stack& s = stacks_[i];
        if (s.owner != o.side || s.garrison || s.armies.empty()) return nullptr;
        if (!splitting || o.armies.empty() || s.boat) return &s;  // (a boat's company sails as one)
        // The squads named go on in a stack of their own, in the state of the one they leave.
        Stack part = s;
        part.id = nextId_++;
        part.armies.clear();
        for (size_t k = s.armies.size(); k-- > 0;)
            if (std::find(o.armies.begin(), o.armies.end(), s.armies[k].id) != o.armies.end()) {
                part.armies.insert(part.armies.begin(), s.armies[k]);
                s.armies.erase(s.armies.begin() + static_cast<long>(k));
            }
        if (part.armies.empty()) return &s;
        if (s.armies.empty()) {  // all of them: the stack as it was
            s.armies = std::move(part.armies);
            return &s;
        }
        stacks_.push_back(std::move(part));
        return &stacks_.back();
    }
    return nullptr;
}

void Conquest::commandMen(const Order& o) {
    if (o.command.player != o.side) return;
    if (o.command.type == Command::Type::SetGate) {  // a hand on a gate, no man: the World asks whose gate it is
        playerCommands_.push_back(o.command);
        return;
    }
    for (Stack& s : stacks_) {
        if (s.owner != o.side || s.garrison) continue;  // (a stronghold's watch never leaves it)
        for (const Army& a : s.armies)
            for (const Man& m : a.men)
                if (m.unit == o.command.unit && m.alive()) {
                    // A stance or the lord's Rally is no order to go anywhere: the stack's march stands.
                    if (o.command.type == Command::Type::SetStance || o.command.type == Command::Type::Rally || o.command.type == Command::Type::HoldFire) {
                        playerCommands_.push_back(o.command);
                        return;
                    }
                    // The men are the player's now: no route of the stack's is walked, no habit of its own taken.
                    s.commanded = true;
                    s.burying = 0;
                    s.path.clear();
                    s.orderCell = -1;
                    playerCommands_.push_back(o.command);
                    return;
                }
    }
}

void Conquest::applyPending() {
    // (applying an Order may not submit another: those due are taken before any is run)
    std::vector<Order> due;
    std::erase_if(pending_, [&](const Order& o) {
        if (o.tick > tick_) return false;
        due.push_back(o);
        return true;
    });
    // What a side orders is its own: its stacks, its cities.
    for (const Order& o : due) {
        const auto ownStack = [&] {
            const Stack* s = findStack(o.stack);
            return s && s->owner == o.side;
        };
        const auto ownCity = [&](int32_t city) {
            return city >= 0 && city < static_cast<int32_t>(cities_.size()) && cities_[static_cast<size_t>(city)].owner == o.side;
        };
        switch (o.kind) {
            case Order::Kind::Move:
                if (Stack* s = stackFor(o, true)) {
                    s->burying = 0;
                    s->commanded = false;  // (marched again: its men follow the route)
                    move(s->id, o.a, o.b);
                }
                break;
            case Order::Kind::Command: commandMen(o); break;
            case Order::Kind::Produce:
                if (ownCity(o.a)) produce(o.a, o.b);
                break;
            case Order::Kind::VectorProduction:
                if (ownCity(o.a)) vectorProduction(o.a, o.b);
                break;
            case Order::Kind::Disband:
                if (ownStack()) disband(o.stack, static_cast<uint32_t>(o.a));
                break;
            case Order::Kind::Embark:
                if (ownStack()) embark(o.stack);
                break;
            case Order::Kind::Land:
                if (ownStack()) land(o.stack);
                break;
            case Order::Kind::Search:
                if (ownStack()) search(o.stack);
                break;
            case Order::Kind::Bury:
                if (ownStack()) {
                    Stack* s = stackById(o.stack);
                    for (Field& f : fields_)
                        for (Fallen& d : f.lie)
                            if (std::find(o.dead.begin(), o.dead.end(), d.man) != o.dead.end() && canBury(o.stack, d.man)) d.by = s->id, d.wait = 0, s->burying = f.id;
                    // (Off their march: each goes to a grave of his own.)
                    if (s->burying) s->commanded = true, s->path.clear(), s->orderCell = -1;
                }
                break;
            case Order::Kind::OpenTomb:
                if (ownStack())
                    if (const Place* p = tombFor(o.stack)) {
                        Stack* s = stackById(o.stack);
                        s->commanded = true, s->burying = 0, s->path.clear(), s->orderCell = -1;
                        for (Place& q : places_)
                            if (&q == p) q.opener = o.side, q.hold = 0;
                    }
                break;
            case Order::Kind::RaiseBanner: raiseBanner(o); break;
            case Order::Kind::Build: {
                const int32_t house = (o.b & 255) - 1, trade = o.b >> 8 & 15, branch = o.b >> 12;
                if (!ownCity(o.a) || trade >= kTrades) break;
                const Building* b = buildingAt(o.a, house);
                if (!(b && b->working)) build(o.side, o.a, house, static_cast<Trade>(trade), branch);
                sendBuilders(o, house);  // (to one begun already too: more hands)
                break;
            }
            case Order::Kind::Unbuild:
                if (ownCity(o.a)) unbuild(o.side, o.a, o.b);
                break;
            case Order::Kind::Hire: hire(o.side, o.a != 0); break;
            case Order::Kind::BuildBoat:
                if (ownCity(o.a)) buildBoat(o.a);
                break;
            case Order::Kind::Fire:
                if (ownCity(o.a)) produceFire(o.a, o.b != 0);
                break;
            case Order::Kind::Refit:
                if (ownStack()) refit(o.stack, static_cast<uint32_t>(o.a));
                break;
        }
    }
}

void Conquest::step() {
    ++tick_;
    applyPending();
    if (tick_ % kTicksPerDay == 0) newDay();
    if (tick_ == 1 && setup_.landless)  // (nobody sits out the first day in a field)
        for (size_t s = 0; s < sides_.size(); ++s)
            if (!sides_[s].human && sides_[s].alive) runAi(static_cast<uint8_t>(s));
    moveStacks();
    stepWorld();  // every man on the land, as in any battle
    if (tick_ % kThinkTicks == 0) bannerStep();  // conquest_capture.cpp
    if (tick_ % kThinkTicks == 0) endRealms();   // conquest_capture.cpp
    if (tick_ % kThinkTicks == 0) landBannerStep();  // conquest_banners.cpp
    if (tick_ % kThinkTicks == 0) buildStep();       // conquest_trees.cpp
    if (fog_ && tick_ % kThinkTicks == 0) fogStep();  // conquest_fog.cpp
    if (tick_ % kTerritoryTicks == 0) territoryStep();  // conquest_territory.cpp
}

void Conquest::newDay() {
    seaDay();  // shipwrights and the boats' upkeep
    // Income, then upkeep; a side that cannot pay loses its newest armies.
    for (size_t s = 0; s < sides_.size(); ++s) {
        Side& side = sides_[s];
        side.gold += income(static_cast<uint8_t>(s)) - upkeepOf(static_cast<uint8_t>(s));
        while (side.gold < 0) {
            Stack* newest = nullptr;
            size_t which = 0;
            // The newest go first, green common troops before veterans and rare ones.
            for (Stack& st : stacks_) {
                if (st.owner != s) continue;
                for (size_t k = 0; k < st.armies.size(); ++k) {
                    const Army& a = st.armies[k];
                    if (a.hero() || a.ally) continue;
                    const bool later = !newest || precious(newest->armies[which]) > precious(a) ||
                                       (precious(newest->armies[which]) == precious(a) && a.bornDay >= newest->armies[which].bornDay);
                    if (later) {
                        newest = &st;
                        which = k;
                    }
                }
            }
            if (!newest) {
                side.gold = 0;
                break;
            }
            side.gold += upkeep(newest->armies[which].type);  // deserters take no pay
            release(newest->armies[which]);
            newest->armies.erase(newest->armies.begin() + static_cast<long>(which));
            ++side.deserted;
        }
    }
    deliverTransits();
    questsNewDay();
    resupply();
    treesNewDay();
    // Training: one army at a time per city, paid for when it starts.
    for (size_t i = 0; i < cities_.size(); ++i) {
        CityState& c = cities_[i];
        // An enemy raising its banner in the city: it trains nothing until they are gone.
        if (c.producing < 0 || c.owner == kNeutral || c.banner != kNeutral) continue;
        const Option& o = c.options[static_cast<size_t>(c.producing)];
        const bool sent = c.vectorTo >= 0;
        const bool levy = o.left > 0;
        const int32_t at = static_cast<int32_t>(i);
        // (A range that deals in fire, and raiders' stables, give it with the squad.)
        const bool given = (o.type == T::Archers && stepAt(at, Trade::Range, kFireBows) > 0) || (o.type == T::LightCavalry && stepAt(at, Trade::Stables, kRaiders) > 0);
        const bool fire = (c.fire || given) && fireOption(o.type);
        const int32_t cost = o.cost + (fire && !given ? firePrice(o.type) : 0);  // (the fire option is paid with the squad)
        if (c.progress == 0) {
            if (atCap(c.owner, o.type)) continue;  // the realm keeps its fill of them: waits for a place
            if (sides_[c.owner].gold < cost) continue;  // waits for the money
            sides_[c.owner].gold -= cost;
        }
        // A capital's yards train at twice a town's pace (two days' drill in one), so the first weeks are not spent waiting.
        const int32_t muster = levy ? 0 : stepAt(at, Trade::Barracks, kMuster), drilled = levy ? 0 : stepAt(at, Trade::Barracks, kVeterans);
        c.progress += (continent_.cities()[i].capital ? 2 : 1) * (muster > 0 ? 2 : 1);
        if (c.progress < o.days) continue;
        c.progress = 0;
        const int32_t n = ++armiesRaised_[c.owner];
        const char* suffix = n % 10 == 1 && n % 100 != 11 ? "st" : n % 10 == 2 && n % 100 != 12 ? "nd" : n % 10 == 3 && n % 100 != 13 ? "rd" : "th";
        Army army = levy ? makeArmy(o.type, continent_.cities()[i].name + " " + unitTypeName(o.type) + " (levy)")
                         : makeArmy(o.type, std::to_string(n) + suffix + " " + continent_.cities()[i].name + " " + unitTypeName(o.type));
        army.fire = fire;
        army.drill = levy ? uint16_t{0} : drillAt(at, o.type);
        army.rank = drilled;
        for (Man& m : army.men) m.rank = drilled;
        // (A double muster: another beside it, if there is the gold for it and a place.)
        std::vector<Army> raised{army};
        if (muster > 1 && sides_[c.owner].gold >= cost && !atCap(c.owner, o.type)) {
            sides_[c.owner].gold -= cost;
            Army twin = makeArmy(o.type, army.name);
            twin.fire = army.fire, twin.drill = army.drill, twin.rank = army.rank;
            raised.push_back(std::move(twin));
        }
        if (levy && --c.options[static_cast<size_t>(c.producing)].left == 0) {
            // The levy is spent: the option goes, and the city stops.
            c.options.erase(c.options.begin() + c.producing);
            c.producing = -1;
        }
        if (sent) {
            // LOC: it reaches the other city two days later.
            for (const Army& a : raised) transits_.push_back({c.owner, static_cast<int32_t>(i), c.vectorTo, day() + 2, a});
            continue;
        }
        // Into a stack of its own side in the city, or a new one.
        for (const Army& a : raised) {
            Stack* home = nullptr;
            for (Stack& st : stacks_)
                if (st.owner == c.owner && !st.garrison && st.cx == c.cx && st.cy == c.cy && st.armies.size() < kMaxStack && st.path.empty()) home = &st;
            if (!home) home = &newStack(c.owner, c.cx, c.cy);
            home->armies.push_back(a);
        }
    }
    stacks_.erase(std::remove_if(stacks_.begin(), stacks_.end(), [](const Stack& s) { return s.armies.empty(); }), stacks_.end());
    if (day() >= kCouncilFrom && day() % kCouncilEvery == 0) council();  // (a lord who bends the knee today gives no orders)
    for (size_t s = 0; s < sides_.size(); ++s)
        if (!sides_[s].human && sides_[s].alive) runAi(static_cast<uint8_t>(s));
    for (size_t s = 0; s < sides_.size(); ++s) {
        bool any = citiesOwned(static_cast<uint8_t>(s)) > 0;
        for (const Stack& st : stacks_) any = any || (st.owner == s && !st.armies.empty());
        sides_[s].alive = any;
    }
}

void Conquest::moveStacks() {
    for (size_t i = 0; i < stacks_.size(); ++i) {
        if (stacks_[i].path.empty() || stacks_[i].armies.empty() || !stacks_[i].boat) continue;  // (on land the men march themselves, in the world: stepWorld)
        if (!boardIfSailing(i)) continue;  // stepping from a port onto the water boards a boat
        Stack& s = stacks_[i];
        // A tick on the way, at the pace of the slowest army over this ground
        // (its armies may have changed since it set out: the time is taken now).
        s.progress += kTimeScale;
        const auto [nx, ny] = s.path.front();
        const int32_t cost = stepTime(s, s.cx, s.cy, nx, ny);
        if (cost == kClosed) {
            // The way is closed to it now (a walker joined fliers): it halts.
            s.path.clear();
            s.progress = 0;
            continue;
        }
        // It faces the way it goes, turning gradually.
        {
            int32_t wx = (nx - s.cx) * 1000, wy = (ny - s.cy) * 1000;
            if (wx && wy) wx = wx * 707 / 1000, wy = wy * 707 / 1000;
            s.hx += (wx - s.hx) / 12;  // (slowly: a column swings about its head, and its tail must not be flung round)
            s.hy += (wy - s.hy) / 12;
            const int64_t len = isqrt(int64_t{s.hx} * s.hx + int64_t{s.hy} * s.hy);
            if (len > 0) s.hx = static_cast<int32_t>(int64_t{s.hx} * 1000 / len), s.hy = static_cast<int32_t>(int64_t{s.hy} * 1000 / len);
        }
        if (s.progress < cost) continue;
        s.progress -= cost;
        // (A hostile stack or town in the next cell is not met here: the men
        // meet whoever is near in the world, long before they are in it.)
        s.cx = nx;
        s.cy = ny;
        s.path.erase(s.path.begin());
        pickUp(s);
        if (s.path.empty()) {
            s.progress = 0;
            arrive(s);
        }
    }
    stacks_.erase(std::remove_if(stacks_.begin(), stacks_.end(), [](const Stack& s) { return s.armies.empty(); }), stacks_.end());
    syncBoats();
}

void Conquest::arrive(Stack& s) {
    // Join a friendly stack already standing here, as a group of eight at most
    // (a group is what marches together; any number may stand in a place).
    for (Stack& o : stacks_) {
        if (&o == &s || o.owner != s.owner || o.garrison || s.garrison || o.cx != s.cx || o.cy != s.cy || !o.path.empty() || o.boat || s.boat) continue;
        while (!s.armies.empty() && o.armies.size() < kMaxStack) {
            o.armies.push_back(s.armies.back());
            s.armies.pop_back();
        }
    }
}

void Conquest::promote(Army& a) {
    // As in battle: kills per soldier make a soldier a regular, a veteran,
    // elite; a hero's kills raise their level.
    if (a.hero()) {
        static const int32_t kLevels[] = {3, 7, 12, 18, 25, 33, 42, 52};
        while (a.rank < 8 && a.kills >= kLevels[a.rank]) ++a.rank;
        return;
    }
    static const int32_t kRanks[] = {2, 5, 10};
    while (a.rank < 3 && a.kills >= kRanks[a.rank] * a.fullStrength) ++a.rank;
}

Conquest::Stack* Conquest::stackById(uint32_t id) {
    for (Stack& s : stacks_)
        if (s.id == id) return &s;
    return nullptr;
}

uint64_t Conquest::checksum() const {
    StateHasher h;
    h.addU64(tick_);
    for (const Side& s : sides_) {
        h.addI64(s.gold);
        h.addU64(static_cast<uint64_t>(s.difficulty));
        h.addI64(s.deserted);
        h.addU64(s.alive);
        if (setup_.landless) h.addI64(s.seat);
        if (setup_.wild) h.addU64(s.peace);
    }
    for (const Port& p : ports_) {  // (a war without them, and every war before them, sums as it did)
        h.addU64(p.side);
        for (const int32_t v : {p.x, p.y, p.ox, p.oy, p.length}) h.addI64(v);
        h.addU64(p.left);
    }
    for (const CityState& c : cities_) {
        h.addU64(c.owner);
        h.addI64(c.producing);
        if (c.fire) h.addU64(0xF14E);
        h.addI64(c.progress);
        h.addI64(c.defense);
        h.addI64(c.vectorTo);
        h.addU64(c.port);
        h.addI64(c.boatDays);
        h.addU64(c.banner);
        h.addI64(c.bannerProgress);
        h.addU64(c.frozen);
        h.addI64(c.blessing);
        h.addU64(c.options.size());
        for (const Option& o : c.options) h.addI64(o.left);
    }
    for (const Transit& t : transits_) {
        h.addU64(t.owner);
        h.addI64(t.to);
        h.addU64(t.arriveDay);
        h.addU64(t.army.id);
    }
    h.addU64(rng_.state());
    h.addU64(aiRng_.state());
    for (const Stack& s : stacks_) {
        h.addU64(s.id);
        h.addU64(s.owner);
        h.addI64(s.cx);
        h.addI64(s.cy);
        h.addI64(s.progress);
        h.addU64(s.boat);
        h.addI64(s.hx);
        h.addI64(s.hy);
        h.addI64(s.px);
        h.addI64(s.py);
        if (s.commanded) h.addU64(0xC0DE);
        for (const Army& a : s.armies) {
            h.addU64(a.id);
            h.addU64(static_cast<uint64_t>(a.type));
            h.addI64(a.soldiers);
            h.addI64(a.kills);
            h.addI64(a.rank);
            h.addI64(a.battles);
            h.addU64(a.foughtTick);
            h.addI64(a.blessings);
            h.addU64(a.temples | (a.ally ? 0x100u : 0u));
            if (a.drill) h.addU64(a.drill + 0xD0000u);
            if (a.fire) h.addU64(0xF14E);  // (only a squad with the fire option, so conquests without it hash as before)
            for (uint8_t k : a.artifacts) h.addU64(k);
            for (const Man& m : a.men) {
                h.addU64(m.id);
                h.addI64(m.hp);
                if (m.mount >= 0 && m.hp != 0) h.addI64(m.mount + 0x40000);  // (a dead man's is nothing, and no save keeps it)
                h.addI64(m.kills);
                h.addI64(m.rank);
                h.addU64(m.placed);
                h.addI64(m.ax);
                h.addI64(m.ay);
                // Only once something has been spent, so conquests without it hash as before.
                if (m.satchels >= 0 || m.ammo >= 0) {
                    h.addI64(m.satchels);
                    h.addI64(m.ammo);
                }
                if (m.arrows >= 0) h.addI64(m.arrows + 0xA770);
            }
        }
    }
    hashQuests(h);
    hashTerritory(h);
    hashTrees(h);
    for (const LandBanner& b : landBanners_) h.addU64(b.id), h.addU64(b.owner), h.addI64(b.x), h.addI64(b.y), h.addI64(b.up);  // (none: as before)
    hashDead(h);
    hashWild(h);
    for (const Boat& b : boats_) {
        h.addU64(b.id);
        h.addU64(b.owner);
        h.addI64(b.cx);
        h.addI64(b.cy);
        h.addI64(b.port);
        h.addU64(b.stack);
    }
    h.addI64(voyages_);
    {
        std::vector<int32_t> gates;
        gateHps(gates);
        for (int32_t g : gates) h.addI64(g);
        if (world_) h.addU64(world_->checksum());
    }
    for (Lay t : terrain_) h.addU64(static_cast<uint64_t>(t));
    for (uint8_t w : navigable_) h.addU64(w);
    return h.value();
}

}  // namespace illyria::sim
