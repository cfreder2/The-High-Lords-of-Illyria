// The fire on the ground and in the scenery, drawn from the simulation's own record of it (world_fire.cpp).
//
// The ground. The simulation burns a square metre at a time; a map of the battlefield with a texel a square (burn_,
// uBurn) holds what each is: burnt out, alight and how fiercely, still warm, or bared by a blast. Nothing is drawn a
// square at a time. A quad over each four metres that hold any fire or char samples the map through a noise that bends
// its edges (burnWarp, shaders.h), so a pool is a ragged, running shape and its char a ragged stain: the burning ground
// under the flames, the black behind the fire's edge as it advances (a square is black from the moment it catches),
// embers glowing in ground just gone out, and the light the fire throws on the earth round it. The ground cover
// reads the same map through the same noise, so the grass and the small plants are gone exactly where it is black.
// What is burnt stays as long as the simulation remembers it; the simulation burns nothing in water.
//
// The scenery. A tree, shrub or log that has caught keeps its place in its batch's instances and is changed where it
// is: a tree's picture is eaten from the outside in to its bare black trunk (kBoardFs); when it falls it is a charred
// trunk (meshes::charredTrunk, with the stubs of its boughs) that tips about its foot, rolls if it lies across a steep
// slope, and rests where the simulation laid it (trunkPose: on the land, or leaning on what held it up). A shrub
// shrinks, blackens and is gone; a log chars. (The flames on them are particles: Battle::presentSceneryFire.)
//
// The light on the men, the ground and what stands on it: a lamp for each pool and each burning tree, the eight nearest the
// view (shaders.h fireGlow).
#include <algorithm>
#include <cmath>

#include "renderer.h"

namespace illyria::game {

namespace {

constexpr float kDecalFireField = 16;  // kDecalFs
constexpr int32_t kWarmTicks = 20 * sim::kTicksPerSecond;  // ground gone out glows this long

// q = a * b (xyzw).
void mulQuat(const float a[4], const float b[4], float q[4]) {
    q[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    q[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    q[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    q[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

}  // namespace

void Renderer::resetFire() {
    burn_.assign(static_cast<size_t>(kBurnSize) * kBurnSize * 4, 0);
    fireTileDirty_.assign(static_cast<size_t>(kFireTiles) * kFireTiles, 0);
    fireTileDrawn_.assign(static_cast<size_t>(kFireQuads) * kFireQuads, 0);
    fireTiles_.clear();
    bareGround_ = false;
    hotCells_.clear();
    warmCells_.clear();
    burntSeen_ = 0;
    fireTick_ = UINT32_MAX;
    fireLights_ = 0;
    if (!burnTex_) glGenTextures(1, &burnTex_);
    glActiveTexture(GL_TEXTURE16);
    glBindTexture(GL_TEXTURE_2D, burnTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kBurnSize, kBurnSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, burn_.data());
    glActiveTexture(GL_TEXTURE0);
}

// The texel (x, y) changed: its tile is sent again, and, if it is to be seen on the ground (`drawn`: fire and char, not
// a blast's bare earth), so is every tile its bent, softened picture can reach (three metres round it).
void Renderer::touchFire(int x, int y, bool drawn) {
    fireTileDirty_[static_cast<size_t>(y / kFireTile) * kFireTiles + x / kFireTile] = 1;
    if (!drawn) return;
    for (int j = std::max(0, y - 3) / kFireQuad; j <= std::min(kBurnSize - 1, y + 3) / kFireQuad; ++j) {
        for (int i = std::max(0, x - 3) / kFireQuad; i <= std::min(kBurnSize - 1, x + 3) / kFireQuad; ++i) {
            const uint32_t tile = static_cast<uint32_t>(j * kFireQuads + i);
            if (fireTileDrawn_[tile]) continue;
            fireTileDrawn_[tile] = 1;
            fireTiles_.push_back(tile);
        }
    }
}

void Renderer::stampBare(float x, float y, float radius) {
    if (burn_.empty()) return;
    const int x0 = std::max(0, static_cast<int>(x - radius) - 1), x1 = std::min(kBurnSize - 1, static_cast<int>(x + radius) + 1);
    const int y0 = std::max(0, static_cast<int>(y - radius) - 1), y1 = std::min(kBurnSize - 1, static_cast<int>(y + radius) + 1);
    for (int j = y0; j <= y1; ++j) {
        for (int i = x0; i <= x1; ++i) {
            const float dx = static_cast<float>(i) + 0.5f - x, dy = static_cast<float>(j) + 0.5f - y;
            const float k = std::clamp(radius - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
            uint8_t& at = burn_[(static_cast<size_t>(j) * kBurnSize + i) * 4 + 3];
            if (static_cast<uint8_t>(k * 255.0f) <= at) continue;
            at = static_cast<uint8_t>(k * 255.0f);
            bareGround_ = true;
            touchFire(i, j, false);
        }
    }
}

void Renderer::uploadFire(const Battle& battle, const Camera& camera, float gameSeconds, std::vector<float>& decals) {
    const sim::World& world = battle.world();
    const int32_t now = static_cast<int32_t>(world.tick());
    const auto inside = [](int x, int y) { return x >= 0 && y >= 0 && x < kBurnSize && y < kBurnSize; };
    if (world.tick() != fireTick_ || world.burntEpoch() != burntEpoch_) {
        fireTick_ = world.tick();
        const auto& burnt = world.burntGround();
        if (world.burntEpoch() != burntEpoch_ || burnt.size() < burntSeen_) {
            // The record was rewritten (a load, the oldest forgotten): read it all again.
            burntEpoch_ = world.burntEpoch();
            burntSeen_ = 0;
            warmCells_.clear();
            for (size_t i = 0; i < burn_.size(); i += 4) {
                if (!burn_[i] && !burn_[i + 2]) continue;
                burn_[i] = burn_[i + 2] = 0;
                const int at = static_cast<int>(i / 4);
                touchFire(at % kBurnSize, at / kBurnSize, false);
            }
        }
        for (; burntSeen_ < burnt.size(); ++burntSeen_) {
            const sim::BurntCell& b = burnt[burntSeen_];
            if (!inside(b.x, b.y)) continue;
            const uint32_t at = static_cast<uint32_t>(b.y * kBurnSize + b.x);
            burn_[static_cast<size_t>(at) * 4] = 255;
            if (b.since != sim::BurntCell::kLongAgo && now - b.since < kWarmTicks) warmCells_.push_back({at, b.since});
            touchFire(b.x, b.y, true);
        }
        // Alight now: the last tick's squares cleared, this tick's written.
        for (uint32_t at : hotCells_) {
            burn_[static_cast<size_t>(at) * 4 + 1] = 0;
            burn_[static_cast<size_t>(at) * 4 + 2] = 0;
            touchFire(static_cast<int>(at % kBurnSize), static_cast<int>(at / kBurnSize), false);
        }
        hotCells_.clear();
        for (const sim::FireCell& c : world.fireCells()) {
            if (!inside(c.x, c.y)) continue;
            const uint32_t at = static_cast<uint32_t>(c.y * kBurnSize + c.x);
            burn_[static_cast<size_t>(at) * 4 + 1] = static_cast<uint8_t>(std::clamp(c.heat(now) * 255 / 100, 1, 255));
            // While it burns, B is how lately it caught (the advancing edge's bright line: three seconds of it).
            burn_[static_cast<size_t>(at) * 4 + 2] = static_cast<uint8_t>(std::clamp(255 - (now - c.lit) * 255 / (3 * sim::kTicksPerSecond), 0, 255));
            hotCells_.push_back(at);
            touchFire(c.x, c.y, true);
        }
        // Cooling: embers in ground just gone out.
        for (WarmCell& w : warmCells_) {
            const int32_t age = now - w.since;
            const int32_t left = age < 0 || age >= kWarmTicks ? 0 : 255 - age * 255 / kWarmTicks;
            burn_[static_cast<size_t>(w.at) * 4 + 2] = static_cast<uint8_t>(left);
            touchFire(static_cast<int>(w.at % kBurnSize), static_cast<int>(w.at / kBurnSize), false);
            if (left == 0) w.since = sim::BurntCell::kLongAgo;
        }
        std::erase_if(warmCells_, [](const WarmCell& w) { return w.since == sim::BurntCell::kLongAgo; });
    }
    // Send the tiles that changed (the marks' craters among them).
    bool bound = false;
    for (int t = 0; t < kFireTiles * kFireTiles; ++t) {
        if (!fireTileDirty_[static_cast<size_t>(t)]) continue;
        fireTileDirty_[static_cast<size_t>(t)] = 0;
        if (!bound) {
            glActiveTexture(GL_TEXTURE16);
            glBindTexture(GL_TEXTURE_2D, burnTex_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, kBurnSize);
            bound = true;
        }
        const int x = (t % kFireTiles) * kFireTile, y = (t / kFireTiles) * kFireTile;
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, kFireTile, kFireTile, GL_RGBA, GL_UNSIGNED_BYTE, &burn_[(static_cast<size_t>(y) * kBurnSize + x) * 4]);
    }
    if (bound) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glActiveTexture(GL_TEXTURE0);
    }

    // The ground wherever it holds fire or char, near enough the view to be seen: a quad over each four metres of it
    // (the small decals' batch, cut to follow the land). They abut exactly, so nothing is blended twice.
    const V3 focus = camera.target();
    const float seen = camera.distance() * 2.5f + 80.0f, half = kFireQuad * 0.5f;
    for (uint32_t tile : fireTiles_) {
        const float x = (static_cast<float>(tile % kFireQuads) + 0.5f) * kFireQuad, y = (static_cast<float>(tile / kFireQuads) + 0.5f) * kFireQuad;
        if (std::abs(x - focus.x) > seen || std::abs(y - focus.y) > seen) continue;
        decals.insert(decals.end(), {x, y, -1000.0f, 0, half, 0, kDecalFireField, 0, 0, 0, 0});
    }

    // The fires' light on the men and the land about them (shaders.h fireGlow): the pools and the burning trees as lamps, the eight nearest the view.
    struct Lamp {
        V3 pos;
        float reach, far;
    };
    std::vector<Lamp> lamps;
    for (const sim::FirePool& p : world.firePools()) {
        if (p.alight <= 0) continue;
        const V3 at = toV3(p.at);
        lamps.push_back({at + V3{0, 0, 0.8f}, 5.5f + 1.5f * static_cast<float>(p.extent.toDouble()) + 0.4f * std::sqrt(static_cast<float>(p.alight)), (at - focus).length()});
    }
    // A blast's own, brighter than any for the moment it lasts: before the rest of them.
    for (const BlastLight& l : battle.blastLights()) lamps.push_back({l.pos, l.reachNow(), (l.pos - focus).length() * 0.25f});
    const auto& obstacles = battle.worldRegion().obstacles();
    for (const sim::SceneryFire& s : world.sceneryFires()) {
        if (s.state != sim::SceneryFire::State::Burning || s.obstacle >= obstacles.size()) continue;
        const sim::Obstacle& o = obstacles[s.obstacle];
        const V3 at = toV3(o.pos);
        const float h = static_cast<float>(o.height.toDouble());
        lamps.push_back({at + V3{0, 0, h * 0.4f}, 6.0f + h * 0.95f, (at - focus).length()});
    }
    if (lamps.size() > 8) {
        std::partial_sort(lamps.begin(), lamps.begin() + 8, lamps.end(), [](const Lamp& a, const Lamp& b) { return a.far < b.far; });
        lamps.resize(8);
    }
    fireLights_ = static_cast<int>(lamps.size());
    for (int i = 0; i < fireLights_; ++i) {
        const float t = gameSeconds * 9.0f + lamps[static_cast<size_t>(i)].pos.x * 1.7f;
        const Lamp& l = lamps[static_cast<size_t>(i)];
        const float lamp[4] = {l.pos.x, l.pos.y, l.pos.z, l.reach * (0.9f + 0.1f * std::sin(t) * std::sin(t * 0.63f + 1.0f))};
        std::copy(lamp, lamp + 4, &fireLight_[i * 4]);
    }

    uploadSceneryFire(battle, gameSeconds);
}

void Renderer::uploadSceneryFire(const Battle& battle, float gameSeconds) {
    const sim::World& world = battle.world();
    const auto& fires = world.sceneryFires();
    // (The simulation names its scenery by its place in its own region's list: the one the batches were filled from.)
    const bool refs = &battle.region() == &battle.worldRegion();  // (in a Conquest only what has fallen is drawn: updateDetailScenery leaves the standing tree out)
    if (fires.empty()) {
        sceneryDone_.clear();
        if (fallenShown_) {
            uploadMeshInstances(fallenTrunks_, {}), uploadMeshInstances(tornRoots_, {});
            for (MeshBatch& b : thrownTrees_) uploadMeshInstances(b, {});
            fallenShown_ = 0;
        }
        return;
    }
    if (sceneryDone_.size() > fires.size()) sceneryDone_.clear();  // another world's
    sceneryDone_.resize(fires.size(), 0);
    const auto& obstacles = battle.worldRegion().obstacles();
    const float nowTicks = gameSeconds * sim::kTicksPerSecond;
    const int32_t now = static_cast<int32_t>(world.tick());
    size_t down = 0;  // trees down: each is its charred trunk (meshes::charredTrunk), not its picture
    bool moving = false;
    for (size_t i = 0; i < fires.size(); ++i) {
        const sim::SceneryFire& s = fires[i];
        if (s.obstacle >= obstacles.size()) continue;
        static const SceneryRef kNoRef{};
        const SceneryRef& ref = refs && s.obstacle < sceneryRefs_.size() ? sceneryRefs_[s.obstacle] : kNoRef;
        using State = sim::SceneryFire::State;
        const sim::Obstacle& o = obstacles[s.obstacle];
        const bool tree = o.kind == sim::Obstacle::Kind::Pine || o.kind == sim::Obstacle::Kind::Oak;
        if (tree && s.state != State::Burning) {
            ++down;
            moving = moving || nowTicks < static_cast<float>(s.settles) + 1.0f || s.settles >= now;
        }
        if (!ref.batch || sceneryDone_[i]) continue;
        // A standing fire changes slowly: every fourth tick is enough.
        if (s.state == State::Burning && (world.tick() + i) % 4 != 0) continue;
        float inst[13];
        std::copy(ref.base, ref.base + 13, inst);
        float* tint = &inst[10];
        if (tree) {
            // Its picture is eaten by the fire in the shader (kBoardFs): the tint's green below zero says how far, its
            // red keeps the tree's own tone. Once it begins to fall the picture is put away for its trunk.
            const float burnt = s.state == State::Burning ? static_cast<float>(s.burntPct(now)) * 0.01f : 1.0f;
            tint[1] = -std::max(burnt, 0.004f), tint[2] = 0;
            if (s.state != State::Burning) {
                inst[7] = inst[8] = inst[9] = 0;
                sceneryDone_[i] = 1;
            }
        } else {
            float black = 1.0f;
            if (s.state == State::Burning) {
                const float burnt = static_cast<float>(s.burntPct(now)) * 0.01f;
                const float k = std::clamp((burnt - 0.03f) / 0.55f, 0.0f, 1.0f);
                black = 1.0f - 0.84f * k * (2.0f - k);
                if (o.kind == sim::Obstacle::Kind::Bush) {
                    const float gone = 1.0f - 0.65f * burnt;
                    inst[7] *= 0.6f + 0.4f * gone, inst[8] *= 0.6f + 0.4f * gone, inst[9] *= gone;
                }
            } else if (s.state == State::Gone) {
                inst[7] = inst[8] = inst[9] = 0;
                sceneryDone_[i] = 1;
            } else {
                black = 0.15f;
                sceneryDone_[i] = 1;
            }
            for (int k = 0; k < 3; ++k) tint[k] *= black;
        }
        if (const size_t at = ref.at * 13; at + 13 <= ref.batch->kept.size()) std::copy(inst, inst + 13, ref.batch->kept.begin() + static_cast<long>(at));
        glBindBuffer(GL_ARRAY_BUFFER, ref.batch->instanceVbo);
        glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(ref.at * 13 * sizeof(float)), sizeof inst, inst);
    }
    // The trunks, from the simulation's record of each fall (trunkPose): tipping about the foot as it comes down, rolling
    // and turning over as it goes down a slope, lying along the line it rests on (the land, or what holds it up). Laid out
    // again every frame while one moves, and when one more is down.
    if (down != fallenShown_ || moving || fallenMoving_) {
        fallenShown_ = down;
        fallenMoving_ = moving;
        std::vector<float> charred, roots;
        std::vector<std::vector<float>> thrown(thrownTrees_.size());
        for (size_t i = 0; i < fires.size(); ++i) {
            const sim::SceneryFire& s = fires[i];
            if (s.obstacle >= obstacles.size()) continue;
            const sim::Obstacle& o = obstacles[s.obstacle];
            TrunkPose pose;
            if (!trunkPose(s, o, nowTicks, pose)) continue;
            const V3 along = pose.top - pose.foot;
            const float len = std::max(0.5f, along.length()), flat = std::sqrt(along.x * along.x + along.y * along.y);
            const V3 d = toV3(s.dir);
            const float yaw = flat > 0.05f ? std::atan2(along.y, along.x) : std::atan2(d.y, d.x), pitch = -std::atan2(along.z, flat);
            const float turn[4] = {0, 0, std::sin(yaw / 2), std::cos(yaw / 2)}, lift[4] = {0, std::sin(pitch / 2), 0, std::cos(pitch / 2)};
            const float roll[4] = {std::sin(pose.spin / 2), 0, 0, std::cos(pose.spin / 2)};
            float q0[4], q[4];
            mulQuat(turn, lift, q0);
            mulQuat(q0, roll, q);
            const float own = static_cast<float>((s.obstacle * 2654435761u) >> 16 & 0xFF) / 255.0f, tone = 0.8f + 0.5f * own;
            // (Its mesh is a unit long to the break of its top: scaled to the trunk's length, its foot at the foot.)
            if (s.blown) {
                // Thrown down by a blast, not burnt: the tree that stood here, laid along its fall, its roots in the air.
                std::vector<size_t> were;
                for (const auto& l : thrown) were.push_back(l.size());
                pushTree(o, sceneryId(battle, o), thrown);
                for (size_t k = 0; k < thrown.size(); ++k) {
                    if (thrown[k].size() == were[k]) continue;
                    float* t = &thrown[k][were[k]];
                    const float over[4] = {0, 0.70710678f, 0, 0.70710678f}, own4[4] = {t[3], t[4], t[5], t[6]};  // (its up along the trunk)
                    float laid[4];
                    mulQuat(q, over, laid);
                    mulQuat(laid, own4, t + 3);
                    t[0] = pose.foot.x, t[1] = pose.foot.y, t[2] = pose.foot.z + pose.girth;
                }
                const float size = 0.7f + 2.2f * pose.girth;
                roots.insert(roots.end(), {pose.foot.x, pose.foot.y, pose.foot.z + pose.girth - 0.25f * size, q[0], q[1], q[2], q[3], size, size, size, tone, tone, tone});
                continue;
            }
            charred.insert(charred.end(), {pose.foot.x, pose.foot.y, pose.foot.z - 0.03f, q[0], q[1], q[2], q[3], len / 0.9f, pose.girth, pose.girth, tone, tone, tone});
        }
        uploadMeshInstances(fallenTrunks_, charred);
        uploadMeshInstances(tornRoots_, roots);
        for (size_t k = 0; k < thrown.size(); ++k) uploadMeshInstances(thrownTrees_[k], thrown[k]);
    }
}

}  // namespace illyria::game
