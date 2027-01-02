#pragma once

// GLSL ES 3.00 (WebGL 2) shader sources for the battle renderer. Every program
// is prefixed with kVersion and kCommon. A desktop (OpenGL 4.1 core) takes the
// same source under its own version line: it accepts the precision statements
// and everything else used here.

namespace illyria::game::shaders {

inline const char* kVersionES = "#version 300 es\n";
inline const char* kVersionGL = "#version 410 core\n";
#ifdef __EMSCRIPTEN__
inline const char* kVersion = kVersionES;
#else
inline const char* kVersion = kVersionGL;
#endif

inline const char* kCommon = R"(precision highp float;
precision highp int;
precision highp sampler2D;
precision highp sampler2DShadow;
uniform mat4 uViewProj;
uniform vec3 uEye;
uniform sampler2D uHeights;   // R32F, (cells+1)^2 texels
uniform float uCells;
uniform float uCellSize;
uniform float uTime;          // wall-clock seconds, for animation
uniform float uGameSeconds;   // simulation time, for weathering
uniform float uCamDist;
uniform float uPxScale;       // world units per pixel at distance 1
uniform vec3 uCamRight;
uniform float uWater;         // water level

// Graphics settings (Renderer::Feature bits): cosmetic only, never gameplay.
uniform int uFeatures;
const int kFeatGroundDetail = 1, kFeatCover = 2, kFeatShadows = 4, kFeatFarDetail = 16, kFeatAtmosphere = 32;
bool feature(int f) { return (uFeatures & f) != 0; }
// Sun shadows: a depth map over the area around the camera target.
uniform sampler2DShadow uShadowMap;
uniform mat4 uLightViewProj;
uniform vec4 uShadowInfo;  // texel size (uv), fade start, fade end (metres from centre), depth bias
uniform vec2 uFocus;       // camera target on the ground

// The sky's mood (sky_moods.h, laid out by Renderer::layOutMood): one light for everything drawn, the same for a whole frame,
// so these read as the constants they were when there was one sky.
uniform vec4 uMood[11];
#define kSun (uMood[0].xyz)          // toward the sun, or the moon
#define kCloudShade (uMood[0].w)     // what a cloud's shadow takes from it
#define kSky (uMood[1].xyz)          // the haze, and the sky at the horizon: everything far off sinks into it (fogFactor)
#define kHazeDensity (uMood[1].w)
#define kSunlight (uMood[2].xyz)     // the sun's colour and strength
#define kCloudCover (uMood[2].w)
#define kSkylight (uMood[3].xyz)     // the sky's, which is all the shade has
#define kNight (uMood[3].w)
#define kZenith (uMood[4].xyz)
#define kMist (uMood[4].w)
#define kGlow (uMood[5].xyz)         // the air toward the sun
#define kWet (uMood[5].w)
#define kCloud (uMood[6].xyz)
#define kFreshSnow (uMood[6].w)
#define kDay (uMood[7].xyz)          // the whole of the light, on what is not lit face by face (water, smoke, blood)
#define kExposure (uMood[7].w)
#define kMenLight (uMood[8].xyz)     // the light on the men out of the sun
#define kSaturation (uMood[8].w)
#define kShadowTint (uMood[9].xyz)
#define kRain (uMood[9].w)
#define kLightTint (uMood[10].xyz)
#define kFlakes (uMood[10].w)
// The light on a face: how much of it the sky gives, and how much the sun.
vec3 lightOf(float sky, float sun) { return kSkylight * sky + kSunlight * sun; }
// The fires' light (Renderer::uploadFire): a lamp for each pool and burning tree, the eight nearest the view: where (xyz) and
// how far it reaches (w, metres; already flickering). By day it is a warmth on what is near; by night it is the light.
uniform vec4 uFireLights[8];
uniform int uFireLightCount;
vec3 fireGlow(vec3 world, vec3 n) {
    float warm = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= uFireLightCount) break;
        vec3 d = uFireLights[i].xyz - world;
        float k = max(1.0 - dot(d, d) / (uFireLights[i].w * uFireLights[i].w), 0.0);
        if (k > 0.0) warm += k * k * k * (0.35 + 0.65 * max(dot(n, d) * inversesqrt(dot(d, d) + 0.05), 0.0));
    }
    warm = 1.0 - exp(-warm * 1.3);
    return mix(vec3(0.95, 0.26, 0.03), vec3(1.25, 0.60, 0.17), warm) * warm * (0.75 + 0.6 * kNight);
}
// The climate (Renderer::uploadClimate), one field over the whole continent: R winter, G autumn, B drought, each 0 to 1;
// A the height in metres the mist lies up to. The battlefield, the land round it, the trees and the plants all read it.
uniform sampler2D uClimate;
uniform vec4 uClimateRect;  // the field's corner, and 1 / its size
// The Darkness's frost on the towns it holds, the nearest to the view (Renderer::setFrost): where, how far it reaches (metres),
// and 1, or below nought how far out from the town's heart it has already broken (a blessing: conquest_darkness.cpp).
uniform vec4 uFrost[8];
uniform int uFrostCount;
float thawNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 h = fract(sin(vec4(dot(i, vec2(127.1, 311.7)), dot(i + vec2(1.0, 0.0), vec2(127.1, 311.7)), dot(i + vec2(0.0, 1.0), vec2(127.1, 311.7)), dot(i + 1.0, vec2(127.1, 311.7)))) * 43758.5453);
    return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
}
// How far the light must have come from the town's heart before the ground at d from it is free: no circle (the owner, 2027-01-02:
// "the darkness is pushed back by the light, unevenly"). It runs out in tongues, some twice as quick as others, and leaves pockets
// behind it that hold out a while.
float thawAt(vec2 d, float far) {
    vec2 way = d / max(far, 0.5);
    float tongue = thawNoise(way * 2.3 + 11.0 + far * 0.012) * 0.6 + thawNoise(way * 5.5 + 3.0 - far * 0.02) * 0.4;
    float pocket = thawNoise(d * 0.055 + 7.0) * 0.6 + thawNoise(d * 0.17) * 0.28 + thawNoise(d * 0.6) * 0.12;
    return far * (0.55 + 0.8 * smoothstep(0.2, 0.8, tongue)) + 34.0 * smoothstep(0.42, 0.85, pocket) * min(far / 25.0, 1.0);
}
// (`hold`: metres more for what lies in shade. `edge`: how near the front is, below nought the dark side of it, in metres.)
float frostHeld(vec2 p, float hold, out float edge) {
    edge = 1e5;
    float f = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= uFrostCount) break;
        vec2 d = p - uFrost[i].xy;
        float q = dot(d, d), r = uFrost[i].z;
        if (q >= r * r) continue;
        float far = sqrt(q), a = atan(d.y, d.x);
        float ragged = 0.07 * sin(a * 5.0 + r) + 0.05 * sin(a * 11.0 + 2.0 * r) + 0.03 * sin(a * 23.0);
        float here = 1.0 - smoothstep(0.66, 0.92, far / r + ragged);
        if (uFrost[i].w < 0.0 && here > 0.0) {
            float ahead = thawAt(d, far) + hold + uFrost[i].w;
            edge = ahead / clamp(here * 2.0, 0.02, 1.0);  // (no gold where no frost lay)
            here *= smoothstep(-2.5, 2.5, ahead);
        }
        f = max(f, here);
    }
    return f;
}
float frostAt(vec2 p) {
    float edge;
    return frostHeld(p, 0.0, edge);
}
vec4 climateAt(vec2 p) {
    vec4 c = textureLod(uClimate, (p - uClimateRect.xy) * uClimateRect.zw, 0.0);
    if (uFrostCount > 0) {
        float f = frostAt(p);
        c.r = max(c.r, 0.50 * f), c.g *= 1.0 - f;
    }
    return c;
}

// Which land the ground textures hold. 0: the battlefield, from (0, 0),
// clamped at its edges. 1: the close-up land around the camera off the
// battlefield (game::DetailLand), whose textures repeat every uCells samples.
uniform float uWrap;
ivec2 texCell(vec2 c, float last) {
    if (uWrap > 0.5) return ivec2(clamp(mod(c, uCells), vec2(0.0), vec2(uCells - 1.0)));
    return ivec2(clamp(c, vec2(0.0), vec2(last)));
}
float heightTexel(vec2 c) { return texelFetch(uHeights, texCell(c, uCells), 0).r; }
// Same two-triangle interpolation as the simulation and the terrain mesh.
float groundZ(vec2 p) {
    vec2 f = p / uCellSize;
    if (uWrap < 0.5) f = clamp(f, vec2(0.0), vec2(uCells));
    vec2 i = floor(f);
    if (uWrap < 0.5) i = min(i, vec2(uCells - 1.0));
    vec2 t = f - i;
    float a = heightTexel(i), b = heightTexel(i + vec2(1, 0));
    float c = heightTexel(i + vec2(0, 1)), d = heightTexel(i + vec2(1, 1));
    return t.x >= t.y ? a + (b - a) * t.x + (d - b) * t.y : a + (c - a) * t.y + (d - c) * t.x;
}
// The holes blasts have dug (Renderer::updateCraters), in a picture of two texels to the metre that repeats every 1024 m (only holes
// near the view are in it): R how far the land is raised or lowered (-2.0 to 0.55 m), G whether the 4 m cell is one the fine land is
// drawn over. A lookup, not a loop over the holes: a loop of forty in the ground's shader took the driver's compiler half a minute.
uniform sampler2D uHoles;
uniform int uHoled;  // 0: there are none (the picture is not read)
float dugZ(vec2 p) { return uHoled == 0 ? 0.0 : textureLod(uHoles, (p * 2.0 + 0.5) / 2048.0, 0.0).r * 2.55 - 2.0; }
// The ground as it is trodden: groundZ with the holes in it.
float footZ(vec2 p) { return groundZ(p) + dugZ(p); }
// Whether the land here is the fine land drawn over the holes' cells (Renderer::drawCraterLand), and so not the 4 m mesh's to draw.
bool holed(vec2 p) { return uHoled != 0 && texelFetch(uHoles, ivec2(mod(floor(p / 4.0), 256.0)) * 8 + 4, 0).g > 0.5; }
// The ground at p through a cubic B-spline of its samples (16 taps): a smooth surface for the waterline's crossing. The two-triangle
// groundZ is piecewise linear with a diagonal in every cell, so where a gentle bank meets the water its contour is a saw of
// cell-sized teeth, and the water's edge stair-stepped; this one's contour is a smooth line. (A little blurred: only for the
// water's own edge, within a metre of the surface.)
float groundZSmooth(vec2 p) {
    vec2 f = p / uCellSize;
    vec2 i = floor(f), t = f - i, t2 = t * t, t3 = t2 * t;
    vec4 wx = vec4((1.0 - t.x) * (1.0 - t.x) * (1.0 - t.x), 4.0 - 6.0 * t2.x + 3.0 * t3.x, 1.0 + 3.0 * t.x + 3.0 * t2.x - 3.0 * t3.x, t3.x) / 6.0;
    vec4 wy = vec4((1.0 - t.y) * (1.0 - t.y) * (1.0 - t.y), 4.0 - 6.0 * t2.y + 3.0 * t3.y, 1.0 + 3.0 * t.y + 3.0 * t2.y - 3.0 * t3.y, t3.y) / 6.0;
    float s = 0.0;
    for (int b = 0; b < 4; ++b) {
        float row = heightTexel(i + vec2(-1, b - 1)) * wx.x + heightTexel(i + vec2(0, b - 1)) * wx.y + heightTexel(i + vec2(1, b - 1)) * wx.z +
                    heightTexel(i + vec2(2, b - 1)) * wx.w;
        s += row * wy[b];
    }
    return s;
}

// Whether the ground a few metres round is higher (1) or lower (-1) than z here: hollows lie in their own shade, crests catch the
// sky. A slow field, so the terrain's vertex shaders take it (twenty height fetches a pixel were the fragment shader's).
float hollowAt(vec2 p, float z) {
    const float r = 9.0;
    float round = (groundZ(p + vec2(r, 0.0)) + groundZ(p - vec2(r, 0.0)) + groundZ(p + vec2(0.0, r)) + groundZ(p - vec2(0.0, r))) * 0.25;
    return clamp((round - z) / 1.6, -1.0, 1.0);
}
// How much the close-up land shows here, 0..1 (the coarse land and the
// ribbons give way to it): inside uDetailRect, in the 64 m chunks uDetailMask
// marks (one texel per chunk, repeating like the land's textures, rising as a
// chunk fades in), fading out toward the rect's edge and as the camera rises
// (uDetailFade). Where it is between 0 and 1 the two cross-fade by a screen
// dither, each drawing the pixels the other leaves (overlapping a little, so
// that where their surfaces part no pixel is left to the sky).
uniform sampler2D uDetailMask;
uniform vec4 uDetailRect;
uniform float uDetailFade;
float detailMask(vec2 p) {  // whether its chunk is built (and how far faded in)
    if (any(lessThan(p, uDetailRect.xy)) || any(greaterThanEqual(p, uDetailRect.zw))) return 0.0;
    vec2 n = vec2(textureSize(uDetailMask, 0));
    ivec2 c = ivec2(clamp(mod(floor(p / 64.0), n), vec2(0.0), n - 1.0));
    return texelFetch(uDetailMask, c, 0).r;
}
float detailWeight(vec2 p) {
    vec2 e = min(p - uDetailRect.xy, uDetailRect.zw - p);
    return detailMask(p) * clamp(min(e.x, e.y) / 128.0, 0.0, 1.0) * uDetailFade;
}
float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
float fogFactor(float d) {
    float range = uCamDist * 5.0 + 700.0;
    float x = d / range * kHazeDensity;
    // With the atmosphere on, the haze begins nearer (a part that grows with the distance itself, not only its square),
    // so ground a few hundred metres off already pales: aerial perspective, which is what gives the land its depth.
    float near = feature(kFeatAtmosphere) ? x * 0.55 : 0.0;
    return clamp(1.0 - exp(-(near + x * x * 2.0)), 0.0, 1.0);
}
// Degenerate vertex: nothing is rasterised.
const vec4 kCulled = vec4(2.0, 2.0, 2.0, 1.0);

// Whether the sun reaches a point of the air: one tap, for light that is soft already (leaves, fog).
float sunTap(vec3 at) {
    if (!feature(kFeatShadows) || distance(at.xy, uFocus) > uShadowInfo.z) return 1.0;
    vec4 l = uLightViewProj * vec4(at, 1.0);
    vec3 c = l.xyz / l.w * 0.5 + 0.5;
    if (any(lessThan(c, vec3(0.0))) || any(greaterThan(c, vec3(1.0)))) return 1.0;
    return mix(texture(uShadowMap, vec3(c.xy, c.z - uShadowInfo.w)), 1.0, smoothstep(uShadowInfo.y, uShadowInfo.z, distance(at.xy, uFocus)));
}
uniform vec4 uShadowMore;  // x: metres a texel of the map spans; y: map depth per metre along the sun's ray
// 1 in full sun, toward 0 in shadow: one path for the land, every building and every man. A shadow's edge is as soft
// as its caster is far: sharp at the foot of a wall, a pace or two wide where a tower's top falls across a court
// (the sun's half degree, drawn several times over so that it reads). The distance is found without reading the map's
// depth: a ring of taps round the point, each asked twice, "is anything between you and the sun?" and "anything more
// than kFar metres toward it?"; where the ring is all lit or all dark the point is far from any edge and one tap
// answers. Every tap is laid on the receiver's own plane (its depth as it changes across the map), so a wide ring on
// sloping ground does not shade itself.
float shadowAt(vec3 world, vec3 n) {
    if (!feature(kFeatShadows)) return 1.0;
    float fromFocus = distance(world.xy, uFocus);
    if (fromFocus > uShadowInfo.z) return 1.0;
    // Offset along the normal to keep surfaces from shadowing themselves.
    vec4 l = uLightViewProj * vec4(world + n * 0.08 + kSun * 0.05, 1.0);
    vec3 c = l.xyz / l.w * 0.5 + 0.5;
    if (any(lessThan(c.xy, vec2(0.0))) || any(greaterThan(c.xy, vec2(1.0)))) return 1.0;
    float t = uShadowInfo.x, z = c.z - uShadowInfo.w;
    float s = texture(uShadowMap, vec3(c.xy, z));
    float fade = smoothstep(uShadowInfo.y, uShadowInfo.z, fromFocus);
    // From very high a texel is as wide as any penumbra: the one hardware-filtered tap is all there is to see.
    if (uCamDist > 420.0) return mix(s, 1.0, fade);
    // The receiver's plane in the map: two of its tangents carried into the map give its depth's slope there.
    mat3 m = mat3(uLightViewProj);
    vec3 t1 = normalize(cross(n, abs(n.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
    vec3 pn = cross(m * t1, m * cross(n, t1));
    vec2 slope = abs(pn.z) > 1e-9 ? -pn.xy / pn.z : vec2(0.0);
    float steep = 3.0 * uShadowMore.y * uShadowMore.x / t;  // (three metres of depth to a metre across: steeper faces the sun hardly lights)
    slope *= min(1.0, steep / max(length(slope), 1e-9));
    const float kFar = 4.0, kWide = 1.5, kTight = 0.16;  // metres: a far caster, its penumbra's reach, a near one's
    float wide = clamp(kWide / uShadowMore.x, 1.5, 7.0) * t, far = kFar * uShadowMore.y;
    const vec2 kRing[4] = vec2[4](vec2(0.92, 0.38), vec2(-0.38, 0.92), vec2(-0.92, -0.38), vec2(0.38, -0.92));
    float lit = s;
    for (int i = 0; i < 4; ++i) {
        vec2 o = kRing[i] * wide;
        lit += texture(uShadowMap, vec3(c.xy + o, z + dot(slope, o)));
    }
    if (lit > 4.999 || lit < 0.001) return mix(s, 1.0, fade);
    // Of what shades the ring, how much stands far off: the penumbra is as wide as that.
    float litFar = texture(uShadowMap, vec3(c.xy, z - far));
    for (int i = 0; i < 4; ++i) {
        vec2 o = kRing[i] * wide;
        litFar += texture(uShadowMap, vec3(c.xy + o, z + dot(slope, o) - far));
    }
    float distant = clamp((5.0 - litFar) / (5.0 - lit), 0.0, 1.0);
    // From higher up the ring is only a few pixels across: it is the penumbra itself, and the disc is not worth its taps.
    if (uCamDist > 110.0) return mix(mix(s, lit / 5.0, 0.3 + 0.7 * distant), 1.0, fade);
    float r = mix(clamp(kTight / uShadowMore.x, 1.0, 7.0) * t, wide, distant);
    const vec2 kDisc[8] = vec2[8](vec2(1.0, 0.0), vec2(0.71, 0.71), vec2(0.0, 1.0), vec2(-0.71, 0.71), vec2(-1.0, 0.0), vec2(-0.71, -0.71), vec2(0.0, -1.0), vec2(0.71, -0.71));
    float sum = s * 1.5;
    for (int i = 0; i < 8; ++i) {
        vec2 o = kDisc[i] * r * (i % 2 == 0 ? 0.95 : 0.5);
        sum += texture(uShadowMap, vec3(c.xy + o, z + dot(slope, o)));
    }
    // (the ring already asked at `wide`: where the disc is as wide, its answer is the outer ring of a larger kernel)
    float soft = mix(sum / 9.5, (sum + lit - s) / 13.5, smoothstep(0.6, 1.0, r / wide));
    return mix(soft, 1.0, fade);
}
float valueNoise2(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), u.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), u.x), u.y);
}
// The bare ground about a ruin, 0 to 1: d metres out from its platform, at w on the land; it breaks up outward into the
// grass in patches, gone within `far` metres and a little. The ground that is painted (kDecalFs) and the plants it
// clears (kCoverVs) both ask here.
float ruinBare(vec2 w, float d, float far) {
    float broad = valueNoise2(w * 0.33) * 0.6 + valueNoise2(w * 1.1 + 9.0) * 0.4;
    float reach = far * (0.25 + 1.1 * smoothstep(0.25, 0.75, broad));
    return 1.0 - smoothstep(reach * 0.45, reach, d + (valueNoise2(w * 5.0) - 0.5) * 0.9);
}
// The fire's map (uBurn: a texel a square metre of the battlefield; R burnt out, G alight and how fiercely, B still
// warm, A bared by a blast) is read through this bend, by the ground that draws it and by the plants it clears, so
// that the fire and its char have a ragged running edge and not the squares they are kept in.
vec2 burnWarp(vec2 w) {
    return w + (vec2(valueNoise2(w * 0.55 + 3.0), valueNoise2(w * 0.55 + 17.0)) - 0.5) * 1.5
             + (vec2(valueNoise2(w * 1.9 + 31.0), valueNoise2(w * 1.9 + 47.0)) - 0.5) * 0.6;
}
// Where stone meets the ground: the damp that climbs its foot, moss in patches on it, and the sky shut out of the
// corner. h: metres above the foot. The same on every structure, built in code or modelled (kMeshFs, kModelFs).
vec3 footDamp(vec3 albedo, vec3 world, float h) {
    float ragged = valueNoise2(world.xy * 0.9 + world.z * 0.5);
    float foot = 1.0 - smoothstep(0.0, 1.5, h + 0.5 * (ragged - 0.5));
    albedo = mix(albedo, albedo * vec3(0.5, 0.56, 0.44), foot * 0.75);
    float moss = smoothstep(0.5, 0.72, valueNoise2(world.xy * 2.3 + world.z * 1.7 + 5.0)) * (1.0 - smoothstep(0.1, 1.1, h));
    albedo = mix(albedo, vec3(0.2, 0.27, 0.11) * (0.8 + 0.5 * ragged), moss * 0.7);
    return albedo * (0.9 + 0.1 * smoothstep(0.0, 5.0, h));
}
// The far land's field (Renderer::uploadFarField): the 16 m samples read through a cubic B-spline filter (four bilinear taps), so
// what the mesh's triangles stepped in blocks is smooth per pixel. R water (1 + depth / 12 wet, below 1 dry, the waterline 1), G
// height in metres, B convexity, A rock less swamp. Only where p is a cell inside the map; farFieldHas says whether it is.
uniform sampler2D uFarField;
uniform vec4 uFarFieldRect;  // min xy, 1 / cell, cell
bool farFieldHas(vec2 p) {
    vec2 sz = vec2(textureSize(uFarField, 0));
    vec2 q = (p - uFarFieldRect.xy) * uFarFieldRect.z;
    return sz.x > 3.0 && all(greaterThan(q, vec2(1.0))) && all(lessThan(q, sz - 2.0));
}
// Metres from p to the edge of the map's samples (0 outside): the sea there is only 5 to 13 m deep where the sea beyond the map is
// deep, so the sea's depth is eased to deep toward the edge (farSea's callers) and no rectangle of the map shows in the water.
float farFieldEdge(vec2 p) {
    vec2 sz = vec2(textureSize(uFarField, 0));
    if (sz.x < 4.0) return 1e6;
    vec2 q = (p - uFarFieldRect.xy) * uFarFieldRect.z;
    return max(min(min(q.x, sz.x - 1.0 - q.x), min(q.y, sz.y - 1.0 - q.y)), 0.0) * uFarFieldRect.w;
}
vec4 farField(vec2 p) {
    vec2 sz = vec2(textureSize(uFarField, 0));
    vec2 g = (p - uFarFieldRect.xy) * uFarFieldRect.z;
    vec2 i = floor(g), f = g - i;
    vec2 f2 = f * f, f3 = f2 * f;
    vec2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0;
    vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
    vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
    vec2 w3 = f3 / 6.0;
    vec2 s0 = w0 + w1, s1 = w2 + w3;
    vec2 h0 = (i - 1.0 + w1 / s0 + 0.5) / sz, h1 = (i + 1.0 + w3 / s1 + 0.5) / sz;
    return s0.y * (s0.x * texture(uFarField, vec2(h0.x, h0.y)) + s1.x * texture(uFarField, vec2(h1.x, h0.y))) +
           s1.y * (s0.x * texture(uFarField, vec2(h0.x, h1.y)) + s1.x * texture(uFarField, vec2(h1.x, h1.y)));
}
// What water is made of, one rule for every water the player can see, near and far: `sea` 1 for the sea (0 inland), `river` 1 for
// a running river (0 still). waterBody: the light the water itself gives back, from how deep it is (metres): a sandy, silty green
// over the shoals, near black in the deep (peat-dark and cold: no swimming-pool blue). waterCover: how much of the bed it hides,
// looked at from `vz` over the level: a river's silt hides it within a metre, a lake is clearer and the sea clearer still.
vec3 waterBody(float depth, float sea, float river) {
    vec3 deep = mix(mix(vec3(0.036, 0.088, 0.104), vec3(0.022, 0.078, 0.106), sea), vec3(0.040, 0.089, 0.100), river);
    vec3 shoal = mix(mix(vec3(0.120, 0.170, 0.142), vec3(0.100, 0.180, 0.168), sea), vec3(0.150, 0.172, 0.126), river);
    return mix(shoal, deep, 1.0 - exp(-max(depth, 0.0) * 0.75));
}
float waterCover(float depth, float vz, float sea, float river) {
    return 1.0 - exp(-max(depth, 0.0) * mix(mix(0.85, 0.65, sea), 1.35, river) / max(vz, 0.4));
}
// Inland water from high up, over its bed (one for rivers, lakes and pools, so a river runs into a lake without a change of colour).
vec3 inlandWater(float depth, vec2 p) {
    vec3 bed = mix(vec3(0.30, 0.26, 0.19), vec3(0.23, 0.21, 0.15), valueNoise2(p * 0.7));
    return mix(bed, waterBody(depth, 0.0, 0.5), waterCover(depth, 1.0, 0.0, 0.5));
}
// The energy of the waves on a shore, 0..1, from the surface level of the water (the sea is at 0 and rivers reach it at their
// mouths; a lake stands higher) and how fast it flows (rivers run, lakes and the sea do not). The sea: the full swell; a lake: a
// gentle lap; a river: none, and a river's mouth dies away up the estuary as the current takes over. The one rule the battlefield's
// land and water and the close-up land use (the same classification as the far land's inland/sea split, 0.8 m).
float shoreEnergy(float surface, float flowSpeed) {
    float sea = 1.0 - smoothstep(0.5, 1.1, surface);
    return mix(0.13, 1.0, sea) * (1.0 - smoothstep(0.04, 0.3, flowSpeed));
}
// The waves' clock at p, in waves: its whole part is which wave, its fraction how far the wave has come. It wanders along the shore
// so that no reach of it pulses in step, but slowly, so a wave comes in along the shore and not across it.
float waveClock(vec2 p, float energy) {
    if (energy < 0.05) return 0.0;  // (a river has none)
    return uTime / mix(5.0, 7.5, energy) + valueNoise2(p / 80.0 + 11.0) * 3.0 + valueNoise2(p / 17.0) * 0.5;
}
// The lapping: how far the water's edge stands above (or below) its still level now, in metres of height (a sea wave runs a few
// metres up a gentle beach, a lake's a hand's breadth): up quickly, back slowly, every wave with its own size along the shore.
float swash(vec2 p, float energy, float clock) {
    if (energy < 0.05) return 0.0;
    float k = floor(clock), f = clock - k;
    float run = f < 0.3 ? sin(f / 0.3 * 1.5708) : cos((f - 0.3) / 0.7 * 1.5708);
    float amp = mix(0.010, 0.13, energy) * (0.45 + 1.0 * valueNoise2(p / 24.0 + vec2(k * 7.31, k * 3.17)));
    float ragged = 0.7 + 0.6 * valueNoise2(p * 0.55 + k * 3.7);
    return amp * (run * ragged - 0.35);
}
// Foam: a torn net of bubbles, not a painted band. `cover` 0..1 is how much of the water it lies on, `px` metres a pixel: from afar
// the net is finer than a pixel and only its mean is drawn.
float foamLace(vec2 p, float cover, float px, float t) {
    if (cover <= 0.01) return 0.0;
    float far = smoothstep(0.12, 0.6, px);
    float lace = 0.5;
    if (far < 1.0) {
        vec2 q = p + (vec2(valueNoise2(p * 1.1 + t * 0.13), valueNoise2(p * 1.1 + 7.0 - t * 0.11)) - 0.5) * 0.9;
        float a = 1.0 - abs(valueNoise2(q * 1.9 + 3.0) * 2.0 - 1.0), b = 1.0 - abs(valueNoise2(q * 4.7 + 9.0) * 2.0 - 1.0);
        lace = max(a * a, b * b * 0.9) * 0.72 + valueNoise2(q * 11.0) * 0.28;
    }
    return mix(smoothstep(1.02 - cover, 1.30 - cover, lace) * min(1.0, cover * 1.6), cover * 0.62, far);
}
// The breakers on a sea shore: crests that stand up over the shoals, come in along the lines of equal depth, break in stretches and
// run out as the swash (the same clock). `depth` metres of still water. Returns (the foam's cover, how steep the crest's face is).
vec2 breakers(vec2 p, float depth, float energy, float clock) {
    if (energy < 0.5 || depth > 2.6) return vec2(0.0);
    float ph = clock + depth / 1.15;
    float k = floor(ph), g = ph - k;
    float stretch = valueNoise2(p / 15.0 + vec2(k * 5.3, k * 2.9)) * 0.75 + valueNoise2(p / 4.0 + k * 3.1) * 0.25;
    float broke = smoothstep(0.40, 0.66, stretch + 0.22 * (1.0 - smoothstep(0.2, 1.3, depth)));
    float there = (1.0 - smoothstep(1.1, 2.6, depth)) * (energy - 0.5) * 2.0;
    float front = smoothstep(0.0, 0.035, g);
    return vec2(front * (exp(-g * 12.0) * 0.88 + exp(-g * 2.6) * 0.42 * (1.0 - smoothstep(0.6, 1.0, g))) * broke * there,
                (exp(-g * g * 160.0) + exp(-(1.0 - g) * (1.0 - g) * 90.0)) * there * (0.4 + 0.6 * stretch));
}
// Drifting cloud shadows over the land: 1 in sun, a third less or so under a cloud.
float cloudShade(vec2 xy) {
    if (!feature(kFeatAtmosphere)) return 1.0;
    vec2 p = xy / 1400.0 + vec2(uTime * 0.004, uTime * 0.0025);
    float c = valueNoise2(p) * 0.6 + valueNoise2(p * 2.3 + 7.1) * 0.3 + valueNoise2(p * 5.1 + 3.7) * 0.1;
    return 1.0 - kCloudShade * smoothstep(0.5, 0.72, c);
}
// Aerial perspective: distant land fades toward the horizon, warmer toward the sun.
vec3 hazeColor(vec3 world) {
    if (!feature(kFeatAtmosphere)) return kSky;
    vec3 v = normalize(world - uEye);
    float sun = pow(max(dot(v, kSun), 0.0), 5.0);
    // Colder and darker away from the sun, a dusty amber toward it.
    vec3 away = mix(kSky * 0.94, kSky * 1.03, clamp(v.z * 2.0 + 0.5, 0.0, 1.0));
    return mix(away, kGlow, sun * 0.5);
}
// A lit colour as it is seen from the eye: lost in the haze with distance (`share`: of the full haze), and in the mist where
// it stands in it. The mist lies in the low ground, level on top, thinning upward, and drifts; from close by there is
// little of it to look through.
// What stands in a town of the Darkness is frozen through: its colours gone to ash, black ice over it in sheets, rime in
// needles, and in the ice cracks that burn with a cold light, dim by day.
float solidNoise(vec3 p) {  // (in three ways, so that a wall and the ground it stands on wear one pattern)
    float k = floor(p.z), t = p.z - k;
    return mix(valueNoise2(p.xy + k * vec2(17.3, 9.1)), valueNoise2(p.xy + (k + 1.0) * vec2(17.3, 9.1)), t * t * (3.0 - 2.0 * t));
}
float plateEdge(vec2 p) {  // how far p is from the nearest edge between two plates (cells of scattered middles)
    vec2 cell = floor(p), f = p - cell;
    float a = 9.0, b = 9.0;
    vec2 va = vec2(0.0), vb = vec2(0.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 g = vec2(float(x), float(y)), n = cell + g;
            vec2 h = fract(sin(vec2(dot(n, vec2(127.1, 311.7)), dot(n, vec2(269.5, 183.3)))) * 43758.5453);
            vec2 v = g + h - f;
            float e = dot(v, v);
            if (e < a) b = a, vb = va, a = e, va = v;
            else if (e < b) b = e, vb = v;
        }
    vec2 between = vb - va;
    return dot(0.5 * (va + vb), between / max(length(between), 1e-4));
}
vec3 frozenOver(vec3 c, vec3 world, float d) {
    float front = 1e5, f = frostHeld(world.xy, 0.0, front);
    if (front < 1e4 && front > -16.0) f = frostHeld(world.xy, 14.0 * (1.0 - shadowAt(world, vec3(0.0, 0.0, 1.0))), front);  // it clings in the shade of walls and houses
    // The light comes on: gold along its edge, and the dark heaped up before it, rolling back.
    float lit = front < 1e4 ? exp(-front * front / 9.0) : 0.0;
    vec3 gold = (c * 1.5 + 0.05) * vec3(1.0, 0.70, 0.34) * lit * (0.6 + 0.4 * kNight);
    if (front < 40.0 && front > 0.0) {
        float roll = solidNoise(vec3(world.xy * 0.13 - uTime * vec2(0.35, 0.22), world.z * 0.2)) * 0.65 + solidNoise(vec3(world.xy * 0.4 + uTime * 0.5, world.z * 0.4)) * 0.35;
        c *= 1.0 - 0.85 * smoothstep(0.3, 0.65, roll) * smoothstep(0.0, 5.0, front) * (1.0 - smoothstep(9.0, 30.0, front)) * f;
    }
    if (f <= 0.0) return c + gold;
    float near = 1.0 - smoothstep(70.0, 260.0, d), close = 1.0 - smoothstep(20.0, 75.0, d);
    float broad = solidNoise(world * vec3(0.17, 0.17, 0.12) + 3.0), mid = solidNoise(world * vec3(0.9, 0.9, 0.35));
    float small = near > 0.0 ? mix(0.5, solidNoise(world * vec3(4.7, 4.7, 1.9) + 7.0), near) : 0.5;
    float fine = close > 0.0 ? mix(0.5, solidNoise(world * vec3(19.0, 19.0, 11.0)), close) : 0.5;
    float lum = dot(c, vec3(0.30, 0.59, 0.11));
    vec3 ash = lum * vec3(0.50, 0.64, 0.84) + vec3(0.004, 0.012, 0.024) * kDay;
    c = mix(c, ash, f * 0.88);
    float sheet = smoothstep(0.36, 0.72, broad * 0.7 + mid * 0.3);
    c *= 1.0 - 0.50 * sheet * f;
    float rime = smoothstep(0.40, 0.80, mid * 0.25 + small * 0.40 + fine * 0.35) * (1.0 - 0.6 * sheet);
    c = mix(c, vec3(0.50, 0.64, 0.80) * kDay * 0.62, rime * f * 0.50);
    // Split ice: great plates and lesser ones in them, the light coming up between.
    vec2 q = world.xy + world.z * vec2(0.62, 0.41) + (vec2(mid, small) - 0.5) * 0.7;
    float open = smoothstep(0.40, 0.62, broad);
    float wide = 0.035 + 0.0011 * d;
    float crack = open > 0.0 ? (1.0 - smoothstep(wide * 0.4, wide, plateEdge(q * 0.21) / 0.21)) * open : 0.0;
    if (near > 0.0 && open > 0.4) crack = max(crack, 0.55 * near * smoothstep(0.4, 0.8, open) * (1.0 - smoothstep(wide * 0.2, wide * 0.6, plateEdge(q * 0.75 + 31.0) / 0.75)));
    float breath = 0.7 + 0.3 * sin(uTime * 0.9 + world.x * 0.11 + world.y * 0.07);
    c += vec3(0.05, 0.34, 0.62) * crack * breath * f * (0.22 + 0.95 * kNight) * mix(0.35, 1.0, near);
    return c + gold;
}
vec3 throughAir(vec3 c, vec3 world, float share) {
    float d = distance(uEye, world);
    if (uFrostCount > 0) c = frozenOver(c, world, d);
    if (kMist > 0.0 && feature(kFeatAtmosphere)) {
        float top = climateAt(world.xy).a;
        float low = smoothstep(top + 1.0, top - 9.0, world.z);
        if (low > 0.0) {
            float drift = valueNoise2(world.xy / 95.0 + vec2(uTime * 0.012, -uTime * 0.008)) * 0.65 + valueNoise2(world.xy / 31.0 - uTime * 0.017) * 0.35;
            c = mix(c, mix(kSky, kGlow, 0.25), kMist * low * smoothstep(0.22, 0.75, drift) * (1.0 - exp(-d / 210.0)) * 0.72);
        }
    }
    return mix(c, hazeColor(world), fogFactor(d) * share);
}
float snowLying(float winter) { return max(winter, kFreshSnow); }
// How much of a surface snow covers: `depth` 0 .. 1 how much has fallen (snowLying), `up` how far the face looks up. It lies in
// patches with ragged edges where there is little, and none stays on a wall.
float snowCover(float depth, float up, vec2 p) {
    if (depth <= 0.02 || up <= 0.50) return 0.0;
    float patchy = valueNoise2(p * 0.09 + 5.0) * 0.45 + valueNoise2(p * 0.47) * 0.33 + valueNoise2(p * 2.6 + 9.0) * 0.22;
    return smoothstep(patchy - 0.10, patchy + 0.16, depth * 1.22 - 0.1) * smoothstep(0.50, 0.78, up);
}
vec3 snowColour(vec2 p) { return mix(vec3(0.59, 0.65, 0.74), vec3(0.76, 0.78, 0.81), valueNoise2(p / 17.0) * 0.65 + valueNoise2(p * 0.7) * 0.35); }  // (no whiter: the sun is over 1, and burnt-out snow shows no slope)
vec3 snowedOn(vec3 c, float depth, float up, vec2 p) {
    float snow = snowCover(depth, up, p);
    return snow > 0.0 ? mix(c, snowColour(p), snow) : c;
}
// The sea from afar (farSea) is one function for the far land's sea and the sea beyond the map, made of the same parts as the
// battlefield's own water (kWaterFs: seaWaves, waterBody, waterOptics, breakers), so that no edge of the map or of the battlefield
// shows as a change of colour or of waves. `depthM`: metres of water over the bed.
// Value noise and its slope (a quintic, so no grid creases); the caller turns the lattice.
vec3 noised2(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0), du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    float a = hash12(i), b = hash12(i + vec2(1.0, 0.0)), c = hash12(i + vec2(0.0, 1.0)), d = hash12(i + vec2(1.0, 1.0));
    return vec3(a + (b - a) * u.x + (c - a) * u.y + (a - b - c + d) * u.x * u.y, du * vec2(b - a + (a - b - c + d) * u.y, c - a + (a - b - c + d) * u.x));
}
// The slope of the sea's chop, the one ripple function of every water the player can see (the battlefield's sea, the close-up
// land's, the far land's, the sea beyond the map): position and time only, so the water is the same wave wherever and at
// whatever height it is looked at, in six wavelengths from 7 m down to a hand's breadth, each fading out as it falls under a few pixels
// (`px`, metres a pixel) instead of aliasing into grit; each octave's lattice is turned, so no grid of tiles shows.
vec2 seaChop(vec2 p, float px, float t) {
    const mat2 R = mat2(0.8, -0.6, 0.6, 0.8);
    mat2 Ro = mat2(1.0, 0.0, 0.0, 1.0);
    vec2 g = vec2(0.0);
    float lam = 7.0;
    for (int k = 0; k < 6; ++k) {
        float fade = 1.0 - smoothstep(0.35 * lam, 1.3 * lam, px);
        if (fade > 0.0) {
            vec3 nz = noised2(Ro * p / lam + vec2(t * 0.30, -t * 0.24) * (1.0 + 0.6 * float(k)) + float(k) * 7.3);
            g += (nz.yz * Ro) * (0.12 / (1.0 + 0.35 * float(k))) * fade;  // (the lattice's slope, back to world axes)
        }
        Ro = Ro * R;
        lam *= 0.45;
    }
    return g;
}
// The sky as the water throws it back (kSkyFs without its stars), its cloud banks drifting in the surface as in a dark mirror. Inland
// water has land round it: what it sees low down is the dark of its far bank, not the bright horizon.
vec3 waterSky(vec3 r, float inland) {
    float up = clamp(r.z, 0.0, 1.0);
    vec3 sky = mix(kSky, kZenith, pow(up, 0.6));
    float sun = max(dot(r, kSun), 0.0);
    sky = mix(sky, kGlow, pow(sun, 5.0) * 0.4);
    if (feature(kFeatAtmosphere)) {
        vec2 q = r.xy / max(up, 0.12) * 1.3 + vec2(uTime * 0.004, uTime * 0.0015);
        float cn = valueNoise2(q) * 0.6 + valueNoise2(q * 2.3 + 3.1) * 0.4;
        sky = mix(sky, kCloud * 0.85, smoothstep(0.62 - 0.4 * kCloudCover, 0.94 - 0.4 * kCloudCover, cn) * 0.6);
    }
    return mix(sky, vec3(0.10, 0.12, 0.085) * kDay, inland * (1.0 - smoothstep(0.05, 0.38, up)) * 0.55);
}
// The surface of a water over its bed, seen from the eye: xyz the light it sends (what it scatters, the sky in it and the sun's
// glitter, already weighed by how much of the bed each hides), w how much of the bed it hides. `n` its waves, `px` metres a pixel (the
// waves too fine to draw still roughen it: a wider, fainter glitter), `lit` 1 in the sun. The near and the far water both use it.
vec4 waterOptics(vec3 world, vec3 n, vec3 body, float cover, float inland, float px, float lit) {
    vec3 v = normalize(uEye - world);
    float rough = smoothstep(0.0, 0.6, px);
    float nv = max(dot(n, v), 0.0);
    float fres = 0.035 + 0.965 * pow(1.0 - min(nv + 0.04 + 0.05 * rough, 1.0), 4.5);
    vec3 r = reflect(-v, n);
    r.z = abs(r.z) + 0.10 * rough;
    vec3 sky = waterSky(normalize(r), inland);
    float nh = max(dot(n, normalize(kSun + v)), 0.0);
    float glint = pow(nh, mix(700.0, 130.0, rough)) * mix(1.3, 0.32, rough) + pow(nh, 60.0) * 0.07;
    glint *= 1.0 - 0.8 * smoothstep(0.7, 0.95, kCloudCover);  // (no hard glitter under an overcast)
    vec3 c = body * (0.62 + 0.38 * lit) * kDay * cover * (1.0 - fres) + sky * fres + kSunlight * glint * lit;
    return vec4(c, 1.0 - (1.0 - cover) * (1.0 - fres));
}
// The open sea's waves: a long swell from the west with a cross-swell in it, bent and broken by the wind so that no grid of crests
// shows from high up, the chop on top; each fades to nothing before it is finer than a pixel.
vec2 seaWaves(vec2 p, float px, float t) {
    vec2 w = p + (vec2(valueNoise2(p / 70.0 + t * 0.02), valueNoise2(p / 70.0 + 9.0 - t * 0.02)) - 0.5) * 46.0;
    float gust = 0.35 + 0.9 * valueNoise2(p / 160.0 + vec2(t * 0.02, 0.0));
    vec2 g = vec2(0.8, 0.6) * cos(dot(w, vec2(0.8, 0.6)) * 0.21 - t * 1.1) * 0.075 * (1.0 - smoothstep(3.0, 9.0, px));
    g += vec2(-0.3, 0.95) * cos(dot(w, vec2(-0.3, 0.95)) * 0.37 - t * 1.6) * 0.05 * (1.0 - smoothstep(1.7, 5.0, px));
    return g * gust + seaChop(p, px, t) * (0.6 + 0.5 * gust);
}
vec3 farSea(vec2 p, vec3 world, float depthM) {
    // Open sea reads as deep wherever it is more than a few metres down: the continental shelf is only 5 to 13 m under the sea, the
    // battlefield's bed and the far land's field are at those depths, and the sea beyond the field is a flat 12, so by the bed's
    // own depth the sea showed a pale rectangle at the battlefield and a hard line at the field's edge. Only the shallows keep
    // their depth (the shelf, the foam, which read from 0 to 3 m).
    depthM = mix(depthM, max(depthM, 12.0), smoothstep(2.5, 7.0, depthM));
    float px = uPxScale * distance(uEye, world);
    vec3 n = normalize(vec3(-seaWaves(p, px, uTime), 1.0));
    vec3 v = normalize(uEye - world);
    float cover = waterCover(depthM, v.z, 1.0, 0.0);
    // (Great patches of it are darker and lighter: cloud, wind and weed. A flat sheet of one blue is what a map's sea is.)
    vec3 body = waterBody(depthM, 1.0, 0.0) * (0.82 + 0.36 * valueNoise2(p / 210.0 + 4.0)) * (0.92 + 0.16 * valueNoise2(p / 47.0));
    vec4 o = waterOptics(world, n, body, cover, 0.0, px, cloudShade(p));
    vec3 c = o.rgb + vec3(0.36, 0.32, 0.23) * kDay * (1.0 - o.a);  // the sand under the shoals
    float clock = waveClock(p, 1.0);
    vec2 br = breakers(p, depthM, 1.0, clock);
    return mix(c, vec3(0.78, 0.82, 0.82) * kDay, foamLace(p, br.x, px, uTime) * 0.9);
}
// How much of the sea a water surface is, by its level above the sea's: a river's surface falls to nothing over the flare of its
// mouth (Continent::computeRiverSurfaces), so by level alone the estuary runs from the river's look into the sea's, in the far
// land, the ribbons and the battlefield's water alike. A lake stands higher and is none of it.
float seaWeight(float surface) { return 1.0 - smoothstep(0.1, 2.0, surface); }
// Inland water from afar (rivers' ribbons, lakes, pools): the one colour, from depth in metres: the bed shows through the
// shallows and the silt-green gives way to deep blue, as on the battlefield (inlandWater), in the clouds' shade.
vec3 farInland(vec2 p, float depthM) {
    return inlandWater(depthM, p) * (0.8 + 0.2 * cloudShade(p)) * kDay;
}

// The still water's finish from afar, one function for the far land's lakes and the river ribbons that run into them (so a river
// and the lake it feeds are one sheet, with no seam where the ribbon gives way): the sky in the surface, more at grazing angles,
// a broad glitter in the sun, and slow patches of light and dark. `lake`: 1 for still inland water, 0 where the sea's own look rules.
vec3 farWaterSheen(vec3 w, vec2 p, vec3 world, float lake) {
    if (lake <= 0.0) return w;
    float px = uPxScale * distance(uEye, world);
    vec3 wn = normalize(vec3(-seaChop(p, px, uTime) * 0.5, 1.0));  // (kWaterFs: the same ripple)
    vec4 o = waterOptics(world, wn, vec3(0.0), 0.0, 1.0, px, cloudShade(p));
    w = mix(w, w * (1.0 - o.a) + o.rgb, lake);
    return w * mix(1.0, 0.86 + 0.28 * valueNoise2(p / 45.0 + 2.0), lake);
}

// ---------------------------------------------------------------- under water
// When the eye is below the water (game/underwater.h): the whole scene is tinted and fogged by exponential absorption (reds die
// first), lit by drifting caustics, the surface seen from below is a bright window with total internal reflection round it. All
// of it is gated by uUw.x, 0 while the eye is above the surface (the one comparison is all the surface costs), and fades in over
// +-0.3 m of the eye about the surface. Nothing here is the simulation's.
uniform vec4 uUw;  // x: the look, 0 above .. 1 under; y: metres the eye is below the surface; z: murk, 0 sea .. 1 river; w: the surface's height
// Visibility (the distance at which a thing is 1/e of itself, in green; underwater.cpp waterVisibility has the same numbers).
const float kUwVisShallow = 30.0, kUwVisDeep = 8.0, kUwVisMurk = 0.7;
const vec3 kUwAbsorb = vec3(3.0, 1.0, 0.7);    // red is lost three times as fast as green, blue a little slower
const vec3 kUwLight = vec3(0.10, 0.035, 0.02); // and the sun's light fades with depth, per metre
float uwVisibility(float depth) { return mix(kUwVisShallow, kUwVisDeep, smoothstep(0.0, 20.0, depth)) * (1.0 - kUwVisMurk * uUw.z); }
// The water's own colour at a depth, lit from above: the sea's (farSea) clear teal to deep blue, a lake's (inlandWater), a river's silt-green.
vec3 uwWaterColour(float depth) {
    vec3 sea = mix(vec3(0.20, 0.52, 0.52), vec3(0.05, 0.22, 0.38), smoothstep(0.0, 18.0, depth));
    vec3 lake = mix(vec3(0.18, 0.42, 0.38), vec3(0.05, 0.20, 0.30), smoothstep(0.0, 12.0, depth));
    vec3 river = mix(vec3(0.26, 0.36, 0.22), vec3(0.12, 0.20, 0.16), smoothstep(0.0, 6.0, depth));
    vec3 base = mix(mix(sea, lake, min(uUw.z * 2.0, 1.0)), river, clamp(uUw.z * 2.0 - 1.0, 0.0, 1.0));
    return base * kDay * exp(-kUwLight * depth * 0.5) * (0.95 + 0.05 * sin(uTime * 0.8));  // (the light's slow bob)
}
// Light through the waves: thin bright lines where two drifting noise fields cross, in two sizes.
float uwCaustic(vec2 p, float t) {
    float a = 1.0 - abs(valueNoise2(p * 0.8 + vec2(t * 0.35, t * 0.2)) - valueNoise2(p * 1.3 + vec2(-t * 0.25, 3.1 + t * 0.3))) * 2.6;
    float b = 1.0 - abs(valueNoise2(p * 2.1 + vec2(-t * 0.5, 9.0)) - valueNoise2(p * 3.4 + vec2(t * 0.4, 5.0 - t * 0.3))) * 3.2;
    return pow(clamp(a, 0.0, 1.0), 5.0) * 1.0 + pow(clamp(b, 0.0, 1.0), 5.0) * 0.5;
}
float uwFogFactor(float haze, float d) { return uUw.x <= 0.0 ? haze : mix(haze, 1.0 - exp(-d / uwVisibility(uUw.y)), uUw.x); }
float uwFull(float scaled, float full) { return mix(scaled, full, uUw.x); }
vec3 uwSky() { return uUw.x <= 0.0 ? kSky : mix(kSky, uwWaterColour(uUw.y), uUw.x); }
// Scene colour `c` of a thing at `world`, seen through the water: lit less (red first), the caustics on what is below the surface,
// lost to the water's colour with distance (red first), the shafts of light in it.
vec3 underwaterApply(vec3 c, vec3 world) {
    if (uUw.x <= 0.0) return c;
    float d = distance(uEye, world);
    float fragDepth = max(uUw.w - world.z, 0.0);
    float avg = 0.5 * (uUw.y + fragDepth);
    vec3 T = exp(-kUwAbsorb * d / uwVisibility(avg));
    float wet = smoothstep(0.0, 0.3, fragDepth);
    float caust = wet > 0.0 && fragDepth < 14.0 ? uwCaustic(world.xy + world.z * 0.35, uTime) * wet * exp(-fragDepth * 0.22) : 0.0;  // (fades with depth: not worked out where it cannot show)
    vec3 lit = c * exp(-kUwLight * fragDepth) * (1.0 + 1.6 * caust);
    vec3 fog = uwWaterColour(avg);
    vec3 v = (world - uEye) / max(d, 1e-3);
    float shaft = valueNoise2(v.xy / (abs(v.z) + 0.45) * 0.8 + vec2(uTime * 0.05, 0.0));
    fog *= 1.0 + 0.7 * (shaft - 0.45) * clamp(v.z + 0.5, 0.0, 1.0) * exp(-uUw.y * 0.08);
    return mix(c, lit * T + fog * (1.0 - T), uUw.x);
}
// The bed (the terrain's own colour, `under` how far under the water it is): silt, a green slime, ripples in the sand.
vec3 uwBed(vec3 albedo, vec2 p, float under) {
    if (uUw.x <= 0.0 || under <= 0.0) return albedo;
    float silt = valueNoise2(p * 0.6 + 4.0), ripple = valueNoise2(p * vec2(2.3, 6.1) + 1.3) * 0.6 + valueNoise2(p * vec2(5.1, 2.0) + 8.0) * 0.4;
    vec3 bed = mix(vec3(0.27, 0.32, 0.20), vec3(0.46, 0.41, 0.29), silt) * (0.72 + 0.5 * ripple);
    bed = mix(bed, vec3(0.10, 0.20, 0.12), smoothstep(0.55, 0.85, valueNoise2(p * 0.22 + 20.0)) * 0.5);  // algae
    return mix(albedo, bed, 0.65 * under * uUw.x) * mix(1.0, 0.85, uUw.x);
}
// How far the surface's underside has taken over from its top as the eye goes down through it (0 at the surface, 1 at 0.3 m): no pop.
float uwUnder() { return smoothstep(0.0, 0.3, uUw.y); }
// The surface seen from below: inside the window (48.6 degrees of the vertical) the sky, bright and shimmering through the waves; round
// it the water's total internal reflection of its own bed, dark.
vec3 uwUnderside(vec3 world) {
    vec3 v = normalize(world - uEye);
    vec2 g = vec2(valueNoise2(world.xy * 0.4 + uTime * vec2(0.3, 0.2)), valueNoise2(world.xy * 0.4 + 7.0 - uTime * vec2(0.2, 0.3))) - 0.5;
    vec3 n = normalize(vec3(g * 0.6, 1.0));
    float cosI = clamp(dot(v, n), 0.0, 1.0);
    float window = smoothstep(0.58, 0.72, cosI);
    float shimmer = uwCaustic(world.xy * 0.7, uTime * 1.3);
    vec3 sky = vec3(0.62, 0.82, 0.92) * kDay * (0.85 + 0.55 * shimmer);
    vec3 mirror = uwWaterColour(uUw.y + 1.5) * (0.5 + 0.35 * valueNoise2(world.xy * 0.9 + uTime * 0.2));
    return mix(mirror, sky, window);
}
)";

// ---------------------------------------------------------------- terrain
// What every land fragment shader shares (the terrain's, the close-up
// land's and the coarse land's): prefixed to their bodies.
#define ILLYRIA_LAND_FS R"(
// Distance to the nearest hex edge for a pointy-top hex grid of circumradius s.
float hexEdge(vec2 p, float s) {
    vec2 r = vec2(1.0, 1.7320508);
    vec2 h = r * 0.5;
    vec2 a = mod(p / s, r) - h;
    vec2 b = mod(p / s - h, r) - h;
    vec2 g = dot(a, a) < dot(b, b) ? a : b;
    g = abs(g);
    return 0.5 - max(dot(g, normalize(vec2(1.0, 1.7320508))), g.x);
}
float fbm3(vec2 p) { return valueNoise2(p) * 0.55 + valueNoise2(p * 2.1 + 3.7) * 0.3 + valueNoise2(p * 4.3 + 9.1) * 0.15; }
// The land is shaded as a painter shades a map of it: every slope turned further to or from the low sun than it
// lies, so a knoll a few metres high throws a lit face and a dark one and the lie of the land reads at a glance,
// from any height (the true normal still places the shadows and wets the banks).
vec3 reliefNormal(vec3 n) { return normalize(vec3(n.xy * 2.2, n.z)); }
// The sun on the land: a face turned full to it takes a little more than level ground does, not so much that pale rock burns out.
float landSun(vec3 n) {
    float s = max(dot(reliefNormal(n), kSun), 0.0);
    return min(s, 0.66) + 0.45 * max(s - 0.66, 0.0);
}
vec3 flowerDrift(vec2 p) {
    float k = valueNoise2(p * 0.0071 + 70.0);
    return k < 0.42 ? vec3(0.74, 0.66, 0.16) : k < 0.58 ? vec3(0.62, 0.66, 0.40) : vec3(0.45, 0.41, 0.56);
}
// Open country is not lawn: over the meadows lie broad reaches of moor (heather, bracken and dead grass, brown and
// dun), a few hundred metres across with ragged edges, the same on every kind of land shader.
vec3 moorland(vec3 meadow, vec2 p) {
    float reach = smoothstep(0.50, 0.68, valueNoise2(p * 0.0045 + 17.0) * 0.6 + valueNoise2(p * 0.017 + 3.0) * 0.28 + valueNoise2(p * 0.07 + 9.0) * 0.12);
    // And meadows in flower: drifts of one kind together, buttercup, daisy or cornflower, that tell one field from the next.
    float drift = smoothstep(0.60, 0.80, valueNoise2(p * 0.026 + 47.0));  // (each noise only where it shows: this is asked of every pixel of land)
    if (drift > 0.0) meadow = mix(meadow, flowerDrift(p), drift * smoothstep(0.35, 0.75, valueNoise2(p * 0.21 + 13.0)) * 0.42);
    if (reach <= 0.0) return meadow;
    vec3 moor = mix(vec3(0.40, 0.34, 0.20), vec3(0.31, 0.29, 0.21), valueNoise2(p * 0.11 + 5.0));
    moor = mix(moor, vec3(0.42, 0.25, 0.33), smoothstep(0.6, 0.85, valueNoise2(p * 0.05 + 31.0)) * 0.55);  // heather in flower
    return mix(meadow, moor, reach * 0.62);
}
// The land in its climate, near and far alike: in the parched south the green goes to gold and the bare earth red, in the
// autumn country it turns russet and ochre. Only what is green turns, by how green it is, so roads and stone keep their own.
vec3 climateLand(vec3 c, vec4 climate, vec2 p) {
    if (climate.g + climate.b <= 0.01) return c;
    float lum = dot(c, vec3(0.30, 0.59, 0.11));
    float green = smoothstep(-0.06, 0.05, c.g - max(c.r * 0.96, c.b));
    float patches = valueNoise2(p * 0.021 + 3.0) * 0.6 + valueNoise2(p * 0.11 + 19.0) * 0.4;
    vec3 parched = mix(vec3(1.62, 1.18, 0.56), vec3(1.55, 0.88, 0.50), smoothstep(0.42, 0.70, patches)) * (lum * 1.02 + 0.04);
    vec3 turned = mix(vec3(1.34, 1.05, 0.42), vec3(1.46, 0.82, 0.40), smoothstep(0.38, 0.72, patches)) * lum;
    c = mix(c, turned, climate.g * green * 0.62);
    c = mix(c, parched, climate.b * green * 0.88);
    return mix(c, c * vec3(1.20, 0.88, 0.66), climate.b * (1.0 - green) * smoothstep(0.02, 0.10, c.r - c.b));
}
// Stone is not one grey: it runs from blue slate to tan over a hundred metres, banded where its beds are cut across, and the south's is red.
vec3 stoneHue(vec3 stone, vec2 p, float z, float steep, float dry) {
    float vein = valueNoise2(p / 74.0 + 9.0);
    stone *= mix(vec3(0.90, 0.97, 1.08), vec3(1.16, 1.01, 0.82), smoothstep(0.28, 0.72, vein));
    float bed = sin(z * 0.85 + vein * 11.0 + valueNoise2(p / 12.0) * 2.4);
    stone *= mix(vec3(1.0), mix(vec3(0.80, 0.80, 0.84), vec3(1.17, 1.04, 0.86), bed * 0.5 + 0.5), 0.75 * steep);
    return mix(stone, stone * vec3(1.17, 0.94, 0.77), dry);
}
// Territory (sim conquest_territory.cpp): one texel per conquest hex, the
// holder's colour with alpha for how firmly; drawn on the conquest map only.
uniform sampler2D uTerritory;
uniform vec4 uTerritoryInfo;  // xy: the battlefield's origin on the continent (m); z: tint strength, 0 off
// The conquest hex (column, row) nearest p in continent metres: 89 m apart,
// rows 77.08 m apart, odd rows half a hex east (as Conquest::hexOfMetres).
ivec2 conquestHex(vec2 p) {
    const float rowH = 77.08;
    float r0 = floor(p.y / rowH);
    vec2 best = vec2(0.0);
    float bd = 1e20;
    for (int k = 0; k < 2; ++k) {
        float r = r0 + float(k);
        float shift = mod(r, 2.0) * 44.5;
        float col = floor((p.x - shift + 44.5) / 89.0);
        vec2 d = p - vec2(col * 89.0 + shift, r * rowH);
        float dd = dot(d, d);
        if (dd < bd) { bd = dd; best = vec2(col, r); }
    }
    return ivec2(best);
}
// The Conquest's hexes, over all land alike and laid on the continent's own (so they run on unbroken across the
// battlefield's edge): whose land each is, and from high up the hexes' own outlines. Only where land is held, which is
// the Conquest: a Skirmish reckons no territory, and no line is drawn on its ground.
vec3 landGrids(vec3 c, vec2 xy) {
    if (uTerritoryInfo.z <= 0.0 || uCamDist <= 170.0) return c;
    vec2 land = xy + uTerritoryInfo.xy;
    float e = hexEdge(land, 89.0);
    // Whose land: a faint wash of the holder's colour, stronger along each hex's rim.
    ivec2 size = textureSize(uTerritory, 0);
    vec4 t = texelFetch(uTerritory, clamp(conquestHex(land), ivec2(0), size - 1), 0);
    float rim = 1.0 - smoothstep(0.0, max(0.035, fwidth(e) * 2.5), e);
    float k = uTerritoryInfo.z * t.a * (0.13 + 0.42 * rim) * smoothstep(170.0, 300.0, uCamDist);
    c = mix(c, t.rgb, k);
    float bigFade = smoothstep(600.0, 1350.0, uCamDist) * 0.3;
    if (bigFade > 0.0) c = mix(c, vec3(0.95, 0.9, 0.78), bigFade * (1.0 - smoothstep(0.0, fwidth(e) * 1.5, e)));
    return c;
}
// The land's look from afar, from its base colour and ground kinds (weights of
// forest, rock, swamp and water): the coarse land's (kFarFs), and the
// battlefield's and the close-up land's as the camera rises, so they all look
// alike from high up.
// The far land's waterline (kinds.w = 1) wanders a little between samples.
float farShoreWobble(vec2 p) { return (valueNoise2(p / 23.0) - 0.5) * 0.08 + (valueNoise2(p / 7.0) - 0.5) * 0.03; }
// How much crown covers the ground at p: the trees of the whole continent summed (game::FarForest), the same trees
// the cards are drawn for, so the canopy the land shows from afar is under exactly the trees that stand there.
uniform sampler2D uForestMap;  // R8, linear: crown cover, 8 m texels
uniform vec4 uForestRect;      // the map's corner (metres), and 1 / its size
float forestCover(vec2 p) { return texture(uForestMap, (p - uForestRect.xy) * uForestRect.zw).r; }
vec3 farAlbedo(vec3 base, vec4 kinds, vec3 world, inout vec3 n) {
    vec3 albedo = base;
    vec2 p = world.xy;
    vec4 climate = climateAt(p);
    // Ground kinds meet along ragged, natural edges instead of the grid.
    float edge = (fbm3(p / 140.0) - 0.5) * 0.9 + (valueNoise2(p / 28.0) - 0.5) * 0.35;
    // Forest is where the trees are (not a ground kind painted in blotches): their cover, from the cards' own
    // positions, grows to a solid canopy as the cards shrink to specks.
    float canopyWeight = mix(0.55, 1.0, smoothstep(250.0, 2500.0, uCamDist));
    float forest = smoothstep(0.1, 0.4, forestCover(p) * canopyWeight * 1.6 + edge * 0.1);
    float rock = smoothstep(0.4, 0.6, kinds.y + edge * 0.55);
    float swamp = smoothstep(0.4, 0.6, kinds.z + edge);
    float water = step(1.0, kinds.w + farShoreWobble(p));
    float slope = 1.0 - n.z;
    // Meadows: lush and dry patches, as on the battlefield.
    float land = 1.0 - water;
    float pxm = uPxScale * distance(uEye, world);  // metres a pixel spans here: patterns finer than a pixel or two fade to their mean
    // Farmland on the gentle plain: a patchwork of fields (pasture, crops, plough and hay), rows in each, hedged at the edges. The
    // frame is turned a different way in each 400 m square so no grid shows; the patchwork fades to its mean colour before it shimmers.
    float open = land * (1.0 - max(max(forest, rock), swamp)) * step(base.r, 0.55);
    float farm = smoothstep(0.55, 0.68, valueNoise2(p / 240.0 + 17.0)) * (1.0 - smoothstep(0.05, 0.12, slope)) * open;
    if (farm > 0.0) {
        float a = hash12(floor(p / 400.0)) * 3.14159;
        vec2 u = vec2(cos(a) * p.x + sin(a) * p.y, -sin(a) * p.x + cos(a) * p.y);
        vec2 q = u / vec2(46.0, 78.0) + vec2(hash12(floor(p / 400.0) + 3.0) * 9.0);
        vec2 cid = floor(q), cf = fract(q);
        float hf = hash12(cid + 41.0);
        vec3 crop = hf < 0.28 ? vec3(0.32, 0.46, 0.18) : hf < 0.5 ? vec3(0.58, 0.52, 0.27) : hf < 0.7 ? vec3(0.42, 0.33, 0.21) : hf < 0.85 ? vec3(0.52, 0.55, 0.29) : vec3(0.26, 0.38, 0.16);
        float rows = 0.5 + 0.5 * sin(u.y * 6.2832 / 3.2 + hf * 20.0);
        float rowFade = 1.0 - smoothstep(0.9, 2.2, pxm);
        crop *= 1.0 + (rows - 0.5) * 0.24 * rowFade * (hf < 0.7 ? 1.0 : 0.4);
        vec2 ed = min(cf, 1.0 - cf) * vec2(46.0, 78.0);
        float hedge = 1.0 - smoothstep(0.4, 1.4 + pxm * 0.6, min(ed.x, ed.y));
        crop = mix(crop, vec3(0.12, 0.20, 0.07), hedge * 0.7);
        albedo = mix(albedo, mix(albedo, crop, 0.75), farm);
    }
    if (open * (1.0 - farm) > 0.0) {  // (the meadow's noise only where there is meadow: woods, fields, rock and water never show it)
        float lush = valueNoise2(p * 0.045 + 3.1) * 0.65 + valueNoise2(p * 0.13 + 8.7) * 0.35;
        vec3 meadow = moorland(mix(vec3(0.55, 0.50, 0.23), vec3(0.20, 0.39, 0.12), lush), p) * (0.9 + 0.2 * valueNoise2(p * 0.4));
        albedo = mix(albedo, mix(albedo, meadow, 0.7), open * (1.0 - farm));
    }
    // A wood throws its shadow across the open ground beside it, away from the sun: the forest's edge reads.
    if (open > 0.0 && forest < 0.5) {
        float behind = forestCover(p + normalize(kSun.xy) * (6.0 + pxm * 2.0));
        albedo *= 1.0 - 0.38 * smoothstep(0.25, 0.7, behind * canopyWeight * 1.6) * open;
    }
    // Each kind's look is worked out only where the kind is (the noise is most of this function's cost, and
    // most land is meadow): the same picture as working all of them out and weighing them by nothing.
    // Forest canopy: crowns and gaps, lit as a rough surface.
    if (forest > 0.0) {
        // Crowns: lumps of a few metres, each lit on its sun side and dark where they part (fine, from a pixel or two across).
        float crowns = fbm3(p / 9.0) * 0.7 + valueNoise2(p / 3.4 + 11.0) * 0.5 * (1.0 - smoothstep(1.2, 3.0, pxm)) + 0.15;
        vec3 canopy = mix(vec3(0.045, 0.10, 0.035), vec3(0.24, 0.34, 0.12), smoothstep(0.2, 0.95, crowns));
        // Turning leaves: a patch here and there, and in the autumn country the most of the wood, gold and rust by the tree.
        float turning = max(smoothstep(0.78, 0.9, valueNoise2(p / 160.0 + 5.0)) * 0.5, climate.g * smoothstep(0.25, 0.6, valueNoise2(p / 11.0 + 3.0)) * 0.9);
        canopy = mix(canopy, mix(vec3(0.52, 0.36, 0.09), vec3(0.46, 0.17, 0.06), valueNoise2(p / 17.0)) * (0.45 + 0.75 * crowns), turning);
        albedo = mix(albedo, canopy, forest * land);
        n = normalize(n + vec3(valueNoise2(p / 6.0) - 0.5, valueNoise2(p / 6.0 + 4.0) - 0.5, 0.0) * 0.5 * forest);
    }
    // Relief finer than the mesh's 16 m cells: ridged noise tilts the normal on slopes (spurs and gullies a few metres to a dozen
    // across), the more the steeper the ground, and fades before it shimmers (feature size against pixel size).
    float rough = smoothstep(0.05, 0.26, slope) * (1.0 - smoothstep(2.5, 6.0, pxm)) * land;
    if (rough > 0.0) {
        vec3 ra = noised2(p / 14.0 + 21.0), rb = noised2(mat2(0.8, -0.6, 0.6, 0.8) * p / 5.5 + 3.0);
        vec2 ga = ra.yz * (ra.x > 0.5 ? 1.0 : -1.0) * (3.0 / 14.0) * 2.0;
        vec2 gb = (rb.yz * (rb.x > 0.5 ? 1.0 : -1.0)) * mat2(0.8, -0.6, 0.6, 0.8) * (1.1 / 5.5) * 2.0;
        n = normalize(n + vec3(ga + gb, 0.0) * rough * 0.55);
        slope = 1.0 - n.z;
    }
    // Rock: strata, crags and scree.
    if (rock > 0.0 || slope > 0.3) {
        // Broken bands, warped hard so they read as rock, not contour lines.
        float strata = smoothstep(0.1, 0.9, 0.5 + 0.5 * sin((world.z + 0.45 * dot(p, vec2(0.8, 0.6))) * 0.3 + fbm3(p / 90.0) * 26.0 + valueNoise2(p / 11.0) * 3.0));  // beds dip across the contours
        // Beds read on cliffs, not as fingerprint ridges across a gentle slope: banded by slope, and gone before they alias.
        strata = mix(0.5, strata, smoothstep(0.22, 0.6, slope) * (1.0 - smoothstep(4.0, 12.0, pxm)));
        float seam = abs(valueNoise2(p / 6.0 + vec2(0.0, world.z * 0.4)) - 0.5);  // the cracks
        float tone = fbm3(p / 18.0) * 0.6 + 0.2;
        vec3 stone = mix(vec3(0.40, 0.38, 0.36), vec3(0.56, 0.53, 0.49), tone) * (0.9 + 0.14 * strata) * (0.94 + 0.12 * valueNoise2(p / 5.0));
        // Cliffs dark, ledges and scree pale: the shape of the range reads from afar.
        stone *= 0.9 + 0.18 * strata;
        stone *= mix(1.08, 0.72, smoothstep(0.3, 0.75, slope));
        // (The cracks, the isolines of a noise, drew worms and fingerprints across the rock at mid distance: not drawn from afar.)
        stone *= 1.0 - 0.14 * (1.0 - smoothstep(0.0, 0.05, seam)) * (1.0 - smoothstep(0.35, 0.9, pxm));
        stone = stoneHue(stone, p, world.z, smoothstep(0.12, 0.45, slope) * (1.0 - smoothstep(3.0, 9.0, pxm)), climate.b);
        stone = mix(stone, vec3(0.32, 0.36, 0.20), smoothstep(0.55, 0.75, valueNoise2(p / 35.0 + 2.0)) * 0.55 * (1.0 - smoothstep(0.2, 0.5, slope)));  // lichen and scrub
        // Bare rock on the steeps and the heights; alpine turf holds on the
        // gentler mountain ground and climbs the ravines, so the cover follows the land.
        // (Heights here are the mountains' own: a third of the first design's, Continent::peakHeight.)
        float high = smoothstep(63.0, 107.0, world.z + (fbm3(p / 80.0) - 0.5) * 23.0);
        float bare = smoothstep(0.12, 0.32, slope + high * 0.3 + (fbm3(p / 45.0) - 0.5) * 0.18);
        float rocky = max(rock * bare, smoothstep(0.3, 0.55, slope)) * land;
        vec3 turf = mix(vec3(0.36, 0.40, 0.20), vec3(0.47, 0.45, 0.27), fbm3(p / 30.0)) * (0.92 + 0.16 * valueNoise2(p / 7.0));
        albedo = mix(albedo, turf, rock * (1.0 - bare) * land);
        albedo = mix(albedo, stone, rocky);
        vec2 crag = vec2(fbm3(p / 22.0) - 0.5, fbm3(p / 22.0 + 7.0) - 0.5);
        vec2 crag2 = vec2(valueNoise2(p / 7.0) - 0.5, valueNoise2(p / 7.0 + 5.0) - 0.5) * (1.0 - smoothstep(2.0, 5.0, pxm));
        n = normalize(n + vec3(crag, 0.0) * 0.5 * rocky + vec3(crag2, 0.0) * 0.55 * rocky);
    }
    if (swamp > 0.0) {
        // Reed and sedge, dark mud, and open pools that pick up the sky.
        float pools = smoothstep(0.52, 0.64, fbm3(p / 26.0));
        float tussock = valueNoise2(p / 2.6) * (1.0 - smoothstep(1.0, 3.0, pxm));
        vec3 marsh = mix(vec3(0.17, 0.22, 0.11), vec3(0.30, 0.34, 0.16), fbm3(p / 11.0 + 4.0)) * (0.85 + 0.3 * tussock);
        marsh = mix(marsh, vec3(0.16, 0.26, 0.28), pools * 0.8);
        marsh = mix(marsh, vec3(0.26, 0.36, 0.40), pools * smoothstep(0.7, 0.95, valueNoise2(p / 5.0)) * 0.6);
        albedo = mix(albedo, marsh, swamp * land);
    }
    albedo = climateLand(albedo, climate, p);
    // Snow, over all of it but the cliffs; the woods' crowns hold it in clumps and show dark between.
    float snow = snowCover(snowLying(climate.r), n.z + 0.08, p) * land;
    if (snow > 0.0) albedo = mix(albedo, snowColour(p), snow * (1.0 - 0.45 * forest * smoothstep(0.75, 0.3, valueNoise2(p / 5.0))));
    return albedo;
}
)"
// The highest water among the nine samples about this one (-1e6 where all are dry): the ground's shader works a shore out only where
// there is any (vShore), and what grows and lies along it (kCoverVs) keeps out of it.
#define ILLYRIA_WATER_ABOUT R"(
uniform sampler2D uWaterTex;
float waterAbout(vec2 c) {
    float w = -1.0e6;
    for (int k = 0; k < 9; ++k) w = max(w, texelFetch(uWaterTex, texCell(c + vec2(k % 3, k / 3) - 1.0, uCells), 0).r);
    return w;
}
)"
inline const char* kTerrainVs = ILLYRIA_WATER_ABOUT R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
out vec3 vWorld;
out vec3 vNormal;
out float vHollow;
out float vShore;
void main() {
    vWorld = aPos;
    vNormal = aNormal;
    vHollow = hollowAt(aPos.xy, aPos.z);
    vShore = step(-1000.0, waterAbout(floor(aPos.xy / uCellSize + 0.5)));
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";
// The close-up land off the battlefield: one 16 x 16 cell grid per chunk,
// instanced, its heights from the (repeating) height texture, with a skirt
// hanging from its edges to hide any crack with the coarser land.
inline const char* kPatchVs = ILLYRIA_WATER_ABOUT R"(
layout(location = 0) in vec3 aGrid;   // sample in the chunk (0..16), and 1 on the skirt
layout(location = 1) in vec2 aChunk;  // per instance: the chunk's corner
out vec3 vWorld;
out vec3 vNormal;
out float vHollow;
out float vShore;
void main() {
    vec2 c = floor(aChunk / uCellSize + 0.5) + aGrid.xy;
    float z = heightTexel(c);
    float l = heightTexel(c - vec2(1, 0)), r = heightTexel(c + vec2(1, 0));
    float d = heightTexel(c - vec2(0, 1)), u = heightTexel(c + vec2(0, 1));
    vNormal = normalize(vec3(l - r, d - u, 2.0 * uCellSize));
    vWorld = vec3(c * uCellSize, z - aGrid.z * 10.0);
    vHollow = hollowAt(c * uCellSize, z);
    vShore = step(-1000.0, waterAbout(c));
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";
// ---------------------------------------------------------------- the shore
// Where the water's edge is drawn, one rule for the water (kWaterFs) and for the land beside it (the terrain's shaders), which must
// agree to the centimetre: the water draws what is under its level, the land the wet sand, the foam and the thin sheet run up the
// beach. The simulation keeps its water in 4 m samples, wet or dry, and its ground in 4 m triangles, so its own edge is a ruler's
// line or a saw's. Here the edge comes from the ground and the samples through one cubic B-spline (smooth curves), stands back by an
// uneven few centimetres to a hand's breadth of height (coves and spits, large and small), and laps (swash). Only the picture:
// where a man wades is the simulation's.
#define ILLYRIA_SHORE R"(
struct Shore {
    float still;  // metres of water over the bed at the water's still level; negative: how far the ground stands over it
    float depth;  // the same with the wave of the moment (the caller adds swash)
    float surf;   // the water's surface, metres
    float near;   // 0 .. 1: whether there is water about at all
    float grad;   // how fast `still` changes with distance (rise over run)
};
vec4 waterRow(vec2 c) {  // the four water samples of a row
    return vec4(texelFetch(uWaterTex, texCell(c, uCells), 0).r, texelFetch(uWaterTex, texCell(c + vec2(1, 0), uCells), 0).r,
                texelFetch(uWaterTex, texCell(c + vec2(2, 0), uCells), 0).r, texelFetch(uWaterTex, texCell(c + vec2(3, 0), uCells), 0).r);
}
vec4 heightRow(vec2 c) { return vec4(heightTexel(c), heightTexel(c + vec2(1, 0)), heightTexel(c + vec2(2, 0)), heightTexel(c + vec2(3, 0))); }
Shore shoreAt(vec2 p) {
    vec2 f = p / uCellSize, i = floor(f), t = f - i, u = 1.0 - t, t2 = t * t, t3 = t2 * t;
    vec4 wx = vec4(u.x * u.x * u.x, 4.0 - 6.0 * t2.x + 3.0 * t3.x, 1.0 + 3.0 * t.x + 3.0 * t2.x - 3.0 * t3.x, t3.x) / 6.0;
    vec4 wy = vec4(u.y * u.y * u.y, 4.0 - 6.0 * t2.y + 3.0 * t3.y, 1.0 + 3.0 * t.y + 3.0 * t2.y - 3.0 * t3.y, t3.y) / 6.0;
    vec4 dx = vec4(-u.x * u.x, 3.0 * t2.x - 4.0 * t.x, 1.0 + 2.0 * t.x - 3.0 * t2.x, t2.x) * 0.5;
    vec4 dy = vec4(-u.y * u.y, 3.0 * t2.y - 4.0 * t.y, 1.0 + 2.0 * t.y - 3.0 * t2.y, t2.y) * 0.5;
    // (Row by row with dot products: weights picked out of vectors by a loop's index cost the GPU more.)
    vec2 c = i - 1.0;
    vec4 w0 = waterRow(c), w1 = waterRow(c + vec2(0, 1)), w2 = waterRow(c + vec2(0, 2)), w3 = waterRow(c + vec2(0, 3));
    const vec4 dryAt = vec4(-1000.0);
    vec4 m0 = vec4(greaterThan(w0, dryAt)), m1 = vec4(greaterThan(w1, dryAt)), m2 = vec4(greaterThan(w2, dryAt)), m3 = vec4(greaterThan(w3, dryAt));
    vec4 mx = vec4(dot(m0, wx), dot(m1, wx), dot(m2, wx), dot(m3, wx));
    float b = dot(mx, wy);
    Shore r = Shore(-1.0, -1.0, -1e6, 0.0, 1.0);
    if (b < 0.004) return r;
    vec2 gb = vec2(dot(vec4(dot(m0, dx), dot(m1, dx), dot(m2, dx), dot(m3, dx)), wy), dot(mx, dy));
    float level = dot(vec4(dot(w0 * m0, wx), dot(w1 * m1, wx), dot(w2 * m2, wx), dot(w3 * m3, wx)), wy);
    vec4 h0 = heightRow(c), h1 = heightRow(c + vec2(0, 1)), h2 = heightRow(c + vec2(0, 2)), h3 = heightRow(c + vec2(0, 3));
    vec4 hx = vec4(dot(h0, wx), dot(h1, wx), dot(h2, wx), dot(h3, wx));
    float z = dot(hx, wy);
    vec2 gz = vec2(dot(vec4(dot(h0, dx), dot(h1, dx), dot(h2, dx), dot(h3, dx)), wy), dot(hx, dy));
    r.surf = level / b;
    r.near = smoothstep(0.004, 0.10, b);
    float g = length(gz) / uCellSize;
    // By the ground: metres of water over it. By the samples: how far inside the wet ones, as a shelving bed's depth.
    float shelf = max(0.17, g), byGround = r.surf - z, byWet = (b - 0.22) * uCellSize * 1.5 * shelf;
    float inside = smoothstep(0.42, 0.69, b);  // (well inside, the ground alone: a ford a foot deep is water from bank to bank)
    float still = min(byGround, mix(byWet, max(byWet, byGround), inside));
    r.grad = max(byGround < byWet ? g : length(gb) * 1.5 * shelf, 0.035);
    float back = 0.02 + 0.30 * smoothstep(0.15, 0.85, valueNoise2(p / 17.0 + 2.0)) + 0.13 * valueNoise2(p / 4.3 + 8.0) + 0.045 * valueNoise2(p / 1.2);
    r.still = still - back * clamp(r.grad / 0.17, 1.0, 2.4) * (1.0 - inside) * (1.0 - smoothstep(0.9, 1.9, still)) - 0.05 * (valueNoise2(p / 1.7 + 5.0) - 0.3) * inside;
    r.depth = r.still;
    return r;
}
)"

#define ILLYRIA_TERRAIN_FS R"(
in vec3 vWorld;
in vec3 vNormal;
in float vHollow;
in float vShore;  // above 0 only within a cell or two of water
out vec4 oColor;

float valueNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), u.x),
               mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), u.x), u.y);
}
uniform sampler2D uGround;  // R8: ground type / 16, one texel per terrain cell
uniform float uWorn;        // 1 on the Long Walk: its road is trodden by armies, and shows from high up
uniform sampler2D uRoad;    // RG8, linear: R = metres from the road's middle / 16, G = its half width / 8 (road_field.h)

// Plains, Road, Forest, Swamp, Shallows, DeepWater, Rock, Bridge, Mud.
vec3 groundColor(int id, float broad, float fine) {
    if (id == 9) return vec3(0.63, 0.55, 0.39) * (0.9 + 0.2 * fine);
    if (id == 8) return mix(vec3(0.27, 0.21, 0.14), vec3(0.36, 0.29, 0.19), broad) * (0.85 + 0.3 * fine);
    vec3 grass = mix(vec3(0.30, 0.42, 0.17), vec3(0.42, 0.50, 0.22), broad) * (0.9 + 0.2 * fine);
    if (id == 1) return vec3(0.46, 0.38, 0.26) * (0.85 + 0.3 * fine);
    if (id == 2) return mix(vec3(0.16, 0.24, 0.10), vec3(0.24, 0.20, 0.12), fine) * (0.9 + 0.2 * broad);
    if (id == 3) return mix(vec3(0.24, 0.30, 0.16), vec3(0.20, 0.24, 0.18), fine);
    if (id == 4) return vec3(0.52, 0.46, 0.34) * (0.85 + 0.3 * fine);
    if (id == 5) return vec3(0.30, 0.28, 0.24);
    if (id == 6) return vec3(0.48, 0.46, 0.43) * (0.8 + 0.4 * fine);
    return grass;
}
int groundAt(ivec2 c) {
    return int(texelFetch(uGround, texCell(vec2(c), uCells - 1.0), 0).r * 16.0 + 0.5);
}

// The coarse land's colour of a ground kind (Renderer::buildLand).
vec3 farGroundColor(int id) {
    vec3 c = id == 1 ? vec3(0.48, 0.40, 0.27) : id == 2 ? vec3(0.18, 0.25, 0.11) : id == 3 ? vec3(0.24, 0.29, 0.17)
           : id == 4 ? vec3(0.30, 0.50, 0.55) : id == 5 ? vec3(0.10, 0.26, 0.42) : id == 6 ? vec3(0.48, 0.46, 0.43)
           : id == 7 ? vec3(0.45, 0.36, 0.26) : id == 8 ? vec3(0.33, 0.27, 0.18) : id == 9 ? vec3(0.63, 0.55, 0.39) : vec3(0.40, 0.49, 0.21);
    return c;
}
uniform sampler2D uCanopy;  // R8: tree crown cover over the battlefield, 2 m texels
uniform sampler2D uWaterTex;  // R32F water surface per sample; very negative where dry
uniform sampler2D uFlow;      // RG8: downstream direction per terrain sample (0.5 = still)
)" ILLYRIA_SHORE R"(
// Shingle: rounded stones, one to a cell of `size` metres, some cells bare (`many` 0..1). x: how much stone is here, y: its light
// (a dome lit by the sun, dark at its foot), z: which stone, 0..1.
vec3 shingle(vec2 p, float size, float many) {
    vec2 q = p / size, c = floor(q);
    float h = hash12(c + 3.7);
    if (h > many) return vec3(0.0);
    vec2 at = c + 0.5 + (vec2(hash12(c + 11.0), hash12(c + 29.0)) - 0.5) * 0.36;
    float a = h * 91.0, r = 0.20 + 0.14 * hash12(c + 47.0);
    vec2 d = q - at, l = vec2(cos(a) * d.x + sin(a) * d.y, (cos(a) * d.y - sin(a) * d.x) * 1.45) / r;
    float k = dot(l, l);
    return vec3(1.0 - smoothstep(0.72, 1.1, k), 0.78 + 0.30 * dot(d / r, normalize(kSun.xy)) - 0.30 * smoothstep(0.35, 1.0, k), hash12(c + 71.0));
}

// Fades a pattern of feature size `size` metres out before it shimmers.
float detailFade(float size, float px) { return 1.0 - smoothstep(size * 0.35, size * 1.2, px); }
// Where the rock's fine noise is sampled: turned off the world's axes and warped, so that its cells (0.3 m) do not read as a grid of
// square pixels on a cliff or an isle's top seen from 15 to 40 m (the bare value noise is aligned to the axes, its corners at random).
vec2 rockCoord(vec2 p) {
    vec2 w = vec2(valueNoise(p * 0.9), valueNoise(p * 0.9 + 5.0)) - 0.5;
    return mat2(0.8, -0.6, 0.6, 0.8) * p + w * 0.9;
}

void main() {
#if defined(DETAIL_FADE) || defined(DETAIL_CUT)
    if (holed(vWorld.xy)) discard;  // a blast's hole: the fine land is drawn there
#endif
#ifdef DETAIL_FADE
    if (detailWeight(vWorld.xy) <= hash12(floor(gl_FragCoord.xy)) * 0.92) discard;  // cross-fading with the coarse land
#endif
#ifdef DETAIL_CUT
    if (detailWeight(vWorld.xy) > hash12(floor(gl_FragCoord.xy)) * 0.92 + 0.08) discard;  // the close-up land is drawn there
#endif
    vec3 n = normalize(vNormal);
    float slope = 1.0 - n.z;
    vec2 p = vWorld.xy;
    float dist = distance(uEye, vWorld);
    float px = max(fwidth(p.x), fwidth(p.y));  // metres per pixel here
    float broad = valueNoise(p * 0.02);
    float fine = valueNoise(p * 0.35);
    // The bed far under the water, seen from above it: the water hides it, and none of the ground's work below is done for it.
    float low = -1.0e6;  // the lowest water at the cell's corners, if all are wet
    if (vShore > 0.99) {
        low = 1.0e6;
        for (int k = 0; k < 4; ++k) low = min(low, texelFetch(uWaterTex, texCell(floor(p / uCellSize) + vec2(k & 1, k >> 1), uCells), 0).r);
        if (uUw.x <= 0.0 && vWorld.z < low - mix(1.9, 5.0, seaWeight(low))) {
            oColor = vec4(throughAir(vec3(0.075, 0.075, 0.055) * kDay, vWorld, 0.6), 1.0);
            return;
        }
    }
    // Blend the ground colours of the four nearest cells, and their kinds.
    vec2 c = p / uCellSize - 0.5;
    ivec2 i0 = ivec2(floor(c));
    vec2 f = fract(c);
    int g00 = groundAt(i0), g10 = groundAt(i0 + ivec2(1, 0)), g01 = groundAt(i0 + ivec2(0, 1)), g11 = groundAt(i0 + ivec2(1, 1));
    // The bed's own ground (Shallows, DeepWater) runs on in its cells up out of the water: there it is a bank, turf or a beach's sand (and
    // under the water the shore, below, draws the bed).
    int stood = seaWeight(vWorld.z) > 0.5 ? 9 : 0;
    if (vWorld.z > low - 0.35) {
        if (g00 == 4 || g00 == 5) g00 = stood;
        if (g10 == 4 || g10 == 5) g10 = stood;
        if (g01 == 4 || g01 == 5) g01 = stood;
        if (g11 == 4 || g11 == 5) g11 = stood;
    }
    vec3 albedo = mix(mix(groundColor(g00, broad, fine), groundColor(g10, broad, fine), f.x),
                      mix(groundColor(g01, broad, fine), groundColor(g11, broad, fine), f.x), f.y);
    vec4 w00 = vec4(g00 == 0, g00 == 2, g00 == 6, g00 == 3), w10 = vec4(g10 == 0, g10 == 2, g10 == 6, g10 == 3);
    vec4 w01 = vec4(g01 == 0, g01 == 2, g01 == 6, g01 == 3), w11 = vec4(g11 == 0, g11 == 2, g11 == 6, g11 == 3);
    vec4 kind = mix(mix(w00, w10, f.x), mix(w01, w11, f.x), f.y);  // plains, forest, rock, swamp
    float sandShown = mix(mix(float(g00 == 9), float(g10 == 9), f.x), mix(float(g01 == 9), float(g11 == 9), f.x), f.y);
    float canopy = texture(uCanopy, p / (uCells * uCellSize)).r;
    vec4 climate = climateAt(p);

    // Meadows are not one green: lush and dry patches at a few scales (always
    // on; it is what keeps mid zoom from looking like felt).
    float lush = valueNoise(p * 0.045 + 3.1) * 0.65 + valueNoise(p * 0.13 + 8.7) * 0.35;
    vec3 dry = vec3(0.55, 0.50, 0.23), wet = vec3(0.19, 0.38, 0.12);
    if (kind.x > 0.0) albedo = mix(albedo, mix(albedo, moorland(mix(dry, wet, lush), p), 0.62), kind.x);  // (the noise only where it shows)
    // The ground wears through where it is steep: earth on the banks of a knoll, stone where it stands like a wall.
    {
        float ragged = (fine - 0.5) * 0.035 + (broad - 0.5) * 0.02;
        if (vShore > 0.0) ragged += (valueNoise(p * 0.19 + 5.0) - 0.62) * 0.11 * vShore;  // (a river's bank wears through in patches, not in one long stripe)
        float bank = smoothstep(0.045, 0.115, slope + ragged), scar = smoothstep(0.15, 0.27, slope + ragged);
        if (bank > 0.0) {  // (level ground wears nothing through: the noise only where it shows)
            vec3 earth = mix(vec3(0.38, 0.30, 0.20), vec3(0.47, 0.40, 0.27), valueNoise(p * 0.9 + 2.0));
            albedo = mix(albedo, earth, bank * 0.7 * (kind.x + kind.y * 0.6));
        }
        if (scar > 0.0) {
            vec3 stone = mix(vec3(0.36, 0.35, 0.33), vec3(0.50, 0.48, 0.44), valueNoise(p * 0.6 + 11.0)) * (0.9 + 0.2 * valueNoise(p * 3.1));
            albedo = mix(albedo, stoneHue(stone, p, vWorld.z, scar, climate.b), scar * 0.85 * (kind.x + kind.y));
        }
    }

    if (feature(kFeatGroundDetail)) {
        float near = 1.0 - smoothstep(60.0, 220.0, dist);
        // Bare soil and trampled patches in the grass.
        float soilMask = smoothstep(0.7, 0.84, valueNoise(p * 0.085 + 41.0) * 0.6 + valueNoise(p * 0.5 + 5.0) * 0.4);
        if (soilMask > 0.0) {
            vec3 soil = mix(vec3(0.42, 0.33, 0.22), vec3(0.52, 0.43, 0.30), valueNoise(p * 1.7));
            albedo = mix(albedo, soil, soilMask * kind.x * 0.85 * (1.0 - canopy));
        }
        // Grass: clumps, then blades (streaky noise), fading before they alias.
        float clump = valueNoise(p * 0.75 + 13.0);
        float grass = kind.x * (1.0 - soilMask);
        albedo *= mix(1.0, 0.8 + 0.4 * clump, grass * detailFade(1.3, px));
        if (grass * detailFade(0.25, px) > 0.0) {  // (the noise only where it shows: the same picture, a third of the cost from afar)
            float blades = valueNoise(p * vec2(6.3, 2.2) + 1.7) * 0.5 + valueNoise(p * vec2(2.1, 6.9) + 9.3) * 0.5;
            albedo *= mix(1.0, 0.78 + 0.44 * blades, grass * detailFade(0.25, px));
        }
        // The ground between the tufts lies in their shade, deepest where they stand long; as far out, and from as high, as
        // the tufts are drawn (kCoverVs).
        if (feature(kFeatCover)) {
            float tufts = grass * (1.0 - (feature(64) ? smoothstep(23.0, 40.0, distance(p, uFocus)) : smoothstep(18.0, 31.0, distance(p, uFocus)))) * (1.0 - smoothstep(55.0, 110.0, uCamDist));
            if (tufts > 0.0) albedo *= 1.0 - tufts * (0.30 + 0.16 * smoothstep(0.52, 0.82, valueNoise2(p * 0.23 + 61.0) * 0.6 + valueNoise2(p * 0.05 + 29.0) * 0.4));
        }
        // Close to: the thatch the blades stand in (lying stalks, two ways across each other) and grit in the bare soil.
        float close = vWorld.z < low - 0.12 || sandShown > 0.9 ? 0.0 : detailFade(0.03, px);
        if (close > 0.0) {
            vec2 w = p + (vec2(valueNoise(p * 2.3), valueNoise(p * 2.3 + 7.0)) - 0.5) * 0.5;
            float stalks = max(valueNoise(vec2(dot(w, vec2(0.8, 0.6)) * 9.0, dot(w, vec2(-0.6, 0.8)) * 64.0)), valueNoise(vec2(dot(w, vec2(0.34, -0.94)) * 9.0, dot(w, vec2(0.94, 0.34)) * 64.0) + 31.0));
            albedo *= mix(1.0, 0.62 + 0.95 * stalks * stalks, grass * close);
            float grit = valueNoise(p * 21.0) * 0.5 + valueNoise(p * 57.0 + 4.0) * 0.5;
            albedo *= mix(1.0, 0.66 + 0.68 * grit, (1.0 - grass) * close);
        }
        // Wildflowers: sparse dots of white, yellow, violet and red.
        vec2 fc = floor(p / 0.45);
        float fh = hash12(fc + 0.37);
        if (fh > 0.955 && grass > 0.5 && detailFade(0.1, px) > 0.0) {
            vec2 centre = (fc + 0.25 + 0.5 * vec2(hash12(fc + 3.1), hash12(fc + 7.7))) * 0.45;
            float d = length(p - centre);
            float k = mix(hash12(fc + 11.0), valueNoise2(p * 0.0071 + 70.0) < 0.42 ? 0.5 : valueNoise2(p * 0.0071 + 70.0) < 0.58 ? 0.2 : 0.8, step(0.3, hash12(fc + 23.0)));  // (most as their field is: flowerDrift)
            vec3 petal = k < 0.4 ? vec3(0.95, 0.94, 0.88) : k < 0.7 ? vec3(0.95, 0.82, 0.25) : k < 0.9 ? vec3(0.62, 0.45, 0.85) : vec3(0.85, 0.22, 0.2);
            float spot = (1.0 - smoothstep(0.035, 0.07, d)) * detailFade(0.1, px);
            albedo = mix(albedo, petal, spot * smoothstep(0.4, 0.8, lush));
        }
        // Forest floor: leaf litter, needles and moss.
        float floorShown = clamp(kind.y * 0.8 + canopy * 0.7, 0.0, 1.0);
        if (floorShown > 0.0) {
            vec3 litter = mix(vec3(0.30, 0.22, 0.12), vec3(0.42, 0.30, 0.16), valueNoise(p * 2.7));
            litter = mix(litter, vec3(0.22, 0.30, 0.12), smoothstep(0.55, 0.8, valueNoise(p * 0.6 + 2.0)));
            // From high up the trees are too small to see: show the canopy's green, not the floor.
            // Same crowns-and-gaps pattern as the distant canopy, so the two meet seamlessly.
            if (dist > 150.0) {
                float crowns = valueNoise2(p / 9.0) * 0.55 + valueNoise2(p / 9.0 * 2.1 + 3.7) * 0.3 + valueNoise2(p / 9.0 * 4.3 + 9.1) * 0.15;
                litter = mix(litter, mix(vec3(0.10, 0.17, 0.07), vec3(0.24, 0.34, 0.13), crowns), smoothstep(150.0, 600.0, dist));
            }
            albedo = mix(albedo, litter, floorShown);
        }
        // Rock: strata and lichen.
        float stoneShown = max(kind.z, smoothstep(0.3, 0.45, slope)) * 0.8;
        if (stoneShown > 0.0) {
            float strata = 0.5 + 0.5 * sin(vWorld.z * 2.6 + valueNoise(p * 0.3) * 6.0);
            strata = mix(0.5, strata, smoothstep(0.25, 0.55, slope) * (1.0 - smoothstep(0.3, 1.0, px)));  // beds on cliffs only: on a flat top the isolines were worms and fingerprints
            vec2 rc = rockCoord(p);
            vec3 stone = vec3(0.48, 0.46, 0.43) * (0.8 + 0.3 * strata) * (0.85 + 0.3 * mix(valueNoise(rc * 3.1), 0.5, smoothstep(0.1, 0.5, px)));
            stone = stoneHue(stone, p, vWorld.z, smoothstep(0.12, 0.45, slope) * (1.0 - smoothstep(0.6, 2.5, px)), climate.b);
            stone = mix(stone, vec3(0.62, 0.62, 0.42), smoothstep(0.7, 0.85, valueNoise(rc * 1.9 + 4.0)) * 0.6);
            // Turf holds in the hollows of it and on its gentler shelves, as on the far land's.
            float turf = smoothstep(0.46, 0.62, valueNoise(p * 0.055 + 27.0) * 0.6 + valueNoise(p * 0.31 + 4.0) * 0.3 + fine * 0.1) * (1.0 - smoothstep(0.10, 0.26, slope));
            stone = mix(stone, mix(vec3(0.40, 0.41, 0.19), vec3(0.26, 0.34, 0.14), lush) * (0.85 + 0.3 * fine), turf * 0.85);
            albedo = mix(albedo, stone, stoneShown);
        }
        // Swamp: dark wet mud and standing puddles.
        if (kind.w > 0.0) {
            float puddles = smoothstep(0.6, 0.7, valueNoise(p * 0.5 + 20.0));
            vec3 mud = mix(vec3(0.19, 0.18, 0.12), mix(vec3(0.30, 0.29, 0.15), vec3(0.20, 0.26, 0.11), lush), smoothstep(0.32, 0.6, lush) * 0.9);  // (green with sedge where the cover grows it)
            albedo = mix(albedo, mix(mud, vec3(0.18, 0.24, 0.26), puddles), kind.w * 0.8);
        }
        // Stones lying in the grass and soil.
        vec2 sc = floor(p / 0.8);
        if (hash12(sc + 5.5) > 0.93 && detailFade(0.15, px) > 0.0) {
            vec2 centre = (sc + 0.3 + 0.4 * vec2(hash12(sc + 1.3), hash12(sc + 2.9))) * 0.8;
            float d = length((p - centre) * vec2(1.0, 1.4));
            albedo = mix(albedo, vec3(0.55, 0.53, 0.5) * (0.8 + 0.4 * hash12(sc)), (1.0 - smoothstep(0.06, 0.11, d)) * detailFade(0.15, px));
        }
        // Bumps that catch the light: tussocks, clods and roots.
        float bump = vWorld.z < low - 0.12 || sandShown > 0.9 ? 0.0 : 0.06 * near * detailFade(0.4, px);  // (none under the water, nor in sand)
        if (bump > 0.0) {
            float e = 0.15;
            float h0 = valueNoise(p * 1.6) + 0.5 * valueNoise(p * 4.3 + 2.0);
            float hx = valueNoise((p + vec2(e, 0.0)) * 1.6) + 0.5 * valueNoise((p + vec2(e, 0.0)) * 4.3 + 2.0);
            float hy = valueNoise((p + vec2(0.0, e)) * 1.6) + 0.5 * valueNoise((p + vec2(0.0, e)) * 4.3 + 2.0);
            n = normalize(n + vec3(-(hx - h0) / e, -(hy - h0) / e, 0.0) * bump);
            slope = 1.0 - n.z;
        }
    }
    // Bare earth and scree on steep slopes.
    albedo = mix(albedo, vec3(0.45, 0.40, 0.33) * (0.85 + 0.3 * fine), smoothstep(0.18, 0.3, slope) * 0.6);
    float cliff = smoothstep(0.3, 0.45, slope);
    if (cliff > 0.0) albedo = mix(albedo, stoneHue(vec3(0.47, 0.45, 0.42) * (0.8 + 0.4 * fine), p, vWorld.z, 1.0, climate.b), cliff);
    albedo = climateLand(albedo, climate, p);
    // Sand keeps its own pale colour whatever the climate, with grain, the wind's low ribs and scattered grit.
    if (sandShown > 0.0) {
        float ribs = sin(dot(p, vec2(2.6, 1.5)) + valueNoise(p * 0.21) * 7.0 + fine * 2.0) * smoothstep(0.35, 0.7, broad * 0.5 + valueNoise(p * 0.06 + 9.0) * 0.5) * detailFade(1.2, px);
        vec3 sand = mix(vec3(0.51, 0.46, 0.35), vec3(0.62, 0.56, 0.44), valueNoise(p * 0.09 + 30.0) * 0.6 + fine * 0.4);
        sand *= 1.0 + 0.07 * ribs + (valueNoise(p * 17.0) - 0.5) * 0.16 * detailFade(0.12, px) + (valueNoise(p * 5.0) - 0.5) * 0.10 * detailFade(0.4, px);
        sand = mix(sand, sand * vec3(1.05, 0.95, 0.82), climate.b);
        // (Thin wiry turf creeps over it from the land.)
        float tuft = smoothstep(0.60, 0.78, valueNoise(p * 0.12 + 77.0) * 0.6 + valueNoise(p * 0.7 + 6.0) * 0.4);
        albedo = mix(albedo, mix(sand, mix(vec3(0.40, 0.37, 0.22), vec3(0.30, 0.32, 0.17), fine), tuft * 0.55), smoothstep(0.25, 0.75, sandShown + (fine - 0.5) * 0.5));
        if (feature(kFeatGroundDetail)) n = normalize(mix(n, normalize(vNormal), sandShown * 0.75)), slope = 1.0 - n.z;  // (no turf's tussocks in it)
    }
    float roadShown = 0.0;
    // Roads: packed dirt and gravel, worn a little darker down the middle (no ruts), with soft, ragged edges where the grass
    // creeps in, and the odd puddle. The field (game/road_field.h): R the metres from the road's middle line (of 16), G its
    // half width here (of 8), so a road is as wide as the sim says (Ground::Road, how fast men walk on it).
    vec2 road = texture(uRoad, vWorld.xy / (uCells * uCellSize)).rg;
    float puddle = 0.0;
    if (road.g > 0.01) {
        float rd = road.r * 16.0;
        float hw = road.g * 8.0;
        float wander = (valueNoise(p * 0.33 + 7.0) - 0.5) * 1.2 + (valueNoise(p * 1.4 + 2.0) - 0.5) * 0.5;
        float e = rd + wander * (0.45 + 0.06 * hw);
        float cover = 1.0 - smoothstep(hw - 0.65 - 0.12 * hw, hw + 0.6, e);
        vec3 dirt = mix(vec3(0.46, 0.38, 0.26), vec3(0.54, 0.46, 0.33), valueNoise(p * 0.8)) * (0.9 + 0.2 * fine);
        float speck = smoothstep(0.78, 0.9, valueNoise(p * 6.0 + 3.0)) * detailFade(0.2, px);
        dirt = mix(dirt, vec3(0.62, 0.57, 0.48), speck * 0.4);
        dirt *= 1.0 - 0.07 * (1.0 - smoothstep(0.05 * hw, 0.5 * hw, rd));  // worn a shade darker down the middle
        float fringe = smoothstep(0.45 * hw, hw + 0.3, e);
        // The Long Walk's: dry pale earth beaten flat, scuffed darker where most feet fall, grass trampled yellow along either side.
        float worn = uWorn * smoothstep(3.2, 4.2, hw);
        float scuff = (1.0 - smoothstep(0.15 * hw, 0.75 * hw, e)) * smoothstep(0.35, 0.65, valueNoise(p * 0.9 + 11.0) * 0.6 + valueNoise(p * 3.1) * 0.4);
        dirt = mix(dirt, mix(vec3(0.60, 0.50, 0.35), vec3(0.72, 0.61, 0.44), valueNoise(p * 0.45 + 5.0)) * (0.9 + 0.2 * fine) * (1.0 - 0.20 * scuff), worn);
        albedo = mix(albedo, mix(albedo, vec3(0.47, 0.42, 0.24), 0.7) * (0.9 + 0.2 * fine), worn * (1.0 - smoothstep(hw - 0.5, hw + 2.6, e)));
        dirt = mix(dirt, mix(dirt, albedo, 0.7), fringe * (1.0 - 0.45 * worn));  // grass blends in at the edge
        roadShown = cover * clamp(road.g * 8.0, 0.0, 1.0);
        dirt = mix(dirt, dirt * vec3(1.18, 0.90, 0.70), climate.b);
        albedo = mix(albedo, dirt, roadShown);
        // Puddles: one chance in each 13 m cell, an ellipse a metre or two across, only where the cell's middle is on the road;
        // likelier low down, in wet ground and on wide roads, never on a slope.
        vec2 pc = floor(p / 13.0);
        vec2 centre = (pc + 0.25 + 0.5 * vec2(hash12(pc + 3.3), hash12(pc + 9.1))) * 13.0;
        vec2 rc = texture(uRoad, centre / (uCells * uCellSize)).rg;
        float hwc = rc.g * 8.0;
        if (hwc > 0.5 && rc.r * 16.0 < hwc * 0.6 && slope < 0.07) {
            float lowness = 1.0 - smoothstep(8.0, 70.0, vWorld.z);
            float wetness = valueNoise(centre * 0.011 + 31.0) * 0.5 + kind.w * 0.5;
            float chance = 0.08 + 0.3 * lowness + 0.25 * wetness + 0.03 * hwc;
            if (hash12(pc + 61.7) < chance) {
                float a = hash12(pc + 17.9) * 3.14159;
                vec2 d = p - centre;
                vec2 l = vec2(cos(a) * d.x + sin(a) * d.y, -sin(a) * d.x + cos(a) * d.y);
                float rx = 0.7 + 1.5 * hash12(pc + 23.1);
                float ry = rx * (0.4 + 0.3 * hash12(pc + 29.7));
                float q = (l.x * l.x) / (rx * rx) + (l.y * l.y) / (ry * ry);
                q *= 0.8 + 0.4 * valueNoise(p * 2.1 + 5.0);
                puddle = (1.0 - smoothstep(0.7, 1.0, q)) * cover;
                albedo = mix(albedo, albedo * vec3(0.66, 0.62, 0.58), (1.0 - smoothstep(1.0, 2.4, q)) * cover * 0.6);  // wet earth round it
                albedo = mix(albedo, vec3(0.22, 0.24, 0.24), puddle * 0.85);
            }
        }
    }
    // Snow: deep on open ground, trodden to slush on a road, thin under trees and where men and rock wear through it.
    float snow = snowCover(snowLying(climate.r) * (1.0 - 0.55 * roadShown) * (1.0 - 0.35 * canopy), n.z + 0.08, p);
    if (snow > 0.0) {
        albedo = mix(albedo, snowColour(p) * (0.94 + 0.12 * valueNoise(p * vec2(0.9, 2.3) + 3.0)), snow);
        puddle *= 1.0 - snow;
    }
    // From high up, the coarse land's look, so the battlefield and the land
    // around it read as one (the coarse land beyond knows nothing finer).
    float farBlend = feature(kFeatFarDetail) ? smoothstep(450.0, 1100.0, uCamDist) : 0.0;
    if (farBlend > 0.0) {
        vec3 base = mix(mix(farGroundColor(g00), farGroundColor(g10), f.x),
                        mix(farGroundColor(g01), farGroundColor(g11), f.x), f.y);
        vec3 nFar = n;
        albedo = mix(albedo, farAlbedo(base, vec4(kind.y, kind.z, kind.w, 0.0), vWorld, nFar), farBlend);
        n = normalize(mix(n, nFar, farBlend));
    }
    // The shore (shoreAt): sand, or a river's mud and shingle, from the bed up over the water's edge; dark and shining where it is
    // wet, with what the water leaves at its highest line, the foam and the thin sheet of each wave as it runs up.
    float shine = 0.0, sheet = 0.0, froth = 0.0;
    if (vShore > 0.0) {  // the steep of the bank behind it: silt and dead turf, not one raw stripe of earth
        float raw = smoothstep(0.03, 0.10, 1.0 - normalize(vNormal).z) * vShore * (1.0 - roadShown) * (1.0 - snow) * (1.0 - sandShown) * (1.0 - kind.z);
        if (raw > 0.0) albedo = mix(albedo, mix(vec3(0.42, 0.37, 0.27), mix(vec3(0.33, 0.34, 0.18), vec3(0.45, 0.38, 0.19), climate.b), smoothstep(0.35, 0.6, valueNoise(p * 0.45 + 12.0) * 0.6 + valueNoise(p * 2.1) * 0.4)) * (0.85 + 0.3 * fine), raw * 0.8);
    }
    if (vShore > 0.0) {
        vec2 fl = texture(uFlow, p / (uCells * uCellSize)).rg * 2.0 - 1.0;
        float flowSpeed = length(fl);
        float under = low - vWorld.z;  // (well under the water, all of it wet: no edge is near, and the bed's own depth will do)
        Shore s = Shore(under, under, low, 1.0, 1.0);
        if (under <= 0.55) s = shoreAt(p);
        if (s.near > 0.0) {
            float energy = shoreEnergy(s.surf, flowSpeed > 0.12 ? flowSpeed : 0.0);
            float clock = waveClock(p, energy);
            s.depth += swash(p, energy, clock);
            float over = -s.still;  // metres above the still water
            float sea = seaWeight(s.surf), bare = 1.0 - 0.75 * roadShown;
            float grain = valueNoise(p * 1.7 + 3.0), patchy = valueNoise(p * 0.23 + 21.0);
            // What the shore is made of: sand by the sea, silt and mud by a river, with shingle in banks on both.
            vec3 sand = mix(vec3(0.47, 0.42, 0.32), vec3(0.57, 0.51, 0.40), fine * 0.6 + grain * 0.4);
            vec3 mud = mix(vec3(0.33, 0.29, 0.21), vec3(0.45, 0.40, 0.30), patchy * 0.6 + grain * 0.4);
            float sandy = max(sea, sandShown);
            vec3 bank = mix(mud, sand, max(sandy, smoothstep(0.55, 0.75, patchy) * 0.7));
            float stony = smoothstep(0.42, 0.72, patchy + 0.25 * grain) * mix(0.75, 0.42, sandy);
            float shownAt = detailFade(0.10, px);
            if (stony > 0.0 && shownAt > 0.0 && over > -1.2 && over < 0.9) {
                vec2 q = mat2(0.8, -0.6, 0.6, 0.8) * p;
                vec3 a = shingle(p, 0.21, stony * 1.1), b = shingle(q + 5.0, 0.43, stony * 0.55);
                vec3 st = b.x > 0.0 ? b : a;
                vec3 stone = mix(mix(vec3(0.33, 0.33, 0.33), vec3(0.50, 0.46, 0.39), st.z), vec3(0.62, 0.60, 0.55), step(0.93, st.z)) * st.y;
                bank = mix(bank, stone, st.x * shownAt);
            }
            bank = mix(bank, bank * vec3(0.86, 0.84, 0.80), stony * (1.0 - shownAt));
            // Up the bank the turf takes over along a ragged line; the sea's sand runs on into the beach.
            float lie = min(over, over / max(s.grad, 0.05) * 0.14);  // (on a steep bank by the distance, so that it is no thin even stripe)
            float reach = 0.04 + 0.42 * patchy * patchy + 0.14 * grain + 0.10 * sea;
            float shown = (1.0 - smoothstep(reach, reach + 0.12, lie)) * s.near * bare;
            // Where the water stood highest it left weed, bark and bleached sticks.
            float tide = mix(0.055, 0.19, energy) + 0.05 * (valueNoise(p / 7.0 + 40.0) - 0.5);
            float along = (over - tide) / max(s.grad, 0.05);  // metres from that line
            float still = 1.0 - smoothstep(0.1, 0.35, flowSpeed) * 0.6;
            albedo = mix(albedo, bank, shown * (1.0 - snow * smoothstep(-0.02, 0.05, over)));
            if (over > 0.0 && abs(along) < 1.1 && px < 0.25) {
                float strand = 1.0 - smoothstep(0.10, 0.62, abs(along + (valueNoise(p * 0.9 + 60.0) - 0.5) * 0.9));
                float torn = smoothstep(0.50, 0.74, valueNoise(p * vec2(5.5, 6.7) + valueNoise(p * 2.0) * 3.0) * 0.6 + valueNoise(p * 14.0) * 0.4 + 0.10 * strand);
                albedo = mix(albedo, mix(vec3(0.085, 0.075, 0.040), vec3(0.15, 0.10, 0.055), grain), strand * torn * still * 0.85 * s.near * bare * (1.0 - snow));
            }
            // Wet: black-brown at the water, drying upward over a hand's breadth of height, darkest where a wave has just been.
            float damp = mix(0.045, 0.13, energy);
            float wetness = (over < 0.0 ? 1.0 : exp(-over * over / (damp * damp))) * s.near;
            albedo = mix(albedo, albedo * vec3(0.50, 0.47, 0.44), wetness * (s.still > 0.0 ? 0.62 : 0.92));
            shine = smoothstep(0.35, 1.0, wetness) * (1.0 - smoothstep(0.0, 0.10, s.depth));
            // The wave of the moment, where the ground stands over the water's plane: a thin sheet, and its torn white edge.
            sheet = smoothstep(0.0, 0.03, s.depth) * step(s.surf, vWorld.z) * s.near;
            float edge = s.depth / s.grad;  // metres behind the wave's edge
            float f = fract(clock), fresh = energy * (1.0 - smoothstep(0.35, 0.95, f)) * smoothstep(0.02, 0.12, f);
            float line = smoothstep(-0.02 - px, 0.06, edge) * (1.0 - smoothstep(0.12 + px, 0.55 + px * 2.0, edge));
            float wash = smoothstep(0.0, 0.4, edge) * (1.0 - smoothstep(0.6, 3.5, edge)) * 0.55;
            if (vWorld.z > s.surf - 0.02) froth = foamLace(p, (line * 0.95 + wash) * smoothstep(0.2, 0.8, energy) * (0.25 + 0.75 * fresh), px, uTime) * s.near;
            // Under the water: the bed, ribbed sand and weed, and the light that the ripples gather on it.
            if (s.still > 0.0) {
                float bed = smoothstep(0.0, 0.10, s.still) * s.near;
                float ribs = detailFade(0.35, px) * sandy;
                if (ribs > 0.02) albedo *= 1.0 + 0.30 * bed * ribs * sin(dot(p, vec2(5.0, 7.5)) + valueNoise(p * 0.8) * 9.0);
                if (s.still > 0.15) {
                    float weed = smoothstep(0.60, 0.80, valueNoise(p * 0.31 + 50.0) * 0.7 + grain * 0.3) * smoothstep(0.15, 0.6, s.still);
                    albedo = mix(albedo, vec3(0.07, 0.085, 0.045), weed * 0.65 * bed);
                }
                if (sea > 0.05 && s.still < 1.8 && px < 0.2 && uUw.x <= 0.0) albedo *= 1.0 + 0.65 * sea * uwCaustic(p * 1.9, uTime) * bed * (1.0 - smoothstep(0.7, 1.8, s.still)) * (1.0 - smoothstep(0.06, 0.2, px)) * (1.0 - kNight * 0.7);
                albedo = uwBed(albedo, p, bed);  // (under water: silt, algae, ripples)
            }
        }
    }

    // A blast's hole: bare earth, dark at the lip where the topsoil was thrown and paler down in it, lumps and small stones.
    if (holed(p)) {
        float dug = dugZ(p);
        float moved = max(max(max(abs(dug), abs(dugZ(p + vec2(0.45, 0.0)))), max(abs(dugZ(p - vec2(0.45, 0.0))), abs(dugZ(p + vec2(0.0, 0.45))))), abs(dugZ(p - vec2(0.0, 0.45))));
        float lumps = valueNoise(p * 2.3) * 0.55 + valueNoise(p * 6.1 + 7.0) * 0.45, crumb = valueNoise(p * 17.0 + 3.0);
        float bared = smoothstep(0.045, 0.10, moved + (lumps - 0.5) * 0.10);
        vec3 earth = mix(vec3(0.185, 0.145, 0.10), vec3(0.32, 0.26, 0.18), smoothstep(0.15, 0.9, -dug + (lumps - 0.5) * 0.5)) * (0.62 + 0.5 * lumps + 0.35 * mix(0.5, crumb, detailFade(0.1, px)));
        earth = mix(earth, vec3(0.46, 0.43, 0.38), smoothstep(0.84, 0.90, valueNoise(p * 9.5 + 31.0)) * 0.5 * detailFade(0.2, px));
        albedo = mix(albedo, earth, bared * (1.0 - 0.55 * snow));
    }

    // Rain darkens the ground, and the sky lies in it.
    if (kWet > 0.0) albedo *= 1.0 - 0.30 * kWet * (1.0 - snow);
    // Low sun so the hills read clearly from above (reliefNormal); groves shade the ground.
    float sun = landSun(n) * shadowAt(vWorld, n) * cloudShade(p);
    float grove = canopy * (1.0 - farBlend);  // from high up the coarse land's canopy carries the woods
    float ambient = 0.30 * (1.0 - grove * 0.45);
    if (feature(kFeatGroundDetail)) {
        // Hollows lie in their own shade and crests catch the sky: the ground a few metres round is higher, or lower.
        float hollow = vHollow;  // (from the vertices: hollowAt)
        ambient *= 1.0 - 0.42 * max(hollow, 0.0) + 0.22 * max(-hollow, 0.0);
        sun *= 1.0 - 0.18 * max(hollow, 0.0);
    }
    if (!feature(kFeatShadows)) sun *= 1.0 - grove * 0.55;  // no shadow map: fake the groves' shade
    vec3 color = albedo * (lightOf(ambient, 0.95 * sun) + fireGlow(vWorld, n));
    if (kWet > 0.5) color += kSky * kWet * 0.10 * smoothstep(0.35, 0.8, valueNoise(p * 0.4 + 6.0)) * (1.0 - snow);
    if (puddle > 0.0) {  // standing water: the sky in it, and the sun's glint
        vec3 view = normalize(uEye - vWorld);
        float fresnel = 0.3 + 0.6 * pow(1.0 - max(view.z, 0.0), 3.0);
        color = mix(color, kSky * 0.85, puddle * fresnel);
        color += kSunlight * 0.7 * pow(max(dot(vec3(0.0, 0.0, 1.0), normalize(kSun + view)), 0.0), 160.0) * puddle * 0.6 * sun;
    }

    // Wet sand and the sheet of a spent wave hold the sky, and the sun when it is low; foam lies white on both.
    if (shine + sheet + froth > 0.01) {
        vec3 view = normalize(uEye - vWorld);
        vec3 wn = normalize(sheet > 0.0 ? vec3(-seaChop(p, px, uTime) * 0.18 * sheet, 1.0) : vec3(0.0, 0.0, 1.0) + vec3(n.xy, 0.0) * 0.5);
        float fresnel = 0.03 + 0.85 * pow(1.0 - max(dot(wn, view), 0.0), 4.0);
        float glaze = max(shine * 0.75, sheet);
        color = mix(color, waterSky(reflect(-view, wn), 0.0), fresnel * glaze);
        color += kSunlight * pow(max(dot(wn, normalize(kSun + view)), 0.0), 140.0) * 0.45 * glaze * sun;
        color = mix(color, vec3(0.78, 0.82, 0.82) * kDay * (0.75 + 0.25 * min(sun * 1.5, 1.0)), froth * 0.92);
    }

    // The grids, as on all the land; haze as on the coarse land.
    color = landGrids(color, vWorld.xy);
    oColor = vec4(underwaterApply(throughAir(color, vWorld, 0.6), vWorld), 1.0);
}
)"
inline const char* kTerrainFs = ILLYRIA_LAND_FS ILLYRIA_TERRAIN_FS;
// The close-up land off the battlefield: the same, cross-fading at its edges
// (a separate program, so the battlefield's ground never pays for discard).
inline const char* kPatchFs = "#define DETAIL_FADE 1\n" ILLYRIA_LAND_FS ILLYRIA_TERRAIN_FS;
// The battlefield's own land, giving way where the close-up land is drawn over it: without the cut every pixel of the close-up
// land was shaded twice, the whole ground shader for nothing (the cut is the coarse land's, as kFarCutFs is the far land's).
inline const char* kTerrainCutFs = "#define DETAIL_CUT 1\n" ILLYRIA_LAND_FS ILLYRIA_TERRAIN_FS;
#undef ILLYRIA_TERRAIN_FS

// ---------------------------------------------------------------- decals
// Per instance: centre (xyz), params (yaw, size, spawn seconds, type), extra (rgb, seed).
// Types: 0 blood, 1 shadow, 2 selection ring, 3 corpse, 4 crater, 5 dust, 6 body part, 7 dot, 8 arrowhead, 9 bar, 10 cross-hair, 11 a numbered badge (the digit in the spawn-seconds slot).
// Drawn as triangles, uDecalGrid x uDecalGrid cells per decal, each vertex
// on the ground there: a big marker follows the land's folds (the terrain
// mesh is 4 m cells, so a single quad's chord cut into ridges and banks).
// iCentre.z is the floor the caller found (Battle::floorAt): well above the
// ground it is a deck (a wall-walk, stair or bridge) and the decal lies flat
// on it; off the battlefield (no height texture there) it lies flat too.
inline const char* kDecalVs = R"(
layout(location = 0) in vec3 iCentre;
layout(location = 1) in vec4 iParams;
layout(location = 2) in vec4 iExtra;
uniform float uDecalGrid;
out vec2 vUv;
out vec2 vGround;  // where on the land (m)
out float vHigh;   // and how high
flat out vec4 vParams;
flat out vec4 vExtra;
flat out float vDug;  // how deep the land is dug at its middle (m): a blast's scar there lies in a real hole
out float vFog;
const ivec2 kTri[6] = ivec2[6](ivec2(0, 0), ivec2(1, 0), ivec2(1, 1), ivec2(0, 0), ivec2(1, 1), ivec2(0, 1));
void main() {
    if (iParams.y <= 0.0) { gl_Position = kCulled; return; }
    int n = max(int(uDecalGrid + 0.5), 1);
    int cell = gl_VertexID / 6;
    vec2 corner = vec2(ivec2(cell % n, cell / n) + kTri[gl_VertexID % 6]) / float(n) * 2.0 - 1.0;
    float c = cos(iParams.x), s = sin(iParams.x);
    vec2 local = corner * iParams.y;
    vec2 xy = iCentre.xy + vec2(c * local.x - s * local.y, s * local.x + c * local.y);
    // Lift grows with distance to avoid z-fighting.
    float lift = 0.04 + uCamDist * 0.0004 + (iParams.w > 5.5 ? 0.04 : 0.0);
    float size = uCells * uCellSize;
    bool onField = all(greaterThanEqual(iCentre.xy, vec2(0.0))) && all(lessThanEqual(iCentre.xy, vec2(size)));
    bool onDeck = iCentre.z > groundZ(iCentre.xy) + max(dugZ(iCentre.xy), 0.0) + 0.12;
    vec3 world = vec3(xy, (onField && !onDeck ? footZ(xy) : iCentre.z) + lift);
    vUv = corner;
    vGround = xy;
    vHigh = world.z;
    vParams = iParams;
    vExtra = iExtra;
    vDug = -dugZ(iCentre.xy);
    vFog = uwFogFactor(fogFactor(distance(uEye, world)), distance(uEye, world));
    gl_Position = uViewProj * vec4(world, 1.0);
    bool order = (iParams.w > 1.5 && iParams.w < 2.5) || (iParams.w > 6.5 && iParams.w < 11.5);  // (rings, dots, arrows, a march's dashes, its crosses and badges)
    bool blood = iParams.w < 0.5;  // (cut in two a side, where the land folds under it the fold came up through it in a ruler's line)
    if (iParams.w > 19.5 || order || blood) {
        // The rings about a man picked out are read through the grass he stands in, as deep as if they lay half a metre
        // nearer; and what an order draws on the ground through the grass that stands before it, which hides more of the
        // ground the flatter one looks over it.
        float through = order ? min(1.8, 0.3 * distance(uEye, world)) : blood ? 0.3 : 0.5;
        vec4 nearer = uViewProj * vec4(world + normalize(uEye - world) * through, 1.0);
        gl_Position.z = nearer.z / nearer.w * gl_Position.w;
    }
}
)";
inline const char* kDecalFs = R"(
in vec2 vUv;
in vec2 vGround;
in float vHigh;
flat in vec4 vParams;
flat in vec4 vExtra;
flat in float vDug;
in float vFog;
uniform sampler2D uBurn;  // the fire's map (burnWarp)
out vec4 oColor;

vec3 bloodColor(float age) {
    // (The Darkness's men bleed all but black, and it does not brown.)
    if (vExtra.x > 0.5) return mix(vec3(0.052, 0.003, 0.007), vec3(0.030, 0.006, 0.010), smoothstep(4.0, 240.0, age));
    // Wet red, brown within the minute as it dries, near-black within the hour.
    // (docs/ART_DIRECTION.md: #4D0303 to #260202. Bright red belongs to a side.)
    vec3 fresh = vec3(0.235, 0.010, 0.010);
    vec3 brown = vec3(0.135, 0.040, 0.024);
    vec3 old = vec3(0.095, 0.052, 0.038);
    return mix(mix(fresh, brown, smoothstep(4.0, 60.0, age)), old, smoothstep(240.0, 3600.0, age));
}
float seg(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0));
}

void main() {
    float type = vParams.w;
    float age = max(uGameSeconds - vParams.z, 0.0);
    float r = length(vUv);
    float seed = vExtra.w;
    vec4 color;
    vec3 embers = vec3(0.0);
    if (type < 0.5 || (type > 4.5 && type < 5.5)) {
        // Blood (or bone dust), in one of four shapes by its seed, turned and sized by whoever laid it: a pool with a
        // ragged edge, a splat thrown out in fingers, a spatter of drops, a smear drawn out along +x. A small mark (a
        // drop off a wounded man, a fleck of the blood rain) is a spatter or a single soft drop. The edges are soft.
        float a = atan(vUv.y, vUv.x);
        float n1 = valueNoise2(vUv * 2.6 + seed * 41.0), n2 = valueNoise2(vUv * 6.5 + seed * 93.0);
        float shape = floor(fract(seed * 7.31) * 4.0);
        if (vParams.y < 0.22) shape = fract(seed * 3.77) < 0.5 ? 2.0 : 4.0;
        float cover;
        if (shape < 0.5) {
            float edge = 0.6 + 0.3 * (n1 - 0.5) + 0.1 * sin(a * 3.0 + seed * 6.28) + 0.06 * sin(a * 8.0 + seed * 17.0);
            cover = 1.0 - smoothstep(edge - 0.2, edge + 0.04, r);
        } else if (shape < 1.5) {
            // (Its fingers by a noise round the rim, no two alike: evenly spaced they are a star.)
            float fingers = smoothstep(0.45, 0.95, valueNoise2(vec2(cos(a), sin(a)) * 3.4 + seed * 57.0)) * (0.55 + 0.7 * n1);
            float edge = 0.36 + 0.1 * (n1 - 0.5) + 0.5 * fingers;
            cover = 1.0 - smoothstep(edge - 0.15, edge + 0.04, r + (n2 - 0.5) * 0.08);
        } else if (shape < 2.5) {
            vec2 g = (vUv + 1.0) * (2.5 + 2.5 * fract(seed * 5.3));
            vec2 cell = floor(g), f = fract(g) - 0.5;
            vec2 jit = vec2(hash12(cell + 3.1 + seed * 13.0), hash12(cell + 7.7 + seed * 29.0)) - 0.5;
            float rad = 0.1 + 0.3 * hash12(cell + 11.0 + seed * 3.0);
            float drop = step(0.4 + 0.45 * r, hash12(cell + seed * 31.0)) * (1.0 - smoothstep(rad * 0.45, rad, length(f - jit * 0.5)));
            float core = 1.0 - smoothstep(0.1, 0.34, r + (n1 - 0.5) * 0.25);
            cover = max(drop, core);
        } else if (shape < 3.5) {
            float w = 0.2 + 0.14 * n1;
            float along = 1.0 - smoothstep(0.25, 0.95, abs(vUv.x + 0.08));
            cover = (1.0 - smoothstep(w * 0.4, w, abs(vUv.y + (n1 - 0.5) * 0.3))) * along * (0.5 + 0.7 * n2);
        } else {
            cover = 1.0 - smoothstep(0.25 + 0.2 * n1, 0.6 + 0.2 * n1, r);
        }
        cover *= 1.0 - smoothstep(0.86, 1.0, r);
        // It soaks in: wet, thick and darker at the rim at first; within the minute a thinner, flat stain the ground
        // shows through, which then fades over a very long half-life and is never quite gone.
        float dry = smoothstep(2.0, 60.0, age);
        float rim = smoothstep(0.25, 0.8, cover) * (1.0 - smoothstep(0.8, 1.0, cover));
        float soak = mix(0.9, 0.62, dry) * mix(1.0, 0.45, 1.0 - exp(-age / 21600.0));
        soak *= mix(1.0, 0.72 + 0.5 * n2, dry);  // patchy once the soil has drunk it
        vec3 c = type < 0.5 ? bloodColor(age) * (1.0 - 0.3 * rim * (1.0 - dry)) * (0.85 + 0.3 * n2) : vec3(0.62, 0.6, 0.55);
        color = vec4(c, clamp(cover * soak, 0.0, 1.0) * (type < 0.5 ? 1.0 : 0.6));
        if (type < 0.5 && color.a > 0.01) {
            // It lies in the light its ground does, thick blood darker than thin; and while it is wet the sky and the sun
            // lie in it, broken by the grain of what it is spilt on.
            vec3 at = vec3(vGround, vHigh);
            float sun = shadowAt(at, vec3(0.0, 0.0, 1.0)) * cloudShade(vGround);
            color.rgb *= mix(1.18, 0.72, smoothstep(0.35, 1.0, cover)) * mix(0.62, 1.0, sun);
            float wet = (1.0 - smoothstep(6.0, 75.0, age)) * smoothstep(0.45, 0.95, cover);
            if (wet > 0.0) {
                vec2 q = vGround * 9.0;
                vec3 n = normalize(vec3(valueNoise2(q) - 0.5, valueNoise2(q + 31.7) - 0.5, 2.6));
                vec3 view = normalize(uEye - at);
                float sheen = 0.03 + 0.4 * pow(1.0 - max(dot(n, view), 0.0), 4.0);
                float glint = pow(max(dot(n, normalize(kSun + view)), 0.0), 90.0) * sun;
                color.rgb += (kSky * sheen + kSunlight * glint * 0.35) * wet * 0.6;
            }
        }
    } else if (type < 1.5) {
        // A soldier's shadow (extra.x: how much narrower across his body than
        // along it), darker in the middle where he stands (extra.y: 1; not
        // under scenery).
        float q = length(vec2(vUv.x, vUv.y * (1.0 + vExtra.x)));
        color = vec4(0.0, 0.0, 0.0, 0.3 * (1.0 - smoothstep(0.3, 1.0, q)) + 0.25 * vExtra.y * (1.0 - smoothstep(0.0, 0.5, q)));
    } else if (type < 2.5) {
        // Rings and order markers: extra.w fades them (1 - opacity).
        float ring = smoothstep(0.62, 0.72, r) * (1.0 - smoothstep(0.86, 0.96, r));
        color = vec4(vExtra.rgb, ring * 0.9 * (1.0 - vExtra.w));
    } else if (type > 19.5) {
        // About a man picked out: his health in the outer ring, bone white, and his wind in the inner, sea green, each filled
        // from the top round with the clock as far as he has it, the whole of it faintly behind (extra: health, wind or
        // below nought if he never runs, 1 if only looked at). No side's colour is either's.
        float round = fract(atan(vUv.x, vUv.y) / 6.2831853 + 1.0);
        r *= 1.45;  // (drawn so much wider than the rings, for their glow)
        float soft = fwidth(r) + 0.012;
        float outer = smoothstep(0.82 - soft, 0.82, r) * (1.0 - smoothstep(0.92, 0.92 + soft, r));
        // A rider: his mount's life in a ring of its own between them, saddle brown (extra.w, from 1 up).
        bool rides = vExtra.w > 0.5;
        float mountHas = vExtra.w - 1.0, at = rides ? 0.53 : 0.67;
        float middle = rides ? smoothstep(0.68 - soft, 0.68, r) * (1.0 - smoothstep(0.77, 0.77 + soft, r)) : 0.0;
        float inner = vExtra.y < 0.0 ? 0.0 : smoothstep(at - soft, at, r) * (1.0 - smoothstep(at + 0.08, at + 0.08 + soft, r));
        float edge = max(soft / max(r, 0.1) * 0.2, 0.004);
        float hp = vExtra.x > 0.995 ? 1.0 : 1.0 - smoothstep(vExtra.x - edge, vExtra.x + edge, round);
        float wind = vExtra.y > 0.995 ? 1.0 : 1.0 - smoothstep(vExtra.y - edge, vExtra.y + edge, round);
        float low = 1.0 - smoothstep(0.25, 0.4, vExtra.x);
        vec3 health = vec3(0.93, 0.93, 0.86) * (1.0 - low * 0.35 * (0.5 + 0.5 * sin(uTime * 5.0)));
        vec3 c = inner > outer ? vec3(0.25, 0.88, 0.80) : health;
        if (vExtra.z > 0.5) c = mix(c, vec3(dot(c, vec3(0.33))), 0.6) * 0.8;
        float full = inner > outer ? wind : hp;
        if (middle > max(inner, outer)) {
            c = vec3(0.88, 0.58, 0.24) * (vExtra.z > 0.5 ? 0.75 : 1.0);
            full = mountHas > 0.995 ? 1.0 : 1.0 - smoothstep(mountHas - edge, mountHas + edge, round);
        }
        color = vec4(mix(c * 0.55, c, full), max(middle, max(inner, outer)) * mix(0.34, 0.85, full));
        // His lord is by (params.z): the ring glows gold, and breathes.
        float led = vParams.z;
        if (led > 0.01) {
            float breath = 0.80 + 0.20 * sin(uTime * 2.2);
            float halo = led * breath * (0.80 * exp(-abs(r - 0.87) * 6.5) + 0.14 * step(r, 0.87)) * (1.0 - smoothstep(1.15, 1.45, r));
            vec3 gold = vec3(1.0, 0.58, 0.12);
            color.rgb = mix(color.rgb, gold * mix(0.55, 1.25 * breath, full), min(1.2 * led, 0.9) * step(max(inner, middle), outer));
            color.rgb = mix(gold, color.rgb, color.a / max(color.a + halo * (1.0 - color.a), 0.001));
            color.a = color.a + halo * (1.0 - color.a);
        }
    } else if (type < 3.5) {
        // Corpse seen from above, lying along +x. Fades from team colours to bone over a week.
        vec2 p = vUv;
        float body = 1.0 - smoothstep(0.0, 0.05, length(max(abs(p - vec2(-0.05, 0.0)) - vec2(0.38, 0.13), 0.0)) - 0.05);
        float head = 1.0 - smoothstep(0.11, 0.15, length(p - vec2(0.48, 0.02)));
        float legs = 1.0 - smoothstep(0.0, 0.04, length(max(abs(p - vec2(-0.62, 0.0)) - vec2(0.22, 0.12), 0.0)) - 0.02);
        float arm = 1.0 - smoothstep(0.0, 0.03, length(max(abs(p - vec2(0.1, 0.3)) - vec2(0.2, 0.05), 0.0)));
        float decay = smoothstep(3600.0, 86400.0 * 7.0, age);
        vec3 cloth = mix(vExtra.rgb * 0.7, vec3(0.25, 0.22, 0.18), decay);
        vec3 skin = mix(vec3(0.75, 0.6, 0.5), vec3(0.85, 0.82, 0.74), decay);
        vec3 c = vec3(0.0);
        float a = 0.0;
        if (legs > 0.5) { c = mix(vec3(0.22, 0.17, 0.12), vec3(0.8, 0.77, 0.7), decay); a = 1.0; }
        if (body > 0.5) { c = cloth; a = 1.0; }
        if (arm > 0.5) { c = cloth * 0.9; a = 1.0; }
        if (head > 0.5) { c = skin; a = 1.0; }
        color = vec4(c, a);
    } else if (type < 4.5) {
        // A blast's hole, dug: a hollow with the earth it threw up in a ragged lip round it. The hollow's wall toward
        // the sun lies in its own shade and the far wall is lit, the lip the other way about, so it reads as a hole
        // and a mound, not a stain; loose clods lie beyond, and soot is thrown out in spokes. Greening over months.
        float a = atan(vUv.y, vUv.x);
        float cy = cos(vParams.x), sy = sin(vParams.x);
        vec2 dir = normalize(vec2(cy * vUv.x - sy * vUv.y, sy * vUv.x + cy * vUv.y) + 1e-5);
        float toSun = dot(dir, normalize(kSun.xy));
        float n1 = valueNoise2(vUv * 5.0 + seed * 31.0), n2 = valueNoise2(vUv * 13.0 + seed * 7.0);
        float spokes = 0.5 + 0.5 * sin(a * 7.0 + seed * 9.0);
        spokes = spokes * 0.6 + (0.5 + 0.5 * sin(a * 11.0 + seed * 3.7)) * 0.4;
        float reach = 0.5 + 0.48 * pow(spokes, 3.0);
        float scorch = (1.0 - smoothstep(reach - 0.25, reach, r + (n1 - 0.5) * 0.12)) * (1.0 - smoothstep(0.55, 1.0, r) * 0.5);
        float lipAt = 0.33 + 0.045 * sin(a * 5.0 + seed * 12.0) + 0.06 * (n1 - 0.5);
        float hollow = 1.0 - smoothstep(lipAt - 0.07, lipAt - 0.01, r);
        float lip = smoothstep(lipAt - 0.08, lipAt, r) * (1.0 - smoothstep(lipAt + 0.02, lipAt + 0.12 + 0.1 * n1, r)) * (0.55 + 0.45 * smoothstep(0.3, 0.6, n2));
        vec2 lump = floor(vUv * 22.0);
        float big = hash12(lump + seed * 17.0);
        float clod = step(0.86, big) * (1.0 - smoothstep(0.55, 0.95, length(fract(vUv * 22.0) - 0.5 + (n2 - 0.5) * 0.35) / (0.18 + 1.8 * (big - 0.86)))) * step(lipAt, r) * (1.0 - smoothstep(0.5, 0.95, r));
        // (In a hole really dug the land has the shape and the bare earth: this is the soot in it, and the clods round about.)
        if (vDug > 0.05) hollow = 0.0, lip = 0.0;
        vec3 earth = vec3(0.25, 0.18, 0.11) * (0.65 + 0.7 * n2);
        float depth = clamp(1.0 - r / max(lipAt, 1e-3), 0.0, 1.0);
        vec3 wall = earth * (0.22 + 0.8 * clamp(0.5 - 0.6 * toSun, 0.0, 1.0));
        vec3 pit = mix(wall, vec3(0.05, 0.04, 0.035), smoothstep(0.45, 0.95, depth));
        vec3 mound = earth * (0.6 + 0.65 * clamp(0.5 + 0.6 * toSun, 0.0, 1.0));
        vec3 c = vec3(0.07, 0.055, 0.045);
        c = mix(c, earth * 0.9, clod);
        c = mix(c, mound, lip);
        c = mix(c, pit, hollow);
        float heal = smoothstep(86400.0, 86400.0 * 60.0, age);
        color = vec4(c, max(max(scorch * 0.82, clod * 0.85), max(lip, hollow) * 0.96) * mix(1.0, 0.18, heal));
        // Embers in its floor and scattered on the burnt ground, winking out over some seconds.
        float cooling = 1.0 - smoothstep(0.3, 9.0, age);
        if (cooling > 0.0) {
            float bed = smoothstep(0.80 - 0.34 * cooling, 0.98, n2 * 0.6 + valueNoise2(vUv * 27.0 + seed * 3.0) * 0.4 + 0.16 * (1.0 - smoothstep(0.1, 0.4, r))) * (1.0 - smoothstep(0.25, 0.6, r));
            // (Coals the size of a fist, whatever the size of the hole, not veins of fire.)
            vec2 coal = vUv * vParams.y;
            bed *= smoothstep(0.56, 0.80, valueNoise2(coal * 4.3 + seed * 11.0)) * (0.35 + 0.65 * smoothstep(0.35, 0.7, valueNoise2(coal * 11.0)));
            embers = vec3(1.35, 0.30, 0.035) * bed * cooling * cooling * (0.75 + 0.25 * sin(uTime * 5.0 + n1 * 30.0));
        }
    } else if (type > 6.5 && type < 7.5) {
        // Order marker: a soft dot (the facing line).
        color = vec4(vExtra.rgb, 0.9 * (1.0 - smoothstep(0.55, 0.95, r)) * (1.0 - vExtra.w));
    } else if (type > 7.5 && type < 8.5) {
        // Order marker: an arrowhead pointing along +x (the way to face).
        float halfW = (0.9 - vUv.x) * 0.45;
        float inside = step(-0.5, vUv.x) * step(vUv.x, 0.9) * (1.0 - smoothstep(halfW - 0.06, halfW, abs(vUv.y)));
        color = vec4(vExtra.rgb, 0.9 * inside * (1.0 - vExtra.w));
    } else if (type > 8.5 && type < 9.5) {
        // A stretch of a path (renderer_orders.cpp): a bar along +x, the whole width of the square and a third of its
        // height, so the size is half its length.
        float bar = (1.0 - smoothstep(0.27, 0.35, abs(vUv.y))) * (1.0 - smoothstep(0.94, 1.0, abs(vUv.x)));
        color = vec4(vExtra.rgb, 0.95 * bar * (1.0 - vExtra.w));
    } else if (type > 9.5 && type < 10.5) {
        // The quarry of a hunt: a ring with a cross through it that reaches beyond.
        float ring = smoothstep(0.5, 0.58, r) * (1.0 - smoothstep(0.66, 0.74, r));
        float cross = max((1.0 - smoothstep(0.07, 0.12, abs(vUv.x))) * step(abs(vUv.y), 0.98),
                          (1.0 - smoothstep(0.07, 0.12, abs(vUv.y))) * step(abs(vUv.x), 0.98)) * step(0.3, r);
        color = vec4(vExtra.rgb, 0.95 * max(ring, cross) * (1.0 - vExtra.w));
    } else if (type > 10.5 && type < 11.5) {
        // A numbered badge (a queued order's place in the queue): a dark disc with a ring and the digit (vParams.z, 1-9) in
        // seven segments, all in the colour of the line.
        float digit = floor(vParams.z + 0.5);
        float disc = 1.0 - smoothstep(0.9, 0.98, r);
        float ring = smoothstep(0.7, 0.78, r) * (1.0 - smoothstep(0.88, 0.96, r));
        int mask = 0x3F;
        if (digit < 1.5) mask = 0x06; else if (digit < 2.5) mask = 0x5B; else if (digit < 3.5) mask = 0x4F;
        else if (digit < 4.5) mask = 0x66; else if (digit < 5.5) mask = 0x6D; else if (digit < 6.5) mask = 0x7D;
        else if (digit < 7.5) mask = 0x07; else if (digit < 8.5) mask = 0x7F; else if (digit < 9.5) mask = 0x6F;
        float lit = 0.0;
        vec2 p = vec2(-vUv.x, vUv.y);
        const float w = 0.075;
        if ((mask & 1) != 0)  lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(-0.26, -0.5), vec2(0.26, -0.5))));
        if ((mask & 2) != 0)  lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(0.28, -0.48), vec2(0.28, -0.02))));
        if ((mask & 4) != 0)  lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(0.28, 0.02), vec2(0.28, 0.48))));
        if ((mask & 8) != 0)  lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(-0.26, 0.5), vec2(0.26, 0.5))));
        if ((mask & 16) != 0) lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(-0.28, 0.02), vec2(-0.28, 0.48))));
        if ((mask & 32) != 0) lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(-0.28, -0.48), vec2(-0.28, -0.02))));
        if ((mask & 64) != 0) lit = max(lit, 1.0 - smoothstep(w, w + 0.05, seg(p, vec2(-0.26, 0.0), vec2(0.26, 0.0))));
        float ink = max(ring, lit);
        color = vec4(mix(vec3(0.03, 0.03, 0.04), vExtra.rgb, ink), max(disc * 0.78, ink) * (1.0 - vExtra.w));
    } else if (type > 11.5 && type < 12.5) {
        // The shade at a building's foot, where the sky is shut out of the corner between wall and ground: darkest
        // against the stone, gone within extra.w metres of it. The foot is a box of half extents extra.xy (m) with
        // its corners rounded by extra.z (a round tower: all radius).
        vec2 q = abs(vUv) * vParams.y - vExtra.xy;
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - vExtra.z;
        float k = 1.0 - smoothstep(0.0, vExtra.w, d);
        color = vec4(0.03, 0.04, 0.02, 0.62 * k * k);
    } else if (type > 12.5 && type < 13.5) {
        // Trodden earth (before a door, round a well): a ragged patch worn through the grass, bare in the middle.
        float a = atan(vUv.y, vUv.x);
        float edge = 0.7 + 0.16 * sin(a * 3.0 + seed * 6.28) + 0.1 * sin(a * 5.0 + seed * 17.0);
        float worn = (1.0 - smoothstep(edge * 0.35, edge, r)) * (0.6 + 0.4 * hash12(floor((vUv + 1.0) * 24.0) + seed));
        color = vec4(vec3(0.33, 0.27, 0.19) * (0.85 + 0.3 * hash12(floor((vUv + 1.0) * 9.0))), 0.78 * worn);
    } else if (type > 16.5 && type < 17.5) {
        // The ground about a ruin (extra.xy: its half extents, m; extra.w: how far it reaches): the earth sour and bare against
        // the stone, breaking up outward into the grass in patches; grit, chips and sunk paving in it.
        vec2 q = abs(vUv) * vParams.y - vExtra.xy, w = vGround;
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
        float broad = valueNoise2(w * 0.33) * 0.6 + valueNoise2(w * 1.1 + 9.0) * 0.4, fine = valueNoise2(w * 5.0) * 0.5 + valueNoise2(w * 13.0 + 3.0) * 0.5;
        float bare = ruinBare(w, d, vExtra.w);
        bare *= 1.0 - smoothstep(vParams.y * 0.85, vParams.y, length(vUv) * vParams.y * 0.80);
        vec3 c = mix(vec3(0.17, 0.135, 0.09), vec3(0.30, 0.25, 0.17), broad) * (0.75 + 0.5 * fine);
        vec2 g = w * 2.6 + (vec2(valueNoise2(w * 3.0), valueNoise2(w * 3.0 + 40.0)) - 0.5) * 0.9, cell = floor(g);
        float h = hash12(cell + 5.0), a = h * 40.0, big = 0.06 + 0.20 * fract(h * 17.0);
        vec2 f = fract(g) - 0.5 - (vec2(fract(h * 31.0), fract(h * 71.0)) - 0.5) * 0.45;
        f = vec2(cos(a) * f.x - sin(a) * f.y, sin(a) * f.x + cos(a) * f.y);
        float chip = step(0.55, h) * (1.0 - smoothstep(big * 0.8, big, max(abs(f.x), abs(f.y) * 1.5) + 0.35 * abs(f.x + f.y)));
        c = mix(c, vec3(0.37, 0.355, 0.30) * (0.7 + 0.5 * fract(h * 53.0)), chip * 0.85);
        color = vec4(c, clamp(bare * 0.93, 0.0, 1.0));
    } else if (type > 13.5 && type < 14.5) {
        // A stretch of a rolling boulder's furrow, along +x: bare scuffed earth down the middle, the grass pressed
        // flat and pale either side of it, ragged at the edges; it greens over in a season.
        float across = abs(vUv.y), grain = hash12(floor((vUv + 1.0) * 14.0) + seed * 57.0);
        float ends = 1.0 - smoothstep(0.55, 1.0, abs(vUv.x));
        float rut = 1.0 - smoothstep(0.2, 0.42 + 0.1 * grain, across);
        float pressed = 1.0 - smoothstep(0.5, 0.78 + 0.12 * grain, across);
        vec3 earth = vec3(0.2, 0.15, 0.1) * (0.8 + 0.4 * grain);
        vec3 straw = vec3(0.47, 0.45, 0.25) * (0.85 + 0.3 * grain);
        float heal = smoothstep(86400.0, 86400.0 * 90.0, age);
        color = vec4(mix(straw, earth, rut), ends * max(rut * 0.8, pressed * 0.42) * mix(1.0, 0.2, heal));
    } else if (type > 15.5 && type < 16.5) {
        // The fire's ground, a piece of it (renderer_fire.cpp): read from the fire's map through the bend that makes
        // its squares a running shape. Burnt ground is char, not one black: soot and scorched earth in patches, drifts
        // of pale ash, a fine grain of stubble and cinders, and outside it a fringe of grass singed straw-brown; a few
        // embers in it while it is still warm. Ground alight is dark and sooty too, with only pin-points of glowing
        // stubble in it: the fire is the tongues that stand on it (particles), and its light is theirs, not the
        // earth's. Where its edge is advancing over fresh ground (B: how lately the square caught) a thin bright line
        // runs, broken and flickering, and here and there a low lick.
        vec2 w = vGround;
        float size = uCells * uCellSize;
        vec4 f = textureLod(uBurn, burnWarp(w) / size, 0.0);
        float glowAround = (textureLod(uBurn, (w + vec2(1.7, 0.0)) / size, 0.0).g + textureLod(uBurn, (w - vec2(1.7, 0.0)) / size, 0.0).g +
                            textureLod(uBurn, (w + vec2(0.0, 1.7)) / size, 0.0).g + textureLod(uBurn, (w - vec2(0.0, 1.7)) / size, 0.0).g + textureLod(uBurn, w / size, 0.0).g) * 0.2;
        // (Char a metre and a half about: the singed fringe reaches that far past the black.)
        float nearR = (textureLod(uBurn, (w + vec2(1.6, 0.4)) / size, 0.0).r + textureLod(uBurn, (w - vec2(1.6, 0.4)) / size, 0.0).r +
                       textureLod(uBurn, (w + vec2(-0.4, 1.6)) / size, 0.0).r + textureLod(uBurn, (w - vec2(-0.4, 1.6)) / size, 0.0).r) * 0.25;
        if (f.r + f.g + f.b + glowAround + nearR < 0.004) discard;  // (most of a quad at a fire's edge: nothing here)
        float alight = smoothstep(0.02, 0.16, f.g);
        float n1 = valueNoise2(w * 0.8 + 11.0), n2 = valueNoise2(w * 3.3 + 5.0), n3 = hash12(floor(w * 22.0));
        float grain = valueNoise2(w * 11.0 + 3.0) * 0.6 + valueNoise2(w * 27.0 + 9.0) * 0.4;  // (soft: no square cells to be seen close to)
        float black = max(f.r, alight) + (n2 - 0.5) * 0.28;
        float cover = smoothstep(0.24, 0.72, black + (grain - 0.5) * 0.35);
        float deep = smoothstep(0.48, 0.8, black);
        float singe = smoothstep(0.03, 0.45, max(black, nearR + max(glowAround, 0.0) * 0.6) + 0.15 * (n2 - 0.5)) * (1.0 - cover);
        vec3 burnt = mix(vec3(0.085, 0.074, 0.066), vec3(0.19, 0.155, 0.12), smoothstep(0.3, 0.8, n1));
        burnt = mix(burnt, vec3(0.25, 0.245, 0.235), smoothstep(0.6, 0.85, valueNoise2(w * 2.3 + 40.0)) * 0.55);
        burnt *= 0.78 + 0.44 * grain;  // stubble and cinders
        vec3 c = mix(vec3(0.17, 0.115, 0.05), burnt, deep);
        vec2 fleck = fract(w * 22.0) - 0.5;
        c = mix(c, vec3(0.3, 0.29, 0.28), step(0.94, n3) * (1.0 - smoothstep(0.2, 0.4, length(fleck))) * deep * 0.45);  // flecks of white ash
        float out_ = smoothstep(0.3, 0.8, f.r);  // burnt out here (B is then its warmth; while alight, how lately it caught)
        if (f.b > 0.0 && out_ > 0.0) {
            float ember = smoothstep(0.87, 0.94, valueNoise2(w * 9.0 + vec2(0.0, uTime * 0.04))) * smoothstep(0.35, 0.95, f.b) * deep * out_;
            c = mix(c, vec3(0.85, 0.3, 0.05), clamp(ember * (0.45 + 0.3 * sin(uTime * 4.0 + n2 * 30.0)), 0.0, 1.0));
        }
        float a = cover * (0.72 + 0.2 * n1);
        // The singed fringe: grass dried and browned, thinning out.
        c = mix(vec3(0.3, 0.22, 0.1) * (0.8 + 0.4 * grain), c, a / max(a + singe * 0.55, 1e-3));
        a = max(a, singe * 0.55);
        float t = uTime;
        float flick = 0.82 + 0.18 * sin(t * 11.0 + w.x * 0.7) * sin(t * 7.3 + w.y * 0.9);
        if (alight > 0.0) {
            float under = alight * 0.86 * (1.0 - out_) * smoothstep(0.02, 0.3, f.g + (grain - 0.5) * 0.25);
            vec3 soot = mix(vec3(0.045, 0.038, 0.033), vec3(0.1, 0.085, 0.07), smoothstep(0.35, 0.8, n1)) * (0.6 + 0.8 * grain);
            c = mix(c, soot, under);
            a = max(a, under);
            // Pin-points of stubble glowing in it, winking.
            vec2 pinAt = fract(w * 7.0) - 0.5;
            float pin = step(0.975, hash12(floor(w * 7.0) + floor(t * 3.0 + n2 * 5.0))) * (1.0 - smoothstep(0.12, 0.3, length(pinAt))) * under * (0.3 + 0.7 * f.g);
            c = mix(c, vec3(0.9, 0.34, 0.05), pin * 0.65);
            // Coals: the bed of it glows through the soot in veins that breathe, hottest where it burns fiercest.
            float vein = 1.0 - abs(valueNoise2(w * 3.7 + vec2(t * 0.05, 0.0)) - 0.5) * 2.0, vein2 = 1.0 - abs(valueNoise2(w * 9.3 - vec2(0.0, t * 0.07)) - 0.5) * 2.0;
            float coal = smoothstep(0.72, 1.0, vein * 0.6 + vein2 * 0.4) * (0.6 + 0.4 * sin(t * 2.3 + n1 * 19.0)) * under * smoothstep(0.1, 0.6, f.g);
            c = mix(c, mix(vec3(0.62, 0.10, 0.01), vec3(1.0, 0.46, 0.08), coal), coal);
            float fresh = smoothstep(0.15, 0.7, f.b) * (1.0 - out_);
            float front = smoothstep(0.01, 0.05, f.g) * (1.0 - smoothstep(0.12, 0.26, f.g)) * fresh;
            front *= smoothstep(0.25, 0.6, valueNoise2(w * 4.5 + vec2(t * 1.3, -t * 0.9)));
            float lick = smoothstep(0.9, 0.97, valueNoise2(w * 9.0 + vec2(0.0, -t * 2.2))) * alight * f.g * (1.0 - out_) * 0.45;
            float bright = clamp(front * 0.9 + lick, 0.0, 1.0);
            c = mix(c, mix(vec3(0.75, 0.2, 0.02), vec3(1.0, 0.62, 0.14), front), bright);
            a = max(a, bright);
        }
        float light = smoothstep(0.0, 0.5, glowAround) * 0.13 * flick * (1.0 - a);
        color = vec4(mix(vec3(1.0, 0.55, 0.2), c, a / max(a + light, 1e-3)), a + light);
    } else {
        // Body part on the ground: extra.x = kind (2 head, 3 arm, 4 leg, 5 bone), extra.y = owner.
        float kind = vExtra.x;
        vec3 team = vExtra.y < 0.5 ? vec3(0.22, 0.42, 0.92) : vec3(0.86, 0.18, 0.14);
        float decay = smoothstep(3600.0, 86400.0 * 7.0, age);
        vec3 skin = mix(vec3(0.78, 0.6, 0.5), vec3(0.85, 0.82, 0.74), decay);
        vec3 c = vec3(0.0);
        float a = 0.0;
        if (kind < 2.5) {
            if (r < 0.55) { c = skin; a = 1.0; }
            if (r < 0.55 && vUv.x < -0.25) { c = vec3(0.45, 0.04, 0.03); }
        } else if (kind < 4.5) {
            float d = seg(vUv, vec2(-0.8, 0.0), vec2(0.8, 0.0));
            if (d < 0.22) { c = vUv.x > 0.3 ? skin : mix(team * 0.7, vec3(0.25, 0.2, 0.15), decay); a = 1.0; }
            if (d < 0.22 && vUv.x < -0.65) c = vec3(0.45, 0.04, 0.03);
        } else {
            float d = min(seg(vUv, vec2(-0.7, 0.0), vec2(0.7, 0.0)) - 0.1,
                          min(length(vUv - vec2(-0.75, 0.1)), length(vUv - vec2(0.75, -0.1))) - 0.17);
            if (d < 0.0) { c = vec3(0.86, 0.83, 0.74); a = 1.0; }
        }
        color = vec4(c, a);
    }
    if (color.a < 0.01) discard;
    // (What lies on the ground takes the light of the day; rings and marks, and a fire's own ground, do not.)
    if (type < 0.5 || (type > 2.5 && type < 5.5) || (type > 12.5 && type < 14.5)) color.rgb = color.rgb * kDay + embers;
    if (type > 16.5 && type < 17.5) {  // (it hides the ground it lies on, and that ground's shadows: it has its own)
        vec3 at = vec3(vGround, vHigh);
        color.rgb *= kDay * mix(0.42, 1.0, shadowAt(at, vec3(0.0, 0.0, 1.0)) * cloudShade(vGround));
    }
    oColor = vec4(mix(color.rgb, uwSky(), vFog), color.a);
}
)";

// ---------------------------------------------------------------- arrows
// Per instance: pos, dir, info (rest seconds, state: 0 flying, 1 stuck, 2 lying, 3 empty, 4 embedded, 5 in flesh; and to the
// state of one that moves, flying or in a man, is added a die of its own, under 0.4: arrowDie in renderer.h).
// An arrow is a mesh (kArrowNearVs, renderer_arrows.cpp) where its length covers this many pixels, a streak where fewer.
constexpr float kArrowNearPx = 16.0f;
inline const char* kArrowVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in vec3 iDir;
layout(location = 2) in vec2 iInfo;
out float vAlong;
out float vFog;
flat out float vStuck;
flat out float vAge;
void main() {
    float state = iInfo.y;
    if ((state > 2.5 && state < 3.5) || dot(iDir, iDir) < 1e-6) { gl_Position = kCulled; return; }
    float dist = distance(uEye, iPos);
    float px = uPxScale * dist;
    if (px * 16.0 < 1.0) { gl_Position = kCulled; return; }  // near: the mesh
    vec3 dir = normalize(iDir);
    vec3 tip, tail;
    float width;
    if (state < 0.5) {
        // In flight: never shorter than a visible streak.
        float len = max(0.85, px * 14.0);
        width = max(0.045, px * 2.0);
        tip = iPos;
        tail = iPos - dir * len;
    } else {
        if (0.85 < px * 2.0 || dist > uCamDist * 2.0 + 200.0) { gl_Position = kCulled; return; }
        width = max(0.03, px * 1.4);
        vec3 base = iPos;  // (on the ground as the battle has it: Renderer::landedArrow)
        if (state > 3.5) {
            // Embedded in a tree or wall where it struck.
            tip = iPos + dir * 0.12;
            tail = iPos - dir * 0.7;
        } else if (state < 1.5) {
            // Stuck: buried tip first, shaft standing out of the ground.
            vec3 d = normalize(vec3(dir.xy * 0.8, min(dir.z, -0.55)));
            tip = base + d * 0.22;
            tail = base - d * 0.62;
        } else {
            vec3 d = normalize(vec3(dir.xy, 0.0) + vec3(1e-4, 0.0, 0.0));
            tip = base + d * 0.42 + vec3(0.0, 0.0, 0.03);
            tail = base - d * 0.42 + vec3(0.0, 0.0, 0.03);
        }
    }
    vec3 side = normalize(cross(tail - tip, uEye - iPos) + vec3(0.0, 0.0, 1e-5)) * width;
    float t = float(gl_VertexID & 1);
    float s = float((gl_VertexID >> 1) & 1) * 2.0 - 1.0;
    vec3 world = mix(tail, tip, t) + side * s * 0.5;
    vAlong = t;
    vStuck = state;
    vAge = max(uGameSeconds - iInfo.x, 0.0);
    vFog = uwFogFactor(fogFactor(dist), dist);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kArrowFs = R"(
in float vAlong;
in float vFog;
flat in float vStuck;
flat in float vAge;
out vec4 oColor;
void main() {
    vec3 shaft = vec3(0.50, 0.36, 0.20);
    vec3 fletch = vec3(0.95, 0.93, 0.86);
    vec3 c = vAlong < 0.2 ? fletch : shaft;
    c *= kDay;
    if (vAlong > 0.92) c = vec3(0.35);
    // Weathering: shafts grey and darken over days.
    if (vStuck > 0.5) c = mix(c, vec3(0.30, 0.28, 0.25), smoothstep(3600.0, 86400.0 * 3.0, vAge));
    oColor = vec4(mix(c, uwSky(), vFog), 1.0);
}
)";

inline const char* kArrowNearVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in vec3 iDir;
layout(location = 2) in vec2 iInfo;
layout(location = 3) in vec3 aAt;      // along it, nock to point (0 to 1); across it, metres
layout(location = 4) in vec3 aNormal;  // (x along it)
layout(location = 5) in float aOf;
out vec3 vWorld;
out vec3 vNormal;
out vec3 vAt;
flat out float vOf;
flat out float vState;
flat out float vAge;
flat out float vSeed;
void main() {
    float state = floor(iInfo.y);
    float dist = distance(uEye, iPos);
    float px = uPxScale * dist;
    if ((state > 2.5 && state < 3.5) || dot(iDir, iDir) < 1e-6 || px * 16.0 >= 1.0) { gl_Position = kCulled; return; }
    const float kLength = 0.82;
    vec3 d = normalize(iDir), tail;
    // Which way it is turned about its length, and its colour. Never from where it is, if that changes: in a man who so much as
    // breathes it would be turned afresh every frame.
    float die = fract(iInfo.y);
    vSeed = die > 0.0 ? die * 2.5 : fract(sin(dot(iPos.xy, vec2(12.9898, 78.233))) * 43758.5453);
    float age = max(uGameSeconds - iInfo.x, 0.0);
    vec3 base = iPos;
    if (state < 0.5) {
        tail = iPos - d * kLength;
    } else if (state > 3.5) {
        tail = iPos + d * 0.12 - d * kLength;
    } else if (state < 1.5) {
        d = normalize(vec3(d.xy * 0.8, min(d.z, -0.55)));
        tail = base + d * (0.14 + 0.1 * vSeed) - d * kLength;
    } else {
        d = normalize(vec3(d.xy, 0.0) + vec3(1e-4, 0.0, 0.0));
        tail = base - d * 0.42 + vec3(0.0, 0.0, 0.02);
    }
    vec3 u = normalize(abs(d.z) < 0.998 ? cross(vec3(0.0, 0.0, 1.0), d) : vec3(1.0, 0.0, 0.0)), w = cross(d, u);
    // Each turned its own way about its length; those in the air spin as their feathers turn them.
    float turn = vSeed * 6.2832 + (state < 0.5 ? uTime * 14.0 : 0.0);
    vec3 a = u * cos(turn) + w * sin(turn), b = w * cos(turn) - u * sin(turn);
    // Never thinner than most of a pixel: it would break up into dots.
    float thick = max(1.0, (aOf < 0.5 ? 0.4 : 0.15) * px / 0.0075);
    vec2 across = aAt.yz * thick;
    float out1 = 1.0 - aAt.x;
    // Just struck, it quivers.
    float shake = state > 0.5 && state != 2.0 && iInfo.x > 0.0 ? 0.045 * exp(-age * 6.0) * sin(age * 95.0) * out1 * out1 : 0.0;
    vWorld = tail + d * (aAt.x * kLength) + a * across.x + b * across.y + u * shake;
    vNormal = d * aNormal.x + a * aNormal.y + b * aNormal.z;
    vAt = aAt;
    vOf = aOf;
    vState = state;
    vAge = age;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";
inline const char* kArrowNearFs = R"(
in vec3 vWorld;
in vec3 vNormal;
in vec3 vAt;
flat in float vOf;
flat in float vState;
flat in float vAge;
flat in float vSeed;
out vec4 oColor;
void main() {
    vec3 n = normalize(vNormal), eye = normalize(uEye - vWorld);
    if (dot(n, eye) < 0.0) n = -n;
    float r = length(vAt.yz);
    vec3 c;
    float shine = 0.0;
    if (vOf < 0.5) {
        // Ash, its grain along it.
        c = mix(vec3(0.46, 0.33, 0.19), vec3(0.62, 0.47, 0.29), vSeed) * (0.9 + 0.16 * valueNoise2(vec2(vAt.x * 5.0 + vSeed * 40.0, 0.5)));
    } else if (vOf < 1.5) {
        c = vec3(0.30, 0.31, 0.33) * (0.8 + 0.4 * valueNoise2(vAt.xy * vec2(60.0, 300.0)));
        shine = 0.55;
    } else if (vOf < 3.5) {
        // A vane: the barbs slanting back from the quill, a split in it here and there; greylag, and the cock feather dyed.
        float barb = vAt.x * 0.82 + r * 0.7;
        c = vOf < 2.5 ? mix(vec3(0.86, 0.84, 0.78), vec3(0.50, 0.47, 0.43), smoothstep(0.35, 0.75, valueNoise2(vec2(barb * 22.0 + vSeed * 9.0, 1.5)))) : vec3(0.58, 0.09, 0.06);
        c *= 0.82 + 0.26 * sin(barb * 900.0) * 0.5 + 0.13;
        if (fract(barb * 14.0 + vSeed * 5.0) > 0.965 && r > 0.012) discard;
    } else {
        c = vec3(0.24, 0.15, 0.09);  // sinew
    }
    if (vState > 0.5) {
        // Weathering: the shafts grey and darken over days.
        c = mix(c, vec3(0.30, 0.28, 0.25), smoothstep(3600.0, 86400.0 * 3.0, vAge) * 0.8);
        // In a man, wet to where it went in and splashed above.
        if (vState > 4.5) {
            float wet = smoothstep(0.56, 0.80, vAt.x + 0.10 * valueNoise2(vec2(vAt.x * 30.0, vSeed * 20.0 + vAt.y * 200.0)));
            c = mix(c, vec3(0.24, 0.012, 0.012), wet * 0.92);
            shine = max(shine, wet * 0.35);
        } else if (vState < 1.5) {
            c = mix(c, vec3(0.20, 0.15, 0.10), smoothstep(0.66, 0.80, vAt.x) * 0.6);  // earth on it
        }
    }
    float sun = max(dot(n, kSun), 0.0) * shadowAt(vWorld, n);
    vec3 lit = c * lightOf(0.62 + 0.38 * n.z, sun);
    lit += kSunlight * shine * sun * pow(max(dot(n, normalize(kSun + eye)), 0.0), 40.0);
    float dist = distance(uEye, vWorld);
    oColor = vec4(mix(lit, uwSky(), uwFogFactor(fogFactor(dist), dist)), 1.0);
}
)";

// ---------------------------------------------------------------- fireballs
// A wizard's fire, or a stone burning as it falls: a ball of light, turned to the eye whatever way it is seen.
inline const char* kOrbVs = R"(
layout(location = 0) in vec3 iPos;  // its middle
layout(location = 1) in float iSize;
out vec2 vUv;
out float vFog;
void main() {
    float dist = distance(uEye, iPos);
    float size = max(iSize, uPxScale * dist * 4.5);  // never smaller than a few pixels
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) - 0.5;
    vec3 up = normalize(cross(uCamRight, iPos - uEye));
    vUv = corner;
    vFog = uwFogFactor(fogFactor(dist), dist);
    gl_Position = uViewProj * vec4(iPos + (uCamRight * corner.x + up * corner.y) * size, 1.0);
}
)";
inline const char* kOrbFs = R"(
in vec2 vUv;
in float vFog;
out vec4 oColor;
void main() {
    float r = length(vUv);
    if (r > 0.5) discard;
    vec3 c = mix(vec3(1.0, 0.95, 0.6), vec3(1.0, 0.35, 0.05), r * 2.0) * 1.3;
    oColor = vec4(mix(c * kMenLight, uwSky(), vFog), 1.0);
}
)";

// ---------------------------------------------------------------- meshes
// Instanced lit meshes: scenery and bodies. Per vertex: pos, normal, colour.
// Per instance: position, rotation quaternion, scale, tint.
// What the scenery's vertex shaders share (meshes and tree boards): which scenery stands where, and the instance's
// record. uLod: 1 trees of the battlefield and the close-up land; -1 the trees of the rest of the continent, which
// stand where those do not; 2 undergrowth, rocks and logs, near the camera only; 0 always drawn.
#define ILLYRIA_SCENERY_VS R"(
layout(location = 3) in vec3 iPos;
layout(location = 4) in vec4 iQuat;
layout(location = 5) in vec3 iScale;
layout(location = 6) in vec3 iTint;
uniform float uSway;
uniform float uLod;
uniform vec4 uHole;  // the battlefield
flat out float vLod;   // how much of this piece shows (the dither in dissolved()), not how big it is
vec3 rotate(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
// Undergrowth, rocks and logs stand near the camera's focus while the camera is low, wherever they exist (the
// battlefield, or the close-up land's built chunks); too small to see from anywhere else.
float sceneryNear(vec2 p) {
    float there = all(greaterThanEqual(p, uHole.xy)) && all(lessThan(p, uHole.zw)) ? 1.0 : detailMask(p);
    return there * (1.0 - smoothstep(600.0, 850.0, uCamDist)) * (1.0 - smoothstep(180.0, 270.0, distance(p, uFocus)));
}
// How much of the battlefield's and the close-up land's own trees stand at p, in place of the continent's: the
// battlefield's always, the close-up land's while the camera is near enough to have built it. The two sets are the
// same trees where both grow (one rule, one hash), so the cross-fade between them is of identical trees.
float treesHere(vec2 p) {
    bool field = all(greaterThanEqual(p, uHole.xy)) && all(lessThan(p, uHole.zw));
    return field ? 1.0 : detailMask(p) * (1.0 - smoothstep(600.0, 850.0, uCamDist));
}
float sceneryShown(vec2 p) { return uLod > 1.5 ? sceneryNear(p) : uLod > 0.5 ? treesHere(p) : uLod < -0.5 ? 1.0 - treesHere(p) : 1.0; }
// The wind in the crowns: where a vertex at relative height `up` (0 trunk, 1 top) of an instance at iPos moves to.
vec2 crownSway(float up, float sway) {
    return vec2(sin(uTime * 1.3 + iPos.x * 0.31), cos(uTime * 1.1 + iPos.y * 0.27)) * up * up * sway * iScale.z;
}
// Whether a thing about `radius` metres round the point is wholly outside the view.
bool outOfView(vec3 centre, float radius) {
    vec4 c = uViewProj * vec4(centre, 1.0);
    vec3 pad = radius * vec3(length(vec3(uViewProj[0][0], uViewProj[1][0], uViewProj[2][0])), length(vec3(uViewProj[0][1], uViewProj[1][1], uViewProj[2][1])), 0.0);
    return c.w < -radius || abs(c.x) > c.w + pad.x || abs(c.y) > c.w + pad.y;
}
)"
// The cross-fade between the battlefield's and the close-up land's trees and the continent's that stand where they
// do not: each shows in the pixels the other leaves (complementary screen dither), so nothing is scaled and no tree
// grows or shrinks.
#define ILLYRIA_SCENERY_FS R"(
flat in float vLod;
uniform float uLod;
bool dissolved() {
    if (vLod >= 0.999) return false;
    float h = hash12(gl_FragCoord.xy);
    return uLod < -0.5 ? (1.0 - h) >= vLod : h >= vLod;
}
// The scenery's light: the sun and its shadows and the clouds', a little from the sky, the river over it, the haze.
// `settles`: whether snow lies on it (not on what flies or fell this minute).
vec4 sceneryColor(vec3 albedo, vec3 n, vec3 world, bool settles) {
    if (settles) albedo = snowedOn(albedo, snowLying(climateAt(world.xy).r), n.z, world.xy);
    float sun = max(dot(n, kSun), 0.0) * shadowAt(world, n) * cloudShade(world.xy);
    vec3 light = lightOf(0.24 + 0.12 * n.z + 0.10 * max(-dot(n, kSun), 0.0), 0.8 * sun) * (1.0 - 0.18 * kWet);
    vec3 c = albedo * (light + fireGlow(world, n));
    // Under the battlefield's river (the rest of the continent has no water level).
    vec2 cell = world.xy / uCellSize;
    bool onField = all(greaterThanEqual(cell, vec2(0.0))) && all(lessThanEqual(cell, vec2(uCells)));
    if (onField && world.z < uWater) c = mix(c, vec3(0.1, 0.25, 0.32) * kDay, clamp((uWater - world.z) * 0.6, 0.0, 0.8));
    return vec4(underwaterApply(throughAir(c, world, 1.0), world), 1.0);
}
)"
inline const char* kMeshVs = ILLYRIA_SCENERY_VS R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform float uFlag; // 1: banners, whose cloth (colour.b = 2, colour.rg its place on it) waves
uniform float uOwned; // 1: a town's meshes: the tint is the holder's colour, worn by the roofs only (owner_look.h)
uniform float uHouse; // 1: the house mesh (houseSurface)
out vec3 vColor;
out vec3 vNormal;
out vec3 vWorld;
out vec2 vCloth;     // where on a flag's cloth (u from the pole, v up)
flat out float vIsCloth;
flat out vec2 vAxis; // the instance's local x on the ground, either way round (masonry)
out vec3 vObj;       // the vertex in the mesh's own unit space, and the instance's scale (buildings)
flat out vec3 vScale;
void main() {
    if (iScale.x <= 0.0) { gl_Position = kCulled; return; }
    float lod = sceneryShown(iPos.xy);
    if (lod < 0.02) { gl_Position = kCulled; return; }
    vLod = lod;  // (a tree fades in by dissolving, never by growing out of the ground)
    vec3 pos = aPos, nrm = aNormal;
    vIsCloth = 0.0;
    vCloth = vec2(0.0);
    if (uFlag > 0.5 && aColor.b > 1.5) {
        // Cloth in the wind, pinned at the pole: travelling waves growing
        // toward the fly, a little droop; each flag on its own beat.
        float u = aColor.r, v = aColor.g;
        float seed = iPos.x * 0.37 + iPos.y * 0.23;
        float a1 = u * 7.0 - uTime * 4.2 + seed, a2 = u * 12.0 - uTime * 6.9 + v * 2.5 + seed * 1.7;
        float amp = 0.045 * u + 0.012 * u * u;
        float wave = sin(a1) + 0.35 * sin(a2);
        pos.y += amp * wave;
        pos.x -= 0.03 * u * u * (0.6 + 0.4 * sin(uTime * 1.3 + seed));
        pos.z -= 0.025 * u * u * (1.0 - v * 0.5);
        // Its slope along the fly, for the light (0.508: the cloth's length).
        float slope = (amp * (cos(a1) * 7.0 + 0.35 * cos(a2) * 12.0) + (0.045 + 0.024 * u) * wave) / 0.508;
        nrm = normalize(vec3(-slope, 1.0, 0.0));
        vIsCloth = 1.0;
        vCloth = vec2(u, v);
    }
    vec3 local = pos * iScale;
    if (uSway > 0.0) {
        // Crowns sway in the wind; trunks stay put.
        local.xy += crownSway(aPos.z, uSway);
    }
    vec3 world = iPos + rotate(iQuat, local);
    vNormal = normalize(rotate(iQuat, nrm / iScale));
    // Pointing +x-ward (or +y), so pieces laid either way along one line (a
    // wall's sections, the ramp beside it and its landing) share their courses.
    vec2 ax = rotate(iQuat, vec3(1.0, 0.0, 0.0)).xy;
    ax = dot(ax, ax) > 1e-6 ? normalize(ax) : vec2(1.0, 0.0);
    vAxis = ax.x < -1e-4 || (ax.x <= 1e-4 && ax.y < 0.0) ? -ax : ax;
    // A mesh marks its turned stone (a column's drums) with green + 2 (meshes.cpp Builder::turned).
    vec3 colour = aColor;
    bool turned = uFlag < 0.5 && aColor.g > 1.5 && aColor.b < 2.5;
    if (turned) colour.g -= 2.0;
    vColor = vIsCloth > 0.5 ? iTint : colour * iTint;
    if (turned) vCloth = vec2(-2.0, 0.0);
    if (uOwned > 0.5 && vIsCloth < 0.5) {
        if (uHouse > 0.5) {
            // The tiles take the holder's colour (the mesh's red gives their shading); everything else the house's own,
            // each house a little lighter or darker than the next.
            float br = 0.85 + 0.3 * hash12(iPos.xy * 0.173);
            vColor = aNormal.z > 0.25 ? iTint * (aColor.r / 0.55) * br : aColor * vec3(1.0, 0.97, 0.92) * br;
        } else if (aColor.b > 2.5) {
            vColor = iTint * aColor.r;  // a cone (meshes.cpp kCone): colour.b marks it, colour.r is its shade
            vCloth = vec2(-1.0, 0.0);   // (unused but by cloth: here it tells the fragment shader this is a cone's roof, to be tiled whatever its colour)
        } else {
            vColor = colour;  // stone and timber: their own
        }
    }
    vWorld = world;
    vObj = aPos;
    vScale = iScale;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kMeshFs = ILLYRIA_SCENERY_FS R"(
in vec3 vColor;
in vec3 vNormal;
in vec3 vWorld;
in vec2 vCloth;
flat in float vIsCloth;
flat in vec2 vAxis;
in vec3 vObj;
flat in vec3 vScale;
out vec4 oColor;
uniform float uMasonry;  // 1: lay coursed ashlar over the surface (castles, bridges); 2: a stone building, its roof tiled and its
                         // woodwork grained besides (the keep, the temple, the sage's tower, what stands in a yard); 3: timber
                         // through and through (the works: palisades, abatis, watchtowers, barricades, engines; flying timber);
                         // 4: the same on a thing that moves (a ship), the pattern fixed to it
uniform float uGrounded; // 1: the mesh stands on the ground at its own z = 0: damp and shade gather at its foot
uniform float uHouse;    // 1: the house mesh: shingles, framed plaster, a plank door (houseSurface)
uniform vec4 uGlow[3];   // a building picked or pointed at: its middle and half widths on the ground (Renderer::TownPick)
uniform float uGlowK[3]; // ... and how much it shines
uniform float uRock;     // 1: the land's rocks: bedding planes, cracks, grain, lichen (rockSurface); 2: a boulder that flies and rolls (boulderSurface)
// Courses of dressed blocks, staggered row by row, each its own tone and here and there one from another quarry. px:
// the metres a pixel spans along each axis of the face, taken apart, so that on a wall seen at a grazing angle the
// joints the eye still resolves (those running into the distance) hold while the others, a pixel thick or less, give
// their darkness to the stone evenly instead of shimmering. bevel: how each block's face turns at its edges (along u,
// along v), for the caller to lean the normal by, so the sun picks out every arris.
vec3 coursedStone(vec3 albedo, vec2 uv, vec2 size, vec2 px, out vec2 bevel) {
    float row = floor(uv.y / size.y);
    float x = uv.x / size.x + 0.5 * mod(row, 2.0) + hash12(vec2(row, 3.7)) * 0.3;
    vec2 cell = vec2(floor(x), row);
    vec2 f = vec2(fract(x), fract(uv.y / size.y));
    vec2 e = min(f, 1.0 - f) * size;                        // metres to the nearest joint across each axis
    const float kJoint = 0.016, kArris = 0.05;
    vec2 cover = clamp(vec2(2.0 * kJoint) / max(px, vec2(2.0 * kJoint)), 0.0, 1.0);  // a joint thinner than a pixel covers that much of it
    vec2 joint = (1.0 - smoothstep(vec2(kJoint), kJoint + px, e)) * cover * (1.0 - smoothstep(vec2(0.1), vec2(0.45), px / size));
    float mortar = max(joint.x, joint.y);
    float whole = 1.0 - smoothstep(0.12, 0.5, max(px.x / size.x, px.y / size.y));    // while a block is more than a few pixels
    float h = hash12(cell + 0.5);
    float tone = 0.9 + 0.17 * h + 0.07 * (valueNoise2(uv * 3.1 * (0.45 / size.y)) - 0.5);
    vec3 quarry = h > 0.88 ? vec3(1.04, 1.0, 0.94) : h < 0.08 ? vec3(0.93, 0.94, 0.96) : vec3(1.0);
    // Each face a little dished and pitted, not planed.
    float pit = valueNoise2(uv * 23.0 + cell * 7.0);
    tone *= 1.0 - 0.06 * smoothstep(0.62, 0.8, pit) * whole;
    vec2 edge = (1.0 - smoothstep(vec2(kJoint), vec2(kJoint + kArris), e)) * (1.0 - smoothstep(vec2(0.05), vec2(0.25), px / size));
    bevel = vec2(f.x < 0.5 ? -edge.x : edge.x, f.y < 0.5 ? -edge.y : edge.y) + (vec2(pit, valueNoise2(uv * 23.0 + 40.0)) - 0.5) * 0.25 * whole;
    return albedo * mix(vec3(1.0), tone * quarry, whole) * (1.0 - 0.36 * mortar);
}
// Grain of wood running along `along` (metres), fading to its mean with distance.
float woodGrain(float along, float across, float fade) {
    return mix(0.9, 0.74 + 0.36 * valueNoise2(vec2(along * 1.7, across * 48.0)), fade);
}
// Timber in the round and sawn (the works, docs/GAME_DESIGN.md "Outworks and timber"). `lying`: the piece runs along its
// instance's x (meshes.cpp marks it), else it stands up. Each stake, pole and board keeps its own tone from the mesh; over
// it: the grain along the piece, knots, checks (the splits of seasoning), weathering silver-grey on what faces the sky
// and in patches, rot dark at the foot; bark (the mesh's grey-brown) ridged and fissured; on boards a seam every hand's
// breadth and a pair of nail heads every pace. All of it fades to its mean as a pixel covers it.
// `at`, `m`, `axis`: the place, the way the face looks and the piece's length, all in the world's metres; of a thing that moves
// (a ship riding at her lines) in its own, or the pattern would swim over it as it rocks.
void timberSurface(inout vec3 albedo, inout vec3 n, bool lying, vec3 at, vec3 m, vec2 axis) {
    vec2 perp = normalize(vec2(-m.y, m.x) + vec2(1e-4, 0.0));
    float along = lying ? dot(at.xy, axis) : at.z;
    float across = lying ? (abs(m.z) > 0.7 ? dot(at.xy, vec2(-axis.y, axis.x)) : at.z) : dot(at.xy, perp);
    float px = max(fwidth(along), fwidth(across)), fade = 1.0 - smoothstep(0.03, 0.22, px);
    bool bark = abs(vColor.r - vColor.g) < 0.075 && vColor.r < 0.42;
    if (bark) {
        // Ridges running along the trunk, fissures between them, a little moss on the side away from the sun.
        float ridge = valueNoise2(vec2(along * 3.0, across * 22.0)), fissure = smoothstep(0.62, 0.8, valueNoise2(vec2(along * 1.4, across * 9.0)));
        albedo *= mix(0.9, (0.7 + 0.5 * ridge) * (1.0 - 0.45 * fissure), fade);
        albedo = mix(albedo, albedo * vec3(0.78, 0.92, 0.6), smoothstep(0.55, 0.8, valueNoise2(at.xy * 0.9 + 5.0)) * 0.35 * step(n.y, 0.0));
        n = normalize(n + vec3(perp, 0.0) * (ridge - 0.5) * 0.35 * fade);
        return;
    }
    float g = woodGrain(along, across, fade);
    float knot = smoothstep(0.86, 0.95, valueNoise2(vec2(along * 2.2, across * 6.0) + 17.0)) * fade;
    float check = smoothstep(0.93, 0.99, valueNoise2(vec2(along * 0.8, across * 60.0) + 3.0)) * fade;
    albedo *= g * (1.0 - 0.35 * knot) * (1.0 - 0.45 * check);
    // Weathering: silver on the faces to the sky and in patches, the tone of the piece showing through.
    float grey = clamp(0.25 * max(n.z, 0.0) + 0.4 * smoothstep(0.5, 0.85, valueNoise2(at.xy * 0.37 + at.z * 0.21)), 0.0, 0.6);
    albedo = mix(albedo, vec3(dot(albedo, vec3(0.33))) * vec3(1.02, 1.0, 0.97) * 1.12, grey);
    if (lying) {
        // Boards: a dark seam every 0.22 m across, nail heads in pairs every 0.7 m along.
        float b = across / 0.22, seam = min(fract(b), 1.0 - fract(b)) * 0.22;
        albedo *= 1.0 - 0.45 * (1.0 - smoothstep(0.004, 0.004 + max(px, 0.006), seam)) * fade;
        vec2 cellN = vec2(fract(along / 0.7) - 0.5, fract(b) - 0.5) * vec2(0.7, 0.22);
        float nail = 1.0 - smoothstep(0.011, 0.011 + max(px, 0.004), min(length(cellN - vec2(0.0, 0.05)), length(cellN + vec2(0.0, 0.05))));
        albedo = mix(albedo, vec3(0.13, 0.12, 0.12), nail * fade * 0.85);
    }
}
// A boulder: sedimentary bedding planes (wavy bands, each its own tone, a dark
// seam between), cracks that follow nothing, a grain of crystals, lichen
// patches on whatever faces up, and the weather darkening the lower face. Laid
// out in world metres (faces turned to the sky by x and y, the rest by the
// horizontal along the face and z), so it is one rock face across a rock's
// triangles; fades to its mean tone as a pixel covers the grain.
// One face of it: tone (x) and lichen (y) at uv, seen from above (top) or from the side.
vec2 rockFace(vec2 uv, bool top, float px) {
    float warp = valueNoise2(uv * 1.7 + 4.0) * 1.6;
    float band = (top ? uv.x * 0.8 : uv.y * 6.0) + warp;
    float seamLine = smoothstep(0.0, 0.07, fract(band)) * smoothstep(1.0, 0.93, fract(band));
    // Cracks: thin ridges of a second noise, branching where two cross; blotches; grain.
    float c1 = abs(valueNoise2(uv * 3.1 + 11.0) - 0.5), c2 = abs(valueNoise2(uv * 6.3 + 29.0) - 0.5);
    float crack = (1.0 - smoothstep(0.0, 0.022 + px * 0.5, c1)) + 0.7 * (1.0 - smoothstep(0.0, 0.018 + px * 0.5, c2));
    float mottle = 0.72 + 0.3 * valueNoise2(uv * 4.3 + 2.0) + 0.3 * valueNoise2(uv * 13.0 + 6.0);
    float grain = 0.86 + 0.28 * valueNoise2(uv * 61.0);
    float tone = (0.86 + 0.28 * hash12(vec2(floor(band), 7.3))) * (top ? 0.92 + 0.08 * seamLine : 0.8 + 0.2 * seamLine) * (1.0 - 0.45 * clamp(crack, 0.0, 1.0)) * mottle * grain;
    return vec2(tone, smoothstep(0.56, 0.74, valueNoise2(uv * 2.3 + 3.0) * 0.7 + valueNoise2(uv * 9.0) * 0.3) * (top ? 0.8 : 0.3));
}
void rockSurface(inout vec3 albedo, inout vec3 n) {
    vec2 side = vec2(dot(vWorld.xy, vec2(-0.6, 0.8)) + dot(vWorld.xy, vec2(0.8, 0.6)) * 0.35, vWorld.z);
    float px = uPxScale * distance(uEye, vWorld), fade = 1.0 - smoothstep(0.03, 0.16, px), up = smoothstep(0.55, 0.8, abs(n.z));
    vec2 face = mix(rockFace(side, false, px), rockFace(vWorld.xy, true, px), up);
    vec3 detail = albedo * face.x;
    detail = mix(detail, detail * vec3(0.85, 0.95, 0.5) + vec3(0.04, 0.05, 0.0), face.y);
    vec3 mean = albedo * 0.88 * mix(vec3(1.0), vec3(0.9, 0.97, 0.75), 0.3 * face.y);
    albedo = mix(mean, detail, fade);
    vec2 q = mix(side, vWorld.xy, up);
    n = normalize(n + (vec3(valueNoise2(q * 9.0 + 1.0), valueNoise2(q * 9.0 + 5.0), valueNoise2(q * 9.0 + 9.0)) - 0.5) * 0.5 * fade);
}
// A boulder that is thrown or rolls: weathered granite, its pattern fixed in the stone so that it turns with it. The height of its
// surface (metres) bends the light: lumps, a coarse grain, pits, and cracks that wander round it.
float stoneHash(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}
float stoneNoise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 e = vec2(0.0, 1.0);
    return mix(mix(mix(stoneHash(i), stoneHash(i + e.yxx), f.x), mix(stoneHash(i + e.xyx), stoneHash(i + e.yyx), f.x), f.y),
               mix(mix(stoneHash(i + e.xxy), stoneHash(i + e.yxy), f.x), mix(stoneHash(i + e.xyy), stoneHash(i + e.yyy), f.x), f.y), f.z);
}
float boulderCrack(vec3 p) {
    vec3 w = p + 0.16 * vec3(stoneNoise(p * 5.0), stoneNoise(p * 5.0 + 7.0), stoneNoise(p * 5.0 + 13.0));
    float a = abs(stoneNoise(w * 2.6 + 3.0) - 0.5), b = abs(stoneNoise(w * 4.7 + 19.0) - 0.5);
    return max(1.0 - smoothstep(0.0, 0.035, a), 0.6 * (1.0 - smoothstep(0.0, 0.03, b)) * smoothstep(0.45, 0.6, stoneNoise(p * 2.0 + 41.0)));
}
float boulderHeight(vec3 p) {
    return 0.05 * stoneNoise(p * 5.0 + 2.0) + 0.022 * stoneNoise(p * 13.0 + 5.0) + 0.008 * stoneNoise(p * 37.0)
         - 0.014 * smoothstep(0.62, 0.8, stoneNoise(p * 19.0 + 11.0)) - 0.022 * boulderCrack(p);
}
// stains: how bloody (x) and how muddy (y) it is. Gives how wet the surface shines.
float boulderSurface(out vec3 albedo, inout vec3 n, float tone, vec2 stains) {
    vec3 p = vObj * vScale, px = dFdx(p), py = dFdy(p), wx = dFdx(vWorld), wy = dFdy(vWorld);
    float span = max(length(px), length(py)), fade = 1.0 - smoothstep(0.02, 0.12, span), fine = 1.0 - smoothstep(0.004, 0.02, span);
    float h = boulderHeight(p), crack = boulderCrack(p);
    vec3 r1 = cross(wy, n), r2 = cross(n, wx);
    float det = dot(wx, r1);
    vec3 slope = sign(det) * ((boulderHeight(p + px) - h) * r1 + (boulderHeight(p + py) - h) * r2);
    n = normalize(abs(det) * n - slope * fade + n * 1e-9);
    float broad = stoneNoise(p * 2.3 + 8.0), mid = stoneNoise(p * 9.0 + 1.0), grain = stoneNoise(p * 70.0);
    albedo = mix(vec3(0.36, 0.355, 0.35), vec3(0.56, 0.54, 0.5), 0.6 * broad + 0.4 * mid);
    albedo = mix(albedo, vec3(0.47, 0.39, 0.3), 0.55 * smoothstep(0.55, 0.8, stoneNoise(p * 3.4 + 23.0)));  // rust where water has stood
    albedo *= mix(1.0, 0.72 + 0.56 * grain, fine);                                                            // the crystals
    albedo = mix(albedo, vec3(0.42, 0.45, 0.33), 0.6 * smoothstep(0.62, 0.76, stoneNoise(p * 4.1 + 31.0) * 0.7 + mid * 0.3));  // lichen
    albedo *= (1.0 - 0.6 * crack * fade) * (0.8 + 0.4 * smoothstep(0.02, 0.055, h)) * tone;
    // Mud cakes in the hollows first; blood is smeared over the proud parts, and runs into the cracks.
    float patchy = stoneNoise(p * 3.1 + 53.0) * 0.6 + stoneNoise(p * 11.0 + 3.0) * 0.4, low = 1.0 - smoothstep(0.02, 0.06, h);
    float mud = smoothstep(0.0, 0.12, stains.y * 1.15 - (patchy * 0.85 + 0.15 - 0.2 * low)) * step(0.01, stains.y);
    albedo = mix(albedo, vec3(0.17, 0.115, 0.07) * (0.75 + 0.5 * mid), mud * 0.92);
    float smear = stoneNoise(vec3(p.x * 4.0, p.y * 4.0, p.z * 12.0) + 71.0) * 0.55 + stoneNoise(p * 15.0 + 9.0) * 0.45;
    float blood = smoothstep(0.0, 0.1, stains.x * 1.1 - (smear * 0.95 + 0.08 - 0.15 * crack)) * step(0.01, stains.x);
    albedo = mix(albedo, mix(vec3(0.3, 0.018, 0.012), vec3(0.13, 0.008, 0.008), mid), blood * 0.9);
    return max(blood, mud * 0.35);
}
// A burnt trunk (meshes::charredTrunk, lying along its own x): charcoal split in scales across and along the grain, ash settled on
// what faces up, and brown wood where the fire only licked it.
float charHeight(vec3 m) {
    vec3 w = m + 0.05 * vec3(stoneNoise(m * 7.0), stoneNoise(m * 7.0 + 5.0), stoneNoise(m * 7.0 + 9.0));
    float grain = abs(stoneNoise(vec3(w.x * 3.2, w.yz * 13.0)) - 0.5), across = abs(stoneNoise(vec3(w.x * 11.0, w.yz * 5.0) + 17.0) - 0.5);
    return 0.02 * stoneNoise(vec3(m.x * 4.0, m.yz * 9.0) + 3.0) + 0.005 * stoneNoise(vec3(m.x * 22.0, m.yz * 60.0)) - 0.016 * max(1.0 - smoothstep(0.0, 0.07, grain), 0.8 * (1.0 - smoothstep(0.0, 0.06, across)));
}
float charSurface(out vec3 albedo, inout vec3 n, float tone) {
    vec3 m = vObj * vScale, px = dFdx(m), py = dFdy(m), wx = dFdx(vWorld), wy = dFdy(vWorld);
    float span = max(length(px), length(py)), fade = 1.0 - smoothstep(0.012, 0.08, span), h = charHeight(m);
    vec3 r1 = cross(wy, n), r2 = cross(n, wx), flat0 = n;
    float det = dot(wx, r1);
    n = normalize(abs(det) * n - sign(det) * ((charHeight(m + px) - h) * r1 + (charHeight(m + py) - h) * r2) * fade + n * 1e-9);
    float broad = stoneNoise(vec3(m.x * 1.3, m.yz * 3.0) + 21.0), mid = stoneNoise(vec3(m.x * 6.0, m.yz * 15.0) + 4.0), deep = mix(0.6, smoothstep(-0.006, 0.016, h), fade);
    albedo = mix(vec3(0.030, 0.029, 0.032), vec3(0.105, 0.098, 0.095), mid) * mix(0.35, 1.25, deep);
    albedo = mix(albedo, vec3(0.20, 0.125, 0.07) * mix(0.5, 1.2, deep), 0.75 * smoothstep(0.62, 0.78, broad));
    float ash = smoothstep(0.35, 0.95, flat0.z) * smoothstep(0.42, 0.7, stoneNoise(vec3(m.x * 2.4, m.yz * 5.0) + 33.0) * 0.6 + mid * 0.4);
    albedo = mix(albedo, vec3(0.40, 0.385, 0.365) * mix(0.6, 1.1, deep), ash * 0.8);
    albedo *= tone;
    return (1.0 - ash) * deep * fade;
}
// A roof of tiles (every roof: the houses' shingles, the temple's, the sage's slates): staggered rows with rounded tips
// that shade the row below, each tile its own tone, here and there a mossy one, the weather in broad patches. uv: metres
// along the eave and up the slope; scale: the size of a tile against a house's (0.26 by 0.3 m); px: metres a pixel spans.
// Fades to its mean colour before a pixel spans a row, and tilts the normal a little, for the light.
void roofTiles(inout vec3 albedo, inout vec3 n, vec2 uv, float scale, float px) {
    vec3 base = albedo;
    vec3 R = normalize(vec3(-n.y, n.x, 0.0) + vec3(1e-4, 0.0, 0.0));
    vec3 S = cross(R, n);
    if (S.z < 0.0) S = -S;
    float rowH = 0.3 * scale, tileW = 0.26 * scale;
    float fade = 1.0 - smoothstep(0.08 * rowH, 0.3 * rowH, px);
    float r = uv.y / rowH, row = floor(r);
    vec2 f = vec2(fract(uv.x / tileW + 0.5 * mod(row, 2.0)), fract(r));
    float tip = 0.1 * pow(abs(2.0 * f.x - 1.0), 2.0);  // rounded tips reach lowest in the middle
    bool under = f.y < tip;                              // below the tip: the row beneath, in its shade
    float rr = under ? row - 1.0 : row;
    float cx = floor(uv.x / tileW + 0.5 * mod(rr, 2.0));
    float h = hash12(vec2(cx, rr));
    float tone = 0.78 + 0.4 * h;
    vec3 tile = base * tone;
    tile = mix(tile, tile * vec3(0.7, 0.85, 0.6), smoothstep(0.88, 0.97, hash12(vec2(cx + 7.0, rr + 3.0))) * 0.7);  // a mossy one
    if (under) tile *= 0.55;
    else tile *= 1.0 + 0.2 * (1.0 - smoothstep(0.0, 0.08, f.y - tip));  // the lit edge of the tip
    tile *= 1.0 - 0.45 * (1.0 - smoothstep(0.0, 0.06, min(f.x, 1.0 - f.x))) * (under ? 0.0 : 1.0);  // the joint between tiles
    tile *= 0.94 + 0.1 * valueNoise2(uv * 4.0 / scale + 3.0);
    albedo = mix(base * 0.9, tile, fade);
    vec3 tilt = S * (0.5 - f.y) * 0.4 + R * (f.x - 0.5) * 0.3;
    n = normalize(n + tilt * fade);
    albedo *= 0.92 + 0.12 * valueNoise2(uv * 0.6 / scale + 11.0);  // weathering in broad patches
}
// The house mesh (meshes::house): clay shingles (roofTiles) over fascia and
// bargeboards, a ridge course and a stone chimney; plaster framed in timber
// (posts a bay apart, sill, plate, a rail at each floor, braces) on a stone
// footing, with shuttered windows of leaded panes in the open bays; a plank
// door in a frame with two iron straps and a ring. Everything is laid out in
// metres on the mesh's own axes (vObj, vScale), so it sits the same on every
// house, and each pattern fades to its mean colour before a pixel spans it.
// The pattern also tilts the normal a little, for the light.
void houseSurface(inout vec3 albedo, inout vec3 n) {
    vec3 m = vObj * vScale;
    float px = length(fwidth(m));
    vec3 base = albedo;
    float tint = clamp(base.g / 0.76, 0.6, 1.4);  // the instance's tint (the wall's own green is 0.76)
    if (vObj.z > 1.76 && n.z > 0.5) {  // the chimney's top: its flue, sooted
        albedo = vec3(0.07, 0.065, 0.06);
        return;
    }
    // No two houses alike: each has its own (from its size, which no two share): its tiles' size, the wash on its
    // plaster, the way its frame is filled (braced bays, close studding, or panels over a sill rail), and whether its
    // ground floor is of stone.
    float own = hash12(vScale.xy * 7.31 + vScale.z * 3.17), own2 = hash12(vScale.yx * 5.13 + vScale.z * 9.7);
    if (n.z > 0.25) {
        // Roof: v up the slope from the eave (the eaves are at x = +-1.15, z = 0.9; the ridge x = 0, z = 1.7).
        vec2 uv = vec2(m.y, length(vec2((1.15 - abs(vObj.x)) * vScale.x, (vObj.z - 0.9) * vScale.z)));
        albedo *= 0.86 + 0.28 * own2;
        float pitch = n.z;
        roofTiles(albedo, n, uv, 0.85 + 0.6 * own, px);
        albedo = snowedOn(albedo, snowLying(climateAt(vWorld.xy).r) * 0.85, pitch + 0.2, vWorld.xy);
        albedo *= mix(0.6, 1.0, smoothstep(0.0, 0.09, uv.y));  // the eave course, in the shade of its own overhang
        return;
    }
    if (n.z < -0.05 || abs(vObj.y) > 1.05) {  // the boards under the tiles: the overhang's underside, the bargeboards
        albedo *= woodGrain(length(m.xz), m.y, 1.0 - smoothstep(0.04, 0.25, px));
        return;
    }
    if (vObj.z > 1.02 && abs(vObj.y) < 0.95 && abs(vObj.x) < 0.95) {  // the chimney: small coursed rubble, sooted toward its top
        bool alongY = abs(n.x) > abs(n.y);
        vec2 bevel;
        albedo = coursedStone(base, vec2(alongY ? m.y : m.x, m.z), vec2(0.34, 0.17), vec2(px), bevel);
        albedo *= mix(1.0, 0.62, smoothstep(1.7, 1.9, vObj.z));
        return;
    }
    bool onX = abs(vObj.x) > 0.999;
    float u = onX ? m.y : m.x, v = m.z;
    float W = onX ? vScale.y : vScale.x, H = vScale.z;
    float fade = 1.0 - smoothstep(0.04, 0.25, px);
    if (abs(vObj.x) > 1.001) {
        if (vObj.z >= 0.8) {  // the beam under the eaves
            albedo *= woodGrain(u, v, fade);
            return;
        }
        // The door: planks 14 cm wide, a frame, straps from the hinge side, a ring.
        float halfW = 0.2 * vScale.y, doorH = 0.6 * vScale.z;
        float inset = min(halfW - abs(u), doorH - v);
        float pu = (u + halfW) / 0.14;
        float seam = min(fract(pu), 1.0 - fract(pu)) * 0.14;
        float plank = floor(pu);
        vec3 wood = base * (0.7 + 0.5 * hash12(vec2(plank, 1.3)));
        wood *= 0.78 + 0.34 * valueNoise2(vec2(u * 26.0 + plank * 7.0, v * 2.5));
        wood *= 1.0 - 0.6 * (1.0 - smoothstep(0.005, 0.005 + max(px, 0.008), seam)) * fade;
        wood *= 1.0 + 0.2 * (1.0 - smoothstep(0.012, 0.02, abs(seam - 0.03))) * fade;  // each plank's edge catching the light
        const float frameW = 0.09;
        vec3 framed = base * 1.18 * woodGrain(v, u, fade);
        wood = mix(framed, wood * (0.8 + 0.2 * smoothstep(frameW, frameW + 0.06, inset)), smoothstep(frameW, frameW + max(px, 0.004), inset));
        // Iron: straps at a quarter and three quarters of the height, running two thirds across from the hinges.
        vec3 iron = vec3(0.1, 0.1, 0.11) * (0.8 + 0.4 * valueNoise2(vec2(u * 30.0, v * 30.0)));
        float across = (u + halfW) / (2.0 * halfW);
        float strap = 0.0, rivet = 0.0;
        for (int i = 0; i < 2; ++i) {
            float mid = doorH * (i == 0 ? 0.24 : 0.74);
            float body = 1.0 - smoothstep(0.035 - px, 0.035 + px, abs(v - mid) - 0.0);
            float len = 1.0 - smoothstep(0.7 - px, 0.7 + px, across);
            strap = max(strap, body * len);
            rivet = max(rivet, 1.0 - smoothstep(0.012, 0.012 + px, length(vec2(fract(u / 0.3 + 0.5) - 0.5, (v - mid) / 0.3) * 0.3)));
        }
        vec2 rp = vec2(u - halfW * 0.55, v - doorH * 0.48);
        float ring = 1.0 - smoothstep(0.012, 0.012 + px, abs(length(rp) - 0.05));
        float metal = max(strap * step(frameW, inset), ring);
        albedo = mix(wood, iron, metal * fade);
        albedo = mix(albedo, iron * 2.2, rivet * strap * fade * 0.8);
        albedo = mix(base * 0.85, albedo, fade);
        return;
    }
    // Walls: stone footing, then framed plaster.
    const float foot = 0.45;
    vec3 plaster = base * (own2 < 0.3 ? vec3(1.0, 0.94, 0.8) : own2 < 0.5 ? vec3(1.0, 0.9, 0.86) : own2 < 0.65 ? vec3(0.9, 0.93, 0.95) : vec3(1.04, 1.03, 1.0));
    float style = floor(own * 3.0);
    vec3 timber = vec3(0.27, 0.18, 0.11) * tint;
    vec3 wall;
    if (v < foot) {
        vec2 bevel;
        wall = coursedStone(vec3(0.62, 0.6, 0.55) * tint, vec2(u, v), vec2(0.5, 0.22), vec2(px), bevel);
    } else {
        float nb = max(1.0, floor(W / 0.8 + 0.5));            // bays across (2W / 1.6 m)
        float bayW = 2.0 * W / nb;
        float bay = (u + W) / bayW;
        float bi = floor(bay);
        float fb = bay - bi;
        float postD = abs(bay - floor(bay + 0.5)) * bayW;
        float topPlate = H - 0.1;
        // Floors: one to about 2.5 m of wall, a rail across the posts at each; the braces and the windows are a floor's.
        float floors = max(1.0, floor((topPlate - foot) / 2.5 + 0.35));
        float hh = max(topPlate - foot - 0.14, 0.5) / floors;
        float fl = clamp(floor((v - foot - 0.14) / hh), 0.0, floors - 1.0);
        float z0 = foot + 0.14 + fl * hh;
        float fv = clamp((v - z0) / hh, 0.0, 1.0);
        float diag = abs(fb - (mod(bi + fl, 2.0) < 0.5 ? fv : 1.0 - fv)) * bayW * hh / length(vec2(bayW, hh));
        float braced = step(0.55, hash12(vec2(bi, 5.1 + fl))) * step(v, topPlate) * step(1.2, bayW) * step(style, 0.5);
        float rail = fl > 0.5 ? abs(v - z0) - 0.07 : 1.0;
        if (style > 1.5) rail = min(rail, v < topPlate ? abs(v - z0 - hh * 0.28) - 0.05 : 1.0);            // a sill rail under the windows
        if (style > 0.5 && style < 1.5) postD = min(postD, abs(fract(bay * 3.0 + 0.5) - 0.5) * bayW / 3.0 + 0.02);  // studs between the posts
        float sd = min(min(postD - 0.06, abs(v - (foot + 0.07)) - 0.07), min(min(abs(v - topPlate) - 0.1, rail), braced > 0.5 ? diag - 0.045 : 1.0));
        float tim = 1.0 - smoothstep(-px, px, sd);
        float ao = 0.8 + 0.2 * smoothstep(0.0, 0.1, sd);
        float spot = valueNoise2(vec2(u, v) * 7.0);
        // Lime-wash: each bay its own tone, patches where it has worn through to the lath, rain streaks, and a fine speckle.
        float bayTone = 0.88 + 0.2 * hash12(vec2(bi, floor(v / 1.1) + 9.0));
        float worn = smoothstep(0.58, 0.72, valueNoise2(vec2(u, v) * 1.7 + 21.0)) * 0.3;
        float speck = 0.95 + 0.1 * hash12(floor(vec2(u, v) * 90.0)) * fade;
        vec3 pl = plaster * ao * bayTone * speck * (0.86 + 0.2 * spot) * (0.84 + 0.2 * valueNoise2(vec2(u * 1.3, v * 0.3) + 5.0));
        pl = mix(pl, pl * vec3(0.72, 0.66, 0.56), worn);
        pl *= mix(0.82, 1.0, smoothstep(foot, foot + 0.9, v));                     // splashed at the foot
        pl *= mix(0.62, 1.0, 1.0 - smoothstep(topPlate - 0.9, topPlate + 0.1, v) * (onX ? 1.0 : 0.45));  // in the shade of the eaves (less so on a gable)
        bool vertical = postD - 0.06 < min(abs(v - (foot + 0.07)) - 0.07, abs(v - topPlate) - 0.1);
        vec3 tm = timber * (vertical ? woodGrain(v, u, fade) : woodGrain(u, v, fade));
        wall = mix(pl, tm, tim);
        wall = mix(mix(plaster, timber, 0.16) * 0.88, wall, fade);
        if (own2 > 0.72 && floors > 1.5 && fl < 0.5 && v < z0 + hh - 0.07) {  // a ground floor of rubble stone under the frame
            vec2 bevel;
            wall = coursedStone(vec3(0.6, 0.58, 0.53) * tint, vec2(u, v), vec2(0.42, 0.2), vec2(px), bevel) * mix(0.75, 1.0, smoothstep(foot, foot + 0.9, v));
        }
        // A window in the bays that carry no brace (and not over the door): a timber frame round small leaded panes,
        // dark within, a mullion and a transom, and a shutter folded back on the wall to one side. It outlasts the
        // framing as the camera rises (a dark opening reads from much further than a post).
        vec2 wc = vec2((bi + 0.5) * bayW - W, z0 + hh * 0.56);
        vec2 wh = vec2(min(0.3, bayW * 0.26), min(0.4, hh * 0.24));
        bool overDoor = onX && vObj.x > 0.0 && fl < 0.5 && abs(wc.x) < 0.2 * vScale.y + wh.x + 0.25;
        if (braced < 0.5 && v < topPlate && !overDoor && bayW > 0.9 && hash12(vec2(bi + 3.0, fl + (onX ? 11.0 : 4.0))) > 0.3) {
            vec2 d = abs(vec2(u, v) - wc) - wh;
            float wsd = max(d.x, d.y);
            float far = 1.0 - smoothstep(0.12, 0.45, px);
            // The glass stands back in the wall (kDeep): what the eye sees through the frame is where its line of
            // sight meets that plane, and where that falls outside the opening it sees the reveal instead: the sill
            // from above, a jamb from the side. So the window has depth from any angle, with no geometry.
            const float kDeep = 0.14;
            vec3 across = normalize(cross(vec3(0.0, 0.0, 1.0), n) + vec3(1e-5, 0.0, 0.0));
            float handed = dot(across, dFdx(vWorld)) * dFdx(u) + dot(across, dFdy(vWorld)) * dFdy(u) < 0.0 ? -1.0 : 1.0;
            vec3 eye = normalize(uEye - vWorld);
            vec2 q = vec2(u, v) - vec2(dot(eye, across) * handed, eye.z) * (kDeep / max(dot(eye, n), 0.25)) * fade;
            vec2 dq = abs(q - wc) - (wh - 0.05);
            float bars = min(abs(q.x - wc.x), abs(q.y - wc.y - wh.y * 0.3));
            vec2 pane = vec2(q.x + q.y, q.x - q.y) / 0.11;  // the leads, a lattice on the slant
            float lead = min(min(fract(pane.x), 1.0 - fract(pane.x)), min(fract(pane.y), 1.0 - fract(pane.y))) * 0.11;
            vec3 glass = vec3(0.1, 0.115, 0.13) * (0.75 + 0.6 * hash12(floor(pane) + bi));
            glass = mix(vec3(0.05), glass, mix(1.0, smoothstep(0.006, 0.006 + px, lead), fade));
            glass = mix(timber * 0.9, glass, mix(1.0, smoothstep(0.022, 0.022 + px, bars), fade));
            glass *= mix(0.55, 1.0, smoothstep(0.0, 0.2, wc.y + wh.y - 0.05 - q.y));  // darker under its head
            vec3 reveal = plaster * (dq.y > dq.x ? (q.y < wc.y ? 0.95 : 0.35) : 0.55);
            glass = mix(glass, reveal, smoothstep(-px, px, max(dq.x, dq.y)));
            vec3 frame = timber * 1.15 * woodGrain(v, u, fade);
            vec3 win = mix(frame, glass, 1.0 - smoothstep(-px, px, wsd + 0.05));
            wall = mix(wall, win, (1.0 - smoothstep(-px, px, wsd)) * far);
            // The shutter: boards, hung outside the frame on the side away from the nearer post.
            float su = (u - wc.x) * (fb < 0.5 ? 1.0 : -1.0) - wh.x;
            float inS = (1.0 - smoothstep(-px, px, max(max(-su + 0.02, su - wh.x * 0.9), abs(v - wc.y) - wh.y))) * step(1.5, bayW);
            vec3 board = timber * 1.25 * (0.8 + 0.3 * hash12(vec2(floor(su / 0.1), bi))) * woodGrain(v, u, fade);
            wall = mix(wall, board, inS * far);
        }
    }
    albedo = wall;
}
// A flag's face: the owner's colour with a hem, and a cross pattee in white
// (or deep red on a pale field), smoothed over a pixel and blended into the
// field when it shrinks to a few pixels.
// The Dark Lich's, on black cloth (factions.h bannerColor): a black sun in bone white, its eight rays bent inward like teeth.
vec3 blackSun(vec3 field, vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(1.54, 1.0);
    float r = length(p), px = max(fwidth(p.x), fwidth(p.y));
    float ring = 1.0 - smoothstep(-px, px, abs(r - 0.150) - 0.020);
    float up = clamp((r - 0.18) / 0.27, 0.0, 1.0);
    float a = atan(p.y, p.x) + 0.85 * up * up;  // (each hooks round as it goes out)
    float sector = abs(mod(a, 0.7853982) - 0.3926991) * r;
    float ray = (1.0 - smoothstep(-px, px, sector - 0.052 * (1.0 - up))) * step(0.175, r) * step(r, 0.45);
    vec3 bone = vec3(0.80, 0.76, 0.66) * (0.86 + 0.2 * valueNoise2(uv * 23.0));
    vec3 c = field * (0.7 + 0.6 * valueNoise2(uv * vec2(9.0, 31.0)));
    float tiny = smoothstep(0.04, 0.1, px);
    return mix(mix(c, bone, max(ring, ray)), mix(field, bone, 0.22), tiny);
}
vec3 flagCloth(vec3 field, vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(1.54, 1.0);  // the cloth is about 3:2
    float lum = dot(field, vec3(0.3, 0.55, 0.15));
    if (lum < 0.042) return blackSun(field, uv);
    vec3 device = lum > 0.62 ? vec3(0.62, 0.1, 0.08) : vec3(0.96, 0.94, 0.88);
    const float kArm = 0.36;
    // Each arm narrow at the middle, flaring toward its end.
    vec2 q = abs(p);
    float wx = 0.055 + 0.11 * (q.x / kArm) * (q.x / kArm);
    float wy = 0.055 + 0.11 * (q.y / kArm) * (q.y / kArm);
    float d = min(max(q.y - wx, q.x - kArm), max(q.x - wy, q.y - kArm));
    float px = max(fwidth(p.x), fwidth(p.y));
    float arms = 1.0 - smoothstep(-px, px, d);
    // The hem: a darker band round the edge (not along the pole).
    float edge = min(min(uv.y, 1.0 - uv.y) * 0.66, 1.0 - uv.x);
    float hem = 1.0 - smoothstep(0.03 - px, 0.03 + px, edge);
    vec3 c = mix(field, field * 0.62, hem);
    // Too small to read: the average of field and device instead.
    float tiny = smoothstep(0.04, 0.1, px);
    c = mix(mix(c, device, arms), mix(field, device, 0.2), tiny);
    return c;
}
void main() {
    if (dissolved()) discard;
    vec3 n = normalize(vNormal);
    vec3 albedo = vColor;
    if (vIsCloth > 0.5) {
        // Thin cloth: lit through from either face, its own folds shading it.
        if (dot(n, kSun) < 0.0) n = -n;
        if (!gl_FrontFacing) albedo *= 0.97;
        // (The Darkness's is torn along its fly and its hem.)
        if (dot(albedo, vec3(0.3, 0.55, 0.15)) < 0.042 && min(1.0 - vCloth.x, vCloth.y * 0.66) < 0.15 * valueNoise2(vCloth * vec2(13.0, 17.0)) * valueNoise2(vCloth * vec2(37.0, 29.0) + 4.0) * 2.0) discard;
        albedo = flagCloth(albedo, vCloth);
        float sunC = (0.35 + 0.65 * dot(n, kSun)) * mix(1.0, shadowAt(vWorld, n), 0.6) * cloudShade(vWorld.xy);
        vec3 cc = albedo * (0.42 * kMenLight + 0.62 * kSunlight * sunC);
        oColor = vec4(underwaterApply(throughAir(cc, vWorld, 1.0), vWorld), 1.0);
        return;
    }
    if (uHouse > 0.5) houseSurface(albedo, n);
    if (uRock > 2.5) {
        float sheen = charSurface(albedo, n, vColor.r);
        oColor = sceneryColor(albedo, n, vWorld, false);
        oColor.rgb += sheen * 0.07 * pow(max(dot(n, normalize(kSun + normalize(uEye - vWorld))), 0.0), 14.0) * shadowAt(vWorld, n) * kDay;
        return;
    }
    if (uRock > 1.5) {
        float wet = boulderSurface(albedo, n, vColor.r, vColor.gb);
        if (vColor.r > 1.4) albedo = vec3(1.5, 0.62, 0.28) * (0.5 + 0.5 * vColor.r * stoneNoise(vObj * 6.0));  // (out of the sky, afire)
        oColor = sceneryColor(albedo, n, vWorld, false);
        oColor.rgb += wet * 0.35 * pow(max(dot(n, normalize(kSun + normalize(uEye - vWorld))), 0.0), 40.0) * shadowAt(vWorld, n);
        return;
    }
    if (uRock > 0.5) rockSurface(albedo, n);
    bool cone = vCloth.x < -0.5 && vCloth.x > -1.5, drum = vCloth.x < -1.5;
    if (uMasonry > 2.5) {
        if (uMasonry > 3.5) {
            // (The way the face looks on her own axes, from the face itself: its pieces are flat.)
            vec3 own = vObj * vScale, m = cross(dFdx(own), dFdy(own));
            timberSurface(albedo, n, drum, own, m / max(length(m), 1e-12), vec2(1.0, 0.0));
        }
        else timberSurface(albedo, n, drum, vWorld, n, vAxis);
        if (uGrounded > 0.5 && n.z < 0.7) albedo = footDamp(albedo, vWorld, vObj.z * vScale.z);
        oColor = sceneryColor(albedo, n, vWorld, false);
        return;
    }
    vec2 side = vec2(dot(vWorld.xy, normalize(vec2(-n.y, n.x) + vec2(1e-4, 0.0))), vWorld.z);
    if (uMasonry > 0.5 && cone) {
        // A tower's cone, a turret's cap: tiles, in its holder's colour.
        vec2 uv = vec2(side.x, vWorld.z / max(length(n.xy), 0.2));
        float pitch = n.z;
        roofTiles(albedo, n, uv, 1.4, max(fwidth(uv.x), fwidth(uv.y)));
        albedo = snowedOn(albedo, snowLying(climateAt(vWorld.xy).r) * 0.7, pitch + 0.25, vWorld.xy);
    } else if (uMasonry > 0.5 && drum) {
        // A column's shaft: drums a pace high, a hair's joint between, each its own tone; the weather down its flutes.
        float r = vWorld.z / 1.15, px = fwidth(vWorld.z) / 1.15;
        float seam = min(fract(r), 1.0 - fract(r));
        albedo *= (0.9 + 0.16 * hash12(vec2(floor(r), 4.0))) * (1.0 - 0.4 * (1.0 - smoothstep(0.012, 0.012 + px, seam)) * (1.0 - smoothstep(0.1, 0.4, px)));
        albedo *= 0.88 + 0.2 * valueNoise2(vec2(side.x * 2.0, vWorld.z * 0.1));
        albedo = mix(albedo, albedo * vec3(0.78, 0.86, 0.62), smoothstep(0.62, 0.8, valueNoise2(vWorld.xz * 0.35 + 7.0)) * 0.4);
    } else if (uMasonry > 0.5 && abs(vColor.r - vColor.b) < 0.14) {  // stone, not timber
        // Courses of dressed blocks, staggered row by row, each its own tone;
        // mortar lines fade out before they shimmer; rain streaks and lichen.
        // Faces looking up (a walk, a landing, a stair's treads) are paved in
        // courses along the piece's own length, set by world position: one
        // pattern unbroken across every piece laid along a line.
        bool top = abs(n.z) > 0.7;
        vec3 along = top ? vec3(vAxis, 0.0) : vec3(normalize(vec2(-n.y, n.x) + vec2(1e-4, 0.0)), 0.0);
        vec3 up = top ? vec3(-vAxis.y, vAxis.x, 0.0) : vec3(0.0, 0.0, 1.0);
        vec2 uv = top ? vec2(dot(vWorld.xy, vAxis), dot(vWorld.xy, vec2(-vAxis.y, vAxis.x))) : side;
        vec2 bevel;
        // (a great building's stones are larger than a curtain wall's)
        albedo = coursedStone(albedo, uv, uMasonry > 1.5 ? vec2(1.5, 0.6) : vec2(0.95, 0.45), fwidth(uv), bevel);
        n = normalize(n + (along * bevel.x + up * bevel.y) * 0.32);
        // Streaks running down the faces; on the paving, wear in patches (not
        // stripes, which would band a stair across).
        albedo *= 0.9 + 0.14 * valueNoise2(top ? uv * 0.45 : vec2(uv.x * 0.8, uv.y * 0.07));
        float lichen = smoothstep(0.62, 0.8, valueNoise2(uv * 0.35 + 7.0)) * (top ? 0.3 : 0.55);
        albedo = mix(albedo, albedo * vec3(0.78, 0.86, 0.62), lichen);
        // No two stretches of a long wall alike: the stone's colour drifts, warmer here and greyer there, in reaches
        // of twenty paces and more.
        float reach = valueNoise2(uv * vec2(0.031, 0.05) + 13.0);
        albedo *= mix(vec3(0.96, 0.97, 0.99), vec3(1.07, 1.05, 1.0), reach) * (0.96 + 0.1 * valueNoise2(uv * 0.11 + 3.0));
        if (top) {
            // Paving that has been walked on for three hundred years: trodden earth in drifts over the flags, darker
            // where the damp sits, each flag a little its own colour.
            float drift = smoothstep(0.45, 0.75, valueNoise2(uv * 0.16 + 3.0) * 0.6 + valueNoise2(uv * 0.7 + 9.0) * 0.4);
            albedo = mix(albedo, vec3(0.37, 0.31, 0.23) * (0.85 + 0.3 * valueNoise2(uv * 2.3)), drift * 0.5);
            albedo *= 0.86 + 0.2 * valueNoise2(uv * 0.09 + 21.0);
        } else if (uGrounded > 0.5) {
            // Under whatever stands out from the head of a wall (a parapet, its crenels, a sill): the rain's dark
            // runs, strongest at the top and each its own length.
            float below = max((1.0 - vObj.z) * vScale.z, 0.0);
            float run = smoothstep(0.5, 0.78, valueNoise2(vec2(uv.x * 1.6, 2.0))) * (0.5 + 0.5 * valueNoise2(vec2(uv.x * 9.0, uv.y * 0.3)));
            albedo *= 1.0 - 0.24 * run * exp(-below * (0.25 + 0.5 * valueNoise2(vec2(uv.x * 1.6, 9.0))));
        }
    } else if (uMasonry > 1.5 && vColor.g < 0.6) {  // (not what shines of itself: a lit window, gilt, canvas)
        if (vColor.r > vColor.b && vColor.r < 0.56) {
            // Woodwork: boards a hand wide along the grain (upright on a door, along the longer way of a board lying
            // flat), a dark seam between them.
            bool flat_ = abs(n.z) > 0.7;
            vec2 w = flat_ ? vec2(dot(vWorld.xy, vAxis), dot(vWorld.xy, vec2(-vAxis.y, vAxis.x))).yx : side;
            float px = max(fwidth(w.x), fwidth(w.y)), fade = 1.0 - smoothstep(0.04, 0.25, px);
            float plank = w.x / 0.22, seam = min(fract(plank), 1.0 - fract(plank)) * 0.22;
            albedo *= (0.82 + 0.3 * hash12(vec2(floor(plank), 2.0))) * woodGrain(w.y, w.x, fade);
            albedo *= 1.0 - 0.5 * (1.0 - smoothstep(0.004, 0.004 + max(px, 0.006), seam)) * fade;
        } else if (n.z > 0.25) {
            // A building's roof: tiles half as large again as a house's, in metres along the eave and up the slope.
            vec2 uv = vec2(side.x, vWorld.z / max(length(n.xy), 0.2));
            roofTiles(albedo, n, uv, 1.5, max(fwidth(uv.x), fwidth(uv.y)));
        }
    }
    if (uGrounded > 0.5 && n.z < 0.7) albedo = footDamp(albedo, vWorld, vObj.z * vScale.z);
    oColor = sceneryColor(albedo, n, vWorld, uLod > 1.5 || uHouse > 0.5 || uMasonry > 0.5);
    if (uGrounded > 0.5 || uHouse > 0.5) {
        float k = 0.0;
        for (int i = 0; i < 3; ++i) {
            vec2 off = abs(vWorld.xy - uGlow[i].xy) - uGlow[i].zw;
            if (uGlowK[i] > 0.0 && max(off.x, off.y) < 0.0) k = max(k, uGlowK[i]);
        }
        oColor.rgb = oColor.rgb * (1.0 + 0.9 * k) + vec3(0.52, 0.33, 0.09) * k * (0.45 + 0.55 * clamp(n.z, 0.0, 1.0));
    }
}
)";

// ---------------------------------------------------------------- models
// Instanced textured meshes made by tools/models (renderer_models.cpp): the
// ruin. Per vertex: position, normal, uv (v down the image). Per instance,
// as the meshes': position, rotation quaternion, scale, tint. Lit as the
// meshes are: sun and its shadows, cloud shadows, the river, haze and fog.
inline const char* kModelVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 iPos;
layout(location = 4) in vec4 iQuat;
layout(location = 5) in vec3 iScale;
layout(location = 6) in vec3 iTint;
out vec3 vNormal;
out vec3 vWorld;
out vec2 vUv;
out vec3 vTint;
flat out float vFoot;  // the height of the ground it stands on
vec3 rotate(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
void main() {
    if (iScale.x <= 0.0) { gl_Position = kCulled; return; }
    vFoot = iPos.z - (iScale.x < 2.0 ? 1.1 : 0.0);  // (a fallen stone, not a whole ruin: clear of the damp that climbs a wall)
    vec3 world = iPos + rotate(iQuat, aPos * iScale);
    vNormal = rotate(iQuat, aNormal / iScale);
    vUv = aUv;
    vTint = iTint;
    vWorld = world;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kModelFs = R"(
in vec3 vNormal;
in vec3 vWorld;
in vec2 vUv;
in vec3 vTint;
flat in float vFoot;
out vec4 oColor;
uniform sampler2D uAlbedo;
float hash13(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}
float stoneNoise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 e = vec2(0.0, 1.0);
    return mix(mix(mix(hash13(i), hash13(i + e.yxx), f.x), mix(hash13(i + e.xyx), hash13(i + e.yyx), f.x), f.y),
               mix(mix(hash13(i + e.xxy), hash13(i + e.yxy), f.x), mix(hash13(i + e.xyy), hash13(i + e.yyy), f.x), f.y), f.z);
}
// A ruin's old stone. Its picture is soft and even: its joints and flutes are cut deeper (what is darker than its
// surroundings, darker yet, and the light leaned into it), then the grain, pits and cracks no picture is fine enough
// for, laid through the stone in world metres; soot-dark rain down its faces, pale lichen, and moss on whatever faces up.
// own: 0 to 1, this ruin's. Fades to its mean before a pixel covers the grain.
void oldStone(inout vec3 albedo, inout vec3 n, float own) {
    float px = uPxScale * distance(uEye, vWorld), near = 1.0 - smoothstep(0.02, 0.10, px), mid = 1.0 - smoothstep(0.12, 0.5, px);
    vec3 p = vWorld - vec3(0.0, 0.0, vFoot);
    const vec3 kLuma = vec3(0.3, 0.6, 0.1);
    float here = dot(albedo, kLuma), about = dot(texture(uAlbedo, vUv, 4.5).rgb, kLuma);
    float cut = clamp(here / max(about, 0.05), 0.45, 1.5);
    // Its painted leaves are a brighter green than anything that grows on this land.
    float leaf = smoothstep(0.02, 0.14, albedo.g - max(albedo.r, albedo.b));
    albedo = mix(mix(vec3(here), albedo, 0.6) * mix(1.0, cut, 0.75), albedo * vec3(0.72, 0.62, 0.6), leaf);
    float tone = 0.80 + 0.40 * stoneNoise(p * 0.55 + own * 40.0);
    float grainAt = 0.0;
    if (mid > 0.0) {
        float c1 = abs(stoneNoise(p * 0.9 + 11.0) + 0.35 * stoneNoise(p * 4.0) - 0.675), c2 = abs(stoneNoise(p * 2.3 + 29.0) + 0.3 * stoneNoise(p * 7.0 + 3.0) - 0.65);
        float crack = (1.0 - smoothstep(0.0, 0.012 + px * 0.6, c1)) * 0.65 + 0.3 * (1.0 - smoothstep(0.0, 0.02 + px, c2)) * near;
        tone *= 1.0 - 0.5 * min(crack, 1.0) * mid * (1.0 - leaf);
        tone *= 0.90 + 0.20 * stoneNoise(p * 5.0 + 7.0);
        if (near > 0.0) {
            grainAt = stoneNoise(p * 34.0);
            float pit = smoothstep(0.66, 0.82, stoneNoise(p * 13.0 + 5.0));
            tone *= mix(1.0, (0.86 + 0.28 * grainAt) * (1.0 - 0.28 * pit), near);
        }
    }
    albedo *= tone;
    float steep = 1.0 - smoothstep(0.35, 0.75, abs(n.z));
    float run = smoothstep(0.42, 0.75, stoneNoise(vec3(p.xy * 1.7, p.z * 0.16)));
    albedo *= 1.0 - 0.42 * run * steep;
    float lichen = smoothstep(0.60, 0.72, stoneNoise(p * 1.9 + 50.0) * 0.72 + stoneNoise(p * 8.0) * 0.28);
    albedo = mix(albedo, vec3(0.50, 0.49, 0.36) * (0.75 + 0.4 * stoneNoise(p * 11.0)), lichen * 0.45 * (1.0 - leaf));
    // The light leans into the joints, and catches the grain. (The picture's slope over the screen, carried to the surface.)
    vec3 dx = dFdx(vWorld), dy = dFdy(vWorld), r1 = cross(dy, n), r2 = cross(n, dx);
    float det = dot(dx, r1);
    vec3 slope = sign(det) * (dFdx(here) * r1 + dFdy(here) * r2) / max(abs(det), 1e-7);
    n = normalize(n - clamp(slope * 0.10, vec3(-0.6), vec3(0.6)) * mid * (1.0 - leaf));
    if (near > 0.0) n = normalize(n + (vec3(grainAt, stoneNoise(p * 12.0 + 31.0), stoneNoise(p * 12.0 + 67.0)) - 0.5) * 0.42 * near);
    // Moss lies on what faces up and in the shade of the north, more of it on one ruin than another, least where it is dry.
    vec4 climate = climateAt(vWorld.xy);
    float bed = stoneNoise(p * 1.15 + own * 17.0) * 0.65 + stoneNoise(p * 6.0 + 2.0) * 0.35;
    float want = mix(0.68, 0.42, own) + 0.18 * climate.b - 0.10 * max(-dot(n.xy, normalize(kSun.xy)), 0.0);
    float moss = smoothstep(want, want + 0.10, bed) * smoothstep(0.05, 0.75, n.z + 0.35 * (1.0 - smoothstep(0.3, 2.2, p.z)));
    albedo = mix(albedo, mix(vec3(0.115, 0.145, 0.055), vec3(0.21, 0.225, 0.085), stoneNoise(p * 9.0)) * (0.8 + 0.4 * stoneNoise(p * 27.0)), moss * 0.88);
}
void main() {
    // The dark in a tomb's doorway (the tint's red 5; its green, how the glow of what is in there stands).
    if (vTint.r > 4.5) {
        float high = vWorld.z - vFoot - 2.6;
        float lick = valueNoise2(vec2(vWorld.x + vWorld.y, high * 0.8 - uTime * 1.7) * 1.6);
        float glow = vTint.g * exp(-max(high, 0.0) * 0.42) * (0.55 + 0.75 * lick);
        oColor = vec4(throughAir(vec3(0.012, 0.010, 0.012) * kDay + vec3(1.35, 0.30, 0.05) * glow, vWorld, 1.0), 1.0);
        return;
    }
    vec3 n = normalize(vNormal);
    // (The picture's own word, in its alpha: a half, it shines (a well of life); three quarters, it goes with whoever takes it.
    // The tint's red 3: a place of the wild, painted with its own moss and damp; 4: what was there is gone, or it is dry.)
    vec4 pic = texture(uAlbedo, vUv);
    bool wild = vTint.r > 2.5, spent = vTint.r > 3.5;
    if (spent && abs(pic.a - 0.75) < 0.12) discard;
    vec3 albedo = pic.rgb;
    if (!wild) oldStone(albedo, n, fract((vTint.r + vTint.g * 3.0 + vTint.b * 7.0) * 41.0));
    albedo *= vec3(wild ? 1.0 : vTint.r, vTint.gb);
    float shining = spent ? 0.0 : 1.0 - smoothstep(0.08, 0.16, abs(pic.a - 0.5));
    // The castles' weather on it: damp and moss where it meets the ground (footDamp, as kMeshFs).
    if (n.z < 0.7 && !wild) albedo = footDamp(albedo, vWorld, vWorld.z - vFoot);
    albedo = snowedOn(albedo, snowLying(climateAt(vWorld.xy).r), n.z, vWorld.xy);
    float sun = max(dot(n, kSun), 0.0) * shadowAt(vWorld, n) * cloudShade(vWorld.xy);
    vec3 light = lightOf(0.24 + 0.12 * n.z + 0.10 * max(-dot(n, kSun), 0.0), 0.8 * sun) * (1.0 - 0.18 * kWet);
    vec3 c = albedo * (light + fireGlow(vWorld, n));
    c += shining * mix(vec3(0.30, 0.62, 0.42), vec3(0.75, 0.95, 0.62), valueNoise2(vWorld.xy * 2.7 + vec2(uTime * 0.35, -uTime * 0.22))) * (0.75 + 0.15 * sin(uTime * 1.3));
    // Under the battlefield's river (the rest of the continent has no water level).
    vec2 cell = vWorld.xy / uCellSize;
    bool onField = all(greaterThanEqual(cell, vec2(0.0))) && all(lessThanEqual(cell, vec2(uCells)));
    if (onField && vWorld.z < uWater) c = mix(c, vec3(0.1, 0.25, 0.32) * kDay, clamp((uWater - vWorld.z) * 0.6, 0.0, 0.8));
    oColor = vec4(underwaterApply(throughAir(c, vWorld, 1.0), vWorld), 1.0);
}
)";

// ---------------------------------------------------------------- ground cover
// Grass tufts, flowers, pebbles, twigs and ferns on a grid that follows the
// camera (snapped to the ground so nothing swims). No per-frame CPU work:
// gl_InstanceID picks the grid cell, hashes pick place, size and spin.
// uCover: spacing (m), grid size, seed, kind (0 grass 1 flowers 2 pebbles 3 twigs 4 ferns).
inline const char* kCoverVs = ILLYRIA_WATER_ABOUT R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in vec2 aUv;  // in the leaf atlas (foliage.h); below zero: its colour alone
uniform vec4 uCover;               // spacing, instances a side, seed, kind
uniform sampler2D uGround;
uniform sampler2D uRoad;
uniform sampler2D uCanopy;
uniform sampler2D uBurn;  // the fire's map (burnWarp)
uniform float uBurnOn;    // 0: nothing has burnt yet (the map is not read)
out vec3 vColor;
out vec3 vWorld;
out vec3 vLean;  // the way it faces, for the light: near enough up
out vec2 vUv;
out float vFoot;  // how high up the plant (m)
out float vDeep;  // how deep in the thicket it stands: 1 at the root, 0 at the top of the plants about it
uniform vec4 uHole;  // the battlefield: the close-up land's cover stops at its edge
uniform vec4 uRuin;  // the ruin nearest the camera: its platform's middle and half extents (m; no width: none)
uniform vec4 uGraves[24];   // the graves nearest: middle, and the way each lies (nothing but its own heather grows on one)
uniform vec4 uGravesAll;    // a circle about them all, and how many there are
int coverGround(vec2 xy) {
    return int(texelFetch(uGround, texCell(floor(xy / uCellSize), uCells - 1.0), 0).r * 16.0 + 0.5);
}
void main() {
    float spacing = uCover.x;
    int n = int(uCover.y);
    float kind = uCover.w;
    vec2 cf = vec2(ivec2(gl_InstanceID % n, gl_InstanceID / n) + ivec2(floor(uFocus / spacing)) - n / 2);
    float h1 = hash12(cf * 1.13 + uCover.z), h2 = hash12(cf * 0.71 + uCover.z + 3.3);
    float h3 = hash12(cf + uCover.z * 1.7 + 9.1), h4 = hash12(cf * 1.9 + uCover.z + 5.2);
    vec2 xy = (cf + vec2(h1, h2)) * spacing;
    float size = uCells * uCellSize;
    float radius = float(n) * spacing * 0.5;
    // Fades out at the grid's edge, and as the camera rises (by then the
    // painted ground carries the look).
    float fade = (1.0 - smoothstep(radius * 0.55, radius * 0.95, distance(xy, uFocus))) * (1.0 - smoothstep(55.0, 110.0, uCamDist));
    bool outside = uWrap > 0.5 ? (all(greaterThan(xy, uHole.xy + 1.0)) && all(lessThan(xy, uHole.zw - 1.0))) || h1 >= detailWeight(xy)
                               : xy.x < 1.0 || xy.y < 1.0 || xy.x > size - 1.0 || xy.y > size - 1.0;
    if (fade <= 0.0 || outside) { gl_Position = kCulled; return; }
    {   // Off the screen (the grid reaches all round the target, the screen shows part of it): the cheap test first, before the noise
        // below, which every vertex of every instance would otherwise pay. A plant is two metres at most, in the margin.
        vec4 cp = uViewProj * vec4(xy, groundZ(xy), 1.0);
        vec2 margin = 2.0 * vec2(length(vec3(uViewProj[0][0], uViewProj[1][0], uViewProj[2][0])), length(vec3(uViewProj[0][1], uViewProj[1][1], uViewProj[2][1])));
        if (cp.w < -2.0 || abs(cp.x) > cp.w + margin.x || abs(cp.y) > cp.w + margin.y) { gl_Position = kCulled; return; }
    }
    int g = coverGround(xy);
    float canopy = texture(uCanopy, xy / size).r;
    vec2 road = texture(uRoad, xy / size).rg;
    float onRoad = road.g > 0.3 && road.r * 16.0 < road.g * 8.0 + 0.5 ? 1.0 : 0.0;
    // Same patches the ground shader paints, so tufts avoid the bare soil.
    float soil = smoothstep(0.7, 0.84, valueNoise2(xy * 0.085 + 41.0) * 0.6 + valueNoise2(xy * 0.5 + 5.0) * 0.4);
    float lush = valueNoise2(xy * 0.045 + 3.1) * 0.65 + valueNoise2(xy * 0.13 + 8.7) * 0.35;
    bool sand = g == 9;
    bool plains = g == 0, forest = g == 2, swamp = g == 3, rock = g == 6, wet = g == 4 || g == 5;
    float density = 0.0;
    if (kind < 0.5) density = plains ? 0.95 * (1.0 - soil) * (1.0 - canopy * 0.75) : forest ? 0.2 : swamp ? 0.9 * smoothstep(0.32, 0.6, lush) * (1.0 - smoothstep(0.55, 0.68, valueNoise2(xy * 0.5 + 20.0))) : rock ? 0.12 : 0.0;  // (sedge: in beds, clear of the puddles)
    else if (kind < 1.5) density = plains ? smoothstep(0.45, 0.85, lush) * (1.0 - soil) * (1.0 - canopy) * 0.8 : 0.0;
    else if (kind < 2.5) density = wet ? 0.0 : plains ? 0.25 + soil * 0.6 : rock ? 0.9 : 0.3;
    else if (kind < 3.5) density = forest ? 0.8 : plains ? canopy * 0.9 + 0.05 : 0.0;
    else density = forest ? 0.65 * (0.4 + canopy) : plains ? canopy * 0.5 : swamp ? 0.3 : 0.0;
    // What a beach has on it: shingle and driftwood, the most of both where the tide leaves them; a wisp of marram further up.
    float level = sand && kind > 1.5 && kind < 3.5 || wet ? waterAbout(floor(xy / uCellSize + 0.5)) : -1.0e6;
    if (wet) {  // (a cell of the bed's own ground that stands out of the water: a bank, and turf grows on it)
        if (groundZ(xy) < level + 0.35) { gl_Position = kCulled; return; }
        wet = false, sand = seaWeight(level) > 0.5, plains = !sand;
        if (kind < 0.5) density = 0.7;
    }
    if (uRuin.z > 0.0 && kind < 1.5) {  // (its sour ground: a stalk here and there)
        vec2 q = abs(xy - uRuin.xy) - uRuin.zw;
        float d = length(max(q, 0.0));
        if (d < 8.0) density *= 1.0 - 0.9 * ruinBare(xy, d, 5.5);
    }
    if (uGravesAll.w > 0.0 && distance(xy, uGravesAll.xy) < uGravesAll.z)
        for (int i = 0; i < int(uGravesAll.w); ++i) {
            vec2 off = xy - uGraves[i].xy;
            vec2 q = vec2(dot(off, uGraves[i].zw), dot(off, vec2(-uGraves[i].w, uGraves[i].z))) / vec2(1.45, 0.95);
            if (dot(q, q) < 1.0) { gl_Position = kCulled; return; }
        }
    float strand = step(-1000.0, level);
    if (sand) density = kind < 0.5 ? 0.5 * smoothstep(0.60, 0.78, valueNoise2(xy * 0.12 + 77.0) * 0.6 + valueNoise2(xy * 0.7 + 6.0) * 0.4) : kind < 1.5 ? 0.0 : kind < 2.5 ? 0.12 + 0.6 * strand * smoothstep(0.4, 0.7, valueNoise2(xy * 0.23 + 21.0)) : kind < 3.5 ? 0.03 + 0.30 * strand : 0.0;
    density *= 1.0 - onRoad * (kind < 2.5 && kind > 1.5 ? 0.0 : 0.95);
    // The meadow's drifts of flowers (moorland's), thick with them; none in the snow, few in the drought.
    vec4 climate = climateAt(xy);
    float winter = snowLying(climate.r);
    if (kind > 0.5 && kind < 1.5) density = min(density * 0.55 + (plains ? smoothstep(0.58, 0.75, valueNoise2(xy * 0.026 + 47.0)) * (1.0 - soil) * (1.0 - canopy) : 0.0), 1.0) * (1.0 - climate.b * 0.7) * (1.0 - smoothstep(0.1, 0.4, winter));
    if (kind < 0.5 || kind > 1.5) density *= 1.0 - 0.72 * smoothstep(0.25, 0.8, winter);
    density *= min(fade * 1.8, 1.0);  // thinning toward the edge of the grid, not ending there
    if (wet || h3 >= density) { gl_Position = kCulled; return; }
    if (kind < 1.5 && (plains || sand) && strand < 0.5) {  // (asked only of what is drawn: the corners of its cell)
        for (int k = 0; k < 4; ++k) level = max(level, texelFetch(uWaterTex, texCell(floor(xy / uCellSize) + vec2(k & 1, k >> 1), uCells), 0).r);
        strand = step(-1000.0, level);
    }
    // Where a fire has passed the plants are gone: the flowers all, the grass and the ferns but for a black stub here
    // and there; twigs lie charred and the pebbles are sooty. At its fringe they are singed dry.
    vec4 fire = uWrap > 0.5 || uBurnOn < 0.5 ? vec4(0.0) : textureLod(uBurn, burnWarp(xy) / size, 0.0);
    float burnt = max(max(fire.r, smoothstep(0.02, 0.16, fire.g)), fire.a);
    bool charred = burnt > 0.42;
    if (charred && (kind < 1.5 || kind > 3.5) && (kind > 0.5 && kind < 1.5 || h2 > 0.3)) { gl_Position = kCulled; return; }
    float scale = (0.55 + 0.9 * h4 * h2 + 0.25 * h4) * (0.35 + 0.65 * fade);
    if (charred && (kind < 0.5 || kind > 3.5)) scale *= 0.4;
    if (sand && kind > 2.5) scale *= 1.0 + 1.3 * h1 * h1 * h1;  // (a branch among the twigs)
    if (kind < 0.5 && swamp) scale *= 1.8;  // sedge
    else if (kind < 0.5 && strand > 0.5 && valueNoise2(xy * 0.11 + 83.0) > 0.52) scale *= 2.1;  // rushes in beds along a bank
    // Grass is not mown: it stands long in clumps and reaches, and longer still where it has dried on the stalk.
    else if (kind < 0.5) scale *= 1.05 + (1.1 + 0.5 * climate.b) * smoothstep(0.52, 0.82, valueNoise2(xy * 0.23 + 61.0) * 0.6 + valueNoise2(xy * 0.05 + 29.0) * 0.4);
    if (kind < 1.5 && strand > 0.5) {  // (none in the wash)
        if (groundZ(xy) < level + 0.35) { gl_Position = kCulled; return; }
    }
    float a = h4 * 6.2831853 + h1 * 3.0;
    vec2 cs = vec2(cos(a), sin(a));
    vec3 local = aPos * scale;
    local.xy = vec2(cs.x * local.x - cs.y * local.y, cs.y * local.x + cs.x * local.y);
    // Wind through the grass.
    float sway = sin(uTime * 2.1 + xy.x * 0.45 + xy.y * 0.3) * 0.5 + sin(uTime * 3.7 + xy.y * 0.9) * 0.25;
    local.xy += vec2(0.8, 0.5) * sway * aPos.z * aPos.z * 1.6;
    // It lies with the slope and is lit as the slope is: a hillside's grass turns from the sun with the hill.
    float z0 = footZ(xy);
    if (uHoled != 0) {  // (nothing grows in a blast's hole, nor on what it threw out, but a torn tuft at the lip)
        float dug = dugZ(xy);
        if (dug < -0.06 || (dug > 0.015 && h2 > 0.25)) { gl_Position = kCulled; return; }
    }
    vec2 grade = clamp(vec2(footZ(xy + vec2(1.5, 0.0)) - z0, footZ(xy + vec2(0.0, 1.5)) - z0) / 1.5, -1.2, 1.2);
    vec3 world = vec3(xy, z0 - 0.01 + dot(grade, local.xy)) + local;
    // Colour: the meadow's own green, drier or lusher; petals per plant.
    vec3 tint = kind < 0.5 ? mix(vec3(0.60, 0.55, 0.25), vec3(0.23, 0.44, 0.13), lush) : vec3(1.0);
    if (kind < 0.5 && (sand || strand > 0.5)) tint = mix(tint, vec3(0.40, 0.44, 0.22), 0.55);
    if (kind < 0.5 && forest) tint = vec3(0.28, 0.38, 0.17);
    if (kind < 0.5 && swamp) tint = mix(vec3(0.42, 0.40, 0.21), vec3(0.27, 0.35, 0.15), lush);
    vec3 col = aColor * tint;
    if (aColor.r > 1.5) {
        float field = valueNoise2(xy * 0.0071 + 70.0);
        float k = hash12(cf + 23.0) < 0.3 ? hash12(cf + 17.0) : field < 0.42 ? 0.5 : field < 0.58 ? 0.2 : 0.8;  // most as their field is (flowerDrift)
        col = k < 0.4 ? vec3(0.95, 0.94, 0.88) : k < 0.7 ? vec3(0.95, 0.8, 0.22) : k < 0.9 ? vec3(0.6, 0.42, 0.85) : vec3(0.85, 0.2, 0.18);
    }
    if (kind < 0.5 || kind > 3.5) {
        float lum = dot(col, vec3(0.30, 0.59, 0.11));
        col = mix(col, vec3(1.40, 0.98, 0.42) * lum, climate.g * 0.6);
        col = mix(col, vec3(1.62, 1.20, 0.58) * (lum + 0.05), climate.b * (kind < 0.5 ? 0.9 : 0.45));
        col = mix(col, vec3(0.86, 0.89, 0.94), winter * 0.55 * smoothstep(0.0, 0.3, aPos.z));  // rimed
    } else if (kind > 1.5 && aNormal.z > 0.3) col = mix(col, vec3(0.86, 0.89, 0.94), winter * 0.7);
    if (sand && kind > 1.5) col = kind < 2.5 ? col * mix(vec3(0.42, 0.42, 0.44), vec3(0.95, 0.88, 0.78), h2 * h2) : mix(col, vec3(0.50, 0.47, 0.41), 0.75);  // (dark shingle and pale, wood bleached grey)
    vColor = col * (0.9 + 0.2 * h2);
    if (kind > 1.5 && kind < 2.5) vColor *= 1.0 - 0.6 * smoothstep(0.2, 0.5, burnt);
    else vColor = mix(mix(vColor, vec3(0.34, 0.25, 0.09), smoothstep(0.08, 0.4, burnt) * 0.85), vec3(0.035, 0.03, 0.028), smoothstep(0.38, 0.46, burnt));
    vWorld = world;
    vLean = vec3(cs.x * aNormal.x - cs.y * aNormal.y, cs.y * aNormal.x + cs.x * aNormal.y, aNormal.z) - vec3(grade, 0.0) * aNormal.z;
    vUv = aUv;
    vFoot = local.z;
    vDeep = kind < 0.5 || kind > 3.5 ? 1.0 - smoothstep(0.0, 0.26 * max(scale, 0.35), local.z) : 0.0;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kCoverFs = R"(
in float vFoot;
in float vDeep;
in vec3 vColor;
in vec3 vWorld;
in vec3 vLean;
in vec2 vUv;
uniform sampler2D uLeaves;
out vec4 oColor;
void main() {
    vec4 t = texture(uLeaves, vUv);
    vec3 own = vColor;
    if (vUv.x >= 0.0) {
        if (t.a < 0.5) discard;
        // No straight foot to a tuft: each blade goes into the ground at its own height, so that on snow, mud or blood,
        // which are not its colour, no cut edge shows.
        if (vFoot < 0.15 && vFoot < 0.15 * valueNoise2(vWorld.xy * 43.0) * (0.4 + 1.2 * valueNoise2(vWorld.xy * 9.0 + 4.0))) discard;
        own *= t.rgb / 0.7;
    }
    float sun = max(mix(kSun.z, dot(normalize(vLean), kSun), 0.6), 0.0) * shadowAt(vWorld, vec3(0.0, 0.0, 1.0)) * cloudShade(vWorld.xy);
    // Down among the stems the sky is shut out, and the sun more; the tips let it through when they stand between it and the eye.
    vec3 look = normalize(vWorld - uEye);
    float against = clamp(0.5 + 0.5 * dot(look, kSun) / max(length(look.xy) * length(kSun.xy), 0.2), 0.0, 1.0);
    sun *= (1.0 - 0.38 * vDeep) * 1.06 * (1.0 + (vUv.x >= 0.0 ? 0.45 * against * against * (1.0 - vDeep) : 0.0));
    vec3 c = own * (lightOf(0.34 * (1.0 - 0.45 * vDeep), 0.95 * min(sun, 0.95)) * (1.0 - 0.2 * kWet) + fireGlow(vWorld, normalize(vLean)) * 1.3);
    oColor = vec4(underwaterApply(throughAir(c, vWorld, 1.0), vWorld), 1.0);
}
)";

// ---------------------------------------------------------------- sky
// A full-screen gradient behind everything: the mood's zenith overhead, the haze
// colour at the horizon (matching the fog), a glow around the sun, clouds, stars at night.
inline const char* kSkyVs = R"(
out vec2 vNdc;
void main() {
    vec2 c = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    vNdc = c;
    gl_Position = vec4(c, 0.9999, 1.0);
}
)";
inline const char* kSkyFs = R"(
in vec2 vNdc;
uniform vec3 uCamFwd;
uniform vec3 uCamUp;
uniform vec2 uProj;  // tan(fov / 2), aspect
out vec4 oColor;
void main() {
    vec3 d = normalize(uCamFwd + uCamRight * vNdc.x * uProj.x * uProj.y + uCamUp * vNdc.y * uProj.x);
    float up = clamp(d.z, 0.0, 1.0);
    // The zenith's colour overhead, the haze's own at the horizon, a wide glow about the sun and its disc (or the moon's).
    vec3 c = mix(kSky, kZenith, pow(up, 0.5));
    float sun = max(dot(d, kSun), 0.0);
    c = mix(c, kGlow, pow(sun, 5.0) * 0.5 * (1.0 - up * 0.6));
    float open = 1.0 - smoothstep(0.7, 1.0, kCloudCover);  // (no disc through an overcast)
    c += kGlow * (pow(sun, 24.0) * 0.22 + pow(sun, 400.0) * 1.6 * (1.0 - kNight)) * open;
    if (kNight > 0.0) {
        c += vec3(0.86, 0.90, 0.96) * smoothstep(0.99945, 0.9996, sun) * (0.75 + 0.25 * valueNoise2(d.xy * 90.0)) * kNight;
        vec2 cell = floor(d.xy / (1.0 + d.z) * 170.0);
        vec2 off = fract(d.xy / (1.0 + d.z) * 170.0) - 0.5;
        float star = step(0.985, hash12(cell)) * smoothstep(0.22, 0.02, length(off));
        c += vec3(0.8, 0.86, 1.0) * star * (0.35 + 0.65 * hash12(cell + 7.0)) * (0.8 + 0.2 * sin(uTime * 2.0 + hash12(cell) * 900.0)) * smoothstep(0.03, 0.3, d.z) * kNight;
    }
    // Banks of cloud, lit from under on the sun's side and dark-bellied away from it, drifting; as many as the mood has.
    vec2 q = d.xy / max(d.z, 0.08) * 1.3 + vec2(uTime * 0.004, uTime * 0.0015);
    float n = valueNoise2(q) * 0.55 + valueNoise2(q * 2.3 + 3.1) * 0.3 + valueNoise2(q * 5.7 + 9.2) * 0.15;
    float cl = smoothstep(0.62 - 0.4 * kCloudCover, 0.94 - 0.4 * kCloudCover, n) * smoothstep(0.015, 0.22, d.z);
    vec3 cloud = mix(kCloud * 0.62, mix(kCloud, kGlow, 0.4), clamp(pow(sun, 3.0) * 0.8 + smoothstep(0.5, 0.85, n) * 0.45, 0.0, 1.0));
    c = mix(c, cloud, cl * 0.85);
    if (uUw.x > 0.0) c = mix(c, uwWaterColour(uUw.y), uUw.x);  // under water the sky is not seen: the water's colour, the surface drawn over it
    oColor = vec4(c, 1.0);
}
)";

// ---------------------------------------------------------------- the film look
// The finished frame, drawn into a texture (Renderer::beginPost), is put on the screen through these
// (renderer_post.cpp): its bright parts bloom, and the whole is graded as the sky's mood has it (sky_moods.h): a filmic
// shoulder and toe, its colour kept or pulled back, a tint in the shadows and one in the lights, the corners darkened, a
// little grain. Cosmetic like all the rest.
inline const char* kPostVs = R"(
out vec2 vUv;
void main() {
    vec2 c = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUv = c;
    gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);
}
)";
// One step of the bloom: uPostInfo.xy the source's texel; z the mode (0: the bright parts, shrunk; 1: a blur along
// uPostDir; 2: shrunk as it is); w the brightness the bloom begins at.
inline const char* kBloomFs = R"(
in vec2 vUv;
uniform sampler2D uScene;
uniform vec4 uPostInfo;
uniform vec2 uPostDir;
out vec4 oColor;
vec3 bright(vec2 uv) {
    vec3 c = texture(uScene, uv).rgb;
    float l = max(c.r, max(c.g, c.b));
    return c * smoothstep(uPostInfo.w, uPostInfo.w + 0.22, l);
}
void main() {
    vec2 t = uPostInfo.xy;
    if (uPostInfo.z < 0.5) {
        oColor = vec4((bright(vUv + t * vec2(-1.0, -1.0)) + bright(vUv + t * vec2(1.0, -1.0)) + bright(vUv + t * vec2(-1.0, 1.0)) +
                       bright(vUv + t * vec2(1.0, 1.0))) * 0.25, 1.0);
    } else if (uPostInfo.z < 1.5) {
        vec2 d = uPostDir * t;
        vec3 c = texture(uScene, vUv).rgb * 0.227;
        c += (texture(uScene, vUv + d * 1.385).rgb + texture(uScene, vUv - d * 1.385).rgb) * 0.316;
        c += (texture(uScene, vUv + d * 3.231).rgb + texture(uScene, vUv - d * 3.231).rgb) * 0.0703;
        oColor = vec4(c, 1.0);
    } else {
        oColor = vec4((texture(uScene, vUv + t * vec2(-1.0, -1.0)).rgb + texture(uScene, vUv + t * vec2(1.0, -1.0)).rgb +
                       texture(uScene, vUv + t * vec2(-1.0, 1.0)).rgb + texture(uScene, vUv + t * vec2(1.0, 1.0)).rgb) * 0.25, 1.0);
    }
}
)";
inline const char* kGradeFs = R"(
in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloomNear;
uniform sampler2D uBloomWide;
uniform vec4 uPostInfo;  // bloom strength, vignette, grain; how far the fog of the unseen is lifted (a scene: landing.h)
uniform highp sampler2D uFogDepth;
uniform sampler2D uFogMap;
uniform vec4 uFogRect;       // where the fog's map begins, one over its size; none: noughts
uniform highp mat4 uFogBack; // from the screen to the land
out vec4 oColor;
// What the player's men see of the place this pixel shows (Conquest::sightAt): 0 never seen, about 0.5 seen once, 1 in sight.
float sightHere() {
    highp float z = texture(uFogDepth, vUv).r;
    highp vec4 p = uFogBack * vec4(vec3(vUv, min(z, 0.99999)) * 2.0 - 1.0, 1.0);
    highp vec2 at = p.xy / p.w;
    if (z > 0.99999) {
        // Nothing drawn there: the sky, or a crack in the land while its finer pieces come in, which is as the ground about it.
        highp vec4 q = uFogBack * vec4(vUv * 2.0 - 1.0, -1.0, 1.0);
        highp vec3 near = q.xyz / q.w, way = p.xyz / p.w - near;
        if (way.z < 0.0) at = near.xy - way.xy * (near.z - 2.0) / way.z;
    }
    // (Its edge wanders, as mist does; the squares of the map never show.)
    at += (vec2(valueNoise2(at * 0.045), valueNoise2(at * 0.045 + 31.7)) - 0.5) * 22.0;
    vec2 uv = (at - uFogRect.xy) * uFogRect.zw, e = uFogRect.zw * 9.0;
    if (any(lessThan(uv, vec2(-0.02))) || any(greaterThan(uv, vec2(1.02)))) return 0.0;
    return (texture(uFogMap, uv).r * 2.0 + texture(uFogMap, uv + vec2(e.x, 0.0)).r + texture(uFogMap, uv - vec2(e.x, 0.0)).r + texture(uFogMap, uv + vec2(0.0, e.y)).r +
            texture(uFogMap, uv - vec2(0.0, e.y)).r) / 6.0;
}
// The fog of the bogs (Renderer::setBogs; an experiment, Renderer::kBogFog): it lies over wet ground to about a man's chest,
// in banks that drift, and the sun comes through it in shafts where something stands in its way. Walked from the eye to what
// the pixel shows, eight steps in the layer, once a pixel: nothing is paid where no bog is near.
uniform vec4 uBogs[6];   // the nearest: middle, half widths
uniform int uBogCount;
uniform highp sampler2D uBogLand;  // the lowest ground within a few paces of each place (Renderer::uploadClimate), on the climate's grid
uniform float uBogThick;  // by the hour and the weather, and thinner from high up
float bogAt(vec2 p) {
    float most = 0.0;
    for (int i = 0; i < 6; ++i) {
        if (i >= uBogCount) break;
        // (A small bog's lies as far over its edge as a great one's, and as thick to look through.)
        vec2 wide = uBogs[i].zw + 9.0;
        most = max(most, (1.0 - smoothstep(0.55, 1.12, length((p - uBogs[i].xy) / wide))) * clamp(60.0 / min(wide.x, wide.y), 1.0, 2.0));
    }
    return most;
}
vec3 bogFog(vec3 c) {
    highp float z = texture(uFogDepth, vUv).r;
    highp vec4 a = uFogBack * vec4(vUv * 2.0 - 1.0, -1.0, 1.0), b = uFogBack * vec4(vec3(vUv, min(z, 0.99999)) * 2.0 - 1.0, 1.0);
    highp vec3 eye = a.xyz / a.w, hit = b.xyz / b.w, way = hit - eye;
    float far = length(way);
    way /= far;
    far = min(far, 900.0);
    // The layer's top: the low ground about it, and a little over.
    vec2 mid = way.z < -0.02 ? hit.xy : eye.xy + way.xy * min(far, 200.0);
    float top = texture(uBogLand, (mid - uClimateRect.xy) * uClimateRect.zw).r + 3.4;
    float from = eye.z > top ? (way.z < -0.001 ? (top - eye.z) / way.z : far) : 0.0;
    if (from >= far) return c;
    from = max(from, far - 160.0);
    float stride = (far - from) / 8.0, t = from + stride * hash12(gl_FragCoord.xy), clear = 1.0;
    float toward = pow(max(dot(way, kSun) * 0.5 + 0.5, 0.0), 4.0);
    vec3 gathered = vec3(0.0);
    for (int i = 0; i < 8; ++i, t += stride) {
        vec3 q = eye + way * t;
        if (bogAt(q.xy) <= 0.0 && bogAt(q.xy + 12.0) <= 0.0 && bogAt(q.xy - 12.0) <= 0.0) continue;
        float here = bogAt(q.xy + (vec2(valueNoise2(q.xy / 27.0), valueNoise2(q.xy / 27.0 + 9.0)) - 0.5) * 24.0);
        if (here <= 0.0) continue;
        float bank = valueNoise2(q.xy / 19.0 + vec2(uTime * 0.045, -uTime * 0.03)) * 0.6 + valueNoise2(q.xy / 6.5 + vec2(-uTime * 0.07, uTime * 0.05) + q.z * 0.35) * 0.4;
        float thick = here * smoothstep(0.25, 0.75, bank) * smoothstep(top, top - 3.2, q.z) * uBogThick;
        if (thick <= 0.001) continue;
        float part = 1.0 - exp(-thick * stride);
        gathered += clear * part * ((mix(kSky, kGlow, toward * 0.6) * (0.62 + 0.38 * sunTap(q)) + vec3(0.07, 0.085, 0.10) * kNight) + fireGlow(q, vec3(0.0, 0.0, 1.0)) * 0.5);
        clear *= 1.0 - part;
    }
    // (Never so thick that a man in it is lost.)
    float most = 1.0 - clear;
    return most > 0.0 ? mix(c, gathered / most, min(most, 0.68)) : c;
}
void main() {
    vec3 c = texture(uScene, vUv).rgb;
    if (uBogCount > 0) c = bogFog(c);
    vec3 glow = texture(uBloomNear, vUv).rgb * 0.6 + texture(uBloomWide, vUv).rgb * 0.8;
    c = (c + glow * uPostInfo.x) * kExposure;
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    // The greens of the grass pulled a little toward the ochre of trodden land; the rest as rich as the mood has it.
    float green = clamp((c.g - max(c.r, c.b)) * 4.0, 0.0, 1.0);
    c = mix(vec3(l), c, kSaturation - green * 0.05);
    c = mix(c, c * vec3(1.05, 0.99, 0.88), green * 0.4);
    // The mood's tint in the shadows, and in the lights.
    c += kShadowTint * (1.0 - smoothstep(0.0, 0.45, l));
    c *= mix(vec3(1.0), kLightTint, smoothstep(0.45, 1.0, l));
    // A filmic curve: a toe that lets the darks go deep, a shoulder that rolls the lights off instead of clipping.
    c = clamp(c, 0.0, 1.6);
    vec3 x = c * 1.06;
    c = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
    c = mix(c, x, 0.42);
    // The corners fall away.
    vec2 v = vUv - 0.5;
    c *= mix(1.0, smoothstep(0.98, 0.18, dot(v, v) * 1.9), uPostInfo.y);
    // Grain, finer than a pixel can dither away.
    c += (hash12(gl_FragCoord.xy + fract(uTime) * 311.7) - 0.5) * uPostInfo.z;
    if (uFogRect.z > 0.0) {
        // Black where nobody has been; what was seen and is out of sight a dim grey memory of itself.
        float sight = mix(sightHere(), 1.0, uPostInfo.w);
        vec3 memory = vec3(dot(c, vec3(0.3, 0.6, 0.1))) * vec3(0.27, 0.29, 0.33);
        vec3 seen = mix(memory, c, smoothstep(0.55, 0.95, sight)) * smoothstep(0.06, 0.42, sight);
        // (Light standing against the sky is seen from anywhere: what kShaftFs has taken from the picture's alpha.)
        float lit = texture(uFogDepth, vUv).r > 0.99999 ? 1.0 - texture(uScene, vUv).a : 0.0;
        c = seen + vec3(1.0, 0.86, 0.58) * lit * (1.0 - smoothstep(0.06, 0.42, sight)) * 0.75;
    }
    oColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
)";

// Depth only, for the sun's shadow map.
// ---------------------------------------------------------------- soldiers as models
// A man from skinned.h, his bones in a row of uCellTable (renderer_soldiers.cpp): the texture's upper half his colour (alpha
// 1 plain .. 0.75 the side's cloth), its lower half his normals, roughness and metal (tools/models/soldiers/export3d_atlas.py).
inline const char* kSoldierVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec4 aBone;
layout(location = 4) in vec4 aWeight;
layout(location = 5) in vec4 iPos;  // feet; facing (radians)
layout(location = 6) in float iRow;
layout(location = 7) in float iSelected;
layout(location = 8) in float iDice;  // his own, 0 to 1: no two are worn alike
layout(location = 9) in float iBlood;  // 0 clean .. 1 drenched; below nought: he has none
layout(location = 10) in float iLed;   // a lord's light on him, 0 to 1
flat out float vLed;
uniform highp sampler2D uCellTable;
uniform highp vec3 uHair;     // how light his hair is painted (0: none is), 1 if he has a choice how to wear it and 2 more if his skin is marked, his kind's years (0 any .. 1 old)
uniform highp vec3 uHairMid;  // its middle
flat out vec3 vDye;       // the colour of what of this is hair, or of his cap
out float vHair;          // how much of this is to be coloured so
out float vSkin;          // and how much is his skin
out vec3 vFur;            // of what is made of strands: how high in it this is, how thick it grows (0 to 1); 2 a beard, 3 long hair, 9 fuzz (4: headgear)
flat out float vTrim;     // how much of its length his beard is left
uniform highp uvec4 uGear;  // a bit a bone: what he holds, not what he is
out float vGear;
out float vCut;  // 1 where a limb was: the skin drawn in over its stump (skinned::carve)
out vec3 vRest;  // the place on him, whatever his pose
flat out float vBlood;
flat out float vDice;
flat out float vDry;  // the ground he stands on: 0 mud .. 1 dust
out vec3 vWorld;
out vec3 vNormal;
out vec2 vUv;
flat out float vSelected;
flat out float vShade;  // the sun on the whole of him, for a man too small to shade in parts
flat out float vWarm;
out float vFog;
// Black, browns, auburn, ginger, fair, grey, white: by the man, and what his kind's years leave him.
vec3 hairOf(float dice) {
    // (Dark men are dark-haired till they are grey, and brown men seldom fair: kSoldierFs has the same die for his skin. Below
    // nought, his kind's hair is not all marked, so it keeps to the dark browns and reds that what is painted goes with.)
    float a = uHair.z < 0.0 ? dice * -uHair.z : uHair.z + dice * (1.0 - uHair.z), tone = fract(iDice * 17.37);
    if (uHair.z == 0.0 && a < 0.90) a *= tone < 0.45 ? 1.0 : tone < 0.80 ? 0.62 : 0.30;
    return a < 0.14 ? vec3(0.125, 0.108, 0.102) : a < 0.34 ? vec3(0.180, 0.122, 0.082) : a < 0.52 ? vec3(0.225, 0.145, 0.085) : a < 0.60 ? vec3(0.27, 0.115, 0.055)
         : a < 0.69 ? vec3(0.47, 0.215, 0.075) : a < 0.80 ? vec3(0.36, 0.265, 0.150) : a < 0.90 ? vec3(0.56, 0.43, 0.235) : a < 0.96 ? vec3(0.36, 0.35, 0.34) : vec3(0.66, 0.64, 0.60);
}
void main() {
    vec4 r0 = vec4(0.0), r1 = vec4(0.0), r2 = vec4(0.0);
    // What of him this is (hair3d.py): 1 his own hair (9 to 11 its fuzz), 8 his skin, and what only some wear: 2 a beard, 3 long
    // hair, 4 a cap, 5 a hood, 6 a coif, 7 a hat. A wight's (wighthair3d.py): 12 his whole mane, 13 a few strands, 14 one side of
    // his head, 15 a curtain about a bald crown, 16 a crop, 17 a beard.
    float what = floor(max(aNormal.w, 0.0) * 127.0 + 0.5), style = mod(uHair.y, 2.0) > 0.5 ? fract(iDice * 41.31) : 0.0;
    float wears = style < 0.20 ? 0.0 : style < 0.36 ? 1.0 : style < 0.54 ? 3.0 : style < 0.68 ? 4.0 : style < 0.78 ? 5.0 : style < 0.88 ? 6.0 : 7.0;
    float beard = fract(iDice * 53.93) / 0.48;  // (below one: he has a beard, and so trimmed)
    bool locks = what > 0.5 && what < 1.5, fuzz = what > 8.5 && what < 11.5, dead = what > 11.5;
    bool worn = locks || what < 0.5 || (what > 7.5 && !fuzz && !dead) || (what < 2.5 ? beard < 1.0 && wears != 5.0 && wears != 6.0 : fuzz ? wears < 3.5 : abs(what - wears) < 0.5);
    if (dead) {
        // Most have little left: bald, a few strands, half of it, a curtain, a crop; one in five the whole.
        float left = fract(iDice * 61.27);
        worn = what > 16.5 ? fract(iDice * 29.83) < 0.28
             : left < 0.13 ? false
             : left < 0.33 ? what > 12.5 && what < 13.5
             : left < 0.48 ? what > 13.5 && what < 14.5
             : left < 0.67 ? what > 14.5 && what < 15.5 || (left > 0.59 && what > 12.5 && what < 13.5)
             : left < 0.81 ? what > 15.5
             : what < 12.5;
    }
    vec3 rest = aPos;
    if ((locks || fuzz) && wears > 0.5 && wears != 3.0) rest = uHairMid + (rest - uHairMid) * (wears == 5.0 ? 0.84 : 0.89);  // (hair3d.py CROP)
    vHair = locks || fuzz || dead ? 1.0 : 0.0;
    vSkin = what > 7.5 && what < 8.5 ? 1.0 : 0.0;
    vFur = what > 1.5 && what < 3.5 ? vec3(aUv, what) : fuzz ? vec3((what - 8.5) / 3.0, 1.0, 9.0) : vec3(0.0, 0.0, what > 3.5 && what < 7.5 ? 4.0 : 0.0);
    vTrim = mix(0.30, 1.0, smoothstep(0.0, 0.8, beard));
    float felt = fract(iDice * 71.7);
    vDye = what < 3.5 || what > 7.5 ? hairOf(fract(iDice * 97.13)) * (0.85 + 0.3 * fract(iDice * 11.7))
         : what > 5.5 && what < 6.5 ? vec3(0.50, 0.46, 0.38)
         : felt < 0.35 ? vec3(0.125, 0.150, 0.080) : felt < 0.6 ? vec3(0.21, 0.135, 0.080) : felt < 0.8 ? vec3(0.255, 0.105, 0.065) : vec3(0.19, 0.185, 0.175);
    if (dead) {  // (black with water, weed, rust, bone grey, white)
        float a = fract(iDice * 97.13);
        vDye = (a < 0.30 ? vec3(0.055, 0.060, 0.058) : a < 0.48 ? vec3(0.085, 0.115, 0.070) : a < 0.62 ? vec3(0.200, 0.110, 0.065) : a < 0.84 ? vec3(0.27, 0.275, 0.26) : vec3(0.52, 0.52, 0.48))
             * (0.85 + 0.3 * fract(iDice * 11.7));
    }
    int row = int(iRow + 0.5);
    float cut = 0.0;
    vGear = 0.0;
    for (int i = 0; i < 4; ++i) {
        float w = aWeight[i];
        if (w <= 0.0) continue;
        int b = int(aBone[i] + 0.5);
        vGear += w * float((uGear[b >> 5] >> uint(b & 31)) & 1u);
        b *= 3;
        r0 += w * texelFetch(uCellTable, ivec2(b, row), 0);
        r1 += w * texelFetch(uCellTable, ivec2(b + 1, row), 0);
        r2 += w * texelFetch(uCellTable, ivec2(b + 2, row), 0);
        vec3 one = texelFetch(uCellTable, ivec2(b, row), 0).xyz;
        if (dot(one, one) < 1e-6) cut += w;  // (no turn at all: a bone cut off)
    }
    if (!worn) r0 = vec4(0.0), r1 = vec4(0.0), r2 = vec4(0.0);  // (drawn in to nothing)
    vCut = cut;
    vRest = aPos;
    vBlood = iBlood;
    vLed = iLed;
    vDice = iDice;
    vDry = clamp(climateAt(iPos.xy).b * 1.2 + 0.25 - kWet, 0.0, 1.0);
    vec4 p = vec4(rest, 1.0);
    vec3 at = vec3(dot(r0, p), dot(r1, p), dot(r2, p));
    vec3 n = vec3(dot(r0.xyz, aNormal.xyz), dot(r1.xyz, aNormal.xyz), dot(r2.xyz, aNormal.xyz));
    if (dot(n, n) < 1e-5) n = vec3(0.0, 0.0, 1.0);
    float c = cos(iPos.w), s = sin(iPos.w);
    mat2 turn = mat2(c, s, -s, c);
    vec3 world = iPos.xyz + vec3(turn * at.xy, at.z);
    vWorld = world;
    vNormal = vec3(turn * n.xy, n.z);
    vUv = aUv;
    vSelected = iSelected;
    vShade = shadowAt(iPos.xyz + vec3(0.0, 0.0, 1.0), vec3(0.0, 0.0, 1.0));
    float warm = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= uFireLightCount) break;
        vec3 d = uFireLights[i].xyz - iPos.xyz;
        float k = max(1.0 - dot(d, d) / (uFireLights[i].w * uFireLights[i].w), 0.0);
        warm += k * k;
    }
    vWarm = min(warm, 1.4);
    float dist = distance(uEye, world);
    vFog = uwFogFactor(fogFactor(dist), dist);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kSoldierFs = R"(
// Burnt skin splits into plates: how far this is from the nearest split (0 in it), and the plate's own die.
vec2 plates(vec2 p) {
    vec2 cell = floor(p), f = p - cell;
    float near = 9.0, next = 9.0, die = 0.0;
    for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
        vec2 o = vec2(float(i), float(j));
        float h = hash12(cell + o), d = length(o + vec2(h, fract(h * 57.31)) * 0.9 - f);
        if (d < near) next = near, near = d, die = fract(h * 19.7);
        else next = min(next, d);
    }
    return vec2(next - near, die);
}
uniform sampler2D uAlbedo;
uniform vec3 uTeam;
uniform vec3 uCloth;
uniform float uLod;
uniform vec3 uGrime;  // how dirty his kind goes (0 to 1), how high up him the ground's mud comes (metres), and how far his kind's skins differ (0 to 1)
uniform highp vec3 uHair;
uniform vec4 uHide;  // what a beast is covered in (renderer_soldiers.cpp, hideOf), his height, and how far out his wings begin
uniform vec3 uEyes[2];
uniform float uEyeSize;
uniform vec4 uDark;  // one of the Darkness's (w: 1): his eyes, how far before his middle, to either side of it and up (metres, at rest)
flat in vec3 vDye;
in float vHair;
in float vSkin;
in vec3 vFur;
flat in float vTrim;
in float vGear;
in float vCut;
in vec3 vRest;
flat in float vLed;
flat in float vBlood;
flat in float vDice;
flat in float vDry;
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
flat in float vSelected;
flat in float vShade;
flat in float vWarm;
in float vFog;
out vec4 oColor;
// How far this place on a beast is from the nearest of his eyes. A spider has eight: the two great ones, a small pair up
// between them, and a row of four small ones along the brow (he is the same on both sides: abs).
float eyeOff() {
    float off = min(distance(vRest, uEyes[0]), distance(vRest, uEyes[1]));
    if (uHide.x > 3.5 && uHide.x < 4.5) {
        vec3 at = vec3(vRest.x, abs(vRest.y), vRest.z);
        off = min(off, 1.90 * distance(at, vec3(0.273, 0.042, 1.018)));
        off = min(off, 1.90 * min(distance(at, vec3(0.319, 0.036, 0.960)), distance(at, vec3(0.315, 0.104, 0.950))));
    }
    return off;
}
void main() {
    // So near the eye that it would be in him: he thins away, never cut open.
    float close = distance(uEye, vWorld);
    if (close < 0.75 && hash12(floor(gl_FragCoord.xy)) > smoothstep(0.2, 0.75, close)) discard;
    // How far he is burnt (0 to 1), and how hot he still is (Renderer::drawMan: below nought, 2 more for each fifteenth of the heat).
    float heat = vSelected < 0.0 ? floor(-vSelected * 0.5) / 15.0 : 0.0;
    float charred = clamp(vSelected > 1.5 ? vSelected - 2.0 : vSelected < 0.0 ? mod(-vSelected, 2.0) : 0.0, 0.0, 1.0);
    vec3 ember = vec3(0.0);
    vec3 n = normalize(vNormal);
    vec4 t = texture(uAlbedo, vUv);
    // A ghost: she is seen as mist is, most at her edges and her face, and through her what is behind; her skirts end in nothing.
    if (uGrime.x < -0.5) {
        vec3 look = normalize(uEye - vWorld);
        float rim = 1.0 - abs(dot(n, look));
        float drift = valueNoise2(vec2(vRest.x * 3.0 + vRest.y * 2.0 + vDice * 17.0, vRest.z * 2.2 - uTime * 0.7));
        float there = (0.40 + 0.60 * smoothstep(0.25, 0.9, rim) + 0.30 * smoothstep(1.35, 1.6, vRest.z)) * smoothstep(0.12, 0.85, vRest.z + 0.35 * (drift - 0.5)) * (0.72 + 0.45 * drift);
        if (hash12(floor(gl_FragCoord.xy) + floor(uTime * 12.0) * 7.0) > there) discard;
        float pale = dot(t.rgb, vec3(0.3, 0.59, 0.11));
        // Her own light, the colder the darker the hour; by day she is a pale thing hardly there.
        vec3 mist = mix(vec3(0.30, 0.48, 0.50), vec3(0.78, 0.95, 0.92), clamp(pale * 1.25 + 0.35 * rim, 0.0, 1.0)) * smoothstep(0.03, 0.35, pale);
        vec3 seen = mist * (0.42 + 0.45 * kDay);
        if (vSelected > 0.5 && vSelected < 1.5) seen = seen * 1.15 + uTeam * 0.12;
        oColor = vec4(mix(seen, uwSky(), vFog), 1.0);
        return;
    }
    // What is made of strands: skins of it one above another, in each only the strands that grow so high. They run down him, in
    // locks that wander; thinner towards their tips; seen from too far to be told apart, all one.
    bool fur = vFur.z > 1.5 && abs(vFur.z - 4.0) > 0.5;
    float strand = 0.5, deep = 1.0;
    if (fur) {
        float round = atan(vRest.y, vRest.x - 0.05) * 84.0;
        float lock = valueNoise2(vec2(round * 0.11, vRest.z * 16.0)), wander = (lock - 0.5) * 11.0;
        vec2 grain = vec2(round + wander, vRest.z * (vFur.z > 2.5 ? 9.0 : 34.0));
        float blur = smoothstep(0.7, 1.8, max(length(vec2(dFdx(round), dFdy(round))), 0.0));
        strand = mix(valueNoise2(grain) * 0.65 + valueNoise2(grain * vec2(2.3, 1.7) + 7.0) * 0.35, 0.5, blur);
        float high = vFur.z < 2.5 ? vFur.x / vTrim : vFur.x;
        if (vFur.z < 2.5 || vFur.z > 8.5) {
            if (high > 1.0 || strand < 0.10 + 0.50 * high * high + 0.12 * high + 0.62 * (1.0 - vFur.y) - 0.30 * (lock - 0.5) * high) discard;
        } else if (strand < 0.10 + 0.22 * high + 0.72 * (1.0 - vFur.y) - 0.25 * (lock - 0.5)) discard;
        deep = 0.62 + 0.62 * high;
        if (charred > 0.12 + 0.45 * strand) discard;  // (hair is the first of him to burn)
        if (vFur.z < 8.5) t = vec4(vec3(max(uHair.x, 0.04)), 1.0);
    }
    float cloth = clamp((1.0 - t.a) * 4.0, 0.0, 1.0);
    // The pictures are a studio's flat colour, darker than the land they stand on.
    // The side's cloth is brighter the further he is: at a battle's distance it is what tells friend from foe.
    vec3 c = pow(t.rgb, vec3(uLod < 1.5 ? 0.92 : 0.72)) * mix(vec3(1.0), uCloth * (1.02 + 0.2 * uLod), cloth);
    c = mix(vec3(dot(c, vec3(0.30, 0.59, 0.11))), c, 1.12);  // as deep in colour as the land he stands on
    float rough = 0.8, metal = 0.0, flesh0 = 0.0;
    vec3 eye = normalize(uEye - vWorld);
    // Tatters: his cloth is holed, and hangs in strips at its foot.
    if (uDark.w > 0.5 && cloth > 0.5 && uLod < 1.5) {
        float worn = valueNoise2(vec2((vRest.y - vRest.x * 0.6) * 21.0 + vDice * 60.0, vRest.z * 5.0)) * 0.65 + valueNoise2(vec2((vRest.y + vRest.x) * 47.0, vRest.z * 31.0) + vDice * 30.0) * 0.35;
        if (worn > 0.52 + 0.30 * smoothstep(0.45, 1.05, vRest.z)) discard;
    }
    if (uLod < 1.5 && !fur) {
        // His normal map, on axes found from how the picture lies across the screen.
        vec4 m = texture(uAlbedo, vUv + vec2(0.0, 0.5));
        rough = m.b;
        metal = clamp((1.0 - m.a) * 4.0, 0.0, 1.0);
        vec3 px = dFdx(vWorld), py = dFdy(vWorld);
        vec2 ux = dFdx(vUv), uy = dFdy(vUv);
        vec3 ax = cross(py, n), ay = cross(n, px);
        vec3 tu = ax * ux.x + ay * uy.x, tv = ax * ux.y + ay * uy.y;
        float len = max(dot(tu, tu), dot(tv, tv));
        if (len > 0.0) {
            vec2 b = m.xy * 2.0 - 1.0;
            float k = inversesqrt(len);
            n = normalize(tu * k * b.x - tv * k * b.y + n * sqrt(max(1.0 - dot(b, b), 0.04)));
        }
    }
    // His own colouring. What in the picture is skin (warm, and lighter than leather) is his: pale, ruddy or brown, a few very
    // dark; his leather and hair a shade redder, greyer or darker than the next man's.
    {
        float lum = dot(t.rgb, vec3(0.30, 0.59, 0.11)), warm = t.r - t.b;
        float bare = (1.0 - cloth) * (1.0 - metal);
        float skin = uHair.y > 1.5 ? bare * max(smoothstep(0.3, 0.8, vSkin), smoothstep(0.24, 0.34, lum) * smoothstep(0.08, 0.14, warm) * min(vHair + vSkin, 1.0)) * smoothstep(0.01, 0.07, warm) * uGrime.z
                                   : bare * smoothstep(0.27, 0.42, lum) * smoothstep(0.08, 0.17, warm) * smoothstep(0.03, 0.08, t.r - t.g) * uGrime.z;
        if (vFur.z > 1.5) skin = 0.0;
        float tone = fract(vDice * 17.37);
        vec3 tint = tone < 0.45 ? mix(vec3(1.07, 1.06, 1.05), vec3(1.02, 0.93, 0.89), tone / 0.45)
                  : tone < 0.80 ? mix(vec3(0.96, 0.86, 0.76), vec3(0.72, 0.58, 0.47), (tone - 0.45) / 0.35)
                                : mix(vec3(0.62, 0.48, 0.39), vec3(0.36, 0.26, 0.21), (tone - 0.80) / 0.20);
        flesh0 = clamp(skin, 0.0, 1.0);
        c *= mix(vec3(1.0), tint, skin);
        // His hair and beard in his own colour, as light and dark as it is painted, each strand a little its own; and his headgear.
        float dyed = clamp(vHair * 1.6 - 0.3, 0.0, 1.0) * (1.0 - metal) * (1.0 - smoothstep(0.36, 0.46, lum) * smoothstep(0.12, 0.20, warm)) * step(0.001, uHair.x);
        if (fur) dyed = 1.0;
        float grain = fur ? deep * (0.72 + 0.76 * strand) : uLod < 1.5 ? 0.66 + 0.68 * valueNoise2(vec2((vRest.x * 0.6 + vRest.y) * 190.0, vRest.z * 17.0)) : 1.0;
        c = mix(c, vDye * clamp(0.35 + 0.65 * lum / max(uHair.x, 0.01), 0.45, 1.9) * grain, dyed);
        // (The light along it, which is most of what is seen of dark hair: strand by strand, stronger where it turns from the eye.)
        if (uLod < 1.5) c += dyed * grain * (fur ? 0.045 : 0.03) * (0.35 + 0.65 * max(n.z, 0.0));
        // (A beard thins out to the skin under it; it does not end like a mask.)
        if (vFur.z > 1.5 && vFur.z < 2.5) c = mix(vec3(0.52, 0.37, 0.29) * tint, c, smoothstep(0.15, 0.95, vFur.y + 0.45 * vFur.x));
        if (vFur.z > 3.5 && vFur.z < 4.5) c = vDye * clamp(lum / 0.38, 0.12, 1.9), dyed = 1.0;
        float hide = bare * (1.0 - smoothstep(0.27, 0.42, lum)) * smoothstep(0.03, 0.09, warm) * step(0.01, uGrime.z) * (1.0 - dyed) * (1.0 - vSkin);
        c *= mix(vec3(1.0), mix(vec3(0.68, 0.66, 0.68), vec3(1.34, 1.16, 1.0), fract(vDice * 23.11)), hide);
    }
    // A beast's covering, grown over what is painted: it stands up from him and takes the light strand by strand.
    if (uHide.x > 0.5 && uLod < 1.5) {
        float big = uHide.y * 0.5, span = abs(vRest.y);
        float seen = (1.0 - cloth) * (1.0 - metal) * (1.0 - smoothstep(0.3, 0.7, vGear)) * (1.0 - smoothstep(0.004, 0.016, length(fwidth(vRest)) / big));
        float lum = dot(t.rgb, vec3(0.30, 0.59, 0.11));
        if (uHide.z < -0.5) seen *= 1.0 - smoothstep(0.05, 0.10, abs(t.r - t.b));  // (the grey of him; his rider is brown)
        if (seen > 0.01) {
            vec3 at = vRest / big;
            float wind = (valueNoise2(at.xz * 5.0 + at.y * 3.0) - 0.5) * 3.0;
            float leg = smoothstep(0.95, 0.60, at.z), high = 0.5;
            vec3 was = c;
            if (uHide.x < 2.5) {
                // Fur: along the back to the tail, and down the legs; in locks.
                float along = valueNoise2(vec2(at.x * 8.0, (at.z + span / big * 0.8) * 74.0 + wind * 4.0));
                float down = valueNoise2(vec2((at.x + at.y * 0.8) * 74.0 + wind * 4.0, at.z * 8.0));
                float lock = valueNoise2(vec2(at.x * 5.0 + wind, (at.z + at.y * 0.6) * 17.0));
                high = mix(along, down, leg) * 0.62 + lock * 0.38;
                c *= 0.50 + 1.02 * high;
                if (uHide.x > 1.5) {
                    // Feathers: in rows across the wing, each lapped over the next, with its quill.
                    float wing = smoothstep(uHide.z, uHide.z + 0.08, span);
                    vec2 f = vec2(span / big * 11.0, (at.x - at.z * 0.7) * 3.6);
                    f.y += 0.5 * mod(floor(f.x), 2.0);
                    vec2 q = fract(f) - vec2(0.5, 0.0);
                    float vane = 1.0 - smoothstep(0.30, 0.50, abs(q.x)), barb = 0.5 + 0.5 * sin((q.y * 9.0 + abs(q.x) * 6.0) * 6.283);
                    float quill = 1.0 - smoothstep(0.02, 0.07, abs(q.x));
                    float feather = vane * (0.45 + 0.55 * q.y) + 0.10 * barb * vane;
                    high = mix(high, feather + 0.25 * quill, wing);
                    c = mix(c, was * (0.48 + 0.95 * feather + 0.35 * quill) + 0.012 * quill, wing);
                }
            } else if (uHide.x < 3.5) {
                // Scales, in rows, broad under the belly; and on the wings the skin drawn thin between its veins.
                float wing = smoothstep(uHide.z, uHide.z * 1.4, span);
                vec2 p = vec2((at.x + 0.4 * at.z) * 13.0, (at.z * 0.9 + span / big) * 17.0);
                if (n.z < -0.35) p *= vec2(0.9, 0.35);
                vec2 cell = plates(p);
                float raised = smoothstep(0.02, 0.34, cell.x);
                float vein = smoothstep(0.02, 0.11, abs(valueNoise2(vec2(at.x * 3.0, span / big * 2.4) + 9.0) - 0.5));
                high = mix(raised, vein * 0.4 + 0.3 * valueNoise2(at.xz * 30.0), wing);
                c = mix(was * (0.34 + (0.72 + 0.55 * cell.y) * raised), was * (0.55 + 0.62 * vein), wing);
                c += (1.0 - wing) * raised * smoothstep(0.55, 1.0, cell.y) * vec3(0.012, 0.030, 0.020);
                rough = mix(rough, 0.34, 0.8 * (1.0 - wing) * raised);
            } else if (uHide.x < 4.5) {
                // A spider: a shell under short hair, brown and ochre, barred on the legs, a pale figure down the back.
                float reach = length(at.xy), hair = valueNoise2(vec2(at.x * 60.0 + wind * 6.0, (at.y + at.z) * 60.0)) * 0.6 + valueNoise2(at.xy * 150.0 + at.z * 90.0) * 0.4;
                float bar = smoothstep(0.35, 0.75, 0.5 + 0.5 * sin(reach * 15.0 + 0.6 * wind)) * smoothstep(0.75, 1.0, reach);
                float back = smoothstep(0.35, 0.55, -at.x) * (1.0 - smoothstep(0.55, 0.95, abs(at.y))) * smoothstep(0.1, 0.6, n.z);
                float figure = back * smoothstep(0.25, 0.7, sin(-at.x * 11.0 + abs(at.y) * 9.0)) * (1.0 - smoothstep(0.25, 0.5, abs(at.y)));
                vec3 coat = mix(vec3(0.060, 0.036, 0.020), vec3(0.235, 0.140, 0.058), bar * 0.75);
                coat = mix(coat, vec3(0.40, 0.27, 0.12), figure * 0.8);
                high = hair;
                c = mix(c, coat * (0.45 + 1.15 * hair) + was * 0.35, 0.82);
                c += vec3(0.11, 0.080, 0.050) * pow(1.0 - max(dot(n, eye), 0.0), 2.5) * (0.4 + hair);
                rough = 0.62;
            } else {
                // A thick hide: creased across, and cracked between like dry ground; dust on what looks up.
                float crease = smoothstep(0.02, 0.16, abs(valueNoise2(vec2((at.x + at.y) * 7.0 + wind, at.z * 24.0)) - 0.5));
                vec2 cell = plates(at.xz * 15.0 + at.y * 9.0);
                high = crease * 0.6 + 0.4 * smoothstep(0.0, 0.25, cell.x);
                c *= 0.48 + 0.66 * high;
                c = mix(c, c * 1.15 + vec3(0.022, 0.018, 0.013), smoothstep(0.3, 0.9, n.z) * valueNoise2(at.xy * 6.0));
            }
            c = mix(was, c, seen);
            float up = high * (uHide.x < 2.5 ? 0.010 : uHide.x < 3.5 ? 0.014 : 0.009) * big * seen;
            vec3 px = dFdx(vWorld), py = dFdy(vWorld), rx = cross(py, n), ry = cross(n, px);
            float det = dot(px, rx);
            vec3 slope = sign(det) * (dFdx(up) * rx + dFdy(up) * ry);
            n = normalize(max(abs(det), 1e-9) * n - clamp(slope, -abs(det) * 0.9, abs(det) * 0.9));
        }
    }
    // Mud and wear. Each man by his own dice: his cloth faded and stained, his steel dulled and rusting in its creases, and the
    // ground's own mud up his legs. Near the eye it is drawn in full; farther, only what it comes to on the
    // whole, and less of it, so that a side's colour still tells friend from foe.
    if (uGrime.x > 0.01) {
        bool close = uLod < 1.5;
        float mine = uGrime.x * (0.6 + 0.8 * fract(vDice * 7.31));
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45) + fract(vDice * vec2(13.7, 29.3)) * 40.0;
        float broad = close ? valueNoise2(at * 3.1) * 0.6 + valueNoise2(at * 8.3 + 5.0) * 0.4 : 0.5;
        float fine = close ? valueNoise2(at * 27.0) * 0.6 + valueNoise2(at * 61.0 + 9.0) * 0.4 : 0.5;
        const vec3 kLum = vec3(0.30, 0.59, 0.11);
        float crease = 1.0 - smoothstep(0.06, 0.34, dot(t.rgb, kLum));  // (the pictures are dark in their folds and seams)
        // Cloth: bleached a little, some more than others, and stained in broad patches.
        float faded = mine * (0.14 + 0.34 * fract(vDice * 3.77));
        c = mix(c, vec3(dot(c, kLum)) * vec3(1.12, 1.04, 0.88), faded * cloth);
        float stain = clamp(0.62 * smoothstep(0.40, 0.68, broad + 0.12 * (fine - 0.5)) + 0.45 * crease * (0.4 + fine) , 0.0, 1.0);
        c = mix(c, c * vec3(0.46, 0.41, 0.34) + vec3(0.016, 0.011, 0.006), mine * stain * (close ? 0.95 : 0.55));
        c *= mix(1.0, 0.86 + 0.24 * fract(vDice * 5.19), mine);
        // Steel: its shine gone in patches, rust where the wet lies.
        float rust = metal * mine * smoothstep(0.42, 0.68, broad * 0.45 + fine * 0.35 + crease * 0.45);
        c = mix(c, vec3(0.27, 0.125, 0.05) * (0.7 + 0.6 * fine), rust * 0.85);
        rough = clamp(rough + metal * mine * (0.12 + 0.35 * broad) + rust * 0.4, 0.0, 1.0);
        metal *= 1.0 - rust;
        // Mud: caked at the foot, thinning up the leg, and flecks thrown higher.
        float reach = uGrime.y * (0.6 + 0.8 * fract(vDice * 11.9));
        float up = max(vRest.z, 0.0) / reach;
        float mud = 1.0 - smoothstep(0.25, 1.0, up + (broad - 0.5) * 0.9 + (fine - 0.5) * 0.35);
        if (close) {
            // (Of all sizes, thick at the hem and few above the belt; never an even pattern.)
            float spat = valueNoise2(at * 46.0 + 3.0) * 0.55 + valueNoise2(at * 97.0) * 0.45;
            float thick = clamp(1.15 - 0.42 * up, 0.0, 1.0) * smoothstep(0.30, 0.70, broad);
            mud = max(mud, smoothstep(0.0, 0.10, spat - 0.86 + 0.34 * thick) * 0.8);
            mud = max(mud, 0.45 * smoothstep(1.9, 0.9, up + (broad - 0.5) * 1.2));  // and a brown bloom where it has soaked up
        }
        mud *= clamp(mine * 1.7, 0.0, 1.0) * (close ? 0.88 : 0.8);
        vec3 soil = mix(vec3(0.115, 0.078, 0.048), vec3(0.34, 0.27, 0.185) * (close ? 1.0 : 0.7), clamp(vDry + 0.35 * (broad - 0.5), 0.0, 1.0)) * (0.75 + 0.5 * fine);
        c = mix(c, soil, mud);
        rough = mix(rough, mix(0.45, 0.95, vDry), mud);
        metal *= 1.0 - mud;
    }
    // The frost demon: ice all through, dark and clear in its depths, white where the rime has caught, and split by cracks with a
    // cold light in them (added below, with the eyes).
    if (uDark.w < -0.5) {
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45);
        float broad = valueNoise2(at * 2.6), fine = valueNoise2(at * 17.0), lum = dot(c, vec3(0.30, 0.59, 0.11));
        vec3 ice = mix(vec3(0.030, 0.085, 0.150), vec3(0.22, 0.42, 0.56), smoothstep(0.25, 0.8, broad * 0.7 + lum * 1.4 + 0.15 * fine));
        float rime = smoothstep(0.15, 0.85, n.z * 0.8 + 0.5 * broad - 0.15) * (0.55 + 0.45 * fine);
        c = mix(ice, vec3(0.68, 0.80, 0.90), rime * 0.75);
        rough = mix(0.16, 0.62, rime);
        metal = 0.0;
    }
    // One of the Darkness's: his colours gone to ash and soot; his skin frozen, blue-white and mottled, blackened where the
    // frost has bitten; rime on whatever of him looks up.
    if (uDark.w > 0.5) {
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45) + vDice * 23.0;
        float broad = valueNoise2(at * 9.0), fine = valueNoise2(at * 41.0);
        float lum = dot(c, vec3(0.30, 0.59, 0.11));
        c = mix(c, lum * vec3(0.92, 0.95, 1.02), 0.72 * (1.0 - flesh0));
        c *= mix(1.0, 0.62 + 0.5 * broad, 0.8 * (1.0 - flesh0));
        vec3 frozen = mix(vec3(0.50, 0.55, 0.58), vec3(0.30, 0.31, 0.37), broad) * clamp(0.35 + 1.5 * lum, 0.5, 1.25);
        frozen = mix(frozen, vec3(0.20, 0.10, 0.14), 0.7 * smoothstep(0.40, 0.56, broad * 0.6 + fine * 0.4));  // (raw at the edge of the bite)
        frozen = mix(frozen, vec3(0.022, 0.018, 0.026), smoothstep(0.50, 0.62, broad * 0.6 + fine * 0.4));
        // Rents in what he wears, down the weave, frayed pale at their edges; and old filth on it in patches.
        float rent = valueNoise2(vec2((vRest.y - vRest.x * 0.7) * 34.0 + vDice * 70.0, vRest.z * 6.5)) * 0.7 + fine * 0.3;
        float garb = (1.0 - flesh0) * (1.0 - metal) * (1.0 - smoothstep(0.3, 0.7, vGear));
        c = mix(c, c * 1.9 + 0.03, garb * 0.8 * smoothstep(0.58, 0.64, rent));
        c = mix(c, vec3(0.010, 0.009, 0.011), garb * smoothstep(0.65, 0.69, rent));
        c = mix(c, vec3(0.085, 0.070, 0.050) * (0.6 + 0.8 * fine), garb * 0.6 * smoothstep(0.48, 0.70, valueNoise2(at * 5.0 + 17.0)));
        c = mix(c, frozen, flesh0 * 0.94);
        float rime = smoothstep(0.35, 0.9, n.z) * smoothstep(0.42, 0.66, fine * 0.6 + broad * 0.4);
        c = mix(c, vec3(0.52, 0.62, 0.74), rime * 0.55);
        rough = mix(rough, 0.5, rime);
        metal *= 1.0 - 0.6 * rime;
    }
    // A beast of the Darkness's: the mange on him, his hide fallen away in patches to raw black flesh, and the cold running in his veins.
    if (uDark.w > 0.5 && uHide.x > 0.5) {
        float big = uHide.y * 0.5, kept = 1.0 - cloth;
        vec3 r = vRest / big;
        vec2 at = vec2(r.x + r.y * 0.7, r.z * 0.9 - r.y * 0.5) + vDice * 19.0;
        float patchy = valueNoise2(at * 3.2) * 0.7 + valueNoise2(at * 11.0) * 0.3, fine = valueNoise2(at * 34.0);
        c = mix(c, c * vec3(0.50, 0.56, 0.66), kept * 0.8);
        float bare = kept * smoothstep(0.56, 0.62, patchy);
        c = mix(c, mix(vec3(0.050, 0.008, 0.012), vec3(0.16, 0.070, 0.085), fine * fine), bare * 0.92);
        c = mix(c, c * 0.35, kept * smoothstep(0.50, 0.56, patchy) * (1.0 - bare));  // (burnt black by the cold, about the edge)
        rough = mix(rough, 0.30, bare);
        float hoar = kept * smoothstep(0.25, 0.9, n.z) * smoothstep(0.38, 0.62, valueNoise2(at * 7.0 + 31.0) * 0.6 + fine * 0.4);
        c = mix(c, vec3(0.50, 0.60, 0.72), hoar * 0.5);
        float course = abs(valueNoise2(at * 2.6 + 50.0) - 0.5) + 0.30 * abs(valueNoise2(at * 7.5 + 3.0) - 0.5);
        float vein = kept * (1.0 - smoothstep(0.012, 0.050, course)) * (1.0 - hoar);
        ember += vec3(0.045, 0.24, 0.42) * vein * (0.60 + 0.40 * sin(uTime * 1.6 + r.x * 3.0)) * (0.55 + 0.65 * kNight);
    }
    // Blood: splashed over him in spots and runs, thick about a wound; and the raw flesh of a stump.
    if (vBlood > 0.01 || vCut > 0.02) {
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45);
        float spots = valueNoise2(at * 5.0 + 11.0) * 0.6 + valueNoise2(at * 17.0) * 0.4;
        float runs = valueNoise2(vec2((vRest.x - vRest.y) * 13.0, vRest.z * 2.2 + 40.0));
        float wet = max(vBlood, 0.0);
        float soaked = smoothstep(1.0 - 0.34 * wet, 1.05 - 0.32 * wet, spots * 0.75 + runs * 0.45);
        soaked = max(soaked, smoothstep(0.01, 0.25, vCut) * step(0.0, vBlood));
        vec3 blood = mix(vec3(0.175, 0.008, 0.008), vec3(0.085, 0.005, 0.005), spots);
        if (uDark.w > 0.5) blood = mix(vec3(0.040, 0.003, 0.006), vec3(0.018, 0.002, 0.004), spots);
        c = mix(c, blood, soaked * 0.92);
        rough = mix(rough, 0.22, soaked * 0.8);
        metal *= 1.0 - soaked;
        float open = smoothstep(0.35, 0.6, vCut);
        vec3 flesh = vBlood < 0.0 ? vec3(0.5, 0.46, 0.38) : mix(vec3(0.22, 0.012, 0.012), vec3(0.42, 0.10, 0.08), smoothstep(0.5, 0.75, valueNoise2(at * 60.0)));
        if (uDark.w > 0.5) flesh = mix(vec3(0.045, 0.004, 0.008), vec3(0.13, 0.05, 0.07), smoothstep(0.5, 0.75, valueNoise2(at * 60.0)));
        c = mix(c, flesh, open);
        if (vBlood >= 0.0) rough = mix(rough, 0.25, open);
    }
    // Burns: in patches that run together. Skin and cloth char in plates that split; embers in the splits while he is hot,
    // blood in them as he cools; and where the skin has come away, raw flesh, wet. Steel only blackens and blues.
    if (charred > 0.02) {
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45) + vDice * 31.0;
        float broad = valueNoise2(at * 4.3) * 0.65 + valueNoise2(at * 11.0 + 5.0) * 0.35;
        float fine = valueNoise2(at * 55.0) * 0.6 + valueNoise2(at * 130.0 + 9.0) * 0.4;
        // (Who lives through it, burnt two thirds at most, keeps much of his side's cloth, or nobody could tell whose he is.)
        float kept = cloth * (1.0 - smoothstep(0.68, 0.85, charred)) * step(heat, 0.01);
        float front = pow(charred, 0.6) * 1.65 - broad * 0.95 + 0.10 * (fine - 0.5) - 0.30 * kept;
        float burnt = smoothstep(0.10, 0.32, front);  // black
        float singed = smoothstep(-0.12, 0.14, front);  // scorched red and brown, ahead of it
        float flesh = step(0.0, vBlood) * (1.0 - metal) * (1.0 - smoothstep(0.3, 0.7, vGear));
        // What is too fine to be seen from here goes to its mean.
        float seen = uLod < 1.5 ? 1.0 - smoothstep(0.012, 0.05, length(fwidth(at))) : 0.0;
        vec2 bent = at + (vec2(valueNoise2(at * 21.0), valueNoise2(at * 21.0 + 40.0)) - 0.5) * 0.05;
        vec2 plate = plates(bent * vec2(30.0, 21.0));
        float split = (1.0 - smoothstep(0.02, 0.15, plate.x)) * smoothstep(0.30, 0.55, valueNoise2(at * 6.0 + 70.0) + 0.12);
        split = mix(0.12, split, seen) * burnt * (1.0 - metal);
        // Where the skin is gone: about one part in three, ragged, its rim curled and black.
        float bare = valueNoise2(at * 6.7 + 23.0) * 0.7 + valueNoise2(at * 19.0 + 3.0) * 0.3 + 0.06 * (fine - 0.5);
        float raw = smoothstep(0.58, 0.63, bare) * smoothstep(0.02, 0.25, front) * flesh * (1.0 - 0.75 * kept);
        float rim = smoothstep(0.51, 0.58, bare) * (1.0 - smoothstep(0.58, 0.63, bare)) * flesh;
        vec3 scorch = mix(c * mix(vec3(0.42, 0.27, 0.20), vec3(0.44, 0.42, 0.42), kept), mix(vec3(0.25, 0.060, 0.040), vec3(0.13, 0.05, 0.035), fine), flesh * vSkin * 0.8);
        c = mix(c, scorch, singed * 0.85);
        vec3 coal = mix(vec3(0.020, 0.016, 0.015), vec3(0.062, 0.050, 0.044), plate.y * 0.6 + fine * 0.4);
        coal = mix(coal, vec3(0.27, 0.255, 0.24), smoothstep(0.60, 0.85, valueNoise2(at * 9.0 + 60.0) * 0.7 + fine * 0.35) * 0.5 * (1.0 - heat));  // ash
        vec3 steel = c * 0.20 + mix(vec3(0.020, 0.024, 0.040), vec3(0.055, 0.030, 0.022), broad);
        c = mix(c, mix(coal, steel, metal), burnt * 0.96);
        c *= 1.0 - 0.6 * rim * burnt;
        rough = mix(rough, mix(0.62 + 0.3 * fine, 0.45, metal), burnt);
        // Raw: muscle in cords that run down him, dark blood pooled between them, a little fat.
        float cord = valueNoise2(vec2((vRest.x * 0.8 + vRest.y) * 105.0 + broad * 9.0, vRest.z * 13.0));
        vec3 meat = mix(vec3(0.055, 0.004, 0.005), vec3(0.215, 0.030, 0.024), mix(0.45, smoothstep(0.2, 0.8, cord), seen));
        meat = mix(meat, vec3(0.50, 0.27, 0.13), smoothstep(0.72, 0.86, fine) * 0.45 * seen);
        c = mix(c, meat, raw);
        // Blood: in the splits, and run down from the raw places over the black.
        float runs = valueNoise2(vec2((vRest.x - vRest.y) * 24.0, vRest.z * 2.6 + vDice * 50.0));
        float seep = max(split * (1.0 - 0.75 * heat), smoothstep(0.68, 0.76, runs + 0.40 * (bare - 0.5)) * burnt * 0.9) * flesh * (1.0 - raw);
        c = mix(c, vec3(0.095, 0.005, 0.005), seep);
        c = mix(c, vec3(0.012, 0.009, 0.008), split * (1.0 - flesh) * 0.8);
        float wet = max(raw, seep);
        rough = mix(rough, 0.12 + 0.2 * fine, wet);
        // The plates stand up from the splits, the skin from the flesh.
        if (seen > 0.01) {
            float high = (smoothstep(0.0, 0.30, plate.x) * 0.006 * burnt * (1.0 - raw) * (1.0 - metal) + rim * 0.005 - raw * 0.005 + (cord * raw * 0.004 + fine * 0.0025) * burnt) * seen;
            vec3 px = dFdx(vWorld), py = dFdy(vWorld), rx = cross(py, n), ry = cross(n, px);
            float det = dot(px, rx);
            vec3 slope = sign(det) * (dFdx(high) * rx + dFdy(high) * ry);
            n = normalize(max(abs(det), 1e-9) * n - clamp(slope, -abs(det) * 1.2, abs(det) * 1.2));
        }
        // Embers: they breathe, and go out first where he has cooled.
        float breath = 0.65 + 0.35 * sin(uTime * 2.3 + plate.y * 6.3 + broad * 9.0);
        float live = clamp(heat * 1.5 - 0.35 - 1.5 * abs(valueNoise2(at * 3.1 + 90.0) - 0.42) - 0.25 * plate.y, 0.0, 1.0) * split * (1.0 - 0.7 * raw);
        ember = mix(vec3(0.70, 0.055, 0.004), vec3(1.7, 0.42, 0.05), live * live) * live * breath;
        ember += vec3(0.55, 0.13, 0.015) * smoothstep(0.10, 0.16, front) * (1.0 - smoothstep(0.16, 0.22, front)) * smoothstep(0.45, 0.65, fine) * heat * (1.0 - metal);  // and the edge of it, eating on
    }
    float lit = uLod < 1.5 ? shadowAt(vWorld, n) : vShade;
    lit *= cloudShade(vWorld.xy);
    float facing = max(dot(n, kSun), 0.0);
    // The sun, warm; the sky above and the ground's light from below; a little of the viewer's own side, so that a man seen
    // against the sun still reads.
    // The same light the trees and stones stand in (lightOf), so that he belongs to the place: in the shade he is in the
    // shade. The farther off he is, the more of a light of his own he keeps, for finding him.
    float skyward = n.z * 0.5 + 0.5;
    vec3 own = (mix(vec3(0.27, 0.25, 0.22), vec3(0.47, 0.50, 0.55), skyward) + 0.13 * max(dot(n, eye), 0.0)) * kMenLight;
    vec3 place = lightOf(0.17 + 0.26 * skyward + 0.10 * max(dot(n, eye), 0.0), 0.0) * mix(0.82, 1.0, lit);
    vec3 light = kSunlight * 0.88 * facing * lit + mix(place, own, clamp(0.25 + 0.3 * uLod, 0.0, 0.85));
    vec3 h = normalize(kSun + eye);
    float gloss = mix(48.0, 6.0, rough);
    float shine = pow(max(dot(n, h), 0.0), gloss) * (1.0 - rough * 0.8) * lit * step(0.001, facing);
    vec3 base = c;
    c = c * light + shine * mix(vec3(0.25), base * 1.8, metal) * kSunlight;
    // His outline a shade darker: it parts him from the grass and from the next man.
    float edge = 1.0 - max(dot(normalize(vNormal), eye), 0.0);
    c *= 1.0 - 0.5 * (1.0 - 0.8 * min(vLed, 1.0)) * smoothstep(0.55, 1.0, edge);
    c += ember;
    // Under his lord's eye: a rim of firelight, as from a torch held up behind him, and its glint on his steel.
    if (vLed > 0.01) {
        float waver = 0.86 + 0.14 * sin(uTime * 3.1 + vDice * 6.3) * sin(uTime * 1.9 + vDice * 11.0);
        float rimmed = smoothstep(0.50, 0.88, edge) * (0.45 + 0.55 * smoothstep(-0.4, 0.5, n.z));
        float glint = metal * pow(max(dot(n, normalize(vec3(eye.xy * 0.5, 0.75))), 0.0), 24.0);
        vec3 gold = vec3(1.05, 0.60, 0.16) * (1.0 - 0.25 * kNight);
        c = mix(c, gold, min(vLed * waver * (1.15 * rimmed + 0.55 * glint), 0.9));  // (laid over, not added: gold on blue cloth would be lilac)
    }
    c += (c * vec3(0.95, 0.4, 0.08) + vec3(0.07, 0.025, 0.0)) * vWarm * 0.55;  // (his own light is bright enough)
    // His eyes: two cold lights, and their light on his face; seen from far off, the more so by night.
    float lights = 0.0;
    if (uDark.w < -0.5) {
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45);
        float vein = abs(valueNoise2(at * 3.3 + 7.0) - 0.5) + 0.35 * abs(valueNoise2(at * 9.0) - 0.5);
        c += vec3(0.16, 0.62, 1.0) * (1.0 - smoothstep(0.015, 0.075, vein)) * (1.1 + 0.35 * sin(uTime * 2.3 + vRest.z * 2.0));
    }
    if (uDark.w > 0.5 && uDark.w < 1.5 && vRest.x > uDark.x - 0.06) {
        float wide = 0.013 + 0.00050 * close;
        float off = min(length(vec2(vRest.y - uDark.y, vRest.z - uDark.z)), length(vec2(vRest.y + uDark.y, vRest.z - uDark.z)));
        float flick = 0.9 + 0.1 * sin(uTime * 1.7 + vDice * 40.0);
        lights = (1.0 - smoothstep(wide * 0.55, wide, off)) * flick;
        c += vec3(0.05, 0.30, 0.55) * exp(-off * off / (wide * wide * 7.0)) * (0.30 + 0.45 * kNight) * flick;
        c = mix(c, vec3(0.62, 1.25, 1.75) * (0.85 + 0.35 * kNight), lights);
    }
    if (uHide.x > 3.5 && uHide.x < 4.5 && uDark.w < 0.5 && uLod < 1.5) {  // (a spider's own eyes: small, wet and many)
        float near = eyeOff();
        c = mix(c, vec3(0.09, 0.006, 0.004) + vec3(0.9, 0.45, 0.35) * pow(max(dot(n, h), 0.0), 30.0), 1.0 - smoothstep(uEyeSize * 0.7, uEyeSize, near));
    }
    if (uDark.w > 2.5) {
        float wide = uEyeSize + 0.00055 * close, off = eyeOff();
        float flick = 0.9 + 0.1 * sin(uTime * 1.7 + vDice * 40.0);
        lights = (1.0 - smoothstep(wide * 0.60, wide, off)) * flick;
        c += vec3(0.05, 0.30, 0.55) * exp(-off * off / (wide * wide * 7.0)) * (0.35 + 0.45 * kNight) * flick;
        c = mix(c, vec3(0.62, 1.25, 1.75) * (0.85 + 0.35 * kNight), lights);
    }
    if (vSelected > 0.5) c = c * 1.15 + uTeam * 0.12;
    oColor = vec4(mix(c, uwSky(), vFog * (1.0 - 0.7 * lights)), 1.0);
}
)";
inline const char* kLandDepthFs = R"(
in vec3 vWorld;
void main() {
    if (holed(vWorld.xy)) discard;  // (as kTerrainCutFs: the fine land casts there)
}
)";
inline const char* kDepthFs = R"(
void main() {}
)";
// The same for the scenery's meshes, which dissolve in and out (kMeshFs).
inline const char* kMeshDepthFs = ILLYRIA_SCENERY_FS R"(
void main() {
    if (dissolved()) discard;
}
)";

// ---------------------------------------------------------------- trees and bushes
// Near the camera a tree is its mesh (foliage.h): trunk, boughs and sprays of leaves cut out of the leaf atlas. Beyond
// that it is one card wearing a picture of that mesh (renderer_trees.cpp), taken from the height the camera sees it from.
// The two cross-fade by a screen dither over a few metres: nothing swaps in a frame.
#define ILLYRIA_TREE_VS R"(
uniform vec2 uNear;      // metres from the eye: the mesh alone up to x, the picture alone from y
uniform float uOaks;     // the first kind that sheds its leaves (the pines come before it); the bushes come after them
flat out float vNear;    // how much of the mesh shows here, 0 to 1
flat out vec4 vSeason;   // autumn, drought, snow on it; and a die of its own, 0 to 1
float meshShown(vec3 at) { return uLod < -0.5 ? 0.0 : 1.0 - smoothstep(uNear.x, uNear.y, distance(uEye, at)); }
vec4 seasonAt(vec2 at, float kind) {
    vec4 climate = climateAt(at);
    float sheds = step(uOaks - 0.5, kind);
    return vec4(climate.g * sheds, climate.b * mix(0.45, 1.0, sheds), snowLying(climate.r), hash12(floor(at * 2.0)));
}
)"
#define ILLYRIA_TREE_FS R"(
flat in float vNear;
flat in vec4 vSeason;
// A leaf's light: it goes through as well as on, so the side away from the sun glows a little instead of going black.
vec4 leafColor(vec3 albedo, vec3 n, vec3 world, float leaf) {
    float d = dot(n, kSun);
    float sun = mix(max(d, 0.0), max(d * 0.72 + 0.28, 0.0) + 0.16 * max(-d, 0.0), leaf) * shadowAt(world, n) * cloudShade(world.xy);
    vec3 light = lightOf(0.26 + 0.13 * n.z, 0.85 * sun) * (1.0 - 0.18 * kWet);
    // Seen against the sun it is lit from behind, warm and yellow. Its own crown shades the side we see, so whether the sun
    // reaches it is asked a little way out toward the sun.
    if (leaf > 0.5 && uCamDist < 420.0) {
        vec3 look = normalize(world - uEye);
        float against = clamp(0.5 + 0.5 * dot(look, kSun) / max(length(look.xy) * length(kSun.xy), 0.2), 0.0, 1.0);
        float through = against * against * (0.35 + 0.65 * max(-d, 0.0)) * (1.0 - smoothstep(260.0, 420.0, uCamDist));
        if (through > 0.02) light += kSunlight * vec3(1.15, 1.0, 0.35) * through * 0.75 * sunTap(world + kSun * 2.6) * cloudShade(world.xy);
    }
    vec2 cell = world.xy / uCellSize;
    vec3 c = albedo * (light + fireGlow(world, n) * (1.0 + 0.4 * leaf));
    if (all(greaterThanEqual(cell, vec2(0.0))) && all(lessThanEqual(cell, vec2(uCells))) && world.z < uWater) c = mix(c, vec3(0.1, 0.25, 0.32) * kDay, clamp((uWater - world.z) * 0.6, 0.0, 0.8));
    return vec4(underwaterApply(throughAir(c, world, 1.0), world), 1.0);
}
// q: across the tree from its axis (-1..1) and up it (0..1). `own` its colour before its tint; leaf: 1 leaf, 0 bark.
vec4 treeColor(vec3 own, vec3 tint, vec3 n, vec2 q, float leaf, vec3 world) {
    // A tree alight (renderer_fire.cpp: the tint's green below zero is how far it is burnt, its red the tone): the crown
    // is eaten from the outside in, ragged, to the bare trunk; what is left chars toward the edge of what is gone, and
    // that edge burns.
    if (tint.g < 0.0) {
        float burnt = -tint.g;
        float axis = abs(q.x);
        float ragged = valueNoise2(q * vec2(4.0, 11.0) + world.xy * 0.13) * 0.7 + valueNoise2(q * vec2(11.0, 27.0)) * 0.3;
        float keep = max(1.2 - burnt * 1.1 + (ragged - 0.5) * 0.5, 0.075 + 0.03 * ragged);
        if (axis > keep) discard;
        float alive = smoothstep(0.02, 0.12, burnt) * (1.0 - smoothstep(0.92, 1.0, burnt));
        float edge = smoothstep(keep - 0.26, keep - 0.02, axis) * step(0.11, axis) * alive;
        float charred = clamp(smoothstep(keep - 0.6, keep - 0.12, axis) + smoothstep(0.35, 0.9, burnt), 0.0, 1.0);
        vec4 c = leafColor(mix(own * tint.r, vec3(0.03, 0.027, 0.025), charred), n, world, 0.0);
        float flicker = 0.75 + 0.25 * sin(uTime * 9.0 + q.y * 23.0 + world.x);
        // Fire through the whole of what is left of the crown: boughs glowing in patches that shift as they burn.
        float spots = smoothstep(0.62, 0.8, valueNoise2(q * vec2(7.0, 19.0) + vec2(world.x * 0.3, -uTime * 0.6))) * step(0.1, axis) * charred * alive;
        // (Not a flat sheet of it: each needle or leaf burns by its own brightness, cracked with char, hottest at the very rim.)
        float grit = valueNoise2(world.xy * 9.0 + world.z * vec2(7.0, 11.0)) * 0.6 + valueNoise2(world.yx * 23.0 + world.z * 17.0) * 0.4;
        float leafy = clamp(dot(own, vec3(1.4, 2.4, 0.8)), 0.25, 1.0);
        float glow = max(edge * edge, spots * 0.7) * smoothstep(0.28, 0.72, grit + 0.25 * edge) * leafy;
        c.rgb = mix(c.rgb, mix(vec3(0.70, 0.11, 0.01), vec3(1.1, 0.50, 0.10), glow * smoothstep(0.45, 0.8, grit)), glow * flicker);
        return c;
    }
    vec3 c = own * tint;
    // Leaves turn with the climate, each tree its own gold, orange or rust; needles only parch.
    float lum = dot(own, vec3(0.30, 0.59, 0.11));
    vec3 turned = vSeason.w < 0.4 ? vec3(2.15, 1.42, 0.32) : vSeason.w < 0.75 ? vec3(2.10, 0.98, 0.28) : vec3(1.80, 0.60, 0.30);
    c = mix(c, turned * lum, vSeason.x * leaf * step(0.12, vSeason.w));  // (one in eight has not turned yet)
    c = mix(c, vec3(1.45, 1.12, 0.45) * lum, vSeason.y * leaf * (0.35 + 0.5 * vSeason.w));
    // Snow on the boughs: on what looks up, in clumps, thicker toward the top.
    if (vSeason.z > 0.02) {
        float clump = valueNoise2(q * vec2(13.0, 58.0) + vSeason.w * 40.0) * 0.7 + valueNoise2(q * vec2(5.0, 15.0) + 9.0) * 0.3;
        float on = smoothstep(0.62, 0.30, clump + (1.0 - vSeason.z) * 0.75 - 0.30 * n.z - 0.12 * q.y);
        c = mix(c, vec3(0.82, 0.86, 0.92), on * 0.92 * smoothstep(0.08, 0.2, q.y));
    }
    return leafColor(c, n, world, leaf);
}
// Bark: furrows running up it, broken into plates, moss in patches. p: round the trunk and up it, in the mesh's units.
vec3 barkTone(vec3 col, vec2 p, out float relief) {
    float f = valueNoise2(vec2(p.x * 120.0, p.y * 9.0)), g = valueNoise2(vec2(p.x * 260.0 + 3.0, p.y * 30.0));
    relief = f - 0.5;
    if (min(col.r, col.b) > 0.55) return col * mix(1.0, 0.25, smoothstep(0.66, 0.72, valueNoise2(vec2(p.x * 14.0, p.y * 70.0)))) * (0.92 + 0.16 * g);  // a birch's: pale, with dark dashes across
    col *= 0.62 + 0.55 * smoothstep(0.25, 0.75, f) + 0.2 * (g - 0.5);
    return mix(col, col * vec3(0.85, 1.05, 0.75), smoothstep(0.62, 0.85, valueNoise2(p * 40.0 + 9.0)) * 0.5);
}
)"

// The mesh, for the trees gathered round the camera (Renderer::gatherNearTrees).
inline const char* kTreeVs = ILLYRIA_SCENERY_VS ILLYRIA_TREE_VS R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 7) in vec2 aUv;
uniform vec3 uExtents[16];  // per kind: half width, top, sway
uniform float uKind;
out vec3 vColor;
out vec3 vNormal;
out vec3 vWorld;
out vec3 vObj;
out vec3 vTint;
out vec2 vUv;
flat out float vHalf;
void main() {
    float lod = sceneryShown(iPos.xy);
    vNear = meshShown(iPos);
    if (iScale.x <= 0.0 || lod < 0.02 || vNear <= 0.0) { gl_Position = kCulled; return; }
    vLod = lod;
    vec3 extent = uExtents[int(uKind + 0.5)];
    vec3 world = iPos + rotate(iQuat, aPos * iScale);
    if (rotate(iQuat, vec3(0.0, 0.0, 1.0)).z > 0.999) {
        world.xy += crownSway(aPos.z, extent.z);
        // Each spray stirs by itself as well.
        if (aUv.x >= 0.0) world += vec3(sin(uTime * 2.3 + world.x * 1.7 + world.z), cos(uTime * 2.7 + world.y * 1.9), sin(uTime * 3.1 + world.x + world.y)) * 0.018 * smoothstep(0.0, 0.4, aPos.z);
    }
    vColor = aColor;
    vNormal = normalize(rotate(iQuat, aNormal / iScale));
    vWorld = world;
    vObj = aPos;
    vTint = iTint;
    vUv = aUv;
    vHalf = extent.x;
    vSeason = seasonAt(iPos.xy, uKind);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kTreeFs = ILLYRIA_SCENERY_FS ILLYRIA_TREE_FS R"(
in vec3 vColor;
in vec3 vNormal;
in vec3 vWorld;
in vec3 vObj;
in vec3 vTint;
in vec2 vUv;
flat in float vHalf;
uniform sampler2D uLeaves;
out vec4 oColor;
void main() {
    vec4 t = texture(uLeaves, vUv);
    if (vUv.x >= 0.0 && t.a < 0.5) discard;
    if (dissolved() || hash12(gl_FragCoord.xy + 17.0) >= vNear) discard;
    vec3 n = normalize(vNormal), c = vColor;
    float leaf = vUv.x >= 0.0 ? 1.0 : 0.0;
    if (leaf > 0.5) {
        c *= t.rgb / 0.7;
        n = normalize(n + (t.g - 0.7) * vec3(0.5, 0.5, 0.3));
    } else if (vUv.x > -1.5) {
        float relief;
        c = barkTone(c, vec2(atan(vNormal.y, vNormal.x) * 0.05, vObj.z), relief);
        n = normalize(n + vec3(-vNormal.y, vNormal.x, 0.0) * relief * 0.7);
    }
    oColor = treeColor(c, vTint, n, vec2(length(vObj.xy) / vHalf, vObj.z), leaf, vWorld);
}
)";
inline const char* kTreeDepthFs = ILLYRIA_SCENERY_FS R"(
flat in float vNear;
in vec2 vUv;
uniform sampler2D uLeaves;
void main() {
    if (vUv.x >= 0.0 && texture(uLeaves, vUv).a < 0.5) discard;
    if (dissolved() || hash12(gl_FragCoord.xy + 17.0) >= vNear) discard;
}
)";

// The picture. Each kind has a row's worth of cells: kBoardTurns sides of it by kBoardLifts heights of the eye (0, 30 and 60
// degrees up). A tree always shows one of its sides, or that mirrored; the card stands as the picture was taken, turned to
// the camera and tipped back by the picture's own height, so its foot stays on the ground and it reads as round from above.
// Between two heights the two pictures dither into each other. In the sun's map the card faces the sun instead, set back a
// little along its rays so that a tree's shadow falls on its own far side and not across its face.
// Per vertex: across and up the card (-1..1), and which of the two heights it is. iKind: which kind (into uExtents).
#define ILLYRIA_BOARD_VS R"(
layout(location = 0) in vec4 aCard;
layout(location = 7) in float iKind;
uniform vec3 uExtents[16];  // half width, top and the crowns' sway
uniform vec2 uAtlasCells;   // columns and rows of the atlas
out vec2 vUv;
out vec2 vCard;  // across the card from the tree's axis (-1..1), and up it (0..1)
out vec3 vWorld;
out vec3 vRight;
out vec3 vToward;
out vec3 vUp;
out vec3 vTint;
flat out float vMix;  // how much of this height's picture shows; below zero: the complement of the other's
void main() {
    int k = int(iKind + 0.5);
    vec3 board = uExtents[k];
    float lod = sceneryShown(iPos.xy);
    // Seen from the camera, how many pixels tall it stands: too small to see, it dissolves away (the land's canopy, shaded
    // from the same trees, stands in).
    float px = iScale.z / (distance(uEye, iPos) * uPxScale);
    lod *= smoothstep(1.5, 4.0, px);
    vNear = meshShown(iPos);
    // (A tree stands along its own up: straight, but for one that has burnt and is coming down, renderer_fire.cpp.)
    vec3 axis = rotate(iQuat, vec3(0.0, 0.0, 1.0));
    float halfWidth = board.x * iScale.x, halfTop = board.y * iScale.z * 0.5;
    vec3 centre = iPos + axis * halfTop;
    if (iScale.x <= 0.0 || lod < 0.02 || vNear >= 1.0 || outOfView(centre, max(halfWidth, halfTop) * 1.5)) { gl_Position = kCulled; return; }
    vLod = lod;
#ifdef SUN_VIEW
    vec3 toEye = kSun;
    centre -= kSun * halfWidth * 0.8;
#else
    vec3 toEye = uEye - centre;
#endif
    vec2 flat2 = normalize(toEye.xy + vec2(1e-4, 0.0));
    float lift = clamp(atan(toEye.z, length(toEye.xy)) / 0.5235988, 0.0, 2.0);
    float low = min(floor(lift), 1.0), share = smoothstep(0.38, 0.62, lift - low);
    float shot = low + aCard.z;
    vMix = aCard.z < 0.5 ? 1.0 - share : -share;
    if (aCard.z < 0.5 ? share >= 1.0 : share <= 0.0) { gl_Position = kCulled; return; }
    float e = shot * 0.5235988, ce = cos(e), se = sin(e);
    vec3 d = vec3(flat2, 0.0), right = vec3(-d.y, d.x, 0.0);
    vec3 up = axis * ce - d * se;
    float die = hash12(floor(iPos.xy * 2.0) + 7.0), mirror = die < 0.5 ? 1.0 : -1.0, turn = fract(die * 2.0) < 0.5 ? 0.0 : 1.0;
    float halfUp = halfTop * ce + halfWidth * se;
    vec3 world = centre + right * (aCard.x * halfWidth) + up * (aCard.y * halfUp);
    float height = clamp(dot(world - iPos, axis) / (halfTop * 2.0), 0.0, 1.0);
    world.xy += crownSway(height, board.z);
    float cell = iKind * 6.0 + turn * 3.0 + shot;
    vec2 at = vec2(mod(cell, uAtlasCells.x), floor(cell / uAtlasCells.x));
    vUv = (at + vec2(aCard.x * mirror, aCard.y) * 0.5 + 0.5) / uAtlasCells;
    vCard = vec2(aCard.x, aCard.y * 0.5 + 0.5);
    vWorld = world;
    vRight = right * mirror;
    vToward = d * ce + axis * se;
    vUp = up;
    vTint = iTint;
    vSeason = seasonAt(iPos.xy, iKind);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)"
inline const char* kBoardVs = ILLYRIA_SCENERY_VS ILLYRIA_TREE_VS ILLYRIA_BOARD_VS;
inline const char* kBoardSunVs = "#define SUN_VIEW 1\n" ILLYRIA_SCENERY_VS ILLYRIA_TREE_VS ILLYRIA_BOARD_VS;
#define ILLYRIA_BOARD_CUT R"(
flat in float vMix;
// Whether the picture has the tree at uv. Its smaller mipmaps average leaf with gap, so the test eases with them, or a wood
// would thin out with distance.
bool cutAway(float alpha, vec2 uv) {
    vec2 d = fwidth(uv) * vec2(textureSize(uAlbedo, 0));
    return alpha * (1.0 + 0.3 * clamp(log2(max(d.x, d.y)), 0.0, 4.0)) < 0.5;
}
bool otherShown() {  // by the mesh, or the picture from the other height
    float h = hash12(gl_FragCoord.xy + 41.0);
    return hash12(gl_FragCoord.xy + 17.0) < vNear || (vMix >= 0.0 ? h >= vMix : 1.0 - h > -vMix);
}
)"
inline const char* kBoardFs = ILLYRIA_SCENERY_FS ILLYRIA_TREE_FS R"(
uniform sampler2D uAlbedo;  // the pictures: colour, and 1 in alpha where the tree is
)" ILLYRIA_BOARD_CUT R"(
in vec2 vUv;
in vec2 vCard;
in vec3 vWorld;
in vec3 vRight;
in vec3 vToward;
in vec3 vUp;
in vec3 vTint;
uniform sampler2D uBoardNormal;  // across, up and toward the viewer, as 0..1; alpha: 1 leaf, 0 bark
out vec4 oColor;
void main() {
    vec4 t = texture(uAlbedo, vUv);
    if (cutAway(t.a, vUv) || dissolved() || otherShown()) discard;
    vec4 nb = texture(uBoardNormal, vUv);
    vec3 b = nb.xyz * 2.0 - 1.0;
    oColor = treeColor(t.rgb, vTint, normalize(vRight * b.x + vUp * b.y + vToward * b.z), vCard, nb.a, vWorld);
}
)";
// The same for the sun's shadow map.
inline const char* kBoardDepthFs = ILLYRIA_SCENERY_FS R"(
flat in float vNear;
in vec2 vUv;
uniform sampler2D uAlbedo;
)" ILLYRIA_BOARD_CUT R"(
void main() {
    if (cutAway(texture(uAlbedo, vUv).a, vUv) || dissolved() || otherShown()) discard;
}
)";
// A tree mesh as one of its pictures (uBakeBox: half width, half height of the picture, half the mesh's height, depth;
// uBakeTurn: cosine and sine of the side, and of the height of the eye): its unlit colour, and its normal in the picture's
// own frame, since the cards are lit as the meshes are.
inline const char* kBoardBakeVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 7) in vec2 aUv;
uniform vec4 uBakeBox;
uniform vec4 uBakeTurn;
out vec3 vColor;
out vec3 vNormal;
out vec3 vPos;
out vec3 vOwn;
out vec2 vUv;
// (Not used here, but a browser will not link the pieces shared with the trees without them.)
flat out float vLod;
flat out float vNear;
flat out vec4 vSeason;
void main() {
    vLod = 1.0, vNear = 1.0, vSeason = vec4(0.0);
    vec3 right = vec3(uBakeTurn.xy, 0.0), d = vec3(uBakeTurn.y, -uBakeTurn.x, 0.0);
    vec3 toward = d * uBakeTurn.z + vec3(0.0, 0.0, uBakeTurn.w), up = vec3(0.0, 0.0, uBakeTurn.z) - d * uBakeTurn.w;
    vec3 p = aPos - vec3(0.0, 0.0, uBakeBox.z);
    vColor = aColor;
    vNormal = vec3(dot(aNormal, right), dot(aNormal, up), dot(aNormal, toward));
    vOwn = aNormal;
    vPos = aPos;
    vUv = aUv;
    gl_Position = vec4(dot(p, right) / uBakeBox.x, dot(p, up) / uBakeBox.y, -dot(p, toward) / uBakeBox.w, 1.0);
}
)";
inline const char* kBoardBakeFs = ILLYRIA_SCENERY_FS ILLYRIA_TREE_FS R"(
in vec3 vColor;
in vec3 vNormal;
in vec3 vPos;
in vec3 vOwn;
in vec2 vUv;
uniform sampler2D uLeaves;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oNormal;
void main() {
    vec4 t = texture(uLeaves, vUv);
    vec3 c = vColor;
    float leaf = vUv.x >= 0.0 ? 1.0 : 0.0;
    if (leaf > 0.5) {
        if (t.a < 0.5) discard;
        c *= t.rgb / 0.7;
    } else if (vUv.x > -1.5) {
        float relief;
        c = barkTone(c, vec2(atan(vOwn.y, vOwn.x) * 0.05, vPos.z), relief);
    }
    oColor = vec4(c, 1.0);
    oNormal = vec4(normalize(vNormal) * 0.5 + 0.5, leaf);
}
)";
#undef ILLYRIA_TREE_VS
#undef ILLYRIA_TREE_FS
#undef ILLYRIA_BOARD_VS
#undef ILLYRIA_BOARD_CUT
#undef ILLYRIA_SCENERY_VS
#undef ILLYRIA_SCENERY_FS

// ---------------------------------------------------------------- water
// The water surface per terrain sample (rivers slope downhill); a mesh of
// the wet cells only.
inline const char* kWaterVs = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aChunk;  // the close-up land: per instance, the chunk's corner (else 0)
uniform sampler2D uWaterTex;  // R32F per sample; very negative where dry
out vec3 vWorld;
float waterTexel(vec2 c) { return texelFetch(uWaterTex, texCell(c, uCells), 0).r; }
void main() {
    // The cell's wet corners decide its surface; dry corners borrow it.
    vec2 pos = aPos + aChunk;
    vec2 c = floor(pos / uCellSize + 0.5);
    float w = waterTexel(c);
    if (w < -1000.0) {
        float best = -1e9;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) best = max(best, waterTexel(c + vec2(dx, dy)));
        // Nowhere near water (the close-up land draws whole chunks): far below, discarded.
        w = best < -1000.0 ? -1.0e4 : best;
    }
    vWorld = vec3(pos, w);
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";
inline const char* kWaterFs = R"(
in vec3 vWorld;
uniform sampler2D uFlow;  // RG8: downstream direction per terrain sample (0.5 = still)
uniform sampler2D uWaterTex;  // R32F water surface per sample; very negative where dry
)" ILLYRIA_SHORE R"(// What a fight does to the water (game/src/battle_water.cpp, renderer_water.cpp): the rings spreading from whatever
// wades or falls in, and the blood in it. Short lists, nearest the view; uWaterFx.xy says how many of each, and
// uRingBox / uDyeBox the ground they can touch (min xy, max xy): water outside them does none of the work.
#define MAX_RIPPLES 48
#define MAX_DYE 40
uniform vec4 uRipple[MAX_RIPPLES];  // x, y, seconds since it began, size (0.2 a foot .. 2.6 a stone)
uniform vec4 uDye[MAX_DYE];         // x, y, radius (m), strength
uniform vec4 uWaterFx;
uniform vec4 uRingBox, uDyeBox;
bool inBox(vec2 p, vec4 box) { return p.x > box.x && p.y > box.y && p.x < box.z && p.y < box.w; }
out vec4 oColor;
// The rings over p: xy the slope they give the surface, z their height (crest +, trough -), each a short train of
// crests behind a front that runs outward and dies away.
vec3 ripples(vec2 p) {
    vec3 acc = vec3(0.0);
    for (int i = 0; i < MAX_RIPPLES; ++i) {
        if (float(i) >= uWaterFx.x) break;
        vec4 r = uRipple[i];
        vec2 d = p - r.xy;
        float front = 0.1 * r.w + (0.8 + 0.3 * r.w) * r.z;
        float dd = dot(d, d);
        if (dd > (front + 0.4) * (front + 0.4)) continue;
        float dist = sqrt(dd);
        float life = 1.4 + 1.3 * r.w;
        float fade = 1.0 - r.z / life;
        float wl = 0.2 + 0.14 * r.w;
        float behind = front - dist;
        float env = smoothstep(-0.5 * wl, 0.0, behind) * exp(-max(behind, 0.0) / (wl * 1.5));
        float amp = min(0.3 + 0.75 * r.w, 1.3) * fade * fade * env;  // (a foot's ring still reads)
        float ph = behind / wl * 6.2832;
        acc.xy += d / max(dist, 1e-3) * (-cos(ph) * amp);
        acc.z += sin(ph) * amp;
    }
    return acc;
}
// How red the water is at p: the clouds of blood, pulled about by the eddies and drawn out along the current, in
// threads and curls and not in discs.
float bloodIn(vec2 p, vec2 dir, float speed, float t) {
    vec2 w = vec2(valueNoise2(p * 0.4 + vec2(t * 0.11, -t * 0.07)), valueNoise2(p * 0.4 + vec2(-t * 0.09, t * 0.1) + 17.3)) - 0.5;
    vec2 w2 = vec2(valueNoise2(p * 1.2 + vec2(t * 0.23, t * 0.19) + 5.1), valueNoise2(p * 1.2 - vec2(t * 0.21, t * 0.17) + 9.7)) - 0.5;
    vec2 q = p + w * 2.4 + w2 * 0.8;
    float stretch = speed > 0.05 ? 1.9 : 1.0;
    float k = 0.0;
    for (int i = 0; i < MAX_DYE; ++i) {
        if (float(i) >= uWaterFx.y) break;
        vec4 d = uDye[i];
        vec2 o = q - d.xy;
        float al = dot(o, dir) / stretch, ac = dot(o, vec2(-dir.y, dir.x));
        float rr = (al * al + ac * ac) / (d.z * d.z);
        if (rr > 5.0) continue;
        k += d.w * exp(-rr * 1.3);
    }
    // Threads and curls in it: thick here, thin there, with finer filaments across.
    float f1 = valueNoise2(q * 1.7 + vec2(t * 0.3, t * 0.13)), f2 = valueNoise2(q * 4.6 - vec2(t * 0.37, t * 0.21) + 3.3);
    return k * (0.2 + 1.2 * f1 * f1 + 0.55 * (1.0 - abs(2.0 * f2 - 1.0)));
}
// The current at p: xy the slope of the ripples it draws out along itself, z the long streaks it combs foam and light into. Worked in
// squares of 9 m, each with the one direction and its own drifting, stretched noise, the four about p blended: stretched along a
// direction that turned from pixel to pixel the noise sheared into combs of parallel lines wherever the river bent.
vec3 current(vec2 p, float px, float t) {
    vec2 g = p / 9.0 - 0.5, i = floor(g), f = smoothstep(0.22, 0.78, g - i);  // (blended over the middle half: most of the water is in one square or two)
    vec3 acc = vec3(0.0);
    float sum = 1e-4;
    for (int k = 0; k < 4; ++k) {
        vec2 o = vec2(k & 1, k >> 1);
        float w = (o.x > 0.5 ? f.x : 1.0 - f.x) * (o.y > 0.5 ? f.y : 1.0 - f.y);
        if (w < 0.05) continue;
        vec2 c = i + o, at = (c + 0.5) * 9.0;
        vec2 d = texture(uFlow, at / (uCells * uCellSize)).rg * 2.0 - 1.0;
        float l = length(d);
        if (l < 0.1) continue;
        d /= l;
        vec2 r = p - at, e = vec2(-d.y, d.x), q = vec2(dot(r, d), dot(r, e)) + vec2(hash12(c + 3.0), hash12(c + 9.0)) * 60.0;
        const vec2 A = vec2(0.42, 1.0), B = vec2(1.15, 2.3), C = vec2(3.2, 5.6);
        vec2 sl = noised2((q - vec2(t * 1.25, 0.0)) * A).yz * A * 0.17;
        if (px < 0.5) sl += noised2((q - vec2(t * 1.6, 0.0)) * B + 7.0).yz * B * 0.075;
        if (px < 0.06) sl += noised2((q - vec2(t * 1.9, 0.0)) * C + 3.0).yz * C * 0.024 * (1.0 - smoothstep(0.02, 0.06, px));
        acc += vec3(d * sl.x + e * sl.y, valueNoise2((q - vec2(t * 1.35, 0.0)) * vec2(0.17, 1.5)) * 0.65 + valueNoise2((q - vec2(t * 1.35, 0.0)) * vec2(0.40, 3.7) + 5.0) * 0.35) * w;
        sum += w * w;
    }
    return vec3(acc.xy, acc.z) / sqrt(sum) * vec3(1.0, 1.0, sqrt(sum));  // (the slopes keep their strength where squares are averaged)
}
void main() {
    vec2 p = vWorld.xy;
    if (vWorld.z < -5000.0) discard;
    if (uWrap > 0.5 && detailWeight(p) <= hash12(floor(gl_FragCoord.xy)) * 0.92) discard;  // the close-up land's, cross-fading
    float dist = distance(uEye, vWorld), px = uPxScale * dist;
    vec2 flow = texture(uFlow, p / (uCells * uCellSize)).rg * 2.0 - 1.0;
    float speed = length(flow);
    vec2 dir = speed > 0.05 ? flow / speed : vec2(1.0, 0.0);
    float sea = seaWeight(vWorld.z), river = smoothstep(0.08, 0.4, speed) * (1.0 - sea);
    float energy = shoreEnergy(vWorld.z, speed > 0.12 ? speed : 0.0), clock = waveClock(p, energy);
    // How deep it is, and where it ends (shoreAt: the land beside it draws by the same rule). Well out from the shore the bed alone.
    float depth = vWorld.z - groundZ(p), still = depth, grad = 1e-3, down = depth;  // (no edge near; `down`: how deep the eye looks into it)
    bool shoal = depth < 0.9;
    if (!shoal) {
        vec2 c = floor(p / uCellSize);
        for (int k = 0; k < 4; ++k) shoal = shoal || texelFetch(uWaterTex, texCell(c + vec2(k & 1, k >> 1), uCells), 0).r < -1000.0;
    }
    if (shoal) {
        Shore s = shoreAt(p);
        s.depth += swash(p, energy, clock);
        // The bed seen through here lies further on, and may be under water where this spot of the surface is not (a steep beach
        // looked at from the land): then there is water before it all the same, or the bed would show bare.
        vec3 look = uEye - vWorld;
        if (s.depth < 0.45 && down > 0.03 && look.z > 0.0) {
            vec2 on = look.xy / max(look.z, 0.12 * length(look.xy)), q = p;
            for (int k = 0; k < 3; ++k) q = p - on * clamp(vWorld.z - groundZ(q), 0.0, 1.5);
            Shore b = shoreAt(q);
            b.depth += swash(q, energy, clock);
            if (b.depth > s.depth) s = b, down = max(down, vWorld.z - groundZ(q));
        }
        still = mix(s.still, max(depth, s.still), smoothstep(0.4, 0.9, s.still)), depth = still + s.depth - s.still, grad = s.grad;
        // (Where a beach drops off steeply the edge's rule has it thin while the bed is a metre under: it is as thick as it is deep.)
        down = max(still, down * smoothstep(0.02, 0.30, depth));
        if (depth <= 0.0) discard;
    }
    // Its waves: a river's drawn out along the current, a lake's and the sea's their own (seaChop, the far water's too).
    vec3 run = river > 0.0 ? current(p, px, uTime) : vec3(0.0);
    vec2 slope = run.xy * river * (0.75 + 0.6 * (1.0 - smoothstep(0.2, 0.9, still)));  // (livelier over the riffles)
    if (river < 1.0) slope += (sea > 0.0 ? mix(seaChop(p, px, uTime) * 0.5, seaWaves(p, px, uTime), sea) : seaChop(p, px, uTime) * 0.5) * (1.0 - river);
    slope *= smoothstep(-0.1, 0.5, depth);  // (a film over the sand has none)
    if (kRain > 0.0 && px < 0.12) slope += (vec2(valueNoise2(p * 9.0 + uTime * 5.0), valueNoise2(p * 9.0 + 31.0 - uTime * 5.0)) - 0.5) * 0.35 * kRain;
    vec2 br = breakers(p, still, energy, clock);
    vec3 rings = uWaterFx.x > 0.5 && inBox(p, uRingBox) ? ripples(p) : vec3(0.0);
    vec3 n = normalize(vec3(-slope - rings.xy * 0.6, 1.0));
    vec3 v = normalize(uEye - vWorld);
    // What it is made of; and the blood in it: red where it is thin, dark where it is thick, and thick enough it hides the bed.
    vec3 body = waterBody(down, sea, river);
    if (sea > 0.0) body *= mix(1.0, (0.82 + 0.36 * valueNoise2(p / 210.0 + 4.0)) * (0.92 + 0.16 * valueNoise2(p / 47.0)), sea);  // (farSea's patches)
    body *= 1.0 + 0.5 * river * (run.z - 0.5) + 0.8 * br.y;  // (threads of silt in the stream; light through a crest)
    float cover = waterCover(sea > 0.0 ? mix(down, max(down, 12.0), smoothstep(2.5, 7.0, down) * sea) : down, v.z, sea, river);
    float blood = uWaterFx.y > 0.5 && inBox(p, uDyeBox) ? 1.0 - exp(-1.25 * bloodIn(p, dir, speed, uTime)) : 0.0;
    body = mix(body, mix(vec3(0.30, 0.030, 0.026), vec3(0.115, 0.006, 0.008), blood), min(blood * 1.25, 0.96));
    cover = max(cover, blood * 0.92);
    float lit = shadowAt(vWorld, vec3(0.0, 0.0, 1.0)) * cloudShade(p);
    vec4 o = waterOptics(vWorld, n, body, cover, 1.0 - sea, px, lit);
    // Fire on the bank or the water: its glow on the ripples, and a broken path of it toward the eye.
    if (uFireLightCount > 0) {
        o.rgb += fireGlow(vWorld, n) * 0.10;
        for (int i = 0; i < 8; ++i) {
            if (i >= uFireLightCount) break;
            vec3 d = uFireLights[i].xyz + vec3(0.0, 0.0, 0.8) - vWorld;
            float far = length(d), k = max(1.0 - far / (uFireLights[i].w * 2.2), 0.0);
            if (k > 0.0) o.rgb += vec3(1.15, 0.50, 0.13) * pow(max(dot(n, normalize(d / far + v)), 0.0), 90.0) * k * k * (0.25 + 0.75 * kNight);
        }
    }
    // The rings: light on the crests, dark in the troughs.
    o.rgb = o.rgb * (1.0 - 0.3 * clamp(-rings.z, 0.0, 1.0)) + vec3(0.42, 0.48, 0.50) * kDay * (0.30 * clamp(rings.z, 0.0, 1.0));
    o.a = max(o.a, clamp(abs(rings.z), 0.0, 1.0) * 0.45);
    // White water: where the edge meets the land, in the breakers, along a river's streaks and over its shoals, where a ring breaks.
    float edge = depth / grad;  // metres from the edge
    float brink = (1.0 - smoothstep(0.05 + px, 0.45 + px * 2.0, edge)) * mix(0.50, 0.95, smoothstep(0.2, 0.9, energy)) * smoothstep(0.25, 0.75, valueNoise2(p * 0.45 + vec2(uTime * 0.05, 0.0)) + 0.35 * sea);
    float f = fract(clock), wash = smoothstep(0.5, 0.9, energy) * (1.0 - smoothstep(0.3, 1.0, still)) * (1.0 - smoothstep(0.5, 5.0, edge)) * 0.5 * (1.0 - smoothstep(0.4, 1.0, f));
    float white = river * (smoothstep(0.66, 0.92, run.z) * (0.30 + 0.45 * (1.0 - smoothstep(0.15, 0.7, still))));
    float much = max(max(brink, wash), max(br.x, white)), foam = 0.0;
    if (much > 0.01 && river > 0.0 && px < 0.6) {  // (carried on the stream: two nets, each borne a few metres and let go in turn)
        float a = fract(uTime / 5.0), b = fract(a + 0.5);
        vec2 far = dir * 1.35 * 5.0;
        foam = mix(foamLace(p - far * a, much, px, uTime), foamLace(p - far * b + 13.0, much, px, uTime), abs(1.0 - 2.0 * a));
    } else foam = foamLace(p, much, px, uTime);
    foam = max(foam, smoothstep(0.55, 1.1, rings.z) * 0.6);
    vec3 spume = mix(vec3(0.74, 0.78, 0.77), vec3(0.62, 0.30, 0.28), min(blood * 1.4, 1.0)) * kDay * (0.70 + 0.30 * lit) * (px < 0.1 ? 0.72 + 0.34 * valueNoise2(p * 13.0 + 3.0) : 0.89) + fireGlow(vWorld, vec3(0.0, 0.0, 1.0)) * 0.7;
    o = mix(o, vec4(spume, 1.0), foam * 0.88);
    // It ends in a film over the wet sand, not at a cut.
    o *= smoothstep(0.0, 0.04, depth);
    vec3 c = o.rgb / max(o.a, 1e-3);
    float alpha = o.a;
    if (uUw.x > 0.0 && uEye.z < vWorld.z) {  // seen from below: the surface's underside (uwUnderside), opaque
        c = mix(c, uwUnderside(vWorld), uwUnder());
        alpha = mix(alpha, smoothstep(0.0, 0.04, depth), uwUnder());
    }
    // (The haze of the land and the far water, 0.6 of the full: the battlefield's water must not be paler than the sea around it.)
    oColor = vec4(underwaterApply(throughAir(c, vWorld, 0.6), vWorld), alpha);
}
)";

// ---------------------------------------------------------------- far continent
// Everything beyond the battlefield: a coarse mesh coloured by ground type.
inline const char* kFarVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in vec4 aKinds;  // forest, rock, swamp, water
uniform vec4 uRing;   // the fine ring's extent; coarse land sinks beneath it
uniform float uSink;
uniform vec4 uPatch;  // the close-up patch's extent; everything else sinks beneath it
uniform float uPatchSink;
uniform vec3 uSiteHole;  // a match's made ground (centre xy, radius; 0: none): the land as it lies sinks far beneath it
out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;
out vec4 vKinds;
void main() {
    vec3 p = aPos;
    if (uSink > 0.0 && p.x > uRing.x && p.y > uRing.y && p.x < uRing.z && p.y < uRing.w) p.z -= uSink;
    if (uPatchSink > 0.0 && p.x > uPatch.x && p.y > uPatch.y && p.x < uPatch.z && p.y < uPatch.w) p.z -= uPatchSink;
    if (uSiteHole.z > 0.0 && distance(p.xy, uSiteHole.xy) < uSiteHole.z) p.z -= 80.0;
    vWorld = p;
    vNormal = aNormal;
    vColor = aColor;
    vKinds = aKinds;
    gl_Position = uViewProj * vec4(p, 1.0);
}
)";
#define ILLYRIA_FAR_FS R"(
in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;
in vec4 vKinds;
out vec4 oColor;
void main() {
#ifdef DETAIL_CUT
    if (detailWeight(vWorld.xy) > hash12(floor(gl_FragCoord.xy)) * 0.92 + 0.08) discard;  // the close-up land is drawn there
#endif
    vec3 n = normalize(vNormal);
    vec2 p = vWorld.xy;
    float dist = distance(uEye, vWorld);
    bool detail = feature(kFeatFarDetail);
    // The waterline. Where the field covers the map it is the shore's own smooth line (a cubic read of the 16 m samples, not the
    // mesh's triangles, which stepped a coast in blocks and diagonals); D is the metres of water over the bed (negative: the
    // bank's height over the water), sd that in pixels from the shore (the gradient's own scale), so the bands drawn at a shore
    // keep their width on the screen at any height and the edge is anti-aliased.
    bool fielded = detail && farFieldHas(p);
    vec4 ff = fielded ? farField(p) : vec4(0.0);
    float D = ((fielded ? ff.r : vKinds.w) - 1.0 + farShoreWobble(p) * (fielded ? 0.25 : 1.0)) * 12.0;
    float sd = clamp(D / max(fwidth(D), 1e-3), -80.0, 80.0);
    float wetMask = fielded ? clamp(sd + 0.5, 0.0, 1.0) : step(0.0, D);
    // Land.
    vec3 c = vec3(0.0);
    if (wetMask < 1.0 || !detail) {
        vec3 albedo = vColor;
        vec4 kinds = vKinds;
        if (fielded) kinds = vec4(vKinds.x, max(ff.a, 0.0), max(-ff.a, 0.0), 0.0);
        if (fielded) {
            // The vertex colours step in 16 m squares (a ground is one kind to a cell): the kinds that matter here (forest, rock, swamp,
            // snow) are worked out per pixel from the smooth field and the trees' cover, so the base is the plain's own green except
            // where the ground is trodden, sandy or muddy (red over green: the town's yards, beaches, mud), which keep their colour.
            float trodden = smoothstep(0.02, 0.05, vColor.r - vColor.g);
            albedo = mix(vec3(0.40, 0.49, 0.21), vColor, trodden);
        }
        if (detail) albedo = farAlbedo(albedo, kinds, fielded ? vec3(vWorld.xy, ff.g) : vWorld, n);  // (heights from the smooth field)
        else if (vKinds.w >= 1.0) albedo = mix(vec3(0.30, 0.50, 0.55), vec3(0.10, 0.26, 0.42), clamp(vKinds.w - 1.0, 0.0, 1.0));
        if (fielded && D > -2.4 && seaWeight(vWorld.z + D) > 0.5) {  // a sea shore's beach: sand to a couple of metres over the water, a ragged edge
            float beach = (1.0 - smoothstep(0.4 + 0.5 * valueNoise2(p / 9.0), 2.4, -D)) * (1.0 - 0.7 * smoothstep(0.3, 0.7, kinds.y));
            albedo = mix(albedo, mix(vec3(0.62, 0.56, 0.44), vec3(0.51, 0.46, 0.35), valueNoise2(p / 9.0) * 0.6 + valueNoise2(p / 3.0) * 0.4), beach * 0.9);
        }
        // Sky light falls less into steep ground, so ridges and ravines model even out of the sun.
        // (Myth-style relief, as the near land: reliefNormal exaggerates the tilt; a face turned full to the sun is lit no more than level
        // ground was before the relief was drawn up, so pale rock does not burn out.)
        vec3 light = lightOf(0.18 + 0.14 * n.z, 0.95 * landSun(n) * cloudShade(p));
        if (fielded) light *= clamp(1.0 + ff.b * 0.45, 0.78, 1.25);  // relief: ridges catch light, ravines hold shade
        c = albedo * light;
        if (fielded) {  // the bank: a darker wet band at the waterline, drying to sand and gravel
            float bank = 1.0 - smoothstep(0.0, 7.0, -sd);
            c = mix(c, c * vec3(0.62, 0.58, 0.52), bank * 0.75);
        }
        // c = landGrids(c, p);
    }
    // Open water: coloured by depth, with swells, chop, surf and glints.
    if (wetMask > 0.0 && detail) {
        // Rivers, lakes and pools (the battlefield's water, seen from high up) and the sea are one family, and they run into each
        // other: a river's surface falls to the sea's level over the flare of its mouth, and its colour goes with it, from the
        // inland water's (silt-green shallows to deep blue, calm) to the sea's (a swell, glints and the foam of a shore).
        float dm = clamp(D, 0.0, 12.0);
        dm = mix(12.0, dm, smoothstep(0.0, 70.0, farFieldEdge(p)));  // (a sea's; a lake is nowhere near the edge)
        float surface = vWorld.z + min(D, 0.0);  // the water's level (on the dry side of the line the ground is D over it)
        float lake = 1.0 - seaWeight(surface);
        vec3 sea = lake < 0.999 ? farSea(p, vWorld, dm) : vec3(0.0);
        vec3 w = sea;
        if (lake > 0.001) {
            vec3 lakeColour = farInland(p, dm);
            w = mix(sea, lakeColour, lake);
        }
        if (fielded) {
            w = farWaterSheen(w, p, vWorld, lake);  // the sky in the water, the sun's glitter, slow patches of light and dark
            // The shore: a lighter shelf in the shallows, and the foam line at the waterline (a sea's strong, a lake's a pale lap).
            float shelf = 1.0 - smoothstep(0.0, 14.0, sd);
            w = mix(w, vec3(0.17, 0.18, 0.13) * kDay, shelf * 0.45 * lake);
            float line = (1.0 - smoothstep(0.4, 2.4, sd)) * (0.10 + 0.60 * (1.0 - lake));
            w = mix(w, vec3(0.78, 0.82, 0.82) * kDay, line * smoothstep(0.25, 0.8, valueNoise2(p / 9.0) * 0.6 + valueNoise2(p / 27.0 + uTime * 0.05) * 0.4 + 0.1));
        } else {
            float glint = 0.25 * lake;
            vec3 h = normalize(kSun + normalize(uEye - vWorld));
            w += kSunlight * 0.75 * pow(max(h.z, 0.0), 90.0) * 0.6 * glint;
        }
        c = mix(c, w, wetMask);
    }
    if (wetMask > 0.5 && detail && uUw.x > 0.0 && uEye.z < vWorld.z) c = mix(c, uwUnderside(vWorld), uwUnder());  // (under water: the surface from below)
    oColor = vec4(underwaterApply(throughAir(c, vWorld, 0.6), vWorld), 1.0);
}
)"
inline const char* kFarFs = ILLYRIA_LAND_FS ILLYRIA_FAR_FS;
// The same, giving way where the close-up land is drawn (a separate program:
// discard costs some GPUs their early depth test, so only the land near it pays).
inline const char* kFarCutFs = "#define DETAIL_CUT 1\n" ILLYRIA_LAND_FS ILLYRIA_FAR_FS;
#undef ILLYRIA_FAR_FS
#undef ILLYRIA_LAND_FS

// Rivers and roads drawn as ribbons on the far map, never thinner than a few pixels.
// Per instance: a, b (segment ends), info (half width, kind: 0 river 1 road 2 creek), mouth (metres from a and from b to the
// shore along a river that ends in the sea, game::RibbonSegment; a very large number otherwise).
inline const char* kRibbonVs = R"(
layout(location = 0) in vec3 iA;
layout(location = 1) in vec3 iB;
layout(location = 2) in vec2 iInfo;
layout(location = 3) in vec2 iMouth;
uniform vec4 uHole;  // battlefield (min x, min y, max x, max y): drawn in full detail there
flat out float vKind;
out float vFog;
out vec2 vXy;
out float vAcross;  // -1 one bank, +1 the other
out float vMouth;   // metres to the shore
out float vLevel;   // the water's surface
void main() {
    vec3 mid = (iA + iB) * 0.5;
    if (mid.x > uHole.x && mid.y > uHole.y && mid.x < uHole.z && mid.y < uHole.w) { gl_Position = kCulled; return; }
    float dist = distance(uEye, mid);
    float px = uPxScale * dist;
    float hw = max(iInfo.x, px * (iInfo.y > 1.5 ? 0.6 : iInfo.y > 0.5 ? 0.9 : 1.6));
    if (abs(iInfo.y - 1.0) < 0.5) hw = max(hw, 2.2);  // a road: never thinner than a lane, as on the battlefield
    vec3 d = iB - iA;
    vec3 side = normalize(vec3(-d.y, d.x, 0.0) + vec3(1e-5, 0.0, 0.0)) * hw;
    float t = float(gl_VertexID & 1);
    float s = float((gl_VertexID >> 1) & 1) * 2.0 - 1.0;
    vec3 world = mix(iA, iB, t) + side * s;
    world.z += max(1.5, dist * 0.003);  // ride above the coarse mesh
    vKind = iInfo.y;
    vFog = uwFogFactor(fogFactor(dist), dist);
    vXy = world.xy;
    vAcross = s;
    vMouth = mix(iMouth.x, iMouth.y, t);
    vLevel = mix(iA.z, iB.z, t);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kRibbonFs = R"(
flat in float vKind;
in float vFog;
in vec2 vXy;
in float vAcross;
in float vMouth;
in float vLevel;
out vec4 oColor;
void main() {
    if (detailWeight(vXy) > hash12(floor(gl_FragCoord.xy)) * 0.92 + 0.08) discard;  // the close-up land draws its own roads and water
    if (vMouth < 0.0) discard;  // never over open sea
    float alpha = 1.0;
    // Water as the far land draws a lake (farInland: the one colour of inland water), deepest along the middle and shoaling to
    // the banks, with the depth wandering along the reach, so a river is no flat band; roads as the worn dirt does, lit like the land.
    vec3 c;
    if (abs(vKind - 1.0) > 0.5) {
        float across = 1.0 - vAcross * vAcross;
        float reach = 0.75 + 0.5 * valueNoise2(vXy / 140.0);
        float depth = vKind > 1.5 ? 0.3 + 0.6 * across : (0.35 + 3.0 * across) * reach;
        c = farInland(vXy, depth);
        // At the sea the river flares into the estuary over its last stretch and gives way to the water the land draws there.
        alpha = min(1.0 - seaWeight(vLevel), smoothstep(0.0, 140.0, vMouth));
        // Over a lake's open water the land's own water is drawn (the same colours, and no rectangles): the ribbon is where the
        // river is narrow, a cell or so across, and gives way as the water widens (the field's distance from dry land).
        if (farFieldHas(vXy)) {
            vec4 ff = farField(vXy);
            // open water: all four points a cell and a half off are wet (a river's bank is within that, a lake's is not)
            float openW = min(min(farField(vXy + vec2(24.0, 0.0)).r, farField(vXy - vec2(24.0, 0.0)).r), min(farField(vXy + vec2(0.0, 24.0)).r, farField(vXy - vec2(0.0, 24.0)).r));
            // The ribbon deepens toward the lake's own colour as the water opens, and gives way to it over a wide soft range, not at a
            // line: the two were a different blue with a hard edge between (a seam where every river met a lake).
            float lakeDepth = clamp((ff.r - 1.0) * 12.0, 0.0, 12.0);
            c = farInland(vXy, max(depth, lakeDepth));
            alpha *= 1.0 - smoothstep(1.0, 1.35, openW);
            alpha *= 1.0 - smoothstep(0.4, 3.0, (ff.r - 1.0) * 12.0);  // and where the land's own water is already a river's width
        }
        c = farWaterSheen(c, vXy, vec3(vXy, vLevel), 1.0 - seaWeight(vLevel));
        alpha *= 1.0 - smoothstep(0.78, 1.0, abs(vAcross));  // a soft bank, not a cut
    } else {
        // Packed dirt, a little paler down the wheel-worn middle and darker at the verges where the grass creeps in, with a soft edge
        // and the patchy wear of a road, lit like the land. Its width is the sim's (the road's class), never under a lane.
        float across = abs(vAcross);
        vec3 dirt = mix(vec3(0.50, 0.42, 0.29), vec3(0.58, 0.50, 0.36), valueNoise2(vXy / 7.0));
        dirt *= 1.0 + 0.1 * (1.0 - smoothstep(0.0, 0.5, across)) - 0.34 * smoothstep(0.55, 1.0, across);
        dirt = mix(dirt, vec3(0.27, 0.34, 0.15), smoothstep(0.7, 1.0, across) * 0.45);
        dirt = mix(dirt, dirt * vec3(1.18, 0.90, 0.70), climateAt(vXy).b);
        dirt = snowedOn(dirt, snowLying(climateAt(vXy).r) * 0.5, 1.0, vXy);
        c = dirt * lightOf(0.32, 0.95 * min(kSun.z, 0.66) * cloudShade(vXy));
        alpha = 1.0 - smoothstep(0.82, 1.0, across);
    }
    oColor = vec4(mix(c, uwSky(), uwFull(vFog * 0.6, vFog)), alpha);
}
)";

// Waterfalls: a sheet of white water down each steep drop of a creek, and a
// churned pool at its foot. Per instance: a (top), b (bottom), info (half
// width, kind: 0 sheet 1 pool, run start, run length along the falls).
inline const char* kFallsVs = R"(
layout(location = 0) in vec3 iA;
layout(location = 1) in vec3 iB;
layout(location = 2) in vec4 iInfo;
out vec2 vUv;
out vec2 vWorld;
flat out float vKind;
out float vFog;
void main() {
    vec3 mid = (iA + iB) * 0.5;
    float dist = distance(uEye, mid);
    if (dist > 2500.0) { gl_Position = kCulled; return; }
    float t = float(gl_VertexID & 1);
    float s = float((gl_VertexID >> 1) & 1) * 2.0 - 1.0;
    vec3 d = iB - iA;
    vec3 side = normalize(vec3(-d.y, d.x, 0.0) + vec3(1e-5, 0.0, 0.0));
    vec3 world;
    if (iInfo.y > 1.5) {
        // A rock's foam: a flat quad on the water round it.
        world = iA + (side * s + vec3(1.0, 0.0, 0.0) * (t * 2.0 - 1.0)) * iInfo.x * 2.0;
        world.z += 0.03;
        vUv = vec2(s * 0.5 + 0.5, t);
    } else if (iInfo.y < 0.5) {
        world = mix(iA, iB, t) + side * s * iInfo.x * (1.0 + 0.25 * t);
        world.z += 0.35;
        vUv = vec2(s * 0.5 + 0.5, iInfo.z + t * iInfo.w);
    } else {
        // The pool: a flat patch of foam around the foot.
        vec3 f = normalize(vec3(d.xy, 0.0) + vec3(1e-5, 0.0, 0.0));
        world = iB + side * s * iInfo.x * 2.2 + f * (t * 2.0 - 1.0) * iInfo.x * 2.2;
        world.z += 0.15;
        vUv = vec2(s * 0.5 + 0.5, t);
    }
    vKind = iInfo.y;
    vWorld = world.xy;
    vFog = uwFogFactor(fogFactor(dist), dist);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kFallsFs = R"(
in vec2 vUv;
in vec2 vWorld;
flat in float vKind;
in float vFog;
out vec4 oColor;
void main() {
    float edge = smoothstep(0.0, 0.18, vUv.x) * smoothstep(1.0, 0.82, vUv.x);
    float a;
    vec3 c;
    if (vKind > 1.5) {
        // About a rock that breaks the water: the stone's dark foot, and a torn collar of foam that swells and falls back, thicker on
        // one side and trailing off in threads, never a ring.
        vec2 q = vUv * 2.0 - 1.0;
        vec2 bent = q + (vec2(valueNoise2(vWorld * 1.3), valueNoise2(vWorld * 1.3 + 9.0)) - 0.5) * 0.55;
        float r = length(bent);
        float breathe = 0.5 + 0.5 * sin(uTime * 1.3 + vWorld.x * 0.7);
        float side = valueNoise2(normalize(q + 1e-4) * 1.3 + floor(vWorld * 0.05) + uTime * 0.05);
        float collar = smoothstep(0.24, 0.42, r) * (1.0 - smoothstep(0.42 + 0.10 * breathe, 0.62 + 0.32 * side, r)) * smoothstep(0.25, 0.75, side);
        float foam = foamLace(vWorld, collar * 1.1, 0.02, uTime) * (1.0 - smoothstep(0.75, 1.0, length(q)));
        float dark = (1.0 - smoothstep(0.25, 0.60, r)) * 0.40;
        c = mix(vec3(0.03, 0.07, 0.07), vec3(0.80, 0.84, 0.84), foam / max(foam + dark, 1e-3));
        a = max(foam * 0.8, dark);
    } else if (vKind < 0.5) {
        // Streaks pour down the sheet; it thins to spray at the edges.
        float streak = valueNoise2(vec2(vUv.x * 9.0, vUv.y * 0.6 - uTime * 2.6)) * 0.6 + valueNoise2(vec2(vUv.x * 23.0, vUv.y * 1.7 - uTime * 4.1)) * 0.4;
        c = mix(vec3(0.55, 0.68, 0.74), vec3(0.95, 0.97, 0.98), smoothstep(0.35, 0.75, streak));
        a = edge * (0.55 + 0.4 * streak);
    } else {
        vec2 q = vUv * 2.0 - 1.0;
        float r = length(q);
        float churn = valueNoise2(q * 5.0 + uTime * 0.9) * 0.6 + valueNoise2(q * 11.0 - uTime * 1.4) * 0.4;
        c = vec3(0.92, 0.95, 0.96);
        a = (1.0 - smoothstep(0.4, 1.0, r)) * smoothstep(0.3, 0.7, churn) * 0.8;
    }
    vec3 light = kDay * 0.8;
    oColor = vec4(mix(c * light, uwSky(), uwFull(vFog * 0.6, vFog)) * a, a);
}
)";

// ---------------------------------------------------------------- particles
// Per instance: pos, info (kind, age 0..1, size, seed). Premultiplied alpha:
// glowing kinds output zero alpha and so add light. Kinds as Particle::Kind (battle.h): the round ones face the eye; a
// flame (8) is a tongue standing on its foot, as tall as 2.6 of its width, leaning with the air.
inline const char* kParticleVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in vec4 iInfo;
layout(location = 2) in vec3 iVel;
out vec2 vUv;
flat out vec4 vInfo;
flat out vec3 vSunOn;  // the sun as the picture has it: x right, y up, z toward the eye
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) * 2.0 - 1.0;
    float dist = distance(uEye, iPos);
    vec3 up = normalize(cross(uCamRight, iPos - uEye));
    vec3 world;
    if (iInfo.x > 7.5 && iInfo.x < 8.5) {
        // Upright as the men are (kSoldierVs), until the eye is high over it: then it is laid back toward the screen's
        // up, or a fire seen from above would be a row of slivers.
        float steep = clamp((uEye.z - iPos.z) / max(dist, 1e-3), 0.0, 1.0);
        vec3 stand = normalize(mix(vec3(0.0, 0.0, 1.0), up, smoothstep(0.5, 0.95, steep)));
        float hw = max(iInfo.z * 0.82, uPxScale * dist * 1.6);
        // Each its own: how tall for its width, which way it leans (and all of them a little with the air).
        float lean = (valueNoise2(vec2(uTime * 0.7 + iInfo.w * 9.0, iInfo.w * 31.0)) - 0.35) * 0.4 + (fract(iInfo.w * 3.71) - 0.5) * 0.5;
        float tall = mix(2.8, 5.6, fract(iInfo.w * 7.31));
        if (fract(iInfo.w * 4.31) < 0.3) { hw *= 1.5; tall *= 0.5; }  // a wide low lick, not a tongue
        float y = corner.y * 0.5 + 0.5;
        world = iPos + uCamRight * (corner.x * hw * 1.3 + lean * hw * y * y * 2.0) + stand * (y * hw * tall);
        world += normalize(uEye - world) * min(0.45, dist * 0.3);  // before the man it burns on
    } else if (iInfo.x > 1.5 && iInfo.x < 2.5) {
        // A spark: a streak along the way it flies, as long as it is fast.
        float wide = max(iInfo.z, uPxScale * dist * 0.9);
        vec2 on = vec2(dot(iVel, uCamRight), dot(iVel, up));
        float fast = length(on);
        vec2 along = fast > 0.05 ? on / fast : vec2(0.0, 1.0);
        vec2 at = along * corner.y * (wide + fast * 0.022) + vec2(along.y, -along.x) * corner.x * wide;
        world = iPos + uCamRight * at.x + up * at.y;
    } else {
        float size = max(iInfo.z, uPxScale * dist * (iInfo.x > 8.5 && iInfo.x < 9.5 ? 1.3 : 2.5));
        // (Smoke and fire that roll have depth: they are drawn at their near side, so the ground does not cut them off in a line.)
        float near = iInfo.x > 9.5 && iInfo.x < 13.5 ? min(iInfo.z * 0.85, dist * 0.3) : 0.0;
        world = iPos + (uCamRight * corner.x + up * corner.y) * size * (1.0 - near / dist);
        world += (uEye - iPos) / dist * near;
    }
    vec3 toEye = (uEye - iPos) / dist;
    vSunOn = vec3(dot(kSun, uCamRight), dot(kSun, up), dot(kSun, toEye));
    vUv = corner;
    vInfo = iInfo;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kParticleFs = R"(
in vec2 vUv;
flat in vec4 vInfo;
flat in vec3 vSunOn;
out vec4 oColor;
// A fire's colours by its heat, 0 the dark red of its edge .. 1 the pale core, running into each other as hot gas does.
vec3 fireRamp(float h) {
    vec3 c = mix(vec3(0.30, 0.02, 0.0), vec3(0.88, 0.17, 0.01), smoothstep(0.0, 0.32, h));
    c = mix(c, vec3(1.0, 0.44, 0.04), smoothstep(0.24, 0.58, h));
    c = mix(c, vec3(1.0, 0.74, 0.24), smoothstep(0.52, 0.86, h));
    return mix(c, vec3(1.0, 0.93, 0.66), smoothstep(0.84, 1.0, h));
}
float billow(vec2 p) { return valueNoise2(p) * 0.53 + valueNoise2(p * 2.13 + 3.7) * 0.29 + valueNoise2(p * 4.41 + 9.2) * 0.18; }
void main() {
    float kind = vInfo.x, age = vInfo.y, seed = vInfo.w;
    if (kind > 7.5 && kind < 8.5) {
        // A sheet of flame: gas pouring up through a noise that climbs faster than it and bends its path, so that it forks,
        // curls and sheds licks that burn out above it. Soft at its sides and foot, so sheets side by side are one fire.
        float y = vUv.y * 0.5 + 0.5;
        float stand = smoothstep(0.0, 0.22, age) * (1.0 - smoothstep(0.55, 1.0, age) * 0.6);
        float h = y / max(stand, 0.05);
        if (h > 1.0) discard;
        float t = uTime * (1.5 + 0.9 * fract(seed * 9.7)) + seed * 61.0;
        vec2 q = vec2(vUv.x * 1.25, h);
        q.x += (valueNoise2(vec2(h * 2.1 - t * 1.1, seed * 17.0)) - 0.5) * 1.15 * h + (valueNoise2(vec2(h * 6.0 - t * 2.3, seed * 43.0 + vUv.x)) - 0.5) * 0.34 * h;
        float n = billow(vec2(q.x * 1.7 + seed * 31.0, h * 2.6 - t * 1.7));
        float lick = valueNoise2(vec2(q.x * 4.6 + seed * 13.0, h * 5.2 - t * 3.4));
        float wide = mix(0.92, 0.20, smoothstep(0.0, 0.9, h));
        float body = 1.0 - pow(abs(q.x) / wide, 1.7);
        float gas = body * (1.12 - 0.62 * h) + (n - 0.52) * (0.7 + 1.7 * h) + (lick - 0.5) * (0.12 + 0.75 * h) - 0.5 * h * h;
        gas *= smoothstep(0.0, 0.2, h - 0.34 * vUv.x * vUv.x - 0.10 * (n - 0.3));  // (its foot is round and ragged, not cut off level)
        gas *= (1.0 - smoothstep(0.8, 1.0, abs(vUv.x))) * (1.0 - smoothstep(0.72, 1.0, h));
        if (gas <= 0.02) discard;
        float dying = 1.0 - smoothstep(0.62, 1.0, age);
        float heat = clamp(gas * (1.05 - 0.42 * h), 0.0, 1.0) * (0.62 + 0.38 * dying);
        float a = smoothstep(0.02, 0.42, gas) * smoothstep(0.0, 0.1, age) * dying;
        // It gives light more than it hides: many deep, it whitens at the heart; one deep, what is behind it shows.
        float sooty = smoothstep(0.6, 1.0, h) * (1.0 - smoothstep(0.1, 0.34, heat));
        vec3 col = mix(fireRamp(heat), vec3(0.11, 0.05, 0.03), sooty * 0.6);
        oColor = vec4(col * a * 0.86, a * (0.34 + 0.30 * heat + 0.2 * sooty));
        return;
    }
    float r = length(vUv);
    if (r > 1.0) discard;
    float soft = 1.0 - smoothstep(0.4, 1.0, r);
    if (kind < 0.5) {         // fire (a big one is a glow about a fire, softer, redder and dimmer for its size)
        float big = smoothstep(0.6, 2.5, vInfo.z);
        vec3 c = mix(mix(vec3(1.0, 0.9, 0.45), vec3(1.0, 0.45, 0.1), big), vec3(0.9, 0.2, 0.02), age);
        float a = soft * soft * (1.0 - age) * mix(1.0, 0.11, big);
        oColor = vec4(c * a * 1.4, 0.0);
    } else if (kind < 1.5) {  // smoke
        float a = soft * 0.55 * (1.0 - age) * smoothstep(0.0, 0.1, age);
        vec3 c = vec3(0.32, 0.3, 0.28);
        oColor = vec4(c * a, a);
    } else if (kind < 2.5) {  // spark
        // (White-hot at its head, orange down its length, red as it dies.)
        float a = (1.0 - smoothstep(0.25, 1.0, r)) * (1.0 - age * age);
        vec3 c = mix(vec3(1.0, 0.42, 0.09), vec3(1.0, 0.90, 0.62), smoothstep(-0.2, 0.8, vUv.y) * (1.0 - age));
        oColor = vec4(c * a * 2.4, 0.0);
    } else if (kind < 3.5) {  // dirt: a clod or a stone, angular, each its own shape and tone, its upper side lit
        float ang = atan(vUv.y, vUv.x);
        float lump = 0.62 + 0.14 * sin(ang * 3.0 + seed * 40.0) + 0.1 * sin(ang * 5.0 + seed * 90.0) + 0.06 * sin(ang * 7.0 + seed * 23.0);
        float a = (1.0 - smoothstep(lump - 0.08, lump, r)) * (1.0 - smoothstep(0.7, 1.0, age));
        vec3 c = mix(vec3(0.24, 0.17, 0.1), vec3(0.36, 0.33, 0.29), step(0.7, fract(seed * 7.3)));  // earth, or now and then a stone
        oColor = vec4(c * (0.7 + 0.45 * fract(seed * 13.1)) * (0.75 + 0.4 * vUv.y) * kDay * a, a);
    } else if (kind < 4.5) {  // healing light
        float a = soft * (1.0 - age);
        oColor = vec4(vec3(0.45, 1.0, 0.55) * a * 1.5, 0.0);
    } else if (kind < 5.5) {  // flash: a hard white heart and a few rays, gone in a blink (seed below zero: a fire's, warm)
        float ang = atan(vUv.y, vUv.x);
        float rays = pow(abs(sin(ang * 3.0 + seed * 40.0)), 24.0) + 0.6 * pow(abs(sin(ang * 5.0 + seed * 90.0)), 40.0);
        float a = (pow(1.0 - r, 3.0) * 1.6 + rays * pow(1.0 - r, 1.5) * 0.7) * (1.0 - age * age);
        oColor = vec4((seed < 0.0 ? vec3(1.0, 0.72, 0.3) : vec3(1.0, 0.96, 0.82)) * a * 1.6, 0.0);
    } else if (kind < 6.5) {  // spray: drops of water thrown up, bright against the river
        float a = (1.0 - smoothstep(0.35, 0.9, r)) * 0.85 * (1.0 - age * age);
        oColor = vec4(vec3(0.86, 0.91, 0.94) * kDay * a, a);
    } else if (kind < 7.5) {  // steam: fire on water, and the mist a stone's column leaves
        float a = soft * 0.2 * (1.0 - age) * smoothstep(0.0, 0.08, age);
        oColor = vec4(vec3(0.8, 0.81, 0.82) * kDay * a, a);  // (thin, and no brighter than a cloud: many overlap)
    } else if (kind < 9.5) {  // ember: a spark of the fire going up, winking
        float wink = 0.55 + 0.45 * sin(uTime * 23.0 + seed * 80.0);
        float a = (0.25 * (1.0 - smoothstep(0.2, 1.0, r)) + 0.9 * (1.0 - smoothstep(0.1, 0.45, r))) * (1.0 - age * age) * wink;
        oColor = vec4(mix(vec3(1.0, 0.75, 0.25), vec3(1.0, 0.3, 0.05), age) * a * 1.8, a * 0.3);
    } else if (kind > 14.5) {  // the shock running out through the air: a thin bright skin, stronger above, gone in a few frames
        float skin = smoothstep(0.80, 0.965, r) * (1.0 - smoothstep(0.965, 1.0, r));
        oColor = vec4(vec3(1.0, 0.94, 0.84) * skin * (0.55 + 0.45 * vUv.y) * (1.0 - age) * (1.0 - age) * 0.30, 0.0);
    } else if (kind > 13.5) {  // blood: a drop, or a gout of drops, dark and wet
        float ang = atan(vUv.y, vUv.x);
        float lump = 0.6 + 0.2 * sin(ang * 3.0 + seed * 40.0) + 0.14 * sin(ang * 5.0 + seed * 90.0);
        float a = (1.0 - smoothstep(lump - 0.12, lump, r)) * (1.0 - smoothstep(0.75, 1.0, age));
        vec3 c = mix(vec3(0.27, 0.010, 0.010), vec3(0.13, 0.006, 0.006), fract(seed * 7.3));
        bool black = seed > 1.5;  // (the Darkness's men's)
        if (black) c = mix(vec3(0.060, 0.003, 0.008), vec3(0.022, 0.002, 0.004), fract(seed * 7.3));
        oColor = vec4((c * (0.8 + 0.3 * vUv.y) + (black ? vec3(0.09, 0.05, 0.07) : vec3(0.25, 0.12, 0.1)) * smoothstep(0.25, 0.0, distance(vUv, vec2(-0.2, 0.3)))) * a, a);
    } else {
        // Billows: soot (10), a blast's ball of fire going to smoke (11), thrown earth (12), a tree's smoke (13). A lumpy puff, its edge
        // eaten by a noise that turns with it, lit from above and dark beneath.
        vec2 q = vUv * 1.9 + seed * 23.0;
        q += (vec2(valueNoise2(q * 1.3 + age * 0.9), valueNoise2(q * 1.3 + 5.0 - age * 0.7)) - 0.5) * 0.9;  // (it rolls over itself)
        float lump = billow(q + vec2(0.0, -age * 1.3));
        bool smoky = kind < 10.5 || kind > 12.5;  // (smoke frays away at its edge; a blast's ball and thrown earth have more of one)
        float edge = 0.50 + 0.50 * lump;
        float cover = 1.0 - smoothstep(edge - (smoky ? 0.5 : 0.24), edge, r);
        if (smoky) cover *= 0.45 + 0.75 * smoothstep(0.3, 0.65, lump);
        // Its shape under the light: a ball, dented where the noise falls away toward the sun. (So a cloud of them has a lit
        // side and a dark one, and the puffs stand before each other.)
        vec3 ball = vec3(vUv, sqrt(max(1.0 - r * r * 0.9, 0.0)));
        float dent = lump - billow(q + vec2(0.0, -age * 1.3) + vSunOn.xy * 0.34);
        float face = clamp(0.5 + 0.5 * dot(ball, vSunOn) + dent * 1.9, 0.0, 1.0);
        float lit = 0.42 + 0.78 * face + 0.14 * vUv.y;
        vec3 c;
        float a;
        if (kind > 12.5) {
            // A tree's heavy smoke: black-brown where it leaves the fire (lit orange from beneath at first), greying
            // and thinning as it goes up.
            c = mix(vec3(0.105, 0.092, 0.082), vec3(0.44, 0.43, 0.42), smoothstep(0.04, 0.7, age)) * lit * kDay;
            c += vec3(0.62, 0.22, 0.04) * (1.0 - smoothstep(0.0, 0.2, age)) * clamp(0.6 - vUv.y, 0.0, 1.0) * lump * (0.7 + 0.8 * kNight);  // the fire on its underside
            a = cover * 0.62 * (1.0 - smoothstep(0.4, 1.0, age)) * smoothstep(0.0, 0.08, age);
        } else if (kind < 10.5) {
            c = mix(vec3(0.12, 0.108, 0.098), vec3(0.34, 0.33, 0.32), smoothstep(0.05, 0.8, age)) * lit * kDay;
            a = cover * 0.42 * (1.0 - smoothstep(0.3, 1.0, age)) * smoothstep(0.0, 0.08, age);
        } else if (kind < 11.5) {
            // Fire at its heart for the first half of its life, then the smoke it made (seed below zero: a fireball's or a
            // burning fragment's, which is fire for most of it and leaves thinner smoke). It boils: the noise that shapes it is
            // hot where it bulges and dark in its folds, the folds open into smoke as it cools, and each puff has its own
            // brightness, so the ball is not one shape.
            bool fiery = seed < 0.0;
            float own = fract(abs(seed) * 13.7), t = age / (fiery ? 0.75 : 0.46);
            float burn = 1.0 - smoothstep(0.0, 1.0, t);
            float fine = valueNoise2(q * 5.3 + 11.0 - age * 2.0);
            float bulge = lump * 0.78 + fine * 0.22;
            float cool = mix(0.10, 0.86, smoothstep(0.0, 1.0, t)) + 0.16 * (1.0 - own) + 0.30 * r * r;
            float heat = clamp((bulge + 0.34 - cool) * 1.9, 0.0, 1.0) * (0.55 + 0.45 * burn);
            // (Its smoke is not one black: brown where the fire still lights it from within, its sunward side catching the day.)
            vec3 smoke = mix(vec3(0.115, 0.088, 0.068), vec3(0.36, 0.33, 0.30), smoothstep(0.2, 1.0, age)) * lit * kDay;
            smoke += vec3(0.42, 0.13, 0.02) * burn * (0.35 + 0.65 * bulge);
            vec3 fire = fireRamp(heat * 1.08) * (0.9 + 1.5 * heat * heat * heat);  // (over white at its heart: it blooms)
            float hot = smoothstep(0.03, 0.22, heat);
            c = mix(smoke, fire, hot);
            a = cover * mix(fiery ? 0.35 : 0.72, 0.96, hot) * (1.0 - smoothstep(0.5, 1.0, age));
        } else {
            // Dark earth thrown; or (seed below zero) the pale dust a shock kicks up, thin and soon gone.
            c = (seed < 0.0 ? vec3(0.52, 0.46, 0.36) : vec3(0.2, 0.15, 0.1)) * (0.7 + 0.6 * lump) * lit * kDay;
            a = cover * (seed < 0.0 ? 0.55 : 0.82) * (1.0 - smoothstep(seed < 0.0 ? 0.2 : 0.35, 1.0, age));
        }
        oColor = vec4(c * a, a);
    }
}
)";

// ---------------------------------------------------------------- weather
// Rain and snow (Renderer::drawWeather): instances hashed from their index in a box just ahead of the eye, anchored in the world
// and wrapping as the eye moves. Rain is a streak along its fall, snow a soft flake on a wandering way down.
inline const char* kWeatherVs = R"(
uniform vec3 uCamFwd;
out vec2 vUv;
flat out float vSnow;
flat out float vAlpha;
void main() {
    float id = float(gl_InstanceID);
    vec3 h = vec3(hash12(vec2(id, 1.7)), hash12(vec2(id, 9.2)), hash12(vec2(id, 23.9)));
    bool snow = kFlakes > 0.0;
    float box = snow ? 34.0 : 46.0;
    vec3 fall = snow ? vec3(1.1, 0.6, -1.9 - 0.8 * h.x) : vec3(3.4, 2.0, -24.0 - 5.0 * h.x);
    vec3 at = h * box + fall * uTime;
    if (snow) at.xy += vec2(sin(uTime * (0.7 + h.z) + h.x * 40.0), cos(uTime * (0.6 + h.y) + h.z * 40.0)) * 0.6;
    vec3 centre = uEye + uCamFwd * box * 0.45;
    vec3 world = centre + mod(at - centre, box) - box * 0.5;
    float dist = distance(uEye, world), px = uPxScale * dist;
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) * 2.0 - 1.0;
    vec3 along = snow ? normalize(cross(uCamRight, uCamFwd)) : normalize(fall);
    vec3 across = snow ? uCamRight : normalize(cross(along, world - uEye) + vec3(1e-5, 0.0, 0.0));
    float wide = snow ? max(0.020 + 0.025 * h.y, px * 0.9) : max(0.006, px * 0.6), tall = snow ? wide : 0.42 + 0.3 * h.y;
    world += across * corner.x * wide + along * corner.y * tall;
    vUv = corner;
    vSnow = snow ? 1.0 : 0.0;
    // Gone at the box's edges, and right before the eye, where a drop would be a bar across the picture.
    vAlpha = smoothstep(1.0, 4.0, dist) * (1.0 - smoothstep(box * 0.62, box * 0.95, dist)) * (snow ? 0.85 : 0.26 * kRain);
    gl_Position = vAlpha <= 0.004 ? kCulled : uViewProj * vec4(world, 1.0);
}
)";
inline const char* kWeatherFs = R"(
in vec2 vUv;
flat in float vSnow;
flat in float vAlpha;
out vec4 oColor;
void main() {
    float a = vAlpha * (vSnow > 0.5 ? 1.0 - smoothstep(0.35, 1.0, length(vUv)) : (1.0 - abs(vUv.x)) * (1.0 - vUv.y * vUv.y));
    oColor = vec4(mix(vec3(0.74, 0.80, 0.86), vec3(0.95, 0.97, 1.0), vSnow) * kDay * a, a);
}
)";

// ---------------------------------------------------------------- motes (under water)
// The specks floating in the water: instances hashed from their index, held in a box about the eye (world-anchored, wrapping
// as it moves, so they hang still as the camera passes through them), drifting slowly. Drawn only while the eye is under
// the surface (renderer.cpp, uUw.x > 0): no cost above.
// A shaft of light standing on the ground (Renderer::drawShafts): a sheet along its length, turned to the eye.
inline const char* kShaftVs = R"(
layout(location = 0) in vec4 iAt;    // its foot; how wide, metres
layout(location = 1) in vec4 iLean;  // what it leans a metre of height, x and y; its strength; how tall
out vec2 vAcross;  // -1 to 1 across it; metres up it
out float vTall;
out float vStrength;
flat out float vSeed;
flat out float vCold;
void main() {
    vCold = iLean.z < 0.0 ? 1.0 : 0.0;  // (a strength below nought: the frost's light)
    if (abs(iLean.z) <= 0.002) { gl_Position = kCulled; return; }
    if (iLean.w < 0.0) {  // a soul: upright, turned to the eye, before the light it is in
        vec2 on = vec2(float(gl_VertexID & 1) * 2.0 - 1.0, float((gl_VertexID >> 1) & 1));
        vec3 look = normalize(uEye - iAt.xyz);
        vec3 stand = normalize(mix(vec3(0.0, 0.0, 1.0), normalize(cross(look, uCamRight)), smoothstep(0.55, 0.95, look.z)));
        vec3 at = iAt.xyz + uCamRight * on.x * iAt.w - stand * iLean.w * on.y + look * 0.6;
        vAcross = on;
        vTall = -1.0;
        vStrength = iLean.z;
        vSeed = fract(dot(iAt.xy, vec2(0.137, 0.271)));
        gl_Position = uViewProj * vec4(at, 1.0);
        return;
    }
    float s = float(gl_VertexID & 1) * 2.0 - 1.0, t = float((gl_VertexID >> 1) & 1);
    vec3 axis = normalize(vec3(iLean.xy, 1.0));
    vec3 foot = iAt.xyz - axis * 0.4;
    vec3 on = foot + axis * iLean.w * t;
    // (Looked at along its length it has no side to show: it thins, and is not turned edge on.)
    vec3 eye = uEye - (foot + axis * clamp(dot(uEye - foot, axis), 0.0, iLean.w));
    vec3 side = normalize(cross(axis, eye) + vec3(1e-5, 0.0, 0.0));
    vec3 world = on + side * s * iAt.w * mix(1.0, 0.62, t);
    vAcross = vec2(s, t * iLean.w);
    vTall = iLean.w;
    vStrength = abs(iLean.z) * smoothstep(1.0, 9.0, distance(uEye, on));
    vSeed = fract(dot(iAt.xy, vec2(0.137, 0.271)));
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kShaftFs = R"(
in vec2 vAcross;
in float vTall;
in float vStrength;
flat in float vSeed;
flat in float vCold;
out vec4 oColor;
float limb(vec2 p, vec2 a, vec2 b, float ra, float rb) {
    float t = clamp(dot(p - a, b - a) / dot(b - a, b - a), 0.0, 1.0);
    return length(p - mix(a, b, t)) - mix(ra, rb, t);
}
void main() {
    if (vTall < 0.0) {
        // A man made of light: his arms at his sides, and below the waist only a mist drawn after him.
        float y = vAcross.y, x = vAcross.x * 0.5;
        float below = 1.0 - smoothstep(0.0, 0.52, y);
        x += (valueNoise2(vec2(y * 5.0 + uTime * 0.7, vSeed * 40.0)) - 0.5) * 0.34 * below;
        vec2 p = vec2(x, y);
        float d = limb(p, vec2(0.0, 0.905), vec2(0.0, 0.925), 0.040, 0.044);
        d = min(d, min(limb(p, vec2(-0.075, 0.795), vec2(0.075, 0.795), 0.034, 0.034), limb(p, vec2(0.0, 0.77), vec2(0.0, 0.56), 0.078, 0.056)));
        d = min(d, limb(p, vec2(0.0, 0.55), vec2(0.0, 0.06), 0.068, 0.030));
        for (float s = -1.0; s < 1.5; s += 2.0) {
            vec2 elbow = vec2(s * 0.142, 0.655);
            d = min(d, min(limb(p, vec2(s * 0.100, 0.795), elbow, 0.030, 0.023), limb(p, elbow, vec2(s * 0.150, 0.525), 0.022, 0.015)));
        }
        float wisp = 0.72 + 0.5 * valueNoise2(vec2(x * 16.0 + vSeed * 9.0, y * 9.0 + uTime * 1.1));
        float core = 1.0 - smoothstep(-0.022, 0.010, d), halo = exp(-max(d, 0.0) * 22.0) * 0.14;
        float a = (core * wisp * mix(1.0, 0.45, below) + halo) * vStrength * smoothstep(0.0, 0.22, y) * (1.0 - smoothstep(0.75, 1.0, abs(vAcross.x))) * (1.0 - smoothstep(0.96, 1.0, y));
        vec3 light = min(vec3(0.90, 0.95, 1.0) * a * 0.74, vec3(0.80));
        oColor = vec4(light, clamp(light.r, 0.0, 1.0));
        return;
    }
    float edge = 1.0 - abs(vAcross.x);
    float body = edge * edge * (3.0 - 2.0 * edge) * edge;  // (no edge to be seen: it thins away)
    // Streaks along it that slide past one another, and dust turning in it.
    float streak = 0.62 + 0.55 * valueNoise2(vec2(vAcross.x * 3.4 + vSeed * 40.0 + uTime * 0.13, vAcross.y * 0.035 - uTime * 0.05));
    float dust = smoothstep(0.80, 0.97, valueNoise2(vec2(vAcross.x * 11.0 + vSeed * 70.0 + sin(uTime * 0.4 + vAcross.y), vAcross.y * 3.2 + uTime * 0.55)));
    float up = vAcross.y / vTall;
    float a = body * streak * vStrength * (1.0 - smoothstep(0.35, 1.0, up)) * (0.75 + 0.6 * exp(-vAcross.y * 0.22));
    vec3 warm = mix(vec3(1.0, 0.72, 0.34), vec3(1.0, 0.90, 0.64), edge * edge);
    warm = mix(warm, mix(vec3(0.10, 0.42, 0.95), vec3(0.45, 0.80, 1.0), edge * edge), vCold);
    vec3 light = min(warm * a * (0.66 + dust * 0.5), warm * 0.9);
    oColor = vec4(light, clamp(mix(light.r, light.b, vCold), 0.0, 1.0));  // (adds light; the alpha, for the fog of war: Renderer::drawBeams)
}
)";
inline const char* kMoteVs = R"(
out vec2 vUv;
out float vA;
void main() {
    const float kBox = 22.0;
    int id = gl_InstanceID;
    vec3 h = vec3(hash12(vec2(float(id), 1.7)), hash12(vec2(float(id), 5.3)), hash12(vec2(float(id), 9.1)));
    vec3 drift = vec3(sin(uTime * 0.2 + h.x * 6.28), cos(uTime * 0.17 + h.y * 6.28), 0.4 * sin(uTime * 0.3 + h.z * 6.28)) * 0.9;
    vec3 p = uEye + (fract((h * kBox + drift - uEye) / kBox) - 0.5) * kBox;
    float dist = distance(uEye, p);
    float vis = uwVisibility(uUw.y);
    vA = uUw.x * (1.0 - smoothstep(0.0, 0.7 * vis, dist)) * exp(-uUw.y * 0.06) * (p.z < uUw.w - 0.15 ? 1.0 : 0.0);
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) * 2.0 - 1.0;
    float size = max(0.018 + 0.03 * h.x, uPxScale * dist * 1.1);
    vec3 up = normalize(cross(uCamRight, p - uEye));
    vec3 world = p + (uCamRight * corner.x + up * corner.y) * size;
    vUv = corner;
    gl_Position = vA <= 0.001 ? kCulled : uViewProj * vec4(world, 1.0);
}
)";
inline const char* kMoteFs = R"(
in vec2 vUv;
in float vA;
out vec4 oColor;
void main() {
    float r = length(vUv);
    if (r > 1.0) discard;
    float a = (1.0 - smoothstep(0.2, 1.0, r)) * vA * 0.55;
    oColor = vec4(uwWaterColour(uUw.y) * 2.6 * a + vec3(0.25, 0.3, 0.3) * a, 0.0);  // (adds light: premultiplied, zero alpha)
}
)";

// ---------------------------------------------------------------- health bars
// Per instance: the top of the soldier (3); info: health 0..1, shield pips
// (0..3, the veteran's rank), morale (0 steady, 1 wavering, 2 broken), the
// soldier's height. A small bar of fixed pixel size over his head, gold
// shields above it, an amber frame when wavering, a white flag when broken.
inline const char* kBarVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in vec4 iInfo;
out vec2 vPx;
flat out vec4 vInfo;
const vec2 kBarPx = vec2(26.0, 13.0);
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    float px = uPxScale * distance(uEye, iPos);
    // Zoomed out, where soldiers are a few pixels tall, there are no bars.
    if (iInfo.w / px < 14.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
    // A gate's bar (no rank: pips -1) three times a soldier's width.
    float wide = iInfo.y < -0.5 && iInfo.y > -1.5 ? 3.0 : 1.0;
    float under = iInfo.y < -1.5 ? -4.0 : 0.0;  // a mount's life, close under its rider's
    vec3 world = iPos + vec3(0.0, 0.0, px * 4.0) + uCamRight * ((corner.x - 0.5) * kBarPx.x * wide * px) + vec3(0.0, 0.0, (corner.y * kBarPx.y + under) * px);
    vPx = corner * kBarPx;
    vInfo = iInfo;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kBarFs = R"(
in vec2 vPx;
flat in vec4 vInfo;
out vec4 oColor;
void main() {
    float hp = vInfo.x, pips = vInfo.y, morale = vInfo.z;
    vec2 p = vPx;
    // Broken: a white flag on a pole, left of the bar.
    if (morale > 1.5 && p.x < 7.0 && p.y >= 4.0) {
        if (p.x >= 1.0 && p.x < 2.0) { oColor = vec4(0.25, 0.17, 0.05, 1.0); return; }
        if (p.x >= 2.0 && p.y > 7.0) { oColor = vec4(0.96, 0.96, 0.92, 1.0); return; }
        discard;
    }
    // The bar: 4 px tall with a dark frame; green when whole, red when nearly dead.
    if (p.y < 4.0) {
        if (p.x < 1.0 || p.x > 25.0 || p.y < 1.0 || p.y > 3.0) {
            oColor = vec4(morale > 0.5 ? vec3(0.95, 0.6, 0.1) : vec3(0.05), 1.0);
            return;
        }
        bool filled = (p.x - 1.0) / 24.0 <= hp;
        vec3 c = mix(vec3(0.9, 0.15, 0.1), pips < -1.5 ? vec3(0.86, 0.62, 0.26) : vec3(0.25, 0.85, 0.2), smoothstep(0.25, 0.75, hp));
        oColor = vec4(filled ? c : vec3(0.2, 0.16, 0.14), 1.0);
        return;
    }
    // Shield pips, 6 px wide with 2 px between, centred above the bar.
    float n = pips;
    if (n < 0.5) discard;
    float left = 13.0 - (n * 6.0 + (n - 1.0) * 2.0) * 0.5;
    float k = floor((p.x - left) / 8.0);
    if (k < 0.0 || k > n - 1.0) discard;
    vec2 q = vec2(p.x - left - k * 8.0 - 3.0, p.y - 5.0);  // x -3..3, y 0..8 from the shield's point
    if (abs(q.x) > 3.0 || q.y > 8.0) discard;
    // Flat top, pointed bottom.
    float hw = q.y > 4.0 ? 3.0 : 3.0 * q.y / 4.0;
    if (abs(q.x) > hw) discard;
    bool edge = abs(q.x) > hw - 1.0 || q.y > 7.0;
    oColor = vec4(edge ? vec3(0.25, 0.17, 0.05) : vec3(0.98, 0.8, 0.28), 1.0);
}
)";

// The conquest's soldiers from high up (renderer_map.cpp): a round dot in his
// side's colour, a few pixels wide whatever the distance. Drawn twice, so that
// a crowd has one dark outline and not one a man: first every dot wider by
// uRim (dark; pale for the selected stack's), then the colours.
inline const char* kDotVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in vec4 iColour;  // colour, and 1 if selected
layout(location = 2) in vec2 iFight;   // how hard he is flashing in a fight (0: not), and how solid he is
uniform vec2 uViewport;  // px
uniform float uDotPx;
uniform float uRim;  // px of outline all round (0: the colours)
out vec2 vCorner;
flat out vec4 vColour;
flat out vec2 vFight;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    // A man in a fight swells and shrinks with his flash.
    float size = uDotPx * (1.0 + 0.5 * min(iColour.a, 1.0)) * (1.0 + 0.7 * iFight.x) + 2.0 * uRim;
    // Drawn a little nearer the eye along its own line of sight (where it appears is not
    // changed): so that bumps of the ground the coarse land does not have do not bury it.
    gl_Position = uViewProj * vec4(iPos + (uEye - iPos) * 0.02, 1.0);
    gl_Position.xy += (corner - 0.5) * 2.0 * size / uViewport * gl_Position.w;
    vCorner = corner * 2.0 - 1.0;
    vColour = iColour;
    vFight = iFight;
}
)";
inline const char* kDotFs = R"(
in vec2 vCorner;
flat in vec4 vColour;
flat in vec2 vFight;
uniform float uRim;
uniform float uDotPx;
out vec4 oColor;
void main() {
    float r = length(vCorner);
    if (r > 1.0) discard;
    // A town's own garrison (no lord's): hollow, a ring, so that it is not mistaken for a lord's men.
    bool hollow = vFight.y < 0.0;
    float alpha = abs(vFight.y);
    if (hollow && uRim <= 0.0 && r < 0.5) discard;
    // In a fight the colour flares toward white-hot with the flash, and its rim goes hot too.
    vec3 flare = mix(vColour.rgb, vec3(1.0, 0.95, 0.75), 0.85 * vFight.x);
    // Two rims, so that a dot stands out on any ground and any colour reads against its own ring: the ring next to the
    // colour is the dark or the light one, whichever the colour is not (a black side's is light, a white side's dark);
    // the outer edge is the other of the two (dark against snow and pale stone, light against forest and shadow).
    float luma = dot(flare, vec3(0.2126, 0.7152, 0.0722));
    const vec3 kDark = vec3(0.02, 0.02, 0.03), kLight = vec3(0.97, 0.96, 0.9);
    bool outer = uRim > uDotPx * 0.3;
    bool darkInner = luma > 0.45 && vColour.a < 0.5;
    vec3 inner = vColour.a > 1.5 ? vec3(0.62, 0.62, 0.62) : vColour.a > 0.5 ? vec3(0.75, 0.92, 1.0) : darkInner ? kDark : kLight;
    bool innerLight = !darkInner;
    vec3 outerRim = innerLight ? mix(kDark, vec3(0.55, 0.12, 0.04), vFight.x) : kLight;
    oColor = vec4(uRim > 0.0 ? (outer ? outerRim : inner) : flare, alpha);
}
)";

}  // namespace illyria::game::shaders
