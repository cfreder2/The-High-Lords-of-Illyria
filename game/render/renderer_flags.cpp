// Flags: the poles with banners on them (a siege's capture point, the
// banners rising over the conquest's towns), the castles' tower banners in
// their holders' colours, and the conquest's territory texture.
#include <algorithm>
#include <cmath>

#include "meshes.h"
#include "renderer.h"

namespace illyria::game {

namespace {
// The banners fly downwind (the battle's wind blows from the north-west).
constexpr float kFlyYaw = -0.785398f;

void push(std::vector<float>& out, const V3& pos, float yaw, const V3& scale, const V3& tint) {
    out.insert(out.end(), {pos.x, pos.y, pos.z, 0.0f, 0.0f, std::sin(yaw / 2), std::cos(yaw / 2), scale.x, scale.y, scale.z, tint.x, tint.y, tint.z});
}
}  // namespace

void Renderer::setFlags(const std::vector<Flag>& flags) {
    // The castles' banner (meshes::banner) on a taller pole: the turned pole
    // and gilt finial, and the waving cloth with its owner's device, which
    // climbs the pole as the flag is raised. The cloth is `size` long; the
    // pole is scaled by its height, the cloth by its length.
    std::vector<float> poles, cloths;
    mounds_.clear();
    for (const Flag& f : flags) {
        push(poles, f.base, kFlyYaw, {f.height * f.girth, f.height * f.girth, f.height}, {1, 1, 1});
        if (f.mound > 0) mounds_.push_back({f.base, f.mound});
        if (f.lean > 0) {  // (not up yet: turned over about its foot)
            const float half = f.lean / 2, q[4] = {-std::sin(f.leanTo) * std::sin(half), std::cos(f.leanTo) * std::sin(half), 0, std::cos(half)};
            std::copy(q, q + 4, poles.end() - 10);
        }
        if (f.fly <= 0) continue;
        const float s = f.size / meshes::kBannerClothLength, drop = meshes::kBannerClothDrop * s;
        // Its top edge: under the collar when fully raised, its foot on the ground when down.
        const float top = f.height * 0.93f;
        const float z = drop + (top - drop) * std::clamp(f.raised, 0.0f, 1.0f);
        push(cloths, f.base + V3{0, 0, z}, kFlyYaw, {s * f.fly, s * f.fly, s}, f.colour);
    }
    uploadMeshInstances(poles_, poles);
    uploadMeshInstances(cloths_, cloths);
}

void Renderer::setFrost(const std::vector<Frost>& towns, const V3& view) {
    std::vector<Frost> near = towns;
    const auto far = [&](const Frost& f) { return std::hypot(f.x - view.x, f.y - view.y); };
    const size_t n = std::min<size_t>(near.size(), 8);
    std::partial_sort(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(n), near.end(), [&](const Frost& a, const Frost& b) { return far(a) < far(b); });
    frostCount_ = static_cast<int>(n);
    for (size_t i = 0; i < n; ++i) frost_[i][0] = near[i].x, frost_[i][1] = near[i].y, frost_[i][2] = near[i].reach, frost_[i][3] = near[i].broken > 0 ? -near[i].broken : 1.0f;
}

void Renderer::layBogs(const Battle& battle) {
    bogs_.clear();
    const V3 o = battle.origin();
    const auto add = [&](float x, float y, const auto& a) { bogs_.push_back({x - o.x, y - o.y, static_cast<float>(a.rx.toDouble()), static_cast<float>(a.ry.toDouble())}); };
    for (const sim::Continent::Area& a : battle.continent().swamps()) add(static_cast<float>(a.centre.x.toDouble()), static_cast<float>(a.centre.y.toDouble()), a);
    for (const sim::Continent::SetGround& g : battle.continent().setGround()) {
        if (g.kind != sim::Continent::SetGround::Kind::Bog) continue;
        const float axis = static_cast<float>(g.axis.toDouble()), off = static_cast<float>(g.off.toDouble()), y = static_cast<float>(g.y.toDouble());
        add(axis + off, y, g);
        if (off > 0) add(axis - off, y, g);
    }
}

// The bogs the picture may show, the nearest first, and how thick their fog lies: thickest at dawn, by night and in the
// rain, thin at noon, and thinning away as the camera rises (from there the ground itself is what the player reads).
void Renderer::gatherBogs(const Camera& camera) {
    bogsNear_.clear();
    const float high = std::clamp((camera.distance() - 140.0f) / 260.0f, 0.0f, 1.0f);
    const float night = moodUniform_[15], mist = moodUniform_[19], rain = moodUniform_[39];  // (shaders.h kNight, kMist, kRain)
    bogThick_ = (1 - high) * (0.10f + 0.12f * std::max({night, mist, rain * 0.6f}));
    if (!(features_ & kBogFog) || !(features_ & kFilm) || bogThick_ < 0.004f || underwater_[0] > 0) return;
    const V3 t = camera.target();
    bogFocus_[0] = t.x, bogFocus_[1] = t.y;
    const auto off = [&](const std::array<float, 4>& b) { return std::hypot(b[0] - t.x, b[1] - t.y) - std::max(b[2], b[3]) * 1.3f; };
    for (const auto& b : bogs_)
        if (off(b) < 120 + camera.distance() * 3) bogsNear_.push_back(b);
    std::sort(bogsNear_.begin(), bogsNear_.end(), [&](const auto& a, const auto& b) { return off(a) < off(b); });
    if (bogsNear_.size() > 6) bogsNear_.resize(6);
}

void Renderer::retint(Owned& o, const std::vector<OwnerLook>& looks) {
    for (size_t k = 0; k < o.city.size() && (k + 1) * 13 <= o.data.size(); ++k) {
        if (o.city[k] >= looks.size()) continue;
        const V3& c = looks[o.city[k]].*o.tint;
        o.data[k * 13 + 10] = c.x;
        o.data[k * 13 + 11] = c.y;
        o.data[k * 13 + 12] = c.z;
    }
    if (o.batch) uploadMeshInstances(*o.batch, o.data);
}

void Renderer::setCityColours(const std::vector<OwnerLook>& looks, const std::vector<uint8_t>& keepsBare) {
    retint(ownedHouses_, looks);
    retint(ownedTowers_, looks);
    retint(ownedKeeps_, looks);
    // Each banner instance is 13 floats, its tint the last three.
    for (size_t k = 0; k < bannerCity_.size() && (k + 1) * 13 <= bannerData_.size(); ++k) {
        if (bannerCity_[k] >= looks.size()) continue;
        const V3& c = looks[bannerCity_[k]].flag;
        bannerData_[k * 13 + 10] = c.x;
        bannerData_[k * 13 + 11] = c.y;
        bannerData_[k * 13 + 12] = c.z;
    }
    std::vector<float> shown = bannerData_;
    for (size_t k = 0; k < bannerCity_.size() && k < bannerIsKeep_.size() && (k + 1) * 13 <= shown.size(); ++k)
        if (bannerIsKeep_[k] && bannerCity_[k] < keepsBare.size() && keepsBare[bannerCity_[k]]) shown[k * 13 + 7] = shown[k * 13 + 8] = shown[k * 13 + 9] = 0;
    uploadMeshInstances(banners_, shown);
}

void Renderer::setTerritory(const std::vector<uint8_t>& rgba, int cols, int rows, float strength) {
    territoryInfo_[2] = strength;
    if (rgba.size() < static_cast<size_t>(cols) * rows * 4 || cols <= 0 || rows <= 0) return;
    glBindTexture(GL_TEXTURE_2D, territoryTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, cols, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
}

}  // namespace illyria::game
