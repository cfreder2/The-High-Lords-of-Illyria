// Trees and bushes. Near the camera each is its own mesh (foliage.h): trunk, boughs, sprays of leaves. Beyond kNear it is one
// card wearing a picture of that mesh, taken on the GPU at start from two sides and three heights of the eye, colour and
// normal, into one atlas for every kind (pines, broadleaved trees, bushes); the shader picks the pictures nearest the way it
// is seen and lights them as the mesh is lit (shaders.h kBoardVs), and the two cross-fade by a screen dither. The
// battlefield's, the close-up land's and the continent's trees (FarForest) all go this one way, so a tree is the same tree
// at 5 m and at 4 km.
#include <algorithm>
#include <cmath>

#include "renderer.h"

namespace illyria::game {

namespace {

constexpr int kCell = 192, kCols = 12, kTurns = 2, kLifts = 3;  // a picture's size in texels, how many make a row of the atlas; sides, heights
constexpr int kMaxKinds = 16;                                   // (uExtents' size)
constexpr float kPi = 3.14159265f;
constexpr float kNear[2][2] = {{42, 54}, {66, 84}};  // the mesh alone up to the first, the picture alone from the second: plain, dense
constexpr int kLeafUnit = 18;

// The per-instance attributes of a tree (position, turn, scale, tint) from 3 up, from the bound buffer.
void instanceAttribs(int floats) {
    const int sizes[] = {3, 4, 3, 3};
    int offset = 0;
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(3 + i);
        glVertexAttribPointer(3 + i, sizes[i], GL_FLOAT, GL_FALSE, floats * 4, reinterpret_cast<void*>(static_cast<intptr_t>(offset * 4)));
        glVertexAttribDivisor(3 + i, 1);
        offset += sizes[i];
    }
}

}  // namespace

void Renderer::makeLeafTexture() {
    const foliage::Atlas atlas = foliage::leafAtlas();
    glGenTextures(1, &leafTex_);
    glBindTexture(GL_TEXTURE_2D, leafTex_);
    for (size_t l = 0; l < atlas.levels.size(); ++l)
        glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(l), GL_RGBA8, atlas.width >> l, atlas.height >> l, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas.levels[l].data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(atlas.levels.size()) - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void Renderer::bindLeaves(const Program& p) {
    glActiveTexture(GL_TEXTURE0 + kLeafUnit);
    glBindTexture(GL_TEXTURE_2D, leafTex_);
    glUniform1i(p.leaves, kLeafUnit);
    glActiveTexture(GL_TEXTURE0);
}

// A card over an instance buffer. named: each instance says which kind it is (a 14th float); else drawTrees does.
void Renderer::makeBoardVao(GLuint& vao, GLuint instances, bool named) {
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, boardVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, instances);
    instanceAttribs(named ? 14 : 13);
    if (named) {
        glEnableVertexAttribArray(7);
        glVertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, 14 * 4, reinterpret_cast<void*>(13 * 4));
        glVertexAttribDivisor(7, 1);
    }
    glBindVertexArray(0);
}

void Renderer::makeTrees() {
    std::vector<foliage::Mesh> kinds = foliage::pines();
    const size_t pines = kinds.size();
    for (foliage::Mesh& m : foliage::oaks()) kinds.push_back(std::move(m));
    const size_t trees = kinds.size();
    for (foliage::Mesh& m : foliage::bushes()) kinds.push_back(std::move(m));
    makeLeafTexture();

    // The card, once for each of the two heights it blends between (kBoardVs aCard).
    std::vector<float> card;
    for (float shot : {0.0f, 1.0f})
        for (const auto& c : {std::pair{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}}) card.insert(card.end(), {c.first, c.second, shot, 0});
    glGenBuffers(1, &boardVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, boardVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(card.size() * 4), card.data(), GL_STATIC_DRAW);

    nearTrees_.resize(kinds.size());
    treeExtents_.assign(kMaxKinds * 3, 0.0f);
    for (size_t k = 0; k < kinds.size(); ++k) {
        const std::vector<float>& data = kinds[k].data;
        float half = 0.01f, top = 0.01f;
        for (size_t i = 0; i < data.size(); i += foliage::Mesh::kFloats) {
            half = std::max(half, std::sqrt(data[i] * data[i] + data[i + 1] * data[i + 1]));
            top = std::max(top, data[i + 2]);
        }
        const float sway = k < pines ? 0.03f : k < trees ? 0.02f : 0.04f;
        const float extent[3] = {half, top, sway};
        std::copy(extent, extent + 3, treeExtents_.begin() + static_cast<long>(k) * 3);

        NearTrees& n = nearTrees_[k];
        n.vertices = kinds[k].vertexCount();
        glGenVertexArrays(1, &n.vao);
        glGenBuffers(1, &n.vertexVbo);
        glGenBuffers(1, &n.instanceVbo);
        glBindVertexArray(n.vao);
        glBindBuffer(GL_ARRAY_BUFFER, n.vertexVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * 4), data.data(), GL_STATIC_DRAW);
        for (int i = 0; i < 4; ++i) {
            const int at = i < 3 ? i : 7;
            glEnableVertexAttribArray(at);
            glVertexAttribPointer(at, i < 3 ? 3 : 2, GL_FLOAT, GL_FALSE, foliage::Mesh::kFloats * 4, reinterpret_cast<void*>(static_cast<intptr_t>(i * 12)));
        }
        glBindBuffer(GL_ARRAY_BUFFER, n.instanceVbo);
        glBufferData(GL_ARRAY_BUFFER, 13 * 4, nullptr, GL_DYNAMIC_DRAW);
        n.capacity = 1;
        instanceAttribs(13);
        glBindVertexArray(0);
    }
    bakeBoards(static_cast<int>(kinds.size()));

    // The batches: only instances and their cards, the battlefield's and the close-up land's.
    const auto batches = [&](std::vector<MeshBatch>& list, size_t first, size_t count) {
        list.resize(count);
        for (size_t i = 0; i < count; ++i) {
            MeshBatch& b = list[i];
            b.cell = static_cast<int>(first + i);
            b.lod = first < trees ? 1 : 2;
            b.part = first < trees ? Part::Trees : Part::Clutter;
            glGenBuffers(1, &b.instanceVbo);
            glBindBuffer(GL_ARRAY_BUFFER, b.instanceVbo);
            glBufferData(GL_ARRAY_BUFFER, 13 * 4, nullptr, GL_DYNAMIC_DRAW);
            b.capacity = 1;
            makeBoardVao(b.boardVao, b.instanceVbo, false);
        }
    };
    batches(pines_, 0, pines), batches(detailPines_, 0, pines);
    batches(oaks_, pines, trees - pines), batches(detailOaks_, pines, trees - pines);
    batches(thrownTrees_, 0, trees);
    batches(bushes_, trees, kinds.size() - trees), batches(detailBushes_, trees, kinds.size() - trees);
    // The continent's trees: one buffer of every tree, each naming its own kind.
    glGenBuffers(1, &farTrees_.instanceVbo);
    makeBoardVao(farTrees_.boardVao, farTrees_.instanceVbo, true);
    farTrees_.lod = -1;
    farTrees_.part = Part::Trees;
}

std::vector<Renderer::MeshBatch*> Renderer::treeBatches() {
    std::vector<MeshBatch*> out;
    for (auto* list : {&pines_, &oaks_, &bushes_, &detailPines_, &detailOaks_, &detailBushes_, &thrownTrees_})
        for (MeshBatch& b : *list) out.push_back(&b);
    return out;
}

void Renderer::bakeBoards(int kinds) {
    const int rows = (kinds * kTurns * kLifts + kCols - 1) / kCols, width = kCols * kCell, height = rows * kCell;
    atlasCells_[0] = static_cast<float>(kCols), atlasCells_[1] = static_cast<float>(rows);
    GLuint fbo = 0, depth = 0;
    for (GLuint* tex : {&boardAtlas_, &boardNormals_}) {
        glGenTextures(1, tex);
        glBindTexture(GL_TEXTURE_2D, *tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glGenFramebuffers(1, &fbo);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, boardAtlas_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, boardNormals_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    const GLenum targets[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, targets);
    // Where there is no tree the colour is a leaf green with no alpha, so the edges the filter blends are not dark.
    const float none[4] = {0.18f, 0.26f, 0.10f, 0.0f}, flat[4] = {0.5f, 0.7f, 0.8f, 1.0f}, far = 1.0f;
    glClearBufferfv(GL_COLOR, 0, none);
    glClearBufferfv(GL_COLOR, 1, flat);
    glClearBufferfv(GL_DEPTH, 0, &far);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glUseProgram(boardBake_.id);
    bindLeaves(boardBake_);
    for (int k = 0; k < kinds; ++k) {
        float* extent = &treeExtents_[static_cast<size_t>(k) * 3];
        extent[0] *= 1.05f, extent[1] *= 1.05f;  // a margin the filter's blur may not cross
        glBindVertexArray(nearTrees_[static_cast<size_t>(k)].vao);
        for (int shot = 0; shot < kTurns * kLifts; ++shot) {
            const int cell = k * kTurns * kLifts + shot;
            const float turn = static_cast<float>(shot / kLifts) * kPi / 2 + 0.4f, lift = static_cast<float>(shot % kLifts) * kPi / 6;
            const float half = extent[0], mid = extent[1] * 0.5f;
            glViewport(cell % kCols * kCell, cell / kCols * kCell, kCell, kCell);
            glUniform4f(boardBake_.bakeBox, half, mid * std::cos(lift) + half * std::sin(lift), mid, half * 2 + mid * 2);
            glUniform4f(boardBake_.bakeTurn, std::cos(turn), std::sin(turn), std::cos(lift), std::sin(lift));
            glDrawArraysInstanced(GL_TRIANGLES, 0, nearTrees_[static_cast<size_t>(k)].vertices, 1);
        }
    }
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, frameFbo_);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &depth);
    for (GLuint tex : {boardAtlas_, boardNormals_}) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
}

// The trees and bushes near enough to be meshes, picked afresh each frame, each kind's together: those in view first (all
// that the frame draws), then the others (the sun's map draws them too: their shadows may fall into view).
void Renderer::gatherNearTrees(const Camera& camera) {
    const V3 eye = camera.eye();
    const float reach = kNear[features_ & kCoverDense ? 1 : 0][1];
    const M4 vp = camera.viewProjection();
    const float* m = vp.m;
    const float padX = std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), padY = std::sqrt(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]);
    std::vector<std::vector<float>> seen(nearTrees_.size()), rest(nearTrees_.size());
    if (camera.distance() < 500.0f)
        for (const MeshBatch* b : treeBatches()) {
            const size_t kind = static_cast<size_t>(b->cell);
            const float half = treeExtents_[kind * 3], top = treeExtents_[kind * 3 + 1];
            const size_t count = std::min(b->kept.size() / 13, static_cast<size_t>(b->count));
            for (size_t i = 0; i < count; ++i) {
                const float* t = &b->kept[i * 13];
                const float dx = t[0] - eye.x, dy = t[1] - eye.y, dz = t[2] - eye.z;
                if (dx * dx + dy * dy + dz * dz > reach * reach || t[7] <= 0) continue;
                // (Its middle, along its own up: one a blast has thrown down lies along the ground.)
                const float up = top * t[9] * 0.5f, r = std::max(half * t[7], up) * 1.45f;
                const float cx = t[0] + 2 * (t[3] * t[5] + t[6] * t[4]) * up, cy = t[1] + 2 * (t[4] * t[5] - t[6] * t[3]) * up, z = t[2] + (1 - 2 * (t[3] * t[3] + t[4] * t[4])) * up;
                const float w = m[3] * cx + m[7] * cy + m[11] * z + m[15];
                const float x = m[0] * cx + m[4] * cy + m[8] * z + m[12], y = m[1] * cx + m[5] * cy + m[9] * z + m[13];
                const bool out = w < -r || std::fabs(x) > w + r * padX + r || std::fabs(y) > w + r * padY + r;
                std::vector<float>& to = (out ? rest : seen)[kind];
                to.insert(to.end(), t, t + 13);
            }
        }
    for (size_t k = 0; k < nearTrees_.size(); ++k) {
        NearTrees& n = nearTrees_[k];
        n.inView = static_cast<GLsizei>(seen[k].size() / 13);
        seen[k].insert(seen[k].end(), rest[k].begin(), rest[k].end());
        n.all = static_cast<GLsizei>(seen[k].size() / 13);
        if (n.all == 0) continue;
        // (A new store each time: the last frame's may still be being drawn from.)
        n.capacity = std::max(n.capacity, static_cast<size_t>(n.all) * 3 / 2);
        glBindBuffer(GL_ARRAY_BUFFER, n.instanceVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(n.capacity * 13 * 4), nullptr, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(seen[k].size() * 4), seen[k].data());
    }
}

void Renderer::treeUniforms(const Program& p) {
    const float* near = kNear[features_ & kCoverDense ? 1 : 0];
    glUniform2f(p.near, near[0], near[1]);
    glUniform1f(p.oaks, static_cast<float>(pines_.size()));
    glUniform3fv(p.board, kMaxKinds, treeExtents_.data());
}

void Renderer::drawTrees(const Camera& camera, double timeSeconds, float gameSeconds) {
    const bool sun = viewProjOverride_ != nullptr;  // (the sun's pass counts as shadows)
    const size_t trees = pines_.size() + oaks_.size();
    const Program& mesh = sun ? treeDepth_ : tree_;
    setCommon(mesh, camera, timeSeconds, gameSeconds);
    bindLeaves(mesh);
    treeUniforms(mesh);
    for (size_t k = 0; k < nearTrees_.size(); ++k) {
        const NearTrees& n = nearTrees_[k];
        const GLsizei count = sun ? n.all : n.inView;
        if (count == 0) continue;
        glUniform1f(mesh.lod, k < trees ? 1.0f : 2.0f);
        glUniform1f(mesh.kind, static_cast<float>(k));
        glBindVertexArray(n.vao);
        if (!sun) part_ = k < trees ? Part::Trees : Part::Clutter;
        drawArrays(GL_TRIANGLES, 0, n.vertices, count);
    }

    const Program& p = sun ? boardDepth_ : board_;
    setCommon(p, camera, timeSeconds, gameSeconds);
    treeUniforms(p);
    glUniform2f(p.atlasCells, atlasCells_[0], atlasCells_[1]);
    glActiveTexture(GL_TEXTURE12);
    glBindTexture(GL_TEXTURE_2D, boardAtlas_);
    glUniform1i(p.albedo, 12);
    if (p.boardNormal >= 0) {
        glActiveTexture(GL_TEXTURE13);
        glBindTexture(GL_TEXTURE_2D, boardNormals_);
        glUniform1i(p.boardNormal, 13);
    }
    glActiveTexture(GL_TEXTURE0);
    std::vector<MeshBatch*> batches = treeBatches();
    batches.push_back(&farTrees_);
    for (MeshBatch* b : batches) {
        if (b->count == 0) continue;
        glUniform1f(p.lod, b->lod);
        glVertexAttrib1f(7, static_cast<float>(b->cell));  // (the continent's trees name theirs per tree)
        glBindVertexArray(b->boardVao);
        if (!sun) part_ = b->part;
        drawArrays(GL_TRIANGLES, 0, 12, b->count);
    }
}

}  // namespace illyria::game
