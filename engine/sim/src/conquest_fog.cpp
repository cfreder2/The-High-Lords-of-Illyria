// The fog of war: which of the land the men of a person's side see now, and which they ever saw (Conquest::sightAt). It is kept
// with the war, so a saved one remembers what was explored, and it changes nothing in it. Land left behind is remembered for a
// day and then is dark again, unless it is the side's own land: under a banner of its own, or held by a town or a tower.
#include <algorithm>

#include "illyria/sim/conquest.h"

namespace illyria::sim {

void Conquest::setFog(bool on) {
    fog_ = on;
    fogStep();
}

Conquest::Sight Conquest::sightAt(uint8_t viewer, float x, float y) const {
    const std::vector<Sight>& seen = seen_[viewer & 7];
    if (seen.empty()) return Sight::Seen;
    const int32_t i = std::clamp(static_cast<int32_t>(x) / kSightCell, 0, kSightCols - 1), j = std::clamp(static_cast<int32_t>(y) / kSightCell, 0, kSightRows - 1);
    return seen[static_cast<size_t>(j * kSightCols + i)];
}

void Conquest::fogStep() {
    const int32_t far = light() == Light::Night ? kSightNight : kSightDay;
    for (size_t side = 0; side < sides_.size() && side < seen_.size(); ++side) {
        if (!sides_[side].human) continue;
        std::vector<Sight>& seen = seen_[side];
        if (seen.empty()) seen.assign(static_cast<size_t>(kSightCols * kSightRows), Sight::Dark);
        for (Sight& s : seen)
            if (s == Sight::Seen) s = Sight::Known;
        const auto look = [&](int32_t x, int32_t y, int32_t reach) {
            const int32_t r = reach / kSightCell + 1, ci = x / kSightCell, cj = y / kSightCell;
            for (int32_t j = std::max(0, cj - r); j <= std::min(kSightRows - 1, cj + r); ++j)
                for (int32_t i = std::max(0, ci - r); i <= std::min(kSightCols - 1, ci + r); ++i) {
                    const int32_t dx = i * kSightCell + kSightCell / 2 - x, dy = j * kSightCell + kSightCell / 2 - y;
                    if (dx * dx + dy * dy <= reach * reach) seen[static_cast<size_t>(j * kSightCols + i)] = Sight::Seen;
                }
        };
        for (const Stack& s : stacks_) {
            if (s.owner != side) continue;
            if (s.boat) {
                look(centre(s.cx), centre(s.cy), far);
                continue;
            }
            // Every man looks about him; men who stand together see the same, so one of them to each square of ground does.
            int32_t last = -1;
            bool any = false;
            for (const Army& a : s.armies)
                for (const Man& m : a.men) {
                    if (!m.alive() || !m.placed) continue;
                    any = true;
                    const int32_t at = m.ay / 1000 / kSightCell * kSightCols + m.ax / 1000 / kSightCell;
                    if (at == last) continue;
                    last = at;
                    look(m.ax / 1000, m.ay / 1000, far);
                }
            if (!any) look(s.px / 1000, s.py / 1000, far);
        }
        for (size_t c = 0; c < cities_.size(); ++c)
            if (cities_[c].owner == side) {
                const Vec3& at = continent_.cities()[c].pos;
                look(static_cast<int32_t>(at.x.raw >> Fixed::kFracBits), static_cast<int32_t>(at.y.raw >> Fixed::kFracBits), sightFrom(static_cast<int32_t>(c)));
            }
        for (const LandBanner& b : landBanners_)
            if (b.owner == side && b.flying()) look(b.x / 1000, b.y / 1000, kSightBanner);
        for (const Outpost& op : outposts_)
            if (hexes_[static_cast<size_t>(op.hex)].owner == side) look(centre(op.cx), centre(op.cy), kSightPost);
        // What is out of sight fades from the map.
        std::vector<uint32_t>& last = lastSeen_[side];
        if (last.size() != seen.size()) last.assign(seen.size(), tick_);
        static const std::vector<int32_t> hexUnder = [] {
            std::vector<int32_t> h(static_cast<size_t>(kSightCols * kSightRows));
            for (int32_t j = 0; j < kSightRows; ++j)
                for (int32_t i = 0; i < kSightCols; ++i) h[static_cast<size_t>(j * kSightCols + i)] = hexOfMetres(i * kSightCell + kSightCell / 2, j * kSightCell + kSightCell / 2);
            return h;
        }();
        for (size_t k = 0; k < seen.size(); ++k) {
            if (seen[k] == Sight::Seen || (seen[k] == Sight::Known && hexes_[static_cast<size_t>(hexUnder[k])].owner == side)) last[k] = tick_;
            else if (seen[k] == Sight::Known && tick_ - last[k] > static_cast<uint32_t>(kLandRemembered)) seen[k] = Sight::Dark;
        }
    }
}

}  // namespace illyria::sim
