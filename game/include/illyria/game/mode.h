#pragma once

// Matches played on the 3D battle (docs/GAME_DESIGN.md §4.5): Horde
// (mode_horde.h) and capture the flag (mode_ctf.h). A mode is set on a Battle
// (Battle::setMode) and runs every tick: before the world steps it gathers
// each seat's input (the local player's orders from the UI, the computer
// seats' from their AI, a remote peer's from the network one day) into the
// match's log and the world's commands; after it, it applies its rules (the
// hill, the flags, the waves), which read the simulation only.
//
// Lockstep (docs/NETCODE.md): everything that changes the match goes through
// a seat's input or a rule driven by the simulation's state, so a replay of
// the log reproduces the match exactly (tests/test_horde.cpp).

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "illyria/game/gmath.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/match.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::game {

class Battle;

// --- Where to fight (mode_places.cpp) ---------------------------------------

// A named place on the continent a match can be fought over.
struct Place {
    enum class Kind : uint8_t { Hill, Ford, Bridge, Pass, Ruin, Temple };
    Kind kind = Kind::Hill;
    std::string name;
    sim::Vec3 pos;  // continent coordinates
    int32_t score = 0;  // how good a field it makes (higher first)
    bool recommended = false;
};
const char* placeKindName(Place::Kind k);
// Every place worth a match, the recommended first: hills, fords and bridges,
// passes, ruins and temples, read from the continent (so they follow it). Not
// those where a match would force a host over a footbridge (narrowPlace), unless
// `narrow` asks for them too.
std::vector<Place> battlePlaces(const sim::Continent& c, bool narrow = false);
// A place where a match would force a host through a gap a file wide (a footbridge, with no ford, wide bridge or land
// round): from a flag of capture the flag's to another, or from an edge Horde's waves form up at to the hill, there is
// no way ten metres wide (WideWays, mode_koth.h). tests/test_koth.cpp finds them by that rule and holds this to it.
bool narrowPlace(const std::string& name);
// The hill to hold: the highest open, dry, walkable ground within `searchM`
// of `near` (battle coordinates), nearer the centre on a tie.
sim::Vec3 highGround(const sim::Region& r, const sim::Vec3& near, int32_t searchM);
// The terrain samples of a battlefield that can be walked to from `from`:
// dry, passable ground, no step between neighbours steeper than a cliff
// (by (cells + 1)^2 samples, row-major). Where the horde can reach the hill.
std::vector<uint8_t> reachFrom(const sim::Region& r, const sim::Vec3& from);
// The reached sample nearest p within `searchM` (p itself when none is);
// with `clearM`, only on open ground (no wood or swamp) with no tree, rock or
// house within that many metres: room for a squad to form up.
sim::Vec3 nearestReached(const sim::Region& r, const std::vector<uint8_t>& reached, const sim::Vec3& p, int32_t searchM,
                         int32_t clearM = 0);
// Open, dry, walkable ground at p or the nearest such within `searchM`.
sim::Vec3 firmGround(const sim::Region& r, const sim::Vec3& p, int32_t searchM);

// Exact compass directions for placing armies (no sines: every peer places
// them alike): eighths counter-clockwise from east, as unit vectors.
sim::Vec3 compass(int eighth);
// The way to the right of a flat direction.
inline sim::Vec3 rightOf(const sim::Vec3& d) { return {d.y, -d.x, sim::Fixed::zero()}; }
// p kept `margin` metres inside a battlefield `size` metres square.
sim::Vec3 insideField(const sim::Vec3& p, int32_t size, int32_t margin);

// The colours of a match's teams, by team: blue, red, gold, green (each team keeps
// its colour whoever sits on it; the local player picks his team, and so his colour).
V3 teamColour(sim::PlayerId team);
const char* teamName(sim::PlayerId team);

// A flag on a pole, for the renderer (Renderer::Flag): one to a pole, who holds
// it and how high it should stand (flag_poles.h shows the changeovers).
struct ModeFlag {
    V3 base;
    float raised = 1;  // 0..1 up the pole
    V3 colour;
    float height = 12, size = 3;
};
// A match's circle on the ground (King of the Hill's), for the renderer: where, how wide, and who holds it.
struct ModeRing {
    bool on = false;
    V3 centre;
    float radius = 0;
    V3 colour{0.92f, 0.9f, 0.82f};  // the holder's, while one holds it
    bool held = false, contested = false;
};
// The stakes that mark a battle's field (Battle::setZone), every few metres
// round its edge; none without one.
std::vector<ModeFlag> zoneStakes(const Battle& b);

// --- Starting one (mode_setup.cpp) -----------------------------------------

// A match loads the continent only this far round its field, for the horizon
// (Battle's farReachM): its camera never leaves the field (Battle::setZone).
inline constexpr float kMatchFarReachM = 3000.0f;
// Beyond the field's edge a soldier loses this share of his health a second.
inline constexpr int32_t kZonePctPerSecond = 5;

// The places as JSON for the page's picker.
std::string placesJson(const std::vector<Place>& places);
// A match ("horde", "ctf" or "sandbox") from the page's options, a flat JSON object:
// "place" (an index into `places`), "seed", "seats" (["human", "computer",
// "empty", ...]), "local" (the seat at this screen; -1 or none: the first
// person's); Horde: "difficulty" 0-2, "waves" (0 endless),
// "breakSeconds", "musterSeconds"; capture the flag: "teams" 2-4,
// "seatTeams" ([0, 1, ...]), "starts" (each team's place among the flags,
// [0, 1, ...]), "budget", "army" (offer indices), "time" (seconds; 0 none). Null without a valid place or id.
std::unique_ptr<Battle> makeMatch(const std::string& id, const std::string& options, const std::vector<Place>& places,
                                  std::shared_ptr<const sim::Continent> continent);

// --- The mode on a battle ---------------------------------------------------

class BattleMode {
public:
    virtual ~BattleMode() = default;
    virtual const char* id() const = 0;  // "horde", "ctf", "koth"
    // Before the world steps; `orders` holds the local player's from the UI
    // and leaves as every seat's, merged.
    virtual void beforeStep(Battle& b, std::vector<sim::Command>& orders) = 0;
    virtual void afterStep(Battle& b) = 0;
    // 0 playing, 1 the local player's team won, 2 it lost.
    virtual int outcome() const = 0;
    // The match's state beyond the world's, for desync checks.
    virtual uint64_t checksum() const = 0;
    // For the page: the mode's HUD as a JSON object.
    virtual std::string hudJson(const Battle& b) const = 0;
    virtual std::vector<ModeFlag> flags(const Battle& b) const = 0;
    // Its circle to mark on the ground (none but King of the Hill's).
    virtual ModeRing ring() const { return {}; }
    // How it ended, in a line for the results sheet ("" while it is played, or for the sheet's own).
    virtual std::string resultLine() const { return ""; }
    // Whether the battle's own end (the last blow, then the results sheet) follows its outcome: King of the Hill's does;
    // Horde, capture the flag and the Tactics Lab show their own end over a field that goes on.
    virtual bool endsBattle() const { return false; }
    // What the local player chose on the HUD (a pick, ready): sent with the next tick's input.
    void act(const sim::MatchAction& a) { localActions_.push_back(a); }

protected:
    std::vector<sim::MatchAction> localActions_;
};

// A seat as a match of teams is asked for (capture the flag, King of the Hill): who plays it, and for which team.
struct TeamSeat {
    sim::SeatControl control = sim::SeatControl::Empty;
    int team = 0;
};
// A team's army for `budget` points: the computer's pick (and the default), a balance of line, missiles and healers,
// bought round the list from a different place for each `variant`.
std::vector<uint8_t> matchArmy(int budget, int variant);
// The picks that fit the budget, in order (the rest dropped).
std::vector<uint8_t> affordable(const std::vector<uint8_t>& picks, int budget);

// The seats and their input streams, shared by Horde, capture the flag and King of the Hill.
class SeatedMode : public BattleMode {
public:
    // The computer's seats think every this many ticks (as the built-in enemy).
    static constexpr uint32_t kThinkTicks = 2 * sim::kTicksPerSecond;

    const std::vector<sim::Seat>& seats() const { return seats_; }
    // The seat played at this screen: its soldiers are the ones selected and
    // ordered here, its team's the HUD, the alerts and the voices follow.
    // Presentation only (the match's state never reads it), so every peer
    // of an online match plays the same match, each from its own seat:
    // setting it is all a peer does to sit down (docs/NETCODE.md).
    int localSeat() const { return localSeat_; }
    sim::PlayerId localTeam() const { return seats_.empty() ? 0 : seats_[static_cast<size_t>(localSeat_)].team; }
    void setLocalSeat(Battle& b, int seat);
    // Everything every seat did, tick by tick (docs/NETCODE.md).
    const sim::InputLog& log() const { return log_; }
    const sim::SeatRoster& roster() const { return roster_; }
    // Plays the match from a log instead of the local player and the
    // computer: a replay (and the determinism tests).
    void replay(const sim::InputLog& log) {
        feed_ = log;
        replaying_ = true;
    }
    // The seat a squad belongs to (kNoSeat: none).
    int seatOfSquad(size_t squad) const { return squad < squadSeat_.size() ? squadSeat_[squad] : sim::kNoSeat; }

protected:
    // The tick's inputs: the local seat's (`orders` and the HUD's actions),
    // the computer seats' (think, every kThinkTicks), logged, merged into
    // `orders` and their actions applied, in seat order.
    void gather(Battle& b, std::vector<sim::Command>& orders);
    // The computer seats' turn: orders through Battle's ai* calls, actions through computerAct.
    virtual void think(Battle& b) = 0;
    virtual void applyAction(Battle& b, int seat, const sim::MatchAction& a) = 0;
    void computerAct(int seat, const sim::MatchAction& a) { computerActions_.push_back({seat, a}); }
    // A squad raised for a seat (kNoSeat for none): its soldiers are that seat's.
    int raise(Battle& b, int seat, const std::string& name, sim::PlayerId team, sim::UnitType type, int count, V3 at,
              V3 facing, int rank = 0);
    void hashSeats(sim::StateHasher& h) const;
    // The seat to sit at: `wanted` when someone plays it, else the first a
    // person plays (else the first).
    int seatFor(int wanted) const;
    // A match of `teams` teams: the seats as asked (none asked, all empty: seat t plays team t, the first a person, the
    // rest the computer), the computer sitting in for a team nobody took, and the local seat (seatFor).
    void seatTeams(Battle& b, int teams, const std::array<TeamSeat, sim::kMaxSeats>& asked, int localSeat);
    // Each seat of `team` buys its share of `budget` (the first seat the odd points; the local person's own picks
    // when he made some, else matchArmy: `alike`, every team's first seat the same army, its second the next, ...; else
    // each team's a little different) and forms up before `at`, facing along `in` (flat, unit): three squads abreast,
    // rank on rank. The squads raised, in order, with what each is.
    struct Raised {
        int squad = 0;
        sim::UnitType type = sim::UnitType::Warrior;
        int nth = 0;  // its place in the team's ranks
    };
    // `hand` -1 lays the ranks out right to left: a team whose start is another's mirror image stands as its mirror image.
    std::vector<Raised> raiseTeam(Battle& b, int team, const sim::Vec3& at, const sim::Vec3& in, int budget,
                                  const std::vector<uint8_t>& localArmy, bool alike, int hand = 1);

    std::vector<sim::Seat> seats_;
    int localSeat_ = 0;
    sim::SeatRoster roster_;
    std::vector<int8_t> squadSeat_;  // by squad index

private:
    sim::InputLog log_, feed_;
    bool replaying_ = false;
    std::vector<std::pair<int, sim::MatchAction>> computerActions_;
};

}  // namespace illyria::game
