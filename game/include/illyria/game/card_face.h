#pragma once

// What a squad's card shows and where (game/native/hud.cpp draws it; card_layout.h places the cards). A card is a
// soldier of the squad in its own colours, in an iron frame, and no words; the squad's name, count and history are in the
// line over the cards while the pointer is on it. Each mark has ONE place:
//
//   +-------------+
//   |*        [S] |   left:   rank, a gold stud a step (1-3; recruits none)
//   |*  picture   |   right:  the state, one sign, the most urgent of (cardStatus): a white flag and the seconds to its
//   |             |           rally, a fuse, a call for help, on its way to one, guard, hold, idle
//   |c 3          |   foot:   what it has left to throw, a sign and a number ("sat", "ammo", "holdFire")
//   |||||||||||   |   bar:    a notch for every man, dark where one has fallen; a man alone: his health
//   +-------------+
//
// A counted store over 24 is not shown until it is down to a quarter, unless it was bought (the fire option's arrows).

#include <algorithm>
#include <string>
#include <vector>

namespace illyria::game {

struct CardFacts {
    int rallyIn = 0;  // broken: seconds to the rally, -1 while it cannot, 0 not broken
    bool calling = false, answering = false, hold = false, posted = false, idle = false, holdFire = false;
    bool guarding = false, guarded = false;  // on guard duty (Command::Guard); a squad that someone guards
    bool lit = false;                         // a man of it runs with a satchel's fuse lit (the satchel run)
    int sat = 0, satMax = 0, ammo = 0, ammoMax = 0;
    bool bought = false;  // the counted store is the fire option's: always shown
    int rank = 0;
};

enum class CardStatus { None, Broken, Lit, Calling, Answering, Guarding, Hold, Posted, Guarded, Idle };

inline CardStatus cardStatus(const CardFacts& f) {
    if (f.rallyIn != 0) return CardStatus::Broken;
    if (f.lit) return CardStatus::Lit;
    if (f.calling) return CardStatus::Calling;
    if (f.answering) return CardStatus::Answering;
    if (f.guarding) return CardStatus::Guarding;
    if (f.hold) return CardStatus::Hold;
    if (f.posted) return CardStatus::Posted;
    if (f.guarded) return CardStatus::Guarded;
    if (f.idle) return CardStatus::Idle;
    return CardStatus::None;
}
inline std::string cardStatusWord(const CardFacts& f) {
    switch (cardStatus(f)) {
        case CardStatus::Broken: return f.rallyIn > 0 ? std::to_string(f.rallyIn) + "s" : "--";
        case CardStatus::Lit: return "FUSE LIT";
        case CardStatus::Calling: return "HELP";
        case CardStatus::Answering: return "ANSWER";
        case CardStatus::Guarding: return "GUARD";
        case CardStatus::Hold: return "HOLD";
        case CardStatus::Posted: return "POSTED";
        case CardStatus::Guarded: return "GUARDED";
        case CardStatus::Idle: return "IDLE";
        case CardStatus::None: break;
    }
    return "";
}

// The state in words, for the line over the cards.
inline std::string cardStatusSays(const CardFacts& f) {
    switch (cardStatus(f)) {
        case CardStatus::Broken: return f.rallyIn > 0 ? "running: rallies in " + std::to_string(f.rallyIn) + " s" : "running from a foe";
        case CardStatus::Lit: return "fuse lit";
        case CardStatus::Calling: return "calls for help";
        case CardStatus::Answering: return "on its way to help";
        case CardStatus::Guarding: return "on guard";
        case CardStatus::Hold: return "holds its ground";
        case CardStatus::Posted: return "keeps its post";
        case CardStatus::Guarded: return "guarded";
        case CardStatus::Idle: return "idle";
        case CardStatus::None: break;
    }
    return "";
}

// The counter slot's two numbers: shown at all, and what.
inline bool cardShowsSatchels(const CardFacts& f) { return f.satMax > 0; }
inline bool cardShowsAmmo(const CardFacts& f) { return f.ammoMax > 0 && (f.bought || f.ammoMax <= 24 || f.ammo * 4 <= f.ammoMax); }
inline int cardRankPips(const CardFacts& f) { return std::clamp(f.rank, 0, 3); }

// Where each thing is in a card `cw` by `ch`, from the card's top left.
struct CardFace {
    float rim = 5;                       // the frame's width
    float face = 0, faceX = 0, faceY = 0;  // the picture, a square
    float barX = 0, barY = 0, barW = 0, barH = 8;
    float mark = 20;                     // the state's sign, a side
};
inline CardFace cardFace(float cw, float ch) {
    CardFace f;
    f.barX = f.rim + 1, f.barW = cw - 2 * f.barX;
    f.barY = ch - f.rim - f.barH - 2;
    f.face = std::min(cw - 2 * f.rim, f.barY - f.rim);
    f.faceX = (cw - f.face) / 2, f.faceY = f.barY - f.face;
    f.mark = ch < 70 ? 16.0f : 20.0f;
    return f;
}

}  // namespace illyria::game
