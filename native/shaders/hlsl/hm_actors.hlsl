#include "hm_common.hlsli"

/*
 * Grand Horse Mountain — Direct3D 11 shaders (Windows): the shared prop fragment, the skinned skier and its
 * ghost, the foes and the dynamic props. A translation of `native/shaders/terrain.metal` from `prop_fragment`
 * up to `OrbOut`, kept function for function with it; `README.md` beside this file has the rules.
 *
 * HLSL keeps `in` and `out` as words of its own, so a stage's input is `input` here and what it returns `output`.
 */

/* Also drawn after `pole_vertex`, `static_vertex` and `kicker_flag_vertex` (`hm_world.hlsl`), `skier_vertex`,
 * `foe_vertex` and `dyn_prop_vertex`: all of them give `PropOut`. Metal's `u [[buffer(1)]]` is `u` (b0) and its
 * `shadowMap [[texture(7)]]` the global `shadowMap` (t7). */
float4 prop_fragment(PropOut input) : SV_Target {
    /* Walkable interior roof cutaway (`seeThrough.room` in `slopeVillage.ts`) */
    if (u.roomCut.z > 0.5f) {
        float2 dRoom = input.worldPos.xz - u.roomCut.xy;
        if (dot(dRoom, dRoom) < u.roomCut.z * u.roomCut.z && input.worldPos.y > u.roomCut.w) {
            discard;
        }
    }

    float3 N = normalize(input.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 V = normalize(u.camPosTime.xyz - input.worldPos);
    bool ultra = (u.matParams.z > 0.5f);

    float pcf = sampleSunShadow(shadowMap, u.shadowVP, input.worldPos, N, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(input.worldPos.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis = min(pcf, input.ridgeLit) * cloudLit;

    /* Exact `slopeSplatter.ts` organic ragged blood-blot + satellite droplets cutout (`emissive < -0.5f`)! */
    bool isSplatter = (input.emissive < -0.5f);
    if (isSplatter) {
        float2 p = input.localXZ;
        float r = length(p);
        float ang = atan2(p.y, p.x);
        float seed = frac(sin(dot(floor(input.worldPos.xz * 2.0f), float2(12.9898f, 78.233f))) * 43758.5453f) * 6.283f;
        float ragged = 0.26f + 0.07f * sin(ang * 5.0f + seed) + 0.05f * cos(ang * 9.0f - seed * 1.7f) + 0.03f * sin(ang * 13.0f + seed * 2.3f);
        bool hit = (r < ragged);
        if (!hit && r < 0.49f) {
            for (int k = 0; k < 8; k++) {
                float fk = float(k);
                float a = seed + fk * 0.7854f + 0.35f * sin(fk * 3.7f + seed);
                float d = 0.29f + 0.14f * frac(sin(fk * 19.3f + seed) * 437.5f);
                float sr = 0.025f + 0.030f * frac(cos(fk * 27.1f + seed) * 231.7f);
                if (length(p - float2(cos(a), sin(a)) * d) < sr) { hit = true; break; }
            }
        }
        if (!hit) discard;
    }

    /* Rich procedural architectural materials (`brick.ts`, `builtMaterials.ts`, `buildings.ts`)! */
    float3 baseCol = input.color;
    bool isSnowProp = false;
    float dungWet = 0.0f;
    float dungDamp = 0.0f;
    if (!isSplatter) {
        float3 gp = input.worldPos;
        if (input.emissive > 0.55f && baseCol.r > 0.72f && baseCol.g > 0.45f && baseCol.b < 0.65f && abs(N.y) < 0.45f) {
            /* Warm mullioned cottage window (`buildings.ts`): dark timber cross muntin bars + warm hearth glow! */
            float wx = (abs(N.x) > abs(N.z)) ? gp.z : gp.x;
            float2 wuv = frac(float2(wx * 1.45f, gp.y * 1.35f));
            float frame = step(0.08f, wuv.x) * step(wuv.x, 0.92f) * step(0.08f, wuv.y) * step(wuv.y, 0.92f);
            float mullX = smoothstep(0.03f, 0.055f, abs(wuv.x - 0.5f));
            float mullY = smoothstep(0.03f, 0.055f, abs(wuv.y - 0.5f));
            float pane  = frame * mullX * mullY;
            float flicker = 0.92f + 0.08f * sin(u.camPosTime.w * 4.3f + floor(gp.x) * 3.1f + floor(gp.z) * 5.7f);
            float warmGrad = lerp(1.18f, 0.78f, wuv.y);
            baseCol = lerp(float3(0.14f, 0.10f, 0.07f), baseCol * warmGrad * flicker, pane);
        } else if (input.emissive < 0.15f) {
            float wallU = (abs(N.x) > abs(N.z)) ? gp.z : gp.x;
            float sat = max(baseCol.r, max(baseCol.g, baseCol.b)) - min(baseCol.r, min(baseCol.g, baseCol.b));
            if (u.wxParams.w < 0.5f && sat < 0.08f && baseCol.r > 0.78f) {
                /* Snow-draped mound cap / roof snow matching terrain snow palette cleanly */
                isSnowProp = true;
                float sGrain = farNoise(gp.xz * 1.6f) * 0.6f + farNoise(gp.xz * 5.2f) * 0.4f;
                float2 sSlope = farNoiseSlope(gp.xz * 0.75f) * 0.16f + farNoiseSlope(gp.xz * 2.4f) * 0.06f;
                N = normalize(N - float3(sSlope.x, 0.0f, sSlope.y));
                baseCol = float3(0.79f, 0.83f, 0.90f) * lerp(0.95f, 1.04f, sGrain);
            } else if (u.wxParams.w < 0.5f && abs(N.y) < 0.35f && baseCol.r > baseCol.b + 0.06f && baseCol.r < 0.65f) {
                /* Warm horizontal Alpine timber logs & chinking (`builtMaterials.ts`) */
                float logRow = frac(gp.y * 3.4f);
                float seam = smoothstep(0.0f, 0.10f, logRow) * smoothstep(1.0f, 0.90f, logRow);
                float grain = farNoise(float2(wallU * 2.4f, gp.y * 16.0f));
                float roundShade = 0.86f + 0.22f * sin(logRow * 3.14159f);
                baseCol *= lerp(0.58f, roundShade * (0.90f + 0.20f * grain), seam);
            } else if (abs(N.y) < 0.38f && sat < 0.14f && baseCol.r < 0.78f && (u.wxParams.w > 0.5f || (baseCol.r > 0.48f && baseCol.r < 0.72f))) {
                if (u.wxParams.w > 0.5f) {
                    /* Sculpted ARPG Dungeon Ashlar Masonry: deep recessed mortar, chiseled bevels, damp moss & soot */
                    float row = floor(gp.y * 2.4f);
                    float by = frac(gp.y * 2.4f);
                    float bu = wallU * 1.15f + fmod(row, 2.0f) * 0.5f;
                    float bx = frac(bu);
                    float mortar = smoothstep(0.03f, 0.085f, bx) * smoothstep(0.97f, 0.915f, bx)
                                 * smoothstep(0.05f, 0.12f, by)  * smoothstep(0.95f, 0.88f, by);
                    float blockHash = farHash(float2(floor(bu), row));
                    float pit = farNoise(float2(wallU * 9.0f, gp.y * 9.0f));
                    float bevelEdge = min(min(bx, 1.0f - bx), min(by, 1.0f - by));
                    float bevelHi = smoothstep(0.06f, 0.12f, bevelEdge) * (1.0f - smoothstep(0.12f, 0.22f, bevelEdge));
                    float3 blockTint = lerp(float3(0.88f, 0.88f, 0.92f), float3(1.12f, 0.98f, 0.86f), blockHash);
                    float3 stoneCol = baseCol * blockTint * (0.78f + 0.34f * blockHash) * (0.90f + 0.20f * pit) * (1.0f + bevelHi * 0.14f);
                    baseCol = lerp(baseCol * 0.22f, stoneCol, mortar);
                    float footDamp = smoothstep(0.95f, 0.0f, gp.y);
                    float wallMoss = footDamp * smoothstep(0.52f, 0.76f, farNoise(float2(wallU * 0.65f, gp.y * 0.8f) + 3.1f));
                    baseCol = lerp(baseCol * (1.0f - footDamp * 0.42f), float3(0.11f, 0.16f, 0.09f), wallMoss * 0.58f);
                    baseCol *= (1.0f - smoothstep(2.4f, 3.6f, gp.y) * 0.26f);
                    float3 tAxis = (abs(N.x) > abs(N.z)) ? float3(0.0f, 0.0f, 1.0f) : float3(1.0f, 0.0f, 0.0f);
                    float dbx = (smoothstep(0.085f, 0.03f, bx) - smoothstep(0.915f, 0.97f, bx)) * 0.45f;
                    float dby = (smoothstep(0.12f, 0.05f, by)  - smoothstep(0.88f, 0.95f, by))  * 0.45f;
                    float2 chG = farNoiseSlope(float2(wallU * 6.5f, gp.y * 6.5f)) * 0.28f;
                    N = normalize(N - tAxis * (dbx + chG.x) - float3(0.0f, dby + chG.y, 0.0f));
                } else {
                    /* Staggered running-bond stone masonry (pale village stone foundations) */
                    float row = floor(gp.y * 2.6f);
                    float by = frac(gp.y * 2.6f);
                    float bx = frac(wallU * 1.45f + fmod(row, 2.0f) * 0.5f);
                    float mortar = smoothstep(0.03f, 0.085f, bx) * smoothstep(0.97f, 0.915f, bx)
                                 * smoothstep(0.05f, 0.12f, by)  * smoothstep(0.95f, 0.88f, by);
                    float blockHash = farHash(float2(floor(wallU * 1.45f + fmod(row, 2.0f) * 0.5f), row));
                    float pit = farNoise(float2(wallU * 9.0f, gp.y * 9.0f));
                    float3 stoneCol = baseCol * (0.84f + 0.28f * blockHash) * (0.92f + 0.16f * pit);
                    baseCol = lerp(baseCol * 0.46f, stoneCol, mortar);
                }
            } else if (u.wxParams.w > 0.5f && N.y > 0.85f && sat < 0.14f) {
                /* Dungeon sculpted flagstones with deep dark seams, bevel edges & wet puddles */
                float2 tc = gp.xz * 0.52f;
                float2 fl = frac(tc);
                float2 cell = floor(tc);
                float seam = smoothstep(0.025f, 0.065f, fl.x) * smoothstep(0.975f, 0.935f, fl.x)
                           * smoothstep(0.025f, 0.065f, fl.y) * smoothstep(0.975f, 0.935f, fl.y);
                float hsh = farHash(cell);
                float grain = farNoise(gp.xz * 4.2f);
                float3 tileTint = lerp(float3(0.86f, 0.88f, 0.94f), float3(1.12f, 0.98f, 0.85f), frac(hsh * 7.31f));
                baseCol *= lerp(0.24f, tileTint * (0.78f + 0.34f * hsh) * (0.90f + 0.20f * grain), seam);
                float moist = fbm3(gp.xz * 0.18f + 1.7f) * 0.65f + farNoise(gp.xz * 0.42f + 4.3f) * 0.35f;
                dungWet  = smoothstep(0.54f, 0.74f, moist);
                dungDamp = smoothstep(0.42f, 0.64f, moist);
                baseCol *= (1.0f - dungWet * 0.38f);
                float2 bevelG = float2(smoothstep(0.065f, 0.025f, fl.x) - smoothstep(0.935f, 0.975f, fl.x),
                                       smoothstep(0.065f, 0.025f, fl.y) - smoothstep(0.935f, 0.975f, fl.y)) * 0.32f;
                float2 fG = farNoiseSlope(gp.xz * 5.2f) * 0.20f;
                float3 dryN = normalize(N - float3(bevelG.x + fG.x, 0.0f, bevelG.y + fG.y));
                N = normalize(lerp(dryN, float3(0.0f, 1.0f, 0.0f), dungWet * 0.92f));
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
                float shY = frac(gp.y * 4.2f);
                float shX = frac((gp.x - gp.z) * 3.0f + fmod(shRow, 2.0f) * 0.5f);
                float edge = smoothstep(0.04f, 0.10f, shY) * smoothstep(0.04f, 0.10f, shX);
                float tone = 0.86f + 0.20f * farHash(float2(floor((gp.x - gp.z) * 3.0f), shRow));
                baseCol *= lerp(0.66f, tone, edge);
            } else if (N.y > 0.85f && baseCol.r > baseCol.b + 0.05f && baseCol.r < 0.70f) {
                /* Polished wooden interior floor planks */
                float pl = frac(gp.x * 4.2f);
                float seam = smoothstep(0.02f, 0.07f, pl) * smoothstep(0.98f, 0.93f, pl);
                float wg = farNoise(float2(gp.x * 14.0f, gp.z * 2.2f));
                baseCol *= lerp(0.62f, 0.90f + 0.22f * wg, seam);
            } else {
                float plank = farNoise(float2(gp.x * 1.4f + gp.z * 1.4f, gp.y * 6.5f));
                float masonry = farNoise(float2(gp.x * 2.8f - gp.z * 2.2f, gp.y * 3.1f + 4.3f));
                baseCol *= lerp(0.92f, 1.08f, plank * 0.55f + masonry * 0.45f);
            }
        }
    }

    float wxOver  = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float wxWhite = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float sunDim  = lerp(lerp(1.0f, 0.30f, wxOver), 0.12f, wxWhite);
    float skyBoost = lerp(lerp(1.0f, 1.45f, wxOver), 1.62f, wxWhite);

    float ndlRaw = dot(N, L);
    float ndl = max(ndlRaw, 0.0f);
    float3 hemi = lerp(lerp(float3(0.30f, 0.36f, 0.48f) * skyBoost, float3(0.04f, 0.06f, 0.12f), u.wxParams.x),
                       lerp(lerp(float3(0.42f, 0.56f, 0.80f), float3(0.58f, 0.62f, 0.68f), wxOver) * skyBoost, float3(0.08f, 0.13f, 0.24f), u.wxParams.x),
                       N.y * 0.5f + 0.5f);
    float3 sunCol = lerp(float3(1.24f, 1.12f, 0.96f) * sunDim, float3(0.18f, 0.28f, 0.48f), u.wxParams.x);
    if (isSnowProp) {
        float3 daySkyAmb = lerp(float3(0.32f, 0.45f, 0.78f), float3(0.56f, 0.60f, 0.66f), wxOver) * skyBoost;
        float3 skyColor = lerp(daySkyAmb, float3(0.05f, 0.09f, 0.20f), u.wxParams.x);
        float3 snowBounce = lerp(float3(0.44f, 0.48f, 0.56f) * lerp(1.0f, 1.2f, wxOver), float3(0.04f, 0.07f, 0.14f), u.wxParams.x)
                          * clamp(0.5f - N.y * 0.5f, 0.0f, 1.0f) * 0.90f;
        hemi = lerp(lerp(float3(0.24f, 0.33f, 0.54f) * skyBoost, float3(0.025f, 0.045f, 0.09f), u.wxParams.x), skyColor, N.y * 0.5f + 0.5f) + snowBounce;
        sunCol = lerp(float3(1.52f, 1.40f, 1.24f) * sunDim, float3(0.18f, 0.28f, 0.48f), u.wxParams.x);
    }
    if (u.wxParams.w > 0.5f) {
        /* Atmospheric ARPG dungeon lighting: deep twilight-indigo cavern fill + warm flickering multi-torch pools */
        hemi = lerp(float3(0.032f, 0.044f, 0.075f), float3(0.055f, 0.078f, 0.130f), N.y * 0.5f + 0.5f);
        sunCol = float3(0.045f, 0.055f, 0.085f);
    }

    float3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0f), isSplatter ? 54.0f : 28.0f) * (isSplatter ? 0.48f : (isSnowProp ? 0.34f : 0.14f)) * sunVis;
    float3 sss = (float3)0.0f;
    float3 glint = (float3)0.0f;
    if (isSnowProp) {
        float wrap = max(max(ndlRaw + 0.24f, 0.0f) / 1.24f - ndl, 0.0f);
        float rim  = pow(max(dot(-V, L), 0.0f), 3.0f) * pow(1.0f - max(dot(N, V), 0.0f), 2.0f);
        float sheen = pow(1.0f - max(dot(N, V), 0.0f), 3.2f) * ndl * 0.22f;
        sss = (float3(0.68f, 0.84f, 1.0f) * (wrap * 0.26f)
             + float3(1.0f, 0.96f, 0.90f) * (rim * 0.34f)
             + float3(0.95f, 0.98f, 1.00f) * sheen) * sunVis;
        float dist = length(u.camPosTime.xyz - input.worldPos);
        glint = computeSnowGlint(input.worldPos, N, L, V, dist, 0.32f, ultra) * sunVis;
    }

    float3 lit;
    if (u.wxParams.w > 0.5f) {
        float3 dungDiff = (float3)0.0f;
        float3 dungSpec = (float3)0.0f;
        float specExp = lerp(lerp(20.0f, 44.0f, dungDamp), 96.0f, dungWet);
        float specAmt = lerp(lerp(0.14f, 0.32f, dungDamp), 0.88f, dungWet);
        /* Live specular glint from the explorer's carried lantern onto wet flagstones */
        if (u.wxParams.z > 0.05f) {
            float3 lVec = u.torchPos.xyz - input.worldPos;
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
            float3 lv = u.dungeonLights[li].xyz - input.worldPos;
            float d2 = dot(lv, lv);
            if (d2 > 240.0f) continue;
            float dist = sqrt(max(d2, 1e-4f));
            float3 ld = lv / dist;
            float att = (1.0f / (1.0f + 0.095f * d2)) * (1.0f - smoothstep(10.5f, 15.5f, dist));
            float flick = 0.90f + 0.06f * sin(u.camPosTime.w * 7.3f + float(li) * 1.7f) + 0.04f * sin(u.camPosTime.w * 17.9f + float(li) * 3.1f);
            float3 lc = (pw > 0.0f) ? float3(1.65f, 0.96f, 0.38f) : float3(0.38f, 0.92f, 1.35f);
            float ndl_i = max(dot(N, ld), 0.10f);
            float k = abs(pw) * att * flick;
            dungDiff += lc * (ndl_i * k);
            float3 h_i = normalize(ld + V);
            dungSpec += lc * (pow(max(dot(N, h_i), 0.0f), specExp) * specAmt * k);
        }
        lit = baseCol * (hemi * 0.75f + sunCol * (ndl * 0.55f) + evalTorchLight(input.worldPos, N, u) + dungDiff)
            + sunCol * (spec * 0.35f) + dungSpec;
    } else {
        lit = baseCol * (hemi * 0.70f + sunCol * (ndl * sunVis * 1.02f + sss) + evalTorchLight(input.worldPos, N, u)) + sunCol * (spec + glint);
    }
    /* Warm glowing chalet windows, torches, flames, lightning beams, tracers & weapons shine brightly into HDR bloom! */
    float posEm = max(0.0f, input.emissive);
    lit += input.color * posEm * (1.55f + u.wxParams.x * 2.4f);

    if (u.wxParams.w < 0.5f) {
        lit = applyAlpineFog(lit, input.worldPos, u.camPosTime.xyz, L, u.flags.y, u.flags.z, u.fxFlags.w, u.wxParams.x, u.wxParams.y);
    } else {
        float dd = length(input.worldPos - u.camPosTime.xyz);
        lit = lerp(lit, float3(0.014f, 0.018f, 0.030f), smoothstep(24.0f, 92.0f, dd));
    }
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* ---------------- 32-Bone GPU Linear-Blend Skinning + Barrel Roll + Ragdoll ---------------- */

/* Metal passes the palette in as `constant float4x4 *bones`; here it is the global `bones[32]` (b3). */
static float3 skierSkinnedTransform(SkinVertex input,
                                    SkierUniforms su,
                                    inout float3 rn) {
    int j0 = clamp(int(input.joints.x + 0.5f), 0, 31);
    int j1 = clamp(int(input.joints.y + 0.5f), 0, 31);
    float w0 = input.weights.x;
    float w1 = input.weights.y;
    float wsum = w0 + w1;
    if (wsum < 1e-4f) { w0 = 1.0f; w1 = 0.0f; } else { w0 /= wsum; w1 /= wsum; }

    float4x4 M = bones[j0] * w0 + bones[j1] * w1;
    float3 lp = mul(float4(input.pos, 1.0f), M).xyz;
    float3 ln = normalize(mul(float4(input.norm, 0.0f), M).xyz + float3(0.0f, 1e-5f, 0.0f));

    bool ragdoll = (su.extraPose.z > 0.5f);
    if (!ragdoll) {
        /* Ground 180 butter / pop ski pitch (`extraPose.w`: +9° pop, -17° nose butter, +15° tail butter) around snow contact */
        if (abs(su.extraPose.w) > 1e-4f) {
            float cp = cos(su.extraPose.w), sp = sin(su.extraPose.w);
            lp = float3(lp.x, lp.y * cp - lp.z * sp, lp.y * sp + lp.z * cp);
            ln = float3(ln.x, ln.y * cp - ln.z * sp, ln.y * sp + ln.z * cp);
        }

        /* Aerial Frontflip / Backflip + landing settle flip (`poseParams.w`) around local X */
        float cf = cos(su.poseParams.w), sf = sin(su.poseParams.w);
        float3 piv = lp - float3(0.0f, 1.0f, 0.0f);
        lp = float3(piv.x, piv.y * cf - piv.z * sf, piv.y * sf + piv.z * cf) + float3(0.0f, 1.0f, 0.0f);
        ln = float3(ln.x, ln.y * cf - ln.z * sf, ln.y * sf + ln.z * cf);

        /* Aerial Barrel Roll (`extraPose.x`) + Cork Off-Axis Tilt (`extraPose.y`) + Centripetal Carving Lean (`poseParams.x`) */
        float rollZ = su.poseParams.x + su.extraPose.x + su.extraPose.y;
        float cl = cos(rollZ), sl = sin(rollZ);
        float3 pivZ = lp - float3(0.0f, 0.85f, 0.0f);
        lp = float3(pivZ.x * cl + pivZ.y * sl, -pivZ.x * sl + pivZ.y * cl, pivZ.z) + float3(0.0f, 0.85f, 0.0f);
        ln = float3(ln.x * cl + ln.y * sl, -ln.x * sl + ln.y * cl, ln.z);
    }

    /* True 3D snow-surface slope alignment (`standAt` in `game/slope.ts`): skis & horse sit flush on every pitch & bank! */
    float ang = su.posHeading.w + su.poseParams.z;
    float3 fwdXZ = float3(sin(ang), 0.0f, cos(ang));
    float3 U = normalize(su.groundNAbsorb.xyz);
    float3 F = normalize(fwdXZ - U * dot(fwdXZ, U));
    float3 R = normalize(cross(U, F));

    rn = normalize(R * ln.x + U * ln.y + F * ln.z);
    return su.posHeading.xyz + R * lp.x + U * lp.y + F * lp.z;
}

float4 skier_shadow_vertex(SkinVertex input) : SV_Position {
    float3 dummyN;
    float3 wp = skierSkinnedTransform(input, su, dummyN);
    return mul(float4(wp, 1.0f), su.shadowVP);
}

PropOut skier_vertex(SkinVertex input) {
    float3 wn;
    float3 wp = skierSkinnedTransform(input, su, wn);
    PropOut output;
    output.worldPos = wp;
    output.position = mul(float4(wp, 1.0f), su.viewProj);
    output.worldNormal = wn;
    output.color = input.color * su.tintAlpha.rgb;
    output.emissive = max(input.emissive, (su.tintAlpha.w < 0.95f) ? 0.65f : 0.0f);
    output.ridgeLit = 1.0f;
    output.localXZ = (float2)0.0f;
    return output;
}

float4 ghost_fragment(PropOut input) : SV_Target {
    return float4(0.32f, 0.88f, 1.0f, 0.42f);
}

/* ---------------- Articulated GPU-Skinned Foes (6 Archetypes + Enemy Weapons + Ragdoll Deaths) & Threewaters NPCs ---------------- */

static float3 rotXAround(float3 p, float3 piv, float a) {
    float3 d = p - piv;
    float c = cos(a), s = sin(a);
    return piv + float3(d.x, d.y * c - d.z * s, d.y * s + d.z * c);
}
static float3 rotZAround(float3 p, float3 piv, float a) {
    float3 d = p - piv;
    float c = cos(a), s = sin(a);
    return piv + float3(d.x * c - d.y * s, d.x * s + d.y * c, d.z);
}
static float3 rotXVec(float3 v, float a) {
    float c = cos(a), s = sin(a);
    return float3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}

PropOut foe_vertex(SkinVertex input,
                   uint iid : SV_InstanceID) {
    FoeInstance f = foes[instBase + iid];
    float t = u.camPosTime.w;
    int kind = int(f.kindF + 0.5f);
    int bone = int(input.joints.x + 0.5f);
    float3 lp = input.pos;
    float3 ln = input.norm;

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

    PropOut output;
    output.worldPos = float3(f.x, f.y, f.z) + rp;
    output.position = mul(float4(output.worldPos, 1.0f), u.viewProj);
    output.worldNormal = rn;
    float3 baseCol = input.color * float3(f.r, f.g, f.b);
    baseCol = lerp(baseCol, float3(1.0f, 0.96f, 0.90f), f.hitFlash);
    output.color = baseCol;
    float bossAura = (kind == 4 && f.deadT < 0.01f) ? (0.32f + 0.12f * sin(t * 4.5f)) : ((kind == 5 && f.deadT < 0.01f) ? 0.24f : 0.0f);
    output.emissive = max(input.emissive, f.hitFlash * 0.9f + f.locked * 0.42f + bossAura);
    output.ridgeLit = 1.0f;
    output.localXZ = (float2)0.0f;
    return output;
}

/* ---------------- Dynamic Instanced 3D Props (Spectacles, Ice Spires, Arena Boosters, Blasts, Birds) ---------------- */

PropOut dyn_prop_vertex(MeshVertex input,
                        uint iid : SV_InstanceID) {
    DynPropInstance d = props[instBase + iid];
    float3 lp = input.pos * float3(d.sx, d.sy, d.sz);
    float3 ln = input.norm;

    float cp = cos(d.pitch), sp = sin(d.pitch);
    float3 p1 = float3(lp.x, lp.y * cp - lp.z * sp, lp.y * sp + lp.z * cp);
    float3 n1 = float3(ln.x, ln.y * cp - ln.z * sp, ln.y * sp + ln.z * cp);

    float cy = cos(d.yaw), sy = sin(d.yaw);
    float3 rp = float3(p1.x * cy + p1.z * sy, p1.y, -p1.x * sy + p1.z * cy);
    float3 rn = normalize(float3(n1.x * cy + n1.z * sy, n1.y, -n1.x * sy + n1.z * cy));

    PropOut output;
    output.worldPos = float3(d.x, d.y, d.z) + rp;
    output.position = mul(float4(output.worldPos, 1.0f), u.viewProj);
    output.worldNormal = rn;
    output.color = float3(d.r, d.g, d.b);
    output.emissive = d.emissive;
    output.ridgeLit = 1.0f;
    output.localXZ = input.pos.xz;
    return output;
}
