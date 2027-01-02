#pragma once

#include "gl.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <tuple>
#include <string_view>
#include <unordered_map>
#include <memory>
#include <utility>
#include <vector>

#include "illyria/game/landing.h"
#include "illyria/game/battle.h"
#include "illyria/game/camera.h"
#include "illyria/game/detail_land.h"
#include "illyria/game/far_forest.h"
#include "illyria/game/owner_look.h"
#include <map>

#include "foliage.h"
#include "meshes.h"
#include "motion.h"
#include "ragdoll.h"
#include "skinned.h"

namespace illyria::game {

// The conquest's soldiers are grouped for drawing past the battle's, by type and
// by side (a faction 0-7, or 8 for a town's own garrison), in the faction's own colour.
constexpr int kMapKeyBase = 1 << 20, kMapSides = 9;
// An arrow's own number, for how it is turned about its length and its colour: over nought and under 0.4, to add to its state (kArrowVs).
inline float arrowDie(uint32_t seed) { return 0.01f + 0.38f * static_cast<float>((seed * 2654435761u) >> 16) / 65535.0f; }
float manPulse(uint32_t id, float seconds);  // how hard a man in a fight flashes as a dot (renderer_map.cpp)
int manSide(uint8_t owner);
constexpr int kFrostSide = kMapSides + 1;  // the demon of the Long Walk's end (battle_finale.cpp): ice
constexpr int kDarkSide = kMapSides;  // the Darkness's men (sim::Conquest::darkened): drawn as no lord's are
const float* sideColor(int owner);     // a side's colour, by manSide (renderer.cpp)
bool hasExtension(const char* name);  // whether the GL context lists it (renderer_models.cpp)

// OpenGL ES 3.0 / WebGL 2 renderer for a battle. Everything is drawn with a
// handful of instanced draw calls so tens of thousands of soldiers, arrows,
// remains and stains stay cheap on phones.
enum class Sky : int;  // sky_moods.h
struct SkyMood;

class Renderer {
public:
    // The sky a battle is fought under (sky_moods.h; renderer_sky.cpp): 0 to moodCount() - 1, or -1 for the one its place on
    // the continent gives it, the same each time a battle is fought there. Cosmetic: no order and no shot is changed by it.
    void setMood(int mood);
    int mood() const;  // the one shown, never -1
    // A Conquest's sky by the sun's round (sim::Conquest::kSunTicks): `t` of the way from the one mood to the other. A mood
    // chosen by hand (setMood) is shown before it.
    void setSunSky(int from, int to, float t);
    // The same over a single battle (a march's, under the Darkness): on, the sky set by setSunSky is this battle's too.
    void setBattleHour(bool on) { battleHour_ = on; }
    // The unburied dead of old battlefields (sim::Conquest::Field), a Conquest's: the bones of each, lying as he fell with
    // his arms by him (pushBones); and, over a field that stirs, a pale light above each after dark.
    struct Grave {
        V3 at;
        uint32_t seed = 0;
        bool bones = true, light = false;
        bool skull = false;    // (without `bones`) all there is of him
        bool marked = false;   // picked out to be buried
        float dug = 0;         // his burial, 0 not begun .. 1 done: the hole dug at `pit`, he laid in it, the earth put back
        V3 pit;
        uint32_t unit = 0;     // his body in the world (sim::Unit::id), or 0
        bool mound = false;    // a grave filled in, at `at`: a heap of earth, and nothing else
        float days = 0;        // since it was: grass and heather grow over it, and the heather flowers
    };
    void setGraves(std::vector<Grave> graves);
    static V3 heapOf(const Grave& g);  // where the earth out of it lies
    // Who is digging, and at which grave: each bends to it with a spade.
    struct Digger {
        V3 at, to;            // where he digs, and where the earth goes
        bool resting = false;  // he stands by, leaning on it
        bool hauling = false;  // no spade: he hauls on a rope made fast at `to` (a banner's pole)
    };
    void setDiggers(std::unordered_map<size_t, Digger> diggers) { diggers_ = std::move(diggers); }
    // The earth that has left their spades since this was last asked: where from, and how fast.
    struct Spill {
        V3 at, speed;
    };
    std::vector<Spill> takeSpills() { return std::exchange(spills_, {}); }
    // Where the body of a man who fell by himself has come to rest, by his place in the world; false: where he died.
    bool bodyAt(size_t index, V3& at) const;
    static int moodCount();
    static const char* moodName(int mood);
    // Graphics settings. Everything here is cosmetic: none of it changes the
    // simulation, so players on different settings stay in lockstep.
    enum Feature : int {
        kGroundDetail = 1,   // grass, soil, flowers and stones painted into the ground; shade under trees
        kGroundCover = 2,    // grass tufts, flowers, pebbles and twigs around the camera
        kShadows = 4,        // sun shadows
        kShadowsHigh = 8,    // sharper, wider sun shadows
        kFarDetail = 16,     // finer land around the battlefield, detailed far terrain
        kAtmosphere = 32,    // sky, haze and drifting cloud shadows
        kCoverDense = 64,    // denser, wider ground cover
        kFilm = 128,         // the film look: bloom, a grim grade, darkened corners, grain (renderer_post.cpp)
        kBogFog = 512,       // drifting fog over the bogs (an experiment; drawn only near one, and only with the film look's picture to lay it on)
        // (256 was the soldiers as 3D models, now always: old settings files may still have it.)
    };
    static constexpr int kHigh = kGroundDetail | kGroundCover | kShadows | kShadowsHigh | kFarDetail | kAtmosphere | kCoverDense | kFilm | kBogFog;
    static constexpr int kMedium = kGroundDetail | kGroundCover | kShadows | kFarDetail | kAtmosphere | kFilm;
    static constexpr int kLow = 0;
    void setFeatures(int features);
    // Where the frame is drawn: the window's own framebuffer (0), or one the platform shows scaled (a lower resolution).
    void setScreenFramebuffer(GLuint fbo) {
        if (frameFbo_ == screenFbo_) frameFbo_ = fbo;
        screenFbo_ = fbo;
    }
    // The eye below the water (game/underwater.h): the look 0..1, the eye's depth (m), the murk 0..1, the surface's height.
    // All zero while the eye is above water: the shaders then do nothing more than one comparison.
    void setUnderwater(float look, float eyeDepth, float murk, float surface) {
        underwater_[0] = look, underwater_[1] = eyeDepth, underwater_[2] = murk, underwater_[3] = surface;
    }
    int features() const { return features_; }

    // Where a frame's drawing goes, counted as it is issued (the desktop's --stats table), and each kind switchable
    // off to time what it costs. Cosmetic like everything here.
    // (Wake: the rings and the blood on the water, renderer_water.cpp. It draws nothing of its own: hidden, the water is drawn bare.)
    enum class Part : int { Shadows, Sky, Land, Far, Water, Cover, Trees, Clutter, Buildings, Men, Dots, Effects, Ui, Wake, Count };
    struct PartCount {
        int draws = 0;
        long triangles = 0;
    };
    static const char* partName(Part p);
    const PartCount& partCount(Part p) const { return counts_[static_cast<int>(p)]; }
    void hideParts(unsigned mask) { hidden_ = mask; }

    // The trees of the continent (what the land is shaded from afar, and the minimap).
    const FarForest& farForest() const { return farForest_; }

    bool init(Battle& battle);
    // Forget uploaded remains and marks (call after the battle is replaced).
    void reset(Battle& battle);
    void draw(Battle& battle, const Camera& camera, double timeSeconds);
    // The conquest map shows the land, not the battle's soldiers.
    // Builds all of the close-up land around the camera now (test hook; it is
    // otherwise built a little each frame).
    void finishDetail(const Battle& battle, const Camera& camera) { updateDetail(battle, camera, 1e9, true); }
    // How far over a man's dot (and its rims) reaches from his place, in device pixels: what a town's marker on the page stays
    // clear of, so that the men standing in the town are not hidden under it.
    float dotReachPx() const { return mapDotPx_ * 0.9f; }
    void setShowUnits(bool show) {
        showUnits_ = show;
    }
    // Conquest map dressing, in battle-local metres, drawn only while the map
    // is shown: boats on the water (a sail in the side's colour) and piers at
    // the ports. scale: the boat's half length, the pier's length.
    struct Prop {
        V3 pos;
        float yaw = 0, scale = 1;
        V3 tint{1, 1, 1};
    };
    void setBoats(const std::vector<Prop>& boats);
    void setPiers(const std::vector<Prop>& piers);
    // The landing places of the eight nations (renderer_ports.cpp), in the view's coordinates: the pier's foot at its deck's
    // height, the way it runs out to sea, how far, the sea's surface there, which hand the ship lies on, her colour, and the
    // stores on the beach. None: nothing is drawn.
    struct PortView {
        Berth berth;
        float out = 0;       // how far short of her berth the ship is, coming in (landing.h) ...
        bool plank = false;  // ... and whether her gangplank is down
        V3 colour;
        struct Goods {
            V3 at;
            float scale = 1;
            bool barrel = false;
        };
        std::vector<Goods> goods;
    };
    void setPorts(const std::vector<PortView>& ports, float gameSeconds);
    // Flags on poles (renderer_flags.cpp), in battle-local metres, drawn in
    // both views: the siege's capture point, the banners rising over the
    // conquest's towns. raised: how far up the pole the cloth is (0 to 1).
    struct Flag {
        V3 base;
        float height = 10, raised = 1, size = 3;
        V3 colour{1, 1, 1};
        float girth = 1;  // the pole's thickness, over what its height gives it
        float lean = 0, leanTo = 0;  // how far over it lies (radians from upright), and which way
        float fly = 1;    // how much of the cloth has shaken out of its roll; 0: none of it seen
        float mound = 0;  // the earth heaped and trodden about its foot
    };
    void setFlags(const std::vector<Flag>& flags);
    // The towns under the Darkness's frost: where, how far it reaches, and how far out it has broken (0: not at all). Those
    // nearest the view are drawn.
    struct Frost {
        float x, y, reach, broken;
    };
    void setFrost(const std::vector<Frost>& towns, const V3& view);
    // The bogs of the land, for their fog: the marshes of the continent and those set on a field (renderer_flags.cpp).
    void layBogs(const Battle& battle);
    // The sandbox (mode_sandbox.h): these soldiers play the clip of that name (motion.h), or what stands in for it
    // (fallbackOf), from now, in game time (so pausing, slow motion and the frame step hold it too), once or over and over;
    // "" hands them back to what they are doing. A clip played once ends where it began, except a death, which stays as it left him.
    void playClip(const std::vector<sim::EntityId>& ids, const std::string& clip, bool loop);
    // The clips a kind's model has, by name; none if it is not here yet (it is sent for).
    std::vector<std::string> clipNames(int body);
    // The clip a kind's model plays for `name`: itself, else what stands in for it ("" none).
    std::string clipPlayed(int body, std::string_view name);
    // How many of the men were near enough to be drawn themselves, and how many as dots, in the last frame (tests).
    size_t mapNear() const { return men_.close; }
    int mapDots() const { return dots_.count; }
    // The towns in each holder's colours (by city index; owner_look.h): the castles' tower and keep banners, the
    // houses' tiles, the towers' and keep turrets' conical roofs.
    // keepsBare (per town, optional): the keep's small banner is not drawn (a tall pole stands there, setFlags).
    void setCityColours(const std::vector<OwnerLook>& looks, const std::vector<uint8_t>& keepsBare = {});
    // The conquest's territory, one RGBA texel per hex (cols x rows); strength 0 hides it.
    void setTerritory(const std::vector<uint8_t>& rgba, int cols, int rows, float strength);

private:
    bool showUnits_ = true;
    struct Program {
        GLuint id = 0;
        GLint worn = -1;
        GLint viewProj = -1, eye = -1, heights = -1, cells = -1, cellSize = -1;
        GLint time = -1, gameSeconds = -1, camDist = -1, pxScale = -1, camRight = -1;
        GLint water = -1, sway = -1, ground = -1, road = -1, waterTex = -1, hole = -1, ruin = -1, graves = -1, gravesAll = -1;
        GLint features = -1, shadowMap = -1, lightViewProj = -1, shadowInfo = -1, shadowMore = -1, focus = -1, canopy = -1, cover = -1;
        GLint ring = -1, sink = -1, patch = -1, patchSink = -1, siteHole = -1, masonry = -1, grounded = -1, house = -1, glow = -1, glowK = -1, owned = -1, rock = -1, camFwd = -1, camUp = -1, proj = -1, flow = -1;
        GLint cellTable = -1, cloth = -1, grime = -1, hair = -1, hairMid = -1, gear = -1, team = -1;
        GLint wrap = -1, detailMask = -1, detailRect = -1, detailFade = -1, lod = -1, decalGrid = -1, flag = -1;
        GLint territory = -1, territoryInfo = -1, uw = -1;
        GLint ripples = -1, dye = -1, waterFx = -1, ringBox = -1, dyeBox = -1;  // the water's rings and blood (renderer_water.cpp)
        GLint albedo = -1, viewport = -1, dotPx = -1, rim = -1;
        GLint burn = -1, burnOn = -1, fireLights = -1, fireLightCount = -1;  // where fire has passed (the cover), the fires' light (the men)
        GLint holes = -1, holed = -1;  // renderer_craters.cpp
        GLint frost = -1, frostCount = -1, dark = -1, hide = -1, eyes = -1, eyeSize = -1;
        GLint mood = -1, climate = -1, climateRect = -1, oaks = -1;  // renderer_sky.cpp
        GLint atlasCells = -1, leaves = -1, near = -1, kind = -1, bakeTurn = -1;  // renderer_trees.cpp
        GLint board = -1, boardNormal = -1, bakeBox = -1, forestMap = -1, forestRect = -1, farField = -1, farFieldRect = -1;
    };
    // An instanced mesh: shared vertices plus a per-instance buffer of
    // position (3), rotation quaternion (4), scale (3), tint (3).
    struct MeshBatch {
        GLuint vao = 0, vertexVbo = 0, instanceVbo = 0;
        GLsizei vertices = 0, count = 0;
        size_t capacity = 0;
        float sway = 0;
        // Dressed stone (shaders.h kMeshFs uMasonry): Ashlar the castles' and bridges' coursed blocks; Building the same
        // under a tiled roof, with its woodwork grained (keep, temple, sage's tower, what stands in a yard).
        // Timber: the works' and flying timber's own surface (timberSurface): grain, knots, bark, weathering, nails.
        enum class Masonry : uint8_t { None, Ashlar, Building, Timber, Afloat };  // Afloat: timber that moves (a ship)
        Masonry masonry = Masonry::None;
        bool grounded = false;  // stands on the ground at its own z = 0: its foot is damp and shaded (uGrounded)
        bool rock = false;   // a boulder (see rockSurface)
        bool owned = false;  // a town's: its roofs wear the instance's tint, its holder's colour (see setCityColours)
        bool house = false;  // the house mesh: shingles, framed plaster, plank door (see houseSurface)
        // 1: the trees of the battlefield and the close-up land; -1: the continent's trees beyond them (they stand
        // where those do not); 2: undergrowth, rocks and logs near the camera; 0: always (see ILLYRIA_SCENERY_VS).
        float lod = 0;
        bool cloth = false;  // a banner's waving cloth (uFlag): the castles' and the flags'
        Part part = Part::Buildings;
        // A tree's or a bush's (renderer_trees.cpp): the VAO of its picture's card over these instances, which kind it is
        // (-1: none, or each instance names its own), and the instances again, for picking those near the camera.
        GLuint boardVao = 0;
        int cell = -1;
        std::vector<float> kept;
    };
    // An instanced batch: a VAO with its per-instance buffer bound.
    struct Batch {
        GLuint vao = 0, vbo = 0;
        GLsizei count = 0;
        size_t capacity = 0;
        int floats = 0;
    };

    // Every draw goes through these: they count it under the current part and skip it if that part is hidden.
    Part part_ = Part::Land;
    PartCount counts_[static_cast<int>(Part::Count)];
    unsigned hidden_ = 0;
    void drawArrays(GLenum mode, GLint first, GLsizei count, GLsizei instances = 1);
    void drawElements(GLenum mode, GLsizei count, GLenum type, GLsizei instances = 1);

    bool buildPrograms();
    void ensureShadowMap();
    void uploadCanopy(const Battle& battle);
    void makeBatch(Batch& b, std::initializer_list<int> layout, size_t capacity);
    void zeroBatch(Batch& b, size_t count);
    void uploadDynamic(Batch& b, const std::vector<float>& data);
    void uploadTerrain(const Battle& battle);
    void uploadMarks(const Battle& battle);
    // The fire's map of the battlefield (renderer_fire.cpp), a texel a square metre as the simulation burns it: R burnt
    // out, G how fiercely it burns now, B the warmth left in ground just gone out, A bare earth (a blast's hole). The
    // ground alight and the black it leaves are drawn from it (kDecalFs, a quad over each 4 m of it that holds any),
    // and the plants are gone where it says (kCoverVs). Kept up from World::fireCells and burntGround each tick, and
    // sent a tile at a time.
    static constexpr int kBurnSize = 1024, kFireTile = 16, kFireTiles = kBurnSize / kFireTile;  // (the tiles it is sent in)
    static constexpr int kFireQuad = 4, kFireQuads = kBurnSize / kFireQuad;                     // (the quads it is drawn in)
    void resetFire();
    void uploadFire(const Battle& battle, const Camera& camera, float gameSeconds, std::vector<float>& decals);
    void stampBare(float x, float y, float radius);
    void touchFire(int x, int y, bool drawn);
    std::vector<uint8_t> burn_;                    // RGBA
    std::vector<uint8_t> fireTileDirty_, fireTileDrawn_;
    std::vector<uint32_t> fireTiles_;              // the quads drawn
    float worn_ = 0;  // uWorn: this battle is one of the Long Walk's
    bool bareGround_ = false;                      // a blast has bared some ground (the plants read the map)
    std::vector<uint32_t> hotCells_;               // the texels alight at the last tick sent
    struct WarmCell {
        uint32_t at;
        int32_t since;
    };
    std::vector<WarmCell> warmCells_;
    size_t burntSeen_ = 0;
    uint32_t burntEpoch_ = 0, fireTick_ = UINT32_MAX;
    GLuint burnTex_ = 0;
    // The trees, shrubs and logs that have caught (World::sceneryFires): each one's place in its batch's instances, so
    // that it can be blackened, thinned, tipped over and laid down, or taken away, where it is.
    struct SceneryRef {
        MeshBatch* batch = nullptr;
        uint32_t at = 0;  // which instance
        float base[13] = {};
    };
    std::vector<SceneryRef> sceneryRefs_;   // by obstacle
    std::vector<uint8_t> sceneryDone_;      // by scenery fire: its last state has been drawn
    // The trees that have burnt and come down: each a charred trunk lying where it fell (meshes::charredTrunk), in
    // place of its picture once it is down.
    MeshBatch fallenTrunks_;
    MeshBatch tornRoots_;                 // of those a blast threw down (meshes::tornRoots)
    std::vector<MeshBatch> thrownTrees_;  // and the trees themselves, green, each kind's own mesh and picture laid down
    // The holes blasts have dug (renderer_craters.cpp): those near the view, for the shaders (footZ, holed), and the
    // land they are in, cut out of the 4 m terrain and drawn again at half a metre: the battlefield's first, then the
    // close-up land's.
    void updateCraters(const Battle& battle, const Camera& camera);
    void drawCraterLand(const Camera& camera, double timeSeconds, float gameSeconds, bool depth);
    GLuint holeTex_ = 0;
    bool holeMapMade_ = false;                    // the picture of them (uHoles) is its whole size
    std::vector<std::pair<int, int>> holeCells_;  // the cells that are in it
    std::vector<uint32_t> craterPicked_;
    uint32_t cratersSeen_ = 0;
    const void* craterWorld_ = nullptr;
    GLuint craterVao_ = 0, craterVbo_ = 0;
    GLsizei craterFieldVerts_ = 0, craterDetailVerts_ = 0;
    static constexpr size_t kCraterMarks = 48;
    uint64_t craterMarksAdded_ = 0;
    size_t fallenShown_ = 0;
    bool fallenMoving_ = false;  // one was moving last frame (laid out once more when the last stops)
    void uploadSceneryFire(const Battle& battle, float gameSeconds);
    // The fires' light on the men this frame (kSoldierFs uFireLights): xyz and reach, at most eight, the nearest the view.
    float fireLight_[32] = {};
    int fireLights_ = 0;
    void uploadRemains(Battle& battle);
    void setCommon(const Program& p, const Camera& camera, double timeSeconds, float gameSeconds);
    void makeMeshBatch(MeshBatch& b, const Mesh& mesh, float sway);
    void uploadMeshInstances(MeshBatch& b, const std::vector<float>& data);
    void uploadScenery(const Battle& battle);
    void uploadContinent(const Battle& battle);
    void uploadSettlements(const Battle& battle);
    void uploadGates(const Battle& battle);
    // The timber works as they stand (sim world_works.cpp), and timber lying and flying (beams, planks, splinters).
    void uploadWorks(const Battle& battle, float gameSeconds);
    void drawMeshes(const std::vector<MeshBatch*>& batches, const Camera& camera, double timeSeconds, float gameSeconds);

    Program motes_, sky_, terrain_, landHole_, patchHole_, decal_, arrow_, arrowNear_, orb_, particle_, mesh_, water_, far_, ribbon_, falls_, cover_, meshDepth_, terrainDepth_;
    Program bar_;  // health bars with veterans' shield pips
    Batch bars_;
    // Men at every distance (renderer_map.cpp): those far off are drawn as dots (dot_, dots_:
    // position, colour, whether selected and how hard they flash in a fight), those near the camera as
    // themselves (renderer_soldiers.cpp); the frame's level of detail is worked out once (beginMen) for the whole pass.
    Program dot_;
    Batch dots_;
    struct MenLod {
        bool looked = false;
        float lift = 1, seconds = 0, dt = 0.016f;
        M4 vp;
        std::vector<float> dots;
        std::vector<V3> selected;
        size_t close = 0;
    } men_;
    void beginMen(const Camera& camera, float seconds);
    float menDepth(const V3& p) const;
    bool nearForMen(const V3& p) const;
    bool manOnScreen(const V3& p) const;
    bool manIsNear(const V3& p, int body);
    void manDot(const V3& p, const V3& colour, bool owned, bool selected, bool inspected, float pulse, bool alsoNear);
    // One man, drawn by one function whoever he is: a unit of the world presented (his sim state to hand). A dot or his
    // model by the level of detail, his shadow, his ring, what he is doing.
    struct Soldier;
    struct ManView {
        const sim::Unit* unit = nullptr;  // the world's man
        size_t index = 0;                 // his place among the world's units (for the boxes picking uses)
        uint32_t id = 0;
        V3 pos;
        float yaw = 0, moved = 0;  // (metres since the last frame)
        float turn = 0;  // a body the water bears: how far the stream has turned it (renderer_water.cpp)
        float struck = 1e9f, hurt = 1e9f, died = 1e9f;  // seconds since he struck, was hurt, died
        int type = 0;    // his kind, and
        int body = 0;    // whose model he has (bodyOf)
        uint8_t owner = 0;
        bool alive = true, selected = false, inspected = false;
    };
    // What stumps and gobbets are made of, for the frame's plain meshes (pushInstance's layout).
    struct GoreLists {
        std::vector<float>&capsules, &spheres;
    };
    struct ManPass {
        const Battle& battle;
        std::vector<float>& decals;
        std::vector<float>& arrows;
        std::vector<float>& bars;
        std::vector<float>& boxes;
        GoreLists& gore;
        V3 camRight;
        float gameSeconds = 0, sinceLastDraw = 0;
        std::function<uint32_t()> won;
    };
    void drawMan(const ManView& v, ManPass& pass);
    void pushSoldier(const Soldier& s, const ManView& v, float yaw, float mark, float down, ManPass& pass);
    void uploadSoldiers();
    void drawSoldiers(const Camera& camera, double timeSeconds, float gameSeconds, bool shadow);
    std::vector<float> bigDecalData_;  // this frame's decals big enough to need a fine grid (the selection's ring)
    void endMen(const Battle& battle, const Camera& camera, std::vector<float>& decals);
    void drawDots(const Camera& camera, double timeSeconds, float gameSeconds);
    GLuint emptyVao_ = 0;
    float mapDotPx_ = 4;  // a dot's width, in device pixels
public:
    // 3D models made by tools/models (renderer_models.cpp), fetched by the page
    // (game/web/models.cpp): the ruin. Until one arrives, or if it fails, its
    // sites are drawn with the box model built in code (meshes::ruin).
    // From 1 on, soldiers (renderer_soldiers.cpp), fetched when first wanted.
    // (Their files: model_files.h, in this order.)
    enum class ModelKind : int { Ruin = 0, LightInfantry, Archers, LightCavalry, HeavyCavalry, Giants, Minotaurs, Hero, DwarfGrenadier, Journeyman, Berserker, HeavyInfantry,
                                 Pikemen, WolfRiders, Spiders, Elephants, Unicorns, Wizards, Devils, Demons, Undead, Warrior, Catapult, Hyena, Dwarves, Griffins, Pegasi, Dragons, Archons,
                                 LightRider, HeavyRider, Goblin,  // (riders on foot, their mounts gone)
                                 Wight, Bear, Ghost,
                                 TwinGirl, TwinBoy,  // the two the Long Walk is for (Battle::children)
                                 Cave, Wreck, Mill, Hoard, Cache, Well,  // the places of the wild, which do not move (sim::Conquest::Place::Kind's order)
                                 Count };
    // The models of everybody in the battle, sent for: how many are not here yet.
    int awaitModels(const Battle& battle);
    void setModelRequest(std::function<void(int)> request) { modelRequest_ = std::move(request); }
    bool soldierLoaded(ModelKind kind) const { return soldiers_.count(static_cast<int>(kind)) != 0; }
    int soldiersDrawn() const { return soldierRows_; }  // as models, in the last frame
    // A fetched model: its mesh file (tools/models/ruin.py describes it) and
    // its texture, RGBA rows top first. False if malformed.
    bool loadModel(ModelKind kind, const uint8_t* mesh, size_t meshBytes, const uint8_t* rgba, int width, int height);
    bool modelLoaded(ModelKind kind) const { return kind == ModelKind::Ruin && ruinModel_.vao != 0; }
    // The places of the wild (Conquest::places) in the view's coordinates: `kind` as sim::Conquest::Place::Kind, `turn` in radians, `spent`
    // when what was there is gone or the well is dry. Their models are sent for when first shown.
    struct StillPlace {
        int kind = 0;
        V3 at;
        float turn = 0;
        bool spent = false;
    };
    void setPlaces(const std::vector<StillPlace>& places);
    // The tomb in a ruin whose door is not shut (renderer_tomb.cpp): how far its leaves stand open (0 shut, 1 thrown back), and
    // the glow of what is behind them. `at`: the ruin's middle. Every other ruin's tomb is shut.
    struct Tomb {
        V3 at;
        float swing = 0, ember = 0;
    };
    // Light coming down out of the sky: a shaft standing on `at`, leaning, so wide and so strong (0 to 1). With `tall` below
    // zero it is a soul in such a light: a man's shape of brightness, -tall high, its foot at `at`.
    struct Beam {
        V3 at;
        float leanX = 0, leanY = 0, wide = 1, strength = 0, tall = 60;
    };
    // What the towns' buildings wear (docs/BUILDING_TREES.md), put up as the work goes: `up`, how much of it stands.
    struct Trim {
        enum Kind : uint8_t { Targets, Tack, Forge, Wheels, Arms, Awning, Banner, Hoarding, Count };
        Kind kind = Targets;
        V3 at;           // the foot of it, on the wall
        float yaw = 0;   // the way out of the wall
        float wide = 1, tall = 1, up = 1;
        V3 tint{1, 1, 1};
    };
    void setTrims(const std::vector<Trim>& trims);
    void setTombs(const std::vector<Tomb>& tombs, const std::vector<Beam>& beams);
    // For before/after comparisons: off, the sites are drawn as before the models.
    void enableModels(bool on) {
        modelsOn_ = on;
        uploadRuins(ruinInstances_);
    }
private:
    bool modelsOn_ = true;
    // Soldiers as models that move (renderer_soldiers.cpp).
    struct SoldierLod {
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei indices = 0;
    };
    struct Soldier {
        skinned::Model model;
        std::vector<SoldierLod> lods;
        GLuint tex = 0;
        float hair = 0;  // how light his hair is painted (0: none is)
        motion::Clips clips;  // the model's own
        std::map<uint32_t, skinned::Piece> pieces;  // by the parts it is (skinned::bit)
        ragdoll::Rig rig;
    };
    using SoldierKey = std::tuple<int, int, int>;  // ModelKind, side, level of detail
    struct SoldierDraw {
        SoldierKey key;
        size_t first = 0, count = 0;
    };
    Program soldier_, soldierDepth_;
    std::map<int, Soldier> soldiers_;  // by ModelKind
    std::function<void(int)> modelRequest_;
    struct Asked {
        std::chrono::steady_clock::time_point at;
        int times = 0;
    };
    std::map<int, Asked> modelsRequested_;
    bool modelComing(int body) const;  // asked for, and not so long ago that it must be thought lost
    std::map<std::tuple<int, int, int>, int> crowdRows_;  // the poses men far off share: model, clip, tenths of a second
    // One drawn man (or piece of one, or mount), as the card takes him: feet (3), facing, row, mark, dice, blood, a lord's light on
    // him. Whole by its type: what is not given is nought. (It was loose floats, and a piece one float short put everyone after it
    // out of the picture.)
    static constexpr int kInstanceFloats = 9;
    using SoldierInstance = std::array<float, kInstanceFloats>;
    std::map<SoldierKey, std::vector<SoldierInstance>> soldierGroups_;
    std::vector<SoldierDraw> soldierDraws_;
    // The dead that fell by themselves (ragdoll.h), by their place in the world; how the living were going, for when they
    // die; and how many are still falling this frame.
    struct Going {
        V3 at, speed;
        skinned::Manner own;       // and how he carries himself
        skinned::Bearing bearing;
        float turned = 0;          // round from his front, as he stands at his ease (degrees)
        float wary = 0;            // of the game's seconds: until then he stands on his guard
        float looked = -1e9f;      // when he last looked for a foe
        int body = -1;             // whose model he was drawn as
    };
    std::unordered_map<size_t, ragdoll::Doll> dolls_;
    // Burials (setGraves, setDiggers): the bodies being laid in their graves, and the spades this frame.
    struct Laid {
        V3 pit;
        float share = 0;
    };
    std::unordered_map<size_t, Laid> laid_;
    std::unordered_map<size_t, Digger> diggers_;
    // A man at it, from frame to frame: how far into the work he is (0 .. 1), how far through a stroke, how far at rest, which way he faces and throws.
    struct Delving {
        Digger how;
        float share = 0, beat = 0, rest = 0, yaw = 0, side = 1;
    };
    std::unordered_map<size_t, Delving> delving_;
    std::vector<Spill> spills_;
    struct Spade {
        V3 edge, butt, face;
        float load = 0;
    };
    std::vector<Spade> spades_;
    std::vector<std::pair<V3, V3>> ropes_;  // in the hands of men hauling: from, to
    std::vector<std::pair<V3, float>> mounds_;
    // Giants with boulders (sim::Unit::hurl): each from his stoop until his arms are down, and where his boulder was last drawn.
    struct Heaving {
        float beat = 0, share = 0;
    };
    std::unordered_map<size_t, Heaving> heaving_;
    std::unordered_map<size_t, V3> raised_;
    void heave(const Soldier& s, const ManView& v, const ManPass& pass, float* pose, const V3& at, float facing);
    static float laidShare(float dug) { return std::clamp((dug - 0.5f) / 0.22f, 0.0f, 1.0f); }
    // The pose he was last drawn alive in: his clip's, borne his own way.
    void poseOf(const Soldier& s, size_t index, float* out);
    // The living who are getting up (sim::Unit::down), as they were last drawn: by the world's axes, from a place in it.
    struct Rising {
        std::vector<float> pose;
        V3 at;
    };
    std::unordered_map<size_t, Rising> rising_;
    std::set<size_t> winded_;  // ... and who has come down and lies there: thrown again, he is let go afresh
    std::vector<Going> going_;
    int falling_ = 0;
    const Battle* ground_ = nullptr;  // this frame's, for what lies on it
    bool pushDoll(const Soldier& s, const ManView& v, ManPass& pass, float* pose, V3& middle);
    void delve(const Soldier& s, const ManView& v, const ManPass& pass, float* pose, const V3& at, float& facing);
    bool pushThrown(const Soldier& s, const ManView& v, ManPass& pass, float* pose, V3& middle);
    std::vector<skinned::Memory> soldierMemory_;  // by the man's place in the world, as clipMemory_
    std::vector<float> palette_, poseScratch_;    // a row of bones a man
    GLuint paletteTex_ = 0, soldierInstances_ = 0;
    int soldierRows_ = 0, soldierBones_ = 0;  // men this frame, and the bones of the largest
    V3 soldierEye_;
    static constexpr float kMenBand = 5;   // metres
    std::array<int, 80> menAt_{};          // how many men this frame so far off, by the band
    float ownReach_ = 1e9f;                // whoever is farther shares his pose with others (pushSoldier)
    float soldierPx_ = 1;  // pixels a metre is tall a metre from the eye
    motion::Shown shown_;  // the clip and moment last chose
    static ModelKind soldierModel(int type);  // Ruin: none
    // Whose model a man has: his type's, or past the types a rider's on foot.
    static constexpr int kAfoot = 100;
    static int bodyOf(const sim::Unit& u);
    // The arrows in a body: where on him, in his rest pose.
    struct Shaft {
        uint32_t tick = 0;  // when it struck
        int bone = 0;
        V3 at, way;
        float after = 0;  // seconds after he fell
        bool shield = false;
        float die = 0;    // arrowDie
        uint8_t part = 0;  // skinned::Part it stands in
    };
    // Mounts without their riders (sim::LooseMount): each as it was last drawn.
    struct MountShown {
        skinned::Memory memory;
        std::vector<float> from;  // the pose it fell from
        ragdoll::Doll doll;
        float beat = 0;
        bool seen = false;
        std::vector<Shaft> shafts;  // the arrows it took under him
    };
    std::unordered_map<uint32_t, MountShown> mounts_;
    void pushMounts(ManPass& pass);
    void pushChildren(ManPass& pass);  // the twins
    void pushBones(ManPass& pass);     // the unburied dead of old fields (setGraves): each a skeleton lying as he fell
    struct ChildShown {
        skinned::Memory memory;
        float beat = 0;
        int clip = -1;
        V3 at;
    } childrenShown_[2];
    bool loadSoldier(ModelKind kind, const uint8_t* mesh, size_t meshBytes, const uint8_t* rgba, int width, int height);
    const Soldier* soldierFor(int type);  // null: none, or not come yet (it is asked for)
    void beginSoldiers(const Camera& camera, size_t men);
    static constexpr int kMaxRows = 3072;  // men and pieces of men a frame
    float* newRow(int bones);              // the next row of the palette
    // An instanced textured mesh: indexed vertices (position, normal, uv)
    // and a per-instance buffer laid out as a MeshBatch's (kModelVs), filled
    // each pass with the instances in view (the model is heavy, and drawn
    // at every site on the continent).
    struct Model {
        GLuint vao = 0, vertexVbo = 0, indexVbo = 0, instanceVbo = 0, tex = 0;
        GLsizei indices = 0;
        size_t capacity = 0;
        std::vector<float> instances, visible;  // all of them; those in the pass's view
        float reach = 0.8f, middle = 0.27f;     // the ball about it, for a model a unit across: how far from its middle, how high that is
    };
    Program model_, modelDepth_;
    Model ruinModel_;
    // What has fallen from the ruins and lies about them: a few shapes of broken stone, made in code
    // (makeRubble) and dressed from the ruin's own picture.
    static constexpr int kRubbleKinds = 5;
    Model rubble_[kRubbleKinds];
    // The tomb over each ruin's pit: its house, its door's two leaves, and the dark within (renderer_tomb.cpp).
    enum : int { kTombHouse = 0, kTombLeft, kTombRight, kTombDark, kTombParts };
    Model tomb_[kTombParts];
    void makeTomb();
    void layTombs(const std::vector<Tomb>& tombs);
    void drawBeams(const Camera& camera, double timeSeconds, float gameSeconds);
    std::vector<float> beams_;
    GLuint beamVao_ = 0, beamVbo_ = 0;
    Program beam_;
    void makeRubble();
    void layRubble();  // for ruinInstances_
    bool rubbleShown(const Camera& camera) const { return camera.distance() < 420.0f; }
    void setModelMesh(Model& m, const void* vertices, size_t count, const void* indices, size_t indexCount);
    static constexpr int kStills = static_cast<int>(ModelKind::Count) - static_cast<int>(ModelKind::Cave);
    Model stills_[kStills];
    void askModel(ModelKind kind);  // sends for it when first wanted, and again, ever less often, if it does not come
    std::vector<float> ruinInstances_;  // the sites' ruins, for whichever draws them
    void uploadRuins(const std::vector<float>& instances);
    void drawModel(const Program& p, Model& m, const Camera& camera, double timeSeconds, float gameSeconds);
public:
    // How long after a strike this kind's attack clip shows the blow land. For the sounds (Sfx::setBlowSeconds).
    float blowSeconds(int type);
    // The screen's height, in CSS pixels times the device's ratio (at most two): what a dot's width is measured against. 0: the camera's.
    void setScreenHeight(float px) { screenHeight_ = px; }
private:
    float screenHeight_ = 0;
    // The clips of a body's model; null while it is not here.
    const motion::Clips* clipsFor(int body);
    // What shown_ is to be: for a living man, for one made to play a clip (playClip; false: he is not, or it ended), and
    // for a dead one. `down`: how far he has fallen, 0 standing .. 1 lying.
    void showLiving(const Battle& battle, size_t i, const motion::Clips& clips, float gameSeconds, float moved, float dt, uint32_t victors);
    bool showPlayed(const motion::Clips& clips, int type, sim::EntityId id, float gameSeconds, float& down);
    void showDead(const motion::Clips& clips, const sim::Unit& u, float secondsDead, float& down);
    struct Played {
        std::string clip;
        bool loop = false;
        float start = 0;
    };
    std::map<sim::EntityId, Played> played_;
    float gameSeconds_ = 0;  // at the last draw
    // Body parts, flying and landed (renderer_gibs.cpp), each a piece of the model of the soldier it came from
    // (renderer_gore.cpp). Each flying part, by projectile id, and each landed one, by remain slot, keeps whose it was and how it lies.
    struct GibLook {
        int type = -1;  // whose model; -1: nobody knows
        bool seen = false;
        float spin = 0;
        // The way it lies, its turning end over end; which of its kind of that
        // body it is; and whether it was cut off (the same `pick` as the body's) or torn.
        float heading = 0, tumble = 0;
        int nth = 0;
        uint32_t pick = 0;
        bool cut = false;
        sim::RemainKind sliced = sim::RemainKind::None;  // what was cut off (a skeleton's is flung as a bone)
        sim::RemainKind kind = sim::RemainKind::None;
        sim::PlayerId owner = 0;
        V3 pos;
    };
    std::map<sim::EntityId, GibLook> debrisLooks_;
    std::vector<GibLook> remainLooks_;
    std::vector<GibLook> landed_;              // parts that stopped flying this frame, for the remains they became
    std::map<sim::EntityId, std::map<int, int>> gibCounts_;  // pieces given out per blown-apart soldier, by kind
    // The dead of the 3D soldiers (renderer_gore.cpp).
    static uint32_t cutPick(sim::EntityId id);                            // which arm, which leg: the body and the part agree
    static uint32_t missing(const Soldier& s, const sim::Unit& u);        // the parts cut off him
    static uint32_t partsOf(const Soldier& s, const GibLook& look);       // those a flying or lying part is; 0: a gobbet
    void pushStumps(const Soldier& s, uint32_t keep, const float* pose, const V3& pos, float yaw, bool dry, GoreLists& out) const;
    bool pushPiece(int type, uint8_t owner, uint32_t parts, const V3& pos, float heading, float tumble, float down, bool dry, GoreLists& out);
    static void pushFlesh(uint32_t seed, float size, const V3& pos, float turn, bool black, GoreLists& out);  // (black: of the Darkness's men)
    bool pushGore(const GibLook& look, const V3& pos, float down, GoreLists& out);  // false: whose it was has no model here
    // The scraps of the blown apart the sim keeps no count of: seen to fly, fall and lie a while.
    struct Scrap {
        int type = 0;
        uint8_t owner = 0;
        uint32_t parts = 0, seed = 0;  // 0: a gobbet
        V3 pos, vel;
        float heading = 0, tumble = 0, spin = 0, size = 0.1f, born = 0;
        bool still = false, dry = false;
    };
    std::vector<Scrap> scraps_;
    std::set<std::pair<sim::EntityId, uint32_t>> torn_;  // whose have been thrown, and the tick they died
    float scrapClock_ = 0;
    void tearApart(const sim::Unit& u, const V3& pos, float now);
    void moveScraps(const Battle& battle, float now, float dt);
    void pushScraps(float now, GoreLists& out);
    // His: as many of the battle's own (Battle::lodged), and of those in his shield, as have been given a place on him.
    struct Shafts {
        uint32_t generation = 0;
        int body = -1;  // whose model they were placed on (bodyOf): a rider out of the saddle has another
        size_t lodged = 0, shield = 0;
        bool dead = false;
        std::vector<Shaft> all;
    };
    std::map<sim::EntityId, Shafts> shafts_;
    static const skinned::Skin* struckSkin(const skinned::Model& m, const V3& way, float share, uint32_t seed, bool shield);
    static void pushShaft(const Shaft& a, const float* pose, const V3& middle, float yaw, bool bleeds, std::vector<float>& arrows);
    void pushBodyArrows(const Soldier& s, const Battle& battle, const ManView& v, const V3& middle, float yaw, const float* pose, std::vector<float>& arrows);
    // The arrows near enough to be things and not streaks (renderer_arrows.cpp).
    void makeArrows();
    void uploadArrows(const Battle& battle, const Camera& camera, const std::vector<float>& arrows);
    void drawArrows(const Camera& camera, double timeSeconds, float gameSeconds);
    static float landedArrow(const Battle& battle, V3& pos, const V3& dir);
    Batch nearArrows_;
    std::vector<float> nearArrowData_;
    GLuint arrowMesh_ = 0;
    GLsizei arrowCorners_ = 0;
    // Follows the flying parts (before uploadRemains, which hands their looks to the remains they become).
    void trackDebris(const Battle& battle, float dt);
    // The catapults' boulders (renderer_gibs.cpp), by projectile id: each one's turning, a slow tumble in the air and
    // then as fast as it rolls over the ground (its speed over its radius, about the axis across its way), kept where
    // it stops.
    struct StoneLook {
        float q[4] = {0, 0, 0, 1};
        bool seen = false;
        float blood = 0, mud = 0;    // what it has rolled through, and keeps where it stops (0 to 1; boulderSurface)
        std::vector<uint32_t> men;   // whom it has struck
    };
    std::map<sim::EntityId, StoneLook> stoneLooks_;
    void trackStones(const Battle& battle, float dt);
    GibLook gibLookFor(const Battle& battle, const sim::Projectile& p);
    GibLook restingLook(const Battle& battle, const sim::Remain& r, uint32_t slot);
    // The water in a fight (renderer_water.cpp): the rings and the blood nearest the view, packed as kWaterFs reads
    // them; and each body in the water, the height it is drawn at (it rises to the surface as he falls and sinks to
    // the bed when the water lets him go) and how far the stream has turned it.
    static constexpr int kWaterRings = 48, kWaterDyes = 40;  // (kWaterFs MAX_RIPPLES, MAX_DYE)
    float waterRing_[kWaterRings * 4] = {}, waterDye_[kWaterDyes * 4] = {};
    float ringBox_[4] = {}, dyeBox_[4] = {};  // the ground each list can touch: min x, y, max x, y
    int waterRings_ = 0, waterDyes_ = 0;
    void gatherWater(const Battle& battle, const Camera& camera, float gameSeconds);
    struct Adrift {
        float z = 0, turn = 0;
        bool set = false;
    };
    std::vector<Adrift> adrift_;
    V3 bodyInWater(const Battle& battle, size_t index, const sim::Unit& u, V3 pos, float dt, float gameSeconds, float& turn);
    // Men who fight under a lord's eye (the edge "a hero leads"): how brightly each shows it, 0 to 1, coming and going over
    // a moment, and quickly gone when he falls.
    void litByLords(const Battle& battle, float dt);
    std::vector<float> led_;
    std::vector<V3> lastSeen_;
    std::vector<motion::ClipMemory> clipMemory_;  // his pace, gait, stride and deeds as last seen
    std::vector<uint32_t> seenGen_;  // World::generation of each place, as last drawn
    // A ground-cover mesh drawn on a camera-following grid (see kCoverVs).
    struct CoverLayer {
        GLuint vao = 0, vbo = 0;
        GLsizei vertices = 0;
        float kind = 0, seed = 0;
    };
    CoverLayer cover_layers_[6];
    void makeCoverLayer(CoverLayer& l, const foliage::Mesh& mesh, float kind, float seed);
    void drawCover(const Camera& camera, double timeSeconds, float gameSeconds);
    void renderShadowMap(const Camera& camera, double timeSeconds, float gameSeconds);
    GLuint terrainVao_ = 0, terrainVbo_ = 0, terrainIbo_ = 0, heightTex_ = 0, groundTex_ = 0, roadTex_ = 0;
    GLuint waterVao_ = 0, waterVbo_ = 0, waterTex_ = 0, flowTex_ = 0;
    GLsizei waterVertices_ = 0;
    // Land beyond the battlefield: see buildLand().
    struct LandMesh {
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei count = 0;
    };
    LandMesh farLand_, nearLand_;
    LandMesh ocean_;  // open sea beyond the edges of the map
    // Close up anywhere off the battlefield: the land every 8 m around where
    // the camera looks, sampled a few rows a frame (the coarse land sinks beneath it).
    LandMesh patchLand_;
    FarGrid patchBuild_;
    int patchRow_ = -1;          // next row to sample, or -1 when idle
    V3 patchCentre_{1e9f, 1e9f, 0};
    float patch_[4] = {1e9f, 1e9f, -1e9f, -1e9f};  // the shown patch's extent, inside its skirt
    void updatePatch(const Battle& battle, const Camera& camera);
    // Close up anywhere off the battlefield, the land at the battlefield's own
    // detail (DetailLand), drawn by the terrain, cover and water programs with
    // its own repeating textures (renderer_detail.cpp); the coarse land and the
    // ribbons give way where it is shown.
    DetailLand detail_;
    Program detailTerrain_, detailDepth_, farCut_, terrainCut_;
    GLuint detailTex_[6] = {0, 0, 0, 0, 0, 0};  // heights, ground, water, flow, road, canopy
    GLuint detailMask_ = 0, detailVao_ = 0, detailVbo_ = 0, detailIbo_ = 0, detailInst_ = 0;
    GLuint detailWaterVao_ = 0, detailWaterVbo_ = 0, detailWetInst_ = 0;
    GLsizei detailIndices_ = 0, detailWaterIndices_ = 0, detailChunks_ = 0, detailWetChunks_ = 0;
    uint32_t detailGen_ = UINT32_MAX;
    float detailRect_[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    GLuint screenFbo_ = 0;
    // The film look (renderer_post.cpp). Where this frame is being drawn: the screen, or the film look's own target
    // (everything that leaves the frame for a bake comes back to this, never to screenFbo_ itself).
    GLuint frameFbo_ = 0;
    GLuint postFbo_ = 0, postColour_ = 0, postDepth_ = 0, sceneFbo_ = 0, sceneTex_ = 0;
    GLuint bloomFbo_[2][2] = {}, bloomTex_[2][2] = {};
    int postW_ = 0, postH_ = 0;
    bool postOk_ = false;
    Program bloom_, grade_;
    // The brightness the bloom begins at, how strong it is, how far the corners fall, the grain.
    static constexpr float kBloomFrom = 0.80f, kBloomStrength = 0.42f, kVignette = 0.34f, kGrain = 0.022f;
    // The target for a frame of this size (the film look's, or the screen), and its end: bloomed, graded, on the screen.
    GLuint beginPost(int w, int h);
public:
    // The fog of war over the conquest's land, a byte a square of `cell` metres from (x, y), rows from the south: 0 never
    // seen (black) .. 255 in sight. Empty: none. It is laid over the finished picture (renderer_post.cpp), so whatever
    // stands on dark land is dark.
    void liftFog(float share) { fogLift_ = share; }  // 1: the whole land shows, as if it had all been seen
    // What is picked or pointed at in a town: up to three boxes on the ground whose buildings shine (x, y, half widths, how much),
    // the last of them the one building. The light alone says it: no ring or dots (the owner, 2027-01-02).
    struct Glow {
        float x = 0, y = 0, hx = 0, hy = 0, k = 0;
    };
    struct TownPick {
        Glow glow[3];
    };
    void setTownPick(const TownPick& p) { townPick_ = p; }
    void setFog(const std::vector<uint8_t>& squares, int cols, int rows, float cell, float x, float y);
private:
    GLuint fogTex_ = 0, sceneDepth_ = 0;
    float fogLift_ = 0;
    float fogRect_[4] = {};  // where it begins, one over its width and height; none: noughts
    M4 frameView_;           // this frame's view, for finding the place each pixel shows
    void endPost(double timeSeconds);
    float detailFade_ = 0;   // by the camera's height (see detailWeight in kCommon)
    std::vector<float> chunkFade_;  // per slot: fading in once finished
    double detailClock_ = -1;
    bool detailOn_ = false;  // drawn this frame
    // The close-up land's trees, undergrowth and rocks, near the camera.
    std::vector<MeshBatch> detailPines_, detailOaks_, detailBushes_, detailRocks_;
    MeshBatch detailLogs_, detailStumps_;
    uint32_t detailSceneryGen_ = UINT32_MAX;
    size_t detailGone_ = 0;  // how much of the scenery had gone down when it was last gathered
    double detailSceneryClock_ = 0;
    void updateDetailScenery(const Battle& battle, double now, bool instant);
    void resetDetail(const Battle& battle);
    void updateDetail(const Battle& battle, const Camera& camera, double budgetMs, bool instant = false);
    void bindDetail(const Program& p);
    void drawDetailTerrain(const Program& p, const Camera& camera, double timeSeconds, float gameSeconds);
    void drawDetailWater(const Camera& camera, double timeSeconds, float gameSeconds);
    GLuint skyVao_ = 0;
    float ring_[4] = {0, 0, 0, 0};  // the fine ring's extent (min x, min y, max x, max y)
    void buildLand(const Battle& battle, const FarGrid& grid, LandMesh& out, bool skirt);
    float waterLevel_ = 0;
    float underwater_[4] = {0, 0, 0, 0};
    GLsizei terrainIndexCount_ = 0;
    int cells_ = 0;
    float cellSize_ = 1;

    TownPick townPick_;
    Batch ribbons_, waterfalls_, rockRings_, detailRockRings_, marks_, craterMarks_, remainArrows_, dynamicDecals_, bigDecals_, flyingArrows_, orbs_, particles_, sceneryShadows_;
    Batch ruinGround_;  // the bare earth about each ruin (kDecalFs type 17)
    Batch footShade_;  // the shade on the ground at the foot of every town structure (uploadSettlements; kDecalFs type 12)
    MeshBatch houses_, pillars_, capsules_, spheres_, boulders_, satchels_;
    MeshBatch spade_;
    MeshBatch heather_[2];  // on the graves: green, and in flower
    MeshBatch kegs_, trunks_, columns_;  // the set pieces' (renderer_traps.cpp)
    void uploadTraps(const Battle& battle, float gameSeconds, std::vector<float>& boulders, std::vector<float>& decals);
    std::vector<float> kegData_, trunkData_, columnData_;
    std::map<uint32_t, float> trunkYaws_;
    float trunkYaw(uint32_t id, float yaw, bool moving);
    // Several shapes per kind of scenery (foliage::pines() and so on, meshes::rockVariants()).
    std::vector<MeshBatch> pines_, oaks_, bushes_, rocks_;
    MeshBatch stumps_;
    std::vector<MeshBatch*> scenery(bool includeSmall);
    // Trees and bushes (renderer_trees.cpp): near the camera their meshes, beyond that pictures of them, baked once.
    Program board_, boardDepth_, boardBake_, tree_, treeDepth_;
    GLuint boardAtlas_ = 0, boardNormals_ = 0, boardVbo_ = 0, leafTex_ = 0;
    std::vector<float> treeExtents_;  // per kind: the mesh's half width, top and sway
    float atlasCells_[2] = {1, 1};
    // A kind's mesh over the instances gathered round the camera: those in view first, then the rest (they cast shadows).
    struct NearTrees {
        GLuint vao = 0, vertexVbo = 0, instanceVbo = 0;
        GLsizei vertices = 0, inView = 0, all = 0;
        size_t capacity = 0;
    };
    std::vector<NearTrees> nearTrees_;
    std::vector<MeshBatch*> treeBatches();  // every batch of trees and bushes, but the continent's
    void makeTrees();
    void makeLeafTexture();
    void bindLeaves(const Program& p);
    void bakeBoards(int kinds);
    void makeBoardVao(GLuint& vao, GLuint instances, bool named);
    void gatherNearTrees(const Camera& camera);
    void treeUniforms(const Program& p);
    // Draws them (in the sun's view, their shadows).
    void drawTrees(const Camera& camera, double timeSeconds, float gameSeconds);
    // Trees, undergrowth, rocks and logs as instances, by mesh variant.
    struct SceneryLists {
        std::vector<std::vector<float>> trees, bush, rock;  // (trees: the pines' pictures, then the oaks')
        std::vector<float> logs, stumps;
        std::vector<float> rings;  // the foam ringing each rock that breaks the water (the waterfalls' batch, kind 2)
    };
    static uint32_t sceneryId(const Battle& battle, const sim::Obstacle& o);
    static float pushTree(const sim::Obstacle& o, uint32_t id, std::vector<std::vector<float>>& trees);
    // Adds one; returns the radius of its blob shadow.
    static float pushScenery(const sim::Obstacle& o, uint32_t id, SceneryLists& out);
    // Cities, castles and the places heroes explore, across the whole continent.
    MeshBatch walls_, parapets_, towers_, banners_, cityHouses_, ruins_, temples_, sages_;
    MeshBatch drums_, keeps_, stairs_, galleries_;
    // What stands about a town's houses (meshes.h well ... barrel): where Continent::yardOf has them, which a man walks round.
    enum Yard { kWell, kWoodpile, kCart, kStall, kFence, kBarrel, kYardKinds };
    MeshBatch yard_[kYardKinds];
    MeshBatch gates_, brokenGates_, leavesLeft_, leavesRight_;  // shut, broken, and the leaves of those swinging
    std::vector<int16_t> gatesShown_;  // how each gate was last uploaded: -1 broken, else how far open (in twentieths)
    MeshBatch logs_;
    MeshBatch palisades_, palisadeStumps_, abatis_, abatisCleared_, watchtowers_, barricades_, ballistas_, timber_;
    std::vector<MeshBatch*> timberWorks() { return {&palisades_, &palisadeStumps_, &abatis_, &abatisCleared_, &watchtowers_, &barricades_, &ballistas_, &timber_}; }
    // Flags (renderer_flags.cpp): poles and their cloth, drawn in both views;
    // the castles' tower banners, retinted with whoever holds each town; territory.
    MeshBatch poles_, cloths_;
    // A town's instances whose tint is its holder's colour, kept to be retinted as towns change hands.
    struct Owned {
        MeshBatch* batch = nullptr;
        std::vector<float> data;       // the instances as uploaded (13 floats each, the tint last)
        std::vector<uint32_t> city;    // (per instance)
        V3 OwnerLook::*tint = nullptr; // which of the look's colours it wears
    };
    Owned ownedHouses_, ownedTowers_, ownedKeeps_;
    void retint(Owned& o, const std::vector<OwnerLook>& looks);
    std::vector<float> bannerData_;
    std::vector<uint32_t> bannerCity_;
    std::vector<uint8_t> bannerIsKeep_;  // (per banner instance)
    GLuint territoryTex_ = 0;
    float territoryInfo_[4] = {0, 0, 0, 0};
    void makePorts();
    MeshBatch trims_[Trim::Count];
    // Those going up, a piece at a time: each its own mesh, drawn as far as it is built.
    MeshBatch trimsRising_[6];
    int risingKind_[6] = {-1, -1, -1, -1, -1, -1};
    std::vector<Mesh> trimMeshes_;
    MeshBatch portBays_, portPlanks_, portShips_, portCloth_, portCrates_, portBarrels_;  // renderer_ports.cpp
    MeshBatch ships_, sails_, piers_;  // the conquest's boats and ports
    MeshBatch bridges_;  // every bridge on the continent, one world-space mesh
    // Every tree of the continent beyond the battlefield and the close-up land (far_forest.h), as cards: one
    // instance buffer, each naming its picture; and the cover they make, which the land is shaded from.
    FarForest farForest_;
    MeshBatch farTrees_;
    GLuint forestMap_ = 0;
    float forestRect_[4] = {0, 0, 1, 1};
    void uploadFarForest(const Battle& battle);
    // The far land's field (renderer_farfield.cpp): a smooth shore, lake depth and relief, read per pixel.
    GLuint farFieldTex_ = 0;
    float farFieldRect_[4] = {0, 0, 1, 16};
    void uploadFarField(const Battle& battle);
    uint64_t marksUploaded_ = 0;

    int features_ = kHigh;
    GLuint shadowTex_ = 0, shadowFbo_ = 0, canopyTex_ = 0, blankShadowTex_ = 0;
    int shadowSize_ = 0;
    M4 lightViewProj_;
    float shadowInfo_[4] = {0, 0, 0, 0};
    float shadowMore_[4] = {1, 0, 0, 0};  // metres a texel spans, map depth per metre (uShadowMore)
    // The sky's mood, the climate and the weather (renderer_sky.cpp).
    int moodAsked_ = -1, moodOfPlace_ = 0;
    bool wholeLand_ = false;  // the battle shows a Conquest's world
    float moodUniform_[11 * 4] = {};      // uMood (shaders.h kCommon), laid out for the frame
    float climateRect_[4] = {0, 0, 0, 0};
    std::vector<std::array<float, 4>> bogs_;  // all of the land's, in the battle's metres: middle, half widths
    std::vector<std::array<float, 4>> bogsNear_;  // this frame's
    float bogThick_ = 0, bogFocus_[2] = {};
    void gatherBogs(const Camera& camera);
    float frost_[8][4] = {};
    int frostCount_ = 0;
    GLuint climateTex_ = 0, bogLandTex_ = 0;
    Program weather_;
    const SkyMood& skyMood() const;
    bool battleHour_ = false;
    std::shared_ptr<SkyMood> hour_;  // the sky of the hour (setSunSky), or null
    std::vector<Grave> graves_;
    V3 sunDir() const;  // toward the sun, a unit
    Sky moodAt(const Battle& battle) const;
    void layOutMood(double timeSeconds);
    void uploadClimate(const Battle& battle);
    void drawWeather(const Camera& camera, double timeSeconds, float gameSeconds);
    const M4* viewProjOverride_ = nullptr;  // the shadow pass renders from the sun
};

// Order markers (renderer_orders.cpp): destinations, targets, attack lines.
void pushOrderMarks(const Battle& battle, float seconds, std::vector<float>& decals);
// How far the selected shooters reach: a ring of dots for each kind (renderer_orders.cpp).
void pushRangeRings(const Battle& battle, float seconds, float near, std::vector<float>& decals);
void pushLeadRings(const Battle& battle, float seconds, float near, std::vector<float>& decals);
void pushRallyRing(const Battle& battle, float seconds, std::vector<float>& decals);
// A match's circle on the ground (BattleMode::ring): the holder's colour, or contested, or empty.
void pushModeRing(const Battle& battle, float seconds, std::vector<float>& decals);
void pushSatchelMarks(const Battle& battle, float seconds, std::vector<float>& decals);
// Where the selected catapults' boulders would come down (a ring) and roll (a line of dots fading out to where each
// would lie): Battle::stoneForecasts (renderer_orders.cpp).
void pushStoneForecasts(const Battle& battle, float seconds, std::vector<float>& decals);
// Paths of the soldiers going somewhere (Battle::pathLines); how many decals.
size_t pushPathLines(const Battle& battle, const Camera& camera, float seconds, std::vector<float>& decals);

}  // namespace illyria::game
