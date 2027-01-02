// What a town's buildings become (docs/BUILDING_TREES.md; the table: town_trees.h). A house can be made into a workshop, and
// every building's tree forks: the branch taken closes the others. Soldiers do the work, as they raise a banner: it goes as
// fast as there are hands at it, and waits when they are called away. What is built stays built, whoever takes the town.
// One rule for every lord; only, a computer lord's men work from wherever in the town they stand.
// Deterministic: integers, towns and buildings in order.
#include <algorithm>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"

namespace illyria::sim {

namespace {
using T = UnitType;
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }
Fixed fixedMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }
constexpr int64_t kHandMm = 6000;    // so near its walls a man is at work on it
constexpr int32_t kSendMost = 12;    // idle men sent when none are named
constexpr int32_t kHallSight = 367;  // metres (kSightPost 260: twice the land)
constexpr int32_t kRentVillage = 2, kRentWalled = 4;
constexpr T kTaught[] = {T::Archers, T::LightCavalry, T::HeavyCavalry, T::HeavyInfantry, T::Pikemen, T::DwarfGrenadier, T::Catapult};
}  // namespace

// ---------------------------------------------------------------- what stands

const Conquest::Building* Conquest::buildingAt(int32_t city, int32_t house) const {
    if (city < 0 || city >= static_cast<int32_t>(cities_.size())) return nullptr;
    for (const Building& b : cities_[static_cast<size_t>(city)].buildings)
        if (b.house == house) return &b;
    return nullptr;
}

Conquest::Building* Conquest::building(int32_t city, int32_t house) { return const_cast<Building*>(buildingAt(city, house)); }

int32_t Conquest::workshopsMost(int32_t city) const {
    const Continent::City& c = continent_.cities()[static_cast<size_t>(city)];
    return c.capital ? 5 : c.walled ? 3 : 1;
}

int32_t Conquest::stepAt(int32_t city, Trade t, uint8_t branch) const {
    for (const Building& b : cities_[static_cast<size_t>(city)].buildings)
        if (b.trade == t && b.made && b.branch == branch) return b.step;
    return 0;
}

int32_t Conquest::pays(int32_t city) const {
    static constexpr int32_t kPct[] = {100, 150, 200};
    return cities_[static_cast<size_t>(city)].income * kPct[stepAt(city, Trade::Keep, kMarket)] / 100;
}

int32_t Conquest::sightFrom(int32_t city) const { return stepAt(city, Trade::Keep, kHall) > 0 ? kHallSight : kSightPost; }

int32_t Conquest::hallOf(uint8_t side) const {
    for (size_t i = 0; i < cities_.size(); ++i)
        if (cities_[i].owner == side)
            for (const Building& b : cities_[i].buildings)
                if (b.trade == Trade::Keep && (b.branch == kHall || (b.working && b.next == kHall))) return static_cast<int32_t>(i);
    return -1;
}

uint16_t Conquest::drillAt(int32_t city, UnitType t) const {
    const auto at = [&](Trade trade, uint8_t branch) { return stepAt(city, trade, branch); };
    int32_t d = 0;
    switch (t) {
        case T::Archers:
            if (at(Trade::Range, kFireBows) == 2) d |= kDrillFireTwice;
            if (at(Trade::Range, kLongbows) >= 1) d |= kDrillLongbow;
            if (at(Trade::Range, kLongbows) == 2) d |= kDrillQuickDraw;
            break;
        case T::LightCavalry: d = at(Trade::Stables, kRaiders) == 2 ? kDrillFireTwice : 0; break;
        case T::HeavyCavalry: d = at(Trade::Stables, kLancers) == 2 ? kDrillBarded : 0; break;
        case T::HeavyInfantry:
            if (at(Trade::Smithy, kPlateArmour) >= 1) d |= kDrillPlate;
            if (at(Trade::Smithy, kPlateArmour) == 2) d |= kDrillFullPlate;
            break;
        case T::Pikemen: d = at(Trade::Smithy, kPikes) == 2 ? kDrillNimble : 0; break;
        case T::Catapult: d = at(Trade::Workshop, kEngines) == 2 ? kDrillCrew : 0; break;
        case T::DwarfGrenadier: d = at(Trade::Workshop, kPowder) == 2 ? kDrillCharges : 0; break;
        default: break;
    }
    return static_cast<uint16_t>(d);
}

Conquest::Site3 Conquest::siteOf(int32_t city, int32_t house) const {
    const Continent::Castle& k = continent_.cities()[static_cast<size_t>(city)].castle;
    if (house < 0 || house >= static_cast<int32_t>(k.houses.size()))
        return {mmOf(k.keep.x), mmOf(k.keep.y), mmOf(k.keepHalf), mmOf(k.keepHalf), mmOf(k.keepAxis.x), mmOf(k.keepAxis.y)};
    const Continent::Castle::House& h = k.houses[static_cast<size_t>(house)];
    return {mmOf(h.pos.x), mmOf(h.pos.y), mmOf(h.halfX), mmOf(h.halfY)};
}

// ---------------------------------------------------------------- what may be built

// A market costs by what it brings: five days of the town's gold, and ten for the second step, so that it has paid for itself
// in ten days, or twenty, wherever it stands. (At one price for all, a capital's was paid back in two: no choice at all.)
int32_t Conquest::stepPrice(int32_t city, Trade trade, int32_t branch, int32_t step) const {
    if (trade == Trade::Keep && branch == kMarket) return std::max(20, (cities_[static_cast<size_t>(city)].income * 5 * step + 5) / 10 * 10);
    return treeStep(trade, branch, step).price;
}

int32_t Conquest::buildPrice(int32_t city, int32_t house, Trade to, int32_t branch) const {
    const Building* b = buildingAt(city, house);
    if (!b) return tradePrice(to);
    if (branch < 1 || branch > branchesOf(b->trade) || b->step >= 2) return 0;
    return stepPrice(city, b->trade, branch, b->step + 1);
}

int32_t Conquest::workNeeded(int32_t city, const Building& b) const {
    const int32_t whole = b.step >= 1 ? 2 * kStepWork : kStepWork;
    for (const Building& o : cities_[static_cast<size_t>(city)].buildings)
        if (o.trade == Trade::Workshop && o.made) return whole / 2;  // (its carpenters)
    return whole;
}

bool Conquest::canBuild(uint8_t side, int32_t city, int32_t house, Trade to, int32_t branch, std::string* why) const {
    const auto no = [&](const char* text) {
        if (why) *why = text;
        return false;
    };
    if (side >= sides_.size() || city < 0 || city >= static_cast<int32_t>(cities_.size())) return no("There is no such town");
    const CityState& c = cities_[static_cast<size_t>(city)];
    const Continent::City& town = continent_.cities()[static_cast<size_t>(city)];
    if (c.owner != side) return no("This town is not yours");
    if (c.banner != kNeutral) return no("Not while an enemy raises his banner here");
    const Building* b = buildingAt(city, house);
    if (!b) {
        if (house < 0 || house >= static_cast<int32_t>(town.castle.houses.size()) || !workshopTrade(to) || branch != 0) return no("Nothing can be built there");
        int32_t shops = 0;
        for (const Building& o : c.buildings) {
            if (o.trade == to) return no("The town has one already");
            shops += workshopTrade(o.trade);
        }
        if (shops >= workshopsMost(city)) return no(town.walled ? "The town has as many workshops as it can keep" : "A village can keep only one workshop");
    } else {
        if (b->working) return no("Work on it is under way");
        if (branch < 1 || branch > branchesOf(b->trade)) return no("Nothing can be built there");
        if (b->step > 0 && branch != b->branch) return no("Closed: this building went another way");
        if (b->step >= 2) return no("There is no more to build here");
        if (b->step == 1 && !town.walled) return no("Only a walled town can build this");
        if (const int32_t hall = b->trade == Trade::Keep && branch == kHall ? hallOf(side) : -1; hall >= 0 && hall != city) return no("You have a Hall of Lords already");
    }
    if (sides_[side].gold < buildPrice(city, house, to, branch)) return no(kDear);
    return true;
}

bool Conquest::build(uint8_t side, int32_t city, int32_t house, Trade to, int32_t branch) {
    if (!canBuild(side, city, house, to, branch)) return false;
    sides_[side].gold -= buildPrice(city, house, to, branch);
    Building* b = building(city, house);
    if (!b) {
        Building n;
        n.house = house, n.trade = to, n.made = false;
        cities_[static_cast<size_t>(city)].buildings.push_back(n);
        b = &cities_[static_cast<size_t>(city)].buildings.back();
    }
    b->working = true;
    b->next = static_cast<uint8_t>(branch);
    b->work = 0;
    return true;
}

// Taken back: work under way is given up (all its gold, if none was done; else half), or the branch, back to the fork, or a
// workshop at its fork, back to a house. Half of what was spent on it comes back.
bool Conquest::canUnbuild(uint8_t side, int32_t city, int32_t house) const {
    const Building* b = buildingAt(city, house);
    if (!b || cities_[static_cast<size_t>(city)].owner != side || cities_[static_cast<size_t>(city)].banner != kNeutral) return false;
    return b->working || b->step > 0 || workshopTrade(b->trade);
}

int32_t Conquest::unbuildGold(int32_t city, int32_t house) const {
    const Building* b = buildingAt(city, house);
    if (!b) return 0;
    if (b->working) {
        const int32_t paid = b->made ? stepPrice(city, b->trade, b->next, b->step + 1) : tradePrice(b->trade);
        return b->work == 0 ? paid : paid / 2;
    }
    return (b->step > 0 ? b->paidBranch : b->paidTrade) / 2;
}

bool Conquest::unbuild(uint8_t side, int32_t city, int32_t house) {
    if (!canUnbuild(side, city, house)) return false;
    sides_[side].gold += unbuildGold(city, house);
    CityState& c = cities_[static_cast<size_t>(city)];
    Building& b = *building(city, house);
    const auto gone = [&] { std::erase_if(c.buildings, [&](const Building& o) { return o.house == house; }); };
    if (b.working) {
        b.working = false, b.work = 0, b.next = 0, b.hands = 0;
        if (!b.made) gone();
        return true;
    }
    if (b.step > 0) {
        const bool watch = b.trade == Trade::Keep && b.branch == kStronghold;
        b.branch = b.step = 0, b.paidBranch = 0;
        if (watch) dismissWatch(city), strengthen(city, false);
    } else {
        c.income += b.rent;
        gone();
    }
    syncOptions(city);
    return true;
}

// ---------------------------------------------------------------- the work

// The men named, or the idle men of the town when none are, stood about the building.
void Conquest::sendBuilders(const Order& o, int32_t house) {
    const Building* b = buildingAt(o.a, house);
    if (!b || !b->working || !world_ || !region_ || (!sides_[o.side].human && o.dead.empty())) return;
    const Vec3 origin = region_->origin();
    const Continent::City& town = continent_.cities()[static_cast<size_t>(o.a)];
    std::vector<uint32_t> men;
    for (const Stack& s : stacks_)
        if (s.owner == o.side && !s.boat && !s.garrison)
            for (const Army& a : s.armies)
                for (const Man& m : a.men) {
                    if (!m.alive() || !m.unit) continue;
                    if (!o.dead.empty()) {
                        if (std::find(o.dead.begin(), o.dead.end(), m.unit) != o.dead.end()) men.push_back(m.unit);
                        continue;
                    }
                    const Unit* u = world_->findUnit(m.unit);
                    if (static_cast<int32_t>(men.size()) >= kSendMost || !u || !u->alive() || u->routed || u->engaged || u->hasMoveTarget || u->stats.gait == Gait::Wheeled) continue;
                    if ((u->pos + origin - town.pos).flat().length() <= town.radius) men.push_back(m.unit);
                }
    // Places along its walls, a pace and a half apart, and a second row behind the first.
    const Site3 at = siteOf(o.a, house);
    const Vec3 mid{fixedMm(at.x) - origin.x, fixedMm(at.y) - origin.y, Fixed::zero()};
    const Vec3 ux{fixedMm(at.ux), fixedMm(at.uy), Fixed::zero()}, uy{-ux.y, ux.x, Fixed::zero()};
    size_t k = 0;
    for (int32_t row = 0; row < 3 && k < men.size(); ++row) {
        const int64_t out = 1300 + 1400 * row, step = 1500;
        for (int32_t side = 0; side < 4 && k < men.size(); ++side) {
            const bool along = side % 2 == 0;
            const int64_t half = along ? at.hx : at.hy, off = (along ? at.hy : at.hx) + out, sign = side < 2 ? -1 : 1;
            for (int64_t t = -half; t <= half && k < men.size(); t += step) {
                const Vec3 n = (along ? uy : ux) * Fixed::fromInt(sign);
                const Vec3 p = mid + (along ? ux : uy) * fixedMm(t) + n * fixedMm(off);
                if (!world_->standable(p)) continue;
                Order go;
                go.kind = Order::Kind::Command, go.side = o.side;
                go.command.player = o.side, go.command.unit = men[k++], go.command.type = Command::Type::Move;
                go.command.target = p;
                go.command.face = n * -Fixed::one();
                commandMen(go);
            }
        }
    }
}

void Conquest::buildStep() {
    if (!world_ || !region_) return;
    const Vec3 origin = region_->origin();
    for (size_t i = 0; i < cities_.size(); ++i) {
        CityState& c = cities_[i];
        if (c.owner >= kNeutral) continue;
        const Continent::City& town = continent_.cities()[i];
        for (size_t k = 0; k < c.buildings.size(); ++k) {
            Building& b = c.buildings[k];
            b.hands = 0;
            if (!b.working || c.banner != kNeutral) continue;
            const Site3 at = siteOf(static_cast<int32_t>(i), b.house);
            const bool anywhere = !sides_[c.owner].human;
            for (const Unit& u : world_->units()) {
                if (u.owner != c.owner || !u.alive() || u.routed || u.engaged || u.hasMoveTarget || u.targetUnit != kNoEntity || u.inAir()) continue;
                if (anywhere) {
                    b.hands += (u.pos + origin - town.pos).flat().length() <= town.radius;
                    continue;
                }
                const int64_t dx = mmOf(u.pos.x + origin.x) - at.x, dy = mmOf(u.pos.y + origin.y) - at.y;
                const int64_t ax = std::abs(dx * at.ux + dy * at.uy) / 1000 - at.hx, ay = std::abs(dy * at.ux - dx * at.uy) / 1000 - at.hy;
                b.hands += ax < kHandMm && ay < kHandMm;
            }
            b.hands = std::min(b.hands, kHandsMost);
            b.work += b.hands * kThinkTicks;
            if (b.work >= workNeeded(static_cast<int32_t>(i), b)) finish(static_cast<int32_t>(i), b);
        }
    }
}

void Conquest::finish(int32_t city, Building& b) {
    CityState& c = cities_[static_cast<size_t>(city)];
    const Continent::City& town = continent_.cities()[static_cast<size_t>(city)];
    b.working = false;
    b.work = b.hands = 0;
    std::string what;
    if (!b.made) {
        b.made = true;
        b.paidTrade = tradePrice(b.trade);
        b.rent = std::min(c.income, town.walled ? kRentWalled : kRentVillage);
        c.income -= b.rent;
        what = tradeName(b.trade);
    } else {
        b.paidBranch += buildPrice(city, b.house, b.trade, b.next);
        b.branch = b.next;
        ++b.step;
        const TreeStep& s = treeStep(b.trade, b.branch, b.step);
        what = s.name;
        if (b.trade == Trade::Keep && b.branch == kStronghold) strengthen(city, true), watchOf(city, true);
    }
    b.next = 0;
    syncOptions(city);
    deed(c.owner, what + " built at " + town.name);
}

// ---------------------------------------------------------------- what comes of it

void Conquest::syncOptions(int32_t city) {
    CityState& c = cities_[static_cast<size_t>(city)];
    const auto has = [&](Trade t) { return std::any_of(c.buildings.begin(), c.buildings.end(), [&](const Building& b) { return b.trade == t && b.made; }); };
    const auto taught = [&](T t) {
        switch (t) {
            case T::Archers: return has(Trade::Range);
            case T::LightCavalry: return has(Trade::Stables);
            case T::HeavyCavalry: return stepAt(city, Trade::Stables, kLancers) > 0;
            case T::HeavyInfantry: return has(Trade::Smithy);
            case T::Pikemen: return stepAt(city, Trade::Smithy, kPikes) > 0;
            case T::DwarfGrenadier: return stepAt(city, Trade::Workshop, kPowder) > 0;
            default: return stepAt(city, Trade::Workshop, kEngines) > 0;
        }
    };
    for (T t : kTaught) {
        const auto it = std::find_if(c.options.begin(), c.options.end(), [&](const Option& o) { return o.type == t && o.left <= 0; });
        if (taught(t) && it == c.options.end()) c.options.push_back(optionFor(t));
        if (taught(t) || it == c.options.end()) continue;
        const int32_t k = static_cast<int32_t>(it - c.options.begin());
        c.options.erase(it);
        if (c.producing == k) c.producing = -1, c.progress = 0, c.fire = false;
        else if (c.producing > k) --c.producing;
    }
}

void Conquest::strengthen(int32_t city, bool mend) {
    if (!world_) return;
    const int32_t pct = stepAt(city, Trade::Keep, kStronghold) > 0 ? 150 : 100;
    for (size_t g = 0; g < gateCity_.size(); ++g)
        if (gateCity_[g] == city) {
            world_->strengthenGate(g, pct);
            if (mend) world_->mendGate(g);
        }
}

// A stronghold's watch: six men at arms, and six archers from its second step, who serve for their keep and never leave it. They
// are a stack of their own, in no lord's hand; of their losses a man is made good each dawn.
void Conquest::watchOf(int32_t city, bool whole) {
    CityState& c = cities_[static_cast<size_t>(city)];
    const int32_t step = stepAt(city, Trade::Keep, kStronghold);
    if (c.owner >= kNeutral || step == 0 || c.banner != kNeutral) return;
    Stack* watch = nullptr;
    for (Stack& s : stacks_)
        if (s.garrison && s.owner == c.owner && s.cx == c.cx && s.cy == c.cy) watch = &s;
    if (!watch) {
        watch = &newStack(c.owner, c.cx, c.cy);
        watch->garrison = true;
    }
    for (int32_t k = 0; k < step; ++k) {
        const T type = k == 0 ? T::LightInfantry : T::Archers;
        const auto it = std::find_if(watch->armies.begin(), watch->armies.end(), [&](const Army& a) { return a.type == type; });
        if (it == watch->armies.end()) {
            Army a = makeArmy(type, "Watch of " + continent_.cities()[static_cast<size_t>(city)].name);
            a.ally = true;  // (for no pay)
            if (!whole) a.men.resize(1), a.soldiers = 1;
            watch->armies.push_back(std::move(a));
            continue;
        }
        if (it->soldiers >= it->fullStrength) continue;
        Man fresh;
        fresh.id = nextId_++;
        if (static_cast<int32_t>(it->men.size()) < it->fullStrength) it->men.push_back(fresh);
        else *std::find_if(it->men.begin(), it->men.end(), [](const Man& m) { return !m.alive(); }) = fresh;
        ++it->soldiers;
        it->seated = false;
    }
}

void Conquest::dismissWatch(int32_t city) {
    const CityState& c = cities_[static_cast<size_t>(city)];
    for (Stack& s : stacks_)
        if (s.garrison && s.owner == c.owner && s.cx == c.cx && s.cy == c.cy) {
            for (Army& a : s.armies) release(a);
            s.armies.clear();
        }
    std::erase_if(stacks_, [](const Stack& s) { return s.armies.empty(); });
}

void Conquest::treesNewDay() {
    for (size_t i = 0; i < cities_.size(); ++i) watchOf(static_cast<int32_t>(i), false);
    for (size_t k = 0; k < returns_.size();) {
        if (day() < returns_[k].day) {
            ++k;
            continue;
        }
        const Return r = returns_[k];
        returns_.erase(returns_.begin() + static_cast<long>(k));
        const int32_t hall = hallOf(r.side);
        if (!sides_[r.side].alive) continue;
        if (hall < 0 || stepAt(hall, Trade::Keep, kHall) < 2) {
            deed(r.side, r.name + " has no hall to come back to");
            continue;
        }
        const CityState& c = cities_[static_cast<size_t>(hall)];
        Stack& home = newStack(r.side, c.cx, c.cy);
        Army hero = makeArmy(T::Hero, r.name);
        hero.rank = r.rank, hero.kills = r.kills, hero.blessings = r.blessings;
        for (Man& m : hero.men) m.rank = r.rank, m.kills = r.kills;
        home.armies.push_back(std::move(hero));
        deed(r.side, r.name + " has come back to us at " + continent_.cities()[static_cast<size_t>(hall)].name);
    }
}

void Conquest::treesChangeHands(int32_t city, uint8_t side) {
    CityState& c = cities_[static_cast<size_t>(city)];
    for (Building& b : c.buildings) b.working = false, b.work = b.hands = 0, b.next = 0;
    std::erase_if(c.buildings, [](const Building& b) { return !b.made; });
    // (One hall to a lord: he keeps his own.)
    for (size_t i = 0; i < cities_.size(); ++i)
        if (static_cast<int32_t>(i) != city && cities_[i].owner == side)
            for (const Building& o : cities_[i].buildings)
                if (o.trade == Trade::Keep && (o.branch == kHall || (o.working && o.next == kHall)))
                    for (Building& b : c.buildings)
                        if (b.trade == Trade::Keep && b.branch == kHall) b.branch = b.step = 0, b.paidBranch = 0;
    // What is left of the loser's watch has nothing to watch: his men again. (A fallen realm's has sworn to the victor already.)
    for (Stack& s : stacks_)
        if (s.garrison && s.owner != side && s.owner != kNeutral && s.cx == c.cx && s.cy == c.cy) s.garrison = false;
    syncOptions(city);
}

// ---------------------------------------------------------------- how it begins

// The keep and the barracks (the largest house) of every town, and a workshop in the next largest for each of the kinds its
// land or its realm has always raised.
void Conquest::treesFromOptions(int32_t city) {
    CityState& c = cities_[static_cast<size_t>(city)];
    const std::vector<Continent::Castle::House>& houses = continent_.cities()[static_cast<size_t>(city)].castle.houses;
    c.buildings.assign(1, Building{});
    std::vector<int32_t> order(houses.size());
    for (size_t k = 0; k < order.size(); ++k) order[k] = static_cast<int32_t>(k);
    const auto area = [&](int32_t k) { return mmOf(houses[static_cast<size_t>(k)].halfX) * mmOf(houses[static_cast<size_t>(k)].halfY); };
    std::stable_sort(order.begin(), order.end(), [&](int32_t a, int32_t b) { return area(a) > area(b); });
    size_t next = 0;
    const auto raise = [&](Trade t, uint8_t branch) {
        for (Building& b : c.buildings)
            if (b.trade == t && (!branch || !b.branch || b.branch == branch)) {  // (the Ironhold has two workshops: engines and powder)
                if (branch && !b.branch) b.branch = branch, b.step = 1;
                return;
            }
        if (next >= order.size()) return;
        Building b;
        b.house = order[next++], b.trade = t, b.branch = branch, b.step = branch ? 1 : 0;
        if (workshopTrade(t)) b.rent = continent_.cities()[static_cast<size_t>(city)].walled ? kRentWalled : kRentVillage;
        c.buildings.push_back(b);
    };
    raise(Trade::Barracks, 0);
    for (const Option& o : c.options) {
        if (o.left > 0) continue;
        switch (o.type) {
            case T::Archers: raise(Trade::Range, 0); break;
            case T::LightCavalry: raise(Trade::Stables, 0); break;
            case T::HeavyCavalry: raise(Trade::Stables, kLancers); break;
            case T::HeavyInfantry: raise(Trade::Smithy, 0); break;
            case T::Pikemen: raise(Trade::Smithy, kPikes); break;
            case T::DwarfGrenadier: raise(Trade::Workshop, kPowder); break;
            case T::Catapult: raise(Trade::Workshop, kEngines); break;
            default: break;
        }
    }
    syncOptions(city);
}

void Conquest::initTrees() {
    for (size_t i = 0; i < cities_.size(); ++i) treesFromOptions(static_cast<int32_t>(i));
}

void Conquest::hashTrees(StateHasher& h) const {
    for (const CityState& c : cities_)
        for (const Building& b : c.buildings) {
            h.addI64(b.house);
            h.addU64(static_cast<uint64_t>(b.trade) | b.branch << 8 | b.step << 12 | b.next << 16 | (b.working ? 1u << 20 : 0u) | (b.made ? 1u << 21 : 0u) | (b.spent ? 1u << 22 : 0u));
            h.addI64(b.work);
            h.addI64(b.paidTrade * 4096 + b.paidBranch);
            h.addI64(b.rent);
        }
    for (const Return& r : returns_) h.addU64(r.side), h.addU64(r.day), h.addI64(r.rank), h.addI64(r.kills), h.addI64(r.blessings);
}

}  // namespace illyria::sim
