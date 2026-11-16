// The tactics lab: small battles by named scenario (docs/BALANCE.md, "The tactics lab").
//
// One table, two consumers. A scenario is data: two sides of squads (a type, a count, a formation, where it stands, what
// it is ordered to do), a ground (flat unless it brings its own) and what it shows. The headless runner
// (tools/tactics_lab.cpp, illyria_tacticslab) fights each one over N seeds both ways round and writes a CSV row a fight;
// the game can start the same scenario in a Battle's world from a seed, with either side under these orders or under a
// human (Fight, below). Nothing here draws.
//
// The orders are the player's own: the formation shapes are formationLayout's, a march is planned and paced as
// Battle::planFormation and Battle::sendMarch do it, an attack is Battle::orderAttackUnit's.
//
// Adding scenarios: a file game/src/lab/<name>.cpp that defines
//     namespace illyria::game::lab { void add_<name>(Lab& l) { Group& g = l.group("hill-6", "High ground, 6 v 6", "..."); ... } }
// is found by game/CMakeLists.txt and called by table(): no other file is touched.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/sim/made_ground.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::game::lab {

// What a squad is told, and when:
//   Stand    nothing: men with no order go for a foe they see and to a friend's help (the support stance)
//   Hold     the hold stance: they keep their places and strike only what comes to them
//   Attack   a click on a foe (Battle::orderAttackUnit): beyond 60 m a march in formation at his place and then after him;
//            nearer, every man after him at his own pace
//   Advance  a march in formation to a place (Battle::moveGroup), fighting whom they meet on the way; `force`: deaf to them
//   Reform   a formation key (Battle::setFormation): they form `form` where they stand, keeping their front
struct Step {
    // Contact: the first blow of the fight, by anyone. Done: the step before it is over (its march arrived, its quarry down:
    // no man of the squad marching, hunting or striking).
    enum class When : uint8_t { Start, Contact, Time, Done };
    enum class Do : uint8_t { Stand, Hold, Attack, Advance, Reform };
    When when = When::Start;
    double after = 0;    // seconds after `when`
    Do what = Do::Stand;
    int foe = -1;        // Attack: the foe's squad (its place in his side's list); -1: the nearest
    // Advance: where to, and the front there. In the side's own frame when `own` (x to its right along its line, y toward
    // the foe from its line); else from the middle of the foe's squad `foe` (the nearest when -1) in that squad's frame
    // (x to its right, y to its front): {0, -8} is eight metres behind it, {10, 0} off its right-hand end.
    bool own = true;
    double x = 0, y = 0;
    double turn = 0;     // the front there, degrees from the side's own forward (anticlockwise seen from above)
    bool force = false;
    bool keepFormation = true;  // (false with `form`: re-form as they go)
    Formation form = Formation::Line;  // Reform: the formation to take
    // The last of a squad's steps, given again every `again` seconds while the squad stands idle with a foe still on the
    // field (0: never): the player who orders his men on when they stop.
    double again = 0;
};

struct SquadSpec {
    sim::UnitType type = sim::UnitType::LightInfantry;
    int n = 6;
    Formation form = Formation::Line;
    double x = 0, y = 0;  // its middle in the side's frame: x to the right along the line, y forward of the line (back: negative)
    double turn = 0;      // its front, degrees from the side's forward
    std::vector<Step> steps;
};

struct SideSpec {
    std::string label;  // what this side is, in a word or three (the CSV's side_a / side_b; a player reads it as is)
    std::vector<SquadSpec> squads;
};

// The ground and where on it the fight is set: the middle between the two lines and the way from A's line to B's.
struct Field {
    sim::WorldConfig config;  // (the seed is set by whoever makes the world: Fight::config)
    double cx = 0, cy = 0;
    double ax = 1, ay = 0;    // unit length
    bool mirror = true;       // A takes each end in turn by the seed (open level ground); false: A always at the near end
};

struct Scenario {
    std::string name;   // short and literal: "Line v Wedge"
    std::string shows;  // what it shows, in a line a player can read as is (six words or fewer where it can be)
    std::string note;   // how it is set up, for the report
    // What the fight should show, for the report's tick or cross: "a>=65" / "b>=70" (that side's share of all fights, a draw
    // counted for neither), "even" (each side 43 to 57%), or nothing claimed.
    std::string expect;
    SideSpec a, b;
    double apart = 30;  // metres between the two sides' lines at the start
    int secs = 150;     // undecided by then: a draw
    // The ground, as data (sim::MadeGround: boxes of wood, mud or water and slopes, in metres from its middle; nothing: flat
    // open grass), and where along its x the middle between the two lines lies (metres from the ground's middle). On made
    // ground side A always stands at the near end (the ground is not the same from both ends).
    sim::MadeGround ground;
    double middle = 0;
    // Any other field (a region of the game's own): it outranks `ground`.
    std::function<Field(uint64_t seed)> field;
};

struct Group {
    std::string name, title, note;
    bool matrix = false;  // side_a against side_b is a grid (formation against formation): the report draws it as one
    std::vector<Scenario> scenarios;
    Scenario& add(Scenario s) {
        scenarios.push_back(std::move(s));
        return scenarios.back();
    }
};

struct Lab {
    std::deque<Group> groups;  // (a deque: a group handed out stays where it is as others are added)
    Group& group(const std::string& name, const std::string& title, const std::string& note = {}, bool matrix = false);
    const Scenario* find(const std::string& group, const std::string& scenario) const;
};

// The one table: every group of every game/src/lab/*.cpp.
const Lab& table();
// Whether every type a scenario fields is in the game (units.h unitAvailable): no flier while fliers are out. The menu's
// drills are only of these (drills()), and the runner fights only these unless a group or scenario is named to it; the
// table keeps the rest (the slopes' wings) for when they are back, or to be measured by name.
bool offered(const Scenario& sc);

// Shorthands.
SquadSpec squad(sim::UnitType type, int n, Formation form, double x = 0, double y = 0, std::vector<Step> steps = {}, double turn = 0);
SideSpec side(std::string label, std::vector<SquadSpec> squads);
Step attack(int foe = -1, Step::When when = Step::When::Start, double after = 0);  // (given again when they stop)
Step hold();
Step stand();
// A march to a place of the side's own frame.
Step advance(double x, double y, double turn = 0, Step::When when = Step::When::Start, double after = 0, bool force = false);
// A march to a place reckoned from a squad of the foe's (see Step).
Step advanceOn(int foe, double x, double y, double turn = 0, Step::When when = Step::When::Start, double after = 0, bool force = false);
// A formation key: form `form` where they stand.
Step reform(Formation form, Step::When when = Step::When::Start, double after = 0);
// The march on the foe: in formation at the middle of his nearest squad, fighting whom they meet, given again when they stop.
Step marchOn();
const char* formationWord(Formation f);

struct Result {
    char winner = 'd';  // 'a', 'b', or 'd' a draw
    int aStart = 0, aLeft = 0, bStart = 0, bLeft = 0;  // left: alive and not broken at the end
    double seconds = 0;
    // The first blow (s; -1 never), the share of each side's standing men in a melee (sampled five times a second for the
    // first 20 s of it), how far its men were from their places in the formation when the lines met (RMS, metres) and
    // for how long after that they kept it (within kShapeLost), and the share of the blows landed on each side that
    // came in at a flank or a back.
    double contact = -1, aStriking = 0, bStriking = 0, aShapeM = 0, bShapeM = 0, aShapeS = 0, bShapeS = 0, aAside = 0, bAside = 0;
};

inline constexpr double kShapeLost = 1.5;  // metres RMS from their places: the formation no longer reads
// A fight is called when no blow has been struck (and no bow drawn) for this long after it began, and at the clock: then a
// side with kSpentPct of its men or fewer still standing unbroken has lost to one with more (the game's own word for a
// host that is spent); two sides both spent, or neither, are a draw.
inline constexpr int kQuietTicks = 20 * sim::kTicksPerSecond, kSpentPct = 30;

// One scenario under way in a world. The caller owns the world and steps it:
//     sim::World w(Fight::config(sc, seed));
//     Fight f(sc, w, seed, swapped, human);      // sets the men out
//     while (!f.over()) { cmds = f.orders(); (add the human's own) w.step(cmds); f.stepped(); }
//     f.result();
// `swapped`: side A is player 1 (raised second) instead of player 0. `human`: the side (0 A, 1 B) that takes no orders
// from the scenario (a player gives them); -1, both sides are under the scenario's orders.
// Where a fight is set on ground that is not of its own making (a battle's field, with the scenario's ground laid over its
// middle: mode_lab.h): the middle of that ground, and the way from side A's end to side B's. A stands at the near end.
struct Placement {
    double cx = 0, cy = 0;
    double ax = 1, ay = 0;  // unit length
};

class Fight {
public:
    static sim::WorldConfig config(const Scenario& sc, uint64_t seed);
    Fight(const Scenario& sc, sim::World& world, uint64_t seed, bool swapped = false, int human = -1, const Placement* at = nullptr);

    // The orders due this tick for the sides under orders: once before each World::step.
    std::vector<sim::Command> orders();
    // Once after each World::step: the count of blows, the first contact, the shape kept.
    void stepped();
    // One side has no man standing (dead or broken), no blow has been struck for kQuietTicks, or the scenario's time is up.
    bool over() const;
    Result result() const;

    struct Squad {
        const SquadSpec* spec = nullptr;
        int side = 0;                    // 0 A, 1 B
        sim::PlayerId owner = 0;
        uint32_t number = 0;             // World::setSquad's
        Formation form = Formation::Line;
        double fx = 1, fy = 0;           // the way it was set out or last marched
        std::vector<sim::EntityId> men;  // all of them, as raised
        std::vector<std::pair<double, double>> offset;  // each man's place from the squad's middle, as last set out or ordered
        size_t step = 0;                 // the next of spec->steps
        int issued = 0;                  // the tick the last was given
    };
    const std::vector<Squad>& squads(int side) const { return squads_[side]; }
    sim::PlayerId player(int side) const { return owners_[side]; }
    int left(int side) const;  // men standing
    int tick() const { return tick_; }

private:
    sim::World& w_;
    int human_;
    sim::PlayerId owners_[2];
    double base_[2][2], fwd_[2][2];  // each side's frame: the middle of its line, and its forward
    std::vector<Squad> squads_[2];
    int tick_ = 0, ticks_ = 0, contact_ = -1, lastBlow_ = -1, strikeSamples_ = 0;
    double striking_[2] = {}, shapeAt_[2] = {-1, -1}, shapeHeld_[2] = {-1, -1};
    int blows_[2] = {}, aside_[2] = {};
    int start_[2] = {};

    bool idle(const Squad& s) const;
    double shapeError(int side) const;
};

// --- The drills: the scenarios a player is offered (the title menu's Tactics Lab; game/src/lab_drills.cpp) ---

// One of them: a scenario of the table, the side he commands, and what he is shown. In the order they are listed, from
// simple to hard. `choose`: the lesson is his choice of formation, made before the clock starts (his men stand in a wrong
// one). `ref`: the scenario and side whose measured results his own is set beside (the right way played by the scenario's
// own orders); the drill's own scenario and side when none is named.
struct Drill {
    std::string group, scenario;
    std::string name;   // on the list: short and literal
    std::string shows;  // the lesson, in a line
    std::string brief;  // what he is to do, in a line
    int side = 0;       // 0 A, 1 B
    bool choose = false;
    std::string refGroup, refScenario;
    int refSide = 0;
};
const std::vector<Drill>& drills();
// A side of a scenario in words a player can read: its label, or where that is only a formation's name, its men, their
// kind and the formation ("6 light infantry, wedge").
std::string sideWords(const Scenario& sc, int side);

// What the runner measured for a scenario (illyria_tacticslab --spread writes game/src/lab_spread.inc: 40 seeds, both
// seats): the fights, who won them, the quartiles of side A's margin in men (A's standing less B's at the end), each
// side's median men left and the median time. Null: not measured.
struct Spread {
    const char* group;
    const char* scenario;
    int fights, a, b, draws;
    int q1, q2, q3;
    int aLeft, bLeft, secs;
};
const Spread* spreadOf(const std::string& group, const std::string& scenario);

// One fight, headless, in a world of its own. `watch`, if given, is shown the world after every tick (side A's player
// number with it): a trace, a picture, a count of one's own.
Result fight(const Scenario& sc, uint64_t seed, bool swapped, const std::function<void(const sim::World&, int tick, sim::PlayerId a)>& watch = {});

}  // namespace illyria::game::lab
