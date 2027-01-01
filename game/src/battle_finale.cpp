// The end of the Long Walk (docs/GAME_DESIGN.md §4.5.3, the owner, 2027-01-01). The girl is held in the heart of Briarwick and
// freed with the town. Her brother is held in the keep of Grathmaw, and taking the keep is not the end of it: the Darkness leaves
// its men, who fall where they stand; the girl runs to him; and where the two join hands the frost that was put in them comes out,
// a demon as tall as a house. Bring it down and the twins are themselves again, and that is the end of the walk.
//
// What is fought is the world's (a unit of the other side's, with its own strength) and every step is counted in the world's
// ticks. The children are only shown: nobody can touch them, and nothing in the world knows of them.
#include <algorithm>
#include <cmath>

#include "illyria/game/battle.h"

namespace illyria::game {

namespace {
constexpr uint32_t kSecond = static_cast<uint32_t>(sim::kTicksPerSecond);
constexpr uint32_t kLook = kSecond * 3 / 2;   // they see each other
constexpr uint32_t kMeet = kSecond * 11 / 2;  // she has reached him, at the latest
constexpr uint32_t kRise = kSecond * 8;       // the demon
constexpr uint32_t kBurstEvery = kSecond * 7;   // its bursts of cold
constexpr uint32_t kGather = kSecond * 7 / 4;   // the warning of one
constexpr uint32_t kHome = kSecond * 6;       // from its fall until the battle is called
constexpr float kFound = 22;                  // metres from the boy: he is found
constexpr float kApart = 0.34f;               // metres from the middle to each, hand in hand
}  // namespace

V3 Battle::heart() const {
    // (The keep's yard is a narrow place between high walls: once it has fallen the boy is out in the wide court before it, where the
    // two meet and where the thing is fought.)
    const V3 pole = toV3(capture_.stages().empty() ? capture_.at() : finale_.emptied ? capture_.stages().front().at : capture_.stages().back().at);
    return finale_.emptied ? V3{pole.x + 7.0f, pole.y - 5.0f, 0} : V3{pole.x + 1.7f, pole.y - 1.2f, 0};
}

bool Battle::stepFinale() {
    if (captive_ != Captive::Boy || !capture_.active()) return false;
    Finale& f = finale_;
    const uint32_t now = world_->tick();
    if (!f.begun) {
        bool mine = false, theirs = false;
        for (const sim::Unit& u : world_->units())
            if (u.alive()) (u.owner == kPlayer ? mine : theirs) = true;
        // The keep is taken; or its men are dead, or have given the field up before anybody came to the keep. Then it stands empty,
        // its doors down, and the boy is still to be found.
        const bool taken = capture_.taken() && capture_.attacker() == kPlayer, quit = rout_.called(*world_) && rout_.quitter() == kEnemy;
        if (!f.emptied) {
            if (!mine || (theirs && !taken && !quit)) return false;
            f.emptied = std::max(1u, now);
            world_->forsake(kEnemy);
            for (size_t g = 0; g < world_->gates().size(); ++g) world_->setGateHp(g, 0), world_->setGateGarrisoned(g, false);  // (else its keepers' rule posts the demon behind the doors)
            if (!taken) announce("The castle has fallen silent. Go in to the boy", true);
        }
        bool near = taken;
        for (const sim::Unit& u : world_->units()) {
            if (near) break;
            const V3 p = toV3(u.pos);
            near = u.owner == kPlayer && u.alive() && std::hypot(p.x - heart().x, p.y - heart().y) < kFound;
        }
        if (!near) return true;
        f.begun = std::max(1u, now);
        // She comes from among the men who have taken the place: from whoever stands nearest a dozen metres off.
        const V3 at = heart();
        f.girlFrom = {at.x + 9, at.y, 0};
        float best = 7;
        for (const sim::Unit& u : world_->units()) {
            if (u.owner != kPlayer || !u.alive()) continue;
            const V3 p = toV3(u.pos);
            const float off = std::fabs(std::hypot(p.x - at.x, p.y - at.y) - 12);
            if (off < best) best = off, f.girlFrom = {p.x, p.y, 0};
        }
        announce("The girl runs to her brother", true);
    }
    if (!f.demon && now >= f.begun + kRise) {
        const V3 at = heart();
        sim::UnitStats s = fielded(kEnemy, sim::UnitType::Demons, false);
        s.maxHp = s.maxHp * (easyWalk_ ? kFrostHpPct * 2 / 3 : kFrostHpPct) / 100;
        s.melee.damage = s.melee.damage * kFrostBlowPct / 100;
        s.radius = s.radius * sim::Fixed::fromRatio(13, 10);
        s.height = s.height * sim::Fixed::fromRatio(14, 10);
        s.mass = s.mass * sim::Fixed::fromInt(2);
        s.bleeds = false;  // (ice)
        Squad q{"The Frost Demon", kEnemy, sim::UnitType::Demons, {}};
        q.formation = defaultFormation(sim::UnitType::Demons);
        V3 face{f.girlFrom.x - at.x, f.girlFrom.y - at.y, 0};
        q.facing = face.normalized();
        f.demon = world_->spawnUnit(kEnemy, toSim(at), toSim(q.facing), s);
        world_->setSquad(f.demon, static_cast<uint32_t>(squads_.size()) + 1, simFormation(q.formation));
        q.members.push_back(f.demon);
        if (squadOfUnit_.size() < f.demon) squadOfUnit_.resize(f.demon, -1);
        squadOfUnit_[f.demon - 1] = static_cast<int>(squads_.size());
        squads_.push_back(std::move(q));
        growUnits();
        world_->shove(toSim(at), sim::Fixed::fromInt(12), sim::Fixed::fromInt(8), f.demon);
        f.risen = now;
        announce("A frost demon rises where they stood", true);
    }
    if (f.demon && !f.freed) {
        const sim::Unit& d = world_->units()[f.demon - 1];
        if (!d.alive()) {
            f.freed = now;
            f.freedAt = toV3(d.pos);
            snowBurst(f.freedAt + V3{0, 0, 1.0f}, 5), snowBurst(f.freedAt + V3{0, 0, 2.2f}, 8);
            announce("The twins are free", true);
        } else {
            // The cold it throws off: the ground whitens about it for a breath, and then it bursts. Not with nobody near it.
            const uint32_t since = (now - f.risen) % kBurstEvery;
            // It goes after whoever is left, wherever he is: nobody waits it out.
            if ((now - f.risen) % (2 * kSecond) == kSecond) {
                // (Nearest first. But if four seconds and more go by with it about one spot and at grips with nobody, he whom it
                // wants is on a wall, or in a door too narrow for it with a pike longer than its arm: that place is let be for a while.)
                const auto about = [](const sim::Vec3& l, const sim::Vec3& r, int32_t metres) { return (l - r).flat().length() < sim::Fixed::fromInt(metres); };
                std::vector<std::pair<sim::Fixed, sim::EntityId>> prey, barred;
                f.pass = about(d.pos, f.stoodAt, 8) && !d.engaged ? f.pass + 1 : 0;
                if (f.pass == 0) f.stoodAt = d.pos;
                if (f.pass >= 3 && f.hunted) f.barredAt = world_->units()[f.hunted - 1].pos, f.barredUntil = now + 20 * kSecond, f.pass = 0;
                for (const sim::Unit& u : world_->units())
                    if (u.owner == kPlayer && u.alive()) (now < f.barredUntil && about(u.pos, f.barredAt, 6) ? barred : prey).push_back({(u.pos - d.pos).flat().length(), u.id});
                if (prey.empty()) prey = std::move(barred);
                std::sort(prey.begin(), prey.end(), [](const auto& l, const auto& r) { return l.first != r.first ? l.first < r.first : l.second < r.second; });
                if (!prey.empty() && !d.engaged) {
                    sim::Command c;
                    c.player = kEnemy, c.unit = f.demon, c.type = sim::Command::Type::AttackUnit, c.targetUnit = f.hunted = prey.front().second;
                    pending_.push_back(c);
                }
            }
            if (since == kBurstEvery - kGather) {
                int near = 0;
                for (const sim::Unit& u : world_->units()) near += u.owner == kPlayer && u.alive() && (u.pos - d.pos).flat().length() < sim::Fixed::fromInt(kBurstM);
                f.gathering = near >= 3 ? now : 0;
            }
            if (f.gathering && now == f.gathering + kGather) world_->frostBurst(f.demon, sim::Fixed::fromInt(kBurstM), kBurstHarm), f.burst = now, f.gathering = 0, snowBurst(toV3(d.pos), static_cast<float>(kBurstM));
        }
    }
    return true;
}

// Cold let go all at once: a ring of snow flung low over the ground as far as `reach`, and splinters of ice out of it.
void Battle::snowBurst(const V3& at, float reach) {
    const auto rnd = [&] {  // (looks only: never the world's own numbers)
        fxSeed_ = fxSeed_ * 1664525u + 1013904223u;
        return static_cast<float>(fxSeed_ >> 8) / 16777216.0f;
    };
    for (int i = 0; i < 46; ++i) {
        const float a = (static_cast<float>(i) + rnd()) * 6.2832f / 46.0f, speed = reach * (0.7f + 0.5f * rnd());
        const V3 way{std::cos(a), std::sin(a), 0};
        emit(Particle::Kind::Steam, at + way * 0.8f + V3{0, 0, 0.3f + 0.5f * rnd()}, way * speed + V3{0, 0, 0.3f + 0.6f * rnd()}, 0.8f + 0.5f * rnd(), 0.35f + 0.4f * rnd());
    }
    for (int i = 0; i < 40; ++i) {
        const float a = rnd() * 6.2832f, out = reach * (0.5f + 0.8f * rnd());
        emit(Particle::Kind::Spray, at + V3{0, 0, 0.5f}, V3{std::cos(a) * out, std::sin(a) * out, 2.5f + rnd() * 4.0f}, 1.0f, 0.04f + 0.05f * rnd());
    }
}

void Battle::testFinale() {
    if (finale_.risen) return world_->forsake(kEnemy);  // (again: the demon falls)
    if (captive_ != Captive::Boy || finale_.emptied) return;
    finale_.emptied = std::max(1u, world_->tick());
    world_->forsake(kEnemy);
    for (size_t g = 0; g < world_->gates().size(); ++g) world_->setGateHp(g, 0), world_->setGateGarrisoned(g, false);  // (else its keepers' rule posts the demon behind the doors)
    finale_.begun = finale_.emptied;
    finale_.girlFrom = heart() + V3{11, 3, 0};
}

int Battle::finaleOutcome() const {
    if (finale_.freed) return world_->tick() >= finale_.freed + kHome ? 1 : 0;
    for (const sim::Unit& u : world_->units())
        if (u.owner == kPlayer && u.alive()) return 0;
    return 2;
}

float Battle::frostReach() const {
    if (!finale_.risen || finale_.freed) return 0;
    const float now = static_cast<float>(world_->tick()) + alpha();
    const float rest = 3.5f;
    if (finale_.gathering) return rest + (static_cast<float>(kBurstM) - rest) * std::min(1.0f, (now - static_cast<float>(finale_.gathering)) / static_cast<float>(kGather));
    if (finale_.burst) return rest + (static_cast<float>(kBurstM) - rest) * std::max(0.0f, 1 - (now - static_cast<float>(finale_.burst)) / static_cast<float>(2 * kSecond));
    return rest;
}

int Battle::frostDemonPct() const {
    if (!finale_.demon || finale_.freed) return 0;
    const sim::Unit& d = world_->units()[finale_.demon - 1];
    return std::max(1, d.hp * 100 / std::max(1, d.stats.maxHp));
}

std::string Battle::finaleLine() const {
    return finale_.freed ? "The twins are free" : !finale_.begun ? "Find the boy in the courtyard" : finale_.demon ? "Bring down the frost demon" : "The twins are together";
}

std::vector<Battle::Child> Battle::children() const {
    std::vector<Child> out;
    if (captive_ == Captive::None || !capture_.active()) return out;
    const float now = static_cast<float>(world_->tick()) + alpha();
    const auto put = [&](bool boy, V3 at, float yaw, Child::Doing doing, float since) {
        at.z = floorAt({at.x, at.y, heightAt(at.x, at.y)});
        out.push_back({boy, at, yaw, doing, since / static_cast<float>(kSecond)});
    };
    const V3 at = heart();
    if (captive_ == Captive::Girl) {
        const bool won = decided() && outcome() == 1;
        return put(false, at, 0.6f, won ? Child::Doing::Glad : Child::Doing::Huddled, won ? now - static_cast<float>(decidedTick_) : now), out;
    }
    const Finale& f = finale_;
    if (!f.begun) return put(true, at, 0.6f, Child::Doing::Huddled, now), out;
    if (f.freed) {
        // Side by side where it fell, a little toward whoever brought it down.
        const float since = now - static_cast<float>(f.freed);
        if (since < static_cast<float>(kSecond)) return out;  // (the cold goes up first)
        V3 to{1, 0, 0};
        float best = 1e9f;
        for (const sim::Unit& u : world_->units()) {
            if (u.owner != kPlayer || !u.alive()) continue;
            const V3 d{static_cast<float>(u.pos.x.toDouble()) - f.freedAt.x, static_cast<float>(u.pos.y.toDouble()) - f.freedAt.y, 0};
            if (const float l = d.length(); l > 0.5f && l < best) best = l, to = d * (1 / l);
        }
        if (!freedFacing_) freedTo_ = to, freedFacing_ = true;
        const V3 mid = f.freedAt, side{-freedTo_.y, freedTo_.x, 0};
        const float yaw = std::atan2(freedTo_.y, freedTo_.x);
        for (const bool boy : {true, false})
            put(boy, mid + side * (boy ? kApart + 0.1f : -kApart - 0.1f), yaw, since < 2.5f * kSecond ? Child::Doing::Stand : Child::Doing::Glad, since - (boy ? 0.0f : 9.0f));
        return out;
    }
    if (f.risen) return out;
    const float since = now - static_cast<float>(f.begun);
    const V3 way = (V3{f.girlFrom.x, f.girlFrom.y, 0} - at), to = way.normalized();
    const float yaw = std::atan2(to.y, to.x), from = way.length();
    const float t = std::clamp((since - static_cast<float>(kLook)) / static_cast<float>(kMeet - kLook), 0.0f, 1.0f);
    const bool met = t >= 1;
    // He comes out of the keep, she from among the men.
    const V3 keep = capture_.stages().empty() ? at : toV3(capture_.stages().back().at);
    V3 off = V3{keep.x - at.x, keep.y - at.y, 0}.normalized() * 7.0f;
    const float u = std::min(1.0f, t * 1.15f);
    const V3 his = at - to * kApart + off * (1 - u);
    put(true, his, u < 1 && t > 0 ? std::atan2(-off.y, -off.x) : yaw, t > 0 && u < 1 ? Child::Doing::Run : Child::Doing::Stand, since);
    put(false, at + to * (kApart + (from - kApart) * (1 - t)), yaw + 3.14159f, t > 0 && !met ? Child::Doing::Run : Child::Doing::Stand, since);
    return out;
}

}  // namespace illyria::game
