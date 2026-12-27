#pragma once

#include "gl.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <tuple>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/camera.h"
#include "illyria/game/detail_land.h"
#include "illyria/game/far_forest.h"
#include "illyria/game/owner_look.h"
#include <map>

#include "figures.h"
#include "foliage.h"
#include "meshes.h"
#include "ragdoll.h"
#include "skinned.h"
#include "sprite_clips.h"
#include "sprite_layout.h"

namespace illyria::game {

// The conquest's soldiers are grouped for drawing past the battle's, by type and
// by side (a faction 0-7, or 8 for a town's own garrison), in the faction's own colour.
constexpr int kMapKeyBase = 1 << 20, kMapSides = 9;
// An arrow's own number, for how it is turned about its length and its colour: over nought and under 0.4, to add to its state (kArrowVs).
inline float arrowDie(uint32_t seed) { return 0.01f + 0.38f * static_cast<float>((seed * 2654435761u) >> 16) / 65535.0f; }
float manPulse(uint32_t id, float seconds);  // how hard a man in a fight flashes as a dot (renderer_map.cpp)
int manSide(uint8_t owner);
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
        kSoldiers3d = 256,   // soldiers near the camera as 3D models where their type has one (renderer_soldiers.cpp), else their sprites; in every preset
    };
    static constexpr int kHigh = kGroundDetail | kGroundCover | kShadows | kShadowsHigh | kFarDetail | kAtmosphere | kCoverDense | kFilm | kSoldiers3d;
    static constexpr int kMedium = kGroundDetail | kGroundCover | kShadows | kFarDetail | kAtmosphere | kFilm | kSoldiers3d;
    static constexpr int kLow = kSoldiers3d;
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
        unitsChecked_ = SIZE_MAX;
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
    // Flags on poles (renderer_flags.cpp), in battle-local metres, drawn in
    // both views: the siege's capture point, the banners rising over the
    // conquest's towns. raised: how far up the pole the cloth is (0 to 1).
    struct Flag {
        V3 base;
        float height = 10, raised = 1, size = 3;
        V3 colour{1, 1, 1};
    };
    void setFlags(const std::vector<Flag>& flags);
    // The sandbox (mode_sandbox.h): these soldiers play clip `clip`
    // (sprites::Clip) from now, in game time (so pausing, slow motion and the
    // frame step hold it too), once or over and over; -1 hands them back to
    // what they are doing. A clip played once ends where it began, except a
    // death, which stays on its last frame.
    void playClip(const std::vector<sim::EntityId>& ids, int clip, bool loop);
    // The same by name: one of the sheet's own clips (sprite_clips.h), or
    // what stands in for it (fallbackOf); "" hands them back.
    void playClip(const std::vector<sim::EntityId>& ids, const std::string& clip, bool loop);
    std::vector<std::string> modelClipNames(int type);  // his model's; none if it has none, or is not here yet
    // The clips a type's sheet plays, by name: its own, or the fixed layout's eight.
    std::vector<std::string> clipNames(int type) const;
    // The clip a type's sheet plays for `name`: itself, else what stands in for it ("" none).
    std::string clipPlayed(int type, std::string_view name) const;
    // How many of the men were drawn as sprites and as dots in the last frame (tests).
    size_t mapSprites() const { return men_.sprites; }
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
        GLint viewProj = -1, eye = -1, heights = -1, cells = -1, cellSize = -1;
        GLint time = -1, gameSeconds = -1, camDist = -1, pxScale = -1, camRight = -1;
        GLint water = -1, sway = -1, ground = -1, road = -1, waterTex = -1, hole = -1;
        GLint features = -1, shadowMap = -1, lightViewProj = -1, shadowInfo = -1, shadowMore = -1, focus = -1, canopy = -1, cover = -1;
        GLint ring = -1, sink = -1, patch = -1, patchSink = -1, siteHole = -1, masonry = -1, grounded = -1, house = -1, owned = -1, rock = -1, camFwd = -1, camUp = -1, proj = -1, flow = -1;
        GLint bakeRight = -1, bakeUp = -1, bakeToward = -1, bakeRect = -1, scratch = -1, resolve = -1;
        GLint lightDepth = -1, lightRight = -1, lightUp = -1, lightToward = -1, lightRect = -1, lightRange = -1, sheetView = -1;
        GLint cellTable = -1, cloth = -1, grime = -1, hair = -1, hairMid = -1, sheetSize = -1, toViewer = -1, lift = -1, team = -1, sheet = -1, framesPerView = -1;
        GLint wrap = -1, detailMask = -1, detailRect = -1, detailFade = -1, lod = -1, decalGrid = -1, flag = -1;
        GLint territory = -1, territoryInfo = -1, uw = -1;
        GLint ripples = -1, dye = -1, waterFx = -1, ringBox = -1, dyeBox = -1;  // the water's rings and blood (renderer_water.cpp)
        GLint albedo = -1, viewport = -1, dotPx = -1, rim = -1;
        GLint burn = -1, burnOn = -1, fireLights = -1, fireLightCount = -1;  // where fire has passed (the cover), the fires' light (the men)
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
        enum class Masonry : uint8_t { None, Ashlar, Building, Timber };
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
    size_t fallenShown_ = 0;
    bool fallenMoving_ = false;  // one was moving last frame (laid out once more when the last stops)
    void uploadSceneryFire(const Battle& battle, float gameSeconds);
    // The fires' light on the men this frame (kUnitVs uFireLights): xyz and reach, at most eight, the nearest the view.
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

    Program motes_, sky_, terrain_, decal_, arrow_, arrowNear_, sprite_, particle_, mesh_, water_, far_, ribbon_, falls_, cover_, meshDepth_, terrainDepth_;
    Program figure_, resolve_, unit_, figureDepth_, sheetView_;
    Program bar_;  // health bars with veterans' shield pips
    Batch bars_;
    // Men at every distance (renderer_map.cpp): those too far to be sprites are drawn as dots (dot_, dots_:
    // position, colour, whether selected and how hard they flash in a fight), those near the camera as the
    // battle's sprites; the frame's level of detail is worked out once (beginMen) for the whole pass.
    Program dot_;
    Batch dots_;
    struct MenLod {
        bool near = false, looked = false;
        V3 at;
        float reach = 0, spriteDot = 1, lift = 1, seconds = 0, dt = 0.016f;
        M4 vp;
        std::vector<float> dots;
        std::vector<sim::UnitType> need;
        std::vector<V3> selected;
        std::vector<std::pair<int, V3>> seen;  // the sprites' types and places, for sizing the close-up sheets next frame
        size_t sprites = 0;
    } men_;
    void beginMen(const Camera& camera, float seconds);
    bool manOnScreen(const V3& p) const;
    bool manIsSprite(const V3& p, int type);
    void manDot(const V3& p, const V3& colour, bool owned, bool selected, bool inspected, float pulse, bool alsoSprite);
    // One man, drawn by one function whoever he is: a unit of the world presented (his sim state to hand). A dot or the
    // battle's sprite by the level of detail, his shadow, his ring, his frame, his place in the sheet's group.
    struct ManView {
        const sim::Unit* unit = nullptr;  // the world's man
        size_t index = 0;                 // his place among the world's units (for the boxes picking uses)
        uint32_t id = 0;
        V3 pos;
        float yaw = 0, speed = 0, walked = 0, moved = 0;
        float turn = 0;  // a body the water bears: how far the stream has turned it (renderer_water.cpp)
        float struck = 1e9f, hurt = 1e9f, died = 1e9f;  // seconds since he struck, was hurt, died
        int type = 0;    // whose picture he has from far off, and
        int body = 0;    // whose model (bodyOf)
        uint8_t owner = 0;
        bool alive = true, selected = false, inspected = false, aloft = false, moving = false;
    };
    // What stumps and gobbets are made of, for the frame's plain meshes (pushInstance's layout).
    struct GoreLists {
        std::vector<float>&capsules, &spheres;
    };
    struct ManPass {
        const Battle& battle;
        std::map<int, std::vector<float>>& groups;
        std::vector<float>& decals;
        std::vector<float>& arrows;
        std::vector<float>& bars;
        std::vector<float>& boxes;
        GoreLists& gore;
        V3 camRight;
        float toViewer = 0, gameSeconds = 0, sinceLastDraw = 0;
        std::function<uint32_t()> won;
    };
    void drawMan(const ManView& v, ManPass& pass);
    bool pushSoldier(const ManView& v, float yaw, float mark, float down, ManPass& pass);  // false: he is a sprite
    void uploadSoldiers();
    void drawSoldiers(const Camera& camera, double timeSeconds, float gameSeconds, bool shadow);
    std::vector<float> bigDecalData_;  // this frame's decals big enough to need a fine grid (the selection's ring)
    void endMen(const Battle& battle, const Camera& camera, std::vector<float>& decals);
    void drawDots(const Camera& camera, double timeSeconds, float gameSeconds);
    float mapDotPx_ = 4;  // a dot's width, in device pixels
    // The soldiers' sprite sheets, one per unit type and side, baked on the
    // GPU from figures::build when a battle first needs them.
    struct Sheet {
        GLuint tex = 0, cells = 0;  // the pictures; where each cell is (see kUnitVs)
        int texW = 0, texH = 0;
        float lift = 0.5f;
        bool prerendered = false;  // loaded from tools/blender's sheets, not baked
        std::vector<float> table;  // the cells, as uploaded (for readSheet)
        // The layout (sprite_layout.h): 26 frames a view and no gibs for the old one.
        int framesPerView = figures::kFramesPerView, cellCount = figures::kViews * figures::kFramesPerView;
        sprites::SheetClips clips;  // its own clips, if it lists them (sprite_clips.h): played by name
        float ppm = figures::kPixelsPerMetre;  // as uploaded (less if halved)
        double fullTexels = 0;                 // before any halving
    };
    std::map<int, Sheet> sheets_;  // by unit type
    GLuint scratchFbo_ = 0, scratchTex_ = 0, scratchDepth_ = 0, sheetFbo_ = 0, figureVao_ = 0, figureVbo_ = 0, emptyVao_ = 0;
    GLuint lightFbo_ = 0, lightTex_ = 0;  // the figure's own shadow map while baking
    static constexpr int kScratch = 512, kSheetMax = 2048, kGutter = 2;
    // Texels all the sheets may use (four bytes each, plus mipmaps).
    static constexpr double kSheetBudget = 26e6;
    double sheetTexels_ = 0;
    void bakeSheet(Sheet& s, sim::UnitType type, const figures::Plan& plan, float scale);
    int debugSheet_ = -1;  // a sheet drawn over the screen, for looking at it
public:
    // 3D models made by tools/models (renderer_models.cpp), fetched by the page
    // (game/web/models.cpp): the ruin. Until one arrives, or if it fails, its
    // sites are drawn with the box model built in code (meshes::ruin).
    // From 1 on, soldiers (renderer_soldiers.cpp), fetched when first wanted.
    // (Their files: model_files.h, in this order.)
    enum class ModelKind : int { Ruin = 0, LightInfantry, Archers, LightCavalry, HeavyCavalry, Giants, Minotaurs, Hero, DwarfGrenadier, Journeyman, Berserker, HeavyInfantry,
                                 Pikemen, WolfRiders, Spiders, Elephants, Unicorns, Wizards, Devils, Demons, Undead, Warrior, Catapult, Hyena, Dwarves, Griffins, Pegasi, Dragons, Archons,
                                 LightRider, HeavyRider, Goblin, Count };  // (the last three: riders on foot, their mounts gone)
    // The models of everybody in the battle, sent for: how many are not here yet.
    int awaitModels(const Battle& battle);
    void setModelRequest(std::function<void(int)> request) { modelRequest_ = std::move(request); }
    bool soldierLoaded(ModelKind kind) const { return soldiers_.count(static_cast<int>(kind)) != 0; }
    int soldiersDrawn() const { return soldierRows_; }  // as models, in the last frame
    // A fetched model: its mesh file (tools/models/ruin.py describes it) and
    // its texture, RGBA rows top first. False if malformed.
    bool loadModel(ModelKind kind, const uint8_t* mesh, size_t meshBytes, const uint8_t* rgba, int width, int height);
    bool modelLoaded(ModelKind kind) const { return kind == ModelKind::Ruin && ruinModel_.vao != 0; }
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
        sprites::SheetClips clips;  // the model's own, as a sheet would list them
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
    std::map<int, std::chrono::steady_clock::time_point> modelsRequested_;
    bool modelComing(int body) const;  // asked for, and not so long ago that it must be thought lost
    std::map<std::tuple<int, int, int>, int> crowdRows_;  // the poses men far off share: model, clip, tenths of a second
    std::map<SoldierKey, std::vector<float>> soldierGroups_;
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
    bool pushThrown(const Soldier& s, const ManView& v, ManPass& pass, float* pose, V3& middle);
    std::vector<skinned::Memory> soldierMemory_;  // by the man's place in the world, as clipMemory_
    std::vector<float> palette_, poseScratch_;    // a row of bones a man
    GLuint paletteTex_ = 0, soldierInstances_ = 0;
    int soldierRows_ = 0, soldierBones_ = 0;  // men this frame, and the bones of the largest
    V3 soldierEye_;
    float soldierPx_ = 1;  // pixels a metre is tall a metre from the eye
    sprites::Shown shown_;  // the clip and moment the sheet last chose
    static ModelKind soldierModel(int type);  // Ruin: none
    // Whose model a man has: his type's, or past the types a rider's on foot. And whose picture, from far off.
    static constexpr int kAfoot = 100;
    static int bodyOf(const sim::Unit& u);
    static int pictureOf(const sim::Unit& u);
    // Mounts without their riders (sim::LooseMount): each as it was last drawn.
    struct MountShown {
        skinned::Memory memory;
        std::vector<float> from;  // the pose it fell from
        ragdoll::Doll doll;
        float beat = 0;
        bool seen = false;
    };
    std::unordered_map<uint32_t, MountShown> mounts_;
    void pushMounts(ManPass& pass);
    bool loadSoldier(ModelKind kind, const uint8_t* mesh, size_t meshBytes, const uint8_t* rgba, int width, int height);
    const Soldier* soldierFor(int type);  // null: off, none, or not come yet (it is asked for)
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
    };
    Program model_, modelDepth_;
    Model ruinModel_;
    std::vector<float> ruinInstances_;  // the sites' ruins, for whichever draws them
    void uploadRuins(const std::vector<float>& instances);
    void drawModel(const Program& p, Model& m, const Camera& camera, double timeSeconds, float gameSeconds);
public:
    void showSheet(int type) { debugSheet_ = type; }
    // Pre-rendered sheets (tools/blender, renderer_sheets.cpp): the first time a
    // battle needs a type, request(type) is called so the page can fetch its
    // sheet; until it arrives, or if there is none, the type is baked as before.
    // How long after a strike this kind's attack clip shows the blow land: half the clip (docs/SPRITE_SPEC.md: frame 3
    // of 6), by the sheet's own length when it names one. For the sounds (Sfx::setBlowSeconds).
    float blowSeconds(int type) const;
    void setSheetRequest(std::function<void(int)> request) { sheetRequest_ = std::move(request); }
    // A fetched sheet: RGBA rows top first (as image files store them), and
    // cellCount cells of 8 floats (x, y from the bottom, w, h in pixels; u0, v0, w,
    // h in metres), framesPerView frames a view (sprite_layout.h: 26 the old
    // layout, 44 the new, gib cells after the views'; or as many as `clips`
    // list, for a sheet of its own clips). Replaces the type's baked sheet,
    // or with closeup its close-up sheet. False if malformed.
    bool loadSheet(int type, const uint8_t* rgba, int width, int height, const float* cells, int cellCount = sprites::kLegacyCells,
                   int framesPerView = sprites::kLegacyFramesPerView, bool closeup = false,
                   const sprites::SheetClips& clips = sprites::SheetClips{});
    // Close-up sheets (closeup.h, renderer_sheets.cpp): the page lists the types
    // that have one (its size), the renderer asks for it with request(type)
    // when the camera comes close to that type and drops it when it pulls back.
    void listCloseup(int type, int width, int height, float ppm);
    void setCloseupRequest(std::function<void(int)> request) { closeupRequest_ = std::move(request); }
    // The screen height, in pixels, sheets should look sharp at (the canvas's
    // CSS height times the device pixel ratio, at most two); 0: the camera's.
    void setCloseupScreen(float px) { closeupScreen_ = px; }
    // The closest the camera should come to its target now, so the sheets of
    // the soldiers there are never magnified past closeup::kMaxMagnification.
    float closeupMinDistance() const { return closeupMinDistance_; }
    // For tests: the close-up sheets held ("Name=WxH", comma separated).
    std::string closeupReport() const;
    // For before/after comparisons: off, no close-up sheets and no zoom limit (as before them).
    void enableCloseups(bool on) { closeupsOn_ = on; }
    // A type's sheet read back (baked first if need be), for tests and tools:
    // RGBA bottom row first, and the cells as uCellTable holds them.
    bool readSheet(int type, std::vector<uint8_t>& rgba, int& width, int& height, std::vector<float>& table);
    // The sheets held now, for tests: "Name=pre" (tools/blender) or "Name=baked", comma separated.
    std::string sheetReport() const;
    // One type's sheet: 1 pre-rendered, 0 baked, -1 none yet.
    int sheetSource(int type) const;
private:
    std::function<void(int)> sheetRequest_;
    std::set<int> sheetsRequested_;
    double prerenderedTexels_ = 0;  // of the loaded sheets, against kSheetBudget
    void uploadSheet(Sheet& sh, const uint8_t* rgba, const float* table);
    // Close-up sheets by type, those the page has, and their texels.
    std::map<int, Sheet> closeups_;
    struct Listed {
        double texels = 0;
        float ppm = 0;
    };
    std::map<int, Listed> closeupListed_;
    std::set<int> closeupsRequested_;
    std::function<void(int)> closeupRequest_;
    float closeupScreen_ = 0, closeupMinDistance_ = Camera::kMinDistance;
    bool closeupsOn_ = true;
    void updateCloseups(const Battle& battle, const Camera& camera);
    void dropSheet(Sheet& sh, bool closeup);
    // The sheet a type is drawn with now: its close-up one if held.
    const Sheet& sheetFor(int type);
    // Frame i of clip c in the cell table of the type's sheet now (falling back
    // to the clips an old sheet has); the dying soldier's frame by how he died.
    int clipFrame(int type, sprites::Clip c, int i);
    // The clips of the sheet a type is drawn with now, if it lists its own; else null.
    const sprites::SheetClips* clipsFor(int type) const;
    // A soldier whose sheet lists no clips (the fixed layout) but who has a model: the model's, else null. While
    // modelClips_ is set clipsFor gives those, so that what is shown is chosen among them.
    const sprites::SheetClips* modelClipsFor(int type);
    const sprites::SheetClips* modelClips_ = nullptr;
    // The frame of a clip a soldier is made to play (playClip), or -1 when none is (or it ended).
    // `down`, if given: how far he has fallen, 0 standing .. 1 lying (a death clip).
    int playedFrame(int type, sim::EntityId id, float gameSeconds, float* down = nullptr);
    struct Played {
        std::string clip;  // by name: a fixed layout's clip, or one of a sheet's own
        bool loop = false;
        float start = 0;
    };
    std::map<sim::EntityId, Played> played_;
    float gameSeconds_ = 0;  // at the last draw
    int deathFrame(int type, const sim::Unit& u, float secondsDead, float* down = nullptr);
    // How long his fall takes: figures::kDieSeconds, or his sheet's own clip's.
    float deathSeconds(int type, const sim::Unit& u) const;
    void bakeMissing(const Battle& battle);
    void bakeTypes(const std::vector<sim::UnitType>& need);
    // Body parts drawn as pieces of their soldier's own picture (the sheet's
    // gib cells, sprite_layout.h; renderer_gibs.cpp). Every shipped sheet has
    // them (tools/sprites/sheet_gibs.py); only a sheet baked at run time while
    // its own is fetched has none, and its parts are 3D until then (pushPart). Each flying part, by projectile id,
    // and each landed one, by remain slot, keeps the type it came from, its
    // cell, mirrored or not, and its turn in the picture's plane.
    struct GibLook {
        int type = -1, cell = -1;
        bool mirror = false, seen = false;
        float angle = 0, spin = 0;
        // As a piece of his model (renderer_gore.cpp): the way it lies, its turning end over end; which of its kind of that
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
    std::map<sim::EntityId, int> gibChunks_;  // gobbets given out per blown-apart soldier: the first are his weapon, shield, mount's head, a wing
    std::map<sim::EntityId, std::map<int, int>> gibCounts_;  // the same by kind, for the pieces of a model
    // The dead of the 3D soldiers (renderer_gore.cpp).
    static uint32_t cutPick(sim::EntityId id);                            // which arm, which leg: the body and the part agree
    static uint32_t missing(const Soldier& s, const sim::Unit& u);        // the parts cut off him
    static uint32_t partsOf(const Soldier& s, const GibLook& look);       // those a flying or lying part is; 0: a gobbet
    void pushStumps(const Soldier& s, uint32_t keep, const float* pose, const V3& pos, float yaw, bool dry, GoreLists& out) const;
    bool pushPiece(int type, uint8_t owner, uint32_t parts, const V3& pos, float heading, float tumble, float down, bool dry, GoreLists& out);
    static void pushFlesh(uint32_t seed, float size, const V3& pos, float turn, GoreLists& out);
    bool pushGore(const GibLook& look, const V3& pos, float down, GoreLists& out);  // false: its type has no model here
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
    // The arrows in a body: where on him, in his rest pose.
    struct Shaft {
        uint32_t tick = 0;  // when it struck
        int bone = 0;
        V3 at, way;
        float after = 0;  // seconds after he fell
        bool shield = false;
        float die = 0;    // arrowDie
    };
    // His: as many of the battle's own (Battle::lodged), and of those in his shield, as have been given a place on him.
    struct Shafts {
        uint32_t generation = 0;
        size_t lodged = 0, shield = 0;
        bool dead = false;
        std::vector<Shaft> all;
    };
    std::map<sim::EntityId, Shafts> shafts_;
    static const skinned::Skin* struckSkin(const skinned::Model& m, const V3& way, float share, uint32_t seed, bool shield);
    void pushBodyArrows(const Soldier& s, const Battle& battle, const ManView& v, const V3& middle, float yaw, const float* pose, std::vector<float>& arrows);
    // The arrows near enough to be things and not streaks (renderer_arrows.cpp).
    void makeArrows();
    void uploadArrows(const Battle& battle, const Camera& camera, const std::vector<float>& arrows);
    void drawArrows(const Camera& camera, double timeSeconds, float gameSeconds);
    static float arrowState(const Battle& battle, const V3& pos, const V3& dir);
    Batch nearArrows_;
    std::vector<float> nearArrowData_;
    GLuint arrowMesh_ = 0;
    GLsizei arrowCorners_ = 0;
    bool hasGibCell(int type, int cell) const;
    // The slot a part of a type is drawn with: its own, or what stands in for it in his sheet (sprite_layout.h gibSlotFor); -1 if none.
    int gibCellFor(int type, sprites::Gib g, int variant) const;
    bool gibWide(int type, int slot) const;  // whether the part's picture is wider than it is tall (it lies as drawn)
    // Follows the flying parts (before uploadRemains, which hands their looks to the remains they become).
    void trackDebris(const Battle& battle, float dt);
    // The catapults' boulders (renderer_gibs.cpp), by projectile id: each one's turning, a slow tumble in the air and
    // then as fast as it rolls over the ground (its speed over its radius, about the axis across its way), kept where
    // it stops.
    struct StoneLook {
        float q[4] = {0, 0, 0, 1};
        bool seen = false;
    };
    std::map<sim::EntityId, StoneLook> stoneLooks_;
    void trackStones(const Battle& battle, float dt);
    GibLook gibLookFor(const Battle& battle, const sim::Projectile& p);
    GibLook restingLook(const Battle& battle, const sim::Remain& r, uint32_t slot);
    // The instance (units_ layout) drawing a part, into its sheet's group; false if it has no cell.
    bool pushGib(std::map<int, std::vector<float>>& groups, const GibLook& look, const V3& pos);
    // Soldiers to draw this frame, by sheet: feet (3), facing, frame, selected, down.
    // A body part: its lowest point, its turn, -(gib cell + 1), 0, mirrored (kUnitVs).
    Batch units_;
    std::vector<std::pair<int, std::pair<size_t, size_t>>> unitGroups_;  // type x 2 + side, first instance, count
    void drawUnits(const Camera& camera, double timeSeconds, float gameSeconds, V3 viewDir, V3 right, bool shadow);
    // Presentation per soldier: metres walked, for the stride; and, for a
    // sheet of its own clips, his pace, gait, stride and deeds as last seen.
    std::vector<float> walked_;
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
    std::vector<V3> lastSeen_;
    std::vector<sprites::ClipMemory> clipMemory_;
    std::vector<uint32_t> seenGen_;  // World::generation of each place, as last drawn
    // A living soldier's frame on a sheet of its own clips (sprite_clips.h chooseFrame):
    // `moved` metres since the last frame, `dt` game seconds; `victors` the sides that have won.
    int listedFrame(const Battle& battle, size_t i, const sprites::SheetClips& clips, float gameSeconds, float moved, float dt,
                    uint32_t victors);
    size_t unitsChecked_ = SIZE_MAX;  // the unit count sheets were last checked for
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
    void endPost(double timeSeconds);
    float detailFade_ = 0;   // by the camera's height (see detailWeight in kCommon)
    std::vector<float> chunkFade_;  // per slot: fading in once finished
    double detailClock_ = -1;
    bool detailOn_ = false;  // drawn this frame
    // The close-up land's trees, undergrowth and rocks, near the camera.
    std::vector<MeshBatch> detailPines_, detailOaks_, detailBushes_, detailRocks_;
    MeshBatch detailLogs_, detailStumps_;
    uint32_t detailSceneryGen_ = UINT32_MAX;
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

    Batch ribbons_, waterfalls_, rockRings_, detailRockRings_, marks_, remainArrows_, dynamicDecals_, bigDecals_, flyingArrows_, sprites_, particles_, sceneryShadows_;
    Batch footShade_;  // the shade on the ground at the foot of every town structure (uploadSettlements; kDecalFs type 12)
    MeshBatch houses_, pillars_, capsules_, spheres_, boulders_;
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
    // What stands about a town's houses (meshes.h well ... barrel): drawn only, a man walks through them.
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
    GLuint climateTex_ = 0;
    Program weather_;
    const SkyMood& skyMood() const;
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
void pushRangeRings(const Battle& battle, float seconds, std::vector<float>& decals);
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
