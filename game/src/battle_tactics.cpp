// Tactics told and commanded (the world's rules: engine/sim/src/world_tactics.cpp). What position does to men is told by
// the men, who shout it (voice.cpp), never by words over the field. Here: the stance of the selection (Hold, or support),
// the squads standing idle and the key that steps through them, the white flag of a broken squad with its rally
// countdown, and the lord's Rally, which the computer's lords call by the same command. One path for a Skirmish and a
// Conquest: all of it reads the squads and the world the Battle presents.
#include <algorithm>

#include "illyria/game/battle.h"

namespace illyria::game {

namespace {

// The computer's lord calls the Rally with this many broken men in earshot.
constexpr int kAiRallyMen = 3;

}  // namespace

void Battle::collectTactics() {
    // (Counted for the end of the battle's advice: what the ground cost the viewer's men.)
    using K = sim::TacticEvent::Kind;
    for (const sim::TacticEvent& e : world_->tactics()) {
        if (e.owner != local_) continue;
        ills_.water += e.kind == K::Ford || e.kind == K::Volley;
        ills_.flank += e.kind == K::Flanked || e.kind == K::Rear || e.kind == K::Broken;
        ills_.mud += e.kind == K::Mire;
        ills_.uphill += e.kind == K::Uphill;
    }
}

bool Battle::selectionHolds() const {
    const std::vector<sim::EntityId> alive = selectedAlive();
    return !alive.empty() && std::all_of(alive.begin(), alive.end(), [&](sim::EntityId id) { return world_->units()[id - 1].hold; });
}

void Battle::holdSelected() {
    // Hold, or (already holding) back to support.
    const bool hold = !selectionHolds();
    const std::vector<sim::EntityId> alive = selectedAlive();
    if (alive.empty()) return;
    for (sim::EntityId id : alive) {
        sim::Command c{local_, id, sim::Command::Type::SetStance, {}};
        c.hold = hold;
        pending_.push_back(c);
    }
    sfx_.ui(Sound::Toggle);
    // The three stances, in what each does when a foe comes (a held line stands to be struck; a posted one goes out to
    // meet him and can be drawn; men with no order go wherever friends are fighting).
    bool posted = false;
    for (sim::EntityId id : alive) posted = posted || world_->units()[id - 1].posted;
    say(hold ? "Hold: they stand fast and strike only what reaches them"
             : posted ? "Posted: they go out 20 m to meet a foe, help the squad beside them, and come back"
                      : "Support: they go to the help of friends fighting within 40 m");
}

int Battle::squadOfNumber(uint32_t number) const {
    if (number == 0) return -1;
    if (conquest_) return squadOfArmy(number);
    return number <= squads_.size() ? static_cast<int>(number) - 1 : -1;
}

void Battle::collectCalls() {
    const uint32_t now = world_->tick();
    std::erase_if(calls_, [&](const Call& c) { return now - c.tick > sim::World::kCallShownTicks; });
    for (const sim::HelpCall& c : world_->helpCalls()) {
        if (c.owner != local_) {
            // Another side's: nothing of it is shown or told (it would give away men the viewer may not see). The computer
            // answers its own with the same march the world gives a free squad.
            aiAnswer(c);
            continue;
        }
        const int q = squadOfNumber(c.squad), a = squadOfNumber(c.answer);
        if (q < 0) continue;
        calls_.push_back({now, toV3(c.pos), q, a, c.caller, c.why});
    }
}

void Battle::aiAnswer(const sim::HelpCall& call) {
    // Only a side the computer plays here (a skirmish's foe; a Conquest's lords are theirs to run: conquestAi).
    if (conquest_ || call.owner != kEnemy || aiSkill_ == AiSkill::Easy) return;
    const sim::Unit* caller = world_->findUnit(call.caller);
    if (caller == nullptr) return;
    const auto send = [&](const Squad& s) {
        for (sim::EntityId id : s.members) {
            if (!world_->units()[id - 1].alive()) continue;
            sim::Command c{call.owner, id, sim::Command::Type::Answer, {}};
            c.targetUnit = call.caller;
            pending_.push_back(c);
        }
    };
    // A squad of its horse that the world has already sent goes by the flank: that ride is a commander's (Command::Answer).
    if (call.answer != 0) {
        const int a = squadOfNumber(call.answer);
        if (a >= 0 && sim::unitStats(squads_[static_cast<size_t>(a)].type).mounted) send(squads_[static_cast<size_t>(a)]);
        return;
    }
    // The nearest squad that can help, chosen as the player's full stop key chooses (answerSquad): horse count nearer
    // (they take the flank), and none is sent from beyond 140 m.
    const int best = answerSquad(call.owner, squadOfNumber(call.squad), toV3(call.pos), call.caller, call.why, true);
    if (best < 0) return;
    send(squads_[static_cast<size_t>(best)]);
    squads_[static_cast<size_t>(best)].hasGoal = false;
    if (aiAnswering_.size() < squads_.size()) aiAnswering_.resize(squads_.size(), 0);
    aiAnswering_[static_cast<size_t>(best)] = world_->tick() + 20 * sim::kTicksPerSecond;
}

bool Battle::aiFormation(size_t squad) {
    if (squad >= squads_.size() || aiSkill_ == AiSkill::Easy) return false;
    Squad& s = squads_[squad];
    if (s.type == sim::UnitType::Hero || roleOf(s.type) == Role::Siege) return false;
    const sim::UnitStats stats = sim::unitStats(s.type);
    const V3 c = squadCentre(s, false);
    const uint32_t now = world_->tick();
    std::vector<sim::EntityId> alive;
    int shot = 0, fighting = 0;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        alive.push_back(id);
        shot += u.shotTick != 0 && now + 1 - u.shotTick <= 4 * sim::kTicksPerSecond;
        fighting += u.engaged || u.foe != sim::kNoEntity;
    }
    if (alive.size() < 4) return false;
    if (aiRing(squad, alive, c, fighting > 0)) return true;
    // Horse coming at foot that has no pikes' answer: the square. Arrows falling on men with nobody at their throats: loose.
    bool horse = false;
    if (!stats.mounted && roleOf(s.type) == Role::Melee)
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner == s.owner || !u.stats.mounted || u.routed) continue;
            const V3 p = toV3(u.pos);
            if (!sees(u.owner, p.x, p.y) || world_->concealed(u, s.owner)) continue;
            if ((p - c).length() < 45.0f && u.foe == sim::kNoEntity) horse = true;
        }
    // Under arrows with nobody at their throats: men with a real shield keep their ranks closed (locked shields catch the
    // arrows: World::shieldWall, three in ten or better); bucklers, pikes and the rest open out, and close again when a blade
    // is within a charge of them (loose order loses the melee).
    const bool wall = !stats.mounted && stats.shield.blockChance >= sim::Fixed::fromRatio(3, 10);
    bool bladeNear = false;
    if (!wall && shot > 0)
        for (const sim::Unit& u : world_->units()) {
            if (!u.alive() || u.owner == s.owner || u.routed || u.inAir() || u.stats.melee.damage <= 0 || sim::missileTroop(u.stats)) continue;
            if ((toV3(u.pos) - c).length() < 30.0f && !world_->concealed(u, s.owner)) {
                bladeNear = true;
                break;
            }
        }
    Formation want = defaultFormation(s.type);
    if (horse && fighting == 0) want = Formation::Box;
    else if (!wall && !bladeNear && shot * 4 >= static_cast<int>(alive.size()) && fighting == 0) want = Formation::Loose;
    else if (!stats.mounted && roleOf(s.type) == Role::Melee && alive.size() >= 8 && fighting == 0 && !s.garrison && aiHornsServe(s, c, alive.size())) want = Formation::Crescent;
    if (want == s.formation) return false;
    s.formation = want;
    tellFormation(s.owner, alive, want);
    return false;
}

bool Battle::aiHornsServe(const Squad& s, const V3& c, size_t men) const {
    // The crescent: going in at foot in a wedge or scattered, or at a body well under its own numbers, with nobody else of
    // his about (a plain line wraps its horns). Read of the foes on foot within 60 m; horse near is the square's.
    size_t foes = 0, open = 0;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner == s.owner || u.routed || u.inAir() || world_->concealed(u, s.owner)) continue;
        if ((toV3(u.pos) - c).length() > 60.0f) continue;
        if (u.stats.mounted) return false;
        ++foes;
        open += u.formation == sim::FormationKind::Wedge || (u.formation == sim::FormationKind::Loose && !sim::missileTroop(u.stats));
    }
    return foes >= 3 && (open * 4 >= foes * 3 ? foes * 2 <= men * 3 : foes * 5 <= men * 3);
}

bool Battle::aiRing(size_t squad, const std::vector<sim::EntityId>& alive, const V3& c, bool fighting) {
    // Foot with foes coming at it from every side and no friends to cover its back: a ring, its bowmen near by inside it,
    // standing until they are gone or have broken on it. (Measured: twelve foot between two sixes lose every fight in two
    // ranks and win four of five in a ring; docs/BALANCE.md.)
    const Squad& s = squads_[squad];
    if (aiMemo_.size() < squads_.size()) aiMemo_.resize(squads_.size());
    const uint32_t now = world_->tick();
    int foes = 0, friends = 0;
    V3 sum;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.routed || u.inAir() || u.stats.melee.damage <= 0 || sim::missileTroop(u.stats)) continue;
        const V3 d = toV3(u.pos) - c;
        const float len = V3{d.x, d.y, 0}.length();
        if (u.owner == s.owner) {
            friends += len < 30.0f && squadOfNumber(u.squad) != static_cast<int>(squad);
        } else if (len < 45.0f && !world_->concealed(u, s.owner)) {
            ++foes;
            if (len > 0.1f) sum += V3{d.x / len, d.y / len, 0};
        }
    }
    // (The mean of the ways they lie in: 1 all one way, 0 as many on one side as on the other.)
    const float oneWay = foes > 0 ? sum.length() / static_cast<float>(foes) : 1.0f;
    AiMemo& memo = aiMemo_[squad];
    if (now < memo.ringUntil) {
        if (foes == 0) memo.ringUntil = 0, memo.ringAgain = now;
        else if (fighting) memo.ringUntil = std::max(memo.ringUntil, now + 6 * sim::kTicksPerSecond);  // (it stands while it is fought)
        return now < memo.ringUntil;
    }
    if (now < memo.ringAgain || fighting || s.garrison || sim::unitStats(s.type).mounted || roleOf(s.type) != Role::Melee || alive.size() < 6) return false;
    if (foes * 2 < static_cast<int>(alive.size()) || oneWay > 0.6f || friends * 2 > foes) return false;
    std::vector<sim::EntityId> men = alive;
    const auto stand = [&](size_t q) {
        squads_[q].formation = Formation::Circle;
        squads_[q].hasGoal = false;
        aiMemo_[q].ringUntil = now + 20 * sim::kTicksPerSecond;
        aiMemo_[q].ringAgain = now + 35 * sim::kTicksPerSecond;
    };
    stand(squad);
    for (size_t q = 0; q < squads_.size(); ++q) {
        const Squad& t = squads_[q];
        if (t.owner != s.owner || t.garrison || roleOf(t.type) != Role::Ranged || sim::unitStats(t.type).mounted || aliveCount(t) == 0 || (squadCentre(t, false) - c).length() > 30.0f || now < aiMemo_[q].ringUntil) continue;
        if (men.size() + static_cast<size_t>(aliveCount(t)) > alive.size() * 2) continue;  // (no more than the ring has room for)
        for (sim::EntityId id : t.members)
            if (world_->units()[id - 1].alive() && !world_->units()[id - 1].routed) men.push_back(id);
        stand(q);
    }
    std::sort(men.begin(), men.end());
    moveGroup(s.owner, std::move(men), Formation::Circle, c, nullptr, s.facing);
    return true;
}

int Battle::answerSquad(sim::PlayerId owner, int callerSquad, const V3& at, sim::EntityId callerMan, sim::HelpCall::Why why, bool computer) const {
    // The nearest of the side's squads that can help (not the caller, not the lord), by kind as the world chooses
    // (World::callForHelp). To a melee: free foot or horse; then a posted squad with nobody to fight (it goes back to its
    // post after); then free bowmen. Under arrows: free bowmen who have nobody in their reach (they walk up to shoot
    // back); then horse, if the bowmen shooting have nobody guarding them (aiBowsGuarded: the ride at them is a
    // commander's, never the world's own answer). Never a squad out of the line that has a foe before it, never bowmen
    // who are shooting already. The computer's squads always have an order in hand: one of its is free when at most half
    // of it is fighting, broken or gone to another call; its horse count at half their distance, and none comes from
    // beyond 140 m.
    int best = -1;
    float bestScore = computer ? 140.0f : 1e30f;
    const bool melee = why != sim::HelpCall::Why::Shot;
    // Who shoots at them: the squad of the man who last struck the caller's squad, when he is a bowman.
    int shooters = -1;
    if (!melee && callerSquad >= 0) {
        uint32_t latest = 0;
        for (sim::EntityId id : squads_[static_cast<size_t>(callerSquad)].members) {
            const sim::Unit& m = world_->units()[id - 1];
            if (!m.alive() || m.struckBy == sim::kNoEntity || m.struckTick < latest) continue;
            if (const sim::Unit* by = world_->findUnit(m.struckBy); by && by->alive() && by->owner != owner && sim::missileTroop(by->stats))
                shooters = squadOfNumber(by->squad), latest = m.struckTick;
        }
    }
    (void)callerMan;
    if (!melee && shooters < 0) {
        // Nobody of the squad hurt yet to say by whom (the arrows caught on shields): the foe's bowmen nearest it, within
        // two bowshots, are the ones.
        float nearest = 110.0f;
        for (size_t i = 0; i < squads_.size(); ++i) {
            const Squad& t = squads_[i];
            const sim::UnitStats ts = sim::unitStats(t.type);
            if (t.owner == owner || aliveCount(t) == 0 || !sim::missileTroop(ts) || roleOf(t.type) == Role::Siege || (!computer && !controllable(t) && t.owner == local_)) continue;
            const float d = (squadCentre(t, false) - at).length();
            if (d < nearest) nearest = d, shooters = static_cast<int>(i);
        }
    }
    for (int pass = 0; pass < 3 && best < 0; ++pass)
        for (size_t i = 0; i < squads_.size(); ++i) {
            const Squad& s = squads_[i];
            if (static_cast<int>(i) == callerSquad || aliveCount(s) == 0 || s.garrison || s.type == sim::UnitType::Hero) continue;
            if (computer ? s.owner != owner : !controllable(s)) continue;
            const Role r = roleOf(s.type);
            if (r != Role::Melee && r != Role::Ranged && r != Role::Flier) continue;
            const sim::UnitStats& st = sim::unitStats(s.type);
            const bool bows = sim::missileTroop(st);
            const bool quick = st.mounted || st.flyAltitude > sim::Fixed::zero();
            if (melee ? bows != (pass == 2) : (pass == 0 ? !bows : pass == 1 ? !quick || bows : true)) continue;
            int alive = 0, ready = 0, inReach = 0;
            for (sim::EntityId id : s.members) {
                const sim::Unit& u = world_->units()[id - 1];
                if (!u.alive()) continue;
                ++alive;
                if (computer) ready += !(u.engaged || u.foe != sim::kNoEntity || u.routed || u.helping != sim::kNoEntity);
                else ready += world_->freeToAnswer(u) || (pass == 1 && world_->postedReserve(u));
                if (!melee && bows) inReach += nearestFoe(owner, toV3(u.pos), static_cast<float>(st.ranged.autoRange.toDouble())) != sim::kNoEntity;
            }
            if (ready * 2 < alive) continue;
            if (!melee && bows && inReach * 2 >= alive) continue;  // (they are shooting back already)
            // Horse at their bowmen: only when nobody guards them.
            if (!melee && !bows && (shooters < 0 || aiBowsGuarded(static_cast<size_t>(shooters), squadCentre(s, false) - squadCentre(squads_[static_cast<size_t>(shooters)], false))))
                continue;
            const float d = (squadCentre(s, false) - at).length();
            const float score = computer && st.mounted ? d * 0.5f : d;
            if (score < bestScore) bestScore = score, best = static_cast<int>(i);
        }
    return best;
}

bool Battle::answerCall(V3& at) {
    if (calls_.empty()) {
        say("Nobody is calling for help");
        return false;
    }
    const Call& call = calls_.back();
    at = call.pos;
    const bool melee = call.why != sim::HelpCall::Why::Shot;
    const int best = answerSquad(local_, call.squad, call.pos, call.caller, call.why, false);
    if (best < 0) {
        say(melee ? "No squad is free to answer" : "No squad can reach the bowmen shooting them");
        return true;
    }
    // Sent: the same march the world gives a free squad, and for horse the ride round the flank that only a command gives.
    select(squads_[static_cast<size_t>(best)].members);
    for (sim::EntityId id : squads_[static_cast<size_t>(best)].members) {
        if (!world_->units()[id - 1].alive()) continue;
        sim::Command c{local_, id, sim::Command::Type::Answer, {}};
        c.targetUnit = call.caller;
        pending_.push_back(c);
    }
    say(squads_[static_cast<size_t>(best)].name + " answer the call");
    return true;
}

Battle::SquadState Battle::squadState(const Squad& s) const {
    SquadState st;
    int alive = 0, idle = 0, hold = 0, posted = 0, broken = 0, longest = 0;
    bool pressed = false;
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        ++alive;
        idle += sim::World::standsIdle(u);
        hold += u.hold;
        posted += u.posted;
        if (u.routed) {
            ++broken;
            const int32_t t = world_->rallyTicks(u);
            if (t < 0) pressed = true;
            else longest = std::max(longest, t);
        }
    }
    // (Not a garrison at its stations, nor the lord, who is kept out of the front rank and goes to nobody's help.)
    st.idle = alive > 0 && idle == alive && !s.garrison && s.type != sim::UnitType::Hero;
    st.hold = alive > 0 && hold == alive;
    st.posted = alive > 0 && posted == alive && hold == 0;
    const uint32_t now = world_->tick();
    for (sim::EntityId id : s.members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (!u.alive()) continue;
        st.calling = st.calling || (u.called != 0 && now + 1 - u.called <= sim::World::kCallShownTicks);
        st.answering = st.answering || u.helping != sim::kNoEntity;
    }
    if (alive > 0 && broken * 2 >= alive) st.rally = pressed ? -1 : std::max(1, (longest + sim::kTicksPerSecond - 1) / sim::kTicksPerSecond);
    return st;
}

int Battle::selectNextIdle() {
    const int n = static_cast<int>(squads_.size());
    for (int k = 1; k <= n; ++k) {
        const int i = (idleCursor_ + k) % n;
        const Squad& s = squads_[static_cast<size_t>(i)];
        if (!controllable(s) || aliveCount(s) == 0 || !squadState(s).idle) continue;
        idleCursor_ = i;
        select(s.members);
        return i;
    }
    refuse("No squad is standing idle");
    return -1;
}

sim::EntityId Battle::lordOf(sim::PlayerId owner, bool controllableOnly) const {
    // The lord who can call it now and has the most broken men in earshot; else any living lord (for his cooldown).
    sim::EntityId best = sim::kNoEntity;
    int bestHeard = -2;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner != owner || u.stats.type != static_cast<uint8_t>(sim::UnitType::Hero)) continue;
        if (controllableOnly && !controllable(u)) continue;
        const int heard = world_->canRally(u) ? world_->rallyHeard(u) : -1;
        if (heard > bestHeard) bestHeard = heard, best = u.id;
    }
    return best;
}

Battle::RallyState Battle::rallyState() const {
    RallyState r;
    const sim::EntityId lord = lordOf(local_, true);
    if (lord == sim::kNoEntity) return r;
    const sim::Unit& u = world_->units()[lord - 1];
    r.lord = true;
    r.chosen = isSelected(lord);
    r.cooldown = (u.rallyCooldown + sim::kTicksPerSecond - 1) / sim::kTicksPerSecond;
    // (What a press would turn back: nobody while he cannot call, a host that has quit the field included.)
    r.heard = world_->canRally(u) ? world_->rallyHeard(u) : 0;
    return r;
}

Battle::RallyRing Battle::rallyRing() const {
    RallyRing ring;
    if (!rallyAim_) return ring;
    const sim::EntityId lord = lordOf(local_, true);
    if (lord == sim::kNoEntity) return ring;
    ring.on = true;
    ring.centre = unitPosition(lord - 1);
    ring.centre.z = floorAt(ring.centre);
    ring.radius = static_cast<float>(sim::World::kRallyEarshot.toDouble());
    ring.heard = world_->rallyHeard(world_->units()[lord - 1]);
    return ring;
}

bool Battle::selectionBlesses() const {
    for (const sim::EntityId id : selectedAlive())
        if (sim::Conquest::canBless(static_cast<sim::UnitType>(world_->units()[id - 1].stats.type))) return true;
    return false;
}

bool Battle::selectionThrowsFire() const {
    for (const sim::EntityId id : selectedAlive())
        if (world_->units()[id - 1].stats.type == static_cast<uint8_t>(sim::UnitType::Wizards)) return true;
    return false;
}

bool Battle::canOrderBanner() const {
    if (!conquest_) return false;
    for (const sim::EntityId id : selectedAlive())
        if (const sim::Unit& u = world_->units()[id - 1]; !u.routed && u.stats.gait != sim::Gait::Wheeled) return true;
    return false;
}

bool Battle::orderBanner(const V3& at) {
    if (!conquest_) return false;
    const V3 o = origin();
    sim::Conquest::Order order;
    order.kind = sim::Conquest::Order::Kind::RaiseBanner;
    order.side = static_cast<uint8_t>(local_);
    order.a = static_cast<int32_t>(std::lround((at.x + o.x) * 1000)), order.b = static_cast<int32_t>(std::lround((at.y + o.y) * 1000));
    std::string why;
    if (!conquest_->canRaiseBanner(order.side, order.a, order.b, &why)) {
        refuse(why);
        return false;
    }
    std::vector<sim::EntityId> men;
    for (const sim::EntityId id : selectedAlive())
        if (const sim::Unit& u = world_->units()[id - 1]; !u.routed && u.stats.gait != sim::Gait::Wheeled) men.push_back(id);
    if (men.empty()) return false;
    order.dead.assign(men.begin(), men.end());
    conquest_->submit(order);
    markOrdered(men);
    const int seconds = std::max(1, static_cast<int>(sim::Conquest::kBannerWork / static_cast<int>(men.size()) / sim::kTicksPerSecond));
    announce(men.size() == 1 ? "One man goes to raise our banner: a day's work alone" : std::to_string(men.size()) + " men go to raise our banner: " + std::to_string(seconds) + " s once they are there");
    return true;
}

bool Battle::orderBless(size_t city) {
    sim::Vec3 well;
    if (!conquest_ || city >= conquest_->cities().size() || !conquest_->cities()[city].frozen || conquest_->cities()[city].owner != local_ || !conquest_->continent().wellOf(city, well)) return false;
    const V3 at = flat(toV3(well) - origin());
    const bool chosen = selectionBlesses();
    sim::EntityId best = sim::kNoEntity;
    float near = 400.0f;
    for (const sim::Unit& u : world_->units()) {
        if (!u.alive() || u.owner != local_ || u.routed || !controllable(u) || !sim::Conquest::canBless(static_cast<sim::UnitType>(u.stats.type)) || (chosen && !isSelected(u.id))) continue;
        if (const float d = flat(toV3(u.pos) - at).length(); d < near) near = d, best = u.id;
    }
    if (best == sim::kNoEntity) {
        refuse("Bring a priest or a hero here to bless the town");
        return false;
    }
    // To the well's side he comes from, facing it.
    V3 from = flat(toV3(world_->units()[best - 1].pos) - at);
    from = from.length() > 0.5f ? from.normalized() : V3{0, -1, 0};
    sim::Command c;
    c.player = local_, c.unit = best, c.type = sim::Command::Type::Move;
    c.target = toSim(at + from * 2.4f), c.face = toSim(from * -1.0f);
    c.target.z = c.face.z = sim::Fixed::zero();
    pending_.push_back(c);
    markOrdered({best});
    announce("To the well of " + conquest_->continent().cities()[city].name + ", to bless it");
    return true;
}

bool Battle::orderRally() {
    const sim::EntityId lord = lordOf(local_, true);
    if (lord == sim::kNoEntity) {
        refuse("No lord is on the field to rally them");
        return false;
    }
    if (!isSelected(lord)) {
        refuse("Only your hero can rally them: pick your hero first (H)");
        return false;
    }
    const sim::Unit& u = world_->units()[lord - 1];
    if (!world_->canRally(u)) {
        refuse("The lord has just called: " + std::to_string((u.rallyCooldown + sim::kTicksPerSecond - 1) / sim::kTicksPerSecond) + " s until he can again");
        return false;
    }
    if (world_->rallyHeard(u) == 0) {
        // Where they are, so that the lord can be taken to them: how many are broken, and how far off the nearest is.
        int broken = 0;
        float nearest = 1e30f;
        for (const sim::Unit& o : world_->units()) {
            if (!o.alive() || o.owner != u.owner || !o.routed) continue;
            ++broken;
            nearest = std::min(nearest, flat(toV3(o.pos) - toV3(u.pos)).length());
        }
        const std::string reach = std::to_string(static_cast<int>(sim::World::kRallyEarshot.toDouble()));
        if (broken == 0) refuse("No broken men to rally");
        else refuse(std::to_string(broken) + " broken, the nearest " + std::to_string(static_cast<int>(nearest + 0.5f)) + " m from the lord. His call carries " + reach + " m");
        return false;
    }
    pending_.push_back({local_, lord, sim::Command::Type::Rally, {}});
    sfx_.ui(Sound::RallyHorn);
    const int heard = world_->rallyHeard(u);
    announce("The lord rallies them: " + (heard == 1 ? std::string("1 man turns back") : std::to_string(heard) + " men turn back"));
    return true;
}

void Battle::aiRally(size_t squad) {
    if (squad >= squads_.size() || squads_[squad].type != sim::UnitType::Hero) return;
    for (sim::EntityId id : squads_[squad].members) {
        const sim::Unit& u = world_->units()[id - 1];
        if (world_->canRally(u) && world_->rallyHeard(u) >= kAiRallyMen) pending_.push_back({u.owner, id, sim::Command::Type::Rally, {}});
    }
}

}  // namespace illyria::game
