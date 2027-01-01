// The computer's battle AI (Battle::aiFight, pickFoe, runEnemyAi), measured on
// small deterministic fields: what the Normal computer does that the Easy one
// does not. Squads are raised on an empty field (the player's side idle).
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <string>

#include "illyria/game/battle.h"
#include "illyria/game/mode.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;
using sim::UnitType;

namespace {

std::shared_ptr<const sim::Continent> continent() {
    static const auto c = std::make_shared<const sim::Continent>(Battle::kRegionSeed);
    return c;
}

std::unique_ptr<Battle> field(Battle::AiSkill skill) {
    auto b = std::make_unique<Battle>(5, battlePlaces(*continent()).front().pos, continent());
    b->setAiSkill(skill);
    return b;
}

void run(Battle& b, int ticks) {
    for (int i = 0; i < ticks; ++i) b.advance(1.0 / sim::kTicksPerSecond + 1e-6);
}

V3 centreOf(const Battle& b, int q) { return b.squadCentre(b.squads()[static_cast<size_t>(q)], false); }

const V3 kWest{-1, 0, 0}, kEast{1, 0, 0};
constexpr sim::PlayerId kMe = Battle::kPlayer, kThem = Battle::kEnemy;

void kill(Battle& b, int q, int leave) {
    int n = 0;
    for (sim::EntityId id : b.squads()[static_cast<size_t>(q)].members)
        if (++n > leave) const_cast<sim::Unit&>(*b.world().findUnit(id)).hp = 0;
}

// How far (metres) the enemy archers stood ahead of the enemy foot toward the
// player's side, at its worst, over a march and the first clash.
float worstArcherLead(Battle::AiSkill skill) {
    auto b = field(skill);
    const V3 o = V3{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
    const int foe = b->addSquad("Foe", kMe, UnitType::Warrior, 12, o + V3{-130, 0, 0}, kEast);
    (void)foe;
    const int foot = b->addSquad("Foot", kThem, UnitType::HeavyInfantry, 12, o + V3{40, 0, 0}, kWest);
    const int bows = b->addSquad("Bows", kThem, UnitType::Archers, 12, o + V3{44, 14, 0}, kWest);
    float worst = -1e9f;
    for (int t = 0; t < 40; ++t) {
        run(*b, 60);
        // Toward the west is "ahead": positive when the bows are west of the foot.
        worst = std::max(worst, centreOf(*b, foot).x - centreOf(*b, bows).x);
    }
    return worst;
}

}  // namespace

TEST(ai_archers_stay_behind_the_foot) {
    const float easy = worstArcherLead(Battle::AiSkill::Easy);
    const float normal = worstArcherLead(Battle::AiSkill::Normal);
    std::printf("  archers ahead of the foot at worst: easy %.1f m, normal %.1f m\n", easy, normal);
    CHECK(easy > 4.0f);     // the easy computer lets them stand in front
    CHECK(normal < 3.0f);   // the normal one never does
}

TEST(ai_shattered_squad_falls_back_on_its_friends) {
    for (const auto skill : {Battle::AiSkill::Easy, Battle::AiSkill::Normal}) {
        auto b = field(skill);
        const V3 o = V3{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
        b->addSquad("Hunters", kMe, UnitType::Warrior, 12, o + V3{-24, 0, 0}, kEast);
        const int hurt = b->addSquad("Hurt", kThem, UnitType::Warrior, 12, o + V3{0, 0, 0}, kWest);
        const int friendly = b->addSquad("Rest", kThem, UnitType::Warrior, 12, o + V3{60, 0, 0}, kWest);
        kill(*b, hurt, 3);
        const bool shattered = b->aiShattered(b->squads()[static_cast<size_t>(hurt)]);
        CHECK(shattered);
        CHECK(!b->aiShattered(b->squads()[static_cast<size_t>(friendly)]));
        const float before = centreOf(*b, hurt).x;
        run(*b, 240);
        const float after = centreOf(*b, hurt).x;
        std::printf("  %s: the shattered squad moved %+.1f m (east is home)\n", skill == Battle::AiSkill::Easy ? "easy" : "normal",
                    after - before);
        if (skill == Battle::AiSkill::Normal) CHECK(after - before > 4.0f);
        else CHECK(after - before < 8.0f);
    }
    // Cornered, with nobody to fall back on, a shattered squad fights on.
    auto b = field(Battle::AiSkill::Normal);
    const int lone = b->addSquad("Lone", kThem, UnitType::Warrior, 12, V3{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0}, kWest);
    kill(*b, lone, 3);
    CHECK(!b->aiShattered(b->squads()[static_cast<size_t>(lone)]));
}

TEST(ai_goes_for_the_healer_and_the_archers_before_the_nearest_shield) {
    const V3 o = V3{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
    for (const auto skill : {Battle::AiSkill::Easy, Battle::AiSkill::Normal}) {
        auto b = field(skill);
        const int shield = b->addSquad("Shield", kMe, UnitType::Warrior, 6, o + V3{-20, 0, 0}, kEast);
        const int bows = b->addSquad("Bows", kMe, UnitType::Archers, 6, o + V3{-26, 0, 0}, kEast);
        const int pick = b->addSquad("Pick", kThem, UnitType::Warrior, 6, o, kWest);
        (void)shield;
        (void)pick;
        const sim::EntityId foe = b->pickFoe(kThem, o, 100.0f, true);
        CHECK(foe != sim::kNoEntity);
        const int owner = foe == sim::kNoEntity ? -1 : b->squadOf(foe);
        std::printf("  %s picks %s\n", skill == Battle::AiSkill::Easy ? "easy" : "normal", owner == bows ? "the bows" : "the shield");
        CHECK(owner == (skill == Battle::AiSkill::Easy ? shield : bows));
    }
}

TEST(ai_is_deterministic) {
    const auto world = [] {
        auto b = field(Battle::AiSkill::Normal);
        const V3 o = V3{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};
        b->addSquad("A", kMe, UnitType::Warrior, 12, o + V3{-100, 0, 0}, kEast);
        b->addSquad("B", kThem, UnitType::Warrior, 12, o + V3{20, 0, 0}, kWest);
        b->addSquad("C", kThem, UnitType::Archers, 12, o + V3{45, 0, 0}, kWest);
        b->addSquad("D", kThem, UnitType::LightCavalry, 8, o + V3{60, 10, 0}, kWest);
        run(*b, 900);
        return b->world().checksum();
    };
    CHECK(world() == world());
}

// --- The host in the open (game/src/battle_field_ai.cpp; docs/BALANCE.md, "The field plan") ----------------------------

namespace {

// Open ground for the tests of the host in the open: the Skirmish's own open field (level grass with a road through it,
// no wood or water between the hosts), empty. `open()` is a field centred between where its two hosts muster; `kMid`
// its middle. (The first battle place of the continent is a wooded hillside: a wood guards bowmen and hides men, and a
// slope of one in five slows horse to a walk.)
std::unique_ptr<Battle> open(Battle::AiSkill skill, uint64_t seed = 5) {
    static const sim::Vec3 centre = [] {
        const Battle muster(5, Scenario::Field, SkirmishSetup{});
        V3 sum;
        int n = 0;
        for (const Squad& q : muster.squads()) sum += muster.squadCentre(q, false), ++n;
        return toSim(muster.origin() + sum * (1.0f / static_cast<float>(std::max(1, n))));
    }();
    auto b = std::make_unique<Battle>(seed, centre, continent());
    b->setAiSkill(skill);
    return b;
}
const V3 kMid{Battle::kWorldSize / 2, Battle::kWorldSize / 2, 0};


void toughen(Battle& b, int q, int hp) {
    for (sim::EntityId id : b.squads()[static_cast<size_t>(q)].members) {
        sim::Unit& u = const_cast<sim::Unit&>(*b.world().findUnit(id));
        u.stats.maxHp = hp;
        u.hp = hp;
    }
}

int alive(const Battle& b, int q) { return b.aliveCount(b.squads()[static_cast<size_t>(q)]); }

}  // namespace

TEST(ai_rides_at_bowmen_nobody_guards_and_leaves_guarded_ones) {
    // Twelve of the player's bowmen in the open, the computer's heavy horse 95 m off with foot beside it: the horse ride
    // at the bowmen at once and are among them inside 20 s. With pikes standing by the bowmen it keeps its distance.
    const auto ride = [](bool pikes, float& nearest, bool& went) {
        auto b = open(Battle::AiSkill::Normal);
        const int bows = b->addSquad("Bows", kMe, UnitType::Archers, 12, kMid + V3{-50, 0, 0}, kEast);
        if (pikes) b->addSquad("Pikes", kMe, UnitType::Pikemen, 12, kMid + V3{-50, 14, 0}, kEast);
        const int horse = b->addSquad("Horse", kThem, UnitType::HeavyCavalry, 8, kMid + V3{45, 20, 0}, kWest);
        b->addSquad("Foot", kThem, UnitType::HeavyInfantry, 12, kMid + V3{45, -10, 0}, kWest);
        nearest = 1e9f;
        for (int t = 0; t < 20 * sim::kTicksPerSecond; ++t) {
            run(*b, 1);
            if (alive(*b, horse) > 0 && alive(*b, bows) > 0) nearest = std::min(nearest, (centreOf(*b, horse) - centreOf(*b, bows)).length());
        }
        went = b->aiPlan().assault;
    };
    float bare, guarded;
    bool wentBare, wentGuarded;
    ride(false, bare, wentBare);
    ride(true, guarded, wentGuarded);
    std::printf("  horse and bowmen 95 m apart, 20 s: bare bowmen ridden to within %.0f m, guarded ones %.0f m\n", bare, guarded);
    CHECK(wentBare);
    CHECK(bare < 15.0f);  // (squad's middle to squad's middle: they are among them)
    CHECK(guarded > 45.0f);
}

TEST(ai_stops_standing_under_bows_that_are_beating_it) {
    // Bows against bows, his guarded by pikes. His bowmen cannot be hurt: it has lost eight men for none inside a minute
    // and goes in. Its own cannot be hurt: it stands and shoots on. (Looked at for 45 s before the field plan's second
    // pass met the slopes and the engines' reach: it went in at 38 s on merge-master 36dc408 and at 44 s on the branch
    // before the merge; on the merged rules at 58 s, so the minute is looked at whole.)
    const auto duel = [](bool winning, uint32_t& went) {
        auto b = open(Battle::AiSkill::Normal);
        const int his1 = b->addSquad("Bows 1", kMe, UnitType::Archers, 12, kMid + V3{-40, -8, 0}, kEast);
        const int his2 = b->addSquad("Bows 2", kMe, UnitType::Archers, 12, kMid + V3{-40, 8, 0}, kEast);
        b->addSquad("Pikes", kMe, UnitType::Pikemen, 12, kMid + V3{-36, 26, 0}, kEast);
        const int mine1 = b->addSquad("Bows 1", kThem, UnitType::Archers, 12, kMid + V3{30, -8, 0}, kWest);
        const int mine2 = b->addSquad("Bows 2", kThem, UnitType::Archers, 12, kMid + V3{30, 8, 0}, kWest);
        const int foot = b->addSquad("Foot", kThem, UnitType::HeavyInfantry, 12, kMid + V3{54, 0, 0}, kWest);
        if (winning) toughen(*b, mine1, 20000), toughen(*b, mine2, 20000), toughen(*b, foot, 20000);
        else toughen(*b, his1, 20000), toughen(*b, his2, 20000);
        run(*b, 60 * sim::kTicksPerSecond);
        went = b->aiPlan().assault ? b->aiPlan().assaultTick : 0;
    };
    uint32_t losing, winning;
    duel(false, losing);
    duel(true, winning);
    std::printf("  bows against bows: losing the exchange it went in at %.0f s; winning it, %s\n", losing / 30.0, winning ? "it went in too" : "it stood and shot");
    CHECK(losing > 0 && losing < 60 * sim::kTicksPerSecond);
    CHECK(winning == 0);
}

TEST(easy_comes_on_before_a_quiet_field_is_called) {
    // Easy waits 45 s before it comes on. A player who holds where he stands makes the field quiet from the first second,
    // and a quiet field is called after a minute (15 s, then a count of 45 s: the side with fewer men quits). Easy comes
    // on once the count has run 15 s: the battle is not called. (It was: plan 2 left alone won on Easy for no man lost,
    // the computer still waiting when its host was told to quit the field.)
    auto b = std::make_unique<Battle>(5, Scenario::Field, SkirmishSetup{});
    b->setAiSkill(Battle::AiSkill::Easy);
    std::vector<sim::EntityId> mine;
    for (const Squad& q : b->squads())
        if (q.owner == kMe) mine.insert(mine.end(), q.members.begin(), q.members.end());
    b->select(mine);
    b->holdSelected();
    b->clearSelection();
    V3 start;
    int n = 0;
    for (const Squad& q : b->squads())
        if (q.owner == kThem) start += b->squadCentre(q, false), ++n;
    start = start * (1.0f / static_cast<float>(n));
    run(*b, 44 * sim::kTicksPerSecond);  // (before its own wait is out)
    V3 at;
    for (const Squad& q : b->squads())
        if (q.owner == kThem) at += b->squadCentre(q, false);
    at = at * (1.0f / static_cast<float>(n));
    run(*b, 31 * sim::kTicksPerSecond);
    std::printf("  Easy against a host that holds: it had come on %.0f m at 44 s; the field %s at 75 s\n", (at - start).length(), b->routedSide() == Battle::kEnemy ? "was called, and it quit" : "was not called");
    CHECK((at - start).length() > 10.0f);
    CHECK(b->routedSide() != Battle::kEnemy);
}

TEST(ai_engines_stand_beyond_his_bows_and_throw_from_there_with_a_guard) {
    // The computer's two catapults, its bowmen and its foot 110 m from the player's bowmen, who stand free with pikes before
    // them (nobody is hurt: everyone toughened).
    // The engines come up behind the foot, no nearer the bowmen than their reach and a little more, and throw from there
    // (a stone carries 90 m; of itself an engine throws at men within 72 m, inside a bowshot); a squad of its foot guards
    // them. Its bowmen fighting (struck down), the engines come into their own reach. (They came up to three quarters of
    // their throw, 67 m since the engines' reach, inside his bows' 70 m.)
    auto b = open(Battle::AiSkill::Normal);
    const int bows = b->addSquad("Bows", kMe, UnitType::Archers, 12, kMid + V3{-75, 0, 0}, kEast);
    const int pikes = b->addSquad("Pikes", kMe, UnitType::Pikemen, 12, kMid + V3{-68, 0, 0}, kEast);
    const int engines = b->addSquad("Catapults", kThem, UnitType::Catapult, 2, kMid + V3{40, 0, 0}, kWest);
    const int foot = b->addSquad("Foot", kThem, UnitType::HeavyInfantry, 12, kMid + V3{30, -10, 0}, kWest);
    const int line = b->addSquad("Line", kThem, UnitType::HeavyInfantry, 12, kMid + V3{30, 10, 0}, kWest);
    const int mine = b->addSquad("Bows", kThem, UnitType::Archers, 12, kMid + V3{36, 0, 0}, kWest);
    for (const int q : {bows, pikes, engines, foot, line, mine}) toughen(*b, q, 20000);
    const auto nearestBow = [&] {
        float best = 1e9f;
        for (sim::EntityId e : b->squads()[static_cast<size_t>(engines)].members)
            for (sim::EntityId id : b->squads()[static_cast<size_t>(bows)].members)
                if (b->world().units()[id - 1].alive()) best = std::min(best, flat(toV3(b->world().units()[id - 1].pos) - toV3(b->world().units()[e - 1].pos)).length());
        return best;
    };
    const float reach = static_cast<float>(sim::unitStats(UnitType::Archers).ranged.autoRange.toDouble());
    float least = 1e9f;
    std::set<sim::EntityId> stones;
    for (int t = 0; t < 60 * sim::kTicksPerSecond; ++t) {
        run(*b, 1);
        if (t > 5 * sim::kTicksPerSecond) least = std::min(least, nearestBow());
        for (const sim::Projectile& p : b->world().projectiles())
            if (p.kind == sim::ProjectileKind::Stone && p.owner == kThem) stones.insert(p.id);
    }
    const int thrown = static_cast<int>(stones.size());
    const bool guarded = b->onGuard(b->squads()[static_cast<size_t>(foot)]);
    std::printf("  engines against bowmen who stand free: nearest them %.0f m (their reach %.0f m), stones thrown %d, the foot on guard %s\n", least, reach, thrown, guarded ? "yes" : "no");
    // (Less a few metres: free bowmen step up to a friend's help faster than an engine backs away from them.)
    CHECK(least > reach - 5.0f);
    CHECK(least < reach + 20.0f);
    CHECK(thrown > 0);
    CHECK(guarded);
    // His bowmen gone: into their own reach.
    kill(*b, bows, 0);
    run(*b, 30 * sim::kTicksPerSecond);
    const float far = flat(centreOf(*b, engines) - centreOf(*b, pikes)).length();
    std::printf("  his bowmen gone: the engines %.0f m from his pikes\n", far);
    CHECK(far < 78.0f);
}

// --- The ground (the open field's hill, bog and woods; docs/BALANCE.md, "Ground and the triangle") ---------------------
