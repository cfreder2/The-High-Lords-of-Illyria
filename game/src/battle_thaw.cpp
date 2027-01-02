// A blessing breaks the Darkness's frost on a town (sim/src/conquest_darkness.cpp): it goes out from the town's heart in tongues
// (shaders.h thawAt), and where the light comes the ice leaps off walls and ground in splinters. Cosmetic: read off the tick it broke.
#include <cmath>

#include "illyria/game/battle.h"

namespace illyria::game {

namespace {
float unitOf(uint32_t h) { return static_cast<float>(h & 0xFFFF) / 65536.0f; }
uint32_t mixed(uint32_t h) {
    h ^= h >> 16, h *= 0x45d9f3bu, h ^= h >> 16, h *= 0x45d9f3bu;
    return h ^ (h >> 16);
}
}  // namespace

float thawReach(uint32_t ticks) { return 2.0f + static_cast<float>(ticks) / static_cast<float>(sim::kTicksPerSecond) * 17.0f; }

void Battle::presentThaw() {
    const auto splinters = [&](const sim::Continent::City& town, uint32_t since, uint32_t now) {
        const V3 heart = toV3(town.pos) - V3{origin().x, origin().y, 0};
        const float ring = thawReach(since), most = static_cast<float>(town.radius.toDouble()) * 1.3f;
        if (ring > most * 1.6f) return;
        const int n = 10 + static_cast<int>(ring * 0.3f);
        for (int k = 0; k < n; ++k) {
            const uint32_t h = mixed(now * 131u + static_cast<uint32_t>(k) * 7919u), g = mixed(h);
            // (Its front is from two thirds as far to nearly twice, by the way: anywhere along that.)
            const float a = unitOf(h) * 6.2832f, r = ring * (0.65f + 0.9f * unitOf(h >> 16));
            if (r > most) continue;
            V3 at = heart + V3{std::cos(a) * r, std::sin(a) * r, 0};
            at.z = heightAt(at.x, at.y) + 4.5f * unitOf(g) * unitOf(g >> 8);
            emit(Particle::Kind::Spray, at, V3{std::cos(a) * 2.5f, std::sin(a) * 2.5f, 3.0f + 5.0f * unitOf(g >> 16)}, 1.4f, 0.05f + 0.16f * unitOf(g >> 4));
        }
    };
    if (stays_ && walkTown_ && walkStage_ != 1) return splinters(*walkTown_, world_->tick() - decidedTick_, world_->tick());  // (the Long Walk's towns; Ashcombe, which the player held, had no frost)
    if (!conquest_) return;
    const uint32_t now = conquest_->tick();
    for (size_t i = 0; i < conquest_->cities().size(); ++i) {
        const auto& c = conquest_->cities()[i];
        if (c.thawed == 0 || now < c.thawed || now - c.thawed > 20 * sim::kTicksPerSecond) continue;
        splinters(conquest_->continent().cities()[i], now - c.thawed, now);
    }
}

}  // namespace illyria::game
