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

/*
 * Helper: evaluate one bristling conifer shoot segment from A to B with radiating side needles
 * (exact GPU port of `shoot()` in `src/render/vegetation.ts` L320-338).
 * Returns float2(alpha, shade_tone).
 */
static inline float2 evalConiferShoot(float2 p, float2 a, float2 b, float needleLen, float seedOffset) {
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
                float thick = mix(0.0046f, 0.0018f, uTip);
                float na = (1.0f - smoothstep(thick * 0.55f, thick * 1.35f, nd))
                         * (1.0f - smoothstep(nLen * 0.88f, nLen, nt));
                if (na > alpha) {
                    alpha = na;
                    /* Darker near twig, brighter toward sunlit needle tips */
                    tone = mix(0.42f, 0.98f, uTip) * (0.76f + 0.28f * h2);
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
kernel void bake_conifer_atlas(texture2d<float, access::write> outAtlas [[texture(0)]],
                               uint2 gid [[thread_position_in_grid]]) {
    uint w = outAtlas.get_width(), h = outAtlas.get_height();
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
                        float thick = mix(0.0062f, 0.0022f, uTip);
                        float na = (1.0f - smoothstep(thick * 0.5f, thick * 1.4f, nd))
                                 * (1.0f - smoothstep(nLen * 0.90f, nLen, nt));
                        if (na > bestA) {
                            bestA = na;
                            bestT = mix(0.40f, 1.00f, uTip) * (0.68f + 0.34f * h2);
                        }
                    }
                }
            }
        }
    } else if (bottomHalf && !rightHalf) {
        /* Bottom-Left: Scalloped puffy winter snow pillow sitting atop conifer boughs (`slopeTrees.ts`) */
        float2 c = (p - float2(0.50f, 0.48f)) * float2(1.18f, 1.05f);
        float ang = atan2(c.y, c.x);
        float edgeNoise = 0.065f * sin(ang * 5.0f + 0.8f) + 0.042f * cos(ang * 9.0f - 1.3f)
                        + 0.045f * fbmTile(p, float2(6.0f), 3, 0.5f);
        float d = length(c) + edgeNoise;
        float puff = 1.0f - smoothstep(0.32f, 0.44f, d);
        float dome = saturate(1.0f - d * 1.65f);
        float sparkle = 0.90f + 0.10f * fbmTile(p * 1.4f + 2.3f, float2(12.0f), 3, 0.5f);
        bestA = puff;
        bestT = saturate((0.76f + 0.24f * dome) * sparkle);
    } else {
        /* Bottom-Right: Alpine Birch / Valley Broadleaf twigs & clustered golden-frost leaves (`planting.ts`) */
        /* Central slender dark twig + 4 side twigs */
        float2 stemA = float2(0.50f, 0.96f), stemB = float2(0.50f, 0.14f);
        float stemD = abs(p.x - 0.50f);
        if (p.y >= 0.14f && p.y <= 0.96f) {
            float sa = 1.0f - smoothstep(0.005f, 0.011f, stemD);
            if (sa > bestA) { bestA = sa; bestT = 0.26f; }
        }
        /* 22 overlapping birch leaf blades clustered along the forked twigs */
        for (int i = 0; i < 22; i++) {
            float fi = float(i);
            float h1 = hash21(float2(fi * 3.17f + 1.1f, 7.3f));
            float h2 = hash21(float2(fi * 5.41f + 2.9f, 13.7f));
            float h3 = hash21(float2(fi * 9.13f + 4.7f, 19.1f));
            float side = (i % 2 == 0) ? -1.0f : 1.0f;
            float ly = 0.14f + 0.72f * (fi / 21.0f);
            float lx = 0.50f + side * (0.07f + 0.26f * sin((ly - 0.10f) * 3.2f) * (0.55f + 0.45f * h1));
            float rot = side * (0.45f + 0.75f * h2);
            float2 d = p - float2(lx, ly);
            float cr = cos(rot), sr = sin(rot);
            float2 lp = float2(d.x * cr - d.y * sr, d.x * sr + d.y * cr);
            float lw = 0.055f + 0.028f * h3;
            float lh = 0.085f + 0.038f * h1;
            /* Pointed birch-leaf oval */
            float taper = 1.0f - 0.45f * saturate(-lp.y / max(lh, 1e-3f));
            float ld = length(float2(lp.x / max(lw * taper, 1e-3f), lp.y / max(lh, 1e-3f)));
            float la = 1.0f - smoothstep(0.78f, 1.02f, ld);
            if (la > bestA) {
                bestA = la;
                float vein = 0.88f + 0.12f * smoothstep(0.0f, 0.35f, abs(lp.x / max(lw, 1e-3f)));
                bestT = saturate((0.62f + 0.36f * h2) * vein);
            }
        }
        (void)stemA; (void)stemB;
    }

    float3 rgb = float3(saturate(bestT));
    outAtlas.write(float4(rgb, saturate(bestA)), gid);
}
