// Soldiers as models (game/render/skinned.h): the shipped file is whole and has every clip the game plays at the
// length it should have; a damaged one is refused; a man goes from pose to pose without a jump.

#include <cstring>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "illyria/game/gmath.h"
#include "illyria/sim/units.h"
#include "skinned.h"
#include "motion.h"
#include "test.h"

using namespace illyria::game;
namespace sim = illyria::sim;

#ifdef ILLYRIA_WEB_DIR
namespace {

std::vector<uint8_t> file(const std::string& unit = "light_infantry") {
    std::ifstream f(ILLYRIA_WEB_DIR "/models/" + unit + ".bin", std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// How far apart two poses are: the furthest any bone's place is from itself.
float apart(const std::vector<float>& a, const std::vector<float>& b) {
    float most = 0;
    for (size_t i = 3; i < a.size(); i += 4) most = std::max(most, std::fabs(a[i] - b[i]));
    return most;
}

}  // namespace

TEST(every_soldier_model_has_every_clip_the_game_plays) {
    for (const char* unit : {"light_infantry", "archers", "light_cavalry", "heavy_cavalry", "giants", "minotaurs", "hero", "dwarf_grenadier", "journeyman", "berserker", "heavy_infantry", "pikemen", "warrior", "wizards", "devils", "demons", "unicorns", "hyena"}) {
        const std::vector<uint8_t> bytes = file(unit);
        skinned::Model m;
        const bool whole = skinned::parse(bytes.data(), bytes.size(), m);
        if (!whole) std::printf("%s: not a soldier model\n", unit);
        CHECK(whole);
        CHECK(m.lods.size() == 4);
        for (size_t i = 1; i < m.lods.size(); ++i) CHECK(m.lods[i].indices.size() < m.lods[i - 1].indices.size());
        for (const char* name : {"idle", "walk", "run", "attack", "flinch", "die_back", "die_front", "die_crumple", "die_burn", "celebrate"}) {
            const int c = m.find(name);
            CHECK(c >= 0 && m.clips[static_cast<size_t>(c)].name == name);
        }
        // What is not cast in a clip of its own is stood in for, as on a sheet; the light horse have their throw.
        CHECK((m.find("throw") == m.find("attack")) == (std::string(unit) != "light_cavalry" && std::string(unit) != "hyena"));
        CHECK(m.find("no such clip") == -1);
        // His sheet lists no clips, so his model must say how far a stride takes him.
        const std::string kind = unit;
        if (kind == "heavy_infantry" || kind == "pikemen" || kind == "warrior" || kind == "wizards" || kind == "devils" || kind == "demons" || kind == "unicorns")
            for (const char* name : {"walk", "run"}) CHECK(m.clips[static_cast<size_t>(m.find(name))].stride > 0.1f);
    }
}

// The clip a man on foot moves in at his own pace in the battle was made for about that pace: a walk hurried half as fast
// again scuttles, a run slowed by a third floats. (Models: tools/models/soldiers/units/*.json "pace"; pace: units.cpp.)
TEST(every_foot_soldier_strides_at_his_own_pace) {
    using T = sim::UnitType;
    const std::pair<T, const char*> kinds[] = {
        {T::LightInfantry, "light_infantry"}, {T::HeavyInfantry, "heavy_infantry"}, {T::Archers, "archers"}, {T::Pikemen, "pikemen"},
        {T::Dwarves, "dwarves"}, {T::DwarfGrenadier, "dwarf_grenadier"}, {T::Giants, "giants"}, {T::Minotaurs, "minotaurs"}, {T::Wizards, "wizards"},
        {T::Devils, "devils"}, {T::Demons, "demons"}, {T::Undead, "undead"}, {T::Wight, "wight"}, {T::Ghost, "ghost"}, {T::Bear, "bear"}, {T::Archons, "archons"}, {T::Hero, "hero"}, {T::Journeyman, "journeyman"},
        {T::Warrior, "warrior"}, {T::Berserker, "berserker"}};
    for (const auto& [type, unit] : kinds) {
        const std::vector<uint8_t> bytes = file(unit);
        skinned::Model m;
        CHECK(skinned::parse(bytes.data(), bytes.size(), m));
        const auto pace = [&](const char* name) {
            const skinned::Clip& c = m.clips[static_cast<size_t>(m.find(name))];
            return c.stride / c.seconds;
        };
        const float walk = pace("walk"), run = pace("run");
        const float speed = static_cast<float>(sim::unitStats(type).moveSpeed.toDouble());
        const float shown = motion::runs(false, speed, std::sqrt(walk * run)) ? run : walk;
        const bool fits = shown > 0 && speed / shown > 0.85f && speed / shown < 1.18f;
        if (!fits) std::printf("%s: goes at %.2f, his clip at %.2f (walk %.2f, run %.2f)\n", unit, speed, shown, walk, run);
        CHECK(fits);
    }
}

// ... and flat out he has a clip for that pace too: his run, or a sprint where his run is his everyday jog.
TEST(every_runner_has_a_clip_as_fast_as_he_runs) {
    using T = sim::UnitType;
    const std::pair<T, const char*> kinds[] = {
        {T::LightInfantry, "light_infantry"}, {T::HeavyInfantry, "heavy_infantry"}, {T::Archers, "archers"}, {T::Pikemen, "pikemen"},
        {T::DwarfGrenadier, "dwarf_grenadier"}, {T::Giants, "giants"}, {T::Minotaurs, "minotaurs"}, {T::Devils, "devils"}, {T::Demons, "demons"},
        {T::Hero, "hero"}, {T::Journeyman, "journeyman"}, {T::Warrior, "warrior"}, {T::Berserker, "berserker"}};
    for (const auto& [type, unit] : kinds) {
        const std::vector<uint8_t> bytes = file(unit);
        skinned::Model m;
        CHECK(skinned::parse(bytes.data(), bytes.size(), m));
        const skinned::Clip& c = m.clips[static_cast<size_t>(m.find("sprint"))];
        const float speed = static_cast<float>(sim::unitStats(type).runSpeed.toDouble()), shown = c.stride / c.seconds;
        const bool fits = speed / shown > 0.88f && speed / shown < 1.13f;
        if (!fits) std::printf("%s: runs at %.2f, his %s at %.2f\n", unit, speed, c.name.c_str(), shown);
        CHECK(fits);
    }
}

// Each man bears himself his own way (skinned::carry), and is still whole: his feet where they were, what he holds in his
// hand, no joint pulled apart; and no two are alike.
TEST(no_two_men_walk_alike_and_none_comes_apart) {
    using namespace skinned;
    for (const char* unit : {"light_infantry", "archers", "heavy_infantry", "pikemen", "berserker", "giants", "hero", "wizards", "light_cavalry", "unicorns"}) {
        const std::vector<uint8_t> bytes = file(unit);
        Model m;
        CHECK(parse(bytes.data(), bytes.size(), m));
        const int walk = m.find("walk");
        std::vector<float> plain(static_cast<size_t>(m.bones) * kPoseFloats), mine, first;
        const auto place = [&](const std::vector<float>& pose, int bone, const float* p) {
            const float* b = &pose[static_cast<size_t>(bone) * kPoseFloats];
            return illyria::game::V3{b[0] * p[0] + b[1] * p[1] + b[2] * p[2] + b[3], b[4] * p[0] + b[5] * p[1] + b[6] * p[2] + b[7],
                                     b[8] * p[0] + b[9] * p[1] + b[10] * p[2] + b[11]};
        };
        float differ = 0, apart = 0, slid = 0;
        for (uint32_t id = 1; id <= 60; ++id) {
            const Manner own = mannerOf(id);
            CHECK(own.size > 0.92f && own.size < 1.08f && own.phase >= 0 && own.phase < 1);
            const float share = static_cast<float>(id % 10) / 10;
            m.sample(walk, share * m.clips[static_cast<size_t>(walk)].seconds, plain.data());
            mine = plain;
            Bearing b;
            b.stirring = 1, b.beat = share, b.blown = id % 7 == 0 ? 1.0f : 0.0f, b.hurt = id % 5 == 0 ? 1.0f : 0.0f, b.now = static_cast<float>(id);
            carry(m, own, b, mine.data());
            for (int part = 0; part < kParts; ++part) {
                if (!(m.parts & bit(part))) continue;
                const int up = hangsFrom(m, part), root = m.rootOf[part];
                const float* joint = m.cuts[static_cast<size_t>(root)].joint;
                // A limb's joint, by its own bone and by the nearest bone of what it hangs from: no further apart than before.
                if (up < 0) continue;
                float was = 1e9f, is = 1e9f;
                for (int k = 0; k < m.bones; ++k)
                    if (m.cuts[static_cast<size_t>(k)].part == up) {
                        was = std::min(was, (place(plain, k, joint) - place(plain, root, joint)).length());
                        is = std::min(is, (place(mine, k, joint) - place(mine, root, joint)).length());
                    }
                apart = std::max(apart, (is - was) / m.height);
            }
            if (!m.above.empty())
                for (const int leg : {kShinL, kShinR}) {
                    const int root = m.rootOf[leg];
                    const float* joint = m.cuts[static_cast<size_t>(root)].joint;
                    slid = std::max(slid, (place(mine, root, joint) * (1 / own.size) - place(plain, root, joint)).length() / m.height);
                }
            if (id == 1) first = mine;
            else if (id % 10 == 1) differ = std::max(differ, ::apart(first, mine) / m.height);
        }
        const bool good = apart < 0.02f && slid < 0.05f && differ > 0.02f;
        if (!good) std::printf("%s: %.3f apart, knees %.3f off, %.3f between two men\n", unit, apart, slid, differ);
        CHECK(good);
    }
}

// Men at their ease: each foot soldier has several ways to stand and to fidget; a rank is not all of one mind, and nobody
// keeps to one for ever or leaps into the next; with a foe about they all stand on guard.
TEST(a_rank_at_ease_is_not_a_row_of_statues) {
    for (const char* unit : {"light_infantry", "archers", "giants", "minotaurs", "hero", "dwarf_grenadier", "journeyman", "berserker", "heavy_infantry", "pikemen", "warrior", "wizards", "devils", "demons", "undead", "archons"}) {
        skinned::Model m;
        const std::vector<uint8_t> bytes = file(unit);
        CHECK(skinned::parse(bytes.data(), bytes.size(), m));
        CHECK(m.stands.size() >= 2 && m.fidgets.size() >= 4);
        const int idle = m.find("idle");
        std::set<int> now, his;
        for (uint32_t id = 0; id < 40; ++id) {
            now.insert(skinned::standing(m, id, 100, false).clip);
            CHECK(skinned::standing(m, id, 100, true).clip == idle);
        }
        CHECK(now.size() >= 3);
        skinned::Stance last = skinned::standing(m, 7, 0, false);
        for (int i = 1; i < 30 * 180; ++i) {
            const skinned::Stance s = skinned::standing(m, 7, static_cast<float>(i) / 30, false);
            const skinned::Clip& c = m.clips[static_cast<size_t>(s.clip)];
            his.insert(s.clip);
            CHECK(c.standing && s.at >= 0 && s.at <= c.seconds);
            if (s.clip == last.clip) {
                float on = s.at - last.at;
                if (on < 0 && c.loop) on += c.seconds;
                CHECK(on >= 0 && on < 0.06f);
            } else if (!c.loop) {
                CHECK(s.at < 0.05f);  // a fidget from its beginning
            }
            last = s;
        }
        CHECK(his.size() >= 4);
    }
}

// Hair that is the man's own (hair3d.py): there to be coloured on every kind that shows any, and the archers' choice of how to wear it.
TEST(those_who_show_their_hair_have_it_marked) {
    for (const char* unit : {"archers", "light_infantry", "pikemen", "warrior", "journeyman", "berserker", "giants", "wizards", "dwarf_grenadier"}) {
        skinned::Model m;
        const std::vector<uint8_t> bytes = file(unit);
        CHECK(skinned::parse(bytes.data(), bytes.size(), m));
        CHECK(m.styled == (std::string(unit) == "archers"));
        CHECK(m.hairMid[2] > 0.7f * m.height);
        for (const skinned::Lod& l : m.lods) {
            int seen[12] = {};  // (hair3d.py: 1 hair, 2 to 7 what some wear, 8 skin, 9 to 11 fuzz)
            for (size_t i = 0; i < l.vertices.size(); i += skinned::kVertexBytes) {
                CHECK(l.vertices[i + 15] < 12);
                ++seen[l.vertices[i + 15] % 12];
            }
            // (The crowd's level, for men a few pixels tall, has nothing that only some wear; and under a kettle hat only a lock shows.)
            const bool crowd = &l == &m.lods.back();
            CHECK(crowd || seen[1] > 0 || seen[2] > 0);
            if (crowd)
                for (int k = 2; k < 8; ++k) CHECK(seen[k] == 0);
            else if (m.styled)
                for (int k = 2; k < 6; ++k) CHECK(seen[k] > 0);
        }
    }
}

// The level for men a few pixels tall: small, whole, and of the same size as he is.
TEST(the_crowds_level_is_small_and_as_tall_as_the_man) {
    for (const char* unit : {"archers", "heavy_infantry", "giants", "heavy_cavalry", "elephants", "spiders"}) {
        skinned::Model m;
        const std::vector<uint8_t> bytes = file(unit);
        CHECK(skinned::parse(bytes.data(), bytes.size(), m));
        CHECK(m.lods.size() == skinned::kCrowd + 1);
        const skinned::Lod &far = m.lods.back(), &low = m.lods[skinned::kCrowd - 1];
        const auto top = [](const skinned::Lod& l) {
            float z = 0;
            for (size_t i = 0; i < l.vertices.size(); i += skinned::kVertexBytes) {
                float p[3];
                std::memcpy(p, &l.vertices[i], sizeof p);
                z = std::max(z, p[2]);
            }
            return z;
        };
        std::printf("  %s: %zu triangles for the crowd, %zu at the level before\n", unit, far.indices.size() / 3, low.indices.size() / 3);
        CHECK(far.indices.size() / 3 > 60 && far.indices.size() / 3 < 1700);
        CHECK(5 * far.indices.size() < 4 * low.indices.size());
        CHECK(std::fabs(top(far) - top(m.lods[0])) < 0.1f * m.height);
    }
}

// The beasts and engines have at least five clips, and what they lack is stood in for; the flyers beat their wings in one more.
TEST(every_beast_model_has_its_clips) {
    for (const char* unit : {"wolf_riders", "spiders", "elephants", "undead", "catapult", "dwarves", "griffins", "pegasi", "dragons", "archons"}) {
        const std::vector<uint8_t> bytes = file(unit);
        skinned::Model m;
        const bool whole = skinned::parse(bytes.data(), bytes.size(), m);
        if (!whole) std::printf("%s: not a soldier model\n", unit);
        CHECK(whole);
        CHECK(m.lods.size() == 4);
        for (size_t i = 1; i < m.lods.size(); ++i) CHECK(m.lods[i].indices.size() < m.lods[i - 1].indices.size());
        for (const char* name : {"idle", "walk", "attack", "flinch", "die_back"}) {
            const int c = m.find(name);
            CHECK(c >= 0 && m.clips[static_cast<size_t>(c)].name == name);
        }
        for (const char* name : {"run", "celebrate", "die_front", "die_crumple", "die_burn"}) CHECK(m.find(name) >= 0);
        const std::string kind = unit;
        const bool flies = kind == "griffins" || kind == "pegasi" || kind == "dragons" || kind == "archons";
        CHECK((m.find("fly") >= 0) == flies);
    }
}

// Every one of them can be shot, cut and torn apart: it knows its limbs, an arm, a leg or a head comes off, what is left
// and what flies are both whole pieces, and each fall ends with the body on the ground.
TEST(every_soldier_model_comes_apart) {
    using namespace skinned;
    for (const char* unit : {"light_infantry", "archers", "light_cavalry", "heavy_cavalry", "giants", "minotaurs", "hero", "dwarf_grenadier", "journeyman", "berserker", "heavy_infantry", "pikemen", "warrior", "wizards", "devils", "demons", "unicorns", "hyena",
                             "wolf_riders", "spiders", "elephants", "undead", "dwarves", "griffins", "pegasi", "dragons", "archons"}) {
        const std::vector<uint8_t> bytes = file(unit);
        Model m;
        CHECK(parse(bytes.data(), bytes.size(), m));
        const bool parts = m.cuts.size() == static_cast<size_t>(m.bones) && !m.skin.empty();
        if (!parts) std::printf("%s: no body parts\n", unit);
        CHECK(parts);
        if (!parts) continue;
        std::vector<float> pose(static_cast<size_t>(m.bones) * kPoseFloats), whole;
        m.sample(m.find("die_back"), 1e9f, pose.data());
        whole = pose;
        for (int kind = 0; kind < 3; ++kind)
            for (uint32_t pick = 0; pick < 8; ++pick) {
                const uint32_t gone = severed(m, kind, pick);
                const bool good = gone != 0 && (gone & ~m.parts) == 0 && gone != m.parts && measure(m, gone).vertices > 2;
                if (!good) std::printf("%s: nothing comes off for kind %d, pick %u\n", unit, kind, pick);
                CHECK(good);
                CHECK(severed(m, kind, pick) == gone);  // the body and the limb that flies agree
                pose = whole;
                carve(m, m.parts & ~gone, pose.data());
                for (int b = 0; b < m.bones; ++b) {
                    const bool off = gone & bit(m.cuts[static_cast<size_t>(b)].part);
                    const float* p = &pose[static_cast<size_t>(b) * kPoseFloats];
                    // (A thing out of sight, an arrow not yet drawn, has no size in any pose.)
                    if (off) CHECK(p[0] == 0 && p[1] == 0 && p[2] == 0);
                    else CHECK(std::equal(p, p + kPoseFloats, &whole[static_cast<size_t>(b) * kPoseFloats]));
                }
            }
        // The pieces' measures are the pieces': no larger than he is.
        const Piece all = measure(m, m.parts);
        CHECK(all.vertices > 100 && std::isfinite(all.half[0]) && all.half[0] >= all.half[2]);
        for (const char* fall : {"die_back", "die_front", "die_crumple", "die_burn"}) {
            m.sample(m.find(fall), 1e9f, pose.data());
            std::vector<float> z;
            for (const Skin& s : m.skin) {
                if (s.part == kWeapon || s.part == kShield || s.part == kWingL || s.part == kWingR || s.part == kTail) continue;
                const float* b = &pose[static_cast<size_t>(s.bone) * kPoseFloats];
                z.push_back(b[8] * s.at[0] + b[9] * s.at[1] + b[10] * s.at[2] + b[11]);
            }
            std::sort(z.begin(), z.end());
            const float low = z[z.size() / 10];
            if (low > 0.14f * m.height) std::printf("%s: %s ends %.2f m off the ground\n", unit, fall, low);
            CHECK(low < 0.14f * m.height);
        }
    }
}

// A man who fell unseen, or while the battle is held, lies where he fell: he is not caught halfway into it.
TEST(a_body_met_late_is_already_down) {
    const std::vector<uint8_t> bytes = file();
    skinned::Model m;
    CHECK(skinned::parse(bytes.data(), bytes.size(), m));
    const size_t n = static_cast<size_t>(m.bones) * skinned::kPoseFloats;
    std::vector<float> lies(n), seen(n), scratch;
    skinned::Memory mem;
    skinned::advance(mem, m, m.find("idle"), 0.5f, 0, 0);
    skinned::pose(m, mem, seen.data(), scratch);
    skinned::advance(mem, m, m.find("die_back"), 5.0f, 0, 0);  // (no time passes: paused)
    skinned::pose(m, mem, seen.data(), scratch);
    m.sample(m.find("die_back"), 5.0f, lies.data());
    CHECK(apart(lies, seen) < 1e-4f);
}

TEST(a_damaged_soldier_model_is_refused) {
    std::vector<uint8_t> bytes = file();
    skinned::Model m;
    for (const size_t n : {size_t{0}, size_t{3}, size_t{27}, size_t{300}, bytes.size() / 2, bytes.size() - 1}) CHECK(!skinned::parse(bytes.data(), n, m) && m.empty());
    bytes.push_back(0);
    CHECK(!skinned::parse(bytes.data(), bytes.size(), m));
    bytes.pop_back();
    bytes[8] = skinned::kMaxBones + 1;  // more bones than a row holds
    CHECK(!skinned::parse(bytes.data(), bytes.size(), m));
    CHECK(!skinned::parse(nullptr, 100, m));
}

TEST(a_soldier_model_moves_without_a_jump) {
    const std::vector<uint8_t> bytes = file();
    skinned::Model m;
    CHECK(skinned::parse(bytes.data(), bytes.size(), m));
    const size_t n = static_cast<size_t>(m.bones) * skinned::kPoseFloats;
    std::vector<float> a(n), b(n), scratch;
    // A loop's end meets its beginning, and a fall rests on its last pose for ever.
    const int walk = m.find("walk"), die = m.find("die_back");
    m.sample(walk, 0.0f, a.data());
    m.sample(walk, m.clips[static_cast<size_t>(walk)].seconds - 1e-4f, b.data());
    CHECK(apart(a, b) < 0.01f);
    m.sample(die, m.clips[static_cast<size_t>(die)].seconds, a.data());
    m.sample(die, 1e9f, b.data());
    CHECK(apart(a, b) == 0.0f);
    // Out of his walk into a blow: 60 frames a second, no frame far from the last.
    skinned::Memory mem;
    const int attack = m.find("attack");
    skinned::advance(mem, m, walk, 0.3f, 1.0f, 0);
    skinned::pose(m, mem, a.data(), scratch);
    for (int i = 0; i < 20; ++i) {
        skinned::advance(mem, m, attack, static_cast<float>(i) / 60, 1.0f, 1.0f / 60);
        skinned::pose(m, mem, b.data(), scratch);
        CHECK(apart(a, b) < 0.35f);
        a = b;
    }
    CHECK(mem.from == -1);
}

TEST(a_soldier_model_turns_the_short_way) {
    const std::vector<uint8_t> bytes = file();
    skinned::Model m;
    CHECK(skinned::parse(bytes.data(), bytes.size(), m));
    skinned::Memory mem;
    skinned::advance(mem, m, 0, 0, 3.0f, 0);
    skinned::advance(mem, m, 0, 0, -3.0f, 0.03f);
    CHECK(std::fabs(mem.yaw) > 3.0f);  // past pi, not back through 0
    for (int i = 0; i < 60; ++i) skinned::advance(mem, m, 0, 0, -3.0f, 0.03f);
    CHECK(std::fabs(mem.yaw + 3.0f) < 0.01f);
}
#endif
