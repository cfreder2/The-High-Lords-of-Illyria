// The first battle's steps (first_battle.h). The plan is the one that wins the Ford (docs/BALANCE.md): the foot on their own
// bank, so that whoever comes must wade; the bows behind them, in reach of the isle; and only when the isle is thinned, over
// the water to the pole.
#include "illyria/game/first_battle.h"

#include <algorithm>

namespace illyria::game {

namespace {

using sim::UnitType;

// From the pole: the line on the bank, the bows behind it on the berm.
constexpr float kLineM = 32.0f, kBowsM = 50.0f;
// A squad sent this near the mark is where it was asked; at the pole, near enough to raise the flag.
constexpr float kNear = 26.0f, kAtPole = 14.0f;
// The bows are done when they have thinned the men on the isle to this many; or the foe's flag is this far up (percent), or
// nobody has come for this long.
constexpr int kIsleCame = 4, kIsleThin = 3, kFlagUpPct = 50;
constexpr uint32_t kNobodyCame = 75 * sim::kTicksPerSecond;
// The landing: this many of the line's squads on their way. With nobody at the pole for this long, it is to be made again.
constexpr int kToIsle = 2;
constexpr uint32_t kLost = 4 * sim::kTicksPerSecond;

bool foot(UnitType t) { return t == UnitType::HeavyInfantry || t == UnitType::Pikemen || t == UnitType::Warrior; }

float flat(const V3& a, const V3& b) { return V3{a.x - b.x, a.y - b.y, 0}.length(); }

int foesAtPole(const Battle& b) {
    const V3 pole = toV3(b.capturePoint().at());
    const auto& all = b.world().units();
    return static_cast<int>(std::count_if(all.begin(), all.end(), [&](const sim::Unit& u) { return u.alive() && !u.routed && u.owner != b.localSide() && flat(toV3(u.pos), pole) <= kAtPole; }));
}

}  // namespace

SkirmishSetup FirstBattle::setup() {
    SkirmishSetup s;
    s.few = true;
    const auto squad = [](const char* name, UnitType type, int men, int comesAt = 0) {
        CarriedSquad c;
        c.name = name, c.type = type, c.full = men, c.comesAt = comesAt;
        c.men.resize(static_cast<size_t>(men));
        return c;
    };
    s.roster = {squad("Warriors", UnitType::Warrior, 6), squad("Pikemen", UnitType::Pikemen, 4), squad("Archers", UnitType::Archers, 5),
                squad("Heavy Cavalry", UnitType::HeavyCavalry, 3), squad("Healer", UnitType::Journeyman, 1), squad("The Lord", UnitType::Hero, 1)};
    // Three waves on foot over the isle, a few bows behind them, and riders by a bridge.
    s.foeRoster = {squad("First Wave", UnitType::LightInfantry, 8), squad("Bowmen", UnitType::Archers, 3), squad("Second Wave", UnitType::LightInfantry, 7, 60),
                   squad("Wolf Riders", UnitType::WolfRiders, 4, 90), squad("Third Wave", UnitType::LightInfantry, 8, 130)};
    s.easy = true;
    return s;
}

std::vector<int> FirstBattle::squads(const Battle& b) const {
    std::vector<int> out;
    if (step_ == Step::Begin || step_ == Step::Shoot || step_ == Step::Count) return out;
    for (size_t i = 0; i < b.squads().size(); ++i) {
        const Squad& q = b.squads()[i];
        if (q.owner != b.localSide() || b.aliveCount(q) == 0) continue;
        const bool wanted = step_ == Step::Bows ? q.type == UnitType::Archers : step_ == Step::Hold ? q.type == UnitType::HeavyCavalry : foot(q.type);
        if (wanted) out.push_back(static_cast<int>(i));
    }
    return out;
}

bool FirstBattle::mark(const Battle& b, V3& at) const {
    at = toV3(b.capturePoint().at());
    switch (step_) {
        case Step::Line: at.x -= kLineM; return true;
        case Step::Bows: at.x -= kBowsM; return true;
        case Step::Isle: return true;
        default: return false;
    }
}

bool FirstBattle::done(const Battle& b) const {
    const std::vector<int> about = squads(b);
    const auto sent = [&](float near) {
        V3 at;
        mark(b, at);
        return static_cast<int>(std::count_if(about.begin(), about.end(), [&](int i) { return flat(b.headedFor(b.squads()[static_cast<size_t>(i)]), at) <= near; }));
    };
    switch (step_) {
        case Step::Pick: {
            const std::vector<sim::EntityId> picked = b.selectedAlive();
            return std::all_of(about.begin(), about.end(), [&](int i) {
                const Squad& q = b.squads()[static_cast<size_t>(i)];
                return std::any_of(q.members.begin(), q.members.end(), [&](sim::EntityId id) { return std::find(picked.begin(), picked.end(), id) != picked.end(); });
            });
        }
        case Step::Line:
        case Step::Bows: return sent(kNear) == static_cast<int>(about.size());
        case Step::Begin: return !b.deploying();
        case Step::Shoot: {
            const CapturePoint& pole = b.capturePoint();
            if (pole.attacker() != b.localSide() && pole.progress() >= CapturePoint::kFull / 100 * kFlagUpPct) return true;
            return seen_ >= kIsleCame ? foesAtPole(b) <= kIsleThin : b.world().tick() - since_ >= kNobodyCame;
        }
        case Step::Isle: return sent(kAtPole) >= std::min<int>(kToIsle, static_cast<int>(about.size()));
        case Step::Hold:
        case Step::Count: return false;
    }
    return false;
}

bool FirstBattle::update(const Battle& b) {
    bool moved = false;
    if (step_ == Step::Shoot) seen_ = std::max(seen_, foesAtPole(b));
    // Begun early, or by his own plan: the steps before the battle are behind him.
    if (!b.deploying() && step_ < Step::Begin) step_ = Step::Begin;
    while (step_ < Step::Hold && done(b)) {
        step_ = static_cast<Step>(static_cast<int>(step_) + 1);
        since_ = b.world().tick();
        moved = true;
    }
    // His men on the isle are dead or gone from it: the rest are to go.
    if (step_ == Step::Hold) {
        const V3 pole = toV3(b.capturePoint().at());
        const bool held = std::any_of(b.squads().begin(), b.squads().end(), [&](const Squad& q) {
            return q.owner == b.localSide() && b.aliveCount(q) > 0 && b.standing(q).broken < b.aliveCount(q) && flat(b.headedFor(q), pole) <= kAtPole;
        });
        if (held) since_ = b.world().tick();
        else if (b.world().tick() - since_ >= kLost) {
            step_ = Step::Isle;
            since_ = b.world().tick();
            moved = true;
        }
    }
    return moved;
}

std::string FirstBattle::text() const {
    switch (step_) {
        case Step::Pick: return "This is your line. Click one glowing card, then hold Shift and click the other.";
        case Step::Line: return "Right-click the gold flag. On the bank they fight on dry ground, and the enemy must wade.";
        case Step::Bows: return "Now your archers. Right-click the gold flag behind your line.";
        case Step::Begin: return "Your line is set. Press Enter to begin.";
        case Step::Shoot: return "Wait. The enemy comes in waves, and your archers can reach the isle. Let them shoot.";
        case Step::Isle: return "Now take the isle, all together. Select the glowing cards and right-click the flagpole.";
        case Step::Hold: return "Hold the isle until your flag is up. Send cavalry at any who cross a bridge. To pull hurt men out, hold Alt and right-click.";
        case Step::Count: break;
    }
    return "";
}

}  // namespace illyria::game
