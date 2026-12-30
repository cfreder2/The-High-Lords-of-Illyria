// 3D models made by tools/models (game/web/models): a mesh file and its
// texture, fetched by the page (game/web/models.cpp) and drawn instanced
// with the textured model shaders (kModelVs/kModelFs) wherever the sites
// stand: the ruin. Until it arrives, or if it fails, the ruins are the box
// model built in code (meshes::ruin), as before.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "renderer.h"

namespace illyria::game {

namespace {
// The mesh file (tools/models/ruin.py): "IMDL", version, vertex and index
// counts, bounds, then 20-byte vertices and 16-bit indices.
constexpr size_t kHeader = 4 + 3 * 4 + 6 * 4, kVertexBytes = 20;
constexpr GLenum kMaxAnisotropy = 0x84FE;  // EXT_texture_filter_anisotropic
}  // namespace

// Whether the context lists an extension. (glGetString(GL_EXTENSIONS) is an error in a core profile: the names are read one at a time.)
bool hasExtension(const char* name) {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const char* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (ext && std::strstr(ext, name)) return true;
    }
    return false;
}

namespace {
uint32_t readU32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
}  // namespace

void Renderer::setModelMesh(Model& m, const void* vertices, size_t count, const void* indices, size_t indexCount) {
    if (!m.vao) {
        glGenVertexArrays(1, &m.vao);
        glGenBuffers(1, &m.vertexVbo);
        glGenBuffers(1, &m.indexVbo);
        glGenBuffers(1, &m.instanceVbo);
    }
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vertexVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(count * kVertexBytes), vertices, GL_STATIC_DRAW);
    // Position (3 floats), normal (3 signed bytes), uv (2 unsigned shorts).
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kVertexBytes, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_BYTE, GL_TRUE, kVertexBytes, reinterpret_cast<void*>(12));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_UNSIGNED_SHORT, GL_TRUE, kVertexBytes, reinterpret_cast<void*>(16));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.indexVbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indexCount * 2), indices, GL_STATIC_DRAW);
    // The instances, laid out as a MeshBatch's: position, quaternion, scale, tint.
    glBindBuffer(GL_ARRAY_BUFFER, m.instanceVbo);
    glBufferData(GL_ARRAY_BUFFER, 13 * 4, nullptr, GL_DYNAMIC_DRAW);
    m.capacity = 1;
    const int sizes[] = {3, 4, 3, 3};
    int offset = 0;
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(3 + i);
        glVertexAttribPointer(3 + i, sizes[i], GL_FLOAT, GL_FALSE, 13 * 4, reinterpret_cast<void*>(static_cast<intptr_t>(offset * 4)));
        glVertexAttribDivisor(3 + i, 1);
        offset += sizes[i];
    }
    glBindVertexArray(0);
    m.indices = static_cast<GLsizei>(indexCount);
}

bool Renderer::loadModel(ModelKind kind, const uint8_t* mesh, size_t meshBytes, const uint8_t* rgba, int width, int height) {
    if (kind > ModelKind::Ruin && kind < ModelKind::Cave) return loadSoldier(kind, mesh, meshBytes, rgba, width, height);
    const bool still = kind >= ModelKind::Cave && kind < ModelKind::Count;
    if ((kind != ModelKind::Ruin && !still) || !mesh || !rgba || width <= 0 || height <= 0) return false;
    if (meshBytes < kHeader || std::memcmp(mesh, "IMDL", 4) != 0 || readU32(mesh + 4) != 1) return false;
    const uint32_t vertices = readU32(mesh + 8), indices = readU32(mesh + 12);
    if (vertices == 0 || vertices > 65536 || indices == 0 || indices % 3 != 0) return false;
    if (meshBytes != kHeader + vertices * kVertexBytes + indices * 2) return false;
    const uint8_t* vdata = mesh + kHeader;
    const uint8_t* idata = vdata + vertices * kVertexBytes;
    for (uint32_t i = 0; i < indices; ++i) {
        uint16_t k;
        std::memcpy(&k, idata + i * 2, 2);
        if (k >= vertices) return false;
    }

    Model& m = still ? stills_[static_cast<int>(kind) - static_cast<int>(ModelKind::Cave)] : ruinModel_;
    if (still) {  // (in metres, its foot at 0)
        float box[6];
        std::memcpy(box, mesh + 16, sizeof box);
        m.middle = (box[2] + box[5]) / 2;
        m.reach = std::hypot(std::max(std::fabs(box[0]), std::fabs(box[3])), std::max(std::fabs(box[1]), std::fabs(box[4])), (box[5] - box[2]) / 2);
    }
    setModelMesh(m, vdata, vertices, idata, indices);
    if (!m.tex) glGenTextures(1, &m.tex);

    // The texture, mipmapped, sharp at a slant where the browser allows.
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (hasExtension("texture_filter_anisotropic")) glTexParameterf(GL_TEXTURE_2D, kMaxAnisotropy, 4.0f);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (!still) {
        makeRubble();
        makeTomb();
        uploadRuins(ruinInstances_);  // the sites already laid out now get the model
    }
    return true;
}

void Renderer::uploadRuins(const std::vector<float>& instances) {
    ruinInstances_ = instances;
    Model& m = ruinModel_;
    const bool model = m.vao && modelsOn_;
    uploadMeshInstances(ruins_, model ? std::vector<float>{} : instances);
    m.instances = model ? instances : std::vector<float>{};
    layRubble();
    layTombs({});
}

namespace {
// A die of its own for the rubble: the same stones at the same ruin on every computer.
struct Die {
    uint32_t s;
    float operator()() {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>(s >> 16 & 0xFFFF) / 65535.0f;
    }
    float operator()(float a, float b) { return a + (b - a) * (*this)(); }
};
}  // namespace

// Broken stone, a metre or so across: two squared blocks and a flag with their corners knocked off, a column's drum
// lying on its side, and a lump. Flat-faced, for a break is.
void Renderer::makeRubble() {
    struct Vertex {
        float p[3];
        int8_t n[4];
        uint16_t uv[2];
    };
    static_assert(sizeof(Vertex) == kVertexBytes);
    for (int kind = 0; kind < kRubbleKinds; ++kind) {
        Die die{static_cast<uint32_t>(kind) * 7919u + 11u};
        const bool drum = kind == 3, lump = kind == 4;
        const V3 half = kind == 0 ? V3{0.62f, 0.38f, 0.30f} : kind == 1 ? V3{0.42f, 0.40f, 0.28f} : kind == 2 ? V3{0.60f, 0.48f, 0.10f} : drum ? V3{0.75f, 0.68f, 0.68f} : V3{0.40f, 0.34f, 0.28f};
        // The planes that broke it: what lies past one is drawn back to it.
        struct Cut { V3 n; float d; };
        std::vector<Cut> cuts;
        for (int k = 0; k < (lump ? 14 : drum ? 3 : 6); ++k) {
            V3 n{die(-1, 1), die(-1, 1), die(-1, 1)};
            if (!lump) n = {n.x < 0 ? n.x - 0.5f : n.x + 0.5f, n.y < 0 ? n.y - 0.5f : n.y + 0.5f, n.z < 0 ? n.z - 0.5f : n.z + 0.5f};
            n = n * (1.0f / std::max(n.length(), 0.01f));
            const float corner = std::fabs(n.x) * half.x + std::fabs(n.y) * half.y + std::fabs(n.z) * half.z;
            cuts.push_back({n, corner * (lump ? die(0.55f, 0.75f) : die(0.70f, 0.94f))});
        }
        const auto shape = [&](V3 u) {  // u: on the cube of half 1
            V3 p{u.x * half.x, u.y * half.y, u.z * half.z};
            if (drum) {
                const float a = std::atan2(u.z, u.y), r = std::max(std::fabs(u.y), std::fabs(u.z));
                const float flute = r > 0.99f ? 1.0f - 0.05f * std::fabs(std::sin(a * 8.0f)) : 1.0f;
                p = {u.x * half.x, std::cos(a) * r * half.y * flute, std::sin(a) * r * half.z * flute};
            }
            for (const Cut& c : cuts) {
                const float over = p.x * c.n.x + p.y * c.n.y + p.z * c.n.z - c.d;
                if (over > 0) p = p - c.n * over;
            }
            return p;
        };
        std::vector<Vertex> verts;
        std::vector<uint16_t> index;
        const int across = drum ? 8 : 5;
        const auto face = [&](V3 a, V3 b, V3 c) {
            // (Wound outward: what shapes the cube may turn a corner over.)
            const V3 mid = (a + b + c) * (1.0f / 3), ab = b - a, ac = c - a;
            if ((ab.y * ac.z - ab.z * ac.y) * mid.x + (ab.z * ac.x - ab.x * ac.z) * mid.y + (ab.x * ac.y - ab.y * ac.x) * mid.z < 0) std::swap(b, c);
            const V3 x = b - a, y = c - a;
            V3 n{x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x};
            const float len = n.length();
            if (len < 1e-6f) return;
            n = n * (127.0f / len);
            for (const V3& p : {a, b, c}) {
                // (A clean grey flag of the ruin's picture, at 0.368 to 0.402 across and 0.333 to 0.366 down.)
                const float u = 0.385f + 0.014f * p.x, v = 0.350f + 0.014f * (p.y + p.z * 0.5f);
                index.push_back(static_cast<uint16_t>(verts.size()));
                verts.push_back({{p.x, p.y, p.z}, {static_cast<int8_t>(n.x), static_cast<int8_t>(n.y), static_cast<int8_t>(n.z), 0},
                                 {static_cast<uint16_t>(u * 65535), static_cast<uint16_t>(v * 65535)}});
            }
        };
        for (int side = 0; side < 6; ++side)
            for (int i = 0; i < across; ++i)
                for (int j = 0; j < across; ++j) {
                    const float s = side % 2 ? 1.0f : -1.0f;
                    const auto at = [&](int a, int b) {
                        const float x = 2.0f * static_cast<float>(a) / static_cast<float>(across) - 1, y = 2.0f * static_cast<float>(b) / static_cast<float>(across) - 1;
                        return shape(side / 2 == 0 ? V3{s, x * s, y} : side / 2 == 1 ? V3{y, s, x * s} : V3{x * s, y, s});
                    };
                    const V3 a = at(i, j), b = at(i + 1, j), c = at(i + 1, j + 1), d = at(i, j + 1);
                    face(a, b, c), face(a, c, d);
                }
        setModelMesh(rubble_[kind], verts.data(), verts.size(), index.data(), index.size());
        rubble_[kind].tex = ruinModel_.tex;
        rubble_[kind].middle = 0, rubble_[kind].reach = 1.3f;
    }
}

// The stones about each ruin: thick against its walls and thinning outward over the levelled ground it stands on. Men
// walk over them, for the battle knows nothing of them: so none stands higher than a man's shin but those that lie
// against the wall itself, and the way to the stair is kept clear.
void Renderer::layRubble() {
    for (Model& m : rubble_) m.instances.clear();
    if (!rubble_[0].vao) return;
    for (size_t k = 0; k + 13 <= ruinModel_.instances.size(); k += 13) {
        const float* in = &ruinModel_.instances[k];
        const float turn = 2 * std::atan2(in[5], in[6]), c = std::cos(turn), sn = std::sin(turn);
        // (By where it stands on the pad's height and its turn: the same whatever the view's origin.)
        Die die{static_cast<uint32_t>(k / 13) * 2654435761u + 5u};
        const float x0 = -0.438f * in[7], x1 = 0.438f * in[7], y0 = -0.191f * in[7], y1 = 0.496f * in[7];
        const int stones = 80 + static_cast<int>(die() * 40);
        for (int s = 0; s < stones; ++s) {
            // A point along the platform's edge, and how far out from it.
            const float run = die() * 2 * (x1 - x0 + y1 - y0), w = x1 - x0, d = y1 - y0, far = die();
            const float out = 0.15f + 5.2f * far * far;
            float x, y;
            if (run < w) x = x0 + run, y = y0 - out;
            else if (run < 2 * w) x = x0 + run - w, y = y1 + out;
            else if (run < 2 * w + d) x = x0 - out, y = y0 + run - 2 * w;
            else x = x1 + out, y = y0 + run - 2 * w - d;
            const float pick = die();
            const int kind = pick < 0.22f ? 0 : pick < 0.42f ? 1 : pick < 0.58f ? 2 : pick < 0.68f ? 3 : 4;
            const float big = kind == 3 ? die(0.8f, 1.0f) : out < 0.6f ? die(0.7f, 1.15f) : die(0.35f, 1.15f);
            const float yaw = die(0, 6.283f), tipX = die(-0.35f, 0.35f), tipY = die(-0.3f, 0.3f);
            if (y < y0 + 0.5f && x > -0.13f * in[7] && x < 0.20f * in[7]) continue;
            // How much of it shows: by its height, a hand to a shin; more against the wall.
            const float tall = (kind == 0 ? 0.30f : kind == 1 ? 0.28f : kind == 2 ? 0.10f : kind == 3 ? 0.68f : 0.28f) * big;
            const float shows = std::min(tall * 1.5f, out < 0.6f ? 0.62f : 0.30f);
            const float cx = std::cos(tipX / 2), sx = std::sin(tipX / 2), cy = std::cos(tipY / 2), sy = std::sin(tipY / 2), cz = std::cos(yaw / 2), sz = std::sin(yaw / 2);
            const float row[13] = {in[0] + c * x - sn * y, in[1] + sn * x + c * y, in[2] + shows - tall,
                                   sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz,
                                   big, big, big, in[10], in[11], in[12]};
            rubble_[kind].instances.insert(rubble_[kind].instances.end(), row, row + 13);
        }
    }
}

void Renderer::setPlaces(const std::vector<StillPlace>& places) {
    for (Model& m : stills_) m.instances.clear();
    for (const StillPlace& p : places) {
        if (p.kind < 0 || p.kind >= kStills) continue;
        const ModelKind kind = static_cast<ModelKind>(static_cast<int>(ModelKind::Cave) + p.kind);
        if (!stills_[p.kind].vao) askModel(kind);
        // (The tint's red tells the shader that this is no ruin but one of these, and whether what was in it is gone: kModelFs.)
        const float half = p.turn / 2;
        const float row[13] = {p.at.x, p.at.y, p.at.z, 0, 0, std::sin(half), std::cos(half), 1, 1, 1, p.spent ? 4.0f : 3.0f, 1, 1};
        stills_[p.kind].instances.insert(stills_[p.kind].instances.end(), row, row + 13);
    }
}

void Renderer::askModel(ModelKind kind) {
    Asked& asked = modelsRequested_[static_cast<int>(kind)];
    const auto now = std::chrono::steady_clock::now();
    if (modelRequest_ && (asked.times == 0 || now - asked.at > std::chrono::seconds(30) * asked.times)) {
        asked.at = now, ++asked.times;
        modelRequest_(static_cast<int>(kind));
    }
}

void Renderer::drawModel(const Program& p, Model& m, const Camera& camera, double timeSeconds, float gameSeconds) {
    if (!m.vao || m.instances.empty()) return;
    // Only the instances in this pass's view (the camera's, or the sun's box
    // for the shadows): a bounding sphere about the model (a unit across,
    // 0.6 high) against the planes of its frustum.
    const M4 vp = viewProjOverride_ ? *viewProjOverride_ : camera.viewProjection();
    float planes[6][4];
    for (int i = 0; i < 3; ++i)
        for (int s = 0; s < 2; ++s)
            for (int j = 0; j < 4; ++j) planes[i * 2 + s][j] = vp.m[j * 4 + 3] + (s ? -1.0f : 1.0f) * vp.m[j * 4 + i];
    m.visible.clear();
    for (size_t k = 0; k + 13 <= m.instances.size(); k += 13) {
        const float* in = &m.instances[k];
        const float scale = std::max(in[7], std::max(in[8], in[9]));
        const V3 c{in[0], in[1], in[2] + m.middle * in[9]};
        const float radius = m.reach * scale;
        bool inside = true;
        for (const auto& pl : planes) {
            const float len = std::sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
            inside = inside && pl[0] * c.x + pl[1] * c.y + pl[2] * c.z + pl[3] >= -radius * len;
        }
        if (inside) m.visible.insert(m.visible.end(), in, in + 13);
    }
    if (m.visible.empty()) return;
    const size_t count = m.visible.size() / 13;
    glBindBuffer(GL_ARRAY_BUFFER, m.instanceVbo);
    if (count > m.capacity) {
        m.capacity = count + count / 2 + 16;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.capacity * 13 * 4), nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(m.visible.size() * 4), m.visible.data());
    setCommon(p, camera, timeSeconds, gameSeconds);
    if (p.albedo >= 0) {
        glActiveTexture(GL_TEXTURE11);
        glBindTexture(GL_TEXTURE_2D, m.tex);
        glUniform1i(p.albedo, 11);
        glActiveTexture(GL_TEXTURE0);
    }
    glBindVertexArray(m.vao);
    drawElements(GL_TRIANGLES, m.indices, GL_UNSIGNED_SHORT, static_cast<GLsizei>(count));
    glBindVertexArray(0);
}

}  // namespace illyria::game
