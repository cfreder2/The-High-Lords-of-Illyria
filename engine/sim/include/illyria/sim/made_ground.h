#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "illyria/sim/region.h"

namespace illyria::sim {

// Ground made to a description, for a set piece (the tactics lab's scenarios, game/src/lab/ground.cpp; tests): level grass
// `metres` square but for what is listed, in whole metres from its middle. x runs along the fight, from side A's end to
// side B's; y across it. All of it data: the game can build the same ground from the same description (makeGround).
struct MadeGround {
    // A stretch of one kind of ground (a wood, mud, a swamp, shallows): the box x0..x1, y0..y1.
    struct Patch {
        Ground ground = Ground::Forest;
        int32_t x0 = 0, x1 = 0, y0 = -kAcross, y1 = kAcross;
    };
    // A slope rising toward +x from x0 to x1, level before it and (at its top's height) after it: `per1000` metres of rise
    // in a thousand of run (125: 1 in 8). Slopes add.
    struct Slope {
        int32_t x0 = 0, x1 = 0, per1000 = 0;
    };
    std::vector<Patch> patches;
    std::vector<Slope> slopes;
    int32_t metres = 320;
    static constexpr int32_t kAcross = 1000;  // (a patch right across the field: y0, y1 left as they are)
    bool flat() const { return patches.empty() && slopes.empty(); }
};

// The region of that description: Region::fromGround's bare ground (no water surface, roads or scenery; a wood is its
// ground, which is what hides men and stops arrows: World::inWoods). Its middle is at (metres / 2, metres / 2).
std::shared_ptr<const Region> makeGround(const MadeGround& g);

// The same ground laid over the middle of a window of the continent (a set piece fought in a battle: the tactics lab on
// the title menu), so that what is drawn round it is the game's own country. Inside the square of `g.metres` the land is
// level at the height of the window's middle but for g's slopes, its ground is g's (grass, and the patches), and nothing
// stands on it (no tree, rock, house, road or water); over `kLaidMargin` metres outside it the heights run back into the
// window's own. The middle of the made ground is the middle of the window.
inline constexpr int32_t kLaidMargin = 48;
std::shared_ptr<const Region> laidGround(const Region& window, const MadeGround& g);

// Ground shaped round a match's flag (King of the Hill's sites: game/src/mode_koth_sites.cpp) over a window of the
// continent, the same for every side. Within `radius` metres of the window's middle the land is the window's own made
// alike under every one of `images` (each height the mean of the window's heights at the point's images, each cell's
// ground the kind most of its images have, each tree, bush and rock of the window repeated at every image of one), its
// relief kept by reliefPct (and open, flat grass about the middle: `open`); on it every feature below is laid at every image (an image that lays a feature where another
// already lies it is skipped). Over `margin` metres more it eases back into the window's land. Nothing of a town, a road, a
// river or a bridge of the window may lie on it: the place is chosen clear of them. Distances are whole metres from the
// middle (x east, y north), heights centimetres; integers and Fixed only, so every peer makes the same ground.
struct SiteGround {
    // A linear map in thousandths, (x, y) to ((xx x + xy y) / 1000, (yx x + yy y) / 1000): a turn about the middle, or a mirror.
    struct Image {
        int32_t xx = 1000, xy = 0, yx = 0, yy = 1000;
    };
    // A shape: an ellipse rx by ry metres (a box, with `box`) about (x, y), its rx along (dx, dy) (thousandths), its edge
    // made ragged by up to `ragged` percent of its size (noise in its own frame, so every image of it is alike).
    struct Shape {
        int32_t x = 0, y = 0, rx = 10, ry = 10, dx = 1000, dy = 0;
        bool box = false;
        int32_t ragged = 0;
    };
    // A rise (rise < 0: a hollow): `rise` cm at the middle, falling smoothly to nothing at the edge, level over the inner
    // topPct of it. `isle`: the land is raised to the water's level plus that, above a shallows' bed (laid after the water).
    struct Rise {
        Shape at;
        int32_t rise = 0, topPct = 0;
        bool isle = false;
    };
    // Water: the bed `depth` cm under the site's water level, shoaling to the land over `shore` metres at the edge (a bank
    // of a fifth beyond it). `ford`: inside it the bed is raised to `depth` instead (a shoal across deeper water; laid after it).
    struct Water {
        Shape at;
        int32_t depth = 80, shore = 6;
        bool ford = false;
    };
    // Ground of a kind (a wood, mud, a bog); a wood grows its trees on a 5 m grid of its own.
    struct Patch {
        Shape at;
        Ground ground = Ground::Forest;
    };
    // A clearing: nothing grows or lies within `r` of (x, y).
    struct Clear {
        int32_t x = 0, y = 0, r = 10;
    };
    // A wall (a ruin's): from a to b, `thick` cm, `top` cm over the lower ground at its ends.
    struct Wall {
        int32_t ax = 0, ay = 0, bx = 0, by = 0, thick = 90, top = 250;
    };
    // A stone standing alone (a pillar, a boulder, a rock): radius and height in cm.
    struct Stone {
        Obstacle::Kind kind = Obstacle::Kind::Boulder;
        int32_t x = 0, y = 0, radius = 80, height = 120;
    };
    // A timber bridge across its middle at (x, y) along (dx, dy): its deck `halfSpan` metres either way level at `deck` cm
    // over the water, then a ramp of `ramp` metres down to the land at each end, `halfWidth` metres either side.
    struct Bridge {
        int32_t x = 0, y = 0, dx = 1000, dy = 0, halfSpan = 14, halfWidth = 3, deck = 110, ramp = 8;
    };
    std::vector<Image> images;  // the identity first
    int32_t radius = 300;
    int32_t margin = kLaidMargin;
    // The land's level is the mean of the window's over the site; its relief is kept by reliefPct beyond `open` metres of
    // the middle, eased off to none within half that, where the ground is open grass (no wood, bog or tree of the window's).
    int32_t reliefPct = 100;
    int32_t open = 0;
    int32_t waterCm = -30;  // the water's level, from the land at the middle
    std::vector<Rise> rises;
    std::vector<Water> waters;
    std::vector<Patch> patches;
    std::vector<Clear> clears;
    std::vector<Wall> walls;
    std::vector<Stone> stones;
    std::vector<Bridge> bridges;
};
// The window with the site laid over its middle. Its walls are the window's and then the site's, its decks likewise:
// `laid`, when given, gets where the site's begin.
struct SiteLaid {
    size_t wallsFrom = 0, decksFrom = 0;
};
std::shared_ptr<const Region> siteGround(const Region& window, const SiteGround& g, SiteLaid* laid = nullptr);

}  // namespace illyria::sim
