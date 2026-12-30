// The dead who fall by themselves (game/render/ragdoll.h): whatever the soldier, the slope and the blow, he comes to rest,
// in one piece, on the ground and not in it, lying down; and no two fall alike.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "ragdoll.h"
#include "test.h"

using namespace illyria::game;

#ifdef ILLYRIA_WEB_DIR
namespace {

skinned::Model model(const std::string& unit) {
    std::ifstream f(ILLYRIA_WEB_DIR "/models/" + unit + ".bin", std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    skinned::Model m;
    skinned::parse(bytes.data(), bytes.size(), m);
    return m;
}

struct Fallen {
    float rose = 0, parted = 0, buried = 0, seconds = 0, top = 0, strayed = 0;
    std::vector<float> pose;
    bool sound = true;
};

Fallen fell(const skinned::Model& m, const ragdoll::Rig& rig, float grade, uint32_t seed, float push, uint32_t gone = 0) {
    std::vector<float> from(static_cast<size_t>(m.bones) * skinned::kPoseFloats);
    m.sample(m.find(seed % 2 ? "walk" : "attack"), 0.13f * static_cast<float>(seed % 7), from.data());
    const auto floor = [grade](const V3& p) { return grade * p.x + 0.05f * std::sin(p.y * 2); };
    ragdoll::Doll d;
    ragdoll::Blow b;
    const float a = static_cast<float>(seed) * 1.7f;
    b.way = {std::cos(a), std::sin(a), 0}, b.push = push, b.tone = static_cast<float>(seed % 5) / 4, b.seed = seed;
    b.going = {seed % 3 ? 0.0f : 4.0f, 0, 0};
    d.start(rig, from, {0, 0, 0}, 0.4f * static_cast<float>(seed), gone, b);
    Fallen out;
    const float began = d.middle().z;
    for (int i = 0; i < 60 * 9 && !d.asleep(); ++i) {
        d.step(1.0f / 60, floor, {0, 0, 0});
        if (d.asleep()) break;
        out.parted = std::max(out.parted, d.parted());
        out.rose = std::max(out.rose, d.middle().z - began - std::max(0.0f, grade * d.middle().x));
        out.buried = d.buried(floor), out.seconds = d.age();
    }
    out.pose.resize(from.size());
    d.pose(out.pose.data());
    for (float f : out.pose) out.sound &= std::isfinite(f);
    const V3 mid = d.middle();
    out.strayed = std::hypot(mid.x, mid.y);
    // How high his head is over the ground.
    if (const size_t head = static_cast<size_t>(m.rootOf[skinned::kHead]); m.parts & skinned::bit(skinned::kHead)) {
        const float* p = &out.pose[head * skinned::kPoseFloats];
        const float* j = m.cuts[head].joint;
        const V3 at = mid + V3{p[0] * j[0] + p[1] * j[1] + p[2] * j[2] + p[3], p[4] * j[0] + p[5] * j[1] + p[6] * j[2] + p[7], p[8] * j[0] + p[9] * j[1] + p[10] * j[2] + p[11]};
        out.top = at.z - floor(at);
    }
    return out;
}

const char* kAll[] = {"light_infantry", "heavy_infantry", "archers", "pikemen", "light_cavalry", "heavy_cavalry", "dwarves", "wolf_riders", "giants", "minotaurs",
                      "spiders", "griffins", "pegasi", "elephants", "unicorns", "wizards", "dragons", "devils", "demons", "undead", "archons", "hero",
                      "dwarf_grenadier", "journeyman", "warrior", "berserker", "catapult", "hyena"};

}  // namespace

TEST(every_body_falls_and_lies_on_the_ground_whatever_its_slope) {
    double spent = 0;
    int falls = 0;
    for (const char* unit : kAll) {
        const skinned::Model m = model(unit);
        const ragdoll::Rig rig = ragdoll::rigOf(m);
        CHECK(!rig.bodies.empty());
        Fallen worst;
        float standing = 0;
        for (uint32_t seed = 1; seed <= 6; ++seed) {
            const auto t0 = std::chrono::steady_clock::now();
            const Fallen f = fell(m, rig, 0.35f * static_cast<float>(seed % 3), seed, 2.0f);
            spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), ++falls;
            CHECK(f.sound);
            worst.parted = std::max(worst.parted, f.parted), worst.buried = std::max(worst.buried, f.buried);
            worst.seconds = std::max(worst.seconds, f.seconds), worst.strayed = std::max(worst.strayed, f.strayed);
            standing = std::max(standing, f.top), worst.rose = std::max(worst.rose, f.rose);
            if (f.top > 0.45f * m.height) std::printf("  seed %u head %.2f\n", seed, f.top);
        }
        const float h = m.height;
        CHECK(worst.rose < 0.25f * h);  // (nor is anyone shot into the air by the bank he stood on)
        std::printf("rose %.2f %-16s bodies %2zu parted %.3f buried %.3f rest %.1fs strayed %.1f head %.2f of %.1f%s\n", worst.rose, unit, rig.bodies.size(), worst.parted, worst.buried, worst.seconds,
                    worst.strayed, standing, h, rig.upright ? " upright" : "");
        CHECK(worst.parted < 0.06f * h);
        CHECK(worst.buried < 0.04f * h);
        CHECK(standing < (rig.upright ? 0.48f : 0.52f) * h);
        CHECK(worst.strayed < 2.5f * std::max(h / 2, 1.0f) + 2.0f);
    }
    std::printf("%.2f ms a fall\n", spent * 1000 / falls);
}

TEST(no_two_fall_alike_but_the_same_man_falls_the_same) {
    const skinned::Model m = model("light_infantry");
    const ragdoll::Rig rig = ragdoll::rigOf(m);
    const Fallen a = fell(m, rig, 0, 3, 2.0f), b = fell(m, rig, 0, 3, 2.0f), c = fell(m, rig, 0, 9, 2.0f);
    CHECK(a.pose == b.pose);
    float most = 0;
    for (size_t i = 0; i < a.pose.size(); ++i) most = std::max(most, std::fabs(a.pose[i] - c.pose[i]));
    CHECK(most > 0.2f);
}

TEST(a_body_that_lost_a_leg_still_falls_whole) {
    const skinned::Model m = model("light_infantry");
    const ragdoll::Rig rig = ragdoll::rigOf(m);
    const Fallen f = fell(m, rig, 0.3f, 4, 2.6f, skinned::limb(m, skinned::kThighL));
    CHECK(f.sound);
    CHECK(f.parted < 0.12f);
    CHECK(f.top < 1.0f);
}
// His pike falls as a pole does that nobody holds: over in a second or two, skidding where it lands, and flat; it does not
// swing slowly to the ground about a butt that stays where it stood.
TEST(a_dead_mans_pike_falls_free_and_lies_flat) {
    const skinned::Model m = model("pikemen");
    const ragdoll::Rig rig = ragdoll::rigOf(m);
    const auto w = static_cast<size_t>(std::find_if(rig.bodies.begin(), rig.bodies.end(), [](const ragdoll::Rig::Body& b) { return b.part == skinned::kWeapon; }) - rig.bodies.begin());
    CHECK(w < rig.bodies.size());
    if (w >= rig.bodies.size()) return;
    // Its two ends: the places on it furthest apart.
    ragdoll::Rig::Point a = rig.bodies[w].points[0], b = a;
    for (const auto& p : rig.bodies[w].points)
        for (const auto& q : rig.bodies[w].points)
            if ((p.at - q.at).length() > (a.at - b.at).length()) a = p, b = q;
    const float length = (a.at - b.at).length();
    float slowest = 0, sum = 0, skid = 0, least = 1e9f;
    const auto level = [](const V3&) { return 0.0f; };
    for (uint32_t seed = 1; seed <= 12; ++seed) {
        std::vector<float> pose(static_cast<size_t>(m.bones) * skinned::kPoseFloats);
        m.sample(m.find("idle"), 0.1f * static_cast<float>(seed), pose.data());
        ragdoll::Doll d;
        ragdoll::Blow blow;
        const float way = 2.1f * static_cast<float>(seed);
        blow.way = {std::cos(way), std::sin(way), 0}, blow.push = 1.4f, blow.seed = seed * 77, blow.tone = static_cast<float>(seed % 4) / 3;  // an arrow's
        d.start(rig, pose, {0, 0, 0}, 0, 0, blow);
        const auto at = [&](const ragdoll::Rig::Point& p) {
            const float* k = &pose[static_cast<size_t>(p.bone) * skinned::kPoseFloats];
            return d.middle() + V3{k[0] * p.at.x + k[1] * p.at.y + k[2] * p.at.z + k[3], k[4] * p.at.x + k[5] * p.at.y + k[6] * p.at.z + k[7], k[8] * p.at.x + k[9] * p.at.y + k[10] * p.at.z + k[11]};
        };
        d.pose(pose.data());
        const V3 from = at(a).z < at(b).z ? at(a) : at(b);
        const bool butt = at(a).z < at(b).z;
        const float steep = std::fabs(at(a).z - at(b).z) / length;
        float down = 0;
        for (int i = 0; i < 60 * 9 && !d.asleep(); ++i) {
            d.step(1.0f / 60, level, {0, 0, 0});
            d.pose(pose.data());
            if (std::fabs(at(a).z - at(b).z) > 0.12f * length) down = static_cast<float>(i + 1) / 60;
        }
        const float moved = flat(at(butt ? a : b) - from).length();
        if (seed <= 4) std::printf("  from %.2f steep: down in %.2f s, its butt moved %.2f m, one end %.2f over the other\n", steep, down, moved, std::fabs(at(a).z - at(b).z));
        CHECK(std::fabs(at(a).z - at(b).z) < 0.12f * length);
        slowest = std::max(slowest, down), sum += down / 12, skid += moved / 12, least = std::min(least, moved);
    }
    std::printf("pike of %.1f m: down in %.2f s (at most %.2f), butt moved %.2f m (at least %.2f)\n", length, sum, slowest, skid, least);
    CHECK(slowest < 2.2f);
    CHECK(skid > 0.3f);  // (0.19 when it was a hinge)
}

TEST(a_thrown_man_gets_up_from_the_way_he_lies_to_the_way_he_stands) {
    for (const char* unit : kAll) {
        const skinned::Model m = model(unit);
        const ragdoll::Rig rig = ragdoll::rigOf(m);
        const auto floor = [](const V3& p) { return 0.2f * p.x; };
        const size_t floats = static_cast<size_t>(m.bones) * skinned::kPoseFloats;
        std::vector<float> stand(floats), lying(floats), now(floats), before;
        m.sample(m.find("idle"), 0, stand.data());
        ragdoll::Doll d;
        ragdoll::Blow b;
        b.way = {1, 0, 0}, b.going = {5, 0, 4}, b.push = 2, b.seed = 5, b.lives = true;
        d.start(rig, stand, {0, 0, 0}, 0.7f, 0, b);
        const V3 feet{4, 0, floor({4, 0, 0})};
        for (int i = 0; i < 150; ++i) d.step(1.0f / 60, floor, feet * std::min(1.0f, static_cast<float>(i) / 48));
        CHECK(flat(d.middle() - feet).length() < 1.3f * m.height);  // he came down about where the simulation has him
        d.pose(lying.data());
        float jump = 0, sunk = 0, ends = 0;
        const int steps = 60;
        // Where the points of him are, by the world's axes from his feet.
        const auto places = [&](const std::vector<float>& pose, const V3& from, float yaw, bool held = false) {
            std::vector<float> out;
            for (const auto& body : rig.bodies)
                for (const auto& p : body.points) {
                    if (held != (body.part == skinned::kWeapon || body.part == skinned::kShield)) continue;
                    const float* q = &pose[static_cast<size_t>(p.bone) * skinned::kPoseFloats];
                    const V3 a{q[0] * p.at.x + q[1] * p.at.y + q[2] * p.at.z + q[3], q[4] * p.at.x + q[5] * p.at.y + q[6] * p.at.z + q[7], q[8] * p.at.x + q[9] * p.at.y + q[10] * p.at.z + q[11]};
                    out.insert(out.end(), {std::cos(yaw) * a.x - std::sin(yaw) * a.y + from.x - feet.x, std::sin(yaw) * a.x + std::cos(yaw) * a.y + from.y - feet.y, a.z + from.z - feet.z});
                }
            return out;
        };
        const auto apart = [](const std::vector<float>& a, const std::vector<float>& c) {
            float most = 0;
            for (size_t i = 0; i < a.size(); ++i) most = std::max(most, std::isfinite(a[i]) ? std::fabs(a[i] - c[i]) : 1e9f);
            return most;
        };
        for (int i = 0; i <= steps; ++i) {
            ragdoll::rise(rig, lying.data(), d.middle(), stand.data(), feet, 0.7f, static_cast<float>(i) / steps, floor, now.data());
            const std::vector<float> at = places(now, feet, 0);
            if (i == 0) ends = std::max(ends, apart(at, places(lying, d.middle(), 0)));
            if (i == steps) ends = std::max(ends, apart(at, places(stand, feet, 0.7f)));
            if (!before.empty()) jump = std::max(jump, apart(at, before));
            for (size_t k = 2; k < at.size(); k += 3) sunk = std::max(sunk, floor({at[k - 2] + feet.x, 0, 0}) - (at[k] + feet.z));
            before = at;
        }
        if (ends > 0.05f || jump > 0.16f * m.height || sunk > 0.6f) std::printf("  %s: ends %.3f, a step %.2f, sunk %.2f (tall %.1f)\n", unit, ends, jump, sunk, m.height);
        CHECK(ends < 0.05f);
        CHECK(jump < 0.16f * m.height);  // (a sixtieth of the way: nothing of him leaps; what he takes up may)
    }
}

#endif
