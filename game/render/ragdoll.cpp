#include "ragdoll.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace illyria::game::ragdoll {

using namespace skinned;

namespace {

Quat mul(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Quat inverse(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
Quat unit(const Quat& q) {
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 1e-9f ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : Quat{};
}
V3 turned(const Quat& q, const V3& v) {
    const V3 u{q.x, q.y, q.z}, t = u.cross(v) * 2.0f;
    return v + t * q.w + u.cross(t);
}
// A turn as an axis times its angle, and back.
V3 logOf(Quat q) {
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    const float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    const float k = s > 1e-5f ? 2.0f * std::atan2(s, q.w) / s : 2.0f;
    return {q.x * k, q.y * k, q.z * k};
}
Quat expOf(const V3& r) {
    const float a = r.length();
    if (a < 1e-6f) return unit({r.x / 2, r.y / 2, r.z / 2, 1});
    const float s = std::sin(a / 2) / a;
    return {r.x * s, r.y * s, r.z * s, std::cos(a / 2)};
}
Quat ofMatrix(const float* b) {  // a bone's turn, whatever its scale
    V3 c0 = V3{b[0], b[4], b[8]}.normalized(), c1{b[1], b[5], b[9]};
    c1 = (c1 - c0 * c0.dot(c1)).normalized();
    if (c0.length() < 0.5f || c1.length() < 0.5f) return {};
    const V3 c2 = c0.cross(c1);
    const float m[3][3] = {{c0.x, c1.x, c2.x}, {c0.y, c1.y, c2.y}, {c0.z, c1.z, c2.z}};
    const float t = m[0][0] + m[1][1] + m[2][2];
    if (t > 0) return unit({m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1], 1 + t});
    const int i = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : (m[1][1] > m[2][2] ? 1 : 2), j = (i + 1) % 3, k = (i + 2) % 3;
    float q[3];
    q[i] = 1 + m[i][i] - m[j][j] - m[k][k], q[j] = m[j][i] + m[i][j], q[k] = m[k][i] + m[i][k];
    return unit({q[0], q[1], q[2], m[k][j] - m[j][k]});
}
V3 posed(const float* pose, int bone, const V3& p) {
    const float* b = pose + bone * kPoseFloats;
    return {b[0] * p.x + b[1] * p.y + b[2] * p.z + b[3], b[4] * p.x + b[5] * p.y + b[6] * p.z + b[7], b[8] * p.x + b[9] * p.y + b[10] * p.z + b[11]};
}
V3 times(const float m[3][3], const V3& v) {
    return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z, m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
}
uint32_t mixed(uint32_t v) {
    v ^= v >> 16, v *= 0x7feb352dU, v ^= v >> 15, v *= 0x846ca68bU;
    return v ^ (v >> 16);
}
float dice(uint32_t seed, uint32_t k) { return static_cast<float>(mixed(seed * 7919u + k * 104729u + 17u) & 0xFFFF) / 32767.5f - 1.0f; }  // -1 .. 1
float inside(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }

constexpr float kStep = 1.0f / 240, kGravity = 9.8f;
constexpr float kWing = 0.16f;  // how far behind a man's joints, and out past his shoulders, is still his back (of his height)

}  // namespace

Rig rigOf(const Model& m) {
    Rig rig;
    rig.height = m.height;
    if (m.cuts.empty() || m.lods.empty()) return rig;
    const Lod& l = m.lods[m.lods.size() > 1 ? 1 : 0];
    const size_t n = l.vertices.size() / kVertexBytes;
    std::vector<int> most(static_cast<size_t>(m.bones));
    struct At {
        V3 p;
        int bone;
    };
    std::vector<At> all(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* v = &l.vertices[i * kVertexBytes];
        float p[3];
        std::memcpy(p, v, sizeof p);
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (v[24 + k] > v[24 + best]) best = k;
        all[i] = {{p[0], p[1], p[2]}, v[20 + best]};
        ++most[v[20 + best]];
    }
    rig.bodyOf.assign(static_cast<size_t>(m.bones), 0);
    // A man's trunk lies on his back and his ribs, not on what is spread from them: wings fold under him, they do not prop him up.
    float behind = -1e9f, aside = 1e9f;
    if (m.parts & bit(kThighL) && m.parts & bit(kUpperArmL)) {
        const float *arm = m.cuts[static_cast<size_t>(m.rootOf[kUpperArmL])].joint, *hip = m.cuts[static_cast<size_t>(m.rootOf[kThighL])].joint;
        if (std::fabs(arm[0] - hip[0]) < 0.15f * m.height && arm[2] > hip[2]) behind = std::min(arm[0], hip[0]) - kWing * m.height, aside = std::fabs(arm[1]) + kWing * m.height;
    }
    const auto add = [&](int part, int up, const auto& has) {
        Rig::Body b;
        b.part = part, b.up = up, b.root = -1, b.frame = -1;
        std::vector<At> of;
        for (const At& a : all)
            if (has(a.bone) && (part != kTrunk || (a.p.x > behind && std::fabs(a.p.y) < aside))) of.push_back(a);
        for (int k = 0; k < m.bones; ++k)
            if (has(k)) {
                rig.bodyOf[static_cast<size_t>(k)] = static_cast<int>(rig.bodies.size());
                if (b.frame < 0 || most[static_cast<size_t>(k)] > most[static_cast<size_t>(b.frame)]) b.frame = k;
            }
        b.root = m.cuts[static_cast<size_t>(b.frame)].root;
        const float* j = m.cuts[static_cast<size_t>(b.root)].joint;
        b.joint = {j[0], j[1], j[2]};
        // The furthest of its places each way.
        std::vector<size_t> kept;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                for (int z = -1; z <= 1; ++z) {
                    if (std::abs(x) + std::abs(y) + std::abs(z) == 2 || (!x && !y && !z) || of.empty()) continue;
                    const V3 d{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
                    size_t best = 0;
                    for (size_t i = 1; i < of.size(); ++i)
                        if (of[i].p.dot(d) > of[best].p.dot(d)) best = i;
                    if (std::find(kept.begin(), kept.end(), best) == kept.end()) kept.push_back(best);
                }
        for (size_t i : kept) b.points.push_back({of[i].bone, of[i].p});
        if (b.points.empty()) b.points.push_back({b.root, b.joint});
        rig.bodies.push_back(std::move(b));
    };
    if (!(m.parts & (bit(kThighL) | bit(kMountLegs)))) {  // an engine: every bone (its bed, its arm, its wheels) goes its own way
        std::vector<int> order;
        for (int k = 0; k < m.bones; ++k) order.push_back(k);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return most[static_cast<size_t>(a)] > most[static_cast<size_t>(b)]; });
        for (int k : order) add(m.cuts[static_cast<size_t>(k)].part, -1, [k](int bone) { return bone == k; });
        return rig;
    }
    int at[kParts];
    std::fill(at, at + kParts, -1);
    // The trunk first, then whatever hangs from what is there already.
    for (int pass = 0; pass < 4; ++pass)
        for (int p = 0; p < kParts; ++p) {
            if (!(m.parts & bit(p)) || at[p] >= 0) continue;
            const int up = hangsFrom(m, p);
            if (up >= 0 && (m.parts & bit(up)) && at[up] < 0) continue;
            if (pass == 0 && p != kTrunk) continue;
            at[p] = static_cast<int>(rig.bodies.size());
            add(p, up >= 0 ? at[up] : -1, [&](int bone) { return m.cuts[static_cast<size_t>(bone)].part == p; });
        }
    if (at[kThighL] >= 0 && at[kUpperArmL] >= 0) {
        const V3 hip = rig.bodies[static_cast<size_t>(at[kThighL])].joint, arm = rig.bodies[static_cast<size_t>(at[kUpperArmL])].joint;
        rig.upright = std::fabs(arm.x - hip.x) < 0.15f * m.height && arm.z > hip.z;
    }
    return rig;
}

void Doll::start(const Rig& rig, const std::vector<float>& pose, const V3& feet, float yaw, uint32_t gone, const Blow& blow) {
    *this = {};
    along_ = {std::cos(yaw), std::sin(yaw), 0};
    lives_ = blow.lives, last_ = feet, pace_ = flat(blow.going);
    feet_ = feet, tone_ = blow.tone, scale_ = std::max(rig.height, 0.5f) / 2.0f;
    const size_t bones = rig.bodyOf.size();
    base_.resize(bones * kPoseFloats);
    const float c = std::cos(yaw), s = std::sin(yaw);
    for (size_t b = 0; b < bones; ++b) {
        const float* p = &pose[b * kPoseFloats];
        float* o = &base_[b * kPoseFloats];
        for (int k = 0; k < 4; ++k) o[k] = c * p[k] - s * p[4 + k], o[4 + k] = s * p[k] + c * p[4 + k], o[8 + k] = p[8 + k];
    }
    // What is cut off goes with what it hung from (skinned::carve draws it in at the joint).
    std::vector<int> now(rig.bodies.size());
    std::vector<const Rig::Body*> made;
    for (size_t i = 0; i < rig.bodies.size(); ++i) {
        const Rig::Body& r = rig.bodies[i];
        if ((gone & bit(r.part)) && r.up >= 0) {
            now[i] = now[static_cast<size_t>(r.up)];
            continue;
        }
        now[i] = static_cast<int>(bodies_.size());
        made.push_back(&r);
        Body b;
        b.part = r.part, b.up = r.up >= 0 ? now[static_cast<size_t>(r.up)] : -1;
        std::vector<V3> at;
        for (const Rig::Point& p : r.points) at.push_back(posed(base_.data(), p.bone, p.at));
        V3 mid, lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const V3& p : at) {
            mid += p * (1.0f / static_cast<float>(at.size()));
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        b.from = mid, b.x = feet + mid;
        float in[3][3] = {}, spread = 0;
        for (const V3& p : at) {
            const V3 d = p - mid;
            b.points.push_back(d);
            const float x[3] = {d.x, d.y, d.z}, k = 0.5f / static_cast<float>(at.size());
            spread += d.dot(d) * k;
            for (int i2 = 0; i2 < 3; ++i2)
                for (int j = 0; j < 3; ++j) in[i2][j] += k * ((i2 == j ? d.dot(d) : 0.0f) - x[i2] * x[j]);
        }
        // Its mass by its size, but no part so light against another that the joints cannot hold them (nor thin things so
        // easily spun).
        const V3 e = hi - lo;
        const float mass = inside(e.x * e.y * e.z / (0.12f * scale_ * scale_ * scale_), 0.18f, 1.0f) * (r.part == kTrunk || r.part == kMount ? 1.6f : 1.0f);
        b.inv = 1 / mass;
        for (int k = 0; k < 3; ++k) in[k][k] += 0.35f * spread + 0.002f * scale_ * scale_;
        const float det = in[0][0] * (in[1][1] * in[2][2] - in[1][2] * in[2][1]) - in[0][1] * (in[1][0] * in[2][2] - in[1][2] * in[2][0]) +
                          in[0][2] * (in[1][0] * in[2][1] - in[1][1] * in[2][0]);
        for (int i2 = 0; i2 < 3; ++i2)
            for (int j = 0; j < 3; ++j) {
                const int a = (j + 1) % 3, d = (j + 2) % 3, f = (i2 + 1) % 3, g = (i2 + 2) % 3;
                b.turn[i2][j] = (in[a][f] * in[d][g] - in[a][g] * in[d][f]) / det * b.inv;
            }
        bodies_.push_back(std::move(b));
    }
    bodyOf_.resize(bones);
    for (size_t b = 0; b < bones; ++b) bodyOf_[b] = now[static_cast<size_t>(rig.bodyOf[b])];

    for (size_t i = 0; i < bodies_.size(); ++i) {
        Body& b = bodies_[i];
        const Rig::Body& r = *made[i];
        if (b.part == kMount) {
            mount_ = static_cast<int>(i);
            float wide = 1e9f;  // the barrel's half width: a rider does not sink into his horse
            V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
            for (const Rig::Point& p : r.points) lo.y = std::min(lo.y, p.at.y), hi.y = std::max(hi.y, p.at.y);
            wide = (hi.y - lo.y) / 2;
            barrel_ = std::min(wide, 0.4f * scale_);
        }
        if (b.up < 0) continue;
        const Body& up = bodies_[static_cast<size_t>(b.up)];
        const V3 joint = posed(base_.data(), r.root, r.joint);
        b.mine = joint - b.from, b.his = joint - up.from;
        const Quat a0 = ofMatrix(&base_[static_cast<size_t>(made[static_cast<size_t>(b.up)]->frame) * kPoseFloats]), b0 = ofMatrix(&base_[static_cast<size_t>(r.frame) * kPoseFloats]);
        b.upRest = a0, b.rest = b0;
        // How far it goes, about the axis it bends on (flex) and the two across it.
        b.flex = {0, 1, 0};
        float a = 0.6f, z = 0.6f, y = 0.6f;
        switch (b.part) {
            case kHead: a = z = y = 0.75f; break;
            case kThighL: case kThighR: a = rig.upright ? 1.9f : 0.9f, z = rig.upright ? 0.35f : 0.9f, y = 0.55f; break;
            case kShinL: case kShinR: a = rig.upright ? 0.03f : 1.5f, z = rig.upright ? 2.3f : 1.5f, y = rig.upright ? 0.12f : 0.4f; break;
            case kUpperArmL: case kUpperArmR: a = z = y = rig.upright ? 1.6f : 0.9f; break;
            case kForearmL: case kForearmR:
                if (rig.upright) {
                    // Straight as he was modelled, bending to bring the hand forward.
                    const V3 along = (r.joint - made[static_cast<size_t>(b.up)]->joint).normalized();
                    b.flex = along.cross({1, 0, 0}).normalized();
                    if (b.flex.length() < 0.5f) b.flex = {0, -1, 0};
                    a = 0.03f, z = 2.2f, y = 0.35f;
                } else a = z = 1.5f, y = 0.4f;
                break;
            case kWingL: case kWingR: a = z = y = 1.1f; break;
            default:
                if (b.part >= kMountLegs && b.part < kWeapon) a = z = (b.part - kMountLegs) % 2 ? 1.5f : 0.9f;
                break;
        }
        b.lo = {-a, -y, -y}, b.hi = {z, y, y};
        // (the pose he died in is always allowed him)
        const V3 r0 = logOf(mul(inverse(a0), b0)), side = std::fabs(b.flex.z) < 0.9f ? b.flex.cross({0, 0, 1}).normalized() : V3{1, 0, 0}, across = b.flex.cross(side);
        const float have[3] = {r0.dot(b.flex), r0.dot(side), r0.dot(across)};
        b.lo = {std::min(b.lo.x, have[0]), std::min(b.lo.y, have[1]), std::min(b.lo.z, have[2])};
        b.hi = {std::max(b.hi.x, have[0]), std::max(b.hi.y, have[1]), std::max(b.hi.z, have[2])};
    }

    if (mount_ >= 0)
        for (Body& b : bodies_) {
            const V3 d = b.x - bodies_[static_cast<size_t>(mount_)].x;
            b.clear = (d - along_ * inside(d.dot(along_), -0.55f * scale_, 0.55f * scale_)).length();
        }

    // His weapon is nobody's once his fingers open, which is a moment after he is struck: until then his fall drags it.
    for (size_t i = 0; i < bodies_.size(); ++i) {
        Body& b = bodies_[i];
        if (b.part != kWeapon) continue;
        for (const V3& p : b.points)
            for (const V3& q : b.points)
                if ((p - q).length() > 2 * b.reach) b.reach = (p - q).length() / 2, b.along = (p - q).normalized();
        const V3 grip = posed(base_.data(), made[i]->root, made[i]->joint);
        float nearest = 0.45f * scale_;
        for (size_t k = 0; k < bodies_.size(); ++k)
            if (bodies_[k].part == kForearmL || bodies_[k].part == kForearmR)
                for (const V3& p : bodies_[k].points)
                    if (const float d = (bodies_[k].from + p - grip).length(); d < nearest) nearest = d, b.hand = static_cast<int>(k);
        if (b.hand < 0) continue;
        b.held = grip - b.from, b.palm = grip - bodies_[static_cast<size_t>(b.hand)].from;
        b.grip = 0.22f + 0.16f * dice(blow.seed, 950);
    }

    for (size_t i = 0; rig.upright && i < bodies_.size(); ++i)
        if (bodies_[i].part == kHead) trunk_ = (posed(base_.data(), made[i]->root, made[i]->joint) - bodies_[0].from).normalized();

    // Let go: as he was moving, with the blow on him, most at the chest and nothing at the feet; and his legs go.
    const V3 left{-s, c, 0};
    const float chest = 0.72f * rig.height;
    const bool engine = rig.bodies.size() > 1 && std::all_of(rig.bodies.begin(), rig.bodies.end(), [](const Rig::Body& b) { return b.up < 0; });
    // (The taller he is the more it takes to send him over, and the slower his knees give: else he sits down where he stood.)
    const float topple = rig.upright && scale_ > 1.2f ? std::max(blow.push, 1.9f * std::sqrt(scale_)) : blow.push;
    lean_ = rig.upright ? (blow.way.length() > 0.5f ? blow.way : along_) : V3{};
    const bool beast = !engine && (mount_ >= 0 || !rig.upright);
    const float across = blow.way.dot(left), roll = std::fabs(across) > 0.15f ? (across > 0 ? -1.0f : 1.0f) : dice(blow.seed, 999) > 0 ? 1.0f : -1.0f;
    for (size_t i = 0; i < bodies_.size(); ++i) {
        Body& b = bodies_[i];
        const auto k = static_cast<uint32_t>(i) * 8u;
        const float up = inside(b.from.z / chest, 0.0f, 1.3f);
        const bool held = b.part == kWeapon || b.part == kShield;
        const bool rides = mount_ >= 0 && (b.part <= kShinR || b.part >= kWeapon);
        const float push = topple * (engine ? 0.2f : beast && !rides ? 0.45f : 1.0f), loose = engine && i == 0 ? 0.15f : 1.0f;
        b.v = blow.going + blow.way * (push * up * (b.part == kWeapon ? 0.8f : held ? 0.5f : 1.0f)) + V3{dice(blow.seed, k), dice(blow.seed, k + 1), 0.4f * dice(blow.seed, k + 2)} * (0.35f * scale_ * loose);
        b.w = V3{0, 0, 1}.cross(blow.way) * (push / chest) + V3{dice(blow.seed, k + 3), dice(blow.seed, k + 4), dice(blow.seed, k + 5)} * (loose * (beast && !rides ? 0.5f : rig.upright ? 1.3f : 0.6f));
        if (rig.upright && (b.part == kShinL || b.part == kShinR)) b.w += left * (3.0f / std::max(1.0f, scale_ * scale_) * (1 - blow.tone) * (0.6f + 0.4f * dice(blow.seed, k + 6)));
        if (beast && b.part <= kWeapon - 1 && !(mount_ >= 0 && b.part <= kShinR)) {  // four legs do not topple of themselves: he goes over on his side
            b.w += V3{c, s, 0} * (roll * 2.6f / std::sqrt(scale_)), b.v += left * (-roll * 2.6f / std::sqrt(scale_) * b.from.z);
            if (b.points.size() && (b.part == kShinL || b.part == kShinR || b.part == kForearmL || b.part == kForearmR || (b.part >= kMountLegs && (b.part - kMountLegs) % 2)))
                b.w += left * (4.0f * dice(blow.seed, k + 6));
        }
        if (blow.lives) {  // thrown, he goes over and over: no two at the same rate, nor about quite the same line
            const V3 over = V3{0, 0, 1}.cross(blow.way) * (2.2f * dice(blow.seed, 901)) + V3{1.6f * dice(blow.seed, 902), 1.6f * dice(blow.seed, 903), 2.4f * dice(blow.seed, 904)};
            b.w += over, b.v += over.cross(b.from - bodies_[0].from);
            if (b.up >= 0) b.w += V3{dice(blow.seed, k + 3), dice(blow.seed, k + 5), dice(blow.seed, k + 4)} * 5.0f;  // his arms and legs fly about
        }
        if (engine) {  // an engine flies apart from its middle
            const V3 out = flat(b.from - bodies_[0].from);
            if (i) b.v += out.normalized() * (1.8f + dice(blow.seed, k + 7)) + V3{0, 0, 2.0f};
        }
    }
}

void Doll::substep(float h, const Floor& floor, const V3& toward) {
    const auto inverseInertia = [](const Body& b, const V3& v) { return turned(b.q, times(b.turn, turned(inverse(b.q), v))); };
    const auto give = [&](const Body& b, const V3& r, const V3& n) {
        const V3 c = r.cross(n);
        return b.inv + c.dot(inverseInertia(b, c));
    };
    const auto shove = [&](Body& b, const V3& r, const V3& p) {
        b.x += p * b.inv;
        const V3 a = inverseInertia(b, r.cross(p)) * 0.5f;
        const Quat d = mul({a.x, a.y, a.z, 0}, b.q);
        b.q = unit({b.q.x + d.x, b.q.y + d.y, b.q.z + d.z, b.q.w + d.w});
    };
    const auto spin = [](Body& b, const V3& a) { b.q = unit(mul(expOf(a), b.q)); };

    // Drawn to where the simulation has him, if he has strayed (it threw him, or a charge carried him on).
    V3 stray = flat(toward - bodies_[0].x);
    const float far = stray.length();
    const float leash = (lives_ ? 0.35f : 1.2f) * scale_;
    stray = far > leash ? stray * ((lives_ ? 14.0f : 6.0f) * (far - leash) / far) : V3{};
    for (Body& b : bodies_) {
        b.px = b.x, b.pq = b.q;
        b.v += (V3{0, 0, -kGravity} + (b.part == kWeapon || b.part == kShield ? V3{} : stray)) * h;
        b.x += b.v * h;
        spin(b, b.w * h);
    }
    // Thrown, he comes down and stops where the simulation has him: braked against its pace, not hauled back over the grass.
    V3 astray;
    float weight = 0;
    for (const Body& b : bodies_)
        if (b.part != kWeapon && b.part != kShield) astray += flat(b.v) * (1 / b.inv), weight += 1 / b.inv;
    astray = (pace_ - astray * (1 / std::max(weight, 1e-6f))) * std::min(1.0f, 7.0f * h);
    if (lives_)
        for (Body& b : bodies_)
            if (b.part != kWeapon && b.part != kShield) b.v += astray;
    const float tone = tone_ * std::max(0.0f, 1.0f - age_ / 0.55f);
    for (Body& b : bodies_) {
        if (b.up < 0) continue;
        Body& up = bodies_[static_cast<size_t>(b.up)];
        // Its turn at the joint, kept within what a joint allows.
        const Quat qa = mul(up.q, b.upRest), qb = mul(b.q, b.rest), rel = mul(inverse(qa), qb);
        const V3 r = logOf(rel), side = std::fabs(b.flex.z) < 0.9f ? b.flex.cross({0, 0, 1}).normalized() : V3{1, 0, 0}, across = b.flex.cross(side);
        const float x = r.dot(b.flex), y = r.dot(side), z = r.dot(across);
        const V3 to = b.flex * inside(x, b.lo.x, b.hi.x) + side * inside(y, b.lo.y, b.hi.y) + across * inside(z, b.lo.z, b.hi.z);
        const float ia = up.turn[0][0] + up.turn[1][1] + up.turn[2][2], ib = b.turn[0][0] + b.turn[1][1] + b.turn[2][2], sum = ia + ib;
        if ((to - r).length() > 1e-4f) {
            V3 e = logOf(mul(mul(qa, expOf(to)), inverse(qb)));
            const float l = e.length();
            e = e * (std::min(0.35f * l, 0.12f) / std::max(l, 1e-6f));
            spin(b, e * (ib / sum)), spin(up, e * (-ia / sum));
        }
        if (tone > 0) {  // held a moment as he was
            const V3 e = logOf(mul(up.q, inverse(b.q))) * (0.05f * tone);
            spin(b, e * (ib / sum)), spin(up, e * (-ia / sum));
        }
    }
    // The joints themselves, from the outside in and out again.
    for (int sweep = 0; sweep < 2; ++sweep)
        for (size_t k = 0; k < bodies_.size(); ++k) {
            Body& b = bodies_[sweep ? k : bodies_.size() - 1 - k];
            if (b.up < 0) continue;
            Body& up = bodies_[static_cast<size_t>(b.up)];
            const V3 ra = turned(up.q, b.his), rb = turned(b.q, b.mine), gap = (up.x + ra) - (b.x + rb);
            const float d = gap.length();
            if (d < 1e-6f) continue;
            const V3 n = gap * (1 / d), p = n * (d / (give(up, ra, n) + give(b, rb, n)));
            shove(b, rb, p), shove(up, ra, p * -1.0f);
        }
    // What his hand holds yet.
    for (Body& b : bodies_) {
        if (b.hand < 0 || age_ >= b.grip) continue;
        Body& arm = bodies_[static_cast<size_t>(b.hand)];
        const V3 ra = turned(arm.q, b.palm), rb = turned(b.q, b.held), gap = (arm.x + ra) - (b.x + rb);
        const float d = gap.length();
        if (d < 1e-6f) continue;
        const V3 n = gap * (1 / d), p = n * (0.5f * std::min(d, 0.05f * scale_) / (give(arm, ra, n) + give(b, rb, n)));
        shove(b, rb, p), shove(arm, ra, p * -1.0f);
    }
    // A rider and his horse.
    if (mount_ >= 0) {
        Body& horse = bodies_[static_cast<size_t>(mount_)];
        const V3 axis = turned(horse.q, along_);
        for (Body& b : bodies_) {
            if (b.part > kShinR) continue;
            const V3 d = b.x - horse.x;
            const float t = inside(d.dot(axis), -0.55f * scale_, 0.55f * scale_);
            const V3 away = d - axis * t;
            const float l = away.length(), want = std::min(barrel_ + 0.08f * scale_, b.clear);
            if (l >= want || l < 1e-4f) continue;
            const V3 p = away * (0.2f * (want - l) / l / (b.inv + horse.inv));
            b.x += p * b.inv, horse.x += p * -horse.inv;
        }
    }
    touched_ = false;
    // How near a weapon is to lying along the ground: 0 from about fifteen degrees up, 1 at three.
    const auto lying = [](const Body& b) { return b.reach > 0 ? inside((0.26f - std::fabs(turned(b.q, b.along).dot(b.normal))) / 0.21f, 0.0f, 1.0f) : 1.0f; };
    for (Body& b : bodies_) {
        const float mu = b.part == kWeapon ? 0.2f + 0.6f * lying(b) : 0.8f;  // (a pole's butt skids; it is no hinge)
        b.hit = false;
        for (size_t k = 0; k < b.points.size(); ++k) {
            const V3& local = b.points[k];
            const V3 r = turned(b.q, local), at = b.x + r;
            const float deep = (floor(at) - at.z - std::max(0.0f, b.sunk[k] - 0.5f * age_)) * b.normal.z;
            if (deep <= 0) continue;
            touched_ = b.hit = true;
            // (Out of the ground no faster than a few metres a second: a body let go half in a bank is not shot from it.)
            const V3 n = b.normal, p = n * (std::min(deep, 0.03f * scale_) / give(b, r, n));
            shove(b, r, p);
            const V3 r2 = turned(b.q, local), was = b.px + turned(b.pq, local);
            V3 slid = (b.x + r2) - was;
            slid = slid - n * slid.dot(n);
            const float l = slid.length();
            if (l < 1e-6f) continue;
            const V3 t = slid * (-1 / l);
            shove(b, r2, t * (std::min(l, mu * std::min(deep, 0.03f * scale_)) / give(b, r2, t)));
        }
    }
    const float air = 1 - 0.15f * h;
    for (Body& b : bodies_) {
        b.v = (b.x - b.px) * (air / h);
        b.w = logOf(mul(b.q, inverse(b.pq))) * (air / h);
        const float fast = b.w.length();
        if (fast > 22) b.w = b.w * (22 / fast);
        // Never let up through the ground faster than he fell.
        b.v.z = std::min(b.v.z, 14.0f);
        if (b.hit && lives_) b.v.z = std::min(b.v.z, 1.2f);  // (nor does a winded man bounce)
        // What he let go of falls flat; it does not spring up off the ground. A pole falls as fast as it will until it is all
        // but down: only lying does the grass hold it.
        if (b.hit && (b.part == kWeapon || b.part == kShield)) {
            const float drag = 1 - 0.04f * (b.part == kWeapon ? lying(b) : 1.0f);
            b.v.z = std::min(b.v.z, 0.6f), b.v = b.v * drag, b.w = b.w * drag;
        }
    }
    // Flesh does not swing for ever: what a joint joins comes to turn together, and all of him to rest.
    if (!touched_) landed_ = age_;
    const float lain = age_ - landed_;  // (in the air nothing stops him)
    const float stiff = std::min(1.0f, (3.0f + 5.0f * std::min(age_, 2.0f)) * h), settled = 1.4f * std::sqrt(std::max(scale_, 1.0f)), rest = 1 - std::min(1.0f, (lain > settled ? 3.0f * (lain - settled) : 0.0f) * h);
    // Nobody dies sitting up: while his trunk is upright it goes on over, the way it leans or the way the blow went.
    if (Body& b = bodies_[0]; lean_.length() > 0.5f && b.part == kTrunk) {
        const V3 up = turned(b.q, trunk_);
        const V3 to = flat(up).length() > 0.3f ? flat(up).normalized() : lean_;
        if (up.z > 0.3f) b.w += V3{0, 0, 1}.cross(to) * ((up.z - 0.3f) * 14 / std::sqrt(std::max(scale_, 1.0f)) * h), b.v += to * ((up.z - 0.3f) * 5 * h);
    }
    for (Body& b : bodies_) {
        if (b.up >= 0) {
            Body& up = bodies_[static_cast<size_t>(b.up)];
            const V3 d = (b.w - up.w) * (stiff * 0.5f);
            b.w = b.w - d, up.w += d * 0.35f;
        }
        if (b.part == kWeapon && lying(b) <= 0) {
            // No pole stands by itself: whichever way it leans, over it goes.
            const V3 axis = turned(b.q, b.along) * (turned(b.q, b.along).z < 0 ? -1.0f : 1.0f);
            const V3 to = flat(axis).length() > 0.02f ? flat(axis).normalized() : along_;
            if (axis.z > 0.9f && age_ > b.grip) b.w += V3{0, 0, 1}.cross(to) * (2.0f * h);
            continue;
        }
        b.v = V3{b.v.x * rest, b.v.y * rest, b.v.z}, b.w = b.w * rest;
    }
}

void Doll::step(float dt, const Floor& floor, const V3& toward) {
    if (asleep_ || bodies_.empty() || dt <= 0) return;
    if (lives_ && age_ > 0) pace_ = lerp(pace_, flat(toward - last_) * (1 / dt), std::min(1.0f, 12 * dt));
    last_ = toward;
    dt = std::min(dt, 0.13f);
    const int n = std::clamp(static_cast<int>(std::ceil(dt / kStep)), 1, 16);
    for (Body& b : bodies_) {
        const float d = 0.2f, gx = floor(b.x + V3{d, 0, 0}) - floor(b.x - V3{d, 0, 0}), gy = floor(b.x + V3{0, d, 0}) - floor(b.x - V3{0, d, 0});
        b.normal = V3{-gx / (2 * d), -gy / (2 * d), 1}.normalized();
        if (b.normal.z < 0.4f) b.normal = {0, 0, 1};  // (the edge of a deck is no slope)
    }
    for (Body& b : bodies_)
        if (b.sunk.empty())
            for (const V3& p : b.points) {
                const V3 at = b.x + turned(b.q, p);
                b.sunk.push_back(std::max(0.0f, floor(at) - at.z));
            }
    float fast = 0;
    for (int i = 0; i < n; ++i) {
        substep(dt / static_cast<float>(n), floor, toward);
        age_ += dt / static_cast<float>(n);
    }
    for (const Body& b : bodies_) fast = std::max(fast, std::max(b.v.length(), b.w.length() * 0.3f));
    still_ = fast < 0.12f ? still_ + dt : 0;
    if (still_ < 0.3f && age_ - landed_ < 7 && age_ < 20) return;
    // At rest: what is kept is only how he lies.
    std::vector<float> lies(base_.size());
    pose(lies.data());
    base_ = std::move(lies);
    Body only;
    only.x = middle();
    bodies_ = {only};
    std::fill(bodyOf_.begin(), bodyOf_.end(), 0);
    asleep_ = true;
}

void Doll::pose(float* out) const {
    if (asleep_) {
        std::copy(base_.begin(), base_.end(), out);
        return;
    }
    const V3 mid = middle();
    for (size_t k = 0; k < bodyOf_.size(); ++k) {
        const Body& b = bodies_[static_cast<size_t>(bodyOf_[k])];
        const float* p = &base_[k * kPoseFloats];
        float* o = out + k * kPoseFloats;
        for (int c = 0; c < 4; ++c) {
            V3 v{p[c], p[4 + c], p[8 + c]};
            if (c == 3) v = v - b.from;
            v = turned(b.q, v);
            if (c == 3) v += b.x - mid;
            o[c] = v.x, o[4 + c] = v.y, o[8 + c] = v.z;
        }
    }
}

float Doll::parted() const {
    float most = 0;
    for (const Body& b : bodies_)
        if (b.up >= 0) {
            const Body& up = bodies_[static_cast<size_t>(b.up)];
            most = std::max(most, ((up.x + turned(up.q, b.his)) - (b.x + turned(b.q, b.mine))).length());
        }
    return most;
}

float Doll::buried(const Floor& floor) const {
    float most = 0;
    for (const Body& b : bodies_)
        for (const V3& p : b.points) {
            const V3 at = b.x + turned(b.q, p);
            most = std::max(most, floor(at) - at.z);
        }
    return most;
}

namespace {
// Between two turns, the short way.
Quat between(const Quat& a, const Quat& b, float t) { return unit(mul(expOf(logOf(mul(b, inverse(a))) * t), a)); }
float eased(float t) { return t * t * (3 - 2 * t); }

// A bone's place as a stiff body has it: its turn and where its joint is.
struct Held {
    Quat q;
    V3 at;
};
void carried(const Held& by, const float* bone, float* out, bool back) {
    for (int c = 0; c < 4; ++c) {
        V3 v{bone[c], bone[4 + c], bone[8 + c]};
        if (back) v = turned(inverse(by.q), c == 3 ? v - by.at : v);
        else {
            v = turned(by.q, v);
            if (c == 3) v += by.at;
        }
        out[c] = v.x, out[4 + c] = v.y, out[8 + c] = v.z;
    }
}
}  // namespace

void rise(const Rig& rig, const float* lying, const V3& from, const float* standing, const V3& feet, float yaw, float t, const Floor& floor, float* out) {
    const size_t bones = rig.bodyOf.size(), n = rig.bodies.size();
    // As he will stand, by the world's axes from his feet.
    std::vector<float> stood(bones * kPoseFloats);
    const float c = std::cos(yaw), s = std::sin(yaw);
    for (size_t b = 0; b < bones; ++b) {
        const float* p = standing + b * kPoseFloats;
        float* o = &stood[b * kPoseFloats];
        for (int k = 0; k < 4; ++k) o[k] = c * p[k] - s * p[4 + k], o[4 + k] = s * p[k] + c * p[4 + k], o[8 + k] = p[8 + k];
    }
    t = inside(t, 0, 1);
    // On two legs: up onto his hands and knees by the middle of it, then to his feet.
    constexpr float kKnees = 0.5f;
    const bool kneels = rig.upright;
    const float down = kneels ? eased(inside(t / kKnees, 0, 1)) : eased(t), up = kneels ? eased(inside((t - kKnees) / (1 - kKnees), 0, 1)) : 1.0f;
    const V3 left{-s, c, 0};
    const auto kneeling = [&](int part) {  // how far each part is bent forward, on his hands and knees
        switch (part) {
            case kTrunk: return 1.05f;
            case kHead: return 0.45f;
            case kThighL: return -0.75f;
            case kThighR: return 0.10f;
            case kShinL: return 0.35f;
            case kShinR: return 1.55f;
            case kUpperArmL: case kUpperArmR: return -0.15f;
            case kForearmL: case kForearmR: return -0.25f;
            default: return 0.0f;
        }
    };
    std::vector<Held> lay(n), stand(n), now(n);
    for (size_t i = 0; i < n; ++i) {
        const Rig::Body& b = rig.bodies[i];
        lay[i] = {ofMatrix(lying + static_cast<size_t>(b.frame) * kPoseFloats), posed(lying, b.root, b.joint) + (from - feet)};
        stand[i] = {ofMatrix(&stood[static_cast<size_t>(b.frame) * kPoseFloats]), posed(stood.data(), b.root, b.joint)};
        // (Kneeling: the pose he will stand in, bent at the hips, the knees and the neck, by the world's left.)
        const Quat bent = kneels ? mul(expOf(left * (kneeling(b.part) * (1 - up))), stand[i].q) : stand[i].q;
        if (b.up < 0) {
            now[i].q = between(lay[i].q, bent, down);
            now[i].at = lerp(lay[i].at, stand[i].at, eased(t));
            continue;
        }
        // Each part turns against the one it hangs from, and hangs by its joint.
        const auto u = static_cast<size_t>(b.up);
        const Quat upBent = kneels ? mul(expOf(left * (kneeling(rig.bodies[u].part) * (1 - up))), stand[u].q) : stand[u].q;
        now[i].q = unit(mul(now[u].q, between(mul(inverse(lay[u].q), lay[i].q), mul(inverse(upBent), bent), down)));
        const V3 was = turned(inverse(lay[u].q), lay[i].at - lay[u].at), will = turned(inverse(stand[u].q), stand[i].at - stand[u].at);
        now[i].at = now[u].at + turned(now[u].q, lerp(was, will, down));
    }
    // What he dropped he takes up again as he gets onto his knees: from then on it goes with the hand that held it.
    for (size_t i = 0; i < n; ++i) {
        const int part = rig.bodies[i].part;
        if (part != kWeapon && part != kShield) continue;
        size_t hand = i;
        float nearest = 1e9f;
        for (size_t k = 0; k < n; ++k)
            if (const int p = rig.bodies[k].part; p == kForearmL || p == kForearmR)
                if (const float d = (stand[k].at - stand[i].at).length(); d < nearest) nearest = d, hand = k;
        if (hand == i) continue;
        const Quat turn = mul(now[hand].q, inverse(stand[hand].q));
        const Held held{unit(mul(turn, stand[i].q)), now[hand].at + turned(turn, stand[i].at - stand[hand].at)};
        const float taken = eased(inside((t - 0.15f) / 0.4f, 0, 1));
        now[i] = {between(lay[i].q, held.q, taken), lerp(lay[i].at, held.at, taken)};
    }
    // Every bone goes with its part; what little it moves within it, as he is about to stand.
    for (size_t k = 0; k < bones; ++k) {
        const auto b = static_cast<size_t>(rig.bodyOf[k]);
        float a[kPoseFloats], z[kPoseFloats], m[kPoseFloats];
        float lain[kPoseFloats];
        for (int f = 0; f < kPoseFloats; ++f) lain[f] = lying[k * kPoseFloats + static_cast<size_t>(f)];
        lain[3] += from.x - feet.x, lain[7] += from.y - feet.y, lain[11] += from.z - feet.z;
        carried(lay[b], lain, a, true), carried(stand[b], &stood[k * kPoseFloats], z, true);
        for (int f = 0; f < kPoseFloats; ++f) m[f] = a[f] + (z[f] - a[f]) * down;
        carried(now[b], m, out + k * kPoseFloats, false);
    }
    // The lowest of him on the ground, as it was when he lay and will be when he stands.
    const auto clear = [&](const float* pose, const V3& origin) {
        float least = 1e9f;
        for (const Rig::Body& b : rig.bodies) {
            if (b.part == kWeapon || b.part == kShield) continue;
            for (const Rig::Point& p : b.points) {
                const V3 at = origin + posed(pose, p.bone, p.at);
                least = std::min(least, at.z - floor(at));
            }
        }
        return least;
    };
    const float want = clear(lying, from) + (clear(stood.data(), feet) - clear(lying, from)) * eased(t), lift = want - clear(out, feet);
    for (size_t k = 0; k < bones; ++k) {
        const int part = rig.bodies[static_cast<size_t>(rig.bodyOf[k])].part;
        out[k * kPoseFloats + 11] += lift * (part == kWeapon || part == kShield ? eased(inside((t - 0.15f) / 0.4f, 0, 1)) : 1.0f);
    }
}

void tilt(float* pose, int bones, const V3& normal, float lift) {
    // The least turn that takes straight up to the normal.
    const V3 axis = V3{0, 0, 1}.cross(normal);
    const Quat q = unit({axis.x, axis.y, axis.z, 1 + normal.z});
    for (int b = 0; b < bones; ++b) {
        float* p = pose + b * kPoseFloats;
        for (int c = 0; c < 4; ++c) {
            const V3 v = turned(q, {p[c], p[4 + c], p[8 + c]});
            p[c] = v.x, p[4 + c] = v.y, p[8 + c] = v.z + (c == 3 ? lift : 0.0f);
        }
    }
}

}  // namespace illyria::game::ragdoll
