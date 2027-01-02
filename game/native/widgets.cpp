#include "widgets.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace illyria::native::ui {

namespace {

float hash(int x, int y, unsigned seed) {
    unsigned v = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + seed * 2246822519u;
    v = (v ^ (v >> 13)) * 1274126177u;
    return static_cast<float>((v ^ (v >> 16)) & 0xFFFFu) / 65535.0f;
}

// Smooth noise 0..1; `wrap`: it repeats after so many cells (a tile).
float noise(float x, float y, unsigned seed, int wrap = 0) {
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
    const auto at = [&](int a, int b) { return wrap ? hash(((a % wrap) + wrap) % wrap, ((b % wrap) + wrap) % wrap, seed) : hash(a, b, seed); };
    const float u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    return (at(ix, iy) * (1 - u) + at(ix + 1, iy) * u) * (1 - v) + (at(ix, iy + 1) * (1 - u) + at(ix + 1, iy + 1) * u) * v;
}

float cloud(float x, float y, unsigned seed, int octaves, int wrap = 0) {
    float sum = 0, amp = 0.5f, total = 0;
    for (int i = 0; i < octaves; ++i) {
        sum += noise(x, y, seed + static_cast<unsigned>(i), wrap) * amp;
        total += amp;
        x *= 2, y *= 2, wrap *= 2, amp *= 0.5f;
    }
    return sum / total;
}

uint8_t byte(float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 255.0f)); }

struct Painting {
    int w, h;
    std::vector<uint8_t> px;
    Painting(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_) * static_cast<size_t>(h_) * 4) {}
    void set(int x, int y, float r, float g, float b, float a = 255) {
        uint8_t* p = px.data() + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
        p[0] = byte(r), p[1] = byte(g), p[2] = byte(b), p[3] = byte(a);
    }
    void blend(int x, int y, float r, float g, float b, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        uint8_t* p = px.data() + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
        p[0] = byte(p[0] + (r - p[0]) * a), p[1] = byte(p[1] + (g - p[1]) * a), p[2] = byte(p[2] + (b - p[2]) * a);
    }
    // A stroke from one point to another, its width running from w0 to w1.
    void stroke(float x0, float y0, float x1, float y1, float w0, float w1, const float* c) {
        const float m = std::max(w0, w1) + 1;
        const float dx = x1 - x0, dy = y1 - y0, l2 = std::max(1e-3f, dx * dx + dy * dy);
        for (int y = static_cast<int>(std::min(y0, y1) - m); y <= static_cast<int>(std::max(y0, y1) + m); ++y)
            for (int x = static_cast<int>(std::min(x0, x1) - m); x <= static_cast<int>(std::max(x0, x1) + m); ++x) {
                const float px_ = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f, t = std::clamp(((px_ - x0) * dx + (py - y0) * dy) / l2, 0.0f, 1.0f);
                blend(x, y, c[0], c[1], c[2], std::clamp((w0 + (w1 - w0) * t) / 2 + 0.5f - std::hypot(px_ - x0 - dx * t, py - y0 - dy * t), 0.0f, 1.0f));
            }
    }
    // An ellipse lying at an angle.
    void blob(float cx, float cy, float rx, float ry, float turn, const float* c) {
        const float m = std::max(rx, ry) + 1, co = std::cos(turn), si = std::sin(turn);
        for (int y = static_cast<int>(cy - m); y <= static_cast<int>(cy + m); ++y)
            for (int x = static_cast<int>(cx - m); x <= static_cast<int>(cx + m); ++x) {
                const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - cy, a = (dx * co + dy * si) / rx, b = (dy * co - dx * si) / ry;
                blend(x, y, c[0], c[1], c[2], std::clamp((1 - std::sqrt(a * a + b * b)) * std::min(rx, ry) + 0.5f, 0.0f, 1.0f));
            }
    }
};

// Coarse cloth, dark brown, a thread over and a thread under, stained: a tile.
unsigned cloth(Overlay& o) {
    static unsigned id = 0;
    if (id) return id;
    constexpr int n = 256, kThread = 4;
    Painting p(n, n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const int tx = x / kThread, ty = y / kThread;
            const bool over = (tx + ty) & 1;
            // A thread is lit along its middle and dark where it dives.
            const float a = (static_cast<float>(over ? y % kThread : x % kThread) + 0.5f) / kThread * 2 - 1, b = (static_cast<float>(over ? x % kThread : y % kThread) + 0.5f) / kThread * 2 - 1;
            float v = (1 - 0.55f * a * a) * (1 - 0.40f * b * b) * (over ? 1.0f : 0.80f);
            v *= 0.80f + 0.35f * hash(over ? ty : tx, over ? tx / 6 : ty / 6, over ? 5u : 6u);
            const float stain = cloud(static_cast<float>(x) / 64, static_cast<float>(y) / 64, 11, 4, 4);
            v *= 0.62f + 0.72f * stain;
            p.set(x, y, 98 * v, 89 * v, 76 * v);
        }
    return id = o.makeImage(p.px.data(), n, n, true);
}

// Old iron: grey-brown, pitted, streaked: a tile.
unsigned iron(Overlay& o) {
    static unsigned id = 0;
    if (id) return id;
    constexpr int n = 128;
    Painting p(n, n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float c = cloud(static_cast<float>(x) / 16, static_cast<float>(y) / 16, 31, 4, 8), pit = hash(x, y, 33), rust = cloud(static_cast<float>(x) / 32, static_cast<float>(y) / 32, 37, 3, 4);
            const float v = 0.55f + 0.75f * c - (pit > 0.93f ? 0.22f : 0.0f) + 0.10f * hash(x / 2, y, 34);
            p.set(x, y, (104 + 26 * rust) * v, 97 * v, (86 - 12 * rust) * v);
        }
    return id = o.makeImage(p.px.data(), n, n, true);
}

// Soot and wear, thick at the rim and in patches toward it: laid over a panel.
unsigned soot(Overlay& o) {
    static unsigned id = 0;
    if (id) return id;
    constexpr int w = 512, h = 384;
    Painting p(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float in = static_cast<float>(std::min({x, y, w - 1 - x, h - 1 - y}));
            const float c = cloud(static_cast<float>(x) / 48, static_cast<float>(y) / 48, 51, 5);
            const float a = std::clamp(1.15f - in / 46 - c * 0.9f, 0.0f, 1.0f) * 0.9f + std::clamp((0.40f - c) * 2.2f, 0.0f, 0.5f);
            p.set(x, y, 8, 6, 4, 255 * std::min(a, 0.88f));
        }
    return id = o.makeImage(p.px.data(), w, h);
}

unsigned rivet(Overlay& o) {
    static unsigned id = 0;
    if (id) return id;
    constexpr int n = 32;
    Painting p(n, n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) / n * 2 - 1, dy = (static_cast<float>(y) + 0.5f) / n * 2 - 1, r = std::hypot(dx, dy);
            const float dome = std::sqrt(std::max(0.0f, 1 - r * r / 0.56f)), lit = std::clamp((-dx - dy) * 0.55f + dome * 0.75f, 0.0f, 1.0f);
            const bool in = r < 0.75f;
            const float v = in ? 40 + 165 * lit : 0;
            p.set(x, y, v, v * 0.94f, v * 0.84f, 255 * (in ? std::clamp((0.78f - r) * 16, 0.0f, 1.0f) : std::clamp((1 - r) * 3, 0.0f, 0.7f)));
        }
    return id = o.makeImage(p.px.data(), n, n);
}

// The field after the battle, black against a burning sky: heaps of the dead, spears and arrows standing in them, a torn standard.
unsigned field(Overlay& o) {
    static unsigned id = 0;
    if (id) return id;
    constexpr int w = 1280, h = 720;
    Painting p(w, h);
    const auto ridge = [](float x, float base, float tall, float wide, unsigned seed) { return base - tall * cloud(x / wide, 0.5f, seed, 5); };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float u = static_cast<float>(x) / w, v = static_cast<float>(y) / h;
            const float smoke = cloud(static_cast<float>(x) / 210 + 3 * cloud(static_cast<float>(x) / 300, static_cast<float>(y) / 160, 71, 3), static_cast<float>(y) / 95, 73, 5);
            float glow = std::pow(std::clamp((v - 0.10f) / 0.72f, 0.0f, 1.0f), 1.7f);
            glow *= 1 - 0.62f * std::pow(std::abs(u - 0.5f) * 2, 2.4f);  // (dark to the sides)
            glow *= 0.30f + 1.25f * smoke;
            const float hot = std::pow(glow, 3.0f);
            p.set(x, y, 8 + 205 * glow + 45 * hot, 3 + 16 * glow + 52 * hot, 3 + 12 * glow + 12 * hot);
        }
    auto rnd = [n = 0]() mutable { return hash(n++, 17, 91); };
    // Three grounds, the nearest the blackest.
    struct Ground {
        float base, tall, wide, r, g, b;
        int spears, dead;
        float size;
    };
    const Ground grounds[3] = {{0.850f, 0.10f, 170, 74, 9, 7, 70, 90, 0.5f}, {0.925f, 0.12f, 130, 34, 5, 5, 46, 90, 0.85f}, {1.03f, 0.17f, 110, 7, 3, 3, 30, 80, 1.5f}};
    for (int k = 0; k < 3; ++k) {
        const Ground& g = grounds[k];
        const float c[3] = {g.r, g.g, g.b}, edge[3] = {g.r + 62, g.g + 10, g.b + 6};
        const unsigned seed = 101 + static_cast<unsigned>(k) * 10;
        const auto top = [&](float x) { return ridge(x, g.base * h, g.tall * h, g.wide, seed); };
        // Spears first, so the heaps stand before their feet.
        for (int i = 0; i < g.spears; ++i) {
            const float x = rnd() * w, y = top(x) + 6, tall = (34 + 52 * rnd()) * g.size, lean = (rnd() - 0.5f) * 0.9f, x1 = x + lean * tall, y1 = y - tall;
            const float kind = rnd();
            p.stroke(x, y, x1, y1, 1.6f * g.size, 1.1f * g.size, c);
            if (kind < 0.55f) {  // a leaf of iron
                const float dx = lean * 9 * g.size, dy = -9 * g.size;
                p.stroke(x1, y1, x1 + dx * 0.4f, y1 + dy * 0.4f, 1.5f * g.size, 4.2f * g.size, c);
                p.stroke(x1 + dx * 0.4f, y1 + dy * 0.4f, x1 + dx * 1.3f, y1 + dy * 1.3f, 4.2f * g.size, 0.3f, c);
            } else if (kind < 0.72f) {  // a standard in rags
                const float wide = (18 + 14 * rnd()) * g.size, deep = (20 + 16 * rnd()) * g.size, way = rnd() < 0.5f ? -1.0f : 1.0f;
                for (float t = 0; t < 1; t += 0.6f / wide) {
                    const float fx = x1 + way * wide * t, wave = std::sin(t * 7 + x) * 2.2f * g.size;
                    const float hang = deep * (0.35f + 0.75f * noise(t * 6, x, 131)) * (1 - 0.35f * t);
                    p.stroke(fx, y1 + 2 + wave, fx + way * 1.5f, y1 + 2 + wave + hang, 1.6f, 0.8f, c);
                }
            } else {  // an arrow's vanes
                for (int f = 0; f < 3; ++f) p.stroke(x1 - lean * 3 * static_cast<float>(f), y1 + 3 * static_cast<float>(f), x1 - lean * 3 * static_cast<float>(f) - 3 * g.size, y1 + 3 * static_cast<float>(f) - 3 * g.size, 1, 0.6f, c), p.stroke(x1, y1 + 3 * static_cast<float>(f), x1 + 3 * g.size, y1 + 3 * static_cast<float>(f) - 3 * g.size, 1, 0.6f, c);
            }
        }
        for (int x = 0; x < w; ++x) {
            const float t = top(static_cast<float>(x) + 0.5f);
            for (int y = std::max(0, static_cast<int>(t)); y < h; ++y) {
                const float depth = static_cast<float>(y) - t, rim = std::clamp(1 - depth / 5, 0.0f, 1.0f) * 0.5f;
                p.blend(x, y, c[0] + (edge[0] - c[0]) * rim, c[1] + (edge[1] - c[1]) * rim, c[2] + (edge[2] - c[2]) * rim, std::clamp(depth + 0.5f, 0.0f, 1.0f));
            }
        }
        // The dead on the crest: a trunk, a head, an arm or a knee thrown up; shields and helmets among them.
        for (int i = 0; i < g.dead; ++i) {
            const float x = rnd() * w, y = top(x) + 1.5f * g.size, s = g.size * (0.8f + 0.5f * rnd()), turn = (rnd() - 0.5f) * 0.7f, way = rnd() < 0.5f ? -1.0f : 1.0f, kind = rnd();
            if (kind < 0.62f) {
                p.blob(x, y, 11 * s, 4.6f * s, turn, c);
                p.blob(x + way * 13 * s, y - 1 * s + turn * 10 * s * way, 3.1f * s, 3.4f * s, 0, c);
                if (rnd() < 0.55f) {  // an arm
                    const float ex = x + way * 5 * s + (rnd() - 0.5f) * 8 * s, ey = y - (9 + 6 * rnd()) * s;
                    p.stroke(x + way * 6 * s, y, ex, ey, 2.6f * s, 2.0f * s, c);
                    p.stroke(ex, ey, ex + (rnd() - 0.3f) * 9 * s * way, ey - (2 + 5 * rnd()) * s, 2.0f * s, 1.3f * s, c);
                }
                if (rnd() < 0.5f) {  // a knee
                    p.stroke(x - way * 8 * s, y, x - way * 13 * s, y - 8 * s, 3.4f * s, 2.8f * s, c);
                    p.stroke(x - way * 13 * s, y - 8 * s, x - way * 18 * s, y + 2 * s, 2.8f * s, 2.0f * s, c);
                }
            } else if (kind < 0.84f) {
                p.blob(x, y - 5 * s, 8.5f * s, 3.4f * s, 1.1f * way + turn, c);  // a shield on its edge
            } else {
                p.stroke(x, y + 2, x + way * 10 * s, y - 14 * s, 2.4f * s, 1.2f * s, c);  // a sword
                p.stroke(x + way * 5.5f * s, y - 10.5f * s, x + way * 11 * s, y - 7 * s, 1.8f * s, 1.4f * s, c);
            }
        }
    }
    return id = o.makeImage(p.px.data(), w, h);
}

const Colour kBlack = rgba(0x000000);

// A bevelled edge: light from the top left (`sunk`: the other way about).
void bevel(Overlay& o, float x, float y, float w, float h, float line, bool sunk, float strength = 1) {
    const Colour lit = rgba(0xD8CDB4, static_cast<uint8_t>(105 * strength)), dark = rgba(0x000000, static_cast<uint8_t>(190 * strength));
    const Colour a = sunk ? dark : lit, b = sunk ? lit : dark;
    o.rect(x, y, w, line, a);
    o.rect(x, y + line, line, h - 2 * line, a);
    o.rect(x, y + h - line, w, line, b);
    o.rect(x + w - line, y + line, line, h - 2 * line, b);
}

}  // namespace

void backdrop(Overlay& o, float w, float h) {
    o.rect(0, 0, w, h, rgba(0x000000));
    // Its foot to the window's foot and its sides to the window's, whatever the window's shape.
    const float ph = std::max(h * 0.80f, w * 9 / 16), pw = ph * 16 / 9;
    o.image(field(o), (w - std::max(pw, w)) / 2, h - ph, std::max(pw, w), ph);
    o.shade(0, 0, w, h * 0.5f, rgba(0x000000, 235), rgba(0x000000, 0));
}

void dim(Overlay& o, float w, float h) {
    o.rect(0, 0, w, h, rgba(0x080403, 150));
    o.shade(0, h * 0.55f, w, h * 0.45f, rgba(0x300503, 0), rgba(0x300503, 120));
}

void panel(Overlay& o, float x, float y, float w, float h) {
    constexpr float kF = 13;  // the frame's width
    for (int i = 0; i < 6; ++i) o.rect(x - 5 + static_cast<float>(i) * 2, y - 2 + static_cast<float>(i) * 2, w + 14 - static_cast<float>(i) * 3, h + 14 - static_cast<float>(i) * 3, rgba(0x000000, 40));
    o.tiled(cloth(o), x + 4, y + 4, w - 8, h - 8, 128);
    o.image(soot(o), x + 4, y + 4, w - 8, h - 8);
    const Colour metal = rgba(0xB9B0A0);
    const auto bar = [&](float bx, float by, float bw, float bh) {
        o.tiled(iron(o), bx, by, bw, bh, 64, metal);
        bevel(o, bx, by, bw, bh, 1.5f, false);
        bevel(o, bx + 2.5f, by + 2.5f, bw - 5, bh - 5, 1, true, 0.7f);
    };
    // The inner shadow the frame throws on the cloth.
    o.shade(x + kF, y + kF, w - 2 * kF, 9, rgba(0x000000, 170), rgba(0x000000, 0));
    o.shadeAcross(x + kF, y + kF, 7, h - 2 * kF, rgba(0x000000, 150), rgba(0x000000, 0));
    bar(x, y, w, kF);
    bar(x, y + h - kF, w, kF);
    bar(x, y, kF, h);
    bar(x + w - kF, y, kF, h);
    // Ribs down the sides, as straps are ribbed.
    for (float ry = y + kF + 12; ry < y + h - kF - 14; ry += 7)
        for (const float rx : {x + 3.5f, x + w - kF + 3.5f}) {
            o.rect(rx, ry, kF - 7, 2.2f, rgba(0xD8CDB4, 62));
            o.rect(rx, ry + 2.2f, kF - 7, 2.6f, rgba(0x000000, 135));
        }
    // Rivets along the head and the foot, big ones at the corners.
    const int n = std::max(2, static_cast<int>((w - 60) / 74));
    for (int i = 0; i <= n; ++i) {
        const float rx = x + 30 + (w - 60) * static_cast<float>(i) / static_cast<float>(n);
        for (const float ry : {y + kF / 2, y + h - kF / 2}) o.image(rivet(o), rx - 4, ry - 4, 8, 8);
    }
    for (const float cx : {x + kF / 2, x + w - kF / 2})
        for (const float cy : {y + kF / 2, y + h - kF / 2}) {
            o.tiled(iron(o), cx - 9.5f, cy - 9.5f, 19, 19, 64, metal);
            bevel(o, cx - 9.5f, cy - 9.5f, 19, 19, 1.5f, false);
            o.image(rivet(o), cx - 7, cy - 7, 14, 14);
        }
}

void section(Overlay& o, float x, float y, float w, float h) {
    o.rect(x, y, w, h, rgba(0x000000, 62));
    o.shade(x, y, w, 10, rgba(0x000000, 130), rgba(0x000000, 0));
    o.shadeAcross(x, y, 8, h, rgba(0x000000, 110), rgba(0x000000, 0));
    bevel(o, x, y, w, h, 1.5f, true);
    o.frame(x - 1, y - 1, w + 2, h + 2, 1, rgba(0x000000, 120));
}

void well(Overlay& o, float x, float y, float w, float h) {
    o.rect(x, y, w, h, rgba(0x070605, 236));
    o.shade(x, y, w, 7, rgba(0x000000, 200), rgba(0x000000, 0));
    bevel(o, x - 1.5f, y - 1.5f, w + 3, h + 3, 1.5f, true);
}

void chosen(Overlay& o, float x, float y, float w, float h) { o.shade(x, y, w, h, rgba(0xCBC5AE), rgba(0xADA78F)); }
void hover(Overlay& o, float x, float y, float w, float h) { o.rect(x, y, w, h, rgba(0xDB8A35, 46)); }
void focus(Overlay& o, float x, float y, float w, float h) { o.frame(x, y, w, h, 1.4f, rgba(0xDB8A35, 230)); }

void scrollbar(Overlay& o, float x, float y, float h, float at, float shown) {
    const auto arrow = [&](float ay, bool up) {
        o.tiled(iron(o), x, ay, kBar, kBar, 64, rgba(0x9A9284));
        bevel(o, x, ay, kBar, kBar, 1.2f, false);
        const float cx = x + kBar / 2, cy = ay + kBar / 2, d = up ? -3.0f : 3.0f;
        o.triangle(cx, cy + d, kBlack, cx - 4, cy - d, kBlack, cx + 4, cy - d, kBlack);
    };
    o.rect(x, y, kBar, h, rgba(0x15120E));
    const float run = h - 2 * kBar, grip = std::max(18.0f, run * std::clamp(shown, 0.0f, 1.0f));
    if (shown < 1) {
        const float gy = y + kBar + (run - grip) * std::clamp(at, 0.0f, 1.0f);
        o.tiled(iron(o), x + 1, gy, kBar - 2, grip, 64, rgba(0xC4BBA8));
        bevel(o, x + 1, gy, kBar - 2, grip, 1.2f, false);
    }
    arrow(y, true);
    arrow(y + h - kBar, false);
}

void check(Overlay& o, float x, float y, bool on, bool off) {
    o.tiled(iron(o), x, y, kCheck, kCheck, 64, off ? rgba(0x6A645A) : rgba(0xC4BBA8));
    bevel(o, x, y, kCheck, kCheck, 1.2f, false);
    o.rect(x + 2.5f, y + 2.5f, kCheck - 5, kCheck - 5, rgba(0x2A2420, 235));
    if (!on) return;
    const Colour c = off ? kOff : rgba(0xEBC9BD);
    for (int pass = 0; pass < 2; ++pass) {
        const float d = pass ? 0.0f : 0.9f;
        const Colour ink = pass ? c : rgba(0x000000, 220);
        o.line(x + 3.5f + d, y + 3.5f + d, x + kCheck - 3.5f + d, y + kCheck - 3.5f + d, 2.2f, ink);
        o.line(x + kCheck - 3.5f + d, y + 3.5f + d, x + 3.5f + d, y + kCheck - 3.5f + d, 2.2f, ink);
    }
}

void slider(Overlay& o, float x, float y, float w, float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    o.rect(x - 1.5f, y - 1.5f, w + 3, kSlider + 3, rgba(0x000000, 190));
    bevel(o, x - 1.5f, y - 1.5f, w + 3, kSlider + 3, 1, true, 0.8f);
    // The wedge: thin and dark at the left, deep and bright at the right; past the knob it is dull.
    const auto wedge = [&](float t0, float t1, Colour a, Colour b) {
        const float x0 = x + w * t0, x1 = x + w * t1, foot = y + kSlider, y0 = foot - 1 - (kSlider - 1) * t0, y1 = foot - 1 - (kSlider - 1) * t1;
        o.triangle(x0, y0, a, x1, y1, b, x1, foot, faded(b, 0.75f));
        o.triangle(x0, y0, a, x1, foot, faded(b, 0.75f), x0, foot, faded(a, 0.75f));
    };
    const auto blue = [](float t, float k) { return Colour{static_cast<uint8_t>((22 + 88 * t) * k), static_cast<uint8_t>((26 + 98 * t) * k), static_cast<uint8_t>((78 + 150 * t) * k), 255}; };
    if (value > 0) wedge(0, value, blue(0, 1), blue(value, 1));
    if (value < 1) wedge(value, 1, blue(value, 0.36f), blue(1, 0.36f));
    constexpr float kKnob = 13;
    const float kx = x + (w - kKnob) * value, ky = y - 2;
    o.rect(kx - 1, ky - 1, kKnob + 2, kSlider + 6, rgba(0x000000, 200));
    o.tiled(iron(o), kx, ky, kKnob, kSlider + 4, 64, rgba(0xDDD3BE));
    bevel(o, kx, ky, kKnob, kSlider + 4, 1.4f, false);
    bevel(o, kx + 3.5f, ky + 4, kKnob - 7, kSlider - 4, 1, true, 0.8f);
}

void button(Overlay& o, float x, float y, float w, float h, const std::string& label, bool lit, bool off, float size) {
    o.rect(x - 1.5f, y - 1.5f, w + 4, h + 4, rgba(0x000000, 170));
    o.tiled(iron(o), x, y, w, h, 64, off ? rgba(0x57524A) : lit ? rgba(0xD9B98C) : rgba(0x928A7C));
    bevel(o, x, y, w, h, 1.8f, false);
    o.rect(x + 4, y + 4, w - 8, h - 8, rgba(0x120E0A, lit ? 135 : 170));
    bevel(o, x + 4, y + 4, w - 8, h - 8, 1, true, 0.7f);
    while (size > 9 && o.width(label, size) > w - 16) size -= 0.5f;
    o.text(x + (w - o.width(label, size)) / 2, y + (h - size) / 2 - 0.5f, label, off ? kOff : lit ? rgba(0xFFD9A0) : kInk, size);
}

void mapFrame(Overlay& o, float x, float y, float w, float h) {
    constexpr float kF = 7;
    o.rect(x - kF - 2, y - kF - 1, w + 2 * kF + 6, h + 2 * kF + 5, rgba(0x000000, 110));
    const auto bar = [&](float bx, float by, float bw, float bh) {
        o.tiled(iron(o), bx, by, bw, bh, 64, rgba(0xB9B0A0));
        bevel(o, bx, by, bw, bh, 1.2f, false);
    };
    bar(x - kF, y - kF, w + 2 * kF, kF);
    bar(x - kF, y + h, w + 2 * kF, kF);
    bar(x - kF, y - kF, kF, h + 2 * kF);
    bar(x + w, y - kF, kF, h + 2 * kF);
    for (const float cx : {x - kF / 2, x + w + kF / 2})
        for (const float cy : {y - kF / 2, y + h + kF / 2}) o.image(rivet(o), cx - 4.5f, cy - 4.5f, 9, 9);
}

void board(Overlay& o, float x, float y, float w, float h, bool lit, float rim) {
    o.rect(x - 2, y - 1, w + 5, h + 5, rgba(0x000000, 105));
    o.tiled(cloth(o), x + 1, y + 1, w - 2, h - 2, 128, rgba(0xA89F90));
    o.shade(x + rim, y + rim, w - 2 * rim, std::min(8.0f, h / 3), rgba(0x000000, 150), rgba(0x000000, 0));
    const Colour metal = lit ? rgba(0xF2C878) : rgba(0xB9B0A0);
    const auto bar = [&](float bx, float by, float bw, float bh) {
        o.tiled(iron(o), bx, by, bw, bh, 64, metal);
        bevel(o, bx, by, bw, bh, 1, false);
    };
    bar(x, y, w, rim);
    bar(x, y + h - rim, w, rim);
    bar(x, y, rim, h);
    bar(x + w - rim, y, rim, h);
    const float r = rim + 2.5f;
    for (const float cx : {x + rim / 2, x + w - rim / 2})
        for (const float cy : {y + rim / 2, y + h - rim / 2}) o.image(rivet(o), cx - r / 2, cy - r / 2, r, r);
}

// The arrow on a Shift key, hollow as it is printed there, `s` high.
static void shiftArrow(Overlay& o, float x, float y, float s, Colour c) {
    const float mid = x + s / 2, neck = y + s * 0.52f, l = x + s * 0.27f, r = x + s * 0.73f, foot = y + s;
    const float at[8][2] = {{mid, y}, {x + s, neck}, {r, neck}, {r, foot}, {l, foot}, {l, neck}, {x, neck}, {mid, y}};
    for (int k = 0; k < 7; ++k) o.line(at[k][0], at[k][1], at[k + 1][0], at[k + 1][1], 1.5f, c);
}

void keycap(Overlay& o, float right, float foot, const std::string& key) {
    if (key.empty()) return;
    // ("Shift K": the arrow of the Shift key, and the letter.)
    const bool shift = key.rfind("Shift ", 0) == 0;
    const std::string say = shift ? key.substr(6) : key;
    const float size = say.size() > 5 ? 9.0f : shift ? 12.0f : 11.0f, arrow = shift ? 11.0f : 0.0f, gap = shift ? 4.0f : 0.0f;
    const float wide = arrow + gap + o.width(say, size), w = std::max(17.0f, wide + (say.size() > 5 ? 5.0f : 9.0f)), h = 17, x = right - w, y = foot - h;
    const Colour ink = rgba(0x2A2116);
    o.rect(x - 1, y - 1, w + 2, h + 3, rgba(0x000000, 200));
    o.rect(x, y, w, h, rgba(0x8E8468));
    o.shade(x + 1.5f, y + 1, w - 3, h - 4, rgba(0xEDE3C6), rgba(0xC2B691));
    const float left = x + (w - wide) / 2;
    if (shift) shiftArrow(o, left, y + 2.5f, arrow, ink);
    o.text(left + arrow + gap, y + (shift ? 0.5f : 1), say, ink, size);
}

void signButton(Overlay& o, float x, float y, float s, art::Pic pic, const std::string& key, bool lit, bool on, bool off, const std::string& badge) {
    board(o, x, y, s, s, on || (lit && !off));
    o.rect(x + 5, y + 5, s - 10, s - 10, on ? rgba(0xC8782A, 90) : rgba(0x0A0705, lit && !off ? 60 : 120));
    const float in = 8;
    o.image(picture(o, pic), x + in, y + in - 1, s - 2 * in, s - 2 * in, off ? rgba(0x6E675C) : rgba(0xFFFFFF));
    if (!badge.empty()) {  // (at the foot, left of the key)
        const float bw = o.width(badge, 12);
        o.rect(x + 1, y + s - 14, bw + 5, 15, rgba(0x000000, 200));
        o.text(x + 3, y + s - 14, badge, off ? kDim : kGold, 12);
    }
    keycap(o, x + s + 3, y + s + 4, key);
}

void line(Overlay& o, float x, float y, const std::string& s, Colour c, float size, bool fromRight) {
    const float w = o.width(s, size), pad = size * 2.5f, top = y - 4, tall = size + 10;
    const uint8_t a = static_cast<uint8_t>(135 * c.a / 255);
    const Colour dark = rgba(0x000000, a), none = rgba(0x000000, 0);
    if (fromRight) {  // (x: where it ends)
        o.shadeAcross(x - w - pad, top, pad, tall, none, dark);
        o.rect(x - w, top, w + 8, tall, dark);
        o.text(x - w, y, s, c, size);
        return;
    }
    o.rect(x - 8, top, w + 8, tall, dark);
    o.shadeAcross(x + w, top, pad, tall, dark, none);
    o.text(x, y, s, c, size);
}

void strength(Overlay& o, float x, float y, float w, float h, int alive, int total, float health, Colour c) {
    o.rect(x, y, w, h, rgba(0x070504, 230));
    const auto fill = [&](float fx, float fw, Colour k) {
        const auto by = [&](float f) { return rgba(static_cast<unsigned>(std::min(255.0f, k.r * f)) << 16 | static_cast<unsigned>(std::min(255.0f, k.g * f)) << 8 | static_cast<unsigned>(std::min(255.0f, k.b * f))); };
        o.shade(fx, y + 1, fw, h - 2, by(1.35f), by(0.70f));
    };
    if (total <= 1) {
        const float k = std::clamp(health, 0.0f, 1.0f);
        fill(x + 1, (w - 2) * k, k < 0.3f ? kRed : c);
        return;
    }
    const float step = (w - 1) / static_cast<float>(total);
    if (step < 2.6f) {
        fill(x + 1, (w - 2) * static_cast<float>(alive) / static_cast<float>(total), c);
        return;
    }
    for (int i = 0; i < alive; ++i) fill(x + 1 + step * static_cast<float>(i), step - 1, c);
}

void plate(Overlay& o, float x, float y, float w, float h) {
    o.rect(x, y, w, h, rgba(0x0B0806, 178));
    o.frame(x, y, w, h, 1, rgba(0x000000, 160));
    o.rect(x + 1, y + 1, w - 2, 1, rgba(0xD8CDB4, 46));
}

}  // namespace illyria::native::ui
