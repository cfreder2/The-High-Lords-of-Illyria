// The war for the island is a battle the one Battle presents (game/src/battle_conquest.cpp): the player's men there,
// awake in the world and asleep in their stacks, are its squads and its selection, driven by its taps, its command bar
// and its orders as in a skirmish. A march across the island is an Order of the conquest; a fight's orders are the
// world's commands carried in Orders and applied inside the step.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>

#include "illyria/game/battle.h"
#include "illyria/game/factions.h"
#include "illyria/game/minimap.h"
#include "illyria/sim/conquest.h"
#include "conquest_orders.h"
#include "test.h"

using namespace illyria::sim;
using illyria::game::Battle;
using illyria::game::V3;

namespace {

const Continent& continent() {
    static const Continent c(20261027);
    return c;
}

// The island with the player on side 0 and the other lords at home, presented by a Battle as the page does.
struct Island {
    Conquest c;
    std::unique_ptr<Battle> b;
    illyria::game::Camera cam;
    std::vector<Conquest::Soldier> men;

    explicit Island(bool human = true) : c(continent(), 3) {
        for (uint8_t s = 0; s < 8; ++s) c.setHuman(s, human);
        c.prepareWorld();
        const Vec3 ro = c.presentedWorld()->region()->origin();
        b = std::make_unique<Battle>(1, Vec3{ro.x + Fixed::fromInt(512), ro.y + Fixed::fromInt(512), Fixed::zero()},
                                     std::shared_ptr<const Continent>(&continent(), [](const Continent*) {}));
        b->borrow(&c);
        c.onWorldStep([this] { b->beforeWorldStep(); }, [this] { b->afterWorldStep(); }, [this] { b->forgetMen(); });
        const V3 o = b->origin();
        cam.setBounds(-o.x, -o.y, Continent::kWidth - o.x, Continent::kHeight - o.y);
        cam.setViewport(1000, 700);
        cam.setHeightFn([this](float x, float y) { return b->heightAt(x, y); });
        frame();
    }
    // What the page does each frame after the steps; and before them.
    void frame() {
        c.visibleSoldiers(c.localSide(), 0, men);
        b->presentConquest(men);
    }
    void tick(int n = 1, int every = 1) {
        for (int k = 0; k < n; ++k) {
            b->flushOrders();
            c.step();
            if (k % every == 0 || k + 1 == n) frame();
        }
    }
    int squadOf(UnitType type, uint8_t owner = 0) const {
        for (size_t i = 0; i < b->squads().size(); ++i)
            if (b->squads()[i].type == type && b->squads()[i].owner == owner && b->aliveCount(b->squads()[i]) > 0) return static_cast<int>(i);
        return -1;
    }
    const Conquest::Stack* stackOfArmy(uint32_t army) const {
        for (const Conquest::Stack& s : c.stacks())
            for (const Army& a : s.armies)
                if (a.id == army) return &s;
        return nullptr;
    }
    // The ground the squad's men are on, to look at them from.
    V3 look(int squad, float distance) {
        const V3 at = b->squadCentre(b->squads()[static_cast<size_t>(squad)], false);
        cam.lookAt(at.x, at.y, distance);
        return at;
    }
};

// Whether any man of the island has been struck: the fight has begun.
bool blows(const Conquest& c) {
    for (const Conquest::Stack& s : c.stacks())
        for (const Army& a : s.armies)
            for (const Man& m : a.men)
                if (m.hp != -1) return true;
    return false;
}

}  // namespace

TEST(the_men_of_a_stack_are_the_battles_squads_with_cards_and_a_hero_level) {
    Island w;
    const int hero = w.squadOf(UnitType::Hero);
    CHECK(hero >= 0);
    if (hero < 0) return;
    const illyria::game::Squad& q = w.b->squads()[static_cast<size_t>(hero)];
    CHECK(!q.members.empty());  // (the stack rests in its capital: its man is a unit of the world all the same)
    CHECK(w.b->standing(q).level >= 1);
    CHECK(w.b->standing(q).strength >= 1);
    CHECK(w.b->controllable(q));
    // The card's other men: the stack's other army is a squad too.
    CHECK(w.squadOf(UnitType::LightInfantry) >= 0);
    // Every man is drawn in the one pass, one picture each.
    size_t mine = 0;
    for (const Conquest::Soldier& m : w.men) mine += m.owner == 0 && m.unit != nullptr;
    CHECK(mine > 0);
}

TEST(a_tap_selects_a_man_and_the_card_selects_his_squad) {
    Island w;
    const int hero = w.squadOf(UnitType::Hero);
    CHECK(hero >= 0);
    if (hero < 0) return;
    const V3 at = w.look(hero, 60.0f);
    float px = 0, py = 0;
    CHECK(w.cam.project(w.b->unitPosition(w.b->squads()[static_cast<size_t>(hero)].members.front() - 1) + V3{0, 0, 1.0f}, px, py));
    w.b->tap(w.cam, px, py, 1.0f);
    CHECK(w.b->selectionSize() == 1);
    CHECK(w.b->selectedAlive().size() == 1);
    CHECK(std::string(w.b->selectionLabel()) == unitTypeName(UnitType::Hero));
    CHECK(w.b->selectedStack() == 0);  // (until the next frame says whose stack it is)
    w.frame();
    CHECK(w.b->selectedStack() == w.b->squads()[static_cast<size_t>(hero)].stack);
    CHECK(w.b->selectedSquad() == hero);  // (a hero is the whole of his squad)
    (void)at;
    // The card: the squad of men, all selected.
    const int foot = w.squadOf(UnitType::LightInfantry);
    CHECK(foot >= 0);
    w.b->selectSquad(foot);
    CHECK(w.b->selectionSize() == static_cast<size_t>(w.b->aliveCount(w.b->squads()[static_cast<size_t>(foot)])));
    CHECK(w.b->selectedSquad() == foot);
    CHECK(w.b->selectedArmy() == w.b->squads()[static_cast<size_t>(foot)].army);
    // A box round them (the same press and box as a skirmish's) selects the men inside it.
    w.look(foot, 40.0f);
    w.b->clearSelection();
    w.b->selectInRect(w.cam, 0, 0, 1000, 700);
    CHECK(w.b->selectionSize() > 0);
    // Nothing ordered by selecting: no Order is queued, no man of the world has somewhere to go.
    w.tick(2);
    int bound = 0;
    for (const Unit& u : w.c.world()->units()) bound += u.alive() && u.hasMoveTarget;
    CHECK(bound == 0);
}

TEST(a_march_across_the_island_is_an_order_of_the_selected_squads_alone) {
    Island w;
    const int hero = w.squadOf(UnitType::Hero);
    CHECK(hero >= 0);
    if (hero < 0) return;
    const uint32_t army = w.b->squads()[static_cast<size_t>(hero)].army, stack = w.b->squads()[static_cast<size_t>(hero)].stack;
    const size_t before = w.c.findStack(stack)->armies.size();
    CHECK(before >= 2);
    w.b->selectSquad(hero);
    const V3 here = w.b->squadCentre(w.b->squads()[static_cast<size_t>(hero)], false);
    // A tap on far ground (a town across the island) is the same orderMove a skirmish's tap makes.
    // (the middle of the nearest neutral town across the way)
    V3 town = here;
    float far = 0;
    for (const Continent::City& c : continent().cities()) {
        const V3 p = V3{static_cast<float>(c.pos.x.toDouble()), static_cast<float>(c.pos.y.toDouble()), 0} - w.b->origin();
        const float d = std::hypot(p.x - here.x, p.y - here.y);
        if (d > 700.0f && (far == 0 || d < far)) far = d, town = p;
    }
    CHECK(far > 0);
    w.b->orderMove(town);
    w.tick(1);
    const Conquest::Stack* moving = w.stackOfArmy(army);
    CHECK(moving != nullptr);
    if (!moving) return;
    CHECK(!moving->path.empty());                       // it is on its way
    CHECK(moving->armies.size() == 1);                  // alone: the squad ordered, not the stack
    CHECK(moving->id != stack);                         // (split off, a stack of its own)
    const Conquest::Stack* rest = w.c.findStack(stack);
    CHECK(rest != nullptr && rest->armies.size() == before - 1 && rest->path.empty());
    // Hold stops it at the next cell it reaches.
    w.tick(120);
    w.b->selectSquad(w.squadOf(UnitType::Hero));
    w.b->stopSelected();
    w.tick(1);
    const Conquest::Stack* held = w.stackOfArmy(army);
    CHECK(held != nullptr && held->path.size() <= 1);
    w.tick(60 * 30);
    held = w.stackOfArmy(army);
    CHECK(held != nullptr && held->path.empty());
}

TEST(an_order_is_refused_for_a_stack_or_a_man_that_is_not_the_senders) {
    Island w;
    const Conquest::Stack* foe = nullptr;
    for (const Conquest::Stack& s : w.c.stacks())
        if (s.owner == 1 && !s.garrison && !s.armies.empty()) foe = &s;
    CHECK(foe != nullptr);
    if (!foe) return;
    Conquest::Order o;
    o.kind = Conquest::Order::Kind::Move;
    o.side = 0;  // (not the stack's side)
    o.stack = foe->id;
    o.a = std::min(foe->cx + 5, w.c.width() - 1);
    o.b = foe->cy;
    w.c.submit(o);
    Conquest::Order h = o;
    h.kind = Conquest::Order::Kind::Produce;
    h.a = 0;
    for (size_t i = 0; i < w.c.cities().size(); ++i)
        if (w.c.cities()[i].owner == 1) h.a = static_cast<int32_t>(i);
    h.b = 0;
    w.c.submit(h);
    const int32_t was = w.c.cities()[static_cast<size_t>(h.a)].producing;
    w.c.step();
    CHECK(w.c.findStack(foe->id)->path.empty());
    CHECK(w.c.cities()[static_cast<size_t>(h.a)].producing == was);
}

// The fight: two stacks come to blows; the player's men in it are units, and the Battle orders them with the same
// commands a skirmish's orders are, carried into the step as Orders.
TEST(the_players_men_in_a_fight_are_ordered_as_in_a_skirmish_and_stay_selected_through_it) {
    Island w;
    const Conquest::Stack* home = nullptr;
    for (const Conquest::Stack& st : w.c.stacks())
        if (st.owner == 0) home = &st;
    CHECK(home != nullptr);
    if (!home) return;
    const int32_t x = std::min(home->cx + 8, w.c.width() - 12), y = home->cy;
    const uint32_t mine = w.c.raise(0, x, y, {UnitType::Hero, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers});
    const uint32_t theirs = w.c.raise(1, x + 4, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers});
    // (neither side's lord moves them: the first marches out to meet the other)
    ConquestOrders::move(w.c, mine, x + 3, y);
    ConquestOrders::move(w.c, theirs, x + 1, y);
    int guard = 0;
    while (!blows(w.c) && guard++ < 6000) w.tick(1, 10);
    CHECK(blows(w.c));
    w.frame();
    const int heavy = w.squadOf(UnitType::HeavyInfantry);
    CHECK(heavy >= 0);
    if (heavy < 0) return;
    CHECK(!w.b->squads()[static_cast<size_t>(heavy)].members.empty());  // awake: units of the world
    const uint32_t army = w.b->squads()[static_cast<size_t>(heavy)].army;  // (squads are made afresh each frame: by army)
    w.b->selectSquad(heavy);
    const size_t picked = w.b->selectionSize();
    CHECK(picked > 0);
    CHECK(w.b->selectedAlive().size() == picked);
    // Saved as a group (keys 1-9), it is of men: recalled later, it is the men who are left.
    const int slot = w.b->saveGroup();
    CHECK(slot >= 0 && w.b->groupMen(slot).units.size() == picked);
    // The command bar's orders, as the world's commands (Hold, Scatter, a formation, As they stand).
    w.b->stopSelected();
    w.b->scatter();
    w.b->setFormation(illyria::game::Formation::Box);
    w.b->keepShape();
    w.tick(2);
    const Conquest::Stack* st = w.stackOfArmy(army);
    CHECK(st != nullptr && st->commanded);  // its men stand to the player's orders, as a skirmish's do
    CHECK(st != nullptr && st->path.empty());
    // Charge: every squad at the nearest enemy, the foot with the world's attack commands.
    w.b->chargeAll();
    w.tick(2);
    int after = 0;
    for (illyria::sim::EntityId id : w.b->selectedAlive()) {
        const Unit* u = w.c.world()->findUnit(id);
        after += u && (u->hasMoveTarget || u->targetUnit != kNoEntity);
    }
    CHECK(after > 0);  // (the foot are marched at the foe, to fight whoever they meet)
    // The fight goes on; the selection of men holds through it.
    for (int k = 0; k < 90; ++k) w.tick(30, 30);
    size_t left = 0;
    for (const illyria::game::Squad& q : w.b->squads())
        if (q.army == army) left = static_cast<size_t>(w.b->aliveCount(q));
    std::printf("  %zu of the squad's %zu men are left, %zu of them still selected\n", left, picked, w.b->selectionSize());
    CHECK(w.b->selectedAlive().size() == left);  // every man who is left is still selected
    w.b->clearSelection();
    CHECK(w.b->recallGroup(slot) == (left > 0));
    CHECK(w.b->selectedAlive().size() == left);
    // A man tapped who is not ours, with nothing selected, is looked at: view-only, grey, no order.
    w.b->clearSelection();
    w.tick(1);
    for (const Conquest::Soldier& m : w.men)
        if (m.owner != 0 && m.unitId) {
            const V3 p = w.b->unitPosition(m.unitId - 1);
            w.cam.lookAt(p.x, p.y, 50.0f);
            float px, py;
            if (!w.cam.project(p + V3{0, 0, 1.0f}, px, py)) continue;
            w.b->tap(w.cam, px, py, 1.0f);
            CHECK(w.b->inspected().kind == Battle::Inspected::Kind::Man);
            CHECK(w.b->selectionSize() == 0);
            const Battle::Glance g = w.b->glance();
            CHECK(g.any && !g.gate && g.owner != 0);
            break;
        }
}

// The same Orders over the same game give the same checksum on every machine, and a player's order to men in the
// world is one of them (it is applied inside the step, in its place, like any other).
TEST(a_fights_commands_are_orders_and_two_games_given_the_same_ones_are_one_game) {
    const auto play = [](uint64_t& sum) {
        Island w;
        const Conquest::Stack* home = nullptr;
        for (const Conquest::Stack& st : w.c.stacks())
            if (st.owner == 0) home = &st;
        const int32_t x = std::min(home->cx + 8, w.c.width() - 12), y = home->cy;
        const uint32_t mine = w.c.raise(0, x, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry});
        const uint32_t theirs = w.c.raise(1, x + 4, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry});
        ConquestOrders::move(w.c, mine, x + 3, y);
        ConquestOrders::move(w.c, theirs, x + 1, y);
        int guard = 0;
        while (!blows(w.c) && guard++ < 6000) w.c.step();
        w.frame();
        const int heavy = w.squadOf(UnitType::HeavyInfantry);
        w.b->selectSquad(heavy);
        w.b->orderMove(w.b->squadCentre(w.b->squads()[static_cast<size_t>(heavy)], false) + V3{20, 0, 0});
        w.b->flushOrders();
        for (int k = 0; k < 600; ++k) w.c.step();
        sum = w.c.checksum();
        return w.c.tick();
    };
    uint64_t a = 0, b = 0;
    CHECK(play(a) == play(b));
    CHECK(a == b);
    CHECK(a != 0);
}

// Everything shown of another side goes through the one seam of sight (Conquest::canSee), with the viewer a parameter.
// Hide sides 1 and 2 and look at the surfaces that tell: the minimap's text, the man under a finger, the fight the
// camera is taken to, the towns' holders.
namespace {
bool hides12(uint8_t viewer, uint8_t owner, float, float) { return owner == viewer || (owner != 1 && owner != 2); }

size_t linesWith(const std::string& text, const std::string& what) {
    size_t n = 0, at = 0;
    while ((at = text.find(what, at)) != std::string::npos) ++n, at += what.size();
    return n;
}
}  // namespace

TEST(a_side_hidden_from_the_viewer_is_on_no_surface_the_viewer_reads) {
    Island w;
    const std::string colour1 = [] {  // the colours the minimap writes for sides 1 and 2
        char b[8];
        const V3 c1 = illyria::game::factionColor(1);
        std::snprintf(b, sizeof b, "#%02x%02x%02x", static_cast<int>(c1.x * 255), static_cast<int>(c1.y * 255), static_cast<int>(c1.z * 255));
        return std::string(b);
    }();
    const std::string seen = illyria::game::minimapText(w.c, 0);
    const size_t before = linesWith(seen, "|" + colour1 + "|");
    CHECK(before > 0);  // (its capital, its men)
    w.c.setSight(hides12);
    const std::string hidden = illyria::game::minimapText(w.c, 0);
    CHECK(linesWith(hidden, "|" + colour1 + "|") == 0);
    // The towns held by sides 1 and 2 are nobody's to the viewer; its own are its own.
    for (size_t i = 0; i < w.c.cities().size(); ++i) {
        const uint8_t owner = w.c.cities()[i].owner;
        if (owner == 1 || owner == 2) CHECK(w.c.knownOwner(0, static_cast<int32_t>(i)) == Conquest::kNeutral);
        if (owner == 0) CHECK(w.c.knownOwner(0, static_cast<int32_t>(i)) == 0);
        if (owner == 1) CHECK(w.c.knownOwner(1, static_cast<int32_t>(i)) == 1);  // (a side sees its own)
    }
    // Nobody of side 1 or 2 is picked under a finger (the Battle presents the conquest and asks it).
    w.frame();
    bool tried = false;
    for (const Conquest::Soldier& m : w.men) CHECK(m.owner != 1 && m.owner != 2);
    w.c.setSight({});
    w.frame();
    for (const Conquest::Soldier& m : w.men) {
        if (m.owner != 1 || !m.unitId) continue;
        const V3 p = w.b->unitPosition(m.unitId - 1);
        w.cam.lookAt(p.x, p.y, 40.0f);
        float px, py;
        if (!w.cam.project(p + V3{0, 0, 1.0f}, px, py)) continue;
        CHECK(w.b->manAt(w.cam, px, py, 20.0f).kind == Battle::ManPick::Kind::Unit);
        w.c.setSight(hides12);
        w.frame();
        CHECK(w.b->manAt(w.cam, px, py, 20.0f).kind == Battle::ManPick::Kind::None);
        tried = true;
        break;
    }
    CHECK(tried);
}

// The lords at war for twenty days (the computer lords alone): fights go on all over the island, men are put in the world
// and taken out of it by the thousand, and a man's place in the world is his id less one all the while (a Battle, the
// renderer and Voice keep what they keep by it). The world holds as many places as the most men it ever held at once, not
// as many as men have come; a place given to another man comes to the Battle with nothing of the one who stood there; and
// nothing indexes out of the list (run under ASan and the library's hardening: tools/ or the build notes say how).
TEST(twenty_days_of_war_keep_the_worlds_places_bounded_and_a_reused_place_has_no_past) {
    Island isl(false);
    const World& w = *isl.c.presentedWorld();
    size_t peakPresent = 0, reused = 0, shown = 0;
    std::vector<uint32_t> gen;
    // The most men the world held at once is found at every point a step puts men in or takes them out (before and after the
    // world's own step as well as after the conquest's), not once a conquest step: a man put in and another taken out within one
    // conquest step (a stack seated or a place given up) would leave a once-a-step sample a man short of the world's real peak.
    const auto sample = [&] {
        size_t present = 0;
        for (const Unit& u : w.units()) present += u.present();
        peakPresent = std::max(peakPresent, present);
    };
    isl.c.onWorldStep([&] { sample(); isl.b->beforeWorldStep(); }, [&] { isl.b->afterWorldStep(); sample(); }, [&] { isl.b->forgetMen(); });
    for (int t = 0; t < 20 * Conquest::kTicksPerDay; ++t) {
        sample();
        isl.c.step();
        if (t % 60 == 0) isl.frame();
        const auto& units = w.units();
        sample();
        if (gen.size() < units.size()) gen.resize(units.size(), 0);
        for (size_t i = 0; i < units.size(); ++i) {
            const uint32_t g = w.generation(units[i].id);
            if (g == gen[i]) continue;
            gen[i] = g;
            if (g < 2 || !units[i].alive()) continue;  // (a place given to another man, and he is a man yet)
            ++reused;
            // What the Battle keeps by place is as for a man new to it: nothing before this tick (he may strike, or be struck,
            // the tick he comes, if he wakes beside a foe), and nobody has him selected.
            const auto fresh = [&](uint32_t tick) { return tick == UINT32_MAX || tick + 1 >= w.tick(); };
            CHECK(fresh(isl.b->deathTick(i)) && fresh(isl.b->attackTick(i)) && fresh(isl.b->hitTick(i)));
            CHECK(!isl.b->isSelected(units[i].id));
        }
        shown += isl.b->squads().size() > 0;
    }
    std::printf("  twenty days: %zu places for at most %zu men at once; %zu places given to another man\n", w.units().size(), peakPresent, reused);
    CHECK(peakPresent > 0 && reused > 0 && shown > 0);  // there were fights, and places were reused
    CHECK(w.units().size() == peakPresent);              // (a place is made only when none is empty)
    CHECK(w.units().size() < 6000);  // (the island starts with about 2,000 men: the walled towns' garrisons are one for their walls)
}

// A group is a list of men, and in the conquest a unit id is a place in the world that men come to and leave as fights begin
// and end: a group of unit ids would name whoever stands there. A conquest's group is of man ids, found again among the men
// awake and asleep, so the keys serve a conquest as a skirmish.
TEST(a_conquests_fight_is_told_on_the_squads_cards) {
    // A fight of a Conquest ends nothing and no sheet follows it (the owner: what is on the field says how it went). What
    // each squad did is on its card (Battle::standing).
    Island isl;
    Conquest& c = isl.c;
    const Conquest::Stack* home = nullptr;
    for (const Conquest::Stack& st : c.stacks())
        if (st.owner == 0) home = &st;
    CHECK(home != nullptr);
    if (!home) return;
    const int32_t x = std::min(home->cx + 8, c.width() - 12), y = home->cy;
    const uint32_t mine = c.raise(0, x, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers, UnitType::Archers});
    const uint32_t theirs = c.raise(1, x + 4, y, {UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::HeavyInfantry, UnitType::Archers});
    // Each host is sent at the other until blood enough is spilt (nobody moves but by these orders).
    const auto dead = [&] {
        int n = 0;
        for (const uint32_t id : {mine, theirs}) {
            const Conquest::Stack* s = c.findStack(id);
            if (!s) return 24;
            for (const Army& a : s->armies) n += a.fullStrength - a.soldiers;
        }
        return n;
    };
    int guard = 0;
    while (dead() < 6 && guard++ < 400) {
        const Conquest::Stack* ms = c.findStack(mine);
        const Conquest::Stack* ts = c.findStack(theirs);
        if (!ms || !ts) break;
        if (guard % 10 == 1) {
            ConquestOrders::move(c, mine, ts->cx, ts->cy);
            ConquestOrders::move(c, theirs, ms->cx, ms->cy);
        }
        isl.tick(30, 30);
    }
    for (int k = 0; k < 10; ++k) isl.tick(30, 30);
    CHECK(dead() >= 6 && isl.b->outcome() == 0);  // (the war goes on)
    int fought = 0;
    if (const Conquest::Stack* s = c.findStack(mine))
        for (const Army& a : s->armies) {
            fought += a.battles >= 1;
            for (const illyria::game::Squad& q : isl.b->squads())
                if (q.army == a.id) CHECK(isl.b->standing(q).battles == a.battles && isl.b->standing(q).kills == a.kills);
        }
    CHECK(fought >= 1 || !c.findStack(mine));
}

// Out of a conquest with men selected (the menu's next game, review 6's crash): the field's own world has none of the
// conquest's units, so nothing the Battle holds by unit id may outlive the borrowing, and the side is set on what is left.
TEST(leaving_a_conquest_with_men_selected_holds_no_unit_of_its_world) {
    Island w;
    const int foot = w.squadOf(UnitType::LightInfantry);
    CHECK(foot >= 0);
    if (foot < 0) return;
    w.b->selectSquad(foot);
    CHECK(w.b->selectionSize() > 0);
    CHECK(w.b->holdsOnlyItsUnits());
    w.b->borrow(nullptr);  // (stopPlaying: read the conquest's ids in the field's empty world, and fell over)
    CHECK(!w.b->borrowing());
    CHECK(w.b->selectionSize() == 0);
    CHECK(w.b->squads().empty());
    CHECK(w.b->holdsOnlyItsUnits());
    CHECK(w.b->groupSize(0) == 0);
}

// The conquest's world cleared under a selection (a save settles every man and seats him again, Conquest::reseatAll):
// until the frame presents the men again the Battle holds none of the ids of the world that was, and then the same men
// are selected as before.
TEST(a_cleared_conquest_world_leaves_no_unit_id_and_the_selection_comes_back_by_man) {
    Island w;
    const int foot = w.squadOf(UnitType::LightInfantry);
    CHECK(foot >= 0);
    if (foot < 0) return;
    w.b->selectSquad(foot);
    const size_t n = w.b->selectionSize();
    CHECK(n > 0);
    (void)w.c.save();  // (the world is cleared and the men seated again: forgetMen)
    CHECK(w.b->selectionSize() == 0);
    CHECK(w.b->squads().empty());
    CHECK(w.b->holdsOnlyItsUnits());
    w.frame();
    CHECK(w.b->selectionSize() == n);
    CHECK(w.b->holdsOnlyItsUnits());
}

// In the Campaign as in a siege: a catapult before a town of the Darkness, its doors clicked with the right button, quickly or
// slowly or with Shift for a route, batters them.
TEST(a_catapult_told_to_batter_a_towns_gate_in_the_campaign_does) {
    for (int how = 0; how < 3; ++how) {
        Island w;
        const int hero = w.squadOf(UnitType::Hero);
        const uint32_t stack = w.b->squads()[static_cast<size_t>(hero)].stack;
        ConquestOrders::join(w.c, stack, UnitType::Catapult);
        const World& world = *w.c.presentedWorld();
        int gate = -1;
        for (size_t i = 0; i < world.gates().size() && gate < 0; ++i) {
            const Gate& g = world.region()->gates()[i];
            const Vec3 at = (g.a + g.b) * Fixed::fromRatio(1, 2) + g.out * Fixed::fromInt(75);
            if (world.gates()[i].holder != 0 && !world.gates()[i].broken() && world.standable(at) && world.reaches(at, (g.a + g.b) * Fixed::fromRatio(1, 2) + g.out * Fixed::fromInt(6), Gait::Wheeled)) gate = static_cast<int>(i);
        }
        CHECK(gate >= 0);
        const Gate& g = world.region()->gates()[static_cast<size_t>(gate)];
        const Vec3 o = ConquestOrders::origin(w.c), from = (g.a + g.b) * Fixed::fromRatio(1, 2) + g.out * Fixed::fromInt(75) + o;
        ConquestOrders::standAt(w.c, stack, static_cast<int32_t>(from.x.toDouble() * 1000), static_cast<int32_t>(from.y.toDouble() * 1000));
        w.tick(3);
        const int train = w.squadOf(UnitType::Catapult);
        CHECK(train >= 0);
        if (train < 0 || gate < 0) return;
        const Gate& d = w.b->region().gates()[static_cast<size_t>(gate)];
        V3 mid = illyria::game::toV3(d.a + d.b) * 0.5f;
        w.cam.lookAt(mid.x, mid.y, 70);
        w.cam.rotate(std::atan2(static_cast<float>(-d.out.y.toDouble()), static_cast<float>(-d.out.x.toDouble())) - w.cam.yaw());
        mid.z = (mid.z + static_cast<float>(d.top.toDouble())) * 0.5f;
        float px = 0, py = 0;
        CHECK(w.cam.project(mid, px, py));
        w.b->setMouseScheme(true);
        w.b->selectSquad(train);
        const int before = world.gates()[static_cast<size_t>(gate)].hp;
        if (how == 1) {
            CHECK(w.b->pressBegin(w.cam, px, py, 1.0f, false));
            w.b->pressEnd(w.cam, px, py, false);
        } else {
            if (how == 2) w.b->setPlanning(true);
            w.b->orderTap(w.cam, px, py, 1.0f, how == 2);
            if (how == 2) w.b->releasePlan();
        }
        w.tick(30 * 30, 30);
        std::printf("  %s: the gate from %d to %d in 30 s\n", how == 0 ? "a click" : how == 1 ? "held" : "with Shift", before, world.gates()[static_cast<size_t>(gate)].hp);
        CHECK(world.gates()[static_cast<size_t>(gate)].hp < before);
    }
}
