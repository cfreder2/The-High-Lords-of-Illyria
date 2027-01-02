#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "illyria/game/battle_capture.h"
#include "illyria/game/camera.h"
#include "illyria/game/gmath.h"
#include "illyria/game/path_lines.h"
#include "illyria/game/sfx.h"
#include "illyria/game/voice.h"
#include "illyria/sim/made_ground.h"
#include "illyria/sim/conquest.h"
#include "illyria/sim/continent.h"
#include "illyria/sim/mode_rules.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::game {


class BattleMode;  // mode.h

// How a squad arranges itself, as in Myth: each soldier keeps his place as
// the squad marches, and the whole squad moves at its slowest member's pace
// (slower still in the tight formations: see formationPace).
//   Line        one rank, everyone abreast (turned, it is a column)
//   DoubleLine  two ranks: the shield wall
//   Box         a hollow square, a man at each corner, every side facing
//               out: nothing takes it in the flank
//   Wedge       one at the point, two behind, three behind them
//   Loose       a wide, ragged skirmish line: missile troops, out of reach
//               of one stray blast
//   Encircle    a wide crescent around the point, everyone facing outward
//   Vee         a V, the point at the back and the arms reaching forward:
//               whatever comes at the point is taken in both flanks
//   Crescent    a bow bent toward the enemy, the middle at the back and the
//               horns forward: he is taken round both sides; bowmen behind
//   Circle      a ring, everyone facing out, bowmen and the like inside it
enum class Formation : uint8_t { Line, DoubleLine, Box, Wedge, Loose, Encircle, Vee, Crescent, Circle };
constexpr int kFormationCount = 9;
constexpr Formation kFormationOrder[kFormationCount] = {Formation::Line,  Formation::DoubleLine, Formation::Box,  Formation::Wedge,
                                                        Formation::Loose, Formation::Encircle,   Formation::Vee,  Formation::Crescent, Formation::Circle};
// What the player is offered (the buttons, the desktop keys shift + 1-8, the cycle key): the eight that have a purpose. Encircle is not among them: it
// lost every melee and did no better than a line round a giant (docs/BALANCE.md, "The tactics lab"). Its place in the
// enum, its shape and its rules stay, so that saves, replays and a squad already in it are as they were.
constexpr int kPickerCount = 8;
constexpr Formation kPickerOrder[kPickerCount] = {Formation::Line, Formation::DoubleLine, Formation::Box, Formation::Wedge, Formation::Loose, Formation::Vee,
                                                    Formation::Crescent, Formation::Circle};
const char* formationName(Formation f);
// What it is for, in six words or fewer, as the tactics lab proves it (docs/BALANCE.md, "The tactics lab").
const char* formationPurpose(Formation f);
// The world's name for it (sim::FormationKind has one more, None, first).
constexpr sim::FormationKind simFormation(Formation f) { return static_cast<sim::FormationKind>(static_cast<int>(f) + 1); }
// The picker's last entry, after the formations: the selection as it stands
// (Battle::keepShape), its own arrangement kept as it moves.
constexpr int kKeepShapeId = kFormationCount;
constexpr const char* kKeepShapeName = "";
// A place in a formation, relative to its centre (x to the right, y forward),
// and the way to face there (forward is {0, 1}).
struct FormationSlot {
    V3 pos;
    V3 face{0, 1, 0};
};
// `spacing` is the gap between neighbours, from the biggest soldier's size
// (formationSpacing); the loose formations open it wider.
std::vector<FormationSlot> formationLayout(Formation f, int count, float spacing);
std::vector<V3> formationSlots(Formation f, int count, float spacing);
// Marching pace in this formation, as a share of the slowest member's: the
// tight ones (Box, the lines) a little slower than the loose ones.
float formationPace(Formation f);
// The gap a formation of this soldier keeps between neighbours.
float formationSpacing(sim::UnitType type);
// What a squad of this type forms by default (the computer's choice too):
// lines for foot, a checkerboard for missile troops, a wedge for horse.
Formation defaultFormation(sim::UnitType type);

// What a squad's banner shows, as in Warlords: one strength from 1 to 9,
// the soldiers' rank (chevrons), a hero's level and the blessings carried.
struct Standing {
    int strength = 1;
    int rank = 0;       // soldiers: 0 recruit .. 3 elite (the survivors' average)
    int level = 0;      // heroes: 1..9; 0 for other squads
    int blessings = 0;
    int kills = 0;
    int broken = 0;     // soldiers routed (fleeing, deaf to orders)
    int battles = 0;    // the fights it has been in before this one (a Conquest's squad, a march's): its history
};

struct Squad {
    std::string name;
    sim::PlayerId owner;
    sim::UnitType type;
    std::vector<sim::EntityId> members;
    Formation formation = Formation::DoubleLine;
    mutable V3 facing{1, 0, 0};  // the way it last marched (presentation of orders, not sim state)
    // A garrison holds its town and never marches out: its gate's keepers (World::keepGates) give it its stations
    // (archers on the walls, foot behind the doors), and it meets whoever comes in.
    bool garrison = false;
    // Where it was last sent (the computer re-plans a chase only when that moves enough).
    mutable V3 goal{};
    mutable bool hasGoal = false;
    // In Conquest (battle_conquest.cpp) a squad is an army of a stack: its men are `members`, and what its card shows
    // that no unit holds is told by the army (`told`, `arms`, `rare`, `command`, `hired`).
    uint32_t army = 0, stack = 0;
    int total = 0;  // the squad's full size (0: its members)
    bool told = false;
    Standing standing{};
    std::string arms{};  // a hero's artifacts
    bool rare = false, hired = false;
    int command = 0;
    // Raised with the fire option (sim units.h fireOption): its riders carry a Molotov each, its archers five fire arrows.
    // A plain squad of the same type carries none, and its card shows none.
    bool fire = false;
};

// Which battle to fight.
enum class Scenario {
    Ford,      // Oakhaven Ford: two hosts on fair ground either side of the Aldwater, a bare pole on the isle in the ford (battle_isle.cpp)
    Siege,     // a neutral town near Oakhaven, held by its own small garrison
    Capital,   // the nearest capital: a castle of two doors and an inner bailey
    Field,     // open ground (the first hill the continent offers): two armies and nothing between them
    Mode,      // a match: Horde or capture the flag (mode.h), on a field it fills itself
};

// A squad bought: `squads` squads of `type`, as many men each as the Conquest raises (Conquest::squadSize) at its price.
// `fire`: each with the fire option, at its price more (Conquest::firePrice; only light cavalry and archers take it).
struct Buy {
    sim::UnitType type;
    int squads;
    bool fire = false;
};

// A squad carried from an earlier battle (the March, march.h): its name, kind and full strength, and every man left of it
// as he stands. `hp` is thousandths of his full health; `slot` his place among the squad's men when the battle began
// (Battle::carried tells it, so that whoever keeps the roster knows which man this is).
struct CarriedMan {
    int hp = 1000, rank = 0, kills = 0, slot = 0;
    // What he still carries of his satchels and his store of missiles (-1: his full load): nothing is made in a battle,
    // and what was spent in the last is still spent in the next (sim::World::restoreLoad).
    int satchels = -1, ammo = -1;
    int arrows = -1;  // his fire arrows left (an archer of a squad with the fire option; -1: his full load)
    bool afoot = false;  // a rider who has lost his mount: he fights on foot from now on
};
struct CarriedSquad {
    std::string name;
    sim::UnitType type = sim::UnitType::LightInfantry;
    int full = 0;
    std::vector<CarriedMan> men;
    bool fire = false;  // the squad has the fire option
    int comesAt = 0;    // the other side's (SkirmishSetup::foeRoster): the second of the battle at which it sets out
};

// A skirmish as the Skirmish screen sets it up: a Conquest with a fence, so its army is bought at the Conquest's prices from a
// gold budget and the computer plays as a lord does (AiSkill). `budget` 0 is the classic muster of the Ford and the village
// siege (the armies the first builds were made with); every other map, and any budget, buys. The Ford's classic hosts are
// not alike, so a Skirmish started at the Ford always buys (kFordPurse a side when no purse is named).
struct SkirmishSetup {
    // The computer plays Easy: a smaller purse (kEasyPursePct of the player's), and it comes late and piecemeal (Battle::runEnemyAi, aiFight).
    bool easy = false;
    // The computer plays Hard: a larger purse in the open (Battle::kOpenHardPursePct), a shorter wait before it goes in, and it answers its own calls for help.
    bool hard = false;
    int budget = 0;
    std::vector<Buy> army;  // what the player bought (empty: bought for him from the budget)
    bool defend = false;    // a siege: hold the castle against the other side's army instead of storming it
    // The March: the player's army is these squads as they stand (its lord among them), not one bought; and the other
    // side raises this much gold (0: as much as the player's purse).
    std::vector<CarriedSquad> roster;
    int foePurse = 0;
    // A siege the player lays must take the town within this many seconds of the clock's start, or it is lost (0: no
    // limit, as a plain skirmish). The March sets it: a besieger who does nothing does not sit before the walls for ever.
    int siegeSeconds = 0;
    // Fought on one of the battlefields with set pieces (arena.h: 1 .. kArenaCount; 0: the scenario's own ground). Field only.
    int arena = 0;
    // A siege's town without its timber works (sim::WorldConfig::noWorks): for measuring what they are worth. No screen sets it.
    bool bareWalls = false;
    // A battle of few men (sim::WorldConfig::fewMen): each has a name, and is told when he falls. `foeRoster`: the other
    // side's squads as they stand, coming in waves (CarriedSquad::comesAt); at the Ford only.
    bool few = false;
    std::vector<CarriedSquad> foeRoster;
    // The Long Walk: a siege's town by its name on the map (none: siegeTown), and the other side the Darkness's: the men it
    // has taken, without fear, and the dead (darkArmy), raised with the same purse.
    std::string town;
    bool dark = false;
    // ... and which of the twins is held in the town's heart. The boy's keep has an end of its own (battle_finale.cpp).
    enum class Captive : uint8_t { None, Girl, Boy } captive = Captive::None;
    // ... and which of the walk's battles it is (March::stage; below 0: none): where its road goes on to, once it is won.
    int walkStage = -1;
};
inline constexpr int kFordPurse = 300;
// The types a skirmish may buy: what a Conquest city trains (Conquest::trainable).
std::vector<sim::UnitType> skirmishTypes();
// Gold for an army at the Conquest's prices (a squad with the fire option: the plain squad's and the option's).
int armyCost(const std::vector<Buy>& army);

// An army bought for `budget` gold: a mix of foot, bowmen, horse and (with `engines`) catapults, as a lord raises one.
inline constexpr int kFieldEngines = 8, kSiegeEngines = 4;
// `fire`: what the buyer expects fire to be for (sim::FireUse; None: a plain army, as a player's is until he asks). With a
// use, the computer's own judgement (sim::Conquest::wantsFire, the Conquest lords' too) raises a squad of the mix with the
// option: a besieger with timber to burn his archers, the keeper of a fortified place a squad of light horse (which he
// raises for it if the mix has none).
std::vector<Buy> buyArmy(int budget, bool engines, int every = kFieldEngines, int most = 99, sim::FireUse fire = sim::FireUse::None);

// A battle fought from the conquest: the armies of each side, as they stand.
const sim::Continent::City& siegeTown(const sim::Continent& c);
const sim::Continent::City* townNamed(const sim::Continent& c, const std::string& name);
// The Darkness's host for `budget` gold: corrupted foot, bowmen and beasts with the dead among them, and no horse.
std::vector<Buy> darkArmy(int budget, bool engines, int every, int most);
// The capital nearest Oakhaven Ford, for a siege of two doors.
const sim::Continent::City& capitalTown(const sim::Continent& c);

// What a squad does on the battlefield, for orders, the AI and HUD icons.
// Scouts (the hyena-folk) are let loose to raid (sim Command::Raid,
// world_scavenge.cpp): the computer brings its packs near the foe and lets
// them loose (Battle::aiRaid); the player does with T or the Raid button.
enum class Role { Melee, Ranged, Bomber, Caster, Healer, Flier, Siege, Scout };
Role roleOf(sim::UnitType type);

// A big army ordered into a rank formation (Line, Double line, Loose) or kept
// as it stands when that is one long rank forms a block instead, as in Myth:
// the front is capped by blockFrontage (men a rank, scaling with the square
// root of the army), the rest in ranks behind. By post: foot in front, the
// horse on the flanks of the front, heroes in the middle behind the foot,
// then missile troops and casters, and the engines last.
enum class Post { Foot, Cavalry, Hero, Rear, Siege };
Post postOf(sim::UnitType type);
// The most men abreast in the block of `count` men.
int blockFrontage(int count);
// Where `types[i]` stands in the block (x right, y forward, centred), as in
// formationLayout; the places of one post are interchangeable, so which man
// takes which is for the caller (Battle::planBlock) to decide.
// `front`: men abreast of the whole front, the horse on the wings included (0: blockFrontage); kept between 8 and the army.
std::vector<FormationSlot> blockLayout(const std::vector<sim::UnitType>& types, int front = 0);
// The men abreast a facing drag of `metres` makes (0 when too short to mean a width: the usual block).
int dragFrontage(float metres);

// Decals derived only from simulation events, so every peer accumulates the
// same ones (docs/GAME_DESIGN.md §5.5).
struct GroundMark {
    // Furrow: a stretch of the track a rolling boulder scuffs through the grass (yaw: the way it went).
    enum class Kind : uint8_t { Blood, Crater, Dust, Furrow };
    Kind kind;
    V3 pos;
    float yaw;
    float size;
    uint32_t tick;
    uint32_t seed;
    bool dark = false;  // blood: of one of the Darkness's men, all but black
};

// What the water shows (battle_water.cpp), read by its shader: a ring spreading on the surface from where something
// went in or waded (`born` in game seconds, `size` 0.2 a foot or an arrow .. 2.6 a catapult's stone), and a cloud of
// blood in it, carried and thinned by the current. Cosmetic, like the particles.
struct WaterRing {
    V3 pos;
    float born;
    float size;
};
struct WaterDye {
    V3 pos;
    float amount;  // 1: a man's death
    float radius;  // metres, growing
    float age;     // seconds
    float strength() const;  // what is left of it
    static float life();     // seconds until it is gone
};

// Purely cosmetic, per client: fire, smoke, sparks, dirt, healing light, the water's spray, steam; and what burns
// (battle_fire.cpp): a tongue of flame standing where it was lit (`size` its width, it is 2.6 as tall), an ember going up,
// soot, a blast's ball of fire that turns to smoke, earth thrown up (and the pale dust a shock kicks up), and the
// heavy smoke of a tree alight, which goes up in a column and leans with the air. The numbers are the particle
// shader's (shaders.h).
// Where a burnt tree's trunk is at `ticks` (the frame's time, in ticks with its fraction), from the simulation's record of
// its fall (sim::SceneryFire: it tips from its foot, slowly then fast, comes to rest on the land or what it leans on, and
// may roll down a steep slope): the line of its underside from foot to top, how far it has turned about its own length
// as it rolled (radians), and its thickness. False while it stands (battle_fire.cpp; drawn by renderer_fire.cpp).
struct TrunkPose {
    V3 foot, top;
    float spin = 0, girth = 0.3f;
    bool moving = false;  // still coming down, or rolling
};
bool trunkPose(const sim::SceneryFire& s, const sim::Obstacle& o, float ticks, TrunkPose& out);

// How far out from a blessed town's heart its frost has broken, so many ticks on (battle_thaw.cpp).
float thawReach(uint32_t ticks);

struct Particle {
    enum class Kind : uint8_t { Fire, Smoke, Spark, Dirt, Heal, Flash, Spray, Steam, Flame, Ember, Soot, Blast, Earth, Plume, Blood, Shock };
    Kind kind;
    V3 pos;
    V3 vel;
    float age;   // seconds; below zero it is still to come: it waits where it is, unseen (a fragment's trail is laid at once)
    float life;
    float size;
    float seed;  // 0..1, its own shape (a flash below zero: a fire's, warm)
};

// The light a blast throws on the men, the ground and the water about it for a moment (Renderer::uploadFire's lamps).
struct BlastLight {
    V3 pos;
    float reach;  // metres, at its brightest
    float age, life;
    float reachNow() const { return reach * (1.0f - age / life) * (1.0f - 0.35f * age / life); }
};

// A grid of continent samples in battle-local coordinates, for drawing beyond
// the battlefield and for the camera: the whole continent every 16 m (as fine
// as its baked relief, since the map shrank to a third), and a ring every 16 m
// around the battlefield.
struct FarGrid {
    static constexpr float kCell = 16.0f;
    float cell = kCell;
    int nx = 0, ny = 0;
    V3 min;                       // local coordinates of sample (0, 0)
    std::vector<float> height;    // ground, or the water surface where wet
    std::vector<uint8_t> ground;  // sim::Ground
    std::vector<float> depth;     // water depth where wet, else 0
    float heightAt(float x, float y) const;
    bool contains(float x, float y) const {
        return x >= min.x && y >= min.y && x <= min.x + cell * static_cast<float>(nx - 1) && y <= min.y + cell * static_cast<float>(ny - 1);
    }
    // Samples the continent over [min, min + cell * (n - 1)].
    void fill(const sim::Continent& c, const V3& origin, V3 localMin, int nxIn, int nyIn, float cellIn);
    // The same a few rows at a time: reset, then fill rows [j0, j1).
    void reset(V3 localMin, int nxIn, int nyIn, float cellIn);
    void fillRows(const sim::Continent& c, const V3& origin, int j0, int j1);
};

// One playable battle: owns the deterministic world, turns player input into
// commands, drives the enemy, and keeps presentation state (interpolation,
// ground marks, particles) for the renderer.
class Battle {
public:
    static constexpr sim::PlayerId kPlayer = 0;
    static constexpr sim::PlayerId kEnemy = 1;
    static constexpr uint64_t kRegionSeed = 20261027;
    static constexpr int32_t kTerrainCells = 256;
    static constexpr float kCellSize = 4.0f;
    static constexpr float kWorldSize = kTerrainCells * kCellSize;
    static constexpr uint32_t kMaxRemains = 30000;
    static constexpr size_t kMaxGroundMarks = 30000;
    // Conquest: beyond this from the men (metres) an order is not the world's (no fight is there to be ordered), it is a
    // march of their squads (battle_conquest.cpp).
    static constexpr float kLocalReachM = 200.0f;
    // A siege's besiegers set their engines up this far before a door (inside their 90 m throw less its margin, and the
    // 84 m at which they begin on a gate unbidden), and a camp before a side wall this far from it (the 72 m at which they
    // shell the walks). (132 m and 112 m when an engine threw 150 m: out of every bow's reach. At these the crews stand
    // under the bows of the door's watchtowers and of the walks.)
    static constexpr float kBatteryM = 78.0f, kFlankM = 66.0f;
    // The besiegers break off when this share (percent) of their fighting men, or fewer, still stand unbroken.
    static constexpr int kSpentPct = 30;
    // A siege's besiegers buy with this share (percent) of the keepers' purse; before a place with outworks (a capital's
    // palisade, abatis, watchtowers, barricades and tower engines, and iron-bound doors: Continent::planOutworks) this.
    static constexpr int kSiegeOddsPct = 150, kFortifiedOddsPct = 175;
    // A skirmish's siege that the player lays on Normal or Hard: this before any place, so that everyone sent in by one order
    // seldom carries it (docs/BALANCE.md, "One order still storms a place"). Not a purse that is named (the March's).
    static constexpr int kPlayerSiegeOddsPct = 125;
    static constexpr float kWallReachM = 112.0f;  // an engine left to itself comes up to the walks' men from this far (World::creepToWall: the 72 m it throws of itself, and 40 more; 160 when it threw 150 m)
    static constexpr float kStormWeakM = 150.0f;   // ... and a door counts this much nearer for the share of its strength it has lost
    static constexpr float kStormStageM = 110.0f;  // a computer's squad going in by a door it did not camp before forms up this far out from it first (aiStorm)
    static constexpr float kSiegeScope = 250.0f;  // the engines of a computer side take the gates this near them (aimEngines): one siege at a time
    static constexpr float kEngageMetres = 25.0f;  // farther than this from a squad to engage, they go up to it together
    static constexpr float kGatherMetres = 60.0f;  // an attack on a foe farther than this is a march together first
    static constexpr size_t kMaxParticles = 6000;
    static constexpr size_t kMaxWaterRings = 256, kMaxWaterDye = 40;

    explicit Battle(uint64_t seed, Scenario scenario = Scenario::Ford, const SkirmishSetup& setup = {});
    // An empty field for a match (Scenario::Mode): the mode raises the armies.
    // `continent` may be one already built (it is the same for every battle).
    // With `farReachM`, only the continent within that many metres of the
    // field is loaded for the horizon (a match's camera never leaves its
    // field, setZone), else all of it.
    Battle(uint64_t seed, const sim::Vec3& centre, std::shared_ptr<const sim::Continent> continent = {},
           float farReachM = 0);
    // The same, for a set piece (the tactics lab: mode_lab.h): `ground` is laid over the middle of the field
    // (sim::laidGround: level but for its slopes, bare but for its patches) and there is no wind, as where it was measured.
    Battle(uint64_t seed, const sim::Vec3& centre, std::shared_ptr<const sim::Continent> continent, float farReachM,
           const sim::MadeGround& ground);
    // The same, for a match's site (King of the Hill: mode_koth.h): `site` is laid round the middle of the field
    // (sim::siteGround; one of no radius lays nothing), its walls and bridges are drawn with it (siteWallsFrom,
    // siteDecksFrom), and there is no wind (no start shoots down it).
    Battle(uint64_t seed, const sim::Vec3& centre, std::shared_ptr<const sim::Continent> continent, float farReachM,
           const sim::SiteGround& site);
    // The walls and the decks a site laid (the region's last ones, from these indices; none without a site).
    size_t siteWallsFrom() const { return siteWallsFrom_; }
    size_t siteDecksFrom() const { return siteDecksFrom_; }
    // On the site's ground or its margin (battle metres): the continent's bridges and ruins there are not drawn, the
    // site's own ground is.
    float siteReach() const { return siteReach_; }  // (its radius and margin, metres from the middle; 0 without a site)
    bool onLaidGround() const { return laidHalf_ > 0; }  // fought on a set piece's own levelled ground (the Tactics Lab), not on the land as it is
    bool siteCovers(float x, float y) const {
        const float dx = x - kWorldSize / 2, dy = y - kWorldSize / 2;
        if (laidHalf_ > 0) return std::fabs(dx) < laidHalf_ && std::fabs(dy) < laidHalf_;  // (a square: what stands past its sides is still there)
        return siteReach_ > 0 && dx * dx + dy * dy < siteReach_ * siteReach_;
    }
    ~Battle();
    // For a conquest battle: what became of every army.
    Scenario scenario() const { return scenario_; }
    // A siege the player keeps the walls of (SkirmishSetup::defend).
    bool defending() const { return defend_; }
    // The computer's siege has been given up (its host is spent): the keepers have won.
    bool besiegersBrokeOff() const { return brokeOff_; }
    // The player's siege has run out of its time (SkirmishSetup::siegeSeconds), and the seconds it has left (-1: no limit).
    bool siegeTimedOut() const { return siegeLimit_ != 0 && !capture_.taken() && world_->tick() >= siegeLimit_; }
    int siegeSecondsLeft() const { return siegeLimit_ == 0 ? -1 : siegeLimit_ > world_->tick() ? static_cast<int>((siegeLimit_ - world_->tick() + sim::kTicksPerSecond - 1) / sim::kTicksPerSecond) : 0; }
    // A siege's view, for the camera: the point to look at (between the castle and the armies that come to its doors), how far
    // off to stand to hold the whole wall and every besieging squad, and the way out of the first (the road's) door. False when the
    // battle is no siege.
    bool siegeFocus(V3& at, float& distance, V3& out) const;
    // Who the player is fighting, for the HUD.
    const std::string& foeName() const { return foeName_; }
    bool darkFoe() const { return darkFoe_; }

    // Runs as many fixed ticks as `seconds` of wall time covers (times the game speed), at most kMaxTicksPerFrame, and
    // with `budgetMs` (0: none) no more once the ticks have taken that long: a slow machine plays the battle slower
    // rather than drawing ever fewer frames. Time not caught up on is dropped. Tools and tests pass no budget, so that
    // the ticks they get do not depend on the machine.
    void advance(double seconds, double budgetMs = 0);
    // Fraction of the way from the previous tick to the current one, for interpolation.
    float alpha() const { return alphaSet_ ? alphaOver_ : static_cast<float>(accumulator_ * sim::kTicksPerSecond); }

    // Conquest (game/src/battle_conquest.cpp): the whole island's war is a battle too, presented by this one Battle:
    // it shows the conquest's world exactly as it shows its own, from the same places. The world must be on a region
    // with this battle's origin (the field is made at the island's: Conquest::islandOrigin), so that the world's
    // places are the battle's. Whoever steps the conquest calls beforeWorldStep() and afterWorldStep() round each
    // step of its world (Conquest::onWorldStep), says how far between ticks it is, and calls presentConquest() once a
    // frame, after the steps, and flushOrders() once before them.
    void borrow(sim::Conquest* conquest);  // nullptr: back to its own world
    bool borrowing() const { return conquest_ != nullptr; }
    sim::Conquest* conquest() const { return conquest_; }
    void beforeWorldStep();
    void afterWorldStep();
    void setAlpha(float a) { alphaSet_ = true, alphaOver_ = a; }
    // The fight in the borrowed world was cleared away (its men are gone, new ones are not those): forget them.
    void forgetMen();
    // Whether every unit id the battle holds (squads, selection, the one looked at) is a unit of the world it presents.
    bool holdsOnlyItsUnits() const;
    // Every man as the conquest says he stands this frame (Conquest::visibleSoldiers): the squads of the armies he is
    // of (every man is a unit of the world), who is selected or looked at, and the selection kept through a man's
    // boarding a boat and landing (it is of men, not of the world's units, which come and go).
    void presentConquest(const std::vector<sim::Conquest::Soldier>& men);
    // The player's orders for the conquest, out as Orders (Conquest::submit): the commands to men in the world, as a
    // skirmish's step would take them; the marches are submitted as they are given (marchOrder).
    void flushOrders();
    // Every man of a stack of the player's selected (the page's, at the start: over the capital).
    void selectStack(uint32_t stack);
    // The stack the selection is of (all its men in one), or 0: the stack panel's, the voyage's, the search's.
    uint32_t selectedStack() const { return selStack_; }
    // A ruin's tomb and its light (app.cpp placeTombs): stone dust sifting off a door that grinds open, and its rumble; the
    // door thrown wide; the light come down on the place; one come down in it set on his feet.
    enum class Ruin : uint8_t { Grind, Burst, Light, Alight };
    void ruinShown(Ruin what, const V3& at, const V3& out);
    void spadeful(const V3& at, const V3& speed);  // earth thrown from a digger's spade
    // The army (squad) the selection is exactly (every man of it and no other), or 0.
    uint32_t selectedArmy() const;

    // What the viewer may see of the others (Conquest::canSee, through the conquest this field presents): a man of
    // `owner` at battle-local x, y that it refuses is not drawn, picked or looked at. A skirmish's field sees all.
    bool sees(uint8_t owner, float x, float y) const;
    bool concerns(uint8_t owner, float x, float y) const;  // a Conquest: a fight of ours, or within 400 m of a stack of ours (the island has others that are no news to us)
    // The man nearest the finger on the screen within `tapPx` pixels, at any height and any distance (a dot is as
    // much a man as his model): a unit of the world (his id).
    struct ManPick {
        enum class Kind : uint8_t { None, Unit } kind = Kind::None;
        uint32_t id = 0;
        size_t index = 0;
        float px = 1e30f;  // how far off the finger he is, in pixels
    };
    ManPick manAt(const Camera& camera, float x, float y, float tapPx) const;
    // The standing gate under the finger, or -1.
    int gateAt(const Camera& camera, float x, float y, float pixelScale) const;
    // Whether a spot on the screen is on the gate's doors as they are seen.
    bool onDoors(const Camera& camera, size_t gate, float x, float y, float pixelScale) const;
    // What the player looks at and cannot order: view-only, grey. One man not his (a unit of the world) or a gate; a tap on any of them with nothing selected looks at it, and any other tap lets it go.
    struct Inspected {
        enum class Kind : uint8_t { None, Unit, Man, Gate } kind = Kind::None;  // Man: in Conquest, by his id (Conquest::Man)
        uint32_t id = 0;
    };
    const Inspected& inspected() const { return inspected_; }
    bool isInspected(sim::EntityId id) const { return inspectedUnit_ == id && id != 0; }
    // What the card of the one looked at shows (the page prints it).
    struct Glance {
        std::string who;  // one of the risen dead of a Conquest: his name, and what he was
        bool any = false, gate = false, awake = false, broken = false;
        // A gate of ours: how open it is (0 shut .. 1000 open) and how it is held (0 let go, 1 open, 2 shut).
        bool ours = false, opens = false;  // opens: standing open or swinging open (a tap shuts it)
        int swing = 0, pin = 0;
        const char* type = "";
        uint8_t owner = 0;
        int hp = -1, max = -1, mount = 0, mountMax = 0, rank = 0, morale = 0, hpGate = 0, stack = 0;
    };
    Glance glance() const;


    // Input. Selection is as in Myth (game/src/battle_command.cpp): tapping
    // one of ours selects him alone, tapping him again everyone of his type
    // in view; `additive` (shift-click) adds or removes him instead.
    void tap(const Camera& camera, float x, float y, float pixelScale, bool additive = false);
    // A right click (game/src/battle_orders.cpp): the order a tap there gives
    // the selection, but never a change of who is selected; on one of ours
    // they march to where he stands. Nothing selected: nothing happens.
    // `append` (Shift on the desktop): the order is added to the end of each man's queue (sim::Command::queue) instead of
    // replacing the one in hand. A march beyond the men's reach in a conquest is a stack's, and cannot be queued: it replaces.
    void orderTap(const Camera& camera, float x, float y, float pixelScale, bool append = false);
    // A mouse's left click (game/src/battle_command.cpp): selection only. One of
    // ours is picked as a tap picks him; anything else is looked at, and the
    // ground (shift not held) lets everyone go. Orders are the right click's.
    // With an order mode set (Ctrl, Alt, Z, V, the attack button) it is the tap.
    void selectTap(const Camera& camera, float x, float y, float pixelScale, bool additive = false);
    // The mouse scheme: a box that ends where it began is a selectTap, not a tap.
    void setMouseScheme(bool on) { mouseScheme_ = on; }
    void selectSquad(int index);
    // Shift on a card: that squad is added to the selection, or, wholly selected already, taken out of it.
    void toggleSquad(int index);
    void select(std::vector<sim::EntityId> units);
    void clearSelection();
    // Every living soldier of ours of this type that the camera can see.
    void selectVisibleOfType(const Camera& camera, sim::UnitType type);
    // Ours inside a screen rectangle (pixels).
    void selectInRect(const Camera& camera, float x0, float y0, float x1, float y1, bool additive = false);
    // Every hero of ours.
    void selectHeroes();
    // Saved groups, keys 1-9 and 0 (slots 0-9): Alt+number on the desktop,
    // the "+" card on a phone.
    // A selection's arrangement, kept as it marches (keepShape): each
    // soldier's place from its middle and the way he faces there, and the way
    // the whole faced when it was taken.
    struct Shape {
        std::vector<sim::EntityId> ids;
        std::vector<V3> offset, face;
        V3 front{1, 0, 0};
    };
    // A group is a list of men: in a skirmish their unit ids; in a conquest their man ids (a unit id there is a place in the
    // world that men leave and come to as they board a boat and land), found again each time among the men.
    struct Group {
        std::vector<sim::EntityId> units;  // skirmish
        std::vector<uint32_t> men;         // conquest
        Formation formation = Formation::Line;
        Shape shape;  // as it stood when saved: recalled, it marches so
    };
    static constexpr int kGroupSlots = 10;
    void assignGroup(int slot);
    // The first free slot, or -1 when all are taken.
    int saveGroup();
    bool recallGroup(int slot);
    void clearGroup(int slot);
    // Ungroup: forgets every group whose living men are all selected. How many went.
    int ungroupSelection();
    // Splits the selection into two groups of as near the same men as can be, each kind shared between them, by where they
    // stand along the longer way of the body; the first is left selected. The two groups' slots, or {-1, -1} (fewer than two
    // men, or no slots free).
    std::pair<int, int> splitSelection();
    // Tab (dir +1) and Shift+Tab (-1): select the next or previous group of units. The cycle runs over the saved groups first, in
    // key order (1-9, then 0), then over the squads that are in no saved group, in squad order; it wraps at both ends. From a
    // selection that is none of them, forward goes to the first, back to the last. False when there is nothing to cycle to.
    bool cycleGroup(int dir);
    const Group& group(int slot) const { return groups_[static_cast<size_t>(slot)]; }
    // A group's living men now (unit ids), as the selection has them.
    struct GroupMen {
        std::vector<sim::EntityId> units;
        int alive() const { return static_cast<int>(units.size()); }
    };
    GroupMen groupMen(int slot) const;
    size_t groupSize(int slot) const;           // men ever put in it, the fallen too (0: the slot is free)
    const char* groupLabel(int slot) const;     // what kind they are: a type's name, or "Mixed"

    // Orders to the selection (for tests and hooks as well as the input).
    // At a gate, as tapping it.
    void orderAtGate(int gate);
    // The player's hand on a gate of his (sim::Command::SetGate, through the one command list): held open or shut, or let go
    // to open to his men bound through it. `swingGate` is a tap on it: open if it stood shut, shut if it stood open.
    bool gateIsOurs(int gate) const;
    void pinGate(int gate, sim::Command::GatePin pin);
    void swingGate(int gate);
    // The O key and the card's buttons: the gate looked at, else the one of ours nearest the selection (or the men).
    // `release` lets it go (Shift+O) instead.
    void swingGateByKey(bool release);
    // March there, as tapping the ground, facing as they do now: as they stand
    // (keepShape), their own arrangement moved there; in a chosen formation,
    // re-formed there.
    void orderMove(const V3& to);
    // March there and face that way on arrival (pressed there and dragged
    // the way to face: pressEnd), the whole arrangement turned to it.
    // `frontMetres`: the drag's length, the width the front is made (0: the usual block).
    void orderMoveFacing(const V3& to, const V3& facing, float frontMetres = 0);
    void stopSelected();
    // Tactics told and commanded (battle_tactics.cpp; the rules are the world's: world_tactics.cpp).
    // The selection's stance with no order in hand: Hold (they keep their place), or support (the default: they go to the
    // help of a friend fighting within 40 m). holdSelected switches between the two.
    void holdSelected();
    bool selectionHolds() const;
    // The trap and the stores (battle_satchels.cpp). Detonate: of those selected who can spark a satchel (a grenadier's
    // Molotov, a wizard's fireball) the nearest in reach throws at the charge nearest `at` (or the ground there) at once,
    // friends in the blast or not: sim Command::Detonate. Hold fire: the selected shoot, throw and lay only when
    // ordered (again: at will). What a squad still carries is on its card.
    void orderDetonate(const V3& at, bool queue = false);
    // Guard (sim Command::Guard, world_guard.cpp): the selected stay by that man's squad, between it and the nearest
    // threat, and meet what comes at it. The Guard key: the next tap is the friend to guard. What a squad guards (its
    // name, "" for none), and whether a squad is guarded, for the cards.
    void orderGuard(sim::EntityId friendly);
    void guardAction();
    // The satchel run (battle_satchels.cpp; sim Command::TakeSatchel and LightFuse, world_scavenge.cpp). Take (;): the
    // next tap is a satchel lying on the ground, and the nearest of the selected hyena-folk with empty hands goes and takes
    // it up. Light ('): the next tap is the man (or the place) a carrier runs at, its fuse lit: it goes off where he is.
    void takeAction();
    void lightAction();
    void orderTakeSatchel(const V3& at);
    void orderLightRun(const V3& at, sim::EntityId target);
    std::string guards(const Squad& s) const;
    bool guarded(const Squad& s) const;
    void holdFireSelected();
    bool selectionSparks() const;
    bool selectionStores() const;
    bool selectionHoldsFire() const;
    struct Load {
        int satchels = 0, satchelsMax = 0, ammo = 0, ammoMax = 0;
        bool bought = false;  // the store is the fire option's arrows: shown on the card however many (CardFacts::bought)
        bool holdFire = false;
        bool lit = false;  // a man of it runs with a satchel's fuse lit (the satchel run)
    };
    Load squadLoad(const Squad& s) const;
    // What the selected still carry, in words, counted now: "4 fireballs left", "5 satchels, 6 Molotovs left", "No fireballs
    // left"; "" when none of them carries a store.
    std::string storeLeft() const;
    // The charges the local side has laid, shown while a man who lays or sparks them is selected (or the next tap is
    // a lay or a detonation): where, how wide the blast, and who stands in it (friends: the ring is red).
    struct SatchelMark {
        V3 pos;
        float radius = 0;
        int friends = 0, foes = 0;
        bool dead = false;  // lying in water
    };
    std::vector<SatchelMark> satchelMarks() const;
    // Whether a missile is drawn for the viewer: a foe's laid satchel only where his side sees the ground.
    bool satchelShown(const sim::Projectile& p) const;
    // What a squad's card says beyond its men: idle (no order, nothing to fight), holding, and broken: the seconds until it
    // rallies on its own (0: not broken; -1: a foe is too near for it to rally).
    // ... calling for help (a few seconds after its call), answering a call (on its way to the squad that called).
    struct SquadState {
        bool idle = false, hold = false;
        bool posted = false;  // every man of it keeps a post (where an order's march ended), none told to hold
        int rally = 0;
        bool calling = false, answering = false;
    };
    // A call for help the local side has heard, for the map and the mark over the squad: where, when, and who goes.
    struct Call {
        uint32_t tick = 0;
        V3 pos;
        int squad = -1, answer = -1;  // squads_ indices (-1: none)
        sim::EntityId caller = sim::kNoEntity;  // a man of the squad that called
        sim::HelpCall::Why why = sim::HelpCall::Why::Outnumbered;
    };
    const std::vector<Call>& calls() const { return calls_; }
    // Answering by hand: the latest call still standing is chosen, and the nearest free squad of the player's selected
    // (false and a notice when nobody calls; `at`: where the caller is, for the camera).
    bool answerCall(V3& at);
    // The squad of `owner` that the full stop key, or the computer, sends to a call (-1: none can help): see answerCall.
    int answerSquad(sim::PlayerId owner, int callerSquad, const V3& at, sim::EntityId callerMan, sim::HelpCall::Why why, bool computer) const;
    // The squad a man's world squad number names (World::setSquad), or -1.
    int squadOfNumber(uint32_t number) const;
    SquadState squadState(const Squad& s) const;
    // Selects the next of the player's squads standing idle (its index; -1 and a notice when none is).
    int selectNextIdle();
    // The lord's Rally: every broken man of his within 40 m turns back at once; then he waits half a minute. False (and a notice)
    // when there is no lord, he has just called, or nobody broken hears him.
    bool orderRally();
    // A frozen town of the local side's blessed: the nearest priest or hero (of those selected, if one is) goes to its well.
    bool orderBless(size_t city);
    bool selectionBlesses() const;
    // The selected raise a banner on the land there (Conquest::raiseBanner): a man alone takes a day, more are quicker.
    bool orderBanner(const V3& at);
    bool canOrderBanner() const;
    bool selectionThrowsFire() const;  // a wizard is among them: fireballs
    struct RallyState {
        bool chosen = false;  // he is among the selected: only then is the call theirs to give
        bool lord = false;  // a lord of the player's is on the field
        int cooldown = 0;   // seconds until he may call again
        int heard = 0;      // broken men in his earshot now
    };
    RallyState rallyState() const;
    // The lord's call shown on the ground while the Rally key is held (the app sets it): a ring as far as it carries, round
    // the lord who would call. `on` false: nothing to draw.
    void setRallyAim(bool on) { rallyAim_ = on; }
    struct RallyRing {
        bool on = false;
        V3 centre;
        float radius = 0;
        int heard = 0;  // broken men inside it now
    };
    RallyRing rallyRing() const;
    // Planning (client side only; the sim and the other peers know nothing of it until the release). While on, the orders a
    // gesture gives (a right click, a facing drag, an attack, a formation, scatter, raid) are not sent but held, per man, and
    // drawn as pending paths for every man that has any. Releasing sends them all in the one tick in the order given, exactly as if
    // given then: a plain order replaces and a queued one appends. A plain order held replaces the man's held ones (as it would
    // replace them on arrival). Halt is not held: it halts at once and drops that man's held orders. The plan is dropped when the
    // battle or its world changes, and a man dead at the release is skipped.
    bool planning() const { return planning_; }
    void setPlanning(bool on);  // off: releases
    void togglePlanning() { setPlanning(!planning_); }
    void releasePlan();         // sends what is held, and leaves planning
    void discardPlan();         // drops what is held, and leaves planning
    size_t plannedCount() const { return plan_.size(); }
    // Attacks (game/src/battle_orders.cpp). Everyone selected after one
    // soldier, of either side (a force attack on a friend): missile troops
    // keep to a bowshot and shoot him, the rest run him down. When he falls
    // each decides for himself: another foe, or back to his squad.
    // At that man's whole squad, each man his own foe; and at that one man, at all costs.
    void orderEngage(sim::EntityId target);
    void orderAttackUnit(sim::EntityId target);
    // Horse sent at a foe's engine ride out, throw their oil at it, cut down what stands by it and ride back (sim Command::Sortie).
    void orderSortie(sim::EntityId engine);
    // The foe's engine nearest a place, within `reach` metres of it (none: kNoEntity). Horse ordered at the ground this
    // near an engine, or at the engines' squad, ride a sortie at it: a click between two engines is not a miss.
    static constexpr float kSortieClickM = 12.0f;
    sim::EntityId engineNear(const V3& at, float reach = kSortieClickM) const;
    // Whether everyone selected is a rider, and whether this man is a foe's engine.
    bool selectionRides() const;
    bool isEngine(sim::EntityId id) const;
    // A work held by another side than ours (or nobody's but a watchtower, which is anyone's to climb).
    bool workIsFoes(int index) const;
    // Whether a tap here is on a watchtower's platform that some of those selected can go up to (no foe on it, and room);
    // orderClimb sends up as many as there is room for, bowmen before the rest and the nearest first.
    bool canClimbTo(int index) const;
    bool onDeck(const Camera& camera, int index, float x, float y, float pixelScale) const;
    void orderClimb(int index);
    // Missile troops shoot at the spot; the rest march there, fighting
    // whoever they meet.
    void orderAttackGround(const V3& at, bool powers = true);  // `powers`: fireballs and bottles too
    // The archers selected who have fire arrows left loose one each at the spot: the ground burns where they fall.
    void orderFireArrows(const V3& at, bool queue);
    bool selectionHasFireArrows() const;
    // The selected who carry satchels walk there and lay one each, a few metres apart.
    // `queue` (Shift): behind the orders they have, for a line of charges.
    void orderLaySatchels(const V3& at, bool queue = false);
    // The selected scavengers let loose to raid from where they stand (sim
    // Command::Raid); false (and a notice) when none is selected.
    bool orderRaid();
    // The special action (the desktop's T): each selected soldier's own. The
    // scavengers raid at once; with grenadiers selected, the next tap on the
    // ground lays their satchels (OrderMode::LaySatchel; again, it is let go).
    void specialAction();
    // The Detonate key: with a grenadier or a wizard selected, the next tap is the satchel (or ground) to set off.
    void detonateAction();
    // Whether any selected soldier is a scavenger (the Raid button shows), or carries satchels.
    bool selectionRaids() const;
    bool selectionLaysSatchels() const;
    // March there deaf to the enemy (Myth's force march): to break away, or
    // to run past.
    void orderForceMarch(const V3& to, const V3* facing = nullptr);
    // What lies under the finger.
    struct Pick {
        // Piece: a set piece standing ready (sim World::traps; `index` its place there); Keg: a powder keg (its projectile's id).
        // Work: a timber work (sim World::works): a palisade, abatis, a watchtower, a barricade, a tower's engine.
        enum class Kind : uint8_t { None, Own, Enemy, Gate, Wall, Obstacle, Ground, Work, Piece, Keg };
        Kind kind = Kind::None;
        int index = -1;  // the unit (index), gate, wall ring, obstacle or work
        int squad = -1;  // zoomed far out: the squad nearest the finger (index -1)
        V3 at;           // where on the ground
        bool deck = false;  // Work: on a watchtower's platform, not its legs
    };
    Pick pickAt(const Camera& camera, float x, float y, float pixelScale) const;
    // Set pieces (arenas.cpp): the one under the finger; a man sent to work it; what the pointer says of it; and the
    // computer's own use of them for `side` (called as it thinks).
    static bool isKeg(const sim::Projectile& p);
    bool pickPiece(const Camera& camera, float x, float y, const V3& ground, float pixelScale, Pick& p) const;
    void orderSpring(const Pick& pick);
    std::string pieceWords(const Pick& pick) const;
    void aiSpring(sim::PlayerId side);
    void aiKeepSprings(sim::PlayerId side);  // ... and, after the side's orders, he is left to it
    // The arena this is fought on (arena.h; 0: none).
    int arena() const { return arena_; }
    static constexpr int32_t kPassHpPct = 55, kPassHarmPct = 70;  // its men against any others of their kind
    static constexpr float kPassHostM = 150.0f;  // the pass: its foe's front rank, from the middle
    void setArena(int arena) { arena_ = arena; }
    // Where each soldier's picture was last drawn (the renderer's): per unit,
    // its bottom-left and top-right corners in the world (6 floats; NaN when
    // not drawn as a picture). unitAt picks a man by it: one lying down is
    // drawn across the ground, not above his feet.
    void setManBoxes(std::vector<float> boxes) { manBoxes_ = std::move(boxes); }
    // At a gate, a wall or a house or tree: who can, attacks it (missile
    // troops shoot a gate and the rest go to hack it; only engines,
    // grenadiers and wizards harm anything at a wall, house or tree).
    void orderAttackObject(const Pick& pick);
    // How the next tap is read: as usual, as an attack on whatever is tapped
    // (the phone's attack button, Ctrl-click or A on the desktop), or as a
    // force march (a long press on the attack button, Alt-click or M).
    // Attack and force-march modes last for one order.
    // LaySatchel: the next tap on the ground sends the selected grenadiers
    // there to lay a satchel each (sim Command::LaySatchel); with Shift held it
    // is queued and the mode stays, for a line of them. Detonate: the next tap
    // is a satchel (or ground) to set off (orderDetonate).
    // Guard: the next tap is the friend the selection is to guard (orderGuard).
    // FireArrows: the next tap is the ground archers with fire arrows set alight (orderFireArrows); Shift: another after it.
    enum class OrderMode : uint8_t { Normal, Attack, ForceMarch, LaySatchel, Detonate, Guard, TakeSatchel, LightRun, FireArrows, RaiseBanner };
    void setOrderMode(OrderMode m) { orderMode_ = m; }
    OrderMode orderMode() const { return orderMode_; }
    // Modifier keys held on the desktop: force (Ctrl/Cmd) and march (Alt).
    void setKeys(bool force, bool march) {
        forceKey_ = force;
        marchKey_ = march;
    }
    // The orders given from now on are run, not walked (a second click on the heels of the first).
    void setHurry(bool on) { hurry_ = on; }  // (a second click on the ground: Go, at a run and deaf to the enemy)
    // What a tap there would do, for the desktop cursor and the tests.
    // GateSwing: one of our own gates, which a tap opens or shuts.
    enum class Intent : uint8_t { None, Select, Attack, AttackObject, AttackGround, Cannot, Move, ForceMarch, GateSwing };
    Intent intentAt(const Camera& camera, float x, float y, float pixelScale) const;
    // What a tap there would do to a work, a wall or a house, in words by the cursor ("Fire arrows at the palisade",
    // "Hack the barricade"), or why it would do nothing ("Plain arrows do nothing to timber"); `cannot` says which.
    // Empty where the cursor alone says it (the ground, a man, a gate).
    std::string intentWords(const Camera& camera, float x, float y, float pixelScale, bool& cannot) const;
    // The last order refused or explained ("Only engines ... can harm walls"), and when (tick).
    const std::string& notice() const { return notice_; }
    uint32_t noticeTick() const { return noticeTick_; }
    // What just happened to the player's own, for a short strip (battle_events.cpp): squads that broke or were
    // wiped out, a hero fallen, the last army of a Conquest destroyed. One path for a skirmish and a Conquest.
    // `at` counts the world's steps (not its day's tick); a line is kept a while (kEventKeep) and shown for less.
    struct Event {
        uint32_t at = 0;
        std::string text;
        bool tidings = false;  // what has befallen the war (Conquest::deeds): told on the screen. The rest is kept, not shown: it is plain on the field
    };
    static constexpr uint32_t kEventShown = 7 * sim::kTicksPerSecond, kEventKeep = 30 * sim::kTicksPerSecond;
    const std::vector<Event>& events() const { return events_; }
    uint32_t eventClock() const { return eventClock_; }
    // Orders the player has given since the game began (a march across the Conquest, or a squad's in a fight): the
    // first-order hint fades on the first.
    uint32_t ordersGiven() const { return ordersGiven_; }
    // Where the player's soldiers are going and what they are after, for the
    // ground markers: shown for each soldier selected (not his squad- or
    // group-mates) and, fading, for a few seconds after any order; only his
    // current order, until he is there. Heights are the floor (floorAt).
    struct OrderMark {
        enum class Kind : uint8_t { Slot, Target, Spot };
        Kind kind = Kind::Slot;
        sim::EntityId unit = sim::kNoEntity;  // who is going (Slot) or attacking
        V3 pos;     // the place he will stand, or the target (interpolated), or the spot
        V3 face;    // Slot: the way he will face there
        V3 from;    // Target, Spot: the attacker, for the line
        float size = 1;
        float opacity = 1;  // 1 while selected; fading after an order
    };
    std::vector<OrderMark> orderMarks() const;
    // How far the shooters selected can throw or loose: one ring for each kind of shooter selected, round the middle of
    // those of it selected (the radius is the weapon's furthest reach, `inner` the nearest it can shoot).
    struct RangeRing {
        V3 centre;
        float radius = 0;
        float inner = 0;
    };
    bool oneKindPicked() const;
    std::vector<RangeRing> rangeRings() const;
    // How far the heroes selected lead (sim::kLeadReach: the men who glow are those within it), round each of them.
    std::vector<RangeRing> leadRings() const;
    // Where the selected catapults' boulders would come down and roll (sim::World::stonePath, the very steps the stone
    // takes): at the place the pointer is over while a ground attack is the next click (aimHover), else at the ground
    // each is ordered to shell. One for each engine in reach of its mark (a few at most).
    struct StoneForecast {
        V3 landing;
        std::vector<V3> roll;  // from the landing to where it would lie
    };
    std::vector<StoneForecast> stoneForecasts() const;
    // The pointer is over (x, y): if a click there would be a ground attack, the forecasts are shown for it.
    void aimHover(const Camera& camera, float x, float y, float pixelScale);
    // The paths the player's soldiers will walk (path_lines.h), shown as the order markers are: for each soldier
    // selected, and fading for a moment after an order; the player's own men only, so no foe's route is ever told.
    // Men going one way are one line. `perMan`: a line for each man, and `faintMarches` (Conquest): the player's
    // marching stacks too, faint. The line's heights are the floor (floorAt).
    std::vector<RouteLine> pathLines(bool perMan, bool faintMarches) const;
    // How strongly a soldier's order markers show (0: not at all).
    float markOpacity(size_t index) const;
    // Tests and hooks: the town's gates given to a side (and its garrison to keep them), a gate battered down at once; every archer of ours
    // looses at a spot on the ground.
    void breakGate(int gate);
    void giveGates(sim::PlayerId holder) { holdGates(holder); }
    void testShootAt(const V3& at);
    // Test hook (the --play script's `works squad`): a squad of `count` raised for `owner` at `centre`, facing `facing`, a
    // garrison's (kept by the walls it stands in) or a field force's.
    void demoSquad(sim::PlayerId owner, sim::UnitType type, int count, V3 centre, V3 facing, bool garrison, bool fire = false);
    // Test hook: a command sent as the player's orders are (applied at the next step).
    void issueCommand(const sim::Command& c) { pending_.push_back(c); }
    // Test hook: a soldier taken out of the world (as dead, to the orders).
    void testRemove(sim::EntityId unit) { world_->removeUnit(unit); }
    // Test hook: an order put in a soldier's queue (any side's), as the sim keeps it.
    void testQueueFor(sim::EntityId unit, const sim::Command& c) { world_->testQueue(unit, c); }
    // Test hook: one soldier (of either side) ordered to walk to a spot.
    void testMove(sim::EntityId unit, const V3& to);
    // Run! Everyone selected scatters a few metres outward from their centre.
    void scatter();
    // Every one of the player's squads at the nearest enemy: the foot charge,
    // missile troops close to a long bowshot.
    void chargeAll();
    // The selection's formation; it re-forms where it stands, and marches in
    // it until it is selected afresh or keepShape.
    void setFormation(Formation f);
    void cycleFormation();
    // As they stand: the selection marches in its own arrangement, each
    // soldier where he was last sent beside the others (shapeOf), turned as a
    // whole to a new front. What every selection starts in.
    void keepShape();
    bool keepingShape() const { return selKeep_; }
    // The arrangement the selection would keep (its saved group's, recalled).
    Shape selectionShape() const;

    // A press held on the battlefield (Gestures' hold): drawing a selection
    // box, or a move's facing: pressed where they are to go, dragged the way
    // they are to face, the ghost of them there turning with it (pressed on
    // one of the selected: they turn where they stand). `box` forces a box
    // (shift on the desktop); otherwise it is a box when nothing is selected
    // or the press starts on one of ours. False: not taken (the camera pans).
    bool pressBegin(const Camera& camera, float x, float y, float pixelScale, bool box);
    void pressMove(const Camera& camera, float x, float y);
    // `additive`: for a box, adds to the selection; for a facing line, appends the march to the queues (as orderTap's `append`).
    void pressEnd(const Camera& camera, float x, float y, bool cancelled, bool additive = false);
    struct Drag {
        enum class Mode : uint8_t { None, Box, Facing };
        Mode mode = Mode::None;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // the box, in pixels
        float pixelScale = 1;
        V3 anchor, facing{1, 0, 0};             // where they go, and the way they will face
        bool aimed = false;                     // dragged far enough to set a facing
        bool target = false;                    // pressed on a foe, a gate or the like: an attack however long it is held, never a facing line
        V3 tip;                                 // where the finger is, on the ground
        std::vector<FormationSlot> ghost;       // the formation there, in battle coordinates
    };
    const Drag& drag() const { return drag_; }
    void togglePause() { paused_ = !paused_; }
    void cycleSpeed() { speed_ = speed_ >= 4 ? 1 : speed_ * 2; }
    void setSpeed(int speed) { speed_ = std::clamp(speed, 1, 4); }
    // Time slowed to this share (the sandbox's slow motion; 1 as usual).
    void setSlowMotion(float share) { slow_ = std::clamp(share, 0.05f, 1.0f); }
    float slowMotion() const { return slow_; }
    // Paused: one tick on (the sandbox's frame step).
    void stepOnce() {
        if (paused_) step();
    }

    // A match's field (sim World::setZone): a circle round `centre` (battle
    // coordinates) whose edge wounds whoever stands beyond it, `pctPerSecond`
    // of his health a second. Radius zero: none.
    void setZone(V3 centre, float radius, int32_t pctPerSecond);
    V3 zoneCentre() const { return zoneCentre_; }
    float zoneRadius() const { return zoneRadius_; }

    // Matches (mode.h, game/src/battle_modes.cpp). The mode runs every tick:
    // it gathers each seat's orders, plays the computer's seats and keeps the
    // score; while one runs, the built-in enemy stands down.
    void setMode(std::unique_ptr<BattleMode> mode);
    BattleMode* mode() const { return mode_.get(); }
    // A squad raised during the battle (a wave, reinforcements); its index.
    int addSquad(const std::string& name, sim::PlayerId owner, sim::UnitType type, int count, V3 centre, V3 facing,
                 int rank = 0, bool fire = false);
    // A squad of men already standing in the world (raised by whoever set them out: the tactics lab's Fight): they are
    // numbered as this battle's squads are and carded, selected and ordered as any. Its index.
    int adoptSquad(const std::string& name, sim::PlayerId owner, sim::UnitType type, const std::vector<sim::EntityId>& men,
                   Formation formation, V3 facing);
    // Where such a squad can stand: `centre` if every man of its formation
    // can, else the nearest place within `reachM` where they all can (a ruin,
    // a house or a pond in the way), else `centre`.
    V3 clearSpot(sim::UnitType type, int count, V3 centre, V3 facing, float reachM = 150) const;
    // The side the person at this screen plays (kPlayer unless a match seats
    // him elsewhere): whose soldiers he selects and orders, whose voices he
    // hears as his own. Presentation only: the simulation never reads it, so
    // every peer of a match plays the same world from its own side.
    sim::PlayerId localSide() const { return local_; }
    void setLocalSide(sim::PlayerId side);
    // A squad of the local player's side seated by someone else (an ally):
    // seen and fought beside, but not his to order.
    void setForeign(size_t squad, bool foreign);
    bool controllable(const sim::Unit& u) const {
        return u.owner == local_ && !(u.id <= foreign_.size() && foreign_[u.id - 1]);
    }
    bool controllable(const Squad& s) const { return s.owner == local_ && (s.members.empty() || controllable(world_->units()[s.members.front() - 1])); }
    // How many a squad's card counts: its men that are alive, and the squad's full size.
    int totalCount(const Squad& s) const { return s.total > 0 ? s.total : static_cast<int>(s.members.size()); }
    // A fallen soldier back in his squad (Horde's hero returning): a fresh
    // soldier with the fallen one's stats, rank, kills and blessings, at
    // `hpPct` of his health, takes his place in the squad. Its id.
    sim::EntityId returnFallen(size_t squad, sim::EntityId fallen, V3 at, V3 facing, int32_t hpPct);
    // The computer's orders to a squad. Steer: march there with initiative
    // (a squad already on its way to about the same place keeps its route).
    // ForceMarch: deaf to the enemy. Attack: every soldier after one foe.
    // Oakhaven Ford's ground in the battle's metres (battle_isle.cpp): the pole on the isle, how far the dry banks stand from
    // the river's middle line (x = pole.x) at the ford, and the two bridges: where each crosses (y) and how far its deck and
    // ramps reach either side of the line. False on any other field.
    struct Isle {
        V3 pole;
        float bank = 0;
        struct Bridge {
            float y = 0, reach = 0;
        };
        Bridge bridges[2];
    };
    bool isle(Isle& out) const;
    // The hosts stand this far back from the river's middle line, facing it (a short march: the foot is at the isle in
    // half a minute, and the bowmen on the berm 54 m from it sooner).
    static constexpr float kIsleCampM = 80.0f;
    void aiSteer(size_t squad, const V3& to);
    void aiForceMarch(size_t squad, const V3& to);
    // A squad to a post, facing `face`, and standing there on Hold.
    void aiPost(size_t squad, const V3& post, const V3& face);
    void aiAttack(size_t squad, sim::EntityId target);
    void aiEngage(const Squad& s, const sim::Unit& target);
    void aiHalt(size_t squad);
    // A computer's lord calls the Rally when enough of his broken men hear him: the player's own command (Command::Rally).
    void aiRally(size_t squad);
    // The computer's dwarf or wizard (battle_satchels.cpp): taken out of a foe's way, set to mine a gate or a ford his
    // side holds and to wait behind the charges, kept behind the foot when he has nothing left. True: he has his order.
    bool aiPrecious(size_t squad, const V3& foe);
    // A squad on guard duty (sim Command::Guard), or told to be in the commands not yet sent: the computer gives it no
    // other order while its ward stands (runEnemyAi, aiFight).
    bool onGuard(const Squad& s) const;
    bool aiChoke(const Squad& s, const V3& c, const V3& foe, V3& spot, V3& across, V3& wait) const;
    bool aiArmed(const Squad& s) const;  // a man of it has a missile left
    // The computer's purse on Easy, as a share of the player's.
    static constexpr int kEasyPursePct = 75;
    // In the open (the Field) Hard raises this share of the player's purse; Normal is his equal (docs/BALANCE.md).
    static constexpr int kOpenHardPursePct = 125;
    // Easy comes late: it stands this long before it marches (unless the player comes to it).
    static constexpr uint32_t kEasyWaitTicks = 45 * sim::kTicksPerSecond;
    static constexpr uint32_t kEasyLullTicks = 15 * sim::kTicksPerSecond;  // ... less once a quiet field's count has run this long
    // How well the computer plays (decision quality, never stats). Easy: the
    // nearest foe, marching piecemeal, archers wherever they like, the
    // broken fighting on. Normal: weak and exposed foes first (healers,
    // casters, engines, archers, the lord, the wounded), the army massed
    // before it engages, missile troops and the lord behind the foot, the
    // shattered pulled back to mend. The conquest's Easy/Hard map onto them.
    // Hard: Normal, with a larger purse in the open and less time for the bows; it answers its calls with horse round the flank as Normal does.
    enum class AiSkill : uint8_t { Easy, Normal, Hard };
    void setAiSkill(AiSkill s) { aiSkill_ = s; }
    AiSkill aiSkill() const { return aiSkill_; }
    // What the computer's host is about in the open (runEnemyAi), for the tests and the balance harness: whether it has
    // gone in and when (the world's tick; 0: not yet), and the wing of the foe's line it goes in on (-1, 1; 0: none chosen).
    // `receive`, `charge`: at its last look his blades were coming on in a body, and had come on 25 m (it stands to
    // receive them). `ground`: the ground it has taken (1 a crest, 2 behind soft ground, 3 a wood's edge; 0 none, -1 given up).
    struct AiPlan {
        bool assault = false;
        uint32_t assaultTick = 0;
        int wing = 0;
        bool receive = false, charge = false;
        int ground = 0;
    };
    AiPlan aiPlan() const { return {aiAssault_, aiAssaultTick_, aiWing_, aiReceive_, aiCharge_, aiStandKind_}; }
    // Ground worth a walk for a host at `army` facing a foe at `foe` (aiGround, by the same weighing): 0 none, 1 a crest,
    // 2 firm ground behind soft, 3 a wood's edge; `at`: where. `charge`: he is coming on; `myReach`: its bows' reach (0:
    // they are shooting already, or it has none).
    int aiGroundAt(const V3& army, const V3& foe, bool charge, float myReach, V3& at) const;
    // A squad of bowmen as a commander across the field reads it (battle_field_ai.cpp): guarded when foot of its side
    // stands beside it or before it (`toward`: the way to whoever would ride at it), when pikes or horse of its side are
    // within a charge of it, or when it stands in a wood. Bowmen nobody guards are ridden at.
    bool aiBowsGuarded(size_t squad, const V3& toward) const;
    // Where bowmen at `from` go to shoot at `mark` with this reach: a bowshot off, on the higher ground within a few
    // strides to a side when there is some worth the walk.
    V3 aiShootStand(const V3& from, const V3& mark, float range) const;
    // Whether riders of `rider`'s side at `from` have a clear ride at the squad `mark` standing at `to`: no wood, bog or
    // water on the straight way, and no standing pikes or closed foot of the foe's beside it.
    bool aiRideClear(sim::PlayerId rider, const V3& from, const V3& to, int mark) const;
    // Whether the squad is shattered enough that the computer pulls it back
    // (a third of its men left, or half of them wavering), with a friend to fall back on.
    bool aiShattered(const Squad& s) const;
    // The foe the computer would go for from `around` within `reach`: the
    // nearest, but weak and exposed ones count nearer (Normal). The one
    // place the computer reads the enemy: where fog will filter.
    sim::EntityId pickFoe(sim::PlayerId owner, const V3& around, float reach, bool mounted) const;
    // The computer's scavengers (the hyena-folk): marched toward `goal`
    // until a foe is within kRaidCallM of them, then let loose to raid
    // (sim Command::Raid); left to it while any of them raids, and rested a
    // while when a raid ends before they are sent again.
    static constexpr float kRaidCallM = 40.0f;
    static constexpr uint32_t kRaidRestTicks = 15 * sim::kTicksPerSecond;
    void aiRaid(size_t squad, const V3& goal);
    // The computer's general handling of a squad: the nearest foe within
    // `reach` of `around` is met (missile troops keep a bowshot, horse take
    // it in the flank), else it goes to `goal`; healers keep near their
    // friends, engines throw from where they stand. Routed: beyond orders.
    void aiFight(size_t squad, const V3& goal, const V3& around, float reach);
    // The battle's AI for the computer lords' men standing in the field of a Conquest (Conquest::setThinker): the commands
    // of the other sides' squads are added to `out`, the step's. Garrisons at their posts are the conquest's own (fightAi).
    void conquestAi(std::vector<sim::Command>& out);
    // The nearest living, unbroken foe of `owner` to `at` within `reach` (or kNoEntity).
    sim::EntityId nearestFoe(sim::PlayerId owner, const V3& at, float reach) const;

    // Queries.
    const sim::World& world() const { return *world_; }
    sim::World& mutableWorld() { return *world_; }
    // Men raised in the world since the last tick get their places in the battle's own books (every frame, before it is drawn).
    void takeIn() { growUnits(); }
    const std::vector<Squad>& squads() const { return squads_; }
    // Test hook: every soldier of a squad raised to this rank (shield pips on the health bars).
    void promoteSquad(size_t squad, int rank) {
        if (squad < squads_.size())
            for (sim::EntityId id : squads_[squad].members) world_->setVeterancy(id, rank, 0);
    }
    // The squad the selection is (all its living soldiers and no one else), or -1.
    int selectedSquad() const;
    const std::vector<sim::EntityId>& selection() const { return selection_; }
    // Living selected soldiers.
    std::vector<sim::EntityId> selectedAlive() const;
    bool isSelected(sim::EntityId id) const { return id > 0 && id <= selectedFlag_.size() && selectedFlag_[id - 1]; }
    Formation selectionFormation() const { return selFormation_; }
    // The gate last tapped (its health shown over it), or -1; any other tap lets it go.
    int inspectedGate() const { return inspected_.kind == Inspected::Kind::Gate ? static_cast<int>(inspected_.id) : -1; }
    // Conquest's fights on this field (its world is not this battle's): show what its blows and wounds did (blood,
    // dust, sparks, splinters), and move the sparks and smoke on.
    void stepEffects(float seconds);
    size_t selectionSize() const { return selectedAlive().size(); }
    // The types of those selected, one name for them all ("Mixed" when they are not).
    const char* selectionLabel() const;
    // The small edges of the first of those selected (an awake man's, as the world has him; a sleeper's, as his army has them
    // on the map: sim/edges.h), "hero leads +2%", or "" with none.
    std::string selectionEdges() const;
    // A battle of few men (SkirmishSetup::few): a soldier of the local side by name ("" in any other battle, and for a
    // lord, who has his own); and the one man selected, "Wat Fletcher, Warriors, veteran, 4 kills" ("" when not one).
    static constexpr int kFewArcherHp = 32;  // (two fifths of a warrior's: bowmen are worth much there, and must be guarded)
    bool few() const { return few_; }
    std::string manName(sim::EntityId id) const;
    std::string selectionMan() const;
    bool selectionBatters() const;
    // 0 none of the squad selected, 1 some, 2 all its living soldiers.
    int squadSelection(const Squad& s) const;
    int groupSelection(int slot) const;
    bool paused() const { return paused_; }
    int speed() const { return speed_; }
    // 0 in progress, 1 victory, 2 defeat. A battle is won when no foe is left, when the town's heart is taken, or when
    // a host has quit the field (sim::RoutRule) and the pursuit is over.
    int outcome() const;
    // The end of a battle (battle_end.cpp). The side that has quit the field and is being chased off it (or kNobody).
    sim::PlayerId routedSide() const { return rout_.quitter(); }
    // The pursuit: seconds of it left (0: none going on), and the kinds that ride a beaten host down unasked.
    int pursuitSeconds() const;
    static bool pursues(sim::UnitType type);
    static constexpr uint32_t kPursueLookTicks = sim::kTicksPerSecond;  // how often a pursuer with nobody in hand picks a runner
    // The field computer (Normal and Hard, in the open) lets a host that has quit the field go: it sends nobody after it
    // and calls its riders off (aiFieldSquad). Riding the rout down to its edge took 69 of the 156 men one battle cost.
    bool aiLetsGo() const { return local_ != kEnemy && aiSkill_ != AiSkill::Easy && !conquest_ && !mode_ && !capture_.active(); }
    // Decided: the clock runs slow over the last blow (kLastBlowTicks at kLastBlowPace), then the fight stops for good.
    // The ticks are the world's, so every peer stops on the same one; the slowing is the clock's alone.
    static constexpr uint32_t kLastBlowTicks = 8;
    static constexpr double kLastBlowPace = 0.25;
    // The twins of the Long Walk and the demon that comes out of them (battle_finale.cpp). `children`: who of the two is to be
    // seen, where and doing what; `since`: for how many seconds.
    struct Child {
        bool boy = false;
        V3 at;
        float yaw = 0;
        enum class Doing : uint8_t { Huddled, Stand, Run, Glad } doing = Doing::Huddled;
        float since = 0;
    };
    std::vector<Child> children() const;
    void testFinale();
    void snowBurst(const V3& at, float reach);  // shown only
    bool finaleBegun() const { return finale_.emptied != 0; }
    bool twinsFreed() const { return finale_.freed != 0; }
    V3 twinsFreedAt() const { return finale_.freedAt; }
    float finaleSeconds() const { return finale_.begun ? static_cast<float>(world_->tick() - finale_.begun) / static_cast<float>(sim::kTicksPerSecond) : 0; }
    float sinceFreed() const { return finale_.freed ? static_cast<float>(world_->tick() - finale_.freed) / static_cast<float>(sim::kTicksPerSecond) : 0; }
    float sinceRisen() const { return finale_.risen ? static_cast<float>(world_->tick() - finale_.risen) / static_cast<float>(sim::kTicksPerSecond) : 0; }
    sim::EntityId frostDemon() const { return finale_.demon; }
    int frostDemonPct() const;  // of its strength left (0: not there)
    SkirmishSetup::Captive captive() const { return captive_; }
    V3 heart() const;           // where the captive is held
    static constexpr int kFrostHpPct = 420, kFrostBlowPct = 150;  // of a demon's own
    static constexpr int kBurstM = 9, kBurstHarm = 22;             // its bursts of cold: metres, and harm beside it
    float frostReach() const;  // how far about it the ground is white now: it grows to kBurstM before a burst
    bool decided() const { return decidedTick_ != UINT32_MAX; }
    bool over() const { return decided() && world_->tick() >= decidedTick_ + kLastBlowTicks; }
    // The Long Walk is one walk: a battle won is not stopped (the owner, 2027-01-02: "after you take a castle, you can't regroup, see
    // what's going on ... this should feel like one continuous walk"). The Darkness's men fall, the army is still the player's to
    // order, and when half of it has gone up the road to walkOn() it has marched on: the next battle (battle_end.cpp).
    bool stays() const { return stays_; }
    bool stopped() const { return over() && !stays_; }
    const V3& walkOn() const { return walkOn_; }
    bool marchedOn() const { return marched_; }
    // What the results sheet says: how long, what each of the local side's squads did and lost, who fell.
    struct Result {
        int outcome = 0;
        enum class How : uint8_t { Wiped, Rout, Flag } how = How::Wiped;
        int seconds = 0, killed = 0, lost = 0;
        struct Row {
            std::string name;
            int alive = 0, total = 0, kills = 0;  // total: the men it began this battle with
            bool broke = false;
            int rank = 0, promoted = 0;  // the survivors' rank (Standing; a hero's level), and how many of them rose a rank in this battle
            bool hero = false;
        };
        int promoted = 0;                 // men of the local side who rose a rank and lived
        std::vector<Row> rows;
        std::string best;                 // the squad with the most kills ("" with none)
        std::vector<std::string> fallen;  // heroes fallen, the local side's first
        std::vector<std::string> men;     // a battle of few men: the local side's soldiers who fell, by name
        std::string advice;               // lost: what cost him most, and what to do about it (battle_end.cpp)
    };
    Result result() const;
    // (A Conquest has none: its fights end nothing, and the field itself says how each went. No sheet, no word, no pause.)
    // The local side's squads as they stand now, for whoever carries them to another battle (march.h): every squad it
    // began with, the wiped out too (no men), each living man with his health, rank and kills.
    std::vector<CarriedSquad> carried() const;
    // Deployment: the battle waits at its first tick for the player to set his line. Orders are taken (they are held
    // as any order is until the next step, and their markers show); beginBattle starts the clock. The app asks for it
    // (a skirmish from the menu); a battle made by a test or a hook runs at once. Single player: over the network the
    // start is every seat's to agree, as a change of pace is (docs/NETCODE.md).
    void setDeploying(bool on) { deploy_ = on; }
    bool deploying() const { return deploy_; }
    // One of the Long Walk's battles, and its road over this ground, from the gate (or the foe's end) back the way the army came.
    bool longWalk() const { return longWalk_; }
    const std::vector<sim::Polyline>& walk() const { return walk_; }
    void beginBattle() {
        if (deploy_) sfx_.ui(Sound::DeployBegin);
        deploy_ = false;
    }
    // A town's capture point (battle_capture.h); inactive in the field.
    const CapturePoint& capturePoint() const { return capture_; }
    // A siege in a player's words, for every HUD (battle_capture.cpp). The doors of the besieged town with what is left of
    // each (percent), the outer wall's first and a bailey's last; one line on the flag (what blocks it, or how far it has
    // climbed); and once the battle is decided, why (the result screen's line).
    struct SiegeGate {
        const char* name;
        int hpPct;
    };
    std::vector<SiegeGate> siegeGates() const;
    std::string siegeLine() const;
    std::string siegeResult() const;
    // A battle nobody is fighting is called, and none runs past its limit (sim::LullRule; battle_end.cpp). The line shown
    // while the count runs, with what is left of it ("No fighting. Attackers withdraw in 0:45"; empty when none runs),
    // and why the battle ended when that is what ended it (the results sheet's line; else empty).
    std::string endingLine() const;
    std::string endingResult() const;
    const sim::LullRule& lull() const { return lull_; }
    bool mayWait() const;  // nobody fights, and that is the player's to choose: the Long Walk
    // The player's siege was called off (the lull or the limit): the walls are held. Called off with under a
    // kWithdrawShare of his host lost, it is a withdrawal (the results sheet's word), not a defeat; the walls are held all
    // the same. A host within kStrikeM of a door it has broken is forming up to go in (the lull holds: sim::LullRule).
    static constexpr int kWithdrawShare = 4, kStrikeM = 160;
    bool siegeCalledOff() const { return calledOff_; }
    bool siegeWithdrew() const { return withdrew_; }
    // Test hook: the gates battered in and every squad of ours sent to the capture point.
    void testStorm();
    // Test hook: the computer gives its squads no orders (its men still fight what comes, and a garrison keeps its gate).
    void testHoldComputer(bool on) { aiHeld_ = on; }
    // Test hook: what a man still carries of his satchels and his missiles (-1: as he is; sim::World::restoreLoad).
    void testLoad(sim::EntityId unit, int satchels, int ammo) { world_->restoreLoad(unit, satchels, ammo); }
    int aliveCount(const Squad& s) const;
    Standing standing(const Squad& s) const;
    V3 squadCentre(const Squad& s, bool interpolated = true) const;
    // Where a squad will stand once its orders are done: the middle of its men's marks, those given and not yet taken up (a
    // deployment's) counted, and of the men with none where they are.
    V3 headedFor(const Squad& s) const;
    int squadOf(sim::EntityId id) const { return squadOfUnit_[id - 1]; }

    // Ground height anywhere: the battlefield exactly, the rest of the continent coarsely.
    float heightAt(float x, float y) const;
    // What something at p stands on, or is above: the ground, or a deck (a
    // castle's wall-walk or stair, a bridge) under it. Where the decals under
    // a soldier (shadow, selection ring) and the order markers lie.
    float floorAt(const V3& p) const;
    // Where the ray through a pixel first meets what a man could be sent onto:
    // the ground, a deck (a wall-walk, a ramp, a bridge), or a wall's stone,
    // which puts the spot on its walk. False when it meets nothing.
    bool pickFloor(const Camera& camera, float x, float y, V3& hit) const;
    // The land without the holes blasts have dug in it (heightAt has them: sim::World::dugAt).
    float landAt(float x, float y) const;
    bool inBattlefield(float x, float y) const { return x >= 0 && y >= 0 && x <= kWorldSize && y <= kWorldSize; }
    const FarGrid& farGrid() const { return far_; }
    const FarGrid& nearGrid() const { return near_; }
    const sim::Region& region() const { return *region_; }
    const sim::Continent& continent() const { return *continent_; }
    std::shared_ptr<const sim::Continent> continentShared() const { return continent_; }
    // Continent coordinates of this battlefield's (0, 0).
    V3 origin() const { return toV3(region_->origin()); }
    // The ground of the world presented (its gates, walls, decks): the field's own region, or the borrowed world's.
    const sim::Region& worldRegion() const { return *world_->region(); }
    bool inWorld(float x, float y) const {
        const float size = static_cast<float>(worldRegion().terrain().cells()) * kCellSize;
        return x >= 0 && y >= 0 && x < size && y < size;
    }
    const std::vector<float>& heights() const { return heights_; }

    // Interpolated presentation positions.
    V3 unitPosition(size_t index) const;
    bool unitMoving(size_t index) const;
    float unitYaw(size_t index) const;  // the way he is drawn facing
    // Men drawn elsewhere than they are, for a scene (landing.h): the simulation knows nothing of it. Empty: nobody.
    struct Staged {
        V3 at;
        float yaw = 0;
        bool moving = false;
    };
    void stage(std::unordered_map<sim::EntityId, Staged> men) { staged_ = std::move(men); }
    // Water thrown up at a place, so much a call (a ship's bow).
    void smoke(const V3& at, const V3& vel, float life, float size) { emit(Particle::Kind::Soot, at, vel, life, size); }
    void spray(const V3& at, const V3& vel, float life, float size) { emit(Particle::Kind::Spray, at, vel, life, size); }
    uint32_t deathTick(size_t index) const { return deathTick_[index]; }
    // When a soldier last struck or loosed, and was last hurt (UINT32_MAX: never).
    uint32_t attackTick(size_t index) const { return attackTick_[index]; }
    uint32_t hitTick(size_t index) const { return hitTick_[index]; }
    template <typename Fn>
    void forEachProjectile(Fn&& fn) const;

    // Ground marks live in a ring: the k-th one ever added is at index k % capacity.
    const std::vector<GroundMark>& groundMarks() const { return marks_; }
    uint64_t groundMarksAdded() const { return marksAdded_; }
    // Remain slots changed since the renderer last asked (then cleared).
    std::vector<uint32_t> takeDirtyRemains();
    const std::vector<Particle>& particles() const { return particles_; }
    const std::vector<BlastLight>& blastLights() const { return blastLights_; }
    // How burnt a soldier or an engine is, 0 fresh .. 1 black (battle_fire.cpp).
    // The arrows that struck a man and stay in him, living or dead (not those in his shield: Unit::shieldArrows): the way each
    // was going, as he faced (x ahead of him, y to his left), and how far up him it went in (0 his feet .. 1).
    struct Lodged {
        uint32_t tick = 0;
        V3 way;
        float share = 0.5f;
        bool mounted = false;  // in the saddle then: it went into his mount, and stays there when they part
    };
    static constexpr size_t kMaxLodged = 10;
    const std::vector<Lodged>& lodged(size_t index) const {
        static const std::vector<Lodged> none;
        return index < lodged_.size() ? lodged_[index] : none;
    }
    float charOf(size_t index) const { return index < unitChar_.size() ? unitChar_[index] / 255.0f : 0.0f; }
    // The water's rings (a ring buffer: old ones are overwritten; the reader keeps those still spreading) and its blood.
    const std::vector<WaterRing>& waterRings() const { return rings_; }
    const std::vector<WaterDye>& waterDye() const { return dye_; }
    // The water over a point of the world presented: its surface's height and the metres of it; false on dry land.
    bool waterAt(float x, float y, float& surface, float& depth) const;
    // Centre of the fiercest fighting of the last few seconds; false if all is quiet.
    bool hotSpot(V3& at) const;
    double stepMs() const { return stepMs_; }
    // The soldiers' voices (voice.h): cues from each tick and every order.
    Voice& voice() { return voice_; }
    const Voice& voice() const { return voice_; }
    // The sound effects (sfx.h): cues from each tick, and the ambience.
    Sfx& sfx() { return sfx_; }
    const Sfx& sfx() const { return sfx_; }

private:
    Scenario scenario_ = Scenario::Ford;
    bool defend_ = false;
    // A siege the computer lays: its fighting men at the start (engines apart), and whether it has broken off (runEnemyAi).
    int besiegers_ = 0;
    bool brokeOff_ = false;
    bool aiHeld_ = false;  // (testHoldComputer)
    int stormers_ = 0;  // of besiegers_, the foot and horse (Role::Melee): who make a storm (aiBreakOff)
    bool bareWalls_ = false;
    bool few_ = false;               // SkirmishSetup::few
    uint64_t nameSeed_ = 0;
    std::vector<uint32_t> comesAt_;  // by squad: the tick before which the computer keeps it in its camp (few men's waves)
    std::vector<uint8_t> toldDead_;  // by soldier: his fall has been told (few men)
    uint32_t siegeLimit_ = 0;  // the tick by which the player's siege must have taken the town (0: none)
    V3 siegeCentre_{}, siegeOut_{};
    float siegeRadius_ = 0;
    int siegeDoors_ = 0;
    void stayOn();
    bool goneOn() const;
    int walkStage_ = -1;
    bool stays_ = false, marched_ = false, wayOn_ = false;  // (wayOn_: the last of walk_ is the road to the next place)
    V3 walkOn_, walkCentre_, foeCame_;
    bool longWalk_ = false;  // one of the March's battles: its worn road (walk_), its army drawn up on it and waiting
    const sim::Continent::City* walkTown_ = nullptr;
    std::vector<sim::Polyline> walk_;
    std::string foeName_ = "Red Hand";
    bool darkFoe_ = false;      // the other side is the Darkness's (SkirmishSetup::dark)
    sim::UnitStats fielded(sim::PlayerId owner, sim::UnitType type, bool fire) const;  // (no fear in the Darkness's men)
    void setUpFord(const SkirmishSetup& setup);
    void setUpField(const SkirmishSetup& setup);
    void setUpSiege(const sim::Continent::City& town, const SkirmishSetup& setup);
    // The player's army (what he bought, else bought for him) and the other side's, from the setup's budget.
    std::vector<Buy> playerBuys(const SkirmishSetup& setup, bool engines, int every = kFieldEngines) const;
    std::vector<Buy> foeBuys(const SkirmishSetup& setup, bool engines, int every = kFieldEngines, int pct = 100, sim::FireUse fire = sim::FireUse::None) const;
    // An army in ranks (foot in front, bowmen behind, horse on the wings, engines last) about `anchor`, facing `facing`.
    // `roster`: these squads as they stand instead (SkirmishSetup::roster), their lord among them. `skirmishers`: the
    // bowmen stand out in front of the foot (open ground: the battle opens with their arrows); `bowsAhead`: that many
    // metres before the anchor instead (a siege's bowmen, sent up ahead of the battery).
    // `mirrored`: laid out as the looking-glass image of a host facing the other way, squad for squad (Oakhaven Ford's).
    void muster(sim::PlayerId owner, const std::vector<Buy>& army, V3 anchor, V3 facing, bool lord = false, bool enginesFirst = false,
                const std::vector<CarriedSquad>* roster = nullptr, bool skirmishers = false, float bowsAhead = 0, bool mirrored = false);
    // The last squad made takes a carried squad's men: each his health, rank and kills, and the squad its full strength.
    void seatCarried(const CarriedSquad& c);
    void build(uint64_t seed, const sim::Vec3& centre, float farReachM = 0, const sim::MadeGround* ground = nullptr,
               const sim::SiteGround* site = nullptr);
    size_t siteWallsFrom_ = SIZE_MAX, siteDecksFrom_ = SIZE_MAX;
    float siteReach_ = 0;
    float laidHalf_ = 0;  // half the side of a set piece's own ground, its margin with it (0: none)
    int arena_ = 0;
    void presentPieces();
    void presentBolt(const V3& at);
    void finish();
    void spawnSquad(const std::string& name, sim::PlayerId owner, sim::UnitType type, int count, V3 centre,
                    V3 facing, bool fire = false);
    void step();
    void runEnemyAi();
    // The computer's host in the open on Normal and Hard (battle_field_ai.cpp): what it reads of the field at a look, and
    // what it has made of it. `goIn`: it comes on (else its bows shoot and its foot stands behind them); `wing`, `wingAt`:
    // the end of his line it goes in on; `bare`: by squad, his bowmen nobody guards; `foeComes`: his blades are within a
    // charge of its bow line; `bowFront`: how far toward him its bow line reaches (metres along `axis`).
    struct AiField {
        bool on = false, goIn = false, wing = false, bows = false, foeComes = false;
        // `receive`: his blades come on in a body (a third of them on the march within a charge of its front): it stands
        // to receive them. `head`: how near the foremost is to its front; `massLo`, `massHi`: the body's ends, across.
        // `letGo`: his host has quit the field; nobody is ridden down.
        // `charge`: and its head has come on kChargeCome since it was first seen (a line being set a few strides forward
        // is not a charge: ground is not left for that).
        // `hisBowsBusy`: he has no bowmen left standing free (half of them or more are fighting, broken or gone).
        bool receive = false, letGo = false, charge = false, hisBowsBusy = false;
        V3 armyAt, foeAt, axis{1, 0, 0}, across{0, 1, 0}, wingAt;
        float hisReach = 0, bowFront = 0, head = 1e30f, massLo = 0, massHi = 0;
        // Ground it has chosen to stand on (aiGround): its bowmen draw up there, and the foot about them as ever.
        bool stand = false;
        V3 standAt;
        std::vector<uint8_t> bare;
    };
    AiField aiReadField(bool siege);
    // Ground worth a walk, weighed at each look until it has gone in: a crest the foe must come up at (nearer to it than to
    // him), firm ground with soft ground before it, the edge of a wood on its own side for its bowmen. Worth it only if its
    // bows reach him from there, or he is coming on and it can be there first; each metre of the walk costs. Chosen once,
    // told on the strip, and given up if he does not come and its bows reach nobody from it for half a minute.
    // 0: none worth it; 1: a crest; 2: behind soft ground; 3: a wood's edge. `myReach`: its bows' reach.
    int aiGround(const AiField& field, float myReach, V3& at) const;
    // Its orders for one squad of foot, horse, bowmen or engines by that reading. False: the squad is handled as every
    // computer seat handles one (aiFight).
    bool aiFieldSquad(size_t squad, const AiField& field);
    // A computer side with engines at a standing gate of the other's: where its battery nearest `from` is and the gate being
    // battered. Its other squads escort the battery nearest them (aiEscort) until the gate is down.
    bool aiSiege(sim::PlayerId owner, const V3& from, V3& engines, V3& gate) const;
    // A gate the computer's engines may be sent at: in a siege with a capture point, only the besieged town's own doors (its
    // outer wall's and its bailey's), not a neighbouring town's that the field happens to hold; else any (aimEngines' scope).
    bool siegeGate(size_t gate) const;
    // A second battery (another is nearer the gate) with the foe's men on a wall-walk in its reach: it shells them, unordered.
    bool aiShellsWalls(const Squad& s) const;
    // The computer's siege is spent (kSpentPct of its fighting men or fewer stand): it marches off. True once it has.
    bool aiBreakOff();
    void aiEscort(size_t squad, const V3& engines, const V3& gate);
    // A computer's squad with the fire option spends it on timber, by orders a player could give (battle_modes.cpp):
    // its archers with fire arrows left are sent, two to a work, at the foe's standing works within kBurnReachM that
    // are not yet alight (and taken off one once it burns: the fire does the rest); its riders with a bottle, one to a
    // run, at a palisade or an abatis that bars horse. True while men of it are at that: the squad is left to it. Only
    // works a foe holds (never a bystander town's), and only those near where the squad already stands; a squad whose men
    // have been at it kBurnStallTicks with nothing loosed or thrown (a ditch, a wall or water in their way) gives it up
    // for kBurnRestTicks. One rule for a Skirmish's host and a Conquest lord's stack (runEnemyAi, conquestAi).
    static constexpr float kBurnReachM = 85.0f;
    static constexpr uint32_t kBurnStallTicks = 20 * 30, kBurnRestTicks = 60 * 30;
    bool aiBurn(size_t squad);
    struct BurnWatch {
        uint32_t since = 0, restUntil = 0;  // when its store was last seen to shrink (0: not at it); given up until
        int left = -1;                      // its store then
    };
    std::vector<BurnWatch> aiBurnWatch_;  // by squad
    // A town the computer besieges, with no battery at work on a door of the ring now fought for: the squad goes in (the
    // order a click on the door gives: attackGate), and on the pole's ground hunts whoever still holds it. False when it
    // besieges nothing, or the ring has no door.
    bool aiStorm(size_t squad);
    // Oakhaven Ford as the computer plays it (battle_isle.cpp): true when the squad has its orders from it.
    bool aiIsle(size_t squad);
    // Where the army's foot stands against `foe`: how far toward it the front reaches (metres along `dir`), false with no foot.
    bool footFront(sim::PlayerId owner, const Squad& except, const V3& dir, float& front) const;
    // A squad of the owner's well behind this one (aiFight's massing): it would arrive piecemeal, ahead of the rest.
    bool armyStrung(const Squad& s, const V3& dir) const;
    void collectEvents();
    void lodge(size_t index, const sim::Unit& u, const V3& at, const V3& dir, uint32_t tick);
    void applyImpacts(const std::vector<sim::ImpactEvent>& events, const sim::World& source, V3 shift, bool own);
    // Each tick's deaths, seen and heard (battle_deaths.cpp): blood rain, smoke, sound effects.
    void presentDeaths();
    void presentThaw();         // a town's frost breaking (battle_thaw.cpp)
    bool darkBlood_ = false;    // whoever is bleeding just now is one of the Darkness's: his drops and marks are black
    // What burns, seen (battle_fire.cpp): flames, embers and smoke over every square alight and on every tree, shrub
    // and log, men and timber alight, what smoulders after; an oil bottle's shatter, a powder blast, a fireball's burst.
    void presentFire();
    void presentSceneryFire(float thin);
    void presentShatter(const V3& pos, float reach);
    void presentBlast(const V3& pos, float reach, uint32_t seed, bool powder);
    void throwFragments(const V3& pos, float reach, uint32_t seed, int count, bool smoky);  // burning pieces, each with its trail
    void emitLater(Particle::Kind kind, float wait, V3 pos, V3 vel, float life, float size);
    void flamesOn(const V3& foot, float radius, float height, float fierce, const V3& vel, uint32_t seed);
    // A puff of a blast's fire: `bright` 0 a dull one at its rim .. 1 one of its heart; `fiery`: a fireball's, which
    // burns longer before it is smoke (the particle shader reads both from its seed).
    void emitBlast(const V3& pos, const V3& vel, float life, float size, float bright, bool fiery);
    void addMark(GroundMark::Kind kind, V3 pos, float yaw, float size, uint32_t seed);
    void emit(Particle::Kind kind, V3 pos, V3 vel, float life, float size);
    // The water (battle_water.cpp). An event that fell in or on it is shown by the water and not by the ground (true):
    // a ring and spray, a stone's column, a fire's steam, a struck man's blood in it and the splash of his fall. Each
    // tick: the waders' rings and wakes, the wounded dripping, the dye going downstream.
    bool presentInWater(const sim::ImpactEvent& e, const V3& pos, const sim::Unit* victim, const V3& body);
    void stepWater();
    void noteWound(const sim::Unit& victim);
    void ring(const V3& at, float size, float delay = 0);
    void splash(const V3& at, float size, const V3& travel);
    void waterColumn(const V3& at, float reach);
    void steam(const V3& at, float reach);
    void dyeWater(const V3& at, float amount);
    void updateParticles(float seconds);
    void moveSquad(const Squad& squad, const V3& to);
    // Men sent through a gate (they hack at it while it stands). Through a foe's, from outside, the order carries on to the
    // ground behind it (groundBehind) and they hold that until told otherwise.
    void stormGate(sim::PlayerId owner, const std::vector<sim::EntityId>& through, Formation formation, int gate);
    // The ground a gate guards: the courtyard of the town whose walls it is in, or for an inner bailey's gate the open
    // ground behind its doors. False where there is none.
    bool groundBehind(int gate, V3& at) const;
    // Soldiers marching as one formation to `to`: facing `face` there when
    // given, else the way they march.
    // `force`: a force march, deaf to the enemy on the way.
    void tellFormation(sim::PlayerId owner, const std::vector<sim::EntityId>& men, Formation formation);
    // Calls for help as the world made them (World::helpCalls): heard, shown and told for the local side's; the computer's
    // squads sent to its own (aiAnswer), since they always have an order in hand and the world sends only free men.
    void collectCalls();
    void aiAnswer(const sim::HelpCall& call);
    // The computer's choice of formation, by the same rules the player has (world_formation.cpp): a square against horse
    // coming, loose order under arrows it cannot answer, else its kind's own.
    // The formation the moment asks for (Normal and Hard). True while it stands in a ring (AiMemo::ringUntil): no other order.
    bool aiFormation(size_t squad);
    bool aiHornsServe(const Squad& s, const V3& c, size_t men) const;
    bool aiRing(size_t squad, const std::vector<sim::EntityId>& alive, const V3& c, bool fighting);
    std::vector<Call> calls_;
    void moveGroup(sim::PlayerId owner, std::vector<sim::EntityId> units, Formation formation, const V3& to,
                   const V3* face, const V3& fallbackFacing, bool force = false, bool besideOthers = false);
    // Who goes where, and faces which way.
    struct MarchOrder {
        sim::EntityId id;
        V3 target, face;
        // His place in the arrangement, where keepClear has stood him off it round a tree, a rock or a log (`stoodOff`): the
        // place is what the shape remembers (Slot::pos), so the next ground they are sent to has them as they were set out and
        // not bent round a thing that is no longer there.
        V3 place = {};
        bool stoodOff = false;
    };
    // The block (blockLayout) of a big army, men placed by post and then by where they stand.
    static bool blockFits(Formation formation, int count);
    bool standsTooWide(const std::vector<sim::EntityId>& units) const;
    std::vector<MarchOrder> planBow(const std::vector<sim::EntityId>& units, Formation formation, const V3& to, const V3& facing) const;
    std::vector<MarchOrder> planBlock(const std::vector<sim::EntityId>& units, const V3& to, const V3& facing, int front = 0) const;
    // A formation at `to`: the soldiers nearest the front take the front
    // ranks, keeping their order left to right, so no one crosses another.
    std::vector<MarchOrder> planFormation(const std::vector<sim::EntityId>& units, Formation formation, const V3& to,
                                          const V3& facing, int front = 0) const;
    // An arrangement moved to `to` and turned to face `facing`; within each
    // squad the men take its places by the least walking in all, so none
    // crosses another and no squad takes another's.
    std::vector<MarchOrder> planShape(const Shape& shape, const std::vector<sim::EntityId>& units, const V3& to,
                                      const V3& facing) const;
    // The arrangement of these soldiers: each where he was last sent (the
    // order's men together, moved to where they now stand), else where he is.
    Shape shapeOf(const std::vector<sim::EntityId>& units) const;
    // Places on a rock, a tree or a house moved just clear of it, where a man can stand.
    void ownGround(std::vector<MarchOrder>& plan, const V3& facing, sim::PlayerId owner) const;
    void keepClear(std::vector<MarchOrder>& plan) const;
    // The selection's march (or these of it): as they stand or in its formation.
    std::vector<MarchOrder> planSelection(const std::vector<sim::EntityId>& units, const V3& to, const V3& facing, int front = 0) const;
    void marchSelection(const std::vector<sim::EntityId>& units, const V3& to, const V3* facing, bool force, int front = 0);
    // The orders out, everyone arriving together at the slowest one's pace
    // (times `pace`), all on the one route from `from` to `to`; and where each
    // was sent remembered (slots_).
    void sendMarch(sim::PlayerId owner, const std::vector<MarchOrder>& plan, const V3& from, const V3& to, const V3& front, float pace,
                   bool force);
    std::vector<FormationSlot> placeFormation(const std::vector<sim::EntityId>& units, Formation formation, const V3& to,
                                              const V3& facing) const;
    V3 centreOf(const std::vector<sim::EntityId>& units) const;
    V3 selectionFacing() const;
    void refreshSelection();
    // The nearest living soldier under the finger (index), or -1.
    int unitAt(const Camera& camera, float x, float y, float pixelScale) const;
    void updateGhost();
    // The computer's orders: the same as moveSquad, but a squad already on
    // its way to about the same place keeps its route (routes cost time).
    void steerSquad(const Squad& squad, const V3& to);
    // Where riders should ride to take a foe locked in melee in the flank or
    // rear; false when there is none (or they are already on its back).
    bool flankPoint(const Squad& riders, V3& out) const;
    void issue(sim::PlayerId player, sim::EntityId unit, sim::Command::Type type, const V3& target);
    // The player just gave these soldiers an order (their markers show a while).
    void markOrdered(const std::vector<sim::EntityId>& units);
    void say(const std::string& notice);
    // An order that cannot be done: the notice, and the refusal's sound.
    void refuse(const std::string& notice) {
        say(notice);
        sfx_.ui(Sound::OrderRefuse);
    }
    // An order given (or a squad selected): the men answer, and a sound of its own says it was taken, voices or none.
    void answer(Situation s, const std::vector<sim::EntityId>& who) {
        voice_.order(s, *world_, who);
        sfx_.ui(s == Situation::Selected ? Sound::Select : Sound::OrderConfirm);
    }
    // The strip of events (events()), called once after each step of the world.
    void observeSquads();
    size_t deedsTold_ = SIZE_MAX;  // of the conquest's (none: this one's are not looked at yet)
    void announce(const std::string& text, bool tidings = false);
    void collectTactics();
    sim::EntityId lordOf(sim::PlayerId owner, bool controllableOnly) const;
    int idleCursor_ = -1;                     // the squad the idle key last chose
    std::vector<uint32_t> aiAnswering_;       // by squad: the tick until which the computer leaves it to its answer
    // Of these, the one nearest p.
    sim::EntityId nearestOf(const std::vector<sim::EntityId>& ids, const V3& p) const;
    // Sieges: the town's gates belong to its defenders.
    void holdGates(sim::PlayerId holder);
    // The squad's orders at a gate: engines and bombers shoot at it, the rest go through it.
    void attackGate(const Squad& squad, int gate);
    void attackGateWith(sim::PlayerId owner, const std::vector<sim::EntityId>& units, Formation formation, int gate);
    // Enemy catapults: the player's gate when they besiege, else the nearest foe in reach.
    void aimEngines(const Squad& s);

    std::shared_ptr<const sim::Continent> continent_;
    std::shared_ptr<const sim::Region> region_;
    FarGrid far_, near_;
    std::unique_ptr<sim::World> ownWorld_;  // the battle's own world, if it has one
    sim::World* world_ = nullptr;           // the world it presents: its own, or one it borrows (borrow)
    std::vector<float> heights_;
    std::vector<Squad> squads_;
    std::vector<int> squadOfUnit_;  // indexed by EntityId - 1
    std::vector<sim::Command> pending_;
    // The orders a gesture gives are gathered by an OrderScope: the outermost one, when it ends, settles what came into
    // pending_ since it began (battle_orders.cpp): flagged to append to the queues if the gesture was Shift's.
    // `append`: the gesture's orders are added to the queues (Shift).
    class OrderScope {
    public:
        OrderScope(Battle& b, bool append) : b_(b), first_(b.pending_.size()), outer_(b.scopeDepth_++ == 0) {
            if (outer_) b.appending_ = append;
        }
        ~OrderScope() {
            --b_.scopeDepth_;
            if (!outer_) return;
            // (Hurried, or breaking away: at a run.)
            // Hurried to a place, not at a foe: Go, deaf to the enemy on the way.
            const auto begun = b_.pending_.begin() + static_cast<std::ptrdiff_t>(first_);
            const bool go = b_.hurry_ && std::all_of(begun, b_.pending_.end(), [](const sim::Command& c) { return c.type == sim::Command::Type::Move; });
            for (size_t i = first_; i < b_.pending_.size(); ++i) b_.pending_[i].run |= b_.hurry_, b_.pending_[i].force |= go;
            b_.settleOrders(first_);
            b_.appending_ = false;
        }
        OrderScope(const OrderScope&) = delete;
        OrderScope& operator=(const OrderScope&) = delete;

    private:
        Battle& b_;
        size_t first_;
        bool outer_;
    };
    int scopeDepth_ = 0;
    bool hurry_ = false;
    bool appending_ = false;
    // Held orders (setPlanning): a man's command, or a conquest's far march of squads; in the order given.
    struct Planned {
        sim::Command cmd;
        uint32_t man = 0;  // conquest: the man (a unit's id there is made anew when the men are put back)
        uint32_t seq = 0;
        bool far = false;
        std::vector<uint32_t> armies;  // far: the squads marched
        V3 to;
    };
    bool planning_ = false;
    std::vector<Planned> plan_;
    uint32_t planSeq_ = 0;
    sim::EntityId unitOfPlanned(const Planned& p) const;
    void plannedRoutes(std::vector<RouteIn>& routes) const;  // pathLines: the legs held
    void settleOrders(size_t first);
    std::vector<V3> wayFor(const sim::Unit& u, const V3& from, const V3& to) const;
    mutable std::map<std::array<int32_t, 5>, std::vector<V3>> ways_;
    mutable const sim::World* wayWorld_ = nullptr;
    mutable uint32_t wayTick_ = 0;
    void queuedRoutes(std::vector<RouteIn>& routes) const;  // pathLines: the legs of the queues
    std::vector<sim::EntityId> selection_;  // ascending, so orders go out in one order everywhere
    std::vector<float> manBoxes_;  // setManBoxes
    std::vector<uint8_t> selectedFlag_;     // by EntityId - 1
    Formation selFormation_ = Formation::Line;
    bool selKeep_ = true;  // as they stand (keepShape), not selFormation_
    Inspected inspected_;
    sim::EntityId inspectedUnit_ = 0;  // the unit of the world he is, awake (Conquest), or the unit looked at
    // Conquest (battle_conquest.cpp). The selection there is of men (their ids), so that it holds through a man's
    // boarding and landing; selection_ is what it is of the world's units now.
    sim::Conquest* conquest_ = nullptr;
    std::vector<uint32_t> selMen_;
    std::vector<uint32_t> manOfUnit_;      // by EntityId - 1: the man a unit is (0: none)
    uint32_t selStack_ = 0;
    // Who an order is for, and where it goes as a march of squads (marchOrder): the one place an order of the
    // selection becomes the conquest's rather than the world's.
    bool marchOrder(const V3& to, bool wholly = false);
    static bool beyondReach(const V3& from, const V3& to);  // more than kLocalReachM off
    void marchArmies(std::vector<uint32_t> armies, const V3& to);  // the one place a march of squads is made
    void submitMarch(const std::vector<uint32_t>& armies, int32_t cx, int32_t cy);
    ManPick manPick(const Camera& camera, float x, float y, float pixelScale) const;
    void applySelection(std::vector<sim::EntityId> units);
    void keepSelectedMen();
    // Everything held by unit id (squads, selection, ids kept by place, held orders) let go: the world those ids were of
    // is gone or no longer presented (borrow, forgetMen). Each army's formation and facing are kept by army.
    void dropUnits();
    void dropUncontrollable();  // the selection less any man not the local side's to order
    int squadOfArmy(uint32_t army) const;
    void inspect(Inspected what);
    struct Memo {  // what a squad keeps between frames, by army: the squads are made afresh from the conquest each frame
        Formation formation = Formation::DoubleLine;
        V3 facing{1, 0, 0};
    };
    std::map<uint32_t, Memo> armyMemo_;
    std::map<uint32_t, int> squadOfArmy_;
    Shape selShape_;       // a recalled group's arrangement, until the selection changes
    // Where each soldier was last sent in a march (by EntityId - 1), the way
    // he was to face there and the front of the whole, and which order it was.
    // (His place in the arrangement: where an obstacle stood him off it, MarchOrder::place, not the ground he took instead.)
    struct Slot {
        V3 pos, face, front;
        uint32_t order = 0;  // 0: never sent
    };
    std::vector<Slot> slots_;
    uint32_t marches_ = 0;
    std::array<Group, kGroupSlots> groups_;
    Drag drag_;
    bool mouseScheme_ = false;
    OrderMode orderMode_ = OrderMode::Normal;
    bool stoneAimed_ = false;  // aimHover: the pointer is over ground a click would shell
    V3 stoneAim_;
    bool forceKey_ = false, marchKey_ = false;
    std::vector<uint32_t> orderTick_;  // by EntityId - 1: when the player last ordered him
    std::vector<uint32_t> seenGen_;    // by EntityId - 1: which man of the place the world has given (World::generation) this holds
    std::string notice_;
    uint32_t noticeTick_ = 0;
    std::vector<Event> events_;
    uint32_t eventClock_ = 0, ordersGiven_ = 0;
    int poleRising_ = 0;  // the isle's pole at the last look: 0 nobody's flag climbing, 1 ours, 2 theirs (observeSquads)
    struct SquadWatch {
        int alive = -1;  // -1: not seen yet
        bool broke = false;
        uint32_t brokeAt = 0;
    };
    std::map<uint32_t, SquadWatch> squadWatch_;  // by army (a Conquest's) or squad
    bool hadArmy_ = false;  // a Conquest: the local side has had an army standing
    uint32_t quitSeen_ = 0;  // a Conquest: the tick of the last stack told of as quitting a field
    bool paused_ = false;
    bool resultsCued_ = false;
    int stillFrames_ = 0;  // frames not stepped (deployment, a pause): the ambience is still worked out
    int speed_ = 1;
    float slow_ = 1;
    V3 zoneCentre_{};
    float zoneRadius_ = 0;
    double accumulator_ = 0;
    double stepMs_ = 0;
    uint32_t fxSeed_ = 1;

    std::vector<V3> prevUnitPos_;
    std::unordered_map<sim::EntityId, Staged> staged_;
    std::vector<uint32_t> deathTick_;  // UINT32_MAX while alive
    std::vector<uint32_t> attackTick_, hitTick_;
    bool alphaSet_ = false;
    float alphaOver_ = 0;
    std::vector<std::pair<int32_t, int32_t>> readied_;  // melee cooldown and reload before the tick
    std::vector<std::pair<sim::EntityId, V3>> prevProjectilePos_;  // sorted by id
    std::vector<GroundMark> marks_;
    uint64_t marksAdded_ = 0;
    std::vector<uint32_t> dirtyRemains_;
    std::vector<uint8_t> dirtyFlag_;
    std::vector<Particle> particles_;
    struct Recent {
        V3 pos;
        uint32_t tick;
        float weight;
    };
    std::vector<Recent> recent_;
    sim::PlayerId local_ = kPlayer;  // localSide()
    Voice voice_{kPlayer};
    Sfx sfx_{kPlayer};
    struct Smoulder {
        sim::EntityId unit;
        uint32_t since;
    };
    std::vector<Smoulder> smouldering_;  // the burned, still smoking
    std::vector<Smoulder> spurting_;     // those who lost a limb or a head just now
    // The fires as they are drawn (battle_fire.cpp): places that smoke on after a fire or a blast, how much of the
    // burnt ground has been seen to go out, how burnt each man or engine is and until when he is alight.
    struct Smoker {
        V3 pos;
        uint32_t from, until;
        float spread, puff;  // metres about the place it rises from, and the size of a puff
        uint32_t every;      // ticks between puffs
    };
    std::vector<BlastLight> blastLights_;
    std::vector<Smoker> smokers_;
    size_t burntSeen_ = 0;
    uint32_t burntEpochSeen_ = 0;
    std::vector<uint8_t> unitChar_;
    std::vector<std::vector<Lodged>> lodged_;
    std::vector<uint32_t> aflameUntil_;
    uint32_t particleSeed_ = 1;
    std::vector<WaterRing> rings_;
    uint64_t ringsAdded_ = 0;
    std::vector<WaterDye> dye_;
    struct Bleeder {
        sim::EntityId unit;
        uint32_t until;  // the tick his wound stops dripping
        V3 last;         // where he left his last drop
        float gap;       // metres to the next
    };
    std::vector<Bleeder> bleeders_;  // the wounded leaving a trail (battle_water.cpp)
    CapturePoint capture_;
    // The blows the local side took with the ground or its facing against it, by what it was (battle_tactics.cpp).
    struct Ills {
        int water = 0, flank = 0, mud = 0, uphill = 0;
    } ills_;
    std::string defeatAdvice(const Result& r) const;
    // The end (battle_end.cpp): the rout rule, when the battle was decided, and the squads that ever broke.
    sim::RoutRule rout_;
    // The lull and the limit (sim::LullRule): what it called (Ending), the flag as it stood a step ago.
    enum class Ending : uint8_t { None, SiegeOff, Flag, Field };
    sim::LullRule lull_;
    Ending ending_ = Ending::None;
    bool endingByLimit_ = false;
    bool calledOff_ = false, withdrew_ = false;
    int32_t lastFlag_ = 0, bestFlag_ = 0;
    // Who loses if the battle is called now (the side whose work it was to come on), and how.
    Ending lullVerdict(sim::PlayerId& loser) const;
    void callBattle();
    std::vector<sim::HostSquad> hosts_;
    uint32_t decidedTick_ = UINT32_MAX;
    using Captive = SkirmishSetup::Captive;
    Captive captive_ = Captive::None;
    bool easyWalk_ = false;  // SkirmishSetup::easy, for the demon's strength
    struct Finale {
        sim::Vec3 stoodAt;    // the demon: the spot it has been about, and for how many looks, with nobody in reach
        int pass = 0;
        sim::EntityId hunted = sim::kNoEntity;
        sim::Vec3 barredAt;   // where it could not get at a man, and till when it lets that place be
        uint32_t barredUntil = 0;
        uint32_t emptied = 0, begun = 0, risen = 0, freed = 0, gathering = 0, burst = 0;  // ticks
        sim::EntityId demon = sim::kNoEntity;
        V3 girlFrom, freedAt;
    } finale_;
    mutable V3 freedTo_;  // (only how the two are shown)
    mutable bool freedFacing_ = false;
    bool stepFinale();
    int finaleOutcome() const;
    std::string finaleLine() const;
    std::vector<uint8_t> everBroke_;
    std::vector<int32_t> startRank_;  // by EntityId - 1: each man's rank when the battle began (finish)
    std::vector<int32_t> startKills_;  // by EntityId - 1: the kills he brought to it (a march's men carry theirs: seatCarried)
    bool deploy_ = false;
    void judge();
    void pursue();
    void placeCapturePoint(const sim::Continent::City& town, sim::PlayerId keeper);
    std::unique_ptr<BattleMode> mode_;
    std::vector<uint8_t> foreign_;  // by EntityId - 1: an ally's soldiers (setForeign)
    // The computer's memory of each squad it handles (aiFight): where it was
    // at its last look, how many looks it has stood stuck, and how many more
    // it spends marching round to its goal (a foe across a cliff is no foe);
    // a pack of scavengers, whether it was raiding at the last look and the
    // tick before which it rests (aiRaid).
    struct AiMemo {
        V3 last;
        int still = 0, detour = 0;
        int retreat = 0;  // looks left falling back to mend
        int waited = 0;   // looks spent waiting for the army to close up
        int rested = 0;   // looks before it may wait again (a laggard stuck behind a cliff must not stall the army)
        bool raiding = false;
        uint32_t restUntil = 0;
        bool guardAsked = false;             // a dwarf or a wizard: a squad of foot told to guard him (once)
        bool mined = false, mining = false;  // a dwarf: his choke looked for (once), and his trap laid and watched
        V3 mineAt;
        int stormDoor = -1;       // a siege: the door it chose to go in by (aiStorm), the door it was last sent at,
        int stormGate = -1;       // and when it may be sent again
        uint32_t stormAgain = 0;
        int bridge = -1;  // Oakhaven Ford: the bridge it goes round by, once it has set off for it; and how far it has got
        int flank = 0;    // (0 to its own end, 1 over, 2 across and loose)
        int ride = -1;    // horse in the open: the foe's bow squad it rides at (battle_field_ai.cpp; -1: none)
        int meet = -1;    // ... and the squad of his horse it has gone to meet
        uint32_t ringUntil = 0, ringAgain = 0;  // foot with foes on every side: it stands in a ring until then, and forms none before
    };
    AiSkill aiSkill_ = AiSkill::Normal;
    mutable bool aiDryFoes_ = false;  // pickFoe leaves out the men standing in water (aiIsle: nobody wades in after them)
    bool aiAssault_ = false;      // the computer's host has gone in (runEnemyAi: the bows first, then all together)
    uint32_t aiDuelSince_ = 0;    // when its bows first loosed (0: not yet)
    uint32_t aiAssaultTick_ = 0;  // when it went in (0: not yet)
    int aiDuelMine_ = 0, aiDuelHis_ = 0;  // the living of each host at its first look: what the exchange of arrows is reckoned from
    bool rallyAim_ = false;               // the Rally key is held: its ring is drawn (rallyRing)
    int aiBareLooks_ = 0;                 // looks running at which the foe's bowmen stood with nobody guarding them
    int aiWing_ = 0;              // the wing of the foe's line it goes in on (-1, 1; 0: not chosen)
    int aiStandKind_ = 0;         // the ground it has taken (aiGround; -1: given up, 0: none yet)
    V3 aiStand_;                  // ... and where
    bool aiEasyGone_ = false;     // Easy's wait is over early (a quiet field's count has run kEasyLullTicks)
    int aiBowsFirst_ = 0;         // the most bowmen he has been seen to have (his bows are "busy" when half of that stand free no more)
    int aiStandIdle_ = 0;         // looks at which that ground did nothing for it
    bool aiReceive_ = false, aiCharge_ = false;  // its last reading of his blades (aiPlan)
    bool aiHeadSeen_ = false;     // a body of his is coming on, and where along the field its head was when first seen
    float aiHeadFirst_ = 0;
    std::vector<AiMemo> aiMemo_;
    std::map<uint32_t, AiMemo> armyAi_;  // the computer's memory of each squad (aiMemo_), by army, kept across the frames' fresh squads
    // The per-soldier presentation state grown for soldiers raised mid-battle.
    void growUnits();
};

template <typename Fn>
void Battle::forEachProjectile(Fn&& fn) const {
    const float a = alpha();
    size_t prev = 0;
    for (const sim::Projectile& p : world_->projectiles()) {
        const V3 now = toV3(p.pos);
        while (prev < prevProjectilePos_.size() && prevProjectilePos_[prev].first < p.id) ++prev;
        const V3 before =
            prev < prevProjectilePos_.size() && prevProjectilePos_[prev].first == p.id ? prevProjectilePos_[prev].second : now;
        fn(p, lerp(before, now, a), toV3(p.vel));
    }
}

}  // namespace illyria::game
