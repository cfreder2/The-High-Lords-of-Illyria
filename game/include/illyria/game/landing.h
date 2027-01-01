// How a Conquest opens (docs/STORY.md, "The eight lords"): the lord's ship comes in to its pier with the band aboard, close to,
// the lord speaks to the men, and they file off down the plank, along the pier and up the beach to where the simulation has
// them standing. It is only a picture: the simulation has the band ashore from its first tick, and this says where each man is
// drawn meanwhile (Battle::stage), where the ship is, and what the camera looks at. Pure: no clock, no renderer.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "illyria/game/gmath.h"

namespace illyria::game {

// A pier and the ship's berth by it, in the battle's metres.
struct Berth {
    V3 foot;            // the pier's foot on the shore, at its deck's height
    float yaw = 0;      // the way it runs out to sea
    float length = 0;
    float water = 0;    // the sea's height at it
    bool left = true;   // the ship lies on its left hand, looking out to sea
};

// Where the ship rides: her bow to the land, a hand up and down, a slow roll; `out` metres short of her berth.
struct ShipPose {
    V3 at;
    float yaw = 0, roll = 0;
    // A point of her own (x to the bow, y to her left, z up from the water) in the world.
    V3 point(const V3& own) const;
};
inline float portPhase(size_t port) { return static_cast<float>(port) * 1.7f; }  // (no two rise together)
ShipPose shipAt(const Berth& b, float seconds, float phase, float out = 0);

// What a lord says, coming in: three lines, and the order that sends the men ashore ("{village}" and "{way}" are filled in).
struct LandingSpeech {
    const char *who, *of;
    std::array<const char*, 4> lines;
    bool ashore = false;  // he does not come with the ship: he is waiting for it on the pier
};
const LandingSpeech& landingSpeech(int faction);
const char* landingVoice(int faction);  // his recordings' name

class Landing {
public:
    struct Man {
        uint32_t id = 0;
        bool lord = false;
        float radius = 0.4f;
        V3 home;            // where he stands when it is over
        float homeYaw = 0;
    };
    struct Place {
        V3 at;
        float yaw = 0;
        bool moving = false;
    };
    struct Shot {
        V3 centre;
        float distance = 10, yaw = 0, pitch = 0.2f;
    };
    using Ground = std::function<float(float x, float y)>;

    // `last`: the view the game begins with.
    Landing(const Berth& berth, std::vector<Man> men, int faction, const std::string& village, const std::string& way, const Shot& last);

    void step(float seconds) { t_ += seconds; }
    float seconds() const { return t_; }
    bool over() const { return t_ >= glideFrom_ + kGlide; }
    float shipOut() const;     // metres short of the berth
    float shipSpeed() const;   // metres a second, coming in
    ShipPose ship(float clock, float phase) const { return shipAt(berth_, clock, phase, shipOut()); }
    const Berth& berth() const { return berth_; }
    // How far the fog of the unseen land is lifted: a ship at sea has a sky over it. It falls again as the view goes up.
    float fogLift() const;
    const Shot& last() const { return last_; }
    bool plank() const;        // the gangplank is down
    // The line being said (-1: none), the words, and how far in or out it has faded (0 to 1).
    int line() const;
    const std::string& words(int line) const { return lines_[static_cast<size_t>(line)]; }
    float shown() const;
    const LandingSpeech& speech() const { return *speech_; }
    const char* voice() const;  // whose recordings (landingVoice)

    const std::vector<Man>& men() const { return men_; }
    // Where man i is drawn. `clock`, `phase`: as shipAt's, for he rides with her.
    Place place(size_t i, float clock, float phase, const Ground& ground) const;
    Shot shot(float clock, float phase) const;

    static constexpr float kSail = 12, kSpeechAt = 3.5f, kGlide = 5, kPace = 2.9f, kApart = 0.38f;
    // Where along her the plank lies, and the end of the pier it comes down on.
    static constexpr float kPlankX = 3.6f;

private:
    std::vector<V3> path(size_t i, const ShipPose& ship, const Ground& ground) const;
    V3 onPier(float out, float left) const;
    float plankOut() const { return berth_.length - 8.5f - kPlankX; }

    Berth berth_;
    std::vector<Man> men_;
    std::vector<V3> spots_;        // each man's place aboard (her own metres); the lord's in the bow
    std::vector<float> leaves_;    // when each steps off; at once for one there was no room for: he is ashore already
    std::vector<uint8_t> aboard_;
    std::array<std::string, 4> lines_;
    std::array<float, 5> says_{};  // when each line begins, and the end of the last
    const LandingSpeech* speech_;
    Shot last_;
    size_t lord_ = 0;
    float t_ = 0, glideFrom_ = 0;
};

}  // namespace illyria::game
