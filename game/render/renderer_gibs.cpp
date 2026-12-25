// Body parts as pieces of the soldier's own picture: a sheet's gib cells
// (sprite_layout.h; cut from the idle pictures by tools/sprites/gibs.py),
// drawn by the unit program (kUnitVs) as small billboards that spin while
// they fly and lie where they land. A part his sheet has no picture of is
// drawn as the nearest it has (sprite_layout.h gibStandIn), so nothing of a
// sheet with gib cells is ever a 3D stand-in. The sim's flying parts and remains carry
// the type of the soldier they came from (Projectile/Remain::source); the
// body blown apart beside a fresh one still decides which of his gobbets fly
// as his sword and shield.

#include <algorithm>
#include <cmath>

#include "renderer.h"

namespace illyria::game {

namespace {

constexpr float kTau = 6.2831853f;

float hashUnit(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    v ^= v >> 16;
    return static_cast<float>(v & 0xFFFF) / 65535.0f;
}

sprites::Gib gibOf(sim::RemainKind k, uint32_t pick) {
    switch (k) {
        case sim::RemainKind::Bone: return sprites::gibOfBone(pick);  // the bloodless: a piece of the skeleton
        case sim::RemainKind::Chunk: return sprites::Gib::Chunk;
        case sim::RemainKind::Head: return sprites::Gib::Head;
        case sim::RemainKind::Torso: return sprites::Gib::Torso;
        case sim::RemainKind::Arm: return sprites::Gib::Arm;
        case sim::RemainKind::Leg: return sprites::Gib::Leg;
        case sim::RemainKind::Blade: return sprites::Gib::Weapon;  // a blade a scavenger threw
        default: return sprites::Gib::Chunk;
    }
}

// (Timber is the works' own: Renderer::uploadWorks draws it as wood.)
bool isPart(sim::RemainKind k) { return k != sim::RemainKind::None && k != sim::RemainKind::Arrow && !sim::isTimber(k); }

// Long parts come to rest lying down, their length along the ground: a part drawn standing (a man's trunk, an arm,
// a leg, a spear) turned a quarter either way, one drawn lying (a beast's barrel, cut from its side) as it is or
// end for end; the rest (heads, gobbets, shields) as they fall.
bool liesDown(int cell) {
    const int g = (cell - sprites::gibSlot(sprites::Gib::Head, 0)) / sprites::kGibVariants;
    const auto gib = static_cast<sprites::Gib>(g);
    return gib == sprites::Gib::Torso || gib == sprites::Gib::Arm || gib == sprites::Gib::Leg || gib == sprites::Gib::Weapon ||
           gib == sprites::Gib::MountLeg || gib == sprites::Gib::Wing;
}
float wrap(float a) { return a - kTau * std::floor((a + kTau / 2) / kTau); }
float restAngle(int cell, bool wide, float a) {
    if (!liesDown(cell)) return wrap(a);
    if (wide) return std::fabs(wrap(a)) < kTau / 4 ? 0.0f : kTau / 2;
    return wrap(a) >= 0 ? kTau / 4 : -kTau / 4;
}

// The dead soldier a part came from: of its side, cut or blown apart, the
// nearest within `reach` metres (and dead no more than `within` ticks, if given); -1 if none.
int sourceOf(const Battle& battle, sim::PlayerId owner, const V3& at, float reach, uint32_t within) {
    const auto& units = battle.world().units();
    const uint32_t now = battle.world().tick();
    float best = reach * reach;
    int found = -1;
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.present() || u.alive() || u.owner != owner || !(u.gibbed || u.death.kind == sim::DeathKind::Severed)) continue;
        const uint32_t died = battle.deathTick(i);
        if (within > 0 && (died == UINT32_MAX || now - died > within)) continue;
        const V3 p = toV3(u.pos);
        const float d = (p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y);
        if (d < best) best = d, found = static_cast<int>(i);
    }
    return found;
}

}  // namespace

bool Renderer::hasGibCell(int type, int slot) const {
    if (slot < sprites::kGibBase) return false;
    // The slot's cell in each sheet (sprite_layout.h gibCell: after its views', however many frames they hold).
    const auto has = [&](const Sheet& sh) {
        const int cell = sprites::gibCell(slot, sh.framesPerView);
        return sh.tex && cell < sh.cellCount && sh.table.size() >= static_cast<size_t>(cell + 1) * 4 && sh.table[static_cast<size_t>(cell) * 4 + 2] > 0;
    };
    const auto it = sheets_.find(type);
    if (it == sheets_.end() || !has(it->second)) return false;
    const auto cu = closeups_.find(type);
    return cu == closeups_.end() || !cu->second.tex || has(cu->second);
}

int Renderer::gibCellFor(int type, sprites::Gib g, int variant) const {
    return sprites::gibSlotFor(g, variant, [&](int slot) { return hasGibCell(type, slot); });
}

bool Renderer::gibWide(int type, int slot) const {
    const auto it = sheets_.find(type);
    if (it == sheets_.end() || !hasGibCell(type, slot)) return false;
    const Sheet& sh = it->second;
    const float* extent = &sh.table[(static_cast<size_t>(sh.cellCount) + sprites::gibCell(slot, sh.framesPerView)) * 4];
    return extent[2] > extent[3];
}

Renderer::GibLook Renderer::gibLookFor(const Battle& battle, const sim::Projectile& p) {
    GibLook look;
    look.kind = p.remain;
    look.owner = p.owner;
    look.pos = toV3(p.pos);
    const auto h = static_cast<uint32_t>(p.id);
    look.spin = (5.0f + 7.0f * hashUnit(h * 7u + 3u)) * (hashUnit(h * 11u + 4u) < 0.5f ? -1.0f : 1.0f);
    // Thrown up again from where it lay (a blast): as it was.
    const auto& remains = battle.world().remains();
    for (size_t i = 0; i < remainLooks_.size() && i < remains.size(); ++i) {
        GibLook& r = remainLooks_[i];
        if (r.type < 0 || remains[i].kind != sim::RemainKind::None || r.kind != p.remain || r.owner != p.owner) continue;
        if ((r.pos - look.pos).length() > 1.0f) continue;
        const float spin = look.spin;
        look = r;
        look.pos = toV3(p.pos), look.spin = spin;
        r = GibLook{};
        return look;
    }
    look.mirror = hashUnit(h * 3u + 1u) < 0.5f;
    look.angle = hashUnit(h * 5u + 2u) * kTau;
    look.heading = hashUnit(h * 13u + 5u) * kTau, look.tumble = hashUnit(h * 17u + 6u) * kTau;
    look.pick = h, look.nth = static_cast<int>(h % 6);
    // Fresh: a piece of the soldier the sim says it came from; parts from
    // before that was kept, of the body cut or blown apart where it starts
    // (within a few metres; in the last two seconds).
    const int src = sourceOf(battle, p.owner, look.pos, 4.0f, 2 * sim::kTicksPerSecond);
    if (p.source == sim::kNoSource && src < 0) return look;
    const int variant = hashUnit(h) < 0.5f ? 0 : 1;
    sprites::Gib g = gibOf(p.remain, h >> 3);
    look.type = p.source != sim::kNoSource ? p.source : battle.world().units()[static_cast<size_t>(src)].stats.type;
    // His weapon and shield, his mount's head and a wing fly as his first gobbets, if his sheet has them (gibSpoil).
    const sim::Unit* body = src >= 0 ? &battle.world().units()[static_cast<size_t>(src)] : nullptr;
    if (p.remain == sim::RemainKind::Chunk && body && body->gibbed && body->stats.type == look.type)
        g = sprites::gibSpoil(gibChunks_[body->id]++, [&](int slot) { return hasGibCell(look.type, slot); });
    look.cell = gibCellFor(look.type, g, variant);
    if (body && body->stats.type == look.type) {
        if (body->gibbed) look.nth = gibCounts_[body->id][static_cast<int>(p.remain)]++;
        else look.cut = true, look.sliced = body->death.severed, look.pick = cutPick(body->id);
    }
    return look;
}

void Renderer::trackDebris(const Battle& battle, float dt) {
    for (auto& [id, look] : debrisLooks_) look.seen = false;
    for (const sim::Projectile& p : battle.world().projectiles()) {
        if (p.kind != sim::ProjectileKind::Debris || !isPart(p.remain)) continue;
        auto it = debrisLooks_.find(p.id);
        if (it == debrisLooks_.end()) it = debrisLooks_.emplace(p.id, gibLookFor(battle, p)).first;
        GibLook& g = it->second;
        g.seen = true;
        g.pos = toV3(p.pos);
        // Spinning as it flies, slower as it skids, settling as it stops.
        const float speed = toV3(p.vel).length();
        g.tumble += g.spin * std::min(1.0f, speed / 4.0f) * dt;
        if (speed < 3.0f) {
            const float to = std::round(g.tumble / (kTau / 2)) * (kTau / 2), step = 9.0f * dt;  // flat, whichever side it was nearest
            g.tumble += std::clamp(to - g.tumble, -step, step);
        }
        g.angle = wrap(g.angle + g.spin * std::min(1.0f, speed / 4.0f) * dt);
        if (speed < 3.0f && liesDown(g.cell)) {
            const float to = restAngle(g.cell, gibWide(g.type, g.cell), g.angle), step = 6.0f * dt;
            g.angle += std::clamp(wrap(to - g.angle), -step, step);
        }
    }
    landed_.clear();
    for (auto it = debrisLooks_.begin(); it != debrisLooks_.end();) {
        if (it->second.seen) {
            ++it;
            continue;
        }
        if (it->second.type >= 0) landed_.push_back(it->second);
        it = debrisLooks_.erase(it);
    }
}

Renderer::GibLook Renderer::restingLook(const Battle& battle, const sim::Remain& r, uint32_t slot) {
    if (!isPart(r.kind)) return GibLook{};
    const V3 at = toV3(r.pos);
    // The flying part that stopped here.
    auto best = landed_.end();
    float bestD = 9.0f;
    for (auto it = landed_.begin(); it != landed_.end(); ++it) {
        if (it->kind != r.kind || it->owner != r.owner) continue;
        const float d = (it->pos - at).length();
        if (d < bestD) bestD = d, best = it;
    }
    GibLook look;
    if (best != landed_.end()) {
        look = *best;
        landed_.erase(best);
    } else {
        // Not seen flying (the battle ran on unseen): the soldier it came from,
        // else (parts from before that was kept) the nearest body cut or blown apart.
        const int src = r.source != sim::kNoSource ? -1 : sourceOf(battle, r.owner, at, 25.0f, 0);
        if (r.source == sim::kNoSource && src < 0) return GibLook{};
        const uint32_t h = slot * 2654435761u + r.tick;
        look.type = r.source != sim::kNoSource ? r.source : battle.world().units()[static_cast<size_t>(src)].stats.type;
        look.cell = gibCellFor(look.type, gibOf(r.kind, h >> 3), hashUnit(h) < 0.5f ? 0 : 1);
        look.mirror = hashUnit(h * 3u + 1u) < 0.5f;
        look.angle = hashUnit(h * 5u + 2u) * kTau;
        look.kind = r.kind, look.owner = r.owner;
        look.heading = hashUnit(h * 13u + 5u) * kTau, look.pick = h, look.nth = static_cast<int>(h % 6);
    }
    look.tumble = std::round(look.tumble / (kTau / 2)) * (kTau / 2);
    look.pos = at;
    look.angle = restAngle(look.cell, gibWide(look.type, look.cell), look.angle);
    return look;
}

bool Renderer::pushGib(std::map<int, std::vector<float>>& groups, const GibLook& look, const V3& pos) {
    if (look.type < 0 || !hasGibCell(look.type, look.cell)) return false;
    // The men's level of detail (renderer_map.cpp manIsSprite): where the dead are no longer drawn as pictures, neither
    // are the pieces of them (a dragon's trunk would lie there with no dragons' bodies round it).
    if (!men_.near || std::hypot(pos.x - men_.at.x, pos.y - men_.at.y) > men_.reach) return true;
    std::vector<float>& g = groups[kMapKeyBase + look.type * kMapSides + manSide(look.owner)];  // a group a sheet and side (renderer.cpp)
    // The part's place among the gib cells: kUnitVs finds them after the views' of whichever sheet it draws with.
    g.insert(g.end(), {pos.x, pos.y, pos.z, look.angle, -static_cast<float>(look.cell - sprites::kGibBase + 1), 0.0f, look.mirror ? 1.0f : 0.0f});
    return true;
}

void Renderer::trackStones(const Battle& battle, float dt) {
    for (auto& [id, look] : stoneLooks_) look.seen = false;
    const float radius = static_cast<float>(sim::kStoneRadius.toDouble());
    for (const sim::Projectile& p : battle.world().projectiles()) {
        if (p.kind != sim::ProjectileKind::Stone) continue;
        auto it = stoneLooks_.find(p.id);
        if (it == stoneLooks_.end()) {
            // Each stone its own way up.
            it = stoneLooks_.emplace(p.id, StoneLook{}).first;
            const float a = static_cast<float>(p.id) * 2.4f, b = static_cast<float>(p.id) * 1.7f;
            const float q[4] = {std::sin(a) * std::cos(b), std::sin(a) * std::sin(b), std::cos(a) * std::sin(b * 0.7f), std::cos(a) * std::cos(b * 0.7f) + 0.2f};
            const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            for (int k = 0; k < 4; ++k) it->second.q[k] = q[k] / n;
        }
        StoneLook& look = it->second;
        look.seen = true;
        if (p.resting) continue;
        const V3 v = toV3(p.vel);
        const float speed = std::sqrt(v.x * v.x + v.y * v.y);
        if (speed < 1e-3f) continue;
        // About the axis across its way (up x forward), top going forward: thrown, a slow tumble; on the ground (and
        // in its hops), as fast as it rolls.
        const float turn = (p.landed ? speed / (p.body == sim::Projectile::Body::Giant ? 1.5f : radius) : 2.2f) * dt;
        const float ax = -v.y / speed, ay = v.x / speed, sn = std::sin(turn * 0.5f), cs = std::cos(turn * 0.5f);
        const float d[4] = {ax * sn, ay * sn, 0, cs};
        const float* q = look.q;
        const float r[4] = {d[3] * q[0] + d[0] * q[3] + d[1] * q[2] - d[2] * q[1], d[3] * q[1] - d[0] * q[2] + d[1] * q[3] + d[2] * q[0],
                            d[3] * q[2] + d[0] * q[1] - d[1] * q[0] + d[2] * q[3], d[3] * q[3] - d[0] * q[0] - d[1] * q[1] - d[2] * q[2]};
        const float n = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
        for (int k = 0; k < 4; ++k) look.q[k] = r[k] / n;
    }
    std::erase_if(stoneLooks_, [](const auto& entry) { return !entry.second.seen; });
}

}  // namespace illyria::game
