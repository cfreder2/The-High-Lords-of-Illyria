// How a battle ends (docs/GAME_DESIGN.md §4.5.1). After each step of the world: a host whose every squad is broken or
// under a fifth of its strength, or that is worn to a third and outnumbered, quits the field (sim::RoutRule: it runs
// for its edge, the other side's horse and light foot ride it down (pursue), and the battle is called when the pursuit
// is over or the runners have got away); in a siege the defenders lay down their arms when the flag goes up. The moment the outcome
// is known is kept (decidedTick_), the clock slows over the last blow and stops (Battle::advance), and the results
// sheet is read from the squads as they then stand (result()).
//
// A match (mode.h) ends by its mode's own rules and a Conquest's fight is the end of nothing (its beaten stacks march
// off: Conquest::quitFields, with this same squadSpent); neither comes here.
#include <algorithm>

#include "illyria/game/battle.h"

namespace illyria::game {

namespace {

std::string nameOf(const Squad& q) { return q.name.empty() ? std::string(sim::unitTypeName(q.type)) : q.name; }

}  // namespace

void Battle::stayOn() {
    stays_ = true;
    world_->forsake(kEnemy);  // (the dark is purged, and what it held up falls)
    for (size_t g = 0; g < world_->gates().size(); ++g) world_->setGateGarrisoned(g, false);
    // Where the road leaves the field for the next place: along the land's own road from here, clear of the town and its walls. (The
    // pass is a ground of its own: the way the enemy came.)
    const V3 o = origin();
    walkCentre_ = walkTown_ ? toV3(walkTown_->pos) - o : V3{kWorldSize / 2, kWorldSize / 2, 0};
    const float far = walkTown_ ? static_cast<float>(walkTown_->radius.toDouble()) * 1.25f + 45 : 130.0f;
    walkOn_ = foeCame_;
    if (wayOn_)
        for (const sim::Vec3& p : walk_.back().points) {
            const V3 at = toV3(p);
            if (at.x < 30 || at.y < 30 || at.x > kWorldSize - 30 || at.y > kWorldSize - 30) break;
            walkOn_ = {at.x, at.y, 0};
            if (std::hypot(at.x - walkCentre_.x, at.y - walkCentre_.y) > far) break;
        }
    // (Some already there, riding the beaten down: the road is longer.)
    V3 way = walkOn_ - walkCentre_;
    way.z = 0;
    way = way * (1 / std::max(1.0f, way.length()));
    for (int k = 0; k < 4 && goneOn(); ++k) walkOn_ = walkOn_ + way * 60;
    walkOn_.x = std::clamp(walkOn_.x, 20.0f, kWorldSize - 20), walkOn_.y = std::clamp(walkOn_.y, 20.0f, kWorldSize - 20);
    walkOn_.z = heightAt(walkOn_.x, walkOn_.y);
}

bool Battle::goneOn() const {
    V3 way = walkOn_ - walkCentre_;
    way.z = 0;
    const float far = way.length();
    way = way * (1 / std::max(1.0f, far));
    int men = 0, gone = 0;
    for (const sim::Unit& u : world_->units()) {
        if (u.owner != kPlayer || !u.alive()) continue;
        ++men;
        const V3 d = toV3(u.pos) - walkCentre_;
        const float on = d.x * way.x + d.y * way.y, aside = std::fabs(d.y * way.x - d.x * way.y);
        gone += (on > far - 25 && aside < 120) || std::hypot(d.x - way.x * far, d.y - way.y * far) < 40;
    }
    return men > 0 && gone * 2 >= men;
}

void Battle::judge() {
    if (conquest_) return;
    if (stays_) {
        if (!marched_ && world_->tick() % 10 == 0) marched_ = goneOn();
        return;
    }
    if (stepFinale()) {
        if (!decided() && outcome() != 0) decidedTick_ = world_->tick();
        return;
    }
    if (capture_.taken()) {
        world_->breakSide(capture_.attacker() == kPlayer ? kEnemy : kPlayer);  // the flag is up: they lay down their arms
    } else if (scenario_ != Scenario::Mode) {  // (an empty field is a test's or a match's: it is fought to the last man)
        if (hosts_.size() != squads_.size()) {
            hosts_.clear();
            // (Its strength is what it brought to this field: a squad carried in at seven of twelve is whole at seven.)
            for (const Squad& q : squads_) hosts_.push_back({q.owner, q.members, static_cast<int32_t>(q.members.size())});
        }
        rout_.step(*world_, hosts_);
        pursue();
        // The lull and the limit: a battle nobody is fighting is called against the side whose work it was to come on.
        if (rout_.quitter() == sim::RoutRule::kNobody && ending_ == Ending::None && !brokeOff_ && !decided()) {
            // The gap that counts as closing: the besiegers' from the town's heart, else one host's from the other.
            sim::Vec3 sum[2];
            int32_t n[2] = {0, 0};
            for (const sim::Unit& u : world_->units()) {
                if (!sim::standsGround(u) || u.owner > kEnemy || u.stats.ranged.kind == sim::ProjectileKind::Stone) continue;
                sum[u.owner] = sum[u.owner] + u.pos;
                ++n[u.owner];
            }
            int32_t gap = sim::LullRule::kNoGap;
            const bool siege = capture_.active() && !capture_.neutral();
            if (siege && n[capture_.attacker()] > 0) gap = static_cast<int32_t>((sum[capture_.attacker()] / sim::Fixed::fromInt(n[capture_.attacker()]) - capture_.at()).flat().length().floorToInt());
            else if (!siege && n[0] > 0 && n[1] > 0) gap = static_cast<int32_t>((sum[0] / sim::Fixed::fromInt(n[0]) - sum[1] / sim::Fixed::fromInt(n[1])).flat().length().floorToInt());
            // Poised: the besiegers have a door of the ring they must take down, and their host stands within kStrikeM
            // of it (forming up to go in: the lull's quiet does not run while they do, for two minutes at most).
            bool poised = false;
            if (siege && n[capture_.attacker()] > 0 && capture_.stage() < capture_.stages().size()) {
                const sim::Vec3 host = sum[capture_.attacker()] / sim::Fixed::fromInt(n[capture_.attacker()]);
                const int ring = capture_.stages()[capture_.stage()].ring;
                const auto& gates = world_->region()->gates();
                for (size_t g = 0; g < gates.size() && g < world_->gates().size() && !poised; ++g)
                    poised = gates[g].ring == ring && world_->gates()[g].broken() &&
                             ((gates[g].a + gates[g].b) / sim::Fixed::fromInt(2) - host).flat().length() <= sim::Fixed::fromInt(kStrikeM);
            }
            const int32_t flag = capture_.active() ? capture_.progress() + CapturePoint::kFull * static_cast<int32_t>(capture_.stage()) : 0;
            // (A town's flag: only higher than it has ever been. Sinking is nobody's work, and a flag that goes up a
            // little and comes down again, over and over, is no storm. The isle's: any hand on it.)
            // (And a man of the side that would be called off striking or shooting one of the other's is fighting, whether he
            // kills or not: the owner, 2027-01-02, "it says no fighting, I'm literally hitting them with my archers".)
            bool blows = false;
            sim::PlayerId idle = kEnemy;
            if (lullVerdict(idle) != Ending::None)
                for (const sim::Unit& u : world_->units()) {
                    if (blows || u.owner == idle || u.owner > kEnemy || u.struckBy == sim::kNoEntity || u.struckTick + 10 < world_->tick()) continue;
                    const sim::Unit* by = world_->findUnit(u.struckBy);
                    blows = by != nullptr && by->owner == idle;
                }
            lull_.step(*world_, blows || (capture_.neutral() ? flag != lastFlag_ : flag > bestFlag_), gap, poised);
            lastFlag_ = flag;
            bestFlag_ = std::max(bestFlag_, flag);
            if (lull_.called(world_->tick()) && !mayWait()) callBattle();
        }
    }
    if (world_->tick() % 5 == 0) {
        everBroke_.resize(squads_.size(), 0);
        for (size_t i = 0; i < squads_.size(); ++i) {
            const int alive = aliveCount(squads_[i]);
            if (alive > 0 && standing(squads_[i]).broken * 2 >= alive) everBroke_[i] = 1;
        }
    }
    if (!decided() && outcome() != 0) decidedTick_ = world_->tick();
}

Battle::Ending Battle::lullVerdict(sim::PlayerId& loser) const {
    // A siege: the besiegers' work is to come on, and they have not: the walls are held.
    if (capture_.active() && !capture_.neutral()) {
        loser = capture_.attacker();
        return Ending::SiegeOff;
    }
    // A flag on the isle's pole decides for the host that raised it.
    if (capture_.active() && capture_.progress() > 0) {
        loser = capture_.attacker() == kPlayer ? kEnemy : kPlayer;
        return Ending::Flag;
    }
    // The open field (and a bare pole): the host with fewer men standing quits it; alike, the one that has lost more;
    // alike again, the second seat's.
    int32_t standing[2] = {0, 0}, fallen[2] = {0, 0};
    for (const sim::Unit& u : world_->units()) {
        if (u.owner > kEnemy || u.stats.ranged.kind == sim::ProjectileKind::Stone) continue;
        standing[u.owner] += sim::standsGround(u);
        fallen[u.owner] += u.present() && !u.alive();
    }
    loser = standing[kPlayer] != standing[kEnemy] ? (standing[kPlayer] < standing[kEnemy] ? kPlayer : kEnemy) : fallen[kPlayer] > fallen[kEnemy] ? kPlayer : kEnemy;
    return Ending::Field;
}

// On the Long Walk the player's army stands until it is told something, and its battles keep clocks of their own: for taking
// his time he is not counted out (the owner, 2027-01-02: "I was just fiddling around and I lost the long walk?"). The limit stands.
bool Battle::mayWait() const {
    if (!longWalk_ || world_->tick() + sim::LullRule::kLimitCountTicks >= sim::LullRule::kLimitTicks) return false;
    sim::PlayerId loser = kEnemy;
    lullVerdict(loser);
    return loser == kPlayer;
}

void Battle::callBattle() {
    sim::PlayerId loser = kEnemy;
    ending_ = lullVerdict(loser);
    endingByLimit_ = world_->tick() >= sim::LullRule::kLimitTicks;
    switch (ending_) {
        case Ending::SiegeOff:
            if (loser == kEnemy && besiegers_ > 0) brokeOff_ = true;  // (they march off: aiBreakOff)
            else {
                calledOff_ = true;
                // (Light losses: he withdraws. Of the men his host brought to this field.)
                int32_t brought = 0, lost = 0;
                for (const sim::Unit& u : world_->units()) {
                    if (u.owner != loser || !u.present() || u.stats.ranged.kind == sim::ProjectileKind::Stone) continue;
                    ++brought;
                    lost += !u.alive();
                }
                withdrew_ = lost * kWithdrawShare < brought;
            }
            break;
        case Ending::Flag: capture_.award(); break;  // (the other side lays down its arms: judge, next step)
        case Ending::Field: rout_.quit(*world_, loser); break;
        case Ending::None: break;
    }
}

std::string Battle::endingLine() const {
    if (finale_.emptied) return "";
    const uint32_t now = world_->tick();
    if (conquest_ || mode_ || ending_ != Ending::None || brokeOff_ || rout_.quitter() != sim::RoutRule::kNobody || outcome() != 0 || lull_.ticksLeft(now) == 0 || mayWait()) return "";
    const int left = static_cast<int>((lull_.ticksLeft(now) + sim::kTicksPerSecond - 1) / sim::kTicksPerSecond);
    const std::string in = " in " + std::to_string(left / 60) + ":" + (left % 60 < 10 ? "0" : "") + std::to_string(left % 60);
    sim::PlayerId loser = kEnemy;
    const Ending how = lullVerdict(loser);
    const bool mine = loser == local_;
    const std::string why = lull_.limit(now) ? "Time is up. " : "No fighting. ";
    switch (how) {
        case Ending::SiegeOff: return why + (mine ? "Your siege ends" : "Attackers withdraw") + in;
        case Ending::Flag: return why + (mine ? "Their flag wins" : "Your flag wins") + in;
        case Ending::Field: return why + (mine ? "Your host quits" : "Their host quits") + in;
        case Ending::None: break;
    }
    return "";
}

std::string Battle::endingResult() const {
    const std::string why = endingByLimit_ ? "Time ran out. " : "The fighting stopped. ";
    switch (ending_) {
        case Ending::SiegeOff: return why + (withdrew_ ? "You withdraw. The walls are held." : calledOff_ ? "Your siege is called off." : "The besiegers withdraw.");
        case Ending::Flag: return why + (capture_.attacker() == local_ ? "Your flag is on the isle." : "Their flag is on the isle.");
        case Ending::Field: return why + (rout_.quitter() == local_ ? "Your host quit the field." : "The enemy quit the field.");
        case Ending::None: break;
    }
    return "";
}

void Battle::pursue() {
    // The rout (docs/GAME_DESIGN.md 4.5.1): while the beaten host runs for its edge, the horse and the light foot of
    // the other side ride it down, each man after the runner nearest him, as an order through the one command list.
    // The player's own go only when they stand idle and are not told to hold: an order of his is never overridden.
    const sim::PlayerId beaten = rout_.quitter();
    if (beaten == sim::RoutRule::kNobody || outcome() != 0 || (world_->tick() - rout_.quitTick()) % kPursueLookTicks != 0) return;
    for (size_t i = 0; i < squads_.size(); ++i) {
        const Squad& q = squads_[i];
        if (q.owner == beaten || q.garrison || !pursues(q.type)) continue;
        if (q.owner == kEnemy && aiLetsGo()) continue;
        if (q.owner == local_) {
            const SquadState st = squadState(q);
            if (!st.idle || st.hold) continue;
        }
        for (sim::EntityId id : q.members) {
            const sim::Unit& u = world_->units()[id - 1];
            if (!u.alive() || u.routed) continue;
            if (const sim::Unit* cur = world_->findUnit(u.targetUnit); cur && cur->alive()) continue;
            const sim::Unit* best = nullptr;
            sim::Fixed bestD;
            for (const sim::Unit& f : world_->units()) {
                if (f.owner != beaten || !f.alive() || f.inAir()) continue;
                const sim::Fixed d = (f.pos - u.pos).flat().lengthSq();
                if (!best || d < bestD) best = &f, bestD = d;
            }
            if (!best) return;
            sim::Command c{q.owner, id, sim::Command::Type::AttackUnit, best->pos};
            c.targetUnit = best->id;
            pending_.push_back(c);
        }
    }
}

bool Battle::pursues(sim::UnitType type) {
    switch (type) {
        case sim::UnitType::LightCavalry:
        case sim::UnitType::HeavyCavalry:
        case sim::UnitType::WolfRiders:
        case sim::UnitType::LightInfantry:
        case sim::UnitType::Warrior:
        case sim::UnitType::Berserker: return true;
        default: return false;
    }
}

int Battle::pursuitSeconds() const {
    if (rout_.quitter() == sim::RoutRule::kNobody || outcome() != 0) return 0;
    const uint32_t end = rout_.quitTick() + sim::RoutRule::kPursuitTicks;
    return end > world_->tick() ? static_cast<int>((end - world_->tick() + sim::kTicksPerSecond - 1) / sim::kTicksPerSecond) : 0;
}

Battle::Result Battle::result() const {
    Result r;
    r.outcome = outcome();
    r.how = capture_.taken() ? Result::How::Flag : rout_.called(*world_) || calledOff_ || brokeOff_ ? Result::How::Rout : Result::How::Wiped;
    r.seconds = static_cast<int>((decided() ? decidedTick_ : world_->tick()) / sim::kTicksPerSecond);
    int bestKills = 0;
    std::vector<std::string> foeFallen;
    for (size_t i = 0; i < squads_.size(); ++i) {
        const Squad& q = squads_[i];
        const int alive = aliveCount(q), total = static_cast<int>(q.members.size());  // (what it brought to this battle)
        const bool ours = q.owner == local_;
        if (q.type == sim::UnitType::Hero && alive == 0) (ours ? r.fallen : foeFallen).push_back(nameOf(q));
        if (!ours) {
            r.killed += total - alive;
            continue;
        }
        r.lost += total - alive;
        for (sim::EntityId id : q.members)
            if (const sim::Unit* u = world_->findUnit(id); few_ && u && !u->alive() && q.type != sim::UnitType::Hero) r.men.push_back(manName(id));
        // This battle's kills (a march's men bring their past ones: Battle::startKills_; a Conquest's army says its own).
        int kills = standing(q).kills;
        if (!q.told)
            for (sim::EntityId id : q.members)
                if (id >= 1 && id <= startKills_.size()) kills -= startKills_[id - 1];
        kills = std::max(0, kills);
        int promoted = 0;
        for (sim::EntityId id : q.members) {
            const sim::Unit* u = world_->findUnit(id);
            promoted += u && u->alive() && id <= startRank_.size() && u->rank > startRank_[id - 1];
        }
        r.promoted += promoted;
        r.rows.push_back({nameOf(q), alive, total, kills, i < everBroke_.size() && everBroke_[i] != 0, q.type == sim::UnitType::Hero ? standing(q).level : standing(q).rank, promoted, q.type == sim::UnitType::Hero});
        if (kills > bestKills) {
            bestKills = kills;
            r.best = nameOf(q);
        }
    }
    r.fallen.insert(r.fallen.end(), foeFallen.begin(), foeFallen.end());
    // The Killed column adds up: the dead no squad is credited with (blasts and fire with no hand behind them, the foe's own
    // missiles, men gone with a quitting host) are a row of their own (`total` 0: no squad).
    int credited = 0;
    for (const Result::Row& row : r.rows) credited += row.kills;
    if (r.killed > credited) r.rows.push_back({"Others (fled the field, blasts, fire)", 0, 0, r.killed - credited, false});
    if (r.outcome == 2) r.advice = defeatAdvice(r);
    return r;
}

std::string Battle::defeatAdvice(const Result& r) const {
    // What cost him most, in the order of the blows it told on, two at most; and with none to speak of, what decided it.
    constexpr int kTold = 6;  // blows before a thing is worth saying
    int brought = 0;
    for (const Result::Row& row : r.rows) brought += row.total;
    if (r.how == Result::How::Flag && capture_.neutral() && r.lost * 5 < brought)
        return "Their flag went up unopposed. Send foot to the isle before it reaches the top.";
    struct Ill {
        int blows;
        const char* say;
    };
    Ill all[] = {{ills_.water, "Your men were caught in the water, where they hit weaker and are hit harder. Hold the bank and let the enemy wade."},
                 {ills_.flank, "Your men were hit from the side and behind. Keep a squad back to guard the flanks."},
                 {ills_.mud, "Your men fought in the mud, which slows them. Go round it."},
                 {ills_.uphill, "Your men fought uphill. Take the high ground first, or make the enemy climb."}};
    std::stable_sort(std::begin(all), std::end(all), [](const Ill& a, const Ill& b) { return a.blows > b.blows; });
    std::string out;
    int said = 0;
    for (const Ill& i : all)
        if (i.blows >= kTold && i.blows * 3 >= all[0].blows && said++ < 2) out += (out.empty() ? "" : " ") + std::string(i.say);
    if (!out.empty()) return out;
    if (scenario_ == Scenario::Siege || scenario_ == Scenario::Capital)
        return capture_.attacker() == local_ ? "Break a gate with catapults, and shoot the men off the walls, before the foot go in." : "Keep the foot behind the gate and the archers on the walls.";
    return "They met you with more men where it mattered. Send your squads in together, and keep the archers behind them.";
}

}  // namespace illyria::game
