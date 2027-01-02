// The soldiers: models that move (skinned.h), each at the level of detail his size on the screen wants. The clip he plays
// and the moment of it are chosen in renderer_motion.cpp; from far off he is a dot (renderer_map.cpp).
//
// A man's bones are blended on the CPU and laid in a row of one texture (uCellTable), which the vertex shader reads:
// one instanced draw a type, side and level of detail, in the sun's view as in the camera's.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "model_files.h"
#include "illyria/game/darkness.h"
#include "renderer.h"

namespace illyria::game {

static_assert(std::size(kModelFiles) == static_cast<size_t>(Renderer::ModelKind::Count), "every model has its file (model_files.h)");

namespace {
constexpr int kRowTexels = skinned::kMaxBones * 3;  // three texels a bone
constexpr int kMaxMen = 1536;                       // whoever is past them is of the crowd (skinned::kCrowd), sharing poses
constexpr int kMaxCrowd = 2560;                     // ... which may take so many rows; the others are for pieces of men
constexpr int kMaxFalling = 60;                     // bodies falling by themselves at once: the next play their clip
// A side's colour as its cloth is dyed: a little duller than its banners.
V3 clothOf(const float team[3]) {
    const float grey = (team[0] + team[1] + team[2]) / 3;
    return lerp(V3{team[0], team[1], team[2]}, V3{grey, grey, grey}, 0.25f);
}
// The side his model is drawn for: his lord's, or kDarkSide for the Darkness's men (Conquest::darkened).
// A man's own number, 0 to 1, for how he is worn: the same all his life, and for what is cut from him.
float diceOf(uint32_t id) { return static_cast<float>((id * 2654435761u) >> 12 & 0xFFFFF) / 1048576.0f; }

// How dirty each kind goes about: the wild and the dead are filthy, a lord's foot are worn but cared for, what is holy or
// fair is all but clean. 0 to 1.
float grimeOf(Renderer::ModelKind kind) {
    using K = Renderer::ModelKind;
    switch (kind) {
        case K::Undead: return 1.0f;
        case K::Ghost: return -1.0f;  // (no man of flesh: kSoldierFs draws her as what she is)
        case K::Wight: return 0.35f;  // (his rot is painted on him)
        case K::Hyena: case K::Berserker: case K::WolfRiders: case K::Minotaurs: return 0.9f;
        case K::Giants: case K::DwarfGrenadier: case K::Catapult: return 0.85f;
        case K::LightInfantry: case K::Pikemen: case K::Dwarves: case K::Warrior: return 0.75f;
        case K::Archers: case K::Elephants: case K::Journeyman: return 0.65f;
        case K::HeavyInfantry: case K::LightCavalry: case K::Devils: case K::Demons: return 0.55f;
        case K::HeavyCavalry: case K::Hero: case K::Spiders: return 0.45f;
        case K::Dragons: case K::Griffins: case K::Bear: return 0.35f;
        case K::Wizards: return 0.3f;
        case K::Archons: case K::Pegasi: case K::Unicorns: return 0.1f;
        case K::TwinGirl: case K::TwinBoy: return 0.0f;  // (their dirt is painted on them)
        default: return 0.5f;
    }
}

// How far the skins of a kind differ, from pale to dark brown: men by all of it; what is no man, by a shade.
// Where a man's eyes are on his model at rest: before his middle, to either side and up (metres).
void eyesOf(int kind, const auto& soldier, float out[4]) {
    const auto head = soldier.pieces.find(skinned::bit(skinned::kHead));
    if (head == soldier.pieces.end()) return void(out[3] = 2.0f);  // (none to be found: he is dark, and has no lights)
    static const float kUp[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    using K = Renderer::ModelKind;
    const int k = kind == static_cast<int>(K::LightInfantry) ? 0 : kind == static_cast<int>(K::Archers) ? 1 : kind == static_cast<int>(K::HeavyInfantry) ? 2 : 3;
    out[0] = head->second.centre[0], out[1] = 0.034f, out[2] = head->second.centre[2] + kUp[k];
}
// What a beast is covered in (kSoldierFs, uHide): 1 fur, 2 feathers on his wings and fur under them, 3 scales, 4 a spider's hair and
// shell, 5 a thick creased hide. Then how far out from his middle his wings begin (metres at rest; 0, none; below nought, a beast
// with a rider, whose own skin is not to be furred). And his two eyes, where they are painted, for when the Darkness is in him.
struct Hide {
    float kind = 0, wing = 0, eye = 0;
    float eyes[6] = {};
};
Hide hideOf(Renderer::ModelKind kind) {
    using K = Renderer::ModelKind;
    switch (kind) {
        case K::WolfRiders: return {1, -1, 0.030f, {1.057f, 0.283f, 1.358f, 0.904f, 0.398f, 1.358f}};  // (his head is turned to his left at rest)
        case K::Bear: return {1, 0, 0.030f, {1.194f, -0.126f, 1.029f, 1.194f, 0.126f, 1.029f}};
        case K::Griffins: return {2, 0.40f, 0.034f, {0.758f, -0.089f, 1.789f, 0.758f, 0.089f, 1.789f}};
        case K::Pegasi: return {2, 0.42f, 0.048f, {1.040f, 0.045f, 1.700f, 0.993f, 0.258f, 1.695f}};
        case K::Unicorns: return {1, 0, 0.050f, {1.000f, 0.002f, 1.625f, 0.950f, 0.230f, 1.626f}};
        case K::Dragons: return {3, 0.95f, 0.105f, {3.55f, -0.261f, 4.13f, 3.55f, 0.261f, 4.13f}};
        case K::Spiders: return {4, 0, 0.042f, {0.275f, -0.115f, 1.030f, 0.275f, 0.115f, 1.030f}};
        case K::Elephants: return {5, 0, 0.065f, {2.07f, -0.47f, 2.855f, 2.07f, 0.47f, 2.855f}};
        case K::Hyena: return {1, 0, 0.024f, {0.380f, 0.046f, 1.322f, 0.383f, -0.084f, 1.322f}};
        case K::Minotaurs: return {1, 0, 0.036f, {0.369f, 0.112f, 2.732f, 0.384f, -0.115f, 2.732f}};
        case K::Giants: return {5, 0, 0.052f, {0.479f, 0.082f, 5.140f, 0.468f, -0.125f, 5.140f}};
        default: return {};
    }
}
float tonesOf(Renderer::ModelKind kind) {
    using K = Renderer::ModelKind;
    switch (kind) {
        case K::LightInfantry: case K::HeavyInfantry: case K::Pikemen: case K::Archers: case K::Warrior: case K::Berserker: case K::Hero:
        case K::Journeyman: case K::Wizards: case K::LightCavalry: case K::HeavyCavalry: return 1.0f;
        case K::Dwarves: case K::DwarfGrenadier: return 0.5f;
        case K::Undead: case K::Catapult: case K::Wight: case K::Ghost: case K::TwinGirl: case K::TwinBoy: return 0.0f;
        default: return 0.25f;
    }
}

constexpr GLenum kMaxAnisotropy = 0x84FE;           // EXT_texture_filter_anisotropic
}  // namespace

Renderer::ModelKind Renderer::soldierModel(int type) {
    switch (static_cast<sim::UnitType>(type)) {
        case sim::UnitType::LightInfantry: return ModelKind::LightInfantry;
        case sim::UnitType::Archers: return ModelKind::Archers;
        case sim::UnitType::LightCavalry: return ModelKind::LightCavalry;
        case sim::UnitType::HeavyCavalry: return ModelKind::HeavyCavalry;
        case sim::UnitType::Giants: return ModelKind::Giants;
        case sim::UnitType::Minotaurs: return ModelKind::Minotaurs;
        case sim::UnitType::Hero: return ModelKind::Hero;
        case sim::UnitType::DwarfGrenadier: return ModelKind::DwarfGrenadier;
        case sim::UnitType::Journeyman: return ModelKind::Journeyman;
        case sim::UnitType::Berserker: return ModelKind::Berserker;
        case sim::UnitType::HeavyInfantry: return ModelKind::HeavyInfantry;
        case sim::UnitType::Pikemen: return ModelKind::Pikemen;
        case sim::UnitType::WolfRiders: return ModelKind::WolfRiders;
        case sim::UnitType::Spiders: return ModelKind::Spiders;
        case sim::UnitType::Elephants: return ModelKind::Elephants;
        case sim::UnitType::Unicorns: return ModelKind::Unicorns;
        case sim::UnitType::Wizards: return ModelKind::Wizards;
        case sim::UnitType::Devils: return ModelKind::Devils;
        case sim::UnitType::Demons: return ModelKind::Demons;
        case sim::UnitType::Undead: return ModelKind::Undead;
        case sim::UnitType::Warrior: return ModelKind::Warrior;
        case sim::UnitType::Catapult: return ModelKind::Catapult;
        case sim::UnitType::Hyena: return ModelKind::Hyena;
        case sim::UnitType::Dwarves: return ModelKind::Dwarves;
        case sim::UnitType::Griffins: return ModelKind::Griffins;
        case sim::UnitType::Pegasi: return ModelKind::Pegasi;
        case sim::UnitType::Dragons: return ModelKind::Dragons;
        case sim::UnitType::Archons: return ModelKind::Archons;
        case sim::UnitType::Wight: return ModelKind::Wight;
        case sim::UnitType::Bear: return ModelKind::Bear;
        case sim::UnitType::Ghost: return ModelKind::Ghost;
        default: break;
    }
    switch (static_cast<sim::UnitType>(type - kAfoot)) {
        case sim::UnitType::LightCavalry: return ModelKind::LightRider;
        case sim::UnitType::HeavyCavalry:
        case sim::UnitType::Pegasi: return ModelKind::HeavyRider;
        case sim::UnitType::WolfRiders: return ModelKind::Goblin;
        default: return ModelKind::Ruin;
    }
}

int Renderer::bodyOf(const sim::Unit& u) { return u.afoot ? kAfoot + u.stats.type : u.stats.type; }

void Renderer::poseOf(const Soldier& s, size_t index, float* out) {
    const skinned::Memory& m = soldierMemory_[index];
    skinned::pose(s.model, m, out, poseScratch_);
    skinned::carry(s.model, going_[index].own, going_[index].bearing, out);
}

bool Renderer::loadSoldier(ModelKind kind, const uint8_t* mesh, size_t meshBytes, const uint8_t* rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return false;
    if (soldiers_.count(static_cast<int>(kind))) return true;  // (a slow one, asked for again)
    Soldier s;
    if (!skinned::parse(mesh, meshBytes, s.model)) return false;
    for (const skinned::Clip& c : s.model.clips) {
        motion::Clip k;
        k.name = c.name, k.seconds = c.seconds, k.loop = c.loop, k.stride = c.stride, k.release = c.lands;
        s.clips.clips.push_back(std::move(k));
    }
    if (!soldierInstances_) glGenBuffers(1, &soldierInstances_);
    // The pieces he may come to: each part with what hangs from it, and each alone.
    for (int p = 0; p < skinned::kParts; ++p)
        if (s.model.parts & skinned::bit(p))
            for (const uint32_t parts : {skinned::limb(s.model, p), skinned::bit(p)})
                if (!s.pieces.count(parts)) s.pieces[parts] = skinned::measure(s.model, parts);
    s.rig = ragdoll::rigOf(s.model);
    while (s.model.lods.size() <= skinned::kCrowd) s.model.lods.push_back(s.model.lods.back());
    // How light his hair is painted, on the whole, for colouring it his own way.
    double sum = 0, locks = 0;
    for (size_t i = 0; i + skinned::kVertexBytes <= s.model.lods[0].vertices.size(); i += skinned::kVertexBytes) {
        const uint8_t* v = &s.model.lods[0].vertices[i];
        if (v[15] != 1 && v[15] < 12) continue;  // (a wight's too: wighthair3d.py)
        uint16_t uv[2];
        std::memcpy(uv, v + 16, sizeof uv);
        const uint8_t* c = rgba + 4 * (static_cast<size_t>(uv[1] * (height - 1) / 65535) * static_cast<size_t>(width) + static_cast<size_t>(uv[0] * (width - 1) / 65535));
        sum += (0.30 * c[0] + 0.59 * c[1] + 0.11 * c[2]) / 255, ++locks;
    }
    if (locks > 0) s.hair = static_cast<float>(std::max(sum / locks, 0.04));
    for (skinned::Lod& l : s.model.lods) {
        SoldierLod g;
        glGenVertexArrays(1, &g.vao);
        glGenBuffers(1, &g.vbo);
        glGenBuffers(1, &g.ibo);
        glBindVertexArray(g.vao);
        glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(l.vertices.size()), l.vertices.data(), GL_STATIC_DRAW);
        const auto at = [](int bytes) { return reinterpret_cast<void*>(static_cast<intptr_t>(bytes)); };
        for (GLuint i = 0; i < 11; ++i) glEnableVertexAttribArray(i);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, skinned::kVertexBytes, at(0));
        glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, skinned::kVertexBytes, at(12));
        glVertexAttribPointer(2, 2, GL_UNSIGNED_SHORT, GL_TRUE, skinned::kVertexBytes, at(16));
        glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_FALSE, skinned::kVertexBytes, at(20));
        glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, skinned::kVertexBytes, at(24));
        for (GLuint i = 5; i < 11; ++i) glVertexAttribDivisor(i, 1);  // (pointed at each group as it is drawn)
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(l.indices.size() * 2), l.indices.data(), GL_STATIC_DRAW);
        glBindVertexArray(0);
        g.indices = static_cast<GLsizei>(l.indices.size());
        s.lods.push_back(g);
        l = {};  // on the GPU now
    }
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &s.tex);
    glBindTexture(GL_TEXTURE_2D, s.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 5);  // coarser, the pictures side by side would run together
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (hasExtension("texture_filter_anisotropic")) glTexParameterf(GL_TEXTURE_2D, kMaxAnisotropy, 4.0f);
    if (!paletteTex_) {
        glGenTextures(1, &paletteTex_);
        glBindTexture(GL_TEXTURE_2D, paletteTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, kRowTexels, kMaxRows, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    std::printf("soldier model %d: %d bones, %d clips, %zu levels, %dx%d\n", static_cast<int>(kind), s.model.bones, static_cast<int>(s.model.clips.size()),
                s.lods.size(), width, height);
    soldiers_[static_cast<int>(kind)] = std::move(s);
    return true;
}

const Renderer::Soldier* Renderer::soldierFor(int type) {
    const ModelKind kind = soldierModel(type);
    if (kind == ModelKind::Ruin) return nullptr;
    const auto it = soldiers_.find(static_cast<int>(kind));
    if (it != soldiers_.end()) return &it->second;
    askModel(kind);
    return nullptr;
}

bool Renderer::modelComing(int body) const {
    const auto it = modelsRequested_.find(static_cast<int>(soldierModel(body)));
    return it != modelsRequested_.end() && !soldiers_.count(it->first) && it->second.times == 1 && std::chrono::steady_clock::now() - it->second.at < std::chrono::seconds(12);
}

int Renderer::awaitModels(const Battle& battle) {
    std::set<int> bodies;
    for (const sim::Unit& u : battle.world().units()) {
        if (!u.present()) continue;
        bodies.insert(bodyOf(u));
        if (u.stats.mountHp > 0) bodies.insert(kAfoot + u.stats.type);
    }
    int waiting = 0;
    for (const int b : bodies) waiting += !soldierFor(b) && modelComing(b);
    return waiting;
}

void Renderer::setGraves(std::vector<Grave> graves) {
    graves_ = std::move(graves);
    laid_.clear();
    for (const Grave& g : graves_)
        if (g.unit && g.dug > 0.5f) laid_[g.unit - 1] = {g.pit, laidShare(g.dug)};
}

V3 Renderer::heapOf(const Grave& g) {
    const float turn = static_cast<float>(g.seed % 628u) * 0.01f;
    return g.pit + V3{-std::sin(turn), std::cos(turn), 0} * 0.95f;
}

bool Renderer::bodyAt(size_t index, V3& at) const {
    const auto it = dolls_.find(index);
    if (it == dolls_.end() || !it->second.started()) return false;
    at = it->second.middle();
    return true;
}

void Renderer::beginSoldiers(const Camera& camera, size_t men) {
    spades_.clear();
    ropes_.clear();
    raised_.clear();
    if (soldierMemory_.size() != men) soldierMemory_.resize(men);
    if (going_.size() != men) going_.resize(men);
    falling_ = 0;
    // How far off a man still moves his own way: as far as there is room for all who are nearer, by where they stood last frame.
    ownReach_ = 1e9f;
    for (size_t i = 0, n = 0; i < menAt_.size(); ++i)
        if ((n += static_cast<size_t>(menAt_[i])) > static_cast<size_t>(kMaxMen) * 9 / 10) {
            ownReach_ = static_cast<float>(i) * kMenBand;
            break;
        }
    menAt_.fill(0);
    soldierGroups_.clear();
    crowdRows_.clear();
    soldierRows_ = soldierBones_ = 0;
    soldierEye_ = camera.eye();
    soldierPx_ = camera.height() / (2.0f * std::tan(Camera::kFovY / 2));
}

// A man with a spade (setDiggers): he takes it up, works or leans on it, and lays it by.
void Renderer::delve(const Soldier& s, const ManView& v, const ManPass& pass, float* pose, const V3& at, float& facing) {
    const auto told = diggers_.find(v.index);
    auto is = delving_.find(v.index);
    if (told == diggers_.end() && is == delving_.end()) return;
    const float dt = std::clamp(pass.sinceLastDraw, 0.0f, 0.25f), own = diceOf(v.unit->id);
    const auto nearer = [](float from, float to) { return std::remainder(to - from, 6.2831853f); };
    const auto toward = [&](const Digger& d) { return std::atan2(d.at.y - at.y, d.at.x - at.x); };
    if (is == delving_.end()) {
        is = delving_.emplace(v.index, Delving{}).first;
        is->second.beat = own * 0.9f, is->second.yaw = facing, is->second.rest = told->second.resting ? 1.0f : 0.0f;
    }
    Delving& d = is->second;
    d.share += told != diggers_.end() ? dt / 0.45f : -dt / 0.3f;
    if (d.share <= 0) {
        delving_.erase(is);
        return;
    }
    d.share = std::min(d.share, 1.0f);
    if (told != diggers_.end()) d.how = told->second;
    d.yaw += nearer(d.yaw, toward(d.how)) * (1 - std::exp(-dt * 6));
    if (d.how.hauling) {
        d.beat += dt * (0.62f + 0.1f * own);
        d.beat -= std::floor(d.beat);
        float hand[3];
        const float size = going_[v.index].own.size, in = d.share * d.share * (3 - 2 * d.share);
        if (!skinned::haul(s.model, d.beat, in, pose, hand)) return;
        facing += nearer(facing, d.yaw) * in;
        const float c = std::cos(facing), n = std::sin(facing);
        if (d.share > 0.6f && told != diggers_.end()) ropes_.push_back({at + V3{c * hand[0] - n * hand[1], n * hand[0] + c * hand[1], hand[2]} * size, d.how.to});
        skinned::carve(s.model, s.model.parts & ~(skinned::bit(skinned::kWeapon) | skinned::bit(skinned::kShield)), pose);
        return;
    }
    // (He finishes a stroke he has begun before he rests, or changes his hands over.)
    const float before = d.beat;
    if (d.rest < 0.02f || !d.how.resting) d.beat += dt * (1 - d.rest) * (0.36f + 0.06f * own);
    const bool round = d.beat >= 1;
    d.beat -= std::floor(d.beat);
    if (round || d.share < 0.1f) {
        const V3 to = d.how.to - at;
        const float left = std::sin(std::atan2(to.y, to.x) - d.yaw);
        d.side = std::fabs(left) > 0.12f ? (left > 0 ? 1.0f : -1.0f) : own < 0.5f ? 1.0f : -1.0f;
    }
    const bool may = !d.how.resting || d.rest > 0 || round || d.beat < 0.08f;
    if (may) d.rest = std::clamp(d.rest + (d.how.resting ? dt : -dt) / 0.6f, 0.0f, 1.0f);
    const auto ease = [](float t) { return t * t * (3 - 2 * t); };
    skinned::Spade spade;
    const float size = going_[v.index].own.size;
    if (!skinned::delve(s.model, d.beat, ease(d.rest), d.side, ease(d.share), pose, spade)) return;
    facing += nearer(facing, d.yaw) * ease(d.share);
    const float c = std::cos(facing), n = std::sin(facing);
    const auto turn = [&](const float* p) { return V3{c * p[0] - n * p[1], n * p[0] + c * p[1], p[2]}; };
    const V3 edge = at + turn(spade.edge) * size;
    if (d.share > 0.5f) spades_.push_back({edge, at + turn(spade.butt) * size, turn(spade.face), spade.load});
    if (before < skinned::kThrown && d.beat >= skinned::kThrown && d.rest <= 0 && d.share >= 1) {
        // To where it is to go: thrown so as to come down there.
        const V3 way{d.how.to.x - edge.x, d.how.to.y - edge.y, 0};
        spills_.push_back({edge, way * (1 / std::max(0.55f, way.length() / 3.2f)) + V3{0, 0, 1.3f}});
    }
    // (His own arms are laid by.)
    skinned::carve(s.model, s.model.parts & ~(skinned::bit(skinned::kWeapon) | skinned::bit(skinned::kShield)), pose);
}

void Renderer::heave(const Soldier& s, const ManView& v, const ManPass& pass, float* pose, const V3& at, float facing) {
    const int left = v.unit->hurl;
    if (left <= 0 && !heaving_.count(v.index)) return;
    Heaving& h = heaving_[v.index];
    const float dt = std::clamp(pass.sinceLastDraw, 0.0f, 0.25f);
    if (left > 0) {
        h.beat = std::clamp(1 - (static_cast<float>(left) - pass.battle.alpha()) / static_cast<float>(sim::kHurlTicks), 0.0f, 1.0f);
        h.share = std::min(1.0f, h.beat / 0.14f);
    } else {
        h.beat = std::max(h.beat, 0.95f) + dt;  // it is gone: his arms follow it down
        h.share = std::clamp((1.55f - h.beat) / 0.3f, 0.0f, 1.0f);
        if (h.share <= 0) {
            heaving_.erase(v.index);
            return;
        }
    }
    float ball[3];
    const float size = std::max(going_[v.index].own.size, 0.1f), r = static_cast<float>(sim::kStoneRadius.toDouble());
    if (!skinned::heave(s.model, h.beat, r / size, h.share, pose, ball)) return;
    const float c = std::cos(facing), n = std::sin(facing);
    if (left > 0) raised_[v.index] = at + V3{c * ball[0] - n * ball[1], n * ball[0] + c * ball[1], ball[2]} * size;
    // (His club is laid by.)
    skinned::carve(s.model, s.model.parts & ~skinned::bit(skinned::kWeapon), pose);
}

float* Renderer::newRow(int bones) {
    soldierBones_ = std::max(soldierBones_, bones);
    const size_t row = static_cast<size_t>(soldierRows_++), stride = static_cast<size_t>(kRowTexels) * 4;
    if (palette_.size() < (row + 1) * stride) palette_.resize((row + 1) * stride);
    return &palette_[row * stride];
}

// He falls by himself (ragdoll.h) from the pose he was last seen alive in; false: nobody saw it, too many are falling, or
// the water has him: then his clip's fall is played.
bool Renderer::pushDoll(const Soldier& s, const ManView& v, ManPass& pass, float* pose, V3& middle) {
    const sim::Unit& u = *v.unit;
    const Battle& battle = pass.battle;
    float surface = 0, depth = 0;
    if (u.afloat || s.rig.bodies.empty() || (battle.waterAt(v.pos.x, v.pos.y, surface, depth) && depth > 0.35f)) return false;
    auto it = dolls_.find(v.index);
    if (const auto up = rising_.find(v.index); up != rising_.end()) {
        // Struck down again before he was up: from there.
        ragdoll::Blow blow;
        blow.seed = cutPick(u.id), blow.way = flat(toV3(u.death.dir)).normalized(), blow.push = 1.2f;
        if (u.airborne) blow.going = toV3(u.vel);
        dolls_[v.index].start(s.rig, up->second.pose, up->second.at, 0, missing(s, u), blow);
        it = dolls_.find(v.index);
        rising_.erase(up);
    }
    if (it == dolls_.end()) {
        const skinned::Memory& m = soldierMemory_[v.index];
        // A burning man runs his clip's course until he goes down; any other is let go at once.
        const bool burning = u.death.kind == sim::DeathKind::Charred && s.rig.upright;
        const uint32_t h = cutPick(u.id);
        const float dice = static_cast<float>(h % 1000) / 1000, wait = burning ? motion::kBurnSeconds * (0.4f + 0.3f * dice) : 0.0f;
        if (!m.seen || v.died > wait + 0.4f || falling_ >= kMaxFalling) return false;
        if (v.died < wait) return false;
        std::vector<float> from(static_cast<size_t>(s.model.bones) * skinned::kPoseFloats);
        poseOf(s, v.index, from.data());
        ragdoll::Blow blow;
        blow.seed = h;
        blow.way = flat(toV3(u.death.dir)).normalized();
        blow.going = u.airborne ? toV3(u.vel) : going_[v.index].speed;
        const float heavy = std::clamp(2.0f / s.model.height, 0.35f, 1.0f), over = std::min(static_cast<float>(u.death.overkill), 24.0f) / 24;
        float push = 1.6f;
        switch (u.death.cause) {
            case sim::DamageType::Blunt: push = 3.2f; break;
            case sim::DamageType::Cleave: push = 2.6f; break;
            case sim::DamageType::Slash: push = 2.0f; break;
            case sim::DamageType::Fire: push = 0.3f; break;
            default: break;
        }
        blow.push = u.airborne ? 0.5f : push * (0.7f + 0.6f * dice + 0.6f * over) * heavy;
        blow.tone = static_cast<float>((h >> 10) % 1000) / 1000;
        it = dolls_.emplace(v.index, ragdoll::Doll{}).first;
        it->second.start(s.rig, from, v.pos, m.yaw, missing(s, u), blow);
    }
    ragdoll::Doll& doll = it->second;
    if (!doll.asleep()) {
        ++falling_;
        doll.step(pass.sinceLastDraw, [&](const V3& p) { return battle.floorAt(p); }, v.pos);
    }
    doll.pose(pose);
    middle = doll.middle();
    return true;
}

// Thrown but alive (sim::Unit::tumbling, down): he falls as the dead do, lies where he comes down, and gets up again from the
// way he lies. False: he is on his feet, or is to be drawn as if he were.
bool Renderer::pushThrown(const Soldier& s, const ManView& v, ManPass& pass, float* pose, V3& middle) {
    const sim::Unit& u = *v.unit;
    const Battle& battle = pass.battle;
    const skinned::Memory& m = soldierMemory_[v.index];
    auto it = dolls_.find(v.index);
    const bool flying = u.airborne && u.tumbling;
    if (!flying && (u.down <= 0 || it == dolls_.end())) {
        dolls_.erase(v.index), rising_.erase(v.index), winded_.erase(v.index);
        return false;
    }
    const auto floor = [&](const V3& p) { return battle.floorAt(p); };
    const auto up = rising_.find(v.index);
    if (flying && (it == dolls_.end() || winded_.count(v.index))) {
        if ((it == dolls_.end() && !m.seen) || falling_ >= kMaxFalling || s.rig.bodies.empty()) return false;
        ragdoll::Blow blow;
        blow.seed = cutPick(u.id) + battle.world().tick();
        blow.going = toV3(u.vel), blow.way = flat(blow.going).normalized(), blow.lives = true;
        blow.push = std::min(1.5f + 0.35f * flat(blow.going).length(), 5.0f) * std::clamp(2.0f / s.model.height, 0.35f, 1.0f);
        blow.tone = 0.3f;
        std::vector<float> from(static_cast<size_t>(s.model.bones) * skinned::kPoseFloats);
        V3 at = v.pos;
        float yaw = 0;
        if (up != rising_.end()) from = up->second.pose, at = up->second.at;
        else if (it != dolls_.end()) it->second.pose(from.data()), at = it->second.middle();
        else poseOf(s, v.index, from.data()), yaw = m.yaw;
        rising_.erase(v.index), winded_.erase(v.index);
        dolls_[v.index].start(s.rig, from, at, yaw, 0, blow);
        it = dolls_.find(v.index);
    }
    ragdoll::Doll& doll = it->second;
    if (!flying) winded_.insert(v.index);
    const float left = static_cast<float>(u.down) - battle.alpha();
    if (flying || left > sim::Unit::kRiseTicks) {
        if (!doll.asleep()) {
            ++falling_;
            doll.step(pass.sinceLastDraw, floor, v.pos);
        }
        doll.pose(pose);
        middle = doll.middle();
        return true;
    }
    Rising& r = rising_[v.index];
    std::vector<float> lying(static_cast<size_t>(s.model.bones) * skinned::kPoseFloats), standing(lying.size());
    doll.pose(lying.data());
    poseOf(s, v.index, standing.data());
    ragdoll::rise(s.rig, lying.data(), doll.middle(), standing.data(), v.pos, m.yaw, 1 - std::max(0.0f, left) / sim::Unit::kRiseTicks, floor, pose);
    r.pose.assign(pose, pose + lying.size()), r.at = v.pos;
    middle = v.pos;
    return true;
}

void Renderer::pushSoldier(const Soldier& of, const ManView& v, float yaw, float mark, float down, ManPass& pass) {
    skinned::Memory& m = soldierMemory_[v.index];
    const Soldier* const s = &of;
    const bool frost = v.unit->id == pass.battle.frostDemon();
    if (frost && !v.unit->alive()) return;  // (it is gone in a burst of snow, and the twins stand where it stood)
    if (v.unit->stats.mountHp > 0) soldierFor(kAfoot + v.type);  // (fetched now, not when he is thrown)
    if (Going& g = going_[v.index]; g.body != v.body) {
        // Out of the saddle: another body, let go from where he sat.
        if (g.body >= 0 && m.seen) {
            m = {};
            dolls_.erase(v.index), rising_.erase(v.index), winded_.erase(v.index);
            if (const int stood = s->model.find("idle"); stood >= 0) skinned::advance(m, s->model, stood, 0, yaw, 0);
        }
        g.body = v.body;
    }
    int clip = shown_.clip ? s->model.find(shown_.clip->name) : -1;
    if (clip < 0) clip = std::max(0, s->model.find("idle")), shown_.at = 0;
    const float away = (v.pos - soldierEye_).length();
    const int lod = skinned::lodFor(s->model.height * soldierPx_ / std::max(away, 0.1f));
    if (lod < skinned::kCrowd) ++menAt_[std::min(static_cast<size_t>(away / kMenBand), menAt_.size() - 1)];
    if ((lod >= skinned::kCrowd && !frost) || away > ownReach_ || soldierRows_ >= kMaxMen) {
        // Of the crowd: he does what his clip does to a tenth of a second, as whoever else of his kind is at the same. (His model
        // goes by how large he is seen, all the same.)
        m.seen = false;  // met afresh when he is next near
        const skinned::Clip& c = s->model.clips[static_cast<size_t>(clip)];
        const float beat = v.alive ? shown_.at + (c.loop && c.stride <= 0 ? 0.7f * static_cast<float>(v.unit->id % 7) : 0.0f) : shown_.at;
        const int tenth = static_cast<int>((c.loop ? std::fmod(std::max(beat, 0.0f), std::max(c.seconds, 0.1f)) : std::clamp(beat, 0.0f, c.seconds)) * 10);
        const int kind = static_cast<int>(soldierModel(v.body));
        auto it = crowdRows_.find({kind, clip, tenth});
        if (it == crowdRows_.end() && soldierRows_ >= kMaxCrowd) {
            // No room for another pose: whichever of his kind and clip is there already.
            it = crowdRows_.lower_bound({kind, clip, 0});
            if (it != crowdRows_.end() && (std::get<0>(it->first) != kind || std::get<1>(it->first) != clip)) it = crowdRows_.end();
            if (it == crowdRows_.end() && soldierRows_ >= kMaxRows) return;
        }
        if (it == crowdRows_.end()) {
            it = crowdRows_.insert({{kind, clip, tenth}, soldierRows_}).first;
            float* pose = newRow(s->model.bones);
            skinned::Memory one;
            skinned::advance(one, s->model, clip, static_cast<float>(tenth) * 0.1f, 0, 0);
            skinned::pose(s->model, one, pose, poseScratch_);
        }
        std::vector<SoldierInstance>& g = soldierGroups_[{kind, frost ? kFrostSide : darkMan(*v.unit) ? kDarkSide : manSide(v.owner), std::min(lod, static_cast<int>(s->lods.size()) - 1)}];
        g.push_back({v.pos.x, v.pos.y, v.pos.z, yaw, static_cast<float>(it->second), mark, diceOf(v.unit->id), v.unit->stats.bleeds ? (v.alive ? 0.1f : 0.6f) : -1.0f});
        return;
    }
    const int row = soldierRows_;
    float* pose = newRow(s->model.bones);
    ManView body = v;  // where he is drawn
    float facing = 0;
    if (v.alive) {
        // How he is going, for when he is let go.
        Going& g = going_[v.index];
        if (const float dt = pass.sinceLastDraw; dt > 0) {
            const V3 now = m.seen ? (v.pos - g.at) * (1 / dt) : V3{};
            g.speed = lerp(g.speed, now.length() < 25 ? now : V3{}, m.seen ? std::min(1.0f, dt * 12) : 1.0f);
        }
        g.at = v.pos;
        // And how he bears himself: as he always does, but winded, or favouring a leg.
        const sim::Unit& u = *v.unit;
        // Made to play a clip (playClip), he plays that very one, a way of standing too, over and over.
        bool told = false;
        if (const auto p = played_.find(u.id); p != played_.end() && p->second.loop) {
            const std::vector<skinned::Clip>& all = s->model.clips;
            const auto own = std::find_if(all.begin(), all.end(), [&](const skinned::Clip& c) { return c.name == p->second.clip; });
            if ((told = own != all.end())) clip = static_cast<int>(own - all.begin()), shown_.at = std::fmod(std::max(0.0f, pass.gameSeconds - p->second.start), own->seconds);
        }
        // Standing: on his guard with a foe about or a blow just struck, else as he pleases.
        if (!told && s->model.clips[static_cast<size_t>(clip)].name == "idle") {
            constexpr float kLook = 0.5f, kGuard = 6, kFoeNear = 40;  // seconds, seconds, metres
            const float now = pass.gameSeconds;
            if (std::fabs(now - g.looked) > kLook) {
                g.looked = m.seen ? now : now - kLook * diceOf(u.id);  // (not all of a host in one frame)
                const auto lately = [&](uint32_t tick) { return tick != UINT32_MAX && now - static_cast<float>(tick) / static_cast<float>(sim::kTicksPerSecond) < kGuard; };
                if (g.wary > now + kGuard) g.wary = 0;  // (another battle's)
                if (lately(pass.battle.attackTick(v.index)) || lately(pass.battle.hitTick(v.index)) || pass.battle.nearestFoe(u.owner, v.pos, kFoeNear) != sim::kNoEntity) g.wary = now + 2;
            }
            const skinned::Stance as = skinned::standing(s->model, u.id, now, now < g.wary);
            clip = as.clip, shown_.at = as.at;
        }
        const skinned::Clip& c = s->model.clips[static_cast<size_t>(clip)];
        const bool going = c.name == "walk" || c.name == "run" || c.name == "sprint", easy = going || c.standing || c.name == "celebrate";
        const float ease = m.seen ? 1 - std::exp(-pass.sinceLastDraw * 7) : 1.0f, soft = m.seen ? 1 - std::exp(-pass.sinceLastDraw * 1.5f) : 1.0f;
        if (!m.seen) g.own = skinned::mannerOf(u.id);
        g.bearing.now = pass.gameSeconds;
        g.bearing.stirring += ((c.name == "walk" || (c.loop && c.standing) ? 1.0f : easy ? 0.7f : 0.25f) - g.bearing.stirring) * ease;
        g.bearing.blown += (std::clamp((0.55f - static_cast<float>(u.windShare().toDouble())) / 0.45f, 0.0f, 1.0f) * (u.running ? 0.3f : 1.0f) - g.bearing.blown) * soft;
        const float left = static_cast<float>(u.hp) / static_cast<float>(std::max(1, u.stats.maxHp));
        g.bearing.hurt = u.stats.bleeds ? std::clamp((0.55f - left) / 0.4f, 0.0f, 1.0f) : 0.0f;
        g.bearing.going += ((going ? 1.0f : 0.0f) - g.bearing.going) * ease;
        g.turned += ((c.standing && pass.gameSeconds >= g.wary ? g.own.turn : 0.0f) - g.turned) * (going ? ease : soft);
        yaw += g.turned * 0.01745329f;
        if (going) {
            const float share = skinned::limping(shown_.at / c.seconds, g.own.uneven + (g.own.uneven < 0 ? -0.38f : 0.38f) * g.bearing.hurt);
            shown_.at = share * c.seconds;
            g.bearing.beat = share - std::floor(share);
        }
    }
    // (A thrown man is let go in the pose he was last seen in; on the ground he is already coming to the one he will stand in.)
    const bool thrown = v.alive && pushThrown(*s, v, pass, pose, body.pos);
    if (thrown && v.unit->down > 0) skinned::advance(m, s->model, clip, shown_.at, yaw, pass.sinceLastDraw);
    if (!thrown && (v.alive || !pushDoll(*s, v, pass, pose, body.pos))) {
        skinned::advance(m, s->model, clip, shown_.at, yaw, pass.sinceLastDraw);
        poseOf(*s, v.index, pose);
        facing = m.yaw;
        const bool rolls = v.alive && v.type == static_cast<int>(sim::UnitType::Catapult);
        if (const float flat = rolls ? 1.0f : down; flat > 0) {
            // An engine stands on its four wheels, whatever the ground does. Lying on a hillside he lies along it, all of him: the ground's slope over his length, not at each inch of him.
            const float under = pass.battle.heightAt(v.pos.x, v.pos.y), r = rolls ? 1.2f : 0.5f * s->model.height, c = std::cos(facing), n = std::sin(facing);
            if (std::fabs(v.pos.z - under) < 0.5f) {
                const auto at = [&](float x, float y) { return pass.battle.heightAt(v.pos.x + c * x - n * y, v.pos.y + n * x + c * y); };
                const V3 slope = V3{-(at(r, 0) - at(-r, 0)) / (2 * r) * flat, -(at(0, r) - at(0, -r)) / (2 * r) * flat, 1}.normalized();
                ragdoll::tilt(pose, s->model.bones, slope, ((at(r, 0) + at(-r, 0) + at(0, r) + at(0, -r)) / 4 - under) * (rolls ? 1.0f : 0.5f) * flat);
            }
        }
    }
    if (!v.alive)
        if (const auto grave = laid_.find(v.index); grave != laid_.end()) {
            // Lifted over the edge, and let down.
            const float t = grave->second.share, over = t * t * (3 - 2 * t);
            const V3 pit = grave->second.pit;
            const float under = pass.battle.heightAt(body.pos.x, body.pos.y);
            const V3 to = lerp(body.pos, pit, over);
            body.pos = {to.x, to.y, body.pos.z - under + pass.battle.heightAt(to.x, to.y) + 0.5f * std::sin(3.1416f * std::min(t * 1.4f, 1.0f)) - 0.8f * std::max(0.0f, t - 0.6f) / 0.4f};
        }
    if (v.alive && !thrown) delve(*s, v, pass, pose, body.pos, facing);
    if (v.alive && !thrown && v.type == static_cast<int>(sim::UnitType::Giants)) heave(*s, v, pass, pose, body.pos, facing);
    if (frost) {
        // The frost demon is half as tall again as any other, and comes up out of the ground to it.
        const float up = std::min(1.0f, pass.battle.sinceRisen() / 1.1f), size = 0.15f + 1.35f * (1 - (1 - up) * (1 - up) * (1 - up));
        for (int k = 0; k < s->model.bones * skinned::kPoseFloats; ++k) pose[k] *= size;
    }
    // Bloodied as he is hurt; the dead by how they died; those that do not bleed (below nought) not at all.
    float blood = -1;
    if (const sim::Unit& u = *v.unit; u.stats.bleeds) {
        const float left = static_cast<float>(u.hp) / static_cast<float>(std::max(1, u.stats.maxHp));
        blood = v.alive ? std::clamp((0.8f - left) * 0.8f, 0.0f, 0.5f)
                : u.death.kind == sim::DeathKind::Charred ? 0.0f
                : u.death.kind == sim::DeathKind::Severed ? 0.95f
                : u.death.kind == sim::DeathKind::Pierced ? 0.6f
                : u.death.cause == sim::DamageType::Blunt ? 0.45f : 0.75f;
    }
    if (v.alive && lod < 3) pushBodyArrows(*s, pass.battle, body, body.pos, facing, pose, pass.arrows);
    if (!v.alive && !s->model.cuts.empty()) {
        pushBodyArrows(*s, pass.battle, body, body.pos, facing, pose, pass.arrows);
        if (const uint32_t gone = missing(*s, *v.unit)) {
            const uint32_t keep = s->model.parts & ~gone;
            if (lod < 2) pushStumps(*s, keep, pose, body.pos, facing, blood < 0, pass.gore);
            skinned::carve(s->model, keep, pose);
        }
    }
    std::vector<SoldierInstance>& g = soldierGroups_[{static_cast<int>(soldierModel(v.body)), frost ? kFrostSide : darkMan(*v.unit) ? kDarkSide : manSide(v.owner), std::min(lod, static_cast<int>(s->lods.size()) - 1)}];
    g.push_back({body.pos.x, body.pos.y, body.pos.z, facing, static_cast<float>(row), mark, diceOf(v.unit->id), blood,
                       v.alive && v.index < led_.size() && v.index < pass.battle.world().units().size() && v.unit == &pass.battle.world().units()[v.index] ? led_[v.index] : 0.0f});
}

// Mounts whose riders are gone: running from the field, or lying where they fell. The rider's part of the model is cut away.
void Renderer::pushMounts(ManPass& pass) {
    const Battle& battle = pass.battle;
    const auto& loose = battle.world().looseMounts();
    if (loose.empty()) {
        mounts_.clear();
        return;
    }
    std::erase_if(mounts_, [&](const auto& kept) { return std::none_of(loose.begin(), loose.end(), [&](const sim::LooseMount& m) { return m.id == kept.first; }); });
    constexpr uint32_t kMan = (1u << (skinned::kShinR + 1)) - 1;  // (parts 0 to 9: a man's)
    for (const sim::LooseMount& l : loose) {
        const Soldier* s = soldierFor(l.type);
        V3 pos = toV3(l.pos) - toV3(l.going) * ((1 - battle.alpha()) / static_cast<float>(sim::kTicksPerSecond));
        if (!l.fallen) pos.z = battle.floorAt(pos);
        if (!s || !battle.sees(l.owner, pos.x, pos.y) || !manIsNear(pos, l.type) || soldierRows_ >= kMaxMen) continue;
        const int lod = skinned::lodFor(s->model.height * soldierPx_ / std::max((pos - soldierEye_).length(), 0.1f));
        MountShown& m = mounts_[l.id];
        const float yaw = std::atan2(static_cast<float>(l.facing.y.toDouble()), static_cast<float>(l.facing.x.toDouble()));
        const uint32_t rider = s->model.parts & (kMan | skinned::bit(skinned::kWeapon) | skinned::bit(skinned::kShield)), keep = s->model.parts & ~rider;
        const size_t was = l.rider - 1;
        if (!m.seen && l.rider != sim::kNoEntity && was < going_.size() && going_[was].body == l.type) m.memory = soldierMemory_[was];  // (as the two were last drawn)
        if (const auto his = shafts_.find(l.rider); !m.seen && his != shafts_.end() && his->second.body == l.type)
            for (const Shaft& a : his->second.all)
                if (!a.shield && a.part >= skinned::kMount && a.part < skinned::kWeapon) m.shafts.push_back(a);
        int clip = l.fallen ? m.memory.clip : s->model.find("run");
        if (clip < 0 || static_cast<size_t>(clip) >= s->model.clips.size()) clip = std::max(0, s->model.find("idle"));
        const skinned::Clip& c = s->model.clips[static_cast<size_t>(clip)];
        const int row = soldierRows_;
        float* pose = newRow(s->model.bones);
        float facing = 0;
        V3 middle = pos;
        const float age = (static_cast<float>(battle.world().tick() - l.since)) / static_cast<float>(sim::kTicksPerSecond);
        if (l.fallen && !m.doll.started() && !s->rig.bodies.empty() && age < 1 && falling_ < kMaxFalling) {
            if (!m.memory.seen) skinned::advance(m.memory, s->model, clip, 0, yaw, 0);
            m.from.resize(static_cast<size_t>(s->model.bones) * skinned::kPoseFloats);
            skinned::pose(s->model, m.memory, m.from.data(), poseScratch_);
            ragdoll::Blow blow;
            blow.seed = cutPick(l.id * 31u + 7u), blow.way = V3{std::cos(yaw), std::sin(yaw), 0}, blow.push = 1.2f, blow.tone = 0.4f;
            if (was < going_.size()) blow.going = going_[was].speed;
            m.doll.start(s->rig, m.from, pos, m.memory.yaw, rider, blow);
        }
        if (m.doll.started()) {
            if (!m.doll.asleep()) {
                ++falling_;
                m.doll.step(pass.sinceLastDraw, [&](const V3& p) { return battle.floorAt(p); }, pos);
            }
            m.doll.pose(pose);
            middle = m.doll.middle();
        } else {
            // (Nobody saw it fall: it lies as its kind's fall leaves it.)
            const int lain = l.fallen ? s->model.find("die_crumple") : -1;
            if (lain >= 0) clip = lain, m.beat = s->model.clips[static_cast<size_t>(lain)].seconds;
            else m.beat = std::fmod(m.beat + pass.sinceLastDraw * (c.stride > 0 ? toV3(l.going).length() / c.stride * c.seconds : 1.0f), std::max(c.seconds, 0.1f));
            skinned::advance(m.memory, s->model, clip, m.beat, yaw, pass.sinceLastDraw);
            skinned::pose(s->model, m.memory, pose, poseScratch_);
            facing = m.memory.yaw;
        }
        m.seen = true;
        if (lod < 3)
            for (const Shaft& a : m.shafts) pushShaft(a, pose, middle, facing, true, pass.arrows);
        skinned::carve(s->model, keep, pose);
        std::vector<SoldierInstance>& g = soldierGroups_[{static_cast<int>(soldierModel(l.type)), manSide(l.owner), std::min(lod, static_cast<int>(s->lods.size()) - 1)}];
        g.push_back({middle.x, middle.y, middle.z, facing, static_cast<float>(row), 0, diceOf(l.rider), l.fallen ? 0.6f : 0.15f, 0.0f});
        if (!l.fallen) pass.decals.insert(pass.decals.end(), {pos.x, pos.y, battle.floorAt(pos), yaw, 1.4f, 0, 1 /* (a shadow: renderer.cpp, kDecalShadow) */, 0.8f, 1, 0, 0});
    }
}

// The twins (battle_finale.cpp): shown where the battle says they are, doing what it says; nothing in the world knows of them.
void Renderer::pushChildren(ManPass& pass) {
    const Battle& battle = pass.battle;
    if (battle.captive() == SkirmishSetup::Captive::None) return;
    // (Both sent for as such a battle opens, so that they are here when they are wanted.)
    for (const ModelKind k : {ModelKind::TwinGirl, ModelKind::TwinBoy})
        if (!soldiers_.count(static_cast<int>(k))) askModel(k);
    for (const Battle::Child& c : battle.children()) {
        const ModelKind kind = c.boy ? ModelKind::TwinBoy : ModelKind::TwinGirl;
        const auto it = soldiers_.find(static_cast<int>(kind));
        if (it == soldiers_.end() || soldierRows_ >= kMaxMen) continue;
        const Soldier* const s = &it->second;
        ChildShown& m = childrenShown_[c.boy];
        using D = Battle::Child::Doing;
        // (Up from sitting by `rise`; glad first by `relief`, then for as long as it lasts.)
        const int sit = s->model.find("sit"), rise = s->model.find("rise"), relief = s->model.find("relief"), joy = s->model.find("celebrate"), run = s->model.find("run");
        const auto lasts = [&](int k) { return k >= 0 ? std::max(s->model.clips[static_cast<size_t>(k)].seconds, 0.1f) : 0.1f; };
        const bool rising = rise >= 0 && (m.clip == sit || (m.clip == rise && m.beat + pass.sinceLastDraw < lasts(rise)));
        const bool easing = relief >= 0 && m.clip != joy && !(m.clip == relief && m.beat + pass.sinceLastDraw >= lasts(relief));
        int clip = c.doing == D::Huddled ? sit : c.doing == D::Run ? run : c.doing == D::Glad ? (easing ? relief : joy) : rising ? rise : s->model.find("idle");
        if (clip < 0) clip = std::max(0, s->model.find("idle"));
        if (clip != m.clip) m.clip = clip, m.beat = 0;
        // (The feet go as fast as the ground does.)
        const skinned::Clip& moves = s->model.clips[static_cast<size_t>(clip)];
        const float gone = V3{c.at.x - m.at.x, c.at.y - m.at.y, 0}.length();
        m.at = c.at;
        m.beat = std::fmod(m.beat + (moves.stride > 0 && gone < 2 ? gone / moves.stride * moves.seconds : pass.sinceLastDraw), lasts(clip));
        V3 pos = c.at;
        pos.z = battle.floorAt({pos.x, pos.y, battle.heightAt(pos.x, pos.y)});
        const int row = soldierRows_;
        float* pose = newRow(s->model.bones);
        skinned::advance(m.memory, s->model, clip, m.beat, c.yaw, pass.sinceLastDraw);
        skinned::pose(s->model, m.memory, pose, poseScratch_);
        const int lod = skinned::lodFor(s->model.height * soldierPx_ / std::max((pos - soldierEye_).length(), 0.1f));
        std::vector<SoldierInstance>& g = soldierGroups_[{static_cast<int>(kind), manSide(Battle::kPlayer), std::min(lod, static_cast<int>(s->lods.size()) - 1)}];
        g.push_back({pos.x, pos.y, pos.z, m.memory.yaw, static_cast<float>(row), 0, c.boy ? 0.3f : 0.6f, 0.0f, 0.0f});
        pass.decals.insert(pass.decals.end(), {pos.x, pos.y, pos.z, c.yaw, 0.4f, 0, 1 /* (a shadow: renderer.cpp, kDecalShadow) */, 0.8f, 1, 0, 0});
    }
}

void Renderer::pushBones(ManPass& pass) {
    const Battle& battle = pass.battle;
    constexpr int kind = static_cast<int>(ModelKind::Undead);
    for (const Grave& g : graves_) {
        if (!g.bones || g.mound) continue;
        const float far = (g.at - soldierEye_).length();
        if (far > 220 || soldierRows_ >= kMaxMen) continue;
        const auto it = soldiers_.find(kind);
        if (it == soldiers_.end()) return askModel(ModelKind::Undead);
        const Soldier& s = it->second;
        // One of the ways he may have gone down, as it ends: and his arms lie by him.
        int ways[3], n = 0;
        for (const char* name : {"die_back", "die_front", "die_crumple"})
            if (const int k = s.model.find(name); k >= 0) ways[n++] = k;
        if (!n) return;
        const int clip = ways[g.seed / 3u % static_cast<uint32_t>(n)];
        V3 at = g.at;
        at.z = battle.heightAt(at.x, at.y);
        if (g.dug > 0.5f) {
            const float t = laidShare(g.dug), over = t * t * (3 - 2 * t);
            at = lerp(at, g.pit, over);
            at.z = battle.heightAt(at.x, at.y) + 0.5f * std::sin(3.1416f * std::min(t * 1.4f, 1.0f)) - 0.8f * std::max(0.0f, t - 0.6f) / 0.4f;
        }
        const float yaw = static_cast<float>(g.seed % 628u) * 0.01f, r = 0.5f * s.model.height, c = std::cos(yaw), w = std::sin(yaw);
        const int row = soldierRows_;
        float* pose = newRow(s.model.bones);
        s.model.sample(clip, s.model.clips[static_cast<size_t>(clip)].seconds, pose);
        const auto high = [&](float x, float y) { return battle.heightAt(g.at.x + c * x - w * y, g.at.y + w * x + c * y); };
        ragdoll::tilt(pose, s.model.bones, V3{-(high(r, 0) - high(-r, 0)) / (2 * r), -(high(0, r) - high(0, -r)) / (2 * r), 1}.normalized(), 0);
        const int lod = skinned::lodFor(s.model.height * soldierPx_ / std::max(far, 0.1f));
        soldierGroups_[{kind, manSide(sim::Conquest::kNeutral), std::min(lod, static_cast<int>(s.lods.size()) - 1)}].push_back(
            {at.x, at.y, at.z, yaw, static_cast<float>(row), 0, static_cast<float>(g.seed % 97u) / 97, -1.0f, 0.0f});
    }
}

void Renderer::uploadSoldiers() {
    if (!soldierRows_) return;
    std::vector<SoldierInstance> all;
    soldierDraws_.clear();
    for (const auto& [key, data] : soldierGroups_) {
        soldierDraws_.push_back({key, all.size(), data.size()});
        all.insert(all.end(), data.begin(), data.end());
    }
    glBindBuffer(GL_ARRAY_BUFFER, soldierInstances_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(all.size() * sizeof(SoldierInstance)), all.data(), GL_DYNAMIC_DRAW);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, paletteTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    // Only as far along the rows as this frame's largest skeleton goes: a horseman's is twice a footman's.
    glPixelStorei(GL_UNPACK_ROW_LENGTH, kRowTexels);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, soldierBones_ * 3, soldierRows_, GL_RGBA, GL_FLOAT, palette_.data());
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::drawSoldiers(const Camera& camera, double timeSeconds, float gameSeconds, bool shadow) {
    if (!soldierRows_) return;
    const Program& p = shadow ? soldierDepth_ : soldier_;
    setCommon(p, camera, timeSeconds, gameSeconds);
    glUniform1i(p.cellTable, 8);
    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, paletteTex_);
    if (p.albedo >= 0) glUniform1i(p.albedo, 11);
    glEnable(GL_CULL_FACE);
    for (const SoldierDraw& d : soldierDraws_) {
        const Soldier& s = soldiers_[std::get<0>(d.key)];
        const int lod = std::get<2>(d.key);
        // A shadow is an outline: the crowd's level does, and the one before for those near by.
        const SoldierLod& g = s.lods[std::min(static_cast<size_t>(!shadow ? lod : lod == 0 ? skinned::kCrowd - 1 : skinned::kCrowd), s.lods.size() - 1)];
        const auto kind = static_cast<ModelKind>(std::get<0>(d.key));
        if (shadow && kind == ModelKind::Ghost) continue;  // (she throws none)
        // His hair: how light it is painted, whether he has a choice how to wear it, and his kind's years (a wizard has seen many winters).
        // (A giant's, a dwarf's and a bear's keep the colour they are painted in: only some of it is marked, and dyed it would be in patches.)
        glUniform3f(p.hair, kind == ModelKind::Giants || kind == ModelKind::DwarfGrenadier || kind == ModelKind::Bear ? 0.0f : s.hair, (s.model.styled ? 1.0f : 0.0f) + (s.model.skinned ? 2.0f : 0.0f), kind == ModelKind::Wizards ? 0.80f : kind == ModelKind::Berserker ? -0.55f : 0.0f);
        glUniform3fv(p.hairMid, 1, s.model.hairMid);
        // Which bones carry his weapon and shield: they char, but not to flesh.
        GLuint gear[4] = {};
        for (size_t b = 0; b < std::min<size_t>(s.model.cuts.size(), 128); ++b)
            if (s.model.cuts[b].part == skinned::kWeapon || s.model.cuts[b].part == skinned::kShield) gear[b >> 5] |= 1u << (b & 31);
        glUniform4uiv(p.gear, 1, gear);
        if (!shadow) {
            const float* team = sideColor(std::get<1>(d.key));
            const bool dark = std::get<1>(d.key) == kDarkSide;
            const V3 cloth = dark ? V3{0.20f, 0.20f, 0.23f} : clothOf(team);
            float eyes[4] = {0, 0, 0, dark ? 1.0f : 0.0f};
            if (dark) eyesOf(static_cast<int>(kind), s, eyes);
            const Hide hide = hideOf(kind);
            if (dark && hide.eye > 0) eyes[3] = 3.0f;  // (a beast's eyes: uEyes)
            glUniform4f(p.hide, hide.kind, s.model.height, hide.wing, 0.0f);
            glUniform3fv(p.eyes, 2, hide.eyes);
            glUniform1f(p.eyeSize, hide.eye);
            if (std::get<1>(d.key) == kFrostSide) eyes[3] = -1.0f;  // (ice: kSoldierFs)
            glUniform4fv(p.dark, 1, eyes);
            glUniform3f(p.team, team[0], team[1], team[2]);
            glUniform3f(p.cloth, cloth.x, cloth.y, cloth.z);
            glUniform1f(p.lod, static_cast<float>(lod));
            glUniform3f(p.grime, dark ? 1.0f : grimeOf(kind), (dark ? 0.52f : 0.31f) * std::min(s.model.height, 3.5f), tonesOf(kind));
            glActiveTexture(GL_TEXTURE11);
            glBindTexture(GL_TEXTURE_2D, s.tex);
        }
        glBindVertexArray(g.vao);
        glBindBuffer(GL_ARRAY_BUFFER, soldierInstances_);
        // WebGL 2 has no base instance: point the attributes at this group.
        constexpr int stride = kInstanceFloats * 4;
        const auto at = [&](int floats) { return reinterpret_cast<void*>(static_cast<intptr_t>(d.first * stride + floats * 4)); };
        glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, at(0));
        glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, stride, at(4));
        glVertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, stride, at(5));
        glVertexAttribPointer(8, 1, GL_FLOAT, GL_FALSE, stride, at(6));
        glVertexAttribPointer(9, 1, GL_FLOAT, GL_FALSE, stride, at(7));
        glVertexAttribPointer(10, 1, GL_FLOAT, GL_FALSE, stride, at(8));
        drawElements(GL_TRIANGLES, g.indices, GL_UNSIGNED_SHORT, static_cast<GLsizei>(d.count));
    }
    glDisable(GL_CULL_FACE);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
}

}  // namespace illyria::game
