// The set-piece harness of tools/orders_diag.cpp and the tactics lab built on it (tools/tactics_lab.cpp; docs/BALANCE.md,
// "The tactics lab"): small battles on open ground through the sim's own World, no graphics.
//
// A lab scenario is two sides. Each side is squads: a type, a count, a formation, where it stands and what it is ordered to
// do, in the game's own terms (the formation shapes are the game's formationLayout, a march is planned and paced as
// Battle::planFormation and Battle::sendMarch do it, an attack is Battle::orderAttackUnit's). Scenarios are registered in
// groups from any lab_*.cpp beside the runner:
//
//     namespace {
//     const lab::Register kMine([](lab::Lab& l) {
//         lab::Group& g = l.group("hill-6", "High ground, 6 v 6", "what each scenario of the group asks");
//         lab::Scenario s;
//         s.name = "line up the slope";
//         s.a = lab::side("line", {lab::squad(UnitType::LightInfantry, 6, Formation::Line)});
//         s.b = lab::side("line", {lab::squad(UnitType::LightInfantry, 6, Formation::Line)});
//         s.field = [](uint64_t seed) { lab::Field f; f.config.terrain = ...; f.mirror = false; return f; };
//         g.add(s);
//     });
//     }
//
// The runner (illyria_tacticslab) fights every scenario over N seeds, both ways round, and writes one CSV row a fight.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/sim/units.h"
#include "illyria/sim/world.h"

namespace lab {

using namespace illyria::sim;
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

// ------------------------------------------------------------------------------------------------------ the scenarios

// What a squad is told, and when. The orders are the player's own:
//   Stand    nothing: men with no order go for a foe within their reach of sight and to a friend's help (the support stance)
//   Hold     the hold stance: they keep their places and strike only what comes to them
//   Attack   a click on a foe (Battle::orderAttackUnit): beyond 60 m a march in formation at his place and then after him;
//            nearer, every man after him at his own pace
//   Advance  a march in formation to a place (Battle::moveGroup), fighting whom they meet on the way; `force`: deaf to them
struct Step {
    enum class When : uint8_t { Start, Contact, Time };  // Contact: the first blow of the fight, by anyone
    enum class Do : uint8_t { Stand, Hold, Attack, Advance };
    When when = When::Start;
    double after = 0;    // seconds after `when`
    Do what = Do::Stand;
    int foe = -1;        // Attack: the foe's squad (its place in his side's list); -1: the nearest
    // Advance: where to, and the front there. In the side's own frame when `own` (x to its right along its line, y toward
    // the foe from its line); else from the middle of the foe's squad `foe` (the nearest when -1) in that squad's frame
    // (x to its right, y to its front): {0, -8} is eight metres behind it, {10, 0} off its right-hand end.
    bool own = true;
    double x = 0, y = 0;
    double turn = 0;     // the front there, degrees from the side's own forward (anticlockwise seen from above)
    bool force = false;
    bool keepFormation = true;  // (false with `form`: re-form as they go)
    Formation form = Formation::Line;
};

struct SquadSpec {
    UnitType type = UnitType::LightInfantry;
    int n = 6;
    Formation form = Formation::Line;
    double x = 0, y = 0;  // its middle in the side's frame: x to the right along the line, y forward of the line (back: negative)
    double turn = 0;      // its front, degrees from the side's forward
    std::vector<Step> steps;
};

struct SideSpec {
    std::string label;  // the CSV's side_a / side_b: what this side is doing, in a word or three
    std::vector<SquadSpec> squads;
};

// The ground and where on it the fight is set: the middle between the two lines and the way from A's line to B's.
struct Field {
    WorldConfig config;      // (the seed is set by the runner)
    double cx = 0, cy = 0;
    double ax = 1, ay = 0;   // unit length
    bool mirror = true;      // A takes each end in turn by the seed (open level ground); false: A always at the near end
};

struct Scenario {
    std::string name, note;
    // What the fight should show, for the report's tick or cross: "a>=65" / "b>=70" (that side's share of all fights, a draw
    // counted for neither), "even" (each side 43 to 57%), or nothing claimed.
    std::string expect;
    SideSpec a, b;
    double apart = 30;  // metres between the two sides' lines at the start
    int secs = 150;     // undecided by then: a draw
    std::function<Field(uint64_t seed)> field;  // none: flat open ground
};

struct Group {
    std::string name, title, note;
    bool matrix = false;  // side_a against side_b is a grid (formation against formation): the report draws it as one
    std::vector<Scenario> scenarios;
    Scenario& add(Scenario s) {
        scenarios.push_back(std::move(s));
        return scenarios.back();
    }
};

struct Lab {
    std::deque<Group> groups;  // (a deque: a group handed out stays where it is as others are added)
    Group& group(const std::string& name, const std::string& title, const std::string& note = {}, bool matrix = false) {
        for (Group& g : groups)
            if (g.name == name) return g;
        groups.push_back({name, title, note, matrix, {}});
        return groups.back();
    }
};

// The one table: every lab_*.cpp adds its groups to it before main.
inline std::vector<std::function<void(Lab&)>>& registry() {
    static std::vector<std::function<void(Lab&)>> r;
    return r;
}
struct Register {
    explicit Register(std::function<void(Lab&)> fill) { registry().push_back(std::move(fill)); }
};

// Shorthands.
inline SquadSpec squad(UnitType type, int n, Formation form, double x = 0, double y = 0, std::vector<Step> steps = {}, double turn = 0) {
    SquadSpec s;
    s.type = type, s.n = n, s.form = form, s.x = x, s.y = y, s.turn = turn, s.steps = std::move(steps);
    return s;
}
inline SideSpec side(std::string label, std::vector<SquadSpec> squads) { return {std::move(label), std::move(squads)}; }
inline Step attack(int foe = -1, Step::When when = Step::When::Start, double after = 0) {
    Step s;
    s.what = Step::Do::Attack, s.foe = foe, s.when = when, s.after = after;
    return s;
}
inline Step hold() {
    Step s;
    s.what = Step::Do::Hold;
    return s;
}
inline Step stand() { return {}; }
// A march to a place of the side's own frame.
inline Step advance(double x, double y, double turn = 0, Step::When when = Step::When::Start, double after = 0, bool force = false) {
    Step s;
    s.what = Step::Do::Advance, s.x = x, s.y = y, s.turn = turn, s.when = when, s.after = after, s.force = force;
    return s;
}
// A march to a place reckoned from a squad of the foe's (see Step).
inline Step advanceOn(int foe, double x, double y, double turn = 0, Step::When when = Step::When::Start, double after = 0, bool force = false) {
    Step s = advance(x, y, turn, when, after, force);
    s.own = false, s.foe = foe;
    return s;
}
inline const char* formationWord(Formation f) {
    switch (f) {
        case Formation::Line: return "Line";
        case Formation::DoubleLine: return "DoubleLine";
        case Formation::Box: return "Box";
        case Formation::Wedge: return "Wedge";
        case Formation::Loose: return "Loose";
        case Formation::Encircle: return "Encircle";
        case Formation::Vee: return "Vee";
    }
    return "?";
}

// ---------------------------------------------------------------------------------------------------------- one fight

struct Result {
    char winner = 'd';  // 'a', 'b', or 'd' a draw
    int aStart = 0, aLeft = 0, bStart = 0, bLeft = 0;  // left: alive and not broken at the end
    double seconds = 0;
    // What the CSV's detail file adds: the first blow (s; -1 never), the share of each side's standing men in a melee
    // (sampled five times a second for the first 20 s of it), how far its men were from their places in the formation
    // when the lines met (RMS, metres) and for how long after that they kept it (within kShapeLost), and the share of the
    // blows landed on each side that came in at a flank or a back.
    double contact = -1, aStriking = 0, bStriking = 0, aShapeM = 0, bShapeM = 0, aShapeS = 0, bShapeS = 0, aAside = 0, bAside = 0;
};

inline constexpr double kShapeLost = 1.5;  // metres RMS from their places: the formation no longer reads

namespace detail {

struct P2 {
    double x = 0, y = 0;
};
inline P2 operator+(P2 a, P2 b) { return {a.x + b.x, a.y + b.y}; }
inline P2 operator-(P2 a, P2 b) { return {a.x - b.x, a.y - b.y}; }
inline P2 operator*(P2 a, double k) { return {a.x * k, a.y * k}; }
inline double len(P2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline double dot(P2 a, P2 b) { return a.x * b.x + a.y * b.y; }
inline P2 rightOf(P2 f) { return {f.y, -f.x}; }  // (Battle: right{facing.y, -facing.x})
inline P2 turned(P2 f, double degrees) {
    const double a = degrees * 3.14159265358979323846 / 180.0, c = std::cos(a), s = std::sin(a);
    return {f.x * c - f.y * s, f.x * s + f.y * c};
}
inline P2 posOf(const Unit& u) { return {D(u.pos.x), D(u.pos.y)}; }
inline Vec3 v3(P2 p) { return at(p.x, p.y); }

struct Place {
    P2 pos, face;
};

// The places of a formation of these men about `to`, front `facing` (Battle::placeFormation; the rank formations of a body
// too big for one rank are the block: Battle::blockFits).
inline std::vector<Place> places(const std::vector<UnitType>& types, Formation f, P2 to, P2 facing) {
    float spacing = 0;
    for (UnitType t : types) spacing = std::max(spacing, illyria::game::formationSpacing(t));
    const int n = static_cast<int>(types.size());
    const bool ranked = f == Formation::Line || f == Formation::DoubleLine || f == Formation::Loose;
    const std::vector<illyria::game::FormationSlot> slots =
        ranked && n > illyria::game::blockFrontage(n) ? illyria::game::blockLayout(types, 0) : illyria::game::formationLayout(f, n, spacing);
    const P2 right = rightOf(facing);
    std::vector<Place> out;
    for (const illyria::game::FormationSlot& s : slots)
        out.push_back({to + right * static_cast<double>(s.pos.x) + facing * static_cast<double>(s.pos.y),
                       right * static_cast<double>(s.face.x) + facing * static_cast<double>(s.face.y)});
    return out;
}

struct LiveSquad {
    const SquadSpec* spec = nullptr;
    PlayerId owner = 0;
    Formation form = Formation::Line;
    P2 facing;                     // the way it was set out or last marched (Squad::facing)
    std::vector<EntityId> ids;     // all its men, as raised
    std::vector<P2> offset;        // each man's place from the squad's middle, as last set out or ordered
    size_t step = 0;               // the next of spec->steps
};

inline std::vector<EntityId> standing(const World& w, const LiveSquad& s) {
    std::vector<EntityId> out;
    for (EntityId id : s.ids)
        if (const Unit* u = w.findUnit(id); u != nullptr && u->alive() && !u->routed) out.push_back(id);
    return out;
}
inline std::vector<EntityId> alive(const World& w, const LiveSquad& s) {
    std::vector<EntityId> out;
    for (EntityId id : s.ids)
        if (const Unit* u = w.findUnit(id); u != nullptr && u->alive()) out.push_back(id);
    return out;
}
inline P2 centreOf(const World& w, const std::vector<EntityId>& ids) {
    P2 c;
    for (EntityId id : ids) c = c + posOf(*w.findUnit(id));
    return ids.empty() ? c : c * (1.0 / static_cast<double>(ids.size()));
}

// A march in formation (Battle::moveGroup: tellFormation, planFormation, sendMarch): the men nearest the front take the
// front ranks and keep their left to right; all arrive together at the slowest's pace times the formation's.
inline void sendMarch(const World& w, std::vector<Command>& out, LiveSquad& s, const std::vector<EntityId>& men, Formation form, P2 to, P2 facing, bool force) {
    if (men.empty()) return;
    const FormationKind kind = illyria::game::simFormation(form);
    for (EntityId id : men) {
        if (w.findUnit(id)->formation == kind) continue;
        Command c{s.owner, id, Command::Type::SetFormation, {}};
        c.formation = kind;
        out.push_back(c);
    }
    std::vector<UnitType> types;
    for (EntityId id : men) types.push_back(static_cast<UnitType>(w.findUnit(id)->stats.type));
    const std::vector<Place> slots = places(types, form, to, facing);
    const P2 from = centreOf(w, men), right = rightOf(facing);
    const auto pos = [&](EntityId id) { return posOf(*w.findUnit(id)); };
    std::vector<size_t> order(slots.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    const auto ahead = [&](P2 p) { return dot(p - to, facing); };
    const auto across = [&](P2 p) { return dot(p - to, right); };
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const double ya = ahead(slots[a].pos), yb = ahead(slots[b].pos);
        return std::abs(ya - yb) > 0.01 ? ya > yb : across(slots[a].pos) < across(slots[b].pos);
    });
    std::vector<EntityId> byFront = men;
    std::stable_sort(byFront.begin(), byFront.end(), [&](EntityId a, EntityId b) { return dot(pos(a) - from, facing) > dot(pos(b) - from, facing); });
    struct Sent {
        EntityId id;
        Place place;
    };
    std::vector<Sent> plan;
    for (size_t start = 0; start < order.size();) {
        size_t end = start;
        while (end < order.size() && std::abs(ahead(slots[order[end]].pos) - ahead(slots[order[start]].pos)) <= 0.01) ++end;
        std::vector<EntityId> rank(byFront.begin() + static_cast<long>(start), byFront.begin() + static_cast<long>(end));
        std::stable_sort(rank.begin(), rank.end(), [&](EntityId a, EntityId b) { return dot(pos(a) - from, right) < dot(pos(b) - from, right); });
        for (size_t k = start; k < end; ++k) plan.push_back({rank[k - start], slots[order[k]]});
        start = end;
    }
    std::sort(plan.begin(), plan.end(), [](const Sent& a, const Sent& b) { return a.id < b.id; });
    double slowest = 1e9, farthest = 0;
    for (const Sent& o : plan) {
        slowest = std::min(slowest, D(w.findUnit(o.id)->stats.moveSpeed));
        farthest = std::max(farthest, len(o.place.pos - pos(o.id)));
    }
    const double pace = static_cast<double>(illyria::game::formationPace(form));
    for (const Sent& o : plan) {
        const double share = farthest > 0 ? std::clamp(len(o.place.pos - pos(o.id)) / farthest, 0.35, 1.0) : 1.0;
        Command c{s.owner, o.id, Command::Type::Move, v3(o.place.pos)};
        c.march = true;
        c.marchFrom = v3(from);
        c.marchTo = v3(to);
        c.speed = Fixed::fromRatio(static_cast<int64_t>(slowest * share * pace * 1000.0), 1000);
        c.face = v3(o.place.face);
        c.force = force;
        out.push_back(c);
        for (size_t k = 0; k < s.ids.size(); ++k)
            if (s.ids[k] == o.id) s.offset[k] = o.place.pos - to;
    }
    s.form = form;
    s.facing = facing;
}

// A click on a foe (Battle::orderAttackUnit).
inline void sendAttack(const World& w, std::vector<Command>& out, LiveSquad& s, EntityId target) {
    const Unit* t = w.findUnit(target);
    std::vector<EntityId> mine = standing(w, s);
    if (t == nullptr || mine.empty()) return;
    std::vector<EntityId> together;
    if (len(centreOf(w, mine) - posOf(*t)) > static_cast<double>(illyria::game::Battle::kGatherMetres)) {
        for (EntityId id : mine)
            if (w.findUnit(id)->stats.ranged.muzzleSpeed <= Fixed::zero() && !w.findUnit(id)->stats.mounted) together.push_back(id);
        sendMarch(w, out, s, together, s.form, posOf(*t), s.facing, false);
    }
    for (EntityId id : mine) {
        Command c{s.owner, id, Command::Type::AttackUnit, t->pos};
        c.targetUnit = target;
        c.queue = std::find(together.begin(), together.end(), id) != together.end();
        out.push_back(c);
    }
}

}  // namespace detail

// One fight of `sc`: `seed` the world's, `swapped` A as player 1 (raised second) instead of player 0. `watch`, if given, is
// shown the world after every tick (side A's player number with it): a trace, a picture, a count of one's own.
inline Result fight(const Scenario& sc, uint64_t seed, bool swapped, const std::function<void(const World&, int tick, PlayerId a)>& watch = {}) {
    using namespace detail;
    Field field = sc.field ? sc.field(seed) : Field{};
    field.config.seed = seed;
    World w(field.config);
    const bool flip = field.mirror && seed % 2 == 0;  // A at the far end on even seeds
    const P2 mid{field.cx, field.cy}, axis{field.ax, field.ay};
    const PlayerId pa = swapped ? 1 : 0, pb = swapped ? 0 : 1;
    struct Frame {
        P2 base, fwd;
    };
    const Frame near{mid - axis * (sc.apart / 2), axis}, far{mid + axis * (sc.apart / 2), axis * -1.0};
    const Frame frames[2] = {flip ? far : near, flip ? near : far};  // A's, B's
    std::vector<LiveSquad> squads[2];
    const SideSpec* specs[2] = {&sc.a, &sc.b};
    const PlayerId owners[2] = {pa, pb};
    // Player 0's men are raised first, as in any battle.
    for (int k = 0; k < 2; ++k) {
        const int sd = owners[0] == static_cast<PlayerId>(k) ? 0 : 1;
        uint32_t no = static_cast<uint32_t>(sd) * 100;
        for (const SquadSpec& spec : specs[sd]->squads) {
            LiveSquad s;
            s.spec = &spec, s.owner = owners[sd], s.form = spec.form;
            s.facing = turned(frames[sd].fwd, spec.turn);
            const P2 to = frames[sd].base + rightOf(frames[sd].fwd) * spec.x + frames[sd].fwd * spec.y;
            const std::vector<Place> slots = places(std::vector<UnitType>(static_cast<size_t>(spec.n), spec.type), spec.form, to, s.facing);
            ++no;
            for (const Place& p : slots) {
                const EntityId id = w.spawnUnit(s.owner, v3(p.pos), v3(p.face), unitStats(spec.type));
                w.setSquad(id, no, illyria::game::simFormation(spec.form));
                s.ids.push_back(id);
                s.offset.push_back(p.pos - to);
            }
            squads[sd].push_back(std::move(s));
        }
    }
    Result r;
    for (const LiveSquad& s : squads[0]) r.aStart += static_cast<int>(s.ids.size());
    for (const LiveSquad& s : squads[1]) r.bStart += static_cast<int>(s.ids.size());

    const auto left = [&](int sd) {
        int n = 0;
        for (const LiveSquad& s : squads[sd]) n += static_cast<int>(standing(w, s).size());
        return n;
    };
    // The foe's squad a step names (or the nearest with a man standing), and its man nearest its own middle.
    const auto foeSquad = [&](int sd, const LiveSquad& s, int named) -> LiveSquad* {
        std::vector<LiveSquad>& foes = squads[1 - sd];
        if (named >= 0 && named < static_cast<int>(foes.size()) && !standing(w, foes[static_cast<size_t>(named)]).empty()) return &foes[static_cast<size_t>(named)];
        const P2 me = centreOf(w, standing(w, s));
        LiveSquad* best = nullptr;
        double bestD = 0;
        for (LiveSquad& f : foes) {
            const std::vector<EntityId> men = standing(w, f);
            if (men.empty()) continue;
            const double d = len(centreOf(w, men) - me);
            if (best == nullptr || d < bestD) best = &f, bestD = d;
        }
        return best;
    };
    const auto middleMan = [&](const LiveSquad& f) {
        const std::vector<EntityId> men = standing(w, f);
        const P2 c = centreOf(w, men);
        EntityId best = kNoEntity;
        double bestD = 0;
        for (EntityId id : men) {
            const double d = len(posOf(*w.findUnit(id)) - c);
            if (best == kNoEntity || d < bestD) best = id, bestD = d;
        }
        return best;
    };

    int contact = -1;
    const int ticks = sc.secs * kTicksPerSecond;
    int strikeSamples = 0;
    double striking[2] = {}, shapeAt[2] = {-1, -1}, shapeHeld[2] = {-1, -1};
    int blows[2] = {}, aside[2] = {};
    const auto shapeError = [&](int sd) {
        double sum = 0;
        int n = 0;
        for (const LiveSquad& s : squads[sd]) {
            P2 cp, cs;
            int m = 0;
            for (size_t k = 0; k < s.ids.size(); ++k)
                if (const Unit* u = w.findUnit(s.ids[k]); u->alive() && !u->routed) cp = cp + posOf(*u), cs = cs + s.offset[k], ++m;
            if (m == 0) continue;
            cp = cp * (1.0 / m), cs = cs * (1.0 / m);
            for (size_t k = 0; k < s.ids.size(); ++k)
                if (const Unit* u = w.findUnit(s.ids[k]); u->alive() && !u->routed) {
                    const double e = len((posOf(*u) - cp) - (s.offset[k] - cs));
                    sum += e * e, ++n;
                }
        }
        return n > 0 ? std::sqrt(sum / n) : 0.0;
    };
    int t = 0;
    for (; t < ticks; ++t) {
        std::vector<Command> now;
        for (int sd = 0; sd < 2; ++sd)
            for (LiveSquad& s : squads[sd]) {
                while (s.step < s.spec->steps.size()) {
                    const Step& st = s.spec->steps[s.step];
                    const int due = st.when == Step::When::Start ? 0
                                    : st.when == Step::When::Time ? static_cast<int>(st.after * kTicksPerSecond)
                                    : contact < 0 ? ticks + 1 : contact + static_cast<int>(st.after * kTicksPerSecond);
                    if (t < due) break;
                    ++s.step;
                    const std::vector<EntityId> men = standing(w, s);
                    if (men.empty()) continue;
                    switch (st.what) {
                        case Step::Do::Stand: break;
                        case Step::Do::Hold:
                            for (EntityId id : men) {
                                Command c{s.owner, id, Command::Type::SetStance, {}};
                                c.hold = true;
                                now.push_back(c);
                            }
                            break;
                        case Step::Do::Attack:
                            if (const LiveSquad* f = foeSquad(sd, s, st.foe)) sendAttack(w, now, s, middleMan(*f));
                            break;
                        case Step::Do::Advance: {
                            P2 to = frames[sd].base + rightOf(frames[sd].fwd) * st.x + frames[sd].fwd * st.y;
                            if (!st.own) {
                                const LiveSquad* f = foeSquad(sd, s, st.foe);
                                if (f == nullptr) break;
                                to = centreOf(w, standing(w, *f)) + rightOf(f->facing) * st.x + f->facing * st.y;
                            }
                            sendMarch(w, now, s, men, st.keepFormation ? s.form : st.form, to, turned(frames[sd].fwd, st.turn), st.force);
                            break;
                        }
                    }
                }
            }
        w.step(now);
        if (watch) watch(w, t, pa);
        for (const ImpactEvent& e : w.impacts()) {
            if (e.kind != ImpactEvent::Kind::Hit || e.projectile != kNoEntity) continue;
            const Unit* v = w.findUnit(e.hitUnit);
            if (v == nullptr) continue;
            const int sd = v->owner == pa ? 0 : 1;
            ++blows[sd];
            aside[sd] += hitSide(v->facing, e.dir) != HitSide::Front;
        }
        if (contact < 0)
            for (const Unit& u : w.units())
                if (u.alive() && u.engaged) {
                    contact = t;
                    shapeAt[0] = shapeError(0), shapeAt[1] = shapeError(1);
                    break;
                }
        if (contact >= 0 && (t - contact) % 6 == 0) {
            for (int sd = 0; sd < 2; ++sd)
                if (shapeHeld[sd] < 0 && shapeError(sd) > kShapeLost) shapeHeld[sd] = static_cast<double>(t - contact) / kTicksPerSecond;
            if (t - contact <= 20 * kTicksPerSecond) {
                for (int sd = 0; sd < 2; ++sd) {
                    int men = 0, in = 0;
                    for (const LiveSquad& s : squads[sd])
                        for (EntityId id : s.ids)
                            if (const Unit* u = w.findUnit(id); u->alive() && !u->routed) ++men, in += u->engaged;
                    striking[sd] += men > 0 ? static_cast<double>(in) / men : 0.0;
                }
                ++strikeSamples;
            }
        }
        if (t % 15 == 14 && (left(0) == 0 || left(1) == 0)) {
            ++t;
            break;
        }
    }
    r.aLeft = left(0), r.bLeft = left(1);
    r.winner = r.aLeft > 0 && r.bLeft == 0 ? 'a' : r.bLeft > 0 && r.aLeft == 0 ? 'b' : 'd';
    r.seconds = static_cast<double>(t) / kTicksPerSecond;
    r.contact = contact < 0 ? -1 : static_cast<double>(contact) / kTicksPerSecond;
    const double fought = contact < 0 ? 0 : static_cast<double>(t - contact) / kTicksPerSecond;
    r.aStriking = strikeSamples ? striking[0] / strikeSamples : 0, r.bStriking = strikeSamples ? striking[1] / strikeSamples : 0;
    r.aShapeM = std::max(0.0, shapeAt[0]), r.bShapeM = std::max(0.0, shapeAt[1]);
    r.aShapeS = shapeHeld[0] < 0 ? fought : shapeHeld[0], r.bShapeS = shapeHeld[1] < 0 ? fought : shapeHeld[1];
    r.aAside = blows[0] ? static_cast<double>(aside[0]) / blows[0] : 0, r.bAside = blows[1] ? static_cast<double>(aside[1]) / blows[1] : 0;
    return r;
}

}  // namespace lab
