// Wild Illyria (docs/WILD_ILLYRIA.md): what lives, and what lies, between the towns. The camps a landless war's lords begin
// in; the places to find (a bear's cave, a broken boat, a crumbling mill, a hoard, a soldier's cache, a well of life) with
// what keeps them; and what is met on the march in open country, seldom by day and often by night. The creatures are
// stacks of no side (Stack::wild) and men of the world like any others: they are fought in the one battle there is.
// Deterministic: integers, the conquest's own Rng, places and stacks in the order they were made.
#include <algorithm>
#include <climits>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"
#include "illyria/sim/noise.h"

namespace illyria::sim {

namespace {

using T = UnitType;

constexpr int64_t kKnownMm = 120000;    // a side knows of a place its men have come this near
constexpr int64_t kStirMm = 60000;      // keepers stir at the living this near their place ...
constexpr int64_t kKeeperHuntMm = 90000;  // ... and, stirred, go for them this far from it
constexpr int64_t kRoamMm = 170000;     // a roamer hunts this far from where it came from
constexpr int64_t kLairMm = 10000;      // with nobody to hunt, they stand about it
constexpr int64_t kStandMm = 13000;     // men this near a place are standing on it
constexpr int64_t kOpenMm = 150000;     // open country: this far from every town's middle and its walls
constexpr int32_t kRollTicks = 10 * kTicksPerSecond;  // chance encounters are rolled so often

int64_t sq(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }
Fixed fixedMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }

// Whether the ground about a spot (metres), `steps` paces of `pace` metres each way, never rises more than `rise` metres in one.
bool gentle(const Continent& land, int32_t x, int32_t y, int32_t steps, int32_t pace, int32_t rise) {
    const auto at = [&](int32_t i, int32_t j) { return land.heightAt(Fixed::fromInt(x + i * pace), Fixed::fromInt(y + j * pace)); };
    const Fixed most = Fixed::fromInt(rise);
    for (int32_t j = -steps; j <= steps; ++j)
        for (int32_t i = -steps; i <= steps; ++i) {
            const Fixed h = at(i, j);
            if (i < steps && ((at(i + 1, j) - h) > most || (h - at(i + 1, j)) > most)) return false;
            if (j < steps && ((at(i, j + 1) - h) > most || (h - at(i, j + 1)) > most)) return false;
        }
    return true;
}

// What a man of this kind weighs in a skirmish, in tenths of a plain footman.
int32_t weightOf(UnitType t) {
    switch (t) {
        case T::Wight: return 22;
        case T::Bear: return 60;
        case T::Ghost: return 13;
        case T::Undead: return 10;
        case T::Hero: return 40;
        case T::Archers: return 10;
        case T::Journeyman:
        case T::Catapult: return 5;
        default: {
            const int32_t s = warlordsStrength(t);
            return s <= 3 ? 10 : s == 4 ? 13 : s == 5 ? 18 : s == 6 ? 40 : 60;
        }
    }
}

}  // namespace

const char* Conquest::placeName(Place::Kind k) {
    switch (k) {
        case Place::Kind::BearCave: return "bear's cave";
        case Place::Kind::Wreck: return "broken boat";
        case Place::Kind::Mill: return "crumbling mill";
        case Place::Kind::Hoard: return "buried hoard";
        case Place::Kind::Cache: return "soldier's cache";
        case Place::Kind::Well: return "well of life";
        case Place::Kind::Ruin: return "ruin";
    }
    return "";
}

// ---------------------------------------------------------------- the ruins

namespace {
// The eight ways, in thousandths.
constexpr int32_t kWay[8][2] = {{1000, 0}, {707, 707}, {0, 1000}, {-707, 707}, {-1000, 0}, {-707, -707}, {0, -1000}, {707, -707}};
// What is in a ruin, by its guardian (SiteState::guardian, the weakest first): the bands in the order they come out, the
// last of them its master.
struct RuinBand {
    std::pair<UnitType, int32_t> men[2];  // (a second kind of none: one kind only)
};
struct RuinGuard {
    const char* name;
    int32_t waves;
    RuinBand bands[3];
};
constexpr std::pair<UnitType, int32_t> kNoMen{T::Undead, 0};
constexpr RuinGuard kRuinGuards[] = {
    {"the bones of its old garrison", 1, {{{{T::Undead, 12}, kNoMen}}}},
    {"a band of brigands", 1, {{{{T::LightInfantry, 10}, {T::Berserker, 3}}}}},  // (no bows: one bowman up among the stones held a whole band off)
    {"two giants", 2, {{{{T::Undead, 14}, kNoMen}}, {{{T::Giants, 2}, kNoMen}}}},
    {"the restless dead", 2, {{{{T::Undead, 14}, kNoMen}}, {{{T::Wight, 8}, {T::Ghost, 8}}}}},
    {"great spiders", 2, {{{{T::Spiders, 5}, kNoMen}}, {{{T::Spiders, 8}, kNoMen}}}},
    {"minotaurs", 3, {{{{T::Undead, 16}, kNoMen}}, {{{T::Wight, 6}, {T::Ghost, 8}}}, {{{T::Minotaurs, 5}, kNoMen}}}},
    {"demons", 3, {{{{T::Undead, 18}, kNoMen}}, {{{T::Wight, 10}, kNoMen}}, {{{T::Demons, 2}, {T::Ghost, 8}}}}},
    {"the devils of the deep vault", 3, {{{{T::Wight, 8}, {T::Undead, 14}}}, {{{T::Minotaurs, 4}, {T::Ghost, 8}}}, {{{T::Devils, 4}, {T::Demons, 1}}}}},
};
constexpr int32_t kRuinGuardCount = static_cast<int32_t>(std::size(kRuinGuards));
const RuinGuard& guardOf(int32_t g) { return kRuinGuards[std::clamp(g, 0, kRuinGuardCount - 1)]; }
constexpr int64_t kRuinStirMm = 45000;   // an army halted this near a ruin has what is in it come out
constexpr int32_t kCourt = 15;          // they gather so far before its middle, clear of its stair (metres)
constexpr int32_t kStirTicks = 6 * kTicksPerSecond;  // the warning, from the first sound in there to their coming out
constexpr int64_t kRuinClearMm = 24000;  // nobody comes out nearer than this to a living man, where there is any such place
constexpr int64_t kRuinClaimMm = 30000;  // a hero this near, and nobody left to stop him, has it
}  // namespace

int32_t Conquest::ruinWaves(int32_t guardian) { return guardOf(guardian).waves; }
const char* Conquest::ruinGuard(int32_t guardian) { return guardOf(guardian).name; }

const Conquest::Place* Conquest::ruinAt(int32_t site) const {
    for (const Place& p : places_)
        if (p.kind == Place::Kind::Ruin && p.site == site) return &p;
    return nullptr;
}

bool Conquest::ruinWorth(const std::vector<Army>& armies, const Place& p) const {
    int32_t own = 0, foe = 0;
    for (const Army& a : armies) own += a.soldiers * weightOf(a.type);
    if (const Stack* s = p.stack ? findStack(p.stack) : nullptr)
        for (const Army& a : s->armies) foe += a.soldiers * weightOf(a.type);
    const RuinGuard& g = guardOf(sites_[static_cast<size_t>(p.site)].guardian);
    for (int32_t w = p.wave; w < g.waves; ++w)
        for (const auto& [type, n] : g.bands[w].men) foe += n * weightOf(type);
    return own * 2 >= foe * 3;
}

void Conquest::ruinStep(Place& p) {
    SiteState& site = sites_[static_cast<size_t>(p.site)];
    const Continent::Site& at = continent_.sites()[static_cast<size_t>(p.site)];
    const RuinGuard& guard = guardOf(site.guardian);
    const int64_t sx = mmOf(at.pos.x), sy = mmOf(at.pos.y);
    bool hero[8] = {};
    const Stack* halted = nullptr;  // the first army that has halted here with most of its men come up
    int32_t in[8] = {};
    uint8_t by = 0;  // the sides with an army about it, for the news
    for (const Stack& s : stacks_) {
        if (s.owner >= kNeutral || s.boat || s.armies.empty()) continue;
        if (sq(int64_t{s.px} - sx, int64_t{s.py} - sy) > kKnownMm * kKnownMm) continue;
        by |= static_cast<uint8_t>(1u << s.owner);
        const bool resting = s.path.empty() && cityAt(s.cx, s.cy) < 0;  // (whoever only marches by is let go by)
        int32_t men = 0, up = 0;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) {
                if (!m.alive() || !m.unit) continue;
                const int64_t d = sq(int64_t{m.ax} - sx, int64_t{m.ay} - sy);
                ++men, up += d < kRuinStirMm * kRuinStirMm;
                if (d < kRuinClaimMm * kRuinClaimMm) ++in[s.owner], hero[s.owner] = hero[s.owner] || a.hero();
            }
        if (!halted && resting && up > 0 && up * 3 >= men * 2) halted = &s;
    }
    const auto tell = [&](uint8_t sides, const std::string& text) {
        for (uint8_t s = 0; s < 8; ++s)
            if (sides >> s & 1) deed(s, text);
    };
    if (const uint8_t fresh = static_cast<uint8_t>(by & ~p.found)) {
        p.found |= fresh;
        tell(fresh, "Our men are in sight of " + at.name + (p.stack || p.wave < guard.waves ? ". Something is in there" : ". It lies open"));
    }
    // Those of them who have broken and run clear of the place do not come back to it: they are gone from the war.
    if (Stack* out = p.stack ? stackById(p.stack) : nullptr) {
        bool stand = false;
        for (const Army& a : out->armies)
            for (const Man& m : a.men)
                if (const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr)
                    stand = stand || !u->routed || sq(int64_t{m.ax} - p.x, int64_t{m.ay} - p.y) < kRuinStirMm * kRuinStirMm;
                else stand = stand || (m.alive() && !m.unit);
        if (!stand) {
            for (Army& a : out->armies) release(a);
            out->armies.clear();
            p.stack = 0;
            p.dry = tick_ + static_cast<uint32_t>(kLullTicks);
            tell(by, p.wave < guard.waves ? "They have run, but " + at.name + " is not empty yet: stand ready" : at.name + " is cleared. A hero who stands there has what it holds");
        }
    }
    if (p.stack && !findStack(p.stack)) {
        p.stack = 0;
        p.dry = tick_ + static_cast<uint32_t>(kLullTicks);
        tell(by, p.wave < guard.waves ? "They are down, but " + at.name + " is not empty yet: stand ready" : at.name + " is cleared. A hero who stands there has what it holds");
    }
    if (!p.stack && p.wave < guard.waves) {
        if (!halted || tick_ < p.dry) {
            p.hold = 0;
            return;
        }
        // First they are heard: time to draw up and face them.
        const bool master = p.wave + 1 == guard.waves;
        if (p.hold == 0)
            tell(by, master ? "Something greater stirs in " + at.name + ": " + guard.name + ". Stand ready" : "Something stirs in " + at.name + ". Its guard is coming out: stand ready");
        p.hold += kThinkTicks;
        if (p.hold <= kStirTicks) return;
        p.hold = 0;
        // They come out before the stones where nobody stands: of the eight ways the nearest to the army that has room and
        // is clear of every man, so that they are seen to come; with men on every side, the way they are furthest from.
        std::vector<std::pair<int64_t, int64_t>> about;
        for (const Stack& s : stacks_) {
            if (s.owner >= kNeutral || s.boat || sq(int64_t{s.px} - sx, int64_t{s.py} - sy) > kKnownMm * kKnownMm) continue;
            for (const Army& a : s.armies)
                for (const Man& m : a.men)
                    if (m.alive() && m.unit) about.push_back({m.ax, m.ay});
        }
        int64_t nearest = INT64_MAX, clearest = -1;
        const Vec3 origin = region_->origin();
        for (const auto& way : kWay) {
            const int32_t x = static_cast<int32_t>(sx) + way[0] * kCourt, y = static_cast<int32_t>(sy) + way[1] * kCourt;
            int32_t room = 0;
            for (int32_t dy = -4; dy <= 4; dy += 4)
                for (int32_t dx = -4; dx <= 4; dx += 4) room += world_->standable({fixedMm(x + dx * 1000) - origin.x, fixedMm(y + dy * 1000) - origin.y, Fixed::zero()});
            if (room < 6) continue;
            int64_t clear = kRuinClearMm * kRuinClearMm;
            for (const auto& [mx, my] : about) clear = std::min(clear, sq(mx - x, my - y));
            const int64_t d = sq(int64_t{halted->px} - x, int64_t{halted->py} - y);
            if (clear > clearest || (clear == clearest && d < nearest)) clearest = clear, nearest = d, p.x = x, p.y = y;
        }
        std::vector<std::pair<UnitType, int32_t>> band;
        for (const auto& m : guard.bands[p.wave].men)
            if (m.second > 0) band.push_back(m);
        ++p.wave;
        const bool last = p.wave == guard.waves;
        p.stack = spawnWild(Stack::Wild::Keeper, p.x, p.y, band, last ? "The master of " + at.name : "The guard of " + at.name);
        tell(by, last ? "Out of " + at.name + ": " + guard.name + "!" : "Out of " + at.name + " comes its guard!");
        return;
    }
    int32_t holder = -1, sides = 0;
    for (int32_t s = 0; s < 8; ++s)
        if (in[s] > 0) holder = s, ++sides;
    if (sides != 1 || p.stack || !hero[holder]) {
        p.hold = 0;
        return;
    }
    if (p.holder != holder) p.hold = 0;
    p.holder = static_cast<uint8_t>(holder);
    p.hold += kThinkTicks;
    if (p.hold < kHoldTicks) return;
    // The strongest hero of his standing there goes in and takes what there is.
    Stack* best = nullptr;
    int32_t most = -1;
    for (Stack& s : stacks_) {
        if (s.owner != holder || s.boat) continue;
        for (const Army& a : s.armies)
            if (a.hero() && a.soldiers > 0 && strength(a) > most)
                for (const Man& m : a.men)
                    if (m.alive() && m.unit && sq(int64_t{m.ax} - sx, int64_t{m.ay} - sy) < kRuinClaimMm * kRuinClaimMm) best = &s, most = strength(a);
    }
    if (!best) return;
    p.taken = site.searched = true;
    ruinTreasure(*best, p);
}

namespace {
// What of a place a man cannot walk through (tools/models/props), as rounds of stone and timber: where in the model, how wide, how
// high, in centimetres. The gold is always to be come at.
struct Round {
    int16_t x, y, r, h;
};
constexpr Round kMill[] = {{-400, -300, 45, 500}, {-300, -300, 45, 500}, {-200, -300, 45, 500}, {-100, -300, 45, 500}, {0, -300, 45, 500}, {100, -300, 45, 500}, {200, -300, 45, 500}, {300, -300, 45, 450}, {400, -300, 45, 400},
                           {-400, 300, 45, 500}, {-300, 300, 45, 500}, {-200, 300, 45, 500}, {20, 300, 45, 500}, {110, 300, 45, 500}, {200, 300, 45, 500}, {300, 300, 45, 400}, {400, 300, 45, 300},
                           {-400, -200, 45, 600}, {-400, -100, 45, 700}, {-400, 0, 45, 800}, {-400, 100, 45, 700}, {-400, 200, 45, 600}, {400, -210, 45, 300}, {400, 215, 45, 250}, {150, -430, 70, 400}, {250, -430, 70, 400}};
constexpr Round kCave[] = {{-330, 40, 140, 300}, {330, 40, 140, 300}, {-250, 230, 140, 300}, {250, 230, 140, 300}, {-100, 350, 140, 300}, {100, 350, 140, 300}, {-270, -160, 110, 250}, {270, -160, 110, 250}, {-190, -300, 75, 200}, {195, -290, 75, 200}};
constexpr Round kWreck[] = {{-390, 0, 90, 120}, {-250, 60, 80, 120}, {150, 0, 90, 150}, {280, 0, 100, 170}, {400, 0, 70, 170}};
constexpr Round kWell[] = {{0, 0, 120, 100}};
constexpr Round kCache[] = {{-60, 75, 60, 90}, {50, 80, 60, 90}};
std::pair<const Round*, size_t> roundsOf(Conquest::Place::Kind k) {
    using K = Conquest::Place::Kind;
    switch (k) {
        case K::Mill: return {kMill, std::size(kMill)};
        case K::BearCave: return {kCave, std::size(kCave)};
        case K::Wreck: return {kWreck, std::size(kWreck)};
        case K::Well: return {kWell, std::size(kWell)};
        case K::Cache: return {kCache, std::size(kCache)};
        case K::Hoard: break;
        case K::Ruin: break;  // (the site's own stones: Region::fromContinent)
    }
    return {nullptr, 0};
}
// How far about it a place wants the ground bare, in metres.
int32_t roomOf(Conquest::Place::Kind k) {
    using K = Conquest::Place::Kind;
    return k == K::Mill ? 7 : k == K::BearCave ? 6 : k == K::Wreck ? 6 : 4;
}
}  // namespace

int32_t Conquest::placeTurn(const Place& p) const {
    if (p.kind == Place::Kind::Ruin) return 0;
    if (p.kind == Place::Kind::Hoard || p.kind == Place::Kind::Cache || p.kind == Place::Kind::Well) return static_cast<int32_t>((static_cast<uint32_t>(p.x / 1000 * 31 + p.y / 1000 * 17)) % 8);
    // The model's south (-y) goes to the river, the foot of the slope, the water.
    int32_t best = 0;
    Fixed least = Fixed::fromInt(1000000);
    for (int32_t k = 0; k < 8; ++k) {
        const Fixed x = Fixed::fromRatio(int64_t{p.x} + kWay[k][0] * 9, 1000), y = Fixed::fromRatio(int64_t{p.y} + kWay[k][1] * 9, 1000);
        const Continent::Sample s = continent_.sample(x, y);
        const Fixed v = p.kind == Place::Kind::Mill ? s.riverDist : s.height;
        if (v < least) least = v, best = k;
    }
    return (best + 2) % 8;
}

std::vector<Obstacle> Conquest::placeStones() const {
    std::vector<Obstacle> out;
    const Vec3 origin = region_->origin();
    for (const Place& p : places_) {
        const auto [rounds, n] = roundsOf(p.kind);
        const int32_t* way = kWay[placeTurn(p)];
        for (size_t i = 0; i < n; ++i) {
            const Round& r = rounds[i];
            Obstacle o;
            o.kind = Obstacle::Kind::Pillar;
            o.variant = Obstacle::kSiteStone;
            o.pos.x = Fixed::fromRatio(p.x, 1000) + Fixed::fromRatio(int64_t{r.x} * way[0] - int64_t{r.y} * way[1], 100000) - origin.x;
            o.pos.y = Fixed::fromRatio(p.y, 1000) + Fixed::fromRatio(int64_t{r.x} * way[1] + int64_t{r.y} * way[0], 100000) - origin.y;
            o.pos.z = region_->terrain().heightAt(o.pos.x, o.pos.y);
            o.radius = o.halfX = o.halfY = Fixed::fromRatio(r.r, 100);
            o.height = Fixed::fromRatio(r.h, 100);
            out.push_back(o);
        }
    }
    return out;
}

std::string Conquest::near(int32_t xMm, int32_t yMm) const {
    const Continent::City* best = nullptr;
    int64_t far = INT64_MAX;
    for (const Continent::City& c : continent_.cities())
        if (const int64_t d = sq(xMm - mmOf(c.pos.x), yMm - mmOf(c.pos.y)); d < far) far = d, best = &c;
    return best ? best->name : "";
}

// ---------------------------------------------------------------- the landless start

// Each lord camps on level open ground a short march from an open village no other lord is by, clear of every town, as near
// his own old country as he can be and still have the breadth of a country (kApart cells) between him and the next lord: the
// first fights are with a village's few men and with what walks the wild, not with a rival at the same gate.
void Conquest::initWarbands() {
    constexpr int32_t kApart = 20;
    const auto at = [&](int32_t cx, int32_t cy) { return static_cast<size_t>(cy) * nx_ + cx; };
    // For every cell the village nearest by march, and how far.
    std::vector<uint16_t> far(static_cast<size_t>(nx_) * ny_, UINT16_MAX);
    std::vector<int16_t> whose(far.size(), -1);
    for (size_t i = 0; i < cities_.size(); ++i) {
        if (continent_.cities()[i].walled) continue;
        const std::vector<uint16_t>& to = marchField(static_cast<int32_t>(i));
        for (size_t k = 0; k < far.size(); ++k)
            if (to[k] < far[k]) far[k] = to[k], whose[k] = static_cast<int16_t>(i);
    }
    std::vector<uint8_t> given(cities_.size(), 0);
    for (uint8_t side = 0; side < sides_.size(); ++side) {
        const int32_t home = homeOf(side);
        if (home < 0) continue;
        const std::vector<uint16_t>& toHome = marchField(home);
        int32_t bx = cities_[static_cast<size_t>(home)].cx, by = cities_[static_cast<size_t>(home)].cy;
        int64_t best = INT64_MIN;
        for (int32_t cy = 2; cy < ny_ - 2; ++cy)
            for (int32_t cx = 2; cx < nx_ - 2; ++cx) {
                const size_t k = at(cx, cy);
                if ((terrain_[k] != Lay::Plain && terrain_[k] != Lay::Road && terrain_[k] != Lay::Hill) || toHome[k] == UINT16_MAX) continue;
                if (whose[k] < 0 || far[k] < 150 || far[k] > 1300) continue;
                int32_t camp = kApart;
                for (const Stack& s : stacks_)
                    if (s.owner < kNeutral) camp = std::min(camp, std::max(std::abs(s.cx - cx), std::abs(s.cy - cy)));
                const int64_t score = int64_t{camp} * 400 - (camp < 10 ? 100000 : 0) - (given[static_cast<size_t>(whose[k])] ? 50000 : 0) - far[k] - toHome[k] / 2;  // (never in sight of each other, nor with one village between two, if the land allows)
                if (score <= best) continue;
                // Out of sight and bowshot of every wall (six cells) and of every green (four), and no hillside.
                bool clear = true;
                for (size_t i = 0; i < cities_.size() && clear; ++i) {
                    const int32_t dx = cities_[i].cx - cx, dy = cities_[i].cy - cy, off = continent_.cities()[i].walled ? 6 : 4;
                    clear = dx * dx + dy * dy >= off * off;
                }
                if (clear && gentle(continent_, centre(cx), centre(cy), 4, 10, 8)) best = score, bx = cx, by = cy;
            }
        if (whose[at(bx, by)] >= 0) given[static_cast<size_t>(whose[at(bx, by)])] = 1;
        startWarband(side, factionOf(side), bx, by, continent_.cities()[static_cast<size_t>(home)].name);
        if (const int32_t v = whose[at(bx, by)]; v >= 0) {
            const int32_t dx = cities_[static_cast<size_t>(v)].cx - bx, dy = cities_[static_cast<size_t>(v)].cy - by;
            const char* ns = 2 * std::abs(dy) > std::abs(dx) ? (dy > 0 ? "north" : "south") : "";
            const char* ew = 2 * std::abs(dx) > std::abs(dy) ? (dx > 0 ? "east" : "west") : "";
            deed(side, "We have a lord, a band and no walls. The village of " + continent_.cities()[static_cast<size_t>(v)].name + " lies " + ns + ew + " of us: take it for a first home");
        }
    }
}

// ---------------------------------------------------------------- the places

void Conquest::initWild() {
    ensureWorld();  // (the ground as men stand on it: a place wants a bare spot among the trees)
    const Vec3 origin = region_->origin();
    const uint64_t sn = noise::nextSeed(seed_ ^ 0x3177D);
    struct Want {
        Place::Kind kind;
        int32_t n;
    };
    // (The fussiest about their ground choose first.)
    static constexpr Want kWant[] = {{Place::Kind::Wreck, 8}, {Place::Kind::Mill, 5}, {Place::Kind::BearCave, 8}, {Place::Kind::Well, 6}, {Place::Kind::Cache, 7}, {Place::Kind::Hoard, 8}};
    const auto lay = [&](int32_t x, int32_t y) { return terrain_[static_cast<size_t>(y) * nx_ + x]; };
    const auto apart = [](int32_t ax, int32_t ay, int32_t bx, int32_t by) { return std::max(std::abs(ax - bx), std::abs(ay - by)); };
    const std::vector<uint16_t>& reach = marchField(0);
    const auto bare = [&](int64_t xMm, int64_t yMm, int32_t room, bool bank) {
        const Vec3 p{fixedMm(xMm) - origin.x, fixedMm(yMm) - origin.y, Fixed::zero()};
        for (int32_t dx = -room; dx <= room; dx += 2)
            for (int32_t dy = -room; dy <= room; dy += 2)
                if (!world_->standable({p.x + Fixed::fromInt(dx), p.y + Fixed::fromInt(dy), Fixed::zero()}) && !(bank && isWaterAt(xMm + dx * 1000, yMm + dy * 1000))) return false;
        return true;
    };
    std::vector<std::vector<std::pair<UnitType, int32_t>>> keepers;
    for (const Want& want : kWant) {
        const int64_t k = static_cast<int64_t>(want.kind);
        std::vector<std::pair<int64_t, int32_t>> cells;
        for (int32_t cy = 2; cy < ny_ - 2; ++cy)
            for (int32_t cx = 2; cx < nx_ - 2; ++cx) {
                const Lay here = lay(cx, cy);
                const size_t cell = static_cast<size_t>(cy) * nx_ + cx;
                if (here == Lay::Water || here == Lay::City || here == Lay::Mountain || reach[cell] == UINT16_MAX) continue;
                bool sea = false, road = false;
                for (int32_t dy = -1; dy <= 1; ++dy)
                    for (int32_t dx = -1; dx <= 1; ++dx) {
                        sea = sea || ((dx == 0) != (dy == 0) && navigable(cx + dx, cy + dy));
                        road = road || roadCell_[static_cast<size_t>(cy + dy) * nx_ + cx + dx];
                    }
                bool ok = false;
                switch (want.kind) {
                    case Place::Kind::Wreck: ok = sea; break;
                    case Place::Kind::Mill: ok = !sea && (riverEast_[cell] || riverNorth_[cell]); break;
                    case Place::Kind::BearCave: ok = here == Lay::Hill || here == Lay::Forest; break;
                    case Place::Kind::Cache: ok = road && here != Lay::Road && here != Lay::Marsh; break;
                    case Place::Kind::Well: ok = !road && (here == Lay::Plain || here == Lay::Forest); break;
                    case Place::Kind::Hoard: ok = !road && here != Lay::Road && here != Lay::Marsh; break;
                    case Place::Kind::Ruin: break;
                }
                if (!ok) continue;
                for (const CityState& c : cities_) ok = ok && apart(c.cx, c.cy, cx, cy) >= 3;
                for (const SiteState& s : sites_) ok = ok && apart(s.cx, s.cy, cx, cy) >= 3;
                for (const Stack& s : stacks_) ok = ok && (s.owner == kNeutral || apart(s.cx, s.cy, cx, cy) >= 4);
                if (ok) cells.push_back({noise::lattice(sn, cell, k).raw, static_cast<int32_t>(cell)});
            }
        std::sort(cells.begin(), cells.end());
        int32_t left = want.n;
        for (const auto& [roll, cell] : cells) {
            if (left == 0) break;
            const int32_t cx = cell % nx_, cy = cell / nx_;
            const int64_t mx = int64_t{centre(cx)} * 1000, my = int64_t{centre(cy)} * 1000;
            if (std::any_of(places_.begin(), places_.end(), [&](const Place& p) { return sq(p.x - mx, p.y - my) < int64_t{200000} * 200000; })) continue;
            // The very spot: the first of the cell's that will do. A wreck lies at the water's edge, a mill on the bank.
            int64_t px = 0, py = 0;
            bool found = false;
            for (int32_t t = 0; t < 40 && !found; ++t) {
                int64_t x = mx + ((noise::lattice(sn, cell, 100 + t) * 40000).floorToInt() - 20000);
                int64_t y = my + ((noise::lattice(sn, cell, 200 + t) * 40000).floorToInt() - 20000);
                if (want.kind == Place::Kind::Wreck) {
                    // (Out toward the sea from the cell's middle until the next step is wet.)
                    int32_t wx = 0, wy = 0;
                    for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}})
                        if (navigable(cx + dx, cy + dy)) wx = dx, wy = dy;
                    const int64_t side = ((noise::lattice(sn, cell, 100 + t) * 30000).floorToInt() - 15000);
                    x = mx + wy * side, y = my + wx * side;
                    const auto dry = [&](int64_t ax, int64_t ay) { return world_->standable({fixedMm(ax) - origin.x, fixedMm(ay) - origin.y, Fixed::zero()}) &&
                                                                         !isWaterAt(ax, ay); };
                    if (!dry(x, y)) continue;
                    int32_t step = 0;
                    while (step < 30 && dry(x + wx * 2000, y + wy * 2000)) x += wx * 2000, y += wy * 2000, ++step;
                    if (step == 30) continue;
                    x -= wx * 4000, y -= wy * 4000;
                    if (!dry(x, y)) continue;
                } else {
                    if (!bare(x, y, roomOf(want.kind), want.kind == Place::Kind::Mill) || isWaterAt(x, y) || !gentle(continent_, static_cast<int32_t>(x / 1000), static_cast<int32_t>(y / 1000), 1, 6, 2)) continue;
                    if (want.kind == Place::Kind::Mill) {
                        const Continent::Sample s = continent_.sample(fixedMm(x), fixedMm(y));
                        const Fixed bank = s.riverDist - s.riverHalfWidth;
                        if (bank < Fixed::fromInt(4) || bank > Fixed::fromInt(9)) continue;
                    }
                }
                px = x, py = y, found = true;
            }
            if (!found) continue;
            Place p;
            p.kind = want.kind;
            p.x = static_cast<int32_t>(px);
            p.y = static_cast<int32_t>(py);
            // How deep in the wild: the cells to the nearest town (three at the least).
            int32_t deep = INT32_MAX;
            for (const CityState& c : cities_) deep = std::min(deep, apart(c.cx, c.cy, cx, cy));
            const auto roll2 = [&](int64_t n, int32_t of) { return static_cast<int32_t>((noise::lattice(sn, cell, 300 + n) * of).floorToInt()); };
            std::vector<std::pair<UnitType, int32_t>> keep;
            switch (p.kind) {
                case Place::Kind::BearCave:
                    p.gold = 90 + roll2(0, 7) * 10;
                    keep = {{T::Bear, deep >= 5 ? 2 : 1}};
                    break;
                case Place::Kind::Wreck:
                    p.gold = 130 + roll2(0, 9) * 10;
                    keep = {{T::Wight, 4 + roll2(1, 4)}};
                    break;
                case Place::Kind::Mill: keep = {{T::Ghost, 4 + roll2(1, 3)}, {T::Wight, 3}}; break;
                case Place::Kind::Hoard:
                    p.gold = 40 + roll2(0, 5) * 10;
                    if (roll2(1, 2)) keep = {{T::Undead, 5 + roll2(2, 4)}};
                    break;
                case Place::Kind::Cache:
                    p.gold = 30 + roll2(0, 4) * 10;
                    if (roll2(1, 2)) keep = {{T::Undead, 4 + roll2(2, 4)}};
                    break;
                case Place::Kind::Well:
                case Place::Kind::Ruin: break;
            }
            keepers.push_back(std::move(keep));
            places_.push_back(p);
            --left;
        }
    }
    // The ruins, the land's own: what is in them the worse, the further they lie from every capital. Nobody is about them
    // until an army halts there (ruinStep); then they come out at it (and until then the place is the court before its stair).
    std::vector<std::pair<int64_t, int32_t>> far;
    for (size_t i = 0; i < sites_.size(); ++i) {
        if (sites_[i].kind != Continent::Site::Kind::Ruin) continue;
        const Vec3 at = continent_.sites()[i].pos;
        int64_t near = INT64_MAX;
        for (const Continent::City& c : continent_.cities())
            if (c.capital) near = std::min(near, sq(mmOf(c.pos.x - at.x), mmOf(c.pos.y - at.y)));
        far.push_back({near, static_cast<int32_t>(i)});
    }
    std::sort(far.begin(), far.end());
    for (size_t r = 0; r < far.size(); ++r) {
        const int32_t i = far[r].second;
        const int32_t stray = static_cast<int32_t>((noise::lattice(sn, i, 400) * 3).floorToInt()) - 1;
        sites_[static_cast<size_t>(i)].guardian = std::clamp(static_cast<int32_t>(r * static_cast<size_t>(kRuinGuardCount) / far.size()) + stray, 0, kRuinGuardCount - 1);
        const Vec3 at = continent_.sites()[static_cast<size_t>(i)].pos;
        const int32_t* way = kWay[(Continent::Site::turns(static_cast<size_t>(i)) * 2 + 6) % 8];  // (the stair faces -y, turned)
        Place p;
        p.kind = Place::Kind::Ruin;
        p.site = i;
        p.x = static_cast<int32_t>(mmOf(at.x)) + way[0] * kCourt;
        p.y = static_cast<int32_t>(mmOf(at.y)) + way[1] * kCourt;
        keepers.push_back({});
        places_.push_back(p);
    }
    // The ground again, with what now stands on it, and their keepers about them.
    world_.reset();
    ensureWorld();
    for (size_t i = 0; i < places_.size(); ++i)
        if (!keepers[i].empty()) places_[i].stack = spawnWild(Stack::Wild::Keeper, places_[i].x, places_[i].y, keepers[i], std::string("Keepers of the ") + placeName(places_[i].kind));
}

bool Conquest::isWaterAt(int64_t xMm, int64_t yMm) const {
    const Fixed x = fixedMm(xMm), y = fixedMm(yMm);
    Fixed surface;
    return continent_.waterSurfaceOf(continent_.sample(x, y), surface);
}

uint32_t Conquest::spawnWild(Stack::Wild how, int32_t x, int32_t y, const std::vector<std::pair<UnitType, int32_t>>& what, const std::string& name) {
    Stack& s = newStack(kNeutral, std::clamp(x / 1000 / kCell, 0, nx_ - 1), std::clamp(y / 1000 / kCell, 0, ny_ - 1));
    s.wild = how;
    s.px = s.wx = x;
    s.py = s.wy = y;
    // Standing about it in a ring, three paces and more from the middle.
    static constexpr int32_t kRing[12][2] = {{1000, 0}, {500, 866}, {-500, 866}, {-1000, 0}, {-500, -866}, {500, -866}, {866, 500}, {0, 1000}, {-866, 500}, {-866, -500}, {0, -1000}, {866, -500}};
    const Vec3 origin = region_->origin();
    int32_t k = 0;
    for (const auto& [type, n] : what) {
        Army a = makeArmy(type, name);
        a.men.resize(static_cast<size_t>(std::max(0, n)));
        for (Man& m : a.men)
            if (m.id == 0) m.id = nextId_++;
        a.soldiers = a.fullStrength = n;
        for (Man& m : a.men) {
            // (The first place in the ring, or the next ring out, that will take him.)
            for (int32_t tries = 0; tries < 48; ++tries, ++k) {
                const int32_t r = 4 + k / 12 * 3;
                const int32_t ax = x + kRing[k % 12][0] * r, ay = y + kRing[k % 12][1] * r;
                const Vec3 p{fixedMm(ax) - origin.x, fixedMm(ay) - origin.y, Fixed::zero()};
                if (!world_->standable(p)) continue;
                m.placed = true;
                m.ax = m.bx = ax;
                m.ay = m.by = ay;
                ++k;
                break;
            }
        }
        s.armies.push_back(std::move(a));
    }
    return s.id;
}

// ---------------------------------------------------------------- the step

void Conquest::wildStep() {
    // The places: who has come near, whether their keepers still stand, and who stands on them.
    for (Place& p : places_) {
        if (p.taken) continue;
        if (p.kind == Place::Kind::Ruin) {
            ruinStep(p);
            continue;
        }
        if (p.stack && !findStack(p.stack)) p.stack = 0;
        const std::string where = std::string(placeName(p.kind)) + " near ";
        int32_t in[8] = {};
        for (const Stack& s : stacks_) {
            if (s.owner >= kNeutral || s.boat || s.armies.empty()) continue;
            const int64_t d = sq(int64_t{s.px} - p.x, int64_t{s.py} - p.y);
            if (d > kKnownMm * kKnownMm) continue;
            if (!(p.found >> s.owner & 1)) {
                p.found |= static_cast<uint8_t>(1u << s.owner);
                deed(s.owner, "Our men have come on a " + where + near(p.x, p.y) + (p.stack ? ". It is not empty" : ""));
            }
            for (const Army& a : s.armies)
                for (const Man& m : a.men)
                    if (m.alive() && m.unit && sq(int64_t{m.ax} - p.x, int64_t{m.ay} - p.y) < kStandMm * kStandMm) ++in[s.owner];
        }
        int32_t holder = -1, sides = 0;
        for (int32_t side = 0; side < 8; ++side)
            if (in[side] > 0) holder = side, ++sides;
        if (sides != 1 || p.stack || tick_ < p.dry) {
            p.hold = 0;
            continue;
        }
        if (p.holder != holder) p.hold = 0;
        p.holder = static_cast<uint8_t>(holder);
        p.hold += kThinkTicks;
        if (p.hold >= kHoldTicks) take(p, p.holder);
    }
    // The roamers whose time is up: the dead sink back, the living go home, unless they are in the thick of it.
    for (Stack& s : stacks_) {
        if (s.wild != Stack::Wild::Roamer || tick_ < s.until) continue;
        bool fighting = false;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) fighting = fighting || (m.alive() && m.fightTick != 0 && tick_ - m.fightTick < 6 * kTicksPerSecond);
        if (fighting && tick_ < s.until + static_cast<uint32_t>(kTicksPerDay / 2)) continue;
        for (Army& a : s.armies) release(a);
        s.armies.clear();
    }
    std::erase_if(stacks_, [](const Stack& s) { return s.armies.empty() && s.wild != Stack::Wild::None; });
    if (tick_ % static_cast<uint32_t>(kRollTicks) == 0) encounter();
}

void Conquest::refresh(Army& a) {
    release(a);
    for (Man& m : a.men) m.queue.clear();
}

void Conquest::take(Place& p, uint8_t side) {
    // Who has it: every stack of his with a man standing there (squads marched apart share a find).
    std::vector<Stack*> by;
    for (Stack& s : stacks_) {
        if (s.owner != side || s.boat) continue;
        bool here = false;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) here = here || (m.alive() && m.unit && sq(int64_t{m.ax} - p.x, int64_t{m.ay} - p.y) < kStandMm * kStandMm);
        if (here) by.push_back(&s);
    }
    p.hold = 0;
    const std::string town = near(p.x, p.y), gold = std::to_string(p.gold) + " gold";
    if (p.kind == Place::Kind::Well) {
        int32_t healed = 0, back = 0;
        for (Stack* s : by)
            for (Army& a : s->armies) {
                int32_t hurt = 0;
                for (const Man& m : a.men) {
                    // (A man in the world with all his blood has it written down too.)
                    const Unit* u = m.alive() && m.unit && world_ ? world_->findUnit(m.unit) : nullptr;
                    hurt += u ? u->hp < u->stats.maxHp || (u->stats.mountHp > 0 && u->mountHp < u->stats.mountHp) : m.alive() && (m.hp > 0 || m.mount >= 0);
                }
                const int32_t lost = a.fullStrength - a.soldiers;
                if (hurt == 0 && lost <= 0) continue;
                refresh(a);
                const Man* beside = nullptr;
                std::erase_if(a.men, [](const Man& m) { return !m.alive(); });
                for (Man& m : a.men) m.hp = m.mount = -1, m.morale = 1000, beside = &m;
                healed += hurt;
                const Man like = beside ? *beside : Man{};
                for (int32_t k = static_cast<int32_t>(a.men.size()); k < a.fullStrength; ++k, ++back) {
                    Man m;
                    m.id = nextId_++;
                    m.rank = std::max(0, like.rank - 1);
                    a.men.push_back(m);
                }
                a.soldiers = static_cast<int32_t>(a.men.size());
            }
        if (healed + back == 0) return;  // (nobody needs it: it is not spent on them)
        p.dry = tick_ + static_cast<uint32_t>(kWellDays * kTicksPerDay);
        deed(side, "The well of life near " + town + " made our men whole" + (back ? ", and " + std::to_string(back) + " we had lost stand with us again" : ""));
        return;
    }
    p.taken = true;
    sides_[side].gold += p.gold;
    switch (p.kind) {
        case Place::Kind::BearCave: deed(side, "In the bear's cave near " + town + ", among the bones: " + gold); break;
        case Place::Kind::Wreck: deed(side, "In the hull of the broken boat near " + town + ": " + gold); break;
        case Place::Kind::Hoard: deed(side, "We dug up a hoard near " + town + ": " + gold); break;
        case Place::Kind::Cache:
            for (Stack* s : by)
                for (Army& a : s->armies)
                    for (Man& m : a.men) {
                        if (!m.alive()) continue;
                        m.satchels = m.ammo = m.arrows = -1;
                        if (m.unit && world_) world_->restoreLoad(m.unit, -1, INT32_MAX, INT32_MAX);
                    }
            deed(side, "An old soldier's cache near " + town + ", left for a day he never saw: " + gold + ", and every man's load made up");
            break;
        case Place::Kind::Mill: {
            int32_t n = 0;
            for (Stack* s : by)
                for (Army& a : s->armies) {
                    const int32_t most = a.hero() ? 8 : 3;
                    if (a.rank >= most) continue;
                    refresh(a);
                    ++a.rank;
                    ++n;
                    for (Man& m : a.men) m.rank = std::clamp(m.rank + 1, 0, most);
                }
            deed(side, "The book in the mill near " + town + " was read aloud: " + std::to_string(n) + (n == 1 ? " squad gains a rank" : " squads gain a rank"));
            break;
        }
        case Place::Kind::Well:
        case Place::Kind::Ruin: break;  // (ruinStep)
    }
}

// Somebody on the march in open country, met by something. One roll in ten seconds for each lord, for the one army of his
// the dice pick; nothing twice within a day, and nothing while something is at them already.
void Conquest::encounter() {
    const bool night = light() == Light::Night, dusk = light() == Light::Dusk;
    for (uint8_t side = 0; side < sides_.size(); ++side) {
        if (!sides_[side].alive || tick_ < sides_[side].peace) continue;
        std::vector<uint32_t> out;
        for (const Stack& s : stacks_) {
            if (s.owner != side || s.boat || s.armies.empty() || cityAt(s.cx, s.cy) >= 0) continue;
            bool open = true;
            for (const Continent::City& c : continent_.cities()) {
                const int64_t r = std::max(kOpenMm, mmOf(c.radius) + 60000);
                open = open && sq(int64_t{s.px} - mmOf(c.pos.x), int64_t{s.py} - mmOf(c.pos.y)) > r * r;
            }
            for (const Stack& o : stacks_)
                if (o.owner != side && open) open = sq(int64_t{s.px} - o.px, int64_t{s.py} - o.py) > int64_t{160000} * 160000;
            if (open) out.push_back(s.id);
        }
        if (out.empty()) continue;
        const Stack& s = *findStack(out[rng_.nextBelow(static_cast<uint32_t>(out.size()))]);
        // The water within two cells, a marsh underfoot: the drowned are about at any hour.
        bool wet = false;
        for (int32_t dy = -2; dy <= 2; ++dy)
            for (int32_t dx = -2; dx <= 2; ++dx)
                if (const int32_t x = s.cx + dx, y = s.cy + dy; x >= 0 && y >= 0 && x < nx_ && y < ny_) {
                    const Lay l = terrain_[static_cast<size_t>(y) * nx_ + x];
                    wet = wet || l == Lay::Water || l == Lay::Marsh;
                }
        const uint32_t odds = night ? 14 : wet || dusk ? 34 : 56;  // one in so many
        if (rng_.nextBelow(odds) != 0) continue;
        const uint32_t roll = rng_.nextBelow(100);
        const Lay ground = terrain_[static_cast<size_t>(s.cy) * nx_ + s.cx];
        UnitType what;
        if (night) what = wet && roll < 60 ? T::Wight : roll < 45 ? T::Undead : roll < 65 ? T::Wight : roll < 90 ? T::Ghost : T::Bear;
        else if (wet && roll < 65) what = T::Wight;
        else what = ground == Lay::Forest || ground == Lay::Hill ? (roll < 70 ? T::Bear : T::LightInfantry) : roll < 40 ? T::Bear : T::LightInfantry;
        // A quarter of what they weigh themselves, a third by night: a fight for men who are paying attention.
        int32_t men = 0;
        for (const Army& a : s.armies) men += a.soldiers * weightOf(a.type);
        const int32_t share = men / (night ? 3 : 4);
        const int32_t most = what == T::Bear ? 3 : what == T::Wight ? 9 : what == T::Ghost ? 10 : 16;
        const int32_t n = std::clamp(share / weightOf(what), what == T::Bear ? 1 : 3, most);
        // From 50 to 75 m off, where men can stand; the drowned out of the wet if there is any there.
        static constexpr int32_t kWays[16][2] = {{1000, 0}, {924, 383}, {707, 707}, {383, 924}, {0, 1000}, {-383, 924}, {-707, 707}, {-924, 383},
                                                 {-1000, 0}, {-924, -383}, {-707, -707}, {-383, -924}, {0, -1000}, {383, -924}, {707, -707}, {924, -383}};
        const uint32_t first = rng_.nextBelow(16);
        const int32_t off = 50 + static_cast<int32_t>(rng_.nextBelow(26));
        const Vec3 origin = region_->origin();
        int32_t x = 0, y = 0;
        bool placed = false;
        for (int pass = what == T::Wight && wet ? 0 : 1; pass < 2 && !placed; ++pass)
            for (uint32_t k = 0; k < 16 && !placed; ++k) {
                const auto& w = kWays[(first + k * 5) % 16];
                x = s.px + w[0] * off, y = s.py + w[1] * off;
                if (x < 0 || y < 0 || x / 1000 / kCell >= nx_ || y / 1000 / kCell >= ny_) continue;
                const bool water = isWaterAt(x, y);
                if (pass == 0 ? !water : water && what != T::Wight) continue;
                placed = world_->standable({fixedMm(x) - origin.x, fixedMm(y) - origin.y, Fixed::zero()});
            }
        if (!placed) continue;
        std::vector<std::pair<UnitType, int32_t>> foe{{what, n}};
        if (what == T::LightInfantry && n >= 6) foe = {{T::LightInfantry, n - n / 3}, {T::Archers, n / 3}};
        const uint32_t left = static_cast<uint32_t>(kDawnAt) - tick_ % static_cast<uint32_t>(kSunTicks);
        const bool dead = what != T::Bear && what != T::LightInfantry;
        const uint32_t until = tick_ + (dead && night ? left : static_cast<uint32_t>(kTicksPerDay));
        const uint32_t id = spawnWild(Stack::Wild::Roamer, x, y, foe, what == T::Bear ? "A bear" : what == T::Wight ? "The drowned" : what == T::Ghost ? "Lost souls" : what == T::Undead ? "The unquiet dead" : "Brigands");
        for (Stack& o : stacks_)
            if (o.id == id) o.until = until;
        sides_[side].peace = tick_ + static_cast<uint32_t>(kTicksPerDay + kTicksPerDay / 2);
        const std::string at = near(x, y);
        switch (what) {
            case T::Bear: deed(side, n == 1 ? "A bear! It is coming at our men near " + at : "Bears are coming at our men near " + at); break;
            case T::Wight: deed(side, (wet ? "Wights are coming up out of the water near " : "Wights are coming at our men near ") + at); break;
            case T::Ghost: deed(side, "Something pale is drifting toward our men near " + at); break;
            case T::Undead: deed(side, "Bones are walking near " + at + ", and they have seen our men"); break;
            default: deed(side, "Brigands have fallen on our men near " + at); break;
        }
    }
}

// The creatures: each at the nearest of the living about its lair (not those behind a town's walls), or back to it.
void Conquest::prowl(const Stack& s, std::vector<Command>& commands) {
    const Vec3 origin = region_->origin();
    const auto east = [&](const Vec3& p) { return mmOf(p.x + origin.x); };
    const auto north = [&](const Vec3& p) { return mmOf(p.y + origin.y); };
    bool stirred = s.wild == Stack::Wild::Roamer;
    for (const Army& a : s.armies)
        for (const Man& m : a.men)
            if (const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr) stirred = stirred || u->engaged || u->targetUnit != kNoEntity || (m.hurtTick != 0 && tick_ - m.hurtTick < 10 * kTicksPerSecond);
    const int64_t reach = s.wild == Stack::Wild::Roamer ? kRoamMm : stirred ? kKeeperHuntMm : kStirMm;
    // (Nobody near, by their stacks: nothing to look for among the island's men.)
    std::vector<const Unit*> living;
    for (const Stack& o : stacks_) {
        if (o.owner == s.owner || o.boat || sq(int64_t{o.px} - s.wx, int64_t{o.py} - s.wy) > (reach + 60000) * (reach + 60000)) continue;
        for (const Army& a : o.armies)
            for (const Man& m : a.men) {
                const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr;
                if (!u || !u->alive() || u->inAir()) continue;
                const int64_t x = east(u->pos), y = north(u->pos);
                if (sq(x - s.wx, y - s.wy) > reach * reach) continue;
                bool walled = false;
                for (const Continent::City& c : continent_.cities()) walled = walled || (c.walled && sq(x - mmOf(c.pos.x), y - mmOf(c.pos.y)) < mmOf(c.radius) * mmOf(c.radius));
                if (!walled) living.push_back(u);
            }
    }
    for (const Army& a : s.armies)
        for (const Man& m : a.men) {
            const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr;
            if (!u || !u->alive() || u->engaged || u->routed) continue;
            const Unit* prey = nullptr;
            int64_t best = INT64_MAX;
            for (const Unit* l : living)
                if (const int64_t d = (l->pos - u->pos).flat().lengthSq().raw; d < best) best = d, prey = l;
            Command c;
            c.player = s.owner;
            c.unit = m.unit;
            if (prey) {
                if (u->targetUnit == prey->id) continue;
                c.type = Command::Type::AttackUnit;
                c.targetUnit = prey->id;
            } else {
                if (u->hasMoveTarget || sq(east(u->pos) - s.wx, north(u->pos) - s.wy) < (kLairMm + 4000) * (kLairMm + 4000)) continue;
                c.type = Command::Type::Move;
                // (Each to a side of it of his own, so that they do not press for one spot.)
                const int32_t k = static_cast<int32_t>(m.id % 7) - 3;
                c.target = Vec3{fixedMm(s.wx + k * 1500) - origin.x, fixedMm(s.wy + ((k * k) % 5 - 2) * 2000) - origin.y, Fixed::zero()};
            }
            commands.push_back(c);
        }
}

void Conquest::hashWild(StateHasher& h) const {
    for (const Place& p : places_) {
        h.addU64(static_cast<uint64_t>(p.kind));
        h.addI64(p.x);
        h.addI64(p.y);
        h.addI64(p.gold);
        h.addU64(p.stack);
        h.addU64(p.found | (p.taken ? 0x100u : 0u) | (static_cast<uint32_t>(p.holder) << 12));
        h.addI64(p.hold);
        h.addU64(p.dry);
        if (p.kind == Place::Kind::Ruin) h.addI64(p.site), h.addU64(p.wave);
    }
    for (const Stack& s : stacks_)
        if (s.wild != Stack::Wild::None) h.addU64(s.id), h.addU64(static_cast<uint64_t>(s.wild)), h.addI64(s.wx), h.addI64(s.wy), h.addU64(s.until);
}

}  // namespace illyria::sim
