#pragma once

// The first battle: Oakhaven Ford against an Easy computer, taken a step at a time (docs/GAME_DESIGN.md §4.1.4a). Each step
// is one line of what to do, the cards it is about and a place on the ground; it is done when the player's men are where it
// asked, however he ordered it. It only reads the battle: nothing is done for him, and he may play it his own way.

#include <string>
#include <vector>

#include "illyria/game/battle.h"

namespace illyria::game {

class FirstBattle {
public:
    enum class Step : uint8_t { Pick, Line, Bows, Begin, Shoot, Isle, Hold, Count };

    // The battle it is fought in: the Ford, twenty named men (SkirmishSetup::few) against more and weaker, who come in waves.
    static SkirmishSetup setup();

    // On to the next step while this one is done; back to the isle when nobody holds it. True when the step changed.
    bool update(const Battle& b);
    Step step() const { return step_; }

    std::string text() const;
    // The squads (indices of Battle::squads) the step is about: their cards glow.
    std::vector<int> squads(const Battle& b) const;
    // Where the step sends them; false when it sends nobody.
    bool mark(const Battle& b, V3& at) const;

private:
    bool done(const Battle& b) const;
    Step step_ = Step::Pick;
    uint32_t since_ = 0;  // the tick the step began
    int seen_ = 0;        // the most foes at the pole at once
};

}  // namespace illyria::game
