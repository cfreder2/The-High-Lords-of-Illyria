// Men at every distance: one level of detail for the soldiers of any battle, in the renderer's one pass over them
// (Renderer::draw). From high up each is a dot in his side's colour; lower down the same man is there himself
// (renderer_soldiers.cpp), standing where his dot was, and the dots fade out as the men come in, so that nothing pops. A
// man in a fight pulses as a dot, rapidly and at random in strength, and swings and flinches as himself. Which is
// which depends on the camera, but only the drawing does.
//
// The men are the presented world's own units (Battle::borrow: the conquest's world).
#include <algorithm>
#include <cmath>

#include "illyria/game/factions.h"
#include "renderer.h"

namespace illyria::game {

namespace {
constexpr float kDecalRing = 2;  // as renderer.cpp
// Within this many metres of the eye a soldier is drawn himself; beyond, as a dot. A man is a few pixels tall so far off.
// Each man's dot fades out over the way in to kDotsGone, so that a dot becomes its man in place, whether the camera
// comes down to him or he stands far off across the field from it.
constexpr float kMenBelow = 380.0f, kDotsGone = 170.0f;
// A dot is about this wide on the ground, between these sizes in CSS pixels. From the whole island (kDotFarFrom and
// beyond, to the greatest height) it is never smaller than kDotFarPx: a man is a dot to read at a glance, in his side's colour,
// whatever the ground (a ring round the colour and an edge round the ring do the rest, rims 40% of the width either side).
constexpr float kDotMetres = 1.1f, kDotMinPx = 4.4f, kDotMaxPx = 9.0f, kDotFarPx = 8.0f, kDotFarFrom = 700.0f, kDotFarTo = 3000.0f;

float hash01(uint32_t v) {
    v *= 2654435761u;
    v ^= v >> 15;
    v *= 2246822519u;
    v ^= v >> 13;
    return static_cast<float>(v & 0xFFFFu) / 65535.0f;
}
}  // namespace

// How hard a man in a fight is flashing, 0..1: a random strength every 1/16 s
// (a different one for every man), eased from one to the next, and swelling
// with the bout. A function of his number and the game's time only.
float manPulse(uint32_t id, float seconds) {
    const float t = seconds * 16.0f;
    const uint32_t n = static_cast<uint32_t>(t);
    const float f = t - static_cast<float>(n), e = f * f * (3.0f - 2.0f * f);
    const float a = hash01(id * 977u + n), b = hash01(id * 977u + n + 1);
    return 0.15f + 0.85f * (a + (b - a) * e);
}

int manSide(uint8_t owner) { return owner < sim::Continent::kFactionCount ? owner : 8; }

// The frame's level of detail: how near the camera is, which men are near it, how wide a dot is.
void Renderer::beginMen(const Camera& camera, float seconds) {
    MenLod& m = men_;
    m.seconds = seconds;
    m.dots.clear();
    m.selected.clear();
    m.looked = false;
    m.close = 0;
    const float dist = camera.distance();
    m.vp = camera.viewProjection();
    // Dots: as wide as a man's shoulders where that is visible, never a speck or a blot.
    const float screen = screenHeight_ > 0 ? screenHeight_ : camera.height();
    const float devicePerCss = camera.height() / std::max(screen, 1.0f);
    const float pxPerMetre = 1.0f / (2.0f * std::tan(Camera::kFovY / 2) / camera.height() * std::max(dist, 1.0f));
    const float far = std::clamp((dist - kDotFarFrom) / (kDotFarTo - kDotFarFrom), 0.0f, 1.0f);
    const float minPx = kDotMinPx + (kDotFarPx - kDotMinPx) * far * far * (3.0f - 2.0f * far);
    mapDotPx_ = std::clamp(kDotMetres * pxPerMetre / devicePerCss, minPx, kDotMaxPx) * devicePerCss;
    m.lift = 0.9f + dist * 0.0015f;
}

// How far before the eye p is.
float Renderer::menDepth(const V3& p) const {
    const M4& vp = men_.vp;
    return vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
}

// Near enough for a man, or a piece of one, to be drawn.
bool Renderer::nearForMen(const V3& p) const { return menDepth(p) < kMenBelow; }

// Within the screen and a tenth beyond it.
bool Renderer::manOnScreen(const V3& p) const {
    const M4& vp = men_.vp;
    const float x = vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12], y = vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13], w = menDepth(p);
    // (p is his feet: he is on the screen while any of him is, though his feet be below it or behind the eye.)
    constexpr float kTall = 8.0f, kReach = kTall * 2.42f;  // (a giant's height; and that in clip space: 1 / tan(kFovY / 2))
    return w > -kTall && std::fabs(x) <= w * 1.1f + kReach && std::fabs(y) <= w * 1.1f + kReach;
}

// Whether a man at p is drawn himself (else only as a dot): near enough, on the screen, and his model here (it is sent for,
// and until it comes his dot stands for him).
bool Renderer::manIsNear(const V3& p, int body) {
    if (!nearForMen(p) || !manOnScreen(p) || !soldierFor(body)) return false;
    ++men_.close;
    return true;
}

// A man's dot: in his side's colour (a town's own garrison hollow), pulsing if he is in a fight, fading if he is
// also there himself; ringed pale cyan when he is selected, grey when he is only looked at.
void Renderer::manDot(const V3& p, const V3& colour, bool owned, bool selected, bool inspected, float pulse, bool alsoNear) {
    MenLod& m = men_;
    if (selected || inspected) {
        m.selected.push_back(p);
        m.looked = m.looked || inspected;
    }
    const float alpha = alsoNear ? std::clamp((menDepth(p) - kDotsGone) / (kMenBelow - kDotsGone), 0.0f, 1.0f) : 1.0f;
    if (alpha <= 0.0f || !manOnScreen(p)) return;
    m.dots.insert(m.dots.end(), {p.x, p.y, p.z + m.lift, colour.x, colour.y, colour.z, inspected ? 2.0f : selected ? 1.0f : 0.0f, pulse,
                                 owned ? alpha : -alpha});
}

// The frame's men done with: the selected ringed, the dots uploaded.
void Renderer::endMen(const Battle& battle, const Camera& camera, std::vector<float>& decals) {
    MenLod& m = men_;
    // The selected, ringed as one only from so high that the men are specks (nearer, every man carries his own
    // ring or his own pale-rimmed dot, and a ring across the field would only hide what it surrounds).
    if (!m.selected.empty() && camera.distance() > 700.0f) {
        V3 centre{0, 0, 0};
        for (const V3& p : m.selected) centre = centre + p;
        centre = centre * (1.0f / static_cast<float>(m.selected.size()));
        float radius = 0;
        for (const V3& p : m.selected) radius = std::max(radius, std::hypot(p.x - centre.x, p.y - centre.y));
        const float size = std::max(std::min(radius + 3.0f, 45.0f), camera.distance() * 0.012f);  // (a spread-out stack is ringed about its middle)
        const float grey = 0.62f;
        if (m.looked) decals.insert(decals.end(), {centre.x, centre.y, battle.floorAt(centre), 0, size, 0, kDecalRing, grey, grey, grey, 0});
        else decals.insert(decals.end(), {centre.x, centre.y, battle.floorAt(centre), 0, size, 0, kDecalRing, 0.4f, 0.9f, 1.0f, 0});
    }
    uploadDynamic(dots_, m.dots);
}

void Renderer::drawDots(const Camera& camera, double timeSeconds, float gameSeconds) {
    if (dots_.count == 0) return;
    setCommon(dot_, camera, timeSeconds, gameSeconds);
    glUniform2f(dot_.viewport, camera.width(), camera.height());
    glUniform1f(dot_.dotPx, mapDotPx_);
    // Seen through hills from high up, where one is only a speck: depth-tested once the land can hide a man.
    const bool tested = camera.distance() < 1500.0f;
    if (!tested) glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(dots_.vao);
    for (const float rim : {mapDotPx_ * 0.40f, mapDotPx_ * 0.20f, 0.0f}) {
        glUniform1f(dot_.rim, rim);
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, dots_.count);
    }
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    if (!tested) glEnable(GL_DEPTH_TEST);
}

}  // namespace illyria::game
