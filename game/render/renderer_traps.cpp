// The set pieces (docs/GAME_DESIGN.md, "Set pieces"; sim world_traps.cpp): boulders chocked on a brow, stacked trunks, racked
// powder kegs, standing stones upright, falling and fallen; and the trunks and kegs that are on their way.
#include <algorithm>
#include <cmath>

#include "renderer.h"

namespace illyria::game {

namespace {

void put(std::vector<float>& out, const V3& p, const float q[4], const V3& s, const V3& tint) {
    out.insert(out.end(), {p.x, p.y, p.z, q[0], q[1], q[2], q[3], s.x, s.y, s.z, tint.x, tint.y, tint.z});
}
struct Quat {
    float q[4];
};
Quat about(const V3& axis, float angle) {
    const float s = std::sin(angle / 2);
    return {{axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)}};
}
// a after b.
Quat mul(const Quat& a, const Quat& b) {
    const float *p = a.q, *q = b.q;
    return {{p[3] * q[0] + p[0] * q[3] + p[1] * q[2] - p[2] * q[1], p[3] * q[1] - p[0] * q[2] + p[1] * q[3] + p[2] * q[0],
             p[3] * q[2] + p[0] * q[1] - p[1] * q[0] + p[2] * q[3], p[3] * q[3] - p[0] * q[0] - p[1] * q[1] - p[2] * q[2]}};
}
float rnd(uint32_t k) {
    k = (k ^ 61) ^ (k >> 16);
    k *= 0x27d4eb2du;
    k ^= k >> 15;
    return static_cast<float>(k & 0xFFFF) / 65535.0f;
}

constexpr float kShadow = 1;  // the decals' shadow (renderer.cpp kDecalShadow)
constexpr V3 kUp{0, 0, 1};
constexpr float kLogR = 0.35f, kLogHalf = 2.4f, kKegH = 0.95f;

}  // namespace

void Renderer::uploadTraps(const Battle& battle, float gameSeconds, std::vector<float>& boulders, std::vector<float>& decals) {
    kegData_.clear(), trunkData_.clear(), columnData_.clear();
    const auto shadow = [&](const V3& at, float r) { decals.insert(decals.end(), {at.x, at.y, battle.heightAt(at.x, at.y), 0, r, 0, kShadow, 0, 1, 0, 0}); };
    uint32_t seed = 11;
    for (const sim::Trap& t : battle.world().traps()) {
        seed += 97;
        const V3 at = toV3(t.pos), d = toV3(t.dir), side{-d.y, d.x, 0};
        const float yaw = std::atan2(d.y, d.x);
        const Quat along = about(kUp, yaw), acrossQ = about(kUp, yaw + 1.5707963f);
        const auto ground = [&](V3 p) { return V3{p.x, p.y, battle.heightAt(p.x, p.y)}; };
        const int left = t.count - t.loosed;
        // Two stakes and a beam hold it back, until it is let go.
        const auto chock = [&](float ahead, float half) {
            if (!t.ready()) return;
            for (float s : {-1.0f, 1.0f}) {
                const V3 p = ground(at + d * ahead + side * (s * half * 0.8f));
                const Quat lean = mul(about(side, -1.2f), Quat{{0, 0, 0, 1}});
                put(trunkData_, p + V3{0, 0, 0.45f}, mul(lean, along).q, {0.75f, 0.09f, 0.09f}, {1.1f, 1.0f, 0.9f});
            }
            put(trunkData_, ground(at + d * (ahead - 0.15f)) + V3{0, 0, 0.55f}, acrossQ.q, {half, 0.12f, 0.12f}, {1.15f, 1.05f, 0.9f});
        };
        switch (t.kind) {
            case sim::Trap::Kind::Rocks: {
                static constexpr float kPlace[9][3] = {{0, 0, 0}, {0, 1.15f, 0}, {0, -1.15f, 0}, {-1.0f, 0.6f, 0}, {-1.0f, -0.6f, 0}, {-0.5f, 0.1f, 0.85f}, {-0.4f, 1.0f, 0.8f}, {-0.5f, -0.9f, 0.8f}, {-1.4f, 0, 0.8f}};
                for (int k = 0; k < left; ++k) {
                    const V3 p = ground(at + d * kPlace[k][0] + side * kPlace[k][1]);
                    const Quat q = mul(about(kUp, rnd(seed + static_cast<uint32_t>(k)) * 6.28f), about({1, 0, 0}, rnd(seed * 3 + static_cast<uint32_t>(k)) * 6.28f));
                    put(boulders, p + V3{0, 0, 0.5f + kPlace[k][2]}, q.q, {1.15f, 1.15f, 1.15f}, {1, 1, 1});
                }
                if (left > 0) shadow(at, 2.4f);
                chock(0.95f, 2.0f);
                break;
            }
            case sim::Trap::Kind::Giant:
                if (left > 0) {
                    put(boulders, at + V3{0, 0, 1.4f}, about({0.6f, 0.8f, 0}, rnd(seed) * 6.28f).q, {3.05f, 3.05f, 3.05f}, {1.02f, 0.99f, 0.95f});
                    shadow(at, 2.6f);
                }
                chock(1.6f, 1.3f);
                break;
            case sim::Trap::Kind::Logs: {
                // Three, two and one, the top gone first.
                static constexpr float kPlace[9][2] = {{0, 0}, {-0.72f, 0}, {0.72f, 0}, {-0.36f, 0.6f}, {0.36f, 0.6f}, {0, 1.2f}, {-1.44f, 0}, {-1.08f, 0.6f}, {-0.72f, 1.2f}};
                for (int k = 0; k < left; ++k) {
                    const V3 p = ground(at + d * kPlace[k][0]) + V3{0, 0, kLogR + kPlace[k][1]};
                    const float tone = 1.65f + 0.4f * rnd(seed + static_cast<uint32_t>(k) * 5);
                    put(trunkData_, p + side * (0.25f * (rnd(seed * 7 + static_cast<uint32_t>(k)) - 0.5f)), acrossQ.q, {kLogHalf, kLogR, kLogR}, {tone, tone, tone});
                }
                if (left > 0) shadow(at, 2.6f);
                chock(1.3f, 2.2f);
                break;
            }
            case sim::Trap::Kind::Kegs: {
                // On their sides, in a row on two rails, ready to roll.
                for (int k = 0; k < left; ++k) {
                    const float off = (static_cast<float>(k % 3) - 1) * 1.05f;
                    const V3 p = ground(at + side * off - d * (k >= 3 ? 0.85f : 0.0f)) + V3{0, 0, 0.6f + (k >= 6 ? 0.75f : 0)};
                    put(kegData_, p, mul(acrossQ, about({0, 1, 0}, 1.5707963f)).q, {kKegH, kKegH, kKegH}, {1, 1, 1});
                }
                for (float s : {-1.0f, 0.0f, 1.0f}) put(trunkData_, ground(at + side * (s * 1.5f) - d * 0.4f) + V3{0, 0, 0.12f}, along.q, {1.5f, 0.1f, 0.1f}, {1.05f, 0.95f, 0.85f});
                if (left > 0) shadow(at, 2.0f);
                chock(0.75f, 1.8f);
                break;
            }
            case sim::Trap::Kind::Column: {
                const float h = static_cast<float>(t.height.toDouble()), foot = 1.15f;
                const V3 tint{0.9f + 0.15f * rnd(seed), 0.92f + 0.1f * rnd(seed), 0.92f};
                const Quat turn = about(kUp, rnd(seed * 5) * 6.28f);
                if (!t.fallen) {
                    float fall = 0;
                    if (!t.ready()) {
                        // Slowly, then all at once.
                        const float now = (static_cast<float>(battle.world().tick()) - static_cast<float>(t.sprung)) / static_cast<float>(sim::kColumnFallTicks);
                        fall = 1.5f * std::pow(std::clamp(now, 0.0f, 1.0f), 2.6f);
                    }
                    put(columnData_, at - V3{0, 0, 0.3f}, mul(about(side, fall), turn).q, {foot, foot, h + 0.3f}, tint);
                    shadow(at, 1.9f);
                } else {
                    // Lying in three lengths, broken across, each a little its own way; its stump where it stood.
                    put(columnData_, at - V3{0, 0, 0.3f}, turn.q, {foot, foot, 0.9f}, tint * 0.9f);
                    for (int k = 0; k < 3; ++k) {
                        const float from = 1.2f + (h - 1.2f) * static_cast<float>(k) / 3, len = (h - 1.2f) / 3 - 0.35f;
                        const V3 a = ground(at + d * from), b = ground(at + d * (from + len));
                        const float pitch = 1.5707963f - std::atan2(b.z - a.z, len);
                        const Quat lie = mul(about(kUp, 0.16f * (rnd(seed + static_cast<uint32_t>(k) * 31) - 0.5f)), mul(about(side, pitch), turn));
                        put(columnData_, a + V3{0, 0, foot * 0.72f}, lie.q, {foot * 0.92f, foot * 0.92f, len}, tint * (0.92f + 0.05f * static_cast<float>(k)));
                        shadow((a + b) * 0.5f, 2.0f);
                    }
                }
                break;
            }
        }
    }
    battle.forEachProjectile([&](const sim::Projectile& p, const V3& pos, const V3& vel) {
        const bool keg = p.body == sim::Projectile::Body::Keg, log = p.body == sim::Projectile::Body::Log && p.kind == sim::ProjectileKind::Stone;
        if (!keg && !log) return;
        const float flat = std::sqrt(vel.x * vel.x + vel.y * vel.y);
        // Lying, it lies as it came to rest: about the way it last went (none: its own, by its number).
        const float yaw = flat > 0.05f ? std::atan2(vel.y, vel.x) : rnd(p.id) * 6.28f;
        const float spin = static_cast<float>(p.rolled.toDouble()) / (log ? kLogR : 0.38f);
        const Quat acrossQ = about(kUp, yaw + 1.5707963f);
        if (log) {
            const Quat q = p.resting ? mul(about(kUp, trunkYaw(p.id, yaw, false)), about({1, 0, 0}, spin)) : mul(about(kUp, trunkYaw(p.id, yaw + 1.5707963f, true)), about({1, 0, 0}, spin));
            put(trunkData_, pos + V3{0, 0, p.resting ? kLogR * 0.8f : kLogR}, q.q, {kLogHalf, kLogR, kLogR}, {1, 1, 1});
            shadow(pos, 1.6f);
            return;
        }
        if (p.resting && p.rolled == sim::Fixed::zero()) {  // set down on its end
            put(kegData_, pos + V3{0, 0, kKegH / 2}, about(kUp, rnd(p.id) * 6.28f).q, {kKegH, kKegH, kKegH}, {1, 1, 1});
        } else {
            const float lit = p.fuse > 0 ? 1.0f + 0.35f * std::sin(gameSeconds * 22.0f) : 1.0f;
            const Quat on = mul(acrossQ, mul(about({1, 0, 0}, spin), about({0, 1, 0}, 1.5707963f)));
            put(kegData_, pos + V3{0, 0, 0.38f}, on.q, {kKegH, kKegH, kKegH}, {lit, lit, lit});
        }
        shadow(pos, 0.75f);
    });
    if (trunkYaws_.size() > 256) trunkYaws_.clear();
    uploadMeshInstances(kegs_, kegData_);
    uploadMeshInstances(trunks_, trunkData_);
    uploadMeshInstances(columns_, columnData_);
}

float Renderer::trunkYaw(uint32_t id, float yaw, bool moving) {
    // Which way a trunk lies when it has stopped is the way it last rolled.
    if (moving) return trunkYaws_[id] = yaw;
    const auto it = trunkYaws_.find(id);
    return it != trunkYaws_.end() ? it->second : yaw;
}

}  // namespace illyria::game
