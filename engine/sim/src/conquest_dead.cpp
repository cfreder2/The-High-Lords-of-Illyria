// Old battlefields that wake (docs/GAME_DESIGN.md §4.4.1). The land remembers where men fell (Conquest::Field). Left
// unburied for many days, enough of them together rise at nightfall, each where he fell, and hunt whoever is near until
// dawn, when those still standing lie down again. Those they kill lie with them. The living may bury a field's dead
// before that, which takes them time. Deterministic: integers, the fields in the order they were made.
#include <algorithm>
#include <climits>
#include <utility>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"

namespace illyria::sim {

namespace {

constexpr int64_t kFieldMm = 60000;    // a man who falls this near the middle of a field is of it
constexpr int64_t kHuntMm = 110000;    // the risen go for the living this near the middle of their field
constexpr int64_t kLairMm = 12000;     // with nobody to hunt, they stand about where they fell
constexpr int64_t kGraveMm = 50000;    // the living bury a field from this near its middle
constexpr int64_t kBowsMm = 70000;     // no grave is dug with a foe this near it (a bow carries as far)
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

int32_t Conquest::torment(const Field& f) {
    int32_t n = 0;
    for (const Fallen& d : f.lie) n += d.blown || d.lost ? kTormented : 1;
    return n;
}

UnitType Conquest::risesAs(const Fallen& d) {
    return d.lost ? UnitType::Wight : d.blown ? UnitType::Ghost : UnitType::Undead;
}

uint32_t Conquest::wakesAt(const Field& f) const {
    // The more of them, the sooner.
    const int32_t days = std::clamp(kWakeDaysMost - torment(f) / 3, kWakeDaysLeast, kWakeDaysMost);
    return f.last + static_cast<uint32_t>(days * kTicksPerDay);
}

Conquest::Unrest Conquest::unrest(const Field& f) const {
    if (f.stack) return Unrest::Risen;
    if (f.woke) return Unrest::Uneasy;
    if (torment(f) < kWakeLeast) return Unrest::Quiet;
    return tick_ + kOmenTicks >= wakesAt(f) ? Unrest::Uneasy : Unrest::Quiet;
}

void Conquest::fell(const Stack& s, const Army& a, const Man& m) {
    if (s.field) {  // one of the risen, put down for good
        for (Field& f : fields_)
            if (f.id == s.field)
                std::erase_if(f.lie, [&](const Fallen& d) {
                    if (d.man != m.id) return false;
                    world_->gather(d.parts);  // (what was left of him goes with him)
                    return true;
                });
        return;
    }
    // Who falls under his lord's Hall of the Fallen is not lost (conquest_trees.cpp): no body lies there to rise.
    if (a.hero() && s.owner < kNeutral)
        if (const int32_t hall = hallOf(s.owner); hall >= 0 && stepAt(hall, Trade::Keep, kHall) == 2)
            if (Building* b = building(hall, -1); b && !b->spent) {
                b->spent = true;
                returns_.push_back({s.owner, day() + 3, a.rank, a.kills, a.blessings, a.name});
                deed(s.owner, a.name + " has fallen, and will wake in the hall at " + continent_.cities()[static_cast<size_t>(hall)].name + " in three days");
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
    if (a.hero() && at->lord.empty()) at->lord = a.name;
    if (static_cast<int32_t>(at->lie.size()) < kLieMost) at->lie.push_back({m.id, s.owner, a.type, std::clamp(std::max(m.rank, a.hero() ? 3 : a.rank), 0, 3), m.ax, m.ay, 0, 0, 0, 0, 0, m.unit});
}

std::string Conquest::fieldPlace(const Field& f) const {
    const Continent::City* best = nullptr;
    int64_t near = INT64_MAX;
    for (const Continent::City& c : continent_.cities())
        if (const int64_t d = sq(f.x - mmOf(c.pos.x), f.y - mmOf(c.pos.y)); d < near) near = d, best = &c;
    return best ? best->name : "";
}

// The news of a field, to every side with men lying in it that can see it now (under the fog of war, what nobody of his sees he is not told).
bool Conquest::seesField(uint8_t side, const Field& f) const { return canSee(side, kNeutral, static_cast<float>(f.x) / 1000.0f, static_cast<float>(f.y) / 1000.0f); }

void Conquest::tellOf(const Field& f, const std::string& text) {
    for (uint8_t side = 0; side < sides_.size(); ++side)
        if (std::any_of(f.lie.begin(), f.lie.end(), [&](const Fallen& d) { return d.owner == side; }) && seesField(side, f)) deed(side, text);
}

void Conquest::rise(Field& f) {
    const int32_t cx = std::clamp(f.x / 1000 / kCell, 0, nx_ - 1), cy = std::clamp(f.y / 1000 / kCell, 0, ny_ - 1);
    Stack& s = newStack(kNeutral, cx, cy);
    s.field = f.id;
    s.px = f.x;
    s.py = f.y;
    f.stack = s.id;
    const std::string name = f.lord.empty() ? "The Risen of " + fieldPlace(f) : "The Risen of " + f.lord;
    for (const UnitType as : {UnitType::Undead, UnitType::Wight, UnitType::Ghost}) {
        std::vector<const Fallen*> up;
        for (const Fallen& d : f.lie)
            if (risesAs(d) == as) up.push_back(&d);
        const size_t each = static_cast<size_t>(squadSize(as));
        for (size_t k = 0; k < up.size(); k += each) {
            Army a = makeArmy(as, name);
            const size_t n = std::min(up.size() - k, each);
            a.men.resize(n);
            a.soldiers = a.fullStrength = static_cast<int32_t>(n);
            for (size_t j = 0; j < n; ++j) {
                // Himself: his own number, so his own name, and what he had learnt.
                const Fallen& d = *up[k + j];
                Man& m = a.men[j];
                m.id = d.man;
                m.rank = d.rank;
                m.placed = true;
                m.ax = m.bx = d.x;
                m.ay = m.by = d.y;
            }
            s.armies.push_back(std::move(a));
        }
    }
    if (!f.woke) {
        const auto any = [&](UnitType t) { return std::any_of(f.lie.begin(), f.lie.end(), [&](const Fallen& d) { return risesAs(d) == t; }); };
        tellOf(f, "The dead have risen near " + fieldPlace(f));
        if (any(UnitType::Ghost)) tellOf(f, "Those whose heads were never buried walk as ghosts near " + fieldPlace(f));
        if (any(UnitType::Wight)) tellOf(f, "The men the water kept have come up as wights near " + fieldPlace(f));
    }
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
                        if (d.man == m.id && risesAs(d) == UnitType::Undead && sq(int64_t{m.ax} - f.x, int64_t{m.ay} - f.y) < kFieldMm * kFieldMm) d.x = m.ax, d.y = m.ay;
        }
        s.armies.clear();
    }
    std::erase_if(stacks_, [&](const Stack& s) { return s.id == f.stack; });
    f.stack = 0;
}

// Where the dead have got to: a head kicked or thrown along, a body a river carries; and which of them the deep water has.
// What is out of the world (long dead, or in some creature's hand) is where it was last seen.
void Conquest::followDead() {
    if (!world_) return;
    const Vec3 origin = region_->origin();
    std::vector<std::pair<uint32_t, Fallen*>> heads;
    const auto lies = [&](Fallen& d, const Vec3& at) {
        const int32_t x = static_cast<int32_t>(mmOf(at.x + origin.x)), y = static_cast<int32_t>(mmOf(at.y + origin.y));
        if (d.dug == 0 && sq(int64_t{x} - d.x, int64_t{y} - d.y) > int64_t{1500} * 1500) d.gx = d.gy = 0;  // (his grave where he is now)
        d.x = x;
        d.y = y;
    };
    for (Field& f : fields_) {
        if (f.stack) continue;
        for (Fallen& d : f.lie) {
            if (const Unit* u = d.unit ? world_->findUnit(d.unit) : nullptr; u && u->present() && !u->alive()) {
                d.blown = u->gibbed;
                d.parts = u->whose;
                if (!d.blown && !u->inAir()) {
                    d.lost = world_->lostToWater(u->pos);
                    if (d.lost || u->afloat) lies(d, u->pos);
                }
            }
            if (d.parts) heads.push_back({d.parts, &d});
        }
    }
    if (!heads.empty()) {
        std::sort(heads.begin(), heads.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const Remain& r : world_->remains()) {
            if (r.kind != RemainKind::Head || !r.whose) continue;
            const auto at = std::lower_bound(heads.begin(), heads.end(), r.whose, [](const auto& h, uint32_t whose) { return h.first < whose; });
            if (at == heads.end() || at->first != r.whose) continue;
            Fallen& d = *at->second;
            const bool gone = world_->lostToWater(r.pos);
            // (Beheaded, he lies where his body does; but neither may be lost.)
            if (d.blown) d.lost = gone, lies(d, r.pos);
            else d.lost = d.lost || gone;
        }
    }
    for (Field& f : fields_)
        for (Fallen& d : f.lie)
            if (d.lost && d.by) d.by = 0, d.dug = 0;
}

void Conquest::deadStep() {
    followDead();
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
                        if ((f.sides >> side & 1) && seesField(side, f)) deed(side, "The dead near " + fieldPlace(f) + " lie quiet at last");
            }
        } else if (night && !f.lie.empty() && (f.woke || (torment(f) >= kWakeLeast && tick_ >= wakesAt(f)))) {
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
        return !f.stack && (f.lie.empty() || (!f.woke && torment(f) < kWakeLeast && tick_ - f.last > static_cast<uint32_t>(kOmenTicks)));
    });
}

const Conquest::Field* Conquest::fieldBy(const Stack& s) const {
    if (s.boat || s.field || s.owner == kNeutral || !s.path.empty()) return nullptr;
    const Field* best = nullptr;
    int64_t near = kGraveMm * kGraveMm;
    for (const Field& f : fields_) {
        if (f.stack || (!f.woke && torment(f) < kWakeLeast)) continue;
        if (const int64_t d = sq(int64_t{s.px} - f.x, int64_t{s.py} - f.y); d < near) near = d, best = &f;
    }
    return best;
}

void Conquest::placeGrave(Fallen& d) const {
    static constexpr int32_t kWays[8][2] = {{1000, 0}, {707, 707}, {0, 1000}, {-707, 707}, {-1000, 0}, {-707, -707}, {0, -1000}, {707, -707}};
    const uint32_t first = d.man * 2654435761u >> 16;
    int64_t most = -1;
    for (int32_t out = 1500; out <= 6000; out += 1500)
        for (uint32_t k = 0; k < 8; ++k) {
            const int32_t* way = kWays[(first + k) % 8];
            const int64_t x = d.x + int64_t{way[0]} * out / 1000, y = d.y + int64_t{way[1]} * out / 1000;
            int64_t room = INT64_MAX;  // to the nearest grave; a body may lie at half that
            for (const Mound& m : mounds_) room = std::min(room, sq(m.x - x, m.y - y));
            for (const Field& f : fields_)
                for (const Fallen& o : f.lie) {
                    if (o.man == d.man) continue;
                    room = std::min(room, sq(o.x - x, o.y - y) * 4);
                    if (o.gx || o.gy) room = std::min(room, sq(o.gx - x, o.gy - y));
                }
            if (room <= most) continue;
            most = room;
            d.gx = static_cast<int32_t>(x);
            d.gy = static_cast<int32_t>(y);
            if (room >= int64_t{2300} * 2300) return;
        }
}

bool Conquest::canBury(uint32_t stackId, uint32_t man) const {
    const Stack* s = findStack(stackId);
    if (!s || s->boat || s->field || s->owner == kNeutral) return false;
    constexpr int64_t kReach = int64_t{kGraveReach} * 1000;
    for (const Field& f : fields_)
        if (!f.stack)
            for (const Fallen& d : f.lie)
                if (d.man == man) return !d.lost && sq(int64_t{s->px} - d.x, int64_t{s->py} - d.y) < kReach * kReach;
    return false;
}

// He is in the ground: his body gone from the land, a mound over him.
void Conquest::buried(Field& f, size_t k) {
    const Fallen d = f.lie[k];
    if (d.unit) {
        std::erase_if(corpses_, [&](const auto& c) { return c.second == d.unit; });
        world_->removeUnit(d.unit);
        for (Stack& s : stacks_)
            for (Army& a : s.armies)
                for (Man& m : a.men)
                    if (m.unit == d.unit) m.unit = 0;
    }
    if (world_) world_->gather(d.parts);
    if (mounds_.size() >= kMoundsMost) mounds_.erase(mounds_.begin());
    mounds_.push_back({d.man, d.gx, d.gy, tick_});
    f.lie.erase(f.lie.begin() + static_cast<long>(k));
}

// Men sent to bury the dead walk to them, up to three to a body, dig beside it, lay it in and fill it. Which man goes to
// which grave is worked out afresh each time from where they all are: whoever is nearest, so a man stays at the one he is at.
void Conquest::digGraves(std::vector<Command>& commands) {
    if (fields_.empty()) {
        for (Stack& s : stacks_) s.burying = 0;
        return;
    }
    // Whose diggers have gone, or been sent elsewhere, is nobody's; what was dug stays dug.
    for (Field& f : fields_)
        for (Fallen& d : f.lie)
            if (d.by)
                if (const Stack* s = findStack(d.by); !s || !s->burying || f.stack) d.by = 0;
    const Vec3 origin = region_->origin();
    for (Stack& s : stacks_) {
        if (s.armies.empty() || s.owner == kNeutral || s.boat || s.field) continue;
        if (!s.burying) {
            // (A computer lord's men bury the dead they are standing idle among.)
            const Field* by = sides_[s.owner].human ? nullptr : fieldBy(s);
            if (!by) continue;
            for (Field& f : fields_)
                if (f.id == by->id)
                    for (Fallen& d : f.lie)
                        if (!d.by && !d.lost) d.by = s.id, d.wait = 0, s.burying = f.id;
            if (!s.burying) continue;
        }
        struct Hand {
            const Man* man;
            const Unit* unit;
            bool taken;
        };
        std::vector<Hand> crew, lords;
        bool fighting = false;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) {
                const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr;
                if (!u || !u->alive() || u->routed) continue;
                fighting = fighting || u->engaged || (m.fightTick != 0 && tick_ - m.fightTick < 5 * kTicksPerSecond);
                (a.hero() ? lords : crew).push_back({&m, u, false});
            }
        if (fighting) continue;  // (they take the spades up again after)
        if (crew.empty()) crew = lords;  // (a lord alone digs like anybody)
        size_t left = 0;
        bool foes = false, digging = false;
        std::vector<uint32_t> late;  // those no man has come to in a minute
        std::vector<std::pair<int32_t, int32_t>> open;  // the graves being dug
        const auto watched = [&](int64_t x, int64_t y) {
            return std::any_of(world_->units().begin(), world_->units().end(), [&](const Unit& u) {
                return u.alive() && u.owner != s.owner && !u.routed && sq(mmOf(u.pos.x + origin.x) - x, mmOf(u.pos.y + origin.y) - y) < kBowsMm * kBowsMm;
            });
        };
        const size_t each = std::clamp<size_t>(crew.size(), 1, static_cast<size_t>(kDiggers));
        for (Field& f : fields_) {
            for (size_t k = 0; k < f.lie.size(); ++k) {
                Fallen& d = f.lie[k];
                if (d.by != s.id) continue;
                ++left;
                if (static_cast<size_t>(std::count_if(crew.begin(), crew.end(), [](const Hand& h) { return !h.taken; })) < each) continue;
                if (!d.gx && !d.gy) placeGrave(d);
                const int32_t gx = d.gx, gy = d.gy;
                if (watched(gx, gy)) {
                    d.by = 0, foes = true, --left;
                    continue;
                }
                // (Not two at once side by side: there is no room to swing a spade.)
                if (std::any_of(open.begin(), open.end(), [&](const auto& o) { return sq(int64_t{o.first} - gx, int64_t{o.second} - gy) < int64_t{3400} * 3400; })) continue;
                open.push_back({gx, gy});
                int32_t at = 0;
                for (size_t n = 0; n < each; ++n) {
                    Hand* best = nullptr;
                    int64_t near = INT64_MAX;
                    for (Hand& h : crew)
                        if (!h.taken)
                            if (const int64_t away = sq(int64_t{h.man->ax} - gx, int64_t{h.man->ay} - gy); away < near) near = away, best = &h;
                    best->taken = true;
                    if (near < int64_t{2600} * 2600) {
                        ++at;
                        continue;
                    }
                    // To the grave's edge, on his own side of it.
                    if (best->unit->hasMoveTarget) {
                        const int64_t tx = mmOf(best->unit->moveTarget.x + origin.x), ty = mmOf(best->unit->moveTarget.y + origin.y);
                        if (sq(tx - gx, ty - gy) < int64_t{3000} * 3000) continue;
                    }
                    static constexpr int32_t kStand[3][2] = {{1300, 0}, {-650, 1126}, {-650, -1126}};
                    Command c;
                    c.player = s.owner;
                    c.unit = best->man->unit;
                    c.type = Command::Type::Move;
                    const int32_t* stand = kStand[n % 3];
                    c.target = Vec3{Fixed::fromRatio(gx + stand[0], 1000) - origin.x, Fixed::fromRatio(gy + stand[1], 1000) - origin.y, Fixed::zero()};
                    c.face = Vec3{Fixed::fromRatio(-stand[0], 1300), Fixed::fromRatio(-stand[1], 1300), Fixed::zero()};
                    commands.push_back(c);
                }
                d.dug += at * kThinkTicks;
                d.wait = at ? 0 : d.wait + kThinkTicks;
                digging = digging || at;
                if (d.dug >= kGraveTicks) {
                    const bool own = d.owner == s.owner;
                    buried(f, k--);
                    --left;
                    if (own || sides_[s.owner].human) s.interred = true;
                } else if (d.wait > 60 * kTicksPerSecond) {
                    late.push_back(d.man);
                }
            }
        }
        // While others are being dug he only waits his turn (the men were far off, or drawn to graves nearer them): he goes to the end
        // of the line. With nobody else to dig for, nobody can get to him: he lies in a thicket, or the river.
        for (const uint32_t man : late)
            for (Field& f : fields_) {
                const auto d = std::find_if(f.lie.begin(), f.lie.end(), [&](const Fallen& x) { return x.man == man; });
                if (d == f.lie.end()) continue;
                d->wait = 0;
                if (digging) {
                    std::rotate(d, d + 1, f.lie.end());
                } else {
                    d->by = 0;
                    --left;
                    deed(s.owner, "One of the dead near " + fieldPlace(f) + " lies where nobody can reach");
                }
                break;
            }
        if (foes && sides_[s.owner].human) deed(s.owner, "Foes are too near for our men to bury all the dead");
        if (!left) {
            s.burying = 0;
            if (s.interred) deed(s.owner, "The dead are buried, and their souls are free");
            s.interred = false;
        }
    }
    std::erase_if(fields_, [](const Field& f) { return !f.stack && f.lie.empty(); });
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
        if (const int64_t r = kHuntMm + mmOf(c.radius); c.walled && (sq(mmOf(c.pos.x) - f->x, mmOf(c.pos.y) - f->y) < r * r ||
                                                                   std::any_of(f->lie.begin(), f->lie.end(), [&](const Fallen& d) { return risesAs(d) != UnitType::Undead && sq(mmOf(c.pos.x) - d.x, mmOf(c.pos.y) - d.y) < r * r; }))) towns.push_back(&c);
    std::vector<const Unit*> living;
    for (const Unit& u : world_->units()) {
        if (!u.alive() || u.owner == s.owner || u.inAir()) continue;
        const int64_t x = east(u.pos), y = north(u.pos);
        if (sq(x - f->x, y - f->y) > kHuntMm * kHuntMm &&
            std::none_of(f->lie.begin(), f->lie.end(), [&](const Fallen& d) { return risesAs(d) != UnitType::Undead && sq(x - d.x, y - d.y) < kHuntMm * kHuntMm; })) continue;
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
        h.addU64(f.stack);
        h.addU64((f.woke ? 1u : 0u) | (f.told ? 2u : 0u) | (static_cast<uint32_t>(f.sides) << 2));
        for (const Fallen& d : f.lie) {
            h.addU64(d.man);
            h.addU64(d.owner);
            h.addU64(static_cast<uint64_t>(d.type));
            h.addI64(d.rank);
            h.addI64(d.x);
            h.addI64(d.y);
            if (d.blown || d.lost) h.addU64((d.blown ? 1u : 0u) | (d.lost ? 2u : 0u));
            if (d.by || d.dug) h.addU64(d.by), h.addI64(d.dug), h.addI64(d.wait), h.addI64(d.gx), h.addI64(d.gy);
        }
    }
    for (const Mound& m : mounds_) h.addU64(m.man), h.addI64(m.x), h.addI64(m.y), h.addU64(m.at);
    for (const Stack& s : stacks_)
        if (s.field || s.burying) h.addU64(s.id), h.addU64(s.field), h.addU64(s.burying);
}

}  // namespace illyria::sim
