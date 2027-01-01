// The ship coming in at the start of a Conquest (game landing.h): everyone aboard, nobody in the water or leaping about, the
// lord's words said, and every man where the simulation has him when it is over.
#include <cmath>
#include <set>
#include <string>

#include "illyria/game/landing.h"
#include "test.h"

using namespace illyria::game;

namespace {
constexpr float kShore = 1.2f;  // the beach over the sea
float beach(float x, float) { return std::max(-3.0f, kShore - 0.12f * std::max(0.0f, x - 100)); }  // (the sea lies east of x = 100)

Landing ashore(int faction, bool left) {
    std::vector<Landing::Man> men;
    for (uint32_t i = 0; i < 34; ++i) {
        const float x = 78 - 2.0f * static_cast<float>(i / 8), y = 40 + 2.0f * static_cast<float>(i % 8);
        men.push_back({i + 1, i == 5, i > 29 ? 1.6f : 0.4f, {x, y, beach(x, y)}, 3.0f});  // (the last four are beasts)
    }
    return Landing({{100, 47, kShore}, 0.0f, 24, 0, left}, std::move(men), faction, "Goldfurrow", "north", {{78, 47, 1}, 583, 1.57f, 1.0f});
}
}  // namespace

TEST(a_landing_brings_every_man_from_the_ship_to_his_place_dry_and_without_a_leap) {
    for (const bool left : {true, false}) {
        Landing l = ashore(left ? 0 : 7, left);
        const float dt = 1.0f / 30;
        std::vector<V3> was;
        for (size_t i = 0; i < l.men().size(); ++i) was.push_back(l.place(i, 0, 0, beach).at);
        const ShipPose ship = l.ship(0, 0);
        int aboard = 0;
        for (const V3& p : was) aboard += V3{p.x - ship.at.x, p.y - ship.at.y, 0}.length() < 7;
        CHECK(aboard == (left ? 30 : 29));  // (the beasts were brought off before, and Malvoren was never on her)
        float seconds = 0;
        while (!l.over() && seconds < 120) {
            l.step(dt), seconds += dt;
            for (size_t i = 0; i < was.size(); ++i) {
                const V3 p = l.place(i, seconds, 0, beach).at;
                const V3 d = p - was[i];
                CHECK(std::sqrt(d.x * d.x + d.y * d.y) < 0.32f && std::fabs(d.z) < 0.25f);  // (a frame's step, and the ship under him)
                CHECK(p.z > 0.1f);
                was[i] = p;
            }
        }
        CHECK(seconds > 25 && seconds < 75);
        for (size_t i = 0; i < was.size(); ++i) {
            const V3 d = was[i] - l.men()[i].home;
            CHECK(d.length() < 0.6f);
        }
    }
}

TEST(every_lord_has_words_for_the_landing_and_says_them_all) {
    std::set<std::string> voices;
    for (int faction = 0; faction < 8; ++faction) {
        Landing l = ashore(faction, true);
        bool said[4] = {};
        while (!l.over()) {
            l.step(0.05f);
            if (l.line() >= 0) said[l.line()] = true;
        }
        for (int k = 0; k < 4; ++k) {
            CHECK(said[k] && l.words(k).size() > 10 && l.words(k).size() < 125);
            CHECK(l.words(k).find('{') == std::string::npos && l.words(k).find('"') == std::string::npos);
        }
        CHECK(voices.insert(l.voice()).second);  // (his own recording: tests/CMakeLists.txt looks that the files are there)
    }
}
