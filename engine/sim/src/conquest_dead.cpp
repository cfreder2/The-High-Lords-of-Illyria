// Old battlefields that wake (docs/GAME_DESIGN.md §4.4.1). The land remembers where men fell (Conquest::Field). Left
// unburied for many days, enough of them together rise at nightfall, each where he fell, and hunt whoever is near until
// dawn, when those still standing lie down again. Those they kill lie with them. The living may bury a field's dead
// before that, which takes them time. Deterministic: integers, the fields in the order they were made.
#include <algorithm>
#include <climits>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"

namespace illyria::sim {

namespace {

constexpr int64_t kFieldMm = 60000;    // a man who falls this near the middle of a field is of it
constexpr int64_t kHuntMm = 110000;    // the risen go for the living this near the middle of their field
constexpr int64_t kLairMm = 12000;     // with nobody to hunt, they stand about where they fell
constexpr int64_t kGraveMm = 50000;    // the living bury a field from this near its middle
constexpr int32_t kFieldsMost = 48;    // fields kept at once: past it the one with the fewest dead is forgotten

int64_t sq(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }

}  // namespace

// Men rise; beasts, monsters, engines and what was never alive do not.
bool Conquest::rises(UnitType t) {
    using T = UnitType;
    switch (t) {
        case T::LightInfantry:
        case T::HeavyInfantry:
        case T::Archers:
        case T::Pikemen:
        case T::LightCavalry:
        case T::HeavyCavalry:
        case T::Dwarves:
        case T::WolfRiders:
        case T::Wizards:
        case T::Hero:
        case T::DwarfGrenadier:
        case T::Journeyman:
        case T::Warrior:
        case T::Berserker: return true;
        default: return false;
    }
}

Conquest::Light Conquest::light() const {
    const int32_t t = static_cast<int32_t>(tick_ % static_cast<uint32_t>(kSunTicks));
    return t < kDuskAt ? Light::Day : t < kNightAt ? Light::Dusk : t < kDawnAt ? Light::Night : Light::Dawn;
}

uint32_t Conquest::wakesAt(const Field& f) const {
    // The more of them, the sooner.
    const int32_t days = std::clamp(kWakeDaysMost - static_cast<int32_t>(f.lie.size()) / 3, kWakeDaysLeast, kWakeDaysMost);
    return f.last + static_cast<uint32_t>(days * kTicksPerDay);
}

Conquest::Unrest Conquest::unrest(const Field& f) const {
    if (f.stack) return Unrest::Risen;
    if (f.woke) return Unrest::Uneasy;
    if (static_cast<int32_t>(f.lie.size()) < kWakeLeast) return Unrest::Quiet;
    return tick_ + kOmenTicks >= wakesAt(f) ? Unrest::Uneasy : Unrest::Quiet;
}

void Conquest::fell(const Stack& s, const Army& a, const Man& m) {
    if (s.field) {  // one of the risen, put down for good
        for (Field& f : fields_)
            if (f.id == s.field) std::erase_if(f.lie, [&](const Fallen& d) { return d.man == m.id; });
        return;
    }
    if (!rises(a.type)) return;
    // Townsfolk bury those who fall inside their town.
    for (const Continent::City& c : continent_.cities()) {
        const int64_t r = mmOf(c.radius);
        if (sq(m.ax - mmOf(c.pos.x), m.ay - mmOf(c.pos.y)) < r * r) return;
    }
    Field* at = nullptr;
    int64_t near = kFieldMm * kFieldMm;
    for (Field& f : fields_)
        if (const int64_t d = sq(int64_t{m.ax} - f.x, int64_t{m.ay} - f.y); d < near) near = d, at = &f;
    if (!at) {
        if (static_cast<int32_t>(fields_.size()) >= kFieldsMost) {
            size_t least = fields_.size();
            for (size_t k = 0; k < fields_.size(); ++k)
                if (!fields_[k].stack && (least == fields_.size() || fields_[k].lie.size() < fields_[least].lie.size())) least = k;
            if (least == fields_.size()) return;
            fields_.erase(fields_.begin() + static_cast<long>(least));
        }
        Field f;
        f.id = nextId_++;
        f.x = m.ax;
        f.y = m.ay;
        fields_.push_back(std::move(f));
        at = &fields_.back();
    }
    at->last = tick_;
    at->dug = 0;
    if (a.hero() && at->lord.empty()) at->lord = a.name;
    if (static_cast<int32_t>(at->lie.size()) < kLieMost) at->lie.push_back({m.id, s.owner, a.type, std::clamp(std::max(m.rank, a.hero() ? 3 : a.rank), 0, 3), m.ax, m.ay});
}

std::string Conquest::fieldPlace(const Field& f) const {
    const Continent::City* best = nullptr;
    int64_t near = INT64_MAX;
    for (const Continent::City& c : continent_.cities())
        if (const int64_t d = sq(f.x - mmOf(c.pos.x), f.y - mmOf(c.pos.y)); d < near) near = d, best = &c;
    return best ? best->name : "";
}

// The news of a field, to every side with men lying in it.
void Conquest::tellOf(const Field& f, const std::string& text) {
    for (uint8_t side = 0; side < sides_.size(); ++side)
        if (std::any_of(f.lie.begin(), f.lie.end(), [&](const Fallen& d) { return d.owner == side; })) deed(side, text);
}

void Conquest::rise(Field& f) {
    const int32_t cx = std::clamp(f.x / 1000 / kCell, 0, nx_ - 1), cy = std::clamp(f.y / 1000 / kCell, 0, ny_ - 1);
    Stack& s = newStack(kNeutral, cx, cy);
    s.field = f.id;
    s.px = f.x;
    s.py = f.y;
    f.stack = s.id;
    const int32_t each = squadSize(UnitType::Undead);
    const std::string name = f.lord.empty() ? "The Risen of " + fieldPlace(f) : "The Risen of " + f.lord;
    for (size_t k = 0; k < f.lie.size(); k += static_cast<size_t>(each)) {
        Army a = makeArmy(UnitType::Undead, name);
        const size_t n = std::min(f.lie.size() - k, static_cast<size_t>(each));
        a.men.resize(n);
        a.soldiers = a.fullStrength = static_cast<int32_t>(n);
        for (size_t j = 0; j < n; ++j) {
            // Himself: his own number, so his own name, and what he had learnt.
            const Fallen& d = f.lie[k + j];
            Man& m = a.men[j];
            m.id = d.man;
            m.rank = d.rank;
            m.placed = true;
            m.ax = m.bx = d.x;
            m.ay = m.by = d.y;
        }
        s.armies.push_back(std::move(a));
    }
    if (!f.woke) tellOf(f, "The dead have risen near " + fieldPlace(f));
    f.woke = true;
}

void Conquest::lieDown(Field& f) {
    for (Stack& s : stacks_) {
        if (s.id != f.stack) continue;
        for (Army& a : s.armies) {
            release(a);  // (where each stands now is kept on him)
            for (const Man& m : a.men)
                if (m.alive())
                    for (Fallen& d : f.lie)
                        if (d.man == m.id && sq(int64_t{m.ax} - f.x, int64_t{m.ay} - f.y) < kFieldMm * kFieldMm) d.x = m.ax, d.y = m.ay;
        }
        s.armies.clear();
    }
    std::erase_if(stacks_, [&](const Stack& s) { return s.id == f.stack; });
    f.stack = 0;
}

void Conquest::deadStep() {
    const bool night = light() == Light::Night;
    for (Field& f : fields_) {
        if (f.stack) {
            const bool standing = findStack(f.stack) != nullptr;
            if (standing && night) continue;
            if (standing) {
                lieDown(f);
            } else {
                // Every one of them put down. Whoever they killed sleeps, as any other dead.
                f.stack = 0;
                f.woke = false;
                f.told = false;
                f.lord.clear();
                if (f.lie.empty())
                    for (uint8_t side = 0; side < sides_.size(); ++side)
                        if (f.sides >> side & 1) deed(side, "The dead near " + fieldPlace(f) + " lie quiet at last");
            }
        } else if (night && !f.lie.empty() && (f.woke || (static_cast<int32_t>(f.lie.size()) >= kWakeLeast && tick_ >= wakesAt(f)))) {
            f.sides = 0;
            for (const Fallen& d : f.lie)
                if (d.owner < 8) f.sides |= static_cast<uint8_t>(1u << d.owner);
            rise(f);
        } else if (!f.told && !f.woke && unrest(f) == Unrest::Uneasy) {
            f.told = true;
            tellOf(f, "Crows gather over the unburied dead near " + fieldPlace(f));
        }
    }
    // (A scuffle's few dead, too few to wake, are forgotten in the time a field takes to stir.)
    std::erase_if(fields_, [this](const Field& f) {
        return !f.stack && (f.lie.empty() || (!f.woke && static_cast<int32_t>(f.lie.size()) < kWakeLeast && tick_ - f.last > static_cast<uint32_t>(kOmenTicks)));
    });
    digGraves();
}

const Conquest::Field* Conquest::fieldBy(const Stack& s) const {
    if (s.boat || s.field || s.owner == kNeutral || !s.path.empty()) return nullptr;
    const Field* best = nullptr;
    int64_t near = kGraveMm * kGraveMm;
    for (const Field& f : fields_) {
        if (f.stack || (!f.woke && static_cast<int32_t>(f.lie.size()) < kWakeLeast)) continue;
        if (const int64_t d = sq(int64_t{s.px} - f.x, int64_t{s.py} - f.y); d < near) near = d, best = &f;
    }
    return best;
}

const Conquest::Field* Conquest::canBury(uint32_t stackId) const {
    const Stack* s = findStack(stackId);
    return s ? fieldBy(*s) : nullptr;
}

void Conquest::digGraves() {
    for (Stack& s : stacks_) {
        if (s.armies.empty() || s.owner == kNeutral) continue;
        // (A computer lord's men bury the dead they are standing idle among.)
        if (!s.burying && sides_[s.owner].human) continue;
        const Field* by = fieldBy(s);
        if (!by || (s.burying && s.burying != by->id)) {
            s.burying = 0;
            continue;
        }
        int32_t hands = 0;
        bool fighting = false;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) {
                if (!m.alive() || !m.unit) continue;
                ++hands;
                fighting = fighting || (m.fightTick != 0 && tick_ - m.fightTick < 5 * kTicksPerSecond);
            }
        if (fighting) continue;  // (they take the spades up again after)
        s.burying = by->id;
        for (Field& f : fields_) {
            if (f.id != by->id) continue;
            f.dug += hands * kThinkTicks;
            if (f.dug < graveWork(f)) break;
            const std::string text = "The dead near " + fieldPlace(f) + " are buried";
            tellOf(f, text);
            if (std::none_of(f.lie.begin(), f.lie.end(), [&](const Fallen& d) { return d.owner == s.owner; })) deed(s.owner, text);
            fields_.erase(fields_.begin() + (&f - fields_.data()));
            s.burying = 0;
            break;
        }
    }
}

// The risen: each at the nearest of the living about their field (not those behind a town's walls), or back to it.
void Conquest::haunt(const Stack& s, std::vector<Command>& commands) {
    const Field* f = nullptr;
    for (const Field& o : fields_)
        if (o.id == s.field) f = &o;
    if (!f) return;
    const Vec3 origin = region_->origin();
    const auto east = [&](const Vec3& p) { return mmOf(p.x + origin.x); };
    const auto north = [&](const Vec3& p) { return mmOf(p.y + origin.y); };
    std::vector<const Continent::City*> towns;
    for (const Continent::City& c : continent_.cities())
        if (const int64_t r = kHuntMm + mmOf(c.radius); c.walled && sq(mmOf(c.pos.x) - f->x, mmOf(c.pos.y) - f->y) < r * r) towns.push_back(&c);
    std::vector<const Unit*> living;
    for (const Unit& u : world_->units()) {
        if (!u.alive() || u.owner == s.owner || u.inAir()) continue;
        const int64_t x = east(u.pos), y = north(u.pos);
        if (sq(x - f->x, y - f->y) > kHuntMm * kHuntMm) continue;
        if (std::any_of(towns.begin(), towns.end(), [&](const Continent::City* c) { return sq(x - mmOf(c->pos.x), y - mmOf(c->pos.y)) < mmOf(c->radius) * mmOf(c->radius); })) continue;
        living.push_back(&u);
    }
    for (const Army& a : s.armies)
        for (const Man& m : a.men) {
            const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr;
            if (!u || !u->alive() || u->engaged) continue;
            const Unit* prey = nullptr;
            int64_t near = INT64_MAX;
            for (const Unit* l : living)
                if (const int64_t d = (l->pos - u->pos).flat().lengthSq().raw; d < near) near = d, prey = l;
            Command c;
            c.player = s.owner;
            c.unit = m.unit;
            if (prey) {
                if (u->targetUnit == prey->id) continue;
                c.type = Command::Type::AttackUnit;
                c.targetUnit = prey->id;
            } else {
                if (u->hasMoveTarget || sq(east(u->pos) - f->x, north(u->pos) - f->y) < kLairMm * kLairMm) continue;
                const Fallen* own = nullptr;
                for (const Fallen& d : f->lie)
                    if (d.man == m.id) own = &d;
                if (!own || sq(east(u->pos) - own->x, north(u->pos) - own->y) < kLairMm * kLairMm) continue;
                c.type = Command::Type::Move;
                c.target = Vec3{Fixed::fromRatio(own->x, 1000) - origin.x, Fixed::fromRatio(own->y, 1000) - origin.y, Fixed::zero()};
            }
            commands.push_back(c);
        }
}

void Conquest::hashDead(StateHasher& h) const {
    for (const Field& f : fields_) {
        h.addU64(f.id);
        h.addI64(f.x);
        h.addI64(f.y);
        h.addU64(f.last);
        h.addI64(f.dug);
        h.addU64(f.stack);
        h.addU64((f.woke ? 1u : 0u) | (f.told ? 2u : 0u) | (static_cast<uint32_t>(f.sides) << 2));
        for (const Fallen& d : f.lie) {
            h.addU64(d.man);
            h.addU64(d.owner);
            h.addU64(static_cast<uint64_t>(d.type));
            h.addI64(d.rank);
            h.addI64(d.x);
            h.addI64(d.y);
        }
    }
    for (const Stack& s : stacks_)
        if (s.field || s.burying) h.addU64(s.id), h.addU64(s.field), h.addU64(s.burying);
}

}  // namespace illyria::sim
