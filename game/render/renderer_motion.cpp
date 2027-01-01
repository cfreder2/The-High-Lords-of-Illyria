// What a soldier is shown doing: his model's clip and the moment of it (motion.h), chosen from what the world says of him
// and what is remembered of him between frames; the falls of the dead; and the clips the sandbox makes the living play.
#include <algorithm>
#include <cmath>

#include "renderer.h"
#include "unit_deeds.h"

namespace illyria::game {

namespace {

// How far a dying man is down, 0 standing .. 1 lying, `t` through his fall:
// a burning man stays on his feet most of his clip.
float downAt(const motion::Clip& c, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return c.name == "die_burn" ? t * t : t;
}

// Seconds a fall takes.
float fallSeconds(const motion::Clip& c) { return c.length(c.name == "die_burn" ? motion::kBurnSeconds : motion::kDieSeconds); }

}  // namespace

const motion::Clips* Renderer::clipsFor(int body) {
    const Soldier* s = soldierFor(body);
    return s ? &s->clips : nullptr;
}

std::vector<std::string> Renderer::clipNames(int body) {
    std::vector<std::string> names;
    if (const motion::Clips* clips = clipsFor(body))
        for (const motion::Clip& c : clips->clips) names.push_back(c.name);
    return names;
}

std::string Renderer::clipPlayed(int body, std::string_view name) {
    const motion::Clips* clips = clipsFor(body);
    const motion::Clip* c = clips ? clips->play(name) : nullptr;
    return c ? c->name : std::string();
}

void Renderer::playClip(const std::vector<sim::EntityId>& ids, const std::string& clip, bool loop) {
    for (sim::EntityId id : ids) {
        if (clip.empty()) played_.erase(id);
        else played_[id] = {clip, loop, gameSeconds_};
    }
}

bool Renderer::showPlayed(const motion::Clips& clips, int type, sim::EntityId id, float gameSeconds, float& down) {
    const auto it = played_.find(id);
    if (it == played_.end()) return false;
    const Played& p = it->second;
    const motion::Clip* c = clips.play(p.clip);
    if (!c) {
        played_.erase(it);
        return false;
    }
    // As long as the clip says, else as the game plays it: an idle breath, a stride, the type's stroke, a flinch, a fall.
    const bool dies = c->name.rfind("die_", 0) == 0;
    float len = c->length(2.2f);
    if (dies) len = fallSeconds(*c);
    else if (c->name == "attack" || c->name == "throw" || c->name == "pickup" || c->name == "slash")
        len = c->length(motion::attackSeconds(static_cast<sim::UnitType>(type)));
    else if (c->name == "walk" || c->name == "run" || c->name == "sprint") len = c->length(motion::kMoveLoopSeconds);
    else if (c->name == "flinch") len = c->length(motion::kFlinchSeconds);
    const float t = std::max(0.0f, gameSeconds - p.start);
    const float through = (p.loop ? t - len * std::floor(t / len) : t) / len;
    down = dies ? downAt(*c, through) : 0.0f;
    if (!p.loop && t >= len && !dies) {
        played_.erase(it);
        return false;
    }
    shown_ = {c, through * len};
    return true;
}

void Renderer::showDead(const motion::Clips& clips, const sim::Unit& u, float secondsDead, float& down) {
    const float along = static_cast<float>((u.death.dir.x * u.facing.x + u.death.dir.y * u.facing.y).toDouble());
    const motion::Clip* c = clips.play(motion::deathClip(u.death.kind, u.death.cause, along));
    if (!c) return;
    const float seconds = fallSeconds(*c);
    // Thrown through the air by a blow, he stays mid-fall until he lands.
    down = u.airborne ? 0.0f : downAt(*c, secondsDead / seconds);
    shown_ = {c, u.airborne ? seconds / 3 : secondsDead};
}

void Renderer::showLiving(const Battle& battle, size_t i, const motion::Clips& clips, float gameSeconds, float moved, float dt, uint32_t victors) {
    // How often (ticks) whether a missile soldier will loose is worked out again while he draws.
    constexpr uint32_t kEngagedTicks = 6;
    const sim::Unit& u = battle.world().units()[i];
    const auto type = static_cast<sim::UnitType>(u.stats.type);
    if (battle.world().units()[i].climb > 0) moved = std::max(moved, 1.3f * dt);  // on a ladder: he steps up it, rung by rung
    motion::ClipMemory& m = clipMemory_[i];
    const float tps = static_cast<float>(sim::kTicksPerSecond);
    const uint32_t tick = battle.world().tick();
    const float alpha = battle.alpha();
    const uint32_t attackTick = battle.attackTick(i);
    const auto since = [&](uint32_t t) { return t == UINT32_MAX ? -1.0f : gameSeconds - static_cast<float>(t) / tps; };
    motion::Deeds d;
    d.now = gameSeconds;
    d.sinceAttack = since(attackTick);
    d.sinceHit = since(battle.hitTick(i));
    d.moving = battle.unitMoving(i);
    d.inAir = u.inAir();
    const skinned::Manner own = skinned::mannerOf(u.id);
    d.stepMetres = moved / own.size;  // (a longer leg goes further at a step)
    d.stridePhase = own.phase;
    d.celebrating = u.owner < 32 && ((victors >> u.owner) & 1u) != 0;
    d.idlePhase = static_cast<float>(u.id % 13) * 0.37f;
    d.attackSeconds = motion::attackSeconds(type);
    d.flinchSeconds = motion::kFlinchSeconds;
    d.stride = motion::stride(type);
    // His pace over the ground, smoothed, for walking or running.
    if (dt > 0) m.speed = motion::easeSpeed(m.speed, moved / dt, dt);
    if (u.stats.scavenge.sight > sim::Fixed::zero()) {
        // A scavenger (sim::Unit::scav, read-only): what he took up and threw since the last look.
        const sim::Scavenger& s = u.scav;
        const bool striking = s.holding() && s.mind == sim::Scavenger::Mind::Strike && s.timer > 0;
        motion::observeScavenger(m, s.holding(), striking, s.mind == sim::Scavenger::Mind::Retreat, s.timer, tick, attackTick, tps);
        d.sincePickup = m.pickupAt >= 0 ? gameSeconds - m.pickupAt : -1.0f;
        // Drawn back: it leaves his hand in the tick his wind-up runs out (World::strike).
        d.toThrow = striking ? motion::secondsToRelease(s.timer, alpha, tps) : -1.0f;
        d.sinceThrow = m.throwAt >= 0 ? gameSeconds - m.throwAt : -1.0f;
        if (attackTick != UINT32_MAX && attackTick == m.claimed) d.attackFrom = m.claimedBy;
    } else if (const motion::Clip* k = u.stats.ranged.muzzleSpeed > sim::Fixed::zero() ? clips.find("knife") : nullptr;
               k && !u.stats.mounted && (u.meleeCooldown > 0 || deeds::ticksToBlow(battle, i) != UINT32_MAX)) {
        // A bowman caught hand to hand: his knife, as any other man's blow.
        const uint32_t left = deeds::ticksToBlow(battle, i);
        d.knife = true;
        motion::observeBlow(m, d, k->release, left == UINT32_MAX ? -1.0f : std::max(0.0f, (static_cast<float>(left) - alpha) / tps), attackTick);
    } else if (const motion::Clip* a = clips.play("attack"); a && a->release >= 0 && u.stats.ranged.muzzleSpeed <= sim::Fixed::zero()) {
        // Hand to hand: he winds up as his arm is ready again, and the blow lands in the tick the sim strikes it.
        const uint32_t left = deeds::ticksToBlow(battle, i);
        const float toBlow = left == UINT32_MAX ? -1.0f : std::max(0.0f, (static_cast<float>(left) - alpha) / tps);
        motion::observeBlow(m, d, a->release, toBlow, attackTick);
    } else if (a && a->release >= 0) {
        // Missile troops: the draw in the last `release` seconds before his shot,
        // which comes in the tick both his reload and his draw at this mark are
        // done (sim::World::readyToLoose); a mark he did not hold last tick is drawn afresh.
        const int32_t draw = u.stats.ranged.drawTicks;
        const int32_t drawLeft = draw == 0 ? 0 : u.drawTick + 1 == tick ? draw - u.drawn : draw;
        const float toRelease = motion::secondsToRelease(std::max(u.reloadRemaining, drawLeft), alpha, tps);
        if (toRelease >= 0 && toRelease <= a->release) {
            if (m.engagedTick == UINT32_MAX || tick < m.engagedTick || tick - m.engagedTick >= kEngagedTicks) {
                m.engaged = deeds::willLoose(battle, i);
                m.engagedTick = tick;
            }
            if (m.engaged) d.toRelease = toRelease;
        } else {
            m.engagedTick = UINT32_MAX;  // worked out afresh at his next draw
        }
    }
    shown_ = motion::choose(clips, d, m);
}

float Renderer::blowSeconds(int type) {
    const float len = motion::attackSeconds(static_cast<sim::UnitType>(type));
    const auto it = soldiers_.find(static_cast<int>(soldierModel(type)));  // (asked of every kind: not to send for their models)
    const motion::Clip* c = it != soldiers_.end() ? it->second.clips.find("attack") : nullptr;
    // (He winds up beforehand: the blow is there as it is struck. 0 would be "not told".)
    if (c && c->release >= 0) return 0.02f;
    return (c ? c->length(len) : len) * 0.5f;
}

}  // namespace illyria::game
