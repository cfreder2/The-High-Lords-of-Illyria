// The computer lords of the conquest (docs/GAME_DESIGN.md §4.2.5). Once a day
// each computer side looks at the whole map, as Warlords' computer players do,
// and plays by the same rules as the player:
// - it knows, for each of its cities, the enemy stacks marching on it or
//   lying within a few days' march, and the exact chance (the Warlords dice
//   odds) that they would take it; for each city it does not hold, its worth,
//   its defenders and the chance a given stack has of taking it;
// - it defends: a threatened city keeps everything inside it, and stacks
//   that can get there before the enemy are pulled back, if that can save it;
// - it gathers its armies into stacks of up to eight, merges small stacks
//   when together they could take what neither can alone, and sends them
//   where the prize is best for the risk: neutral towns early, weak enemy
//   cities later, the leader's cities when one side runs away with the war,
//   and above all the towns of its own country that it has lost (the fights
//   are of men, not of dice: a stack never goes at fewer men than the town's
//   own and those of its lord a day from it, whatever the dice say); against
//   walls a Warlord counts men, not dice (menOdds): its idle stacks muster
//   at its town nearest the best prize, and those standing together go as a
//   host at a walled town or a lord's seat when they have the men for it;
// - it minds its seat, which is its realm (Conquest::fallOfRealm), with a
//   guard that grows with its towns; and when it is hopelessly outmatched it
//   bends the knee to the strongest lord (Conquest::council);
// - it trains what fights best for the days it takes (the quickest where a
//   city is threatened), sends what quiet rear cities train to the front
//   (LOC), keeps its upkeep inside its income, raises the walls of frontier
//   towns with the gold left over, and disbands rather than see armies desert.
// Deterministic: integers, the conquest's own seeded Rng, stable orders.
#include <algorithm>
#include <climits>
#include <map>

#include "illyria/sim/conquest.h"
#include "illyria/sim/mode_rules.h"

namespace illyria::sim {

namespace {

// How a difficulty plays. The numbers came from playing the computer lords
// against one another over many seeds (tests/test_conquest_ai.cpp).
struct Temper {
    int32_t attackOdds;   // thousandths needed to attack
    int32_t heroOdds;     // ... with a hero in the stack
    int32_t accept;       // the enemy's chance of taking a city we can live with
    int32_t reactDays10;  // how far off (tenths of days) an enemy marching on us counts as a threat
    int32_t sittingDays10;  // ... and one sitting in its own city (the Warlord waits for it to march)
    int32_t rangeDays10;  // how far a stack will march to attack
    int32_t upkeepShare;  // percent of the income the armies may cost
    int32_t forget;       // percent chance a stack is forgotten for the day
    int32_t blunder;      // percent chance of a random target instead of the best
    int32_t whim;         // percent chance a city trains whatever takes the lord's fancy
    bool gather;          // merges small stacks into big ones for a purpose
    bool vector;          // sends what rear cities train to the front (LOC)
    bool gangUp;          // turns on the leader late in the war
    bool thrifty;         // trains what fights best for the days (else the quickest)
    int32_t care;         // thousandths more needed to attack for each precious army risked
    int32_t mostOdds;     // ... but never more than this
    int32_t menPercent;   // a stack goes only with this percent of the men it will meet (0: the dice alone decide)
    bool yieldToLords;    // bends the knee to a computer lord too (else only to a person: Conquest::council)
};
// The Warlord: the best odds-taking we found (bolder loses armies, timider
// loses the race for the neutral towns; with armies slow to train, bolder than
// it was), six points more for each veteran or rare army a stack would risk,
// an enemy counted a threat once it marches (not while it sits in its own
// walls, which would keep every army home), and every strategy. (40% since
// the small edges made the odds finer and a town must be held while the
// banner rises: at 35% it threw armies away at the walls.)
constexpr Temper kHard{400, 450, 400, 20, 0, 45, 95, 0, 0, 0, true, true, true, true, 60, 850, 90, true};
// The Captain, between them: he gathers his stacks and sends men to the front as the Warlord does, but asks for no more
// than even-handed odds, sees an attack a day off, now and then lets a stack stand idle or takes the second-best prize,
// trains on a whim one time in three, and never turns on the leader.
constexpr Temper kNormal{350, 380, 500, 10, 5, 45, 95, 12, 15, 35, true, true, false, true, 30, 850, 60, true};
// The Knight: attacks at poor odds, sees an attack coming only at the gates,
// forgets a stack one day in four, picks a random target one time in three,
// trains whatever takes its fancy (the quickest with an enemy at the gates),
// never gathers, and wastes a fifth of its income (Conquest::income).
constexpr Temper kEasy{300, 300, 650, 5, 10, 45, 95, 25, 35, 100, false, false, false, false, 0, 1000, 0, false};
const Temper& temperOf(Difficulty d) { return d == Difficulty::Hard ? kHard : d == Difficulty::Normal ? kNormal : kEasy; }

}  // namespace

namespace {
constexpr int32_t kUnitTypes = static_cast<int32_t>(UnitType::Count);
constexpr int32_t kMixed = 320;  // how much a kind he has enough of counts against another of it (economy)
}  // namespace

class ConquestAi {
public:
    ConquestAi(Conquest& c, uint8_t side)
        : c_(c), side_(side), t_(temperOf(c.sides_[side].difficulty)) {}

    void run() {
        survey();
        reorganize();
        survey();  // the stacks have changed
        defend();
        attack();
        builds();
        economy();
        c_.stacks_.erase(std::remove_if(c_.stacks_.begin(), c_.stacks_.end(), [&](const Conquest::Stack& s) {
                             return s.armies.empty();
                         }),
                         c_.stacks_.end());
    }

    // An enemy has marched into one of our towns and begun raising its
    // banner (the Warlord hears of it at once; the Knight only at dawn): send
    // the nearest stack that can beat them there before the banner is up, and
    // failing that the nearest that can reach the walls in time to hold it up.
    void respond(int32_t city) {
        survey();
        const C::CityState& cs = c_.cities_[static_cast<size_t>(city)];
        const std::vector<const Army*> raisers = c_.defendersAt(side_, cs.cx, cs.cy);
        if (raisers.empty()) return;
        const int32_t rate = C::kBannerBase + std::min(static_cast<int32_t>(raisers.size()), C::kMaxStack);
        const int32_t left10 = (C::kBannerFull - cs.bannerProgress) / rate * c_.bannerSlow(city) * 10 / C::kTicksPerDay + 1;  // tenths of days
        std::vector<std::pair<int32_t, size_t>> near;
        for (size_t k = 0; k < c_.stacks_.size(); ++k) {
            const C::Stack& s = c_.stacks_[k];
            if (!ours(s) || s.boat || (s.cx == cs.cx && s.cy == cs.cy)) continue;
            if (s.path.empty() && ownCity(cityHere(s))) continue;  // the guards of our other towns stay where they are
            const int32_t when = eta(s, city);
            if (when <= left10 + 2) near.push_back({when, k});
        }
        std::stable_sort(near.begin(), near.end());
        for (const auto& [when, k] : near) {
            if (c_.attackOdds(view(c_.stacks_[k]), side_, cs.cx, cs.cy) < needed(c_.stacks_[k].armies)) continue;
            if (march(k, cs.cx, cs.cy)) return;
        }
        // None can win: the nearest goes in all the same. A banner counts only the men inside the wall (or on a
        // village's green), so it is by standing in the town, for as long as they last, that they hold it up; at
        // the gates they would hold up nothing.
        for (const auto& [when, k] : near)
            if (march(k, cs.cx, cs.cy)) return;
    }

private:
    using C = Conquest;
    struct CityView {
        int32_t index = 0;
        bool frontier = false;          // an enemy city or field stack is near
        int32_t threatEta = INT32_MAX;  // tenths of days until the nearest threat arrives
        int32_t threatOdds = 0;         // the worst chance a threat has of taking it
        size_t threatStack = SIZE_MAX;  // that threat
        int64_t threatMen = 0;          // a host marching on it together: its men (0: the threat is one stack, and the dice's)
    };

    Conquest& c_;
    uint8_t side_;
    Temper t_;
    std::vector<CityView> mine_;          // our cities
    std::map<int32_t, size_t> cityView_;  // city index -> mine_
    std::vector<uint8_t> used_;           // per stack index: has orders today
    std::vector<int32_t> claimed_;        // cities a stack is already sent at
    std::vector<uint32_t> guards_;        // stacks that stay home as garrisons today
    int32_t staging_ = -1;                // our city nearest the next prize

    bool chance(int32_t percent) { return percent > 0 && static_cast<int32_t>(c_.aiRng_.nextBelow(100)) < percent; }
    bool ours(const C::Stack& s) const { return s.owner == side_ && !s.garrison && !s.armies.empty(); }  // (a stronghold's watch is no lord's to send)
    bool foe(const C::Stack& s) const { return s.owner != side_ && s.owner != C::kNeutral && !s.garrison && !s.armies.empty(); }
    static std::vector<const Army*> viewOf(const std::vector<Army>& armies) {
        std::vector<const Army*> v;
        for (const Army& a : armies) v.push_back(&a);
        return v;
    }
    static std::vector<const Army*> view(const C::Stack& s) { return viewOf(s.armies); }
    static bool hasHero(const C::Stack& s) {
        for (const Army& a : s.armies)
            if (a.hero()) return true;
        return false;
    }
    // The odds a stack needs before it attacks: better with a hero in it, and
    // better still for each veteran or rare army that could be lost for good.
    int32_t needed(const std::vector<Army>& armies) const {
        int32_t precious = 0;
        bool hero = false;
        for (const Army& a : armies) {
            hero = hero || a.hero();
            precious += !a.hero() && C::precious(a);
        }
        return std::min(t_.mostOdds, std::max(t_.attackOdds / 2, (hero ? t_.heroOdds : t_.attackOdds) + t_.care * precious - weary()));
    }
    // A Warlord grows bolder as the war drags on: from day 30, two thousandths less in the odds it asks for each day (to half
    // of them at the most), and from the same day fewer men in the ratio, so that two equal lords do not sit behind their
    // walls for ever (the first 60-day runs of illyria_conquestsim showed the towns changing hands once in five days).
    int32_t weary() const { return t_.gather ? std::clamp(static_cast<int32_t>(c_.day()) - 30, 0, 150) * 2 : 0; }
    // The men a stack would meet at a place: whoever stands there, and the other stacks of the town's lord that could be
    // in it within a day (the fights are of men: the dice do not see the ones about to arrive).
    int64_t menMet(int32_t cx, int32_t cy) const {
        int64_t men = 0;
        for (const Army* a : c_.defendersAt(side_, cx, cy)) men += a->soldiers;
        const int32_t city = c_.cityAt(cx, cy);
        if (city < 0) return men;
        const uint8_t lord = c_.cities_[static_cast<size_t>(city)].owner;
        for (const C::Stack& e : c_.stacks_) {
            if (!foe(e) || e.owner != lord || (e.cx == cx && e.cy == cy) || eta(e, city) > 10) continue;
            for (const Army& a : e.armies) men += a.soldiers;
        }
        return men;
    }
    // Enough men to go at a place (a Knight goes on the dice alone).
    bool enough(const std::vector<Army>& armies, int32_t cx, int32_t cy) const {
        int64_t mine = 0;
        for (const Army& a : armies) mine += a.soldiers;
        const int32_t percent = t_.menPercent == 0 ? 0 : std::max(55, t_.menPercent - std::clamp(static_cast<int32_t>(c_.day()) - 30, 0, 35));
        return mine * 100 >= menMet(cx, cy) * percent;
    }
    // What the men say of a force going at a place, in thousandths (the dice reckon armies one against one; a real
    // fight is of men, and numbers tell): even at as many men as it will meet, every tenth more men than that a
    // hundred more. Men behind a wall count three times over: measured (illyria_conquestsim siege, docs/BALANCE.md),
    // two men to one at a walled town's gate are beaten off and four to one take it in two days and a half.
    // And behind a wall with outworks four times (Continent::City::wallWorthPct): a lord weighs the ditch, the barrier
    // and the manned towers when he chooses what to attack, by the sum a skirmish's siege is mustered with (stormOdds).
    int32_t menOdds(int64_t mine, int64_t theirs, int32_t city) const {
        return stormOdds(mine, theirs, city >= 0 ? c_.continent_.cities()[static_cast<size_t>(city)].wallWorthPct() : 100);
    }
    // The odds a force going by its men wants (a host, or a stack the dice would never send at a wall): a Warlord's with
    // a hero, less as the war drags on.
    int32_t menNeeded() const { return std::max(300, t_.heroOdds - weary()); }
    // Tenths of days to march so many millimetres of level plains at so many a second.
    static int32_t days10(int64_t mm, int64_t speed) {
        return static_cast<int32_t>(std::min<int64_t>(INT32_MAX - 1, mm * C::kTicksPerSecond * 10 / (std::max<int64_t>(1, speed) * C::kTicksPerDay)));
    }
    // Tenths of days for a stack to reach a city: fliers straight there at
    // their pace, walkers the way a man would go on foot (marchField) at the
    // pace of their slowest army on the plain.
    int32_t eta(const C::Stack& s, int32_t city) const {
        const C::CityState& t = c_.cities_[static_cast<size_t>(city)];
        const C::Pace p = c_.paceOf(s);
        if (p.air) {
            const int64_t dx = std::abs(t.cx - s.cx), dy = std::abs(t.cy - s.cy);
            const int64_t mm = (std::max(dx, dy) * 1000 + std::min(dx, dy) * 414) * C::kCell;
            return days10(mm, int64_t{p.flight} * (100 + p.quicker) / 100);
        }
        const uint16_t f = c_.marchField(city)[static_cast<size_t>(s.cy) * c_.nx_ + s.cx];
        if (f == UINT16_MAX || p.gaits == 0) return INT32_MAX;
        int32_t slowest = INT32_MAX;
        for (int32_t k = 0; k < p.gaits; ++k) slowest = std::min(slowest, p.speed[k]);
        return days10(int64_t{f} * 1000, int64_t{slowest} * (100 + p.quicker) / 100);
    }
    // Tenths of days for light infantry from one city to another.
    int32_t cityDays10(int32_t from, int32_t to) const {
        const C::CityState& f = c_.cities_[static_cast<size_t>(from)];
        const uint16_t d = c_.marchField(to)[static_cast<size_t>(f.cy) * c_.nx_ + f.cx];
        return d == UINT16_MAX ? INT32_MAX : days10(int64_t{d} * 1000, C::groundSpeed(UnitType::LightInfantry));
    }
    int32_t cityHere(const C::Stack& s) const { return c_.cityAt(s.cx, s.cy); }
    bool ownCity(int32_t city) const { return city >= 0 && c_.cities_[static_cast<size_t>(city)].owner == side_; }
    // Standing in a city where our banner is going up: it holds there until
    // the city is ours (leaving would throw the banner away).
    bool raising(const C::Stack& s) const {
        const int32_t city = cityHere(s);
        return s.path.empty() && city >= 0 && c_.cities_[static_cast<size_t>(city)].banner == side_;
    }
    bool threatened(const CityView& v) const { return v.threatOdds > t_.accept; }

    // What we hold and what threatens it.
    void survey() {
        mine_.clear();
        cityView_.clear();
        for (size_t i = 0; i < c_.cities_.size(); ++i) {
            const C::CityState& cs = c_.cities_[i];
            if (cs.owner != side_) continue;
            CityView v;
            v.index = static_cast<int32_t>(i);
            for (size_t j = 0; j < c_.cities_.size() && !v.frontier; ++j) {
                const C::CityState& o = c_.cities_[j];
                v.frontier = o.owner != side_ && o.owner != C::kNeutral && cityDays10(static_cast<int32_t>(j), v.index) <= 30;
            }
            struct Host {
                int64_t men = 0;
                int32_t stacks = 0;
                size_t biggest = SIZE_MAX;
            };
            std::map<uint8_t, Host> hosts;  // per lord: his stacks marching on it together, or at its walls
            for (size_t k = 0; k < c_.stacks_.size(); ++k) {
                const C::Stack& e = c_.stacks_[k];
                if (!foe(e)) continue;
                const int32_t when = eta(e, v.index);
                const bool garrisoned = e.path.empty() && c_.cityAt(e.cx, e.cy) >= 0;  // sitting in its own walls
                if (((e.path.empty() && e.cx == cs.cx && e.cy == cs.cy) || (!e.path.empty() && e.path.back() == std::make_pair(cs.cx, cs.cy))) && when <= t_.reactDays10) {
                    Host& h = hosts[e.owner];
                    for (const Army& a : e.armies) h.men += a.soldiers;
                    ++h.stacks;
                    if (h.biggest == SIZE_MAX || e.armies.size() > c_.stacks_[h.biggest].armies.size()) h.biggest = k;
                }
                if (!garrisoned && when <= 20) v.frontier = true;
                // Marching on us, or idle in the field within reach: a threat.
                // A garrison next door, or a stack marching elsewhere: only
                // when it is all but at the gates.
                const bool atUs = !e.path.empty() && e.path.back() == std::make_pair(cs.cx, cs.cy);
                const int32_t reach = atUs || (e.path.empty() && !garrisoned) ? t_.reactDays10 : garrisoned ? t_.sittingDays10 : 5;
                if (when > reach) continue;
                const int32_t odds = c_.attackOdds(view(e), e.owner, cs.cx, cs.cy);
                if (odds > v.threatOdds || (odds == v.threatOdds && when < v.threatEta)) {
                    v.threatOdds = odds;
                    v.threatStack = k;
                }
                v.threatEta = std::min(v.threatEta, when);
            }
            // A host is one threat, and the men say what it is (as they say it to the host: menOdds).
            for (const auto& [lord, h] : hosts) {
                if (h.stacks < 2) continue;
                int64_t here = 0;
                for (const Army* a : c_.defendersAt(lord, cs.cx, cs.cy)) here += a->soldiers;
                const int32_t odds = menOdds(h.men, here, v.index);
                if (odds <= v.threatOdds) continue;
                v.threatOdds = odds;
                v.threatMen = h.men;
                v.threatStack = h.biggest;
            }
            cityView_[v.index] = mine_.size();
            mine_.push_back(v);
        }
        used_.assign(c_.stacks_.size(), 0);
    }

    // In each of our cities: the weakest army stays as the garrison (all of
    // them, under threat), the rest form strike stacks of up to eight,
    // strongest first, the hero leading the first.
    void reorganize() {
        guards_.clear();
        std::map<int32_t, std::vector<size_t>> byCell;  // idle stacks of ours in our cities
        for (size_t k = 0; k < c_.stacks_.size(); ++k) {
            const C::Stack& s = c_.stacks_[k];
            if (!ours(s) || !s.path.empty() || s.boat || !ownCity(cityHere(s))) continue;
            byCell[s.cy * c_.nx_ + s.cx].push_back(k);
        }
        for (const auto& [cell, list] : byCell) {
            const int32_t cx = cell % c_.nx_, cy = cell / c_.nx_;
            const CityView& v = mine_[cityView_[c_.cityAt(cx, cy)]];
            std::vector<Army> pool;
            for (size_t k : list)
                for (const Army& a : c_.stacks_[k].armies) pool.push_back(a);
            // Green common troops first: they garrison; veterans and rare
            // troops (precious: nobody can replace them) ride out last.
            std::stable_sort(pool.begin(), pool.end(), [](const Army& a, const Army& b) {
                if (C::precious(a) != C::precious(b)) return C::precious(b);
                const int32_t sa = C::strength(a), sb = C::strength(b);
                return sa != sb ? sa < sb : a.id < b.id;
            });
            // As many guards as it takes to hold off the threat at the odds
            // we accept (all of them when even that is not enough), else one.
            size_t keep = 1;
            if (threatened(v)) {
                // Everyone stays, unless all but one guard could go out and
                // destroy the threat itself (the best defence, when the odds are good).
                keep = pool.size();
                if (t_.gather && pool.size() > 1 && v.threatMen == 0) {
                    const C::Stack& e = c_.stacks_[v.threatStack];
                    std::vector<Army> out(pool.begin() + 1, pool.end());
                    if (c_.attackOdds(viewOf(out), side_, e.cx, e.cy) >= needed(out)) keep = 1;
                }
            } else if (v.threatStack != SIZE_MAX && pool.size() > 1) {
                const C::Stack& e = c_.stacks_[v.threatStack];
                const std::vector<int32_t> att = c_.lineup(view(e), e.owner, cx, cy, false);
                std::vector<const Army*> held;
                keep = pool.size();
                for (size_t n = 0; n < pool.size(); ++n) {
                    if (pool[n].hero() || pool[n].type == UnitType::Catapult) continue;
                    held.push_back(&pool[n]);
                    if (C::winChance(att, c_.lineup(held, side_, cx, cy, true)) <= t_.accept) {
                        keep = held.size();
                        break;
                    }
                }
            }
            // His seat is his realm (Conquest::fallOfRealm): its guard grows with what he stands to lose, a squad more for
            // every four towns, five at the most.
            if (c_.seatOf(side_) == c_.cityAt(cx, cy)) keep = std::max(keep, std::min<size_t>(5, 1 + mine_.size() / 4));
            std::vector<Army> guard, strike;
            // Siege engines are for taking towns, not for holding them.
            for (const Army& a : pool) {
                if (!a.hero() && a.type != UnitType::Catapult && guard.size() < keep) guard.push_back(a);
                else strike.push_back(a);
            }
            // A hero (or an engine) never rides out alone: with nobody to fight beside, he stays.
            if (strike.size() == 1 && (strike.front().hero() || strike.front().type == UnitType::Catapult)) {
                guard.push_back(strike.front());
                strike.clear();
            }
            std::reverse(strike.begin(), strike.end());  // strongest (the hero) first
            // ... and the engines with the first stack, which goes for the walls.
            std::stable_partition(strike.begin(), strike.end(), [](const Army& a) { return a.hero() || a.type == UnitType::Catapult; });
            std::vector<std::vector<Army>> stacks;
            for (size_t g = 0; g < guard.size(); g += C::kMaxStack)
                stacks.emplace_back(guard.begin() + static_cast<long>(g), guard.begin() + static_cast<long>(std::min(guard.size(), g + C::kMaxStack)));
            for (size_t g = 0; g < strike.size(); g += C::kMaxStack)
                stacks.emplace_back(strike.begin() + static_cast<long>(g), strike.begin() + static_cast<long>(std::min(strike.size(), g + C::kMaxStack)));
            // Reuse the stacks already there (ids stay put), new ones for the rest.
            for (size_t k = 0; k < stacks.size(); ++k) {
                C::Stack& st = k < list.size() ? c_.stacks_[list[k]] : c_.newStack(side_, cx, cy);
                st.armies = std::move(stacks[k]);
                if (k * C::kMaxStack < guard.size()) guards_.push_back(st.id);
            }
            for (size_t k = stacks.size(); k < list.size(); ++k) c_.stacks_[list[k]].armies.clear();
        }
        c_.stacks_.erase(std::remove_if(c_.stacks_.begin(), c_.stacks_.end(), [&](const C::Stack& s) {
                             return s.armies.empty();
                         }),
                         c_.stacks_.end());
    }

    // Is this stack a garrison, set to stay home today?
    bool isGarrison(size_t k) const {
        const C::Stack& s = c_.stacks_[k];
        return s.path.empty() && std::find(guards_.begin(), guards_.end(), s.id) != guards_.end();
    }
    // In a threatened city of ours: it does not leave, except to strike the threat itself.
    bool pinned(size_t k) const {
        const int32_t home = cityHere(c_.stacks_[k]);
        return ownCity(home) && threatened(mine_[cityView_.at(home)]);
    }

    bool march(size_t k, int32_t cx, int32_t cy) {
        C::Stack& s = c_.stacks_[k];
        std::vector<std::pair<int32_t, int32_t>> path;
        if (!c_.planRoute(s, cx, cy, path) || path.empty()) return false;  // on foot, or by boat
        if (s.path.empty() || s.path.front() != path.front()) s.progress = 0;  // the way made to the next cell counts
        s.path = std::move(path);
        used_[k] = 1;
        return true;
    }

    // Save the cities that can be saved, the capital first: bring home the
    // stacks that can get there before the enemy does, as many as it takes.
    void defend() {
        std::vector<size_t> order;
        for (size_t i = 0; i < mine_.size(); ++i)
            if (threatened(mine_[i])) order.push_back(i);
        const auto value = [&](size_t i) {
            const int32_t c = mine_[i].index;
            return c_.cities_[static_cast<size_t>(c)].income + (c_.continent_.cities()[static_cast<size_t>(c)].capital ? 100 : 0);
        };
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return value(a) > value(b); });
        for (size_t i : order) {
            const CityView& v = mine_[i];
            const C::CityState& cs = c_.cities_[static_cast<size_t>(v.index)];
            const C::Stack& threat = c_.stacks_[v.threatStack];
            std::vector<std::pair<int32_t, size_t>> help;  // (eta, stack), nearest first
            for (size_t k = 0; k < c_.stacks_.size(); ++k) {
                const C::Stack& s = c_.stacks_[k];
                if (!ours(s) || used_[k] || (s.cx == cs.cx && s.cy == cs.cy && s.path.empty()) || raising(s)) continue;
                if (s.path.empty() && (isGarrison(k) || pinned(k))) continue;  // another city's guard stays
                const int32_t when = eta(s, v.index);
                if (when <= v.threatEta + 5) help.push_back({when, k});
            }
            std::stable_sort(help.begin(), help.end());
            std::vector<const Army*> def = c_.defendersAt(threat.owner, cs.cx, cs.cy);
            const std::vector<int32_t> att = c_.lineup(view(threat), threat.owner, cs.cx, cs.cy, false);
            int32_t odds = v.threatOdds;
            size_t take = 0;
            while (take < help.size() && odds > t_.accept) {
                for (const Army& a : c_.stacks_[help[take].second].armies) def.push_back(&a);
                odds = C::winChance(att, c_.lineup(def, side_, cs.cx, cs.cy, true));
                if (v.threatMen > 0) {
                    int64_t men = 0;
                    for (const Army* a : def) men += a->soldiers;
                    odds = std::max(odds, menOdds(v.threatMen, men, v.index));
                }
                ++take;
            }
            // Lost anyway? Then do not throw good armies after it.
            if (odds > 600 && odds > v.threatOdds - 150) continue;
            for (size_t h = 0; h < take; ++h) march(help[h].second, cs.cx, cs.cy);
        }
    }

    // What a city is worth to us.
    int32_t worth(int32_t city, int32_t leader) const {
        const C::CityState& t = c_.cities_[static_cast<size_t>(city)];
        int32_t v = 10 + t.income / 2;
        const uint32_t day = c_.day();
        if (t.owner == C::kNeutral) {
            v += day < 30 ? 8 : 2;  // the race for the neutral towns comes first
        } else {
            v += day < 30 ? 0 : 5;  // then the enemy's
            if (c_.continent_.cities()[static_cast<size_t>(city)].capital) v += 10;
            // A lord's seat is his realm: every town he holds comes with it (Conquest::fallOfRealm).
            if (t_.gather && c_.seatOf(t.owner) == city) v += 4 * c_.citiesOwned(t.owner);
            if (t_.gangUp && t.owner == leader) v += 15;
            // Our own country, lost: the first thing to win back (its land and its people were ours).
            if (t_.gangUp && c_.continent_.cities()[static_cast<size_t>(city)].owner == c_.factionOf(side_)) v += 12;
        }
        // Position: a town among our own is easy to hold.
        for (const CityView& m : mine_)
            if (cityDays10(m.index, city) <= 20) v += 3;
        // Land: a town brings the hexes round it, and those are worth a
        // little (gold, and the home-land edge): one point for every two
        // not yet ours.
        std::vector<int32_t> ring{c_.hexAt(t.cx, t.cy)};
        C::hexNeighbours(ring.front(), ring);
        int32_t land = 0;
        for (int32_t h : ring) land += c_.hexes_[static_cast<size_t>(h)].land && c_.hexes_[static_cast<size_t>(h)].owner != side_;
        v += land / 2;
        return v;
    }

    // The side running away with the war, if any (not us): at least twelve
    // cities, and half as many again as the next.
    int32_t leader() const {
        int32_t best = -1, bestN = 0, second = 0;
        for (size_t s = 0; s < c_.sides_.size(); ++s) {
            const int32_t n = c_.citiesOwned(static_cast<uint8_t>(s));
            if (n > bestN) {
                second = bestN;
                bestN = n;
                best = static_cast<int32_t>(s);
            } else {
                second = std::max(second, n);
            }
        }
        if (best == side_ || bestN < 12 || bestN * 2 < second * 3) return -1;
        return best;
    }

    void attack() {
        const int32_t lead = leader();
        for (size_t k = 0; k < c_.stacks_.size(); ++k) {
            const C::Stack& s = c_.stacks_[k];
            if (!ours(s) || s.path.empty()) continue;
            const int32_t city = c_.cityAt(s.path.back().first, s.path.back().second);
            if (city >= 0 && !ownCity(city)) claimed_.push_back(city);  // already on its way
        }
        // Our city nearest the best prize: where rear cities send their recruits.
        int32_t prize = -1, prizeScore = -1;
        for (size_t i = 0; i < c_.cities_.size(); ++i) {
            const C::CityState& t = c_.cities_[i];
            if (t.owner == side_) continue;
            int32_t near = INT32_MAX;
            for (const CityView& m : mine_) near = std::min(near, cityDays10(m.index, static_cast<int32_t>(i)));
            if (near == INT32_MAX) continue;
            const int32_t score = worth(static_cast<int32_t>(i), lead) * 100 / (near + 10);
            if (score > prizeScore) {
                prizeScore = score;
                prize = static_cast<int32_t>(i);
            }
        }
        staging_ = -1;
        if (prize >= 0) {
            int32_t best = INT32_MAX;
            for (const CityView& m : mine_) {
                const int32_t d = cityDays10(m.index, prize);
                if (d < best) {
                    best = d;
                    staging_ = m.index;
                }
            }
        }
        // Strike stacks, biggest first.
        std::vector<size_t> strikers;
        for (size_t k = 0; k < c_.stacks_.size(); ++k) {
            const C::Stack& s = c_.stacks_[k];
            if (ours(s) && s.path.empty() && !used_[k] && !isGarrison(k) && !raising(s)) strikers.push_back(k);
        }
        std::stable_sort(strikers.begin(), strikers.end(), [&](size_t a, size_t b) { return c_.stacks_[a].armies.size() > c_.stacks_[b].armies.size(); });
        for (size_t k : strikers) {
            if (used_[k]) continue;
            if (chance(t_.forget)) continue;  // an Easy lord forgets what he was doing
            if (strikeFrom(k, lead)) continue;
            if (pinned(k)) continue;  // stays to hold a threatened city
            if (t_.gather && (gather(k, lead) || muster(k))) continue;
            if (mine_.empty() && firstTown(k)) continue;
            goHome(k);
        }
    }

    // The cities worth marching on from where a stack stands, best first:
    // (-rough score, city), the odds still to be weighed.
    std::vector<std::pair<int32_t, int32_t>> prizes(const C::Stack& s, int32_t lead, size_t most) const {
        std::vector<std::pair<int32_t, int32_t>> cand;
        for (size_t i = 0; i < c_.cities_.size(); ++i) {
            const C::CityState& t = c_.cities_[i];
            if (t.owner == side_) continue;
            // (a warband with no town has nobody to bring engines up behind it: under shut gates it only dies)
            if (mine_.empty() && c_.continent_.cities()[i].walled) continue;
            if (std::find(claimed_.begin(), claimed_.end(), static_cast<int32_t>(i)) != claimed_.end()) continue;
            const int32_t when = eta(s, static_cast<int32_t>(i));
            if (when > t_.rangeDays10) continue;
            cand.push_back({-(worth(static_cast<int32_t>(i), lead) * 100 / (when + 10)), static_cast<int32_t>(i)});
        }
        std::stable_sort(cand.begin(), cand.end());
        if (cand.size() > most) cand.resize(most);
        return cand;
    }

    // A stack of ours marching to join this one, there within a day.
    bool reinforced(size_t k) const {
        const C::Stack& s = c_.stacks_[k];
        const int32_t here = cityHere(s);
        if (!ownCity(here)) return false;
        for (const C::Stack& o : c_.stacks_)
            if (ours(o) && !o.path.empty() && o.path.back() == std::make_pair(s.cx, s.cy) && eta(o, here) <= 10) return true;
        return false;
    }

    // Send a strike stack at the best prize it can take at good odds: a
    // city, or an enemy stack in the field near our cities.
    bool strikeFrom(size_t k, int32_t lead) {
        const C::Stack& s = c_.stacks_[k];
        struct Option {
            int32_t score, cx, cy, city, odds;
        };
        std::vector<Option> options;
        const int32_t need = needed(s.armies);
        if (!pinned(k)) {
            for (const auto& [rough, city] : prizes(s, lead, 8)) {
                const C::CityState& t = c_.cities_[static_cast<size_t>(city)];
                const int32_t odds = c_.attackOdds(view(s), side_, t.cx, t.cy);
                if (odds >= need && enough(s.armies, t.cx, t.cy)) options.push_back({-rough * odds / 1000, t.cx, t.cy, city, odds});
            }
        } else if (t_.gather) {
            // Held at home by a threat: strike the threat itself, in a city or not.
            const CityView& m = mine_[cityView_.at(cityHere(s))];
            const C::Stack& e = c_.stacks_[m.threatStack];
            const int32_t odds = c_.attackOdds(view(s), side_, e.cx, e.cy);
            if (odds >= need && enough(s.armies, e.cx, e.cy)) options.push_back({1000, e.cx, e.cy, c_.cityAt(e.cx, e.cy), odds});
        }
        if (t_.reactDays10 >= 10) {
            for (const CityView& m : mine_) {
                if (m.threatStack == SIZE_MAX) continue;
                const C::Stack& e = c_.stacks_[m.threatStack];
                if (c_.cityAt(e.cx, e.cy) >= 0) continue;  // a stack in a city is a city target
                const int32_t d = std::max(std::abs(e.cx - s.cx), std::abs(e.cy - s.cy));
                if (d > 12) continue;
                const int32_t odds = c_.attackOdds(view(s), side_, e.cx, e.cy);
                if (odds >= need && enough(s.armies, e.cx, e.cy)) options.push_back({3000 / (d + 10) * odds / 1000 + 20, e.cx, e.cy, -1, odds});
            }
        }
        std::stable_sort(options.begin(), options.end(), [](const Option& a, const Option& b) { return a.score > b.score; });
        if (t_.gather && !pinned(k) && host(k, lead, options.empty() ? 0 : options.front().score)) return true;
        if (options.empty()) return false;
        // Reinforcements a day off: unless the prize is sure, wait for them.
        if (t_.gather && options.front().odds < 850 && reinforced(k)) {
            used_[k] = 1;
            return true;
        }
        if (options.size() > 1 && chance(t_.blunder)) std::swap(options[0], options[c_.aiRng_.nextBelow(static_cast<uint32_t>(options.size()))]);
        for (size_t o = 0; o < options.size() && o < 3; ++o) {
            if (!march(k, options[o].cx, options[o].cy)) continue;
            if (options[o].city >= 0) claimed_.push_back(options[o].city);
            if (t_.gather) spare(k, options[o].cx, options[o].cy);
            return true;
        }
        return false;
    }

    // By its men, not the dice: this stack, or with it the strike stacks standing beside it (the fewest that will do,
    // three at the most: a host), goes at a prize the dice would not send it at, when that prize is half as good again
    // as the best the dice allow it alone (a walled town for a village, a lord's seat for a town). A host sets out
    // together, and its fight is one fight.
    bool host(size_t k, int32_t lead, int32_t alone) {
        const C::Stack& s = c_.stacks_[k];
        std::vector<size_t> with;
        for (size_t j = 0; j < c_.stacks_.size(); ++j) {
            const C::Stack& o = c_.stacks_[j];
            if (j != k && ours(o) && o.cx == s.cx && o.cy == s.cy && o.path.empty() && !o.boat && !used_[j] && !isGarrison(j) && !raising(o)) with.push_back(j);
        }
        std::stable_sort(with.begin(), with.end(), [&](size_t a, size_t b) { return c_.stacks_[a].armies.size() > c_.stacks_[b].armies.size(); });
        if (with.size() > 2) with.resize(2);
        const std::vector<std::pair<int32_t, int32_t>> near = prizes(s, lead, 8);
        int64_t men = 0;
        for (const Army& a : s.armies) men += a.soldiers;
        for (size_t n = 0; n <= with.size(); ++n) {
            if (n > 0)
                for (const Army& a : c_.stacks_[with[n - 1]].armies) men += a.soldiers;
            int32_t best = 0, bestCity = -1;
            for (const auto& [rough, city] : near) {
                const C::CityState& t = c_.cities_[static_cast<size_t>(city)];
                const int32_t odds = menOdds(men, menMet(t.cx, t.cy), city);
                if (odds < menNeeded()) continue;
                const int32_t score = -rough * odds / 1000;
                if (score > best) best = score, bestCity = city;
            }
            if (bestCity < 0 || best * 2 <= alone * 3) continue;
            const C::CityState& t = c_.cities_[static_cast<size_t>(bestCity)];
            if (!march(k, t.cx, t.cy)) return false;
            for (size_t m = 0; m < n; ++m) march(with[m], t.cx, t.cy);
            claimed_.push_back(bestCity);
            return true;
        }
        return false;
    }

    // Nothing to strike at and nobody to join: a Warlord's idle stacks muster at his town nearest the best prize, where
    // they stand together (reorganize makes them stacks of eight) and go as a host when they are enough.
    bool muster(size_t k) {
        const C::Stack& s = c_.stacks_[k];
        if (staging_ < 0 || !ownCity(cityHere(s))) return false;
        if (cityHere(s) == staging_) return true;
        if (eta(s, staging_) > 60) return false;
        const C::CityState& to = c_.cities_[static_cast<size_t>(staging_)];
        return march(k, to.cx, to.cy);
    }

    // A stack setting out from one of our cities leaves its veterans and
    // rare troops behind, the best first, when the attack does not need
    // them: those who are not there cannot fall.
    void spare(size_t k, int32_t tx, int32_t ty) {
        if (!ownCity(cityHere(c_.stacks_[k]))) return;
        std::vector<Army> go = c_.stacks_[k].armies, stay;
        std::vector<size_t> order;
        for (size_t a = 0; a < go.size(); ++a)
            if (!go[a].hero() && C::precious(go[a])) order.push_back(a);
        if (order.empty()) return;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return C::strength(go[a]) > C::strength(go[b]); });
        std::vector<uint8_t> left(go.size(), 0);
        for (size_t a : order) {
            std::vector<Army> rest;
            bool soldiers = false;
            left[a] = 1;
            for (size_t b = 0; b < go.size(); ++b)
                if (!left[b]) {
                    rest.push_back(go[b]);
                    soldiers = soldiers || !go[b].hero();
                }
            if (!soldiers || c_.attackOdds(viewOf(rest), side_, tx, ty) < needed(rest) || !enough(rest, tx, ty)) left[a] = 0;
        }
        std::vector<Army> rest;
        for (size_t b = 0; b < go.size(); ++b) (left[b] ? stay : rest).push_back(go[b]);
        if (stay.empty()) return;
        c_.stacks_[k].armies = std::move(rest);
        const int32_t cx = c_.stacks_[k].cx, cy = c_.stacks_[k].cy;
        C::Stack& home = c_.newStack(side_, cx, cy);  // (may move the stacks: nothing above is kept)
        home.armies = std::move(stay);
        used_.push_back(1);
    }

    // The best odds a stack has on its own against the prizes near it.
    int32_t bestAlone(const C::Stack& s, int32_t lead) const {
        int32_t best = 0;
        for (const auto& [rough, target] : prizes(s, lead, 4)) {
            const C::CityState& t = c_.cities_[static_cast<size_t>(target)];
            best = std::max(best, c_.attackOdds(view(s), side_, t.cx, t.cy));
        }
        return best;
    }

    // Too weak to attack alone: join a bigger strike stack of ours nearby
    // when, together, they could take a prize neither can take alone.
    bool gather(size_t k, int32_t lead) {
        const C::Stack& s = c_.stacks_[k];
        for (size_t j = 0; j < c_.stacks_.size(); ++j) {
            const C::Stack& o = c_.stacks_[j];
            if (j == k || !ours(o) || !o.path.empty() || used_[j] || isGarrison(j)) continue;
            if (o.armies.size() + s.armies.size() > C::kMaxStack) continue;
            if (o.armies.size() < s.armies.size() || (o.armies.size() == s.armies.size() && o.id > s.id)) continue;
            const int32_t city = cityHere(o);
            if (!ownCity(city) || eta(s, city) > 15) continue;
            std::vector<const Army*> both = view(o);
            for (const Army& a : s.armies) both.push_back(&a);
            std::vector<Army> together = o.armies;
            together.insert(together.end(), s.armies.begin(), s.armies.end());
            const int32_t need = std::max(needed(together), bestAlone(o, lead) + 1);
            for (const auto& [rough, target] : prizes(o, lead, 4)) {
                const C::CityState& t = c_.cities_[static_cast<size_t>(target)];
                if (c_.attackOdds(both, side_, t.cx, t.cy) < need || !enough(together, t.cx, t.cy)) continue;
                if (!march(k, o.cx, o.cy)) break;
                used_[j] = 1;  // it waits for us
                return true;
            }
        }
        return false;
    }

    // A lord with no town at all does not stand in a field waiting for good odds: his purse is running out. He goes at the
    // open village that costs him the least, by the men there and the march.
    bool firstTown(size_t k) {
        const C::Stack& s = c_.stacks_[k];
        int32_t best = -1;
        int64_t bestCost = INT64_MAX;
        for (size_t i = 0; i < c_.cities_.size(); ++i) {
            const int32_t city = static_cast<int32_t>(i);
            if (c_.continent_.cities()[i].walled || std::find(claimed_.begin(), claimed_.end(), city) != claimed_.end()) continue;
            const int32_t when = eta(s, city);
            if (when == INT32_MAX) continue;
            const int64_t cost = int64_t{when} + menMet(c_.cities_[i].cx, c_.cities_[i].cy);
            if (cost < bestCost) bestCost = cost, best = city;
        }
        if (best < 0 || !march(k, c_.cities_[static_cast<size_t>(best)].cx, c_.cities_[static_cast<size_t>(best)].cy)) return false;
        claimed_.push_back(best);
        return true;
    }

    // A stack idle in the field goes to the nearest city of ours.
    void goHome(size_t k) {
        const C::Stack& s = c_.stacks_[k];
        if (ownCity(cityHere(s))) return;
        int32_t best = -1, bestD = INT32_MAX;
        for (const CityView& m : mine_) {
            const int32_t d = eta(s, m.index);
            if (d < bestD) {
                bestD = d;
                best = m.index;
            }
        }
        if (best >= 0) march(k, c_.cities_[static_cast<size_t>(best)].cx, c_.cities_[static_cast<size_t>(best)].cy);
    }

    // What his buildings become (conquest_trees.cpp): one work begun a day at the most, and two under way in the realm, with
    // gold he can spare from the men. A town near a foe is made a stronghold, a quiet one a market, his seat the lords'
    // hall; a town that trains little gets the workshop he has fewest of; then the branches, and last the second steps. The
    // Knight builds what takes his fancy. Each has his idle men of the town for hands, so there must be some.
    static constexpr uint32_t kBuildDay = 8;  // (the first week's gold is the race's for the villages)
    int32_t saving_ = 0;                      // gold put by for a building today
    void builds() {
        const int32_t gold = c_.sides_[side_].gold;
        int32_t shops[kTrades] = {}, underWay = 0;
        for (const CityView& v : mine_)
            for (const C::Building& b : c_.cities_[static_cast<size_t>(v.index)].buildings) ++shops[static_cast<size_t>(b.trade)], underWay += b.working;
        if (underWay >= 2) return;
        struct Plan {
            int32_t city, house, branch, score, price;
            Trade to;
        };
        std::vector<Plan> plans;
        const int32_t seat = c_.seatOf(side_);
        const int32_t spare = gold - std::max(20, c_.upkeepOf(side_)), most = 5 * std::max(20, c_.income(side_));  // (he puts by for no more than five days' gold)
        const auto add = [&](int32_t city, int32_t house, Trade to, int32_t branch, int32_t score) {
            std::string why;
            const int32_t price = c_.buildPrice(city, house, to, branch);
            if (price <= most && (c_.canBuild(side_, city, house, to, branch, &why) || why == C::kDear)) plans.push_back({city, house, branch, score, price, to});
        };
        for (const CityView& v : mine_) {
            const C::CityState& cs = c_.cities_[static_cast<size_t>(v.index)];
            const Continent::City& town = c_.continent_.cities()[static_cast<size_t>(v.index)];
            if (threatened(v) || c_.armiesAt(side_, cs.cx, cs.cy) == 0) continue;
            bool busy = false;
            int32_t largest = -1;
            int64_t size = 0;
            for (const C::Building& b : cs.buildings) busy = busy || b.working;
            if (busy) continue;
            for (size_t h = 0; h < town.castle.houses.size(); ++h) {
                if (c_.buildingAt(v.index, static_cast<int32_t>(h))) continue;
                const C::Site3 at = c_.siteOf(v.index, static_cast<int32_t>(h));
                if (at.hx * at.hy > size) size = at.hx * at.hy, largest = static_cast<int32_t>(h);
            }
            for (const C::Building& b : cs.buildings) {
                const int32_t late = b.step == 1 ? 25 : 0;  // (a second step waits for the first ones)
                switch (b.trade) {
                    case Trade::Keep:
                        // (What a market brings back, by the day, against its price: a rich town's first.)
                        if (v.index == seat && town.walled && mine_.size() >= 4) add(v.index, -1, b.trade, kHall, 75 - late);
                        else if (v.frontier && (town.walled || v.index % 3 == 0)) add(v.index, -1, b.trade, kStronghold, (town.walled ? 65 : 52) - late);  // (a third of his border villages: six men who cost him nothing)
                        else add(v.index, -1, b.trade, kMarket, 50 + cs.income / 2 - late);
                        if (b.step == 1) add(v.index, -1, b.trade, b.branch, 30);
                        break;
                    case Trade::Barracks:
                        for (int32_t k : {kMuster, kVeterans}) add(v.index, b.house, b.trade, k, (v.frontier == (k == kMuster) ? 48 : 40) - late);
                        break;
                    default: {
                        // (Which way a workshop goes is the town's own: half of them the one, half the other.)
                        const int32_t k = b.branch ? b.branch : 1 + (v.index + b.house) % 2;
                        add(v.index, b.house, b.trade, k, 42 - late);
                    }
                }
            }
            if (largest >= 0)
                for (int32_t t = static_cast<int32_t>(Trade::Range); t < kTrades; ++t)
                    add(v.index, largest, static_cast<Trade>(t), 0, (town.walled ? 62 : 56) - 90 * shops[t] / static_cast<int32_t>(mine_.size()) - (t == static_cast<int32_t>(Trade::Workshop) ? 20 : 0));
        }
        if (plans.empty()) return;
        size_t best = 0;
        if (chance(t_.whim)) best = c_.aiRng_.nextBelow(static_cast<uint32_t>(plans.size()));
        else
            for (size_t k = 1; k < plans.size(); ++k)
                if (plans[k].score > plans[best].score) best = k;
        const Plan& p = plans[best];
        if (p.price <= spare) c_.build(side_, p.city, p.house, p.to, p.branch);
        else if (t_.thrifty && c_.day() >= kBuildDay) saving_ = p.price;  // (not yet: what he trains waits for it, where no foe is near)
    }

    // Gold: train by need, keep the upkeep inside the income, disband rather
    // than see armies desert, raise the walls where the enemy is near.
    void economy() {
        C::Side& side = c_.sides_[side_];
        const int32_t income = c_.income(side_);
        int32_t upkeep = c_.upkeepOf(side_);
        // Tomorrow's pay would all but empty the chest (and a city lost would
        // empty it): send the weakest home first.
        while (upkeep > 0 && side.gold + income - upkeep < std::max(25, income / 3)) {
            size_t bestStack = SIZE_MAX, bestArmy = 0;
            int32_t weakest = INT32_MAX;
            for (size_t k = 0; k < c_.stacks_.size(); ++k) {
                const C::Stack& s = c_.stacks_[k];
                if (!ours(s)) continue;
                for (size_t a = 0; a < s.armies.size(); ++a) {
                    if (s.armies[a].hero() || s.armies[a].ally) continue;  // allies cost nothing
                    // Green common troops go first: veterans and rare troops cannot be had again.
                    const int32_t w = (C::precious(s.armies[a]) ? 1000 : 0) + C::strength(s.armies[a]) * 100 - C::upkeep(s.armies[a].type);
                    if (w < weakest) {
                        weakest = w;
                        bestStack = k;
                        bestArmy = a;
                    }
                }
            }
            if (bestStack == SIZE_MAX) break;
            C::Stack& s = c_.stacks_[bestStack];
            upkeep -= C::upkeep(s.armies[bestArmy].type);
            s.armies.erase(s.armies.begin() + static_cast<long>(bestArmy));
        }
        // (A twelfth of the chest a day: the sack of a town, a fallen lord's treasury and a ruin's gold put more men in the field.)
        const int32_t allowed = income * t_.upkeepShare / 100 + side.gold / 12;
        // Siege engines, for the walled enemy towns of the later war (from day
        // 40): about one for every eight cities. They are slow and dear; more
        // cost the race for towns more than they win at the walls.
        int32_t engines = 0;
        for (const C::Stack& s : c_.stacks_)
            if (ours(s))
                for (const Army& a : s.armies) engines += a.type == UnitType::Catapult;
        for (const CityView& v : mine_) {
            const C::CityState& cs = c_.cities_[static_cast<size_t>(v.index)];
            engines += cs.producing >= 0 && cs.options[static_cast<size_t>(cs.producing)].type == UnitType::Catapult;
        }
        constexpr uint32_t kSiegeDay = 40;  // the later war: the walled towns are worked at from here (engines, and fire for their timber)
        bool wantEngines = t_.thrifty && engines * 8 < static_cast<int32_t>(mine_.size()) && c_.day() >= kSiegeDay;
        // The fire option (Conquest::wantsFire, the judgement a Skirmish's host buys by too). Gold already on fire: the
        // squads with it that the lord keeps. An enemy who keeps engines is one whose siege will bring them.
        int32_t fireGold = 0, fireBows = c_.keptFire(side_, UnitType::Archers), fireHorse = c_.keptFire(side_, UnitType::LightCavalry);
        fireGold = fireBows * C::firePrice(UnitType::Archers) + fireHorse * C::firePrice(UnitType::LightCavalry);
        bool foeEngines = false;
        for (uint8_t e = 0; e < c_.sides_.size(); ++e) foeEngines = foeEngines || (e != side_ && c_.sides_[e].alive && c_.kept(e, UnitType::Catapult) > 0);
        // Spent stores are made up where a squad with fire stands in a town of ours, when the chest runs to five times the price.
        for (const C::Stack& s : c_.stacks_) {
            if (!ours(s)) continue;
            for (const Army& a : s.armies)
                if (const int32_t cost = a.fire ? c_.refitPrice(s.id, a.id) : 0; cost > 0 && cost * 5 <= side.gold) c_.refit(s.id, a.id);
        }
        // What he keeps of each kind: the more of one, the less he wants another of it (a host all of one kind is beaten by
        // whatever beats that kind).
        int32_t kinds[kUnitTypes] = {}, all = 0;
        for (const C::Stack& s : c_.stacks_)
            if (ours(s))
                for (const Army& a : s.armies) ++kinds[static_cast<size_t>(a.type)], ++all;
        for (const CityView& v : mine_) {
            C::CityState& cs = c_.cities_[static_cast<size_t>(v.index)];
            const bool danger = threatened(v);
            const int32_t home = c_.armiesAt(side_, cs.cx, cs.cy);
            int32_t want = -1, bestScore = INT32_MIN;
            for (size_t o = 0; o < cs.options.size(); ++o) {
                const C::Option& op = cs.options[o];
                if (static_cast<int32_t>(o) != cs.producing && c_.atCap(side_, op.type)) continue;  // (the realm keeps its fill of them)
                // What an army is worth in the dice: against a strength-5
                // foe it lands s(10-5) hits for every 5(10-s) it takes. Now
                // that training is slow, the days count twice over: in the
                // race for the towns an army today beats a better one next
                // week. (A levy of rare troops, quick to muster and strong,
                // comes out on top.)
                const int32_t s = warlordsStrength(op.type), w = s * 100 / (10 - std::min(s, 9));
                const int32_t score = danger || !t_.thrifty ? 1000 - op.days * 100 + s  // the quickest
                                                            : w * 20 / (op.days * op.days) - op.cost  // the best fighting for the days
                                                                  - kMixed * kinds[static_cast<size_t>(op.type)] / (all + 3);
                if (score > bestScore) {
                    bestScore = score;
                    want = static_cast<int32_t>(o);
                }
            }
            // An Easy lord's fancy: whatever, as long as no enemy is at the gates.
            if (!danger && !cs.options.empty() && (cs.progress == 0 || cs.producing < 0) && chance(t_.whim)) {
                const int32_t fancy = static_cast<int32_t>(c_.aiRng_.nextBelow(static_cast<uint32_t>(cs.options.size())));
                if (!c_.atCap(side_, cs.options[static_cast<size_t>(fancy)].type)) want = fancy;
            }
            if (wantEngines && !danger && v.frontier) {
                for (size_t o = 0; o < cs.options.size(); ++o)
                    if (cs.options[o].type == UnitType::Catapult && !c_.atCap(side_, UnitType::Catapult)) {
                        want = static_cast<int32_t>(o);
                        wantEngines = cs.producing == want;  // one more a day at most
                    }
            }
            // A squad with fire, where the return is plain and the lord has none of the kind: bottles for the light horse
            // of a fortified place when a foe keeps engines (its sortie); fire arrows for the archers of a town with a
            // fortified place not ours within a march of it (timber to burn: its palisade, abatis, watchtowers; a lone
            // watchtower by a road is not worth the gold), from
            // the day the walled towns are worked at (kSiegeDay: the first weeks are the villages', and fire is no use there).
            // Raised on purpose, as the engines are; nowhere else, never a second of a kind, never with a foe at the gates.
            UnitType fireWant = UnitType::Count;
            if (!danger && (cs.progress == 0 || cs.producing < 0)) {
                const Continent::City& here = c_.continent_.cities()[static_cast<size_t>(v.index)];
                bool timber = false;
                for (size_t j = 0; j < c_.cities_.size() && !timber && c_.day() >= kSiegeDay; ++j) {
                    const Continent::City& there = c_.continent_.cities()[j];
                    timber = c_.cities_[j].owner != side_ && there.fortified() && cityDays10(v.index, static_cast<int32_t>(j)) <= t_.rangeDays10;
                }
                for (size_t o = 0; o < cs.options.size() && fireWant == UnitType::Count; ++o) {
                    const UnitType type = cs.options[o].type;
                    if (!fireOption(type)) continue;
                    const int32_t have = type == UnitType::Archers ? fireBows : fireHorse;  // (with those the towns before this one are to raise)
                    const bool sortie = C::wantsFire(type, here.fortified() && foeEngines ? FireUse::Sortie : FireUse::None, side.gold, fireGold, have);
                    const bool burn = C::wantsFire(type, timber ? FireUse::BurnWorks : FireUse::None, side.gold, fireGold, have);
                    if (!sortie && !burn) continue;
                    if (home >= 1 && upkeep + C::upkeep(type) > allowed) continue;  // (one more to keep than the realm can pay)
                    want = static_cast<int32_t>(o);
                    fireWant = type;
                }
            }
            // Can we afford to keep another? (A city with nobody home always trains.)
            if (want >= 0 && !danger && home >= 1) {
                const C::Option& op = cs.options[static_cast<size_t>(want)];
                if (upkeep + C::upkeep(op.type) > allowed || side.gold - saving_ < op.cost) want = -1;
            }
            if (want < 0) fireWant = UnitType::Count;
            if (want != cs.producing && (cs.progress == 0 || cs.producing < 0)) {
                cs.producing = want;  // only before it is paid for: nothing is wasted
                cs.progress = 0;
            }
            // (Decided while nothing is paid for: a squad in training is what it was paid as.)
            if (cs.progress == 0) {
                cs.fire = fireWant != UnitType::Count && want >= 0 && cs.producing == want;
                if (cs.fire) fireGold += C::firePrice(fireWant), ++(fireWant == UnitType::Archers ? fireBows : fireHorse);
            }
            if (want >= 0) upkeep += C::upkeep(cs.options[static_cast<size_t>(want)].type);
            if (want >= 0) ++kinds[static_cast<size_t>(cs.options[static_cast<size_t>(want)].type)], ++all;
            // LOC: a quiet rear city sends what it trains to the front.
            int32_t to = -1;
            if (t_.vector && !v.frontier && !danger && staging_ >= 0 && staging_ != v.index && home >= 1 && cityDays10(v.index, staging_) > 20) to = staging_;
            if (to != cs.vectorTo && !c_.vectorProduction(v.index, to)) c_.vectorProduction(v.index, -1);
        }
    }
};

// The council of the tenth day. No wall in Illyria falls to an equal (three men to one are wanted at a gate: docs/BALANCE.md),
// so a war between lords who will not give in has no end. The computer lords know when they are beaten: from day
// kCouncilFrom, at every kCouncilEvery-th dawn, the weakest of them (the fewest towns; of equals, the first) looks at the
// strongest lord in the war, and if that lord holds kYieldTimes his towns he bends the knee: his realm is that lord's, as if
// his seat had been taken (fallOfRealm), with no blow struck. A Warlord yields to whoever is strongest. A Knight yields only
// to a person: among themselves the Knights are too proud, so on Easy no computer lord is ever handed the war, and the
// player who gets ahead is. One lord at a council, never a person: nobody plays a person's hand for him.
void Conquest::council() {
    int32_t strongest = -1, weakest = -1;
    for (size_t s = 0; s < sides_.size(); ++s) {
        if (!sides_[s].alive) continue;
        const int32_t n = citiesOwned(static_cast<uint8_t>(s));
        if (strongest < 0 || n > citiesOwned(static_cast<uint8_t>(strongest))) strongest = static_cast<int32_t>(s);
        if (!sides_[s].human && (weakest < 0 || n < citiesOwned(static_cast<uint8_t>(weakest)))) weakest = static_cast<int32_t>(s);
    }
    if (weakest < 0 || weakest == strongest) return;
    const Temper& t = temperOf(sides_[static_cast<size_t>(weakest)].difficulty);
    if (!t.yieldToLords && !sides_[static_cast<size_t>(strongest)].human) return;
    if (citiesOwned(static_cast<uint8_t>(strongest)) < kYieldTimes * citiesOwned(static_cast<uint8_t>(weakest))) return;
    const uint8_t loser = static_cast<uint8_t>(weakest), victor = static_cast<uint8_t>(strongest);
    deed(loser, "Outmatched, our lord bends the knee to " + sides_[victor].name);
    deed(victor, sides_[loser].name + " bend the knee to us: their towns and garrisons are ours");
    // (The other lords are not told: it is out of their men's sight.)
    fallOfRealm(loser, victor);
    syncLand();
}

void Conquest::bannerAlarm(int32_t city) {
    const uint8_t side = cities_[static_cast<size_t>(city)].owner;
    if (side >= kNeutral || sides_[side].human || !sides_[side].alive || sides_[side].difficulty == Difficulty::Easy) return;
    ConquestAi(*this, side).respond(city);
}

void Conquest::runAi(uint8_t side) {
    if (!setup_.landless || citiesOwned(side) > 0) questAi(side);   // (a landless lord wants a town first) heroes go exploring when it is safe (conquest_quests.cpp)
    runSeaAi(side);  // boats first: targets across the water (conquest_sea.cpp)
    ConquestAi(*this, side).run();  // then the war on land
}

}  // namespace illyria::sim
