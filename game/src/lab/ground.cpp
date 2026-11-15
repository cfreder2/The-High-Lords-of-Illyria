// The tactics lab's ground and triangle groups (lab.h; docs/BALANCE.md, "Ground and the triangle"): small battles that ask
// whether the land and the arms matter.
//   fast-ranged   riders at bowmen in the open, by their number; the same bowmen with pikes or closed foot posted by them
//   braced        riders head on at foot that stands for them, and at foot that does not
//   ranged-foot   bowmen against foot coming on over open ground, by the range and the count
//   shield-wall   men brought up to bowmen behind shields, without them, in loose order; the wall shot from its flank
//   loose-order   what loose order is for: the crossing under arrows, the melee after, and loose-then-closed
//   high-ground   foot against foot on a slope, by its steepness; bowmen above and below
//   woods         the same fights among trees: bowmen, foot and horse
//   soft-ground   mud, swamp and shallows in front of a line that holds the firm ground
//   slopes        riders and fliers at men on a slope against the same on the level; foot climbing at bowmen
//   scale-24      the decisive ones again at 24 a side
// The ground of every scenario is data (sim::MadeGround: boxes of wood, mud or water and slopes, in metres from the middle
// of the fight), built by sim::makeGround: whoever starts the scenario builds the same ground from the same description.
#include <memory>
#include <string>
#include <vector>

#include "illyria/game/lab.h"
#include "illyria/sim/made_ground.h"

namespace illyria::game::lab {

namespace {

using T = sim::UnitType;
using G = sim::Ground;
using Made = sim::MadeGround;

// One scenario of these groups, as data.
struct Piece {
    std::string name, shows, note, expect;
    SideSpec a, b;
    double apart = 60;
    int secs = 120;
    Made ground;       // flat grass when empty
    double middle = 0; // where the middle between the two lines lies along the ground's x (metres from the ground's middle)
};

Scenario scenarioOf(const Piece& p) {
    Scenario s;
    s.name = p.name, s.shows = p.shows, s.note = p.note, s.expect = p.expect;
    s.a = p.a, s.b = p.b, s.apart = p.apart, s.secs = p.secs;
    s.ground = p.ground, s.middle = p.middle;  // (the ground is data on the scenario: lab.h)
    return s;
}

// The ground, in a word each.
Made wood(int x0, int x1) { return {{{G::Forest, x0, x1}}, {}}; }
Made soft(G g, int x0, int x1) { return {{{g, x0, x1}}, {}}; }
Made slope(int x0, int x1, int per1000) { return {{}, {{x0, x1, per1000}}}; }
constexpr int kAll = 160;  // (to the ground's edge)

// The sides. Bowmen stand in their loose line and shoot what comes; foot march on in their own formation; riders are
// ordered at the foe (an attack click) and go in at the gallop.
SideSpec bows(int n = 6, Step order = stand(), const std::string& label = "") {
    return side(label.empty() ? std::to_string(n) + " bowmen" : label, {squad(T::Archers, n, Formation::Loose, 0, 0, {order})});
}
SideSpec foot(T t, int n, const char* word, Formation f, Step order = marchOn()) {
    return side(std::to_string(n) + " " + word, {squad(t, n, f, 0, 0, {order})});
}
SideSpec horse(T t, int n, const char* word) { return side(std::to_string(n) + " " + word, {squad(t, n, Formation::Wedge, 0, 0, {attack()})}); }
// Bowmen with a guard of three: posted 5 m in front of their middle (a march of 2 m ends there: posted), or beside their end.
SideSpec guarded(T guard, const char* word, bool front) {
    SideSpec s = bows();
    s.label = std::string("6 bowmen, 3 ") + word + (front ? " in front" : " beside");
    s.squads.push_back(front ? squad(guard, 3, Formation::Line, 0, 3, {advance(0, 5)}) : squad(guard, 3, Formation::Line, 9, -2, {advance(9, 0)}));
    return s;
}

std::vector<Piece> fastRanged() {
    std::vector<Piece> v;
    const auto riders = [&](T t, int n, const char* word, const char* shows, const char* expect) {
        Piece p;
        p.name = std::to_string(n) + " " + word + " at 6 bowmen";
        p.shows = shows, p.expect = expect;
        p.note = "Open level ground, 60 m. The riders are ordered at the bowmen; the bowmen stand in loose order and shoot.";
        p.a = horse(t, n, word), p.b = bows();
        v.push_back(p);
    };
    riders(T::LightCavalry, 2, "light horse", "Two riders cost bowmen dear.", "");
    riders(T::LightCavalry, 3, "light horse", "Three riders beat six bowmen.", "a>=70");
    riders(T::LightCavalry, 6, "light horse", "Horse rides bowmen down.", "a>=70");
    riders(T::WolfRiders, 2, "wolf riders", "Two wolf riders cost bowmen dear.", "");
    riders(T::WolfRiders, 6, "wolf riders", "Wolf riders ride bowmen down.", "a>=70");
    riders(T::HeavyCavalry, 2, "heavy horse", "Two knights are enough.", "a>=70");
    riders(T::Hyena, 6, "hyena-folk", "Hyena-folk run bowmen down.", "a>=70");
    const auto guard = [&](int n, T g, const char* word, bool front, const char* shows, const char* expect) {
        Piece p;
        p.name = std::to_string(n) + " light horse at 6 bowmen, 3 " + word + (front ? " in front" : " beside");
        p.shows = shows, p.expect = expect;
        p.note = std::string("The same bowmen with three ") + word + (front ? " posted 5 m before their middle." : " posted beside one end of their line.") +
                 " The riders are ordered at the bowmen.";
        p.a = horse(T::LightCavalry, n, "light horse"), p.b = guarded(g, word, front);
        v.push_back(p);
    };
    guard(3, T::Pikemen, "pikes", true, "Pikes in front stop the riders.", "b>=70");
    guard(6, T::Pikemen, "pikes", true, "Pikes in front stop the riders.", "b>=70");
    guard(3, T::Pikemen, "pikes", false, "Pikes beside guard one end only.", "");
    guard(6, T::Pikemen, "pikes", false, "Pikes beside guard one end only.", "");
    guard(3, T::HeavyInfantry, "heavy foot", true, "Closed foot in front: half a guard.", "");
    guard(6, T::HeavyInfantry, "heavy foot", true, "Three foot cannot guard against six.", "");
    return v;
}

std::vector<Piece> braced() {
    std::vector<Piece> v;
    const auto add = [&](T t, int n, const char* word, Formation f, Step order, const char* what, const char* shows, const char* expect) {
        Piece p;
        p.name = std::string("6 light horse at ") + std::to_string(n) + " " + word + ", " + what;
        p.shows = shows, p.expect = expect;
        p.note = "Open level ground, 60 m, the riders ordered straight at them.";
        p.a = horse(T::LightCavalry, 6, "light horse"), p.b = foot(t, n, word, f, order);
        v.push_back(p);
    };
    add(T::Pikemen, 6, "pikes", Formation::Line, hold(), "standing", "Braced pikes kill horse.", "b>=70");
    add(T::Pikemen, 10, "pikes", Formation::DoubleLine, hold(), "standing (equal gold)", "Braced pikes kill horse.", "b>=70");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine, hold(), "standing closed", "Closed foot standing stops horse.", "b>=70");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::Line, hold(), "standing in one rank", "One rank is ridden through.", "");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::Box, hold(), "standing in a square", "A square has no flank.", "b>=70");
    add(T::HeavyInfantry, 10, "heavy foot", Formation::DoubleLine, hold(), "standing closed (equal gold)", "Closed foot standing stops horse.", "b>=70");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::Loose, hold(), "in loose order", "Horse rides through loose order.", "a>=70");
    add(T::LightInfantry, 6, "light foot", Formation::DoubleLine, marchOn(), "marching", "Horse rides down marching foot.", "a>=70");
    add(T::LightInfantry, 10, "light foot", Formation::DoubleLine, hold(), "standing closed (equal gold)", "Closed light foot stops horse.", "b>=70");
    return v;
}

std::vector<Piece> rangedFoot() {
    std::vector<Piece> v;
    const auto add = [&](T t, int n, const char* word, Formation f, double apart, const char* extra, const char* shows, const char* expect) {
        Piece p;
        p.name = std::to_string(n) + " " + word + " at 6 bowmen, " + std::to_string(static_cast<int>(apart)) + " m" + extra;
        p.shows = shows, p.expect = expect;
        p.note = "Open level ground. The foot march on the bowmen in their own formation; the bowmen shoot, and fall back before foot no quicker than they are.";
        p.a = foot(t, n, word, f), p.b = bows();
        p.apart = apart;
        v.push_back(p);
    };
    add(T::LightInfantry, 6, "light foot", Formation::DoubleLine, 60, "", "Bowmen shoot down foot in the open.", "b>=70");
    add(T::LightInfantry, 6, "light foot", Formation::DoubleLine, 90, "", "Bowmen shoot down foot in the open.", "b>=70");
    add(T::LightInfantry, 6, "light foot", Formation::DoubleLine, 30, "", "From 30 m the foot get there.", "a>=60");
    add(T::LightInfantry, 6, "light foot", Formation::Loose, 60, ", loose order", "Loose order crosses a bowshot.", "a>=70");
    add(T::LightInfantry, 8, "light foot", Formation::DoubleLine, 60, "", "Four foot to three bowmen: even.", "");
    add(T::LightInfantry, 10, "light foot", Formation::DoubleLine, 60, "", "Five foot to three bowmen.", "a>=70");
    add(T::LightInfantry, 13, "light foot", Formation::DoubleLine, 60, " (equal gold)", "Twice their number runs bowmen down.", "a>=70");
    add(T::Pikemen, 6, "pikes", Formation::DoubleLine, 60, "", "Pikes have no shields.", "b>=70");
    add(T::Pikemen, 6, "pikes", Formation::DoubleLine, 30, "", "Pikes have no shields.", "b>=70");
    add(T::Pikemen, 10, "pikes", Formation::DoubleLine, 60, " (equal gold)", "Bowmen beat pikes at equal gold.", "b>=65");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine, 60, "", "A shield wall walks through arrows.", "a>=70");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine, 30, "", "A shield wall drives bowmen off.", "a>=65");
    add(T::HeavyInfantry, 6, "heavy foot", Formation::Loose, 60, ", loose order", "Shields unlocked: the arrows tell.", "");
    add(T::HeavyInfantry, 11, "heavy foot", Formation::DoubleLine, 60, " (equal gold)", "A shield wall drives bowmen off.", "a>=70");
    add(T::Berserker, 6, "berserkers", Formation::Loose, 60, "", "Fast foot run bowmen down.", "a>=70");
    return v;
}

// The shield wall. Side A is brought 48 m toward the bowmen (a forced march: deaf to them) and the fight ends as it arrives:
// the row is the men still standing of those who set out.
std::vector<Piece> shieldWall() {
    std::vector<Piece> v;
    const Step up = advance(0, 48, 0, Step::When::Start, 0, true), upBehind = advance(0, 44, 0, Step::When::Start, 0, true);
    const auto add = [&](const char* name, const char* shows, const char* note, SideSpec a, SideSpec b = bows(8, hold())) {
        Piece p;
        p.name = name, p.shows = shows, p.note = note;
        p.a = std::move(a), p.b = std::move(b);
        p.secs = 30;
        v.push_back(p);
    };
    // (The men brought up are six bowmen in a box: a box walks at the pace of a closed line of heavy foot.)
    add("6 bowmen walk up, no shields", "No shields: few arrive.", "Six bowmen walk 48 m at eight bowmen who stand and shoot. Nobody in front of them.",
        side("6 bowmen, no shields", {squad(T::Archers, 6, Formation::Box, 0, 0, {up})}));
    add("6 bowmen behind 6 shields, closed", "Shields in front: all arrive.", "The same six behind six heavy foot in a closed line, shields to the bowmen.",
        side("6 shields closed, 6 bowmen behind", {squad(T::HeavyInfantry, 6, Formation::Line, 0, 0, {up}), squad(T::Archers, 6, Formation::Box, 0, -4, {upBehind})}));
    add("6 bowmen behind 6 shields, loose", "Loose shields in front.", "The same six behind six heavy foot in loose order.",
        side("6 shields loose, 6 bowmen behind", {squad(T::HeavyInfantry, 6, Formation::Loose, 0, 0, {up}), squad(T::Archers, 6, Formation::Box, 0, -5, {upBehind})}));
    add("6 bowmen in front of 6 shields", "Shields behind shelter nobody.", "The same twelve, the bowmen leading.",
        side("6 bowmen in front, 6 shields behind", {squad(T::Archers, 6, Formation::Box, 0, 0, {up}), squad(T::HeavyInfantry, 6, Formation::Line, 0, -5, {upBehind})}));
    add("6 heavy foot, closed", "Locked shields turn arrows.", "Six heavy foot in a closed line walk 48 m at eight bowmen.",
        side("6 heavy foot closed", {squad(T::HeavyInfantry, 6, Formation::Line, 0, 0, {up})}));
    add("6 heavy foot, loose", "Loose order spares half.", "The same six in loose order.", side("6 heavy foot loose", {squad(T::HeavyInfantry, 6, Formation::Loose, 0, 0, {up})}));
    add("6 light foot, closed", "Bucklers do not lock.", "Six light foot in a closed line: their small shields make no wall.",
        side("6 light foot closed", {squad(T::LightInfantry, 6, Formation::Line, 0, 0, {up})}));
    add("6 pikes, closed", "No shields at all.", "Six pikemen in a closed line.", side("6 pikes closed", {squad(T::Pikemen, 6, Formation::Line, 0, 0, {up})}));
    const SideSpec many = side("16 bowmen", {squad(T::Archers, 16, Formation::Loose, 0, 0, {hold()})});
    add("6 heavy foot, closed, 16 bowmen", "Twice the arrows, the wall holds.", "Six heavy foot in a closed line walk 48 m at sixteen bowmen.",
        side("6 heavy foot closed", {squad(T::HeavyInfantry, 6, Formation::Line, 0, 0, {up})}), many);
    add("6 heavy foot, loose, 16 bowmen", "Twice the arrows, loose order.", "The same six in loose order.",
        side("6 heavy foot loose", {squad(T::HeavyInfantry, 6, Formation::Loose, 0, 0, {up})}), many);
    // (The bowmen on the flank: 25 m to one side of the line of march, half way along it, facing it.)
    const SideSpec flank = side("8 bowmen on the flank", {squad(T::Archers, 8, Formation::Loose, 25, 30, {hold()}, 90)});
    add("6 heavy foot, closed, shot from the flank", "No wall against the flank.", "Six heavy foot in a closed line walk 48 m past eight bowmen 25 m off their flank.",
        side("6 heavy foot closed", {squad(T::HeavyInfantry, 6, Formation::Line, 0, 0, {up})}), flank);
    add("6 heavy foot, loose, shot from the flank", "Loose order, shot from the flank.", "The same six in loose order.",
        side("6 heavy foot loose", {squad(T::HeavyInfantry, 6, Formation::Loose, 0, 0, {up})}), flank);
    return v;
}

// Loose order's purpose: crossing a bowshot. The crossing alone (men standing of those who set out, as the shield wall's
// group counts them), the melee after it alone, and the whole of it: loose all the way, closed all the way, loose to
// cross and closed up before contact.
std::vector<Piece> looseOrder() {
    std::vector<Piece> v;
    const Step up = advance(0, 48, 0, Step::When::Start, 0, true);
    struct Kind {
        T type;
        const char* word;
    };
    const Kind kinds[] = {{T::LightInfantry, "light foot"}, {T::Pikemen, "pikes"}, {T::HeavyInfantry, "heavy foot"}, {T::Warrior, "warriors"}, {T::Berserker, "berserkers"}};
    for (const Kind& k : kinds)
        for (int loose = 0; loose < 2; ++loose) {
            Piece p;
            p.name = std::string("crossing: 6 ") + k.word + (loose ? ", loose" : ", closed");
            p.shows = loose ? "Loose order crosses a bowshot." : "Closed ranks under arrows.";
            p.note = std::string("Six ") + k.word + " walk 48 m at eight bowmen who stand and shoot, in " + (loose ? "loose order" : "a closed line") +
                     "; the fight ends as they arrive. The row is the men standing of those who set out.";
            p.a = side(std::string("6 ") + k.word + (loose ? " loose" : " closed"), {squad(k.type, 6, loose ? Formation::Loose : Formation::Line, 0, 0, {up})});
            p.b = bows(8, hold());
            // (The fight ends as they arrive: 48 m at their pace, a closed line at nine tenths of it.)
            p.secs = static_cast<int>(48.0 / (sim::unitStats(k.type).moveSpeed.toDouble() * (loose ? 1.0 : 0.9))) + 1;
            v.push_back(p);
        }
    for (const Kind& k : kinds) {
        if (k.type == T::Berserker || k.type == T::Warrior) continue;
        Piece p;
        p.name = std::string("melee: 6 ") + k.word + " loose v 6 closed";
        p.shows = "Loose order loses the melee.", p.expect = k.type == T::Pikemen ? "" : "b>=65";
        p.note = "No bowmen: six in loose order and six of the same in two closed ranks march on each other from 30 m.";
        p.a = foot(k.type, 6, (std::string(k.word) + " loose").c_str(), Formation::Loose), p.b = foot(k.type, 6, (std::string(k.word) + " closed").c_str(), Formation::DoubleLine);
        p.apart = 30;
        v.push_back(p);
    }
    // The whole of it: twelve foot must cross 60 m to six bowmen with six foot of the same kind standing 6 m behind them.
    const auto whole = [&](T t, const char* word, int how, const char* shows) {
        Piece p;
        const char* hows[] = {"closed all the way", "loose all the way", "loose, then closed up"};
        p.name = std::string("12 ") + word + " at 6 bowmen and 6 " + word + ", " + hows[how];
        p.shows = shows;
        p.note = std::string("Twelve ") + word + " cross 60 m at six bowmen who have six " + word + " standing in two ranks 6 m behind them: " +
                 (how == 0 ? "in two closed ranks all the way." : how == 1 ? "in loose order all the way." : "in loose order for 40 m, then closing up into two ranks as they go in.");
        SquadSpec a = squad(t, 12, how == 0 ? Formation::DoubleLine : Formation::Loose, 0, 0, {});
        if (how == 2) {
            a.steps.push_back(advance(0, 40));
            Step close = marchOn();
            close.when = Step::When::Done, close.keepFormation = false, close.form = Formation::DoubleLine;
            a.steps.push_back(close);
        } else {
            a.steps.push_back(marchOn());
        }
        p.a = side(std::string("12 ") + word + ", " + hows[how], {a});
        p.b = side(std::string("6 bowmen, 6 ") + word, {squad(T::Archers, 6, Formation::Loose, 0, 0, {stand()}), squad(t, 6, Formation::DoubleLine, 0, -6, {stand()})});
        v.push_back(p);
    };
    whole(T::LightInfantry, "light foot", 0, "Closed ranks: shot down crossing.");
    whole(T::LightInfantry, "light foot", 1, "Loose all the way: weak in the melee.");
    whole(T::LightInfantry, "light foot", 2, "Loose to cross, closed to fight.");
    whole(T::HeavyInfantry, "heavy foot", 0, "Shields locked all the way.");
    whole(T::HeavyInfantry, "heavy foot", 1, "Loose all the way: weak in the melee.");
    whole(T::HeavyInfantry, "heavy foot", 2, "Loose to cross, closed to fight.");
    whole(T::Pikemen, "pikes", 0, "Closed ranks: shot down crossing.");
    whole(T::Pikemen, "pikes", 1, "Loose all the way: weak in the melee.");
    whole(T::Pikemen, "pikes", 2, "Loose to cross, closed to fight.");
    return v;
}

std::vector<Piece> highGround() {
    std::vector<Piece> v;
    // The slope rises toward side B from 24 m short of the middle to 24 m past it. B holds half way up it; A comes at it.
    const auto hill = [&](T t, const char* word, int oneIn, const char* shows, const char* expect) {
        Piece p;
        p.name = oneIn == 0 ? std::string("6 ") + word + " attack 6 posted, level" : std::string("6 ") + word + " attack 6 up a 1 in " + std::to_string(oneIn) + " slope";
        p.shows = shows, p.expect = expect;
        p.note = "Six march on six of the same posted on their ground (they meet what comes within 20 m of it). The slope, where there is one, rises toward them.";
        p.a = foot(t, 6, (std::string(word) + (oneIn ? " below" : " attacking")).c_str(), Formation::DoubleLine);
        p.b = side(std::string("6 ") + word + (oneIn ? " above" : " posted"), {squad(t, 6, Formation::DoubleLine, 0, -2, {advance(0, 0)})});
        p.apart = 26, p.middle = -1;
        if (oneIn) p.ground = slope(-24, 24, 1000 / oneIn);
        v.push_back(p);
    };
    hill(T::LightInfantry, "light foot", 0, "Level: the posted line holds.", "");
    hill(T::LightInfantry, "light foot", 50, "A slope too slight to matter.", "");
    hill(T::LightInfantry, "light foot", 25, "A slope too slight to matter.", "");
    hill(T::LightInfantry, "light foot", 12, "A gentle slope evens it.", "");
    hill(T::LightInfantry, "light foot", 8, "The high ground wins.", "b>=70");
    hill(T::LightInfantry, "light foot", 5, "The high ground wins.", "b>=70");
    hill(T::HeavyInfantry, "heavy foot", 8, "The high ground wins.", "b>=70");
    {
        Piece p;
        p.name = "6 light foot meet 6 coming down a 1 in 8 slope";
        p.shows = "Coming down the slope wins too.", p.expect = "b>=70";
        p.note = "Both march on the other and meet on the slope.";
        p.a = foot(T::LightInfantry, 6, "light foot below", Formation::DoubleLine), p.b = foot(T::LightInfantry, 6, "light foot above", Formation::DoubleLine);
        p.apart = 26, p.middle = -1, p.ground = slope(-24, 24, 125);
        v.push_back(p);
    }
    const auto duel = [&](const char* name, const char* shows, const char* expect, double apart, int per1000) {
        Piece p;
        p.name = name, p.shows = shows, p.expect = expect;
        p.note = "Bowmen stand and shoot at bowmen; neither moves.";
        p.a = bows(6, hold(), per1000 ? "6 bowmen below" : "6 bowmen"), p.b = bows(6, hold(), per1000 ? "6 bowmen above" : "6 bowmen");
        p.apart = apart, p.secs = 240;
        if (per1000) p.ground = slope(-24, 24, per1000);
        v.push_back(p);
    };
    duel("6 bowmen v 6 bowmen, level, 50 m", "Bowmen on a level: even.", "even", 50, 0);
    duel("6 bowmen v 6 bowmen 6 m above, 50 m", "From above the bow outranges.", "b>=70", 50, 125);
    duel("6 bowmen v 6 bowmen 3 m above, 40 m", "Three metres up, inside both reaches.", "", 40, 62);
    const auto up = [&](T t, const char* word, const char* shows, const char* expect) {
        Piece p;
        p.name = std::string("6 ") + word + " at 6 bowmen up a 1 in 8 slope, 60 m";
        p.shows = shows, p.expect = expect;
        p.note = "The foot march 60 m up the slope at bowmen at its top.";
        p.a = foot(t, 6, word, Formation::DoubleLine), p.b = bows(6, stand(), "6 bowmen above");
        p.ground = slope(-30, 30, 125);
        v.push_back(p);
    };
    up(T::LightInfantry, "light foot", "Uphill at bowmen: worse.", "b>=70");
    up(T::HeavyInfantry, "heavy foot", "The wall climbs to them.", "");
    return v;
}

// Slopes and those they do not hinder: riders and fliers at men on a 1 in 8 slope against the same on the level; and foot
// climbing at bowmen, for what the climb costs in time under arrows.
std::vector<Piece> slopes() {
    std::vector<Piece> v;
    // The slope rises toward side B for 60 m; B stands at its top, A starts at its foot, 60 m off.
    const auto ride = [&](SideSpec a, SideSpec b, const char* what, bool hill, const char* shows, const char* expect) {
        Piece p;
        p.name = a.label + " at " + what + (hill ? ", up a 1 in 8 slope" : ", level");
        p.shows = shows, p.expect = expect;
        p.note = hill ? "The riders start at the foot of a 1 in 8 slope 60 m long and are ordered at the men at its top." : "Open level ground, 60 m: the same fight with no slope.";
        p.a = std::move(a), p.b = std::move(b);
        if (hill) p.ground = slope(-30, 30, 125);
        v.push_back(p);
    };
    for (int hill = 0; hill < 2; ++hill) {
        ride(horse(T::LightCavalry, 6, "light horse"), bows(), "6 bowmen", hill, hill ? "Horse takes a hill from bowmen." : "Horse rides bowmen down.", "a>=70");
        ride(horse(T::LightCavalry, 3, "light horse"), bows(), "6 bowmen", hill, hill ? "Three riders, up a hill." : "Three riders beat six bowmen.", "");
        ride(horse(T::LightCavalry, 6, "light horse"), foot(T::LightInfantry, 6, "light foot, loose", Formation::Loose, hold()), "6 light foot in loose order", hill,
             hill ? "Horse takes a hill from loose foot." : "Horse rides through loose order.", "a>=70");
        ride(horse(T::LightCavalry, 6, "light horse"), foot(T::Pikemen, 6, "pikes", Formation::Line, hold()), "6 pikes standing", hill,
             hill ? "Pikes hold a hill against horse." : "Braced pikes kill horse.", "b>=70");
        ride(horse(T::LightCavalry, 6, "light horse"), foot(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine, hold()), "6 heavy foot standing closed", hill,
             hill ? "Closed foot hold a hill against horse." : "Closed foot standing stops horse.", "b>=65");
        ride(horse(T::HeavyCavalry, 6, "heavy horse"), foot(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine, hold()), "6 heavy foot standing closed", hill,
             hill ? "Knights at closed foot, up a hill." : "Knights at closed foot.", "");
        ride(horse(T::LightCavalry, 6, "light horse"), foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine, hold()), "6 light foot standing closed", hill,
             hill ? "Light foot on a hill, and horse." : "Light foot standing, and horse.", "");
    }
    // The hill's keeper: the same bowmen at the top with three pikes posted before them.
    ride(horse(T::LightCavalry, 6, "light horse"), guarded(T::Pikemen, "pikes", true), "6 bowmen and 3 pikes in front", true, "Keep pikes with your hill.", "b>=70");
    // Fliers come over 60 m at men posted on the slope, or on the level.
    const auto fly = [&](T t, int n, const char* word, SideSpec b, const char* what, bool hill, const char* shows) {
        Piece p;
        p.name = std::to_string(n) + " " + word + " at " + what + (hill ? ", on a 1 in 8 slope" : ", level");
        p.shows = shows;
        p.note = hill ? "The fliers start at the foot of a 1 in 8 slope 60 m long and are ordered at the men at its top." : "Open level ground, 60 m: the same fight with no slope.";
        p.a = side(std::to_string(n) + " " + word, {squad(t, n, Formation::Loose, 0, 0, {attack()})}), p.b = std::move(b);
        if (hill) p.ground = slope(-30, 30, 125);
        v.push_back(p);
    };
    for (int hill = 0; hill < 2; ++hill) {
        fly(T::Griffins, 3, "griffins", foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine, hold()), "6 light foot", hill, hill ? "A hill is nothing to wings." : "Griffins at foot, level.");
        fly(T::Pegasi, 4, "pegasi", foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine, hold()), "6 light foot", hill, hill ? "A hill is nothing to wings." : "Pegasi at foot, level.");
        fly(T::Griffins, 3, "griffins", bows(), "6 bowmen", hill, hill ? "Bowmen on a hill, and wings." : "Griffins at bowmen, level.");
        fly(T::Archons, 3, "archons", foot(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine, hold()), "6 heavy foot", hill, hill ? "A hill is nothing to wings." : "Archons at heavy foot, level.");
    }
    // Foot climbing at bowmen: the time under arrows.
    const auto climb = [&](T t, const char* word, Formation f, int oneIn, const char* shows, const char* expect) {
        Piece p;
        p.name = std::string("6 ") + word + " at 6 bowmen, 60 m" + (oneIn ? std::string(", up a 1 in ") + std::to_string(oneIn) + " slope" : std::string(", level"));
        p.shows = shows, p.expect = expect;
        p.note = "The foot march 60 m at six bowmen" + std::string(oneIn ? " at the top of the slope." : " on level ground.");
        p.a = foot(t, 6, word, f), p.b = bows(6, stand(), oneIn ? "6 bowmen above" : "6 bowmen");
        if (oneIn) p.ground = slope(-30, 30, 1000 / oneIn);
        v.push_back(p);
    };
    climb(T::LightInfantry, "light foot", Formation::DoubleLine, 0, "Bowmen shoot down foot in the open.", "b>=70");
    climb(T::LightInfantry, "light foot", Formation::DoubleLine, 12, "A climb is longer under arrows.", "b>=70");
    climb(T::LightInfantry, "light foot", Formation::DoubleLine, 8, "A climb is longer under arrows.", "b>=70");
    climb(T::LightInfantry, "light foot, loose", Formation::Loose, 0, "Loose order crosses a bowshot.", "");
    climb(T::LightInfantry, "light foot, loose", Formation::Loose, 12, "Loose order, and a climb.", "");
    climb(T::LightInfantry, "light foot, loose", Formation::Loose, 8, "Loose order, and a climb.", "");
    climb(T::HeavyInfantry, "heavy foot", Formation::DoubleLine, 0, "A shield wall walks through arrows.", "a>=70");
    climb(T::HeavyInfantry, "heavy foot", Formation::DoubleLine, 12, "The wall climbs to them.", "");
    climb(T::HeavyInfantry, "heavy foot", Formation::DoubleLine, 8, "The wall climbs to them.", "");
    return v;
}

std::vector<Piece> woods() {
    std::vector<Piece> v;
    const auto add = [&](const char* name, const char* shows, const char* expect, const char* note, SideSpec a, SideSpec b, Made ground, double apart = 60) {
        Piece p;
        p.name = name, p.shows = shows, p.expect = expect, p.note = note;
        p.a = std::move(a), p.b = std::move(b), p.ground = std::move(ground), p.apart = apart;
        v.push_back(p);
    };
    const char* all = "Woods everywhere. Men among trees are unseen beyond 25 m, six arrows in ten are stopped, and nobody falls back in order.";
    add("6 light foot at 6 bowmen, in woods", "Among trees foot beat bowmen.", "a>=70", all, foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine), bows(), wood(-kAll, kAll));
    add("6 heavy foot at 6 bowmen, in woods", "Among trees foot beat bowmen.", "a>=70", all, foot(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine), bows(), wood(-kAll, kAll));
    add("6 pikes at 6 bowmen, in woods", "Among trees foot beat bowmen.", "a>=70", all, foot(T::Pikemen, 6, "pikes", Formation::DoubleLine), bows(), wood(-kAll, kAll));
    add("6 light foot at 6 bowmen, through a wood", "Cover ends where the wood does.", "",
        "The foot's first 54 m are woods; the bowmen stand 6 m outside it in the open.", foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine), bows(),
        wood(-kAll, 24));
    add("6 light foot at 6 bowmen in a wood", "Bowmen in a wood cannot fall back.", "",
        "Open ground; the bowmen stand 10 m inside a wood's edge.", foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine), bows(6, stand(), "6 bowmen in a wood"),
        wood(20, kAll));
    add("6 bowmen in the open v 6 in a wood's edge, 40 m", "From a wood's edge, unseen.", "b>=70", "Bowmen in the open against bowmen just inside a wood, 40 m apart; neither moves.",
        bows(6, hold(), "6 bowmen in the open"), bows(6, hold(), "6 bowmen in the wood"), wood(18, kAll), 40);
    add("6 bowmen v 6 bowmen, open, 40 m", "Bowmen in the open: even.", "even", "The same with no wood.", bows(6, hold()), bows(6, hold()), {}, 40);
    add("3 light horse at 6 bowmen in a wood", "A wood keeps a few riders off.", "b>=70", "The riders come over open ground; the bowmen stand 10 m inside a wood's edge.",
        horse(T::LightCavalry, 3, "light horse"), bows(6, stand(), "6 bowmen in a wood"), wood(20, kAll));
    add("6 light horse at 6 bowmen, in woods", "Horse among trees is slow.", "", all, horse(T::LightCavalry, 6, "light horse"), bows(), wood(-kAll, kAll));
    add("6 light horse at 6 light foot, open", "In the open horse wins.", "a>=70", "Open level ground, 40 m; the foot march on.", horse(T::LightCavalry, 6, "light horse"),
        foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine), {}, 40);
    add("6 light horse at 6 light foot, in woods", "Among trees, man for man.", "", all, horse(T::LightCavalry, 6, "light horse"),
        foot(T::LightInfantry, 6, "light foot", Formation::DoubleLine), wood(-kAll, kAll), 40);
    add("6 light horse at 10 light foot, open (equal gold)", "Equal gold in the open: close.", "", "Open level ground, 40 m; the foot march on.",
        horse(T::LightCavalry, 6, "light horse"), foot(T::LightInfantry, 10, "light foot", Formation::DoubleLine), {}, 40);
    add("6 light horse at 10 light foot, in woods (equal gold)", "Among trees foot beat horse.", "b>=70", all, horse(T::LightCavalry, 6, "light horse"),
        foot(T::LightInfantry, 10, "light foot", Formation::DoubleLine), wood(-kAll, kAll), 40);
    return v;
}

std::vector<Piece> softGround() {
    std::vector<Piece> v;
    // The soft ground lies from 16 m before side B's line to its feet; B holds the firm ground at its edge.
    const auto edge = [&](G g, const char* word, T t, const char* men, const char* shows, const char* expect) {
        Piece p;
        p.name = g == G::Plains ? std::string("6 ") + men + " attack 6 holding, firm ground" : std::string("6 ") + men + " attack through " + word + " 6 holding its edge";
        p.shows = shows, p.expect = expect;
        p.note = g == G::Plains ? "Six march on six of the same who hold formed. No soft ground."
                                : std::string("The last 16 m before the holders are ") + word + "; they hold the firm ground at its edge and do not step into it.";
        p.a = foot(t, 6, (std::string(men) + (g == G::Plains ? " attacking" : std::string(" in the ") + word)).c_str(), Formation::DoubleLine);
        p.b = foot(t, 6, (std::string(men) + (g == G::Plains ? " holding" : " on firm ground")).c_str(), Formation::DoubleLine, hold());
        p.apart = 24, p.middle = -10;
        if (g != G::Plains) p.ground = soft(g, -16, 0);
        v.push_back(p);
    };
    edge(G::Plains, "", T::LightInfantry, "light foot", "Firm ground: the attack wins.", "a>=70");
    edge(G::Mud, "mud", T::LightInfantry, "light foot", "Men in mud lose.", "b>=70");
    edge(G::Swamp, "swamp", T::LightInfantry, "light foot", "Men in a swamp lose.", "b>=70");
    edge(G::Shallows, "water", T::LightInfantry, "light foot", "Men in the water lose.", "b>=70");
    edge(G::Shallows, "water", T::HeavyInfantry, "heavy foot", "Men in the water lose.", "b>=70");
    const auto cross = [&](SideSpec a, G g, const char* word, const char* shows, const char* expect) {
        Piece p;
        p.name = a.label + " at 6 bowmen over 30 m of " + word;
        p.shows = shows, p.expect = expect;
        p.note = std::string("60 m to the bowmen, the middle 30 m of it ") + word + ".";
        p.a = std::move(a), p.b = bows();
        p.ground = soft(g, -16, 16);
        v.push_back(p);
    };
    cross(horse(T::LightCavalry, 3, "light horse"), G::Mud, "mud", "Mud stops a few riders.", "b>=70");
    cross(horse(T::LightCavalry, 6, "light horse"), G::Mud, "mud", "Mud costs the riders men.", "");
    cross(horse(T::LightCavalry, 3, "light horse"), G::Shallows, "water", "Water stops a few riders.", "b>=70");
    cross(foot(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine), G::Mud, "mud", "No shield wall in mud.", "b>=60");
    cross(foot(T::HeavyInfantry, 6, "heavy foot", Formation::DoubleLine), G::Shallows, "water", "No shield wall in water.", "b>=70");
    return v;
}

// The decisive ones again at 24 a side: what holds at 6 should hold at 24.
std::vector<Piece> scale() {
    std::vector<Piece> v;
    const auto add = [&](const char* name, const char* shows, const char* expect, const char* note, SideSpec a, SideSpec b, Made ground = {}, double apart = 60, double middle = 0) {
        Piece p;
        p.name = name, p.shows = shows, p.expect = expect, p.note = note;
        p.a = std::move(a), p.b = std::move(b), p.ground = std::move(ground), p.apart = apart, p.middle = middle;
        v.push_back(p);
    };
    add("24 light horse at 24 bowmen", "Horse rides bowmen down.", "a>=70", "Open level ground, 60 m.", horse(T::LightCavalry, 24, "light horse"), bows(24));
    add("8 light horse at 24 bowmen", "A third their number: bowmen hold.", "", "Open level ground, 60 m.", horse(T::LightCavalry, 8, "light horse"), bows(24));
    add("24 light horse at 24 pikes standing", "Braced pikes kill horse.", "b>=70", "Open level ground, 60 m.", horse(T::LightCavalry, 24, "light horse"),
        foot(T::Pikemen, 24, "pikes", Formation::DoubleLine, hold()));
    add("24 light horse at 24 heavy foot standing in two ranks", "A wedge breaks two ranks.", "", "Open level ground, 60 m; all the riders at the middle of the line.",
        horse(T::LightCavalry, 24, "light horse"), foot(T::HeavyInfantry, 24, "heavy foot", Formation::DoubleLine, hold()));
    add("14 light horse at 24 heavy foot standing in two ranks (equal gold)", "Closed foot standing stops horse.", "b>=70", "Open level ground, 60 m.",
        horse(T::LightCavalry, 14, "light horse"), foot(T::HeavyInfantry, 24, "heavy foot", Formation::DoubleLine, hold()));
    add("24 light foot at 24 bowmen, 60 m", "Bowmen shoot down foot in the open.", "b>=70", "Open level ground.", foot(T::LightInfantry, 24, "light foot", Formation::DoubleLine), bows(24));
    add("24 heavy foot at 24 bowmen, 60 m", "A shield wall drives bowmen off.", "a>=70", "Open level ground.", foot(T::HeavyInfantry, 24, "heavy foot", Formation::DoubleLine), bows(24));
    add("24 light foot at 24 bowmen, in woods", "Among trees foot beat bowmen.", "a>=70", "Woods everywhere.", foot(T::LightInfantry, 24, "light foot", Formation::DoubleLine), bows(24),
        wood(-kAll, kAll));
    add("24 light foot attack 24 up a 1 in 8 slope", "The high ground wins.", "b>=70", "Twenty-four march on twenty-four who hold half way up the slope.",
        foot(T::LightInfantry, 24, "light foot below", Formation::DoubleLine), foot(T::LightInfantry, 24, "light foot above", Formation::DoubleLine, hold()), slope(-24, 24, 125), 26, -1);
    add("24 light foot attack through mud 24 holding its edge", "Men in mud lose.", "b>=70", "The last 16 m before the holders are mud.",
        foot(T::LightInfantry, 24, "light foot in the mud", Formation::DoubleLine), foot(T::LightInfantry, 24, "light foot on firm ground", Formation::DoubleLine, hold()),
        soft(G::Mud, -16, 0), 24, -10);
    add("24 light foot attack through water 24 holding its edge", "Men in the water lose.", "b>=70", "The last 16 m before the holders are shallows.",
        foot(T::LightInfantry, 24, "light foot in the water", Formation::DoubleLine), foot(T::LightInfantry, 24, "light foot on the bank", Formation::DoubleLine, hold()),
        soft(G::Shallows, -16, 0), 24, -10);
    return v;
}

void fill(Lab& l, const char* name, const char* title, const char* note, const std::vector<Piece>& pieces) {
    Group& g = l.group(name, title, note);
    for (const Piece& p : pieces) g.add(scenarioOf(p));
}

}  // namespace

void add_ground(Lab& l) {
    fill(l, "fast-ranged", "Fast against ranged", "Riders ordered at six bowmen over 60 m of open ground, by their number; then the same bowmen with a guard of three.", fastRanged());
    fill(l, "braced", "Horse against foot that stands", "Six light horse ordered head on at foot: standing in closed ranks, in loose order, on the march.", braced());
    fill(l, "ranged-foot", "Ranged against foot", "Foot march on six bowmen over open ground: by the range, the count and the shields.", rangedFoot());
    fill(l, "shield-wall", "The shield wall",
         "Men walk 48 m at bowmen who stand and shoot; the fight ends as they arrive. The row is the men standing of those who set out (a draw every time: nobody is beaten).",
         shieldWall());
    fill(l, "loose-order", "Loose order under arrows",
         "What loose order is for. The crossing: men standing of those who set out (a draw every time). The melee after it. And the whole: closed, loose, or loose and then closed up.",
         looseOrder());
    fill(l, "high-ground", "High ground", "Foot against the same foot holding a slope, by its steepness; bowmen above and below.", highGround());
    fill(l, "woods", "Woods", "The fights of the open ground again among trees.", woods());
    fill(l, "soft-ground", "Soft ground and water", "Mud, swamp and shallows before a line that holds the firm ground; and under the arrows.", softGround());
    fill(l, "slopes", "Slopes: riders, fliers and the climb",
         "Riders and fliers at men on a 1 in 8 slope against the same fight on the level (a slope is nothing to horse or wings); and foot climbing at bowmen.", slopes());
    fill(l, "scale-24", "The same at 24 a side", "The decisive fights of the groups above at four times the size.", scale());
}

}  // namespace illyria::game::lab
