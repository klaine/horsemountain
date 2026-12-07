#include <metal_stdlib>
using namespace metal;

/*
 * Grand Horse Mountain — GPU Procedural Texture Bakers (Metal Compute)
 *
 * Exact port of `crag` and `turf` procedural texture synthesis from `src/render/textures.ts`,
 * executed once at startup on Apple Silicon in ~2 ms (1024x1024 crag + normal map + mipmaps).
 */

static inline float hash21(float2 p) {
    p = fract(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return fract(p.x * p.y);
}

static inline float2 hash22(float2 p) {
    float3 p3 = fract(float3(p.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
    p3 += dot(p3, p3.yzx + 33.33f);
    return fract((p3.xx + p3.yz) * p3.zy);
}

static inline float2 mod2(float2 x, float2 y) {
    return x - y * floor(x / y);
}

static inline float vnoiseTile(float2 x, float2 per) {
    float2 i = floor(x);
    float2 f = fract(x);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = hash21(mod2(i, per));
    float b = hash21(mod2(i + float2(1.0f, 0.0f), per));
    float c = hash21(mod2(i + float2(0.0f, 1.0f), per));
    float d = hash21(mod2(i + float2(1.0f, 1.0f), per));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

static inline float fbmTile(float2 uv, float2 per, int octaves, float gain) {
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

static inline float3 worleyIdTile(float2 x, float2 per) {
    float2 i = floor(x);
    float2 f = fract(x);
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
static inline float2 cragBlocks(float2 x, float2 per, float tilt) {
    float2 i = floor(x);
    float2 f = fract(x);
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
static inline float2 cragSlabs(float2 x, float2 per, float tilt) {
    float2 i = floor(x);
    float2 f = fract(x);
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
kernel void bake_crag_height(texture2d<float, access::write> outH [[texture(0)]],
                             uint2 gid [[thread_position_in_grid]]) {
    uint w = outH.get_width(), h = outH.get_height();
    if (gid.x >= w || gid.y >= h) return;
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));

    float2 warp = float2(fbmTile(uv + 1.3f, float2(3.0f), 4, 0.55f),
                         fbmTile(uv + 8.9f, float2(3.0f), 4, 0.55f));

    float2 a = cragBlocks(uv * float2(2.0f, 3.0f) + warp * 0.5f, float2(2.0f, 3.0f), 1.0f);
    float2 b = cragBlocks(uv * float2(4.0f, 7.0f) + warp * 1.1f + 4.3f, float2(4.0f, 7.0f), 1.15f);
    float2 c = cragBlocks(uv * float2(9.0f, 14.0f) + warp * 1.6f + 9.1f, float2(9.0f, 14.0f), 1.2f);
    float2 d = cragBlocks(uv * float2(23.0f, 31.0f) + 2.7f, float2(23.0f, 31.0f), 1.2f);

    float2 s1 = cragSlabs(uv * float2(3.0f, 5.0f) + warp * 0.7f + 6.6f, float2(3.0f, 5.0f), 0.35f);
    float2 s2 = cragSlabs(uv * float2(8.0f, 13.0f) + warp * 1.4f + 2.2f, float2(8.0f, 13.0f), 0.4f);
    float stepped = (s1.x - 0.5f) * 0.3f * smoothstep(-0.2f, 0.15f, fbmTile(uv + 6.1f, float2(3.0f), 3, 0.5f))
                  + (s2.x - 0.5f) * 0.14f * smoothstep(-0.1f, 0.2f, fbmTile(uv + 17.3f, float2(5.0f), 3, 0.5f));

    float open = smoothstep(0.08f, 0.3f, fbmTile(uv + 11.3f, float2(4.0f), 3, 0.5f));
    float wide = smoothstep(-0.1f, 0.2f, fbmTile(uv + 4.9f, float2(3.0f), 3, 0.5f));
    float cleft = (1.0f - smoothstep(0.0f, 0.035f, a.y)) * 0.22f * wide
                + (1.0f - smoothstep(0.0f, 0.05f, b.y)) * 0.12f * open;
    float grain = fbmTile(uv + 1.7f, float2(64.0f), 4, 0.6f);

    float height = clamp(0.55f + (a.x - 0.85f) * 0.36f + (b.x - 0.85f) * 0.32f
                         + (c.x - 0.85f) * 0.17f + (d.x - 0.85f) * 0.06f
                         + stepped + grain * 0.03f - cleft, 0.0f, 1.0f);
    outH.write(float4(height, 0.0f, 0.0f, 1.0f), gid);
}

/* Pass 2: Bake crag RGBA8 albedo+height and RGBA8 normal map from heightfield */
kernel void bake_crag_surface(texture2d<float, access::read> inH [[texture(0)]],
                              texture2d<float, access::write> outMap [[texture(1)]],
                              texture2d<float, access::write> outNorm [[texture(2)]],
                              uint2 gid [[thread_position_in_grid]]) {
    uint w = outMap.get_width(), h = outMap.get_height();
    if (gid.x >= w || gid.y >= h) return;
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));

    auto at = [&](int dx, int dy) -> float {
        uint ix = uint((int(gid.x) + dx + int(w)) % int(w));
        uint iy = uint((int(gid.y) + dy + int(h)) % int(h));
        return inH.read(uint2(ix, iy)).r;
    };

    float hc = at(0, 0);
    float hL = at(-1, 0), hR = at(1, 0), hD = at(0, -1), hU = at(0, 1);
    float avg = (at(-3, 0) + at(3, 0) + at(0, -3) + at(0, 3) +
                 at(-2, -2) + at(2, -2) + at(-2, 2) + at(2, 2)) * 0.125f;
    float cavity = saturate((avg - hc) * 4.5f);

    /* Normal map (`normalStrength = 24.0` scaled for resolution) */
    float ns = 24.0f * (float(w) / 512.0f);
    float3 n = normalize(float3((hL - hR) * ns, (hD - hU) * ns, 1.0f));
    outNorm.write(float4(n * 0.5f + 0.5f, 1.0f), gid);

    /* Exact `crag.surfaceFn`: weathered alpine slate + warm iron + pale green/ochre lichen */
    float blot = fbmTile(uv + 9.1f, float2(4.0f), 4, 0.5f);
    float speck = hash21(float2(gid));
    float3 base = mix(float3(0.50f, 0.50f, 0.52f), float3(0.70f, 0.69f, 0.66f), smoothstep(-0.3f, 0.35f, blot));
    base = mix(base, float3(0.64f, 0.50f, 0.37f), smoothstep(0.1f, 0.4f, fbmTile(uv + 13.7f, float2(5.0f), 4, 0.55f)) * 0.3f);
    float3 wl = worleyIdTile(uv * 11.0f + 5.0f, float2(11.0f));
    float crust = smoothstep(0.2f, 0.36f, fbmTile(uv + 21.4f, float2(9.0f), 4, 0.6f))
                * smoothstep(0.4f, 0.7f, hc) * smoothstep(0.5f, 0.3f, wl.x);
    base = mix(base, mix(float3(0.62f, 0.66f, 0.52f), float3(0.70f, 0.58f, 0.33f), step(0.6f, wl.z)), crust * 0.5f);
    base *= 1.0f - cavity * 0.5f;
    base *= 0.95f + speck * 0.1f;

    outMap.write(float4(saturate(base), hc), gid);
}

/* Bake seamless 512x512 turf macro/mid height noise (`turf.map.a` in `makeSnowMaterial`) */
kernel void bake_turf_height(texture2d<float, access::write> outTurf [[texture(0)]],
                             uint2 gid [[thread_position_in_grid]]) {
    uint w = outTurf.get_width(), h = outTurf.get_height();
    if (gid.x >= w || gid.y >= h) return;
    float2 uv = (float2(gid) + 0.5f) / float2(float(w), float(h));
    float n = fbmTile(uv + 3.17f, float2(6.0f), 5, 0.55f) * 0.5f + 0.5f;
    outTurf.write(float4(saturate(n), 0.0f, 0.0f, 1.0f), gid);
}
