#pragma once

// The rules that decide a match's outcome (mode_rules.cpp, docs/GAME_DESIGN.md
// §4.5): holding Horde's hill, capture the flag's flags, the horde's waves and
// the price of a squad. Integers and fixed point, read from the simulation
// only, so every peer reaches the same verdict at the same tick.

#include <array>
#include <cstdint>
#include <vector>

#include "illyria/sim/hash.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

// A soldier who counts on a hill or a flag: alive, on his feet, not broken.
bool standsGround(const Unit& u);

// Horde: the holders must keep the hill. While the horde has men on it and
// the holders have none, the hill's clock runs down; kLoseSeconds of that and
// it is lost. A holder setting foot back on it stops the clock and winds it
// back up at once.
class HillRule {
public:
    static constexpr int32_t kRadiusM = 22;
    static constexpr int32_t kLoseSeconds = 12;
    static constexpr int32_t kLoseTicks = kLoseSeconds * kTicksPerSecond;

    void place(const Vec3& at, PlayerId holders, int32_t radiusM = kRadiusM);
    void step(const World& world);
    // Only who stands on it (between waves, when the clock does not run).
    void count(const World& world);

    const Vec3& at() const { return at_; }
    Fixed radius() const { return Fixed::fromInt(radiusM_); }
    PlayerId holders() const { return holders_; }
    // Men of each side on the hill at the last step.
    int32_t holdersIn() const { return holdersIn_; }
    int32_t foesIn() const { return foesIn_; }
    // How long it has stood empty of holders with the horde on it, and how
    // long the holders have stood on it in all (the score's "time on the hill").
    int32_t contestedTicks() const { return contested_; }
    int32_t heldTicks() const { return held_; }
    bool lost() const { return lost_; }
    void hash(StateHasher& h) const;

private:
    Vec3 at_;
    PlayerId holders_ = 0;
    int32_t radiusM_ = kRadiusM;
    int32_t holdersIn_ = 0, foesIn_ = 0, contested_ = 0, held_ = 0;
    bool lost_ = false;
};

// Capture the flag, Myth's rule: a flag falls the moment an enemy soldier
// stands on it (within kRadiusM) while none of its own team do. A team whose
// flag falls is out; the last team with its flag standing wins.
class FlagRule {
public:
    static constexpr int32_t kRadiusM = 5;
    static constexpr int32_t kThreatM = 35;  // enemies this near: "Our flag is under attack!"
    static constexpr PlayerId kNobody = 255;
    struct Flag {
        Vec3 at;
        PlayerId team = 0;
        bool standing = true;
        PlayerId takenBy = kNobody;  // whose men stood on it when it fell
        uint32_t fellTick = 0;
        // At the last step: its own men on it, enemies on it, enemies near it.
        int32_t defenders = 0, attackers = 0, threats = 0;
    };

    void add(const Vec3& at, PlayerId team);
    // The flags that fell this step (indices).
    std::vector<size_t> step(const World& world);

    const std::vector<Flag>& flags() const { return flags_; }
    const Flag* flagOf(PlayerId team) const;
    int standing() const;
    // The one team whose flag still stands, or kNobody while two or more do.
    PlayerId lastStanding() const;
    void hash(StateHasher& h) const;

private:
    std::vector<Flag> flags_;
};

// King of the Hill (docs/GAME_DESIGN.md §4.5.2): one flag in a circle kRadiusM wide, two to four sides. Each tick one
// side alone has men in the circle (standsGround: alive, on their feet, not broken) and no other side has any, that side
// holds it and its hold clock runs a tick; a man of any other side in it contests it and no clock runs. The first side to
// `target` ticks of hold wins. A side that is out (its host beaten: setOut) neither holds nor contests, and its clock
// stops where it was.
class HoldRule {
public:
    static constexpr int32_t kRadiusM = 13;
    static constexpr int32_t kMaxSides = 4;
    static constexpr PlayerId kNobody = 255;

    void place(const Vec3& at, int32_t sides, int32_t targetTicks, int32_t radiusM = kRadiusM);
    // After each step of the world.
    void step(const World& world);
    void setOut(PlayerId side);

    const Vec3& at() const { return at_; }
    int32_t radiusM() const { return radiusM_; }
    int32_t sides() const { return sides_; }
    int32_t targetTicks() const { return target_; }
    // At the last step: the side whose clock ran (kNobody: none), whether two or more sides were in the circle, and how
    // many men of a side were in it.
    PlayerId holder() const { return holder_; }
    bool contested() const { return contested_; }
    int32_t menIn(PlayerId side) const { return side < kMaxSides ? in_[side] : 0; }
    int32_t heldTicks(PlayerId side) const { return side < kMaxSides ? held_[side] : 0; }
    bool out(PlayerId side) const { return side < kMaxSides && out_[side]; }
    // The first side to the target (kNobody until one is).
    PlayerId winner() const { return winner_; }
    // Of the sides still in, the one that has held longest; kNobody on a tie for the most (or none still in).
    PlayerId leader() const;
    void hash(StateHasher& h) const;

private:
    Vec3 at_;
    int32_t sides_ = 2, target_ = 1, radiusM_ = kRadiusM;
    std::array<int32_t, kMaxSides> in_{}, held_{};
    std::array<bool, kMaxSides> out_{};
    PlayerId holder_ = kNobody, winner_ = kNobody;
    bool contested_ = false;
};

// A host quits the field (docs/GAME_DESIGN.md §4.5.1). A squad is spent when none of it is left, when it is under a
// fifth of its full strength, or when every man left of it is broken. A host whose every squad is spent has lost; so
// has one with under a third of its men left alive that the unbroken men against it outnumber three to two (it
// has pulled its mauled squads back and will not come again). A skirmish breaks the side, sends it running for its
// edge of the ground (World::quitField) and calls the battle when the pursuit is over: after kPursuitTicks, or as soon
// as no man of it is left on the field (each is dead or within kAwayM of the ground's edge: away); a Conquest marches the
// stack off to its nearest town (Conquest::quitFields). Engines hold no field by themselves: a squad with only
// engines left is not counted among the spent.
struct HostSquad {
    PlayerId owner = 0;
    std::vector<EntityId> members;
    int32_t full = 0;  // its full strength (0: its members)
};
inline constexpr int32_t kSpentShare = 5;  // a squad under one man in this many: spent
inline constexpr int32_t kWornShare = 3;   // a host under one man in this many, and outnumbered three to two: beaten
bool squadSpent(const World& world, const std::vector<EntityId>& members, int32_t full);
// Every squad of `owner` spent (engines apart), or the host worn and outnumbered. False for a side with no squad.
bool hostBeaten(const World& world, const std::vector<HostSquad>& squads, PlayerId owner);

class RoutRule {
public:
    static constexpr int32_t kPursuitTicks = 25 * kTicksPerSecond;  // (6 s before: no rout to ride down)
    static constexpr int32_t kAwayM = 14;
    static constexpr PlayerId kNobody = 255;
    // After each step of the world. The first host beaten quits (two at once: the one with fewer men standing).
    void step(World& world, const std::vector<HostSquad>& squads);
    // This host quits now, beaten or not (a battle called by the lull: LullRule). Nothing when one has quit already.
    void quit(World& world, PlayerId owner);
    PlayerId quitter() const { return quitter_; }
    uint32_t quitTick() const { return quitTick_; }
    // The pursuit is over: the battle is called.
    bool called(const World& world) const;
    // A man of the beaten host who has reached the edge of the ground: out of the pursuit's reach.
    static bool away(const World& world, const Unit& u);
    void hash(StateHasher& h) const;

private:
    PlayerId quitter_ = kNobody;
    uint32_t quitTick_ = 0;
};

// A storm's odds by its men (thousandths, as the Conquest's dice give them): `mine` against `theirs` behind works that
// make each of them worth `wallPct` hundredths of a man (Continent::City::wallWorthPct). Even at as many men as the
// works make of them; nothing under half that; never over 950.
int32_t stormOdds(int64_t mine, int64_t theirs, int32_t wallPct);

// The lull and the limit (docs/GAME_DESIGN.md §4.5.1; docs/BALANCE.md, "Every battle ends"): a battle that nobody is
// fighting is called, and none runs past kLimitTicks. Fighting is any of: kFewDeaths men or more fallen in the last
// kWindowTicks; the gates and timber works kFewDamage hit points or more the weaker, all told, than they were that long
// ago (a train's stones, a squad's axes, a fire; not one man's dagger on six thousand points of oak, and not a barricade
// its keepers mend as fast as it is hacked); a flag moving on its pole in the last kWorkTicks;
// the hosts closing in that time, told as a gap in metres (the besiegers' distance from the town's heart, or one host's
// from the other) that counts only when it is less than it has ever been by kStepM (so walking to and fro earns
// nothing). With none of these for
// kQuietTicks the count begins and is shown; after kCountTicks of it, or at the limit (its count shown from
// kLimitCountTicks before), the battle is called, and whoever keeps the battle says who has lost it: the side whose
// work it was to come on. The count stops the moment the fighting is taken up again. A besieger who has a door down
// and stands within reach of it (`poised`: the battle's to tell) is forming up to go in: the quiet does not run while
// he is, for kBreachTicks in all in one battle (shot at as he stands, he would have it again after every volley).
// Integers only; hashed.
class LullRule {
public:
    static constexpr uint32_t kWindowTicks = 60 * kTicksPerSecond;
    static constexpr int32_t kFewDeaths = 4;
    static constexpr int32_t kFewDamage = 300;
    static constexpr uint32_t kWorkTicks = 20 * kTicksPerSecond;
    static constexpr uint32_t kQuietTicks = 15 * kTicksPerSecond;
    static constexpr uint32_t kCountTicks = 45 * kTicksPerSecond;
    static constexpr uint32_t kLimitTicks = 20 * 60 * kTicksPerSecond;
    static constexpr uint32_t kLimitCountTicks = 2 * 60 * kTicksPerSecond;
    static constexpr int32_t kStepM = 10;
    static constexpr int32_t kNoGap = INT32_MAX;
    static constexpr uint32_t kBreachTicks = 2 * 60 * kTicksPerSecond;
    // After each step of the world: the men who fell in it and what its gates and works have left are read from it;
    // `flagMoved`, `gapM` (kNoGap: none to tell) and `poised` are the battle's.
    void step(const World& world, bool flagMoved, int32_t gapM, bool poised = false);
    // The count is running (a lull's, or the limit's), and what is left of it in ticks (0 when none runs).
    bool counting(uint32_t now) const { return ticksLeft(now) != 0 || called(now); }
    uint32_t ticksLeft(uint32_t now) const;
    // The count that runs is the limit's, not a lull's.
    bool limit(uint32_t now) const;
    // The battle is called: the count ran out, or the limit is reached.
    bool called(uint32_t now) const;
    // The men fallen in the last kWindowTicks, and how much the weaker the gates and works are than they were then (for
    // tests and the tools).
    int32_t recentDeaths() const;
    int32_t recentDamage() const;
    void hash(StateHasher& h) const;

private:
    static constexpr uint32_t kNever = UINT32_MAX;
    static constexpr size_t kSlots = kWindowTicks / kTicksPerSecond;
    std::array<uint16_t, kSlots> deaths_{};  // by the second, a ring
    std::array<int64_t, kSlots> left_{};     // what the gates and works had left, all told, when each second began
    uint32_t slot_ = 0;                      // the second the rings were last turned to
    int64_t structure_ = -1;                 // what they have left now (-1: not yet read)
    uint32_t workTick_ = kNever;             // the last tick a flag moved or the hosts closed
    uint32_t quietSince_ = kNever;           // the tick the fighting stopped (kNever: it has not)
    uint32_t held_ = 0;                      // the ticks of this lull a besieger stood poised at a breach
    uint32_t heldAll_ = 0;                   // ... and of the whole battle (to kBreachTicks)
    int32_t leastGap_ = kNoGap;
    uint32_t quietFor(uint32_t now) const;   // how long the quiet has run, less what was held
};

// Horde's waves: what comes at the hill in round `wave` (1, 2, ...). Each
// wave is stronger than the last and brings more kinds: the dead first, then
// men, beasts, brutes, fiends and sorcerers; every third an elite wave of
// seasoned troops, every fifth a boss (a demon, every tenth a dragon) at the
// head of a host. They come from 1 to 4 of the eight compass edges.
struct WaveGroup {
    UnitType type = UnitType::Undead;
    int32_t count = 1;
    int32_t rank = 0;
    uint8_t edge = 0;   // compass direction they come from: 0 east, counter-clockwise in eighths
    bool boss = false;  // the wave's champion
};
struct WavePlan {
    int32_t wave = 0;
    bool elite = false, boss = false;
    int32_t strength = 0;  // the threat it carries (waveThreat of every soldier)
    std::vector<WaveGroup> groups;
};
// `difficulty` 0 easy, 1 normal, 2 hard; `holders` the seats defending.
WavePlan hordeWave(int32_t wave, int32_t difficulty, int32_t holders, uint64_t seed);
// What one soldier of this kind is worth to a wave.
int32_t waveThreat(UnitType type);
void hashWave(StateHasher& h, const WavePlan& plan);

// Myth-style picks: squads bought with points, for Horde's reinforcements
// between rounds and the armies of capture the flag.
struct Offer {
    UnitType type;
    int32_t count;  // soldiers in the squad
    int32_t cost;   // points
};
const std::vector<Offer>& squadOffers();

}  // namespace illyria::sim
