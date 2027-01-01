// The computer's commanders and the player's own orders (docs/ORDERS_PLAN.md, step 3): they go at a whole squad together, stand
// in a ring when foes come from every side, go in with horns at a wedge or a smaller body, and hold the ground they halt on.
#include <cstdio>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/mode_sandbox.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;
using sim::UnitType;

namespace {

// Bare level ground, the computer commanding side 1.
struct Ground {
    Battle b;
    SandboxMode* m = nullptr;
    V3 mid;
    explicit Ground(Battle::AiSkill skill = Battle::AiSkill::Normal)
        : b(7, sim::Vec3{sim::Fixed::fromInt(400), sim::Fixed::fromInt(515), sim::Fixed::zero()}, {}, 0.0f, sim::MadeGround{}) {
        b.setAiSkill(skill);
        SandboxOptions o;
        o.bare = true;
        m = &SandboxMode::start(b, o);
        mid = b.zoneCentre();
        m->setFights(1, true);
    }
    int squad(sim::PlayerId side, UnitType type, int men, float x, float y, float front) { return b.addSquad("Men", side, type, men, mid + V3{x, y, 0}, V3{front, 0, 0}); }
    void run(double seconds) {
        for (double t = 0; t < seconds; t += 0.1) b.advance(0.1);
    }
    float from(int squad, const V3& c) const {
        float d = 0;
        const auto& men = b.squads()[static_cast<size_t>(squad)].members;
        for (sim::EntityId id : men) d += flat(b.unitPosition(id - 1) - c).length() / static_cast<float>(men.size());
        return d;
    }
};

}  // namespace

TEST(the_computer_stands_in_a_ring_when_foes_come_from_every_side) {
    Ground g;
    const int foot = g.squad(1, UnitType::HeavyInfantry, 12, 0, 0, 1), bows = g.squad(1, UnitType::Archers, 6, 0, -8, 1);
    g.squad(0, UnitType::HeavyInfantry, 12, 40, 0, -1);
    g.squad(0, UnitType::HeavyInfantry, 12, -40, 0, 1);
    g.run(2.5);
    CHECK(g.b.squads()[static_cast<size_t>(foot)].formation == Formation::Circle);
    CHECK(g.b.squads()[static_cast<size_t>(bows)].formation == Formation::Circle);
    g.run(9);
    // The bowmen inside the foot, and nobody gone at either side.
    const V3 c = g.b.squadCentre(g.b.squads()[static_cast<size_t>(foot)]);
    CHECK(g.from(bows, c) + 1.0f < g.from(foot, c));
    CHECK(flat(c - g.mid).length() < 8.0f);
}

TEST(the_computer_bends_its_line_round_a_wedge_and_never_on_easy) {
    for (const Battle::AiSkill skill : {Battle::AiSkill::Normal, Battle::AiSkill::Easy}) {
        Ground g(skill);
        const int foot = g.squad(1, UnitType::HeavyInfantry, 12, 0, 0, 1), foe = g.squad(0, UnitType::HeavyInfantry, 9, 50, 0, -1);
        g.b.select(g.b.squads()[static_cast<size_t>(foe)].members);
        g.b.setFormation(Formation::Wedge);
        g.run(5);
        CHECK((g.b.squads()[static_cast<size_t>(foot)].formation == Formation::Crescent) == (skill == Battle::AiSkill::Normal));
    }
}

TEST(the_computer_goes_at_a_whole_squad_together) {
    Ground g;
    const int foot = g.squad(1, UnitType::HeavyInfantry, 12, 0, 0, 1), foe = g.squad(0, UnitType::HeavyInfantry, 12, 27, 0, -1);
    g.run(3);
    int engaging = 0;
    const uint32_t prey = g.b.world().findUnit(g.b.squads()[static_cast<size_t>(foe)].members.front())->squad;
    for (sim::EntityId id : g.b.squads()[static_cast<size_t>(foot)].members) {
        const sim::Unit& u = *g.b.world().findUnit(id);
        engaging += u.engaging && u.preyOwner == 0 && u.preySquad == prey;
    }
    CHECK(engaging >= 11);
}

TEST(a_ring_has_no_flank_for_a_second_body_to_take) {
    // Twelve foot fighting six, and six more at their backs: to a ring that stands every blow is at its front, to two ranks not.
    // (2027-01-01: it used to count who was left after one fight. Over thirty fights the ring does no better at that than two
    // ranks, before or since men turn at their own pace: docs/BALANCE.md "Who turns how fast".)
    int met[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
        Ground g;
        g.m->setFights(1, false);
        const int foot = g.squad(0, UnitType::HeavyInfantry, 12, 0, 0, 1);
        g.b.select(g.b.squads()[static_cast<size_t>(foot)].members);
        g.b.setFormation(k == 0 ? Formation::Circle : Formation::DoubleLine);
        g.run(8);
        g.squad(1, UnitType::HeavyInfantry, 6, 28, 0, -1);
        g.m->setFights(1, true);
        for (int t = 0; t < 45 * 30; ++t) {
            if (t == 9 * 30) g.squad(1, UnitType::HeavyInfantry, 6, -20, 0, 1);  // the second body, the first being at it
            g.b.advance(1.0 / 30 + 1e-6);
            for (const sim::TacticEvent& e : g.b.world().tactics())
                met[k] += e.owner == 0 && e.kind == sim::TacticEvent::Kind::Square;
        }
    }
    std::printf("  blows at the side or back met as at the front: ring %d, two ranks %d\n", met[0], met[1]);
    CHECK(met[0] >= 10);
    CHECK(met[1] == 0);
}
