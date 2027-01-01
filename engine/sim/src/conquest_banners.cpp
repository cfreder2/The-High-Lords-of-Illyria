// Banners raised on the open land. Land left behind goes dark again within a day (conquest_fog.cpp); a banner of a side's own
// keeps the land about it in its sight, and claims its hex and those round it (conquest_territory.cpp). Raising one is men's
// work, and costs gold: a man alone is a day at it, twelve are twelve times as quick, and it waits for them if they are called away. A foe who
// stands by it with none of its own men near pulls it down, twice as fast as it went up.
// Deterministic: integers, banners and units in order.
#include <algorithm>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"

namespace illyria::sim {

namespace {
int64_t sq(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }
Fixed fixedMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }
constexpr int64_t kHandMm = 9000;   // so near the pole a man is at work on it
constexpr int64_t kGuardMm = 25000; // one of its own side so near: a foe has him to deal with first
}  // namespace

bool Conquest::canRaiseBanner(uint8_t side, int32_t x, int32_t y, std::string* why) const {
    const auto no = [&](const char* text) {
        if (why) *why = text;
        return false;
    };
    if (x < 0 || y < 0 || x >= Continent::kWidth * 1000 || y >= Continent::kHeight * 1000) return no("No banner can stand there");
    const Fixed fx = fixedMm(x), fy = fixedMm(y);
    const Ground g = continent_.groundAt(fx, fy);
    const int32_t hex = hexOfMetres(x / 1000, y / 1000);
    if (g == Ground::DeepWater || g == Ground::Bridge || !hexes_[static_cast<size_t>(hex)].land) return no("A banner needs dry ground to stand in");
    if (world_ && region_ && !world_->standable(Vec3{fx - region_->origin().x, fy - region_->origin().y, Fixed::zero()})) return no("There is no room for a banner there");
    for (const CityState& c : cities_)
        if (hexAt(c.cx, c.cy) == hex) return no("A town flies its own banner: take the town");
    for (const LandBanner& b : landBanners_)
        if (hexOfMetres(b.x / 1000, b.y / 1000) == hex) {
            if (b.owner != side) return no("Their banner stands on this land: pull it down first");
            if (b.flying()) return no("Your banner flies over this land already");
            return true;  // (begun, and paid for)
        }
    if (side >= sides_.size() || sides_[side].gold < kBannerPrice) return no("Not enough gold for a banner");
    return true;
}

void Conquest::raiseBanner(const Order& o) {
    if (o.side >= sides_.size() || !canRaiseBanner(o.side, o.a, o.b)) return;
    // Those of them who are his to send.
    std::vector<uint32_t> men;
    for (const Stack& s : stacks_)
        if (s.owner == o.side && !s.boat)
            for (const Army& a : s.armies)
                for (const Man& m : a.men)
                    if (m.alive() && m.unit && std::find(o.dead.begin(), o.dead.end(), m.unit) != o.dead.end()) men.push_back(m.unit);
    if (men.empty()) return;
    // One to a hex: one half raised there already is gone on with.
    const int32_t hex = hexOfMetres(o.a / 1000, o.b / 1000);
    int32_t x = o.a, y = o.b;
    bool begun = false;
    uint32_t id = 1;
    for (const LandBanner& b : landBanners_) {
        id = std::max(id, b.id + 1);
        if (hexOfMetres(b.x / 1000, b.y / 1000) == hex) x = b.x, y = b.y, begun = true;
    }
    if (!begun) {
        LandBanner b;
        b.id = id, b.owner = o.side, b.x = x, b.y = y;
        landBanners_.push_back(b);
        sides_[o.side].gold -= kBannerPrice;
    }
    // In rings about the pole, eight to the first, facing it.
    static constexpr int32_t kX[] = {1000, 707, 0, -707, -1000, -707, 0, 707}, kY[] = {0, 707, 1000, 707, 0, -707, -1000, -707};
    const Vec3 origin = region_->origin();
    const Vec3 pole{fixedMm(x) - origin.x, fixedMm(y) - origin.y, Fixed::zero()};
    for (size_t k = 0; k < men.size(); ++k) {
        const int32_t ring = std::min<int32_t>(static_cast<int32_t>(k / 8), 3), way = static_cast<int32_t>(k % 8);
        const Vec3 out{Fixed::fromRatio(kX[way], 1000), Fixed::fromRatio(kY[way], 1000), Fixed::zero()};
        Order go;
        go.kind = Order::Kind::Command, go.side = o.side;
        go.command.player = o.side, go.command.unit = men[k], go.command.type = Command::Type::Move;
        go.command.target = pole + out * Fixed::fromRatio(20 + 17 * ring, 10);
        go.command.face = out * -Fixed::one();
        commandMen(go);
    }
}

void Conquest::landBannerStep() {
    if (landBanners_.empty() || !world_ || !region_) return;
    const Vec3 origin = region_->origin();
    for (LandBanner& b : landBanners_) {
        const bool was = b.flying();
        int32_t foes = 0;
        bool guarded = false;
        b.hands = 0;
        for (const Unit& u : world_->units()) {
            if (!u.alive() || u.routed || u.inAir()) continue;
            const int64_t d = sq(mmOf(u.pos.x + origin.x) - b.x, mmOf(u.pos.y + origin.y) - b.y);
            if (d > kGuardMm * kGuardMm) continue;
            if (u.owner == b.owner) {
                guarded = true;
                b.hands += d < kHandMm * kHandMm && !u.engaged && !u.hasMoveTarget && u.targetUnit == kNoEntity;
            } else {
                foes += d < kHandMm * kHandMm && !u.engaged;
            }
        }
        if (foes > 0 && !guarded) b.up -= 2 * foes * kThinkTicks;
        else if (foes == 0 && !was) b.up = std::min(kBannerWork, b.up + b.hands * kThinkTicks);
        if (was || !b.flying()) continue;
        // It flies: its land is his from now, unless another lord's claim on it is still to be worn down.
        std::vector<int32_t> ring{hexOfMetres(b.x / 1000, b.y / 1000)};
        hexNeighbours(ring.front(), ring);
        for (const int32_t h : ring)
            if (Hex& hex = hexes_[static_cast<size_t>(h)]; hex.land && (hex.owner == kNeutral || hex.owner == b.owner)) hex.owner = b.owner, hex.claim = kClaimFull;
        syncLand();
    }
    std::erase_if(landBanners_, [](const LandBanner& b) { return b.up < 0; });
}

}  // namespace illyria::sim
