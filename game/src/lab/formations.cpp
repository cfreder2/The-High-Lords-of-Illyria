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
                                Formation::Loose, Formation::Encircle, Formation::Vee, Formation::Crescent, Formation::Circle};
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
        versus(Formation::Crescent, Formation::Wedge, true, "Its horns close on a wedge.");
        versus(Formation::Crescent, Formation::Line, false, "A line beats a crescent's horns.");
        versus(Formation::Circle, Formation::Line, false, "A circle attacks poorly.");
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
            ridden(Formation::Circle, true, "A circle has no back.");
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
            // The ring: big foes that many men can come at from all round. One giant to four men (three to twelve).
            const int giants = std::max(1, n / 4);
            const auto ring = [&](Formation f, bool right, const std::string& shows) {
                Scenario s;
                s.name = std::string(formationWord(f)) + (right ? ": right, round big foes" : ": at big foes");
                s.shows = shows;
                s.expect = right ? "a>=65" : "";
                s.note = "The foot march on " + std::to_string(giants) + (giants > 1 ? " giants" : " giant") + " who come at them.";
                s.a = body(formationWord(f), foot, n, f, marchOn());
                s.b = side(giants > 1 ? "giants" : "a giant", {squad(T::Giants, giants, Formation::Line, 0, 0, {marchOn()})});
                why.add(s);
            };
            ring(Formation::Encircle, true, "A ring round a big foe.");
            ring(Formation::Line, false, "A line at a big foe.");
            ring(Formation::DoubleLine, false, "Two ranks at a big foe.");
        }

        // ---- how they clash: the same light foot against one line of as many, differently split and sent
        if (n > 12) continue;  // (one squad in one rank is the foe: at 6 and at 12)
        Group& clash = l.group("clash-" + size, "How they clash, " + size + " v " + size,
                               "Side A's light foot as one line, three groups or two halves, against one line of as many that holds, stands with no order, or marches on them. "
                               "One line against the line is the control (a mirror when the line marches on). The flank moves are the flank groups.");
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
        }

        // ---- flank and rear: part of an equal force on the flank, a reserve, a march round the end, and what position is worth
        Group& flank = l.group("flank-" + size, "Flank and rear, " + size + " a side",
                               "Light foot. Side A turns a flank or a back of side B's line; what each way of doing it wins, how long it takes and what it costs.");
        const int half = n / 2, third = n / 3;
        const auto fl = [&](const std::string& name, const std::string& shows, const std::string& expect, const std::string& note, SideSpec a, SideSpec b) {
            Scenario s;
            s.name = name, s.shows = shows, s.expect = expect, s.note = note;
            s.a = std::move(a), s.b = std::move(b);
            flank.add(s);
        };
        const SideSpec holds = side("line holds", {squad(foot, n, Formation::Line, 0, 0, {hold()})});
        const SideSpec comes = side("line marches on", {squad(foot, n, Formation::Line, 0, 0, {marchOn()})});
        // (a) Equal numbers: half pins the front, half lands on the flank at the same moment.
        fl("front and flank together v line holds", "Front and flank at the same moment.", "a>=65",
           "Half march on the line's front; half, set out on its flank as far from its end as the front is from its face, are ordered at it at the same time.",
           side("front and flank", {squad(foot, half, Formation::Line, 0, 0, {marchOn()}), squad(foot, half, Formation::Line, hw + 28, 30, {attack(0)}, 90)}), holds);
        {
            // Against a line that comes on: the front stands a little forward to take it; the other half wait on the wing and
            // are ordered at the line between three and four seconds before it meets the front (it meets it at about ten and
            // a half seconds; the front of half its number is beaten in about three, so the flank must land with the first
            // blows: sent a second and a half later it wins half as often).
            Step go = attack(0, Step::When::Time);
            go.after = 6.8;
            fl("front and flank together v line marches on", "Hold its front; strike its flank.", "a>=65",
               "Half stand in the hold stance a little forward; half wait on the wing six metres off their end and are ordered at the line as it reaches the front.",
               side("front and flank", {squad(foot, half, Formation::Line, 0, 4, {hold()}), squad(foot, half, Formation::Line, hw + 6, 2, {hold(), go}, 90)}), comes);
        }
        // (b) What position is worth: a line locked with the line, and a third as many more from 12 m at the first blow.
        {
            // (The extra men come from out of the line's sight and land two or three seconds after the first blow: a few men
            // waiting within 15 m of a whole line are outnumbered and break where they stand.)
            Step go = attack(0, Step::When::Time);
            go.after = 5;
            const SquadSpec front = squad(foot, n, Formation::Line, 0, 0, {marchOn()});
            fl("line v line holds, no more men", "Line against line: the control.", "", "A line marches on a line that holds.", side("line", {front}), holds);
            fl("a third more at the front", "More men behind the front.", "", "A line marches on a line that holds; a third as many more march on it eight metres behind the line.",
               side("line + third behind", {front, squad(foot, third, Formation::Line, 0, -8, {marchOn()})}), holds);
            fl("a third more in the flank", "The same men in its flank.", "a>=65", "A line marches on a line that holds; a third as many more come from 24 m off its end, to land as the lines lock.",
               side("line + third in the flank", {front, squad(foot, third, Formation::Line, hw + 24, 30, {hold(), go}, 90)}), holds);
            fl("a third more in the back", "The same men at its back.", "a>=65", "A line marches on a line that holds; a third as many more come from 24 m behind it, to land as the lines lock.",
               side("line + third in the back", {front, squad(foot, third, Formation::Line, 0, 54, {hold(), go}, 180)}), holds);
            // (e) The same third in the flank of two ranks and of a wedge that hold, each locked with its like.
            for (Formation f : {Formation::DoubleLine, Formation::Wedge}) {
                const std::string word = f == Formation::DoubleLine ? "two ranks" : "a wedge";
                const double w = f == Formation::DoubleLine ? ((n + 1) / 2 - 1) * gap / 2 : (third + 1) * gap / 2;
                fl("a third more in the flank of " + word, "A flank attack on " + word + ".", "a>=65",
                   "The same formation marches on " + word + " that hold; a third as many more come from 24 m off their flank, to land as the two lock.",
                   side(std::string(formationWord(f)) + " + third in the flank", {squad(foot, n, f, 0, 0, {marchOn()}), squad(foot, third, Formation::Line, w + 24, 30, {hold(), go}, 90)}),
                   side(std::string(formationWord(f)) + " holds", {squad(foot, n, f, 0, 0, {hold()})}));
            }
        }
        // (c) A reserve: most in front, two men close behind the right end, sent round the end of a line that comes on. A
        // front much narrower than the line is lapped at both ends and beaten in about three seconds, and a reserve two
        // metres behind it needs about three to get round: so the reserve is small, close, and sent no later than the
        // first blow. From farther back, or later, it lands on a front already beaten.
        {
            const int back = std::max(2, n / 6), front = n - back;  // (two of six, two of twelve: the front must not be much the narrower)
            const double rx = (front - 1) * gap / 2;  // behind the front's right end
            const Step in = attack(0, Step::When::Done);
            const auto reserve = [&](const std::string& name, const std::string& shows, const std::string& expect, const std::string& note, double behind, Step round) {
                fl(name, shows, expect, note,
                   side("front + reserve", {squad(foot, front, Formation::Line, 0, 0, {marchOn()}), squad(foot, back, Formation::Line, rx + 2, -behind, {advance(rx + 2, 30 - behind), round, in})}), comes);
            };
            Step early = advanceOn(0, -(hw + 2), 2, 90, Step::When::Time, 5);  // (the lines meet at about seven seconds)
            reserve("a reserve close behind, sent as the lines close", "Send the reserve before the clash.", "a>=60",
                    "All but two in a line march on a line that marches on them; two follow two metres behind their right end and, two seconds before the lines meet, are marched round the line's end and ordered at it.",
                    2, early);
            reserve("a reserve close behind, sent at the first blow", "At the first blow is late.", "",
                    "The same, but the reserve is sent round at the first blow.", 2, advanceOn(0, -(hw + 2), -1.5, 90, Step::When::Contact, 0));
            reserve("a reserve far behind, sent late", "A reserve far back comes too late.", "",
                    "The same, but the reserve follows 12 m behind and is sent four seconds after the first blow.", 12, advanceOn(0, -(hw + 2), -1.5, 90, Step::When::Contact, 4));
        }
        // (d) Round the end: half go wide round the line's end to its back; the front goes in when they are there, or at once.
        {
            const Step wide = advance(hw + 12, 37, 180, Step::When::Start, 0, true);  // 7 m clear of the end, 7 m behind the line
            const Step in = attack(0, Step::When::Done);
            Step wait = marchOn();
            wait.when = Step::When::Time, wait.after = 10;  // (the way round is the longer by about ten seconds)
            fl("round the end, the front waits", "The front waits; both strike together.", "a>=65",
               "Half force-march wide round the end of a line that holds to behind it and are ordered at it; the other half march on its front ten seconds later, to arrive as they do.",
               side("half round the end", {squad(foot, half, Formation::Line, 0, 0, {wait}), squad(foot, half, Formation::Line, hw + 6, 0, {wide, in})}), holds);
            fl("round the end, the front goes at once", "The front alone is beaten first.", "",
               "The same, but the front half march on the line at once and meet it alone.",
               side("half round the end", {squad(foot, half, Formation::Line, 0, 0, {marchOn()}), squad(foot, half, Formation::Line, hw + 6, 0, {wide, in})}), holds);
        }
        // (f) The posted stance: a line whose march has ended keeps that ground, comes out at the first body within 20 m of
        // it and helps the next squad within 40 m (world_tactics.cpp). It is not fixed as a line told to hold is: marched
        // on from two sides it comes out and beats the nearer half before the other arrives. Against it the flank attack
        // is the one for a line that comes on: a front that waits for it in the hold stance, and the flank body close
        // by, sent as the line comes out (at two seconds 71 and 95%; the moment is narrow and differs with the size: docs/BALANCE.md).
        {
            Step front = marchOn();
            front.foe = 0;
            const SquadSpec posted = squad(foot, n, Formation::Line, 0, -2, {advance(0, 0)});
            const SideSpec line = side("line posted", {posted});
            const SquadSpec all = squad(foot, n, Formation::Line, 0, 0, {front});
            fl("line v line posted, no more men", "A posted line comes out to meet it.", "",
               "A line marches on the same line posted (it has marched two metres to its ground): the posted line comes out as the line comes within 20 m.",
               side("line", {all}), line);
            fl("front and flank from afar v line posted", "A posted line beats them one by one.", "",
               "Half march on the posted line's front and half on its flank from 30 m, as against the line that holds: it comes out at the nearer half first.",
               side("front and flank", {squad(foot, half, Formation::Line, 0, 0, {front}), squad(foot, half, Formation::Line, hw + 28, 30, {attack(0)}, 90)}), line);
            Step go = attack(0, Step::When::Time);
            go.after = 2;
            fl("front waits, flank strikes as the posted line comes out", "Draw it out; strike its flank.", "a>=65",
               "Half stand in the hold stance 16 m before the posted line, which comes out at them; half wait six metres off their end and are ordered at it two seconds on.",
               side("front and flank", {squad(foot, half, Formation::Line, 0, 14, {hold()}), squad(foot, half, Formation::Line, hw + 6, 12, {hold(), go}, 90)}), line);
            Step late = attack(0, Step::When::Time);
            late.after = 5;
            fl("a third more at the front of a posted line", "More men at a posted line's front.", "",
               "A line marches on the posted line; a third as many more march on it eight metres behind.", side("line + third behind", {all, squad(foot, third, Formation::Line, 0, -8, {front})}), line);
            fl("a third more in the flank of a posted line", "The same men in its flank.", "",
               "A line marches on the posted line; a third as many more come from 24 m off its end.", side("line + third in the flank", {all, squad(foot, third, Formation::Line, hw + 24, 30, {hold(), late}, 90)}),
               line);
        }
    }
}

}  // namespace illyria::game::lab
