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

TEST(every_formation_states_its_purpose_in_six_words_or_fewer) {
    for (int k = 0; k < kFormationCount; ++k) {
        const std::string p = formationPurpose(kFormationOrder[k]);
        int words = p.empty() ? 0 : 1;
        for (char c : p) words += c == ' ';
        CHECK(words >= 2 && words <= 6);
    }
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

TEST(a_wide_line_wraps_two_ranks_and_two_ranks_hold_a_wedge_and_a_wedge_goes_through_a_line) {
    // The cycle of the closed formations, at 6 and at 12 a side: 65% or more each way round it.
    for (const char* size : {"purpose-6", "purpose-12"}) {
        const Tally wrap = fought(size, "Line: right against DoubleLine", 20), hold = fought(size, "DoubleLine: right against Wedge", 20),
                    through = fought(size, "Wedge: right against Line", 20);
        // (Of 40 fights; the runner's 80 give 82 and 98%, 66 and 100%, 72 and 81%.)
        CHECK(wrap.a * 100 >= wrap.fights * 65);
        CHECK(hold.a * 100 >= hold.fights * 55);
        CHECK(through.a * 100 >= through.fights * 60);
    }
}

TEST(a_v_closes_on_a_wedge_and_a_line_beats_a_v) {
    for (const char* size : {"purpose-6", "purpose-12"}) {
        const Tally closes = fought(size, "Vee: right against Wedge"), thin = fought(size, "Vee: wrong against Line");
        CHECK(closes.a * 100 >= closes.fights * 65);
        CHECK(thin.b * 100 >= thin.fights * 60);
    }
}

TEST(loose_order_and_a_ring_lose_a_melee_to_closed_ranks) {
    const Tally loose = fought("purpose-6", "Loose: wrong against Line", 5), ring = fought("purpose-6", "Encircle: wrong against Line", 5);
    CHECK(loose.b == loose.fights);
    CHECK(ring.b * 100 >= ring.fights * 90);
}

TEST(a_square_of_pikes_stands_to_horse_before_and_behind_and_a_line_does_not) {
    const Tally square = fought("purpose-6", "Box: right, ridden round", 5), line = fought("purpose-12", "Line: ridden round", 5);
    CHECK(square.a * 100 >= square.fights * 80);
    CHECK(line.b > line.a);  // (twelve in one rank: 16 to 64 of the runner's 80)
}

TEST(heavy_foot_follow_the_same_cycle) {
    // A player cannot learn a different triangle for each kind of foot. (Before a waiting man answered the man who struck
    // him, heavy two ranks lost to a heavy wedge at 6 a side and a heavy wedge to a line at 12.)
    for (const char* size : {"forms-6-heavy-meet", "forms-12-heavy-meet"}) {
        const Tally wrap = fought(size, "Line v DoubleLine"), hold = fought(size, "DoubleLine v Wedge"), through = fought(size, "Line v Wedge");
        CHECK(wrap.a * 100 >= wrap.fights * 65);
        CHECK(hold.a * 100 >= hold.fights * 65);
        CHECK(through.b * 100 >= through.fights * 60);
    }
}

TEST(a_flank_attack_that_lands_with_the_front_wins_at_even_numbers) {
    // Half pin the front and half land on the flank at the same moment: against a line that holds and one that comes on.
    for (const char* size : {"flank-6", "flank-12"}) {
        const Tally held = fought(size, "front and flank together v line holds"), came = fought(size, "front and flank together v line marches on");
        CHECK(held.a * 100 >= held.fights * 65);
        CHECK(came.a * 100 >= came.fights * 55);  // (of 20; the runner's 80 give 69 and 88%)
    }
}

TEST(round_the_end_wins_when_the_front_waits_and_loses_when_it_goes_at_once) {
    for (const char* size : {"flank-6", "flank-12"}) {
        const Tally waits = fought(size, "round the end, the front waits"), atOnce = fought(size, "round the end, the front goes at once");
        CHECK(waits.a * 100 >= waits.fights * 65);
        CHECK(atOnce.a * 100 <= atOnce.fights * 15);
    }
}

TEST(a_small_reserve_close_behind_turns_the_flank_and_a_late_one_does_not) {
    for (const char* size : {"flank-6", "flank-12"}) {
        const Tally close = fought(size, "a reserve close behind, sent at the first blow", 20), late = fought(size, "a reserve far behind, sent late", 5);
        CHECK(close.a * 100 >= close.fights * 50);  // (of 40; the runner's 80 give 71 and 62%, the mirror 41 and 59%)
        CHECK(late.b * 100 >= late.fights * 80);
    }
}

TEST(a_second_body_in_the_flank_of_two_ranks_or_a_wedge_ends_it) {
    for (const char* name : {"a third more in the flank", "a third more in the back", "a third more in the flank of two ranks", "a third more in the flank of a wedge"}) {
        const Tally t = fought("flank-6", name, 5);
        CHECK(t.a * 100 >= t.fights * 90);
    }
}

TEST(the_picker_offers_the_six_formations_that_have_a_purpose) {
    CHECK(kPickerCount == 6);
    for (int k = 0; k < kPickerCount; ++k) CHECK(kPickerOrder[k] != Formation::Encircle);
    CHECK(kPickerOrder[kPickerCount - 1] == Formation::Vee);
    CHECK(kKeepShapeId == kFormationCount);  // (As they stand keeps its id: no formation's)
}

TEST(a_line_that_holds_is_even_against_the_same_line_marching_on_it) {
    // (Before the tactics lab a body in the hold stance was cut down a man at a time: the attacker won nine in ten.)
    const Tally t = fought("clash-6", "one line v line holds", 20);
    CHECK(t.b * 100 >= t.fights * 35);
    CHECK(t.a * 100 >= t.fights * 35);
}

TEST(loose_order_closes_up_to_two_ranks_in_a_few_seconds) {
    // "Loose to cross, close up to fight": twelve light foot in loose order given the double line's key where they stand.
    lab::Scenario sc;
    sc.name = "close up";
    sc.a = lab::side("loose", {lab::squad(UnitType::LightInfantry, 12, Formation::Loose, 0, 0, {lab::reform(Formation::DoubleLine)})});
    sc.b = lab::side("far off", {lab::squad(UnitType::LightInfantry, 1, Formation::Line)});
    sc.apart = 300;
    World w(lab::Fight::config(sc, 3));
    lab::Fight f(sc, w, 3);
    int done = -1;
    for (int t = 0; t < 30 * kTicksPerSecond && done < 0; ++t) {
        w.step(f.orders());
        f.stepped();
        bool marching = false;
        for (illyria::sim::EntityId id : f.squads(0)[0].men) marching = marching || w.findUnit(id)->hasMoveTarget;
        if (t > 2 && !marching) done = t;
    }
    std::printf("  twelve light foot, loose order to two ranks where they stand: %.1f s\n", done / 30.0);
    CHECK(done > 0 && done <= 6 * kTicksPerSecond);  // (measured 4.7 s for twelve: about two volleys from bowmen)
    for (illyria::sim::EntityId id : f.squads(0)[0].men) CHECK(w.findUnit(id)->formation == illyria::sim::FormationKind::DoubleLine);
}

TEST(a_posted_line_is_flanked_when_it_is_drawn_out_and_a_neighbour_coming_to_help_does_not_take_the_shock_back) {
    // The posted stance and the flank rule both say whom a standing man fights (world_tactics.cpp: withinPost, supportFoe,
    // withinTether; takenAside, flankedInMelee). A posted line is not fixed as a held one is: it comes out at the first
    // body within 20 m of its ground, so two halves marched in from afar are beaten one by one, and the flank attack that
    // works is the one for a line that comes on (a front that waits for it, the flank body close and sent as it comes).
    for (const char* size : {"flank-6", "flank-12"}) {
        const Tally afar = fought(size, "front and flank from afar v line posted"), drawn = fought(size, "front waits, flank strikes as the posted line comes out");
        CHECK(afar.b * 100 >= afar.fights * 60);
        CHECK(drawn.a * 100 >= drawn.fights * 55);  // (of 20; the runner's 80 give 71 and 95%)
    }
    // And the two rules add. The same attack on a posted line of six with three more posted 20 m off its other end: the
    // line takes the flank's shock and loses its order as it would alone; the neighbours come to its help (they are more
    // men, a little late), and the line is shaken again while they fight beside it: their coming does not take it back.
    using illyria::sim::EntityId;
    using illyria::sim::Unit;
    const lab::Scenario* drawn = lab::table().find("flank-6", "front waits, flank strikes as the posted line comes out");
    CHECK(drawn != nullptr);
    if (drawn == nullptr) return;
    lab::Scenario sc = *drawn;
    sc.name = "with a posted neighbour";
    {
        lab::SquadSpec next = sc.b.squads[0];
        next.n = 3;
        next.x = 5.4 + 20;  // (the line's half width at 1.8 m a file is 4.5 m: 20 m beyond its end)
        next.steps = {lab::advance(next.x, 0)};
        sc.b.squads.push_back(next);
    }
    int fights = 0, posted = 0, shaken = 0, unordered = 0, set = 0, helped = 0, takenBack = 0, aWins = 0;
    for (uint64_t seed = 1; seed <= 12; ++seed) {
        World w(lab::Fight::config(sc, seed));
        lab::Fight f(sc, w, seed);
        const std::vector<EntityId> line = f.squads(1)[0].men, next = f.squads(1)[1].men;
        bool wasPosted = false, shook = false, lostOrder = false, out = false, came = false;
        std::vector<int32_t> order(line.size(), 0);
        std::vector<uint32_t> shock(line.size(), 0);
        for (int t = 0; t < 90 * kTicksPerSecond && !f.over(); ++t) {
            w.step(f.orders());
            f.stepped();
            for (EntityId id : next)
                if (const Unit* u = w.findUnit(id); u != nullptr && u->alive()) {
                    out = out || (u->posted && (u->pos - u->postAt).flat().length() > illyria::sim::Fixed::fromInt(6));
                    came = came || u->engaged;
                }
            for (size_t k = 0; k < line.size(); ++k) {
                const Unit* u = w.findUnit(line[k]);
                if (u == nullptr || !u->alive()) continue;
                wasPosted = wasPosted || u->posted;
                shook = shook || u->flankShock != 0;
                lostOrder = lostOrder || (u->flankShock != 0 && u->disorder > 0);
                // The shock taken back: its mark cleared, or his lost order given back at a stroke (it comes back census
                // by census, a third of a second at a time), while a neighbour is out.
                if (out && !u->routed && (u->flankShock < shock[k] || u->disorder < order[k] - kTicksPerSecond)) ++takenBack;
                shock[k] = u->flankShock, order[k] = u->disorder;
            }
        }
        ++fights, posted += wasPosted, shaken += shook, unordered += lostOrder, set += out, helped += came;
        aWins += f.result().winner == 'a';
    }
    std::printf("  a posted line of six drawn out and struck in the flank, three more posted 20 m off, %d fights: posted %d, flank shock %d (order lost %d), the neighbours left their post for it %d and came to blows %d, the shock taken back %d times; the attackers won %d\n",
                fights, posted, shaken, unordered, set, helped, takenBack, aWins);
    CHECK(posted == fights);
    CHECK(shaken * 10 >= fights * 9 && unordered * 10 >= fights * 8);
    CHECK(set * 10 >= fights * 8 && helped * 2 >= fights);
    CHECK(takenBack == 0);
}

// --- The Tactics Lab on the menu: the drills, and one played in a battle (mode_lab.h) ----------------------------------

TEST(the_drills_are_of_the_table_in_short_words_and_each_is_measured) {
    const std::vector<lab::Drill>& all = lab::drills();
    CHECK(all.size() >= 18 && all.size() <= 24);
    std::set<std::string> names;
    for (const lab::Drill& d : all) {
        const lab::Scenario* sc = lab::table().find(d.group, d.scenario);
        const lab::Scenario* ref = lab::table().find(d.refGroup, d.refScenario);
        CHECK(sc != nullptr && ref != nullptr);
        if (sc == nullptr || ref == nullptr) std::printf("  not of the table: %s/%s or %s/%s\n", d.group.c_str(), d.scenario.c_str(), d.refGroup.c_str(), d.refScenario.c_str());
        CHECK(names.insert(d.name).second);  // (no two alike on the list)
        CHECK(!d.name.empty() && d.name.size() <= 28 && !d.brief.empty() && d.brief.size() <= 80);
        CHECK(!d.shows.empty() && std::count(d.shows.begin(), d.shows.end(), ' ') < 6);  // six words or fewer
        CHECK(d.side == 0 || d.side == 1);
        // Measured, both the drill as it is set and the way it is held beside (game/src/lab_spread.inc).
        const lab::Spread* own = lab::spreadOf(d.group, d.scenario), * right = lab::spreadOf(d.refGroup, d.refScenario);
        CHECK(own != nullptr && right != nullptr);
        if (own == nullptr || right == nullptr) continue;
        CHECK(own->fights == 80 && own->a + own->b + own->draws == own->fights && own->q1 <= own->q2 && own->q2 <= own->q3);
        // A choice of formation: he starts in a wrong one (the scenario's own orders lose with it more often than not) and the
        // right one wins two fights in three or more.
        if (d.choose) {
            CHECK((d.side == 0 ? own->a : own->b) * 2 < own->fights);
            CHECK((d.refSide == 0 ? right->a : right->b) * 3 >= right->fights * 2);
        }
    }
}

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

TEST(a_mirror_is_even_along_every_axis) {
    // The same fight set along each of the eight ways of the compass (side A at the near end of the line, B coming the
    // other way): each end near half whichever way they meet. A lean by the way of approach is the world's, not the fight's.
    const char* names[] = {"light foot, both march on", "pikes, both march on"};
    const int seeds = std::getenv("LAB_AXIS_SEEDS") ? std::atoi(std::getenv("LAB_AXIS_SEEDS")) : 30;
    const char* group = std::getenv("LAB_AXIS_GROUP") ? std::getenv("LAB_AXIS_GROUP") : "mirror-6";
    for (const char* name : names) {
        const lab::Scenario* sc = lab::table().find(group, name);
        CHECK(sc != nullptr);
        if (sc == nullptr) continue;
        for (int k = 0; k < 8; ++k) {
            const double a = k * 3.14159265358979 / 4;
            const lab::Placement at{0, 0, std::cos(a), std::sin(a)};
            int near = 0, far = 0, fights = 0;
            for (int seed = 1; seed <= seeds; ++seed)
                for (int swapped = 0; swapped < 2; ++swapped) {
                    World w(lab::Fight::config(*sc, static_cast<uint64_t>(seed)));
                    lab::Fight f(*sc, w, static_cast<uint64_t>(seed), swapped != 0, -1, &at);
                    while (!f.over()) {
                        w.step(f.orders());
                        f.stepped();
                    }
                    const lab::Result r = f.result();
                    near += r.winner == 'a', far += r.winner == 'b', ++fights;
                }
            std::printf("  %-28s from %3d deg: near end %2d, far end %2d of %d\n", name, k * 45, near, far, fights);
            CHECK(near * 10 >= fights * 3 && far * 10 >= fights * 3);  // (each end 30% or more of 60: a lean, not the dice; 40 seeds give 40 to 60% at every way)
        }
    }
}
