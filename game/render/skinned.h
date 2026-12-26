#pragma once

// A soldier as a model that moves (tools/sprites/tripo/export3d.py writes the file): its levels of detail, and every
// clip as poses, a 3x4 matrix a bone. The clips have the names and the seconds of the type's sprite sheet
// (sprite_clips.h), so whatever chooses a sheet's frame chooses the pose; between two poses, and from one clip into the
// next, he is blended. No GL here (renderer_soldiers.cpp draws it): tests/test_skinned.cpp checks it natively.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace illyria::game::skinned {

constexpr int kMaxBones = 176;  // (a rider and his horse are 108; a winged horse, a bone a feather, 171)
constexpr int kVertexBytes = 28;  // f32 pos[3], s8 normal[4], u16 uv[2], u8 bone[4], u8 weight[4]
constexpr int kPoseFloats = 12;   // a bone's matrix, by rows

struct Clip {
    std::string name;
    int first = 0, poses = 0;
    float seconds = 1;
    bool loop = false;
    float stride = 0;  // metres of ground a loop covers (0: not given; his sheet has it)
    float lands = -1;  // seconds in at which the blow lands or the missile leaves (<0: not given)
};

struct Lod {
    std::vector<uint8_t> vertices;
    std::vector<uint16_t> indices;
};

// What of a body a bone carries: what a blade takes off and a blast throws. A beast's forelegs are its arms and its hind
// legs its legs; what a rider sits on has numbers of its own (tools/sprites/tripo/carve.py writes them).
enum Part : uint8_t {
    kTrunk, kHead, kUpperArmL, kForearmL, kUpperArmR, kForearmR, kThighL, kShinL, kThighR, kShinR, kWingL, kWingR, kTail,
    kMount, kMountHead, kMountLegs,  // the mount's four legs, upper then lower: 15 .. 22 (a spider's other four, if it has no mount)
    kWeapon = 23, kShield = 24, kParts = 25
};
constexpr uint32_t bit(int part) { return 1u << part; }

struct Cut {
    uint8_t part = kTrunk;
    uint8_t root = 0;          // the bone its part begins at
    float joint[3] = {0, 0, 0};  // where that part is cut from the rest, in the rest pose
};

// A piece of a body, some of its parts, lying as it was modelled: its middle, and its axes from the longest to the shortest.
struct Piece {
    int vertices = 0;
    float centre[3] = {0, 0, 0};
    float axes[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    float half[3] = {0, 0, 0};
};

// A place on the skin an arrow may stand in.
struct Skin {
    float at[3], normal[3];
    uint8_t bone = 0, part = kTrunk;
};

struct Model {
    int bones = 0;
    float height = 0;  // metres
    std::vector<Clip> clips;
    std::vector<Lod> lods;     // the finest first
    std::vector<float> poses;  // pose x bone x kPoseFloats

    std::vector<Cut> cuts;     // a bone; empty in a file from before they were kept (version 2): nothing comes off him
    uint32_t parts = 0;        // those he has (bit)
    float girth[kParts] = {};  // metres: how thick each part is where it is cut
    int rootOf[kParts] = {};   // the bone each begins at
    std::vector<Skin> skin;

    bool empty() const { return lods.empty(); }
    // The clip of that name, or what a sheet would play for it (sprites::fallbackOf); -1 if neither.
    int find(std::string_view name) const;
    // The pose `at` seconds into a clip, blended from the two about it: bones x kPoseFloats floats.
    void sample(int clip, float at, float* out) const;
};

// False (and `out` empty) if the bytes are not such a file, whole and in range.
bool parse(const uint8_t* data, size_t bytes, Model& out);

// The part a part hangs from, -1 if from nothing (the trunk, a mount's barrel, what he holds).
int hangsFrom(const Model& model, int part);
// A part and all that hangs from it.
uint32_t limb(const Model& model, int part);
// Leaves only the parts in `keep` of a pose: every other bone is drawn to a point at the cut nearest it, so that what it
// carried closes the stump (kSoldierVs reddens it).
void carve(const Model& model, uint32_t keep, float* pose);
// The measure of a piece, before the model's vertices are let go.
Piece measure(const Model& model, uint32_t parts);
// A pose of the piece alone, as modelled but turned by `r` (rows) and with its middle at the origin.
void piecePose(const Model& model, const Piece& piece, uint32_t parts, const float r[3][3], float* pose);
// What is cut from him by the sim's word for it (0 arm, 1 leg, 2 head), the side and the joint by `pick`: the same for the body and for the part that flies.
uint32_t severed(const Model& model, int kind, uint32_t pick);

// What is remembered of a soldier between frames, so that he goes from one clip into the next.
struct Memory {
    int clip = -1, from = -1;
    float at = 0, fromAt = 0;   // seconds into each
    float since = 0;            // since he left `from`
    float yaw = 0;
    bool seen = false;
};
constexpr float kFade = 0.14f;      // seconds from one clip into the next
constexpr float kTurn = 0.09f;      // his drawn facing follows his true one with this time constant
// He is now `at` seconds into `clip`, facing `yaw`, `dt` later.
void advance(Memory& m, const Model& model, int clip, float at, float yaw, float dt);
// His pose, blended. `scratch` is reused between men.
void pose(const Model& model, const Memory& m, float* out, std::vector<float>& scratch);

// The level drawn for a man so many pixels tall, or -1: too small, he stays a sprite.
int lodFor(float pixels);

}  // namespace illyria::game::skinned
