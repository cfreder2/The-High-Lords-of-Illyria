#include "illyria/game/flag_poles.h"

#include <algorithm>
#include <cmath>

namespace illyria::game {

namespace {
bool same(const V3& a, const V3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
}  // namespace

PoleShown PoleTween::advance(float dt, const PoleTarget& want) {
    const float level = std::clamp(want.level, 0.0f, 1.0f);
    if (!started_) {
        started_ = true;
        colour_ = want.colour;
        raised_ = level;
    } else if (!same(colour_, want.colour)) {
        // The old holder's flag comes all the way down before the new one goes up.
        raised_ = std::max(0.0f, raised_ - dt / kLowerSeconds);
        speed_ = 0;
        if (raised_ <= 0.0f) colour_ = want.colour;
    } else {
        // A damped follow (no overshoot), in short steps so a slow frame cannot throw it.
        for (float left = std::min(dt, 5.0f); left > 0; left -= 1.0f / 120) {
            const float step = std::min(left, 1.0f / 120);
            speed_ += (kFollow * kFollow * (level - raised_) - 2 * kFollow * speed_) * step;
            speed_ = std::clamp(speed_, -1 / kLowerSeconds, 1 / kRaiseSeconds);
            raised_ = std::clamp(raised_ + speed_ * step, 0.0f, 1.0f);
        }
        if (std::abs(level - raised_) < 5e-4f && std::abs(speed_) < 2e-3f) raised_ = level, speed_ = 0;
    }
    return {colour_, raised_};
}

PoleShown PoleSet::advance(uint64_t key, float dt, const PoleTarget& want) {
    Entry& e = poles_[key];
    e.seen = true;
    return e.tween.advance(dt, want);
}

void PoleSet::endFrame() {
    for (auto it = poles_.begin(); it != poles_.end();) {
        if (!it->second.seen) {
            it = poles_.erase(it);
        } else {
            it->second.seen = false;
            ++it;
        }
    }
}

}  // namespace illyria::game
