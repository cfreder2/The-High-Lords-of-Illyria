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
vec4 climateAt(vec2 p) { return textureLod(uClimate, (p - uClimateRect.xy) * uClimateRect.zw, 0.0); }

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
// The colour of inland water, one for rivers, lakes and pools, from how deep it is in metres: the bed shows through
// the shallows, silt-green gives way to deep blue by three metres. The battlefield's water, the far land's and the
// far river ribbons all use it, so a river runs into a lake (or a lake into a river) without a change of colour.
vec3 inlandWater(float depth, vec2 p) {
    vec3 bed = mix(vec3(0.46, 0.40, 0.30), vec3(0.36, 0.34, 0.26), valueNoise2(p * 0.7));
    // (Peat-dark and green, as the rivers of a moorland are: no swimming-pool blue.)
    vec3 water = mix(vec3(0.15, 0.28, 0.23), vec3(0.04, 0.11, 0.14), smoothstep(0.5, 3.0, depth));
    return mix(bed, water, 1.0 - exp(-max(depth, 0.0) * 1.6));
}
// The energy of the waves on a shore, 0..1, from the surface level of the water (the sea is at 0 and rivers reach it at their
// mouths; a lake stands higher) and how fast it flows (rivers run, lakes and the sea do not). The sea: the full swell; a lake: a
// gentle lap; a river: none, and a river's mouth dies away up the estuary as the current takes over. The one rule the battlefield's
// land and water, the close-up land and the far land all use (the same classification as the far land's inland/sea split, 0.8 m).
float shoreEnergy(float surface, float flowSpeed) {
    float sea = 1.0 - smoothstep(0.5, 1.1, surface);
    return mix(0.13, 1.0, sea) * (1.0 - smoothstep(0.04, 0.3, flowSpeed));
}
// One wave of the lapping at a shore (shoreSwash adds a second behind it). `u`: the height of the ground over the water (below it
// when negative), `grad`: how steep the ground is (rise over run), `tt`: the wave's time in periods (its whole part is which wave,
// so each wave has its own size), `scale`: its share of the full size. Returns (foam, wet, sheet).
vec3 swashWave(vec2 p, float u, float grad, float e, float px, float tt, float scale, float set) {
    float k = floor(tt), tau = fract(tt);
    float rise = 0.3;
    float reach = mix(0.1, 1.0, e);  // how far out (metres of water over the bed) the wave is first seen
    // This wave's run-up (metres of height up the beach: a sea wave 1 to 3 m along a gentle beach, a lake's a few cm to 30 cm),
    // its own size, and the last wave's.
    float a0 = mix(0.03, 0.2, e);
    float amp = a0 * scale * (0.4 + 0.9 * valueNoise2(p / 60.0 + vec2(k * 7.31, k * 3.17))) * (0.55 + 0.9 * set);
    float ampPrev = a0 * scale * (0.4 + 0.9 * valueNoise2(p / 60.0 + vec2((k - 1.0) * 7.31, (k - 1.0) * 3.17))) * (0.55 + 0.9 * set);
    float front = tau < rise ? -reach + (amp + reach) * sin(tau / rise * 1.5708) : amp * cos((tau - rise) / (1.0 - rise) * 1.5708);
    float fade = smoothstep(0.0, 0.1, tau) * (1.0 - smoothstep(0.88, 1.0, tau));
    // The foam: a thin bright line at the front, lacy foam behind it that thins as the water runs back.
    float wm = mix(0.1, 0.4, e) + px * 1.5;  // metres across
    float wv = wm * clamp(grad, 0.03, 1.0);
    float d = front - u;
    float trail = tau < rise ? 1.0 : 1.0 - clamp((tau - rise) / 0.55, 0.0, 1.0);
    float lace = 0.55 + 0.45 * valueNoise2(p * 2.6 + vec2(k * 3.7, -uTime * 0.3));
    float edge = smoothstep(0.0, wv * 0.25, d) * (1.0 - smoothstep(wv * 0.25, wv * 1.1, d));
    float behind = smoothstep(0.0, wv * 0.5, d) * (1.0 - smoothstep(wv * 0.5, wv * (2.0 + 6.0 * e), d)) * lace * trail * 0.6;
    float foam = (edge + behind) * fade * mix(0.55, 1.0, e);
    // The water lying on the beach behind the front, and the sand it leaves dark, drying over some seconds.
    float over = u > 0.0 ? smoothstep(0.0, wv * 0.4, d) * fade : 0.0;
    float wet = over;
    if (u > 0.0) {
        float dry = mix(3.0, 8.0, e);
        float y = u < amp ? acos(clamp(u / max(amp, 1e-4), 0.0, 1.0)) * 0.63662 : 2.0;
        float pass = rise + (1.0 - rise) * y;
        if (tau > rise && tau > pass && y <= 1.0) wet = max(wet, exp(-(tau - pass) * mix(12.0, 7.0, e) / dry * 1.0) );
        float yp = u < ampPrev ? acos(clamp(u / max(ampPrev, 1e-4), 0.0, 1.0)) * 0.63662 : 2.0;
        if (yp <= 1.0) wet = max(wet, exp(-(tau + 1.0 - (rise + (1.0 - rise) * yp)) * mix(12.0, 7.0, e) / dry));
    }
    return vec3(foam, wet, over);
}
// The waves lapping a shore, from the ground height `u` over the water: the water's own, the land's, the close-up land's and the far
// land's one function. Waves are staggered along the shore by position (they do not pulse in step), their sets swell and ebb over
// minutes, and a sea shore sometimes has a second wave on the heels of the first. Returns (foam, wet sand, water over the beach).
vec3 shoreSwash(vec2 p, float u, float grad, float energy, float px) {
    if (energy < 0.01) return vec3(0.0);
    float period = mix(14.0, 7.5, energy) * (0.85 + 0.3 * valueNoise2(p / 90.0 + 3.1));
    float phase = valueNoise2(p / 45.0 + 11.0) * 9.0 + valueNoise2(p / 11.0) * 1.5;
    float set = 0.5 + 0.5 * sin(uTime * 0.05 + valueNoise2(p / 140.0 + 5.0) * 9.0);
    float tt = uTime / period + phase;
    vec3 w = swashWave(p, u, grad, energy, px, tt, 1.0, set);
    if (energy > 0.55 && hash12(vec2(floor(tt), floor(p.x / 70.0 + p.y / 90.0))) > 0.45) {
        vec3 w2 = swashWave(p, u, grad, energy, px, tt - 0.3, 0.6, set);
        w = max(w, w2);
    }
    return w;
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
vec3 throughAir(vec3 c, vec3 world, float share) {
    float d = distance(uEye, world);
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
// The sea seen from afar, one function for every sea the player can see: the far land's, the sea beyond the map and the
// battlefield's own water where it is open sea (kWaterFs gives way to this as the camera rises), so that no edge of the
// map or of the battlefield shows as a change of colour or of waves. `depthM`: metres of water over the bed. Returns
// the lit colour: shallows teal to deep blue, a swell, chop and glints, and the foam of a shore, which is kept to the
// shallows (the foam band widens with the pixel so that it reads from high up, and must not run out over the shelf, where the
// sea bed is only 5 to 13 m down all the way to the edge of the map).
// Value noise and its slope (a quintic, so no grid creases); the caller turns the lattice.
vec3 noised2(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0), du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    float a = hash12(i), b = hash12(i + vec2(1.0, 0.0)), c = hash12(i + vec2(0.0, 1.0)), d = hash12(i + vec2(1.0, 1.0));
    return vec3(a + (b - a) * u.x + (c - a) * u.y + (a - b - c + d) * u.x * u.y, du * vec2(b - a + (a - b - c + d) * u.y, c - a + (a - b - c + d) * u.x));
}
// The slope of the sea's chop, the one ripple function of every water the player can see (the battlefield's sea, the close-up
// land's, the far land's, the sea beyond the map): position and time only, so the water is the same wave wherever and at
// whatever height it is looked at, in four wavelengths from 7 m down to a metre, each fading out as it falls under a few pixels
// (`px`, metres a pixel) instead of aliasing into grit; each octave's lattice is turned, so no grid of tiles shows.
vec2 seaChop(vec2 p, float px, float t) {
    const mat2 R = mat2(0.8, -0.6, 0.6, 0.8);
    mat2 Ro = mat2(1.0, 0.0, 0.0, 1.0);
    vec2 g = vec2(0.0);
    float lam = 7.0;
    for (int k = 0; k < 4; ++k) {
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
vec3 farSea(vec2 p, vec3 world, float depthM) {
    // Open sea reads as deep wherever it is more than a few metres down: the continental shelf is only 5 to 13 m under the sea, the
    // battlefield's bed and the far land's field are at those depths, and the sea beyond the field is a flat 12, so by the bed's
    // own depth the sea showed a pale rectangle at the battlefield and a hard line at the field's edge. Only the shallows keep
    // their depth (the teal shelf, the foam, which read from 0 to 3 m).
    depthM = mix(depthM, max(depthM, 12.0), smoothstep(2.5, 7.0, depthM));
    float depth = clamp(depthM / 12.0, 0.0, 1.0);
    float t = uTime;
    float pxm = uPxScale * distance(uEye, world);
    vec3 albedo = mix(vec3(0.22, 0.50, 0.50), vec3(0.06, 0.19, 0.34), smoothstep(0.0, 0.6, depth));
    vec2 g = vec2(0.8, 0.6) * cos(dot(p, vec2(0.8, 0.6)) * 0.09 - t * 1.1) * 0.10;
    g += vec2(-0.3, 0.95) * cos(dot(p, vec2(-0.3, 0.95)) * 0.16 - t * 1.6) * 0.06;
    g += seaChop(p, pxm, t);
    vec3 n = normalize(vec3(-g, 1.0));
    // The sea: lines of foam roll in over the shallows and break on the sand.
    float foam = shoreSwash(p, -depth * 12.0, 0.1, 1.0, uPxScale * distance(uEye, world)).x * (1.0 - smoothstep(1.0, 3.0, depthM));
    albedo = mix(albedo, vec3(0.93, 0.95, 0.96), foam);
    vec3 light = lightOf(0.18 + 0.14 * n.z, 0.95 * max(dot(n, kSun), 0.0) * cloudShade(p));
    vec3 h = normalize(kSun + normalize(uEye - world));
    return albedo * light + kSunlight * 0.75 * pow(max(dot(n, h), 0.0), 90.0) * 0.6 * (1.0 - foam);
}
// How much of the sea a water surface is, by its level above the sea's: a river's surface falls to nothing over the flare of its
// mouth (Continent::computeRiverSurfaces), so by level alone the estuary runs from the river's look into the sea's, in the far
// land, the ribbons and the battlefield's water alike. A lake stands higher and is none of it.
float seaWeight(float surface) { return 1.0 - smoothstep(0.1, 2.0, surface); }
// Inland water from afar (rivers' ribbons, lakes, pools): the one colour, from depth in metres: the bed shows through the
// shallows and the silt-green gives way to deep blue, as on the battlefield (inlandWater), with the lake's lighter, shaded look.
vec3 farInland(vec2 p, float depthM) {
    vec3 bed = mix(vec3(0.46, 0.40, 0.30), vec3(0.36, 0.34, 0.26), valueNoise2(p * 0.7)) * 0.8;
    return mix(bed, inlandWater(depthM, p), clamp(0.55 + depthM * 0.3, 0.55, 0.95)) * (0.8 + 0.2 * cloudShade(p)) * kDay;
}

// The still water's finish from afar, one function for the far land's lakes and the river ribbons that run into them (so a river
// and the lake it feeds are one sheet, with no seam where the ribbon gives way): the sky in the surface, more at grazing angles,
// a broad glitter in the sun, and slow patches of light and dark. `lake`: 1 for still inland water, 0 where the sea's own look rules.
vec3 farWaterSheen(vec3 w, vec2 p, vec3 world, float lake) {
    vec3 v = normalize(uEye - world);
    vec3 wn = normalize(vec3(-seaChop(p, uPxScale * distance(uEye, world), uTime) * 0.45, 1.0));  // (kWaterFs: the same ripple)
    float fres = 0.03 + 0.5 * pow(1.0 - max(wn.z * v.z + dot(wn.xy, v.xy), 0.0), 4.0);
    vec3 sky = mix(kSky, kZenith * 1.15, clamp(reflect(-v, wn).z, 0.0, 1.0));
    w = mix(w, sky * (0.8 + 0.2 * cloudShade(p)), clamp(fres * lake, 0.0, 0.5));
    vec3 h = normalize(kSun + v);
    w += kSunlight * 0.75 * (pow(max(dot(wn, h), 0.0), 140.0) * 0.5 + pow(max(dot(wn, h), 0.0), 20.0) * 0.07) * lake * cloudShade(p);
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
inline const char* kTerrainVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
out vec3 vWorld;
out vec3 vNormal;
out float vHollow;
void main() {
    vWorld = aPos;
    vNormal = aNormal;
    vHollow = hollowAt(aPos.xy, aPos.z);
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";
// The close-up land off the battlefield: one 16 x 16 cell grid per chunk,
// instanced, its heights from the (repeating) height texture, with a skirt
// hanging from its edges to hide any crack with the coarser land.
inline const char* kPatchVs = R"(
layout(location = 0) in vec3 aGrid;   // sample in the chunk (0..16), and 1 on the skirt
layout(location = 1) in vec2 aChunk;  // per instance: the chunk's corner
out vec3 vWorld;
out vec3 vNormal;
out float vHollow;
void main() {
    vec2 c = floor(aChunk / uCellSize + 0.5) + aGrid.xy;
    float z = heightTexel(c);
    float l = heightTexel(c - vec2(1, 0)), r = heightTexel(c + vec2(1, 0));
    float d = heightTexel(c - vec2(0, 1)), u = heightTexel(c + vec2(0, 1));
    vNormal = normalize(vec3(l - r, d - u, 2.0 * uCellSize));
    vWorld = vec3(c * uCellSize, z - aGrid.z * 10.0);
    vHollow = hollowAt(c * uCellSize, z);
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";
#define ILLYRIA_TERRAIN_FS R"(
in vec3 vWorld;
in vec3 vNormal;
in float vHollow;
out vec4 oColor;

float valueNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), u.x),
               mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), u.x), u.y);
}
uniform sampler2D uGround;  // R8: ground type / 16, one texel per terrain cell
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

// Fades a pattern of feature size `size` metres out before it shimmers.
float detailFade(float size, float px) { return 1.0 - smoothstep(size * 0.35, size * 1.2, px); }
// Where the rock's fine noise is sampled: turned off the world's axes and warped, so that its cells (0.3 m) do not read as a grid of
// square pixels on a cliff or an isle's top seen from 15 to 40 m (the bare value noise is aligned to the axes, its corners at random).
vec2 rockCoord(vec2 p) {
    vec2 w = vec2(valueNoise(p * 0.9), valueNoise(p * 0.9 + 5.0)) - 0.5;
    return mat2(0.8, -0.6, 0.6, 0.8) * p + w * 0.9;
}

void main() {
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
    // Blend the ground colours of the four nearest cells, and their kinds.
    vec2 c = p / uCellSize - 0.5;
    ivec2 i0 = ivec2(floor(c));
    vec2 f = fract(c);
    int g00 = groundAt(i0), g10 = groundAt(i0 + ivec2(1, 0)), g01 = groundAt(i0 + ivec2(0, 1)), g11 = groundAt(i0 + ivec2(1, 1));
    vec3 albedo = mix(mix(groundColor(g00, broad, fine), groundColor(g10, broad, fine), f.x),
                      mix(groundColor(g01, broad, fine), groundColor(g11, broad, fine), f.x), f.y);
    vec4 w00 = vec4(g00 == 0, g00 == 2, g00 == 6, g00 == 3), w10 = vec4(g10 == 0, g10 == 2, g10 == 6, g10 == 3);
    vec4 w01 = vec4(g01 == 0, g01 == 2, g01 == 6, g01 == 3), w11 = vec4(g11 == 0, g11 == 2, g11 == 6, g11 == 3);
    vec4 kind = mix(mix(w00, w10, f.x), mix(w01, w11, f.x), f.y);  // plains, forest, rock, swamp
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
        // Close to: the thatch the blades stand in (lying stalks, two ways across each other) and grit in the bare soil.
        float close = detailFade(0.03, px);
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
        float bump = 0.06 * near * detailFade(0.4, px);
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
        dirt = mix(dirt, mix(dirt, albedo, 0.7), fringe);  // grass blends in at the edge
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
    // Banks: the riverbed under the water, gravel and mud at the waterline,
    // a dark wet band above it (the nearest water surface, not one level).
    {
        ivec2 cc = ivec2(floor(p / uCellSize));
        float surf = -1e9, nearby = 0.0;  // and how much wet sample is about (each fades out with its distance)
        // The 2x2 samples about p: every wet one within a cell counts, fading to nothing at a cell's distance, so the band
        // follows the waterline and not the grid's cells. (The ring of twelve beyond them is a whole cell or more from p,
        // where the weight is already nothing: it was fetched for no pixel's sake.)
        for (int k = 0; k < 4; ++k) {
            ivec2 o = ivec2(k & 1, k >> 1);
            float w = texelFetch(uWaterTex, texCell(vec2(cc + o), uCells), 0).r;
            if (w > -1000.0) {
                float here = 1.0 - smoothstep(0.25 * uCellSize, uCellSize, distance(p, vec2(cc + o) * uCellSize));
                nearby += here;
                if (here > 0.0) surf = max(surf, w);
            }
        }
        if (surf > -1000.0) {
            float above = vWorld.z - surf;
            float reach = clamp(nearby, 0.0, 1.0);
            float wet = (1.0 - smoothstep(0.05, 0.8 + fine * 0.5, above)) * smoothstep(-0.25, -0.02, above) * reach;
            albedo = mix(albedo, albedo * vec3(0.6, 0.56, 0.5) + vec3(0.03, 0.02, 0.0), wet);
            float line = (1.0 - smoothstep(0.0, 0.22 + fine * 0.1, abs(above - 0.04))) * reach;
            vec3 gravel = mix(vec3(0.50, 0.46, 0.39), vec3(0.36, 0.30, 0.22), valueNoise(p * 3.3));
            albedo = mix(albedo, gravel, line * 0.75);
            // Under the water: the bed, fading in over the last few centimetres.
            float under = 1.0 - smoothstep(-0.12, 0.0, above);
            albedo = mix(albedo, mix(vec3(0.40, 0.36, 0.27), vec3(0.30, 0.30, 0.22), valueNoise(p * 0.8)), 0.75 * under * reach);
            albedo = uwBed(albedo, p, under * reach);  // (under water: silt, algae, ripples)
            // Waves running up the beach (shoreSwash): a bright foam edge, the water's sheet, the sand it leaves dark.
            if (above > -0.3 && above < 3.5 && reach > 0.5) {
                float flowSpeed = length(texelFetch(uFlow, texCell(vec2(ivec2(floor(p / uCellSize + 0.5))), uCells), 0).rg * 2.0 - 1.0);
                float energy = shoreEnergy(surf, flowSpeed);
                if (energy > 0.01) {
                    float grad = sqrt(max(1.0 - n.z * n.z, 0.0)) / max(n.z, 0.2);
                    vec3 sw = shoreSwash(p, above, grad, energy, px);
                    albedo = mix(albedo, albedo * vec3(0.56, 0.52, 0.48), sw.y * 0.75);
                    albedo = mix(albedo, albedo * 0.8 + vec3(0.02, 0.05, 0.06), sw.z * 0.5);
                    albedo = mix(albedo, vec3(0.94, 0.96, 0.96), sw.x * 0.95);
                }
            }
        }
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
    bool onDeck = iCentre.z > groundZ(iCentre.xy) + 0.12;
    vec3 world = vec3(xy, (onField && !onDeck ? groundZ(xy) : iCentre.z) + lift);
    vUv = corner;
    vGround = xy;
    vHigh = world.z;
    vParams = iParams;
    vExtra = iExtra;
    vFog = uwFogFactor(fogFactor(distance(uEye, world)), distance(uEye, world));
    gl_Position = uViewProj * vec4(world, 1.0);
    if (iParams.w > 19.5) {
        // The rings about a man picked out are read through the grass he stands in: as deep as if they lay half a metre nearer.
        vec4 nearer = uViewProj * vec4(world + normalize(uEye - world) * 0.5, 1.0);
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
in float vFog;
uniform sampler2D uBurn;  // the fire's map (burnWarp)
out vec4 oColor;

vec3 bloodColor(float age) {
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
        float clod = step(0.9, hash12(floor(vUv * 30.0) + seed * 17.0)) * step(lipAt, r) * (1.0 - smoothstep(0.5, 0.95, r));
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
    if (type < 0.5 || (type > 2.5 && type < 5.5)) color.rgb *= kDay;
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
        vec3 base = vec3(iPos.xy, groundZ(iPos.xy));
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
    vec3 base = vec3(iPos.xy, groundZ(iPos.xy));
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

// ---------------------------------------------------------------- sprites
// Per instance: feet position, team colour, info (plan, moving, mirror, phase),
// style (weapon, head, shield, flags), body colour, size (height, width), selected.
inline const char* kSpriteVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in vec3 iColor;
layout(location = 2) in vec4 iInfo;
layout(location = 3) in vec4 iStyle;
layout(location = 4) in vec3 iBody;
layout(location = 5) in vec2 iSize;
layout(location = 6) in float iSelected;
out vec2 vUv;
flat out vec3 vColor;
flat out vec4 vInfo;
flat out vec4 vStyle;
flat out vec3 vBody;
flat out float vAspect;
flat out float vDot;
flat out float vSelected;
out float vFog;
flat out float vShade;
void main() {
    float height = iSize.x;
    float dist = distance(uEye, iPos);
    float px = uPxScale * dist;
    // Never smaller than a few pixels: zoomed out, armies read as ants.
    float minSize = px * 4.5;
    float size = max(height, minSize);
    bool isUnit = iInfo.x < 8.5;
    vDot = (isUnit && height < minSize * 1.6) ? 1.0 : 0.0;
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    float aspect = vDot > 0.5 ? 1.0 : iSize.y;
    float width = size * aspect;
    // Projectiles and gibs are centred on their position; units stand on it.
    vec3 base = iPos + (vDot > 0.5 ? vec3(0.0, 0.0, size * 0.25) : vec3(0.0)) - (isUnit ? vec3(0.0) : vec3(0.0, 0.0, size * 0.5));
    vec3 world = base + uCamRight * ((corner.x - 0.5) * width) + vec3(0.0, 0.0, corner.y * size);
    vUv = corner;
    vColor = iColor;
    vInfo = iInfo;
    vStyle = iStyle;
    vBody = iBody;
    vAspect = aspect;
    vSelected = iSelected;
    vFog = uwFogFactor(fogFactor(dist), dist);
    vShade = 0.72 + 0.28 * shadowAt(iPos + vec3(0.0, 0.0, height * 0.6), vec3(0.0, 0.0, 1.0)) * cloudShade(iPos.xy);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kSpriteFs = R"(
in vec2 vUv;
flat in vec3 vColor;
flat in vec4 vInfo;
flat in vec4 vStyle;
flat in vec3 vBody;
flat in float vAspect;
flat in float vDot;
flat in float vSelected;
in float vFog;
flat in float vShade;
out vec4 oColor;

vec3 gCol;
float gA;
// Paint a shape (signed distance d < 0 inside) with a thin dark outline.
void paint(float d, vec3 c) {
    if (d < 0.0) { gCol = d > -0.012 ? c * 0.45 : c; gA = 1.0; }
}
float sdSeg(vec2 p, vec2 a, vec2 b, float r) {
    vec2 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0)) - r;
}
float sdBox(vec2 p, vec2 c, vec2 h) {
    vec2 d = abs(p - c) - h;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}
float sdCircle(vec2 p, vec2 c, float r) { return length(p - c) - r; }
float sdEll(vec2 p, vec2 c, vec2 r) { return (length((p - c) / r) - 1.0) * min(r.x, r.y); }
float sdTri(vec2 p, vec2 a, vec2 b, vec2 c) {
    vec2 e0 = b - a, e1 = c - b, e2 = a - c;
    vec2 v0 = p - a, v1 = p - b, v2 = p - c;
    vec2 pq0 = v0 - e0 * clamp(dot(v0, e0) / dot(e0, e0), 0.0, 1.0);
    vec2 pq1 = v1 - e1 * clamp(dot(v1, e1) / dot(e1, e1), 0.0, 1.0);
    vec2 pq2 = v2 - e2 * clamp(dot(v2, e2) / dot(e2, e2), 0.0, 1.0);
    float s = sign(e0.x * e2.y - e0.y * e2.x);
    vec2 d = min(min(vec2(dot(pq0, pq0), s * (v0.x * e0.y - v0.y * e0.x)),
                     vec2(dot(pq1, pq1), s * (v1.x * e1.y - v1.y * e1.x))),
                 vec2(dot(pq2, pq2), s * (v2.x * e2.y - v2.y * e2.x)));
    return -sqrt(d.x) * sign(d.y);
}
bool flag(float flags, float bit) { return mod(floor(flags / bit), 2.0) > 0.5; }

const vec3 kSkin = vec3(0.86, 0.68, 0.55);
const vec3 kSteel = vec3(0.66, 0.68, 0.72);
const vec3 kWood = vec3(0.45, 0.30, 0.15);
const vec3 kLeg = vec3(0.24, 0.19, 0.14);
const vec3 kGold = vec3(0.95, 0.78, 0.25);

// Weapon held in the front hand at h.
void weapon(vec2 q, float w, vec2 h, float bulk) {
    if (w < 0.5) return;
    if (w < 1.5) { paint(sdSeg(q, h, h + vec2(0.1, 0.34), 0.018), kSteel); paint(sdSeg(q, h - vec2(0.03, 0.0), h + vec2(0.03, 0.0), 0.014), kGold); }
    else if (w < 2.5) { paint(sdSeg(q, h - vec2(0.02, 0.06), h + vec2(0.07, 0.3), 0.016), kWood); paint(sdEll(q, h + vec2(0.1, 0.27), vec2(0.07, 0.055) * bulk), kSteel); }
    else if (w < 3.5) { paint(sdSeg(q, h - vec2(0.09, 0.25), h + vec2(0.13, 0.43), 0.013), kWood); paint(sdTri(q, h + vec2(0.11, 0.39), h + vec2(0.16, 0.39), h + vec2(0.15, 0.47)), kSteel); }
    else if (w < 4.5) {
        float br = length(q - (h + vec2(-0.08, 0.04)));
        if (q.x > h.x - 0.02 && br > 0.2 && br < 0.235) { gCol = vec3(0.52, 0.34, 0.16); gA = 1.0; }
        if (abs(q.x - (h.x - 0.06)) < 0.007 && abs(q.y - h.y - 0.04) < 0.19) { gCol = vec3(0.92); gA = 1.0; }
    }
    else if (w < 5.5) { paint(sdSeg(q, vec2(h.x + 0.02, 0.04), h + vec2(0.04, 0.36), 0.016), kWood); paint(sdCircle(q, h + vec2(0.04, 0.39), 0.045), vec3(1.0, 0.6, 0.15)); }
    else if (w < 6.5) { paint(sdSeg(q, h, h + vec2(0.05, 0.12), 0.012), kWood); paint(sdEll(q, h + vec2(0.09, 0.13), vec2(0.05, 0.02)), kSteel); paint(sdEll(q, h + vec2(-0.12, -0.05), vec2(0.06, 0.05)), vec3(0.4, 0.3, 0.15)); }
    else if (w < 7.5) {
        paint(sdCircle(q, h + vec2(0.02, 0.02), 0.06), vec3(0.32, 0.22, 0.12));
        paint(sdSeg(q, h + vec2(0.04, 0.07), h + vec2(0.08, 0.12), 0.006), vec3(0.8));
        if (sdCircle(q, h + vec2(0.085, 0.13), 0.02 + 0.01 * sin(uTime * 30.0)) < 0.0) { gCol = vec3(1.0, 0.85, 0.3); gA = 1.0; }
    }
    else if (w < 8.5) { paint(sdSeg(q, h - vec2(0.02, 0.05), h + vec2(0.12, 0.34), 0.04 * bulk), vec3(0.38, 0.26, 0.14)); }
    else if (w < 9.5) { paint(sdSeg(q, h - vec2(0.05, 0.2), h + vec2(0.08, 0.42), 0.014), vec3(0.2)); paint(sdBox(q, h + vec2(0.08, 0.43), vec2(0.05, 0.008)), vec3(0.2)); paint(sdSeg(q, h + vec2(0.03, 0.43), h + vec2(0.03, 0.5), 0.008), vec3(0.2)); paint(sdSeg(q, h + vec2(0.13, 0.43), h + vec2(0.13, 0.5), 0.008), vec3(0.2)); }
    else if (w < 10.5) { paint(sdSeg(q, h - vec2(0.02, 0.04), h + vec2(0.16, 0.48), 0.026), kSteel * 1.1); paint(sdSeg(q, h + vec2(-0.04, 0.02), h + vec2(0.06, -0.01), 0.016), kGold); }
    else { paint(sdSeg(q, h - vec2(0.15, 0.04), h + vec2(0.45, 0.12), 0.02), kWood); paint(sdTri(q, h + vec2(0.4, 0.1), h + vec2(0.4, 0.14), h + vec2(0.52, 0.125)), kSteel); }
}

// Standing figure, facing +x, feet at y = 0, top of head near y = 1.
void humanoid(vec2 q, vec3 team, vec4 style, vec3 body, bool moving, float phase) {
    float flags = style.w;
    float bulk = flag(flags, 4.0) ? 1.35 : 1.0;
    bool robe = flag(flags, 1.0);
    bool monster = flag(flags, 4.0) && (style.y > 2.5 && style.y < 3.5 || style.y > 6.5 && style.y < 7.5 || style.x > 7.5 && style.x < 8.5);
    vec3 skin = body;
    float swing = moving ? sin(uTime * 9.0 + phase) * 0.07 : 0.0;
    if (flag(flags, 2.0)) {
        float flap = sin(uTime * 6.0 + phase) * 0.06;
        vec3 wing = style.y > 5.5 && style.y < 6.5 ? vec3(0.96, 0.95, 0.9) : vec3(0.18, 0.08, 0.12);
        paint(sdEll(q, vec2(-0.22, 0.74 + flap), vec2(0.3, 0.1)), wing);
        paint(sdEll(q, vec2(-0.1, 0.84 + flap), vec2(0.22, 0.08)), wing * 0.9);
    }
    if (flag(flags, 32.0)) paint(sdSeg(q, vec2(-0.08, 0.45), vec2(-0.28, 0.2 + swing), 0.018), skin * 0.8);
    if (!robe) {
        vec3 legC = monster || style.x > 7.5 && style.x < 8.5 ? skin * 0.8 : kLeg;
        paint(sdSeg(q, vec2(-0.05, 0.46), vec2(-0.07 + swing, 0.04), 0.045 * bulk), legC * 0.85);
        paint(sdSeg(q, vec2(0.05, 0.46), vec2(0.07 - swing, 0.04), 0.045 * bulk), legC);
    }
    // Back arm.
    paint(sdSeg(q, vec2(-0.1 * bulk, 0.72), vec2(-0.15 * bulk, 0.5), 0.035 * bulk), monster ? skin * 0.85 : team * 0.7);
    if (robe) {
        float hw = 0.11 + (0.66 - q.y) * 0.14;
        paint(max(sdBox(q, vec2(0.0, 0.34), vec2(0.3, 0.32)), abs(q.x) - hw), team * 0.75);
    }
    vec3 torso = monster ? skin : (flag(flags, 64.0) ? kSkin : team);
    paint(sdBox(q, vec2(0.0, 0.6), vec2(0.12 * bulk, 0.15)) - 0.02, torso);
    if (monster || flag(flags, 64.0)) paint(sdBox(q, vec2(0.0, 0.47), vec2(0.13 * bulk, 0.05)), team);
    else paint(sdBox(q, vec2(0.0, 0.47), vec2(0.125 * bulk, 0.02)), vec3(0.3, 0.22, 0.12));
    // Head.
    float head = style.y;
    vec3 face = (head > 4.5 && head < 5.5) ? vec3(0.86, 0.83, 0.72) : (monster ? skin : kSkin);
    vec2 hc = vec2(0.0, 0.85);
    float hr = 0.085 * (bulk > 1.0 ? 1.1 : 1.0);
    if (head > 2.5 && head < 3.5) {
        paint(sdEll(q, hc, vec2(0.1, 0.085)), skin);
        paint(sdEll(q, hc + vec2(0.08, -0.03), vec2(0.06, 0.045)), skin * 0.7);
        paint(sdSeg(q, hc + vec2(-0.04, 0.06), hc + vec2(-0.13, 0.13), 0.016), vec3(0.9, 0.86, 0.75));
        paint(sdSeg(q, hc + vec2(0.03, 0.06), hc + vec2(0.11, 0.14), 0.016), vec3(0.9, 0.86, 0.75));
    } else {
        paint(sdCircle(q, hc, hr), face);
        if (head > 4.5 && head < 5.5) {
            vec3 eye = flag(flags, 16.0) ? vec3(0.4, 1.0, 0.6) : vec3(0.1);
            if (length(q - hc - vec2(0.035, 0.01)) < 0.018) { gCol = eye; gA = 1.0; }
        }
    }
    if (head > 0.5 && head < 1.5) { paint(max(sdCircle(q, hc + vec2(0.0, 0.005), hr + 0.012), hc.y - q.y), kSteel); paint(sdBox(q, hc + vec2(0.05, -0.02), vec2(0.008, 0.04)), kSteel); }
    else if (head > 1.5 && head < 2.5) { paint(max(sdCircle(q, hc + vec2(-0.01, 0.01), hr + 0.02), (hc.y - 0.02) - q.y + (q.x - hc.x) * 0.6), team * 0.55); }
    else if (head > 3.5 && head < 4.5) { paint(sdTri(q, hc + vec2(-0.12, 0.05), hc + vec2(0.12, 0.05), hc + vec2(-0.02, 0.2)), team * 0.6); }
    else if (head > 5.5 && head < 6.5) { float d = abs(length((q - hc - vec2(0.0, 0.13)) / vec2(1.0, 0.35)) - 0.07); if (d < 0.012) { gCol = kGold; gA = 1.0; } }
    else if (head > 6.5 && head < 7.5) { paint(sdTri(q, hc + vec2(-0.06, 0.05), hc + vec2(-0.02, 0.06), hc + vec2(-0.08, 0.15)), vec3(0.15)); paint(sdTri(q, hc + vec2(0.02, 0.06), hc + vec2(0.06, 0.05), hc + vec2(0.08, 0.15)), vec3(0.15)); }
    else if (head > 7.5 && head < 8.5) { paint(max(sdCircle(q, hc, hr + 0.014), hc.y - q.y), kSteel); paint(sdEll(q, hc + vec2(0.03, -0.07), vec2(0.07, 0.07)), vec3(0.62, 0.36, 0.16)); }
    else if (head > 8.5) { paint(sdBox(q, hc + vec2(0.0, 0.07), vec2(0.07, 0.02)), kGold); paint(sdTri(q, hc + vec2(-0.07, 0.08), hc + vec2(-0.03, 0.08), hc + vec2(-0.05, 0.13)), kGold); paint(sdTri(q, hc + vec2(0.03, 0.08), hc + vec2(0.07, 0.08), hc + vec2(0.05, 0.13)), kGold); }
    // Front arm, weapon, shield.
    vec2 hand = vec2(0.16 * bulk, 0.55);
    paint(sdSeg(q, vec2(0.1 * bulk, 0.72), hand, 0.035 * bulk), monster ? skin : (flag(flags, 64.0) ? kSkin : team * 0.85));
    weapon(q, style.x, hand, bulk);
    if (style.z > 0.5) {
        vec2 sc = vec2(0.13 * bulk, 0.55);
        float d = style.z < 1.5 ? sdCircle(q, sc, 0.11) : sdEll(q, sc - vec2(0.0, 0.03), vec2(0.13, 0.19));
        if (d < 0.0) { gCol = d > -0.025 ? kSteel * 0.8 : team * 0.65; gA = 1.0; }
        paint(sdCircle(q, sc, 0.03), kSteel);
    }
}

// A horse (or unicorn) facing +x, hooves at y = 0, back near y = 0.55.
void horse(vec2 q, vec3 coat, bool moving, float phase, bool barding, vec3 team) {
    float g = moving ? sin(uTime * 12.0 + phase) : 0.0;
    paint(sdSeg(q, vec2(-0.4, 0.5), vec2(-0.55, 0.28 + g * 0.03), 0.03), coat * 0.5);
    paint(sdSeg(q, vec2(-0.3, 0.4), vec2(-0.32 - g * 0.1, 0.02), 0.04), coat * 0.8);
    paint(sdSeg(q, vec2(0.28, 0.4), vec2(0.3 + g * 0.1, 0.02), 0.04), coat * 0.8);
    paint(sdEll(q, vec2(-0.02, 0.45), vec2(0.42, 0.13)), coat);
    paint(sdSeg(q, vec2(-0.24, 0.4), vec2(-0.22 + g * 0.1, 0.02), 0.04), coat * 0.9);
    paint(sdSeg(q, vec2(0.22, 0.4), vec2(0.2 - g * 0.1, 0.02), 0.04), coat * 0.9);
    paint(sdSeg(q, vec2(0.3, 0.5), vec2(0.44, 0.69), 0.07), coat);
    paint(sdSeg(q, vec2(0.45, 0.69), vec2(0.6, 0.62), 0.055), coat);
    paint(sdTri(q, vec2(0.4, 0.74), vec2(0.45, 0.74), vec2(0.42, 0.8)), coat * 0.8);
    if (barding) paint(max(sdEll(q, vec2(-0.02, 0.45), vec2(0.43, 0.14)), q.y - 0.47), team * 0.8);
}

void rider(vec2 q, vec3 team, vec4 style, vec2 seat, bool lance) {
    paint(sdSeg(q, seat + vec2(0.0, 0.0), seat + vec2(0.08, -0.14), 0.035), kLeg);
    paint(sdBox(q, seat + vec2(0.0, 0.13), vec2(0.07, 0.12)) - 0.015, team);
    vec2 hc = seat + vec2(0.0, 0.31);
    paint(sdCircle(q, hc, 0.06), kSkin);
    if (style.y > 0.5 && style.y < 1.5) paint(max(sdCircle(q, hc, 0.07), hc.y - q.y), kSteel);
    vec2 hand = seat + vec2(0.12, 0.1);
    paint(sdSeg(q, seat + vec2(0.05, 0.2), hand, 0.028), team * 0.85);
    weapon(q, style.x, hand, 1.0);
    if (style.z > 0.5) { paint(sdCircle(q, seat + vec2(0.07, 0.1), 0.08), team * 0.65); paint(sdCircle(q, seat + vec2(0.07, 0.1), 0.02), kSteel); }
}

void wings(vec2 q, vec2 root, vec3 c, float phase, float span) {
    float flap = sin(uTime * 7.0 + phase);
    vec2 tip = root + vec2(-0.25 * span, (0.3 + flap * 0.18) * span);
    paint(sdTri(q, root + vec2(0.12, 0.0), root - vec2(0.12, 0.02), tip), c);
    paint(sdTri(q, root + vec2(0.08, 0.02), root - vec2(0.18, 0.0), tip + vec2(-0.12, -0.12 * span)), c * 0.85);
}

void main() {
    vec3 team = vColor * (vSelected > 0.5 ? 1.35 : 1.0);
    if (vDot > 0.5) {
        float r = length(vUv - 0.5);
        if (r > 0.5) discard;
        oColor = vec4(mix(team * (r > 0.38 ? 0.45 : 1.0), uwSky(), uwFull(vFog * 0.5, vFog)), 1.0);
        return;
    }
    float plan = vInfo.x;
    bool moving = vInfo.y > 0.5;
    float phase = vInfo.w;
    // Local space: x across (centred, in units of height), y up from the feet.
    vec2 q = vec2((vUv.x - 0.5) * vAspect, vUv.y);
    if (vInfo.z > 0.5) q.x = -q.x;
    gCol = vec3(0.0);
    gA = 0.0;
    vec3 body = vBody;

    if (plan < 0.5) {
        humanoid(q, team, vStyle, body, moving, phase);
    } else if (plan < 1.5) {
        horse(q, body, moving, phase, flag(vStyle.w, 8.0), team);
        rider(q, team, vStyle, vec2(-0.02, 0.6), vStyle.x > 10.5);
    } else if (plan < 2.5) {
        // Wolf rider: grey wolf, small goblin rider.
        float g = moving ? sin(uTime * 13.0 + phase) : 0.0;
        paint(sdSeg(q, vec2(-0.32, 0.4), vec2(-0.45, 0.58), 0.04), body * 0.8);
        paint(sdSeg(q, vec2(-0.22, 0.3), vec2(-0.25 - g * 0.1, 0.02), 0.04), body * 0.75);
        paint(sdSeg(q, vec2(0.2, 0.3), vec2(0.23 + g * 0.1, 0.02), 0.04), body * 0.75);
        paint(sdEll(q, vec2(0.0, 0.35), vec2(0.34, 0.11)), body);
        paint(sdSeg(q, vec2(-0.16, 0.3), vec2(-0.14 + g * 0.1, 0.02), 0.035), body * 0.9);
        paint(sdSeg(q, vec2(0.14, 0.3), vec2(0.12 - g * 0.1, 0.02), 0.035), body * 0.9);
        paint(sdEll(q, vec2(0.38, 0.44), vec2(0.11, 0.075)), body);
        paint(sdTri(q, vec2(0.44, 0.42), vec2(0.44, 0.47), vec2(0.56, 0.42)), body * 0.85);
        paint(sdTri(q, vec2(0.32, 0.5), vec2(0.37, 0.5), vec2(0.33, 0.6)), body * 0.7);
        if (length(q - vec2(0.42, 0.46)) < 0.015) { gCol = vec3(1.0, 0.8, 0.1); gA = 1.0; }
        vec4 st = vStyle;
        rider(q, team, st, vec2(-0.03, 0.47), false);
        if (sdCircle(q, vec2(-0.03, 0.78), 0.06) < 0.0) { gCol = vec3(0.45, 0.6, 0.25); gA = 1.0; }
    } else if (plan < 3.5) {
        horse(q, body, moving, phase, false, team);
        paint(sdBox(q, vec2(-0.04, 0.58), vec2(0.16, 0.035)), team);
        paint(sdSeg(q, vec2(0.58, 0.68), vec2(0.7, 0.86), 0.012), kGold);
        paint(sdSeg(q, vec2(0.36, 0.72), vec2(0.28, 0.55), 0.03), vec3(0.95, 0.9, 1.0));
    } else if (plan < 4.5) {
        wings(q, vec2(-0.05, 0.55), vec3(0.97, 0.97, 1.0), phase, 1.0);
        horse(q, body, moving, phase, false, team);
        rider(q, team, vStyle, vec2(-0.02, 0.6), false);
    } else if (plan < 5.5) {
        // Elephant with a howdah.
        vec3 c = body;
        paint(sdSeg(q, vec2(-0.36, 0.45), vec2(-0.45, 0.25), 0.02), c * 0.6);
        paint(sdSeg(q, vec2(-0.25, 0.35), vec2(-0.25, 0.02), 0.07), c * 0.8);
        paint(sdSeg(q, vec2(0.2, 0.35), vec2(0.2, 0.02), 0.07), c * 0.8);
        paint(sdEll(q, vec2(-0.02, 0.45), vec2(0.38, 0.2)), c);
        paint(sdSeg(q, vec2(-0.12, 0.35), vec2(-0.12, 0.02), 0.07), c * 0.9);
        paint(sdSeg(q, vec2(0.1, 0.35), vec2(0.1, 0.02), 0.07), c * 0.9);
        paint(sdCircle(q, vec2(0.34, 0.5), 0.14), c);
        paint(sdSeg(q, vec2(0.44, 0.45), vec2(0.5, 0.1), 0.04), c * 0.95);
        paint(sdSeg(q, vec2(0.4, 0.4), vec2(0.52, 0.3), 0.015), vec3(0.95, 0.93, 0.85));
        paint(sdEll(q, vec2(0.28, 0.52), vec2(0.08, 0.12)), c * 0.8);
        paint(sdBox(q, vec2(-0.06, 0.7), vec2(0.17, 0.07)), team);
        paint(sdBox(q, vec2(-0.06, 0.78), vec2(0.18, 0.012)), kGold);
        paint(sdCircle(q, vec2(-0.04, 0.88), 0.05), kSkin);
    } else if (plan < 6.5) {
        // Giant spider.
        for (int i = 0; i < 4; ++i) {
            float fx = -0.3 + float(i) * 0.2;
            float lift = moving ? 0.04 * sin(uTime * 14.0 + float(i) * 1.7 + phase) : 0.0;
            vec2 knee = vec2(fx * 0.9, 0.78 + lift);
            paint(sdSeg(q, vec2(fx * 0.4, 0.42), knee, 0.022), body * 1.4);
            paint(sdSeg(q, knee, vec2(fx * 1.9, 0.02), 0.018), body * 1.4);
        }
        paint(sdEll(q, vec2(-0.18, 0.46), vec2(0.24, 0.2)), body);
        paint(sdTri(q, vec2(-0.24, 0.42), vec2(-0.12, 0.42), vec2(-0.18, 0.55)), team);
        paint(sdTri(q, vec2(-0.24, 0.42), vec2(-0.12, 0.42), vec2(-0.18, 0.3)), team);
        paint(sdEll(q, vec2(0.12, 0.4), vec2(0.13, 0.11)), body * 1.2);
        if (length(q - vec2(0.2, 0.43)) < 0.02 || length(q - vec2(0.17, 0.45)) < 0.015) { gCol = vec3(0.9, 0.1, 0.05); gA = 1.0; }
    } else if (plan < 7.5) {
        // Griffin: lion body, eagle head, great wings.
        wings(q, vec2(-0.05, 0.5), vec3(0.45, 0.32, 0.18), phase, 1.2);
        horse(q, vec3(0.72, 0.58, 0.35), moving, phase, false, team);
        paint(sdCircle(q, vec2(0.5, 0.66), 0.09), vec3(0.95, 0.94, 0.9));
        paint(sdTri(q, vec2(0.56, 0.68), vec2(0.56, 0.62), vec2(0.67, 0.62)), vec3(0.95, 0.75, 0.15));
        paint(sdBox(q, vec2(0.38, 0.6), vec2(0.07, 0.025)), team);
    } else {
        // Dragon.
        wings(q, vec2(-0.05, 0.52), mix(body * 0.7, team * 0.6, 0.3), phase, 1.5);
        paint(sdSeg(q, vec2(-0.3, 0.4), vec2(-0.85, 0.22), 0.05), body * 0.9);
        paint(sdSeg(q, vec2(-0.2, 0.32), vec2(-0.22, 0.04), 0.05), body * 0.8);
        paint(sdSeg(q, vec2(0.18, 0.32), vec2(0.2, 0.04), 0.05), body * 0.8);
        paint(sdEll(q, vec2(-0.05, 0.42), vec2(0.34, 0.15)), body);
        paint(sdEll(q, vec2(-0.05, 0.36), vec2(0.28, 0.07)), team * 0.7);
        paint(sdSeg(q, vec2(0.22, 0.48), vec2(0.5, 0.74), 0.07), body);
        paint(sdEll(q, vec2(0.6, 0.76), vec2(0.13, 0.065)), body);
        paint(sdTri(q, vec2(0.52, 0.8), vec2(0.56, 0.82), vec2(0.48, 0.92)), body * 0.6);
        if (length(q - vec2(0.62, 0.79)) < 0.015) { gCol = vec3(1.0, 0.85, 0.1); gA = 1.0; }
    }

    if (plan > 8.5) {
        vec2 c = vec2(0.0, 0.5);
        float r = length(q - c);
        if (plan < 9.5) {
            // Satchel charge with a fizzing fuse.
            paint(sdCircle(q, c, 0.35), vec3(0.35, 0.24, 0.12));
            paint(sdBox(q, c, vec2(0.36, 0.06)), vec3(0.2, 0.15, 0.08));
            if (length(q - vec2(0.18, 0.92)) < 0.08 + 0.04 * sin(uTime * 40.0)) { gCol = vec3(1.0, 0.9, 0.4); gA = 1.0; }
        } else if (plan < 10.5) {
            // Fireball.
            if (r < 0.5) { gCol = mix(vec3(1.0, 0.95, 0.6), vec3(1.0, 0.35, 0.05), r * 2.0) * 1.3; gA = 1.0; }
        } else {
            // Body part tumbling through the air: style.x = kind.
            float k = vStyle.x;
            if (k < 2.5) { paint(sdCircle(q, c, 0.32), kSkin); if (q.x < -0.15 && r < 0.32) gCol = vec3(0.5, 0.03, 0.03); }
            else if (k < 4.5) { paint(sdSeg(q, c - vec2(0.38, 0.1), c + vec2(0.38, 0.1), 0.13), k < 3.5 ? team : kLeg); paint(sdCircle(q, c + vec2(0.38, 0.1), 0.12), kSkin); }
            else { paint(sdSeg(q, c - vec2(0.36, 0.0), c + vec2(0.36, 0.0), 0.07), vec3(0.88, 0.85, 0.76)); paint(sdCircle(q, c - vec2(0.38, 0.0), 0.12), vec3(0.88, 0.85, 0.76)); paint(sdCircle(q, c + vec2(0.38, 0.0), 0.12), vec3(0.88, 0.85, 0.76)); }
        }
    }
    if (gA < 0.5) discard;
    oColor = vec4(mix(gCol * vShade * kMenLight, uwSky(), vFog), 1.0);
}
)";

// ---------------------------------------------------------------- soldiers' sheets
// Baking: one posed figure (figures::build) photographed orthographically
// from a sheet view, lit from over the viewer's left shoulder, into a
// scratch target twice the cell's size.
inline const char* kFigureVs = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in float aTeam;
layout(location = 4) in float aMat;
uniform vec3 uBakeRight, uBakeUp, uBakeToward;
uniform vec4 uBakeRect;  // the picture's extent: left, bottom, width, height (m)
out vec3 vNormal;
out vec3 vColor;
out vec3 vPos;
out float vTeam;
flat out int vMat;
void main() {
    vNormal = aNormal;
    vColor = aColor;
    vPos = aPos;
    vTeam = aTeam;
    vMat = int(aMat + 0.5);
    vec2 c = (vec2(dot(aPos, uBakeRight), dot(aPos, uBakeUp)) - uBakeRect.xy) / uBakeRect.zw;
    gl_Position = vec4(c * 2.0 - 1.0, -dot(aPos, uBakeToward) / 40.0, 1.0);
}
)";
// The figure seen from its key light, for its own shadows (arms across the
// chest, a shield over the body, the rider on the horse).
inline const char* kFigureDepthVs = R"(
layout(location = 0) in vec3 aPos;
uniform vec3 uLightRight, uLightUp, uLightToward;
uniform vec4 uLightRect;   // left, bottom, width, height (m) across the light
uniform vec2 uLightRange;  // nearest along the light, depth range (m)
void main() {
    vec2 c = (vec2(dot(aPos, uLightRight), dot(aPos, uLightUp)) - uLightRect.xy) / uLightRect.zw;
    float d = (uLightRange.x - dot(aPos, uLightToward)) / uLightRange.y;  // 0 nearest the light
    gl_Position = vec4(c * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
}
)";
inline const char* kFigureFs = R"(
uniform vec3 uBakeRight, uBakeUp, uBakeToward;
uniform highp sampler2DShadow uLightDepth;
uniform vec3 uLightRight, uLightUp, uLightToward;
uniform vec4 uLightRect;
uniform vec2 uLightRange;
in vec3 vNormal;
in vec3 vColor;
in vec3 vPos;
in float vTeam;
flat in int vMat;
out vec4 oColor;
// Materials, as in figures.cpp.
const int kPlain = 0, kCloth = 1, kSkin = 2, kSteel = 3, kMail = 4, kLeather = 5, kWood = 6, kHair = 7, kBone = 8;
const int kGold = 9, kFur = 10, kScale = 11, kFeather = 12, kMembrane = 13, kHide = 14, kChitin = 15;
float h3(vec3 p) {
    p = fract(p * 0.3183099 + 0.1);
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}
float n3(vec3 x) {
    vec3 i = floor(x), f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(h3(i), h3(i + vec3(1, 0, 0)), f.x), mix(h3(i + vec3(0, 1, 0)), h3(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(h3(i + vec3(0, 0, 1)), h3(i + vec3(1, 0, 1)), f.x), mix(h3(i + vec3(0, 1, 1)), h3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p) { return (0.5 * n3(p) + 0.25 * n3(p * 2.03 + 7.1) + 0.125 * n3(p * 4.07 + 3.3) + 0.0625 * n3(p * 8.13 + 1.7)) / 0.9375; }
void main() {
    // Alpha marks what was drawn: 1, or 0.5 where the side's colour goes.
    float mark = vTeam > 0.5 ? 0.5 : 1.0;
    // Colours above 1.5 glow: drawn unlit, less 2 (see figures.cpp).
    if (vColor.r > 1.5) { oColor = vec4(vColor - 2.0, mark); return; }
    vec3 n = normalize(vNormal);
    vec3 V = uBakeToward;
    if (dot(n, V) < 0.0) n = -n;  // the inside of a cape or a wing
    vec3 L = uLightToward;
    vec3 p = vPos;
    // Self-shadow from the key light.
    vec2 luv = (vec2(dot(p, uLightRight), dot(p, uLightUp)) - uLightRect.xy) / uLightRect.zw;
    float ld = (uLightRange.x - dot(p, uLightToward)) / uLightRange.y;
    float lit = texture(uLightDepth, vec3(luv, ld - 0.012));
    // Surface: albedo variation, specular strength and tightness, per material.
    float albedo = 1.0, spec = 0.04, shine = 8.0;
    vec3 tint = vec3(1.0);
    if (vMat == kCloth) {
        albedo = 0.74 + 0.4 * fbm(p * vec3(11.0, 11.0, 4.0));          // folds hang down
        albedo *= 0.94 + 0.06 * sin((p.x + p.y) * 260.0) * sin(p.z * 260.0);  // weave
        albedo *= mix(0.72, 1.0, smoothstep(0.05, 0.55, p.z));          // mud at the hem
    } else if (vMat == kSkin) {
        albedo = 0.9 + 0.16 * fbm(p * 24.0);
        spec = 0.1, shine = 10.0;
    } else if (vMat == kSteel) {
        albedo = 0.72 + 0.3 * fbm(p * vec3(5.0, 5.0, 38.0));            // brushed, dented
        albedo *= 1.0 - 0.25 * step(0.82, n3(p * 70.0));               // nicks and rust spots
        spec = 0.95, shine = 36.0;
    } else if (vMat == kMail) {
        vec3 q = p * vec3(60.0, 60.0, 75.0);
        float ring = abs(fract(q.x + 0.5 * floor(q.z)) - 0.5) + abs(fract(q.z) - 0.5);
        albedo = 0.55 + 0.6 * smoothstep(0.25, 0.55, ring) + 0.15 * fbm(p * 9.0);
        spec = 0.7, shine = 18.0;
    } else if (vMat == kLeather) {
        albedo = 0.76 + 0.36 * fbm(p * 22.0);
        spec = 0.18, shine = 9.0;
    } else if (vMat == kWood) {
        float g = fbm(vec3(p.x * 7.0, p.y * 7.0, p.z * 44.0)) + fbm(vec3(p.x * 44.0, p.y * 7.0, p.z * 7.0));
        albedo = 0.68 + 0.5 * abs(sin(g * 9.0)) * 0.6;
        spec = 0.08;
    } else if (vMat == kHair) {
        albedo = 0.66 + 0.55 * fbm(p * vec3(70.0, 70.0, 10.0));
        spec = 0.3, shine = 22.0;
    } else if (vMat == kBone) {
        albedo = 0.82 + 0.24 * fbm(p * 18.0);
        spec = 0.12;
    } else if (vMat == kGold) {
        albedo = 0.8 + 0.25 * fbm(p * 12.0);
        spec = 1.1, shine = 26.0, tint = vec3(1.0, 0.82, 0.45);
    } else if (vMat == kFur) {
        albedo = 0.74 + 0.42 * fbm(p * vec3(30.0, 30.0, 18.0));
        spec = 0.06;
    } else if (vMat == kScale) {
        vec3 q = p * 13.0;
        vec2 c = fract(vec2(q.x + 0.5 * floor(q.z), q.z)) - 0.5;
        float edge = smoothstep(0.28, 0.48, length(c));
        albedo = (0.85 + 0.25 * fbm(p * 6.0)) * (1.0 - 0.38 * edge);
        spec = 0.45, shine = 16.0;
    } else if (vMat == kFeather) {
        albedo = 0.72 + 0.4 * fbm(p * vec3(34.0, 9.0, 34.0));
        albedo *= 0.9 + 0.1 * sin(dot(p, vec3(40.0, 40.0, 10.0)));
        spec = 0.08;
    } else if (vMat == kMembrane) {
        albedo = 0.78 + 0.3 * fbm(p * 5.0);
        albedo *= 1.0 - 0.3 * smoothstep(0.46, 0.5, abs(fract(dot(p, vec3(3.0, 3.0, 1.0))) - 0.5));  // finger bones
        spec = 0.15, shine = 12.0;
    } else if (vMat == kHide) {
        albedo = 0.66 + 0.48 * fbm(p * vec3(10.0, 10.0, 26.0));      // wrinkled
        spec = 0.05;
    } else if (vMat == kChitin) {
        albedo = 0.8 + 0.3 * fbm(p * 8.0);
        spec = 0.8, shine = 30.0;
    }
    vec3 base = vColor * albedo;
    // Light: a warm key over the viewer's shoulder (shadowed), a cool sky
    // from above, a little light thrown up from the ground, a rim.
    float key = max(0.0, dot(n, L)) * mix(0.5, 1.0, lit);
    float sky = 0.5 + 0.5 * n.z;
    float bounce = max(0.0, -n.z) * 0.12;
    float rim = pow(1.0 - max(0.0, dot(n, V)), 3.0) * 0.2;
    float ao = 0.75 + 0.25 * clamp(p.z / 1.1, 0.0, 1.0);
    vec3 light = vec3(1.0, 0.95, 0.86) * key * 1.02 + vec3(0.62, 0.68, 0.78) * sky * 0.62 * ao + vec3(0.5, 0.45, 0.35) * bounce + rim;
    vec3 c = base * light;
    if (vMat == kSkin) c += vColor * vec3(0.12, 0.03, 0.0) * (1.0 - key);  // warmth where the light is low
    // Highlights.
    vec3 h = normalize(L + V);
    float s = pow(max(0.0, dot(n, h)), shine) * spec * lit;
    c += tint * s * 0.75;
    if (vMat == kSteel || vMat == kGold || vMat == kChitin) c += tint * vColor * mix(vec3(0.16, 0.14, 0.1), vec3(0.42, 0.46, 0.5), sky) * 0.45;  // the sky in the metal
    oColor = vec4(c, mark);
}
)";
// A sheet drawn over the screen, for looking at it (?sheet=<type>).
inline const char* kSheetViewVs = R"(
out vec2 vUv;
void main() {
    vec2 c = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    vUv = c;
    gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);
}
)";
inline const char* kSheetViewFs = R"(
uniform sampler2D uSheet;
uniform vec3 uCloth;
uniform vec4 uSheetView;  // visible part of the sheet: u0, v0, u1, v1
in vec2 vUv;
out vec4 oColor;
void main() {
    vec4 t = texture(uSheet, mix(uSheetView.xy, uSheetView.zw, vUv));
    vec3 bg = vec3(0.24, 0.3, 0.18);
    vec3 c = t.a > 0.68 && t.a < 0.88 ? t.rgb * uCloth : t.rgb;
    oColor = vec4(t.a < 0.5 ? bg : c, 1.0);
}
)";
// Resolving the scratch into its sheet cell: 2x2 samples to one pixel, hard
// edges, and a dark outline one pixel wide, as Myth's sprites had. Alpha in
// the sheet: 1 plain, 0.75 the side's colour (tinted when drawn), 0.6 outline.
inline const char* kResolveVs = R"(
void main() {
    vec2 c = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);
}
)";
inline const char* kResolveFs = R"(
uniform sampler2D uScratch;
uniform vec4 uResolve;  // cell origin in the sheet (px), cell size (px)
out vec4 oColor;
float cover(ivec2 p) {
    if (p.x < 0 || p.y < 0 || p.x >= int(uResolve.z) || p.y >= int(uResolve.w)) return 0.0;
    ivec2 s = p * 2;
    return (step(0.25, texelFetch(uScratch, s, 0).a) + step(0.25, texelFetch(uScratch, s + ivec2(1, 0), 0).a) +
            step(0.25, texelFetch(uScratch, s + ivec2(0, 1), 0).a) + step(0.25, texelFetch(uScratch, s + ivec2(1, 1), 0).a)) * 0.25;
}
void main() {
    ivec2 p = ivec2(floor(gl_FragCoord.xy - uResolve.xy));
    ivec2 s = p * 2;
    vec3 col = vec3(0.0);
    float k = 0.0, team = 0.0;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            vec4 t = texelFetch(uScratch, s + ivec2(i, j), 0);
            if (t.a < 0.25) continue;
            col += t.rgb;
            k += 1.0;
            team += t.a < 0.75 ? 1.0 : 0.0;
        }
    float l = cover(p + ivec2(-1, 0)), r = cover(p + ivec2(1, 0)), dn = cover(p + ivec2(0, -1)), up = cover(p + ivec2(0, 1));
    bool solidAround = l >= 0.5 && r >= 0.5 && dn >= 0.5 && up >= 0.5;
    bool anyAround = l >= 0.5 || r >= 0.5 || dn >= 0.5 || up >= 0.5;
    if (k >= 2.0) oColor = vec4(col / k * (solidAround ? 1.0 : 0.78), team * 2.0 >= k ? 0.75 : 1.0);
    else if (anyAround) oColor = vec4(0.05, 0.045, 0.04, 0.6);
    else oColor = vec4(0.0);
}
)";
// In battle: each soldier a billboard showing the frame of its sheet for its
// facing (view and mirror chosen here) and deed (frame chosen on the CPU).
// Per instance: feet, facing (radians), frame, selected, down (0 standing ..
// 1 lying). uCellTable holds, per cell (view x 26 + frame), its place in the
// sheet (px: x, y, w, h; row 0) and the picture's extent about the feet (m:
// left, bottom, w, h; row 1).
inline const char* kUnitVs = R"(
layout(location = 0) in vec3 iPos;
layout(location = 1) in float iYaw;
layout(location = 2) in float iFrame;
layout(location = 3) in float iSelected;
layout(location = 4) in float iDown;
uniform highp sampler2D uCellTable;
uniform vec2 uSheetSize;  // px
// The viewer's bearing seen from the soldiers (radians), worked out on the
// CPU: ANGLE on Metal turns atan(y, -0.0) the wrong way, and a camera at
// exactly 90 or 270 degrees gives a view direction whose x is zero.
uniform float uToViewer;
uniform float uLift;     // metres drawn toward the viewer, against the ground
out vec2 vUv;
flat out vec4 vCell;  // the picture's place in the sheet, px: left, bottom, w, h
flat out float vSelected;
flat out float vDot;
out float vFog;
flat out float vShade;
flat out float vWarm;  // the light of the fires near him
uniform float uFramesPerView;  // 26 in the old layout, 44 in the new (sprite_layout.h), or as a sheet's own clips list
const float kElevation = 0.52;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    // A body part (renderer_gibs.cpp): iFrame -(its place among the gib
    // cells, which follow the five views' + 1), the same from every side,
    // turned by iYaw in the picture's plane, mirrored if iDown is 1.
    bool gib = iFrame < -0.5;
    // Which of the eight views: the viewer's bearing seen from the soldier.
    float d = mod(floor(-(uToViewer - iYaw) / 0.7853982 + 0.5), 8.0);
    bool mirror = gib ? iDown > 0.5 : d > 4.5;
    float view = mirror ? 8.0 - d : d;
    int cell = gib ? int(5.0 * uFramesPerView + 0.5) + int(-iFrame - 0.5) : int(view * uFramesPerView + iFrame + 0.5);
    vec4 place = texelFetch(uCellTable, ivec2(cell, 0), 0);
    vec4 extent = texelFetch(uCellTable, ivec2(cell, 1), 0);
    float dist = distance(uEye, iPos);
    // Zoomed far out, soldiers are coloured specks (as the old sprites were); parts vanish.
    float px = uPxScale * dist;
    vDot = !gib && extent.w < px * 7.0 ? 1.0 : 0.0;
    vec3 world;
    if (gib) {
        if (max(extent.z, extent.w) < px * 1.5) { gl_Position = kCulled; return; }
        float x0 = mirror ? -(extent.x + extent.z) : extent.x;
        float u = x0 + corner.x * extent.z, v = extent.y + corner.y * extent.w;
        float c = cos(iYaw), s = sin(iYaw);
        // Its lowest corner, turned, on iPos.
        float low = min(x0 * s, (x0 + extent.z) * s) + min(extent.y * c, (extent.y + extent.w) * c);
        world = iPos + uCamRight * (u * c - v * s) + vec3(0.0, 0.0, (u * s + v * c - low) / cos(kElevation));
    } else if (vDot > 0.5) {
        float size = px * 4.5;
        world = iPos + uCamRight * ((corner.x - 0.5) * size) + vec3(0.0, 0.0, corner.y * size + size * 0.25);
    } else {
        float u = mirror ? -(extent.x + extent.z) + corner.x * extent.z : extent.x + corner.x * extent.z;
        float v = extent.y + corner.y * extent.w;
        world = iPos + uCamRight * u + vec3(0.0, 0.0, v / cos(kElevation));
        // A man standing on a hillside stands upright; one lying on it lies
        // along it: each side of his picture rises or sinks with the ground
        // under it, as much as he is down. Not on a wall-walk or a bridge.
        if (iDown > 0.0) {
            float under = groundZ(iPos.xy);
            if (abs(iPos.z - under) < 0.5) world.z += (groundZ(iPos.xy + uCamRight.xy * u) - under) * iDown;
        }
    }
    vec2 inCell = vec2(mirror ? 1.0 - corner.x : corner.x, corner.y) * place.zw;
    vUv = (place.xy + inCell) / uSheetSize;
    vCell = place;
    vSelected = iSelected;
    vFog = uwFogFactor(fogFactor(dist), dist);
    vShade = 0.72 + 0.28 * shadowAt(iPos + vec3(0.0, 0.0, 1.0), vec3(0.0, 0.0, 1.0)) * cloudShade(iPos.xy);
    float warm = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= uFireLightCount) break;
        vec3 d = uFireLights[i].xyz - iPos;
        float k = max(1.0 - dot(d, d) / (uFireLights[i].w * uFireLights[i].w), 0.0);
        warm += k * k;
    }
    vWarm = min(warm, 1.4);
    // Drawn as if a little nearer the viewer, so the part of the picture
    // below the feet (the ground in front of them) is not lost in the earth;
    // moving along the line of sight leaves the picture where it is.
    // Only the feet and legs are drawn nearer: higher up the whole picture
    // pulled a metre toward the eye put a man who stands just beyond a gate
    // or wall in front of it.
    vec3 toEye = uEye - world;
    float len = length(toEye);
    float lifted = gib || vDot > 0.5 ? 1.0 : 1.0 - smoothstep(0.0, 1.0, (world.z - iPos.z) * cos(kElevation));
    // Looking along the ground there is none of it to sink into, and a man a little beyond a gate or wall would be
    // pulled through it: the pull is for the view from above.
    lifted *= smoothstep(0.12, 0.5, (uEye.z - iPos.z) / max(len, 1e-3));
    world += toEye * (min(uLift * lifted, len * 0.5) / max(len, 1e-3));
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kUnitFs = R"(
uniform sampler2D uSheet;
uniform vec3 uTeam;   // the side's colour, for specks
uniform vec3 uCloth;  // and as its cloth is dyed
in vec2 vUv;
flat in vec4 vCell;
flat in float vSelected;
flat in float vDot;
in float vFog;
flat in float vShade;
flat in float vWarm;
out vec4 oColor;
void main() {
    vec3 team = uTeam * (vSelected > 0.5 ? 1.35 : 1.0);
    if (vDot > 0.5) {
        oColor = vec4(mix(team, uwSky(), uwFull(vFog * 0.5, vFog)), 1.0);
        return;
    }
    vec3 c;
    vec2 size = vec2(textureSize(uSheet, 0));
    vec2 st = vUv * size;
    vec2 grain = fwidth(st);  // sheet pixels a screen pixel
    if (max(grain.x, grain.y) < 0.9) {
        // Magnified: the four sheet pixels round the point, blended. A sheet's alpha is a code (empty, outline,
        // the side's cloth, plain), not a coverage, so it cannot be filtered by the sampler: each tap is read
        // whole, dyed if it is cloth, and weighed by whether anything is there. The edge is where the blended
        // cover crosses a half: a smooth line through the sheet's pixel stairs, and since empty pixels lend no
        // colour, no dark fringe. Taps stay inside the picture's own cell.
        st -= 0.5;
        vec2 base = floor(st), f = st - base;
        vec2 lo = vCell.xy, hi = vCell.xy + vCell.zw - 1.0;
        vec3 sum = vec3(0.0);
        float cover = 0.0;
        for (int k = 0; k < 4; ++k) {
            vec2 o = vec2(float(k & 1), float(k >> 1));
            vec2 at = base + o;
            vec2 w2 = mix(1.0 - f, f, o);
            float w = w2.x * w2.y;
            if (any(lessThan(at, lo)) || any(greaterThan(at, hi))) continue;
            vec4 t = texelFetch(uSheet, ivec2(at), 0);
            if (t.a < 0.5) continue;
            sum += w * (t.a > 0.68 && t.a < 0.88 ? t.rgb * uCloth : t.rgb);
            cover += w;
        }
        if (cover < 0.5) discard;
        c = sum / cover;
    } else {
        vec4 t = texture(uSheet, vUv);
        if (t.a < 0.5) discard;
        c = t.a > 0.68 && t.a < 0.88 ? t.rgb * uCloth : t.rgb;
    }
    // Burned black (vSelected below zero, by how far: renderer.cpp drawMan; selected as well: 2 and as far over), cloth
    // and all.
    float charred = clamp(vSelected > 1.5 ? vSelected - 2.0 : -vSelected, 0.0, 1.0);
    c = mix(c, vec3(0.05, 0.04, 0.035) + dot(c, vec3(0.3, 0.59, 0.11)) * vec3(0.2, 0.15, 0.12), charred * 0.94);
    c *= vShade * kMenLight;
    c += (c * vec3(0.95, 0.4, 0.08) + vec3(0.07, 0.025, 0.0)) * vWarm;  // firelight on him
    if (vSelected > 0.5) c = c * 1.15 + team * 0.12;
    oColor = vec4(mix(c, uwSky(), vFog), 1.0);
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
                         // through and through (the works: palisades, abatis, watchtowers, barricades, engines; flying timber)
uniform float uGrounded; // 1: the mesh stands on the ground at its own z = 0: damp and shade gather at its foot
uniform float uHouse;    // 1: the house mesh: shingles, framed plaster, a plank door (houseSurface)
uniform float uRock;     // 1: boulders: bedding planes, cracks, grain, lichen (rockSurface)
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
void timberSurface(inout vec3 albedo, inout vec3 n, bool lying) {
    vec2 perp = normalize(vec2(-n.y, n.x) + vec2(1e-4, 0.0));
    float along = lying ? dot(vWorld.xy, vAxis) : vWorld.z;
    float across = lying ? (abs(n.z) > 0.7 ? dot(vWorld.xy, vec2(-vAxis.y, vAxis.x)) : vWorld.z) : dot(vWorld.xy, perp);
    float px = max(fwidth(along), fwidth(across)), fade = 1.0 - smoothstep(0.03, 0.22, px);
    bool bark = abs(vColor.r - vColor.g) < 0.075 && vColor.r < 0.42;
    if (bark) {
        // Ridges running along the trunk, fissures between them, a little moss on the side away from the sun.
        float ridge = valueNoise2(vec2(along * 3.0, across * 22.0)), fissure = smoothstep(0.62, 0.8, valueNoise2(vec2(along * 1.4, across * 9.0)));
        albedo *= mix(0.9, (0.7 + 0.5 * ridge) * (1.0 - 0.45 * fissure), fade);
        albedo = mix(albedo, albedo * vec3(0.78, 0.92, 0.6), smoothstep(0.55, 0.8, valueNoise2(vWorld.xy * 0.9 + 5.0)) * 0.35 * step(n.y, 0.0));
        n = normalize(n + vec3(perp, 0.0) * (ridge - 0.5) * 0.35 * fade);
        return;
    }
    float g = woodGrain(along, across, fade);
    float knot = smoothstep(0.86, 0.95, valueNoise2(vec2(along * 2.2, across * 6.0) + 17.0)) * fade;
    float check = smoothstep(0.93, 0.99, valueNoise2(vec2(along * 0.8, across * 60.0) + 3.0)) * fade;
    albedo *= g * (1.0 - 0.35 * knot) * (1.0 - 0.45 * check);
    // Weathering: silver on the faces to the sky and in patches, the tone of the piece showing through.
    float grey = clamp(0.25 * max(n.z, 0.0) + 0.4 * smoothstep(0.5, 0.85, valueNoise2(vWorld.xy * 0.37 + vWorld.z * 0.21)), 0.0, 0.6);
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
vec3 flagCloth(vec3 field, vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(1.54, 1.0);  // the cloth is about 3:2
    float lum = dot(field, vec3(0.3, 0.55, 0.15));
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
        albedo = flagCloth(albedo, vCloth);
        float sunC = (0.35 + 0.65 * dot(n, kSun)) * mix(1.0, shadowAt(vWorld, n), 0.6) * cloudShade(vWorld.xy);
        vec3 cc = albedo * (0.42 * kMenLight + 0.62 * kSunlight * sunC);
        oColor = vec4(underwaterApply(throughAir(cc, vWorld, 1.0), vWorld), 1.0);
        return;
    }
    if (uHouse > 0.5) houseSurface(albedo, n);
    if (uRock > 0.5) rockSurface(albedo, n);
    bool cone = vCloth.x < -0.5 && vCloth.x > -1.5, drum = vCloth.x < -1.5;
    if (uMasonry > 2.5) {
        timberSurface(albedo, n, drum);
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
    vFoot = iPos.z;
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
void main() {
    vec3 n = normalize(vNormal);
    vec3 albedo = texture(uAlbedo, vUv).rgb * vTint;
    // The castles' weather on it: damp and moss where it meets the ground (footDamp, as kMeshFs), and lichen in broad
    // patches (laid by where the stone is, not by which way it faces: the model's faces are rounded).
    if (n.z < 0.7) albedo = footDamp(albedo, vWorld, vWorld.z - vFoot);
    albedo = mix(albedo, albedo * vec3(0.78, 0.86, 0.62), smoothstep(0.62, 0.8, valueNoise2(vWorld.xy * 0.35 + vWorld.z * 0.21 + 7.0)) * 0.45);
    albedo = snowedOn(albedo, snowLying(climateAt(vWorld.xy).r), n.z, vWorld.xy);
    float sun = max(dot(n, kSun), 0.0) * shadowAt(vWorld, n) * cloudShade(vWorld.xy);
    vec3 light = lightOf(0.24 + 0.12 * n.z + 0.10 * max(-dot(n, kSun), 0.0), 0.8 * sun) * (1.0 - 0.18 * kWet);
    vec3 c = albedo * (light + fireGlow(vWorld, n));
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
inline const char* kCoverVs = R"(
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
uniform vec4 uHole;  // the battlefield: the close-up land's cover stops at its edge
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
    bool plains = g == 0, forest = g == 2, swamp = g == 3, rock = g == 6, wet = g == 4 || g == 5;
    float density = 0.0;
    if (kind < 0.5) density = plains ? 0.95 * (1.0 - soil) * (1.0 - canopy * 0.75) : forest ? 0.2 : swamp ? 0.9 * smoothstep(0.32, 0.6, lush) * (1.0 - smoothstep(0.55, 0.68, valueNoise2(xy * 0.5 + 20.0))) : rock ? 0.12 : 0.0;  // (sedge: in beds, clear of the puddles)
    else if (kind < 1.5) density = plains ? smoothstep(0.45, 0.85, lush) * (1.0 - soil) * (1.0 - canopy) * 0.8 : 0.0;
    else if (kind < 2.5) density = wet ? 0.0 : plains ? 0.25 + soil * 0.6 : rock ? 0.9 : 0.3;
    else if (kind < 3.5) density = forest ? 0.8 : plains ? canopy * 0.9 + 0.05 : 0.0;
    else density = forest ? 0.65 * (0.4 + canopy) : plains ? canopy * 0.5 : swamp ? 0.3 : 0.0;
    density *= 1.0 - onRoad * (kind < 2.5 && kind > 1.5 ? 0.0 : 0.95);
    // The meadow's drifts of flowers (moorland's), thick with them; none in the snow, few in the drought.
    vec4 climate = climateAt(xy);
    float winter = snowLying(climate.r);
    if (kind > 0.5 && kind < 1.5) density = min(density * 0.55 + (plains ? smoothstep(0.58, 0.75, valueNoise2(xy * 0.026 + 47.0)) * (1.0 - soil) * (1.0 - canopy) : 0.0), 1.0) * (1.0 - climate.b * 0.7) * (1.0 - smoothstep(0.1, 0.4, winter));
    if (kind < 0.5 || kind > 1.5) density *= 1.0 - 0.72 * smoothstep(0.25, 0.8, winter);
    density *= min(fade * 1.8, 1.0);  // thinning toward the edge of the grid, not ending there
    if (wet || h3 >= density) { gl_Position = kCulled; return; }
    // Where a fire has passed the plants are gone: the flowers all, the grass and the ferns but for a black stub here
    // and there; twigs lie charred and the pebbles are sooty. At its fringe they are singed dry.
    vec4 fire = uWrap > 0.5 || uBurnOn < 0.5 ? vec4(0.0) : textureLod(uBurn, burnWarp(xy) / size, 0.0);
    float burnt = max(max(fire.r, smoothstep(0.02, 0.16, fire.g)), fire.a);
    bool charred = burnt > 0.42;
    if (charred && (kind < 1.5 || kind > 3.5) && (kind > 0.5 && kind < 1.5 || h2 > 0.3)) { gl_Position = kCulled; return; }
    float scale = (0.55 + 0.9 * h4 * h2 + 0.25 * h4) * (0.35 + 0.65 * fade);
    if (charred && (kind < 0.5 || kind > 3.5)) scale *= 0.4;
    if (kind < 0.5 && swamp) scale *= 1.8;  // sedge
    // Grass is not mown: it stands long in clumps and reaches, and longer still where it has dried on the stalk.
    else if (kind < 0.5) scale *= 1.05 + (1.1 + 0.5 * climate.b) * smoothstep(0.52, 0.82, valueNoise2(xy * 0.23 + 61.0) * 0.6 + valueNoise2(xy * 0.05 + 29.0) * 0.4);
    float a = h4 * 6.2831853 + h1 * 3.0;
    vec2 cs = vec2(cos(a), sin(a));
    vec3 local = aPos * scale;
    local.xy = vec2(cs.x * local.x - cs.y * local.y, cs.y * local.x + cs.x * local.y);
    // Wind through the grass.
    float sway = sin(uTime * 2.1 + xy.x * 0.45 + xy.y * 0.3) * 0.5 + sin(uTime * 3.7 + xy.y * 0.9) * 0.25;
    local.xy += vec2(0.8, 0.5) * sway * aPos.z * aPos.z * 1.6;
    // It lies with the slope and is lit as the slope is: a hillside's grass turns from the sun with the hill.
    float z0 = groundZ(xy);
    vec2 grade = clamp(vec2(groundZ(xy + vec2(1.5, 0.0)) - z0, groundZ(xy + vec2(0.0, 1.5)) - z0) / 1.5, -1.2, 1.2);
    vec3 world = vec3(xy, z0 - 0.01 + dot(grade, local.xy)) + local;
    // Colour: the meadow's own green, drier or lusher; petals per plant.
    vec3 tint = kind < 0.5 ? mix(vec3(0.60, 0.55, 0.25), vec3(0.23, 0.44, 0.13), lush) : vec3(1.0);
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
    vColor = col * (0.9 + 0.2 * h2);
    if (kind > 1.5 && kind < 2.5) vColor *= 1.0 - 0.6 * smoothstep(0.2, 0.5, burnt);
    else vColor = mix(mix(vColor, vec3(0.34, 0.25, 0.09), smoothstep(0.08, 0.4, burnt) * 0.85), vec3(0.035, 0.03, 0.028), smoothstep(0.38, 0.46, burnt));
    vWorld = world;
    vLean = vec3(cs.x * aNormal.x - cs.y * aNormal.y, cs.y * aNormal.x + cs.x * aNormal.y, aNormal.z) - vec3(grade, 0.0) * aNormal.z;
    vUv = aUv;
    vFoot = local.z;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kCoverFs = R"(
in float vFoot;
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
    vec3 c = own * (lightOf(0.32, 0.95 * min(sun, 0.7)) * (1.0 - 0.2 * kWet) + fireGlow(vWorld, normalize(vLean)) * 1.3);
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
uniform vec4 uPostInfo;  // bloom strength, vignette, grain
out vec4 oColor;
void main() {
    vec3 c = texture(uScene, vUv).rgb;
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
    oColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
)";

// Depth only, for the sun's shadow map.
// ---------------------------------------------------------------- soldiers as models
// A man from skinned.h, his bones in a row of uCellTable (renderer_soldiers.cpp): the texture's upper half his colour (alpha
// 1 plain .. 0.75 the side's cloth), its lower half his normals, roughness and metal (tools/sprites/tripo/export3d_atlas.py).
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
uniform highp sampler2D uCellTable;
uniform highp vec3 uHair;     // how light his hair is painted (0: none is), 1 if he has a choice how to wear it and 2 more if his skin is marked, his kind's years (0 any .. 1 old)
uniform highp vec3 uHairMid;  // its middle
flat out vec3 vDye;       // the colour of what of this is hair, or of his cap
out float vHair;          // how much of this is to be coloured so
out float vSkin;          // and how much is his skin
out vec3 vFur;            // of what is made of strands: how high in it this is, how thick it grows (0 to 1); 2 a beard, 3 long hair, 9 fuzz (4: headgear)
flat out float vTrim;     // how much of its length his beard is left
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
    // hair, 4 a cap, 5 a hood, 6 a coif, 7 a hat.
    float what = floor(max(aNormal.w, 0.0) * 127.0 + 0.5), style = mod(uHair.y, 2.0) > 0.5 ? fract(iDice * 41.31) : 0.0;
    float wears = style < 0.20 ? 0.0 : style < 0.36 ? 1.0 : style < 0.54 ? 3.0 : style < 0.68 ? 4.0 : style < 0.78 ? 5.0 : style < 0.88 ? 6.0 : 7.0;
    float beard = fract(iDice * 53.93) / 0.48;  // (below one: he has a beard, and so trimmed)
    bool locks = what > 0.5 && what < 1.5, fuzz = what > 8.5;
    bool worn = locks || what < 0.5 || (what > 7.5 && !fuzz) || (what < 2.5 ? beard < 1.0 && wears != 5.0 && wears != 6.0 : fuzz ? wears < 3.5 : abs(what - wears) < 0.5);
    vec3 rest = aPos;
    if ((locks || fuzz) && wears > 0.5 && wears != 3.0) rest = uHairMid + (rest - uHairMid) * (wears == 5.0 ? 0.84 : 0.89);  // (hair3d.py CROP)
    vHair = locks || fuzz ? 1.0 : 0.0;
    vSkin = what > 7.5 && what < 8.5 ? 1.0 : 0.0;
    vFur = what > 1.5 && what < 3.5 ? vec3(aUv, what) : fuzz ? vec3((what - 8.5) / 3.0, 1.0, 9.0) : vec3(0.0, 0.0, what > 3.5 && what < 7.5 ? 4.0 : 0.0);
    vTrim = mix(0.30, 1.0, smoothstep(0.0, 0.8, beard));
    float felt = fract(iDice * 71.7);
    vDye = what < 3.5 || what > 7.5 ? hairOf(fract(iDice * 97.13)) * (0.85 + 0.3 * fract(iDice * 11.7))
         : what > 5.5 && what < 6.5 ? vec3(0.50, 0.46, 0.38)
         : felt < 0.35 ? vec3(0.125, 0.150, 0.080) : felt < 0.6 ? vec3(0.21, 0.135, 0.080) : felt < 0.8 ? vec3(0.255, 0.105, 0.065) : vec3(0.19, 0.185, 0.175);
    int row = int(iRow + 0.5);
    float cut = 0.0;
    for (int i = 0; i < 4; ++i) {
        float w = aWeight[i];
        if (w <= 0.0) continue;
        int b = int(aBone[i] + 0.5) * 3;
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
uniform sampler2D uAlbedo;
uniform vec3 uTeam;
uniform vec3 uCloth;
uniform float uLod;
uniform vec3 uGrime;  // how dirty his kind goes (0 to 1), how high up him the ground's mud comes (metres), and how far his kind's skins differ (0 to 1)
uniform highp vec3 uHair;
flat in vec3 vDye;
in float vHair;
in float vSkin;
in vec3 vFur;
flat in float vTrim;
in float vCut;
in vec3 vRest;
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
void main() {
    // So near the eye that it would be in him: he thins away, never cut open.
    float close = distance(uEye, vWorld);
    if (close < 0.75 && hash12(floor(gl_FragCoord.xy)) > smoothstep(0.2, 0.75, close)) discard;
    vec3 n = normalize(vNormal);
    vec4 t = texture(uAlbedo, vUv);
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
        if (vFur.z < 8.5) t = vec4(vec3(max(uHair.x, 0.04)), 1.0);
    }
    float cloth = clamp((1.0 - t.a) * 4.0, 0.0, 1.0);
    // The pictures are a studio's flat colour, darker than the sheets, which were drawn a stop up.
    // The side's cloth is brighter the further he is: at a battle's distance it is what tells friend from foe.
    vec3 c = pow(t.rgb, vec3(uLod < 1.5 ? 0.92 : 0.72)) * mix(vec3(1.0), uCloth * (1.02 + 0.2 * uLod), cloth);
    c = mix(vec3(dot(c, vec3(0.30, 0.59, 0.11))), c, 1.12);  // as deep in colour as the land he stands on
    float rough = 0.8, metal = 0.0;
    vec3 eye = normalize(uEye - vWorld);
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
    // Mud and wear. Each man by his own dice: his cloth faded and stained, his steel dulled and rusting in its creases, and the
    // ground's own mud up his legs. Nearer than a sheet's distance it is drawn in full; farther, only what it comes to on the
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
    // Blood: splashed over him in spots and runs, thick about a wound; and the raw flesh of a stump.
    if (vBlood > 0.01 || vCut > 0.02) {
        vec2 at = vec2(vRest.x + vRest.y * 0.7, vRest.z * 0.8 - vRest.y * 0.45);
        float spots = valueNoise2(at * 5.0 + 11.0) * 0.6 + valueNoise2(at * 17.0) * 0.4;
        float runs = valueNoise2(vec2((vRest.x - vRest.y) * 13.0, vRest.z * 2.2 + 40.0));
        float wet = max(vBlood, 0.0);
        float soaked = smoothstep(1.0 - 0.34 * wet, 1.05 - 0.32 * wet, spots * 0.75 + runs * 0.45);
        soaked = max(soaked, smoothstep(0.01, 0.25, vCut) * step(0.0, vBlood));
        vec3 blood = mix(vec3(0.175, 0.008, 0.008), vec3(0.085, 0.005, 0.005), spots);
        c = mix(c, blood, soaked * 0.92);
        rough = mix(rough, 0.22, soaked * 0.8);
        metal *= 1.0 - soaked;
        float open = smoothstep(0.35, 0.6, vCut);
        vec3 flesh = vBlood < 0.0 ? vec3(0.5, 0.46, 0.38) : mix(vec3(0.22, 0.012, 0.012), vec3(0.42, 0.10, 0.08), smoothstep(0.5, 0.75, valueNoise2(at * 60.0)));
        c = mix(c, flesh, open);
        if (vBlood >= 0.0) rough = mix(rough, 0.25, open);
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
    // His outline a shade darker, as the sheets' drawn edge: it parts him from the grass and from the next man.
    float edge = 1.0 - max(dot(normalize(vNormal), eye), 0.0);
    c *= 1.0 - 0.5 * smoothstep(0.55, 1.0, edge);
    float charred = clamp(vSelected > 1.5 ? vSelected - 2.0 : -vSelected, 0.0, 1.0);
    c = mix(c, vec3(0.05, 0.04, 0.035) + dot(c, vec3(0.3, 0.59, 0.11)) * vec3(0.2, 0.15, 0.12), charred * 0.94);
    c += (c * vec3(0.95, 0.4, 0.08) + vec3(0.07, 0.025, 0.0)) * vWarm * 0.55;  // (less than the sheets take: his own light is brighter)
    if (vSelected > 0.5) c = c * 1.15 + uTeam * 0.12;
    oColor = vec4(mix(c, uwSky(), vFog), 1.0);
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
float waterTexel(vec2 c) { return texelFetch(uWaterTex, texCell(c, uCells), 0).r; }
// What a fight does to the water (game/src/battle_water.cpp, renderer_water.cpp): the rings spreading from whatever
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
// Ripples drawn along the current: stretched noise drifting downstream.
float current(vec2 along, float t) {
    return valueNoise2(along * vec2(0.35, 1.6) - vec2(t, 0.0)) * 0.55 + valueNoise2(along * vec2(0.9, 3.1) - vec2(t * 1.7, 0.0) + 7.3) * 0.3 +
           valueNoise2(along * vec2(2.3, 6.5) - vec2(t * 2.6, 0.0) + 3.1) * 0.15;
}
void main() {
    vec2 p = vWorld.xy;
    if (uWrap > 0.5 && detailWeight(p) <= hash12(floor(gl_FragCoord.xy)) * 0.92) discard;  // the close-up land's, cross-fading
    float depth = vWorld.z - groundZ(p);
    if (depth < 1.0 && depth > -1.0) depth = vWorld.z - groundZSmooth(p);  // (the waterline's own smooth contour, see groundZSmooth)
    if (depth <= -0.02) discard;
    // Where the bank is low and gentle the ground stays under the surface for cells beyond the last wet sample, and the water
    // ended on the grid in cell-sized stairs (the mesh only has a ring of dry samples). The wet samples' own shore, as a smooth line:
    // the wet-or-dry of the samples through a cubic B-spline, cut a little on the dry side of its middle, so the edge is a curve
    // where the ground would have let the water on, and the ground's own contour (steep banks) still rules where it comes first.
    float shore = 1.0;
    {
        vec2 f = p / uCellSize, i = floor(f), t = f - i;
        float c00 = waterTexel(i) > -1000.0 ? 1.0 : 0.0, c10 = waterTexel(i + vec2(1, 0)) > -1000.0 ? 1.0 : 0.0;
        float c01 = waterTexel(i + vec2(0, 1)) > -1000.0 ? 1.0 : 0.0, c11 = waterTexel(i + vec2(1, 1)) > -1000.0 ? 1.0 : 0.0;
        if (c00 + c10 + c01 + c11 < 3.5) {  // (any dry corner: the shore is near)
            vec2 t2 = t * t, t3 = t2 * t;
            vec4 wx = vec4((1.0 - t.x) * (1.0 - t.x) * (1.0 - t.x), 4.0 - 6.0 * t2.x + 3.0 * t3.x, 1.0 + 3.0 * t.x + 3.0 * t2.x - 3.0 * t3.x, t3.x) / 6.0;
            vec4 wy = vec4((1.0 - t.y) * (1.0 - t.y) * (1.0 - t.y), 4.0 - 6.0 * t2.y + 3.0 * t3.y, 1.0 + 3.0 * t.y + 3.0 * t2.y - 3.0 * t3.y, t3.y) / 6.0;
            float b = 0.0;
            for (int k = 0; k < 16; ++k) {
                vec2 o = vec2(k & 3, k >> 2) - 1.0;
                b += (waterTexel(i + o) > -1000.0 ? 1.0 : 0.0) * wx[k & 3] * wy[k >> 2];
            }
            shore = clamp((b - 0.25) / max(fwidth(b), 1e-3) + 0.5, 0.0, 1.0);
            if (shore <= 0.0) discard;
        }
    }
    float dist = distance(uEye, vWorld);
    vec2 flow = texture(uFlow, p / (uCells * uCellSize)).rg * 2.0 - 1.0;
    float speed = length(flow);
    vec2 dir = speed > 0.05 ? flow / speed : vec2(1.0, 0.0);
    vec2 along = vec2(dot(p, dir), dot(p, vec2(-dir.y, dir.x)));
    // Faster in the middle and the shallows' riffles, slack at the edges.
    float t = uTime * (0.8 + 1.6 * smoothstep(0.1, 1.2, depth)) * step(0.05, speed) + uTime * 0.15;
    float e = 0.06;
    float h0 = current(along, t), hx = current(along + vec2(e, 0.0), t), hy = current(along + vec2(0.0, e), t);
    vec2 g = vec2(hx - h0, hy - h0) / e;
    vec2 gw = dir * g.x + vec2(-dir.y, dir.x) * g.y;  // back to world axes
    float pxw = uPxScale * dist;
    // Still water (a lake, a pool, the sea) has no current to stretch ripples along: it wears the one chop every water has
    // (seaChop), the far land's lakes' too, so a lake is the same water near and far and shows no seam where they meet.
    if (speed <= 0.05) gw = seaChop(p, pxw, uTime) * 0.45 / 0.06;
    float calm = 1.0 - smoothstep(30.0, 300.0, dist) * 0.7;
    vec3 rings = uWaterFx.x > 0.5 && inBox(p, uRingBox) ? ripples(p) : vec3(0.0);
    vec3 n = normalize(vec3(-gw * 0.06 * (speed <= 0.05 ? 1.0 : calm) - rings.xy * 0.6, 1.0));
    // Colour: the bed shows through the shallows; silt-green to deep blue.
    vec3 c = inlandWater(depth, p) * kDay;
    // Blood in it: red where it is thin, dark where it is thick, and thick enough it hides the bed.
    float blood = uWaterFx.y > 0.5 && inBox(p, uDyeBox) ? 1.0 - exp(-1.25 * bloodIn(p, dir, speed, uTime)) : 0.0;
    c = mix(c, mix(vec3(0.36, 0.05, 0.045), vec3(0.17, 0.010, 0.012), blood) * kDay, blood * 0.86);
    // Sky in the surface, more at grazing angles.
    vec3 v = normalize(uEye - vWorld);
    vec3 refl = reflect(-v, n);
    // (The sky of kSkyFs, its cloud banks drifting in the surface as in a dark mirror.)
    vec3 sky = mix(kSky, kZenith, clamp(refl.z, 0.0, 1.0));
    if (feature(kFeatAtmosphere)) {
        vec2 q = refl.xy / max(refl.z, 0.08) * 1.3 + vec2(uTime * 0.004, uTime * 0.0015);
        float cn = valueNoise2(q) * 0.55 + valueNoise2(q * 2.3 + 3.1) * 0.3 + valueNoise2(q * 5.7 + 9.2) * 0.15;
        sky = mix(sky, kCloud * 0.8, smoothstep(0.62 - 0.4 * kCloudCover, 0.94 - 0.4 * kCloudCover, cn) * 0.55);
    }
    float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(n, v), 0.0), 5.0);
    c = mix(c * 0.86, sky, clamp(fresnel * 1.5 + 0.06, 0.0, 0.9));
    float lit = shadowAt(vWorld, vec3(0.0, 0.0, 1.0)) * cloudShade(p);
    c *= 0.72 + 0.28 * lit;
    c += kSunlight * pow(max(dot(reflect(-kSun, n), v), 0.0), 320.0) * 1.2 * lit;
    // Foam: a thin wet line at the edge, and white water over the riffles.
    float riffle = smoothstep(0.72, 0.9, h0) * (1.0 - smoothstep(0.1, 0.45, depth)) * step(0.05, speed);
    float edge = 1.0 - smoothstep(0.0, 0.08, depth);
    c = mix(c, vec3(0.88, 0.91, 0.92) * kDay, clamp(riffle * 0.7 + edge * 0.35, 0.0, 0.8));
    // The rings: light on the crests, dark in the troughs, white water where a big one breaks.
    c = c * (1.0 - 0.3 * clamp(-rings.z, 0.0, 1.0)) + vec3(0.5, 0.56, 0.6) * kDay * (0.38 * clamp(rings.z, 0.0, 1.0));
    c = mix(c, vec3(0.9, 0.93, 0.94) * kDay, smoothstep(0.55, 1.1, rings.z) * 0.6);
    // Soft edges: no hard cut where the water meets the bank.
    float alpha = mix(0.0, 1.0, smoothstep(-0.02, 0.12, depth)) * clamp(0.55 + depth * 0.3, 0.55, 0.95);
    alpha = max(alpha, smoothstep(-0.02, 0.12, depth) * max(blood * 0.85, clamp(abs(rings.z), 0.0, 1.0) * 0.8));
    // Open sea seen from higher up is the far sea's own (farSea), not a flat deep blue in a square: the battlefield's edge
    // must not show against the sea around it.
    float seaHere = seaWeight(vWorld.z);
    if (seaHere > 0.0) {  // (a river or a lake is none of it: the sea's whole shader, chop and foam, only where there is sea)
        c = mix(c, farSea(p, vWorld, depth), seaHere);
        alpha = mix(alpha, smoothstep(-0.02, 0.12, depth), seaHere);
    }
    // The waves of the shore over the shallows (shoreSwash, as on the land beside them).
    float energy = shoreEnergy(vWorld.z, speed);
    if (energy > 0.01 && depth < 1.4) {
        float gx = groundZ(p + vec2(1.0, 0.0)) - groundZ(p - vec2(1.0, 0.0)), gy = groundZ(p + vec2(0.0, 1.0)) - groundZ(p - vec2(0.0, 1.0));
        float px = max(fwidth(p.x), fwidth(p.y));
        float foam = shoreSwash(p, -depth, length(vec2(gx, gy)) * 0.5, energy, px).x;
        c = mix(c, vec3(0.94, 0.96, 0.96) * kDay, foam * 0.9);
        alpha = max(alpha, foam * 0.85);
    }
    if (uUw.x > 0.0 && uEye.z < vWorld.z) {  // seen from below: the surface's underside (uwUnderside), opaque
        c = mix(c, uwUnderside(vWorld), uwUnder());
        alpha = mix(alpha, 1.0, uwUnder());
    }
    alpha *= shore;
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
            albedo = mix(albedo, mix(vec3(0.80, 0.72, 0.54), vec3(0.68, 0.60, 0.44), valueNoise2(p / 3.0)), beach * 0.9);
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
            // A lake's gentle lap (a river's mouth is the ribbon's, and rivers have no waves: shoreEnergy's current is not known here, so
            // only the still water at a shore: the lakes' own, which the coarse land marks by their depth rising from nothing).
            vec3 lakeColour = farInland(p, dm);
            lakeColour = mix(lakeColour, vec3(0.9, 0.93, 0.94) * kDay, shoreSwash(p, -dm, 0.1, 0.13 * smoothstep(0.0, 0.08, D / 12.0 + 0.04), uPxScale * dist).x * 0.7);
            w = mix(sea, lakeColour, lake);
        }
        if (fielded) {
            w = farWaterSheen(w, p, vWorld, lake);  // the sky in the water, the sun's glitter, slow patches of light and dark
            // The shore: a lighter shelf in the shallows, and the foam line at the waterline (a sea's strong, a lake's a pale lap).
            float shelf = 1.0 - smoothstep(0.0, 14.0, sd);
            w = mix(w, vec3(0.22, 0.46, 0.44) * kDay, shelf * 0.35 * lake);
            float line = (1.0 - smoothstep(0.5, 2.6, sd)) * (0.35 + 0.55 * (1.0 - lake));
            w = mix(w, vec3(0.92, 0.95, 0.95) * kDay, line * (0.6 + 0.4 * valueNoise2(p / 5.0)));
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
    vFog = uwFogFactor(fogFactor(dist), dist);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kFallsFs = R"(
in vec2 vUv;
flat in float vKind;
in float vFog;
out vec4 oColor;
void main() {
    float edge = smoothstep(0.0, 0.18, vUv.x) * smoothstep(1.0, 0.82, vUv.x);
    float a;
    vec3 c;
    if (vKind > 1.5) {
        // The foam about a rock that breaks the water: a dark wet ring against the stone, white foam out of it, slowly breathing.
        vec2 q = vUv * 2.0 - 1.0;
        float r = length(q);
        float breathe = 0.5 + 0.5 * sin(uTime * 1.3 + vUv.x * 40.0 + vUv.y * 17.0);
        float churn = valueNoise2(q * 7.0 + uTime * 0.35) * 0.6 + valueNoise2(q * 15.0 - uTime * 0.5) * 0.4;
        float ring = smoothstep(0.38, 0.5, r) * (1.0 - smoothstep(0.62 + 0.12 * breathe, 1.0, r));
        float foam = ring * smoothstep(0.25, 0.65, churn + 0.25 * breathe);
        float dark = (1.0 - smoothstep(0.3, 0.62, r)) * 0.35;
        c = mix(vec3(0.03, 0.09, 0.11), vec3(0.94, 0.96, 0.96), foam / max(foam + dark, 1e-3));
        a = max(foam * 0.85, dark);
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
out vec2 vUv;
flat out vec4 vInfo;
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) * 2.0 - 1.0;
    float dist = distance(uEye, iPos);
    vec3 up = normalize(cross(uCamRight, iPos - uEye));
    vec3 world;
    if (iInfo.x > 7.5 && iInfo.x < 8.5) {
        // Upright as the men are (kUnitVs), until the eye is high over it: then it is laid back toward the screen's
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
        world += normalize(uEye - world) * min(0.45, dist * 0.3);  // before the man it burns on, as his picture is drawn (uLift)
    } else {
        float size = max(iInfo.z, uPxScale * dist * (iInfo.x > 8.5 && iInfo.x < 9.5 ? 1.3 : 2.5));
        world = iPos + (uCamRight * corner.x + up * corner.y) * size;
    }
    vUv = corner;
    vInfo = iInfo;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";
inline const char* kParticleFs = R"(
in vec2 vUv;
flat in vec4 vInfo;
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
        float a = soft * (1.0 - age);
        oColor = vec4(vec3(1.0, 0.85, 0.4) * a * 2.0, 0.0);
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
    } else if (kind > 13.5) {  // blood: a drop, or a gout of drops, dark and wet
        float ang = atan(vUv.y, vUv.x);
        float lump = 0.6 + 0.2 * sin(ang * 3.0 + seed * 40.0) + 0.14 * sin(ang * 5.0 + seed * 90.0);
        float a = (1.0 - smoothstep(lump - 0.12, lump, r)) * (1.0 - smoothstep(0.75, 1.0, age));
        vec3 c = mix(vec3(0.27, 0.010, 0.010), vec3(0.13, 0.006, 0.006), fract(seed * 7.3));
        oColor = vec4((c * (0.8 + 0.3 * vUv.y) + vec3(0.25, 0.12, 0.1) * smoothstep(0.25, 0.0, distance(vUv, vec2(-0.2, 0.3)))) * a, a);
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
        float lit = 0.75 + 0.35 * vUv.y + (smoky ? 0.9 : 0.4) * (lump - 0.5);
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
            // Fire at its heart for the first third of its life, then the smoke it made (seed below zero: a fireball's,
            // which is fire for most of it and leaves thinner smoke).
            // It has depth: a bright heart, an orange body darkening to its rim, and dark smoke rolling through it
            // in veins from the first, which take it over; each puff its own brightness, so the ball is not one shape.
            bool fiery = seed < 0.0;
            float own = fract(abs(seed) * 13.7);
            float burnFor = fiery ? 0.7 : 0.3;
            float burn = 1.0 - smoothstep(0.0, burnFor, age);
            float veins = smoothstep(0.38, 0.72, valueNoise2(vUv * 2.7 + abs(seed) * 51.0 + vec2(0.0, age * 2.5)));
            float heat = burn * (1.08 - r * 0.95) * (0.4 + 0.95 * lump) * (0.5 + 0.7 * own) * (1.0 - 0.75 * veins * smoothstep(0.1, 0.7, age / burnFor));
            // (Its smoke is not one black: brown where the fire still lights it from within, its upper side catching the day.)
            float shade = 0.55 + 0.6 * clamp(vUv.y * 0.5 + 0.5, 0.0, 1.0) + 0.5 * (lump - 0.5);
            vec3 smoke = mix(vec3(0.085, 0.066, 0.052), vec3(0.24, 0.23, 0.22), smoothstep(0.25, 1.0, age)) * shade * kDay;
            smoke += vec3(0.35, 0.12, 0.02) * burn * 0.5;
            c = mix(smoke, fireRamp(heat * 1.1), smoothstep(0.08, 0.26, heat));
            a = cover * mix(fiery ? 0.5 : 0.8, 1.0, smoothstep(0.08, 0.26, heat)) * (1.0 - smoothstep(0.55, 1.0, age));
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
