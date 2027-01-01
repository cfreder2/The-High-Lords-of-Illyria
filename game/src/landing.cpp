// The landing at the start of a Conquest (landing.h).
#include "illyria/game/landing.h"

#include <algorithm>
#include <cmath>

namespace illyria::game {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDeck = 0.29f, kBench = 0.71f;  // heights in the ship over the water (meshes.cpp longship)
constexpr float kBeside = 4.5f;                 // from the pier's middle to hers
constexpr float kFrom = 38;                     // metres out she is first seen

float smooth(float t) { return t = std::clamp(t, 0.0f, 1.0f), t * t * (3 - 2 * t); }
V3 mix(const V3& a, const V3& b, float t) { return a + (b - a) * t; }
float turn(float a, float b, float t) { return a + std::remainder(b - a, 2 * kPi) * t; }

// By faction (sim Continent's order of the realms).
const LandingSpeech kSpeeches[8] = {
    {"Cassian Vayle", "Lord of Kingshold",
     {"Look at it. Every stone of that shore was ours, and it will be again.",
      "My house stood nearest the crown. It has lain in the dirt long enough, and I have come to pick it up.",
      "The dead walk here at night, and I will not have us sleep in a field like shepherds.",
      "There is a village near. We take it before dark. Now, over the side!"}},
    {"Oum", "Eldest of Highcrag",
     {"Old shore. It was larger when I was small.",
      "The little people built here, and we let them. That is all I will say of it.",
      "The dark does not frighten stone. But you are not all stone. Stay near me.",
      "There is a village. Walk."}},
    {"Brunna Karrak", "Lord of Deepforge",
     {"Mind those casks! What is in them is worth more than you are.",
      "There are mines in these hills with our marks still on the doors. We have come for what is ours.",
      "A dead dwarf digs nothing and is paid nothing. So keep breathing. That is an order.",
      "Roofs first, then gold. Get this ship empty!"}},
    {"Garrash", "Lord of Grathmaw",
     {"They let us sail last. Good. The last ones in are the angry ones.",
      "We told them what was coming, and they laughed. I am not here to tell them again.",
      "There is something in this land that is always hungry. So are we. Let us see who eats.",
      "There is a village! Before the sun goes down! Move!"}},
    {"Ilvane", "Lord of Sylvaris",
     {"Lower your voices. The trees here have long memories.",
      "I do not promise to save everyone in this land. I promise that the forest will outlive what has come to it.",
      "After sunset, trust nothing that walks toward you. Not even if you know its face.",
      "There are roofs not far from here. We will be under them by dusk. Go softly."}},
    {"Tamsin Rhee", "Lord of Sunreach",
     {"Breathe that in. That is grass! Enough of it to run on for a year.",
      "No ship is going back. I will not tell you otherwise. What we have is what stands on this deck.",
      "So we leave nobody behind. Not in the dark, and not for anything.",
      "There is a village close by, and the day is running. So run!"}},
    {"Sennet Orrin", "Lord of Moonhaven",
     {"I have read everything that was ever written about this shore. It was kinder in the books.",
      "What lives in the dark here is old. But it can be understood, and that is half of beating it.",
      "I have been wrong before. I am not wrong about tonight. Do not be out in it.",
      "There is a village near. We shall ask for its roofs politely, once. Ashore, all of you."}},
    {"Malvoren", "Lord of Dreadspire",
     {"You came. I have written to your country for sixty years, and here you are.",
      "You will be afraid. That is sensible. I was afraid once, and I learned a great deal from it.",
      "What walks here at night was somebody. If it asks you for anything, do not answer.",
      "Come ashore. There is a village near, and I should like to be there before it wakes."},
     true},
};

std::string filled(std::string s, const std::string& what, const std::string& with) {
    for (size_t at; (at = s.find(what)) != std::string::npos;) s.replace(at, what.size(), with);
    return s;
}

}  // namespace

// Each lord's recorded lines (game/web/voice/spoken/NAME_1.mp3 ...) and how many seconds each takes to say.
struct Spoken {
    const char* name;
    float seconds[4];
};
constexpr Spoken kSpoken[8] = {
    {"vayle", {5.5f, 7.8f, 6.5f, 5.5f}},
    {"oum", {5.4f, 8.2f, 8.1f, 3.8f}},
    {"brunna", {4.9f, 7.2f, 6.1f, 4.1f}},
    {"garrash", {5.4f, 6.2f, 6.7f, 4.3f}},
    {"ilvane", {4.8f, 8.4f, 5.9f, 6.6f}},
    {"tamsin", {5.1f, 7.0f, 5.1f, 4.5f}},
    {"sennet", {5.7f, 7.3f, 6.4f, 6.6f}},
    {"malvoren", {6.7f, 7.9f, 7.1f, 7.5f}},
};

const char* landingVoice(int faction) { return kSpoken[faction & 7].name; }

const LandingSpeech& landingSpeech(int faction) { return kSpeeches[faction & 7]; }

V3 ShipPose::point(const V3& own) const {
    const float cr = std::cos(roll), sr = std::sin(roll), cy = std::cos(yaw), sy = std::sin(yaw);
    const float y = own.y * cr - own.z * sr, z = own.y * sr + own.z * cr;
    return at + V3{own.x * cy - y * sy, own.x * sy + y * cy, z};
}

ShipPose shipAt(const Berth& b, float seconds, float phase, float out) {
    const V3 sea{std::cos(b.yaw), std::sin(b.yaw), 0}, left{-sea.y, sea.x, 0};
    const float beat = seconds * 0.9f + phase;
    ShipPose p;
    p.at = b.foot + sea * (b.length - 8.5f + out) + left * (b.left ? kBeside : -kBeside);
    p.at.z = b.water + 0.07f * std::sin(beat);
    p.yaw = b.yaw + kPi;
    p.roll = 0.022f * std::sin(beat * 0.77f + 1.0f);
    return p;
}

Landing::Landing(const Berth& berth, std::vector<Man> men, int faction, const std::string& village, const std::string& way, const Shot& last)
    : berth_(berth), men_(std::move(men)), speech_(&landingSpeech(faction)), last_(last) {
    // Between her benches, as many abreast as she is wide there, from the bow back; one place is the chest's.
    std::vector<V3> room;
    constexpr struct { float x; int abreast; float reach; } kRows[] = {{2.875f, 4, 1.37f}, {1.725f, 4, 1.4f}, {0.575f, 4, 1.42f}, {-0.575f, 4, 1.42f},
                                                                      {-1.725f, 4, 1.4f}, {-2.875f, 4, 1.37f}, {-4.025f, 4, 1.2f}, {-5.175f, 3, 0.95f}};
    for (const auto& r : kRows)
        for (int k = 0; k < r.abreast; ++k) {
            const float y = -r.reach + 2 * r.reach * static_cast<float>(k) / static_cast<float>(r.abreast - 1);
            if (r.x == -1.725f && k == 1) continue;
            const float off = 0.09f * static_cast<float>((k * 5 + static_cast<int>(r.x * 3) + 20) % 3 - 1);
            room.push_back({r.x + off, y, kDeck});
        }
    for (size_t k = 0; k < 4; ++k) {
        std::string s = filled(filled(speech_->lines[k], "{way}", way), "{village}", village);
        lines_[k] = std::move(s);
    }
    says_[0] = kSpeechAt;
    for (size_t k = 0; k < 4; ++k) says_[k + 1] = says_[k] + kSpoken[speech_ - kSpeeches].seconds[k] + 0.55f;
    const float off = std::max(says_[4] - 1.2f, kSail + 1.5f);
    size_t used = 0, order = 1;
    float lastHome = off;
    for (size_t i = 0; i < men_.size(); ++i) {
        V3 spot{4.6f, 0, kBench};
        bool on = true;
        float at = off;
        if (men_[i].lord) lord_ = i;
        // (A beast has no place among the benches: it was brought off before the band.)
        else if (men_[i].radius > 0.75f || used >= room.size()) on = false;
        else spot = room[used++], at = off + kApart * static_cast<float>(order++) + 0.5f;
        spots_.push_back(spot), aboard_.push_back(on), leaves_.push_back(at);
        if (on) {
            const V3 plank = onPier(plankOut(), 0);
            const float far = V3{men_[i].home.x - plank.x, men_[i].home.y - plank.y, 0}.length() + (kPlankX - spot.x) + 6;
            lastHome = std::max(lastHome, at + far / kPace);
        }
    }
    glideFrom_ = std::max(off + 4, lastHome - 5);
}

V3 Landing::onPier(float out, float left) const {
    const V3 sea{std::cos(berth_.yaw), std::sin(berth_.yaw), 0};
    return berth_.foot + sea * out + V3{-sea.y, sea.x, 0} * left;
}

float Landing::shipOut() const {
    const float left = 1 - std::clamp(t_ / kSail, 0.0f, 1.0f);
    return kFrom * left * left;
}

float Landing::shipSpeed() const { return 2 * kFrom / kSail * (1 - std::clamp(t_ / kSail, 0.0f, 1.0f)); }

float Landing::fogLift() const { return 1 - smooth((t_ - glideFrom_) / (kGlide * 0.45f)); }

bool Landing::plank() const { return t_ > kSail + 0.4f; }

int Landing::line() const {
    for (int k = 0; k < 4; ++k)
        if (t_ >= says_[static_cast<size_t>(k)] && t_ < says_[static_cast<size_t>(k) + 1]) return k;
    return -1;
}

const char* Landing::voice() const { return kSpoken[speech_ - kSpeeches].name; }

float Landing::shown() const {
    const int k = line();
    if (k < 0) return 0;
    return std::clamp(std::min(t_ - says_[static_cast<size_t>(k)], says_[static_cast<size_t>(k) + 1] - t_) / 0.35f, 0.0f, 1.0f);
}

std::vector<V3> Landing::path(size_t i, const ShipPose& ship, const Ground& ground) const {
    const Man& m = men_[i];
    const float hand = berth_.left ? 1.0f : -1.0f;  // (which of her sides the pier is on, her bow to the land)
    const float lane = 0.55f * static_cast<float>(static_cast<int>(i % 3) - 1);
    std::vector<V3> way;
    if (m.lord && speech_->ashore) {
        way.push_back(onPier(plankOut() - 1.6f, 0.3f * hand));
    } else {
        const V3& s = spots_[i];
        way.push_back(ship.point(s));
        if (std::fabs(s.x - kPlankX) > 0.7f) way.push_back(ship.point({s.x + (kPlankX > s.x ? 0.5f : -0.5f), s.y * 0.7f, kBench}));
        way.push_back(ship.point({kPlankX, 0.7f * hand, kBench}));
        way.push_back(ship.point({kPlankX, 1.8f * hand, 1.36f}));
        way.push_back(onPier(plankOut(), 1.2f * hand));
        way.push_back(onPier(plankOut() - 1.5f, lane));
    }
    way.push_back(onPier(0.3f, lane));
    V3 up = onPier(-7, lane * 2);
    up.z = ground(up.x, up.y);
    way.push_back(up);
    way.push_back(m.home);
    return way;
}

Landing::Place Landing::place(size_t i, float clock, float phase, const Ground& ground) const {
    const Man& m = men_[i];
    if (!aboard_[i]) return {m.home, m.homeYaw, false};
    const ShipPose ship = shipAt(berth_, clock, phase, shipOut());
    const std::vector<V3> way = path(i, ship, ground);
    const auto flat = [](const V3& a, const V3& b) { return V3{b.x - a.x, b.y - a.y, 0}.length(); };
    const auto along = [&](float d) {
        size_t k = 0;
        for (; k + 2 < way.size() && d > flat(way[k], way[k + 1]); ++k) d -= flat(way[k], way[k + 1]);
        V3 p = mix(way[k], way[k + 1], std::clamp(d / std::max(flat(way[k], way[k + 1]), 1e-3f), 0.0f, 1.0f));
        if (k + 3 >= way.size()) p.z = ground(p.x, p.y);  // (the beach: past the pier's foot)
        return p;
    };
    float total = 0;
    for (size_t k = 0; k + 1 < way.size(); ++k) total += flat(way[k], way[k + 1]);
    const float gone = (t_ - leaves_[i]) * kPace;
    // Standing: the men look to their lord, and the lord to the men.
    const float stands = !m.lord ? ship.yaw + 0.12f * static_cast<float>(static_cast<int>(i * 7 % 5) - 2)
                         : speech_->ashore ? berth_.yaw + (berth_.left ? 0.75f : -0.75f)
                                           : ship.yaw + kPi;
    if (gone <= 0) return {way.front(), stands, false};
    if (gone >= total) return {m.home, m.homeYaw, false};
    const V3 to = along(std::min(gone + 0.45f, total)), from = along(std::max(gone - 0.45f, 0.0f));
    float yaw = std::atan2(to.y - from.y, to.x - from.x);
    yaw = turn(stands, yaw, smooth(gone / 0.8f));
    yaw = turn(yaw, m.homeYaw, smooth(1 - (total - gone) / 0.8f));
    return {along(gone), yaw, true};
}

Landing::Shot Landing::shot(float clock, float phase) const {
    const ShipPose ship = shipAt(berth_, clock, phase, shipOut());
    const float hand = berth_.left ? 1.0f : -1.0f;
    Shot s;
    // The lord, as he stands while he speaks, and the way he looks.
    const V3 lord = speech_->ashore ? onPier(plankOut() - 1.6f, 0.3f * hand) : ship.point(spots_.empty() ? V3{} : spots_[lord_]);
    const float looks = speech_->ashore ? berth_.yaw + 0.75f * hand : ship.yaw + kPi;
    const int k = line();
    if (t_ < says_[0] || k == 1) {
        // The ship coming in, off her bow on the open side.
        const float u = t_ < says_[0] ? t_ / says_[0] : 1 + (t_ - says_[1]) / (says_[2] - says_[1]);
        s = {ship.point({0.6f, 0, 1.7f}), 17 - 2.2f * u, ship.yaw + kPi + hand * (0.75f - 0.13f * u), 0.17f};
    } else if (t_ < says_[4] - 1.2f && k != 3) {
        // His face, over the heads of the first of them.
        const float u = (t_ - says_[static_cast<size_t>(k)]) / (says_[static_cast<size_t>(k) + 1] - says_[static_cast<size_t>(k)]);
        const float side = k == 0 ? -hand : hand;
        s = {lord + V3{0, 0, 1.45f}, (k == 0 ? 3.7f : 3.3f) - 0.35f * u, looks + kPi + side * 0.3f, 0.12f};
    } else if (k == 3 && t_ < leaves_[lord_]) {
        // Past his shoulder, at the men he is sending.
        s = {lord + V3{0, 0, 1.2f} + V3{std::cos(looks), std::sin(looks), 0} * 2.0f, 7.0f, looks - hand * 0.38f, 0.2f};
    } else {
        // From the beach: the pier, the ship, and the file of them coming.
        const float u = smooth((t_ - leaves_[lord_]) / std::max(glideFrom_ - leaves_[lord_], 1.0f));
        const V3 mid = onPier(plankOut() * (0.72f - 0.5f * u), 0) + V3{0, 0, 1.2f};
        s = {mid, 15 + 9 * u, berth_.yaw - hand * (0.95f - 0.12f * u), 0.2f + 0.1f * u};  // (wide of the band's banner at the pier's foot)
    }
    if (t_ > glideFrom_) {
        // Up and away, to where the game is played from (the height on a log scale, so that it feels even all the way).
        const float u = smooth((t_ - glideFrom_) / kGlide);
        s.centre = mix(s.centre, last_.centre, std::min(1.0f, u * 1.3f));
        s.distance *= std::pow(last_.distance / s.distance, u);
        s.yaw = turn(s.yaw, last_.yaw, u);
        s.pitch += (last_.pitch - s.pitch) * u;
    }
    return s;
}

}  // namespace illyria::game
