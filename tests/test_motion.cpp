// What a soldier is shown doing (game/render/motion.h): finding a clip by name and its stand-ins, the bow drawn so the
// arrow leaves as the sim looses it, a blow landing as it is struck, the fall that goes with a death.

#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>

#include "motion.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;
using motion::Clip;
using motion::ClipMemory;
using motion::Clips;
using motion::Deeds;

namespace {

constexpr float kTps = 30.0f;  // sim::kTicksPerSecond

// An archer's clips (name, seconds, loop, stride, release), and a hyena-folk's: a slash for an attack, a pickup, a throw.
Clips archer() {
    return {{{"idle", 2.6f, true, 0, -1}, {"walk", 0, true, 1.4f, -1}, {"run", 0, true, 2.74f, -1}, {"attack", 2.4f, false, 0, 1.45f},
             {"flinch", 0.6f, false, 0, -1}, {"die_back", 1.5f, false, 0, -1}, {"die_front", 1.4f, false, 0, -1},
             {"die_crumple", 1.5f, false, 0, -1}, {"die_burn", 2.2f, false, 0, -1}, {"celebrate", 2.7f, true, 0, -1}}};
}
Clips hyena() {
    return {{{"idle", 2.0f, true, 0, -1}, {"walk", 0, true, 1.3f, -1}, {"attack", 0.6f, false, 0, -1}, {"flinch", 0.3f, false, 0, -1},
             {"die_back", 0.9f, false, 0, -1}, {"pickup", 0.7f, false, 0, -1}, {"throw", 1.0f, false, 0, 0.6f}}};
}

}  // namespace

// A model's clips by name, and what plays a clip it lacks: every clip the game plays comes down to one it has.
TEST(clips_by_name_and_their_stand_ins) {
    const Clips s = archer(), h = hyena();
    CHECK(s.find("pickup") == nullptr && s.play("pickup") == s.find("attack"));
    CHECK(s.play("throw") == s.find("attack") && s.play("slash") == s.find("attack"));
    CHECK(s.play("nonesuch") == nullptr);
    for (const char* known : motion::kKnownClips) CHECK(s.play(known) != nullptr && h.play(known) != nullptr);
    CHECK(h.play("sprint") == h.find("walk") && h.play("celebrate") == h.find("idle"));
    CHECK(h.play("die_front") == h.find("die_back") && h.play("die_burn") == h.find("die_back"));
    CHECK(h.play("pickup") == h.find("pickup") && h.play("throw") == h.find("throw"));
}

// The fall goes the way the blow drove him; the burned writhe, the maimed crumple.
TEST(a_man_falls_as_he_was_killed) {
    using K = sim::DeathKind;
    using D = sim::DamageType;
    const auto is = [](K kind, D cause, float along, const char* want) { return std::string(motion::deathClip(kind, cause, along)) == want; };
    CHECK(is(K::Charred, D::Fire, 1, "die_burn") && is(K::Severed, D::Slash, 1, "die_crumple"));
    CHECK(is(K::Fell, D::Blunt, 1, "die_front") && is(K::Fell, D::Blunt, -1, "die_back"));
    CHECK(is(K::Fell, D::Slash, -1, "die_crumple") && is(K::Pierced, D::Pierce, -1, "die_back"));
    // Every way to die names a clip the game knows.
    for (int k = 0; k <= static_cast<int>(K::Charred); ++k)
        for (int d = 0; d <= static_cast<int>(D::Fire); ++d)
            for (float along : {-1.0f, 0.0f, 0.3f, 1.0f}) CHECK(archer().find(motion::deathClip(static_cast<K>(k), static_cast<D>(d), along)) != nullptr);
}

// The draw before the shot: in the last `release` seconds of his reload a missile soldier set to loose is shown drawing, so
// that the string is let go in the tick the sim looses (his attack tick), and he follows through from there.
TEST(the_arrow_leaves_the_bow_as_the_sim_looses_it) {
    const Clips s = archer();
    const Clip& a = *s.find("attack");
    // As a pure function of the time to the release and since the last.
    CHECK_NEAR(motion::releaseTime(a, 2.4f, 1.45f, -1), 0.0, 1e-6);
    CHECK_NEAR(motion::releaseTime(a, 2.4f, 0.0f, -1), 1.45, 1e-6);
    CHECK_NEAR(motion::releaseTime(a, 2.4f, -1, 0.5f), 1.95, 1e-6);
    CHECK(motion::releaseTime(a, 2.4f, -1, 0.95f) < 0);  // the follow-through over
    CHECK(motion::releaseTime(a, 2.4f, 1.5f, -1) < 0);   // not yet drawing
    CHECK_NEAR(motion::releaseTime(a, 2.4f, 1.0f, 0.4f), 0.45, 1e-6);  // a short reload: the draw cuts the follow-through
    CHECK(motion::releaseTime(*s.find("idle"), 2.6f, 0.5f, 0.1f) < 0);  // no release, no draw
    CHECK(motion::secondsToRelease(0, 0.3f, kTps) < 0 && motion::secondsToRelease(3, 0.5f, kTps) == 2.5f / kTps);
    // Through two shots as the sim counts them down: a 4 s reload (120 ticks) loosed at tick 300 and again at 420.
    const uint32_t reload = 120, first = 300, next = first + reload;
    float last = -1;
    int drawn = 0;
    for (uint32_t tick = first; tick < next + 40; ++tick)
        for (float alpha : {0.0f, 0.5f, 0.99f}) {
            const uint32_t attackTick = tick >= next ? next : first;
            Deeds d;
            d.now = (static_cast<float>(tick) + alpha) / kTps;
            d.sinceAttack = d.now - static_cast<float>(attackTick) / kTps;
            d.toRelease = motion::secondsToRelease(static_cast<int>(reload - (tick - attackTick)), alpha, kTps);
            if (d.toRelease > a.release) d.toRelease = -1;  // not yet in his draw (the renderer asks only then)
            ClipMemory m;
            const motion::Shown shown = motion::choose(s, d, m);
            const bool idle = shown.clip == s.find("idle"), attack = shown.clip == &a;
            if ((tick == next || tick == first) && alpha == 0.0f) CHECK(attack && std::fabs(shown.at - a.release) < 1e-3f);  // loosed, at once
            if (tick > first + 29 && tick < next - 44) CHECK(idle);  // between: at ease
            if (tick >= next - 43 && tick < next) {
                CHECK(attack && shown.at < a.release && shown.at >= last);  // drawing, never back
                last = shown.at;
                ++drawn;
            }
            if (tick >= next && tick < next + 28) CHECK(attack && shown.at > a.release - 1e-3f);  // the follow-through
            if (tick >= next + 29) CHECK(idle);
        }
    CHECK(drawn == 43 * 3);
    // Not set to loose (no mark in range): no draw.
    Deeds idle;
    idle.now = 10, idle.sinceAttack = 3;
    ClipMemory m;
    CHECK(motion::choose(s, idle, m).clip == s.find("idle"));
    // An attack that lets go of nothing plays the blow from its start.
    const Clips h = hyena();
    Deeds blow;
    blow.sinceAttack = 0.31f, blow.toRelease = 0.2f;  // nothing to draw
    const motion::Shown struck = motion::choose(h, blow, m);
    CHECK(struck.clip == h.find("attack") && std::fabs(struck.at - 0.31f) < 1e-6f);
}

// A man trading blows winds up while his arm is still coming back, so the blow is shown landing in the tick the sim strikes
// it; one nobody saw coming (his first, on meeting a man) is shown a moment late, not already struck.
TEST(a_blow_lands_as_it_is_struck) {
    const float release = 0.4f, length = 1.0f;
    ClipMemory m;
    const auto at = [&](float sinceAttack, float toBlow, uint32_t attackTick) {
        Deeds d;
        d.sinceAttack = sinceAttack;
        motion::observeBlow(m, d, release, toBlow, attackTick);
        Clip c;
        c.release = release;
        return motion::releaseTime(c, length, d.toRelease, d.sinceAttack);
    };
    CHECK(at(-1, 1.0f, UINT32_MAX) < 0);                        // his arm not ready for a second yet: at ease
    CHECK_NEAR(at(-1, 0.3f, UINT32_MAX), 0.1, 1e-5);            // winding up
    CHECK_NEAR(at(-1, 0.0f, UINT32_MAX), 0.4, 1e-5);
    CHECK_NEAR(at(0.0f, 1.2f, 100), 0.4, 1e-5);                 // struck: the blow lands, that very tick
    CHECK_NEAR(at(0.3f, 0.9f, 100), 0.7, 1e-5);                 // and follows through
    CHECK_NEAR(at(0.9f, 0.3f, 100), 0.1, 1e-5);                 // the next one drawn back
    CHECK_NEAR(at(0.0f, 1.2f, 136), 0.4, 1e-5);
    CHECK(at(2.0f, -1, 136) < 0);                               // his foe is down: no more
    CHECK_NEAR(at(0.0f, 1.2f, 300), 0.4 - motion::kSuddenBlow, 1e-5);  // unseen: from the top of the swing
    CHECK_NEAR(at(motion::kSuddenBlow, 1.0f, 300), 0.4, 1e-5);
}
