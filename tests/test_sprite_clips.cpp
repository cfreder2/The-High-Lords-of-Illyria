// Sheets of their own clips (game/render/sprite_clips.h): finding a clip by
// name and its stand-ins, walking or running, the bow drawn so the arrow
// leaves as the sim looses it, a scavenger's pickup and throw, the cheer of
// a won field; and the fixed layout's frames, exactly as they always were.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "figures.h"
#include "sprite_clips.h"
#include "sprite_layout.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;
using sprites::ClipMemory;
using sprites::Deeds;
using sprites::SheetClip;
using sprites::SheetClips;

namespace {

constexpr float kTps = 30.0f;  // sim::kTicksPerSecond

// The archers' list as the importer writes it (tools/sprites/layout.py EXAMPLE_CLIPS).
const char* const kArchers =
    "idle 0 8 2.6 1 0 -1\n"
    "walk 8 8 0 1 1.4 -1\n"
    "run 16 8 0 1 2.74 -1\n"
    "attack 24 12 2.4 0 0 1.45 0.0 0.25 0.5 0.75 1.0 1.15 1.3 1.45 1.6 1.8 2.0 2.2\n"
    "flinch 36 4 0.6 0 0 -1\n"
    "die_back 40 8 1.5 0 0 -1\n"
    "die_front 48 8 1.4 0 0 -1\n"
    "die_crumple 56 8 1.5 0 0 -1\n"
    "die_burn 64 8 2.2 0 0 -1\n"
    "celebrate 72 16 2.7 1 0 -1\n";

// A hyena-folk sheet: a slash for an attack, and a pickup and a throw.
const char* const kHyena =
    "idle 0 4 2.0 1 0 -1\n"
    "walk 4 8 0 1 1.3 -1\n"
    "attack 12 6 0.6 0 0 -1\n"
    "flinch 18 2 0.3 0 0 -1\n"
    "die_back 20 6 0.9 0 0 -1\n"
    "pickup 26 5 0.7 0 0 -1\n"
    "throw 31 8 1.0 0 0 0.6\n";

int firstOf(const SheetClips& s, const char* name) { return s.find(name) ? s.find(name)->first : -1; }
bool inClip(const SheetClips& s, const char* name, int frame) {
    const SheetClip* c = s.find(name);
    return c && frame >= c->first && frame < c->first + c->frames;
}

}  // namespace

// A sheet's clips by name, and what plays a clip it lacks.
TEST(sprite_clips_by_name_and_their_stand_ins) {
    const SheetClips s = sprites::parseClips(kArchers);
    CHECK(s.clips.size() == 10 && s.framesPerView() == 88 && s.valid(88));
    CHECK(!s.valid(87));
    CHECK(s.find("run") && s.find("run")->stride > 2.7f && s.find("run")->loop);
    CHECK(s.find("attack")->release > 1.44f && s.find("attack")->times.size() == 12);
    CHECK(s.find("pickup") == nullptr && s.play("pickup") == s.find("attack"));
    CHECK(s.play("throw") == s.find("attack") && s.play("slash") == s.find("attack"));
    CHECK(s.play("nonesuch") == nullptr);
    // The stand-ins: run the walk, celebrate the idle, the falls die_back (burning: die_crumple first).
    CHECK(sprites::fallbackOf("run") == "walk" && sprites::fallbackOf("celebrate") == "idle");
    CHECK(sprites::fallbackOf("die_front") == "die_back" && sprites::fallbackOf("die_crumple") == "die_back");
    CHECK(sprites::fallbackOf("die_burn") == "die_crumple" && sprites::fallbackOf("idle").empty());
    // Every clip the game plays (the sandbox offers them all) comes down to one of the fixed layout's eight.
    for (const char* known : sprites::kKnownClips) {
        std::string_view n = known;
        for (int k = 0; k < 8 && std::none_of(std::begin(sprites::kClipNames), std::end(sprites::kClipNames), [&](const char* f) { return n == f; }); ++k)
            n = sprites::fallbackOf(n);
        CHECK(std::any_of(std::begin(sprites::kClipNames), std::end(sprites::kClipNames), [&](const char* f) { return n == f; }));
        CHECK(s.play(known) != nullptr);
    }
    const SheetClips h = sprites::parseClips(kHyena);
    CHECK(h.valid(39));
    CHECK(h.play("run") == h.find("walk") && h.play("celebrate") == h.find("idle"));
    CHECK(h.play("die_front") == h.find("die_back") && h.play("die_burn") == h.find("die_back"));
    CHECK(h.play("pickup") == h.find("pickup") && h.play("throw") == h.find("throw"));
    // Malformed lists are refused.
    CHECK(sprites::parseClips("idle 0 4 2.0 1 0").empty());           // too few words
    CHECK(sprites::parseClips("idle 0 4.5 2.0 1 0 -1").empty());      // half a frame
    CHECK(sprites::parseClips("idle 0 4 two 1 0 -1").empty());
    CHECK(!sprites::parseClips("idle 0 4 0 1 0 -1\nwalk 5 8 0 1 0 -1").valid(13));   // a gap
    CHECK(!sprites::parseClips("idle 0 4 0 1 0 -1\nidle 4 8 0 1 0 -1").valid(12));   // twice
    CHECK(!sprites::parseClips("idle 0 2 1 0 0 -1 0.5 0.2").valid(2));              // times falling
    CHECK(!sprites::parseClips("idle 0 2 1 0 0 -1 0.5").valid(2));                  // a time short
    CHECK(!sprites::parseClips("attack 0 4 1 0 0 1.5").valid(4));                   // released past its end
    CHECK(sprites::parseClips("").empty() && !SheetClips{}.valid(0));
    // Frames by time: evenly, or as `times` say; looped, or held on the last.
    const SheetClip& a = *s.find("attack");
    CHECK(a.frameAt(0, 2.4f, false) == 0 && a.frameAt(0.26f, 2.4f, false) == 1 && a.frameAt(1.449f, 2.4f, false) == 6);
    CHECK(a.frameAt(1.45f, 2.4f, false) == 7 && a.frameAt(2.3f, 2.4f, false) == 11 && a.frameAt(9.0f, 2.4f, false) == 11);
    const SheetClip& idle = *s.find("idle");
    CHECK(idle.frameAt(0.33f, 2.6f, true) == 1 && idle.frameAt(2.6f + 0.33f, 2.6f, true) == 1 && idle.frameAt(2.59f, 2.6f, false) == 7);
    CHECK(idle.frameAtPhase(0.5f) == 4 && idle.frameAtPhase(1.99f) == 7);
}

// The draw before the shot: in the last `release` seconds of his reload a
// missile soldier set to loose shows the frames before the release, so the
// release frame comes in the tick the sim looses (his attack tick), and the
// frames after it play from there. Given his reload left and attack tick.
TEST(sprite_clips_release_lines_up_with_the_attack_tick) {
    const SheetClips s = sprites::parseClips(kArchers);
    const SheetClip& a = *s.find("attack");
    const int releaseFrame = a.first + 7;  // times[7] == 1.45, its release
    // As a pure function of the time to the release and since the last.
    CHECK_NEAR(sprites::releaseTime(a, 2.4f, 1.45f, -1), 0.0, 1e-6);
    CHECK_NEAR(sprites::releaseTime(a, 2.4f, 0.0f, -1), 1.45, 1e-6);
    CHECK_NEAR(sprites::releaseTime(a, 2.4f, -1, 0.5f), 1.95, 1e-6);
    CHECK(sprites::releaseTime(a, 2.4f, -1, 0.95f) < 0);  // the follow-through over
    CHECK(sprites::releaseTime(a, 2.4f, 1.5f, -1) < 0);   // not yet drawing
    CHECK_NEAR(sprites::releaseTime(a, 2.4f, 1.0f, 0.4f), 0.45, 1e-6);  // a short reload: the draw cuts the follow-through
    CHECK(sprites::releaseTime(*s.find("idle"), 2.6f, 0.5f, 0.1f) < 0);  // no release, no draw
    CHECK(sprites::secondsToRelease(0, 0.3f, kTps) < 0 && sprites::secondsToRelease(3, 0.5f, kTps) == 2.5f / kTps);
    // Played through two shots as the sim counts them down: a 4 s reload
    // (120 ticks) loosed at tick 300 and again at 420.
    const int reload = 120;
    const uint32_t first = 300, next = first + reload;
    int last = -1, drawn = 0;
    for (uint32_t tick = first; tick < next + 40; ++tick)
        for (float alpha : {0.0f, 0.5f, 0.99f}) {
            const uint32_t attackTick = tick >= next ? next : first;
            const int reloadLeft = reload - static_cast<int>(tick - attackTick);  // after the step at `tick`
            Deeds d;
            d.now = (static_cast<float>(tick) + alpha) / kTps;
            d.sinceAttack = d.now - static_cast<float>(attackTick) / kTps;
            d.toRelease = sprites::secondsToRelease(reloadLeft, alpha, kTps);
            if (d.toRelease > a.release) d.toRelease = -1;  // not yet in his draw (the renderer asks only then)
            ClipMemory m;
            const int frame = sprites::chooseFrame(s, d, m).frame;
            if (tick == next && alpha == 0.0f) CHECK(frame == releaseFrame);  // loosed: the release frame, at once
            if (tick == next - 1 && alpha > 0.9f) CHECK(frame == releaseFrame - 1);  // a breath before
            if (tick == first && alpha == 0.0f) CHECK(frame == releaseFrame);
            if (tick > first + 29 && tick < next - 44) CHECK(inClip(s, "idle", frame));  // between: at ease
            if (tick >= next - 43 && tick < next) {
                // Drawing: from the clip's first frame, never back.
                CHECK(inClip(s, "attack", frame) && frame < releaseFrame && frame >= last);
                last = frame;
                ++drawn;
            }
            if (tick == next - 43 && alpha == 0.0f) CHECK(frame == a.first);
            if (tick >= next && tick < next + 28) CHECK(frame >= releaseFrame && frame < a.first + a.frames);  // the follow-through
            if (tick == next + 28 && alpha == 0.0f) CHECK(frame == a.first + 11);  // its last frame, 2.38 s in
            if (tick >= next + 29) CHECK(inClip(s, "idle", frame));
        }
    CHECK(drawn == 43 * 3);
    // Not set to loose (no mark in range): no draw, only the follow-through of a shot.
    Deeds idle;
    idle.now = 10;
    idle.sinceAttack = 3;
    ClipMemory m;
    CHECK(inClip(s, "idle", sprites::chooseFrame(s, idle, m).frame));
    // A sheet of the fixed layout's kind of attack (no release) plays the blow from its start.
    const SheetClips h = sprites::parseClips(kHyena);
    Deeds blow;
    blow.sinceAttack = 0.31f;
    blow.toRelease = 0.2f;  // nothing to draw
    CHECK(sprites::chooseFrame(h, blow, m).frame == firstOf(h, "attack") + 3);
}

// A man trading blows winds up while his arm is still coming back, so the blow is shown landing in the tick the sim strikes
// it; one nobody saw coming (his first, on meeting a man) is shown a moment late, not already struck.
TEST(sprite_clips_a_blow_lands_as_it_is_struck) {
    const float release = 0.4f, length = 1.0f;
    ClipMemory m;
    const auto at = [&](float sinceAttack, float toBlow, uint32_t attackTick) {
        Deeds d;
        d.sinceAttack = sinceAttack;
        sprites::observeBlow(m, d, release, toBlow, attackTick);
        SheetClip c;
        c.release = release;
        return sprites::releaseTime(c, length, d.toRelease, d.sinceAttack);
    };
    CHECK(at(-1, 1.0f, UINT32_MAX) < 0);                        // his arm not ready for a second yet: at ease
    CHECK_NEAR(at(-1, 0.3f, UINT32_MAX), 0.1, 1e-5);            // winding up
    CHECK_NEAR(at(-1, 0.0f, UINT32_MAX), 0.4, 1e-5);
    CHECK_NEAR(at(0.0f, 1.2f, 100), 0.4, 1e-5);                 // struck: the blow lands, that very tick
    CHECK_NEAR(at(0.3f, 0.9f, 100), 0.7, 1e-5);                 // and follows through
    CHECK_NEAR(at(0.9f, 0.3f, 100), 0.1, 1e-5);                 // the next one drawn back
    CHECK_NEAR(at(0.0f, 1.2f, 136), 0.4, 1e-5);
    CHECK(at(2.0f, -1, 136) < 0);                               // his foe is down: no more
    CHECK_NEAR(at(0.0f, 1.2f, 300), 0.4 - sprites::kSuddenBlow, 1e-5);  // unseen: from the top of the swing
    CHECK_NEAR(at(sprites::kSuddenBlow, 1.0f, 300), 0.4, 1e-5);
}
