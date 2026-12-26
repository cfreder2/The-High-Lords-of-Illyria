#include "foliage.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace illyria::game::foliage {

namespace {

constexpr float kPi = 3.14159265f;
enum Cell { kOakSpray, kSmallSpray, kNeedleBough, kFrond, kGrassA, kGrassB, kThornSpray, kReed };

// A fixed sequence (the same everywhere: std distributions are not).
struct Dice {
    std::mt19937 rng;
    explicit Dice(uint32_t seed) : rng(seed) {}
    float operator()() { return static_cast<float>(rng() >> 8) / 16777216.0f; }
    float operator()(float a, float b) { return a + (b - a) * (*this)(); }
};

// ---- the picture of the leaves

struct Painter {
    static constexpr int kN = Atlas::kCell;
    std::vector<float> px = std::vector<float>(static_cast<size_t>(kN) * kN * 4, 0.0f);

    void dab(int x, int y, V3 c, float cover) {
        if (x < 1 || y < 0 || x >= kN - 1 || y >= kN - 1 || cover <= 0) return;  // (a clear border: neighbours do not bleed)
        float* p = &px[(static_cast<size_t>(y) * kN + x) * 4];
        const float k = std::min(cover, 1.0f), a = k + p[3] * (1 - k);
        const float rgb[3] = {c.x, c.y, c.z};
        for (int i = 0; i < 3; ++i) p[i] = (rgb[i] * k + p[i] * p[3] * (1 - k)) / a;
        p[3] = a;
    }
    // A leaf from its stalk at (x, y), running along angle a: pointed, widest at `belly`, a paler rib, one half in shade.
    void leaf(float x, float y, float a, float length, float width, V3 tone, float belly = 0.45f, float lobes = 0) {
        const float ca = std::cos(a), sa = std::sin(a);
        const int r = static_cast<int>(length + width) + 2;
        for (int j = static_cast<int>(y) - r; j <= static_cast<int>(y) + r; ++j)
            for (int i = static_cast<int>(x) - r; i <= static_cast<int>(x) + r; ++i) {
                const float dx = i + 0.5f - x, dy = j + 0.5f - y, u = (dx * ca + dy * sa) / length, v = -dx * sa + dy * ca;
                if (u < 0 || u > 1) continue;
                float w = u < belly ? std::sin(u / belly * kPi / 2) : std::cos((u - belly) / (1 - belly) * kPi / 2);
                if (lobes > 0) w *= 0.78f + 0.22f * std::cos(u * lobes * 2 * kPi);
                const float in = width * 0.5f * std::pow(std::max(w, 0.0f), 0.8f) - std::fabs(v);
                const float rib = std::fabs(v) < 0.6f ? 1.14f : 1.0f;
                dab(i, j, tone * ((v > 0 ? 1.05f : 0.9f) * (0.86f + 0.2f * u) * rib), in + 0.5f);
            }
    }
    // A stroke tapering from w0 to w1 along a curve bent by `bend` (radians over its length); returns its end.
    void blade(float x, float y, float a, float length, float w0, float w1, float bend, V3 low, V3 high) {
        const int steps = std::max(2, static_cast<int>(length * 2));
        for (int s = 0; s <= steps; ++s) {
            const float t = static_cast<float>(s) / steps, w = (w0 + (w1 - w0) * t * t) * 0.5f;
            const V3 c = low + (high - low) * t;
            const int r = static_cast<int>(w) + 1;
            for (int j = -r; j <= r; ++j)
                for (int i = -r; i <= r; ++i) {
                    const float dx = std::floor(x) + i + 0.5f - x, dy = std::floor(y) + j + 0.5f - y;
                    const float side = -dx * std::sin(a) + dy * std::cos(a);
                    dab(static_cast<int>(std::floor(x)) + i, static_cast<int>(std::floor(y)) + j, c * (side > 0 ? 1.06f : 0.92f), w + 0.5f - std::sqrt(dx * dx + dy * dy));
                }
            x += std::cos(a) * length / steps, y += std::sin(a) * length / steps, a += bend / steps;
        }
    }
};

V3 shadeOf(Dice& d, float low, float high) {  // a tone about kTone, some a little yellower
    const float t = Atlas::kTone * d(low, high), warm = d(-0.03f, 0.09f);
    return {t * (1 + warm), t, t * (1 - warm)};
}

// A spray: twigs fanning from the card's middle, hung with leaves, the later ones over the earlier and lighter.
void spray(Painter& p, Dice& d, int leaves, float length, float width, float belly, float lobes) {
    const float mid = Painter::kN * 0.5f;
    const V3 twig{0.42f, 0.33f, 0.24f};
    for (int i = 0; i < 9; ++i) p.blade(mid, mid, i * 2 * kPi / 9 + d(-0.25f, 0.25f), d(150, 215), 4.0f, 1.2f, d(-0.5f, 0.5f), twig, twig);
    for (int i = 0; i < leaves; ++i) {
        const float a = d() * 2 * kPi, r = std::sqrt(d()) * (mid - length * 0.72f), k = static_cast<float>(i) / leaves;
        p.leaf(mid + std::cos(a) * r, mid + std::sin(a) * r, a + d(-1.1f, 1.1f), length * d(0.75f, 1.2f), width * d(0.8f, 1.2f),
               shadeOf(d, 0.55f + 0.35f * k, 0.85f + 0.4f * k), belly, lobes);
    }
}

void paint(Painter& p, int cell) {
    Dice d(911u + static_cast<uint32_t>(cell) * 77u);
    const float n = Painter::kN;
    switch (cell) {
        case kOakSpray: spray(p, d, 420, 38, 21, 0.55f, 3); break;
        case kSmallSpray: spray(p, d, 620, 27, 16, 0.4f, 0); break;
        case kThornSpray: spray(p, d, 700, 22, 10, 0.4f, 0); break;
        case kNeedleBough: {
            // Seen from above: the stem along +u from the trunk (u = 0), side twigs shorter toward the tip, all bristling.
            const V3 wood{0.45f, 0.34f, 0.24f};
            const auto needles = [&](float x, float y, float a, float length) {
                for (float s = 0; s < length; s += 2.2f)
                    for (int side = -1; side <= 1; side += 2) {
                        const V3 c = shadeOf(d, 0.6f + 0.35f * s / length, 1.0f + 0.3f * s / length);
                        p.blade(x + std::cos(a) * s, y + std::sin(a) * s, a + side * d(0.5f, 0.95f), d(17, 27), 2.6f, 1.0f, side * -0.25f, c * 0.8f, c);
                    }
                p.blade(x, y, a, length, 3.6f, 1.4f, 0, wood, wood);
            };
            for (int i = 0; i < 21; ++i) {
                const float t = 0.05f + 0.9f * i / 21, side = i % 2 ? 1.0f : -1.0f;
                needles(t * n, n / 2, side * d(0.75f, 0.95f), (1 - t * 0.86f) * 236 * (t < 0.15f ? 0.7f : 1.0f));
            }
            needles(2, n / 2, 0, n - 18);
            break;
        }
        case kFrond:
            for (int i = 0; i < 30; ++i) {  // a fern's: leaflets in pairs, the longest a third of the way up; the root at v = 0
                const float t = (i + 0.5f) / 30, reach = std::sin(std::min(t * 1.6f + 0.25f, 1.0f) * kPi / 2) * (1 - t) * 256 + 8;
                for (int side = -1; side <= 1; side += 2)
                    p.leaf(n / 2, t * (n - 14), kPi / 2 - side * 1.15f, reach * d(0.9f, 1.05f), 21, shadeOf(d, 0.75f + 0.3f * t, 1.0f + 0.3f * t), 0.25f, 4);
            }
            p.blade(n / 2, 0, kPi / 2, n - 12, 7, 2, 0, {0.5f, 0.55f, 0.35f}, {0.7f, 0.75f, 0.45f});
            break;
        case kGrassA:
        case kGrassB:
            for (int i = 0; i < 105; ++i) {  // blades from the foot, the front ones last, darker at the root
                const float x = n * (0.16f + 0.68f * d()), lean = (x / n - 0.5f) * 0.9f + d(-0.28f, 0.28f), h = n * d(0.38f, cell == kGrassA ? 0.88f : 0.7f);
                const V3 c = shadeOf(d, 0.85f, 1.3f);
                p.blade(x, 0, kPi / 2 - lean, h, d(6.5f, 11.5f), 1.2f, -lean * d(0.5f, 1.7f), c * 0.6f, c);
                if (cell == kGrassA && i % 13 == 5)  // here and there an ear of seed
                    p.leaf(x + std::sin(lean) * h * 0.95f, h * 0.88f, kPi / 2 - lean * 1.6f, 50, 12, {0.88f, 0.76f, 0.5f});
            }
            break;
        case kReed:
            for (int i = 0; i < 26; ++i) {
                const float x = n * (0.2f + 0.6f * d()), lean = (x / n - 0.5f) * 0.45f + d(-0.12f, 0.12f), h = n * d(0.55f, 0.92f);
                const V3 c = shadeOf(d, 0.8f, 1.25f);
                p.blade(x, 0, kPi / 2 - lean, h, d(9, 15), 2.0f, -lean * d(0.2f, 1.6f), c * 0.55f, c);
            }
            for (int i = 0; i < 5; ++i) {
                const float x = n * (0.26f + 0.12f * i), h = n * d(0.66f, 0.84f);
                p.blade(x, 0, kPi / 2, h, 6, 4, 0, {0.4f, 0.42f, 0.25f}, {0.6f, 0.58f, 0.34f});
                p.blade(x, h - 12, kPi / 2, 68, 20, 16, 0, {0.42f, 0.24f, 0.13f}, {0.48f, 0.28f, 0.16f});
            }
            break;
        default: break;
    }
}

// ---- the meshes

struct Grower {
    Mesh mesh;
    Dice d;
    explicit Grower(uint32_t seed) : d(seed) {}

    void vert(V3 p, V3 n, V3 c, float u, float v) { mesh.data.insert(mesh.data.end(), {p.x, p.y, p.z, n.x, n.y, n.z, c.x, c.y, c.z, u, v}); }
    static void frame(V3 axis, V3& u, V3& v) {
        u = axis.cross(std::fabs(axis.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0}).normalized();
        v = axis.cross(u);
    }
    // A limb through the points, each with its radius: round in the light.
    void limb(const std::vector<V3>& pts, const std::vector<float>& radii, int sides, V3 bark) {
        std::vector<V3> us(pts.size()), vs(pts.size());
        for (size_t i = 0; i < pts.size(); ++i) {
            const V3 axis = (pts[std::min(i + 1, pts.size() - 1)] - pts[i ? i - 1 : 0]).normalized();
            if (i == 0) frame(axis, us[0], vs[0]);
            else us[i] = (us[i - 1] - axis * us[i - 1].dot(axis)).normalized(), vs[i] = axis.cross(us[i]);  // (carried along: no twist)
        }
        for (size_t i = 0; i + 1 < pts.size(); ++i)
            for (int s = 0; s < sides; ++s) {
                const auto put = [&](size_t k, int q) {
                    const float a = 2 * kPi * q / sides;
                    const V3 out = us[k] * std::cos(a) + vs[k] * std::sin(a);
                    vert(pts[k] + out * radii[k], out, bark, -1.0f, 0);
                };
                put(i, s), put(i, s + 1), put(i + 1, s + 1), put(i, s), put(i + 1, s + 1), put(i + 1, s);
            }
    }
    // A card from corner o along ax and ay, wearing a whole cell of the atlas. A normal for each end of ay.
    void card(V3 o, V3 ax, V3 ay, int cell, V3 n0, V3 n1, V3 c0, V3 c1, float v0 = 0, float v1 = 1) {
        const float cu = static_cast<float>(cell % Atlas::kCols) / Atlas::kCols, cv = static_cast<float>(cell / Atlas::kCols) / Atlas::kRows;
        const float du = 1.0f / Atlas::kCols, dv = 1.0f / Atlas::kRows;
        const auto put = [&](float x, float y) { vert(o + ax * x + ay * y, y > 0 ? n1 : n0, y > 0 ? c1 : c0, cu + du * x, cv + dv * (v0 + (v1 - v0) * y)); };
        put(0, 0), put(1, 0), put(1, 1), put(0, 0), put(1, 1), put(0, 1);
    }
    // Sprays over a lobe of the crown, denser toward its outside, each turned mostly outward. They are lit as the round
    // of the crown, not as flat cards, and those inside and below lie in its shade.
    void lobe(V3 centre, V3 r, int sprays, float size, int cell, V3 colour, V3 heart, float foot, float top) {
        for (int i = 0; i < sprays; ++i) {
            const float z = 1 - 2 * (i + 0.5f) / sprays, a = i * 2.39996f + d(-0.3f, 0.3f), flat = std::sqrt(std::max(1 - z * z, 0.0f));
            const V3 out{flat * std::cos(a), flat * std::sin(a), z};
            const float deep = i % 4 == 0 ? d(0.35f, 0.65f) : d(0.8f, 1.02f);
            const V3 at = centre + V3{out.x * r.x, out.y * r.y, out.z * r.z} * deep;
            const V3 facing = (out + V3{d(-0.6f, 0.6f), d(-0.6f, 0.6f), d(-0.3f, 0.7f)}).normalized();
            V3 u, v;
            frame(facing, u, v);
            const float turn = d() * 2 * kPi, s = size * d(0.8f, 1.25f);
            const V3 ax = (u * std::cos(turn) + v * std::sin(turn)) * s, ay = (v * std::cos(turn) - u * std::sin(turn)) * s;
            const V3 n = ((at - heart).normalized() + out * 0.6f + V3{0, 0, 0.25f}).normalized();
            const float up = std::clamp((at.z - foot) / (top - foot), 0.0f, 1.0f);
            const V3 c = colour * ((0.55f + 0.5f * up) * (0.5f + 0.5f * deep) * d(0.86f, 1.14f));
            card(at - ax * 0.5f - ay * 0.5f, ax, ay, cell, n, n, c, c);
        }
    }
    // The trunk, flaring at its roots, a little crooked; returns where it is at a height.
    std::vector<V3> spine;
    void trunk(float height, float radius, float tip, float bend, V3 bark, int sides = 9) {
        std::vector<float> radii;
        const float a = d() * 2 * kPi, b = d() * 2 * kPi;
        for (float t : {-0.03f, 0.02f, 0.07f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f}) {
            const float s = std::max(t, 0.0f), w = bend * height * std::sin(s * 3.6f), y = bend * 0.6f * height * std::sin(s * 6.1f);
            spine.push_back({std::cos(a) * w + std::cos(b) * y, std::sin(a) * w + std::sin(b) * y, t * height});
            radii.push_back((radius + (tip - radius) * s) * (t < 0 ? 1.8f : t < 0.05f ? 1.4f : t < 0.1f ? 1.12f : 1.0f));
        }
        limb(spine, radii, sides, bark);
    }
    V3 onTrunk(float z) const {
        for (size_t i = 1; i < spine.size(); ++i)
            if (z <= spine[i].z) return spine[i - 1] + (spine[i] - spine[i - 1]) * ((z - spine[i - 1].z) / (spine[i].z - spine[i - 1].z));
        return spine.back();
    }
    // A bough from the trunk to a point in the crown, rising as it goes, forking once.
    void bough(float from, V3 to, float radius, V3 bark) {
        const V3 a = onTrunk(from), mid = a + (to - a) * 0.5f + V3{d(-0.03f, 0.03f), d(-0.03f, 0.03f), -0.12f * (to - a).length()};
        limb({a, mid, to}, {radius, radius * 0.66f, radius * 0.22f}, 5, bark);
        const V3 off = V3{d(-1, 1), d(-1, 1), d(0.2f, 0.9f)}.normalized() * ((to - a).length() * 0.45f);
        limb({mid, mid + off * 0.5f + V3{0, 0, -0.01f}, mid + off}, {radius * 0.5f, radius * 0.32f, radius * 0.1f}, 4, bark);
    }
};

const V3 kBark{0.33f, 0.25f, 0.18f}, kPineBark{0.34f, 0.235f, 0.165f}, kDead{0.44f, 0.40f, 0.35f};

struct Lobe { V3 at, r; int sprays; float shade; };

Mesh broadleaf(uint32_t seed, float trunkTop, float radius, V3 bark, const std::vector<Lobe>& lobes, V3 leaf, int cell, float size, float bend) {
    Grower g(seed);
    g.trunk(trunkTop, radius, radius * 0.45f, bend, bark);
    float foot = 1, top = 0;
    V3 heart{0, 0, 0};
    for (const Lobe& l : lobes) foot = std::min(foot, l.at.z - l.r.z), top = std::max(top, l.at.z + l.r.z), heart = heart + l.at * (1.0f / lobes.size());
    heart.z -= 0.08f;
    for (size_t i = 0; i < lobes.size(); ++i) {
        g.bough(trunkTop * (0.52f + 0.4f * i / lobes.size()), lobes[i].at + V3{0, 0, lobes[i].r.z * 0.35f}, radius * 0.52f, bark);
    }
    for (const Lobe& l : lobes) g.lobe(l.at, l.r, l.sprays, size, cell, leaf * l.shade, heart, foot, top);
    return g.mesh;
}

Mesh conifer(uint32_t seed, int tiers, int around, float low, float reach, float droop, float narrow, V3 needles) {
    Grower g(seed);
    g.trunk(0.95f, 0.022f, 0.002f, 0.006f, kPineBark, 7);
    for (int t = 0; t < tiers; ++t) {
        const float k = static_cast<float>(t) / (tiers - 1), z = low + (0.95f - low) * std::pow(k, 0.78f);  // (closer together toward the top)
        const float len = reach * (std::pow(1 - k, narrow) * 0.84f + 0.16f);
        const int n = std::max(4, static_cast<int>(around * (1 - 0.4f * k) + 0.5f));
        for (int i = 0; i < n; ++i) {
            const float a = 2 * kPi * (i + 0.5f * (t % 2)) / n + g.d(-0.22f, 0.22f), L = len * g.d(0.78f, 1.12f), w = L * (0.9f + 0.5f * k * k) + 0.02f, sag = droop * (1 - 1.5f * k * k);  // (the topmost still reach up)
            const V3 dir{std::cos(a), std::sin(a), 0}, side{-dir.y, dir.x, 0}, root = g.onTrunk(z + g.d(-0.012f, 0.012f));
            // Out and down, then the tip lifting; the bough cupped a little each side of its stem.
            const V3 mid = root + dir * (L * 0.55f) + V3{0, 0, -sag * L * 0.6f}, tip = root + dir * L + V3{0, 0, -sag * L * 0.78f};
            const V3 c = needles * ((0.62f + 0.45f * k) * g.d(0.85f, 1.15f));
            const V3 n0 = (dir * 0.55f + V3{0, 0, 0.8f}).normalized(), n1 = (dir * 0.95f + V3{0, 0, 0.5f}).normalized();
            const float cu = static_cast<float>(kNeedleBough % Atlas::kCols) / Atlas::kCols, cv = static_cast<float>(kNeedleBough / Atlas::kCols) / Atlas::kRows;
            const auto put = [&](V3 p, float along, float across) {
                const V3 fall{0, 0, -std::fabs(across) * w * 0.22f};
                g.vert(p + side * (across * w * 0.5f) + fall, along > 0.4f ? n1 : n0, c * (0.6f + 0.5f * along), cu + along / Atlas::kCols, cv + (across * 0.5f + 0.5f) / Atlas::kRows);
            };
            const V3 pts[3] = {root, mid, tip};
            const float us[3] = {0, 0.55f, 1};
            for (int s = 0; s < 2; ++s)
                for (float h : {-1.0f, 0.0f}) {
                    put(pts[s], us[s], h), put(pts[s + 1], us[s + 1], h), put(pts[s + 1], us[s + 1], h + 1);
                    put(pts[s], us[s], h), put(pts[s + 1], us[s + 1], h + 1), put(pts[s], us[s], h + 1);
                }
        }
    }
    // The leader: two boughs stood on end.
    for (int i = 0; i < 2; ++i) {
        const V3 across = i ? V3{0, 1, 0} : V3{1, 0, 0};
        const float cu = static_cast<float>(kNeedleBough) / Atlas::kCols, s = 0.034f;
        const V3 foot{0, 0, 0.92f}, up{0, 0, 0.08f}, n{0.2f, -0.3f, 0.93f}, c = needles * 1.1f;
        const auto put = [&](float x, float y) { g.vert(foot + across * ((x - 0.5f) * s) + up * y, n, c, cu + y / Atlas::kCols, x / Atlas::kRows); };
        put(0, 0), put(1, 0), put(1, 1), put(0, 0), put(1, 1), put(0, 1);
    }
    return g.mesh;
}

Mesh bareTree(uint32_t seed, float top, float radius, int boughs, float spread) {
    Grower g(seed);
    g.trunk(top, radius, radius * 0.35f, 0.03f, kDead);
    for (int i = 0; i < boughs; ++i) {
        const float a = i * 2.4f + g.d(-0.3f, 0.3f), k = static_cast<float>(i) / boughs, z = top * (0.42f + 0.55f * k);
        const float out = spread * g.d(0.6f, 1.0f) * (1 - 0.45f * k);
        g.bough(z, g.onTrunk(z) + V3{std::cos(a) * out, std::sin(a) * out, out * g.d(0.35f, 0.9f)}, radius * (0.6f - 0.3f * k), kDead);
    }
    return g.mesh;
}

}  // namespace

std::vector<Mesh> pines() {
    return {conifer(1, 13, 9, 0.12f, 0.235f, 0.42f, 0.86f, {0.15f, 0.29f, 0.15f}),
            conifer(2, 15, 8, 0.20f, 0.155f, 0.55f, 0.70f, {0.13f, 0.27f, 0.16f}),
            conifer(3, 10, 10, 0.05f, 0.33f, 0.16f, 0.95f, {0.17f, 0.31f, 0.21f}),
            bareTree(4, 0.93f, 0.03f, 10, 0.13f)};
}

std::vector<Mesh> oaks() {
    const V3 leaves{0.24f, 0.37f, 0.13f}, elm{0.25f, 0.36f, 0.14f}, gold{0.60f, 0.41f, 0.12f}, birch{0.36f, 0.48f, 0.18f}, yellow{0.72f, 0.58f, 0.18f}, white{0.80f, 0.78f, 0.72f};
    const std::vector<Lobe> round{{{0, 0.02f, 0.74f}, {0.27f, 0.26f, 0.21f}, 34, 1.05f}, {{0.22f, 0.06f, 0.6f}, {0.19f, 0.19f, 0.15f}, 20, 0.98f}, {{-0.2f, 0.12f, 0.62f}, {0.2f, 0.19f, 0.16f}, 20, 1.0f},
                                  {{-0.05f, -0.23f, 0.58f}, {0.2f, 0.18f, 0.15f}, 20, 0.95f}, {{0.06f, 0.24f, 0.56f}, {0.18f, 0.16f, 0.14f}, 16, 0.92f}};
    const std::vector<Lobe> slim{{{0.02f, 0, 0.84f}, {0.12f, 0.12f, 0.14f}, 20, 1.1f}, {{0.09f, 0.05f, 0.66f}, {0.13f, 0.12f, 0.13f}, 18, 1.0f}, {{-0.1f, 0.03f, 0.6f}, {0.12f, 0.12f, 0.13f}, 16, 0.96f},
                                 {{0.0f, -0.11f, 0.5f}, {0.12f, 0.11f, 0.12f}, 14, 0.9f}};
    return {broadleaf(11, 0.68f, 0.042f, kBark, round, leaves, kOakSpray, 0.21f, 0.05f),
            broadleaf(12, 0.56f, 0.055f, kBark,
                      {{{0, 0, 0.74f}, {0.3f, 0.3f, 0.17f}, 36, 1.06f}, {{0.33f, 0.08f, 0.6f}, {0.23f, 0.21f, 0.13f}, 22, 1.0f}, {{-0.31f, 0.13f, 0.62f}, {0.22f, 0.22f, 0.13f}, 22, 1.0f}, {{-0.1f, -0.33f, 0.58f}, {0.23f, 0.2f, 0.13f}, 22, 0.95f}, {{0.12f, 0.33f, 0.57f}, {0.21f, 0.19f, 0.12f}, 20, 0.93f}},
                      leaves, kOakSpray, 0.22f, 0.07f),
            broadleaf(13, 0.78f, 0.036f, kBark,
                      {{{0, 0, 0.84f}, {0.25f, 0.24f, 0.14f}, 32, 1.06f}, {{0.18f, -0.08f, 0.71f}, {0.18f, 0.17f, 0.12f}, 20, 1.0f}, {{-0.16f, 0.12f, 0.7f}, {0.17f, 0.17f, 0.12f}, 20, 0.97f}, {{0.02f, 0.05f, 0.56f}, {0.13f, 0.13f, 0.09f}, 12, 0.88f}},
                      elm, kSmallSpray, 0.19f, 0.04f),
            broadleaf(14, 0.68f, 0.042f, kBark, round, gold, kOakSpray, 0.21f, 0.05f),
            broadleaf(15, 0.86f, 0.02f, white, slim, birch, kSmallSpray, 0.145f, 0.03f),
            broadleaf(16, 0.86f, 0.02f, white, slim, yellow, kSmallSpray, 0.145f, 0.03f),
            bareTree(17, 0.66f, 0.045f, 9, 0.36f)};
}

std::vector<Mesh> bushes() {
    std::vector<Mesh> out;
    const auto shrub = [&](uint32_t seed, const std::vector<Lobe>& lobes, V3 leaf, int cell, float size, bool berries) {
        Grower g(seed);
        for (const Lobe& l : lobes) {  // stems from the one root
            const V3 to = l.at + V3{0, 0, l.r.z * 0.3f};
            g.limb({{0, 0, -0.05f}, to * 0.5f + V3{0, 0, 0.05f}, to}, {0.05f, 0.032f, 0.012f}, 4, kBark);
        }
        for (const Lobe& l : lobes) g.lobe(l.at, l.r, l.sprays, size, cell, leaf * l.shade, {0, 0, 0.3f}, 0, 1);
        for (int i = 0; berries && i < 46; ++i) {
            const float a = i * 2.4f, z = g.d(0.2f, 0.85f), r = 0.86f * std::sqrt(std::max(1 - (z - 0.42f) * (z - 0.42f) * 3.4f, 0.05f)), s = 0.03f;
            const V3 at{std::cos(a) * r, std::sin(a) * r, z}, side{-std::sin(a) * s, std::cos(a) * s, 0}, n{std::cos(a), std::sin(a), 0.4f}, red{0.62f, 0.07f, 0.06f};
            for (const V3& p : {at - side, at + side, at + V3{0, 0, s * 1.6f}, at + side, at - side, at - V3{0, 0, s * 1.6f}}) g.vert(p, n, red, -2.0f, 0);
        }
        out.push_back(g.mesh);
    };
    const V3 green{0.24f, 0.36f, 0.14f};
    shrub(21, {{{0, 0, 0.55f}, {0.62f, 0.6f, 0.42f}, 22, 1.05f}, {{0.42f, 0.15f, 0.38f}, {0.42f, 0.42f, 0.34f}, 13, 0.95f}, {{-0.38f, 0.24f, 0.36f}, {0.42f, 0.42f, 0.33f}, 13, 1.0f}, {{0.0f, -0.42f, 0.34f}, {0.45f, 0.4f, 0.32f}, 13, 0.92f}},
          green, kSmallSpray, 0.62f, false);
    shrub(22, {{{0, 0, 0.5f}, {0.66f, 0.66f, 0.42f}, 26, 1.0f}, {{0.4f, -0.2f, 0.36f}, {0.42f, 0.42f, 0.32f}, 14, 0.94f}, {{-0.4f, 0.2f, 0.36f}, {0.42f, 0.42f, 0.32f}, 14, 1.0f}}, green * 0.95f, kOakSpray, 0.55f, true);
    shrub(23, {{{0, 0, 0.66f}, {0.46f, 0.46f, 0.38f}, 18, 1.05f}, {{0.36f, -0.2f, 0.42f}, {0.36f, 0.36f, 0.34f}, 13, 0.95f}, {{-0.34f, 0.24f, 0.5f}, {0.34f, 0.34f, 0.36f}, 13, 0.95f}}, {0.19f, 0.27f, 0.13f}, kThornSpray, 0.56f, false);
    {   // Reeds: cards standing about the clump's middle, leaning out.
        Grower g(24);
        for (int i = 0; i < 9; ++i) {
            const float a = i * 2.4f, r = 0.2f + 0.45f * g.d();
            const V3 dir{std::cos(a), std::sin(a), 0}, side{-dir.y, dir.x, 0}, c = V3{0.46f, 0.50f, 0.24f} * g.d(0.85f, 1.15f);
            const float w = g.d(0.9f, 1.2f), h = g.d(1.0f, 1.35f);
            const V3 n = (dir * 0.4f + V3{0, 0, 0.9f}).normalized();
            g.card(dir * r - side * (w / 2), side * w, dir * 0.22f + V3{0, 0, h}, kReed, n, n, c * 0.75f, c);
        }
        out.push_back(g.mesh);
    }
    return out;
}

Mesh grassClump() {
    Grower g(31);
    const V3 up{0, 0, 1}, low{0.74f, 0.76f, 0.66f}, high{1.08f, 1.10f, 0.95f};
    for (int i = 0; i < 4; ++i) {  // leaning out from the clump's middle, so that it is as full from above as from the side
        const float a = i * kPi / 2 + g.d(-0.3f, 0.3f), w = g.d(0.5f, 0.72f), h = g.d(0.26f, 0.44f);
        const V3 dir{std::cos(a), std::sin(a), 0}, side{-dir.y, dir.x, 0};
        g.card(dir * 0.05f - side * (w / 2) - up * 0.01f, side * w, dir * (h * g.d(0.15f, 0.6f)) + up * h, i % 2 ? kGrassB : kGrassA, up, up, low, high);
    }
    return g.mesh;
}

Mesh grassBlades() {
    Grower g(32);
    const V3 root{0.40f, 0.44f, 0.34f}, tip{1.08f, 1.10f, 0.92f};
    for (int i = 0; i < 13; ++i) {
        const float a = i * 2.4f + g.d(-0.4f, 0.4f), r = 0.17f * std::sqrt(g.d()), h = g.d(0.14f, 0.36f), bow = g.d(0.25f, 0.8f), turn = a + g.d(-0.8f, 0.8f), w = g.d(0.006f, 0.0105f);
        const V3 at{std::cos(a) * r, std::sin(a) * r, -0.01f}, dir{std::cos(turn), std::sin(turn), 0}, side{-dir.y, dir.x, 0};
        const float tone = g.d(0.85f, 1.15f);
        V3 pts[4], cols[4];
        float ws[4];
        for (int s = 0; s < 4; ++s) {  // bowing over under its own weight
            const float t = s / 3.0f, lean = bow * t * t;
            pts[s] = at + dir * (h * lean) + V3{0, 0, h * (t - 0.28f * bow * t * t)};
            ws[s] = w * (1 - t * t * 0.95f), cols[s] = (root + (tip - root) * t) * tone;
        }
        for (int s = 0; s < 3; ++s) {
            const auto put = [&](int k, float e) {
                // Rounded across: the two edges look a little apart.
                g.vert(pts[k] + side * (ws[k] * e), (V3{0, 0, 1} + side * (e * 0.5f) - dir * 0.15f).normalized(), cols[k], -1.0f, 0);
            };
            put(s, -1), put(s, 1), put(s + 1, 1);
            if (s < 2) put(s, -1), put(s + 1, 1), put(s + 1, -1);
        }
    }
    return g.mesh;
}

Mesh flowers() {
    Grower g(33);
    const V3 up{0, 0, 1}, stem{0.42f, 0.62f, 0.3f}, petal{2, 2, 2}, eye{0.75f, 0.55f, 0.12f};
    for (int i = 0; i < 4; ++i) {
        const float a = i * 2.4f + g.d(), r = g.d(0.04f, 0.16f), h = g.d(0.2f, 0.38f), s = g.d(0.026f, 0.04f);
        const V3 root{std::cos(a) * r, std::sin(a) * r, 0}, top = root + V3{g.d(-0.05f, 0.05f), g.d(-0.05f, 0.05f), h}, w{0.004f, 0.002f, 0};
        for (const V3& p : {root - w, root + w, top + w, root - w, top + w, top - w}) g.vert(p, up, p.z > 0.05f ? stem : stem * 0.6f, -1.0f, 0);
        for (int k = 0; k < 6; ++k) {  // six petals, dished, about a yellow eye
            const float b = k * kPi / 3, e = 0.42f;
            const V3 mid = top + V3{std::cos(b) * s, std::sin(b) * s, s * 0.35f}, l = top + V3{std::cos(b - e) * s * 0.62f, std::sin(b - e) * s * 0.62f, s * 0.12f}, q = top + V3{std::cos(b + e) * s * 0.62f, std::sin(b + e) * s * 0.62f, s * 0.12f};
            for (const V3& p : {top, l, mid, top, mid, q}) g.vert(p, up, petal, -1.0f, 0);
            const V3 e0 = top + V3{std::cos(b - 0.53f), std::sin(b - 0.53f), 0} * (s * 0.24f) + up * (s * 0.12f), e1 = top + V3{std::cos(b + 0.53f), std::sin(b + 0.53f), 0} * (s * 0.24f) + up * (s * 0.12f);
            for (const V3& p : {top + up * (s * 0.3f), e0, e1}) g.vert(p, up, eye, -1.0f, 0);
        }
        // A leaf or two at the foot.
        const V3 dir{std::cos(a), std::sin(a), 0}, side{-dir.y * 0.012f, dir.x * 0.012f, 0};
        for (const V3& p : {root - side, root + side, root + dir * 0.1f + up * 0.06f}) g.vert(p, up, stem * 0.8f, -1.0f, 0);
    }
    return g.mesh;
}

Mesh fern() {
    Grower g(34);
    const V3 up{0, 0, 1}, dark{0.30f, 0.46f, 0.22f}, light{0.42f, 0.62f, 0.28f};
    for (int i = 0; i < 8; ++i) {  // fronds arching out of one crown
        const float a = 2 * kPi * i / 8 + g.d(-0.25f, 0.25f), L = g.d(0.42f, 0.62f), w = L * 0.55f;
        const V3 dir{std::cos(a), std::sin(a), 0}, side = V3{-dir.y, dir.x, 0} * w;
        const V3 mid = dir * (L * 0.5f) + up * (L * 0.52f), tip = dir * L + up * (L * 0.36f);
        g.card(side * -0.5f, side, mid, kFrond, up, up, dark * 0.7f, dark, 0, 0.55f);
        g.card(mid - side * 0.5f, side, tip - mid, kFrond, up, up, dark, light, 0.55f, 1);
    }
    return g.mesh;
}

Atlas leafAtlas() {
    Atlas out;
    constexpr int kN = Atlas::kCell, kLevels = 7;  // (to cells of 8 texels: beyond that they would run into each other)
    out.levels.resize(kLevels);
    for (int l = 0; l < kLevels; ++l) out.levels[l].resize(static_cast<size_t>(out.width >> l) * (out.height >> l) * 4);
    for (int cell = 0; cell < Atlas::kCols * Atlas::kRows; ++cell) {
        Painter p;
        paint(p, cell);
        // Where there is no leaf, the leaves' mean colour with no alpha: the filter's edges are leaf, not black.
        float mean[4] = {0, 0, 0, 1e-6f};
        for (size_t i = 0; i < p.px.size(); i += 4) {
            for (int k = 0; k < 3; ++k) mean[k] += p.px[i + k] * p.px[i + 3];
            mean[3] += p.px[i + 3];
        }
        std::vector<float> level = p.px;
        for (size_t i = 0; i < level.size(); i += 4)
            for (int k = 0; k < 3; ++k) level[i + k] = level[i + k] * level[i + 3] + mean[k] / mean[3] * (1 - level[i + 3]);
        const auto passing = [](const std::vector<float>& px, float scale) {
            size_t n = 0;
            for (size_t i = 3; i < px.size(); i += 4) n += px[i] * scale >= 0.5f;
            return static_cast<float>(n) / static_cast<float>(px.size() / 4);
        };
        const float wanted = passing(level, 1);
        for (int l = 0, n = kN; l < kLevels; ++l, n /= 2) {
            float lo = 0.5f, hi = 4;
            for (int i = 0; l > 0 && i < 10; ++i) (passing(level, (lo + hi) / 2) < wanted ? lo : hi) = (lo + hi) / 2;
            const float scale = l ? hi : 1;
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    for (int k = 0; k < 4; ++k) {
                        const float v = level[(static_cast<size_t>(y) * n + x) * 4 + k] * (k == 3 ? scale : 1);
                        out.levels[l][(static_cast<size_t>(cell / Atlas::kCols * n + y) * (out.width >> l) + cell % Atlas::kCols * n + x) * 4 + k] =
                            static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
                    }
            std::vector<float> half(static_cast<size_t>(n / 2) * (n / 2) * 4);
            for (int y = 0; y < n / 2; ++y)
                for (int x = 0; x < n / 2; ++x)
                    for (int k = 0; k < 4; ++k) {
                        const auto at = [&](int i, int j) { return level[(static_cast<size_t>(y * 2 + j) * n + x * 2 + i) * 4 + k]; };
                        half[(static_cast<size_t>(y) * (n / 2) + x) * 4 + k] = (at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1)) * 0.25f;
                    }
            level = std::move(half);
        }
    }
    return out;
}

}  // namespace illyria::game::foliage
