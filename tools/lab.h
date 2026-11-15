// The set-piece helpers of tools/orders_diag.cpp (raise, march, living), and the tactics lab for the tools: the lab itself
// (the scenario table, a fight under way) is the game library's, game/include/illyria/game/lab.h, where scenarios are
// added as game/src/lab/<name>.cpp. This header only brings it into `lab` for the tools.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "illyria/game/lab.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace lab {

using namespace illyria::sim;
using namespace illyria::game::lab;
using illyria::game::Formation;

// ------------------------------------------------------------------------------------------------- set-piece helpers

inline double D(Fixed f) { return f.toDouble(); }
inline Fixed F(double v) { return Fixed::fromRaw(static_cast<int64_t>(std::llround(v * 65536.0))); }
inline Vec3 at(double x, double y) { return {F(x), F(y), Fixed::zero()}; }
inline const Vec3 kEast{Fixed::one(), Fixed::zero(), Fixed::zero()};
inline const Vec3 kNorth{Fixed::zero(), Fixed::one(), Fixed::zero()};

inline double pct(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[static_cast<size_t>(p * static_cast<double>(v.size() - 1) + 0.5)];
}

struct Block {
    std::vector<EntityId> ids;
};

// `n` men of `t`, `abreast` to a rank, `gap` m between files and ranks, the front rank's middle at (x, y), facing `face`
// (east or west), of squad `squad` in `form`. `steady`: never breaks (for geometry alone).
inline Block raise(World& w, PlayerId side, UnitType t, int n, int abreast, double gap, double x, double y, double face, uint32_t squad,
                   FormationKind form, bool steady = false, int hp = 0) {
    Block b;
    UnitStats st = unitStats(t);
    if (steady) st.moraleShockPct = 0;
    if (hp > 0) st.maxHp = hp;
    for (int i = 0; i < n; ++i) {
        const int row = i / abreast, col = i % abreast;
        const int inRow = std::min(abreast, n - row * abreast);
        const double yy = y + (col - (inRow - 1) / 2.0) * gap;
        const double xx = x - face * row * gap;
        const EntityId id = w.spawnUnit(side, at(xx, yy), face > 0 ? kEast : -kEast, st);
        w.setSquad(id, squad, form);
        b.ids.push_back(id);
    }
    return b;
}

inline void march(std::vector<Command>& c, PlayerId side, const Block& b, const World& w, double dx, double dy, bool force = false) {
    for (EntityId id : b.ids) {
        const Unit* u = w.findUnit(id);
        Command m;
        m.player = side;
        m.unit = id;
        m.type = Command::Type::Move;
        m.force = force;
        m.target = u->pos + at(dx, dy);
        c.push_back(m);
    }
}

inline int living(const World& w, const Block& b, bool standing = true) {
    int n = 0;
    for (EntityId id : b.ids) {
        const Unit* u = w.findUnit(id);
        n += u != nullptr && u->alive() && (!standing || !u->routed);
    }
    return n;
}

// A tool-side way to add groups (the first lab commit's): still fought by the runner, but not in the game's table. Put
// new groups in game/src/lab/<name>.cpp as `void add_<name>(Lab&)` instead.
inline std::vector<std::function<void(Lab&)>>& registry() {
    static std::vector<std::function<void(Lab&)>> r;
    return r;
}
struct Register {
    explicit Register(std::function<void(Lab&)> fill) { registry().push_back(std::move(fill)); }
};

}  // namespace lab
