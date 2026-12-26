#pragma once

// The skies a battle can be fought under: where the sun (or the moon) stands and its colour, what the sky lends the
// shade, the haze, the clouds, what falls, and how the finished picture is graded. One table, handed to every shader as
// uMood (shaders.h, kCommon) and read by the shadow map, so that light, shadow, water, sky and haze agree. Cosmetic:
// nothing here is the simulation's. Every sky keeps its light high enough to throw a usable shadow and leaves the men
// a light of their own (`men`), so that a side's colour reads by moonlight too.
#include "illyria/game/gmath.h"

namespace illyria::game {

enum class Sky : int { Noon, Evening, Dawn, Storm, Snowfall, Night, Count };

struct SkyMood {
    const char* name;
    V3 sun;            // toward the light (need not be a unit)
    V3 sunlight;       // its colour and strength on the land
    V3 skylight;       // the sky's, in the shade
    V3 haze;           // the far air, and the sky at the horizon
    float hazeDensity; // 1: as thick as the air was before there were moods
    V3 zenith;
    V3 glow;           // the air about the light
    V3 cloud;
    float cloudCover;  // 0 clear .. 1 overcast
    float cloudShade;  // how much a drifting cloud's shadow takes from the sun
    V3 day;            // the whole of the light, for what is not lit face by face: water, smoke, blood
    V3 men;            // the light on the soldiers where the sun is not
    float night;       // 1: stars and a moon
    float mist;        // lying in the hollows
    float wet;         // the ground darkened by rain
    float snow;        // fresh snow over whatever the climate has already
    float rain, flakes;// how much of each falls, 0 to 1
    float lightning;   // 1: a flash now and then
    float exposure, saturation;
    V3 shadowTint, lightTint;  // the grade: added in the darks, multiplied in the lights
};

inline constexpr SkyMood kSkyMoods[static_cast<int>(Sky::Count)] = {
    // A high clear day: warm light, blue shade.
    {"clear noon", {-0.58f, 0.40f, 0.66f}, {1.40f, 1.26f, 1.02f}, {0.84f, 1.02f, 1.32f}, {0.63f, 0.73f, 0.83f}, 0.62f,
     {0.20f, 0.38f, 0.66f}, {0.98f, 0.90f, 0.74f}, {0.96f, 0.95f, 0.93f}, 0.35f, 0.34f, {1.06f, 1.05f, 1.02f}, {1.02f, 1.04f, 1.08f},
     0, 0, 0, 0, 0, 0, 0, 1.06f, 1.04f, {-0.010f, 0.000f, 0.016f}, {1.03f, 1.00f, 0.95f}},
    // The sun low in the west, long shadows, gold on every slope that faces it.
    {"golden evening", {-0.80f, 0.36f, 0.44f}, {1.72f, 1.20f, 0.74f}, {0.74f, 0.80f, 1.10f}, {0.80f, 0.64f, 0.50f}, 0.85f,
     {0.27f, 0.34f, 0.54f}, {1.00f, 0.68f, 0.36f}, {0.98f, 0.72f, 0.52f}, 0.45f, 0.25f, {1.02f, 0.90f, 0.76f}, {1.04f, 0.98f, 0.98f},
     0, 0, 0, 0, 0, 0, 0, 1.06f, 1.05f, {0.004f, -0.004f, 0.022f}, {1.06f, 0.99f, 0.88f}},
    // Before the day has warmed: a pale rose light through mist that lies in the low ground.
    {"misty dawn", {-0.72f, -0.40f, 0.50f}, {1.26f, 1.02f, 0.82f}, {0.88f, 0.98f, 1.20f}, {0.80f, 0.79f, 0.81f}, 1.30f,
     {0.46f, 0.56f, 0.72f}, {1.00f, 0.86f, 0.74f}, {0.92f, 0.85f, 0.83f}, 0.40f, 0.20f, {0.98f, 0.96f, 0.97f}, {1.00f, 1.00f, 1.04f},
     0, 1.0f, 0.15f, 0, 0, 0, 0, 1.04f, 0.96f, {0.004f, 0.004f, 0.018f}, {1.04f, 1.00f, 0.95f}},
    // Rain out of a slate sky, the ground dark with it, a flash behind the cloud now and then.
    {"storm", {-0.50f, 0.42f, 0.76f}, {1.14f, 1.14f, 1.10f}, {0.76f, 0.92f, 1.12f}, {0.38f, 0.44f, 0.50f}, 1.20f,
     {0.17f, 0.20f, 0.25f}, {0.60f, 0.62f, 0.62f}, {0.34f, 0.37f, 0.42f}, 0.95f, 0.30f, {0.74f, 0.79f, 0.84f}, {0.96f, 1.00f, 1.06f},
     0, 0.12f, 1.0f, 0, 1.0f, 0, 1.0f, 1.16f, 0.94f, {-0.010f, 0.004f, 0.018f}, {1.00f, 1.01f, 1.02f}},
    // Flakes out of a bright grey sky, everything under them whitened.
    {"snowfall", {-0.56f, 0.42f, 0.70f}, {1.14f, 1.12f, 1.12f}, {1.00f, 1.10f, 1.26f}, {0.76f, 0.80f, 0.86f}, 1.15f,
     {0.52f, 0.57f, 0.64f}, {0.88f, 0.88f, 0.86f}, {0.70f, 0.73f, 0.78f}, 0.90f, 0.15f, {0.90f, 0.94f, 1.00f}, {0.98f, 1.01f, 1.08f},
     0, 0, 0.1f, 0.55f, 0, 1.0f, 0, 1.06f, 0.98f, {-0.008f, 0.002f, 0.016f}, {1.00f, 1.00f, 1.02f}},
    // A full moon: blue and silver, dark enough to be night and light enough to command by.
    {"moonlit night", {-0.52f, 0.48f, 0.70f}, {0.46f, 0.58f, 0.86f}, {0.44f, 0.56f, 0.92f}, {0.13f, 0.18f, 0.30f}, 0.80f,
     {0.03f, 0.05f, 0.12f}, {0.30f, 0.38f, 0.56f}, {0.20f, 0.25f, 0.36f}, 0.35f, 0.40f, {0.34f, 0.42f, 0.64f}, {0.86f, 0.92f, 1.16f},
     1.0f, 0.25f, 0, 0, 0, 0, 0, 1.12f, 0.92f, {-0.004f, 0.002f, 0.022f}, {0.98f, 1.00f, 1.05f}},
};

}  // namespace illyria::game
