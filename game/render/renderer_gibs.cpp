// Body parts, flying and lying: whose each was, which of his it is, and how it turns as it flies and lies where it lands.
// Each is drawn as a piece of his model (renderer_gore.cpp). The sim's flying parts and remains carry the type of the
// soldier they came from (Projectile/Remain::source). And how the catapults' boulders turn.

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

// (Timber is the works' own: Renderer::uploadWorks draws it as wood.)
bool isPart(sim::RemainKind k) { return k != sim::RemainKind::None && k != sim::RemainKind::Arrow && !sim::isTimber(k); }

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
        const uint32_t died = u.death.tick;  // (or when a blast tore up his body: World::explode)
        if (within > 0 && (died == UINT32_MAX || now - died > within)) continue;
        const V3 p = toV3(u.pos);
        const float d = (p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y);
        if (d < best) best = d, found = static_cast<int>(i);
    }
    return found;
}

}  // namespace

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
    look.heading = hashUnit(h * 13u + 5u) * kTau, look.tumble = hashUnit(h * 17u + 6u) * kTau;
    look.pick = h, look.nth = static_cast<int>(h % 6);
    // Fresh: a piece of the soldier the sim says it came from; parts from
    // before that was kept, of the body cut or blown apart where it starts
    // (within a few metres; in the last two seconds).
    const int src = sourceOf(battle, p.owner, look.pos, 4.0f, 2 * sim::kTicksPerSecond);
    if (p.source == sim::kNoSource && src < 0) return look;
    look.type = p.source != sim::kNoSource ? p.source : battle.world().units()[static_cast<size_t>(src)].stats.type;
    const sim::Unit* body = src >= 0 ? &battle.world().units()[static_cast<size_t>(src)] : nullptr;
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
        look.kind = r.kind, look.owner = r.owner;
        look.heading = hashUnit(h * 13u + 5u) * kTau, look.pick = h, look.nth = static_cast<int>(h % 6);
    }
    look.tumble = std::round(look.tumble / (kTau / 2)) * (kTau / 2);
    look.pos = at;
    return look;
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
        // It is stained by whom it strikes, and by the ground it rolls over: mud off wet land, a little earth off any; the
        // shallows wash it.
        const float across = p.body == sim::Projectile::Body::Giant ? 1.5f : radius;
        const V3 at = toV3(p.pos);
        const uint32_t tick = battle.world().tick();
        const std::vector<sim::Unit>& units = battle.world().units();
        for (size_t i = 0; i < units.size(); ++i) {
            const V3 m = toV3(units[i].pos);
            if (std::fabs(m.x - at.x) > across + 1.2f || std::fabs(m.y - at.y) > across + 1.2f || !units[i].stats.bleeds) continue;
            const auto fresh = [&](uint32_t t) { return t != UINT32_MAX && t + 4 >= tick; };
            if ((!fresh(battle.hitTick(i)) && !fresh(battle.deathTick(i))) || std::find(look.men.begin(), look.men.end(), i) != look.men.end()) continue;
            look.men.push_back(static_cast<uint32_t>(i));
            look.blood = std::min(1.0f, look.blood + (look.men.size() == 1 ? 0.5f : 0.16f));
        }
        if (p.landed && battle.inBattlefield(at.x, at.y)) {
            const sim::Ground g = battle.region().cellGround(static_cast<int32_t>(at.x) / 4, static_cast<int32_t>(at.y) / 4);
            const float rolled = speed * dt;
            if (g == sim::Ground::Shallows || g == sim::Ground::DeepWater) look.blood = std::max(0.0f, look.blood - rolled * 0.12f), look.mud = std::max(0.0f, look.mud - rolled * 0.12f);
            else if (g == sim::Ground::Swamp || g == sim::Ground::Mud) look.mud = std::min(1.0f, look.mud + rolled * 0.12f);
            else if (g == sim::Ground::Plains || g == sim::Ground::Forest || g == sim::Ground::Road) look.mud = std::max(look.mud, std::min(0.45f, look.mud + rolled * 0.02f));
        }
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
