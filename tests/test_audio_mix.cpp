// The desktop mixer's arithmetic (game/native/audio_mix.h): pure, so it is tested here without a sound device.

#include <cmath>
#include <vector>

#include "../game/native/audio_mix.h"
#include "test.h"

using namespace illyria::native::audio::mixing;

TEST(audio_mix_voice_rules) {
    CHECK(voiceMayReplace(1, 2));
    CHECK(!voiceMayReplace(2, 2));  // (a cry does not cut off a cry)
    CHECK(voiceMayReplace(3, 3));   // (the newest answer to an order replaces the last)
    CHECK(!voiceMayReplace(4, 3));
    CHECK(voiceGapApplies(3));
    CHECK(!voiceGapApplies(4));
    CHECK(heldInTime(0.39f, 0));
    CHECK(!heldInTime(0.41f, 0));
    CHECK(heldInTime(1.5f, 1.2f));
    CHECK(!heldInTime(1.7f, 1.2f));
}

TEST(audio_mix_limiter_holds_the_ceiling_and_lets_go) {
    Limiter lim(44100);
    // The curve: rising, continuous at the threshold, never at the ceiling.
    float last = 0;
    for (float x = 0; x < 20; x += 0.01f) {
        const float y = Limiter::curve(x);
        CHECK(y >= last);
        CHECK(y < Limiter::kCeiling + 1e-6f);
        last = y;
    }
    CHECK_NEAR(Limiter::curve(Limiter::kThreshold + 0.001f), Limiter::kThreshold + 0.001f, 1e-4f);
    // A burst four times over full scale: no sample past the ceiling, the two channels turned down alike.
    std::vector<float> buf(44100 * 2);
    for (size_t f = 0; f < buf.size() / 2; ++f) {
        const float x = (f < 4410 ? 4.0f : 0.25f) * std::sin(static_cast<float>(f) * 0.3f);
        buf[f * 2] = x;
        buf[f * 2 + 1] = x * 0.5f;
    }
    const std::vector<float> in = buf;
    lim.process(buf.data(), static_cast<int>(buf.size() / 2));
    float peak = 0;
    bool linked = true;
    for (size_t f = 0; f < buf.size() / 2; ++f) {
        peak = std::max(peak, std::max(std::fabs(buf[f * 2]), std::fabs(buf[f * 2 + 1])));
        if (std::fabs(buf[f * 2]) > 1e-4f) linked = linked && std::fabs(buf[f * 2 + 1] / buf[f * 2] - 0.5f) < 1e-3f;
    }
    CHECK(peak <= Limiter::kCeiling);
    CHECK(peak > Limiter::kThreshold);
    CHECK(linked);
    // 150 ms release: 50 ms after the burst the gain is still down, most of a second after it is back.
    const size_t soon = 4410 + 2205, late = 44100 - 2;
    CHECK(std::fabs(buf[soon * 2]) < std::fabs(in[soon * 2]) * 0.9f || std::fabs(in[soon * 2]) < 1e-3f);
    CHECK(lim.gain() > 0.99f);
    CHECK_NEAR(buf[late * 2], in[late * 2], 0.01f);
}
