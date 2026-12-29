// Sound effects (game/src/sfx.cpp), their manifest (game/web/sfx/sounds.json)
// and the rendered files' stats (tools/sfx/synth); and the herald's casualty
// reports and the cries of the dying (game/src/voice.cpp).
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/sfx.h"
#include "illyria/game/voice.h"
#include "illyria/sim/region.h"
#include "illyria/sim/units.h"
#include "json.h"
#include "test.h"

extern const char* const kSfxManifest;  // sfx_manifest.cpp, generated
extern const char* const kSfxStats;

using namespace illyria::game;
using illyria::sim::UnitType;
using testjson::Json;
using testjson::Parser;
namespace sim = illyria::sim;

namespace {

const Json& parsed(const char* text) {
    static std::map<const char*, Json> cache;
    auto it = cache.find(text);
    if (it != cache.end()) return it->second;
    Parser p{text};
    Json j = p.value();
    CHECK(p.ok);
    return cache[text] = j;
}

sim::Fixed m(int64_t v) { return sim::Fixed::fromInt(v); }
const sim::Vec3 kEast{sim::Fixed::one(), sim::Fixed::zero(), sim::Fixed::zero()};
const sim::Vec3 kWest{-sim::Fixed::one(), sim::Fixed::zero(), sim::Fixed::zero()};

// A battle's continent, for the wind (any will do for the tests).
const Battle& scene() {
    static const Battle b(42);
    return b;
}

// Runs a world, listening at `at` from low down, and gathers the cues.
std::vector<SfxCue> listen(sim::World& w, const V3& at, int seconds, float zoom = 25, float rain = 0, Sfx* keep = nullptr) {
    Sfx local;
    Sfx& s = keep ? *keep : local;
    s.setListener(at, {1, 0, 0}, zoom);
    s.setRain(rain);
    std::vector<SfxCue> cues;
    for (int i = 0; i < seconds * sim::kTicksPerSecond; ++i) {
        w.step({});
        s.observe(w, 0, scene().continent(), scene().origin(), false);
        for (const SfxCue& c : s.take()) cues.push_back(c);
    }
    return cues;
}

int count(const std::vector<SfxCue>& cues, Sound s) {
    int n = 0;
    for (const SfxCue& c : cues) n += c.sound == s;
    return n;
}

}  // namespace

TEST(sfx_manifest_covers_every_sound_the_code_plays) {
    const Json& m = parsed(kSfxManifest);
    std::set<std::string> cats, ids;
    for (const Json& c : m["categories"].items) cats.insert(c["id"].str);
    std::map<std::string, const Json*> byId;
    for (const Json& s : m["sounds"].items) {
        CHECK(ids.insert(s["id"].str).second);
        byId[s["id"].str] = &s;
        CHECK(cats.count(s["category"].str) == 1);
        CHECK(!s["title"].str.empty() && !s["when"].str.empty() && !s["record"].str.empty() && !s["behaviour"].str.empty());
        const size_t n = s["files"].items.size();
        CHECK(n >= 1 && n == static_cast<size_t>(s["variants"].number));
        for (size_t i = 0; i < n; ++i) CHECK(s["files"].items[i].str == "sfx/" + s["id"].str + "_" + std::to_string(i + 1) + ".mp3");
        const std::string by = s["emitted_by"].str;
        CHECK(by == "game" || by == "page" || by == "future" || by == "ambience" || by == "hook");
        // The loops the ambience fades (Ambience in sfx.h, set by sfx.js), and nothing else, are "ambience".
        CHECK((by == "ambience") == (s["behaviour"].str.rfind("loop", 0) == 0 && s["id"].str != "snd_amb_subterranean_rumble"));
        // One-shots have variety; loops are one long seamless file.
        if (s["behaviour"].str.rfind("loop", 0) == 0) CHECK(n == 1);
        else if (by == "game" && s["id"].str.find("state_") == std::string::npos) CHECK(n >= (s["id"].str.find("_ui_") != std::string::npos || s["id"].str.find("_conq_") != std::string::npos ? 1u : 3u) && n <= 6);
    }
    // Every sound the code asks for is there, and every "game" sound is one the code asks for.
    std::set<std::string> code;
    for (int i = 0; i < kSoundCount; ++i) {
        const std::string id = soundName(static_cast<Sound>(i));
        code.insert(id);
        CHECK(byId.count(id) == 1);
        if (byId.count(id)) CHECK((*byId[id])["emitted_by"].str == "game" || (*byId[id])["emitted_by"].str == "hook");
    }
    for (const auto& [id, s] : byId)
        if (((*s)["emitted_by"].str == "game" || (*s)["emitted_by"].str == "hook") && !code.count(id)) {
            std::printf("  in the manifest but never played: %s\n", id.c_str());
            CHECK(false);
        }
    // The ambience loops the page fades (sfx.js) are there too.
    for (const char* loop : {"snd_amb_wind_mountain", "snd_amb_wind_valley", "snd_amb_swamp_insects", "snd_amb_carrion_flies",
                             "snd_amb_war_drums", "snd_amb_rain_light", "snd_amb_rain_heavy", "snd_ui_click", "snd_ui_page_turn"})
        CHECK(byId.count(loop) == 1);
    for (const char* loop : kLayerNames) CHECK(byId.count(loop) == 1 && (*byId[loop])["emitted_by"].str == "ambience");
    // The numbers both players mix by.
    for (const char* key : {"strips", "fade_ms", "lowpass_near_hz", "lowpass_far_hz", "reverb_near", "reverb_far", "loop_gain"}) CHECK(m["mix"][key].number > 0);
}

TEST(rendered_sound_files_are_neither_silent_nor_clipped) {
    const Json& m = parsed(kSfxManifest);
    const Json& stats = parsed(kSfxStats);
    int files = 0;
    double bytes = 0;
    for (const Json& s : m["sounds"].items) {
        const bool loop = s["behaviour"].str.rfind("loop", 0) == 0;
        for (const Json& f : s["files"].items) {
            const Json& st = stats[f.str];
            CHECK(st.type == Json::Type::Object);
            if (st.type != Json::Type::Object) {
                std::printf("  no stats for %s\n", f.str.c_str());
                continue;
            }
            ++files;
            bytes += st["bytes"].number;
            CHECK(st["peak_db"].number <= -0.5);                         // no clipping
            CHECK(st["lufs"].number > -45);                              // not silent
            CHECK(std::abs(st["dc"].number) < 0.01);                     // no DC offset
            CHECK(st["seconds"].number >= 0.04 && st["seconds"].number <= (loop ? 21 : 12));  // (the day's air is a 20 s loop)
            if (loop) CHECK(st["loop_seconds"].number > 2);
            else CHECK(st["seconds"].number <= 9);                       // one-shots stay short (phones)
        }
    }
    std::printf("  %d sound files, %.2f MB\n", files, bytes / 1e6);
    CHECK(bytes < 6e6);
}

TEST(a_battle_sounds_sensibly_without_turning_to_noise) {
    Battle b(42);
    b.chargeAll();
    std::vector<SfxCue> cues;
    const int seconds = 150;
    V3 at = b.squadCentre(b.squads().front());
    for (int i = 0; i < seconds * 10; ++i) {
        // The camera on the fiercest fighting, low down.
        V3 hot;
        if (i % 10 == 0 && b.hotSpot(hot)) at = hot;
        b.sfx().setListener(at, {1, 0, 0}, 40);
        b.advance(0.1);
        for (const SfxCue& c : b.sfx().take()) cues.push_back(c);
    }
    std::map<std::string, int> bySound;
    std::map<uint32_t, int> perTick;
    int perMinute[3] = {0, 0, 0};
    std::map<int, uint32_t> last;
    int tooSoon = 0;
    for (const SfxCue& c : cues) {
        ++bySound[soundName(c.sound)];
        ++perTick[c.tick];
        perMinute[std::min<uint32_t>(c.tick / (60 * sim::kTicksPerSecond), 2)]++;
        const int i = static_cast<int>(c.sound);
        if (last.count(i) && c.tick - last[i] < 2 && c.sound != Sound::GateBreak && c.sound != Sound::SatchelBlast &&
            c.sound != Sound::FireballBlast)
            ++tooSoon;
        last[i] = c.tick;
        CHECK(c.gain > 0 && c.gain <= 1);
        CHECK(c.pan >= -1 && c.pan <= 1);
    }
    int busiest = 0;
    for (const auto& [t, n] : perTick) busiest = std::max(busiest, n);
    std::printf("  %zu cues in %d s (%d, %d, %d a minute), %d held back; busiest tick %d:\n   ", cues.size(), seconds, perMinute[0],
                perMinute[1], perMinute[2], b.sfx().dropped(), busiest);
    for (const auto& [k, n] : bySound) std::printf(" %s %d", k.c_str() + 4, n);
    std::printf("\n");
    CHECK(busiest <= 8);  // (five, and the grave ones that are always heard)
    CHECK(tooSoon == 0);
    for (int n : perMinute) CHECK(n <= 60 * 24 + 8);  // a busy battle, never more than the channels carry (24 a second)
    CHECK(bySound.size() >= 8);
    CHECK(b.sfx().dropped() > 0);  // more happened than was played
    CHECK(count(cues, Sound::SwordSwing) + count(cues, Sound::HeavySwing) > 0);
    CHECK(count(cues, Sound::BodyFall) + count(cues, Sound::BodyFallArmor) + count(cues, Sound::BonesCollapse) > 0);
}

// Horse riding into foot is heard as it strikes, as a crash or two and not one for every rider; foot meeting foot is not.
TEST(a_charge_striking_home_is_heard_as_a_crash) {
    const auto crashes = [](UnitType attackers, int& charges) {
        sim::World w(sim::WorldConfig{});
        for (int i = 0; i < 10; ++i) w.spawnUnit(0, {m(0), m(i * 2), m(0)}, kEast, sim::unitStats(attackers));
        for (int i = 0; i < 10; ++i) w.spawnUnit(1, {m(28), m(i * 2), m(0)}, kWest, sim::unitStats(UnitType::LightInfantry));
        Sfx s;
        s.setListener({24, 10, 0}, {1, 0, 0}, 25);
        std::vector<SfxCue> heard;
        charges = 0;
        for (int i = 0; i < 20 * sim::kTicksPerSecond; ++i) {
            w.step({});
            for (const sim::TacticEvent& t : w.tactics()) charges += t.kind == sim::TacticEvent::Kind::Charge;
            s.observe(w, 0, scene().continent(), scene().origin(), false);
            for (const SfxCue& c : s.take())
                if (c.sound == Sound::ChargeImpact) heard.push_back(c);
        }
        return heard;
    };
    int charges = 0;
    const std::vector<SfxCue> horse = crashes(UnitType::HeavyCavalry, charges);
    std::printf("  %d charges, %zu crashes\n", charges, horse.size());
    CHECK(charges > 0);
    CHECK(!horse.empty());
    CHECK(static_cast<int>(horse.size()) <= charges);
    for (size_t i = 1; i < horse.size(); ++i) CHECK(horse[i].tick - horse[i - 1].tick >= static_cast<uint32_t>(5 * sim::kTicksPerSecond));
    CHECK(crashes(UnitType::HeavyInfantry, charges).empty());
}

TEST(only_what_is_in_earshot_is_heard) {
    sim::World w(sim::WorldConfig{});
    for (int i = 0; i < 6; ++i) w.spawnUnit(0, {m(0), m(i * 2), m(0)}, kEast, sim::unitStats(UnitType::Archers));
    for (int i = 0; i < 6; ++i) w.spawnUnit(1, {m(50), m(i * 2), m(0)}, kWest, sim::unitStats(UnitType::LightInfantry));
    const std::vector<SfxCue> far = listen(w, {900, 900, 0}, 20, 40);
    CHECK(far.empty());
}

// A man taken out of the world (the conquest's fights put men in it and take them out) is no casualty, no body for the
// flies, and no voice; and the next man to take his place has none of his past (what he was last tick, when he last spoke).
TEST(a_man_taken_out_of_the_world_is_no_casualty_no_fly_and_no_voice_and_his_place_has_no_past) {
    sim::World w(sim::WorldConfig{});
    std::vector<sim::EntityId> mine;
    for (int i = 0; i < 10; ++i) mine.push_back(w.spawnUnit(0, {m(0), m(i * 2), m(0)}, kEast, sim::unitStats(UnitType::LightInfantry)));
    for (int i = 0; i < 4; ++i) w.spawnUnit(1, {m(300), m(i * 2), m(0)}, kWest, sim::unitStats(UnitType::LightInfantry));
    Voice v(0);
    v.setListener({0, 10, 0}, {1, 0, 0}, 30);
    const auto hear = [&](int ticks) {
        std::vector<VoiceCue> out;
        for (int i = 0; i < ticks; ++i) {
            w.step({});
            v.observe(w, 0);
            for (const VoiceCue& c : v.take()) out.push_back(c);
        }
        return out;
    };
    hear(2);
    // Eight of the ten are taken out of the world (not killed): the herald has no casualties to report.
    for (int i = 0; i < 8; ++i) w.removeUnit(mine[static_cast<size_t>(i)]);
    for (const VoiceCue& c : hear(10 * sim::kTicksPerSecond)) {
        CHECK(c.situation != Situation::Casualties && c.situation != Situation::SevereCasualties && c.situation != Situation::TotalCasualties);
        CHECK(c.speaker == sim::kNoEntity || w.findUnit(c.speaker) != nullptr);  // (nobody speaks who is not in the world)
    }

    // The flies: bodies near the view draw them; the same bodies taken out of the world do not.
    const auto flies = [](bool removeThem) {
        sim::World f(sim::WorldConfig{});
        std::vector<sim::EntityId> ids;
        for (int i = 0; i < 14; ++i) {
            sim::UnitStats frail = sim::unitStats(UnitType::LightInfantry);
            frail.maxHp = 1;
            frail.aggroRange = sim::Fixed::zero();
            ids.push_back(f.spawnUnit(1, {m(4), m(i), m(0)}, kWest, frail));
        }
        for (int i = 0; i < 14; ++i) f.launchPart(sim::RemainKind::Head, 0, {m(-1), m(i), sim::Fixed::fromRatio(6, 5)}, {m(14), m(0), sim::Fixed::one()});
        for (int i = 0; i < 3 * sim::kTicksPerSecond; ++i) f.step({});
        int fallen = 0;
        for (sim::EntityId id : ids) fallen += !f.findUnit(id)->alive();
        CHECK(fallen > 6);
        if (removeThem)
            for (sim::EntityId id : ids) f.removeUnit(id);
        Sfx s;
        listen(f, {4, 7, 0}, 30, 20, 0, &s);
        return s.ambience().flies;
    };
    CHECK(flies(false) > 0);
    CHECK(flies(true) == 0);

    // The place he left, given to another the same tick: that man was not seen to be wounded, to have won a kill, or to
    // have spoken. A cue for him is a cue for a man who is there (kills and wounds count from the day he comes).
    sim::World r(sim::WorldConfig{});
    const sim::EntityId old = r.spawnUnit(0, {m(0), m(0), m(0)}, kEast, sim::unitStats(UnitType::LightInfantry));
    r.spawnUnit(1, {m(300), m(0), m(0)}, kWest, sim::unitStats(UnitType::LightInfantry));
    Voice rv(0);
    rv.setListener({0, 0, 0}, {1, 0, 0}, 30);
    const auto hearR = [&](int ticks) {
        std::vector<VoiceCue> out;
        for (int i = 0; i < ticks; ++i) {
            r.step({});
            rv.observe(r, 0);
            for (const VoiceCue& c : rv.take()) out.push_back(c);
        }
        return out;
    };
    hearR(2);
    r.removeUnit(old);
    const sim::EntityId next = r.spawnUnit(0, {m(0), m(0), m(0)}, kEast, sim::unitStats(UnitType::LightInfantry));
    CHECK(next == old);
    r.restoreUnit(next, 5, 9, sim::kMoraleFull);  // five hit points of his thirty-odd and nine kills: he comes wounded and proven
    for (const VoiceCue& c : hearR(3 * sim::kTicksPerSecond)) CHECK(c.speaker != next || (c.situation != Situation::Wounded && c.situation != Situation::Kill && c.situation != Situation::VetKill));
}

namespace {
// Two lines at grips for `seconds` of game time at a game speed, heard from the middle of them.
struct Heard {
    std::vector<SfxCue> cues;
    int most = 0;  // the most in any second of real time
};
}  // namespace
