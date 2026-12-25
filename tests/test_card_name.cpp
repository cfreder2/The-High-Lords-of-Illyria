// A squad's name on a card (game/include/illyria/game/card_name.h): whole if it fits, else two lines, else its small
// words dropped, else cut; never ending on "of" or "the", never wider than the card.
#include <string>
#include <vector>

#include "illyria/game/card_name.h"
#include "test.h"

using namespace illyria::game;

namespace {

float chars(const std::string& s) { return static_cast<float>(s.size()); }  // one unit a letter

std::string fit(const std::string& name, float w, size_t lines, bool* whole = nullptr) {
    std::vector<std::string> out;
    const bool ok = fitCardName(name, chars, w, lines, out);
    if (whole) *whole = ok;
    std::string s;
    for (const auto& l : out) {
        CHECK(chars(l) <= w || w < 4);
        s += (s.empty() ? "" : "|") + l;
    }
    return s;
}

}  // namespace

TEST(card_name_fits_whole_when_it_can) {
    bool whole = false;
    CHECK(fit("Light Infantry", 20, 2, &whole) == "Light Infantry");
    CHECK(whole);
}

// A numbered squad cut to one line keeps its number: it is what tells the cards of a kind apart.
TEST(card_name_cut_keeps_the_squads_number) {
    std::vector<std::string> out;
    CHECK(fitCardNameNumbered("Heavy Infantry 3", chars, 16, 1, out) && out.size() == 1 && out[0] == "Heavy Infantry 3");  // whole when it fits
    CHECK(!fitCardNameNumbered("Heavy Infantry 3", chars, 12, 1, out));
    CHECK(out.size() == 1 && chars(out[0]) <= 12 && out[0].substr(out[0].size() - 2) == " 3" && out[0].rfind("Heavy", 0) == 0);
    CHECK(!fitCardNameNumbered("Heavy Infantry 12", chars, 11, 1, out));
    CHECK(out.size() == 1 && chars(out[0]) <= 11 && out[0].substr(out[0].size() - 3) == " 12");
    // Two lines on the full card: whole, as before.
    CHECK(fitCardNameNumbered("Heavy Infantry 3", chars, 10, 2, out) && out.size() == 2);
    // No number: the plain rule.
    std::vector<std::string> plain;
    fitCardName("Dwarven Grenadiers", chars, 12, 1, plain);
    CHECK(!fitCardNameNumbered("Dwarven Grenadiers", chars, 12, 1, out) && out == plain);
    // No room for anything but the number: the plain cut stands, never wider than the card.
    CHECK(!fitCardNameNumbered("Heavy Infantry 3", chars, 3, 1, out));
    CHECK(out.size() == 1 && chars(out[0]) <= 3);
}
