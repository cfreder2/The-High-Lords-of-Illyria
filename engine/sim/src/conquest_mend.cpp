// Wounds close where men are safe. In a town of their own side they mend by themselves, a man all but dead whole again in a
// day; at a town's well, whoever's town it is, he drinks and is whole in ten seconds (not while it is ice: conquest_darkness.cpp). Neither while there is fighting: not
// within ten seconds of a blow, nor with a foe on him. The dead are dead: a town fills no gap in a squad (only a well of life
// does that: conquest_wild.cpp). One rule for every side.

#include "illyria/sim/conquest.h"

namespace illyria::sim {

namespace {
constexpr int32_t kTownSeconds = 120, kWellSeconds = 10;  // from nothing to whole
constexpr uint32_t kQuietTicks = 10 * kTicksPerSecond;     // since he was last hurt
constexpr Fixed kDrinkReach = Fixed::fromInt(5);           // of the well
}  // namespace

void Conquest::mendStep() {
    if (!world_) return;
    const int64_t second = tick_ / static_cast<uint32_t>(kTicksPerSecond);
    // What a second of it gives him: his whole blood shared out evenly over so many, to the point.
    const auto share = [&](int32_t whole, int32_t over) {
        const int64_t k = second % over;
        return static_cast<int32_t>(whole * (k + 1) / over - whole * k / over);
    };
    const Vec3 origin = region_->origin();
    for (Stack& s : stacks_) {
        if (s.boat || s.wild != Stack::Wild::None || s.owner >= kNeutral) continue;
        for (Army& a : s.armies)
            for (Man& m : a.men) {
                if (!m.alive() || !m.unit) continue;
                if (m.hurtTick != 0 && tick_ - m.hurtTick < kQuietTicks) continue;
                const Unit* u = world_->findUnit(m.unit);
                if (!u || !u->alive() || u->routed || u->engaged || u->foe != kNoEntity) continue;
                const bool horse = !u->afoot && u->mountHp > 0 && u->mountHp < u->stats.mountHp;
                if (u->hp >= u->stats.maxHp && !horse) continue;
                const Vec3 at = u->pos + origin;
                for (size_t i = 0; i < cities_.size(); ++i) {
                    const Continent::City& town = continent_.cities()[i];
                    if ((at - town.pos).flat().length() > town.radius) continue;
                    Vec3 well;
                    const bool drinks = !u->hasMoveTarget && u->stats.gait != Gait::Wheeled && !cities_[i].frozen && continent_.wellOf(i, well) && (at - well).flat().length() <= kDrinkReach;
                    if (!drinks && cities_[i].owner != s.owner) break;
                    const int32_t over = drinks ? kWellSeconds : kTownSeconds;
                    world_->mend(m.unit, share(u->stats.maxHp, over), share(u->stats.mountHp, over));
                    break;
                }
            }
    }
}

}  // namespace illyria::sim
