#include "hm_common.hlsli"

/*
 * Grand Horse Mountain — Direct3D 11 shaders (Windows): the terrain.
 *
 * `terrain.metal`'s sub-metre CDLOD terrain (`terrain_shadow_vertex`, `terrain_vertex`, `terrain_fragment`) in
 * HLSL (shader model 5.0), kept function for function with it; read `README.md` beside this file for the rules of
 * the translation. The entry points read the textures and the instance buffer as the globals `hm_common.hlsli`
 * declares, where Metal took them as parameters.
 */

/* ---------------- 1. Sub-Metre CDLOD Terrain Shaders (Full `makeSnowMaterial` + `cragOf`) ---------------- */

struct TerrainOut {
    float4 position    : SV_Position;
    float3 worldPos    : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;  // unsquashed normal (`worldSlope`) for rock/snow & lighting
    float  lie         : TEXCOORD2;  // actual drawn geometry flatness (`lies` in `slopeLand.ts`)
    float  lodLevel    : TEXCOORD3;
    float  morphK      : TEXCOORD4;
    float3 groomWay    : TEXCOORD5;  // x = groom (0..1), y = metres across the line, z = metres down it
    float  ridgeLit    : TEXCOORD6;
    float  forestCov   : TEXCOORD7;
    float  hollow      : TEXCOORD8;  // how much of a gully it lies in (near, 0..1, over eight metres; on the far land -1..1, over its grid's)
    float  farLand     : TEXCOORD9;  // 1 where the far grid gives the height: the country, by the browser's `makeFarMaterial`
};

/* What the rule for where snow lies begins from: 0.75, and 0.19 more for the metre more of it (`HM_SNOW_DEEPER`; `uSnow` in the browser). */
static const float SNOW_LIES = 0.94f;

/* The wind's small drifts, a hand high, near the eye. (The rock standing out of the snow is laid in the land itself: `raise_rock` in
 * `hm_world.c`. Raised here, at each point by itself, it was spikes.) */
static float terrainDisplaceDelta(float2 xz, float groom, float dist, FrameUniforms fu) {
    float microWeight = (1.0f - smoothstep(22.0f, 120.0f, dist)) * (fu.matParams.z > 0.5f ? 1.25f : 0.85f);
    float drift = (fbm3(xz * float2(0.08f, 0.28f)) - 0.5f) * 0.24f;
    float fine  = (fbm3(xz * 0.42f) - 0.5f) * 0.12f;
    return (drift + fine) * microWeight * (1.0f - groom);
}

/* Reads `patches` (t16), `snowTex`, `nearTex`, `farTex`, `pisteTex` (t0..t3), `u` (b0) and `instBase` (b5). */
float4 terrain_shadow_vertex(PatchVertex IN,
                             uint instanceId : SV_InstanceID) : SV_Position {
    CDLODPatch p = patches[instBase + instanceId];
    float cellStep = p.size / u.flags.w;
    float2 farMin = u.farMeta.xy;
    float2 farMax = u.farMeta.xy + (u.farSize.xy - 2.0f) / u.farMeta.z;

    float2 g = IN.gridPos;
    float2 wxz = clamp(float2(p.x0 + g.x * cellStep, p.z0 + g.y * cellStep), farMin, farMax);
    float tier = 0.0f;
    bool subMetreBicubic = (p.lodLevel <= 1.5f && u.sunDirMicro.w > 0.5f);
    float wy = sampleHeight3Tier(snowTex, nearTex, farTex, u, wxz, false, tier);
    float dist = length(float3(wxz.x, wy, wxz.y) - u.camPosTime.xyz);
    float morphK = saturate((dist - p.morphStart) / max(1.0f, p.morphEnd - p.morphStart));

    float2 fracPart = frac(g * 0.5f) * 2.0f;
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
        morphedY = lerp(u.foldAB.x * morphedY + u.foldAB.y, u.foldAB.z * morphedY + u.foldAB.w, fk);
    }

    return mul(float4(morphedXZ.x, morphedY, morphedXZ.y, 1.0f), u.shadowVP);
}

/* Reads `patches` (t16), `snowTex`, `nearTex`, `farTex`, `pisteTex`, `ridgeNear`, `ridgeFar`, `coverTex` (t0..t6),
 * `u` (b0) and `instBase` (b5). */
TerrainOut terrain_vertex(PatchVertex IN,
                          uint instanceId : SV_InstanceID) {
    CDLODPatch p = patches[instBase + instanceId];
    float patchRes = u.flags.w; // 64.0
    float cellStep = p.size / patchRes;

    float2 farMin = u.farMeta.xy;
    float2 farMax = u.farMeta.xy + (u.farSize.xy - 2.0f) / u.farMeta.z;

    float2 g = IN.gridPos;
    float2 wxz = clamp(float2(p.x0 + g.x * cellStep, p.z0 + g.y * cellStep), farMin, farMax);

    float tier = 0.0f;
    bool subMetreBicubic = (p.lodLevel <= 1.5f && u.sunDirMicro.w > 0.5f);
    float wy = sampleHeight3Tier(snowTex, nearTex, farTex, u, wxz, false, tier);

    float dist = length(float3(wxz.x, wy, wxz.y) - u.camPosTime.xyz);
    float morphK = saturate((dist - p.morphStart) / max(1.0f, p.morphEnd - p.morphStart));

    /* Crack-free CDLOD vertex morphing onto even parent lattice */
    float2 fracPart = frac(g * 0.5f) * 2.0f;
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
    float slopeScale = lerp(kWorld, 1.0f, smoothstep(0.35f, 0.65f, groom));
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
            float at = HM_READ(nearTex, uint2(c));
            float around = HM_READ(nearTex, uint2(c - int2(n, 0))) + HM_READ(nearTex, uint2(c + int2(n, 0)))
                         + HM_READ(nearTex, uint2(c - int2(0, n))) + HM_READ(nearTex, uint2(c + int2(0, n)));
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
        morphedY = lerp(yA, yB, fk);
        float slopeSign = lerp(u.foldAB.x, u.foldAB.z, fk);
        worldNormal = normalize(float3(worldNormal.x * slopeSign, abs(worldNormal.y), worldNormal.z * slopeSign));
    }

    TerrainOut OUT;
    OUT.worldPos = float3(morphedXZ.x, morphedY, morphedXZ.y);
    OUT.position = mul(float4(OUT.worldPos, 1.0f), u.viewProj);
    OUT.worldNormal = worldNormal;
    OUT.lie = lie;
    OUT.lodLevel = p.lodLevel;
    OUT.morphK = morphK;
    OUT.groomWay = float3(groom, pLine.x, pLine.y);
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, morphedXZ);
    OUT.forestCov = forestCov;
    OUT.hollow = hollow;
    OUT.farLand = farLand;
    return OUT;
}

/* `farFbm` in `siteMaterial.ts`. */
static float farFbm(float2 p) {
    float s = 0.0f, a = 0.5f;
    for (int i = 0; i < 4; i++) { s += a * farNoise(p); p = p * 2.03f + 17.1f; a *= 0.5f; }
    return s;
}

/* How much snow lies at a point of the far land (w: 1, snow), and the way the face there looks without its rock's blocks, which the snow
 * lies over (xyz): `makeFarMaterial`'s own rule, `cragOf`'s `broad`. By how nearly that faces up; more in the land's hollows, down its
 * gullies and on the ledges of its beds; less on its crests; its edge torn, and near sharp. */
static float4 farSnowOf(float3 P, float3 n0, float hollow, float grain, FrameUniforms fu) {
    const float MORE = 0.075f; /* (for the metre more of it: `uFarMore`) */
    /* (Gentler than this it is snow whatever the rest says.) */
    if (n0.y > 0.86f) return float4(n0, 1.0f);
    float world = P.y <= fu.matParams.x ? P.y : fu.matParams.x + (P.y - fu.matParams.x) * 2.0f;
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
        float3 g = (float3)0.0f;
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
        float uneven = bedY + sin(bedY * 0.23f) * 3.1f + sin(bedY * 0.071f + 1.9f) * 9.0f, b = frac(uneven / 11.0f);
        float on = lerp(0.05f, smoothstep(0.84f, 0.9f, b) * (1.0f - smoothstep(0.95f, 0.99f, b)), 1.0f - smoothstep(0.8f, 2.5f, grain));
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

static float3 lodHeatmapColor(float level, float morphK) {
    static const float3 palette[8] = {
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
    return lerp(palette[idx], palette[min(idx + 1, 7)], morphK * 0.45f);
}

/* ---------------- `terrain_fragment`'s constants and lambdas ----------------
 * Metal declares the constants in `terrain_fragment`'s body and makes six `[&]` lambdas there (`fade`, `shadeOf`,
 * `ledgeAt`, `stands`, `addFaceAt`, `sasScale`). HLSL has no lambdas, so each is a function here with the same name
 * and body, taking what it captured after its own parameters (and what it adds to as `inout`), and the constants are
 * here, unchanged, so that both can see them. */

static const float3 SNOW_COL = float3(0.79f, 0.83f, 0.90f);
static const float3 ROCK_TINT = float3(0.72f, 0.71f, 0.70f);
static const float FORM_MEAN = 0.84f, FORM_SNOW = 1.4f, DRIFT_ON_FACE = 0.6f;
static const float DIP = 0.09f, STRENGTH = 3.4f, TILE = 5.0f, FINE = 1.4f, DEPTH = 1.2f, LEDGE = 1.7f;
static const float K1 = 1.0f / TILE, K2 = 1.0f / FINE;

/* `fade`, capturing `grain` */
static float fade(float a, float b, float grain) { return 1.0f - smoothstep(a, b, grain); }

/* `shadeOf` */
static float shadeOf(float k) {
    float kind = farHash(float2(k, 3.0f));
    return lerp(0.88f, 1.08f, frac(kind * 7.31f))
         * lerp(1.0f, 0.84f, step(0.86f, kind))
         * lerp(1.0f, 1.14f, step(kind, 0.08f));
}

/* `ledgeAt`, capturing `waver` and `tread` */
static float ledgeAt(float3 S, float waver, float tread) {
    float lup = S.y + S.x * (0.8f * DIP) + S.z * (0.6f * DIP) + waver;
    float lt = frac((lup + sin(lup * 1.31f) * 0.55f + sin(lup * 0.37f + 1.9f) * 1.3f) / (-LEDGE));
    return min(lt / tread, (1.0f - lt) / (1.0f - tread));
}

/* `stands`, capturing `tw`, `lod1`, `ledged` (and `ledgeAt`'s `waver` and `tread`); Metal's `level(lod1)` is
 * `SampleLevel`, which is also what lets it be sampled in the ray-march's loop */
static float stands(float3 S, float3 from, float3 tw, float lod1, float ledged, float waver, float tread) {
    float hSum = 0.0f;
    float3 F = S + from;
    if (tw.x > 0.0f) hSum += cragMap.SampleLevel(sWrap, F.zy * K1, lod1).a * tw.x;
    if (tw.y > 0.0f) hSum += cragMap.SampleLevel(sWrap, F.xz * K1, lod1).a * tw.y;
    if (tw.z > 0.0f) hSum += cragMap.SampleLevel(sWrap, F.xy * K1, lod1).a * tw.z;
    return hSum * (1.0f - ledged) + ledgeAt(S, waver, tread) * ledged;
}

/* `addFaceAt`, capturing the fades `o1`, `o2`, `o3`, `oF1`, `oF2`, `oJoint`, `oStreak` and `eased`, and adding to
 * `face`, `joint` and `stain` */
static void addFaceAt(float sx, float y, bool isX, float share,
                      float o1, float o2, float o3, float oF1, float oF2, float oJoint, float oStreak, float eased,
                      inout float4 face, inout float joint, inout float stain) {
    float wv = farNoise(float2(sx / 37.0f, y / 61.0f) + 5.3f);
    float3 gully = lineBoth(float2(sx / 19.0f + wv * 1.6f, y / 48.0f) + 1.7f) * (o1 * 0.8f * eased);
    float3 rib   = lineBoth(float2(sx / 7.3f  + wv * 2.4f, y / 17.0f) + 8.2f) * (o2 * 0.5f * eased);
    float3 chip  = farNoiseBoth(float2(sx / 2.6f, y / 3.1f) + 3.3f) * (o3 * 0.1f);
    float4 fa = float4(0.0f, 0.0f, 0.0f, 1.0f);
    float4 fb = (float4)0.0f;
    if (oF1 > 0.001f) fa = facetsBoth(float2(sx / 9.5f + wv * 0.6f, y / 6.5f) + 3.9f, 0.9f) * (oF1 * eased * 0.9f);
    if (oF2 > 0.001f) fb = facetsBoth(float2(sx / 28.0f + wv * 0.4f, y / 19.0f) + 7.3f, 0.8f) * (oF2 * eased * 1.6f);
    float fh = gully.x + rib.x + chip.x + (fa.x - oF1 * eased * 0.9f * 0.63f) + (fb.x - oF2 * eased * 1.6f * 0.63f);
    float fRun = gully.y / 19.0f + rib.y / 7.3f + chip.y / 2.6f + fa.y / 9.5f + fb.y / 28.0f;
    float fUp  = gully.z / 48.0f + rib.z / 17.0f + chip.z / 3.1f + fa.z / 6.5f + fb.z / 19.0f;
    face += (isX ? float4(fh, fRun, fUp, 0.0f) : float4(fh, 0.0f, fUp, fRun)) * share;
    joint += (1.0f - smoothstep(0.0f, 0.05f, fa.w / max(oF1 * eased * 0.9f, 0.0001f))) * oJoint * share;
    stain += smoothstep(0.6f, 0.86f, farNoise(float2(sx / 2.3f + wv * 2.0f, y / 31.0f) + 31.7f)) * oStreak * share;
}

/* `sasScale`, capturing `windQ0` */
static float3 sasScale(float k, float w, float2 windQ0) {
    float2 q = windQ0 * k;
    float3 nA = farNoiseBoth(q);
    float2 d = float2(0.38f, 0.22f);
    float3 nB = farNoiseBoth(q - d * (nA.x - 0.5f));
    float2 gq = nB.yz - nA.yz * clamp(dot(nB.yz, d), -0.65f, 0.65f);
    float2 gxz = float2(gq.x * 0.8f - gq.y * 0.5f, gq.x * 0.35f + gq.y * 2.6f) * (k * w);
    return float3(nB.x, gxz.x, gxz.y);
}

/* Complete port of `makeSnowMaterial` + `cragOf` from `src/render/siteMaterial.ts` */
/* Reads `shadowMap` (t7), `cragMap` (t8), `cragNorm` (t9), `turfMap` (t10) with `sWrap` (s1) and `sCmp` (s5),
 * and `u` (b0). Metal's `constexpr sampler sWrap(filter::linear, mip_filter::linear, address::repeat)` is the
 * host's `sWrap`; the constants it declared here are above, with its lambdas. */
float4 terrain_fragment(TerrainOut IN) : SV_Target {
    float3 P = IN.worldPos;
    float2 at0 = P.xz;
    float3 camPos = u.camPosTime.xyz;
    float3 viewVec = camPos - P;
    float farDist = length(viewVec);
    float3 V = viewVec / max(farDist, 1e-4f);
    float3 L = normalize(u.sunDirMicro.xyz);
    bool ultra = (u.matParams.z > 0.5f);

    float3 n0 = normalize(IN.worldNormal);
    float up = clamp(n0.y, 0.0f, 1.0f);
    float lie = clamp(IN.lie, 0.02f, 1.0f);

    /* Macro & mid drifts from GPU-baked tileable turf noise (exact scales /41 and /9.7) */
    float macro = turfMap.Sample(sWrap, at0 / 41.0f + 0.37f).r;
    float mid   = turfMap.Sample(sWrap, at0 / 9.7f  + 0.11f).r;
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

    float groomed = clamp(IN.groomWay.x, 0.0f, 1.0f);
    /* Exact `snowy` formula + convex-ridge wind scour / gully drift accumulation */
    float snowyRaw = SNOW_LIES + (up - 0.8f) * 2.4f
                   + (drift - 0.5f) * lerp(1.5f, DRIFT_ON_FACE, steepFace)
                   - formed * FORM_SNOW
                   + max(IN.hollow, 0.0f) * 0.46f * (1.0f - groomed)
                   + (fringe - 0.5f) * 0.35f
                   + groomed * 1.4f;
    float snowy = smoothstep(0.0f, 0.12f, snowyRaw);

    /* Screen-space pixel footprint (`grainOf` in `siteMaterial.ts`) */
    float facing = abs(dot(V, n0));
    float grain = (farDist * 2.0f) / max(u.matParams.w * 2.0f * sqrt(clamp(facing, 0.08f, 1.0f)), 1e-4f);

    /* The country past the grids about the pistes: where its snow lies, and the way that faces, by the browser's rule for it. */
    float3 snowOnto = n0;
    if (IN.farLand > 0.001f) {
        float4 fs = farSnowOf(P, n0, IN.hollow, grain, u);
        snowy = lerp(snowy, fs.w, IN.farLand);
        snowOnto = normalize(lerp(n0, fs.xyz, IN.farLand));
    }

    /* Pre-compute screen derivatives before branching (required for `SampleGrad`, Metal's `sample(..., gradient2d)`) */
    float3 dPx = ddx(P);
    float3 dPy = ddy(P);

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
        /* `fade` is the function above, given `grain` */
        float o1 = fade(2.2f, 4.5f, grain), o2 = fade(0.9f, 1.8f, grain), o3 = fade(0.35f, 0.7f, grain);
        float oBed = fade(2.5f, 6.0f, grain), oLam = fade(0.12f, 0.3f, grain), oStreak = fade(0.5f, 1.3f, grain);
        float oF1 = fade(1.2f, 3.0f, grain), oF2 = fade(3.5f, 9.0f, grain), oJoint = fade(0.2f, 0.6f, grain);

        /* Dipping folded strata (`bedY`) */
        float along = P.x * 0.8f + P.z * 0.6f;
        float waver = farNoise(float2(along / 70.0f, P.y / 90.0f) + 2.1f) * 16.0f
                    + farNoise(float2(along / 8.3f,  P.y / 12.7f) + 6.6f) * 2.6f
                    /* (And not evenly thick, or their ledges ruled a high face like a page.) */
                    + sin(P.y * 0.23f) * 2.1f + sin(P.y * 0.071f + 1.9f) * 5.0f;
        float bedY = P.y + along * DIP + waver;
        float3 bedUp = float3(0.8f * DIP, 1.0f, 0.6f * DIP);
        float bedK = floor(bedY / 11.0f);
        float bf = frac(bedY / 11.0f);

        /* `shadeOf` is the function above */
        float tone = lerp(0.97f, lerp(shadeOf(bedK), shadeOf(bedK + 1.0f), smoothstep(0.8f, 1.0f, bf)),
                          oBed * lerp(0.3f, 1.0f, side))
                   + (farNoise(float2(bedY / 0.42f, along / 13.0f) + 17.7f) - 0.5f) * 0.16f * oLam * side;

        /* Bed top ledges */
        float high = 0.0f;
        float3 rise = (float3)0.0f;
        {
            float there = smoothstep(0.3f, 0.8f, farNoise(float2(along / 46.0f, bedK * 1.31f) + 4.4f))
                        * step(0.35f, farNoise(float2(bedK * 0.73f, 7.7f)))
                        * o2 * 0.15f * lerp(1.0f, 0.3f, fade(0.06f, 0.3f, grain));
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
        float3 w0 = pow(abs(tn), (float3)4.0f);
        float3 wAct = w0 * step((w0.x + w0.y + w0.z) * 0.05f, w0);
        float3 tw = wAct / max(wAct.x + wAct.y + wAct.z, 1e-4f);

        uint cragW, cragH;
        cragMap.GetDimensions(cragW, cragH);
        float cragSize = float(cragW);
        float lod1 = log2(max(grain * K1 * cragSize, 1.0f));
        float broken = lerp(0.5f, 1.0f, smoothstep(0.3f, 0.65f,
            farNoise(float2(P.x + P.y * 0.7f, P.z - P.y * 0.6f) / 13.0f + 9.4f)));
        float ledged = side * smoothstep(0.4f, 0.7f, farNoise(float2(along / 11.0f, bedY / 5.0f) + 14.4f))
                     * 0.24f * fade(0.03f, 0.09f, grain);
        float tread = clamp(lie * lie, 0.15f, 0.6f);

        /* Another part of the picture for every stretch of a few metres, one going over into the next, so that no block of it stands again
         * and again across a face (`partA`, `partB`, `share2` of `cragOf`): read twice only where two meet, the way down in the greater. */
        float parted = farNoise(float2(P.x + P.y * 0.7f, P.z - P.y * 0.6f) / 17.0f + 41.3f) * 7.0f
                     + farNoise(float2(P.x - P.y * 0.5f, P.z + P.y * 0.8f) / 2.9f + 5.9f) * 0.6f;
        float partK = floor(parted);
        float3 partA = float3(farHash(float2(partK, 3.0f)), farHash(float2(partK, 19.0f)), farHash(float2(partK, 41.0f))) * TILE;
        float3 partB = float3(farHash(float2(partK + 1.0f, 3.0f)), farHash(float2(partK + 1.0f, 19.0f)), farHash(float2(partK + 1.0f, 41.0f))) * TILE;
        float share2 = smoothstep(0.36f, 0.64f, parted - partK);
        float3 part = share2 < 0.5f ? partA : partB;

        /* `ledgeAt` and `stands` are the functions above, given `tw`, `lod1`, `ledged`, `waver` and `tread` */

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
            [loop] for (int st = 0; st < steps; st++) {
                float gap = (1.0f - stands(P + reach * sunk, part, tw, lod1, ledged, waver, tread)) - sunk;
                if (gap <= 0.0f) { into = -gap; break; }
                lastS = sunk;
                over = gap;
                sunk += invSteps;
            }
            sunk = min(lerp(lastS, sunk, over / max(over + into, 0.0001f)), 1.0f);
            at = P + reach * sunk;

            /* Sun self-shadow raymarch back out of rock clefts (5 steps Standard; 8 steps Ultra+) */
            float sunUp = dot(L, tn);
            if (sunUp > 0.03f) {
                float3 outSun = L * (deepHere / max(sunUp, 0.18f));
                if (ultra) {
                    static const float ks[8] = { 0.06f, 0.14f, 0.24f, 0.36f, 0.50f, 0.65f, 0.80f, 0.94f };
                    [unroll] for (int si = 0; si < 8; si++) {
                        float t = sunk * ks[si];
                        cragSun = min(cragSun, smoothstep(-0.08f, -0.01f, (1.0f - stands(at + outSun * t, part, tw, lod1, ledged, waver, tread)) - (sunk - t)));
                    }
                } else {
                    static const float ks[5] = { 0.08f, 0.20f, 0.38f, 0.60f, 0.85f };
                    [unroll] for (int si = 0; si < 5; si++) {
                        float t = sunk * ks[si];
                        cragSun = min(cragSun, smoothstep(-0.09f, -0.01f, (1.0f - stands(at + outSun * t, part, tw, lod1, ledged, waver, tread)) - (sunk - t)));
                    }
                }
            }
        }

        /* Macro face relief: gullies, ribs, chips, 9.5m & 28m faceted slabs, dark joints & water stains */
        float4 face = (float4)0.0f;
        float stain = 0.0f, joint = 0.0f;
        float eased = lerp(1.0f, 0.55f, fade(0.06f, 0.3f, grain));

        /* `addFaceAt` is the function above, given the fades and adding to `face`, `joint` and `stain` */

        float wz = n0.x * n0.x, wx = n0.z * n0.z, wsum = max(wx + wz, 0.0001f);
        if (side > 0.01f) {
            float shX = side * wx / wsum, shZ = side * wz / wsum;
            if (shX > 0.02f) addFaceAt(P.x, P.y, true, shX, o1, o2, o3, oF1, oF2, oJoint, oStreak, eased, face, joint, stain);
            if (shZ > 0.02f) addFaceAt(P.z, P.y, false, shZ, o1, o2, o3, oF1, oF2, oJoint, oStreak, eased, face, joint, stain);
        }
        if (side < 0.99f) {
            float sh = 1.0f - side;
            float3 sw = farNoiseBoth(float2(P.x / 6.1f, P.z / 4.3f) + 2.9f) * (o2 * 0.5f);
            float3 ch = farNoiseBoth(float2(P.x / 2.6f, P.z / 3.1f) + 3.3f) * (o3 * 0.1f);
            face += float4(sw.x + ch.x + 0.4f, sw.y / 6.1f + ch.y / 2.6f, 0.0f, sw.z / 4.3f + ch.z / 3.1f) * sh;
        }

        /* Sample GPU-baked crag albedo, height & fine grain normal at POM-displaced `at` */
        float4 m1 = (float4)0.0f, m2 = (float4)0.0f;
        float3 grainy = (float3)0.0f;
        if (tw.x > 0.0f) {
            m2 += cragMap.SampleGrad(sWrap, at.zy * K2 + 0.37f, dPx.zy * K2, dPy.zy * K2) * tw.x;
            float3 gn = cragNorm.SampleGrad(sWrap, at.zy * K2 + 0.37f, dPx.zy * K2, dPy.zy * K2).xyz * 2.0f - 1.0f;
            float2 tl = (gn.xy / max(gn.z, 0.25f)) * (0.16f * K2 * 512.0f / 24.0f);
            grainy += float3(0.0f, tl.y, tl.x) * tw.x;
        }
        if (tw.y > 0.0f) {
            m2 += cragMap.SampleGrad(sWrap, at.xz * K2 + 0.37f, dPx.xz * K2, dPy.xz * K2) * tw.y;
            float3 gn = cragNorm.SampleGrad(sWrap, at.xz * K2 + 0.37f, dPx.xz * K2, dPy.xz * K2).xyz * 2.0f - 1.0f;
            float2 tl = (gn.xy / max(gn.z, 0.25f)) * (0.16f * K2 * 512.0f / 24.0f);
            grainy += float3(tl.x, 0.0f, tl.y) * tw.y;
        }
        if (tw.z > 0.0f) {
            m2 += cragMap.SampleGrad(sWrap, at.xy * K2 + 0.37f, dPx.xy * K2, dPy.xy * K2) * tw.z;
            float3 gn = cragNorm.SampleGrad(sWrap, at.xy * K2 + 0.37f, dPx.xy * K2, dPy.xy * K2).xyz * 2.0f - 1.0f;
            float2 tl = (gn.xy / max(gn.z, 0.25f)) * (0.16f * K2 * 512.0f / 24.0f);
            grainy += float3(tl.x, tl.y, 0.0f) * tw.z;
        }

        float dGrad = max(grain * 1.5f, 0.03f);
        float3 ahead = (float3)0.0f;
        [loop] for (int two = 0; two < 2; two++) {
            float much = two ? share2 : 1.0f - share2;
            if (much > 0.004f) {
                float3 from = two ? partB : partA, F = at + from;
                if (tw.x > 0.0f) m1 += cragMap.SampleGrad(sWrap, F.zy * K1, dPx.zy * K1, dPy.zy * K1) * (tw.x * much);
                if (tw.y > 0.0f) m1 += cragMap.SampleGrad(sWrap, F.xz * K1, dPx.xz * K1, dPy.xz * K1) * (tw.y * much);
                if (tw.z > 0.0f) m1 += cragMap.SampleGrad(sWrap, F.xy * K1, dPx.xy * K1, dPy.xy * K1) * (tw.z * much);
                ahead += float3(stands(at + float3(dGrad, 0, 0), from, tw, lod1, ledged, waver, tread), stands(at + float3(0, dGrad, 0), from, tw, lod1, ledged, waver, tread), stands(at + float3(0, 0, dGrad), from, tw, lod1, ledged, waver, tread)) * much;
            }
        }
        float h0 = m1.a * (1.0f - ledged) + ledgeAt(at, waver, tread) * ledged;
        float seen = fade(0.3f, 1.0f, grain);
        float3 gVec = (ahead - h0) / dGrad;
        float3 shaped = normalize(tn - (gVec - tn * dot(gVec, tn)) * (broken * DEPTH * 1.4f * seen));
        float3 underN = normalize(n0 + (normalize(shaped + grainy) - tn));

        float3 upFace = normalize(float3(0.0f, 1.0f, 0.0f) - n0 * n0.y + float3(0.0f, 0.0001f, 0.0f));
        float3 faced = float3(face.y, 0.0f, face.w) + upFace * (face.z * upFace.y);
        faced *= lerp(1.0f, weight, side);
        float3 through = (rise - underN * dot(rise, underN)) * weight;
        cragNormal = normalize(underN - (faced + through) * STRENGTH);

        cragCavity = lerp(1.0f, lerp(0.70f, 1.12f, smoothstep(0.05f, 1.2f, face.x + high)), weight * 0.9f)
                   * lerp(1.0f, lerp(0.42f, 1.12f, smoothstep(0.10f, 0.62f, h0)), seen);

        cragCol = rockBase * tone * (1.0f - stain * 0.2f) * (1.0f - joint * 0.4f);
        cragCol *= lerp((float3)1.0f, lerp(m1.rgb, m2.rgb, 0.35f) * 1.4f, lerp(0.5f, 1.0f, seen));
        cragCol *= lerp(0.86f, 1.05f, smoothstep(0.2f, 0.7f, m2.a));
        cragCol *= lerp(1.0f, cragCavity, 0.3f);

        /* Snow dust lodged on upward-facing rock ledges & block tops */
        float lodged = smoothstep(0.20f, 0.42f, cragNormal.y - underN.y) * smoothstep(0.3f, 0.85f, side)
                     * weight * smoothstep(0.3f, 0.5f, h0)
                     * smoothstep(0.44f, 0.62f, farNoise(float2(along / 5.3f, P.y / 3.1f) + 13.9f) * 0.5f + farNoise(float2(along / 23.0f, P.y / 14.0f) + 27.1f) * 0.5f);
        cragCol = lerp(cragCol, SNOW_COL * 0.93f, lodged * 0.9f);
        cragRough = lerp(0.95f, 0.70f, lodged);
    }

    /* ---------------- Groomed Piste Lanes (4.8m), Pass Seams, Edge Berms & Skied Wear ---------------- */
    /* (By the run's own line, not from the world's origin along the way there, where a hair's turn threw the lanes metres aside.) */
    float acrossP = IN.groomWay.y, alongP = IN.groomWay.z;
    float2 gxz = ddx(at0), gyz = ddy(at0);
    float cdx = ddx(acrossP), cdy = ddy(acrossP);
    float turnedBy = gxz.x * gyz.y - gxz.y * gyz.x;
    float2 across = normalize(float2(cdx * gyz.y - cdy * gxz.y, cdy * gxz.x - cdx * gyz.x) * (turnedBy < 0.0f ? -1.0f : 1.0f) + float2(1e-9f, 0.0f));
    float lanePos = acrossP / 4.8f;
    float lane = farHash(float2(floor(lanePos), 7.0f));
    float ridgePos = acrossP / 0.06f;
    float ridgeSeen = 1.0f - smoothstep(0.08f, 0.22f, fwidth(ridgePos));
    float seamFade = (1.0f - smoothstep(0.03f, 0.14f, fwidth(lanePos))) * groomed;
    float seamX = (frac(lanePos + 0.5f) - 0.5f) / 0.026f;
    float seamBell = exp(-seamX * seamX) * seamFade;
    float seamSlope = clamp(-seamX * exp(-seamX * seamX), -0.45f, 0.45f) * 0.24f * seamFade;

    float skiedNoise = farNoise(float2(acrossP * 1.35f + sin(alongP * 0.04f) * 1.2f, alongP * 0.075f) + 19.3f) * 0.65f
                     + farNoise(float2(acrossP * 3.1f, alongP * 0.19f) + 7.1f) * 0.35f;
    float skiedWear = smoothstep(0.42f, 0.78f, skiedNoise) * smoothstep(0.60f, 0.92f, groomed);
    float cordAmp = 1.0f - skiedWear * 0.45f;
    float ridges = sin(frac(ridgePos) * 6.2831853f) * ridgeSeen * cordAmp;

    float edgeZone = smoothstep(0.05f, 0.45f, groomed) * smoothstep(0.95f, 0.45f, groomed);
    float edgeFade = edgeZone * (1.0f - smoothstep(18.0f, 75.0f, farDist));
    float bermH = 0.5f;
    float2 bermGrad = (float2)0.0f;
    if (edgeFade > 0.005f) {
        float3 cA = farNoiseBoth(at0 * 2.1f + 3.7f);
        float3 cB = farNoiseBoth(at0 * 5.2f + 11.3f);
        bermH = cA.x * 0.65f + cB.x * 0.35f;
        bermGrad = cA.yz * (2.1f * 0.65f * 0.14f) + cB.yz * (5.2f * 0.35f * 0.06f);
    }
    float bermAo = lerp(1.0f, lerp(0.89f, 1.05f, bermH), edgeFade);

    float3 pisteTint = (float3)(lane * 0.05f + 0.975f + ridges * 0.015f)
                     * lerp((float3)1.0f, float3(0.94f, 0.97f, 1.02f), skiedWear * 0.55f);
    float3 snowCol = SNOW_COL * lerp(0.94f, 1.04f, macro) * lerp((float3)1.0f, pisteTint, groomed);

    /* Distant Voronoi tree-canopy crowns on forested mountain flanks (`farCrowns` from `makeFarMaterial`) */
    float farWood = IN.forestCov * (1.0f - groomed) * smoothstep(340.0f, 760.0f, farDist);
    float3 crownTilt = (float3)0.0f;
    if (farWood > 0.01f) {
        float4 cr = farCrowns(at0 / 9.5f);
        float standing = step(frac(cr.w * 91.3f), farWood * 1.15f) * smoothstep(0.0f, 0.28f, cr.x);
        float3 canopyBase = lerp(float3(0.11f, 0.19f, 0.15f), float3(0.19f, 0.28f, 0.22f), cr.w);
        float3 canopyLit  = lerp(canopyBase, SNOW_COL * 0.88f, smoothstep(0.35f, 0.85f, cr.x) * 0.65f);
        float crownAO = lerp(0.48f, 1.05f, cr.x);
        snowCol = lerp(snowCol, canopyLit * crownAO, farWood * lerp(0.48f, 0.85f, standing));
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
    float2 drifted = (float2)0.0f;
    if (snowCover > 0.01f && farDist < 95.0f && groomed < 0.98f) {
        /* `sasScale` is the function above, given `windQ0` */
        float3 sMacro = sasScale(0.16f, 0.24f, windQ0);
        float3 sMid   = sasScale(0.88f, 0.11f, windQ0);
        float2 fineMicro = farNoiseSlope(turned * 4.6f) * (0.032f * (1.0f - smoothstep(3.0f, 11.0f, farDist)));
        float fadeSas = 1.0f - smoothstep(22.0f, 95.0f, farDist);
        sasH = lerp(0.5f, sMacro.x * 0.62f + sMid.x * 0.38f, fadeSas);
        drifted = (sMacro.yz + sMid.yz) * fadeSas + fineMicro;
    }

    float crust = smoothstep(0.36f, 0.74f, macro * 0.55f + mid * 0.25f + sasH * 0.20f);
    float3 snowTint = lerp(float3(1.01f, 1.01f, 1.00f), float3(0.95f, 0.98f, 1.03f), crust * (1.0f - groomed));
    float sasAo = lerp(1.0f, lerp(0.90f, 1.04f, smoothstep(0.18f, 0.82f, sasH)), 1.0f - smoothstep(22.0f, 95.0f, farDist));
    float cordAo = lerp(0.96f, 1.02f, ridges * 0.5f + 0.5f) * (1.0f - seamBell * 0.055f);
    float driftAo = lerp(sasAo, cordAo, groomed) * bermAo;

    float2 cordTilt = across * (cos(frac(ridgePos) * 6.2831853f) * 0.14f * ridgeSeen * cordAmp + seamSlope);
    float2 snowTilt = lerp(drifted, cordTilt, groomed) + bermGrad * edgeFade;

    /* Cliff-foot talus / scree aprons: clustered frost-shattered cobbles confined to steep (>=40 deg) talus fans */
    float talusPatch = farNoise(turned * 0.09f + 4.1f) * 0.60f + (1.0f - drift) * 0.40f;
    float screeBand = smoothstep(0.77f, 0.66f, up) * smoothstep(0.50f, 0.62f, up)
                    * (1.0f - smoothstep(0.0f, 0.08f, groomed)) * smoothstep(0.15f, 0.45f, snowCover)
                    * smoothstep(0.54f, 0.78f, talusPatch);
    float screeAmt = 0.0f, screeTone = 0.5f;
    float2 screeGrad = (float2)0.0f;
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
    float3 screeCol = float3(0.32f, 0.33f, 0.35f) * lerp(0.75f, 1.18f, screeTone);
    float screeLip = 1.0f - screeAmt * (1.0f - screeAmt) * 0.32f;

    float3 snowWithScree = lerp(snowCol * snowTint * lerp(1.0f, driftAo, 0.45f), screeCol, screeAmt) * screeLip;
    float3 albedo = lerp(cragCol, snowWithScree, snowCover) * lipAo;

    /* Perturb snow normal cleanly in world XZ (including scree cobbles & distant 3D tree crowns) */
    float3 snowBaseN = normalize(snowOnto + float3(-snowTilt.x, 0.0f, -snowTilt.y) * 0.70f + crownTilt);
    float3 screeN    = normalize(n0 - float3(screeGrad.x, 0.0f, screeGrad.y) * 0.55f);
    float3 snowN     = normalize(lerp(snowBaseN, screeN, screeAmt));
    float3 N = normalize(lerp(cragNormal, snowN, snowCover));

    if (u.flags.x > 0.5f) {
        albedo = lerp(albedo * 0.38f, lodHeatmapColor(IN.lodLevel, IN.morphK), 0.65f);
    }

    /* ---------------- Lighting: Sun + PCF + Ridge + Clouds + Bounce + Snow SSS + Glints ---------------- */
    float pcfShadow = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(at0, u.camPosTime.w, u.fxFlags.y);
    float lowSun    = smoothstep(0.62f, 0.18f, L.y);
    float sasOcc    = clamp((1.0f - sasH) * 0.55f + max(dot(n0, L) - dot(snowN, L), 0.0f) * 1.4f, 0.0f, 1.0f);
    float cordOcc   = clamp(max(-dot(float3(cordTilt.x, 0.0f, cordTilt.y), L), 0.0f) * 0.65f * ridgeSeen, 0.0f, 1.0f);
    float microSun  = 1.0f - lowSun * lerp(sasOcc, cordOcc, groomed) * 0.24f;
    float rockSun   = lerp(cragSun, microSun, snowCover);
    float sunVis    = min(pcfShadow, IN.ridgeLit) * cloudLit * rockSun;

    float ndl = dot(N, L);
    float directDiff = max(ndl, 0.0f);

    /* The browser's sun, and the sky's and the snow's light as its snow and rock keep them (`BrowserLight`) */
    BrowserLight bl = browserLightOf(u);
    float gullyAo = 1.0f - max(IN.hollow, 0.0f) * 0.20f;
    float3 irradiance = landSkyLight(bl, N.y)
                      * lerp(lerp(1.0f, cragCavity, 0.8f), driftAo * screeLip * gullyAo, snowCover) * lipAo;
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
    float pisteRough = lerp(lerp(0.58f, 0.42f, skiedWear), 0.84f, edgeZone * 0.70f);
    float snowRough = lerp(lerp(lerp(0.76f, 0.44f, crust), pisteRough, groomed), 0.93f, screeAmt);
    float rough = lerp(cragRough, snowRough, snowCover);
    float specExp = lerp(10.0f, 64.0f, 1.0f - rough);
    float spec = pow(max(dot(N, H), 0.0f), specExp) * lerp(0.12f, lerp(0.42f, 0.14f, screeAmt), snowCover) * sunVis;
    float3 glint = computeSnowGlint(P, N, L, V, farDist, lerp(lerp(0.56f, 0.30f, crust), 0.28f, groomed) * (1.0f - screeAmt) * snowCover, ultra) * glintSun(sunVis);

    /* (A grain's flash is of the sun's own light, not of it divided by pi as a matt surface takes it: `glintFlash`.) */
    float3 lampDiff = (float3)0.0f;
    float3 lampSpec = (float3)0.0f;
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
        float3 invertTint = lerp((float3)1.0f, float3(0.86f, 0.90f, 1.18f), fk * u.foldFx.y);
        lit *= invertTint;
        lit += float3(0.32f, 0.88f, 1.35f) * band * u.foldFx.x * 2.8f;
    }

    lit = applyAlpineFog(lit, P, u);
    return float4(maybeToneMap(lit, u), 1.0f);
}
