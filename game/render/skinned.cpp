#include "skinned.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "motion.h"

namespace illyria::game::skinned {

namespace {

constexpr float kTau = 6.28318531f;

struct Reader {
    const uint8_t* p;
    size_t left;
    bool ok = true;
    const uint8_t* take(size_t n) {
        if (n > left) {
            ok = false;
            return nullptr;
        }
        const uint8_t* at = p;
        p += n, left -= n;
        return at;
    }
    template <class T>
    T read() {
        T v{};
        if (const uint8_t* at = take(sizeof v)) std::memcpy(&v, at, sizeof v);
        return v;
    }
};

float fromHalf(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(static_cast<float>(m), -24) : std::ldexp(static_cast<float>(m + 1024), e - 25);
    return h & 0x8000 ? -v : v;
}

// What each part is made of, from the vertices: which there are, how thick at the cut, and where arrows may stand.
void study(Model& m) {
    if (m.cuts.empty()) return;
    for (size_t b = 0; b < m.cuts.size(); ++b) {
        m.parts |= bit(m.cuts[b].part);
        m.rootOf[m.cuts[b].part] = m.cuts[b].root;
    }
    int locks = 0;
    for (size_t i = 0; i + kVertexBytes <= m.lods[0].vertices.size(); i += kVertexBytes) {
        const uint8_t* v = &m.lods[0].vertices[i];
        m.styled = m.styled || (v[15] > 2 && v[15] < 8);
        m.skinned = m.skinned || v[15] == 8;
        if (v[15] != 1) continue;
        float p[3];
        std::memcpy(p, v, sizeof p);
        ++locks;
        for (int k = 0; k < 3; ++k) m.hairMid[k] += (p[k] - m.hairMid[k]) / static_cast<float>(locks);
    }
    const Lod& l = m.lods.back();
    const size_t n = l.vertices.size() / kVertexBytes, every = std::max<size_t>(1, n / 400);
    float sum[kParts] = {};
    int count[kParts] = {};
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* v = &l.vertices[i * kVertexBytes];
        float p[3];
        std::memcpy(p, v, sizeof p);
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (v[24 + k] > v[24 + best]) best = k;
        const int part = m.cuts[v[20 + best]].part;
        for (int k = 0; k < 4; ++k) {
            const int other = m.cuts[v[20 + k]].part;
            if (v[24 + k] < 50 || other == part) continue;
            const int cut = hangsFrom(m, other) == part ? other : hangsFrom(m, part) == other ? part : -1;
            if (cut < 0) continue;
            const float* j = m.cuts[m.rootOf[cut]].joint;
            sum[cut] += std::sqrt((p[0] - j[0]) * (p[0] - j[0]) + (p[1] - j[1]) * (p[1] - j[1]) + (p[2] - j[2]) * (p[2] - j[2]));
            ++count[cut];
        }
        if (i % every == 0 && v[15] < 2) {  // (not on a beard or a cap, which he may not wear)
            Skin s;
            for (int k = 0; k < 3; ++k) s.at[k] = p[k], s.normal[k] = static_cast<float>(static_cast<int8_t>(v[12 + k])) / 127.0f;
            s.bone = v[20 + best], s.part = static_cast<uint8_t>(part);
            m.skin.push_back(s);
        }
    }
    // How his trunk bends: a man on his two feet, by how high each of its bones is between his hips and his ribs.
    const uint32_t man = bit(kHead) | bit(kThighL) | bit(kThighR) | bit(kUpperArmL) | bit(kUpperArmR);
    if ((m.parts & man) == man && !(m.parts & bit(kMount))) {
        const float hip = m.cuts[m.rootOf[kThighL]].joint[2], neck = m.cuts[m.rootOf[kHead]].joint[2];
        if (neck - hip > 0.3f * m.height) {
            std::vector<float> z(m.cuts.size(), 0), w(m.cuts.size(), 0);
            for (size_t i = 0; i < n; ++i) {
                const uint8_t* v = &l.vertices[i * kVertexBytes];
                float p[3];
                std::memcpy(p, v, sizeof p);
                for (int k = 0; k < 4; ++k) z[v[20 + k]] += p[2] * v[24 + k], w[v[20 + k]] += v[24 + k];
            }
            m.above.assign(m.cuts.size(), 1.0f);
            for (size_t b = 0; b < m.cuts.size(); ++b) {
                const int part = m.cuts[b].part;
                if (part == kThighL || part == kThighR || part == kShinL || part == kShinR) m.above[b] = 0;
                if (part != kTrunk) continue;
                const float t = std::clamp(((w[b] > 0 ? z[b] / w[b] : hip) - hip) / (0.55f * (neck - hip)), 0.0f, 1.0f);
                m.above[b] = t * t * (3 - 2 * t);
            }
        }
    }
    // His hands and feet. (Every man has the same bones in the same order, less those that carry nothing: from the elbow a forearm, a
    // hand and its fingers; from the knee a shin, a foot and its toes. A beast has others, and a man seen only from afar has no hands.)
    m.handed = !m.above.empty();
    m.mate.assign(static_cast<size_t>(m.bones), -1);
    std::vector<float> middle(static_cast<size_t>(m.bones) * 4, 0.0f);
    const std::vector<uint8_t>& all = m.lods[0].vertices;
    for (size_t i = 0; m.handed && i + kVertexBytes <= all.size(); i += kVertexBytes) {
        const uint8_t* v = &all[i];
        float p[3];
        std::memcpy(p, v, sizeof p);
        for (int k = 0; k < 4; ++k) {
            float* to = &middle[size_t{v[20 + k]} * 4];
            for (int j = 0; j < 3; ++j) to[j] += p[j] * v[24 + k];
            to[3] += v[24 + k];
        }
    }
    for (int s = 0; s < 2 && m.handed; ++s) {
        const int part = s ? kForearmL : kForearmR, fore = m.rootOf[part], hand = fore + 1, shin = m.rootOf[s ? kShinL : kShinR];
        int last = hand;
        while (last + 1 < m.bones && m.cuts[static_cast<size_t>(last) + 1].part == part) ++last;
        m.handed = last - hand >= 12 && shin + 2 < m.bones && m.cuts[static_cast<size_t>(shin) + 2].part == m.cuts[static_cast<size_t>(shin)].part;
        if (!m.handed) break;
        Model::Limb& l = m.limbs[s];
        l.fingersTo = last;
        // Where one bone goes into the next: the skin both of them carry.
        const auto seam = [&](int a, int b, float* out) {
            float weight = 0, sumOf[3] = {};
            for (size_t i = 0; i + kVertexBytes <= all.size(); i += kVertexBytes) {
                const uint8_t* v = &all[i];
                float wa = 0, wb = 0, p[3];
                for (int k = 0; k < 4; ++k) wa += v[20 + k] == a ? v[24 + k] : 0.0f, wb += v[20 + k] == b ? v[24 + k] : 0.0f;
                if (wa * wb <= 0) continue;
                std::memcpy(p, v, sizeof p);
                for (int k = 0; k < 3; ++k) sumOf[k] += p[k] * wa * wb;
                weight += wa * wb;
            }
            for (int k = 0; k < 3; ++k) out[k] = weight > 0 ? sumOf[k] / weight : 0;
            return weight > 0;
        };
        float palm[3], tips[3] = {}, weight = 0;
        for (int k = 0; k < 3; ++k) palm[k] = middle[static_cast<size_t>(hand) * 4 + k] / std::max(middle[static_cast<size_t>(hand) * 4 + 3], 1.0f);
        for (int b = hand + 1; b <= last; ++b) {
            const float* at = &middle[static_cast<size_t>(b) * 4];
            for (int k = 0; k < 3; ++k) tips[k] += at[k];
            weight += at[3];
        }
        m.handed = weight > 0 && seam(fore, hand, l.wrist) && seam(shin, shin + 1, l.ankle);
        if (!m.handed) break;
        // His arms hang at his sides, his thumbs before him: a shaft goes through his fist fore and aft, in the palm, under the roots of his fingers.
        float f = 0, x = 0;
        for (int k = 0; k < 3; ++k) tips[k] /= weight, l.fingers[k] = tips[k] - l.wrist[k], f += l.fingers[k] * l.fingers[k];
        f = std::sqrt(f);
        for (int k = 0; k < 3; ++k) l.fingers[k] /= std::max(f, 1e-5f), l.along[k] = (k == 0 ? 1.0f : 0.0f) - l.fingers[0] * l.fingers[k], x += l.along[k] * l.along[k];
        for (int k = 0; k < 3; ++k) l.along[k] /= std::sqrt(std::max(x, 1e-5f));
        const float* a = l.along, *g = l.fingers;
        const float in[3] = {a[1] * g[2] - a[2] * g[1], a[2] * g[0] - a[0] * g[2], a[0] * g[1] - a[1] * g[0]};
        const float toward = in[1] * (s == 0 ? 1.0f : -1.0f) > 0 ? 1.0f : -1.0f;
        for (int k = 0; k < 3; ++k) l.grip[k] = 0.4f * palm[k] + 0.6f * tips[k] + toward * in[k] * 0.16f * f;
        // Each of his left fingers' bones, and the one of his right it answers to.
        if (s == 1)
            for (int b = hand + 1; b <= last; ++b) {
                float least = 1e9f;
                for (int r = m.rootOf[kForearmR] + 2; r <= m.limbs[0].fingersTo; ++r) {
                    const float* p = &middle[static_cast<size_t>(b) * 4], *q = &middle[static_cast<size_t>(r) * 4];
                    if (p[3] <= 0 || q[3] <= 0) continue;
                    const float dx = p[0] / p[3] - q[0] / q[3], dy = p[1] / p[3] + q[1] / q[3], dz = p[2] / p[3] - q[2] / q[3], d = dx * dx + dy * dy + dz * dz;
                    if (d < least) least = d, m.mate[static_cast<size_t>(b)] = r;
                }
            }
    }
    for (int k = 0; k < kParts; ++k) m.girth[k] = std::min(count[k] ? sum[k] / static_cast<float>(count[k]) : 0.04f * m.height, 0.12f * m.height);
}

bool read(Reader& r, Model& out) {
    const uint8_t* magic = r.take(4);
    if (!magic || std::memcmp(magic, "ISKN", 4) != 0) return false;
    const uint32_t version = r.read<uint32_t>();  // 2: with each clip's stride; 3: and after the poses, each bone's part; 4: and when each clip's blow lands
    if (version < 1 || version > 4) return false;
    const uint32_t bones = r.read<uint32_t>(), poses = r.read<uint32_t>(), clips = r.read<uint32_t>(), lods = r.read<uint32_t>();
    out.height = r.read<float>();
    if (!r.ok || bones < 1 || bones > kMaxBones || poses < 1 || poses > 20000 || clips < 1 || clips > 64 || lods < 1 || lods > 8 || !(out.height > 0)) return false;
    out.bones = static_cast<int>(bones);
    for (uint32_t i = 0; i < clips; ++i) {
        const uint8_t* name = r.take(16);
        const uint32_t first = r.read<uint32_t>(), n = r.read<uint32_t>();
        Clip c;
        c.seconds = r.read<float>();
        c.loop = r.read<uint32_t>() != 0;
        if (version >= 2) c.stride = r.read<float>();
        if (version >= 4) c.lands = r.read<float>();
        if (!r.ok || n < 1 || n > poses || first > poses - n || !(c.seconds > 0) || !(c.stride >= 0) || !(c.lands <= c.seconds)) return false;
        c.name.assign(reinterpret_cast<const char*>(name), strnlen(reinterpret_cast<const char*>(name), 16));
        c.first = static_cast<int>(first), c.poses = static_cast<int>(n);
        out.clips.push_back(std::move(c));
    }
    std::vector<std::pair<uint32_t, uint32_t>> sizes;
    for (uint32_t i = 0; i < lods; ++i) {
        const uint32_t v = r.read<uint32_t>(), n = r.read<uint32_t>();
        if (!r.ok || v < 3 || v > 65535 || n < 3 || n % 3 || n > 3000000) return false;
        sizes.push_back({v, n});
    }
    for (const auto& [v, n] : sizes) {
        Lod l;
        const uint8_t* vd = r.take(static_cast<size_t>(v) * kVertexBytes);
        const uint8_t* id = r.take(static_cast<size_t>(n) * 2);
        if (n % 2) r.take(2);
        if (!r.ok) return false;
        l.vertices.assign(vd, vd + static_cast<size_t>(v) * kVertexBytes);
        l.indices.resize(n);
        std::memcpy(l.indices.data(), id, static_cast<size_t>(n) * 2);
        for (uint16_t k : l.indices)
            if (k >= v) return false;
        for (uint32_t k = 0; k < v; ++k)
            for (int b = 0; b < 4; ++b)
                if (l.vertices[static_cast<size_t>(k) * kVertexBytes + 20 + b] >= bones) return false;
        out.lods.push_back(std::move(l));
    }
    const size_t floats = static_cast<size_t>(poses) * bones * kPoseFloats;
    const uint8_t* pd = r.take(floats * 2);
    if (!r.ok) return false;
    if (version >= 3) {
        for (uint32_t i = 0; i < bones; ++i) {
            Cut c;
            c.part = r.read<uint8_t>(), c.root = r.read<uint8_t>();
            r.read<uint16_t>();
            for (float& f : c.joint) f = r.read<float>();
            if (!r.ok || c.part >= kParts || c.root >= bones || !(std::fabs(c.joint[0]) + std::fabs(c.joint[1]) + std::fabs(c.joint[2]) < 1000.0f)) return false;
            out.cuts.push_back(c);
        }
    }
    if (r.left != 0) return false;
    out.poses.resize(floats);
    for (size_t i = 0; i < floats; ++i) {
        uint16_t h;
        std::memcpy(&h, pd + i * 2, 2);
        out.poses[i] = fromHalf(h);
    }
    return true;
}

}  // namespace

static void findGrip(Model& m);

static void findStands(Model& m) {
    const int idle = m.find("idle");
    for (size_t i = 0; i < m.clips.size(); ++i) {
        Clip& c = m.clips[i];
        const bool stand = c.name.starts_with("stand"), fidget = c.name.starts_with("fidget");
        c.standing = stand || fidget || static_cast<int>(i) == idle;
        if (stand) m.stands.push_back(static_cast<int>(i));
        if (fidget) m.fidgets.push_back(static_cast<int>(i));
    }
    // An idle his fidgets begin from is no guard but one more way to stand (the archers').
    if (idle < 0 || m.fidgets.empty()) return;
    const size_t n = static_cast<size_t>(m.bones) * kPoseFloats;
    const float *a = &m.poses[static_cast<size_t>(m.clips[static_cast<size_t>(idle)].first) * n], *b = &m.poses[static_cast<size_t>(m.clips[static_cast<size_t>(m.fidgets[0])].first) * n];
    float most = 0;
    for (size_t i = 3; i < n; i += 4) most = std::max(most, std::fabs(a[i] - b[i]));
    if (most < 0.06f * m.height) m.stands.push_back(idle);
}

bool parse(const uint8_t* data, size_t bytes, Model& out) {
    out = Model{};
    Reader r{data, data ? bytes : 0};
    if (read(r, out)) {
        study(out);
        findGrip(out);
        findStands(out);
        return true;
    }
    out = Model{};
    return false;
}

int Model::find(std::string_view name) const {
    for (int k = 0; k < 8 && !name.empty(); ++k, name = motion::fallbackOf(name))
        for (size_t i = 0; i < clips.size(); ++i)
            if (clips[i].name == name) return static_cast<int>(i);
    return -1;
}

void Model::sample(int clip, float at, float* out) const {
    const Clip& c = clips[static_cast<size_t>(clip)];
    const float through = std::isfinite(at) ? at / c.seconds : 1.0f;
    float f;
    int a, b;
    if (c.loop) {
        f = (through - std::floor(through)) * static_cast<float>(c.poses);
        a = std::min(static_cast<int>(f), c.poses - 1);
        b = (a + 1) % c.poses;
    } else {
        f = std::clamp(through, 0.0f, 1.0f) * static_cast<float>(c.poses - 1);
        a = std::min(static_cast<int>(f), c.poses - 1);
        b = std::min(a + 1, c.poses - 1);
    }
    const float t = f - static_cast<float>(a);
    const size_t n = static_cast<size_t>(bones) * kPoseFloats;
    const float* pa = &poses[static_cast<size_t>(c.first + a) * n];
    const float* pb = &poses[static_cast<size_t>(c.first + b) * n];
    for (size_t i = 0; i < n; ++i) out[i] = pa[i] + (pb[i] - pa[i]) * t;
}

int hangsFrom(const Model& m, int part) {
    const bool mounted = (m.parts & bit(kMount)) != 0;
    switch (part) {
        case kHead: case kUpperArmL: case kUpperArmR: case kThighL: case kThighR: case kTail: return kTrunk;
        case kWingL: case kWingR: return mounted ? kMount : kTrunk;
        case kForearmL: case kForearmR: case kShinL: case kShinR: return part - 1;
        case kMountHead: return kMount;
        case kTrunk: case kMount: case kWeapon: case kShield: return -1;
        default: return (part - kMountLegs) % 2 ? part - 1 : mounted ? kMount : kTrunk;
    }
}

uint32_t limb(const Model& m, int part) {
    uint32_t out = bit(part);
    for (int p = 0; p < kParts; ++p)
        for (int up = p, k = 0; up >= 0 && k < 4; up = hangsFrom(m, up), ++k)
            if (up == part) out |= bit(p);
    return out & m.parts;
}

namespace {
struct P3 {
    float x[3];
};
P3 posed(const float* pose, int bone, const float* p) {
    const float* b = pose + bone * kPoseFloats;
    P3 out;
    for (int k = 0; k < 3; ++k) out.x[k] = b[k * 4] * p[0] + b[k * 4 + 1] * p[1] + b[k * 4 + 2] * p[2] + b[k * 4 + 3];
    return out;
}
// The outermost part, going up from `p`, that is not kept.
int topGone(const Model& m, uint32_t keep, int p) {
    for (int up = hangsFrom(m, p); up >= 0 && !(keep & bit(up)); up = hangsFrom(m, up)) p = up;
    return p;
}
}  // namespace

// Whether his left arm is free of what his right hand holds: over a walk, a hand on the same haft keeps its place by it.
static void findGrip(Model& m) {
    const uint32_t need = bit(kForearmL) | bit(kUpperArmL);
    const int walk = m.find("walk");
    if (m.above.empty() || (m.parts & need) != need || walk < 0) return;
    if (!(m.parts & bit(kWeapon))) {
        m.looseLeft = true;
        return;
    }
    const Clip& c = m.clips[static_cast<size_t>(walk)];
    const size_t n = static_cast<size_t>(m.bones) * kPoseFloats;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < c.poses; ++i) {
        const float* pose = &m.poses[static_cast<size_t>(c.first + i) * n];
        const P3 elbow = posed(pose, m.rootOf[kForearmL], m.cuts[m.rootOf[kForearmL]].joint);
        const float* w = pose + m.rootOf[kWeapon] * kPoseFloats;
        for (int a = 0; a < 3; ++a) {
            float d = 0;  // along the weapon's own axis a
            for (int k = 0; k < 3; ++k) d += w[k * 4 + a] * (elbow.x[k] - w[k * 4 + 3]);
            lo[a] = std::min(lo[a], d), hi[a] = std::max(hi[a], d);
        }
    }
    float moves = 0;
    for (int a = 0; a < 3; ++a) moves += (hi[a] - lo[a]) * (hi[a] - lo[a]);
    m.looseLeft = std::sqrt(moves) > 0.045f * m.height;
}

void carve(const Model& m, uint32_t keep, float* pose) {
    if (m.cuts.empty() || (m.parts & ~keep) == 0) return;
    P3 to[kParts] = {};
    for (int p = 0; p < kParts; ++p) {
        if (!(m.parts & bit(p)) || (keep & bit(p))) continue;
        const int top = topGone(m, keep, p);
        int at = top;
        if (hangsFrom(m, top) < 0)  // it hangs from nothing kept: to the cut of whatever kept part hung from it
            for (int k = 0; k < kParts; ++k)
                if ((m.parts & keep & bit(k)) && hangsFrom(m, k) >= 0 && !(keep & bit(hangsFrom(m, k))) && topGone(m, keep, hangsFrom(m, k)) == top) at = k;
        const int root = m.rootOf[at];
        to[p] = posed(pose, root, m.cuts[root].joint);
    }
    for (int b = 0; b < m.bones; ++b) {
        const int p = m.cuts[b].part;
        if (keep & bit(p)) continue;
        float* r = pose + b * kPoseFloats;
        for (int k = 0; k < 3; ++k) r[k * 4] = r[k * 4 + 1] = r[k * 4 + 2] = 0, r[k * 4 + 3] = to[p].x[k];
    }
}

Piece measure(const Model& m, uint32_t parts) {
    Piece out;
    if (m.cuts.empty() || m.lods.empty()) return out;
    const Lod& l = m.lods[m.lods.size() > 1 ? 1 : 0];  // (the coarsest has next to nothing of a small head or a hand)
    std::vector<P3> pts;
    for (size_t i = 0; i + kVertexBytes <= l.vertices.size(); i += kVertexBytes) {
        const uint8_t* v = &l.vertices[i];
        int in = 0;
        for (int k = 0; k < 4; ++k)
            if (parts & bit(m.cuts[v[20 + k]].part)) in += v[24 + k];
        if (in < 128) continue;
        P3 p;
        std::memcpy(p.x, v, sizeof p.x);
        pts.push_back(p);
    }
    out.vertices = static_cast<int>(pts.size());
    if (pts.size() < 3) return out;
    double mean[3] = {}, c[3][3] = {};
    for (const P3& p : pts)
        for (int k = 0; k < 3; ++k) mean[k] += p.x[k] / static_cast<double>(pts.size());
    for (const P3& p : pts)
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) c[i][j] += (p.x[i] - mean[i]) * (p.x[j] - mean[j]);
    // Its axes: Jacobi's turns, until nothing is left off the diagonal.
    double v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int sweep = 0; sweep < 24; ++sweep)
        for (int i = 0; i < 2; ++i)
            for (int j = i + 1; j < 3; ++j) {
                if (std::fabs(c[i][j]) < 1e-12) continue;
                const double a = 0.5 * std::atan2(2 * c[i][j], c[i][i] - c[j][j]), co = std::cos(a), si = std::sin(a);
                for (int k = 0; k < 3; ++k) {
                    const double x = c[i][k], y = c[j][k];
                    c[i][k] = co * x + si * y, c[j][k] = -si * x + co * y;
                }
                for (int k = 0; k < 3; ++k) {
                    const double x = c[k][i], y = c[k][j];
                    c[k][i] = co * x + si * y, c[k][j] = -si * x + co * y;
                    const double p = v[k][i], q = v[k][j];
                    v[k][i] = co * p + si * q, v[k][j] = -si * p + co * q;
                }
            }
    int order[3] = {0, 1, 2};
    std::sort(order, order + 3, [&](int a, int b) { return c[a][a] > c[b][b]; });
    for (int a = 0; a < 2; ++a)
        for (int k = 0; k < 3; ++k) out.axes[a][k] = static_cast<float>(v[k][order[a]]);
    const auto& x = out.axes;  // the third is their cross, so that it is a turn and no mirror
    out.axes[2][0] = x[0][1] * x[1][2] - x[0][2] * x[1][1];
    out.axes[2][1] = x[0][2] * x[1][0] - x[0][0] * x[1][2];
    out.axes[2][2] = x[0][0] * x[1][1] - x[0][1] * x[1][0];
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (const P3& p : pts)
        for (int a = 0; a < 3; ++a) {
            const float d = p.x[0] * x[a][0] + p.x[1] * x[a][1] + p.x[2] * x[a][2];
            lo[a] = std::min(lo[a], d), hi[a] = std::max(hi[a], d);
        }
    for (int a = 0; a < 3; ++a) {
        out.half[a] = (hi[a] - lo[a]) / 2;
        for (int k = 0; k < 3; ++k) out.centre[k] += x[a][k] * (hi[a] + lo[a]) / 2;
    }
    return out;
}

void piecePose(const Model& m, const Piece& piece, uint32_t parts, const float r[3][3], float* pose) {
    float one[kPoseFloats];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) one[i * 4 + j] = r[i][j];
        one[i * 4 + 3] = -(r[i][0] * piece.centre[0] + r[i][1] * piece.centre[1] + r[i][2] * piece.centre[2]);
    }
    for (int b = 0; b < m.bones; ++b) std::memcpy(pose + b * kPoseFloats, one, sizeof one);
    carve(m, parts, pose);
}

uint32_t severed(const Model& m, int kind, uint32_t pick) {
    if (m.cuts.empty()) return 0;
    const int side = static_cast<int>(pick & 1), low = (pick >> 1) % 5 < 2 ? 1 : 0;  // at the elbow or the knee two times in five
    if (kind == 2) {
        if (m.parts & bit(kHead)) return limb(m, kHead);
        kind = 1;  // (a spider's head is in its trunk: a leg goes)
    }
    int part = (kind == 0 ? kUpperArmL : kThighL) + side * 2 + low;
    // Under a rider it is as often his horse's leg.
    if (kind == 1 && (m.parts & bit(kMount)) && (pick >> 4) % 2) part = kMountLegs + static_cast<int>((pick >> 5) % 4) * 2 + low;
    if (!(m.parts & bit(part)) && low) --part;
    return m.parts & bit(part) ? limb(m, part) : 0;
}

void advance(Memory& m, const Model& model, int clip, float at, float yaw, float dt) {
    if (!m.seen) {
        m = Memory{};
        m.seen = true;
        m.clip = clip, m.at = at, m.yaw = yaw;
        return;
    }
    dt = std::max(dt, 0.0f);
    // Another clip, or the same stroke begun again: out of the pose he was in.
    const bool again = clip == m.clip && !model.clips[static_cast<size_t>(clip)].loop && at < m.at - 0.05f;
    if (clip != m.clip || again) {
        m.from = m.clip, m.fromAt = m.at, m.since = 0;
        m.fade = m.from >= 0 && model.clips[static_cast<size_t>(m.from)].standing && model.clips[static_cast<size_t>(clip)].standing ? kShift : kFade;
        m.clip = clip;
    } else if (m.from >= 0) {
        m.since += dt;
    }
    // A stroke or a fall already so far gone (it began unseen, or the battle is held) is not begun again.
    if (m.from >= 0 && !model.clips[static_cast<size_t>(clip)].loop) m.since = std::max(m.since, at);
    if (m.since >= m.fade) m.from = -1;
    m.at = at;
    float d = std::remainder(yaw - m.yaw, kTau);
    m.yaw = std::remainder(m.yaw + d * (1.0f - std::exp(-dt / kTurn)), kTau);
}

void pose(const Model& model, const Memory& m, float* out, std::vector<float>& scratch) {
    model.sample(m.clip, m.at, out);
    if (m.from < 0) return;
    const size_t n = static_cast<size_t>(model.bones) * kPoseFloats;
    scratch.resize(n);
    model.sample(m.from, m.fromAt, scratch.data());
    const float t = std::clamp(m.since / std::max(m.fade, 0.01f), 0.0f, 1.0f), w = 1.0f - t * t * (3.0f - 2.0f * t);
    for (size_t i = 0; i < n; ++i) out[i] += (scratch[i] - out[i]) * w;
}

Manner mannerOf(uint32_t id) {
    // A throw of the dice for each habit, most men near the middle of it: -1 .. 1.
    uint32_t salt = 0;
    const auto dice = [&] {
        uint32_t h = (id + 1) * 2654435761u ^ (++salt * 0x9E3779B1u);
        h ^= h >> 15, h *= 0x85EBCA6Bu, h ^= h >> 13, h *= 0xC2B2AE35u, h ^= h >> 16;
        return static_cast<float>(h & 0xFFFF) / 65535.0f + static_cast<float>(h >> 16) / 65535.0f - 1.0f;
    };
    Manner m;
    m.size = 1 + 0.065f * dice();
    m.lean = 1.5f + 5.5f * dice(), m.side = 2.2f * dice();
    m.sway = 1.2f + 3.0f * dice(), m.swagger = 1.5f + 5.0f * dice();
    m.nod = 2 + 8 * dice(), m.tilt = 5 * dice(), m.looks = 9 + 9 * dice();
    m.toes = 3 + 7 * dice();
    m.swing = 2 + 12 * dice(), m.splay = 3 + 5 * dice();
    m.uneven = 0.07f * dice();
    m.phase = 0.5f + 0.5f * dice();
    // (Those two were thrown about the middle; a stride may begin anywhere.)
    m.phase = m.phase * 7 - std::floor(m.phase * 7);
    m.turn = 13 * dice();
    return m;
}

Stance standing(const Model& m, uint32_t id, float now, bool wary) {
    const auto dice = [id](uint32_t salt) {
        uint32_t h = (id + 1) * 2654435761u ^ (salt + 1) * 0x9E3779B1u;
        h ^= h >> 15, h *= 0x85EBCA6Bu, h ^= h >> 13, h *= 0xC2B2AE35u, h ^= h >> 16;
        return h;
    };
    const auto share = [](uint32_t h) { return static_cast<float>(h & 0xFFFF) / 65536.0f; };
    // A loop at his own pace, begun at his own place in it.
    const float pace = 0.88f + 0.26f * share(dice(0)), begun = share(dice(1));
    const auto loop = [&](int clip) {
        const float s = m.clips[static_cast<size_t>(clip)].seconds, t = now * pace / s + begun;
        return Stance{clip, (t - std::floor(t)) * s};
    };
    const int idle = m.find("idle");
    if (idle < 0) return {};
    if (wary || m.stands.empty()) return loop(idle);
    // His time goes by in spells of his own length, each a stand and, two times in three, a fidget at the end of it.
    const float spell = 9 + 9 * share(dice(2)), t = std::max(now, 0.0f) / spell + share(dice(3));
    const uint32_t k = static_cast<uint32_t>(t), what = dice(16 + k);
    if (!m.fidgets.empty() && what % 3 != 0) {
        const int f = m.fidgets[(what >> 8) % m.fidgets.size()];
        if (const float left = (1 - (t - static_cast<float>(k))) * spell, s = m.clips[static_cast<size_t>(f)].seconds; left < s) return {f, s - left};
    }
    return loop(m.stands[(what >> 20) % m.stands.size()]);
}

float limping(float share, float uneven) { return share + uneven * std::sin(kTau * share) / kTau; }

namespace {
struct Turn {
    float r[3][3];
};
// Leaning forward (toward +x), then over to his left (+y), then round to his left.
Turn turned(float forward, float left, float round) {
    constexpr float kDeg = kTau / 360;
    const float cp = std::cos(forward * kDeg), sp = std::sin(forward * kDeg), cr = std::cos(-left * kDeg), sr = std::sin(-left * kDeg);
    const float cy = std::cos(round * kDeg), sy = std::sin(round * kDeg);
    // Rz(round) Rx(-left) Ry(forward)
    const float a[3][3] = {{cp, 0, sp}, {sr * sp, cr, -sr * cp}, {-cr * sp, sr, cr * cp}};
    Turn t;
    for (int k = 0; k < 3; ++k) t.r[0][k] = cy * a[0][k] - sy * a[1][k], t.r[1][k] = sy * a[0][k] + cy * a[1][k], t.r[2][k] = a[2][k];
    return t;
}
void about(float* bone, const Turn& t, const P3& at) {
    float in[kPoseFloats];
    std::memcpy(in, bone, sizeof in);
    for (int k = 0; k < 3; ++k) in[k * 4 + 3] -= at.x[k];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 4; ++j) bone[i * 4 + j] = t.r[i][0] * in[j] + t.r[i][1] * in[4 + j] + t.r[i][2] * in[8 + j];
        bone[i * 4 + 3] += at.x[i];
    }
}
}  // namespace

void carry(const Model& m, const Manner& own, const Bearing& b, float* pose) {
    if (!m.above.empty() && b.stirring > 0) {
        const float s = b.stirring, step = b.beat >= 0 ? s * b.going : 0.0f, still = b.beat >= 0 ? 1 - b.going : 1.0f, beat = kTau * std::max(b.beat, 0.0f);
        const auto joint = [&](int part) { return posed(pose, m.rootOf[part], m.cuts[m.rootOf[part]].joint); };
        const auto limbTurn = [&](uint32_t parts, const Turn& t, const P3& at) {
            for (int k = 0; k < m.bones; ++k)
                if (parts & bit(m.cuts[k].part)) about(pose + k * kPoseFloats, t, at);
        };
        const P3 l = joint(kThighL), r = joint(kThighR);
        // His feet turned out, each leg from the hip.
        limbTurn(limb(m, kThighL), turned(0, 0, own.toes * s), l);
        limbTurn(limb(m, kThighR), turned(0, 0, -own.toes * s), r);
        // A free arm (and the shield on it) from the shoulder: back as the right goes forward.
        if (m.looseLeft)
            limbTurn(limb(m, kUpperArmL) | (m.parts & bit(kShield)), turned(own.swing * std::cos(beat) * step, own.splay * (s - s * still), 0), joint(kUpperArmL));
        // His head on its neck.
        // (Going, his eyes are on his way, up or down as he likes. Standing, his head is up: he looks at one thing a while, then at another.)
        const float slow = std::sin(b.now * (0.31f + 0.11f * own.phase) + 40 * own.phase), slower = std::sin(b.now * 0.13f + 17 * own.phase);
        const float gaze = std::min(8 + 1.3f * std::fabs(own.looks), 26.0f) * std::tanh(3 * slow + 1.2f * slower) * (0.7f + 0.3f * slower);
        const float look = own.looks * slow * slower * (1 - still) + gaze * still;
        limbTurn(limb(m, kHead), turned((own.nod * (1 - still) + (0.25f * own.nod - 1.5f) * still + 9 * b.blown + 6 * b.hurt) * s, own.tilt * s, look * s), joint(kHead));
        // All of him from the hips up. The hurt drop onto one foot; the blown hang over their knees and heave.
        P3 hips;
        for (int k = 0; k < 3; ++k) hips.x[k] = 0.5f * (l.x[k] + r.x[k]);
        const float heave = b.blown * 1.8f * std::sin(b.now * 7.5f + 40 * own.phase);
        const float forward = (own.lean + 9 * b.blown + 7 * b.hurt + heave) * s;
        const float over = own.side * s + (own.sway + 5 * b.hurt) * std::sin(beat) * step;
        const float round = own.swagger * std::cos(beat) * step;
        for (int k = 0; k < m.bones; ++k)
            if (const float w = m.above[static_cast<size_t>(k)]; w > 0) about(pose + k * kPoseFloats, turned(forward * w, over * w, round * w), hips);
    }
    for (int k = 0, n = m.bones * kPoseFloats; k < n; ++k) pose[k] *= own.size;
}

namespace {
P3 operator+(const P3& a, const P3& b) { return {{a.x[0] + b.x[0], a.x[1] + b.x[1], a.x[2] + b.x[2]}}; }
P3 operator-(const P3& a, const P3& b) { return {{a.x[0] - b.x[0], a.x[1] - b.x[1], a.x[2] - b.x[2]}}; }
P3 operator*(const P3& a, float s) { return {{a.x[0] * s, a.x[1] * s, a.x[2] * s}}; }
float dot(const P3& a, const P3& b) { return a.x[0] * b.x[0] + a.x[1] * b.x[1] + a.x[2] * b.x[2]; }
P3 cross(const P3& a, const P3& b) { return {{a.x[1] * b.x[2] - a.x[2] * b.x[1], a.x[2] * b.x[0] - a.x[0] * b.x[2], a.x[0] * b.x[1] - a.x[1] * b.x[0]}}; }
float length(const P3& a) { return std::sqrt(dot(a, a)); }
P3 unit(const P3& a) { return a * (1 / std::max(length(a), 1e-6f)); }
P3 at3(const float* p) { return {{p[0], p[1], p[2]}}; }
P3 mix(const P3& a, const P3& b, float t) { return a + (b - a) * t; }
// Round `axis` (a unit) by an angle; the least turn that takes one way into another; and the turn that takes one pair of ways, square to each other, into another.
Turn round(const P3& a, float angle) {
    const float c = std::cos(angle), s = std::sin(angle), v = 1 - c, *u = a.x;
    return {{{c + u[0] * u[0] * v, u[0] * u[1] * v - u[2] * s, u[0] * u[2] * v + u[1] * s},
             {u[1] * u[0] * v + u[2] * s, c + u[1] * u[1] * v, u[1] * u[2] * v - u[0] * s},
             {u[2] * u[0] * v - u[1] * s, u[2] * u[1] * v + u[0] * s, c + u[2] * u[2] * v}}};
}
Turn least(const P3& from, const P3& to) {
    const P3 a = unit(from), b = unit(to), n = cross(a, b);
    const float s = length(n);
    return round(s > 1e-5f ? n * (1 / s) : P3{{0, 0, 1}}, std::atan2(s, dot(a, b)));
}
Turn into(const P3& a, const P3& b, const P3& toA, const P3& toB) {
    const P3 c = cross(a, b), toC = cross(toA, toB);
    Turn t;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) t.r[i][j] = toA.x[i] * a.x[j] + toB.x[i] * b.x[j] + toC.x[i] * c.x[j];
    return t;
}
P3 turnedBy(const Turn& t, const P3& p) {
    P3 o;
    for (int i = 0; i < 3; ++i) o.x[i] = t.r[i][0] * p.x[0] + t.r[i][1] * p.x[1] + t.r[i][2] * p.x[2];
    return o;
}

// A stroke, moment by moment. Lengths are for a man whose shoulders are a metre and a half up; y is to the side he throws to.
struct Stroke {
    float at;
    P3 edge, shaft;                    // the spade's edge, and the way from it up the shaft
    float low;                         // how far up the shaft his forward hand has it (the other keeps to the butt)
    float tilt;                        // the blade tipped to spill, degrees
    float lean, turn, sink, on, over;  // his trunk forward and round; his hips down, forward, and to the side he throws to
    float load;
};
constexpr float kShaft = 1.36f, kButt = 1.29f;  // the spade's length, and where his hinder hand has it
#include "dig_strokes.h"
constexpr Stroke kResting = {0, {{0.42f, -0.02f, -0.06f}}, {{-0.13f, 0.04f, 0.99f}}, 1.16f, 0, 7, 0, 0.02f, 0, -0.05f, 0};  // both hands on the butt
}  // namespace

bool delve(const Model& m, float beat, float rest, float side, float share, float* pose, Spade& spade) {
    if (!m.handed) return false;
    // This moment of the stroke, on a smooth line through those above.
    constexpr int kCount = static_cast<int>(std::size(kStrokes));
    int k1 = kCount - 1;
    for (int k = 0; k + 1 < kCount; ++k)
        if (beat >= kStrokes[k].at && beat < kStrokes[k + 1].at) k1 = k;
    const auto key = [&](int k) -> const Stroke& { return kStrokes[(k + kCount) % kCount]; };
    const auto when = [&](int k) { return key(k).at + (k < 0 ? -1.0f : k >= kCount ? 1.0f : 0.0f); };
    const float t1 = when(k1), t2 = when(k1 + 1), u = (beat - t1) / (t2 - t1);
    const auto along = [&](auto of) {
        const float a = of(key(k1 - 1)), b = of(key(k1)), c = of(key(k1 + 1)), d = of(key(k1 + 2));
        const auto slope = [](float lo, float mid, float hi, float before, float after) {  // (level at a turning point: it does not overshoot)
            const float s0 = (mid - lo) / before, s1 = (hi - mid) / after;
            return s0 * s1 <= 0 ? 0.0f : 2 * s0 * s1 / (s0 + s1);
        };
        const float h = t2 - t1, m1 = slope(a, b, c, t1 - when(k1 - 1), h) * h, m2 = slope(b, c, d, h, when(k1 + 2) - t2) * h, uu = u * u, u3 = uu * u;
        return (2 * u3 - 3 * uu + 1) * b + (u3 - 2 * uu + u) * m1 + (3 * uu - 2 * u3) * c + (u3 - uu) * m2;
    };
    const auto now = [&](auto of) { return along(of) * (1 - rest) + of(kResting) * rest; };
    P3 edge, shaft;
    for (int k = 0; k < 3; ++k) edge.x[k] = now([k](const Stroke& s) { return s.edge.x[k]; }), shaft.x[k] = now([k](const Stroke& s) { return s.shaft.x[k]; });
    const float low = now([](const Stroke& s) { return s.low; }), tilt = now([](const Stroke& s) { return s.tilt; }), lean = now([](const Stroke& s) { return s.lean; });
    const float turn = now([](const Stroke& s) { return s.turn; }), sink = now([](const Stroke& s) { return s.sink; }), on = now([](const Stroke& s) { return s.on; });
    const float over = now([](const Stroke& s) { return s.over; });
    spade.load = std::clamp(now([](const Stroke& s) { return s.load; }), 0.0f, 1.0f);

    // He begins as he was modelled: upright, his arms at his sides.
    static thread_local std::vector<float> made;
    made.assign(static_cast<size_t>(m.bones) * kPoseFloats, 0.0f);
    float* own = made.data();
    for (int k = 0; k < m.bones; ++k) own[k * kPoseFloats] = own[k * kPoseFloats + 5] = own[k * kPoseFloats + 10] = 1;
    const auto jointOf = [&](int part) { return posed(own, m.rootOf[part], m.cuts[m.rootOf[part]].joint); };
    const auto swing = [&](uint32_t parts, const Turn& t, const P3& at) {
        for (int k = 0; k < m.bones; ++k)
            if (parts & bit(m.cuts[k].part)) about(own + k * kPoseFloats, t, at);
    };
    const float h = 0.5f * (m.cuts[m.rootOf[kUpperArmL]].joint[2] + m.cuts[m.rootOf[kUpperArmR]].joint[2]) / 1.5f;
    shaft = unit(shaft);
    edge = edge * h;
    edge.x[1] *= side, shaft.x[1] *= side;

    // His feet: the one on the side he throws to forward, both turned out a little, and there they stay.
    const int fore = side > 0 ? 1 : 0;  // (his left)
    constexpr int kThigh[2] = {kThighR, kThighL}, kShin[2] = {kShinR, kShinL}, kUpper[2] = {kUpperArmR, kUpperArmL}, kFore[2] = {kForearmR, kForearmL};
    P3 stands[2];
    for (int s = 0; s < 2; ++s) {
        const float out = s == 1 ? 1.0f : -1.0f;
        stands[s] = at3(m.limbs[s].ankle) + P3{{(s == fore ? 0.24f : -0.20f) * h, out * 0.07f * h, 0}};
    }
    // His hips go down and over, and he bends and turns from them.
    for (int k = 0; k < m.bones; ++k) own[k * kPoseFloats + 3] += (on - 0.0022f * lean) * h, own[k * kPoseFloats + 7] += over * side * h, own[k * kPoseFloats + 11] -= sink * h;
    const P3 hips = mix(jointOf(kThighL), jointOf(kThighR), 0.5f);
    for (int k = 0; k < m.bones; ++k) {
        const float w = std::max(m.above[static_cast<size_t>(k)], m.cuts[k].part == kTrunk ? 0.18f : 0.0f);
        if (w > 0) about(own + k * kPoseFloats, turned(lean * w, 0, turn * side * w), hips);
    }
    // He looks at his work.
    swing(limb(m, kHead), turned(12 - 0.62f * lean + 10 * rest, 0, -0.30f * turn * side), jointOf(kHead));

    // A limb of two bones to where it must be, its joint bent toward `bend`.
    const auto reach = [&](int upper, int lower, int endBone, const float* end, const P3& to, const P3& bend) {
        const P3 root = jointOf(upper), knee = jointOf(lower), tip = posed(own, endBone, end);
        const float a = length(knee - root), b = length(tip - knee);
        P3 way = to - root;
        const float d = std::clamp(length(way), std::fabs(a - b) + 0.02f * a, (a + b) * 0.998f);
        way = unit(way);
        const float x = (d * d + a * a - b * b) / (2 * d), y = std::sqrt(std::max(0.0f, a * a - x * x));
        const P3 joint = root + way * x + unit(bend - way * dot(bend, way)) * y;
        swing(limb(m, upper), least(knee - root, joint - root), root);
        swing(limb(m, lower), least(posed(own, endBone, end) - joint, root + way * d - joint), joint);
    };
    for (int s = 0; s < 2; ++s) {
        const float out = s == 1 ? 1.0f : -1.0f;
        const int shin = m.rootOf[kShin[s]], foot = shin + 1;
        reach(kThigh[s], kShin[s], shin, m.limbs[s].ankle, stands[s], P3{{1, out * 0.28f, 0}});
        // (His foot flat, whatever his shin does.)
        const P3 now3 = posed(own, shin, m.limbs[s].ankle);
        const Turn flat = turned(0, 0, out * (s == fore ? 6.0f : 26.0f));
        for (int k = foot; k < foot + 2; ++k) {
            const P3 at = now3 - turnedBy(flat, at3(m.limbs[s].ankle));
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) own[k * kPoseFloats + i * 4 + j] = flat.r[i][j];
                own[k * kPoseFloats + i * 4 + 3] = at.x[i];
            }
        }
    }

    // His hands: the forward one on the shaft, thumb toward the blade; the other at the butt, over it. Each fist is set square to the
    // shaft, and his arm brought to it. (His fingers close as his right hand's do on what he fights with.)
    static thread_local std::vector<float> closed;
    closed.resize(made.size());
    const int fights = m.find("idle");
    if (fights >= 0) m.sample(fights, 0, closed.data());
    for (int s = 0; s < 2; ++s) {
        const Model::Limb& l = m.limbs[s];
        const bool hinder = s != fore;
        const float out = s == 1 ? 1.0f : -1.0f;
        // (The forward hand slides up the shaft as far as he must to have it.)
        const P3 shoulder = jointOf(kUpper[s]), elbow = jointOf(kFore[s]);
        const float most = 0.97f * (length(elbow - shoulder) + length(at3(l.wrist) - at3(m.cuts[m.rootOf[kFore[s]]].joint))) + 0.55f * length(at3(l.grip) - at3(l.wrist));
        float held = hinder ? kButt : low;
        while (!hinder && held < 1.12f && length(edge + shaft * (held * h) - shoulder) > most) held += 0.01f;
        const P3 on3 = edge + shaft * (held * h), thumb = shaft * -1.0f;
        const int hand = m.rootOf[kFore[s]] + 1;
        const P3 bend{{-0.45f, out * (hinder ? 0.9f : 0.7f), -0.55f}};
        P3 knuckles = unit(on3 - jointOf(kFore[s]));
        for (int pass = 0; pass < 3; ++pass) {
            knuckles = unit(knuckles - thumb * dot(knuckles, thumb));
            const Turn t = into(at3(l.along), at3(l.fingers), thumb, knuckles);
            const P3 wrist = on3 - turnedBy(t, at3(l.grip) - at3(l.wrist));
            reach(kUpper[s], kFore[s], hand - 1, l.wrist, wrist, bend);
            const P3 there = posed(own, hand - 1, l.wrist), base = there - turnedBy(t, at3(l.wrist));
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) own[hand * kPoseFloats + i * 4 + j] = t.r[i][j];
                own[hand * kPoseFloats + i * 4 + 3] = base.x[i];
            }
            knuckles = unit(there - jointOf(kFore[s]));
        }
        // His fingers, as they lie about his right hand in his idle (for his left, the same seen in a glass).
        const float* palm = closed.data() + (m.rootOf[kForearmR] + 1) * kPoseFloats;
        const float* h0 = own + hand * kPoseFloats;
        for (int k = hand + 1; k <= l.fingersTo; ++k) {
            float* to = own + k * kPoseFloats;
            const int like = s == 0 ? k : m.mate[static_cast<size_t>(k)];
            if (fights < 0 || like < 0) {
                std::memcpy(to, h0, sizeof(float) * kPoseFloats);
                continue;
            }
            const float* f = closed.data() + like * kPoseFloats;
            float rel[kPoseFloats];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 4; ++j) rel[i * 4 + j] = palm[i] * (f[j] - (j == 3 ? palm[3] : 0)) + palm[4 + i] * (f[4 + j] - (j == 3 ? palm[7] : 0)) + palm[8 + i] * (f[8 + j] - (j == 3 ? palm[11] : 0));
            if (s == 1) rel[1] = -rel[1], rel[4] = -rel[4], rel[6] = -rel[6], rel[7] = -rel[7], rel[9] = -rel[9];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 4; ++j) to[i * 4 + j] = h0[i * 4] * rel[j] + h0[i * 4 + 1] * rel[4 + j] + h0[i * 4 + 2] * rel[8 + j] + (j == 3 ? h0[i * 4 + 3] : 0);
        }
    }

    // The spade, its hollow up and toward him, tipped as it spills.
    const P3 across = unit(cross(shaft, P3{{0, 0, 1}}));
    const P3 face = turnedBy(round(shaft, -tilt * side * kTau / 360), unit(cross(across, shaft)));
    const P3 butt = edge + shaft * (kShaft * h);
    for (int k = 0; k < 3; ++k) spade.edge[k] = edge.x[k], spade.butt[k] = butt.x[k], spade.face[k] = face.x[k];
    for (size_t k = 0; k < made.size(); ++k) pose[k] += (own[k] - pose[k]) * share;
    return true;
}

namespace {
// He stands with his feet `fore` and `aft` of him, bent forward by `lean` degrees and his hips `sink` down, his head turned by
// `look`, and his wrists brought to `hands(h)` (right, left; `h`: his size), his elbows toward `bend`. In `made`.
template <class Hands>
std::vector<float>& stance(const Model& m, float lean, float sink, float look, float fore, float aft, const Hands& hands, float bend) {
    static thread_local std::vector<float> made;
    made.assign(static_cast<size_t>(m.bones) * kPoseFloats, 0.0f);
    float* own = made.data();
    for (int k = 0; k < m.bones; ++k) own[k * kPoseFloats] = own[k * kPoseFloats + 5] = own[k * kPoseFloats + 10] = 1;
    const auto jointOf = [&](int part) { return posed(own, m.rootOf[part], m.cuts[m.rootOf[part]].joint); };
    const auto swing = [&](uint32_t parts, const Turn& t, const P3& at) {
        for (int k = 0; k < m.bones; ++k)
            if (parts & bit(m.cuts[k].part)) about(own + k * kPoseFloats, t, at);
    };
    const float h = 0.5f * (m.cuts[m.rootOf[kUpperArmL]].joint[2] + m.cuts[m.rootOf[kUpperArmR]].joint[2]) / 1.5f;
    constexpr int kThigh[2] = {kThighR, kThighL}, kShin[2] = {kShinR, kShinL}, kUpper[2] = {kUpperArmR, kUpperArmL}, kFore[2] = {kForearmR, kForearmL};
    P3 stands[2];
    for (int s = 0; s < 2; ++s) stands[s] = at3(m.limbs[s].ankle) + P3{{(s == 1 ? fore : aft) * h, (s == 1 ? 1.0f : -1.0f) * 0.12f * h, 0}};
    for (int k = 0; k < m.bones; ++k) own[k * kPoseFloats + 3] -= (0.0030f * lean) * h, own[k * kPoseFloats + 11] -= sink * h;
    const P3 hips = mix(jointOf(kThighL), jointOf(kThighR), 0.5f);
    for (int k = 0; k < m.bones; ++k) {
        const float w = std::max(m.above[static_cast<size_t>(k)], m.cuts[k].part == kTrunk ? 0.18f : 0.0f);
        if (w > 0) about(own + k * kPoseFloats, turned(lean * w, 0, 0), hips);
    }
    swing(limb(m, kHead), turned(look, 0, 0), jointOf(kHead));
    const auto reach = [&](int upper, int lower, int endBone, const float* end, const P3& to, const P3& bend) {
        const P3 root = jointOf(upper), knee = jointOf(lower), tip = posed(own, endBone, end);
        const float la = length(knee - root), lb = length(tip - knee);
        P3 way = to - root;
        const float d = std::clamp(length(way), std::fabs(la - lb) + 0.02f * la, (la + lb) * 0.995f);
        way = unit(way);
        const float x = (d * d + la * la - lb * lb) / (2 * d), y = std::sqrt(std::max(0.0f, la * la - x * x));
        const P3 joint = root + way * x + unit(bend - way * dot(bend, way)) * y;
        swing(limb(m, upper), least(knee - root, joint - root), root);
        swing(limb(m, lower), least(posed(own, endBone, end) - joint, root + way * d - joint), joint);
    };
    for (int s = 0; s < 2; ++s) {
        const float out = s == 1 ? 1.0f : -1.0f;
        const int shin = m.rootOf[kShin[s]], foot = shin + 1;
        reach(kThigh[s], kShin[s], shin, m.limbs[s].ankle, stands[s], P3{{1, out * 0.4f, 0}});
        const P3 now3 = posed(own, shin, m.limbs[s].ankle);
        const Turn level = turned(0, 0, out * 14.0f);
        for (int k = foot; k < foot + 2; ++k) {
            const P3 at = now3 - turnedBy(level, at3(m.limbs[s].ankle));
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) own[k * kPoseFloats + i * 4 + j] = level.r[i][j];
                own[k * kPoseFloats + i * 4 + 3] = at.x[i];
            }
        }
    }
    P3 to[2];
    hands(h, to);
    for (int s = 0; s < 2; ++s) reach(kUpper[s], kFore[s], m.rootOf[kFore[s]], m.limbs[s].wrist, to[s], P3{{-0.2f, s == 1 ? 1.0f : -1.0f, bend}});
    return made;
}

}  // namespace

bool heave(const Model& m, float beat, float radius, float share, float* pose, float* ball) {
    if (!m.handed) return false;
    // Moments of it, for a man whose shoulders are a metre and a half up: the boulder's middle before him and up, his trunk
    // forward (degrees), his hips down.
    struct Moment {
        float at, x, z, lean, sink;
    };
    static constexpr Moment kMoments[] = {{0, 0.62f, 0.16f, 62, 0.42f}, {0.22f, 0.60f, 0.20f, 60, 0.42f}, {0.48f, 0.44f, 1.12f, 8, 0.16f}, {0.70f, 0.02f, 2.06f, -10, 0.05f},
                                          {0.88f, -0.12f, 2.02f, -17, 0.10f}, {1.0f, 0.40f, 1.98f, 12, 0.03f}, {1.4f, 0.62f, 1.05f, 30, 0.10f}};
    constexpr int kLast = static_cast<int>(std::size(kMoments)) - 1;
    int k1 = 0;
    while (k1 + 1 < kLast && beat >= kMoments[k1 + 1].at) ++k1;
    const Moment &a = kMoments[k1], &b = kMoments[k1 + 1];
    float u = std::clamp((beat - a.at) / (b.at - a.at), 0.0f, 1.0f);
    u = u * u * (3 - 2 * u);
    const auto now = [&](float Moment::*of) { return a.*of + (b.*of - a.*of) * u; };
    const float lean = now(&Moment::lean);

    P3 middle;
    const std::vector<float>& own = stance(m, lean, now(&Moment::sink), -0.45f * lean, 0.10f, -0.12f, [&](float h, P3* to) {
        middle = P3{{now(&Moment::x) * h + (beat < 0.7f ? 0.3f * radius : 0.0f), 0, std::max(now(&Moment::z) * h, radius * 0.9f)}};
        // His palms to either side of it, a little under.
        for (int s = 0; s < 2; ++s) to[s] = middle + P3{{-0.25f * radius, (s == 1 ? 0.98f : -0.98f) * radius, -0.45f * radius}};
    }, beat > 0.6f ? 0.1f : -0.3f);
    for (int k = 0; k < 3; ++k) ball[k] = middle.x[k];
    for (size_t k = 0; k < own.size(); ++k) pose[k] += (own[k] - pose[k]) * share;
    return true;
}

bool haul(const Model& m, float beat, float share, float* pose, float* hand) {
    if (!m.handed) return false;
    // Hand over hand: each takes hold high, draws down to his belt and goes up again, quicker than it came; he leans back into
    // it and his knees give.
    const auto at = [&](int s) {
        const float t = beat + (s == 1 ? 0.5f : 0.0f), u = t - std::floor(t);
        const float d = u < 0.62f ? u / 0.62f : 1 - (u - 0.62f) / 0.38f;
        return std::pair<float, bool>{d * d * (3 - 2 * d), u < 0.62f};
    };
    const float pull = std::sin(beat * 4 * 3.14159265f);
    P3 top;
    const std::vector<float>& own = stance(m, -9 - 5 * pull, 0.09f + 0.035f * pull, -16, 0.30f, -0.22f, [&](float h, P3* to) {
        for (int s = 0; s < 2; ++s) {
            const auto [down, holds] = at(s);
            to[s] = P3{{(0.52f - 0.26f * down - (holds ? 0.0f : 0.07f)) * h, (s == 1 ? 0.05f : -0.05f) * h, (1.72f - 0.72f * down) * h}};
            if (holds) top = to[s];
        }
        if (to[0].x[2] > to[1].x[2] && at(0).second) top = to[0];
        else if (at(1).second) top = to[1];
    }, -0.5f);
    for (int k = 0; k < 3; ++k) hand[k] = top.x[k];
    for (size_t k = 0; k < own.size(); ++k) pose[k] += (own[k] - pose[k]) * share;
    return true;
}

int lodFor(float pixels) { return pixels >= 170 ? 0 : pixels >= 70 ? 1 : pixels >= 16 ? 2 : kCrowd; }

}  // namespace illyria::game::skinned
