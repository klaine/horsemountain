#include "hm_common.hlsli"

/*
 * Grand Horse Mountain — Direct3D 11 shaders (Windows): the procedural texture bakes.
 *
 * A translation of `native/shaders/bake_textures.metal` into HLSL compute shaders (cs_5_0), kept function for
 * function with it. Read `README.md` beside this file for the rules of the translation. Metal's
 * `dispatchThreads` ran exactly one thread a texel; the host here dispatches ceil(w / 16) x ceil(h / 16)
 * groups of 16 x 16, so each kernel keeps its guard against the threads past the texture's edge.
 */

/*
 * Grand Horse Mountain — GPU Procedural Texture Bakers (Metal Compute)
 *
 * Exact port of `crag` and `turf` procedural texture synthesis from `src/render/textures.ts`,
 * executed once at startup on Apple Silicon in ~2 ms (1024x1024 crag + normal map + mipmaps).
 */

/* The kernels' textures, by their Metal names. Metal's `texture(n)` that a kernel writes is the UAV `un`,
 * one it only reads the SRV `tn`; several names share a register, one name to a kernel. A UAV's type says
 * its format: `float` for R32Float, `unorm float` for R8Unorm, `unorm float4` for RGBA8Unorm. */
RWTexture2D<float>        outH     : register(u0); /* R32Float scratch height: crag 1024², bark 512² */
RWTexture2D<unorm float>  outTurf  : register(u0); /* R8Unorm turf, 512² */
RWTexture2D<unorm float4> outAtlas : register(u0); /* RGBA8Unorm conifer atlas, 1024² */
Texture2D<float>          inH      : register(t0); /* the scratch height, written by the pass before */
RWTexture2D<unorm float4> outMap   : register(u1); /* RGBA8Unorm albedo + height (crag) or roughness (bark) */
RWTexture2D<unorm float4> outNorm  : register(u2); /* RGBA8Unorm normal map */

static float hash21(float2 p) {
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

static float2 hash22(float2 p) {
    float3 p3 = frac(float3(p.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
    p3 += dot(p3, p3.yzx + 33.33f);
    return frac((p3.xx + p3.yz) * p3.zy);
}

static float2 mod2(float2 x, float2 y) {
    return x - y * floor(x / y);
}

static float vnoiseTile(float2 x, float2 per) {
    float2 i = floor(x);
    float2 f = frac(x);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = hash21(mod2(i, per));
    float b = hash21(mod2(i + float2(1.0f, 0.0f), per));
    float c = hash21(mod2(i + float2(0.0f, 1.0f), per));
    float d = hash21(mod2(i + float2(1.0f, 1.0f), per));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

static float fbmTile(float2 uv, float2 per, int octaves, float gain) {
    float s = 0.0f;
    float a = 0.5f;
    float norm = 0.0f;
    float2 p = uv * per;
    float2 curPer = per;
    for (int i = 0; i < octaves; i++) {
        s += a * (vnoiseTile(p, curPer) * 2.0f - 1.0f);
        norm += a;
        p *= 2.0f;
        curPer *= 2.0f;
        a *= gain;
    }
    return s / max(norm, 1e-4f);
}

static float3 worleyIdTile(float2 x, float2 per) {
    float2 i = floor(x);
    float2 f = frac(x);
    float best = 9.0f;
    float next = 9.0f;
    float id = 0.0f;
    for (int yy = -1; yy <= 1; yy++) {
        for (int xx = -1; xx <= 1; xx++) {
            float2 g = float2(float(xx), float(yy));
            float2 c = mod2(i + g, per);
            float2 d = f - g - hash22(c);
            float l = dot(d, d);
            if (l < best) {
                next = best;
                best = l;
                id = hash21(c + 13.7f);
            } else if (l < next) {
                next = l;
            }
        }
    }
    return float3(sqrt(best), sqrt(next) - sqrt(best), id);
}

/* Tilted Voronoi rock blocks (`blocks` in `src/render/textures.ts`) */
static float2 cragBlocks(float2 x, float2 per, float tilt) {
    float2 i = floor(x);
    float2 f = frac(x);
    float best = -9.0f, next = -9.0f;
    for (int yy = -2; yy <= 2; yy++) {
        for (int xx = -2; xx <= 2; xx++) {
            float2 g = float2(float(xx), float(yy));
            float2 c = mod2(i + g, per);
            float2 d = f - g - hash22(c);
            float2 n = hash22(c + 31.7f) * 2.0f - 1.0f;
            n *= min(1.0f, 1.0f / max(length(n), 1e-4f));
            float h = hash21(c + 5.1f) * 0.6f - dot(d, n) * tilt - dot(d, d) * 0.4f;
            if (h > best) { next = best; best = h; }
            else if (h > next) { next = h; }
        }
    }
    return float2(best, best - next);
}

/* Stepped rock slabs (`slabs` in `src/render/textures.ts`) */
static float2 cragSlabs(float2 x, float2 per, float tilt) {
    float2 i = floor(x);
    float2 f = frac(x);
    float nearD = 9.0f, nextD = 9.0f, h = 0.0f;
    for (int yy = -1; yy <= 1; yy++) {
        for (int xx = -1; xx <= 1; xx++) {
            float2 g = float2(float(xx), float(yy));
            float2 c = mod2(i + g, per);
            float2 d = f - g - hash22(c);
            float l = dot(d, d);
            if (l < nearD) {
                nextD = nearD;
                nearD = l;
                h = hash21(c + 5.1f) - dot(d, hash22(c + 31.7f) * 2.0f - 1.0f) * tilt;
            } else if (l < nextD) {
                nextD = l;
            }
        }
    }
    return float2(h, sqrt(nextD) - sqrt(nearD));
}

/* Pass 1: Bake seamless 1024x1024 crag heightfield into R32Float scratch texture */
[numthreads(16, 16, 1)]
void bake_crag_height(uint2 gid : SV_DispatchThreadID) {
    uint w, h; outH.GetDimensions(w, h);
    if (gid.x >= w || gid.y >= h) return;
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));

    float2 warp = float2(fbmTile(uv + 1.3f, (float2)3.0f, 4, 0.55f),
                         fbmTile(uv + 8.9f, (float2)3.0f, 4, 0.55f));

    float2 a = cragBlocks(uv * float2(2.0f, 3.0f) + warp * 0.5f, float2(2.0f, 3.0f), 1.0f);
    float2 b = cragBlocks(uv * float2(4.0f, 7.0f) + warp * 1.1f + 4.3f, float2(4.0f, 7.0f), 1.15f);
    float2 c = cragBlocks(uv * float2(9.0f, 14.0f) + warp * 1.6f + 9.1f, float2(9.0f, 14.0f), 1.2f);
    float2 d = cragBlocks(uv * float2(23.0f, 31.0f) + 2.7f, float2(23.0f, 31.0f), 1.2f);

    float2 s1 = cragSlabs(uv * float2(3.0f, 5.0f) + warp * 0.7f + 6.6f, float2(3.0f, 5.0f), 0.35f);
    float2 s2 = cragSlabs(uv * float2(8.0f, 13.0f) + warp * 1.4f + 2.2f, float2(8.0f, 13.0f), 0.4f);
    float stepped = (s1.x - 0.5f) * 0.3f * smoothstep(-0.2f, 0.15f, fbmTile(uv + 6.1f, (float2)3.0f, 3, 0.5f))
                  + (s2.x - 0.5f) * 0.14f * smoothstep(-0.1f, 0.2f, fbmTile(uv + 17.3f, (float2)5.0f, 3, 0.5f));

    float open = smoothstep(0.08f, 0.3f, fbmTile(uv + 11.3f, (float2)4.0f, 3, 0.5f));
    float wide = smoothstep(-0.1f, 0.2f, fbmTile(uv + 4.9f, (float2)3.0f, 3, 0.5f));
    float cleft = (1.0f - smoothstep(0.0f, 0.035f, a.y)) * 0.22f * wide
                + (1.0f - smoothstep(0.0f, 0.05f, b.y)) * 0.12f * open;
    float grain = fbmTile(uv + 1.7f, (float2)64.0f, 4, 0.6f);

    float height = clamp(0.55f + (a.x - 0.85f) * 0.36f + (b.x - 0.85f) * 0.32f
                         + (c.x - 0.85f) * 0.17f + (d.x - 0.85f) * 0.06f
                         + stepped + grain * 0.03f - cleft, 0.0f, 1.0f);
    outH[gid] = height;
}

/* Pass 2: Bake crag RGBA8 albedo+height and RGBA8 normal map from heightfield */
[numthreads(16, 16, 1)]
void bake_crag_surface(uint2 gid : SV_DispatchThreadID) {
    uint w, h; outMap.GetDimensions(w, h);
    if (gid.x >= w || gid.y >= h) return;
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));

    /* Metal's lambda `at(dx, dy)`, which captured `gid`, `w`, `h` and `inH`: HLSL has no lambdas, so it is a
     * macro over the same names. */
#define at(dx, dy) HM_READ(inH, uint2(uint((int(gid.x) + (dx) + int(w)) % int(w)), \
                                      uint((int(gid.y) + (dy) + int(h)) % int(h))))

    float hc = at(0, 0);
    float hL = at(-1, 0), hR = at(1, 0), hD = at(0, -1), hU = at(0, 1);
    float avg = (at(-3, 0) + at(3, 0) + at(0, -3) + at(0, 3) +
                 at(-2, -2) + at(2, -2) + at(-2, 2) + at(2, 2)) * 0.125f;
    float cavity = saturate((avg - hc) * 4.5f);
#undef at

    /* Normal map (`normalStrength = 24.0` scaled for resolution) */
    float ns = 24.0f * (float(w) / 512.0f);
    float3 n = normalize(float3((hL - hR) * ns, (hD - hU) * ns, 1.0f));
    outNorm[gid] = float4(n * 0.5f + 0.5f, 1.0f);

    /* Exact `crag.surfaceFn`: weathered alpine slate + warm iron + pale green/ochre lichen */
    float blot = fbmTile(uv + 9.1f, (float2)4.0f, 4, 0.5f);
    float speck = hash21(float2(gid));
    float3 base = lerp(float3(0.50f, 0.50f, 0.52f), float3(0.70f, 0.69f, 0.66f), smoothstep(-0.3f, 0.35f, blot));
    base = lerp(base, float3(0.64f, 0.50f, 0.37f), smoothstep(0.1f, 0.4f, fbmTile(uv + 13.7f, (float2)5.0f, 4, 0.55f)) * 0.3f);
    float3 wl = worleyIdTile(uv * 11.0f + 5.0f, (float2)11.0f);
    float crust = smoothstep(0.2f, 0.36f, fbmTile(uv + 21.4f, (float2)9.0f, 4, 0.6f))
                * smoothstep(0.4f, 0.7f, hc) * smoothstep(0.5f, 0.3f, wl.x);
    base = lerp(base, lerp(float3(0.62f, 0.66f, 0.52f), float3(0.70f, 0.58f, 0.33f), step(0.6f, wl.z)), crust * 0.5f);
    base *= 1.0f - cavity * 0.5f;
    base *= 0.95f + speck * 0.1f;

    outMap[gid] = float4(saturate(base), hc);
}

/* ---------------- Exact `barkRecipe` GPU Baker (`barkFir` = 0, `barkPine` = 1, `src/render/textures.ts` L112-153 & L327-328) ---------------- */

struct BarkParams {
    float2 plate;
    float2 flake;
    float2 scale;
    float  furrow;
    float  deep;
    float  rise;
    float  flakes;
    float  scales;
    float  fibre;
    float  lichen;
    float  normalStrength;
    float  seedShift;
    float  pad0;
    float4 darkCol;
    float4 lightCol;
    float4 freshCol;
};

static BarkParams makeBarkParams(uint kind) {
    BarkParams bp;
    if (kind == 1u) {
        /* barkPine: broad puzzle-like reddish plates, deep flakes, minimal lichen */
        bp.plate = float2(5.0f, 2.0f);  bp.flake = float2(13.0f, 7.0f); bp.scale = float2(29.0f, 17.0f);
        bp.furrow = 0.10f; bp.deep = 0.60f; bp.rise = 0.20f;
        bp.flakes = 0.30f; bp.scales = 0.10f; bp.fibre = 0.05f;
        bp.lichen = 0.15f; bp.normalStrength = 8.0f; bp.seedShift = 0.61f; bp.pad0 = 0.0f;
        bp.darkCol  = float4(0.20f, 0.12f, 0.085f, 1.0f);
        bp.lightCol = float4(0.60f, 0.50f, 0.420f, 1.0f);
        bp.freshCol = float4(0.60f, 0.38f, 0.270f, 1.0f);
    } else {
        /* barkFir (Spruce): small round lifting scales, grey-brown bark with pale lichen colonies */
        bp.plate = float2(13.0f, 8.0f); bp.flake = float2(27.0f, 15.0f); bp.scale = float2(53.0f, 23.0f);
        bp.furrow = 0.10f; bp.deep = 0.40f; bp.rise = 0.30f;
        bp.flakes = 0.14f; bp.scales = 0.08f; bp.fibre = 0.06f;
        bp.lichen = 0.80f; bp.normalStrength = 8.0f; bp.seedShift = 0.67f; bp.pad0 = 0.0f;
        bp.darkCol  = float4(0.10f, 0.085f, 0.080f, 1.0f);
        bp.lightCol = float4(0.46f, 0.420f, 0.400f, 1.0f);
        bp.freshCol = float4(0.42f, 0.330f, 0.300f, 1.0f);
    }
    return bp;
}

/* Metal's `constant uint &kind [[buffer(0)]]` is `bakeKind` (b4). */
[numthreads(16, 16, 1)]
void bake_bark_height(uint2 gid : SV_DispatchThreadID) {
    uint w, h; outH.GetDimensions(w, h);
    if (gid.x >= w || gid.y >= h) return;
    BarkParams o = makeBarkParams(bakeKind);
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));
    float2 suv = uv + o.seedShift;

    float warp = fbmTile(suv, float2(3.0f, 2.0f), 3, 0.5f);
    float sway = fbmTile(suv + 4.1f, float2(4.0f, 2.0f), 3, 0.5f);

    float3 pl = worleyIdTile(suv * o.plate + float2(warp * 1.5f, sway * 0.6f), o.plate);
    float furW = o.furrow * (1.0f + fbmTile(suv + 7.3f, float2(6.0f, 3.0f), 2, 0.5f));
    float furrow = lerp(1.0f - o.deep, 1.0f, smoothstep(0.0f, max(furW, 0.01f), pl.y));
    float plate = 0.42f + o.rise * (pl.z - 0.2f);

    float3 fl = worleyIdTile(suv * o.flake + float2(warp * 2.5f + 3.0f, sway), o.flake);
    float flake = ((fl.z - 0.5f) + (0.45f - fl.x) * 0.45f - (1.0f - smoothstep(0.0f, 0.1f, fl.y)) * 0.35f) * o.flakes;

    float3 sc = worleyIdTile(suv * o.scale + float2(1.7f, warp), o.scale);
    float scale = ((sc.z - 0.5f) * smoothstep(0.0f, 0.1f, sc.y) - (1.0f - smoothstep(0.0f, 0.07f, sc.y)) * 0.3f) * o.scales;

    float fibre = (vnoiseTile(suv * float2(64.0f, 6.0f), float2(64.0f, 6.0f)) * 2.0f - 1.0f) * 0.5f
                + (vnoiseTile(suv * float2(150.0f, 14.0f), float2(150.0f, 14.0f)) * 2.0f - 1.0f) * 0.3f;
    float body = plate + flake + scale + fibre * o.fibre + fbmTile(suv + 3.0f, (float2)5.0f, 3, 0.5f) * 0.12f;
    float height = clamp(0.04f + furrow * body, 0.0f, 1.0f);
    outH[gid] = height;
}

/* Metal's `constant uint &kind [[buffer(0)]]` is `bakeKind` (b4). */
[numthreads(16, 16, 1)]
void bake_bark_surface(uint2 gid : SV_DispatchThreadID) {
    uint w, h; outMap.GetDimensions(w, h);
    if (gid.x >= w || gid.y >= h) return;
    BarkParams o = makeBarkParams(bakeKind);
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));
    float2 suv = uv + o.seedShift;

    /* Metal's lambda `at(dx, dy)`, which captured `gid`, `w`, `h` and `inH`: HLSL has no lambdas, so it is a
     * macro over the same names. */
#define at(dx, dy) HM_READ(inH, uint2(uint((int(gid.x) + (dx) + int(w)) % int(w)), \
                                      uint((int(gid.y) + (dy) + int(h)) % int(h))))

    float hc = at(0, 0);
    float hL = at(-1, 0), hR = at(1, 0), hD = at(0, -1), hU = at(0, 1);
    float avg = (at(-3, 0) + at(3, 0) + at(0, -3) + at(0, 3) +
                 at(-2, -2) + at(2, -2) + at(-2, 2) + at(2, 2)) * 0.125f;
    float cavity = saturate((avg - hc) * 4.5f);
#undef at

    float ns = o.normalStrength * (float(w) / 512.0f);
    float3 n = normalize(float3((hL - hR) * ns, (hD - hU) * ns, 1.0f));
    outNorm[gid] = float4(n * 0.5f + 0.5f, 1.0f);

    float t = fbmTile(suv + 5.5f, float2(4.0f, 3.0f), 4, 0.5f);
    float3 base = lerp(o.darkCol.rgb, o.lightCol.rgb, smoothstep(0.12f, 0.85f, hc + t * 0.3f));
    base = lerp(base, o.freshCol.rgb, smoothstep(0.50f, 0.30f, hc) * smoothstep(0.12f, 0.28f, hc) * 0.55f);

    float warm = fbmTile(suv + 2.1f, float2(2.0f, 2.0f), 3, 0.5f) * 0.5f + 0.5f;
    base *= lerp(float3(1.08f, 0.96f, 0.84f), float3(0.90f, 0.98f, 1.08f), smoothstep(0.3f, 0.7f, warm));

    /* Grey-green bark crust, pale lichen colonies, and tiny yellow-orange flecks */
    float lich1 = smoothstep(0.1f, 0.4f, fbmTile(suv + 8.0f, float2(5.0f, 4.0f), 3, 0.5f)) * smoothstep(0.5f, 0.8f, hc) * 0.5f * min(o.lichen, 1.0f);
    base = lerp(base, float3(0.40f, 0.45f, 0.34f), lich1);

    float3 w1 = worleyIdTile(suv * float2(9.0f, 7.0f) + 4.0f, float2(9.0f, 7.0f));
    float colony = smoothstep(0.45f, 0.72f, fbmTile(suv + 11.0f, float2(3.0f, 3.0f), 3, 0.5f) * 0.5f + 0.5f);
    float disc = (1.0f - smoothstep(0.1f, 0.3f, w1.x)) * colony * smoothstep(0.4f, 0.75f, hc) * min(o.lichen, 1.5f);
    base = lerp(base, float3(0.62f, 0.66f, 0.50f), min(disc * 0.6f, 1.0f));

    float3 w2 = worleyIdTile(suv * float2(17.0f, 13.0f) + 9.0f, float2(17.0f, 13.0f));
    float fleck = (1.0f - smoothstep(0.05f, 0.16f, w2.x))
                * smoothstep(0.62f, 0.80f, fbmTile(suv + 21.0f, float2(4.0f, 4.0f), 3, 0.5f) * 0.5f + 0.5f)
                * smoothstep(0.5f, 0.8f, hc) * min(o.lichen, 1.0f);
    base = lerp(base, float3(0.62f, 0.45f, 0.14f), fleck * 0.7f);

    float3 albedo = base * (1.0f - cavity * (0.3f + 0.4f * o.deep));
    float rough = clamp(0.90f + cavity * 0.08f - disc * 0.10f, 0.60f, 1.0f);
    outMap[gid] = float4(saturate(albedo), rough);
}

/* Bake seamless 512x512 turf macro/mid height noise (`turf.map.a` in `makeSnowMaterial`) */
[numthreads(16, 16, 1)]
void bake_turf_height(uint2 gid : SV_DispatchThreadID) {
    uint w, h; outTurf.GetDimensions(w, h);
    if (gid.x >= w || gid.y >= h) return;
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));
    float n = fbmTile(uv + 3.17f, (float2)6.0f, 5, 0.55f) * 0.5f + 0.5f;
    outTurf[gid] = saturate(n);
}

/*
 * Helper: evaluate one bristling conifer shoot segment from A to B with radiating side needles
 * (exact GPU port of `shoot()` in `src/render/vegetation.ts` L320-338).
 * Returns float2(alpha, shade_tone).
 */
static float2 evalConiferShoot(float2 p, float2 a, float2 b, float needleLen, float seedOffset) {
    float2 ab = b - a;
    float segLen = max(length(ab), 1e-4f);
    float2 dir = ab / segLen;
    float2 perp = float2(-dir.y, dir.x);
    float2 rel = p - a;
    float along = dot(rel, dir);
    float across = dot(rel, perp);

    float alpha = 0.0f;
    float tone = 0.0f;

    /* Central woody stem */
    if (along >= -0.008f && along <= segLen + 0.008f) {
        float stemD = abs(across);
        float stemA = 1.0f - smoothstep(0.0035f, 0.0075f, stemD);
        if (stemA > alpha) { alpha = stemA; tone = 0.28f; }
    }

    /* Bristling paired needles sweeping forward at ~56 deg along the shoot */
    float side = (across >= 0.0f) ? 1.0f : -1.0f;
    float absAc = abs(across);
    /* Project backwards along needle sweep direction (needles angle forward by 0.55 * absAc) */
    float rootAlong = along - absAc * 0.52f;
    if (rootAlong >= -0.015f && rootAlong <= segLen + 0.01f && absAc <= needleLen * 1.25f) {
        float spacing = 0.0115f;
        float idx = floor(rootAlong / spacing);
        for (int di = -1; di <= 1; di++) {
            float ni = idx + float(di);
            float rAlong = (ni + 0.5f) * spacing;
            if (rAlong < 0.0f || rAlong > segLen) continue;
            float h1 = hash21(float2(ni * 1.73f + seedOffset, side * 19.3f + seedOffset * 0.37f));
            float h2 = hash21(float2(ni * 3.11f + seedOffset * 1.9f, side * 7.7f));
            float tShoot = saturate(rAlong / segLen);
            float nLen = needleLen * (0.72f + 0.36f * h1) * (1.05f - 0.32f * tShoot * tShoot);
            float sweep = 0.44f + 0.28f * h2;
            float2 nDir = normalize(perp * side + dir * sweep);
            float2 nRoot = a + dir * rAlong;
            float2 nRel = p - nRoot;
            float nt = dot(nRel, nDir);
            float nd = abs(dot(nRel, float2(-nDir.y, nDir.x)));
            if (nt >= -0.003f && nt <= nLen) {
                float uTip = saturate(nt / max(nLen, 1e-4f));
                float thick = lerp(0.0046f, 0.0018f, uTip);
                float na = (1.0f - smoothstep(thick * 0.55f, thick * 1.35f, nd))
                         * (1.0f - smoothstep(nLen * 0.88f, nLen, nt));
                if (na > alpha) {
                    alpha = na;
                    /* Darker near twig, brighter toward sunlit needle tips */
                    tone = lerp(0.42f, 0.98f, uTip) * (0.76f + 0.28f * h2);
                }
            }
        }
    }
    return float2(alpha, tone);
}

/*
 * Bake 1024x1024 4-Quadrant Alpine Foliage Atlas (RGBA8Unorm):
 *   - Top-Left     (u in [0, 0.5], v in [0, 0.5]): `needle` spruce/fir bough with central stem + 9 paired side shoots
 *   - Top-Right    (u in [0.5, 1], v in [0, 0.5]): `pine` radiating fan brush of long Scots pine needles
 *   - Bottom-Left  (u in [0, 0.5], v in [0.5, 1]): `snow_pillow` scalloped puffy winter snowdrift pillow (`slopeTrees.ts`)
 *   - Bottom-Right (u in [0.5, 1], v in [0.5, 1]): `birch` alpine birch/larch twigs & frosted golden leaf clusters
 */
[numthreads(16, 16, 1)]
void bake_conifer_atlas(uint2 gid : SV_DispatchThreadID) {
    uint w, h; outAtlas.GetDimensions(w, h);
    if (gid.x >= w || gid.y >= h) return;

    uint halfW = w / 2, halfH = h / 2;
    bool rightHalf  = (gid.x >= halfW);
    bool bottomHalf = (gid.y >= halfH);
    float2 p = (float2(float(gid.x - (rightHalf ? halfW : 0)),
                       float(gid.y - (bottomHalf ? halfH : 0))) + 0.5f)
             / float2(float(halfW), float(halfH));

    float bestA = 0.0f;
    float bestT = 0.0f;

    if (!bottomHalf && !rightHalf) {
        /* Top-Left: Spruce / Fir bough (`needle` in `vegetation.ts` L339-343) */
        float2 res = evalConiferShoot(p, float2(0.50f, 0.03f), float2(0.50f, 0.96f), 0.068f, 1.0f);
        bestA = res.x; bestT = res.y;

        for (int k = 0; k < 9; k++) {
            float f = 0.10f + 0.80f * (float(k) / 8.0f);
            float y0 = 0.04f + 0.90f * f;
            float reach = 0.15f + 0.30f * sin(f * 2.55f + 0.25f);
            for (int si = 0; si < 2; si++) {
                float side = (si == 0) ? -1.0f : 1.0f;
                float hR = hash21(float2(float(k) * 5.3f, side * 11.7f));
                float hY = hash21(float2(float(k) * 9.1f, side * 23.1f));
                float2 s0 = float2(0.50f, y0);
                float2 s1 = float2(0.50f + side * reach * (0.84f + 0.24f * hR),
                                   min(0.97f, y0 + reach * (0.42f + 0.28f * hY)));
                float2 sr = evalConiferShoot(p, s0, s1, 0.056f, 17.0f + float(k) * 7.0f + side * 3.0f);
                if (sr.x > bestA) { bestA = sr.x; bestT = sr.y; }
            }
        }
    } else if (!bottomHalf && rightHalf) {
        /* Top-Right: Scots Pine radiating needle brush (`pine` in `vegetation.ts` L370-387) */
        float twigD = abs(p.x - 0.50f);
        if (p.y >= 0.78f && p.y <= 1.0f) {
            float ta = 1.0f - smoothstep(0.010f, 0.016f, twigD);
            if (ta > bestA) { bestA = ta; bestT = 0.24f; }
        }
        float2 origin = float2(0.50f, 0.86f);
        float2 rel = p - origin;
        float dist = length(rel);
        float ang = atan2(rel.x, -rel.y);
        if (abs(ang) < 1.48f && dist < 0.84f) {
            for (int layer = 0; layer < 3; layer++) {
                float lf = float(layer);
                float stepA = 0.042f + lf * 0.008f;
                float shift = lf * 0.37f;
                float idx = floor((ang + 1.5f) / stepA + shift);
                for (int di = -1; di <= 1; di++) {
                    float ni = idx + float(di);
                    float h1 = hash21(float2(ni * 2.17f + lf * 31.0f, lf * 13.3f + 5.1f));
                    float h2 = hash21(float2(ni * 4.71f + lf * 17.0f, lf * 29.7f + 1.9f));
                    float baseA = (ni + 0.5f - shift) * stepA - 1.5f + (h1 - 0.5f) * stepA * 0.7f;
                    if (abs(baseA) > 1.38f) continue;
                    float yOff = (h2 - 0.5f) * 0.14f;
                    float2 nOrg = float2(0.50f + (h1 - 0.5f) * 0.03f, 0.86f + yOff);
                    float2 nDir = float2(sin(baseA), -cos(baseA));
                    float2 nr = p - nOrg;
                    float nt = dot(nr, nDir);
                    float nd = abs(dot(nr, float2(-nDir.y, nDir.x)));
                    float nLen = (0.48f + 0.34f * h1) * (1.0f - 0.28f * abs(baseA) / 1.38f);
                    if (nt >= 0.0f && nt <= nLen) {
                        float uTip = saturate(nt / max(nLen, 1e-4f));
                        float thick = lerp(0.0062f, 0.0022f, uTip);
                        float na = (1.0f - smoothstep(thick * 0.5f, thick * 1.4f, nd))
                                 * (1.0f - smoothstep(nLen * 0.90f, nLen, nt));
                        if (na > bestA) {
                            bestA = na;
                            bestT = lerp(0.40f, 1.00f, uTip) * (0.68f + 0.34f * h2);
                        }
                    }
                }
            }
        }
    } else if (bottomHalf && !rightHalf) {
        /* Bottom-Left: Single conifer shoot (`needle.userData.single` in `vegetation.ts` L346-361) for 3D `boughSprig`!
         * Runs horizontally left-to-right (u = 0.02..0.96, v = 0.50), bristles leaning forward, paler new growth at tip. */
        float2 res = evalConiferShoot(p, float2(0.02f, 0.50f), float2(0.96f, 0.50f), 0.42f, 73.0f);
        bestA = res.x;
        bestT = saturate(res.y * (0.80f + 0.30f * p.x));
    } else {
        /* Bottom-Right: a whole winter fir (`fir` in `vegetation.ts`) for the distant `farTrees`: whorl under whorl of drooping boughs, no
         * two of a length, the dark of the tree between them, needles hanging ragged under each and snow along its back in lumps. The
         * snow's tone is over 0.75 and the needles' under 0.6, for the shader to tint the one and not the other. */
        float dx0 = p.x - 0.50f;
        if (abs(dx0) < 0.012f && p.y > 0.10f) { bestA = 1.0f; bestT = 0.20f; }
        if (p.y > 0.06f && p.y < 0.90f && abs(dx0) < 0.20f * (p.y - 0.06f) / 0.84f) { bestA = 1.0f; bestT = 0.27f; }
        for (int k = 0; k < 24; k++) {
            float f = float(k) / 23.0f;
            float y0 = 0.035f + 0.83f * pow(f, 0.94f), reach = 0.018f + 0.37f * pow(f, 0.8f), grow = 0.55f + 0.6f * f;
            if (p.y < y0 - 0.02f || p.y > y0 + reach * 0.5f + 0.09f || abs(dx0) > reach * 1.15f) continue;
            int boughs = 3 + int(5.0f * f + 0.5f);
            for (int b = 0; b < boughs; b++) {
                float2 id = float2(float(k) * 3.7f + float(b) * 17.1f, float(b) * 7.3f + 11.3f);
                float h1 = hash21(id), h2 = hash21(id + 31.7f), h3 = hash21(id + 71.3f), h4 = hash21(id + 113.9f);
                float roundAt = ((float(b) + h1) / float(boughs)) * 2.0f - 1.0f;
                float len = reach * (0.68f + 0.44f * h2) * (h3 < 0.1f ? 0.55f : 1.0f);
                float way = roundAt < 0.0f ? -1.0f : 1.0f, x1 = max(sin(abs(roundAt) * 1.5f) * len, 0.004f);
                float t = dx0 * way / x1;
                if (t < 0.0f || t > 1.02f) continue;
                float sag = len * (0.24f + 0.18f * h4) + (1.0f - abs(roundAt)) * 0.022f;
                float y = y0 + (h3 - 0.5f) * 0.016f + sag * (1.55f * t - 0.55f * t * t * t);
                float strand = hash21(float2(floor(p.x * 190.0f), id.x)), lump = hash21(float2(floor(p.x * 74.0f), id.y));
                float hang = (4.0f + 15.0f * sin(3.14159f * min(1.0f, t * 0.8f + 0.16f))) / 512.0f * grow * (0.45f + 0.75f * strand);
                float below = p.y - y;
                if (below >= -0.002f && below < hang) { bestA = 1.0f; bestT = (0.30f + 0.14f * h4 + 0.10f * (1.0f - f)) * (0.75f + 0.45f * strand); }
                float from = 0.05f + 0.25f * h2, to = 0.78f + 0.22f * h1;
                if (h4 >= 0.14f && t > from && t < to && lump > 0.13f) {
                    float thick = (2.2f + 4.6f * sin(3.14159f * (t - from) / (to - from))) / 512.0f * grow * (0.6f + 0.65f * lump);
                    if (below > -thick * 1.2f && below < thick * 0.4f) { bestA = 1.0f; bestT = 0.80f + 0.20f * strand; }
                }
            }
        }
    }

    float3 rgb = (float3)saturate(bestT);
    outAtlas[gid] = float4(rgb, saturate(bestA));
}
