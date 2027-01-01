// The ports where the eight nations landed (sim conquest_ports.cpp): a timber pier out over the sea, laid bay by bay as long as the
// water asks, the nation's ship moored by it under a half-brailed sail in its colour, its stores on the beach. The meshes are
// made in code (meshes.cpp); the pier is where the sim's deck is, so a man who walks out along it stands on its boards.
#include <algorithm>
#include <cmath>

#include "meshes.h"
#include "renderer.h"

namespace illyria::game {

void Renderer::makePorts() {
    makeMeshBatch(portBays_, meshes::pierBay(), 0);
    makeMeshBatch(portPlanks_, meshes::gangplank(), 0);
    makeMeshBatch(portShips_, meshes::longship(), 0);
    makeMeshBatch(portCloth_, meshes::longshipCloth(), 0);
    makeMeshBatch(portCrates_, meshes::crate(), 0);
    makeMeshBatch(portBarrels_, meshes::barrel(), 0);
    for (MeshBatch* b : {&portBays_, &portCrates_, &portBarrels_}) b->masonry = MeshBatch::Masonry::Timber;
    portShips_.masonry = portPlanks_.masonry = MeshBatch::Masonry::Afloat;
    portCrates_.grounded = portBarrels_.grounded = true;
}

void Renderer::setPorts(const std::vector<PortView>& ports, float gameSeconds) {
    std::vector<float> bays, planks, ships, cloth, crates, barrels;
    const auto put = [](std::vector<float>& out, const V3& at, float yaw, float roll, float scale, const V3& tint) {
        // (About its own length first, then turned to lie along the pier.)
        const float cr = std::cos(roll / 2), sr = std::sin(roll / 2), cy = std::cos(yaw / 2), sy = std::sin(yaw / 2);
        out.insert(out.end(), {at.x, at.y, at.z, cy * sr, sy * sr, sy * cr, cy * cr, scale, scale, scale, tint.x, tint.y, tint.z});
    };
    for (size_t n = 0; n < ports.size(); ++n) {
        const PortView& p = ports[n];
        const Berth& b = p.berth;
        const V3 sea{std::cos(b.yaw), std::sin(b.yaw), 0};
        for (float at = 0; at < b.length - 0.1f; at += meshes::kPierBay) put(bays, b.foot + sea * at, b.yaw, 0, 1, V3{1, 1, 1} * (0.92f + 0.05f * static_cast<float>(static_cast<int>(at) / 2 % 3)));
        const ShipPose ship = shipAt(b, gameSeconds, portPhase(n), p.out);
        put(ships, ship.at, ship.yaw, ship.roll, 1, {1, 1, 1});
        put(cloth, ship.at, ship.yaw, ship.roll, 1, p.colour);
        if (p.plank) {
            // From her rail to the pier, tilted as the one lies over the other.
            const float hand = b.left ? 1.0f : -1.0f;
            const V3 rail = ship.point({Landing::kPlankX, 1.7f * hand, 1.36f});
            const float fall = b.foot.z + 0.05f - rail.z;
            put(planks, rail, hand > 0 ? ship.yaw : ship.yaw + 3.14159265f, std::atan2(fall, 2.1f), 1, {1, 1, 1});
        }
        for (size_t k = 0; k < p.goods.size(); ++k) put(p.goods[k].barrel ? barrels : crates, p.goods[k].at, b.yaw + 0.5f * static_cast<float>(k * 7 % 5), 0, p.goods[k].scale, {1, 1, 1});
    }
    uploadMeshInstances(portBays_, bays);
    uploadMeshInstances(portPlanks_, planks);
    uploadMeshInstances(portShips_, ships);
    uploadMeshInstances(portCloth_, cloth);
    uploadMeshInstances(portCrates_, crates);
    uploadMeshInstances(portBarrels_, barrels);
}

}  // namespace illyria::game
