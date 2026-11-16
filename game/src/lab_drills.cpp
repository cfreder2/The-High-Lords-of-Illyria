// The tactics lab's drills (lab.h): the scenarios of the table a player is offered on the title menu, from simple to
// hard, and what the runner measured for them (lab_spread.inc, written by `illyria_tacticslab --spread`).
//
// A drill is data: a scenario of the table by its group and name, the side he commands, three short lines. Nothing here
// changes a scenario: the same fight is the runner's and the player's. tests/test_lab.cpp holds every name to the table.
#include <cstring>

#include "illyria/game/lab.h"

namespace illyria::game::lab {

namespace {

Drill drill(const char* group, const char* scenario, const char* name, const char* shows, const char* brief, int side = 0) {
    Drill d;
    d.group = group, d.scenario = scenario, d.name = name, d.shows = shows, d.brief = brief, d.side = side;
    d.refGroup = group, d.refScenario = scenario, d.refSide = side;
    return d;
}

// His men stand in a wrong formation: the right one is his to pick. Measured beside the right one played by script.
Drill choice(const char* group, const char* scenario, int side, const char* name, const char* shows, const char* brief, const char* refGroup,
             const char* refScenario, int refSide) {
    Drill d = drill(group, scenario, name, shows, brief, side);
    d.choose = true;
    d.refGroup = refGroup, d.refScenario = refScenario, d.refSide = refSide;
    return d;
}

std::vector<Drill> listed() {
    std::vector<Drill> l;
    // --- Who beats whom ------------------------------------------------------------------------------------------
    l.push_back(drill("fast-ranged", "6 light horse at 6 bowmen", "Riders at bowmen", "Horse ride bowmen down.", "Order your riders at the bowmen."));
    l.push_back(drill("fast-ranged", "6 light horse at 6 bowmen, 3 pikes in front", "Riders at pikes", "Pikes in front stop horse.",
                      "Three pikes stand before the bowmen. Try it."));
    l.push_back(drill("high-ground", "6 light foot attack 6 up a 1 in 8 slope", "The hill", "The high ground wins.", "You are above them. Stay there.", 1));
    l.push_back(drill("woods", "6 light foot at 6 bowmen, in woods", "The wood", "In a wood arrows miss.", "Go at the bowmen through the wood."));
    // --- Formations: he picks -------------------------------------------------------------------------------------
    l.push_back(choice("forms-6-light-meet", "DoubleLine v Wedge", 1, "Against two ranks", "A wide line wraps two ranks.",
                       "Pick a formation, then meet them.", "forms-6-light-meet", "Line v DoubleLine", 0));
    l.push_back(choice("forms-6-light-meet", "Line v Wedge", 0, "Against a wedge", "Two ranks hold a wedge.", "Pick a formation, then meet them.",
                       "forms-6-light-meet", "DoubleLine v Wedge", 0));
    l.push_back(choice("forms-6-light-meet", "Line v DoubleLine", 1, "Against a line", "A wedge breaks a single line.", "Pick a formation, then meet them.",
                       "forms-6-light-meet", "Line v Wedge", 1));
    l.push_back(choice("forms-6-light-meet", "Wedge v Vee", 0, "Against a V", "A line beats a V.", "Pick a formation, then meet them.", "forms-6-light-meet",
                       "Line v Vee", 0));
    l.push_back(choice("purpose-6", "Line: ridden round", 0, "Horse all round", "A square has no back.", "Pick a formation and hold.", "purpose-6",
                       "Box: right, ridden round", 0));
    l.push_back(choice("purpose-6", "DoubleLine: under arrows", 0, "Crossing a bowshot", "Loose order: arrows miss.", "Pick a formation, then go at the bowmen.",
                       "purpose-6", "Loose: right, under arrows", 0));
    l.push_back(drill("shield-wall", "6 bowmen in front of 6 shields", "Shields and bows", "Shields in front save bowmen.",
                      "Thirty seconds under arrows. Put the shields in front.", 0));
    l.back().refScenario = "6 bowmen behind 6 shields, closed";
    // --- The flank: when ------------------------------------------------------------------------------------------
    l.push_back(drill("flank-6", "front and flank together v line holds", "Front and flank", "Front and flank land together.",
                      "Their line holds. Send both squads to land together."));
    l.push_back(drill("clash-6", "two halves v line holds", "Two halves", "Two halves lap both ends.", "Their line holds. Go in as two halves."));
    l.push_back(drill("flank-6", "round the end, the front waits", "Round the end", "The front waits for the flank.",
                      "Send one squad round to their back. Hold the other until it is there."));
    l.push_back(drill("flank-6", "front and flank together v line marches on", "They come on", "Hold the front; strike the flank.",
                      "They come at you. Hold the front; send the flank as they close."));
    l.push_back(drill("flank-6", "a reserve close behind, sent as the lines close", "The reserve", "Send the reserve early.",
                      "They come at you. Send the two behind round their end, early."));
    l.push_back(drill("flank-6", "front and flank from afar v line posted", "A posted line", "A posted line comes out.",
                      "Their line is posted: it comes out at the first of you in reach."));
    l.push_back(drill("flank-6", "front waits, flank strikes as the posted line comes out", "Draw it out", "Draw it out; strike the flank.",
                      "Hold the front. Send the flank as their line comes out."));
    // --- The same, twelve a side ----------------------------------------------------------------------------------
    l.push_back(choice("forms-12-light-meet", "Line v Wedge", 0, "A wedge of twelve", "Two ranks hold a wedge.", "Pick a formation, then meet them.",
                       "forms-12-light-meet", "DoubleLine v Wedge", 0));
    l.push_back(drill("flank-12", "front and flank together v line holds", "Flank, twelve a side", "Front and flank land together.",
                      "Their line holds. Send both squads to land together."));
    l.push_back(drill("flank-12", "front waits, flank strikes as the posted line comes out", "Draw it out, twelve", "Draw it out; strike the flank.",
                      "Hold the front. Send the flank as their line comes out."));
    return l;
}

const Spread kSpread[] = {
#include "lab_spread.inc"
    {nullptr, nullptr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};

}  // namespace

std::string sideWords(const Scenario& sc, int side) {
    const SideSpec& s = side == 0 ? sc.a : sc.b;
    // A side named for its formation alone (the formation groups): its men and the formation, in the game's words.
    for (Formation f : {Formation::Line, Formation::DoubleLine, Formation::Box, Formation::Wedge, Formation::Loose, Formation::Encircle, Formation::Vee}) {
        if (s.label != formationWord(f) || s.squads.empty()) continue;
        int n = 0;
        for (const SquadSpec& q : s.squads) n += q.n;
        std::string words = std::to_string(n) + " " + sim::unitTypeName(s.squads.front().type) + ", " + formationName(f);
        for (char& c : words) c = c >= 'A' && c <= 'Z' && c != 'V' ? static_cast<char>(c - 'A' + 'a') : c;
        return words;
    }
    return s.label;
}

const std::vector<Drill>& drills() {
    // (Of what is in the game: a drill of a scenario that fields a flier is not offered while fliers are out, offered.)
    static const std::vector<Drill> l = [] {
        std::vector<Drill> all = listed(), kept;
        for (Drill& d : all) {
            const Scenario* sc = table().find(d.group, d.scenario);
            const Scenario* ref = table().find(d.refGroup, d.refScenario);
            if ((!sc || offered(*sc)) && (!ref || offered(*ref))) kept.push_back(std::move(d));
        }
        return kept;
    }();
    return l;
}

const Spread* spreadOf(const std::string& group, const std::string& scenario) {
    for (const Spread* s = kSpread; s->group != nullptr; ++s)
        if (group == s->group && scenario == s->scenario) return s;
    return nullptr;
}

}  // namespace illyria::game::lab
