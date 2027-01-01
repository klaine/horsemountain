/*
 * Grand Horse Mountain — Direct3D 11 shaders (Windows), shared header.
 *
 * A translation of `native/shaders/terrain.metal` into HLSL (shader model 5.0), kept line for line with
 * it so that a change made to one can be carried to the other. Read `README.md` beside this file for the
 * rules of the translation (matrix order, registers, samplers); the Windows host
 * (`native/platform/windows/hm_windows.c`) binds by those same registers.
 */

#ifndef HM_COMMON_HLSLI
#define HM_COMMON_HLSLI

/* Every matrix here is the transpose of its Metal twin: the C side writes column-major `hm_mat4`s and
 * HLSL reads them row-major, and a matrix built in a shader from vectors takes its rows where Metal takes
 * columns. So Metal's `A * B` is always `mul(B, A)` here, and `M[i]` is the same column in both. */
#pragma pack_matrix(row_major)

/* The heightmaps mark land outside a slice with NaN. FXC assumes no NaNs and drops `isnan` unless told
 * otherwise (/Gis), so it is asked of the bits instead; this works on vectors as on scalars. */
#define isnan(x) ((asuint(x) & 0x7fffffffu) > 0x7f800000u)

/* ---------------- Uniform blocks (byte-for-byte with `hm_platform.h`) ---------------- */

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
    float4 postParams;     // x = bloom_strength, y = hdr_mode (1 = linear HDR out), z = hurt_flash, w = msaa on
    float4 foldAB;         // x = from_k, y = from_c, z = to_k, w = to_c (`slopeInvert.ts`)
    float4 foldWave;       // x = center_x, y = center_z, z = front_radius, w = width
    float4 foldFx;         // x = seam_glow, y = invert_tinge, z = active(0/1), w = pad
    float4 dungeonLights[16]; // xyz = world pos, w = power (>0 warm firelight, <0 cool cyan glow)
    float4 giveA[8];       // trees bent aside (`giveWay`): xyz = foot or where its boughs are pushed, w = reach (<0 boughs, 0 none)
    float4 giveB[8];       // xy = lean (rad) or push (m) along x and z; whole: z = its height; boughs: zw = its foot
};

struct SkierUniforms {
    float4x4 viewProj;
    float4x4 shadowVP;
    float4 posHeading;     // xyz = world pos, w = ski_yaw
    float4 sunDirSpeed;    // xyz = sunDir, w = speed
    float4 poseParams;     // x = lean, y = tuck, z = spin_rad, w = flip_rad
    float4 tintAlpha;      // rgb = tint, w = alpha (1 = solid, 0.48 = ghost)
    float4 groundNAbsorb;  // xyz = 3D snow normal, w = landing absorb crouch
    float4 extraPose;      // x = roll_rad (barrel roll), y = cork_rad (off-axis tilt), z = ragdoll_on, w = pitch_rad
};

struct PostUniforms {
    float4   params0;      // x = bloom_strength, y = hurt_flash, z = night_amt, w = whiteout_amt
    float4   texelDir;     // x = blur_dx (or inv_w), y = blur_dy (or inv_h), z = threshold, w = exposure
    float4   params1;      // x = tonemap (0=ACES,1=AgX,2=Neutral), y = fxaa_on (0/1), z = taa_blend, w = blur_level (0..2)
    float4   blurParams;   // x = focus_dist, y = shutter, z = proj_near, w = proj_far
    float4x4 invViewProj;  // unjittered inverse view-projection for camera motion-blur reprojection
    float4x4 prevViewProj; // previous frame unjittered view-projection
};

/* Metal passes these by `[[buffer(n)]]` beside each draw; here each kind has a register of its own. */
cbuffer FrameCB : register(b0) { FrameUniforms u;  };   /* Metal: `constant FrameUniforms &u [[buffer(1)]]` */
cbuffer SkierCB : register(b1) { SkierUniforms su; };   /* Metal: `constant SkierUniforms &su [[buffer(1)]]` */
cbuffer PostCB  : register(b2) { PostUniforms pu;  };   /* Metal: `constant PostUniforms &pu [[buffer(0)]]` */
cbuffer BonesCB : register(b3) { float4x4 bones[32]; }; /* Metal: `constant float4x4 *bones [[buffer(2)]]` */
cbuffer BakeCB  : register(b4) { uint bakeKind; uint3 _bakePad; }; /* Metal: `setBytes:&kind atIndex:0` (kernels) */
/* Metal binds an instance buffer at an offset; D3D11's SV_InstanceID does not count StartInstanceLocation,
 * so the host says where each draw's instances begin and every instance read adds it. */
cbuffer DrawCB  : register(b5) { uint instBase; uint3 _drawPad; };

/* ---------------- Instance records (byte-for-byte with the C structs) ---------------- */

struct DynPropInstance {
    float x, y, z;
    float sx, sy, sz;
    float yaw, pitch;
    float r, g, b, emissive;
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

/* Metal: `const device T *name [[buffer(2)]]`, read as `name[instBase + iid]`. */
StructuredBuffer<CDLODPatch>      patches  : register(t16);
StructuredBuffer<TreeInstance>    trees    : register(t17);
StructuredBuffer<BoulderInstance> boulders : register(t18);
StructuredBuffer<PoleInstance>    poles    : register(t19);
StructuredBuffer<FoeInstance>     foes     : register(t20);
StructuredBuffer<DynPropInstance> props    : register(t21);
StructuredBuffer<OrbInstance>     orbs     : register(t22);
StructuredBuffer<GPUParticle>     parts    : register(t23);

/* ---------------- Vertex layouts (Metal `[[attribute(n)]]` is `ATTRn`) ---------------- */

struct PatchVertex {
    float2 gridPos : ATTR0;
};

struct MeshVertex {
    float3 pos      : ATTR0;
    float3 norm     : ATTR1;
    float3 color    : ATTR2;
    float  emissive : ATTR3;
};

struct SkinVertex {
    float3 pos      : ATTR0;
    float3 norm     : ATTR1;
    float3 color    : ATTR2;
    float  emissive : ATTR3;
    float2 joints   : ATTR4;
    float2 weights  : ATTR5;
};

struct FoliageVertex {
    float3 pos   : ATTR0;
    float3 norm  : ATTR1;
    float3 color : ATTR2;
    float2 uv    : ATTR3;
    float  snow  : ATTR4;
};

struct TrackVertex {
    float3 pos    : ATTR0;
    float3 norm   : ATTR1;
    float4 params : ATTR2; // x = age, y = side, z = skid, w = deep
    float2 across : ATTR3;
};

struct IceVertex {
    float3 pos        : ATTR0;
    float2 shoreRink  : ATTR1; // x = shore radial 0..1, y = rink normalized radius
};

/* ---------------- Textures (Metal `[[texture(n)]]` is `tn`; several names may share one register) ---------------- */

Texture2D<float>  snowTex   : register(t0);
Texture2D<float>  nearTex   : register(t1);
Texture2D<float>  farTex    : register(t2);
Texture2D<float4> pisteTex  : register(t3);
Texture2D<float>  ridgeNear : register(t4);
Texture2D<float>  ridgeFar  : register(t5);
Texture2D<float>  coverTex  : register(t6);
Texture2D<float>  shadowMap : register(t7);   /* Metal `depth2d<float>` */
Texture2D<float4> cragMap      : register(t8);
Texture2D<float4> barkMap      : register(t8);
Texture2D<float4> coniferAtlas : register(t8);
Texture2D<float4> cragNorm     : register(t9);
Texture2D<float4> barkNorm     : register(t9);
Texture2D<float4> turfMap      : register(t10);

/* ---------------- Samplers (Metal's `constexpr sampler`s, made by the host) ---------------- */

SamplerState sLin        : register(s0); /* filter::linear, address::clamp_to_edge (no mips) */
SamplerState sWrap       : register(s1); /* linear, mip linear, address::repeat */
SamplerState sWrapAniso  : register(s2); /* linear, mip linear, repeat, max_anisotropy(4) */
SamplerState sClampMip   : register(s3); /* linear, mip linear, clamp_to_edge */
SamplerState sClampAniso : register(s4); /* linear, mip linear, clamp_to_edge, max_anisotropy(4) */
SamplerComparisonState sCmp : register(s5); /* linear, compare_func::less_equal, clamp_to_edge */

/* ---------------- Exact Noise & Analytic Gradient Helpers (`siteMaterial.ts`) ---------------- */

/* (The browser's, `farHash` in `siteMaterial.ts`: by a sine, as it had been, no gully, ledge or drift lay as it does there, and past
 * some thousands of metres from the world's origin the sine of so great a number came out in rows.) */
static float farHash(float2 p) {
    float3 q = frac(float3(p.x, p.y, p.x) * 0.1031f);
    q += dot(q, q.yzx + 33.33f);
    return frac((q.x + q.y) * q.z);
}

static float hash31(float3 p, float3 k, float s) {
    return frac(sin(dot(p, k)) * s);
}

static float farNoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 uu = f * f * (3.0f - 2.0f * f);
    float a = farHash(i);
    float b = farHash(i + float2(1.0f, 0.0f));
    float c = farHash(i + float2(0.0f, 1.0f));
    float d = farHash(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, uu.x), lerp(c, d, uu.x), uu.y);
}

/* Value + analytic derivative (d/dx, d/dy) — matches `farNoiseBoth` in `siteMaterial.ts`. */
static float3 farNoiseBoth(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 uu = f * f * (3.0f - 2.0f * f);
    float2 du = 6.0f * f * (1.0f - f);
    float a = farHash(i);
    float b = farHash(i + float2(1.0f, 0.0f));
    float c = farHash(i + float2(0.0f, 1.0f));
    float d = farHash(i + float2(1.0f, 1.0f));
    float v = lerp(lerp(a, b, uu.x), lerp(c, d, uu.x), uu.y);
    float dx = du.x * lerp(b - a, d - c, uu.y);
    float dy = du.y * lerp(c - a, d - b, uu.x);
    return float3(v, dx, dy);
}

static float2 farNoiseSlope(float2 p) {
    return farNoiseBoth(p).yz;
}

static float fbm3(float2 p) {
    float s = 0.0f, a = 0.5f;
    float2x2 rot = float2x2(0.8f, 0.6f, -0.6f, 0.8f);
    [unroll] for (int i = 0; i < 3; i++) {
        s += a * farNoise(p);
        p = mul(p, rot) * 2.03f + float2(17.1f, 31.7f);
        a *= 0.5f;
    }
    return s;
}

static float fbm4(float2 p) {
    float s = 0.0f, a = 0.5f;
    float2x2 rot = float2x2(0.8f, 0.6f, -0.6f, 0.8f);
    [unroll] for (int i = 0; i < 4; i++) {
        s += a * farNoise(p);
        p = mul(p, rot) * 2.02f + float2(11.3f, 29.7f);
        a *= 0.5f;
    }
    return s;
}

/* Ridge/gully line with analytic gradient (`lineBoth` in `siteMaterial.ts`). */
static float3 lineBoth(float2 q) {
    float3 nb = farNoiseBoth(q);
    float t = nb.x * 2.0f - 1.0f;
    float r = sqrt(t * t + 0.0484f);
    float v = 1.0f - r + 0.22f;
    float dvdt = -t / r;
    float2 g = nb.yz * (4.0f * v * dvdt);
    return float3(v * v, g.x, g.y);
}

/* `faceForm(sx, y)`: 20 m gullies & 7.3 m ribs running down steep alpine rock faces. */
static float faceForm(float sx, float y) {
    float wv = farNoise(float2(sx / 37.0f, y / 61.0f) + 5.3f);
    float t1 = farNoise(float2(sx / 19.0f + wv * 1.6f, y / 48.0f) + 1.7f) * 2.0f - 1.0f;
    float v1 = 1.0f - sqrt(t1 * t1 + 0.0484f) + 0.22f;
    float t2 = farNoise(float2(sx / 7.3f + wv * 2.4f, y / 17.0f) + 8.2f) * 2.0f - 1.0f;
    float v2 = 1.0f - sqrt(t2 * t2 + 0.0484f) + 0.22f;
    return v1 * v1 * 0.8f + v2 * v2 * 0.5f;
}

/* Faceted Voronoi rock slabs (`facetsBoth` in `siteMaterial.ts`): returns (height, gradX, gradY, grooveDist). */
static float4 facetsBoth(float2 q, float tilt) {
    float2 i = floor(q);
    float2 f = frac(q);
    float best = -9.0f, next = -9.0f;
    float2 grad = (float2)0.0f;
    [unroll] for (int yy = -1; yy <= 1; yy++) {
        [unroll] for (int xx = -1; xx <= 1; xx++) {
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
static float4 farCrowns(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float best = 9.0f, id = 0.0f;
    float2 to = (float2)0.0f;
    [unroll] for (int yy = -1; yy <= 1; yy++) {
        [unroll] for (int xx = -1; xx <= 1; xx++) {
            float2 g = float2(float(xx), float(yy));
            float h = farHash(i + g);
            float2 o = g + 0.1f + float2(h, frac(h * 57.31f)) * 0.8f - f;
            float d = dot(o, o) / (frac(h * 13.7f) * 0.22f + 0.3f);
            if (d < best) { best = d; to = o; id = h; }
        }
    }
    float h = max(0.0f, 1.0f - best);
    return float4(h, to * step(0.001f, h) * 2.4f, id);
}

/* Drifting cloud shadow transmittance on the terrain. */
static float sampleCloudLit(float2 worldXZ, float timeSec, float weatherOn) {
    if (weatherOn < 0.5f) return 1.0f;
    float2 uv = worldXZ * 0.00055f + float2(timeSec * 0.0065f, timeSec * 0.0032f);
    float c = fbm3(uv);
    float shade = smoothstep(0.46f, 0.72f, c);
    return 1.0f - shade * 0.34f;
}

/* three.js's own `ACESFilmicToneMapping` (`ToneMappingFunctions` in `three/tsl`), as the browser draws the scene: Hill's fit of ACES's
 * RRT and ODT between its input and output matrices, the exposure divided by 0.6 first. (Narkowicz's shorter fit had stood here,
 * which leaves out the matrices: its midtones darker and its colours richer than the browser's.) */
static float3 rrtAndOdtFit(float3 v) {
    float3 a = v * (v + 0.0245786f) - 0.000090537f;
    float3 b = v * (0.983729f * v + 0.4329510f) + 0.238081f;
    return a / b;
}

static float3 acesFilm(float3 x) {
    const float3x3 inMat  = float3x3(float3(0.59719f, 0.07600f, 0.02840f),
                                     float3(0.35458f, 0.90834f, 0.13383f),
                                     float3(0.04823f, 0.01566f, 0.83777f));
    const float3x3 outMat = float3x3(float3( 1.60475f, -0.10208f, -0.00327f),
                                     float3(-0.53108f,  1.10813f, -0.07276f),
                                     float3(-0.07367f, -0.00605f,  1.07602f));
    return saturate(mul(rrtAndOdtFit(mul(x / 0.6f, inMat)), outMat));
}

/* Linear light to the screen's sRGB, as the browser's renderer writes it (`outputColorSpace = SRGBColorSpace`). The drawable is plain
 * BGRA8 (and the swap chain on Windows), which the display reads as sRGB: written as it was, linear, every tone between black and white
 * came out darker and richer than the browser's, the sky a deep blue and snow in shade ink-blue. */
static float3 linearToSrgb(float3 c) {
    c = saturate(c);
    return (c <= (float3)0.0031308f) ? c * 12.92f : 1.055f * pow(c, (float3)(1.0f / 2.4f)) - 0.055f;
}

static float3 srgbToLinear(float3 c) {
    c = max(c, (float3)0.0f);
    return (c <= (float3)0.04045f) ? c / 12.92f : pow((c + 0.055f) / 1.055f, (float3)2.4f);
}

static float3 maybeToneMap(float3 c, FrameUniforms fu) {
    /* (Drawn straight to the screen, with no post chain after it (the iPhone's), tone-mapped and encoded here, at the browser's exposure.) */
    return (fu.postParams.y > 0.5f) ? max(c, (float3)0.0f) : linearToSrgb(acesFilm(max(c, (float3)0.0f) * 1.02f));
}

static const float2 HM_POISSON16[16] = {
    float2(-0.94201624f, -0.39906216f), float2( 0.94558609f, -0.76890725f),
    float2(-0.09418410f, -0.92938870f), float2( 0.34495938f,  0.29387760f),
    float2(-0.91588581f,  0.45771432f), float2(-0.81544232f, -0.87912464f),
    float2(-0.38277543f,  0.27676845f), float2( 0.97484398f,  0.75648379f),
    float2( 0.44323325f, -0.97511554f), float2( 0.53742981f, -0.47373420f),
    float2(-0.26496911f, -0.41893023f), float2( 0.79197514f,  0.19090188f),
    float2(-0.24188840f,  0.99706507f), float2(-0.81409955f,  0.91437590f),
    float2( 0.19984126f,  0.78641367f), float2( 0.14383161f, -0.14100790f)
};

/* Directional Sun Shadow Map: 3x3 PCF (Standard) or 16-tap rotated Poisson disk PCF (Ultra+). */
static float sampleSunShadow(Texture2D<float> smap,
                             float4x4 shadowVP,
                             float3 worldPos,
                             float3 worldNormal,
                             float3 sunDir,
                             float shadowsOn,
                             bool ultra) {
    if (shadowsOn < 0.5f) return 1.0f;
    float3 biased = worldPos + worldNormal * 0.26f + sunDir * 0.16f;
    float4 sc = mul(float4(biased, 1.0f), shadowVP);
    float3 ndc = sc.xyz / max(sc.w, 1e-5f);
    float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
    if (uv.x <= 0.02f || uv.x >= 0.98f || uv.y <= 0.02f || uv.y >= 0.98f || ndc.z <= 0.0f || ndc.z >= 1.0f) {
        return 1.0f;
    }

    float2 texel = (float2)(1.0f / 2048.0f);
    float pcf = 1.0f;

    if (ultra) {
        float ang = farHash(floor(worldPos.xz * 4.0f)) * 6.2831853f;
        float ca = cos(ang), sa = sin(ang);
        float2x2 rot = float2x2(ca, sa, -sa, ca);
        float acc = 0.0f;
        [unroll] for (int i = 0; i < 16; i++) {
            float2 off = mul(HM_POISSON16[i], rot) * texel * 1.9f;
            acc += smap.SampleCmpLevelZero(sCmp, uv + off, ndc.z - 0.00055f);
        }
        pcf = acc * (1.0f / 16.0f);
    } else {
        float acc = 0.0f;
        [unroll] for (int dy = -1; dy <= 1; dy++) {
            [unroll] for (int dx = -1; dx <= 1; dx++) {
                acc += smap.SampleCmpLevelZero(sCmp, uv + float2(dx, dy) * texel, ndc.z - 0.0006f);
            }
        }
        pcf = acc * (1.0f / 9.0f);
    }

    float edge = min(min(uv.x, 1.0f - uv.x), min(uv.y, 1.0f - uv.y));
    return lerp(1.0f, pcf, smoothstep(0.02f, 0.10f, edge));
}

/* ---------------- NaN-Safe Heightmap & Mask Sampling ---------------- */

/* Metal's `tex.read(uint2(x, y))`. */
#define HM_READ(tex, xy) ((tex).Load(int3(int2(xy), 0)))

static bool sampleGridBilinear(Texture2D<float> tex,
                               float4 meta, float4 sz,
                               float2 xz, inout float outH) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 0.0f || fz < 0.0f || fx > sz.x - 1.001f || fz > sz.y - 1.001f) return false;
    uint ix = min(uint(fx), uint(sz.x) - 2u);
    uint iz = min(uint(fz), uint(sz.y) - 2u);
    float tx = fx - float(ix);
    float tz = fz - float(iz);
    float h00 = HM_READ(tex, uint2(ix,      iz     ));
    float h10 = HM_READ(tex, uint2(ix + 1u, iz     ));
    float h01 = HM_READ(tex, uint2(ix,      iz + 1u));
    float h11 = HM_READ(tex, uint2(ix + 1u, iz + 1u));
    if (isnan(h00) || isnan(h10) || isnan(h01) || isnan(h11)) return false;
    outH = lerp(lerp(h00, h10, tx), lerp(h01, h11, tx), tz);
    return true;
}

static float catmullRom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t, t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

static bool sampleGridBicubic(Texture2D<float> tex,
                              float4 meta, float4 sz,
                              float2 xz, inout float outH) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 1.0f || fz < 1.0f || fx > sz.x - 2.001f || fz > sz.y - 2.001f) {
        return sampleGridBilinear(tex, meta, sz, xz, outH);
    }
    int ix = int(floor(fx)), iz = int(floor(fz));
    float tx = fx - float(ix), tz = fz - float(iz);
    float rows[4];
    bool bad = false;
    [unroll] for (int j = 0; j < 4; j++) {
        uint rz = uint(iz - 1 + j);
        float c0 = HM_READ(tex, uint2(uint(ix - 1), rz));
        float c1 = HM_READ(tex, uint2(uint(ix),     rz));
        float c2 = HM_READ(tex, uint2(uint(ix + 1), rz));
        float c3 = HM_READ(tex, uint2(uint(ix + 2), rz));
        if (isnan(c0) || isnan(c1) || isnan(c2) || isnan(c3)) bad = true;
        rows[j] = catmullRom(c0, c1, c2, c3, tx);
    }
    if (bad) {
        return sampleGridBilinear(tex, meta, sz, xz, outH);
    }
    outH = catmullRom(rows[0], rows[1], rows[2], rows[3], tz);
    return true;
}

static float sampleMaskR8(Texture2D<float> tex,
                          float4 meta, float4 sz, float2 xz, float fallback) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 0.0f || fz < 0.0f || fx > sz.x - 1.001f || fz > sz.y - 1.001f) return fallback;
    uint ix = min(uint(fx), uint(sz.x) - 2u);
    uint iz = min(uint(fz), uint(sz.y) - 2u);
    float tx = fx - float(ix), tz = fz - float(iz);
    float m00 = HM_READ(tex, uint2(ix, iz));
    float m10 = HM_READ(tex, uint2(ix + 1u, iz));
    float m01 = HM_READ(tex, uint2(ix, iz + 1u));
    float m11 = HM_READ(tex, uint2(ix + 1u, iz + 1u));
    return lerp(lerp(m00, m10, tx), lerp(m01, m11, tx), tz);
}

static float4 samplePisteRGBA(Texture2D<float4> tex,
                              float4 meta, float4 sz, float2 xz) {
    float fx = (xz.x - meta.x) * meta.z;
    float fz = (xz.y - meta.y) * meta.z;
    if (fx < 0.0f || fz < 0.0f || fx > sz.x - 1.001f || fz > sz.y - 1.001f) {
        return float4(0.0f, 0.5f, 1.0f, 0.0f);
    }
    uint ix = min(uint(fx), uint(sz.x) - 2u);
    uint iz = min(uint(fz), uint(sz.y) - 2u);
    float tx = fx - float(ix), tz = fz - float(iz);
    float4 c00 = HM_READ(tex, uint2(ix, iz));
    float4 c10 = HM_READ(tex, uint2(ix + 1u, iz));
    float4 c01 = HM_READ(tex, uint2(ix, iz + 1u));
    float4 c11 = HM_READ(tex, uint2(ix + 1u, iz + 1u));
    return lerp(lerp(c00, c10, tx), lerp(c01, c11, tx), tz);
}

static float sampleHeight3Tier(Texture2D<float> sTex,
                               Texture2D<float> nTex,
                               Texture2D<float> fTex,
                               FrameUniforms fu,
                               float2 xz,
                               bool useBicubic,
                               inout float tierOut) {
    float h = 0.0f;
    /* An if, not Metal's `?:`: FXC evaluates both arms of `?:`, side effects and all, and the bilinear's
     * write to `h` would then always win over the bicubic's. */
    bool ok;
    if (useBicubic) ok = sampleGridBicubic(sTex, fu.snowMeta, fu.snowSize, xz, h);
    else            ok = sampleGridBilinear(sTex, fu.snowMeta, fu.snowSize, xz, h);
    if (ok) {
        tierOut = 0.0f;
        return h;
    }
    if (sampleGridBilinear(nTex, fu.nearMeta, fu.nearSize, xz, h)) {
        tierOut = 1.0f;
        return h;
    }
    if (sampleGridBilinear(fTex, fu.farMeta, fu.farSize, xz, h)) {
        tierOut = 2.0f;
        return h;
    }
    float2 clamped = clamp(xz, fu.farMeta.xy, fu.farMeta.xy + (fu.farSize.xy - 2.0f) / fu.farMeta.z);
    sampleGridBilinear(fTex, fu.farMeta, fu.farSize, clamped, h);
    tierOut = 2.0f;
    return h;
}

static float sampleRidgeLit(Texture2D<float> rNear,
                            Texture2D<float> rFar,
                            FrameUniforms fu,
                            float2 xz) {
    if (fu.fxFlags.x < 0.5f) return 1.0f;
    float fx = (xz.x - fu.nearMeta.x) * fu.nearMeta.z;
    float fz = (xz.y - fu.nearMeta.y) * fu.nearMeta.z;
    if (fx >= 2.0f && fz >= 2.0f && fx <= fu.nearSize.x - 3.0f && fz <= fu.nearSize.y - 3.0f) {
        return sampleMaskR8(rNear, fu.nearMeta, fu.nearSize, xz, 1.0f);
    }
    return sampleMaskR8(rFar, fu.farMeta, fu.farSize, xz, 1.0f);
}

/* How low the sun stands (`lowSun` in `game/slopeSky.ts`): 0 by day, 1 at evening. */
static float lowSunOf(float3 sunDir) { return 1.0f - smoothstep(0.33f, 0.46f, sunDir.y); }

/* `skyAt(dir, disc)` in `game/slope.ts`: `clearSky` in `game/slopeSky.ts` (what the air along the way looked scatters), or the weather's grey. */
static float3 browserSkyAt(float3 dir, float3 sunDir, float overAmt, float nightAmt, bool disc) {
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
    clearSky *= lerp((float3)1.0f, lerp(float3(0.80f, 0.84f, 0.94f), float3(1.42f, 0.92f, 0.56f), lowNear), lowSunOf(sunDir));
    float3 greySky  = lerp(float3(0.50f, 0.53f, 0.58f), float3(0.58f, 0.61f, 0.65f), pow(1.0f - h, 3.0f));
    float3 col = lerp(clearSky, greySky, overAmt) * lerp(1.0f, 0.04f, nightAmt)
               + float3(0.003f, 0.006f, 0.016f) * nightAmt;
    if (disc) {
        float open = 1.0f - overAmt;
        open = open * open * open * open;
        col += float3(1.0f, 0.93f, 0.80f) * (smoothstep(0.99988f, 0.99995f, toSun) * 30.0f + pow(toSun, 900.0f) * 1.6f)
             * open * lerp(1.0f, 0.30f, nightAmt);
    }
    return col;
}

/* The haze (`scene.fogNode` in `game/slope.ts`): the land's own (`land.fog`, sent as fogNear and fogFar: 3000 to 11000 m) or the
 * weather's, the nearer of the two as `stepWeather` takes them (`WEATHER`: falling snow 30 to 1300 m, a whiteout 2 to 85 m), eased in
 * as three's `rangeFogFactor` is; and with it the haze lying in the low ground (`lowHaze`), thickest near the sea. Both by the depth
 * along the view, `positionView.z` there: the w of a perspective projection, here. */
static float3 applyAlpineFog(float3 lit, float3 worldPos, FrameUniforms fu) {
    float3 sunDir = normalize(fu.sunDirMicro.xyz);
    float nightAmt = fu.wxParams.x;
    float3 viewVec = worldPos - fu.camPosTime.xyz;
    float depth = max(mul(float4(worldPos, 1.0f), fu.viewProj).w, 0.0f);
    float3 level = normalize(float3(viewVec.x, 0.0f, viewVec.z) + float3(1e-4f, 0.0f, 0.0f));

    float over  = smoothstep(0.0f, 0.45f, fu.wxParams.y);
    float white = smoothstep(0.45f, 1.00f, fu.wxParams.y);
    float fn = min(fu.flags.y, lerp(lerp(1e6f, 30.0f, over), 2.0f, white));
    float ff = min(fu.flags.z, lerp(lerp(1e6f, 1300.0f, over), 85.0f, white));
    float distFog = smoothstep(fn, max(ff, fn + 1.0f), depth);
    /* (Measured from the sea, `max(positionWorld.y, 0)`, not from the valley's floor: from there it had been some five times as thick.) */
    float lowHaze = 1.0f - exp(-(depth / 5000.0f) * exp(-max(worldPos.y, 0.0f) / 140.0f));
    /* And the air between (`airThrough` in `game/slopeSky.ts`), which takes the blue out of its light first: each range bluer than the last. */
    float3 through = exp(float3(0.42e-4f, 0.72e-4f, 1.25e-4f) * -depth) * ((1.0f - distFog) * (1.0f - lowHaze));

    float3 fogColor = browserSkyAt(normalize(float3(level.x, 0.03f, level.z)), sunDir, max(over * 0.9f, white), nightAmt, false);
    return lerp(fogColor, lit, saturate(through));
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

static BrowserLight browserLightOf(FrameUniforms fu) {
    const float INV_PI = 0.318309886f;
    const float SUN_POWER = 4.6f;   /* `SUN_POWER` in `game/slope.ts` */
    float night = fu.wxParams.x;
    float over  = smoothstep(0.0f, 0.45f, fu.wxParams.y);
    float white = smoothstep(0.45f, 1.00f, fu.wxParams.y);
    float low   = lowSunOf(normalize(fu.sunDirMicro.xyz)) * (1.0f - night);   /* evening (`WEATHER.evening`) */
    float wSun  = lerp(lerp(lerp(1.0f + 0.05f * low, 0.16f, over), 0.05f, white), 0.075f, night);
    float wSky  = lerp(lerp(lerp(1.0f - 0.2f * low, 1.60f, over), 1.70f, white), 0.11f, night);
    float overB = max(over * 0.9f, white);
    float3 sunCol = lerp(lerp(float3(1.0f, 0.871f, 0.723f), float3(1.0f, 0.72f, 0.46f), low), float3(0.62f, 0.74f, 1.0f), night);
    float sunUp = max(normalize(fu.sunDirMicro.xyz).y, 0.0f);
    BrowserLight b;
    b.sun = sunCol * (SUN_POWER * wSun * INV_PI);
    b.land = lerp(float3(0.47f, 0.61f, 0.92f), float3(1.05f, 1.08f, 1.15f), overB) * ((1.0f - 0.72f * night) * (1.0f - 0.12f * low) * INV_PI);
    b.bounce = (float3(0.47f, 0.61f, 0.92f) * wSky + sunCol * (SUN_POWER * wSun * sunUp)) * (0.8f * 0.35f * INV_PI);
    b.hemiSky = lerp(float3(0.539f, 0.672f, 1.0f), float3(0.9f, 0.92f, 0.96f), overB) * (wSky * INV_PI);
    /* Weather-aware underside snow bounce and analytic sky IBL: cool under overcast clouds, deep indigo moonlight at night. */
    float3 groundCol = lerp(lerp(float3(1.8f, 1.629f, 1.452f), float3(1.58f, 1.64f, 1.73f), overB), float3(0.24f, 0.32f, 0.48f), night);
    b.hemiGround = groundCol * (wSky * INV_PI);
    float env = 0.55f * min(1.15f, wSky);
    float3 envUpCol = lerp(lerp(lerp(float3(0.176f, 0.351f, 0.734f), float3(0.135f, 0.29f, 0.69f), low), float3(0.68f, 0.72f, 0.79f), overB), float3(0.04f, 0.06f, 0.14f), night);
    float3 envDnCol = lerp(lerp(lerp(float3(0.80f, 0.85f, 0.92f), float3(0.59f, 0.53f, 0.55f), low), float3(0.62f, 0.65f, 0.72f), overB), float3(0.06f, 0.08f, 0.13f), night);
    b.envUp = envUpCol * env;
    b.envDown = envDnCol * env;
    return b;
}

/* The sky's and the snow's light on the land's own snow and rock, facing `ny` up (`irradianceOf` and `bounceOf` in `siteMaterial.ts`). */
static float3 landSkyLight(BrowserLight b, float ny) {
    return b.land * (0.55f + 0.45f * ny) + b.bounce * saturate(0.5f - 0.5f * ny);
}

/* The HemisphereLight's and the sky's picture's light on anything else (the riders, the trees, the props), facing `ny` up. */
static float3 actorSkyLight(BrowserLight b, float ny) {
    float k = saturate(ny * 0.5f + 0.5f);
    return lerp(b.hemiGround, b.hemiSky, k) + lerp(b.envDown, b.envUp, k);
}

/* Warm dynamic headlamp / dungeon torch light */
static float3 evalTorchLight(float3 worldPos, float3 N, FrameUniforms fu) {
    if (fu.wxParams.z < 0.05f) return (float3)0.0f;
    float3 d = fu.torchPos.xyz - worldPos;
    float dist = length(d);
    float rad = max(fu.torchPos.w, 12.0f);
    float att = saturate(1.0f - dist / rad);
    att = att * att;
    float ndl = max(dot(N, d / max(dist, 1e-4f)), 0.18f);
    float flicker = 0.94f + 0.06f * sin(fu.camPosTime.w * 13.0f + worldPos.x * 0.4f);
    return float3(1.85f, 1.32f, 0.72f) * (att * ndl * fu.wxParams.z * flicker);
}

/* ---------------- Snow Glints (`snowGlints` in `siteMaterial.ts`) ---------------- */

/* A grain's cell, told apart from its neighbours by numbers no larger than five hundred: the sine of one some hundreds of thousands
 * large, as they are so far from the world's origin, comes out nearly alike along whole rows, and the grains lay in lines. */
static float3 glintCell(float3 p) { float3 c = floor(p); return c - 512.0f * floor(c / 512.0f); }
/* How much of the sun a grain flashes with, so much of it reaching the ground: none in the edges of a shadow, where a little does, and
 * so bright a thing showed as on open snow. */
static float glintSun(float sunVis) { return sunVis * smoothstep(0.45f, 0.9f, sunVis); }
/* The sun off a grain, within some three degrees (`glintFlash` in `siteMaterial.ts`). (Within twice that, as it had been, four times
 * as many flashed at once, and the snow was peppered with white specks. Half as bright as there: here nothing smooths them after.) */
static float glintFlash(float3 facet, float3 L, float3 H, float amount) {
    return min(pow(max(dot(facet, H), 0.0f), 400.0f) * max(dot(facet, L), 0.0f) * amount * 26.0f, 17.0f) / 3.14159265f;
}

static float3 computeSnowGlint(float3 worldPos, float3 N, float3 L, float3 V, float dist, float share, bool ultra) {
    if (share < 0.01f || dist > 28.0f) return (float3)0.0f;
    float3 P = worldPos * 48.0f;
    float3 cell = glintCell(P);
    float spot = 1.0f - smoothstep(0.13f, 0.34f, length(frac(P) - 0.5f));
    float amount = step(1.0f - share, hash31(cell, float3(12.9898f, 78.233f, 37.719f), 43758.5453f))
                 * spot * (1.0f - smoothstep(7.0f, 17.0f, dist));
    float3 lean = float3(hash31(cell, float3(39.3468f, 11.135f, 83.155f), 24634.6345f) - 0.5f,
                         0.0f,
                         hash31(cell, float3(73.156f, 52.235f, 9.151f), 43758.5453f) - 0.5f) * 4.2f;
    float3 facet = normalize(N + lean);
    float3 H = normalize(L + V);
    float h1 = hash31(cell, float3(91.7f, 23.4f, 61.9f), 19283.7f) * 6.2831853f;
    float3 prism1 = lerp((float3)1.0f, 1.0f + 0.26f * cos(h1 + float3(0.0f, 2.094395f, 4.18879f)), 0.55f);
    float3 flash = prism1 * glintFlash(facet, L, H, amount);

    /* Ultra+ adds a second finer 48-cell diamond ice crystal shimmer right near the skis */
    if (ultra && dist < 14.0f) {
        float3 P2 = worldPos * 48.0f + 13.7f;
        float3 c2 = glintCell(P2);
        float sp2 = 1.0f - smoothstep(0.10f, 0.30f, length(frac(P2) - 0.5f));
        float am2 = step(1.0f - share * 0.3f, hash31(c2, float3(19.19f, 91.37f, 47.11f), 29183.123f))
                  * sp2 * (1.0f - smoothstep(5.0f, 14.0f, dist));
        float3 ln2 = float3(hash31(c2, float3(51.2f, 17.8f, 73.1f), 19283.4f) - 0.5f, 0.0f,
                            hash31(c2, float3(83.4f, 29.1f, 41.7f), 31721.9f) - 0.5f) * 4.5f;
        float h2 = hash31(c2, float3(67.3f, 31.9f, 17.4f), 27193.5f) * 6.2831853f;
        float3 prism2 = lerp((float3)1.0f, 1.0f + 0.26f * cos(h2 + float3(0.0f, 2.094395f, 4.18879f)), 0.55f);
        flash += prism2 * glintFlash(normalize(N + ln2), L, H, am2);
    }
    return flash;
}

/* ---------------- Shared stage outputs ---------------- */

/* Several vertex functions in different files feed `prop_fragment`, so its input lives here. */
struct PropOut {
    float4 position    : SV_Position;
    float3 worldPos    : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 color       : TEXCOORD2;
    float  emissive    : TEXCOORD3;
    float  ridgeLit    : TEXCOORD4;
    float2 localXZ     : TEXCOORD5;
};

#endif /* HM_COMMON_HLSLI */
