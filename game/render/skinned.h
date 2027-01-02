#pragma once

// A soldier as a model that moves (tools/models/soldiers/export3d.py writes the file): its levels of detail, and every
// clip as poses, a 3x4 matrix a bone. Which clip he plays, and the moment of it, is
// chosen by name (motion.h); between two poses, and from one clip into the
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
    float stride = 0;  // metres of ground a loop covers (0: not given)
    float lands = -1;  // seconds in at which the blow lands or the missile leaves (<0: not given)
    bool standing = false;  // his idle, or one of the ways he stands about (Model::stands, fidgets): gone into and out of without haste
};

struct Lod {
    std::vector<uint8_t> vertices;
    std::vector<uint16_t> indices;
};

// What of a body a bone carries: what a blade takes off and a blast throws. A beast's forelegs are its arms and its hind
// legs its legs; what a rider sits on has numbers of its own (tools/models/soldiers/carve.py writes them).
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
    std::vector<float> above;  // a bone: how much of a lean of his body it takes, 0 at his feet .. 1 from his ribs up; empty: he goes on all fours, or sits a horse
    // How he passes the time at his ease (tools/models/soldiers/stands.py): the clips he may stand in, and what he does now and then, once over. Empty: his idle.
    std::vector<int> stands, fidgets;
    // His hair (tools/models/soldiers/hair3d.py): its middle, about which it is cropped, and whether he has a choice of how to wear it.
    float hairMid[3] = {0, 0, 0};
    bool skinned = false;  // his skin is marked, for colouring it
    bool styled = false;
    // A man's hands and feet, his right (0) and his left, as he was modelled (study); not `handed`: he has other bones than a man's.
    struct Limb {
        float wrist[3], grip[3], along[3], fingers[3];  // the middle of his fist, the way a shaft goes through it (out by the thumb), and his knuckles' way
        float ankle[3];
        int fingersTo;  // the last of the bones of his fingers, which follow his hand's
    } limbs[2] = {};
    std::vector<int> mate;  // a bone of his left hand's fingers: the same of his right's
    bool handed = false;
    bool looseLeft = false;    // his left arm holds nothing his right does, so that it may swing as it likes

    bool empty() const { return lods.empty(); }
    // The clip of that name, or what stands in for it (motion::fallbackOf); -1 if neither.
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
    float fade = 0;             // ... and how long that takes him
    float yaw = 0;
    bool seen = false;
};
constexpr float kFade = 0.14f;      // seconds from one clip into the next
constexpr float kShift = 0.5f;      // ... and from one way of standing into another
constexpr float kTurn = 0.09f;      // his drawn facing follows his true one with this time constant
// He is now `at` seconds into `clip`, facing `yaw`, `dt` later.
void advance(Memory& m, const Model& model, int clip, float at, float yaw, float dt);
// His pose, blended. `scratch` is reused between men.
void pose(const Model& model, const Memory& m, float* out, std::vector<float>& scratch);

// What makes one man's carriage his own: laid over whatever pose his kind's clip gives him, so that no two of a squad walk
// alike. Angles in degrees; all of it by his own number (mannerOf), the same all his life.
struct Manner {
    float size = 1;                 // of all of him
    float lean = 0, side = 0;       // his trunk: forward, and to a side
    float sway = 0, swagger = 0;    // over each foot in turn, and his shoulders against his hips
    float nod = 0, tilt = 0;        // his head: down, and to a side
    float looks = 0;                // how far round he looks about him
    float toes = 0;                 // turned out
    float swing = 0, splay = 0;     // a free arm: further with each step, and held off from his side
    float uneven = 0;               // one step longer in the taking than the other
    float phase = 0;                // of a stride: where in it he begins
    float turn = 0;                 // how far off his front he stands at his ease, to his left
};
Manner mannerOf(uint32_t id);
// How he bears himself now. `stirring`: 0 at a stroke or a fall, which are his clip's own .. 1 going about.
struct Bearing {
    float stirring = 0;
    float beat = 0;                 // through his stride, 0 .. 1; -1: standing
    float going = 1;                // 0 standing .. 1 on his way
    float blown = 0, hurt = 0;      // out of breath; wounded: 0 .. 1
    float now = 0;                  // seconds, for looking about
};
void carry(const Model& model, const Manner& own, const Bearing& b, float* pose);
// Digging. His spade, in his own axes (x before him, y to his left, z up): its edge, the butt of its shaft, which way the
// hollow of its blade faces, and how much earth is on it, 0 .. 1.
struct Spade {
    float edge[3] = {0.7f, 0, 0}, butt[3] = {0, 0, 1}, face[3] = {0, 0, 1};
    float load = 0;
};
constexpr float kThrown = 0.70f;  // of a stroke: the earth leaves the blade
// `beat` of the way through a stroke, 0 .. 1: he drives it in with his weight, bears down on the shaft, lifts with his legs
// and throws to his left (`side` 1) or his right (-1), both hands on it and his feet where they were. `rest`: 0 at work ..
// 1 standing by, leaning on it. Laid over `pose` by `share`. False, and nothing done, if he has not a man's bones.
bool delve(const Model& model, float beat, float rest, float side, float share, float* pose, Spade& spade);
// A giant and his boulder, `radius` across its half: `beat` 0 stooped to it on the ground before him .. 0.7 over his head .. 1
// as it leaves him .. 1.4 his arms come down after it. Both hands on it, his feet where they were. Laid over `pose` by
// `share`; `ball` is its middle in his own axes. False, and nothing done, if he has not a man's bones.
bool heave(const Model& model, float beat, float radius, float share, float* pose, float* ball);
// Hauling on a rope that comes down to him from before him, hand over hand: `beat` through one pull of each hand. `hand`: where
// the rope leaves his upper hand.
bool haul(const Model& model, float beat, float share, float* pose, float* hand);
// Where in his clip a man is who favours one leg, `share` of the way through its loop (0 .. 1).
float limping(float share, float uneven);

// What a man at his ease is doing `now`, by his own number: one of his stands, held a while, then perhaps a fidget, then
// another. `wary` (a foe about): his idle. No two of a rank keep time.
struct Stance {
    int clip = -1;
    float at = 0;
};
Stance standing(const Model& model, uint32_t id, float now, bool wary);

// The level drawn for a man so many pixels tall.
int lodFor(float pixels);
constexpr int kCrowd = 3;  // the level for men a few pixels tall (tools/models/soldiers/lods3d.py makes it and the one before)

}  // namespace illyria::game::skinned
