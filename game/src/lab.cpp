// The tactics lab (lab.h): the table's helpers and one scenario under way in a world.
#include "illyria/game/lab.h"

#include <algorithm>
#include <cmath>

namespace illyria::game::lab {

using sim::Command;
using sim::EntityId;
using sim::Fixed;
using sim::kNoEntity;
using sim::kTicksPerSecond;
using sim::PlayerId;
using sim::Unit;
using sim::UnitType;
using sim::Vec3;
using sim::World;

// ---------------------------------------------------------------------------------------------------------- the table

Group& Lab::group(const std::string& name, const std::string& title, const std::string& note, bool matrix) {
    for (Group& g : groups)
        if (g.name == name) return g;
    groups.push_back({name, title, note, matrix, {}});
    return groups.back();
}

bool offered(const Scenario& sc) {
    for (const SideSpec* s : {&sc.a, &sc.b})
        for (const SquadSpec& q : s->squads)
            if (!sim::unitAvailable(q.type)) return false;
    return true;
}

const Scenario* Lab::find(const std::string& group, const std::string& scenario) const {
    for (const Group& g : groups)
        if (g.name == group)
            for (const Scenario& s : g.scenarios)
                if (s.name == scenario) return &s;
    return nullptr;
}

SquadSpec squad(UnitType type, int n, Formation form, double x, double y, std::vector<Step> steps, double turn) {
    SquadSpec s;
    s.type = type, s.n = n, s.form = form, s.x = x, s.y = y, s.turn = turn, s.steps = std::move(steps);
    return s;
}

SideSpec side(std::string label, std::vector<SquadSpec> squads) { return {std::move(label), std::move(squads)}; }

Step attack(int foe, Step::When when, double after) {
    Step s;
    s.what = Step::Do::Attack, s.foe = foe, s.when = when, s.after = after, s.again = 3;
    return s;
}

Step hold() {
    Step s;
    s.what = Step::Do::Hold;
    return s;
}

Step stand() { return {}; }

Step advance(double x, double y, double turn, Step::When when, double after, bool force) {
    Step s;
    s.what = Step::Do::Advance, s.x = x, s.y = y, s.turn = turn, s.when = when, s.after = after, s.force = force;
    return s;
}

Step advanceOn(int foe, double x, double y, double turn, Step::When when, double after, bool force) {
    Step s = advance(x, y, turn, when, after, force);
    s.own = false, s.foe = foe;
    return s;
}

Step reform(Formation form, Step::When when, double after) {
    Step s;
    s.what = Step::Do::Reform, s.form = form, s.when = when, s.after = after;
    return s;
}

Step marchOn() {
    Step s = advanceOn(-1, 0, 0);
    s.again = 3;  // (a march ends where it was sent: given again when they stop with a foe still standing)
    return s;
}

const char* formationWord(Formation f) {
    switch (f) {
        case Formation::Line: return "Line";
        case Formation::DoubleLine: return "DoubleLine";
        case Formation::Box: return "Box";
        case Formation::Wedge: return "Wedge";
        case Formation::Loose: return "Loose";
        case Formation::Encircle: return "Encircle";
        case Formation::Vee: return "Vee";
        case Formation::Crescent: return "Crescent";
        case Formation::Circle: return "Circle";
    }
    return "?";
}

// ---------------------------------------------------------------------------------------------------------- one fight

namespace {

struct P2 {
    double x = 0, y = 0;
};
P2 operator+(P2 a, P2 b) { return {a.x + b.x, a.y + b.y}; }
P2 operator-(P2 a, P2 b) { return {a.x - b.x, a.y - b.y}; }
P2 operator*(P2 a, double k) { return {a.x * k, a.y * k}; }
double len(P2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
double dot(P2 a, P2 b) { return a.x * b.x + a.y * b.y; }
P2 rightOf(P2 f) { return {f.y, -f.x}; }  // (Battle: right{facing.y, -facing.x})
P2 turned(P2 f, double degrees) {
    const double a = degrees * 3.14159265358979323846 / 180.0, c = std::cos(a), s = std::sin(a);
    return {f.x * c - f.y * s, f.x * s + f.y * c};
}
double D(Fixed f) { return f.toDouble(); }
Fixed F(double v) { return Fixed::fromRaw(static_cast<int64_t>(std::llround(v * 65536.0))); }
P2 posOf(const Unit& u) { return {D(u.pos.x), D(u.pos.y)}; }
Vec3 v3(P2 p) { return {F(p.x), F(p.y), Fixed::zero()}; }

struct Place {
    P2 pos, face;
};

// The places of a formation of these men about `to`, front `facing` (Battle::placeFormation; the rank formations of a body
// too big for one rank are the block: Battle::blockFits).
std::vector<Place> places(const std::vector<UnitType>& types, Formation f, P2 to, P2 facing) {
    float spacing = 0;
    for (UnitType t : types) spacing = std::max(spacing, formationSpacing(t));
    const int n = static_cast<int>(types.size());
    const bool ranked = f == Formation::Line || f == Formation::DoubleLine || f == Formation::Loose;
    const std::vector<FormationSlot> slots = ranked && n > blockFrontage(n) ? blockLayout(types, 0) : formationLayout(f, n, spacing);
    const P2 right = rightOf(facing);
    std::vector<Place> out;
    for (const FormationSlot& s : slots)
        out.push_back({to + right * static_cast<double>(s.pos.x) + facing * static_cast<double>(s.pos.y),
                       right * static_cast<double>(s.face.x) + facing * static_cast<double>(s.face.y)});
    return out;
}

std::vector<EntityId> standing(const World& w, const Fight::Squad& s) {
    std::vector<EntityId> out;
    for (EntityId id : s.men)
        if (const Unit* u = w.findUnit(id); u != nullptr && u->alive() && !u->routed) out.push_back(id);
    return out;
}

P2 centreOf(const World& w, const std::vector<EntityId>& ids) {
    P2 c;
    for (EntityId id : ids) c = c + posOf(*w.findUnit(id));
    return ids.empty() ? c : c * (1.0 / static_cast<double>(ids.size()));
}

// A march in formation (Battle::moveGroup: tellFormation, planFormation, sendMarch): the men nearest the front take the
// front ranks and keep their left to right; all arrive together at the slowest's pace times the formation's.
void sendMarch(const World& w, std::vector<Command>& out, Fight::Squad& s, const std::vector<EntityId>& men, Formation form, P2 to, P2 facing, bool force) {
    if (men.empty()) return;
    const sim::FormationKind kind = simFormation(form);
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
    const double pace = static_cast<double>(formationPace(form));
    for (const Sent& o : plan) {
        const double share = farthest > 0 ? std::clamp(len(o.place.pos - pos(o.id)) / farthest, 0.35, 1.0) : 1.0;
        Command c{s.owner, o.id, Command::Type::Move, v3(o.place.pos)};
        c.march = true;
        c.marchFrom = v3(from);
        c.marchTo = v3(to);
        c.speed = Fixed::fromRatio(static_cast<int64_t>(slowest * share * pace * 1000.0), 1000);
        c.face = v3(o.place.face);
        c.force = force;
        // (One order's men, as Battle::sendMarch has it: they keep their ranks together.)
        c.band = static_cast<uint32_t>(w.tick()) * 16 + plan.front().id % 16 + 1;
        c.marchMen = static_cast<int32_t>(plan.size());
        out.push_back(c);
        for (size_t k = 0; k < s.men.size(); ++k)
            if (s.men[k] == o.id) s.offset[k] = {o.place.pos.x - to.x, o.place.pos.y - to.y};
    }
    s.form = form;
    s.fx = facing.x, s.fy = facing.y;
}

// A click on a foe (Battle::orderAttackUnit).
void sendAttack(const World& w, std::vector<Command>& out, Fight::Squad& s, EntityId target) {
    const Unit* t = w.findUnit(target);
    std::vector<EntityId> mine = standing(w, s);
    if (t == nullptr || mine.empty()) return;
    std::vector<EntityId> together;
    if (len(centreOf(w, mine) - posOf(*t)) > static_cast<double>(Battle::kGatherMetres)) {
        for (EntityId id : mine)
            if (w.findUnit(id)->stats.ranged.muzzleSpeed <= Fixed::zero() && !w.findUnit(id)->stats.mounted) together.push_back(id);
        sendMarch(w, out, s, together, s.form, posOf(*t), {s.fx, s.fy}, false);
    }
    for (EntityId id : mine) {
        Command c{s.owner, id, Command::Type::AttackUnit, t->pos};
        c.targetUnit = target;
        c.queue = std::find(together.begin(), together.end(), id) != together.end();
        out.push_back(c);
    }
}

Field fieldOf(const Scenario& sc, uint64_t seed) {
    if (sc.field) return sc.field(seed);
    Field f;
    if (sc.ground.flat() && sc.middle == 0) return f;  // flat open ground, A at each end in turn
    f.config.region = sim::makeGround(sc.ground);
    f.cx = sc.ground.metres / 2.0 + sc.middle, f.cy = sc.ground.metres / 2.0;
    f.mirror = false;
    return f;
}

}  // namespace

sim::WorldConfig Fight::config(const Scenario& sc, uint64_t seed) {
    sim::WorldConfig c = fieldOf(sc, seed).config;
    c.seed = seed;
    return c;
}

Fight::Fight(const Scenario& sc, World& world, uint64_t seed, bool swapped, int human, const Placement* at) : w_(world), human_(human) {
    Field field = fieldOf(sc, seed);
    if (at != nullptr) field.cx = at->cx + sc.middle, field.cy = at->cy, field.ax = at->ax, field.ay = at->ay, field.mirror = false;
    const bool flip = field.mirror && seed % 2 == 0;  // A at the far end on even seeds
    const P2 mid{field.cx, field.cy}, axis{field.ax, field.ay};
    owners_[0] = swapped ? 1 : 0, owners_[1] = swapped ? 0 : 1;
    ticks_ = sc.secs * kTicksPerSecond;
    // No two set-outs are the same to the inch: by the seed, the lines stand up to a metre nearer or farther, each squad up
    // to half a metre off its place and each man up to a hand's breadth off his (a fight exactly mirrored is settled by
    // which way a tie in the arithmetic falls, which no battle is).
    uint64_t dice = seed * 0x9E3779B97F4A7C15ull + (swapped ? 0x632BE59BD9B4E019ull : 0);
    const auto roll = [&dice](double span) {  // -span .. +span
        dice += 0x9E3779B97F4A7C15ull;
        uint64_t z = dice;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return (static_cast<double>(z >> 11) / 9007199254740992.0 * 2 - 1) * span;
    };
    const double apart = sc.apart + roll(1.0);
    const P2 nearBase = mid - axis * (apart / 2), farBase = mid + axis * (apart / 2);
    const P2 bases[2] = {flip ? farBase : nearBase, flip ? nearBase : farBase};
    const P2 fwds[2] = {flip ? axis * -1.0 : axis, flip ? axis : axis * -1.0};
    for (int sd = 0; sd < 2; ++sd) base_[sd][0] = bases[sd].x, base_[sd][1] = bases[sd].y, fwd_[sd][0] = fwds[sd].x, fwd_[sd][1] = fwds[sd].y;
    const SideSpec* specs[2] = {&sc.a, &sc.b};
    // Player 0's men are raised first, as in any battle.
    for (int k = 0; k < 2; ++k) {
        const int sd = owners_[0] == static_cast<PlayerId>(k) ? 0 : 1;
        uint32_t no = static_cast<uint32_t>(sd) * 100;
        for (const SquadSpec& spec : specs[sd]->squads) {
            Squad s;
            s.spec = &spec, s.side = sd, s.owner = owners_[sd], s.form = spec.form, s.number = ++no;
            const P2 facing = turned(fwds[sd], spec.turn);
            s.fx = facing.x, s.fy = facing.y;
            const P2 to = bases[sd] + rightOf(fwds[sd]) * (spec.x + roll(0.5)) + fwds[sd] * (spec.y + roll(0.5));
            const std::vector<Place> slots = places(std::vector<UnitType>(static_cast<size_t>(spec.n), spec.type), spec.form, to, facing);
            for (const Place& p : slots) {
                const EntityId id = w_.spawnUnit(s.owner, v3(p.pos + P2{roll(0.1), roll(0.1)}), v3(p.face), sim::unitStats(spec.type));
                w_.setSquad(id, s.number, simFormation(spec.form));
                s.men.push_back(id);
                s.offset.push_back({p.pos.x - to.x, p.pos.y - to.y});
            }
            start_[sd] += static_cast<int>(s.men.size());
            squads_[sd].push_back(std::move(s));
        }
    }
}

int Fight::left(int sd) const {
    int n = 0;
    for (const Squad& s : squads_[sd]) n += static_cast<int>(standing(w_, s).size());
    return n;
}

bool Fight::idle(const Squad& s) const {
    for (EntityId id : s.men)
        if (const Unit* u = w_.findUnit(id); u->alive() && !u->routed &&
                                            (u->hasMoveTarget || u->targetUnit != kNoEntity || u->engaged || u->foe != kNoEntity || u->reloadRemaining > 0 ||
                                             (u->drawTick != 0 && u->drawTick + 2 >= w_.tick())))  // (a bowman drawing or reloading is busy)
            return false;
    return true;
}

double Fight::shapeError(int sd) const {
    double sum = 0;
    int n = 0;
    for (const Squad& s : squads_[sd]) {
        P2 cp, cs;
        int m = 0;
        for (size_t k = 0; k < s.men.size(); ++k)
            if (const Unit* u = w_.findUnit(s.men[k]); u->alive() && !u->routed) cp = cp + posOf(*u), cs = cs + P2{s.offset[k].first, s.offset[k].second}, ++m;
        if (m == 0) continue;
        cp = cp * (1.0 / m), cs = cs * (1.0 / m);
        for (size_t k = 0; k < s.men.size(); ++k)
            if (const Unit* u = w_.findUnit(s.men[k]); u->alive() && !u->routed) {
                const double e = len((posOf(*u) - cp) - (P2{s.offset[k].first, s.offset[k].second} - cs));
                sum += e * e, ++n;
            }
    }
    return n > 0 ? std::sqrt(sum / n) : 0.0;
}

std::vector<Command> Fight::orders() {
    std::vector<Command> now;
    const int t = tick_;
    // The foe's squad a step names (or the nearest with a man standing), and its man nearest its own middle.
    const auto foeSquad = [&](const Squad& s, int named) -> const Squad* {
        const std::vector<Squad>& foes = squads_[1 - s.side];
        if (named >= 0 && named < static_cast<int>(foes.size()) && !standing(w_, foes[static_cast<size_t>(named)]).empty()) return &foes[static_cast<size_t>(named)];
        const P2 me = centreOf(w_, standing(w_, s));
        const Squad* best = nullptr;
        double bestD = 0;
        for (const Squad& f : foes) {
            const std::vector<EntityId> men = standing(w_, f);
            if (men.empty()) continue;
            const double d = len(centreOf(w_, men) - me);
            if (best == nullptr || d < bestD) best = &f, bestD = d;
        }
        return best;
    };
    const auto middleMan = [&](const Squad& f) {
        const std::vector<EntityId> men = standing(w_, f);
        const P2 c = centreOf(w_, men);
        EntityId best = kNoEntity;
        double bestD = 0;
        for (EntityId id : men) {
            const double d = len(posOf(*w_.findUnit(id)) - c);
            if (best == kNoEntity || d < bestD) best = id, bestD = d;
        }
        return best;
    };
    for (int sd = 0; sd < 2; ++sd) {
        if (sd == human_) continue;  // (his orders are his own)
        const P2 base{base_[sd][0], base_[sd][1]}, fwd{fwd_[sd][0], fwd_[sd][1]};
        for (Squad& s : squads_[sd]) {
            // The last order again, when they have stopped and a foe still stands.
            if (s.step == s.spec->steps.size() && s.step > 0 && s.spec->steps.back().again > 0 &&
                t - s.issued >= static_cast<int>(s.spec->steps.back().again * kTicksPerSecond) && idle(s))
                --s.step;
            while (s.step < s.spec->steps.size()) {
                const Step& st = s.spec->steps[s.step];
                const int wait = static_cast<int>(st.after * kTicksPerSecond);
                const int due = st.when == Step::When::Start ? 0
                                : st.when == Step::When::Time ? wait
                                : st.when == Step::When::Done ? (t > s.issued + 1 && idle(s) ? std::max(t, s.issued + wait) : ticks_ + 1)  // (not in the tick the last was given: it has not begun)
                                : contact_ < 0 ? ticks_ + 1 : contact_ + wait;
                if (t < due) break;
                ++s.step;
                s.issued = t;
                const std::vector<EntityId> men = standing(w_, s);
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
                        if (const Squad* f = foeSquad(s, st.foe)) sendAttack(w_, now, s, middleMan(*f));
                        break;
                    case Step::Do::Reform: sendMarch(w_, now, s, men, st.form, centreOf(w_, men), {s.fx, s.fy}, false); break;
                    case Step::Do::Advance: {
                        P2 to = base + rightOf(fwd) * st.x + fwd * st.y;
                        if (!st.own) {
                            const Squad* f = foeSquad(s, st.foe);
                            if (f == nullptr) break;
                            const P2 ff{f->fx, f->fy};
                            // Its middle; or, when it is scattered (men rallied apart after a rout), its man nearest them.
                            const std::vector<EntityId> his = standing(w_, *f);
                            P2 aim = centreOf(w_, his);
                            double spread = 0, nearest = 1e18;
                            for (EntityId id : his) spread = std::max(spread, len(posOf(*w_.findUnit(id)) - aim));
                            if (spread > 15) {
                                const P2 me = centreOf(w_, men);
                                for (EntityId id : his)
                                    if (const double d = len(posOf(*w_.findUnit(id)) - me); d < nearest) nearest = d, aim = posOf(*w_.findUnit(id));
                            }
                            to = aim + rightOf(ff) * st.x + ff * st.y;
                        }
                        sendMarch(w_, now, s, men, st.keepFormation ? s.form : st.form, to, turned(fwd, st.turn), st.force);
                        break;
                    }
                }
            }
        }
    }
    return now;
}

void Fight::stepped() {
    const int t = tick_;
    for (const sim::ImpactEvent& e : w_.impacts()) {
        if (e.kind != sim::ImpactEvent::Kind::Hit || e.projectile != kNoEntity) continue;
        const Unit* v = w_.findUnit(e.hitUnit);
        if (v == nullptr) continue;
        const int sd = v->owner == owners_[0] ? 0 : 1;
        ++blows_[sd];
        aside_[sd] += sim::hitSide(v->facing, e.dir) != sim::HitSide::Front;
    }
    for (const Unit& u : w_.units())
        if (u.alive() && (u.engaged || u.reloadRemaining > 0)) {  // (a blow, or a bow at work)
            lastBlow_ = t;
            break;
        }
    if (contact_ < 0)
        for (const Unit& u : w_.units())
            if (u.alive() && u.engaged) {
                contact_ = t;
                shapeAt_[0] = shapeError(0), shapeAt_[1] = shapeError(1);
                break;
            }
    if (contact_ >= 0 && (t - contact_) % 6 == 0) {
        for (int sd = 0; sd < 2; ++sd)
            if (shapeHeld_[sd] < 0 && shapeError(sd) > kShapeLost) shapeHeld_[sd] = static_cast<double>(t - contact_) / kTicksPerSecond;
        if (t - contact_ <= 20 * kTicksPerSecond) {
            for (int sd = 0; sd < 2; ++sd) {
                int men = 0, in = 0;
                for (const Squad& s : squads_[sd])
                    for (EntityId id : s.men)
                        if (const Unit* u = w_.findUnit(id); u->alive() && !u->routed) ++men, in += u->engaged;
                striking_[sd] += men > 0 ? static_cast<double>(in) / men : 0.0;
            }
            ++strikeSamples_;
        }
    }
    ++tick_;
}

bool Fight::over() const {
    if (tick_ >= ticks_) return true;
    if (tick_ % 15 != 0 || tick_ == 0) return false;
    if (left(0) == 0 || left(1) == 0) return true;
    // No blow for kQuietTicks after the fight began: it will not be fought out (the remnants stand apart). Called as it stands.
    return lastBlow_ >= 0 && tick_ - lastBlow_ >= kQuietTicks;
}

Result Fight::result() const {
    Result r;
    r.aStart = start_[0], r.bStart = start_[1];
    r.aLeft = left(0), r.bLeft = left(1);
    r.winner = r.aLeft > 0 && r.bLeft == 0 ? 'a' : r.bLeft > 0 && r.aLeft == 0 ? 'b' : 'd';
    // Neither side without a man standing when it stopped: a spent side (kSpentPct of its men or fewer still standing
    // unbroken, as the game calls a host spent) has lost to one that is not. Else it is undecided.
    if (r.winner == 'd') {
        const bool aSpent = r.aLeft * 100 <= start_[0] * kSpentPct, bSpent = r.bLeft * 100 <= start_[1] * kSpentPct;
        if (aSpent != bSpent) r.winner = aSpent ? 'b' : 'a';
    }
    r.seconds = static_cast<double>(tick_) / kTicksPerSecond;
    r.contact = contact_ < 0 ? -1 : static_cast<double>(contact_) / kTicksPerSecond;
    const double fought = contact_ < 0 ? 0 : static_cast<double>(tick_ - contact_) / kTicksPerSecond;
    r.aStriking = strikeSamples_ ? striking_[0] / strikeSamples_ : 0, r.bStriking = strikeSamples_ ? striking_[1] / strikeSamples_ : 0;
    r.aShapeM = std::max(0.0, shapeAt_[0]), r.bShapeM = std::max(0.0, shapeAt_[1]);
    r.aShapeS = shapeHeld_[0] < 0 ? fought : shapeHeld_[0], r.bShapeS = shapeHeld_[1] < 0 ? fought : shapeHeld_[1];
    r.aAside = blows_[0] ? static_cast<double>(aside_[0]) / blows_[0] : 0, r.bAside = blows_[1] ? static_cast<double>(aside_[1]) / blows_[1] : 0;
    return r;
}

Result fight(const Scenario& sc, uint64_t seed, bool swapped, const std::function<void(const World&, int tick, PlayerId a)>& watch) {
    World w(Fight::config(sc, seed));
    Fight f(sc, w, seed, swapped);
    while (!f.over()) {
        const std::vector<Command> now = f.orders();
        w.step(now);
        if (watch) watch(w, f.tick(), f.player(0));
        f.stepped();
    }
    return f.result();
}

}  // namespace illyria::game::lab
