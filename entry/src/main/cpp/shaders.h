/*
 * All GLSL ES 3.0 shaders for the aquarium live here so the C++ side can stay
 * focused on scene assembly. Everything is procedural: no texture assets are
 * required, which keeps the HAP small and lets every resolution look crisp.
 */
#pragma once

namespace aq {

// ---------------------------------------------------------------------------
// Shared snippets
// ---------------------------------------------------------------------------
static const char* kNoiseGlsl = R"GLSL(
float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = p * 2.03 + vec2(17.3, 9.1);
        a *= 0.5;
    }
    return v;
}

float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Background: a full-screen water volume with light shafts and surface caustics
// ---------------------------------------------------------------------------
static const char* kBackgroundVS = R"GLSL(#version 300 es
precision highp float;
out vec2 vUv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

static const char* kBackgroundFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform vec2 uResolution;
uniform float uTime;
uniform float uNight;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = p * 2.03 + vec2(17.3, 9.1);
        a *= 0.5;
    }
    return v;
}

float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

void main() {
    vec2 uv = vUv;
    float aspect = uResolution.x / max(uResolution.y, 1.0);
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    vec2 gp = (uv - 0.5) * 2.0;

    vec3 topDay = vec3(0.075, 0.42, 0.46);
    vec3 midDay = vec3(0.030, 0.235, 0.300);
    vec3 botDay = vec3(0.010, 0.075, 0.120);
    vec3 topNight = vec3(0.012, 0.075, 0.120);
    vec3 midNight = vec3(0.006, 0.038, 0.075);
    vec3 botNight = vec3(0.002, 0.012, 0.030);

    vec3 top = mix(topDay, topNight, uNight);
    vec3 mid = mix(midDay, midNight, uNight);
    vec3 bot = mix(botDay, botNight, uNight);
    vec3 col = mix(bot, mid, smoothstep(0.0, 0.55, uv.y));
    col = mix(col, top, smoothstep(0.55, 1.0, uv.y));

    // Warm surface light in the upper left corner.
    float glow = exp(-length((uv - vec2(0.16, 0.93)) * vec2(aspect, 1.0)) * 4.4);
    col += vec3(0.62, 0.80, 0.62) * glow * (0.30 - 0.24 * uNight);

    // Rippling caustic band near the surface. Broad, slow cells read as a sheet
    // of light on the underside of the surface; a fine net looks like noise.
    float surface = smoothstep(0.62, 1.0, uv.y);
    float caus = caustic(p * vec2(1.25, 1.50) + vec2(0.0, uTime * 0.02), uTime * 0.45);
    col += mix(vec3(0.42, 0.92, 0.84), vec3(0.12, 0.38, 0.52), uNight) * caus * surface * 0.48;

    // Faint screen-space fan from the surface light. The main light shafts are
    // the world-space pass added in the composite; this only anchors the glow
    // to the bright corner without doubling the columns.
    vec2 origin = vec2(-0.58, 0.86);
    vec2 d = p - origin;
    float ang = atan(d.y, d.x);
    float beams = sin(ang * 16.0 + uTime * 0.10) * 0.5 + 0.5;
    beams *= sin(ang * 27.0 - uTime * 0.072 + 2.1) * 0.5 + 0.5;
    beams = pow(beams, 2.8);
    float beamMask = (1.0 - smoothstep(0.35, 1.9, length(d))) * smoothstep(-0.45, 0.30, uv.y);
    col += vec3(0.45, 0.75, 0.68) * beams * beamMask * (0.10 - 0.06 * uNight);

    // Soft drifting haze.
    float haze = fbm(p * vec2(2.0, 1.25) + vec2(uTime * 0.022, uTime * 0.008));
    col += vec3(0.05, 0.14, 0.15) * (haze - 0.5) * (0.42 - 0.22 * uNight);

    // Out-of-focus distant planting near the bottom of the frame.
    float sil = fbm(vec2(p.x * 2.3 + 4.3, p.y * 1.1 + uTime * 0.005));
    float silMask = smoothstep(0.30, 0.72, sil) * (1.0 - smoothstep(-0.50, -0.10, p.y));
    col = mix(col, mix(vec3(0.015, 0.085, 0.075), vec3(0.003, 0.018, 0.030), uNight), silMask * 0.45);

    // Gentle screen vignette and dithering to avoid banding.
    float vig = 1.0 - smoothstep(0.30, 1.15, length(gp * vec2(0.72, 0.88)));
    col *= mix(0.78, 1.0, vig);
    col += (hash21(uv * uResolution + uTime * 13.0) - 0.5) * 0.006;

    // Broad haze floor: the far sand edge resolves to uFogColor, so the water
    // behind it has to reach the same value gradually over a wide vertical
    // range. A narrow band here reads as a hard horizontal line slicing through
    // the shafts and caustics.
    float lowHaze = smoothstep(0.74, 0.50, uv.y);
    col = mix(col, uFogColor, lowHaze);

    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Sand floor
// ---------------------------------------------------------------------------
static const char* kMeshVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;

uniform mat4 uVp;
uniform vec3 uCamPos;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUv;
out float vFog;

void main() {
    vWorld = aPos;
    vNormal = aNormal;
    vUv = aUv;
    float dist = length(aPos - uCamPos);
    vFog = smoothstep(9.0, 30.0, dist);
    gl_Position = uVp * vec4(aPos, 1.0);
}
)GLSL";

static const char* kFloorFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
in float vFog;

uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = p * 2.03 + vec2(17.3, 9.1);
        a *= 0.5;
    }
    return v;
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

uniform sampler2D uShadowMap;
uniform mat4 uLightVp;
uniform vec2 uShadowTexel;
uniform float uShadowStrength;

// Percentage-closer comparison against the directional shadow map. The sample
// point is nudged along the surface normal toward the light, which is the
// cheapest way to keep flat sand and the crab's own carapace out of acne.
float sunShadow(vec3 world, vec3 N) {
    vec4 lightPos = uLightVp * vec4(world + N * 0.055, 1.0);
    vec3 sc = lightPos.xyz / lightPos.w * 0.5 + 0.5;
    if (sc.x <= 0.0 || sc.x >= 1.0 || sc.y <= 0.0 || sc.y >= 1.0) {
        return 1.0;
    }
    float bias = 0.0008;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float depth = texture(uShadowMap,
                                  sc.xy + vec2(float(x), float(y)) * uShadowTexel * 1.25).r;
            lit += (sc.z - bias) <= depth ? 1.0 : 0.0;
        }
    }
    lit /= 9.0;
    // Fade the effect out over the last few centimetres of the map so shadows
    // never snap on at the edge of the cast region.
    float edge = smoothstep(0.0, 0.04,
                            min(min(sc.x, 1.0 - sc.x), min(sc.y, 1.0 - sc.y)));
    return mix(1.0, lit, edge);
}

void main() {
    vec2 p = vWorld.xz;
    vec3 N = normalize(vNormal);

    float n1 = fbm(p * 0.55 + vec2(3.1, 7.7));
    float n2 = vnoise(p * 6.0);
    float n3 = vnoise(p * 19.0 + 3.0);

    vec3 sandDark = mix(vec3(0.28, 0.23, 0.16), vec3(0.050, 0.048, 0.055), uNight * 0.85);
    vec3 sandLight = mix(vec3(0.76, 0.64, 0.46), vec3(0.115, 0.135, 0.175), uNight * 0.85);
    vec3 col = mix(sandDark, sandLight, smoothstep(0.18, 0.86, n1 * 0.72 + n2 * 0.28));
    col *= 0.86 + n3 * 0.26;

    // Scattered dark pebbles.
    float pebble = smoothstep(0.79, 0.91, vnoise(p * 3.2 + 21.0));
    col = mix(col, col * 0.5 + vec3(0.045, 0.040, 0.035), pebble * 0.6);

    // Dune shading.
    float dune = fbm(p * 0.9 + 4.0);
    col *= 0.86 + dune * 0.26;

    vec3 L = normalize(uLightDir);
    float diff = max(dot(N, L), 0.0);
    float shadow = mix(1.0, sunShadow(vWorld, N), uShadowStrength);
    // Direct sun is occluded, the skylight floor of the tank is not; caustics
    // are refracted sunlight, so they fade out with the shadow as well.
    float sunMask = mix(0.07, 1.0, shadow);
    col *= 0.66 + 0.48 * diff * sunMask;

    // Sunlight net on the sand. Two layers, but the fine one is kept weak so the
    // floor shows a few large moving sheets of light instead of dense mesh.
    float causA = caustic(p * 0.62, uTime * 0.55);
    float causB = caustic(p * 1.32 + vec2(4.7, 2.1), uTime * 0.41 + 2.0);
    float caus = causA + causB * 0.30;
    float causMask = smoothstep(-15.0, 3.0, p.x) * smoothstep(-12.0, 4.0, p.y);
    col += mix(vec3(0.55, 0.98, 0.82), vec3(0.14, 0.46, 0.60), uNight)
         * caus * (0.46 - 0.20 * uNight) * causMask * mix(0.12, 1.0, shadow);

    vec3 V = normalize(uCamPos - vWorld);
    float fres = pow(1.0 - max(dot(N, V), 0.0), 4.0);
    col = mix(col, uFogColor * 1.12, fres * 0.35);

    // Distance fog must be per-fragment: the sand plane is huge, so per-vertex
    // fog would saturate every corner and flatten the whole floor.
    float dist = length(uCamPos - vWorld);
    float fog = smoothstep(6.5, 28.0, dist);
    col = mix(col, uFogColor, fog);
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Rocks
// ---------------------------------------------------------------------------
static const char* kRockFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
in float vFog;

uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = p * 2.03 + vec2(17.3, 9.1);
        a *= 0.5;
    }
    return v;
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

uniform sampler2D uShadowMap;
uniform mat4 uLightVp;
uniform vec2 uShadowTexel;
uniform float uShadowStrength;

float sunShadow(vec3 world, vec3 N) {
    vec4 lightPos = uLightVp * vec4(world + N * 0.06, 1.0);
    vec3 sc = lightPos.xyz / lightPos.w * 0.5 + 0.5;
    if (sc.x <= 0.0 || sc.x >= 1.0 || sc.y <= 0.0 || sc.y >= 1.0) {
        return 1.0;
    }
    float bias = 0.0009;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float depth = texture(uShadowMap,
                                  sc.xy + vec2(float(x), float(y)) * uShadowTexel * 1.25).r;
            lit += (sc.z - bias) <= depth ? 1.0 : 0.0;
        }
    }
    return lit / 9.0;
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    float grain = fbm(vWorld.xz * 1.6 + vWorld.y * 0.9);
    vec3 rock = mix(vec3(0.13, 0.125, 0.115), vec3(0.38, 0.35, 0.30), grain);
    float moss = smoothstep(0.38, 0.78, fbm(vWorld.xz * 2.2 + 5.0)) * smoothstep(0.05, 0.85, N.y);
    rock = mix(rock, vec3(0.11, 0.26, 0.11), moss * 0.8);
    rock *= mix(1.0, 0.28, uNight * 0.9);

    float ndl = max(dot(N, L), 0.0);
    float ao = 0.55 + 0.45 * clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
    float shadow = mix(1.0, sunShadow(vWorld, N), uShadowStrength);
    vec3 col = rock * (0.55 + 0.75 * ndl * mix(0.10, 1.0, shadow)) * ao;

    vec3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0), 36.0);
    col += vec3(0.55, 0.75, 0.70) * spec * 0.18 * (1.0 - uNight * 0.6);

    float caus = caustic(vWorld.xz * 0.88 + vWorld.y * 0.25, uTime * 0.50);
    col += mix(vec3(0.45, 0.90, 0.78), vec3(0.12, 0.38, 0.50), uNight)
         * caus * 0.32 * (0.35 + 0.65 * clamp(N.y, 0.0, 1.0)) * mix(0.15, 1.0, shadow);

    col = mix(col, uFogColor, vFog);
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Swaying plants (ribbon blades with baked world positions)
// ---------------------------------------------------------------------------
static const char* kPlantVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aTint;
layout(location = 4) in float aPhase;
layout(location = 5) in float aSway;

uniform mat4 uVp;
uniform vec3 uCamPos;
uniform float uTime;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUv;
out vec3 vTint;
out float vHeight;
out float vPhase;
out float vFog;

void main() {
    vec3 p = aPos;
    float h = aUv.y;
    float phase = aPhase;
    float sway = sin(uTime * (0.5 + aSway * 1.7) + phase + p.z * 0.35);
    float sway2 = sin(uTime * 0.79 + phase * 1.7 + p.x * 0.62);
    float amp = aSway * h * h;
    p.x += (sway * 0.75 + sway2 * 0.25) * amp;
    p.z += sway2 * amp * 0.45;
    p.y += (1.0 - cos(uTime * 0.55 + phase)) * amp * 0.025;

    vWorld = p;
    vNormal = aNormal;
    vUv = aUv;
    vTint = aTint;
    vHeight = h;
    vPhase = phase;
    vFog = smoothstep(9.0, 30.0, length(p - uCamPos));
    gl_Position = uVp * vec4(p, 1.0);
}
)GLSL";

static const char* kPlantFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
in vec3 vTint;
in float vHeight;
in float vPhase;
in float vFog;

uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) {
        N = -N;
    }
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    vec3 base = mix(vec3(0.020, 0.095, 0.040), vec3(0.26, 0.62, 0.28), pow(vHeight, 0.85));
    base *= vTint;

    float vein = 1.0 - smoothstep(0.0, 0.13, abs(vUv.x - 0.5));
    base += vTint * vec3(0.10, 0.22, 0.08) * vein * (1.0 - vHeight * 0.4);

    float ndl = max(dot(N, L), 0.0);
    float back = pow(max(dot(-V, L), 0.0), 2.2);
    vec3 col = base * (0.48 + 0.8 * ndl + 0.85 * back);

    // Translucent glowing tips.
    col += vTint * vec3(0.36, 0.78, 0.40) * 0.22 * pow(vHeight, 2.2);

    float caus = caustic(vWorld.xz * 1.25 + vWorld.y * 0.4, uTime * 0.50);
    col += vec3(0.36, 0.80, 0.52) * caus * 0.24 * vHeight;

    col *= mix(1.0, 0.32, uNight * 0.9);
    col += vTint * vec3(0.04, 0.12, 0.06) * uNight * (0.4 + 0.6 * sin(vPhase + uTime * 0.7));

    col = mix(col, uFogColor, vFog);
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Near-lens foreground fronds: dark, soft-edged shapes that frame the tank and
// read as out-of-focus because they are only ~3 m from the camera.
// ---------------------------------------------------------------------------
static const char* kForegroundVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aTint;
layout(location = 4) in float aPhase;
layout(location = 5) in float aSway;

uniform mat4 uVp;
uniform float uTime;

out vec2 vUv;
out float vPhase;
out float vHeight;

void main() {
    vec3 p = aPos;
    float h = aUv.y;
    float amp = aSway * h * h;
    // Near blades drift slower and with less travel than the reef behind them.
    float sway = sin(uTime * (0.26 + aSway * 0.55) + aPhase + p.x * 0.4);
    p.x += sway * amp * 0.55;
    p.z += cos(uTime * 0.21 + aPhase * 1.3) * amp * 0.18;

    vUv = aUv;
    vPhase = aPhase;
    vHeight = h;
    gl_Position = uVp * vec4(p, 1.0);
}
)GLSL";

static const char* kForegroundFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
in float vPhase;
in float vHeight;

uniform float uTime;
uniform float uNight;
out vec4 outColor;

void main() {
    // Both sides of the ribbon fade out over a wide band, which is what sells
    // the defocused near-lens look instead of a crisp cut-out silhouette.
    float side = min(vUv.x, 1.0 - vUv.x);
    float edge = smoothstep(0.0, 0.40, side);
    float tip = 1.0 - smoothstep(0.60, 1.0, vHeight) * 0.55;
    float breathe = 0.88 + 0.12 * sin(uTime * 0.29 + vPhase);
    float alpha = edge * tip * 0.92 * breathe;

    // Near-black kelp. Only a very dark silhouette contrasts with the shadowed
    // sand at this corner; a mid green just dissolved into it.
    vec3 col = mix(vec3(0.004, 0.018, 0.015), vec3(0.002, 0.008, 0.008), uNight);
    col *= 0.88 + 0.12 * vHeight;
    outColor = vec4(col, alpha);
}
)GLSL";

// ---------------------------------------------------------------------------
// Coral branches
// ---------------------------------------------------------------------------
static const char* kCoralVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aTint;
layout(location = 4) in float aTip;

uniform mat4 uVp;
uniform vec3 uCamPos;
uniform float uTime;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUv;
out vec3 vTint;
out float vTip;
out float vFog;

void main() {
    vWorld = aPos;
    vNormal = aNormal;
    vUv = aUv;
    vTint = aTint;
    vTip = aTip;
    vFog = smoothstep(9.0, 30.0, length(aPos - uCamPos));
    gl_Position = uVp * vec4(aPos, 1.0);
}
)GLSL";

static const char* kCoralFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
in vec3 vTint;
in float vTip;
in float vFog;

uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

uniform sampler2D uShadowMap;
uniform mat4 uLightVp;
uniform vec2 uShadowTexel;
uniform float uShadowStrength;

float sunShadow(vec3 world, vec3 N) {
    vec4 lightPos = uLightVp * vec4(world + N * 0.06, 1.0);
    vec3 sc = lightPos.xyz / lightPos.w * 0.5 + 0.5;
    if (sc.x <= 0.0 || sc.x >= 1.0 || sc.y <= 0.0 || sc.y >= 1.0) {
        return 1.0;
    }
    float bias = 0.0009;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float depth = texture(uShadowMap,
                                  sc.xy + vec2(float(x), float(y)) * uShadowTexel * 1.25).r;
            lit += (sc.z - bias) <= depth ? 1.0 : 0.0;
        }
    }
    return lit / 9.0;
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    vec3 base = mix(vec3(0.42, 0.13, 0.13), vTint, smoothstep(0.0, 0.85, vTip));
    float pores = 0.85 + 0.3 * vnoise(vWorld.xy * 26.0 + vWorld.z * 18.0);
    base *= pores;

    float ndl = max(dot(N, L), 0.0);
    float back = pow(max(dot(-V, L), 0.0), 2.0);
    float shadow = mix(1.0, sunShadow(vWorld, N), uShadowStrength);
    vec3 col = base * (0.55 + 0.7 * ndl * mix(0.10, 1.0, shadow) + 0.55 * back);

    vec3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0), 28.0);
    col += vec3(1.0, 0.72, 0.6) * spec * 0.20;

    // Bioluminescent tips at night.
    col += vTint * (0.35 + 0.65 * sin(uTime * 1.6 + vWorld.y * 3.0)) * 0.16 * uNight * smoothstep(0.45, 1.0, vTip);

    float caus = caustic(vWorld.xz * 0.95 + vWorld.y * 0.3, uTime * 0.52);
    col += vec3(0.45, 0.88, 0.78) * caus * 0.26 * mix(0.2, 1.0, shadow);

    col *= mix(1.0, 0.4, uNight * 0.85);
    col = mix(col, uFogColor, vFog);
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Fish
// ---------------------------------------------------------------------------
static const char* kFishVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aPart;

uniform mat4 uModel;
uniform mat3 uNormalMat;
uniform mat4 uVp;
uniform vec3 uCamPos;
uniform float uTime;
uniform float uPhase;
uniform float uSpeed;
uniform float uWiggle;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vLocalNormal;
out vec3 vLocal;
out float vPart;
out float vFog;

void main() {
    vec3 p = aPos;
    float bodyT = clamp((0.55 - aPos.z) / 1.05, 0.0, 1.0);
    float swimT = uTime * (4.4 + uSpeed * 7.5);
    float wave = sin(swimT - aPos.z * 4.3 + uPhase);
    p.x += wave * uWiggle * (0.30 + 0.70 * bodyT * bodyT);

    float tailT = clamp((-aPos.z - 0.42) / 0.56, 0.0, 1.0);
    p.x += sin(swimT - aPos.z * 5.2 + uPhase - 0.65) * uWiggle * tailT * 0.85;

    if (aPart > 2.5) {
        float side = aPart > 3.5 ? 1.0 : -1.0;
        p.y += sin(uTime * 6.4 + uPhase + side) * 0.035;
        p.x += side * 0.02 * sin(uTime * 4.8 + uPhase);
    }

    vec4 world = uModel * vec4(p, 1.0);
    vWorld = world.xyz;
    vNormal = normalize(uNormalMat * aNormal);
    vLocalNormal = aNormal;
    vLocal = aPos;
    vPart = aPart;

    float dist = length(world.xyz - uCamPos);
    vFog = smoothstep(9.0, 29.0, dist);
    gl_Position = uVp * world;
}
)GLSL";

static const char* kFishFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec3 vLocalNormal;
in vec3 vLocal;
in float vPart;
in float vFog;

uniform vec3 uBaseColor;
uniform vec3 uBellyColor;
uniform vec3 uAccentColor;
uniform vec3 uFinColor;
uniform float uPattern;
uniform float uGlow;
uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
// Distant "ghost" mode used by the visiting giant: a flat silhouette instead of
// a lit body. Zero for every resident fish.
uniform float uGhost;
uniform vec3 uGhostColor;
uniform float uGhostRim;
uniform vec3 uGhostRimColor;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

void main() {
    if (uGhost > 0.001) {
        // A faint rim keeps the giant legible at night, when a darker-than-water
        // silhouette would simply disappear into the black.
        vec3 Ng = normalize(vNormal);
        vec3 Vg = normalize(uCamPos - vWorld);
        float rim = pow(clamp(1.0 - abs(dot(Ng, Vg)), 0.0, 1.0), 3.0) * uGhostRim;
        // A whisper of internal form: the back catches a little more water light
        // than the belly, so the silhouette is not one flat fill.
        float form = smoothstep(-0.35, 0.30, vLocal.y);
        vec3 body = uGhostColor * (0.86 + 0.26 * form);
        outColor = vec4(mix(body, uGhostRimColor, rim), uGhost);
        return;
    }
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) {
        N = -N;
    }
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    bool isFin = vPart > 0.5;
    vec3 base;
    // Fin membrane striation; reused by the backlight term below.
    float ray = 0.5 + 0.5 * sin(vLocal.y * 46.0 + vLocal.z * 12.0);

    if (isFin) {
        base = uFinColor * (0.50 + 0.34 * ray);
        base = mix(base, uBaseColor, 0.30);
    } else {
        float belly = 1.0 - smoothstep(-0.20, 0.10, vLocal.y);
        base = mix(uBaseColor, uBellyColor, belly * 0.95);

        if (uPattern < 0.5) {
            // Neon tetra: silver belly, electric-blue lateral stripe, red rear flank.
            float bellyMask = 1.0 - smoothstep(-0.155, -0.075, vLocal.y);
            base = mix(base, uBellyColor, bellyMask * 0.85);
            float line = 1.0 - smoothstep(0.020, 0.055, abs(vLocal.y - 0.030));
            base = mix(base, uAccentColor, line * 1.0);
            float red = smoothstep(-0.170, -0.105, vLocal.y) * (1.0 - smoothstep(-0.070, -0.020, vLocal.y))
                      * (1.0 - smoothstep(-0.300, 0.020, vLocal.z));
            base = mix(base, vec3(0.94, 0.09, 0.07), red * 0.88);
        } else if (uPattern < 1.5) {
            // Angelfish: slender vertical bars over a silver body.
            float bars = 0.5 + 0.5 * sin(vLocal.z * 22.0 + 1.2);
            base = mix(base, uAccentColor, smoothstep(0.72, 0.97, bars) * 0.72);
            base = mix(base, uBellyColor, smoothstep(0.05, 0.4, vLocal.y) * 0.35);
        } else if (uPattern < 2.5) {
            // Corydoras: fine speckles.
            float sp = smoothstep(0.74, 0.86, vnoise(vLocal.xy * 34.0 + vLocal.z * 12.0));
            base = mix(base, uAccentColor, sp * 0.65);
        } else if (uPattern < 3.5) {
            // Goldfish: warm gradient toward the tail.
            base = mix(base, uAccentColor, (1.0 - smoothstep(-0.45, 0.35, vLocal.z)) * 0.45);
            base = mix(base, uBellyColor, (1.0 - smoothstep(-0.20, 0.0, vLocal.y)) * 0.35);
        } else if (uPattern < 4.5) {
            // Guppy: iridescent gradient with a bright tail.
            base = mix(base, uAccentColor, (1.0 - smoothstep(-0.5, 0.1, vLocal.z)) * 0.75);
            float shine = smoothstep(0.02, 0.16, vLocal.y) * smoothstep(0.0, 0.45, vLocal.z);
            base += uBellyColor * shine * 0.25;
        } else {
            // Clownfish: orange body crossed by three white bands with dark seams.
            float band1 = 1.0 - smoothstep(0.042, 0.088, abs(vLocal.z - 0.29));
            float band2 = 1.0 - smoothstep(0.038, 0.082, abs(vLocal.z - 0.02));
            float band3 = 1.0 - smoothstep(0.036, 0.078, abs(vLocal.z + 0.27));
            float band = clamp(band1 + band2 + band3, 0.0, 1.0);
            float wide1 = 1.0 - smoothstep(0.096, 0.140, abs(vLocal.z - 0.29));
            float wide2 = 1.0 - smoothstep(0.090, 0.132, abs(vLocal.z - 0.02));
            float wide3 = 1.0 - smoothstep(0.086, 0.126, abs(vLocal.z + 0.27));
            float edge = clamp(clamp(wide1 + wide2 + wide3, 0.0, 1.0) - band, 0.0, 1.0);
            base = mix(base, vec3(0.05, 0.035, 0.04), edge * 0.62);
            base = mix(base, uAccentColor, band * 0.95);
        }

        // Eye decal around the head.
        float side = vLocal.x >= 0.0 ? 1.0 : -1.0;
        vec3 eyeCenter = vec3(side * 0.058, 0.052, 0.345);
        vec3 eyeDiff = vLocal - eyeCenter;
        eyeDiff.y *= 1.6;
        eyeDiff.x *= 0.7;
        float eye = (1.0 - smoothstep(0.013, 0.034, length(eyeDiff)))
                  * smoothstep(0.35, 0.7, abs(normalize(vLocalNormal).x));
        base = mix(base, vec3(0.015, 0.018, 0.025), eye * 0.96);
        float glint = 1.0 - smoothstep(0.0, 0.009, length(vLocal - vec3(side * 0.062, 0.060, 0.350)));
        base = mix(base, vec3(0.95, 0.98, 1.0), glint * eye * 0.70);
        // Wet cornea: a catchlight that only appears when the sun and the camera
        // line up, so the eye glints as the fish turns instead of being a decal.
        float cornea = pow(max(dot(reflect(-L, N), V), 0.0), 56.0);
        base = mix(base, vec3(1.0, 0.99, 0.95), eye * cornea * 1.5);

        // Subtle mouth line.
        float mouth = 1.0 - smoothstep(0.0, 0.04, length(vec2(vLocal.y + 0.004, vLocal.z - 0.492)));
        base = mix(base, base * 0.35, mouth * 0.7);

        // Body shading: darker underside, brighter back, so the silhouette has volume.
        base *= mix(0.74, 1.06, smoothstep(-0.16, 0.16, vLocal.y));
    }

    float ndl = dot(N, L);
    // Wrapped diffuse: light spills past the terminator, which is what makes a
    // small scaly body read as soft flesh instead of a plastic toy.
    float wrap = clamp((ndl + 0.40) / 1.40, 0.0, 1.0);
    vec3 col = base * (0.30 + 0.82 * wrap);

    // Light that travels through the animal. A fin is a thin membrane, so the
    // side facing away from the sun glows instead of going flat black; the
    // belly picks up a weaker version of the same transmission.
    float back = clamp(-ndl, 0.0, 1.0);
    float thin = isFin ? (0.55 + 0.45 * ray)
                       : (1.0 - smoothstep(-0.20, -0.05, vLocal.y));
    vec3 transColor = isFin ? mix(uFinColor, uBaseColor, 0.35)
                            : mix(uBellyColor, uBaseColor, 0.55);
    float transAmt = isFin ? 0.40 : 0.12;
    col += transColor * pow(back, 1.35) * thin * transAmt * (1.0 - uNight * 0.35);

    vec3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0), isFin ? 20.0 : 72.0);
    col += vec3(1.0, 0.96, 0.88) * spec * (isFin ? 0.12 : 0.34) * (1.0 - uNight * 0.45);

    float fres = pow(1.0 - max(dot(N, V), 0.0), 3.0);
    col += mix(uBaseColor, vec3(0.55, 0.88, 1.0), 0.55) * fres * (0.08 + 0.20 * uNight);

    // Thin-film sheen: the tint slides from warm silver through cyan to violet
    // as the surface turns away from the eye, so the school shimmers when it
    // turns. Species without reflective scales get a much weaker version.
    float graze = 1.0 - max(dot(N, V), 0.0);
    vec3 sheen = 0.5 + 0.5 * cos(6.28318 * (vec3(0.02, 0.34, 0.66) + graze * 1.30));
    float sheenAmt = uPattern < 0.5 ? 0.18 : (uPattern > 3.5 ? 0.14 : 0.07);
    sheenAmt *= isFin ? 0.55 : 1.0;
    col += sheen * pow(graze, 2.0) * sheenAmt * (1.0 - uNight * 0.45);

    float caus = caustic(vWorld.xz * 0.9 + vWorld.y * 0.15, uTime * 0.50);
    col += vec3(0.46, 0.90, 0.78) * caus * 0.22 * clamp(N.y, 0.0, 1.0) * (1.0 - uNight * 0.6);

    if (!isFin && uGlow > 0.01) {
        float glowPulse = 0.45 + 0.55 * sin(uTime * 2.1 + vLocal.z * 8.0 + vLocal.y * 4.0);
        col += uAccentColor * uGlow * uNight * (0.35 + 0.65 * glowPulse);
    }

    col *= mix(1.0, 0.55, uNight * 0.45);
    col = mix(col, uFogColor, vFog * 0.92);
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Giant manta ray: a procedural wing membrane that beats in the vertex shader.
// The same deformation is reused by the shadow pass so the silhouette on the
// sand ripples with the wings.
// ---------------------------------------------------------------------------
static const char* kMantaVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aPart;

uniform mat4 uModel;
uniform mat3 uNormalMat;
uniform mat4 uVp;
uniform vec3 uCamPos;
uniform float uTime;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vLocal;
out vec2 vUv;
out float vPart;
out float vFog;

// Slow wing beat. The tips travel the most, with a lag toward the trailing edge
// so the membrane ripples instead of moving like a rigid plank.
vec3 MantaShape(vec3 p, float t) {
    float a = clamp(abs(p.x), 0.0, 1.0);
    float beat = t * 1.15;
    p.y += 0.30 * pow(a, 1.5) * sin(beat - a * 1.35 + p.z * 1.10);
    p.y += 0.055 * pow(a, 2.0) * sin(beat - 1.20 + p.z * 0.55);
    float tail = max(-p.z - 0.46, 0.0);
    p.x += sin(beat * 0.75 + p.z * 2.60) * 0.10 * tail * tail;
    p.y += sin(beat * 0.75 + p.z * 2.60 + 1.20) * 0.06 * tail * tail;
    return p;
}

void main() {
    vec3 p = MantaShape(aPos, uTime);

    // Rebuild the normal from the deformed surface so the moving wings shade
    // with the flap instead of keeping their rest pose.
    vec3 n = aNormal;
    if (aPart < 0.5) {
        float e = 0.03;
        vec3 pa = MantaShape(aPos + vec3(e, 0.0, 0.0), uTime);
        vec3 pz = MantaShape(aPos + vec3(0.0, 0.0, e), uTime);
        vec3 fn = normalize(cross(pa - p, pz - p));
        if (dot(fn, aNormal) < 0.0) {
            fn = -fn;
        }
        n = normalize(mix(aNormal, fn, 0.85));
    }

    vec4 world = uModel * vec4(p, 1.0);
    vWorld = world.xyz;
    vNormal = normalize(uNormalMat * n);
    vLocal = aPos;
    vUv = aUv;
    vPart = aPart;
    vFog = smoothstep(9.0, 34.0, length(world.xyz - uCamPos));
    gl_Position = uVp * world;
}
)GLSL";

static const char* kMantaFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec3 vLocal;
in vec2 vUv;
in float vPart;
in float vFog;

uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
uniform float uTime;
uniform float uNight;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    return pow(clamp(1.0 - abs(v * 2.0 - 1.0), 0.0, 1.0), 5.0);
}

void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) {
        N = -N;
    }
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    // Seen from below, the ray reads as a silhouette: the underside sits in its
    // own shade, while the thin leading edge and the canopy above it carry the
    // sunlight. Keep the belly dark — sunlit caustic patches on it looked like a
    // patterned lamp instead of water light.
    float backness = smoothstep(-0.25, 0.45, N.y);
    vec3 back = vec3(0.062, 0.082, 0.092);
    vec3 belly = vec3(0.268, 0.276, 0.264);
    vec3 base = mix(belly, back, backness);

    // The membrane is a thin sheet, so when it faces the camera dead-on the
    // wrapped diffuse is almost constant and the animal collapses into a paper
    // kite. Give the belly its own baked-in form: a lit ridge down the body, a
    // fall-off across the span, and a darker trailing edge. It is all tied to
    // the parameterisation, so it holds up from any angle and keeps the
    // head-on passes reading as a curved underside instead of a flat cutout.
    float span = abs(vUv.y * 2.0 - 1.0);   // 0 on the midline, 1 at the tips
    float chord = vUv.x;                   // 0 trailing edge, 1 leading edge
    float membrane = step(vPart, 0.5);
    float bellyMask = (1.0 - backness) * membrane;
    float ridge = 1.0 - smoothstep(0.0, 0.38, span);
    float tips = smoothstep(0.55, 1.0, span);
    float trailing = 1.0 - smoothstep(0.0, 0.22, chord);
    base *= 1.0 + 0.24 * ridge * bellyMask;
    base *= 1.0 - 0.32 * tips * bellyMask;
    base *= 1.0 - 0.20 * trailing * bellyMask;

    // Fine skin grain plus a broad dapple, so the belly is never one flat fill
    // when the sheet squares up to the camera.
    float grain  = vnoise(vLocal.xz * 7.0);
    float fine   = vnoise(vLocal.xz * 24.0 + 3.0);
    base *= 1.0 + ((grain * 0.65 + fine * 0.35) - 0.5) * 0.10 * bellyMask;

    if (vPart > 0.5 && vPart < 1.5) {
        base *= 0.95;
    } else if (vPart > 1.5) {
        base = mix(base, vec3(0.09, 0.12, 0.14), 0.55);
    }

    // Faint grey mottling over the back only.
    float mottle = vnoise(vLocal.xz * 6.5) * 0.6 + vnoise(vLocal.xz * 14.0 + 4.0) * 0.4;
    base = mix(base, base * 1.30, smoothstep(0.48, 0.94, mottle) * backness * 0.45);

    // Sunlight rakes the leading edge from above; the middle of the belly falls
    // away into shadow.
    float lead = smoothstep(0.30, 1.0, vUv.x) * (1.0 - backness);
    base += vec3(0.075, 0.095, 0.092) * lead;

    float ndl = max(dot(N, L), 0.0);
    float wrap = ndl * 0.50 + 0.50;
    vec3 col = base * (0.80 + 0.55 * wrap) * (1.0 - 0.22 * uNight);

    vec3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0), 36.0);
    col += vec3(0.95, 0.98, 0.95) * spec * 0.10 * (1.0 - 0.60 * uNight);

    // A crisp caustic net on the underside read like a projected lamp, so the
    // body only takes a broad, slow-moving wash of surface light. Texture comes
    // from the skin mottling above instead of crawling dots.
    float wash = 0.5 + 0.5 * sin(vWorld.x * 0.42 + vWorld.z * 0.18 - uTime * 0.20);
    wash *= wash;
    col += vec3(0.26, 0.56, 0.56) * wash * 0.090 * (1.0 - 0.45 * uNight);

    // Thin membrane tips glow where light leaks through. The rest of the margin
    // stays dark: a bright outline all the way round made the animal read as a
    // sticker pasted on the water.
    float tipGlow = smoothstep(0.90, 1.0, span) * membrane;
    col += vec3(0.26, 0.50, 0.54) * tipGlow * (0.30 + 0.08 * uNight);
    col = mix(col, uFogColor, tipGlow * 0.18);

    // Water absorption cools the far side and lets it sink into the volume.
    float depthTint = clamp(vFog * 1.25, 0.0, 1.0);
    col = mix(col, col * vec3(0.58, 0.84, 0.96), depthTint * 0.60);

    col *= mix(1.0, 0.55, uNight * 0.55);
    col = mix(col, uFogColor, clamp(vFog, 0.0, 1.0) * 0.80);
    outColor = vec4(col, 1.0);
}
)GLSL";

static const char* kMantaShadowVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aPart;

uniform mat4 uModel;
uniform mat4 uVp;
uniform vec3 uPose;
uniform vec2 uSpanScale;
uniform float uAnchorZ;
uniform float uFloorY;
uniform float uTime;

out vec2 vUv;
out float vPart;

vec3 MantaShape(vec3 p, float t) {
    float a = clamp(abs(p.x), 0.0, 1.0);
    float beat = t * 1.15;
    p.y += 0.30 * pow(a, 1.5) * sin(beat - a * 1.35 + p.z * 1.10);
    p.y += 0.055 * pow(a, 2.0) * sin(beat - 1.20 + p.z * 0.55);
    float tail = max(-p.z - 0.46, 0.0);
    p.x += sin(beat * 0.75 + p.z * 2.60) * 0.10 * tail * tail;
    p.y += sin(beat * 0.75 + p.z * 2.60 + 1.20) * 0.06 * tail * tail;
    return p;
}

void main() {
    vec3 world = (uModel * vec4(MantaShape(aPos, uTime), 1.0)).xyz;
    // The ray swims too high for an honest projection: it would land behind the
    // reef, entirely hidden by rocks and weeds. Track the ray in x, but drop the
    // silhouette onto the open sand in front of the reef and compress the chord
    // so the wing outline stays readable instead of stretching to the horizon.
    vec3 onFloor = vec3(
        uPose.x + (world.x - uPose.x) * uSpanScale.x,
        uFloorY,
        uAnchorZ + (world.z - uPose.z) * uSpanScale.y);
    vUv = aUv;
    vPart = aPart;
    gl_Position = uVp * vec4(onFloor, 1.0);
}
)GLSL";

static const char* kMantaShadowFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
in float vPart;

uniform float uStrength;
out vec4 outColor;

void main() {
    // Everything is feathered hard: the membrane is thin and far away, so a
    // crisp cut-out would read as a decal instead of a passing shadow.
    float chordFade = smoothstep(0.0, 0.30, vUv.x) * smoothstep(1.0, 0.70, vUv.x);
    float spanFade = smoothstep(0.0, 0.18, 1.0 - abs(vUv.y * 2.0 - 1.0));
    // The whip tail is too thin to cast a legible shape at this distance.
    float tailFade = vPart > 1.5 ? 0.0 : 1.0;
    float alpha = chordFade * spanFade * tailFade * uStrength;
    outColor = vec4(0.0, 0.0, 0.0, clamp(alpha, 0.0, 0.62));
}
)GLSL";

// ---------------------------------------------------------------------------
// Anemone: tentacles bend about their own roots and curl toward nearby fish
// ---------------------------------------------------------------------------
static const char* kAnemoneVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aTint;
layout(location = 3) in float aTip;
layout(location = 4) in float aPhase;
layout(location = 5) in vec3 aRoot;

uniform mat4 uVp;
uniform vec3 uCamPos;
uniform vec3 uCenter;
uniform vec3 uFishPos[3];
uniform float uTime;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vTint;
out float vTip;
out float vPhase;
out float vFog;

void main() {
    vec3 p = aPos;
    float w = aTip * aTip;

    // Idle sway: each tentacle has its own phase, and its resting direction
    // (radially outward from the anemone) biases the motion.
    vec3 radial = vec3(aRoot.x - uCenter.x, 0.0, aRoot.z - uCenter.z);
    float rl = length(radial.xz);
    radial = rl > 1e-4 ? radial / rl : vec3(1.0, 0.0, 0.0);

    float wave = sin(uTime * 1.15 + aPhase + aRoot.x * 1.6 + aRoot.z * 1.2);
    float wave2 = sin(uTime * 0.73 + aPhase * 1.7 - aRoot.z * 2.0);
    vec3 bend = radial * (wave * 0.085 + wave2 * 0.048);
    // A small horizontal loop at the tip so each finger draws a lazy circle
    // rather than swinging on a single line.
    bend.x += cos(uTime * 1.45 + aPhase * 1.3) * 0.038;
    bend.z += sin(uTime * 1.30 + aPhase * 0.9 + 1.7) * 0.038;
    bend.y = wave2 * 0.026;

    // The column itself breathes slowly, so the whole host is never still.
    if (aTip < 0.001) {
        vec3 dr = p - uCenter;
        float dl = length(dr.xz);
        if (dl > 1e-4) {
            p.xz += (dr.xz / dl) * 0.014 * sin(uTime * 0.85);
        }
        p.y += 0.010 * sin(uTime * 0.85 + 1.1);
    }

    // A clownfish brushing through the crown pulls the nearest tentacle tips
    // toward it and makes them flutter, so the anemone visibly holds the fish.
    // The reach is wide enough that a fish nestled among the fingers always
    // bends several of them at once.
    for (int i = 0; i < 3; ++i) {
        vec3 fish = uFishPos[i];
        vec3 contact = aRoot + (aPos - aRoot) * aTip;
        vec3 toFish = fish - contact;
        float d = length(toFish);
        float infl = 1.0 - smoothstep(0.10, 1.15, d);
        if (infl > 0.001) {
            bend += normalize(toFish + vec3(0.0, 1e-4, 0.0)) * infl * 0.40;
            bend.y += sin(uTime * 5.5 + aPhase * 3.1) * infl * 0.070;
        }
    }

    p += bend * w;

    vWorld = p;
    vNormal = aNormal;
    vTint = aTint;
    vTip = aTip;
    vPhase = aPhase;
    vFog = smoothstep(9.0, 30.0, length(p - uCamPos));
    gl_Position = uVp * vec4(p, 1.0);
}
)GLSL";

static const char* kAnemoneFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec3 vTint;
in float vTip;
in float vPhase;
in float vFog;

uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
out vec4 outColor;

void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) {
        N = -N;
    }
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    float ndl = max(dot(N, L), 0.0);
    vec3 col = vTint * (0.34 + 0.72 * ndl);

    // Fleshy translucency: light gathered through the tentacle and scattered
    // out the far side, which keeps the anemone soft instead of plastic.
    float back = pow(max(dot(-V, L), 0.0), 2.0);
    col += vTint * vec3(1.0, 0.42, 0.80) * back * 0.34;

    float rim = pow(1.0 - max(dot(N, V), 0.0), 2.4);
    col += vTint * rim * 0.20;

    // Tips glow and breathe a little, so the crown never looks frozen. Tinted
    // magenta, not white, or the whole crown reads as bleached coral.
    col += vTint * vec3(1.0, 0.52, 0.88) * vTip
         * (0.12 + 0.06 * sin(uTime * 1.9 + vPhase * 2.3));

    // Tentacle roots fall into shadow under the crown, which gives the mass
    // volume instead of a flat ball of spikes.
    col *= mix(0.72, 1.0, smoothstep(0.0, 0.42, vTip));

    float patches = 0.5 + 0.5 * sin(vWorld.x * 0.62 + uTime * 0.30)
                              * sin(vWorld.z * 0.71 - uTime * 0.24 + 1.3);
    col += vec3(0.55, 0.9, 0.80) * patches * patches * 0.06 * (1.0 - uNight * 0.6);

    col *= mix(1.0, 0.60, uNight * 0.55);
    col = mix(col, uFogColor, vFog);
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Ground critters (crabs, shrimp) with procedural limb animation
// ---------------------------------------------------------------------------
static const char* kCritterVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aTint;
layout(location = 3) in float aPart;
layout(location = 4) in float aPhase;

uniform mat4 uModel;
uniform mat3 uNormalMat;
uniform mat4 uVp;
uniform vec3 uCamPos;
uniform float uTime;
uniform float uPhase;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vTint;
out vec3 vLocal;
out float vPart;
out float vFog;

void main() {
    vec3 p = aPos;
    float t = uTime + uPhase;

    if (aPart > 0.5 && aPart < 1.5) {
        // Walking legs / pleopods: the further from the body, the wider the swing.
        float w = clamp((0.36 - aPos.y) / 0.36, 0.0, 1.0);
        float swing = sin(t * 5.6 + aPhase);
        p.z += swing * 0.085 * w;
        p.x += sign(aPos.x + 0.0001) * cos(t * 5.6 + aPhase) * 0.022 * w;
        p.y += max(0.0, swing) * 0.035 * w;
    } else if (aPart > 1.5 && aPart < 2.5) {
        // Claws pinch.
        float pinch = sin(t * 3.4 + aPhase);
        p.x += sign(aPos.x + 0.0001) * pinch * 0.035;
        p.z += pinch * 0.012;
    } else if (aPart > 2.5 && aPart < 3.5) {
        // Antennae: aPhase carries 0 at the root and 1 at the tip.
        float w = clamp(aPhase, 0.0, 1.0);
        p.x += sin(t * 2.8 + aPos.y * 7.0 + aPos.x * 12.0) * 0.075 * w;
        p.z += cos(t * 2.3 + aPos.y * 5.0) * 0.055 * w;
    } else if (aPart > 3.5) {
        // Tail fan flick.
        p.y += sin(t * 6.0 + aPhase) * 0.012;
        p.z += cos(t * 7.0 + aPhase) * 0.010;
    }

    vec4 world = uModel * vec4(p, 1.0);
    vWorld = world.xyz;
    vNormal = normalize(uNormalMat * aNormal);
    vTint = aTint;
    vLocal = aPos;
    vPart = aPart;
    vFog = smoothstep(8.0, 24.0, length(world.xyz - uCamPos));
    gl_Position = uVp * world;
}
)GLSL";

static const char* kCritterFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vWorld;
in vec3 vNormal;
in vec3 vTint;
in vec3 vLocal;
in float vPart;
in float vFog;

uniform float uTime;
uniform float uNight;
uniform vec3 uCamPos;
uniform vec3 uLightDir;
uniform vec3 uFogColor;
uniform vec3 uTint;
uniform float uDepthFade;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
float caustic(vec2 p, float t) {
    vec2 q = p;
    float acc = 0.0;
    for (int i = 0; i < 3; ++i) {
        float fi = float(i);
        acc += sin(q.x * (1.7 + fi * 0.6) + t * (0.7 + fi * 0.21))
             * sin(q.y * (2.0 - fi * 0.25) - t * (0.55 + fi * 0.17) + fi * 1.7);
        q = q * 1.85 + vec2(3.1, 7.7);
    }
    float v = acc * 0.33 + 0.5;
    float ridge = 1.0 - abs(v * 2.0 - 1.0);
    return pow(clamp(ridge, 0.0, 1.0), 5.0);
}

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}
float vnoise3(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i);
    float n100 = hash31(i + vec3(1.0, 0.0, 0.0));
    float n010 = hash31(i + vec3(0.0, 1.0, 0.0));
    float n110 = hash31(i + vec3(1.0, 1.0, 0.0));
    float n001 = hash31(i + vec3(0.0, 0.0, 1.0));
    float n101 = hash31(i + vec3(1.0, 0.0, 1.0));
    float n011 = hash31(i + vec3(0.0, 1.0, 1.0));
    float n111 = hash31(i + vec3(1.0, 1.0, 1.0));
    return mix(mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
               mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y), f.z);
}

void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) {
        N = -N;
    }
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);

    vec3 base = vTint * uTint;
    float shell = vPart < 0.5 ? 1.0 : 0.0;

    // The carapace gets 3D granular relief. Sampling 3D noise avoids the
    // xz-projected grid that made earlier attempts look woven: the pattern is
    // attached to the shell in all three axes and stays stable as it walks.
    vec3 q = vLocal * 13.0;
    float n0 = vnoise3(q);
    if (shell > 0.5) {
        float e = 0.18;
        vec3 g = vec3(vnoise3(q + vec3(e, 0.0, 0.0)) - vnoise3(q - vec3(e, 0.0, 0.0)),
                      vnoise3(q + vec3(0.0, e, 0.0)) - vnoise3(q - vec3(0.0, e, 0.0)),
                      vnoise3(q + vec3(0.0, 0.0, e)) - vnoise3(q - vec3(0.0, 0.0, e)));
        N = normalize(N - g * 2.6);

        base *= 0.80 + 0.38 * n0;
        base *= 0.90 + 0.20 * vnoise3(vLocal * 27.0 + 3.7);
        float speck = smoothstep(0.70, 0.94, vnoise3(vLocal * 42.0 + 11.0));
        base = mix(base, base * 0.55, speck * 0.50);
        base *= mix(0.84, 1.05, smoothstep(-0.10, 0.30, vLocal.y));
    } else {
        base *= 0.92 + 0.16 * vnoise3(vLocal * 20.0);
    }

    float ndl = max(dot(N, L), 0.0);
    vec3 col = base * (0.35 + 0.82 * (ndl * 0.7 + 0.3));

    vec3 H = normalize(L + V);
    float gloss = shell > 0.5 ? 18.0 : 34.0;
    float specAmt = shell > 0.5 ? 0.55 : 1.0;
    col += vec3(1.0, 0.95, 0.86) * pow(max(dot(N, H), 0.0), gloss)
         * (0.10 + 0.20 * (1.0 - uNight)) * specAmt;

    float fres = pow(1.0 - max(dot(N, V), 0.0), 3.0);
    col += base * fres * (0.12 + 0.32 * uNight);

    // A single, very broad drift of light. The full three-octave caustic net
    // belongs on the sand; sampled across a 1-unit shell it lands as a woven
    // diamond grid, so critters only take the slow swell of the light.
    float patches = 0.5 + 0.5 * sin(vWorld.x * 0.62 + uTime * 0.30)
                              * sin(vWorld.z * 0.71 - uTime * 0.24 + 1.3);
    col += vec3(0.46, 0.88, 0.76) * (patches * patches) * 0.16
         * clamp(N.y, 0.0, 1.0) * (1.0 - uNight * 0.6);

    col *= mix(1.0, 0.58, uNight * 0.42);
    // Water depth: distant sand is dimmer, cooler and hazier than the foreground.
    col *= 1.0 - uDepthFade * 0.30;
    col = mix(col, uFogColor, clamp(vFog * 0.90 + uDepthFade, 0.0, 0.90));
    outColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Bubbles (instanced camera-facing quads)
// ---------------------------------------------------------------------------
static const char* kBubbleVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec2 aCorner;

uniform mat4 uVp;
uniform vec3 uCamPos;
uniform float uTime;
uniform float uNight;

out vec2 vCorner;
out float vAlpha;
out vec3 vColor;
out float vScreenRadius;

float hash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract(p);
}

void main() {
    float id = float(gl_InstanceID);
    float h0 = hash11(id * 1.73 + 0.31);
    float h1 = hash11(id * 3.17 + 1.17);
    float h2 = hash11(id * 5.71 + 2.91);
    float h3 = hash11(id * 7.13 + 4.23);

    float speed = 0.55 + h0 * 0.9;
    float cycle = 10.5;
    float rise = mod(uTime * speed + h1 * cycle, cycle);
    float y = -3.45 + rise;
    float x = (h2 - 0.5) * 11.5 + sin(uTime * 0.8 + id * 2.3) * 0.22;
    float z = (h3 - 0.5) * 7.0 + 0.4;
    float size = (0.035 + h0 * 0.075) * (0.8 + rise * 0.06);

    vec3 center = vec3(x, y, z);
    vec3 toCam = normalize(uCamPos - center);
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), toCam));
    vec3 up = normalize(cross(toCam, right));
    vec3 world = center + (right * aCorner.x + up * aCorner.y) * size;

    vCorner = aCorner;
    float fade = smoothstep(0.0, 0.7, rise) * (1.0 - smoothstep(8.3, 10.3, rise));
    vAlpha = fade * (0.42 + 0.25 * (1.0 - uNight));
    vColor = mix(vec3(0.55, 0.92, 1.0), vec3(0.18, 0.55, 0.85), rise / cycle);

    // Projected radius in screen UV units, used by the lens pass to scale the
    // refraction offset to the bubble's on-screen size.
    vec4 c0 = uVp * vec4(center, 1.0);
    vec4 c1 = uVp * vec4(center + right * size, 1.0);
    vScreenRadius = length(c1.xy / c1.w - c0.xy / c0.w) * 0.5;

    gl_Position = uVp * vec4(world, 1.0);
}
)GLSL";

static const char* kBubbleFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vCorner;
in float vAlpha;
in vec3 vColor;
in float vScreenRadius;
uniform sampler2D uScene;
uniform vec2 uResolution;
out vec4 outColor;

void main() {
    float r = length(vCorner);

    // Refraction: the bubble acts like a fisheye, bending the background
    // outward toward the rim. The resolved scene from the previous frame is
    // sampled because the current one is still being drawn into; the camera
    // never moves, so the stale image is spatially correct.
    vec2 suv = gl_FragCoord.xy / uResolution;
    vec2 dir = r > 1e-4 ? vCorner / r : vec2(0.0);
    vec2 off = dir * (r * r) * vScreenRadius * 0.90;
    vec3 bg = texture(uScene, clamp(suv + off, vec2(0.0), vec2(1.0))).rgb;
    // The rim gathers light from the steepest part of the lens, so it sits a
    // touch darker than the centre before the highlight lands.
    float edge = 1.0 - 0.40 * smoothstep(0.55, 1.0, r);
    float lens = (1.0 - smoothstep(0.90, 1.0, r)) * clamp(vAlpha * 1.7, 0.0, 0.95);

    // Highlight, premultiplied: a normal-blend lens plus an additive rim in a
    // single pass (GL_ONE / GL_ONE_MINUS_SRC_ALPHA).
    float rim = (1.0 - smoothstep(0.86, 0.98, r)) * smoothstep(0.55, 0.90, r);
    float fill = (1.0 - smoothstep(0.0, 0.90, r)) * 0.05;
    float spec = 1.0 - smoothstep(0.0, 0.32, length(vCorner - vec2(-0.34, 0.36)));
    vec3 hi = vColor * (rim * 0.95 + fill + spec * 1.1) * vAlpha;

    outColor = vec4(bg * edge * 1.15 * lens + hi, lens);
}
)GLSL";

// ---------------------------------------------------------------------------
// Particles (plankton + food pellets), additive point sprites
// ---------------------------------------------------------------------------
static const char* kParticleVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in float aSize;
layout(location = 2) in vec3 aColor;

uniform mat4 uVp;
uniform float uPointScale;

out vec3 vColor;

void main() {
    vec4 clip = uVp * vec4(aPos, 1.0);
    gl_Position = clip;
    gl_PointSize = clamp(aSize * uPointScale / max(clip.w, 0.1), 1.0, 64.0);
    vColor = aColor;
}
)GLSL";

static const char* kParticleFS = R"GLSL(#version 300 es
precision highp float;

in vec3 vColor;
out vec4 outColor;

void main() {
    vec2 c = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(c, c);
    if (r2 > 1.0) {
        discard;
    }
    float a = pow(1.0 - r2, 2.6);
    outColor = vec4(vColor * a, a);
}
)GLSL";

// ---------------------------------------------------------------------------
// Contact shadows: a soft elliptical blob projected onto the sand. The quad is
// multiplied into the framebuffer (GL_ZERO / GL_ONE_MINUS_SRC_ALPHA) so only
// its alpha matters.
// ---------------------------------------------------------------------------
static const char* kShadowVS = R"GLSL(#version 300 es
precision highp float;

layout(location = 0) in vec2 aPos;
uniform mat4 uVp;
uniform mat4 uModel;
out vec2 vLocal;

void main() {
    vLocal = aPos;
    vec3 world = (uModel * vec4(aPos.x, 0.0, aPos.y, 1.0)).xyz;
    gl_Position = uVp * vec4(world, 1.0);
}
)GLSL";

static const char* kShadowFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vLocal;
uniform float uStrength;
out vec4 outColor;

void main() {
    float r = length(vLocal);
    // Broad soft core with a long feathered edge so the blob melts into sand.
    float falloff = 1.0 - smoothstep(0.42, 1.0, r);
    falloff = falloff * falloff;
    float alpha = falloff * clamp(uStrength, 0.0, 0.85);
    outColor = vec4(0.0, 0.0, 0.0, alpha);
}
)GLSL";

// Depth-only pass used by the directional shadow map. The caller writes no
// colour (glColorMask), so the fragment stage has nothing to do.
static const char* kDepthFS = R"GLSL(#version 300 es
precision mediump float;
void main() {}
)GLSL";

// ---------------------------------------------------------------------------
// Post processing
// ---------------------------------------------------------------------------
static const char* kFullscreenVS = R"GLSL(#version 300 es
precision highp float;
out vec2 vUv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

static const char* kBrightFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uTexel;
uniform float uThreshold;
out vec4 outColor;

void main() {
    // Center-aligned 2x2 box so the four bilinear taps exactly cover the
    // footprint of one source texel without shifting the image.
    vec2 o = uTexel * 0.5;
    vec3 c = texture(uTex, vUv + vec2(-o.x, -o.y)).rgb;
    c += texture(uTex, vUv + vec2(o.x, -o.y)).rgb;
    c += texture(uTex, vUv + vec2(-o.x, o.y)).rgb;
    c += texture(uTex, vUv + vec2(o.x, o.y)).rgb;
    c *= 0.25;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    // Soft knee: a hard cut-off makes caustic ridges pop as they cross the
    // threshold, so highlights are eased in with a quadratic ramp.
    float knee = max(uThreshold * 0.55, 1e-3);
    float soft = clamp(lum - uThreshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    float contrib = max(soft, lum - uThreshold) / max(lum, 1e-4);
    outColor = vec4(c * contrib, 1.0);
}
)GLSL";

static const char* kDownsampleFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uTexel;
out vec4 outColor;

void main() {
    vec2 o = uTexel * 0.5;
    vec3 c = texture(uTex, vUv + vec2(-o.x, -o.y)).rgb;
    c += texture(uTex, vUv + vec2(o.x, -o.y)).rgb;
    c += texture(uTex, vUv + vec2(-o.x, o.y)).rgb;
    c += texture(uTex, vUv + vec2(o.x, o.y)).rgb;
    outColor = vec4(c * 0.25, 1.0);
}
)GLSL";

static const char* kBlurFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uDirection;
out vec4 outColor;

void main() {
    vec3 c = texture(uTex, vUv).rgb * 0.227027;
    c += (texture(uTex, vUv + uDirection * 1.384615).rgb + texture(uTex, vUv - uDirection * 1.384615).rgb) * 0.316216;
    c += (texture(uTex, vUv + uDirection * 3.230769).rgb + texture(uTex, vUv - uDirection * 3.230769).rgb) * 0.070270;
    outColor = vec4(c, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Screen-space ambient occlusion, rendered at half resolution from the scene
// depth. View-space positions and normals are rebuilt from depth alone, so the
// pass needs no geometry buffer.
// ---------------------------------------------------------------------------
// Screen-space ambient occlusion, rendered at quarter resolution from the scene
// depth. Instead of orienting a hemisphere (which needs a normal and misbehaves
// on surfaces seen edge-on), each pixel extrapolates its local surface plane
// from the depth gradient and counts how much nearby geometry sits in front of
// that plane. Flat sand therefore reports no occlusion no matter how oblique it
// is, while rock bases, coral forks and the anemone get real contact darkening.
// ---------------------------------------------------------------------------
static const char* kSSAOFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform sampler2D uDepth;
uniform vec2 uTexel;
uniform vec4 uProj;       // tan(fovY/2), aspect, near, far
uniform float uRadius;    // tap radius in AO texels
uniform float uRange;     // world-space reach of one tap
uniform float uThickness; // depth difference that counts as fully occluding
uniform float uStrength;
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float linearize(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * uProj.z * uProj.w) / (uProj.w + uProj.z - z * (uProj.w - uProj.z));
}

void main() {
    float d0 = texture(uDepth, vUv).r;
    if (d0 >= 0.99999) {
        outColor = vec4(1.0);
        return;
    }
    float lin = linearize(d0);

    // Slopes: on each axis take the neighbour whose depth is closest to the
    // centre, so a silhouette or the open water on one side cannot tilt the
    // extrapolated plane.
    vec2 ex = vec2(uTexel.x, 0.0);
    vec2 ey = vec2(0.0, uTexel.y);
    float lL = linearize(texture(uDepth, vUv - ex).r);
    float lR = linearize(texture(uDepth, vUv + ex).r);
    float lD = linearize(texture(uDepth, vUv - ey).r);
    float lU = linearize(texture(uDepth, vUv + ey).r);
    float gx = abs(lR - lin) <= abs(lin - lL) ? lR - lin : lin - lL;
    float gy = abs(lU - lin) <= abs(lin - lD) ? lU - lin : lin - lD;
    gx = clamp(gx, -0.30, 0.30);
    gy = clamp(gy, -0.30, 0.30);

    float ang = hash21(gl_FragCoord.xy) * 6.2831853;
    float occ = 0.0;
    for (int i = 0; i < 8; ++i) {
        float fi = (float(i) + 1.0) / 8.0;
        float r = sqrt(fi) * uRadius;
        float a = ang + fi * 17.0;
        vec2 o = vec2(cos(a), sin(a)) * r;
        vec2 suv = vUv + o * uTexel;
        if (suv.x <= 0.0 || suv.x >= 1.0 || suv.y <= 0.0 || suv.y >= 1.0) {
            continue;
        }
        float sLin = linearize(texture(uDepth, suv).r);
        float expected = lin + gx * o.x + gy * o.y;
        // Positive when the surface at this tap sits in front of the local
        // plane, i.e. it is something standing up out of the floor.
        float front = expected - sLin;
        // Reject taps that leave the neighbourhood: distant geometry must not
        // darken a surface it is not actually touching.
        front *= clamp(1.0 - abs(sLin - lin) / uRange, 0.0, 1.0);
        occ += smoothstep(0.02, uThickness, front);
    }

    float ao = 1.0 - (occ / 8.0) * uStrength;
    ao = mix(1.0, ao, 1.0 - smoothstep(16.0, 28.0, lin) * 0.9);
    // The alpha channel carries the linear depth of this AO texel so the
    // composite can do its depth-aware upsample without re-fetching the
    // full-resolution depth texture four more times.
    outColor = vec4(vec3(clamp(ao, 0.0, 1.0)), clamp(lin / 70.0, 0.0, 1.0));
}
)GLSL";

// ---------------------------------------------------------------------------
// Screen-space light shafts. A quarter-resolution pass evaluates a world-space
// beam field that is constant along the light direction, so the columns
// converge toward the sun's vanishing point instead of sitting flat on the
// screen. The resolved depth distinguishes open water (depth still at 1) from
// geometry, which gives free occlusion: fish, rock and critter silhouettes cut
// the shafts, and the near stage stays clean because only distant pixels are
// allowed to carry the effect.
// ---------------------------------------------------------------------------
static const char* kShaftFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;
uniform vec3 uCamPos;
uniform vec4 uProj;       // tan(fovY/2), aspect, near, far
uniform vec3 uLightDir;
uniform float uFogBaseY;
uniform float uTime;
uniform float uNight;
out vec4 outColor;

float linearize(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * uProj.z * uProj.w) / (uProj.w + uProj.z - z * (uProj.w - uProj.z));
}

void main() {
    float d = texture(uDepth, vUv).r;
    float dist = linearize(d);
    vec4 clip = vec4(vUv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec4 homog = uInvViewProj * clip;
    vec3 world = homog.xyz / max(homog.w, 1e-4);
    vec3 dir = world - uCamPos;
    float len = length(dir);
    dir = len > 1e-4 ? dir / len : vec3(0.0, 0.0, -1.0);

    // Sample the beam field at a fixed mid-water distance along the view ray,
    // so open-water pixels do not stretch the pattern out to the far plane.
    float sampleDist = min(dist, 26.0);
    vec3 pos = uCamPos + dir * sampleDist;

    // Coverage must be continuous in distance. A binary open-water test drops
    // the columns by a fixed amount exactly at the sand's silhouette, and the
    // capped far-surface term then adds a second, flat step where it ends, so
    // the lower part of each column shows two horizontal cuts. Instead:
    //  - `geo` only dims the shafts behind geometry that is close enough to
    //    stand inside the beam (fishes, plants, rocks), fading out with distance
    //    so distant reef and sand join the water without a seam;
    //  - `nearFade` keeps the very front of the frame clean;
    //  - `bedFade` thins the columns as the sampled point reaches the sand.
    float openWater = smoothstep(0.9990, 0.99995, d);
    float nearGeometry = (1.0 - openWater) * (1.0 - smoothstep(16.0, 30.0, dist));
    float occl = mix(1.0, 0.30, nearGeometry);
    float nearFade = smoothstep(0.5, 5.0, sampleDist);
    float bedFade = smoothstep(uFogBaseY - 0.40, uFogBaseY + 3.20, pos.y);
    float mask = occl * nearFade * bedFade;

    // A point is inside a shaft when (x,z) offset by height along the light
    // direction is constant, i.e. the column of water the sun shines through.
    vec3 L = normalize(uLightDir);
    float slopeU = L.x / max(L.y, 0.25);
    float slopeV = L.z / max(L.y, 0.25);
    float wu = pos.x - pos.y * slopeU;
    float wv = pos.z - pos.y * slopeV;

    float a = 0.5 + 0.5 * sin(wu * 0.93 + wv * 0.26 + uTime * 0.045);
    float b = 0.5 + 0.5 * sin(wu * 0.44 - wv * 0.68 - uTime * 0.033 + 1.9);
    float c = 0.5 + 0.5 * sin(wu * 1.96 - wv * 1.29 + uTime * 0.071 + 4.1);
    float beam = pow(a, 3.2) * pow(b, 2.4) * (0.48 + 0.52 * c);
    // Slow modulation down the length of a column so it brightens and fades
    // instead of reading as an even stripe.
    beam *= 0.72 + 0.28 * sin(pos.y * 0.42 - uTime * 0.11 + wu * 0.17);

    // Columns are dense near the surface and spread out toward the sand.
    float heightFade = 0.42 + 0.58 * smoothstep(uFogBaseY - 0.5, uFogBaseY + 6.5, pos.y);

    vec3 tint = mix(vec3(0.62, 0.94, 0.86), vec3(0.34, 0.60, 0.78), uNight);
    outColor = vec4(tint * beam * mask * heightFade, 1.0);
}
)GLSL";

static const char* kCompositeFS = R"GLSL(#version 300 es
precision highp float;

in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloom0;
uniform sampler2D uBloom1;
uniform sampler2D uBloom2;
uniform sampler2D uBloom3;
uniform vec2 uResolution;
uniform float uTime;
uniform float uNight;
uniform float uBloomStrength;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;
uniform vec3 uCamPos;
uniform vec3 uFogTint;
uniform float uFogDensity;
uniform float uFogBaseY;
uniform float uFogHeight;
uniform float uFogAmount;
uniform sampler2D uAo;
uniform vec2 uAoSize;
uniform float uAoStrength;
uniform sampler2D uShaft;
uniform float uShaftStrength;
uniform vec4 uProj;      // tan(fovY/2), aspect, near, far
out vec4 outColor;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float linearize(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * uProj.z * uProj.w) / (uProj.w + uProj.z - z * (uProj.w - uProj.z));
}

// Optical depth of an exponential height fog, integrated analytically along
// the camera-to-fragment ray. Density falls off above uFogBaseY with a scale
// height uFogHeight, so the layer pools over the sand and thins toward the
// surface instead of tinting the whole frame uniformly.
float heightFog(vec3 world) {
    vec3 ray = world - uCamPos;
    float dist = length(ray);
    vec3 dir = dist > 1e-4 ? ray / dist : vec3(0.0, 0.0, -1.0);
    // Water with no geometry behind it has depth 1 and reconstructs on the far
    // plane; pull it back so the open water does not saturate to flat fog.
    dist = min(dist, 30.0);
    // Skip the first few metres so the near sand and the crab stay crisp.
    float ramp = smoothstep(8.0, 20.0, dist);
    ray = dir * dist;

    float rhoCam = exp(-max(uCamPos.y - uFogBaseY, 0.0) / uFogHeight);
    float dy = ray.y;
    float od;
    if (abs(dy) > 0.08) {
        od = uFogDensity * dist * rhoCam
           * (1.0 - exp(-dy / uFogHeight)) * (uFogHeight / dy);
    } else {
        od = uFogDensity * dist * rhoCam;
    }
    return (1.0 - exp(-max(od, 0.0))) * ramp;
}

void main() {
    vec2 centered = vUv - 0.5;
    float aspect = uResolution.x / max(uResolution.y, 1.0);
    float rad = length(centered * vec2(aspect, 1.0));

    // Slow liquid-lens sway: two low-frequency waves whose amplitude grows
    // toward the edges of the frame, only a few tenths of a pixel at centre.
    float w1 = sin(vUv.y * 9.0 + uTime * 0.53)
             + 0.60 * sin(vUv.x * 13.0 - uTime * 0.37 + 1.7);
    float w2 = sin(vUv.x * 8.0 - uTime * 0.47 + 2.3)
             + 0.60 * sin(vUv.y * 12.0 + uTime * 0.31);
    vec2 wobble = vec2(w1, w2) * (0.00045 + 0.00085 * smoothstep(0.15, 1.0, rad));

    // Faint barrel curvature so the frame feels like it is behind glass.
    vec2 lens = vUv + centered * rad * rad * 0.020;
    vec2 sampleUv = lens + wobble;

    // Edge-only lateral chromatic aberration: the R and B channels drift
    // slightly outward from the optical centre, leaving the middle untouched.
    vec2 frame = sampleUv - 0.5;
    float edge = smoothstep(0.20, 0.85, length(frame * vec2(aspect * 0.60, 1.0)));
    vec2 fringe = frame * edge * 0.0026;
    float r = texture(uScene, sampleUv + fringe).r;
    float g = texture(uScene, sampleUv).g;
    float b = texture(uScene, sampleUv - fringe).b;

    // Rebuild the world-space hit for this pixel from the resolved depth, then
    // blend in the height fog before bloom so the glow is hazed as well.
    float sceneDepth = texture(uDepth, clamp(sampleUv, vec2(0.0), vec2(1.0))).r;
    vec4 clip = vec4(sampleUv * 2.0 - 1.0, sceneDepth * 2.0 - 1.0, 1.0);
    vec4 homog = uInvViewProj * clip;
    vec3 world = homog.xyz / max(homog.w, 1e-4);
    float fogAmt = clamp(heightFog(world) * uFogAmount, 0.0, 0.88);

    // Half-res AO, upsampled with a depth-weighted 4-tap filter so occlusion
    // does not bleed across silhouettes as a dark outline. The tap depths are
    // packed in the AO texture's alpha, so this costs four fetches, not eight.
    float linC = linearize(sceneDepth);
    float aoAcc = 0.0;
    float aoW = 0.0;
    for (int j = 0; j < 2; ++j) {
        for (int i = 0; i < 2; ++i) {
            vec2 auv = clamp(sampleUv + (vec2(float(i), float(j)) - 0.5) * uAoSize,
                             vec2(0.0), vec2(1.0));
            vec4 tap = texture(uAo, auv);
            float linS = tap.a * 70.0;
            float w = 1.0 / (0.10 + abs(linS - linC));
            aoAcc += tap.r * w;
            aoW += w;
        }
    }
    float ao = aoAcc / max(aoW, 1e-4);
    vec3 base = mix(vec3(r, g, b) * mix(1.0, ao, uAoStrength), uFogTint, fogAmt);

    // Four mip levels, weighted from tight to very wide. The wide terms carry
    // almost no local contrast, so they read as glow around the water rather
    // than as a halo around each object.
    vec3 bloom = texture(uBloom0, sampleUv).rgb * 0.42
               + texture(uBloom1, sampleUv).rgb * 0.29
               + texture(uBloom2, sampleUv).rgb * 0.19
               + texture(uBloom3, sampleUv).rgb * 0.10;
    vec3 col = base + bloom * uBloomStrength * (1.0 - 0.65 * fogAmt);

    // Quarter-res shafts, upsampled with a 4-tap blur across two scene pixels so
    // the coarse grid never shows as blocks. Added after the fog so the columns
    // read as light in front of the haze, but before the tone curve.
    vec2 stex = 0.5 / vec2(textureSize(uShaft, 0));
    vec3 shaft = 0.25 * (
          texture(uShaft, sampleUv + vec2(-stex.x, -stex.y)).rgb
        + texture(uShaft, sampleUv + vec2( stex.x, -stex.y)).rgb
        + texture(uShaft, sampleUv + vec2(-stex.x,  stex.y)).rgb
        + texture(uShaft, sampleUv + vec2( stex.x,  stex.y)).rgb);
    col += shaft * uShaftStrength;

    col *= 1.06;
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);

    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(col, col * vec3(0.86, 1.02, 1.10), (1.0 - smoothstep(0.0, 0.55, lum)) * 0.32);
    col = mix(col, col * vec3(1.06, 1.01, 0.93), smoothstep(0.55, 1.0, lum) * 0.22);
    col = mix(col, col * vec3(0.82, 0.94, 1.10), uNight * 0.35);

    vec2 q = vUv - 0.5;
    q.x *= uResolution.x / max(uResolution.y, 1.0) * 0.85;
    float vig = 1.0 - smoothstep(0.32, 1.0, length(q));
    col *= mix(0.60, 1.0, vig);

    float grain = hash21(vUv * uResolution + fract(uTime) * 713.0);
    col += (grain - 0.5) * 0.018;

    outColor = vec4(max(col, 0.0), 1.0);
}
)GLSL";

} // namespace aq
