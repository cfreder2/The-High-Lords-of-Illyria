// What burns, seen. Presentation only: nothing here is read by the simulation.
//
// The simulation keeps the fire (world_fire.cpp): every square metre alight and how fiercely (World::fireCells), the
// ground burnt out (burntGround), every tree, shrub and log that has caught and what has become of it (sceneryFires),
// and what the fire did this tick (fireEvents). Here that is given its flames: tongues standing on every square alight,
// tall where it has just caught and low where it gutters, so a pool shows a high ragged edge running outward and a low
// middle dying; embers and soot going up; a tree burning up its trunk and into its crown, coming down in sparks and
// lying alight; a shrub burning away. The burning ground itself, the black it leaves, the plants gone from it and the
// light on the men are the renderer's, from the same lists (Renderer::uploadFire).
//
// Also here: the same flames on a man standing in fire and on timber alight (an engine, a palisade), which blacken as
// they burn; an oil bottle's shatter (burning liquid thrown out low, no flash and no blast); a powder blast (a short
// hard flash, a ball of fire that turns to smoke, earth and stones thrown up, the shock's ring on the ground, a column
// of smoke that stands a while) and a fireball's burst (fire arriving: flame thrown outward, sparks, no earth).
//
// The cost is bounded: with many particles alive a fire is drawn thinner (a wood alight is thousands of squares), and
// the simulation itself bounds the squares.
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
// A smooth patchiness over the ground that drifts with time, 0..1 (bilinear value noise on a 3 m lattice): where a
// pool roars and where it gutters, so its flames come in clumps and not evenly spread.
float patchy(float x, float y, float t) {
    const float fx = x / 3.0f + t * 0.13f, fy = y / 3.0f - t * 0.07f;
    const float ix = std::floor(fx), iy = std::floor(fy), ux = fx - ix, uy = fy - iy;
    const auto at = [](float a, float b) { return unitOf(hashMix(static_cast<uint32_t>(static_cast<int32_t>(a)) * 7919u, static_cast<uint32_t>(static_cast<int32_t>(b)))); };
    const float sx = ux * ux * (3 - 2 * ux), sy = uy * uy * (3 - 2 * uy);
    return (at(ix, iy) * (1 - sx) + at(ix + 1, iy) * sx) * (1 - sy) + (at(ix, iy + 1) * (1 - sx) + at(ix + 1, iy + 1) * sx) * sy;
}

// Flames, embers and soot a tick over a square metre alight, at its fiercest.
constexpr float kFlameRate = 0.088f, kEmberRate = 0.012f, kSootRate = 0.007f;
// With this many particles alive a fire is drawn thinner, down to a fifth.
constexpr float kThinFrom = 3000.0f, kThinTo = 5600.0f;
constexpr uint32_t kSmoulderTicks = 10 * sim::kTicksPerSecond;  // burnt ground smokes on this long, here and there
constexpr uint32_t kAlightTicks = 40;                           // a man out of the fire is still alight this long
constexpr uint32_t kSmokeTicks = 7 * sim::kTicksPerSecond;      // and smokes this long after it last burned him
constexpr size_t kMaxSmokers = 96;

}  // namespace

bool trunkPose(const sim::SceneryFire& s, const sim::Obstacle& o, float ticks, TrunkPose& out) {
    using State = sim::SceneryFire::State;
    if (s.state == State::Burning || s.state == State::Gone || s.stage == sim::SceneryFire::kUnposed) return false;
    if (o.kind != sim::Obstacle::Kind::Pine && o.kind != sim::Obstacle::Kind::Oak) return false;
    const float h = static_cast<float>(o.height.toDouble()), len = h * static_cast<float>(sim::SceneryFire::kTrunkLength.toDouble());
    const float own = static_cast<float>((s.obstacle * 2654435761u) >> 16 & 0xFF) / 255.0f;
    out.girth = (0.22f + h * 0.017f) * (0.85f + 0.3f * own) * (o.kind == sim::Obstacle::Kind::Oak ? 1.25f : 1.0f);
    const V3 dir = toV3(s.dir), landTop = toV3(s.landTop);
    const float lean = static_cast<float>(s.lean.toDouble()), from = static_cast<float>(s.tipFrom.toDouble());
    const V3 foot0 = landTop - (dir * std::sin(lean) + V3{0, 0, std::cos(lean)}) * len;
    const V3 restMid = (toV3(s.foot) + toV3(s.top)) * 0.5f, landMid = (foot0 + landTop) * 0.5f;
    const float rolled = (restMid - landMid).length();
    out.moving = ticks < static_cast<float>(s.settles) + 1.0f;
    if (ticks < static_cast<float>(s.lands)) {
        // Tipping about its foot: slowly at first, then fast (a falling pole's angle runs as the square of the time).
        const float u = std::clamp((ticks - static_cast<float>(s.falls)) / std::max(1.0f, static_cast<float>(s.lands - s.falls)), 0.0f, 1.0f);
        const float a = from + (lean - from) * u * u;
        out.foot = foot0;
        out.top = foot0 + (dir * std::sin(a) + V3{0, 0, std::cos(a)}) * len;
        out.spin = 0;
        return true;
    }
    if (ticks < static_cast<float>(s.settles) && s.settles > s.lands) {
        // Rolling down the slope: quick at first and slowing as it settles, turning over as it goes.
        const float v = std::clamp((ticks - static_cast<float>(s.lands)) / static_cast<float>(s.settles - s.lands), 0.0f, 1.0f), e = 1.0f - (1.0f - v) * (1.0f - v);
        out.foot = foot0 + (toV3(s.foot) - foot0) * e;
        out.top = landTop + (toV3(s.top) - landTop) * e;
        out.spin = rolled * e / out.girth;
        return true;
    }
    out.foot = toV3(s.foot), out.top = toV3(s.top);
    out.spin = rolled / out.girth;
    return true;
}

void Battle::ruinShown(Ruin what, const V3& at, const V3& out) {
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, world_->tick() + 173u)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    const V3 side{-out.y, out.x, 0};
    switch (what) {
        case Ruin::Grind:
            sfx_.hook(Sound::BoulderRumble, at);
            for (int i = 0; i < 2; ++i) emit(Particle::Kind::Dirt, at + side * (srnd() * 1.7f) + out * 0.3f + V3{0, 0, 0.2f + rnd() * 4.6f}, V3{srnd() * 0.3f, srnd() * 0.3f, -0.3f}, 0.7f + 0.4f * rnd(), 0.12f + 0.12f * rnd());
            break;
        case Ruin::Burst:
            sfx_.hook(Sound::GateBreak, at);
            sfx_.hook(Sound::BoulderImpact, at);
            for (int i = 0; i < 9; ++i)
                emit(Particle::Kind::Dirt, at + side * (srnd() * 1.6f) + V3{0, 0, rnd() * 3.8f}, out * (3.0f + 5.0f * rnd()) + side * (srnd() * 2.2f) + V3{0, 0, 0.4f + rnd()}, 0.7f + 0.5f * rnd(), 0.22f + 0.22f * rnd());
            for (int i = 0; i < 16; ++i)
                emit(Particle::Kind::Earth, at + side * (srnd() * 1.6f) + V3{0, 0, 0.5f + rnd() * 3.5f}, out * (4.0f + 7.0f * rnd()) + side * (srnd() * 3.0f) + V3{0, 0, 1.0f + 3.0f * rnd()}, 0.9f + 0.6f * rnd(), 0.10f + 0.16f * rnd());
            for (int i = 0; i < 22; ++i)
                emit(Particle::Kind::Ember, at + side * (srnd() * 1.4f) + V3{0, 0, rnd() * 3.0f}, out * (2.0f + 6.0f * rnd()) + side * srnd() + V3{0, 0, 1.0f + 2.0f * rnd()}, 1.0f + rnd(), 0.05f + 0.05f * rnd());
            break;
        case Ruin::Light: sfx_.hook(Sound::Heal, at); break;
        case Ruin::Alight:
            sfx_.hook(Sound::Heal, at);
            for (int i = 0; i < 10; ++i) {
                const float a = 6.2832f * rnd();
                emit(Particle::Kind::Spark, at + V3{0, 0, 0.15f}, V3{std::cos(a) * 2.0f, std::sin(a) * 2.0f, 0.8f + rnd()}, 0.5f + 0.4f * rnd(), 0.05f);
            }
            break;
    }
}

void Battle::spadeful(const V3& at, const V3& speed) {
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, world_->tick() + 131u)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    // Most of it goes together; crumbs of it go wide.
    for (int i = 0; i < 9; ++i) {
        const float wide = i < 5 ? 0.35f : 1.0f;
        emit(Particle::Kind::Earth, at + V3{srnd() * 0.12f, srnd() * 0.12f, srnd() * 0.05f}, speed + V3{srnd() * wide, srnd() * wide, srnd() * wide * 0.7f}, 0.4f + 0.25f * rnd(), i < 5 ? 0.03f + 0.03f * rnd() : 0.02f + 0.02f * rnd());
    }
}

void Battle::emitBlast(const V3& pos, const V3& vel, float life, float size, float bright, bool fiery) {
    const size_t before = particles_.size();
    emit(Particle::Kind::Blast, pos, vel, life, size);
    if (particles_.size() == before) return;
    // The shader takes a puff's brightness from fract(|seed| * 13.7) and its kind from the seed's sign.
    const float m = std::floor(particles_.back().seed * 13.0f);
    const float seed = (m + std::clamp(bright, 0.02f, 0.98f)) / 13.7f;
    particles_.back().seed = fiery ? -seed - 1e-4f : seed;
}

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
    const int32_t now = static_cast<int32_t>(tick);
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    const float thin = std::clamp((kThinTo - static_cast<float>(particles_.size())) / (kThinTo - kThinFrom), 0.2f, 1.0f);

    // Over each square alight: flames by its heat, embers, soot. No two alike: a tall tongue with one or two small ones
    // at its foot, wide low ones, thin high ones (the shader gives each its own height for its width, lean and pace);
    // a square that has just caught roars, an old one gutters under thin smoke.
    for (const sim::FireCell& c : world_->fireCells()) {
        const float heat = static_cast<float>(c.heat(now)) * 0.01f;
        if (heat <= 0) continue;
        const float x = static_cast<float>(c.x), y = static_cast<float>(c.y);
        const float fresh = std::clamp(1.0f - static_cast<float>(now - c.lit) / 75.0f, 0.0f, 1.0f);
        const float clump = patchy(x, y, static_cast<float>(tick) / sim::kTicksPerSecond);
        const float rouse = 0.35f + 1.3f * clump * clump;  // (a clump roars, the ground between gutters)
        for (int k = static_cast<int>(kFlameRate * (0.3f + 0.7f * heat) * (1.0f + 0.8f * fresh) * rouse * thin + rnd()); k > 0; --k) {
            V3 at{x + rnd(), y + rnd(), 0};
            at.z = heightAt(at.x, at.y) + 0.02f;
            const float size = (0.26f + 0.52f * rnd() * rnd() + 0.12f * rnd()) * (0.36f + 0.8f * heat) * (1.0f + 0.7f * fresh) * (0.7f + 0.5f * clump);
            emit(Particle::Kind::Flame, at, {}, 0.4f + 0.9f * rnd(), size);
            if (heat > 0.45f && rnd() < 0.5f)
                for (int j = rnd() < 0.4f ? 2 : 1; j > 0; --j)
                    emit(Particle::Kind::Flame, at + V3{srnd() * 0.4f, srnd() * 0.4f, 0}, {}, 0.3f + 0.5f * rnd(), size * (0.3f + 0.3f * rnd()));
        }
        if (rnd() < kEmberRate * heat * (1.0f + fresh) * thin)
            emit(Particle::Kind::Ember, {x + rnd(), y + rnd(), heightAt(x + 0.5f, y + 0.5f) + 0.3f + rnd() * 0.9f}, {srnd() * 0.6f, srnd() * 0.6f, 1.4f + rnd() * 2.2f}, 0.9f + rnd() * 1.3f, 0.035f + 0.03f * rnd());
        if (rnd() < kSootRate * (0.3f + 0.7f * heat) * thin)
            emit(Particle::Kind::Soot, {x + rnd(), y + rnd(), heightAt(x + 0.5f, y + 0.5f) + 1.0f + rnd() * 0.8f}, {0.35f + srnd() * 0.3f, 0.2f + srnd() * 0.3f, 1.3f + rnd()}, 2.4f + 1.4f * rnd(), 0.42f + 0.35f * rnd());
        if (heat < 0.4f && rnd() < 0.012f * thin)
            emit(Particle::Kind::Soot, {x + rnd(), y + rnd(), heightAt(x + 0.5f, y + 0.5f) + 0.3f}, {0.3f + srnd() * 0.2f, 0.2f + srnd() * 0.2f, 0.8f + rnd() * 0.6f}, 2.0f + rnd(), 0.2f + 0.15f * rnd());
    }

    // Ground just burnt out smokes on, here and there (one square in eight).
    {
        const auto& burnt = world_->burntGround();
        if (burntEpochSeen_ != world_->burntEpoch() || burntSeen_ > burnt.size()) burntEpochSeen_ = world_->burntEpoch(), burntSeen_ = burnt.size();
        for (; burntSeen_ < burnt.size(); ++burntSeen_) {
            const sim::BurntCell& b = burnt[burntSeen_];
            if (hashMix(static_cast<uint32_t>(b.x) * 7919u, static_cast<uint32_t>(b.y)) % 8 != 0 || smokers_.size() >= kMaxSmokers) continue;
            const float x = static_cast<float>(b.x) + 0.5f, y = static_cast<float>(b.y) + 0.5f;
            smokers_.push_back({{x, y, heightAt(x, y)}, tick, tick + kSmoulderTicks, 0.8f, 0.26f, 8});
        }
    }
    // What smokes on: burnt ground (thin wisps), a blast's hole (a column).
    std::erase_if(smokers_, [&](const Smoker& s) { return tick >= s.until || tick < s.from; });
    for (const Smoker& s : smokers_) {
        if ((tick + static_cast<uint32_t>(s.pos.x * 3.0f)) % s.every != 0) continue;
        const float fade = 1.0f - static_cast<float>(tick - s.from) / static_cast<float>(s.until - s.from);
        if (rnd() > 0.35f + 0.65f * fade) continue;
        emit(Particle::Kind::Soot, s.pos + V3{srnd() * s.spread, srnd() * s.spread, 0.2f + rnd() * 0.4f}, {0.3f + srnd() * 0.3f, 0.2f + srnd() * 0.3f, 0.9f + rnd() * 1.2f + s.puff}, 2.2f + 1.6f * rnd(),
             s.puff * (0.8f + 0.5f * rnd()));
    }

    presentSceneryFire(thin);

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

    // Men and engines. Timber alight (an engine: World's `burning`) flames over its frame and blackens as it burns.
    // A man standing in fire is alight, and for a moment after he is out of it; he blackens slowly, by how long he was
    // in it (a few seconds: singed; ten: black), and for some seconds after the fire last burned him (Unit::burnedTick)
    // he smokes as he goes.
    const auto& units = world_->units();
    if (unitChar_.size() < units.size()) unitChar_.resize(units.size(), 0);
    if (aflameUntil_.size() < units.size()) aflameUntil_.resize(units.size(), 0);
    const bool fires = !world_->fireCells().empty();
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive()) continue;
        const bool smoking = u.burnedTick != 0 && tick >= u.burnedTick && tick - u.burnedTick < kSmokeTicks;
        if (u.burning <= 0 && !fires && aflameUntil_[i] <= tick && !smoking) continue;
        const V3 pos = toV3(u.pos);
        const V3 vel = i < prevUnitPos_.size() ? (pos - prevUnitPos_[i]) * static_cast<float>(sim::kTicksPerSecond) : V3{};
        const uint32_t seed = hashMix(u.id, tick);
        const float height = static_cast<float>(u.stats.height.toDouble());
        if (u.burning > 0) {
            unitChar_[i] = static_cast<uint8_t>(std::min(215, unitChar_[i] + 1));
            flamesOn(pos, static_cast<float>(u.stats.radius.toDouble()) * 0.8f, height, thin, vel, seed);
            continue;
        }
        const bool inIt = fires && !u.inAir() && world_->inFire(u.pos);
        if (inIt) aflameUntil_[i] = tick + kAlightTicks;
        const bool alight = aflameUntil_[i] > tick && aflameUntil_[i] <= tick + kAlightTicks;
        if (alight) {
            // Blackened by degrees, not at a switch: a second in the fire singes him (a tenth), five leave him half
            // black; out of it, still alight, slower; at most two thirds.
            if (inIt || (tick + i) % 3 == 0) unitChar_[i] = static_cast<uint8_t>(std::min(170, unitChar_[i] + 1));
            flamesOn(pos, 0.24f, height, std::min(1.0f, static_cast<float>(aflameUntil_[i] - tick) / 20.0f) * thin, vel, seed);
        } else if (smoking && unitOf(seed >> 5) < 0.3f * thin) {
            const float left = 1.0f - static_cast<float>(tick - u.burnedTick) / static_cast<float>(kSmokeTicks);
            emit(Particle::Kind::Soot, pos + V3{unitOf(seed) * 0.4f - 0.2f, unitOf(seed >> 8) * 0.4f - 0.2f, height * (0.5f + 0.5f * unitOf(seed >> 16))}, vel * 0.3f + V3{0.2f, 0.1f, 0.7f + unitOf(seed >> 12) * 0.5f},
                 1.2f + unitOf(seed >> 20), (0.14f + 0.12f * unitOf(seed >> 24)) * (0.5f + 0.5f * left));
        }
    }
}

// The trees, shrubs and logs alight, and what the fire did to them this tick. A tree burns up its trunk and into its
// crown as it is consumed, throws sparks, and makes the heavy smoke a burning wood is seen by from far off; fallen, it
// burns along its length until it is out.
void Battle::presentSceneryFire(float thin) {
    const uint32_t tick = world_->tick();
    const int32_t now = static_cast<int32_t>(tick);
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick + 77u)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    const auto& obstacles = worldRegion().obstacles();
    for (const sim::SceneryFire& s : world_->sceneryFires()) {
        using State = sim::SceneryFire::State;
        if (s.state == State::Out || s.state == State::Gone || s.obstacle >= obstacles.size()) continue;
        const sim::Obstacle& o = obstacles[s.obstacle];
        const V3 foot = toV3(o.pos);
        const float h = static_cast<float>(o.height.toDouble()), r = static_cast<float>(o.radius.toDouble());
        const bool tree = o.kind == sim::Obstacle::Kind::Pine || o.kind == sim::Obstacle::Kind::Oak;
        if (tree && s.state == State::Burning) {
            // A torch. Fire runs up the trunk in the first of it and is through the whole crown by a fifth; the crown
            // burns from the outside in (the renderer eats the picture away at the same pace: Renderer::
            // uploadSceneryFire), so the flames stand on what is left of its outline and close on the trunk. Sparks
            // stream off it down the air, and a column of heavy smoke stands over it that is seen across the field.
            const float burnt = static_cast<float>(s.burntPct(now)) * 0.01f;
            const bool pine = o.kind == sim::Obstacle::Kind::Pine;
            const float climbed = std::min(1.0f, 0.15f + burnt * 4.5f), crown = (pine ? 0.2f : 0.34f) * h;
            const float left = std::clamp(1.2f - burnt * 1.1f, 0.12f, 1.0f);  // how much of the crown's width is left (kBoardFs)
            const float fierce = std::min(1.0f, 0.4f + burnt * 3.5f) * (1.0f - 0.4f * std::max(0.0f, burnt - 0.8f) / 0.2f);
            for (int k = static_cast<int>((0.5f + h * 0.09f) * fierce * thin + rnd()); k > 0; --k) {
                const float along = rnd(), a = rnd() * 6.2832f;
                const float up = (pine ? 1.0f - std::sqrt(1.0f - 0.97f * along) : along) * climbed;  // (a pine: fewer toward its point, where there is little to burn)
                // The crown's outline at that height: a pine's a cone from a fifth up, an oak's a ball over its bole.
                const float shape = pine ? (up < 0.2f ? 0.12f : 1.05f * (1.0f - up)) : (up < 0.38f ? 0.1f : std::sqrt(std::max(0.0f, 1.0f - (up - 0.7f) * (up - 0.7f) / 0.1f)));
                const float wide = std::max(0.25f, crown * shape * left * (0.55f + 0.45f * rnd()));
                const float size = (0.45f + 0.75f * rnd() * rnd() + 0.2f * rnd()) * (0.6f + 0.4f * fierce) * (shape < 0.15f ? 0.6f : 1.0f) * (0.7f + h * 0.03f);
                emit(Particle::Kind::Flame, foot + V3{std::cos(a) * wide, std::sin(a) * wide, h * up * 0.92f}, {}, 0.45f + 0.8f * rnd(), size);
                if (rnd() < 0.4f) emit(Particle::Kind::Flame, foot + V3{std::cos(a) * wide + srnd() * 0.5f, std::sin(a) * wide + srnd() * 0.5f, h * up * 0.92f - 0.3f * rnd()}, {}, 0.3f + 0.5f * rnd(), size * (0.35f + 0.3f * rnd()));
            }
            if (rnd() < (0.35f + h * 0.03f) * fierce * thin)
                emit(Particle::Kind::Ember, foot + V3{srnd() * crown * left, srnd() * crown * left, h * (0.2f + 0.8f * rnd()) * climbed}, {1.2f + srnd() * 1.4f, 0.7f + srnd() * 1.4f, 1.5f + rnd() * 3.5f}, 1.4f + rnd() * 2.2f,
                     0.04f + 0.04f * rnd());
            if (rnd() < 0.22f * fierce * thin)
                emit(Particle::Kind::Plume, foot + V3{srnd() * crown * 0.5f, srnd() * crown * 0.5f, h * (0.55f + 0.45f * climbed * rnd())}, {srnd() * 0.4f, srnd() * 0.4f, 2.2f + rnd()}, 7.0f + 3.0f * rnd(), 1.2f + h * 0.07f + 0.8f * rnd());
            // The glow of it, a soft light round the burning crown: what makes a tree alight read as one from far off.
            if (rnd() < 0.3f * fierce * thin)
                emit(Particle::Kind::Fire, foot + V3{srnd() * crown * 0.3f, srnd() * crown * 0.3f, h * (0.45f + 0.4f * climbed * rnd())}, {0, 0, 0.6f}, 0.45f + 0.25f * rnd(), std::max(2.2f, crown * left * 0.8f) * (0.7f + 0.4f * fierce));
        } else if (tree) {
            // Down (or coming down, or rolling) and alight along its length, less and less until it is out: where the
            // simulation has it (trunkPose), so the flames ride the trunk as it tips and rolls.
            TrunkPose pose;
            if (!trunkPose(s, o, static_cast<float>(now), pose)) continue;
            const V3 along = pose.top - pose.foot, rise{0, 0, pose.girth};
            const float left = s.out > s.falls ? std::clamp(static_cast<float>(s.out - now) / static_cast<float>(s.out - s.falls), 0.0f, 1.0f) : 0.0f;
            for (int k = static_cast<int>(0.5f * (0.25f + 0.75f * left) * thin * (pose.moving ? 2.0f : 1.0f) + rnd()); k > 0; --k) {
                const V3 at = pose.foot + along * (0.15f + 0.85f * rnd()) + rise * (1.6f + 0.4f * rnd()) + V3{srnd() * 0.2f, srnd() * 0.2f, 0};
                emit(Particle::Kind::Flame, at, {}, 0.45f + 0.5f * rnd(), (0.3f + 0.42f * rnd() * rnd()) * (0.5f + 0.5f * left));
            }
            if (rnd() < 0.08f * thin) {
                const V3 at = pose.foot + along * rnd() + rise * 2.0f + V3{0, 0, 0.5f};
                emit(Particle::Kind::Soot, at, {0.4f, 0.25f, 1.4f + rnd()}, 2.8f + 1.5f * rnd(), 0.5f + 0.4f * rnd());
            }
            if (rnd() < 0.3f * (0.3f + 0.7f * left) * thin) {  // embers along the trunk, glowing in its cracks and going up
                const V3 at = pose.foot + along * rnd() + rise * 2.0f;
                emit(Particle::Kind::Ember, at + V3{srnd() * 0.25f, srnd() * 0.25f, 0}, {srnd() * 0.5f, srnd() * 0.5f, 0.6f + rnd() * 1.6f}, 0.8f + rnd() * 1.2f, 0.035f + 0.03f * rnd());
            }
        } else {
            // A shrub or a lying log: flames over it.
            const float wide = o.kind == sim::Obstacle::Kind::Log ? r * 0.6f : r * 0.7f;
            for (int k = static_cast<int>(0.3f * thin + rnd()); k > 0; --k)
                emit(Particle::Kind::Flame, foot + V3{srnd() * wide, srnd() * wide, h * 0.4f * rnd()}, {}, 0.5f + 0.5f * rnd(), 0.36f + 0.36f * rnd());
            if (rnd() < 0.06f * thin) emit(Particle::Kind::Soot, foot + V3{0, 0, h + 0.3f}, {0.35f, 0.2f, 1.3f + rnd()}, 2.2f + rnd(), 0.4f + 0.3f * rnd());
            if (rnd() < 0.1f * thin) emit(Particle::Kind::Ember, foot + V3{srnd() * wide, srnd() * wide, h * 0.5f}, {srnd() * 0.6f, srnd() * 0.6f, 1.4f + rnd() * 2.0f}, 0.9f + rnd(), 0.035f + 0.03f * rnd());
        }
    }
    for (const sim::FireEvent& e : world_->fireEvents()) {
        using K = sim::FireEvent::Kind;
        const V3 pos = toV3(e.pos), dir = toV3(e.dir);
        const float len = static_cast<float>(e.radius.toDouble());
        switch (e.kind) {
            case K::Catch:
                // It takes: a rush of flame at its foot and a burst of sparks, and the whoosh of it catching.
                sfx_.hook(Sound::FireCatch, pos, 0.0f);
                for (int i = 0; i < 5; ++i) emit(Particle::Kind::Flame, pos + V3{srnd() * 0.5f, srnd() * 0.5f, rnd() * 0.6f}, {}, 0.5f + 0.4f * rnd(), 0.4f + 0.3f * rnd());
                for (int i = 0; i < 8; ++i) emit(Particle::Kind::Ember, pos + V3{srnd() * 0.5f, srnd() * 0.5f, 0.5f + rnd()}, {srnd() * 1.5f, srnd() * 1.5f, 2.0f + rnd() * 3.0f}, 0.8f + rnd(), 0.04f + 0.03f * rnd());
                break;
            case K::Fall: {
                // It goes: the trunk cracks at its foot (sparks out of the break). Heard as the crack, the lean and the
                // crash, one sound whose crash (1.3 s into it) is timed to the moment the simulation brings it down.
                const sim::SceneryFire* s = e.obstacle >= 0 ? world_->sceneryFire(static_cast<size_t>(e.obstacle)) : nullptr;
                const float fall = s ? static_cast<float>(s->lands - s->falls) / sim::kTicksPerSecond : 1.3f;
                sfx_.hook(Sound::TreeFall, pos + dir * (len * 0.4f), std::max(0.0f, fall - 1.3f));
                for (int i = 0; i < 10; ++i) emit(Particle::Kind::Ember, pos + V3{srnd() * 0.3f, srnd() * 0.3f, 0.4f + rnd() * 0.8f}, {srnd() * 2.0f, srnd() * 2.0f, 1.5f + rnd() * 2.5f}, 0.7f + rnd(), 0.04f + 0.03f * rnd());
                break;
            }
            case K::Land:
            case K::Settle: {
                // It strikes the ground (or what holds it): sparks and burning bark thrown up all along it, the smoke
                // knocked out of it, dust and earth where it hits. Rolling to a stop, less of it.
                const float n = e.kind == K::Land ? 1.0f : 0.4f;
                const V3 a = pos - dir * (len * 0.5f);
                for (int i = 0; i < static_cast<int>(30 * n); ++i) {
                    const V3 at = a + dir * (len * rnd());
                    emit(Particle::Kind::Ember, at + V3{srnd() * 0.6f, srnd() * 0.6f, 0.3f}, {srnd() * 2.5f, srnd() * 2.5f, 2.0f + rnd() * 4.5f}, 0.9f + rnd() * 1.4f, 0.04f + 0.04f * rnd());
                }
                for (int i = 0; i < static_cast<int>(9 * n); ++i) {
                    const V3 at = a + dir * (len * (0.2f + 0.8f * rnd()));
                    emit(Particle::Kind::Earth, at + V3{srnd() * 0.4f, srnd() * 0.4f, 0.15f}, {srnd() * 1.8f, srnd() * 1.8f, 1.2f + rnd() * 2.0f}, 0.9f + 0.6f * rnd(), 0.45f + 0.5f * rnd());
                    emit(Particle::Kind::Soot, at + V3{0, 0, 0.6f}, {srnd(), srnd(), 1.5f + rnd() * 1.5f}, 2.5f + 1.5f * rnd(), 0.7f + 0.6f * rnd());
                }
                for (int i = 0; i < static_cast<int>(10 * n); ++i) {
                    const V3 at = a + dir * (len * rnd());
                    emit(Particle::Kind::Flame, at + V3{0, 0, 0.3f}, {srnd() * 0.8f, srnd() * 0.8f, 0}, 0.4f + 0.3f * rnd(), 0.4f + 0.4f * rnd());
                }
                break;
            }
            case K::Rekindle:
                sfx_.hook(Sound::FireCatch, pos, 0.0f);  // the ground lit again under the fallen tree, where it lies
                for (int i = 0; i < 10; ++i) {
                    const float a = rnd() * 6.2832f;
                    emit(Particle::Kind::Flame, pos + V3{0, 0, 0.05f}, V3{std::cos(a), std::sin(a), 0} * (len * (0.8f + rnd())), 0.35f + 0.25f * rnd(), 0.3f + 0.3f * rnd());
                }
                break;
            case K::Gone:
                for (int i = 0; i < 6; ++i) emit(Particle::Kind::Ember, pos + V3{srnd() * 0.4f, srnd() * 0.4f, 0.3f}, {srnd() * 1.2f, srnd() * 1.2f, 1.5f + rnd() * 2.0f}, 0.8f + rnd(), 0.035f + 0.03f * rnd());
                emit(Particle::Kind::Soot, pos + V3{0, 0, 0.5f}, {0.3f, 0.2f, 1.2f}, 2.0f + rnd(), 0.5f);
                break;
            case K::Crush:
                for (int i = 0; i < 4; ++i) emit(Particle::Kind::Earth, pos + V3{srnd() * 0.4f, srnd() * 0.4f, 0.2f}, {srnd() * 1.5f, srnd() * 1.5f, 1.5f + rnd()}, 0.8f, 0.4f + 0.3f * rnd());
                break;
            case K::Shatter:  // (the bottle's own event: ImpactEvent::Burst, Battle::applyImpacts)
            case K::Flash:    // (the fireball's: ImpactEvent::Explosion)
                break;
        }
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

// Burning pieces thrown out of a blast, each on its own arc and trailing smoke, its trail laid at once: puffs along the way
// it will go, each waiting for the moment it passes (Particle::age below zero).
void Battle::throwFragments(const V3& pos, float reach, uint32_t seed, int count, bool smoky) {
    const uint32_t tick = world_->tick();
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick ^ seed)); };
    constexpr float kStep = 0.032f, kDown = 11.0f;
    for (int i = 0; i < count; ++i) {
        const float a = (static_cast<float>(i) + 0.8f * rnd()) * 6.2832f / static_cast<float>(count), out = reach * (0.8f + 1.1f * rnd()), up = reach * (1.0f + 1.0f * rnd());
        const V3 v{std::cos(a) * out, std::sin(a) * out, up};
        const float girth = reach * (0.030f + 0.030f * rnd());
        const int steps = 16 + static_cast<int>(12.0f * rnd());
        for (int k = 1; k < steps; ++k) {
            const float t = static_cast<float>(k) * kStep, far = static_cast<float>(k) / static_cast<float>(steps);
            const V3 at = pos + v * t + V3{0, 0, 0.3f - 0.5f * kDown * t * t};
            if (at.z < heightAt(at.x, at.y)) break;
            const V3 drift = v * 0.05f + V3{0.15f, 0.1f, 0.25f};
            // (It burns at its head: a lick of fire that is gone as it passes, and the smoke it leaves, thinner the further out.)
            const size_t before = particles_.size();
            emitBlast(at, drift, 0.30f + 0.16f * rnd(), girth * (0.95f - 0.4f * far), 0.62f - 0.35f * far, true);
            if (particles_.size() > before) particles_.back().age = -t;
            if (smoky) emitLater(Particle::Kind::Soot, t + 0.03f, at, drift, 0.8f + 1.0f * rnd() * (1.0f - 0.5f * far), girth * (1.5f - 0.6f * far));
        }
    }
}

// A blast on the ground, `reach` metres. Powder (a satchel): a hard white flash gone in two frames and its light on all
// about it, the shock running out through the air and as dust over the ground, a ball of fire that boils up and goes to
// brown smoke, burning pieces flung out on trails of it, streaks of sparks, earth thrown up in a plume and clods and stones
// that fall back; then a column of smoke standing over a hole that glows for some seconds. Fire (a wizard's fireball, a
// dragon's breath): no earth and no shock; a warm flash, fire thrown outward along the ground, sparks; what it leaves
// burning is the simulation's pool (presentFire).
void Battle::presentBlast(const V3& pos, float reach, uint32_t seed, bool powder) {
    const uint32_t tick = world_->tick();
    const auto rnd = [&] { return unitOf(fxSeed_ = hashMix(fxSeed_, tick ^ seed)); };
    const auto srnd = [&] { return rnd() * 2.0f - 1.0f; };
    const float r = reach;
    if (blastLights_.size() < 16) blastLights_.push_back({pos + V3{0, 0, r * 0.35f}, r * (powder ? 5.0f : 3.6f), 0.0f, powder ? 0.75f : 0.6f});
    emit(Particle::Kind::Flash, pos + V3{0, 0, 0.6f}, {}, powder ? 0.09f : 0.1f, r * (powder ? 0.95f : 0.55f));
    if (!powder && !particles_.empty() && particles_.back().kind == Particle::Kind::Flash) particles_.back().seed = -0.5f;  // warm
    emit(Particle::Kind::Fire, pos + V3{0, 0, r * 0.25f}, {}, powder ? 0.5f : 0.4f, r * (powder ? 1.1f : 0.8f));  // the glow about it
    if (powder) {
        // (In the order they are drawn: the earth under the fire, the fire under what it throws.)
        emit(Particle::Kind::Shock, pos + V3{0, 0, 0.5f}, {r * 11.0f, 0, 0}, 0.16f, r * 0.3f);
        // The shock's wave on the ground: dust kicked up low all round, running out fast and thinning; it is this that is
        // seen to run, not a mark on the grass.
        for (int i = 0; i < 64; ++i) {
            const float a = (static_cast<float>(i) + rnd()) * 6.2832f / 64.0f, far = rnd(), speed = r * (0.9f + 3.3f * far);
            const V3 dir{std::cos(a), std::sin(a), 0};
            emit(Particle::Kind::Earth, pos + dir * (r * 0.2f) + V3{0, 0, 0.2f}, dir * speed + V3{0, 0, 0.9f + rnd()}, 0.55f + 0.5f * rnd(), 0.42f - 0.24f * far + 0.2f * rnd());
            if (!particles_.empty() && particles_.back().kind == Particle::Kind::Earth) particles_.back().seed = -particles_.back().seed - 1e-4f;  // (pale dust: the shader's)
        }
        // The smoke that will stand over the hole, behind the fire: it comes as the fire goes, thick at first, and is
        // carried up and off for some seconds.
        for (int i = 0; i < 12; ++i)
            emitLater(Particle::Kind::Plume, 0.30f + 0.09f * static_cast<float>(i), pos + V3{srnd() * r * 0.16f, srnd() * r * 0.16f, 0.8f + rnd() * 1.4f}, {srnd() * 0.7f, srnd() * 0.7f, 3.4f - 0.16f * static_cast<float>(i)}, 3.6f + 2.4f * rnd(), r * (0.13f + 0.08f * rnd()));
        // The earth thrown: a dark fountain straight up out of the hole, and a lower, wider skirt of it.
        for (int i = 0; i < 16; ++i) emit(Particle::Kind::Earth, pos + V3{srnd() * 0.4f, srnd() * 0.4f, 0.1f}, {srnd() * r * 0.45f, srnd() * r * 0.45f, r * (1.4f + rnd() * 1.6f)}, 0.9f + 0.8f * rnd(), 0.22f + 0.3f * rnd());
        for (int i = 0; i < 16; ++i) emit(Particle::Kind::Earth, pos + V3{srnd() * 0.6f, srnd() * 0.6f, 0.1f}, {srnd() * r * 1.1f, srnd() * r * 1.1f, r * (0.6f + rnd() * 0.8f)}, 0.7f + 0.6f * rnd(), 0.25f + 0.35f * rnd());
        // The ball of fire boils up and outward: a duller body, then the bright heart over it, a moment later each than the last.
        for (int i = 0; i < 14; ++i) {
            const float a = rnd() * 6.2832f, lift = rnd();
            const V3 dir{std::cos(a) * (1.0f - 0.6f * lift), std::sin(a) * (1.0f - 0.6f * lift), 0.35f + lift};
            const size_t before = particles_.size();
            emitBlast(pos + dir * (r * 0.14f) + V3{0, 0, 0.3f}, dir * (r * (1.1f + 0.8f * rnd())), 1.3f + rnd() * 1.1f, r * (0.12f + 0.10f * rnd()), 0.25f + 0.5f * rnd(), false);
            if (particles_.size() > before) particles_.back().age = -0.05f * rnd();
        }
        for (int i = 0; i < 9; ++i) {
            const size_t before = particles_.size();
            emitBlast(pos + V3{srnd() * r * 0.14f, srnd() * r * 0.14f, 0.5f + rnd() * 0.7f}, {srnd() * r * 0.45f, srnd() * r * 0.45f, (0.7f + rnd()) * r * 0.8f}, 1.0f + rnd() * 0.7f, r * (0.12f + 0.09f * rnd()), 0.75f + 0.25f * rnd(), false);
            if (particles_.size() > before) particles_.back().age = -0.08f * rnd();
        }
        throwFragments(pos, r, seed, 8, true);
        // Clods and stones, which fall back; sparks, which streak.
        for (int i = 0; i < 64; ++i) emit(Particle::Kind::Dirt, pos + V3{0, 0, 0.2f}, V3{srnd() * 7.0f, srnd() * 7.0f, 4 + rnd() * 12}, 2.0f, 0.035f + rnd() * rnd() * 0.15f);
        for (int i = 0; i < 46; ++i) {
            const float a = rnd() * 6.2832f, up = 0.15f + 0.95f * rnd(), speed = r * (1.6f + 2.4f * rnd());
            emit(Particle::Kind::Spark, pos + V3{0, 0, 0.5f}, V3{std::cos(a) * std::cos(up), std::sin(a) * std::cos(up), std::sin(up)} * speed, 0.35f + 0.75f * rnd(), 0.022f + 0.022f * rnd());
        }
        // The hole: licks of fire about it for a second or two, embers off it.
        for (int i = 0; i < 9; ++i) {
            const float a = rnd() * 6.2832f, out = r * (0.08f + 0.26f * rnd());
            const V3 at{pos.x + std::cos(a) * out, pos.y + std::sin(a) * out, 0};
            emitLater(Particle::Kind::Flame, 0.25f + 1.3f * rnd(), {at.x, at.y, heightAt(at.x, at.y)}, {}, 0.5f + 0.6f * rnd(), 0.14f + 0.16f * rnd());
        }
        for (int i = 0; i < 24; ++i) emitLater(Particle::Kind::Ember, 0.15f + 1.6f * rnd(), pos + V3{srnd() * r * 0.3f, srnd() * r * 0.3f, 0.3f}, {srnd() * 1.6f, srnd() * 1.6f, 1.4f + rnd() * 2.6f}, 1.0f + rnd() * 1.4f, 0.028f + 0.026f * rnd());
        if (smokers_.size() < kMaxSmokers) smokers_.push_back({pos, tick, tick + 7 * sim::kTicksPerSecond, r * 0.2f, 0.6f, 3});
    } else {
        // Fire arriving. The ball bursts: its bright heart where it struck, and fire rolling out low over the ground
        // all round, burning as it goes (longer than powder's before it is smoke); tongues of flame flung out with it,
        // big by the middle and small at the reach, and sparks. No earth, no ring. What it leaves burning is the
        // simulation's pool.
        for (int i = 0; i < 5; ++i)
            emitBlast(pos + V3{srnd() * r * 0.1f, srnd() * r * 0.1f, 0.4f + rnd() * 0.6f}, {srnd() * r * 0.3f, srnd() * r * 0.3f, r * 0.45f * (0.6f + rnd())}, 1.1f + rnd() * 0.7f, r * (0.16f + 0.08f * rnd()), 0.75f + 0.25f * rnd(), true);
        for (int i = 0; i < 14; ++i) {
            const float a = (static_cast<float>(i) + rnd()) * 6.2832f / 14.0f, speed = r * (1.1f + 1.3f * rnd());
            const V3 dir{std::cos(a), std::sin(a), 0};
            emitBlast(pos + dir * (r * 0.15f) + V3{0, 0, 0.3f + rnd() * 0.3f}, dir * speed + V3{0, 0, r * 0.12f * rnd()}, 0.6f + rnd() * 0.6f, r * (0.08f + 0.09f * rnd()), 0.2f + 0.6f * rnd(), true);
        }
        for (int i = 0; i < 26; ++i) {
            const float a = rnd() * 6.2832f, far = rnd();
            const V3 dir{std::cos(a), std::sin(a), 0};
            emit(Particle::Kind::Flame, pos + dir * (r * 0.1f), dir * (r * (0.5f + 1.5f * far)), 0.35f + 0.5f * rnd(), (0.7f - 0.4f * far) * (0.6f + 0.6f * rnd()));
        }
        throwFragments(pos, r * 0.8f, seed, 5, false);
        for (int i = 0; i < 26; ++i) emit(Particle::Kind::Ember, pos + V3{srnd() * r * 0.4f, srnd() * r * 0.4f, 0.4f}, {srnd() * 3.5f, srnd() * 3.5f, 1.5f + rnd() * 4.0f}, 0.8f + rnd() * 1.4f, 0.035f + 0.035f * rnd());
    }
}

}  // namespace illyria::game
