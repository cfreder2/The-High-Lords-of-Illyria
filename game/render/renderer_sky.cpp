// The sky's moods, the continent's climates and the weather (sky_moods.h; shaders.h, "the mood" and "the climate").
// The mood is one array of vec4s every program takes (uMood). The climate is a texture over the whole continent, a texel
// to each sample of the far land's grid, worked out here from the place and the height, and read by the land near and far, the trees and the
// plants alike, so the battlefield and the country round it change together and no seam shows. Neither reaches the
// simulation: snow slows no one, and players under different skies stay in lockstep.
#include <algorithm>
#include <cmath>
#include <vector>

#include "illyria/game/arena.h"
#include "renderer.h"
#include "sky_moods.h"

namespace illyria::game {

namespace {

constexpr float kLandWidth = static_cast<float>(sim::Continent::kWidth), kLandHeight = static_cast<float>(sim::Continent::kHeight);

float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

float lattice(int x, int y) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
}

// Value noise, 0 to 1, of a place on the continent.
float noise(float x, float y) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int i = static_cast<int>(fx), j = static_cast<int>(fy);
    const float u = smooth(0, 1, x - fx), v = smooth(0, 1, y - fy);
    const float a = lattice(i, j) + (lattice(i + 1, j) - lattice(i, j)) * u;
    const float b = lattice(i, j + 1) + (lattice(i + 1, j + 1) - lattice(i, j + 1)) * u;
    return a + (b - a) * v;
}

struct Climate {
    float snow = 0, autumn = 0, dry = 0;
};

// The climate at a place (metres on the continent) whose ground stands `height` metres high, broadly: winter in the north and on
// the heights, the lower the farther north; a parched south of gold grass and red earth; autumn in the Longwood and the
// broken country of Eastreach; the green middle between. The borders wander by noise and run into each other over some
// two hundred metres.
Climate climateOf(float x, float y, float height) {
    const float u = x / kLandWidth, wander = (noise(x / 420.0f, y / 420.0f) - 0.5f) * 0.13f + (noise(x / 130.0f + 7.0f, y / 130.0f) - 0.5f) * 0.05f;
    const float v = y / kLandHeight + wander;
    Climate c;
    const float line = 124.0f - 84.0f * smooth(0.30f, 0.90f, v);  // where the snow begins, in metres
    c.snow = std::max(smooth(0.795f, 0.875f, v), smooth(line - 26.0f, line + 20.0f, height));
    c.dry = smooth(0.315f, 0.205f, v) * (1.0f - c.snow);
    const auto wood = [&](float cu, float cv, float ru, float rv) {
        const float du = (u + wander - cu) / ru, dv = (v - cv) / rv;
        return smooth(1.0f, 0.62f, std::sqrt(du * du + dv * dv));
    };
    c.autumn = std::max(wood(0.76f, 0.50f, 0.27f, 0.16f), wood(0.42f, 0.34f, 0.17f, 0.12f)) * (1.0f - c.snow) * (1.0f - c.dry * 0.8f);
    return c;
}

}  // namespace

int Renderer::moodCount() { return static_cast<int>(Sky::Count); }
const char* Renderer::moodName(int mood) { return mood < 0 || mood >= moodCount() ? "by place" : kSkyMoods[mood].name; }

void Renderer::setMood(int mood) {
    moodAsked_ = mood >= 0 && mood < moodCount() ? mood : -1;
    layOutMood(0);
}

// (The Conquest is the whole land and many days: the clear day, and the hour's own light over it, setSunSky.)
int Renderer::mood() const { return moodAsked_ >= 0 ? moodAsked_ : wholeLand_ ? static_cast<int>(Sky::Noon) : moodOfPlace_; }

// The climate's texture over the far land's grid: R winter, G autumn, B drought (each 0 to 1), A the height the mist
// lies up to (the lowest ground within a hundred metres, and a few metres over it).
void Renderer::uploadClimate(const Battle& battle) {
    layBogs(battle);
    const FarGrid& g = battle.farGrid();
    const int nx = g.nx, ny = g.ny;
    if (nx < 3 || ny < 3) return;
    const V3 o = battle.origin();
    const auto at = [&](int i, int j) { return static_cast<size_t>(j) * nx + static_cast<size_t>(i); };
    // Broad heights, so that the snow line follows the range and not each of its boulders; and the valleys' floors. Each
    // is a pass across and a pass down.
    const auto sweep = [&](std::vector<float> field, int reach, bool lowest) {
        std::vector<float> out(field.size());
        for (int pass = 0; pass < 2; ++pass) {
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    float sum = 0, low = 1e6f;
                    for (int k = -reach; k <= reach; ++k) {
                        const float h = pass == 0 ? field[at(std::clamp(i + k, 0, nx - 1), j)] : field[at(i, std::clamp(j + k, 0, ny - 1))];
                        sum += h, low = std::min(low, h);
                    }
                    out[at(i, j)] = lowest ? low : sum / static_cast<float>(2 * reach + 1);
                }
            std::swap(field, out);
        }
        return field;
    };
    const std::vector<float> broad = sweep(g.height, 1, false), floors = sweep(sweep(g.height, 6, true), 4, false);
    std::vector<float> px(static_cast<size_t>(nx) * ny * 4);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const Climate c = climateOf(o.x + g.min.x + g.cell * static_cast<float>(i), o.y + g.min.y + g.cell * static_cast<float>(j), broad[at(i, j)]);
            float* p = &px[at(i, j) * 4];
            p[0] = c.snow, p[1] = c.autumn, p[2] = c.dry, p[3] = floors[at(i, j)] + 7.0f;
        }
    if (!climateTex_) glGenTextures(1, &climateTex_);
    glBindTexture(GL_TEXTURE_2D, climateTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, nx, ny, 0, GL_RGBA, GL_FLOAT, px.data());
    climateRect_[0] = g.min.x - g.cell * 0.5f;  // (a sample is its texel's middle)
    climateRect_[1] = g.min.y - g.cell * 0.5f;
    climateRect_[2] = 1.0f / (g.cell * static_cast<float>(nx));
    climateRect_[3] = 1.0f / (g.cell * static_cast<float>(ny));

    // The ground a bog's fog lies on.
    const std::vector<float> near = sweep(sweep(g.height, 1, true), 1, false);
    if (!bogLandTex_) glGenTextures(1, &bogLandTex_);
    glBindTexture(GL_TEXTURE_2D, bogLandTex_);
    for (const GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, f, GL_LINEAR);
    for (const GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, f, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, nx, ny, 0, GL_RED, GL_FLOAT, near.data());

    moodOfPlace_ = static_cast<int>(moodAt(battle));
    layOutMood(0);
}

// The sky a battlefield has unless told otherwise, the same each time a battle is fought there: chosen by its climate and
// how mountainous it is, and a die cast by where it lies.
Sky Renderer::moodAt(const Battle& battle) const {
    if (battle.arena() > 0) return static_cast<Sky>(std::clamp(arenaInfo(battle.arena()).mood, 0, moodCount() - 1));
    const FarGrid& g = battle.farGrid();
    const V3 o = battle.origin();
    const float mid = Battle::kWorldSize / 2;
    float low = 1e6f, high = -1e6f, mean = 0;
    for (int j = 0; j < 9; ++j)
        for (int i = 0; i < 9; ++i) {
            const float h = g.heightAt(mid + static_cast<float>(i - 4) * 60.0f, mid + static_cast<float>(j - 4) * 60.0f);
            low = std::min(low, h), high = std::max(high, h), mean += h / 81.0f;
        }
    const Climate c = climateOf(o.x + mid, o.y + mid, mean);
    const float die = lattice(static_cast<int>(std::lround((o.x + mid) / 64.0f)) + 911, static_cast<int>(std::lround((o.y + mid) / 64.0f)) + 77);
    const auto pick = [&](std::initializer_list<std::pair<Sky, float>> odds) {
        float left = die;
        for (const auto& [sky, share] : odds)
            if ((left -= share) < 0) return sky;
        return Sky::Noon;
    };
    if (c.snow > 0.5f) return pick({{Sky::Snowfall, 0.5f}, {Sky::Noon, 0.25f}, {Sky::Evening, 0.13f}, {Sky::Night, 0.12f}});
    if (high - low > 70.0f) return pick({{Sky::Storm, 0.35f}, {Sky::Evening, 0.22f}, {Sky::Noon, 0.28f}, {Sky::Dawn, 0.15f}});
    if (c.dry > 0.5f) return pick({{Sky::Evening, 0.45f}, {Sky::Noon, 0.4f}, {Sky::Night, 0.15f}});
    if (c.autumn > 0.5f) return pick({{Sky::Dawn, 0.35f}, {Sky::Evening, 0.3f}, {Sky::Noon, 0.25f}, {Sky::Storm, 0.1f}});
    return pick({{Sky::Noon, 0.45f}, {Sky::Evening, 0.18f}, {Sky::Dawn, 0.17f}, {Sky::Storm, 0.12f}, {Sky::Night, 0.08f}});
}

const SkyMood& Renderer::skyMood() const { return hour_ && (wholeLand_ || battleHour_) && moodAsked_ < 0 ? *hour_ : kSkyMoods[mood()]; }

void Renderer::setSunSky(int from, int to, float t) {
    const auto of = [](int k) { return kSkyMoods[std::clamp(k, 0, moodCount() - 1)]; };
    SkyMood a = of(from), b = of(to);
    // (The sun comes up on the side the moon went down: the shadows shorten, and do not swing across the land.)
    for (const auto& [k, m] : {std::pair<int, SkyMood*>{from, &a}, {to, &b}})
        if (k == static_cast<int>(Sky::Dawn)) m->sun = {-0.70f, 0.44f, 0.50f};
    t = std::clamp(t, 0.0f, 1.0f);
    const auto mix = [t](const auto& x, const auto& y) { return x * (1.0f - t) + y * t; };
    SkyMood m = t < 0.5f ? a : b;
    for (V3 SkyMood::* p : {&SkyMood::sun, &SkyMood::sunlight, &SkyMood::skylight, &SkyMood::haze, &SkyMood::zenith, &SkyMood::glow, &SkyMood::cloud, &SkyMood::day, &SkyMood::men,
                            &SkyMood::shadowTint, &SkyMood::lightTint})
        m.*p = mix(a.*p, b.*p);
    for (float SkyMood::* p : {&SkyMood::hazeDensity, &SkyMood::cloudCover, &SkyMood::cloudShade, &SkyMood::night, &SkyMood::mist, &SkyMood::wet, &SkyMood::snow, &SkyMood::rain,
                               &SkyMood::flakes, &SkyMood::lightning, &SkyMood::exposure, &SkyMood::saturation})
        m.*p = mix(a.*p, b.*p);
    hour_ = std::make_shared<SkyMood>(m);
}
V3 Renderer::sunDir() const { return skyMood().sun.normalized(); }

// The mood as the shaders have it (shaders.h kCommon names each part), at this moment: a storm's lightning lifts the sky's light.
void Renderer::layOutMood(double timeSeconds) {
    const SkyMood& m = skyMood();
    const V3 sun = m.sun.normalized();
    float flash = 0;
    if (m.lightning > 0) {
        // One chance in each stretch of nine seconds: a soft double pulse and a slow fall, never a strobe.
        const double stretch = std::floor(timeSeconds / 9.0);
        const auto n = static_cast<int>(stretch);
        const float t = static_cast<float>(timeSeconds - stretch * 9.0) - 6.0f * lattice(n, 31);
        if (lattice(n, 5) < 0.6f && t > 0) flash = m.lightning * std::min(1.0f, t / 0.06f) * (std::exp(-t * 5.0f) + 0.35f * std::exp(-std::fabs(t - 0.42f) * 9.0f));
    }
    const V3 lit = V3{0.50f, 0.56f, 0.70f} * flash;
    const auto put = [&](int i, const V3& v, float w) {
        float* p = moodUniform_ + i * 4;
        p[0] = v.x, p[1] = v.y, p[2] = v.z, p[3] = w;
    };
    put(0, sun, m.cloudShade);
    put(1, m.haze + lit * 0.4f, m.hazeDensity);
    put(2, m.sunlight, m.cloudCover);
    put(3, m.skylight + lit * 1.5f, m.night);
    put(4, m.zenith + lit * 0.7f, m.mist);
    put(5, m.glow, m.wet);
    put(6, m.cloud + lit, m.snow);
    put(7, m.day + lit * 0.5f, m.exposure);
    put(8, m.men + lit * 0.4f, m.saturation);
    put(9, m.shadowTint, m.rain);
    put(10, m.lightTint, m.flakes);
}

// Rain or snow round the eye: a box of drops that goes with it, each hashed from its number and wrapped as the eye moves, so
// they fall past the camera and do not travel with it. One draw, no buffer.
void Renderer::drawWeather(const Camera& camera, double timeSeconds, float gameSeconds) {
    const SkyMood& m = skyMood();
    if (!(features_ & kAtmosphere) || underwater_[0] > 0 || camera.distance() > 1000.0f) return;
    const int drops = static_cast<int>(m.rain * 3600.0f + m.flakes * 3800.0f);
    if (drops == 0) return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    setCommon(weather_, camera, timeSeconds, gameSeconds);
    const V3 fwd = (camera.target() - camera.eye()).normalized();
    glUniform3f(weather_.camFwd, fwd.x, fwd.y, fwd.z);
    glBindVertexArray(emptyVao_);
    part_ = Part::Effects;
    drawArrays(GL_TRIANGLE_STRIP, 0, 4, drops);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

}  // namespace illyria::game
