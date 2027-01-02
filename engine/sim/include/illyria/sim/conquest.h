#pragma once

// The conquest: the war for all of Illyria, after Warlords (docs/GAME_DESIGN.md
// §4). Eight sides each start with a capital, a hero and some gold; the other
// 72 cities are neutral, held by small garrisons. Cities pay gold every day
// and train armies; armies cost upkeep. A stack is a group of squads that
// march together across the continent on a grid of kCell cells at the
// battle's own speeds, on the battle's 30 Hz clock (docs/ONE_WORLD.md). Every
// squad is its real men, each with a place on the ground, and where armies
// meet they fight there as in any battle, with the battle's own rules
// (conquest_world.cpp): there are no dice and no battle windows.
// Deterministic: integers, fixed point and the seeded Rng only.

#include <cstdint>
#include <memory>
#include <functional>
#include <string>
#include <vector>

#include "illyria/sim/continent.h"
#include "illyria/sim/edges.h"
#include "illyria/sim/rng.h"
#include "illyria/sim/town_trees.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace illyria::sim {

// One soldier of a squad (conquest_world.cpp). Every man on the land is a unit of the conquest's one sim::World,
// stepped with the battle's own rules whether he marches, rests or fights: there is no other way he moves. Only a man
// aboard a boat is out of it (the ship carries him); he is put ashore as a unit where it lands.
struct Man {
    uint32_t id = 0;       // for ever his own
    int32_t hp = -1;       // -1: whole; 0: fallen
    int32_t mount = -1;    // a rider's beast: -1 whole, 0 lost (he goes on foot, for good)
    int32_t kills = 0;
    int32_t morale = 1000;
    int32_t rank = 0;
    uint32_t unit = 0;     // his unit in the world, or 0 (aboard a boat, or not yet put in the world)
    // Where he stands, in millimetres on the continent, and the way he faces (thousandths of a unit vector): what a
    // save keeps of him, and what the drawing glides from (bx, by: where he stood a tick ago). `placed`: ax, ay say
    // where to put him when he is next put in the world (loaded, or put ashore), else he takes his slot at his stack.
    bool placed = false;
    int32_t ax = 0, ay = 0, bx = 0, by = 0, fx = 0, fy = -1000;
    int32_t lastCool = 0, lastReload = 0;
    // What he still carries of his satchels and his store of missiles (Unit::satchels, Unit::ammo; -1: his full load),
    // kept from fight to fight: made up again only at dawn in a town of his own side (Conquest::resupply).
    int32_t satchels = -1, ammo = -1;
    // His fire arrows left (Unit::fireArrows; -1: his full load), for an archer of a squad with the fire option: spent
    // ones are made up only when his lord pays for them in a town of his own (Conquest::refit).
    int32_t arrows = -1;
    // In a ruin (conquest_ruins.cpp): the post he stands at there, one more than its number; kRushing: on his way out of its
    // tomb; kDescending: coming down in the light over it. 0: a man like any other.
    static constexpr uint8_t kRushing = 255, kDescending = 254;
    uint8_t post = 0;
    uint32_t struckTick = 0, hurtTick = 0, fightTick = 0;  // when he last struck, was hurt, or fought at all (presentation)
    // The orders waiting behind his own (Unit::queue), kept while he is out of the world (aboard a boat, or in a save). An order
    // against a particular soldier is not kept: the world's ids are made anew when the men are put back.
    std::vector<Command> queue;
    bool alive() const { return hp != 0; }
};

// One Warlords "army": a squad of soldiers of one type that fights as one.
struct Army {
    uint32_t id = 0;
    UnitType type = UnitType::LightInfantry;
    std::string name;
    int32_t soldiers = 1, fullStrength = 1;  // men alive, and the squad's full size
    int32_t kills = 0;                       // enemy soldiers it has slain
    int32_t rank = 0;                        // 0-3; heroes: level - 1 (0-8)
    // Its history: the fights it has been in (Conquest::syncMen: a fight is one more when its men fight again after
    // kBattleGapTicks of quiet), and the tick a man of it last fought.
    int32_t battles = 0;
    uint32_t foughtTick = 0;
    int32_t blessings = 0;
    // Raised or refitted with the fire option (units.h fireOption): its riders carry a Molotov each, its archers
    // kFireArrows fire arrows. Paid for (Conquest::firePrice); a plain squad carries none.
    bool fire = false;
    uint16_t drill = 0;                      // what it was taught where it was raised (town_trees.h, Drill)
    std::vector<Man> men;                    // every soldier it was raised with, the fallen among them
    bool seated = false;                     // its men are in the world (false: new, or aboard a boat)
    uint32_t bornDay = 0;
    bool ally = false;               // joined a hero from a ruin: fights for no pay
    uint8_t temples = 0;             // the temples that have blessed it, a bit each
    std::vector<uint8_t> artifacts;  // heroes: what they carry (Conquest::artifacts())
    bool hero() const { return type == UnitType::Hero; }
};

// What a computer that raises an army expects fire to be for (Conquest::wantsFire): nothing; timber to burn (a besieger
// whose mark has outworks: palisade, abatis, watchtowers; not a place with only a watchtower); engines to stop (the keeper of a fortified
// place, whose light horse sally against the besieger's train).
enum class FireUse : uint8_t { None, BurnWorks, Sortie };

// The lay of a conquest cell, as in the Warlords movement table.
enum class Lay : uint8_t { Road, Bridge, Water, Forest, Hill, Mountain, Plain, Marsh, City };

// How well the computer plays a side (docs/GAME_DESIGN.md §4.2.5). Easy is
// Warlords' Knight: it wastes money, forgets orders, reacts late and attacks
// at poor odds. Hard is the Warlord: full strategy, and no secret bonuses
// (the Warlords manual is firm that the computer plays by the same rules).
enum class Difficulty : uint8_t { Easy, Hard, Normal };  // (Normal came last: saves keep the number)
class StateHasher;

class Conquest {
public:
    // Metres. The grid is 64 x 80 cells, as it was before the map shrank to two
    // thirds and then to a third each way. 64 x 44 m and 80 x 44 m fall a
    // cell short of the map's edges, which are open sea. Nothing may assume
    // the size: marches are timed from it.
    static constexpr int32_t kCell = 44;
    // One clock with the battle (docs/ONE_WORLD.md): 30 ticks a second, and a
    // day of two minutes at normal speed. Days stay the unit of the economy
    // (gold, upkeep, training, boats), with the Warlords tables' numbers.
    static constexpr int32_t kTicksPerSecond = illyria::sim::kTicksPerSecond;
    static constexpr int32_t kTicksPerDay = 120 * kTicksPerSecond;
    // The sun keeps its own time, slower than the calendar's days (which are the economy's): once round in four of them,
    // eight minutes at normal speed, so that a fight is fought in one light and a night is long enough to be feared.
    // It is up from the start of the game, two minutes and a half of darkness in each round.
    static constexpr int32_t kSunTicks = 4 * kTicksPerDay;
    static constexpr int32_t kDuskAt = kSunTicks * 58 / 100, kNightAt = kSunTicks * 64 / 100, kDawnAt = kSunTicks * 95 / 100;
    enum class Light : uint8_t { Day, Dusk, Night, Dawn };
    Light light() const;
    // Travel times (stepTime, Stack::progress) are in hundredths of a tick.
    static constexpr int32_t kTimeScale = 100;
    static constexpr int32_t kClosed = INT32_MAX;  // a travel time: no way through
    static constexpr int32_t kLevyMen = 6;  // the men of a village's own levy: a squad of them (at four or five, the first march cost nobody his life: the lord alone is worth several)
    static constexpr int32_t kMaxStack = 8;  // squads in a group that march together; how many stand in one place is not limited
    static constexpr uint8_t kNeutral = Continent::kNeutral;
    // Boats (conquest_sea.cpp), after Warlords' navies: built in ports, they
    // carry up to seven armies over the sea, lakes and wide rivers at their
    // own speed, whatever the armies aboard could walk.
    static constexpr int32_t kBoatCapacity = 7;  // armies aboard, as a Warlords navy
    static constexpr int32_t kSeaSpeed = 6000;   // mm a second (6 m/s, about 12 knots): quicker than any walker but horse on a road
    static constexpr int32_t kBoatCost = 20, kBoatDays = 4;  // gold and days to build one
    static constexpr int32_t kBoatUpkeep = 2;    // gold a day
    // Raising a banner (conquest_capture.cpp): a city changes hands only when
    // the victors' banner has risen over it, while they stand in it unopposed.
    // Each tick it climbs kBannerBase + one point an army there (eight at
    // most): a lone army takes 0.53 of a day (about 13 hours of conquest time,
    // 64 s at normal speed), a full stack 0.16 (about 4 hours). Enemies in or
    // beside the city stop it, and pull it down when they outnumber the raisers.
    static constexpr int32_t kBannerFull = kTicksPerDay * 8 / 5;
    static constexpr int32_t kBannerBase = 2;
    // Over a lord's seat (seatOf) a banner climbs so many times slower: a lone army 1.6 days, a full stack half a day.
    static constexpr int32_t kSeatBannerSlow = 3;
    int32_t bannerSlow(int32_t city) const;  // kSeatBannerSlow for a seat its lord still holds, else 1
    // Territory (conquest_territory.cpp): the map's conquest hexes, 89 m
    // between centres (pointy-top; odd rows shifted half a hex east), each
    // claimed by the side whose armies stand in it uncontested.
    static constexpr int32_t kHexSpacing = 89;   // metres between neighbouring centres
    static constexpr int32_t kHexRowX100 = 7708; // rows apart, in centimetres (89 * sqrt(3) / 2)
    static constexpr int32_t kHexCols = 33, kHexRows = 47;
    static constexpr int32_t kClaimFull = 100;
    static constexpr int32_t kTerritoryTicks = kTicksPerDay / 10;  // the land is reckoned ten times a day

    struct Side {
        std::string name;
        int32_t gold = 0;
        bool alive = true;
        bool human = false;  // the computer plays the others (Conquest::runAi)
        Difficulty difficulty = Difficulty::Hard;
        int32_t deserted = 0;  // armies lost for want of pay
        int32_t seat = -1;     // (a landless war) the walled town he has made his seat, or -1
        uint32_t peace = 0;    // (the wild) nothing comes at his men in the open before this tick
    };
    struct Option {  // something a city can train
        UnitType type;
        int32_t days, cost;
        int32_t left = -1;  // a levy of rare troops: armies still to raise, once each (-1: common, for ever)
    };
    // A building of a town that is more than a house (docs/BUILDING_TREES.md, conquest_trees.cpp): its keep, its barracks, and
    // the houses made into workshops. `house`: which of the town's (Continent::Castle::houses), or -1, the keep. At its fork
    // (branch 0), or so many steps along one branch; and the work on hand, done by soldiers, as a banner is raised.
    struct Building {
        int32_t house = -1;
        Trade trade = Trade::Keep;
        uint8_t branch = 0, step = 0;
        bool working = false;       // `trade` of a house yet (step 0, branch 0, made: false), or the next step of `next`
        bool made = true;           // (a workshop: its conversion is done)
        uint8_t next = 0;           // the branch the work on hand is a step of (0: the conversion)
        int32_t work = 0;           // man-ticks done of it
        int32_t paidTrade = 0, paidBranch = 0;  // gold spent on it, for what undoing it gives back (half)
        int32_t rent = 0;           // what it paid a day as a house
        bool spent = false;         // a Hall of the Fallen that has given its hero back
        int32_t hands = 0;          // at it now (not saved: counted every think)
    };
    static constexpr int32_t kStepWork = 3 * kTicksPerDay;  // one man's, for a first step or a conversion; twice it for a second
    static constexpr int32_t kHandsMost = 24;
    static constexpr const char* kDear = "Not enough gold";  // (canBuild's last word: nothing else stands against it)
    struct CityState {
        uint8_t owner = kNeutral;
        int32_t defense = 4;  // 3 to 6, as in Warlords (capitals 6)
        int32_t income = 20;  // gold a day
        std::vector<Option> options;
        int32_t producing = -1;  // index into options, or -1
        int32_t progress = 0;    // days trained so far
        bool fire = false;       // what it trains is raised with the fire option (paid with it, firePrice; only a type that takes it)
        int32_t cx = 0, cy = 0;  // its cell
        int32_t vectorTo = -1;   // Warlords' LOC: new armies march to this city instead (two days more)
        bool port = false;          // on the coast: builds boats, which put out to its harbour cell
        int32_t hx = -1, hy = -1;   // the harbour: the nearest navigable water cell
        int32_t boatDays = 0;       // days left on a boat being built, or 0
        uint8_t banner = kNeutral;  // the side raising its banner here (its armies in the city), or kNeutral
        int32_t bannerProgress = 0; // to kBannerFull
        // The Darkness's frost (conquest_darkness.cpp): on every town that was ever nobody's, till a priest or a hero of its
        // lord blesses it (`blessing`: ticks he has been at it); `thawed`: the tick it broke, for the picture of it, or 0.
        bool frozen = false;
        int32_t blessing = 0;
        uint32_t thawed = 0;
        std::vector<Building> buildings;  // the keep first, then the barracks, then the workshops as they were made
    };
    // A conquest hex: who holds it and how firmly (0 to kClaimFull).
    struct Hex {
        uint8_t owner = kNeutral;
        int32_t claim = 0;
        bool land = false;     // its centre is not open water (only land is claimed)
        int32_t outpost = -1;  // the outpost tower in it (outposts()), or -1
    };
    // A banner men have raised on the open land, to hold it (conquest_banners.cpp): where (mm), whose, and how much of the work
    // is done (kBannerWork, in one man's ticks: half a day for a man alone, and each man more is as much quicker).
    struct LandBanner {
        uint32_t id = 0;
        uint8_t owner = kNeutral;
        int32_t x = 0, y = 0, up = 0;
        int32_t hands = 0;  // at it now (not saved: counted every think)
        bool flying() const { return up >= kBannerWork; }
    };
    static constexpr int32_t kBannerPrice = 40;  // gold, paid when one is begun (to lend a hand at one costs nothing)
    static constexpr int32_t kBannerWork = kTicksPerDay / 2;
    static constexpr int32_t kSightBanner = 180, kLandRemembered = kTicksPerDay;  // metres it keeps in sight; how long land left behind stays on the map
    // The buildings (conquest_trees.cpp). How many houses a town may make into workshops; whether a step may be begun (`why`, in
    // words, if not); what it costs; where a building stands. `branch` 0: a house (by `house`) made into `to`.
    int32_t workshopsMost(int32_t city) const;
    bool canBuild(uint8_t side, int32_t city, int32_t house, Trade to, int32_t branch, std::string* why = nullptr) const;
    int32_t buildPrice(int32_t city, int32_t house, Trade to, int32_t branch) const;
    int32_t stepPrice(int32_t city, Trade trade, int32_t branch, int32_t step) const;
    int32_t workNeeded(int32_t city, const Building& b) const;
    bool canUnbuild(uint8_t side, int32_t city, int32_t house) const;
    int32_t unbuildGold(int32_t city, int32_t house) const;
    const Building* buildingAt(int32_t city, int32_t house) const;  // null: a plain house
    struct Site3 {
        int64_t x = 0, y = 0, hx = 0, hy = 0;  // mm on the continent: its middle, and half its sides
        int64_t ux = 1000, uy = 0;             // ... along this way (thousandths)
    };
    Site3 siteOf(int32_t city, int32_t house) const;
    // Which step of a branch stands in the town, 0 to 2, of whichever of its buildings has it.
    int32_t stepAt(int32_t city, Trade t, uint8_t branch) const;
    int32_t pays(int32_t city) const;       // gold a day, with its market
    int32_t sightFrom(int32_t city) const;  // metres
    int32_t hallOf(uint8_t side) const;     // the town with the lord's hall, built or building, or -1
    uint16_t drillAt(int32_t city, UnitType t) const;
    // A hero who fell, on his way back to his lord's hall.
    struct Return {
        uint8_t side = 0;
        uint32_t day = 0;
        int32_t rank = 0, kills = 0, blessings = 0;
        std::string name;
    };
    const std::vector<Return>& returns() const { return returns_; }
    const std::vector<LandBanner>& landBanners() const { return landBanners_; }
    // Whether a side may raise one there, and if not why, for the player to read.
    bool canRaiseBanner(uint8_t side, int32_t x, int32_t y, std::string* why = nullptr) const;
    // An outpost tower with a flag, after Warlords' towers: at the river
    // crossings, a stronger claim on the land around it.
    struct Outpost {
        int32_t hex = 0, cx = 0, cy = 0;
        std::string name;
    };
    struct Boat {
        uint32_t id = 0;
        uint8_t owner = 0;
        std::string name;
        int32_t cx = 0, cy = 0;  // a water cell; the port's own cell while docked
        int32_t port = -1;       // the city it lies in, or -1 at sea
        uint32_t stack = 0;      // the stack aboard, or 0 (empty: docked, or anchored off a coast)
    };
    struct Stack {
        uint32_t id = 0;
        uint8_t owner = 0;
        int32_t cx = 0, cy = 0;            // cell
        std::vector<Army> armies;
        std::vector<std::pair<int32_t, int32_t>> path;  // cells still to enter
        int32_t progress = 0;              // time on the way to the next cell (kTimeScale a tick); there at legTime()
        bool garrison = false;             // a neutral city's own defenders: never moves
        uint32_t boat = 0;                 // the boat it sails in, or 0 on land
        // Where the middle of its men is, in millimetres on the continent (conquest_world.cpp), and the way it faces
        // (a unit vector in thousandths; south until it first moves). Afloat, the boat carries it: its cell says where.
        int32_t px = 0, py = 0;
        int32_t hx = 0, hy = -1000;
        int32_t orderCell = -1;  // the cell its men were last sent marching to (-1: none; kSiegeHold: standing to its engines' work)
        // Bound somewhere and held up (a foe it cannot get at, behind a wall): where it was and when it last got
        // anywhere, and how long it goes deaf to the enemy to pull itself free.
        int32_t lx = 0, ly = 0;
        uint32_t lt = 0, forceUntil = 0;
        // Its men were given orders in the world (an Order::Command): they stand to those, as a skirmish's do, and the
        // stack's own steering and habits (steer, fightAi) leave them alone until it is marched again.
        bool commanded = false;
        // Standing in a town and shot at from farther off than it would go to meet anybody (conquest_garrison.cpp): out at the
        // bowmen, out of their sight, or on the way back from either; where they last shot from (mm), and when.
        enum class Answer : uint8_t { None, Sally, Cover, Home };
        Answer answer = Answer::None;
        int32_t shotX = 0, shotY = 0;
        uint32_t shotTick = 0, answerTick = 0;
        uint32_t field = 0;    // the risen dead of this field (Field), or 0: of no side, up from nightfall to dawn
        uint32_t burying = 0;  // not 0: its men are burying the dead (Fallen::by says whom)
        bool interred = false;  // ... and have buried one, for the news when they are done
        // Of the wild (conquest_wild.cpp), and of no side: the keepers of a Place, or what is met on the march. It hunts
        // about its lair, and a Roamer is gone when its time is up.
        enum class Wild : uint8_t { None, Keeper, Roamer };
        Wild wild = Wild::None;
        int32_t wx = 0, wy = 0;  // its lair (a roamer: where it came from), mm on the continent
        uint32_t until = 0;      // a roamer's last tick
    };
    // Places in the wild (docs/WILD_ILLYRIA.md §3): laid down when the war begins, known to a side once its men have come
    // near, and taken, their keepers gone, by standing on them a while.
    struct Place {
        enum class Kind : uint8_t { BearCave, Wreck, Mill, Hoard, Cache, Well, Ruin };
        Kind kind = Kind::Hoard;
        int32_t x = 0, y = 0;    // mm on the continent
        int32_t gold = 0;
        uint32_t stack = 0;      // its keepers while they stand, or 0
        uint8_t found = 0;       // the sides that know of it, a bit each
        bool taken = false;
        uint8_t holder = 0;      // whose men are standing on it ...
        int32_t hold = 0;        // ... and for how many ticks
        uint32_t dry = 0;        // a well: no water in it before this tick; a ruin: nothing more comes out of it before then
        // A ruin (Continent::sites()): which, and how many of its bands have been seen so far (ruinWaves of them in all: all
        // but the last stand guard about it, the last is behind the door of its tomb). Its stack is those who are out now.
        int32_t site = -1;
        uint8_t wave = 0;
        uint32_t open = 0;       // the tick its tomb began to open (0: shut) ...
        uint32_t glow = 0;       // ... that its master fell, and the light came down on it ...
        uint32_t light = 0;      // ... and that a hero claimed it, and those the light brings came down in it
        uint8_t opener = 0xFF;   // the side whose man is on his way to open it
    };
    static constexpr int32_t kPlaceKinds = 7;
    // Where a landless war's lords came ashore (conquest_ports.cpp): a timber pier on the sea, the ship that brought them moored
    // beside it, their stores on the beach. A place, not a holding: nobody owns, takes or loses it. One for every side in the
    // war; none in a war begun before there were any (its lords camped inland).
    struct Port {
        uint8_t side = 0;
        int32_t cx = 0, cy = 0;     // the cell its lord's band stands in on the first day ...
        int32_t bx = 0, by = 0;     // ... and where in it (mm on the continent)
        int32_t x = 0, y = 0;       // the pier's foot on the shore (mm on the continent) ...
        int32_t ox = 0, oy = 1000;  // ... the way it runs out to sea (thousandths) ...
        int32_t length = 0;         // ... and how far (metres)
        bool left = true;           // the ship lies on its left hand, looking out to sea (else its right)
        // The village its band would come to first, for the lord's speech as they land (a new war's only: not kept in a save).
        int32_t village = -1;
        // Which way a cell lies from the port, in words ("north", "southwest").
        std::string way(int32_t toX, int32_t toY) const;
    };
    const std::vector<Port>& ports() const { return ports_; }
    std::string portName(const Port& p) const;
    // Its pier's deck, level from the shore out, in the region's coordinates (of `land`, the island's ground).
    static Deck pierOf(const Port& p, const Region& land);
    static constexpr int32_t kPierHalfWidthMm = 1700;
    // What lies on the beach by a pier: how far out from its foot and how far to its left (centimetres), how wide and high.
    struct Cargo {
        int16_t out, left, r, h;
        bool barrel;
    };
    static const std::vector<Cargo>& cargo();
    // The ruins of a wild war are fought for (conquest_wild.cpp): what is in them comes out, band after band, at an army
    // that halts there, and when all of it is down a hero who stands there takes the treasure. The place of a site, or null
    // (a temple, a sage, a war of the old rules, whose ruins are searched with dice).
    const Place* ruinAt(int32_t site) const;
    static constexpr int32_t kRuinGuards = 8;
    static constexpr int32_t kCourt = 15;                          // the court before its stair: so far from its middle (metres)
    static constexpr int32_t kDoorTicks = 3 * kTicksPerSecond;     // the door grinding open, before what is behind it bursts out
    static constexpr int32_t kComeDownTicks = 9 * kTicksPerSecond; // those the light brings, all down
    static constexpr int32_t kComeDownFrom = 24;                   // from so high (metres)
    // Whether the stack may open the tomb of the ruin it is at: its guard is down, and the door is shut.
    const Place* tombFor(uint32_t stack) const;
    // A place in the ruin's own measure (centimetres from its middle, its stair to the south), turned as it stands: mm on the continent.
    void ruinSpot(const Place& p, int32_t x, int32_t y, int32_t& mx, int32_t& my) const;
    static bool postIs(uint8_t post);  // whether there is such a post (Man::post), for a save
    static int32_t ruinWaves(int32_t guardian);
    static const char* ruinGuard(int32_t guardian);  // what its last band is, for the news and the map
    static constexpr int32_t kLullTicks = 10 * kTicksPerSecond;  // between one band and the next
    static constexpr int32_t kHoldTicks = 4 * kTicksPerSecond;
    static constexpr int32_t kWellDays = 12;
    const std::vector<Place>& places() const { return places_; }
    static const char* placeName(Place::Kind k);
    // Which way it is turned, in eighths: a mill's wheel is to its river, a cave's mouth downhill, a boat lies along the shore.
    int32_t placeTurn(const Place& p) const;
    std::string near(int32_t xMm, int32_t yMm) const;  // the nearest town's name
    // Where men fell in the open (conquest_dead.cpp): the land remembers them. Left unburied for many days, enough of
    // them wake at nightfall, and every night after until they are put down.
    struct Fallen {
        uint32_t man = 0;  // Man::id, his for ever: the name he had is the name he rises with
        uint8_t owner = 0;
        UnitType type = UnitType::LightInfantry;
        int32_t rank = 0;
        int32_t x = 0, y = 0;  // where he lies, mm on the continent
        // His burial (digGraves): the stack told to bury him, or 0; the man-ticks of digging done; how long they have
        // been at it with nobody getting to him; and his body in the world while it lies there (not kept in a save).
        uint32_t by = 0;
        int32_t dug = 0, wait = 0;
        int32_t gx = 0, gy = 0;  // where his grave is, once men are sent to dig it (mm on the continent)
        uint32_t unit = 0;
        // Blown apart: what there is of him to bury is his head, and x, y is where it lies. Lost: his body, or his head,
        // went into water too deep to wade, and nobody can bury him unless a river casts it up again. And the number the
        // parts of him are known by in the world (Unit::whose; not kept in a save, as they are not).
        bool blown = false, lost = false;
        uint32_t parts = 0;
    };
    // A grave filled in.
    struct Mound {
        uint32_t man = 0;  // Man::id of who lies in it
        int32_t x = 0, y = 0;
        uint32_t at = 0;  // the tick it was filled in: his soul goes up from it then, and heather grows over it after
    };
    struct Field {
        uint32_t id = 0;
        int32_t x = 0, y = 0;  // the first to fall there, mm on the continent
        uint32_t last = 0;     // when the last man fell
        std::vector<Fallen> lie;
        uint32_t stack = 0;    // the stack of the risen while they are up, or 0
        bool woke = false;     // they have risen before: they do every night
        bool told = false;     // the crows have been told of
        uint8_t sides = 0;     // whose men they were, a bit each (kept for the news when all are put down)
        std::string lord;      // the first hero to fall there
    };
    enum class Unrest : uint8_t { Quiet, Uneasy, Risen };  // Uneasy: crows and mist; they rise within kOmenTicks, or at the next nightfall
    static constexpr int32_t kWakeLeast = 5;                        // fewer dead than this never wake
    static constexpr int32_t kTormented = 2;                        // one blown apart or lost to the water counts as so many
    static int32_t torment(const Field& f);                         // the field's dead, so counted
    static UnitType risesAs(const Fallen& d);                       // the lost as wights, the blown apart as ghosts, the rest as bones
    static constexpr int32_t kLieMost = 18;                         // and no more than this rise
    static constexpr int32_t kWakeDaysMost = 16, kWakeDaysLeast = 6;  // days unburied before they do: fewer, the more of them
    static constexpr int32_t kOmenTicks = 3 * kTicksPerDay;
    static constexpr int32_t kGraveTicks = 40 * kTicksPerSecond;    // one man's work to bury one
    static bool rises(UnitType t);
    const std::vector<Field>& fields() const { return fields_; }
    Unrest unrest(const Field& f) const;
    uint32_t wakesAt(const Field& f) const;          // the tick they are ripe to rise (at the next night)
    std::string fieldPlace(const Field& f) const;    // the nearest town's name
    static constexpr int32_t kDiggers = 3;                          // to a grave
    static constexpr int32_t kGraveReach = 250;                     // metres: no body farther than this is walked to
    const std::vector<Mound>& mounds() const { return mounds_; }
    // Whether the stack's men could be told to bury this body: it lies still, and near enough.
    bool canBury(uint32_t stackId, uint32_t man) const;
    // A city that changed hands, for the reports.
    struct Fight {
        uint8_t attacker = 0, defender = 0;
        int32_t city = -1;
        uint32_t day = 0;
    };

    // An army trained for another city (LOC), on its way there.
    struct Transit {
        uint8_t owner = 0;
        int32_t from = 0, to = 0;  // cities
        uint32_t arriveDay = 0;
        Army army;
    };
    // Heroes, ruins, temples and sages, after Warlords (conquest_quests.cpp).
    // Battle artifacts add to the hero's strength, command artifacts to every
    // army fighting beside the hero; some speed the stack (percent quicker:
    // the best of its heroes' counts) or pay gold daily.
    struct Artifact {
        const char* name;
        int32_t battle, command, speed, gold;
    };
    static const std::vector<Artifact>& artifacts();
    struct SiteState {
        Continent::Site::Kind kind = Continent::Site::Kind::Ruin;
        int32_t cx = 0, cy = 0;
        bool searched = false;  // ruins: the guardian slain and the treasure taken; sages: already consulted
        int32_t guardian = -1;  // ruins: which monster waits inside (guardianName, guardianStrength)
        uint8_t bit = 0;        // temples: their bit in Army::temples
        bool gifted = false;    // temples: their guard has gone with the first hero to kneel there
    };
    struct Loot {  // an artifact lying where its hero fell
        int32_t cx = 0, cy = 0;
        uint8_t artifact = 0;
    };
    struct Deed {  // a line for the news: what a side's heroes did
        uint32_t day = 0;
        uint8_t side = 0;
        std::string text;
    };
    struct Offer {  // a hero offering their sword, until the next dawn
        bool open = false;
        int32_t city = -1, price = 0;
        std::string name;
        UnitType companion = UnitType::Count;  // the troops who come with the hero (none only in an old save)
        int32_t companions = 0;                // how many squads of them
        int32_t rank = 0;                      // the hero's level less one: 0 to 2
    };
    static const char* guardianName(int32_t guardian);
    static int32_t guardianStrength(int32_t guardian);
    // The site at a cell, or -1; sites() follows Continent::sites().
    int32_t siteAt(int32_t cx, int32_t cy) const;
    const std::vector<SiteState>& sites() const { return sites_; }
    const std::vector<Loot>& loot() const { return loot_; }
    const std::vector<Deed>& deeds() const { return deeds_; }
    const Offer& offer(uint8_t side) const { return offers_[side]; }
    // Whether the stack could search where it stands now (a hero at a ruin or
    // sage, anyone at a temple that has not yet blessed them all).
    bool canSearch(uint32_t stackId) const;
    // Command bonus an army brings its side in battle (heroes' command artifacts).
    static int32_t command(const Army& a);

    // Who plays: the faction the player starts as (the one whose hero and capital are seat 0, as ever: the
    // player is always side 0 and blue), and which of the other factions are computer lords (a bit a faction,
    // by the continent's order). A faction in neither is not in the game at all: its capital and towns are
    // plain neutral places with neutral garrisons, and no lord, army or AI. The default is as it always was:
    // the first faction against all the others. Part of the saved game.
    struct Setup {
        uint8_t player = 0;
        uint8_t enemies = 0xFF;
        // Nobody begins with a castle (docs/WILD_ILLYRIA.md): each lord camps in the open with a warband, his old capital
        // neutral behind its garrison. And the wild: places to find, their keepers, and what is met on the march.
        bool landless = false, wild = false;
        bool operator==(const Setup& o) const { return player == o.player && landless == o.landless && wild == o.wild && (enemies & ~(1u << player)) == (o.enemies & ~(1u << o.player)); }
    };
    Conquest(const Continent& continent, uint64_t seed) : Conquest(continent, seed, Setup{0, 0xFF}) {}
    Conquest(const Continent& continent, uint64_t seed, Setup setup);
    const Setup& setup() const { return setup_; }
    // The faction (the continent's order, for names and what it trains) a side plays: sides 0 and `player` swap places.
    uint8_t factionOf(uint8_t side) const { return side == 0 ? setup_.player : side == setup_.player ? 0 : side; }
    // Whether a faction is in the game (the player's, or a chosen computer lord's).
    bool inGame(uint8_t faction) const { return faction == setup_.player || (faction < 8 && (setup_.enemies >> faction & 1)); }

    // What a side asks of the game is an Order: a plain, ordered record stamped with the tick it takes effect at.
    // Players only ever submit Orders; they are applied inside step(), at the start of the step that makes their
    // tick, in the order they were submitted, so the same Orders over the same saved game give the same game on
    // every machine (the test in tests/test_conquest_save.cpp). The calls below are what an Order does.
    struct Order {
        enum class Kind : uint8_t { Move, Produce, VectorProduction, Disband, Embark, Land, Search, Hire, BuildBoat, Command, Fire, Refit, Bury, OpenTomb, RaiseBanner, Build, Unbuild };
        Kind kind = Kind::Move;
        uint8_t side = 0;
        uint32_t tick = 0;     // the tick it takes effect at; 0: the next
        uint32_t stack = 0;    // the stack, if it concerns one
        // Move: the cell; Produce: city, option; VectorProduction: city, to; Disband: the army; BuildBoat: city; Hire: accept;
        // Fire: city, on (what it trains is raised with the fire option, or plain); Refit: the army (of `stack`, in a town of its own).
        // Build: the town, and the house (-1: the keep) with what it is to be (buildCode); `dead` the men sent to do it. Unbuild: the town, the house.
        int32_t a = 0, b = 0;
        // Move: only these squads of the stack (empty: all of it); the rest stay, a stack of their own.
        std::vector<uint32_t> armies;
        std::vector<uint32_t> dead;  // Bury: whom (Fallen::man); RaiseBanner: the men who raise it (their units), at a, b (mm)
        // Command: an order to a man of the world (his unit), as a skirmish's orders are: the stack he is of is the player's
        // to command, his men leave their march and stand to the orders they are given (Stack::commanded).
        sim::Command command;
    };
    static constexpr int32_t buildCode(int32_t house, Trade to, int32_t branch) { return (house + 1) | static_cast<int32_t>(to) << 8 | branch << 12; }
    // Queues an Order for its tick (the next, if it names none). Nothing is applied until a step runs, paused or not.
    void submit(Order order);

    void setHuman(uint8_t side, bool human);  // (the gates of its towns are kept by a garrison, or by his hand)
    void setDifficulty(uint8_t side, Difficulty d) { sides_[side].difficulty = d; }
    // Every computer side at once (what the player picks at the start).
    void setComputerDifficulty(Difficulty d);
    // Scenario and test setup: a new stack of fresh armies. Returns its id.
    uint32_t raise(uint8_t owner, int32_t cx, int32_t cy, const std::vector<UnitType>& types);
    // Advances one tick (a thirtieth of a second at normal speed).
    void step();

    // The men on the land (conquest_world.cpp): every man of every stack that is not aboard a boat is a unit of the
    // conquest's one world, and the world steps them all, every tick, as it steps a skirmish. The stacks only think
    // (look where their men are, send them on to the next cell of a route, meet whoever comes near) every kThinkTicks.
    static constexpr int32_t kThinkTicks = 15;
    // A squad whose men fight again after this long without a blow is in another battle (Army::battles).
    static constexpr int32_t kBattleGapTicks = 60 * kTicksPerSecond;
    // Where a stack's body is, in millimetres on the continent: the middle of its men; afloat, its cell's centre and
    // how far along its leg the boat has got, `ahead` hundredths of a tick on.
    void bodyOf(const Stack& s, int32_t ahead, int32_t& x, int32_t& y) const;
    // A soldier for drawing, picking and the minimap, where he stands (metres
    // on the continent). `alive` false: a body lying where it fell, in a fight
    // still going on.
    struct Soldier {
        uint32_t id = 0, stack = 0, army = 0;
        float x = 0, y = 0, yaw = 0;
        float speed = 0;  // metres a second, as he walks
        uint8_t owner = 0;
        UnitType type = UnitType::LightInfantry;
        bool alive = true, aloft = false;
        uint32_t struckTick = 0, hurtTick = 0, fightTick = 0;  // when he last struck, was hurt, or fought at all
        const Unit* unit = nullptr;  // his man in the world (to draw him hurt, fallen, or with arrows in him), until the next step
        uint32_t unitId = 0;
    };
    // Every soldier, as he stands `ahead` hundredths of a tick after the last
    // step (the presentation glides on between ticks; nothing steps).
    void soldiers(int32_t ahead, std::vector<Soldier>& out) const;
    // The fight's world, for presentation: the page's field shows it as it shows any battle (Battle::borrow), and is
    // told round each step of it (before and after), and when a fight is cleared away. Not part of the game's state.
    World* presentedWorld() { return world_.get(); }
    // The stack whose man is this unit of the fight's world (0: none).
    uint32_t stackOfUnit(uint32_t unit) const;
    // The field one of the risen came up from (Field::id), or 0: he is not one.
    uint32_t fieldOf(uint32_t unit) const {
        const Stack* s = findStack(stackOfUnit(unit));
        return s ? s->field : 0;
    }

    // The one seam of sight (fog of war, step 4 of docs/ONE_WORLD.md): may this side see a man of `owner` standing
    // at x, y (continent metres)? Everything a side is shown that is not its own goes through it: the men drawn,
    // picked and looked at, the minimap, the stacks listed, the fight the camera is taken to. With the fog off
    // everything is seen; `setSight` replaces the answer (tests).
    bool canSee(uint8_t viewer, uint8_t owner, float x, float y) const {
        if (owner == viewer) return true;
        if (sight_) return sight_(viewer, owner, x, y);
        return !fog_ || sightAt(viewer, x, y) == Sight::Seen;
    }
    // The fog of war (conquest_fog.cpp): what the men of a side that a person plays see now (kSightDay about each of them,
    // less by night, more from a town or a tower held), and what they ever saw. Black where they never were. It is only for
    // showing: nothing in the war, a computer lord's plans included, asks it. Off until the page turns it on.
    enum class Sight : uint8_t { Dark, Known, Seen };
    static constexpr int32_t kSightCell = 16, kSightDay = 180, kSightNight = 110, kSightPost = 260;  // metres
    static constexpr int32_t kSightCols = static_cast<int32_t>((Continent::kWidth + kSightCell - 1) / kSightCell);
    static constexpr int32_t kSightRows = static_cast<int32_t>((Continent::kHeight + kSightCell - 1) / kSightCell);
    void setFog(bool on);
    bool fog() const { return fog_; }
    Sight sightAt(uint8_t viewer, float x, float y) const;
    const std::vector<Sight>& sightOf(uint8_t viewer) const { return seen_[viewer & 7]; }  // kSightCols x kSightRows from the south-west; empty: not kept
    void setSight(std::function<bool(uint8_t viewer, uint8_t owner, float x, float y)> sight) { sight_ = std::move(sight); }
    // Whose eyes the page looks through: the first side a person plays.
    uint8_t localSide() const {
        for (size_t i = 0; i < sides_.size(); ++i)
            if (sides_[i].human) return static_cast<uint8_t>(i);
        return 0;
    }
    // Whether the viewer can see a town (as it can see a man of the town's holder standing in it), and so who it knows
    // holds it: its holder, or nobody it knows of. The colour of a town on the map and the minimap, the banner going up
    // over it and the news of its changing hands go through these (the land's colour and the outposts' are map knowledge,
    // seen always by decision until fog is built: ONE_WORLD.md step 4).
    bool seesCity(uint8_t viewer, int32_t city) const;
    uint8_t knownOwner(uint8_t viewer, int32_t city) const { return seesCity(viewer, city) ? cities_[static_cast<size_t>(city)].owner : kNeutral; }
    // Every man the viewer may see (soldiers() less the rest).
    void visibleSoldiers(uint8_t viewer, int32_t ahead, std::vector<Soldier>& out) const;
    void onWorldStep(std::function<void()> before, std::function<void()> after, std::function<void()> cleared) {
        beforeHook_ = std::move(before), stepHook_ = std::move(after), clearedHook_ = std::move(cleared);
    }
    // The page's own thinking for the men of the computer lords in the field: the battle's AI (game/src/battle_conquest.cpp,
    // Battle::conquestAi), which the sim cannot call. Each think it is handed the step's commands to add to. The stacks of
    // `sides` (a bit each) that are not holding a town of their own are its to play, and fightAi leaves them alone; fightAi
    // still plays a garrison at its post, the player's men standing, and every man when no page is thinking (headless runs).
    void setThinker(uint8_t sides, std::function<void(std::vector<Command>&)> thinker) { thinkerSides_ = sides, thinker_ = std::move(thinker); }
    // A stack standing in a town of its own lord's: a garrison, held to its post.
    bool holdsTown(const Stack& s) const;
    int32_t menInWorld() const;  // how many men are units of the world
    // Makes the island's ground now rather than at the first fight (a few seconds, once a process).
    void prepareWorld();  // (and puts the men in it)
    const World* world() const { return world_.get(); }  // null until the first fight or prepareWorld
    // Everyone is taken out of the world and put back where he stands, with his wounds, kills and morale, and the
    // world cleared of what is in the air (what a save writes: nothing else of a moment is kept, so a game saved and
    // the game loaded from the save carry on as one).
    void reseatAll();

    // Queries.
    const Continent& continent() const { return continent_; }
    uint32_t tick() const { return tick_; }
    uint32_t day() const { return tick_ / kTicksPerDay; }
    const std::vector<Side>& sides() const { return sides_; }
    const std::vector<CityState>& cities() const { return cities_; }
    const std::vector<Stack>& stacks() const { return stacks_; }
    const std::vector<Fight>& fights() const { return fights_; }
    // The stacks that quit a field (quitFields), the newest last, for the strip of events: where its men stood (mm on
    // the continent) and when. Told, not kept: no part of the game's state (not saved, not hashed).
    struct Quit {
        uint32_t tick = 0;
        uint8_t owner = 0;
        int32_t px = 0, py = 0;
    };
    const std::vector<Quit>& quits() const { return quits_; }
    const std::vector<Boat>& boats() const { return boats_; }
    const Boat* findBoat(uint32_t id) const;
    // A free boat of the city's owner docked there, or nullptr.
    const Boat* boatInPort(int32_t city) const;
    // Water a boat can sail: sea, lakes and wide rivers big enough to matter.
    bool navigable(int32_t cx, int32_t cy) const { return navigable_[static_cast<size_t>(cy) * nx_ + cx] != 0; }
    int32_t voyages() const { return voyages_; }  // times a stack has put to sea
    // For tests and set pieces: hand a city to a side and raise armies there.
    uint32_t grant(int32_t city, uint8_t side, UnitType type, int32_t armies);
    const Stack* findStack(uint32_t id) const;
    int32_t width() const { return nx_; }
    int32_t height() const { return ny_; }
    Lay terrainAt(int32_t cx, int32_t cy) const { return terrain_[static_cast<size_t>(cy) * nx_ + cx]; }
    // Cell centre in continent metres.
    static int32_t centre(int32_t c) { return c * kCell + kCell / 2; }
    static int32_t cellOf(int32_t metres) { return metres / kCell; }
    // Strength on the Warlords scale (1-9) of an army, before any battle modifiers.
    static int32_t strength(const Army& a);
    // Marching at the battle's speeds (conquest_march.cpp): a stack goes at
    // the pace of its slowest army, the unit's ground speed times its gait's
    // multiplier for the ground it is crossing (gait.h), climbs slowing it as
    // in battle; a stack of fliers alone goes at the long-run pace of their
    // flight cycle over anything. Speeds in millimetres a second.
    static int32_t groundSpeed(UnitType t);
    static int32_t flightPace(UnitType t);  // 0 for walkers
    static bool airborne(const Stack& s);   // every army in it flies
    // The battle ground a walker crosses a cell as: a road (and a town a road
    // runs through) is road, a hill plains to be climbed, marsh swamp;
    // Ground::DeepWater for the water and mountains closed to walkers.
    Ground groundAt(int32_t cx, int32_t cy) const;
    // The level plains (in mm) worth of walking for this gait from one cell
    // centre to a neighbour's: half the way over each ground, the climb
    // (rise: metres up, negative down) by the battle's rule. kClosed if closed.
    static int32_t effort(Gait gait, Ground from, Ground to, int32_t rise, bool diagonal);
    // How long the stack takes from a cell to a neighbour, in kTimeScale-ths
    // of a tick (afloat, at the boat's speed); kClosed if it cannot.
    int32_t stepTime(const Stack& s, int32_t ax, int32_t ay, int32_t bx, int32_t by) const;
    // The step it is on (0 if it is not marching), and the time to the end of its route.
    int32_t legTime(const Stack& s) const;
    int32_t timeLeft(const Stack& s) const;
    // Whether the stack can stand on the cell at all (on its feet or wings).
    bool passable(const Stack& s, int32_t cx, int32_t cy) const;
    // Gold a day an army costs to keep: half its training cost, as in Warlords.
    static int32_t upkeep(UnitType t);
    // Gold to train an army of this type (a levy's price for the rare ones).
    static int32_t price(UnitType t);
    // The fire option (units.h fireOption; docs/BALANCE.md, "Fire is bought"): gold for a squad's whole store, over the
    // plain squad's price (0: the type takes none): four riders' bottles, six archers' thirty fire arrows. Fire is a
    // luxury: it is priced against what it burns (an engine train and its crew, a watchtower, a stretch of palisade),
    // not against the squad's own worth, and the squad with it costs three times the plain one. A squad's upkeep is the
    // plain squad's: oil and pitch eat nothing.
    static int32_t firePrice(UnitType t);
    static int32_t price(UnitType t, bool fire) { return price(t) + (fire ? firePrice(t) : 0); }
    // Gold to make up `spent` of a squad's fire stores (bottles thrown, fire arrows loosed): each at the price it was
    // bought at, rounded up (5 gold a bottle, 1 gold a fire arrow).
    static int32_t refillPrice(UnitType t, int32_t spent);
    // The computer's judgement of the fire option, the one for a Skirmish's host (game buyArmy) and a Conquest's lord
    // (ConquestAi): whether a squad of `t` it is about to raise is raised with fire. Only where the return is plain: fire
    // arrows for a besieger with timber to burn, bottles for the keeper of a fortified place who expects engines (and for
    // a besieger, after his fire arrows, if he is rich). Never without a use (an open field), never a second squad of a
    // kind (`have`: squads of `t` with fire it has already), and never more than a fifth of its purse on fire in all
    // (`spent`: gold on fire already, of that purse).
    static bool wantsFire(UnitType t, FireUse use, int32_t purse, int32_t spent, int32_t have);
    // The squads of a type with the fire option a side has: in its stacks, on the road to it, and in training (paid for).
    int32_t keptFire(uint8_t side, UnitType t) const;
    // What a squad carries of its fire stores and what its men alive would carry full (0, 0 for a plain squad).
    static void fireLoad(const Army& a, int32_t& carried, int32_t& full);
    // Gold for the stack's army to be refitted where it stands, in a town of its own side (Order::Kind::Refit): a plain
    // squad of a type that takes the option is given it (firePrice, in proportion to its men alive, rounded up); one
    // that has it has its spent stores made up (refillPrice). 0: nothing to buy here (not in a town of its own, a type
    // that takes none, a full load).
    int32_t refitPrice(uint32_t stackId, uint32_t armyId) const;
    static int32_t armyUpkeep(const Army& a) { return a.ally ? 0 : upkeep(a.type); }  // allies serve for nothing
    // How many soldiers a fresh army of this type has.
    static int32_t squadSize(UnitType t);
    // The most armies of a type a realm keeps (and a Skirmish host buys): those who throw a blast are rare. Zero: no limit.
    static int32_t keepCap(UnitType t);
    // The armies of a type a side has: in its stacks, on the road to it (LOC), and being trained (paid for).
    int32_t kept(uint8_t side, UnitType t) const;
    bool atCap(uint8_t side, UnitType t) const { return keepCap(t) > 0 && kept(side, t) >= keepCap(t); }
    int32_t cityAt(int32_t cx, int32_t cy) const;
    int32_t citiesOwned(uint8_t side) const;
    // Gold a side's cities pay it a day (an Easy computer side wastes a fifth).
    int32_t income(uint8_t side) const;
    // Gold a day its armies cost.
    int32_t upkeepOf(uint8_t side) const;
    // 0 while the war goes on, else the winning side + 1: the last side
    // standing, or the one the others lay down their arms before (more than
    // half the towns); and when every person playing is out of the war, the
    // lord with the most towns.
    int32_t winner() const;
    const std::vector<Transit>& transits() const { return transits_; }
    // Warlords' combat, for prediction: the attack strength (AS) or defence
    // strength (DS) of each army at a cell, in the order they fight (weakest
    // first, heroes last), with every modifier of the manual's appendix.
    // A town's defenders lose a point of their walls' bonus for each of the
    // attackers' siege engines (engines: how many catapults attack).
    // In hundredths (100-900): the small edges (armyEdges) make strengths fractional.
    // opp: the cell the other side fights from, for the high ground.
    std::vector<int32_t> lineup(const std::vector<const Army*>& armies, uint8_t owner, int32_t cx, int32_t cy, bool defending, int32_t engines = 0,
                                int32_t oppX = -1, int32_t oppY = -1) const;
    static int32_t engines(const std::vector<const Army*>& armies);
    // The chance, in thousandths, that the first lineup destroys the second
    // (exact, from the Warlords dice rules).
    static int32_t winChance(const std::vector<int32_t>& attack, const std::vector<int32_t>& defence);
    // The chance, in thousandths, that these armies of a side take the cell.
    int32_t attackOdds(const std::vector<const Army*>& armies, uint8_t owner, int32_t cx, int32_t cy) const;
    // Everyone not of this side standing on a cell.
    std::vector<const Army*> defendersAt(uint8_t attacker, int32_t cx, int32_t cy) const;
    static bool flies(UnitType t);
    static bool special(UnitType t);
    // Common troops are trained in cities, slowly and dearly; rare ones
    // (heroes, beasts, monsters, allies, Myth's specialists) never are: each
    // that falls is gone for good (conquest_rare.cpp, docs/GAME_DESIGN.md §4.2.4).
    static bool trainable(UnitType t);
    static bool rare(UnitType t) { return !trainable(t) && !fieldOnly(t) && !retired(t); }
    // Types not in the conquest at all (no city trains them, no realm has
    // them): the hyena-folk, so far only in the sandbox and the battles laid out with them, and the creatures of the wild.
    static bool fieldOnly(UnitType t) { return t == UnitType::Hyena || t == UnitType::Wight || t == UnitType::Bear || t == UnitType::Ghost; }
    // "No companion" as saves and checksums write it: the number
    // UnitType::Count had when both were pinned (the hyena-folk have it now).
    // A companion is only ever a hireable rare type, never a hyena, so the
    // slot reads it back unambiguously.
    static constexpr uint64_t kNoCompanionCode = 27;
    // Where a rare type can be had: a bit each.
    enum Source : uint8_t { kFromStart = 1, kFromLevy = 2, kFromRuin = 4, kFromTemple = 8, kFromHire = 16 };
    static uint8_t sources(UnitType t);
    // The band of rare troops guarding a temple, who follow the first hero to kneel there.
    static UnitType templeGuard(uint8_t bit, int32_t& count);
    // Veterans (and better) and rare troops: what a lord cannot replace.
    static bool precious(const Army& a) { return a.hero() || rare(a.type) || a.rank >= 2; }
    // Territory: the hex of a cell, a hex's centre in continent metres, and
    // who holds the land a cell lies in (kNeutral: nobody).
    static int32_t hexOfMetres(int32_t x, int32_t y);
    static void hexCentre(int32_t hex, int32_t& x, int32_t& y);
    static void hexNeighbours(int32_t hex, std::vector<int32_t>& out);
    int32_t hexAt(int32_t cx, int32_t cy) const { return cellHex_[static_cast<size_t>(cy) * nx_ + cx]; }
    const std::vector<Hex>& hexes() const { return hexes_; }
    const std::vector<Outpost>& outposts() const { return outposts_; }
    uint8_t landOwner(int32_t cx, int32_t cy) const { return hexes_[static_cast<size_t>(hexAt(cx, cy))].owner; }
    int32_t hexesHeld(uint8_t side) const;
    // Gold a day a side's land pays: one for every kHexesPerGold hexes it holds.
    static constexpr int32_t kHexesPerGold = 5;
    // The sack of a lord's town: so many days of its income to whoever takes it (conquest_capture.cpp).
    static constexpr int32_t kSackDays = 4;
    // The capital of a side's homeland (-1: a side not in the game), whoever holds it.
    int32_t homeOf(uint8_t side) const;
    // A lord's seat: the capital he began the war with; in a landless war the first walled town he took, or the first
    // capital (-1: he has none). Whoever takes it takes his realm.
    int32_t seatOf(uint8_t side) const;
    // The council (conquest_ai.cpp): from this day, every so many days, the computer lords take stock of the war.
    static constexpr uint32_t kCouncilFrom = 30, kCouncilEvery = 10;
    static constexpr int32_t kYieldTimes = 2;  // a lord bends the knee to one with so many times his towns
    // The small edges an army fights with here (edges.h); opp: the cell the
    // other side fights from, for the high ground (-1: unknown).
    Edges armyEdges(const Army& a, const std::vector<const Army*>& side, uint8_t owner, int32_t cx, int32_t cy, bool defending,
                    int32_t oppX = -1, int32_t oppY = -1) const;
    // The same for a whole stack: the best any of its armies has.
    Edges stackEdges(const std::vector<const Army*>& armies, uint8_t owner, int32_t cx, int32_t cy, bool defending, int32_t oppX = -1,
                     int32_t oppY = -1) const;
    // Metres above the sea at a cell's centre.
    int32_t cellHeight(int32_t cx, int32_t cy) const { return cellHeight_[static_cast<size_t>(cy) * nx_ + cx]; }
    // The armies of other sides than `raiser` that have men in the town: they
    // stop its banner rising while as many as the raisers, and pull it down while more.
    int32_t bannerContest(int32_t city, uint8_t raiser) const;
    // Whether a man is one of the Darkness's: a soldier of a town nobody holds, corrupted and past fear. And who can bless a
    // freed town (conquest_darkness.cpp).
    static bool darkened(uint8_t owner, UnitType t);
    static constexpr int32_t kBlessTicks = 8 * kTicksPerSecond;
    static constexpr int64_t kHeartMm = 9000;  // of the well: at the town's heart
    static bool canBless(UnitType t);
    uint64_t checksum() const;
    // Saved games (conquest_save.cpp): the whole state as printable text, and
    // a conquest rebuilt from it on the same continent, identical to the one
    // saved (nullptr, and why, for a damaged save or one from another map).
    // New state must be written and read there too: tests/test_conquest_save.cpp
    // checks that a restored conquest carries on exactly like the original
    // (while no fight is on: a save settles any, where they stand).
    // `layout`: today's (0, kSaveLayout), or an older one the loader still reads (8 before fire was kept, 9 before the
    // fire option, 10 before a fallen tree's pose), written byte for byte as the build of that layout wrote it, of what
    // that layout kept ("" for any other). For the tests of loading old saves: they are made from today's game, so a
    // new layout does not leave them reading a stale picture of the old one.
    static constexpr uint32_t kSaveLayout = 24;
    std::string save(uint32_t layout = 0);
    static int32_t savedPlayer(const std::string& text);  // the faction a save is of, without loading it (-1: not a save)
    static std::unique_ptr<Conquest> load(const Continent& continent, const std::string& text, std::string* error = nullptr);
    uint64_t seed() const { return seed_; }

private:
    // What an Order does (applyPending, and nothing else, calls them; the computer lords' own choices, ConquestAi, are
    // theirs). A march to a cell (false if no route); LOC; a banner's army sent home; boats: lay one down in a port
    // (kBoatCost gold, ready in kBoatDays), board the stack (and friends in the port, up to kBoatCapacity) onto a free
    // boat there and put out to the harbour, or step ashore from the sea; a hero searching the ruin or sage the stack
    // stands on, or the whole stack blessed at a temple; taking (or turning down) the hero offering their service.
    friend class ConquestAi;
    friend struct ConquestOrders;  // the tests' way to ask one of them for its answer (tests/conquest_orders.h)
    bool move(uint32_t stackId, int32_t cx, int32_t cy);
    bool produce(int32_t city, int32_t option);  // -1 stops; refused for a type the realm keeps its fill of (keepCap)
    // Whether what the city trains is raised with the fire option (Order::Kind::Fire). It is charged when the training
    // is paid for, so it changes nothing of a squad already paid for: refused then, and for a town training nothing
    // that takes it.
    bool produceFire(int32_t city, bool on);
    // Order::Kind::Refit: pays refitPrice and does it (false: nothing to buy, or not the gold: all or nothing).
    bool refit(uint32_t stackId, uint32_t armyId);
    // Dawn in a town of their own: satchels, the dwarves' bottles, fireballs and stones made up to the full load. Not
    // the fire option's stores (a rider's bottle, an archer's fire arrows): those are bought again (refit).
    void resupply();
    // A soldier of the army as he is put in the world: his type's, with the fire option if his squad has it.
    static UnitStats statsOf(const Army& a) { return unitStats(a.type, a.fire, a.drill); }
    // Warlords' LOC: send what a city trains to another city of ours (-1 stops); at most four cities may send to one.
    bool vectorProduction(int32_t city, int32_t to);
    // Warlords' DISBAND: send an army home to stop paying for it (never a hero).
    bool disband(uint32_t stackId, uint32_t armyId);
    bool buildBoat(int32_t city);
    bool embark(uint32_t stackId);
    bool land(uint32_t stackId);
    bool search(uint32_t stackId);
    bool hire(uint8_t side, bool accept);
    // Move for chosen squads: they are split off into a stack of their own first (their men stay units of the world,
    // so a stack split in a fight is still in it), and the whole stack otherwise. The march is the stack's; whoever is
    // ordered is, like his men, the player's: a stack of another side is never moved.
    Stack* stackFor(const Order& o, bool splitting);
    // A Command: whose unit it is (his stack, of the side that gives it), else it is refused.
    void commandMen(const Order& o);
    // Tells the world whose land each cell is (World::setLandHolders): when the world is made, and whenever the land is reckoned.
    void syncLand();
    void initTerrain();
    void initCities();
    static std::vector<UnitType> rareStart(uint8_t faction);  // conquest_rare.cpp: the rare troops a realm begins with
    void initTrees();  // conquest_trees.cpp: what each town begins with
    void treesFromOptions(int32_t city);
    static Option optionFor(UnitType t);  // conquest.cpp: its days and its price
    bool build(uint8_t side, int32_t city, int32_t house, Trade to, int32_t branch);
    void sendBuilders(const Order& o, int32_t house);
    bool unbuild(uint8_t side, int32_t city, int32_t house);
    void finish(int32_t city, Building& b);
    void syncOptions(int32_t city);   // what it trains, after its buildings
    void buildStep();                 // the hands at each work, every think
    void treesNewDay();               // the watch made up, a hero come back
    void watchOf(int32_t city, bool whole);
    void dismissWatch(int32_t city);
    void strengthen(int32_t city, bool mend);
    void treesChangeHands(int32_t city, uint8_t side);
    void hashTrees(StateHasher& h) const;
    std::vector<Return> returns_;
    Building* building(int32_t city, int32_t house);
    void initRare();  // conquest_rare.cpp: the realms' rare troops and the levies
    void initWarbands();  // conquest_ports.cpp: a landless war's lords, each landed at his people's port
    std::vector<Port> landings() const;  // the eight nations' ports, by faction: of the land alone, the same in every war
    static std::shared_ptr<const Region> land(const Continent& continent);  // conquest_world.cpp: the whole island's ground
    std::vector<Obstacle> portStones() const;  // the crates and barrels on their shores, in the region's coordinates
    void startWarband(uint8_t side, uint8_t faction, int32_t cx, int32_t cy, const std::string& of);  // conquest.cpp
    void takeSeat(uint8_t side, int32_t city);  // conquest_capture.cpp: (a landless war) a town taken, and perhaps made his seat
    void newDay();
    void runAi(uint8_t side);  // conquest_ai.cpp
    void bannerAlarm(int32_t city);  // conquest_ai.cpp: a Hard lord answers an enemy banner over his town at once
    void deliverTransits();
    int32_t armiesAt(uint8_t owner, int32_t cx, int32_t cy) const;
    // Ports and boats (conquest_sea.cpp).
    void initSea();
    void seaDay();
    void runSeaAi(uint8_t side);
    bool planRoute(const Stack& s, int32_t tx, int32_t ty, std::vector<std::pair<int32_t, int32_t>>& out) const;
    // Quickest times from the stack to every cell (state = cell * 2 + afloat),
    // walking and, with sail, boarding own boats (assumePort: as if one lay there).
    void searchRoutes(const Stack& s, bool sail, int32_t assumePort, int32_t goal, std::vector<int32_t>& g, std::vector<int32_t>& parent) const;
    bool routeTo(const Stack& s, int32_t cell, const std::vector<int32_t>& g, const std::vector<int32_t>& parent,
                 std::vector<std::pair<int32_t, int32_t>>& out) const;
    int32_t routeTime(const Stack& s, const std::vector<std::pair<int32_t, int32_t>>& path) const;
    bool boardsBoat(const Stack& s, const std::vector<std::pair<int32_t, int32_t>>& path) const;
    bool boardIfSailing(size_t index);
    void syncBoats();
    void splitOff(size_t index, size_t keep);
    int32_t afloatPenalty(const Stack& s) const { return s.boat ? 1 : 0; }
    void moveStacks();
    void arrive(Stack& s);
    // Sorts armies into battle order and gives each its AS or DS (conquest_rules.cpp).
    void order(std::vector<Army*>& armies, uint8_t owner, int32_t cx, int32_t cy, bool defending, std::vector<int32_t>& power, int32_t engines = 0,
               int32_t oppX = -1, int32_t oppY = -1) const;
    int32_t forceModifier(const std::vector<const Army*>& armies, uint8_t owner, int32_t cx, int32_t cy, bool defending, int32_t engines) const;
    // How a stack marches (conquest_march.cpp): each gait among its walkers at
    // the speed of its slowest army of that gait (on each step the slowest of
    // them sets the time), or its fliers' pace; and its heroes' speed items.
    struct Pace {
        bool air = false;
        int32_t flight = 0;   // mm a second, for a stack in the air
        int32_t quicker = 0;  // percent
        int32_t gaits = 0;
        Gait gait[kGaitCount] = {};
        int32_t speed[kGaitCount] = {};  // mm a second
        int32_t best = 1;     // mm a second: the most it could make on any ground (the route search's estimate)
        uint8_t land = 0;     // its realm's own kinds of land (edges.h), crossed kRealmPacePct quicker on foot
    };
    Pace paceOf(const Stack& s) const;
    // A step from a cell to its neighbour in direction dir (0-7, east first,
    // round through the north: direction(dx, dy), -1 if not a neighbour), on foot or wing.
    static int32_t direction(int32_t dx, int32_t dy);
    // The Land bits (edges.h) of a cell, for the realms' home ground.
    uint8_t landAt(int32_t cx, int32_t cy) const;
    int32_t marchTime(const Pace& p, int32_t cell, int32_t dir) const;
    int32_t seaTime(int32_t dx, int32_t dy) const;  // afloat, so many cells across and up
    // Per gait, built on first use: the effort() of every step, cell x 8 + direction.
    const std::vector<int32_t>& efforts(Gait gait) const;
    mutable std::vector<std::vector<int32_t>> efforts_;
    std::vector<uint8_t> roadCell_;  // a road runs through the cell (a town's too)
    // Level plains metres from every cell to a city for a man on foot (the
    // computer lords' sense of distance; derived from the map, so not state).
    const std::vector<uint16_t>& marchField(int32_t city) const;
    mutable std::vector<std::vector<uint16_t>> marchFields_;
    bool edgeOpen(int32_t ax, int32_t ay, int32_t bx, int32_t by) const;
    bool findPath(const Stack& s, int32_t tx, int32_t ty, std::vector<std::pair<int32_t, int32_t>>& out) const;
    Army makeArmy(UnitType type, const std::string& name);
    Stack& newStack(uint8_t owner, int32_t cx, int32_t cy);
    void promote(Army& a);
    // conquest_quests.cpp
    void initSites();
    void questsNewDay();                            // artifact gold and heroes for hire
    void questAi(uint8_t side);                     // the computer's heroes go exploring
    void bury(Stack& s, int32_t cx, int32_t cy);    // the fallen leave; heroes drop what they carry
    void pickUp(Stack& s);                          // a hero takes up artifacts lying here
    void hashQuests(StateHasher& h) const;
    void endRealms();  // a lord with no town and no hero left is out of the war, there and then
    void deed(uint8_t side, std::string text);
    void templeGift(Stack& s, SiteState& site, const std::string& where);  // conquest_rare.cpp
    void offerCompanions(Offer& o);
    void hireCompanions(Stack*& home, uint8_t side, const Offer& o, int32_t city);

    const Continent& continent_;
    uint64_t seed_ = 0;
    Rng rng_;
    uint32_t tick_ = 0;
    uint32_t nextId_ = 1;
    int32_t nx_ = 0, ny_ = 0;
    std::vector<Lay> terrain_;
    std::vector<uint8_t> riverEast_, riverNorth_;  // a river runs between this cell and its east / north neighbour
    std::vector<Side> sides_;
    std::vector<CityState> cities_;
    std::vector<int16_t> cityCell_;  // per cell: the city in it, or -1 (derived from the cities, not state)
    std::vector<Stack> stacks_;
    std::vector<Fight> fights_;
    std::vector<int32_t> armiesRaised_;  // per side, for naming
    std::vector<Transit> transits_;
    Rng aiRng_;  // the computer lords' own choices, apart from the battle dice
    std::vector<SiteState> sites_;
    std::vector<Loot> loot_;
    std::vector<Deed> deeds_;
    std::vector<Offer> offers_;           // per side
    std::vector<uint8_t> artifactFound_;  // per artifact: found by someone (each exists once)
    int32_t heroesHired_ = 0;             // for naming
    std::vector<uint8_t> navigable_;
    std::vector<Boat> boats_;
    std::vector<int32_t> boatsBuilt_;  // per side, for naming
    int32_t voyages_ = 0;
    Stack* stackById(uint32_t id);
    // conquest_capture.cpp: the banners rising over cities, and a city changing hands.
    void bannerStep();
    int32_t armiesInTown(int32_t city, int32_t (&in)[9]) const;
    void transfer(int32_t city, uint8_t side);
    void handOver(int32_t city, uint8_t side);       // the town, its gates and its land change lord (no spoils, no news)
    // (`fights`: his seat was stormed, and a landless war's lord who is in the field himself is not done.)
    void fallOfRealm(uint8_t loser, uint8_t victor, bool fights = false); // a lord's seat was taken, or he bent the knee: his towns and their garrisons are the victor's
    void council();  // conquest_ai.cpp: (every tenth dawn, newDay) the weakest computer lord, outmatched, bends the knee to the strongest
    // conquest_world.cpp: the men on the land.
    void ensureWorld();
    void seat(Stack& s);                 // puts the men of the stack that are not in the world into it
    // A stack that has come into its own walled town, or whose town has just been taken, goes to the stations of a garrison
    // (World::stationMen): the men not fighting walk to them, and are then their own again.
    void station(const Stack& s);
    void release(Army& a);               // takes an army's men out of the world (boarding, disbanded), keeping what they are
    void freshWorld();                   // the world cleared of what is in the air and the men not in it put in (a save, a load)
    void settleOnRedrawnLand();          // a save of an earlier drawing of the island: its stacks and men put on today's land (conquest_save.cpp)
    void seatNew();                      // seat() for each stack with an army not seated
    void stepWorld();
    void steer(Stack& s, std::vector<Command>& commands, bool think);
    // A stack whose engines are at work on a standing gate holds its other men where they are, to be the engines' escort
    // (World::escortSpot), until the gate falls; then it marches on and they gather at the breach (World::rallyHold).
    bool siegeHeld(Stack& s, std::vector<Command>& commands, bool think);
    void fightAi(Stack& s, std::vector<Command>& commands);
    // A stack beaten in a fight quits the field (mode_rules.h: every squad of it spent, the skirmish's own test): it
    // marches for the nearest town of its side, deaf to the enemy for kQuitTicks. A garrison and a stack in its own
    // town have nowhere to go and fight on. Its state is the march's own (path, forceUntil): nothing more is saved.
    // (Not the skirmish's second test, a host worn to a third: an army's full strength here is its muster, worn by
    // every fight before this one, and a fight in the Conquest has no start to count a toll from.)
    static constexpr int32_t kQuitTicks = 30 * kTicksPerSecond;
    void quitFields();
    std::vector<Quit> quits_;
    // fightAi's grid of the units a man may fight, built at the first use in a think (scratch, not state).
    bool foeGridBuilt_ = false;
    int32_t foeCells_ = 0;
    std::vector<uint32_t> foeStart_, foeItems_;
    void syncMen(Stack& s);
    // The slots of a stack's living men in its formation, in millimetres to
    // the right of its body and ahead of it, in army order.
    void layout(const Stack& s, std::vector<std::pair<int32_t, int32_t>>& slots, bool column) const;
    void anchorOf(int32_t cx, int32_t cy, int32_t& x, int32_t& y) const;
    void holdGates(int32_t city);
    std::shared_ptr<const Region> region_;
    std::unique_ptr<World> world_;
    std::vector<int32_t> gateCity_;  // per gate of the world's region: the city it belongs to
    Setup setup_;
    std::vector<Order> pending_;
    void applyPending();  // the Orders whose tick has come, in the order submitted (step)
    std::function<void()> beforeHook_, stepHook_, clearedHook_;
    std::function<void(std::vector<Command>&)> thinker_;
    uint8_t thinkerSides_ = 0;
    std::function<bool(uint8_t, uint8_t, float, float)> sight_;
    bool fog_ = false;
    std::array<std::vector<Sight>, 8> seen_;  // by side; empty: nobody plays it
    void fogStep();
    std::array<std::vector<uint32_t>, 8> lastSeen_;  // the tick each square was last looked on (a loaded war remembers from its loading)
    std::vector<LandBanner> landBanners_;
    void raiseBanner(const Order& o);
    void landBannerStep();
    void endFight(uint64_t seed);  // the world cleared of a fight (and the presentation told)
    std::vector<int32_t> gateHp_;  // the gates' wounds as saved, until the world exists to hold them
    void gateHps(std::vector<int32_t>& out) const;
    std::vector<int32_t> gatePin_;  // the gates the player holds open or shut, as saved (pairs: gate, GatePin), likewise
    // The fire as saved (World::restoreFire), likewise: what burns and what has burnt is the land's, and is kept.
    struct SavedFire {
        std::vector<FirePool> pools;
        std::vector<FireCell> cells;
        std::vector<BurntCell> burnt;
        std::vector<SceneryFire> scenery;
        std::vector<Crater> craters;
        bool any() const { return !pools.empty() || !cells.empty() || !burnt.empty() || !scenery.empty() || !craters.empty(); }
    } fireSaved_;
    void gatePinList(std::vector<int32_t>& out) const;
    std::vector<uint32_t> boarding_;  // (transient, within a step) the stacks that reached a quay with the sea next on their route
    std::vector<std::pair<uint32_t, uint32_t>> corpses_;  // (tick to take away, unit): the fallen lie a while
    std::vector<Command> commands_, playerCommands_;  // (the player's go into the world's step after the stacks' own)
    // conquest_dead.cpp
    void fell(const Stack& s, const Army& a, const Man& m);
    void rise(Field& f);
    void lieDown(Field& f);
    bool watchTown(Stack& s, std::vector<Command>& commands);  // the Darkness's men in a town nobody holds (conquest_darkness.cpp)
    void blessStep();
    void mendStep();  // men at rest in their own town, and at a town's well (conquest_mend.cpp)
    void deadStep();
    void followDead();
    void digGraves(std::vector<Command>& commands);
    void buried(Field& f, size_t k);
    void placeGrave(Fallen& d) const;  // by where he lies, clear of the other graves and of the dead about him
    std::vector<Mound> mounds_;
    static constexpr size_t kMoundsMost = 600;  // (past it the oldest has sunk into the grass)
    void haunt(const Stack& s, std::vector<Command>& commands);
    const Field* fieldBy(const Stack& s) const;
    bool seesField(uint8_t side, const Field& f) const;
    void tellOf(const Field& f, const std::string& text);
    void hashDead(StateHasher& h) const;
    std::vector<Field> fields_;
    // conquest_wild.cpp
    void initWild();
    std::vector<Obstacle> placeStones() const;  // what of the places stands in a man's way, in the region's coordinates
    void wildStep();
    void encounter();
    void take(Place& p, uint8_t side);
    void backOff(Stack& s, std::vector<Command>& commands);   // conquest_garrison.cpp
    bool underFire(Stack& s, std::vector<Command>& commands);  // conquest_garrison.cpp
    // conquest_ruins.cpp
    static int32_t weightOf(UnitType t);              // what a man of a kind weighs in a skirmish, in tenths of a plain footman
    void ruinStep(Place& p);                          // its guards, its tomb, its light, and who claims it
    void postGuards(Place& p);
    void stirGuards(Place& p, Stack& s, int64_t halted, int64_t passing);
    void tombSteps(std::vector<Command>& commands);   // whoever is sent to open one goes to its door
    void loose(Place& p);                             // the door gives, and what is behind it comes
    void atPost(const Stack& s, Man& m);              // a man just put in the world, where Man::post says he is
    void ruinTreasure(Stack& s, Place& p);      // conquest_quests.cpp: what the stack's best hero finds
    bool ruinWorth(const std::vector<Army>& armies, const Place& p) const;  // a computer lord's judgement: strong enough for all that is left in it
    void prowl(const Stack& s, std::vector<Command>& commands);
    void hashWild(StateHasher& h) const;
    bool isWaterAt(int64_t xMm, int64_t yMm) const;
    uint32_t spawnWild(Stack::Wild how, int32_t x, int32_t y, const std::vector<std::pair<UnitType, int32_t>>& what, const std::string& name);
    void refresh(Army& a);  // its men put back in the world as they are now kept (healed, filled, risen a rank)
    std::vector<Place> places_;
    std::vector<Port> ports_;
    // conquest_territory.cpp
    void initTerritory();
    void territoryStep();
    void hashTerritory(StateHasher& h) const;
    std::vector<Hex> hexes_;
    std::vector<Outpost> outposts_;
    std::vector<int16_t> cellHex_;
    std::vector<int16_t> cellHeight_;
};

}  // namespace illyria::sim
