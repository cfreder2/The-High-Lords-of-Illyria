// What each tick's deaths leave to see and hear (the death matrix, sim
// world_death.cpp): blood rain around a body torn apart, smoke rising from the
// burned, and the battle's sound effects (sfx.h). Presentation only.
#include <algorithm>
#include <cmath>

#include "illyria/game/battle.h"
#include "illyria/game/darkness.h"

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

// The burned smoulder this long, smoking less as they cool.
constexpr uint32_t kSmoulderTicks = 25 * sim::kTicksPerSecond;
constexpr size_t kMaxSmouldering = 64;
// The heart of a man cut open goes on for so long.
constexpr uint32_t kSpurtTicks = 3 * sim::kTicksPerSecond;
constexpr size_t kMaxSpurting = 80;

}  // namespace

void Battle::presentDeaths() {
    const uint32_t tick = world_->tick();
    // A pool: splats run together, for one big splat is a star drawn on the grass.
    const auto pool = [&](const V3& at, float size, uint32_t seed) {
        const int n = 3 + static_cast<int>(size * 4);
        for (int i = 0; i < std::min(n, 9); ++i) {
            const uint32_t h = hashMix(seed ^ 0xb100du, static_cast<uint32_t>(i));
            const float a = unitOf(h) * 6.2832f, r = size * std::sqrt(unitOf(h >> 8));
            addMark(GroundMark::Kind::Blood, at + V3{std::cos(a) * r, std::sin(a) * r, 0}, a, std::clamp(size * (0.5f + 0.5f * unitOf(h >> 16)), 0.2f, 0.75f), h);
        }
    };
    for (const sim::DeathEvent& d : world_->deathEvents()) {
        const V3 pos = toV3(d.pos);
        const uint32_t seed = hashMix(d.unit, tick);
        const sim::UnitStats& s = world_->units()[d.unit - 1].stats;
        darkBlood_ = darkMan(world_->units()[d.unit - 1]);
        const float height = static_cast<float>(s.height.toDouble());
        const V3 way = toV3(d.dir);
        if (s.bleeds && d.kind != sim::DeathKind::Charred) {
            // What the blow drove out of him, along its way: a burst if he is blown apart, a gout from a cut, a spit from an arrow.
            const bool burst = d.kind == sim::DeathKind::Gibbed, cut = d.kind == sim::DeathKind::Severed;
            const int drops = burst ? 46 : cut ? 24 : d.kind == sim::DeathKind::Pierced ? 9 : 12;
            const float hard = burst ? 5.0f : 2.4f;
            for (int i = 0; i < drops; ++i) {
                const uint32_t h = hashMix(seed ^ 0x51edu, static_cast<uint32_t>(i));
                const float a = unitOf(h) * 6.2832f, out = hard * (0.2f + 0.8f * unitOf(h >> 8));
                emit(Particle::Kind::Blood, pos + V3{0, 0, height * (0.45f + 0.35f * unitOf(h >> 12))},
                     V3{std::cos(a) * out, std::sin(a) * out, 1.0f + hard * 0.8f * unitOf(h >> 16)} + way * (burst ? 2.0f : 2.6f), 2.5f, 0.03f + (burst ? 0.09f : 0.05f) * unitOf(h >> 6));
            }
            if (cut && spurting_.size() < kMaxSpurting) spurting_.push_back({d.unit, tick});
            // And the pool that spreads under him.
            if (!burst) pool(pos + way * (0.3f * height), (cut ? 0.34f : 0.2f) * height, seed);
        }
        if (d.kind == sim::DeathKind::Gibbed && s.bleeds) {
            // The blood rain: drops and bits pattering down all round.
            for (int i = 0; i < 26; ++i) {
                const uint32_t h = hashMix(seed, static_cast<uint32_t>(i));
                const float a = unitOf(h) * 6.2832f, r = 0.5f + unitOf(h >> 8) * 3.5f;
                addMark(GroundMark::Kind::Blood, pos + V3{std::cos(a) * r, std::sin(a) * r, 0}, a, 0.12f + unitOf(h >> 16) * 0.25f, h);
            }
            pool(pos, 0.42f * height, seed);
        } else if (d.kind == sim::DeathKind::Charred && smouldering_.size() < kMaxSmouldering) {
            smouldering_.push_back({d.unit, tick});
        }
    }
    // A stump pumps: each heartbeat weaker, from where he stood down to where he lies.
    std::erase_if(spurting_, [&](const Smoulder& s) { return tick - s.since > kSpurtTicks; });
    for (const Smoulder& s : spurting_) {
        const uint32_t age = tick - s.since;
        const float t = static_cast<float>(age) / kSpurtTicks, fallen = std::min(1.0f, static_cast<float>(age) / (1.1f * sim::kTicksPerSecond));
        if (age % 9 > 4) continue;
        const sim::Unit& u = world_->units()[s.unit - 1];
        darkBlood_ = darkMan(u);
        const float height = static_cast<float>(u.stats.height.toDouble());
        const float at = u.death.severed == sim::RemainKind::Head ? 0.88f : u.death.severed == sim::RemainKind::Arm ? 0.72f : 0.4f;
        const V3 way = toV3(u.death.dir);
        const V3 from = toV3(u.pos) + V3{0, 0, height * at * (1 - fallen) + 0.15f * fallen} + way * (fallen * height * (at - 0.45f));
        for (int i = 0; i < 3; ++i) {
            const uint32_t h = hashMix(s.unit * 31u + tick, static_cast<uint32_t>(i));
            const float a = unitOf(h) * 6.2832f, out = 0.7f * unitOf(h >> 8);
            emit(Particle::Kind::Blood, from, V3{std::cos(a) * out, std::sin(a) * out, (3.4f - 2.2f * fallen) * (1 - t)} + way * (0.8f + 1.4f * fallen) * (1 - t), 2.0f, 0.03f + 0.04f * unitOf(h >> 16));
        }
    }
    // Smoke from the burned, a puff every few ticks; flames on them for the first seconds, sinking.
    std::erase_if(smouldering_, [&](const Smoulder& s) { return tick - s.since > kSmoulderTicks; });
    for (const Smoulder& s : smouldering_) {
        const uint32_t age = tick - s.since;
        const sim::Unit& u = world_->units()[s.unit - 1];
        const uint32_t h = hashMix(s.unit, tick);
        darkBlood_ = darkMan(u);
        // The burned bleed too, from where the skin has split, once they are down: a pool wider than they are, and splats round it.
        if (age == 2 * sim::kTicksPerSecond && u.stats.bleeds) {
            const float height = static_cast<float>(u.stats.height.toDouble());
            const V3 under = toV3(u.pos) + toV3(u.death.dir) * (0.4f * height);
            for (uint32_t i = 0; i < 2; ++i) {
                const uint32_t k = hashMix(h, i);
                addMark(GroundMark::Kind::Blood, under + V3{unitOf(k) - 0.5f, unitOf(k >> 8) - 0.5f, 0} * (0.5f * height), unitOf(k >> 4) * 6.2832f, (0.5f + 0.15f * unitOf(k >> 16)) * height, k);
            }
            pool(under, 0.45f * height, h);
        }
        const V3 at = toV3(u.pos) + V3{unitOf(h) - 0.5f, unitOf(h >> 8) - 0.5f, 0.2f};
        if (age < 5 * sim::kTicksPerSecond && (tick + s.unit) % 2 == 0)
            // (All up him while he stands, then along the ground where he lies.)
            emit(Particle::Kind::Flame, at + V3{0, 0, -0.15f + (age < sim::kTicksPerSecond ? 0.75f * unitOf(h >> 14) * static_cast<float>(u.stats.height.toDouble()) : 0.0f)}, {}, 0.4f + unitOf(h >> 10) * 0.35f, (0.22f + unitOf(h >> 6) * 0.2f) * (1.0f - static_cast<float>(age) / (7.0f * sim::kTicksPerSecond)));
        const uint32_t every = age < 5 * sim::kTicksPerSecond ? 4 : age < 15 * sim::kTicksPerSecond ? 7 : 12;
        if ((tick + s.unit) % every != 0) continue;
        emit(Particle::Kind::Soot, at + V3{0, 0, 0.3f}, {0.3f + (unitOf(h >> 4) - 0.5f) * 0.4f, 0.2f + (unitOf(h >> 12) - 0.5f) * 0.4f, 0.9f + unitOf(h >> 16) * 0.7f}, 2.2f + unitOf(h >> 20) * 1.4f,
             0.24f + unitOf(h >> 24) * 0.16f);
    }
    // The ground alight where a Molotov fell, men and timber alight, what smoulders after (battle_fire.cpp).
    presentFire();
    {
        // What burns, for the fire's loop: the smouldering dead, each pool by the squares of it alight (a bottle's pool
        // at its widest is the loop at four fifths; it is heard to catch, grow and die), each tree alight.
        std::vector<V3> fires;
        std::vector<float> sizes;
        for (const Smoulder& s : smouldering_)
            if (tick - s.since < 15 * sim::kTicksPerSecond) fires.push_back(toV3(world_->units()[s.unit - 1].pos)), sizes.push_back(1.0f);
        for (const sim::FirePool& p : world_->firePools())
            if (p.alight > 0) fires.push_back(toV3(p.at)), sizes.push_back(0.4f + static_cast<float>(p.alight) / 20.0f);
        {
            const auto& obstacles = worldRegion().obstacles();
            for (const sim::SceneryFire& s : world_->sceneryFires())
                if ((s.state == sim::SceneryFire::State::Burning || s.state == sim::SceneryFire::State::Fallen) && s.obstacle < obstacles.size())
                    fires.push_back(toV3(obstacles[s.obstacle].pos)), sizes.push_back(s.state == sim::SceneryFire::State::Burning ? 1.5f : 0.6f);
        }
        sfx_.setFires(fires, sizes);
        // Who struck this tick (their attack clips begin now): the blows' sounds wait for the frame that shows them.
        std::vector<Sfx::Striker> strikers;
        const auto& units = world_->units();
        for (size_t i = 0; i < units.size() && i < attackTick_.size(); ++i)
            if (attackTick_[i] == tick) strikers.push_back({toV3(units[i].pos), static_cast<uint8_t>(units[i].stats.type), units[i].owner});
        sfx_.setStrikers(std::move(strikers));
    }
    sfx_.observe(*world_, outcome(), *continent_, origin(), scenario_ == Scenario::Siege || scenario_ == Scenario::Capital);
    darkBlood_ = false;
}

}  // namespace illyria::game
