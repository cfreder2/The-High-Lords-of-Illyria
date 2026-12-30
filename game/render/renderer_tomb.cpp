// The tomb in the midst of every ruin, and the light that comes down on a ruin won (sim conquest_ruins.cpp).
// The tomb stands over the pit in the ruin's floor, on the kerb about it, its door at the top of the pit's stair and facing the
// ruin's own: a house of squared blocks laid in courses, under a gabled roof of slabs, all made here in code and dressed from the
// ruin's own picture. Its two leaves turn on their hinges. Metres, in the ruin's measure: its middle at the origin, its stair to
// the south, its floor 2.65 up.
#include <algorithm>
#include <cmath>

#include "renderer.h"

namespace illyria::game {

namespace {
constexpr float kRuinSize = 24.0f;  // (sim::Continent::Site::size of a ruin; a model is a unit across)
constexpr float kFloor = 2.62f, kFront = 0.42f, kBack = 6.95f, kSide = 3.3f, kThick = 0.72f, kEaves = 7.9f, kRidge = 9.35f;
constexpr float kDoorHalf = 1.65f, kDoorTop = 7.35f, kHingeY = 0.66f;

struct Vertex {
    float p[3];
    int8_t n[4];
    uint16_t uv[2];
};

struct Mason {
    std::vector<Vertex> verts;
    std::vector<uint16_t> index;
    V3 off;  // taken from every point (a leaf's hinge)
    uint32_t dice = 77;
    float die(float a, float b) {
        dice = dice * 1664525u + 1013904223u;
        return a + (b - a) * static_cast<float>(dice >> 16 & 0xFFFF) / 65535.0f;
    }
    // A block by its eight corners (bit 0: x, 1: y, 2: z), each side with a corner of the ruin's plain grey flag of its own.
    void hexa(const V3 (&c)[8]) {
        V3 mid;
        for (const V3& p : c) mid = mid + p * 0.125f;
        static constexpr int kFaces[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        const float u0 = die(-0.008f, 0.008f), v0 = die(-0.008f, 0.008f);
        for (const auto& f : kFaces) {
            V3 a = c[f[0]], b = c[f[1]], d = c[f[2]], e = c[f[3]];
            const V3 x = b - a, y = e - a;
            V3 n{x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x};
            const V3 out = (a + b + d + e) * 0.25f - mid;
            if (n.x * out.x + n.y * out.y + n.z * out.z < 0) std::swap(b, e), n = n * -1.0f;
            const float len = n.length();
            if (len < 1e-6f) continue;
            n = n * (127.0f / len);
            const uint16_t base = static_cast<uint16_t>(verts.size());
            int k = 0;
            for (const V3& p : {a, b, d, e}) {
                const float u = 0.385f + u0 + (k == 1 || k == 2 ? 0.007f : -0.007f), v = 0.350f + v0 + (k >= 2 ? 0.007f : -0.007f);
                verts.push_back({{(p.x - off.x) / kRuinSize, (p.y - off.y) / kRuinSize, (p.z - off.z) / kRuinSize},
                                 {static_cast<int8_t>(n.x), static_cast<int8_t>(n.y), static_cast<int8_t>(n.z), 0},
                                 {static_cast<uint16_t>(u * 65535), static_cast<uint16_t>(v * 65535)}});
                ++k;
            }
            for (int i : {0, 1, 2, 0, 2, 3}) index.push_back(static_cast<uint16_t>(base + i));
        }
    }
    void box(V3 lo, V3 hi) {
        const V3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}};
        hexa(c);
    }
    // A wall of blocks in courses, from a to b along x or y, `thick` deep about its line, broken joints, no two set quite alike.
    void wall(float ax, float ay, float bx, float by, float z0, float z1, float thick, float course = 0.62f) {
        const bool alongX = std::fabs(bx - ax) > std::fabs(by - ay);
        const float from = alongX ? std::min(ax, bx) : std::min(ay, by), to = alongX ? std::max(ax, bx) : std::max(ay, by), line = alongX ? ay : ax;
        const int rows = std::max(1, static_cast<int>(std::lround((z1 - z0) / course)));
        const float high = (z1 - z0) / static_cast<float>(rows);
        for (int r = 0; r < rows; ++r) {
            float at = from;
            bool first = true;
            while (at < to - 0.01f) {
                float len = first && r % 2 ? 0.55f : die(0.95f, 1.35f);
                if (to - at - len < 0.4f) len = to - at;
                const float gap = 0.012f, in = die(-0.035f, 0.02f), lo = z0 + static_cast<float>(r) * high;
                const float t = thick / 2 + in;
                if (alongX) box({at + gap, line - t, lo + gap}, {at + len - gap, line + t, lo + high - gap});
                else box({line - t, at + gap, lo + gap}, {line + t, at + len - gap, lo + high - gap});
                at += len, first = false;
            }
        }
        // (What shows between the joints: the heart of the wall, a little way in.)
        const float t = thick / 2 - 0.05f;
        if (alongX) box({from + 0.03f, line - t, z0}, {to - 0.03f, line + t, z1 - 0.03f});
        else box({line - t, from + 0.03f, z0}, {line + t, to - 0.03f, z1 - 0.03f});
    }
};
}  // namespace

void Renderer::makeTomb() {
    const auto give = [&](int part, const Mason& m) {
        static_assert(sizeof(Vertex) == 20);
        setModelMesh(tomb_[part], m.verts.data(), m.verts.size(), m.index.data(), m.index.size());
        tomb_[part].tex = ruinModel_.tex;
    };
    Mason h;
    const float t = kThick / 2;
    // Its walls. The front is two piers and what is over the door.
    h.wall(-kSide + t, kFront, -kSide + t, kBack, kFloor - 0.1f, kEaves, kThick);
    h.wall(kSide - t, kFront, kSide - t, kBack, kFloor - 0.1f, kEaves, kThick);
    h.wall(-kSide, kBack - t, kSide, kBack - t, kFloor - 0.1f, kEaves, kThick);
    h.wall(-kSide, kFront + t, -kDoorHalf - 0.05f, kFront + t, kFloor - 0.1f, kEaves, kThick);
    h.wall(kDoorHalf + 0.05f, kFront + t, kSide, kFront + t, kFloor - 0.1f, kEaves, kThick);
    // The door's frame, proud of the wall: two jambs that lean in a little, the lintel, and a course over it.
    for (const float s : {-1.0f, 1.0f}) {
        const float in = s * kDoorHalf, out = s * (kDoorHalf + 0.52f);
        const V3 c[8] = {{std::min(in, out), kFront - 0.24f, kFloor - 0.1f}, {std::max(in, out), kFront - 0.24f, kFloor - 0.1f}, {std::min(in, out), kFront + 0.1f, kFloor - 0.1f}, {std::max(in, out), kFront + 0.1f, kFloor - 0.1f},
                         {std::min(in, out) - s * 0.05f, kFront - 0.17f, kDoorTop}, {std::max(in, out) - s * 0.05f, kFront - 0.17f, kDoorTop}, {std::min(in, out) - s * 0.05f, kFront + 0.1f, kDoorTop}, {std::max(in, out) - s * 0.05f, kFront + 0.1f, kDoorTop}};
        h.hexa(c);
        // A pilaster at the corner, on a base, under a cap.
        const float a = s * (kSide - 0.55f), b = s * (kSide + 0.10f);
        h.box({std::min(a, b), kFront - 0.16f, kFloor - 0.1f}, {std::max(a, b), kFront + 0.4f, kEaves - 0.35f});
        h.box({std::min(a, b) - 0.10f, kFront - 0.28f, kFloor - 0.1f}, {std::max(a, b) + 0.10f, kFront + 0.4f, kFloor + 0.42f});
        h.box({std::min(a, b) - 0.12f, kFront - 0.30f, kEaves - 0.42f}, {std::max(a, b) + 0.12f, kFront + 0.4f, kEaves - 0.06f});
    }
    h.box({-kDoorHalf - 0.72f, kFront - 0.30f, kDoorTop}, {kDoorHalf + 0.72f, kFront + 0.75f, kEaves - 0.12f});
    h.box({-kSide - 0.22f, kFront - 0.36f, kEaves - 0.10f}, {kSide + 0.22f, kFront + 0.7f, kEaves + 0.16f});
    h.box({-kSide - 0.16f, kFront + 0.5f, kEaves - 0.08f}, {-kSide + 0.7f, kBack + 0.16f, kEaves + 0.12f});
    h.box({kSide - 0.7f, kFront + 0.5f, kEaves - 0.08f}, {kSide + 0.16f, kBack + 0.16f, kEaves + 0.12f});
    // A worn sill before it, and the gables.
    h.box({-kDoorHalf - 0.6f, kFront - 0.55f, kFloor - 0.15f}, {kDoorHalf + 0.6f, kFront + 0.7f, kFloor + 0.10f});
    constexpr int kSteps = 5;
    for (const float y : {kFront + 0.02f, kBack - 0.62f})
        for (int k = 0; k < kSteps; ++k) {
            const float lo = kEaves + 0.12f + (kRidge - kEaves) * static_cast<float>(k) / kSteps, hi = kEaves + 0.12f + (kRidge - kEaves) * static_cast<float>(k + 1) / kSteps;
            const float w0 = kSide * (1 - static_cast<float>(k) / kSteps), w1 = std::max(0.05f, kSide * (1 - static_cast<float>(k + 1) / kSteps));
            for (const float s : {-1.0f, 1.0f}) {
                const float g = 0.012f;
                const V3 c[8] = {{s > 0 ? g : -w0, y, lo + g}, {s > 0 ? w0 : -g, y, lo + g}, {s > 0 ? g : -w0, y + 0.6f, lo + g}, {s > 0 ? w0 : -g, y + 0.6f, lo + g},
                                 {s > 0 ? g : -w1, y, hi}, {s > 0 ? w1 : -g, y, hi}, {s > 0 ? g : -w1, y + 0.6f, hi}, {s > 0 ? w1 : -g, y + 0.6f, hi}};
                h.hexa(c);
            }
        }
    // The roof: slabs in rows, each lapping the one below; one has slipped.
    const float run = kSide + 0.42f, rise = kRidge - kEaves, slope = std::sqrt(run * run + rise * rise);
    for (const float s : {-1.0f, 1.0f})
        for (int row = 0; row < 4; ++row)
            for (int k = 0; k < 5; ++k) {
                const float y0 = kFront - 0.42f + static_cast<float>(k) * (kBack - kFront + 0.84f) / 5, y1 = y0 + (kBack - kFront + 0.84f) / 5;
                const float slip = s > 0 && row == 0 && k == 3 ? 0.34f : h.die(-0.03f, 0.03f);
                const float d0 = static_cast<float>(row) * slope / 4 - 0.10f - slip, d1 = static_cast<float>(row + 1) * slope / 4 + 0.10f - slip, thick = 0.17f, lift = 0.17f + h.die(0, 0.03f);
                const auto at = [&](float d, float y, float up) { return V3{s * (run * (1 - d / slope)), y, kEaves + 0.12f + rise * d / slope + up}; };
                const V3 c[8] = {at(d0, y0 + 0.012f, lift), at(d1, y0 + 0.012f, 0.03f), at(d0, y1 - 0.012f, lift), at(d1, y1 - 0.012f, 0.03f),
                                 at(d0, y0 + 0.012f, lift + thick), at(d1, y0 + 0.012f, 0.03f + thick), at(d0, y1 - 0.012f, lift + thick), at(d1, y1 - 0.012f, 0.03f + thick)};
                h.hexa(c);
            }
    h.box({-0.32f, kFront - 0.5f, kRidge + 0.10f}, {0.32f, kBack + 0.5f, kRidge + 0.42f});
    give(kTombHouse, h);

    // The leaves: a slab each, with a raised rim, two rails, a boss where the hand goes, all about the hinge.
    for (const bool left : {true, false}) {
        Mason m;
        const float s = left ? -1.0f : 1.0f;
        m.off = {s * kDoorHalf, kHingeY, 0};
        const auto slab = [&](float x0, float x1, float z0, float z1, float out) {
            m.box({s > 0 ? x0 : -x1, kHingeY - 0.13f - out, z0}, {s > 0 ? x1 : -x0, kHingeY + 0.13f + (out > 0 ? -0.02f : 0), z1});
        };
        const float lo = kFloor + 0.12f, hi = kDoorTop - 0.03f, w = kDoorHalf;
        slab(0.012f, w - 0.02f, lo, hi, 0);
        slab(0.012f, 0.24f, lo, hi, 0.07f), slab(w - 0.27f, w - 0.02f, lo, hi, 0.07f);
        slab(0.24f, w - 0.27f, lo, lo + 0.34f, 0.07f), slab(0.24f, w - 0.27f, hi - 0.34f, hi, 0.07f);
        slab(0.24f, w - 0.27f, lo + 2.1f, lo + 2.45f, 0.07f);
        slab(0.62f, 1.02f, lo + 3.2f, lo + 3.6f, 0.10f), slab(0.30f, 0.52f, lo + 2.12f, lo + 2.42f, 0.16f);
        give(left ? kTombLeft : kTombRight, m);
    }
    // What is seen through the door: the dark, a little way in.
    Mason d;
    d.box({-kDoorHalf - 0.5f, kFront + 0.95f, kFloor - 1.0f}, {kDoorHalf + 0.5f, kFront + 0.97f, kDoorTop + 0.3f});
    give(kTombDark, d);
}

void Renderer::setTombs(const std::vector<Tomb>& tombs, const std::vector<Beam>& beams) {
    layTombs(tombs);
    beams_.clear();
    for (const Beam& s : beams) beams_.insert(beams_.end(), {s.at.x, s.at.y, s.at.z, s.wide, s.leanX, s.leanY, s.strength, s.tall});
}

void Renderer::layTombs(const std::vector<Tomb>& tombs) {
    for (Model& m : tomb_) m.instances.clear();
    if (!tomb_[0].vao) return;
    for (size_t k = 0; k + 13 <= ruinModel_.instances.size(); k += 13) {
        const float* in = &ruinModel_.instances[k];
        const Tomb* open = nullptr;
        for (const Tomb& t : tombs)
            if (std::hypot(t.at.x - in[0], t.at.y - in[1]) < 6.0f) open = &t;
        const float turn = 2 * std::atan2(in[5], in[6]), c = std::cos(turn), s = std::sin(turn);
        const auto put = [&](int part, float x, float y, float yaw, float r, float g, float b) {
            const float row[13] = {in[0] + c * x - s * y, in[1] + s * x + c * y, in[2], 0, 0, std::sin(yaw / 2), std::cos(yaw / 2), in[7], in[8], in[9], r, g, b};
            tomb_[part].instances.insert(tomb_[part].instances.end(), row, row + 13);
        };
        put(kTombHouse, 0, 0, turn, in[10], in[11], in[12]);
        // (Outward: the left leaf turns against the sun, the right with it, till they stand back against the wall.)
        const float swing = open ? open->swing * 2.0f : 0.0f;
        put(kTombLeft, -kDoorHalf, kHingeY, turn - swing, in[10] * 0.72f, in[11] * 0.72f, in[12] * 0.74f);
        put(kTombRight, kDoorHalf, kHingeY, turn + swing, in[10] * 0.72f, in[11] * 0.72f, in[12] * 0.74f);
        put(kTombDark, 0, 0, turn, 5.0f, open ? open->ember : 0.0f, 0.0f);
    }
}

void Renderer::drawBeams(const Camera& camera, double timeSeconds, float gameSeconds) {
    if (beams_.empty()) return;
    if (!beamVao_) {
        glGenVertexArrays(1, &beamVao_);
        glGenBuffers(1, &beamVbo_);
        glBindVertexArray(beamVao_);
        glBindBuffer(GL_ARRAY_BUFFER, beamVbo_);
        for (GLuint i = 0; i < 2; ++i) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void*>(static_cast<intptr_t>(i * 16)));
            glVertexAttribDivisor(i, 1);
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, beamVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(beams_.size() * 4), beams_.data(), GL_DYNAMIC_DRAW);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);  // light on light, never past the light's own gold; the picture's alpha says how much (kGradeFs)
    glDepthMask(GL_FALSE);
    setCommon(beam_, camera, timeSeconds, gameSeconds);
    glBindVertexArray(beamVao_);
    part_ = Part::Effects;
    drawArrays(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(beams_.size() / 8));
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

}  // namespace illyria::game
