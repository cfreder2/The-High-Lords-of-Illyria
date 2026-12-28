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
    for (const Flag& f : flags) {
        push(poles, f.base, kFlyYaw, {f.height * f.girth, f.height * f.girth, f.height}, {1, 1, 1});
        const float s = f.size / meshes::kBannerClothLength, drop = meshes::kBannerClothDrop * s;
        // Its top edge: under the collar when fully raised, its foot on the ground when down.
        const float top = f.height * 0.93f;
        const float z = drop + (top - drop) * std::clamp(f.raised, 0.0f, 1.0f);
        push(cloths, f.base + V3{0, 0, z}, kFlyYaw, {s, s, s}, f.colour);
    }
    uploadMeshInstances(poles_, poles);
    uploadMeshInstances(cloths_, cloths);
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
