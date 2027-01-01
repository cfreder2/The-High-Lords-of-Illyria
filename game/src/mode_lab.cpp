// The Tactics Lab in a battle (mode_lab.h).
#include "illyria/game/mode_lab.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "illyria/game/battle.h"

namespace illyria::game {

std::unique_ptr<Battle> LabMode::make(const LabOptions& o, std::shared_ptr<const sim::Continent> continent) {
    const std::vector<lab::Drill>& all = lab::drills();
    if (o.drill < 0 || o.drill >= static_cast<int>(all.size())) return nullptr;
    const lab::Drill& drill = all[static_cast<size_t>(o.drill)];
    // Watching a drill whose lesson is a choice of formation: the right choice is what is shown (the scenario it is
    // measured beside), from the side that makes it.
    const bool shown = o.side == LabOptions::kWatch && drill.choose;
    const std::string group = shown ? drill.refGroup : drill.group, name = shown ? drill.refScenario : drill.scenario;
    const lab::Scenario* sc = lab::table().find(group, name);
    if (sc == nullptr) return nullptr;
    if (!continent) continent = std::make_shared<const sim::Continent>(Battle::kRegionSeed);
    // The open field of the continent (the Skirmish screen's "Open field"), and the scenario's ground over its middle.
    sim::Vec3 centre = continent->field();
    centre.z = continent->heightAt(centre.x, centre.y);
    auto b = std::make_unique<Battle>(o.seed, centre, std::move(continent), kMatchFarReachM, sc->ground);
    auto owned = std::make_unique<LabMode>(o, drill, *sc);
    LabMode& m = *owned;
    m.human_ = o.side == LabOptions::kOwn ? drill.side : std::clamp(o.side, -1, 1);
    const float mid = Battle::kWorldSize / 2;
    const lab::Placement at{mid, mid, 1, 0};
    // The side he commands (or watches from) is player 0, the battle's own side: raised first, in his colour.
    const int view = m.human_ >= 0 ? m.human_ : shown ? drill.refSide : drill.side;
    m.group_ = group, m.name_ = name;
    m.view_ = view;
    m.fight_ = std::make_unique<lab::Fight>(*sc, b->mutableWorld(), o.seed, view == 1, m.human_, &at);
    // Its men are the battle's squads: his side's first, named by their kind.
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int k = 0; k < 2; ++k) {
        const int sd = k == 0 ? view : 1 - view;
        int nth = 0;
        for (const lab::Fight::Squad& s : m.fight_->squads(sd)) {
            const bool many = m.fight_->squads(sd).size() > 1;
            const std::string name = std::string(sim::unitTypeName(s.spec->type)) + (many ? " " + std::to_string(++nth) : "");
            const int q = b->adoptSquad(name, s.owner, s.spec->type, s.men, s.form, V3{static_cast<float>(s.fx), static_cast<float>(s.fy), 0});
            // Watching: nobody's to order.
            if (m.human_ < 0) b->setForeign(static_cast<size_t>(q), true);
            for (sim::EntityId id : s.men) {
                const V3 p = toV3(b->world().findUnit(id)->pos);
                x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
            }
        }
    }
    m.middle_ = {(x0 + x1) / 2, (y0 + y1) / 2, 0};
    m.span_ = std::max(x1 - x0, y1 - y0);
    b->setLocalSide(m.fight_->player(view));
    b->setDeploying(true);
    b->setMode(std::move(owned));
    return b;
}

void LabMode::beforeStep(Battle& b, std::vector<sim::Command>& orders) {
    if (over_) {
        // Called: those still standing stop where they are and keep their places, so that the field can be looked at.
        // (They ran off after the broken, out of the picture.)
        if (stood_) return;
        stood_ = true;
        for (const sim::Unit& u : b.world().units()) {
            if (!u.alive() || u.routed) continue;
            sim::Command c;
            c.player = u.owner, c.unit = u.id, c.type = sim::Command::Type::Stop;
            orders.push_back(c);
            c.type = sim::Command::Type::SetStance, c.hold = true;
            orders.push_back(c);
        }
        return;
    }
    const std::vector<sim::Command> now = fight_->orders();
    orders.insert(orders.end(), now.begin(), now.end());
}

void LabMode::afterStep(Battle&) {
    if (over_) return;
    fight_->stepped();
    if (fight_->over()) {
        over_ = true;
        result_ = fight_->result();
    }
}

int LabMode::outcome() const {
    if (!over_) return 0;
    if (human_ < 0) return 1;
    return result_.winner == (human_ == 0 ? 'a' : 'b') ? 1 : 2;
}

std::string LabMode::hudJson(const Battle&) const {
    const lab::Result r = over_ ? result_ : fight_->result();
    char buf[900];
    std::snprintf(buf, sizeof buf,
                  "{\"lab\":true,\"drill\":%d,\"drills\":%zu,\"name\":\"%s\",\"shows\":\"%s\",\"brief\":\"%s\",\"side\":%d,\"watch\":%s,\"choose\":%s,\"a\":\"%s\",\"b\":\"%s\","
                  "\"aLeft\":%d,\"aStart\":%d,\"bLeft\":%d,\"bStart\":%d,\"seconds\":%d,\"limit\":%d,\"over\":%s,\"winner\":\"%c\"",
                  opt_.drill, lab::drills().size(), drill_.name.c_str(), drill_.shows.c_str(), drill_.brief.c_str(), view_, human_ < 0 ? "true" : "false",
                  drill_.choose && human_ == drill_.side ? "true" : "false", lab::sideWords(sc_, 0).c_str(), lab::sideWords(sc_, 1).c_str(), r.aLeft, r.aStart, r.bLeft, r.bStart,
                  static_cast<int>(r.seconds + 0.5), sc_.secs, over_ ? "true" : "false", r.winner);
    std::string s = buf;
    // What was measured for the side he commands (or watches from): on his drill's own side, the right way; on the other
    // side, or watching, this scenario as it is.
    const bool own = human_ == drill_.side;
    const std::string group = own ? drill_.refGroup : group_, name = own ? drill_.refScenario : name_;
    const int of = own ? drill_.refSide : view_;
    const lab::Scenario* ref = lab::table().find(group, name);
    if (const lab::Spread* sp = lab::spreadOf(group, name); sp != nullptr && ref != nullptr) {
        const bool a = of == 0;
        std::snprintf(buf, sizeof buf, ",\"spread\":{\"fights\":%d,\"won\":%d,\"lost\":%d,\"drawn\":%d,\"q\":[%d,%d,%d],\"left\":%d,\"secs\":%d,\"as\":\"%s\"}", sp->fights,
                      a ? sp->a : sp->b, a ? sp->b : sp->a, sp->draws, a ? sp->q1 : -sp->q3, a ? sp->q2 : -sp->q2, a ? sp->q3 : -sp->q1, a ? sp->aLeft : sp->bLeft, sp->secs,
                      lab::sideWords(*ref, a ? 0 : 1).c_str());
        s += buf;
    }
    return s + "}";
}

}  // namespace illyria::game
