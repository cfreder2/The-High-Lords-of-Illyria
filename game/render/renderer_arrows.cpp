// The arrows near enough to be seen as things: a shaft with an iron head, a nock and three feathers, where the far ones are a
// streak (kArrowVs). Those on their way, those standing in the ground and in timber, and those left in men and their shields.
#include <algorithm>
#include <cmath>

#include "renderer.h"
#include "shaders.h"
#include "skinned.h"

namespace illyria::game {
using namespace skinned;

namespace {

constexpr int kLastMountPart = kWeapon - 1;  // (its legs are the last of its parts)
constexpr size_t kArrowFloats = 8;  // pos 3, dir 3, info 2

// A vertex of the arrow: along it from the nock (0) to the point (1) in units of its length, across it in metres; its normal
// (x along); and what it is of (0 shaft, 1 iron, 2 goose feather, 3 the cock feather, 4 the binding).
struct Corner {
    float at[3], normal[3], of;
};

std::vector<Corner> arrowMesh() {
    std::vector<Corner> out;
    const auto tri = [&](const Corner& a, const Corner& b, const Corner& c) { out.insert(out.end(), {a, b, c}); };
    // A length of it as a turned rod, round enough at six sides.
    const auto rod = [&](float x0, float r0, float x1, float r1, float of) {
        for (int i = 0; i < 6; ++i) {
            const float a = static_cast<float>(i) * 1.0471976f, b = a + 1.0471976f;
            const auto put = [&](float x, float r, float t) { return Corner{{x, r * std::cos(t), r * std::sin(t)}, {0.0f, std::cos(t), std::sin(t)}, of}; };
            const Corner p = put(x0, r0, a), q = put(x0, r0, b), s = put(x1, r1, b), t = put(x1, r1, a);
            tri(p, q, s), tri(p, s, t);
        }
    };
    rod(0.0f, 0.0085f, 0.025f, 0.0085f, 4);
    rod(0.025f, 0.0065f, 0.9f, 0.0075f, 0);
    rod(0.225f, 0.0082f, 0.245f, 0.0082f, 4);
    rod(0.885f, 0.0105f, 0.925f, 0.0085f, 1);  // the head's socket
    // The head: a barbed blade, thick down its middle, and a rib across it.
    for (int turn = 0; turn < 2; ++turn) {
        const float w = turn == 0 ? 0.021f : 0.0075f;
        for (const float side : {1.0f, -1.0f})
            for (const float face : {1.0f, -1.0f}) {
                const auto put = [&](float x, float y, float z) {
                    const float n = 0.94f * face, e = 0.34f * side;
                    return turn == 0 ? Corner{{x, y, z}, {0.1f, e, n}, 1} : Corner{{x, z, y}, {0.1f, n, e}, 1};
                };
                tri(put(0.915f, 0, 0.0042f * face), put(0.9f, side * w, 0), put(1.0f, 0, 0));
            }
    }
    // Three vanes, cut low at the front and high behind.
    for (int i = 0; i < 3; ++i) {
        const float t = 1.5707963f + static_cast<float>(i) * 2.0943951f, c = std::cos(t), s = std::sin(t), of = i == 0 ? 3.0f : 2.0f;
        const auto put = [&](float x, float r) { return Corner{{x, r * c, r * s}, {0, -s, c}, of}; };
        const float xs[4] = {0.035f, 0.06f, 0.15f, 0.23f}, tall[4] = {0.024f, 0.034f, 0.026f, 0.007f};
        for (int k = 0; k < 3; ++k) {
            const Corner a = put(xs[k], 0.005f), b = put(xs[k + 1], 0.005f), d = put(xs[k + 1], tall[k + 1]), e = put(xs[k], tall[k]);
            tri(a, b, d), tri(a, d, e);
        }
    }
    return out;
}

V3 posedPoint(const float* pose, int bone, const V3& p) {
    const float* b = pose + bone * kPoseFloats;
    return {b[0] * p.x + b[1] * p.y + b[2] * p.z + b[3], b[4] * p.x + b[5] * p.y + b[6] * p.z + b[7], b[8] * p.x + b[9] * p.y + b[10] * p.z + b[11]};
}

uint32_t stir(uint32_t v) {
    v = (v ^ (v >> 16)) * 0x45d9f3bu;
    v = (v ^ (v >> 16)) * 0x45d9f3bu;
    return v ^ (v >> 16);
}
float part01(uint32_t v) { return static_cast<float>(stir(v) & 0xFFFFu) / 65535.0f; }

}  // namespace

void Renderer::makeArrows() {
    makeBatch(nearArrows_, {3, 3, 2}, 0);
    const std::vector<Corner> mesh = arrowMesh();
    arrowCorners_ = static_cast<GLsizei>(mesh.size());
    glGenBuffers(1, &arrowMesh_);
    glBindVertexArray(nearArrows_.vao);
    glBindBuffer(GL_ARRAY_BUFFER, arrowMesh_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.size() * sizeof(Corner)), mesh.data(), GL_STATIC_DRAW);
    const int sizes[3] = {3, 3, 1}, starts[3] = {0, 12, 24};
    for (int i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(static_cast<GLuint>(3 + i));
        glVertexAttribPointer(static_cast<GLuint>(3 + i), sizes[i], GL_FLOAT, GL_FALSE, sizeof(Corner), reinterpret_cast<const void*>(static_cast<uintptr_t>(starts[i])));
    }
    glBindVertexArray(0);
}

void Renderer::uploadArrows(const Battle& battle, const Camera& camera, const std::vector<float>& arrows) {
    uploadDynamic(flyingArrows_, arrows);
    // Near: where its length covers kArrowNear pixels and more (the same test as the shaders', and a little over).
    const float perMetre = 2.0f * std::tan(Camera::kFovY / 2) / camera.height();
    const float reach = shaders::kArrowNearPx / perMetre * 1.05f;
    const V3 eye = camera.eye();
    nearArrowData_.clear();
    const auto close = [&](const V3& p) {
        const V3 d = p - eye;
        return d.x * d.x + d.y * d.y + d.z * d.z < reach * reach;
    };
    for (size_t i = 0; i + kArrowFloats <= arrows.size(); i += kArrowFloats)
        if (close({arrows[i], arrows[i + 1], arrows[i + 2]})) nearArrowData_.insert(nearArrowData_.end(), arrows.begin() + static_cast<long>(i), arrows.begin() + static_cast<long>(i + kArrowFloats));
    for (const sim::Remain& r : battle.world().remains()) {
        if (r.kind != sim::RemainKind::Arrow) continue;
        V3 pos = toV3(r.pos);
        if (!close(pos)) continue;
        const V3 dir = toV3(r.dir);
        const float state = landedArrow(battle, pos, dir);
        nearArrowData_.insert(nearArrowData_.end(), {pos.x, pos.y, pos.z, dir.x, dir.y, dir.z, static_cast<float>(r.tick) / static_cast<float>(sim::kTicksPerSecond), state});
    }
    uploadDynamic(nearArrows_, nearArrowData_);
}

// Whether what an arrow up at `p` was stuck in has come down since: a tree burnt or blown over, or works broken. (It fell with it.)
static bool heldByWhatFell(const sim::World& w, const V3& p) {
    const auto& obstacles = w.region()->obstacles();
    for (const sim::SceneryFire& f : w.sceneryFires()) {
        if (f.state == sim::SceneryFire::State::Burning) continue;
        const sim::Obstacle& o = obstacles[f.obstacle];
        const V3 at = toV3(o.pos);
        const float reach = static_cast<float>(o.radius.toDouble()) + 0.5f;
        if ((at.x - p.x) * (at.x - p.x) + (at.y - p.y) * (at.y - p.y) < reach * reach) return true;
    }
    for (const sim::WorkState& k : w.works()) {
        if (k.standing()) continue;
        const V3 a = toV3(k.def.a), ab = toV3(k.def.b) - a;
        const float len2 = ab.x * ab.x + ab.y * ab.y;
        const float t = len2 > 0 ? std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2, 0.0f, 1.0f) : 0.0f;
        const float dx = a.x + ab.x * t - p.x, dy = a.y + ab.y * t - p.y;
        if (dx * dx + dy * dy < 2.5f * 2.5f) return true;
    }
    return false;
}

float Renderer::landedArrow(const Battle& battle, V3& pos, const V3& dir) {
    // Embedded in a tree or wall, stuck in the ground, or lying loose: on the ground, as it is now, the men stand on (the height
    // map the shaders read is the battlefield's alone, and over a Conquest's land had arrows hang in the air, or under it).
    const float ground = battle.heightAt(pos.x, pos.y);
    if (pos.z > ground + 0.3f && !heldByWhatFell(battle.world(), pos)) return 4.0f;
    pos.z = ground;
    return dir.z < -0.2f ? 1.0f : 2.0f;
}

void Renderer::drawArrows(const Camera& camera, double timeSeconds, float gameSeconds) {
    setCommon(arrow_, camera, timeSeconds, gameSeconds);
    for (Batch* b : {&remainArrows_, &flyingArrows_}) {
        if (b->count == 0) continue;
        glBindVertexArray(b->vao);
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, b->count);
    }
    if (nearArrows_.count == 0) return;
    setCommon(arrowNear_, camera, timeSeconds, gameSeconds);
    glBindVertexArray(nearArrows_.vao);
    drawArrays(GL_TRIANGLES, 0, arrowCorners_, nearArrows_.count);
}

// The skin nearest to where an arrow going `way` (in his own frame) goes in at `share` of his height; `shield`: of his shield,
// on its outer face.
const Skin* Renderer::struckSkin(const skinned::Model& m, const V3& way, float share, uint32_t seed, bool shield) {
    const Skin* best = nullptr;
    float bestCost = 1e9f;
    for (size_t k = 0; k < m.skin.size(); ++k) {
        const Skin& q = m.skin[k];
        if (shield != (q.part == kShield)) continue;
        if (q.part == kWeapon || q.part == kWingL || q.part == kWingR || q.part == kTail) continue;
        const V3 n{q.normal[0], q.normal[1], q.normal[2]}, at{q.at[0], q.at[1], q.at[2]};
        float cost;
        if (shield) cost = (n.x * at.x + n.y * at.y > 0 ? 0.0f : 2.0f) + part01(seed + static_cast<uint32_t>(k) * 2654435761u);
        else cost = 3.0f * std::fabs(at.z / m.height - share) + 0.9f * n.dot(way) + 0.5f * part01(seed + static_cast<uint32_t>(k) * 3u) +
                    (q.part == kTrunk || q.part == kMount ? 0.0f : 0.25f);
        if (cost < bestCost) bestCost = cost, best = &q;
    }
    return best;
}

void Renderer::pushShaft(const Shaft& a, const float* pose, const V3& middle, float yaw, bool bleeds, std::vector<float>& arrows) {
    const float c = std::cos(yaw), n = std::sin(yaw);
    const V3 at = posedPoint(pose, a.bone, a.at), to = posedPoint(pose, a.bone, a.at + a.way) - at;
    V3 world = middle + V3{c * at.x - n * at.y, n * at.x + c * at.y, at.z};
    const V3 dir = V3{c * to.x - n * to.y, n * to.x + c * to.y, to.z}.normalized();
    if (!a.shield) world += dir * 0.06f;
    arrows.insert(arrows.end(), {world.x, world.y, world.z, dir.x, dir.y, dir.z, static_cast<float>(a.tick) / static_cast<float>(sim::kTicksPerSecond), (a.shield || !bleeds ? 4.0f : 5.0f) + a.die});
}

void Renderer::pushBodyArrows(const Soldier& s, const Battle& battle, const ManView& v, const V3& middle, float yaw, const float* pose, std::vector<float>& arrows) {
    const sim::Unit& u = *v.unit;
    const skinned::Model& m = s.model;
    if (m.skin.empty()) return;
    const std::vector<Battle::Lodged>& in = battle.lodged(v.index);
    const auto known = shafts_.find(u.id);
    if (in.empty() && u.shieldArrows == 0 && !(u.death.arrowPinned && !v.alive)) {
        if (known != shafts_.end()) shafts_.erase(known);
        return;
    }
    Shafts& his = known != shafts_.end() ? known->second : shafts_[u.id];
    const uint32_t gen = battle.world().generation(u.id);
    if (his.generation != gen || his.lodged > in.size() || his.shield > static_cast<size_t>(u.shieldArrows)) his = {}, his.generation = gen, his.body = v.body;
    const auto add = [&](const V3& way, float share, uint32_t seed, float after, uint32_t tick, bool shield) {
        const Skin* q = struckSkin(m, way, share, seed, shield);
        if (q == nullptr) return;
        V3 to = way;
        if (shield) {
            // Square to its face, near enough, and dropping.
            to = V3{-q->normal[0], -q->normal[1], -q->normal[2]};
            to = (to + V3{0.5f * (part01(seed + 5) - 0.5f), 0.5f * (part01(seed + 6) - 0.5f), -0.3f * part01(seed + 7)}).normalized();
        }
        his.all.push_back({tick, q->bone, {q->at[0], q->at[1], q->at[2]}, to, after, shield, arrowDie(seed), q->part});
    };
    if (his.body != v.body) {
        // Out of the saddle, he is another model, with other bones in other places: what stood in his mount went with it
        // (pushMounts), and what stood in him and his shield is given its place again.
        std::vector<Shaft> old;
        std::swap(old, his.all);
        his.body = v.body;
        uint32_t k = 0;
        for (const Shaft& a : old)
            if (a.part < skinned::kMount || a.part > kLastMountPart) add(a.way, 0.45f + 0.35f * part01(u.id * 977u + k), u.id * 7919u + k * 104729u, a.after, a.tick, a.shield), ++k;
    }
    for (; his.lodged < in.size(); ++his.lodged) {
        const Battle::Lodged& l = in[his.lodged];
        if (l.mounted && u.afoot) continue;  // (his mount's, and he was not seen in the saddle)
        add(l.way.normalized(), l.share, u.id * 7919u + static_cast<uint32_t>(his.lodged) * 104729u, 0, l.tick, false);
    }
    for (; his.shield < static_cast<size_t>(u.shieldArrows); ++his.shield) add({-1, 0, 0}, 0.5f, u.id * 6287u + static_cast<uint32_t>(his.shield) * 15731u, 0, battle.world().tick(), true);
    const float c = std::cos(yaw), n = std::sin(yaw);
    if (!v.alive && u.death.arrowPinned && !his.dead) {
        // Shot down: the rest of the flight that killed him, up and down him, one after another.
        his.dead = true;
        const V3 w = toV3(u.death.arrowDir), d{c * w.x + n * w.y, -n * w.x + c * w.y, w.z};
        const int count = 2 + static_cast<int>(stir(u.id * 31u) % 4) + (m.height > 2.6f ? 3 : 0);
        for (int i = static_cast<int>(in.size()); i < count; ++i) {
            const uint32_t h = u.id * 7919u + static_cast<uint32_t>(i + 40) * 104729u;
            const float aside = (part01(h + 1) - 0.5f) * 0.9f, ca = std::cos(aside), sa = std::sin(aside);
            add(V3{d.x * ca - d.y * sa, d.x * sa + d.y * ca, d.z - 0.25f * part01(h + 2)}.normalized(), 0.35f + 0.55f * part01(h), h, 0.05f + 0.13f * static_cast<float>(i) + 0.08f * part01(h + 4), 0, false);
        }
    }
    const uint32_t gone = v.alive ? 0 : missing(s, u);
    for (const Shaft& a : his.all) {
        if (!v.alive && v.died < a.after) continue;
        if (gone != 0 && !m.cuts.empty() && (gone & bit(m.cuts[static_cast<size_t>(a.bone)].part))) continue;
        pushShaft(a, pose, middle, yaw, u.stats.bleeds, arrows);
    }
}

}  // namespace illyria::game
