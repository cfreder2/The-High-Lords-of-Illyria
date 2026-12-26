// The tactics lab's claims, pinned (game/include/illyria/game/lab.h, docs/BALANCE.md "The tactics lab"): each formation's
// purpose as the lab measures it, over a few seeds both ways round, small and quick. The full figures are the runner's
// (illyria_tacticslab); these fail when a rule change takes a purpose away.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>

#include "illyria/game/lab.h"
#include "illyria/game/mode_lab.h"
#include "test.h"

using namespace illyria::game;
using illyria::sim::Command;
using illyria::sim::kTicksPerSecond;
using illyria::sim::PlayerId;
using illyria::sim::UnitType;
using illyria::sim::World;

namespace {

struct Tally {
    int a = 0, b = 0, fights = 0, seatZero = 0;
};

// Side A's and side B's wins of `seeds` x 2 fights of a scenario of the table.
Tally fought(const char* group, const char* name, int seeds = 10) {
    Tally t;
    const lab::Scenario* sc = lab::table().find(group, name);
    CHECK(sc != nullptr);
    if (sc == nullptr) return t;
    for (int seed = 1; seed <= seeds; ++seed)
        for (int swapped = 0; swapped < 2; ++swapped) {
            const lab::Result r = lab::fight(*sc, static_cast<uint64_t>(seed), swapped != 0);
            t.a += r.winner == 'a', t.b += r.winner == 'b', ++t.fights;
            t.seatZero += (r.winner == 'a' && swapped == 0) || (r.winner == 'b' && swapped == 1);
        }
    return t;
}

}  // namespace

TEST(the_lab_table_is_whole_and_reads_as_it_is) {
    // Every scenario can be shown to a player as it stands: a short name, a line of what it shows, two sides with men.
    int scenarios = 0;
    for (const lab::Group& g : lab::table().groups) {
        CHECK(!g.name.empty() && !g.title.empty());
        std::set<std::string> names;
        for (const lab::Scenario& s : g.scenarios) {
            ++scenarios;
            CHECK(!s.name.empty() && s.name.size() <= 72);
            CHECK(!s.shows.empty() && s.shows.size() <= 72);
            CHECK(names.insert(s.name).second);  // (one of a name in a group)
            CHECK(!s.a.squads.empty() && !s.b.squads.empty() && !s.a.label.empty() && !s.b.label.empty());
        }
    }
    CHECK(scenarios > 100);
}

TEST(a_lab_fight_is_the_same_fight_from_the_same_seed_and_a_side_can_be_played_by_hand) {
    const lab::Scenario* sc = lab::table().find("purpose-6", "Line: right against DoubleLine");
    CHECK(sc != nullptr);
    if (sc == nullptr) return;
    const lab::Result one = lab::fight(*sc, 7, false), two = lab::fight(*sc, 7, false);
    CHECK(one.winner == two.winner && one.aLeft == two.aLeft && one.bLeft == two.bLeft && one.seconds == two.seconds);
    // Side A under a human: the scenario gives it no order, and gives side B its own.
    World w(lab::Fight::config(*sc, 7));
    lab::Fight f(*sc, w, 7, false, 0);
    CHECK(f.squads(0).size() == 1 && f.squads(0)[0].men.size() == 6 && f.squads(1)[0].men.size() == 6);
    int forA = 0, forB = 0;
    for (int t = 0; t < 5 * kTicksPerSecond; ++t) {
        const std::vector<Command> now = f.orders();
        for (const Command& c : now) (c.player == f.player(0) ? forA : forB) += 1;
        w.step(now);
        f.stepped();
    }
    CHECK(forA == 0 && forB >= 6);
}

TEST(a_mirror_is_even_and_neither_seat_is_favoured) {
    // The same six men, the same formation, the same order: each side near half, whichever player it is.
    // (Before the tactics lab the men acted in turn by the tick's number: pikes won 80 of 80 as player 0.)
    for (const char* name : {"light foot, both march on", "pikes, both march on", "berserkers, both stand"}) {
        const Tally t = fought("mirror-6", name, 20);
        CHECK(t.a >= 12 && t.a <= 28 && t.b >= 12 && t.b <= 28);
        CHECK(t.seatZero >= 12 && t.seatZero <= 28);
    }
}

TEST(the_picker_offers_the_six_formations_that_have_a_purpose) {
    CHECK(kPickerCount == 6);
    for (int k = 0; k < kPickerCount; ++k) CHECK(kPickerOrder[k] != Formation::Encircle);
    CHECK(kPickerOrder[kPickerCount - 1] == Formation::Vee);
    CHECK(kKeepShapeId == kFormationCount);  // (As they stand keeps its id: no formation's)
}

// --- The Tactics Lab on the menu: the drills, and one played in a battle (mode_lab.h) ----------------------------------

TEST(a_drill_is_played_in_a_battle_on_its_own_ground_and_called_by_the_labs_rule) {
    static const auto continent = std::make_shared<const illyria::sim::Continent>(Battle::kRegionSeed);
    const std::vector<lab::Drill>& all = lab::drills();
    const auto drillOf = [&](const char* name) {
        for (size_t k = 0; k < all.size(); ++k)
            if (all[k].name == name) return static_cast<int>(k);
        return -1;
    };
    // Watched: both sides by the scenario's orders, in the battle's own world, to the lab's call.
    {
        LabOptions o;
        o.drill = drillOf("Front and flank");
        o.seed = 3;
        o.side = LabOptions::kWatch;
        CHECK(o.drill >= 0);
        std::unique_ptr<Battle> b = LabMode::make(o, continent);
        CHECK(b != nullptr);
        if (!b) return;
        const LabMode& m = static_cast<const LabMode&>(*b->mode());
        CHECK(b->squads().size() == 3 && b->deploying());  // two squads of three and a line of six, waiting
        int men = 0;
        for (const Squad& q : b->squads()) {
            men += b->aliveCount(q);
            CHECK(!b->controllable(q));
        }
        CHECK(men == 12);
        // The made ground: level under both lines (the field's own land is not).
        const float mid = Battle::kWorldSize / 2, h0 = b->heightAt(mid, mid);
        for (float dx : {-60.0f, -20.0f, 20.0f, 60.0f})
            for (float dy : {-60.0f, 0.0f, 60.0f}) CHECK(std::abs(b->heightAt(mid + dx, mid + dy) - h0) < 0.01f);
        // It waits: nothing moves until the clock is started.
        for (int i = 0; i < 60; ++i) b->advance(1.0 / kTicksPerSecond + 1e-6);
        CHECK(b->world().tick() == 0 && !m.finished());
        b->beginBattle();
        for (int i = 0; i < 160 * kTicksPerSecond && !m.finished(); ++i) b->advance(1.0 / kTicksPerSecond + 1e-6);
        CHECK(m.finished() && b->outcome() == 1);
        const lab::Result r = m.result();
        std::printf("  watched in a battle: winner %c, %d of %d against %d of %d, %.0f s\n", r.winner, r.aLeft, r.aStart, r.bLeft, r.bStart, r.seconds);
        CHECK(r.aStart == 6 && r.bStart == 6 && r.seconds > 5 && r.seconds < 150);
        const std::string hud = m.hudJson(*b);
        CHECK(hud.find("\"lab\":true") != std::string::npos && hud.find("\"over\":true") != std::string::npos && hud.find("\"spread\":{\"fights\":80") != std::string::npos);
    }
    // Played: his side takes no orders from the scenario, the other does; doing nothing loses a drill whose foe comes on.
    {
        LabOptions o;
        o.drill = drillOf("Against a wedge");
        o.seed = 5;
        CHECK(o.drill >= 0);
        std::unique_ptr<Battle> b = LabMode::make(o, continent);
        CHECK(b != nullptr);
        if (!b) return;
        const LabMode& m = static_cast<const LabMode&>(*b->mode());
        CHECK(m.side() == 0 && b->squads().size() == 2 && b->controllable(b->squads()[0]) && !b->controllable(b->squads()[1]));
        CHECK(b->localSide() == Battle::kPlayer);
        const V3 mine = b->squadCentre(b->squads()[0], false), theirs = b->squadCentre(b->squads()[1], false);
        b->beginBattle();
        for (int i = 0; i < 2 * kTicksPerSecond; ++i) b->advance(1.0 / kTicksPerSecond + 1e-6);
        const V3 mineNow = b->squadCentre(b->squads()[0], false), theirsNow = b->squadCentre(b->squads()[1], false);
        CHECK((mineNow - mine).length() < 0.5f);     // his men have no order (they go for a foe only once he is near)
        CHECK((theirsNow - theirs).length() > 2.0f); // the wedge comes on
        for (int i = 0; i < 160 * kTicksPerSecond && !m.finished(); ++i) b->advance(1.0 / kTicksPerSecond + 1e-6);
        CHECK(m.finished());
        std::printf("  a line left standing before a wedge: winner %c, outcome %d\n", m.result().winner, b->outcome());
    }
}
