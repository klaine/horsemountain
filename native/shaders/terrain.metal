#include <metal_stdlib>
using namespace metal;

/*
 * Grand Horse Mountain — Native Apple Silicon Metal Shaders (Full Material Parity & Ultra+ Fidelity)
 *
 * Shared identically between macOS (Apple Silicon) and iOS (A/M-series GPUs):
 *   1. Sub-metre GPU CDLOD terrain (0.25m -> 0.5m -> 1m -> 2m -> 4m -> 8m -> 16m+)
 *      with bicubic Catmull-Rom snow interpolation, `worldSlope(y)` unsquashed cliffs, and `rockRiseAt` rib protrusion
 *   2. Exact port of `makeSnowMaterial` + `cragOf` from `src/render/siteMaterial.ts`:
 *        - `faceForm` 20m gullies & 7.3m ribs with snow settling in gullies
 *        - 20-step (Standard) / 32-step (Ultra+) triplanar POM rock raymarching + 5/8-step sun cleft self-shadowing
 *        - Dipping folded rock strata (`bedY`), bed ledges, `facetsBoth` 9.5m/28m rock slabs, `joint`, `stain`, snow dust
 *        - Cavity-sharpened `snowCover` + dark overhang `lipAo`
 *        - 3-scale wind-carved snow ripples + true 4.8m machine-aligned piste lanes & 6cm anti-aliased corduroy
 *        - Snow subsurface scattering (`snowSss`), snow-bounce light (`bounceOf`), twinkling 4cm `snowGlints`
 *        - `farCrowns` Voronoi distant tree canopies
 *   3. 2048x2048 Directional Sun Shadow Map (3x3 Standard / 5x5 Poisson Ultra+), Mountain Ridge Self-Shadows,
 *      Volumetric Sunlit Alpine Clouds + Drifting Cloud Shadows
 *   4. Instanced snow-laden conifers, frost-shattered snow-capped alpine boulders (`slopeRocks.ts`),
 *      piste poles & fluttering slalom gates, Threewaters village chalets with glowing windows,
 *      carved twin ski tracks, and snowfall/powder-spray particles
 */

struct FrameUniforms {
    float4x4 viewProj;
    float4x4 invViewProj;  // inverse viewProj for exact sky rays
    float4x4 shadowVP;
    float4 camPosTime;     // xyz = camera world pos, w = time_sec
    float4 sunDirMicro;    // xyz = sun dir, w = micro_detail (0 or 1)
    float4 snowMeta;       // x0, z0, inv_cell, pad
    float4 snowSize;       // nx, nz, 0, 0
    float4 nearMeta;       // x0, z0, inv_cell, pad
    float4 nearSize;       // nx, nz, 0, 0
    float4 farMeta;        // x0, z0, inv_cell, pad
    float4 farSize;        // nx, nz, 0, 0
    float4 pisteMeta;      // x0, z0, inv_cell, pad (2 m mask)
    float4 pisteSize;      // nx, nz, 0, 0
    float4 flags;          // x = lod_heatmap, y = fog_near, z = fog_far, w = patch_res
    float4 fxFlags;        // x = shadows_on, y = weather_on, z = cam_yaw, w = (unused: the low haze is measured from the sea)
    float4 matParams;      // x = squash_above, y = inv_squash_keep, z = ultra_materials, w = proj_scale_y
    float4 wxParams;       // x = night_amt, y = whiteout_amt, z = torch_on, w = dungeon_mode
    float4 torchPos;       // xyz = headlamp / torch world pos, w = torch_radius
    float4 roomCut;        // x = room_x, y = room_z, z = room_r (0 = off), w = room_cut_y
    float4 postParams;     // x = bloom_strength, y = hdr_mode (1 = linear HDR out), z = hurt_flash, w = pad
    float4 foldAB;         // x = from_k, y = from_c, z = to_k, w = to_c (`slopeInvert.ts`)
    float4 foldWave;       // x = center_x, y = center_z, z = front_radius, w = width
    float4 foldFx;         // x = seam_glow, y = invert_tinge, z = active(0/1), w = pad
    float4 dungeonLights[16]; // xyz = world pos, w = power (>0 warm firelight, <0 cool cyan glow)
    float4 giveA[8];       // trees bent aside (`giveWay`): xyz = foot or where its boughs are pushed, w = reach (<0 boughs, 0 none)
    float4 giveB[8];       // xy = lean (rad) or push (m) along x and z; whole: z = its height; boughs: zw = its foot
};

struct DynPropInstance {
    float x, y, z;
    float sx, sy, sz;
    float yaw, pitch;
    float r, g, b, emissive;
};

struct PostUniforms {
    float4   params0;      // x = bloom_strength, y = hurt_flash, z = night_amt, w = whiteout_amt
    float4   texelDir;     // x = blur_dx (or inv_w), y = blur_dy (or inv_h), z = threshold, w = exposure
    float4   params1;      // x = tonemap (0=ACES,1=AgX,2=Neutral), y = fxaa_on (0/1), z = taa_blend, w = blur_level (0..2)
    float4   blurParams;   // x = focus_dist, y = shutter, z = proj_near, w = proj_far
    float4x4 invViewProj;  // unjittered inverse view-projection for camera motion-blur reprojection
    float4x4 prevViewProj; // previous frame unjittered view-projection
};

struct FoeInstance {
    float x, y, z;
    float scale;
    float heading;
    float r, g, b;
    float hpFrac;
    float hitFlash;
    float locked;
    float kindF;
    float animPhase;
    float attackAnim;
    float deadT;
    float fallPitch;
};

struct OrbInstance {
    float x, y, z;
    float size;
    float r, g, b;
    float emissive;
};

struct CDLODPatch {
    float x0;
    float z0;
    float size;
    float lodLevel;
    float morphStart;
    float morphEnd;
    float pad0;
    float pad1;
};

struct TreeInstance {
    float x, y, z;
    float scale;
    float yaw;
    float tint;
    float lean;
    float pad;
};

struct BoulderInstance {
    float x, y, z;
    float sx, sy, sz;
    float yaw;
    float pitch;
};

struct PoleInstance {
    float x, y, z;
    float height;
    float r, g, b;
    float flagYaw;
};

struct GPUParticle {
    float x, y, z;
    float size;
    float alpha;
    float kind;
    float pad0, pad1;
};

struct PatchVertex {
    float2 gridPos [[attribute(0)]];
};

struct MeshVertex {
    float3 pos      [[attribute(0)]];
    float3 norm     [[attribute(1)]];
    float3 color    [[attribute(2)]];
    float  emissive [[attribute(3)]];
};

struct SkinVertex {
    float3 pos      [[attribute(0)]];
    float3 norm     [[attribute(1)]];
    float3 color    [[attribute(2)]];
    float  emissive [[attribute(3)]];
    float2 joints   [[attribute(4)]];
    float2 weights  [[attribute(5)]];
};

struct FoliageVertex {
    float3 pos   [[attribute(0)]];
    float3 norm  [[attribute(1)]];
    float3 color [[attribute(2)]];
    float2 uv    [[attribute(3)]];
    float  snow  [[attribute(4)]];
};

struct TrackVertex {
    float3 pos    [[attribute(0)]];
    float3 norm   [[attribute(1)]];
    float4 params [[attribute(2)]]; // x = age, y = side, z = skid, w = deep
    float2 across [[attribute(3)]];
};

struct IceVertex {
    float3 pos        [[attribute(0)]];
    float2 shoreRink  [[attribute(1)]]; // x = shore radial 0..1, y = rink normalized radius
};

struct SkierUniforms {
    float4x4 viewProj;
    float4x4 shadowVP;
    float4 posHeading;     // xyz = world pos, w = ski_yaw
    float4 sunDirSpeed;    // xyz = sunDir, w = speed
    float4 poseParams;     // x = lean, y = tuck, z = spin_rad, w = flip_rad
    float4 tintAlpha;      // rgb = tint, w = alpha (1 = solid, 0.48 = ghost)
    float4 groundNAbsorb;  // xyz = 3D snow normal, w = landing absorb crouch
    float4 extraPose;      // x = roll_rad (barrel roll), y = cork_rad (off-axis tilt), z = ragdoll_on, w = pitch_rad (air nose / butter)
};

/* ---------------- Exact Noise & Analytic Gradient Helpers (`siteMaterial.ts`) ---------------- */

/* (The browser's, `farHash` in `siteMaterial.ts`: by a sine, as it had been, no gully, ledge or drift lay as it does there, and past
 * some thousands of metres from the world's origin the sine of so great a number came out in rows.) */
static inline float farHash(float2 p) {
    float3 q = fract(float3(p.x, p.y, p.x) * 0.1031f);
    q += dot(q, q.yzx + 33.33f);
    return fract((q.x + q.y) * q.z);
}

static inline float hash31(float3 p, float3 k, float s) {
    return fract(sin(dot(p, k)) * s);
}

static inline float farNoise(float2 p) {
    float2 i = floor(p);
    float2 f = fract(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = farHash(i);
    float b = farHash(i + float2(1.0f, 0.0f));
    float c = farHash(i + float2(0.0f, 1.0f));
    float d = farHash(i + float2(1.0f, 1.0f));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

/* Value + analytic derivative (d/dx, d/dy) — matches `farNoiseBoth` in `siteMaterial.ts`. */
static inline float3 farNoiseBoth(float2 p) {
    float2 i = floor(p);
    float2 f = fract(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    float2 du = 6.0f * f * (1.0f - f);
    float a = farHash(i);
    float b = farHash(i + float2(1.0f, 0.0f));
    float c = farHash(i + float2(0.0f, 1.0f));
    float d = farHash(i + float2(1.0f, 1.0f));
    float v = mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
    float dx = du.x * mix(b - a, d - c, u.y);
    float dy = du.y * mix(c - a, d - b, u.x);
    return float3(v, dx, dy);
}

static inline float2 farNoiseSlope(float2 p) {
    return farNoiseBoth(p).yz;
}

static inline float fbm3(float2 p) {
    float s = 0.0f, a = 0.5f;
    float2x2 rot = float2x2(0.8f, 0.6f, -0.6f, 0.8f);
    for (int i = 0; i < 3; i++) {
        s += a * farNoise(p);
        p = rot * p * 2.03f + float2(17.1f, 31.7f);
        a *= 0.5f;
    }
    return s;
}

static inline float fbm4(float2 p) {
    float s = 0.0f, a = 0.5f;
    float2x2 rot = float2x2(0.8f, 0.6f, -0.6f, 0.8f);
    for (int i = 0; i < 4; i++) {
        s += a * farNoise(p);
        p = rot * p * 2.02f + float2(11.3f, 29.7f);
        a *= 0.5f;
    }
    return s;
}

/* Ridge/gully line with analytic gradient (`lineBoth` in `siteMaterial.ts`). */
static inline float3 lineBoth(float2 q) {
    float3 nb = farNoiseBoth(q);
    float t = nb.x * 2.0f - 1.0f;
    float r = sqrt(t * t + 0.0484f);
    float v = 1.0f - r + 0.22f;
    float dvdt = -t / r;
    float2 g = nb.yz * (4.0f * v * dvdt);
    return float3(v * v, g.x, g.y);
}

/* `faceForm(sx, y)`: 20 m gullies & 7.3 m ribs running down steep alpine rock faces. */
static inline float faceForm(float sx, float y) {
    float wv = farNoise(float2(sx / 37.0f, y / 61.0f) + 5.3f);
    float t1 = farNoise(float2(sx / 19.0f + wv * 1.6f, y / 48.0f) + 1.7f) * 2.0f - 1.0f;
    float v1 = 1.0f - sqrt(t1 * t1 + 0.0484f) + 0.22f;
    float t2 = farNoise(float2(sx / 7.3f + wv * 2.4f, y / 17.0f) + 8.2f) * 2.0f - 1.0f;
    float v2 = 1.0f - sqrt(t2 * t2 + 0.0484f) + 0.22f;
    return v1 * v1 * 0.8f + v2 * v2 * 0.5f;
}

/* Faceted Voronoi rock slabs (`facetsBoth` in `siteMaterial.ts`): returns (height, gradX, gradY, grooveDist). */
static inline float4 facetsBoth(float2 q, float tilt) {
    float2 i = floor(q);
    float2 f = fract(q);
    float best = -9.0f, next = -9.0f;
    float2 grad = float2(0.0f);
    for (int yy = -1; yy <= 1; yy++) {
        for (int xx = -1; xx <= 1; xx++) {
            float2 g = float2(float(xx), float(yy));
            float2 c = i + g;
            float2 d = f - g - (float2(farHash(c), farHash(c + float2(17.31f, 5.13f))) * 0.8f + 0.1f);
            float2 n = float2(farHash(c + 31.7f), farHash(c + float2(47.9f, 11.3f))) * 2.0f - 1.0f;
            float h = farHash(c + 5.1f) * 0.5f - dot(d, n) * tilt - dot(d, d) * 0.35f;
            if (h > best) {
                next = best;
                best = h;
                grad = -n * tilt - d * 0.7f;
            } else if (h > next) {
                next = h;
            }
        }
    }
    return float4(best, grad.x, grad.y, best - next);
}

/* Distant Voronoi tree canopy crowns (`farCrowns` in `siteMaterial.ts`). */
static inline float4 farCrowns(float2 p) {
    float2 i = floor(p);
    float2 f = fract(p);
    float best = 9.0f, id = 0.0f;
    float2 to = float2(0.0f);
    for (int yy = -1; yy <= 1; yy++) {
        for (int xx = -1; xx <= 1; xx++) {
            float2 g = float2(float(xx), float(yy));
            float h = farHash(i + g);
            float2 o = g + 0.1f + float2(h, fract(h * 57.31f)) * 0.8f - f;
            float d = dot(o, o) / (fract(h * 13.7f) * 0.22f + 0.3f);
            if (d < best) { best = d; to = o; id = h; }
        }
    }
    float h = max(0.0f, 1.0f - best);
    return float4(h, to * step(0.001f, h) * 2.4f, id);
}

/* Drifting cloud shadow transmittance on the terrain. */
static inline float sampleCloudLit(float2 worldXZ, float timeSec, float weatherOn) {
    if (weatherOn < 0.5f) return 1.0f;
    float2 uv = worldXZ * 0.00055f + float2(timeSec * 0.0065f, timeSec * 0.0032f);
    float c = fbm3(uv);
    float shade = smoothstep(0.46f, 0.72f, c);
    return 1.0f - shade * 0.34f;
}

/* three.js's own `ACESFilmicToneMapping` (`ToneMappingFunctions` in `three/tsl`), as the browser draws the scene: Hill's fit of ACES's
 * RRT and ODT between its input and output matrices, the exposure divided by 0.6 first. (Narkowicz's shorter fit had stood here,
 * which leaves out the matrices: its midtones darker and its colours richer than the browser's.) */
static inline float3 rrtAndOdtFit(float3 v) {
    float3 a = v * (v + 0.0245786f) - 0.000090537f;
    float3 b = v * (0.983729f * v + 0.4329510f) + 0.238081f;
    return a / b;
}

static inline float3 acesFilm(float3 x) {
    const float3x3 inMat  = float3x3(float3(0.59719f, 0.07600f, 0.02840f),
                                     float3(0.35458f, 0.90834f, 0.13383f),
                                     float3(0.04823f, 0.01566f, 0.83777f));
    const float3x3 outMat = float3x3(float3( 1.60475f, -0.10208f, -0.00327f),
                                     float3(-0.53108f,  1.10813f, -0.07276f),
                                     float3(-0.07367f, -0.00605f,  1.07602f));
    return saturate(outMat * rrtAndOdtFit(inMat * (x / 0.6f)));
}

/* Linear light to the screen's sRGB, as the browser's renderer writes it (`outputColorSpace = SRGBColorSpace`). The drawable is plain
 * BGRA8 (and the swap chain on Windows), which the display reads as sRGB: written as it was, linear, every tone between black and white
 * came out darker and richer than the browser's, the sky a deep blue and snow in shade ink-blue. */
static inline float3 linearToSrgb(float3 c) {
    c = saturate(c);
    return select(1.055f * pow(c, float3(1.0f / 2.4f)) - 0.055f, c * 12.92f, c <= float3(0.0031308f));
}

static inline float3 srgbToLinear(float3 c) {
    c = max(c, float3(0.0f));
    return select(pow((c + 0.055f) / 1.055f, float3(2.4f)), c / 12.92f, c <= float3(0.04045f));
}

static inline float3 maybeToneMap(float3 c, constant FrameUniforms &u) {
    /* (Drawn straight to the screen, with no post chain after it (the iPhone's), tone-mapped and encoded here, at the browser's exposure.) */
    return (u.postParams.y > 0.5f) ? max(c, float3(0.0f)) : linearToSrgb(acesFilm(max(c, float3(0.0f)) * 1.02f));
}

/* Directional Sun Shadow Map: 3x3 PCF (Standard) or 16-tap rotated Poisson disk PCF (Ultra+). */
static inline float sampleSunShadow(depth2d<float, access::sample> shadowMap,
                                    float4x4 shadowVP,
                                    float3 worldPos,
                                    float3 worldNormal,
                                    float3 sunDir,
                                    float shadowsOn,
                                    bool ultra) {
    if (shadowsOn < 0.5f) return 1.0f;
    float3 biased = worldPos + worldNormal * 0.26f + sunDir * 0.16f;
    float4 sc = shadowVP * float4(biased, 1.0f);
    float3 ndc = sc.xyz / max(sc.w, 1e-5f);
    float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
    if (uv.x <= 0.02f || uv.x >= 0.98f || uv.y <= 0.02f || uv.y >= 0.98f || ndc.z <= 0.0f || ndc.z >= 1.0f) {
        return 1.0f;
    }

    constexpr sampler sCmp(filter::linear, compare_func::less_equal, address::clamp_to_edge);
    float2 texel = float2(1.0f / 2048.0f);
    float pcf = 1.0f;

    if (ultra) {
        const float2 poisson[16] = {
            float2(-0.94201624f, -0.39906216f), float2( 0.94558609f, -0.76890725f),
            float2(-0.09418410f, -0.92938870f), float2( 0.34495938f,  0.29387760f),
            float2(-0.91588581f,  0.45771432f), float2(-0.81544232f, -0.87912464f),
            float2(-0.38277543f,  0.27676845f), float2( 0.97484398f,  0.75648379f),
            float2( 0.44323325f, -0.97511554f), float2( 0.53742981f, -0.47373420f),
            float2(-0.26496911f, -0.41893023f), float2( 0.79197514f,  0.19090188f),
            float2(-0.24188840f,  0.99706507f), float2(-0.81409955f,  0.91437590f),
            float2( 0.19984126f,  0.78641367f), float2( 0.14383161f, -0.14100790f)
        };
        float ang = farHash(floor(worldPos.xz * 4.0f)) * 6.2831853f;
        float ca = cos(ang), sa = sin(ang);
        float2x2 rot = float2x2(ca, sa, -sa, ca);
        float acc = 0.0f;
        for (int i = 0; i < 16; i++) {
            float2 off = (rot * poisson[i]) * texel * 1.9f;
            acc += shadowMap.sample_compare(sCmp, uv + off, ndc.z - 0.00055f);
        }
        pcf = acc * (1.0f / 16.0f);
    } else {
        float acc = 0.0f;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                acc += shadowMap.sample_compare(sCmp, uv + float2(dx, dy) * texel, ndc.z - 0.0006f);
            }
        }
        pcf = acc * (1.0f / 9.0f);
    }

    float edge = min(min(uv.x, 1.0f - uv.x), min(uv.y, 1.0f - uv.y));
    return mix(1.0f, pcf, smoothstep(0.02f, 0.10f, edge));
}

/* ---------------- NaN-Safe Heightmap & Mask Sampling ---------------- */

static inline bool sampleGridBilinear(texture2d<float, access::read> tex,
                                      float4 meta, float4 sz,
                                      float2 xz, thread float &outH) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 0.0f || fz < 0.0f || fx > sz.x - 1.001f || fz > sz.y - 1.001f) return false;
    uint ix = min(uint(fx), uint(sz.x) - 2u);
    uint iz = min(uint(fz), uint(sz.y) - 2u);
    float tx = fx - float(ix);
    float tz = fz - float(iz);
    float h00 = tex.read(uint2(ix,      iz     )).r;
    float h10 = tex.read(uint2(ix + 1u, iz     )).r;
    float h01 = tex.read(uint2(ix,      iz + 1u)).r;
    float h11 = tex.read(uint2(ix + 1u, iz + 1u)).r;
    if (isnan(h00) || isnan(h10) || isnan(h01) || isnan(h11)) return false;
    outH = mix(mix(h00, h10, tx), mix(h01, h11, tx), tz);
    return true;
}

static inline float catmullRom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t, t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

static inline bool sampleGridBicubic(texture2d<float, access::read> tex,
                                     float4 meta, float4 sz,
                                     float2 xz, thread float &outH) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 1.0f || fz < 1.0f || fx > sz.x - 2.001f || fz > sz.y - 2.001f) {
        return sampleGridBilinear(tex, meta, sz, xz, outH);
    }
    int ix = int(floor(fx)), iz = int(floor(fz));
    float tx = fx - float(ix), tz = fz - float(iz);
    float rows[4];
    for (int j = 0; j < 4; j++) {
        uint rz = uint(iz - 1 + j);
        float c0 = tex.read(uint2(uint(ix - 1), rz)).r;
        float c1 = tex.read(uint2(uint(ix),     rz)).r;
        float c2 = tex.read(uint2(uint(ix + 1), rz)).r;
        float c3 = tex.read(uint2(uint(ix + 2), rz)).r;
        if (isnan(c0) || isnan(c1) || isnan(c2) || isnan(c3)) {
            return sampleGridBilinear(tex, meta, sz, xz, outH);
        }
        rows[j] = catmullRom(c0, c1, c2, c3, tx);
    }
    outH = catmullRom(rows[0], rows[1], rows[2], rows[3], tz);
    return true;
}

static inline float sampleMaskR8(texture2d<float, access::read> tex,
                                 float4 meta, float4 sz, float2 xz, float fallback) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 0.0f || fz < 0.0f || fx > sz.x - 1.001f || fz > sz.y - 1.001f) return fallback;
    uint ix = min(uint(fx), uint(sz.x) - 2u);
    uint iz = min(uint(fz), uint(sz.y) - 2u);
    float tx = fx - float(ix), tz = fz - float(iz);
    float m00 = tex.read(uint2(ix, iz)).r;
    float m10 = tex.read(uint2(ix + 1u, iz)).r;
    float m01 = tex.read(uint2(ix, iz + 1u)).r;
    float m11 = tex.read(uint2(ix + 1u, iz + 1u)).r;
    return mix(mix(m00, m10, tx), mix(m01, m11, tx), tz);
}

static inline float4 samplePisteRGBA(texture2d<float, access::read> tex,
                                     float4 meta, float4 sz, float2 xz) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 0.0f || fz < 0.0f || fx > sz.x - 1.001f || fz > sz.y - 1.001f) {
        return float4(0.0f, 0.5f, 1.0f, 0.0f);
    }
    uint ix = min(uint(fx), uint(sz.x) - 2u);
    uint iz = min(uint(fz), uint(sz.y) - 2u);
    float tx = fx - float(ix), tz = fz - float(iz);
    float4 c00 = tex.read(uint2(ix, iz));
    float4 c10 = tex.read(uint2(ix + 1u, iz));
    float4 c01 = tex.read(uint2(ix, iz + 1u));
    float4 c11 = tex.read(uint2(ix + 1u, iz + 1u));
    return mix(mix(c00, c10, tx), mix(c01, c11, tx), tz);
}

static inline float sampleHeight3Tier(texture2d<float, access::read> snowTex,
                                      texture2d<float, access::read> nearTex,
                                      texture2d<float, access::read> farTex,
                                      constant FrameUniforms &u,
                                      float2 xz,
                                      bool useBicubic,
                                      thread float &tierOut) {
    float h = 0.0f;
    if (useBicubic ? sampleGridBicubic(snowTex, u.snowMeta, u.snowSize, xz, h)
                   : sampleGridBilinear(snowTex, u.snowMeta, u.snowSize, xz, h)) {
        tierOut = 0.0f;
        return h;
    }
    if (sampleGridBilinear(nearTex, u.nearMeta, u.nearSize, xz, h)) {
        tierOut = 1.0f;
        return h;
    }
    if (sampleGridBilinear(farTex, u.farMeta, u.farSize, xz, h)) {
        tierOut = 2.0f;
        return h;
    }
    float2 clamped = clamp(xz, u.farMeta.xy, u.farMeta.xy + (u.farSize.xy - 2.0f) / u.farMeta.z);
    sampleGridBilinear(farTex, u.farMeta, u.farSize, clamped, h);
    tierOut = 2.0f;
    return h;
}

static inline float sampleRidgeLit(texture2d<float, access::read> ridgeNear,
                                   texture2d<float, access::read> ridgeFar,
                                   constant FrameUniforms &u,
                                   float2 xz) {
    if (u.fxFlags.x < 0.5f) return 1.0f;
    float fx = (xz.x - u.nearMeta.x) * u.nearMeta.z;
    float fz = (xz.y - u.nearMeta.y) * u.nearMeta.z;
    if (fx >= 2.0f && fz >= 2.0f && fx <= u.nearSize.x - 3.0f && fz <= u.nearSize.y - 3.0f) {
        return sampleMaskR8(ridgeNear, u.nearMeta, u.nearSize, xz, 1.0f);
    }
    return sampleMaskR8(ridgeFar, u.farMeta, u.farSize, xz, 1.0f);
}

/* How low the sun stands (`lowSun` in `game/slopeSky.ts`): 0 by day, 1 at evening. */
static inline float lowSunOf(float3 sunDir) { return 1.0f - smoothstep(0.33f, 0.46f, sunDir.y); }

/* `skyAt(dir, disc)` in `game/slope.ts`: `clearSky` in `game/slopeSky.ts` (what the air along the way looked scatters), or the weather's grey. */
static inline float3 browserSkyAt(float3 dir, float3 sunDir, float overAmt, float nightAmt, bool disc) {
    const float3 AIR_UP = float3(0.07f, 0.16f, 0.38f);
    float h = saturate(dir.y);
    float c = dot(dir, sunDir);
    float toSun = max(c, 0.0f);
    float air = 1.0f / (h * 0.97f + 0.035f);
    float3 blue = AIR_UP * air;
    float dust = air * 0.018f;
    float glow = pow(toSun, 5.0f) * 0.9f + pow(toSun, 40.0f) * 3.2f + 0.55f;
    float3 from = (blue * ((c * c + 1.0f) * 0.75f) + float3(1.0f, 0.92f, 0.80f) * (dust * glow)) / (blue + dust);
    float3 clearSky = from * (1.0f - exp(-(blue + dust))) * float3(0.78f, 0.89f, 1.04f) * 0.64f;
    /* (`lowTint` there: gold low down toward a low sun, a deeper blue overhead.) */
    float lowNear = pow(1.0f - h, 5.0f) * (toSun * toSun * 0.75f + 0.25f);
    clearSky *= mix(float3(1.0f), mix(float3(0.80f, 0.84f, 0.94f), float3(1.42f, 0.92f, 0.56f), lowNear), lowSunOf(sunDir));
    float3 greySky  = mix(float3(0.50f, 0.53f, 0.58f), float3(0.58f, 0.61f, 0.65f), pow(1.0f - h, 3.0f));
    float3 col = mix(clearSky, greySky, overAmt) * mix(1.0f, 0.04f, nightAmt)
               + float3(0.003f, 0.006f, 0.016f) * nightAmt;
    if (disc) {
        float open = 1.0f - overAmt;
        open = open * open * open * open;
        col += float3(1.0f, 0.93f, 0.80f) * (smoothstep(0.99988f, 0.99995f, toSun) * 30.0f + pow(toSun, 900.0f) * 1.6f)
             * open * mix(1.0f, 0.30f, nightAmt);
    }
    return col;
}

/* The haze (`scene.fogNode` in `game/slope.ts`): the land's own (`land.fog`, sent as fogNear and fogFar: 3000 to 11000 m) or the
 * weather's, the nearer of the two as `stepWeather` takes them (`WEATHER`: falling snow 30 to 1300 m, a whiteout 2 to 85 m), eased in
 * as three's `rangeFogFactor` is; and with it the haze lying in the low ground (`lowHaze`), thickest near the sea. Both by the depth
 * along the view, `positionView.z` there: the w of a perspective projection, here. */
static inline float3 applyAlpineFog(float3 lit, float3 worldPos, constant FrameUniforms &u) {
    float3 sunDir = normalize(u.sunDirMicro.xyz);
    float nightAmt = u.wxParams.x;
    float3 viewVec = worldPos - u.camPosTime.xyz;
    float depth = max((u.viewProj * float4(worldPos, 1.0f)).w, 0.0f);
    float3 level = normalize(float3(viewVec.x, 0.0f, viewVec.z) + float3(1e-4f, 0.0f, 0.0f));

    float over  = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float white = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float fn = min(u.flags.y, mix(mix(1e6f, 30.0f, over), 2.0f, white));
    float ff = min(u.flags.z, mix(mix(1e6f, 1300.0f, over), 85.0f, white));
    float distFog = smoothstep(fn, max(ff, fn + 1.0f), depth);
    /* (Measured from the sea, `max(positionWorld.y, 0)`, not from the valley's floor: from there it had been some five times as thick.) */
    float lowHaze = 1.0f - exp(-(depth / 5000.0f) * exp(-max(worldPos.y, 0.0f) / 140.0f));
    /* And the air between (`airThrough` in `game/slopeSky.ts`), which takes the blue out of its light first: each range bluer than the last. */
    float3 through = exp(float3(0.42e-4f, 0.72e-4f, 1.25e-4f) * -depth) * ((1.0f - distFog) * (1.0f - lowHaze));

    float3 fogColor = browserSkyAt(normalize(float3(level.x, 0.03f, level.z)), sunDir, max(over * 0.9f, white), nightAmt, false);
    return mix(fogColor, lit, saturate(through));
}

/*
 * The browser's lights as its materials take them (`game/slope.ts`): the sun, 0xfff0dd at 4.6 (by night the moon, 0.62, 0.74, 1),
 * and `WEATHER`'s share of it; the sky's light that the land's own snow and rock keep for themselves (`SKY_LIGHT`, `uFallback` in
 * `siteMaterial.ts`), and the snow's thrown back onto what faces down (`uBounce`, `BOUNCE_SHARE`); and for everything else, the
 * HemisphereLight 0xc2d6ff over 0xfff4e8 x 1.8 and the sky's synthesized picture at 0.55 (`IBL_STRENGTH`). All linear, and divided by
 * pi as three's Lambert takes a light, so that a surface's light is `albedo * (sun * N.L + sky)` here as there. (Each shader had kept
 * numbers of its own, tuned by eye to a screen that was never encoded: the sun half as bright again and nearly white, the shade bluer.)
 */
struct BrowserLight {
    float3 sun;                  // the sun's (or the moon's) light on a surface facing it
    float3 land;                 // the sky's light on level snow and rock
    float3 bounce;               // the snow's light on what faces straight down
    float3 hemiSky, hemiGround;  // the HemisphereLight, facing up and facing down
    float3 envUp, envDown;       // the sky's picture's light, facing up and facing down
};

static inline BrowserLight browserLightOf(constant FrameUniforms &u) {
    const float INV_PI = 0.318309886f;
    const float SUN_POWER = 4.6f;   /* `SUN_POWER` in `game/slope.ts` */
    float night = u.wxParams.x;
    float over  = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float white = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float low   = lowSunOf(normalize(u.sunDirMicro.xyz)) * (1.0f - night);   /* evening (`WEATHER.evening`) */
    float wSun  = mix(mix(mix(1.0f + 0.05f * low, 0.16f, over), 0.05f, white), 0.075f, night);
    float wSky  = mix(mix(mix(1.0f - 0.2f * low, 1.60f, over), 1.70f, white), 0.11f, night);
    float overB = max(over * 0.9f, white);
    float3 sunCol = mix(mix(float3(1.0f, 0.871f, 0.723f), float3(1.0f, 0.72f, 0.46f), low), float3(0.62f, 0.74f, 1.0f), night);
    float sunUp = max(normalize(u.sunDirMicro.xyz).y, 0.0f);
    BrowserLight b;
    b.sun = sunCol * (SUN_POWER * wSun * INV_PI);
    b.land = mix(float3(0.47f, 0.61f, 0.92f), float3(1.05f, 1.08f, 1.15f), overB) * ((1.0f - 0.72f * night) * (1.0f - 0.12f * low) * INV_PI);
    b.bounce = (float3(0.47f, 0.61f, 0.92f) * wSky + sunCol * (SUN_POWER * wSun * sunUp)) * (0.8f * 0.35f * INV_PI);
    b.hemiSky = mix(float3(0.539f, 0.672f, 1.0f), float3(0.9f, 0.92f, 0.96f), overB) * (wSky * INV_PI);
    /* Weather-aware underside snow bounce and analytic sky IBL: cool under overcast clouds, deep indigo moonlight at night. */
    float3 groundCol = mix(mix(float3(1.8f, 1.629f, 1.452f), float3(1.58f, 1.64f, 1.73f), overB), float3(0.24f, 0.32f, 0.48f), night);
    b.hemiGround = groundCol * (wSky * INV_PI);
    float env = 0.55f * min(1.15f, wSky);
    float3 envUpCol = mix(mix(mix(float3(0.176f, 0.351f, 0.734f), float3(0.135f, 0.29f, 0.69f), low), float3(0.68f, 0.72f, 0.79f), overB), float3(0.04f, 0.06f, 0.14f), night);
    float3 envDnCol = mix(mix(mix(float3(0.80f, 0.85f, 0.92f), float3(0.59f, 0.53f, 0.55f), low), float3(0.62f, 0.65f, 0.72f), overB), float3(0.06f, 0.08f, 0.13f), night);
    b.envUp = envUpCol * env;
    b.envDown = envDnCol * env;
    return b;
}

/* The sky's and the snow's light on the land's own snow and rock, facing `ny` up (`irradianceOf` and `bounceOf` in `siteMaterial.ts`). */
static inline float3 landSkyLight(BrowserLight b, float ny) {
    return b.land * (0.55f + 0.45f * ny) + b.bounce * saturate(0.5f - 0.5f * ny);
}

/* The HemisphereLight's and the sky's picture's light on anything else (the riders, the trees, the props), facing `ny` up. */
static inline float3 actorSkyLight(BrowserLight b, float ny) {
    float k = saturate(ny * 0.5f + 0.5f);
    return mix(b.hemiGround, b.hemiSky, k) + mix(b.envDown, b.envUp, k);
}

/* Warm dynamic headlamp / dungeon torch light */
static inline float3 evalTorchLight(float3 worldPos, float3 N, constant FrameUniforms &u) {
    if (u.wxParams.z < 0.05f) return float3(0.0f);
    float3 d = u.torchPos.xyz - worldPos;
    float dist = length(d);
    float rad = max(u.torchPos.w, 12.0f);
    float att = saturate(1.0f - dist / rad);
    att = att * att;
    float ndl = max(dot(N, d / max(dist, 1e-4f)), 0.18f);
    float flicker = 0.94f + 0.06f * sin(u.camPosTime.w * 13.0f + worldPos.x * 0.4f);
    return float3(1.85f, 1.32f, 0.72f) * (att * ndl * u.wxParams.z * flicker);
}

/* ---------------- Snow Glints (`snowGlints` in `siteMaterial.ts`) ---------------- */

/* A grain's cell, told apart from its neighbours by numbers no larger than five hundred: the sine of one some hundreds of thousands
 * large, as they are so far from the world's origin, comes out nearly alike along whole rows, and the grains lay in lines. */
static inline float3 glintCell(float3 p) { float3 c = floor(p); return c - 512.0f * floor(c / 512.0f); }
/* How much of the sun a grain flashes with, so much of it reaching the ground: none in the edges of a shadow, where a little does, and
 * so bright a thing showed as on open snow. */
static inline float glintSun(float sunVis) { return sunVis * smoothstep(0.45f, 0.9f, sunVis); }
/* The sun off a grain, within some three degrees (`glintFlash` in `siteMaterial.ts`). (Within twice that, as it had been, four times
 * as many flashed at once, and the snow was peppered with white specks. Half as bright as there: here nothing smooths them after.) */
static inline float glintFlash(float3 facet, float3 L, float3 H, float amount) {
    return min(pow(max(dot(facet, H), 0.0f), 400.0f) * max(dot(facet, L), 0.0f) * amount * 26.0f, 17.0f) / 3.14159265f;
}

static inline float3 computeSnowGlint(float3 worldPos, float3 N, float3 L, float3 V, float dist, float share, bool ultra) {
    if (share < 0.01f || dist > 28.0f) return float3(0.0f);
    float3 P = worldPos * 48.0f;
    float3 cell = glintCell(P);
    float spot = 1.0f - smoothstep(0.13f, 0.34f, length(fract(P) - 0.5f));
    float amount = step(1.0f - share, hash31(cell, float3(12.9898f, 78.233f, 37.719f), 43758.5453f))
                 * spot * (1.0f - smoothstep(7.0f, 17.0f, dist));
    float3 lean = float3(hash31(cell, float3(39.3468f, 11.135f, 83.155f), 24634.6345f) - 0.5f,
                         0.0f,
                         hash31(cell, float3(73.156f, 52.235f, 9.151f), 43758.5453f) - 0.5f) * 4.2f;
    float3 facet = normalize(N + lean);
    float3 H = normalize(L + V);
    float h1 = hash31(cell, float3(91.7f, 23.4f, 61.9f), 19283.7f) * 6.2831853f;
    float3 prism1 = mix(float3(1.0f), 1.0f + 0.26f * cos(h1 + float3(0.0f, 2.094395f, 4.18879f)), 0.55f);
    float3 flash = prism1 * glintFlash(facet, L, H, amount);

    /* Ultra+ adds a second finer 48-cell diamond ice crystal shimmer right near the skis */
    if (ultra && dist < 14.0f) {
        float3 P2 = worldPos * 48.0f + 13.7f;
        float3 c2 = glintCell(P2);
        float sp2 = 1.0f - smoothstep(0.10f, 0.30f, length(fract(P2) - 0.5f));
        float am2 = step(1.0f - share * 0.3f, hash31(c2, float3(19.19f, 91.37f, 47.11f), 29183.123f))
                  * sp2 * (1.0f - smoothstep(5.0f, 14.0f, dist));
        float3 ln2 = float3(hash31(c2, float3(51.2f, 17.8f, 73.1f), 19283.4f) - 0.5f, 0.0f,
                            hash31(c2, float3(83.4f, 29.1f, 41.7f), 31721.9f) - 0.5f) * 4.5f;
        float h2 = hash31(c2, float3(67.3f, 31.9f, 17.4f), 27193.5f) * 6.2831853f;
        float3 prism2 = mix(float3(1.0f), 1.0f + 0.26f * cos(h2 + float3(0.0f, 2.094395f, 4.18879f)), 0.55f);
        flash += prism2 * glintFlash(normalize(N + ln2), L, H, am2);
    }
    return flash;
}

/* ---------------- 1. Sub-Metre CDLOD Terrain Shaders (Full `makeSnowMaterial` + `cragOf`) ---------------- */

struct TerrainOut {
    float4 position [[position]];
    float3 worldPos;
    float3 worldNormal;  // unsquashed normal (`worldSlope`) for rock/snow & lighting
    float  lie;          // actual drawn geometry flatness (`lies` in `slopeLand.ts`)
    float  lodLevel;
    float  morphK;
    float3 groomWay;     // x = groom (0..1), y = metres across the line, z = metres down it
    float  ridgeLit;
    float  forestCov;
    float  hollow;       // how much of a gully it lies in (near, 0..1, over eight metres; on the far land -1..1, over its grid's)
    float  farLand;      // 1 where the far grid gives the height: the country, by the browser's `makeFarMaterial`
};

/* What the rule for where snow lies begins from: 0.75, and 0.19 more for the metre more of it (`HM_SNOW_DEEPER`; `uSnow` in the browser). */
constant float SNOW_LIES = 0.94f;

/* The wind's small drifts, a hand high, near the eye. (The rock standing out of the snow is laid in the land itself: `raise_rock` in
 * `hm_world.c`. Raised here, at each point by itself, it was spikes.) */
static inline float terrainDisplaceDelta(float2 xz, float groom, float dist, constant FrameUniforms &u) {
    float microWeight = (1.0f - smoothstep(22.0f, 120.0f, dist)) * (u.matParams.z > 0.5f ? 1.25f : 0.85f);
    float drift = (fbm3(xz * float2(0.08f, 0.28f)) - 0.5f) * 0.24f;
    float fine  = (fbm3(xz * 0.42f) - 0.5f) * 0.12f;
    return (drift + fine) * microWeight * (1.0f - groom);
}

vertex float4 terrain_shadow_vertex(PatchVertex in [[stage_in]],
                                     uint instanceId [[instance_id]],
                                     constant FrameUniforms &u [[buffer(1)]],
                                     const device CDLODPatch *patches [[buffer(2)]],
                                     texture2d<float, access::read> snowTex  [[texture(0)]],
                                     texture2d<float, access::read> nearTex  [[texture(1)]],
                                     texture2d<float, access::read> farTex   [[texture(2)]],
                                     texture2d<float, access::read> pisteTex [[texture(3)]]) {
    CDLODPatch p = patches[instanceId];
    float cellStep = p.size / u.flags.w;
    float2 farMin = u.farMeta.xy;
    float2 farMax = u.farMeta.xy + (u.farSize.xy - 2.0f) / u.farMeta.z;

    float2 g = in.gridPos;
    float2 wxz = clamp(float2(p.x0 + g.x * cellStep, p.z0 + g.y * cellStep), farMin, farMax);
    float tier = 0.0f;
    bool subMetreBicubic = (p.lodLevel <= 1.5f && u.sunDirMicro.w > 0.5f);
    float wy = sampleHeight3Tier(snowTex, nearTex, farTex, u, wxz, false, tier);
    float dist = length(float3(wxz.x, wy, wxz.y) - u.camPosTime.xyz);
    float morphK = saturate((dist - p.morphStart) / max(1.0f, p.morphEnd - p.morphStart));

    float2 fracPart = fract(g * 0.5f) * 2.0f;
    float2 morphedXZ = clamp(float2(p.x0 + (g.x - fracPart.x * morphK) * cellStep,
                                    p.z0 + (g.y - fracPart.y * morphK) * cellStep), farMin, farMax);
    float morphedY = sampleHeight3Tier(snowTex, nearTex, farTex, u, morphedXZ, subMetreBicubic, tier);
    float4 pRGBA = samplePisteRGBA(pisteTex, u.pisteMeta, u.pisteSize, morphedXZ);
    float groom = pRGBA.r;

    if (u.sunDirMicro.w > 0.5f && groom < 0.05f && dist < 120.0f) morphedY += terrainDisplaceDelta(morphedXZ, groom, dist, u);

    if (u.foldFx.z > 0.5f) {
        float fd = length(morphedXZ - u.foldWave.xy);
        float fw = max(u.foldWave.w, 1.0f);
        float fk = 1.0f - smoothstep(u.foldWave.z - fw, u.foldWave.z, fd);
        morphedY = mix(u.foldAB.x * morphedY + u.foldAB.y, u.foldAB.z * morphedY + u.foldAB.w, fk);
    }

    return u.shadowVP * float4(morphedXZ.x, morphedY, morphedXZ.y, 1.0f);
}

vertex TerrainOut terrain_vertex(PatchVertex in [[stage_in]],
                                 uint instanceId [[instance_id]],
                                 constant FrameUniforms &u [[buffer(1)]],
                                 const device CDLODPatch *patches [[buffer(2)]],
                                 texture2d<float, access::read> snowTex   [[texture(0)]],
                                 texture2d<float, access::read> nearTex   [[texture(1)]],
                                 texture2d<float, access::read> farTex    [[texture(2)]],
                                 texture2d<float, access::read> pisteTex  [[texture(3)]],
                                 texture2d<float, access::read> ridgeNear [[texture(4)]],
                                 texture2d<float, access::read> ridgeFar  [[texture(5)]],
                                 texture2d<float, access::read> coverTex  [[texture(6)]]) {
    CDLODPatch p = patches[instanceId];
    float patchRes = u.flags.w; // 64.0
    float cellStep = p.size / patchRes;

    float2 farMin = u.farMeta.xy;
    float2 farMax = u.farMeta.xy + (u.farSize.xy - 2.0f) / u.farMeta.z;

    float2 g = in.gridPos;
    float2 wxz = clamp(float2(p.x0 + g.x * cellStep, p.z0 + g.y * cellStep), farMin, farMax);

    float tier = 0.0f;
    bool subMetreBicubic = (p.lodLevel <= 1.5f && u.sunDirMicro.w > 0.5f);
    float wy = sampleHeight3Tier(snowTex, nearTex, farTex, u, wxz, false, tier);

    float dist = length(float3(wxz.x, wy, wxz.y) - u.camPosTime.xyz);
    float morphK = saturate((dist - p.morphStart) / max(1.0f, p.morphEnd - p.morphStart));

    /* Crack-free CDLOD vertex morphing onto even parent lattice */
    float2 fracPart = fract(g * 0.5f) * 2.0f;
    float2 morphedG = g - fracPart * morphK;
    float2 morphedXZ = clamp(float2(p.x0 + morphedG.x * cellStep, p.z0 + morphedG.y * cellStep), farMin, farMax);

    float morphedY = sampleHeight3Tier(snowTex, nearTex, farTex, u, morphedXZ, subMetreBicubic, tier);
    float4 pRGBA = samplePisteRGBA(pisteTex, u.pisteMeta, u.pisteSize, morphedXZ);
    float groom = pRGBA.r;
    /* How far across the run's line and how far down it, in metres (`hm_slice_build_piste_mask`) */
    float2 pLine = float2((pRGBA.g - 0.5f) * 128.0f, pRGBA.b * 8192.0f);

    /* Central-difference slope matching `slopeLand.ts` `nrm()` + `worldSlope(y)`. (Over no less than the cell of the grid it is read
     * from: within one, the slope is the cell's own from edge to edge, and a face was lit in flat squares. And over two of them about
     * the pistes, as snow lies on a slope and not on each knob of it.) */
    float eps = max(clamp(cellStep * 0.9f, 1.5f, 16.0f), tier > 1.5f ? 1.0f / u.farMeta.z : tier > 0.5f ? 2.0f / u.nearMeta.z : 0.0f);
    float farLand = step(1.5f, tier);
    float tDummy = 0.0f;
    float hL = sampleHeight3Tier(snowTex, nearTex, farTex, u, morphedXZ - float2(eps, 0.0f), false, tDummy);
    float hR = sampleHeight3Tier(snowTex, nearTex, farTex, u, morphedXZ + float2(eps, 0.0f), false, tDummy);
    float hD = sampleHeight3Tier(snowTex, nearTex, farTex, u, morphedXZ - float2(0.0f, eps), false, tDummy);
    float hU = sampleHeight3Tier(snowTex, nearTex, farTex, u, morphedXZ + float2(0.0f, eps), false, tDummy);

    float gx = (hR - hL) / (2.0f * eps);
    float gz = (hU - hD) / (2.0f * eps);
    float lie = 1.0f / sqrt(gx * gx + 1.0f + gz * gz);

    /* Unsquash off-piste slopes above `squash_above` (300 m) — exact port of `worldSlope(y)` in `slopeLand.ts`! */
    float kWorld = (morphedY > u.matParams.x) ? u.matParams.y : 1.0f;
    float slopeScale = mix(kWorld, 1.0f, smoothstep(0.35f, 0.65f, groom));
    float wgx = gx * slopeScale;
    float wgz = gz * slopeScale;
    float3 baseWorldN = normalize(float3(-wgx, 1.0f, -wgz));

    /* How much of a gully it lies in, as the browser has it: over eight metres about the pistes, over the grid's own cell on the far
     * land. (Over the step to the next point, on land carved at two metres, it was each point's own roughness, and the snow it
     * gathers lay in scraps. And only where the ground is steep enough for rock to show: gentler, it is all snow whatever the gully.) */
    float hollow = 0.0f;
    if (farLand > 0.5f) {
        hollow = clamp((((hL + hR + hD + hU) * 0.25f) - morphedY) / eps * 9.0f, -1.0f, 1.0f);
    } else if (baseWorldN.y < 0.97f && groom < 0.95f) {
        /* (Of the grid's own points, about the one nearest: five reads, where between its points it would be five times as many.) */
        int n = int(8.0f * u.nearMeta.z + 0.5f);
        int2 c = int2((morphedXZ - u.nearMeta.xy) * u.nearMeta.z + 0.5f);
        if (c.x >= n && c.y >= n && c.x + n < int(u.nearSize.x) && c.y + n < int(u.nearSize.y)) {
            float at = nearTex.read(uint2(c)).r;
            float around = nearTex.read(uint2(c - int2(n, 0))).r + nearTex.read(uint2(c + int2(n, 0))).r
                         + nearTex.read(uint2(c - int2(0, n))).r + nearTex.read(uint2(c + int2(0, n))).r;
            float in8 = (around * 0.25f - at) / 8.0f * 6.0f;
            /* (Where the grid has no land, there is no number.) */
            if (!isnan(in8)) hollow = clamp(in8, 0.0f, 1.0f) * smoothstep(0.97f, 0.92f, baseWorldN.y);
        }
    }

    /* The wind's drifts near the eye, and the way the snow faces on them. */
    float3 worldNormal = baseWorldN;
    if (u.sunDirMicro.w > 0.5f && groom < 0.05f && dist < 120.0f) {
        float epsD = clamp(cellStep, 0.75f, 4.0f);
        float dispC = terrainDisplaceDelta(morphedXZ, groom, dist, u);
        float dgx = (terrainDisplaceDelta(morphedXZ + float2(epsD, 0.0f), groom, dist, u) - dispC) / epsD;
        float dgz = (terrainDisplaceDelta(morphedXZ + float2(0.0f, epsD), groom, dist, u) - dispC) / epsD;
        worldNormal = normalize(float3(-(wgx + dgx * 0.65f), 1.0f, -(wgz + dgz * 0.65f)));
        morphedY += dispC;
    }

    /* The woods painted on the country (`COVER.forest == 6` in the cover the trees go by, `woods_cover`): only where the far grid
     * gives the height (`tier` 2), as the browser paints them only on its far land; about the runs the trees stand instead. */
    float covCode = sampleMaskR8(coverTex, u.farMeta, u.farSize, morphedXZ, 0.0f) * 255.0f;
    float forestCov = smoothstep(5.2f, 5.8f, covCode) * (1.0f - smoothstep(6.2f, 6.8f, covCode)) * step(1.5f, tier);

    /* Live GPU Earth-Inverting World Fold (`slopeInvert.ts`): peaks invert into valleys along a rolling shockwave! */
    if (u.foldFx.z > 0.5f) {
        float fd = length(morphedXZ - u.foldWave.xy);
        float fw = max(u.foldWave.w, 1.0f);
        float fk = 1.0f - smoothstep(u.foldWave.z - fw, u.foldWave.z, fd);
        float yA = u.foldAB.x * morphedY + u.foldAB.y;
        float yB = u.foldAB.z * morphedY + u.foldAB.w;
        morphedY = mix(yA, yB, fk);
        float slopeSign = mix(u.foldAB.x, u.foldAB.z, fk);
        worldNormal = normalize(float3(worldNormal.x * slopeSign, abs(worldNormal.y), worldNormal.z * slopeSign));
    }

    TerrainOut out;
    out.worldPos = float3(morphedXZ.x, morphedY, morphedXZ.y);
    out.position = u.viewProj * float4(out.worldPos, 1.0f);
    out.worldNormal = worldNormal;
    out.lie = lie;
    out.lodLevel = p.lodLevel;
    out.morphK = morphK;
    out.groomWay = float3(groom, pLine.x, pLine.y);
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, morphedXZ);
    out.forestCov = forestCov;
    out.hollow = hollow;
    out.farLand = farLand;
    return out;
}

/* `farFbm` in `siteMaterial.ts`. */
static inline float farFbm(float2 p) {
    float s = 0.0f, a = 0.5f;
    for (int i = 0; i < 4; i++) { s += a * farNoise(p); p = p * 2.03f + 17.1f; a *= 0.5f; }
    return s;
}

/* How much snow lies at a point of the far land (w: 1, snow), and the way the face there looks without its rock's blocks, which the snow
 * lies over (xyz): `makeFarMaterial`'s own rule, `cragOf`'s `broad`. By how nearly that faces up; more in the land's hollows, down its
 * gullies and on the ledges of its beds; less on its crests; its edge torn, and near sharp. */
static inline float4 farSnowOf(float3 P, float3 n0, float hollow, float grain, constant FrameUniforms &u) {
    const float MORE = 0.075f; /* (for the metre more of it: `uFarMore`) */
    /* (Gentler than this it is snow whatever the rest says.) */
    if (n0.y > 0.86f) return float4(n0, 1.0f);
    float world = P.y <= u.matParams.x ? P.y : u.matParams.x + (P.y - u.matParams.x) * 2.0f;
    float high = clamp((world - 60.0f) / 600.0f, 0.0f, 1.3f);
    float steep = 1.0f - smoothstep(0.52f, 0.74f, n0.y);
    /* (Read by the height too: by the place alone, all that is patchy about a face was drawn out down it, as curtains.) */
    float2 fq = float2(P.x + P.y * 0.71f, P.z - P.y * 0.63f);
    float broad = farFbm(fq * 0.03f), fine = farNoise(fq * 0.21f);
    float sloping = smoothstep(0.015f, 0.16f, 1.0f - n0.y) * (1.0f - smoothstep(3.0f, 9.0f, grain));
    float run = 0.0f;
    if (sloping > 0.001f) {
        float2 down = n0.xz / max(length(n0.xz), 0.04f);
        float sum = 0.0f;
        for (int k = -2; k <= 2; k++) sum += farNoise((P.xz + down * (float(k) * 10.0f)) * 0.075f) + farNoise((P.xz + down * (float(k) * 4.0f)) * 0.19f + 9.0f) * 0.5f;
        run = sum / 7.5f - 0.5f;
    }
    float ragged = broad - 0.5f + (fine - 0.5f) * 0.2f + run * 0.9f * sloping;

    /* The face's gullies and ribs, as its rock is drawn with them. */
    float side = smoothstep(0.1f, 0.4f, 1.0f - n0.y), weight = smoothstep(0.86f, 0.6f, n0.y) * smoothstep(0.3f, 0.55f, high);
    float3 snowN = n0;
    if (side * weight > 0.01f) {
        float o1 = (1.0f - smoothstep(2.2f, 4.5f, grain)) * 0.8f, o2 = (1.0f - smoothstep(0.9f, 1.8f, grain)) * 0.5f;
        float wz = n0.x * n0.x, wx = n0.z * n0.z, wsum = max(wx + wz, 0.0001f);
        float3 g = float3(0.0f);
        for (int k = 0; k < 2; k++) {
            float share = side * (k == 0 ? wx : wz) / wsum, sx = k == 0 ? P.x : P.z;
            if (share <= 0.02f) continue;
            float wv = farNoise(float2(sx / 37.0f, P.y / 61.0f) + 5.3f);
            float3 gully = lineBoth(float2(sx / 19.0f + wv * 1.6f, P.y / 48.0f) + 1.7f) * o1;
            float3 rib = lineBoth(float2(sx / 7.3f + wv * 2.4f, P.y / 17.0f) + 8.2f) * o2;
            float along = (gully.y / 19.0f + rib.y / 7.3f) * share;
            g += float3(k == 0 ? along : 0.0f, (gully.z / 48.0f + rib.z / 17.0f) * share, k == 0 ? 0.0f : along);
        }
        float3 upFace = normalize(float3(0.0f, 1.0f, 0.0f) - n0 * n0.y + float3(0.0f, 0.0001f, 0.0f));
        snowN = normalize(n0 - (float3(g.x, 0.0f, g.z) + upFace * (g.y * upFace.y)) * (weight * 3.4f));
    }

    /* Lodged on a ledge here and there along the beds. */
    float ledge = 0.0f;
    if (steep > 0.001f) {
        float along = P.x * 0.8f + P.z * 0.6f;
        float bedY = P.y + along * 0.09f + farNoise(float2(along / 70.0f, P.y / 90.0f) + 2.1f) * 16.0f + farNoise(float2(along / 8.3f, P.y / 12.7f) + 6.6f) * 2.6f;
        float uneven = bedY + sin(bedY * 0.23f) * 3.1f + sin(bedY * 0.071f + 1.9f) * 9.0f, b = fract(uneven / 11.0f);
        float on = mix(0.05f, smoothstep(0.84f, 0.9f, b) * (1.0f - smoothstep(0.95f, 0.99f, b)), 1.0f - smoothstep(0.8f, 2.5f, grain));
        ledge = on * smoothstep(0.58f, 0.8f, farNoise(float2(along / 31.0f, floor(uneven / 11.0f) * 1.7f) + 4.4f) * 0.55f + farNoise(float2(along / 6.1f, bedY / 5.3f) + 9.9f) * 0.45f);
    }
    float lodged = max(hollow, 0.0f) * 0.95f - max(-hollow, 0.0f) * 0.35f
                 + max(-run, 0.0f) * 3.0f * sloping * smoothstep(0.32f, 0.62f, broad + (fine - 0.5f) * 0.3f) + ledge * 0.7f * steep;
    float torn = (farNoise(fq * 0.62f + 7.7f) - 0.5f) * 0.15f * (1.0f - smoothstep(0.5f, 1.4f, grain))
               + (farNoise(fq * 1.9f + 2.1f) - 0.5f) * 0.09f * (1.0f - smoothstep(0.16f, 0.45f, grain)) + (fine - 0.5f) * 0.14f;
    float lies = snowN.y + torn, holds = 0.575f - lodged * 0.4f - MORE;
    float onHigh = smoothstep(0.0f, 0.08f, high - 0.6f + hollow * 0.22f + ragged * 0.35f) * smoothstep(holds, holds + 0.07f, lies);
    return float4(snowN, max(onHigh, smoothstep(0.6f - MORE, 0.68f - MORE, lies)));
}

static inline float3 lodHeatmapColor(float level, float morphK) {
    float3 palette[8] = {
        float3(0.70f, 1.00f, 0.35f), // 0.25 m
        float3(0.10f, 0.88f, 0.45f), // 0.50 m
        float3(0.12f, 0.78f, 0.96f), // 1.00 m
        float3(0.26f, 0.46f, 0.98f), // 2.00 m
        float3(0.96f, 0.86f, 0.16f), // 4.00 m
        float3(0.98f, 0.50f, 0.12f), // 8.00 m
        float3(0.88f, 0.22f, 0.66f), // 16.0 m
        float3(0.54f, 0.32f, 0.94f)  // 32m+
    };
    int idx = clamp(int(level + 0.5f), 0, 7);
    return mix(palette[idx], palette[min(idx + 1, 7)], morphK * 0.45f);
}

/* Complete port of `makeSnowMaterial` + `cragOf` from `src/render/siteMaterial.ts` */
fragment float4 terrain_fragment(TerrainOut in [[stage_in]],
                                 constant FrameUniforms &u [[buffer(1)]],
                                 depth2d<float, access::sample> shadowMap [[texture(7)]],
                                 texture2d<float, access::sample> cragMap [[texture(8)]],
                                 texture2d<float, access::sample> cragNorm [[texture(9)]],
                                 texture2d<float, access::sample> turfMap [[texture(10)]]) {
    constexpr sampler sWrap(filter::linear, mip_filter::linear, address::repeat);

    const float3 SNOW_COL = float3(0.79f, 0.83f, 0.90f);
    const float3 ROCK_TINT = float3(0.72f, 0.71f, 0.70f);
    const float FORM_MEAN = 0.84f, FORM_SNOW = 1.4f, DRIFT_ON_FACE = 0.6f;
    const float DIP = 0.09f, STRENGTH = 3.4f, TILE = 5.0f, FINE = 1.4f, DEPTH = 1.2f, LEDGE = 1.7f;
    const float K1 = 1.0f / TILE, K2 = 1.0f / FINE;

    float3 P = in.worldPos;
    float2 at0 = P.xz;
    float3 camPos = u.camPosTime.xyz;
    float3 viewVec = camPos - P;
    float farDist = length(viewVec);
    float3 V = viewVec / max(farDist, 1e-4f);
    float3 L = normalize(u.sunDirMicro.xyz);
    bool ultra = (u.matParams.z > 0.5f);

    float3 n0 = normalize(in.worldNormal);
    float up = clamp(n0.y, 0.0f, 1.0f);
    float lie = clamp(in.lie, 0.02f, 1.0f);

    /* Macro & mid drifts from GPU-baked tileable turf noise (exact scales /41 and /9.7) */
    float macro = turfMap.sample(sWrap, at0 / 41.0f + 0.37f).r;
    float mid   = turfMap.sample(sWrap, at0 / 9.7f  + 0.11f).r;
    float drift = macro * 0.65f + mid * 0.35f;

    /* Ragged snow edge fringe turned off world axes */
    float2 turned = float2(P.x * 0.8f - P.z * 0.6f, P.x * 0.6f + P.z * 0.8f);
    float fringe = farNoise(turned * 0.85f) * 0.6f + farNoise(turned.yx * 2.3f + 5.3f) * 0.4f;

    /* Steep face gullies & ribs (`faceForm`) so snow fills gullies and blows off rocky ribs */
    float steepFace = smoothstep(0.82f, 0.62f, up);
    float formed = 0.0f;
    if (steepFace > 0.0f) {
        float wz = n0.x * n0.x, wx = n0.z * n0.z;
        float ff = (faceForm(P.x, P.y) * wx + faceForm(P.z, P.y) * wz) / max(wx + wz, 0.0001f);
        formed = (ff - FORM_MEAN) * steepFace;
    }

    float groomed = clamp(in.groomWay.x, 0.0f, 1.0f);
    /* Exact `snowy` formula + convex-ridge wind scour / gully drift accumulation */
    float snowyRaw = SNOW_LIES + (up - 0.8f) * 2.4f
                   + (drift - 0.5f) * mix(1.5f, DRIFT_ON_FACE, steepFace)
                   - formed * FORM_SNOW
                   + max(in.hollow, 0.0f) * 0.46f * (1.0f - groomed)
                   + (fringe - 0.5f) * 0.35f
                   + groomed * 1.4f;
    float snowy = smoothstep(0.0f, 0.12f, snowyRaw);

    /* Screen-space pixel footprint (`grainOf` in `siteMaterial.ts`) */
    float facing = abs(dot(V, n0));
    float grain = (farDist * 2.0f) / max(u.matParams.w * 2.0f * sqrt(clamp(facing, 0.08f, 1.0f)), 1e-4f);

    /* The country past the grids about the pistes: where its snow lies, and the way that faces, by the browser's rule for it. */
    float3 snowOnto = n0;
    if (in.farLand > 0.001f) {
        float4 fs = farSnowOf(P, n0, in.hollow, grain, u);
        snowy = mix(snowy, fs.w, in.farLand);
        snowOnto = normalize(mix(n0, fs.xyz, in.farLand));
    }

    /* Pre-compute screen derivatives before branching (required for Metal `sample(..., gradient2d)`) */
    float3 dPx = dfdx(P);
    float3 dPy = dfdy(P);

    /* ---------------- `cragOf`: Full Triplanar POM Rock + Beds + Facets + Cleft Shadows ---------------- */
    float3 rockBase = ROCK_TINT * float3(0.5f, 0.5f, 0.505f) * (macro * 0.3f + 0.84f) * (mid * 0.22f + 0.89f);
    float3 cragCol = rockBase;
    float3 cragNormal = n0;
    float  cragCavity = 1.0f;
    float  cragRough = 0.95f;
    float  cragSun = 1.0f;

    float shown = 1.0f - snowy;
    float weight = smoothstep(0.95f, 0.74f, up);

    if (shown > 0.004f) {
        float side = smoothstep(0.1f, 0.4f, 1.0f - lie);
        auto fade = [&](float a, float b) -> float { return 1.0f - smoothstep(a, b, grain); };
        float o1 = fade(2.2f, 4.5f), o2 = fade(0.9f, 1.8f), o3 = fade(0.35f, 0.7f);
        float oBed = fade(2.5f, 6.0f), oLam = fade(0.12f, 0.3f), oStreak = fade(0.5f, 1.3f);
        float oF1 = fade(1.2f, 3.0f), oF2 = fade(3.5f, 9.0f), oJoint = fade(0.2f, 0.6f);

        /* Dipping folded strata (`bedY`) */
        float along = P.x * 0.8f + P.z * 0.6f;
        float waver = farNoise(float2(along / 70.0f, P.y / 90.0f) + 2.1f) * 16.0f
                    + farNoise(float2(along / 8.3f,  P.y / 12.7f) + 6.6f) * 2.6f
                    /* (And not evenly thick, or their ledges ruled a high face like a page.) */
                    + sin(P.y * 0.23f) * 2.1f + sin(P.y * 0.071f + 1.9f) * 5.0f;
        float bedY = P.y + along * DIP + waver;
        float3 bedUp = float3(0.8f * DIP, 1.0f, 0.6f * DIP);
        float bedK = floor(bedY / 11.0f);
        float bf = fract(bedY / 11.0f);

        auto shadeOf = [&](float k) -> float {
            float kind = farHash(float2(k, 3.0f));
            return mix(0.88f, 1.08f, fract(kind * 7.31f))
                 * mix(1.0f, 0.84f, step(0.86f, kind))
                 * mix(1.0f, 1.14f, step(kind, 0.08f));
        };
        float tone = mix(0.97f, mix(shadeOf(bedK), shadeOf(bedK + 1.0f), smoothstep(0.8f, 1.0f, bf)),
                         oBed * mix(0.3f, 1.0f, side))
                   + (farNoise(float2(bedY / 0.42f, along / 13.0f) + 17.7f) - 0.5f) * 0.16f * oLam * side;

        /* Bed top ledges */
        float high = 0.0f;
        float3 rise = float3(0.0f);
        {
            float there = smoothstep(0.3f, 0.8f, farNoise(float2(along / 46.0f, bedK * 1.31f) + 4.4f))
                        * step(0.35f, farNoise(float2(bedK * 0.73f, 7.7f)))
                        * o2 * 0.15f * mix(1.0f, 0.3f, fade(0.06f, 0.3f));
            float t1 = clamp((bf - 0.72f) / 0.18f, 0.0f, 1.0f);
            float t2 = clamp((bf - 0.90f) / 0.10f, 0.0f, 1.0f);
            float s1 = t1 * t1 * (3.0f - 2.0f * t1);
            float s2 = 1.0f - t2 * t2 * (3.0f - 2.0f * t2);
            high += s1 * s2 * there;
            rise += bedUp * ((t1 * (1.0f - t1) * (6.0f / 0.18f) * s2 - s1 * (t2 * (1.0f - t2) * (6.0f / 0.10f))) * there / 11.0f);
        }

        /* Triplanar weights based on true geometric flatness (`lie`) */
        float2 flatWay = (n0.xz / max(length(n0.xz), 0.0001f)) * sqrt(max(1.0f - lie * lie, 0.0f));
        float3 tn = normalize(float3(flatWay.x, max(lie, 0.02f), flatWay.y));
        float3 w0 = pow(abs(tn), float3(4.0f));
        float3 wAct = w0 * step((w0.x + w0.y + w0.z) * 0.05f, w0);
        float3 tw = wAct / max(wAct.x + wAct.y + wAct.z, 1e-4f);

        float cragSize = float(cragMap.get_width());
        float lod1 = log2(max(grain * K1 * cragSize, 1.0f));
        float broken = mix(0.5f, 1.0f, smoothstep(0.3f, 0.65f,
            farNoise(float2(P.x + P.y * 0.7f, P.z - P.y * 0.6f) / 13.0f + 9.4f)));
        float ledged = side * smoothstep(0.4f, 0.7f, farNoise(float2(along / 11.0f, bedY / 5.0f) + 14.4f))
                     * 0.24f * fade(0.03f, 0.09f);
        float tread = clamp(lie * lie, 0.15f, 0.6f);

        auto ledgeAt = [&](float3 S) -> float {
            float lup = S.y + S.x * (0.8f * DIP) + S.z * (0.6f * DIP) + waver;
            float lt = fract((lup + sin(lup * 1.31f) * 0.55f + sin(lup * 0.37f + 1.9f) * 1.3f) / (-LEDGE));
            return min(lt / tread, (1.0f - lt) / (1.0f - tread));
        };

        /* Another part of the picture for every stretch of a few metres, one going over into the next, so that no block of it stands again
         * and again across a face (`partA`, `partB`, `share2` of `cragOf`): read twice only where two meet, the way down in the greater. */
        float parted = farNoise(float2(P.x + P.y * 0.7f, P.z - P.y * 0.6f) / 17.0f + 41.3f) * 7.0f
                     + farNoise(float2(P.x - P.y * 0.5f, P.z + P.y * 0.8f) / 2.9f + 5.9f) * 0.6f;
        float partK = floor(parted);
        float3 partA = float3(farHash(float2(partK, 3.0f)), farHash(float2(partK, 19.0f)), farHash(float2(partK, 41.0f))) * TILE;
        float3 partB = float3(farHash(float2(partK + 1.0f, 3.0f)), farHash(float2(partK + 1.0f, 19.0f)), farHash(float2(partK + 1.0f, 41.0f))) * TILE;
        float share2 = smoothstep(0.36f, 0.64f, parted - partK);
        float3 part = share2 < 0.5f ? partA : partB;

        auto standsIn = [&](float3 S, float3 from) -> float {
            float hSum = 0.0f;
            float3 F = S + from;
            if (tw.x > 0.0f) hSum += cragMap.sample(sWrap, F.zy * K1, level(lod1)).a * tw.x;
            if (tw.y > 0.0f) hSum += cragMap.sample(sWrap, F.xz * K1, level(lod1)).a * tw.y;
            if (tw.z > 0.0f) hSum += cragMap.sample(sWrap, F.xy * K1, level(lod1)).a * tw.z;
            return hSum * (1.0f - ledged) + ledgeAt(S) * ledged;
        };
        auto stands = [&](float3 S) -> float { return standsIn(S, part); };

        /* Triplanar Parallax Occlusion Raymarching (20 steps / 44m Standard; 32 steps / 85m Ultra+!) */
        float3 at = P;
        float pomFar0 = ultra ? 55.0f : 26.0f;
        float pomFar1 = ultra ? 85.0f : 44.0f;
        float pomNear = 1.0f - smoothstep(pomFar0, pomFar1, farDist);
        if (pomNear > 0.01f) {
            float deepHere = pomNear * broken * DEPTH;
            float3 reach = -V * (deepHere / max(dot(V, tn), 0.33f));
            int steps = ultra ? 32 : 20;
            float invSteps = 1.0f / float(steps);
            float sunk = 0.0f, lastS = 0.0f, over = 1.0f, into = 0.0f;
            for (int st = 0; st < steps; st++) {
                float gap = (1.0f - stands(P + reach * sunk)) - sunk;
                if (gap <= 0.0f) { into = -gap; break; }
                lastS = sunk;
                over = gap;
                sunk += invSteps;
            }
            sunk = min(mix(lastS, sunk, over / max(over + into, 0.0001f)), 1.0f);
            at = P + reach * sunk;

            /* Sun self-shadow raymarch back out of rock clefts (5 steps Standard; 8 steps Ultra+) */
            float sunUp = dot(L, tn);
            if (sunUp > 0.03f) {
                float3 outSun = L * (deepHere / max(sunUp, 0.18f));
                if (ultra) {
                    const float ks[8] = { 0.06f, 0.14f, 0.24f, 0.36f, 0.50f, 0.65f, 0.80f, 0.94f };
                    for (int si = 0; si < 8; si++) {
                        float t = sunk * ks[si];
                        cragSun = min(cragSun, smoothstep(-0.08f, -0.01f, (1.0f - stands(at + outSun * t)) - (sunk - t)));
                    }
                } else {
                    const float ks[5] = { 0.08f, 0.20f, 0.38f, 0.60f, 0.85f };
                    for (int si = 0; si < 5; si++) {
                        float t = sunk * ks[si];
                        cragSun = min(cragSun, smoothstep(-0.09f, -0.01f, (1.0f - stands(at + outSun * t)) - (sunk - t)));
                    }
                }
            }
        }

        /* Macro face relief: gullies, ribs, chips, 9.5m & 28m faceted slabs, dark joints & water stains */
        float4 face = float4(0.0f);
        float stain = 0.0f, joint = 0.0f;
        float eased = mix(1.0f, 0.55f, fade(0.06f, 0.3f));

        auto addFaceAt = [&](float sx, float y, bool isX, float share) {
            float wv = farNoise(float2(sx / 37.0f, y / 61.0f) + 5.3f);
            float3 gully = lineBoth(float2(sx / 19.0f + wv * 1.6f, y / 48.0f) + 1.7f) * (o1 * 0.8f * eased);
            float3 rib   = lineBoth(float2(sx / 7.3f  + wv * 2.4f, y / 17.0f) + 8.2f) * (o2 * 0.5f * eased);
            float3 chip  = farNoiseBoth(float2(sx / 2.6f, y / 3.1f) + 3.3f) * (o3 * 0.1f);
            float4 fa = float4(0.0f, 0.0f, 0.0f, 1.0f);
            float4 fb = float4(0.0f);
            if (oF1 > 0.001f) fa = facetsBoth(float2(sx / 9.5f + wv * 0.6f, y / 6.5f) + 3.9f, 0.9f) * (oF1 * eased * 0.9f);
            if (oF2 > 0.001f) fb = facetsBoth(float2(sx / 28.0f + wv * 0.4f, y / 19.0f) + 7.3f, 0.8f) * (oF2 * eased * 1.6f);
            float fh = gully.x + rib.x + chip.x + (fa.x - oF1 * eased * 0.9f * 0.63f) + (fb.x - oF2 * eased * 1.6f * 0.63f);
            float fRun = gully.y / 19.0f + rib.y / 7.3f + chip.y / 2.6f + fa.y / 9.5f + fb.y / 28.0f;
            float fUp  = gully.z / 48.0f + rib.z / 17.0f + chip.z / 3.1f + fa.z / 6.5f + fb.z / 19.0f;
            face += (isX ? float4(fh, fRun, fUp, 0.0f) : float4(fh, 0.0f, fUp, fRun)) * share;
            joint += (1.0f - smoothstep(0.0f, 0.05f, fa.w / max(oF1 * eased * 0.9f, 0.0001f))) * oJoint * share;
            stain += smoothstep(0.6f, 0.86f, farNoise(float2(sx / 2.3f + wv * 2.0f, y / 31.0f) + 31.7f)) * oStreak * share;
        };

        float wz = n0.x * n0.x, wx = n0.z * n0.z, wsum = max(wx + wz, 0.0001f);
        if (side > 0.01f) {
            float shX = side * wx / wsum, shZ = side * wz / wsum;
            if (shX > 0.02f) addFaceAt(P.x, P.y, true, shX);
            if (shZ > 0.02f) addFaceAt(P.z, P.y, false, shZ);
        }
        if (side < 0.99f) {
            float sh = 1.0f - side;
            float3 sw = farNoiseBoth(float2(P.x / 6.1f, P.z / 4.3f) + 2.9f) * (o2 * 0.5f);
            float3 ch = farNoiseBoth(float2(P.x / 2.6f, P.z / 3.1f) + 3.3f) * (o3 * 0.1f);
            face += float4(sw.x + ch.x + 0.4f, sw.y / 6.1f + ch.y / 2.6f, 0.0f, sw.z / 4.3f + ch.z / 3.1f) * sh;
        }

        /* Sample GPU-baked crag albedo, height & fine grain normal at POM-displaced `at` */
        float4 m1 = float4(0.0f), m2 = float4(0.0f);
        float3 grainy = float3(0.0f);
        if (tw.x > 0.0f) {
            m2 += cragMap.sample(sWrap, at.zy * K2 + 0.37f, gradient2d(dPx.zy * K2, dPy.zy * K2)) * tw.x;
            float3 gn = cragNorm.sample(sWrap, at.zy * K2 + 0.37f, gradient2d(dPx.zy * K2, dPy.zy * K2)).xyz * 2.0f - 1.0f;
            float2 tl = (gn.xy / max(gn.z, 0.25f)) * (0.16f * K2 * 512.0f / 24.0f);
            grainy += float3(0.0f, tl.y, tl.x) * tw.x;
        }
        if (tw.y > 0.0f) {
            m2 += cragMap.sample(sWrap, at.xz * K2 + 0.37f, gradient2d(dPx.xz * K2, dPy.xz * K2)) * tw.y;
            float3 gn = cragNorm.sample(sWrap, at.xz * K2 + 0.37f, gradient2d(dPx.xz * K2, dPy.xz * K2)).xyz * 2.0f - 1.0f;
            float2 tl = (gn.xy / max(gn.z, 0.25f)) * (0.16f * K2 * 512.0f / 24.0f);
            grainy += float3(tl.x, 0.0f, tl.y) * tw.y;
        }
        if (tw.z > 0.0f) {
            m2 += cragMap.sample(sWrap, at.xy * K2 + 0.37f, gradient2d(dPx.xy * K2, dPy.xy * K2)) * tw.z;
            float3 gn = cragNorm.sample(sWrap, at.xy * K2 + 0.37f, gradient2d(dPx.xy * K2, dPy.xy * K2)).xyz * 2.0f - 1.0f;
            float2 tl = (gn.xy / max(gn.z, 0.25f)) * (0.16f * K2 * 512.0f / 24.0f);
            grainy += float3(tl.x, tl.y, 0.0f) * tw.z;
        }

        float dGrad = max(grain * 1.5f, 0.03f);
        float3 ahead = float3(0.0f);
        for (int two = 0; two < 2; two++) {
            float much = two ? share2 : 1.0f - share2;
            if (much <= 0.004f) continue;
            float3 from = two ? partB : partA, F = at + from;
            if (tw.x > 0.0f) m1 += cragMap.sample(sWrap, F.zy * K1, gradient2d(dPx.zy * K1, dPy.zy * K1)) * (tw.x * much);
            if (tw.y > 0.0f) m1 += cragMap.sample(sWrap, F.xz * K1, gradient2d(dPx.xz * K1, dPy.xz * K1)) * (tw.y * much);
            if (tw.z > 0.0f) m1 += cragMap.sample(sWrap, F.xy * K1, gradient2d(dPx.xy * K1, dPy.xy * K1)) * (tw.z * much);
            ahead += float3(standsIn(at + float3(dGrad, 0, 0), from), standsIn(at + float3(0, dGrad, 0), from), standsIn(at + float3(0, 0, dGrad), from)) * much;
        }
        float h0 = m1.a * (1.0f - ledged) + ledgeAt(at) * ledged;
        float seen = fade(0.3f, 1.0f);
        float3 gVec = (ahead - h0) / dGrad;
        float3 shaped = normalize(tn - (gVec - tn * dot(gVec, tn)) * (broken * DEPTH * 1.4f * seen));
        float3 underN = normalize(n0 + (normalize(shaped + grainy) - tn));

        float3 upFace = normalize(float3(0.0f, 1.0f, 0.0f) - n0 * n0.y + float3(0.0f, 0.0001f, 0.0f));
        float3 faced = float3(face.y, 0.0f, face.w) + upFace * (face.z * upFace.y);
        faced *= mix(1.0f, weight, side);
        float3 through = (rise - underN * dot(rise, underN)) * weight;
        cragNormal = normalize(underN - (faced + through) * STRENGTH);

        cragCavity = mix(1.0f, mix(0.70f, 1.12f, smoothstep(0.05f, 1.2f, face.x + high)), weight * 0.9f)
                   * mix(1.0f, mix(0.42f, 1.12f, smoothstep(0.10f, 0.62f, h0)), seen);

        cragCol = rockBase * tone * (1.0f - stain * 0.2f) * (1.0f - joint * 0.4f);
        cragCol *= mix(float3(1.0f), mix(m1.rgb, m2.rgb, 0.35f) * 1.4f, mix(0.5f, 1.0f, seen));
        cragCol *= mix(0.86f, 1.05f, smoothstep(0.2f, 0.7f, m2.a));
        cragCol *= mix(1.0f, cragCavity, 0.3f);

        /* Snow dust lodged on upward-facing rock ledges & block tops */
        float lodged = smoothstep(0.20f, 0.42f, cragNormal.y - underN.y) * smoothstep(0.3f, 0.85f, side)
                     * weight * smoothstep(0.3f, 0.5f, h0)
                     * smoothstep(0.44f, 0.62f, farNoise(float2(along / 5.3f, P.y / 3.1f) + 13.9f) * 0.5f + farNoise(float2(along / 23.0f, P.y / 14.0f) + 27.1f) * 0.5f);
        cragCol = mix(cragCol, SNOW_COL * 0.93f, lodged * 0.9f);
        cragRough = mix(0.95f, 0.70f, lodged);
    }

    /* ---------------- Groomed Piste Lanes (4.8m), Pass Seams, Edge Berms & Skied Wear ---------------- */
    /* (By the run's own line, not from the world's origin along the way there, where a hair's turn threw the lanes metres aside.) */
    float acrossP = in.groomWay.y, alongP = in.groomWay.z;
    float2 gxz = dfdx(at0), gyz = dfdy(at0);
    float cdx = dfdx(acrossP), cdy = dfdy(acrossP);
    float turnedBy = gxz.x * gyz.y - gxz.y * gyz.x;
    float2 across = normalize(float2(cdx * gyz.y - cdy * gxz.y, cdy * gxz.x - cdx * gyz.x) * (turnedBy < 0.0f ? -1.0f : 1.0f) + float2(1e-9f, 0.0f));
    float lanePos = acrossP / 4.8f;
    float lane = farHash(float2(floor(lanePos), 7.0f));
    float ridgePos = acrossP / 0.06f;
    float ridgeSeen = 1.0f - smoothstep(0.08f, 0.22f, fwidth(ridgePos));
    float seamFade = (1.0f - smoothstep(0.03f, 0.14f, fwidth(lanePos))) * groomed;
    float seamX = (fract(lanePos + 0.5f) - 0.5f) / 0.026f;
    float seamBell = exp(-seamX * seamX) * seamFade;
    float seamSlope = clamp(-seamX * exp(-seamX * seamX), -0.45f, 0.45f) * 0.24f * seamFade;

    float skiedNoise = farNoise(float2(acrossP * 1.35f + sin(alongP * 0.04f) * 1.2f, alongP * 0.075f) + 19.3f) * 0.65f
                     + farNoise(float2(acrossP * 3.1f, alongP * 0.19f) + 7.1f) * 0.35f;
    float skiedWear = smoothstep(0.42f, 0.78f, skiedNoise) * smoothstep(0.60f, 0.92f, groomed);
    float cordAmp = 1.0f - skiedWear * 0.45f;
    float ridges = sin(fract(ridgePos) * 6.2831853f) * ridgeSeen * cordAmp;

    float edgeZone = smoothstep(0.05f, 0.45f, groomed) * smoothstep(0.95f, 0.45f, groomed);
    float edgeFade = edgeZone * (1.0f - smoothstep(18.0f, 75.0f, farDist));
    float bermH = 0.5f;
    float2 bermGrad = float2(0.0f);
    if (edgeFade > 0.005f) {
        float3 cA = farNoiseBoth(at0 * 2.1f + 3.7f);
        float3 cB = farNoiseBoth(at0 * 5.2f + 11.3f);
        bermH = cA.x * 0.65f + cB.x * 0.35f;
        bermGrad = cA.yz * (2.1f * 0.65f * 0.14f) + cB.yz * (5.2f * 0.35f * 0.06f);
    }
    float bermAo = mix(1.0f, mix(0.89f, 1.05f, bermH), edgeFade);

    float3 pisteTint = float3(lane * 0.05f + 0.975f + ridges * 0.015f)
                     * mix(float3(1.0f), float3(0.94f, 0.97f, 1.02f), skiedWear * 0.55f);
    float3 snowCol = SNOW_COL * mix(0.94f, 1.04f, macro) * mix(float3(1.0f), pisteTint, groomed);

    /* Distant Voronoi tree-canopy crowns on forested mountain flanks (`farCrowns` from `makeFarMaterial`) */
    float farWood = in.forestCov * (1.0f - groomed) * smoothstep(340.0f, 760.0f, farDist);
    float3 crownTilt = float3(0.0f);
    if (farWood > 0.01f) {
        float4 cr = farCrowns(at0 / 9.5f);
        float standing = step(fract(cr.w * 91.3f), farWood * 1.15f) * smoothstep(0.0f, 0.28f, cr.x);
        float3 canopyBase = mix(float3(0.11f, 0.19f, 0.15f), float3(0.19f, 0.28f, 0.22f), cr.w);
        float3 canopyLit  = mix(canopyBase, SNOW_COL * 0.88f, smoothstep(0.35f, 0.85f, cr.x) * 0.65f);
        float crownAO = mix(0.48f, 1.05f, cr.x);
        snowCol = mix(snowCol, canopyLit * crownAO, farWood * mix(0.48f, 0.85f, standing));
        crownTilt = float3(-cr.y, 0.0f, -cr.z) * (0.40f * standing * farWood);
    }

    /* Crevice-sharpened snow-over-rock border & overhang contact shadow (`snowCover` + `lipAo`) */
    float snowCover = (snowy > 0.001f && snowy < 0.999f)
        ? smoothstep(0.18f, 0.82f, snowy + ((1.0f - cragCavity) - 0.35f) * 0.45f)
        : snowy;
    float lipAo = 1.0f - snowCover * (1.0f - snowCover) * 0.34f;

    /* ---------------- Asymmetric Wind-Sculpted Sastrugi + Close-Range Parallax + Crust Physics ---------------- */
    float2 sasShift = V.xz / max(V.y, 0.38f) * ((1.0f - smoothstep(5.0f, 16.0f, farDist)) * 0.14f);
    float2 windQ0 = float2(at0.x * 0.8f + at0.y * 0.35f, at0.y * 2.6f - at0.x * 0.5f);
    if (farDist < 16.0f && groomed < 0.98f) {
        float nP = farNoise(windQ0 * 0.16f);
        float2 wShift = float2(sasShift.x * 0.8f + sasShift.y * 0.35f, sasShift.y * 2.6f - sasShift.x * 0.5f);
        windQ0 -= wShift * ((nP - 0.5f) * 0.85f);
    }
    float sasH = 0.5f;
    float2 drifted = float2(0.0f);
    if (snowCover > 0.01f && farDist < 95.0f && groomed < 0.98f) {
        auto sasScale = [&](float k, float w) -> float3 {
            float2 q = windQ0 * k;
            float3 nA = farNoiseBoth(q);
            float2 d = float2(0.38f, 0.22f);
            float3 nB = farNoiseBoth(q - d * (nA.x - 0.5f));
            float2 gq = nB.yz - nA.yz * clamp(dot(nB.yz, d), -0.65f, 0.65f);
            float2 gxz = float2(gq.x * 0.8f - gq.y * 0.5f, gq.x * 0.35f + gq.y * 2.6f) * (k * w);
            return float3(nB.x, gxz.x, gxz.y);
        };
        float3 sMacro = sasScale(0.16f, 0.24f);
        float3 sMid   = sasScale(0.88f, 0.11f);
        float2 fineMicro = farNoiseSlope(turned * 4.6f) * (0.032f * (1.0f - smoothstep(3.0f, 11.0f, farDist)));
        float fadeSas = 1.0f - smoothstep(22.0f, 95.0f, farDist);
        sasH = mix(0.5f, sMacro.x * 0.62f + sMid.x * 0.38f, fadeSas);
        drifted = (sMacro.yz + sMid.yz) * fadeSas + fineMicro;
    }

    float crust = smoothstep(0.36f, 0.74f, macro * 0.55f + mid * 0.25f + sasH * 0.20f);
    float3 snowTint = mix(float3(1.01f, 1.01f, 1.00f), float3(0.95f, 0.98f, 1.03f), crust * (1.0f - groomed));
    float sasAo = mix(1.0f, mix(0.90f, 1.04f, smoothstep(0.18f, 0.82f, sasH)), 1.0f - smoothstep(22.0f, 95.0f, farDist));
    float cordAo = mix(0.96f, 1.02f, ridges * 0.5f + 0.5f) * (1.0f - seamBell * 0.055f);
    float driftAo = mix(sasAo, cordAo, groomed) * bermAo;

    float2 cordTilt = across * (cos(fract(ridgePos) * 6.2831853f) * 0.14f * ridgeSeen * cordAmp + seamSlope);
    float2 snowTilt = mix(drifted, cordTilt, groomed) + bermGrad * edgeFade;

    /* Cliff-foot talus / scree aprons: clustered frost-shattered cobbles confined to steep (>=40 deg) talus fans */
    float talusPatch = farNoise(turned * 0.09f + 4.1f) * 0.60f + (1.0f - drift) * 0.40f;
    float screeBand = smoothstep(0.77f, 0.66f, up) * smoothstep(0.50f, 0.62f, up)
                    * (1.0f - smoothstep(0.0f, 0.08f, groomed)) * smoothstep(0.15f, 0.45f, snowCover)
                    * smoothstep(0.54f, 0.78f, talusPatch);
    float screeAmt = 0.0f, screeTone = 0.5f;
    float2 screeGrad = float2(0.0f);
    if (screeBand > 0.005f && grain < 0.75f) {
        float2 qS  = turned + float2(farNoise(turned * 0.42f + 1.3f), farNoise(turned.yx * 0.42f + 6.7f)) * 1.15f;
        float2 qS2 = float2(qS.x * 0.866f - qS.y * 0.50f, qS.x * 0.50f + qS.y * 0.866f);
        float3 pA = farNoiseBoth(qS * 1.35f + 2.7f);
        float3 pB = farNoiseBoth(qS2 * 3.80f + 8.3f);
        float cobbleH = pA.x * 0.62f + pB.x * 0.38f;
        screeAmt = smoothstep(0.64f, 0.78f, cobbleH + screeBand * 0.10f - 0.08f)
                 * screeBand * (1.0f - smoothstep(0.12f, 0.65f, grain));
        screeTone = pB.x;
        float2 gA = float2(pA.y * 0.8f + pA.z * 0.6f, -pA.y * 0.6f + pA.z * 0.8f) * (1.35f * 0.62f);
        float2 gB = float2(pB.y * 0.866f + pB.z * 0.50f, -pB.y * 0.50f + pB.z * 0.866f) * (3.80f * 0.38f);
        screeGrad = gA + gB;
    }
    float3 screeCol = float3(0.32f, 0.33f, 0.35f) * mix(0.75f, 1.18f, screeTone);
    float screeLip = 1.0f - screeAmt * (1.0f - screeAmt) * 0.32f;

    float3 snowWithScree = mix(snowCol * snowTint * mix(1.0f, driftAo, 0.45f), screeCol, screeAmt) * screeLip;
    float3 albedo = mix(cragCol, snowWithScree, snowCover) * lipAo;

    /* Perturb snow normal cleanly in world XZ (including scree cobbles & distant 3D tree crowns) */
    float3 snowBaseN = normalize(snowOnto + float3(-snowTilt.x, 0.0f, -snowTilt.y) * 0.70f + crownTilt);
    float3 screeN    = normalize(n0 - float3(screeGrad.x, 0.0f, screeGrad.y) * 0.55f);
    float3 snowN     = normalize(mix(snowBaseN, screeN, screeAmt));
    float3 N = normalize(mix(cragNormal, snowN, snowCover));

    if (u.flags.x > 0.5f) {
        albedo = mix(albedo * 0.38f, lodHeatmapColor(in.lodLevel, in.morphK), 0.65f);
    }

    /* ---------------- Lighting: Sun + PCF + Ridge + Clouds + Bounce + Snow SSS + Glints ---------------- */
    float pcfShadow = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(at0, u.camPosTime.w, u.fxFlags.y);
    float lowSun    = smoothstep(0.62f, 0.18f, L.y);
    float sasOcc    = clamp((1.0f - sasH) * 0.55f + max(dot(n0, L) - dot(snowN, L), 0.0f) * 1.4f, 0.0f, 1.0f);
    float cordOcc   = clamp(max(-dot(float3(cordTilt.x, 0.0f, cordTilt.y), L), 0.0f) * 0.65f * ridgeSeen, 0.0f, 1.0f);
    float microSun  = 1.0f - lowSun * mix(sasOcc, cordOcc, groomed) * 0.24f;
    float rockSun   = mix(cragSun, microSun, snowCover);
    float sunVis    = min(pcfShadow, in.ridgeLit) * cloudLit * rockSun;

    float ndl = dot(N, L);
    float directDiff = max(ndl, 0.0f);

    /* The browser's sun, and the sky's and the snow's light as its snow and rock keep them (`BrowserLight`) */
    BrowserLight bl = browserLightOf(u);
    float gullyAo = 1.0f - max(in.hollow, 0.0f) * 0.20f;
    float3 irradiance = landSkyLight(bl, N.y)
                      * mix(mix(1.0f, cragCavity, 0.8f), driftAo * screeLip * gullyAo, snowCover) * lipAo;
    float3 torchLit = evalTorchLight(P, N, u);

    /* Dual-lobe Snow SSS + Grazing Powder Asperity Sheen (`BakedLighting.direct` in `siteMaterial.ts`: of the sun's light, not the
     * snow's colour) */
    float wrap = max(max(ndl + 0.24f, 0.0f) / 1.24f - directDiff, 0.0f);
    float rim  = pow(max(dot(-V, L), 0.0f), 3.0f) * pow(1.0f - max(dot(N, V), 0.0f), 2.0f);
    float sheen = pow(1.0f - max(dot(N, V), 0.0f), 3.2f) * directDiff * 0.22f;
    float3 sss = (float3(0.68f, 0.84f, 1.0f) * (wrap * 0.22f)
                + float3(1.0f, 0.96f, 0.90f) * (rim * 0.28f)
                + float3(0.95f, 0.98f, 1.00f) * sheen)
               * snowCover * (1.0f - screeAmt) * sunVis;

    /* Specular + View-dependent twinkling prism ice-crystal glints (`snowGlints`) */
    float3 H = normalize(L + V);
    float pisteRough = mix(mix(0.58f, 0.42f, skiedWear), 0.84f, edgeZone * 0.70f);
    float snowRough = mix(mix(mix(0.76f, 0.44f, crust), pisteRough, groomed), 0.93f, screeAmt);
    float rough = mix(cragRough, snowRough, snowCover);
    float specExp = mix(10.0f, 64.0f, 1.0f - rough);
    float spec = pow(max(dot(N, H), 0.0f), specExp) * mix(0.12f, mix(0.42f, 0.14f, screeAmt), snowCover) * sunVis;
    float3 glint = computeSnowGlint(P, N, L, V, farDist, mix(mix(0.56f, 0.30f, crust), 0.28f, groomed) * (1.0f - screeAmt) * snowCover, ultra) * glintSun(sunVis);

    /* (A grain's flash is of the sun's own light, not of it divided by pi as a matt surface takes it: `glintFlash`.) */
    float3 lampDiff = float3(0.0f);
    float3 lampSpec = float3(0.0f);
    if (u.wxParams.w < 0.5f && u.wxParams.x > 0.02f) {
        for (int li = 0; li < 16; li++) {
            float pw = u.dungeonLights[li].w;
            if (pw <= 0.01f) continue;
            float3 lv = u.dungeonLights[li].xyz - P;
            float d2 = dot(lv, lv);
            if (d2 > 340.0f) continue;
            float lDist = sqrt(max(d2, 1e-4f));
            float3 ld = lv / lDist;
            float cone = smoothstep(0.85f, -0.45f, P.y - u.dungeonLights[li].y);
            float att = (1.0f / (1.0f + 0.052f * d2)) * (1.0f - smoothstep(12.5f, 18.2f, lDist)) * cone;
            float flick = 0.96f + 0.04f * sin(u.camPosTime.w * 4.9f + float(li) * 2.1f);
            float k = pw * att * flick;
            float3 lc = float3(1.68f, 1.04f, 0.44f);
            lampDiff += lc * (max(dot(N, ld), 0.12f) * k);
            float3 hL = normalize(ld + V);
            lampSpec += lc * (pow(max(dot(N, hL), 0.0f), 26.0f) * (0.28f * snowCover) * k);
        }
    }
    float3 lit = albedo * (irradiance + bl.sun * (directDiff * sunVis) + torchLit + lampDiff)
               + bl.sun * (sss + spec + glint * 3.14159265f) + lampSpec;

    /* Earth-Inverting World Fold (`slopeInvert.ts`): glowing shockwave seam front + iridescent inverted-world tinge! */
    if (u.foldFx.z > 0.5f) {
        float fd = length(P.xz - u.foldWave.xy);
        float fw = max(u.foldWave.w, 1.0f);
        float fk = 1.0f - smoothstep(u.foldWave.z - fw, u.foldWave.z, fd);
        float band = exp(-pow((fd - (u.foldWave.z - fw * 0.45f)) / max(fw * 0.22f, 2.0f), 2.0f));
        float3 invertTint = mix(float3(1.0f), float3(0.86f, 0.90f, 1.18f), fk * u.foldFx.y);
        lit *= invertTint;
        lit += float3(0.32f, 0.88f, 1.35f) * band * u.foldFx.x * 2.8f;
    }

    lit = applyAlpineFog(lit, P, u);
    return float4(maybeToneMap(lit, u), 1.0f);
}

struct IceOut {
    float4 position [[position]];
    float3 worldPos;
    float2 shoreRink;
    float  ridgeLit;
};

vertex IceOut lake_ice_vertex(IceVertex in [[stage_in]],
                              constant FrameUniforms &u [[buffer(1)]],
                              texture2d<float, access::read> ridgeNear [[texture(4)]],
                              texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    IceOut out;
    out.worldPos = in.pos;
    out.position = u.viewProj * float4(in.pos, 1.0f);
    out.shoreRink = in.shoreRink;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, in.pos.xz);
    return out;
}

static inline float iceBubbleCluster(float2 p) {
    float2 c = floor(p);
    float2 f = fract(p);
    float seed = farHash(c + float2(19.3f, 41.7f));
    float2 ctr = float2(fract(seed * 13.7f) * 0.5f + 0.25f, fract(seed * 29.3f) * 0.5f + 0.25f);
    return smoothstep(0.22f, 0.04f, length(f - ctr)) * smoothstep(0.45f, 0.75f, seed);
}

fragment float4 lake_ice_fragment(IceOut in [[stage_in]],
                                  constant FrameUniforms &u [[buffer(1)]],
                                  depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    float3 P = in.worldPos;
    float3 camPos = u.camPosTime.xyz;
    float3 V = normalize(camPos - P);
    float dist = length(camPos - P);
    float3 L = normalize(u.sunDirMicro.xyz);
    bool ultra = (u.matParams.z > 0.5f);

    float shore = in.shoreRink.x;
    float rink = in.shoreRink.y;

    float2 nGrad = farNoiseSlope(P.xz * 0.9f) * 0.14f + farNoiseSlope(P.xz * 3.1f + 4.7f) * 0.05f;
    float3 N = normalize(float3(-nGrad.x, 1.0f, -nGrad.y));

    /* Two-layer Snell-refracted parallax fracture cracks & trapped air bubbles (ior = 1.31) */
    float3 refr = refract(-V, N, 1.0f / 1.31f);
    float2 refrSlope = refr.xz / max(abs(refr.y), 0.25f);
    float2 p1 = P.xz + refrSlope * 0.28f;
    float2 p2 = P.xz + refrSlope * 0.72f;

    float c1 = smoothstep(0.92f, 0.99f, 1.0f - abs(farNoise(p1 * 0.55f) * 2.0f - 1.0f)) * 0.85f
             + smoothstep(0.92f, 0.99f, 1.0f - abs(farNoise(p1 * 1.90f + 4.2f) * 2.0f - 1.0f)) * 0.45f;
    float c2 = smoothstep(0.92f, 0.99f, 1.0f - abs(farNoise(p2 * 0.42f + 9.1f) * 2.0f - 1.0f)) * 0.65f
             + smoothstep(0.92f, 0.99f, 1.0f - abs(farNoise(p2 * 1.35f + 2.7f) * 2.0f - 1.0f)) * 0.32f;
    float cracks = saturate(c1 + c2 * 0.62f);
    float bubbles = saturate(iceBubbleCluster(p1 * 4.5f) * 0.65f + iceBubbleCluster(p2 * 2.8f + 7.1f) * 0.45f);

    float3 deepCol = mix(float3(0.05f, 0.16f, 0.25f), float3(0.16f, 0.34f, 0.44f), saturate(shore * 0.85f));
    float3 iceInterior = deepCol + float3(0.28f, 0.46f, 0.56f) * (cracks * 0.55f) + float3(0.64f, 0.78f, 0.88f) * (bubbles * 0.55f);

    /* Swept skating rink swirls & snow-bank rim + wind-blown shore snow feathering */
    float rinkMask = smoothstep(1.04f, 0.86f, rink);
    float swirl = abs(sin(rink * 36.0f + farNoise(P.xz * 1.6f) * 4.2f)) * 0.5f
                + abs(sin((P.x + P.z) * 7.5f + farNoise(P.xz * 2.9f) * 2.4f)) * 0.5f;
    float skateMarks = smoothstep(0.72f, 0.98f, swirl) * rinkMask;
    float rinkRimSnow = smoothstep(0.90f, 0.99f, rink) * smoothstep(1.12f, 1.01f, rink) * 0.88f;
    float shoreDrift = farNoise(P.xz * 0.22f) * 0.6f + farNoise(P.xz * 0.85f) * 0.4f;
    float snowMask = saturate(smoothstep(0.62f, 0.96f, shore + (shoreDrift - 0.5f) * 0.26f) * (1.0f - rinkMask * 0.85f) + rinkRimSnow);

    float wxOver  = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float wxWhite = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float overAmt = max(wxOver * 0.9f, wxWhite);
    float3 reflDir = reflect(-V, N);
    float3 skyRefl = browserSkyAt(reflDir, L, overAmt, u.wxParams.x, false);
    float fresnel = pow(saturate(1.0f - max(dot(N, V), 0.0f)), 4.0f);

    float pcfShadow = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis    = min(pcfShadow, in.ridgeLit) * cloudLit;

    BrowserLight bl = browserLightOf(u);
    float3 irradiance = landSkyLight(bl, N.y);

    float3 iceSurf = iceInterior * (1.0f - 0.15f * rinkMask) + float3(0.26f, 0.31f, 0.36f) * (skateMarks * 0.42f);
    float3 snowAlb = float3(0.92f, 0.95f, 0.99f);
    float3 albedo = mix(iceSurf, snowAlb, snowMask);

    float directDiff = max(dot(N, L), 0.0f);
    float3 H = normalize(L + V);
    float rough = mix(clamp(0.12f + skateMarks * 0.16f - rinkMask * 0.03f, 0.08f, 0.34f), 0.78f, snowMask);
    float spec = pow(max(dot(N, H), 0.0f), mix(18.0f, 140.0f, 1.0f - rough)) * mix(0.95f, 0.32f, snowMask) * sunVis;
    float3 glint = computeSnowGlint(P, N, L, V, dist, mix(0.14f, 0.42f, snowMask), ultra) * glintSun(sunVis);
    float3 torchLit = evalTorchLight(P, N, u);

    float3 lit = albedo * (irradiance + bl.sun * (directDiff * sunVis) + torchLit) + bl.sun * (spec + glint * 3.14159265f);
    lit = mix(lit, skyRefl, fresnel * 0.58f * (1.0f - snowMask * 0.82f));
    lit = applyAlpineFog(lit, P, u);
    float alpha = smoothstep(1.0f, 0.86f, shore) * mix(0.94f, 0.98f, snowMask);
    return float4(maybeToneMap(lit, u), alpha);
}

/* ---------------- 2. Volumetric Alpine Sky Dome + Sunlit Clouds ---------------- */

struct SkyOut {
    float4 position [[position]];
    float2 ndc;
};

vertex SkyOut sky_vertex(uint vid [[vertex_id]]) {
    float2 pos[3] = { float2(-1.0f, -1.0f), float2(3.0f, -1.0f), float2(-1.0f, 3.0f) };
    SkyOut out;
    out.position = float4(pos[vid], 0.9999f, 1.0f);
    out.ndc = pos[vid];
    return out;
}

/* The clouds' picture (`cloudPicture` in `game/slopeSky.ts`), worked out where it is read: noise at some sizes, bent by noise of its own.
 * `gain` spreads its values as the picture's own are spread, measured, for so many sizes of it; and it is read where as much of the sky
 * is clouded, over the first half hour, as under the picture. (Else half the sky was grey cloud on a clear day.) */
static inline float cloudField(float2 at, int sizes, float gain) {
    float2 p = (at + float2(7.0f, 24.0f)) * 4.0f;
    p += (float2(farNoise(p * 0.75f + 3.1f), farNoise(p * 0.75f + 17.7f)) - 0.5f) * 0.88f;
    float sum = 0.0f, share = 0.5f, all = 0.0f;
    for (int i = 0; i < sizes; i++) {
        sum += farNoise(p + float2(7.3f, 1.9f) * float(i)) * share;
        all += share;
        share *= 0.53f;
        p *= 2.03f;
    }
    return saturate((sum / all - 0.5f) * gain + 0.49f);
}

/* `cloudsOver` in `game/slopeSky.ts`: high thin cloud drawn out in the wind, and broken banks under it. The fourth: how far they hide the sky. */
static inline float4 cloudsOver(float3 dir, float3 sun, float2 drift) {
    float2 over = dir.xz / (max(dir.y, 0.03f) + 0.1f);
    float toSun = max(dot(dir, sun), 0.0f);
    float along = over.x * 0.82f + over.y * 0.57f, aside = over.y * 0.82f - over.x * 0.57f;
    float wisp = smoothstep(0.46f, 0.86f, cloudField(float2(along * 0.035f, aside * 0.16f) + drift * 0.6f, 4, 1.45f) * 0.62f
                                        + cloudField(float2(along * 0.11f, aside * 0.62f) + drift, 3, 1.37f) * 0.38f) * 0.55f;
    float2 low = over * 0.085f + drift * 1.7f + 0.37f;
    float thick = cloudField(low, 7, 1.14f);
    float sunward = cloudField(low + sun.xz * 0.035f, 4, 1.45f);
    float bank = smoothstep(0.56f, 0.72f, thick);
    float lit = saturate((thick - sunward) * 2.6f + 0.62f - bank * 0.22f);
    float silver = pow(toSun, 8.0f) * 0.7f;
    float3 bankLight = mix(float3(0.27f, 0.34f, 0.46f), float3(0.95f, 0.90f, 0.84f), lit)
                     + float3(1.0f, 0.88f, 0.70f) * (silver * (1.0f - bank * 0.6f));
    float3 wispLight = float3(0.70f, 0.74f, 0.80f) + float3(1.0f, 0.88f, 0.70f) * silver;
    /* (By a low sun their lit sides gold, the high cloud rose.) */
    float evening = lowSunOf(sun);
    bankLight *= mix(float3(1.0f), mix(float3(0.78f, 0.76f, 0.86f), float3(1.12f, 0.82f, 0.58f), lit), evening);
    wispLight *= mix(float3(1.0f), float3(1.14f, 0.84f, 0.74f), evening);
    float seen = smoothstep(0.015f, 0.2f, dir.y);
    float b = bank * 0.9f * seen;
    float w = wisp * seen * (1.0f - b);
    return float4((bankLight * b + wispLight * w) / max(b + w, 1e-3f), b + w);
}

fragment float4 sky_fragment(SkyOut in [[stage_in]],
                             constant FrameUniforms &u [[buffer(1)]]) {
    if (u.wxParams.w > 0.5f) {
        return float4(0.011f, 0.012f, 0.017f, 1.0f); /* exact browser `uUnder` cave dark backdrop */
    }
    /* Exact world ray from inverse view-projection matrix (zero horizon tilt drift on steep runs!) */
    float4 worldFar = u.invViewProj * float4(in.ndc.x, in.ndc.y, 1.0f, 1.0f);
    float3 rd = normalize(worldFar.xyz / max(worldFar.w, 1e-5f) - u.camPosTime.xyz);
    float3 L = normalize(u.sunDirMicro.xyz);
    float nightAmt = u.wxParams.x;
    float overAmt  = max(smoothstep(0.0f, 0.45f, u.wxParams.y) * 0.9f, smoothstep(0.45f, 1.00f, u.wxParams.y));

    float3 sky = browserSkyAt(rd, L, overAmt, nightAmt, true);

    /* The clouds (`cloudsOver`), drifting with the wind that carries their shadows */
    if (rd.y > 0.01f && overAmt < 0.98f) {
        float2 drift = float2(6.5f, 2.8f) * (u.camPosTime.w * 0.00018f);
        float4 cloud = cloudsOver(rd, L, drift);
        sky = mix(sky, cloud.rgb * mix(1.0f, 0.07f, nightAmt), cloud.a * (1.0f - overAmt));
    }

    /* Starry Alpine Night + Shimmering Aurora Borealis Ribbons (`slope.ts` L802-806) */
    if (nightAmt > 0.05f && rd.y > 0.03f) {
        float3 cut = rd * 190.0f;
        float3 sq = floor(cut);
        float own = fract(sin(dot(sq, float3(12.9898f, 78.233f, 37.719f))) * 43758.5453f);
        float star = smoothstep(0.42f, 0.12f, length(fract(cut) - 0.5f))
                   * smoothstep(0.994f, 1.0f, own) * smoothstep(0.03f, 0.22f, rd.y);
        sky += float3(0.85f, 0.90f, 1.0f) * star * nightAmt * 1.6f;

        /* Subtle Aurora Borealis curtains */
        float2 au = rd.xz / max(rd.y + 0.18f, 0.12f);
        float wave = sin(au.x * 2.2f + u.camPosTime.w * 0.35f + fbm3(au * 1.4f + u.camPosTime.w * 0.08f) * 4.0f);
        float curtain = exp(-abs(au.y - wave * 0.55f - 0.6f) * 3.2f) * smoothstep(0.08f, 0.35f, rd.y);
        float shimmer = 0.6f + 0.4f * fbm3(float2(au.x * 6.0f, u.camPosTime.w * 0.45f));
        float3 auroraCol = mix(float3(0.10f, 0.95f, 0.58f), float3(0.55f, 0.24f, 0.95f), smoothstep(0.15f, 0.55f, rd.y));
        sky += auroraCol * curtain * shimmer * nightAmt * 0.55f;
    }
    return float4(maybeToneMap(sky, u), 1.0f);
}

/* ---------------- 3. Instanced Winter Conifer Trees (Main + Shadow Pass) ---------------- */

struct PropOut {
    float4 position [[position]];
    float3 worldPos;
    float3 worldNormal;
    float3 color;
    float  emissive;
    float  ridgeLit;
    float2 localXZ;
};

/* Trees that give way (`giveWay` in `src/render/giving.ts`, number for number; `hm_give.c`): where a point of one is, bent aside. */
static inline float3 giveWay(float3 p, constant FrameUniforms &u) {
    float3 by = float3(0.0f);
    for (int i = 0; i < 8; i++) {
        float4 a = u.giveA[i], b = u.giveB[i];
        float2 off = p.xz - a.xz;
        if (a.w == 0.0f || dot(off, off) > 100.0f) continue;
        if (a.w > 0.0f) {
            float h = max(p.y - a.y, 0.0f), lean = max(length(b.xy), 1e-4f);
            float angle = lean * clamp(h / 0.6f, 0.0f, 1.0f) * (clamp(h / b.z, 0.0f, 1.0f) * 0.25f + 0.75f), its = (1.0f - smoothstep(a.w, a.w * 1.35f, length(off))) * h;
            by += float3(b.x / lean * sin(angle), cos(angle) - 1.0f, b.y / lean * sin(angle)) * its;
        } else {
            float3 q = float3(off.x, (p.y - a.y) * 0.7f, off.y);
            float near_ = exp(-dot(q, q) / (a.w * a.w)) * smoothstep(0.2f, 0.9f, length(p.xz - b.zw));
            by += float3(b.x, -0.35f * length(b.xy), b.y) * near_;
        }
    }
    return p + by;
}

static inline float3 treeWorldPos(float3 localPos, TreeInstance inst, constant FrameUniforms &u, thread float3 &outNorm, float3 localNorm) {
    float c = cos(inst.yaw), s = sin(inst.yaw);
    float3 lp = localPos * inst.scale;
    float h2 = localPos.y * localPos.y;
    float sway = sin(u.camPosTime.w * 1.6f + inst.x * 0.07f + inst.z * 0.05f) * 0.11f * h2 * inst.scale * 0.12f;
    float swayZ = cos(u.camPosTime.w * 1.25f + inst.x * 0.05f - inst.z * 0.08f) * 0.06f * h2 * inst.scale * 0.12f;
    lp.x += sway + inst.lean * lp.y;
    lp.z += swayZ;
    float3 rp = float3(lp.x * c + lp.z * s, lp.y, -lp.x * s + lp.z * c);
    outNorm = normalize(float3(localNorm.x * c + localNorm.z * s, localNorm.y, -localNorm.x * s + localNorm.z * c));
    return giveWay(float3(inst.x, inst.y, inst.z) + rp, u);
}

/* ---------------- 3a. Normal-Mapped Procedural Bark (`barkFir` & `barkPine`, `textures.ts` + `siteMaterial.ts`) ---------------- */

struct BarkOut {
    float4 position [[position]];
    float3 worldPos;
    float3 worldNormal;
    float3 color;
    float2 uv;
    float  openAO;
    float  ridgeLit;
};

vertex float4 tree_shadow_vertex(FoliageVertex in [[stage_in]],
                                 uint iid [[instance_id]],
                                 constant FrameUniforms &u [[buffer(1)]],
                                 const device TreeInstance *trees [[buffer(2)]]) {
    float3 dummyN;
    float3 wp = treeWorldPos(in.pos, trees[iid], u, dummyN, in.norm);
    return u.shadowVP * float4(wp, 1.0f);
}

vertex BarkOut tree_bark_vertex(FoliageVertex in [[stage_in]],
                                uint iid [[instance_id]],
                                constant FrameUniforms &u [[buffer(1)]],
                                const device TreeInstance *trees [[buffer(2)]],
                                texture2d<float, access::read> ridgeNear [[texture(4)]],
                                texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    TreeInstance inst = trees[iid];
    float3 wn;
    float3 wp = treeWorldPos(in.pos, inst, u, wn, in.norm);
    BarkOut out;
    out.worldPos = wp;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldNormal = wn;
    out.color = in.color;
    out.uv = in.uv;
    out.openAO = in.snow; /* `open` sky share from `growConifer` / `growPine` */
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    return out;
}

fragment float4 tree_bark_fragment(BarkOut in [[stage_in]],
                                   constant FrameUniforms &u [[buffer(1)]],
                                   depth2d<float, access::sample> shadowMap [[texture(7)]],
                                   texture2d<float, access::sample> barkMap  [[texture(8)]],
                                   texture2d<float, access::sample> barkNorm [[texture(9)]]) {
    constexpr sampler sWrap(mag_filter::linear, min_filter::linear, mip_filter::linear,
                            address::repeat, max_anisotropy(4));
    float3 P = in.worldPos;
    float3 Ng = normalize(in.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 V = normalize(u.camPosTime.xyz - P);
    bool ultra = (u.matParams.z > 0.5f);

    float4 bTex = barkMap.sample(sWrap, in.uv);
    float3 bNrm = barkNorm.sample(sWrap, in.uv).xyz * 2.0f - 1.0f;
    /* Exact `normalScale = 2.0` cotangent-frame bump perturbation (`makeSiteMaterial` in `slopeTrees.ts` L243-244) */
    float3 dp1 = dfdx(P), dp2 = dfdy(P);
    float2 duv1 = dfdx(in.uv), duv2 = dfdy(in.uv);
    float3 dp2perp = cross(dp2, Ng);
    float3 dp1perp = cross(Ng, dp1);
    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invMax = rsqrt(max(dot(T, T), dot(B, B)) + 1e-6f);
    float3 N = normalize(Ng + (T * invMax * bNrm.x + B * invMax * bNrm.y) * 1.65f);

    /* Baked bark albedo tinted by species bark color + wind-packed winter snow ridges on upper limbs & leaning trunks */
    /* (Baked in the screen's colours, as the cards are: taken as light as it stood, every trunk was orange.) */
    float3 albedo = srgbToLinear(bTex.rgb) * in.color;
    float limbSnow = smoothstep(0.45f, 0.78f, Ng.y) * smoothstep(0.32f, 0.72f, farNoise(P.xz * 0.85f + 2.1f));
    albedo = mix(albedo, float3(0.89f, 0.92f, 0.97f), limbSnow);

    float sh = sampleSunShadow(shadowMap, u.shadowVP, P, Ng, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float directLit = min(sh, mix(0.28f, 1.0f, in.ridgeLit)) * cloudLit;

    float open = clamp(0.32f + 0.68f * in.openAO, 0.30f, 1.0f);
    float ndl = max(dot(N, L), 0.0f);
    float wrapSnow = max((dot(N, L) + 0.24f) / 1.24f - ndl, 0.0f) * limbSnow;
    BrowserLight bl = browserLightOf(u);

    /* Matte bark with cool-blue snow subsurface wrap on snow-ridged upper boughs */
    float3 lit = albedo * (actorSkyLight(bl, N.y) * open + bl.sun * (ndl * directLit))
               + bl.sun * (float3(0.68f, 0.84f, 1.00f) * (wrapSnow * 0.22f * directLit))
               + albedo * evalTorchLight(P, N, u);
    lit = applyAlpineFog(lit, P, u);
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* ---------------- 3b. Conifer 3D `boughSprig` & Needle/Pine Cards (`planting.ts` + `vegetation.ts` + `slopeTrees.ts`) ---------------- */

struct FoliageShadowOut {
    float4 position [[position]];
    float2 uv;
};

struct FoliageOut {
    float4 position [[position]];
    float3 worldPos;
    float3 worldNormal;
    float3 color;
    float2 uv;
    float  faceUp;
    float  ridgeLit;
};

vertex FoliageShadowOut tree_foliage_shadow_vertex(FoliageVertex in [[stage_in]],
                                                   uint iid [[instance_id]],
                                                   constant FrameUniforms &u [[buffer(1)]],
                                                   const device TreeInstance *trees [[buffer(2)]]) {
    float3 dummyN;
    float3 wp = treeWorldPos(in.pos, trees[iid], u, dummyN, in.norm);
    FoliageShadowOut out;
    out.position = u.shadowVP * float4(wp, 1.0f);
    out.uv = in.uv;
    return out;
}

fragment void tree_foliage_shadow_fragment(FoliageShadowOut in [[stage_in]],
                                           texture2d<float, access::sample> coniferAtlas [[texture(8)]]) {
    constexpr sampler s(mag_filter::linear, min_filter::linear, mip_filter::linear,
                        address::clamp_to_edge);
    float a = coniferAtlas.sample(s, in.uv).a;
    if (a < 0.34f) discard_fragment();
}

vertex FoliageOut tree_foliage_vertex(FoliageVertex in [[stage_in]],
                                      uint iid [[instance_id]],
                                      constant FrameUniforms &u [[buffer(1)]],
                                      const device TreeInstance *trees [[buffer(2)]],
                                      texture2d<float, access::read> ridgeNear [[texture(4)]],
                                      texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    TreeInstance inst = trees[iid];
    float3 wn;
    float3 wp = treeWorldPos(in.pos, inst, u, wn, in.norm);
    /* Fine per-bough wind flutter matching `vegetation.ts` */
    float flutter = sin(u.camPosTime.w * 2.4f + wp.x * 0.55f + wp.z * 0.48f + wp.y * 0.3f) * 0.032f * max(in.pos.y, 0.0f);
    wp.x += flutter;
    wp.y += flutter * 0.35f;

    /* Per-tree hue variation on evergreen needles (`leafOf` in `slopeTrees.ts` L137) */
    float3 treeVar = mix(float3(0.86f, 0.93f, 0.88f), float3(1.12f, 1.07f, 0.95f), inst.tint);

    FoliageOut out;
    out.worldPos = wp;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldNormal = wn;
    out.color = in.color * treeVar;
    out.uv = in.uv;
    out.faceUp = in.snow; /* Upward card alignment `faceUp` for exact world-space snow pillow calculation! */
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    return out;
}

fragment float4 tree_foliage_fragment(FoliageOut in [[stage_in]],
                                      bool frontFacing [[front_facing]],
                                      constant FrameUniforms &u [[buffer(1)]],
                                      depth2d<float, access::sample> shadowMap [[texture(7)]],
                                      texture2d<float, access::sample> coniferAtlas [[texture(8)]]) {
    constexpr sampler s(mag_filter::linear, min_filter::linear, mip_filter::linear,
                        address::clamp_to_edge, max_anisotropy(4));
    float4 card = coniferAtlas.sample(s, in.uv);
    bool msaaOn = (u.postParams.w > 0.5f);
    float cut = msaaOn ? 0.14f : 0.34f;
    if (card.a < cut) discard_fragment();

    float3 P = in.worldPos;
    float3 N = normalize(in.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 viewVec = u.camPosTime.xyz - P;
    float dist = length(viewVec);
    float3 V = viewVec / max(dist, 1e-4f);
    bool ultra = (u.matParams.z > 0.5f);

    /* Per-texel winter snow pillows on upper conifer boughs (`vegetation.ts` Phase 2): crisp SNOW_COL pillows with cool-blue snow
     * subsurface scattering, powder sheen, and suppressed yellow-green leaf translucency over deep spruce undersides. */
    float drift = farNoise(float2(P.x * 0.45f + 3.1f, P.z * 0.45f + P.y * 0.25f)) * 0.67f
                + farNoise(float2(P.x * 0.90f + 6.2f, P.z * 0.90f + P.y * 0.50f)) * 0.33f;
    float lump  = 0.5f + 0.5f * sin(P.x * 5.3f + P.z * 3.7f) * sin(P.z * 6.1f - P.y * 4.3f);
    float crownUp = max(N.y, 0.0f);
    /* (A pine's brushes hold it only in clumps on top, dark between: laid as thick as on a spruce's flat boughs, they were puffs of wool.) */
    float pineBrush = (in.uv.x > 0.5f && in.uv.y < 0.5f) ? 0.26f + 0.22f * in.uv.y * 2.0f : 0.0f;
    float snowW = smoothstep(0.0f, 1.0f, (crownUp * 0.52f + in.faceUp * 0.38f + (drift - 0.46f) * 0.48f + (lump - 0.5f) * 0.24f - 0.48f - pineBrush) / 0.32f);

    float3 cardLin = srgbToLinear(card.rgb);
    float3 evergreen = in.color * cardLin;
    float3 snowCol   = float3(0.89f, 0.92f, 0.97f) * (0.86f + 0.14f * card.r);
    float sideShade = frontFacing ? 1.0f : 0.84f;
    float3 albedo = mix(evergreen, snowCol, snowW * 0.82f) * sideShade;

    float sh = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float directLit = min(sh, mix(0.28f, 1.0f, in.ridgeLit)) * cloudLit;
    float nightAmt = u.wxParams.x;
    BrowserLight bl = browserLightOf(u);

    float ndlRaw = dot(N, L);
    float ndl = max(ndlRaw, 0.0f);
    float ndv = saturate(dot(N, V));
    /* Bare needles transmit warm yellow-green light; snow pillows suppress green transmission and take cool-blue snow SSS instead. */
    float against = pow(max(dot(-V, L), 0.0f), 3.0f);
    float behind  = max(-ndlRaw, 0.0f);
    float3 trans  = albedo * float3(1.20f, 1.25f, 0.55f) * (against * 0.90f + behind * 0.22f) * (1.0f - snowW);
    float wrapS = max((ndlRaw + 0.24f) / 1.24f - ndl, 0.0f);
    float3 snowSss = (float3(0.68f, 0.84f, 1.00f) * (wrapS * 0.24f) + float3(0.95f, 0.98f, 1.00f) * (pow(1.0f - ndv, 3.2f) * ndl * 0.20f)) * snowW;

    float3 H = normalize(L + V);
    float directSpec = pow(max(dot(N, H), 0.0f), mix(18.0f, 34.0f, snowW)) * mix(0.06f, 0.22f, snowW) * directLit;

    float3 skyIrr = mix(actorSkyLight(bl, N.y), landSkyLight(bl, N.y), snowW * 0.65f);
    float3 lit = albedo * (skyIrr + bl.sun * (ndl * directLit))
               + bl.sun * ((trans * 0.50f + snowSss) * directLit + directSpec);

    /* Crisp snow crystal sparkle on sunlit snow-pillowed upper boughs */
    if (snowW > 0.18f && directLit > 0.15f && nightAmt < 0.5f) {
        float3 glint = computeSnowGlint(P, N, L, V, dist, 0.30f * snowW, ultra);
        lit += bl.sun * glint * (directLit * 0.72f * 3.14159265f);
    }

    lit += albedo * evalTorchLight(P, N, u);
    lit = applyAlpineFog(lit, P, u);
    float outAlpha = msaaOn ? saturate((card.a - 0.14f) / 0.42f) : 1.0f;
    return float4(maybeToneMap(lit, u), outAlpha);
}

/* ---------------- 3c. Distant Painted `farTrees` Billboards (`slopeTrees.ts` L215-226) ---------------- */

vertex FoliageOut tree_far_vertex(FoliageVertex in [[stage_in]],
                                  uint iid [[instance_id]],
                                  constant FrameUniforms &u [[buffer(1)]],
                                  const device TreeInstance *trees [[buffer(2)]],
                                  texture2d<float, access::read> ridgeNear [[texture(4)]],
                                  texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    TreeInstance inst = trees[iid];
    float3 wn;
    float3 wp = treeWorldPos(in.pos, inst, u, wn, in.norm);

    /* `farTrees` in `slopeTrees.ts`: only sets one tree a little apart from the next; its green and its white are the card's */
    float k = 0.80f + 0.30f * fract(inst.tint * 7.3f);
    float3 col = ((inst.tint < 0.333f) ? float3(0.92f, 0.97f, 1.00f)
               : ((inst.tint < 0.666f) ? float3(0.97f, 1.00f, 0.97f) : float3(1.00f, 0.99f, 0.94f))) * k;

    FoliageOut out;
    out.worldPos = wp;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldNormal = normalize(float3(wn.x * 0.4f, 0.82f, wn.z * 0.4f));
    out.color = col;
    out.uv = in.uv;
    out.faceUp = 0.45f;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    return out;
}

fragment float4 tree_far_fragment(FoliageOut in [[stage_in]],
                                  constant FrameUniforms &u [[buffer(1)]],
                                  texture2d<float, access::sample> coniferAtlas [[texture(8)]]) {
    constexpr sampler s(mag_filter::linear, min_filter::linear, mip_filter::linear,
                        address::clamp_to_edge);
    float4 card = coniferAtlas.sample(s, in.uv);
    bool msaaOn = (u.postParams.w > 0.5f);
    if (card.a < (msaaOn ? 0.18f : 0.38f)) discard_fragment();

    float3 P = in.worldPos;
    float3 N = normalize(in.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float directLit = mix(0.32f, 1.0f, in.ridgeLit) * sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    BrowserLight bl = browserLightOf(u);

    /* (The painted card decoded from sRGB as the near boughs' is; its needles tinted green and the snow on them not, `snowed` in
     * `vegetation.ts`.) */
    float tone = srgbToLinear(card.rgb).r;
    float3 albedo = in.color * tone * mix(float3(0.44f, 0.62f, 0.47f), float3(0.86f, 0.90f, 0.96f), smoothstep(0.30f, 0.50f, tone));
    float3 lit = albedo * (actorSkyLight(bl, N.y) + bl.sun * (max(dot(N, L), 0.15f) * directLit));
    lit = applyAlpineFog(lit, P, u);
    float outAlpha = msaaOn ? saturate((card.a - 0.18f) / 0.45f) : 1.0f;
    return float4(maybeToneMap(lit, u), outAlpha);
}

/* ---------------- 3d. Grounded Tree Contact-Shadow Discs (`slopeTrees.ts` L325-347) ---------------- */

struct TreeDiscOut {
    float4 position [[position]];
    float2 uv;
    float  nightAmt;
    float  distFade;
};

vertex TreeDiscOut tree_shadow_disc_vertex(FoliageVertex in [[stage_in]],
                                           uint iid [[instance_id]],
                                           constant FrameUniforms &u [[buffer(1)]],
                                           const device TreeInstance *trees [[buffer(2)]]) {
    TreeInstance inst = trees[iid];
    float r = inst.scale * 0.48f;
    float3 wp = float3(inst.x + in.pos.x * r, inst.y + 0.90f /* (the trees stand 0.8 m deep: `HM_SNOW_DEEPER`) */, inst.z + in.pos.z * r);
    TreeDiscOut out;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.uv = in.uv;
    out.nightAmt = u.wxParams.x;
    float dist = length(wp - u.camPosTime.xyz);
    out.distFade = 1.0f - smoothstep(650.0f, 1600.0f, dist);
    return out;
}

fragment float4 tree_shadow_disc_fragment(TreeDiscOut in [[stage_in]],
                                          constant FrameUniforms &u [[buffer(1)]]) {
    float d = length(in.uv - float2(0.5f));
    float a = smoothstep(0.50f, 0.08f, d) * 0.40f * in.distFade;
    if (a < 0.01f) discard_fragment();
    /* Modulate contact-shadow color by live sky irradiance so tree bases never glow slate-blue in dark ridge shadows or at night. */
    BrowserLight bl = browserLightOf(u);
    float3 shadowCol = bl.land * float3(0.24f, 0.30f, 0.42f);
    return float4(maybeToneMap(shadowCol, u), a);
}

/* ---------------- 3e. 1:1 Sculpted Snow Kickers (`kickerParts.snow` + `kickerParts.dye` in `game/slope.ts` L1425-1450) ---------------- */

struct KickerOut {
    float4 position [[position]];
    float3 worldPos;
    float3 worldNormal;
    float3 acrossDir;
    float2 uv;
    float  ridgeLit;
};

vertex float4 kicker_shadow_vertex(FoliageVertex in [[stage_in]],
                                   constant FrameUniforms &u [[buffer(1)]]) {
    return u.shadowVP * float4(in.pos, 1.0f);
}

vertex KickerOut kicker_vertex(FoliageVertex in [[stage_in]],
                               constant FrameUniforms &u [[buffer(1)]],
                               texture2d<float, access::read> ridgeNear [[texture(4)]],
                               texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    KickerOut out;
    out.worldPos    = in.pos;
    out.position    = u.viewProj * float4(in.pos, 1.0f);
    out.worldNormal = normalize(in.norm);
    out.acrossDir   = normalize(in.color); /* stores kicker lateral unit vector (lx, 0, lz) for corduroy ridges */
    out.uv          = in.uv;
    out.ridgeLit    = sampleRidgeLit(ridgeNear, ridgeFar, u, in.pos.xz);
    return out;
}

static inline float3 shadeKickerSurface(float3 P, float3 N, float3 albedo, float glintAmt,
                                        float ridgeLit, constant FrameUniforms &u,
                                        depth2d<float, access::sample> shadowMap) {
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 viewVec = u.camPosTime.xyz - P;
    float farDist = length(viewVec);
    float3 V = viewVec / max(farDist, 1e-4f);
    bool ultra = (u.matParams.z > 0.5f);

    float pcfShadow = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis    = min(pcfShadow, ridgeLit) * cloudLit;

    float ndl = dot(N, L);
    float directDiff = max(ndl, 0.0f);

    BrowserLight bl = browserLightOf(u);
    float3 irradiance = landSkyLight(bl, N.y);

    float wrap = max(max(ndl + 0.24f, 0.0f) / 1.24f - directDiff, 0.0f);
    float rim  = pow(max(dot(-V, L), 0.0f), 3.0f) * pow(1.0f - max(dot(N, V), 0.0f), 2.0f);
    float sheen = pow(1.0f - max(dot(N, V), 0.0f), 3.2f) * directDiff * 0.22f;
    float3 sss = (float3(0.68f, 0.84f, 1.0f) * (wrap * 0.22f)
                + float3(1.0f, 0.96f, 0.90f) * (rim * 0.28f)
                + float3(0.95f, 0.98f, 1.00f) * sheen) * sunVis;

    float3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0f), 34.0f) * 0.42f * sunVis;
    float3 glint = computeSnowGlint(P, N, L, V, farDist, glintAmt, ultra) * glintSun(sunVis);
    float3 lit = albedo * (irradiance + bl.sun * (directDiff * sunVis) + evalTorchLight(P, N, u))
               + bl.sun * (sss + spec + glint * 3.14159265f);
    return applyAlpineFog(lit, P, u);
}

/* Exact port of `kickerParts.snow` (`game/slope.ts` + `siteMaterial.ts`): 6 cm groomed corduroy + macro sheen + ice glints */
fragment float4 kicker_snow_fragment(KickerOut in [[stage_in]],
                                     constant FrameUniforms &u [[buffer(1)]],
                                     depth2d<float, access::sample> shadowMap [[texture(7)]],
                                     texture2d<float, access::sample> turfMap [[texture(10)]]) {
    constexpr sampler sWrap(filter::linear, mip_filter::linear, address::repeat);
    float3 P = in.worldPos;
    float deckMask = smoothstep(0.72f, 0.92f, normalize(in.worldNormal).y);
    float kRidgePos = (in.uv.x * 9.0f) / 0.06f;
    float2 dr = float2(dfdx(kRidgePos), dfdy(kRidgePos));
    float kRidgeSeen = (1.0f - smoothstep(0.08f, 0.22f, length(dr))) * deckMask;
    float kRidge = sin(fract(kRidgePos) * 6.2831853f) * kRidgeSeen;
    float kMacro = turfMap.sample(sWrap, P.xz / 41.0f + 0.37f).r;

    /* Seamless match to groomed piste snow albedo (`0.89, 0.92, 0.97` SNOW_COL), corduroy fading smoothly off kicker side-walls */
    float3 albedo = float3(0.89f, 0.92f, 0.97f) * mix(0.94f, 1.04f, kMacro) * (1.0f + kRidge * 0.015f);
    float3 cordTilt = in.acrossDir * (cos(fract(kRidgePos) * 6.2831853f) * 0.10f * kRidgeSeen);
    float3 N = normalize(in.worldNormal + cordTilt);

    float3 lit = shadeKickerSurface(P, N, albedo, 0.28f, in.ridgeLit, u, shadowMap);
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* Exact port of `kickerParts.dye` (`game/slope.ts` L1438-1445): feathered sprayed alpine-blue food colouring across lip */
fragment float4 kicker_dye_fragment(KickerOut in [[stage_in]],
                                    constant FrameUniforms &u [[buffer(1)]],
                                    depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    float3 P = in.worldPos;
    float2 duv = in.uv;
    float sprayN = fract(sin(dot(floor(P.xz * 18.0f), float2(12.9898f, 78.233f))) * 43758.5453f);
    float spraySoft = sin(P.x * 7.3f + P.z * 5.1f) * 0.12f + sin(P.x * 19.7f - P.z * 14.3f) * 0.08f;
    float edgeV = smoothstep(0.0f, 0.28f, duv.y + spraySoft) * (1.0f - smoothstep(0.72f, 1.0f, duv.y - spraySoft));
    float edgeU = smoothstep(0.0f, 0.04f, duv.x) * (1.0f - smoothstep(0.96f, 1.0f, duv.x));
    float alpha = edgeV * edgeU * (sprayN * 0.22f + 0.66f);
    if (alpha < 0.02f) discard_fragment();

    float3 albedo = mix(float3(0.14f, 0.34f, 0.72f), float3(0.24f, 0.48f, 0.84f), sprayN);
    float3 lit = shadeKickerSurface(P, normalize(in.worldNormal), albedo, 0.24f, in.ridgeLit, u, shadowMap);
    return float4(maybeToneMap(lit, u), alpha);
}

/* Exact animated flanking kicker lip flags (`game/slope.ts` L1423, L1467, L1484): wind-fluttering orange pennants */
vertex PropOut kicker_flag_vertex(FoliageVertex in [[stage_in]],
                                  constant FrameUniforms &u [[buffer(1)]],
                                  texture2d<float, access::read> ridgeNear [[texture(4)]],
                                  texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    /* in.pos = pole base (px, py, pz); in.norm = local vertex (0, ly, lz);
     * in.color = (turn, kIndex, sideIndex); in.uv.x = faceSign (+1/-1) */
    float t = u.camPosTime.w;
    float turn = in.color.x
               + 0.24f * sin(t * 5.1f + in.color.y * 1.7f + in.color.z * 2.3f)
               + 0.09f * sin(t * 12.3f + in.color.y + in.color.z);
    float sy = sin(turn), cy = cos(turn);
    float3 lp = in.norm;
    /* Rotate local (0, ly, lz) around Y by `turn` (Three.js rotation.y convention: x' = z*sin + x*cos, z' = z*cos - x*sin) */
    float3 rp = float3(lp.x * cy + lp.z * sy, lp.y, -lp.x * sy + lp.z * cy);
    float3 wp = in.pos + rp;
    float3 wn = normalize(float3(cy * in.uv.x, 0.0f, -sy * in.uv.x));

    PropOut out;
    out.worldPos = wp;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldNormal = wn;
    out.color = float3(0.871f, 0.195f, 0.010f); /* 0xf07a1a, linear as three takes a hex colour */
    out.emissive = 0.0f;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    out.localXZ = float2(0.0f);
    return out;
}

/* ---------------- 4. Frost-Shattered Snow-Capped Alpine Boulders (`slopeRocks.ts`) ---------------- */

static inline float3 boulderWorldPos(float3 lp, BoulderInstance b, thread float3 &outN, float3 ln) {
    float3 sp = lp * float3(b.sx, b.sy, b.sz);
    float cp = cos(b.pitch), spc = sin(b.pitch);
    float3 p1 = float3(sp.x, sp.y * cp - sp.z * spc, sp.y * spc + sp.z * cp);
    float3 n1 = float3(ln.x, ln.y * cp - ln.z * spc, ln.y * spc + ln.z * cp);
    float cy = cos(b.yaw), sy = sin(b.yaw);
    outN = normalize(float3(n1.x * cy + n1.z * sy, n1.y, -n1.x * sy + n1.z * cy));
    return float3(b.x, b.y, b.z) + float3(p1.x * cy + p1.z * sy, p1.y, -p1.x * sy + p1.z * cy);
}

vertex float4 boulder_shadow_vertex(MeshVertex in [[stage_in]],
                                    uint iid [[instance_id]],
                                    constant FrameUniforms &u [[buffer(1)]],
                                    const device BoulderInstance *boulders [[buffer(2)]]) {
    float3 dummyN;
    float3 wp = boulderWorldPos(in.pos, boulders[iid], dummyN, in.norm);
    return u.shadowVP * float4(wp, 1.0f);
}

vertex PropOut boulder_vertex(MeshVertex in [[stage_in]],
                              uint iid [[instance_id]],
                              constant FrameUniforms &u [[buffer(1)]],
                              const device BoulderInstance *boulders [[buffer(2)]],
                              texture2d<float, access::read> ridgeNear [[texture(4)]],
                              texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    float3 wn;
    float3 wp = boulderWorldPos(in.pos, boulders[iid], wn, in.norm);
    PropOut out;
    out.worldPos = wp;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldNormal = wn;
    out.color = float3(1.0f);
    out.emissive = 0.0f;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    out.localXZ = float2(0.0f);
    return out;
}

/* Exact port of `boulderMaterial()` in `game/slopeRocks.ts` */
fragment float4 boulder_fragment(PropOut in [[stage_in]],
                                 constant FrameUniforms &u [[buffer(1)]],
                                 depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    float3 P = in.worldPos;
    float3 N = normalize(in.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 viewVec = u.camPosTime.xyz - P;
    float dist = length(viewVec);
    float3 V = viewVec / max(dist, 1e-4f);
    bool ultra = (u.matParams.z > 0.5f);

    float broad = farNoise(P.xz * 0.55f + P.y * 0.35f + 2.3f);
    float fine  = farNoise(P.xz * 3.4f  + P.y * 2.1f  + 7.1f);
    /* Finite-difference 3D granite fracture micro-normals so 320-tri facets read as chiseled alpine granite up close. */
    float2 gA = farNoiseSlope(P.xz * 2.1f + P.y * 1.4f + 4.7f) * 0.28f;
    float2 gB = farNoiseSlope(P.xz * 7.2f - P.y * 4.5f + 11.3f) * 0.14f;
    float3 rockN = normalize(N - float3(gA.x + gB.x, (gA.x - gB.y) * 0.35f, gA.y + gB.y));
    float lichen = smoothstep(0.56f, 0.78f, farNoise(P.xz * 1.8f + 14.7f)) * smoothstep(0.05f, 0.55f, N.y);

    float3 rockBase = mix(float3(0.24f, 0.245f, 0.26f), float3(0.42f, 0.40f, 0.38f), broad) * mix(0.82f, 1.12f, fine);
    float3 rock = mix(rockBase, float3(0.46f, 0.42f, 0.30f), lichen * 0.32f);

    float cap = smoothstep(0.46f, 0.70f, N.y + (broad - 0.5f) * 0.24f + (fine - 0.5f) * 0.14f);
    float lipAo = 1.0f - cap * (1.0f - cap) * 0.34f;
    float3 snow = float3(0.89f, 0.92f, 0.97f) * mix(0.95f, 1.04f, broad);
    float3 albedo = mix(rock, snow, cap) * lipAo;
    float3 finalN = normalize(mix(rockN, N, cap * 0.75f));

    float pcf = sampleSunShadow(shadowMap, u.shadowVP, P, finalN, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis = min(pcf, in.ridgeLit) * cloudLit;

    float ndlRaw = dot(finalN, L);
    float ndl = max(ndlRaw, 0.0f);
    float ndv = saturate(dot(finalN, V));
    BrowserLight bl = browserLightOf(u);
    float wrapS = max((ndlRaw + 0.24f) / 1.24f - ndl, 0.0f);
    float3 sss = (float3(0.68f, 0.84f, 1.00f) * (wrapS * 0.22f) + float3(0.95f, 0.98f, 1.00f) * (pow(1.0f - ndv, 3.2f) * ndl * 0.22f)) * cap * sunVis;
    float3 glint = computeSnowGlint(P, finalN, L, V, dist, cap * 0.42f, ultra) * glintSun(sunVis);

    float3 lit = albedo * (landSkyLight(bl, finalN.y) + bl.sun * (ndl * sunVis) + evalTorchLight(P, finalN, u))
               + bl.sun * (sss + glint * 3.14159265f);
    lit = applyAlpineFog(lit, P, u);
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* ---------------- 5. Piste Poles, Slalom Gates, Village, Kickers & Skier ---------------- */

vertex PropOut pole_vertex(MeshVertex in [[stage_in]],
                           uint iid [[instance_id]],
                           constant FrameUniforms &u [[buffer(1)]],
                           const device PoleInstance *poles [[buffer(2)]]) {
    PoleInstance p = poles[iid];
    float3 lp = in.pos;
    bool isFlag = in.emissive > 0.5f;
    if (isFlag && p.flagYaw < 0.0f) {
        lp = float3(0.0f);
    } else if (isFlag) {
        lp.z += sin(u.camPosTime.w * 7.5f + p.x * 0.2f + lp.x * 4.0f) * 0.07f * lp.x;
    }
    lp.y *= p.height;

    float yaw = p.flagYaw >= 0.0f ? p.flagYaw : 0.0f;
    float c = cos(yaw), s = sin(yaw);
    float3 rp = float3(lp.x * c + lp.z * s, lp.y, -lp.x * s + lp.z * c);
    float3 rn = normalize(float3(in.norm.x * c + in.norm.z * s, in.norm.y, -in.norm.x * s + in.norm.z * c));

    PropOut out;
    out.worldPos = float3(p.x, p.y, p.z) + rp;
    out.position = u.viewProj * float4(out.worldPos, 1.0f);
    out.worldNormal = rn;
    out.color = in.color * float3(p.r, p.g, p.b);
    out.emissive = 0.0f;
    out.ridgeLit = 1.0f;
    out.localXZ = float2(0.0f);
    return out;
}

vertex float4 static_shadow_vertex(MeshVertex in [[stage_in]],
                                   constant FrameUniforms &u [[buffer(1)]]) {
    return u.shadowVP * float4(in.pos, 1.0f);
}

vertex PropOut static_vertex(MeshVertex in [[stage_in]],
                             constant FrameUniforms &u [[buffer(1)]],
                             texture2d<float, access::read> ridgeNear [[texture(4)]],
                             texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    PropOut out;
    out.worldPos = in.pos;
    out.position = u.viewProj * float4(in.pos, 1.0f);
    out.worldNormal = normalize(in.norm);
    out.color = in.color;
    out.emissive = in.emissive;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, in.pos.xz);
    out.localXZ = float2(0.0f);
    return out;
}

fragment float4 prop_fragment(PropOut in [[stage_in]],
                              constant FrameUniforms &u [[buffer(1)]],
                              depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    /* Walkable interior roof cutaway (`seeThrough.room` in `slopeVillage.ts`) */
    if (u.roomCut.z > 0.5f) {
        float2 dRoom = in.worldPos.xz - u.roomCut.xy;
        if (dot(dRoom, dRoom) < u.roomCut.z * u.roomCut.z && in.worldPos.y > u.roomCut.w) {
            discard_fragment();
        }
    }

    float3 N = normalize(in.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 V = normalize(u.camPosTime.xyz - in.worldPos);
    bool ultra = (u.matParams.z > 0.5f);

    float pcf = sampleSunShadow(shadowMap, u.shadowVP, in.worldPos, N, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(in.worldPos.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis = min(pcf, in.ridgeLit) * cloudLit;

    /* Exact `slopeSplatter.ts` organic ragged blood-blot + satellite droplets cutout (`emissive < -0.5f`)! */
    bool isSplatter = (in.emissive < -0.5f);
    if (isSplatter) {
        float2 p = in.localXZ;
        float r = length(p);
        float ang = atan2(p.y, p.x);
        float seed = fract(sin(dot(floor(in.worldPos.xz * 2.0f), float2(12.9898f, 78.233f))) * 43758.5453f) * 6.283f;
        float ragged = 0.26f + 0.07f * sin(ang * 5.0f + seed) + 0.05f * cos(ang * 9.0f - seed * 1.7f) + 0.03f * sin(ang * 13.0f + seed * 2.3f);
        bool hit = (r < ragged);
        if (!hit && r < 0.49f) {
            for (int k = 0; k < 8; k++) {
                float fk = float(k);
                float a = seed + fk * 0.7854f + 0.35f * sin(fk * 3.7f + seed);
                float d = 0.29f + 0.14f * fract(sin(fk * 19.3f + seed) * 437.5f);
                float sr = 0.025f + 0.030f * fract(cos(fk * 27.1f + seed) * 231.7f);
                if (length(p - float2(cos(a), sin(a)) * d) < sr) { hit = true; break; }
            }
        }
        if (!hit) discard_fragment();
    }

    /* Rich procedural architectural materials (`brick.ts`, `builtMaterials.ts`, `buildings.ts`)! */
    float3 baseCol = in.color;
    bool isSnowProp = false;
    bool isGlacialIce = false;
    bool isDungWater = false;
    bool isGodRay = false;
    float dungWet = 0.0f;
    float dungDamp = 0.0f;
    if (!isSplatter) {
        float3 gp = in.worldPos;
        if (u.wxParams.w > 0.5f && in.emissive > 0.35f && baseCol.r > 0.62f && baseCol.g > 0.75f && baseCol.b > 0.88f) {
            /* Volumetric crack-of-day sunlight shaft: Fresnel edge softness + drifting dust shimmer bands */
            isGodRay = true;
            float shaftFade = pow(saturate(abs(dot(N, V))), 1.35f);
            float dustBand = 0.65f + 0.35f * farNoise(float2((gp.x + gp.z) * 1.1f, gp.y * 0.45f + u.camPosTime.w * 0.35f));
            baseCol *= shaftFade * dustBand;
        } else if (in.emissive > 0.55f && baseCol.r > 0.72f && baseCol.g > 0.45f && baseCol.b < 0.65f && abs(N.y) < 0.45f) {
            /* Warm mullioned cottage window (`buildings.ts`): dark timber cross muntin bars + warm hearth glow! */
            float wx = (abs(N.x) > abs(N.z)) ? gp.z : gp.x;
            float2 wuv = fract(float2(wx * 1.45f, gp.y * 1.35f));
            float frame = step(0.08f, wuv.x) * step(wuv.x, 0.92f) * step(0.08f, wuv.y) * step(wuv.y, 0.92f);
            float mullX = smoothstep(0.03f, 0.055f, abs(wuv.x - 0.5f));
            float mullY = smoothstep(0.03f, 0.055f, abs(wuv.y - 0.5f));
            float pane  = frame * mullX * mullY;
            float flicker = 0.92f + 0.08f * sin(u.camPosTime.w * 4.3f + floor(gp.x) * 3.1f + floor(gp.z) * 5.7f);
            float warmGrad = mix(1.18f, 0.78f, wuv.y);
            baseCol = mix(float3(0.14f, 0.10f, 0.07f), baseCol * warmGrad * flicker, pane);
        } else if (u.wxParams.w > 0.5f && in.emissive < 0.25f && baseCol.b > baseCol.r * 1.85f && baseCol.g > baseCol.r * 1.45f && abs(N.y) > 0.82f) {
            /* Reflective rippled dungeon / Deeps flooded water: animated dual-wave ripples + glossy reflections */
            isDungWater = true;
            float tW = u.camPosTime.w;
            float2 r1 = farNoiseSlope(gp.xz * 1.75f + float2(tW * 0.42f, -tW * 0.28f)) * 0.16f;
            float2 r2 = farNoiseSlope(gp.xz * 3.60f + float2(-tW * 0.34f, tW * 0.48f) + 5.7f) * 0.09f;
            N = normalize(float3(-(r1.x + r2.x), 1.0f, -(r1.y + r2.y)));
            float caustic = smoothstep(0.56f, 0.88f, farNoise(gp.xz * 2.4f + float2(tW * 0.3f, tW * 0.2f)));
            baseCol = mix(baseCol * 0.45f, float3(0.06f, 0.24f, 0.34f), 0.55f) + float3(0.05f, 0.14f, 0.18f) * caustic;
            dungWet = 1.0f;
            dungDamp = 1.0f;
        } else if (in.emissive < 0.35f && baseCol.b > baseCol.r * 1.18f && baseCol.b > 0.52f) {
            /* Snell-refracted glacial ice (Ice Jump, Spires, Escape Tunnel, Deeps crystals, chalet eave icicles) */
            isGlacialIce = true;
            float2 iGrad = farNoiseSlope(gp.xz * 2.6f + gp.y * 1.9f) * 0.16f
                         + farNoiseSlope(gp.xz * 7.8f - gp.y * 5.2f + 4.1f) * 0.08f;
            N = normalize(N - float3(iGrad.x, iGrad.x * 0.25f, iGrad.y));
            float3 refr = refract(-V, N, 1.0f / 1.31f);
            float3 pIn = gp + refr * 0.35f;
            float crack1 = smoothstep(0.88f, 0.985f, 1.0f - abs(farNoise(pIn.xz * 1.4f + pIn.y * 0.9f) * 2.0f - 1.0f));
            float crack2 = smoothstep(0.90f, 0.99f,  1.0f - abs(farNoise(pIn.xy * 2.9f + pIn.z * 1.7f + 6.3f) * 2.0f - 1.0f));
            float depthVar = farNoise(pIn.xz * 0.8f + pIn.y * 0.6f);
            baseCol = mix(baseCol * float3(0.62f, 0.84f, 1.0f), baseCol * float3(0.88f, 0.96f, 1.05f), depthVar)
                    + float3(0.32f, 0.48f, 0.58f) * saturate(crack1 * 0.85f + crack2 * 0.55f);
        } else if (in.emissive < 0.15f) {
            float wallU = (abs(N.x) > abs(N.z)) ? gp.z : gp.x;
            float sat = max(baseCol.r, max(baseCol.g, baseCol.b)) - min(baseCol.r, min(baseCol.g, baseCol.b));
            if (u.wxParams.w < 0.5f && sat < 0.08f && baseCol.r > 0.78f) {
                /* Snow-draped mound cap / roof snow matching terrain snow palette cleanly */
                isSnowProp = true;
                float sGrain = farNoise(gp.xz * 1.6f) * 0.6f + farNoise(gp.xz * 5.2f) * 0.4f;
                float2 sSlope = farNoiseSlope(gp.xz * 0.75f) * 0.16f + farNoiseSlope(gp.xz * 2.4f) * 0.06f;
                N = normalize(N - float3(sSlope.x, 0.0f, sSlope.y));
                baseCol = float3(0.79f, 0.83f, 0.90f) * mix(0.95f, 1.04f, sGrain);
            } else if (u.wxParams.w < 0.5f && abs(N.y) < 0.35f && baseCol.r > baseCol.b + 0.06f && baseCol.r < 0.65f) {
                /* Warm horizontal Alpine timber logs & chinking (`builtMaterials.ts`) */
                float logRow = fract(gp.y * 3.4f);
                float seam = smoothstep(0.0f, 0.10f, logRow) * smoothstep(1.0f, 0.90f, logRow);
                float grain = farNoise(float2(wallU * 2.4f, gp.y * 16.0f));
                float roundShade = 0.86f + 0.22f * sin(logRow * 3.14159f);
                baseCol *= mix(0.58f, roundShade * (0.90f + 0.20f * grain), seam);
            } else if (abs(N.y) < 0.38f && sat < 0.14f && baseCol.r < 0.78f && (u.wxParams.w > 0.5f || (baseCol.r > 0.48f && baseCol.r < 0.72f))) {
                if (u.wxParams.w > 0.5f) {
                    /* Sculpted ARPG Dungeon Ashlar Masonry: deep recessed mortar, chiseled bevels, damp moss & soot */
                    float row = floor(gp.y * 2.4f);
                    float by = fract(gp.y * 2.4f);
                    float bu = wallU * 1.15f + fmod(row, 2.0f) * 0.5f;
                    float bx = fract(bu);
                    float mortar = smoothstep(0.03f, 0.085f, bx) * smoothstep(0.97f, 0.915f, bx)
                                 * smoothstep(0.05f, 0.12f, by)  * smoothstep(0.95f, 0.88f, by);
                    float blockHash = farHash(float2(floor(bu), row));
                    float pit = farNoise(float2(wallU * 9.0f, gp.y * 9.0f));
                    float bevelEdge = min(min(bx, 1.0f - bx), min(by, 1.0f - by));
                    float bevelHi = smoothstep(0.06f, 0.12f, bevelEdge) * (1.0f - smoothstep(0.12f, 0.22f, bevelEdge));
                    float3 blockTint = mix(float3(0.88f, 0.88f, 0.92f), float3(1.12f, 0.98f, 0.86f), blockHash);
                    float3 stoneCol = baseCol * blockTint * (0.78f + 0.34f * blockHash) * (0.90f + 0.20f * pit) * (1.0f + bevelHi * 0.14f);
                    baseCol = mix(baseCol * 0.22f, stoneCol, mortar);
                    float footDamp = smoothstep(0.95f, 0.0f, gp.y);
                    float wallMoss = footDamp * smoothstep(0.52f, 0.76f, farNoise(float2(wallU * 0.65f, gp.y * 0.8f) + 3.1f));
                    baseCol = mix(baseCol * (1.0f - footDamp * 0.42f), float3(0.11f, 0.16f, 0.09f), wallMoss * 0.58f);
                    baseCol *= (1.0f - smoothstep(2.4f, 3.6f, gp.y) * 0.26f);
                    float3 tAxis = (abs(N.x) > abs(N.z)) ? float3(0.0f, 0.0f, 1.0f) : float3(1.0f, 0.0f, 0.0f);
                    float dbx = (smoothstep(0.085f, 0.03f, bx) - smoothstep(0.915f, 0.97f, bx)) * 0.54f;
                    float dby = (smoothstep(0.12f, 0.05f, by)  - smoothstep(0.88f, 0.95f, by))  * 0.54f;
                    float2 chG = farNoiseSlope(float2(wallU * 6.5f, gp.y * 6.5f)) * 0.34f;
                    N = normalize(N - tAxis * (dbx + chG.x) - float3(0.0f, dby + chG.y, 0.0f));
                } else {
                    /* Staggered running-bond stone masonry (pale village stone foundations) */
                    float row = floor(gp.y * 2.6f);
                    float by = fract(gp.y * 2.6f);
                    float bx = fract(wallU * 1.45f + fmod(row, 2.0f) * 0.5f);
                    float mortar = smoothstep(0.03f, 0.085f, bx) * smoothstep(0.97f, 0.915f, bx)
                                 * smoothstep(0.05f, 0.12f, by)  * smoothstep(0.95f, 0.88f, by);
                    float blockHash = farHash(float2(floor(wallU * 1.45f + fmod(row, 2.0f) * 0.5f), row));
                    float pit = farNoise(float2(wallU * 9.0f, gp.y * 9.0f));
                    float3 stoneCol = baseCol * (0.84f + 0.28f * blockHash) * (0.92f + 0.16f * pit);
                    baseCol = mix(baseCol * 0.46f, stoneCol, mortar);
                }
            } else if (u.wxParams.w > 0.5f && N.y > 0.85f && sat < 0.14f) {
                /* Dungeon sculpted flagstones with deep dark seams, bevel edges & wet puddles */
                float2 tc = gp.xz * 0.52f;
                float2 fl = fract(tc);
                float2 cell = floor(tc);
                float seam = smoothstep(0.025f, 0.065f, fl.x) * smoothstep(0.975f, 0.935f, fl.x)
                           * smoothstep(0.025f, 0.065f, fl.y) * smoothstep(0.975f, 0.935f, fl.y);
                float hsh = farHash(cell);
                float grain = farNoise(gp.xz * 4.2f);
                float3 tileTint = mix(float3(0.86f, 0.88f, 0.94f), float3(1.12f, 0.98f, 0.85f), fract(hsh * 7.31f));
                baseCol *= mix(0.24f, tileTint * (0.78f + 0.34f * hsh) * (0.90f + 0.20f * grain), seam);
                float moist = fbm3(gp.xz * 0.18f + 1.7f) * 0.65f + farNoise(gp.xz * 0.42f + 4.3f) * 0.35f;
                dungWet  = smoothstep(0.54f, 0.74f, moist);
                dungDamp = smoothstep(0.42f, 0.64f, moist);
                baseCol *= (1.0f - dungWet * 0.38f);
                float2 bevelG = float2(smoothstep(0.065f, 0.025f, fl.x) - smoothstep(0.935f, 0.975f, fl.x),
                                       smoothstep(0.065f, 0.025f, fl.y) - smoothstep(0.935f, 0.975f, fl.y)) * 0.32f;
                float2 fG = farNoiseSlope(gp.xz * 5.2f) * 0.20f;
                float3 dryN = normalize(N - float3(bevelG.x + fG.x, 0.0f, bevelG.y + fG.y));
                N = normalize(mix(dryN, float3(0.0f, 1.0f, 0.0f), dungWet * 0.92f));
            } else if (u.wxParams.w < 0.5f && sat < 0.12f && baseCol.r <= 0.48f) {
                /* Natural chiseled alpine granite with subtle dipping strata & normal bump (no cow spots!) */
                float strata = fbm3(float2(wallU * 0.55f + gp.y * 0.20f, gp.y * 1.85f));
                float grain  = fbm3(float2(wallU * 3.8f, gp.y * 3.8f + (gp.x + gp.z) * 1.4f));
                float speck  = farNoise(float2(wallU * 14.0f, gp.y * 14.0f));
                float2 rGrad = farNoiseSlope(float2(wallU * 3.8f, gp.y * 3.8f)) * 0.42f
                             + farNoiseSlope(float2(wallU * 9.5f, gp.y * 9.5f)) * 0.22f;
                float3 tAxis = (abs(N.x) > abs(N.z)) ? float3(0.0f, 0.0f, 1.0f) : float3(1.0f, 0.0f, 0.0f);
                N = normalize(N - tAxis * rGrad.x - float3(0.0f, rGrad.y, 0.0f));
                baseCol *= (0.84f + 0.24f * strata) * (0.86f + 0.26f * grain) * (0.93f + 0.14f * speck);
            } else if (N.y > 0.28f && N.y < 0.88f && baseCol.r < 0.75f) {
                /* Sloped timber/slate chalet roof shingles with dusted winter frost */
                float shRow = floor((gp.x + gp.z) * 2.2f + gp.y * 3.8f);
                float shY = fract(gp.y * 4.2f);
                float shX = fract((gp.x - gp.z) * 3.0f + fmod(shRow, 2.0f) * 0.5f);
                float edge = smoothstep(0.04f, 0.10f, shY) * smoothstep(0.04f, 0.10f, shX);
                float tone = 0.86f + 0.20f * farHash(float2(floor((gp.x - gp.z) * 3.0f), shRow));
                baseCol *= mix(0.66f, tone, edge);
            } else if (N.y > 0.85f && baseCol.r > baseCol.b + 0.05f && baseCol.r < 0.70f) {
                /* Polished wooden interior floor planks */
                float pl = fract(gp.x * 4.2f);
                float seam = smoothstep(0.02f, 0.07f, pl) * smoothstep(0.98f, 0.93f, pl);
                float wg = farNoise(float2(gp.x * 14.0f, gp.z * 2.2f));
                baseCol *= mix(0.62f, 0.90f + 0.22f * wg, seam);
            } else {
                float plank = farNoise(float2(gp.x * 1.4f + gp.z * 1.4f, gp.y * 6.5f));
                float masonry = farNoise(float2(gp.x * 2.8f - gp.z * 2.2f, gp.y * 3.1f + 4.3f));
                baseCol *= mix(0.92f, 1.08f, plank * 0.55f + masonry * 0.45f);
            }
        }
    }

    float ndlRaw = dot(N, L);
    float ndl = max(ndlRaw, 0.0f);
    /* The browser's lights (`BrowserLight`): what is lit as the scene's things are, by the HemisphereLight and the sky's picture, and
     * snow (a roof's, a drift's) as the land's own snow is, by the sky's light it keeps and the snow's thrown back. */
    BrowserLight bl = browserLightOf(u);
    float3 hemi = isSnowProp ? landSkyLight(bl, N.y) : actorSkyLight(bl, N.y);
    float3 sunCol = bl.sun;
    if (u.wxParams.w > 0.5f) {
        /* Atmospheric ARPG dungeon lighting: deep twilight-indigo cavern fill + warm flickering multi-torch pools */
        hemi = mix(float3(0.032f, 0.044f, 0.075f), float3(0.055f, 0.078f, 0.130f), N.y * 0.5f + 0.5f);
        sunCol = float3(0.045f, 0.055f, 0.085f);
    }

    float3 H = normalize(L + V);
    float specExpBase = isGlacialIce ? 128.0f : (isSplatter ? 54.0f : 28.0f);
    float specAmtBase = isGlacialIce ? 0.86f  : (isSplatter ? 0.48f : (isSnowProp ? 0.34f : 0.14f));
    float spec = pow(max(dot(N, H), 0.0f), specExpBase) * specAmtBase * sunVis;
    float3 sss = float3(0.0f);
    float3 glint = float3(0.0f);
    if (isSnowProp || isGlacialIce) {
        float wrap = max(max(ndlRaw + 0.24f, 0.0f) / 1.24f - ndl, 0.0f);
        float rim  = pow(max(dot(-V, L), 0.0f), 3.0f) * pow(1.0f - max(dot(N, V), 0.0f), 2.0f);
        float sheen = pow(1.0f - max(dot(N, V), 0.0f), 3.2f) * ndl * 0.22f;
        sss = (float3(0.68f, 0.84f, 1.0f) * (wrap * (isGlacialIce ? 0.34f : 0.22f))
             + float3(1.0f, 0.96f, 0.90f) * (rim * 0.28f)
             + float3(0.95f, 0.98f, 1.00f) * sheen) * sunVis;
        float dist = length(u.camPosTime.xyz - in.worldPos);
        glint = computeSnowGlint(in.worldPos, N, L, V, dist, isGlacialIce ? 0.42f : 0.32f, ultra) * (glintSun(sunVis) * 3.14159265f);
    }

    float3 lit;
    if (u.wxParams.w > 0.5f) {
        float3 dungDiff = float3(0.0f);
        float3 dungSpec = float3(0.0f);
        float specExp = isDungWater ? 140.0f : (isGlacialIce ? 110.0f : mix(mix(20.0f, 44.0f, dungDamp), 96.0f, dungWet));
        float specAmt = isDungWater ? 0.95f  : (isGlacialIce ? 0.78f  : mix(mix(0.14f, 0.32f, dungDamp), 0.88f, dungWet));
        /* Live specular glint from the explorer's carried lantern onto wet flagstones, water & ice */
        if (u.wxParams.z > 0.05f) {
            float3 lVec = u.torchPos.xyz - in.worldPos;
            float lDist = length(lVec);
            float3 lDir = lVec / max(lDist, 1e-4f);
            float lAtt = saturate(1.0f - lDist / max(u.torchPos.w, 10.0f));
            lAtt *= lAtt;
            float3 hL = normalize(lDir + V);
            dungSpec += float3(1.85f, 1.32f, 0.72f) * (pow(max(dot(N, hL), 0.0f), specExp) * specAmt * lAtt * u.wxParams.z);
        }
        /* 16 nearest flickering wall torches, braziers & glowing cyan runes/crystals */
        for (int li = 0; li < 16; li++) {
            float pw = u.dungeonLights[li].w;
            if (abs(pw) < 0.01f) continue;
            float3 lv = u.dungeonLights[li].xyz - in.worldPos;
            float d2 = dot(lv, lv);
            if (d2 > 240.0f) continue;
            float dist = sqrt(max(d2, 1e-4f));
            float3 ld = lv / dist;
            float att = (1.0f / (1.0f + 0.095f * d2)) * (1.0f - smoothstep(10.5f, 15.5f, dist));
            float flick = 0.90f + 0.06f * sin(u.camPosTime.w * 7.3f + float(li) * 1.7f) + 0.04f * sin(u.camPosTime.w * 17.9f + float(li) * 3.1f);
            float3 lc = (pw > 0.0f) ? float3(1.65f, 0.96f, 0.38f) : float3(0.38f, 0.92f, 1.35f);
            float ndl_i = max(dot(N, ld), 0.06f);
            float k = abs(pw) * att * flick;
            dungDiff += lc * (ndl_i * k);
            float3 h_i = normalize(ld + V);
            dungSpec += lc * (pow(max(dot(N, h_i), 0.0f), specExp) * specAmt * k);
        }
        lit = baseCol * (hemi * 0.75f + sunCol * (ndl * 0.55f) + evalTorchLight(in.worldPos, N, u) + dungDiff)
            + sunCol * (spec * 0.35f) + dungSpec;
        if (isDungWater || isGlacialIce) {
            float fres = pow(saturate(1.0f - max(dot(N, V), 0.0f)), 3.6f);
            lit += float3(0.14f, 0.32f, 0.46f) * fres * (isDungWater ? 0.55f : 0.70f);
        }
    } else {
        float3 lampDiff = float3(0.0f);
        float3 lampSpec = float3(0.0f);
        if (u.wxParams.x > 0.02f) {
            for (int li = 0; li < 16; li++) {
                float pw = u.dungeonLights[li].w;
                if (pw <= 0.01f) continue;
                float3 lv = u.dungeonLights[li].xyz - in.worldPos;
                float d2 = dot(lv, lv);
                if (d2 > 340.0f) continue;
                float lDist = sqrt(max(d2, 1e-4f));
                float3 ld = lv / lDist;
                float cone = smoothstep(0.85f, -0.45f, in.worldPos.y - u.dungeonLights[li].y);
                float att = (1.0f / (1.0f + 0.052f * d2)) * (1.0f - smoothstep(12.5f, 18.2f, lDist)) * cone;
                float flick = 0.96f + 0.04f * sin(u.camPosTime.w * 4.9f + float(li) * 2.1f);
                float k = pw * att * flick;
                float3 lc = float3(1.68f, 1.04f, 0.44f);
                lampDiff += lc * (max(dot(N, ld), 0.12f) * k);
                float3 hL = normalize(ld + V);
                lampSpec += lc * (pow(max(dot(N, hL), 0.0f), specExpBase) * (specAmtBase * 0.85f) * k);
            }
        }
        lit = baseCol * (hemi + sunCol * (ndl * sunVis) + evalTorchLight(in.worldPos, N, u) + lampDiff)
            + sunCol * (sss + spec + glint) + lampSpec;
        if (isGlacialIce) {
            float overAmt = max(smoothstep(0.0f, 0.45f, u.wxParams.y) * 0.9f, smoothstep(0.45f, 1.00f, u.wxParams.y));
            float3 skyRefl = browserSkyAt(reflect(-V, N), L, overAmt, u.wxParams.x, false);
            float fres = pow(saturate(1.0f - max(dot(N, V), 0.0f)), 3.5f);
            lit = mix(lit, skyRefl, fres * 0.56f);
        }
    }
    /* Warm glowing chalet windows, torches, flames, lightning beams, tracers & weapons shine brightly into HDR bloom! */
    float posEm = max(0.0f, in.emissive);
    float3 emCol = isGodRay ? baseCol : in.color;
    lit += emCol * posEm * (1.55f + u.wxParams.x * 2.4f);

    if (u.wxParams.w < 0.5f) {
        lit = applyAlpineFog(lit, in.worldPos, u);
    } else {
        float dd = length(in.worldPos - u.camPosTime.xyz);
        lit = mix(lit, float3(0.014f, 0.018f, 0.030f), smoothstep(24.0f, 92.0f, dd));
    }
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* ---------------- 32-Bone GPU Linear-Blend Skinning + Barrel Roll + Ragdoll ---------------- */

static inline float3 skierSkinnedTransform(SkinVertex in,
                                           SkierUniforms su,
                                           constant float4x4 *bones,
                                           thread float3 &rn) {
    int j0 = clamp(int(in.joints.x + 0.5f), 0, 31);
    int j1 = clamp(int(in.joints.y + 0.5f), 0, 31);
    float w0 = in.weights.x;
    float w1 = in.weights.y;
    float wsum = w0 + w1;
    if (wsum < 1e-4f) { w0 = 1.0f; w1 = 0.0f; } else { w0 /= wsum; w1 /= wsum; }

    float4x4 M = bones[j0] * w0 + bones[j1] * w1;
    float3 lp = (M * float4(in.pos, 1.0f)).xyz;
    float3 ln = normalize((M * float4(in.norm, 0.0f)).xyz + float3(0.0f, 1e-5f, 0.0f));

    bool ragdoll = (su.extraPose.z > 0.5f);
    if (!ragdoll) {
        /* Exact browser `bodyTurn(spin, flip, cork)` (`posing.ts` L33-37) around body middle `(0, 1.08, 0)`:
         * first flip about local X (`poseParams.w`), then spin (`poseParams.z`) about the cork-tilted axis (`extraPose.y`). */
        float spin = su.poseParams.z;
        float flip = su.poseParams.w;
        float cork = su.extraPose.y;
        if (abs(flip) > 1e-4f || abs(spin) > 1e-4f) {
            float3 pivot = float3(0.0f, 1.08f, 0.0f);
            float3 v = lp - pivot;
            if (abs(flip) > 1e-4f) {
                float cf = cos(flip), sf = sin(flip);
                v  = float3(v.x,  v.y  * cf - v.z  * sf, v.y  * sf + v.z  * cf);
                ln = float3(ln.x, ln.y * cf - ln.z * sf, ln.y * sf + ln.z * cf);
            }
            if (abs(spin) > 1e-4f) {
                float outSign = (spin >= 0.0f) ? -1.0f : 1.0f;
                float3 axis = (abs(cork) > 1e-4f)
                    ? normalize(float3(0.75f * outSign * sin(cork), cos(cork), -0.66f * sin(cork)))
                    : float3(0.0f, 1.0f, 0.0f);
                float cs = cos(spin), ss = sin(spin);
                v  = v  * cs + cross(axis, v)  * ss + axis * (dot(axis, v)  * (1.0f - cs));
                ln = ln * cs + cross(axis, ln) * ss + axis * (dot(axis, ln) * (1.0f - cs));
            }
            lp = v + pivot;
        }

        /* Exact browser `standAt` nose-up pitch (`extraPose.w`: +pitch tips nose UP via `qx(-pitch)`) */
        if (abs(su.extraPose.w) > 1e-4f) {
            float cp = cos(-su.extraPose.w), sp = sin(-su.extraPose.w);
            lp = float3(lp.x, lp.y * cp - lp.z * sp, lp.y * sp + lp.z * cp);
            ln = float3(ln.x, ln.y * cp - ln.z * sp, ln.y * sp + ln.z * cp);
        }

        /* Exact browser `rollAbout` barrel roll (`extraPose.x`) about local +Z spine axis through body center */
        if (abs(su.extraPose.x) > 1e-4f) {
            float cr = cos(su.extraPose.x), sr = sin(su.extraPose.x);
            float3 pivZ = lp - float3(0.0f, 1.05f, 0.0f);
            lp = float3(pivZ.x * cr - pivZ.y * sr, pivZ.x * sr + pivZ.y * cr, pivZ.z) + float3(0.0f, 1.05f, 0.0f);
            ln = float3(ln.x * cr - ln.y * sr, ln.x * sr + ln.y * cr, ln.z);
        }
    }

    /* True 3D snow-surface slope alignment (`standAt` in `game/slope.ts`): body faces `posHeading.w` (`ride.facing`), skis flush on slope! */
    float ang = su.posHeading.w;
    float3 fwdXZ = float3(sin(ang), 0.0f, cos(ang));
    float3 U = normalize(su.groundNAbsorb.xyz);
    float3 F = normalize(fwdXZ - U * dot(fwdXZ, U));
    float3 R = normalize(cross(U, F));

    rn = normalize(R * ln.x + U * ln.y + F * ln.z);
    return su.posHeading.xyz + R * lp.x + U * lp.y + F * lp.z;
}

vertex float4 skier_shadow_vertex(SkinVertex in [[stage_in]],
                                  constant SkierUniforms &su [[buffer(1)]],
                                  constant float4x4 *bones [[buffer(2)]]) {
    float3 dummyN;
    float3 wp = skierSkinnedTransform(in, su, bones, dummyN);
    return su.shadowVP * float4(wp, 1.0f);
}

vertex PropOut skier_vertex(SkinVertex in [[stage_in]],
                            constant SkierUniforms &su [[buffer(1)]],
                            constant float4x4 *bones [[buffer(2)]]) {
    float3 wn;
    float3 wp = skierSkinnedTransform(in, su, bones, wn);
    PropOut out;
    out.worldPos = wp;
    out.position = su.viewProj * float4(wp, 1.0f);
    out.worldNormal = wn;
    out.color = in.color * su.tintAlpha.rgb;
    out.emissive = max(in.emissive, (su.tintAlpha.w < 0.95f) ? 0.65f : 0.0f);
    out.ridgeLit = 1.0f;
    out.localXZ = float2(in.pos.y, in.pos.z);
    return out;
}

/* Dedicated PBR shader for hero horse, mounted/solo skier, villagers, and foes: keeps architectural
 * timber/mortar off characters, separates coat/wool/leather/hoof/eye/ski/metal response, adds snow dusting
 * (`u.fxFlags.w`), weather-aware sunlight backlight rim, and warm night street-lamp / dungeon torch lighting. */
fragment float4 actor_fragment(PropOut in [[stage_in]],
                               constant FrameUniforms &u [[buffer(1)]],
                               depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    float3 P = in.worldPos;
    float3 N = normalize(in.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 viewVec = u.camPosTime.xyz - P;
    float dist = length(viewVec);
    float3 V = viewVec / max(dist, 1e-4f);
    bool ultra = (u.matParams.z > 0.5f);

    float pcf = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis = min(pcf, in.ridgeLit) * cloudLit;

    float3 baseCol = in.color;
    float localY = in.localXZ.x;
    float localZ = in.localXZ.y;
    float luma = dot(baseCol, float3(0.299f, 0.587f, 0.114f));
    float maxC = max(baseCol.r, max(baseCol.g, baseCol.b));
    float minC = min(baseCol.r, min(baseCol.g, baseCol.b));
    float sat = maxC - minC;

    /* Classify character materials cleanly from local height + albedo without world-space masonry bleed. */
    bool isSki       = (localY < 0.14f && abs(localZ) > 0.32f);
    bool isTail      = (!isSki && localZ < -0.72f && localY > 0.3f && luma < 0.12f && sat < 0.05f);
    bool isCornea    = (localY > 1.25f && luma < 0.085f && sat < 0.05f && !isTail);
    bool isHoof      = (!isSki && localY < 0.28f && luma < 0.22f);
    bool isGoldTack  = (baseCol.r > 0.52f && baseCol.g > 0.34f && baseCol.b < 0.20f && (baseCol.r - baseCol.b) > 0.30f);
    bool isSteel     = (!isSki && sat < 0.06f && luma > 0.42f && luma < 0.72f);
    /* (The coat is a brown: a red cloak, with less green in it by far, was given its shine, and stood like enamel.) */
    bool isBayCoat   = (!isSki && !isHoof && !isGoldTack && baseCol.r > baseCol.g * 1.15f && baseCol.g > baseCol.r * 0.14f && baseCol.g > baseCol.b * 1.05f && luma > 0.06f && luma < 0.50f);
    bool isFurPale   = (!isSki && !isSteel && sat < 0.10f && luma > 0.56f && localY > 0.20f);
    bool isLeather   = (!isSki && baseCol.g > baseCol.r * 0.14f && !isBayCoat && !isHoof && baseCol.r >= baseCol.b && luma >= 0.08f && luma < 0.28f);

    float specExp = 28.0f;
    float specAmt = 0.18f;
    float3 specTint = float3(1.0f);
    float velvetAmt = 0.12f;

    if (isSki) {
        /* Lacquered alpine ski clearcoat with crisp steel edge reflection along the outer rail */
        bool isEdge = (localY < 0.055f && abs(localZ) > 0.45f);
        specExp = isEdge ? 140.0f : 108.0f;
        specAmt = isEdge ? 0.78f : 0.56f;
        velvetAmt = 0.02f;
    } else if (isTail) {
        /* Hair gives back next to no sheen: seen edge on it caught the sky, and hung as a grey board */
        float strand = farNoise(float2(P.x * 31.0f + localZ * 60.0f, localY * 7.0f));
        baseCol *= mix(0.45f, 1.15f, strand);
        specAmt = 0.05f;
        velvetAmt = 0.0f;
    } else if (isCornea || isHoof) {
        /* Glossy wet cornea eyes & striated keratin hooves */
        float stria = farNoise(float2(localZ * 42.0f, localY * 18.0f));
        if (isHoof) baseCol *= mix(0.88f, 1.10f, stria);
        specExp = isCornea ? 180.0f : 115.0f;
        specAmt = isCornea ? 0.85f : 0.48f;
        velvetAmt = 0.02f;
    } else if (isGoldTack) {
        specExp = 92.0f;
        specAmt = 0.72f;
        specTint = float3(1.0f, 0.84f, 0.46f);
        velvetAmt = 0.04f;
    } else if (isSteel) {
        specExp = 110.0f;
        specAmt = 0.64f;
        specTint = float3(0.88f, 0.93f, 1.0f);
        velvetAmt = 0.03f;
    } else if (isBayCoat) {
        /* Horse bay/chestnut coat: fine directional brushed hair micro-grain + warm anisotropic-style sheen */
        float hair = farNoise(float2(localZ * 26.0f + P.x * 2.0f, localY * 8.5f)) * 0.65f
                   + farNoise(float2(localZ * 64.0f, localY * 22.0f)) * 0.35f;
        baseCol *= mix(0.91f, 1.09f, hair);
        specExp = 42.0f;
        specAmt = 0.34f;
        specTint = mix(float3(1.0f), float3(1.0f, 0.86f, 0.72f), 0.55f);
        velvetAmt = 0.22f;
    } else if (isFurPale) {
        /* Wolf / Yeti / snowy winter fur: soft fine tuft variation + airy rim sheen */
        float tuft = farNoise(float2(localZ * 18.0f, localY * 22.0f));
        baseCol *= mix(0.92f, 1.07f, tuft);
        specExp = 20.0f;
        specAmt = 0.14f;
        velvetAmt = 0.30f;
    } else if (isLeather) {
        /* Pebbled saddle, boots, belts & gloves */
        float peb = farNoise(float2(localZ * 38.0f, localY * 38.0f));
        baseCol *= mix(0.92f, 1.08f, peb);
        specExp = 48.0f;
        specAmt = 0.34f;
        velvetAmt = 0.08f;
    } else {
        /* Alpine wool jacket / trousers / knitwear: fine woven crosshatch + soft cloth sheen */
        float weave = 0.5f + 0.25f * sin(localY * 140.0f) + 0.25f * sin(localZ * 140.0f);
        baseCol *= mix(0.95f, 1.04f, weave);
        /* Folds, as wool hangs in them (`outfitShader.ts`): creases a hand apart, sharp and darker in their hollows, and the cloth's
         * own way up bent by them */
        float2 foldAt = float2(localZ * 11.0f + localY * 3.0f, localY * 4.2f + localZ * 5.0f);
        float fold0 = 1.0f - abs(farNoise(foldAt) * 2.0f - 1.0f);
        float foldX = 1.0f - abs(farNoise(foldAt + float2(0.12f, 0.0f)) * 2.0f - 1.0f);
        float foldY = 1.0f - abs(farNoise(foldAt + float2(0.0f, 0.12f)) * 2.0f - 1.0f);
        float foldSeen = 1.0f - smoothstep(18.0f, 45.0f, dist);
        baseCol *= 1.0f - smoothstep(0.72f, 0.98f, fold0) * 0.20f * foldSeen;
        N = normalize(N + (float3(0.0f, 1.0f, 0.0f) * (foldY - fold0) + normalize(cross(N, float3(0.0f, 1.0f, 0.0f)) + float3(1e-4f, 0.0f, 0.0f)) * (foldX - fold0)) * 0.9f * foldSeen);
        specExp = 22.0f;
        specAmt = 0.14f;
        velvetAmt = 0.18f;
    }

    /* Dynamic snow dusting clinging to upward-facing shoulders, horse back, helmet & ski tips (`u.fxFlags.w`) */
    float snowMask = 0.0f;
    if (u.wxParams.w < 0.5f && u.fxFlags.w > 0.01f && !isCornea) {
        float dustNoise = farNoise(float2(localZ * 7.5f + P.x * 0.5f, localY * 7.5f + P.z * 0.5f));
        snowMask = smoothstep(0.42f, 0.82f, N.y + (dustNoise - 0.5f) * 0.28f) * saturate(u.fxFlags.w) * 0.78f;
        baseCol = mix(baseCol, float3(0.89f, 0.92f, 0.97f), snowMask);
        specExp = mix(specExp, 32.0f, snowMask);
        specAmt = mix(specAmt, 0.28f, snowMask);
    }

    /* Subtle snow-contact grounding AO near hooves/skis/boots so characters sit firmly on the snow */
    float contactAo = mix(0.82f, 1.0f, smoothstep(0.0f, 0.28f, max(localY, 0.0f)));
    baseCol *= contactAo;

    float ndlRaw = dot(N, L);
    float ndl = max(ndlRaw, 0.0f);
    float ndv = saturate(dot(N, V));
    BrowserLight bl = browserLightOf(u);
    float3 hemi = actorSkyLight(bl, N.y);
    float3 sunCol = bl.sun;
    if (u.wxParams.w > 0.5f) {
        hemi = mix(float3(0.036f, 0.048f, 0.082f), float3(0.062f, 0.086f, 0.142f), N.y * 0.5f + 0.5f);
        sunCol = float3(0.045f, 0.055f, 0.085f);
    }

    float3 H = normalize(L + V);
    /* Brushed horse coat gets a slightly stretched anisotropic-like grazing highlight alongside standard Blinn-Phong */
    float specBase = pow(max(dot(N, H), 0.0f), specExp);
    if (isBayCoat && snowMask < 0.35f) {
        float3 coatT = normalize(cross(N, float3(0.0f, 1.0f, 0.0f) + float3(1e-4f, 0.0f, 0.0f)));
        float aniso = pow(sqrt(max(1.0f - pow(dot(coatT, H), 2.0f), 0.0f)), 26.0f) * 0.45f;
        specBase = mix(specBase, max(specBase, aniso), 0.55f);
    }
    float3 spec = specTint * (specBase * specAmt * sunVis);

    /* Weather-aware Fresnel backlight rim + soft cloth/coat/fur velvet sheen */
    float fresnel = pow(1.0f - ndv, 3.2f);
    float backLit = pow(saturate(dot(-V, L) * 0.5f + 0.5f), 1.6f);
    float3 rimCol = sunCol * (fresnel * (0.28f * backLit + velvetAmt * 0.35f) * sunVis)
                  + hemi * (fresnel * velvetAmt * 0.55f);
    float3 snowGlint = (snowMask > 0.05f && u.wxParams.w < 0.5f)
                     ? (computeSnowGlint(P, N, L, V, dist, snowMask * 0.38f, ultra) * (glintSun(sunVis) * 3.14159265f))
                     : float3(0.0f);

    /* Local point lights: 16 nearest dungeon torches/crystals underground OR village street lamps outdoors at night */
    float3 localDiff = float3(0.0f);
    float3 localSpec = float3(0.0f);
    bool inDung = (u.wxParams.w > 0.5f);
    if (inDung || u.wxParams.x > 0.02f) {
        for (int li = 0; li < 16; li++) {
            float pw = u.dungeonLights[li].w;
            if (abs(pw) < 0.01f) continue;
            float3 lv = u.dungeonLights[li].xyz - P;
            float d2 = dot(lv, lv);
            float maxD2 = inDung ? 240.0f : 320.0f;
            if (d2 > maxD2) continue;
            float lDist = sqrt(max(d2, 1e-4f));
            float3 ld = lv / lDist;
            float att = inDung
                ? ((1.0f / (1.0f + 0.095f * d2)) * (1.0f - smoothstep(10.5f, 15.5f, lDist)))
                : ((1.0f / (1.0f + 0.055f * d2)) * (1.0f - smoothstep(12.0f, 17.8f, lDist)) * smoothstep(1.2f, -0.35f, P.y - u.dungeonLights[li].y));
            float flick = inDung
                ? (0.90f + 0.06f * sin(u.camPosTime.w * 7.3f + float(li) * 1.7f) + 0.04f * sin(u.camPosTime.w * 17.9f + float(li) * 3.1f))
                : (0.96f + 0.04f * sin(u.camPosTime.w * 5.1f + float(li) * 2.3f));
            float3 lc = (pw > 0.0f) ? float3(1.65f, 1.02f, 0.42f) : float3(0.38f, 0.92f, 1.35f);
            float ndl_i = max(dot(N, ld), 0.10f);
            float k = abs(pw) * att * flick;
            localDiff += lc * (ndl_i * k);
            float3 h_i = normalize(ld + V);
            localSpec += lc * specTint * (pow(max(dot(N, h_i), 0.0f), specExp) * (specAmt * 0.75f) * k);
        }
    }

    float3 lit;
    if (inDung) {
        lit = baseCol * (hemi * 0.80f + sunCol * (ndl * 0.55f) + evalTorchLight(P, N, u) + localDiff)
            + sunCol * (spec * 0.35f) + localSpec + rimCol * 0.35f;
    } else {
        lit = baseCol * (hemi + sunCol * (ndl * sunVis) + evalTorchLight(P, N, u) + localDiff)
            + sunCol * (spec + snowGlint) + localSpec + rimCol;
    }

    float posEm = max(0.0f, in.emissive);
    lit += in.color * posEm * (1.55f + u.wxParams.x * 2.4f);

    if (!inDung) {
        lit = applyAlpineFog(lit, P, u);
    } else {
        float dd = length(P - u.camPosTime.xyz);
        lit = mix(lit, float3(0.014f, 0.018f, 0.030f), smoothstep(24.0f, 92.0f, dd));
    }
    return float4(maybeToneMap(lit, u), 1.0f);
}

fragment float4 ghost_fragment(PropOut in [[stage_in]],
                              constant FrameUniforms &u [[buffer(0)]]) {
    float3 V = normalize(u.camPosTime.xyz - in.worldPos);
    float fresnel = pow(1.0f - saturate(abs(dot(normalize(in.worldNormal), V))), 2.2f);
    float3 col = float3(0.32f, 0.88f, 1.0f) * (0.72f + 0.95f * fresnel);
    col = applyAlpineFog(col, in.worldPos, u);
    return float4(maybeToneMap(col, u), 0.34f + 0.28f * fresnel);
}

/* ---------------- Articulated GPU-Skinned Foes (6 Archetypes + Enemy Weapons + Ragdoll Deaths) & Threewaters NPCs ---------------- */

static inline float3 rotXAround(float3 p, float3 piv, float a) {
    float3 d = p - piv;
    float c = cos(a), s = sin(a);
    return piv + float3(d.x, d.y * c - d.z * s, d.y * s + d.z * c);
}
static inline float3 rotZAround(float3 p, float3 piv, float a) {
    float3 d = p - piv;
    float c = cos(a), s = sin(a);
    return piv + float3(d.x * c - d.y * s, d.x * s + d.y * c, d.z);
}
static inline float3 rotXVec(float3 v, float a) {
    float c = cos(a), s = sin(a);
    return float3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}

vertex PropOut foe_vertex(SkinVertex in [[stage_in]],
                          uint iid [[instance_id]],
                          constant FrameUniforms &u [[buffer(1)]],
                          const device FoeInstance *foes [[buffer(2)]]) {
    FoeInstance f = foes[iid];
    float t = u.camPosTime.w;
    int kind = int(f.kindF + 0.5f);
    int bone = int(in.joints.x + 0.5f);
    float3 lp = in.pos;
    float3 ln = in.norm;

    if (f.deadT > 0.01f) {
        /* Ragdoll death splay & collapse onto the snow (`slopeFoes.ts`)! */
        float limp = saturate(f.deadT);
        if (bone == 8 || bone == 9) {
            lp = rotZAround(lp, float3(-0.20f, 1.40f, 0.0f), -0.65f * limp);
            lp = rotXAround(lp, float3(-0.20f, 1.40f, 0.0f), -0.45f * limp);
        } else if (bone == 10 || bone == 11) {
            lp = rotZAround(lp, float3( 0.20f, 1.40f, 0.0f),  0.72f * limp);
            lp = rotXAround(lp, float3( 0.20f, 1.40f, 0.0f), -0.35f * limp);
        } else if (bone == 3 || bone == 5) {
            lp = rotZAround(lp, float3(-0.10f, 0.90f, 0.0f), -0.22f * limp);
        } else if (bone == 4 || bone == 6) {
            lp = rotZAround(lp, float3( 0.10f, 0.90f, 0.0f),  0.26f * limp);
        }
        /* Tumble backward/forward onto the snow around center of mass, then settle at snow surface */
        float3 piv = (kind == 2) ? float3(0.0f, 0.55f, 0.0f) : float3(0.0f, 0.82f, 0.0f);
        lp = rotXAround(lp, piv, -f.fallPitch);
        ln = rotXVec(ln, -f.fallPitch);
        lp.y = max(lp.y - sin(min(f.fallPitch, 1.52f)) * 0.52f, 0.04f);
    } else if (kind == 2) {
        /* Quadruped Frost Wolf: real articulated front/hind galloping legs + spine pitch + tail wag! */
        float gal = sin(f.animPhase * 2.4f);
        float gal2 = sin(f.animPhase * 2.4f + 0.55f);
        if (bone == 8)       lp = rotXAround(lp, float3(-0.16f, 0.68f,  0.36f),  gal * 0.68f);
        else if (bone == 10) lp = rotXAround(lp, float3( 0.16f, 0.68f,  0.36f),  gal2 * 0.68f);
        else if (bone == 3)  lp = rotXAround(lp, float3(-0.16f, 0.68f, -0.48f), -gal * 0.72f);
        else if (bone == 4)  lp = rotXAround(lp, float3( 0.16f, 0.68f, -0.48f), -gal2 * 0.72f);
        else if (bone == 0)  lp = rotZAround(lp, float3( 0.00f, 0.74f, -0.72f),  sin(t * 7.5f + f.x) * 0.25f);
        float pitch = gal * 0.16f;
        lp = rotXAround(lp, float3(0.0f, 0.72f, 0.0f), pitch);
        ln = rotXVec(ln, pitch);
        lp.y += max(0.0f, -gal) * 0.16f;
    } else {
        /* Articulated Bipeds (Orc, Goblin, Yeti, Frost King, Draugr, Threewaters Villager)! */
        float speedRate = (kind == 1) ? 2.15f : ((kind == 6) ? 1.1f : ((kind == 5) ? 0.95f : 1.45f));
        float ph = (kind == 6) ? f.animPhase : (f.animPhase * speedRate);
        float moving = (kind == 6 && f.animPhase < 0.01f) ? 0.0f : 1.0f;
        float stride = sin(ph) * moving;
        float lift   = abs(sin(ph)) * moving;

        float legAmp = (kind == 1) ? 0.68f : ((kind == 5) ? 0.34f : ((kind == 6) ? 0.38f : 0.54f));
        float armAmp = (kind == 3) ? 0.72f : ((kind == 5) ? 0.16f : 0.52f);

        /* Hip / Thigh / Shin alternating bipedal stride */
        if (bone == 3 || bone == 5) {
            float a = stride * legAmp;
            lp = rotXAround(lp, float3(-0.10f, 0.92f, 0.0f), a);
            ln = rotXVec(ln, a);
            if (bone == 5) {
                float knee = max(0.0f, -stride) * 0.62f;
                lp = rotXAround(lp, float3(-0.10f, 0.48f, 0.0f), knee);
            }
        } else if (bone == 4 || bone == 6) {
            float a = -stride * legAmp;
            lp = rotXAround(lp, float3( 0.10f, 0.92f, 0.0f), a);
            ln = rotXVec(ln, a);
            if (bone == 6) {
                float knee = max(0.0f, stride) * 0.62f;
                lp = rotXAround(lp, float3( 0.10f, 0.48f, 0.0f), knee);
            }
        }

        /* Left arm opposite stride swing */
        if (bone == 8 || bone == 9) {
            float a = -stride * armAmp;
            if (kind == 3 && f.attackAnim > 0.05f) a = -1.35f * sin(f.attackAnim * 3.14159f);
            lp = rotXAround(lp, float3(-0.24f, 1.42f, 0.0f), a);
            ln = rotXVec(ln, a);
        }

        /* Right arm + Held Enemy Weapon (Orc Axe / Goblin Dagger / Frost King Staff / Draugr Sword) swing! */
        if (bone == 10 || bone == 11) {
            float a = stride * armAmp;
            if (f.attackAnim > 0.01f) {
                float sw = sin(f.attackAnim * 3.14159f);
                /* Frost King raises ice scepter skyward; Orc/Goblin/Draugr/Yeti chop violently downward! */
                a = (kind == 4) ? (-1.55f * sw) : (-1.65f * sin(f.attackAnim * 3.14159f) + 0.95f * smoothstep(0.45f, 0.0f, f.attackAnim));
            }
            lp = rotXAround(lp, float3( 0.24f, 1.42f, 0.0f), a);
            ln = rotXVec(ln, a);
        }

        /* Subtle torso twist & stride bounce */
        lp.y += lift * ((kind == 6) ? 0.035f : 0.085f);
        float tw = stride * 0.11f * smoothstep(0.5f, 1.35f, lp.y);
        float ct = cos(tw), st = sin(tw);
        lp = float3(lp.x * ct + lp.z * st, lp.y, -lp.x * st + lp.z * ct);
    }

    lp *= f.scale;
    float c = cos(f.heading), s = sin(f.heading);
    float3 rp = float3(lp.x * c + lp.z * s, lp.y, -lp.x * s + lp.z * c);
    float3 rn = normalize(float3(ln.x * c + ln.z * s, ln.y, -ln.x * s + ln.z * c));

    PropOut out;
    out.worldPos = float3(f.x, f.y, f.z) + rp;
    out.position = u.viewProj * float4(out.worldPos, 1.0f);
    out.worldNormal = rn;
    float3 baseCol = in.color * float3(f.r, f.g, f.b);
    baseCol = mix(baseCol, float3(1.0f, 0.96f, 0.90f), f.hitFlash);
    out.color = baseCol;
    float bossAura = (kind == 4 && f.deadT < 0.01f) ? (0.32f + 0.12f * sin(t * 4.5f)) : ((kind == 5 && f.deadT < 0.01f) ? 0.24f : 0.0f);
    out.emissive = max(in.emissive, f.hitFlash * 0.9f + f.locked * 0.42f + bossAura);
    out.ridgeLit = 1.0f;
    out.localXZ = float2(in.pos.y, in.pos.z);
    return out;
}

/* ---------------- Dynamic Instanced 3D Props (Spectacles, Ice Spires, Arena Boosters, Blasts, Birds) ---------------- */

vertex PropOut dyn_prop_vertex(MeshVertex in [[stage_in]],
                               uint iid [[instance_id]],
                               constant FrameUniforms &u [[buffer(1)]],
                               const device DynPropInstance *props [[buffer(2)]]) {
    DynPropInstance d = props[iid];
    float3 lp = in.pos * float3(d.sx, d.sy, d.sz);
    float3 ln = in.norm;

    float cp = cos(d.pitch), sp = sin(d.pitch);
    float3 p1 = float3(lp.x, lp.y * cp - lp.z * sp, lp.y * sp + lp.z * cp);
    float3 n1 = float3(ln.x, ln.y * cp - ln.z * sp, ln.y * sp + ln.z * cp);

    float cy = cos(d.yaw), sy = sin(d.yaw);
    float3 rp = float3(p1.x * cy + p1.z * sy, p1.y, -p1.x * sy + p1.z * cy);
    float3 rn = normalize(float3(n1.x * cy + n1.z * sy, n1.y, -n1.x * sy + n1.z * cy));

    PropOut out;
    out.worldPos = float3(d.x, d.y, d.z) + rp;
    out.position = u.viewProj * float4(out.worldPos, 1.0f);
    out.worldNormal = rn;
    out.color = float3(d.r, d.g, d.b);
    out.emissive = d.emissive;
    out.ridgeLit = 1.0f;
    out.localXZ = in.pos.xz;
    return out;
}

/* ---------------- Glowing Projectiles, Flames, Rockets & Loot Beams ---------------- */

struct OrbOut {
    float4 position [[position]];
    float3 worldPos;
    float2 uv;
    float3 color;
    float  emissive;
    float4 look [[flat]];
    float  kind [[flat]];
};

/* What the flamethrower and the lightning gun throw (`hm_blaze.h` in `native/src/` says how it is told from the rest), as `game/slopeBlaze.ts` draws it. */
#define BLAZE_LINE  1.0f
#define BLAZE_WIDE  2.0f
#define BLAZE_FIRE  3.0f
#define BLAZE_SMOKE 4.0f
#define BLAZE_SHINE 5.0f
#define BLAZE_FLARE 6.0f

/* Noise in four sizes, drawn apart about its middle: billows, or creases. */
static float blazeNoise(float2 p, bool creases) {
    float sum = 0.0f, a = 0.5f, cells = 4.0f;
    for (int i = 0; i < 3; i++) {
        float n = farNoise(p * cells + float2(17.3f, 41.7f) * float(i));
        sum += a * (creases ? 1.0f - abs(2.0f * n - 1.0f) : n);
        a *= 0.55f; cells *= 2.0f;
    }
    return clamp((sum / 0.926f - (creases ? 0.62f : 0.5f)) * 1.9f + 0.5f, 0.0f, 1.0f);
}

/* Whether a bolt's piece is told by this instance. */
static bool blazePiece(OrbInstance o) { return o.emissive < -19.5f && o.emissive > -36.0f; }

vertex OrbOut orb_vertex(uint vid [[vertex_id]],
                         uint iid [[instance_id]],
                         constant FrameUniforms &u [[buffer(1)]],
                         const device OrbInstance *orbs [[buffer(2)]]) {
    const float2 quad[6] = {
        float2(-1.0f, -1.0f), float2( 1.0f, -1.0f), float2(-1.0f,  1.0f),
        float2(-1.0f,  1.0f), float2( 1.0f, -1.0f), float2( 1.0f,  1.0f)
    };
    OrbInstance o = orbs[iid];
    float2 q = quad[vid];
    float3 toCam = normalize(u.camPosTime.xyz - float3(o.x, o.y, o.z));
    float3 right = normalize(cross(float3(0.0f, 1.0f, 0.0f), toCam));
    float3 up    = cross(toCam, right);
    float3 wp = float3(o.x, o.y, o.z) + (right * q.x + up * q.y) * o.size;

    OrbOut out;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldPos = wp;
    out.uv = q;
    out.color = float3(o.r, o.g, o.b);
    out.emissive = o.emissive;

    /* Fire and lightning. (Everything handed on is the same over the whole sheet but `uv`, and is not blended between its corners.) */
    out.look = float4(0.0f, 0.0f, 0.0f, 0.0f);
    out.kind = 0.0f;
    float3 at = float3(o.x, o.y, o.z), given = float3(o.r, o.g, o.b);
    if (blazePiece(o)) {
        /* Between two of a bolt's points, turned to the eye, meeting the pieces before and after it edge to edge, where they are of the same line. */
        bool wide = o.emissive < -29.5f;
        float e = q.y * 0.5f + 0.5f, w1 = o.size * (wide ? 1.0f : 0.6f);
        float3 on = normalize(given), before = on, after = on;
        if (iid > 0u) {
            OrbInstance a = orbs[iid - 1u];
            float3 d = float3(a.r, a.g, a.b);
            if (blazePiece(a) && length(float3(a.x, a.y, a.z) + d - at) < 0.002f) before = normalize(d);
        }
        OrbInstance z = orbs[iid + 1u];
        if (blazePiece(z) && length(at + given - float3(z.x, z.y, z.z)) < 0.002f) { after = normalize(float3(z.r, z.g, z.b)); w1 = z.size; }
        float3 p = at + given * e, way = normalize(on * 1.01f + (e < 0.5f ? before : after)), seen = u.camPosTime.xyz - p;
        float3 aside = normalize(cross(way, seen) + float3(1e-5f, 0.0f, 0.0f)), flat_ = normalize(cross(on, seen) + float3(1e-5f, 0.0f, 0.0f));
        float w = max(mix(o.size, w1, e), length(seen) * 0.0009f) * 6.0f / max(dot(aside, flat_), 0.55f);
        out.worldPos = p + aside * (w * q.x);
        out.look = float4(-o.emissive - (wide ? 30.0f : 20.0f), 0.0f, 0.0f, 0.0f);
        out.kind = wide ? BLAZE_WIDE : BLAZE_LINE;
    } else if (o.emissive < -699.0f && o.emissive > -703.0f) {
        /* Laid along the snow, and drawn a little nearer the eye than it is, along the line it is seen on. */
        float strong = length(given);
        float3 n = given / max(strong, 1e-4f), side = normalize(cross(n, float3(0.0f, 0.0f, 1.0f))), on = cross(n, side);
        float3 p = at + (side * q.x + on * q.y) * o.size;
        out.worldPos = u.camPosTime.xyz + (p - u.camPosTime.xyz) * 0.965f;
        out.look = float4(strong, -o.emissive - 700.0f, 0.0f, 0.0f);
        out.kind = BLAZE_SHINE;
    } else if (o.emissive < -99.0f) {
        float code = -o.emissive, size = abs(o.size), tall = 1.0f, turn = 0.0f;
        if (code < 399.0f) {
            /* A tongue of fire, along its way as it is seen, drawn out the more the younger, if it is the jet's. */
            bool jet = o.size < 0.0f;
            float seed = floor(code - 100.0f), k = code - 100.0f - seed, x = dot(given, right), y = dot(given, up), side = length(float2(x, y)) / max(length(given), 1e-3f);
            tall = 1.0f + (jet ? 3.4f * (1.0f - k) * (1.0f - k) : 0.45f) * side;
            turn = (side > 0.05f ? atan2(x, y) : 0.0f) + (fract(seed * 0.618f) - 0.5f) * 0.7f;
            out.look = float4(k, (0.85f + 0.3f * fract(seed * 0.377f)) * (jet ? 1.3f - 0.75f * k : 1.12f - 0.5f * k), seed * 0.173f, 0.0f);
            out.kind = BLAZE_FIRE;
        } else if (code < 699.0f) {
            float seed = floor(code - 400.0f);
            turn = o.b;
            out.look = float4(code - 400.0f - seed, o.r, seed * 0.173f, o.g);
            out.kind = BLAZE_SMOKE;
        } else {
            out.look = float4(o.r, (code - 800.0f) * 0.17f, 0.0f, 0.0f);
            out.kind = BLAZE_FLARE;
        }
        float cs = cos(turn), sn = sin(turn);
        float2 d = float2(q.x, q.y * tall) * size;
        float3 p = at + right * (d.x * cs + d.y * sn) + up * (d.y * cs - d.x * sn);
        /* (A little nearer the eye than it is, as above, or the snow would cut a line through it.) */
        float3 off = p - u.camPosTime.xyz;
        out.worldPos = out.kind == BLAZE_FLARE ? p : u.camPosTime.xyz + off * (1.0f - min(0.4f / max(length(off), 0.4f), 0.15f));
    }
    if (out.kind > 0.5f) out.position = u.viewProj * float4(out.worldPos, 1.0f);
    return out;
}

/* Light given off over what is behind it, hidden by as much as `hides`: neither is the other's share, as the blending would have it, so the light is given back what that takes. */
static float4 blazeOver(float3 light, float hides, constant FrameUniforms &u) {
    float a = clamp(hides, 0.004f, 1.0f);
    return float4(maybeToneMap(light / a, u), a);
}

static float4 blazeColour(float kind, float4 l, float2 p, float3 P, constant FrameUniforms &u) {
    float r = length(p);
    if (kind < 2.5f) {
        /* A bolt: a white core, a close blue sheath; or the wide glow under it. */
        float a = abs(p.x), d = a * 6.0f;
        if (kind > 1.5f) { float wide = pow(max(1.0f - a, 0.0f), 2.2f); return blazeOver(float3(0.1f, 0.2f, 1.1f) * (wide * l.x), wide * 0.42f * l.x, u); }
        float core = exp(-0.9f * d * d), sheath = exp(-0.75f * d) * (1.0f - a);
        return blazeOver((float3(5.5f, 7.0f, 9.5f) * core + float3(0.3f, 0.62f, 3.4f) * sheath) * l.x, (core + sheath * 0.95f) * l.x, u);
    }
    if (kind < 3.5f) {
        /* Fire: noise run down it as it burns, itself bent by a slower one; eaten away from its edge in, the more the older; and let go of close to the eye, or it would fill the picture. */
        float2 own = float2(l.z, l.z * 1.7f), b0 = p * float2(0.2f, 0.14f) + own - float2(0.0f, l.x * 0.5f);
        float2 bend = float2(blazeNoise(b0, false), blazeNoise(b0 + float2(5.2f, 1.3f), false)) - 0.5f;
        float2 f0 = p * float2(0.36f, 0.22f) + own * 2.3f + bend * 0.3f - float2(0.0f, l.x * 1.1f);
        float fine = blazeNoise(f0, false), crease = blazeNoise(f0, true);
        float far = length(float2((p.x + bend.x * 0.5f) * (p.y * 0.4f + 1.2f), p.y + bend.y * 0.3f));
        float body = (1.0f - far) * 1.35f + (fine - 0.5f) * 1.25f - l.x * l.x * 1.05f;
        float thick = smoothstep(0.02f, 0.42f, body) * (1.0f - smoothstep(0.75f, 1.0f, max(abs(p.x), abs(p.y)))) * (1.0f - smoothstep(0.9f, 1.0f, l.x)) * smoothstep(1.5f, 5.0f, length(P - u.camPosTime.xyz));
        float heat = clamp((body * 0.62f + crease * 0.6f - 0.14f) * l.y, 0.0f, 1.0f);
        float3 glow = mix(float3(0.5f, 0.045f, 0.002f), float3(1.7f, 0.33f, 0.02f), smoothstep(0.1f, 0.42f, heat));
        glow = mix(glow, float3(2.9f, 1.35f, 0.17f), smoothstep(0.4f, 0.74f, heat));
        glow = mix(glow, float3(4.4f, 3.3f, 1.7f), smoothstep(0.78f, 1.0f, heat));
        return blazeOver(glow * (thick * 0.5f), thick * 0.84f, u);
    }
    if (kind < 4.5f) {
        /* Smoke: lighter above, darker in its folds, and lit from under by the fire while it is young. */
        float2 own = float2(l.z, l.z * 1.7f), b0 = p * 0.16f + own - float2(0.0f, l.x * 0.22f);
        float2 bend = float2(blazeNoise(b0, false), blazeNoise(b0 + float2(5.2f, 1.3f), false)) - 0.5f;
        float n = blazeNoise(p * 0.24f + own * 2.3f + bend * 0.22f, false), body = (1.0f - r) * 1.5f + (n - 0.5f) * 1.15f - l.x * 0.35f;
        float thick = smoothstep(0.05f, 0.75f, body) * (1.0f - smoothstep(0.8f, 1.0f, r)) * (l.w * 0.1f + 1.0f) * l.y * smoothstep(1.5f, 5.0f, length(P - u.camPosTime.xyz));
        float lit = (p.y * 0.25f + 0.75f) * (n * 0.7f + 0.5f), under = (1.0f - smoothstep(0.0f, 0.45f, l.x)) * (1.0f - smoothstep(-0.8f, 0.5f, p.y)) * (1.0f - l.w);
        float3 black = mix(float3(0.035f, 0.03f, 0.028f), float3(0.2f, 0.19f, 0.185f), l.x), pale = mix(float3(0.55f, 0.55f, 0.57f), float3(0.76f, 0.76f, 0.78f), l.x);
        return blazeOver((mix(black, pale, l.w) * lit + float3(0.9f, 0.2f, 0.025f) * under) * thick, thick, u);
    }
    if (kind < 5.5f) {
        /* On the snow: firelight, a bolt's light, or the dark a fire leaves. */
        float f = clamp(1.0f - r * (1.0f + (blazeNoise(P.xz * 0.21f, false) - 0.5f) * 0.16f), 0.0f, 1.0f), soft = f * f * (3.0f - 2.0f * f) * l.x;
        if (l.y < 0.5f) return blazeOver(float3(1.25f, 0.42f, 0.07f) * soft, soft * 0.45f, u);
        if (l.y < 1.5f) return blazeOver(float3(0.16f, 0.36f, 1.15f) * soft, min(soft * 0.5f, 0.5f), u);
        return blazeOver(float3(0.075f, 0.07f, 0.075f) * soft, soft, u);
    }
    /* The flare where a bolt strikes: a white middle, a soft glow, a few uneven rays. */
    float2 way = p / max(r, 0.001f);
    float f = clamp(1.0f - r, 0.0f, 1.0f), rays = smoothstep(0.55f, 0.95f, blazeNoise(way * 0.19f + float2(l.y, l.y * 1.7f), false));
    float middle = exp(-170.0f * r * r), glow = f * f * f * 0.5f + pow(f, 2.2f) * rays * 0.6f;
    return blazeOver((float3(5.0f, 6.5f, 9.0f) * middle + float3(0.3f, 0.6f, 2.9f) * glow) * l.x, (middle + glow * 0.8f) * l.x, u);
}

fragment float4 orb_fragment(OrbOut in [[stage_in]],
                             constant FrameUniforms &u [[buffer(1)]]) {
    float2 p = in.uv;
    if (in.kind > 0.5f) return blazeColour(in.kind, in.look, p, in.worldPos, u);
    float r2 = dot(p, p);
    if (r2 > 1.0f) discard_fragment();
    float t = u.camPosTime.w;

    // 1. Turbulent oily black/grey smoke puff (`emissive < 0`: alpha = -emissive, zero white washout)
    if (in.emissive < 0.0f) {
        float n1 = farNoise(p * 2.6f + in.worldPos.xz * 0.45f - float2(0.0f, t * 1.4f));
        float n2 = farNoise(p * 5.4f - in.worldPos.zx * 0.65f - float2(0.0f, t * 2.2f));
        float wR = sqrt(r2) + (n1 - 0.5f) * 0.36f + (n2 - 0.5f) * 0.18f;
        float alpha = smoothstep(0.98f, 0.18f, wR) * clamp(-in.emissive, 0.0f, 1.0f);
        if (alpha < 0.01f) discard_fragment();
        float3 sootCol = in.color * (0.75f + 0.35f * n1);
        return float4(maybeToneMap(sootCol, u), alpha);
    }

    // 2. Turbulent black-body inferno flame tongue (hot fire hue: r > 0.85, b < 0.52)
    if (in.color.r > 0.85f && in.color.b < 0.52f && in.emissive > 1.2f) {
        float2 fp = p * 2.4f + float2(in.worldPos.x * 0.7f, in.worldPos.z * 0.7f);
        float n1 = farNoise(fp - float2(0.0f, t * 6.8f));
        float n2 = farNoise(fp * 2.3f - float2(t * 1.5f, t * 11.5f));
        float turb = (n1 - 0.5f) * 0.52f + (n2 - 0.5f) * 0.26f;
        float wR = sqrt(r2) + turb;
        float body = clamp(1.0f - wR, 0.0f, 1.0f);
        if (body < 0.02f) discard_fragment();
        // Black-body ramp: crimson edge -> molten orange -> solar yellow -> blinding HDR white-hot core
        float heat = clamp(body * 1.22f * clamp(in.emissive * 0.28f, 0.45f, 1.25f), 0.0f, 1.0f);
        float3 crimson  = float3(0.72f, 0.05f, 0.01f);
        float3 molten   = float3(1.45f, 0.42f, 0.03f);
        float3 solar    = float3(2.20f, 1.45f, 0.28f);
        float3 whiteHot = float3(3.80f, 3.30f, 2.30f);
        float3 col = mix(crimson, molten, smoothstep(0.08f, 0.40f, heat));
        col = mix(col, solar, smoothstep(0.40f, 0.74f, heat));
        col = mix(col, whiteHot, smoothstep(0.74f, 0.98f, heat));
        float alpha = smoothstep(0.02f, 0.30f, body);
        return float4(maybeToneMap(col, u), alpha);
    }

    // 3. Shocking electric plasma starburst corona (high-voltage blue/cyan hue: b > 0.82, r < 0.72)
    if (in.color.b > 0.82f && in.color.r < 0.72f && in.emissive > 1.2f) {
        float dist = sqrt(r2);
        float fall = clamp(1.0f - dist, 0.0f, 1.0f);
        float ang = atan2(p.y, p.x);
        float r1 = abs(sin(ang * 7.0f + t * 24.0f + in.worldPos.x));
        float r2s = abs(sin(ang * 13.0f - t * 31.0f + in.worldPos.z));
        float spikes = pow(r1 * 0.6f + r2s * 0.4f, 2.4f);
        float corona = pow(fall, 2.2f) + pow(fall, 2.6f) * spikes * 1.65f;
        float3 elecBlue = float3(0.26f, 0.62f, 2.60f);
        float3 cyan     = float3(0.45f, 0.90f, 3.20f);
        float3 coreW    = float3(3.40f, 3.80f, 4.80f);
        float3 col = mix(elecBlue, cyan, smoothstep(0.15f, 0.58f, fall));
        col = mix(col, coreW, pow(fall, 2.4f));
        col *= (0.75f + 0.35f * clamp(in.emissive * 0.35f, 0.4f, 1.8f));
        return float4(maybeToneMap(col, u), clamp(corona * 0.95f, 0.0f, 1.0f));
    }

    // 4. Default soft emissive orb / loot / flash
    float core = pow(1.0f - r2, 1.6f);
    float3 col = mix(in.color, float3(1.0f), core * 0.55f) * in.emissive;
    return float4(maybeToneMap(col, u), core);
}

/* ---------------- 6. Carved Twin Ski Tracks & Snow / Powder / Chimney Smoke Particles ---------------- */

struct TrackOut {
    float4 position [[position]];
    float3 worldPos;
    float3 worldNormal;
    float2 across;
    float4 params; // x = age, y = side, z = skid, w = deep
    float  ridgeLit;
};

vertex TrackOut track_vertex(TrackVertex in [[stage_in]],
                             constant FrameUniforms &u [[buffer(1)]],
                             texture2d<float, access::read> ridgeNear [[texture(4)]],
                             texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    TrackOut out;
    out.worldPos = in.pos;
    out.position = u.viewProj * float4(in.pos, 1.0f);
    out.worldNormal = normalize(in.norm);
    out.across = in.across;
    out.params = in.params;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, in.pos.xz);
    return out;
}

fragment float4 track_fragment(TrackOut in [[stage_in]],
                               constant FrameUniforms &u [[buffer(1)]],
                               depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    float age = in.params.x;
    float side = in.params.y;
    float skid = in.params.z;
    float deep = in.params.w;

    float tx = side * 2.0f - 1.0f;
    float ax = abs(tx);
    float3 n0 = normalize(in.worldNormal);
    float3 acr = normalize(float3(in.across.x, 0.0f, in.across.y) + float3(1e-5f, 0.0f, 0.0f));
    acr = normalize(acr - n0 * dot(acr, n0));

    float trough = tx * smoothstep(0.95f, 0.45f, ax) * mix(1.05f, 0.65f, skid);
    float berm = sign(tx) * smoothstep(0.50f, 0.74f, ax) * smoothstep(0.98f, 0.78f, ax) * (-0.62f - 0.25f * deep);
    float rail = sign(tx) * smoothstep(0.18f, 0.34f, ax) * smoothstep(0.50f, 0.34f, ax) * 0.26f * (1.0f - skid);
    float chatter = sin(dot(in.worldPos.xz, float2(14.0f, 11.0f))) * 0.08f * skid;
    float3 N = normalize(n0 - acr * ((trough + berm + rail + chatter) * (0.68f + 0.6f * deep)));

    float3 P = in.worldPos;
    float3 camPos = u.camPosTime.xyz;
    float3 V = normalize(camPos - P);
    float dist = length(camPos - P);
    float3 L = normalize(u.sunDirMicro.xyz);
    bool ultra = (u.matParams.z > 0.5f);

    float pcfShadow = sampleSunShadow(shadowMap, u.shadowVP, P, n0, L, u.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis    = min(pcfShadow, in.ridgeLit) * cloudLit;

    /* (Lit as the browser's tracks are, a `MeshStandardNodeMaterial` in the scene's lights, and painted its colours, linear: the blue a
     * groove is in the sun's shadow under a clear sky, paled toward the snow's white under cloud or by night (`stepWeather`).) */
    BrowserLight bl = browserLightOf(u);
    float3 irradiance = landSkyLight(bl, N.y);
    float pale = max(max(smoothstep(0.0f, 0.45f, u.wxParams.y) * 0.9f, smoothstep(0.45f, 1.00f, u.wxParams.y)), u.wxParams.x);
    float3 paint = 1.0f + float3(0.18f, 0.12f, 0.05f) * pale;

    /* (Snow's own colour: its depth is the light on its walls and the shade its near rim throws, as in `makeTrackMaterial`.) */
    float3 carvedCol = float3(0.64f, 0.71f, 0.81f);
    float3 scrapedCol = float3(0.76f, 0.81f, 0.87f);
    float3 trenchCol = float3(0.55f, 0.63f, 0.75f);
    float sunSide = dot(L, acr) / max(dot(L, n0), 0.12f) * (1.0f + 1.2f * deep); /* (The deeper, the longer its rim's shade.) */
    float rimShade = smoothstep(-0.2f, 0.25f, tx * sign(sunSide) - (0.62f - abs(sunSide) * 0.62f)) * smoothstep(0.7f, 0.5f, ax) * smoothstep(0.04f, 0.4f, abs(sunSide));
    float3 grooveAo = mix(0.80f - 0.22f * deep, 1.05f, smoothstep(0.32f, 0.78f, ax)) * mix(float3(1.0f), mix(float3(0.62f, 0.70f, 0.84f), float3(0.42f, 0.52f, 0.70f), deep), rimShade * (0.75f + 0.2f * deep));
    float3 albedo = mix(mix(carvedCol, scrapedCol, skid), trenchCol, 0.55f * deep) * paint * grooveAo;

    float ndlRaw = dot(N, L);
    float directDiff = max(ndlRaw, 0.0f);
    float wrapS = max((ndlRaw + 0.24f) / 1.24f - directDiff, 0.0f);
    float3 sss = float3(0.68f, 0.84f, 1.00f) * (wrapS * 0.20f * sunVis);
    float3 H = normalize(L + V);
    float rough = mix(0.46f, 0.82f, smoothstep(0.28f, 0.82f, ax));
    float spec = pow(max(dot(N, H), 0.0f), mix(12.0f, 54.0f, 1.0f - rough)) * 0.36f * sunVis;
    float bermMask = smoothstep(0.50f, 0.75f, ax) * smoothstep(0.98f, 0.78f, ax);
    float3 glint = computeSnowGlint(P, N, L, V, dist, bermMask * 0.48f, ultra) * glintSun(sunVis);
    float3 torchLit = evalTorchLight(P, N, u);

    float3 lit = albedo * (irradiance + bl.sun * (directDiff * sunVis) + torchLit) + bl.sun * (sss + spec + glint * 3.14159265f);
    lit = applyAlpineFog(lit, P, u);
    float alpha = (1.0f - age) * smoothstep(1.0f, 0.72f, ax) * mix(0.68f, 0.88f, max(1.0f - skid, deep));
    return float4(maybeToneMap(lit, u), alpha);
}

struct PartOut {
    float4 position [[position]];
    float3 worldPos;
    float2 uv;
    float  alpha;
    float  kind;
    float  phase;
    float  ridgeLit;
};

vertex PartOut particle_vertex(uint vid [[vertex_id]],
                               uint iid [[instance_id]],
                               constant FrameUniforms &u [[buffer(1)]],
                               const device GPUParticle *parts [[buffer(2)]],
                               texture2d<float, access::read> ridgeNear [[texture(4)]],
                               texture2d<float, access::read> ridgeFar  [[texture(5)]]) {
    const float2 quad[6] = {
        float2(-1.0f, -1.0f), float2( 1.0f, -1.0f), float2(-1.0f,  1.0f),
        float2(-1.0f,  1.0f), float2( 1.0f, -1.0f), float2( 1.0f,  1.0f)
    };
    GPUParticle pt = parts[iid];
    float2 q = quad[vid];
    float3 center = float3(pt.x, pt.y, pt.z);
    float3 toCam = normalize(u.camPosTime.xyz - center);
    float3 right = normalize(cross(float3(0.0f, 1.0f, 0.0f), toCam));
    float3 up    = cross(toCam, right);
    float3 wp;
    if (pt.kind < 0.5f && pt.pad1 > 0.05f) {
        /* Stretch falling snowflakes along screen-projected wind/fall direction during whiteout gales. */
        float3 windDir = normalize(float3(mix(2.8f, 18.5f, pt.pad1), -mix(4.4f, 9.2f, pt.pad1), mix(1.2f, 8.5f, pt.pad1)));
        float wxScr = dot(windDir, right), wyScr = dot(windDir, up);
        float wLen = max(length(float2(wxScr, wyScr)), 0.001f);
        float3 along = right * (wxScr / wLen) + up * (wyScr / wLen);
        float3 across = right * (-wyScr / wLen) + up * (wxScr / wLen);
        float stretch = 1.0f + pt.pad1 * 2.6f;
        wp = center + (across * q.x + along * (q.y * stretch)) * pt.size;
    } else {
        wp = center + (right * q.x + up * q.y) * pt.size;
    }
    PartOut out;
    out.position = u.viewProj * float4(wp, 1.0f);
    out.worldPos = wp;
    out.uv = q;
    out.alpha = pt.alpha;
    out.kind = pt.kind;
    out.phase = pt.pad0;
    out.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, center.xz);
    return out;
}

fragment float4 particle_fragment(PartOut in [[stage_in]],
                                  constant FrameUniforms &u [[buffer(1)]],
                                  depth2d<float, access::sample> shadowMap [[texture(7)]]) {
    float r2 = dot(in.uv, in.uv);
    if (r2 > 1.0f) discard_fragment();

    float3 P = in.worldPos;
    float3 camPos = u.camPosTime.xyz;
    float3 V = normalize(camPos - P);
    float3 L = normalize(u.sunDirMicro.xyz);
    /* (The browser's lights, as a grain of snow facing a little up takes them: `BrowserLight`.) */
    BrowserLight bl = browserLightOf(u);
    float3 sunColor = bl.sun;
    float3 ambient = landSkyLight(bl, 0.36f);

    float shadow = sampleSunShadow(shadowMap, u.shadowVP, P, float3(0.0f, 1.0f, 0.0f), L, u.fxFlags.x, false);
    float sunVis = min(shadow, in.ridgeLit) * sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float3 torchLit = evalTorchLight(P, float3(0.0f, 1.0f, 0.0f), u);

    if (in.kind > 3.5f) {
        /* Cold-air exhaled breath vapor: soft sunlit/torchlit mist drifting off horse muzzle and rider head. */
        float wisp = 0.72f + 0.28f * sin(in.uv.x * 4.5f + in.phase) * cos(in.uv.y * 4.5f - in.phase);
        float soft = pow(max(1.0f - r2, 0.0f), 1.9f) * wisp;
        float fwd = pow(max(dot(-V, L), 0.0f), 2.2f);
        float3 breathLit = float3(0.95f, 0.97f, 1.00f) * (ambient * 0.80f + sunColor * ((0.52f + 0.75f * fwd) * sunVis) + torchLit * 1.4f);
        breathLit = applyAlpineFog(breathLit, P, u);
        return float4(maybeToneMap(breathLit, u), soft * in.alpha);
    }

    if (in.kind > 2.5f) {
        /* Sparkling airborne ice-crystal grains kicked up by skis (respects live sun/cloud/night lighting). */
        float r = sqrt(r2);
        float star = max(exp(-abs(in.uv.x) * 7.0f) * (1.0f - r), exp(-abs(in.uv.y) * 7.0f) * (1.0f - r));
        float core = pow(max(1.0f - r2, 0.0f), 2.4f);
        float twinkle = pow(max(0.5f + 0.5f * sin(u.camPosTime.w * 19.0f + in.phase + dot(V, L) * 9.0f), 0.0f), 3.0f);
        float3 prism = 1.0f + 0.22f * cos(in.phase + float3(0.0f, 2.094f, 4.188f));
        float3 grainLit = (ambient * 0.32f + sunColor * (0.45f + twinkle * 2.8f) * sunVis + torchLit * 1.25f) * prism;
        grainLit = applyAlpineFog(grainLit, P, u);
        float a = saturate((core * 0.7f + star * 0.9f) * (0.35f + 0.65f * twinkle) * in.alpha);
        return float4(maybeToneMap(grainLit, u), a);
    }

    if (in.kind > 1.5f) {
        /* Warm village hearth chimney smoke with subtle organic curl breakup and live sky/dusk tinting. */
        float curl = 0.76f + 0.24f * sin(in.uv.x * 5.2f + u.camPosTime.w * 1.1f + in.phase) * cos(in.uv.y * 4.8f - in.phase);
        float puff = pow(max(1.0f - r2, 0.0f), 1.5f) * curl;
        float3 smokeTint = mix(float3(0.86f, 0.88f, 0.92f), float3(1.02f, 0.78f, 0.64f), u.wxParams.x * 0.45f);
        float3 smokeLit = smokeTint * (ambient * 0.85f + sunColor * (0.45f * sunVis) + torchLit * 0.5f);
        smokeLit = applyAlpineFog(smokeLit, P, u);
        return float4(maybeToneMap(smokeLit, u), puff * in.alpha * 0.68f);
    }

    if (in.kind > 0.5f) {
        /* Lit & shadowed ski powder spray with forward-scattered silver sun rim */
        float soft = pow(1.0f - r2, 1.8f);
        float fwd = pow(max(dot(-V, L), 0.0f), 2.5f);
        float3 sprayLit = float3(0.95f, 0.97f, 1.00f) * (ambient * 0.72f + sunColor * ((0.55f + 0.65f * fwd) * sunVis) + torchLit);
        sprayLit = applyAlpineFog(sprayLit, P, u);
        return float4(maybeToneMap(sprayLit, u), soft * in.alpha);
    }

    /* Falling snowflakes tinted by sky, sun, warm night torchlight, and fog */
    float soft = smoothstep(1.0f, 0.15f, r2);
    float3 flakeLit = float3(0.98f, 0.99f, 1.00f) * (ambient * 0.78f + sunColor * (0.48f * sunVis) + torchLit * 1.8f);
    flakeLit = applyAlpineFog(flakeLit, P, u);
    return float4(maybeToneMap(flakeLit, u), soft * in.alpha);
}

/* ---------------- 7. HDR Selective Bloom & AgX Filmic Tone Mapping Post-FX ---------------- */

struct PostOut {
    float4 position [[position]];
    float2 uv;
};

vertex PostOut post_vertex(uint vid [[vertex_id]]) {
    const float2 pos[3] = { float2(-1.0f, -1.0f), float2(3.0f, -1.0f), float2(-1.0f, 3.0f) };
    PostOut out;
    out.position = float4(pos[vid], 0.0f, 1.0f);
    out.uv = float2(pos[vid].x * 0.5f + 0.5f, 0.5f - pos[vid].y * 0.5f);
    return out;
}

fragment float4 bloom_extract_fragment(PostOut in [[stage_in]],
                                       constant PostUniforms &pu [[buffer(0)]],
                                       texture2d<float, access::sample> hdrTex [[texture(0)]]) {
    constexpr sampler sLin(filter::linear, address::clamp_to_edge);
    /* The browser's glare (`glareOf` in `game/slope.ts`): only what is brighter than sunlit snow, the sun's disc, glints, fire, flashes,
     * by its brightest channel, none below the threshold (1.05) and all above twice it; and none brighter than the sun's disc. (Taken by
     * luminance from 0.89 had let the snow in sun through, which veiled the whole picture.) */
    float3 c = hdrTex.sample(sLin, in.uv).rgb;
    float most = max(c.r, max(c.g, c.b));
    float thr = pu.texelDir.z;
    return float4(min(c * smoothstep(thr, thr * 2.0f, most), float3(32.0f)), 1.0f);
}

static inline float linearViewDepth(float rawD, float zNear, float zFar) {
    return (zNear * zFar) / max(zFar - rawD * (zFar - zNear), 1e-4f);
}

/* Premultiplied foreground-excluded background blur extract (`bgMask` in `game/slope.ts` L11096-11101) */
fragment float4 dof_extract_fragment(PostOut in [[stage_in]],
                                     constant PostUniforms &pu [[buffer(0)]],
                                     texture2d<float, access::sample> hdrTex [[texture(0)]],
                                     depth2d<float, access::sample> depthTex [[texture(2)]]) {
    constexpr sampler sLin(filter::linear, address::clamp_to_edge);
    float3 c = hdrTex.sample(sLin, in.uv).rgb;
    float d  = linearViewDepth(depthTex.sample(sLin, in.uv), pu.blurParams.z, pu.blurParams.w);
    float focus = max(abs(pu.blurParams.x), 3.0f);
    float bgMask = smoothstep(focus * 1.2f, focus * 2.2f, d);
    return float4(c * bgMask, bgMask);
}

fragment float4 bloom_blur_fragment(PostOut in [[stage_in]],
                                    constant PostUniforms &pu [[buffer(0)]],
                                    texture2d<float, access::sample> srcTex [[texture(0)]]) {
    constexpr sampler sLin(filter::linear, address::clamp_to_edge);
    const float w[5] = { 0.227027f, 0.1945946f, 0.1216216f, 0.054054f, 0.016216f };
    float2 stepUV = pu.texelDir.xy;
    float4 acc = srcTex.sample(sLin, in.uv) * w[0];
    for (int i = 1; i < 5; i++) {
        float2 off = stepUV * float(i) * 1.35f;
        acc += srcTex.sample(sLin, in.uv + off) * w[i];
        acc += srcTex.sample(sLin, in.uv - off) * w[i];
    }
    return acc;
}

/* Blender / Troy Sobotka AgX Filmic Tone Mapping (exact parity with WebGPU AgXToneMapping!) */
static inline float3 agxDefaultContrastApprox(float3 x) {
    float3 x2 = x * x;
    float3 x4 = x2 * x2;
    return + 15.5f    * x4 * x2
           - 40.14f   * x4 * x
           + 31.96f   * x4
           - 6.868f   * x2 * x
           + 0.4298f  * x2
           + 0.1191f  * x
           - 0.00232f;
}

/* Exact Three.js Filament/Blender Rec.2020 AgX Tone Mapping (`AgXToneMapping` in `tonemapping_pars_fragment.glsl.js`).
 * Inputs and outputs are Linear-sRGB: linearizing via `pow(v, 2.2)` after the sigmoid avoids double-gamma overexposure
 * when `sampleTM` applies `linearToSrgb`. */
static inline float3 agxToneMap(float3 col) {
    const float3x3 linearSrgbToRec2020 = float3x3(
        float3(0.6274f, 0.0691f, 0.0164f),
        float3(0.3293f, 0.9195f, 0.0880f),
        float3(0.0433f, 0.0113f, 0.8956f)
    );
    const float3x3 linearRec2020ToSrgb = float3x3(
        float3( 1.6605f, -0.1246f, -0.0182f),
        float3(-0.5876f,  1.1329f, -0.1006f),
        float3(-0.0728f, -0.0083f,  1.1187f)
    );
    const float3x3 agxInset = float3x3(
        float3(0.856627153315983f,  0.137318972929847f, 0.11189821299995f),
        float3(0.0951212405381588f, 0.761241990602591f, 0.0767994186031903f),
        float3(0.0482516061458583f, 0.101439036467562f, 0.811302368396859f)
    );
    const float3x3 agxOutset = float3x3(
        float3( 1.1271005818144368f,  -0.1413297634984383f,  -0.14132976349843826f),
        float3(-0.11060664309660323f,  1.157823702216272f,   -0.11060664309660294f),
        float3(-0.016493938717834573f,-0.016493938717834257f, 1.2519364065950405f)
    );
    float3 v = linearSrgbToRec2020 * max(col, float3(0.0f));
    v = agxInset * v;
    v = max(v, float3(1e-10f));
    v = log2(v);
    v = (v - (-12.47393f)) / (4.026069f - (-12.47393f));
    v = saturate(v);
    v = agxDefaultContrastApprox(v);
    v = agxOutset * v;
    v = pow(max(v, float3(0.0f)), float3(2.2f));
    v = linearRec2020ToSrgb * v;
    return saturate(v);
}

/* Khronos PBR Neutral tone mapping matching Three.js `NeutralToneMapping`. */
static inline float3 neutralToneMap(float3 c) {
    float x = min(c.r, min(c.g, c.b));
    float offset = (x < 0.08f) ? (x - 6.25f * x * x) : 0.04f;
    c -= offset;
    float peak = max(c.r, max(c.g, c.b));
    if (peak < 0.76f) return c;
    float d = 1.0f - 0.76f;
    float newPeak = 1.0f - d * d / (peak + d - 0.76f);
    c *= (newPeak / max(peak, 1e-5f));
    float g = 1.0f - 1.0f / (0.15f * (peak - newPeak) + 1.0f);
    return mix(c, float3(newPeak), g);
}

/* `photoTone` in `game/slopeSky.ts`: straight through the darks and the middle, then over a shoulder, hue held as it brightens. */
static inline float3 photoTone(float3 c) {
    const float from = 0.45f, over = 0.55f;
    float3 lit = max(c, float3(0.0f));
    float most = max(max(lit.r, max(lit.g, lit.b)), 1e-4f);
    float3 each = min(lit, float3(from)) + (1.0f - exp(max(lit - from, float3(0.0f)) / -over)) * over;
    float top = min(most, from) + (1.0f - exp(max(most - from, 0.0f) / -over)) * over;
    float3 held = mix(lit / most, float3(1.0f), saturate((most - 1.0f) / (most + 2.0f)) * 0.6f) * top;
    return mix(each, held, 0.6f);
}

static inline float3 applySelectedToneMap(float3 hdr, float mode) {
    if (mode > 2.5f) return saturate(photoTone(hdr));
    if (mode > 1.5f) return saturate(neutralToneMap(max(hdr, float3(0.0f))));
    if (mode > 0.5f) return agxToneMap(hdr);
    /* three's ACESFilmicToneMapping, as the browser's (`game/slope.ts`: ACES, at an exposure of 1.02) */
    return saturate(acesFilm(max(hdr, float3(0.0f))));
}

/* Weather-adaptive alpine color grading matching browser Phase 1 (`LOOKS.alpine` -> `overcast` -> `night`): shadow/highlight split tint,
 * adaptive S-curve/saturation/vignette, and Jimenez IGN anti-banding dither. */
static inline float3 browserGrade(float3 c, float2 uv, float2 pixel, float night, float over) {
    const float3 W = float3(0.2126f, 0.7152f, 0.0722f);
    float3 shTint = mix(mix(float3(0.95f, 0.985f, 1.05f), float3(0.97f, 1.00f, 1.03f), over), float3(0.88f, 0.94f, 1.12f), night);
    float3 hiTint = mix(mix(float3(1.01f, 1.00f, 0.98f), float3(1.00f, 1.00f, 1.01f), over), float3(1.04f, 0.98f, 0.94f), night);
    float l0 = dot(c, W);
    float3 tinted = c * mix(shTint, hiTint, smoothstep(0.15f, 0.75f, l0));
    float curve = mix(0.20f, 0.12f, over) + 0.04f * night;
    float sat   = mix(1.06f, 0.84f, over);
    float fade  = mix(0.01f, 0.04f, over);
    float vig   = 0.22f + 0.06f * night;
    float3 curved = mix(tinted, tinted * tinted * (3.0f - 2.0f * tinted), curve);
    float3 rich = mix(float3(dot(curved, W)), curved, sat);
    float3 faded = mix(rich, float3(1.0f), fade);
    float edge = length((uv - 0.5f) * float2(1.0f, 0.78f));
    float grain = (fract(fract(dot(pixel, float2(0.06711056f, 0.00583715f))) * 52.9829189f) - 0.5f) / 255.0f;
    return faded * mix(1.0f, 1.0f - vig, smoothstep(0.32f, 0.8f, edge)) + grain;
}

static inline float lumaOf(float3 c) {
    return dot(c, float3(0.299f, 0.587f, 0.114f));
}

/* Temporal Anti-Aliasing (TAA) Resolve Pass: 3x3 neighborhood min/max variance clamp + temporal blend */
fragment float4 taa_resolve_fragment(PostOut in [[stage_in]],
                                     constant PostUniforms &pu [[buffer(0)]],
                                     texture2d<float, access::sample> currTex [[texture(0)]],
                                     texture2d<float, access::sample> histTex [[texture(1)]],
                                     depth2d<float, access::sample>   depthTex [[texture(2)]]) {
    constexpr sampler sLin(filter::linear, address::clamp_to_edge);
    float2 px = pu.texelDir.xy;
    float3 c  = currTex.sample(sLin, in.uv).rgb;
    float3 n  = currTex.sample(sLin, in.uv + float2( 0.0f, -px.y)).rgb;
    float3 s  = currTex.sample(sLin, in.uv + float2( 0.0f,  px.y)).rgb;
    float3 e  = currTex.sample(sLin, in.uv + float2( px.x,  0.0f)).rgb;
    float3 w  = currTex.sample(sLin, in.uv + float2(-px.x,  0.0f)).rgb;
    float3 ne = currTex.sample(sLin, in.uv + float2( px.x, -px.y)).rgb;
    float3 nw = currTex.sample(sLin, in.uv + float2(-px.x, -px.y)).rgb;
    float3 se = currTex.sample(sLin, in.uv + float2( px.x,  px.y)).rgb;
    float3 sw = currTex.sample(sLin, in.uv + float2(-px.x,  px.y)).rgb;

    float3 m1 = (c + n + s + e + w + ne + nw + se + sw) * (1.0f / 9.0f);
    float3 m2 = (c*c + n*n + s*s + e*e + w*w + ne*ne + nw*nw + se*se + sw*sw) * (1.0f / 9.0f);
    float3 sigma = sqrt(max(m2 - m1 * m1, float3(0.0f)));
    float3 cMin = m1 - sigma * 1.15f;
    float3 cMax = m1 + sigma * 1.15f;

    float2 histUV = in.uv;
    float histW = pu.params1.z;
    if (histW > 0.001f) {
        float rawD = depthTex.sample(sLin, in.uv, level(0));
        float4 ndc = float4(in.uv.x * 2.0f - 1.0f, 1.0f - in.uv.y * 2.0f, rawD, 1.0f);
        float4 wp = pu.invViewProj * ndc;
        wp /= max(abs(wp.w), 1e-5f) * (wp.w < 0.0f ? -1.0f : 1.0f);
        float4 prevClip = pu.prevViewProj * float4(wp.xyz, 1.0f);
        if (prevClip.w > 0.01f) {
            histUV = float2(prevClip.x / prevClip.w * 0.5f + 0.5f, 0.5f - prevClip.y / prevClip.w * 0.5f);
            if (histUV.x < 0.0f || histUV.x > 1.0f || histUV.y < 0.0f || histUV.y > 1.0f) histW = 0.0f;
        } else {
            histW = 0.0f;
        }
    }
    float3 hist = clamp(histTex.sample(sLin, clamp(histUV, float2(0.001f), float2(0.999f))).rgb, cMin, cMax);
    float3 outC = mix(c, hist, histW);
    return float4(outC, 1.0f);
}

/* Final HDR Composite: Distance DoF + Camera Motion Blur + Selective Bloom + Tone Map (ACES/AgX/Neutral) + Optional FXAA 3.11! */
fragment float4 composite_agx_fragment(PostOut in [[stage_in]],
                                       constant PostUniforms &pu [[buffer(0)]],
                                       texture2d<float, access::sample> hdrTex   [[texture(0)]],
                                       texture2d<float, access::sample> bloomTex [[texture(1)]],
                                       depth2d<float, access::sample>   depthTex [[texture(2)]],
                                       texture2d<float, access::sample> dofTex   [[texture(3)]]) {
    constexpr sampler sLin(filter::linear, address::clamp_to_edge);
    float exposure  = pu.texelDir.w;
    float tmMode    = pu.params1.x;
    bool  fxaaOn    = (pu.params1.y > 0.5f);
    float blurLevel = pu.params1.w;

    auto sampleSceneBlurred = [&](float2 uv, bool doMotion) -> float3 {
        if (blurLevel <= 0.001f) return hdrTex.sample(sLin, uv).rgb;
        float rawD = depthTex.sample(sLin, uv);
        float depthHere = linearViewDepth(rawD, pu.blurParams.z, pu.blurParams.w);
        /* (The backdrop out of focus only in staged shots: the host sends the focus negative where it is to stay sharp.) */
        float softBack = pu.blurParams.x < 0.0f ? 0.0f : blurLevel;
        float focus = max(abs(pu.blurParams.x), 3.0f);
        float shutter = pu.blurParams.y;
        float3 smeared = hdrTex.sample(sLin, uv).rgb;
        if (doMotion && shutter > 0.001f) {
            float4 ndc = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, rawD, 1.0f);
            float4 wp = pu.invViewProj * ndc;
            wp /= max(abs(wp.w), 1e-5f) * (wp.w < 0.0f ? -1.0f : 1.0f);
            float4 prevClip = pu.prevViewProj * float4(wp.xyz, 1.0f);
            if (prevClip.w > 0.01f) {
                float2 prevUV = float2(prevClip.x / prevClip.w * 0.5f + 0.5f, 0.5f - prevClip.y / prevClip.w * 0.5f);
                float2 moved = uv - prevUV;
                float focusMask = smoothstep(0.12f, 0.40f, abs(depthHere - focus) / focus);
                float2 streak = moved * shutter * focusMask;
                float slen = length(streak);
                float2 smear = streak * min(1.0f, 0.04f / max(slen, 1e-5f));
                float2 pxVel = smear / max(pu.texelDir.xy, float2(1e-6f));
                if (length(pxVel) > 0.1f) {
                    float off = fract(fract(dot(in.position.xy, float2(0.06711056f, 0.00583715f))) * 52.9829189f);
                    float3 sum = float3(0.0f);
                    for (int i = 0; i < 8; i++) {
                        float2 suv = clamp(uv + smear * ((float(i) + off) * 0.125f - 0.5f), float2(0.001f), float2(0.999f));
                        sum += min(hdrTex.sample(sLin, suv).rgb, float3(2.0f)); /* a glint drawn out is not a white dash */
                    }
                    smeared = sum * 0.125f;
                }
            }
        }
        float4 softPremul = dofTex.sample(sLin, uv);
        float3 soft = softPremul.rgb / max(softPremul.a, 0.001f);
        float away = smoothstep(focus * 2.2f, focus * 9.0f, depthHere)
                   * min(0.95f, softBack * 0.85f)
                   * smoothstep(0.05f, 0.35f, softPremul.a);
        return mix(smeared, soft, away);
    };

    /* (Tone-mapped and encoded to sRGB as the browser's `renderOutput` is, before its smoothing and its grade, which both work on the
     * screen's tones.) */
    auto sampleTM = [&](float2 uv, bool doMotion) -> float3 {
        float3 h = sampleSceneBlurred(uv, doMotion);
        float3 b = bloomTex.sample(sLin, uv).rgb * pu.params0.x;
        return linearToSrgb(applySelectedToneMap((h + b) * exposure, tmMode));
    };

    float3 col = sampleTM(in.uv, true);
    if (fxaaOn) {
        /* FXAA 3.11 luma-contrast edge detection & sub-pixel anti-aliasing */
        float2 px = pu.texelDir.xy;
        float3 rgbNW = sampleTM(in.uv + float2(-px.x, -px.y), false);
        float3 rgbNE = sampleTM(in.uv + float2( px.x, -px.y), false);
        float3 rgbSW = sampleTM(in.uv + float2(-px.x,  px.y), false);
        float3 rgbSE = sampleTM(in.uv + float2( px.x,  px.y), false);
        float lM  = lumaOf(col);
        float lNW = lumaOf(rgbNW), lNE = lumaOf(rgbNE), lSW = lumaOf(rgbSW), lSE = lumaOf(rgbSE);
        float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
        float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
        if (lMax - lMin > max(0.0312f, lMax * 0.125f)) {
            float2 dir = float2(-((lNW + lNE) - (lSW + lSE)),
                                 ((lNW + lSW) - (lNE + lSE)));
            float dirRed = max((lNW + lNE + lSW + lSE) * (0.25f * 0.125f), 1.0f / 128.0f);
            float rcpDirMin = 1.0f / (min(abs(dir.x), abs(dir.y)) + dirRed);
            dir = clamp(dir * rcpDirMin, float2(-8.0f), float2(8.0f)) * px;
            float3 rgbA = 0.5f * (sampleTM(in.uv + dir * (1.0f / 3.0f - 0.5f), false) +
                                  sampleTM(in.uv + dir * (2.0f / 3.0f - 0.5f), false));
            float3 rgbB = rgbA * 0.5f + 0.25f * (sampleTM(in.uv + dir * -0.5f, false) +
                                                 sampleTM(in.uv + dir *  0.5f, false));
            float lB = lumaOf(rgbB);
            col = (lB < lMin || lB > lMax) ? rgbA : rgbB;
        }
    }

    /* Weather-adaptive alpine grade, vignette, and combat hurt crimson edge pulse */
    col = browserGrade(col, in.uv, in.position.xy, pu.params0.z, pu.params0.w);
    float2 centered = in.uv * 2.0f - 1.0f;
    float r2 = dot(centered, centered);
    if (pu.params0.y > 0.01f) {
        float edge = smoothstep(0.30f, 1.35f, r2) * pu.params0.y;
        col = mix(col, float3(0.88f, 0.12f, 0.10f), saturate(edge * 0.65f));
    }
    return float4(col, 1.0f);
}
