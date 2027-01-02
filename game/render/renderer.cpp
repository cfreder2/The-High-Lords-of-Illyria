#include "renderer.h"
#include "illyria/game/road_field.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <cstdio>

#include "illyria/game/factions.h"
#include "illyria/game/mode.h"
#include "illyria/game/river_ribbons.h"
#include "shaders.h"
#include "unit_deeds.h"

namespace illyria::game {

namespace {

using sim::UnitType;

// Whether a kind is long along the way it faces, as a horse is, and not as broad as it is long, as a man or a spider is.
bool isLong(UnitType t) {
    switch (t) {
        case UnitType::LightCavalry: case UnitType::HeavyCavalry: case UnitType::WolfRiders: case UnitType::Unicorns: case UnitType::Pegasi:
        case UnitType::Elephants: case UnitType::Griffins: case UnitType::Dragons: case UnitType::Catapult: return true;
        default: return false;
    }
}

GLuint compile(GLenum type, const char* body) {
    const char* sources[] = {shaders::kVersion, shaders::kCommon, body};
    GLuint s = glCreateShader(type);
    glShaderSource(s, 3, sources, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::printf("shader compile failed: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool link(const char* vs, const char* fs, GLuint& out) {
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return false;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        std::printf("program link failed: %s\n", log);
        return false;
    }
    out = p;
    return true;
}

// Instance sizes in floats (particles: 7 = pos 3, info 4).
constexpr int kDecalFloats = 11;  // centre 3, params 4, extra 4
constexpr int kArrowFloats = 8;   // pos 3, dir 3, info 2

constexpr float kDecalBlood = 0, kDecalShadow = 1, kDecalRing = 2, kDecalCrater = 4, kDecalDust = 5, kDecalDot = 7, kDecalArrow = 8, kDecalMan = 20;  // (9 a stretch of path, 10 a cross-hair: renderer_orders.cpp)
constexpr float kDecalFurrow = 14;  // a stretch of a rolling boulder's track
// (16: the fire's ground, renderer_fire.cpp)

// Instance record for a mesh: position, quaternion, scale, tint.
void pushInstance(std::vector<float>& out, const V3& pos, const float q[4], const V3& scale, const V3& tint) {
    out.insert(out.end(), {pos.x, pos.y, pos.z, q[0], q[1], q[2], q[3], scale.x, scale.y, scale.z, tint.x, tint.y, tint.z});
}
void yawQuat(float yaw, float q[4]) {
    q[0] = 0;
    q[1] = 0;
    q[2] = std::sin(yaw / 2);
    q[3] = std::cos(yaw / 2);
}
// Rotation about z by yaw, then about the (rotated) x axis by roll and y axis by pitch.
void yprQuat(float yaw, float pitch, float roll, float q[4]) {
    const float cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cp = std::cos(pitch / 2), sp = std::sin(pitch / 2),
                cr = std::cos(roll / 2), sr = std::sin(roll / 2);
    q[0] = sr * cp * cy - cr * sp * sy;
    q[1] = cr * sp * cy + sr * cp * sy;
    q[2] = cr * cp * sy - sr * sp * cy;
    q[3] = cr * cp * cy + sr * sp * sy;
}
// The turn that takes x, y and z to these three.
void axesQuat(const V3& x, const V3& y, const V3& z, float q[4]) {
    const float w = std::sqrt(std::max(0.0f, 1 + x.x + y.y + z.z)) / 2, a = std::sqrt(std::max(0.0f, 1 + x.x - y.y - z.z)) / 2;
    const float b = std::sqrt(std::max(0.0f, 1 - x.x + y.y - z.z)) / 2, c = std::sqrt(std::max(0.0f, 1 - x.x - y.y + z.z)) / 2;
    if (w >= a && w >= b && w >= c) q[3] = w, q[0] = (y.z - z.y) / (4 * w), q[1] = (z.x - x.z) / (4 * w), q[2] = (x.y - y.x) / (4 * w);
    else if (a >= b && a >= c) q[0] = a, q[3] = (y.z - z.y) / (4 * a), q[1] = (y.x + x.y) / (4 * a), q[2] = (z.x + x.z) / (4 * a);
    else if (b >= c) q[1] = b, q[3] = (z.x - x.z) / (4 * b), q[0] = (y.x + x.y) / (4 * b), q[2] = (z.y + y.z) / (4 * b);
    else q[2] = c, q[3] = (x.y - y.x) / (4 * c), q[0] = (z.x + x.z) / (4 * c), q[1] = (z.y + y.z) / (4 * c);
}
float hash01(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    v ^= v >> 16;
    return static_cast<float>(v & 0xFFFF) / 65535.0f;
}


const V3 kSkinColor{0.86f, 0.68f, 0.55f};
const V3 kBoneColor{0.86f, 0.83f, 0.74f};
const V3 kLegColor{0.26f, 0.2f, 0.15f};

// A loose body part nobody knows the owner of, or whose model is not here: heads are spheres, limbs and bones capsules.
void pushPart(std::vector<float>& capsules, std::vector<float>& spheres, sim::RemainKind kind, const V3& pos,
              const float q[4], const V3& team, float decay) {
    const V3 skin = kSkinColor * (1 - decay) + kBoneColor * decay;
    switch (kind) {
        case sim::RemainKind::Head:
            pushInstance(spheres, pos + V3{0, 0, 0.11f}, q, {0.23f, 0.23f, 0.23f}, skin);
            break;
        case sim::RemainKind::Arm:
            pushInstance(capsules, pos + V3{0, 0, 0.06f}, q, {0.55f, 0.12f, 0.12f}, team * (1 - decay) + kBoneColor * decay);
            break;
        case sim::RemainKind::Leg:
            pushInstance(capsules, pos + V3{0, 0, 0.07f}, q, {0.65f, 0.14f, 0.14f}, kLegColor * (1 - decay) + kBoneColor * decay);
            break;
        case sim::RemainKind::Bone:
            pushInstance(capsules, pos + V3{0, 0, 0.04f}, q, {0.5f, 0.07f, 0.07f}, kBoneColor);
            break;
        case sim::RemainKind::Torso:
            // The trunk in its tunic, torn and bloody.
            pushInstance(capsules, pos + V3{0, 0, 0.14f}, q, {0.62f, 0.3f, 0.26f}, team * (0.75f * (1 - decay)) + V3{0.3f, 0.04f, 0.03f} * (1 - decay) + kBoneColor * decay);
            break;
        case sim::RemainKind::Chunk:
            pushInstance(spheres, pos + V3{0, 0, 0.05f}, q, {0.17f, 0.13f, 0.11f}, V3{0.42f, 0.06f, 0.05f} * (1 - decay) + kBoneColor * decay * 0.8f);
            break;
        case sim::RemainKind::Blade:
            // A sword a scavenger threw: a long, thin, steel-grey bar.
            pushInstance(capsules, pos + V3{0, 0, 0.03f}, q, {0.9f, 0.05f, 0.03f}, V3{0.62f, 0.64f, 0.68f});
            break;
        default:
            break;
    }
}

// The way a dead soldier's head lies: along the killing blow (he falls the
// way it drove him), or behind him for the deaths before the death matrix.
float lieYaw(const sim::Unit& u) {
    if (u.death.kind == sim::DeathKind::None) return std::atan2(-static_cast<float>(u.facing.y.toDouble()), -static_cast<float>(u.facing.x.toDouble()));
    return std::atan2(static_cast<float>(u.death.dir.y.toDouble()), static_cast<float>(u.death.dir.x.toDouble()));
}

// A satchel charge (meshes::satchel), and the end of its fuse: a red point while it waits, a fierce one that spits once it is
// lit. In the air it tumbles. Never smaller than a few pixels (`least`, metres).
void pushSatchel(std::vector<float>& satchels, std::vector<float>& spheres, const V3& foot, float size, float least, double seconds, uint32_t id, bool lit, bool flying) {
    const float d = std::max(size, least), turn = static_cast<float>(id) * 2.4f, t = static_cast<float>(std::fmod(seconds, 60.0));
    float q[4];
    yprQuat(turn, flying ? t * 7.0f + turn : 0.0f, flying ? 0.5f * std::sin(t * 5.0f + turn) : 0.0f, q);
    pushInstance(satchels, foot, q, {d, d, d}, {1, 1, 1});
    // (The fuse's end in the mesh, turned with it.)
    const V3 tip{0.10f * d, 0.02f * d, 0.98f * d}, u{q[0], q[1], q[2]};
    const V3 end = foot + tip + u.cross(u.cross(tip) + tip * q[3]) * 2.0f;
    const float flicker = 0.75f + 0.5f * std::sin(t * 47.0f + turn) * std::sin(t * 31.0f);
    const float glow = lit ? d * 0.17f * flicker : d * 0.055f;
    pushInstance(spheres, end, q, {glow, glow, glow}, lit ? V3{3.4f, 2.6f, 1.2f} : V3{1.7f, 0.35f, 0.08f});
}

// A soldier's health bar, with a gold shield for each rank he has earned
// (sim::veteranGrade) and a white flag when he has broken: shown when he is
// hurt, a veteran, shaken or selected.
void pushHealthBar(std::vector<float>& bars, const sim::Unit& u, const V3& pos, bool selected) {
    const int pips = sim::veteranGrade(u);
    const float morale = u.routed ? 2.0f : u.wavering() ? 1.0f : 0.0f;
    if (u.hp >= u.stats.maxHp && u.mountHp >= u.stats.mountHp && pips == 0 && !selected && morale == 0.0f) return;
    const float height = static_cast<float>(u.stats.height.toDouble());
    const float hp = static_cast<float>(u.hp) / static_cast<float>(std::max(1, u.stats.maxHp));
    bars.insert(bars.end(), {pos.x, pos.y, pos.z + height, hp, static_cast<float>(pips), morale, height});
    // His mount's, under his own (pips -2: kBarVs).
    if (u.mountHp > 0) bars.insert(bars.end(), {pos.x, pos.y, pos.z + height, static_cast<float>(u.mountHp) / static_cast<float>(std::max(1, u.stats.mountHp)), -2.0f, 0, height});
}

}  // namespace

// Each side's colour, for every battle: the colour of the faction the side plays (factions.h sideFactions: a
// skirmish's seats are the Moonward blue and the Ironhold red, then gold and green, a conquest's the lords').
const float* sideColor(int owner) {
    static float colours[kMapSides][3];
    const int k = owner >= 0 && owner < kMapSides - 1 ? owner : kMapSides - 1;
    const V3 f = factionColor(static_cast<uint8_t>(owner >= 0 && owner < 255 ? owner : 255));
    colours[k][0] = f.x, colours[k][1] = f.y, colours[k][2] = f.z;
    return colours[k];
}

void Renderer::drawMan(const ManView& v, ManPass& p) {
    const Battle& battle = p.battle;
    if (!battle.sees(v.owner, v.pos.x, v.pos.y)) return;  // what the viewer may not see is not drawn
    const auto type = static_cast<UnitType>(v.type);
    const sim::Unit* u = v.unit;
    const V3& pos = v.pos;
    // Near the camera the man himself (with a dot over him fading out as he comes in), from far off, or while his model is
    // still on its way, a dot, pulsing if he is in a fight; whoever is dead and far off is not drawn.
    const bool near = manIsNear(pos, v.body);
    if (v.alive) {
        const bool fighting = std::min(v.struck, v.hurt) < 1.0f;
        manDot(pos, factionColor(v.owner), v.owner < sim::Continent::kFactionCount, v.selected, v.inspected, fighting ? manPulse(v.id, p.gameSeconds) : 0.0f,
               near);
    }
    if (!near) return;
    const Soldier& s = *soldierFor(v.body);
    const float radius = static_cast<float>(u->stats.radius.toDouble()), height = static_cast<float>(u->stats.height.toDouble());
    shown_ = {};
    float down = 0;  // 0 standing .. 1 lying: he follows the slope under him
    float yaw = v.yaw;
    if (!v.alive) {
        showDead(s.clips, *u, v.died, down);
        // He falls backward: turned so that his head lands the way the blow went.
        if (u->death.kind != sim::DeathKind::None) yaw = lieYaw(*u) + 3.14159265f + v.turn;
    } else {
        // On what he stands on (a wall-walk, a bridge), or under him when aloft.
        // (A watchtower's platform is no deck of the land's: up there it is where he stands.)
        const float floor = u->perch >= 0 || u->climb > 0 ? pos.z : battle.floorAt(pos);
        // His contact shadow: a dark core at his feet, so that he stands on the ground even in the shade of a wall
        // (where his sun shadow is lost); long along a horse's or beast's body (extra.x).
        const float stretch = isLong(type) ? 0.8f : 0.0f;
        p.decals.insert(p.decals.end(), {pos.x, pos.y, floor, v.yaw, radius * (1.3f + stretch * 0.35f), 0, kDecalShadow, stretch, 1, 0, 0});
        pushHealthBar(p.bars, *u, pos, v.selected);
        if (v.selected || v.inspected) {
            // His health and his wind, round his feet, from the top of the screen round (kDecalFs).
            const float hp = std::clamp(static_cast<float>(u->hp) / static_cast<float>(std::max(1, u->stats.maxHp)), 0.0f, 1.0f);
            const float wind = u->mountHp > 0 ? 1.0f : u->stats.windTicks > 0 ? static_cast<float>(u->windShare().toDouble()) : -1.0f;
            // A rider has his mount's life between the two (from 1 up; 0: nobody under him). It never tires: its wind is whole.
            const float mount = u->mountHp > 0 ? 1 + std::clamp(static_cast<float>(u->mountHp) / static_cast<float>(std::max(1, u->stats.mountHp)), 0.0f, 1.0f) : 0.0f;
            const float up = std::atan2(p.camRight.y, p.camRight.x);
            p.decals.insert(p.decals.end(), {pos.x, pos.y, floor, up, (radius * 1.1f + 0.45f) * 1.45f, v.index < led_.size() ? led_[v.index] : 0.0f, kDecalMan, hp, wind, v.selected ? 0.0f : 1.0f, mount});
        }
        showLiving(battle, v.index, s.clips, p.gameSeconds, v.moved, p.sinceLastDraw, p.won());
        showPlayed(s.clips, v.type, u->id, p.gameSeconds, down);  // (or what the sandbox has him do)
        // Where he is on the screen, for picking him (Battle::setManBoxes): as wide as he stands to the eye.
        float half = std::max(radius, 0.26f * height);
        if (isLong(type) && !u->afoot) half += (0.55f * height - half) * std::fabs(std::cos(v.yaw) * p.camRight.x + std::sin(v.yaw) * p.camRight.y);
        const V3 a = pos - p.camRight * half, b = pos + p.camRight * half;
        float* out = &p.boxes[v.index * 6];
        out[0] = a.x, out[1] = a.y, out[2] = pos.z;
        out[3] = b.x, out[4] = b.y, out[5] = pos.z + height * 1.08f;
    }
    float mark = v.selected || v.inspected ? 1.0f : 0.0f;
    // A burned man blackens as he falls and lies charred: below nought, by how far, and 2 more for each fifteenth of the
    // heat still in him, which is half a minute going (kSoldierFs).
    if (!v.alive && u->death.kind == sim::DeathKind::Charred)
        mark = -std::clamp(v.died / motion::kBurnSeconds, 0.05f, 1.0f) - 2 * std::round(15 * std::clamp(1.1f - v.died / 30.0f, 0.0f, 1.0f));
    // Blackened by the fire he stood in, or an engine by its own burning (Battle::charOf): kept with the ring of the
    // selection (2 and as far over).
    if (mark >= 0 && v.index < battle.world().units().size() && u == &battle.world().units()[v.index]) {
        const float burnt = battle.charOf(v.index);
        if (burnt > 0.02f) mark = mark > 0.5f ? 2.0f + burnt : -burnt;
    }
    pushSoldier(s, v, yaw, mark, down, p);
}

void Renderer::litByLords(const Battle& battle, float dt) {
    const std::vector<sim::Unit>& units = battle.world().units();
    constexpr float kReach = 30.0f;  // (as World::edgesOf has it)
    struct Lord {
        V3 pos;
        uint8_t owner;
        float glow;
    };
    std::vector<Lord> lords;
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].present() && units[i].alive() && units[i].stats.type == static_cast<uint8_t>(UnitType::Hero))
            lords.push_back({battle.unitPosition(i), units[i].owner, 0.6f + 0.08f * static_cast<float>(std::clamp(units[i].rank, 0, 5))});
    led_.resize(units.size(), 0.0f);
    for (size_t i = 0; i < units.size(); ++i) {
        float want = 0;
        const sim::Unit& u = units[i];
        if (!lords.empty() && u.present() && u.alive() && !u.routed && u.stats.type != static_cast<uint8_t>(UnitType::Hero)) {
            const V3 at = battle.unitPosition(i);
            for (const Lord& l : lords) {
                const float dx = l.pos.x - at.x, dy = l.pos.y - at.y;
                if (l.owner == u.owner && dx * dx + dy * dy <= kReach * kReach) want = std::max(want, l.glow);
            }
        }
        const float step = std::min(dt, 0.1f) * (want > led_[i] ? 1.6f : 3.5f);
        led_[i] += std::clamp(want - led_[i], -step, step);
    }
}

bool Renderer::buildPrograms() {
    struct Spec {
        Program& p;
        const char* vs;
        const char* fs;
    } specs[] = {{terrain_, shaders::kTerrainVs, shaders::kTerrainFs},
                 {decal_, shaders::kDecalVs, shaders::kDecalFs},
                 {arrow_, shaders::kArrowVs, shaders::kArrowFs},
                 {arrowNear_, shaders::kArrowNearVs, shaders::kArrowNearFs},
                 {orb_, shaders::kOrbVs, shaders::kOrbFs},
                 {particle_, shaders::kParticleVs, shaders::kParticleFs},
                 {beam_, shaders::kShaftVs, shaders::kShaftFs},
                 {motes_, shaders::kMoteVs, shaders::kMoteFs},
                 {weather_, shaders::kWeatherVs, shaders::kWeatherFs},
                 {mesh_, shaders::kMeshVs, shaders::kMeshFs},
                 {water_, shaders::kWaterVs, shaders::kWaterFs},
                 {far_, shaders::kFarVs, shaders::kFarFs},
                 {ribbon_, shaders::kRibbonVs, shaders::kRibbonFs},
                 {falls_, shaders::kFallsVs, shaders::kFallsFs},
                 {cover_, shaders::kCoverVs, shaders::kCoverFs},
                 {meshDepth_, shaders::kMeshVs, shaders::kMeshDepthFs},
                 {model_, shaders::kModelVs, shaders::kModelFs},
                 {modelDepth_, shaders::kModelVs, shaders::kDepthFs},
                 {terrainDepth_, shaders::kTerrainVs, shaders::kDepthFs},
                 {landHole_, shaders::kTerrainVs, shaders::kLandDepthFs},
                 {patchHole_, shaders::kPatchVs, shaders::kLandDepthFs},
                 {sky_, shaders::kSkyVs, shaders::kSkyFs},
                 {soldier_, shaders::kSoldierVs, shaders::kSoldierFs},
                 {soldierDepth_, shaders::kSoldierVs, shaders::kDepthFs},
                 {detailTerrain_, shaders::kPatchVs, shaders::kPatchFs},
                 {detailDepth_, shaders::kPatchVs, shaders::kDepthFs},
                 {farCut_, shaders::kFarVs, shaders::kFarCutFs},
                 {terrainCut_, shaders::kTerrainVs, shaders::kTerrainCutFs},
                 {bar_, shaders::kBarVs, shaders::kBarFs},
                 {dot_, shaders::kDotVs, shaders::kDotFs},
                 {board_, shaders::kBoardVs, shaders::kBoardFs},
                 {boardDepth_, shaders::kBoardSunVs, shaders::kBoardDepthFs},
                 {tree_, shaders::kTreeVs, shaders::kTreeFs},
                 {treeDepth_, shaders::kTreeVs, shaders::kTreeDepthFs},
                 {boardBake_, shaders::kBoardBakeVs, shaders::kBoardBakeFs},
                 {bloom_, shaders::kPostVs, shaders::kBloomFs},
                 {grade_, shaders::kPostVs, shaders::kGradeFs}};
    for (Spec& s : specs) {
        if (!link(s.vs, s.fs, s.p.id)) return false;
        s.p.viewProj = glGetUniformLocation(s.p.id, "uViewProj");
        s.p.eye = glGetUniformLocation(s.p.id, "uEye");
        s.p.heights = glGetUniformLocation(s.p.id, "uHeights");
        s.p.cells = glGetUniformLocation(s.p.id, "uCells");
        s.p.cellSize = glGetUniformLocation(s.p.id, "uCellSize");
        s.p.time = glGetUniformLocation(s.p.id, "uTime");
        s.p.gameSeconds = glGetUniformLocation(s.p.id, "uGameSeconds");
        s.p.camDist = glGetUniformLocation(s.p.id, "uCamDist");
        s.p.pxScale = glGetUniformLocation(s.p.id, "uPxScale");
        s.p.camRight = glGetUniformLocation(s.p.id, "uCamRight");
        s.p.water = glGetUniformLocation(s.p.id, "uWater");
        s.p.sway = glGetUniformLocation(s.p.id, "uSway");
        s.p.ground = glGetUniformLocation(s.p.id, "uGround");
        s.p.road = glGetUniformLocation(s.p.id, "uRoad");
        s.p.worn = glGetUniformLocation(s.p.id, "uWorn");
        s.p.waterTex = glGetUniformLocation(s.p.id, "uWaterTex");
        s.p.hole = glGetUniformLocation(s.p.id, "uHole");
        s.p.ruin = glGetUniformLocation(s.p.id, "uRuin");
        s.p.graves = glGetUniformLocation(s.p.id, "uGraves");
        s.p.gravesAll = glGetUniformLocation(s.p.id, "uGravesAll");
        s.p.features = glGetUniformLocation(s.p.id, "uFeatures");
        s.p.shadowMap = glGetUniformLocation(s.p.id, "uShadowMap");
        s.p.lightViewProj = glGetUniformLocation(s.p.id, "uLightViewProj");
        s.p.shadowInfo = glGetUniformLocation(s.p.id, "uShadowInfo");
        s.p.shadowMore = glGetUniformLocation(s.p.id, "uShadowMore");
        s.p.focus = glGetUniformLocation(s.p.id, "uFocus");
        s.p.canopy = glGetUniformLocation(s.p.id, "uCanopy");
        s.p.cover = glGetUniformLocation(s.p.id, "uCover");
        s.p.burn = glGetUniformLocation(s.p.id, "uBurn");
        s.p.burnOn = glGetUniformLocation(s.p.id, "uBurnOn");
        s.p.fireLights = glGetUniformLocation(s.p.id, "uFireLights");
        s.p.fireLightCount = glGetUniformLocation(s.p.id, "uFireLightCount");
        s.p.ring = glGetUniformLocation(s.p.id, "uRing");
        s.p.sink = glGetUniformLocation(s.p.id, "uSink");
        s.p.patch = glGetUniformLocation(s.p.id, "uPatch");
        s.p.patchSink = glGetUniformLocation(s.p.id, "uPatchSink");
        s.p.siteHole = glGetUniformLocation(s.p.id, "uSiteHole");
        s.p.masonry = glGetUniformLocation(s.p.id, "uMasonry");
        s.p.grounded = glGetUniformLocation(s.p.id, "uGrounded");
        s.p.house = glGetUniformLocation(s.p.id, "uHouse");
        s.p.glow = glGetUniformLocation(s.p.id, "uGlow");
        s.p.glowK = glGetUniformLocation(s.p.id, "uGlowK");
        s.p.owned = glGetUniformLocation(s.p.id, "uOwned");
        s.p.rock = glGetUniformLocation(s.p.id, "uRock");
        s.p.camFwd = glGetUniformLocation(s.p.id, "uCamFwd");
        s.p.camUp = glGetUniformLocation(s.p.id, "uCamUp");
        s.p.proj = glGetUniformLocation(s.p.id, "uProj");
        s.p.flow = glGetUniformLocation(s.p.id, "uFlow");
        s.p.cellTable = glGetUniformLocation(s.p.id, "uCellTable");
        s.p.cloth = glGetUniformLocation(s.p.id, "uCloth");
        s.p.grime = glGetUniformLocation(s.p.id, "uGrime");
        s.p.hair = glGetUniformLocation(s.p.id, "uHair");
        s.p.hairMid = glGetUniformLocation(s.p.id, "uHairMid");
        s.p.gear = glGetUniformLocation(s.p.id, "uGear");
        s.p.team = glGetUniformLocation(s.p.id, "uTeam");
        s.p.wrap = glGetUniformLocation(s.p.id, "uWrap");
        s.p.detailMask = glGetUniformLocation(s.p.id, "uDetailMask");
        s.p.detailRect = glGetUniformLocation(s.p.id, "uDetailRect");
        s.p.detailFade = glGetUniformLocation(s.p.id, "uDetailFade");
        s.p.lod = glGetUniformLocation(s.p.id, "uLod");
        s.p.uw = glGetUniformLocation(s.p.id, "uUw");
        s.p.ripples = glGetUniformLocation(s.p.id, "uRipple");
        s.p.dye = glGetUniformLocation(s.p.id, "uDye");
        s.p.waterFx = glGetUniformLocation(s.p.id, "uWaterFx");
        s.p.ringBox = glGetUniformLocation(s.p.id, "uRingBox");
        s.p.dyeBox = glGetUniformLocation(s.p.id, "uDyeBox");
        s.p.territory = glGetUniformLocation(s.p.id, "uTerritory");
        s.p.territoryInfo = glGetUniformLocation(s.p.id, "uTerritoryInfo");
        s.p.holes = glGetUniformLocation(s.p.id, "uHoles");
        s.p.holed = glGetUniformLocation(s.p.id, "uHoled");
        s.p.decalGrid = glGetUniformLocation(s.p.id, "uDecalGrid");
        s.p.flag = glGetUniformLocation(s.p.id, "uFlag");
        s.p.albedo = glGetUniformLocation(s.p.id, "uAlbedo");
        s.p.viewport = glGetUniformLocation(s.p.id, "uViewport");
        s.p.dotPx = glGetUniformLocation(s.p.id, "uDotPx");
        s.p.rim = glGetUniformLocation(s.p.id, "uRim");
        s.p.board = glGetUniformLocation(s.p.id, "uExtents");
        s.p.forestMap = glGetUniformLocation(s.p.id, "uForestMap");
        s.p.forestRect = glGetUniformLocation(s.p.id, "uForestRect");
        s.p.farField = glGetUniformLocation(s.p.id, "uFarField");
        s.p.farFieldRect = glGetUniformLocation(s.p.id, "uFarFieldRect");
        s.p.mood = glGetUniformLocation(s.p.id, "uMood");
        s.p.climate = glGetUniformLocation(s.p.id, "uClimate");
        s.p.frost = glGetUniformLocation(s.p.id, "uFrost");
        s.p.frostCount = glGetUniformLocation(s.p.id, "uFrostCount");
        s.p.dark = glGetUniformLocation(s.p.id, "uDark");
        s.p.hide = glGetUniformLocation(s.p.id, "uHide");
        s.p.eyes = glGetUniformLocation(s.p.id, "uEyes");
        s.p.eyeSize = glGetUniformLocation(s.p.id, "uEyeSize");
        s.p.climateRect = glGetUniformLocation(s.p.id, "uClimateRect");
        s.p.oaks = glGetUniformLocation(s.p.id, "uOaks");
        s.p.atlasCells = glGetUniformLocation(s.p.id, "uAtlasCells");
        s.p.leaves = glGetUniformLocation(s.p.id, "uLeaves");
        s.p.near = glGetUniformLocation(s.p.id, "uNear");
        s.p.kind = glGetUniformLocation(s.p.id, "uKind");
        s.p.bakeTurn = glGetUniformLocation(s.p.id, "uBakeTurn");
        s.p.boardNormal = glGetUniformLocation(s.p.id, "uBoardNormal");
        s.p.bakeBox = glGetUniformLocation(s.p.id, "uBakeBox");
    }
    return true;
}

void Renderer::makeBatch(Batch& b, std::initializer_list<int> layout, size_t capacity) {
    int floats = 0;
    for (int s : layout) floats += s;
    b.floats = floats;
    b.capacity = capacity;
    glGenVertexArrays(1, &b.vao);
    glGenBuffers(1, &b.vbo);
    glBindVertexArray(b.vao);
    glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::max<size_t>(capacity, 1) * floats * 4), nullptr,
                 GL_DYNAMIC_DRAW);
    int offset = 0, loc = 0;
    for (int s : layout) {
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, s, GL_FLOAT, GL_FALSE, floats * 4,
                              reinterpret_cast<void*>(static_cast<intptr_t>(offset * 4)));
        glVertexAttribDivisor(loc, 1);
        offset += s;
        ++loc;
    }
    glBindVertexArray(0);
}

void Renderer::zeroBatch(Batch& b, size_t count) {
    const std::vector<float> zeros(count * b.floats, 0.0f);
    glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(zeros.size() * 4), zeros.data());
}

void Renderer::uploadDynamic(Batch& b, const std::vector<float>& data) {
    glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    const size_t count = data.size() / b.floats;
    if (count > b.capacity) {
        b.capacity = count * 2;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(b.capacity * b.floats * 4), nullptr, GL_DYNAMIC_DRAW);
    }
    if (!data.empty()) glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(data.size() * 4), data.data());
    b.count = static_cast<GLsizei>(count);
}

void Renderer::makeMeshBatch(MeshBatch& b, const Mesh& mesh, float sway) {
    if (b.vao) {
        // Rebuilt (a new battlefield): free the old buffers.
        glDeleteVertexArrays(1, &b.vao);
        glDeleteBuffers(1, &b.vertexVbo);
        glDeleteBuffers(1, &b.instanceVbo);
    }
    b.sway = sway;
    b.vertices = mesh.vertexCount();
    glGenVertexArrays(1, &b.vao);
    glGenBuffers(1, &b.vertexVbo);
    glGenBuffers(1, &b.instanceVbo);
    glBindVertexArray(b.vao);
    glBindBuffer(GL_ARRAY_BUFFER, b.vertexVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.data.size() * 4), mesh.data.data(), GL_STATIC_DRAW);
    for (int i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 3, GL_FLOAT, GL_FALSE, 36, reinterpret_cast<void*>(static_cast<intptr_t>(i * 12)));
    }
    glBindBuffer(GL_ARRAY_BUFFER, b.instanceVbo);
    glBufferData(GL_ARRAY_BUFFER, 13 * 4, nullptr, GL_DYNAMIC_DRAW);
    b.capacity = 1;
    const int sizes[] = {3, 4, 3, 3};
    int offset = 0;
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(3 + i);
        glVertexAttribPointer(3 + i, sizes[i], GL_FLOAT, GL_FALSE, 13 * 4, reinterpret_cast<void*>(static_cast<intptr_t>(offset * 4)));
        glVertexAttribDivisor(3 + i, 1);
        offset += sizes[i];
    }
    glBindVertexArray(0);
}

void Renderer::uploadMeshInstances(MeshBatch& b, const std::vector<float>& data) {
    glBindBuffer(GL_ARRAY_BUFFER, b.instanceVbo);
    const size_t count = data.size() / 13;
    if (count > b.capacity) {
        b.capacity = count + count / 2 + 16;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(b.capacity * 13 * 4), nullptr, GL_DYNAMIC_DRAW);
    }
    if (!data.empty()) glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(data.size() * 4), data.data());
    b.count = static_cast<GLsizei>(count);
    if (b.boardVao) b.kept = data;  // (a tree's or a bush's: gatherNearTrees picks from them)
}

std::vector<Renderer::MeshBatch*> Renderer::scenery(bool includeSmall) {
    std::vector<MeshBatch*> out{&houses_, &pillars_, &capsules_, &spheres_, &boulders_, &satchels_, &fallenTrunks_, &tornRoots_, &kegs_, &trunks_, &columns_, &spade_, &heather_[0], &heather_[1]};
    if (includeSmall) {
        for (auto* list : {&rocks_, &detailRocks_}) for (MeshBatch& b : *list) out.push_back(&b);
        for (MeshBatch* b : {&logs_, &stumps_, &detailLogs_, &detailStumps_}) out.push_back(b);
    }
    return out;
}

const char* Renderer::partName(Part p) {
    static const char* const names[] = {"shadows", "sky", "land", "far", "water", "cover", "trees", "clutter", "buildings", "men", "dots", "effects", "ui", "wake"};
    return names[static_cast<int>(p)];
}

namespace {
long trianglesOf(GLenum mode, GLsizei vertices) {
    return mode == GL_TRIANGLES ? vertices / 3 : mode == GL_TRIANGLE_STRIP && vertices > 2 ? vertices - 2 : 0;
}
}  // namespace

void Renderer::drawArrays(GLenum mode, GLint first, GLsizei count, GLsizei instances) {
    if (hidden_ >> static_cast<int>(part_) & 1) return;
    PartCount& c = counts_[static_cast<int>(part_)];
    ++c.draws;
    c.triangles += trianglesOf(mode, count) * instances;
    glDrawArraysInstanced(mode, first, count, instances);
}

void Renderer::drawElements(GLenum mode, GLsizei count, GLenum type, GLsizei instances) {
    if (hidden_ >> static_cast<int>(part_) & 1) return;
    PartCount& c = counts_[static_cast<int>(part_)];
    ++c.draws;
    c.triangles += trianglesOf(mode, count) * instances;
    glDrawElementsInstanced(mode, count, type, nullptr, instances);
}

void Renderer::drawMeshes(const std::vector<MeshBatch*>& batches, const Camera& camera, double timeSeconds,
                          float gameSeconds) {
    setCommon(mesh_, camera, timeSeconds, gameSeconds);
    {  // (a building picked shines, and breathes)
        float box[12], k[3];
        const float breath = 0.82f + 0.18f * static_cast<float>(std::sin(timeSeconds * 3.2));
        for (int i = 0; i < 3; ++i) {
            const Glow& g = townPick_.glow[i];
            box[4 * i] = g.x, box[4 * i + 1] = g.y, box[4 * i + 2] = g.hx, box[4 * i + 3] = g.hy, k[i] = g.k * breath;
        }
        glUniform4fv(mesh_.glow, 3, box);
        glUniform1fv(mesh_.glowK, 3, k);
    }
    for (MeshBatch* b : batches) {
        if (b->count == 0) continue;
        glUniform1f(mesh_.sway, b->sway);
        glUniform1f(mesh_.masonry, static_cast<float>(b->masonry));
        glUniform1f(mesh_.grounded, b->grounded ? 1.0f : 0.0f);
        glUniform1f(mesh_.house, b->house ? 1.0f : 0.0f);
        glUniform1f(mesh_.owned, b->owned ? 1.0f : 0.0f);
        glUniform1f(mesh_.rock, b->rock ? 1.0f : 0.0f);
        glUniform1f(mesh_.lod, b->lod);
        glUniform1f(mesh_.flag, b->cloth ? 1.0f : 0.0f);
        glBindVertexArray(b->vao);
        part_ = b->part;
        drawArrays(GL_TRIANGLES, 0, b->vertices, b->count);
    }
}


namespace {
constexpr size_t kPineKinds = 4;  // the pines' pictures (the pick weights in pushTree)
// A stable pick from weights (they need not sum to one).
size_t pick(float u, std::initializer_list<float> weights) {
    float total = 0;
    for (float w : weights) total += w;
    u *= total;
    size_t k = 0;
    for (float w : weights) {
        if (u < w) return k;
        u -= w;
        ++k;
    }
    return weights.size() - 1;
}
}  // namespace

uint32_t Renderer::sceneryId(const Battle& battle, const sim::Obstacle& o) {
    // Its look comes from where it stands on the continent, so a tree looks the
    // same drawn on a battlefield or on the close-up land around it.
    const V3 at = battle.origin() + toV3(o.pos);
    return static_cast<uint32_t>(std::lround(at.x * 8.0f)) * 73856093u ^ static_cast<uint32_t>(std::lround(at.y * 8.0f)) * 19349663u;
}

// A tree: which of the pictures it is (the pines', then the oaks', as the atlas holds them), and its instance there.
// Returns the radius of its blob shadow.
float Renderer::pushTree(const sim::Obstacle& o, uint32_t id, std::vector<std::vector<float>>& trees) {
    const V3 pos = toV3(o.pos);
    const float h = static_cast<float>(o.height.toDouble());
    const float yaw = hash01(id * 2654435761u) * 6.283f;
    const float tintVar = 0.85f + 0.3f * hash01(id * 40503u + 7);
    float q[4];
    yawQuat(yaw, q);
    if (o.kind == sim::Obstacle::Kind::Pine) {
        // Spruce, tall fir, young pine, dead snag.
        const size_t v = pick(hash01(id * 2246822519u + 1), {0.42f, 0.28f, 0.22f, 0.08f});
        pushInstance(trees[v], pos, q, {h, h, h}, {tintVar, tintVar, tintVar});
        return h * 0.3f;
    }
    // Oak, broad oak, elm, autumn oak, birch, autumn birch, dead oak.
    const size_t v = pick(hash01(id * 2246822519u + 2), {0.26f, 0.17f, 0.14f, 0.1f, 0.17f, 0.08f, 0.08f});
    pushInstance(trees[kPineKinds + v], pos, q, {h, h, h}, {tintVar, tintVar * 1.05f, tintVar * 0.9f});
    return h * 0.45f;
}

float Renderer::pushScenery(const sim::Obstacle& o, uint32_t id, SceneryLists& out) {
    const V3 pos = toV3(o.pos);
    const float r = static_cast<float>(o.radius.toDouble()), h = static_cast<float>(o.height.toDouble());
    const float yaw = hash01(id * 2654435761u) * 6.283f;
    const float tintVar = 0.85f + 0.3f * hash01(id * 40503u + 7);
    float q[4];
    yawQuat(yaw, q);
    switch (o.kind) {
        case sim::Obstacle::Kind::Pine:
        case sim::Obstacle::Kind::Oak: return pushTree(o, id, out.trees);
        case sim::Obstacle::Kind::Bush: {
            // Reeds (the simulation's variant 3) or round, berry and thorn bushes.
            const size_t v = o.variant == 3 ? 3 : pick(hash01(id * 2246822519u + 3), {0.5f, 0.2f, 0.3f});
            const float reedH = v == 3 ? h * 1.2f : h;
            pushInstance(out.bush[v], pos, q, {r * 0.8f, r * 0.8f, reedH}, {tintVar, tintVar, tintVar});
            return r * 0.8f;
        }
        case sim::Obstacle::Kind::Rock:
        case sim::Obstacle::Kind::Boulder: {
            const size_t v = pick(hash01(id * 2246822519u + 4), {0.4f, 0.2f, 0.2f, 0.2f});
            pushInstance(out.rock[v], pos - V3{0, 0, h * 0.15f}, q, {r, r * 0.9f, h}, {tintVar, tintVar, tintVar * 0.95f});
            if (o.breaksSurface()) {
                // A ring of foam on the water round it: where the surface is, a metre along x (a quad's direction), size r.
                const V3 at = pos + V3{0, 0, static_cast<float>(o.halfX.toDouble())};
                out.rings.insert(out.rings.end(), {at.x, at.y, at.z, at.x + 1, at.y, at.z, r * 1.15f, 2, 0, 1});
            }
            return r * 1.1f;
        }
        case sim::Obstacle::Kind::Log:
            // Radius is half the length, height the girth; sunk a little into the turf.
            if (hash01(id * 2246822519u + 5) < 0.3f) {
                const float girth = h * 1.6f;  // a stump with its fallen top beside it
                pushInstance(out.stumps, pos, q, {girth, girth, girth}, {tintVar, tintVar, tintVar});
            } else {
                pushInstance(out.logs, pos - V3{0, 0, h * 0.15f}, q, {r, h / 2, h / 2}, {tintVar, tintVar, tintVar});
            }
            return 0;
        default: return 0;
    }
}

void Renderer::uploadScenery(const Battle& battle) {
    worn_ = battle.longWalk() ? 1.0f : 0.0f;
    const sim::Region& region = battle.region();
    std::vector<float> house, pillar, shadows;
    SceneryLists natural;
    natural.trees.resize(pines_.size() + oaks_.size());
    natural.bush.resize(bushes_.size());
    natural.rock.resize(rocks_.size());
    sceneryRefs_.assign(region.obstacles().size(), {});
    sceneryDone_.clear();
    fallenTrunks_.count = tornRoots_.count = 0;
    for (MeshBatch& b : thrownTrees_) b.count = 0;
    fallenShown_ = 0;
    for (size_t i = 0; i < region.obstacles().size(); ++i) {
        const sim::Obstacle& o = region.obstacles()[i];
        const V3 pos = toV3(o.pos);
        const float h = static_cast<float>(o.height.toDouble());
        const float tintVar = 0.85f + 0.3f * hash01(static_cast<uint32_t>(i) * 40503u + 7);
        const size_t logsWere = natural.logs.size(), stumpsWere = natural.stumps.size();
        std::vector<size_t> were;
        for (const auto* lists : {&natural.trees, &natural.bush})
            for (const std::vector<float>& l : *lists) were.push_back(l.size());
        float shadow = pushScenery(o, sceneryId(battle, o), natural);
        {   // Where its instance went, for the day it burns (uploadSceneryFire).
            SceneryRef& ref = sceneryRefs_[i];
            const auto took = [&](MeshBatch& batch, const std::vector<float>& list, size_t before) {
                if (list.size() == before) return;
                ref.batch = &batch, ref.at = static_cast<uint32_t>(before / 13);
                std::copy_n(&list[before], 13, ref.base);
            };
            size_t k = 0;
            for (size_t v = 0; v < natural.trees.size(); ++v) took(v < pines_.size() ? pines_[v] : oaks_[v - pines_.size()], natural.trees[v], were[k++]);
            for (size_t v = 0; v < natural.bush.size(); ++v) took(bushes_[v], natural.bush[v], were[k++]);
            took(logs_, natural.logs, logsWere);
            took(stumps_, natural.stumps, stumpsWere);
        }
        switch (o.kind) {
            case sim::Obstacle::Kind::Tower: break;  // drawn with its castle
            case sim::Obstacle::Kind::House: {
                if (o.variant == sim::Obstacle::kTownHouse || o.variant == sim::Obstacle::kSiteStone) break;  // drawn with its castle, its site
                float aligned[4];
                yawQuat(0, aligned);
                const float hx = static_cast<float>(o.halfX.toDouble()), hy = static_cast<float>(o.halfY.toDouble());
                if (o.variant == sim::Obstacle::kAltar) {
                    // The temple altar: a low stone block, its foot within the battle's.
                    pushInstance(pillar, pos, aligned, {hx / meshes::kPillarFoot, hy / meshes::kPillarFoot, h}, {1.0f, 0.98f, 0.95f});
                } else {
                    pushInstance(house, pos, aligned, {hx, hy, h / 1.7f}, {tintVar, tintVar * 0.97f, tintVar * 0.92f});
                }
                shadow = std::max(hx, hy) * 1.3f;
                break;
            }
            case sim::Obstacle::Kind::Pillar: {
                if (o.variant == sim::Obstacle::kSiteStone) break;  // drawn with its site
                // Its radius is its foot's, which flares wider than the shaft.
                const float r = static_cast<float>(o.radius.toDouble());
                float q[4];
                yawQuat(hash01(static_cast<uint32_t>(i) * 2654435761u) * 6.283f, q);
                pushInstance(pillar, pos, q, {r / meshes::kPillarFoot, r / meshes::kPillarFoot, h}, {1, 1, 1});
                shadow = r * 1.5f;
                break;
            }
            default: break;  // trees, undergrowth, rocks and logs: pushScenery
        }
        // Draped over the ground (a town house's base may stand above it).
        shadows.insert(shadows.end(), {pos.x, pos.y, battle.heightAt(pos.x, pos.y), 0, shadow, 0, 1, 0, 0, 0, 0});
    }
    for (size_t v = 0; v < pines_.size(); ++v) uploadMeshInstances(pines_[v], natural.trees[v]);
    for (size_t v = 0; v < oaks_.size(); ++v) uploadMeshInstances(oaks_[v], natural.trees[pines_.size() + v]);
    for (size_t v = 0; v < bushes_.size(); ++v) uploadMeshInstances(bushes_[v], natural.bush[v]);
    for (size_t v = 0; v < rocks_.size(); ++v) uploadMeshInstances(rocks_[v], natural.rock[v]);
    uploadDynamic(rockRings_, natural.rings);
    uploadMeshInstances(stumps_, natural.stumps);
    uploadMeshInstances(houses_, house);
    uploadMeshInstances(pillars_, pillar);
    uploadMeshInstances(logs_, natural.logs);
    uploadDynamic(sceneryShadows_, shadows);

    // Ground types, one texel per cell.
    const int n = Battle::kTerrainCells;
    std::vector<uint8_t> ground(static_cast<size_t>(n) * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) ground[static_cast<size_t>(y) * n + x] = static_cast<uint8_t>(static_cast<int>(region.cellGround(x, y)) * 16);
    if (!groundTex_) glGenTextures(1, &groundTex_);
    glBindTexture(GL_TEXTURE_2D, groundTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, n, n, 0, GL_RED, GL_UNSIGNED_BYTE, ground.data());

    // Road field at 2 m (game/road_field.h): the metres from the nearest road's middle, and its half width there.
    const int rn = 512;
    const float texel = Battle::kWorldSize / rn;
    std::vector<uint8_t> road(static_cast<size_t>(rn) * rn * 2, 0);
    for (size_t i = 0; i < road.size(); i += 2) noRoadTexel(&road[i]);
    std::vector<float> best(static_cast<size_t>(rn) * rn, 1e9f);  // each texel's nearest road's edge
    for (const sim::Polyline& line : region.roads()) {
        for (size_t i = 0; i + 1 < line.points.size(); ++i) {
            const V3 a = toV3(line.points[i]), b = toV3(line.points[i + 1]);
            const V3 ab = V3{b.x - a.x, b.y - a.y, 0};
            const float len2 = ab.x * ab.x + ab.y * ab.y;
            const float reach = kRoadFieldReach;
            const int x0 = std::max(0, static_cast<int>((std::min(a.x, b.x) - reach) / texel));
            const int x1 = std::min(rn - 1, static_cast<int>((std::max(a.x, b.x) + reach) / texel));
            const int y0 = std::max(0, static_cast<int>((std::min(a.y, b.y) - reach) / texel));
            const int y1 = std::min(rn - 1, static_cast<int>((std::max(a.y, b.y) + reach) / texel));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const float px = (x + 0.5f) * texel, py = (y + 0.5f) * texel;
                    const float t = len2 > 0 ? std::clamp(((px - a.x) * ab.x + (py - a.y) * ab.y) / len2, 0.0f, 1.0f) : 0.0f;
                    const float cx = a.x + ab.x * t - px, cy = a.y + ab.y * t - py;
                    const float dist = std::sqrt(cx * cx + cy * cy);
                    const float hw = static_cast<float>(line.widthAt(i, toFixed(t)).toDouble());
                    const size_t idx = static_cast<size_t>(y) * rn + x;
                    if (dist >= reach || dist - hw >= best[idx]) continue;
                    best[idx] = dist - hw;
                    roadTexel(dist, hw, &road[idx * 2]);
                }
            }
        }
    }
    if (!roadTex_) glGenTextures(1, &roadTex_);
    glBindTexture(GL_TEXTURE_2D, roadTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, rn, rn, 0, GL_RG, GL_UNSIGNED_BYTE, road.data());

    // Water: the surface per sample (rivers slope downhill), drawn over the wet cells.
    waterLevel_ = static_cast<float>(region.waterLevel().toDouble());
    const int samples = Battle::kTerrainCells + 1;
    const std::vector<sim::Fixed>& surfaces = region.waterSurfaces();
    std::vector<float> water(static_cast<size_t>(samples) * samples, -1e6f);
    for (size_t i = 0; i < water.size() && i < surfaces.size(); ++i)
        if (surfaces[i].raw != sim::Region::kDryRaw) water[i] = static_cast<float>(surfaces[i].toDouble());
    if (!waterTex_) glGenTextures(1, &waterTex_);
    glBindTexture(GL_TEXTURE_2D, waterTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, samples, samples, 0, GL_RED, GL_FLOAT, water.data());
    // Which way the water runs at each wet sample: along the nearest river
    // segment, downstream. Ponds and lakes are still.
    {
        std::vector<std::pair<V3, V3>> segs;
        for (const sim::Polyline& rv : region.rivers()) {
            for (size_t i = 0; i + 1 < rv.points.size(); ++i) {
                const V3 a = toV3(rv.points[i]), b = toV3(rv.points[i + 1]);
                if (std::max(a.x, b.x) < -100 || std::max(a.y, b.y) < -100 || std::min(a.x, b.x) > Battle::kWorldSize + 100 ||
                    std::min(a.y, b.y) > Battle::kWorldSize + 100)
                    continue;
                segs.push_back({a, b});
            }
        }
        std::vector<uint8_t> flow(static_cast<size_t>(samples) * samples * 2, 128);
        for (int y = 0; y < samples; ++y) {
            for (int x = 0; x < samples; ++x) {
                const size_t k = static_cast<size_t>(y) * samples + x;
                if (water[k] < -1e5f) continue;
                const float px = x * Battle::kCellSize, py = y * Battle::kCellSize;
                float best = 60.0f * 60.0f;
                V3 dir{0, 0, 0};
                for (const auto& sg : segs) {
                    const V3 ab = sg.second - sg.first;
                    const float len2 = ab.x * ab.x + ab.y * ab.y;
                    if (len2 <= 0) continue;
                    const float t = std::clamp(((px - sg.first.x) * ab.x + (py - sg.first.y) * ab.y) / len2, 0.0f, 1.0f);
                    const float dx = sg.first.x + ab.x * t - px, dy = sg.first.y + ab.y * t - py;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 < best) {
                        best = d2;
                        dir = V3{ab.x, ab.y, 0}.normalized();
                    }
                }
                flow[k * 2] = static_cast<uint8_t>(std::clamp(128.0f + dir.x * 127.0f, 0.0f, 255.0f));
                flow[k * 2 + 1] = static_cast<uint8_t>(std::clamp(128.0f + dir.y * 127.0f, 0.0f, 255.0f));
            }
        }
        if (!flowTex_) glGenTextures(1, &flowTex_);
        glBindTexture(GL_TEXTURE_2D, flowTex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, samples, samples, 0, GL_RG, GL_UNSIGNED_BYTE, flow.data());
    }
    std::vector<float> wet;
    const float cs = Battle::kCellSize;
    for (int y = 0; y < Battle::kTerrainCells; ++y) {
        for (int x = 0; x < Battle::kTerrainCells; ++x) {
            bool any = false;
            for (int k = 0; k < 4 && !any; ++k)
                any = water[static_cast<size_t>(y + (k >> 1)) * samples + x + (k & 1)] > -1e5f;
            if (!any) continue;
            const float x0 = x * cs, y0 = y * cs, x1 = x0 + cs, y1 = y0 + cs;
            wet.insert(wet.end(), {x0, y0, x1, y0, x1, y1, x0, y0, x1, y1, x0, y1});
        }
    }
    waterVertices_ = static_cast<GLsizei>(wet.size() / 2);
    if (!waterVao_) {
        glGenVertexArrays(1, &waterVao_);
        glGenBuffers(1, &waterVbo_);
    }
    glBindVertexArray(waterVao_);
    glBindBuffer(GL_ARRAY_BUFFER, waterVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::max<size_t>(wet.size(), 1) * 4), wet.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glBindVertexArray(0);
}

void Renderer::buildLand(const Battle& battle, const FarGrid& g, LandMesh& out, bool skirt) {
    // Per vertex: position, normal, colour (the whole look on Low), and the
    // ground's kind as weights (forest, rock, swamp, water) for the detailed
    // shader, which blends them with noisy, natural edges.
    const auto colourOf = [](sim::Ground ground, float h) -> V3 {
        V3 c;
        switch (ground) {
            case sim::Ground::Road: c = {0.48f, 0.40f, 0.27f}; break;
            case sim::Ground::Forest: c = {0.18f, 0.25f, 0.11f}; break;
            case sim::Ground::Swamp: c = {0.24f, 0.29f, 0.17f}; break;
            // Water's colour is the shader's (kFarFs); the vertex carries the bank beside it, which the coarse land's dry
            // pixels next to the waterline blend with: sand on the sea's shore, mud and gravel by a lake or river.
            case sim::Ground::Shallows:
            case sim::Ground::DeepWater: c = h < 1.2f ? V3{0.74f, 0.68f, 0.52f} : V3{0.40f, 0.37f, 0.28f}; break;
            case sim::Ground::Rock: c = {0.48f, 0.46f, 0.43f}; break;
            case sim::Ground::Bridge: c = {0.45f, 0.36f, 0.26f}; break;
            case sim::Ground::Mud: c = {0.33f, 0.27f, 0.18f}; break;
            case sim::Ground::Sand: c = {0.63f, 0.55f, 0.39f}; break;
            default: c = {0.40f, 0.49f, 0.21f}; break;
        }
        if (ground != sim::Ground::DeepWater && ground != sim::Ground::Shallows) {
            const float snow = std::clamp((h - 107.0f) / 13.0f, 0.0f, 1.0f);  // the mountains' scale of height
            c = c + (V3{0.93f, 0.94f, 0.96f} - c) * snow;
        }
        return c;
    };
    const auto hAt = [&](int i, int j) {
        i = std::clamp(i, 0, g.nx - 1);
        j = std::clamp(j, 0, g.ny - 1);
        return g.height[static_cast<size_t>(j) * g.nx + i];
    };
    // The water, as 1 + depth / 12 where wet. On dry land beside it, 1 less
    // its height above the water next door / 12: the shader's waterline (1)
    // falls between samples where the shore really is, not halfway.
    const auto wetAt = [&](int i, int j) {
        const auto gr = static_cast<sim::Ground>(g.ground[static_cast<size_t>(j) * g.nx + i]);
        return gr == sim::Ground::DeepWater || gr == sim::Ground::Shallows;
    };
    const auto waterOf = [&](int i, int j) {
        if (wetAt(i, j)) return 1.0f + std::clamp(g.depth[static_cast<size_t>(j) * g.nx + i] / 12.0f, 0.0f, 1.0f);
        float surface = -1e6f;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                const int a = i + di, b = j + dj;
                if (a >= 0 && b >= 0 && a < g.nx && b < g.ny && wetAt(a, b)) surface = std::max(surface, hAt(a, b));
            }
        if (surface < -1e5f) return 0.0f;
        return std::clamp(1.0f - (hAt(i, j) - surface) / 12.0f, 0.0f, 0.999f);
    };
    const V3 o = battle.origin();
    std::vector<float> verts;
    verts.reserve(static_cast<size_t>(g.nx) * g.ny * 13);
    const auto vertex = [&](int i, int j, float drop) {
        const float x = g.min.x + static_cast<float>(i) * g.cell, y = g.min.y + static_cast<float>(j) * g.cell;
        float z = hAt(i, j) - drop;
        // Under the full-detail battlefield, sink a little out of the way.
        if (x > 0 && y > 0 && x < Battle::kWorldSize && y < Battle::kWorldSize) z -= 3.0f;
        const V3 n = V3{hAt(i - 1, j) - hAt(i + 1, j), hAt(i, j - 1) - hAt(i, j + 1), 2 * g.cell}.normalized();
        const auto ground = static_cast<sim::Ground>(g.ground[static_cast<size_t>(j) * g.nx + i]);
        V3 c = colourOf(ground, z);
        // Inside the walls: trodden earth and lanes, not meadow.
        for (const sim::Continent::City& city : battle.continent().cities()) {
            const float dx = x - (static_cast<float>(city.pos.x.toDouble()) - o.x), dy = y - (static_cast<float>(city.pos.y.toDouble()) - o.y);
            const float r = static_cast<float>(city.radius.toDouble()) * 1.2f;
            if (dx * dx + dy * dy > r * r || city.castle.rings.empty()) continue;
            const auto& ring = city.castle.rings.front().corners;
            bool inside = true;
            for (size_t e = 0; e < ring.size() && inside; ++e) {
                const float ax = static_cast<float>(ring[e].x.toDouble()) - o.x, ay = static_cast<float>(ring[e].y.toDouble()) - o.y;
                const float bx = static_cast<float>(ring[(e + 1) % ring.size()].x.toDouble()) - o.x, by = static_cast<float>(ring[(e + 1) % ring.size()].y.toDouble()) - o.y;
                const float cx = static_cast<float>(city.pos.x.toDouble()) - o.x, cy = static_cast<float>(city.pos.y.toDouble()) - o.y;
                // Same side of the edge as the centre.
                const float sc = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax), sp = (bx - ax) * (y - ay) - (by - ay) * (x - ax);
                inside = sc * sp > 0;
            }
            if (inside) c = {0.56f, 0.48f, 0.36f};
        }
        verts.insert(verts.end(), {x, y, z, n.x, n.y, n.z, c.x, c.y, c.z, ground == sim::Ground::Forest ? 1.0f : 0.0f,
                                   ground == sim::Ground::Rock ? 1.0f : 0.0f, ground == sim::Ground::Swamp ? 1.0f : 0.0f, waterOf(i, j)});
    };
    for (int j = 0; j < g.ny; ++j)
        for (int i = 0; i < g.nx; ++i) vertex(i, j, 0);
    std::vector<uint32_t> idx;
    idx.reserve(static_cast<size_t>(g.nx - 1) * (g.ny - 1) * 6);
    for (int j = 0; j + 1 < g.ny; ++j) {
        for (int i = 0; i + 1 < g.nx; ++i) {
            const uint32_t a = static_cast<uint32_t>(j * g.nx + i), b = a + 1, c = a + g.nx, d = c + 1;
            idx.insert(idx.end(), {a, b, d, a, d, c});
        }
    }
    if (skirt) {
        // A wall hanging from the edge hides any seam with the coarser land.
        const auto edge = [&](int i, int j) {
            const uint32_t top = static_cast<uint32_t>(j * g.nx + i);
            const uint32_t bottom = static_cast<uint32_t>(verts.size() / 13);
            vertex(i, j, 10.0f);
            return std::pair<uint32_t, uint32_t>{top, bottom};
        };
        std::vector<std::pair<uint32_t, uint32_t>> ring;
        for (int i = 0; i < g.nx; ++i) ring.push_back(edge(i, 0));
        for (int j = 1; j < g.ny; ++j) ring.push_back(edge(g.nx - 1, j));
        for (int i = g.nx - 2; i >= 0; --i) ring.push_back(edge(i, g.ny - 1));
        for (int j = g.ny - 2; j >= 0; --j) ring.push_back(edge(0, j));
        for (size_t k = 0; k + 1 < ring.size(); ++k)
            idx.insert(idx.end(), {ring[k].first, ring[k + 1].first, ring[k + 1].second, ring[k].first, ring[k + 1].second, ring[k].second});
    }
    out.count = static_cast<GLsizei>(idx.size());
    if (!out.vao) {
        glGenVertexArrays(1, &out.vao);
        glGenBuffers(1, &out.vbo);
        glGenBuffers(1, &out.ibo);
    }
    glBindVertexArray(out.vao);
    glBindBuffer(GL_ARRAY_BUFFER, out.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * 4), verts.data(), GL_STATIC_DRAW);
    for (int a = 0; a < 4; ++a) {
        glEnableVertexAttribArray(a);
        glVertexAttribPointer(a, a == 3 ? 4 : 3, GL_FLOAT, GL_FALSE, 52, reinterpret_cast<const void*>(static_cast<uintptr_t>(a * 12)));
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, out.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
}

void Renderer::updatePatch(const Battle& battle, const Camera& camera) {
    constexpr float kPatchCell = 8.0f, kPatchSize = 1280.0f, kRebuildAt = 320.0f, kShowBelow = 1800.0f;
    constexpr int kRowsPerFrame = 2;  // ~320 samples a frame: no hitch on phones
    if (!(features_ & kFarDetail) || camera.distance() > kShowBelow) return;
    const V3 t = camera.target();
    if (patchRow_ < 0) {
        const float dx = t.x - patchCentre_.x, dy = t.y - patchCentre_.y;
        if (dx * dx + dy * dy < kRebuildAt * kRebuildAt) return;
        // The battlefield and the ring around it are already fine enough.
        const FarGrid& ng = battle.nearGrid();
        const float half = kPatchSize / 2;
        if (t.x - half > ng.min.x && t.y - half > ng.min.y && t.x + half < ring_[2] && t.y + half < ring_[3]) return;
        patchCentre_ = {std::round(t.x / 32.0f) * 32.0f, std::round(t.y / 32.0f) * 32.0f, 0};
        const int n = static_cast<int>(kPatchSize / kPatchCell) + 1;
        patchBuild_.reset({patchCentre_.x - half, patchCentre_.y - half, 0}, n, n, kPatchCell);
        patchRow_ = 0;
    }
    patchBuild_.fillRows(battle.continent(), battle.origin(), patchRow_, patchRow_ + kRowsPerFrame);
    patchRow_ += kRowsPerFrame;
    if (patchRow_ < patchBuild_.ny) return;
    patchRow_ = -1;
    buildLand(battle, patchBuild_, patchLand_, true);
    const float inset = kPatchCell;
    patch_[0] = patchBuild_.min.x + inset;
    patch_[1] = patchBuild_.min.y + inset;
    patch_[2] = patchBuild_.min.x + patchBuild_.cell * static_cast<float>(patchBuild_.nx - 1) - inset;
    patch_[3] = patchBuild_.min.y + patchBuild_.cell * static_cast<float>(patchBuild_.ny - 1) - inset;
}

void Renderer::uploadContinent(const Battle& battle) {
    // The whole continent every 16 m, and a ring every 16 m around the
    // battlefield (drawn with kFarDetail; the coarse land sinks beneath it).
    buildLand(battle, battle.farGrid(), farLand_, false);
    buildLand(battle, battle.nearGrid(), nearLand_, true);
    uploadFarField(battle);
    uploadClimate(battle);  // (and the sky the place has: renderer_sky.cpp)
    {
        // The sea runs on past the edges of the map, out to the haze.
        const FarGrid& fg = battle.farGrid();
        const float x0 = fg.min.x, y0 = fg.min.y, x1 = x0 + fg.cell * static_cast<float>(fg.nx - 1), y1 = y0 + fg.cell * static_cast<float>(fg.ny - 1);
        const float far = 40000.0f;
        const float xs[4] = {x0 - far, x0, x1, x1 + far}, ys[4] = {y0 - far, y0, y1, y1 + far};
        std::vector<float> verts;
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 4; ++i) verts.insert(verts.end(), {xs[i], ys[j], -0.05f, 0, 0, 1, 0.10f, 0.26f, 0.42f, 0, 0, 0, 2.0f});
        std::vector<uint32_t> idx;
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                if (i == 1 && j == 1) continue;  // the map itself
                const uint32_t a = static_cast<uint32_t>(j * 4 + i), b = a + 1, cc = a + 4, d = cc + 1;
                idx.insert(idx.end(), {a, b, d, a, d, cc});
            }
        ocean_.count = static_cast<GLsizei>(idx.size());
        if (!ocean_.vao) {
            glGenVertexArrays(1, &ocean_.vao);
            glGenBuffers(1, &ocean_.vbo);
            glGenBuffers(1, &ocean_.ibo);
        }
        glBindVertexArray(ocean_.vao);
        glBindBuffer(GL_ARRAY_BUFFER, ocean_.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * 4), verts.data(), GL_STATIC_DRAW);
        for (int a = 0; a < 4; ++a) {
            glEnableVertexAttribArray(a);
            glVertexAttribPointer(a, a == 3 ? 4 : 3, GL_FLOAT, GL_FALSE, 52, reinterpret_cast<const void*>(static_cast<uintptr_t>(a * 12)));
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ocean_.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
        glBindVertexArray(0);
    }
    const FarGrid& ng = battle.nearGrid();
    ring_[0] = ng.min.x;
    ring_[1] = ng.min.y;
    ring_[2] = ng.min.x + ng.cell * static_cast<float>(ng.nx - 1);
    ring_[3] = ng.min.y + ng.cell * static_cast<float>(ng.ny - 1);

    // Rivers and roads as ribbons, so they read from god view.
    const sim::Continent& cont = battle.continent();
    const V3 o = battle.origin();
    std::vector<float> ribbons;
    // (Each instance: a, b, half width, kind, and how far a and b are from the shore along the river: RibbonSegment.)
    for (const RibbonSegment& r : riverRibbons(cont, o))
        ribbons.insert(ribbons.end(), {r.a.x, r.a.y, r.a.z, r.b.x, r.b.y, r.b.z, r.halfWidth, 0, r.toMouthA, r.toMouthB});
    // Creeks: thinner, every other point (they are finely sampled).
    for (const sim::Continent::River& st : cont.streams()) {
        for (size_t i = 0; i + 1 < st.points.size(); i += 2) {
            const size_t j = std::min(i + 2, st.points.size() - 1);
            const float hw = static_cast<float>(st.widths[i].toDouble());
            const V3 a = toV3(st.points[i]) - V3{o.x, o.y, 0}, b = toV3(st.points[j]) - V3{o.x, o.y, 0};
            ribbons.insert(ribbons.end(), {a.x, a.y, a.z, b.x, b.y, b.z, hw, 2, RibbonSegment::kNoMouth, RibbonSegment::kNoMouth});
        }
    }
    for (const sim::Polyline& road : cont.roads()) {
        for (size_t i = 0; i + 1 < road.points.size(); ++i) {
            V3 a = toV3(road.points[i]) - V3{o.x, o.y, 0}, b = toV3(road.points[i + 1]) - V3{o.x, o.y, 0};
            // Long road legs follow the ground in 100 m steps.
            const int steps = std::max(1, static_cast<int>((b - a).length() / 100.0f));
            for (int s = 0; s < steps; ++s) {
                V3 p = a + (b - a) * (static_cast<float>(s) / steps), q = a + (b - a) * (static_cast<float>(s + 1) / steps);
                p.z = std::max(battle.heightAt(p.x, p.y), battle.farGrid().heightAt(p.x, p.y));
                q.z = std::max(battle.heightAt(q.x, q.y), battle.farGrid().heightAt(q.x, q.y));
                ribbons.insert(ribbons.end(), {p.x, p.y, p.z, q.x, q.y, q.z, static_cast<float>(road.widthAt(i, toFixed(static_cast<float>(s) / steps)).toDouble()), 1, RibbonSegment::kNoMouth, RibbonSegment::kNoMouth});
            }
        }
    }
    uploadDynamic(ribbons_, ribbons);
    // Waterfalls wherever a creek drops steeply: a sheet down each run of
    // steep segments and a foam pool at its foot.
    {
        std::vector<float> falls;
        for (const sim::Continent::River& st : cont.streams()) {
            const size_t n = st.points.size();
            size_t i = 0;
            while (i + 1 < n) {
                const auto steep = [&](size_t k) {
                    const V3 a = toV3(st.points[k]), b = toV3(st.points[k + 1]);
                    const float run = std::hypot(b.x - a.x, b.y - a.y);
                    return run > 0.1f && (a.z - b.z) / run > 0.45f;
                };
                if (!steep(i)) {
                    ++i;
                    continue;
                }
                size_t j = i;
                while (j + 1 < n && steep(j)) ++j;
                const float drop = static_cast<float>((st.points[i].z - st.points[j].z).toDouble());
                if (drop > 3.0f) {
                    const float hw = std::max(1.2f, static_cast<float>(st.widths[i].toDouble()));
                    float along = 0;
                    for (size_t k = i; k < j; ++k) {
                        const V3 a = toV3(st.points[k]) - V3{o.x, o.y, 0}, b = toV3(st.points[k + 1]) - V3{o.x, o.y, 0};
                        const float len = (b - a).length();
                        falls.insert(falls.end(), {a.x, a.y, a.z, b.x, b.y, b.z, hw, 0, along / 4.0f, len / 4.0f});
                        along += len;
                    }
                    const V3 a = toV3(st.points[j - 1]) - V3{o.x, o.y, 0}, b = toV3(st.points[j]) - V3{o.x, o.y, 0};
                    falls.insert(falls.end(), {a.x, a.y, a.z, b.x, b.y, b.z, hw, 1, 0, 1});
                }
                i = j + 1;
            }
        }
        uploadDynamic(waterfalls_, falls);
    }
    uploadSettlements(battle);

    // Bridges: stone road bridges on arches, timber footbridges on piles.
    Mesh bridges;
    for (const sim::Continent::Crossing& cr : cont.crossings()) {
        if (!cr.bridged()) continue;
        const V3 c = toV3(cr.pos) - V3{o.x, o.y, 0};
        if (battle.siteCovers(c.x, c.y)) continue;  // (a match's site is laid over it)
        meshes::bridge(bridges, c, toV3(cr.dir), static_cast<float>(cr.halfSpan.toDouble()), static_cast<float>(cr.halfWidth.toDouble()),
                       static_cast<float>(cr.deck.toDouble()), static_cast<float>(cr.rampA.toDouble()), static_cast<float>(cr.rampB.toDouble()),
                       static_cast<float>(cr.endA.toDouble()), static_cast<float>(cr.endB.toDouble()), cr.kind == sim::Continent::Crossing::Kind::Footbridge,
                       [&](float x, float y) { return battle.heightAt(x, y); });
    }
    // ... and a match's site's own (sim::SiteGround::Bridge): stone, level over the water, a ramp down at each end.
    for (size_t i = battle.siteDecksFrom(); i < battle.region().decks().size(); ++i) {
        const sim::Deck& d = battle.region().decks()[i];
        meshes::bridge(bridges, toV3(d.centre), toV3(d.dir), static_cast<float>((d.halfSpan - d.rampLo).toDouble()), static_cast<float>(d.halfWidth.toDouble()),
                       static_cast<float>(d.centre.z.toDouble()), static_cast<float>(d.rampLo.toDouble()), static_cast<float>(d.rampHi.toDouble()),
                       static_cast<float>(d.endLo.toDouble()), static_cast<float>(d.endHi.toDouble()), false, [&](float x, float y) { return battle.heightAt(x, y); });
    }
    makeMeshBatch(bridges_, bridges, 0);
    bridges_.masonry = MeshBatch::Masonry::Ashlar;
    std::vector<float> one;
    const float identity[4] = {0, 0, 0, 1};
    pushInstance(one, {0, 0, 0}, identity, {1, 1, 1}, {1, 1, 1});
    uploadMeshInstances(bridges_, one);
}

void Renderer::uploadGates(const Battle& battle) {
    // Every town's gate: those of the battlefield as the battle has left them
    // (shut, swung part or all the way open, or broken in), the rest of the
    // continent's shut. Uploaded again only when one breaks or swings further.
    const std::vector<sim::GateState>& state = battle.world().gates();
    std::vector<int16_t> look(state.size());
    // (How a gate stands, open or swinging, is told only of a castle the viewer can see: Battle::sees, the one seam of sight.)
    const auto& shapes = battle.worldRegion().gates();
    for (size_t i = 0; i < state.size(); ++i) {
        const V3 mid = toV3(shapes[i].a + shapes[i].b) * 0.5f;
        const bool seen = state[i].holder == sim::GateState::kNoHolder || battle.sees(state[i].holder, mid.x, mid.y);
        look[i] = state[i].broken() ? -1 : seen ? static_cast<int16_t>(state[i].swing(battle.world().tick()) / 50) : 0;
    }
    std::vector<int16_t> shown = look;
    shown.push_back(-2);  // never empty once uploaded
    if (shown == gatesShown_) return;
    gatesShown_ = shown;
    std::vector<float> shut, open, lefts, rights;
    const auto put = [](std::vector<float>& out, V3 a, V3 b, V3 out_, float top) {
        const float half = (b - a).length() / 2;
        float q[4];
        yawQuat(std::atan2(-out_.x, out_.y), q);
        pushInstance(out, (a + b) * 0.5f, q, {half, half, top - a.z}, {1, 1, 1});
    };
    const auto& gates = battle.worldRegion().gates();
    for (size_t i = 0; i < gates.size(); ++i) {
        const sim::Gate& g = gates[i];
        if (look[i] > 0) {
            // Swinging: each leaf turned inward about its hinge, the right as the left's mirror (the open way, 1.6 rad, lies against the passage).
            const V3 out = toV3(g.out);
            const float angle = static_cast<float>(look[i]) / 20.0f * 1.6f, yaw = std::atan2(-out.x, out.y);
            const float half = (toV3(g.b) - toV3(g.a)).length() / 2, high = static_cast<float>((g.top - g.a.z).toDouble());
            float q[4];
            yawQuat(yaw - angle, q);
            pushInstance(lefts, toV3(g.a), q, {half, half, high}, {1, 1, 1});
            yawQuat(yaw + angle, q);
            pushInstance(rights, toV3(g.b), q, {half, half, high}, {1, 1, 1});
            continue;
        }
        put(look[i] < 0 ? open : shut, toV3(g.a), toV3(g.b), toV3(g.out), static_cast<float>(g.top.toDouble()));
    }
    const sim::Continent& cont = battle.continent();
    const V3 o = battle.origin();
    for (const sim::Continent::City& c : cont.cities()) {
        const V3 centre = toV3(c.pos) - V3{o.x, o.y, 0};
        for (const sim::Continent::Castle::Ring& ring : c.castle.rings) {
            const size_t n = ring.corners.size();
            for (const size_t edge : {ring.gateEdge, ring.gateEdge2}) {
                if (edge == sim::Continent::Castle::Ring::kNoEdge) continue;
                const V3 a = toV3(ring.corners[edge]) - V3{o.x, o.y, 0}, b = toV3(ring.corners[(edge + 1) % n]) - V3{o.x, o.y, 0};
                V3 mid = (a + b) * 0.5f;
                mid.z = centre.z;
                bool onField = false;
                for (const sim::Gate& g : gates) {
                    const V3 gm = toV3(g.a + g.b) * 0.5f;
                    onField = onField || (gm.x - mid.x) * (gm.x - mid.x) + (gm.y - mid.y) * (gm.y - mid.y) < 4.0f;
                }
                if (onField) continue;
                V3 along = V3{b.x - a.x, b.y - a.y, 0}.normalized();
                V3 outward = V3{mid.x - centre.x, mid.y - centre.y, 0}.normalized();
                const float half = static_cast<float>(ring.gateWidth.toDouble()) / 2;
                put(shut, mid - along * half, mid + along * half, outward, centre.z + static_cast<float>(ring.height.toDouble()) * 0.62f);
            }
        }
    }
    uploadMeshInstances(gates_, shut);
    uploadMeshInstances(brokenGates_, open);
    uploadMeshInstances(leavesLeft_, lefts);
    uploadMeshInstances(leavesRight_, rights);
}

void Renderer::uploadWorks(const Battle& battle, float gameSeconds) {
    // Every work of the field, standing or broken (sim world_works.cpp; meshes.cpp palisade() and the rest, in metres, +y
    // toward the foe), and the timber the breaking threw: lying as the sim laid it, flying turning end over end. Each
    // piece its own tone (a hash of where it is); what burns chars as it goes.
    const sim::World& world = battle.world();
    std::vector<float> pal, stumps, aba, cleared, towers, barr, engines, wood;
    const auto hash = [](float x, float y) {
        uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(x * 7.0f)) * 0x9E3779B1u ^ static_cast<uint32_t>(static_cast<int32_t>(y * 7.0f)) * 0x85EBCA77u;
        v ^= v >> 15;
        v *= 0x2C1B3C6Du;
        v ^= v >> 12;
        return static_cast<float>(v & 0xFFFF) / 65535.0f;
    };
    for (const sim::WorkState& w : world.works()) {
        const sim::Work& d = w.def;
        const V3 a = toV3(d.a), b = toV3(d.b), out = toV3(d.out);
        float q[4];
        yawQuat(std::atan2(-out.x, out.y), q);
        const float char_ = w.fire > 0 ? std::max(0.35f, 1.0f - static_cast<float>(w.fire) / (40.0f * sim::kTicksPerSecond)) : 1.0f;
        const float tone = (0.9f + 0.2f * hash(a.x, a.y)) * char_;
        const V3 tint{tone, tone, tone};
        const V3 mid = (a + b) * 0.5f;
        const float len = (b - a).length();
        switch (d.kind) {
            case sim::Work::Kind::Palisade: pushInstance(w.standing() ? pal : stumps, mid, q, {len / 6.0f, 1, 1}, tint); break;
            case sim::Work::Kind::Abatis: pushInstance(w.standing() ? aba : cleared, mid, q, {len / 5.0f, 1, 1}, tint); break;
            case sim::Work::Kind::Watchtower:
                if (w.standing()) pushInstance(towers, a, q, {static_cast<float>(d.halfThick.toDouble()) / 1.5f, static_cast<float>(d.halfThick.toDouble()) / 1.5f, static_cast<float>(d.height.toDouble()) / 6.0f}, tint);
                break;
            case sim::Work::Kind::Barricade: {
                const float built = std::clamp(static_cast<float>(w.hp) / static_cast<float>(std::max(1, d.maxHp)), 0.0f, 1.0f);
                if (w.standing() || w.fellTick == 0) pushInstance(barr, mid, q, {len / 11.0f, 1, 0.35f + 0.65f * (w.barring ? 1.0f : built)}, tint);
                else pushInstance(cleared, mid, q, {len / 5.0f, 1, 1}, tint * 0.8f);
                break;
            }
            case sim::Work::Kind::Engine: {
                if (!w.standing()) break;
                // Turned on its mark while it has one in reach, else out over the approach.
                V3 face = out;
                if (const sim::Unit* m = world.findUnit(w.mark); m && m->alive()) face = (toV3(m->pos) - a).normalized();
                float e[4];
                yawQuat(std::atan2(-face.x, face.y), e);
                pushInstance(engines, a, e, {1, 1, 1}, tint);
                break;
            }
        }
    }
    // Timber lying (beams, planks, splinters), and timber in the air, tumbling.
    const auto size = [](sim::RemainKind k) {
        return k == sim::RemainKind::Beam ? V3{1.1f, 0.11f, 0.11f} : k == sim::RemainKind::Plank ? V3{0.7f, 0.13f, 0.025f} : V3{0.28f, 0.03f, 0.02f};
    };
    for (const sim::Remain& r : world.remains()) {
        if (!sim::isTimber(r.kind)) continue;
        const V3 p = toV3(r.pos), dir = toV3(r.dir);
        const V3 s = size(r.kind);
        float q[4];
        yawQuat(std::atan2(dir.y, dir.x), q);
        const float t = 0.8f + 0.35f * hash(p.x, p.y);
        pushInstance(wood, p + V3{0, 0, s.z}, q, s, {t, t, t});
    }
    for (const sim::Projectile& pr : world.projectiles()) {
        if (pr.kind != sim::ProjectileKind::Debris || !sim::isTimber(pr.remain)) continue;
        const V3 p = toV3(pr.pos), v = toV3(pr.vel);
        const float spin = gameSeconds * (pr.remain == sim::RemainKind::Splinter ? 14.0f : pr.remain == sim::RemainKind::Plank ? 8.0f : 4.5f) + static_cast<float>(pr.id % 17);
        float q[4];
        yprQuat(std::atan2(v.y, v.x), spin, spin * 0.37f, q);
        const float t = 0.8f + 0.35f * hash(static_cast<float>(pr.id), 3.0f);
        pushInstance(wood, p, q, size(pr.remain), {t, t, t});
    }
    uploadMeshInstances(palisades_, pal);
    uploadMeshInstances(palisadeStumps_, stumps);
    uploadMeshInstances(abatis_, aba);
    uploadMeshInstances(abatisCleared_, cleared);
    uploadMeshInstances(watchtowers_, towers);
    uploadMeshInstances(barricades_, barr);
    uploadMeshInstances(ballistas_, engines);
    uploadMeshInstances(timber_, wood);
}

void Renderer::uploadSettlements(const Battle& battle) {
    bannerCity_.clear();
    bannerIsKeep_.clear();
    const sim::Continent& cont = battle.continent();
    const V3 o = battle.origin();
    std::vector<float> walls, towers, banners, houses, ruins, temples, sages;
    float flat[4];
    yawQuat(0, flat);
    float side[4];
    yawQuat(1.5707963f, side);
    const V3 stone{1, 1, 1};
    std::vector<float> drums, keeps, stairs, parapets, galleries;
    std::vector<uint32_t> houseCity, towerCity, keepCity;
    // The shade on the ground at each structure's foot (kDecalFs type 12): a box of half extents hx, hy turned by yaw,
    // its corners rounded by `round` (a round tower is all radius), fading out over `reach` metres.
    std::vector<float> shade, ruinGround;
    const auto shadeAt = [&](V3 at, float yaw, float hx, float hy, float round) {
        const float reach = 2.2f;
        shade.insert(shade.end(), {at.x, at.y, at.z, yaw, std::max(hx, hy) + round + reach, 0, 12, hx, hy, round, reach});
    };
    // Trodden earth (kDecalFs type 13), `radius` metres about a point: before a door, round a well.
    const auto wornAt = [&](V3 at, float radius, float seed) { shade.insert(shade.end(), {at.x, at.y, at.z, seed * 6.283f, radius, 0, 13, 0, 0, 0, seed}); };
    // What stands in the yards (meshes.h): drawn only, so each is set where a man seldom walks: against a house's
    // back or its end, beside its door, between two houses.
    std::vector<float> yard[kYardKinds];
    const auto prop = [&](Yard kind, V3 at, float yaw, V3 scale = {1, 1, 1}) {
        float q[4];
        yawQuat(yaw, q);
        pushInstance(yard[kind], at, q, scale, {1, 1, 1});
    };
    const auto local = [&](const sim::Vec3& p) { return toV3(p) - V3{o.x, o.y, 0}; };
    const auto yawOf = [](V3 d) { return std::atan2(d.y, d.x); };
    for (size_t ci = 0; ci < cont.cities().size(); ++ci) {
        const sim::Continent::City& c = cont.cities()[ci];
        const sim::Continent::Castle& k = c.castle;
        const V3 centre = local(c.pos);
        // The town as its holder dresses it (owner_look.h); setCityColours changes it as the town changes hands.
        const OwnerLook look = ownerLook(c.owner);
        const V3 colour = look.flag;
        // Curtain walls, corner to corner, in sections up to the walk; the gate
        // edge leaves an opening under a lintel. The parapet faces outward:
        // the sill, and the merlons between the embrasures, where the sim has them.
        using Castle = sim::Continent::Castle;
        const float sill = static_cast<float>(Castle::kParapetSill.toDouble()), merlon = static_cast<float>(Castle::kMerlonTop.toDouble());
        const float parapet = static_cast<float>(Castle::kParapetThick.toDouble()), crenel = static_cast<float>(Castle::kCrenelWidth.toDouble());
        for (const sim::Continent::Castle::Ring& ring : k.rings) {
            const size_t n = ring.corners.size();
            const float height = static_cast<float>(ring.walk().toDouble()), thick = static_cast<float>(ring.thick.toDouble());
            const float lintel = static_cast<float>(ring.height.toDouble()) * 0.62f;
            const float gate = static_cast<float>(ring.gateWidth.toDouble());
            for (size_t e = 0; e < n; ++e) {
                const V3 a = local(ring.corners[e]), b = local(ring.corners[(e + 1) % n]);
                V3 along = V3{b.x - a.x, b.y - a.y, 0};
                const float len = along.length();
                along = along * (1.0f / len);
                V3 out{along.y, -along.x, 0};
                if ((V3{centre.x - a.x, centre.y - a.y, 0}).dot(out) > 0) out = out * -1.0f;
                // Local +y must point out: yaw so that (cos, sin) = along and +y = out.
                const bool flip = along.x * out.y - along.y * out.x < 0;
                const V3 dir = flip ? along * -1.0f : along;
                float q[4];
                yawQuat(yawOf(dir), q);
                const auto section = [&](float s0, float s1, float z0, float h) {
                    const float mid = (s0 + s1) / 2, half = (s1 - s0) / 2;
                    pushInstance(walls, a + along * mid + V3{0, 0, z0}, q, {half, thick / 2, h}, {1, 1, 1});
                };
                std::vector<std::pair<float, float>> spans;
                if (ring.gateOn(e)) {
                    spans = {{0, len / 2 - gate / 2}, {len / 2 + gate / 2, len}};
                    // The lintel over the gate passage.
                    pushInstance(walls, a + along * (len / 2) + V3{0, 0, lintel}, q, {gate / 2 + 0.5f, thick / 2, height - lintel}, {0.95f, 0.95f, 0.95f});
                } else {
                    spans = {{0, len}};
                }
                for (const auto& [s0, s1] : spans) {
                    shadeAt(a + along * ((s0 + s1) / 2), yawOf(dir), (s1 - s0) / 2, thick / 2, 0);
                    const int pieces = std::max(1, static_cast<int>(std::ceil((s1 - s0) / 10.0f)));
                    for (int p = 0; p < pieces; ++p) section(s0 + (s1 - s0) * p / pieces, s0 + (s1 - s0) * (p + 1) / pieces, 0, height);
                }
                // The parapet along the outer edge: a sill the whole way, merlons between the embrasures.
                const V3 rim = out * (thick / 2 - parapet / 2);
                const auto stone = [&](float s0, float s1, float z0, float z1) {
                    if (s1 - s0 < 0.05f) return;
                    pushInstance(parapets, a + along * ((s0 + s1) / 2) + rim + V3{0, 0, z0}, q, {(s1 - s0) / 2, parapet / 2, z1 - z0}, {0.97f, 0.97f, 0.97f});
                };
                stone(0, len, height, height + sill);
                float from = 0;
                for (const sim::Fixed c : ring.crenels(e)) {
                    const float at = static_cast<float>(c.toDouble());
                    stone(from, at - crenel / 2, height + sill, height + merlon);
                    from = at + crenel / 2;
                }
                stone(from, len, height + sill, height + merlon);
            }
            // Round the inner side of each tower, the gallery the walk goes
            // round on, in pieces of a few degrees; its breast-high parapet
            // only where it stands clear of the wall's inner face, and up to
            // where it meets the next gallery's, where two run together.
            const float width = static_cast<float>(Castle::kGalleryWidth.toDouble()), rim = static_cast<float>(Castle::kGalleryParapet.toDouble());
            const std::vector<Castle::Gallery> gs = ring.galleries();
            for (size_t gi = 0; gi < gs.size(); ++gi) {
                const Castle::Gallery& gl = gs[gi];
                const V3 p = local(gl.pos) + V3{0, 0, height};
                const float r = static_cast<float>(gl.radius.toDouble());
                const V3 from = toV3(gl.from), mid = toV3(gl.mid);
                const float sweep = 2 * std::acos(std::clamp(from.dot(mid), -1.0f, 1.0f));
                const float turn = from.x * mid.y - from.y * mid.x > 0 ? 1.0f : -1.0f, start = std::atan2(from.y, from.x);
                // How far round from `from` this parapet meets another gallery's, inside the ring (or -1).
                const float ours = r + width - rim / 2;
                const auto meets = [&](const Castle::Gallery& other) {
                    const V3 c = local(other.pos) + V3{0, 0, height} - p;
                    const float theirs = static_cast<float>(other.radius.toDouble()) + width - rim / 2, d = std::hypot(c.x, c.y);
                    if (d >= ours + theirs || d <= std::fabs(ours - theirs)) return -1.0f;
                    const float along = (ours * ours - theirs * theirs + d * d) / (2 * d), off = std::sqrt(std::max(0.0f, ours * ours - along * along));
                    const V3 u{c.x / d, c.y / d, 0}, side{-u.y, u.x, 0};
                    V3 at = u * along + side * off;
                    if ((u * along - side * off).dot(mid) > at.dot(mid)) at = u * along - side * off;
                    return std::atan2(turn * (from.x * at.y - from.y * at.x), from.dot(at));
                };
                const float before = meets(gs[(gi + gs.size() - 1) % gs.size()]), after = meets(gs[(gi + 1) % gs.size()]);
                const auto pieces = [&](float t0, float t1, const auto& put) {
                    const int n = std::max(1, static_cast<int>(std::ceil((t1 - t0) / 0.21f)));
                    for (int i = 0; i < n; ++i) {
                        const float step = (t1 - t0) / n, a = start + turn * (t0 + step * (i + 0.5f));
                        const V3 out{std::cos(a), std::sin(a), 0};
                        float q[4];
                        yawQuat(std::atan2(-out.x, out.y), q);
                        put(out, q, (r + width) * std::tan(step / 2));
                    }
                };
                pieces(0, sweep, [&](V3 out, const float* q, float half) { pushInstance(galleries, p + out * r, q, {half * 1.02f, 1, 1}, {1, 1, 1}); });
                const float clear = std::asin(std::min(1.0f, thick / 2 / (r + width - rim)));
                const float t0 = std::max(clear, before), t1 = after >= 0 ? std::min(sweep - clear, after) : sweep - clear;
                if (t1 > t0)
                    pieces(t0, t1, [&](V3 out, const float* q, float half) {
                        pushInstance(parapets, p + out * (r + width - rim / 2), q, {half, rim / 2, 1.1f}, {0.97f, 0.97f, 0.97f});
                    });
            }
        }
        for (const sim::Continent::Castle::Tower& t : k.towers) {
            const float r = static_cast<float>(t.radius.toDouble()), h = static_cast<float>(t.height.toDouble());
            const V3 p = local(t.pos);
            shadeAt(p, 0, 0, 0, r);
            if (t.roofed) {
                pushInstance(towers, p, flat, {r, r, h}, look.cone);
                towerCity.push_back(static_cast<uint32_t>(ci));
            } else {
                pushInstance(drums, p, flat, {r, r, h}, stone);
            }
            pushInstance(banners, p + V3{0, 0, h + (t.roofed ? h * 0.75f : 0.4f)}, flat, {4.5f, 4.5f, 4.5f}, colour);
            bannerCity_.push_back(static_cast<uint32_t>(ci));
            bannerIsKeep_.push_back(0);
        }
        {
            float q[4];
            yawQuat(yawOf(toV3(k.keepAxis)), q);
            const float half = static_cast<float>(k.keepHalf.toDouble()), h = static_cast<float>(k.keepHeight.toDouble());
            const V3 p = local(k.keep);
            pushInstance(keeps, p, q, {half, half, h}, look.cone);  // (the stone ignores the tint; the turrets' caps wear it)
            shadeAt(p, yawOf(toV3(k.keepAxis)), half, half, 0);
            keepCity.push_back(static_cast<uint32_t>(ci));
            const float s = c.capital ? 14.0f : c.walled ? 9.0f : 6.0f;
            pushInstance(banners, p + V3{0, 0, h + 0.3f}, flat, {s, s, s}, colour);
            bannerCity_.push_back(static_cast<uint32_t>(ci));
            bannerIsKeep_.push_back(1);
        }
        for (const sim::Continent::Castle::Ramp& rp : k.ramps) {
            // The slope from the ground, then its landing beside the walk (a
            // block down to the ground, drawn as the curtain is: its top worn
            // as the walk's). Both turned as the wall they lie along, so the
            // paving runs on unbroken from the foot to the walk.
            const V3 foot = local(rp.foot), head = local(rp.head);
            V3 run{head.x - foot.x, head.y - foot.y, 0};
            const float len = run.length(), half = static_cast<float>(rp.halfWidth.toDouble());
            const float landing = static_cast<float>(sim::Continent::Castle::kRampLanding.toDouble());
            float q[4];
            yawQuat(yawOf(run), q);
            pushInstance(stairs, V3{(foot.x + head.x) / 2, (foot.y + head.y) / 2, foot.z}, q, {len / 2, half, head.z - foot.z}, {1, 1, 1});
            const V3 dir = run * (1.0f / len);
            shadeAt(V3{(foot.x + head.x) / 2, (foot.y + head.y) / 2, foot.z} + dir * (landing / 2), yawOf(run), (len + landing) / 2, half, 0);
            pushInstance(walls, V3{head.x, head.y, foot.z - 1} + dir * (landing / 2), q, {landing / 2, half, head.z - foot.z + 1}, {1, 1, 1});
        }
        for (size_t hi = 0; hi < k.houses.size(); ++hi) {
            const sim::Continent::Castle::House& hs = k.houses[hi];
            const float hx = static_cast<float>(hs.halfX.toDouble()), hy = static_cast<float>(hs.halfY.toDouble());
            // The house mesh's ridge runs along y; turn it to run along the longer side.
            float q[4];
            yawQuat(hx > hy ? 1.5707963f : 0, q);
            // (the roof wears the holder's colour; the shader varies each house's brightness itself)
            pushInstance(houses, local(hs.pos), q, hx > hy ? V3{hy, hx, static_cast<float>(hs.height.toDouble())} : V3{hx, hy, static_cast<float>(hs.height.toDouble())},
                         look.roof);
            houseCity.push_back(static_cast<uint32_t>(ci));
            const V3 at = local(hs.pos);
            shadeAt(at, 0, hx, hy, 0);
            // Its door looks out of the long side the mesh's +x is turned to; `ridge` runs along the house.
            const V3 door = hx > hy ? V3{0, 1, 0} : V3{1, 0, 0}, ridge = hx > hy ? V3{1, 0, 0} : V3{0, 1, 0};
            const float deep = std::min(hx, hy), wide = std::max(hx, hy), facing = yawOf(door);
            const uint32_t id = static_cast<uint32_t>(ci) * 7919u + static_cast<uint32_t>(hi) * 104729u;
            const auto roll = [&](uint32_t n) { return hash01(id + n * 2654435761u); };
            wornAt(at + door * (deep + 0.9f), 1.9f, roll(1));
            if (roll(2) < 0.5f) prop(kWoodpile, at - door * deep + ridge * ((roll(3) - 0.5f) * (wide - 1.2f)), facing + 3.1415927f);
            if (roll(4) < 0.55f) {
                const float end = roll(5) < 0.5f ? -1.0f : 1.0f;
                prop(kBarrel, at + door * (deep + 0.42f) + ridge * (end * wide * 0.72f), roll(6) * 6.283f);
                if (roll(7) < 0.5f) prop(kBarrel, at + door * (deep + 0.45f) + ridge * (end * (wide * 0.72f - 0.8f)), roll(8) * 6.283f, {0.85f, 0.85f, 0.8f});
            }
            if (roll(9) < 0.4f) {  // a length of fence from a back corner, along the house's line
                const float end = roll(10) < 0.5f ? -1.0f : 1.0f;
                prop(kFence, at - door * deep + ridge * (end * (wide + 2.0f)), yawOf(ridge), {2.0f, 1, 1});
            }
            if (roll(11) < (c.walled ? 0.12f : 0.3f)) prop(kCart, at - door * (deep + 1.3f) + ridge * ((roll(12) - 0.5f) * wide), yawOf(ridge) + (roll(13) - 0.5f) * 0.5f);
        }
        if (!k.houses.empty()) {
            // The well, between the keep and the first house and out of the straight way between them, the ground
            // trodden round it; in a walled town, market stalls beside it.
            const V3 from = local(k.keep), to = local(k.houses[0].pos);
            V3 way{to.x - from.x, to.y - from.y, 0};
            const float len = way.length(), keepHalf = static_cast<float>(k.keepHalf.toDouble());
            const float reach = static_cast<float>(std::max(k.houses[0].halfX, k.houses[0].halfY).toDouble());
            if (len > keepHalf * 1.42f + reach + 5.0f) {
                way = way * (1.0f / len);
                const V3 across{-way.y, way.x, 0};
                sim::Vec3 stands;
                if (!cont.wellOf(ci, stands)) continue;
                const V3 well = local(stands);
                prop(kWell, well, yawOf(way));
                wornAt(well, 3.2f, hash01(static_cast<uint32_t>(ci) * 613u));
                if (c.walled && len > keepHalf * 1.42f + reach + 9.0f) prop(kStall, well - across * 5.5f, yawOf(way) + 1.5707963f);
            }
        }
    }
    for (size_t si = 0; si < cont.sites().size(); ++si) {
        const sim::Continent::Site& st = cont.sites()[si];
        const V3 p = toV3(st.pos) - V3{o.x, o.y, 0};
        if (battle.siteCovers(p.x, p.y)) continue;  // (a match's site is laid over it)
        // Turned and sized as the battle lays out its stones (Region).
        float q[4];
        yawQuat(static_cast<float>(sim::Continent::Site::turns(si)) * 1.5707963f, q);
        const float s = static_cast<float>(sim::Continent::Site::size(st.kind));
        const float turn = static_cast<float>(sim::Continent::Site::turns(si)) * 1.5707963f;
        switch (st.kind) {
            case sim::Continent::Site::Kind::Ruin: {
                // No two of one stone: pale limestone, a warm sandstone, a dark grey, and between.
                static const V3 kStones[] = {{1.02f, 1.00f, 0.95f}, {1.10f, 0.96f, 0.78f}, {0.80f, 0.82f, 0.84f}, {0.95f, 0.90f, 0.82f}, {0.88f, 0.92f, 0.86f}};
                const uint32_t own = static_cast<uint32_t>(si) * 2654435761u + 77u;
                pushInstance(ruins, p, q, {s, s, s}, kStones[si % 5] * (0.95f + 0.1f * hash01(own)));
                shadeAt(p, turn, 0.44f * s, 0.35f * s, 0);
                const float c = std::cos(turn), sn = std::sin(turn), off = 0.152f * s;  // (the platform stands behind its stair)
                ruinGround.insert(ruinGround.end(), {p.x - sn * off, p.y + c * off, p.z, turn, 17.5f, 0, 17, 0.438f * s, 0.344f * s, 0, 5.5f});
                break;
            }
            case sim::Continent::Site::Kind::Temple:
                pushInstance(temples, p, q, {s, s, s}, {1, 1, 1});
                shadeAt(p, turn, 0.3f * s, 0.18f * s, 0);  // (meshes::temple: its hall; the colonnade stands in the hall's)
                break;
            case sim::Continent::Site::Kind::Sage:
                pushInstance(sages, p, q, {s, s, s}, {1, 1, 1});
                shadeAt(p, 0, 0, 0, 0.29f * s);
                break;
        }
    }
    // A match's site (King of the Hill: sim::SiteGround): its walls, a ruin's broken stone, drawn as the castles' are; and
    // the worn earth of the ring round its flag.
    {
        const std::vector<sim::WallSeg>& laid = battle.region().walls();
        for (size_t i = battle.siteWallsFrom(); i < laid.size(); ++i) {
            const sim::WallSeg& w = laid[i];
            const V3 a = toV3(w.a), b = toV3(w.b);
            const V3 along{b.x - a.x, b.y - a.y, 0};
            const float yaw = std::atan2(along.y, along.x), half = along.length() / 2, thick = static_cast<float>(w.halfThick.toDouble());
            float q[4];
            yawQuat(yaw, q);
            const V3 mid{(a.x + b.x) / 2, (a.y + b.y) / 2, a.z};
            const float tint = 0.86f + 0.08f * hash01(static_cast<uint32_t>(i) * 2246822519u);
            pushInstance(walls, mid, q, {half, thick, static_cast<float>(w.top.toDouble()) - a.z}, {tint, tint * 0.98f, tint * 0.94f});
            shadeAt(mid, yaw, half, thick, 0);
        }
        if (const BattleMode* mode = battle.mode()) {
            const ModeRing ring = mode->ring();
            const int steps = ring.on ? std::max(16, static_cast<int>(6.2831853f * ring.radius / 2.5f)) : 0;
            for (int k = 0; k < steps; ++k) {
                const float a = 6.2831853f * static_cast<float>(k) / static_cast<float>(steps);
                V3 at{ring.centre.x + std::cos(a) * ring.radius, ring.centre.y + std::sin(a) * ring.radius, 0};
                at.z = battle.heightAt(at.x, at.y);
                wornAt(at, 2.2f, hash01(static_cast<uint32_t>(k) * 7919u + 3u));
            }
        }
    }
    uploadMeshInstances(walls_, walls);
    uploadMeshInstances(parapets_, parapets);
    ownedHouses_ = {&cityHouses_, houses, houseCity, &OwnerLook::roof};
    ownedTowers_ = {&towers_, towers, towerCity, &OwnerLook::cone};
    ownedKeeps_ = {&keeps_, keeps, keepCity, &OwnerLook::cone};
    uploadMeshInstances(towers_, towers);
    uploadMeshInstances(drums_, drums);
    uploadMeshInstances(keeps_, keeps);
    uploadMeshInstances(stairs_, stairs);
    uploadMeshInstances(galleries_, galleries);
    bannerData_ = banners;  // retinted as towns change hands (setCityColours)
    uploadMeshInstances(banners_, banners);
    uploadMeshInstances(cityHouses_, houses);
    uploadRuins(ruins);  // the model, if it has come, else the box ruin (renderer_models.cpp)
    uploadMeshInstances(temples_, temples);
    uploadMeshInstances(sages_, sages);
    uploadDynamic(footShade_, shade);
    uploadDynamic(ruinGround_, ruinGround);
    for (int kind = 0; kind < kYardKinds; ++kind) uploadMeshInstances(yard_[kind], yard[kind]);

    uploadFarForest(battle);
}

// The continent's own trees, as cards, and the cover they make for the land to be shaded from.
void Renderer::uploadFarForest(const Battle& battle) {
    farForest_.grow(battle.continent(), battle.farGrid(), battle.origin());
    std::vector<std::vector<float>> byKind(pines_.size() + oaks_.size());
    for (const sim::Obstacle& o : farForest_.trees()) pushTree(o, sceneryId(battle, o), byKind);
    std::vector<float> data;
    for (size_t k = 0; k < byKind.size(); ++k) {
        for (size_t i = 0; i < byKind[k].size(); i += 13) {
            data.insert(data.end(), byKind[k].begin() + static_cast<long>(i), byKind[k].begin() + static_cast<long>(i) + 13);
            data.push_back(static_cast<float>(k));
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, farTrees_.instanceVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::max<size_t>(data.size(), 14) * 4), data.data(), GL_STATIC_DRAW);
    farTrees_.count = static_cast<GLsizei>(data.size() / 14);

    if (!forestMap_) glGenTextures(1, &forestMap_);
    glBindTexture(GL_TEXTURE_2D, forestMap_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, farForest_.densityX(), farForest_.densityY(), 0, GL_RED, GL_UNSIGNED_BYTE, farForest_.density().data());
    forestRect_[0] = farForest_.min().x;
    forestRect_[1] = farForest_.min().y;
    forestRect_[2] = 1.0f / (FarForest::kDensityCell * static_cast<float>(farForest_.densityX()));
    forestRect_[3] = 1.0f / (FarForest::kDensityCell * static_cast<float>(farForest_.densityY()));
}

void Renderer::setBoats(const std::vector<Prop>& boats) {
    std::vector<float> hulls, sails;
    for (const Prop& p : boats) {
        float q[4];
        yawQuat(p.yaw, q);
        pushInstance(hulls, p.pos, q, {p.scale, p.scale, p.scale}, {1, 1, 1});
        pushInstance(sails, p.pos, q, {p.scale, p.scale, p.scale}, p.tint);
    }
    uploadMeshInstances(ships_, hulls);
    uploadMeshInstances(sails_, sails);
}

void Renderer::setPiers(const std::vector<Prop>& piers) {
    std::vector<float> out;
    for (const Prop& p : piers) {
        float q[4];
        yawQuat(p.yaw, q);
        pushInstance(out, p.pos, q, {p.scale, p.scale * 0.09f, 5}, p.tint);
    }
    uploadMeshInstances(piers_, out);
}

namespace {
// A plain mesh as ground cover: its colours alone, nothing from the leaf atlas.
foliage::Mesh flatCover(const Mesh& mesh) {
    foliage::Mesh out;
    for (size_t i = 0; i + 9 <= mesh.data.size(); i += 9) {
        out.data.insert(out.data.end(), mesh.data.begin() + static_cast<long>(i), mesh.data.begin() + static_cast<long>(i) + 9);
        out.data.insert(out.data.end(), {-1.0f, 0.0f});
    }
    return out;
}
}  // namespace

bool Renderer::init(Battle& battle) {
    if (!buildPrograms()) return false;
    ensureShadowMap();
    // Textures the programs sample before the land that fills them exists (a skirmish has no territory; the title no
    // close-up land): one clear texel, so no unit is ever bound to nothing (Metal warns of an unloadable texture).
    const uint8_t clear[4] = {};
    for (GLuint* tex : {&detailMask_, &territoryTex_}) {
        glGenTextures(1, tex);
        glBindTexture(GL_TEXTURE_2D, *tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, clear);
    }
    makeCoverLayer(cover_layers_[0], foliage::grassClump(), 0, 0.37f);
    makeCoverLayer(cover_layers_[1], foliage::flowers(), 1, 1.71f);
    makeCoverLayer(cover_layers_[2], flatCover(meshes::pebbles()), 2, 2.93f);
    makeCoverLayer(cover_layers_[3], flatCover(meshes::twigs()), 3, 4.19f);
    makeCoverLayer(cover_layers_[4], foliage::fern(), 4, 5.57f);
    makeCoverLayer(cover_layers_[5], foliage::grassBlades(), 0, 6.83f);
    makeBatch(marks_, {3, 4, 4}, Battle::kMaxGroundMarks);
    makeBatch(craterMarks_, {3, 4, 4}, kCraterMarks);
    makeBatch(ribbons_, {3, 3, 2, 2}, 0);
    makeBatch(waterfalls_, {3, 3, 4}, 0);
    makeBatch(rockRings_, {3, 3, 4}, 0);
    makeBatch(detailRockRings_, {3, 3, 4}, 0);
    makeBatch(remainArrows_, {3, 3, 2}, Battle::kMaxRemains);
    makeBatch(sceneryShadows_, {3, 4, 4}, 0);
    makeBatch(footShade_, {3, 4, 4}, 0);
    makeBatch(ruinGround_, {3, 4, 4}, 0);
    const auto makeAll = [&](std::vector<MeshBatch>& out, const std::vector<Mesh>& meshes, float sway) {
        out.resize(meshes.size());
        for (size_t v = 0; v < meshes.size(); ++v) makeMeshBatch(out[v], meshes[v], sway);
    };
    makeAll(rocks_, meshes::rockVariants(), 0);
    makeMeshBatch(stumps_, meshes::stump(), 0);
    makeMeshBatch(houses_, meshes::house(), 0);
    makeMeshBatch(pillars_, meshes::pillar(), 0);
    makeMeshBatch(capsules_, meshes::capsule(), 0);
    makeMeshBatch(spheres_, meshes::sphere(), 0);
    makeMeshBatch(boulders_, meshes::boulder(), 0);
    makeMeshBatch(satchels_, meshes::satchel(), 0);
    makeMeshBatch(kegs_, meshes::keg(), 0);
    makeMeshBatch(spade_, meshes::spade(), 0);
    for (int k = 0; k < 2; ++k) makeMeshBatch(heather_[k], meshes::heather(k == 1), 0.06f), heather_[k].part = Part::Cover;
    makeMeshBatch(trunks_, meshes::trunk(), 0);
    makeMeshBatch(columns_, meshes::pillar(), 0);
    makeMeshBatch(walls_, meshes::curtain(), 0);
    makeMeshBatch(parapets_, meshes::block(), 0);
    makeMeshBatch(drums_, meshes::drum(), 0);
    makeMeshBatch(keeps_, meshes::keep(), 0);
    makeMeshBatch(stairs_, meshes::ramp(), 0);  // the castles' ramps
    makeMeshBatch(galleries_, meshes::gallery(static_cast<float>(sim::Continent::Castle::kGalleryWidth.toDouble())), 0);
    makeMeshBatch(gates_, meshes::gate(false), 0);
    makeMeshBatch(brokenGates_, meshes::gate(true), 0);
    makeMeshBatch(leavesLeft_, meshes::gateLeaf(false), 0);
    makeMeshBatch(leavesRight_, meshes::gateLeaf(true), 0);
    for (MeshBatch* b : {&walls_, &parapets_, &towers_, &drums_, &stairs_, &galleries_}) b->masonry = MeshBatch::Masonry::Ashlar;
    makeMeshBatch(towers_, meshes::tower(), 0);
    makeMeshBatch(banners_, meshes::banner(), 0.02f);
    makeMeshBatch(cityHouses_, meshes::house(), 0);
    houses_.house = cityHouses_.house = true;
    cityHouses_.owned = towers_.owned = keeps_.owned = true;
    makeMeshBatch(ruins_, meshes::ruin(), 0);
    makeMeshBatch(temples_, meshes::temple(), 0);
    makeMeshBatch(sages_, meshes::sageTower(), 0);
    // Every town structure is of the castles' stone, under the houses' tiles: one material for all of them.
    makeMeshBatch(yard_[kWell], meshes::well(), 0);
    makeMeshBatch(yard_[kWoodpile], meshes::woodpile(), 0);
    makeMeshBatch(yard_[kCart], meshes::cart(), 0);
    makeMeshBatch(yard_[kStall], meshes::stall(), 0);
    makeMeshBatch(yard_[kFence], meshes::fence(), 0);
    makeMeshBatch(yard_[kBarrel], meshes::barrel(), 0);
    for (MeshBatch* b : {&keeps_, &temples_, &sages_}) b->masonry = MeshBatch::Masonry::Building;
    for (MeshBatch* b : {&walls_, &towers_, &drums_, &keeps_, &stairs_, &houses_, &cityHouses_, &temples_, &sages_}) b->grounded = true;
    for (MeshBatch& b : yard_) b.masonry = MeshBatch::Masonry::Building, b.grounded = true;
    makeMeshBatch(logs_, meshes::log(), 0);
    makeMeshBatch(fallenTrunks_, meshes::charredTrunk(), 0);
    fallenTrunks_.lod = 1;  // (seen as far as the trees are: a burnt wood is its fallen trunks)
    fallenTrunks_.part = Part::Trees;
    makeMeshBatch(tornRoots_, meshes::tornRoots(), 0);
    tornRoots_.lod = 1, tornRoots_.part = Part::Trees;
    fallenShown_ = 0;
    makeMeshBatch(palisades_, meshes::palisade(), 0);
    makeMeshBatch(palisadeStumps_, meshes::palisadeStumps(), 0);
    makeMeshBatch(abatis_, meshes::abatis(), 0);
    makeMeshBatch(abatisCleared_, meshes::abatisCleared(), 0);
    makeMeshBatch(watchtowers_, meshes::watchtower(), 0);
    makeMeshBatch(barricades_, meshes::barricade(), 0);
    makeMeshBatch(ballistas_, meshes::ballista(), 0);
    makeMeshBatch(timber_, meshes::timberPiece(), 0);
    for (MeshBatch* b : timberWorks()) b->masonry = MeshBatch::Masonry::Timber, b->grounded = b != &timber_ && b != &ballistas_;
    makeMeshBatch(ships_, meshes::ship(), 0);
    makeMeshBatch(sails_, meshes::sail(), 0.01f);
    makeMeshBatch(piers_, meshes::pier(), 0);
    makePorts();
    // The flags that rise and fall: the castles' banner in two (no sway: the
    // cloth must stay on its pole), waving like it.
    makeMeshBatch(poles_, meshes::bannerPole(), 0);
    makeMeshBatch(cloths_, meshes::bannerCloth(), 0);
    banners_.cloth = cloths_.cloth = true;
    makeAll(detailRocks_, meshes::rockVariants(), 0);
    makeMeshBatch(detailLogs_, meshes::log(), 0);
    makeMeshBatch(detailStumps_, meshes::stump(), 0);
    // Rocks and logs only near the camera (see ILLYRIA_SCENERY_VS).
    for (auto* list : {&rocks_, &detailRocks_})
        for (MeshBatch& b : *list) b.lod = 2, b.rock = true, b.part = Part::Clutter;
    for (MeshBatch* b : {&logs_, &stumps_, &detailLogs_, &detailStumps_}) b->lod = 2, b->part = Part::Clutter;
    for (MeshBatch* b : {&capsules_, &spheres_, &boulders_, &satchels_, &kegs_, &trunks_, &columns_, &spade_}) b->part = Part::Effects;
    makeBatch(dynamicDecals_, {3, 4, 4}, 0);
    makeBatch(bigDecals_, {3, 4, 4}, 0);
    makeBatch(flyingArrows_, {3, 3, 2}, 0);
    makeArrows();
    makeBatch(orbs_, {3, 1}, 0);
    glGenVertexArrays(1, &emptyVao_);  // for what draws from no buffer: the sky, the screen's passes
    makeBatch(particles_, {3, 4, 3}, 0);
    makeBatch(bars_, {3, 4}, 0);
    makeBatch(dots_, {3, 4, 2}, 0);
    makeTrees();
    reset(battle);
    return true;
}

void Renderer::reset(Battle& battle) {
    marksUploaded_ = 0;
    marks_.count = craterMarks_.count = 0;
    craterMarksAdded_ = 0;
    craterWorld_ = nullptr;
    resetFire();  // (before the marks, whose craters bare its ground)
    zeroBatch(remainArrows_, Battle::kMaxRemains);
    remainArrows_.count = 0;
    battle.takeDirtyRemains();
    debrisLooks_.clear();
    stoneLooks_.clear();
    remainLooks_.clear();
    landed_.clear();
    gibCounts_.clear(), scraps_.clear(), torn_.clear(), shafts_.clear();
    // The close-up patch belongs to the old battlefield's coordinates.
    patchLand_.count = 0;
    patchRow_ = -1;
    patchCentre_ = {1e9f, 1e9f, 0};
    patch_[0] = patch_[1] = 1e9f;
    patch_[2] = patch_[3] = -1e9f;
    uploadTerrain(battle);
    uploadScenery(battle);
    uploadCanopy(battle);
    uploadContinent(battle);
    resetDetail(battle);
    lastSeen_.clear();
    clipMemory_.clear();
    soldierMemory_.clear();
    going_.clear();
    dolls_.clear();
    mounts_.clear();
    seenGen_.clear();
    gatesShown_.clear();
}

void Renderer::uploadTerrain(const Battle& battle) {
    cells_ = Battle::kTerrainCells;
    cellSize_ = Battle::kCellSize;
    const int n = cells_ + 1;
    const std::vector<float>& h = battle.heights();

    if (!heightTex_) glGenTextures(1, &heightTex_);
    glBindTexture(GL_TEXTURE_2D, heightTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, n, n, 0, GL_RED, GL_FLOAT, h.data());

    std::vector<float> verts;
    verts.reserve(static_cast<size_t>(n) * n * 6);
    const auto at = [&](int x, int y) {
        x = std::clamp(x, 0, cells_);
        y = std::clamp(y, 0, cells_);
        return h[static_cast<size_t>(y) * n + x];
    };
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const float dx = (at(x + 1, y) - at(x - 1, y)) / (2 * cellSize_);
            const float dy = (at(x, y + 1) - at(x, y - 1)) / (2 * cellSize_);
            const V3 nrm = V3{-dx, -dy, 1}.normalized();
            verts.insert(verts.end(), {x * cellSize_, y * cellSize_, at(x, y), nrm.x, nrm.y, nrm.z});
        }
    }
    // Two triangles per cell split along the (x, y)-(x+1, y+1) diagonal, matching
    // Terrain::heightAt so ground contact looks exact.
    std::vector<uint32_t> idx;
    idx.reserve(static_cast<size_t>(cells_) * cells_ * 6);
    for (int y = 0; y < cells_; ++y) {
        for (int x = 0; x < cells_; ++x) {
            const uint32_t a = y * n + x, b = a + 1, c = a + n, d = c + 1;
            idx.insert(idx.end(), {a, b, d, a, d, c});
        }
    }
    terrainIndexCount_ = static_cast<GLsizei>(idx.size());

    if (!terrainVao_) {
        glGenVertexArrays(1, &terrainVao_);
        glGenBuffers(1, &terrainVbo_);
        glGenBuffers(1, &terrainIbo_);
    }
    glBindVertexArray(terrainVao_);
    glBindBuffer(GL_ARRAY_BUFFER, terrainVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * 4), verts.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, terrainIbo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
}

void Renderer::uploadMarks(const Battle& battle) {
    const float tickSeconds = 1.0f / sim::kTicksPerSecond;
    const uint64_t total = battle.groundMarksAdded();
    if (total - marksUploaded_ > Battle::kMaxGroundMarks) marksUploaded_ = total - Battle::kMaxGroundMarks;
    glBindBuffer(GL_ARRAY_BUFFER, marks_.vbo);
    for (; marksUploaded_ < total; ++marksUploaded_) {
        const size_t slot = marksUploaded_ % Battle::kMaxGroundMarks;
        const GroundMark& m = battle.groundMarks()[slot];
        const float type = m.kind == GroundMark::Kind::Blood ? kDecalBlood
                           : m.kind == GroundMark::Kind::Crater ? kDecalCrater
                           : m.kind == GroundMark::Kind::Furrow ? kDecalFurrow
                                                                : kDecalDust;
        if (m.kind == GroundMark::Kind::Crater) stampBare(m.pos.x, m.pos.y, m.size * 0.4f);  // a blast's hole bears no plants
        const float data[kDecalFloats] = {m.pos.x, m.pos.y, m.pos.z, m.yaw, m.size, m.tick * tickSeconds, type,
                                          m.dark ? 1.0f : 0.0f, 0, 0, static_cast<float>(m.seed % 1000) / 1000.0f};
        // A blast's scar is drawn by itself, finely cut, so that it lies in its hole; its place here is left empty.
        if (m.kind == GroundMark::Kind::Crater && m.size > 2.0f) {
            glBindBuffer(GL_ARRAY_BUFFER, craterMarks_.vbo);
            glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>((craterMarksAdded_++ % kCraterMarks) * sizeof data), sizeof data, data);
            craterMarks_.count = static_cast<GLsizei>(std::min<uint64_t>(craterMarksAdded_, kCraterMarks));
            glBindBuffer(GL_ARRAY_BUFFER, marks_.vbo);
            const float none[kDecalFloats] = {};
            glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(slot * sizeof none), sizeof none, none);
            continue;
        }
        glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(slot * sizeof data), sizeof data, data);
    }
    marks_.count = static_cast<GLsizei>(battle.groundMarks().size());
}

void Renderer::uploadRemains(Battle& battle) {
    const float tickSeconds = 1.0f / sim::kTicksPerSecond;
    const auto& remains = battle.world().remains();
    glBindBuffer(GL_ARRAY_BUFFER, remainArrows_.vbo);
    for (uint32_t slot : battle.takeDirtyRemains()) {
        if (slot >= remains.size()) continue;
        const sim::Remain& r = remains[slot];
        // A body part keeps the look it flew with (renderer_gibs.cpp), and the one it has as the water carries it on.
        if (slot >= remainLooks_.size()) remainLooks_.resize(slot + 1);
        if (GibLook& had = remainLooks_[slot]; had.type >= 0 && had.kind == r.kind && had.owner == r.owner && r.kind != sim::RemainKind::None &&
                                               (had.pos - toV3(r.pos)).length() < 0.6f)
            had.pos = toV3(r.pos);
        else
            remainLooks_[slot] = restingLook(battle, r, slot);
        float arrow[kArrowFloats] = {0, 0, 0, 0, 0, 0, 0, 3};
        if (r.kind == sim::RemainKind::Arrow) {
            const V3 pos = toV3(r.pos), dir = toV3(r.dir);
            const float state = arrowState(battle, pos, dir);
            const float a[kArrowFloats] = {pos.x, pos.y, pos.z, dir.x, dir.y, dir.z, r.tick * tickSeconds, state};
            std::copy(a, a + kArrowFloats, arrow);
        }
        glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(slot * sizeof arrow), sizeof arrow, arrow);
    }
    remainArrows_.count = static_cast<GLsizei>(remains.size());
}

void Renderer::makeCoverLayer(CoverLayer& l, const foliage::Mesh& mesh, float kind, float seed) {
    l.kind = kind;
    l.seed = seed;
    l.vertices = mesh.vertexCount();
    glGenVertexArrays(1, &l.vao);
    glGenBuffers(1, &l.vbo);
    glBindVertexArray(l.vao);
    glBindBuffer(GL_ARRAY_BUFFER, l.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.data.size() * 4), mesh.data.data(), GL_STATIC_DRAW);
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, i < 3 ? 3 : 2, GL_FLOAT, GL_FALSE, foliage::Mesh::kFloats * 4, reinterpret_cast<const void*>(static_cast<uintptr_t>(i * 12)));
    }
    glBindVertexArray(0);
}

void Renderer::drawCover(const Camera& camera, double timeSeconds, float gameSeconds) {
    // From high up the blades are sub-pixel and the painted ground stands in.
    if (!(features_ & kGroundCover) || camera.distance() > 110.0f) return;
    const bool dense = features_ & kCoverDense;
    // Spacing (m) and grid size per layer: grass, flowers, pebbles, twigs, ferns; and, close down, single blades of grass.
    const float spacing[6] = {dense ? 0.42f : 0.6f, dense ? 1.1f : 1.5f, dense ? 1.4f : 1.9f, dense ? 1.6f : 2.2f, dense ? 1.3f : 1.8f, 0.27f};
    const int grid[6] = {dense ? 200 : 110, dense ? 76 : 44, dense ? 60 : 36, dense ? 52 : 30, dense ? 64 : 38, camera.distance() > 34.0f ? 0 : dense ? 88 : 56};
    // On the battlefield, and off it on the close-up land: a pass for each the grid reaches.
    const V3 t = camera.target();
    const float reach = 50.0f;
    const bool onField = t.x > -reach && t.y > -reach && t.x < Battle::kWorldSize + reach && t.y < Battle::kWorldSize + reach;
    const bool offField = detailOn_ && !(t.x > reach && t.y > reach && t.x < Battle::kWorldSize - reach && t.y < Battle::kWorldSize - reach);
    for (int pass = 0; pass < 2; ++pass) {
        if (!(pass == 0 ? onField : offField)) continue;
        setCommon(cover_, camera, timeSeconds, gameSeconds);
        if (pass == 1) bindDetail(cover_);
        bindLeaves(cover_);
        {   // The ruin nearest the camera: little grows about it.
            float near[4] = {0, 0, 0, 0}, best = 200.0f * 200.0f;
            for (size_t k = 0; k + 13 <= ruinInstances_.size(); k += 13) {
                const float* in = &ruinInstances_[k];
                const float dx = in[0] - camera.target().x, dy = in[1] - camera.target().y, d2 = dx * dx + dy * dy;
                if (d2 >= best) continue;
                best = d2;
                const float turn = 2 * std::atan2(in[5], in[6]), c = std::cos(turn), sn = std::sin(turn), off = 0.152f * in[7];
                near[0] = in[0] - sn * off, near[1] = in[1] + c * off;
                near[2] = (std::fabs(c) * 0.438f + std::fabs(sn) * 0.344f) * in[7], near[3] = (std::fabs(sn) * 0.438f + std::fabs(c) * 0.344f) * in[7];
            }
            glUniform4f(cover_.ruin, near[0], near[1], near[2], near[3]);
        }
        {   // The graves nearest, dug or filled: no grass on them.
            std::vector<std::pair<float, std::array<float, 4>>> lie;
            for (const Grave& g : graves_) {
                if (!g.mound && g.dug < 0.12f) continue;
                const V3& at = g.mound ? g.at : g.pit;
                const float turn = static_cast<float>(g.seed % 628u) * 0.01f, away = std::hypot(at.x - t.x, at.y - t.y);
                if (away < 90.0f) lie.push_back({away, {at.x, at.y, std::cos(turn), std::sin(turn)}});
            }
            const size_t n = std::min<size_t>(24, lie.size());
            std::partial_sort(lie.begin(), lie.begin() + static_cast<long>(n), lie.end());
            float all[4] = {0, 0, 0, static_cast<float>(n)}, ways[96];
            for (size_t k = 0; k < n; ++k) std::copy(lie[k].second.begin(), lie[k].second.end(), ways + k * 4), all[0] += ways[k * 4] / all[3], all[1] += ways[k * 4 + 1] / all[3];
            for (size_t k = 0; k < n; ++k) all[2] = std::max(all[2], std::hypot(ways[k * 4] - all[0], ways[k * 4 + 1] - all[1]) + 1.6f);
            if (n) glUniform4fv(cover_.graves, static_cast<GLsizei>(n), ways);
            glUniform4fv(cover_.gravesAll, 1, all);
        }
        for (int i = 0; i < 6; ++i) {
            const CoverLayer& l = cover_layers_[i];
            if (grid[i] == 0) continue;
            glUniform4f(cover_.cover, spacing[i], static_cast<float>(grid[i]), l.seed, l.kind);
            glBindVertexArray(l.vao);
            drawArrays(GL_TRIANGLES, 0, l.vertices, grid[i] * grid[i]);
        }
    }
}

void Renderer::renderShadowMap(const Camera& camera, double timeSeconds, float gameSeconds) {
    shadowInfo_[2] = 0;  // no shadows unless drawn below
    if (!(features_ & kShadows) || camera.distance() > 1400.0f) return;
    const bool high = features_ & kShadowsHigh;
    // A square around the camera target, wide enough for what is on screen.
    const float radius = std::clamp(camera.distance() * 1.7f + 40.0f, 60.0f, high ? 900.0f : 550.0f);
    const V3 sun = sunDir();
    const V3 centre = camera.target();
    const M4 view = M4::lookAt(centre + sun * 1500.0f, centre, {0, 0, 1});
    // Snap to whole texels so the shadows do not crawl as the camera pans.
    const float texel = 2 * radius / static_cast<float>(shadowSize_);
    const float* v = view.m;
    float cx = v[0] * centre.x + v[4] * centre.y + v[8] * centre.z + v[12];
    float cy = v[1] * centre.x + v[5] * centre.y + v[9] * centre.z + v[13];
    cx = std::floor(cx / texel) * texel;
    cy = std::floor(cy / texel) * texel;
    // Depth only as deep as the area needs: the bias is a few centimetres, so
    // soldiers shadow the ground right at their feet.
    const float depthNear = 1500.0f - radius - 400.0f, depthFar = 1500.0f + radius + 400.0f;
    lightViewProj_ = M4::ortho(cx - radius, cx + radius, cy - radius, cy + radius, depthNear, depthFar) * view;
    shadowInfo_[0] = 1.0f / static_cast<float>(shadowSize_);
    shadowInfo_[1] = radius * 0.7f;
    shadowInfo_[2] = radius * 0.95f;
    shadowInfo_[3] = (0.06f + texel * 1.2f) / (depthFar - depthNear) * 2.0f * 0.5f;  // metres, in [0, 1] depth
    shadowMore_[0] = texel;
    shadowMore_[1] = 1.0f / (depthFar - depthNear);

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, shadowSize_, shadowSize_);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.0f);
    viewProjOverride_ = &lightViewProj_;
    const int features = features_;
    features_ &= ~kShadows;  // casters do not sample the map they are drawn into
    part_ = Part::Shadows;
    const bool holes = craterFieldVerts_ + craterDetailVerts_ > 0;  // (the land's own programs never pay for the holes' cut)
    setCommon(holes ? landHole_ : terrainDepth_, camera, timeSeconds, gameSeconds);
    glBindVertexArray(terrainVao_);
    drawElements(GL_TRIANGLES, terrainIndexCount_, GL_UNSIGNED_INT);
    drawDetailTerrain(holes ? patchHole_ : detailDepth_, camera, timeSeconds, gameSeconds);
    if (holes) drawCraterLand(camera, timeSeconds, gameSeconds, true);
    setCommon(meshDepth_, camera, timeSeconds, gameSeconds);
    std::vector<MeshBatch*> casters = scenery(true);
    for (MeshBatch* b : {&walls_, &parapets_, &towers_, &drums_, &keeps_, &stairs_, &galleries_, &banners_, &cityHouses_, &ruins_, &temples_, &sages_, &bridges_, &gates_, &brokenGates_, &leavesLeft_, &leavesRight_, &poles_, &cloths_, &portBays_, &portPlanks_, &portShips_, &portCloth_, &portCrates_, &portBarrels_}) casters.push_back(b);
    for (MeshBatch* b : timberWorks()) casters.push_back(b);
    for (MeshBatch& b : yard_) casters.push_back(&b);
    for (MeshBatch* b : casters) {
        if (b->count == 0) continue;
        glUniform1f(meshDepth_.sway, b->sway);
        glUniform1f(meshDepth_.lod, b->lod);
        glUniform1f(meshDepth_.flag, b->cloth ? 1.0f : 0.0f);  // the waving cloth's shadow
        glBindVertexArray(b->vao);
        drawArrays(GL_TRIANGLES, 0, b->vertices, b->count);
    }
    drawTrees(camera, timeSeconds, gameSeconds);
    drawModel(modelDepth_, ruinModel_, camera, timeSeconds, gameSeconds);
    if (rubbleShown(camera))
        for (Model& m : rubble_) drawModel(modelDepth_, m, camera, timeSeconds, gameSeconds);
    for (int k = 0; k < kTombDark; ++k) drawModel(modelDepth_, tomb_[k], camera, timeSeconds, gameSeconds);
    for (Model& m : stills_) drawModel(modelDepth_, m, camera, timeSeconds, gameSeconds);
    drawSoldiers(camera, timeSeconds, gameSeconds, true);
    features_ = features;
    viewProjOverride_ = nullptr;
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, frameFbo_);
}

void Renderer::setFeatures(int features) {
    features_ = features;
    ensureShadowMap();
}

void Renderer::ensureShadowMap() {
    // A real map only when shadows are on; otherwise a 1x1 stand-in keeps
    // every program's shadow sampler bound to a depth texture.
    if (!blankShadowTex_) {
        // Bound in place of the real map while it is being drawn (a texture
        // may not be sampled and rendered to at once, even unread).
        glGenTextures(1, &blankShadowTex_);
        glBindTexture(GL_TEXTURE_2D, blankShadowTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 1, 1, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    }
    const int size = (features_ & kShadows) ? ((features_ & kShadowsHigh) ? 2048 : 1024) : 1;
    if (size == shadowSize_) return;
    shadowSize_ = size;
    if (!shadowTex_) glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    if (!shadowFbo_) glGenFramebuffers(1, &shadowFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    const GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, frameFbo_);
}

void Renderer::uploadCanopy(const Battle& battle) {
    // How much tree crown covers each 2 m of the battlefield, softened: the
    // ground under groves is shaded and littered rather than grassy.
    const int n = 512;
    const float texel = Battle::kWorldSize / n;
    std::vector<float> cover(static_cast<size_t>(n) * n, 0.0f);
    for (const sim::Obstacle& o : battle.region().obstacles()) {
        float crown = 0;
        if (o.kind == sim::Obstacle::Kind::Pine) crown = 2.6f;
        else if (o.kind == sim::Obstacle::Kind::Oak) crown = 3.6f;
        else if (o.kind == sim::Obstacle::Kind::Bush) crown = 1.2f;
        if (crown == 0) continue;
        const V3 p = toV3(o.pos);
        const int r = static_cast<int>(std::ceil(crown * 1.6f / texel));
        const int cx = static_cast<int>(p.x / texel), cy = static_cast<int>(p.y / texel);
        for (int y = std::max(0, cy - r); y <= std::min(n - 1, cy + r); ++y) {
            for (int x = std::max(0, cx - r); x <= std::min(n - 1, cx + r); ++x) {
                const float dx = (x + 0.5f) * texel - p.x, dy = (y + 0.5f) * texel - p.y;
                const float d = std::sqrt(dx * dx + dy * dy) / (crown * 1.6f);
                if (d < 1) cover[static_cast<size_t>(y) * n + x] += (1 - d * d) * (o.kind == sim::Obstacle::Kind::Bush ? 0.3f : 0.6f);
            }
        }
    }
    std::vector<uint8_t> bytes(cover.size());
    for (size_t i = 0; i < cover.size(); ++i) bytes[i] = static_cast<uint8_t>(std::min(1.0f, cover[i]) * 255);
    if (!canopyTex_) glGenTextures(1, &canopyTex_);
    glBindTexture(GL_TEXTURE_2D, canopyTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, n, n, 0, GL_RED, GL_UNSIGNED_BYTE, bytes.data());
}

void Renderer::setCommon(const Program& p, const Camera& camera, double timeSeconds, float gameSeconds) {
    glUseProgram(p.id);
    const M4 vp = viewProjOverride_ ? *viewProjOverride_ : camera.viewProjection();
    glUniformMatrix4fv(p.viewProj, 1, GL_FALSE, vp.m);
    const V3 eye = camera.eye();
    glUniform3f(p.eye, eye.x, eye.y, eye.z);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, heightTex_);
    glUniform1i(p.heights, 0);
    glUniform1f(p.cells, static_cast<float>(cells_));
    if (p.wrap >= 0) glUniform1f(p.wrap, 0.0f);  // the battlefield's textures (bindDetail: the close-up land's)
    if (p.detailRect >= 0) glUniform4fv(p.detailRect, 1, detailRect_);
    if (p.detailFade >= 0) glUniform1f(p.detailFade, detailFade_);
    if (p.detailMask >= 0) {
        glActiveTexture(GL_TEXTURE9);
        glBindTexture(GL_TEXTURE_2D, detailMask_);
        glUniform1i(p.detailMask, 9);
        glActiveTexture(GL_TEXTURE0);
    }
    glUniform1f(p.cellSize, cellSize_);
    glUniform1f(p.time, static_cast<float>(std::fmod(timeSeconds, 3600.0)));
    glUniform1f(p.gameSeconds, gameSeconds);
    glUniform1f(p.camDist, camera.distance());
    glUniform1f(p.pxScale, 2.0f * std::tan(Camera::kFovY / 2) / camera.height());
    const V3 f = (camera.target() - eye).normalized();
    const V3 right = f.cross({0, 0, 1}).normalized();
    glUniform3f(p.camRight, right.x, right.y, right.z);
    glUniform1f(p.water, waterLevel_);
    if (p.uw >= 0) glUniform4fv(p.uw, 1, underwater_);
    if (p.waterFx >= 0) {
        glUniform4f(p.waterFx, static_cast<float>(waterRings_), static_cast<float>(waterDyes_), 0.0f, 0.0f);
        if (p.ripples >= 0 && waterRings_ > 0) glUniform4fv(p.ripples, waterRings_, waterRing_);
        if (p.dye >= 0 && waterDyes_ > 0) glUniform4fv(p.dye, waterDyes_, waterDye_);
        if (p.ringBox >= 0) glUniform4fv(p.ringBox, 1, ringBox_);
        if (p.dyeBox >= 0) glUniform4fv(p.dyeBox, 1, dyeBox_);
    }
    if (p.waterTex >= 0) {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, waterTex_);
        glUniform1i(p.waterTex, 3);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.hole >= 0) glUniform4f(p.hole, 0, 0, Battle::kWorldSize, Battle::kWorldSize);
    glUniform1i(p.features, features_);
    if (p.shadowMap >= 0) {
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, viewProjOverride_ ? blankShadowTex_ : shadowTex_);
        glUniform1i(p.shadowMap, 4);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.territoryInfo >= 0) {  // renderer_flags.cpp
        glUniform4fv(p.territoryInfo, 1, territoryInfo_);
        glActiveTexture(GL_TEXTURE10);
        glBindTexture(GL_TEXTURE_2D, territoryTex_);
        glUniform1i(p.territory, 10);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.lightViewProj >= 0) glUniformMatrix4fv(p.lightViewProj, 1, GL_FALSE, lightViewProj_.m);
    if (p.shadowInfo >= 0) glUniform4fv(p.shadowInfo, 1, shadowInfo_);
    if (p.shadowMore >= 0) glUniform4fv(p.shadowMore, 1, shadowMore_);
    if (p.forestMap >= 0) {
        glActiveTexture(GL_TEXTURE14);
        glBindTexture(GL_TEXTURE_2D, forestMap_);
        glUniform1i(p.forestMap, 14);
        glUniform4fv(p.forestRect, 1, forestRect_);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.farField >= 0) {
        glActiveTexture(GL_TEXTURE15);
        glBindTexture(GL_TEXTURE_2D, farFieldTex_);
        glUniform1i(p.farField, 15);
        glUniform4fv(p.farFieldRect, 1, farFieldRect_);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.holes >= 0) {
        glActiveTexture(GL_TEXTURE18);
        glBindTexture(GL_TEXTURE_2D, holeTex_);
        glUniform1i(p.holes, 18);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(p.holed, holeCells_.empty() ? 0 : 1);
    }
    if (p.mood >= 0) glUniform4fv(p.mood, 11, moodUniform_);
    if (p.frostCount >= 0) {
        glUniform1i(p.frostCount, frostCount_);
        if (p.frost >= 0 && frostCount_ > 0) glUniform4fv(p.frost, frostCount_, &frost_[0][0]);
    }
    if (p.climate >= 0) {
        glActiveTexture(GL_TEXTURE17);
        glBindTexture(GL_TEXTURE_2D, climateTex_);
        glUniform1i(p.climate, 17);
        glUniform4fv(p.climateRect, 1, climateRect_);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.focus >= 0) glUniform2f(p.focus, camera.target().x, camera.target().y);
    if (p.flow >= 0) {
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, flowTex_);
        glUniform1i(p.flow, 6);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.canopy >= 0) {
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, canopyTex_);
        glUniform1i(p.canopy, 5);
        glActiveTexture(GL_TEXTURE0);
    }
    if (p.burn >= 0) {
        glActiveTexture(GL_TEXTURE16);
        glBindTexture(GL_TEXTURE_2D, burnTex_);
        glUniform1i(p.burn, 16);
        glActiveTexture(GL_TEXTURE0);
        if (p.burnOn >= 0) glUniform1f(p.burnOn, fireTiles_.empty() && !bareGround_ ? 0.0f : 1.0f);
    }
    if (p.fireLightCount >= 0) {
        glUniform1i(p.fireLightCount, fireLights_);
        if (p.fireLights >= 0 && fireLights_ > 0) glUniform4fv(p.fireLights, fireLights_, fireLight_);
    }
    if (p.ground >= 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, groundTex_);
        glUniform1i(p.ground, 1);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, roadTex_);
        glUniform1i(p.road, 2);
        if (p.worn >= 0) glUniform1f(p.worn, worn_);
        glActiveTexture(GL_TEXTURE0);
    }
}

void Renderer::draw(Battle& battle, const Camera& camera, double timeSeconds) {
    for (PartCount& c : counts_) c = PartCount{};
    wholeLand_ = battle.borrowing();
    layOutMood(timeSeconds);
    // The conquest grid and territory lie on the continent's own hexes (shaders.h landGrids).
    territoryInfo_[0] = battle.origin().x;
    territoryInfo_[1] = battle.origin().y;
    updatePatch(battle, camera);
    updateDetail(battle, camera, 2.5);  // ms a frame: a little at a time, so a phone never hitches
    updateCraters(battle, camera);
    const sim::World& world = battle.world();
    const float gameSeconds = (static_cast<float>(world.tick()) + battle.alpha()) / sim::kTicksPerSecond;
    trackDebris(battle, std::clamp(gameSeconds - gameSeconds_, 0.0f, 0.1f));  // renderer_gibs.cpp
    trackStones(battle, std::clamp(gameSeconds - gameSeconds_, 0.0f, 0.1f));
    const float sinceLastDraw = std::clamp(gameSeconds - gameSeconds_, 0.0f, 0.25f);
    gameSeconds_ = gameSeconds;
    uploadMarks(battle);
    uploadRemains(battle);
    uploadGates(battle);
    uploadWorks(battle, gameSeconds);
    gatherWater(battle, camera, gameSeconds);

    const V3 eye = camera.eye();
    const V3 fwd = (camera.target() - eye).normalized();
    const V3 camRight = fwd.cross({0, 0, 1}).normalized();
    std::vector<float> decals, orbs, arrows, particles, capsules, spheres, boulders, satchels, bars;
    const auto& units = world.units();
    const float week = 86400.0f * 7.0f;

    // Where each man is on the screen, for picking him (Battle::setManBoxes).
    std::vector<float> boxes(units.size() * 6, std::numeric_limits<float>::quiet_NaN());
    if (lastSeen_.size() != units.size()) {
        lastSeen_.resize(units.size());
        for (size_t i = 0; i < units.size(); ++i) lastSeen_[i] = battle.unitPosition(i);
    }
    if (clipMemory_.size() != units.size()) clipMemory_.resize(units.size());
    if (seenGen_.size() != units.size()) {
        seenGen_.resize(units.size());
        for (size_t i = 0; i < units.size(); ++i) seenGen_[i] = world.generation(units[i].id);
    }
    const auto ago = [&](uint32_t tick) { return tick == UINT32_MAX ? 1e9f : gameSeconds - tick / static_cast<float>(sim::kTicksPerSecond); };
    // The sides that have won (unit_deeds.h), for the soldiers whose models have a celebration: asked once a frame, if at all.
    uint32_t victors = 0;
    bool victorsKnown = false;
    const auto won = [&]() {
        if (!victorsKnown) victors = deeds::victors(battle), victorsKnown = true;
        return victors;
    };
    men_.dt = sinceLastDraw;
    beginMen(camera, gameSeconds);
    beginSoldiers(camera, units.size());
    GoreLists gore{capsules, spheres};
    moveScraps(battle, gameSeconds, sinceLastDraw);
    litByLords(battle, sinceLastDraw);
    ManPass pass{battle, decals, arrows, bars, boxes, gore, camRight, gameSeconds, sinceLastDraw, won};
    if (showUnits_) pushChildren(pass);
    if (showUnits_) pushMounts(pass);  // (before the men: a mount falls from the pose it was last ridden in)
    for (size_t i = 0; i < (showUnits_ ? units.size() : 0); ++i) {
        const sim::Unit& u = units[i];
        // A place a man was taken out of and another came to: what is kept of the man who stood there is not his.
        if (const uint32_t g = world.generation(u.id); seenGen_[i] != g) {
            seenGen_[i] = g;
            lastSeen_[i] = battle.unitPosition(i);
            clipMemory_[i] = {};
            soldierMemory_[i] = {};
            dolls_.erase(i);
            rising_.erase(i);
            winded_.erase(i);
            if (i < adrift_.size()) adrift_[i] = {};
        }
        ManView v;
        v.unit = &u;
        v.index = i;
        v.id = u.id;
        v.pos = battle.unitPosition(i);
        v.yaw = battle.unitYaw(i);
        v.type = u.stats.type, v.body = bodyOf(u);
        v.owner = u.owner;
        v.alive = u.alive();
        v.selected = battle.isSelected(u.id);
        v.inspected = battle.isInspected(u.id);
        const V3 step = v.pos - lastSeen_[i];
        v.moved = std::min(5.0f, std::sqrt(step.x * step.x + step.y * step.y));
        lastSeen_[i] = v.pos;
        v.struck = ago(battle.attackTick(i));
        v.hurt = ago(battle.hitTick(i));
        v.died = ago(battle.deathTick(i));
        if (u.present() && !u.alive() && u.gibbed && ago(u.death.tick) < 0.6f && torn_.insert({u.id, u.death.tick}).second) tearApart(u, v.pos, gameSeconds);  // renderer_gore.cpp
        if (u.errand.kind == sim::Unit::Errand::Kind::Descend && u.errand.wait > 0) continue;  // (not come down yet)
        if (!u.present() || (!u.alive() && u.gibbed)) continue;  // taken out of the world, or blown apart: only the parts remain
        if (!u.alive()) v.pos = bodyInWater(battle, i, u, v.pos, sinceLastDraw, gameSeconds, v.turn);  // the water bears him, or has him on its bed
        drawMan(v, pass);
    }
    battle.setManBoxes(std::move(boxes));
    bigDecalData_.clear();
    endMen(battle, camera, bigDecalData_);
    uploadFire(battle, camera, gameSeconds, decals);  // renderer_fire.cpp: the fire's map, its ground, its light on the men

    // A giant's boulder (world_hurl.cpp), from the ground before him up over his head, until it is thrown.
    for (size_t i = 0; i < battle.world().units().size(); ++i) {
        const sim::Unit& u = battle.world().units()[i];
        if (u.hurl <= 0 || !u.alive()) continue;
        // (In his hands where he is drawn as himself; over his head where he is one of a crowd.)
        const float r = static_cast<float>(sim::kStoneRadius.toDouble()), up = std::clamp((1.0f - static_cast<float>(u.hurl) / static_cast<float>(sim::kHurlTicks)) / 0.7f, 0.0f, 1.0f);
        const auto held = raised_.find(i);
        const V3 at = battle.unitPosition(i), pos = held != raised_.end() ? held->second : at + V3{0, 0, r + static_cast<float>(u.stats.height.toDouble()) * up};
        const float still[4] = {0, 0, 0, 1};
        pushInstance(boulders, pos, still, {2 * r, 2 * r, 2 * r}, {1, 1, 1});
    }
    battle.forEachProjectile([&](const sim::Projectile& p, const V3& pos, const V3& vel) {
        const float* team = sideColor(p.owner);
        const float least = (pos - eye).length() * 4.5f / soldierPx_;  // (metres to a few pixels: never lost sight of)
        switch (p.kind) {
            case sim::ProjectileKind::Arrow:
                arrows.insert(arrows.end(), {pos.x, pos.y, pos.z, vel.x, vel.y, vel.z, 0, arrowDie(p.id)});
                break;
            case sim::ProjectileKind::Bomb:
                // The viewer's own lie plain; a foe's, laid and waiting, is small and shown only where his side sees (Battle::satchelShown).
                if (Battle::isKeg(p) || !battle.satchelShown(p)) break;  // (a keg: uploadTraps)
                {
                    const float size = p.owner == battle.localSide() || p.fuse != 0 || !p.resting ? 0.5f : 0.22f;
                    pushSatchel(satchels, spheres, pos, size * 1.1f, least, timeSeconds, p.id, p.fuse != 0, !p.resting);
                }
                break;
            case sim::ProjectileKind::Fireball:
                if (p.body == sim::Projectile::Body::Giant) {  // a stone out of the sky, afire
                    const float identity[4] = {0, 0, 0, 1};
                    pushInstance(boulders, pos, identity, {3.4f, 3.4f, 3.4f}, {1.6f, 0.7f, 0.35f});
                }
                orbs.insert(orbs.end(), {pos.x, pos.y, pos.z, p.body == sim::Projectile::Body::Giant ? 4.5f : 0.9f});
                break;
            case sim::ProjectileKind::Molotov: {
                // A bottle tumbling end over end, green glass; its burning rag
                // is the flame the battle trails at its neck (Battle::collectEvents).
                const float t = static_cast<float>(timeSeconds) * 10.0f + static_cast<float>(p.id);
                float q[4];
                yprQuat(t, t * 0.8f, 0, q);
                pushInstance(capsules, pos, q, {0.26f, 0.065f, 0.065f}, {0.3f, 0.48f, 0.28f});
                break;
            }
            case sim::ProjectileKind::Stone: {
                // A boulder of rough granite: tumbling in its flight, turning as it rolls (trackStones), lying a
                // little sunk where it stopped; its shadow on the ground under it.
                if (p.body == sim::Projectile::Body::Log) break;  // (uploadTraps)
                const float r = p.body == sim::Projectile::Body::Giant ? 1.5f : static_cast<float>(sim::kStoneRadius.toDouble());
                const float identity[4] = {0, 0, 0, 1};
                const auto look = stoneLooks_.find(p.id);
                pushInstance(boulders, pos + V3{0, 0, p.resting ? r * 0.82f : r}, look != stoneLooks_.end() ? look->second.q : identity, {2 * r, 2 * r, 2 * r}, {1, 1, 1});
                decals.insert(decals.end(), {pos.x, pos.y, battle.floorAt(pos), 0, r * 1.7f, 0, kDecalShadow, 0, 1, 0, 0});
                break;
            }
            case sim::ProjectileKind::Debris:
                if (sim::isTimber(p.remain)) {
                    // (flying timber: uploadWorks)
                } else if (p.remain == sim::RemainKind::Arrow) {
                    // Tumbling end over end.
                    const float spin = static_cast<float>(timeSeconds) * 12.0f + static_cast<float>(p.id);
                    arrows.insert(arrows.end(), {pos.x, pos.y, pos.z, std::cos(spin), std::sin(spin * 0.7f),
                                                 std::sin(spin), 0, arrowDie(p.id)});
                } else if (const auto look = debrisLooks_.find(p.id);
                           showUnits_ && look != debrisLooks_.end() && pushGore(look->second, pos, 0, gore)) {
                    // A piece of him, spinning (renderer_gore.cpp), its shadow on the ground under it: the arc reads.
                    const float floor = battle.floorAt(pos);
                    if (pos.z > floor + 0.15f) decals.insert(decals.end(), {pos.x, pos.y, floor, 0, 0.3f, 0, kDecalShadow, 0, 1, 0, 0});
                } else {
                    // Tumbling through the air.
                    const float t = static_cast<float>(timeSeconds) * 9.0f + static_cast<float>(p.id);
                    float q[4];
                    yprQuat(t, t * 0.7f, t * 1.3f, q);
                    pushPart(capsules, spheres, p.remain, pos, q, {team[0], team[1], team[2]}, 0);
                }
                break;
        }
    });

    // What the hyena-folk carry (sim Unit::scav): in the hand, at his side
    // as he runs; a satchel as the thrown one is drawn, a part or a blade as a
    // piece of the soldier it came from, if that is known.
    for (size_t i = 0; i < (showUnits_ ? units.size() : 0); ++i) {
        const sim::Unit& u = units[i];
        if (!u.alive() || !u.scav.holding()) continue;
        const float fx = static_cast<float>(u.facing.x.toDouble()), fy = static_cast<float>(u.facing.y.toDouble());
        const float h = static_cast<float>(u.stats.height.toDouble());
        const V3 hand = battle.unitPosition(i) + V3{fx * 0.3f - fy * 0.25f, fy * 0.3f + fx * 0.25f, h * 0.55f};
        if (u.scav.satchel) {
            pushSatchel(satchels, spheres, hand - V3{0, 0, 0.2f}, 0.44f, (hand - eye).length() * 4.5f / soldierPx_, timeSeconds, u.id, u.scav.fuse > 0, false);
            continue;
        }
        GibLook look;
        look.kind = u.scav.held;
        look.owner = u.scav.heldOwner;
        look.type = u.scav.heldSource != sim::kNoSource ? u.scav.heldSource : -1;
        look.pick = u.id, look.heading = std::atan2(fy, fx);
        if (pushGore(look, hand, 0, gore)) continue;
        const float* team = sideColor(u.scav.heldOwner);
        float q[4];
        yprQuat(std::atan2(fy, fx), 0.4f, 0, q);
        pushPart(capsules, spheres, u.scav.held, hand, q, {team[0], team[1], team[2]}, 0);
    }

    // An order being drawn (Battle::pressBegin): the line from the destination
    // the way they will face, and the arrangement standing there.
    if (const Battle::Drag& drag = battle.drag(); drag.mode == Battle::Drag::Mode::Facing && drag.aimed) {  // (nothing till it is dragged: a slow click is only a click)
        const float gold[3] = {1.0f, 0.82f, 0.32f};
        const auto mark = [&](const V3& p, float yaw, float size, float type) {
            decals.insert(decals.end(), {p.x, p.y, battle.floorAt(p), yaw, size, 0, type, gold[0], gold[1], gold[2], 0});
        };
        for (const FormationSlot& g : drag.ghost) {
            mark(g.pos, 0, 0.8f, kDecalRing);
            mark(g.pos + g.face * 0.75f, std::atan2(g.face.y, g.face.x), 0.4f, kDecalArrow);
        }
        const V3 tip{drag.tip.x - drag.anchor.x, drag.tip.y - drag.anchor.y, 0};
        const float len = std::max(4.0f, drag.aimed ? tip.length() : 0.0f);
        const float yaw = std::atan2(drag.facing.y, drag.facing.x);
        for (float d = 0; d < len - 0.6f; d += 0.7f) mark(drag.anchor + drag.facing * d, 0, 0.16f, kDecalDot);
        mark(drag.anchor + drag.facing * len, yaw, 1.1f, kDecalArrow);
    }

    // The unburied dead of the Conquest's old battlefields, and the graves.
    std::vector<float> heather[2];
    for (const Grave& g : graves_) {
        const V3 off = g.at - camera.target();
        if (off.x * off.x + off.y * off.y > 260.0f * 260.0f || camera.distance() > 420.0f) continue;
        const float turn = static_cast<float>(g.seed % 628u) * 0.01f, side = static_cast<float>(g.seed / 7u % 628u) * 0.01f;
        const V3 kSoil{0.17f, 0.115f, 0.075f};
        if (g.mound) {
            // The earth heaped over him, which settles and greens; and heather, tuft by tuft, each flowering in its time.
            float q[4];
            const V3 along{std::cos(turn), std::sin(turn), 0};
            yawQuat(turn, q);
            const float old = std::clamp(g.days / 5.0f, 0.0f, 1.0f), sunk = 1 - 0.18f * old;
            const V3 earth = kSoil * (1 - old) + V3{0.17f, 0.19f, 0.08f} * old, across{-along.y, along.x, 0};
            pushInstance(spheres, g.at + V3{0, 0, 0.02f}, q, {2.15f, 1.05f, 0.64f * sunk}, earth);
            pushInstance(spheres, g.at + along * 0.3f + V3{0, 0, 0.04f}, q, {1.2f, 0.76f, 0.70f * sunk}, earth * 1.12f);
            pushInstance(spheres, g.at - along * 0.42f + across * 0.06f + V3{0, 0, 0.02f}, q, {1.0f, 0.84f, 0.60f * sunk}, earth * 0.93f);
            uint32_t dice = g.seed * 2654435761u + 5u;
            const auto roll = [&dice] { return dice = dice * 1664525u + 1013904223u, static_cast<float>(dice >> 16 & 0xFFFF) / 65535.0f; };
            for (int k = 0; k < 44 && g.days > 0.6f; ++k) {
                const float a = 2.4f * static_cast<float>(k) + 0.5f * roll(), r = std::sqrt((static_cast<float>(k) + roll()) / 44), first = 0.6f + 3.6f * roll(), size = 0.30f + 0.22f * roll(), spin = roll() * 6.2832f, blooms = first + 1.6f + 1.4f * roll(), shade = 0.85f + 0.3f * roll();
                const float grown = std::clamp((g.days - first) / 2.2f, 0.0f, 1.0f);
                if (grown <= 0) continue;
                const float u = r * std::cos(a), v = r * std::sin(a);
                V3 p = g.at + along * (u * 1.12f) + across * (v * 0.66f);
                p.z = std::max(battle.heightAt(p.x, p.y), g.at.z + 0.30f * sunk * std::sqrt(std::max(0.0f, 1 - r * r * 1.35f))) - 0.02f;
                const float high = size * (0.25f + 0.75f * grown);
                yawQuat(spin, q);
                pushInstance(heather[g.days > blooms], p, q, {high * 1.05f, high * 1.05f, high}, V3{shade, shade, shade});
            }
            continue;
        }
        if (g.marked) {
            const float beat = 0.88f + 0.06f * std::sin(static_cast<float>(std::fmod(timeSeconds, 3600.0)) * 3.0f);
            decals.insert(decals.end(), {g.at.x, g.at.y, battle.floorAt(g.at), 0, beat, 0, kDecalRing, 0.93f, 0.90f, 0.78f, 0});
        }
        if (g.dug > 0) {
            // The hole, the heap beside it that goes back in, and the earth rising over him.
            const float hole = std::min(1.0f, g.dug / 0.5f), fill = std::clamp((g.dug - 0.72f) / 0.28f, 0.0f, 1.0f);
            const V3 along{std::cos(turn), std::sin(turn), 0}, across{-along.y, along.x, 0};
            float q[4];
            yawQuat(turn, q);
            pushInstance(spheres, g.pit + V3{0, 0, 0.02f}, q, {0.5f + 1.5f * hole, 0.3f + 0.65f * hole, 0.05f + 0.36f * fill}, kSoil * (0.3f + 0.7f * fill));
            if (const float heap = hole * (1 - fill); heap > 0.03f) {
                V3 by = heapOf(g);
                by.z = battle.heightAt(by.x, by.y);
                pushInstance(spheres, by, q, {1.5f * heap, 0.8f * heap, 0.62f * heap}, kSoil * 1.1f);
            }
        }
        if (g.skull) {
            float q[4];
            yawQuat(turn, q);
            const V3 face{std::cos(turn), std::sin(turn), 0};
            pushInstance(spheres, g.at + V3{0, 0, 0.09f}, q, {0.23f, 0.18f, 0.19f}, kBoneColor);
            pushInstance(spheres, g.at + face * 0.09f + V3{0, 0, 0.05f}, q, {0.12f, 0.12f, 0.09f}, kBoneColor * 0.9f);
            for (const float eye : {-0.042f, 0.042f}) pushInstance(spheres, g.at + face * 0.092f + V3{-face.y * eye, face.x * eye, 0.105f}, q, {0.05f, 0.05f, 0.05f}, V3{0.05f, 0.04f, 0.035f});
        }
        if (g.bones) {
            float q[4];
            const V3 along{std::cos(turn), std::sin(turn), 0}, across{-along.y, along.x, 0};
            yawQuat(turn, q);
            pushPart(capsules, spheres, sim::RemainKind::Bone, g.at, q, {1, 1, 1}, 1);
            pushInstance(spheres, g.at + along * 0.62f + V3{0, 0, 0.09f}, q, {0.21f, 0.17f, 0.18f}, kBoneColor);
            for (int k = 0; k < 3; ++k) {  // his ribs
                yawQuat(turn + 1.57f, q);
                pushInstance(capsules, g.at + along * (0.12f + 0.12f * static_cast<float>(k)) + V3{0, 0, 0.07f}, q, {0.3f, 0.04f, 0.09f}, kBoneColor * 0.9f);
            }
            yawQuat(turn + 0.5f, q);
            pushInstance(capsules, g.at - along * 0.4f + across * 0.1f + V3{0, 0, 0.04f}, q, {0.5f, 0.07f, 0.07f}, kBoneColor * 0.85f);
            if (g.seed % 3u != 0) {  // his blade, standing where it was dropped, rusted
                const float lean = 0.18f + 0.02f * static_cast<float>(g.seed % 11u), half = (1.5708f - lean) / 2;
                float yaw[4];
                yawQuat(side, yaw);
                // (turned to `side`, then its point tipped down: the yaw and the pitch as one)
                const float sp = std::sin(-half), cp = std::cos(-half);
                const float blade[4] = {-yaw[2] * sp, yaw[3] * sp, yaw[2] * cp, yaw[3] * cp};
                pushInstance(capsules, g.at + across * 0.55f + V3{0, 0, 0.42f}, blade, {0.95f, 0.055f, 0.03f}, V3{0.34f, 0.27f, 0.22f});
                pushInstance(capsules, g.at + across * 0.55f + V3{std::cos(side) * 0.05f, std::sin(side) * 0.05f, 0.72f}, q, {0.26f, 0.05f, 0.05f}, V3{0.2f, 0.16f, 0.13f});
            }
        }
        if (g.light) {
            const float t = static_cast<float>(std::fmod(timeSeconds, 3600.0)) + turn * 9.0f;
            const float beat = 0.75f + 0.25f * std::sin(t * 1.7f);
            const V3 p = g.at + V3{0.5f * std::sin(t * 0.43f), 0.5f * std::cos(t * 0.31f + side), 0.9f + 0.35f * std::sin(t * 0.6f)};
            const float q[4] = {0, 0, 0, 1};
            pushInstance(spheres, p, q, {0.13f * beat, 0.13f * beat, 0.17f * beat}, V3{1.6f, 3.4f, 2.9f} * beat);
        }
    }

    // The spades of the men digging, and the earth on them.
    std::vector<float> spades;
    for (const Spade& s : spades_) {
        const V3 d = s.butt - s.edge;
        const float len = std::max(0.2f, d.length());
        const V3 x = d * (1 / len), y = s.face.cross(x).normalized(), z = x.cross(y);
        float q[4];
        axesQuat(x, y, z, q);
        const float size = len / meshes::kSpadeLong;
        pushInstance(spades, s.edge, q, {size, size, size}, {1, 1, 1});
        if (s.load > 0.05f) {
            const V3 kEarth{0.17f, 0.115f, 0.075f};
            pushInstance(spheres, s.edge + x * (0.17f * size) + z * (0.035f * size), q, {0.27f * size, 0.20f * size, 0.13f * size * s.load}, kEarth);
            pushInstance(spheres, s.edge + x * (0.21f * size) + y * (0.02f * size) + z * (0.07f * size * s.load), q, {0.15f * size, 0.13f * size, 0.10f * size * s.load}, kEarth * 1.2f);
        }
    }

    // Where the player's soldiers are going, and what they are after.
    pushOrderMarks(battle, static_cast<float>(timeSeconds), decals);
    pushRangeRings(battle, static_cast<float>(timeSeconds), decals);
    pushRallyRing(battle, static_cast<float>(timeSeconds), decals);
    pushModeRing(battle, static_cast<float>(timeSeconds), decals);
    pushTownPick(battle, townPick_, static_cast<float>(timeSeconds), decals);
    pushSatchelMarks(battle, static_cast<float>(timeSeconds), decals);
    pushStoneForecasts(battle, static_cast<float>(timeSeconds), decals);
    pushPathLines(battle, camera, static_cast<float>(timeSeconds), decals);

    // Body parts at rest on the ground: pieces of the soldier they came from.
    for (size_t slot = 0; slot < world.remains().size(); ++slot) {
        const sim::Remain& r = world.remains()[slot];
        if (r.kind == sim::RemainKind::None || r.kind == sim::RemainKind::Arrow || sim::isTimber(r.kind)) continue;  // (timber: uploadWorks)
        V3 pos = toV3(r.pos);
        const V3 dir = toV3(r.dir);
        if (r.afloat) pos.z += std::sin(gameSeconds * 2.1f + static_cast<float>(slot) * 1.9f) * 0.025f - 0.04f;  // riding in the surface (sim world_drift.cpp)
        if (showUnits_ && slot < remainLooks_.size()) {
            GibLook look = remainLooks_[slot];
            if (r.afloat) look.heading += gameSeconds * (hash01(static_cast<uint32_t>(slot) * 7u + 3u) - 0.5f) * 0.6f;  // turning as it goes
            if (pushGore(look, pos, r.afloat ? 0.0f : 1.0f, gore)) continue;
        }
        const float* team = sideColor(r.owner);
        const float decay = std::clamp((gameSeconds - r.tick / 30.0f - 3600.0f) / week, 0.0f, 1.0f);
        float q[4];
        yprQuat(std::atan2(dir.y, dir.x), 0, (hash01(r.tick) - 0.5f) * 0.6f, q);
        pushPart(capsules, spheres, r.kind, pos, q, {team[0], team[1], team[2]}, decay);
    }
    if (showUnits_) pushScraps(gameSeconds, gore);
    uploadSoldiers();

    // The particles: what darkens first (smoke, soot, earth), then what glows, so that a fire shows through its own
    // smoke.
    for (int pass = 0; pass < 2; ++pass) {
        for (const Particle& p : battle.particles()) {
            using K = Particle::Kind;
            const bool glows = p.kind == K::Flame || p.kind == K::Ember || p.kind == K::Spark || p.kind == K::Fire || p.kind == K::Flash || p.kind == K::Heal || p.kind == K::Shock;
            if (glows != (pass == 1) || p.age < 0) continue;
            particles.insert(particles.end(), {p.pos.x, p.pos.y, p.pos.z, static_cast<float>(p.kind), p.age / p.life, p.size, p.seed, p.vel.x, p.vel.y, p.vel.z});
        }
    }
    // The gates: a health bar over each one battered, and over the one tapped
    // (Battle::inspectedGate), which a dotted gold line rings at its foot and
    // again on the walk over it (from above, the walk hides the passage).
    {
        const auto& gs = battle.worldRegion().gates();
        const std::vector<sim::GateState>& state = battle.world().gates();
        const float gold[3] = {1.0f, 0.82f, 0.32f};
        for (size_t g = 0; g < gs.size() && g < state.size(); ++g) {
            const sim::Gate& gate = gs[g];
            const bool shown = static_cast<int>(g) == battle.inspectedGate();
            if (state[g].broken() || (!shown && state[g].hp >= gate.maxHp)) continue;
            const V3 a = toV3(gate.a), b = toV3(gate.b), mid = (a + b) * 0.5f;
            const float top = static_cast<float>(gate.top.toDouble());
            // Over the stone above the passage, if any, so the walk does not hide it.
            const float over = std::max(top, battle.floorAt({mid.x, mid.y, top + 40.0f})) + 1.0f;
            const float hp = static_cast<float>(state[g].hp) / static_cast<float>(std::max(1, gate.maxHp));
            bars.insert(bars.end(), {mid.x, mid.y, over, hp, -1, 0, over - mid.z});  // -1: a gate's, wide
            if (!shown) continue;
            const V3 along = V3{b.x - a.x, b.y - a.y, 0}, across = V3{-along.y, along.x, 0}.normalized();
            const float len = along.length(), half = static_cast<float>(gate.halfThick.toDouble()) + 0.6f;
            const auto dot = [&](const V3& p) {
                const float foot = battle.floorAt(p), walk = battle.floorAt({p.x, p.y, top + 40.0f});
                decals.insert(decals.end(), {p.x, p.y, foot, 0, 0.2f, 0, kDecalDot, gold[0], gold[1], gold[2], 0});
                if (walk > foot + 2.0f)
                    decals.insert(decals.end(), {p.x, p.y, walk, 0, 0.2f, 0, kDecalDot, gold[0], gold[1], gold[2], 0});
            };
            const V3 dir = along * (1.0f / std::max(len, 0.01f));
            for (float d = -0.6f; d <= len + 0.6f; d += 0.6f) {
                dot(a + dir * d + across * half);
                dot(a + dir * d - across * half);
            }
            for (float d = -half; d <= half; d += 0.6f) {
                dot(a - dir * 0.6f + across * d);
                dot(b + dir * 0.6f + across * d);
            }
        }
    }

    uploadTraps(battle, gameSeconds, boulders, decals);
    uploadDynamic(dynamicDecals_, decals);
    uploadDynamic(bigDecals_, bigDecalData_);
    uploadDynamic(orbs_, orbs);
    uploadArrows(battle, camera, arrows);
    uploadDynamic(particles_, particles);
    uploadDynamic(bars_, bars);
    uploadMeshInstances(capsules_, capsules);
    uploadMeshInstances(spheres_, spheres);
    uploadMeshInstances(spade_, spades);
    for (int k = 0; k < 2; ++k) uploadMeshInstances(heather_[k], heather[k]);
    uploadMeshInstances(boulders_, boulders);
    uploadMeshInstances(satchels_, satchels);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    gatherNearTrees(camera);
    renderShadowMap(camera, timeSeconds, gameSeconds);
    frameView_ = camera.viewProjection();
    gatherBogs(camera);
    frameFbo_ = beginPost(static_cast<int>(camera.width()), static_cast<int>(camera.height()));
    glBindFramebuffer(GL_FRAMEBUFFER, frameFbo_);
    glViewport(0, 0, static_cast<GLsizei>(camera.width()), static_cast<GLsizei>(camera.height()));
    glClearColor(moodUniform_[4], moodUniform_[5], moodUniform_[6], 1.0f);  // (shaders.h kSky)
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);

    if (features_ & kAtmosphere) {
        // The sky first, behind everything (no depth writes).
        glDepthMask(GL_FALSE);
        setCommon(sky_, camera, timeSeconds, gameSeconds);
        const V3 fwd = (camera.target() - camera.eye()).normalized();
        const V3 right = fwd.cross({0, 0, 1}).normalized();
        const V3 up = right.cross(fwd);
        glUniform3f(sky_.camFwd, fwd.x, fwd.y, fwd.z);
        glUniform3f(sky_.camUp, up.x, up.y, up.z);
        glUniform2f(sky_.proj, std::tan(Camera::kFovY / 2), camera.width() / camera.height());
        if (!skyVao_) glGenVertexArrays(1, &skyVao_);
        glBindVertexArray(skyVao_);
        part_ = Part::Sky;
        drawArrays(GL_TRIANGLES, 0, 3);
        glDepthMask(GL_TRUE);
    }
    setCommon(detailOn_ || craterFieldVerts_ > 0 ? terrainCut_ : terrain_, camera, timeSeconds, gameSeconds);
    glBindVertexArray(terrainVao_);
    part_ = Part::Land;
    drawElements(GL_TRIANGLES, terrainIndexCount_, GL_UNSIGNED_INT);
    drawDetailTerrain(detailTerrain_, camera, timeSeconds, gameSeconds);
    drawCraterLand(camera, timeSeconds, gameSeconds, false);
    part_ = Part::Cover;
    drawCover(camera, timeSeconds, gameSeconds);

    // The rest of the continent, coarse, with its rivers and roads on top. The
    // land that meets the close-up land gives way to it, cut exactly at its edge.
    const bool farDetail = features_ & kFarDetail;
    const bool patchShown = farDetail && patchLand_.count > 0;
    const auto farProgram = [&](const Program& p, float sink, float patchSink) {
        setCommon(p, camera, timeSeconds, gameSeconds);
        glUniform4fv(p.ring, 1, ring_);
        glUniform1f(p.sink, sink);
        glUniform4fv(p.patch, 1, patch_);
        glUniform1f(p.patchSink, patchSink);
        // (A match's site: the continent's own land under its made ground sinks well out of the way; Battle::siteCovers.)
        glUniform3f(p.siteHole, Battle::kWorldSize / 2, Battle::kWorldSize / 2, battle.siteReach() * 0.95f);
    };
    // The continent-wide land only needs the cut where no finer land sinks it out of the way.
    const auto covers = [&](const float* r) {
        return detailRect_[0] >= r[0] && detailRect_[1] >= r[1] && detailRect_[2] <= r[2] && detailRect_[3] <= r[3];
    };
    const bool farSunk = farDetail && (covers(ring_) || (patchShown && covers(patch_)));
    farProgram(detailOn_ && !farSunk ? farCut_ : far_, farDetail ? 6.0f : 0.0f, patchShown ? 6.0f : 0.0f);
    part_ = Part::Far;
    glBindVertexArray(farLand_.vao);
    drawElements(GL_TRIANGLES, farLand_.count, GL_UNSIGNED_INT);
    if (ocean_.count > 0) {
        glBindVertexArray(ocean_.vao);
        drawElements(GL_TRIANGLES, ocean_.count, GL_UNSIGNED_INT);
    }
    const Program& nearProgram = detailOn_ ? farCut_ : far_;
    if (farDetail) {
        farProgram(nearProgram, 0.0f, patchShown ? 6.0f : 0.0f);
        glBindVertexArray(nearLand_.vao);
        drawElements(GL_TRIANGLES, nearLand_.count, GL_UNSIGNED_INT);
    }
    if (patchShown) {
        farProgram(nearProgram, 0.0f, 0.0f);
        glBindVertexArray(patchLand_.vao);
        drawElements(GL_TRIANGLES, patchLand_.count, GL_UNSIGNED_INT);
    }
    if (ribbons_.count > 0) {
        setCommon(ribbon_, camera, timeSeconds, gameSeconds);
        glBindVertexArray(ribbons_.vao);
        glEnable(GL_BLEND);  // a river's mouth fades into the sea over its flare
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, ribbons_.count);
        glDisable(GL_BLEND);
    }
    if ((waterfalls_.count > 0 || rockRings_.count > 0 || detailRockRings_.count > 0) && farDetail) {
        setCommon(falls_, camera, timeSeconds, gameSeconds);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const Batch* b : {&waterfalls_, &rockRings_, &detailRockRings_}) {
            if (b->count == 0) continue;
            glBindVertexArray(b->vao);
            drawArrays(GL_TRIANGLE_STRIP, 0, 4, b->count);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // Solid 3D things: scenery, corpses and loose body parts.
    // From high up, undergrowth and small rocks are sub-pixel: skip them (phones).
    std::vector<MeshBatch*> town{&walls_, &parapets_, &towers_, &drums_, &keeps_, &stairs_, &galleries_, &banners_, &cityHouses_, &ruins_, &temples_, &sages_, &bridges_, &gates_, &brokenGates_, &leavesLeft_, &leavesRight_, &poles_, &cloths_, &portBays_, &portPlanks_, &portShips_, &portCloth_, &portCrates_, &portBarrels_};
    for (MeshBatch& b : yard_) town.push_back(&b);
    for (MeshBatch* b : timberWorks()) town.push_back(b);
    drawMeshes(town, camera, timeSeconds, gameSeconds);
    part_ = Part::Buildings;
    drawModel(model_, ruinModel_, camera, timeSeconds, gameSeconds);
    if (rubbleShown(camera))
        for (Model& m : rubble_) drawModel(model_, m, camera, timeSeconds, gameSeconds);
    for (Model& m : tomb_) drawModel(model_, m, camera, timeSeconds, gameSeconds);
    for (Model& m : stills_) drawModel(model_, m, camera, timeSeconds, gameSeconds);
    if (!showUnits_) drawMeshes({&ships_, &sails_, &piers_}, camera, timeSeconds, gameSeconds);
    drawMeshes(scenery(camera.distance() <= 450.0f), camera, timeSeconds, gameSeconds);
    drawTrees(camera, timeSeconds, gameSeconds);

    part_ = Part::Effects;
    // Decals: blended, no depth writes. Ground marks first, then body parts,
    // then per-frame. After the castles and bridges, so that those on a
    // wall-walk or a deck are not painted over; pulled a little toward the
    // eye so that none sinks into the surface it lies on.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0.0f, -2.0f);  // constant: a slope term pulls grazing decals through nearby stone
    setCommon(decal_, camera, timeSeconds, gameSeconds);
    const bool realShadows = shadowInfo_[2] > 0;
    for (Batch* b : {&ruinGround_, &footShade_, &craterMarks_, &marks_, &sceneryShadows_, &dynamicDecals_, &bigDecals_}) {
        // Blob shadows under the battlefield's trees only while they stand (see sceneryNear in kMeshVs).
        if (b->count == 0 || (b == &sceneryShadows_ && (realShadows || camera.distance() > 850.0f))) continue;
        // Per-frame marks (rings, order markers) can be big: more cells to follow the land.
        // The selection's ring is up to 90 m across: finely cut, or its chords would sink into every rise it crosses.
        const int grid = b == &bigDecals_ ? 24 : b == &craterMarks_ || b == &ruinGround_ ? 16 : b == &dynamicDecals_ ? 4 : b == &marks_ ? 2 : 1;
        glUniform1f(decal_.decalGrid, static_cast<float>(grid));
        glBindVertexArray(b->vao);
        drawArrays(GL_TRIANGLES, 0, 6 * grid * grid, b->count);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    drawArrows(camera, timeSeconds, gameSeconds);

    part_ = Part::Men;
    if (orbs_.count > 0) {
        setCommon(orb_, camera, timeSeconds, gameSeconds);
        glBindVertexArray(orbs_.vao);
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, orbs_.count);
    }
    drawSoldiers(camera, timeSeconds, gameSeconds, false);
    if (bars_.count > 0) {
        setCommon(bar_, camera, timeSeconds, gameSeconds);
        glBindVertexArray(bars_.vao);
        part_ = Part::Ui;
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, bars_.count);
    }
    part_ = Part::Dots;
    drawDots(camera, timeSeconds, gameSeconds);

    // Water over everything below it: soldiers wading show through.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    setCommon(water_, camera, timeSeconds, gameSeconds);
    glBindVertexArray(waterVao_);
    part_ = Part::Water;
    drawArrays(GL_TRIANGLES, 0, waterVertices_);
    drawDetailWater(camera, timeSeconds, gameSeconds);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // Under water: the specks floating in it (a few hundred, hashed in the shader: no buffer), added as light.
    if (underwater_[0] > 0.0f) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        setCommon(motes_, camera, timeSeconds, gameSeconds);
        glBindVertexArray(emptyVao_);
        part_ = Part::Effects;
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, 260);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    drawBeams(camera, timeSeconds, gameSeconds);  // renderer_tomb.cpp
    // Particles last: premultiplied alpha, depth-tested but not written.
    if (particles_.count > 0) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        setCommon(particle_, camera, timeSeconds, gameSeconds);
        glBindVertexArray(particles_.vao);
        part_ = Part::Effects;
        drawArrays(GL_TRIANGLE_STRIP, 0, 4, particles_.count);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    drawWeather(camera, timeSeconds, gameSeconds);  // renderer_sky.cpp
    endPost(timeSeconds);
    glBindVertexArray(0);
}

}  // namespace illyria::game
