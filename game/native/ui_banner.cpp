// The eight lords' banners for the menu: a cloth in the lord's own colour hung from a bar, and on it his emblem. Painted once
// each, here, in code (no picture files), four by four samples a point.

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <vector>

#include "hud_parts.h"

namespace illyria::native::ui {

namespace {

struct P {
    float x, y;
};

bool poly(float x, float y, std::initializer_list<P> pts) {
    bool in = false;
    const P* a = pts.begin();
    const size_t n = pts.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++)
        if ((a[i].y > y) != (a[j].y > y) && x < (a[j].x - a[i].x) * (y - a[i].y) / (a[j].y - a[i].y) + a[i].x) in = !in;
    return in;
}
bool disc(float x, float y, float cx, float cy, float r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) < r * r; }
bool box(float x, float y, float x0, float y0, float x1, float y1) { return x > x0 && x < x1 && y > y0 && y < y1; }
bool star(float x, float y, float r, int points, float waist) {
    const float a = std::atan2(x, -y), step = 6.2831853f / static_cast<float>(points), k = std::fabs(a - step * std::round(a / step)) / (step / 2);
    const float d = std::sqrt(x * x + y * y);
    // The edge from a point (k 0, radius r) to the waist between two (k 1).
    const float t = k * step / 2, half = step / 2, w = r * waist;
    return d * (r * std::sin(t) + w * std::sin(half - t)) < r * w * std::sin(half);
}

// Whether a point of the emblem's square (-1..1, y down) is inked.
bool emblem(int lord, float x, float y) {
    const float ax = std::fabs(x);
    switch (lord) {
        case 0:  // the Aurelian Throne: a crown
            return box(x, y, -0.72f, 0.40f, 0.72f, 0.64f) || poly(x, y, {{-0.72f, 0.30f}, {-0.84f, -0.38f}, {-0.38f, 0.0f}, {0, -0.58f}, {0.38f, 0.0f}, {0.84f, -0.38f}, {0.72f, 0.30f}}) ||
                   disc(ax, y, 0.84f, -0.46f, 0.12f) || disc(x, y, 0, -0.68f, 0.13f);
        case 1: {  // the Highcrag Giants: two peaks, the higher with snow on it
            const float snow = -0.12f + 0.10f * std::fabs(std::fmod(std::fabs(x + 0.2f) * 5.0f, 2.0f) - 1.0f);
            const bool high = poly(x, y, {{-0.20f, -0.80f}, {0.56f, 0.66f}, {-0.96f, 0.66f}}) && std::fabs(y - snow) > 0.055f;
            return high || (poly(x, y, {{0.50f, -0.22f}, {0.98f, 0.66f}, {0.02f, 0.66f}}) && !poly(x, y, {{-0.20f, -0.98f}, {0.65f, 0.66f}, {-1.05f, 0.66f}}));
        }
        case 2:  // the Ironhold Dwarves: a hammer
            return poly(x, y, {{-0.56f, -0.72f}, {0.56f, -0.72f}, {0.70f, -0.58f}, {0.70f, -0.28f}, {0.56f, -0.14f}, {-0.56f, -0.14f}, {-0.70f, -0.28f}, {-0.70f, -0.58f}}) ||
                   box(x, y, -0.11f, -0.10f, 0.11f, 0.66f) || disc(x, y, 0, 0.72f, 0.17f);
        case 3:  // the Orcs of Grath: two axes crossed
            for (const float s : {-1.0f, 1.0f}) {
                // Along the shaft (up and outward) and off it (outward and down).
                const float c = 0.70710678f, along = (s * x - y) * c, off = (s * x + y) * c;
                if (std::fabs(off) < 0.065f && along > -0.95f && along < 1.0f) return true;
                if (poly(along, off, {{0.50f, 0.0f}, {0.34f, 0.40f}, {0.58f, 0.50f}, {0.82f, 0.48f}, {1.0f, 0.34f}, {0.84f, 0.0f}})) return true;
            }
            return false;
        case 4: {  // the Sylvaran Elves: a leaf
            if (box(x, y, -0.05f, 0.60f, 0.05f, 0.95f)) return true;
            const float t = (y + 0.10f) / 0.78f, half = 0.56f * (1 - t * t) * (1 + 0.25f * t);
            if (std::fabs(t) > 1 || ax > half) return false;
            const float vein = std::fmod(y + ax * 0.9f + 3.0f, 0.30f);
            return ax > 0.035f && (vein > 0.055f || ax > half - 0.09f);
        }
        case 5: {  // the Sunreach Riders: a sun
            if (disc(x, y, 0, 0, 0.38f)) return true;
            return !disc(x, y, 0, 0, 0.47f) && star(x, y, 0.95f, 12, 0.42f);
        }
        case 6:  // the Moonward Order: a crescent moon and a star
            return (disc(x, y, -0.10f, 0, 0.78f) && !disc(x, y, 0.22f, -0.10f, 0.64f)) || star(x - 0.40f, y + 0.12f, 0.32f, 5, 0.42f);
        default: {  // Lord Malvoren: the Dreadspire
            const bool door = disc(x, y, 0, 0.42f, 0.13f) || box(x, y, -0.13f, 0.42f, 0.13f, 0.80f);
            const bool slit = box(x, y, -0.045f, -0.22f, 0.045f, 0.08f);
            return !door && !slit && (poly(x, y, {{0, -0.98f}, {0.26f, -0.34f}, {0.34f, 0.78f}, {-0.34f, 0.78f}, {-0.26f, -0.34f}}) ||
                                      poly(ax, y, {{0.56f, -0.52f}, {0.70f, 0.06f}, {0.74f, 0.78f}, {0.40f, 0.78f}, {0.42f, 0.06f}}));
        }
    }
}

}  // namespace

void banner(Overlay& o, int lord, float x, float y, float w, float h, uint8_t light) {
    constexpr int kW = 120, kH = 160, kS = 4;
    static std::array<unsigned, 8> made{};
    lord = std::clamp(lord, 0, 7);
    unsigned& id = made[static_cast<size_t>(lord)];
    if (!id) {
        const Colour cloth = swatchColour(lord);
        const bool pale = cloth.r * 3 + cloth.g * 6 + cloth.b > 1500;
        const float ink[3] = {pale ? 46.0f : 240.0f, pale ? 36.0f : 230.0f, pale ? 28.0f : 208.0f};
        std::vector<uint8_t> px(static_cast<size_t>(kW * kH * 4));
        for (int py = 0; py < kH; ++py)
            for (int pxl = 0; pxl < kW; ++pxl) {
                float sum[4] = {};
                for (int s = 0; s < kS * kS; ++s) {
                    const float u = (static_cast<float>(pxl) + (static_cast<float>(s % kS) + 0.5f) / kS) / kW * 2 - 1;  // -1..1 across
                    const float v = (static_cast<float>(py) + (static_cast<float>(s / kS) + 0.5f) / kS) / kW * 2;      // the same measure down
                    float c[3];
                    const float au = std::fabs(u), foot = 2.62f - 0.34f * (1 - au / 0.86f);
                    if (v < 0.20f) {  // the bar, and a knob at each end
                        if (!(au < 0.94f && std::fabs(v - 0.11f) < 0.055f) && !disc(au, v, 0.92f, 0.11f, 0.075f)) continue;
                        const float lit = 1.25f - (v - 0.03f) * 4.5f;
                        c[0] = 122 * lit, c[1] = 92 * lit, c[2] = 58 * lit;
                    } else if (au < 0.86f && v < foot) {
                        const float fold = 1 + 0.11f * std::sin(u * 6.5f + v * 1.3f) - 0.16f * std::max(0.0f, 0.34f - v) / 0.14f * 0.5f;
                        const bool hem = (au > 0.74f && au < 0.79f) || (v > foot - 0.15f && v < foot - 0.10f && au < 0.79f);
                        const bool inked = (hem && v > 0.20f) || emblem(lord, u / 0.66f, (v - 1.20f) / 0.66f);
                        c[0] = inked ? ink[0] : std::max<float>(cloth.r, 24), c[1] = inked ? ink[1] : std::max<float>(cloth.g, 22), c[2] = inked ? ink[2] : std::max<float>(cloth.b, 26);
                        for (float& k : c) k *= fold;
                    } else {
                        continue;
                    }
                    for (int k = 0; k < 3; ++k) sum[k] += std::clamp(c[k], 0.0f, 255.0f);
                    sum[3] += 1;
                }
                uint8_t* at = &px[static_cast<size_t>((py * kW + pxl) * 4)];
                for (int k = 0; k < 3; ++k) at[k] = sum[3] > 0 ? static_cast<uint8_t>(sum[k] / sum[3] + 0.5f) : 0;
                at[3] = static_cast<uint8_t>(sum[3] * 255 / (kS * kS) + 0.5f);
            }
        id = o.makeImage(px.data(), kW, kH);
    }
    o.image(id, x, y, w, h, {light, light, light, 255});
}

}  // namespace illyria::native::ui
