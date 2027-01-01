// Veterans and rallying (world_morale.cpp): elites recover and rally sooner,
// steady the men around them, and call "Hold the line!" to wavering friends.
#include <cstdio>
#include <vector>

#include <memory>

#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "test.h"

using namespace illyria::sim;

namespace {
Fixed m(int64_t v) { return Fixed::fromInt(v); }
const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
const Vec3 kWest = -kEast;

// Tests shake soldiers directly, as a blow or a hero's fall would.
void shake(World& w, EntityId id, int32_t points) { w.shakeMorale(const_cast<Unit&>(*w.findUnit(id)), points); }

EntityId spawnRanked(World& w, PlayerId owner, int x, int y, UnitType type, int rank) {
    const EntityId id = w.spawnUnit(owner, {m(x), m(y), m(0)}, kEast, unitStats(type));
    w.setVeterancy(id, rank, 0);
    return id;
}

}  // namespace

TEST(a_rally_call_lifts_wavering_friends_once_per_cooldown) {
    WorldConfig fear;
    fear.stout = false;  // (the calls are tried on men a given shock does shake: the plain figures, not the game's 40%)
    World w{fear};
    std::vector<EntityId> men;
    for (int i = 0; i < 4; ++i) men.push_back(spawnRanked(w, 0, 0, i * 2, UnitType::LightInfantry, 0));
    const EntityId vet = spawnRanked(w, 0, -3, 3, UnitType::HeavyInfantry, 2);
    // Someone else's veteran far off hears nothing.
    spawnRanked(w, 0, 200, 0, UnitType::HeavyInfantry, 2);
    for (EntityId id : men) shake(w, id, 600);  // to 340: wavering
    CHECK(w.findUnit(men[0])->wavering());
    std::vector<uint32_t> callTicks;
    int32_t liftedTo = 0;
    for (int t = 0; t < 32 * kTicksPerSecond; ++t) {
        // Keep them shaken, so he would call again as soon as he may.
        if (t % kTicksPerSecond == 0 && t > 0)
            for (EntityId id : men)
                if (w.findUnit(id)->morale > 300) shake(w, id, 150);
        w.step({});
        for (const RallyCall& c : w.rallyCalls()) {
            CHECK(c.caller == vet);
            CHECK(c.kind == RallyCall::Kind::Veteran);
            CHECK(c.heard == 4);
            if (callTicks.empty()) liftedTo = w.findUnit(men[0])->morale;
            callTicks.push_back(w.tick());
        }
    }
    std::printf("  calls at ticks:");
    for (uint32_t t : callTicks) std::printf(" %u", t);
    std::printf(" (wavering lifted to %d)\n", liftedTo);
    CHECK(!callTicks.empty() && callTicks.front() <= 10);  // at the first census
    CHECK(liftedTo >= 340 + 150 - 5);
    CHECK(callTicks.size() >= 2 && callTicks.size() <= 3);
    for (size_t i = 1; i < callTicks.size(); ++i) CHECK(callTicks[i] - callTicks[i - 1] >= 15 * kTicksPerSecond);
}

TEST(a_heros_rally_turns_back_the_broken) {
    WorldConfig fear;
    fear.stout = false;  // (the calls are tried on men a given shock does shake: the plain figures, not the game's 40%)
    World w{fear};
    const EntityId man = spawnRanked(w, 0, 0, 0, UnitType::LightInfantry, 0);
    const EntityId hero = w.spawnUnit(0, {m(-5), m(0), m(0)}, kEast, unitStats(UnitType::Hero));
    // A foe near enough that he could never rally on his own.
    UnitStats still = unitStats(UnitType::HeavyInfantry);
    still.aggroRange = Fixed::zero();
    w.spawnUnit(1, {m(18), m(0), m(0)}, kWest, still);
    shake(w, man, 746);  // to 180: broken
    bool broke = false, back = false;
    for (int t = 0; t < kTicksPerSecond && !back; ++t) {
        w.step({});
        broke = broke || w.findUnit(man)->routed || !w.rallyCalls().empty();
        for (const RallyCall& c : w.rallyCalls()) {
            CHECK(c.caller == hero);
            CHECK(c.kind == RallyCall::Kind::Hero);
            CHECK(c.rallied == 1);
            back = true;
        }
    }
    CHECK(broke);
    CHECK(back);
    CHECK(!w.findUnit(man)->routed);
    CHECK(w.findUnit(man)->morale >= 450);
}
