// The tactics lab's own groups (tools/lab.h): foot on open level ground at 6, 12 and 24 a side.
//   mirror-N        the same foot, the same formation, the same order on both sides: each should win half
//   forms-N-T-meet  formation against formation, both marching on the other (T: light, heavy, pikes)
//   forms-N-T-hold  the row's formation marches on the column's, which stands in the hold stance
//   clash-N         the same men, differently split and sent: one line, pairs, threes, a reserve into the flank, round the end
//   purpose-N       each formation's purpose: one fight where it is the right choice and one where it is a mistake
#include <string>

#include "lab.h"

namespace {

using namespace lab;
using T = UnitType;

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
Step marchOn() { return advanceOn(-1, 0, 0); }

SideSpec one(const std::string& label, T type, int n, Formation f, Step order) { return side(label, {squad(type, n, f, 0, 0, {order})}); }

const Register kFormations([](Lab& l) {
    for (int n : kSizes) {
        const std::string size = std::to_string(n);
        // ---- mirrors
        Group& m = l.group("mirror-" + size, "Mirror, " + size + " v " + size,
                           "The same foot in the same formation under the same order on both sides, level ground. Each side should win 45 to 55%.");
        for (const Foot& f : kFoot) {
            const Formation form = illyria::game::defaultFormation(f.type);
            Scenario s;
            s.expect = "even";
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
                    if (i == j) s.expect = "even";
                    s.a = one(formationWord(kForms[i]), f.type, n, kForms[i], marchOn());
                    s.b = one(formationWord(kForms[j]), f.type, n, kForms[j], marchOn());
                    if (j >= i) meet.add(s);  // (the other half is the same fights the other way round)
                    s.expect.clear();
                    s.b = one(formationWord(kForms[j]), f.type, n, kForms[j], hold());
                    held.add(s);
                }
        }
    }
});

}  // namespace
