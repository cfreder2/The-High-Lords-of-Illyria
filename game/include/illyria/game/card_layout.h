#pragma once

// Where the squad cards of the HUD go (game/native/hud.cpp). Every squad gets a card, always.
//
//  - A card is a soldier's picture in an iron frame (card_face.h). One row of full cards (84 points tall) when the
//    squads fit in one, the card narrowing a step or two first (72, 64, 56 points).
//  - A wide window (kCardTwoRowWidth points or more) takes a SECOND row when one will not do, of compact cards.
//  - Only when two rows overflow does the strip page: the last cell is "+N" with its arrows.
//  - A narrow window keeps one row of full cards and pages.
//
// They stand together from the left, always: the lord first, then foot, bows, horse, and the rare ones (grenadiers,
// wizards and the other oddities, catapults), the order within a role as mustered. So the lord is always the bottom
// left card, and no card is ever on the other side of the screen.

#include <algorithm>
#include <string>
#include <vector>

namespace illyria::game {

struct CardLayout {
    float width = 72;     // one card
    float height = 84;    // and its height: kCardH, or kCardCompactH in a strip of two rows
    int rows = 1;         // rows of cards in the strip
    int columns = 0;      // cards in a row
    int perPage = 0;      // cards on a page (all of them unless paged)
    int pages = 1;
    bool paged = false;   // the last cell of the last row holds the page arrows
    bool compact = false; // the compact card (two rows)
};

constexpr float kCardGap = 6;
constexpr float kCardWidths[] = {72, 64, 56};  // the card's steps, widest first
constexpr float kCardH = 84, kCardCompactH = 60;
constexpr int kCardMaxRows = 2;
constexpr float kCardTwoRowWidth = 900;  // a window this wide (points) or wider may take a second row
constexpr float kCardPagerArrow = 18;    // the "+N" cell: this much at each end is an arrow, the middle turns the page on

// The rows a window of that width may use: two on a desktop, one on a phone or a narrow window.
inline int cardRowsFor(float windowWidth) { return windowWidth >= kCardTwoRowWidth ? 2 : 1; }

// `count` cards in `avail` points of width (the screen less its margins), in at most `maxRows` rows
// (cardRowsFor of the window).
inline CardLayout layoutCards(int count, float avail, int maxRows = kCardMaxRows) {
    CardLayout out;
    count = std::max(count, 0);
    const auto columnsAt = [&](float width) { return std::max(1, static_cast<int>((avail + kCardGap) / (width + kCardGap))); };
    const auto shape = [&](int rows) {
        out.rows = rows;
        out.compact = rows > 1;
        out.height = out.compact ? kCardCompactH : kCardH;
    };
    // Rows first, widest card first: one row of full cards, one of narrower, then two rows of full width, and so on.
    maxRows = std::clamp(maxRows, 1, kCardMaxRows);
    for (int rows = 1; rows <= maxRows; ++rows)
        for (const float width : kCardWidths) {
            const int columns = columnsAt(width);
            if (columns * rows >= count) {
                out.width = width;
                shape(std::max(1, (count + columns - 1) / columns));  // (rows in use: no empty row's worth of space)
                out.columns = columns;
                out.perPage = count;
                out.pages = 1;
                return out;
            }
        }
    // Too many even so: the narrowest card, the most rows, a page at a time; the last cell is the arrows.
    out.width = kCardWidths[sizeof kCardWidths / sizeof *kCardWidths - 1];
    shape(maxRows);
    out.columns = columnsAt(out.width);
    out.paged = true;
    out.perPage = std::max(1, out.rows * out.columns - 1);
    out.pages = (count + out.perPage - 1) / out.perPage;
    return out;
}

// --- The order ----------------------------------------------------------------------------------------------------

// A squad's place in the strip by what it is (its type's name, sim::unitTypeName; the state JSON's "type"): the lord,
// foot, bows, horse, dwarves of the satchel, magic and beasts, engines. A type not named here is foot.
inline int cardRoleRank(const std::string& type) {
    static const char* const kBows[] = {"Archers"};
    static const char* const kHorse[] = {"Light Cavalry", "Heavy Cavalry", "Wolf Riders", "Elephants", "Unicorns", "Griffins", "Pegasi"};
    static const char* const kDwarf[] = {"Dwarven Grenadiers", "Dwarven Legion"};
    static const char* const kMagic[] = {"Wizards", "Journeymen", "Dragons", "Devils", "Demons", "Archons"};
    const auto in = [&](const char* const* list, size_t n) { return std::any_of(list, list + n, [&](const char* s) { return type == s; }); };
    if (type == "Hero") return 0;
    if (type == "Catapults") return 6;
    if (in(kMagic, sizeof kMagic / sizeof *kMagic)) return 5;
    if (in(kDwarf, sizeof kDwarf / sizeof *kDwarf)) return 4;
    if (in(kHorse, sizeof kHorse / sizeof *kHorse)) return 3;
    if (in(kBows, sizeof kBows / sizeof *kBows)) return 2;
    return 1;
}

// The cards' order: positions into `ranks` (one a squad, as mustered), by rank, the muster's order kept within one.
inline std::vector<int> cardOrder(const std::vector<int>& ranks) {
    std::vector<int> order(ranks.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return ranks[static_cast<size_t>(a)] < ranks[static_cast<size_t>(b)]; });
    return order;
}

// --- Cells and hits -----------------------------------------------------------------------------------------------

// The cell (row * columns + column) of the k-th card in order, on `page`; -1 when it is on another page.
inline int cardCell(const CardLayout& l, int count, int page, int k) {
    if (k < 0 || k >= count || l.columns <= 0) return -1;
    if (!l.paged) return k;
    return k / l.perPage == page ? k % l.perPage : -1;
}

struct CardRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// The strip's height, and a cell's rectangle with the strip's top left at (x0, y0).
inline float cardStripHeight(const CardLayout& l) { return static_cast<float>(l.rows) * l.height + static_cast<float>(l.rows - 1) * kCardGap; }
inline CardRect cardCellRect(const CardLayout& l, int cell, float x0, float y0) {
    const int columns = std::max(1, l.columns);
    return {x0 + static_cast<float>(cell % columns) * (l.width + kCardGap), y0 + static_cast<float>(cell / columns) * (l.height + kCardGap), l.width, l.height};
}
// The "+N" cell of a paged strip: the last cell. Its left end is the arrow back, its right end the arrow on, and
// the middle turns to the next page (round to the first after the last), so a press anywhere on it does something.
inline CardRect cardPagerRect(const CardLayout& l, float x0, float y0) { return cardCellRect(l, l.rows * l.columns - 1, x0, y0); }
// How many squads are on other pages than this one: the N of "+N".
inline int cardsElsewhere(const CardLayout& l, int count, int page) {
    return l.paged ? count - std::clamp(count - page * l.perPage, 0, l.perPage) : 0;
}

struct CardHit {
    enum What { None, Card, Back, On, More } what = None;
    int card = -1;  // Card: which, in order
};
inline CardHit cardAt(const CardLayout& l, int count, int page, float x0, float y0, float px, float py) {
    if (l.paged) {
        if (const CardRect r = cardPagerRect(l, x0, y0); r.has(px, py))
            return {px < r.x + kCardPagerArrow ? CardHit::Back : px >= r.x + r.w - kCardPagerArrow ? CardHit::On : CardHit::More, -1};
    }
    for (int k = 0; k < count; ++k) {
        const int cell = cardCell(l, count, page, k);
        if (cell >= 0 && cardCellRect(l, cell, x0, y0).has(px, py)) return {CardHit::Card, k};
    }
    return {};
}
// The page after a press on the pager: Back and On stop at the ends, More goes round.
inline int cardPageAfter(const CardLayout& l, int page, CardHit::What what) {
    const int last = std::max(0, l.pages - 1);
    if (what == CardHit::Back) return std::max(0, page - 1);
    if (what == CardHit::On) return std::min(last, page + 1);
    if (what == CardHit::More) return page >= last ? 0 : page + 1;
    return std::clamp(page, 0, last);
}

}  // namespace illyria::game
