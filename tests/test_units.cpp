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
        if (unitStats(static_cast<UnitType>(t)).melee.spear) h.addU64(0x59EA);  // (which life it takes of a rider and his mount; no battle hashes it)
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
    // (were 0xc32952fbad975086 and 0xd4404e01f4701d05 before men on foot ran, each with his own pace and wind, and arrows hurt a running man more: docs/GAME_DESIGN.md, "Running and Wind")
    // (were 0x4404f9f24f5296f2 and 0x641e744730d35530 before a rider and his mount had each a life of his own: docs/GAME_DESIGN.md, "Rider and Mount")
    // (were 0xdc4b9c0e7f5df034 and 0xc3c6b5a91686aa8d before the wights, the bears and the ghosts of the wild: the sheet of the others is as it was)
    // (were 0x90a7425c12c684e2 and 0x8b0c7b25ce2257ef before giants, minotaurs, dragons, devils, demons and archons knew no fear (moraleShockPct 0))
    // (were 0x2f70877a320f0a26 and 0x5c17df111cbd7643 before a hero's 260 hit points became 360: docs/BALANCE.md, "A hero's health")
    // (were 0x88346354b6352dde and 0xfaeb9bc5249dae6b before a hero was made stronger, 2026-12-31: docs/UNITS.md)
    // (were 0xe40e99976843eeb1 and 0x5ff21f253f72802c before a pike's bonus against riders was raised from 150% to 300%, 2027-01-01: docs/BALANCE.md)
    constexpr uint64_t kPlainSheet = 0x1d06153d87e06351, kSheet = 0xed7a857b96d6e04c;
    if (plain != kPlainSheet || h.value() != kSheet)
        std::printf("  unit sheet checksum: plain 0x%016llx, with the fire option's two 0x%016llx\n", static_cast<unsigned long long>(plain), static_cast<unsigned long long>(h.value()));
    CHECK(plain == kPlainSheet);
    CHECK(h.value() == kSheet);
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
    // (2026-12-31: advancing men fight from 8 m, bowmen shoot on the way, chasing fades from the squad's heart: world_band.cpp.)
    // (was 0xd3c2f0238e18c553 before men held in every mode, a flank shock counted in full and a marching man passed a foe over his head, 2026-12-31: docs/BALANCE.md, "Men hold")
    // (was 0xecf9f7769ff6b81c before pikes could miss, or find the horse, and spent a blow on each rider, men turned each at his own pace and a charge threw men less far, 2027-01-01)
    // (was 0x39df3f135f2a1066 before two bodies sent to one place stood still, and men back from a fight went all the way home, 2027-01-02)
    constexpr uint64_t kGolden = 0xf3d700a05979dd56;  // (was 0x8dfc32153b910359 before a heap of spilled satchels went up as one, blasts and boulders dented the ground more, and giants hurled boulders, 2027-01-01: docs/GAME_DESIGN.md, §4.1.5) (was 0x064dbc59982286f3 before squads marched as one body, the crescent and the circle, and the computer learning the new orders, 2026-12-31: docs/ORDERS_PLAN.md, steps 2 and 3; docs/BALANCE.md, "The computer's new orders") (was 0x9a2014f513e995b6 before a hero had 360 of health and not 260: that alone, checked by putting it back) (was 0xe139011dd2939f12 before an arrow that missed came down to the ground beyond and did not hang where it passed (World::groundArrow): that alone, checked by switching it off) (was 0x990172c88e5c67f6 before giants, minotaurs, dragons, devils, demons and archons knew no fear (moraleShockPct 0)) (was 0x76c6cab09fef2b82 before a blast dug the land, threw down trees and tore up the dead near it, and what it flung wounded: docs/GAME_DESIGN.md, "Explosions, as in Myth") (was 0x9d392f135e8b38f5 before a bowman with a foe on him fought with his knife) (was 0x81d70241454c54f6 before a rider and his mount had each a life of his own) (was 0xeedf76e741397718 before men on foot ran, each with his own pace and wind, and arrows hurt a running man more: docs/GAME_DESIGN.md, "Running and Wind") (was 0x913b5e24abdd4033 before a man thrown by a blow lay winded, got up and went back to the fight; was 0x25867ab4cbd7e0e3 before men closed up to go through a gap, held a breach they were not ordered through and planned their way anew when they got nowhere (Unit::stallAt is hashed), and an arrow a shield catches stayed in it: docs/GAME_DESIGN.md, "A crowd at a gap") (was 0x0f78973c64d7120a before a limb came off any size of body, from 8 overkill for a slash and 5 for a cleave, by dice of the dead man's own (world_death.cpp; docs/DEATH_AUDIT.md, "In 3D")) (was 0x8f103f127a94c9d0 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends")) (was 0x983440bb2d48bfe4 before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0x5061c5ac756f7a98 before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the Melee's light horse have no bottle and its archers no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0x5177b06d7ee27038 before a catapult threw 90 m and the escort's shield-bearers closed up before an engine at work (docs/BALANCE.md, "The engines' reach": merge-master 36dc408 runs it to 0x5061c5ac756f7a98 and had not pinned it); was 0x715e01e4966b67d2 before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0x6fdfd184f7b528ba before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xcc88991d551df30f before the merge with the field plan: the computer reads the field, posted men help the next squad, broken men run for their lord, Unit::struckBy is hashed) (was 0x8ea14122eeb1974f before the merge with fire that spreads: world_fire.cpp, a bottle's pool grows from 1.5 m to 4.5 to 6 m, men get out of it and go back, a fireball lights the ground under it) (was 0x9a03270acbb01622 before the merge with endings-works: a blast's and a stone's kills counted to the hand that threw or laid it (Unit::kills is hashed; no rank is earned by them: docs/BALANCE.md, "Every battle ends; outworks that cost"); was 0xcb1db26a6bb69899 before the share of arrows a fast mark is spared went by how far the arrow had come (none from 8 m or nearer, whole from 24 m: World::arrowSpared, arrowRange); was 0xc995e3f9e232673b before the ground pass (docs/BALANCE.md, "Ground and the triangle"): riders run onto braced pikes within a pike's length and stay among bowmen they have charged; locked shields catch arrows; a man walking straight at a bow is as easy a mark as one standing; bowmen fall back before foot no quicker than themselves, at three quarters pace, and not among trees; woods stop six arrows in ten; horse among trees strike weaker and are struck harder; a rider on bad ground is a man in the census; nobody steps off firm ground into mud to meet a foe; was 0x745094f3fcf60d68 before riders with a blade stopped being missile troops for their one bottle of oil (units.h missileTroop, World::bladeFirst: the Melee's light horse charge, keep the initiative and answer calls as horse again); was 0x54fff461fc49f503 before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0x5dc7832cd5e0f653 before the orders pass: men keep room, depth, the flank of a busy squad, braced foot, arrows led, aimed at the body and lofted over their own, the census by weight, the men stepping in turn; was 0xb7330efee69d1922 before a train carried 8 stones, squads guarded the dwarves (Command::Guard), dwarves and wizards answered no calls, and a Molotov became burning ground with no blast (world_fire.cpp); was 0xdd7a495e8e11ed5d before explosives became rare and counted (one dwarf, one wizard, stores of missiles and their thrift, satchels of 5 m and 150, water, the dwarf and the wizard kept out of the melee: world_satchels.cpp); was 0xfb26f768748f406b before battle endings, the tactics pass (position, support stance, rally) and the Conquest seat and council rules were merged; earlier was 0x9c82ed28d9b16a62 before two-door castles, the battle AI and the balance pass were merged; earlier was 0xd68130cd068b5e0a before the melee cap and wrap, the idle garrison's stations and the blast throwers' aim were merged; was 0x79395485b8e4f1a2 before a foe was struck by no more than his share of men at once (meleeCap), the rest wrapping him by free places on his ring (ringSlot) or taking another foe; was 0x2b832f5e35b1bb99 before broken men who stand (cornered, or none near to run from) no longer being passed over by their foes)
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
