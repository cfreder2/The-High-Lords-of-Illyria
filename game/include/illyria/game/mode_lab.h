#pragma once

// The Tactics Lab on the title menu (game/src/mode_lab.cpp): one drill of the lab's list (lab.h, drills()) played in a
// Battle. The scenario's ground is laid over the middle of an open field of the continent (sim::laidGround), its men are
// set out by the lab's own Fight in the battle's world and carded as squads, the side the player does not command takes
// the scenario's orders tick by tick, and the fight is called by the lab's own rule (Fight::over, result). His side is
// under his orders with every control a skirmish has. Watching: both sides take the scenario's orders.
//
// The battle waits at its first tick (Battle::setDeploying) so that he can read the two set-ups, and where the lesson is
// a choice of formation, make it; Battle::beginBattle starts the clock. One person, no seats, no log, nothing saved.

#include <memory>
#include <string>

#include "illyria/game/lab.h"
#include "illyria/game/mode.h"

namespace illyria::game {

struct LabOptions {
    int drill = 0;       // its place in lab::drills()
    uint64_t seed = 1;
    // The side he commands: 0 (A) or 1 (B); kOwn, the drill's own; kWatch, neither.
    static constexpr int kOwn = -2, kWatch = -1;
    int side = kOwn;
};

class LabMode : public BattleMode {
public:
    // The battle of a drill, set out and waiting; null when there is no such drill.
    static std::unique_ptr<Battle> make(const LabOptions& o, std::shared_ptr<const sim::Continent> continent);
    LabMode(const LabOptions& o, const lab::Drill& drill, const lab::Scenario& sc) : opt_(o), drill_(drill), sc_(sc) {}

    const char* id() const override { return "lab"; }
    void beforeStep(Battle& b, std::vector<sim::Command>& orders) override;
    void afterStep(Battle& b) override;
    int outcome() const override;
    uint64_t checksum() const override { return 0; }
    // {"lab":true,"drill":3,"drills":21,"name":..,"shows":..,"brief":..,"side":0,"watch":false,"choose":false,
    //  "a":"front and flank","b":"line holds","aLeft":6,"aStart":6,"bLeft":6,"bStart":6,"seconds":0,"over":false,
    //  "winner":"a","spread":{"fights":80,"won":68,"lost":12,"drawn":0,"q":[4,5,5],"left":5,"secs":17,"as":"front and flank"}}
    // (spread: the measured results for the side he commands, or watches from: the right way played by the scenario's own
    // orders; won, lost and the margin in men are that side's. None when it was not measured.)
    std::string hudJson(const Battle& b) const override;
    std::vector<ModeFlag> flags(const Battle&) const override { return {}; }

    // The side he commands (-1 watching), the middle of the field and how wide the two set-ups stand, for the camera.
    int side() const { return human_; }
    int view() const { return view_; }  // the side the camera stands behind: his, or the drill's own when he watches
    V3 middle() const { return middle_; }
    float span() const { return span_; }
    bool finished() const { return over_; }
    const lab::Result& result() const { return result_; }
    const lab::Fight& fight() const { return *fight_; }

private:
    LabOptions opt_;
    lab::Drill drill_;
    const lab::Scenario& sc_;
    std::unique_ptr<lab::Fight> fight_;
    int human_ = 0, view_ = 0;
    std::string group_, name_;  // the scenario fought (the drill's own; watching a choice of formation, the right one)
    V3 middle_{};
    float span_ = 60;
    bool over_ = false, stood_ = false;  // stood_: the men told to stand where they are, once it is over
    lab::Result result_;
};

}  // namespace illyria::game
