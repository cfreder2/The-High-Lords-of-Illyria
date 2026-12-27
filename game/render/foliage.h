#pragma once

// Everything that grows, built in code: the picture of its leaves (one atlas), and the meshes that wear it: trees and
// bushes with real trunks, boughs and sprays of leaves; tufts of grass, ferns and flowers. A tree near the camera is its
// mesh; farther off it is a picture taken of that mesh (renderer_trees.cpp).

#include <cstdint>
#include <vector>

#include "illyria/game/gmath.h"

namespace illyria::game::foliage {

// Position (3), normal (3), colour (3) and place in the leaf atlas (2; u below zero: bark or stalk, its colour alone) per
// vertex, unindexed triangles. Trees are one unit high and in proportion, standing at the origin; bushes one unit high and
// about one in radius; ground cover in metres.
struct Mesh {
    static constexpr int kFloats = 11;
    std::vector<float> data;
    int vertexCount() const { return static_cast<int>(data.size() / kFloats); }
};

// The order is the picture order: the pines, the broadleaved trees, the bushes.
std::vector<Mesh> pines();   // spruce, tall fir, young bushy pine, dead snag
std::vector<Mesh> oaks();    // oak, broad oak, elm, autumn oak, birch, autumn birch, dead oak
std::vector<Mesh> bushes();  // round, berry, dark thorn, reeds (variant 3)

// Ground cover: normals up, so it lights like the ground it grows from. Colour (2, 2, 2) marks petals, which the shader
// colours per plant.
Mesh grassClump();  // cards of many blades: the mass of the meadow
Mesh grassBlades(); // curved blades one by one, for the ground close to the camera
Mesh flowers();
Mesh fern();

// The atlas: kCols x kRows square cells. Red, green and blue multiply the mesh's colour (1 at kTone); alpha is where the
// leaf is. `levels` holds each mipmap, every one's alpha scaled so that as much of the cell passes the half-way test as
// in the first: a crown does not thin with distance.
struct Atlas {
    static constexpr int kCell = 512, kCols = 4, kRows = 2;
    static constexpr float kTone = 0.7f;
    int width = kCell * kCols, height = kCell * kRows;
    std::vector<std::vector<uint8_t>> levels;
};
Atlas leafAtlas();

}  // namespace illyria::game::foliage
