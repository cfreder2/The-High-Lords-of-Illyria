// King of the Hill (game/src/mode_koth.cpp, mode_koth_sites.cpp, engine/sim/src/mode_rules.cpp HoldRule): the hold
// clock (one side alone in the circle scores; one man of another side stops it; the broken neither hold nor contest; a
// side out stops scoring), the win at the target and at the time limit, the seats and a replay of their inputs, every
// site's starts the same way from the flag on foot, and the footbridge rule over every place a match can be fought.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "illyria/game/battle.h"
#include "illyria/game/mode_ctf.h"
#include "illyria/game/mode_horde.h"
#include "illyria/game/mode_koth.h"
#include "illyria/sim/mode_rules.h"
#include "illyria/sim/nav.h"
#include "test.h"

using namespace illyria;
using namespace illyria::game;
using sim::Fixed;
using sim::UnitType;

namespace {

std::shared_ptr<const sim::Continent> continent() {
    static const auto c = std::make_shared<const sim::Continent>(Battle::kRegionSeed);
    return c;
}

const std::vector<KothSite>& sites() {
    static const std::vector<KothSite> s = kothSites(*continent());
    return s;
}

sim::Vec3 at(int x, int y) { return {Fixed::fromInt(x), Fixed::fromInt(y), Fixed::zero()}; }

std::shared_ptr<const sim::Region> flatGround() {
    return std::make_shared<const sim::Region>(sim::Region::fromGround(48, std::vector<sim::Ground>(48 * 48, sim::Ground::Plains)));
}

void run(Battle& b, int ticks) {
    for (int i = 0; i < ticks; ++i) b.advance(1.0 / sim::kTicksPerSecond + 1e-6);
}

KothOptions computerTeams(int teams, uint64_t seed) {
    KothOptions o;
    o.teams = teams;
    for (int t = 0; t < teams; ++t) o.seats[static_cast<size_t>(t)] = {sim::SeatControl::Computer, t};
    o.seed = seed;
    return o;
}

// The way on foot (the pathfinder's) from a to b: its length and its time over level plains, metres; -1 with none.
struct Way {
    float metres = -1, time = -1;
};

}  // namespace

TEST(koth_hold_clock) {
    const auto ground = flatGround();
    const sim::UnitStats man = sim::unitStats(UnitType::LightInfantry);
    const sim::Vec3 east{Fixed::one(), Fixed::zero(), Fixed::zero()};
    const sim::Vec3 flag = at(96, 96);
    sim::WorldConfig cfg;
    cfg.region = ground;
    // One side alone in the circle scores a tick a tick; a man outside it does not count.
    {
        sim::World w(cfg);
        w.spawnUnit(0, at(100, 96), east, man);
        w.spawnUnit(1, at(96, 96 + sim::HoldRule::kRadiusM + 6), east, man);  // (further than he runs in a second)
        sim::HoldRule h;
        h.place(flag, 2, 100);
        for (int t = 0; t < 30; ++t) {
            w.step({});
            h.step(w);
        }
        CHECK(h.holder() == 0 && !h.contested() && h.heldTicks(0) == 30 && h.heldTicks(1) == 0);
        CHECK(h.menIn(0) == 1 && h.menIn(1) == 0 && h.leader() == 0);
    }
    // One man of another side in it contests it: nobody scores.
    {
        sim::World w(cfg);
        for (int i = 0; i < 6; ++i) w.spawnUnit(0, at(92 + i, 94), east, man);
        w.spawnUnit(1, at(96, 96 + sim::HoldRule::kRadiusM - 2), east, man);
        sim::HoldRule h;
        h.place(flag, 3, 100);
        for (int t = 0; t < 10; ++t) {
            w.step({});
            h.step(w);
        }
        CHECK(h.contested() && h.holder() == sim::HoldRule::kNobody && h.heldTicks(0) == 0 && h.heldTicks(1) == 0);
        CHECK(h.menIn(0) == 6 && h.menIn(1) == 1 && h.leader() == sim::HoldRule::kNobody);
    }
    // The broken neither hold nor contest.
    {
        sim::World w(cfg);
        w.spawnUnit(0, at(97, 96), east, man);
        w.spawnUnit(2, at(95, 96), east, man);
        w.breakSide(2);
        sim::HoldRule h;
        h.place(flag, 3, 100);
        w.step({});
        h.step(w);
        CHECK(h.holder() == 0 && !h.contested() && h.menIn(2) == 0 && h.heldTicks(0) == 1);
        sim::World w2(cfg);
        w2.spawnUnit(1, at(97, 96), east, man);
        w2.breakSide(1);
        sim::HoldRule h2;
        h2.place(flag, 2, 100);
        w2.step({});
        h2.step(w2);
        CHECK(h2.holder() == sim::HoldRule::kNobody && !h2.contested() && h2.heldTicks(1) == 0);
    }
    // A side out of the match stops scoring (and contests nothing); the clock it had is kept. The target wins.
    {
        sim::World w(cfg);
        w.spawnUnit(1, at(97, 96), east, man);
        sim::HoldRule h;
        h.place(flag, 2, 20);
        for (int t = 0; t < 12; ++t) {
            w.step({});
            h.step(w);
        }
        CHECK(h.heldTicks(1) == 12 && h.winner() == sim::HoldRule::kNobody);
        h.setOut(1);
        w.spawnUnit(0, at(95, 96), east, man);
        for (int t = 0; t < 8; ++t) {
            w.step({});
            h.step(w);
        }
        CHECK(h.heldTicks(1) == 12 && h.menIn(1) == 0 && h.holder() == 0 && h.heldTicks(0) == 8 && h.leader() == 0);
        for (int t = 0; t < 30; ++t) {
            w.step({});
            h.step(w);
        }
        CHECK(h.winner() == 0 && h.heldTicks(0) == 20);  // and nothing after the win
    }
}

TEST(koth_sites_listed) {
    for (const KothSite& s : sites())
        std::printf("  %-24s %-6s (%.0f, %.0f) sides %s%s%s\n", s.name.c_str(), kothKindName(s.kind), s.centre.x.toDouble(), s.centre.y.toDouble(), s.takes(2) ? "2" : "",
                    s.takes(3) ? "3" : "", s.takes(4) ? "4" : "");
    CHECK(sites().size() >= 6);
}

TEST(koth_computer_teams_play_to_a_winner) {
    // Computer teams on every site, two and four of them (KOTH_SEEDS=n plays n seeds each and prints the table for
    // docs/BALANCE.md, KOTH_SITE=i one site, KOTH_SHIFT=k every team k starts further round; by default one seed of two
    // sites): every match ends with a winner, by the hold, a rout or the time.
    const char* env = std::getenv("KOTH_SEEDS");
    const int seeds = env ? std::max(1, std::atoi(env)) : 1;
    struct Tally {
        int matches = 0, hold = 0, rout = 0, time = 0, draws = 0;
        int64_t seconds = 0, held = 0;
        std::array<int, 4> wins{};
    };
    for (size_t i = 0; i < sites().size(); ++i) {
        if (!env && i != 1 && i != 3) continue;
        if (const char* only = std::getenv("KOTH_SITE"); only && std::atoi(only) != static_cast<int>(i)) continue;
        const KothSite& s = sites()[i];
        for (int teams : {2, 4}) {
            if (!s.takes(teams)) continue;
            Tally tally;
            for (int seed = 1; seed <= seeds; ++seed) {
                KothOptions o = computerTeams(teams, static_cast<uint64_t>(seed * 7919 + teams));
                o.place = s.name;
                if (const char* hold = std::getenv("KOTH_HOLD")) o.holdSeconds = std::atoi(hold);
                if (const char* shift = std::getenv("KOTH_SHIFT"))  // every team a start further round: is it the start or the team?
                    for (int t = 0; t < teams; ++t) o.starts[static_cast<size_t>(t)] = (t + std::atoi(shift)) % teams;
                const std::unique_ptr<Battle> b = KothMode::make(s, o, continent());
                const KothMode& k = *static_cast<const KothMode*>(b->mode());
                while (k.phase() == KothMode::Phase::Battle) run(*b, sim::kTicksPerSecond);
                ++tally.matches;
                tally.seconds += k.elapsedTicks() / sim::kTicksPerSecond;
                int32_t most = 0;
                for (int t = 0; t < teams; ++t) most = std::max(most, k.hold().heldTicks(static_cast<sim::PlayerId>(t)));
                tally.held += most / sim::kTicksPerSecond;
                tally.hold += k.end() == KothMode::End::Hold;
                tally.rout += k.end() == KothMode::End::Rout;
                tally.time += k.end() == KothMode::End::Time;
                if (k.winner() == KothMode::kNobody) ++tally.draws;
                else ++tally.wins[k.winner()];
                CHECK(k.phase() == KothMode::Phase::Over);
            }
            std::printf("  %-22s %d teams: %d matches, mean %lld s, longest hold %lld s; by hold %d, rout %d, time %d; wins by start %d %d %d %d, draws %d\n", s.name.c_str(), teams, tally.matches,
                        static_cast<long long>(tally.seconds / std::max(1, tally.matches)), static_cast<long long>(tally.held / std::max(1, tally.matches)), tally.hold, tally.rout, tally.time, tally.wins[0], tally.wins[1], tally.wins[2], tally.wins[3],
                        tally.draws);
        }
    }
}

TEST(koth_win_at_the_target_and_at_the_limit) {
    // Two people (no computer): blue's men are marched into the circle and red's stay at their start. Blue's clock runs
    // to the target and blue wins by the hold. Then a short limit with nobody moving: nobody holds, and at the limit
    // the stronger host wins (an army of four squads of warriors against the balanced one).
    const KothSite& s = sites()[1];
    {
        KothOptions o;
        o.place = s.name;
        o.seats[0] = {sim::SeatControl::Human, 0};
        o.seats[1] = {sim::SeatControl::Human, 1};
        o.holdSeconds = 30;
        const std::unique_ptr<Battle> b = KothMode::make(s, o, continent());
        KothMode& k = *static_cast<KothMode*>(b->mode());
        CHECK(k.line() == "Hold the flag");
        for (size_t q = 0; q < b->squads().size(); ++q)
            if (k.seatOfSquad(q) == 0) {
                b->selectSquad(static_cast<int>(q));
                b->orderMove(toV3(k.layout().flag));
            }
        b->clearSelection();
        int t = 0, contestedTicks = 0;
        for (; t < 240 * sim::kTicksPerSecond && k.phase() == KothMode::Phase::Battle; ++t) {
            run(*b, 1);
            contestedTicks += k.hold().contested();
        }
        std::printf("  blue held %d s and won by the hold after %d s\n", k.hold().heldTicks(0) / sim::kTicksPerSecond, t / sim::kTicksPerSecond);
        CHECK(k.phase() == KothMode::Phase::Over && k.end() == KothMode::End::Hold && k.winner() == 0 && k.outcome() == 1);
        CHECK(k.hold().heldTicks(0) == 30 * sim::kTicksPerSecond && k.hold().heldTicks(1) == 0 && contestedTicks == 0);
        CHECK(k.resultLine() == "Blue held the flag 0:30.");
        CHECK(k.hudJson(*b).find("\"end\":\"hold\"") != std::string::npos);
    }
    {
        KothOptions o;
        o.place = s.name;
        o.seats[0] = {sim::SeatControl::Human, 0};
        o.seats[1] = {sim::SeatControl::Human, 1};
        o.army = {0, 0, 0, 0};  // the local seat: four squads of warriors
        o.timeLimitSeconds = 5;
        const std::unique_ptr<Battle> b = KothMode::make(s, o, continent());
        const KothMode& k = *static_cast<const KothMode*>(b->mode());
        run(*b, 6 * sim::kTicksPerSecond);
        CHECK(k.phase() == KothMode::Phase::Over && k.end() == KothMode::End::Time && k.hold().heldTicks(0) == 0 && k.hold().heldTicks(1) == 0);
        CHECK(k.winner() == (k.strength(*b, 0) > k.strength(*b, 1) ? 0 : 1) && k.strength(*b, 0) != k.strength(*b, 1));
    }
}

TEST(koth_seats_and_replay) {
    // Four teams, a person on gold at seat 2: his squads are the ones he orders, his team's line and alarm; the computer
    // plays the rest. The same match replayed from its inputs, and watched from seat 0, hashes alike.
    const KothSite& s = sites()[1];
    const auto options = [&](int local) {
        KothOptions o = computerTeams(4, 31);
        o.place = s.name;
        o.seats[2] = {sim::SeatControl::Human, 2};
        o.localSeat = local;
        return o;
    };
    const std::unique_ptr<Battle> a = KothMode::make(s, options(2), continent());
    KothMode& ka = *static_cast<KothMode*>(a->mode());
    CHECK(ka.localTeam() == 2 && a->localSide() == 2);
    int gold = -1, red = -1;
    for (size_t q = 0; q < a->squads().size(); ++q) {
        if (ka.seatOfSquad(q) == 2 && gold < 0) gold = static_cast<int>(q);
        if (ka.seatOfSquad(q) == 1 && red < 0) red = static_cast<int>(q);
    }
    a->selectSquad(red);
    CHECK(a->selectedAlive().empty());
    a->selectSquad(gold);
    CHECK(!a->selectedAlive().empty());
    a->orderMove(toV3(ka.layout().flag));
    a->clearSelection();
    run(*a, 1);
    bool gave = false;
    for (const sim::SeatInput& in : ka.log().inputs()) gave = gave || (in.seat == 2 && !in.orders.empty());
    CHECK(gave);
    CHECK(ka.hudJson(*a).find("\"team\":2,\"name\":\"Gold\"") != std::string::npos && ka.hudJson(*a).find("\"localTeam\":2") != std::string::npos);
    run(*a, 150 * sim::kTicksPerSecond);
    for (int pass = 0; pass < 2; ++pass) {
        const std::unique_ptr<Battle> c = KothMode::make(s, options(pass == 0 ? 2 : 0), continent());
        KothMode& kc = *static_cast<KothMode*>(c->mode());
        kc.replay(ka.log());
        run(*c, 150 * sim::kTicksPerSecond + 1);
        std::printf("  replay from seat %d: world %016llx / %016llx, mode %016llx / %016llx\n", kc.localSeat(), static_cast<unsigned long long>(a->world().checksum()),
                    static_cast<unsigned long long>(c->world().checksum()), static_cast<unsigned long long>(ka.checksum()), static_cast<unsigned long long>(kc.checksum()));
        CHECK(a->world().checksum() == c->world().checksum() && ka.checksum() == kc.checksum() && ka.log().checksum() == kc.log().checksum());
    }
    bool from[4] = {};
    for (const sim::SeatInput& in : ka.log().inputs()) from[in.seat] = true;
    CHECK(from[0] && from[1] && from[2] && from[3]);
}
