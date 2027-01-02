#pragma once

#include <functional>
#include <vector>

#include "illyria/game/gmath.h"

namespace illyria::game {

// Low-poly meshes built in code: interleaved position (3), normal (3) and
// colour (3) per vertex, unindexed triangles. Each is modelled in a unit
// space that instance transforms scale to size:
//   trees, bushes, rocks: base at the origin, height 1, roughly radius 1
//   house: footprint [-1, 1] x [-1, 1], walls 1 high, roof above
//   capsule: along x from -0.5 to 0.5, radius 0.5; sphere: radius 0.5
//   wall: [-1, 1] x [-1, 1], 1 high, with merlons above; tower: radius 1, walls
//   1 high under a cone roof; banner: a pole 1 high with a flag along +x
//     (its cloth vertices carry their place on it as colour, see banner())
//   ruin, temple, sage tower: whole buildings about 1 across
struct Mesh {
    std::vector<float> data;
    int vertexCount() const { return static_cast<int>(data.size() / 9); }
};

namespace meshes {
// Several shapes, so no field of rocks is a row of clones. (What grows: foliage.h.)
std::vector<Mesh> rockVariants();   // blob, slab, shard, cluster
Mesh stump();                       // a stump with its fallen top: base at origin, ~1 across
// A catapult's boulder: a rough ball of granite about its own middle, radius about 0.5 (lumps and worn flats; its surface is boulderSurface's). An instance's tint is its tone, its blood and its mud.
Mesh boulder();
// A powder keg standing on end about its own middle, 1 high and about 0.8 across: staves bulging between iron hoops.
Mesh keg();
// A satchel charge standing on its foot, about 0.8 wide and 0.75 high: a fat leather bag, its flap buckled down over the powder,
// a strap round it and a cord fuse standing out of its top, whose end is at (0.10, 0.02, 0.98).
Mesh satchel();
// A tuft of heather, its root at the origin, about 1 high and 1 across: wiry stems, green only or in flower.
Mesh heather(bool flower);
// A digger's spade along x, its edge at the origin and its butt at kSpadeLong, the hollow of its blade up.
constexpr float kSpadeLong = 1.36f;
Mesh spade();
// A felled trunk about its own middle: along x from -1 to 1, radius 1 (scaled to its length and girth), sawn ends.
Mesh trunk();
Mesh house();
// A standing stone: a shaft of radius 1, its foot flaring to kPillarFoot (an
// obstacle's radius is its foot's, so it is drawn scaled by 1 / kPillarFoot).
inline constexpr float kPillarFoot = 1.3f;
Mesh pillar();
Mesh capsule();
Mesh sphere();
Mesh wall();
Mesh tower();
// Castle pieces (stone; the mesh shader lays masonry over them):
//   curtain: a wall section [-1, 1] x [-1, 1], walk at z = 1 (its parapet
//     is drawn as blocks, where the sim puts the merlons)
//   block: a stone block [-1, 1] x [-1, 1] x [0, 1]
//   drum: a round tower radius 1, 1 high, crenellated, no roof
//   keep: a square keep [-1, 1]^2, 1 high, battlements and corner turrets
//   ramp: a stair of kRampSteps treads rising along x from z = 0 at x = -1
//     to z = 1 at x = 1, [-1, 1] across; its sides run on a little below
//     z = 0
Mesh curtain();
Mesh block();
// A piece of a gallery round a tower, `width` metres from the tower's face out.
Mesh gallery(float width);
Mesh drum();
Mesh keep();
Mesh ramp();
inline constexpr int kRampSteps = 28;
//   gate: two timber doors banded with iron across x in [-1, 1] (+y outward),
//     z from 0 to 1; broken: battered in, hanging and strewn in the passage
Mesh gate(bool broken);
// One leaf of the doors, hinged at the origin (the swinging gate: Renderer::uploadGates).
Mesh gateLeaf(bool right);
Mesh banner();
// The banner in two, for a flag that can rise and fall (a capture point, a
// match's flags, the banners rising over the conquest's towns): its pole (as
// banner's, z from 0 to 1) and its cloth (as banner's, flying along +x from
// x = 0.012 to 0.52 and hanging from its top edge at z = 0 to
// -kBannerClothDrop). Scale both alike: the cloth is 0.508 long to the scale.
inline constexpr float kBannerClothLength = 0.508f, kBannerClothDrop = 0.33f;
Mesh bannerPole();
Mesh bannerCloth();
Mesh ruin();
Mesh temple();
Mesh sageTower();
// What stands about a town's houses, drawn and not solid (a man walks through them): each in metres on the ground at
// its own origin. A well; split logs stacked against a wall at x = 0; a cart tipped on its shafts; a market stall
// under an awning; a run of post and rail from x = -1 to 1; a barrel.
Mesh well();
Mesh woodpile();
Mesh cart();
Mesh stall();
Mesh fence();
Mesh barrel();
// What a town's buildings wear (docs/BUILDING_TREES.md): against a wall at y = 0, out of it along +y, in metres; all of it flat
// on the wall or over a man's head, for nobody walks into it.
Mesh wallTargets();   // three archery targets
Mesh wallTack();      // stable half doors, a hay rack
Mesh wallForge();     // a smith's rack of tools under a lean-to roof
Mesh wallWheels();    // wheels and planks leaning
Mesh wallArms();      // shields and crossed spears
Mesh wallAwning();    // a striped awning, x from -1 to 1
Mesh wallBanner();    // a long cloth hung from z = 0 down to -1, white (tinted)
Mesh wallHoarding();  // a timber gallery, x from -1 to 1
// A fallen trunk along x from -1 to 1, radius 1 (scale: half length, girth, girth).
Mesh log();
// A tree burnt and fallen: a charred trunk lying along +x from its foot at the origin, one unit long and one unit of
// girth (scale x by the tree's height, y and z by its foot's radius), bent a little, its top broken off, with the
// stubs of its boughs and the flare of its roots; black, with grey ash on its upper side.
Mesh charredTrunk();
// The roots of a tree a blast has thrown down, torn out with the earth on them: its trunk runs to +x from the origin, a quarter
// of a metre up. (The tree itself is its own standing mesh laid down: renderer_fire.cpp.)
Mesh tornRoots();
// Timber works (sim world_works.cpp), in metres, +y toward the foe, the ground at z = 0: a palisade run 6 m long along x
// (and its stumps, broken), abatis 5 m long (and what is left of it), a watchtower 3 m square with its platform at 6 m, a
// barricade 11 m across a gateway, a ballista for a tower's top; and a timber piece along x from -1 to 1 (beams, planks
// and splinters, scaled).
Mesh palisade();
Mesh palisadeStumps();
Mesh abatis();
Mesh abatisCleared();
Mesh watchtower();
Mesh barricade();
Mesh ballista();
Mesh timberPiece();
// A conquest boat: a timber hull along x from -1 (stern) to 1 (bow), beam
// about 0.5, the waterline at z = 0, a mast to z = 1.5. The sail is its own
// mesh in white, to tint with the side's colour; same unit space.
Mesh ship();
Mesh sail();
// A timber pier running along x from 0 (the shore) to 1, [-1, 1] across, its
// deck top at z = 0 on piles reaching down to z = -1.
Mesh pier();
// A landing place's (renderer_ports.cpp), in metres. A length of its pier, kPierBay long from x = 0 out, 3.4 across, its boards'
// top at z = 0 on piles that go deep; the ship that lies by it, 16 long about the origin, bow to +x, the waterline at z = 0;
// what of her is in her nation's colours (sail, shields, streamer), in white to be tinted; a crate, corded, a pace and more wide.
constexpr float kPierBay = 2.0f;
Mesh pierBay();
Mesh gangplank();  // two boards and their cleats, 2.2 m along y
Mesh longship();
Mesh longshipCloth();
Mesh crate();
// Ground cover, in metres (not scaled to unit size). All normals point up so
// they light like the ground they lie on.
Mesh pebbles();
Mesh twigs();
// A whole bridge in world coordinates (drawn with an identity instance): a
// stone road bridge on arches and piers, or a timber footbridge on piles; level over the water, a ramp of the given
// length down to the height `end` at each end (Continent::Crossing).
// The deck runs from centre - dir * halfSpan to centre + dir * halfSpan, its
// top at deck; ground(x, y) gives the bed and banks below.
void bridge(Mesh& out, V3 centre, V3 dir, float halfSpan, float halfWidth, float deck, float rampBehind, float rampAhead, float endBehind, float endAhead, bool foot,
            const std::function<float(float, float)>& ground);
}  // namespace meshes

}  // namespace illyria::game
