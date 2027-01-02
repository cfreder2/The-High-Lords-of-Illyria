#include "meshes.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "illyria/game/gmath.h"

namespace illyria::game {

namespace {

constexpr float kPi = 3.14159265f;

struct Builder {
    Mesh mesh;

    void tri(V3 a, V3 b, V3 c, V3 color) {
        V3 n = (b - a).cross(c - a).normalized();
        for (const V3& p : {a, b, c}) mesh.data.insert(mesh.data.end(), {p.x, p.y, p.z, n.x, n.y, n.z, color.x, color.y, color.z});
    }
    void quad(V3 a, V3 b, V3 c, V3 d, V3 color) {
        tri(a, b, c, color);
        tri(a, c, d, color);
    }
    // Axis-aligned box from lo to hi (no bottom face).
    void box(V3 lo, V3 hi, V3 color) {
        const V3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
                         {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
        quad(c[0], c[1], c[5], c[4], color);
        quad(c[1], c[2], c[6], c[5], color * 0.9f);
        quad(c[2], c[3], c[7], c[6], color);
        quad(c[3], c[0], c[4], c[7], color * 0.9f);
        quad(c[4], c[5], c[6], c[7], color * 1.08f);
    }
    // Cone or frustum around z: radius r0 at z0, r1 at z1, n sides.
    void frustum(float z0, float r0, float z1, float r1, int n, V3 color, float twist = 0) {
        for (int i = 0; i < n; ++i) {
            const float a0 = 2 * kPi * i / n + twist, a1 = 2 * kPi * (i + 1) / n + twist;
            const V3 p0{std::cos(a0) * r0, std::sin(a0) * r0, z0}, p1{std::cos(a1) * r0, std::sin(a1) * r0, z0};
            const V3 q0{std::cos(a0) * r1, std::sin(a0) * r1, z1}, q1{std::cos(a1) * r1, std::sin(a1) * r1, z1};
            if (r1 > 0) quad(p0, p1, q1, q0, color);
            else tri(p0, p1, q0, color);
        }
    }
    // A tapered limb from a to b (radius r0 to r1).
    void limb(V3 a, V3 b, float r0, float r1, int n, V3 color) {
        const V3 axis = (b - a).normalized();
        const V3 helper = std::fabs(axis.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0};
        const V3 u = axis.cross(helper).normalized(), v = axis.cross(u);
        for (int i = 0; i < n; ++i) {
            const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
            const V3 d0 = u * std::cos(a0) + v * std::sin(a0), d1 = u * std::cos(a1) + v * std::sin(a1);
            quad(a + d0 * r0, a + d1 * r0, b + d1 * r1, b + d0 * r1, color * (0.85f + 0.15f * std::cos(a0 - 0.6f)));
        }
    }
    // A box on axes ax, ay, az (unit) with half sizes h, all six faces.
    void block(V3 c, V3 ax, V3 ay, V3 az, V3 h, V3 color) {
        const V3 X = ax * h.x, Y = ay * h.y, Z = az * h.z;
        const V3 p[8] = {c - X - Y - Z, c + X - Y - Z, c + X + Y - Z, c - X + Y - Z,
                         c - X - Y + Z, c + X - Y + Z, c + X + Y + Z, c - X + Y + Z};
        const int f[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {1, 2, 6, 5}, {3, 0, 4, 7}};
        const float shade[6] = {0.7f, 1.08f, 0.95f, 0.95f, 0.88f, 0.88f};
        for (int i = 0; i < 6; ++i) quad(p[f[i][0]], p[f[i][1]], p[f[i][2]], p[f[i][3]], color * shade[i]);
    }
    // A quad turned to face `want`, whichever way its corners were given.
    void facing(V3 a, V3 b, V3 c, V3 d, V3 want, V3 color) {
        if ((b - a).cross(c - a).dot(want) < 0) quad(d, c, b, a, color);
        else quad(a, b, c, d, color);
    }
    // A quad whose foot (a, b) and head (c, d) differ in colour: the shade that gathers in a corner, laid in the vertices.
    void quad2(V3 a, V3 b, V3 c, V3 d, V3 low, V3 high) {
        const V3 n = (b - a).cross(c - a).normalized();
        const auto put = [&](V3 p, V3 col) { mesh.data.insert(mesh.data.end(), {p.x, p.y, p.z, n.x, n.y, n.z, col.x, col.y, col.z}); };
        put(a, low), put(b, low), put(c, high), put(a, low), put(c, high), put(d, high);
    }
    // A fluted shaft around z: `flutes` hollows between sharp arrises, radius r0 at z0 to r1 at z1.
    void fluted(float z0, float r0, float z1, float r1, int flutes, V3 color, float hollow = 0.9f) {
        const int n = flutes * 2;
        for (int i = 0; i < n; ++i) {
            const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
            const float k0 = i % 2 ? hollow : 1.0f, k1 = i % 2 ? 1.0f : hollow;
            const V3 p0{std::cos(a0) * r0 * k0, std::sin(a0) * r0 * k0, z0}, p1{std::cos(a1) * r0 * k1, std::sin(a1) * r0 * k1, z0};
            const V3 q0{std::cos(a0) * r1 * k0, std::sin(a0) * r1 * k0, z1}, q1{std::cos(a1) * r1 * k1, std::sin(a1) * r1 * k1, z1};
            quad(p0, p1, q1, q0, color);
        }
    }
    // A flat disc at z, radius r, n sides, facing up (or down).
    void disc(V3 c, float r, int n, V3 color, bool down = false) {
        for (int i = 0; i < n; ++i) {
            const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
            const V3 p0 = c + V3{std::cos(a0) * r, std::sin(a0) * r, 0}, p1 = c + V3{std::cos(a1) * r, std::sin(a1) * r, 0};
            if (down) tri(c, p1, p0, color);
            else tri(c, p0, p1, color);
        }
    }
    size_t mark() const { return mesh.data.size(); }
    // What was built since `from`, moved by d.
    void shift(size_t from, V3 d) {
        for (size_t v = from; v < mesh.data.size(); v += 9) mesh.data[v] += d.x, mesh.data[v + 1] += d.y, mesh.data[v + 2] += d.z;
    }
    // What was built since `from` is turned stone (a column's drums): the mesh shader reads green + 2 as that and
    // courses it in drums, not in blocks (shaders.h kMeshVs).
    void turned(size_t from) {
        for (size_t v = from; v < mesh.data.size(); v += 9) mesh.data[v + 7] += 2.0f;
    }
    // A wall's face with openings cut in it: from `origin` along u (unit, flat) for `width` and up for `height`, facing
    // u x up. Each opening (u0, u1, z0, z1 on the face) goes back `depth` between reveals in the wall's own stone,
    // shaded, to a pane of its own colour: a window's dark, a door's planks.
    struct Opening {
        float u0, u1, z0, z1;
        V3 pane;
    };
    void pierced(V3 origin, V3 u, float width, float height, const std::vector<Opening>& openings, float depth, V3 color) {
        const V3 out{u.y, -u.x, 0}, up{0, 0, 1};
        std::vector<float> zs{0, height};
        for (const Opening& o : openings) zs.push_back(o.z0), zs.push_back(o.z1);
        std::sort(zs.begin(), zs.end());
        for (size_t k = 0; k + 1 < zs.size(); ++k) {
            const float z0 = zs[k], z1 = zs[k + 1];
            if (z1 - z0 < 1e-5f) continue;
            std::vector<std::pair<float, float>> gaps;
            for (const Opening& o : openings)
                if (o.z0 <= z0 + 1e-5f && o.z1 >= z1 - 1e-5f) gaps.push_back({o.u0, o.u1});
            std::sort(gaps.begin(), gaps.end());
            float from = 0;
            const auto run = [&](float a, float b2) {
                if (b2 - a > 1e-5f) quad(origin + u * a + up * z0, origin + u * b2 + up * z0, origin + u * b2 + up * z1, origin + u * a + up * z1, color);
            };
            for (const auto& [a, b2] : gaps) run(from, a), from = b2;
            run(from, width);
        }
        for (const Opening& o : openings) {
            const V3 a = origin + u * o.u0 + up * o.z0, b2 = origin + u * o.u1 + up * o.z0, c = origin + u * o.u1 + up * o.z1, d = origin + u * o.u0 + up * o.z1;
            const V3 in = out * -depth;
            const V3 shade = color * 0.62f;
            facing(a, a + in, d + in, d, u, shade);
            facing(b2, b2 + in, c + in, c, u * -1.0f, shade * 0.9f);
            facing(d, d + in, c + in, c, up * -1.0f, shade * 0.7f);
            if (o.z0 > 1e-4f) facing(a, a + in, b2 + in, b2, up, shade * 1.25f);
            quad2(a + in, b2 + in, c + in, d + in, o.pane, o.pane * 0.55f);  // (darker under its head)
        }
    }
    // Faceted blob: an icosahedron, optionally squashed and dented.
    void blob(V3 centre, V3 radii, V3 color, float dent = 0, int seed = 0) {
        const float t = (1.0f + std::sqrt(5.0f)) / 2;
        V3 v[12] = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
                    {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
        for (int i = 0; i < 12; ++i) {
            const V3 u = v[i].normalized();
            const float wobble = 1.0f - dent * (0.5f + 0.5f * std::sin(static_cast<float>(i * 7 + seed * 13)));
            v[i] = centre + V3{u.x * radii.x, u.y * radii.y, u.z * radii.z} * wobble;
        }
        const int f[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                              {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
                              {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
        for (const auto& face : f) {
            // Slight per-face shade variation reads as foliage or rock facets.
            const float shade = 0.9f + 0.2f * (0.5f + 0.5f * std::sin(static_cast<float>(face[0] * 3 + face[1] * 5 + seed)));
            tri(v[face[0]], v[face[1]], v[face[2]], color * shade);
        }
    }
};

const V3 kBark{0.36f, 0.26f, 0.17f};

}  // namespace

namespace meshes {

namespace {
// A weathered stone sunk a little in the ground: a ball split fine, its sides broken off flat along a few planes, the
// corners left worn, lumps over it; normals smooth, so it is round where it is worn and flat where it is broken.
void stone(Mesh& m, V3 c, V3 r, V3 col, int seed, int splits = 1, int breaks = 7) {
    const auto die = [&](int i) { const float x = std::sin(static_cast<float>(seed * 37 + i) * 12.9898f + 4.1f) * 43758.5453f; return x - std::floor(x); };
    std::vector<V3> cuts;
    std::vector<float> at;
    for (int i = 0; i < breaks; ++i) {
        const float a = 2 * kPi * die(i), z = die(i + 40) * 1.5f - 0.5f, f = std::sqrt(std::max(1 - z * z, 0.0f));
        cuts.push_back({std::cos(a) * f, std::sin(a) * f, z}), at.push_back(0.66f + 0.24f * die(i + 80));
    }
    const auto lump = [&](V3 n, float k, float s) { return std::sin(n.x * k + s) * std::sin(n.y * k * 1.13f + s * 1.7f) * std::sin(n.z * k * 0.91f + s * 2.3f); };
    const auto shape = [&](V3 n) {
        float d = 1.0f + 0.12f * lump(n, 3.1f, seed * 1.3f);
        for (int i = 0; i < breaks; ++i)
            if (const float t = n.dot(cuts[i]); t > 0.05f) d = std::min(d, at[i] / t + 0.02f);
        d += 0.035f * lump(n, 8.3f, seed * 0.7f) + 0.018f * lump(n, 17.0f, seed * 2.1f);
        return V3{c.x + n.x * d * r.x, c.y + n.y * d * r.y, c.z + n.z * d * r.z};
    };
    const auto put = [&](V3 n) {
        V3 u = n.cross(std::fabs(n.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0}).normalized();
        const V3 v = n.cross(u), p = shape(n), e = (shape((n + u * 0.09f).normalized()) - p).cross(shape((n + v * 0.09f).normalized()) - p).normalized();
        const V3 k = col * std::clamp(0.72f + 0.34f * (p.z - c.z + r.z) / (2 * r.z) + 0.10f * lump(n, 5.0f, seed * 3.1f), 0.5f, 1.2f);
        m.data.insert(m.data.end(), {p.x, p.y, p.z, e.x, e.y, e.z, k.x, k.y, k.z});
    };
    const std::function<void(V3, V3, V3, int)> split = [&](V3 a, V3 b, V3 d, int depth) {
        if (depth == 0) return put(a), put(b), put(d);
        const V3 ab = (a + b).normalized(), bd = (b + d).normalized(), da = (d + a).normalized();
        split(a, ab, da, depth - 1), split(ab, b, bd, depth - 1), split(da, bd, d, depth - 1), split(ab, bd, da, depth - 1);
    };
    const V3 p[6] = {{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int i = 0; i < 4; ++i) split(p[i], p[(i + 1) % 4], p[4], splits + 1), split(p[(i + 1) % 4], p[i], p[5], splits);
}
}  // namespace

std::vector<Mesh> rockVariants() {
    const V3 grey{0.5f, 0.48f, 0.45f}, warm{0.55f, 0.5f, 0.44f};
    std::vector<Mesh> out(4);
    stone(out[0], {0, 0, 0.32f}, {1.05f, 0.88f, 0.8f}, grey, 6);
    stone(out[1], {0, 0, 0.14f}, {1.18f, 0.95f, 0.36f}, grey * 1.05f, 70);        // a slab
    stone(out[2], {0, 0, 0.45f}, {0.64f, 0.54f, 1.12f}, grey * 0.88f, 72, 1, 10);  // a shard, and a piece off it
    stone(out[2], {0.5f, 0.22f, 0.14f}, {0.36f, 0.3f, 0.3f}, grey * 0.9f, 73, 0);
    stone(out[3], {0, 0, 0.27f}, {0.74f, 0.63f, 0.62f}, warm, 74);  // three together, warmer
    stone(out[3], {0.75f, 0.32f, 0.14f}, {0.42f, 0.36f, 0.36f}, warm * 0.92f, 75, 0);
    stone(out[3], {-0.54f, 0.58f, 0.1f}, {0.34f, 0.31f, 0.28f}, warm * 1.08f, 76, 0);
    return out;
}

Mesh stump() {
    Builder b;
    const V3 wood{0.62f, 0.5f, 0.34f};
    // Base at the origin, about 0.5 across; the broken top lies beside it.
    b.frustum(0, 0.32f, 0.35f, 0.26f, 8, kBark);
    b.frustum(0.35f, 0.26f, 0.36f, 0, 8, wood);
    for (int i = 0; i < 4; ++i) {
        const float a = i * 1.57f + 0.4f;
        b.limb({std::cos(a) * 0.25f, std::sin(a) * 0.25f, 0.08f}, {std::cos(a) * 0.5f, std::sin(a) * 0.5f, -0.05f}, 0.07f, 0.03f, 4, kBark * 0.9f);
    }
    b.limb({0.4f, 0.1f, 0.18f}, {1.6f, 0.5f, 0.15f}, 0.2f, 0.16f, 7, kBark);
    return b.mesh;
}

Mesh house() {
    // The shader (shaders.h houseSurface) tells the parts apart by where they are in this unit space: keep them together.
    Builder b;
    const V3 wall{0.82f, 0.76f, 0.62f}, roof{0.55f, 0.22f, 0.14f}, door{0.3f, 0.2f, 0.12f}, beam{0.35f, 0.25f, 0.15f};
    const V3 c[8] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}, {-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}};
    b.quad(c[0], c[1], c[5], c[4], wall);
    b.quad(c[1], c[2], c[6], c[5], wall * 0.92f);
    b.quad(c[2], c[3], c[7], c[6], wall);
    b.quad(c[3], c[0], c[4], c[7], wall * 0.92f);
    // Gables and a pitched roof along y: a slab with its own thickness, so the eaves and the verges have an edge (boards
    // under the tiles: a fascia along each eave, a bargeboard up each verge) and the overhang an underside.
    const float eaveX = 1.15f, eaveZ = 0.9f, ridgeZ = 1.7f, endY = 1.1f, thick = 0.05f;
    const V3 ridge0{0, -endY, ridgeZ}, ridge1{0, endY, ridgeZ}, down{0, 0, -thick};
    b.tri({-1, -1, 1}, {1, -1, 1}, {0, -1, ridgeZ}, wall * 0.95f);
    b.tri({1, 1, 1}, {-1, 1, 1}, {0, 1, ridgeZ}, wall * 0.95f);
    for (float side : {-1.0f, 1.0f}) {
        const V3 e0{side * eaveX, -endY, eaveZ}, e1{side * eaveX, endY, eaveZ};
        const V3 tile = roof * (side < 0 ? 1.0f : 0.85f);
        if (side < 0) b.quad(e0, ridge0, ridge1, e1, tile);
        else b.quad(e1, ridge1, ridge0, e0, tile);
        if (side < 0) b.quad(e1 + down, ridge1 + down, ridge0 + down, e0 + down, beam * 0.7f);  // the underside
        else b.quad(e0 + down, ridge0 + down, ridge1 + down, e1 + down, beam * 0.7f);
        if (side < 0) b.quad(e1, e1 + down, e0 + down, e0, beam);  // the fascia
        else b.quad(e0, e0 + down, e1 + down, e1, beam);
        for (float end : {-1.0f, 1.0f}) {  // the bargeboards
            const V3 e{side * eaveX, end * endY, eaveZ}, r{0, end * endY, ridgeZ};
            if (side * end > 0) b.quad(e, r, r + down, e + down, beam * 0.9f);
            else b.quad(r, e, e + down, r + down, beam * 0.9f);
        }
    }
    // The ridge: a course of tiles laid over the joint.
    const float capX = 0.09f, capZ = ridgeZ - 0.035f, capTop = ridgeZ + 0.035f;
    b.quad({-capX, -endY, capZ}, {0, -endY, capTop}, {0, endY, capTop}, {-capX, endY, capZ}, roof * 0.78f);
    b.quad({capX, endY, capZ}, {0, endY, capTop}, {0, -endY, capTop}, {capX, -endY, capZ}, roof * 0.7f);
    // A chimney of stone through the roof, off the ridge; its flue.
    const V3 flue{0.5f, 0.47f, 0.43f};
    const V3 lo{0.24f, 0.36f, 1.3f}, hi{0.44f, 0.58f, 1.9f};
    b.quad({lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z}, flue);
    b.quad({hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {hi.x, lo.y, hi.z}, flue * 0.9f);
    b.quad({hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, flue);
    b.quad({lo.x, hi.y, lo.z}, {lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, flue * 0.9f);
    b.quad({lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}, flue * 0.3f);
    // The rafters' ends under each eave, out of the wall to the fascia.
    for (float side : {-1.0f, 1.0f}) {
        for (int i = 0; i < 7; ++i) {
            const float y = -0.9f + 0.3f * static_cast<float>(i), w = 0.035f;
            const V3 in{side * 1.0f, y, 0.955f}, out{side * (eaveX - 0.01f), y, eaveZ - thick}, drop{0, 0, -0.045f};
            b.facing(in + V3{0, -w, 0}, out + V3{0, -w, 0}, out + V3{0, -w, 0} + drop, in + V3{0, -w, 0} + drop, {0, -1, 0}, beam * 0.75f);
            b.facing(in + V3{0, w, 0}, out + V3{0, w, 0}, out + V3{0, w, 0} + drop, in + V3{0, w, 0} + drop, {0, 1, 0}, beam * 0.75f);
            b.facing(in + V3{0, -w, 0} + drop, out + V3{0, -w, 0} + drop, out + V3{0, w, 0} + drop, in + V3{0, w, 0} + drop, {0, 0, -1}, beam * 0.55f);
        }
    }
    // The door in its frame (two posts and a lintel standing proud of the wall, the door set back between them), a
    // stone step before it; timber beams on the long sides.
    b.quad({1.002f, -0.2f, 0}, {1.002f, 0.2f, 0}, {1.002f, 0.2f, 0.6f}, {1.002f, -0.2f, 0.6f}, door);
    const float proud = 1.035f;
    for (float side : {-1.0f, 1.0f}) {
        const float y0 = side * 0.2f, y1 = side * 0.25f;
        b.facing({proud, y0, 0}, {proud, y1, 0}, {proud, y1, 0.66f}, {proud, y0, 0.66f}, {1, 0, 0}, door * 1.25f);
        b.facing({1.002f, y0, 0}, {proud, y0, 0}, {proud, y0, 0.6f}, {1.002f, y0, 0.6f}, {0, -side, 0}, door * 0.7f);
        b.facing({1.0f, y1, 0}, {proud, y1, 0}, {proud, y1, 0.66f}, {1.0f, y1, 0.66f}, {0, side, 0}, door * 0.95f);
    }
    b.facing({proud, -0.2f, 0.6f}, {proud, 0.2f, 0.6f}, {proud, 0.2f, 0.66f}, {proud, -0.2f, 0.66f}, {1, 0, 0}, door * 1.25f);
    b.facing({1.002f, -0.2f, 0.6f}, {proud, -0.2f, 0.6f}, {proud, 0.2f, 0.6f}, {1.002f, 0.2f, 0.6f}, {0, 0, -1}, door * 0.55f);
    b.quad({1.003f, -1, 0.95f}, {1.003f, 1, 0.95f}, {1.003f, 1, 1.0f}, {1.003f, -1, 1.0f}, beam);
    b.quad({-1.003f, 1, 0.95f}, {-1.003f, -1, 0.95f}, {-1.003f, -1, 1.0f}, {-1.003f, 1, 1.0f}, beam);
    return b.mesh;
}

Mesh pillar() {
    Builder b;
    const V3 stone{0.78f, 0.75f, 0.68f};
    b.frustum(0, kPillarFoot, 0.06f, kPillarFoot, 8, stone * 0.9f);
    b.frustum(0.06f, 1.0f, 0.92f, 0.9f, 8, stone);
    b.frustum(0.92f, 1.2f, 1.0f, 1.2f, 8, stone * 1.05f);
    b.frustum(1.0f, 1.2f, 1.0f, 0, 8, stone * 1.05f);
    return b.mesh;
}

Mesh capsule() {
    Builder b;
    // Along x: an octagonal tube with pointed caps.
    const int n = 8;
    for (int i = 0; i < n; ++i) {
        const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
        const V3 r0{0, std::cos(a0) * 0.5f, std::sin(a0) * 0.5f}, r1{0, std::cos(a1) * 0.5f, std::sin(a1) * 0.5f};
        const V3 left{-0.5f, 0, 0}, right{0.5f, 0, 0};
        const V3 l0 = left + r0 * 0.9f + V3{0.1f, 0, 0}, l1 = left + r1 * 0.9f + V3{0.1f, 0, 0};
        const V3 q0 = right + r0 * 0.9f - V3{0.1f, 0, 0}, q1 = right + r1 * 0.9f - V3{0.1f, 0, 0};
        b.quad(l0, q0, q1, l1, {1, 1, 1});
        b.tri(left, l1, l0, {1, 1, 1});
        b.tri(right, q0, q1, {1, 1, 1});
    }
    return b.mesh;
}

Mesh sphere() {
    // Not quite round: what it is used for is flesh (renderer_gore.cpp) and, when a picture is wanting, a head.
    Builder b;
    constexpr int kAround = 14, kUp = 9;
    const auto at = [](int i, int j) {
        const float a = 6.2831853f * static_cast<float>(i % kAround) / kAround, e = 3.1415927f * static_cast<float>(j) / kUp;
        const V3 n{std::cos(a) * std::sin(e), std::sin(a) * std::sin(e), -std::cos(e)};
        return n * (0.48f + 0.035f * std::sin(n.x * 7.0f + n.y * 4.0f) * std::cos(n.z * 6.0f + n.y * 3.0f));
    };
    for (int j = 0; j < kUp; ++j)
        for (int i = 0; i < kAround; ++i) {
            const V3 p = at(i, j), q = at(i + 1, j), r = at(i + 1, j + 1), s = at(i, j + 1);
            if (j > 0) b.tri(p, q, r, {1, 1, 1});
            if (j + 1 < kUp) b.tri(p, r, s, {1, 1, 1});
        }
    return b.mesh;
}

Mesh boulder() {
    Builder b;
    // A ball of twenty faces, each split in four three times over (1280), every corner pushed out or in by the stone's own lumps
    // and worn flats, and its light taken from the shape itself: no facet is to be seen. Its surface (grain, cracks, pits, and
    // the blood and mud it has rolled through) is the shader's, boulderSurface. Colour: red is the shade in its hollows; green
    // and blue let the instance's stains through.
    static const V3 kLumps[] = {{0.3f, 0.2f, 0.93f}, {-0.8f, 0.3f, 0.52f}, {0.5f, -0.8f, 0.33f}, {-0.2f, -0.6f, -0.77f}, {0.9f, 0.4f, -0.17f}, {-0.5f, 0.8f, -0.33f}, {0.1f, 0.95f, 0.3f}};
    static const float kSwell[] = {0.05f, -0.075f, 0.045f, -0.065f, 0.045f, -0.055f, 0.04f};
    const auto shape = [](V3 n) {
        float r = 0.5f;
        for (int i = 0; i < 7; ++i) {
            const float d = n.dot(kLumps[i].normalized());
            if (d > 0.45f) {
                const float t = (d - 0.45f) / 0.55f;
                r += kSwell[i] * t * t * (3.0f - 2.0f * t);
            }
        }
        r += 0.014f * std::sin(n.x * 9.1f + n.y * 5.3f) * std::cos(n.z * 7.7f + n.x * 3.1f) + 0.007f * std::sin(n.y * 17.0f + n.z * 13.0f) * std::cos(n.x * 15.0f);
        return n * r;
    };
    const auto corner = [&](V3 n) {
        const V3 u = n.cross(std::fabs(n.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0}).normalized(), v = n.cross(u), p = shape(n);
        constexpr float kStep = 0.02f;
        V3 m = (shape((n + u * kStep).normalized()) - shape((n - u * kStep).normalized())).cross(shape((n + v * kStep).normalized()) - shape((n - v * kStep).normalized())).normalized();
        if (m.dot(n) < 0) m = m * -1.0f;
        const float shade = std::clamp(1.0f + (p.length() - 0.5f) * 2.2f, 0.75f, 1.15f);
        b.mesh.data.insert(b.mesh.data.end(), {p.x, p.y, p.z, m.x, m.y, m.z, shade, 1.0f, 1.0f});
    };
    const std::function<void(V3, V3, V3, int)> split = [&](V3 a, V3 bb, V3 c, int depth) {
        if (depth == 0) return corner(a), corner(bb), corner(c);
        const V3 ab = (a + bb).normalized(), bc = (bb + c).normalized(), ca = (c + a).normalized();
        split(a, ab, ca, depth - 1);
        split(ab, bb, bc, depth - 1);
        split(ca, bc, c, depth - 1);
        split(ab, bc, ca, depth - 1);
    };
    const float t = 1.618034f;
    V3 v[12] = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    for (V3& p : v) p = p.normalized();
    static const int kFaces[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
                                      {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    for (const auto& f : kFaces) split(v[f[0]], v[f[1]], v[f[2]], 3);
    return b.mesh;
}

namespace {
// A cone's colour is a marker, not a colour: the mesh shader (uOwned) paints it in its town holder's colour, times
// colour.r (its shade).
const V3 kStone{0.66f, 0.63f, 0.57f}, kCone{1.0f, 1.0f, 3.0f};
}  // namespace

Mesh wall() {
    Builder b;
    b.box({-1, -1, 0}, {1, 1, 1}, kStone);
    // Merlons along the top, in unit space: the instance's x scale sets the length.
    for (int i = 0; i < 10; ++i) {
        const float x0 = -1 + i * 0.2f + 0.02f;
        b.box({x0, -1, 1}, {x0 + 0.1f, 1, 1.18f}, kStone * 0.95f);
    }
    return b.mesh;
}

Mesh tower() {
    Builder b;
    b.frustum(0, 1.04f, 0.1f, 1.0f, 10, kStone * 0.92f);  // battered foot
    b.frustum(0.1f, 1.0f, 1.0f, 0.92f, 10, kStone);
    b.frustum(0.93f, 0.93f, 0.97f, 1.08f, 10, kStone * 0.8f);  // corbelled out under the eave
    b.frustum(0.97f, 1.08f, 1.06f, 1.08f, 10, kStone * 0.9f);
    // The roof: a bell-cast eave thrown out over the wall, then the spire (the banner's pole is its finial).
    b.frustum(1.06f, 1.2f, 1.17f, 1.0f, 10, V3{0.86f, 1.0f, 3.0f});
    b.frustum(1.17f, 1.0f, 1.75f, 0, 10, kCone);
    b.frustum(1.06f, 1.2f, 1.06f, 0, 10, kStone * 0.5f);  // (the eave's underside)
    // Arrow loops.
    for (int i = 0; i < 5; ++i) {
        const float a = 2 * kPi * (2 * i + 0.5f) / 10, z = 0.38f + 0.2f * static_cast<float>(i % 2);
        const float r = (1.0f - 0.089f * (z - 0.04f)) * std::cos(kPi / 10) + 0.004f;
        const V3 o{std::cos(a) * r, std::sin(a) * r, z}, t{-std::sin(a) * 0.025f, std::cos(a) * 0.025f, 0};
        b.quad(o - t, o + t, o + t + V3{0, 0, 0.13f}, o - t + V3{0, 0, 0.13f}, V3{0.1f, 0.09f, 0.08f});
    }
    return b.mesh;
}

Mesh curtain() {
    Builder b;
    b.box({-1, -1, 0}, {1, 1, 1}, kStone);
    // The walk itself, worn darker (the parapet is drawn on it, as blocks).
    b.quad({-1, -1, 1.002f}, {1, -1, 1.002f}, {1, 1, 1.002f}, {-1, 1, 1.002f}, kStone * 0.8f);
    return b.mesh;
}

Mesh block() {
    Builder b;
    b.box({-1, -1, 0}, {1, 1, 1}, kStone * 0.95f);
    return b.mesh;
}

Mesh gallery(float width) {
    // One piece of a gallery round a tower at the walk (the sim's
    // Continent::Castle::Gallery): its floor from inside the tower's face
    // (y = 0) out to its edge (y = width), its top at z = 0, worn like the
    // walk, and under it a corbel stepped back to the tower. x runs across
    // the piece (scaled to its width); the rest is in metres.
    Builder b;
    b.box({-1, -0.5f, -0.4f}, {1, width, 0}, kStone * 0.95f);
    b.quad({-1, -0.5f, 0.002f}, {1, -0.5f, 0.002f}, {1, width, 0.002f}, {-1, width, 0.002f}, kStone * 0.8f);
    b.box({-0.22f, 0, -0.75f}, {0.22f, width * 0.9f, -0.4f}, kStone * 0.9f);
    b.box({-0.18f, 0, -1.1f}, {0.18f, width * 0.6f, -0.75f}, kStone * 0.85f);
    b.box({-0.14f, 0, -1.45f}, {0.14f, width * 0.3f, -1.1f}, kStone * 0.8f);
    return b.mesh;
}

namespace {
const V3 kOak{0.40f, 0.27f, 0.15f}, kIron{0.17f, 0.17f, 0.19f};
// One door leaf of planks, hinged at `hinge`, running `dir` (unit, flat) for
// `len`, swung so its outer face looks along `face`. Heights are per plank
// (a broken leaf is jagged); bands of iron cross what is left.
void leaf(Builder& b, V3 hinge, V3 dir, V3 face, float len, const float* heights, int planks, float thick) {
    const V3 up{0, 0, 1};
    const float w = len / planks;
    float lowest = 1;
    for (int i = 0; i < planks; ++i) {
        const float h = heights[i];
        lowest = std::min(lowest, h);
        const float shade = 0.9f + 0.2f * std::fabs(std::sin(static_cast<float>(i) * 2.3f + hinge.x * 5));
        b.block(hinge + dir * (w * (i + 0.5f)) + up * (h / 2), dir, face, up, {w * 0.47f, thick, h / 2}, kOak * shade);
    }
    // Iron bands and their studs, on the outer face, only where every plank still reaches.
    for (float z : {0.12f, 0.48f, 0.84f}) {
        if (z + 0.03f > lowest) break;
        b.block(hinge + dir * (len / 2) + face * (thick * 1.25f) + up * z, dir, face, up, {len * 0.48f, thick * 0.3f, 0.025f}, kIron);
        for (int i = 0; i < planks; i += 2)
            b.block(hinge + dir * (w * (i + 0.5f)) + face * (thick * 1.6f) + up * z, dir, face, up, {0.012f, 0.012f, 0.012f}, kIron * 1.4f);
    }
}
}  // namespace

Mesh gate(bool broken) {
    // Across x in [-1, 1], +y outward, z in [0, 1]: scaled by the half-width
    // across and out, and by the passage height up.
    Builder b;
    const float thick = 0.03f;
    const int planks = 6;
    if (!broken) {
        const float full[planks] = {1, 1, 1, 1, 1, 1};
        leaf(b, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, 0.995f, full, planks, thick);
        leaf(b, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, 0.995f, full, planks, thick);
        // Ring pulls on the outer face, and the crossbar's ends showing past the posts.
        for (float x : {-0.12f, 0.12f}) b.limb({x, thick * 2.2f, 0.43f}, {x, thick * 2.2f, 0.37f}, 0.03f, 0.03f, 5, kIron * 1.3f);
        b.block({0, -thick * 2, 0.5f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.0f, thick, 0.035f}, kOak * 0.8f);
        return b.mesh;
    }
    // Battered in: each leaf hangs inward off its hinges, splintered, and
    // the rest of the timbers lie strewn in the passage.
    const float left[planks] = {0.62f, 0.44f, 0.51f, 0.3f, 0.22f, 0.14f};
    const float right[planks] = {0.55f, 0.6f, 0.33f, 0.4f, 0.18f, 0.25f};
    const float swing = 1.15f;
    leaf(b, {-1, 0, 0}, {std::cos(swing), -std::sin(swing), 0}, {std::sin(swing), std::cos(swing), 0}, 0.9f, left, planks, thick);
    leaf(b, {1, 0, 0}, {-std::cos(swing * 0.8f), -std::sin(swing * 0.8f), 0}, {-std::sin(swing * 0.8f), std::cos(swing * 0.8f), 0}, 0.9f, right, planks, thick);
    for (int i = 0; i < 7; ++i) {
        const float a = static_cast<float>(i) * 1.7f + 0.4f;
        const V3 dir{std::cos(a), std::sin(a), 0};
        const V3 at{std::sin(static_cast<float>(i) * 2.9f) * 0.55f, -0.15f - 0.13f * static_cast<float>(i % 4), 0.012f};
        b.block(at, dir, {-dir.y, dir.x, 0}, {0, 0, 1}, {0.16f + 0.06f * static_cast<float>(i % 3), 0.035f, 0.012f}, kOak * (0.75f + 0.05f * static_cast<float>(i % 4)));
    }
    // A bent band lying among them.
    b.block({0.2f, -0.35f, 0.006f}, {0.94f, 0.34f, 0}, {-0.34f, 0.94f, 0}, {0, 0, 1}, {0.3f, 0.02f, 0.005f}, kIron);
    return b.mesh;
}

Mesh gateLeaf(bool right) {
    // One leaf alone, to swing on its hinge at the origin: it reaches along +x (or -x for the right-hand leaf) the half of the
    // passage, +y its outer face, z in [0, 1]; the renderer turns it about the hinge as the doors open and shut.
    Builder b;
    const float thick = 0.03f, dir = right ? -1.0f : 1.0f;
    const float full[6] = {1, 1, 1, 1, 1, 1};
    leaf(b, {0, 0, 0}, {dir, 0, 0}, {0, 1, 0}, 0.995f, full, 6, thick);
    b.limb({dir * 0.88f, thick * 2.2f, 0.43f}, {dir * 0.88f, thick * 2.2f, 0.37f}, 0.03f, 0.03f, 5, kIron * 1.3f);  // the ring pull
    return b.mesh;
}

Mesh drum() {
    Builder b;
    b.frustum(0, 1.08f, 0.15f, 1.0f, 14, kStone * 0.92f);  // battered base
    b.frustum(0.15f, 1.0f, 0.95f, 0.96f, 14, kStone);
    b.frustum(0.95f, 1.06f, 1.0f, 1.06f, 14, kStone * 0.9f);  // corbels
    b.frustum(1.0f, 1.06f, 1.0f, 0.0f, 14, kStone * 0.8f);    // the top
    for (int i = 0; i < 10; ++i) {
        const float a = 2 * kPi * i / 10;
        const V3 c{std::cos(a) * 0.98f, std::sin(a) * 0.98f, 1.0f};
        const V3 t{-std::sin(a), std::cos(a), 0};
        const V3 r{std::cos(a), std::sin(a), 0};
        const V3 p0 = c - t * 0.16f - r * 0.08f, p1 = c + t * 0.16f - r * 0.08f;
        const V3 p2 = c + t * 0.16f + r * 0.08f, p3 = c - t * 0.16f + r * 0.08f;
        const V3 up{0, 0, 0.16f};
        b.quad(p3, p2, p2 + up, p3 + up, kStone * 0.95f);
        b.quad(p1, p0, p0 + up, p1 + up, kStone * 0.85f);
        b.quad(p2, p1, p1 + up, p2 + up, kStone * 0.9f);
        b.quad(p0, p3, p3 + up, p0 + up, kStone * 0.9f);
        b.quad(p0 + up, p1 + up, p2 + up, p3 + up, kStone);
    }
    // Arrow slits.
    for (int i = 0; i < 4; ++i) {
        const float a = 2 * kPi * (i + 0.5f) / 4;
        const V3 r{std::cos(a) * 1.002f, std::sin(a) * 1.002f, 0}, t{-std::sin(a) * 0.03f, std::cos(a) * 0.03f, 0};
        for (float z : {0.45f, 0.72f}) b.quad(r - t + V3{0, 0, z}, r + t + V3{0, 0, z}, r + t + V3{0, 0, z + 0.12f}, r - t + V3{0, 0, z + 0.12f}, V3{0.12f, 0.11f, 0.1f});
    }
    return b.mesh;
}

Mesh keep() {
    // Everything a man could touch stands within the battle's box for the keep ([-1, 1]^2): the wall's face is set
    // back (kWall), so the plinth, the buttresses, the string courses and the sills have room to stand proud of it.
    // Only the parapet on its corbels and the corner turrets, far overhead, oversail the box.
    Builder b;
    const V3 dark{0.075f, 0.07f, 0.065f}, oak{0.25f, 0.17f, 0.1f};
    const auto up = [](float z) { return V3{0, 0, z}; };
    const float kWall = 0.962f, kHead = 0.94f, kOver = 1.03f;
    for (int side = 0; side < 4; ++side) {
        const V3 u = side == 0 ? V3{1, 0, 0} : side == 1 ? V3{0, 1, 0} : side == 2 ? V3{-1, 0, 0} : V3{0, -1, 0};  // along the face
        const V3 o{u.y, -u.x, 0};                                                                               // out of it
        // The face, its windows and (in the -y face) the door let into it: loops to the lowest floor, a pair of
        // lancets to each floor above, each with a sill under it and a hood over it.
        std::vector<Builder::Opening> openings;
        for (float at : {-0.45f, 0.45f}) {
            const float x = at + kWall;
            if (side == 0 && at < 0) openings.push_back({x - 0.085f, x + 0.085f, 0, 0.155f, oak});
            else openings.push_back({x - 0.013f, x + 0.013f, 0.19f, 0.27f, dark});
            for (float z : {0.42f, 0.68f}) {
                openings.push_back({x - 0.036f, x + 0.036f, z, z + 0.115f, dark});
                const V3 c = o * kWall + u * at + up(z);
                for (float edge : {-0.016f, 0.115f}) {  // sill, hood
                    const float w = 0.052f;
                    const V3 lo = c + up(edge), tip = o * 0.014f;
                    b.quad(lo - u * w + tip, lo + u * w + tip, lo + u * w + tip + up(0.016f), lo - u * w + tip + up(0.016f), kStone * 1.1f);
                    b.quad(lo - u * w + tip + up(0.016f), lo + u * w + tip + up(0.016f), lo + u * w + up(0.024f), lo - u * w + up(0.024f), kStone * 1.14f);
                    b.facing(lo - u * w, lo + u * w, lo + u * w + tip, lo - u * w + tip, {0, 0, -1}, kStone * 0.6f);
                }
            }
        }
        b.pierced(o * kWall - u * kWall, u, 2 * kWall, kHead, openings, 0.035f, kStone);
        if (side == 0) {  // the door's lintel and its step
            const V3 c = o * kWall + u * -0.45f;
            b.block(c + up(0.167f), u, o, {0, 0, 1}, {0.11f, 0.014f, 0.012f}, kStone * 1.1f);
            b.block(c + o * 0.015f + up(0.006f), u, o, {0, 0, 1}, {0.1f, 0.02f, 0.006f}, kStone * 0.95f);
        }
        // A battered plinth, clasping buttresses at the corners and a pilaster up the middle of each face, a string
        // course at each floor, and a row of corbels that carries the parapet out over the wall.
        b.quad(o - u, o + u, o * kWall + u * kWall + up(0.06f), o * kWall - u * kWall + up(0.06f), kStone * 0.9f);
        for (float at : {-0.867f, 0.0f, 0.867f}) {
            const float half = at == 0 ? 0.08f : 0.095f, top = at == 0 ? 0.84f : 0.9f, deep = 0.995f - kWall;
            const V3 c = o * 0.995f + u * at;
            b.quad2(c - u * half, c + u * half, c + u * half + up(top), c - u * half + up(top), kStone * 0.95f, kStone * 1.04f);
            b.quad(c + u * half, c + u * half - o * deep, c + u * half - o * deep + up(top), c + u * half + up(top), kStone * 0.82f);
            b.quad(c - u * half - o * deep, c - u * half, c - u * half + up(top), c - u * half - o * deep + up(top), kStone * 0.82f);
            b.quad(c - u * half + up(top), c + u * half + up(top), c + u * half - o * deep + up(top + 0.04f), c - u * half - o * deep + up(top + 0.04f), kStone * 1.06f);
        }
        for (float z : {0.33f, 0.6f}) {
            const float out = kWall + 0.014f;
            const V3 c = o * out + up(z);
            b.quad(c - u * out, c + u * out, c + u * out + up(0.018f), c - u * out + up(0.018f), kStone * 1.06f);
            b.quad(c - u * out + up(0.018f), c + u * out + up(0.018f), o * kWall + u * kWall + up(z + 0.028f), o * kWall - u * kWall + up(z + 0.028f), kStone * 1.1f);
            b.facing(c - u * out, c + u * out, o * kWall + u * kWall + up(z), o * kWall - u * kWall + up(z), {0, 0, -1}, kStone * 0.55f);
        }
        for (int i = 0; i < 12; ++i) {
            const V3 c = o * kWall + u * (-0.9f + i * 0.1636f) + up(0.87f), tip = o * (kOver - kWall) + up(0.07f);
            b.quad(c - u * 0.03f, c + u * 0.03f, c + u * 0.03f + tip, c - u * 0.03f + tip, kStone * 0.7f);
            b.tri(c + u * 0.03f, c + u * 0.03f + up(0.07f), c + u * 0.03f + tip, kStone * 0.66f);
            b.tri(c - u * 0.03f, c - u * 0.03f + tip, c - u * 0.03f + up(0.07f), kStone * 0.66f);
        }
        // (the parapet's underside between them, in its own shade)
        b.facing(o * kWall - u * kWall + up(kHead), o * kWall + u * kWall + up(kHead), o * kOver + u * kOver + up(kHead), o * kOver - u * kOver + up(kHead), {0, 0, -1}, kStone * 0.45f);
    }
    b.box({-kOver, -kOver, kHead}, {kOver, kOver, 1.0f}, kStone * 0.9f);
    for (int side = 0; side < 4; ++side) {
        for (int i = 0; i < 7; ++i) {
            const float t0 = -1 + i * 0.3f + 0.05f, t1 = t0 + 0.15f, in = kOver - 0.09f;
            const V3 lo = side == 0 ? V3{t0, -kOver, 1} : side == 1 ? V3{t0, in, 1} : side == 2 ? V3{-kOver, t0, 1} : V3{in, t0, 1};
            const V3 hi = side == 0 ? V3{t1, -in, 1.08f} : side == 1 ? V3{t1, kOver, 1.08f} : side == 2 ? V3{-in, t1, 1.08f} : V3{kOver, t1, 1.08f};
            b.box(lo, hi, kStone * 0.95f);
        }
    }
    // Corner turrets rise above the roof on their corbels, with tiled caps and a gilt ball on each.
    for (int k = 0; k < 4; ++k) {
        const size_t from = b.mark();
        b.frustum(0.52f, 0.06f, 0.62f, 0.2f, 8, kStone * 0.75f);
        b.frustum(0.62f, 0.2f, 1.18f, 0.2f, 8, kStone * 0.95f);
        b.frustum(1.14f, 0.225f, 1.18f, 0.225f, 8, kStone * 0.85f);  // (a ring under the eave)
        b.frustum(1.18f, 0.28f, 1.24f, 0.21f, 8, V3{0.86f, 1.0f, 3.0f});
        b.frustum(1.24f, 0.21f, 1.46f, 0.0f, 8, kCone);
        b.frustum(1.18f, 0.28f, 1.18f, 0.0f, 8, kStone * 0.5f);
        b.blob({0, 0, 1.47f}, {0.022f, 0.022f, 0.022f}, {1.0f, 0.9f, 0.5f}, 0, 11);
        b.shift(from, {k & 1 ? 0.92f : -0.92f, k & 2 ? 0.92f : -0.92f, 0});
    }
    return b.mesh;
}

Mesh ramp() {
    // A stair of stone, kRampSteps treads from the ground (x = -1) to the landing (x = 1, z = 1). The sim walks the
    // one plane from foot to head; the treads lie half a riser under it at their backs and half over it at their
    // noses, so a man's feet are never more than half a riser (a hand's breadth) from the stone. The sides run on
    // below the ground (z < 0), so the foot meets the ground wherever it dips a little; they are the curtain's faces,
    // and the landing at the top is a curtain block: stair, landing and walk read as one paved way.
    Builder b;
    const float base = -0.15f;
    const int n = kRampSteps;
    for (int i = 0; i < n; ++i) {
        const float x0 = -1 + 2.0f * static_cast<float>(i) / n, x1 = -1 + 2.0f * static_cast<float>(i + 1) / n;
        const float z = (static_cast<float>(i) + 0.5f) / n, below = i == 0 ? base : (static_cast<float>(i) - 0.5f) / n;
        b.quad({x0, 1, below}, {x0, -1, below}, {x0, -1, z}, {x0, 1, z}, kStone * 0.74f);  // the riser
        b.quad2({x0, 1, z}, {x0, -1, z}, {x1, -1, z}, {x1, 1, z}, kStone * 0.86f, kStone * 0.66f);  // the tread, shaded at its back
        b.quad({x0, -1, base}, {x1, -1, base}, {x1, -1, z}, {x0, -1, z}, kStone);    // the sides
        b.quad({x1, 1, base}, {x0, 1, base}, {x0, 1, z}, {x1, 1, z}, kStone);
    }
    b.quad({1, -1, base}, {1, 1, base}, {1, 1, 1}, {1, -1, 1}, kStone * 0.9f);  // the high end, against the landing
    return b.mesh;
}

namespace {
// The banners' turned pole, collar and gilt finial, z from 0 to 1.
void turnedPole(Builder& b) {
    const V3 wood{0.3f, 0.22f, 0.15f}, gilt{0.85f, 0.66f, 0.25f};
    b.frustum(0, 0.016f, 0.955f, 0.011f, 8, wood);
    b.frustum(0.93f, 0.017f, 0.945f, 0.017f, 8, gilt);
    b.frustum(0.955f, 0.011f, 0.97f, 0.024f, 8, gilt);
    b.frustum(0.97f, 0.024f, 1.0f, 0, 8, gilt);
}
// The cloth: one sheet of cells along x (the fly) and z (the hoist), from
// x0 at the pole, z from z0 to z1, so the mesh shader can wave it (uFlag).
// Its colour holds where on the cloth each vertex is (u along, v up) and 2
// as a mark, for the shader to paint the owner's colour and device;
// one-sided, lit from either face.
void bannerCells(Builder& b, float z0, float z1) {
    constexpr int kAlong = 12, kUp = 4;
    constexpr float kX0 = 0.012f, kX1 = 0.52f;
    const auto vertex = [&](int i, int j) {
        const float u = static_cast<float>(i) / kAlong, v = static_cast<float>(j) / kUp;
        b.mesh.data.insert(b.mesh.data.end(), {kX0 + (kX1 - kX0) * u, 0, z0 + (z1 - z0) * v, 0, 1, 0, u, v, 2});
    };
    constexpr int kTri[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int j = 0; j < kUp; ++j)
        for (int i = 0; i < kAlong; ++i)
            for (const auto& d : kTri) vertex(i + d[0], j + d[1]);
}
}  // namespace

Mesh banner() {
    Builder b;
    turnedPole(b);
    bannerCells(b, 0.6f, 0.93f);
    return b.mesh;
}

Mesh bannerPole() {
    Builder b;
    turnedPole(b);
    return b.mesh;
}

Mesh bannerCloth() {
    Builder b;
    bannerCells(b, -kBannerClothDrop, 0);
    return b.mesh;
}

// The sites' platforms: a step a soldier walks over, at a battle's scale. The
// battle's stones (engine/sim/src/region.cpp siteStones) follow the temple's
// and the sage's tower's models here: keep them together. A ruin is drawn
// with its 3D model (tools/models, renderer_models.cpp), which its stones are
// derived from; this box ruin only stands in until that model is fetched.
constexpr float kSitePlinth = 0.005f;

Mesh ruin() {
    Builder b;
    const V3 old{0.55f, 0.54f, 0.48f}, moss{0.38f, 0.45f, 0.30f};
    const float p = kSitePlinth;
    // A broken ring of columns around a collapsed hall, a dark stair going down.
    b.box({-0.5f, -0.4f, 0}, {0.5f, 0.4f, p}, old * 0.9f);
    const float heights[8] = {0.55f, 0.2f, 0.42f, 0.08f, 0.5f, 0.32f, 0.12f, 0.46f};
    for (int i = 0; i < 8; ++i) {
        const float a = 2 * kPi * i / 8;
        const V3 c{std::cos(a) * 0.42f, std::sin(a) * 0.34f, 0};
        b.box({c.x - 0.04f, c.y - 0.04f, p}, {c.x + 0.04f, c.y + 0.04f, p + heights[i]}, i % 3 ? old : moss);
    }
    b.box({-0.5f, 0.3f, 0}, {0.1f, 0.38f, 0.3f}, old);
    b.box({-0.5f, -0.38f, 0}, {-0.42f, 0.1f, 0.22f}, moss);
    b.quad({-0.12f, -0.12f, p + 0.001f}, {0.12f, -0.12f, p + 0.001f}, {0.12f, 0.12f, p + 0.001f}, {-0.12f, 0.12f, p + 0.001f}, {0.05f, 0.05f, 0.06f});
    b.blob({0.3f, -0.15f, p}, {0.12f, 0.1f, 0.05f}, old * 0.8f, 0.3f, 9);
    b.blob({-0.2f, 0.15f, p}, {0.1f, 0.12f, 0.05f}, old * 0.75f, 0.3f, 10);
    return b.mesh;
}

Mesh temple() {
    // A hall between two colonnades on a stepped base (three shallow treads up to the floor the battle walks: the
    // floor's height is the battle's, kSitePlinth). A fluted column to each of the battle's stones (square there,
    // round here within the square), each on a base under a capital. The hall is the battle's hall: its east end is
    // an open porch between the side walls' ends, two columns standing in it before the bronze doors, which are set
    // back in the wall behind. Over all an architrave, a frieze of triglyphs and a cornice; a pediment at either end,
    // its field set back under the raking cornice; a tiled roof with gilt finials.
    Builder b;
    const V3 marble{0.92f, 0.9f, 0.84f}, roof{0.7f, 0.42f, 0.28f}, bronze{0.42f, 0.3f, 0.16f}, gilt{1.0f, 0.9f, 0.5f};
    const float p = kSitePlinth;
    b.box({-0.524f, -0.344f, 0}, {0.524f, 0.344f, p / 3}, marble * 0.86f);
    b.box({-0.512f, -0.332f, 0}, {0.512f, 0.332f, p * 2 / 3}, marble * 0.9f);
    b.box({-0.5f, -0.32f, 0}, {0.5f, 0.32f, p}, marble * 0.94f);
    // A column: base, fluted shaft swelling a little below its middle, necking, echinus, abacus.
    const auto column = [&](float x, float y, float r, float top) {
        const size_t from = b.mark();
        const float foot = p + 0.012f, neck = top - 0.038f, belly = foot + (neck - foot) * 0.4f;
        b.frustum(p, r * 1.07f, p + 0.007f, r * 1.07f, 12, marble * 0.9f);
        b.frustum(p + 0.007f, r * 1.07f, foot, r, 12, marble * 0.97f);
        const size_t shaft = b.mark();
        b.fluted(foot, r, belly, r * 0.955f, 10, marble);
        b.fluted(belly, r * 0.955f, neck, r * 0.82f, 10, marble);
        b.turned(shaft);
        b.frustum(neck, r * 0.86f, neck + 0.005f, r * 0.86f, 12, marble * 0.9f);
        b.frustum(neck + 0.005f, r * 0.84f, top - 0.014f, r * 1.12f, 12, marble * 0.86f);
        b.box({-r * 1.14f, -r * 1.14f, top - 0.014f}, {r * 1.14f, r * 1.14f, top}, marble * 0.97f);
        b.shift(from, {x, y, 0});
    };
    for (int i = 0; i < 6; ++i)
        for (int side = -1; side <= 1; side += 2) column(-0.42f + i * 0.168f, side * 0.25f, 0.0295f, 0.5f);
    // The hall: its walls shaded toward the ceiling and the floor; the porch at the east end.
    const float back = -0.3f, front = 0.3f, wall = 0.18f, door = 0.2f, anta = 0.03f, head = 0.5f;
    const V3 lit = marble * 0.93f, dim = marble * 0.72f, low = marble * 0.84f;
    const auto face = [&](V3 a, V3 c, V3 want) {  // a wall from a (at the floor) to c (at the same height), up to the head
        const V3 mid{0, 0, (head - p) * 0.55f}, top{0, 0, head - p};
        if ((c - a).cross(mid).dot(want) < 0) std::swap(a, c);
        b.quad2(a, c, c + mid, a + mid, low, lit);
        b.quad2(a + mid, c + mid, c + top, a + top, lit, dim);
    };
    face({back, -wall, p}, {front, -wall, p}, {0, -1, 0});
    face({back, wall, p}, {front, wall, p}, {0, 1, 0});
    face({back, -wall, p}, {back, wall, p}, {-1, 0, 0});
    for (float side : {-1.0f, 1.0f}) {
        face({front, side * wall, p}, {front, side * (wall - anta), p}, {1, 0, 0});            // the anta's end
        face({door, side * (wall - anta), p}, {front, side * (wall - anta), p}, {0, -side, 0});  // the porch's side
        column(0.268f, side * 0.062f, 0.021f, head);
    }
    // The door wall, the doors let into it between jambs under a lintel.
    b.pierced({door, -(wall - anta), p}, {0, 1, 0}, 2 * (wall - anta), head - p, {{wall - anta - 0.05f, wall - anta + 0.05f, 0, 0.3f, bronze}}, 0.014f, marble * 0.7f);
    b.block({door + 0.004f, 0, p + 0.312f}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0.066f, 0.006f, 0.012f}, marble * 0.95f);
    for (float side : {-1.0f, 1.0f}) b.block({door + 0.003f, side * 0.056f, p + 0.15f}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0.006f, 0.004f, 0.15f}, marble * 0.92f);
    b.facing({door - 0.0135f, -0.001f, p}, {door - 0.0135f, 0.001f, p}, {door - 0.0135f, 0.001f, p + 0.3f}, {door - 0.0135f, -0.001f, p + 0.3f}, {1, 0, 0}, marble * 0.1f);
    b.facing({door, -(wall - anta), p + 0.0005f}, {front, -(wall - anta), p + 0.0005f}, {front, wall - anta, p + 0.0005f}, {door, wall - anta, p + 0.0005f}, {0, 0, 1}, marble * 0.7f);  // the porch's floor, in shade
    // The ceiling over the colonnades and the porch: the architrave's underside, in its own shade.
    b.facing({-0.5f, -0.3f, head}, {0.5f, -0.3f, head}, {0.5f, 0.3f, head}, {-0.5f, 0.3f, head}, {0, 0, -1}, marble * 0.42f);
    // Architrave, frieze (set back, darker, a triglyph over each column and between) and cornice (thrown out).
    b.box({-0.5f, -0.3f, 0.5f}, {0.5f, 0.3f, 0.522f}, marble * 0.97f);
    b.box({-0.49f, -0.29f, 0.522f}, {0.49f, 0.29f, 0.548f}, marble * 0.84f);
    for (int i = 0; i <= 10; ++i)
        for (float side : {-1.0f, 1.0f}) b.block({-0.42f + i * 0.084f, side * 0.293f, 0.535f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.011f, 0.004f, 0.013f}, marble * 0.93f);
    for (int i = 0; i <= 6; ++i)
        for (float end : {-1.0f, 1.0f}) b.block({end * 0.493f, -0.25f + i * 0.0833f, 0.535f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.004f, 0.011f, 0.013f}, marble * 0.93f);
    b.box({-0.528f, -0.328f, 0.548f}, {0.528f, 0.328f, 0.562f}, marble);
    b.facing({-0.528f, -0.328f, 0.548f}, {0.528f, -0.328f, 0.548f}, {0.528f, 0.328f, 0.548f}, {-0.528f, 0.328f, 0.548f}, {0, 0, -1}, marble * 0.5f);
    // The roof: tiles on a slab whose edge is the raking cornice of each pediment; the pediment's field stands back
    // under it, in its shade, and the slab's underside shows over that.
    const float eave = 0.345f, verge = 0.54f, ridge = 0.762f, foot = 0.562f, field = 0.492f;
    const V3 up{0, 0, 0.022f};
    for (float side : {-1.0f, 1.0f}) {
        const V3 e0{-verge, side * eave, foot}, e1{verge, side * eave, foot}, r0{-verge, 0, ridge}, r1{verge, 0, ridge};
        b.facing(e0 + up, e1 + up, r1 + up, r0 + up, {0, side, 1}, roof * (side < 0 ? 1.0f : 0.85f));
        b.facing(e0, e1, e1 + up, e0 + up, {0, side, 0}, marble * 0.95f);  // the eave's edge
        b.facing(e0, e1, r1, r0, {0, -side, -1}, marble * 0.45f);          // the underside
        for (float end : {-1.0f, 1.0f}) {
            const V3 e{end * verge, side * eave, foot}, r{end * verge, 0, ridge};
            b.facing(e, r, r + up, e + up, {end, 0, 0}, marble);
        }
    }
    for (float end : {-1.0f, 1.0f}) {
        const V3 a{end * field, -0.3f, foot}, c{end * field, 0.3f, foot}, top{end * field, 0, foot + 0.3f * (ridge - foot) / eave};
        if (end > 0) b.tri(c, a, top, marble * 0.8f);
        else b.tri(a, c, top, marble * 0.8f);
        b.blob({end * (verge - 0.006f), 0, ridge + 0.04f}, {0.014f, 0.014f, 0.024f}, gilt, 0, 11);
        for (float side : {-1.0f, 1.0f}) b.blob({end * (verge - 0.008f), side * (eave - 0.008f), foot + 0.034f}, {0.01f, 0.01f, 0.016f}, gilt, 0, 7);
    }
    return b.mesh;
}

Mesh sageTower() {
    // A round tower of twelve faces (no wider than the battle's stone for it: 0.3 to its corners at the foot, the
    // circle engine/sim/src/region.cpp siteStones gives it): a
    // battered foot, two string courses, loops up its height and a lit oriel, a corbelled head under a steep slated
    // roof with a gilt ball; a plank door at its foot.
    Builder b;
    const V3 stone{0.6f, 0.58f, 0.62f}, roof{0.42f, 0.22f, 0.6f}, dark{0.1f, 0.09f, 0.1f}, oak{0.3f, 0.2f, 0.12f};
    const int n = 12;
    const float twist = kPi / n;
    const auto wallAt = [](float z) { return 0.275f - (z - 0.05f) * 0.0821f; };  // the wall's radius at a height
    b.frustum(0, 0.3f, 0.05f, 0.275f, n, stone * 0.9f, twist);
    b.frustum(0.05f, 0.275f, 0.72f, 0.22f, n, stone, twist);
    for (float z : {0.28f, 0.5f}) {
        const float r = wallAt(z) + 0.008f;
        b.frustum(z, r, z + 0.012f, r, n, stone * 1.08f, twist);
        b.frustum(z + 0.012f, r, z + 0.018f, r - 0.008f, n, stone * 1.1f, twist);
    }
    b.frustum(0.72f, 0.22f, 0.76f, 0.275f, n, stone * 0.8f, twist);  // the corbelling
    b.frustum(0.76f, 0.275f, 0.8f, 0.275f, n, stone * 0.92f, twist);
    b.frustum(0.8f, 0.31f, 0.86f, 0.25f, n, roof * 0.9f, twist);     // the roof's flared eave, then its spire
    b.frustum(0.86f, 0.25f, 1.15f, 0, n, roof, twist);
    b.blob({0, 0, 1.17f}, {0.04f, 0.04f, 0.04f}, {1.0f, 0.9f, 0.5f}, 0, 11);
    // On the face at angle a, a panel w to either side from z0 to z1, lying on the tapering wall.
    const auto panel = [&](float a, float w, float z0, float z1, V3 colour, float proud) {
        const float flat = std::cos(kPi / n);
        const V3 out{std::cos(a), std::sin(a), 0}, along{-std::sin(a), std::cos(a), 0};
        const V3 lo = out * (wallAt(z0) * flat + proud) + V3{0, 0, z0}, hi = out * (wallAt(z1) * flat + proud) + V3{0, 0, z1};
        b.quad(lo - along * w, lo + along * w, hi + along * w, hi - along * w, colour);
    };
    const float face = 2 * kPi / n;
    panel(face * 6, 0.05f, 0.05f, 0.17f, stone * 1.12f, 0.002f);  // the door's surround, and the door
    panel(face * 6, 0.036f, 0.05f, 0.155f, oak, 0.004f);
    for (int i = 0; i < 5; ++i) {
        const float a = face * static_cast<float>(1 + i * 2 + (i > 2 ? 1 : 0)), z = 0.2f + 0.1f * static_cast<float>((i * 3) % 5);
        panel(a, 0.022f, z - 0.012f, z + 0.075f, stone * 1.12f, 0.002f);
        panel(a, 0.008f, z, z + 0.06f, dark, 0.004f);
    }
    b.box({0.2f, -0.05f, 0.4f}, {0.285f, 0.05f, 0.52f}, {0.95f, 0.8f, 0.4f});  // the oriel, lit, between its sill and its head
    b.box({0.195f, -0.058f, 0.52f}, {0.292f, 0.058f, 0.535f}, stone * 0.85f);
    b.box({0.2f, -0.055f, 0.385f}, {0.29f, 0.055f, 0.4f}, stone * 0.85f);
    return b.mesh;
}

// What stands about a house or on a green (each in metres, its own origin on the ground): drawn, not solid.
namespace {
const V3 kPlank{0.4f, 0.28f, 0.15f}, kEndGrain{0.52f, 0.42f, 0.27f};
// A log or a pole from a to c with its cut ends.
void pole(Builder& b, V3 a, V3 c, float r, int n, V3 bark) {
    b.limb(a, c, r, r, n, bark);
    const V3 axis = (c - a).normalized(), helper = std::fabs(axis.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0};
    const V3 u = axis.cross(helper).normalized(), v = axis.cross(u);
    for (int i = 0; i < n; ++i) {
        const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
        const V3 d0 = (u * std::cos(a0) + v * std::sin(a0)) * r, d1 = (u * std::cos(a1) + v * std::sin(a1)) * r;
        b.tri(a, a + d1, a + d0, kEndGrain);
        b.tri(c, c + d0, c + d1, kEndGrain);
    }
}
}  // namespace

Mesh well() {
    Builder b;
    const V3 stone = kStone * 0.95f;
    b.frustum(0, 1.0f, 0.85f, 0.92f, 10, stone);
    for (int i = 0; i < 10; ++i) {  // the kerb's top, and the dark of the shaft within
        const float a0 = 2 * kPi * i / 10, a1 = 2 * kPi * (i + 1) / 10;
        const V3 o0{std::cos(a0), std::sin(a0), 0}, o1{std::cos(a1), std::sin(a1), 0}, z{0, 0, 0.85f};
        b.quad(o0 * 0.92f + z, o1 * 0.92f + z, o1 * 0.62f + z, o0 * 0.62f + z, stone * 1.08f);
        b.quad(o1 * 0.62f + z, o0 * 0.62f + z, o0 * 0.62f + V3{0, 0, 0.2f}, o1 * 0.62f + V3{0, 0, 0.2f}, stone * 0.3f);
    }
    b.disc({0, 0, 0.2f}, 0.62f, 10, {0.05f, 0.08f, 0.1f});
    for (float side : {-1.0f, 1.0f}) b.block({side * 0.8f, 0, 1.55f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.07f, 0.07f, 0.75f}, kPlank);
    pole(b, {-0.9f, 0, 1.75f}, {0.9f, 0, 1.75f}, 0.07f, 6, kPlank * 0.85f);
    b.limb({0, 0, 1.7f}, {0, 0, 1.15f}, 0.012f, 0.012f, 4, {0.3f, 0.27f, 0.2f});
    b.frustum(0.95f, 0.13f, 1.18f, 0.16f, 8, kPlank * 0.9f);  // the bucket
    b.facing({-1.05f, -0.6f, 2.25f}, {1.05f, -0.6f, 2.25f}, {1.05f, 0, 2.65f}, {-1.05f, 0, 2.65f}, {0, -1, 1}, kPlank * 0.8f);
    b.facing({-1.05f, 0.6f, 2.25f}, {1.05f, 0.6f, 2.25f}, {1.05f, 0, 2.65f}, {-1.05f, 0, 2.65f}, {0, 1, 1}, kPlank * 0.7f);
    return b.mesh;
}

Mesh spade() {
    Builder b;
    const V3 wood{0.36f, 0.25f, 0.15f}, iron{0.30f, 0.30f, 0.32f}, worn{0.52f, 0.52f, 0.54f};
    // The blade, dished across and brought to a blunt point: strips from its edge back, its top and its under side.
    constexpr float kAt[] = {0.0f, 0.05f, 0.13f, 0.30f, 0.325f}, kHalf[] = {0.018f, 0.075f, 0.108f, 0.112f, 0.100f};
    for (int k = 0; k < 4; ++k)
        for (int j = -2; j < 2; ++j) {
            const auto on = [&](int i, int c, float under) {
                const float y = 0.5f * static_cast<float>(c);
                return V3{kAt[i], y * kHalf[i], 0.026f * y * y - under};
            };
            const V3 c = k == 0 ? worn : iron * (1.0f + 0.06f * static_cast<float>(j & 1));
            b.quad(on(k, j, 0), on(k + 1, j, 0), on(k + 1, j + 1, 0), on(k, j + 1, 0), c);
            b.quad(on(k, j + 1, 0.007f), on(k + 1, j + 1, 0.007f), on(k + 1, j, 0.007f), on(k, j, 0.007f), c * 0.8f);
        }
    // Its socket, the shaft, and the crosspiece his hand closes over.
    b.limb({0.20f, 0, 0.004f}, {0.46f, 0, 0.010f}, 0.014f, 0.024f, 7, iron * 0.9f);
    b.limb({0.44f, 0, 0.010f}, {kSpadeLong, 0, 0}, 0.018f, 0.017f, 7, wood);
    b.limb({kSpadeLong, -0.065f, 0}, {kSpadeLong, 0.065f, 0}, 0.019f, 0.019f, 7, wood * 0.9f);
    return b.mesh;
}

Mesh woodpile() {
    // Split logs stacked along y against a wall at x = 0, three high, between two stakes.
    Builder b;
    const V3 bark{0.33f, 0.25f, 0.17f};
    for (int row = 0; row < 3; ++row)
        for (int i = 0; i < 4 - row; ++i) {
            const float x = 0.16f + 0.3f * static_cast<float>(i) + 0.15f * static_cast<float>(row), z = 0.14f + 0.26f * static_cast<float>(row);
            pole(b, {x, -0.55f, z}, {x, 0.55f + 0.06f * static_cast<float>((i + row) % 3), z}, 0.14f, 5, bark * (0.85f + 0.1f * static_cast<float>((i * 3 + row) % 4)));
        }
    return b.mesh;
}

Mesh cart() {
    // A two-wheeled cart along x, tipped onto its shafts.
    Builder b;
    b.block({0, 0, 0.8f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.1f, 0.55f, 0.05f}, kPlank);
    for (float side : {-1.0f, 1.0f}) {
        b.block({0, side * 0.55f, 1.05f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.1f, 0.03f, 0.22f}, kPlank * 0.9f);
        pole(b, {0, side * 0.62f, 0.55f}, {0, side * 0.72f, 0.55f}, 0.55f, 10, kPlank * 0.7f);
        pole(b, {0.9f, side * 0.4f, 0.8f}, {2.5f, side * 0.4f, 0.06f}, 0.04f, 5, kPlank * 0.85f);
    }
    b.block({-1.1f, 0, 1.05f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.03f, 0.55f, 0.22f}, kPlank * 0.85f);
    return b.mesh;
}

Mesh stall() {
    // A market stall along x: a board on trestles under a canvas awning on four poles; baskets on the board.
    Builder b;
    const V3 canvas{0.86f, 0.8f, 0.66f};
    for (float x : {-1.2f, 1.2f})
        for (float y : {-0.6f, 0.6f}) b.block({x, y, y < 0 ? 1.0f : 1.2f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.04f, 0.04f, y < 0 ? 1.0f : 1.2f}, kPlank * 0.85f);
    b.block({0, 0, 0.85f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.15f, 0.5f, 0.035f}, kPlank);
    for (int i = 0; i < 6; ++i) {  // the awning, in stripes
        const float x0 = -1.35f + 0.45f * static_cast<float>(i), x1 = x0 + 0.45f;
        b.facing({x0, -0.8f, 1.95f}, {x1, -0.8f, 1.95f}, {x1, 0.7f, 2.45f}, {x0, 0.7f, 2.45f}, {0, -0.3f, 1}, i % 2 ? canvas : canvas * 0.8f);
    }
    for (int i = 0; i < 3; ++i) {
        const size_t from = b.mark();
        b.frustum(0.885f, 0.16f, 1.05f, 0.2f, 7, V3{0.62f, 0.5f, 0.3f} * (0.85f + 0.1f * static_cast<float>(i)));
        b.disc({0, 0, 1.03f}, 0.19f, 7, i == 1 ? V3{0.75f, 0.2f, 0.12f} : V3{0.45f, 0.5f, 0.16f});
        b.shift(from, {-0.7f + 0.7f * static_cast<float>(i), 0.1f, 0});
    }
    return b.mesh;
}

Mesh fence() {
    // A run of post and rail along x from -1 to 1 (scaled by its half length), a metre high.
    Builder b;
    for (float x : {-1.0f, 0.0f, 1.0f}) b.block({x, 0, 0.5f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.03f, 0.05f, 0.5f}, kPlank * 0.8f);
    for (float z : {0.4f, 0.8f}) b.block({0, 0.03f, z}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.0f, 0.02f, 0.045f}, kPlank * 0.95f);
    return b.mesh;
}

namespace {
// A round thing on the wall at (x, z): its face out along y.
void roundel(Builder& b, float x, float z, float r, float out, V3 colour, int n = 14) {
    const V3 c{x, out, z};
    for (int i = 0; i < n; ++i) {
        const float a0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(n), a1 = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(n);
        const V3 p0{x + r * std::cos(a0), out, z + r * std::sin(a0)}, p1{x + r * std::cos(a1), out, z + r * std::sin(a1)};
        b.facing(c, p0, p1, c, {0, 1, 0}, colour);
        b.facing(p0, p1, {p1.x, 0, p1.z}, {p0.x, 0, p0.z}, {p0.x + p1.x - 2 * x, 0, p0.z + p1.z - 2 * z}, colour * 0.6f);
    }
}
void slab(Builder& b, V3 c, V3 h, V3 colour) { b.block(c, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, h, colour); }
const V3 kStraw{0.74f, 0.62f, 0.34f};
}  // namespace

Mesh wallTargets() {
    Builder b;
    for (int k = -1; k <= 1; ++k) {
        const float x = 1.15f * static_cast<float>(k), z = k ? 1.35f : 1.6f;
        pole(b, {x - 0.45f, 0.06f, 0}, {x - 0.2f, 0.06f, z + 0.6f}, 0.035f, 5, kPlank * 0.8f);
        pole(b, {x + 0.45f, 0.06f, 0}, {x + 0.2f, 0.06f, z + 0.6f}, 0.035f, 5, kPlank * 0.8f);
        roundel(b, x, z, 0.5f, 0.16f, kStraw);
        roundel(b, x, z, 0.4f, 0.17f, {0.8f, 0.76f, 0.66f});
        roundel(b, x, z, 0.27f, 0.18f, {0.62f, 0.13f, 0.1f});
        roundel(b, x, z, 0.12f, 0.19f, {0.86f, 0.68f, 0.2f});
        for (int a = 0; a < 2 - (k & 1); ++a) {  // arrows left in it
            const float ax = x + 0.12f * static_cast<float>(a * 2 - 1) + 0.05f * static_cast<float>(k), az = z + 0.1f - 0.17f * static_cast<float>(a);
            pole(b, {ax, 0.18f, az}, {ax + 0.05f, 0.62f, az + 0.1f}, 0.012f, 4, kPlank * 1.1f);
            slab(b, {ax + 0.045f, 0.57f, az + 0.09f}, {0.035f, 0.05f, 0.004f}, {0.85f, 0.83f, 0.78f});
        }
    }
    return b.mesh;
}

Mesh wallTack() {
    Builder b;
    for (float x : {-1.0f, 0.55f}) {  // two stalls: a dark doorway, its lower leaf shut, the upper folded back on the wall
        slab(b, {x, 0.02f, 1.15f}, {0.55f, 0.02f, 1.15f}, {0.06f, 0.05f, 0.045f});
        slab(b, {x, 0.08f, 0.6f}, {0.52f, 0.04f, 0.6f}, kPlank);
        for (float z : {0.2f, 1.0f}) slab(b, {x, 0.13f, z}, {0.5f, 0.015f, 0.05f}, kPlank * 0.7f);
        slab(b, {x + 0.84f, 0.05f, 1.72f}, {0.26f, 0.04f, 0.5f}, kPlank * 0.92f);
        slab(b, {x, 0.07f, 2.36f}, {0.64f, 0.07f, 0.07f}, kPlank * 0.65f);
        for (float e : {-0.59f, 0.59f}) slab(b, {x + e, 0.07f, 1.15f}, {0.05f, 0.07f, 1.15f}, kPlank * 0.65f);
    }
    // The hay rack.
    slab(b, {2.0f, 0.18f, 1.3f}, {0.38f, 0.16f, 0.2f}, kStraw);
    for (float z : {1.02f, 1.56f}) slab(b, {2.0f, 0.34f, z}, {0.44f, 0.03f, 0.035f}, kPlank * 0.7f);
    for (float e : {-0.4f, 0.4f}) b.block({2.0f + e, 0.17f, 0.88f}, {1, 0, 0}, V3{0, 0.8f, 0.6f}, V3{0, -0.6f, 0.8f}, {0.03f, 0.21f, 0.03f}, kPlank * 0.6f);
    for (int i = 0; i < 5; ++i) pole(b, {1.62f + 0.19f * static_cast<float>(i), 0.12f, 1.0f}, {1.62f + 0.19f * static_cast<float>(i), 0.44f, 1.6f}, 0.02f, 4, kPlank * 0.7f);
    return b.mesh;
}

Mesh wallForge() {
    Builder b;
    // The lean-to: a roof of boards on brackets off the wall, over the heads of whoever is under it.
    for (float x : {-1.6f, 0.0f, 1.6f}) pole(b, {x, 0.03f, 1.95f}, {x, 1.25f, 2.48f}, 0.05f, 5, kPlank * 0.6f);
    for (int i = 0; i < 8; ++i) {
        const float x0 = -1.8f + 0.45f * static_cast<float>(i);
        b.block({x0 + 0.22f, 0.75f, 2.72f}, {1, 0, 0}, V3{0, 0.94f, -0.34f}, V3{0, 0.34f, 0.94f}, {0.215f, 0.85f, 0.03f}, kPlank * (0.62f + 0.07f * static_cast<float>(i * 5 % 4)));
    }
    // The glow of the hearth in the wall, and the tools on their rail.
    slab(b, {1.15f, 0.03f, 0.95f}, {0.42f, 0.03f, 0.36f}, {0.05f, 0.04f, 0.04f});
    slab(b, {1.15f, 0.065f, 0.75f}, {0.34f, 0.01f, 0.13f}, {1.6f, 0.55f, 0.12f});
    for (float e : {-0.5f, 0.5f}) slab(b, {1.15f + e, 0.08f, 0.9f}, {0.08f, 0.08f, 0.9f}, kStone * 0.8f);
    slab(b, {1.15f, 0.08f, 1.4f}, {0.58f, 0.08f, 0.1f}, kStone * 0.85f);
    slab(b, {-0.6f, 0.05f, 1.75f}, {1.0f, 0.04f, 0.035f}, kPlank * 0.7f);
    for (int i = 0; i < 7; ++i) {
        const float x = -1.45f + 0.28f * static_cast<float>(i), len = 0.45f + 0.13f * static_cast<float>(i * 3 % 4);
        pole(b, {x, 0.1f, 1.74f}, {x, 0.1f, 1.74f - len}, 0.018f, 4, i % 2 ? kIron : kPlank * 0.9f);
        slab(b, {x, 0.1f, 1.74f - len}, {i % 3 ? 0.07f : 0.11f, 0.04f, 0.05f}, kIron);
    }
    return b.mesh;
}

Mesh wallWheels() {
    Builder b;
    for (int k = 0; k < 2; ++k) {
        const float x = -1.1f + 1.25f * static_cast<float>(k), r = k ? 0.52f : 0.66f;
        constexpr int n = 14;
        for (int i = 0; i < n; ++i) {
            const float a0 = 6.2831853f * static_cast<float>(i) / n, a1 = 6.2831853f * static_cast<float>(i + 1) / n;
            const auto at = [&](float a, float q) { return V3{x + q * std::cos(a), 0.34f - 0.22f * (r + q * std::sin(a)) / (2 * r), r + q * std::sin(a)}; };
            pole(b, at(a0, r - 0.05f), at(a1, r - 0.05f), 0.055f, 5, kPlank * 0.75f);
            if (i % 2 == 0) pole(b, at(a0, 0.05f), at(a0, r - 0.08f), 0.03f, 4, kPlank * 0.95f);
        }
        b.limb({x, 0.16f, r}, {x, 0.34f, r}, 0.1f, 0.08f, 7, kPlank * 0.6f);
    }
    for (int i = 0; i < 6; ++i) {  // planks and a beam, on end
        const float x = 1.0f + 0.2f * static_cast<float>(i), tall = 2.0f + 0.25f * static_cast<float>(i * 5 % 4);
        b.block({x, 0.2f, tall / 2}, {1, 0, 0}, V3{0, 0.99f, 0.1f}, V3{0, -0.1f, 0.99f}, {0.085f, 0.025f, tall / 2}, kPlank * (0.8f + 0.1f * static_cast<float>(i % 4)));
    }
    return b.mesh;
}

Mesh wallArms() {
    Builder b;
    slab(b, {0, 0.05f, 2.15f}, {1.7f, 0.04f, 0.05f}, kPlank * 0.6f);
    slab(b, {0, 0.05f, 0.95f}, {1.7f, 0.04f, 0.05f}, kPlank * 0.6f);
    for (int k = -1; k <= 1; ++k) {
        const float x = 1.1f * static_cast<float>(k);
        for (float s : {-1.0f, 1.0f}) {
            pole(b, {x - 0.42f * s, 0.12f, 0.35f}, {x + 0.42f * s, 0.12f, 2.55f}, 0.022f, 5, kPlank);
            b.limb({x + 0.42f * s, 0.12f, 2.53f}, {x + 0.5f * s, 0.12f, 2.82f}, 0.05f, 0.0f, 4, {0.6f, 0.61f, 0.63f});
        }
        roundel(b, x, 1.5f, 0.42f, 0.2f, {0.42f, 0.4f, 0.38f});
        roundel(b, x, 1.5f, 0.36f, 0.215f, k ? V3{0.5f, 0.14f, 0.1f} : V3{0.75f, 0.7f, 0.58f});
        roundel(b, x, 1.5f, 0.1f, 0.29f, {0.55f, 0.55f, 0.56f}, 9);
    }
    return b.mesh;
}

Mesh wallAwning() {
    Builder b;
    for (float x : {-0.96f, 0.0f, 0.96f}) pole(b, {x, 0, 2.0f}, {x, 1.66f, 2.47f}, 0.035f, 5, kPlank * 0.7f);
    for (int i = 0; i < 12; ++i) {
        const float x0 = -1 + static_cast<float>(i) / 6, x1 = x0 + 1.0f / 6;
        const V3 c = i % 2 ? V3{0.84f, 0.78f, 0.64f} : V3{0.62f, 0.2f, 0.13f};
        b.facing({x0, 0, 3.3f}, {x1, 0, 3.3f}, {x1, 1.7f, 2.5f}, {x0, 1.7f, 2.5f}, {0, 0.4f, 1}, c);
        b.facing({x0, 0, 3.28f}, {x1, 0, 3.28f}, {x1, 1.69f, 2.48f}, {x0, 1.69f, 2.48f}, {0, -0.4f, -1}, c * 0.6f);
        b.facing({x0, 1.7f, 2.5f}, {x1, 1.7f, 2.5f}, {x1, 1.7f, 2.24f}, {x0, 1.7f, 2.24f}, {0, 1, 0}, c * 0.92f);  // the valance
        b.facing({x0, 1.69f, 2.5f}, {x1, 1.69f, 2.5f}, {x1, 1.69f, 2.24f}, {x0, 1.69f, 2.24f}, {0, -1, 0}, c * 0.6f);
    }
    return b.mesh;
}

Mesh wallBanner() {
    // The cloth, a little way off the wall, with a pale border and a swallow tail; its pole across the top.
    Builder b;
    const V3 cloth{0.8f, 0.8f, 0.8f}, hem{0.45f, 0.45f, 0.45f};  // (the tint is the lord's colour)
    constexpr float w = 0.9f;
    for (int i = 0; i < 8; ++i) {
        const float z0 = -0.86f * static_cast<float>(i) / 8, z1 = -0.86f * static_cast<float>(i + 1) / 8;
        const float y0 = 0.16f + 0.07f * std::sin(static_cast<float>(i) * 1.1f), y1 = 0.16f + 0.07f * std::sin(static_cast<float>(i + 1) * 1.1f);
        b.facing({-w, y0, z0}, {w, y0, z0}, {w, y1, z1}, {-w, y1, z1}, {0, 1, 0}, cloth * (0.92f + 0.08f * static_cast<float>(i % 2)));
        for (float s : {-1.0f, 1.0f}) b.facing({s * w, y0 + 0.01f, z0}, {s * (w - 0.12f), y0 + 0.01f, z0}, {s * (w - 0.12f), y1 + 0.01f, z1}, {s * w, y1 + 0.01f, z1}, {0, 1, 0}, hem);
    }
    const float y = 0.16f + 0.07f * std::sin(8.8f);
    for (float s : {-1.0f, 1.0f}) b.facing({0, y, -0.86f}, {s * w, y, -0.86f}, {s * w, y, -1.0f}, {0, y, -0.9f}, {0, 1, 0}, cloth * 0.9f);
    pole(b, {-w - 0.15f, 0.14f, 0}, {w + 0.15f, 0.14f, 0}, 0.05f, 6, {0.4f, 0.35f, 0.3f});
    return b.mesh;
}

Mesh wallHoarding() {
    // Out over the wall's head on struts: a floor, a boarded front with slits, a pent roof.
    Builder b;
    const V3 oak = kPlank * 0.72f;
    for (float x : {-0.9f, -0.45f, 0.0f, 0.45f, 0.9f}) b.block({x, 0.72f, -0.62f}, {1, 0, 0}, V3{0, 0.76f, 0.65f}, V3{0, -0.65f, 0.76f}, {0.012f, 0.95f, 0.07f}, oak * 0.65f);
    slab(b, {0, 0.78f, 0}, {1, 0.78f, 0.06f}, oak * 0.8f);
    for (int i = 0; i < 20; ++i) {
        const float x = -0.95f + 0.1f * static_cast<float>(i), shade = 0.85f + 0.1f * static_cast<float>(i * 7 % 4);
        if (i % 5 == 2) {
            slab(b, {x, 1.5f, 0.42f}, {0.049f, 0.05f, 0.42f}, oak * shade);
            slab(b, {x, 1.5f, 1.72f}, {0.049f, 0.05f, 0.24f}, oak * shade);
            slab(b, {x, 1.45f, 1.15f}, {0.049f, 0.02f, 0.34f}, {0.05f, 0.045f, 0.04f});
        } else slab(b, {x, 1.5f, 0.98f}, {0.049f, 0.05f, 0.98f}, oak * shade);
    }
    for (float x : {-1.0f, 1.0f}) slab(b, {x, 0.75f, 0.98f}, {0.008f, 0.75f, 0.98f}, oak * 0.9f);
    b.facing({-1.03f, 0, 2.75f}, {1.03f, 0, 2.75f}, {1.03f, 1.8f, 1.9f}, {-1.03f, 1.8f, 1.9f}, {0, 0.4f, 1}, {0.34f, 0.3f, 0.27f});
    b.facing({-1.03f, 0, 2.68f}, {1.03f, 0, 2.68f}, {1.03f, 1.8f, 1.83f}, {-1.03f, 1.8f, 1.83f}, {0, -0.4f, -1}, oak * 0.5f);
    b.facing({-1.03f, 1.8f, 1.9f}, {1.03f, 1.8f, 1.9f}, {1.03f, 1.8f, 1.83f}, {-1.03f, 1.8f, 1.83f}, {0, 1, 0}, oak);
    return b.mesh;
}

Mesh barrel() {
    Builder b;
    b.frustum(0, 0.3f, 0.45f, 0.38f, 9, kPlank * 0.95f);
    b.frustum(0.45f, 0.38f, 0.9f, 0.3f, 9, kPlank);
    b.disc({0, 0, 0.86f}, 0.29f, 9, kPlank * 0.7f);
    for (float z : {0.14f, 0.76f}) b.frustum(z, 0.345f, z + 0.05f, 0.345f, 9, kIron);
    return b.mesh;
}

Mesh ship() {
    Builder b;
    const V3 wood{0.45f, 0.3f, 0.17f}, dark{0.3f, 0.2f, 0.12f}, deck{0.62f, 0.5f, 0.34f};
    // The hull: a section at each station, from a pointed stern to a pointed
    // bow, the sides flaring out from a narrow keel.
    struct Station { float x, half, keel, rail; };
    const Station st[] = {{-1.0f, 0.02f, -0.02f, 0.34f}, {-0.75f, 0.2f, -0.12f, 0.28f}, {-0.3f, 0.27f, -0.16f, 0.24f},
                          {0.3f, 0.27f, -0.16f, 0.24f},   {0.75f, 0.18f, -0.12f, 0.3f},  {1.05f, 0.02f, -0.02f, 0.42f}};
    constexpr int kStations = static_cast<int>(sizeof st / sizeof st[0]);
    for (int i = 0; i + 1 < kStations; ++i) {
        const Station& a = st[i];
        const Station& c = st[i + 1];
        for (int side = -1; side <= 1; side += 2) {
            const float s = static_cast<float>(side);
            const V3 ak{a.x, 0, a.keel}, ck{c.x, 0, c.keel};
            const V3 aw{a.x, s * a.half, 0.05f}, cw{c.x, s * c.half, 0.05f};  // the widest, just above the water
            const V3 ar{a.x, s * a.half * 0.85f, a.rail}, cr{c.x, s * c.half * 0.85f, c.rail};
            if (side > 0) {
                b.quad(ak, ck, cw, aw, dark);
                b.quad(aw, cw, cr, ar, wood);
            } else {
                b.quad(ak, aw, cw, ck, dark);
                b.quad(aw, ar, cr, cw, wood);
            }
        }
        // The deck, a little below the rail.
        const float az = std::min(a.rail, c.rail) - 0.05f;
        b.quad({a.x, -a.half * 0.8f, az}, {c.x, -c.half * 0.8f, az}, {c.x, c.half * 0.8f, az}, {a.x, a.half * 0.8f, az}, deck);
    }
    // Mast and yard.
    b.frustum(0.15f, 0.035f, 1.5f, 0.02f, 5, dark);
    b.limb({0.12f, -0.45f, 1.3f}, {0.12f, 0.45f, 1.3f}, 0.02f, 0.02f, 4, dark);
    // A raised stern deck, and the steering oar.
    b.box({-0.85f, -0.15f, 0.18f}, {-0.55f, 0.15f, 0.3f}, wood);
    b.limb({-0.9f, 0.2f, 0.3f}, {-1.05f, 0.24f, -0.12f}, 0.025f, 0.02f, 4, dark);
    return b.mesh;
}

Mesh sail() {
    Builder b;
    // A square sail hanging from the yard, bellied forward, two-sided.
    const V3 cloth{1, 1, 1};
    const V3 tl{0.12f, -0.43f, 1.29f}, tr{0.12f, 0.43f, 1.29f}, ml{0.2f, -0.42f, 0.85f}, mr{0.2f, 0.42f, 0.85f}, bl{0.14f, -0.4f, 0.42f},
        br{0.14f, 0.4f, 0.42f};
    b.quad(tl, ml, mr, tr, cloth);
    b.quad(ml, bl, br, mr, cloth * 0.92f);
    b.quad(tl, tr, mr, ml, cloth * 0.85f);
    b.quad(ml, mr, br, bl, cloth * 0.8f);
    return b.mesh;
}

Mesh pier() {
    Builder b;
    const V3 plank{0.55f, 0.43f, 0.3f}, pile{0.3f, 0.22f, 0.15f};
    b.box({0, -1, -0.25f}, {1, 1, 0}, plank);
    for (int i = 0; i <= 4; ++i) {
        const float x = 0.04f + 0.23f * static_cast<float>(i);
        for (int side = -1; side <= 1; side += 2) {
            const float y = 0.8f * static_cast<float>(side);
            b.box({x - 0.012f, y - 0.12f, -1}, {x + 0.012f, y + 0.12f, 0.15f}, pile);
        }
    }
    return b.mesh;
}

Mesh pierBay() {
    Builder b;
    const V3 plank{0.50f, 0.39f, 0.27f}, beam{0.38f, 0.28f, 0.18f}, pile{0.33f, 0.28f, 0.22f}, rope{0.62f, 0.52f, 0.36f};
    // Nine boards across it, no two cut alike, one of them lifted; two beams under them; a pile either side, roped at its head.
    for (int i = 0; i < 9; ++i) {
        const float w = kPierBay / 9, x = (static_cast<float>(i) + 0.5f) * w, off = 0.05f * static_cast<float>((i * 7) % 5 - 2), sag = 0.012f * static_cast<float>((i * 5) % 4);
        b.block({x, off, -0.04f - sag}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {w * 0.46f, 1.7f, 0.04f}, plank * (0.84f + 0.06f * static_cast<float>((i * 3) % 5)));
    }
    for (float y : {-1.2f, 1.2f}) b.block({kPierBay / 2, y, -0.2f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {kPierBay / 2, 0.1f, 0.12f}, beam);
    b.block({0.35f, 0, -0.4f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.09f, 1.85f, 0.1f}, beam * 0.9f);
    for (float y : {-1.72f, 1.72f}) {
        b.limb({0.35f, y * 1.03f, -7.0f}, {0.35f, y, 0.72f}, 0.17f, 0.14f, 8, pile);
        b.disc({0.35f, y, 0.72f}, 0.14f, 8, V3{0.52f, 0.41f, 0.29f});
        for (float z : {0.38f, 0.45f, 0.52f}) b.limb({0.35f, y, z - 0.035f}, {0.35f, y, z + 0.035f}, 0.18f, 0.18f, 8, rope);
    }
    return b.mesh;
}

namespace {
// The longship's lines: how wide she is at x (-8 stern to 8 bow), how high her rail runs and how deep her keel.
struct Lines {
    static float t(float x) { return std::min(1.0f, std::fabs(x) / 8.0f); }
    static float wide(float x) { return 2.05f * std::pow(1.0f - std::pow(t(x), 2.4f), 0.8f) + 0.05f; }
    static float rail(float x) { return 1.15f + 1.75f * std::pow(t(x), 3.0f); }
    static float keel(float x) { return -0.75f + 1.75f * std::pow(t(x), 5.0f); }
    // A point of her side, u from the keel (0) to the rail (1).
    static V3 side(float x, float u, float hand, float in = 0) {
        const float a = u * 1.5707963f, w = std::max(0.0f, wide(x) - in);
        return {x, hand * w * std::pow(std::sin(a), 0.75f), keel(x) + in + (rail(x) - keel(x) - in) * (0.25f * u + 0.75f * (1 - std::cos(a)))};
    }
};
}  // namespace

Mesh gangplank() {
    Builder b;
    const V3 plank{0.46f, 0.35f, 0.23f};
    for (float x : {-0.24f, 0.24f}) b.block({x, 1.1f, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.22f, 1.1f, 0.025f}, plank * (x < 0 ? 1.0f : 0.9f));
    for (int i = 0; i < 6; ++i) b.block({0, 0.25f + 0.34f * static_cast<float>(i), 0.035f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.42f, 0.025f, 0.015f}, plank * 0.7f);
    return b.mesh;
}

Mesh longship() {
    Builder b;
    const V3 wood{0.40f, 0.27f, 0.16f}, tar{0.21f, 0.125f, 0.075f}, pale{0.50f, 0.37f, 0.24f}, spar{0.42f, 0.30f, 0.19f}, rope{0.50f, 0.41f, 0.28f};
    // Seven strakes a side, each lapped over the one below, tarred under the water; and the same from within.
    constexpr int kStations = 24, kStrakes = 7;
    size_t from = b.mesh.data.size();  // (her length's grain runs along her: Builder::turned)
    for (int i = 0; i < kStations; ++i) {
        const float x0 = -8.0f + 16.0f * static_cast<float>(i) / kStations, x1 = -8.0f + 16.0f * static_cast<float>(i + 1) / kStations;
        for (float hand : {-1.0f, 1.0f})
            for (int k = 0; k < kStrakes; ++k) {
                const float u0 = static_cast<float>(k) / kStrakes, u1 = static_cast<float>(k + 1) / kStrakes;
                const V3 lap{0, hand * 0.045f, 0};
                const V3 a = Lines::side(x0, u0, hand) + lap, c = Lines::side(x1, u0, hand) + lap, d = Lines::side(x1, u1, hand), e = Lines::side(x0, u1, hand);
                const V3 tone = (k < 4 ? tar : wood) * (0.88f + 0.05f * static_cast<float>((k * 5 + i / 5 * 3) % 5));
                b.facing(a, c, d, e, {0, hand, -0.3f}, tone);
                b.facing(a - lap, a, c, c - lap, {0, 0, -1}, tone * 0.5f);  // (the lap's own shadow)
                b.facing(Lines::side(x0, u0, hand, 0.08f), Lines::side(x1, u0, hand, 0.08f), Lines::side(x1, u1, hand, 0.08f), Lines::side(x0, u1, hand, 0.08f), {0, -hand, 0.3f}, pale * 0.62f);
            }
        // The rail along the top, and the boards one walks on.
        for (float hand : {-1.0f, 1.0f}) b.limb(Lines::side(x0, 1, hand, 0.03f), Lines::side(x1, 1, hand, 0.03f), 0.085f, 0.085f, 6, spar);
        if (std::fabs(x0 + x1) < 13.0f) {
            const float z = 0.28f, w0 = Lines::wide(x0) * 0.88f, w1 = Lines::wide(x1) * 0.88f;
            b.facing({x0, -w0, z}, {x1, -w1, z}, {x1, w1, z}, {x0, w0, z}, {0, 0, 1}, pale * (0.86f + 0.07f * static_cast<float>(i % 3)));
        }
    }
    b.turned(from);
    // Benches; the stem and the stern post, curling up and over; the steering oar; oars laid along her.
    for (int i = -4; i <= 4; ++i)
        if (i != 0) {
            const float x = 1.15f * static_cast<float>(i);
            b.block({x, 0, 0.66f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.14f, Lines::wide(x) * 0.93f, 0.04f}, pale);
        }
    for (float end : {-1.0f, 1.0f}) {
        V3 last{end * 7.6f, 0, 0.35f};
        for (int i = 1; i <= 14; ++i) {
            const float u = static_cast<float>(i) / 14, r = 0.17f - 0.07f * u;
            V3 next;
            if (u < 0.6f) next = {end * (7.6f + 0.85f * std::sin(u * 2.6f)), 0, 0.35f + 5.2f * u};
            else {
                const float a = (u - 0.6f) / 0.4f * 4.4f, c = 0.42f * (1 - 0.13f * a);
                next = {end * (8.03f + 0.42f + 0.0f - 0.42f + c * std::cos(a)), 0, 3.47f + c * std::sin(a)};
            }
            b.limb(last, next, r + 0.005f, r, 7, wood * 0.95f);
            last = next;
        }
    }
    b.limb({-6.4f, -1.55f, 2.0f}, {-7.0f, -1.75f, -0.9f}, 0.06f, 0.06f, 6, spar);
    b.block({-6.95f, -1.74f, -0.45f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.24f, 0.035f, 0.62f}, spar * 0.9f);
    from = b.mesh.data.size();
    for (int i = 0; i < 6; ++i) b.limb({-3.2f + 0.1f * static_cast<float>(i), 1.72f - 0.1f * static_cast<float>(i % 3), 0.78f + 0.09f * static_cast<float>(i / 3)}, {2.5f, 1.74f - 0.1f * static_cast<float>(i % 3), 0.8f + 0.09f * static_cast<float>(i / 3)}, 0.045f, 0.04f, 5, pale);
    b.turned(from);
    // Mast, yard and stays.
    b.limb({0.3f, 0, -0.4f}, {0.3f, 0, 9.6f}, 0.17f, 0.09f, 9, spar);
    b.limb({0.45f, -3.5f, 8.35f}, {0.45f, 0, 8.45f}, 0.06f, 0.1f, 7, spar);
    b.limb({0.45f, 0, 8.45f}, {0.45f, 3.5f, 8.35f}, 0.1f, 0.06f, 7, spar);
    b.limb({0.3f, 0, 9.4f}, {7.7f, 0, 2.7f}, 0.022f, 0.022f, 4, rope);
    b.limb({0.3f, 0, 9.4f}, {-7.6f, 0, 2.6f}, 0.022f, 0.022f, 4, rope);
    for (float hand : {-1.0f, 1.0f})
        for (float x : {-0.8f, 0.3f, 1.4f}) b.limb({0.3f, 0, 9.0f}, Lines::side(x, 1, hand), 0.018f, 0.018f, 4, rope);
    // Her lines to the pier's piles are the pier's own business; a chest and two casks amidships are hers.
    b.block({-1.9f, -0.75f, 0.5f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.42f, 0.28f, 0.22f}, wood * 0.9f);
    return b.mesh;
}

Mesh longshipCloth() {
    Builder b;
    // The sail, half brailed up to its yard and bellied: broad stripes of the nation's colour and the same washed pale by salt.
    const V3 white{1, 1, 1};
    constexpr int kCols = 12, kRows = 6;
    const auto at = [](int i, int k) {
        const float y = -3.3f + 6.6f * static_cast<float>(i) / kCols, v = static_cast<float>(k) / kRows;
        const float swag = 0.75f * std::fabs(std::sin(static_cast<float>(i) / kCols * 3.14159265f * 3));  // (caught up at four lines)
        return V3{0.58f + 0.85f * std::sin(v * 2.4f) * (0.6f + 0.4f * std::cos(y * 0.45f)), y * (1.0f - 0.04f * v), 8.32f - (2.9f + swag) * v};
    };
    for (int i = 0; i < kCols; ++i)
        for (int k = 0; k < kRows; ++k) {
            const V3 tone = white * ((i / 2 % 2 ? 0.62f : 1.0f) * (1.0f - 0.03f * static_cast<float>(k)));
            const V3 back{0.03f, 0, 0};
            b.facing(at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1), {1, 0, 0}, tone);
            b.facing(at(i, k) - back, at(i + 1, k) - back, at(i + 1, k + 1) - back, at(i, k + 1) - back, {-1, 0, 0}, tone * 0.8f);
        }
    // Shields along her rails, a streamer at the masthead.
    for (float hand : {-1.0f, 1.0f})
        for (int i = -5; i <= 5; ++i) {
            const float x = 0.95f * static_cast<float>(i);
            const V3 c = Lines::side(x, 0.93f, hand) + V3{0, hand * 0.11f, 0.05f};
            for (int k = 0; k < 12; ++k) {
                const float a0 = 2 * kPi * static_cast<float>(k) / 12, a1 = 2 * kPi * static_cast<float>(k + 1) / 12;
                const V3 p0 = c + V3{0.4f * std::cos(a0), 0, 0.4f * std::sin(a0)}, p1 = c + V3{0.4f * std::cos(a1), 0, 0.4f * std::sin(a1)}, hub = c + V3{0, hand * 0.1f, 0};
                const V3 tone = white * ((k / 3 + i + 10) % 2 ? 0.95f : 0.55f);
                b.facing(hub, p0, p1, hub, {0, hand, 0}, tone);
                b.facing(hub, p0, p1, hub, {0, -hand, 0}, white * 0.4f);
            }
        }
    for (int k = 0; k < 6; ++k) {
        const auto s = [](int j) { return V3{0.3f + 0.42f * static_cast<float>(j), 0.16f * std::sin(static_cast<float>(j) * 1.3f), 9.45f - 0.05f * static_cast<float>(j)}; };
        const float h0 = 0.24f * (1 - static_cast<float>(k) / 7), h1 = 0.24f * (1 - static_cast<float>(k + 1) / 7);
        b.facing(s(k) - V3{0, 0, h0}, s(k + 1) - V3{0, 0, h1}, s(k + 1) + V3{0, 0, h1}, s(k) + V3{0, 0, h0}, {0, 1, 0}, white);
    }
    return b.mesh;
}

Mesh crate() {
    Builder b;
    const V3 board{0.50f, 0.37f, 0.23f}, batten{0.40f, 0.28f, 0.17f}, rope{0.62f, 0.52f, 0.36f};
    b.block({0, 0, 0.52f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.56f, 0.56f, 0.52f}, board);
    for (float x : {-0.52f, 0.52f})
        for (float y : {-0.52f, 0.52f}) b.block({x, y, 0.53f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.075f, 0.075f, 0.54f}, batten);
    for (float z : {0.09f, 0.98f})
        for (float s : {-0.56f, 0.56f}) {
            b.block({0, s, z}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.56f, 0.04f, 0.075f}, batten);
            b.block({s, 0, z}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.04f, 0.56f, 0.075f}, batten);
        }
    for (float s : {-0.62f, 0.62f}) b.limb({s, 0, 0.0f}, {s, 0, 1.07f}, 0.025f, 0.025f, 5, rope);
    b.limb({-0.62f, 0, 1.07f}, {0.62f, 0, 1.07f}, 0.025f, 0.025f, 5, rope);
    return b.mesh;
}

Mesh keg() {
    Builder b;
    const V3 oak{0.46f, 0.29f, 0.15f}, iron{0.2f, 0.2f, 0.22f}, red{0.62f, 0.13f, 0.08f};
    const float z[7] = {-0.5f, -0.4f, -0.28f, 0.0f, 0.28f, 0.4f, 0.5f}, r[7] = {0.3f, 0.335f, 0.37f, 0.4f, 0.37f, 0.335f, 0.3f};
    const int n = 14;
    for (int i = 0; i < n; ++i) {
        const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
        for (int k = 0; k < 6; ++k) {
            const bool hoop = k == 1 || k == 4;
            const float out = hoop ? 1.05f : 1.0f;
            const V3 tone = hoop ? iron : (k == 2 || k == 3) && i % 7 < 3 ? red : oak * (0.82f + 0.09f * static_cast<float>((i * 5) % 4));
            const auto p = [&](float a, int j) { return V3{std::cos(a) * r[j] * out, std::sin(a) * r[j] * out, z[j]}; };
            b.quad(p(a0, k), p(a1, k), p(a1, k + 1), p(a0, k + 1), tone);
        }
        const V3 t0{std::cos(a0) * 0.29f, std::sin(a0) * 0.29f, 0.47f}, t1{std::cos(a1) * 0.29f, std::sin(a1) * 0.29f, 0.47f};
        b.tri({0, 0, 0.47f}, t0, t1, oak * 1.15f);
        b.tri({0, 0, -0.47f}, {t1.x, t1.y, -0.47f}, {t0.x, t0.y, -0.47f}, oak);
    }
    return b.mesh;
}

Mesh satchel() {
    Builder b;
    const V3 hide{0.36f, 0.215f, 0.11f}, flap{0.27f, 0.15f, 0.075f}, strap{0.15f, 0.095f, 0.055f}, brass{0.78f, 0.58f, 0.22f}, stitch{0.62f, 0.50f, 0.33f}, cord{0.70f, 0.62f, 0.46f};
    // The bag: rounded oblongs one over another, widest a third of the way up where the powder sits, drawn in at the mouth.
    const int n = 16;
    const float z[6] = {0.0f, 0.06f, 0.24f, 0.45f, 0.60f, 0.68f}, wide[6] = {0.30f, 0.37f, 0.40f, 0.37f, 0.30f, 0.16f}, deep[6] = {0.17f, 0.23f, 0.26f, 0.23f, 0.17f, 0.07f};
    const auto at = [&](int i, int k, float out) {
        const float a = 2 * kPi * static_cast<float>(i) / static_cast<float>(n), c = std::cos(a), s = std::sin(a);
        const auto square = [](float v) { return std::copysign(std::pow(std::fabs(v), 0.62f), v); };
        const float sag = 1.0f + 0.035f * std::sin(a * 3.0f + static_cast<float>(k) * 1.7f);  // (it bulges: no two sides alike)
        return V3{square(c) * wide[k] * out * sag, square(s) * deep[k] * out * sag, z[k]};
    };
    for (int k = 0; k < 5; ++k)
        for (int i = 0; i < n; ++i) b.quad2(at(i, k, 1), at(i + 1, k, 1), at(i + 1, k + 1, 1), at(i, k + 1, 1), hide * (0.55f + 0.11f * static_cast<float>(k)), hide * (0.68f + 0.11f * static_cast<float>(k)));
    for (int i = 0; i < n; ++i) b.tri({0, 0, 0.70f}, at(i, 5, 1), at(i + 1, 5, 1), hide * 1.15f);
    // The flap: over the mouth and down the front (-y), a little proud of the bag, pale stitches along its edge.
    const V3 line[5] = {{0, 0.13f, 0.655f}, {0, 0.0f, 0.725f}, {0, -0.15f, 0.665f}, {0, -0.265f, 0.47f}, {0, -0.292f, 0.27f}};
    const float half[5] = {0.24f, 0.29f, 0.32f, 0.33f, 0.25f};
    for (int k = 0; k < 4; ++k) {
        const V3 l0{-half[k], line[k].y, line[k].z}, r0{half[k], line[k].y, line[k].z}, l1{-half[k + 1], line[k + 1].y, line[k + 1].z}, r1{half[k + 1], line[k + 1].y, line[k + 1].z};
        const V3 want{0, k < 1 ? 0.3f : -0.6f, k < 2 ? 1.0f : 0.3f};
        b.facing(l0, r0, r1, l1, want, flap * (1.25f - 0.09f * static_cast<float>(k)));
        const V3 lift = want.normalized() * 0.006f;
        for (float side : {-1.0f, 1.0f}) {
            const V3 e0 = (side < 0 ? l0 : r0) + V3{-side * 0.030f, 0, 0} + lift, e1 = (side < 0 ? l1 : r1) + V3{-side * 0.030f, 0, 0} + lift;
            for (int d = 0; d < 4; ++d) {
                const V3 a = e0 + (e1 - e0) * ((static_cast<float>(d) + 0.2f) / 4.0f), c = e0 + (e1 - e0) * ((static_cast<float>(d) + 0.7f) / 4.0f);
                b.facing(a - V3{0.007f, 0, 0}, a + V3{0.007f, 0, 0}, c + V3{0.007f, 0, 0}, c - V3{0.007f, 0, 0}, want, stitch);
            }
        }
    }
    // Two straps down the front, each through a brass buckle; the shoulder strap lying in a loop behind.
    for (float x : {-0.17f, 0.17f}) {
        b.block({x, -0.300f, 0.32f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.032f, 0.012f, 0.19f}, strap);
        b.block({x, -0.317f, 0.30f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.052f, 0.008f, 0.042f}, brass);
        b.block({x, -0.326f, 0.30f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.026f, 0.004f, 0.020f}, strap * 0.7f);
    }
    V3 last{-0.38f, 0.02f, 0.50f};
    for (int i = 1; i <= 10; ++i) {
        const float u = static_cast<float>(i) / 10.0f, a = kPi * u;
        const V3 next{-0.38f * std::cos(a), 0.02f + 0.40f * std::sin(a), 0.50f - 0.46f * std::sin(a)};
        b.limb(last, next, 0.026f, 0.026f, 5, strap * 1.2f);
        last = next;
    }
    // The fuse: a twist of pale cord out of the mouth, charred at its end.
    const V3 twist[5] = {{0.02f, 0.0f, 0.70f}, {-0.02f, 0.03f, 0.79f}, {0.03f, 0.04f, 0.87f}, {0.09f, 0.03f, 0.93f}, {0.10f, 0.02f, 0.98f}};
    for (int i = 0; i < 4; ++i) b.limb(twist[i], twist[i + 1], 0.021f - 0.002f * static_cast<float>(i), 0.019f - 0.002f * static_cast<float>(i), 6, i == 3 ? V3{0.10f, 0.08f, 0.07f} : cord);
    return b.mesh;
}

Mesh trunk() {
    Builder b;
    const V3 bark{0.36f, 0.26f, 0.17f}, wood{0.72f, 0.57f, 0.37f}, ring{0.55f, 0.4f, 0.24f};
    const int n = 12;
    for (int i = 0; i < n; ++i) {
        const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
        const auto p = [&](float x, float a, float r) { return V3{x, std::cos(a) * r, std::sin(a) * r}; };
        const float rough0 = 0.95f + 0.07f * static_cast<float>((i * 7) % 5) / 4, rough1 = 0.95f + 0.07f * static_cast<float>(((i + 1) % n * 7) % 5) / 4;
        for (int k = 0; k < 3; ++k) {
            const float x0 = -1 + 2.0f * static_cast<float>(k) / 3, x1 = -1 + 2.0f * static_cast<float>(k + 1) / 3;
            b.quad(p(x0, a0, rough0), p(x1, a0, rough0), p(x1, a1, rough1), p(x0, a1, rough1), bark * (0.78f + 0.12f * static_cast<float>((i * 3 + k * 5) % 4)));
        }
        for (float s : {-1.0f, 1.0f}) {
            const V3 c{s, 0, 0}, i0 = p(s, a0, 0.55f), i1 = p(s, a1, 0.55f), o0 = p(s, a0, rough0), o1 = p(s, a1, rough1);
            if (s > 0) b.tri(c, i0, i1, wood), b.quad(i0, o0, o1, i1, ring);
            else b.tri(c, i1, i0, wood), b.quad(i1, o1, o0, i0, ring);
        }
    }
    return b.mesh;
}

Mesh log() {
    Builder b;
    const V3 bark{0.34f, 0.25f, 0.17f}, wood{0.62f, 0.5f, 0.34f}, moss{0.32f, 0.4f, 0.2f};
    // An eight-sided trunk lying along x, resting on the ground.
    const int n = 8;
    for (int i = 0; i < n; ++i) {
        const float a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
        const V3 p0{-1, std::cos(a0), 1 + std::sin(a0)}, p1{-1, std::cos(a1), 1 + std::sin(a1)};
        const V3 q0{1, std::cos(a0) * 0.85f, 1 + std::sin(a0) * 0.85f}, q1{1, std::cos(a1) * 0.85f, 1 + std::sin(a1) * 0.85f};
        b.quad(p0, q0, q1, p1, (i == 2 || i == 3) ? moss : bark * (0.85f + 0.05f * static_cast<float>(i % 3)));
        b.tri({-1, 0, 1}, p0, p1, wood);  // sawn or broken ends show pale wood
        b.tri({1, 0, 1}, q1, q0, wood);
    }
    // A snapped branch stub.
    b.frustum(0, 0.3f, 1.4f, 0.12f, 5, bark);
    return b.mesh;
}

namespace {
// A bough or a trunk in the round along a line, its skin lumpy and its light smooth; it ends in a broken point.
void gnarled(Builder& b, const std::vector<V3>& line, const std::vector<float>& girth, int around, float rough, int salt) {
    const size_t n = line.size();
    std::vector<V3> ring(n * static_cast<size_t>(around)), out(ring.size());
    V3 side{0, 1, 0};
    for (size_t k = 0; k < n; ++k) {
        const V3 on = (line[std::min(k + 1, n - 1)] - line[k > 0 ? k - 1 : 0]).normalized();
        side = (side - on * side.dot(on)).normalized();
        const V3 up = on.cross(side);
        for (int a = 0; a < around; ++a) {
            const float t = 2 * kPi * static_cast<float>(a) / static_cast<float>(around), x = static_cast<float>(k) * 0.9f + static_cast<float>(salt);
            const float lump = 1 + rough * (std::sin(t * 3 + x) * 0.5f + std::sin(t * 5 - x * 1.7f + 2) * 0.3f + std::sin(t * 2 + x * 2.3f) * 0.4f);
            const size_t v = k * static_cast<size_t>(around) + static_cast<size_t>(a);
            out[v] = side * std::cos(t) + up * std::sin(t);
            ring[v] = line[k] + out[v] * (girth[k] * lump);
        }
    }
    const auto put = [&](size_t v) { b.mesh.data.insert(b.mesh.data.end(), {ring[v].x, ring[v].y, ring[v].z, out[v].x, out[v].y, out[v].z, 1, 1, 1}); };
    for (size_t k = 0; k + 1 < n; ++k)
        for (int a = 0; a < around; ++a) {
            const size_t p = k * static_cast<size_t>(around), q = p + static_cast<size_t>(around), i0 = static_cast<size_t>(a), i1 = static_cast<size_t>((a + 1) % around);
            put(p + i0), put(p + i1), put(q + i1), put(p + i0), put(q + i1), put(q + i0);
        }
}
}  // namespace

Mesh charredTrunk() {
    // Built in the metres of a ten metre tree a quarter of a metre thick at the foot, then brought to the unit the
    // instances scale (the normals with it, so that the scaled trunk is lit as the built one). Its skin is the shader's
    // (charSurface): charcoal cracked in scales, ash along the top, scorched wood where the fire only licked it.
    Builder b;
    const auto roll = [](int i, int salt) {
        uint32_t v = static_cast<uint32_t>(i) * 0x9E3779B1u ^ static_cast<uint32_t>(salt) * 0x85EBCA77u;
        v ^= v >> 15, v *= 0x2C1B3C6Du, v ^= v >> 12;
        return static_cast<float>(v & 0xFFFF) / 65535.0f;
    };
    const auto middle = [](float x) { return V3{x, 0.16f * std::sin(x * 0.75f) + 0.05f * std::sin(x * 2.1f), 0.25f - 0.012f * x + 0.05f * std::sin(x * 1.1f + 1)}; };
    const auto thick = [](float x) { return 0.235f * std::pow(std::max(0.0f, 1 - x / 9.6f), 0.75f) + 0.10f * std::exp(-x * 2.2f); };
    std::vector<V3> line;
    std::vector<float> girth;
    for (int k = 0; k <= 34; ++k) {
        const float x = -0.12f + 9.5f * static_cast<float>(k) / 34;
        line.push_back(middle(x)), girth.push_back(k == 34 ? 0.0f : thick(std::max(x, 0.0f)));
    }
    gnarled(b, line, girth, 16, 0.09f, 3);
    // Its boughs, each bending as it grew, forking, and burnt off at their ends; those beneath are crushed to the ground.
    for (int i = 0; i < 15; ++i) {
        const float x = 2.0f + 6.9f * (static_cast<float>(i) + 0.6f * roll(i, 1)) / 15, a = 2.4f * static_cast<float>(i) + 0.8f * roll(i, 2);
        const float r = thick(x), reach = (0.6f + 1.0f * roll(i, 3)) * (1 - 0.055f * x), ahead = 0.55f + 0.5f * roll(i, 4);
        const V3 away{0, std::cos(a), std::sin(a)};
        const auto grow = [&](V3 from, V3 way, float length, float g, int salt, auto&& self, int fork) -> void {
            std::vector<V3> l{from};
            std::vector<float> w{g};
            V3 d = way.normalized(), at = from;
            for (int k = 1; k <= 6; ++k) {
                d = (d + V3{0.22f * (roll(salt, k) - 0.35f), 0.5f * (roll(salt, k + 20) - 0.5f), 0.5f * (roll(salt, k + 40) - 0.42f)}).normalized();
                at = at + d * (length / 6);
                at.z = std::max(at.z, 0.02f);
                l.push_back(at), w.push_back(k == 6 ? 0.0f : g * (1 - 0.13f * static_cast<float>(k)));
                if (fork > 0 && (k == 2 || k == 4)) self(at, d + V3{0.2f, 1.5f * (roll(salt, k + 60) - 0.5f), 1.3f * (roll(salt, k + 80) - 0.4f)}, length * 0.5f, g * 0.5f, salt * 7 + k, self, fork - 1);
            }
            gnarled(b, l, w, fork > 0 ? 8 : 5, 0.12f, salt);
        };
        grow(middle(x) + away * (r * 0.5f), away + V3{ahead, 0, 0}, reach, std::min(0.085f, r * 0.5f), i + 100, grow, 1);
    }
    // Its roots, torn up at the foot: bent, tapering, some broken short.
    for (int i = 0; i < 9; ++i) {
        const float a = static_cast<float>(i) * 0.698f + 0.4f * roll(i, 9), out = 0.45f + 0.5f * roll(i, 10);
        const V3 away{0, std::cos(a), std::sin(a)}, from = middle(0) + away * 0.13f;
        std::vector<V3> l;
        for (int k = 0; k <= 5; ++k) {
            const float t = static_cast<float>(k) / 5;
            V3 p = from + away * (out * t) + V3{-0.5f * t + 0.3f * t * t * roll(i, 11), 0.12f * std::sin(t * 4 + static_cast<float>(i)), -0.15f * t * t};
            p.z = std::max(p.z, 0.02f);
            l.push_back(p);
        }
        gnarled(b, l, {0.12f, 0.085f, 0.06f, 0.042f, 0.025f, 0.0f}, 7, 0.14f, i + 50);
    }
    for (size_t i = 0; i + 9 <= b.mesh.data.size(); i += 9) {
        float* v = &b.mesh.data[i];
        const V3 n = V3{v[3] * 10.0f, v[4] * 0.25f, v[5] * 0.25f}.normalized();
        v[0] /= 10.0f, v[1] /= 0.25f, v[2] /= 0.25f;
        v[3] = n.x, v[4] = n.y, v[5] = n.z;
    }
    return b.mesh;
}

Mesh tornRoots() {
    Builder b;
    const auto roll = [](int i, int salt) {
        uint32_t v = static_cast<uint32_t>(i) * 0x9E3779B1u ^ static_cast<uint32_t>(salt) * 0x85EBCA77u;
        v ^= v >> 15, v *= 0x2C1B3C6Du, v ^= v >> 12;
        return static_cast<float>(v & 0xFFFF) / 65535.0f;
    };
    const V3 earth{0.17f, 0.12f, 0.08f};
    // The earth still in them, and the roots standing out of it every way, the lower ones crushed under.
    b.limb({0.15f, 0, 0.25f}, {-0.30f, 0, 0.30f}, 0.30f, 0.44f, 9, earth);
    for (int i = 0; i < 14; ++i) {
        const float a = static_cast<float>(i) * 0.4488f + 0.3f * roll(i, 1), out = 0.6f + 0.6f * roll(i, 2);
        b.limb({-0.1f, std::cos(a) * 0.2f, 0.28f + std::sin(a) * 0.2f}, {-0.35f - 0.45f * roll(i, 3), std::cos(a) * out, std::max(0.02f, 0.28f + std::sin(a) * out)}, 0.09f, 0.012f, 4, earth * (1.1f + 0.6f * roll(i, 4)));
    }
    for (size_t i = 0; i + 9 <= b.mesh.data.size(); i += 9) b.mesh.data[i + 2] = std::max(b.mesh.data[i + 2], 0.0f);
    return b.mesh;
}

// ---------------------------------------------------------------- timber works (sim world_works.cpp)
// In metres, +y toward the foe. Every piece of timber its own tone: oak fresh-cut and pale, seasoned brown, weathered grey,
// and bark on what is a trunk or a pole in the round (bark: red and green close together, which the mesh shader's timber
// surface reads as bark). A piece lying along x is marked for the shader with green + 2 (its grain runs along it), as the
// turned stone is (Builder::turned); an upright's grain runs up it.
namespace {
float wobble(int i, int salt) {
    uint32_t v = static_cast<uint32_t>(i) * 0x9E3779B1u ^ static_cast<uint32_t>(salt) * 0x85EBCA77u;
    v ^= v >> 15;
    v *= 0x2C1B3C6Du;
    v ^= v >> 12;
    return static_cast<float>(v & 0xFFFF) / 65535.0f;
}
// A timber's tone: fresh, seasoned or weathered, by a roll.
V3 timberTone(float roll) {
    const V3 fresh{0.58f, 0.42f, 0.25f}, seasoned{0.44f, 0.31f, 0.18f}, weathered{0.47f, 0.44f, 0.39f};
    return roll < 0.35f ? fresh * (0.9f + 0.25f * roll) : roll < 0.75f ? seasoned * (0.92f + 0.2f * roll) : weathered * (0.85f + 0.2f * roll);
}
V3 barkTone(float roll) { return V3{0.3f, 0.27f, 0.22f} * (0.8f + 0.35f * roll); }
// A board lying along x (marked so), its nails the shader's.
void board(Builder& b, V3 c, V3 ax, V3 ay, V3 h, V3 colour) {
    const size_t from = b.mark();
    b.block(c, ax, ay, ax.cross(ay), h, colour);
    b.turned(from);  // (lying: its grain along it)
}
// A pole lying along its length (marked so, after its shading is laid in: Builder::turned).
void lyingPole(Builder& b, V3 a, V3 c, float r, int n, V3 tone) {
    const size_t from = b.mark();
    pole(b, a, c, r, n, tone);
    b.turned(from);
}
}  // namespace

Mesh palisade() {
    // A run of stakes 6 m long (x from -3 to 3), a man's chest high, sharpened, leaning a little toward the foe; two
    // ribbands pegged across their backs.
    Builder b;
    int i = 0;
    for (float x = -2.9f; x <= 2.95f; x += 0.23f, ++i) {
        const float r = 0.085f + 0.035f * wobble(i, 1), h = 1.2f + 0.2f * wobble(i, 2), lean = 0.08f + 0.05f * wobble(i, 3);
        const V3 foot{x + 0.03f * (wobble(i, 4) - 0.5f), 0, 0}, top{x, lean, h};
        const bool barked = wobble(i, 5) < 0.25f;
        const V3 tone = barked ? barkTone(wobble(i, 6)) : timberTone(wobble(i, 6));
        b.limb(foot - V3{0, 0, 0.3f}, top, r, r * 0.92f, 6, tone);
        b.limb(top, top + V3{0, 0.04f, 0.22f + 0.08f * wobble(i, 7)}, r * 0.92f, 0.01f, 6, timberTone(wobble(i, 8)) * 1.05f);  // the point, hewn: pale wood
    }
    for (const float z : {0.42f, 0.95f}) board(b, {0, -0.13f, z}, {1, 0, 0}, {0, 1, 0}, {2.95f, 0.025f, 0.07f}, timberTone(z * 0.7f));
    return b.mesh;
}

Mesh palisadeStumps() {
    // A run of stakes broken off: splintered stumps a hand to a knee high, the ribbands gone.
    Builder b;
    int i = 0;
    for (float x = -2.9f; x <= 2.95f; x += 0.23f, ++i) {
        if (wobble(i, 11) < 0.25f) continue;
        const float r = 0.085f + 0.035f * wobble(i, 1), h = 0.12f + 0.45f * wobble(i, 12);
        b.limb({x, 0, -0.3f}, {x + 0.05f * (wobble(i, 13) - 0.5f), 0.03f, h}, r, r * 0.9f, 6, timberTone(wobble(i, 6)) * 0.7f);
        b.limb({x, 0.03f, h}, {x + 0.04f, 0.06f, h + 0.08f + 0.1f * wobble(i, 14)}, r * 0.8f, 0.01f, 4, timberTone(0.1f));
    }
    return b.mesh;
}

Mesh abatis() {
    // Felled trees 5 m long (x from -2.5 to 2.5) laid across one another, butts inward, their boughs lopped short and
    // sharpened toward the foe (+y): a tangle higher than a man's belt, every bough pale where it was cut.
    Builder b;
    for (int t = 0; t < 3; ++t) {
        const float y = -0.6f + 0.5f * static_cast<float>(t), z = 0.28f + 0.1f * static_cast<float>(t % 2), r = 0.24f - 0.04f * static_cast<float>(t);
        const float skew = (wobble(t, 20) - 0.5f) * 0.9f;
        const V3 a{-2.6f + 0.4f * wobble(t, 21), y - skew, z}, c{2.6f - 0.3f * wobble(t, 22), y + skew + 0.2f, z + 0.15f};
        pole(b, a, c, r, 8, barkTone(0.55f + 0.4f * wobble(t, 23)));
        for (int k = 0; k < 9; ++k) {
            const int i = t * 9 + k;
            const float along = 0.05f + 0.9f * (static_cast<float>(k) + wobble(i, 24) * 0.6f) / 9.0f;
            const V3 at = a + (c - a) * along;
            const V3 mid = at + V3{0.5f * (wobble(i, 25) - 0.5f), 0.6f + 0.5f * wobble(i, 26), 0.35f + 0.6f * wobble(i, 27)};
            const V3 tip = mid + V3{0.4f * (wobble(i, 30) - 0.5f), 0.5f + 0.6f * wobble(i, 31), 0.1f + 0.3f * wobble(i, 32)};
            const V3 tone = barkTone(0.4f + 0.5f * wobble(i, 29));
            b.limb(at, mid, r * 0.45f, r * 0.3f, 5, tone);
            b.limb(mid, tip, r * 0.3f, 0.012f, 5, timberTone(0.05f + 0.2f * wobble(i, 33)) * 1.1f);  // sharpened: pale wood
            if (wobble(i, 34) < 0.6f) b.limb(mid, mid + V3{0.5f * (wobble(i, 35) - 0.5f), 0.3f, 0.5f + 0.3f * wobble(i, 36)}, r * 0.15f, 0.01f, 4, tone);
        }
    }
    return b.mesh;
}

Mesh abatisCleared() {
    // What a stone or the fire leaves of the abatis: a trunk or two lying broken, the boughs scattered.
    Builder b;
    pole(b, {-2.2f, -0.3f, 0.18f}, {-0.2f, 0.1f, 0.16f}, 0.18f, 7, barkTone(0.3f) * 0.75f);
    pole(b, {0.6f, 0.4f, 0.14f}, {2.1f, -0.2f, 0.14f}, 0.14f, 7, barkTone(0.6f) * 0.6f);
    for (int k = 0; k < 6; ++k) {
        const V3 at{-2.0f + 0.8f * static_cast<float>(k), 0.6f * (wobble(k, 31) - 0.5f), 0.05f};
        b.limb(at, at + V3{0.6f * (wobble(k, 32) - 0.5f), 0.5f + 0.4f * wobble(k, 33), 0.06f}, 0.04f, 0.012f, 4, barkTone(wobble(k, 34)) * 0.7f);
    }
    return b.mesh;
}

Mesh watchtower() {
    // A timber watchtower 3 m square: four legs battered in a little from the corners to a platform at 6 m, braced
    // across every side, a plank floor, a railing to 1.1 m over it, a ladder up its back (-y).
    Builder b;
    const float h = 6.0f, foot = 1.45f, head = 1.3f;
    for (int c = 0; c < 4; ++c) {
        const float sx = c % 2 ? 1.0f : -1.0f, sy = c / 2 ? 1.0f : -1.0f;
        pole(b, {sx * foot, sy * foot, -0.3f}, {sx * head, sy * head, h + 1.15f}, 0.15f, 7, wobble(c, 41) < 0.5f ? barkTone(wobble(c, 42)) : timberTone(wobble(c, 42)));
    }
    // Braces: a rail at each lift and a cross between, on every face.
    for (int side = 0; side < 4; ++side) {
        const bool alongX = side < 2;
        const float s = side % 2 ? 1.0f : -1.0f;
        const auto at = [&](float u, float z) {
            const float w = foot + (head - foot) * (z / h);
            return alongX ? V3{u * w, s * w, z} : V3{s * w, u * w, z};
        };
        for (const float z : {1.4f, 3.7f}) {
            lyingPole(b, at(-1, z), at(1, z), 0.07f, 5, timberTone(wobble(side * 3 + static_cast<int>(z), 43)));
            pole(b, at(-1, z - 1.3f), at(1, z + 1.0f), 0.06f, 5, timberTone(wobble(side, 44)));
        }
    }
    // The floor: planks across, their ends proud of the frame.
    for (int k = 0; k < 11; ++k) {
        const float y = -1.45f + 0.29f * static_cast<float>(k);
        board(b, {0.02f * (wobble(k, 45) - 0.5f), y, h}, {1, 0, 0}, {0, 1, 0}, {1.55f + 0.06f * wobble(k, 46), 0.13f, 0.04f}, timberTone(wobble(k, 47)));
    }
    board(b, {0, 0, h - 0.12f}, {1, 0, 0}, {0, 1, 0}, {1.45f, 0.1f, 0.09f}, timberTone(0.5f));  // the joist under them
    // The railing: a rail and a breast-board on three sides, the back left open for the ladder's head.
    for (int side = 0; side < 3; ++side) {
        const V3 ax = side == 0 ? V3{1, 0, 0} : V3{0, 1, 0}, ay = side == 0 ? V3{0, 1, 0} : V3{1, 0, 0};
        const V3 c = side == 0 ? V3{0, head, 0} : V3{side == 1 ? -head : head, 0, 0};
        board(b, c + V3{0, 0, h + 1.08f}, ax, ay, {head, 0.05f, 0.05f}, timberTone(wobble(side, 48)));
        board(b, c + V3{0, 0, h + 0.45f}, ax, ay, {head, 0.03f, 0.25f}, timberTone(wobble(side, 49)) * 0.95f);
    }
    // The ladder up the back.
    for (const float x : {-0.28f, 0.28f}) pole(b, {x, -foot - 0.55f, 0}, {x, -head - 0.05f, h + 0.9f}, 0.05f, 5, timberTone(0.2f));
    for (int k = 1; k < 18; ++k) {
        const float t = static_cast<float>(k) / 18.0f;
        const V3 l{-0.28f, -foot - 0.55f + (foot + 0.55f - head - 0.05f) * t, (h + 0.9f) * t}, r{0.28f, l.y, l.z};
        lyingPole(b, l, r, 0.025f, 4, timberTone(wobble(k, 50)));
    }
    return b.mesh;
}

Mesh barricade() {
    // Carts, barrels, doors and beams heaped across a gateway 11 m wide (x from -5.5 to 5.5), a man's height and more.
    Builder b;
    for (int k = 0; k < 3; ++k) {
        const float x = -3.6f + 3.6f * static_cast<float>(k);
        // A cart on its side: its bed upright, a wheel up.
        board(b, {x, 0, 0.75f}, {1, 0, 0}, {0, 0, 1}, {1.2f, 0.75f, 0.06f}, timberTone(wobble(k, 61)));
        pole(b, {x + 0.6f * (wobble(k, 62) - 0.5f), 0.1f, 1.35f}, {x + 0.6f * (wobble(k, 62) - 0.5f), 0.25f, 1.35f}, 0.5f, 10, timberTone(wobble(k, 63)) * 0.8f);
    }
    for (int k = 0; k < 6; ++k) {
        const float x = -5.0f + 2.0f * static_cast<float>(k) + 0.4f * wobble(k, 64);
        const size_t from = b.mark();
        b.frustum(0, 0.32f, 0.9f, 0.32f, 8, timberTone(wobble(k, 65)) * 0.9f);
        b.shift(from, {x, -0.55f, 0});
    }
    for (int k = 0; k < 5; ++k) {
        const float z = 0.3f + 0.35f * static_cast<float>(k);
        lyingPole(b, {-5.5f + 0.5f * wobble(k, 66), 0.45f - 0.15f * static_cast<float>(k), z}, {5.4f - 0.5f * wobble(k, 67), 0.5f - 0.1f * static_cast<float>(k), z + 0.1f}, 0.13f, 6,
                  k % 2 ? barkTone(wobble(k, 68)) : timberTone(wobble(k, 68)));
    }
    // A door, propped.
    board(b, {1.6f, 0.75f, 0.95f}, {1, 0, 0}, {0, 0.35f, 0.94f}, {0.8f, 1.0f, 0.06f}, timberTone(0.4f));
    return b.mesh;
}

Mesh ballista() {
    // A ballista on a tower's top: a stand, a stock 2.4 m long along +y, its two arms bowed back, the cord, a bolt laid.
    Builder b;
    const V3 iron{0.3f, 0.3f, 0.32f};
    for (const float a : {0.0f, 2.1f, 4.2f}) pole(b, {0, 0, 0.85f}, {0.8f * std::cos(a), 0.8f * std::sin(a), 0}, 0.06f, 5, timberTone(0.3f));
    board(b, {0, 0.2f, 0.95f}, {0, 1, 0}, {1, 0, 0}, {1.2f, 0.12f, 0.1f}, timberTone(0.55f));
    b.block({0, 0.95f, 0.98f}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.28f, 0.14f, 0.2f}, iron);  // the skein frame, bound in iron
    for (const float s : {-1.0f, 1.0f}) {
        b.limb({s * 0.25f, 0.95f, 1.0f}, {s * 1.05f, 0.55f, 1.02f}, 0.05f, 0.03f, 5, timberTone(0.7f));
        b.limb({s * 1.05f, 0.55f, 1.02f}, {0, -0.7f, 1.04f}, 0.008f, 0.008f, 3, {0.7f, 0.65f, 0.5f});  // the cord, drawn
    }
    b.limb({0, -0.6f, 1.07f}, {0, 1.4f, 1.07f}, 0.025f, 0.02f, 4, timberTone(0.2f));  // the bolt
    b.limb({0, 1.4f, 1.07f}, {0, 1.55f, 1.07f}, 0.03f, 0.005f, 4, iron);
    return b.mesh;
}

Mesh timberPiece() {
    // A sawn timber along x from -1 to 1, its section [-1, 1] across and up (scaled to a beam, a plank or a splinter):
    // pale end grain at its ends, one end ragged where it broke.
    Builder b;
    b.block({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}, timberTone(0.5f));
    b.turned(0);
    b.limb({1, 0, 0}, {1.25f, 0.3f, 0.2f}, 0.6f, 0.05f, 4, timberTone(0.05f) * 1.1f);
    return b.mesh;
}

namespace {
// A flat-lit triangle (normal up), for ground cover.
void flatTri(Mesh& m, V3 a, V3 b, V3 c, V3 ca, V3 cb, V3 cc) {
    const V3 pts[3] = {a, b, c}, cols[3] = {ca, cb, cc};
    for (int i = 0; i < 3; ++i)
        m.data.insert(m.data.end(), {pts[i].x, pts[i].y, pts[i].z, 0, 0, 1, cols[i].x, cols[i].y, cols[i].z});
}
float frand(int i) { return 0.5f + 0.5f * std::sin(static_cast<float>(i) * 12.9898f + 78.233f); }
}  // namespace

Mesh pebbles() {
    Mesh m;
    const V3 stone{0.62f, 0.6f, 0.56f};
    for (int k = 0; k < 3; ++k) {
        const V3 c{(frand(k) - 0.5f) * 0.4f, (frand(k + 5) - 0.5f) * 0.4f, 0};
        const float r = 0.03f + frand(k + 9) * 0.05f;
        const V3 top = c + V3{0, 0, r * 0.7f};
        for (int i = 0; i < 5; ++i) {
            const float a0 = 2 * kPi * i / 5, a1 = 2 * kPi * (i + 1) / 5;
            const V3 p0 = c + V3{std::cos(a0) * r, std::sin(a0) * r, 0}, p1 = c + V3{std::cos(a1) * r, std::sin(a1) * r, 0};
            const float shade = 0.8f + 0.25f * frand(i + k * 5);
            flatTri(m, p0, p1, top, stone * shade * 0.8f, stone * shade * 0.8f, stone * shade * 1.1f);
        }
    }
    return m;
}

Mesh heather(bool flower) {
    Mesh m;
    int dice = flower ? 41 : 7;
    const auto die = [&dice](float a, float b) {
        const float r = std::sin(static_cast<float>(++dice) * 91.7f) * 4375.5f;
        return a + (b - a) * (r - std::floor(r));
    };
    const V3 wood{0.20f, 0.17f, 0.11f}, green{0.17f, 0.25f, 0.11f}, tip{0.30f, 0.38f, 0.17f};
    const V3 bells[4] = {{0.36f, 0.17f, 0.34f}, {0.45f, 0.25f, 0.43f}, {0.54f, 0.36f, 0.52f}, {0.31f, 0.15f, 0.27f}};
    for (int k = 0; k < 16; ++k) {
        // Each stem leans out from the root and turns up; needles all along it, and on its upper part the bells, close set.
        const float a = 2.4f * static_cast<float>(k) + die(0, 0.8f), out = die(0.08f, 0.50f), h = die(0.62f, 1.0f) * (1.0f - out * 0.45f);
        const V3 dir{std::cos(a), std::sin(a), 0}, side{-dir.y, dir.x, 0};
        const auto at = [&](float t) { return dir * (out * (0.25f + 0.75f * std::sqrt(t)) * t + 0.05f) + V3{0, 0, h * t}; };
        for (int s = 0; s < 3; ++s) {
            const V3 p = at(static_cast<float>(s) / 3), q = at(static_cast<float>(s + 1) / 3);
            for (const V3& w : {side * 0.014f, dir * 0.014f}) flatTri(m, p - w, p + w, q, wood, wood, green);
        }
        for (int n = 0; n < 17; ++n) {
            const float t = 0.14f + 0.84f * (static_cast<float>(n) + die(0, 0.6f)) / 17, b = die(0, 6.2832f);
            const V3 p = at(t), o{std::cos(b), std::sin(b), 0};
            const bool bell = flower && t > 0.34f;
            const float r = bell ? die(0.055f, 0.082f) * (1.25f - 0.6f * t) : die(0.05f, 0.09f);
            const V3 w{-o.y * r * 0.55f, o.x * r * 0.55f, 0}, c = bell ? bells[(n + k) % 4] * die(0.85f, 1.2f) : (t > 0.6f ? tip : green) * die(0.8f, 1.15f);
            // (Two leaves set across each other, so that it has a body from every side.)
            flatTri(m, p - w, p + w, p + o * r + V3{0, 0, r * 0.9f}, c * 0.72f, c * 0.72f, c);
            flatTri(m, p - V3{0, 0, r * 0.6f}, p + V3{0, 0, r * 0.7f}, p + o * r * 1.1f, c * 0.8f, c, c * 1.1f);
        }
    }
    return m;
}

Mesh twigs() {
    Mesh m;
    const V3 wood{0.42f, 0.32f, 0.2f}, leaf{0.6f, 0.38f, 0.16f};
    for (int k = 0; k < 2; ++k) {
        const float a = frand(k) * kPi;
        const V3 d{std::cos(a) * 0.35f, std::sin(a) * 0.35f, 0}, s{-std::sin(a) * 0.012f, std::cos(a) * 0.012f, 0};
        const V3 z{0, 0, 0.015f};
        flatTri(m, z - d - s, d - s + z, d + s + z, wood, wood, wood * 0.8f);
        flatTri(m, z - d - s, d + s + z, z - d + s, wood, wood * 0.8f, wood);
    }
    // A few fallen leaves.
    for (int i = 0; i < 5; ++i) {
        const V3 c{(frand(i + 3) - 0.5f) * 0.6f, (frand(i + 13) - 0.5f) * 0.6f, 0.01f};
        const float r = 0.04f;
        const V3 col = leaf * (0.7f + 0.5f * frand(i + 23));
        flatTri(m, c + V3{-r, 0, 0}, c + V3{r, 0, 0}, c + V3{0, r * 1.4f, 0.005f}, col, col, col);
        flatTri(m, c + V3{-r, 0, 0}, c + V3{r, 0, 0}, c + V3{0, -r * 1.2f, 0.005f}, col, col, col);
    }
    return m;
}

void bridge(Mesh& out, V3 centre, V3 dir, float halfSpan, float halfWidth, float deck, float rampBehind, float rampAhead, float endBehind, float endAhead, bool foot,
            const std::function<float(float, float)>& ground) {
    Builder b;
    const V3 u = V3{dir.x, dir.y, 0}.normalized(), v{-u.y, u.x, 0};
    // Local frame: s along the span, t across it, z up.
    const auto at = [&](float s, float t, float z) { return V3{centre.x + u.x * s + v.x * t, centre.y + u.y * s + v.y * t, z}; };
    const auto bed = [&](float s, float t) { const V3 p = at(s, t, 0); return ground(p.x, p.y); };
    // The deck's top at s: level over the water, a ramp down to the ground at each end (Continent::Crossing::pieces).
    const auto deckAt = [&](float s) {
        if (rampBehind > 0 && s < -halfSpan) return deck + (endBehind - deck) * std::min(1.0f, (-halfSpan - s) / rampBehind);
        if (rampAhead > 0 && s > halfSpan) return deck + (endAhead - deck) * std::min(1.0f, (s - halfSpan) / rampAhead);
        return deck;
    };
    const float s0 = -halfSpan - rampBehind, s1 = halfSpan + rampAhead;
    // An oriented box in the local frame; a sloping one has its bottom and top at each end.
    const auto slope = [&](float a, float c, float t0, float t1, float lo0, float lo1, float hi0, float hi1, V3 col) {
        const V3 p[8] = {at(a, t0, lo0), at(c, t0, lo1), at(c, t1, lo1), at(a, t1, lo0), at(a, t0, hi0), at(c, t0, hi1), at(c, t1, hi1), at(a, t1, hi0)};
        b.quad(p[0], p[1], p[5], p[4], col * 0.92f);
        b.quad(p[1], p[2], p[6], p[5], col * 0.85f);
        b.quad(p[2], p[3], p[7], p[6], col * 0.92f);
        b.quad(p[3], p[0], p[4], p[7], col * 0.85f);
        b.quad(p[4], p[5], p[6], p[7], col * 1.05f);
    };
    const auto block = [&](float a, float c, float t0, float t1, float z0, float z1, V3 col) { slope(a, c, t0, t1, z0, z0, z1, z1, col); };
    if (foot) {
        const V3 plank{0.46f, 0.34f, 0.22f}, post{0.36f, 0.26f, 0.17f};
        const float W = halfWidth;
        // Planks laid across, a little uneven.
        int k = 0;
        for (float s = s0; s < s1; s += 0.35f, ++k) {
            const float top = deckAt(s + 0.16f);
            block(s, s + 0.32f, -W, W, top - 0.12f, top - (k % 3 == 1 ? 0.02f : 0.0f), plank * (k % 4 == 0 ? 0.88f : 1.0f));
        }
        // Stringers under the planks, piles down to the bed, and hand rails.
        for (float t : {-W, W - 0.18f}) slope(s0, s1, t, t + 0.18f, deckAt(s0) - 0.4f, deckAt(s1) - 0.4f, deckAt(s0) - 0.12f, deckAt(s1) - 0.12f, post);
        for (float s = s0; s <= s1 + 0.01f; s += 4.0f) {
            for (float t : {-W, W - 0.16f}) {
                const float floor = std::min(bed(s, t), deckAt(s) - 0.4f) - 0.5f;
                block(s - 0.08f, s + 0.08f, t, t + 0.16f, floor, deckAt(s) + 1.0f, post);
            }
        }
        for (float t : {-W, W - 0.1f}) {
            slope(s0, s1, t, t + 0.1f, deckAt(s0) + 0.9f, deckAt(s1) + 0.9f, deckAt(s0) + 1.0f, deckAt(s1) + 1.0f, post * 1.1f);
            slope(s0, s1, t, t + 0.06f, deckAt(s0) + 0.45f, deckAt(s1) + 0.45f, deckAt(s0) + 0.5f, deckAt(s1) + 0.5f, post);
        }
        out.data.insert(out.data.end(), b.mesh.data.begin(), b.mesh.data.end());
        return;
    }
    // Stone: arches between piers, spandrel walls up to the parapets; a ramp's retaining walls and parapets at each end.
    const V3 stone{0.58f, 0.55f, 0.50f}, dark{0.46f, 0.44f, 0.40f}, coping{0.66f, 0.63f, 0.58f}, road{0.50f, 0.45f, 0.36f};
    const float W = halfWidth, thick = 0.9f, parapet = 1.05f;
    const int bays = std::max(1, static_cast<int>(std::round(halfSpan * 2 / 11.0f)));
    const float pier = 1.8f, bay = (halfSpan * 2 - pier * (bays - 1)) / bays;
    // Where the soffit is at s: the intrados of an arch, or the ground under a pier.
    const auto soffit = [&](float s) {
        float x = s + halfSpan;
        for (int i = 0; i < bays; ++i) {
            if (x <= bay) {
                const float half = bay / 2, c = x - half;
                const float low = std::min(bed(s, 0), deck - thick - 0.5f);
                const float rise = std::min(half, deck - thick - low);
                const float spring = deck - thick - rise;
                return spring + rise * std::sqrt(std::max(0.0f, 1 - (c / half) * (c / half)));
            }
            x -= bay;
            if (x <= pier) return std::min(bed(s, 0), deck - thick) - 1.0f;
            x -= pier;
        }
        return deck - thick;
    };
    const float step = 0.6f;
    for (float s = -halfSpan; s < halfSpan - 1e-3f; s += step) {
        const float c = std::min(halfSpan, s + step);
        const float z0 = soffit(s), z1 = soffit(c);
        // Faces either side, from the soffit to the parapet top.
        b.quad(at(s, -W, z0), at(c, -W, z1), at(c, -W, deck + parapet), at(s, -W, deck + parapet), stone * 0.9f);
        b.quad(at(c, W, z1), at(s, W, z0), at(s, W, deck + parapet), at(c, W, deck + parapet), stone * 0.9f);
        // The underside of the arch.
        b.quad(at(c, -W, z1), at(s, -W, z0), at(s, W, z0), at(c, W, z1), dark);
    }
    // The level span's deck, parapets (inner faces and coping), and each end: a ramp down to the ground (the road is carried
    // on a causeway between retaining walls that taper to the parapets), or 3 m of deck into the bank if it needs none.
    block(-halfSpan, halfSpan, -W + 0.45f, W - 0.45f, deck - 0.2f, deck, road);
    for (float t : {-W, W - 0.45f}) {
        block(-halfSpan, halfSpan, t, t + 0.45f, deck - 0.2f, deck + parapet, stone);
        block(-halfSpan - 0.1f, halfSpan + 0.1f, t - 0.05f, t + 0.5f, deck + parapet, deck + parapet + 0.14f, coping);
    }
    for (float sgn : {-1.0f, 1.0f}) {
        const float ramp = sgn < 0 ? rampBehind : rampAhead;
        if (ramp <= 0) {
            const float a = sgn < 0 ? -halfSpan - 3 : halfSpan, c = sgn < 0 ? -halfSpan : halfSpan + 3;
            block(a, c, -W + 0.45f, W - 0.45f, deck - 0.2f, deck, road);
            for (float t : {-W, W - 0.45f}) {
                block(a, c, t, t + 0.45f, deck - 0.2f, deck + parapet, stone);
                block(a, c, t - 0.05f, t + 0.5f, deck + parapet, deck + parapet + 0.14f, coping);
            }
            block(a, c, -W, W, std::min(bed(a, 0), bed(c, 0)) - 1.0f, deck - 0.2f, stone * 0.95f);
            continue;
        }
        for (float s = 0; s < ramp - 1e-3f; s += 1.0f) {
            const float e = std::min(ramp, s + 1.0f);
            const float a = sgn * (halfSpan + s), c = sgn * (halfSpan + e);
            const float za = deckAt(a), zc = deckAt(c);
            // Fill under the roadway to the ground, and the walls either side of it.
            slope(std::min(a, c), std::max(a, c), -W + 0.45f, W - 0.45f, std::min(bed(a, 0), bed(c, 0)) - 1.0f, std::min(bed(a, 0), bed(c, 0)) - 1.0f,
                  sgn < 0 ? zc - 0.2f : za - 0.2f, sgn < 0 ? za - 0.2f : zc - 0.2f, stone * 0.95f);
            const float lo = std::min(a, c), hi = std::max(a, c);
            const float zlo = sgn < 0 ? zc : za, zhi = sgn < 0 ? za : zc;
            slope(lo, hi, -W + 0.45f, W - 0.45f, zlo - 0.2f, zhi - 0.2f, zlo, zhi, road);
            for (float t : {-W, W - 0.45f}) {
                const float floor = std::min(bed(lo, t), bed(hi, t)) - 0.8f;
                slope(lo, hi, t, t + 0.45f, floor, floor, zlo + parapet, zhi + parapet, stone);
                slope(lo, hi, t - 0.05f, t + 0.5f, zlo + parapet, zhi + parapet, zlo + parapet + 0.14f, zhi + parapet + 0.14f, coping);
            }
        }
    }
    // Cutwaters on the piers, pointing upstream and down.
    float x = -halfSpan + bay;
    for (int i = 1; i < bays; ++i, x += bay + pier) {
        const float low = std::min(bed(x + pier / 2, 0), deck - thick) - 1.0f, top = deck - thick - 0.6f;
        for (float sgn : {-1.0f, 1.0f}) {
            const V3 tip = at(x + pier / 2, sgn * (W + 1.4f), low), tipTop = at(x + pier / 2, sgn * (W + 1.4f), top);
            const V3 a0 = at(x, sgn * W, low), a1 = at(x, sgn * W, top), b0 = at(x + pier, sgn * W, low), b1 = at(x + pier, sgn * W, top);
            if (sgn > 0) {
                b.quad(a0, tip, tipTop, a1, dark);
                b.quad(tip, b0, b1, tipTop, dark * 0.9f);
                b.tri(a1, tipTop, b1, coping);
            } else {
                b.quad(tip, a0, a1, tipTop, dark);
                b.quad(b0, tip, tipTop, b1, dark * 0.9f);
                b.tri(tipTop, a1, b1, coping);
            }
        }
    }
    out.data.insert(out.data.end(), b.mesh.data.begin(), b.mesh.data.end());
}

}  // namespace meshes

}  // namespace illyria::game
