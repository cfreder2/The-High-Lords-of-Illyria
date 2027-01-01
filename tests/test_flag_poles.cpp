// The flag on a pole (game/include/illyria/game/flag_poles.h): the sim's steps, twice a second, are a smooth climb.
#include <algorithm>

#include "illyria/game/flag_poles.h"
#include "test.h"

using namespace illyria::game;

TEST(a_rising_flag_climbs_at_an_even_pace) {
    const V3 red{1, 0, 0};
    PoleTween t;
    t.advance(0, {red, 0});
    constexpr float kFrame = 1.0f / 60;
    float last = 0, slowest = 1, fastest = 0;
    for (int f = 0; f < 60 * 20; ++f) {
        const float hoisted = static_cast<float>(f / 30) * 0.02f;  // a step every half second, as a capture is reckoned
        const float now = t.advance(kFrame, {red, hoisted}).raised;
        CHECK(now >= last);
        if (f > 60 * 4) {
            slowest = std::min(slowest, (now - last) / kFrame);
            fastest = std::max(fastest, (now - last) / kFrame);
        }
        last = now;
    }
    CHECK(slowest > 0.04f * 0.8f);  // (0.04 poles a second is the capture's own pace)
    CHECK(fastest < 0.04f * 1.2f);
}

TEST(a_flag_settles_without_overshoot_and_never_shares_its_pole) {
    const V3 red{1, 0, 0}, blue{0, 0, 1};
    PoleTween t;
    t.advance(0, {red, 0});
    float top = 0;
    for (int f = 0; f < 60 * 6; ++f) top = std::max(top, t.advance(1.0f / 60, {red, 0.6f}).raised);
    CHECK(top <= 0.602f);
    CHECK(t.advance(1.0f / 60, {red, 0.6f}).raised == 0.6f);
    bool bare = false;
    for (int f = 0; f < 60 * 8; ++f) {
        const PoleShown s = t.advance(1.0f / 60, {blue, 1});
        if (s.raised <= 0) bare = true;
        if (!bare) CHECK(s.colour.x == 1.0f);  // the old colours all the way down
    }
    CHECK(bare);
    CHECK(t.advance(1.0f / 60, {blue, 1}).raised == 1.0f);
    CHECK(t.advance(3.0f, {blue, 0}).raised >= 0.0f);  // a slow frame does not throw it
}
