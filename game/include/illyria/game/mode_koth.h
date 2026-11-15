#pragma once

// King of the Hill (game/src/mode_koth.cpp, the sites in mode_koth_sites.cpp; docs/GAME_DESIGN.md §4.5.2): two to four
// teams, each of one or more seats with an army bought from a points budget, and one neutral flag in a marked circle in
// the middle of a site whose every start is the same way from it on foot. Each second a team has unbroken men in the
// circle and no other team has any there, it scores a second of hold (sim::HoldRule); a man of another team in it
// contests it and nobody scores. The first team to the hold target wins; at the time limit the team that has held
// longest. A team cut down to under a fifth of its men is out: what is left breaks and flees (World::breakSide) and its
// clock stops; the last team in wins. (Men who break and run otherwise rally and come back: the circle is the battle.)

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "illyria/game/mode.h"
#include "illyria/sim/made_ground.h"
#include "illyria/sim/mode_rules.h"

namespace illyria::game {

// --- The sites (mode_koth_sites.cpp) -----------------------------------------

// A place to play King of the Hill: the flag in its middle and its starts, for 2, 3 or 4 teams where it takes them.
struct KothSite {
    enum class Kind : uint8_t { Ford, Isle, Vale, Ruin, Bridge, Hill, Glade };
    Kind kind = Kind::Hill;
    std::string name;
    std::string ground;    // one line on what the ground is
    sim::Vec3 centre;      // the battle's middle, continent coordinates
    uint8_t sides = 0;     // bit n: takes n teams (2, 3, 4)
    bool takes(int teams) const { return teams >= 2 && teams <= 4 && (sides >> teams & 1); }
};
const char* kothKindName(KothSite::Kind k);
// The sites, read from the continent: the Ford's isle where the continent has it, and the rest each on open ground
// clear of towns, water, roads, bridges and ruins, the flattest such places first.
std::vector<KothSite> kothSites(const sim::Continent& c);
// The ground a site lays for `teams` teams (false for the Ford: the continent's own fair ground).
bool kothGround(const KothSite& s, int teams, sim::SiteGround& out);
// Where the flag stands and where each team starts (their places round it, battle coordinates), on the battle's ground.
struct KothLayout {
    sim::Vec3 flag;
    std::array<sim::Vec3, 4> starts{};
};
KothLayout kothLayout(const KothSite& s, int teams, const sim::Region& r);
// Whether a start of the site is laid as a mirror image of the first (the long sites for four teams, laid by mirrors
// across and along them: their north-west and south-east starts), so that a team there stands and moves left for right.
bool kothMirrored(const KothSite& s, int teams, int start);
// The sites as JSON for the page's picker: [{"i","name","kind","ground","sides":[2,3,4]}].
std::string kothSitesJson(const std::vector<KothSite>& sites);
// The ways on foot of a battlefield for a column ten metres wide (no gap narrower than about that: a footbridge, a
// narrow ford, a breach in a wall). The footbridge rule: in a match every start reaches the flag (and the other starts)
// such a way, so nobody is forced through a gap a file wide; a place where one does not is not offered.
class WideWays {
public:
    explicit WideWays(const sim::Region& r);
    // A way from `from` to within `arriveM` of `to`.
    bool reaches(const sim::Vec3& from, const sim::Vec3& to, int32_t arriveM) const;

private:
    static constexpr int32_t kStep = 2, kHalf = 5;  // a point every 2 m; nothing closed within 5 m of it
    int32_t n_ = 0;
    std::vector<uint8_t> wide_;
    std::vector<sim::Fixed> floor_;
};

// --- The match ------------------------------------------------------------------

struct KothOptions {
    std::string place;
    int teams = 2;  // 2 to 4
    // Who sits where (SeatedMode::seatTeams). Unset (all empty): seat t plays team t, the first a person, the rest the computer.
    std::array<TeamSeat, sim::kMaxSeats> seats{};
    int localSeat = -1;
    // Where each team starts among the site's places (by team; not a shuffle of 0..teams-1: the default).
    std::array<int, 4> starts{0, 1, 2, 3};
    int budget = 36;
    std::vector<uint8_t> army;  // the local seat's picks (sim::squadOffers indices); empty: a balanced army
    int holdSeconds = 120;      // the hold that wins
    int timeLimitSeconds = 720; // 0: none
    uint64_t seed = 1;
};

class KothMode : public SeatedMode {
public:
    static constexpr sim::PlayerId kNobody = sim::HoldRule::kNobody;
    enum class Phase : uint8_t { Battle, Over };
    enum class End : uint8_t { None, Hold, Time, Rout };

    // The battle for a site: its ground laid (kothGround), the flag and every seat's army. Null for a site that does not
    // take that many teams.
    static std::unique_ptr<Battle> make(const KothSite& site, const KothOptions& o, std::shared_ptr<const sim::Continent> continent);
    KothMode(const KothSite& site, const KothOptions& o) : site_(site), opt_(o) {}

    const char* id() const override { return "koth"; }
    void beforeStep(Battle& b, std::vector<sim::Command>& orders) override { gather(b, orders); }
    void afterStep(Battle& b) override;
    int outcome() const override;
    uint64_t checksum() const override;
    std::string hudJson(const Battle& b) const override;
    std::vector<ModeFlag> flags(const Battle& b) const override;
    ModeRing ring() const override;
    std::string resultLine() const override;
    bool endsBattle() const override { return true; }

    Phase phase() const { return phase_; }
    End end() const { return end_; }
    const sim::HoldRule& hold() const { return hold_; }
    const KothLayout& layout() const { return layout_; }
    const KothSite& site() const { return site_; }
    int teams() const { return teams_; }
    sim::PlayerId winner() const { return winner_; }
    bool draw() const { return phase_ == Phase::Over && winner_ == kNobody; }
    int32_t elapsedTicks() const { return elapsed_; }
    int32_t strength(const Battle& b, sim::PlayerId team) const;
    // When an enemy last came into the circle while the local team held it (the HUD's alarm), or -1.
    int32_t alertTick() const { return alertTick_; }
    // The line the HUD shows the local team: "Hold the flag", "You hold: 1:12 of 3:00", "Contested", "Red holds: 0:40 of 3:00".
    std::string line() const;

private:
    void setUp(Battle& b);
    void think(Battle& b) override;
    void applyAction(Battle&, int, const sim::MatchAction&) override {}
    int placeOf(int team) const;
    // Where a team's bowmen shoot into the circle from: open, dry ground on its side within a bowshot, the higher the better.
    void choosePosts(Battle& b);

    KothSite site_;
    KothOptions opt_;
    KothLayout layout_;
    int teams_ = 2;
    Phase phase_ = Phase::Battle;
    End end_ = End::None;
    sim::HoldRule hold_;
    sim::PlayerId winner_ = kNobody;
    int32_t elapsed_ = 0;
    int32_t alertTick_ = -1;
    sim::PlayerId heldBy_ = kNobody;  // who held at the last step (presentation: the alarm)
    std::vector<sim::HostSquad> hosts_;
    std::vector<sim::PlayerId> out_;  // the teams out, in the order they were beaten
    std::array<std::vector<V3>, 4> posts_;  // by team: its bowmen's places
    std::array<int, 4> hand_{1, 1, 1, 1};   // by team: -1 where its start is the first's mirror image (kothMirrored)
};

}  // namespace illyria::game
