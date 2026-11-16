// The rules deciding a match (mode_rules.h): Horde's hill and waves, capture
// the flag's flags, and the price of a squad.
#include "illyria/sim/mode_rules.h"

#include <algorithm>
#include <array>

#include "illyria/sim/rng.h"

namespace illyria::sim {

namespace {

void hashVec(StateHasher& h, const Vec3& v) {
    h.addI64(v.x.raw);
    h.addI64(v.y.raw);
    h.addI64(v.z.raw);
}

bool within(const Unit& u, const Vec3& at, int32_t metres) {
    const Fixed r = Fixed::fromInt(metres);
    return (u.pos - at).flat().lengthSq() <= r * r;
}

}  // namespace

bool standsGround(const Unit& u) { return u.alive() && !u.routed && !u.inAir(); }

// --- The hill ----------------------------------------------------------------

void HillRule::place(const Vec3& at, PlayerId holders, int32_t radiusM) {
    *this = {};
    at_ = at;
    holders_ = holders;
    radiusM_ = radiusM;
}

void HillRule::count(const World& world) {
    holdersIn_ = foesIn_ = 0;
    for (const Unit& u : world.units()) {
        if (!standsGround(u) || !within(u, at_, radiusM_)) continue;
        (u.owner == holders_ ? holdersIn_ : foesIn_) += 1;
    }
}

void HillRule::step(const World& world) {
    if (lost_) return;
    count(world);
    if (holdersIn_ > 0) {
        ++held_;
        contested_ = 0;
    } else if (foesIn_ > 0 && ++contested_ >= kLoseTicks) {
        lost_ = true;
    }
}

void HillRule::hash(StateHasher& h) const {
    hashVec(h, at_);
    h.addU64(holders_);
    h.addI64(radiusM_);
    h.addI64(holdersIn_);
    h.addI64(foesIn_);
    h.addI64(contested_);
    h.addI64(held_);
    h.addU64(lost_);
}

// --- The flags ---------------------------------------------------------------

void FlagRule::add(const Vec3& at, PlayerId team) {
    Flag f;
    f.at = at;
    f.team = team;
    flags_.push_back(f);
}

std::vector<size_t> FlagRule::step(const World& world) {
    std::vector<size_t> fell;
    for (size_t i = 0; i < flags_.size(); ++i) {
        Flag& f = flags_[i];
        if (!f.standing) continue;
        f.defenders = f.attackers = f.threats = 0;
        std::array<int32_t, 256> on{};
        for (const Unit& u : world.units()) {
            if (!standsGround(u)) continue;
            if (u.owner == f.team) {
                f.defenders += within(u, f.at, kRadiusM);
                continue;
            }
            if (within(u, f.at, kThreatM)) ++f.threats;
            if (within(u, f.at, kRadiusM)) {
                ++f.attackers;
                ++on[u.owner];
            }
        }
        if (f.attackers == 0 || f.defenders > 0) continue;
        // Taken: by the team with the most men on it (the lowest on a tie).
        f.standing = false;
        f.fellTick = world.tick();
        f.takenBy = static_cast<PlayerId>(std::max_element(on.begin(), on.end()) - on.begin());
        fell.push_back(i);
    }
    return fell;
}

const FlagRule::Flag* FlagRule::flagOf(PlayerId team) const {
    for (const Flag& f : flags_)
        if (f.team == team) return &f;
    return nullptr;
}

int FlagRule::standing() const {
    int n = 0;
    for (const Flag& f : flags_) n += f.standing;
    return n;
}

PlayerId FlagRule::lastStanding() const {
    if (standing() != 1) return kNobody;
    for (const Flag& f : flags_)
        if (f.standing) return f.team;
    return kNobody;
}

void FlagRule::hash(StateHasher& h) const {
    h.addU64(flags_.size());
    for (const Flag& f : flags_) {
        hashVec(h, f.at);
        h.addU64(f.team);
        h.addU64(f.standing);
        h.addU64(f.takenBy);
        h.addU64(f.fellTick);
        h.addI64(f.defenders);
        h.addI64(f.attackers);
        h.addI64(f.threats);
    }
}

// --- King of the Hill --------------------------------------------------------

void HoldRule::place(const Vec3& at, int32_t sides, int32_t targetTicks, int32_t radiusM) {
    *this = {};
    at_ = at;
    sides_ = std::clamp(sides, 2, kMaxSides);
    target_ = std::max(1, targetTicks);
    radiusM_ = radiusM;
}

void HoldRule::setOut(PlayerId side) {
    if (side < kMaxSides) out_[side] = true;
}

void HoldRule::step(const World& world) {
    in_.fill(0);
    holder_ = kNobody;
    contested_ = false;
    if (winner_ != kNobody) return;
    for (const Unit& u : world.units())
        if (u.owner < sides_ && !out_[u.owner] && standsGround(u) && within(u, at_, radiusM_)) ++in_[u.owner];
    int sidesIn = 0;
    for (int32_t s = 0; s < sides_; ++s)
        if (in_[static_cast<size_t>(s)] > 0) {
            ++sidesIn;
            holder_ = static_cast<PlayerId>(s);
        }
    if (sidesIn != 1) {
        contested_ = sidesIn > 1;
        holder_ = kNobody;
        return;
    }
    if (++held_[holder_] >= target_) winner_ = holder_;
}

PlayerId HoldRule::leader() const {
    PlayerId best = kNobody;
    int32_t most = -1;
    bool tie = false;
    for (int32_t s = 0; s < sides_; ++s) {
        if (out_[static_cast<size_t>(s)]) continue;
        const int32_t h = held_[static_cast<size_t>(s)];
        if (h > most) {
            most = h;
            best = static_cast<PlayerId>(s);
            tie = false;
        } else if (h == most) {
            tie = true;
        }
    }
    return tie ? kNobody : best;
}

void HoldRule::hash(StateHasher& h) const {
    hashVec(h, at_);
    h.addI64(sides_);
    h.addI64(target_);
    h.addI64(radiusM_);
    for (size_t s = 0; s < kMaxSides; ++s) {
        h.addI64(in_[s]);
        h.addI64(held_[s]);
        h.addU64(out_[s]);
    }
    h.addU64(holder_);
    h.addU64(winner_);
    h.addU64(contested_);
}

// --- The rout ----------------------------------------------------------------

bool squadSpent(const World& world, const std::vector<EntityId>& members, int32_t full) {
    int32_t alive = 0, steady = 0;
    for (EntityId id : members) {
        const Unit* u = world.findUnit(id);
        if (u == nullptr || !u->alive()) continue;
        ++alive;
        steady += !u->routed;
    }
    if (full <= 0) full = static_cast<int32_t>(members.size());
    return steady == 0 || alive * kSpentShare < full;
}

bool hostBeaten(const World& world, const std::vector<HostSquad>& squads, PlayerId owner) {
    bool any = false, spent = true;
    int32_t full = 0;
    for (const HostSquad& s : squads) {
        if (s.owner != owner) continue;
        any = true;
        full += s.full > 0 ? s.full : static_cast<int32_t>(s.members.size());
        bool men = false;  // a living man of it who is no engine
        for (EntityId id : s.members) {
            const Unit* u = world.findUnit(id);
            men = men || (u != nullptr && u->alive() && u->stats.ranged.kind != ProjectileKind::Stone);
        }
        if (men && !squadSpent(world, s.members, s.full)) spent = false;
    }
    if (!any || spent) return any;
    // The host as a whole: under a third of its men left alive (the broken among them: a panic that may pass is not
    // a host worn down), and outnumbered three to two by the unbroken men against it.
    int32_t left = 0, against = 0;
    for (const Unit& u : world.units()) {
        if (!u.alive()) continue;
        if (u.owner == owner) ++left;
        else if (!u.routed) ++against;
    }
    return left * kWornShare < full && against * 2 >= left * 3;
}

void RoutRule::step(World& world, const std::vector<HostSquad>& squads) {
    if (quitter_ != kNobody) return;
    std::array<int32_t, 256> standing{};
    std::array<bool, 256> seen{};
    for (const Unit& u : world.units())
        if (standsGround(u)) ++standing[u.owner];
    PlayerId worst = kNobody;
    int32_t hosts = 0;
    for (const HostSquad& s : squads) {
        if (seen[s.owner]) continue;
        seen[s.owner] = true;
        ++hosts;
        if (!hostBeaten(world, squads, s.owner)) continue;
        if (worst == kNobody || standing[s.owner] < standing[worst] || (standing[s.owner] == standing[worst] && s.owner > worst)) worst = s.owner;
    }
    if (worst == kNobody || hosts < 2) return;
    quitter_ = worst;
    quitTick_ = world.tick();
    world.quitField(worst);
}

void RoutRule::quit(World& world, PlayerId owner) {
    if (quitter_ != kNobody) return;
    quitter_ = owner;
    quitTick_ = world.tick();
    world.quitField(owner);
}

bool RoutRule::away(const World& world, const Unit& u) {
    const Region* region = world.region();
    if (region == nullptr) return false;  // (a plain with no edge: nobody gets away)
    const Fixed lo = Fixed::fromInt(kAwayM), hi = region->terrain().size() - lo;
    return u.pos.x <= lo || u.pos.y <= lo || u.pos.x >= hi || u.pos.y >= hi;
}

bool RoutRule::called(const World& world) const {
    if (quitter_ == kNobody) return false;
    if (world.tick() >= quitTick_ + kPursuitTicks) return true;
    for (const Unit& u : world.units())
        if (u.owner == quitter_ && u.alive() && !away(world, u)) return false;
    return true;
}

void RoutRule::hash(StateHasher& h) const {
    h.addU64(quitter_);
    h.addU64(quitTick_);
}

int32_t stormOdds(int64_t mine, int64_t theirs, int32_t wallPct) {
    if (theirs <= 0) return 1000;
    return static_cast<int32_t>(std::clamp<int64_t>(mine * 100000 / (theirs * std::max(1, wallPct)) - 500, 0, 950));
}

// --- The lull ----------------------------------------------------------------

void LullRule::step(const World& world, bool flagMoved, int32_t gapM, bool poised) {
    const uint32_t now = world.tick();
    // The ring turns a slot a second; the seconds nobody stepped through are empty.
    // What the gates and the works have left, all told (a barricade going up adds to it: mended as fast as it is hacked,
    // nothing is the weaker).
    int64_t left = 0;
    for (const GateState& g : world.gates()) left += std::max(0, g.hp);
    for (const WorkState& w : world.works()) left += std::max(0, w.hp);
    if (structure_ < 0) left_.fill(left);
    const uint32_t second = now / kTicksPerSecond;
    if (second != slot_) {
        const uint32_t gone = std::min<uint32_t>(second - slot_, kSlots);
        for (uint32_t k = 1; k <= gone; ++k) deaths_[(slot_ + k) % kSlots] = 0, left_[(slot_ + k) % kSlots] = structure_ < 0 ? left : structure_;
        slot_ = second;
    }
    deaths_[slot_ % kSlots] = static_cast<uint16_t>(std::min<size_t>(65535, deaths_[slot_ % kSlots] + world.deathEvents().size()));
    structure_ = left;
    bool work = flagMoved;
    if (gapM != kNoGap && (leastGap_ == kNoGap || gapM <= leastGap_ - kStepM)) {
        work = work || leastGap_ != kNoGap;  // (the first telling is where they stand, not a march)
        leastGap_ = gapM;
    }
    if (work) workTick_ = now;
    const bool fighting = recentDeaths() >= kFewDeaths || recentDamage() >= kFewDamage || (workTick_ != kNever && now - workTick_ < kWorkTicks);
    if (fighting) quietSince_ = kNever, held_ = 0;
    else if (quietSince_ == kNever) quietSince_ = now;
    else if (poised && heldAll_ < kBreachTicks) ++held_, ++heldAll_;  // (a step is a tick)
}

uint32_t LullRule::quietFor(uint32_t now) const {
    if (quietSince_ == kNever) return 0;
    const uint32_t ran = now - quietSince_;
    return ran > held_ ? ran - held_ : 0;
}

int32_t LullRule::recentDeaths() const {
    int32_t n = 0;
    for (const uint16_t d : deaths_) n += d;
    return n;
}

int32_t LullRule::recentDamage() const {
    // Against what they had left when the oldest second of the window began (the slot the ring turns to next).
    if (structure_ < 0) return 0;
    return static_cast<int32_t>(std::clamp<int64_t>(left_[(slot_ + 1) % kSlots] - structure_, 0, INT32_MAX));
}

bool LullRule::limit(uint32_t now) const {
    if (now + kLimitCountTicks < kLimitTicks) return false;
    // (A lull's count that ends sooner is the one that runs.)
    return quietSince_ == kNever || quietFor(now) < kQuietTicks || now - quietFor(now) + kQuietTicks + kCountTicks > kLimitTicks;
}

uint32_t LullRule::ticksLeft(uint32_t now) const {
    uint32_t left = 0;
    if (quietSince_ != kNever && quietFor(now) >= kQuietTicks) {
        const uint32_t ran = quietFor(now);
        left = ran < kQuietTicks + kCountTicks ? kQuietTicks + kCountTicks - ran : 0;
    }
    if (now + kLimitCountTicks >= kLimitTicks) {
        const uint32_t toLimit = kLimitTicks > now ? kLimitTicks - now : 0;
        if (left == 0 || toLimit < left) left = toLimit;
    }
    return left;
}

bool LullRule::called(uint32_t now) const {
    return now >= kLimitTicks || (quietSince_ != kNever && quietFor(now) >= kQuietTicks + kCountTicks);
}

void LullRule::hash(StateHasher& h) const {
    for (const uint16_t d : deaths_) h.addU64(d);
    for (const int64_t d : left_) h.addI64(d);
    h.addI64(structure_);
    h.addU64(slot_);
    h.addU64(workTick_);
    h.addU64(quietSince_);
    h.addU64(held_);
    h.addU64(heldAll_);
    h.addI64(leastGap_);
}

// --- The waves ---------------------------------------------------------------

int32_t waveThreat(UnitType type) {
    switch (type) {
        case UnitType::Undead:
        case UnitType::LightInfantry:
        case UnitType::Archers: return 2;
        case UnitType::Berserker:
        case UnitType::WolfRiders:
        case UnitType::LightCavalry:
        case UnitType::DwarfGrenadier: return 3;
        case UnitType::Spiders: return 4;
        case UnitType::Wizards: return 5;
        case UnitType::Minotaurs: return 8;
        case UnitType::Giants: return 10;
        case UnitType::Devils: return 12;
        case UnitType::Demons: return 15;
        case UnitType::Dragons: return 40;
        default: return 3;
    }
}

namespace {

// The horde's kinds, in the order they join it, and the wave each joins at.
struct Kin {
    UnitType type;
    int32_t from;  // first wave
    int32_t most;  // the most of them in one group
};
constexpr Kin kKin[] = {
    {UnitType::Undead, 1, 30},       {UnitType::LightInfantry, 2, 24}, {UnitType::Archers, 2, 14},
    {UnitType::WolfRiders, 3, 12},   {UnitType::Spiders, 3, 10},       {UnitType::Berserker, 4, 14},
    {UnitType::Minotaurs, 4, 5},     {UnitType::LightCavalry, 5, 10},  {UnitType::Giants, 6, 3},
    // (Those who throw a blast are few, in the horde as anywhere: a pair of dwarves, one wizard to a group.)
    {UnitType::Devils, 7, 3},        {UnitType::DwarfGrenadier, 7, 2}, {UnitType::Wizards, 8, 1},
    {UnitType::Demons, 9, 2},
};
// Each wave's theme: what most of it is. The dead, men, beasts, brutes and
// fiends in turn (as they have joined).
constexpr UnitType kThemes[] = {UnitType::Undead, UnitType::LightInfantry, UnitType::WolfRiders, UnitType::Undead,
                                UnitType::Minotaurs, UnitType::Berserker, UnitType::Spiders, UnitType::Devils,
                                UnitType::LightCavalry, UnitType::Giants};

// The most of a kind in one group, larger for more seats on the hill.
int32_t mostOf(UnitType t, int32_t holders) {
    for (const Kin& k : kKin)
        if (k.type == t) return k.most * (1 + holders) / 2;
    return 4;
}

}  // namespace

WavePlan hordeWave(int32_t wave, int32_t difficulty, int32_t holders, uint64_t seed) {
    WavePlan plan;
    plan.wave = wave = std::max(1, wave);
    plan.boss = wave % 5 == 0;
    plan.elite = !plan.boss && wave % 3 == 0;
    Rng rng(seed ^ (static_cast<uint64_t>(wave) * 0x9E3779B97F4A7C15ULL), 0x40DE);
    // The threat it carries: growing by a half of the first wave each round,
    // more on harder settings and for every seat holding the hill.
    static constexpr int32_t kDifficultyPct[3] = {70, 100, 140};
    const int32_t pct = kDifficultyPct[std::clamp(difficulty, 0, 2)];
    holders = std::clamp(holders, 1, 4);
    int32_t budget = (24 + 12 * (wave - 1)) * pct / 100 * (100 + 60 * (holders - 1)) / 100;
    if (plan.boss) budget = budget * 13 / 10;
    const int32_t rank = std::min(3, (wave - 1) / 4 + (plan.elite ? 1 : 0));
    // From one edge at first, then from more at once.
    const int32_t edges = std::min(4, 1 + (wave - 1) / 2);
    const uint8_t firstEdge = static_cast<uint8_t>(rng.nextBelow(8));
    const auto edgeOf = [&](size_t g) { return static_cast<uint8_t>((firstEdge + (g % static_cast<size_t>(edges)) * 8 / edges) % 8); };

    if (plan.boss) {
        // The champion leads from the first edge, a level up for every five waves. Every tenth it was a dragon; while
        // fliers are out (units.h fielded) it is a demon like the rest, and what the dragon's threat would have taken of
        // the wave goes to its other groups.
        WaveGroup b;
        b.type = fielded(wave % 10 == 0 ? UnitType::Dragons : UnitType::Demons);
        b.count = 1 + wave / 20;
        b.rank = std::min(3, wave / 5);
        b.edge = firstEdge;
        b.boss = true;
        plan.groups.push_back(b);
        budget -= std::min(budget / 2, b.count * waveThreat(b.type));
    }
    std::vector<UnitType> joined;
    for (const Kin& k : kKin)
        if (k.from <= wave) joined.push_back(k.type);
    const UnitType theme = [&] {
        const UnitType t = kThemes[(wave - 1) % (sizeof kThemes / sizeof kThemes[0])];
        for (UnitType j : joined)
            if (j == t) return t;
        return UnitType::Undead;
    }();
    // A theme group with half the threat, the rest in more kinds as it grows.
    const int32_t others = std::min<int32_t>(static_cast<int32_t>(joined.size()) - 1, 1 + wave / 3);
    std::vector<UnitType> kinds{theme};
    std::vector<UnitType> pool;
    for (UnitType j : joined)
        if (j != theme) pool.push_back(j);
    for (int32_t i = 0; i < others && !pool.empty(); ++i) {
        const size_t k = rng.nextBelow(static_cast<uint32_t>(pool.size()));
        kinds.push_back(pool[k]);
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(k));
    }
    int32_t left = budget;
    for (size_t g = 0; g < kinds.size(); ++g) {
        const UnitType t = kinds[g];
        const int32_t share = g == 0 ? budget / 2 : (budget - budget / 2) / static_cast<int32_t>(kinds.size() - 1);
        int32_t count = std::clamp(share / waveThreat(t), 1, mostOf(t, holders));
        count = std::min(count, std::max(1, left / waveThreat(t)));
        left -= count * waveThreat(t);
        plan.groups.push_back({t, count, rank, edgeOf(plan.groups.size()), false});
    }
    // What is left swells the groups that have room, the theme first.
    for (WaveGroup& g : plan.groups) {
        if (g.boss) continue;
        const int32_t more = std::min(mostOf(g.type, holders) - g.count, left / waveThreat(g.type));
        if (more <= 0) continue;
        g.count += more;
        left -= more * waveThreat(g.type);
    }
    for (const WaveGroup& g : plan.groups) plan.strength += g.count * waveThreat(g.type);
    return plan;
}

void hashWave(StateHasher& h, const WavePlan& plan) {
    h.addI64(plan.wave);
    h.addU64(plan.elite);
    h.addU64(plan.boss);
    h.addI64(plan.strength);
    h.addU64(plan.groups.size());
    for (const WaveGroup& g : plan.groups) {
        h.addU64(static_cast<uint64_t>(g.type));
        h.addI64(g.count);
        h.addI64(g.rank);
        h.addU64(g.edge);
        h.addU64(g.boss);
    }
}

// --- Picks -------------------------------------------------------------------

const std::vector<Offer>& squadOffers() {
    // Squads, as in Myth's unit trading: the line, the missiles, the
    // specialists, and the costly heavy troops.
    static const std::vector<Offer> kOffers = {
        {UnitType::Warrior, 6, 4},       {UnitType::HeavyInfantry, 6, 4}, {UnitType::Pikemen, 6, 3},
        {UnitType::Archers, 6, 4},       {UnitType::Berserker, 5, 4},
        {UnitType::DwarfGrenadier, 2, 4}, {UnitType::Journeyman, 2, 3},   {UnitType::LightCavalry, 4, 4},
        {UnitType::HeavyCavalry, 4, 6},  {UnitType::Wizards, 1, 6},       {fielded(UnitType::Griffins), 2, 6},  // (two minotaurs while fliers are out)
    };
    return kOffers;
}

}  // namespace illyria::sim
