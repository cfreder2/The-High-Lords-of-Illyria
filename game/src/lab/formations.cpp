// The tactics lab's first groups (lab.h): foot on open level ground at 6, 12 and 24 a side.
//   mirror-N        the same foot, the same formation, the same order on both sides: each should win half
//   forms-N-T-meet  formation against formation, both marching on the other (T: light, heavy, pikes)
//   forms-N-T-hold  the row's formation marches on the column's, which stands in the hold stance
//   clash-N         the same men, differently split and sent: one line, pairs, threes, a reserve into the flank, round the end
//   purpose-N       each formation's purpose: one fight where it is the right choice and one where it is a mistake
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

// The march on the foe: in formation at the middle of his nearest squad, fighting whom they meet.
SideSpec one(const std::string& label, T type, int n, Formation f, Step order) { return side(label, {squad(type, n, f, 0, 0, {order})}); }

}  // namespace

void add_formations(Lab& l) {
    for (int n : kSizes) {
        const std::string size = std::to_string(n);
        // ---- mirrors
        Group& m = l.group("mirror-" + size, "Mirror, " + size + " v " + size,
                           "The same foot in the same formation under the same order on both sides, level ground. Each side should win 45 to 55%.");
        for (const Foot& f : kFoot) {
            const Formation form = defaultFormation(f.type);
            Scenario s;
            s.expect = "even";
            s.shows = "Same men, same order: even.";
            s.name = std::string(f.word) + ", both march on";
            s.note = std::string("Both in ") + formationWord(form) + ", each marching in formation on the other's middle.";
            s.a = one("A", f.type, n, form, marchOn()), s.b = one("B", f.type, n, form, marchOn());
            m.add(s);
            s.name = std::string(f.word) + ", both attack";
            s.note = std::string("Both in ") + formationWord(form) + ", each ordered at the other's middle man (an attack click, 30 m off).";
            s.a = one("A", f.type, n, form, attack()), s.b = one("B", f.type, n, form, attack());
            m.add(s);
            s.name = std::string(f.word) + ", both stand";
            s.note = std::string("Both in ") + formationWord(form) + ", 18 m apart, no orders: each man goes for the foe he sees.";
            s.a = one("A", f.type, n, form, stand()), s.b = one("B", f.type, n, form, stand());
            s.apart = 18;
            m.add(s);
        }
        // ---- formation against formation
        for (const Foot& f : kMain) {
            Group& meet = l.group("forms-" + size + "-" + f.word + "-meet", "Formations, " + size + " " + f.word + " a side, both marching on",
                                  "Row against column, each marching in formation on the other's middle. The cell is the row's share of the fights.", true);
            Group& held = l.group("forms-" + size + "-" + f.word + "-hold", "Formations, " + size + " " + f.word + " a side, the column holding",
                                  "The row marches in formation on the column, which stands formed in the hold stance. The cell is the row's share.", true);
            for (size_t i = 0; i < std::size(kForms); ++i)
                for (size_t j = 0; j < std::size(kForms); ++j) {
                    Scenario s;
                    s.name = std::string(formationWord(kForms[i])) + " v " + formationWord(kForms[j]);
                    s.shows = i == j ? "The same formation: even." : std::string(formationWord(kForms[i])) + " against " + formationWord(kForms[j]) + ".";
                    if (i == j) s.expect = "even";
                    s.a = one(formationWord(kForms[i]), f.type, n, kForms[i], marchOn());
                    s.b = one(formationWord(kForms[j]), f.type, n, kForms[j], marchOn());
                    if (j >= i) meet.add(s);  // (the other half is the same fights the other way round)
                    s.expect.clear();
                    s.shows = std::string(formationWord(kForms[i])) + " attacks " + formationWord(kForms[j]) + " holding.";
                    s.b = one(formationWord(kForms[j]), f.type, n, kForms[j], hold());
                    held.add(s);
                }
        }
        // ---- how they clash: the same light foot against one line of as many, differently split and sent
        Group& clash = l.group("clash-" + size, "How they clash, " + size + " v " + size,
                               "Side A's light foot, split and sent five ways, against one line of as many that holds, stands with no order, or marches on them. "
                               "One line against the line is the control (a mirror when the line marches on).");
        const double gap = 1.8, hw = (std::min(n, 12) - 1) * gap / 2;  // (24 in a line are two ranks of 12: the game's block)
        const T foot = T::LightInfantry;
        struct Foe {
            const char* word;
            Step order;
        };
        const Foe foes[] = {{"line holds", hold()}, {"line stands", stand()}, {"line marches on", marchOn()}};
        for (const Foe& foe : foes) {
            const SideSpec b = one(foe.word, foot, n, Formation::Line, foe.order);
            const auto add = [&](SideSpec a, const std::string& note) {
                Scenario s;
                s.name = a.label + " v " + foe.word;
                s.shows = "The same men as " + a.label + ".";
                s.note = note;
                s.a = std::move(a), s.b = b;
                clash.add(s);
            };
            add(one("one line", foot, n, Formation::Line, marchOn()), "The control: all in one line, marching on the line.");
            {
                // Three groups with a file's gap between them: the outer two reach past the ends of the line.
                const int m = n / 3;
                const double d = (m - 1) * gap + 2 * gap;
                SideSpec a = side("three pairs", {});
                for (int k = -1; k <= 1; ++k) a.squads.push_back(squad(foot, m, Formation::Line, k * d, 0, {advanceOn(0, -k * d, 0), marchOn()}));
                a.squads[0].steps[1].when = a.squads[1].steps[1].when = a.squads[2].steps[1].when = Step::When::Done;
                add(a, "Three squads of a third each, a file's gap between them, each marching on the part of the line before it.");
            }
            {
                const int m = n / 2;
                const double d = ((m - 1) * gap + 2 * gap) / 2;
                SideSpec a = side("two threes", {});
                for (int k = -1; k <= 1; k += 2) a.squads.push_back(squad(foot, m, Formation::Line, k * d, 0, {advanceOn(0, -k * d, 0), marchOn()}));
                a.squads[0].steps[1].when = a.squads[1].steps[1].when = Step::When::Done;
                add(a, "Two squads of half each, a file's gap between them, each marching on its half of the line.");
            }
            {
                // Two thirds in front; a third held back behind the right, sent round the line's end once the lines meet.
                const int front = n * 2 / 3, back = n - front;
                Step round = advanceOn(0, -(hw + 2.5), -1.5, 90, Step::When::Contact, 1.0);
                Step in = attack(0, Step::When::Done);
                add(side("four + two in the flank", {squad(foot, front, Formation::Line, 0, 0, {marchOn()}), squad(foot, back, Formation::Line, hw, -8, {hold(), round, in})}),
                    "Two thirds in a line march on; a third held back behind the right end is marched to the line's flank a second after the lines meet, then ordered at it.");
            }
            {
                // Half pins the front; half starts on the right wing, force-marches round the end to behind the line, then attacks.
                const int m = n / 2;
                Step round = advanceOn(0, -(hw + 5), -6, 180, Step::When::Start, 0, true);
                Step in = attack(0, Step::When::Done);
                add(side("three + three round the end", {squad(foot, m, Formation::Line, -hw / 2, 0, {marchOn()}), squad(foot, m, Formation::Line, hw + 6, 0, {round, in})}),
                    "Half march on the line's front; half force-march round its end to behind it, then are ordered at it.");
            }
        }
    }
}

}  // namespace illyria::game::lab
