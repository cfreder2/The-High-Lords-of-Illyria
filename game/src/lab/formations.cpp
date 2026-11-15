// The tactics lab's first groups (lab.h): foot on open level ground at 6, 12 and 24 a side (24: two squads of 12 abreast).
//   mirror-N        the same foot, the same formation, the same order on both sides: each should win half
//   forms-N-T-meet  formation against formation, both marching on the other (T: light, heavy, pikes)
//   forms-N-T-hold  the row's formation marches on the column's, which stands in the hold stance
//   clash-N         the same men, differently split and sent: one line, pairs, threes, a reserve into the flank, round the end
//   purpose-N       each formation's purpose: one fight where it is the right choice and one where it is a mistake
#include <algorithm>
#include <cmath>
#include <string>

#include "illyria/game/lab.h"

namespace illyria::game::lab {

namespace {

using T = sim::UnitType;

constexpr Formation kForms[] = {Formation::Line, Formation::DoubleLine, Formation::Box, Formation::Wedge,
                                Formation::Loose, Formation::Encircle, Formation::Vee};
constexpr int kSizes[] = {6, 12, 24};

struct Foot {
    T type;
    const char* word;
};
constexpr Foot kFoot[] = {{T::LightInfantry, "light foot"}, {T::HeavyInfantry, "heavy foot"}, {T::Pikemen, "pikes"}, {T::Warrior, "warriors"},
                          {T::Dwarves, "dwarves"},          {T::Berserker, "berserkers"}, {T::Archers, "archers"}};
constexpr Foot kMain[] = {{T::LightInfantry, "light"}, {T::HeavyInfantry, "heavy"}, {T::Pikemen, "pikes"}};

// `n` men in `f` under one order: one squad, or (24) two squads of 12 abreast, their middles 23.4 m apart whatever the
// formation (a line of 12 is 19.8 m wide), so that each squad has the foe's squad squarely before it.
SideSpec body(const std::string& label, T type, int n, Formation f, const Step& order) {
    if (n <= 12) return side(label, {squad(type, n, f, 0, 0, {order})});
    const double d = 11.7;
    SideSpec s = side(label, {});
    for (int k = 0; k < 2; ++k) {
        Step o = order;
        if ((o.what == Step::Do::Advance && !o.own) || o.what == Step::Do::Attack) o.foe = 1 - k;  // (his squads stand the other way round)
        s.squads.push_back(squad(type, n / 2, f, k == 0 ? -d : d, 0, {o}));
    }
    return s;
}

}  // namespace

void add_formations(Lab& l) {
    for (int n : kSizes) {
        const std::string size = std::to_string(n);
        const std::string split = n > 12 ? " (two squads of 12 abreast)" : "";
        // ---- mirrors
        Group& m = l.group("mirror-" + size, "Mirror, " + size + " v " + size,
                           "The same foot in the same formation under the same order on both sides, level ground" + split + ". Each side should win 45 to 55%.");
        for (const Foot& f : kFoot) {
            const Formation form = defaultFormation(f.type);
            Scenario s;
            s.expect = "even";
            s.shows = "Same men, same order: even.";
            s.name = std::string(f.word) + ", both march on";
            s.note = std::string("Both in ") + formationWord(form) + ", each marching in formation on the other's middle.";
            s.a = body("A", f.type, n, form, marchOn()), s.b = body("B", f.type, n, form, marchOn());
            m.add(s);
            s.name = std::string(f.word) + ", both attack";
            s.note = std::string("Both in ") + formationWord(form) + ", each ordered at the other's middle man (an attack click, 30 m off).";
            s.a = body("A", f.type, n, form, attack()), s.b = body("B", f.type, n, form, attack());
            m.add(s);
            s.name = std::string(f.word) + ", both stand";
            s.note = std::string("Both in ") + formationWord(form) + ", 18 m apart, no orders: each man goes for the foe he sees.";
            s.a = body("A", f.type, n, form, stand()), s.b = body("B", f.type, n, form, stand());
            s.apart = 18;
            m.add(s);
        }
        // ---- formation against formation
        for (const Foot& f : kMain) {
            Group& meet = l.group("forms-" + size + "-" + f.word + "-meet", "Formations, " + size + " " + f.word + " a side, both marching on",
                                  "Row against column, each marching in formation on the other's middle" + split + ". The cell is the row's share of the fights.", true);
            Group& held = l.group("forms-" + size + "-" + f.word + "-hold", "Formations, " + size + " " + f.word + " a side, the column holding",
                                  "The row marches in formation on the column, which stands formed in the hold stance" + split + ". The cell is the row's share.", true);
            for (size_t i = 0; i < std::size(kForms); ++i)
                for (size_t j = 0; j < std::size(kForms); ++j) {
                    Scenario s;
                    s.name = std::string(formationWord(kForms[i])) + " v " + formationWord(kForms[j]);
                    s.shows = i == j ? "The same formation: even." : std::string(formationWord(kForms[i])) + " against " + formationWord(kForms[j]) + ".";
                    if (i == j) s.expect = "even";
                    s.a = body(formationWord(kForms[i]), f.type, n, kForms[i], marchOn());
                    s.b = body(formationWord(kForms[j]), f.type, n, kForms[j], marchOn());
                    if (j >= i) meet.add(s);  // (the other half is the same fights the other way round)
                    s.expect.clear();
                    s.shows = std::string(formationWord(kForms[i])) + " attacks " + formationWord(kForms[j]) + " holding.";
                    s.b = body(formationWord(kForms[j]), f.type, n, kForms[j], hold());
                    held.add(s);
                }
        }
        const T foot = T::LightInfantry;
        const double gap = 1.8;

        // ---- each formation's purpose: where it is the right choice, and where it is a mistake
        Group& why = l.group("purpose-" + size, "What each formation is for, " + size + " a side",
                             "Light foot unless said" + split + ". For each formation, a fight where it is the right choice and one where it is a mistake; "
                             "side A is always the formation in question.");
        const auto versus = [&](Formation a, Formation b, bool right, const std::string& shows) {
            Scenario s;
            s.name = std::string(formationWord(a)) + (right ? ": right against " : ": wrong against ") + formationWord(b);
            s.shows = shows;
            s.expect = right ? "a>=65" : "b>=65";
            s.note = "Both march on in formation.";
            s.a = body(formationWord(a), foot, n, a, marchOn()), s.b = body(formationWord(b), foot, n, b, marchOn());
            why.add(s);
        };
        versus(Formation::Line, Formation::DoubleLine, true, "A wide line wraps a narrow front.");
        versus(Formation::Line, Formation::Wedge, false, "A wedge goes through one rank.");
        versus(Formation::DoubleLine, Formation::Wedge, true, "Two ranks hold a wedge.");
        versus(Formation::DoubleLine, Formation::Line, false, "A narrow front is wrapped.");
        versus(Formation::Wedge, Formation::Line, true, "A wedge goes through one rank.");
        versus(Formation::Wedge, Formation::DoubleLine, false, "Two ranks hold a wedge.");
        versus(Formation::Vee, Formation::Wedge, true, "A V closes on a wedge.");
        versus(Formation::Vee, Formation::Line, false, "A line beats a V's arms.");
        versus(Formation::Loose, Formation::Line, false, "Loose order loses a melee.");
        if (n <= 12) {
            // Loose to cross, close up to fight: the loose squad halts 16 m short, forms a line where it stands, and goes in.
            Scenario s;
            s.name = "Loose: closes up, then a line";
            s.shows = "Close up before the melee.";
            s.note = "Light foot in loose order march to 16 m short of a line that holds, are given the line's key there, and march on when formed.";
            Step up = advance(0, 14), close = reform(Formation::Line, Step::When::Done), in = marchOn();
            in.when = Step::When::Done;
            s.a = side("Loose, then Line", {squad(foot, n, Formation::Loose, 0, 0, {up, close, in})});
            s.b = side("Line holds", {squad(foot, n, Formation::Line, 0, 0, {hold()})});
            why.add(s);
        }
        versus(Formation::Encircle, Formation::Line, false, "A ring is thin against a line.");
        versus(Formation::Box, Formation::Line, false, "A square attacks poorly.");
        {
            // The square: horse ride round to the back of foot that stands. The square has no back.
            const int riders = n / 2;
            const auto ridden = [&](Formation f, bool right, const std::string& shows) {
                Scenario s;
                s.name = std::string(formationWord(f)) + (right ? ": right, ridden round" : ": ridden round");
                s.shows = shows;
                s.expect = right ? "a>=65" : "";
                s.note = "Pikemen stand in the hold stance; " + std::to_string(riders) + " heavy horse before them and as many behind charge them together.";
                s.a = body(formationWord(f), T::Pikemen, n, f, hold());
                s.b = side("horse before and behind", {squad(T::HeavyCavalry, riders, Formation::Line, 0, 0, {attack()}), squad(T::HeavyCavalry, riders, Formation::Line, 0, 100, {attack()}, 180)});
                s.apart = 50;
                why.add(s);
            };
            ridden(Formation::Box, true, "A square has no back.");
            ridden(Formation::DoubleLine, false, "Horse behind break two ranks.");
            ridden(Formation::Line, false, "Horse behind break a line.");
        }
        {
            // Loose order: foot coming on under arrows.
            const int bows = n;
            const auto shot = [&](Formation f, bool right, const std::string& shows) {
                Scenario s;
                s.name = std::string(formationWord(f)) + (right ? ": right, under arrows" : ": under arrows");
                s.shows = shows;
                s.expect = right ? "a>=65" : f == Formation::Box ? "b>=65" : "";
                s.note = "The foot march 70 m on " + std::to_string(bows) + " bowmen who stand and shoot.";
                s.a = body(formationWord(f), foot, n, f, marchOn());
                s.b = side("bowmen", {squad(T::Archers, bows, Formation::Loose, 0, 0, {stand()})});
                s.apart = 70;
                why.add(s);
            };
            shot(Formation::Loose, true, "Arrows miss men spread out.");
            shot(Formation::DoubleLine, false, "Arrows find close ranks.");
            shot(Formation::Box, false, "A square is the arrows' mark.");  // (the square's mistake)
        }
        {
            // The ring: one big foe.
            const int giants = std::max(1, n / 6);
            const auto ring = [&](Formation f, bool right, const std::string& shows) {
                Scenario s;
                s.name = std::string(formationWord(f)) + (right ? ": right, round big foes" : ": at big foes");
                s.shows = shows;
                s.expect = right ? "a>=65" : "";
                s.note = "The foot march on " + std::to_string(giants * 2) + " minotaurs who come at them.";
                s.a = body(formationWord(f), foot, n, f, marchOn());
                s.b = side("minotaurs", {squad(T::Minotaurs, giants * 2, Formation::Line, 0, 0, {marchOn()})});
                why.add(s);
            };
            ring(Formation::Encircle, true, "A ring round a big foe.");
            ring(Formation::Line, false, "A line at a big foe.");
            ring(Formation::DoubleLine, false, "Two ranks at a big foe.");
        }

        // ---- how they clash: the same light foot against one line of as many, differently split and sent
        if (n > 12) continue;  // (one squad in one rank is the foe: at 6 and at 12)
        Group& clash = l.group("clash-" + size, "How they clash, " + size + " v " + size,
                               "Side A's light foot, split and sent six ways, against one line of as many that holds, stands with no order, or marches on them. "
                               "One line against the line is the control (a mirror when the line marches on).");
        const double hw = (n - 1) * gap / 2;
        struct Foe {
            const char* word;
            Step order;
        };
        const Foe foes[] = {{"line holds", hold()}, {"line stands", stand()}, {"line marches on", marchOn()}};
        for (const Foe& foe : foes) {
            const SideSpec b = side(foe.word, {squad(foot, n, Formation::Line, 0, 0, {foe.order})});
            const auto add = [&](SideSpec a, const std::string& shows, const std::string& note) {
                Scenario s;
                s.name = a.label + " v " + foe.word;
                s.shows = shows;
                s.note = note;
                s.a = std::move(a), s.b = b;
                clash.add(s);
            };
            add(side("one line", {squad(foot, n, Formation::Line, 0, 0, {marchOn()})}), "Line against line.", "The control: all in one line, marching on the line.");
            {
                // Three groups with a file's gap between them: the outer two reach past the ends of the line.
                const int k3 = n / 3;
                const double d = (k3 - 1) * gap + 2 * gap;
                SideSpec a = side("three groups", {});
                for (int k = -1; k <= 1; ++k) {
                    Step first = advanceOn(0, -k * d, 0), then = marchOn();
                    then.when = Step::When::Done;
                    a.squads.push_back(squad(foot, k3, Formation::Line, k * d, 0, {first, then}));
                }
                add(a, "Three groups with gaps between.", "Three squads of a third each, a file's gap between them, each marching on the part of the line before it.");
            }
            {
                const int k2 = n / 2;
                const double d = ((k2 - 1) * gap + 2 * gap) / 2;
                SideSpec a = side("two halves", {});
                for (int k = -1; k <= 1; k += 2) {
                    Step first = advanceOn(0, -k * d, 0), then = marchOn();
                    then.when = Step::When::Done;
                    a.squads.push_back(squad(foot, k2, Formation::Line, k * d, 0, {first, then}));
                }
                add(a, "Two halves with a gap between.", "Two squads of half each, a file's gap between them, each marching on its half of the line.");
            }
            {
                // Two thirds in front; a third held back behind the right, sent round the line's end once the lines meet.
                const int front = n * 2 / 3, back = n - front;
                Step round = advanceOn(0, -(hw + 2.5), -1.5, 90, Step::When::Contact, 1.0);
                Step in = attack(0, Step::When::Done);
                const double rx = hw - (back - 1) * gap / 2;
                add(side("front and a reserve", {squad(foot, front, Formation::Line, 0, 0, {marchOn()}), squad(foot, back, Formation::Line, rx, -8, {advance(rx, 16), round, in})}),
                    "A third held back, then into the flank.",
                    "Two thirds in a line march on; a third follows eight metres behind their right end, is marched to the line's flank a second after the lines meet, then ordered at it.");
            }
            {
                // Half pins the front; half starts on the right wing, force-marches round the end to behind the line, then attacks.
                const int k2 = n / 2;
                Step round = advanceOn(0, -(hw + 5), -6, 180, Step::When::Start, 0, true);
                Step in = attack(0, Step::When::Done);
                Step pin = marchOn();
                pin.when = Step::When::Time, pin.after = 8;  // (the way round is the longer by about eight seconds)
                add(side("half round the end", {squad(foot, k2, Formation::Line, -hw / 2, 0, {pin}), squad(foot, k2, Formation::Line, hw + 6, 0, {round, in})}),
                    "Half in front, half round the back.",
                    "Half force-march round the line's end to behind it and are ordered at it; half march on its front eight seconds later, to arrive as they do.");
                // Half in front; half already out on the flank, as far from the line's end as the front is from its face: both land together.
                add(side("front and flank together", {squad(foot, k2, Formation::Line, 0, 0, {marchOn()}), squad(foot, k2, Formation::Line, hw + 28, 30, {marchOn()}, 90)}),
                    "Front and flank at the same moment.", "Half march on the line's front; half, set out on its flank at the same distance, march on its end at the same time.");
            }
        }
    }
}

}  // namespace illyria::game::lab
