#pragma once

// The dead of the 3D soldiers fall by themselves: each part of a body (skinned::Part) is a stiff piece hung from the next at
// the joint a blade would cut, let go in the pose he died in with the way he was going and the blow on top, and left to
// the ground. So no two fall alike, a body lies over a bank as a body does, and a rider comes off his horse. Presentation
// only: the simulation neither knows nor cares. No GL here: tests/test_ragdoll.cpp checks it natively.

#include <functional>
#include <vector>

#include "illyria/game/gmath.h"
#include "skinned.h"

namespace illyria::game::ragdoll {

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

// How a model's body is put together: worked out once, while its vertices are still at hand.
struct Rig {
    struct Point {
        int bone;
        V3 at;  // in the rest pose
    };
    struct Body {
        int part = 0;
        int up = -1;     // the body it hangs from (always an earlier one); -1: loose
        int root = 0;    // the bone whose joint it hangs by
        int frame = 0;   // the bone that carries most of it: how the whole of it is turned
        V3 joint;        // in the rest pose
        std::vector<Point> points;  // its outermost places: what touches the ground
    };
    std::vector<Body> bodies;
    std::vector<int> bodyOf;  // by bone
    bool upright = false;     // stands on two legs: knees, elbows and hips bend the way a man's do
    float height = 0;
};
Rig rigOf(const skinned::Model& model);

// The height of what lies under a place.
using Floor = std::function<float(const V3&)>;

struct Blow {
    V3 going;           // how he was moving, or was thrown: metres a second
    V3 way;             // the blow's travel, unit length (nothing: he just drops)
    float push = 0;     // metres a second at the height of his chest
    float tone = 0;     // 0 a sack .. 1 stiff as a board for his first moments
    uint32_t seed = 0;
    bool lives = false; // thrown, not killed: he keeps close to where the simulation has him, for he is to get up there
};

class Doll {
public:
    // Let go in `pose` (model space, facing yaw, feet at `feet`). The parts in `gone` are no longer his.
    void start(const Rig& rig, const std::vector<float>& pose, const V3& feet, float yaw, uint32_t gone, const Blow& blow);
    // `dt` seconds on. `toward`: where the simulation has him; he is drawn to it when he strays.
    void step(float dt, const Floor& floor, const V3& toward);
    // His bones, by the axes of the world from `middle()`.
    void pose(float* out) const;
    V3 middle() const { return bodies_.empty() ? feet_ : bodies_[0].x; }
    bool started() const { return !base_.empty(); }
    bool asleep() const { return asleep_; }
    float age() const { return age_; }
    // For the tests: how far the furthest joint has come apart, and the deepest any point of him is under the floor.
    float parted() const;
    float buried(const Floor& floor) const;

private:
    struct Body {
        V3 x, v, w;            // the middle of its mass; how it goes and turns
        Quat q;                // turned since he was let go
        V3 from;               // its middle then
        float inv = 1;         // one over its mass
        float turn[3][3] = {}; // the inverse of its inertia, by its own axes
        int up = -1, part = 0;
        V3 mine, his;          // the joint, from its own middle and from the other's
        Quat rest;             // its turn against the other's, over that of the rest pose, when he was let go
        V3 lo, hi, flex;       // how far it may turn at the joint, about its bending axis and the two across it
        Quat upRest;
        std::vector<V3> points;
        std::vector<float> sunk;  // how deep each was when he was let go (a foot on a bank): let out of it slowly
        float clear = 0;       // a rider: how near the middle of his horse he sat (no nearer is he let)
        V3 px;                 // before the step
        Quat pq;
        V3 normal{0, 0, 1};    // the ground's under it
        bool hit = false;      // on it, this step
        V3 along;              // a weapon: the way it is long, by its own axes; half its length
        float reach = 0;
        int hand = -1;         // ... the forearm that holds it still, until `grip` seconds, and where: from its middle, and from the arm's
        float grip = 0;
        V3 held, palm;
    };
    void substep(float h, const Floor& floor, const V3& toward);
    std::vector<Body> bodies_;
    std::vector<int> bodyOf_;
    std::vector<float> base_;  // his bones as he was let go, by the world's axes from his feet; asleep: as he lies
    V3 trunk_{0, 0, 1};        // from his hips to his neck, as he was let go
    V3 lean_;                  // which way he goes over, on two legs (nothing: a beast)
    V3 feet_, along_;          // where he stood, and which way he faced
    float age_ = 0, still_ = 0, tone_ = 0, scale_ = 1, barrel_ = 0;
    int mount_ = -1;
    bool asleep_ = false, lives_ = false, touched_ = false;
    V3 last_, pace_;           // where the simulation last had him, and how fast that goes: the living keep up with it
    float landed_ = 0;         // his age when he was last clear of the ground: he only comes to rest on it
};

// A man getting up: `t` 0 as he lay (`lying`: his bones by the world's axes from `from`) .. 1 as he stands (`standing`: model
// space, facing yaw, feet at `feet`), by way of his hands and knees if he goes on two legs. Whatever of him is lowest is on
// the ground all the while. `out`: his bones by the world's axes from `feet`.
void rise(const Rig& rig, const float* lying, const V3& from, const float* standing, const V3& feet, float yaw, float t, const Floor& floor, float* out);

// Turns a pose bodily so that what lay on level ground lies on ground with this normal, `lift` higher.
void tilt(float* pose, int bones, const V3& normal, float lift);

}  // namespace illyria::game::ragdoll
