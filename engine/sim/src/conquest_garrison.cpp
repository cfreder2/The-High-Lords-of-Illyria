// A town's men shot at from out of their reach. A gate's keepers mind only who is at the gate (World::keepGates), and men
// standing meet only whoever comes near their post (Conquest::fightAi): bowmen farther off could shoot a garrison down where it
// stood. Now it answers, as its strength is:
// - Strong enough for the bowmen and whoever guards them, its foot and horse go out at them. They do not chase far, and come home.
// - Its own bowmen, if there are as many of them, come to where they can shoot back.
// - Everybody else gets behind a wall or a house, out of the arrows' way, or out of bowshot where there is neither, and stays
//   there till nobody has shot for a while, or a foe comes on with a blade: that is the ordinary defence of the town again.
// (Men standing in the field: backOff, below.)
// Neutral towns and the computer lords' alike; the player's men are the player's to move. Deterministic: integers and Fixed.
#include <algorithm>
#include <climits>

#include "illyria/sim/conquest.h"

namespace illyria::sim {

namespace {

int64_t sq(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
int64_t mmOf(Fixed v) { return (v.raw * 1000) >> Fixed::kFracBits; }
Fixed fixedMm(int64_t mm) { return Fixed::fromRaw((mm << Fixed::kFracBits) / 1000); }

constexpr uint32_t kLately = 3 * kTicksPerSecond;      // a man hit so lately is under fire
constexpr uint32_t kQuiet = 15 * kTicksPerSecond;      // nobody shot at for so long: it is over
constexpr uint32_t kSallyTicks = 45 * kTicksPerSecond; // out no longer than this
constexpr uint32_t kHomeTicks = 40 * kTicksPerSecond;
constexpr int64_t kGroupMm = 45000;   // the bowmen and whoever stands with them
constexpr int64_t kLeashMm = 170000;  // no farther from the town than this
constexpr int64_t kBladeMm = 30000;   // a foe with a blade so near one of ours is the ordinary fight
constexpr int32_t kGoPct = 120, kStayOutPct = 60, kComeOutPct = 150;  // our strength to theirs: to go out, to stay out, to leave cover for it

bool healer(const Unit& u) { return u.stats.healing.amount > 0; }
bool lord(const Unit& u) { return u.stats.type == static_cast<uint8_t>(UnitType::Hero); }
bool blade(const Unit& u) { return u.stats.melee.damage > 0 && !missileTroop(u.stats) && !healer(u) && !lord(u) && u.stats.gait != Gait::Wheeled; }

}  // namespace

bool Conquest::underFire(Stack& s, std::vector<Command>& commands) {
    using Answer = Stack::Answer;
    if ((s.owner < kNeutral && sides_[s.owner].human) || !holdsTown(s)) {
        s.answer = Answer::None;
        return false;
    }
    if (s.answer == Answer::None) {
        bool hurt = false;
        for (const Army& a : s.armies)
            for (const Man& m : a.men) hurt = hurt || (m.alive() && m.hurtTick != 0 && tick_ - m.hurtTick < kLately);
        if (!hurt) return false;
    }
    World& w = *world_;
    const Vec3 origin = region_->origin();
    const uint32_t now = static_cast<uint32_t>(w.tick());
    std::vector<const Unit*> men;
    const Unit* shooter = nullptr;
    for (const Army& a : s.armies)
        for (const Man& m : a.men) {
            const Unit* u = m.alive() && m.unit ? w.findUnit(m.unit) : nullptr;
            if (!u || !u->alive() || u->routed) continue;
            men.push_back(u);
            if (u->shotTick == 0 || now + 1 - u->shotTick > kLately || u->struckBy == kNoEntity) continue;
            const Unit* by = w.findUnit(u->struckBy);
            if (by && by->alive() && by->owner != s.owner && missileTroop(by->stats) && (!shooter || by->id < shooter->id)) shooter = by;
        }
    if (men.empty()) {
        s.answer = Answer::None;
        return false;
    }
    if (shooter) s.shotX = static_cast<int32_t>(mmOf(shooter->pos.x + origin.x)), s.shotY = static_cast<int32_t>(mmOf(shooter->pos.y + origin.y)), s.shotTick = tick_;
    else if (s.answer == Answer::None) return false;

    // Those who are shooting, and who is with them.
    int32_t ax, ay;
    anchorOf(s.cx, s.cy, ax, ay);
    const auto place = [&](int64_t x, int64_t y) { return Vec3{fixedMm(x) - origin.x, fixedMm(y) - origin.y, Fixed::zero()}; };
    const auto apart = [&](const Vec3& a, const Vec3& b) { return sq(mmOf(a.x - b.x), mmOf(a.y - b.y)); };
    const auto level = [&](Vec3 p) { return p.z = region_->terrain().heightAt(p.x, p.y), p; };
    const Vec3 from = level(place(s.shotX, s.shotY)), home = place(ax, ay);
    std::vector<const Unit*> bows;
    int64_t theirs = 0, ours = 0, theirBows = 0, ourBows = 0;
    bool closing = false;
    for (const Unit& u : w.units()) {
        if (!u.alive() || u.routed || u.owner == s.owner) continue;
        if (blade(u) && apart(u.pos, home) < kLeashMm * kLeashMm)
            for (const Unit* m : men) closing = closing || apart(u.pos, m->pos) < kBladeMm * kBladeMm;
        if (apart(u.pos, from) > kGroupMm * kGroupMm) continue;
        const bool bow = missileTroop(u.stats);
        const int64_t weight = int64_t{weightOf(static_cast<UnitType>(u.stats.type))} * 10 * u.hp / std::max(1, u.stats.maxHp);
        theirs += weight;
        if (bow) bows.push_back(&u), ++theirBows;
    }
    for (const Unit* u : men) {
        if (blade(*u)) ours += int64_t{weightOf(static_cast<UnitType>(u->stats.type))} * 10 * u->hp / std::max(1, u->stats.maxHp);
        ourBows += missileTroop(u->stats);
    }
    if (shooter) {  // (where the nearest of them is: they come and go as they shoot)
        for (const Unit* b : bows)
            if (apart(b->pos, home) < apart(shooter->pos, home)) shooter = b;
        s.shotX = static_cast<int32_t>(mmOf(shooter->pos.x + origin.x)), s.shotY = static_cast<int32_t>(mmOf(shooter->pos.y + origin.y));
    }
    const bool near = apart(from, home) < kLeashMm * kLeashMm;
    const auto turn = [&](Answer to) {
        if (s.answer != to) s.answer = to, s.answerTick = tick_;
    };
    const uint32_t since = tick_ - s.answerTick;
    if (s.answer != Answer::Sally && closing) {
        for (const Unit* u : men) w.shelter(u->id, 0);
        turn(Answer::None);
        return false;
    }
    switch (s.answer) {
        case Answer::None:
        case Answer::Home:
            if (shooter) turn(near && ours * 100 >= theirs * kGoPct && ours > 0 ? Answer::Sally : Answer::Cover);
            break;
        case Answer::Sally:
            if (bows.empty() || since > kSallyTicks || !near) turn(Answer::Home);
            else if (ours * 100 < theirs * kStayOutPct) turn(Answer::Cover);
            break;
        case Answer::Cover:
            if (tick_ - s.shotTick > kQuiet) turn(Answer::Home);
            else if (near && !bows.empty() && ours * 100 >= theirs * kComeOutPct && ours > 0) turn(Answer::Sally);
            break;
    }

    const auto send = [&](const Unit& u, const Vec3& to) {
        if (u.hasMoveTarget && apart(u.moveTarget, to) < 1500 * 1500) return;
        Command c;
        c.player = u.owner;
        c.unit = u.id;
        c.type = Command::Type::Move;
        c.target = to;
        c.force = true;
        commands.push_back(c);
    };
    if (s.answer == Answer::Home) {
        bool back = true;
        int32_t k = 0;
        for (const Unit* u : men) {
            w.shelter(u->id, 0);
            const Vec3 to = home + Vec3{Fixed::fromRatio((k % 5 - 2) * 9, 5), Fixed::fromRatio((k / 5 % 5 - 2) * 9, 5), Fixed::zero()};
            ++k;
            if (apart(u->pos, home) < int64_t{25000} * 25000 || (missileTroop(u->stats) && apart(u->pos, home) < kGroupMm * kGroupMm)) continue;
            back = false;
            send(*u, w.standable(to) ? to : home);
        }
        if (back || since > kHomeTicks) {
            turn(Answer::None);
            station(s);  // (a walled town's go to their stations at its gate)
        }
        return true;
    }
    const bool out = s.answer == Answer::Sally;
    int32_t looks = 6;  // (men looking for cover this time: the rest at the next)
    for (const Unit* u : men) {
        if (u->engaged || u->inAir()) continue;
        if (out && blade(*u)) {
            const Unit* mark = u->targetUnit != kNoEntity ? w.findUnit(u->targetUnit) : nullptr;
            if (mark && mark->alive() && !mark->routed) continue;
            mark = nullptr;
            for (const Unit* b : bows)
                if (!mark || apart(b->pos, u->pos) < apart(mark->pos, u->pos)) mark = b;
            if (!mark) continue;
            w.shelter(u->id, 0);
            Command c;
            c.player = u->owner;
            c.unit = u->id;
            c.type = Command::Type::AttackUnit;
            c.targetUnit = mark->id;
            commands.push_back(c);
            continue;
        }
        if (missileTroop(u->stats) && !healer(*u) && (out || ourBows >= theirBows)) {
            const int64_t reach = mmOf(u->stats.ranged.autoRange), far = mmOf((from - u->pos).flat().length());
            if (far <= reach) continue;  // (shooting back already)
            const Vec3 to = u->pos + (from - u->pos).flat() * (fixedMm(far - reach * 9 / 10) / fixedMm(far));
            if (apart(to, home) < int64_t{70000} * 70000 && w.standable(to)) {
                send(*u, to);
                continue;
            }
        }
        // Into cover. Where he stands, or where he is going, may be it already.
        const Vec3 at = u->hasMoveTarget ? u->moveTarget : u->pos;
        const int64_t reach = shooter ? mmOf(shooter->stats.ranged.autoRange) : 75000;
        const auto safe = [&](const Vec3& p) {
            if (apart(p, from) > (reach + 8000) * (reach + 8000)) return true;
            if (!w.sheltered(p, from)) return false;
            // (From all along their line, not from the nearest of them only.)
            for (size_t k = 0; k < bows.size(); k += std::max<size_t>(1, (bows.size() + 2) / 3))
                if (apart(p, bows[k]->pos) < reach * reach && !w.sheltered(p, bows[k]->pos)) return false;
            return true;
        };
        w.shelter(u->id, 4 * kThinkTicks);
        if (safe(level(at)) || looks == 0) continue;
        --looks;
        const Vec3 away = (u->pos - from).flat();
        const Fixed len = max(Fixed::one(), away.length());
        const Vec3 back = away / len, side{-back.y, back.x, Fixed::zero()};
        bool found = false;
        for (int32_t ring = 1; ring <= 9 && !found; ++ring)
            for (int32_t k = 0; k < 8 && !found; ++k) {
                // (Behind him first, then to his sides, then toward them; no two men looking at quite the same spots.)
                static constexpr int32_t kX[] = {10, 7, 7, 0, 0, -7, -7, -10}, kY[] = {0, 7, -7, 10, -10, 7, -7, 0};
                const int32_t step = ring * 5 + static_cast<int32_t>(u->id % 4);
                const Vec3 p = level(u->pos + back * Fixed::fromRatio(kX[k] * step, 10) + side * Fixed::fromRatio(kY[k] * step, 10));
                if (apart(p, home) > int64_t{65000} * 65000 || !w.standable(p) || isWaterAt(mmOf(p.x + origin.x), mmOf(p.y + origin.y)) || !safe(p)) continue;
                found = true;
                send(*u, p);
            }
        if (found) continue;
        // Nothing to stand behind: out of bowshot, if the ground lets him.
        const Vec3 p = from + back * fixedMm(reach + 12000);
        if (apart(p, home) < int64_t{110000} * 110000 && w.standable(p) && !isWaterAt(mmOf(p.x + origin.x), mmOf(p.y + origin.y))) send(*u, p);
    }
    return true;
}

// A computer lord's men standing in the field, shot at by those they cannot get at (bowmen in a town's towers, or a band too
// strong for them): they go back out of bowshot, or behind something nearer, and do not stand there till they are dead. Men
// enough for the bowmen, who can be reached, go at them instead; bowmen of their own who can shoot back do.
void Conquest::backOff(Stack& s, std::vector<Command>& commands) {
    if (s.owner >= kNeutral || sides_[s.owner].human || s.boat || s.garrison || s.field || s.wild != Stack::Wild::None || s.commanded || !s.path.empty() || holdsTown(s)) return;
    World& w = *world_;
    const Vec3 origin = region_->origin();
    const uint32_t now = static_cast<uint32_t>(w.tick());
    const auto apart = [&](const Vec3& a, const Vec3& b) { return sq(mmOf(a.x - b.x), mmOf(a.y - b.y)); };
    const auto weight = [](const Unit& u) { return int64_t{weightOf(static_cast<UnitType>(u.stats.type))} * 10 * u.hp / std::max(1, u.stats.maxHp); };
    std::vector<const Unit*> men;
    const Unit* shooter = nullptr;
    int64_t ours = 0, theirs = 0;
    for (const Army& a : s.armies)
        for (const Man& m : a.men) {
            const Unit* u = m.alive() && m.unit ? w.findUnit(m.unit) : nullptr;
            if (!u || !u->alive() || u->routed) continue;
            men.push_back(u);
            if (u->stats.melee.damage > 0 && !missileTroop(u->stats) && !healer(*u)) ours += weight(*u);
            if (u->shotTick == 0 || now + 1 - u->shotTick > kLately || u->struckBy == kNoEntity) continue;
            const Unit* by = w.findUnit(u->struckBy);
            if (by && by->alive() && by->owner != s.owner && missileTroop(by->stats) && (!shooter || by->id < shooter->id)) shooter = by;
        }
    if (!shooter) return;
    for (const Unit& u : w.units())
        if (u.alive() && !u.routed && u.owner == shooter->owner && apart(u.pos, shooter->pos) < kGroupMm * kGroupMm) theirs += weight(u);
    // Up a tower, on a wall, or among a town's works: not to be got at by a few men with swords.
    bool reachable = shooter->perch < 0 && shooter->pos.z - region_->terrain().heightAt(shooter->pos.x, shooter->pos.y) < Fixed::fromInt(2);
    for (size_t i = 0; i < cities_.size() && reachable; ++i) {
        int32_t ax, ay;
        anchorOf(cities_[i].cx, cities_[i].cy, ax, ay);
        const int64_t r = mmOf(continent_.cities()[i].radius) + 25000;
        reachable = cities_[i].owner == s.owner || sq(mmOf(shooter->pos.x + origin.x) - ax, mmOf(shooter->pos.y + origin.y) - ay) > r * r;
    }
    const bool attack = reachable && ours * 100 >= theirs * kGoPct;
    const Vec3 from = shooter->pos;
    const int64_t reach = mmOf(max(shooter->stats.ranged.autoRange, shooter->stats.ranged.maxRange)) + 6000;
    const auto dry = [&](const Vec3& p) { return w.standable(p) && !isWaterAt(mmOf(p.x + origin.x), mmOf(p.y + origin.y)); };
    for (const Unit* u : men) {
        if (u->engaged || u->inAir()) continue;
        if (missileTroop(u->stats) && !healer(*u) && apart(u->pos, from) < sq(mmOf(u->stats.ranged.autoRange), 0)) continue;  // (shooting back)
        Command c;
        c.player = u->owner;
        c.unit = u->id;
        if (attack && blade(*u)) {
            if (u->targetUnit != kNoEntity) continue;
            c.type = Command::Type::AttackUnit;
            c.targetUnit = shooter->id;
            commands.push_back(c);
            continue;
        }
        if (apart(u->pos, from) > reach * reach) continue;
        w.shelter(u->id, 4 * kThinkTicks);
        // (On his way out already.)
        if (u->hasMoveTarget && (apart(u->moveTarget, from) > reach * reach || w.sheltered(u->moveTarget, from))) continue;
        const Vec3 off = (u->pos - from).flat();
        const Vec3 back = off / max(Fixed::one(), off.length()), side{-back.y, back.x, Fixed::zero()};
        // Straight back out of it, or aslant if the ground bars that.
        for (const int32_t slant : {0, 4, -4, 8, -8, 14, -14}) {
            Vec3 way = back + side * Fixed::fromRatio(slant, 10);
            way = way / way.length();
            Vec3 p = u->pos;
            const Fixed step = Fixed::fromInt(4);
            for (int32_t k = 0; k < 40 && apart(p, from) <= (reach + 4000) * (reach + 4000); ++k) {
                p += way * step;
                p.z = region_->terrain().heightAt(p.x, p.y);
                if (k >= 1 && dry(p) && w.sheltered(p, from)) break;
            }
            if (!dry(p)) continue;
            c.type = Command::Type::Move;
            c.target = p;
            c.force = true;
            commands.push_back(c);
            break;
        }
    }
}

}  // namespace illyria::sim
