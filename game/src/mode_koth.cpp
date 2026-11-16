// King of the Hill (mode_koth.h). The hold clock and the verdict run on the simulation's state in integers and fixed
// point (sim::HoldRule); the computer's teams think in the battle's floats, their orders travelling in
// their seats' inputs.
#include "illyria/game/mode_koth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "illyria/game/battle.h"
#include "illyria/sim/noise.h"

namespace illyria::game {

using sim::Fixed;
using sim::UnitType;
using sim::Vec3;

namespace {

constexpr int32_t kTps = sim::kTicksPerSecond;
constexpr int32_t kJudgeTicks = kTps;  // who is out, every second

std::string hexColour(sim::PlayerId team) {
    const V3 c = teamColour(team);
    char buf[16];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", static_cast<int>(c.x * 255), static_cast<int>(c.y * 255), static_cast<int>(c.z * 255));
    return buf;
}

std::string clock(int32_t seconds) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d:%02d", seconds / 60, seconds % 60);
    return buf;
}

float flatDist(const V3& a, const V3& b) { return V3{a.x - b.x, a.y - b.y, 0}.length(); }

}  // namespace

std::unique_ptr<Battle> KothMode::make(const KothSite& site, const KothOptions& o, std::shared_ptr<const sim::Continent> continent) {
    const int teams = std::clamp(o.teams, 2, 4);
    if (!site.takes(teams)) return nullptr;
    const sim::Vec3 centre{site.centre.x, site.centre.y, continent->heightAt(site.centre.x, site.centre.y)};
    sim::SiteGround ground;
    if (!kothGround(site, teams, ground)) ground.radius = 0;  // (the Ford: the continent's own ground)
    std::unique_ptr<Battle> b = std::make_unique<Battle>(o.seed, centre, continent, kMatchFarReachM, ground);
    auto mode = std::make_unique<KothMode>(site, o);
    KothMode& k = *mode;
    b->setMode(std::move(mode));
    k.setUp(*b);
    // The field: round the flag, 40 m out past the starts (inside the site's ground, which is alike for every team).
    const V3 flag = toV3(k.layout_.flag);
    float reach = 0;
    for (int t = 0; t < k.teams_; ++t) reach = std::max(reach, flatDist(toV3(k.layout_.starts[static_cast<size_t>(t)]), flag));
    b->setZone(flag, reach + 40.0f, kZonePctPerSecond);
    return b;
}

int KothMode::placeOf(int team) const {
    std::array<bool, 4> seen{};
    for (int t = 0; t < teams_; ++t) {
        const int p = opt_.starts[static_cast<size_t>(t)];
        if (p < 0 || p >= teams_ || seen[static_cast<size_t>(p)]) return team;
        seen[static_cast<size_t>(p)] = true;
    }
    return opt_.starts[static_cast<size_t>(team)];
}

void KothMode::setUp(Battle& b) {
    teams_ = std::clamp(opt_.teams, 2, 4);
    seatTeams(b, teams_, opt_.seats, opt_.localSeat);
    const KothLayout places = kothLayout(site_, teams_, b.region());
    layout_.flag = places.flag;
    hold_.place(places.flag, teams_, std::max(1, opt_.holdSeconds) * kTps);
    for (int t = 0; t < teams_; ++t) {
        const Vec3 start = places.starts[static_cast<size_t>(placeOf(t))];
        layout_.starts[static_cast<size_t>(t)] = start;
        Vec3 in = (places.flag - start).flat();
        const Fixed len = in.length();
        in = len > Fixed::zero() ? in / len : compass(0);
        // Formed up behind the start, facing the flag, every team's army alike (the person's own picks apart); by the seed
        // up to a metre nearer or farther and half a metre to a side, as the lab sets its lines out (lab.cpp Fight): a
        // fight between exact mirrors is settled by the way the arithmetic's ties fall, the same way every time.
        const Fixed along = sim::noise::lattice(opt_.seed ^ 0x51A7, t, 0) * 2 - Fixed::one(), aside = sim::noise::lattice(opt_.seed ^ 0x51A7, t, 1) - Fixed::fromRatio(1, 2);
        hand_[static_cast<size_t>(t)] = kothMirrored(site_, teams_, placeOf(t)) ? -1 : 1;
        raiseTeam(b, t, start - in * (Fixed::fromInt(20) + along) + rightOf(in) * aside, in, opt_.budget, opt_.army, true, hand_[static_cast<size_t>(t)]);
    }
    for (const Squad& q : b.squads()) hosts_.push_back({q.owner, q.members, static_cast<int32_t>(q.members.size())});
    choosePosts(b);
}

void KothMode::choosePosts(Battle& b) {
    // For each team, its side of the circle: points 45 to 65 m from the flag within 50 degrees of the way to its start,
    // on open, dry ground; the three highest (apart), the bowmen's places.
    const V3 flag = toV3(layout_.flag);
    const sim::Region& rg = b.region();
    for (int t = 0; t < teams_; ++t) {
        const V3 start = toV3(layout_.starts[static_cast<size_t>(t)]);
        const float home = std::atan2(start.y - flag.y, start.x - flag.x);
        struct Spot {
            V3 at;
            float score;
        };
        std::vector<Spot> spots;
        for (int a = -5; a <= 5; ++a)
            for (float d : {45.0f, 55.0f, 65.0f}) {
                const float ang = home + static_cast<float>(a) * 0.17f;
                const V3 p{flag.x + std::cos(ang) * d, flag.y + std::sin(ang) * d, 0};
                const sim::Fixed x = sim::Fixed::fromRatio(static_cast<int64_t>(p.x * 16), 16), y = sim::Fixed::fromRatio(static_cast<int64_t>(p.y * 16), 16);
                const sim::Ground g = rg.groundAt(x, y);
                if (rg.underWater(x, y) || g == sim::Ground::Forest || g == sim::Ground::Swamp || g == sim::Ground::Rock || !b.world().standable({x, y, Fixed::zero()})) continue;
                // Height over the flag counts; so does being nearer the line to its own start.
                spots.push_back({p, b.heightAt(p.x, p.y) - b.heightAt(flag.x, flag.y) - std::abs(static_cast<float>(a)) * 0.6f - (d - 55.0f) * 0.05f});
            }
        std::stable_sort(spots.begin(), spots.end(), [](const Spot& x, const Spot& y) { return x.score > y.score; });
        std::vector<V3>& out = posts_[static_cast<size_t>(t)];
        for (const Spot& s : spots) {
            bool apart = true;
            for (const V3& p : out) apart = apart && flatDist(p, s.at) > 16.0f;
            if (apart) out.push_back(s.at);
            if (out.size() == 3) break;
        }
        if (out.empty()) out.push_back(flag + (start - flag).normalized() * 50.0f);
    }
}

int32_t KothMode::strength(const Battle& b, sim::PlayerId team) const {
    int32_t hp = 0;
    for (const sim::Unit& u : b.world().units())
        if (u.owner == team && sim::standsGround(u)) hp += u.hp;
    return hp;
}

void KothMode::think(Battle& b) {
    // Every team the computer plays plays the ring, not the foe's host. Of its foot (its lord and its fliers with them)
    // the first squads, enough to hold (two, and more while those have fewer than kHoldMen standing), stand in the circle on
    // Hold, each on its own part of it: they strike whoever comes into it and chase nobody out of it. The rest stand on
    // Hold just outside it on their own side, meeting whoever comes at it past them, and step in as the holders fall. Its
    // bowmen shoot into the circle from their places; its horse rides at the foe's bowmen and at men wading by the circle.
    // With no foot left, or leading with nobody in the circle, every squad it has goes in.
    constexpr int kHoldMen = 10;
    const V3 flag = toV3(hold_.at());
    const float radius = static_cast<float>(hold_.radiusM());
    const sim::PlayerId leader = hold_.leader();
    const auto computer = [&](size_t q) {
        const int seat = seatOfSquad(q);
        return seat >= 0 && seat < static_cast<int>(seats_.size()) && seats_[static_cast<size_t>(seat)].control == sim::SeatControl::Computer;
    };
    const auto line = [&](const Squad& f) {
        const Role r = roleOf(f.type);
        return b.aliveCount(f) > 0 && b.standing(f).broken < b.aliveCount(f) && !b.aiShattered(f) &&
               ((r == Role::Melee && !sim::unitStats(f.type).mounted) || r == Role::Flier);
    };
    // Each team's strength in and by the circle (hit points of men standing within 6 m of its edge): a team the strongest
    // foe there outweighs half again is outmatched, and sends in one squad to contest, keeping the rest of its host out of
    // a fight it is losing (else every squad went in after the last and the circle was a slaughter until one host was gone).
    std::array<int32_t, 4> at{};
    for (const sim::Unit& u : b.world().units())
        if (u.owner < 4 && sim::standsGround(u) && flatDist(toV3(u.pos), flag) < radius + 6.0f) at[u.owner] += u.hp;
    std::array<bool, 4> outmatched{};
    for (int t = 0; t < teams_; ++t)
        for (int o = 0; o < teams_; ++o) outmatched[static_cast<size_t>(t)] = outmatched[static_cast<size_t>(t)] || (o != t && at[static_cast<size_t>(o)] * 2 > at[static_cast<size_t>(t)] * 3 + 200);
    // Each team's holders (by squad), first in its order of raising, and how many of its foot there are.
    std::vector<uint8_t> holder(b.squads().size(), 0);
    std::array<int, 4> foot{}, held{}, holders{};
    for (size_t q = 0; q < b.squads().size(); ++q) {
        const Squad& f = b.squads()[q];
        if (f.owner >= 4 || !line(f)) continue;
        ++foot[f.owner];
        if (holders[f.owner] >= (outmatched[f.owner] ? 1 : 2) && (outmatched[f.owner] || held[f.owner] >= kHoldMen)) continue;
        holder[q] = 1;
        ++holders[f.owner];
        held[f.owner] += b.aliveCount(f) - b.standing(f).broken;
    }
    std::array<int, 4> nthIn{}, nthOut{}, bows{};
    for (size_t q = 0; q < b.squads().size(); ++q) {
        if (!computer(q)) continue;
        const sim::PlayerId team = seats_[static_cast<size_t>(seatOfSquad(q))].team;
        if (team >= 4 || hold_.out(team)) continue;  // out of the match: broken, beyond orders
        const Squad& s = b.squads()[q];
        if (b.aliveCount(s) == 0) continue;
        const V3 c = b.squadCentre(s, false);
        const Role role = roleOf(s.type);
        const sim::UnitStats stats = sim::unitStats(s.type);
        const V3 home = toV3(layout_.starts[team]);
        const V3 out = (home - flag).normalized();
        const float homeAngle = std::atan2(out.y, out.x);
        const bool everyone = !outmatched[team] && (foot[team] == 0 || (leader == team && hold_.menIn(team) == 0));
        // Bowmen with no arrows left are foot.
        bool armed = false;
        for (sim::EntityId id : s.members) {
            const sim::Unit& u = b.world().units()[id - 1];
            armed = armed || (u.alive() && sim::World::armed(u));
        }
        if ((role == Role::Ranged || role == Role::Caster) && armed && !everyone) {
            const std::vector<V3>& posts = posts_[team];
            const V3 post = posts[static_cast<size_t>(bows[team]++) % posts.size()];
            const float range = std::max(30.0f, static_cast<float>(stats.ranged.autoRange.toDouble()));
            b.aiFight(q, post, post, range * 1.1f);
            continue;
        }
        if (role == Role::Bomber && armed && !everyone) {
            b.aiFight(q, flag + out * (radius + 6.0f), flag, radius + 12.0f);
            continue;
        }
        if (role == Role::Healer || role == Role::Siege) {
            b.aiFight(q, flag + out * (radius + 14.0f), c, 30.0f);
            continue;
        }
        if (stats.mounted && role == Role::Melee && !everyone) {
            // The horse: the foe's bowmen, his casters and bombers within reach of the circle, or a man of his wading by it.
            sim::EntityId mark = sim::kNoEntity;
            float best = 120.0f;
            for (const sim::Unit& u : b.world().units()) {
                if (u.owner == team || u.owner >= 4 || !sim::standsGround(u) || b.world().concealed(u, team)) continue;
                const Role r = roleOf(static_cast<UnitType>(u.stats.type));
                const bool soft = r == Role::Ranged || r == Role::Caster || r == Role::Bomber;
                const float d = flatDist(toV3(u.pos), flag);
                if (!(soft || (b.world().wading(u) && d < radius + 20.0f)) || d > 100.0f) continue;
                const float score = flatDist(toV3(u.pos), c) * (soft ? 1.0f : 1.3f);
                if (score < best) best = score, mark = u.id;
            }
            if (mark != sim::kNoEntity) b.aiAttack(q, mark);
            else b.aiPost(q, flag + out * (radius + 22.0f), flag - c);
            continue;
        }
        if (holder[q] || everyone) {
            // In the circle, on its own part of it, facing out.
            const int k = nthIn[team]++;
            const float a = homeAngle + static_cast<float>(k * hand_[team]) * 2.1f;
            const V3 spot = flag + V3{std::cos(a), std::sin(a), 0} * (k == 0 ? 3.0f : radius * 0.5f);
            if (flatDist(c, flag) > radius + 4.0f) b.aiForceMarch(q, spot);
            else b.aiPost(q, spot, spot - flag + out * 0.01f);
            continue;
        }
        // The rest: on Hold just outside the circle on its own side, a squad to either hand in turn (outmatched, well back
        // from it, out of the fight, by the bowmen).
        const int k = nthOut[team]++;
        const float a = homeAngle + static_cast<float>((k + 1) / 2 * hand_[team]) * (k % 2 ? 0.5f : -0.5f);
        const V3 post = flag + V3{std::cos(a), std::sin(a), 0} * (radius + (outmatched[team] ? 40.0f : 10.0f));
        b.aiPost(q, post, flag - post);
    }
}

void KothMode::afterStep(Battle& b) {
    if (phase_ == Phase::Over) return;
    ++elapsed_;
    // A team with no man left alive is out. (Not a host that breaks and runs, as a skirmish's, nor one cut down to a
    // fifth or a tenth: here the circle is the battle, and a host that is losing the fight for it keeps out of it with all
    // but a few and comes back. With the skirmish's rule a host broke in the first fight at the circle, before anyone had
    // held a minute: 198 of 208 matches.)
    if (elapsed_ % kJudgeTicks == 0)
        for (int t = 0; t < teams_; ++t) {
            const sim::PlayerId team = static_cast<sim::PlayerId>(t);
            int32_t alive = 0;
            for (const sim::HostSquad& h : hosts_) {
                if (h.owner != team) continue;
                for (sim::EntityId id : h.members)
                    if (const sim::Unit* u = b.world().findUnit(id); u && u->alive()) ++alive;
            }
            if (hold_.out(team) || alive > 0) continue;
            hold_.setOut(team);
            b.mutableWorld().breakSide(team);
            out_.push_back(team);
        }
    hold_.step(b.world());
    // The local team holding it and a foe come into the circle: the alarm, and the herald.
    const sim::PlayerId local = localTeam();
    if (heldBy_ == local && hold_.contested() && hold_.menIn(local) > 0) {
        alertTick_ = static_cast<int32_t>(b.world().tick());
        b.voice().announce(b.world(), Situation::HillContested);
        b.sfx().alert(Sound::Alarm);
    }
    heldBy_ = hold_.holder();
    // The verdict: the hold won, the last team in, or the time.
    int in = 0;
    sim::PlayerId last = kNobody;
    for (int t = 0; t < teams_; ++t)
        if (!hold_.out(static_cast<sim::PlayerId>(t))) ++in, last = static_cast<sim::PlayerId>(t);
    if (hold_.winner() != kNobody) {
        winner_ = hold_.winner();
        end_ = End::Hold;
    } else if (in <= 1) {
        winner_ = last;
        end_ = End::Rout;
    } else if (opt_.timeLimitSeconds > 0 && elapsed_ >= opt_.timeLimitSeconds * kTps) {
        // Time: the team that has held longest; on a tie for it, the stronger of those (a tie again: a draw).
        winner_ = hold_.leader();
        if (winner_ == kNobody) {
            int32_t most = -1, best = -1;
            for (int t = 0; t < teams_; ++t) most = hold_.out(static_cast<sim::PlayerId>(t)) ? most : std::max(most, hold_.heldTicks(static_cast<sim::PlayerId>(t)));
            bool tie = false;
            for (int t = 0; t < teams_; ++t) {
                const sim::PlayerId team = static_cast<sim::PlayerId>(t);
                if (hold_.out(team) || hold_.heldTicks(team) != most) continue;
                const int32_t st = strength(b, team);
                if (st > best) best = st, winner_ = team, tie = false;
                else if (st == best) tie = true;
            }
            if (tie) winner_ = kNobody;
        }
        end_ = End::Time;
    }
    if (end_ != End::None) phase_ = Phase::Over;
}

int KothMode::outcome() const {
    if (phase_ != Phase::Over) return 0;
    return winner_ == localTeam() ? 1 : 2;
}

uint64_t KothMode::checksum() const {
    sim::StateHasher h;
    hashSeats(h);
    h.addI64(teams_);
    h.addU64(static_cast<uint64_t>(phase_));
    h.addU64(static_cast<uint64_t>(end_));
    hold_.hash(h);
    h.addU64(winner_);
    h.addI64(elapsed_);
    h.addU64(out_.size());
    for (sim::PlayerId t : out_) h.addU64(t);
    return h.value();
}

std::string KothMode::line() const {
    const sim::PlayerId local = localTeam();
    const std::string of = " of " + clock(hold_.targetTicks() / kTps);
    if (hold_.contested()) return "Contested";
    if (hold_.holder() == local) return "You hold: " + clock(hold_.heldTicks(local) / kTps) + of;
    if (hold_.holder() != kNobody) return std::string(teamName(hold_.holder())) + " holds: " + clock(hold_.heldTicks(hold_.holder()) / kTps) + of;
    return "Hold the flag";
}

std::string KothMode::resultLine() const {
    if (phase_ != Phase::Over) return "";
    const std::string who = winner_ == kNobody ? "" : teamName(winner_);
    switch (end_) {
        case End::Hold: return who + " held the flag " + clock(hold_.targetTicks() / kTps) + ".";
        case End::Time: return winner_ == kNobody ? "Time is up. No team held longest." : "Time is up. " + who + " held longest, " + clock(hold_.heldTicks(winner_) / kTps) + ".";
        case End::Rout: return winner_ == kNobody ? "No army has a man left." : who + " is the last army on the field.";
        case End::None: break;
    }
    return "";
}

std::string KothMode::hudJson(const Battle& b) const {
    static const char* kEnds[] = {"", "hold", "time", "rout"};
    char buf[768];
    const sim::PlayerId local = localTeam();
    const bool alert = alertTick_ >= 0 && static_cast<int32_t>(b.world().tick()) - alertTick_ < 3 * kTps;
    std::snprintf(buf, sizeof buf,
                  "{\"mode\":\"koth\",\"phase\":\"%s\",\"place\":\"%s\",\"site\":\"%s\",\"time\":%d,\"limit\":%d,\"target\":%d,\"localTeam\":%d,"
                  "\"holder\":%d,\"contested\":%s,\"alert\":%s,\"line\":\"%s\",\"winner\":%d,\"draw\":%s,\"end\":\"%s\",\"outcome\":%d,\"budget\":%d,"
                  "\"ring\":{\"x\":%.1f,\"y\":%.1f,\"r\":%d},\"teams\":[",
                  phase_ == Phase::Over ? "over" : "battle", opt_.place.c_str(), kothKindName(site_.kind), elapsed_ / kTps, opt_.timeLimitSeconds,
                  hold_.targetTicks() / kTps, local, hold_.holder() == kNobody ? -1 : hold_.holder(), hold_.contested() ? "true" : "false",
                  alert ? "true" : "false", line().c_str(), winner_ == kNobody ? -1 : winner_, draw() ? "true" : "false",
                  kEnds[static_cast<int>(end_)], outcome(), opt_.budget, layout_.flag.x.toDouble(), layout_.flag.y.toDouble(), hold_.radiusM());
    std::string s = buf;
    for (int t = 0; t < teams_; ++t) {
        const sim::PlayerId team = static_cast<sim::PlayerId>(t);
        int alive = 0;
        for (const sim::Unit& u : b.world().units()) alive += u.owner == t && sim::standsGround(u);
        int computer = 0, human = 0;
        for (const sim::Seat& seat : seats_)
            if (seat.playing() && seat.team == t) (seat.control == sim::SeatControl::Human ? human : computer) += 1;
        std::snprintf(buf, sizeof buf,
                      "%s{\"team\":%d,\"name\":\"%s\",\"colour\":\"%s\",\"held\":%d,\"in\":%d,\"alive\":%d,\"out\":%s,\"humans\":%d,\"computers\":%d,\"local\":%s}",
                      t ? "," : "", t, teamName(team), hexColour(team).c_str(), hold_.heldTicks(team) / kTps, hold_.menIn(team), alive,
                      hold_.out(team) ? "true" : "false", human, computer, t == local ? "true" : "false");
        s += buf;
    }
    return s + "]}";
}

ModeRing KothMode::ring() const {
    ModeRing r;
    r.on = true;
    r.centre = toV3(layout_.flag);
    r.radius = static_cast<float>(hold_.radiusM());
    r.contested = hold_.contested();
    r.held = hold_.holder() != kNobody;
    if (r.held) r.colour = teamColour(hold_.holder());
    return r;
}

std::vector<ModeFlag> KothMode::flags(const Battle& b) const {
    // The pole at the middle: the holder's flag at its top while one holds it, nobody's (undyed linen) when the circle is
    // contested or empty; the poles lower the one before the other goes up. Round the circle a ring of short stakes: the
    // holder's colour while held, undyed linen otherwise, and half down while it is contested.
    std::vector<ModeFlag> out;
    V3 base = toV3(layout_.flag);
    base.z = b.floorAt(base);
    const sim::PlayerId holder = hold_.holder();
    const V3 linen{0.92f, 0.9f, 0.82f};
    out.push_back({base, 1.0f, holder != kNobody ? teamColour(holder) : linen, 12, 3.0f});
    const float r = static_cast<float>(hold_.radiusM());
    const int n = std::max(12, static_cast<int>(2 * 3.14159265f * r / 7.0f));
    for (int i = 0; i < n; ++i) {
        const float a = 2 * 3.14159265f * static_cast<float>(i) / static_cast<float>(n);
        V3 at{base.x + r * std::cos(a), base.y + r * std::sin(a), 0};
        at.z = b.floorAt(at);
        out.push_back({at, hold_.contested() ? 0.5f : 1.0f, holder != kNobody ? teamColour(holder) : linen, 4.5f, 1.3f});
    }
    return out;
}

}  // namespace illyria::game
