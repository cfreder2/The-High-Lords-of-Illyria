#include <string>
#include <utility>
#include <vector>
#include "illyria/sim/hash.h"
#include "illyria/sim/scenario.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;

int count(const World& w, ImpactEvent::Kind kind) {
    int n = 0;
    for (const ImpactEvent& e : w.impacts()) n += e.kind == kind;
    return n;
}
}  // namespace

TEST(every_unit_type_has_sane_stats) {
    for (int t = 0; t < kUnitTypeCount; ++t) {
        const UnitStats s = unitStats(static_cast<UnitType>(t));
        CHECK(s.type == t);
        CHECK(s.maxHp > 0);
        CHECK(s.radius > Fixed::zero() && s.height > Fixed::zero() && s.moveSpeed > Fixed::zero());
        CHECK(s.melee.damage > 0 || s.healing.amount > 0 || s.ranged.muzzleSpeed > Fixed::zero());
        CHECK(std::string(unitTypeName(static_cast<UnitType>(t))) != "?");
        if (s.ranged.muzzleSpeed > Fixed::zero()) {
            CHECK(s.ranged.autoRange <= s.ranged.maxRange);
            CHECK(s.ranged.reloadTicks >= 3 * kTicksPerSecond);
            // The weapon can physically reach its maximum range on flat ground.
            const Fixed v = s.ranged.muzzleSpeed;
            CHECK(v * v / Fixed::fromRatio(981, 100) >= s.ranged.maxRange);
        }
        if (s.flyAltitude > Fixed::zero()) {
            CHECK(s.flySpeed > s.moveSpeed);
            CHECK(s.takeoffRun > Fixed::zero() && s.staminaTicks > 0 && s.minFlight > Fixed::zero());
            // Low enough for giants to swat at.
            CHECK(s.flyAltitude <= unitStats(UnitType::Giants).height + unitStats(UnitType::Giants).melee.reach + m(3));
        }
    }
}

TEST(unit_sheet_is_locked) {
    // Any change to unit stats must update docs/UNITS.md and this constant together.
    StateHasher h;
    for (int t = 0; t < kUnitTypeCount; ++t) {
        World w(WorldConfig{});
        w.spawnUnit(0, {}, kEast, unitStats(static_cast<UnitType>(t)));
        h.addU64(w.checksum());
    }
    // (The plain sheet. Then the two squads that may be bought fire, with it: a rider's bottle, an archer's five fire arrows.)
    const uint64_t plain = h.value();
    for (const UnitType t : {UnitType::LightCavalry, UnitType::Archers}) {
        World w(WorldConfig{});
        w.spawnUnit(0, {}, kEast, unitStats(t, true));
        h.addU64(w.checksum());
    }
    // (was 0xd0bd2f594c9f87da before a dwarf was one of a pair, 70 hp with 3 Molotovs and 3 satchels, a catapult carried 4 stones,
    // and a Molotov became 8 s of burning ground 3 m wide, 10 hp a second, with no blast: world_fire.cpp)
    // (was 0xc0ea5f002036ab67 before explosives became rare and counted: one dwarf of 110 hp at 1.6 m/s with 6 Molotovs and 5 satchels
    // of 5 m and 150, one wizard of 40 hp with 4 fireballs of 4.5 m and 90, a dragon's 6 breaths, a catapult's 16 stones, docs/BALANCE.md)
    // (was 0x09757a5b21562fbb before light horse carried one Molotov and bowmen three fire arrows: docs/GAME_DESIGN.md, "Outworks and timber")
    // (was 0x3617e34802a760f4 before a catapult's throw was shortened to 90 m (150 before: a battery in reach of a door stands
    // under the bows of its towers and walks; the tower engine's 110 m, 160 before; the escort's shield-bearers closing up before
    // an engine at work: docs/BALANCE.md, "The engines' reach"))
    // (was 0x0eb3e42e5573f76d before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire
    // arrows, and a squad given fire has one bottle a rider, five fire arrows an archer (docs/BALANCE.md, "Fire is bought").
    // The plain sheet alone is the sheet as it was before the outworks pass gave every rider and bowman fire, with the
    // engines' reach.)
    constexpr uint64_t kPlainSheet = 0xc32952fbad975086, kSheet = 0xd4404e01f4701d05;
    if (plain != kPlainSheet || h.value() != kSheet)
        std::printf("  unit sheet checksum: plain 0x%016llx, with the fire option's two 0x%016llx\n", static_cast<unsigned long long>(plain), static_cast<unsigned long long>(h.value()));
    CHECK(plain == kPlainSheet);
    CHECK(h.value() == kSheet);
}

TEST(shields_block_from_the_front_but_not_the_flank) {
    // A warrior facing east is shot at from the east, another (facing east) from the west.
    const auto blockedFrom = [](bool front) {
        World w(WorldConfig{});
        w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Warrior));
        for (int i = 0; i < 8; ++i) {
            w.spawnUnit(1, {m(front ? 30 : -30), m(i - 4), m(0)}, front ? kWest : kEast, unitStats(UnitType::Archers));
        }
        int blocked = 0, hits = 0;
        for (int i = 0; i < 20 * kTicksPerSecond; ++i) {
            w.step({});
            blocked += count(w, ImpactEvent::Kind::Blocked);
            hits += count(w, ImpactEvent::Kind::Hit);
        }
        return std::pair{blocked, hits};
    };
    const auto [frontBlocked, frontHits] = blockedFrom(true);
    const auto [rearBlocked, rearHits] = blockedFrom(false);
    CHECK(frontBlocked > 0);
    CHECK(rearBlocked == 0);
    CHECK(rearHits > 0);
}

TEST(healers_mend_wounded_friends_with_limited_charges) {
    World w(WorldConfig{});
    const EntityId patient = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Warrior));
    // Behind the patient, so the archers shoot the warrior rather than the healer.
    const EntityId healer = w.spawnUnit(0, {m(10), m(0), m(0)}, kWest, unitStats(UnitType::Journeyman));
    // Archers wound the warrior from out of his aggro range.
    // (Two bowmen: six before the tactics lab moved the dice, whose first volley into his back now all lands and kills him
    // before the healer has a wound to mend.)
    for (int i = 0; i < 2; ++i) w.spawnUnit(1, {m(-40), m(i * 2 - 1), m(0)}, kEast, unitStats(UnitType::Archers));
    int heals = 0;
    for (int i = 0; i < 40 * kTicksPerSecond; ++i) {
        w.step({});
        heals += count(w, ImpactEvent::Kind::Heal);
    }
    CHECK(heals > 0);
    CHECK(heals <= unitStats(UnitType::Journeyman).healing.charges);
    CHECK(w.findUnit(healer)->healCharges == unitStats(UnitType::Journeyman).healing.charges - heals);
    (void)patient;
}

TEST(fliers_walk_short_hops_and_need_a_runway_for_long_flights) {
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Griffins));
    CHECK(w.findUnit(g)->pos.z == Fixed::zero());
    // A short move is walked.
    Command hop{0, g, Command::Type::Move, {m(20), m(0), m(0)}};
    w.step(std::span(&hop, 1));
    for (int i = 0; i < 15 * kTicksPerSecond; ++i) {
        w.step({});
        CHECK(w.findUnit(g)->flight == Unit::Flight::Grounded);
    }
    // A long move: a ground run, then flight at cruise height, then a landing.
    Command trip{0, g, Command::Type::Move, {m(260), m(0), m(0)}};
    w.step(std::span(&trip, 1));
    Fixed runwayAtLift = -Fixed::one(), maxAlt;
    bool landed = false;
    for (int i = 0; i < 60 * kTicksPerSecond; ++i) {
        w.step({});
        const Unit* u = w.findUnit(g);
        if (u->flight == Unit::Flight::Flying && runwayAtLift < Fixed::zero()) runwayAtLift = u->runway;
        maxAlt = max(maxAlt, u->pos.z);
        if (runwayAtLift >= Fixed::zero() && u->flight == Unit::Flight::Grounded) landed = true;
    }
    CHECK(runwayAtLift >= unitStats(UnitType::Griffins).takeoffRun);
    CHECK_NEAR(maxAlt.toDouble(), unitStats(UnitType::Griffins).flyAltitude.toDouble(), 0.1);
    CHECK(landed);
    CHECK(!w.findUnit(g)->hasMoveTarget);
    CHECK_NEAR(w.findUnit(g)->pos.x.toDouble(), 260.0, 1.0);
}

TEST(tired_fliers_come_down_early_and_walk_on) {
    World w(WorldConfig{});
    const UnitStats stats = unitStats(UnitType::Griffins);
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, stats);
    // Farther than a full rest can fly.
    const Fixed range = stats.flySpeed * stats.staminaTicks / kTicksPerSecond;
    const Command trip{0, g, Command::Type::Move, {range + m(150), m(0), m(0)}};
    w.step(std::span(&trip, 1));
    bool landedShort = false;
    for (int i = 0; i < 90 * kTicksPerSecond; ++i) {
        w.step({});
        const Unit* u = w.findUnit(g);
        if (u->flight == Unit::Flight::Grounded && u->runway > Fixed::zero() && u->hasMoveTarget) landedShort = true;
    }
    CHECK(landedShort);
}

TEST(fliers_never_attack_from_the_air) {
    World w(WorldConfig{});
    const EntityId g = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Griffins));
    // Enemies under the flight path, out of the griffin's reach once airborne.
    for (int i = 0; i < 5; ++i) w.spawnUnit(1, {m(80 + i * 20), m(1), m(0)}, kWest, unitStats(UnitType::LightInfantry));
    const Command trip{0, g, Command::Type::Move, {m(300), m(0), m(0)}};
    w.step(std::span(&trip, 1));
    int hitsWhileFlying = 0;
    for (int i = 0; i < 25 * kTicksPerSecond; ++i) {
        w.step({});
        if (w.findUnit(g)->flight != Unit::Flight::Flying) continue;
        for (const ImpactEvent& e : w.impacts()) hitsWhileFlying += e.kind == ImpactEvent::Kind::Hit && e.hitUnit != g;
    }
    CHECK(hitsWhileFlying == 0);
}

TEST(missile_troops_close_to_range_before_shooting) {
    World w(WorldConfig{});
    const EntityId a = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Archers));
    const Fixed maxRange = unitStats(UnitType::Archers).ranged.maxRange;
    const Command shoot{0, a, Command::Type::AttackGround, {maxRange + m(40), m(0), m(0)}};
    w.step(std::span(&shoot, 1));
    int firstShotTick = -1;
    for (int i = 0; i < 40 * kTicksPerSecond && firstShotTick < 0; ++i) {
        w.step({});
        if (!w.projectiles().empty()) firstShotTick = i;
    }
    CHECK(firstShotTick > 0);
    CHECK(w.findUnit(a)->pos.x >= m(39));  // walked forward first
}

TEST(giants_knock_soldiers_flying) {
    World w(WorldConfig{});
    w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Giants));
    const EntityId f = w.spawnUnit(1, {m(6), m(0), m(0)}, kWest, unitStats(UnitType::LightInfantry));
    bool thrown = false;
    for (int i = 0; i < 10 * kTicksPerSecond; ++i) {
        w.step({});
        const Unit* u = w.findUnit(f);
        thrown = thrown || (u->airborne && u->pos.z > Fixed::one());
    }
    CHECK(thrown);
}

TEST(a_molotov_sets_off_a_laid_satchel_which_gibs_and_throws_remains) {
    WorldConfig cfg;
    World w(cfg);
    // Archers first litter the ground with arrows around the target spot.
    for (int i = 0; i < 6; ++i) w.spawnUnit(0, {m(-40), m(i - 3), m(0)}, kEast, unitStats(UnitType::Archers));
    const EntityId dwarf = w.spawnUnit(0, {m(-15), m(0), m(0)}, kEast, unitStats(UnitType::DwarfGrenadier));
    std::vector<Command> volley;
    for (EntityId id = 1; id <= 6; ++id) volley.push_back({0, id, Command::Type::AttackGround, {m(5), m(0), m(0)}});
    w.step(volley);
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) w.step({});
    const std::vector<Command> hold = [] {
        std::vector<Command> c;
        for (EntityId id = 1; id <= 6; ++id) c.push_back({0, id, Command::Type::Stop, {}});
        return c;
    }();
    w.step(hold);
    int stuck = 0;
    for (const Remain& r : w.remains()) stuck += r.kind == RemainKind::Arrow;
    CHECK(stuck > 5);

    // The dwarf lays a satchel there: it lies still, and never goes off by itself.
    const Command lay{0, dwarf, Command::Type::LaySatchel, {m(5), m(0), m(0)}};
    w.step(std::span(&lay, 1));
    int explosions = 0;
    for (int i = 0; i < 15 * kTicksPerSecond; ++i) {
        w.step({});
        explosions += count(w, ImpactEvent::Kind::Explosion);
    }
    int laid = 0;
    for (const Projectile& p : w.projectiles()) laid += p.kind == ProjectileKind::Bomb && p.resting && p.fuse == 0;
    CHECK(laid == 1 && explosions == 0);
    CHECK(w.findUnit(dwarf)->satchels == unitStats(UnitType::DwarfGrenadier).satchels.count - 1);

    // Enemies walk into the arrow field; the dwarf's Molotov sets it off among them.
    for (int i = 0; i < 4; ++i) w.spawnUnit(1, {m(5), m(i * 2 - 3), m(0)}, kWest, unitStats(UnitType::LightInfantry));
    const Command fire{0, dwarf, Command::Type::AttackGround, {m(5), m(0), m(0)}};
    w.step(std::span(&fire, 1));
    int bursts = 0, relaunched = 0, kills = 0, blastKills = 0, burstTick = -1, blastTick = -1;
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
        w.step({});
        if (count(w, ImpactEvent::Kind::Burst) > 0 && burstTick < 0) burstTick = i;
        if (count(w, ImpactEvent::Kind::Explosion) > 0 && blastTick < 0) blastTick = i;
        bursts += count(w, ImpactEvent::Kind::Burst);
        explosions += count(w, ImpactEvent::Kind::Explosion);
        for (const ImpactEvent& e : w.impacts()) kills += e.killed;
        for (const DeathEvent& d : w.deathEvents()) blastKills += d.cause == DamageType::Explosive;
        for (const Projectile& p : w.projectiles())
            relaunched += p.kind == ProjectileKind::Debris && p.remain == RemainKind::Arrow && p.ageTicks == 1;
        if (explosions > 0 && i > 3 * kTicksPerSecond) break;
    }
    CHECK(bursts > 0 && explosions > 0);
    CHECK(burstTick >= 0 && blastTick > burstTick);  // the fire first, then the satchel
    CHECK(relaunched > 0);
    int parts = 0;
    for (int i = 0; i < 10 * kTicksPerSecond; ++i) w.step({});
    for (const Remain& r : w.remains()) parts += r.kind == RemainKind::Head || r.kind == RemainKind::Arm || r.kind == RemainKind::Leg;
    CHECK(blastKills == 0 || parts > 0);  // (the fire burns its dead whole)
    std::printf("  stuck %d, relaunched %d, kills %d (%d by the blast), body parts %d; the satchel %.1f s after the bottle\n", stuck, relaunched, kills, blastKills, parts,
                (blastTick - burstTick) / static_cast<double>(kTicksPerSecond));
}

TEST(melee_scenario_is_deterministic) {
    const auto run = [](uint64_t seed) {
        const Replay r = scenarios::Melee::replay(seed);
        World w(r.config);
        scenarios::Melee::setup(w);
        runReplay(w, r, scenarios::Melee::kTicks);
        return w.checksum();
    };
    const uint64_t a = run(1234);
    CHECK(a == run(1234));
    constexpr uint64_t kGolden = 0x0f78973c64d7120a;  // (was 0x8f103f127a94c9d0 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends")) (was 0x983440bb2d48bfe4 before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0x5061c5ac756f7a98 before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the Melee's light horse have no bottle and its archers no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0x5177b06d7ee27038 before a catapult threw 90 m and the escort's shield-bearers closed up before an engine at work (docs/BALANCE.md, "The engines' reach": merge-master 36dc408 runs it to 0x5061c5ac756f7a98 and had not pinned it); was 0x715e01e4966b67d2 before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0x6fdfd184f7b528ba before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xcc88991d551df30f before the merge with the field plan: the computer reads the field, posted men help the next squad, broken men run for their lord, Unit::struckBy is hashed) (was 0x8ea14122eeb1974f before the merge with fire that spreads: world_fire.cpp, a bottle's pool grows from 1.5 m to 4.5 to 6 m, men get out of it and go back, a fireball lights the ground under it) (was 0x9a03270acbb01622 before the merge with endings-works: a blast's and a stone's kills counted to the hand that threw or laid it (Unit::kills is hashed; no rank is earned by them: docs/BALANCE.md, "Every battle ends; outworks that cost"); was 0xcb1db26a6bb69899 before the share of arrows a fast mark is spared went by how far the arrow had come (none from 8 m or nearer, whole from 24 m: World::arrowSpared, arrowRange); was 0xc995e3f9e232673b before the ground pass (docs/BALANCE.md, "Ground and the triangle"): riders run onto braced pikes within a pike's length and stay among bowmen they have charged; locked shields catch arrows; a man walking straight at a bow is as easy a mark as one standing; bowmen fall back before foot no quicker than themselves, at three quarters pace, and not among trees; woods stop six arrows in ten; horse among trees strike weaker and are struck harder; a rider on bad ground is a man in the census; nobody steps off firm ground into mud to meet a foe; was 0x745094f3fcf60d68 before riders with a blade stopped being missile troops for their one bottle of oil (units.h missileTroop, World::bladeFirst: the Melee's light horse charge, keep the initiative and answer calls as horse again); was 0x54fff461fc49f503 before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0x5dc7832cd5e0f653 before the orders pass: men keep room, depth, the flank of a busy squad, braced foot, arrows led, aimed at the body and lofted over their own, the census by weight, the men stepping in turn; was 0xb7330efee69d1922 before a train carried 8 stones, squads guarded the dwarves (Command::Guard), dwarves and wizards answered no calls, and a Molotov became burning ground with no blast (world_fire.cpp); was 0xdd7a495e8e11ed5d before explosives became rare and counted (one dwarf, one wizard, stores of missiles and their thrift, satchels of 5 m and 150, water, the dwarf and the wizard kept out of the melee: world_satchels.cpp); was 0xfb26f768748f406b before battle endings, the tactics pass (position, support stance, rally) and the Conquest seat and council rules were merged; earlier was 0x9c82ed28d9b16a62 before two-door castles, the battle AI and the balance pass were merged; earlier was 0xd68130cd068b5e0a before the melee cap and wrap, the idle garrison's stations and the blast throwers' aim were merged; was 0x79395485b8e4f1a2 before a foe was struck by no more than his share of men at once (meleeCap), the rest wrapping him by free places on his ring (ringSlot) or taking another foe; was 0x2b832f5e35b1bb99 before broken men who stand (cornered, or none near to run from) no longer being passed over by their foes)
    if (a != kGolden) std::printf("  Melee checksum: 0x%016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == kGolden);
}

TEST(soldiers_earn_ranks_and_heroes_gain_levels) {
    // A hero and a veteran-to-be cut through a stream of skeletons, in eight worlds (the seed is the dice's).
    //
    // (It was one world, and asked that the two cut down 20 of the 30 between them. That was set when a rider rode down
    // every man he met (37710ce). Now he charges home and wheels away to come again (world_combat.cpp), the men he breaks
    // run and rally, and an unordered rider only answers what comes within his reach (fb2309a, "an unordered army only
    // reacts"): of his fifteen he cuts down between 2 and 11 by the world, the rest left standing off, wounded, out of his
    // reach. Whether the one world made 20 was the dice's: 18 at the live build (6250d6a), 21 since d1fd65b, which gave the
    // men's turn in a tick to the toss of a coin, with no change to ranks. The hero's half is his to the man in every
    // world, and that is asked of each; the rider's is asked over the eight.)
    int total = 0, riders = 0;
    constexpr int kWorlds = 8;
    for (uint64_t seed = 0; seed < kWorlds; ++seed) {
        WorldConfig cfg;
        cfg.seed = seed;
        World w(cfg);
        const EntityId hero = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Hero));
        const EntityId knight = w.spawnUnit(0, {m(0), m(40), m(0)}, kEast, unitStats(UnitType::HeavyCavalry));
        const int32_t heroHp = w.findUnit(hero)->stats.maxHp;
        for (int wave = 0; wave < 30; ++wave) {
            // Far enough apart that the charging knight leaves the hero his share.
            w.spawnUnit(1, {m(3), m(wave % 2 ? 40 : 0), m(0)}, -kEast, unitStats(UnitType::LightInfantry));
            for (int t = 0; t < 8 * kTicksPerSecond; ++t) w.step({});
        }
        const Unit* h = w.findUnit(hero);
        const Unit* k = w.findUnit(knight);
        std::printf("  world %llu: hero %d kills, level %d; cavalry %d kills, rank %d\n", static_cast<unsigned long long>(seed), h->kills, h->rank + 1, k->kills, k->rank);
        CHECK(h->kills >= 14 && h->rank >= 1);  // (his fifteen, all but one at the most: 15 or 16 in each world)
        CHECK(h->stats.maxHp > heroHp);
        CHECK(k->kills < 2 || k->rank >= 1);
        total += h->kills + k->kills;
        riders += k->kills;
    }
    std::printf("  %d of %d cut down in all, %d of them by the rider\n", total, 30 * kWorlds, riders);
    CHECK(riders >= 2 * kWorlds);           // a rank's worth a world on the average (41 of 120 here)
    CHECK(total * 2 >= 30 * kWorlds);       // half the stream at least (162 of 240 here; two thirds, 160, was the one world's bound: too near to hold)
}
