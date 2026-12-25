// The side palette (game/include/illyria/game/palette.h): a colour the player chooses for their own side is cosmetic,
// and under every choice the sides stay apart from each other.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "illyria/game/battle.h"
#include "illyria/game/factions.h"
#include "illyria/game/minimap.h"
#include "illyria/game/mode.h"
#include "illyria/game/palette.h"
#include "test.h"

using namespace illyria::game;

namespace {

// Every faction's colour as the table now has it, pairwise at least kApart.
bool eightApart(float* least = nullptr) {
    float lo = 1e9f;
    for (int a = 0; a < palette::kFactions; ++a)
        for (int b = a + 1; b < palette::kFactions; ++b) lo = std::min(lo, palette::distance(palette::faction(static_cast<uint8_t>(a)), palette::faction(static_cast<uint8_t>(b))));
    if (least) *least = lo;
    return lo >= palette::kApart;
}

bool fourTeamsApart() {
    for (uint8_t a = 0; a < 4; ++a)
        for (uint8_t b = a + 1; b < 4; ++b)
            if (palette::distance(teamColour(a), teamColour(b)) < palette::kApart) return false;
    return true;
}

bool landApart(const V3& c) {
    V3 land[8];
    const int n = palette::land(land, 8);
    for (int i = 0; i < n; ++i)
        if (palette::distance(c, land[i]) < palette::kApartLand) return false;
    return true;
}

}  // namespace

TEST(palette_swatches_are_apart_from_each_other) {
    palette::clear();
    for (int a = 0; a < palette::kSwatches; ++a)
        for (int b = a + 1; b < palette::kSwatches; ++b) {
            const float d = palette::distance(palette::swatch(a).rgb, palette::swatch(b).rgb);
            if (d < palette::kApart) std::printf("  %s and %s are %.1f apart\n", palette::swatch(a).name, palette::swatch(b).name, static_cast<double>(d));
            CHECK(d >= palette::kApart);
        }
    // The four added to the lords' own keep clear of the ground and the water as well.
    for (int i = palette::kFactions; i < palette::kSwatches; ++i) CHECK(landApart(palette::swatch(i).rgb));
}

TEST(palette_every_swatch_keeps_all_eight_sides_and_four_teams_apart) {
    for (uint8_t lord = 0; lord < palette::kFactions; ++lord) {
        for (int s = 0; s < palette::kSwatches; ++s) {
            palette::clear();
            palette::bind(lord);
            palette::choose(palette::swatch(s).rgb);
            float least = 0;
            if (!eightApart(&least)) std::printf("  lord %d choosing %s: %.1f\n", lord, palette::swatch(s).name, static_cast<double>(least));
            CHECK(eightApart());
            CHECK(fourTeamsApart());
            // The player wears what they chose; every other lord keeps his own, or took the player's old colour.
            CHECK(palette::distance(palette::faction(lord), palette::swatch(s).rgb) < 0.01f);
            int moved = 0;
            for (uint8_t f = 0; f < palette::kFactions; ++f) {
                if (f == lord) continue;
                if (palette::distance(palette::faction(f), palette::factionBase(f)) > 0.01f) {
                    ++moved;
                    CHECK(palette::distance(palette::faction(f), palette::factionBase(lord)) < 0.01f);  // the swap
                }
            }
            CHECK(moved <= 1);
            CHECK(moved == (s < palette::kFactions && s != lord ? 1 : 0));
        }
    }
    palette::clear();
    palette::bind(6);
}

#ifdef ILLYRIA_WEB_DIR
// The page's menus draw the same palette before the engine has loaded (game/web/palette.js): its swatches are these.
TEST(palette_page_table_matches_the_engine) {
    std::ifstream in(std::string(ILLYRIA_WEB_DIR) + "/palette.js");
    std::stringstream text;
    text << in.rdbuf();
    const std::string js = text.str();
    CHECK(!js.empty());
    for (int i = 0; i < palette::kSwatches; ++i) {
        const std::string want = "\"" + palette::hex(palette::swatch(i).rgb) + "\"";
        const size_t at = js.find("// swatches");
        const size_t found = js.find(want, at);
        if (found == std::string::npos) std::printf("  palette.js lacks %s %s\n", palette::swatch(i).name, want.c_str());
        CHECK(found != std::string::npos);
    }
}
#endif
