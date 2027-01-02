// Commanding the battle, as in Myth: selecting soldiers (one man, a squad,
// everyone of a type in view, a box, saved groups), formations, marching as
// they stand or in a formation, with a facing, and scattering. Every order becomes sim::Commands in pending_, so
// it reaches the simulation (and every lockstep peer) the same way.

#include <set>
#include <algorithm>
#include <cmath>
#include <map>

#include "illyria/game/battle.h"

namespace illyria::game {

using sim::UnitType;

namespace {

constexpr float kMinSpacing = 1.8f;
constexpr float kTapRadiusPx = 30.0f;
constexpr float kScatterMetres = 7.0f;  // how far they run from the centre
constexpr float kAimMetres = 1.5f;      // drag this far from the destination to set a facing
constexpr float kBoxSlopPx = 12.0f;     // a smaller box is a tap
constexpr float kCrescent = 3.84f;      // Encircle: 220 degrees of arc
constexpr int kBlockFrontMin = 20;      // blockFrontage: never fewer men than this abreast
constexpr float kBlockWiden = 1.6f;     // ... and the front is this many times the square root of the army
constexpr float kBlockMetres = 2.2f;    // blockFrontage men abreast, of the usual size: the front's width in metres
constexpr float kBlockStretch = 2.0f;   // an army as it stands this many times wider than the block is made into one
constexpr float kCrescentArc = 2.5f, kCrescentStep = 0.42f;  // the Crescent: at most this much of a turn, no more than this between two men
constexpr int kCrescentDeep = 16, kCircleDeep = 24;  // from this many men (over that many, a circle) they stand two deep
constexpr float kFullTurn = 6.2831853f;
constexpr float kVeeStep = 0.8f;        // V: each man this many gaps forward and out (1.13 gaps apart)

uint32_t hash32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}


// The way out at an angle from straight ahead, clockwise; and the radius at which men `step` of a turn apart stand `spacing`
// apart. (By the world's own sine: the library's differs in its last place from one machine to the next, and these are orders.)
V3 bearing(float a) {
    const sim::Fixed f = sim::Fixed::fromRatio(static_cast<int64_t>(a * 100000.0f), 100000);
    return {static_cast<float>(sim::sin(f).toDouble()), static_cast<float>(sim::cos(f).toDouble()), 0};
}
float ringRadius(float step, float spacing) { return spacing / (2.0f * bearing(step / 2).x) * 1.002f; }

// The least-cost matching of n rows to n columns (Kuhn-Munkres, n^3), `cost`
// row-major: for each row, its column.
std::vector<int> leastCostMatching(const std::vector<float>& cost, int n) {
    constexpr float kInf = 1e30f;
    std::vector<float> u(static_cast<size_t>(n) + 1), v(static_cast<size_t>(n) + 1);
    std::vector<int> p(static_cast<size_t>(n) + 1), way(static_cast<size_t>(n) + 1);
    for (int i = 1; i <= n; ++i) {
        p[0] = i;
        int j0 = 0;
        std::vector<float> minv(static_cast<size_t>(n) + 1, kInf);
        std::vector<char> used(static_cast<size_t>(n) + 1, 0);
        do {
            used[static_cast<size_t>(j0)] = 1;
            const int i0 = p[static_cast<size_t>(j0)];
            float delta = kInf;
            int j1 = 0;
            for (int j = 1; j <= n; ++j) {
                if (used[static_cast<size_t>(j)]) continue;
                const float cur = cost[static_cast<size_t>((i0 - 1) * n + j - 1)] - u[static_cast<size_t>(i0)] - v[static_cast<size_t>(j)];
                if (cur < minv[static_cast<size_t>(j)]) {
                    minv[static_cast<size_t>(j)] = cur;
                    way[static_cast<size_t>(j)] = j0;
                }
                if (minv[static_cast<size_t>(j)] < delta) {
                    delta = minv[static_cast<size_t>(j)];
                    j1 = j;
                }
            }
            for (int j = 0; j <= n; ++j) {
                if (used[static_cast<size_t>(j)]) {
                    u[static_cast<size_t>(p[static_cast<size_t>(j)])] += delta;
                    v[static_cast<size_t>(j)] -= delta;
                } else {
                    minv[static_cast<size_t>(j)] -= delta;
                }
            }
            j0 = j1;
        } while (p[static_cast<size_t>(j0)] != 0);
        do {
            const int j1 = way[static_cast<size_t>(j0)];
            p[static_cast<size_t>(j0)] = p[static_cast<size_t>(j1)];
            j0 = j1;
        } while (j0 != 0);
    }
    std::vector<int> col(static_cast<size_t>(n));
    for (int j = 1; j <= n; ++j) col[static_cast<size_t>(p[static_cast<size_t>(j)] - 1)] = j - 1;
    return col;
}

}  // namespace

const char* formationName(Formation f) {
    switch (f) {
        case Formation::Line: return "Line";
        case Formation::DoubleLine: return "Double line";
        case Formation::Box: return "Box";
        case Formation::Wedge: return "Wedge";
        case Formation::Loose: return "Loose";
        case Formation::Encircle: return "Encircle";
        case Formation::Vee: return "V";
        case Formation::Crescent: return "Crescent";
        case Formation::Circle: return "Circle";
    }
    return "?";
}

const char* formationPurpose(Formation f) {
    switch (f) {
        case Formation::Line: return "Wide: wraps a narrower front.";
        case Formation::DoubleLine: return "Deep: holds a wedge.";
        case Formation::Box: return "No back: stands against horse.";
        case Formation::Wedge: return "Breaks a single line.";
        case Formation::Loose: return "Spread out: arrows miss.";
        case Formation::Encircle: return "Rings a point; loses a melee.";  // (not offered: kPickerOrder)
        case Formation::Vee: return "Closes on a wedge.";
        case Formation::Crescent: return "Takes a wedge between its horns.";
        case Formation::Circle: return "All round: shields your bowmen.";
    }
    return "";
}

std::vector<FormationSlot> formationLayout(Formation f, int count, float spacing) {
    std::vector<FormationSlot> slots;
    if (count <= 0) return slots;
    // Ranks of `perRow`, `gap` apart side to side and `depth` front to back;
    // `stagger` shifts every other rank by that share of a gap (a short rank
    // centred is already shifted by half).
    const auto rows = [&](int perRow, float gap, float depth, float stagger) {
        for (int i = 0; i < count; ++i) {
            const int row = i / perRow, inRow = std::min(perRow, count - row * perRow);
            float col = static_cast<float>(i % perRow) - (inRow - 1) / 2.0f;
            if (row % 2 == 1 && (perRow - inRow) % 2 == 0) col += stagger;
            slots.push_back({{col * gap, -row * depth, 0}});
        }
    };
    switch (f) {
        case Formation::Line: rows(count, spacing, spacing, 0); break;                                // one rank
        case Formation::DoubleLine: rows(std::max(1, (count + 1) / 2), spacing, spacing, 0); break;  // two
        case Formation::Box: {
            // A hollow square: `side` gaps to a side, a man at each corner, the
            // front and flanks filled first so a short square leaves its gaps at
            // the back; every side faces out, each corner man out across it.
            // Under four men there is no square: they stand abreast.
            if (count < 4) {
                rows(count, spacing, spacing, 0);
                break;
            }
            const int side = (count + 3) / 4;
            const float half = static_cast<float>(side) * spacing / 2;
            const V3 out[4] = {{0, 1, 0}, {1, 0, 0}, {0, -1, 0}, {-1, 0, 0}};  // front, right, back, left
            const auto at = [&](int s, int k) {
                const float t = -half + static_cast<float>(k) * spacing;  // along the side from its first corner
                const V3 p = s == 0 ? V3{t, half, 0} : s == 1 ? V3{half, -t, 0} : s == 2 ? V3{-t, -half, 0} : V3{-half, t, 0};
                const V3 face = k == 0 ? (out[s] + out[(s + 3) % 4]).normalized() : out[s];
                return FormationSlot{p, face};
            };
            for (int s : {0, 1, 3})
                for (int k = 0; k < side; ++k) slots.push_back(at(s, k));
            // (Five men: front and flanks are six places. One place too many sent a march to a man who is not there.)
            if (static_cast<int>(slots.size()) > count) slots.resize(static_cast<size_t>(count));
            // The back takes the rest, spread along it.
            const int back = count - static_cast<int>(slots.size());
            for (int i = 0; i < back; ++i) slots.push_back(at(2, back == side ? i : (i * side + side / 2) / back % side));
            return slots;  // centred on the square, not on the men
        }
        case Formation::Loose:
            // A wide skirmish line, each man a little out of true.
            rows(std::max(1, (count + 1) / 2), spacing * 2.2f, spacing * 2.2f, 0);
            for (size_t i = 0; i < slots.size(); ++i) {
                const float h = static_cast<float>((static_cast<uint64_t>(i) * 2654435761u) % 1000) / 1000.0f;  // (64 bits said outright: a size_t is 32 on the web, and the men stood elsewhere there)
                slots[i].pos = slots[i].pos + V3{(h - 0.5f) * spacing * 0.6f, (std::fmod(h * 7.0f, 1.0f) - 0.5f) * spacing * 0.8f, 0};
            }
            break;
        case Formation::Wedge:
            // One at the point, two behind, three behind them...
            for (int row = 0, placed = 0; placed < count; ++row) {
                const int inRow = std::min(row + 1, count - placed);
                for (int k = 0; k < inRow; ++k, ++placed)
                    slots.push_back({{(static_cast<float>(k) - (inRow - 1) / 2.0f) * spacing, -row * spacing, 0}});
            }
            break;
        case Formation::Vee:
            // The point at the back, the arms reaching forward and out at 45
            // degrees, one man a step forward and to the side of the last.
            for (int i = 0; i < count; ++i) {
                const int k = (i + 1) / 2;
                const float side = i == 0 ? 0.0f : (i % 2 == 1 ? -1.0f : 1.0f);
                slots.push_back({{side * k * spacing * kVeeStep, k * spacing * kVeeStep, 0}});
            }
            break;
        case Formation::Encircle: {
            // A crescent around the point itself (the foe to pin, or the hero
            // to guard), bowed forward, everyone facing out. The radius gives
            // each man his gap along the arc, and never closes in on the centre.
            const float step = count > 1 ? kCrescent / static_cast<float>(count - 1) : 0;
            const float radius = std::max(spacing * 2.5f, count > 1 ? ringRadius(step, spacing) : 0);
            for (int i = 0; i < count; ++i) {
                const float a = count > 1 ? -kCrescent / 2 + step * static_cast<float>(i) : 0;
                const V3 out = bearing(a);
                slots.push_back({out * radius, out});
            }
            return slots;  // centred on the point, not on the men
        }
        case Formation::Crescent: {
            // A bow, the middle at the back, the horns forward, each man turned half in toward what it closes on. Two ranks of
            // a big body, the second in the first's gaps.
            const int first = count >= kCrescentDeep ? (count + 1) / 2 : count;
            const float arc = std::min(kCrescentArc, kCrescentStep * static_cast<float>(first - 1)), step = first > 1 ? arc / static_cast<float>(first - 1) : 0;
            const float radius = first > 1 ? ringRadius(step, spacing) : 0;
            for (int i = 0; i < count; ++i) {
                const bool second = i >= first;
                const float a = -arc / 2 + step * (static_cast<float>(second ? i - first : i) + (second ? 0.5f : 0.0f));
                const V3 out = bearing(a);
                slots.push_back({V3{out.x, -out.y, 0} * (radius + (second ? spacing : 0)), V3{-out.x, out.y + 1, 0}.normalized()});
            }
            break;
        }
        case Formation::Circle: {
            // A ring, everyone facing out; a big body two, one inside the other. Under four there is no ring: abreast.
            if (count < 4) {
                rows(count, spacing, spacing, 0);
                break;
            }
            const int outer = count > kCircleDeep ? (count + 8) / 2 : count;
            for (int i = 0; i < count; ++i) {
                const bool in = i >= outer;
                const int n = in ? count - outer : outer, k = in ? i - outer : i;
                const V3 out = bearing(kFullTurn * static_cast<float>(k) / static_cast<float>(n));
                slots.push_back({out * ringRadius(kFullTurn / static_cast<float>(n), spacing), out});
            }
            return slots;  // centred on the ring
        }
    }
    // Centre the formation on its own centroid.
    V3 mean;
    for (const FormationSlot& s : slots) mean = mean + s.pos;
    mean = mean * (1.0f / static_cast<float>(slots.size()));
    for (FormationSlot& s : slots) s.pos = s.pos - mean;
    return slots;
}

std::vector<V3> formationSlots(Formation f, int count, float spacing) {
    std::vector<V3> out;
    for (const FormationSlot& s : formationLayout(f, count, spacing)) out.push_back(s.pos);
    return out;
}

float formationPace(Formation f) {
    switch (f) {
        case Formation::Box:
        case Formation::Circle: return 0.7f;  // facing every way at once: slow
        case Formation::Crescent:
        case Formation::Line:
        case Formation::DoubleLine:
        case Formation::Wedge:
        case Formation::Vee:
        case Formation::Encircle: return 0.9f;
        case Formation::Loose: return 1.0f;
    }
    return 0.9f;
}

float formationSpacing(UnitType type) {
    return std::max(kMinSpacing, static_cast<float>(sim::unitStats(type).radius.toDouble()) * 2.6f);
}

Post postOf(UnitType type) {
    switch (roleOf(type)) {
        case Role::Siege: return Post::Siege;
        case Role::Ranged:
        case Role::Bomber:
        case Role::Caster:
        case Role::Healer:
        case Role::Flier:
        case Role::Scout: return Post::Rear;
        case Role::Melee: break;
    }
    switch (type) {
        case UnitType::LightCavalry:
        case UnitType::HeavyCavalry:
        case UnitType::WolfRiders:
        case UnitType::Unicorns: return Post::Cavalry;
        case UnitType::Hero: return Post::Hero;
        default: return Post::Foot;
    }
}

int blockFrontage(int count) {
    // A square army has a front of its side; a Myth line is a little wider than it is deep.
    return std::max(kBlockFrontMin, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(std::max(0, count))) * kBlockWiden)));
}

int dragFrontage(float metres) {
    constexpr float kShortDrag = 12.0f;  // a shorter drag only turns the army
    if (metres < kShortDrag) return 0;
    return std::max(8, static_cast<int>(std::lround(metres / kBlockMetres)));
}

std::vector<FormationSlot> blockLayout(const std::vector<UnitType>& types, int front) {
    const int total = static_cast<int>(types.size());
    std::vector<FormationSlot> out(types.size());
    if (total == 0) return out;
    constexpr int kPosts = 5;
    std::vector<size_t> men[kPosts];
    float gap[kPosts] = {};
    for (size_t i = 0; i < types.size(); ++i) {
        const int p = static_cast<int>(postOf(types[i]));
        men[p].push_back(i);
        gap[p] = std::max(gap[p], std::max(kMinSpacing, formationSpacing(types[i])));
    }
    const auto count = [&](Post p) { return static_cast<int>(men[static_cast<int>(p)].size()); };
    const auto at = [&](Post p) -> std::vector<size_t>& { return men[static_cast<int>(p)]; };
    const float spaceOf[kPosts] = {gap[0], gap[1], gap[2], gap[3], gap[4]};
    const int cavalry = count(Post::Cavalry);
    // The horse ride the flanks of the front: two columns a side.
    constexpr int kWingColumns = 2;
    const int abreast = front > 0 ? std::clamp(front, std::min(8, total), std::max(8, total)) : blockFrontage(total);
    const int perRank = std::max(6, abreast - (cavalry > 0 ? 2 * kWingColumns : 0));
    const float frontMetres = static_cast<float>(abreast) * kBlockMetres;
    float y = 0, half = 0;  // the next rank's depth, and the widest rank's half width
    // A post's men in centred ranks of at most perRank, balanced so none is a stub.
    const auto ranks = [&](Post post) {
        const int n = count(post), p = static_cast<int>(post);
        if (n == 0) return;
        // Capped in men, and in metres: big soldiers (giants, elephants) take more room abreast.
        const int fits = std::max(1, static_cast<int>(frontMetres / spaceOf[p]) + 1), cap = std::min(perRank, fits);
        const int rows = (n + cap - 1) / cap, per = (n + rows - 1) / rows;
        for (int i = 0; i < n; ++i) {
            const int row = i / per, inRow = std::min(per, n - row * per);
            const float col = static_cast<float>(i % per) - static_cast<float>(inRow - 1) / 2.0f;
            out[men[p][static_cast<size_t>(i)]] = {{col * spaceOf[p], y - static_cast<float>(row) * spaceOf[p], 0}};
            half = std::max(half, (static_cast<float>(inRow) - 1) / 2.0f * spaceOf[p]);
        }
        y -= static_cast<float>(rows) * spaceOf[p] + spaceOf[p] * 0.5f;
    };
    // The foot at the front; with none, the first post there is.
    for (Post post : {Post::Foot, Post::Hero, Post::Rear, Post::Siege}) ranks(post);
    if (cavalry > 0) {
        const int p = static_cast<int>(Post::Cavalry), left = cavalry / 2;
        const float s = spaceOf[p];
        for (int i = 0; i < cavalry; ++i) {
            const bool onLeft = i < left;
            const int k = onLeft ? i : i - left;
            const int column = k % kWingColumns, row = k / kWingColumns;
            const float x = (half + s * (0.5f + 1.0f) + static_cast<float>(column) * s) * (onLeft ? -1.0f : 1.0f);
            out[at(Post::Cavalry)[static_cast<size_t>(i)]] = {{x, -static_cast<float>(row) * s, 0}};
        }
    }
    // Centred: across on the middle of the front, down the depth on the middle of the men.
    float lo = 1e30f, hi = -1e30f, mean = 0;
    for (const FormationSlot& s : out) lo = std::min(lo, s.pos.x), hi = std::max(hi, s.pos.x), mean += s.pos.y;
    mean /= static_cast<float>(out.size());
    for (FormationSlot& s : out) s.pos = {s.pos.x - (lo + hi) / 2, s.pos.y - mean, 0};
    return out;
}

Formation defaultFormation(UnitType type) {
    // The world's rule (sim::musterFormation: a Conquest's armies are raised by it); a lord's guard, when he has one, is a box.
    const sim::FormationKind f = sim::musterFormation(type);
    return f == sim::FormationKind::None ? Formation::Box : static_cast<Formation>(static_cast<int>(f) - 1);
}

// --- Selection --------------------------------------------------------------

std::vector<sim::EntityId> Battle::selectedAlive() const {
    std::vector<sim::EntityId> out;
    for (sim::EntityId id : selection_)
        if (world_->units()[id - 1].alive()) out.push_back(id);
    return out;
}

void Battle::refreshSelection() {
    std::sort(selection_.begin(), selection_.end());
    selection_.erase(std::unique(selection_.begin(), selection_.end()), selection_.end());
    // (Sorted: any id past this world's last unit is at the end, and is not a unit of it.)
    const size_t n = world_->units().size();
    selection_.erase(std::upper_bound(selection_.begin(), selection_.end(), static_cast<sim::EntityId>(n)), selection_.end());
    if (!selection_.empty() && selection_.front() == sim::kNoEntity) selection_.erase(selection_.begin());
    selectedFlag_.assign(n, 0);
    for (sim::EntityId id : selection_) selectedFlag_[id - 1] = 1;
}

void Battle::select(std::vector<sim::EntityId> units) { applySelection(std::move(units)); }

void Battle::applySelection(std::vector<sim::EntityId> units) {
    std::erase_if(units, [&](sim::EntityId id) {
        const sim::Unit* u = world_->findUnit(id);
        return u == nullptr || !u->alive() || !controllable(*u);
    });
    selection_ = std::move(units);
    refreshSelection();
    keepSelectedMen();
    // Every selection starts as it stands (keepShape).
    selKeep_ = true;
    selShape_ = {};
    if (selection_.empty()) return;
    if (!selection_.empty()) answer(Situation::Selected, selection_);
    // Their own squad's formation if they are of one squad, else what suits their kind.
    int squad = -2;  // none yet
    bool oneSquad = true, oneType = true;
    int type = -1;
    const auto note = [&](int s, int t) {
        if (squad == -2) squad = s, type = t;
        oneSquad = oneSquad && s >= 0 && squad == s;
        oneType = oneType && type == t;
    };
    for (sim::EntityId id : selection_) note(squadOfUnit_[id - 1], static_cast<int>(world_->units()[id - 1].stats.type));
    selFormation_ = oneSquad && squad >= 0 ? squads_[static_cast<size_t>(squad)].formation
                    : oneType              ? defaultFormation(static_cast<UnitType>(type))
                                           : Formation::Line;
}

void Battle::clearSelection() {
    selection_.clear();
    selMen_.clear();
    refreshSelection();
}

void Battle::selectSquad(int index) {
    if (index < 0 || index >= static_cast<int>(squads_.size()) || squads_[static_cast<size_t>(index)].owner != local_) return;
    // The Guard key, then a card: that squad is the one to guard (as a click on its men is).
    if (orderMode_ == OrderMode::Guard && !selectedAlive().empty()) {
        for (sim::EntityId id : squads_[static_cast<size_t>(index)].members)
            if (world_->units()[id - 1].alive()) {
                orderGuard(id);
                break;
            }
        return;
    }
    select(squads_[static_cast<size_t>(index)].members);
}

void Battle::toggleSquad(int index) {
    if (index < 0 || index >= static_cast<int>(squads_.size()) || squads_[static_cast<size_t>(index)].owner != local_) return;
    if (orderMode_ == OrderMode::Guard) return selectSquad(index);
    const std::vector<sim::EntityId>& his = squads_[static_cast<size_t>(index)].members;
    std::vector<sim::EntityId> now = selectedAlive();
    const auto picked = [&](sim::EntityId id) { return std::find(now.begin(), now.end(), id) != now.end(); };
    const bool whole = std::all_of(his.begin(), his.end(), [&](sim::EntityId id) { return !world_->units()[id - 1].alive() || picked(id); });
    if (whole) std::erase_if(now, [&](sim::EntityId id) { return std::find(his.begin(), his.end(), id) != his.end(); });
    else
        for (sim::EntityId id : his)
            if (!picked(id)) now.push_back(id);
    select(std::move(now));
}

int Battle::selectedSquad() const {
    const std::vector<sim::EntityId> alive = selectedAlive();
    // The squad of the first selected man, and every selected man of it.
    if (alive.empty()) return -1;
    const int squad = squadOfUnit_[alive.front() - 1];
    if (squad < 0) return -1;
    for (sim::EntityId id : alive)
        if (squadOfUnit_[id - 1] != squad) return -1;
    return static_cast<int>(alive.size()) == aliveCount(squads_[static_cast<size_t>(squad)]) ? squad : -1;
}

int Battle::squadSelection(const Squad& s) const {
    int alive = 0, chosen = 0;
    for (sim::EntityId id : s.members) {
        if (!world_->units()[id - 1].alive()) continue;
        ++alive;
        chosen += isSelected(id);
    }
    return chosen == 0 ? 0 : chosen == alive ? 2 : 1;
}

Battle::GroupMen Battle::groupMen(int slot) const {
    GroupMen out;
    const Group& g = groups_[static_cast<size_t>(slot)];
    if (!conquest_) {
        for (sim::EntityId id : g.units)
            if (world_->units()[id - 1].alive()) out.units.push_back(id);
        return out;
    }
    // The units that are some man (presentConquest), found by his id.
    std::map<uint32_t, sim::EntityId> unitOf;
    for (size_t i = 0; i < manOfUnit_.size(); ++i)
        if (manOfUnit_[i]) unitOf[manOfUnit_[i]] = static_cast<sim::EntityId>(i + 1);
    for (uint32_t man : g.men) {
        if (const auto it = unitOf.find(man); it != unitOf.end()) out.units.push_back(it->second);
    }
    return out;
}

size_t Battle::groupSize(int slot) const {
    const Group& g = groups_[static_cast<size_t>(slot)];
    return conquest_ ? g.men.size() : g.units.size();
}

const char* Battle::groupLabel(int slot) const {
    int type = -1;
    bool mixed = false;
    const auto note = [&](int t) {
        if (type < 0) type = t;
        else if (type != t) mixed = true;
    };
    const Group& g = groups_[static_cast<size_t>(slot)];
    if (!conquest_) {
        for (sim::EntityId id : g.units) note(static_cast<int>(world_->units()[id - 1].stats.type));
    } else {
        const GroupMen m = groupMen(slot);
        for (sim::EntityId id : m.units) note(static_cast<int>(world_->units()[id - 1].stats.type));
    }
    if (type < 0) return "";
    return mixed ? "Mixed" : sim::unitTypeName(static_cast<sim::UnitType>(type));
}

int Battle::groupSelection(int slot) const {
    const GroupMen m = groupMen(slot);
    int chosen = 0;
    for (sim::EntityId id : m.units) chosen += isSelected(id);
    if (chosen == 0) return 0;
    return chosen == m.alive() && m.alive() == static_cast<int>(selectedAlive().size()) ? 2 : 1;
}

int Battle::unitAt(const Camera& camera, float x, float y, float pixelScale) const {
    int best = -1;
    const auto& units = world_->units();
    // The man under the tap, the nearest to the eye of those it is under.
    if (manBoxes_.size() >= units.size() * 6) {
        const V3 eye = camera.eye();
        const float margin = 3 * pixelScale;
        float nearest = 1e30f;
        for (size_t i = 0; i < units.size(); ++i) {
            const float* b = &manBoxes_[i * 6];
            if (!units[i].alive() || std::isnan(b[0])) continue;
            float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
            bool seen = true;
            for (int c = 0; c < 4; ++c) {
                const V3 corner{c & 1 ? b[3] : b[0], c & 1 ? b[4] : b[1], c & 2 ? b[5] : b[2]};
                float px, py;
                seen = seen && camera.project(corner, px, py);
                x0 = std::min(x0, px), x1 = std::max(x1, px), y0 = std::min(y0, py), y1 = std::max(y1, py);
            }
            if (!seen || x < x0 - margin || x > x1 + margin || y < y0 - margin || y > y1 + margin) continue;
            const float d = (unitPosition(i) - eye).length();
            if (d < nearest) {
                nearest = d;
                best = static_cast<int>(i);
            }
        }
        if (best >= 0) return best;
    }
    // Else (zoomed far out, a speck) the nearest within reach of the tap.
    float bestD2 = kTapRadiusPx * pixelScale * kTapRadiusPx * pixelScale;
    for (size_t i = 0; i < units.size(); ++i) {
        if (!units[i].alive()) continue;
        float px, py;
        const V3 p = unitPosition(i) + V3{0, 0, static_cast<float>(units[i].stats.height.toDouble()) * 0.5f};
        if (!camera.project(p, px, py)) continue;
        const float d2 = (px - x) * (px - x) + (py - y) * (py - y);
        if (d2 < bestD2) {
            bestD2 = d2;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void Battle::selectVisibleOfType(const Camera& camera, UnitType type) {
    std::vector<sim::EntityId> out;
    const auto& units = world_->units();
    const auto inView = [&](const V3& at) {
        float px, py;
        return camera.project(at, px, py) && px >= 0 && py >= 0 && px <= camera.width() && py <= camera.height();
    };
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive() || u.owner != local_ || static_cast<UnitType>(u.stats.type) != type) continue;
        if (inView(unitPosition(i))) out.push_back(u.id);
    }
    select(std::move(out));
}

void Battle::selectInRect(const Camera& camera, float x0, float y0, float x1, float y1, bool additive) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    std::vector<sim::EntityId> out = additive ? selection_ : std::vector<sim::EntityId>{};
    const auto& units = world_->units();
    const auto inside = [&](const V3& p) {
        float px, py;
        return camera.project(p, px, py) && px >= x0 && px <= x1 && py >= y0 && py <= y1;
    };
    for (size_t i = 0; i < units.size(); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive() || u.owner != local_) continue;
        if (inside(unitPosition(i) + V3{0, 0, static_cast<float>(u.stats.height.toDouble()) * 0.5f})) out.push_back(u.id);
    }
    select(std::move(out));
}

void Battle::selectHeroes() {
    std::vector<sim::EntityId> out;
    for (const sim::Unit& u : world_->units())
        if (u.alive() && u.owner == local_ && static_cast<UnitType>(u.stats.type) == UnitType::Hero) out.push_back(u.id);
    select(std::move(out));
}

void Battle::assignGroup(int slot) {
    if (slot < 0 || slot >= kGroupSlots) return;
    // (A conquest's group is of men, not of the units they are in the world as: see Group. Its shape is not kept: it names units.)
    if (conquest_) groups_[static_cast<size_t>(slot)] = {{}, selMen_, selFormation_, {}};
    else groups_[static_cast<size_t>(slot)] = {selectedAlive(), {}, selFormation_, selectionShape()};
}

int Battle::saveGroup() {
    if (selectedAlive().empty()) return -1;
    // Keys 1-9, then 0, as along the keyboard.
    for (int k = 1; k <= kGroupSlots; ++k) {
        const int slot = k % kGroupSlots;
        if (groupMen(slot).alive() > 0) continue;
        assignGroup(slot);
        return slot;
    }
    return -1;
}

bool Battle::recallGroup(int slot) {
    if (slot < 0 || slot >= kGroupSlots) return false;
    const Group& g = groups_[static_cast<size_t>(slot)];
    if (conquest_) {
        GroupMen m = groupMen(slot);
        select(std::move(m.units));
    } else {
        select(g.units);
    }
    if (selection_.empty()) return false;
    selFormation_ = g.formation;
    selShape_ = g.shape;  // it marches as it stood when saved
    return true;
}

void Battle::clearGroup(int slot) {
    if (slot >= 0 && slot < kGroupSlots) groups_[static_cast<size_t>(slot)] = {};
}

int Battle::ungroupSelection() {
    int gone = 0;
    for (int slot = 0; slot < kGroupSlots; ++slot) {
        const GroupMen m = groupMen(slot);
        int chosen = 0;
        for (sim::EntityId id : m.units) chosen += isSelected(id);
        if (m.alive() == 0 || chosen < m.alive()) continue;
        clearGroup(slot);
        ++gone;
    }
    return gone;
}

std::pair<int, int> Battle::splitSelection() {
    std::vector<sim::EntityId> all = selectedAlive();
    if (all.size() < 2) return {-1, -1};
    // Whole groups split in two give up their slots to the halves.
    std::array<Group, kGroupSlots> before;
    std::copy(std::begin(groups_), std::end(groups_), before.begin());
    ungroupSelection();
    int freeSlots = 0;
    for (int k = 0; k < kGroupSlots; ++k) freeSlots += groupMen(k).alive() == 0;
    if (freeSlots < 2) {
        std::copy(before.begin(), before.end(), std::begin(groups_));
        return {-1, -1};
    }
    // The longer way of the body: of the four ways across the ground, the one the men are spread farthest along.
    const V3 mid = centreOf(all);
    const V3 ways[4] = {{1, 0, 0}, {0, 1, 0}, {0.70710678f, 0.70710678f, 0}, {0.70710678f, -0.70710678f, 0}};
    V3 along = ways[0];
    float widest = -1;
    for (const V3& w : ways) {
        float spread = 0;
        for (sim::EntityId id : all) spread += std::pow((toV3(world_->units()[id - 1].pos) - mid).dot(w), 2.0f);
        if (spread > widest) widest = spread, along = w;
    }
    std::map<int, std::vector<sim::EntityId>> kinds;
    for (sim::EntityId id : all) kinds[static_cast<int>(world_->units()[id - 1].stats.type)].push_back(id);
    std::vector<sim::EntityId> halves[2];
    for (auto& [kind, men] : kinds) {
        std::sort(men.begin(), men.end(), [&](sim::EntityId a, sim::EntityId b) {
            const float da = (toV3(world_->units()[a - 1].pos) - mid).dot(along), db = (toV3(world_->units()[b - 1].pos) - mid).dot(along);
            return da != db ? da < db : a < b;
        });
        // (The odd man of a kind goes to the smaller half.)
        const size_t first = men.size() / 2 + (men.size() % 2 != 0 && halves[0].size() <= halves[1].size() ? 1 : 0);
        for (size_t i = 0; i < men.size(); ++i) halves[i < first ? 0 : 1].push_back(men[i]);
    }
    const Formation keep = selFormation_;
    int slots[2] = {-1, -1};
    for (const int h : {1, 0}) {  // (the second first: the first half is the one left selected)
        select(halves[h]);
        selFormation_ = keep;
        slots[h] = saveGroup();
    }
    if (slots[0] > slots[1] && slots[1] != 0) {
        std::swap(groups_[static_cast<size_t>(slots[0])], groups_[static_cast<size_t>(slots[1])]);
        std::swap(slots[0], slots[1]);
    }
    return {slots[0], slots[1]};
}

bool Battle::cycleGroup(int dir) {
    struct Stop {
        std::vector<sim::EntityId> units;
        int slot;  // the saved group's slot, or -1 for a squad
    };
    std::vector<Stop> stops;
    std::set<sim::EntityId> grouped;
    for (int k = 1; k <= kGroupSlots; ++k) {  // as along the keyboard: 1-9, then 0
        const int slot = k % kGroupSlots;
        GroupMen m = groupMen(slot);
        if (m.alive() == 0) continue;
        grouped.insert(m.units.begin(), m.units.end());
        stops.push_back({std::move(m.units), slot});
    }
    for (const Squad& s : squads_) {
        if (s.owner != local_ || !controllable(s)) continue;
        Stop stop{{}, -1};
        bool inGroup = false;
        for (sim::EntityId id : s.members) {
            if (!world_->units()[id - 1].alive()) continue;
            stop.units.push_back(id);
            inGroup |= grouped.count(id) > 0;
        }
        if (!stop.units.empty() && !inGroup) stops.push_back(std::move(stop));
    }
    if (stops.empty()) return false;
    const std::vector<sim::EntityId> now = selectedAlive();
    const auto same = [&](const Stop& st) {
        std::vector<sim::EntityId> a = st.units, b = now;
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        return a == b;
    };
    const int n = static_cast<int>(stops.size());
    int at = -1;
    for (int i = 0; i < n && at < 0; ++i)
        if (!now.empty() && same(stops[static_cast<size_t>(i)])) at = i;
    const int to = at < 0 ? (dir >= 0 ? 0 : n - 1) : ((at + (dir >= 0 ? 1 : n - 1)) % n);
    const Stop& stop = stops[static_cast<size_t>(to)];
    if (stop.slot >= 0) return recallGroup(stop.slot);
    select(stop.units);
    return true;
}

// --- Orders -----------------------------------------------------------------

V3 Battle::centreOf(const std::vector<sim::EntityId>& units) const {
    V3 sum;
    int n = 0;
    for (sim::EntityId id : units) {
        if (!world_->units()[id - 1].alive()) continue;
        sum += toV3(world_->units()[id - 1].pos);
        ++n;
    }
    return n > 0 ? sum * (1.0f / static_cast<float>(n)) : sum;
}

V3 Battle::selectionFacing() const {
    if (const int s = selectedSquad(); s >= 0) return squads_[static_cast<size_t>(s)].facing;
    V3 sum;
    // (The front each was given with his last order, else his squad's; not the way he looks: in a ring they look every way.)
    for (sim::EntityId id : selectedAlive()) {
        const int squad = squadOfUnit_[id - 1];
        sum += id - 1 < slots_.size() && slots_[id - 1].order != 0 ? flat(slots_[id - 1].front).normalized()
               : squad >= 0                                         ? flat(squads_[static_cast<size_t>(squad)].facing).normalized()
                                                                    : toV3(world_->units()[id - 1].facing);
    }
    sum = flat(sum).normalized();
    return sum.length() > 0 ? sum : V3{1, 0, 0};
}

std::vector<FormationSlot> Battle::placeFormation(const std::vector<sim::EntityId>& units, Formation formation, const V3& to,
                                                  const V3& facing) const {
    // Room for the biggest of them.
    float spacing = kMinSpacing;
    for (sim::EntityId id : units)
        spacing = std::max(spacing, formationSpacing(static_cast<UnitType>(world_->units()[id - 1].stats.type)));
    std::vector<FormationSlot> slots = formationLayout(formation, static_cast<int>(units.size()), spacing);
    const V3 right{facing.y, -facing.x, 0};
    for (FormationSlot& s : slots) {
        s.pos = to + right * s.pos.x + facing * s.pos.y;
        s.face = right * s.face.x + facing * s.face.y;
    }
    return slots;
}

void Battle::moveSquad(const Squad& squad, const V3& to) {
    squad.goal = to;
    squad.hasGoal = true;
    // A squad out of reach of its men in the world is marched whole (marchOrder's rule).
    if (conquest_ && (squad.members.empty() || beyondReach(squadCentre(squad, false), to))) {
        marchArmies({squad.army}, to);
        return;
    }
    std::vector<sim::EntityId> alive;
    for (sim::EntityId id : squad.members)
        if (world_->units()[id - 1].alive()) alive.push_back(id);
    moveGroup(squad.owner, std::move(alive), squad.formation, to, nullptr, squad.facing, false, squad.owner != local_);
}

void Battle::moveGroup(sim::PlayerId owner, std::vector<sim::EntityId> alive, Formation formation, const V3& to,
                       const V3* face, const V3& fallbackFacing, bool force, bool besideOthers) {
    if (alive.empty()) return;
    if (owner == local_) markOrdered(alive);
    const V3 from = centreOf(alive);
    V3 facing = flat(face ? *face : to - from).normalized();
    if (facing.length() == 0) facing = fallbackFacing;
    tellFormation(owner, alive, formation);
    std::vector<MarchOrder> plan = planFormation(alive, formation, to, facing);
    V3 goal = to;
    if (besideOthers) {
        // (As the player's own: a place where others of the side stand is taken beside them.)
        const std::vector<MarchOrder> asked = plan;
        ownGround(plan, facing, owner);
        if (!plan.empty()) goal = to + (plan.front().target - asked.front().target);
    }
    sendMarch(owner, plan, from, goal, facing, formationPace(formation), force);
}

void Battle::tellFormation(sim::PlayerId owner, const std::vector<sim::EntityId>& men, Formation formation) {
    // The world keeps each man's formation (its strength and its cost: world_formation.cpp): told when it changes.
    for (sim::EntityId id : men) {
        if (world_->units()[id - 1].formation == simFormation(formation)) continue;
        sim::Command c{owner, id, sim::Command::Type::SetFormation, {}};
        c.formation = simFormation(formation);
        pending_.push_back(c);
    }
}

bool Battle::blockFits(Formation formation, int count) {
    // The rank formations of a big army; the wedge, V, box and crescent are their own shapes.
    const bool ranked = formation == Formation::Line || formation == Formation::DoubleLine || formation == Formation::Loose;
    return ranked && count > blockFrontage(count);
}

bool Battle::standsTooWide(const std::vector<sim::EntityId>& units) const {
    if (!blockFits(Formation::Line, static_cast<int>(units.size()))) return false;
    // The width of the arrangement across its front, against the block's.
    const Shape shape = selectionShape();
    const V3 right{shape.front.y, -shape.front.x, 0};
    float lo = 1e30f, hi = -1e30f;
    std::vector<UnitType> types;
    for (size_t k = 0; k < shape.ids.size(); ++k) {
        if (std::find(units.begin(), units.end(), shape.ids[k]) == units.end()) continue;
        const float x = shape.offset[k].dot(right);
        lo = std::min(lo, x), hi = std::max(hi, x);
        types.push_back(static_cast<UnitType>(world_->units()[shape.ids[k] - 1].stats.type));
    }
    float blo = 1e30f, bhi = -1e30f;
    for (const FormationSlot& s : blockLayout(types)) blo = std::min(blo, s.pos.x), bhi = std::max(bhi, s.pos.x);
    return hi - lo > kBlockStretch * (bhi - blo);
}

std::vector<Battle::MarchOrder> Battle::planBlock(const std::vector<sim::EntityId>& units, const V3& to, const V3& facing, int front) const {
    const V3 right{facing.y, -facing.x, 0};
    const auto pos = [&](sim::EntityId id) { return toV3(world_->units()[id - 1].pos); };
    const V3 from = centreOf(units);
    const auto ahead = [&](sim::EntityId id) { return (pos(id) - from).dot(facing); };
    const auto across = [&](sim::EntityId id) { return (pos(id) - from).dot(right); };
    std::vector<UnitType> types;
    for (sim::EntityId id : units) types.push_back(static_cast<UnitType>(world_->units()[id - 1].stats.type));
    const std::vector<FormationSlot> layout = blockLayout(types, front);
    // The men of each post, and the places of their post.
    std::map<int, std::vector<sim::EntityId>> men;
    std::map<int, std::vector<size_t>> places;
    for (size_t i = 0; i < units.size(); ++i) {
        const int post = static_cast<int>(postOf(types[i]));
        men[post].push_back(units[i]);
        places[post].push_back(i);
    }
    std::vector<MarchOrder> plan;
    const auto order = [&](sim::EntityId id, size_t slot) {
        const FormationSlot& s = layout[slot];
        plan.push_back({id, to + right * s.pos.x + facing * s.pos.y, right * s.face.x + facing * s.face.y});
    };
    for (auto& [post, ids] : men) {
        std::vector<size_t>& slots = places[post];
        if (post == static_cast<int>(Post::Cavalry)) {
            // Each wing's: the horse furthest left take the left.
            std::stable_sort(ids.begin(), ids.end(), [&](sim::EntityId a, sim::EntityId b) { return across(a) < across(b); });
            std::stable_sort(slots.begin(), slots.end(), [&](size_t a, size_t b) { return layout[a].pos.x < layout[b].pos.x; });
            for (size_t k = 0; k < ids.size(); ++k) order(ids[k], slots[k]);
            continue;
        }
        // The nearest the front take the front ranks, and within a rank keep their left to right.
        std::stable_sort(ids.begin(), ids.end(), [&](sim::EntityId a, sim::EntityId b) { return ahead(a) > ahead(b); });
        std::stable_sort(slots.begin(), slots.end(), [&](size_t a, size_t b) {
            const float ya = layout[a].pos.y, yb = layout[b].pos.y;
            return std::abs(ya - yb) > 0.01f ? ya > yb : layout[a].pos.x < layout[b].pos.x;
        });
        for (size_t start = 0; start < slots.size();) {
            size_t end = start;
            while (end < slots.size() && std::abs(layout[slots[end]].pos.y - layout[slots[start]].pos.y) <= 0.01f) ++end;
            std::vector<sim::EntityId> rank(ids.begin() + static_cast<long>(start), ids.begin() + static_cast<long>(end));
            std::stable_sort(rank.begin(), rank.end(), [&](sim::EntityId a, sim::EntityId b) { return across(a) < across(b); });
            for (size_t k = start; k < end; ++k) order(rank[k - start], slots[k]);
            start = end;
        }
    }
    std::sort(plan.begin(), plan.end(), [](const MarchOrder& a, const MarchOrder& b) { return a.id < b.id; });
    return plan;
}

std::vector<Battle::MarchOrder> Battle::planBow(const std::vector<sim::EntityId>& units, Formation formation, const V3& to, const V3& facing) const {
    // The crescent, the circle and the square: the foot, the horse and the heroes make the bow, the ring or the sides; bowmen, wizards, healers and
    // engines stand behind the one and inside the other.
    std::vector<sim::EntityId> edge, kept;
    float gapEdge = kMinSpacing, gapKept = kMinSpacing;
    for (sim::EntityId id : units) {
        const UnitType type = static_cast<UnitType>(world_->units()[id - 1].stats.type);
        const Post post = postOf(type);
        const bool in = post == Post::Rear || post == Post::Siege;
        (in ? kept : edge).push_back(id);
        float& gap = in ? gapKept : gapEdge;
        gap = std::max(gap, formationSpacing(type));
    }
    if (edge.size() < 4 || kept.empty()) edge = units, kept.clear(), gapEdge = std::max(gapEdge, gapKept);
    const int n = static_cast<int>(edge.size()), m = static_cast<int>(kept.size());
    std::vector<FormationSlot> ring = formationLayout(formation, n, gapEdge), inside;
    if (m > 0 && formation == Formation::Crescent) {
        // In ranks behind the bow's back, no wider than it.
        float back = 1e9f, half = 0;
        for (const FormationSlot& s : ring) back = std::min(back, s.pos.y), half = std::max(half, std::abs(s.pos.x));
        const int abreast = std::clamp(static_cast<int>(half * 1.4f / gapKept) + 1, 1, m);
        for (int i = 0; i < m; ++i) {
            const int row = i / abreast, inRow = std::min(abreast, m - row * abreast);
            inside.push_back({{(static_cast<float>(i % abreast) - static_cast<float>(inRow - 1) / 2) * gapKept, back - gapEdge - static_cast<float>(row) * gapKept, 0}});
        }
    } else if (m > 0) {
        // Ring within ring from the middle out, and the outer one opened as wide as that needs.
        float reach = 0;
        for (int placed = 0; placed < m; reach += gapKept) {
            const int fit = reach == 0 ? 1 : std::max(1, static_cast<int>(kFullTurn * reach / gapKept)), here = std::min(fit, m - placed);
            for (int k = 0; k < here; ++k) {
                const V3 out = bearing(kFullTurn * static_cast<float>(k) / static_cast<float>(here));
                inside.push_back({out * reach, reach == 0 ? V3{0, 1, 0} : out});
            }
            placed += here;
        }
        float least = 1e9f;
        for (const FormationSlot& s : ring) least = std::min(least, s.pos.length());
        const float wide = (reach - gapKept + gapEdge) / least;
        if (wide > 1)
            for (FormationSlot& s : ring) s.pos = s.pos * wide;
    }
    // The least walking in all, so nobody crosses another.
    const V3 right{facing.y, -facing.x, 0};
    const V3 from = centreOf(units);
    std::vector<MarchOrder> plan;
    const auto fill = [&](const std::vector<sim::EntityId>& men, const std::vector<FormationSlot>& slots) {
        const int count = static_cast<int>(men.size());
        std::vector<float> cost(static_cast<size_t>(count) * static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            const V3 at = flat(toV3(world_->units()[men[static_cast<size_t>(i)] - 1].pos)) - flat(from);
            for (int j = 0; j < count; ++j) {
                const V3& p = slots[static_cast<size_t>(j)].pos;
                const V3 d = right * p.x + facing * p.y - at;
                cost[static_cast<size_t>(i * count + j)] = d.dot(d);
            }
        }
        const std::vector<int> place = leastCostMatching(cost, count);
        for (int i = 0; i < count; ++i) {
            const FormationSlot& s = slots[static_cast<size_t>(place[static_cast<size_t>(i)])];
            plan.push_back({men[static_cast<size_t>(i)], to + right * s.pos.x + facing * s.pos.y, right * s.face.x + facing * s.face.y});
        }
    };
    fill(edge, ring);
    if (m > 0) fill(kept, inside);
    std::sort(plan.begin(), plan.end(), [](const MarchOrder& a, const MarchOrder& b) { return a.id < b.id; });
    return plan;
}

std::vector<Battle::MarchOrder> Battle::planFormation(const std::vector<sim::EntityId>& units, Formation formation, const V3& to,
                                                     const V3& facing, int front) const {
    if (blockFits(formation, static_cast<int>(units.size()))) return planBlock(units, to, facing, front);
    if (formation == Formation::Crescent || formation == Formation::Circle || formation == Formation::Box) return planBow(units, formation, to, facing);
    std::vector<sim::EntityId> alive = units;
    const V3 from = centreOf(alive);
    const V3 right{facing.y, -facing.x, 0};
    std::vector<FormationSlot> slots = placeFormation(alive, formation, to, facing);
    // Who goes where: the soldiers nearest the front take the front ranks, and
    // within a rank keep their left-to-right order, so nobody crosses another.
    const auto pos = [&](sim::EntityId id) { return toV3(world_->units()[id - 1].pos); };
    const auto ahead = [&](const V3& p) { return (p - to).dot(facing); };
    const auto across = [&](const V3& p) { return (p - to).dot(right); };
    std::vector<size_t> order(slots.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const float ya = ahead(slots[a].pos), yb = ahead(slots[b].pos);
        return std::abs(ya - yb) > 0.01f ? ya > yb : across(slots[a].pos) < across(slots[b].pos);
    });
    std::stable_sort(alive.begin(), alive.end(), [&](sim::EntityId a, sim::EntityId b) {
        return (pos(a) - from).dot(facing) > (pos(b) - from).dot(facing);
    });
    std::vector<MarchOrder> plan;
    for (size_t start = 0; start < order.size();) {
        size_t end = start;
        while (end < order.size() && std::abs(ahead(slots[order[end]].pos) - ahead(slots[order[start]].pos)) <= 0.01f) ++end;
        std::vector<sim::EntityId> rank(alive.begin() + static_cast<long>(start), alive.begin() + static_cast<long>(end));
        std::stable_sort(rank.begin(), rank.end(), [&](sim::EntityId a, sim::EntityId b) {
            return (pos(a) - from).dot(right) < (pos(b) - from).dot(right);
        });
        for (size_t k = start; k < end; ++k) plan.push_back({rank[k - start], slots[order[k]].pos, slots[order[k]].face});
        start = end;
    }
    return plan;
}

Battle::Shape Battle::shapeOf(const std::vector<sim::EntityId>& units) const {
    const auto pos = [&](sim::EntityId id) { return flat(toV3(world_->units()[id - 1].pos)); };
    const auto sent = [&](sim::EntityId id) -> const Slot* {
        return id - 1 < slots_.size() && slots_[id - 1].order != 0 ? &slots_[id - 1] : nullptr;
    };
    // Each order's men: the middle of where they were sent, and of where they stand.
    struct Middles {
        V3 sent, stand;
        int n = 0;
    };
    std::map<uint32_t, Middles> orders;
    for (sim::EntityId id : units)
        if (const Slot* m = sent(id)) {
            Middles& o = orders[m->order];
            o.sent += flat(m->pos);
            o.stand += pos(id);
            ++o.n;
        }
    // Each one's front: his order's, else his squad's (the way it last marched,
    // or was set out facing), not the way he happens to look; the whole one's
    // is theirs together.
    const auto frontOf = [&](sim::EntityId id) {
        if (const Slot* m = sent(id)) return flat(m->front).normalized();
        const int squad = squadOfUnit_[id - 1];
        return squad >= 0 ? flat(squads_[static_cast<size_t>(squad)].facing).normalized()
                          : flat(toV3(world_->units()[id - 1].facing)).normalized();
    };
    Shape s;
    V3 middle, front;
    for (sim::EntityId id : units) front += frontOf(id);
    s.front = flat(front).normalized();
    if (s.front.length() == 0) s.front = {1, 0, 0};
    for (sim::EntityId id : units) {
        V3 place = pos(id);
        // He faces the whole one's front, turned as his own order turned him from his
        // (outward, in an encirclement); with no order of his, straight to it.
        V3 face = s.front;
        if (const Slot* m = sent(id)) {
            // Where he was sent beside the others of his order, they standing where they are.
            const Middles& o = orders[m->order];
            place = flat(m->pos) + (o.stand - o.sent) * (1.0f / static_cast<float>(o.n));
            const V3 a = frontOf(id), f = flat(m->face).normalized();
            const float c = a.dot(f), sn = a.x * f.y - a.y * f.x;
            face = V3{s.front.x * c - s.front.y * sn, s.front.x * sn + s.front.y * c, 0};
        }
        s.ids.push_back(id);
        s.offset.push_back(place);
        s.face.push_back(face);
        middle += place;
    }
    if (!s.ids.empty()) middle = middle * (1.0f / static_cast<float>(s.ids.size()));
    for (V3& o : s.offset) o = o - middle;
    return s;
}

Battle::Shape Battle::selectionShape() const {
    const std::vector<sim::EntityId> alive = selectedAlive();
    if (selShape_.ids.empty()) return shapeOf(alive);
    // The saved one, of those still standing (closed on its middle again); any
    // soldier it does not know, and it is theirs as they stand.
    Shape s;
    s.front = selShape_.front;
    V3 middle;
    for (sim::EntityId id : alive) {
        const auto it = std::find(selShape_.ids.begin(), selShape_.ids.end(), id);
        if (it == selShape_.ids.end()) return shapeOf(alive);
        const size_t k = static_cast<size_t>(it - selShape_.ids.begin());
        s.ids.push_back(id);
        s.offset.push_back(selShape_.offset[k]);
        s.face.push_back(selShape_.face[k]);
        middle += selShape_.offset[k];
    }
    if (!s.ids.empty()) middle = middle * (1.0f / static_cast<float>(s.ids.size()));
    for (V3& o : s.offset) o = o - middle;
    return s;
}

std::vector<Battle::MarchOrder> Battle::planShape(const Shape& shape, const std::vector<sim::EntityId>& units, const V3& to,
                                                  const V3& facing) const {
    // The arrangement turned from the way it faced to the new front.
    const V3 b = flat(facing).normalized();
    const float c = shape.front.dot(b), s = shape.front.x * b.y - shape.front.y * b.x;
    const auto turn = [&](const V3& v) { return V3{v.x * c - v.y * s, v.x * s + v.y * c, 0}; };
    // Its places, by squad (the soldiers of none, by kind): no squad takes another's.
    std::map<int, std::vector<size_t>> bySquad;
    for (size_t k = 0; k < shape.ids.size(); ++k) {
        const sim::EntityId id = shape.ids[k];
        if (std::find(units.begin(), units.end(), id) == units.end()) continue;
        const int squad = squadOfUnit_[id - 1];
        bySquad[squad >= 0 ? squad : -1 - static_cast<int>(world_->units()[id - 1].stats.type)].push_back(k);
    }
    std::vector<MarchOrder> plan;
    for (const auto& [squad, members] : bySquad) {
        // Within it, the least walking in all: no one crosses another.
        const int n = static_cast<int>(members.size());
        std::vector<float> cost(static_cast<size_t>(n) * static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const V3 at = flat(toV3(world_->units()[shape.ids[members[static_cast<size_t>(i)]] - 1].pos));
            for (int j = 0; j < n; ++j)
                cost[static_cast<size_t>(i * n + j)] = (to + turn(shape.offset[members[static_cast<size_t>(j)]]) - at).length();
        }
        const std::vector<int> place = leastCostMatching(cost, n);
        for (int i = 0; i < n; ++i) {
            const size_t k = members[static_cast<size_t>(place[static_cast<size_t>(i)])];
            plan.push_back({shape.ids[members[static_cast<size_t>(i)]], to + turn(shape.offset[k]), turn(shape.face[k]).normalized()});
        }
    }
    std::sort(plan.begin(), plan.end(), [](const MarchOrder& a, const MarchOrder& b) { return a.id < b.id; });
    return plan;
}

std::vector<Battle::MarchOrder> Battle::planSelection(const std::vector<sim::EntityId>& units, const V3& to, const V3& facing, int front) const {
    // As they stand, unless that is a rank much wider than the block a Myth army takes: then it is the block.
    // A width dragged out is a width asked for: the block of that frontage, whatever the army stands as.
    const bool block = selKeep_ && (standsTooWide(units) || (front > 0 && blockFits(Formation::Line, static_cast<int>(units.size()))));
    std::vector<MarchOrder> plan = selKeep_ && !block ? planShape(selectionShape(), units, to, facing)
                                                      : planFormation(units, block ? Formation::Line : selFormation_, to, facing, front);
    ownGround(plan, facing, local_);
    keepClear(plan);
    return plan;
}

void Battle::ownGround(std::vector<MarchOrder>& plan, const V3& facing, sim::PlayerId owner) const {
    // Sent where others of ours stand (or are bound), they take the ground beside them: two squads told to hold one hill hold
    // it side by side, not in one heap. A few men in the way are only stepped round; the click itself is kept to then.
    constexpr float kRoom = 1.2f, kStep = 2.0f, kFarthest = 40.0f;
    std::vector<V3> taken;
    const auto& units = world_->units();
    if (plan.empty()) return;
    // (An order given this moment and not yet carried out counts: two squads sent together do not take one place.)
    std::vector<const sim::Command*> bound(units.size(), nullptr);
    for (const sim::Command& c : pending_)
        if (c.type == sim::Command::Type::Move && c.unit != sim::kNoEntity && c.unit <= units.size()) bound[c.unit - 1] = &c;
    V3 mid;
    for (const MarchOrder& o : plan) mid += flat(o.target) * (1.0f / static_cast<float>(std::max<size_t>(1, plan.size())));
    float span = 0;
    for (const MarchOrder& o : plan) span = std::max(span, flat(o.target - mid).length());
    for (const sim::Unit& u : units) {
        if (u.owner != owner || !u.present() || !u.alive() || u.routed || u.inAir()) continue;
        const V3 at = flat(toV3(bound[u.id - 1] != nullptr ? bound[u.id - 1]->target : u.hasMoveTarget ? u.moveTarget : u.pos));
        if ((at - mid).length() > span + kFarthest + kRoom) continue;
        if (std::none_of(plan.begin(), plan.end(), [&](const MarchOrder& o) { return o.id == u.id; })) taken.push_back(at);
    }
    if (taken.empty()) return;
    const V3 right{facing.y, -facing.x, 0};
    const auto crowded = [&](const V3& off) {
        size_t n = 0;
        for (const MarchOrder& o : plan)
            n += std::any_of(taken.begin(), taken.end(), [&](const V3& t) { const V3 d = flat(o.target) + off - t; return d.dot(d) < kRoom * kRoom; });
        return n;
    };
    const size_t here = crowded({});
    if (here * 4 < plan.size() || here < 2) return;
    // The nearest ground to either side with room for them all, toward the side they come from first.
    const float first = (centreOf([&] {
                             std::vector<sim::EntityId> ids;
                             for (const MarchOrder& o : plan) ids.push_back(o.id);
                             return ids;
                         }()) - mid).dot(right) < 0 ? -1.0f : 1.0f;
    for (float d = kStep; d <= kFarthest; d += kStep)
        for (const float s : {first, -first}) {
            const V3 off = right * (d * s);
            if (crowded(off) != 0) continue;
            const V3 there = mid + off;
            if (region_ && worldRegion().groundAt(toSim(there).x, toSim(there).y) == sim::Ground::DeepWater) continue;
            for (MarchOrder& o : plan) o.target = o.target + off;
            return;
        }
}

void Battle::keepClear(std::vector<MarchOrder>& plan) const {
    if (!region_ || plan.empty()) return;
    constexpr float kSpare = 0.3f;
    // The obstacles about the places, once.
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (const MarchOrder& o : plan) {
        x0 = std::min(x0, o.target.x), x1 = std::max(x1, o.target.x);
        y0 = std::min(y0, o.target.y), y1 = std::max(y1, o.target.y);
    }
    constexpr float kReach = 10.0f;  // more than any obstacle and man together
    std::vector<const sim::Obstacle*> near;
    for (const sim::Obstacle& o : worldRegion().obstacles()) {
        const V3 p = toV3(o.pos);
        if (p.x > x0 - kReach && p.x < x1 + kReach && p.y > y0 - kReach && p.y < y1 + kReach) near.push_back(&o);
    }
    if (near.empty()) return;
    for (MarchOrder& m : plan) {
        const float r = static_cast<float>(world_->units()[m.id - 1].stats.radius.toDouble()) + kSpare;
        const V3 place = m.target;
        // Out of each in turn, twice over for those that touch.
        for (int pass = 0; pass < 2; ++pass)
            for (const sim::Obstacle* o : near) {
                const V3 c = toV3(o->pos);
                if (o->kind == sim::Obstacle::Kind::House) {
                    const float hx = static_cast<float>(o->halfX.toDouble()), hy = static_cast<float>(o->halfY.toDouble());
                    const float dx = m.target.x - c.x, dy = m.target.y - c.y;
                    if (std::abs(dx) >= hx + r || std::abs(dy) >= hy + r) continue;
                    // Out by the nearer side.
                    if (hx + r - std::abs(dx) < hy + r - std::abs(dy)) m.target.x = c.x + (dx < 0 ? -(hx + r) : hx + r);
                    else m.target.y = c.y + (dy < 0 ? -(hy + r) : hy + r);
                    continue;
                }
                const float reach = r + static_cast<float>(o->radius.toDouble());
                V3 d = flat(m.target - c);
                const float len = d.length();
                if (len >= reach) continue;
                d = len > 0.01f ? d * (1.0f / len) : V3{1, 0, 0};
                m.target = c + d * reach;
            }
        if (m.target.x != place.x || m.target.y != place.y) m.place = place, m.stoodOff = true;
    }
}

void Battle::marchSelection(const std::vector<sim::EntityId>& units, const V3& to, const V3* facing, bool force, int abreast) {
    if (units.empty()) return;
    markOrdered(units);
    // Facing as they do now, unless given a way to face.
    const V3 front = facing ? flat(*facing).normalized() : selKeep_ ? selectionShape().front : selectionFacing();
    // In a formation, its pace; as they stand, the slowest of their squads' (see formationPace).
    float pace = formationPace(selFormation_);
    if (selKeep_) {
        pace = 1.0f;
        for (sim::EntityId id : units) {
            const int squad = squadOfUnit_[id - 1];
            pace = std::min(pace, squad >= 0 ? formationPace(squads_[static_cast<size_t>(squad)].formation) : 0.9f);
        }
    }
    const std::vector<MarchOrder> plan = planSelection(units, to, front, abreast);
    // (Given the ground beside the spot, the way is to there: ownGround.)
    V3 goal = to, middle;
    for (const MarchOrder& o : plan) middle += o.target * (1.0f / static_cast<float>(plan.size()));
    if (flat(middle - to).length() > 6.0f) goal = middle;
    sendMarch(local_, plan, centreOf(units), goal, front, pace, force);
}

void Battle::sendMarch(sim::PlayerId owner, const std::vector<MarchOrder>& plan, const V3& from, const V3& to, const V3& front,
                       float pace, bool force) {
    if (plan.empty()) return;
    const auto pos = [&](sim::EntityId id) { return toV3(world_->units()[id - 1].pos); };
    // Everyone arrives together at the slowest member's pace (slower in the
    // tight formations): the farthest walks at that pace, the others slower
    // in proportion.
    // The engines are no one's pace: a catapult crew walks at 0.8 m/s, and an army held to
    // that takes minutes to cross a field. They follow at their own pace (Post::Siege).
    float slowest = 1e9f, slowestEngine = 1e9f, farthest = 0;
    for (const MarchOrder& o : plan) {
        const float speed = static_cast<float>(world_->units()[o.id - 1].stats.moveSpeed.toDouble());
        if (postOf(static_cast<UnitType>(world_->units()[o.id - 1].stats.type)) == Post::Siege) slowestEngine = std::min(slowestEngine, speed);
        else slowest = std::min(slowest, speed);
        farthest = std::max(farthest, (o.target - pos(o.id)).length());
    }
    if (slowest > 1e8f) slowest = slowestEngine;  // engines alone
    if (slots_.size() < world_->units().size()) slots_.resize(world_->units().size());
    const uint32_t order = ++marches_;
    for (const MarchOrder& o : plan) {
        const float share = farthest > 0 ? std::clamp((o.target - pos(o.id)).length() / farthest, 0.35f, 1.0f) : 1.0f;
        sim::Command c{owner, o.id, sim::Command::Type::Move, toSim(o.target)};
        // All take the group's one route (a column on the road), each keeping his file.
        c.march = true;
        c.marchFrom = toSim(from);
        c.marchTo = toSim(to);
        c.marchMen = static_cast<int32_t>(plan.size());
        c.speed = sim::Fixed::fromRatio(static_cast<int64_t>(slowest * share * pace * 1000.0f), 1000);
        // And turn to the front when there (outward, in an encirclement).
        c.face = toSim(o.face);
        c.force = force;
        c.band = order;
        pending_.push_back(c);
        slots_[o.id - 1] = {o.stoodOff ? o.place : o.target, o.face, front, order};
    }
    // Squads that marched whole remember the way they face.
    for (Squad& s : squads_) {
        if (s.owner != owner) continue;
        int in = 0, living = 0;
        for (sim::EntityId id : s.members) {
            if (!world_->units()[id - 1].alive()) continue;
            ++living;
            in += std::any_of(plan.begin(), plan.end(), [&](const MarchOrder& o) { return o.id == id; });
        }
        if (living > 0 && in == living) s.facing = front;
    }
}

void Battle::attackGate(const Squad& squad, int gate) {
    std::vector<sim::EntityId> alive;
    for (sim::EntityId id : squad.members)
        if (world_->units()[id - 1].alive()) alive.push_back(id);
    attackGateWith(squad.owner, alive, squad.formation, gate);
}

void Battle::attackGateWith(sim::PlayerId owner, const std::vector<sim::EntityId>& units, Formation formation, int gate) {
    const sim::Gate& g = worldRegion().gates()[static_cast<size_t>(gate)];
    const V3 centre = toV3(g.a + g.b) * 0.5f;
    // Engines and bombers shoot at it; the rest go through it, to the far
    // side: they hack at it until it gives.
    // (A gate already down is a breach: the engines have no work there, and everyone else goes through.)
    const bool down = world_->gates()[static_cast<size_t>(gate)].broken();
    std::vector<sim::EntityId> through;
    for (sim::EntityId id : units) {
        const Role role = roleOf(static_cast<UnitType>(world_->units()[id - 1].stats.type));
        if (role == Role::Siege || (role == Role::Bomber && !down)) {
            if (!down) issue(owner, id, sim::Command::Type::AttackGate, centre);
        } else {
            through.push_back(id);
        }
    }
    stormGate(owner, through, formation, gate);
}

bool Battle::groundBehind(int gate, V3& at) const {
    const sim::Region& rg = worldRegion();
    const sim::Gate& g = rg.gates()[static_cast<size_t>(gate)];
    const sim::Rampart& ring = rg.ramparts()[static_cast<size_t>(g.ring)];
    const auto within = [&](const sim::Rampart& outer) {
        return &outer != &ring && !ring.corners.empty() &&
               std::all_of(ring.corners.begin(), ring.corners.end(), [&](const sim::Vec3& c) { return sim::Gate::inside(outer, c); });
    };
    if (std::any_of(rg.ramparts().begin(), rg.ramparts().end(), within)) {
        // An inner bailey: the first open ground behind its doors, before the keep.
        const sim::Vec3 mid = (g.a + g.b) * sim::Fixed::fromRatio(1, 2);
        for (int back = 6; back <= 16; back += 2) {
            const sim::Vec3 p = mid - g.out * sim::Fixed::fromInt(back);
            if (!world_->standable(p) || !sim::Gate::inside(ring, p)) continue;
            at = toV3(p);
            return true;
        }
        return false;
    }
    // A town's own walls: its courtyard.
    for (const sim::Continent::City& city : continent_->cities()) {
        if (!city.walled) continue;
        const sim::Vec3 yard = city.castle.courtyard - rg.origin();
        if (abs(yard.x - ring.centre.x) > sim::Fixed::fromInt(400) || abs(yard.y - ring.centre.y) > sim::Fixed::fromInt(400) || !sim::Gate::inside(ring, yard)) continue;
        at = toV3(yard);
        return true;
    }
    return false;
}

void Battle::stormGate(sim::PlayerId owner, const std::vector<sim::EntityId>& through, Formation formation, int gate) {
    if (through.empty()) return;
    const sim::Gate& g = worldRegion().gates()[static_cast<size_t>(gate)];
    const V3 centre = toV3(g.a + g.b) * 0.5f, out = toV3(g.out);
    const float side = (centreOf(through) - centre).dot(out) >= 0 ? -1.0f : 1.0f;
    moveGroup(owner, through, formation, centre + out * (10.0f * side), nullptr, out * side);
    // Into a foe's town: the order carries on to the ground the doors guard (its courtyard; a bailey's, the ground before the
    // keep), and they hold it until told otherwise (Command::occupy). One rule for a skirmish's siege and a Conquest's town.
    V3 ground;
    if (side > 0 || world_->gates()[static_cast<size_t>(gate)].holder == owner || !groundBehind(gate, ground)) return;
    const size_t first = pending_.size();
    moveGroup(owner, through, formation, ground, nullptr, out * side);
    for (size_t i = first; i < pending_.size(); ++i) pending_[i].queue = pending_[i].occupy = true;
}

void Battle::orderAtGate(int gate) {
    if (gate < 0 || gate >= static_cast<int>(worldRegion().gates().size())) return;
    const sim::Gate& g = worldRegion().gates()[static_cast<size_t>(gate)];
    if (marchOrder(toV3(g.a + g.b) * 0.5f)) return answer(Situation::Attack, selection_);
    attackGateWith(local_, selectedAlive(), selFormation_, gate);
    answer(Situation::Attack, selection_);
}

bool Battle::gateIsOurs(int gate) const {
    return gate >= 0 && gate < static_cast<int>(world_->gates().size()) && world_->gates()[static_cast<size_t>(gate)].holder == local_ && !world_->gates()[static_cast<size_t>(gate)].broken();
}

void Battle::pinGate(int gate, sim::Command::GatePin pin) {
    if (!gateIsOurs(gate)) return;
    sim::Command c{local_, sim::kNoEntity, sim::Command::Type::SetGate, {}};
    c.object = sim::Command::Object::Gate;
    c.objectIndex = gate;
    c.gatePin = pin;
    pending_.push_back(c);
    sfx_.ui(Sound::Toggle);
    say(pin == sim::Command::GatePin::Open ? "The gate is held open" : pin == sim::Command::GatePin::Shut ? "The gate is held shut" : "The gate opens to your men, and shuts behind them");
}

void Battle::swingGate(int gate) {
    if (!gateIsOurs(gate)) return;
    const sim::GateState::Mode mode = world_->gates()[static_cast<size_t>(gate)].mode;
    const bool standsOpen = mode == sim::GateState::Mode::Open || mode == sim::GateState::Mode::Opening;
    pinGate(gate, standsOpen ? sim::Command::GatePin::Shut : sim::Command::GatePin::Open);
}

void Battle::swingGateByKey(bool release) {
    int gate = inspected_.kind == Inspected::Kind::Gate ? static_cast<int>(inspected_.id) : -1;
    if (!gateIsOurs(gate)) {
        // The gate of ours nearest the selection, or if none is selected, nearest the middle of our men.
        std::vector<sim::EntityId> from = selectedAlive();
        if (from.empty())
            for (const sim::Unit& u : world_->units())
                if (u.alive() && u.owner == local_) from.push_back(u.id);
        if (from.empty()) return;
        const V3 at = centreOf(from);
        float best = 1e30f;
        gate = -1;
        for (size_t i = 0; i < world_->gates().size(); ++i) {
            const sim::Gate& g = worldRegion().gates()[i];
            const float d = (toV3(g.a + g.b) * 0.5f - at).length();
            if (gateIsOurs(static_cast<int>(i)) && d < best) best = d, gate = static_cast<int>(i);
        }
    }
    if (gate < 0) return refuse("No gate of yours to swing");
    inspect({Inspected::Kind::Gate, static_cast<uint32_t>(gate)});
    if (release) pinGate(gate, sim::Command::GatePin::Auto);
    else swingGate(gate);
}

void Battle::orderMove(const V3& to) {
    if (marchOrder(to)) return answer(Situation::Move, selection_);
    marchSelection(selectedAlive(), to, nullptr, false);
    answer(Situation::Move, selection_);
}

void Battle::orderMoveFacing(const V3& to, const V3& facing, float frontMetres) {
    if (marchOrder(to)) return answer(Situation::Move, selection_);
    marchSelection(selectedAlive(), to, &facing, false, dragFrontage(frontMetres));
    answer(Situation::Move, selection_);
}

void Battle::stopSelected() {
    // Halt is never held: it halts at once, and with it goes whatever was held for those men.
    for (sim::EntityId id : selectedAlive()) {
        issue(local_, id, sim::Command::Type::Stop, {});
        std::erase_if(plan_, [&](const Planned& p) { return !p.far && p.cmd.unit == id; });
    }
    answer(Situation::Move, selection_);
}

void Battle::scatter() {
    OrderScope scope(*this, false);
    const std::vector<sim::EntityId> alive = selectedAlive();
    const V3 centre = centreOf(alive);
    const V3 front = selectionShape().front;
    const uint32_t order = ++marches_;
    for (sim::EntityId id : alive) {
        const V3 p = toV3(world_->units()[id - 1].pos);
        V3 away = flat(p - centre);
        const uint32_t h = hash32(id);
        // The man at the very centre picks a way of his own.
        if (away.length() < 0.5f) {
            const float a = static_cast<float>(h % 6283) / 1000.0f;
            away = {std::cos(a), std::sin(a), 0};
        }
        away = away.normalized();
        // Flat out, each on his own (no route, no formation, no pace).
        const float run = kScatterMetres + static_cast<float>((h >> 16) % 300) / 100.0f;
        issue(local_, id, sim::Command::Type::Move, p + away * run);
        // Scattered, as they will stand: so they march on (keepShape).
        if (slots_.size() < world_->units().size()) slots_.resize(world_->units().size());
        slots_[id - 1] = {p + away * run, away, front, order};
    }
    markOrdered(alive);
    answer(Situation::Move, alive);
}

void Battle::setFormation(Formation f) {
    const std::vector<sim::EntityId> alive = selectedAlive();
    if (alive.empty()) return;
    OrderScope scope(*this, false);
    const V3 facing = selKeep_ ? selectionShape().front : selectionFacing();
    selFormation_ = f;
    selKeep_ = false;
    selShape_ = {};
    for (Squad& s : squads_)
        if (s.owner == local_ && squadSelection(s) == 2) s.formation = f;
    for (int k = 0; k < kGroupSlots; ++k)
        if (groupSelection(k) == 2) groups_[static_cast<size_t>(k)].formation = f;
    // Re-form where they stand, keeping their front.
    moveGroup(local_, alive, f, centreOf(alive), &facing, facing);
}

void Battle::keepShape() {
    selKeep_ = true;
}

void Battle::cycleFormation() {
    // (Through the picker's; from a formation that is not among them, to the first.)
    int k = 0;
    while (k < kPickerCount && kPickerOrder[k] != selFormation_) ++k;
    setFormation(kPickerOrder[(k + 1) % kPickerCount]);
}

// --- Taps and presses -------------------------------------------------------

void Battle::tap(const Camera& camera, float x, float y, float pixelScale, bool additive) {
    OrderScope scope(*this, false);  // (the orders a tap gives are held while planning)
    const Pick pick = pickAt(camera, x, y, pixelScale);
    const auto& units = world_->units();
    const std::vector<sim::EntityId> mine = selectedAlive();
    const bool selecting = selectionSize() > 0;
    using K = Pick::Kind;
    // What is tapped and is not ours is looked at (view-only), when nothing of ours is selected to be ordered at it: a
    // gate (its health over it, ringed) always; a man, his card.
    if (pick.kind == K::Gate) {
        inspect({Inspected::Kind::Gate, static_cast<uint32_t>(pick.index)});
        const sim::GateState& g = world_->gates()[static_cast<size_t>(pick.index)];
        const int maxHp = worldRegion().gates()[static_cast<size_t>(pick.index)].maxHp;
        say(g.broken() ? std::string("The gate is broken") : "The gate: " + std::to_string(g.hp) + " of " + std::to_string(maxHp));
    } else if (pick.kind == K::Enemy && !selecting) {
        if (pick.index >= 0 && conquest_) inspect({Inspected::Kind::Man, manOfUnit_[static_cast<size_t>(pick.index)]});
        else if (pick.index >= 0) inspect({Inspected::Kind::Unit, units[static_cast<size_t>(pick.index)].id});
        else inspect({});
    } else {
        inspect({});
    }
    // Attack and force-march modes (the phone's button, A or M) last one
    // order; Ctrl and Alt held on the desktop do the same for one click.
    const OrderMode mode = forceKey_ ? OrderMode::Attack : marchKey_ ? OrderMode::ForceMarch : orderMode_;
    // One of our own gates: a tap opens it or shuts it (and holds it so), with men selected or not.
    if (pick.kind == K::Gate && gateIsOurs(pick.index) && mode == OrderMode::Normal) {
        swingGate(pick.index);
        return;
    }
    // A banner of ours half raised: the selected go to it and lend a hand.
    if (selecting && conquest_ && pick.kind == K::Ground && mode == OrderMode::Normal)
        for (const auto& b : conquest_->landBanners())
            if (b.owner == local_ && !b.flying() && flat(V3{static_cast<float>(b.x) / 1000, static_cast<float>(b.y) / 1000, 0} - origin() - pick.at).length() < 2.5f && orderBanner(pick.at)) return;
    // The well of a frozen town of ours, with a priest or a hero selected: he goes to it and blesses the town.
    if (selecting && conquest_ && pick.kind == K::Ground && mode == OrderMode::Normal && selectionBlesses())
        for (size_t i = 0; i < conquest_->cities().size(); ++i) {
            sim::Vec3 well;
            if (conquest_->cities()[i].frozen && conquest_->cities()[i].owner == local_ && conquest_->continent().wellOf(i, well) &&
                flat(toV3(well) - origin() - pick.at).length() < 3.0f && orderBless(i)) return;
        }
    // A set piece standing ready, or a powder keg: a man goes to work it.
    if (selecting && (pick.kind == K::Piece || pick.kind == K::Keg) && (mode == OrderMode::Normal || mode == OrderMode::Attack)) {
        orderMode_ = OrderMode::Normal;
        orderSpring(pick);
        return;
    }
    if (selecting && mode != OrderMode::Normal && pick.kind != K::None) {
        // (A lay with Shift held is queued behind the last, and the mode stays for the next of the line.)
        if (!((mode == OrderMode::LaySatchel || mode == OrderMode::FireArrows) && additive)) orderMode_ = OrderMode::Normal;
        if (mode == OrderMode::ForceMarch) {
            V3 ground;
            if (camera.pickGround(x, y, ground)) orderForceMarch(ground);
            return;
        }
        if (mode == OrderMode::Guard) {
            if (pick.kind == K::Own && pick.index >= 0) orderGuard(units[static_cast<size_t>(pick.index)].id);
            else if (pick.kind == K::Own && pick.squad >= 0) orderGuard(nearestOf(squads_[static_cast<size_t>(pick.squad)].members, centreOf(mine)));
            else say("Click a squad of yours");
            return;
        }
        if (mode == OrderMode::LightRun) {
            V3 ground;
            if (!camera.pickGround(x, y, ground)) return;
            const sim::EntityId man = (pick.kind == K::Own || pick.kind == K::Enemy) && pick.index >= 0 ? units[static_cast<size_t>(pick.index)].id
                                      : (pick.kind == K::Own || pick.kind == K::Enemy) && pick.squad >= 0 ? nearestOf(squads_[static_cast<size_t>(pick.squad)].members, ground)
                                                                                                           : sim::kNoEntity;
            orderLightRun(man != sim::kNoEntity ? toV3(world_->units()[man - 1].pos) : ground, man);
            return;
        }
        if (mode == OrderMode::TakeSatchel) {
            V3 ground;
            if (camera.pickGround(x, y, ground)) orderTakeSatchel(ground);
            return;
        }
        if (mode == OrderMode::RaiseBanner) {
            V3 ground;
            if (camera.pickGround(x, y, ground)) orderBanner(ground);
            return;
        }
        if (mode == OrderMode::FireArrows) {
            // Timber under the pointer is set alight as ever; anything else is ground to burn.
            V3 ground;
            if (pick.kind == K::Work && workIsFoes(pick.index)) orderAttackObject(pick);
            else if (camera.pickGround(x, y, ground)) orderFireArrows(ground, additive);
            return;
        }
        if (mode == OrderMode::LaySatchel || mode == OrderMode::Detonate) {
            V3 ground;
            if (!camera.pickGround(x, y, ground)) return;
            if (mode == OrderMode::LaySatchel) orderLaySatchels(ground, additive);
            else orderDetonate(ground, additive);
            return;
        }
        switch (pick.kind) {
            case K::Own:
            case K::Enemy:
                // Whoever was tapped, of either side: a force attack on a friend.
                if (pick.index >= 0) orderAttackUnit(units[static_cast<size_t>(pick.index)].id);
                else orderAttackUnit(nearestOf(squads_[static_cast<size_t>(pick.squad)].members, centreOf(mine)));
                return;
            case K::Gate:
            case K::Wall:
            case K::Work:
            case K::Obstacle: orderAttackObject(pick); return;
            case K::Piece:
            case K::Keg:
            case K::Ground: orderAttackGround(pick.at, !forceKey_); return;  // (Ctrl: arrows and stones alone)
            case K::None: return;
        }
    }

    // One of ours: him alone; him again, everyone of his kind in view.
    if (pick.kind == K::Own && pick.index >= 0) {
        const sim::EntityId id = units[static_cast<size_t>(pick.index)].id;
        const UnitType type = static_cast<UnitType>(units[static_cast<size_t>(pick.index)].stats.type);
        const bool chosen = isSelected(id);
        if (additive) {
            std::vector<sim::EntityId> next = selection_;
            if (chosen) std::erase(next, id);
            else next.push_back(id);
            const Formation keep = selFormation_;
            const bool had = selecting, asTheyStand = selKeep_;
            select(std::move(next));
            if (had) {
                selFormation_ = keep;
                selKeep_ = asTheyStand;
            }
            return;
        }
        if (selectionSize() == 1 && chosen) selectVisibleOfType(camera, type);
        else select({id});
        return;
    }
    if (pick.kind == K::Own) {
        selectSquad(pick.squad);
        return;
    }
    if (!selecting) return;
    switch (pick.kind) {
        case K::Enemy:
            // Tapped an enemy: everyone selected engages his squad (missile troops
            // shoot it); zoomed far out, the same.
            if (pick.index >= 0) {
                // Horse at a foe's engine: a sortie (they ride back once it burns).
                if (selectionRides() && isEngine(units[static_cast<size_t>(pick.index)].id)) orderSortie(units[static_cast<size_t>(pick.index)].id);
                else orderEngage(units[static_cast<size_t>(pick.index)].id);
            } else if (const sim::EntityId engine = selectionRides() ? engineNear(pick.at, 30.0f) : sim::kNoEntity;
                       engine != sim::kNoEntity && roleOf(squads_[static_cast<size_t>(pick.squad)].type) == Role::Siege) {
                // (The engines' squad picked by its middle, between the engines: the sortie all the same.)
                orderSortie(engine);
            } else {
                const std::vector<sim::EntityId>& foes = squads_[static_cast<size_t>(pick.squad)].members;
                if (const sim::EntityId foe = nearestOf(foes, centreOf(mine)); foe != sim::kNoEntity) orderEngage(foe);
                else orderAttackGround(pick.at);
            }
            return;
        case K::Gate:
            // A standing gate: engines and bombers shoot at it, the rest go to break it.
            orderAtGate(pick.index);
            return;
        case K::Work:
            // A foe's timber (or nobody's in the way): at it; one's own (a watchtower: bowmen climb it), a march there.
            // Its platform: up the ladder, whosever it is, while no foe stands on it.
            if (pick.deck && canClimbTo(pick.index)) orderClimb(pick.index);
            else if (workIsFoes(pick.index)) orderAttackObject(pick);
            else orderMove(toV3(world_->works()[static_cast<size_t>(pick.index)].def.a));
            return;
        case K::Piece:
        case K::Keg:
        case K::Wall:
        case K::Obstacle:
        case K::Ground:
            // Horse sent to the ground beside a foe's engine: a sortie at it.
            if (const sim::EntityId engine = selectionRides() ? engineNear(pick.at) : sim::kNoEntity; engine != sim::kNoEntity) orderSortie(engine);
            else orderMove(pick.at);
            return;
        case K::Own:
        case K::None: return;
    }
}

void Battle::selectTap(const Camera& camera, float x, float y, float pixelScale, bool additive) {
    const OrderMode mode = forceKey_ ? OrderMode::Attack : marchKey_ ? OrderMode::ForceMarch : orderMode_;
    const Pick pick = pickAt(camera, x, y, pixelScale);
    using K = Pick::Kind;
    if (mode != OrderMode::Normal || pick.kind == K::Own || pick.kind == K::Gate) {
        tap(camera, x, y, pixelScale, additive);
        return;
    }
    // Looked at, not ordered at: a man's card, nothing for the ground.
    if (pick.kind == K::Enemy && pick.index >= 0) {
        if (conquest_) inspect({Inspected::Kind::Man, manOfUnit_[static_cast<size_t>(pick.index)]});
        else inspect({Inspected::Kind::Unit, world_->units()[static_cast<size_t>(pick.index)].id});
    } else {
        inspect({});
    }
    if (!additive) clearSelection();
}

bool Battle::pressBegin(const Camera& camera, float x, float y, float pixelScale, bool box) {
    drag_ = {};
    drag_.pixelScale = pixelScale;
    drag_.x0 = drag_.x1 = x;
    drag_.y0 = drag_.y1 = y;
    // On one of the selected: they turn where they stand (the drag from their
    // middle). On another of ours, or with no one selected: a box.
    bool turnInPlace = false;
    if (!box) {
        const ManPick m = manPick(camera, x, y, pixelScale);
        const bool ours = m.kind == ManPick::Kind::Unit && world_->units()[m.index].owner == local_;
        turnInPlace = ours && isSelected(world_->units()[m.index].id);
        box = selectionSize() == 0 || (ours && !turnInPlace);
    }
    if (box) {
        drag_.mode = Drag::Mode::Box;
        return true;
    }
    if (turnInPlace) {
        drag_.anchor = centreOf(selectedAlive());
        drag_.anchor.z = heightAt(drag_.anchor.x, drag_.anchor.y);
    } else if (!pickFloor(camera, x, y, drag_.anchor)) {
        return false;
    }
    drag_.mode = Drag::Mode::Facing;
    // On something to attack, a press is that attack however slow the finger: no line is laid (a gate pressed for a third of a
    // second was marched to, and not battered).
    const Intent intent = turnInPlace ? Intent::None : intentAt(camera, x, y, pixelScale);
    drag_.target = intent == Intent::Attack || intent == Intent::AttackObject;
    drag_.tip = drag_.anchor;
    // Until dragged: there, facing as they do now.
    drag_.facing = selKeep_ ? selectionShape().front : selectionFacing();
    updateGhost();
    return true;
}

void Battle::updateGhost() {
    drag_.ghost.clear();
    for (const MarchOrder& o : planSelection(selectedAlive(), drag_.anchor, drag_.facing, drag_.aimed ? dragFrontage(flat(drag_.tip - drag_.anchor).length()) : 0))
        drag_.ghost.push_back({{o.target.x, o.target.y, heightAt(o.target.x, o.target.y)}, o.face});
}

void Battle::pressMove(const Camera& camera, float x, float y) {
    drag_.x1 = x;
    drag_.y1 = y;
    if (drag_.mode != Drag::Mode::Facing || drag_.target) return;
    V3 hit;
    if (!pickFloor(camera, x, y, hit)) return;
    drag_.tip = hit;
    const V3 d = flat(hit - drag_.anchor);
    if (d.length() < kAimMetres) return;
    // The way the line points: the whole arrangement turns to face it.
    drag_.aimed = true;
    drag_.facing = d.normalized();
    updateGhost();
}

void Battle::pressEnd(const Camera& camera, float x, float y, bool cancelled, bool additive) {
    const Drag d = drag_;
    drag_ = {};
    if (cancelled || d.mode == Drag::Mode::None) return;
    if (d.mode == Drag::Mode::Box) {
        // Too small a box to mean anything: a long tap.
        if (std::abs(x - d.x0) < kBoxSlopPx * d.pixelScale && std::abs(y - d.y0) < kBoxSlopPx * d.pixelScale) {
            if (mouseScheme_) selectTap(camera, d.x0, d.y0, d.pixelScale, additive);
            else tap(camera, d.x0, d.y0, d.pixelScale, additive);
        }
        else selectInRect(camera, d.x0, d.y0, x, y, additive);
        return;
    }
    if (d.target) return orderTap(camera, d.x0, d.y0, d.pixelScale, additive);
    const bool force = marchKey_ || orderMode_ == OrderMode::ForceMarch;
    orderMode_ = OrderMode::Normal;
    OrderScope scope(*this, additive);
    if (force) orderForceMarch(d.anchor, d.aimed ? &d.facing : nullptr);
    else if (d.aimed) orderMoveFacing(d.anchor, d.facing, flat(d.tip - d.anchor).length());
    else orderMove(d.anchor);
}

Battle::ManPick Battle::manAt(const Camera& camera, float x, float y, float tapPx) const {
    ManPick best;
    float bestD = tapPx;
    const auto consider = [&](const V3& at, ManPick::Kind kind, uint32_t id, size_t index) {
        float sx, sy;
        if (!camera.project({at.x, at.y, at.z + 1.0f}, sx, sy)) return;
        const float d = std::hypot(sx - x, sy - y);
        if (d < bestD) bestD = d, best = {kind, id, index};
    };
    const auto& units = world_->units();
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].alive() && sees(units[i].owner, unitPosition(i).x, unitPosition(i).y)) consider(unitPosition(i), ManPick::Kind::Unit, units[i].id, i);
    return best;
}

}  // namespace illyria::game
