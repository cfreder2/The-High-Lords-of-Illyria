#pragma once

// How a town looks in its holder's colours: the one table behind the tile
// roofs of its houses, the cloth of its tower and keep flags, and the
// conical roofs of its towers and keep turrets. Presentation only: it is
// derived from who holds the town now, as far as the viewer knows (a town the
// viewer cannot see is drawn as nobody's), every frame the holder changes;
// nothing here is kept in, or hashed by, the simulation.

#include <algorithm>
#include <cstdint>
#include <vector>

#include "illyria/game/factions.h"
#include "illyria/sim/conquest.h"

namespace illyria::game {

struct OwnerLook {
    V3 roof;  // the house tiles' base colour (the shader keeps their texture and shading on it)
    V3 flag;  // the flag cloth: the lord's colour; the black sun's, for a town of the Darkness
    V3 cone;  // the conical roofs of towers and keep turrets (the cone's shade is already in it)
};

// A side (or sim::Continent::kNeutral) to its look. A side's pure colour is for
// cloth and shields (docs/ART_DIRECTION.md), so a lord's roofs are clay and slate
// with only a cast of his colour, at the brightness of the clay and the slate
// themselves: his flags say whose the town is. A town of the Darkness: ash and
// soot (and the frost over it: Renderer::setFrost).
inline OwnerLook ownerLook(uint8_t owner) {
    OwnerLook look;
    look.flag = bannerColor(owner);
    if (owner >= sim::Continent::kFactionCount) {
        look.roof = {0.27f, 0.27f, 0.29f};
        look.cone = {0.16f, 0.17f, 0.20f};
        return look;
    }
    const V3 c = factionColor(owner);
    const auto light = [](const V3& v) { return 0.30f * v.x + 0.59f * v.y + 0.11f * v.z; };
    // `of` the stuff's own colour, the rest his, brought to its brightness.
    const auto cast = [&](const V3& stuff, float of) {
        const float k = light(stuff) / std::max(light(c), 0.08f);
        const auto mixed = [&](float own, float his) { return own * of + std::min(his * k, 0.7f) * (1 - of); };
        return V3{mixed(stuff.x, c.x), mixed(stuff.y, c.y), mixed(stuff.z, c.z)};
    };
    look.roof = cast({0.47f, 0.36f, 0.30f}, 0.76f);
    look.cone = cast({0.27f, 0.28f, 0.32f}, 0.66f);
    return look;
}

// Every town's look, given who holds each.
inline std::vector<OwnerLook> townLooks(const std::vector<uint8_t>& owners) {
    std::vector<OwnerLook> out;
    out.reserve(owners.size());
    for (uint8_t w : owners) out.push_back(ownerLook(w));
    return out;
}

// Who holds each town as `viewer` knows it (Conquest::knownOwner: what the game already shows of a town's holder;
// a town out of sight is nobody's).
inline std::vector<uint8_t> knownOwners(const sim::Conquest& c, uint8_t viewer) {
    std::vector<uint8_t> out;
    out.reserve(c.cities().size());
    for (size_t i = 0; i < c.cities().size(); ++i) out.push_back(c.knownOwner(viewer, static_cast<int32_t>(i)));
    return out;
}

}  // namespace illyria::game
