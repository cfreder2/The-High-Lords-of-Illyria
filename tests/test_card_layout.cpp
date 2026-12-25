// The squad cards (game/include/illyria/game/card_layout.h, card_face.h): one row when the squads fit, two compact rows
// in a wide window, pages only past that; the order by role with the rare ones at the right-hand end; every card and
// the "+N more" cell under the press that is on it; the card's slots clear of its name.
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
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
            CHECK(l.width >= 96 && l.width <= 132);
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
    CardLayout l = layoutCards(20, 1600 - 16, 2);
    for (int k = 0; k < 20; ++k) {
        const CardRect r = cardCellRect(l, cardCell(l, 20, 4, 0, k), x0, y0);
        const CardHit hit = cardAt(l, 20, 4, 0, x0, y0, r.x + r.w / 2, r.y + r.h / 2);
        CHECK(hit.what == CardHit::Card && hit.card == k);
    }
    CardRect first = cardCellRect(l, 0, x0, y0), second = cardCellRect(l, l.columns, x0, y0);
    CHECK(second.y == first.y + kCardCompactH + kCardGap && second.x == first.x);
    CHECK(cardAt(l, 20, 4, 0, x0, y0, first.x + 5, first.y + kCardCompactH + 2).what == CardHit::None);  // between the rows
    CHECK(cardAt(l, 20, 4, 0, x0, y0, first.x + 5, first.y + 5).card == 0);
    CHECK(cardAt(l, 20, 4, 0, x0, y0, second.x + 5, second.y + 5).card == l.columns);
    CHECK(cardAt(l, 20, 4, 0, x0, y0, first.x + 5, y0 - 1).what == CardHit::None);
    CHECK(cardAt(l, 20, 4, 0, x0, y0, cardCellRect(l, 16, x0, y0).x + 5, second.y + 5).what == CardHit::None);  // an empty cell (between the horse and the rare ones)
    // Paged (30 at 1280): the last cell is "+N more"; its ends are the arrows, its middle the next page, round.
    l = layoutCards(30, 1280 - 16, 2);
    CHECK(l.paged && l.pages == 2);
    const CardRect pager = cardPagerRect(l, x0, y0);
    CHECK(pager.y == y0 + kCardCompactH + kCardGap);  // (the second row)
    CHECK(cardAt(l, 30, 4, 0, x0, y0, pager.x + 4, pager.y + 10).what == CardHit::Back);
    CHECK(cardAt(l, 30, 4, 0, x0, y0, pager.x + pager.w - 4, pager.y + 10).what == CardHit::On);
    CHECK(cardAt(l, 30, 4, 0, x0, y0, pager.x + pager.w / 2, pager.y + 10).what == CardHit::More);
    CHECK(cardPageAfter(l, 0, CardHit::More) == 1 && cardPageAfter(l, 1, CardHit::More) == 0);
    CHECK(cardPageAfter(l, 0, CardHit::Back) == 0 && cardPageAfter(l, 1, CardHit::Back) == 0);
    CHECK(cardPageAfter(l, 0, CardHit::On) == 1 && cardPageAfter(l, 1, CardHit::On) == 1);
    CHECK(cardsElsewhere(l, 30, 0) == 30 - l.perPage && cardsElsewhere(l, 30, 1) == l.perPage);
    // Each page's cards are under their own cells, in both rows; the other page's are not there.
    for (int page = 0; page < l.pages; ++page)
        for (int k = 0; k < 30; ++k) {
            const int cell = cardCell(l, 30, 4, page, k);
            CHECK((cell >= 0) == (k / l.perPage == page));
            if (cell < 0) continue;
            const CardRect r = cardCellRect(l, cell, x0, y0);
            const CardHit hit = cardAt(l, 30, 4, page, x0, y0, r.x + 2, r.y + r.h - 2);
            CHECK(hit.what == CardHit::Card && hit.card == k);
        }
    // A phone's one row: the pager is its last cell.
    l = layoutCards(8, 390 - 16, 1);
    const CardRect phone = cardPagerRect(l, x0, y0);
    CHECK(phone.y == y0 && phone.x + phone.w <= 390 - 8 + 0.01f);
    CHECK(cardAt(l, 8, 1, 0, x0, y0, phone.x + phone.w / 2, y0 + 30).what == CardHit::More);
    CHECK(cardAt(l, 8, 1, 0, x0, y0, x0 + 5, y0 + 30).card == 0);
}

#ifdef ILLYRIA_WEB_DIR
// The page's strip (game/web/index.html, cardStrip) follows the same rule with the same numbers: a constant changed
// here and not there fails.
TEST(card_layout_page_constants_match) {
    std::ifstream in(std::string(ILLYRIA_WEB_DIR) + "/index.html");
    std::stringstream text;
    text << in.rdbuf();
    const std::string page = text.str();
    CHECK(!page.empty());
    char want[96];
    std::snprintf(want, sizeof want, "const kCardTwoRowWidth = %d, kCardMaxRows = %d;", static_cast<int>(kCardTwoRowWidth), kCardMaxRows);
    if (page.find(want) == std::string::npos) std::printf("  index.html lacks: %s\n", want);
    CHECK(page.find(want) != std::string::npos);
    std::snprintf(want, sizeof want, "const kCardRoleOrder = ");
    CHECK(page.find(want) != std::string::npos);
    // The role table there names the same types in the same ranks.
    for (const char* type : {"Archers", "Light Cavalry", "Heavy Cavalry", "Wolf Riders", "Dwarven Grenadiers", "Wizards", "Catapults", "Hero"}) {
        std::snprintf(want, sizeof want, "\"%s\": %d", type, cardRoleRank(type));
        if (page.find(want) == std::string::npos) std::printf("  index.html lacks: %s\n", want);
        CHECK(page.find(want) != std::string::npos);
    }
}
#endif
