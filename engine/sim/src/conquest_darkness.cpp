// The Darkness (docs/STORY.md XIII). A town no lord holds is the Dark Lich's: living men stand its watch, with neither pain
// nor fear left in them (World::shakeMorale passes them by), under the black sun. Two things are here.
//
// The watch (watchTown). While a lord's men are anywhere about, the town's walk its rounds: a village's levy in file about it,
// in a walled town those with no station at its gate, inside the walls. A village's men who see a foe go for him, and as
// soldiers: weaker than he is, they first form on the best ground on his side of the town, shields and points before and bows
// behind, and stand there while he comes; once he is upon them or shoots at them, or has kept them waiting, or if they are the
// stronger, they go in together, no three blades on one man while another has none, and do not stop till it is over. They do not run, and they do not hide. (A walled town's men have their walls,
// which are better ground than any: World::keepGates, and Conquest::underFire when they are shot at.)
//
// The frost (blessStep). Such a town is frozen, and stays so when its garrison is dead and another banner flies there, until a
// priest or a hero of its lord has stood a while in peace at its heart and blessed it. Its well is ice until then.
//
// What is kept of the watch is Stack::answer, as for a garrison shot at (it is saved): Cover while a village's stand in their
// line, since answerTick, and Sally once they have gone in. The rest is read afresh off the men and the clock at each think.
#include <algorithm>
#include <map>

#include "illyria/sim/conquest.h"

namespace illyria::sim {

namespace {

using T = UnitType;

int64_t sq(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }
Fixed fixedMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }

constexpr int64_t kAboutMm = 500000;  // nobody's men so near: nobody to see the rounds walked
constexpr int64_t kSightMm = 110000;  // a foe so near the town is gone for
constexpr int64_t kUponMm = 32000;    // so near them, they do not wait
constexpr int64_t kLandingMm = 80000;  // of a pier's foot: a band by its ship is let be, till it shoots
constexpr int64_t kBandMm = 45000;    // the foes who count as one with the nearest
constexpr int32_t kGoPct = 115;       // our strength to theirs, to go in at once
constexpr uint32_t kStandTicks = 14 * kTicksPerSecond;  // in their line, for him to come
constexpr uint32_t kShotLately = 4 * kTicksPerSecond;
constexpr uint32_t kLegTicks = 13 * kTicksPerSecond;  // of the rounds, from one corner to the next
constexpr int32_t kCorners = 12;

// The compass in sixteen, in thousandths.
constexpr int32_t kX[16] = {1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383, 0, 383, 707, 924};
constexpr int32_t kY[16] = {0, 383, 707, 924, 1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383};
// And the corners of the rounds, in twelve.
constexpr int32_t kCx[12] = {1000, 866, 500, 0, -500, -866, -1000, -866, -500, 0, 500, 866};
constexpr int32_t kCy[12] = {0, 500, 866, 1000, 866, 500, 0, -500, -866, -1000, -866, -500};

bool bow(const Unit& u) { return missileTroop(u.stats); }

}  // namespace

bool Conquest::darkened(uint8_t owner, UnitType t) {
    // (Of the beasts, those that keep its towns and its ruins. What guards a temple, unicorns and the like, it has no hold on;
    // a bear is a bear; the hyena-folk are making a living. One that comes over to a lord is its own self again.)
    return owner >= kNeutral && (t == T::LightInfantry || t == T::HeavyInfantry || t == T::Pikemen || t == T::Archers || t == T::WolfRiders || t == T::Spiders || t == T::Minotaurs || t == T::Giants);
}

bool Conquest::watchTown(Stack& s, std::vector<Command>& commands) {
    if (!s.garrison || s.owner != kNeutral) return false;
    // Its own town, wherever they have gone after somebody: kept as a wild thing's lair is, from the first look at them there.
    int32_t town = cityAt(s.cx, s.cy);
    if (s.wx != 0 || s.wy != 0) town = cityAt(s.wx / 1000 / kCell, s.wy / 1000 / kCell);
    if (town < 0) {  // (a save from before this was kept, and he is out: the nearest)
        int64_t best = INT64_MAX;
        for (size_t i = 0; i < cities_.size(); ++i) {
            const Vec3& at = continent_.cities()[i].pos;
            if (const int64_t d = sq(mmOf(at.x) - s.px, mmOf(at.y) - s.py); cities_[i].owner == kNeutral && d < best) best = d, town = static_cast<int32_t>(i);
        }
        if (town < 0) return false;
        s.wx = s.wy = 0;
    }
    if (s.wx == 0 && s.wy == 0) s.wx = (cities_[static_cast<size_t>(town)].cx * 2 + 1) * kCell * 500, s.wy = (cities_[static_cast<size_t>(town)].cy * 2 + 1) * kCell * 500;
    if (town < 0 || cities_[static_cast<size_t>(town)].owner != kNeutral) return false;
    const Continent::City& city = continent_.cities()[static_cast<size_t>(town)];
    const World& w = *world_;
    const Vec3 origin = region_->origin(), home = (city.pos - origin).flat();
    const int64_t hx = mmOf(city.pos.x), hy = mmOf(city.pos.y);
    bool about = sq(s.px - hx, s.py - hy) > int64_t{60000} * 60000;  // (gone out: home again, whoever sees)
    for (const Stack& o : stacks_)
        about = about || (o.owner < kNeutral && !o.boat && !o.armies.empty() && sq(o.px - hx, o.py - hy) < kAboutMm * kAboutMm);
    using Answer = Stack::Answer;
    if (!about) return false;
    const auto turn = [&](Answer to) {
        if (s.answer != to) s.answer = to, s.answerTick = tick_;
    };

    const auto apart = [](const Vec3& a, const Vec3& b) { return sq(mmOf(a.x - b.x), mmOf(a.y - b.y)); };
    const auto ground = [&](const Vec3& p) {
        const Ground g = region_->groundAt(p.x, p.y);
        return w.standable(p) && g != Ground::DeepWater && !isWaterAt(mmOf(p.x + origin.x), mmOf(p.y + origin.y));
    };
    const auto send = [&](const Unit& u, const Vec3& to, Fixed pace, const Vec3& face) {
        if (u.hasMoveTarget ? apart(u.moveTarget, to) < 1500 * 1500 : apart(u.pos, to) < 1500 * 1500) return;
        Command c;
        c.player = s.owner;
        c.unit = u.id;
        c.type = Command::Type::Move;
        c.target = to;
        c.speed = pace;
        c.face = face;
        commands.push_back(c);
    };
    // The rounds: in file, one pace and a half behind another, corner to corner.
    const auto rounds = [&](const std::vector<const Unit*>& file, int64_t radius) {
        const uint32_t leg = (tick_ / kLegTicks + static_cast<uint32_t>(town) * 5) % kCorners;
        const Vec3 along{Fixed::fromRatio(-kCy[leg], 1000), Fixed::fromRatio(kCx[leg], 1000), Fixed::zero()};
        const Vec3 out{Fixed::fromRatio(kCx[leg], 1000), Fixed::fromRatio(kCy[leg], 1000), Fixed::zero()};
        const Fixed pace = Fixed::fromRatio(static_cast<int64_t>(radius) * 524 * kTicksPerSecond / kLegTicks, 1000000) + Fixed::fromRatio(1, 5);
        int32_t k = 0;
        for (const Unit* u : file) {
            const int32_t row = k / 2, side = k % 2;
            ++k;
            // (A house or a pond in the way: that corner is cut, or gone round.)
            for (const int64_t in : {int64_t{0}, int64_t{5000}, int64_t{-5000}, int64_t{10000}, int64_t{15000}}) {
                const Vec3 to = home + out * fixedMm(radius - in - side * 1500) - along * fixedMm(row * 1700);
                if (!ground(to)) continue;
                send(*u, to, apart(u->pos, home) > sq(radius + 20000, 0) ? Fixed::zero() : pace, Vec3{});  // (far out: home at a march)
                break;
            }
        }
    };

    if (city.walled) {
        // Those past the companies its gate and its horseshoe want (the fourth on).
        std::vector<const Unit*> file;
        for (size_t a = 3; a < s.armies.size(); ++a)
            for (const Man& m : s.armies[a].men) {
                const Unit* u = m.alive() && m.unit ? w.findUnit(m.unit) : nullptr;
                if (u && u->alive() && !u->engaged && u->targetUnit == kNoEntity && u->foe == kNoEntity && !bow(*u)) file.push_back(u);
            }
        for (const Stack& o : stacks_)  // (anybody near: every man to the walls)
            if (o.owner < kNeutral && !o.boat && !o.armies.empty() && sq(o.px - hx, o.py - hy) < sq(mmOf(city.radius) + 130000, 0)) return false;
        rounds(file, mmOf(city.radius) * 45 / 100);
        return false;
    }

    std::vector<const Unit*> men;
    int64_t mx = 0, my = 0;
    bool shot = false, met = false;
    for (const Army& a : s.armies)
        for (const Man& m : a.men) {
            const Unit* u = m.alive() && m.unit ? w.findUnit(m.unit) : nullptr;
            if (!u || !u->alive()) continue;
            men.push_back(u);
            mx += mmOf(u->pos.x), my += mmOf(u->pos.y);
            shot = shot || (m.hurtTick != 0 && tick_ - m.hurtTick < kShotLately);
            met = met || u->engaged || u->foe != kNoEntity;
        }
    if (men.empty()) return false;
    const int64_t n = static_cast<int64_t>(men.size());
    const Vec3 middle{fixedMm(mx / n), fixedMm(my / n), Fixed::zero()};

    const auto byItsShip = [&](const Unit& u) {
        const int64_t x = mmOf(u.pos.x + origin.x), y = mmOf(u.pos.y + origin.y);
        return std::any_of(ports_.begin(), ports_.end(), [&](const Port& p) { return sq(x - p.x, y - p.y) < kLandingMm * kLandingMm; });
    };
    std::vector<const Unit*> foes;
    const Unit* nearest = nullptr;
    for (const Unit& u : w.units()) {
        if (!u.alive() || u.owner == s.owner || u.fleeing() || u.inAir() || apart(u.pos, home) > kSightMm * kSightMm || byItsShip(u)) continue;
        foes.push_back(&u);
        if (!nearest || apart(u.pos, middle) < apart(nearest->pos, middle)) nearest = &u;
    }
    if (!nearest) {
        // Shot at from beyond where they would go: at him all the same.
        for (const Unit* u : men)
            if (const Unit* by = shot && u->struckBy != kNoEntity ? w.findUnit(u->struckBy) : nullptr; by && by->alive() && by->owner != s.owner && !by->inAir()) foes.push_back(by), nearest = by;
        if (!nearest) {
            turn(Answer::None);
            rounds(men, std::clamp<int64_t>(mmOf(city.radius) * 60 / 100, 16000, 34000));
            return true;
        }
    }

    const auto strength = [&](const Unit& u) { return int64_t{weightOf(static_cast<T>(u.stats.type))} * 10 * u.hp / std::max(1, u.stats.maxHp); };
    int64_t ours = 0, theirs = 0;
    for (const Unit* u : men) ours += strength(*u);
    for (const Unit* f : foes)
        if (apart(f->pos, nearest->pos) < kBandMm * kBandMm) theirs += strength(*f);

    if (s.answer == Answer::Sally || (s.answer == Answer::Cover && tick_ - s.answerTick > kStandTicks) || shot || met || apart(nearest->pos, middle) < kUponMm * kUponMm || ours * 100 >= theirs * kGoPct) {
        turn(Answer::Sally);
        std::map<EntityId, int32_t> on;
        for (const Unit* u : men)
            if (u->targetUnit != kNoEntity) ++on[u->targetUnit];
        for (const Unit* u : men) {
            if (u->engaged || u->foe != kNoEntity) continue;
            if (const Unit* t = u->targetUnit != kNoEntity ? w.findUnit(u->targetUnit) : nullptr; t && t->alive() && !t->fleeing()) continue;
            const Unit* mark = nullptr;
            int64_t best = INT64_MAX;
            for (const Unit* f : foes) {
                int64_t d = apart(f->pos, u->pos);
                if (on[f->id] >= 2) d = d * 4 + 400000000;  // (twice as far, and twenty metres: another first)
                if (d < best) best = d, mark = f;
            }
            if (bow(*u)) {
                const int64_t reach = mmOf(u->stats.ranged.autoRange) * 9 / 10;
                const Vec3 d = (mark->pos - u->pos).flat();
                const int64_t far = mmOf(d.length());
                if (far > reach) send(*u, u->pos + d * (fixedMm(far - reach) / fixedMm(far)), Fixed::zero(), Vec3{});
                continue;
            }
            ++on[mark->id];
            Command c;
            c.player = s.owner;
            c.unit = u->id;
            c.type = Command::Type::AttackUnit;
            c.targetUnit = mark->id;
            c.run = true;
            commands.push_back(c);
        }
        return true;
    }

    turn(Answer::Cover);
    // The ground: about the town on the foe's side, the highest there is, and not far to go for.
    int32_t toward = 0;
    int64_t most = INT64_MIN;
    const int64_t fx = mmOf(nearest->pos.x - home.x), fy = mmOf(nearest->pos.y - home.y);
    for (int32_t k = 0; k < 16; ++k)
        if (const int64_t along = fx * kX[k] + fy * kY[k]; along > most) most = along, toward = k;
    Vec3 stand = home;
    int64_t worth = INT64_MIN;
    for (int32_t turn = -3; turn <= 3; ++turn)
        for (const int32_t out : {8, 16, 24}) {
            const int32_t k = (toward + turn + 16) % 16;
            const Vec3 p = home + Vec3{Fixed::fromRatio(kX[k] * out, 1000), Fixed::fromRatio(kY[k] * out, 1000), Fixed::zero()};
            if (!ground(p)) continue;
            // (A metre of height is worth six of walking; the straight way toward him is worth a little.)
            const int64_t v = mmOf(region_->terrain().heightAt(p.x, p.y)) * 6 - std::abs(turn) * 1500;
            if (v > worth) worth = v, stand = p;
        }
    const Vec3 face{Fixed::fromRatio(kX[toward], 1000), Fixed::fromRatio(kY[toward], 1000), Fixed::zero()}, across{-face.y, face.x, Fixed::zero()};
    // Points before shields before bows, and in the world's order.
    std::stable_sort(men.begin(), men.end(), [](const Unit* a, const Unit* b) { return bow(*a) < bow(*b); });
    int32_t blades = 0;
    for (const Unit* u : men) blades += !bow(*u);
    const int32_t wide = std::max(4, (blades + 1) / 2);
    int32_t k = 0, b = 0;
    for (const Unit* u : men) {
        const bool shoots = bow(*u);
        int32_t& i = shoots ? b : k;
        const int32_t file = i % wide, rank = i / wide;
        ++i;
        const Vec3 to = stand + across * fixedMm(int64_t{2 * file - wide + 1} * (shoots ? 1000 : 750)) - face * fixedMm((shoots ? 7000 : 0) + rank * 1500);
        send(*u, ground(to) ? to : stand, Fixed::zero(), face);
    }
    return true;
}

void Conquest::blessStep() {
    if (!world_) return;
    const Vec3 origin = region_->origin();
    for (size_t i = 0; i < cities_.size(); ++i) {
        CityState& c = cities_[i];
        if (!c.frozen || c.owner == kNeutral) {
            c.blessing = 0;
            continue;
        }
        const Continent::City& town = continent_.cities()[i];
        Vec3 heart = town.pos;
        continent_.wellOf(i, heart);
        // (A computer lord's does it from wherever in the town he stands.)
        const int64_t reach = sides_[c.owner].human ? kHeartMm : mmOf(town.radius);
        bool priest = false;
        for (const Stack& s : stacks_) {
            if (s.owner != c.owner || s.boat || sq(s.px - mmOf(town.pos.x), s.py - mmOf(town.pos.y)) > int64_t{250000} * 250000) continue;
            for (const Army& a : s.armies) {
                if (!canBless(a.type)) continue;
                for (const Man& m : a.men) {
                    const Unit* u = m.alive() && m.unit ? world_->findUnit(m.unit) : nullptr;
                    if (!u || !u->alive() || u->routed || u->engaged || u->foe != kNoEntity || u->hasMoveTarget) continue;
                    const Vec3 at = u->pos + origin;
                    priest = priest || sq(mmOf(at.x - heart.x), mmOf(at.y - heart.y)) <= reach * reach;
                }
            }
        }
        c.blessing = priest ? c.blessing + kTicksPerSecond : 0;
        if (c.blessing < kBlessTicks) continue;
        c.frozen = false;
        c.blessing = 0;
        c.thawed = std::max(1u, tick_);
        deed(c.owner, town.name + " is blessed: the dark frost breaks, and its well runs");
    }
}

bool Conquest::canBless(UnitType t) { return t == T::Journeyman || t == T::Hero; }

}  // namespace illyria::sim
