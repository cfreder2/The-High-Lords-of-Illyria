// The tactics lab's "friends" group (lab.h; docs/BALANCE.md, "Bowmen hold for friends"): bowmen fighting beside their own
// foot, where an arrow may come down on a friend: posted behind their foot as foot come on (the menu field's plan 2), on
// the flank of a melee and behind it, and following a shield wall in. Side A has the bowmen; side B comes on.
#include <string>
#include <vector>

#include "illyria/game/lab.h"

namespace illyria::game::lab {

namespace {

using T = sim::UnitType;

Scenario piece(const std::string& name, const std::string& shows, const std::string& note, SideSpec a, SideSpec b, double apart = 60, int secs = 150) {
    Scenario s;
    s.name = name, s.shows = shows, s.note = note;
    s.a = std::move(a), s.b = std::move(b), s.apart = apart, s.secs = secs;
    return s;
}

// Six bowmen posted (a march of a stride ends there: Unit::posted) at (x, y) of their side's frame.
SquadSpec bowsAt(double x, double y) { return squad(T::Archers, 6, Formation::Loose, x, y, {advance(x, y + 1)}); }

}  // namespace

void add_friends(Lab& l) {
    Group& g = l.group("friends", "Bowmen and their own men",
                       "Bowmen beside their own foot, where an arrow can come down on a friend: behind foot that stands, on the flank of a melee and behind it, "
                       "following a shield wall in. A has the bowmen; B comes on. A bowman holds a shot that would strike a friend 95 times in 100.");
    g.add(piece("6 heavy foot holding, 6 bowmen 10 m behind, at 12 heavy foot", "Bowmen behind their own foot.",
                "Plan 2 in small: the foot hold in two ranks, the bowmen are posted 10 m behind them; twelve heavy foot march on from 60 m in two ranks.",
                side("6 heavy foot, 6 bowmen behind", {squad(T::HeavyInfantry, 6, Formation::DoubleLine, 0, 0, {hold()}), bowsAt(0, -10)}),
                side("12 heavy foot", {squad(T::HeavyInfantry, 12, Formation::DoubleLine, 0, 0, {marchOn()})})));
    g.add(piece("6 heavy foot holding, 6 bowmen 4 m behind, at 12 heavy foot", "Bowmen close behind their foot.",
                "As above, the bowmen posted 4 m behind the foot's rear rank.",
                side("6 heavy foot, 6 bowmen close behind", {squad(T::HeavyInfantry, 6, Formation::DoubleLine, 0, 0, {hold()}), bowsAt(0, -4)}),
                side("12 heavy foot", {squad(T::HeavyInfantry, 12, Formation::DoubleLine, 0, 0, {marchOn()})})));
    g.add(piece("6 light foot and 6 bowmen on their flank, at 12 light foot", "Bowmen shoot a melee from aside.",
                "The foot march on; the bowmen are posted 18 m to the right of the foot's line and 6 m back. Twelve light foot march on.",
                side("6 light foot, 6 bowmen aside", {squad(T::LightInfantry, 6, Formation::DoubleLine, 0, 0, {marchOn()}), bowsAt(18, -6)}),
                side("12 light foot", {squad(T::LightInfantry, 12, Formation::DoubleLine, 0, 0, {marchOn()})})));
    g.add(piece("6 light foot and 6 bowmen behind them, at 10 light foot", "Bowmen shoot a melee from behind.",
                "The foot march on; the bowmen are posted 15 m behind where the foot set out. Ten light foot march on.",
                side("6 light foot, 6 bowmen behind", {squad(T::LightInfantry, 6, Formation::DoubleLine, 0, 0, {marchOn()}), bowsAt(0, -15)}),
                side("10 light foot", {squad(T::LightInfantry, 10, Formation::DoubleLine, 0, 0, {marchOn()})})));
    g.add(piece("6 heavy foot leading 6 bowmen in, at 6 bowmen and 10 light foot", "Shields lead, bows follow.",
                "The heavy foot march on in two closed ranks; the bowmen march to 30 m before the foe's foot and shoot. The foe's bowmen and foot stand.",
                side("6 heavy foot, 6 bowmen following",
                     {squad(T::HeavyInfantry, 6, Formation::DoubleLine, 0, 0, {marchOn()}), squad(T::Archers, 6, Formation::Loose, 0, -8, {advanceOn(0, 0, 30)})}),
                side("10 light foot, 6 bowmen", {squad(T::LightInfantry, 10, Formation::DoubleLine, 0, 0, {stand()}), squad(T::Archers, 6, Formation::Loose, 0, -10, {stand()})}),
                70));
    g.add(piece("6 light foot and 6 bowmen behind them, both sides", "Both sides: bows behind foot.",
                "The same on both sides: the foot march on, the bowmen posted 12 m behind where they set out.",
                side("6 light foot, 6 bowmen behind", {squad(T::LightInfantry, 6, Formation::DoubleLine, 0, 0, {marchOn()}), bowsAt(0, -12)}),
                side("6 light foot, 6 bowmen behind", {squad(T::LightInfantry, 6, Formation::DoubleLine, 0, 0, {marchOn()}), bowsAt(0, -12)})));
}

}  // namespace illyria::game::lab
