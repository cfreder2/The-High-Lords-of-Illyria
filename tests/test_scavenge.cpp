// The hyena-folk (engine/sim/src/world_scavenge.cpp): soldiers like any
// other until ordered to raid; raiding, what they take, whom they throw it at
// (and whom they leave alone), what a thrown head does, how they fall back,
// and the heavies' answer to them.
#include <algorithm>
#include <cstdio>
#include <vector>

#include "illyria/sim/scenario.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {

Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;
const Vec3 kNorth{Fixed::zero(), Fixed::one(), Fixed::zero()};

// A man who stands where he is put: no blows, no bow, no shield, no aggro.
UnitStats standing(UnitType type) {
    UnitStats s = unitStats(type);
    s.aggroRange = Fixed::zero();
    s.ranged.autoRange = Fixed::zero();
    s.shield.blockChance = Fixed::zero();
    return s;
}

// A body part lying on the ground at (x, y).
void lay(World& w, RemainKind kind, int64_t x, int64_t y, UnitType from = UnitType::LightInfantry) {
    w.launchPart(kind, 1, {m(x), m(y), Fixed::fromRatio(1, 10)}, {}, static_cast<uint8_t>(from));
    for (int i = 0; i < 3; ++i) w.step({});
}

bool lying(const World& w, RemainKind kind) {
    for (const Remain& r : w.remains())
        if (r.kind == kind) return true;
    return false;
}

const Projectile* thrownBy(const World& w, EntityId thrower) {
    for (const Projectile& p : w.projectiles())
        if (p.thrown && p.shooter == thrower) return &p;
    return nullptr;
}

// One order to each of them, and a tick.
void order(World& w, const std::vector<EntityId>& ids, Command::Type type, const Vec3& target = {}, const Vec3& face = {}) {
    std::vector<Command> cmds;
    for (EntityId id : ids) {
        Command c{w.findUnit(id)->owner, id, type, target};
        c.face = face;
        cmds.push_back(c);
    }
    w.step(cmds);
}

// A pack of hyena-folk for side 0, two abreast, from (x, y) down the y axis.
std::vector<EntityId> pack(World& w, int count, int64_t x, int64_t y, const Vec3& facing = kEast) {
    std::vector<EntityId> ids;
    for (int i = 0; i < count; ++i) ids.push_back(w.spawnUnit(0, {m(x + (i % 2) * 2), m(y - (i / 2) * 2), m(0)}, facing, unitStats(UnitType::Hyena)));
    return ids;
}

}  // namespace

TEST(hyena_picks_the_satchel_over_a_nearer_head) {
    World w(WorldConfig{});
    lay(w, RemainKind::Head, 5, 3);  // 5.8 m off
    // A satchel a grenadier laid 14 m the other way (it never goes off by itself).
    w.placeSatchel(1, {m(-14), m(0), m(0)}, unitStats(UnitType::DwarfGrenadier).satchels.charge);
    const EntityId hyena = w.spawnUnit(0, {m(0), m(0), m(0)}, kEast, unitStats(UnitType::Hyena));
    // Archers huddled together to throw it at (a lone hyena dares no more), out of their own aggro range.
    for (int i = 0; i < 3; ++i) w.spawnUnit(1, {m(-14), m(20 + i * 2), m(0)}, kWest, standing(UnitType::Archers));
    order(w, {hyena}, Command::Type::Raid);
    enum class First { None, Satchel, Head } first = First::None;
    bool headStillLying = false;
    int explosions = 0;
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) {
        w.step({});
        const Unit* h = w.findUnit(hyena);
        if (first == First::None && h->scav.satchel) {
            first = First::Satchel;
            headStillLying = lying(w, RemainKind::Head);
        }
        if (first == First::None && h->scav.held == RemainKind::Head) first = First::Head;
        for (const ImpactEvent& e : w.impacts()) explosions += e.kind == ImpactEvent::Kind::Explosion;
    }
    const Unit* h = w.findUnit(hyena);
    int hurt = 0;
    for (const Unit& u : w.units()) hurt += u.owner == 1 && u.hp < u.stats.maxHp;
    std::printf("  took the %s first; %d explosion(s); %d of the men hurt; the hyena at %d hp\n",
                first == First::Satchel ? "satchel" : first == First::Head ? "head" : "nothing", explosions, hurt, h->hp);
    CHECK(first == First::Satchel);
    CHECK(headStillLying);
    // Thrown at the men, it burst where it struck, among them, not in his hands.
    CHECK(explosions == 1);
    CHECK(hurt > 0);
    CHECK(h->alive());
}

TEST(hyena_takes_a_blade_from_the_dead_and_throws_it) {
    World w(WorldConfig{});
    // A swordsman falls (a head flung at a man with one hit point left).
    UnitStats frail = standing(UnitType::LightInfantry);
    frail.maxHp = 1;
    const EntityId dead = w.spawnUnit(1, {m(4), m(0), m(0)}, kWest, frail);
    w.launchPart(RemainKind::Head, 0, {m(-1), m(0), Fixed::fromRatio(6, 5)}, {m(14), m(0), Fixed::one()});
    for (int i = 0; i < 2 * kTicksPerSecond; ++i) w.step({});
    CHECK(!w.findUnit(dead)->alive() && !w.findUnit(dead)->gibbed);
    // The head lies nearer, but the blade is worth more.
    const EntityId hyena = w.spawnUnit(0, {m(0), m(-1), m(0)}, kEast, unitStats(UnitType::Hyena));
    UnitStats man = standing(UnitType::LightInfantry);
    man.melee.damage = 0;
    const EntityId target = w.spawnUnit(1, {m(4), m(12), m(0)}, kWest, man);
    order(w, {hyena}, Command::Type::Raid);
    bool tookBlade = false, threwBlade = false;
    for (int i = 0; i < 6 * kTicksPerSecond && !threwBlade; ++i) {
        w.step({});
        tookBlade = tookBlade || w.findUnit(hyena)->scav.held == RemainKind::Blade;
        const Projectile* p = thrownBy(w, hyena);
        threwBlade = p && p->remain == RemainKind::Blade && p->source == static_cast<uint8_t>(UnitType::LightInfantry);
    }
    CHECK(w.findUnit(dead)->looted);
    CHECK(tookBlade && threwBlade);
    for (int i = 0; i < 3 * kTicksPerSecond; ++i) w.step({});
    std::printf("  the man hit by the blade: %d of %d hp\n", w.findUnit(target)->hp, w.findUnit(target)->stats.maxHp);
}

TEST(hyena_squad_ordered_to_a_spot_holds_there) {
    // Not raiding, they are soldiers like any other: sent there facing north,
    // they stand there facing north, whatever lies about or stands near.
    World w(WorldConfig{});
    const std::vector<EntityId> ids = pack(w, 6, 0, 0);
    lay(w, RemainKind::Head, 22, 4);
    lay(w, RemainKind::Blade, 26, -4);
    w.placeSatchel(1, {m(18), m(-6), m(0)}, unitStats(UnitType::DwarfGrenadier).satchels.charge);
    const EntityId archer = w.spawnUnit(1, {m(40), m(0), m(0)}, kWest, standing(UnitType::Archers));
    const EntityId wizard = w.spawnUnit(1, {m(34), m(14), m(0)}, kWest, standing(UnitType::Wizards));
    std::vector<Command> cmds;
    std::vector<Vec3> spots;
    for (size_t i = 0; i < ids.size(); ++i) {
        const Vec3 spot{m(20 + static_cast<int64_t>(i % 2) * 2), m(static_cast<int64_t>(i / 2) * 2), m(0)};
        spots.push_back(spot);
        Command c{0, ids[i], Command::Type::Move, spot};
        c.face = kNorth;
        cmds.push_back(c);
    }
    w.step(cmds);
    int taken = 0, thrown = 0;
    double wander = 0, facing = 1;
    for (int i = 0; i < 25 * kTicksPerSecond; ++i) {
        w.step({});
        for (size_t k = 0; k < ids.size(); ++k) {
            const Unit& u = *w.findUnit(ids[k]);
            taken += u.scav.holding();
            thrown += thrownBy(w, u.id) != nullptr;
            if (i >= 8 * kTicksPerSecond) {
                wander = std::max(wander, (u.pos - spots[k]).flat().length().toDouble());
                facing = std::min(facing, u.facing.dot(kNorth).toDouble());
            }
        }
    }
    std::printf("  farthest from his place %.2f m, least facing north %.2f; took %d, threw %d\n", wander, facing, taken, thrown);
    CHECK(wander < 1.0);
    CHECK(facing > 0.99);
    CHECK(taken == 0 && thrown == 0);
    CHECK(w.findUnit(archer)->hp == w.findUnit(archer)->stats.maxHp && w.findUnit(wizard)->hp == w.findUnit(wizard)->stats.maxHp);
    for (EntityId id : ids) CHECK(!w.findUnit(id)->scav.raiding);
}

TEST(raiders_know_nothing_beyond_their_sight) {
    // Let loose with a wizard and a satchel 40 m off (beyond their 30 m sight):
    // they never go for them, and with nothing in sight the raid ends.
    World w(WorldConfig{});
    const std::vector<EntityId> ids = pack(w, 4, 0, 0);
    w.placeSatchel(1, {m(-40), m(0), m(0)}, unitStats(UnitType::DwarfGrenadier).satchels.charge);
    const EntityId wizard = w.spawnUnit(1, {m(42), m(0), m(0)}, kWest, standing(UnitType::Wizards));
    std::vector<Vec3> from;
    for (EntityId id : ids) from.push_back(w.findUnit(id)->pos);
    order(w, ids, Command::Type::Raid);
    double moved = 0;
    int raidingAt14 = 0, raidingAt17 = 0;
    for (int i = 0; i < 17 * kTicksPerSecond; ++i) {
        w.step({});
        for (size_t k = 0; k < ids.size(); ++k) {
            const Unit& u = *w.findUnit(ids[k]);
            moved = std::max(moved, (u.pos - from[k]).flat().length().toDouble());
            if (i == 14 * kTicksPerSecond) raidingAt14 += u.scav.raiding;
            if (i == 17 * kTicksPerSecond - 1) raidingAt17 += u.scav.raiding;
        }
    }
    std::printf("  moved at most %.2f m; raiding at 14 s %d, at 17 s %d\n", moved, raidingAt14, raidingAt17);
    CHECK(moved < 3.0);
    CHECK(raidingAt14 == 4 && raidingAt17 == 0);
    CHECK(w.findUnit(wizard)->hp == w.findUnit(wizard)->stats.maxHp);
    for (EntityId id : ids) CHECK(!w.findUnit(id)->scav.holding());
}

TEST(raid_scenario_is_deterministic) {
    const auto run = [](uint64_t seed, int* thrown, int* heads, int* kills) {
        const Replay r = scenarios::Raid::replay(seed);
        World w(r.config);
        scenarios::Raid::setup(w);
        runReplay(w, r, scenarios::Raid::kTicks, [&](const World& world) {
            for (const Projectile& p : world.projectiles()) {
                if (!p.thrown || p.ageTicks != 1) continue;
                if (thrown) ++*thrown;
                if (heads && p.remain == RemainKind::Head) ++*heads;
            }
        });
        if (kills)
            for (const Unit& u : w.units()) *kills += u.stats.type == static_cast<uint8_t>(UnitType::Hyena) ? u.kills : 0;
        return w.checksum();
    };
    int thrown = 0, heads = 0, kills = 0;
    const uint64_t a = run(1234, &thrown, &heads, &kills);
    std::printf("  raid: %d things thrown (%d heads), %d killed by hyena-folk\n", thrown, heads, kills);
    CHECK(a == run(1234, nullptr, nullptr, nullptr));
    // (A raid in six or seven is cut down before it throws anything, and which those are is the dice's: asked of three.)
    for (const uint64_t seed : {1235, 1236}) run(seed, &thrown, nullptr, nullptr);
    CHECK(thrown > 0);
    // (2026-12-31: advancing men fight from 8 m, bowmen shoot on the way, chasing fades from the squad's heart: world_band.cpp.)
    // (was 0xa2384957c749ebcf before men held in every mode, a flank shock counted in full and a marching man passed a foe over his head, 2026-12-31: docs/BALANCE.md, "Men hold")
    // (was 0x6d1d0f0584a224af before pikes could miss, or find the horse, and spent a blow on each rider, men turned each at his own pace and a charge threw men less far, 2027-01-01)
    // (was 0x7bdd561d87225458 before two bodies sent to one place stood still, and men back from a fight went all the way home, 2027-01-02)
    constexpr uint64_t kGolden = 0xa4d335f1eed29910;  // (was 0x72e0982a889c2efc before squads marched as one body, the crescent and the circle, and the computer learning the new orders, 2026-12-31: docs/ORDERS_PLAN.md, steps 2 and 3; docs/BALANCE.md, "The computer's new orders") (was 0x386c4e71990b74c4 before a blast dug the land, threw down trees and tore up the dead near it, and what it flung wounded: docs/GAME_DESIGN.md, "Explosions, as in Myth") (was 0xdf89c889b7181437 before men on foot ran, each with his own pace and wind, and arrows hurt a running man more: docs/GAME_DESIGN.md, "Running and Wind") (was 0x993232be62af32e1 before men closed up to go through a gap, held a breach they were not ordered through and planned their way anew when they got nowhere (Unit::stallAt is hashed), and an arrow a shield catches stayed in it: docs/GAME_DESIGN.md, "A crowd at a gap") (was 0x54513bb77ef4054c before a limb came off any size of body, from 8 overkill for a slash and 5 for a cleave, by dice of the dead man's own (world_death.cpp; docs/DEATH_AUDIT.md, "In 3D")) (was 0x2fcfd272a8b3b9b7 before bowmen held a shot that would strike a friend, 95 times in 100, and took a clear mark instead (world_friends.cpp; docs/BALANCE.md, "Bowmen hold for friends"), and the Raid's baggage was set 24 m farther back, out of the archers' reach, where they now shot the pack down on its way in) (was 0x7a4ee19e70b6b74e before the field plan's second pass: the computer reads a charge, the ground worth a walk, its engines beyond the bows; a lord with no order keeps up with his foot; idle engines come up behind their line; the field computer lets a beaten host go; a posted man turns back to his front (Unit::postFacing hashed); Unit::struckBy and the calls) (was 0xd96ca976ef80a57a before fire was bought: light cavalry and archers are raised plain, with no bottle and no fire arrows, and a squad is given fire for gold (the Raid's archers have no fire arrows: docs/BALANCE.md, "Fire is bought"); was 0xa5e662e98d9b6b82 before the slopes pass (docs/BALANCE.md, "Slopes"): a slope is nothing to a rider or a flier (pace, blows up and down it and on him, a charge up it), a flier's height in the air is not high ground for a missile, and a climb costs a man on foot a quarter less of his pace (nav.h kClimbCost 15/8, was 5/2); was 0x0f440c47716b57d9 before the tactics lab (the men's turn in a tick by the toss of a coin, the time between blows swaying, closed ranks covering each other man to man, the wedge through one rank, a flank attack a second body off the line's end or behind it, friends in sight counted in the census, a waiting man answering the man who strikes him, a man who falls striking his parting blow: docs/BALANCE.md, "The tactics lab"); was 0xae9e7d59ccd16614 before the merge with the field plan: the computer reads the field, posted men help the next squad, broken men run for their lord, Unit::struckBy is hashed) (was 0x081460c07a6e267e before the merge with fire that spreads: world_fire.cpp, a bottle's pool grows from 1.5 m to 4.5 to 6 m, men get out of it and go back, a fireball lights the ground under it) (was 0xd1ff56e090f4dd1b before the merge with endings-works: a blast's and a stone's kills counted to the hand that threw or laid it (Unit::kills is hashed; no rank is earned by them: docs/BALANCE.md, "Every battle ends; outworks that cost"); was 0x1fefa1d29038ee6a before the ground pass (docs/BALANCE.md, "Ground and the triangle"): riders run onto braced pikes within a pike's length and stay among bowmen they have charged; locked shields catch arrows; a man walking straight at a bow is as easy a mark as one standing; bowmen fall back before foot no quicker than themselves, at three quarters pace, and not among trees; woods stop six arrows in ten; horse among trees strike weaker and are struck harder; a rider on bad ground is a man in the census; nobody steps off firm ground into mud to meet a foe, and the Raid's hyena-folk coming in spread out (six in a pack were one fireball's mark); was 0x705157558dc9034a before the siege defence merged with the orders pass (outworks at a fair share of the castles, light horse with a Molotov, bowmen with fire arrows, precious by kind, a fall that hurts, flying timber: docs/GAME_DESIGN.md §4.2.2.1); was 0xd7111037035740eb before the orders pass: men keep room, depth, the flank of a busy squad, braced foot, arrows led, aimed at the body and lofted over their own, the census by weight, the men stepping in turn and the Raid's hyena-folk going wide of the bowmen; was 0x591f94ca645b7631 before explosives became rare and counted (one dwarf, one wizard, stores of missiles and their thrift, satchels of 5 m and 150, water, the dwarf and the wizard kept out of the melee: world_satchels.cpp); was 0x4aeed14a9b200dab before position, support and the Rally: world_tactics.cpp; was 0xfcb20a3e241a1bf3 before two-door castles, the battle AI and the balance pass were merged; earlier was 0xe3e62aedfc458a83 before the melee cap and wrap, the idle garrison's stations and the blast throwers' aim were merged; was 0xd332945f49867e4f before a foe was struck by no more than his share of men at once (meleeCap), the rest wrapping him by free places on his ring (ringSlot))
    if (a != kGolden) std::printf("  Raid checksum: 0x%016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == kGolden);
}
