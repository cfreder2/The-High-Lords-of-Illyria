// What burns, seen. Presentation only: nothing here is read by the simulation.
//
// The ground alight is drawn as a pool of cells (FlameCell): each has a place, a width, a fierceness and an age, and
// everything a fire shows comes from that list: tongues of flame standing on it (tall where it is fresh, low where it
// gutters), embers and soot going up from it, the black it burns into the ground under it (GroundMark::Scorch, laid as
// each cell catches, so the char follows the fire's edge and is not stamped when it ends; kept with the blood, and not
// laid in water), and, in the renderer, the burning oil on the earth and the light it throws (Renderer::updateDynamic).
// Today the simulation has one round patch for a bottle (World::fires, world_fire.cpp): cellsOf() draws it as a pool
// that runs out unevenly from where the bottle broke and dies from its middle, all inside the patch's reach, so what
// looks alight is what burns a man. A simulation that keeps the pool itself only has to fill the same list.
//
// Also here: the same flames on a man standing in fire and on timber alight (an engine, a palisade), which blacken as
// they burn; an oil bottle's shatter (burning liquid thrown out low, no flash and no blast); a powder blast (a short
// hard flash, a ball of fire that turns to smoke, earth and stones thrown up, the shock's ring on the ground, a column
// of smoke that stands a while) and a fireball's burst (fire arriving: flame thrown outward and left burning a moment).
#include <algorithm>
#include <cmath>

#include "illyria/game/battle.h"

namespace illyria::game {

namespace {

uint32_t hashMix(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return h;
}
float unitOf(uint32_t h) { return static_cast<float>(h & 0xFFFF) / 65535.0f; }

constexpr float kTick = 1.0f / sim::kTicksPerSecond;
constexpr int kLobes = 7;  // a round patch drawn as a pool: one cell where the bottle broke, six run out round it
// Flames, embers and soot a tick for each square metre of a cell's radius squared, at its fiercest.
constexpr float kFlameRate = 0.105f, kEmberRate = 0.03f, kSootRate = 0.02f;
// With this many particles alive a fire is drawn thinner (a wood alight is hundreds of cells), down to a fifth.
constexpr float kThinFrom = 1800.0f, kThinTo = 3600.0f;
constexpr uint32_t kSmoulderTicks = 12 * sim::kTicksPerSecond;  // burnt ground smokes on this long
constexpr uint32_t kAlightTicks = 40;                           // a man out of the fire is still alight this long
constexpr size_t kMaxSmokers = 96;

// A patch's i-th cell: where from its middle, how wide, how long after the bottle broke it catches, and how long
// before the patch's end it gutters (all within the patch's reach R).
struct Lobe {
    float dx, dy, radius, delay, gutter;
};
Lobe lobeOf(uint32_t seed, int i, float R) {
    if (i == 0) return {0, 0, R * 0.52f, 0.0f, 0.0f};
    const uint32_t h = hashMix(seed, static_cast<uint32_t>(i));
    const float a = unitOf(seed) * 6.2832f + static_cast<float>(i - 1) * 1.0472f + (unitOf(h) - 0.5f) * 0.6f;
    const float d = R * (0.46f + 0.16f * unitOf(h >> 8));
    const float r = std::min(R * (0.3f + 0.18f * unitOf(h >> 16)), R * 1.04f - d);
    return {std::cos(a) * d, std::sin(a) * d, r, 0.12f + 1.1f * unitOf(h >> 4), 0.5f + 2.2f * unitOf(h >> 12)};
}

}  // namespace

// Tongues of flame on something standing (a man, an engine): `count` a tick on average, about its foot and up its
// height, moving as it moves.
void Battle::flamesOn(const V3& foot, float radius, float height, float fierce, const V3& vel, uint32_t seed) {
    const float want = (0.45f + radius * radius * 0.9f) * fierce;
    const int n = static_cast<int>(want + unitOf(seed >> 3));
    for (int k = 0; k < n; ++k) {
        const uint32_t h = hashMix(seed, static_cast<uint32_t>(k) + 11u);
        const float a = unitOf(h) * 6.2832f, d = radius * std::sqrt(unitOf(h >> 8));
        const V3 at = foot + V3{std::cos(a) * d, std::sin(a) * d, height * (0.03f + 0.62f * unitOf(h >> 16))};
        emit(Particle::Kind::Flame, at, vel, 0.4f + 0.35f * unitOf(h >> 4), (0.2f + 0.2f * unitOf(h >> 20) + radius * 0.16f) * (0.6f + 0.4f * fierce));
    }
    if (unitOf(seed >> 11) < 0.12f + 0.1f * radius) {
        const uint32_t h = hashMix(seed, 71u);
        emit(Particle::Kind::Soot, foot + V3{0, 0, height * 0.9f + 0.3f}, {0.3f, 0.2f, 1.4f + unitOf(h)}, 1.8f + unitOf(h >> 8), 0.3f + 0.25f * unitOf(h >> 16) + radius * 0.15f);
    }
    if (unitOf(seed >> 17) < 0.2f) {
        const uint32_t h = hashMix(seed, 97u);
        emit(Particle::Kind::Ember, foot + V3{0, 0, height * (0.4f + 0.5f * unitOf(h))}, {unitOf(h >> 4) - 0.5f, unitOf(h >> 12) - 0.5f, 1.2f + 1.8f * unitOf(h >> 20)},
             0.8f + unitOf(h >> 8), 0.03f + 0.025f * unitOf(h >> 24));
    }
}

void Battle::presentFire() {
    const uint32_t tick = world_->tick();
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    const float thin = std::clamp((kThinTo - static_cast<float>(particles_.size())) / (kThinTo - kThinFrom), 0.2f, 1.0f);

    // The simulation's patches, each remembered from the tick it was first seen (it tells how long is left, not how
    // long it has burned); one that is gone leaves its ground smoking.
    for (FirePatch& p : firePatches_) p.live = false;
    for (const sim::GroundFire& f : world_->fires()) {
        const V3 at = toV3(f.at);
        const float radius = static_cast<float>(f.radius.toDouble());
        FirePatch* mine = nullptr;
        for (FirePatch& p : firePatches_)
            if (!p.live && std::abs(p.at.x - at.x) < 0.5f && std::abs(p.at.y - at.y) < 0.5f && std::abs(p.radius - radius) < 0.5f) mine = &p;
        if (!mine) {
            firePatches_.push_back({at, radius, tick, hashMix(static_cast<uint32_t>(f.at.x.raw ^ (f.at.y.raw << 7)), tick), 0, 0, true});
            mine = &firePatches_.back();
        }
        mine->at = at;
        mine->left = f.ticks;
        mine->live = true;
    }
    for (const FirePatch& p : firePatches_)
        if (!p.live && smokers_.size() < kMaxSmokers) smokers_.push_back({p.at, tick, tick + kSmoulderTicks, p.radius * 0.7f, 0.28f, 7});
    std::erase_if(firePatches_, [](const FirePatch& p) { return !p.live; });

    // The cells alight this tick. A cell blackens its ground a moment after it catches.
    flameCells_.clear();
    for (FirePatch& p : firePatches_) {
        const float age = static_cast<float>(tick - p.since) * kTick, left = static_cast<float>(p.left) * kTick;
        for (int i = 0; i < kLobes; ++i) {
            const Lobe l = lobeOf(p.seed, i, p.radius);
            const float lit = age - l.delay;
            if (lit <= 0) continue;
            // It dies from the middle: the first cell sinks to a low flame well before the end, the outer ones burn
            // on and gutter one after another.
            const float out = i == 0 ? std::max(0.24f * std::min(1.0f, left / 0.5f), std::clamp((left - 1.6f) / 2.2f, 0.0f, 1.0f)) : std::clamp(left / l.gutter, 0.0f, 1.0f);
            const float fierce = std::min(1.0f, lit / 0.4f) * out * (0.72f + 0.28f * std::exp(-lit / 1.5f));
            V3 at = p.at + V3{l.dx, l.dy, 0};
            at.z = floorAt({at.x, at.y, p.at.z + 1.0f});
            flameCells_.push_back({at, l.radius, fierce, lit, unitOf(hashMix(p.seed, static_cast<uint32_t>(i) + 40u))});
            if (lit > 0.3f && !(p.laid >> i & 1u)) {
                p.laid |= 1u << i;
                const uint32_t h = hashMix(p.seed, static_cast<uint32_t>(i) + 90u);
                addMark(GroundMark::Kind::Scorch, at, unitOf(h) * 6.2832f, l.radius * 1.3f, h);
            }
        }
    }

    // Over each cell: flames, embers, soot.
    for (const FlameCell& c : flameCells_) {
        const float area = c.radius * c.radius;
        const float flames = kFlameRate * area * (0.35f + 0.65f * c.fierce) * thin;
        for (int k = static_cast<int>(flames + rnd()); k > 0; --k) {
            const float a = rnd() * 6.2832f, d = c.radius * std::sqrt(rnd());
            V3 at = c.pos + V3{std::cos(a) * d, std::sin(a) * d, 0};
            at.z = floorAt({at.x, at.y, c.pos.z + 1.0f}) + 0.02f;
            emit(Particle::Kind::Flame, at, {}, 0.55f + 0.6f * rnd(), (0.34f + 0.3f * rnd()) * (0.45f + 0.75f * c.fierce));
        }
        if (rnd() < kEmberRate * area * c.fierce * thin)
            emit(Particle::Kind::Ember, c.pos + V3{srnd() * c.radius * 0.7f, srnd() * c.radius * 0.7f, 0.3f + rnd() * 0.9f}, {srnd() * 0.6f, srnd() * 0.6f, 1.4f + rnd() * 2.2f}, 0.9f + rnd() * 1.3f,
                 0.035f + 0.03f * rnd());
        if (rnd() < kSootRate * area * (0.3f + 0.7f * c.fierce) * thin)
            emit(Particle::Kind::Soot, c.pos + V3{srnd() * c.radius * 0.5f, srnd() * c.radius * 0.5f, 0.9f + rnd() * 0.8f}, {0.35f + srnd() * 0.3f, 0.2f + srnd() * 0.3f, 1.3f + rnd()}, 2.4f + 1.4f * rnd(),
                 0.4f + 0.35f * rnd());
    }

    // What smokes on: burnt ground (thin wisps), a blast's hole (a column).
    std::erase_if(smokers_, [&](const Smoker& s) { return tick >= s.until; });
    for (const Smoker& s : smokers_) {
        if ((tick + static_cast<uint32_t>(s.pos.x * 3.0f)) % s.every != 0) continue;
        const float fade = 1.0f - static_cast<float>(tick - s.from) / static_cast<float>(s.until - s.from);
        if (rnd() > 0.35f + 0.65f * fade) continue;
        emit(Particle::Kind::Soot, s.pos + V3{srnd() * s.spread, srnd() * s.spread, 0.2f + rnd() * 0.4f}, {0.3f + srnd() * 0.3f, 0.2f + srnd() * 0.3f, 0.9f + rnd() * 1.2f + s.puff}, 2.2f + 1.6f * rnd(),
             s.puff * (0.8f + 0.5f * rnd()));
    }

    // Timber works alight (sim world_works.cpp): flames along them, climbing as they catch.
    for (size_t i = 0; i < world_->works().size(); ++i) {
        const sim::WorkState& w = world_->works()[i];
        if (w.fire <= 0 || !w.standing()) continue;
        const V3 a = toV3(w.def.a), b = toV3(w.def.b);
        const float h = static_cast<float>(w.def.height.toDouble()) * (w.def.kind == sim::Work::Kind::Watchtower ? 1.15f : 1.0f);
        const float len = std::max(1.5f, (b - a).length()), rise = std::min(1.0f, 0.25f + static_cast<float>(w.fire) / 90.0f);
        for (int k = static_cast<int>(len * 0.22f * thin + rnd()); k > 0; --k) {
            const V3 at = a + (b - a) * rnd() + V3{srnd() * 0.3f, srnd() * 0.3f, h * rnd() * rise * 0.8f};
            emit(Particle::Kind::Flame, at, {}, 0.5f + 0.5f * rnd(), 0.34f + 0.34f * rnd());
        }
        if (rnd() < 0.05f * len * thin) emit(Particle::Kind::Soot, a + (b - a) * rnd() + V3{0, 0, h + 0.4f}, {0.35f, 0.2f, 1.5f + rnd()}, 2.6f + 1.4f * rnd(), 0.45f + 0.35f * rnd());
        if (rnd() < 0.06f * len * thin) emit(Particle::Kind::Ember, a + (b - a) * rnd() + V3{0, 0, h * rnd()}, {srnd() * 0.6f, srnd() * 0.6f, 1.5f + rnd() * 2.0f}, 1.0f + rnd(), 0.035f + 0.03f * rnd());
    }

    // Men and engines. Timber alight (an engine: World's `burning`) flames over its frame and blackens as it burns;
    // a man standing in fire is alight, and for a moment after he is out of it, and comes out of it sooty.
    const auto& units = world_->units();
    if (unitChar_.size() < units.size()) unitChar_.resize(units.size(), 0);
    if (aflameUntil_.size() < units.size()) aflameUntil_.resize(units.size(), 0);
    const bool fires = !world_->fires().empty();
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive()) continue;
        if (u.burning <= 0 && !fires && aflameUntil_[i] <= tick) continue;
        const V3 pos = toV3(u.pos);
        const V3 vel = i < prevUnitPos_.size() ? (pos - prevUnitPos_[i]) * static_cast<float>(sim::kTicksPerSecond) : V3{};
        const uint32_t seed = hashMix(u.id, tick);
        if (u.burning > 0) {
            unitChar_[i] = static_cast<uint8_t>(std::min(215, unitChar_[i] + 1));
            flamesOn(pos, static_cast<float>(u.stats.radius.toDouble()) * 0.8f, static_cast<float>(u.stats.height.toDouble()), thin, vel, seed);
            continue;
        }
        if (fires && !u.inAir() && world_->inFire(u.pos)) aflameUntil_[i] = tick + kAlightTicks;
        if (aflameUntil_[i] <= tick) continue;
        unitChar_[i] = static_cast<uint8_t>(std::min(150, unitChar_[i] + 2));
        flamesOn(pos, 0.24f, static_cast<float>(u.stats.height.toDouble()), std::min(1.0f, static_cast<float>(aflameUntil_[i] - tick) / 20.0f) * thin, vel, seed);
    }
}

// An oil bottle breaks: burning liquid thrown out low over the ground, a few burning drops. No flash, no blast, no
// earth thrown: the fire that follows is the patch's (presentFire).
void Battle::presentShatter(const V3& pos, float reach) {
    const uint32_t tick = world_->tick();
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    for (int i = 0; i < 14; ++i) {
        const float a = rnd() * 6.2832f, speed = reach * (0.9f + 0.9f * rnd());
        const V3 dir{std::cos(a), std::sin(a), 0};
        emit(Particle::Kind::Flame, pos + dir * (reach * 0.08f) + V3{0, 0, 0.03f}, dir * speed, 0.32f + 0.26f * rnd(), 0.26f + 0.24f * rnd());
    }
    for (int i = 0; i < 8; ++i) emit(Particle::Kind::Spark, pos + V3{0, 0, 0.2f}, {srnd() * 3.0f, srnd() * 3.0f, 1.5f + rnd() * 2.5f}, 0.45f, 0.045f);
    for (int i = 0; i < 2; ++i) emit(Particle::Kind::Soot, pos + V3{srnd() * 0.4f, srnd() * 0.4f, 0.6f}, {srnd() * 0.5f, srnd() * 0.5f, 1.4f + rnd()}, 1.6f + rnd(), 0.35f + 0.2f * rnd());
}

// A blast on the ground, `reach` metres. Powder (a satchel): a hard white flash gone in two frames, the shock's ring
// run out over the ground, a ball of fire that rises and turns to dark smoke, earth thrown up in a plume and clods and
// stones that fall back, and smoke standing over the hole for some seconds. Fire (a wizard's fireball, a dragon's
// breath): no earth and no ring; a warm flash, fire thrown outward along the ground and left burning a moment, sparks.
void Battle::presentBlast(const V3& pos, float reach, uint32_t seed, bool powder) {
    const uint32_t tick = world_->tick();
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick ^ seed)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    const float r = reach;
    emit(Particle::Kind::Flash, pos + V3{0, 0, 0.6f}, {}, powder ? 0.075f : 0.1f, r * (powder ? 0.6f : 0.5f));
    if (!powder && !particles_.empty() && particles_.back().kind == Particle::Kind::Flash) particles_.back().seed = -0.5f;  // warm
    if (powder) {
        emit(Particle::Kind::Ring, pos, {}, 0.45f, r * 1.5f);
        for (int i = 0; i < 9; ++i)
            emit(Particle::Kind::Blast, pos + V3{srnd() * r * 0.25f, srnd() * r * 0.25f, 0.3f + rnd() * 0.5f}, {srnd() * r * 0.5f, srnd() * r * 0.5f, (0.6f + rnd()) * r * 0.7f}, 0.9f + rnd() * 0.9f,
                 r * (0.16f + 0.12f * rnd()));
        for (int i = 0; i < 12; ++i) emit(Particle::Kind::Earth, pos + V3{srnd() * 0.5f, srnd() * 0.5f, 0.1f}, {srnd() * r * 0.45f, srnd() * r * 0.45f, r * (1.1f + rnd() * 0.9f)}, 1.0f + 0.6f * rnd(), 0.45f + 0.5f * rnd());
        for (int i = 0; i < 34; ++i) emit(Particle::Kind::Dirt, pos, V3{srnd() * 6, srnd() * 6, 5 + rnd() * 10}, 1.8f, 0.06f + rnd() * rnd() * 0.16f);
        for (int i = 0; i < 6; ++i)
            emit(Particle::Kind::Soot, pos + V3{srnd() * r * 0.3f, srnd() * r * 0.3f, 1.0f + rnd()}, {srnd() * 0.8f, srnd() * 0.8f, 1.5f + rnd() * 1.5f}, 3.5f + rnd() * 2.0f, r * (0.14f + 0.1f * rnd()));
        if (smokers_.size() < kMaxSmokers) smokers_.push_back({pos, tick, tick + 6 * sim::kTicksPerSecond, r * 0.2f, 0.6f, 3});
    } else {
        for (int i = 0; i < 8; ++i)
            emit(Particle::Kind::Blast, pos + V3{srnd() * r * 0.2f, srnd() * r * 0.2f, 0.3f + rnd() * 0.4f}, {srnd() * r * 0.8f, srnd() * r * 0.8f, r * 0.25f * (0.5f + rnd())}, 0.7f + rnd() * 0.5f,
                 r * (0.16f + 0.1f * rnd()));
        for (int i = 0; i < 22; ++i) {
            const float a = rnd() * 6.2832f;
            const V3 dir{std::cos(a), std::sin(a), 0};
            emit(Particle::Kind::Flame, pos + dir * (r * 0.15f), dir * (r * (0.8f + rnd())), 0.5f + 0.5f * rnd(), 0.45f + 0.4f * rnd());
        }
        for (int i = 0; i < 14; ++i) {
            const float a = rnd() * 6.2832f, d = r * 0.8f * std::sqrt(rnd());
            emit(Particle::Kind::Flame, pos + V3{std::cos(a) * d, std::sin(a) * d, 0.02f}, {}, 0.9f + 0.7f * rnd(), 0.35f + 0.35f * rnd());
        }
        for (int i = 0; i < 16; ++i) emit(Particle::Kind::Ember, pos + V3{srnd() * r * 0.5f, srnd() * r * 0.5f, 0.4f}, {srnd() * 2.0f, srnd() * 2.0f, 2.0f + rnd() * 3.5f}, 0.8f + rnd() * 1.2f, 0.035f + 0.035f * rnd());
        for (int i = 0; i < 5; ++i) emit(Particle::Kind::Soot, pos + V3{srnd() * r * 0.4f, srnd() * r * 0.4f, 1.2f + rnd()}, {srnd() * 0.6f, srnd() * 0.6f, 1.4f + rnd()}, 2.5f + rnd() * 1.5f, r * (0.13f + 0.08f * rnd()));
        if (smokers_.size() < kMaxSmokers) smokers_.push_back({pos, tick, tick + 4 * sim::kTicksPerSecond, r * 0.5f, 0.35f, 5});
    }
}

}  // namespace illyria::game
