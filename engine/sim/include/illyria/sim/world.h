#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <map>
#include <span>
#include <unordered_map>
#include <utility>
#include <tuple>
#include <vector>

#include "illyria/sim/edges.h"
#include "illyria/sim/fixed.h"
#include "illyria/sim/gait.h"
#include "illyria/sim/nav.h"
#include "illyria/sim/region.h"
#include "illyria/sim/rng.h"
#include "illyria/sim/terrain.h"
#include "illyria/sim/vec3.h"

namespace illyria::sim {

using EntityId = uint32_t;
using PlayerId = uint8_t;

inline constexpr EntityId kNoEntity = 0;
inline constexpr int32_t kTicksPerSecond = 30;
inline constexpr Fixed kTickDt = Fixed::fromRatio(1, kTicksPerSecond);
// A flier's flight cycle (World::updateFlight): a ground run at this times
// its walking pace to take off, a tick of stamina spent for each tick in the
// air, and one restored for every kFlierRestTicks resting on the ground (half
// the rate flight spends it). The conquest marches fliers at its long-run pace.
inline constexpr Fixed kTakeoffRunPace = Fixed::fromRatio(3, 2);
inline constexpr uint32_t kFlierRestTicks = 2;

enum class ProjectileKind : uint8_t {
    Arrow,     // sticks where it lands, blocked by shields
    Bomb,      // a satchel charge: laid, it lies still until a blast or fire sets it off (a burning fuse, then it explodes)
    Fireball,  // explodes on any impact
    Debris,    // something thrown by an explosion (or a deflected arrow); settles as a remain
    Stone,     // a catapult's boulder: a high arc, a smash where it comes down, and then it bounces and rolls on (world_boulder.cpp)
    Molotov,   // a bottle of burning oil: no blast; shatters into a patch of burning ground that burns men and timber and sets off satchels (world_fire.cpp)
};

// Persistent physical leftovers (docs/GAME_DESIGN.md §5.5). They are part of
// the simulation so every peer sees the same battlefield and explosions can
// throw them about again. A Blade is a sword, axe or spear a scavenger took
// from a body and threw (world_scavenge.cpp): it lies where it lands, to be
// taken up again. (A body's own blade is not a remain: it stays with him
// until taken, Unit::looted.)
// Timber (world_works.cpp): a Beam (a post, a log, a tree's trunk), a Plank (a board, a stake) and a Splinter, thrown when
// a work, a gate, an engine or a house's framing is broken; they lie where they land and float on water.
enum class RemainKind : uint8_t { None, Arrow, Head, Arm, Leg, Bone, Torso, Chunk, Blade, Beam, Plank, Splinter };
inline bool isTimber(RemainKind k) { return k == RemainKind::Beam || k == RemainKind::Plank || k == RemainKind::Splinter; }

// What a weapon does to flesh (docs/GAME_DESIGN.md §5.5, the death matrix):
// how the killing blow decides the body that is left, and the sound it makes.
enum class DamageType : uint8_t { Slash, Cleave, Blunt, Pierce, Explosive, Fire };
// How a soldier died (world_death.cpp): fell whole, lost a limb or his head,
// was blown (or hacked) to pieces, was shot dead, or burned.
enum class DeathKind : uint8_t { None, Fell, Severed, Gibbed, Pierced, Charred };
const char* damageTypeName(DamageType t);
const char* deathKindName(DeathKind k);

struct Explosive {
    Fixed radius;
    int32_t damage = 0;      // at the centre, falling off linearly to the edge
    Fixed impulse;           // m/s given to a 1-mass body at the centre
    int32_t fuseTicks = 0;   // bombs only
    Fixed bounce;            // vertical restitution for bombs
};

struct RangedWeapon {
    Fixed muzzleSpeed;        // metres/second; zero means the unit has no ranged attack
    int32_t reloadTicks = 0;  // ticks between shots
    int32_t drawTicks = 0;    // ticks drawn and aimed at a fresh mark before the first shot (the reload covers later ones)
    int32_t damage = 0;       // direct-hit damage (arrows)
    Fixed dispersionAt100m;   // radius of the dispersion circle at 100 m for a rank-0 unit
    Fixed autoRange;          // idle units shoot at enemies within this range; zero disables
    Fixed maxRange;           // farther targets are approached on foot before shooting
    Fixed minRange;           // nearer targets are not shot at (a catapult would hit itself)
    ProjectileKind kind = ProjectileKind::Arrow;
    DamageType damageType = DamageType::Pierce;
    Explosive explosive;      // bombs and fireballs
    // Missiles carried into battle, none made there (zero: as many as he likes, a bowman's quiver). A man with a
    // store is thrifty with it on his own (World::worthAShot) and out of it has only his hands.
    int32_t ammo = 0;
};

struct MeleeWeapon {
    int32_t damage = 0;  // zero means the unit cannot fight in melee
    Fixed reach;         // gap between the two units' edges at which blows land
    int32_t cooldownTicks = 0;
    Fixed knockback;              // m/s given to a 1-mass target
    int32_t bonusVsMountedPct = 0;
    DamageType damageType = DamageType::Slash;
    bool spear = false;  // long enough to reach a rider in his saddle (world_mounts.cpp)
};

// A physical shield covering a frontal arc (§3.2). Blows and arrows from
// inside the arc are blocked with this probability; flanks are unprotected.
struct Shield {
    Fixed blockChance;  // 0..1; zero means no shield
    Fixed arcCos = Fixed::fromRatio(1, 2);  // cos(half-angle): 0.5 == 120 degree cone
};

struct Healing {
    int32_t amount = 0;  // zero means not a healer
    Fixed range;
    int32_t cooldownTicks = 0;
    int32_t charges = 0;
};

// Melee damage bonuses by ground, after Warlords' terrain bonuses.
struct TerrainBonus {
    int32_t openPct = 0;   // flat ground
    int32_t hillsPct = 0;  // slopes
};

// A scavenger (world_scavenge.cpp): with no orders he holds and fights like
// anyone; ordered to raid (Command::Raid) he runs his own fight from there,
// taking what lies about the field (a satchel, a blade, a head, a limb) and
// hurling it at the soft and the straggling, as far as he can see.
struct Scavenging {
    Fixed sight;              // zero: not a scavenger. How far he sees, raiding: things to take, men, threats
    Fixed throwSpeed;         // m/s off his hand
    Fixed throwRange;         // the farthest he throws from
    Fixed dispersionAt100m;   // as a bow's, for a recruit
    int32_t windupTicks = 0;  // drawing back before the throw
};

// Satchel charges a unit carries to lay (world_satchels.cpp): each lies
// where it is put until a blast or fire reaches it.
struct Satchels {
    int32_t count = 0;        // carried into battle; zero: none
    Explosive charge;         // each one's blast
    int32_t layTicks = 0;     // between one laid and the next
};

struct UnitStats {
    uint8_t type = 0;  // UnitType, for presentation
    Fixed radius;
    Fixed height;
    Fixed moveSpeed;  // metres/second
    int32_t maxHp = 1;
    RangedWeapon ranged;
    MeleeWeapon melee;
    Fixed aggroRange;  // idle units close to melee with enemies within this range
    Shield shield;
    Healing healing;
    TerrainBonus terrain;
    Gait gait = Gait::Foot;  // speed over each kind of ground (gait.h)
    // Fliers walk by default. They take off only for long moves, after a
    // ground run, cruise over the terrain, tire, and must land to recover.
    // They never fight from the air.
    Fixed flyAltitude;       // cruising height above ground; zero for ground units
    Fixed flySpeed;          // airspeed (moveSpeed is their ground speed)
    Fixed takeoffRun;        // ground run before lifting off
    Fixed minFlight;         // shorter moves are walked
    int32_t staminaTicks = 0;  // flight time on a full rest
    // On foot: how fast he goes flat out, and the ticks of it he has in him on a full rest (World::breaksIntoRun). Zero: he
    // never runs (horse and wings have paces of their own; the dead only walk).
    Fixed runSpeed;
    int32_t windTicks = 0;
    Fixed mass = Fixed::one();
    bool mounted = false;
    // The beast under a rider has a life of its own (world_mounts.cpp); maxHp is then the rider's. Zero: no such pair.
    int32_t mountHp = 0;
    bool bleeds = true;  // false: bones and dust instead of blood
    // Morale (world_morale.cpp): how hard shocks shake it, in percent of a
    // man's; 0 never breaks (the mindless dead, heroes).
    int32_t moraleShockPct = 100;
    int32_t dread = 0;  // the heart each of his blows takes out of whoever it lands on, besides the hurt (World::shakeMorale)
    Scavenging scavenge;
    Satchels satchels;
    // Fire arrows carried (bowmen): loosed of his own accord only at timber (works, engines, wooden gates: world_works.cpp),
    // and at the ground when ordered (Unit::torch).
    int32_t fireArrows = 0;
    // What the smithies and stables of a Conquest's town add (town_trees.h): the share of a missile's and of a hand blow's harm
    // that gets through, a horse in armour (a pike finds it half as often), a pike that comes round twice as fast.
    int32_t arrowPct = 100, blowPct = 100;
    bool barded = false, nimble = false;
};

// A body part's soldier type unknown (arrows, and parts from before it was kept).
inline constexpr uint8_t kNoSource = 0xFF;

// What a scavenger is about, and what he holds (world_scavenge.cpp).
struct Scavenger {
    // Raiding: looking about (or cutting down a soft man with his blade),
    // running for a prize, closing to throw it, falling back after.
    enum class Mind : uint8_t { Scout, Fetch, Strike, Retreat };
    enum class Prize : uint8_t { None, Remain, Corpse, Satchel };
    Mind mind = Mind::Scout;
    Prize prize = Prize::None;
    uint32_t prizeRef = 0;      // the remain's slot, the body's id or the satchel's id
    Vec3 goal;                  // where he is running: the prize, round the foes he sees, or the one place he falls back to
    EntityId mark = kNoEntity;  // whom he means to hit
    Vec3 markSeen;              // where the mark stood a tick ago (he leads him)
    int32_t timer = 0;          // the wind-up left, or how much longer he may spend falling back
    // A raid (Command::Raid): turned loose from where he was ordered, until
    // another order, until his pack has lost half its men, or until nothing
    // worth taking has been in his sight for a while; then he holds.
    bool raiding = false;
    bool wary = false;     // driven out of missile troops' reach this raid: he no longer goes looking round
    uint32_t pack = 0;     // the raiders let loose together about him (World::formPacks), by number
    int32_t packMen = 0;   // how many the pack was when the raid began
    Vec3 home;             // where the raid began: he falls back toward it
    int32_t quiet = 0;     // ticks with nothing worth taking in sight
    int32_t replan = 0;    // falling back: ticks before he may choose another place to run to
    EntityId shotBy = kNoEntity;  // raiding, the missile trooper who just struck him, seen or not: he falls back from him
    // In his hands, one thing at a time: a body part or a blade (as the
    // remain it was: kind, whose soldier, of what type), or a satchel charge.
    RemainKind held = RemainKind::None;
    uint8_t heldSource = kNoSource;
    PlayerId heldOwner = 0;
    uint32_t heldWhose = 0;  // as Remain::whose
    bool satchel = false;
    int32_t fuse = 0;  // the satchel's fuse left, burning down in his hands
    Explosive blast;   // and its charge
    // The satchel run (Command::TakeSatchel, Command::LightFuse): `fetching`, sent to take one up where his march ends;
    // `lit`, its fuse lit in his hands by his own hand (or by fire): he runs in with it and does not throw it away.
    bool fetching = false, lit = false;
    bool holding() const { return satchel || held != RemainKind::None; }
};

// How a squad stands (the game's formations, game::Formation, with one more for "none"). The world knows each man's so
// that every formation has its strength and its cost (world_formation.cpp). None: a man of no squad, or one never formed.
enum class FormationKind : uint8_t { None, Line, DoubleLine, Box, Wedge, Loose, Encircle, Vee, Crescent, Circle };
inline constexpr int kFormationKinds = 10;

// Player input, the only thing exchanged between lockstep peers.
struct Command {
    // AttackGate: missile troops shoot at the gate nearest `target`.
    // AttackUnit: go after `targetUnit` (of either side: a force attack on a
    // friend only ever when ordered). AttackObject: a gate, wall or piece of
    // scenery (world_orders.cpp says who can harm what). LaySatchel: walk to
    // `target` and lay a satchel charge there (those who carry them). Raid: a
    // scavenger let loose to raid from where he stands (world_scavenge.cpp);
    // it needs no target, and anyone else ignores it.
    // SetGate: the holder's hand on his gate (`objectIndex`; no soldier named): how it is to be kept (`gatePin`).
    // SetStance: the soldier's stance with no order in hand (`hold`): Hold keeps his place, else he goes to the help of a
    // friend fighting near him (world_tactics.cpp). It touches no order he has. Rally: the lord's call (`unit` is the
    // hero): every broken man of his side in earshot turns back at once, and then he must wait before he calls again.
    // SetFormation: the formation the soldier is to keep (`formation`): no order of his own either. Answer: he goes to the
    // help of the friend `targetUnit`, who has called (world_help.cpp), as a man with no order would of himself.
    // Detonate: one missile, now, at the laid satchel nearest `target` (within World::kDetonatePick of it; else at
    // the ground there), walking into reach first: no waiting on friends in the blast, which is the player's business
    // (world_satchels.cpp). HoldFire: with `hold`, he throws, looses and lays nothing of his own accord (orders only).
    // Guard: he guards the friend `targetUnit` and that man's squad (world_guard.cpp): stays by them, between them and
    // the nearest threat, meets what comes at them, and goes to nobody else's help. Any order of his own ends it.
    // TakeSatchel: a scavenger goes to `target` and takes up the satchel lying there (world_scavenge.cpp, the satchel run).
    // LightFuse: a scavenger with a satchel in his hands lights its fuse and runs, deaf to all else, at `targetUnit` (or
    // to `target`): it goes off where he is when the fuse is out. A sacrifice the player chooses.
    // Sortie: horse ride out at the engine `targetUnit` (or the place `target`), throw the oil they carry at it, cut down
    // what stands by it and ride back to where they set out from (world_sortie.cpp): the garrison's own sally, ordered.
    // Spring: he goes to the set piece `objectIndex` (World::traps: a rockslide, a pile of logs, a rack of kegs, a standing
    // stone) and works it; or, with no such index, to the powder keg `targetUnit` (a projectile's id), lights it and
    // sends it rolling the way he comes at it (world_traps.cpp).
    enum class Type : uint8_t { Move, AttackGround, Stop, AttackGate, AttackUnit, AttackObject, LaySatchel, Raid, SetGate, SetStance, Rally, SetFormation, Answer, Detonate, HoldFire, Guard, TakeSatchel, LightFuse, Sortie, Spring };
    // Work: one of the world's timber works (World::works): engines and bombers smash it, bowmen with fire arrows set it
    // alight, the rest hack at it.
    enum class Object : uint8_t { Gate, Wall, Obstacle, Work };
    enum class GatePin : uint8_t { Auto, Open, Shut };

    PlayerId player = 0;
    EntityId unit = kNoEntity;
    Type type = Type::Stop;
    Vec3 target;
    Fixed speed = {};  // Move: marching pace (m/s) so a squad keeps formation; 0 = the unit's own
    // Move: one of a squad marching from its centre `marchFrom` to `marchTo`
    // (target is this soldier's place there): all follow the squad's route.
    bool march = false;
    Vec3 marchFrom = {}, marchTo = {};
    // How many march together (0: not said): many do not all go by a narrow way if there is a wide one not much farther.
    int32_t marchMen = 0;
    // Move: the way to face on arrival (Myth's gesture rotation); zero keeps
    // the way he walked.
    Vec3 face = {};
    // Move: a force march, deaf to the enemy on the way. AttackGround: with fire: a bowman looses one fire arrow at the spot
    // and the ground burns where it falls (Unit::torch; one with none left does nothing); with `engage`: one shot, and the order is done (Unit::single). LaySatchel: laid beforehand (the deployment, before the battle
    // begins: Battle sets it only then): the charge lies there at once, if the place is within World::kPrepareReach of
    // him and no foe is within World::kPrepareClear of it; else he walks there and lays it as ever.
    bool force = false;
    // Move, AttackUnit: at a run, as long as his wind holds. (Not kept in a save: an order waiting there is walked.)
    bool run = false;
    // Move: ground to be occupied (a storm's objective, world_siege.cpp): once sent there he comes back to it after a fight
    // or a rout, until he is given another order. (Not the stance below: a man occupying ground still goes to his friends.)
    bool occupy = false;
    // AttackUnit: the target, and a friend to rejoin once it is down.
    EntityId targetUnit = kNoEntity;
    EntityId rally = kNoEntity;
    // AttackUnit: not that one man but his whole squad, each man at the nearest of it (world_band.cpp). Without it, after
    // that man and nobody else. (`march` on a queued AttackUnit: the march before it is only to come up together, and is
    // over as soon as the foe is near.)
    bool engage = false;
    // Move, AttackUnit with `engage`: the men sent together (any number, the same for all of them; 0: as they were). Those
    // of one squad are a band and keep together (world_band.cpp).
    uint32_t band = 0;
    // AttackObject: what (`target` is the spot tapped on it): a gate's or a
    // wall ring's index in the region, or an obstacle's.
    Object object = Object::Gate;
    int32_t objectIndex = -1;
    // SetGate: Auto lets it open to his men bound through and shut behind them; Open and Shut hold it so.
    GatePin gatePin = GatePin::Auto;
    // SetStance: stand fast (true) or support (false).
    bool hold = false;
    // SetFormation: which.
    FormationKind formation = FormationKind::None;
    // Shift: add this order to the end of the soldier's queue (an order that replaces his current one and clears the
    // queue when false). A soldier with no order of his own begins it at once. Meaningless for Stop, Raid and SetGate.
    bool queue = false;
};

// One soldier (or beast). Squads are a conquest-layer grouping of these.
// --- Fire on the ground (world_fire.cpp) ---------------------------------------------------------------------------
// Oil (a Molotov), a fireball or a fallen burning tree lights a pool: fire that starts small and runs outward over the
// ground a square metre at a time, further and faster one way than another, then burns out from where it began. What it
// leaves is burnt ground, which does not burn again. Shrubs in it burn away; trees in it or touching it catch, burn, and
// fall. Everything below is what a renderer and the sound need to show it; all of it is simulation state (or, the events,
// derived from it), the same on every machine.
//
// Times are world ticks (World::tick()) as int32_t, and may be NEGATIVE: a Conquest's world goes back to tick 0 when it is
// cleared (a save, a load) and what burns is carried over with its times moved back by as much. Take an age as
// `static_cast<int32_t>(world.tick()) - lit`, never as unsigned.

// A pool as a rough disc, for the sound and for anything that wants no more than "there is fire about here": its middle,
// how far its furthest burning square is from it now, hit points a second to a man standing in it, ticks until its last
// square is out, and whose it was. The fire's true shape is World::fireCells().
struct GroundFire {
    Vec3 at;
    Fixed radius;
    int32_t burn = 0;
    int32_t ticks = 0;
    PlayerId owner = 0;
};

// One square metre alight: the square [x, x + 1) by [y, y + 1), in the region's metres (its middle is x + 1/2, y + 1/2).
struct FireCell {
    int32_t x = 0, y = 0;
    int32_t lit = 0;    // the tick it caught
    int32_t out = 0;    // the tick it goes out (then it is a BurntCell)
    uint32_t pool = 0;  // whose fire it is (FirePool::id)
    bool again = false; // oil burning on ground already burnt black (it is not added to the burnt ground twice)
    // How fiercely it burns at `tick`, 0 to 100: it flares up over its first second, burns at its height for the first
    // half of its life and sinks to embers by the end. A pool's fresh edge is high and its old middle low.
    int32_t heat(int32_t tick) const {
        const int32_t age = tick - lit, life = std::max(1, out - lit), left = out - tick;
        if (age < 0 || left <= 0) return 0;
        const int32_t up = std::min(100, 20 + age * 80 / kTicksPerSecond);
        const int32_t down = left * 2 >= life ? 100 : 15 + left * 2 * 85 / life;
        return std::min(up, down);
    }
};

// One square metre burnt black, as FireCell: nothing grows on it and it does not burn again.
struct BurntCell {
    int32_t x = 0, y = 0;
    int32_t since = 0;  // the tick it went out (kLongAgo: burnt before this game was loaded; it is cold)
    static constexpr int32_t kLongAgo = -(int32_t{1} << 30);
};

// A pool of fire: where it was lit and how far it will run. Its reach and its speed differ by direction: twelve spokes
// round its middle (spoke k points along World::fireSpoke(k)), between which both are blended.
struct FirePool {
    static constexpr int kSpokes = 12;
    // The grid of squares it may reach: kSpan across, its middle square the one `at` is in.
    static constexpr int32_t kHalf = 8, kSpan = 2 * kHalf + 1;
    enum class Source : uint8_t { Oil, Fireball, Tree, Arrow };
    uint32_t id = 0;
    Source source = Source::Oil;
    PlayerId owner = 0;
    Vec3 at;              // where it was lit
    int32_t lit = 0;      // the tick it was lit
    int32_t ends = 0;     // the tick its last square goes out, as far as is known now
    int32_t burn = 0;     // hit points a second to a man in it
    int32_t burnTicks = 0;  // how long a square of it burns (each a little more or less)
    Fixed start;          // the radius alight at once
    std::array<Fixed, kSpokes> reach{};   // how far it runs along each spoke
    std::array<int32_t, kSpokes> grow{};  // ticks it takes to get there
    uint32_t seed = 0;    // each square's own unevenness
    EntityId by = kNoEntity;  // whose hand lit it (the thrower; a fallen tree's pool: who lit the fire that caught the tree): his kills
    int32_t alight = 0;   // squares of it burning now
    Fixed extent;         // its furthest burning square from `at`, now
    std::array<uint8_t, kSpan * kSpan> reached{};  // the squares it has lit (1), row by row from (x0 - kHalf, y0 - kHalf)
};

// A hole a blast has dug (world_blast.cpp): a bowl with a lip of thrown earth, added to the land's own height.
struct Crater {
    Vec3 at;        // its middle (z unused)
    Fixed reach;    // to the outer edge of its lip; the bowl is 0.58 of it
    Fixed depth;    // of its middle below the land
    int32_t tick = 0;  // when it was dug
    Fixed heightAt(Fixed x, Fixed y) const;  // what it adds to the land's height there (below zero in the bowl)
};

// A tree, a shrub or a fallen log that has caught fire, and what has become of it. A tree burns where it stands
// (Burning) until `falls`, comes down along `dir` (its top lands at its foot + dir * its height) and lies alight (Fallen)
// until `out`, then lies there charred for good (Out). A shrub burns (Burning) until `falls` and is then gone (Gone).
// A log burns (Burning) until `falls` and lies charred (Out). Once it has caught it is never again as it was.
struct SceneryFire {
    enum class State : uint8_t { Burning, Fallen, Out, Gone };
    uint32_t obstacle = 0;  // which: Region::obstacles()[obstacle]
    State state = State::Burning;
    int32_t lit = 0;        // the tick it caught
    int32_t falls = 0;      // the tick a tree falls, a shrub is burnt away, a log goes out
    int32_t out = 0;        // the tick a fallen tree's trunk goes out (trees only)
    Vec3 dir;               // a tree: the way it falls (flat, unit), known from the moment it catches
    bool blown = false;     // thrown down or swept away by a blast (World::blastScenery), not burnt: green wood
    bool rekindled = false; // a fallen tree: it set the ground alight where it came down
    EntityId by = kNoEntity; // whose fire caught it (FirePool::by): the men its fall kills, and its pool's, are his kills
    // A tree's fall, as a long rigid log (World::fellTree): it pivots about its foot from `tipFrom` (radians from upright: 0,
    // or the lean it had when what held it gave way) from `falls`, and comes down by `lands` where its trunk first meets
    // the ground or something solid: its top then at `landTop` (the ground, or the tree, rock or wall it leans on:
    // `leansOn`, an obstacle, or -1). Lying across a steep slope it rolls downhill until `settles`, and lies for good from
    // `foot` to `top` (each end's height the trunk's underside there; nothing of it below the land). Its trunk is
    // kTrunkLength of the tree's height. `stage`: 0 falling, 1 down and rolling, 2 at rest. `lean`: its angle from
    // upright where it came down (a quarter turn on level ground).
    static constexpr Fixed kTrunkLength = Fixed::fromRatio(9, 10);
    Fixed tipFrom, lean;
    Vec3 landTop, foot, top;
    int32_t lands = 0, settles = 0;
    int32_t leansOn = -1;
    uint8_t stage = 0;
    static constexpr uint8_t kUnposed = 3;  // (a save made before trees fell as logs: posed as it is loaded)
    // How far burnt at `tick`, 0 to 100, while it stands burning.
    int32_t burntPct(int32_t tick) const { return falls <= lit ? 100 : std::clamp((tick - lit) * 100 / (falls - lit), 0, 100); }
};

// Something the fire did this tick, for the picture and the sound (World::fireEvents). Not state; derived only from it.
struct FireEvent {
    // Shatter: a bottle of oil broke here and its pool was lit (radius: the pool's first reach).
    // Flash: a fireball lit the ground here (radius likewise).
    // Catch: a tree, shrub or log caught (obstacle; pos its foot).
    // Fall: a burning tree came down (obstacle; pos its foot; dir the way it fell; radius its length).
    // Rekindle: a fallen tree set the ground alight (obstacle; pos where; radius the new pool's first reach).
    // Gone: a shrub burnt away (obstacle; pos).
    // Crush: a falling tree struck a man (unit; pos his).
    // Land: a falling tree came down (obstacle; pos the middle of its trunk; dir along it, foot to top; radius its length).
    // Settle: a tree that rolled down a slope has stopped (as Land).
    enum class Kind : uint8_t { Shatter, Flash, Catch, Fall, Rekindle, Gone, Crush, Land, Settle };
    Kind kind = Kind::Shatter;
    Vec3 pos;
    Vec3 dir;
    int32_t obstacle = -1;
    Fixed radius;
    EntityId unit = kNoEntity;
    uint32_t pool = 0;  // Shatter, Flash, Rekindle: the pool lit (FirePool::id)
};

struct Unit {
    EntityId id = kNoEntity;
    PlayerId owner = 0;
    UnitStats stats;
    int32_t hp = 0;
    int32_t mountHp = 0;  // what is left in the beast under him (UnitStats::mountHp)
    bool afoot = false;   // a rider whose mount is gone: he fights on on foot (his stats are unhorsed()'s)
    // Veterancy, earned by kills (World::promote). Soldiers rise from recruit
    // (0) through regular and veteran to elite (3); a hero's rank is their
    // level less one (0-8). Each rank hits harder, blocks more often and
    // shoots tighter; a hero also leads (see kLeadReach).
    int32_t rank = 0;
    int32_t kills = 0;
    int32_t blessings = 0;  // from temples, each like one more rank in a fight

    Vec3 pos;
    Vec3 facing;  // unit-length, horizontal
    Vec3 vel;     // only while thrown through the air
    Vec3 stride;  // how far he went over the ground last tick (flat; nothing while thrown): a shooter leads him by it
    bool airborne = false;  // thrown by a blow or blast (not flying)
    // Thrown so hard that he has no say in it (World::knock): he goes over and over, and lands on his back. Then `down`
    // ticks on the ground before he is up and fighting again, the last kRiseTicks of them spent getting to his feet.
    bool tumbling = false;
    int32_t down = 0;
    static constexpr int32_t kRiseTicks = kTicksPerSecond;
    bool engaged = false;   // fought in melee this tick
    // The enemy it is trading blows with: it keeps to that one while in reach,
    // so anyone else coming at its flank or rear finds it off guard.
    EntityId foe = kNoEntity;
    // A rider's momentum: speed built up at the gallop (m/s), spent in the
    // first blow of a charge, lost on stopping or in melee; and the grade of
    // that run (negative downhill), which multiplies or saps the impact.
    Fixed momentum;
    Fixed chargeGrade;
    // Morale, 0..kMoraleFull: shaken by losses, blows from behind, charges,
    // being outnumbered and a hero's fall; it wavers below kMoraleWaver and
    // breaks below kMoraleBreak, fleeing and ignoring orders until it rallies.
    int32_t morale = 1000;
    bool routed = false;
    // Broken and standing: his flight made no ground last tick (a wall or a crowd has him, or no foe is near to run from
    // and he has stopped to breathe), so he is no longer running and his foes may strike him (World::flee). A beaten
    // garrison's men who have nowhere to go would else stand there unhunted for ever.
    bool cornered = false;
    bool fleeing() const { return routed && !cornered; }
    int32_t calmTicks = 0;  // since the last shock, for recovering
    // Steadiness lent by the veterans and heroes near him (percent off a
    // shock), counted at each morale census; and the ticks before he may
    // call "Hold the line!" again.
    int32_t steady = 0;
    int32_t callCooldown = 0;
    // The stance of a man with no order (Command::SetStance): Hold keeps his place and strikes only what comes to him; else
    // (support, the default) he goes to the help of a friend fighting within kSupportReach: `support` is the foe he has
    // gone to meet, looked for afresh a few times a second (world_tactics.cpp).
    bool hold = false;
    EntityId support = kNoEntity;
    // A lord: ticks before he may call the Rally again (Command::Rally).
    int32_t rallyCooldown = 0;
    // His squad (0: none; the game's, or a Conquest army's id) and the formation it keeps (world_formation.cpp). `ranked`:
    // squad-mates within a few strides of him at the last census (a formation is its men together). `disorder`: ticks until
    // he has re-formed (after a charge, struck in the flank, in woods, mud or water): no formation counts meanwhile.
    uint32_t squad = 0;
    FormationKind formation = FormationKind::None;
    // The men of his squad sent with him (Command::band), and the heart they keep to (an index into World::hearts_ this tick;
    // -1: he is alone). `rejoining`: on his way back to it.
    uint32_t band = 0;
    int32_t heart = -1;
    bool rejoining = false;
    // His attack is over: once he is back with his band and has nothing to fight, the ground there is his post (`posted`).
    bool settling = false;
    // Engaging a squad (Command::engage): whose, which, and the man himself if he has no squad.
    bool engaging = false;
    PlayerId preyOwner = 0;
    uint32_t preySquad = 0;
    EntityId preyMan = kNoEntity;
    // Ticks he has stood fighting or shooting on a march: he makes them up at his own pace.
    int32_t behind = 0;
    // On a march with others: his pace just now, as a share of his own, that keeps him level with them (0: his order's).
    Fixed inStep;
    int32_t ranked = 0;
    int32_t disorder = 0;
    // `backed`: ranks of squad-mates at his back at the last census (0 to 2): a deep body holds (world_formation.cpp).
    // `flankShock`: the tick his squad was last shaken by a foe in its flank or back while it fought to its front (0: never).
    int32_t backed = 0;
    uint32_t flankShock = 0;
    // Calls for help (world_help.cpp). `called`: the tick his squad last called (0: never). `helping`: the friend whose
    // call he is answering (his march to him is the answer's, not an order: any order ends it). `shotTick`, `flankTick`:
    // when a missile last struck him, and a blow in his flank or back (0: never). `calledShot`: that last call was about
    // arrows (a blade at the squad since is a new trouble, and is called at once).
    uint32_t called = 0;
    bool calledShot = false;
    EntityId helping = kNoEntity;
    uint32_t helpSince = 0;
    bool helpFlank = false;  // the answer was commanded (Command::Answer): horse ride round to the foe's flank; of itself it goes straight to the friend
    // Posted: where an order's march ended is ground he keeps. He fights what comes within kPostLeash of it and helps a
    // friend whose foe is within it, goes back to it after, and does not leave it for a call. Any order ends it (Stop: he
    // is free again, and goes where the support stance takes him).
    bool posted = false;
    Vec3 postAt;
    // Off it with nothing more to do there: since when he has stood so, the tick he last did, and whether he is on his way back
    // (then he goes all the way, unless a foe is on him: World::returnToPost).
    uint32_t idleSince = 0, idleTick = 0;
    bool homing = false;
    Vec3 postFacing;  // the way he faced when his march ended there: he turns back to it once his fight there is done
    // A rider who has charged home wheels away to re-form and come again: ticks of it left, and the way he rides.
    int32_t wheel = 0;
    Vec3 wheelDir;
    uint32_t shotTick = 0, flankTick = 0;
    // Woods (world_formation.cpp): the sides with a man near enough to see him among the trees, a bit each, as of the
    // last census (every side, for a man in the open); and the tick he last stood unseen by every foe (0: never).
    uint8_t seenBy = 0xFF;
    uint32_t hidTick = 0;
    bool wavering() const;

    enum class Flight : uint8_t { Grounded, TakingOff, Flying, Landing };
    Flight flight = Flight::Grounded;
    Fixed runway;           // distance run so far while taking off
    int32_t stamina = 0;    // flight ticks left

    // His wind (UnitStats::windTicks): ticks of running left in him, spent as he runs and got back as he walks (faster
    // standing, not at all in a fight). Out of it, he walks until he has a good part of it back.
    int32_t wind = 0;
    bool running = false;   // he ran this tick (or last, until he moves in this one)
    bool hurrying = false;  // ordered to run (Command::run): while that order lasts
    uint32_t dice = 0;      // thrown for him as he took the field: his own pace and wind
    bool closing = false;   // this tick: going in at his foe
    bool onrush = false;    // on the march, a foe in front of him near enough to run at (World::chargeOn)
    uint32_t runTick = 0;   // the tick after the one he last chose his pace in
    // The share of his wind he has, 0 to 1 (one who never runs: 1).
    Fixed windShare() const;

    std::vector<Vec3> path;  // waypoints of the current move order
    uint32_t pathIndex = 0;

    bool hasMoveTarget = false;
    Vec3 moveTarget;
    Fixed marchSpeed;       // pace of the current move order (0 = own speed)
    Vec3 arriveFacing;      // the way to turn on arrival (zero: as he walked)
    bool gibbed = false;    // blown apart: no corpse, only its parts
    uint32_t whose = 0;     // once a part of him has come off: the number his parts are known by, his alone (Remain::whose)
    // Taken out of the world (World::removeUnit): nobody, hit points none, drawn and counted by no one. His place in the
    // list stays, so that a unit's id less one is always his place in it (what everything presenting the world relies on).
    bool removed = false;
    bool hasAttackTarget = false;
    Vec3 attackTarget;
    int32_t attackGate = -1;  // the gate the attack target is on, if any
    int32_t reloadRemaining = 0;
    // A bowman's draw (RangedWeapon::drawTicks): ticks of it so far, as of the
    // tick he last held a mark in range; it starts over whenever he leaves it.
    int32_t drawn = 0;
    uint32_t drawTick = 0;
    // Friends in the way (World::friendsInShot, world_friends.cpp; docs/GAME_DESIGN.md, "Friendly fire"). `heldShot`:
    // ticks left of a shot he has held because it would strike one of his own (no fresh throw of the dice for it until
    // they run out, or he looses at something). `heldFor`: ticks he has held on end (`heldTick`: the last of them).
    // `stepTicks`: ticks left of a step aside or up to `clearSpot`, from which a foe is clear of friends. `lastMark`: the
    // man he last loosed at (his squad-mates, held, prefer him at a tie).
    int32_t heldShot = 0;
    int32_t heldFor = 0;
    uint32_t heldTick = 0;
    int32_t stepTicks = 0;
    Vec3 clearSpot;
    EntityId lastMark = kNoEntity;
    int32_t meleeCooldown = 0;
    int32_t healCooldown = 0;
    int32_t healCharges = 0;
    // Orders beyond walking and shooting (world_orders.cpp).
    // AttackUnit: the soldier (any side's, when ordered) he goes after; chosen
    // when he picked it himself after a kill (then he lets it run if it flees).
    EntityId targetUnit = kNoEntity;
    bool targetChosen = false;
    // AttackUnit: the friend to rejoin once the target is down, and where
    // beside him (his old place in the formation).
    EntityId rally = kNoEntity;
    Vec3 rallyOffset;
    // Move: deaf to the enemy on the way (Myth's force march); else he
    // marches with initiative: fights whoever strikes him or crosses his
    // path, on a leash from his route (engageFoe), then marches on.
    bool forceMarch = false;
    EntityId engageFoe = kNoEntity;
    Vec3 routeFrom;          // where his current leg of the route began
    // Against a trunk or a rock (World::walk): since when and from where he has been trying to get by it (0: he is not), when
    // he last touched it, and once he has got nowhere the points of a way round, for the place it was found for.
    uint32_t trunkSince = 0, trunkTick = 0;
    Vec3 trunkAt, skirtTo;
    std::vector<Vec3> skirt;
    Vec3 stallAt;  // where he was when last looked at for getting nowhere (World::followPath)
    int32_t graceTicks = 0;  // just ordered away from a melee: no initiative yet
    // A marching soldier remembers who last struck at him, and when.
    EntityId lastAttacker = kNoEntity;
    uint32_t attackedTick = 0;
    // Any soldier: who last hurt him or struck at him (a blade, or the bowman whose arrow it was), and when. Calls for
    // help read it: who is shooting a squad, whose blade is at a broken man's back (world_help.cpp, world_tactics.cpp).
    EntityId struckBy = kNoEntity;
    uint32_t struckTick = 0;
    // How he died (world_death.cpp), for the body left behind and its sound.
    struct Death {
        DeathKind kind = DeathKind::None;
        DamageType cause = DamageType::Blunt;
        Vec3 dir;              // the killing blow's travel, flat and unit length
        int32_t overkill = 0;  // how far below zero health the blow went
        RemainKind severed = RemainKind::None;  // the part cut off
        uint32_t tick = 0;
        // The killing arrow, left in him: its shaft (tip first) and how high up it went in.
        bool arrowPinned = false;
        Vec3 arrowDir;
        Fixed arrowHeight;
    };
    Death death;
    int32_t shieldArrows = 0;  // arrows caught in his shield and stuck there
    bool looted = false;       // dead: a scavenger took his blade
    bool afloat = false;       // dead: the water bears him, and a river carries him (world_drift.cpp)
    Scavenger scav;            // scavengers only (UnitStats::scavenge)
    // Struck by something a scavenger threw: by whom, and when. With no
    // order of his own he turns his shield to him (World::shieldTarget).
    EntityId thrower = kNoEntity;
    uint32_t thrownTick = 0;
    // Satchel charges still carried (UnitStats::satchels), the ticks before
    // he may lay the next, and whether he lays one where his move ends (an order).
    int32_t satchels = 0;
    int32_t layCooldown = 0;
    bool layOrdered = false;
    // A giant's boulder (world_hurl.cpp): the ticks until it leaves his hands, 0 with none raised; where it is meant for; and
    // the ticks before he looks for another.
    int32_t hurl = 0, hurlCooldown = 0;
    Vec3 hurlAt;
    // Missiles left of a store (RangedWeapon::ammo; unused when it is zero), whether he keeps them for orders alone
    // (Command::HoldFire), and whether the attack in hand is one direct shot (Command::Detonate).
    int32_t ammo = 0;
    bool holdFire = false;
    // Stands where he was drawn up until his first order, or until the fight comes to him (World::awaitOrders): no walking up
    // with the engines, no throwing at a gate unasked. A bowman still shoots what is in his reach.
    bool waiting = false;
    bool detonate = false;
    // His attack on the ground is with a fire arrow (Command::AttackGround with `force`): one, and the order is done.
    bool torch = false;
    bool single = false;  // ... or is one shot of whatever he throws (Command::AttackGround with `engage`)
    // A dwarf or a wizard with a foe closing on him (World::shyAway): who. His friends near him come to it (supportFoe).
    EntityId menacedBy = kNoEntity;
    // Guarding (Command::Guard, world_guard.cpp): a man of the squad he guards, and that squad's number (when the man
    // falls his fellows are still guarded). kNoEntity: no guard duty.
    EntityId guard = kNoEntity;
    uint32_t guardSquad = 0;
    // Timber alight (an engine a Molotov's fire caught, world_fire.cpp): ticks it burns on. 0: not burning.
    int32_t burning = 0;
    // Ticks a living man has been in water over his chest (World::drown): at kDrownTicks he is dead. 0: he is out of it.
    int32_t drowning = 0;
    // The tick after the ground's fire last burned him (0: never). He is burned as the fire takes the ground he stands
    // on and each second he stays in it; once burned he is wary of it for a while: he gets out, and keeps clear of where
    // it spreads (world_fire.cpp).
    uint32_t burnedTick = 0;
    // Driven from his place by fire with no order in hand: where he stood (fireHome). He goes back when it is out there;
    // an order, or breaking, ends it.
    bool fireAway = false;
    Vec3 fireHome;
    // Where he stood when he broke (brokeAt). Turned back with no post to go to (rallyBack), he walks back to the men of
    // his squad who still stand, or with none to where it stood, if no foe holds that ground; an order, or breaking
    // again, ends it. (A posted man goes back to his post: returnToPost.)
    bool rallyBack = false;
    Vec3 brokeAt;
    bool tossed = false;  // ... or where a blow threw him from (tumbling): up again he goes back there, whoever holds the ground
    // A blast thrower holding his fire for a friend in the way (world_aoe.cpp): ticks held so far in this wait, and the
    // tick he last held. Both rest at zero once he fires (or is left alone for a while).
    int32_t aoeHeld = 0;
    uint32_t aoeHeldTick = 0;
    // The same for a grenadier's spark kept from a laid satchel with a friend by it (shootSatchel).
    int32_t sparkHeld = 0;
    uint32_t sparkHeldTick = 0;
    // His move or attack is a garrison's own (World::keepGates, World::stationMen: his station, or a foe come into the
    // walls), not an order of the player's. Any order given to him (World::startOrder) clears it. A man with a move, an
    // attack or a queue and this unset is "ordered", and is not one of a gate's keepers (world_keep.cpp).
    bool stationed = false;
    // On a watchtower's platform (world_works.cpp): the tower (World::works), and which of its two places. -1: on his feet.
    int32_t perch = -1;
    int32_t perchSlot = 0;
    int32_t climb = 0;  // ticks of climbing up (or down) left
    // A sortie (world_sortie.cpp): out to the engine, at it, or back; whom, from where, since when.
    enum class Sortie : uint8_t { None, Out, Strike, Back };
    Sortie sortie = Sortie::None;
    EntityId sortieMark = kNoEntity;
    Vec3 sortieHome;
    uint32_t sortieTick = 0;
    // Fire arrows left (UnitStats::fireArrows); the work he is ordered at (Command::Object::Work), -1: none.
    int32_t fireArrows = 0;
    int32_t attackWork = -1;
    int32_t trap = -1;           // the set piece he is on his way to work (Command::Spring)
    EntityId keg = kNoEntity;    // ... or the keg he is to light
    // Sent to occupy a place (Command::occupy): with nothing else in hand he goes back to it (World::occupyGround), a rout
    // and a rally later too. Any other order ends it.
    bool occupying = false;
    Vec3 occupyAt;
    // Orders to come (Command::queue), the next first: each begins when the one before is done or given up (World::advanceQueue).
    // At most World::kMaxQueuedOrders. Kept as the Commands that will be applied, so a later order is planned when it begins.
    std::vector<Command> queue;
    uint32_t orderTick = 0;  // when his current order began (hashed only while a queue waits)

    // What he is about where no order goes and no ground bears him (world_errand.cpp): standing on high stone (Post), leaping
    // down from it (Leap), charging out along a way of his own through whatever stands in it (Rush), or coming down out of the
    // sky (Descend: `way` holds the ground under him, and he is `height` over it). `wait`: ticks before he starts.
    struct Errand {
        enum class Kind : uint8_t { None, Post, Leap, Rush, Descend };
        Kind kind = Kind::None;
        int32_t wait = 0;
        Fixed speed;
        uint32_t at = 0;
        std::vector<Vec3> way;
        bool on() const { return kind != Kind::None; }
        // Not on the ground among other men: nobody jostles him, and no stone puts him out.
        bool aloft() const { return kind == Kind::Post || kind == Kind::Rush || kind == Kind::Descend; }
    };
    Errand errand;
    int32_t shelter = 0;  // ticks yet that he keeps out of the arrows' way (World::shelter): no gate calls him to a station

    bool alive() const { return hp > 0; }
    // In the world at all: a man taken out of it (removed) has no hit points either, but is no corpse; every loop over the
    // men that treats the fallen (corpses, gibs, deaths, remains) asks this first. A loop that only takes the living
    // (`alive()`: morale, orders, gates, satchels, matches, targets, sight) needs not: a removed man is hp 0 and is no one
    // of them, and deaths are only ever told of men who died in the world.
    bool present() const { return !removed; }
    bool offHisFeet() const { return tumbling || down > 0; }
    bool inAir() const { return airborne || flight == Flight::Flying || flight == Flight::Landing; }
};

struct Projectile {
    EntityId id = kNoEntity;
    EntityId shooter = kNoEntity;
    PlayerId owner = 0;
    ProjectileKind kind = ProjectileKind::Arrow;
    RemainKind remain = RemainKind::None;  // what a Debris projectile settles as
    Vec3 pos;
    Vec3 vel;
    int32_t damage = 0;
    int32_t ageTicks = 0;
    int32_t fuse = 0;
    DamageType cause = DamageType::Pierce;  // the shooter's missile
    bool resting = false;
    bool bleeding = false;  // a fresh body part: leaves blood where it strikes and skids
    Fixed smear;            // distance skidded since its last blood mark
    Explosive explosive;
    // A body part: the type of the soldier it came from, so it is drawn as a
    // piece of him (not hashed: it only chooses the picture).
    uint8_t source = kNoSource;
    uint32_t whose = 0;  // as Remain::whose
    // Hurled by a scavenger's hand (shooter is he): a head breaks the man it
    // strikes, a blade cuts him, a satchel bursts where it strikes.
    bool thrown = false;
    // A boulder that has come down (world_boulder.cpp): it bounces and rolls on over the ground until it rests, and
    // `rolled` is how far it has gone on the ground (its turning, for the picture, and its furrow).
    bool landed = false;
    Fixed rolled;
    // A fire arrow (or a burning timber): it sets alight the timber it strikes (world_works.cpp).
    bool fire = false;
    // ... and one loosed at the ground: a small fire where it comes down (World::torchGround).
    bool kindles = false;
    // Debris a blast has thrown (shooter: whose blast, or none): it hurts whom it strikes, arrows too, and his death is
    // that hand's kill.
    bool flung = false;
    // What it is if no catapult's stone (or grenadier's satchel): a log off a pile, that sweeps a lane as wide as it is
    // long; a boulder as tall as a man; a keg of powder, which rolls, lies where it stops, and goes up as a satchel does.
    // Rock: a boulder off a rockslide, rounder than a catapult's: it keeps going.
    enum class Body : uint8_t { Plain, Log, Giant, Keg, Rock };
    Body body = Body::Plain;
};

// The set pieces of a battlefield (world_traps.cpp; docs/GAME_DESIGN.md, "Set pieces"): things stood ready on the ground
// that anyone may set going, once. Nobody owns one: whoever has a man at its lever first has it. A blast beside it, or a
// boulder that rolls into it, sets it going too.
struct Trap {
    // Rocks: boulders held on a brow by a timber chock. Logs: trunks stacked on a slope. Kegs: powder kegs on a rack, let go
    // with their fuses lit. Column: a standing stone, which falls its whole length and brings down the next it falls on.
    // Giant: one boulder as tall as a man and half as tall again.
    enum class Kind : uint8_t { Rocks, Logs, Kegs, Column, Giant };
    Kind kind = Kind::Rocks;
    Vec3 pos;            // its middle, on the ground
    Vec3 dir;            // flat, unit: the way it goes
    int32_t count = 5;   // how many rocks, logs or kegs
    Fixed height;        // a column's
    int32_t sprung = -1; // the tick it was set going (-1: it stands ready)
    int32_t loosed = 0;  // how many of its rocks, logs or kegs have gone
    bool fallen = false; // a column that has struck the ground
    bool leans = false;  // a column out of true: whatever strikes it, it goes the way it leans (`dir`)
    bool ready() const { return sprung < 0; }
    // Where a man stands to work it: behind it.
    Vec3 lever() const;
    // How far it reaches along `dir`, and half how wide, for judging who is in its way.
    Fixed reach() const;
    Fixed halfWide() const;
};
// A column takes this long to fall.
inline constexpr int32_t kColumnFallTicks = 40;
// A giant has a boulder up and away in this long.
inline constexpr int32_t kHurlTicks = 2 * kTicksPerSecond;

// A whirlwind (the sandbox's): it wanders the way it is sent and throws about whatever it passes over.
struct Whirl {
    Vec3 pos, vel;
    Fixed radius;
    int32_t ticks = 0;  // left
};

// A boulder's own size and throw (world_boulder.cpp). Catapults throw at a fixed elevation (tan 4/3, 53 degrees): a
// high, plunging arc.
inline constexpr Fixed kStoneRadius = Fixed::fromRatio(11, 20);
inline constexpr Fixed kStoneElevation = Fixed::fromRatio(4, 3);

// What a boulder can strike that is not a man (World::strikeStructure).
enum class Structure : uint8_t { Gate, Wall, Tower, House, Rock, Tree, Timber };

// A timber work as it stands in the battle (world_works.cpp): one of the region's (Region::works) or a barricade the garrison
// threw up. It stands while it has hit points; it burns while `fire` lasts; broken, it lies open for good.
struct WorkState {
    Work def;
    int32_t hp = 0;
    int32_t fire = 0;         // ticks it has burned (0: not alight)
    uint32_t fellTick = 0;    // when it broke
    int32_t gate = -1;        // a barricade: the gate whose passage it bars
    PlayerId holder = 255;    // who holds it when it is of no ring and no gate (GateState::kNoHolder: nobody)
    bool barring = false;     // in the way now (a barricade going up bars once a third of it stands)
    // An engine: bolts left, the ticks to the next, the mark it last loosed at.
    int32_t ammo = 0, reload = 0;
    EntityId mark = kNoEntity;
    bool standing() const { return hp > 0; }
};

// A boulder's predicted way over the ground (World::stonePath): where it comes down, then where it is and how fast at
// each tick after, to its rest.
struct StonePath {
    struct Point {
        Vec3 pos;
        Fixed speed;  // over the ground
    };
    Vec3 landing;
    std::vector<Point> roll;
};

struct Remain {
    RemainKind kind = RemainKind::None;
    PlayerId owner = 0;  // whose soldier a body part came from
    Vec3 pos;
    Vec3 dir;            // arrows: shaft direction (tip first); parts: lying direction
    uint32_t tick = 0;   // when it came to rest
    uint8_t source = kNoSource;  // as Projectile::source
    bool afloat = false;  // a part the water bears, carried by a river (world_drift.cpp)
    uint32_t whose = 0;   // which dead man's it was (Unit::whose), or 0 (not hashed: the Conquest hashes where the heads of its dead lie)
};


// A soldier whose target went down chose what to do next (world_orders.cpp):
// press on against another foe, or go back to his friends (or his march).
// Derived from the simulation like RallyCall, for the voices.
struct OrderDecision {
    EntityId unit = kNoEntity;
    PlayerId owner = 0;
    bool pressOn = false;
    EntityId target = kNoEntity;  // the new foe when pressing on
    int32_t odds = 0;             // his chance against it, per mille, as it truly was
};

// Something that happened this tick, for rendering and audio. Not part of the
// simulation state, but derived only from it, so identical on every peer.
struct ImpactEvent {
    // Bleed: a flung body part struck or skidded here (radius = size of the mark).
    // Smash: a stone shattered here (radius = its reach). Gate: a blow or blast
    // struck a gate (gate = which; killed = it broke).
    // Burst: a Molotov shattered here and its fire spread (radius).
    // A boulder (world_boulder.cpp; projectile = it, dir = its velocity): Bounce, it struck the ground and went on
    // (radius = how hard, m/s); Splash, it went into water and stopped; Struck, it hit a wall, tower, house, rock, tree
    // or gate (radius = the blow, World::strikeStructure's energy; gate = the Structure struck).
    // Splash: a flying part (or a loose arrow) went into the water here, at the surface (radius = how big a splash).
    // Bolt: lightning struck here (the sandbox's: World::callLightning).
    // Doused: a Molotov or a satchel met water here and did nothing. Steam: a fireball burst on water, a third of itself (radius).
    enum class Kind : uint8_t { Hit, Ground, Blocked, Explosion, Heal, Bleed, Smash, Gate, Burst, Bounce, Splash, Struck, Doused, Steam, Bolt };
    Kind kind = Kind::Hit;
    Vec3 pos;
    Vec3 dir;                         // direction of the blow or projectile
    EntityId projectile = kNoEntity;  // kNoEntity for a melee blow
    EntityId hitUnit = kNoEntity;     // unit hit, blocking or healed
    bool killed = false;
    Fixed radius;                     // explosions
    int32_t gate = -1;
    DamageType cause = DamageType::Blunt;  // melee blows: the striker's weapon
    bool arrow = false;                    // Hit: an arrow, and it stays in him
};

// A soldier killed this tick, and how (the death matrix, world_death.cpp):
// for the sounds and voices. Derived from the simulation like ImpactEvent.
struct DeathEvent {
    EntityId unit = kNoEntity;
    PlayerId owner = 0;
    uint8_t type = 0;  // UnitType
    DeathKind kind = DeathKind::Fell;
    DamageType cause = DamageType::Blunt;
    Vec3 pos;
    Vec3 dir;
    int32_t overkill = 0;
    EntityId killer = kNoEntity;
    RemainKind severed = RemainKind::None;
};

class StateHasher;

// A blow's character, for the death matrix and for which of a rider and his mount it takes.
struct Blow {
    DamageType type = DamageType::Blunt;
    Vec3 dir;  // travel of the blow or missile (missiles: their velocity)
    Vec3 at;   // where it struck
    bool missile = false;  // an arrow (or other missile) rather than a hand blow
    bool blast = false;    // a blast or stone: explode() throws the pieces itself
    // Which of a rider and his mount it takes: by the weapon (World::struckOf), or as said.
    enum class Takes : uint8_t { ByWeapon, Rider, Mount, Both };
    Takes takes = Takes::ByWeapon;
};

// A mount parted from its rider (world_mounts.cpp): fallen under him, or, he being dead, loose and running from the field.
// Nobody's soldier: it is not counted, fought or in anyone's way.
struct LooseMount {
    uint32_t id = 0;    // for ever its own
    uint8_t type = 0;   // UnitType it was ridden as
    PlayerId owner = 0;
    EntityId rider = kNoEntity;  // who rode it
    Vec3 pos;
    Vec3 facing;
    Vec3 going;          // m/s, this tick
    bool fallen = false;
    uint32_t since = 0;  // the tick they parted
    uint32_t fellTick = 0;
    DamageType cause = DamageType::Blunt;
};
// Thresholds of the death matrix (world_death.cpp): the overkill at which a
// cut takes off a limb (twice that, the head), and at which a blast, or any
// blow at all, tears a body apart.
inline constexpr int32_t kSeverOverkillSlash = 8;
inline constexpr int32_t kSeverOverkillCleave = 5;
inline constexpr int32_t kGibOverkillBlast = 5;
inline constexpr int32_t kObliterateOverkill = 50;
inline constexpr int32_t kMaxShieldArrows = 9;

// Where a blow or missile lands on its target, by the way the target faces
// (world_combat.cpp): the front, a flank, or the rear.
enum class HitSide : uint8_t { Front, Flank, Rear };
HitSide hitSide(const Vec3& targetFacing, const Vec3& travel);
// A veteran's shield pips, 0 to 3: a soldier's rank (regular, veteran,
// elite), or a hero's level in thirds. What the health bar shows.
int32_t veteranGrade(const Unit& u);

// A hero fell this tick (for morale, the HUD, a conquest log). Like
// ImpactEvent, derived from the simulation state and not part of it.
struct HeroDeath {
    EntityId hero = kNoEntity;
    PlayerId owner = 0;
    Vec3 pos;
    EntityId killer = kNoEntity;  // kNoEntity for a blast or anything without a striker
};

// A veteran, elite or hero called out to steady wavering or broken friends
// this tick ("Hold the line!"), lifting the morale of those within earshot.
// Derived from the simulation like HeroDeath, for the voices and the HUD.
struct RallyCall {
    // Order: the lord's Rally, ordered (Command::Rally), which brings back every broken man in earshot.
    enum class Kind : uint8_t { Veteran, Hero, Order };
    EntityId caller = kNoEntity;
    PlayerId owner = 0;
    Vec3 pos;
    Kind kind = Kind::Veteran;
    int32_t heard = 0;    // friends whose morale it lifted
    int32_t rallied = 0;  // of them, broken men it brought back
};

// Position told (world_tactics.cpp): a blow that landed with the ground or the facing behind it, for the word floated over
// the squad it happened to. Derived from the simulation like RallyCall; not part of its state.
struct TacticEvent {
    // Flanked, Rear: struck in the flank or the back (a charge, or a blow on a man busy with another). Broken: a charge
    // there broke him on the spot. Braced: his pike stopped a charge head on. Ford: struck while wading. HighGround:
    // struck from above. Volley: shot from a height, or shot while wading.
    // Mire: struck while in mud or swamp. Uphill: he struck up a slope (slower, weaker). Cover: the trees (or his loose
    // order) spared him an arrow. Ambush: struck by men he had not seen among the trees. Disordered: his formation is
    // lost. Square: a blow at his flank or back met a square's front. Charge: a rider's charge struck him (`detail`:
    // 0 front, 1 flank, 2 rear), told of every charge whatever else it did. Downhill: that charge had the slope behind it.
    // Wall: locked shields caught an arrow meant for him (his own wall's, or the wall before him).
    // HeldFire: a bowman held a shot that would have struck one of his own (`detail` 1: he was ordered at the mark).
    enum class Kind : uint8_t { Flanked, Rear, Broken, Braced, Ford, HighGround, Volley, Mire, Uphill, Cover, Ambush, Disordered, Square, Charge, Downhill, Wall, HeldFire };
    Kind kind = Kind::Flanked;
    EntityId unit = kNoEntity;  // the man it happened to (Braced: the pikeman who stood)
    PlayerId owner = 0;         // his side
    Vec3 pos;
    int32_t detail = 0;
};

// A squad in trouble called for help this tick (world_help.cpp), and who answers. Derived from the simulation like
// RallyCall, for the voices, the cards, the minimap and the event line. A side is told only of its own calls.
struct HelpCall {
    // Outnumbered in the melee; struck in the flank or back; wavering; under missiles it cannot answer; its lord has fallen.
    // Hunted: a dwarf or a wizard with the foe's horse coming for him, or under arrows (world_guard.cpp).
    enum class Why : uint8_t { Outnumbered, Flanked, Wavering, Shot, HeroDown, Hunted };
    EntityId caller = kNoEntity;  // a man of the squad that calls
    PlayerId owner = 0;
    uint32_t squad = 0;
    Vec3 pos;                     // the middle of the squad
    Why why = Why::Outnumbered;
    uint32_t answer = 0;              // the squad that answers (0: none is free)
    EntityId answerer = kNoEntity;    // a man of it
    Vec3 answerPos;                   // its middle
};

// A hero's hit points grow by this share of a fresh hero's with every level.
inline constexpr int32_t kHeroLevelHpPct = 16;
// The kills that bring a hero to a rank (his level less one: 0 to 8).
int32_t heroRankKills(int32_t rank);

inline constexpr int32_t kMoraleFull = 1000;
inline constexpr int32_t kMoraleWaver = 450;
inline constexpr int32_t kMoraleBreak = 200;
inline bool Unit::wavering() const { return !routed && morale < kMoraleWaver; }

// The doors take this long to swing open or shut, blocking all the while.
inline constexpr uint32_t kGateSwingTicks = 3 * kTicksPerSecond;

// A castle gate's state in battle; its shape is the Region's Gate.
struct GateState {
    static constexpr PlayerId kNoHolder = 255;
    // A gate swings: Shut and Open stand still; Opening and Closing take kGateSwingTicks, and block like Shut.
    enum class Mode : uint8_t { Shut, Opening, Open, Closing };
    int32_t hp = 0;
    PlayerId holder = kNoHolder;  // whose town it is: they do not hack at it (kNoHolder: nobody's)
    uint32_t brokenTick = 0;      // when it broke (hp 0)
    Mode mode = Mode::Shut;
    uint32_t since = 0;           // the tick the swing began (a reversed swing is dated as if it had begun from the other end)
    // The holder's men bound through it, or the garrison luring a foe in, ask it open until this tick (World::updateGates).
    uint32_t openUntil = 0;
    // The holder's hand on it (Command::SetGate): held open or shut against the asking above.
    Command::GatePin pin = Command::GatePin::Auto;
    // A garrison keeps it (World::keepGates): its men take their stations by role when a foe comes near.
    bool garrisoned = false;
    // ... and also takes in its idle men standing outside the doors within 70 m (fled and rallied, or driven out). A human
    // holder's men are free to stand where they were put: his gate keeps only the men inside his walls.
    bool recalls = true;
    int32_t strongPct = 100;  // a stronghold's doors: of what strikes them, so much less is felt (World::strengthenGate)
    // The garrison's foot shot at from outside (World::answerShots; kept on the first of its ring's doors): since when, when
    // last, and when they last went out at the bowmen (0: never).
    uint32_t stungSince = 0, stungTick = 0, outTick = 0;
    bool broken() const { return hp <= 0; }
    bool opened() const { return mode == Mode::Open; }
    bool passable() const { return broken() || mode == Mode::Open; }
    // How far open the leaves are, per mille (0 shut, 1000 open), at tick `now`.
    int32_t swing(uint32_t now) const;
};

struct WorldConfig {
    uint64_t seed = 0;
    Fixed gravity = Fixed::fromRatio(981, 100);
    // Constant acceleration applied to projectiles, in m/s^2.
    Vec3 wind;
    // Ground; a flat plane at z == 0 when null. Ignored when `region` is set.
    std::shared_ptr<const Terrain> terrain;
    // A full region: terrain plus water, ground types and scenery.
    std::shared_ptr<const Region> region;
    // Remains are kept in a ring; the oldest are recycled beyond this.
    uint32_t maxRemains = 40000;
    // The kind of land each side is at home on (Land bits, edges.h; 0: none): its men strike harder there
    // (kEdgeRealmPct) and walk quicker over it (kRealmPacePct). By PlayerId; sides beyond the array have none.
    std::array<uint8_t, 8> sideLand = {};
    // The region's timber works are left out and its iron-bound doors are plain doors (its ditches stay in the ground):
    // for measuring what the works are worth (tools/balance_siege.cpp). No game sets it.
    bool noWorks = false;
    // A computer's garrison in its castle answers bowmen who shoot its foot down through a broken gate (World::answerShots).
    // (Not in the Conquest: a town's men there answer as its own rule has it, Conquest::underFire.)
    bool garrisonAnswers = false;
    // A battle of few men (docs/GAME_DESIGN.md 4.1.4a): each is worth keeping. A man's blow in a melee and an arrow do about half the
    // harm (a giant's blow, a charge and a blast do all of theirs), shocks shake him less, he is promoted at 1, 3 and 6
    // kills, and each rank makes his blows and shots quicker (kFew* in the sources).
    bool fewMen = false;
    // Men hold: a shock is worth kStoutShockPct of itself, and to be outnumbered makes men waver but breaks nobody: it is the
    // dead about them, blows in the back and their lord's fall that do (world_morale.cpp). It is the game's one rule, so it
    // is the default and no mode sets it: the Campaign, every battle, the Tactics Lab and the measuring tools fight alike
    // (tests/test_lab.cpp, every_mode_fights_by_the_same_rules). Off only in a test of the harsher rule it replaced.
    bool stout = true;
};

class World {
public:
    explicit World(const WorldConfig& config);

    EntityId spawnUnit(PlayerId owner, const Vec3& pos, const Vec3& facing, const UnitStats& stats);
    // A unit raised by the conquest: its rank (a hero's level less one) and
    // blessings, with a hero's extra hit points for the levels gained.
    void setVeterancy(EntityId id, int32_t rank, int32_t blessings);
    // The conquest's squads come into the world to fight and leave it after
    // (conquest_world.cpp): a soldier's wounds, kills and morale as he last
    // stood, and taking him out again (the bodies of the fallen stay until then).
    void restoreUnit(EntityId id, int32_t hp, int32_t kills, int32_t morale);
    // The orders waiting behind his own (Unit::queue), as a save keeps them: put back, at most kMaxQueuedOrders.
    void restoreQueue(EntityId id, std::vector<Command> queue);
    void testQueue(EntityId id, const Command& c) { if (Unit* u = mutableUnit(id)) u->queue.push_back(c); }  // (tests)
    // A blow dealt to a man at the start of the next step, as a weapon's would be (tests, and the desktop's `deaths` demo:
    // docs/PLAYTEST.md). No game calls it; the blows waiting are not state.
    // Riders' mounts, dead or loose (LooseMount).
    const std::vector<LooseMount>& looseMounts() const { return mounts_; }
    // A rider's mount as it was left by an earlier fight: so much life in it, or (0) none: he is on foot, and stays so.
    // Below nought: whole.
    void restoreMount(EntityId id, int32_t mountHp);
    void testBlow(EntityId id, int32_t amount, const Blow& blow) { testBlows_.push_back({id, amount, blow}); }
    // Taking a man out of the world leaves his place in the list, empty (Unit::removed), and the next man to come takes the
    // lowest empty place (so that a world with fights always going on does not grow for ever): a unit's place is his id less
    // one, `units()[id - 1]`, as in any battle. A place is given to a man afresh each time (generation): whatever a
    // presentation keeps by place is kept for the man who was there, and is forgotten when another comes.
    void removeUnit(EntityId id);
    uint32_t generation(EntityId id) const { return id >= 1 && id <= spawns_.size() ? spawns_[id - 1] : 0; }
    // Everything of a fight but the gates (their wounds, and the broken ones
    // open for good): no soldiers, missiles or remains, the dice and the clock
    // as they start. What a conquest's world is between fights, so that it is
    // the same on every machine whether or not it has seen one (conquest_world.cpp).
    void clearFight(uint64_t seed);

    // Advances the simulation by exactly one tick. Every peer must call this
    // with the same commands for the same tick.
    void step(std::span<const Command> commands);

    // Hash of the complete simulation state, compared between peers to detect desyncs.
    uint64_t checksum() const;

    uint32_t tick() const { return tick_; }
    const std::vector<Unit>& units() const { return units_; }
    const std::vector<Projectile>& projectiles() const { return projectiles_; }
    const std::vector<ImpactEvent>& impacts() const { return impacts_; }
    // Heroes killed during the last step (for morale, the HUD and the voices).
    const std::vector<HeroDeath>& heroDeaths() const { return heroDeaths_; }
    // Rally calls made during the last step (world_morale.cpp).
    const std::vector<RallyCall>& rallyCalls() const { return rallyCalls_; }
    // Position that told during the last step (world_tactics.cpp).
    const std::vector<TacticEvent>& tactics() const { return tactics_; }
    // Calls for help made during the last step (world_help.cpp).
    const std::vector<HelpCall>& helpCalls() const { return helpCalls_; }
    // A man's squad and its formation, as he is raised (the game's squads, a Conquest's armies).
    void setSquad(EntityId id, uint32_t squad, FormationKind formation);
    void setWaiting(EntityId id) { if (Unit* u = mutableUnit(id)) u->waiting = true; }
    bool awaitOrders(Unit& u);
    // Formations (world_formation.cpp). Whether he fights in his formation now: he has one, squad-mates stand by him, he
    // is not broken and not disordered.
    bool formed(const Unit& u) const;
    // The ground under him, as it tells in a fight: firm; a ford he wades; mud or swamp he is mired in; woods (that
    // break up horse and close ranks). A kind at home on the ground (gait.h) stands firm on it.
    enum class Footing : uint8_t { Firm, Ford, Mire, Woods };
    Footing footing(const Unit& u) const;
    // Among the trees (any kind of man): arrows are stopped, and he is hidden from afar.
    bool inWoods(const Unit& u) const;
    // Hidden from `side`: among the trees with no man of that side within kSpotReach of him.
    bool concealed(const Unit& u, PlayerId side) const;
    static constexpr Fixed kSpotReach = Fixed::fromInt(25);
    // A call lasts this long on a card and a map; a squad calls again no sooner than kCallAgainTicks.
    static constexpr uint32_t kCallShownTicks = 8 * kTicksPerSecond, kCallAgainTicks = 25 * kTicksPerSecond;
    // Whether a man is free to answer a call: no order, nobody to fight, not holding, not broken, a fighter, a bowman or a healer.
    bool freeToAnswer(const Unit& u) const;
    // A posted man (foot or horse) with nobody to fight and no foe within his post's leash: he may answer a call from
    // his part of the line when no free squad can, and goes back to his post after (world_help.cpp).
    bool postedReserve(const Unit& u) const;
    // What a formation does, for the manual and the HUD (percent; 0: nothing): to his blows, to shocks to his nerve, to
    // missiles landing on him, and the arrows it spares him.
    struct FormationRule {
        int32_t blowPct, asidePct, shockPct, flankShockPct, struckAsidePct, struckFrontPct, shotPct, sparePct;
        bool allRound, tight;
        // Its blow from the front breaks the order of a man in closed ranks with nobody at his back (the wedge through a
        // single rank: world_combat.cpp, landBlow).
        bool breaks = false;
        // One rank deep by its drill (the line, the V's arms): what a wedge goes through.
        bool thin = false;
        // Its weaker blow is a weakness in attack: a man standing at his post in it strikes only this much weaker (0: no
        // difference between the two).
        int32_t postBlowPct = 0;
    };
    static const FormationRule& formationRule(FormationKind f);
    // Braced for horse (bracedFoot, below), or pikes in order, or closed ranks already in the melee: to these a rider counts as
    // one man in the census of numbers (world_morale.cpp), not as his horse's weight.
    bool standsToHorse(const Unit& u) const;
    // Whether this man's shield is locked in a wall (world_formation.cpp, wallCatches below): for the HUD and the tests.
    bool shieldWall(const Unit& u) const;
    // Position (world_tactics.cpp). A man wading (in the shallows, on his feet, his kind not at home in water) strikes at
    // kWadeBlowPct less and is struck harder by a man on dry ground and by missiles.
    bool wading(const Unit& u) const;
    // Mud or swamp at `at`, to this man's kind (a giant strides through it): ground he would be mired on.
    bool miry(const Unit& u, const Vec3& at) const;
    // What position adds to (or takes from) a blow of `attacker` on `target`, in percent: wading, and the high ground
    // (dz: the target's height over the attacker, over `dist`).
    int32_t positionPct(const Unit& attacker, const Unit& target, Fixed dist, Fixed dz) const;
    // A missile's share more for the height it was loosed from over its mark, in percent (100: none).
    static int32_t heightShotPct(Fixed above);
    // The share of a slope's effect that counts in a blow between these two (units.h slopePct: the lesser of theirs; none
    // with either in the air), and how far a missile's start (`from`, a height) stands over its mark as high ground: a
    // flier's height in the air is not ground, for him or against him.
    static int32_t slopeBetween(const Unit& a, const Unit& b);
    Fixed heightOver(const Unit& shooter, Fixed from, const Vec3& mark) const;
    // ... and for a mark who is wading.
    int32_t wadeShotPct(const Unit& mark) const;
    // Whether a man with no order stands idle: nothing in hand, nobody to fight or shoot, not broken (for the cards).
    static bool standsIdle(const Unit& u);
    // The Rally (Command::Rally). A broken man: the ticks until he rallies on his own as things stand (the lord within
    // kRallyLordReach halves it), or -1 while a foe is too near for him to rally at all; 0 for a man not broken.
    int32_t rallyTicks(const Unit& u) const;
    // A lord: whether he may call the Rally now, the ticks until he may, and how many broken men of his are in earshot.
    bool canRally(const Unit& lord) const;
    int32_t rallyHeard(const Unit& lord) const;
    // (A minute at first, then half of one. Broken men come back to him in waves a quarter of a minute apart: a press
    // made twenty seconds after one that turned men back found the next wave at his feet and the lord silent.)
    static constexpr int32_t kRallyCooldownTicks = 15 * kTicksPerSecond;
    // How far the lord's Rally carries. (40 m at first: the men of a wing that broke were 57 to 70 m from a lord who
    // stood behind the middle of his line, and three presses in four with men broken reached nobody.)
    static constexpr Fixed kRallyEarshot = Fixed::fromInt(60);
    // A broken man with no foe near to run from falls back on his lord, if one of his side stands unbroken within
    // kFallBackReach: he walks to within kFallBackNear of him and stops there, where the Rally reaches him and he comes
    // back sooner (true: he walks). Without it a lord's call found nobody: his broken men stopped wherever the last foe
    // was out of sight (world_tactics.cpp).
    // Running from a foe he runs for his lord too, when that way is not back into the foe.
    static constexpr Fixed kFallBackReach = Fixed::fromInt(150), kFallBackNear = Fixed::fromInt(15);
    bool fallBackOnLord(Unit& u);
    const Unit* lordToFallBackOn(const Unit& u) const;
    // A lord with no order (none given him at all: not posted, not told to hold) keeps within his call of his host: he
    // walks up to within kLordKeep of the middle of his side's foot within kFallBackReach of him, and no nearer a foe
    // than kLordClear (true: he walks). Mustered in the rear rank he stood 75 to 100 m behind a line that had come up,
    // and the line's broken men were beyond his call when it broke (world_tactics.cpp).
    static constexpr Fixed kLordKeep = Fixed::fromInt(35), kLordClear = Fixed::fromInt(40);
    bool lordKeepsUp(Unit& u);
    static constexpr Fixed kRallyLordReach = Fixed::fromInt(20);
    // What soldiers whose targets fell chose during the last step.
    const std::vector<OrderDecision>& orderDecisions() const { return decisions_; }
    // Who can harm what (world_orders.cpp): engines and bombers batter walls,
    // houses and trees; anyone can attack a gate (missile troops shoot it,
    // the rest hack at it).
    static bool canBatter(const UnitStats& s);
    // A soldier's fighting power as he sees it (hit points x blows a second x
    // prowess), and his perceived chance, per mille, against `foe` there
    // with the friends and foes about (world_orders.cpp).
    int64_t fightingPower(const Unit& u) const;
    int32_t oddsAgainst(const Unit& u, const Unit& foe) const;
    // Everyone killed during the last step, and how (world_death.cpp).
    const std::vector<DeathEvent>& deathEvents() const { return deathEvents_; }
    // The water (world_drift.cpp): the metres of it over the bed at a point (none: 0), the current there (m/s, along
    // the nearest river's line; nothing in still water and on dry land), and how deep a body of these stats rides:
    // in less it grounds. Read by the step and by the presentation alike (the cache behind flowAt is a function of
    // the ground alone).
    Fixed waterDepth(Fixed x, Fixed y) const;
    Vec3 flowAt(Fixed x, Fixed y) const;
    static Fixed draughtOf(const UnitStats& s);
    // Whether a stone bridge's pier (or its cutwater) stands in the water at a point: what floats lodges against it.
    bool pierAt(Fixed x, Fixed y) const;
    // Ring of remains; slots whose kind is None are empty.
    const std::vector<Remain>& remains() const { return remains_; }
    // The parts of one body taken up off the ground, to be buried.
    void gather(uint32_t whose);
    // In water too deep for a man to wade to it (not on a bridge over it).
    bool lostToWater(const Vec3& at) const;
    // Remain slots that changed during the last step.
    const std::vector<uint32_t>& changedRemains() const { return changedRemains_; }
    const Unit* findUnit(EntityId id) const;
    // How a soldier is going where he is going, for the paths drawn on the map (read-only: nothing here is in the
    // checksum or changes the step). Idle: nowhere. Hunt: after one quarry, deaf to the rest (an AttackUnit order).
    // Move: a force march, deaf to the enemy on the way. Patrol: marching with initiative, fighting whoever strikes
    // him or crosses his path (the ordinary Move).
    enum class Stance : uint8_t { Idle, Patrol, Move, Hunt };
    static Stance stanceOf(const Unit& u);
    // How a queued order will be walked (the same words: Move for a force march, Hunt for an attack, else Patrol), for drawing the queue.
    static Stance stanceOfOrder(const Command& c);
    // Whether a soldier has an order in hand: a march, an attack, a pursuit or a raid. (Idle soldiers fight on their own.)
    static bool hasOrder(const Unit& u);
    // At most this many orders wait in a soldier's queue; one more is dropped. Eight legs is a patrol round a town or a
    // plan of attack; more would make every man carry, hash and save a long script, and a line of numbers on the screen.
    static constexpr size_t kMaxQueuedOrders = 8;
    // A charge laid beforehand (Command::force on a LaySatchel): how far from where he stands, and how clear of any foe.
    static constexpr Fixed kPrepareReach = Fixed::fromInt(160);
    static constexpr Fixed kPrepareClear = Fixed::fromInt(50);
    bool canPrepare(const Unit& u, const Vec3& at) const;
    // --- Fire (world_fire.cpp): what burns now, what has burnt, and what the fire did this tick. ---
    // The pools as rough discs (GroundFire), one for each still alight.
    const std::vector<GroundFire>& fires() const { return fires_; }
    // The pools themselves, in the order they were lit, each until its last square is out.
    const std::vector<FirePool>& firePools() const { return pools_; }
    // Every square metre alight now, in the order they caught.
    const std::vector<FireCell>& fireCells() const { return fireCells_; }
    // Every square metre burnt out, in the order they went out. Only ever added to at its end, while burntEpoch() stays
    // the same: a reader may keep how many it has seen and take the rest. When the epoch changes, read it all again.
    const std::vector<BurntCell>& burntGround() const { return burnt_; }
    uint32_t burntEpoch() const { return burntEpoch_; }
    // Every tree, shrub and log that has caught, in the order they caught; none is ever taken out, only its state moves on.
    const std::vector<SceneryFire>& sceneryFires() const { return sceneryFires_; }
    // The one for the region's obstacle `i`, or null while it stands unburnt.
    const SceneryFire* sceneryFire(size_t obstacle) const;
    // What the fire did this tick.
    const std::vector<FireEvent>& fireEvents() const { return fireEvents_; }
    // The unit direction of spoke `k` of a pool.
    static Vec3 fireSpoke(int k);
    // Whether the ground at `p` is alight, or burnt out; and the pace of a walk there in percent (100 out of the fire).
    bool inFire(const Vec3& p) const;
    bool burntAt(const Vec3& p) const;
    int32_t fireWalkPct(const Vec3& p) const;
    // Whether fire could take hold of the ground at `p`: grass or woods, not burnt, not wet (see world_fire.cpp).
    bool canBurn(const Vec3& p) const;
    // Whether the trees about `p` have burnt: a tree alight or fallen within kCoverTrees of it and none standing unburnt
    // that near. Woods there hide no one and stop no arrow (World::inWoods): a burning or fallen tree is no cover.
    static constexpr Fixed kCoverTrees = Fixed::fromInt(6);
    bool woodsBurnt(const Vec3& p) const;
    // Lights a pool of oil at `at` as a Molotov does (tests and tools); its id, or 0 if the place is under water. `by`:
    // whose hand it is to count as (FirePool::by).
    uint32_t lightFire(const Vec3& at, PlayerId owner = 0, EntityId by = kNoEntity);
    // Sets the region's obstacle `i` alight if it is a tree, a shrub or a log not burnt already, as fire touching it does (tests).
    void igniteObstacle(size_t obstacle);
    // The way a tree alight (and not yet falling) will fall, and (`inTicks` > 0) how soon, set (tests and tools: the dice
    // choose both as it catches).
    void setFall(size_t obstacle, const Vec3& flatUnit, int32_t inTicks = 0);
    // The fire as it is, put back as it was (a saved Conquest): pools, squares alight, burnt ground, scenery.
    void restoreFire(std::vector<FirePool> pools, std::vector<FireCell> cells, std::vector<BurntCell> burnt, std::vector<SceneryFire> scenery);
    // A hash of all of it (0: there has been no fire), in World::checksum.
    uint64_t fireSum() const;
    // The holes blasts have dug (world_blast.cpp): in every height below, and a saved Conquest's. `cratersDug` changes
    // whenever they do. dugAt: how far they raise or lower the land there. craterSum: a hash of them (0: none).
    static constexpr size_t kCratersMost = 512;
    static constexpr int32_t kStoneTaken = 1 << 28;  // a stone's age once a giant has taken it up: older than any lies
    static constexpr uint32_t kStrayOneIn = 5;  // one satchel in so many that a blast reaches is flung clear (strew)
    const std::vector<Crater>& craters() const { return craters_; }
    uint32_t cratersDug() const { return cratersDug_; }
    Fixed dugAt(Fixed x, Fixed y) const;
    void restoreCraters(std::vector<Crater> craters);
    uint64_t craterSum() const;
    // No more than this many squares burn at once of fires that fallen trees began: past it a fallen tree lights nothing
    // (a bottle and a fireball always light theirs). And no more than kBurntMost squares are remembered as burnt: past it
    // the oldest are forgotten (the grass is back).
    static constexpr int32_t kFireCellsMost = 3000;
    static constexpr size_t kBurntMost = 120000;
    // Whether anyone guards this man's squad (for the cards, and for where a hunted dwarf runs).
    bool guarded(const Unit& u) const;
    const Unit* wardOf(const Unit& u) const;  // the man he guards now (the one named, or a living fellow of that squad), or null
    // A dwarf or a wizard with the foe's horse within 55 m and coming his way, or struck by a missile in the last 3 s.
    bool hunted(const Unit& u) const;
    // Command::Detonate takes the laid satchel within this of the spot shown.
    static constexpr Fixed kDetonatePick = Fixed::fromInt(4);
    // Whether his missile's fire sets off a satchel (a Molotov, a fireball): who may be ordered to Detonate.
    static bool sparks(const UnitStats& s) {
        return s.ranged.muzzleSpeed > Fixed::zero() && (s.ranged.kind == ProjectileKind::Molotov || s.ranged.kind == ProjectileKind::Fireball);
    }
    // The few who throw a blast and cannot fight: a grenadier, a wizard (not a dragon, who can). Kept out of the melee
    // (World::shyAway), guarded by the men near them (supportFoe), and the first mark of a foe's bowmen (autoTarget).
    // By kind, not by what he carries: a light horseman with his one bottle of oil still fights with his sword (world_orders.cpp).
    static bool precious(const UnitStats& s);
    // Whether he has a missile to loose (a store spent leaves him his hands).
    static bool armed(const Unit& u) { return u.stats.ranged.muzzleSpeed > Fixed::zero() && (u.stats.ranged.ammo == 0 || u.ammo > 0); }
    // Water puts out oil and powder: nothing burns or is laid where it stands over the ground a hand deep or more (the
    // water that is drawn, World::waterDepth: a bank beside the shallows is dry, though its ground is of the ford's kind).
    static constexpr Fixed kDouseDepth = Fixed::fromRatio(1, 10);
    bool douses(const Vec3& at) const { return waterDepth(at.x, at.y) >= kDouseDepth; }
    // What a man carries, as the conquest kept it between fights (a negative count: his full load).
    void restoreLoad(EntityId id, int32_t satchels, int32_t ammo, int32_t fireArrows = -1);
    // A man given the fire option where he stands (a squad refitted in a town of its own: Conquest::refit): his missile
    // and his fire arrows become those of `with` (unitStats(type, true)), and he carries them full. Nothing else of him changes.
    void armFire(EntityId id, const UnitStats& with);
    // A standing attack on the ground, a wall, a house or a tree never ends of itself: with orders waiting it is over after this long.
    static constexpr uint32_t kStandingAttackTicks = 10 * kTicksPerSecond;
    // The rest of his route: the waypoints of his path still ahead of him, the last where he can get to (a hunter's: the
    // path planned to his quarry, then the quarry's place now). Empty for Idle. Does not include where he stands.
    // It stops at a gate that is shut, opening or closing across it (a swinging gate blocks like a shut one), and goes
    // through one that stands open or is broken.
    // `hidden` (by gate, if given): gates the one asking cannot see, which count as shut whatever they are doing, so
    // that the line's shape never tells their state.
    void routeOf(const Unit& u, std::vector<Vec3>& out, const std::vector<uint8_t>* hidden = nullptr) const;
    // The way a man of this gait would go between two places (a route's later legs, shown before he walks them).
    std::vector<Vec3> wayBetween(const Vec3& from, const Vec3& to, Gait gait) const;
    // Castle gates, in the order of the region's gates.
    const std::vector<GateState>& gates() const { return gates_; }
    // Battle setup: whose town each gate belongs to, and a gate already battered.
    void setGateHolder(size_t gate, PlayerId holder);
    void setGateHp(size_t gate, int32_t hp);
    // How strong its doors are beside the plain (150: half as strong again); and new doors hung where the old lie broken.
    void strengthenGate(size_t gate, int32_t pct);
    void mendGate(size_t gate);
    // A garrison keeps the gate (keepGates, world_keep.cpp); the pin is the holder's hand on it (Command::SetGate).
    void setGateGarrisoned(size_t gate, bool on, bool recallsOutside = true);
    void setGatePin(size_t gate, Command::GatePin pin);
    // The one rule for whose gate it is and who keeps it, in a Conquest town and a Skirmish castle alike: every gate is kept by
    // its holder's garrison (keepGates); a human holder's keepers are his idle men inside his walls only, and his pin overrules
    // them; a computer's or a neutral town's also take in idle men outside the doors.
    void keepGate(size_t gate, PlayerId holder, bool humanHolder) {
        setGateHolder(gate, holder);
        setGateGarrisoned(gate, true, !humanHolder);
    }
    // Whether this man is one of a garrisoned gate's keepers (inside its walls, near it, on its side): the gate's strategy
    // gives him his station, so no other thinking (the computer lords' conquest AI) orders him about.
    bool gateKeeper(const Unit& u) const;
    // An engine at work on a gate that stands: it has the order and a stone left to throw (world_siege.cpp). One with its
    // cart empty is no battery: nobody waits by it for a gate that will not fall (the escort here, a computer's host in
    // a skirmish and a stack in a Conquest alike).
    bool battering(const Unit& u) const;
    // A barrier of the outworks stands before this door (across its causeway, within 40 m of it: world_works.cpp): how far
    // out from the doors it stands (zero: none does). While it stands, the door's keepers neither open the doors to draw
    // a few foes in nor walk out at foes beyond it: the barrier keeps them (world_keep.cpp).
    Fixed barrierBefore(size_t gate) const;
    // Who rides a sortie (world_sortie.cpp): light horse with a blade. Heavier horse sent at an engine attack it as any foe.
    static bool sortieRider(const UnitStats& s) { return s.mounted && s.melee.damage > 0 && s.mass <= Fixed::fromInt(3); }
    // A garrison standing in a walled town is stationed as one (world_keep.cpp): bowmen on the wall-walk, one to an embrasure,
    // spread round the ring; foot in the keepers' horseshoe behind the doors; casters, healers, engines and the lord behind
    // the foot. This is where men are placed, not an order they keep: they are ordinary men, and the player's hand is free.
    enum class GarrisonRole : uint8_t { Wall, Foot, Rear };
    static GarrisonRole garrisonRole(const UnitStats& stats);
    struct GarrisonPost {
        Vec3 pos, face;
        GarrisonRole role = GarrisonRole::Foot;  // Wall: an embrasure on the walk; Foot: a place in the courtyard (the men beyond the embrasures too)
    };
    static constexpr size_t kNoGate = static_cast<size_t>(-1);
    // The gate of the walled town whose heart is `heart` (region coordinates): of the rings round it, the outer one's. kNoGate if none.
    size_t gateOfTown(const Vec3& heart) const;
    // The stations of `men` (one post each, in their order) for the garrison of this gate's ring; places already held by men in
    // the world are left. Empty if the gate is not one. A ring of two doors has its bowmen and foot shared between them (the
    // lord and the rear behind this gate's), so that neither door is crowded or bare.
    // (`except`: men in the world who are among them, whose own places do not count as held.)
    std::vector<GarrisonPost> garrisonPosts(size_t gate, const std::vector<const UnitStats*>& men, const std::vector<EntityId>& except = {}) const;
    // Sends these men (idle or not: the caller says who) to their stations in this gate's ring, each to the nearest of its role.
    void stationMen(size_t gate, const std::vector<EntityId>& ids);
    Fixed groundHeight(Fixed x, Fixed y) const;
    // The least elevation (its tangent) of an arc from `origin` down onto
    // `mark` that passes over everything on the way, up to `shortOf` from it:
    // the ground, rocks, trees, houses, walls and standing gates, but not the
    // trees and bushes within 6 m of the mark (the wood that shelters him).
    // Very low when nothing rises into the way.
    // With `friendsOf` a side, its men standing in the way too (an arrow goes over the heads of the shooter's own rank and
    // line), but not those near the mark: friends in the melee there take their chance.
    Fixed clearingTan(const Vec3& origin, const Vec3& mark, Fixed shortOf, PlayerId friendsOf = 0xFF) const;
    // Friends in the way (docs/GAME_DESIGN.md, "Friendly fire"; world_friends.cpp). The radius of the circle a shot from
    // `range` falls within about its mark, as fire draws it: the bow's spread (dispersionAt100m a hundred metres off,
    // tighter by rank, half again wider shaken) and `widen` (a moving mark's, leadMark).
    Fixed shotSpread(const Unit& u, Fixed range, Fixed widen) const;
    // Whether an arrow of his loosed from `from` at `aim` could strike one of his own: a living friend (not `mark`, the man
    // shot at) within the shot's spread of any part of its flight that passes at his height, the flight flown tick by tick
    // as updateProjectiles flies it, lofted over the men in the way as fire lofts it (clearingTan), on to where it comes
    // down. The spread fans out from the bow: nothing at the bow, the whole circle at the mark and more beyond it. So a
    // friend in the melee at the mark, or a few metres behind or before it on the line, is in it; a rank he shoots over is not.
    bool friendsInShot(const Unit& u, const Vec3& from, const Vec3& aim, bool atWalk, Fixed widen, EntityId mark = kNoEntity) const;
    // Whose the rule is: a shooter of arrows (bows; any missile man), not an engine, a bottle, a satchel or a fireball,
    // which weigh their own (world_aoe.cpp).
    static bool holdsForFriends(const Unit& u);
    const Region* region() const { return config_.region.get(); }
    const WorldConfig& config() const { return config_; }  // the rules it was made with
    // Whose land each part of the field is (the conquest's territory, which changes as the war goes; a set battle
    // or a match is fought on nobody's): a side for each square of `cell` metres, `nx` to a row from `origin` (a place of the
    // world), 255 for nobody's. A soldier standing on his own side's land has the home-land edge (edges.h). Not part
    // of the world's own state: whoever sets it sets it again when the land changes hands, and after a load.
    void setLandHolders(std::vector<uint8_t> holders, int32_t nx, Fixed cell, const Vec3& origin);
    // The side that holds the land at a place, or -1.
    int32_t landHolderAt(Fixed x, Fixed y) const;
    // The Land bits (edges.h) the side is at home on, and whether a man of it stands on such land now.
    uint8_t sideLand(PlayerId side) const { return side < config_.sideLand.size() ? config_.sideLand[side] : 0; }
    bool onOwnLand(const Unit& u) const;
    bool onOwnLand(const Unit& u, Ground under) const;  // (the ground under him already known)
    // The small edges a soldier fights with (world_edges.cpp, edges.h): his
    // side's land, ground his kind knows, his rank, a hero beside him, and
    // (against a foe dz above him over dist) the high ground.
    Edges edgesOf(const Unit& u, Fixed dist = Fixed::zero(), Fixed dz = Fixed::zero()) const;
    // Damage multipliers, in percent (world_combat.cpp): for where a blow
    // (or missile) lands, and for an arrow plunging at `vel` from above.
    static int32_t sidePct(HitSide side, bool missile);
    static int32_t plungePct(const Vec3& vel);
    // Shakes a unit's morale by `points` (at a man's resolve), scaled by its
    // type's moraleShockPct and steadied by veterancy.
    // `flanked`: of a flank attack (a charge in the side or back, a second body on a squad already fighting): where men
    // hold against all else, this is what breaks them (kStoutFlankPct).
    void shakeMorale(Unit& u, int32_t points, bool flanked = false);

    // Match rules (world_match.cpp): what a game mode does to the soldiers
    // outside their own doing, the same on every peer.
    // A living soldier mended by up to `amount` (Horde's rest between rounds).
    void heal(EntityId id, int32_t amount);
    // A hero one level up (to 9, tougher at once), a soldier one rank (to elite).
    void levelUp(EntityId id);
    // A fallen soldier raised again (Horde's hero returning between waves): a
    // fresh soldier of his side with his stats (levels and all), rank, kills
    // and blessings, at `hpPct` of his full health, at `pos`. The fallen one
    // stays where he fell. Its id, or kNoEntity when `fallen` is not dead.
    EntityId raiseFallen(EntityId fallen, const Vec3& pos, const Vec3& facing, int32_t hpPct);
    // A side out of the match (its flag taken): every soldier of it breaks,
    // and none ever rallies.
    void breakSide(PlayerId owner);
    bool sideBroken(PlayerId owner) const;
    // A beaten host quits the field (RoutRule, mode_rules.h): breakSide, and every man of it runs, deaf to the enemy,
    // for the edge of the ground away from the foes' middle.
    void quitField(PlayerId owner);
    // A match's field, a circle round `centre` (radius zero: none, the
    // default): a soldier outside it loses `pctPerSecond` of his full health
    // every second, so armies stay on the field the match loaded (and a
    // straggler cannot hide off it).
    void setZone(const Vec3& centre, Fixed radius, int32_t pctPerSecond);
    const Vec3& zoneCentre() const { return zoneCentre_; }
    Fixed zoneRadius() const { return zoneRadius_; }
    bool outsideZone(const Vec3& p) const;
    // A body part (`kind`, from a soldier of `source`'s type, of `owner`'s
    // side) flung from `pos` at `vel`: by a hand, or in tests. Flying fast,
    // it hurts the first man it strikes.
    void launchPart(RemainKind kind, PlayerId owner, const Vec3& pos, const Vec3& vel, uint8_t source = kNoSource) {
        spawnDebris(kind, owner, pos, vel, source);
    }
    // A satchel charge (`ex`) laid at rest on the ground at `pos`: unlit
    // (`fuseTicks` zero), as a grenadier lays it, it waits for a blast or
    // fire; else its fuse burns that long (in tests). Its id.
    EntityId placeSatchel(PlayerId owner, const Vec3& pos, const Explosive& ex, int32_t fuseTicks = 0);
    // What bursts on impact (fireballs, stones, Molotovs) rather than bouncing or sticking. (A stone then rolls on.)
    static bool burstsOnImpact(ProjectileKind k) {
        return k == ProjectileKind::Fireball || k == ProjectileKind::Stone || k == ProjectileKind::Molotov;
    }
    // The boulder (world_boulder.cpp). A stone thrown by `engine` at `mark`: where it would come down and roll, over
    // the ground as it is (slopes, soft ground, water, trees and stone in its way), the men not reckoned. The same
    // steps the thrown stone takes; for the aim (World::fireAt) and for showing the player before he orders it.
    StonePath stonePath(const Unit& engine, const Vec3& mark) const;
    // SET PIECES (world_traps.cpp). Those of the field; one put down (its index); one set going (by anyone, or a blast; `dir`
    // gives a column the way it is to fall). `trapToll`: how many of a side's men, and of everyone else's, stand in its way now.
    const std::vector<Trap>& traps() const { return traps_; }
    size_t placeTrap(Trap t);
    void springTrap(size_t i, const Vec3* dir = nullptr);
    void trapToll(size_t i, PlayerId side, int32_t& foes, int32_t& friends) const;
    // A keg of powder at rest on the ground (or let go in the air), `fuse` ticks to its blast (0: it waits for fire, a blast
    // or a hand); and what it does when it goes. A log or a boulder let go.
    EntityId placeKeg(const Vec3& pos, const Vec3& vel = {}, int32_t fuse = 0, PlayerId owner = GateState::kNoHolder);
    static Explosive kegBlast();
    EntityId launchBody(Projectile::Body body, PlayerId owner, const Vec3& pos, const Vec3& vel);
    // THE SANDBOX'S POWERS (no battle uses them). A stone out of the sky afire; a stroke of lightning; everything near thrown
    // outward unhurt; a whirlwind let loose.
    void callMeteor(const Vec3& at);
    void callLightning(const Vec3& at);
    void shove(const Vec3& at, Fixed radius, Fixed speed, EntityId spare = kNoEntity);  // (`spare`: whose shove it is)
    // What holds a side up leaves it: every man of it falls dead where he stands (the Long Walk's end: Battle::stepFinale).
    void forsake(PlayerId owner);
    // A burst of cold out of one of them: everyone near who is not his own side's is hurt (`harm` beside him, a third of it at
    // the edge) and thrown back.
    void frostBurst(EntityId by, Fixed radius, int32_t harm);
    // A man's errands (Unit::Errand, world_errand.cpp): stood on high stone at `at`; down from where he is to `to`, on his feet;
    // out along `way` (its heights are his feet's) at `speed`, throwing aside whoever is in it that is not his own side's; and
    // down out of the sky onto where he stands, from `height` over it.
    // Whether something stands between `at` and a bowman at `from` that no arrow of his clears; and a man told to keep where he
    // is out of their way a while (Conquest::underFire).
    bool sheltered(const Vec3& at, const Vec3& from) const;
    void shelter(EntityId id, int32_t ticks);
    void post(EntityId id, const Vec3& at, const Vec3& facing);
    void standDown(EntityId id);  // off his post, where he stands: a man like any other
    void leap(EntityId id, const Vec3& to);
    void rush(EntityId id, std::vector<Vec3> way, Fixed speed, int32_t wait);
    void descend(EntityId id, Fixed height, int32_t wait);
    void callWhirl(const Vec3& at, const Vec3& vel);
    const std::vector<Whirl>& whirls() const { return whirls_; }
    // A boulder let go at `pos` with `vel` (in tests): as a catapult's in the air. Its id. And one thrown as `engine`
    // would throw it at `mark`, with no scatter (in tests, and the boulder demo of the --play scripts).
    EntityId launchStone(PlayerId owner, const Vec3& pos, const Vec3& vel);
    EntityId throwStone(const Unit& engine, const Vec3& mark);
    // THE HOOK FOR CASTLE DAMAGE (docs/GAME_DESIGN.md, "The boulder"). Every blow of a boulder on something built or
    // grown comes through here: `kind` what it struck, `where`, `dir` the stone's travel, `energy` the blow in the
    // stone's own damage (100 is a catapult's stone straight from the air; one that rolled into it has less, by its
    // speed), `rolled` whether it rolled into it. Today it tells the presentation (ImpactEvent::Kind::Struck) and, for
    // a gate a stone ROLLED into, takes the doors' hit points (a stone from the air does that through its smash,
    // World::blastGates). Walls, towers and houses have no hit points yet: the work that gives them some takes them here.
    void strikeStructure(Structure kind, const Vec3& where, const Vec3& dir, Fixed energy, bool rolled);
    // TIMBER WORKS (world_works.cpp; docs/GAME_DESIGN.md, "Outworks and timber"): the region's palisades, abatis,
    // watchtowers and tower engines, and the barricades garrisons throw up. Who holds one (its ring's gate's holder; a
    // watchtower of nobody's ring: whoever stands on it; GateState::kNoHolder: nobody).
    const std::vector<WorkState>& works() const { return works_; }
    PlayerId workHolder(size_t i) const;
    // A blow on it (hit points; `heavy`: a boulder, a blast or a collapse: it breaks into flying timber).
    void damageWork(size_t i, int32_t amount, const Vec3& at, const Vec3& dir, bool heavy);
    // A work put up in the battle (a garrison's barricade; tests): its index. `holder` holds it when it is of no ring.
    size_t placeWork(const Work& w, PlayerId holder = GateState::kNoHolder, int32_t gate = -1);
    // Fire set to it (a fire arrow, a Molotov's oil, a burning neighbour), and fire set to every work within `radius` of a place.
    void igniteWork(size_t i);
    void igniteWorksNear(const Vec3& at, Fixed radius);
    // The work whose footprint (or platform) is within `margin` of a place, or -1: for picking one to order men at.
    int32_t workAt(const Vec3& p, Fixed margin) const;
    // Whether he can go up a ladder: a man on his own feet, of a man's size.
    static bool canClimb(const Unit& u);
    // His wounds close by so much (rest, a well: Conquest::mendStep), and his horse's.
    void mend(EntityId id, int32_t hp, int32_t mountHp);
    // A watchtower's places taken (two at most).
    int32_t perchedOn(size_t tower) const;
    static constexpr int32_t kPerchPlaces = 2;
    // A tower's engine (a ballista) goes into a fight with this many bolts.
    static constexpr int32_t kEngineBolts = 12;
    // Timber flung from `from` along `dir` at about `speed` m/s: beams, planks and splinters (sim objects that hurt the
    // men they strike by their weight and speed), `heft` the share of beams and planks against splinters (0 to 100).
    void throwTimber(const Vec3& from, const Vec3& dir, Fixed speed, int32_t pieces, int32_t heft);
    // Whether a man should sally against the engine `mark`: horse of a garrison, with an engine in reach and weakly guarded.
    bool sortieWorth(const Unit& rider, const Unit& mark) const;
    // Whether a man can stand at `p`: not inside a building, a wall or deep water (the nav grid).
    // Poles standing in the open that were not there when the land was made (the Conquest's raised banners): solid, a hand's
    // breadth across. Set anew each tick by whoever owns them, in the region's metres; no part of a save.
    static constexpr Fixed kPostRadius = Fixed::fromRatio(1, 4);
    void setPosts(std::vector<Vec3> posts) { posts_ = std::move(posts); }
    // standable, and no tree, rock or pole within `room` of it: where a man may be set down.
    bool roomAt(const Vec3& p, Fixed room) const;
    bool standable(const Vec3& p) const { return !nav_ || !nav_->blocked(p); }
    // Whether one of this gait has any way from one place to another.
    bool reaches(const Vec3& from, const Vec3& to, Gait gait) const {
        std::vector<Vec3> way;
        return !nav_ || nav_->findPath(from, to, way, gait);
    }
    // The sandbox's tuning (game mode_sandbox.h; a match never calls it):
    // every living soldier of `type` takes `stats`, his wounds kept in proportion.
    void retune(uint8_t type, const UnitStats& stats);
    // How much a fright tells on every soldier of `owner`'s of that type (UnitStats::moraleShockPct; 0: nothing does).
    void setShock(PlayerId owner, uint8_t type, int32_t pct);

private:
    // Buckets of indices by grid cell. Lookups only, never iterated, so the
    // unordered map cannot make results depend on hashing order.
    class SpatialHash {
    public:
        explicit SpatialHash(int64_t cellMetres = 4) : cell_(cellMetres), slots_(64) {}
        // Empties every cell, keeping the room the lists grew to (the grid is rebuilt every step).
        void clear() {
            for (const uint32_t s : used_) {
                slots_[s].items.clear();
                slots_[s].used = false;
            }
            used_.clear();
        }
        void insert(uint32_t index, Fixed x, Fixed y) { slot(key(cellOf(x), cellOf(y))).items.push_back(index); }
        void remove(uint32_t index, Fixed x, Fixed y);
        // Calls fn(index) for items whose cell overlaps the square of `radius` around (x, y): cell by cell, row by row,
        // each cell's items in the order they were inserted.
        template <typename Fn>
        void query(Fixed x, Fixed y, Fixed radius, Fn&& fn) const {
            const int64_t x0 = cellOf(x - radius), x1 = cellOf(x + radius);
            const int64_t y0 = cellOf(y - radius), y1 = cellOf(y + radius);
            for (int64_t cy = y0; cy <= y1; ++cy)
                for (int64_t cx = x0; cx <= x1; ++cx) {
                    const Slot* s = find(key(cx, cy));
                    if (s == nullptr) continue;
                    for (uint32_t i : s->items) fn(i);
                }
        }

    private:
        // An open-addressing table of cells (looked up by key, never walked, so its order is not the game's).
        struct Slot {
            int64_t key = 0;
            bool used = false;
            std::vector<uint32_t> items;
        };
        int64_t cellOf(Fixed v) const { return v.floorToInt() >= 0 ? v.floorToInt() / cell_ : (v.floorToInt() - cell_ + 1) / cell_; }
        static int64_t key(int64_t cx, int64_t cy) { return (cx << 32) ^ (cy & 0xFFFFFFFF); }
        size_t home(int64_t k) const { return static_cast<size_t>((static_cast<uint64_t>(k) * 0x9E3779B97F4A7C15ull) >> 20) & (slots_.size() - 1); }
        const Slot* find(int64_t k) const {
            for (size_t i = home(k);; i = (i + 1) & (slots_.size() - 1)) {
                if (!slots_[i].used) return nullptr;
                if (slots_[i].key == k) return &slots_[i];
            }
        }
        Slot* find(int64_t k) { return const_cast<Slot*>(std::as_const(*this).find(k)); }
        Slot& slot(int64_t k) {
            if ((used_.size() + 1) * 2 > slots_.size()) grow();
            for (size_t i = home(k);; i = (i + 1) & (slots_.size() - 1)) {
                if (!slots_[i].used) {
                    slots_[i].used = true;
                    slots_[i].key = k;
                    used_.push_back(static_cast<uint32_t>(i));
                    return slots_[i];
                }
                if (slots_[i].key == k) return slots_[i];
            }
        }
        void grow() {
            std::vector<Slot> old(slots_.size() * 2);
            old.swap(slots_);
            used_.clear();
            for (Slot& s : old)
                if (s.used) slot(s.key).items = std::move(s.items);
        }
        int64_t cell_;
        std::vector<Slot> slots_;
        std::vector<uint32_t> used_;  // the slots in use
    };

    // The grounded soldiers by place, rebuilt every step (separateBodies) and asked many times: 4 m cells, each
    // cell's soldiers in one run of a flat list, in the order of their index. insert() collects, build() sorts them
    // into cells; the table is only looked up by key, never walked in its own order. The table holds four cells of a
    // row to a bucket, their soldiers one after the other in the list, so that the cells of a row that a query
    // covers are one run (two at most when it crosses a bucket) and cost one lookup.
    class UnitGrid {
    public:
        void clear() {
            pending_.clear();
            buckets_.clear();
            items_.clear();
        }
        void insert(uint32_t index, Fixed x, Fixed y) { pending_.push_back({key(cellOf(x) >> 2, cellOf(y)), static_cast<unsigned>(cellOf(x) & 3), index}); }
        void build() {
            size_t size = 64;
            while (size < pending_.size() * 3 / 2) size *= 2;
            buckets_.assign(size, Bucket{});
            where_.resize(pending_.size());
            for (size_t k = 0; k < pending_.size(); ++k) {
                Bucket& b = bucket(pending_[k].key);
                b.key = pending_[k].key;
                ++b.off[pending_[k].cell];
                where_[k] = static_cast<uint32_t>(&b - buckets_.data());
            }
            uint32_t at = 0;
            for (Bucket& b : buckets_) {
                uint16_t sum = 0;  // the cells' ends for now, their starts once filled
                for (unsigned c = 0; c < 4; ++c) b.off[c] = sum += b.off[c];
                b.off[4] = sum;
                b.start = at;
                at += sum;
            }
            items_.resize(pending_.size());
            for (size_t k = pending_.size(); k-- > 0;) {  // (backwards, so that each cell's run ends up in index order)
                Bucket& b = buckets_[where_[k]];
                items_[b.start + --b.off[pending_[k].cell]] = pending_[k].index;
            }
        }
        // Calls run(first, last) for the soldiers of the cells that overlap the square of `radius` round (x, y), as
        // ranges of positions in items(): row by row, cell by cell, each cell's in the order of their index.
        template <typename Run>
        void queryRuns(Fixed x, Fixed y, Fixed radius, Run&& run) const {
            if (buckets_.empty()) return;
            const int64_t x0 = cellOf(x - radius), x1 = cellOf(x + radius);
            const int64_t y0 = cellOf(y - radius), y1 = cellOf(y + radius);
            for (int64_t cy = y0; cy <= y1; ++cy)
                for (int64_t bx = x0 >> 2; bx <= x1 >> 2; ++bx) {
                    const int64_t k = key(bx, cy);
                    for (size_t i = home(k);; i = (i + 1) & (buckets_.size() - 1)) {
                        const Bucket& b = buckets_[i];
                        if (b.key == kNone) break;
                        if (b.key != k) continue;
                        const unsigned lo = bx == x0 >> 2 ? static_cast<unsigned>(x0 & 3) : 0, hi = bx == x1 >> 2 ? static_cast<unsigned>(x1 & 3) : 3;
                        if (b.off[lo] != b.off[hi + 1]) run(b.start + b.off[lo], b.start + b.off[hi + 1]);
                        break;
                    }
                }
        }
        // Calls fn(index) for each of those soldiers.
        template <typename Fn>
        void query(Fixed x, Fixed y, Fixed radius, Fn&& fn) const {
            queryRuns(x, y, radius, [&](uint32_t first, uint32_t last) {
                for (uint32_t m = first; m < last; ++m) fn(items_[m]);
            });
        }
        const std::vector<uint32_t>& items() const { return items_; }

    private:
        static constexpr int64_t kCell = 4, kNone = INT64_MIN;
        struct Bucket {
            int64_t key = kNone;
            uint32_t start = 0;
            uint16_t off[5] = {};  // where each of the four cells' soldiers start from `start`, and the end of the last
        };
        struct Pending {
            int64_t key;
            unsigned cell;  // which of the bucket's four
            uint32_t index;
        };
        static int64_t cellOf(Fixed v) { return v.floorToInt() >= 0 ? v.floorToInt() / kCell : (v.floorToInt() - kCell + 1) / kCell; }
        static int64_t key(int64_t bx, int64_t cy) { return (bx << 32) ^ (cy & 0xFFFFFFFF); }
        size_t home(int64_t k) const { return static_cast<size_t>((static_cast<uint64_t>(k) * 0x9E3779B97F4A7C15ull) >> 20) & (buckets_.size() - 1); }
        Bucket& bucket(int64_t k) {
            size_t i = home(k);
            while (buckets_[i].key != kNone && buckets_[i].key != k) i = (i + 1) & (buckets_.size() - 1);
            return buckets_[i];
        }
        std::vector<Pending> pending_;
        std::vector<uint32_t> where_, items_;
        std::vector<Bucket> buckets_;
    };

    // The solid obstacles by place (they never move): 8 m cells over the box they stand in, as one run of records
    // per row of cells, each cell's in the order of their index. A record holds what is needed to tell an obstacle
    // too far to matter, so a query reads little of the obstacles themselves.
    class ObstacleGrid {
    public:
        // (`keep`: which obstacles go in; null: the solid ones.)
        void build(const std::vector<Obstacle>& obstacles, bool (*keep)(const Obstacle&) = nullptr);
        // Calls fn(index) for obstacles whose cell overlaps the square of `radius` round (x, y), cell by cell.
        template <typename Fn>
        void query(Fixed x, Fixed y, Fixed radius, Fn&& fn) const {
            visit(x, y, radius, [&](const Rec& r) { fn(r.index); });
        }
        // As query, less the obstacles that cannot come within `keep` of `at` (those whose box, grown by `keep`, does not
        // hold it). `at` is read afresh for each, for fn may move what it points to: the cells are those of `radius`
        // round where it was at the start, and the rest is tested where it is now, as a loop over all of them would.
        template <typename Fn>
        void queryNear(const Vec3& at, Fixed radius, Fixed keep, Fn&& fn) const {
            visit(at.x, at.y, radius, [&](const Rec& r) {
                const Fixed reach = keep + r.extent;
                if (abs(at.x - r.x) < reach && abs(at.y - r.y) < reach) fn(r.index);
            });
        }

    private:
        static constexpr int64_t kCell = 8;
        struct Rec {
            Fixed x, y, extent;
            uint32_t index;
        };
        static int64_t cellOf(Fixed v) { return v.floorToInt() >= 0 ? v.floorToInt() / kCell : (v.floorToInt() - kCell + 1) / kCell; }
        template <typename Fn>
        void visit(Fixed x, Fixed y, Fixed radius, Fn&& fn) const {
            const int64_t x0 = std::max(cellOf(x - radius) - x0_, int64_t{0}), x1 = std::min(cellOf(x + radius) - x0_, w_ - 1);
            const int64_t y0 = std::max(cellOf(y - radius) - y0_, int64_t{0}), y1 = std::min(cellOf(y + radius) - y0_, h_ - 1);
            for (int64_t cy = y0; cy <= y1 && x0 <= x1; ++cy)
                for (uint32_t k = start_[static_cast<size_t>(cy * w_ + x0)], end = start_[static_cast<size_t>(cy * w_ + x1 + 1)]; k < end; ++k) fn(recs_[k]);
        }
        int64_t x0_ = 0, y0_ = 0, w_ = 0, h_ = 0;  // the box, in cells
        std::vector<uint32_t> start_;
        std::vector<Rec> recs_;
    };

    Unit* mutableUnit(EntityId id);
    // The soldiers by place, for the scans that look at those near one (the
    // nearest enemy, the census, who is in his way): a flat grid of 8 m cells
    // built at the start of each step by counting sort: the cells row by row over the box the soldiers stand in,
    // each cell's soldiers in the order of their index.
    // Soldiers move less than kBroadMargin between builds, so a query looks that
    // much further than it asked and the caller tests the exact distance, which
    // finds exactly what a loop over every soldier would. (On a conquest's
    // ground of thousands of soldiers that loop is the whole cost of a tick.)
    static constexpr int64_t kBroadCell = 8;
    static constexpr int64_t kBroadMargin = 4;
    static constexpr int64_t kBroadCells = 2048;  // (a row of cells is 16 km; farther out is the last cell)
    static int64_t broadCell(int64_t metres) {
        return std::clamp<int64_t>((metres >= 0 ? metres / kBroadCell : (metres - kBroadCell + 1) / kBroadCell) + 1024, 0, kBroadCells - 1);
    }
    std::vector<uint32_t> broadStart_, broadItems_, broadFill_;
    std::vector<PlayerId> broadSide_;  // the side of each item (a soldier never changes his)  // per cell of the box: where its soldiers start in the items
    int64_t broadX0_ = 0, broadY0_ = 0, broadW_ = 0, broadH_ = 0;  // the box, in cells
    bool broadValid_ = false;
    void buildBroad();
    template <typename Fn>
    void nearby(Fixed x, Fixed y, Fixed radius, Fn&& fn) const;
    // As nearby, without the soldiers of one side (told from a flat list of the sides, not by looking at each).
    template <typename Fn>
    void nearbyNotOf(PlayerId side, Fixed x, Fixed y, Fixed radius, Fn&& fn) const;
    void applyCommand(const Command& cmd);
    // Begins an order (everything applyCommand does once the soldier is found and may be ordered). Not the queue's business.
    void startOrder(Unit& u, const Command& cmd);
    // The queue: whether a soldier has an order in hand, whether his current order is over, and the next one's beginning.
    void advanceQueue(Unit& u);
    // Orders (world_orders.cpp).
    void applyOrder(Unit& u, const Command& cmd);
    // Goes after his AttackUnit target: closes and fights it, or keeps to a
    // good bowshot and shoots it.
    void pursue(Unit& u);
    // Marching with initiative: true when he is fighting this tick instead of walking on.
    bool marchInitiative(Unit& u);
    // His target is down: press on against another or go back (OrderDecision).
    void targetDown(Unit& u, bool marching);
    // The enemy within `reach` of him and within the leash of his route, or null.
    Unit* crosser(Unit& u, Fixed reach);
    // How far he is from the leg of his route he is on.
    Fixed offRoute(const Unit& u, const Vec3& p) const;
    // Walks along u.path; returns true at its end.
    bool followPath(Unit& u, Fixed pace);
    // He is walking to a place on his way that must be reached, not cut (a gate's mouth, a ramp's foot, the walk), or near a turn of it. Two
    // such men bound for the same place are a file: no room between them beyond their bodies (separateBodies).
    static bool filing(const Unit& u);
    // Whether that step takes a man with no order in through a foe's open or broken door.
    bool unbidden(const Unit& u, const Vec3& next) const;
    void stickInShield(Unit& u, const Projectile& p, const Vec3& at);
    // A marching soldier struck by `by` remembers it (to answer him).
    void noteAttack(Unit& target, const Unit& by);
    void updateUnit(Unit& unit);
    void updateFlight(Unit& unit);
    // Whether a flier bound for this place (or this man) takes wing: a long way, or up onto a wall-walk or down off one.
    bool takesWing(const Unit& unit, const Vec3& goal) const;
    void updateAirborne(Unit& unit);
    // Whether he goes at a run this tick, and a tick of his wind spent if so: sent to (Command::run),
    // or closing on his foe.
    bool breaksIntoRun(Unit& u, Fixed footing);
    void chargeOn(Unit& u);  // on the march with a foe before him: does he run at him? (world_combat.cpp)
    // Walks toward `to` at the unit's ground speed; returns true on arrival.
    bool walk(Unit& unit, const Vec3& to, Fixed speedScale = Fixed::one());
    void planPath(Unit& unit, const Vec3& to);
    // A place on the ground sent to inside standing stone or a ruin's base,
    // or nearer it than his standoff: the nearest place clear of it (else
    // he would walk into the stone for ever). Places on a ruin's floor stand.
    Vec3 clearOfStone(const Vec3& p, const UnitStats& stats) const;
    // A soldier's share of its squad's route: the squad's one fastest route
    // from `from` to `goal`, with the soldier's file kept where the ground allows.
    void planMarch(Unit& unit, const Vec3& to, const Vec3& from, const Vec3& goal, int32_t men);
    // The squad's one way, `men` of them: through a narrow place, or round it if that is quicker for so many (world_band.cpp).
    std::vector<Vec3> bodyRoute(const Vec3& from, const Vec3& goal, Gait gait, int32_t men);
    // Its turns moved off the corner they hug, so that half the body has room on either side; whether any was.
    bool giveRoom(const Vec3& from, std::vector<Vec3>& route, Gait gait, int32_t men) const;
    Fixed squeeze(const Vec3& from, const std::vector<Vec3>& route, Gait gait, int32_t men, std::vector<int32_t>* narrow) const;
    void marchPath(Unit& u, const Vec3& to, const Vec3& from, const Vec3& goal, int32_t men);
    void groundArrow(const Projectile& p, const Vec3& at);
    bool openStraight(const Vec3& a, const Vec3& b, Gait gait) const;
    void groundPath(const Vec3& from, const Vec3& to, std::vector<Vec3>& out, Gait gait);
    // Routes onto, along and off castle wall-walks and their ramps (up and
    // down the ramps only, and round by the gates on the ground between);
    // false if neither end is up on a castle's walls (or the unit cannot climb).
    bool planRampartPath(Unit& unit, const Vec3& to);
    void separateBodies();
    void kickRemains(Unit& unit, const Vec3& moveDir);
    // Looses at a target; false (and nothing loosed) when no arc gets there
    // past the walls, gates and trees in the way.
    // `atWalk`: the target is a defender on a wall-walk, shot at direct (never lobbed).
    // `placed`: a missile ordered at a place (a Detonate order's, at a charge): thrown with the wind allowed for, so that
    // it comes down where it was sent; Lobbed, by the high arc as well, over the men standing before the mark (the flat
    // throw bursts on the first man in its way).
    enum class Placed : uint8_t { No, Flat, Lobbed };
    // Whether his missile can be lobbed from `origin` onto `target`: in the high arc's reach, clear of walls and trunks
    // all the way, and clear of the boughs over his own head (which a missile strikes as it does a trunk).
    bool canLob(const Unit& u, const Vec3& origin, const Vec3& target, Vec3* velocity = nullptr) const;
    // `spread`: metres more on the circle he aims within (a moving mark: leadMark).
    bool fire(Unit& unit, const Vec3& target, bool atWalk = false, Placed placed = Placed::No, Fixed spread = {});
    // `fire`, and the reload that follows, for any shooter (world_aoe.cpp). One with a blast to throw (stones, fireballs,
    // Molotovs) chooses where it falls so as to spare his own side, or holds his fire a while (true, loosing nothing,
    // when held); a bowman's flat shot is as ever: whoever stands in the line takes it. False: no clear shot.
    bool fireAt(Unit& unit, const Vec3& target, bool atWalk = false, Fixed spread = {});
    // The rule, for a shot judged to strike a friend: held 95 times in 100 (true), loosed anyway 5 (false), by the world's
    // dice; held, it is held for a reload (Unit::heldShot), with no fresh throw for it meanwhile.
    bool holdsShot(Unit& u);
    // A shot held: another mark in his reach whose shot is clear of friends, loosed at at once (not when `ordered`: the
    // player's mark is the mark); else he waits, and after kLookAside held he looks for a spot aside or up from which one is
    // clear (lookAside). `mark`: the man he held for (nobody: a place he was ordered at).
    void heldFire(Unit& u, Unit* mark, bool ordered);
    // Holding a shot last tick, and this not a tick he looks again on (kLookAgainTicks): he holds on, nothing judged.
    bool stillHolding(Unit& u);
    // The nearest foe in his reach from `from` whose shot is clear of friends (a squad-mate's mark at a tie of kTie), not
    // `skip`; only `only` when given. Its aim, judged without the dice.
    Unit* clearMark(const Unit& u, const Vec3& from, const Unit* skip, const Unit* only, Vec3& aim, bool& atWalk, Fixed& spread);
    // Held a while with no clear mark: a spot a few metres to his side or up, never within kStepFromFoe of a foe, within
    // his post's leash, from which a foe (`only`, when given) is clear; he walks there (stepToClear). Not a man told to hold.
    void lookAside(Unit& u, const Unit* toward, const Unit* only);
    bool stepToClear(Unit& u);
    // Where to aim at a man (world_combat.cpp): ahead of him by his pace and the missile's flight, misjudged (a lead of
    // kLeadLowPct..kLeadHighPct of the true one), and the metres to widen the aim by (a share of the way he goes while it flies).
    Vec3 leadMark(const Unit& shooter, const Unit& target, Fixed& spread);
    // The same with the lead judged at `judgedPct` of the true one (no throw of the dice: for weighing a mark).
    Vec3 leadMark(const Unit& shooter, const Unit& target, Fixed& spread, int32_t judgedPct) const;
    // A bowman aims at the body, not at the feet: `at` raised to the man's chest (an arrow; anything else is thrown at the ground).
    static Vec3 chestOf(const Unit& shooter, const Unit& target, const Vec3& at);
    // Where a missile aimed at `aim` from `origin` bursts: a flat shot (fireball, Molotov) on the first man in its way.
    Vec3 burstPoint(const Unit& shooter, const Vec3& origin, const Vec3& aim) const;
    // A foe within a few metres of him: he is not to wait on his aim.
    bool overrun(const Unit& u) const;
    // At a mark in range this tick, called every tick he is: true when his
    // reload has run out and his bow is drawn (a fresh mark is drawn on first).
    bool readyToLoose(Unit& unit);
    // Whether a missile launched so flies clear of walls, gates and houses
    // until near its mark (woods catch some arrows; archers shoot into them).
    bool clearFlight(const Vec3& origin, const Vec3& velocity, const Vec3& target, Fixed shortOf) const;
    // Castle gates (world_gates.cpp).
    // The intact gate this soldier should hack at, or -1.
    int gateToHack(Unit& unit);
    // Queued behind others at a shut gate it is ordered through: where along
    // the doors it can get at them itself.
    bool placeAtGate(const Unit& unit, Vec3& spot) const;
    // Come up to a shut gate his orders lead through and that he will not
    // hack at (his own side's, or he has no blow to strike): nobody passes
    // it, so he stops there (or against his own men stopped before it).
    // Wait: his own gate, which is swinging open for him: he stands, his order kept.
    enum class GateHold : uint8_t { Free, Wait, Halt };
    GateHold heldAtGate(const Unit& unit) const;
    // Whether a shut gate lies between a man on the ground and a place on the other side of the walls it opens (a foe there
    // is not to be walked at: the way is round, or through the doors).
    bool shutGateBetween(const Unit& unit, const Vec3& to) const;
    // routeOf's cut: the way up to the first door that is not passable.
    void stopAtShutGate(const Unit& u, std::vector<Vec3>& way, const std::vector<uint8_t>* hidden) const;
    void updateGates();  // a gate opens to its holder's men who are bound through it, and shuts behind them
    bool gatePressed(size_t gate) const;  // foes hold the ground before a garrison's gate: it is not held open for stragglers
    void keepGates();    // garrisoned gates: stations by role, the lure (world_keep.cpp)
    // The garrison of one ring's doors (all of them, the first of the ring's gates thinking for the rest): shared among the
    // doors by where the foes are, each door's keepers in their stations.
    void keepDoors(const std::vector<size_t>& doors);
    // The foot `men` of a garrison shot at through a passable door: out at the bowmen, or beside the gateway out of their
    // sight. True: they are about it, and have no place in the horseshoe this beat.
    bool answerShots(const std::vector<size_t>& doors, const std::vector<Unit*>& men, bool inside);
    // The gates (in the world's order) of the ring this gate opens: a castle may have more than one door.
    std::vector<size_t> doorsOfRing(size_t gate) const;
    // garrisonPosts for the one door.
    std::vector<GarrisonPost> garrisonPostsAt(size_t gate, const std::vector<const UnitStats*>& men, const std::vector<EntityId>& except, const std::vector<Vec3>& alsoHeld) const;
    // Ranks across the courtyard behind a gate for each of the groups of men (counts) in turn, each group in ranks of its own,
    // every place open ground, centred on the doors' axis and clear of `avoid`: the places of each group, left to right.
    std::vector<std::vector<Vec3>> yardRanks(const Gate& g, const Rampart& ring, const std::vector<int32_t>& groups, Fixed gap, const std::vector<Vec3>& avoid) const;
    // Open courtyard ground inside the ring: not a ramp's foot or a stair, nor under the wall-walk's gallery.
    bool courtyardSpot(const Rampart& ring, const Vec3& p) const;
    void applyGateOrder(const Command& cmd);
    // What a Move order sets on a man (the route is planned after it): the goal, the pace, the way to face there.
    void beginMove(Unit& unit, const Vec3& target, Fixed speed, const Vec3& face);
    void hackGate(Unit& unit, int gate);
    void damageGate(int gate, int32_t amount, const Vec3& at, const Vec3& dir);
    // Earliest crossing of an intact gate by segment a->b, as a fraction; -1 if none.
    Fixed gateHit(const Vec3& a, const Vec3& b, Fixed limitT) const;
    // Pushes a walker out of the intact gates.
    void keepOutOfGates(Unit& unit);
    // Blasts and stones batter the gates within reach.
    void blastGates(const Vec3& at, const Explosive& ex, ProjectileKind kind);
    // Where to aim at a gate from `from`: its face on that side, half way up.
    Vec3 gateAimPoint(int gate, const Vec3& from) const;
    // An engine's stand-off (world_gates.cpp): the nearest standing gate of another's town whose doors lie within `grab` of
    // `near` and within the engine's own throw of where it stands, or -1.
    int engineGateInReach(const Unit& u, const Vec3& near, Fixed grab) const;
    // Sets the engine to batter that gate from where it is.
    void batterGate(Unit& u, int gate);
    // A siege played as one (world_siege.cpp). Derived from the men's own state at the start of each step, never saved:
    // the engines at work on a standing gate (their owner, the gate, their middle, and the way from them to it) ...
    struct Battery {
        PlayerId owner;
        int32_t gate;
        Vec3 centre, toward;
    };
    // ... and, at each breach not yet old, whether a side's wave is gathered (go) or men are still coming.
    struct Rally {
        int32_t gate;
        PlayerId owner;
        bool go;
    };
    std::vector<Battery> batteries_;
    std::vector<Rally> rallies_;
    void updateSiege();
    // Held at a breach: he is bound through it and waits outside for the rest of his side to come up.
    bool rallyHold(const Unit& u) const;
    // Escort: a foe at a sortie against engines, for the man (idle, near them) to meet; and his place on the line in front of
    // the engines, walked to or held (false: no engine of his side near enough).
    Unit* escortFoe(const Unit& u);
    bool escortSpot(Unit& u);
    // A man sent to occupy ground (Unit::occupying) who stands idle away from it walks back to it.
    bool occupyGround(Unit& u);
    // Suppression: the garrison's man on a wall-walk within reach, for a shooter outside the walls to answer first; and the
    // man a shooter takes on his own (that, unless a foe is on him, else the nearest).
    Unit* wallShooter(const Unit& u, Fixed reach);
    // One of his own side's (a grounded one) within `radius` of the place.
    bool friendNear(const Unit& u, const Vec3& at, Fixed radius) const;
    // An engine with no order and no mark in reach, the garrison's men on the wall a little beyond it: it walks up to its own reach.
    bool creepToWall(Unit& u);
    // An engine with no order (not posted, not held) and nobody in the reach at which it throws of itself: it comes up
    // toward the nearest foe within kEngineComesUp beyond that reach, as long as a man of its side with a blade stands at
    // least kEngineBehind nearer that foe than it would (it stays behind its own line). world_help.cpp.
    bool comeUpToThrow(Unit& u);
    static constexpr Fixed kEngineComesUp = Fixed::fromInt(100), kEngineBehind = Fixed::fromInt(10), kEngineLine = Fixed::fromInt(60);
    Unit* autoTarget(const Unit& u);
    // How far a man looses on his own: an engine at four fifths of its throw (a stone at the whole of it scatters wide of one man), the rest at autoRange.
    Fixed autoReach(const Unit& u) const;
    // He looses at autoTarget if one is in his reach (true: there is one, whether or not the bow is ready).
    bool shootNearby(Unit& u);
    // A route to a target beyond a shut gate: up to the gate's face (false if no gate lies between).
    bool routeToGate(const Vec3& from, const Vec3& to, std::vector<Vec3>& out, Gait gait);
    void fight(Unit& unit, Unit& enemy);
    // The blow itself, once he is in reach, facing his man and his arm is ready (world_combat.cpp); and the blow of a man
    // cut down earlier in the same tick, which was due and still lands (partingBlow: `felled_` are this tick's).
    void landBlow(Unit& unit, Unit& enemy, const Vec3& dir, Fixed dist, Fixed dz);
    void partingBlow(Unit& unit);
    std::vector<EntityId> felled_;
    // The hearts of the bands (world_band.cpp), made afresh each tick: updateHearts.
    struct Heart {
        Vec3 pos;
        Fixed spread;     // how far the middle man of them is from it
        int32_t men = 0;
    };
    std::vector<Heart> hearts_;
    // Men sent off together keep level with each other (Unit::inStep).
    void keepRanks();
    // Scavengers (world_scavenge.cpp).
    // Raiding (Command::Raid): his own fight from where he was let loose,
    // as far as he can see: fetch, throw, fall back, go again.
    void raid(Unit& u);
    // The raid is over: he holds where he is, keeping what he holds.
    void endRaid(Unit& u);
    // The raiders let loose this tick, in packs: each with those of his side
    // let loose within reach of him (by id, the first leading).
    void formPacks();
    // How many of his pack still stand; its strength about him (the raiders
    // near him, by fightingPower).
    int32_t packLeft(const Unit& u) const;
    int64_t packStrength(const Unit& u) const;
    // The foes within reach of `at`, as a threat to him (the armoured, those
    // who can catch him and braced pikes count more); and the missile troops
    // he sees whose reach covers `spot`, graded by how deep in it the spot
    // lies (`mark` himself excused; those beside him are in the crowd).
    // `covered`: whether any reach covers it. Missile troops seen by any of
    // his pack are known to him (they cry out).
    int64_t crowdAt(const Unit& u, const Vec3& at) const;
    int64_t missileCover(const Unit& u, const Vec3& spot, const Unit* mark, bool* covered) const;
    // His odds, per mille, with his pack about him against a crowd and the missiles.
    int32_t raidOdds(const Unit& u, int64_t crowd, int64_t cover) const;
    // The best foe in sight to throw at (`throwing`) or to cut down, that the
    // odds allow, out of missile troops' reach if any is; or null.
    Unit* choosePrey(Unit& u, bool throwing);
    // Falls back to one place well clear of the foes about him, out of the
    // missile troops' reach if he can, toward where the raid began; runs to
    // it (false once there, or out of time).
    void fallBack(Unit& u);
    Vec3 retreatSpot(const Unit& u) const;
    bool fallingBack(Unit& u, bool think);
    // Nothing worth taking in sight: round the foes he does see, toward their rear.
    void prowl(Unit& u, bool think);
    // Ordered at one soldier with something in hand: he throws it at him
    // (true); empty-handed he goes after him as anyone would (false).
    bool scavengeOrdered(Unit& u);
    // Not raiding, with a satchel burning down in his hands: he throws it.
    void shedBurning(Unit& u);
    // The heavies' answer: an idle soldier struck by a throw from a foe he
    // cannot reach, or with one he cannot catch at hand (`near`), turns his
    // shield to him and holds his place. Whom to face, or null.
    Unit* shieldTarget(Unit& u, Unit* near);
    // A scavenger faster than him and beyond his reach: not worth the chase.
    bool outruns(const Unit& u, const Unit& foe) const;
    // A satchel in his hands burns down; at the last it falls from them.
    void burnHeld(Unit& u);
    // He falls with something in his hands: it drops where he fell.
    void dropHeld(Unit& u);
    // A blast reaching a man with a satchel in his hands sets it off.
    void setOffHeld(Unit& u);
    // Satchel charges (world_satchels.cpp).
    // Lays one where he stands, toward `toward`, and steps back from it.
    void laySatchel(Unit& u, const Vec3& toward, Fixed reach = Fixed::zero());
    // Command::Detonate begun: the mark is the laid satchel nearest the spot shown, or the spot.
    void startDetonate(Unit& u, const Vec3& at);
    // ... and carried out, a tick of it: into reach, then the one shot, loosed direct (true: the order is done).
    bool detonateStep(Unit& u);
    // A man with a store of missiles and no order asks whether this mark is worth one: a cluster in the blast
    // (kThriftCluster men, a great beast counting for them all), or a foe on top of him; never a man running away,
    // and a grenadier's last bottle is kept for his satchels.
    bool worthAShot(const Unit& u, const Unit& target) const;
    // A dwarf or a wizard with no order and a foe within kShyReach of him: back behind the nearest of his side's
    // fighting men, or straight away from the foe (true: he is walking). Not a man told to hold; one caught at arm's
    // length fights as he can.
    bool shyAway(Unit& u);
    // Guard duty (world_guard.cpp). The man he guards now (the one named, or a living fellow of that squad), or null:
    // then the duty is over. A tick of it for a man with no order: to his place by the ward, between him and the nearest
    // threat within kGuardWatch; at a foe within kGuardMeet of the ward; else standing (true: he has done his tick).
    bool guardStep(Unit& u);
    // Fire (world_fire.cpp): a Molotov's pool lit at `at`; a tick of the fire and of timber alight; a fire thrower
    // with nothing better to do throws at a foe's gate in his reach not burning already (true: he is about it).
    void kindle(const Vec3& at, const Explosive& ex, PlayerId owner, EntityId by = kNoEntity);
    void updateFires();
    bool burnGate(Unit& u);
    void flashGround(const Vec3& at, PlayerId owner, EntityId by = kNoEntity);  // a fireball burst here: the grass or the woods under it catch
    // A fire arrow come to earth: a fire a couple of metres wide, that burns itself out (dry ground that can burn; else nothing).
    void torchGround(const Vec3& at, PlayerId owner, EntityId by);
    // A man the fire killed (in a pool, under a tree it felled) is counted a kill of the hand that lit it, if he was of
    // another side: counted and no more, as a blast's are (World::explode).
    void creditFire(EntityId by, PlayerId victimSide);
    // The man leaves the world (World::removeUnit): no fire is his any more.
    void forgetFireHand(EntityId id);
    // A pool lit at `at` (0: nothing could burn there). Its squares lit as its front reaches them; a square lit; a
    // square gone out. Scenery within reach of a square catches; a tree comes down.
    uint32_t lightPool(const Vec3& at, FirePool::Source source, PlayerId owner, int32_t burn, int32_t burnTicks, EntityId by = kNoEntity);
    void spreadPool(FirePool& pool);
    bool lightCell(FirePool& pool, int32_t x, int32_t y, bool oil);
    void catchScenery(const Vec3& at, Fixed reach, EntityId by);
    void igniteScenery(uint32_t obstacle, EntityId by);
    void updateScenery();
    // A tree's fall (SceneryFire's pose): begun from its lean now; come down; stopped rolling. And where it comes to
    // rest from a lean `from`: the angle its trunk first meets the land or something solid (`leans`: what, or -1).
    void fellTree(uint32_t idx, Fixed from);
    void landTree(uint32_t idx);
    void settleTree(uint32_t idx);
    Fixed fallRest(const Obstacle& o, uint32_t self, const Vec3& dir, Fixed from, int32_t& leans) const;
    void layTrunk(SceneryFire& s, const Obstacle& o) const;
    void crushUnder(uint32_t idx, const Vec3& from, const Vec3& to, const Vec3& rolled);
    // Something solid in the way of the segment a-b (a trunk falling or rolling): `what` the obstacle, or kHitWall, or
    // kHitTrunk for another trunk lying there.
    bool trunkBlocked(const Vec3& a, const Vec3& b, uint32_t self, int32_t& what) const;
    // Where a lying trunk is struck first along a-b (0..1 of it), or -1: the missiles' test and a falling trunk's.
    Fixed lyingTrunkHit(const Vec3& a, const Vec3& b, Fixed limitT, uint32_t skip, int32_t* which = nullptr) const;  // (`which`: its obstacle)
    void rebuildFireIndex();
    // The clock set back by `by` ticks (World::clearFight): what burns goes on burning.
    void rebaseFires(int32_t by);
    static uint64_t fireKey(int32_t x, int32_t y) { return (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32) | static_cast<uint32_t>(x); }
    // What the ground at a square is to the fire: 0 untouched, > 0 alight (hit points a second in its low byte, its
    // pool's id above), kBurnt burnt out.
    static constexpr int32_t kBurnt = -1;
    int32_t groundFire(int32_t x, int32_t y) const {
        const auto it = fireGround_.find(fireKey(x, y));
        return it == fireGround_.end() ? 0 : it->second;
    }
    void markFireNav(int32_t x, int32_t y, bool on, bool replan);
    // Men and fire. Of his own accord a man does not go into burning ground: one with no order taking him through it
    // (a march, an attack on a man he was sent at, a lit fuse in his hands) shuns it (World::walk goes round its edge
    // or stands; a man running for his life goes through only if there is no other way), and one standing in it gets
    // out by the nearest way before anything else (true: that was his tick).
    static bool shunsFire(const Unit& u);
    bool leaveFire(Unit& u);
    // Back to where he stood when the fire drove him off (Unit::fireAway), once it is out there (true: he is walking).
    bool returnFromFire(Unit& u);
    // A man turned back from a rout (Unit::rallyBack) goes back to his squad's place (true: he is walking).
    bool returnFromRout(Unit& u);
    // The satchels lying in a heap where one goes off: most go up with it as one great blast, and now and then one is flung
    // clear, to burst where it comes down (strew). Returns the blast they make together.
    Explosive heapBlast(const Vec3& at, const Explosive& burst);
    void strew(Projectile& p, const Vec3& from);
    // A satchel's blast shakes those it leaves standing near it (twice its reach), of every side.
    void blastShock(const Vec3& at, const Explosive& ex);
    // A giant hurls boulders (world_hurl.cpp): one he takes up or wrenches from the earth, at a crowd of foes (hurlStep: true
    // while he is at it). dropBoulder: struck down or off his feet with it raised.
    bool hurlStep(Unit& u);
    bool hurlMark(const Unit& u, Vec3& mark) const;
    void throwBoulder(Unit& u, const Vec3& from, const Vec3& vel);
    void dropBoulder(Unit& u);
    // Idle with satchels left and the enemy coming: lays one in their path (true).
    bool layInPath(Unit& u);
    // A Molotov thrower's shot at a satchel lying among the enemy, if he has
    // one (true, whether or not he could loose this tick).
    bool shootSatchel(Unit& u);
    // He falls with satchels still on him: to fire or a blast (`setOff`)
    // they all go up at once, one big blast; else they spill where he falls.
    void packBlast(Unit& u, bool setOff);
    // How a scavenger moves: toward `goal`, round armoured foes, by a route when the way is not clear.
    void scavengeWalk(Unit& u, const Vec3& goal);
    // The armoured foes near him: how close the nearest is inside its
    // danger (positive: too close), and which way is away from them all.
    Fixed scavengeDanger(const Unit& u, Fixed reach, Vec3* away) const;
    // The best thing in sight to take; where to go round the foes he sees.
    bool choosePrize(Unit& u);
    Vec3 prowlGoal(const Unit& u) const;
    // Where his prize is now; false when it is gone (taken, kicked, blown up).
    bool prizeAt(const Unit& u, Vec3& at) const;
    void takePrize(Unit& u);
    // Closes on `mark` with what he holds, draws back and throws it; true once thrown.
    bool strike(Unit& u, Unit& mark);
    // Hurls what he holds at `at`.
    void hurl(Unit& u, const Vec3& at);
    // Battle mechanics in world_combat.cpp.
    // The enemy to fight: the foe still in reach, or the nearest within aggro range.
    Unit* meleeTarget(Unit& unit, EntityId lastFoe);
    // Whether `foe` has no place for this man (ringed by his share, or covered by his rank from where this man could
    // stand); and the nearest other foe within `range` of him who has one (null: none).
    bool noPlace(const Unit& unit, const Unit& foe, Fixed gap) const;
    Unit* openFoe(Unit& unit, const Unit& taken, Fixed range);
    // How many men may strike one foe at once, and whether that many already do (a foe ringed, so the rest must wait or go round).
    int32_t meleeCap(const Unit& unit, const Unit& foe) const;
    bool meleeFull(const Unit& unit, const Unit& foe) const;
    // A free place on the ring at which `unit` strikes `foe`, the nearest to him and away from his friends; false when all are held.
    bool ringSlot(const Unit& unit, const Unit& foe, Vec3& slot) const;
    // Closed ranks cover each other: whether `foe`, formed in them, is covered against a man who stands the way `from` of
    // him (unit length, flat): not face to face with him, not at his back, and a formed squad-mate of his on that side.
    // Such a man finds no place there and lands no blow from there.
    bool coveredFrom(const Unit& foe, const Vec3& from) const;
    // (The ways from him to the formed squad-mates within a shoulder's reach, unit length; and the test against them.)
    static constexpr int32_t kCoverMates = 8;
    int32_t coverMates(const Unit& foe, Vec3 mates[kCoverMates]) const;
    static bool coveredBy(const Unit& foe, const Vec3& from, const Vec3* mates, int32_t n);
    // Turns toward a flat unit direction at the unit's own pace; true once facing it.
    bool turnToward(Unit& unit, const Vec3& dir) const;
    // ... degrees a tick: by his kind and arms, his drill, and the man he is; slow in closed ranks.
    int32_t turnDegrees(const Unit& unit) const;
    // A pike thrust at a rider: does it find him, and which of the two (his horse or himself)?
    bool pikeFinds(const Unit& pikeman, const Unit& rider, uint32_t missPct, Blow::Takes& takes);
    // Melee damage multiplier (percent) of a blow from `attacker` to `target`,
    // before facing: ground, high ground, prowess, the bonus against riders.
    int32_t blowPct(const Unit& attacker, const Unit& target, Fixed dist, Fixed dz) const;
    // A rider's first blow with momentum behind it.
    bool chargeReady(const Unit& unit) const;
    void charge(Unit& unit, Unit& enemy, const Vec3& dir, Fixed dist, Fixed dz);
    // Builds or spends a rider's momentum from how far it moved this tick.
    void trackMomentum(Unit& unit, const Vec3& before);
    // Veterancy beyond damage: quicker blows and reloads, quicker to rise, harder to hurt.
    int32_t veteranSteps(const Unit& u) const;
    int32_t attackTicks(const Unit& u, int32_t baseTicks) const;
    int32_t recoverTicks(const Unit& u) const;
    int32_t downTicks(const Unit& u) const;  // how long a man thrown hard is on the ground, his getting up and all
    int32_t defendedDamage(const Unit& u, int32_t amount) const;
    // Morale (world_morale.cpp): shocks from this tick's deaths, the census of
    // friends and foes, recovery, breaking and rallying; and a broken unit's flight.
    void updateMorale();
    // Veterans and heroes who see friends wavering or broken call out to them.
    void callRallies();
    // The morale at which a broken soldier rallies, and how clear of foes he
    // must be: veterans come back sooner.
    int32_t rallyMorale(const Unit& u) const;
    Fixed safeReach(const Unit& u) const;
    void flee(Unit& u);
    void shakeBySide(Unit& u, HitSide side, bool missile);
    // What a man gains at a census once calm (`friends` near him, a hero within his lead, a lord close by a broken man).
    int32_t recoveryGain(const Unit& u, int32_t friends, bool heroLeads, bool lordClose) const;
    // The lord's Rally (Command::Rally).
    void orderRally(Unit& lord);
    // Support (world_tactics.cpp): the foe of a friend fighting near him that an idle man goes to meet (null: none, or he
    // holds), and how he goes: foot straight in, horse round to the flank.
    Unit* supportFoe(Unit& u);
    // Holding, he meets only the foe who has come within a few strides of him.
    bool withinHold(const Unit& u, const Unit& foe) const;
    // Foot that stands to receive a charge (world_combat.cpp): on foot, not marching, formed in closed ranks on firm ground.
    // Met head on, a rider's charge breaks on it (pikes do more: their points). Anything else he rides through and wheels.
    bool bracedFoot(const Unit& u) const;
    // A rider at the gallop within the reach of braced foot, to their front (`going`: his step this tick): he has run onto
    // them, whomever he meant to strike (world_combat.cpp).
    void ontoPoints(Unit& u, const Vec3& going);
    // Where a blow travelling `dir` from `by` lands on `target` (world_combat.cpp): hitSide, then the ranks: a square has no
    // flank (told); a `charge` into closed ranks from anywhere ahead meets their front; a man busy with another is open in
    // the flank as in the back (not, to a charge, in closed ranks). `busy`: he fights another; `behind`: truly at his back.
    HitSide sideStruck(Unit& target, const Vec3& dir, EntityId by, bool& busy, bool& behind, bool charge);
    // A bowman with slower foot closing within kKiteReach while he reloads steps back from them (world_tactics.cpp): bows
    // beat slow foot at range. Not one told to hold, and a posted one no farther than kKiteLeash behind his post.
    bool kite(Unit& u);
    // The satchel run (world_scavenge.cpp): a scavenger at the end of a TakeSatchel march takes up the satchel lying
    // nearest him within 3 m (none: nothing); a LightFuse order lights the one in his hands (kRunFuseTicks) and
    // sends him at his mark, deaf to the enemy.
    void takeUp(Unit& u);
    void lightAndRun(Unit& u, const Command& cmd);
    // A posted bowman with a foe beyond his reach but within it of the ground his post's leash covers walks up to a bowshot
    // of him, no farther than kPostLeash from his post (a line set back from its foot still shoots what comes; it walks
    // back after: returnToPost).
    bool closeToShoot(Unit& u);
    // A man struck in the flank or back while he fights another to his front (world_tactics.cpp): his squad-mates near
    // him are shaken (a flank kFlankedSquad, the back kRearSquad; a line's weak flank more), once in kFlankedEvery, and it
    // is told (Flanked, Hit from behind) for both sides to see.
    void flankedInMelee(Unit& struck, HitSide side, bool second);
    // Whether a blow by `by` travelling `dir` comes in at the flank or back of the front `struck`'s squad is fighting on
    // against another squad (the way its engaged men near him face): a second body's flank attack, though the man struck
    // has turned to meet it. `side`: which.
    bool takenAside(const Unit& struck, const Unit& by, const Vec3& dir, HitSide& side) const;
    // A wedge's blow from the front on a man formed one rank deep (world_combat.cpp): he is out of his order, and his squad
    // is shaken to see its rank pierced.
    void brokenThrough(Unit& struck);
    // A man on a march with no foe of his own: a foe within kCloseOn of him who is fighting a man of his own squad (the
    // wings of a line that overlaps a narrower body turn in on it; world_orders.cpp).
    Unit* closesOn(Unit& u);
    // A foe over a man's head where his blade cannot go (on a wall walk, a gatehouse, a tower), whom he has nothing to throw at.
    static bool overhead(const Unit& u, const Unit& foe) {
        return u.stats.ranged.muzzleSpeed == Fixed::zero() && foe.pos.z - u.pos.z > u.stats.height + u.stats.melee.reach;
    }
    // The band and its heart (world_band.cpp).
    void updateHearts();
    Fixed freeReach(const Unit& u) const;               // how far from the heart he fights whoever is there
    bool astray(const Unit& u, const Unit& foe) const;  // this foe is too far from his band to go after
    bool rejoin(Unit& u);                               // parted from his band: back to it (true: he is walking)
    bool isPrey(const Unit& u, const Unit& o) const;
    Unit* nearestPrey(Unit& u);
    bool engageStep(Unit& u);        // an order to engage: true while it stands
    bool engageNow(const Unit& u);   // marching up to an attack (Command::march), and near enough
    bool marchShot(Unit& u);         // a bowman on an advance stops to loose (true)
    // A man told to hold steps up to a foe who is fighting a squad-mate at his shoulder or in front of him (within
    // kHoldBy of him): the rank behind fills in, the body does not stand to be cut down a man at a time (world_tactics.cpp).
    bool holdsBy(const Unit& u, const Unit& foe) const;
    // A bowman (any shooter with a reach of his own) with a foe near but not yet on him: he shoots, he does not stand to
    // meet him (world_tactics.cpp). Within kHoldStride of his reach he fights hand to hand.
    bool shootsInstead(const Unit& u, const Unit& foe) const;
    // Whether he goes at `foe` with his blade though he carries a missile: a rider (his bottle of oil is for engines, timber
    // and the ground he is ordered to throw it at), or a man whose store is spent.
    static bool bladeFirst(const Unit& u, const Unit& foe);
    // A rider with a blade and a bottle of oil (one, ever): he does not spend it of his own accord, at men, at an engine
    // or at a gate. It is thrown when he is ordered to (at an engine, the ground, a gate, timber) and by a sortie at its mark.
    static bool keepsBottle(const Unit& u);
    void support(Unit& u, Unit& foe);
    // A charge's shock, by where it lands, to the man struck and (less) the friends at his shoulder.
    void chargeShock(Unit& enemy, HitSide side, bool busy);
    void tell(TacticEvent::Kind kind, const Unit& u, int32_t detail = 0) { tactics_.push_back({kind, u.id, u.owner, u.pos, detail}); }
    // Formations (world_formation.cpp): what his formation adds to his blow where it lands (percent), to a blow or a
    // missile landing on him, and to a shock to his nerve; whether it has no flank (a square); whether it turns slowly.
    int32_t formBlowPct(const Unit& u, HitSide side) const;
    // What the target's formation takes off his blow: a wedge's edge is blunted on closed ranks more than one deep.
    int32_t formBluntedPct(const Unit& u, const Unit& target) const;
    int32_t formStruckPct(const Unit& target, HitSide side, bool missile) const;
    int32_t formShockPct(const Unit& u) const;
    // What his formation does to a blast's hurt (percent): loose order halves it; close order pays the missiles' price.
    int32_t formBlastPct(const Unit& u) const;
    int32_t formFlankShockPct(const Unit& u) const;
    bool allRound(const Unit& u) const;
    bool turnsSlowly(const Unit& u) const;
    // An arrow meant for him that never lands: among trees, or in loose order with room to step aside (told: Cover), or
    // he goes too fast to be hit square (a share by his speed, world_formation.cpp; not told).
    // (`range`: how far the arrow has come, for the share a fast mark is spared: arrowRange, from where its bowman stands.)
    bool arrowSpared(const Unit& u, bool& covered, Fixed range = Fixed::fromInt(1000));
    Fixed arrowRange(const Projectile& p, const Unit& hit) const;
    // The shield wall (world_formation.cpp): a man with a real shield, formed in closed ranks on firm ground, standing or
    // at a walk. Arrows from his front that his own shield let by are mostly caught on the locked shields; so are those
    // bound for a friend close behind him. Not from the flank or the back, and not an arrow plunging from a high arc
    // (shieldWall, above, says whether a man's shield is locked).
    bool wallCatches(const Unit& hit, const Vec3& arrowVel);
    // His formation is lost for `ticks` (told once, when it goes).
    void disorder(Unit& u, int32_t ticks);
    // The census of the ranks and the woods, with the morale census: squad-mates near, who sees whom among the trees.
    void updateRanks();
    // The first blow out of hiding: what it does to the nerve of the man struck.
    void ambush(Unit& striker, Unit& struck);
    // Calls for help and their answers (world_help.cpp).
    void callForHelp();
    // Sets a man on his way to a friend who has called (the sim's own answer, and Command::Answer). `flank`: a rider goes
    // round to the flank of the foe pressing him, the bowmen shooting at him included (a commander's ride).
    void answerCall(Unit& u, const Unit& caller, bool flank = false);
    // Posted in a ring or a square with its men about him: he keeps his place in it, as a man told to hold does, striking who
    // comes to him and running out at nobody (a man gone from it is a door left open; with the post's leash they all went).
    bool keepsRing(const Unit& u) const { return u.posted && !u.stats.mounted && u.ranked >= 2 && formationRule(u.formation).allRound; }
    static constexpr Fixed kPostLeash = Fixed::fromInt(20);
    bool withinPost(const Unit& u, const Unit& foe) const { return (foe.pos - u.postAt).flat().lengthSq() <= kPostLeash * kPostLeash; }
    // A post is ground in a line, and the line is his too: he helps a friend against a foe within kPostHelp of his post
    // (a rider posted on a wing: kPostRide), answers a call from within kPostAnswer of it when no free squad can, fights
    // whoever is at hand while he is out (no farther than kPostFar from it), and goes back to it after. (20 m for all of
    // it at first: a posted line was beaten squad by squad while its neighbours, its reserve and its horse looked on.)
    static constexpr Fixed kPostHelp = Fixed::fromInt(40), kPostRide = Fixed::fromInt(70), kPostAnswer = Fixed::fromInt(60), kPostFar = Fixed::fromInt(80),
                           kPostFarRide = Fixed::fromInt(130);
    // Posted and away from his post (helping, answering): what is at hand is his to fight, within kPostFar of it (a rider: kPostFarRide).
    bool outFromPost(const Unit& u, const Unit& foe) const {
        const Fixed far = u.stats.mounted ? kPostFarRide : kPostFar;
        return !u.homing && (u.pos - u.postAt).flat().lengthSq() > Fixed::fromInt(16) && (foe.pos - u.postAt).flat().lengthSq() <= far * far;
    }
    bool withinTether(const Unit& u, const Unit& foe) const {
        const Fixed reach = u.stats.mounted ? kPostRide : kPostHelp;
        return (foe.pos - u.postAt).flat().lengthSq() <= reach * reach || outFromPost(u, foe);
    }
    // A posted man with nothing to fight who is off his post walks back to it (true: he walks).
    bool returnToPost(Unit& u);
    // For what is as broad as an engine: another stands on that place, or too near it to let him stand there.
    bool placeTaken(const Unit& u, const Vec3& place) const;
    // A man answering: true while he is on his way (his march), false once he is there (support takes him in) or it is over.
    bool answering(Unit& u);
    // Pikes with no order stand to receive horse coming at the gallop: turned to it, braced (true: he stands).
    bool braceFor(Unit& u, const Unit& foe);
    // A healer with no order goes to a wounded friend near him who is out of his reach (true: he walks).
    bool seekWounded(Unit& u);
    // What a man looses from where he stands, in percent of his shot (a man in the water shoots worse).
    int32_t loosePct(const Unit& shooter) const;
    // Missile reach from the unit's height over the target: farther down a hill, shorter up one.
    Fixed shotRange(const Unit& u, Fixed base, const Vec3& target) const;
    bool tryHeal(Unit& unit);
    Unit* nearestEnemy(const Unit& unit, Fixed range);
    // Returns true if the blow killed the target.
    bool damage(Unit& target, int32_t amount, Unit* attacker = nullptr, const Blow& blow = {});
    // The death matrix (world_death.cpp): how the killing blow leaves the body.
    void resolveDeath(Unit& victim, const Blow& blow, int32_t overkill, const Unit* killer);
    // Riders and mounts (world_mounts.cpp).
    Blow::Takes struckOf(const Unit& target, const Unit* attacker, const Blow& blow) const;
    void part(Unit& rider, const Blow& blow, bool mountFell);
    void stepMounts();
    static int32_t wholeWind(const Unit& u);
    void hashMounts(StateHasher& h) const;
    bool shieldBlocks(const Unit& target, const Vec3& incomingDir, Fixed chanceScale);
    void knock(Unit& target, const Vec3& dir, Fixed impulse);
    void errandTick(Unit& u);  // world_errand.cpp
    void knockOutOfFight(Unit& target, const Vec3& dir, Fixed impulse);  // by a blow hand to hand: he will be back (Unit::tossed)
    void updateProjectiles();
    // Integrates a bouncing body; returns true once it has come to rest.
    bool bounce(Projectile& p, Fixed restitution, Fixed friction);
    // Debris (body parts, thrown arrows): low bounces that keep their speed,
    // then a skid to rest. Returns true once at rest.
    bool tumble(Projectile& p);
    // Credits a kill and promotes the killer when it has earned a rank.
    void creditKill(Unit& killer);
    // Damage multiplier, in percent: a hero's levels, blessings, and the edges.
    int32_t prowessPct(const Unit& u) const;
    // The same without the edges: what a hero's levels and blessings add.
    int32_t gracePct(const Unit& u) const;
    // base x pctA% x pctB%, the fraction rounded up by chance in proportion
    // (world_edges.cpp): so a few percent more is a few percent more on
    // average, not nothing until it crosses a whole point.
    int32_t scaledDamage(int32_t base, int32_t pctA, int32_t pctB = 100);
    // The surface a walker at height z stands on here: the ground, or a deck
    // within a step of z (not a wall-walk high above a gate passage).
    Fixed standingHeight(Fixed x, Fixed y, Fixed z) const;
    // Earliest solid obstacle crossed by segment a->b, as a fraction in [0, 1); -1 if none.
    // `stone` (if given) tells whether it was stone (walls, towers, houses,
    // rocks), off which arrows glance, or wood (trees, gates), which they stick in.
    // `what` (if given): which obstacle of the region it was, or kHitWall, kHitGate.
    static constexpr int32_t kHitWall = -1, kHitGate = -2;
    Fixed obstacleHit(const Vec3& a, const Vec3& b, Fixed limitT, bool masonryOnly = false, bool* stone = nullptr, int32_t* what = nullptr) const;
    // The boulder (world_boulder.cpp). How it came down: on the ground, on a man, or against something standing.
    enum class StoneFall : uint8_t { Ground, Man, Obstacle };
    // A stone in the air struck at `at` (its smash is the caller's): it goes on as a thing on the ground. False if it is
    // gone (shattered on a wall-walk, sunk).
    bool landStone(Projectile& p, const Vec3& at, StoneFall how, int32_t what);
    // One tick of a stone on the ground: its way, and the men under it. True when it is gone.
    bool rollStone(Projectile& p);
    // One tick of its way alone (no man, no chance): what it met, for rollStone to tell and stonePath to follow.
    struct StoneStep {
        enum class Met : uint8_t { Nothing, Bounce, Water, Obstacle, Rest } met = Met::Nothing;
        Vec3 at;
        Fixed blow;        // Bounce: its speed into the ground; Obstacle: its speed into the thing
        int32_t what = 0;  // Obstacle: as obstacleHit's
    };
    StoneStep stepStone(Projectile& p) const;
    // The ground's answer to a stone coming down on it at p.pos (stepStone's, and the first landing's).
    StoneStep groundStone(Projectile& p) const;
    // The land's rise each way under a stone on `floor` there (x, y; nothing on a deck, which is level).
    Vec3 stoneSlope(Fixed x, Fixed y, Fixed floor) const;
    // What a step met, told and done: dust, a splash, the blow on a structure. True when the stone is gone.
    bool tellStone(Projectile& p, const StoneStep& step);
    Structure structureOf(int32_t what) const;
    // The velocity `engine` gives a stone to come down at `at`, and where it leaves the arm (`origin`), as World::fire has it.
    Vec3 stoneLaunch(const Unit& engine, const Vec3& at, Vec3& origin) const;
    // What a stone thrown by `u` at `mark` would do as it rolls on from there, to the foe and to his own side, as
    // World::fireAt's tally of a blast reckons a wound (one stone's worth; `spread` is how wide of the mark it may fall).
    struct RollToll {
        Fixed foe, friends;
        bool badlyHurtFriend = false;
    };
    RollToll rollToll(const Unit& u, const Vec3& mark, Fixed spread) const;
    // Timber works (world_works.cpp).
    // Set pieces (world_traps.cpp).
    void updateTraps();
    void updateWhirls();
    void loose(Trap& t);
    void fellColumn(Trap& t);
    // A keg one tick on: rolling, or lying. True once it bursts against something.
    bool rollKeg(Projectile& p);
    // Sets off (or sets going) what a hard thing passing or falling at `at` strikes: kegs, and set pieces if `traps`.
    void jolt(const Vec3& at, Fixed radius, const Vec3& dir, bool traps, EntityId by = kNoEntity);
    void startSpring(Unit& u, const Command& cmd);
    std::vector<Trap> traps_;
    std::vector<Whirl> whirls_;
    // Powers called between steps, struck at the next (so that what they do is told with that step's impacts).
    struct Called {
        uint8_t kind;  // 0 lightning, 1 a shove, 2 a set piece, 3 a host forsaken (`a`: whose), 4 a burst of cold (`b`: its harm, `by`: whose; a shove's: who is spared)
        Vec3 at;
        Fixed a, b;
        EntityId by = kNoEntity;
    };
    std::vector<Called> called_;
    void strikeCalled(const Called& c);
    void initWorks();
    void updateWorks();
    // The earliest crossing of segment a->b with a standing work's timber, as a fraction (-1: none), and which.
    Fixed workHit(const Vec3& a, const Vec3& b, Fixed limitT, int32_t* which) const;
    static constexpr int32_t kHitWork = -3;  // obstacleHit's `what` for work i: kHitWork - i
    // Whether a standing work bars him at (x, y), and how it slows him (percent of his pace) where he stands.
    bool workBars(const Unit& u, Fixed x, Fixed y) const;
    // Whether a watchtower stands in his next step, and the way along its side to go round it.
    bool roundTower(const Unit& u, const Vec3& next, Vec3& way) const;
    int32_t workPacePct(const Unit& u) const;
    // A ditch bars horse and wheels.
    bool ditchBars(const Unit& u, Fixed x, Fixed y) const;
    void blastWorks(const Vec3& at, const Explosive& ex, ProjectileKind kind);
    void strikeWork(const Vec3& where, const Vec3& dir, Fixed energy);
    void strikeTowerTop(const Vec3& where, Fixed energy);
    void breakWork(size_t i, const Vec3& dir, Fixed strength);
    // The nav grid's cells a work bars (on: while it stands).
    void barWorkCells(size_t i, bool on);
    // A man's tick among the works and on a sortie (true: it is done): on a watchtower or climbing one, at a work he is
    // ordered at or barred by; and an engine answering a foe's tower engine before anything else.
    bool worksTick(Unit& u);
    bool counterBattery(Unit& u);
    // The spot on the ground his ladder stands on, behind the tower; and his place on it, `up` parts `of` the way.
    Vec3 ladderFoot(size_t tower, const Unit& u) const;
    void onLadder(Unit& u, size_t tower, int32_t up, int32_t of) const;
    // A man on a watchtower (true: he is, and has done his tick); a man come to its foot climbs it.
    bool perched(Unit& u);
    bool climbTower(Unit& u);
    // A man on his way, barred by a work of his foes (or nobody's), hacks at it (true: he struck, or waits to).
    bool hackWork(Unit& u);
    // Ordered at a work (Command::Object::Work).
    void orderAtWork(Unit& u, const Command& cmd);
    // A tower's engine: its tick (aim and loose).
    void engineTick(size_t i);
    // A garrison throws up a barricade behind a battered gate.
    void raiseBarricades();
    // A fire arrow (or a burning thing) stuck in a work.
    void arrowInWork(const Projectile& p, int32_t what);
    // A bowman with fire arrows and a timber mark of his foes' in reach looses one (true).
    bool fireAtTimber(Unit& u);
    // Forward bowmen of a garrison (on the bank before the walls, in its watchtowers) fall back when foes close or get round.
    void recallForward(const std::vector<size_t>& doors);
    // Whether he stands at a forward post of this ring's: up a watchtower, or on the bank before the walls (its ditch's).
    bool onForwardPost(const Unit& u, const Rampart& ring) const;
    const Ditch* ditchOf(const Rampart& ring) const;
    // A ring with outworks: `count` forward posts for bowmen before this door (watchtowers, then the bank), clear of `held`.
    std::vector<GarrisonPost> forwardPosts(size_t gate, size_t count, const std::vector<Vec3>& held) const;
    // A capital's last stand: its outer ward lost, the garrison falls back through the bailey's doors to the keep.
    const Rampart* lastStand(const std::vector<size_t>& doors);  // (the keep's ring while its ward is lost, else null)
    // Sorties (world_sortie.cpp): the garrison's decision, and a rider's tick of one.
    void garrisonSorties(const std::vector<size_t>& doors);
    bool sortieStep(Unit& u);
    void startSortie(Unit& u, const Command& cmd);
    std::vector<WorkState> works_;
    SpatialHash workGrid_{8};   // the works by the cells their footprints cover (looked up, never walked)
    std::map<int32_t, std::array<uint8_t, 3>> barred_;  // nav cells barred by works: how many of each kind of bar (World::barWorkCells)
    uint32_t timberLying_ = 0;  // timber remains placed (the splinters stop lying about past a budget)
    // Castle walls (world_walls.cpp).
    // Earliest entry of segment a->b into a wall's stone: its slab below the
    // walk, the parapet, a merlon (not an embrasure); -1 if none.
    Fixed wallHit(const Vec3& a, const Vec3& b, Fixed limitT) const;
    // What a falling thing at height z lands on here: the ground, or a deck
    // not far above it (not the wall-walk over a gate passage it flies through).
    Fixed surfaceBelow(Fixed x, Fixed y, Fixed z) const;
    // A point on a curtain wall's walk: the wall, its direction, and where
    // along it and how far out from its middle line the point lies.
    struct WalkSpot {
        const WallSeg* seg = nullptr;
        Vec3 dir;
        Fixed along, across, len;
    };
    bool walkSpot(const Vec3& p, WalkSpot& spot) const;
    // Keeps a soldier on a wall-walk inside the parapet, the living and the
    // dead (who lie along the walk); stops a body thrown against the parapet.
    void keepOnWalk(Unit& u);
    // An order's place on a wall-walk, drawn in from the parapet to where a body of this radius can stand (keepOnWalk holds
    // him off the stone: an embrasure's spot is for a bowman, and a bigger man sent to it would press at the merlons with
    // his order never done).
    Vec3 insideParapet(const Vec3& p, Fixed radius) const;
    // A soldier on the walk shooting out over the wall leans into his
    // embrasure (origin moves out to it); false when he stands behind a merlon.
    // A way for him among the trunks and rocks near him toward a place (world_skirt.cpp): empty if he has none.
    std::vector<Vec3> skirtTrunks(const Unit& u, const Vec3& to) const;
    bool walkShot(const Unit& shooter, const Vec3& target, Vec3& origin) const;
    // Where to aim at a mark standing at `aim` (his feet), `height` tall: a
    // defender up on a wall-walk is shot at in the chest, over the parapet
    // (true; aim moves up), anyone else at their feet.
    bool aimHigh(const Unit& shooter, Vec3& aim, Fixed height) const;
    // A gate breaking lets the arrows stuck in it fall.
    void dropGateArrows(int gate);
    // `by`: whose hand it was. The men of other sides it kills are counted his kills (Unit::kills, the results sheet's
    // row); he earns no rank by them, and nobody is told who struck him (a blast is not a foe to turn on).
    void explode(const Vec3& at, const Explosive& ex, PlayerId owner, ProjectileKind kind = ProjectileKind::Bomb,
                 DamageType cause = DamageType::Explosive, EntityId by = kNoEntity);
    // `blast`: a blast tore him (his blade and arrows fly too, and the pieces wound: Projectile::flung), and `by` whose it was.
    void spawnGibs(Unit& victim, const Vec3& from, Fixed strength, bool blast = false, EntityId by = kNoEntity);
    // `dent`: where a boulder or a standing stone comes down at `blow` m/s, a shallow dish `wide` metres to its lip. `hollow`: the
    // digging itself, for both: never in water, under a wall's or a house's foot, or deeper than the land is ever dug.
    void dent(const Vec3& at, Fixed blow, Fixed wide);
    void settleDents();
    struct Dent {
        Vec3 at;
        Fixed wide, deep;
        uint32_t due;
    };
    std::vector<Dent> dents_;  // pressed, and to show when due
    void hollow(const Vec3& at, Fixed reach, Fixed depth);
    void dig(const Vec3& at, const Explosive& ex, ProjectileKind kind);
    void blastScenery(const Vec3& at, const Explosive& ex, ProjectileKind kind, EntityId by);
    void gridCrater(uint32_t k);
    void rebaseCraters(int32_t by);
    std::vector<Crater> craters_;
    std::unordered_map<int64_t, std::vector<uint32_t>> craterGrid_;  // which reach each 8 m cell (looked up only)
    uint32_t cratersDug_ = 0;
    // A part skidding on a slope too steep to grip rolls and slides on down it (world_death.cpp).
    // Returns true while it is rolling.
    bool rollDownhill(Projectile& p);
    void spawnDebris(RemainKind kind, PlayerId owner, const Vec3& pos, const Vec3& vel, uint8_t source = kNoSource, uint32_t whose = 0);
    uint32_t partsOf(Unit& u) { return u.whose ? u.whose : u.whose = ++partsGiven_; }
    uint32_t partsGiven_ = 0;  // numbers given out (Unit::whose)
    // The first living man (not `ignore`) a flying thing passes through between two points.
    Unit* debrisHit(const Vec3& a, const Vec3& b, EntityId ignore = kNoEntity);
    void placeRemain(RemainKind kind, PlayerId owner, const Vec3& pos, const Vec3& dir, uint8_t source = kNoSource, uint32_t whose = 0);
    void clearRemain(uint32_t slot);
    // The dead in the water (world_drift.cpp). A body come to rest (killed, or landed after a blast) is borne up if
    // the water is deep enough for it; a part laid in a slot likewise (false: it lies on the bed); what never floats
    // (an arrow, a blade, a bone); a flying thing that has just gone under (it tells of the splash); and the step
    // that carries everything afloat.
    void floatBody(Unit& u);
    bool floatRemain(uint32_t slot);
    static bool sinksInWater(RemainKind kind);
    bool plunge(const Projectile& p, const Vec3& before);
    void driftAfloat();
    // Deep water drowns the living: one thrown into it (nobody walks in, nor is jostled in) flounders toward the nearest
    // footing, and is dead in kDrownTicks if he has not found it. The undead walk on its bed (gaitWades); wings are clear of it.
    static constexpr int32_t kDrownTicks = 5 * kTicksPerSecond;
    void drown();
    bool overHisHead(const Unit& u) const;
    std::vector<Vec3> stoodAt_;  // scratch of separateBodies: where each stood before the jostling
    bool carry(Vec3& pos, Fixed draught, bool heavy, uint32_t age, uint32_t who) const;
    bool drift(Vec3& pos, Fixed draught, bool heavy, uint32_t age, uint32_t who) const;
    void applyZone();
    Fixed slopeAt(Fixed x, Fixed y) const;
    bool steeperThan(Fixed x, Fixed y, Fixed limit) const;  // slopeAt(x, y) > limit, without the root
    Fixed slopeSquared(Fixed x, Fixed y) const;
    Ground groundAt(Fixed x, Fixed y) const;
    bool isWater(Fixed x, Fixed y) const;

    WorldConfig config_;
    std::vector<uint8_t> landHolders_;
    int32_t landNx_ = 0;
    Fixed landCell_ = Fixed::one();
    Vec3 landOrigin_;
    std::unique_ptr<NavGrid> nav_;
    Rng rng_;
    uint32_t tick_ = 0;
    Vec3 zoneCentre_;
    Fixed zoneRadius_;
    int32_t zonePct_ = 0;
    EntityId nextId_ = 1;
    EntityId nextUnitId_ = 1;  // the id of the next new place in units_ (a place's id is its index plus one, so units_ stays sorted by id)
    uint32_t packs_ = 0;  // raiding packs formed so far (formPacks)
    std::vector<Unit> units_;
    std::vector<EntityId> freeSlots_;  // the places men were taken out of, descending: the next man takes the last (the lowest), so a spawn costs O(1) and a removal O(places empty)
    std::vector<uint32_t> spawns_;     // how many men have come to each place (generation)
    std::vector<Projectile> projectiles_;
    std::vector<Projectile> spawned_;  // created while projectiles_ is being updated
    std::vector<ImpactEvent> impacts_;
    std::vector<HeroDeath> heroDeaths_;
    std::vector<RallyCall> rallyCalls_;
    std::vector<TacticEvent> tactics_;
    std::vector<HelpCall> helpCalls_;
    std::array<uint32_t, 8> firstCall_ = {};  // by side: the tick of its first call for help in this fight (0: none yet), state
    std::vector<uint8_t> wet_;  // updateMorale's scratch: who is wading, by place, as of this census (derived, not state)
    std::vector<OrderDecision> decisions_;
    std::vector<DeathEvent> deathEvents_;
    // Soldiers killed this step (owner, where), for their friends' morale.
    std::vector<std::pair<PlayerId, Vec3>> deaths_;
    std::vector<Remain> remains_;
    std::vector<GateState> gates_;
    std::vector<PlayerId> brokenSides_;  // breakSide, ascending
    uint64_t remainsAdded_ = 0;
    std::vector<uint32_t> changedRemains_;
    // What the water is carrying, in the order it took them: a body (its id) or a part (its slot).
    struct Floater {
        bool unit;
        uint32_t ref;
    };
    std::vector<Floater> afloat_;
    mutable std::unordered_map<uint64_t, Vec3> flowCache_;  // flowAt, a square at a time: looked up, never walked
    struct PendingExplosion {
        Vec3 at;
        Explosive ex;
        PlayerId owner;
        ProjectileKind kind;
        DamageType cause;
        EntityId by = kNoEntity;  // whose hand it was (the engine that threw the stone, the man who laid or lit the charge): his kills
    };
    std::vector<PendingExplosion> pendingExplosions_;
    std::vector<GroundFire> fires_;  // (derived from pools_ each tick)
    std::vector<FirePool> pools_;
    std::vector<FireCell> fireCells_;
    std::vector<BurntCell> burnt_;
    std::vector<SceneryFire> sceneryFires_;
    std::vector<FireEvent> fireEvents_;
    uint32_t burntEpoch_ = 0;
    uint64_t burntPlaces_ = 0;  // the sum of placeSum over burnt_ (fireSum)
    static uint64_t placeSum(int32_t x, int32_t y) { return fireKey(x, y) * 0x9E3779B97F4A7C15ULL; }
    uint32_t nextPool_ = 1;
    // Looked up, never walked: each square's state by place (groundFire), and each caught obstacle's place in sceneryFires_.
    std::unordered_map<uint64_t, int32_t> fireGround_;
    std::unordered_map<uint32_t, uint32_t> sceneryIndex_;
    std::vector<uint32_t> sceneryAlight_;  // those of sceneryFires_ still Burning or Fallen, ascending
    std::vector<uint32_t> lying_;          // trees of sceneryFires_ down (stage 1 or 2), ascending: trunks in the way
    std::vector<uint32_t> sceneryRejoin_;  // (cold trunks set falling again this tick: back into sceneryAlight_ after it)
    int32_t fireX0_ = 0, fireX1_ = -1, fireY0_ = 0, fireY1_ = -1;  // the box of the squares alight (empty: x1 < x0)
    std::map<int32_t, int32_t> fireNav_;  // nav cells with squares alight in them: how many
    ObstacleGrid fuelGrid_;  // the trees, shrubs and logs by place, built at the first fire or blast (fuelGrid)
    const ObstacleGrid& fuelGrid();
    bool fuelBuilt_ = false;
    bool fireLeaving_ = false;  // within leaveFire's walk (not state: false between a man's ticks)
    struct TestBlow {
        EntityId id;
        int32_t amount;
        Blow blow;
    };
    std::vector<LooseMount> mounts_;
    uint32_t nextMount_ = 1;
    std::vector<TestBlow> testBlows_;  // (testBlow)
    ObstacleGrid obstacleGrid_;
    std::vector<Vec3> posts_;
    Fixed obstacleReach_;  // the largest obstacle's reach from its middle (grid queries look this far)
    SpatialHash remainGrid_{4};
    UnitGrid unitGrid_;
    // separateBodies' scratch: where each soldier of unitGrid_ stands and how wide, in the grid's own order (a push
    // moves both, and the copy is kept in step), and where in that order each soldier is.
    struct Body {
        Fixed x, y, radius;
        uint32_t index;
    };
    std::vector<Body> bodies_;
    std::vector<uint32_t> bodyOf_;
    // Paths planned this tick, by (gait, start cell, goal cell): squads share routes.
    std::map<std::tuple<int, int64_t, int64_t>, std::vector<Vec3>> pathCache_;
    std::map<std::tuple<int, int32_t, int64_t, int64_t, int64_t, int64_t>, std::vector<Vec3>> bodyRoutes_;  // (cleared with it)
};

template <typename Fn>
void World::nearby(Fixed x, Fixed y, Fixed radius, Fn&& fn) const {
    if (!broadValid_) {
        for (uint32_t i = 0; i < units_.size(); ++i) fn(i);
        return;
    }
    const int64_t reach = radius.floorToInt() + 1 + kBroadMargin;
    const int64_t px = x.floorToInt(), py = y.floorToInt();
    // The cells asked for that lie in the box; a row of them is one stretch of the items.
    const int64_t cx0 = std::max(broadCell(px - reach) - broadX0_, int64_t{0}), cx1 = std::min(broadCell(px + reach) - broadX0_, broadW_ - 1);
    const int64_t cy0 = std::max(broadCell(py - reach) - broadY0_, int64_t{0}), cy1 = std::min(broadCell(py + reach) - broadY0_, broadH_ - 1);
    for (int64_t cy = cy0; cy <= cy1 && cx0 <= cx1; ++cy)
        for (uint32_t k = broadStart_[static_cast<size_t>(cy * broadW_ + cx0)], end = broadStart_[static_cast<size_t>(cy * broadW_ + cx1 + 1)]; k < end; ++k)
            fn(broadItems_[k]);
}

template <typename Fn>
void World::nearbyNotOf(PlayerId side, Fixed x, Fixed y, Fixed radius, Fn&& fn) const {
    if (!broadValid_) {
        for (uint32_t i = 0; i < units_.size(); ++i) fn(i);
        return;
    }
    const int64_t reach = radius.floorToInt() + 1 + kBroadMargin;
    const int64_t px = x.floorToInt(), py = y.floorToInt();
    const int64_t cx0 = std::max(broadCell(px - reach) - broadX0_, int64_t{0}), cx1 = std::min(broadCell(px + reach) - broadX0_, broadW_ - 1);
    const int64_t cy0 = std::max(broadCell(py - reach) - broadY0_, int64_t{0}), cy1 = std::min(broadCell(py + reach) - broadY0_, broadH_ - 1);
    for (int64_t cy = cy0; cy <= cy1 && cx0 <= cx1; ++cy)
        for (uint32_t k = broadStart_[static_cast<size_t>(cy * broadW_ + cx0)], end = broadStart_[static_cast<size_t>(cy * broadW_ + cx1 + 1)]; k < end; ++k)
            if (broadSide_[k] != side) fn(broadItems_[k]);
}

}  // namespace illyria::sim
