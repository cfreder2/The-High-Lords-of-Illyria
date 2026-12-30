// The holes blasts have dug in the land (sim world_blast.cpp). The simulation's heights have them; the terrain drawn is
// a 4 m mesh, too coarse for a hole five metres across. So the cells a hole touches are cut out of that mesh (the
// shaders' `holed`) and drawn again here at half a metre, by the same ground shader, whose colours are the world's own
// and so run on across the join; its normals are the coarse land's, bent by the hole.
#include <algorithm>
#include <cmath>
#include <set>

#include "renderer.h"

namespace illyria::game {

namespace {
constexpr int kFineCells = 8;           // to a side of a 4 m cell
constexpr float kShownWithin = 450.0f;  // metres from what the camera looks at (less than half the picture's repeat)
constexpr int kMapSize = 2048;          // the picture's texels to a side, two to the metre: 1024 m
constexpr uint8_t kLevel = 200;         // its R where the land is as it was: -2.0 + 2.55 * 200 / 255 = 0
}  // namespace

void Renderer::updateCraters(const Battle& battle, const Camera& camera) {
    const sim::World& world = battle.world();
    const auto& all = world.craters();
    if (!holeTex_) {
        // (One level texel until there is a hole: the shaders name it whether or not they read it.)
        const uint8_t level[2] = {kLevel, 0};
        glGenTextures(1, &holeTex_);
        glBindTexture(GL_TEXTURE_2D, holeTex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, 1, 1, 0, GL_RG, GL_UNSIGNED_BYTE, level);
    }
    if (all.empty() && holeCells_.empty()) return;
    // Those near the view.
    const V3 t = camera.target();
    std::vector<uint32_t> picked;
    for (uint32_t i = 0; i < all.size(); ++i) {
        const float dx = static_cast<float>(all[i].at.x.toDouble()) - t.x, dy = static_cast<float>(all[i].at.y.toDouble()) - t.y;
        if (const float d = dx * dx + dy * dy; d < kShownWithin * kShownWithin) picked.push_back(i);
    }
    if (picked == craterPicked_ && craterWorld_ == &world && cratersSeen_ == world.cratersDug()) return;
    craterPicked_ = std::move(picked);
    craterWorld_ = &world, cratersSeen_ = world.cratersDug();

    constexpr float kCell = Battle::kCellSize;
    struct Hole { float x, y, reach, depth; };
    std::vector<Hole> holes;
    std::set<std::pair<int, int>> cells;
    for (const uint32_t k : craterPicked_) {
        const sim::Crater& c = all[k];
        const Hole h{static_cast<float>(c.at.x.toDouble()), static_cast<float>(c.at.y.toDouble()), static_cast<float>(c.reach.toDouble()), static_cast<float>(c.depth.toDouble())};
        holes.push_back(h);
        for (int y = static_cast<int>(std::floor((h.y - h.reach) / kCell)); y < static_cast<int>(std::ceil((h.y + h.reach) / kCell)); ++y)
            for (int x = static_cast<int>(std::floor((h.x - h.reach) / kCell)); x < static_cast<int>(std::ceil((h.x + h.reach) / kCell)); ++x) cells.insert({x, y});
    }
    // What the holes add to the land's height (sim::Crater::heightAt, World::dugAt).
    const auto dug = [&](float x, float y) {
        float sum = 0;
        for (const Hole& h : holes) {
            const float dx = (x - h.x) / h.reach, dy = (y - h.y) / h.reach, q = dx * dx + dy * dy;
            if (q < 1) sum += h.depth * (1 - q) * (1 - q) * (3 * q - 1);
        }
        return std::clamp(sum, -1.6f, 0.4f);
    };
    const auto land = [&](int cx, int cy) { return battle.landAt(static_cast<float>(cx) * kCell, static_cast<float>(cy) * kCell); };
    // The picture of them: the cells that were in it made level, those that are now written.
    if (!holeMapMade_ && !cells.empty()) {
        std::vector<uint8_t> level(static_cast<size_t>(kMapSize) * kMapSize * 2);
        for (size_t i = 0; i < level.size(); i += 2) level[i] = kLevel, level[i + 1] = 0;
        glBindTexture(GL_TEXTURE_2D, holeTex_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, kMapSize, kMapSize, 0, GL_RG, GL_UNSIGNED_BYTE, level.data());
        holeMapMade_ = true;
    }
    glBindTexture(GL_TEXTURE_2D, holeTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const auto write = [&](int cx, int cy, bool hole) {
        uint8_t texels[kFineCells * kFineCells * 2];
        for (int j = 0; j < kFineCells; ++j)
            for (int i = 0; i < kFineCells; ++i) {
                const float h = hole ? dug((static_cast<float>(cx) + static_cast<float>(i) / kFineCells) * kCell, (static_cast<float>(cy) + static_cast<float>(j) / kFineCells) * kCell) : 0.0f;
                texels[(j * kFineCells + i) * 2] = static_cast<uint8_t>(std::lround((h + 2.0f) / 2.55f * 255.0f));
                texels[(j * kFineCells + i) * 2 + 1] = hole ? 255 : 0;
            }
        constexpr int kCells = kMapSize / kFineCells;
        glTexSubImage2D(GL_TEXTURE_2D, 0, ((cx % kCells + kCells) % kCells) * kFineCells, ((cy % kCells + kCells) % kCells) * kFineCells, kFineCells, kFineCells, GL_RG, GL_UNSIGNED_BYTE, texels);
    };
    for (const auto& [cx, cy] : holeCells_)
        if (!cells.count({cx, cy})) write(cx, cy, false);
    for (const auto& [cx, cy] : cells) write(cx, cy, true);
    holeCells_.assign(cells.begin(), cells.end());
    std::vector<float> field, detail;
    for (const auto& [cx, cy] : cells) {
        const bool inField = cx >= 0 && cy >= 0 && cx < Battle::kTerrainCells && cy < Battle::kTerrainCells;
        std::vector<float>& out = inField ? field : detail;
        // The cell's corners: their heights and the coarse mesh's own slopes there.
        float z[4], sx[4], sy[4];
        for (int k = 0; k < 4; ++k) {
            const int x = cx + (k & 1), y = cy + (k >> 1);
            z[k] = land(x, y);
            sx[k] = (land(x + 1, y) - land(x - 1, y)) / (2 * kCell);
            sy[k] = (land(x, y + 1) - land(x, y - 1)) / (2 * kCell);
        }
        const auto over = [](const float* v, float u, float w) { return u >= w ? v[0] + (v[1] - v[0]) * u + (v[3] - v[1]) * w : v[0] + (v[2] - v[0]) * w + (v[3] - v[2]) * u; };
        const auto put = [&](int i, int j) {
            const float u = static_cast<float>(i) / kFineCells, w = static_cast<float>(j) / kFineCells;
            const float x = (static_cast<float>(cx) + u) * kCell, y = (static_cast<float>(cy) + w) * kCell, e = 0.12f;
            const float gx = over(sx, u, w) + (dug(x + e, y) - dug(x - e, y)) / (2 * e), gy = over(sy, u, w) + (dug(x, y + e) - dug(x, y - e)) / (2 * e);
            const V3 n = V3{-gx, -gy, 1}.normalized();
            out.insert(out.end(), {x, y, over(z, u, w) + dug(x, y), n.x, n.y, n.z});
        };
        for (int j = 0; j < kFineCells; ++j)
            for (int i = 0; i < kFineCells; ++i) put(i, j), put(i + 1, j), put(i + 1, j + 1), put(i, j), put(i + 1, j + 1), put(i, j + 1);
    }
    craterFieldVerts_ = static_cast<GLsizei>(field.size() / 6);
    craterDetailVerts_ = static_cast<GLsizei>(detail.size() / 6);
    field.insert(field.end(), detail.begin(), detail.end());
    if (!craterVao_) {
        glGenVertexArrays(1, &craterVao_);
        glGenBuffers(1, &craterVbo_);
    }
    glBindVertexArray(craterVao_);
    glBindBuffer(GL_ARRAY_BUFFER, craterVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(field.size() * 4), field.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12));
    glBindVertexArray(0);
}

void Renderer::drawCraterLand(const Camera& camera, double timeSeconds, float gameSeconds, bool depth) {
    const Program& p = depth ? terrainDepth_ : terrain_;
    if (craterFieldVerts_ > 0) {
        setCommon(p, camera, timeSeconds, gameSeconds);
        glBindVertexArray(craterVao_);
        drawArrays(GL_TRIANGLES, 0, craterFieldVerts_);
    }
    if (craterDetailVerts_ > 0 && detailOn_) {
        setCommon(p, camera, timeSeconds, gameSeconds);
        bindDetail(p);
        glBindVertexArray(craterVao_);
        drawArrays(GL_TRIANGLES, craterFieldVerts_, craterDetailVerts_);
    }
}

}  // namespace illyria::game
