// GLSL sources shared by desktop GL 3.3 and GLES 3.0 (the version header is prepended at build time).
#include "shaders.h"

namespace nl {
namespace shaders {

const char* kMainVS = R"GLSL(
in vec3 aPos;
in vec3 aNormal;
in vec2 aUV;
in vec4 aColor;
#ifdef SKINNED
in vec4 aBones;
in vec4 aWeights;
uniform mat4 uBones[32];
#endif
#ifdef INSTANCED
in vec4 aInst0;
in vec4 aInst1;
in vec4 aInst2;
in vec4 aInst3;
#endif
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform float uTime;
uniform vec2 uWind;          // strength, height where sway starts
uniform int uUVMode;         // 2 = grass blades (wave-driven bending)
uniform float uWindScale;    // weather: storms bend vegetation harder
out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
#ifdef MOTION
uniform mat4 uPrevModel;      // where this object was last frame
uniform mat4 uCurNoJitter, uPrevViewProj;
out vec4 vCurClip, vPrevClip;
#endif

void main() {
    vec4 p = vec4(aPos, 1.0);
    vec3 n = aNormal;
#ifdef SKINNED
    mat4 sk = uBones[int(aBones.x + 0.5)] * aWeights.x + uBones[int(aBones.y + 0.5)] * aWeights.y
            + uBones[int(aBones.z + 0.5)] * aWeights.z + uBones[int(aBones.w + 0.5)] * aWeights.w;
    p = sk * p;
    n = mat3(sk) * n;
#endif
    mat4 M = uModel;
#ifdef INSTANCED
    M = M * mat4(aInst0, aInst1, aInst2, aInst3);
#endif
    vec4 w = M * p;
    vColor = aColor;
#ifdef WIND
    vec3 origin = M[3].xyz;
    if (uUVMode == 2) {
        // grass: gusts roll across the field as travelling waves; blades bend quadratically with height
        vec2 wd = normalize(vec2(1.0, 0.35));
        float ph = dot(origin.xz, wd) * 0.16 - uTime * 1.7;
        float wave = 0.5 + 0.5 * sin(ph) * 0.7 + 0.5 * sin(ph * 0.37 + 1.7) * 0.3;
        float gust = wave * wave * wave;
        float flutter = sin(uTime * 5.3 + origin.x * 7.1 + origin.z * 3.3 + p.x * 9.0) * 0.12;
        float hgt = max(w.y - origin.y, 0.0);
        float b = (0.18 + gust * 0.95 + flutter) * uWind.x * uWindScale * hgt * hgt * 2.2;
        b = min(b, hgt * 0.8);
        w.xz += wd * b + vec2(-wd.y, wd.x) * flutter * uWind.x * hgt * 0.3;
        w.y -= b * b / (2.0 * max(hgt, 0.05));    // keep blade length roughly constant
        // bent blades show their lighter, glossier side
        vColor.rgb *= 1.0 + 0.28 * gust * clamp(hgt * 2.5, 0.0, 1.0);
    } else {
    float h = max(p.y - uWind.y, 0.0);
    float gust = sin(uTime * 0.7 + origin.x * 0.05) * 0.5 + 0.5;
    float s = (sin(uTime * 1.4 + origin.x * 0.3 + origin.z * 0.2) * (0.6 + 0.6 * gust)
             + sin(uTime * 3.7 + p.x * 2.0 + p.z) * 0.25) * uWind.x * uWindScale * h;
    w.x += s;
    w.z += s * 0.55;
    w.y -= abs(s) * 0.25;
    }
#endif
    vWorld = w.xyz;
    vNormal = mat3(M) * n;
    vUV = aUV;
    if (uUVMode == 4) {
        // garments over a body mapped to a skin atlas: tiling fabric coordinates around the body axis (bind pose)
        vUV = vec2((atan(aPos.z, aPos.x) / 6.2831853 + 0.5) * 3.0, aPos.y * 6.0);
    }
    gl_Position = uViewProj * w;
#ifdef MOTION
    vCurClip = uCurNoJitter * w;
    vPrevClip = uPrevViewProj * (uPrevModel * p);
#endif
}
)GLSL";

const char* kMotionObjFS = R"GLSL(
in vec4 vCurClip, vPrevClip;
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uAlbedo;
uniform vec2 uUVScale;
void main() {
#ifdef ALPHA_TEST
    if (texture(uAlbedo, vUV * uUVScale).a < 0.5) discard;
#endif
    vec2 cu = vCurClip.xy / vCurClip.w * 0.5 + 0.5, pu = vPrevClip.xy / vPrevClip.w * 0.5 + 0.5;
    fragColor = vec4(pu - cu, 0.0, 1.0);
}
)GLSL";

const char* kCommonFS = R"GLSL(
const float PI = 3.14159265;
uniform vec3 uCamPos;
uniform vec3 uSunDir;          // towards the sun
uniform vec3 uSunColor;
uniform float uAmbient;
uniform float uSkyLod;         // highest mip of the sky texture
uniform sampler2D uSky;
uniform sampler2DShadow uShadow;
uniform mat4 uShadowMats[3];
uniform vec3 uCascadeEnds;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uTime;
uniform float uWetness;
uniform float uPuddles;
uniform float uRain;
uniform int uLightCount;
uniform vec4 uLightPos[16];    // xyz, radius
uniform vec4 uLightDir[16];    // spot direction, cos(half angle) (0 = no beam)
uniform vec4 uLightCol[16];    // rgb radiance, w = downward cone (1) or omni (0)

vec2 equirect(vec3 d) {
    return vec2(atan(d.z, d.x) / (2.0 * PI) + 0.5, acos(clamp(d.y, -1.0, 1.0)) / PI);
}
vec3 skyColor(vec3 d, float lod) {
    // below the horizon the panorama shows ground: replace with a warm bounce colour
    vec3 s = textureLod(uSky, equirect(vec3(d.x, max(d.y, 0.02), d.z)), lod).rgb;
    float below = clamp(-d.y * 4.0, 0.0, 1.0);
    return mix(s, vec3(0.32, 0.29, 0.25) * (0.6 + 0.4 * uSunColor.g), below);
}

float shadowAt(vec3 wp, vec3 n, float viewDist) {
    int c = viewDist < uCascadeEnds.x ? 0 : (viewDist < uCascadeEnds.y ? 1 : 2);
    if (viewDist > uCascadeEnds.z) return 1.0;
    float bias = 0.0012 * float(c + 1);
    vec3 off = n * (0.03 + 0.06 * float(c));
    vec4 sp = uShadowMats[c] * vec4(wp + off, 1.0);
    vec3 s = sp.xyz / sp.w;
    s = s * 0.5 + 0.5;
    // atlas: three cascades side by side
    float texel = 1.0 / 2048.0;
    float sum = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            vec2 o = vec2(float(x), float(y)) * texel * 1.25;
            vec2 uv = vec2((clamp(s.x + o.x, 0.001, 0.999) + float(c)) / 3.0, s.y + o.y);
            sum += texture(uShadow, vec3(uv, s.z - bias));
        }
    float sh = sum / 9.0;
    // fade out the last cascade
    float fade = smoothstep(uCascadeEnds.z * 0.85, uCascadeEnds.z, viewDist);
    return mix(sh, 1.0, fade);
}

vec3 fresnelSchlick(float c, vec3 f0) { return f0 + (1.0 - f0) * pow(1.0 - c, 5.0); }
vec3 fresnelRough(float c, vec3 f0, float r) { return f0 + (max(vec3(1.0 - r), f0) - f0) * pow(1.0 - c, 5.0); }
float ggx(float nh, float a) { float a2 = a * a; float d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (PI * d * d + 1e-6); }
float smithG(float nv, float nl, float r) { float k = (r + 1.0) * (r + 1.0) / 8.0; return (nv / (nv * (1.0 - k) + k)) * (nl / (nl * (1.0 - k) + k)); }
vec2 envBRDF(float nv, float r) {
    // Karis' analytic fit of the split-sum BRDF
    vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 rr = r * c0 + c1;
    float a004 = min(rr.x * rr.x, exp2(-9.28 * nv)) * rr.x + rr.y;
    return vec2(-1.04, 1.04) * a004 + rr.zw;
}

vec3 applyFog(vec3 col, vec3 wp) {
    vec3 v = wp - uCamPos;
    float d = length(v);
    vec3 vd = v / max(d, 1e-3);
    // exponential height fog integrated along the view ray (thick in the streets, thin over the rooftops)
    const float k = 0.012;
    float h0 = max(uCamPos.y, 0.0), dh = wp.y - uCamPos.y;
    float integ = abs(dh) > 0.01 ? (exp(-k * h0) - exp(-k * max(wp.y, 0.0))) / (k * dh) : exp(-k * h0);
    float f = 1.0 - exp(-d * uFogDensity * max(integ, 0.0));
    // light scattered toward the eye: a tight forward lobe round the sun (Henyey-Greenstein g=0.76) and a broad haze
    float mu = dot(vd, uSunDir);
    float g = 0.76;
    float hg = (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * mu, 1.5) / 12.566;
    float sunUp = clamp(uSunDir.y * 4.0 + 0.2, 0.0, 1.0);
    vec3 fc = uFogColor + uSunColor * (hg * 0.55 + 0.04 * max(mu, 0.0)) * sunUp;
    return mix(col, fc, clamp(f, 0.0, 1.0));
})GLSL";

const char* kMainFS = R"GLSL(
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragInfo;    // octahedral normal, reflectivity, roughness (for SSR)

uniform sampler2D uAlbedo;
uniform sampler2D uNormalMap;
uniform sampler2D uRoughMap;
uniform sampler2D uEmissive;
uniform vec3 uTint;
uniform vec3 uTintB;
uniform vec4 uPaint;        // car paint colour (rgb) and metallic (a); a < 0 = keep the model's own colours
uniform float uPatch;
uniform int uRoad;            // 1: asphalt carriageway (band uv: u 0..1 across, v = along / width): lane wear, patches, cracks
uniform float uOpacity;      // < 1: see-through (window glass), drawn in the blended pass
uniform float uRoughness;
uniform float uMetallic;
uniform sampler2D uMetalMap;
uniform sampler2D uDetail;
uniform sampler2D uWrinkle;
uniform vec3 uWrinkleW;
uniform float uDetailScale;
uniform float uNormalScale;
uniform vec2 uUVScale;
uniform int uUVMode;          // 0 mesh uv, 1 world xz, 2 procedural grass blade
uniform int uShading;         // 0 standard, 1 skin, 2 foliage, 3 water, 4 hair, 5 eye, 6 cloth
uniform float uEmission;
uniform int uFringe;          // 1: second, blended pass of an alpha-tested material: only its soft edge (hair tips)
uniform float uSpecular;

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
// What a glossy car body mirrors in a city: sky above a band of building silhouettes (azimuthal skyline, lit by
// the sky), a bright horizon gap here and there, the street below. Cheap stand-in for a reflection probe; SSR adds
// the real neighbours on screen.
vec3 cityEnv(vec3 r, float lod) {
    vec3 s = skyColor(r, lod);
    vec2 az = normalize(r.xz + vec2(1e-4));
    float sky = dot(textureLod(uSky, equirect(vec3(0.0, 1.0, 0.0)), 6.0).rgb, vec3(0.3, 0.59, 0.11));
    float top = 0.06 + 0.32 * vnoise(az * 3.0 + 1.7) * step(0.3, vnoise(az * 9.0 + 4.2)) + 0.1 * vnoise(az * 21.0);
    float bld = smoothstep(top + 0.012, top - 0.012, r.y);
    float tone = vnoise(az * 13.0 + 8.3);
    vec3 wall = mix(vec3(0.16, 0.17, 0.19), vec3(0.42, 0.4, 0.37), tone) * sky * (0.55 + 0.45 * clamp(r.y * 6.0 + 0.5, 0.0, 1.0));
    float win = step(0.55, fract(r.y * 70.0)) * step(0.4, fract(atan(az.y, az.x) * 60.0));
    wall *= 1.0 - 0.35 * win * smoothstep(0.0, 0.05, r.y);
    vec3 street = vec3(0.075, 0.075, 0.08) * sky * (0.7 + 0.6 * smoothstep(-0.25, 0.0, r.y));
    vec3 c = mix(s, wall, bld);
    return mix(c, street, smoothstep(0.0, -0.03, r.y));
}

// printed / woven garment patterns over the body's fabric coordinates (u: 0..3 around, v: height*6); 0 = plain .. 1 = second colour
float clothPattern(vec2 f, float code) {
    int pat = int(code + 0.5);
    if (pat == 1) { float x = f.y * 5.0; float w = fwidth(x) + 1e-4; return smoothstep(0.5 - w, 0.5 + w, fract(x)); }      // breton stripes
    if (pat == 2) {                                                                                                     // gingham check
        vec2 x = f * vec2(4.0, 5.0); vec2 w = fwidth(x) + 1e-4;
        vec2 b = smoothstep(0.5 - w, 0.5 + w, fract(x));
        return (b.x + b.y) * 0.5;
    }
    if (pat == 3) {                                                                                                     // tropical print
        float a = smoothstep(0.6, 0.66, vnoise(f * 7.0));
        float b = smoothstep(0.64, 0.7, vnoise(f * 11.0 + 13.7));
        return clamp(a + b * 0.6, 0.0, 1.0);
    }
    if (pat == 4) { float x = f.x * 14.0; float w = fwidth(x) + 1e-4; float d = abs(fract(x) - 0.5); return 1.0 - smoothstep(0.07 - w, 0.07 + w, d); }   // pinstripe
    if (pat == 5) { return 0.5 * smoothstep(0.47, 0.53, vnoise(f * 3.0)) + 0.5 * smoothstep(0.5, 0.56, vnoise(f * 5.0 + 4.1)); }   // camo
    if (pat == 6) {                                                                                                     // polka dots
        vec2 x = f * vec2(5.0, 6.0); x.x += 0.5 * mod(floor(x.y), 2.0);
        float d = length(fract(x) - 0.5); float w = fwidth(d) + 1e-4;
        return 1.0 - smoothstep(0.17 - w, 0.17 + w, d);
    }
    if (pat == 7) {                                                                                                     // tartan
        vec2 x = f * vec2(4.5, 5.4); vec2 w = fwidth(x) + 1e-4;
        vec2 wide = smoothstep(0.32 - w, 0.32 + w, abs(fract(x) - 0.5));
        vec2 thin = 1.0 - smoothstep(0.025 - w, 0.025 + w, abs(fract(x * 1.0 + 0.25) - 0.5));
        return clamp(0.45 * (wide.x + wide.y) + 0.5 * max(thin.x, thin.y), 0.0, 1.0);
    }
    if (pat == 8) {                                                                                                     // small florals
        vec2 x = f * vec2(6.0, 7.0); vec2 id = floor(x);
        if (hash(id) > 0.65) return 0.0;
        vec2 q = fract(x) - 0.5 + (vec2(hash(id + 3.1), hash(id + 7.7)) - 0.5) * 0.3;
        float a = atan(q.y, q.x) + hash(id) * 6.28, r = length(q);
        float petal = 0.2 + 0.08 * cos(5.0 * a);
        float w = fwidth(r) + 1e-4;
        return (1.0 - smoothstep(petal - w, petal + w, r)) * (smoothstep(0.045 - w, 0.045 + w, r));
    }
    if (pat == 9) {                                                                                                     // sports chest band with piping
        float y = f.y; float w = fwidth(y) + 1e-4;
        float band = smoothstep(4.05 - w, 4.05 + w, y) * (1.0 - smoothstep(4.45 - w, 4.45 + w, y));
        float pipe = 1.0 - smoothstep(0.02 - w, 0.02 + w, abs(y - 3.95));
        return max(band, pipe);
    }
    if (pat == 10) {                                                                                                    // tie-dye swirl
        float s = sin(f.y * 7.0 + vnoise(f * 2.2) * 9.0 + f.x * 2.0);
        return smoothstep(-0.35, 0.35, s);
    }
    return 0.0;
}

// cotangent frame from screen-space derivatives (no tangent attribute needed)
vec3 perturb(vec3 n, vec3 p, vec2 uv, vec3 tn) {
    vec3 dp1 = dFdx(p), dp2 = dFdy(p);
    vec2 du1 = dFdx(uv), du2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, n), dp1perp = cross(n, dp1);
    vec3 T = dp2perp * du1.x + dp1perp * du2.x;
    vec3 B = dp2perp * du1.y + dp1perp * du2.y;
    float invmax = inversesqrt(max(dot(T, T), dot(B, B)) + 1e-12);
    return normalize(mat3(T * invmax, B * invmax, n) * tn);
}

// Interior mapping: a ray from the window plane into a box room (x along the wall, y up, z into the building, depth
// dim.z); returns the lit surface it reaches: back wall, side walls, carpet / wood floor, ceiling with a light panel,
// a desk or sofa silhouette and sometimes a person; rooms differ by seed (colours, which are lit at night).
vec3 roomColor(vec3 p0, vec3 rd, vec3 dim, float seed, vec3 dayL, float night) {
    // a component that is exactly -1e-5 would divide by zero (inf -> NaN, black speckles in lit rooms): push every
    // component away from zero on its own side
    vec3 rsg = vec3(rd.x >= 0.0 ? 1.0 : -1.0, rd.y >= 0.0 ? 1.0 : -1.0, rd.z >= 0.0 ? 1.0 : -1.0);
    rd = rd + rsg * 1e-4;
    vec3 inv = 1.0 / rd;
    float tx = rd.x > 0.0 ? (dim.x - p0.x) * inv.x : -p0.x * inv.x;
    float ty = rd.y > 0.0 ? (dim.y - p0.y) * inv.y : -p0.y * inv.y;
    float tz = (-dim.z - p0.z) * inv.z;
    float t = max(min(min(tx, ty), tz), 0.0);
    vec3 hp = p0 + rd * t;
    float h1 = hash(vec2(seed, 1.7)), h2 = hash(vec2(seed, 5.3)), h3 = hash(vec2(seed, 9.1));
    vec3 wall = mix(vec3(0.78, 0.74, 0.66), mix(vec3(0.62, 0.68, 0.72), vec3(0.72, 0.6, 0.5), h2), h1 * 0.7);
    vec3 c;
    float face;   // 0 back, 1 side, 2 floor, 3 ceiling
    if (t == tz) { c = wall; face = 0.0; }
    else if (t == tx) { c = wall * 0.82; face = 1.0; }
    else if (rd.y < 0.0) {
        face = 2.0;
        float plank = hash(vec2(floor(hp.x * 5.0), floor(hp.z * 0.8 + hp.x * 5.0) + seed));
        vec3 wood = vec3(0.42, 0.27, 0.15) * (0.75 + 0.4 * plank);
        vec3 carpet = mix(vec3(0.3, 0.3, 0.32), vec3(0.35, 0.28, 0.22), h3);
        c = h2 > 0.5 ? wood : carpet;
    } else {
        face = 3.0;
        c = vec3(0.86);
        vec2 q = abs(vec2(hp.x - dim.x * 0.5, hp.z + dim.z * 0.5));
        if (q.x < 0.6 && q.y < 0.3) c = vec3(1.0) * (1.0 + night * 6.0);   // light panel
    }
    // furniture plane part way in: desk / sofa / shelf silhouettes, the odd person standing
    float zf = -dim.z * (0.35 + 0.3 * h3);
    float tf = (zf - p0.z) * inv.z;
    if (tf > 0.0 && tf < t) {
        vec3 fp = p0 + rd * tf;
        float x0 = dim.x * (0.1 + 0.3 * h1), x1 = x0 + dim.x * (0.35 + 0.3 * h2);
        float top = 0.75 + 0.35 * h3;
        if (fp.x > x0 && fp.x < x1 && fp.y < top) { c = mix(vec3(0.16, 0.12, 0.1), vec3(0.32, 0.3, 0.28), h1) * (0.7 + 0.3 * fp.y / top); face = 1.0; t = tf; }
        float px = dim.x * (0.2 + 0.6 * fract(h1 * 7.0));
        if (h2 > 0.72 && abs(fp.x - px) < 0.2 - max(fp.y - 1.45, 0.0) * 0.6 && fp.y < 1.75) { c = vec3(0.2, 0.17, 0.16); t = tf; }
    }
    // light: daylight from the window falling off with depth; lit rooms at night (warm, some cool / TV blue)
    float depthK = clamp(-hp.z / dim.z, 0.0, 1.0);
    vec3 L = dayL * mix(1.0, 0.35, depthK) * (face == 3.0 ? 0.6 : 1.0);
    float lit = step(h1 * 0.6 + h3 * 0.4, 0.42);
    vec3 lamp = mix(vec3(1.0, 0.72, 0.42), vec3(0.85, 0.9, 1.0), step(0.7, h2)) * (face == 2.0 ? 1.2 : 0.9);
    if (h3 > 0.9) lamp = vec3(0.35, 0.45, 1.0) * (0.7 + 0.3 * sin(uTime * 7.0 + seed));   // a TV flicker
    L += lamp * lit * night * 2.2 * mix(1.0, 0.6, depthK);
    return c * L;
}

void main() {
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing && uShading != 4) n = -n;   // hair cards keep the scalp-outward normal on both sides
    vec2 uv = vUV * uUVScale;
    float noiseT = 0.0;
    vec4 base;
    vec3 tn;
    float rough;
    if (uUVMode == 1) {
        // ground: two scales blended to hide tiling + low-frequency tint variation
        vec2 w1 = vWorld.xz * uUVScale.x;
        vec2 w2 = vWorld.xz * uUVScale.x * 0.27 + vec2(0.37, 0.71);
        noiseT = vnoise(vWorld.xz * 0.04) * 0.55 + vnoise(vWorld.xz * 0.15) * 0.3 + vnoise(vWorld.xz * 0.6) * 0.15;
        base = mix(texture(uAlbedo, w1), texture(uAlbedo, w2), 0.35 + 0.3 * noiseT);
        tn = mix(texture(uNormalMap, w1).xyz, texture(uNormalMap, w2).xyz, 0.3) * 2.0 - 1.0;
        rough = texture(uRoughMap, w1).r;
        uv = w1;
    } else if (uUVMode == 2) {
        // grass blades: uv.x random per blade, uv.y height along the blade
        float patchN = vnoise(vWorld.xz * 0.11) * 0.65 + vnoise(vWorld.xz * 0.45) * 0.35;
        float dry = smoothstep(0.5 - uPatch * 0.3, 0.5 + uPatch * 0.3, patchN) * 0.8 + step(0.93, vUV.x) * 0.6;
        vec3 g = mix(uTint, uTintB, clamp(dry, 0.0, 1.0)) * (0.78 + 0.44 * vUV.x);
        // tips are thinner and catch more light; roots are darker and more saturated
        g = mix(g * vec3(0.8, 0.9, 0.7), g * vec3(1.25, 1.2, 0.85), min(vUV.y, 1.0) * min(vUV.y, 1.0));
        if (vUV.y > 3.2) g = vec3(0.9, 0.62, 0.08);                      // flower centre
        else if (vUV.y > 1.9) {
            int k = int(vUV.y - 1.9);                                     // petal colour
            g = k == 0 ? vec3(0.95, 0.93, 0.85) : (k == 1 ? vec3(0.95, 0.72, 0.08) : vec3(0.45, 0.28, 0.7));
        } else if (vUV.y > 1.05) g = mix(vec3(0.62, 0.52, 0.3), vec3(0.45, 0.4, 0.22), vUV.x);   // seed heads
        base = vec4(g, 1.0);
        tn = vec3(0.0, 0.0, 1.0);
        rough = 1.0;
    } else if (uUVMode == 5) {
        // hair shell layer (height in vColor.a): strands that are long enough reach this layer; combed back / down
        // with height, thinning toward the tips
        float h = vColor.a;
        vec2 su = vUV * uUVScale + vec2(0.0, h * 0.06);
        float len = texture(uAlbedo, su).r;
        float keep = len - h;
        base = vec4(vec3(0.62 + 0.38 * h) * (0.85 + 0.3 * fract(len * 37.0)), keep > 0.0 ? 1.0 : 0.0);
        if (h < 0.08) base.a = 1.0;                      // the first layer is a solid under-coat
        tn = vec3(0.0, 0.0, 1.0);
        rough = 1.0;
    } else {
        base = texture(uAlbedo, uv);
        tn = texture(uNormalMap, uv).xyz * 2.0 - 1.0;
        rough = texture(uRoughMap, uv).r;
    }
#ifdef ALPHA_TEST
    if (uFringe == 1) { if (base.a >= 0.5 || base.a < 0.03) discard; }
    else if (base.a < 0.5) discard;
#endif
    vec3 tint = uUVMode == 1 ? mix(uTint, uTintB, smoothstep(0.5 - uPatch * 0.3, 0.5 + uPatch * 0.3, noiseT)) : uTint;
    if (uShading == 6 && uUVMode == 4 && uPatch > 0.75) tint = mix(uTint, uTintB, clothPattern(vUV, uPatch));
    vec3 albedo = base.rgb * tint * vColor.rgb;
    if (uShading == 6 && uPaint.a >= 0.0) {
        // re-dyed garment (rigged outfits): the dark fabric takes the new colour, keeping its weave as shading
        float lum = dot(base.rgb, vec3(0.2126, 0.7152, 0.0722));
        float k = 1.0 - smoothstep(0.035, 0.12, lum);
        albedo = mix(albedo, uPaint.rgb * clamp(lum / 0.02, 0.45, 1.6) * vColor.rgb, k);
    }
    if (uShading == 1 && uDetailScale > 0.0) {
        // atlas skin: alpha = 1 - painted hair coverage (eyebrow hairs, beard follicles) in the person's hair colour
        // the baked atlas's red mottling reads as blotches under strong sun: keep half of its saturation
        vec3 bs = base.rgb;
        float bl = dot(bs, vec3(0.3, 0.59, 0.11));
        albedo = mix(vec3(bl), bs, 0.32) * tint * vColor.rgb;
        albedo = mix(uTintB * vColor.rgb, albedo, base.a);
    }
    float paintK = 0.0;
    if (uShading == 7 && uPaint.a >= 0.0) {
        // painted panels (alpha mask baked at load): clean paint in the car's colour over the model's shading
        paintK = base.a;
        albedo = mix(albedo, base.rgb * uPaint.rgb, paintK);
    }
    // the body shell seen from inside the cabin (pillars, roof, door skins): dark headliner / trim, not paint
    bool cabinSide = uShading == 7 && !gl_FrontFacing && uPaint.a >= 0.0;   // painted shell only (glass stays glass)
    if (cabinSide) { albedo = vec3(0.05, 0.048, 0.046); paintK = 0.0; }
    float ao = uShading == 9 ? 1.0 : (uUVMode == 5 ? 0.45 + 0.55 * vColor.a : vColor.a);   // shells: deeper layers are self-shadowed
    // ---- realistic facades (shading 8): glass from the atlas metal mask, shopfronts at street level, weathering
    float glassK = 0.0, shopK = 0.0, blindK = 0.0;
    vec3 fN = normalize(vNormal), fT = vec3(0.0);
    float along = 0.0;
    if (uShading == 8) {
        fT = normalize(cross(vec3(0.0, 1.0, 0.0), fN));
        vec3 dpu = dFdx(vWorld) * dFdy(uv).y - dFdy(vWorld) * dFdx(uv).y;   // world direction of +u (up to scale)
        if (dot(dpu, fT) * (dFdx(uv).x * dFdy(uv).y - dFdy(uv).x * dFdx(uv).y) < 0.0) fT = -fT;
        along = uv.x * 13.6;
        float wy = vWorld.y;
        glassK = smoothstep(0.16, 0.3, texture(uMetalMap, uv).r);
        // blinds / curtains: judged on a blurred (coarse mip) albedo, so the pane's photo grain does not punch dark
        // speckles into lit rooms at night
        vec3 bb = textureLod(uAlbedo, uv, 3.5).rgb;
        float blum = dot(bb, vec3(0.3, 0.59, 0.11));
        float bchroma = max(bb.r, max(bb.g, bb.b)) - min(bb.r, min(bb.g, bb.b));
        blindK = glassK * max(smoothstep(0.28, 0.42, blum), smoothstep(0.18, 0.3, bchroma));   // blinds / curtains stay
        if (wy < 4.05) {
            // street level: shopfront bays of 3.4 m: stone plinth, slim dark aluminium mullions, sign / transom band
            shopK = 1.0;
            float fx = fract(along / 3.4);
            float frame = max(step(fx, 0.035), step(0.965, fx));
            vec3 stone = vec3(0.55, 0.53, 0.5) * (0.85 + 0.25 * vnoise(vec2(along, wy) * 3.0));
            if (wy < 0.5) { base.rgb = stone; glassK = 0.0; }
            else if (wy > 3.25) { base.rgb = mix(vec3(0.12, 0.12, 0.13), stone, step(3.85, wy)); glassK = 0.0; }
            else if (frame > 0.5 || abs(wy - 2.75) < 0.04) { base.rgb = vec3(0.09, 0.09, 0.1); glassK = 0.0; }
            else { glassK = 1.0; }
            blindK = 0.0;
            albedo = base.rgb * mix(vec3(1.0), uTint * vColor.rgb, 0.25);
        }
        // weathering: soot / rain streaks under ledges, splash dirt and occlusion at the foot, large tonal variation
        float streak = vnoise(vec2(along * 2.2, wy * 0.06)) * smoothstep(0.35, 0.8, vnoise(vec2(along * 0.45, wy * 0.025 + 7.0)));
        float grime = smoothstep(1.4, 0.0, wy) * 0.45 + streak * 0.4 + smoothstep(0.55, 0.9, vnoise(vec2(along, wy) * 0.11)) * 0.2;
        albedo *= mix(vec3(1.0), vec3(0.66, 0.63, 0.58), clamp(grime, 0.0, 1.0) * (1.0 - glassK) * (1.0 - shopK * 0.5));
        albedo *= 0.9 + 0.2 * vnoise(vec2(along, wy) * 0.05 + vColor.rg * 13.0);
        ao *= mix(0.55, 1.0, smoothstep(0.0, 2.5, wy));
    }
    if (uUVMode == 5) albedo = base.rgb * tint;
    tn.xy *= uNormalScale;
    float time = uTime;
    float metal0 = uMetallic * texture(uMetalMap, uv).r;
    if (uShading == 3) {
        // water: a spectrum of directional swells and chop (each wave fades out once it is smaller than a pixel,
        // so the far sea never shimmers into stripes), plus fine procedural ripples; unresolved waves turn into
        // roughness with distance, as a real sea's glitter path widens towards the horizon
        vec2 p = vWorld.xz;
        vec2 fp = fwidth(p);
        float foot = max(fp.x, fp.y);
        vec2 g = vec2(0.0);
        float hsum = 0.0, lost = 0.0;
        for (int i = 0; i < 7; i++) {
            float fi = float(i);
            float ang = fi * 2.39996 + 0.4;
            vec2 dir = vec2(cos(ang), sin(ang) * 0.8 + 0.35);
            dir = normalize(dir);
            float k = 0.18 * pow(1.72, fi);                // wavenumber (wavelength 35 m .. 1.3 m)
            float amp = 0.55 / (k * (1.0 + fi * 0.6));     // steepness falls with frequency
            float fade = 1.0 - smoothstep(0.12, 0.45, foot * k);
            lost += (1.0 - fade) * 0.14;
            float ph = dot(dir, p) * k + time * sqrt(9.8 * k) + fi * 1.7;
            g += dir * cos(ph) * amp * k * fade;
            hsum += sin(ph) * amp * fade;
        }
        float rk = 3.1;
        vec2 q = p * rk + vec2(time * 0.35, time * 0.22);
        float rf = 1.0 - smoothstep(0.08, 0.35, foot * rk * 2.0);
        float e = 0.08;
        float r0 = vnoise(q) + 0.5 * vnoise(q * 2.3 + 4.1);
        float rx = vnoise(q + vec2(e, 0.0)) + 0.5 * vnoise((q + vec2(e, 0.0)) * 2.3 + 4.1);
        float ry = vnoise(q + vec2(0.0, e)) + 0.5 * vnoise((q + vec2(0.0, e)) * 2.3 + 4.1);
        g += vec2(rx - r0, ry - r0) / e * 0.025 * rf;
        lost += (1.0 - rf) * 0.1;
        n = normalize(vec3(-g.x * 0.5, 1.0, -g.y * 0.5));
        // deep blue-green body, lighter turquoise on the wave crests where light passes through the thin water
        float crest = clamp(hsum * 0.6 + 0.5, 0.0, 1.0);
        albedo = mix(vec3(0.008, 0.06, 0.09), vec3(0.02, 0.24, 0.26), crest * crest);
        rough = 0.03 + clamp(lost, 0.0, 0.22);
    } else if (uUVMode != 2) {
        if (uShading == 6) {
            // cloth folds: soft, noise-warped ridges in garment UV space (fabric bunching and creases)
            vec2 q = vUV;
            float e = 0.0015;
            #define FOLD(P) (sin((P).y * 55.0 + (P).x * 17.0 + vnoise((P) * 7.0) * 11.0 + vnoise((P) * 19.0) * 3.0) * smoothstep(0.35, 0.9, vnoise((P) * 5.0 + 3.1)))
            float h0 = FOLD(q);
            float hx = FOLD(q + vec2(e, 0.0));
            float hy = FOLD(q + vec2(0.0, e));
            // real cotton: fine, soft creases rather than deep ridges; strongest at the waist and sleeve hems
            float bunch = 0.35 + 0.65 * smoothstep(0.55, 0.85, vnoise(q * 2.3 + 1.7));
            tn.xy += vec2(h0 - hx, h0 - hy) / e * 0.0007 * bunch;
            tn.xy += (vec2(vnoise(q * 260.0), vnoise(q * 260.0 + 5.3)) - 0.5) * 0.12;   // weave
            #undef FOLD
        }
        float viewDistP = length(uCamPos - vWorld);
        if (uShading == 1) {
            // skin: pores at two frequencies (macro mottling + micro pores) so close-ups never look waxy
            if (uDetailScale > 0.0) {
                // atlas skin (anatomical pores / creases baked in uNormalMap) + tiling micro relief, fading with distance
                float fade = clamp(1.6 - length(uCamPos - vWorld) * 0.25, 0.0, 1.0);
                vec3 micro = texture(uDetail, vUV * uDetailScale).xyz * 2.0 - 1.0;
                vec3 micro2 = texture(uDetail, vUV * uDetailScale * 2.7 + 0.37).xyz * 2.0 - 1.0;
                tn = vec3(tn.xy + (micro.xy * 0.35 + micro2.xy * 0.2) * fade, tn.z);
                if (dot(uWrinkleW, vec3(1.0)) > 0.001) {
                    // expression wrinkles: forehead lines, frown lines, crow's feet and smile folds deepen with the
                    // muscles that bunch them
                    vec4 wr = texture(uWrinkle, vUV);
                    float ww = wr.b * uWrinkleW.x + wr.a * uWrinkleW.y + max(0.0, 1.0 - wr.b - wr.a) * uWrinkleW.z;
                    tn.xy += (wr.xy * 2.0 - 1.0) * 2.0 * ww;
                }
            } else {
                // scanned / generated characters: their normal map carries the face's forms; add pores and fine
                // creases procedurally in texture space (two octaves of tiny pits), fading out with distance so
                // they never shimmer, and let the pits catch a little less light
                float fade = clamp(1.8 - viewDistP * 0.45, 0.0, 1.0);
                if (fade > 0.0) {
                    vec2 q = vUV * 2200.0, q2 = vUV * 820.0 + 3.7;
                    float e = 0.35;
                    float p0 = vnoise(q) * 0.6 + vnoise(q2) * 0.4;
                    float px = vnoise(q + vec2(e, 0.0)) * 0.6 + vnoise(q2 + vec2(e * 0.37, 0.0)) * 0.4;
                    float py = vnoise(q + vec2(0.0, e)) * 0.6 + vnoise(q2 + vec2(0.0, e * 0.37)) * 0.4;
                    tn.xy += vec2(p0 - px, p0 - py) * 0.9 * fade;
                    albedo *= mix(1.0, 0.93 + 0.07 * smoothstep(0.25, 0.6, p0), fade);
                }
            }
        }
        if (uShading == 6 && uUVMode == 4) {
            // garment folds: soft horizontal wrinkles that gather in patches (waist, elbows, behind the knees) plus a few
            // diagonal drag lines; the crease bottoms get a little occlusion
            vec2 f = vUV;
            float env = smoothstep(0.55, 0.92, vnoise(vec2(f.x * 3.0, f.y * 1.3) + 7.3));
            float warp = vnoise(vec2(f.x * 6.0, f.y * 3.0)) * 7.0 + vnoise(vec2(f.x * 13.0, f.y * 5.0)) * 2.0;
            float ph = f.y * 34.0 + warp;
            float ph2 = (f.y + f.x * 0.9) * 22.0 + warp * 0.6;
            float env2 = smoothstep(0.62, 0.95, vnoise(vec2(f.x * 2.0, f.y * 0.9) + 2.1)) * 0.5;
            tn.y += (cos(ph) * env + cos(ph2) * env2) * 0.22;
            tn.x += cos(ph2) * env2 * 0.16;
            float crease = max(0.0, -sin(ph)) * env + max(0.0, -sin(ph2)) * env2;
            albedo *= 1.0 - 0.07 * crease;
        }
        n = perturb(n, vWorld, uv, normalize(tn));
    }
    if (uRoad == 1) {
        // A used city street, from the band's own coordinates: the width comes from how fast u changes over the
        // ground (planar mapping), so lateral metres and metres along the road need no extra vertex data
        vec2 dwx = dFdx(vWorld.xz), dwy = dFdy(vWorld.xz);
        float dux = dFdx(vUV.x), duy = dFdy(vUV.x);
        float det = dwx.x * dwy.y - dwx.y * dwy.x;
        vec2 g = abs(det) > 1e-9 ? vec2(dux * dwy.y - dwx.y * duy, dwx.x * duy - dwy.x * dux) / det : vec2(0.0);
        float rw = clamp(1.0 / max(length(g), 1e-3), 4.0, 40.0);
        rw = floor(rw * 4.0 + 0.5) / 4.0;                       // one width per segment, steady across pixels
        float lat = (vUV.x - 0.5) * rw, al = vUV.y * rw, absl = abs(lat), hw = rw * 0.5;
        float dist = length(vWorld - uCamPos);
        float near = 1.0 - smoothstep(45.0, 110.0, dist);
        float lane = rw < 8.0 ? hw : 3.4;
        float li = floor(absl / lane);
        float lc = (li + 0.5) * lane;
        // tyre tracks: two polished, darker strips per lane; the oily centre between them
        float tA = absl - (lc - 0.85), tB = absl - (lc + 0.85);
        float track = exp(-tA * tA / 0.1) + exp(-tB * tB / 0.1);
        float alongN = vnoise(vec2(al * 0.05, li * 7.0 + sign(lat) * 3.0));
        albedo *= 1.0 - 0.2 * track * (0.55 + 0.45 * alongN);
        rough *= 1.0 - 0.18 * track;
        float oc = (absl - lc);
        float oil = exp(-oc * oc / 0.16) * smoothstep(0.5, 0.85, vnoise(vec2(al * 0.4, lat * 1.5) + 11.0)) * near;
        albedo *= 1.0 - 0.32 * oil;
        rough *= 1.0 - 0.25 * oil;
        // repair patches: rectangles of newer, darker asphalt with a sealed seam, one lane wide
        float cell = floor(al / 9.0);
        float h = hash(vec2(cell, li * 3.0 + step(0.0, lat)));
        if (h > 0.87) {
            float fa = fract(al / 9.0);
            float a0 = 0.08 + 0.3 * hash(vec2(cell, 5.0 + li)), a1 = a0 + 0.25 + 0.35 * hash(vec2(cell, 9.0 + li));
            float l0 = li * lane + 0.2, l1 = min((li + 1.0) * lane - 0.2, hw - 0.3);
            float dIn = min(min(fa - a0, a1 - fa) * 9.0, min(absl - l0, l1 - absl));
            if (dIn > 0.0) {
                float fresh = hash(vec2(cell, 13.0 + li));
                albedo *= mix(1.0, mix(1.05, 0.8, fresh) * (0.95 + 0.1 * vnoise(vec2(al, lat) * 2.0)), near);
                rough *= mix(1.0, 0.92, fresh);
            }
            float seam = 1.0 - smoothstep(0.0, 0.05 + fwidth(dIn), abs(dIn));
            albedo *= 1.0 - 0.22 * seam * near;
        }
        // cracks: thin dark lines in a few old stretches
        float crN = abs(vnoise(vec2(al * 0.7, lat * 1.1) + 31.0) - 0.5) + 0.25 * abs(vnoise(vec2(al, lat) * 3.7) - 0.5);
        float crW = 0.012 + fwidth(crN);
        float crack = (1.0 - smoothstep(0.0, crW, crN)) * smoothstep(0.68, 0.85, vnoise(vec2(al, lat) * 0.06 + 4.0));
        albedo *= 1.0 - 0.35 * crack * (1.0 - smoothstep(25.0, 60.0, dist));
        // gutter: grime and grit collected along the kerbs
        float edge = hw - absl;
        float gut = (1.0 - smoothstep(0.0, 0.8, edge)) * (0.7 + 0.3 * vnoise(vec2(al * 0.5, lat)));
        albedo *= mix(vec3(1.0), vec3(0.72, 0.7, 0.66), gut);
        rough = mix(rough, 1.0, gut * 0.5);
        // manhole covers in the lane centres, every few dozen metres
        float mc = floor(al / 37.0);
        if (hash(vec2(mc, li + 20.0)) > 0.55 && near > 0.0) {
            vec2 d = vec2(al - (mc + 0.5) * 37.0, absl - lc);
            float r = length(d);
            float disc = 1.0 - smoothstep(0.33, 0.33 + fwidth(r) + 0.01, r);
            float ring = disc * smoothstep(0.27, 0.3, r);
            float grid = step(0.5, fract((d.x + d.y) * 6.0)) * 0.25 + step(0.5, fract((d.x - d.y) * 6.0)) * 0.25;
            albedo = mix(albedo, vec3(0.06, 0.058, 0.055) * (1.0 + grid) + ring * 0.05, disc);
            rough = mix(rough, 0.45, disc);
            metal0 = mix(metal0, 0.6, disc);
        }
    }
    rough = clamp(rough * uRoughness, 0.03, 1.0);
    if (paintK > 0.0) rough = mix(rough, mix(mix(0.42, 0.3, uPaint.a), 0.62, 1.0 - clamp(uPatch, 0.0, 1.0)), paintK);   // base coat (matte when uncoated)
    if (uWetness > 0.001 && uShading != 3 && uShading != 5) {
        // rain-soaked surfaces: porous materials darken, a water film makes them glossy; up-facing surfaces
        // get wet first, walls streak; puddles collect in low spots of the ground with drop ripples
        float up = clamp(n.y * 0.7 + 0.3, 0.0, 1.0);
        float wet = uWetness * (uShading == 1 ? 0.6 : up);
        float porous = uShading == 6 ? 0.55 : (uShading == 1 ? 0.15 : 0.4 * (1.0 - metal0));
        albedo *= 1.0 - porous * wet;
        rough = mix(rough, uShading == 2 ? 0.25 : 0.12, wet * 0.85);
        if (uUVMode == 1 && uPuddles > 0.001) {
            float pm = vnoise(vWorld.xz * 0.18) * 0.65 + vnoise(vWorld.xz * 0.7 + 3.0) * 0.35;
            float puddle = smoothstep(0.62 - uPuddles * 0.25, 0.7 - uPuddles * 0.25, pm) * up;
            vec3 pn = vec3(0.0, 1.0, 0.0);
            if (uRain > 0.01) {
                // expanding ring ripples from drops on a 0.5 m grid of random phases
                vec2 cell = floor(vWorld.xz * 2.0), fp = fract(vWorld.xz * 2.0) - 0.5;
                float ph = fract(uTime * 1.3 + hash(cell) * 7.0);
                vec2 off = (vec2(hash(cell + 1.3), hash(cell + 7.1)) - 0.5) * 0.5;
                float r = length(fp - off);
                float ring = sin((r - ph * 0.5) * 60.0) * smoothstep(0.5, 0.0, r) * (1.0 - ph) * step(r, ph * 0.5 + 0.05);
                vec2 dir = (fp - off) / max(r, 1e-3);
                pn = normalize(vec3(dir.x * ring * 0.25 * uRain, 1.0, dir.y * ring * 0.25 * uRain));
            }
            n = normalize(mix(n, pn, puddle));
            albedo = mix(albedo, albedo * 0.35, puddle);
            rough = mix(rough, 0.03, puddle);
        }
    }
    vec3 v = normalize(uCamPos - vWorld);
    vec3 l = uSunDir;
    vec3 h = normalize(v + l);
    float nl = dot(n, l);
    float nv = max(dot(n, v), 1e-3);
    float nh = max(dot(n, h), 0.0);
    float viewDist = length(uCamPos - vWorld);
    float sh = shadowAt(vWorld, normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0), viewDist);
    float metal = uMetallic * texture(uMetalMap, uv).r;
    if (uShading == 8) { metal = 0.0; rough = max(mix(rough, 0.85, 1.0 - glassK), 0.5); }
    if (paintK > 0.0) metal = mix(metal, uPaint.a, paintK);   // metallic flake paints
    vec3 f0 = mix(vec3(0.04 * uSpecular / 0.5), albedo, metal);
    vec3 diffuseColor = albedo * (1.0 - metal);

    // sun
    vec3 direct;
    float nlc = max(nl, 0.0);
    vec3 F = fresnelSchlick(max(dot(h, v), 0.0), f0);
    vec3 spec = F * ggx(nh, rough * rough) * smithG(nv, nlc, rough) / (4.0 * nv * nlc + 1e-4);
    if (uShading == 1) {
        // skin, pre-integrated style subsurface scattering: light diffuses further in red than in green/blue,
        // so the terminator and shadow edges glow warm instead of cutting to grey
        vec3 wrapW = vec3(0.42, 0.24, 0.18);
        vec3 dif = clamp((vec3(nl) + wrapW) / (1.0 + wrapW), 0.0, 1.0);
        dif *= dif * (3.0 - 2.0 * dif) * 0.5 + 0.5;
        vec3 shc = clamp(vec3(sh) + vec3(0.2, 0.05, 0.02) * sh * (1.0 - sh) * 4.0, 0.0, 1.0);
        // thin parts (ears, nose, fingers) transmit back light
        float trans = pow(max(dot(-v, l), 0.0), 6.0) * max(-nl, 0.0) * 0.5;
        // dual-lobe specular (Kelemen / Szirmay-Kalos style): sharp oily lobe + broad skin lobe
        float r1 = rough * 0.8, r2 = min(rough * 1.45, 1.0);
        vec3 spec1 = F * ggx(nh, r1 * r1) * smithG(nv, nlc, r1) / (4.0 * nv * nlc + 1e-4);
        vec3 spec2 = F * ggx(nh, r2 * r2) * smithG(nv, nlc, r2) / (4.0 * nv * nlc + 1e-4);
        vec3 sp = mix(spec2, spec1, 0.55);   // mostly the broad lobe: a light sheen, not a wet film
        direct = diffuseColor * (dif * shc + vec3(1.0, 0.35, 0.2) * trans * sh) / PI + sp * nlc * sh;
    } else if (uShading == 6) {
        // cloth: soft wrapped diffuse + Charlie sheen (fibres scatter light at grazing angles)
        float wrap = clamp((nl + 0.3) / 1.3, 0.0, 1.0);
        float inv = 1.0 / max(rough, 0.08);
        float sin2h = max(1.0 - nh * nh, 1e-4);
        float Dc = (2.0 + inv) * pow(sin2h, inv * 0.5) / (2.0 * PI);
        float Vc = 1.0 / (4.0 * (nlc + nv - nlc * nv) + 1e-4);
        vec3 sheenCol = mix(albedo, sqrt(max(albedo, vec3(0.0))), 0.5) * 0.25;
        direct = diffuseColor * wrap / PI * sh + sheenCol * Dc * Vc * nlc * sh;
    } else if (uShading == 2) {
        // foliage: light passing through the leaves
        float back = max(-nl, 0.0) * 0.6 + pow(max(dot(-v, l), 0.0), 4.0) * 0.6;
        direct = diffuseColor * (nlc + back * vec3(0.9, 1.1, 0.5)) / PI * sh + spec * nlc * sh * 0.3;
    } else if (uShading == 4) {
        // hair: Kajiya-Kay with Marschner-style two shifted lobes along the strand direction
        // strands comb down and back over the scalp: gravity projected onto the surface (smooth, no seams)
        vec3 ng = normalize(vNormal);
        vec3 strand;
        if (uUVMode == 3) {
            // cards: the strand runs along the card's v texture direction (dP/dv from screen derivatives)
            vec3 dp1 = dFdx(vWorld), dp2 = dFdy(vWorld);
            vec2 du1 = dFdx(vUV), du2 = dFdy(vUV);
            float det = du1.x * du2.y - du2.x * du1.y;
            vec3 dPdv = (dp2 * du1.x - dp1 * du2.x) * sign(det);
            strand = dPdv - ng * dot(dPdv, ng);
            strand = length(strand) > 1e-8 ? normalize(strand) : vec3(0.0, -1.0, 0.0);
            // blend toward the combed direction so neighbouring cards share one coherent highlight band
            vec3 comb = vec3(-0.8, -0.6, 0.0) - ng * dot(vec3(-0.8, -0.6, 0.0), ng);
            if (length(comb) > 0.05) strand = normalize(mix(strand * sign(dot(strand, comb) + 1e-4), normalize(comb), 0.72));
        } else {
            vec3 down = vec3(0.0, -1.0, 0.0);
            strand = down - ng * dot(down, ng);
            strand = length(strand) > 0.05 ? normalize(strand) : normalize(cross(ng, vec3(0.0, 0.0, 1.0)));
        }
        float jitterS = texture(uAlbedo, uv * vec2(1.0, 0.25)).r - 0.5;
        vec3 t1 = normalize(strand + n * (0.08 + jitterS * 0.3));
        vec3 t2 = normalize(strand - n * (0.12 - jitterS * 0.3));
        float th1 = dot(t1, h), th2 = dot(t2, h);
        float s1 = pow(sqrt(max(1.0 - th1 * th1, 0.0)), 90.0);
        float s2 = pow(sqrt(max(1.0 - th2 * th2, 0.0)), 22.0);
        vec3 hspec = vec3(0.025) * s1 + albedo * 0.5 * s2;
        if (uUVMode != 3) hspec *= 0.25;     // the cap under the cards: dull, so it reads as shadowed depth
        direct = diffuseColor * clamp(nl * 0.75 + 0.25, 0.0, 1.0) / PI * sh + hspec * smoothstep(-0.1, 0.4, nl) * sh;
    } else {
        direct = (diffuseColor / PI + spec) * nlc * sh;
    }
    direct *= uSunColor * PI;

    // sky light (image based)
    vec3 kS = fresnelRough(nv, f0, rough);
    vec3 irr = skyColor(n, uSkyLod - 1.0) * uAmbient;
    vec3 r = reflect(-v, n);
    vec3 pre = skyColor(r, rough * (uSkyLod - 1.0)) * uAmbient;
    vec2 brdf = envBRDF(nv, rough);
    // occlude sky reflections that point into the ground
    float horizon = clamp(1.0 + 1.2 * dot(r, normalize(vNormal)), 0.0, 1.0);
    vec3 ambient = (1.0 - kS) * diffuseColor * irr * ao + pre * (f0 * brdf.x + brdf.y) * horizon * horizon * ao;
    if (uShading == 4) ambient = (1.0 - kS) * diffuseColor * irr * ao + pre * (f0 * brdf.x + brdf.y) * horizon * horizon * ao * 0.3;
    if (uShading == 6) ambient = diffuseColor * irr * ao + irr * sqrt(max(albedo, vec3(0.0))) * pow(1.0 - nv, 4.0) * 0.12 * ao;
    if (uShading == 1) {
        ambient += irr * vec3(0.9, 0.75, 0.7) * pow(1.0 - nv, 4.0) * 0.06 * ao;   // peach fuzz
        // the oily film on skin mirrors the sky a little more sharply than the broad skin lobe
        vec3 preS = skyColor(r, rough * 0.6 * (uSkyLod - 1.0)) * uAmbient;
        ambient += preS * (0.028 * brdf.x + brdf.y) * 0.2 * horizon * ao;
    }
    if (uShading == 3) {
        float fr = 0.02 + 0.98 * pow(1.0 - nv, 5.0);
        vec3 refl = skyColor(r, 0.0) * uAmbient * 1.15;
        ambient = mix(albedo * irr * 0.5, refl, fr) + uSunColor * pow(max(dot(r, l), 0.0), 900.0) * 30.0 * sh;
        direct = vec3(0.0);
    }
    // local lights (street lamps): same BRDF as the sun, smooth range falloff, downward cone
    vec3 local = vec3(0.0);
    for (int i = 0; i < 16; i++) {
        if (i >= uLightCount) break;
        vec3 Lv = uLightPos[i].xyz - vWorld;
        float d2 = dot(Lv, Lv);
        float rr = uLightPos[i].w * uLightPos[i].w;
        if (d2 > rr) continue;
        vec3 ld = Lv * inversesqrt(d2);
        float fall = clamp(1.0 - (d2 * d2) / (rr * rr), 0.0, 1.0);
        float att = fall * fall / (d2 + 1.0);
        float cone = mix(1.0, smoothstep(-0.15, 0.55, ld.y), uLightCol[i].w);
        if (uLightDir[i].w > 0.0) cone *= smoothstep(uLightDir[i].w, mix(uLightDir[i].w, 1.0, 0.35), dot(-ld, uLightDir[i].xyz));
        float nlL = dot(n, ld);
        float wrapL = uShading == 1 || uShading == 2 || uShading == 6 ? max((nlL + 0.35) / 1.35, 0.0) : max(nlL, 0.0);
        vec3 hL = normalize(v + ld);
        float nhL = max(dot(n, hL), 0.0), nlLc = max(nlL, 0.0);
        vec3 specL = fresnelSchlick(max(dot(hL, v), 0.0), f0) * ggx(nhL, rough * rough) * smithG(nv, nlLc, rough) / (4.0 * nv * nlLc + 1e-4);
        local += uLightCol[i].rgb * att * cone * (diffuseColor * wrapL + specL * nlLc * PI);
    }
    vec3 col = direct + ambient + local;
    float ccRefl = 0.0;
    float glassRefl = 0.0;
    if (uShading == 8 && glassK > 0.001) {
        // window: room behind the pane (interior mapping), then a double-glazed pane: Fresnel reflection of sky and
        // street (SSR picks this up), the sun's glint, slight pane-to-pane waviness
        bool shop = shopK > 0.5;
        vec3 dim = shop ? vec3(3.4, 3.25, 6.0) : vec3(3.4, 3.5, 4.0);
        float fx = shop ? fract(along / 3.4) : fract(uv.x * 4.0);
        float fy = shop ? (vWorld.y - 0.0) / 3.25 : 1.0 - fract(uv.y * 4.0);
        vec2 cell = shop ? vec2(floor(along / 3.4), -7.0) : floor(uv * 4.0);
        float seed = hash(cell + floor(vColor.rg * 64.0 + 0.5) * 1.37 + floor(fN.xz * 6.0 + 0.5) * 2.9) * 100.0;   // per window, steady across its pixels
        vec3 vd = -v;
        vec3 rd = vec3(dot(vd, fT), vd.y, dot(vd, fN));
        vec3 p0 = vec3(fx * dim.x, fy * dim.y, -0.02);
        vec3 dayL = skyColor(vec3(0.0, 1.0, 0.0), uSkyLod - 1.0) * uAmbient * (shop ? 0.8 : 0.55) + uSunColor * 0.04;
        float night = clamp(uEmission / 1.6, 0.0, 1.0);
        vec3 room = roomColor(p0, rd, dim, seed, dayL, shop ? max(night, 0.0) * 1.3 + (night > 0.0 ? 0.0 : 0.0) : night);
        if (shop) room *= 1.0 + night * 0.6;
        vec3 transmit = vec3(0.72, 0.78, 0.76);                  // greenish float glass, two panes
        float paneWave = (vnoise(cell * 3.1 + fx * 0.8) - 0.5) * 0.04;
        vec3 gn = normalize(fN + fT * paneWave + vec3(0.0, paneWave * 0.5, 0.0));
        float gnv = max(dot(gn, v), 1e-3);
        float Fg = 0.05 + 0.95 * pow(1.0 - gnv, 5.0);
        Fg = mix(Fg, 0.25 + 0.75 * pow(1.0 - gnv, 4.0), uPatch);    // reflective (coated) curtain-wall glass
        vec3 gr = reflect(-v, gn);
        float ghz = clamp(1.0 + 1.5 * gr.y, 0.25, 1.0);
        vec3 genv = skyColor(gr, 0.2) * uAmbient * ghz;
        vec3 gh = normalize(v + l);
        vec3 glint = uSunColor * pow(max(dot(gn, gh), 0.0), 1200.0) * 60.0 * sh * max(dot(gn, l), 0.0);
        vec3 behind = mix(room * transmit, col, blindK);           // blinds lit as the wall texture
        vec3 gcol = behind * (1.0 - Fg) + genv * Fg + glint;
        col = mix(col, gcol, glassK);
        glassRefl = Fg * glassK * 1.3;
    }
    if (uShading == 7) {
        // car paint: a smooth clear coat over the base layer (geometric normal: the coat levels the texture bumps)
        vec3 nc = normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0);
        float ncv = max(dot(nc, v), 1e-3), nch = max(dot(nc, h), 0.0), ncl = max(dot(nc, l), 0.0);
        float ccR = 0.045;
        float Fc = 0.04 + 0.96 * pow(1.0 - ncv, 5.0);
        float FcL = 0.04 + 0.96 * pow(1.0 - max(dot(h, v), 0.0), 5.0);
        vec3 ccSun = vec3(FcL * ggx(nch, ccR * ccR) * smithG(ncv, ncl, ccR) / (4.0 * ncv * ncl + 1e-4)) * ncl * sh * uSunColor * PI;
        vec3 rc = reflect(-v, nc);
        float hz = clamp(1.0 + 1.2 * dot(rc, nc), 0.0, 1.0);
        // car materials: uPatch = clear-coat strength (1 gloss, 0 matte paint)
        float coat = cabinSide ? 0.0 : clamp(uPatch, 0.0, 1.0);
        Fc = (0.06 + 0.94 * pow(1.0 - ncv, 4.0)) * coat;
        vec3 ccEnv = cityEnv(rc, 0.08) * uAmbient * 2.2 * Fc * hz * hz * ao;
        // under a deep clear coat the colour reads richer and darker; the mirrored street carries the shape
        col = col * (1.0 - Fc) * (1.0 - 0.3 * coat * paintK) + ccSun * coat + ccEnv;
        // a real clear coat mirrors the street and the buildings even face on (screen-space reflections)
        ccRefl = coat * (0.16 + 0.84 * pow(1.0 - ncv, 4.0)) * 0.9;
    }
    if (uShading != 8) col += texture(uEmissive, uv).rgb * uEmission;
    vec3 fogged = applyFog(col, vWorld);
    // how much of this pixel is mirror-like reflection (used by screen-space reflections)
    vec3 envSpec = f0 * brdf.x + brdf.y;
    float refl = (uShading == 3) ? (0.02 + 0.98 * pow(1.0 - nv, 5.0)) * 1.15 : max(envSpec.g, 0.0) * (1.0 - rough) * (1.0 - rough);
    float fogKeep = length(fogged - col) < 1e-5 ? 1.0 : clamp(1.0 - length(fogged - col) / max(length(col) + 1e-3, 1e-3), 0.0, 1.0);
    if (uShading == 7) { refl = max(refl, ccRefl); }
    if (uShading == 8) { refl = glassRefl; }
    refl *= fogKeep * ao;
    vec3 on = n / (abs(n.x) + abs(n.y) + abs(n.z));
    vec2 oe = on.y >= 0.0 ? on.xz : (1.0 - abs(on.zx)) * vec2(on.x >= 0.0 ? 1.0 : -1.0, on.z >= 0.0 ? 1.0 : -1.0);
    fragInfo = vec4(oe * 0.5 + 0.5, clamp(refl, 0.0, 1.0), uShading == 7 ? 0.05 : (uShading == 8 && glassK > 0.5 ? 0.03 : rough));
    // see-through glass: premultiplied; the reflection stays, the rest lets the scene behind show through
    if (uFringe == 1) { float fa = clamp(base.a * 2.0, 0.0, 1.0); fragColor = vec4(fogged * fa, fa); return; }
    if (uShading == 9) {
        // particles (smoke, dust, sparks, flames): premultiplied; vertex alpha fades the lit part, the glow is added
        float pa = base.a * vColor.a;
        vec3 glow0 = texture(uEmissive, uv).rgb * uEmission;
        fragColor = vec4(max(fogged - glow0, vec3(0.0)) * pa + glow0 * vColor.rgb * base.a, pa);
        return;
    }
    float alpha = 1.0;
    if (uOpacity < 0.999) alpha = clamp(uOpacity + (1.0 - uOpacity) * (0.04 + 0.96 * pow(1.0 - nv, 5.0)), 0.0, 1.0);
    fragColor = vec4(fogged, alpha);
}
)GLSL";

const char* kDepthFS = R"GLSL(
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
out vec4 fragColor;
uniform sampler2D uAlbedo;
uniform vec2 uUVScale;
void main() {
#ifdef ALPHA_TEST
    if (texture(uAlbedo, vUV * uUVScale).a < 0.5) discard;
#endif
    fragColor = vec4(1.0);
}
)GLSL";

const char* kSkyVS = R"GLSL(
out vec2 vNdc;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vNdc = p * 2.0 - 1.0;
    gl_Position = vec4(vNdc, 1.0, 1.0);
}
)GLSL";

const char* kSkyFS = R"GLSL(
in vec2 vNdc;
layout(location = 0) out vec4 fragColor;
uniform mat4 uInvViewProj;
uniform float uSkyIntensity;
uniform float uNight;
layout(location = 1) out vec4 fragInfo;
void main() {
    fragInfo = vec4(0.0);
    vec4 a = uInvViewProj * vec4(vNdc, -1.0, 1.0);
    vec4 b = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 d = normalize(b.xyz / b.w - a.xyz / a.w);
    vec3 col = skyColor(d, 0.0) * uSkyIntensity;
    float sd = max(dot(d, uSunDir), 0.0);
    col += uSunColor * (pow(sd, 2400.0) * 40.0 + pow(sd, 60.0) * 0.25);
    // haze near the horizon
    float hz = exp(-max(d.y, 0.0) * 9.0);
    col = mix(col, uFogColor + uSunColor * pow(sd, 6.0) * 0.3, hz * 0.55);
    if (uNight > 0.0) {
        // night over a city: the day sky photo darkened reads as grainy brown, so it gives way to a clean deep
        // navy, the city's warm sodium glow low on the horizon and a sparse field of faint stars
        float up = max(d.y, 0.0);
        vec3 nightSky = mix(vec3(0.0045, 0.0075, 0.018), vec3(0.03, 0.022, 0.016), exp(-up * 7.0));
        vec2 sc = floor(vec2(atan(d.z, d.x) * 380.0, d.y * 240.0));
        float h = fract(sin(dot(sc, vec2(127.1, 311.7))) * 43758.5453);
        float star = step(0.9965, h) * smoothstep(0.08, 0.35, up) * (0.4 + 0.6 * fract(h * 97.0));
        nightSky += vec3(0.9, 0.93, 1.0) * star * 0.05;
        col = mix(col, nightSky, uNight * 0.9);
    }
    fragColor = vec4(col, 1.0);
}
)GLSL";

const char* kPostVS = R"GLSL(
out vec2 vUV;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

const char* kBrightFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uTexel;
void main() {
    vec3 c = vec3(0.0);
    c += texture(uSrc, vUV + uTexel * vec2(-1.0, -1.0)).rgb;
    c += texture(uSrc, vUV + uTexel * vec2(1.0, -1.0)).rgb;
    c += texture(uSrc, vUV + uTexel * vec2(-1.0, 1.0)).rgb;
    c += texture(uSrc, vUV + uTexel * vec2(1.0, 1.0)).rgb;
    c *= 0.25;
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    if (!(l < 60000.0)) { c = vec3(0.0); l = 0.0; }   // NaN / inf guard: one bad pixel would bloom into a block
    fragColor = vec4(c * smoothstep(1.0, 3.0, l), 1.0);
}
)GLSL";

const char* kBlurFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uDir;
void main() {
    vec3 c = texture(uSrc, vUV).rgb * 0.227;
    c += texture(uSrc, vUV + uDir * 1.385).rgb * 0.316;
    c += texture(uSrc, vUV - uDir * 1.385).rgb * 0.316;
    c += texture(uSrc, vUV + uDir * 3.231).rgb * 0.07;
    c += texture(uSrc, vUV - uDir * 3.231).rgb * 0.07;
    fragColor = vec4(c, 1.0);
}
)GLSL";


// Screen-space ambient occlusion (half resolution): view-space reconstruction from the depth buffer,
// normals from depth derivatives, 12 hemisphere samples on a 4x4 interleaved rotation pattern.
const char* kSsaoFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uDepth;
uniform mat4 uProj;
uniform mat4 uInvProj;
uniform vec2 uTexel;        // full-resolution texel
uniform float uRadius;
vec3 viewPos(vec2 uv) {
    float d = texture(uDepth, uv).r;
    vec4 p = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}
void main() {
    float d = texture(uDepth, vUV).r;
    if (d >= 0.99999) { fragColor = vec4(1.0); return; }
    vec3 P = viewPos(vUV);
    // normal from the smaller of the two one-sided differences (avoids halos at silhouettes)
    vec3 pr = viewPos(vUV + vec2(uTexel.x, 0.0)), pl = viewPos(vUV - vec2(uTexel.x, 0.0));
    vec3 pu = viewPos(vUV + vec2(0.0, uTexel.y)), pd = viewPos(vUV - vec2(0.0, uTexel.y));
    vec3 dx = abs(pr.z - P.z) < abs(P.z - pl.z) ? pr - P : P - pl;
    vec3 dy = abs(pu.z - P.z) < abs(P.z - pd.z) ? pu - P : P - pd;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, -P) < 0.0) N = -N;
    // 4x4 interleaved rotation (removed by the 4x4 blur)
    vec2 pix = floor(gl_FragCoord.xy);
    float rot = (mod(pix.x, 4.0) * 4.0 + mod(pix.y, 4.0)) / 16.0 * 6.2831853;
    vec3 T = normalize(abs(N.y) < 0.9 ? cross(N, vec3(0, 1, 0)) : cross(N, vec3(1, 0, 0)));
    vec3 B = cross(N, T);
    float radius = uRadius * clamp(-P.z / 6.0, 0.35, 1.6);   // smaller kernel up close: faces, fingers
    float occ = 0.0;
    for (int i = 0; i < 12; i++) {
        float fi = float(i);
        float a = rot + fi * 2.39996;
        float r = radius * (fi + 0.5) / 12.0;
        float up = 0.25 + 0.75 * fract(fi * 0.618 + 0.3);
        vec3 S = P + (T * cos(a) + B * sin(a)) * r * sqrt(1.0 - up * up) + N * r * up;
        vec4 c = uProj * vec4(S, 1.0);
        vec2 suv = c.xy / c.w * 0.5 + 0.5;
        if (suv.x < 0.0 || suv.y < 0.0 || suv.x > 1.0 || suv.y > 1.0) continue;
        float sz = viewPos(suv).z;
        float range = smoothstep(0.0, 1.0, radius / max(abs(P.z - sz), 1e-4));
        occ += (sz >= S.z + 0.02 * radius ? 1.0 : 0.0) * range;
    }
    float ao = clamp(1.0 - occ / 12.0 * 1.35, 0.0, 1.0);
    fragColor = vec4(ao, ao, ao, 1.0);
}
)GLSL";

const char* kAoBlurFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uTexel;
void main() {
    float s = 0.0;
    for (int y = -2; y < 2; y++)
        for (int x = -2; x < 2; x++) s += texture(uSrc, vUV + (vec2(float(x), float(y)) + 0.5) * uTexel).r;
    fragColor = vec4(vec3(s / 16.0), 1.0);
}
)GLSL";

// Screen-space reflections: march the reflected ray against the depth buffer; where it hits, swap the sky
// reflection the main pass already added for the colour actually seen along the ray.
const char* kSsrFS = R"GLSL(
in vec2 vUV;
uniform sampler2D uSrc;
uniform sampler2D uDepth;
uniform sampler2D uInfo;
uniform mat4 uVP;
uniform mat4 uInvVP;
uniform vec2 uNearFar;
void main() {
    vec4 c = texture(uSrc, vUV);
    vec4 info = texture(uInfo, vUV);
    float w = info.b;
    float d = texture(uDepth, vUV).r;
    if (w < 0.02 || d >= 0.99999) { fragColor = c; return; }
    vec4 pw = uInvVP * vec4(vUV * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec3 P = pw.xyz / pw.w;
    vec2 e = info.rg * 2.0 - 1.0;
    vec3 N = vec3(e.x, 1.0 - abs(e.x) - abs(e.y), e.y);
    if (N.y < 0.0) N.xz = (1.0 - abs(N.zx)) * vec2(N.x >= 0.0 ? 1.0 : -1.0, N.z >= 0.0 ? 1.0 : -1.0);
    N = normalize(N);
    vec3 V = normalize(P - uCamPos);
    vec3 R = reflect(V, N);
    float n = uNearFar.x, f = uNearFar.y;
    float dist = length(P - uCamPos);
    float t = 0.15 + dist * 0.01, stepL = 0.3 + dist * 0.02, prevT = 0.0;
    bool hit = false;
    vec2 huv = vec2(0.0);
    float steps = 0.0;
    for (int i = 0; i < 40; i++) {
        vec4 cq = uVP * vec4(P + R * t, 1.0);
        if (cq.w <= 0.0) break;
        vec3 q = cq.xyz / cq.w;
        vec2 suv = q.xy * 0.5 + 0.5;
        if (suv.x < 0.0 || suv.y < 0.0 || suv.x > 1.0 || suv.y > 1.0) break;
        float sd = texture(uDepth, suv).r;
        float rayL = 2.0 * n * f / (f + n - q.z * (f - n));
        float scnL = 2.0 * n * f / (f + n - (sd * 2.0 - 1.0) * (f - n));
        if (sd < 0.99999 && rayL > scnL && rayL - scnL < 0.6 + t * 0.08) {
            // binary refinement between the last two samples
            float a = prevT, b = t;
            for (int k = 0; k < 5; k++) {
                float m = 0.5 * (a + b);
                vec4 cm = uVP * vec4(P + R * m, 1.0);
                vec3 qm = cm.xyz / cm.w;
                float sm = texture(uDepth, qm.xy * 0.5 + 0.5).r;
                float rl = 2.0 * n * f / (f + n - qm.z * (f - n));
                float sl = 2.0 * n * f / (f + n - (sm * 2.0 - 1.0) * (f - n));
                if (rl > sl) b = m; else a = m;
            }
            vec4 cb = uVP * vec4(P + R * b, 1.0);
            huv = cb.xy / cb.w * 0.5 + 0.5;
            hit = true;
            steps = float(i);
            break;
        }
        prevT = t;
        t += stepL;
        stepL *= 1.12;
    }
    if (!hit) { fragColor = c; return; }
    vec2 edge = smoothstep(0.0, 0.08, huv) * (1.0 - smoothstep(0.92, 1.0, huv));
    float fade = edge.x * edge.y * (1.0 - steps / 40.0) * smoothstep(-0.05, 0.15, dot(R, -V) + 0.3);
    vec3 hitCol = texture(uSrc, huv).rgb;
    vec3 skyR = skyColor(R, info.a * (uSkyLod - 1.0)) * uAmbient;
    fragColor = vec4(max(c.rgb + w * fade * (hitCol - skyR), vec3(0.0)), c.a);
}
)GLSL";

// Sun shafts: radial march toward the sun's screen position accumulating unoccluded sky (half resolution).
const char* kShaftsFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uDepth;
uniform vec2 uSunUV;
uniform float uSunVisible;
void main() {
    if (uSunVisible <= 0.001) { fragColor = vec4(0.0); return; }
    vec2 delta = (uSunUV - vUV) / 48.0;
    vec2 p = vUV;
    float decay = 1.0, sum = 0.0;
    float jitter = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
    p += delta * jitter;
    for (int i = 0; i < 48; i++) {
        p += delta;
        if (p.x < 0.0 || p.y < 0.0 || p.x > 1.0 || p.y > 1.0) break;
        float sky = texture(uDepth, p).r >= 0.99999 ? 1.0 : 0.0;
        sum += sky * decay;
        decay *= 0.965;
    }
    float s = sum / 48.0 * uSunVisible;
    fragColor = vec4(s, s, s, 1.0);
}
)GLSL";

// Rain: instanced streaks in a box that wraps around the camera, falling along the wind, lit by sky + lamps.
const char* kRainVS = R"GLSL(
in vec3 aPos;          // x, y, z = random seed in [0, 1)
in vec3 aNormal;       // x = corner along (0 top, 1 bottom), y = side (-1 / 1), z = random 0..1
uniform mat4 uViewProj;
uniform vec3 uCamPos;
uniform float uTime;
uniform float uRain;
uniform vec3 uFall;     // fall velocity (m/s)
out float vAlpha;
out vec2 vQuad;
void main() {
    const float BOX = 28.0;
    vec3 seed = aPos;
    vec3 p = seed * BOX + uFall * uTime * (0.8 + 0.4 * aNormal.z);
    p = mod(p - uCamPos + BOX * 0.5, BOX) - BOX * 0.5 + uCamPos;
    vec3 vel = normalize(uFall);
    float len = 0.35 + 0.35 * aNormal.z;
    vec3 a = p - vel * len * aNormal.x;
    vec3 toCam = normalize(uCamPos - a);
    vec3 side = normalize(cross(vel, toCam));
    float dCam = length(uCamPos - a);
    a += side * aNormal.y * (0.006 + dCam * 0.0008);
    // density: drop instances beyond the current rain amount, fade with distance
    float keep = step(aNormal.z, uRain);
    vAlpha = keep * smoothstep(BOX * 0.5, BOX * 0.25, dCam) * smoothstep(0.3, 1.5, dCam);
    vQuad = vec2(aNormal.y, aNormal.x);
    gl_Position = uViewProj * vec4(a, 1.0);
}
)GLSL";

const char* kRainFS = R"GLSL(
in float vAlpha;
in vec2 vQuad;
out vec4 fragColor;
uniform vec3 uRainColor;
void main() {
    float a = vAlpha * (1.0 - abs(vQuad.x)) * smoothstep(0.0, 0.3, vQuad.y) * smoothstep(1.0, 0.6, vQuad.y);
    fragColor = vec4(uRainColor * a, a);
}
)GLSL";

const char* kToneFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uHdr;
uniform sampler2D uBloom;
uniform sampler2D uAO;
uniform float uAOStrength;
uniform sampler2D uShafts;
uniform vec3 uShaftColor;
uniform float uExposure;
uniform float uTime;
uniform float uGrain;
uniform vec3 uLift;
uniform vec3 uGain;
vec3 aces(vec3 x) {
    // ACES fitted (Hill)
    const mat3 i = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 o = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    vec3 v = i * x;
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return clamp(o * (a / b), 0.0, 1.0);
}
void main() {
    float ao = mix(1.0, texture(uAO, vUV).r, uAOStrength);
    vec3 c = texture(uHdr, vUV).rgb * ao + texture(uBloom, vUV).rgb * 0.12 + texture(uShafts, vUV).r * uShaftColor;
    c = max(c, vec3(0.0));
    c = aces(c * uExposure);
    // grading: lift shadows toward teal, warm the highlights
    c = c * uGain + uLift * (1.0 - c);
    // filmic, photographic look: only a touch of extra colour on muted tones, a soft S-curve, and bright areas
    // drift towards white the way film and camera sensors roll off (the over-saturated "game" look is gone)
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float sat = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = max(mix(vec3(l), c, 1.0 + 0.1 * (1.0 - sat) - 0.12 * smoothstep(0.55, 1.0, l)), 0.0);
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.16);
    // vignette and fine grain
    vec2 q = vUV - 0.5;
    c *= 1.0 - dot(q, q) * 0.35;
    float g = fract(sin(dot(vUV * 1000.0 + uTime, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    c += g * 0.012 * uGrain;   // off under temporal upscaling (per-frame noise would shimmer through it)
    c = pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
    fragColor = vec4(c, dot(c, vec3(0.299, 0.587, 0.114)));
}
)GLSL";

// contrast-adaptive sharpening (CAS-style): restores the detail the anti-aliasing and the upscale soften, strongest on
// low-contrast texture (fabric, asphalt, skin pores) and backing off on edges that are already crisp, so no halos
const char* kSharpenFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uTexel;
uniform float uSharp;   // 0..1
void main() {
    vec3 c = texture(uSrc, vUV).rgb;
    vec3 n = texture(uSrc, vUV + vec2(0.0, uTexel.y)).rgb, s = texture(uSrc, vUV - vec2(0.0, uTexel.y)).rgb;
    vec3 e = texture(uSrc, vUV + vec2(uTexel.x, 0.0)).rgb, w = texture(uSrc, vUV - vec2(uTexel.x, 0.0)).rgb;
    vec3 mn = min(c, min(min(n, s), min(e, w))), mx = max(c, max(max(n, s), max(e, w)));
    vec3 amp = sqrt(clamp(min(mn, 1.0 - mx) / max(mx, vec3(1e-4)), 0.0, 1.0));
    vec3 k = -amp * mix(0.125, 0.2, uSharp);
    vec3 r = (c + (n + s + e + w) * k) / (1.0 + 4.0 * k);
    fragColor = vec4(clamp(r, 0.0, 1.0), 1.0);
}
)GLSL";

// plain copy of an already finished frame (the hardware upscaler's output) to the screen
const char* kCopyFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
void main() { fragColor = vec4(texture(uSrc, vUV).rgb, 1.0); }
)GLSL";

// temporal upscaling inputs: per-pixel motion (previous minus current screen position, uv units, without the
// jitter) from the depth and both frames' view-projections, and the depth itself copied to the scaler's depth target
const char* kMotionFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uDepth;
uniform mat4 uInvViewProj;   // this frame, jittered (as rendered)
uniform mat4 uCurViewProj;   // this frame, without jitter
uniform mat4 uPrevViewProj;  // last frame, without jitter
void main() {
    float d = texture(uDepth, vUV).r;
    vec4 wp = uInvViewProj * vec4(vUV * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    wp /= wp.w;
    vec4 c = uCurViewProj * wp, p = uPrevViewProj * wp;
    vec2 cu = c.xy / c.w * 0.5 + 0.5, pu = p.xy / p.w * 0.5 + 0.5;
    fragColor = vec4(pu - cu, 0.0, 1.0);
    gl_FragDepth = d;
}
)GLSL";

const char* kFxaaFS = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uTexel;
void main() {
    // FXAA 3.11-style (quality preset ~12)
    float lM = texture(uSrc, vUV).a;
    float lN = texture(uSrc, vUV + vec2(0.0, uTexel.y)).a;
    float lS = texture(uSrc, vUV - vec2(0.0, uTexel.y)).a;
    float lE = texture(uSrc, vUV + vec2(uTexel.x, 0.0)).a;
    float lW = texture(uSrc, vUV - vec2(uTexel.x, 0.0)).a;
    float mx = max(max(max(lN, lS), max(lE, lW)), lM);
    float mn = min(min(min(lN, lS), min(lE, lW)), lM);
    float range = mx - mn;
    vec3 c = texture(uSrc, vUV).rgb;
    if (range < max(0.0312, mx * 0.125)) { fragColor = vec4(c, 1.0); return; }
    float lNW = texture(uSrc, vUV + vec2(-uTexel.x, uTexel.y)).a;
    float lNE = texture(uSrc, vUV + uTexel).a;
    float lSW = texture(uSrc, vUV - uTexel).a;
    float lSE = texture(uSrc, vUV + vec2(uTexel.x, -uTexel.y)).a;
    vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), ((lNW + lSW) - (lNE + lSE)));
    float red = max((lNW + lNE + lSW + lSE) * 0.03125, 0.0078125);
    float rcp = 1.0 / (min(abs(dir.x), abs(dir.y)) + red);
    dir = clamp(dir * rcp, -8.0, 8.0) * uTexel;
    vec3 a = 0.5 * (texture(uSrc, vUV + dir * (1.0 / 3.0 - 0.5)).rgb + texture(uSrc, vUV + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 b = a * 0.5 + 0.25 * (texture(uSrc, vUV + dir * -0.5).rgb + texture(uSrc, vUV + dir * 0.5).rgb);
    float lb = dot(b, vec3(0.299, 0.587, 0.114));
    fragColor = vec4((lb < mn || lb > mx) ? a : b, 1.0);
}
)GLSL";

}  // namespace shaders
}  // namespace nl
