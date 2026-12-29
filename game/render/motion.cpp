// How a soldier's clip and moment are chosen (motion.h).

#include "motion.h"

#include <algorithm>
#include <cmath>

namespace illyria::game::motion {

namespace {

// Once through, where the clip does not say: the idle a breath
// (0.45 a second), a pickup about as long as a stoop and a grab.
constexpr float kIdleSeconds = 1.0f / 0.45f;
constexpr float kPickupSeconds = 0.7f;

// The time into a clip about its release (releaseTime).
float aroundRelease(float release, float length, float toRelease, float sinceRelease) {
    if (toRelease >= 0 && toRelease <= release) return release - toRelease;
    if (sinceRelease >= 0 && release + sinceRelease < length) return release + sinceRelease;
    return -1;
}

}  // namespace

const Clip* Clips::find(std::string_view name) const {
    for (const Clip& c : clips)
        if (c.name == name) return &c;
    return nullptr;
}

const Clip* Clips::play(std::string_view name) const {
    for (int k = 0; k < 8 && !name.empty(); ++k, name = fallbackOf(name))
        if (const Clip* c = find(name)) return c;
    return nullptr;
}

float stride(sim::UnitType type) {
    using sim::UnitType;
    switch (type) {
        case UnitType::LightCavalry: case UnitType::HeavyCavalry: case UnitType::Unicorns: case UnitType::Pegasi: return 3.2f;
        case UnitType::WolfRiders: return 2.6f;
        case UnitType::Spiders: return 1.6f;
        case UnitType::Elephants: return 4.0f;
        case UnitType::Dragons: return 5.0f;
        case UnitType::Griffins: return 2.8f;
        case UnitType::Dwarves: case UnitType::DwarfGrenadier: return 1.1f;
        case UnitType::Catapult: return 2 * 3.14159265f * 0.42f;  // a turn of its wheels
        default: return static_cast<float>(sim::unitStats(type).height.toDouble()) * 0.85f;
    }
}

float attackSeconds(sim::UnitType type) {
    const sim::UnitStats st = sim::unitStats(type);
    if (type == sim::UnitType::Catapult) return 1.0f;
    if (st.ranged.muzzleSpeed > sim::Fixed::zero()) return type == sim::UnitType::Archers ? 0.9f : 0.8f;
    return std::clamp(static_cast<float>(st.melee.cooldownTicks) / sim::kTicksPerSecond * 0.6f, 0.45f, 0.9f);
}

const char* deathClip(sim::DeathKind kind, sim::DamageType cause, float along) {
    switch (kind) {
        case sim::DeathKind::None: return "die_back";
        case sim::DeathKind::Charred: return "die_burn";
        case sim::DeathKind::Severed: return "die_crumple";
        default: break;
    }
    if (along > 0.25f) return "die_front";
    if (kind == sim::DeathKind::Fell && (cause == sim::DamageType::Slash || cause == sim::DamageType::Cleave)) return "die_crumple";
    return "die_back";
}

std::string_view fallbackOf(std::string_view name) {
    if (name == "sprint") return "run";
    if (name == "run") return "walk";
    if (name == "celebrate") return "idle";
    if (name == "die_front" || name == "die_crumple") return "die_back";
    if (name == "die_burn") return "die_crumple";
    if (name == "pickup" || name == "throw" || name == "slash" || name == "knife") return "attack";
    return {};
}

float clipSpeed(const Clip& c) { return c.stride > 0 ? c.stride / c.length(kMoveLoopSeconds) : 0.0f; }

float runThreshold(const Clip& walk, const Clip& run) {
    const float w = clipSpeed(walk), r = clipSpeed(run);
    return w > 0 && r > 0 ? std::sqrt(w * r) : 0.0f;
}

bool runs(bool wasRunning, float speed, float threshold) {
    if (!(threshold > 0)) return false;
    return speed > threshold * (wasRunning ? 1.0f - kRunBand : 1.0f + kRunBand);
}

float easeSpeed(float speed, float measured, float dt) {
    if (!(dt > 0)) return speed;
    return speed + (measured - speed) * (1.0f - std::exp(-dt / kSpeedEase));
}

float releaseTime(const Clip& c, float length, float toRelease, float sinceRelease) {
    if (c.release < 0) return -1;
    return aroundRelease(c.release, length, toRelease, sinceRelease);
}

void observeBlow(ClipMemory& m, Deeds& d, float release, float toBlow, uint32_t attackTick) {
    if (attackTick != m.blowTick) {
        m.blowTick = attackTick;
        m.late = m.wound ? 0.0f : std::min(kSuddenBlow, release);
        m.wound = false;
    }
    if (d.sinceAttack >= 0 && d.sinceAttack < m.late) {
        d.toRelease = m.late - d.sinceAttack;
        d.sinceAttack = -1;
        return;
    }
    if (d.sinceAttack >= 0) d.sinceAttack -= m.late;
    if (toBlow >= 0 && toBlow <= release) {
        d.toRelease = toBlow;
        m.wound = true;
    }
}

void observeScavenger(ClipMemory& m, bool holding, bool striking, bool retreating, int timer, uint32_t tick, uint32_t attackTick,
                      float ticksPerSecond) {
    // The attack tick came since the last look: the sim's stoop (a pickup) or drawing back (a throw).
    const bool fresh = m.seen && attackTick != UINT32_MAX && attackTick > m.seenTick;
    if (m.seen && holding && !m.held) {
        // Taken up: from the stoop the sim made for it, else (snatched on the run) now.
        m.pickupAt = static_cast<float>(fresh ? attackTick : tick) / ticksPerSecond;
        if (fresh) m.claimed = attackTick, m.claimedBy = 1;
        m.throwAt = -1;
    }
    if (m.seen && m.held && !holding && (m.striking || retreating)) {
        // Out of his hand: when his wind-up ran out (it was drawn back when last seen), else now.
        m.throwAt = static_cast<float>(m.striking ? std::min(m.releaseTick, tick) : tick) / ticksPerSecond;
        if (!m.striking && fresh) m.claimed = attackTick, m.claimedBy = 2;  // drawn back and thrown between looks
        m.pickupAt = -1;
    }
    if (striking) {
        m.releaseTick = tick + static_cast<uint32_t>(std::max(0, timer));
        // Drawing back set his attack tick (Battle::attackTick: the reload the sim gives the throw).
        if (attackTick != UINT32_MAX && !(m.claimedBy == 1 && m.claimed == attackTick)) m.claimed = attackTick, m.claimedBy = 2;
    }
    m.seen = true;
    m.held = holding;
    m.striking = striking;
    m.seenTick = tick;
}

Shown choose(const Clips& clips, const Deeds& d, ClipMemory& m) {
    const Clip* run = clips.find("run");
    const Clip* fast = clips.find("sprint");
    const Clip* walk = clips.play("walk");
    if (!walk) walk = run;
    // On the ground and moving: walk or run by his pace, the loop carried on
    // by the ground he covers (whatever else he is shown doing meanwhile).
    if (d.moving && !d.inAir && walk) {
        m.running = run && run != walk && runs(m.running, m.speed, runThreshold(*walk, *run));
        m.sprinting = m.running && fast && runs(m.sprinting, m.speed, runThreshold(*run, *fast));
        const Clip* gait = m.sprinting ? fast : m.running ? run : walk;
        const float stride = gait->stride > 0 ? gait->stride : d.stride;
        if (stride > 0) {
            m.phase += d.stepMetres / stride;
            m.phase -= std::floor(m.phase);
        }
    }
    // A scavenger taking something up; throwing it, drawn back and let go.
    if (const Clip* c = clips.find("pickup"); c && d.sincePickup >= 0) {
        const float len = c->length(kPickupSeconds);
        if (d.sincePickup < len) return {c, d.sincePickup};
    }
    if (const Clip* c = clips.find("throw")) {
        const float len = c->length(d.attackSeconds);
        const float t = aroundRelease(std::max(0.0f, c->release), len, d.toThrow, d.sinceThrow);
        if (t >= 0) return {c, t};
    }
    // The attack: a bow drawn and loosed about its release, else a blow from its start.
    const bool claimed = (d.attackFrom == 1 && clips.find("pickup")) || (d.attackFrom == 2 && clips.find("throw"));
    if (const Clip* c = clips.play(d.knife ? "knife" : "attack")) {
        const float len = c->length(d.attackSeconds);
        const float since = claimed ? -1.0f : d.sinceAttack;
        if (c->release >= 0) {
            if (const float t = releaseTime(*c, len, d.toRelease, since); t >= 0) return {c, t};
        } else if (since >= 0 && since < len) {
            return {c, since};
        }
    }
    if (const Clip* c = clips.play("flinch"); c && d.sinceHit >= 0) {
        const float len = c->length(d.flinchSeconds);
        if (d.sinceHit < len) return {c, d.sinceHit};
    }
    if ((d.moving || d.inAir) && walk) {
        if (d.inAir) {
            const Clip* wing = clips.find("fly") ? clips.find("fly") : walk;
            return {wing, d.now};
        }
        const Clip* gait = m.sprinting && fast ? fast : m.running ? run : walk;
        const float phase = m.phase + d.stridePhase - std::floor(m.phase + d.stridePhase);
        return {gait, phase * gait->length(kMoveLoopSeconds)};
    }
    // At ease, or cheering a won field (as long as an idle breath, where the clip does not say).
    const Clip* rest = clips.play(d.celebrating ? "celebrate" : "idle");
    if (!rest) return {};
    const float len = rest->length(kIdleSeconds);
    return {rest, (d.now / len + d.idlePhase) * len};
}

}  // namespace illyria::game::motion
