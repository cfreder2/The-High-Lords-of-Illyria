// The ruins of Illyria (docs/WILD_ILLYRIA.md). Each has its guards, who are at their posts before anybody is near enough to see
// them: the dead stand on its walls and leap down from them. Within is a tomb, and behind its door the worst of what is there:
// shut, till men who have put the guards down send one of their own to open it. Then the door grinds back, and what is in it
// charges out down the stair, throwing aside whoever stands in its way. When it falls, light comes down on the place, and a hero
// who stands in it has what the ruin holds, and those who come down in the light to fight for him.
// Nobody is ever put in the world where a living man could see him come from nowhere. Deterministic, as conquest_wild.cpp is.
#include <algorithm>
#include <climits>

#include "illyria/sim/conquest.h"

namespace illyria::sim {

namespace {

using T = UnitType;

int64_t sq(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }
Fixed fixedMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }
Fixed cm(int64_t v) { return Fixed::fromRatio(v, 100); }

// What is in a ruin, by its guardian (SiteState::guardian, the weakest first): the bands that stand guard about it, the first on
// its walls and before them, the second within; and the last, shut in its tomb.
struct RuinBand {
    std::pair<UnitType, int32_t> men[2];  // (a second kind of none: one kind only)
};
struct RuinGuard {
    const char* name;
    int32_t waves;
    RuinBand bands[3];
};
constexpr std::pair<UnitType, int32_t> kNoMen{T::Undead, 0};
constexpr RuinGuard kRuinGuards_[] = {
    {"the bones of its old garrison", 2, {{{{T::Undead, 8}, kNoMen}}, {{{T::Undead, 4}, kNoMen}}}},
    {"a band of brigands", 2, {{{{T::LightInfantry, 10}, kNoMen}}, {{{T::Berserker, 3}, kNoMen}}}},  // (no bows: one bowman up among the stones held a whole band off)
    {"two giants", 2, {{{{T::Undead, 14}, kNoMen}}, {{{T::Giants, 2}, kNoMen}}}},
    {"the restless dead", 2, {{{{T::Undead, 14}, kNoMen}}, {{{T::Wight, 8}, {T::Ghost, 8}}}}},
    {"great spiders", 2, {{{{T::Spiders, 5}, kNoMen}}, {{{T::Spiders, 8}, kNoMen}}}},
    {"minotaurs", 3, {{{{T::Undead, 16}, kNoMen}}, {{{T::Wight, 6}, {T::Ghost, 8}}}, {{{T::Minotaurs, 5}, kNoMen}}}},
    {"demons", 3, {{{{T::Undead, 18}, kNoMen}}, {{{T::Wight, 10}, kNoMen}}, {{{T::Demons, 2}, {T::Ghost, 8}}}}},
    {"the devils of the deep vault", 3, {{{{T::Wight, 8}, {T::Undead, 14}}}, {{{T::Minotaurs, 4}, {T::Ghost, 8}}}, {{{T::Devils, 4}, {T::Demons, 1}}}}},
};
const RuinGuard& guardOf(int32_t g) { return kRuinGuards_[std::clamp(g, 0, Conquest::kRuinGuards - 1)]; }
static_assert(std::size(kRuinGuards_) == static_cast<size_t>(Conquest::kRuinGuards));

constexpr int64_t kKnownMm = 120000;    // a side knows of a ruin its men have come this near
constexpr int64_t kPostMm = 330000;     // an army this near, well past where its men can see to: the guards are at their posts ...
constexpr int64_t kLeaveMm = 420000;    // ... and are nobody's care again once every army is this far off, if none has touched them
constexpr int64_t kStirMm = 40000;      // men halted this near rouse them, ...
constexpr int64_t kPassMm = 26000;      // ... or any man this near, on his way elsewhere or not
constexpr int64_t kWithinMm = 21000;    // those within, who keep their posts till somebody is at the very stones
constexpr int64_t kHaltMm = 45000;      // an army with most of its men this near is at the ruin
constexpr int64_t kTombMm = 70000;      // whose man may be sent to its door
constexpr int64_t kRunMm = 45000;       // broken and this far from it, they do not come back
constexpr int64_t kRuinClaimMm = 30000; // a hero this near, and nobody left to stop him, has it
constexpr int32_t kGiveUpTicks = 60 * kTicksPerSecond;  // nobody has got to the door
constexpr int32_t kRushGap = 12;        // ticks between one out of the door and the next
constexpr int32_t kComeGap = 7;         // ... and between one come down in the light and the next

// The posts, in centimetres from its middle, its stair to the south, as the model stands (tools/models/ruin.py: its walls' tops
// were measured from the mesh). z: over the ground, for one up on the stone, and where he comes down; 0: on his feet there.
struct Post {
    int16_t x, y, z, tx, ty;
};
constexpr Post kOuter[] = {
    {-770, -350, 591, -770, -760},  {940, -710, 327, 1300, -800},  {-850, -200, 618, -1320, -200}, {-350, -940, 691, -560, -1200}, {920, 620, 648, 1330, 580},
    {-740, 1010, 665, -740, 1470},  {790, 1020, 684, 790, 1470},   {-850, 810, 618, -1320, 860},   {-620, -350, 536, -600, -800},  {460, 1020, 529, 460, 1470},
    {-490, 1020, 595, -490, 1470},  {900, 840, 630, 1330, 840},
    {-160, -900, 0, 0, 0},          {330, -900, 0, 0, 0},          {90, -1120, 0, 0, 0},           {620, -980, 0, 0, 0},           {-880, -900, 0, 0, 0},
    {-1330, -520, 0, 0, 0},         {1420, -300, 0, 0, 0},         {-1400, 330, 0, 0, 0},          {1420, 250, 0, 0, 0},           {-250, 1480, 0, 0, 0},
    {350, -1300, 0, 0, 0},          {-420, -1330, 0, 0, 0},
};
// (Within: on its floor, clear of its stones and with a way to its stair: tools/models/ruin_stones.py's footprint.)
constexpr Post kInner[] = {
    {380, -60, 0, 0, 0},  {-380, 80, 0, 0, 0},  {580, -260, 0, 0, 0}, {-380, -260, 0, 0, 0}, {420, 400, 0, 0, 0},  {-380, 420, 0, 0, 0},
    {620, 100, 0, 0, 0},  {-740, 80, 0, 0, 0},  {400, 800, 0, 0, 0},  {-480, 920, 0, 0, 0},  {800, 520, 0, 0, 0},  {-80, 760, 0, 0, 0},
    {-720, -240, 0, 0, 0}, {960, 40, 0, 0, 0},  {800, 920, 0, 0, 0},  {160, 1100, 0, 0, 0},
};
constexpr int32_t kFloorCm = 264;  // the floor they stand on, over the ground
constexpr uint8_t kInnerFrom = 100;  // Man::post of the first of those within
static_assert(std::size(kOuter) < kInnerFrom && kInnerFrom + std::size(kInner) < Man::kDescending);
const Post& postOf(uint8_t post) { return post >= kInnerFrom ? kInner[post - kInnerFrom] : kOuter[post - 1]; }

// The way out of the tomb: up its stair, through the door, between the columns and down the steps into the court.
constexpr int32_t kDoorX = 150, kDoorY = -110;  // where a man stands to open it
int32_t outZ(int32_t y) { return y >= 60 ? 270 - (y - 60) * 9 / 10 : y >= -430 ? 264 : y >= -640 ? 264 * (y + 640) / 210 : 0; }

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


bool Conquest::postIs(uint8_t post) {
    return post >= Man::kDescending || (post >= 1 && post <= std::size(kOuter)) || (post >= kInnerFrom && post < kInnerFrom + std::size(kInner));
}

void Conquest::ruinSpot(const Place& p, int32_t x, int32_t y, int32_t& mx, int32_t& my) const {
    const size_t site = static_cast<size_t>(p.site);
    for (int k = Continent::Site::turns(site); k > 0; --k) {
        const int32_t t = x;
        x = -y, y = t;
    }
    const Vec3 at = continent_.sites()[site].pos;
    mx = static_cast<int32_t>(mmOf(at.x)) + x * 10;
    my = static_cast<int32_t>(mmOf(at.y)) + y * 10;
}

// ---------------------------------------------------------------- its guards

void Conquest::postGuards(Place& p) {
    const Continent::Site& at = continent_.sites()[static_cast<size_t>(p.site)];
    const RuinGuard& guard = guardOf(sites_[static_cast<size_t>(p.site)].guardian);
    const Vec3 origin = region_->origin();
    Stack& s = newStack(kNeutral, std::clamp(p.x / 1000 / kCell, 0, nx_ - 1), std::clamp(p.y / 1000 / kCell, 0, ny_ - 1));
    s.wild = Stack::Wild::Keeper;
    s.px = s.wx = p.x, s.py = s.wy = p.y;
    size_t outer = 0, inner = 0;
    for (int32_t w = p.wave; w + 1 < guard.waves; ++w)
        for (const auto& [type, n] : guard.bands[w].men) {
            if (n <= 0) continue;
            Army a = makeArmy(type, "The guard of " + at.name);
            a.men.resize(static_cast<size_t>(n));
            a.soldiers = a.fullStrength = n;
            const bool big = unitStats(type).radius > cm(60);
            for (Man& m : a.men) {
                if (m.id == 0) m.id = nextId_++;
                size_t& next = w == 0 ? outer : inner;
                const size_t most = w == 0 ? std::size(kOuter) : std::size(kInner);
                while (big && w == 0 && next < most && kOuter[next].z) ++next;  // (no beast stands on a wall)
                Post post = next < most ? (w == 0 ? kOuter[next] : kInner[next]) : Post{};
                int32_t x = 0, y = 0;
                bool found = false;
                if (next < most) {
                    ruinSpot(p, post.x, post.y, x, y);
                    found = post.z || w > 0 || world_->standable({fixedMm(x) - origin.x, fixedMm(y) - origin.y, Fixed::zero()});
                }
                m.post = static_cast<uint8_t>(next < most ? (w == 0 ? 1 + next : kInnerFrom + next) : (w == 0 ? std::size(kOuter) : kInnerFrom + std::size(kInner) - 1));
                ++next;
                // (A post a tree or a stone has taken, or more of them than posts: the first bare ground in the court.)
                for (int32_t k = 0; k < 120 && !found; ++k) {
                    ruinSpot(p, (k * 7 % 15 - 7) * 190, -1000 - (k + static_cast<int32_t>(m.id) * 5) % 40 / 5 * 170, x, y);
                    found = world_->standable({fixedMm(x) - origin.x, fixedMm(y) - origin.y, Fixed::zero()});
                    for (const Army& o : s.armies)
                        for (const Man& q : o.men) found = found && sq(q.ax - x, q.ay - y) > int64_t{1300} * 1300;
                    for (const Man& q : a.men) found = found && (&q == &m || !q.placed || sq(q.ax - x, q.ay - y) > int64_t{1300} * 1300);
                }
                m.placed = true;
                m.ax = m.bx = x, m.ay = m.by = y;
                // (He looks out from the place.)
                const Vec3 out = Vec3{fixedMm(x) - at.pos.x, fixedMm(y) - at.pos.y, Fixed::zero()};
                if (const Fixed far = out.length(); far > Fixed::one()) m.fx = static_cast<int32_t>(mmOf(out.x / far)), m.fy = static_cast<int32_t>(mmOf(out.y / far));
            }
            s.armies.push_back(std::move(a));
        }
    p.wave = static_cast<uint8_t>(guard.waves - 1);
    p.stack = s.id;
}

void Conquest::stirGuards(Place& p, Stack& s, int64_t halted, int64_t passing) {
    const Vec3 origin = region_->origin();
    const std::string& name = continent_.sites()[static_cast<size_t>(p.site)].name;
    for (const bool within : {false, true}) {
        int32_t left = 0, others = 0;
        bool hurt = false;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) {
                if (!m.alive()) continue;
                const bool his = m.post >= kInnerFrom;
                const Unit* u = m.unit ? world_->findUnit(m.unit) : nullptr;
                if (m.post && his == within) ++left;
                if (!m.post || his != within) ++others;
                if ((!within || his) && m.hurtTick != 0 && tick_ - m.hurtTick < 10 * kTicksPerSecond) hurt = true;
                if ((!within || his) && u && u->engaged) hurt = true;
            }
        if (left == 0) continue;
        const bool roused = within ? hurt || passing < kWithinMm * kWithinMm || (others == 0 && halted < kStirMm * kStirMm) : hurt || halted < kStirMm * kStirMm || passing < kPassMm * kPassMm;
        // (Once some of them have gone, the rest follow.)
        bool gone = false;
        for (const Army& a : s.armies)
            if (!a.men.empty() && (a.men.front().post >= kInnerFrom) == within)
                for (const Man& m : a.men) gone = gone || (!within && !m.post);
        if (!roused && !gone) continue;
        if (!within && !gone)
            for (uint8_t side = 0; side < 8; ++side)
                if (p.found >> side & 1) deed(side, "The guard of " + name + " has seen us, and is coming");
        // A few at a time, so that they come down off the walls one after another.
        int32_t go = std::max(2, left / 3);
        for (Army& a : s.armies)
            for (Man& m : a.men) {
                if (go == 0 || !m.alive() || !m.post || (m.post >= kInnerFrom) != within) continue;
                const Post& post = postOf(m.post);
                m.post = 0, --go;
                if (within && m.unit) world_->standDown(m.unit);
                if (!post.z || !m.unit) continue;
                Vec3 to;
                for (int32_t k = 0; k < 6; ++k) {
                    int32_t x, y;
                    ruinSpot(p, post.tx + (post.tx - post.x) * k / 5, post.ty + (post.ty - post.y) * k / 5, x, y);
                    to = {fixedMm(x) - origin.x, fixedMm(y) - origin.y, Fixed::zero()};
                    if (world_->standable(to)) break;
                }
                to.z = region_->terrain().heightAt(to.x, to.y);
                world_->leap(m.unit, to);
            }
    }
}

void Conquest::atPost(const Stack& s, Man& m) {
    const Place* p = nullptr;
    int64_t near = INT64_MAX;
    for (const Place& q : places_)
        if (q.kind == Place::Kind::Ruin)
            if (const int64_t d = sq(int64_t{m.ax} - q.x, int64_t{m.ay} - q.y); d < near) near = d, p = &q;
    if (!p || near > kTombMm * kTombMm) {
        m.post = 0;
        return;
    }
    const Vec3 origin = region_->origin();
    const Fixed ground = continent_.sites()[static_cast<size_t>(p->site)].pos.z;
    const auto at = [&](int32_t x, int32_t y, int32_t z) {
        int32_t mx, my;
        ruinSpot(*p, x, y, mx, my);
        return Vec3{fixedMm(mx) - origin.x, fixedMm(my) - origin.y, ground + cm(z)};
    };
    int32_t k = 0;  // which of them he is
    for (const Army& a : s.armies) {
        const bool his = !a.men.empty() && &m >= a.men.data() && &m < a.men.data() + a.men.size();
        if (his) {
            k += static_cast<int32_t>(&m - a.men.data());
            break;
        }
        if (m.post == Man::kRushing) k += static_cast<int32_t>(a.men.size());
    }
    if (m.post == Man::kRushing) {
        // (Where he is on the way, by how far south of the tomb he has got: turned back into the ruin's own measure.)
        const Vec3 mid = continent_.sites()[static_cast<size_t>(p->site)].pos;
        int32_t x = static_cast<int32_t>((m.ax - mmOf(mid.x)) / 10), y = static_cast<int32_t>((m.ay - mmOf(mid.y)) / 10);
        for (int t = Continent::Site::turns(static_cast<size_t>(p->site)); t > 0; --t) {
            const int32_t was = x;
            x = y, y = -was;
        }
        std::vector<Vec3> way{at(x, y, outZ(y))};
        const int32_t fan = (k % 5 - 2) * 230, deep = -1150 - k / 5 * 170;
        for (const auto& [wx, wy] : {std::pair{x / 2, 60}, {20, -40}, {150, -230}, {75, -430}, {60, -640}, {60 + fan, deep}})
            if (wy < y - 10) way.push_back(at(wx, wy, outZ(wy)));
        const int32_t due = static_cast<int32_t>(p->open) + kDoorTicks + k * kRushGap - static_cast<int32_t>(tick_);
        world_->rush(m.unit, std::move(way), Fixed::fromInt(9), std::max(0, due));
        return;
    }
    if (m.post == Man::kDescending) {
        world_->descend(m.unit, Fixed::fromInt(kComeDownFrom), std::max(0, static_cast<int32_t>(p->light) + 2 * kTicksPerSecond + k * kComeGap - static_cast<int32_t>(tick_)));
        return;
    }
    if (const Post& post = postOf(m.post); post.z || m.post >= kInnerFrom) world_->post(m.unit, at(post.x, post.y, post.z ? post.z : kFloorCm), {cm(m.fx / 10), cm(m.fy / 10), Fixed::zero()});
}

// ---------------------------------------------------------------- its tomb

const Conquest::Place* Conquest::tombFor(uint32_t stack) const {
    const Stack* s = findStack(stack);
    if (!s || s->boat || s->owner >= kNeutral || s->armies.empty()) return nullptr;
    for (const Place& p : places_) {
        if (p.kind != Place::Kind::Ruin || p.taken || p.stack || p.open) continue;
        if (p.wave + 1 != ruinWaves(sites_[static_cast<size_t>(p.site)].guardian)) continue;
        if (sq(int64_t{s->px} - p.x, int64_t{s->py} - p.y) < kTombMm * kTombMm) return &p;
    }
    return nullptr;
}

void Conquest::loose(Place& p) {
    const Continent::Site& at = continent_.sites()[static_cast<size_t>(p.site)];
    const RuinGuard& guard = guardOf(sites_[static_cast<size_t>(p.site)].guardian);
    p.open = tick_;
    p.opener = 0xFF;
    p.hold = 0;
    Stack& s = newStack(kNeutral, std::clamp(p.x / 1000 / kCell, 0, nx_ - 1), std::clamp(p.y / 1000 / kCell, 0, ny_ - 1));
    s.wild = Stack::Wild::Keeper;
    s.px = s.wx = p.x, s.py = s.wy = p.y;
    int32_t k = 0;
    for (const auto& [type, n] : guard.bands[guard.waves - 1].men) {
        if (n <= 0) continue;
        Army a = makeArmy(type, "The master of " + at.name);
        a.men.resize(static_cast<size_t>(n));
        a.soldiers = a.fullStrength = n;
        const bool big = unitStats(type).radius > cm(60);
        for (Man& m : a.men) {
            if (m.id == 0) m.id = nextId_++;
            // On the stair behind the door, the first of them at the top of it and the rest down in the dark.
            int32_t x, y;
            ruinSpot(p, big ? 0 : k % 2 ? 90 : -90, std::min(430, big ? 170 + k * 200 : 150 + k / 2 * 110), x, y);
            m.placed = true;
            m.ax = m.bx = x, m.ay = m.by = y;
            m.post = Man::kRushing;
            ++k;
        }
        s.armies.push_back(std::move(a));
    }
    p.wave = static_cast<uint8_t>(guard.waves);
    p.stack = s.id;
}

void Conquest::tombSteps(std::vector<Command>& commands) {
    const Vec3 origin = region_->origin();
    for (Stack& s : stacks_)
        for (Army& a : s.armies)
            for (Man& m : a.men)
                if (m.post >= Man::kDescending)
                    if (const Unit* u = m.unit ? world_->findUnit(m.unit) : nullptr; !u || !u->errand.on()) m.post = 0;  // (out, or down)
    for (Place& p : places_) {
        if (p.kind != Place::Kind::Ruin || p.opener >= kNeutral) continue;
        int32_t dx, dy;
        ruinSpot(p, kDoorX, kDoorY, dx, dy);
        const Vec3 door{fixedMm(dx) - origin.x, fixedMm(dy) - origin.y, Fixed::zero()};
        const Man* best = nullptr;
        const Unit* his = nullptr;
        int64_t near = INT64_MAX;
        for (const Stack& s : stacks_) {
            if (s.owner != p.opener || s.boat) continue;
            for (const Army& a : s.armies)
                for (const Man& m : a.men) {
                    const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr;
                    if (!u || !u->alive() || u->routed || u->engaged || m.post) continue;
                    int64_t d = sq(int64_t{m.ax} - dx, int64_t{m.ay} - dy);
                    if (d > kTombMm * kTombMm) continue;
                    // (A lord sends another, if there is one; and whoever is on his way already goes on.)
                    if (a.hero()) d += int64_t{200000} * 200000;
                    if (u->hasMoveTarget && (u->moveTarget - door).flat().lengthSq() < Fixed::one()) d = -1;
                    if (sq(int64_t{m.ax} - dx, int64_t{m.ay} - dy) < int64_t{2200} * 2200) d = -2;
                    if (d < near) near = d, best = &m, his = u;
                }
        }
        p.hold += kThinkTicks;
        if (!best || p.hold > kGiveUpTicks) {
            deed(p.opener, "Nobody of ours can get to the door of the tomb");
            p.opener = 0xFF, p.hold = 0;
            continue;
        }
        if (near == -2) {
            for (uint8_t side = 0; side < 8; ++side)
                if (p.found >> side & 1) deed(side, "The tomb is opening. Stand back from the door!");
            loose(p);
            seatNew();
            continue;
        }
        if (near == -1) continue;
        Command c;
        c.player = his->owner;
        c.unit = best->unit;
        c.type = Command::Type::Move;
        c.target = door;
        c.force = true;
        commands.push_back(c);
    }
}

// ---------------------------------------------------------------- the step

void Conquest::ruinStep(Place& p) {
    SiteState& site = sites_[static_cast<size_t>(p.site)];
    const Continent::Site& at = continent_.sites()[static_cast<size_t>(p.site)];
    const RuinGuard& guard = guardOf(site.guardian);
    const int64_t sx = mmOf(at.pos.x), sy = mmOf(at.pos.y);
    // Its guards take their posts while nobody is near enough to see them do it, and leave them when everybody has gone.
    int64_t nearest = INT64_MAX;
    for (const Stack& s : stacks_)
        if (s.owner < kNeutral && !s.armies.empty()) nearest = std::min(nearest, sq(int64_t{s.px} - sx, int64_t{s.py} - sy));
    if (!p.stack && p.wave == 0 && nearest < kPostMm * kPostMm) postGuards(p);
    if (nearest > kLeaveMm * kLeaveMm) {
        Stack* s = p.stack && !p.open ? stackById(p.stack) : nullptr;
        bool whole = s != nullptr;
        if (s)
            for (const Army& a : s->armies) {
                whole = whole && a.soldiers == a.fullStrength;
                for (const Man& m : a.men) {
                    const Unit* u = m.unit ? world_->findUnit(m.unit) : nullptr;
                    whole = whole && m.post && m.alive() && (!u || u->hp == u->stats.maxHp);
                }
            }
        if (!whole) return;
        for (Army& a : s->armies) release(a);
        s->armies.clear();
        p.stack = 0, p.wave = 0;
        return;
    }
    bool hero[8] = {};
    const Stack* halted = nullptr;  // the first army that has halted here with most of its men come up
    int32_t in[8] = {};
    int64_t nearHalted = INT64_MAX, nearAny = INT64_MAX;
    uint8_t by = 0;  // the sides with an army about it, for the news
    for (const Stack& s : stacks_) {
        if (s.owner >= kNeutral || s.boat || s.armies.empty()) continue;
        if (sq(int64_t{s.px} - sx, int64_t{s.py} - sy) > kKnownMm * kKnownMm) continue;
        by |= static_cast<uint8_t>(1u << s.owner);
        const bool resting = s.path.empty() && cityAt(s.cx, s.cy) < 0;  // (whoever only marches by, at a distance, is let go by)
        int32_t men = 0, up = 0;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) {
                if (!m.alive() || !m.unit || m.post) continue;
                const int64_t d = sq(int64_t{m.ax} - sx, int64_t{m.ay} - sy);
                nearAny = std::min(nearAny, d);
                if (resting) nearHalted = std::min(nearHalted, d);
                ++men, up += d < kHaltMm * kHaltMm;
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
        tell(fresh, "Our men are in sight of " + at.name + (p.stack ? ". It is guarded" : p.wave < guard.waves ? ". Nothing moves there, but its tomb is shut" : ". It lies open"));
    }
    // Those of them who have broken and run clear of the place do not come back to it: they are gone from the war.
    Stack* out = p.stack ? stackById(p.stack) : nullptr;
    if (out) {
        bool stand = false;
        for (const Army& a : out->armies)
            for (const Man& m : a.men)
                if (const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr)
                    stand = stand || !u->routed || sq(int64_t{m.ax} - p.x, int64_t{m.ay} - p.y) < kRunMm * kRunMm;
                else stand = stand || (m.alive() && !m.unit);
        if (!stand) {
            for (Army& a : out->armies) release(a);
            out->armies.clear();
            out = nullptr;
        }
    }
    if (p.stack && !out) {
        p.stack = 0;
        p.dry = tick_ + static_cast<uint32_t>(kLullTicks);
        if (p.open) p.glow = tick_;
        tell(by, p.open ? at.name + " is free. Light is coming down on it: a hero who stands there has what it holds"
                        : "The guard of " + at.name + " is down. Its tomb is shut: open it when we are ready");
    }
    if (out && !p.open) stirGuards(p, *out, nearHalted, nearAny);
    if (p.open && p.stack && tick_ >= p.open + static_cast<uint32_t>(kDoorTicks) && tick_ < p.open + static_cast<uint32_t>(kDoorTicks + kThinkTicks))
        tell(by, "Out of the tomb: " + std::string(guard.name) + "!");
    // A computer lord whose men are strong enough for what is behind the door has it opened; a player says when.
    if (!p.stack && !p.open && p.wave + 1 == guard.waves && p.opener >= kNeutral && halted && tick_ >= p.dry && !sides_[halted->owner].human && ruinWorth(halted->armies, p))
        p.opener = halted->owner, p.hold = 0;
    if (!p.open) return;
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
    p.light = tick_;
    ruinTreasure(*best, p);
}

}  // namespace illyria::sim
