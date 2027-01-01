// The squad cards (game/include/illyria/game/card_layout.h, card_face.h): one row when the squads fit, two compact rows
// in a wide window, pages only past that; the cards together from the left, the lord first; every card and
// the "+N more" cell under the press that is on it; the card's slots clear of its name.
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "illyria/game/card_face.h"
#include "illyria/game/card_layout.h"
#include "test.h"

using namespace illyria::game;

// None is ever left out of reach, whatever the window and the number of squads.
TEST(card_layout_never_drops_a_squad) {
    for (const float w : {390.0f, 640.0f, 1000.0f, 1280.0f, 1600.0f, 1920.0f, 2600.0f}) {
        for (int n = 0; n <= 80; ++n) {
            const CardLayout l = layoutCards(n, w - 16, cardRowsFor(w));
            CHECK(l.columns >= 1 && l.rows >= 1 && l.rows <= cardRowsFor(w));
            CHECK(l.width >= 56 && l.width <= 72);
            CHECK(l.columns * l.width + (l.columns - 1) * kCardGap <= w - 16 + 0.01f || l.columns == 1);  // a row fits the room
            CHECK(l.perPage >= 1 || n == 0);
            CHECK(l.pages * l.perPage >= n);
            CHECK(l.perPage + (l.paged ? 1 : 0) <= l.rows * l.columns);
            if (!l.paged) CHECK(l.pages == 1 && l.perPage == n);
            CHECK(l.compact == (l.rows == 2));
            CHECK(l.height == (l.compact ? kCardCompactH : kCardH));
        }
    }
}

TEST(card_hits_both_rows_and_the_more_cell) {
    const float x0 = 8, y0 = 800;
    // Two rows, not paged: a press in the middle of each card's cell is that card; the gap between the rows is none.
    CardLayout l = layoutCards(30, 1600 - 16, 2);
    for (int k = 0; k < 30; ++k) {
        const CardRect r = cardCellRect(l, cardCell(l, 30, 0, k), x0, y0);
        const CardHit hit = cardAt(l, 30, 0, x0, y0, r.x + r.w / 2, r.y + r.h / 2);
        CHECK(hit.what == CardHit::Card && hit.card == k);
    }
    CardRect first = cardCellRect(l, 0, x0, y0), second = cardCellRect(l, l.columns, x0, y0);
    CHECK(second.y == first.y + kCardCompactH + kCardGap && second.x == first.x);
    CHECK(cardAt(l, 30, 0, x0, y0, first.x + 5, first.y + kCardCompactH + 2).what == CardHit::None);  // between the rows
    CHECK(cardAt(l, 30, 0, x0, y0, first.x + 5, first.y + 5).card == 0);
    CHECK(cardAt(l, 30, 0, x0, y0, second.x + 5, second.y + 5).card == l.columns);
    CHECK(cardAt(l, 30, 0, x0, y0, first.x + 5, y0 - 1).what == CardHit::None);
    CHECK(cardAt(l, 30, 0, x0, y0, cardCellRect(l, 30, x0, y0).x + 5, second.y + 5).what == CardHit::None);  // an empty cell, past the last
    // Paged (60 at 1280): the last cell is "+N more"; its ends are the arrows, its middle the next page, round.
    l = layoutCards(60, 1280 - 16, 2);
    CHECK(l.paged && l.pages == 2);
    const CardRect pager = cardPagerRect(l, x0, y0);
    CHECK(pager.y == y0 + kCardCompactH + kCardGap);  // (the second row)
    CHECK(cardAt(l, 60, 0, x0, y0, pager.x + 4, pager.y + 10).what == CardHit::Back);
    CHECK(cardAt(l, 60, 0, x0, y0, pager.x + pager.w - 4, pager.y + 10).what == CardHit::On);
    CHECK(cardAt(l, 60, 0, x0, y0, pager.x + pager.w / 2, pager.y + 10).what == CardHit::More);
    CHECK(cardPageAfter(l, 0, CardHit::More) == 1 && cardPageAfter(l, 1, CardHit::More) == 0);
    CHECK(cardPageAfter(l, 0, CardHit::Back) == 0 && cardPageAfter(l, 1, CardHit::Back) == 0);
    CHECK(cardPageAfter(l, 0, CardHit::On) == 1 && cardPageAfter(l, 1, CardHit::On) == 1);
    CHECK(cardsElsewhere(l, 60, 0) == 60 - l.perPage && cardsElsewhere(l, 60, 1) == l.perPage);
    // Each page's cards are under their own cells, in both rows; the other page's are not there.
    for (int page = 0; page < l.pages; ++page)
        for (int k = 0; k < 60; ++k) {
            const int cell = cardCell(l, 60, page, k);
            CHECK((cell >= 0) == (k / l.perPage == page));
            if (cell < 0) continue;
            const CardRect r = cardCellRect(l, cell, x0, y0);
            const CardHit hit = cardAt(l, 60, page, x0, y0, r.x + 2, r.y + r.h - 2);
            CHECK(hit.what == CardHit::Card && hit.card == k);
        }
    // A phone's one row: the pager is its last cell.
    l = layoutCards(8, 390 - 16, 1);
    const CardRect phone = cardPagerRect(l, x0, y0);
    CHECK(phone.y == y0 && phone.x + phone.w <= 390 - 8 + 0.01f);
    CHECK(cardAt(l, 8, 0, x0, y0, phone.x + phone.w / 2, y0 + 30).what == CardHit::More);
    CHECK(cardAt(l, 8, 0, x0, y0, x0 + 5, y0 + 30).card == 0);
}

// The lord is the first card and foot come next, whatever the muster; and nothing stands apart from the rest.
TEST(cards_stand_together_the_lord_first) {
    const std::vector<std::string> types = {"Archers", "Catapults", "Light Infantry", "Hero", "Wizards", "Light Cavalry", "Heavy Infantry"};
    std::vector<int> ranks;
    for (const std::string& t : types) ranks.push_back(cardRoleRank(t));
    CHECK(cardOrder(ranks) == (std::vector<int>{3, 2, 6, 0, 5, 4, 1}));
    const CardLayout l = layoutCards(7, 1600 - 16, 2);
    for (int k = 0; k < 7; ++k) CHECK(cardCell(l, 7, 0, k) == k);
}

// The picture, the bar and the frame of every size of card: inside it, and clear of one another.
TEST(card_face_fits_its_card) {
    for (const float w : kCardWidths)
        for (const float h : {kCardH, kCardCompactH}) {
            const CardFace f = cardFace(w, h);
            CHECK(f.face >= 34 && f.faceX >= f.rim && f.faceY >= f.rim - 0.01f && f.faceY + f.face <= f.barY + 0.01f);
            CHECK(f.barX >= f.rim && f.barX + f.barW <= w - f.rim && f.barY + f.barH <= h - f.rim);
        }
}
