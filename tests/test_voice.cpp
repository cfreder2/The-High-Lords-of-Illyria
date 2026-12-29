// Voiced lines (game/src/voice.cpp) and their manifest (game/web/voice/lines.json).
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/mode.h"
#include "illyria/game/mode_sandbox.h"
#include "illyria/game/voice.h"
#include "illyria/sim/region.h"
#include "json.h"
#include "test.h"

extern const char* const kVoiceManifest;  // voice_manifest.cpp, generated

using namespace illyria::game;
using illyria::sim::UnitType;
using testjson::Json;
using testjson::Parser;

namespace {

const Json& manifest() {
    static const Json m = [] {
        Parser parser{kVoiceManifest};
        Json j = parser.value();
        CHECK(parser.ok);
        return j;
    }();
    return m;
}

const Json* findSet(const std::string& id) {
    for (const Json& s : manifest()["sets"].items)
        if (s["id"].str == id) return &s;
    return nullptr;
}

size_t linesFor(const Json& set, const std::string& situation) {
    for (const Json& s : set["situations"].items)
        if (s["id"].str == situation) return s["lines"].items.size();
    return 0;
}

}  // namespace

TEST(voice_manifest_has_lines_for_everything_the_code_says) {
    const Json& m = manifest();
    CHECK(m["sets"].items.size() == static_cast<size_t>(kVoiceSetCount));
    int missing = 0, total = 0;
    for (int v = 0; v < kVoiceSetCount; ++v) {
        const VoiceSet vs = static_cast<VoiceSet>(v);
        const Json* set = findSet(voiceSetName(vs));
        CHECK(set != nullptr);
        if (!set) continue;
        const Json* fallback = set->operator[]("fallback").type == Json::Type::String ? findSet((*set)["fallback"].str) : nullptr;
        for (int s = 0; s < kSituationCount; ++s) {
            const Situation sit = static_cast<Situation>(s);
            const size_t own = linesFor(*set, situationName(sit));
            if (!voices(vs, sit)) {
                CHECK(own == 0);  // lines nobody would ever hear
                continue;
            }
            const size_t n = own > 0 ? own : fallback ? linesFor(*fallback, situationName(sit)) : 0;
            if (n == 0) {
                std::printf("  no lines: %s %s\n", voiceSetName(vs), situationName(sit));
                ++missing;
            }
            if (own > 0) CHECK(own >= 3 && own <= 5);  // variety, but not too much to record
        }
        for (const Json& s : (*set)["situations"].items) total += static_cast<int>(s["lines"].items.size());
    }
    CHECK(missing == 0);
    std::printf("  %d lines in %d voices\n", total, kVoiceSetCount);
}

TEST(voice_manifest_lines_are_well_formed) {
    const Json& m = manifest();
    std::set<std::string> known, ids, files;
    for (int s = 0; s < kSituationCount; ++s) known.insert(situationName(static_cast<Situation>(s)));
    // The manifest's situations are the code's, in its order and with its priorities.
    CHECK(m["situations"].items.size() == static_cast<size_t>(kSituationCount));
    for (size_t i = 0; i < m["situations"].items.size() && i < static_cast<size_t>(kSituationCount); ++i) {
        const Json& s = m["situations"].items[i];
        CHECK(s["id"].str == situationName(static_cast<Situation>(i)));
        CHECK(static_cast<int>(s["priority"].number) == priorityOf(static_cast<Situation>(i)));
    }
    for (const Json& set : m["sets"].items) {
        CHECK(!set["casting"].str.empty());
        for (const Json& s : set["situations"].items) {
            CHECK(known.count(s["id"].str) == 1);
            CHECK(!s["note"].str.empty());
            int n = 0;
            for (const Json& line : s["lines"].items) {
                ++n;
                const std::string file = "voice/" + set["id"].str + "/" + s["id"].str + "_" + std::to_string(n) + ".mp3";
                CHECK(line["file"].str == file);
                CHECK(!line["text"].str.empty() && line["text"].str.size() < 60);
                CHECK(ids.insert(line["id"].str).second);
                CHECK(files.insert(file).second);
            }
        }
    }
    // A kind's own voice falls back to its family's, where the lines it has not got yet are.
    for (int v = 0; v < kVoiceSetCount; ++v) {
        const VoiceSet vs = static_cast<VoiceSet>(v);
        const Json* set = findSet(voiceSetName(vs));
        if (set && voiceFamily(vs) != vs) CHECK((*set)["fallback"].str == voiceSetName(voiceFamily(vs)));
    }
    // Every kind of soldier has a voice the manifest knows.
    for (int t = 0; t < illyria::sim::kUnitTypeCount; ++t) CHECK(findSet(voiceSetName(voiceSetOf(static_cast<UnitType>(t)))));
}

namespace {
struct Heard {
    std::vector<VoiceCue> cues;
    void take(Battle& b) {
        for (const VoiceCue& c : b.voice().take()) cues.push_back(c);
    }
    bool has(Situation s) const {
        for (const VoiceCue& c : cues)
            if (c.situation == s) return true;
        return false;
    }
};
}  // namespace

TEST(orders_are_answered_by_one_of_those_ordered) {
    Battle b(42);
    Heard h;
    b.selectSquad(1);  // the Grey Watch
    h.take(b);
    CHECK(h.cues.size() == 1);
    CHECK(h.has(Situation::Selected));
    CHECK(b.squadOf(h.cues.front().speaker) == 1);
    CHECK(voiceFamily(h.cues.front().set) == VoiceSet::Soldier);
    b.orderMove(b.squadCentre(b.squads()[1]) + V3{0, 30, 0});
    h.take(b);
    CHECK(h.has(Situation::Move));
    // The hero answers for the army.
    b.chargeAll();
    h.take(b);
    CHECK(h.has(Situation::Charge));
    CHECK(h.cues.back().set == VoiceSet::Hero);
    CHECK(!h.cues.back().enemy);
}

// The player's men killed fast enough to pass all three marks within a second or two.
TEST(the_herald_never_talks_over_himself) {
    const auto continent = std::make_shared<const illyria::sim::Continent>(Battle::kRegionSeed);
    const std::unique_ptr<Battle> match = makeMatch("sandbox", "{\"place\":0}", battlePlaces(*continent), continent);
    CHECK(match != nullptr);
    if (!match) return;
    Battle& b = *match;
    SandboxMode& m = static_cast<SandboxMode&>(*b.mode());
    const V3 at = b.zoneCentre();
    // Men who die at a touch, so that they fall in a heap.
    for (UnitType t : {UnitType::LightInfantry, UnitType::HeavyInfantry}) m.tune(b, t, "{\"hp\":1}");
    m.spawn(b, UnitType::LightInfantry, 0, 16, at + V3{-10, 0, 0});
    m.spawn(b, UnitType::Berserker, 1, 48, at + V3{14, 0, 0});
    m.setFights(0, true);
    m.setFights(1, true);
    Heard h;
    for (int i = 0; i < 160; ++i) {
        b.advance(0.25);
        h.take(b);
    }
    std::vector<VoiceCue> reports;
    for (const VoiceCue& c : h.cues)
        if (c.set == VoiceSet::Herald) reports.push_back(c);
    for (const VoiceCue& c : reports) std::printf("  %s at %.1f s\n", situationName(c.situation), static_cast<double>(c.tick) / illyria::sim::kTicksPerSecond);
    CHECK(reports.size() >= 2);
    for (size_t i = 1; i < reports.size(); ++i) CHECK(reports[i].tick - reports[i - 1].tick >= 3u * illyria::sim::kTicksPerSecond);
}

// What the ground does to men they say themselves (no word is written over the field): the ones above, and the ones below.
TEST(men_on_a_slope_shout_about_the_high_ground) {
    using namespace illyria::sim;
    MadeGround g;
    g.slopes.push_back({-24, 24, 125});  // rising eastward, 1 in 8
    WorldConfig cfg;
    cfg.region = makeGround(g);
    const int mid = g.metres / 2;
    World w(cfg);
    const auto m = [](int v) { return Fixed::fromInt(v); };
    for (int i = 0; i < 6; ++i) {
        w.spawnUnit(0, {m(mid + 4), m(mid - 5 + 2 * i), m(0)}, {m(-1), m(0), m(0)}, unitStats(UnitType::LightInfantry));
        w.spawnUnit(1, {m(mid - 4), m(mid - 5 + 2 * i), m(0)}, {m(1), m(0), m(0)}, unitStats(UnitType::HeavyInfantry));
    }
    Voice voice(0);
    bool high = false, low = false;
    for (int i = 0; i < 25 * kTicksPerSecond; ++i) {
        w.step({});
        voice.observe(w, 0);
        for (const VoiceCue& c : voice.take()) {
            high = high || (c.situation == Situation::HighGround && c.side == 0);
            low = low || (c.situation == Situation::LowGround && c.side == 1);
            CHECK(!(c.situation == Situation::HighGround && c.side == 1));
        }
    }
    CHECK(high);
    CHECK(low);
}
