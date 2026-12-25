// What battle leaves of a 3D soldier (renderer_soldiers.cpp): the limb a blade took off him and the stump it left, the
// pieces a blast tore him into, the arrows standing in the body that fell with them. Presentation only: the sim says who
// lost what (world_death.cpp) and where its flying parts and remains are; which side's arm it was, where on him the
// arrows went in and the smaller scraps are made up here, the same each time from the soldier's id.
//
// A piece is the whole model with every bone it does not have drawn to a point at the cut (skinned::carve), one more row
// of bones and one more instance of the same mesh. Where the soldiers are too small to be models it is a piece of the
// sheet's picture, as before (renderer_gibs.cpp).
#include <algorithm>
#include <cmath>

#include "renderer.h"

namespace illyria::game {

using namespace skinned;  // (but a Model here is his, not the renderer's own)

namespace {

constexpr float kTau = 6.2831853f;
constexpr size_t kMaxScraps = 700;
constexpr float kScrapSeconds = 150;  // and then it sinks into the ground

const V3 kMeat{0.36f, 0.025f, 0.02f}, kGristle{0.55f, 0.10f, 0.08f}, kBonePale{0.80f, 0.74f, 0.62f};

uint32_t mixed(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    return v ^ (v >> 16);
}
float unit(uint32_t v) { return static_cast<float>(mixed(v) & 0xFFFF) / 65535.0f; }

void put(std::vector<float>& out, const V3& pos, const float q[4], const V3& scale, const V3& tint) {
    out.insert(out.end(), {pos.x, pos.y, pos.z, q[0], q[1], q[2], q[3], scale.x, scale.y, scale.z, tint.x, tint.y, tint.z});
}
// The turn that lays x along d.
void along(const V3& d, float q[4]) {
    const V3 to = d.normalized();
    if (to.x < -0.9999f) {
        q[0] = q[1] = q[3] = 0, q[2] = 1;
        return;
    }
    const float n = std::sqrt(2 * (1 + to.x));
    q[0] = 0, q[1] = -to.z / n, q[2] = to.y / n, q[3] = n / 2;
}
V3 v3(const float* p) { return {p[0], p[1], p[2]}; }
V3 posedAt(const float* pose, int bone, const V3& p) {
    const float* b = pose + bone * kPoseFloats;
    return {b[0] * p.x + b[1] * p.y + b[2] * p.z + b[3], b[4] * p.x + b[5] * p.y + b[6] * p.z + b[7], b[8] * p.x + b[9] * p.y + b[10] * p.z + b[11]};
}

int kindOf(sim::RemainKind k) { return k == sim::RemainKind::Arm ? 0 : k == sim::RemainKind::Leg ? 1 : 2; }

// Blown apart he comes to these, in this order, after his head, his trunk and his four limbs: the first gobbets the sim
// throws are they, and what it throws no gobbet for the renderer throws itself (tearApart).
constexpr int kSpoils[] = {kMount, kMountHead, kWeapon, kShield, kWingL, kWingR, kTail, kMountLegs, kMountLegs + 6, kMountLegs + 2, kMountLegs + 4};
uint32_t spoil(const skinned::Model& m, int nth) {
    for (int p : kSpoils)
        if ((m.parts & bit(p)) && nth-- == 0) return p == kMount ? bit(p) : limb(m, p);
    return 0;
}
int spoils(const skinned::Model& m) {
    int n = 0;
    for (int p : kSpoils) n += (m.parts & bit(p)) != 0;
    return n;
}

}  // namespace

uint32_t Renderer::cutPick(sim::EntityId id) { return mixed(static_cast<uint32_t>(id) * 2654435761u); }

uint32_t Renderer::missing(const Soldier& s, const sim::Unit& u) {
    if (u.alive() || u.death.kind != sim::DeathKind::Severed || u.death.severed == sim::RemainKind::None) return 0;
    return severed(s.model, kindOf(u.death.severed), cutPick(u.id));
}

uint32_t Renderer::partsOf(const Soldier& s, const GibLook& g) {
    const skinned::Model& m = s.model;
    using K = sim::RemainKind;
    if (m.cuts.empty()) return 0;
    if (g.cut) return severed(m, kindOf(g.sliced), g.pick);
    const auto has = [&](int part) { return m.parts & bit(part) ? limb(m, part) : 0u; };
    switch (g.kind) {
        case K::Head: return has(kHead);
        case K::Torso: return bit(kTrunk);
        case K::Arm: return has(g.nth % 2 ? kUpperArmR : kUpperArmL);
        case K::Leg: return has(g.nth % 2 ? kThighR : kThighL);
        case K::Chunk: return spoil(m, g.nth);
        case K::Blade: return has(kWeapon);
        case K::Bone: {  // the bloodless come apart into these, one after another
            constexpr int first[] = {kHead, kTrunk, kUpperArmL, kUpperArmR, kThighL, kThighR};
            if (g.nth < 6) return first[g.nth] == kTrunk ? bit(kTrunk) : has(first[g.nth]);
            return spoil(m, g.nth - 6);
        }
        default: return 0;
    }
}

void Renderer::pushStumps(const Soldier& s, uint32_t keep, const float* pose, const V3& pos, float yaw, bool dry, GoreLists& out) const {
    const skinned::Model& m = s.model;
    const float c = std::cos(yaw), n = std::sin(yaw);
    const auto world = [&](const V3& p) { return V3{c * p.x - n * p.y, n * p.x + c * p.y, p.z}; };
    for (int p = 0; p < kParts; ++p) {
        const int up = (m.parts & bit(p)) ? hangsFrom(m, p) : -1;
        if (up < 0 || !(m.parts & bit(up)) || ((keep >> p) & 1) == ((keep >> up) & 1)) continue;
        const auto piece = s.pieces.find(limb(m, p));
        if (piece == s.pieces.end() || piece->second.vertices < 3) continue;
        const int root = m.rootOf[p];
        const V3 joint = v3(m.cuts[root].joint), at = posedAt(pose, root, joint);
        V3 out3 = posedAt(pose, root, v3(piece->second.centre)) - at;
        if (keep & bit(p)) out3 = out3 * -1.0f;  // the limb's own end looks back at the body
        const V3 d = world(out3).normalized(), here = pos + world(at);
        const float g = std::min(m.girth[p], 0.09f * m.height);  // (a beast's haunch is no ball of flesh)
        float q[4];
        along(d, q);
        if (!dry) {
            // (The drawn-in skin is the stump's face; this only fills it out round the bone.)
            put(out.spheres, here - d * (g * 0.12f), q, {g * 0.7f, g * 1.1f, g * 1.1f}, kMeat);
            put(out.spheres, here + d * (g * 0.08f), q, {g * 0.45f, g * 0.6f, g * 0.6f}, kGristle);
        }
        put(out.capsules, here + d * (g * 0.32f), q, {g * 1.3f, g * 0.36f, g * 0.36f}, kBonePale);
    }
}

bool Renderer::pushPiece(int type, uint8_t owner, uint32_t parts, const V3& pos, float heading, float tumble, float down, bool dry, GoreLists& out) {
    const Soldier* s = soldierFor(type);
    if (!s) return false;
    if (soldierPx_ * s->model.height / std::max((pos - soldierEye_).length(), 0.1f) < 12) return false;  // his fellows are pictures there: so is it
    const auto it = s->pieces.find(parts);
    if (it == s->pieces.end() || it->second.vertices < 3) return false;
    const Piece& piece = it->second;
    const float px = 2 * piece.half[0] * soldierPx_ / std::max((pos - soldierEye_).length(), 0.1f);
    if (px < 3) return true;
    if (soldierRows_ >= kMaxRows) return false;
    // Its longest axis along the ground, its thinnest up, then turned end over end and about.
    const float ch = std::cos(heading), sh = std::sin(heading), ct = std::cos(tumble), st = std::sin(tumble);
    const float w[3][3] = {{ch * ct, -sh, ch * st}, {sh * ct, ch, sh * st}, {-st, 0, ct}};
    float r[3][3], reach = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r[i][j] = w[i][0] * piece.axes[0][j] + w[i][1] * piece.axes[1][j] + w[i][2] * piece.axes[2][j];
    for (int a = 0; a < 3; ++a) reach += std::fabs(w[2][a]) * piece.half[a];
    const V3 at = pos + V3{0, 0, reach * 0.8f};  // (resting on what it is made of, not on the corner of its box)
    // Lying on a slope it lies along it, stiff.
    V3 slope{0, 0, 1};
    if (down > 0 && ground_ && std::fabs(pos.z - ground_->heightAt(pos.x, pos.y)) < 0.5f) {
        const float d = std::max(piece.half[0], 0.2f);
        slope = V3{-(ground_->heightAt(pos.x + d, pos.y) - ground_->heightAt(pos.x - d, pos.y)) / (2 * d) * down,
                   -(ground_->heightAt(pos.x, pos.y + d) - ground_->heightAt(pos.x, pos.y - d)) / (2 * d) * down, 1}.normalized();
    }
    float* row = newRow(s->model.bones);
    piecePose(s->model, piece, parts, r, row);
    ragdoll::tilt(row, s->model.bones, slope, 0);
    // The stumps are where the bones are before the rest of him is drawn in to them: a rigid turn, so any bone's will do.
    std::vector<float>& rigid = poseScratch_;
    rigid.resize(static_cast<size_t>(s->model.bones) * kPoseFloats);
    piecePose(s->model, piece, s->model.parts, r, rigid.data());
    ragdoll::tilt(rigid.data(), s->model.bones, slope, 0);
    if (px > 14) pushStumps(*s, parts, rigid.data(), at, 0, dry, out);
    const int lod = std::min(std::max(lodFor(px) + 1, 1), static_cast<int>(s->lods.size()) - 1);
    std::vector<float>& g = soldierGroups_[{static_cast<int>(soldierModel(type)), manSide(owner), lod}];
    g.insert(g.end(), {at.x, at.y, at.z, 0, static_cast<float>(soldierRows_ - 1), 0, 0, dry ? -1.0f : 0.8f});
    return true;
}

void Renderer::pushFlesh(uint32_t seed, float size, const V3& pos, float turn, GoreLists& out) {
    // A gobbet: two lumps grown into one, and now and then the bone they were on.
    const float a = unit(seed) * kTau + turn, b = unit(seed + 1) * kTau + turn * 0.7f;
    float q[4], p[4];
    const V3 d{std::cos(a) * std::cos(b * 0.5f), std::sin(a) * std::cos(b * 0.5f), std::sin(b * 0.5f)};
    along(d, q);
    along(V3{-d.y, d.x, 0.3f}, p);
    const V3 at = pos + V3{0, 0, size * 0.28f};
    const float dark = 0.75f + 0.5f * unit(seed + 2);
    put(out.spheres, at, q, {size, size * 0.62f, size * 0.55f}, kMeat * dark);
    put(out.spheres, at + V3{d.y, -d.x, 0.1f} * (size * 0.3f), p, {size * 0.62f, size * 0.5f, size * 0.45f}, kGristle * dark);
    if (mixed(seed + 3) % 3 == 0) put(out.capsules, at + d * (size * 0.45f), q, {size * 0.9f, size * 0.16f, size * 0.16f}, kBonePale);
}

bool Renderer::pushGore(const GibLook& look, const V3& pos, float down, GoreLists& out) {
    if (look.type < 0) return false;
    const Soldier* s = soldierFor(look.type);
    if (!s || s->model.cuts.empty()) return false;
    if (!men_.near || std::hypot(pos.x - men_.at.x, pos.y - men_.at.y) > men_.reach) return true;
    const bool dry = look.kind == sim::RemainKind::Bone;
    if (const uint32_t parts = partsOf(*s, look)) return pushPiece(look.type, look.owner, parts, pos, look.heading, look.tumble, down, dry, out);
    if (dry) return false;
    if ((pos - soldierEye_).length() < soldierPx_ * 0.05f) pushFlesh(look.pick + static_cast<uint32_t>(look.nth) * 97u, std::clamp(0.11f * s->model.height, 0.16f, 0.5f), pos, look.tumble, out);
    return true;
}

void Renderer::tearApart(const sim::Unit& u, const V3& pos, float now) {
    const Soldier* s = soldierFor(static_cast<int>(u.stats.type));
    if (!s || s->model.cuts.empty()) return;
    const skinned::Model& m = s->model;
    const int thrown = std::clamp(static_cast<int>(u.stats.mass.toDouble()) + 1, 2, 6);  // the sim's gobbets (World::spawnGibs)
    const V3 way = toV3(u.death.dir);
    const float height = static_cast<float>(u.stats.height.toDouble());
    const auto fling = [&](uint32_t parts, uint32_t k, float hard) {
        Scrap c;
        const uint32_t h = mixed(u.id * 977u + k * 131u);
        const float a = unit(h) * kTau, out = hard * (1.2f + 4.2f * unit(h + 1));
        c.type = static_cast<int>(u.stats.type), c.owner = u.owner, c.parts = parts, c.seed = h, c.born = now;
        c.dry = !u.stats.bleeds;
        c.size = std::clamp(height * (0.04f + 0.06f * unit(h + 2)), 0.07f, 0.45f);
        c.pos = pos + V3{std::cos(a) * 0.25f, std::sin(a) * 0.25f, height * (0.25f + 0.55f * unit(h + 3))};
        c.vel = V3{std::cos(a) * out, std::sin(a) * out, 2.5f + 4.5f * unit(h + 4)} + way * (3.0f * hard);
        c.heading = unit(h + 5) * kTau, c.tumble = unit(h + 6) * kTau, c.spin = (6.0f + 9.0f * unit(h + 7)) * (h & 1 ? 1.0f : -1.0f);
        if (scraps_.size() >= kMaxScraps) scraps_.erase(scraps_.begin());
        scraps_.push_back(c);
    };
    const int had = spoils(m);
    for (int k = thrown; k < had; ++k) fling(spoil(m, k), static_cast<uint32_t>(k), 0.6f);
    if (u.stats.bleeds)
        for (uint32_t k = 0; k < 9; ++k) fling(0, 100 + k, 1.0f);
}

void Renderer::moveScraps(const Battle& battle, float now, float dt) {
    ground_ = &battle;
    // A battle left and another begun: what lay there is gone with it.
    if (now + 1 < scrapClock_) scraps_.clear(), torn_.clear();
    scrapClock_ = now;
    std::erase_if(scraps_, [&](const Scrap& s) { return now - s.born > kScrapSeconds; });
    for (Scrap& s : scraps_) {
        if (s.still) continue;
        s.vel.z -= 9.8f * dt;
        s.pos = s.pos + s.vel * dt;
        s.tumble += s.spin * dt;
        const float floor = battle.heightAt(s.pos.x, s.pos.y);
        if (s.pos.z > floor) continue;
        s.pos.z = floor;
        if (s.vel.z < -2.5f) {
            s.vel = {s.vel.x * 0.45f, s.vel.y * 0.45f, -s.vel.z * 0.28f};
            s.spin *= 0.5f;
        } else {
            s.still = true;
            s.tumble = std::round(s.tumble / (kTau / 2)) * (kTau / 2);
        }
    }
}

void Renderer::pushScraps(float now, GoreLists& out) {
    for (const Scrap& s : scraps_) {
        if (!men_.near || std::hypot(s.pos.x - men_.at.x, s.pos.y - men_.at.y) > men_.reach) continue;
        const V3 at = s.pos - V3{0, 0, 0.5f * std::max(0.0f, now - s.born - kScrapSeconds + 4) / 4};
        if (s.parts) pushPiece(s.type, s.owner, s.parts, at, s.heading, s.tumble, s.still ? 1.0f : 0.0f, s.dry, out);
        else if ((at - soldierEye_).length() < soldierPx_ * s.size / 5) pushFlesh(s.seed, s.size, at, s.tumble, out);
    }
}

void Renderer::pushBodyArrows(const Soldier& s, const ManView& v, float yaw, const float* pose, std::vector<float>& arrows) {
    const sim::Unit& u = *v.unit;
    const skinned::Model& m = s.model;
    if (m.skin.empty()) return;
    const float c = std::cos(yaw), n = std::sin(yaw);
    std::vector<Shaft>& shafts = shafts_[u.id];
    if (shafts.empty() || shafts.front().tick != u.death.tick) {
        // Where they went in: on the skin that faced them, at the height the sim says for the one that killed him, and for
        // the others of the flight up and down him.
        shafts.clear();
        const V3 w = toV3(u.death.arrowDir);
        const V3 d{c * w.x + n * w.y, -n * w.x + c * w.y, w.z};
        const float share = static_cast<float>(u.death.arrowHeight.toDouble()) / std::max(static_cast<float>(u.stats.height.toDouble()), 0.1f);
        const int count = 2 + static_cast<int>(mixed(u.id * 31u) % 4) + (m.height > 2.6f ? 3 : 0);
        for (int i = 0; i < count; ++i) {
            const uint32_t h = mixed(u.id * 7919u + static_cast<uint32_t>(i) * 104729u);
            const float want = i == 0 ? share : 0.35f + 0.55f * unit(h), aside = i == 0 ? 0.0f : (unit(h + 1) - 0.5f) * 0.9f;
            const float ca = std::cos(aside), sa = std::sin(aside);
            const V3 way = V3{d.x * ca - d.y * sa, d.x * sa + d.y * ca, i == 0 ? d.z : d.z - 0.25f * unit(h + 2)}.normalized();
            const Skin* best = nullptr;
            float bestCost = 1e9f;
            for (size_t k = 0; k < m.skin.size(); ++k) {
                const Skin& q = m.skin[k];
                if (q.part == kWeapon || q.part == kShield || q.part == kWingL || q.part == kWingR || q.part == kTail) continue;
                const float cost = 3.0f * std::fabs(q.at[2] / m.height - want) + 0.9f * v3(q.normal).dot(way) + 0.5f * unit(h + static_cast<uint32_t>(k) * 3u) +
                                   (q.part == kTrunk || q.part == kMount ? 0.0f : 0.25f);
                if (cost < bestCost) bestCost = cost, best = &q;
            }
            Shaft a;
            a.tick = u.death.tick, a.bone = best->bone, a.at = v3(best->at), a.way = way;
            a.after = i == 0 ? 0.0f : 0.05f + 0.13f * static_cast<float>(i - 1) + 0.08f * unit(h + 4);
            shafts.push_back(a);
        }
    }
    const uint32_t gone = missing(s, u);
    for (const Shaft& a : shafts) {
        if (v.died < a.after || (gone & bit(m.cuts[a.bone].part))) continue;
        const V3 at = posedAt(pose, a.bone, a.at), to = posedAt(pose, a.bone, a.at + a.way) - at;
        V3 world = v.pos + V3{c * at.x - n * at.y, n * at.x + c * at.y, at.z};
        const V3 dir = V3{c * to.x - n * to.y, n * to.x + c * to.y, to.z}.normalized();
        world += dir * 0.06f;
        arrows.insert(arrows.end(), {world.x, world.y, world.z, dir.x, dir.y, dir.z, 0, 4});
    }
}

}  // namespace illyria::game
