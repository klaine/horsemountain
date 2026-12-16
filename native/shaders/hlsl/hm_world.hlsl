#include "hm_common.hlsli"

/*
 * Grand Horse Mountain — Direct3D 11 shaders (Windows): lake ice, sky, trees, kickers, boulders, poles and the
 * static world.
 *
 * A translation of `native/shaders/terrain.metal` from `struct IceOut` up to `prop_fragment` (which is in
 * `hm_actors.hlsl`) into HLSL (shader model 5.0), kept function for function with it so that a change made to one
 * can be carried to the other. Read `README.md` beside this file for the rules of the translation. Metal's `in`
 * and `out` are keywords in HLSL, so a stage's input and output are `IN` and `OUT` here.
 */

struct IceOut {
    float4 position  : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float2 shoreRink : TEXCOORD1;
    float  ridgeLit  : TEXCOORD2;
};

IceOut lake_ice_vertex(IceVertex IN) {
    IceOut OUT;
    OUT.worldPos = IN.pos;
    OUT.position = mul(float4(IN.pos, 1.0f), u.viewProj);
    OUT.shoreRink = IN.shoreRink;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, IN.pos.xz);
    return OUT;
}

static float iceBubbleCluster(float2 p) {
    float2 c = floor(p);
    float2 f = frac(p);
    float seed = farHash(c + float2(19.3f, 41.7f));
    float2 ctr = float2(frac(seed * 13.7f) * 0.5f + 0.25f, frac(seed * 29.3f) * 0.5f + 0.25f);
    return smoothstep(0.22f, 0.04f, length(f - ctr)) * smoothstep(0.45f, 0.75f, seed);
}

float4 lake_ice_fragment(IceOut IN) : SV_Target {
    float3 P = IN.worldPos;
    float3 camPos = u.camPosTime.xyz;
    float3 V = normalize(camPos - P);
    float dist = length(camPos - P);
    float3 L = normalize(u.sunDirMicro.xyz);
    bool ultra = (u.matParams.z > 0.5f);

    float shore = IN.shoreRink.x;
    float rink = IN.shoreRink.y;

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

    float3 deepCol = lerp(float3(0.05f, 0.16f, 0.25f), float3(0.16f, 0.34f, 0.44f), saturate(shore * 0.85f));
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
    float sunVis    = min(pcfShadow, IN.ridgeLit) * cloudLit;

    float sunDim   = lerp(lerp(1.0f, 0.30f, wxOver), 0.12f, wxWhite);
    float skyBoost = lerp(lerp(1.0f, 1.48f, wxOver), 1.68f, wxWhite);
    float3 sunColor = lerp(float3(1.52f, 1.40f, 1.24f) * sunDim, float3(0.18f, 0.28f, 0.48f), u.wxParams.x);
    float3 daySkyAmb = lerp(float3(0.32f, 0.45f, 0.78f), float3(0.56f, 0.60f, 0.66f), wxOver) * skyBoost;
    float3 skyColor = lerp(daySkyAmb, float3(0.05f, 0.09f, 0.20f), u.wxParams.x);
    float3 irradiance = lerp(lerp(float3(0.24f, 0.33f, 0.54f) * skyBoost, float3(0.025f, 0.045f, 0.09f), u.wxParams.x), skyColor, N.y * 0.5f + 0.5f);

    float3 iceSurf = iceInterior * (1.0f - 0.15f * rinkMask) + float3(0.26f, 0.31f, 0.36f) * (skateMarks * 0.42f);
    float3 snowAlb = float3(0.92f, 0.95f, 0.99f);
    float3 albedo = lerp(iceSurf, snowAlb, snowMask);

    float directDiff = max(dot(N, L), 0.0f);
    float3 H = normalize(L + V);
    float rough = lerp(clamp(0.12f + skateMarks * 0.16f - rinkMask * 0.03f, 0.08f, 0.34f), 0.78f, snowMask);
    float spec = pow(max(dot(N, H), 0.0f), lerp(18.0f, 140.0f, 1.0f - rough)) * lerp(0.95f, 0.32f, snowMask) * sunVis;
    float3 glint = computeSnowGlint(P, N, L, V, dist, lerp(0.14f, 0.42f, snowMask), ultra) * sunVis;
    float3 torchLit = evalTorchLight(P, N, u);

    float3 lit = albedo * (irradiance * 0.72f + sunColor * (directDiff * sunVis * 1.04f) + torchLit) + sunColor * (spec + glint);
    lit = lerp(lit, skyRefl, fresnel * 0.58f * (1.0f - snowMask * 0.82f));
    lit = applyAlpineFog(lit, P, camPos, L, u.flags.y, u.flags.z, u.fxFlags.w, u.wxParams.x, u.wxParams.y);
    float alpha = smoothstep(1.0f, 0.86f, shore) * lerp(0.94f, 0.98f, snowMask);
    return float4(maybeToneMap(lit, u), alpha);
}

/* ---------------- 2. Volumetric Alpine Sky Dome + Sunlit Clouds ---------------- */

struct SkyOut {
    float4 position : SV_Position;
    float2 ndc      : TEXCOORD0;
};

SkyOut sky_vertex(uint vid : SV_VertexID) {
    float2 pos[3] = { float2(-1.0f, -1.0f), float2(3.0f, -1.0f), float2(-1.0f, 3.0f) };
    SkyOut OUT;
    OUT.position = float4(pos[vid], 0.9999f, 1.0f);
    OUT.ndc = pos[vid];
    return OUT;
}

float4 sky_fragment(SkyOut IN) : SV_Target {
    if (u.wxParams.w > 0.5f) {
        return float4(0.011f, 0.012f, 0.017f, 1.0f); /* exact browser `uUnder` cave dark backdrop */
    }
    /* Exact world ray from inverse view-projection matrix (zero horizon tilt drift on steep runs!) */
    float4 worldFar = mul(float4(IN.ndc.x, IN.ndc.y, 1.0f, 1.0f), u.invViewProj);
    float3 rd = normalize(worldFar.xyz / max(worldFar.w, 1e-5f) - u.camPosTime.xyz);
    float3 L = normalize(u.sunDirMicro.xyz);
    float nightAmt = u.wxParams.x;
    float overAmt  = max(smoothstep(0.0f, 0.45f, u.wxParams.y) * 0.9f, smoothstep(0.45f, 1.00f, u.wxParams.y));

    float3 sky = browserSkyAt(rd, L, overAmt, nightAmt, true);

    /* Exact browser high drifting sunlit clouds (`slope.ts` L788-799) */
    if (rd.y > 0.01f && overAmt < 0.98f) {
        float2 over = rd.xz / (max(rd.y, 0.03f) + 0.10f);
        float2 drift = float2(u.camPosTime.w * 0.0022f, u.camPosTime.w * 0.0010f);
        float2 cUv = over * float2(0.11f, 0.28f) + drift;
        float wisp = fbm4(cUv * 2.8f);
        float wispSun = fbm4((cUv + L.xz * 0.022f) * 2.8f);
        float cloud = smoothstep(0.42f, 0.74f, wisp) * smoothstep(0.02f, 0.16f, rd.y) * 0.56f;
        float sunEdge = saturate((wisp - wispSun) * 2.4f + 0.55f);
        float toSun = max(dot(rd, L), 0.0f);
        float silver = pow(toSun, 6.0f) * 0.55f + toSun * 0.20f;
        float3 litCloud = (lerp(float3(0.68f, 0.76f, 0.88f), float3(1.04f, 1.00f, 0.94f), sunEdge)
                        + float3(1.0f, 0.90f, 0.74f) * (silver * (1.0f - wisp * 0.6f)))
                        * lerp(1.0f, 0.07f, nightAmt);
        sky = lerp(sky, litCloud, cloud * (1.0f - overAmt));
    }

    /* Starry Alpine Night + Shimmering Aurora Borealis Ribbons (`slope.ts` L802-806) */
    if (nightAmt > 0.05f && rd.y > 0.03f) {
        float3 cut = rd * 190.0f;
        float3 sq = floor(cut);
        float own = frac(sin(dot(sq, float3(12.9898f, 78.233f, 37.719f))) * 43758.5453f);
        float star = smoothstep(0.42f, 0.12f, length(frac(cut) - 0.5f))
                   * smoothstep(0.994f, 1.0f, own) * smoothstep(0.03f, 0.22f, rd.y);
        sky += float3(0.85f, 0.90f, 1.0f) * star * nightAmt * 1.6f;

        /* Subtle Aurora Borealis curtains */
        float2 au = rd.xz / max(rd.y + 0.18f, 0.12f);
        float wave = sin(au.x * 2.2f + u.camPosTime.w * 0.35f + fbm3(au * 1.4f + u.camPosTime.w * 0.08f) * 4.0f);
        float curtain = exp(-abs(au.y - wave * 0.55f - 0.6f) * 3.2f) * smoothstep(0.08f, 0.35f, rd.y);
        float shimmer = 0.6f + 0.4f * fbm3(float2(au.x * 6.0f, u.camPosTime.w * 0.45f));
        float3 auroraCol = lerp(float3(0.10f, 0.95f, 0.58f), float3(0.55f, 0.24f, 0.95f), smoothstep(0.15f, 0.55f, rd.y));
        sky += auroraCol * curtain * shimmer * nightAmt * 0.55f;
    }
    return float4(maybeToneMap(sky, u), 1.0f);
}

/* ---------------- 3. Instanced Winter Conifer Trees (Main + Shadow Pass) ---------------- */

/* `struct PropOut` is in `hm_common.hlsli`: several files feed `prop_fragment`. */

static float3 treeWorldPos(float3 localPos, TreeInstance inst, float timeSec, inout float3 outNorm, float3 localNorm) {
    float c = cos(inst.yaw), s = sin(inst.yaw);
    float3 lp = localPos * inst.scale;
    float h2 = localPos.y * localPos.y;
    float sway = sin(timeSec * 1.6f + inst.x * 0.07f + inst.z * 0.05f) * 0.11f * h2 * inst.scale * 0.12f;
    float swayZ = cos(timeSec * 1.25f + inst.x * 0.05f - inst.z * 0.08f) * 0.06f * h2 * inst.scale * 0.12f;
    lp.x += sway + inst.lean * lp.y;
    lp.z += swayZ;
    float3 rp = float3(lp.x * c + lp.z * s, lp.y, -lp.x * s + lp.z * c);
    outNorm = normalize(float3(localNorm.x * c + localNorm.z * s, localNorm.y, -localNorm.x * s + localNorm.z * c));
    return float3(inst.x, inst.y, inst.z) + rp;
}

/* ---------------- 3a. Normal-Mapped Procedural Bark (`barkFir` & `barkPine`, `textures.ts` + `siteMaterial.ts`) ---------------- */

struct BarkOut {
    float4 position    : SV_Position;
    float3 worldPos    : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 color       : TEXCOORD2;
    float2 uv          : TEXCOORD3;
    float  openAO      : TEXCOORD4;
    float  ridgeLit    : TEXCOORD5;
};

float4 tree_shadow_vertex(FoliageVertex IN,
                          uint iid : SV_InstanceID) : SV_Position {
    float3 dummyN;
    float3 wp = treeWorldPos(IN.pos, trees[instBase + iid], u.camPosTime.w, dummyN, IN.norm);
    return mul(float4(wp, 1.0f), u.shadowVP);
}

BarkOut tree_bark_vertex(FoliageVertex IN,
                         uint iid : SV_InstanceID) {
    TreeInstance inst = trees[instBase + iid];
    float3 wn;
    float3 wp = treeWorldPos(IN.pos, inst, u.camPosTime.w, wn, IN.norm);
    BarkOut OUT;
    OUT.worldPos = wp;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldNormal = wn;
    OUT.color = IN.color;
    OUT.uv = IN.uv;
    OUT.openAO = IN.snow; /* `open` sky share from `growConifer` / `growPine` */
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    return OUT;
}

float4 tree_bark_fragment(BarkOut IN) : SV_Target {
    /* Metal's `sWrap` here (linear, mip linear, repeat, max_anisotropy(4)) is the host's `sWrapAniso`. */
    float3 P = IN.worldPos;
    float3 Ng = normalize(IN.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 V = normalize(u.camPosTime.xyz - P);
    bool ultra = (u.matParams.z > 0.5f);

    float4 bTex = barkMap.Sample(sWrapAniso, IN.uv);
    float3 bNrm = barkNorm.Sample(sWrapAniso, IN.uv).xyz * 2.0f - 1.0f;
    /* Exact `normalScale = 2.0` cotangent-frame bump perturbation (`makeSiteMaterial` in `slopeTrees.ts` L243-244) */
    float3 dp1 = ddx(P), dp2 = ddy(P);
    float2 duv1 = ddx(IN.uv), duv2 = ddy(IN.uv);
    float3 dp2perp = cross(dp2, Ng);
    float3 dp1perp = cross(Ng, dp1);
    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invMax = rsqrt(max(dot(T, T), dot(B, B)) + 1e-6f);
    float3 N = normalize(Ng + (T * invMax * bNrm.x + B * invMax * bNrm.y) * 1.65f);

    /* Baked bark albedo tinted by species bark color + subtle winter snow dusting on upper side of thick limbs */
    float3 albedo = bTex.rgb * (IN.color * 1.65f);
    float limbSnow = smoothstep(0.62f, 0.88f, Ng.y) * (0.45f + 0.55f * farNoise(P.xz * 0.85f + 2.1f)) * 0.55f;
    albedo = lerp(albedo, float3(0.80f, 0.84f, 0.90f), limbSnow);

    float sh = sampleSunShadow(shadowMap, u.shadowVP, P, Ng, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float directLit = min(sh, lerp(0.28f, 1.0f, IN.ridgeLit)) * cloudLit;
    float nightAmt = u.wxParams.x;
    float wxOver   = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float wxWhite  = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float sunDim   = lerp(lerp(1.0f, 0.30f, wxOver), 0.12f, wxWhite);
    float skyBoost = lerp(lerp(1.0f, 1.45f, wxOver), 1.62f, wxWhite);

    float open = clamp(0.32f + 0.68f * IN.openAO, 0.30f, 1.0f);
    float ndl = max(dot(N, L), 0.0f);
    float3 sunCol = lerp(float3(1.24f, 1.14f, 1.00f) * sunDim, float3(0.18f, 0.26f, 0.44f), nightAmt);
    float3 skyAmb = lerp(lerp(float3(0.40f, 0.52f, 0.72f), float3(0.56f, 0.60f, 0.66f), wxOver) * skyBoost,
                         float3(0.05f, 0.08f, 0.16f), nightAmt)
                  * (0.52f + 0.48f * max(N.y, 0.0f)) * open;
    float3 snowBounce = lerp(float3(0.28f, 0.31f, 0.36f), float3(0.03f, 0.04f, 0.06f), nightAmt)
                      * max(-N.y, 0.0f) * 0.45f * open;

    /* Matte bark (`matt: true`, high roughness `bTex.a`): zero glossy sky-mirror reflection */
    float3 lit = albedo * (skyAmb + snowBounce + sunCol * (ndl * directLit * 1.15f))
               + albedo * evalTorchLight(P, N, u);
    lit = applyAlpineFog(lit, P, u.camPosTime.xyz, L, u.flags.y, u.flags.z,
                         u.fxFlags.w, nightAmt, u.wxParams.y);
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* ---------------- 3b. Conifer 3D `boughSprig` & Needle/Pine Cards (`planting.ts` + `vegetation.ts` + `slopeTrees.ts`) ---------------- */

struct FoliageShadowOut {
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

struct FoliageOut {
    float4 position    : SV_Position;
    float3 worldPos    : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 color       : TEXCOORD2;
    float2 uv          : TEXCOORD3;
    float  faceUp      : TEXCOORD4;
    float  ridgeLit    : TEXCOORD5;
};

FoliageShadowOut tree_foliage_shadow_vertex(FoliageVertex IN,
                                            uint iid : SV_InstanceID) {
    float3 dummyN;
    float3 wp = treeWorldPos(IN.pos, trees[instBase + iid], u.camPosTime.w, dummyN, IN.norm);
    FoliageShadowOut OUT;
    OUT.position = mul(float4(wp, 1.0f), u.shadowVP);
    OUT.uv = IN.uv;
    return OUT;
}

void tree_foliage_shadow_fragment(FoliageShadowOut IN) {
    /* Metal's `s` here (linear, mip linear, clamp_to_edge) is the host's `sClampMip`. */
    float a = coniferAtlas.Sample(sClampMip, IN.uv).a;
    if (a < 0.34f) discard;
}

FoliageOut tree_foliage_vertex(FoliageVertex IN,
                               uint iid : SV_InstanceID) {
    TreeInstance inst = trees[instBase + iid];
    float3 wn;
    float3 wp = treeWorldPos(IN.pos, inst, u.camPosTime.w, wn, IN.norm);
    /* Fine per-bough wind flutter matching `vegetation.ts` */
    float flutter = sin(u.camPosTime.w * 2.4f + wp.x * 0.55f + wp.z * 0.48f + wp.y * 0.3f) * 0.032f * max(IN.pos.y, 0.0f);
    wp.x += flutter;
    wp.y += flutter * 0.35f;

    /* Per-tree hue variation on evergreen needles (`leafOf` in `slopeTrees.ts` L137) */
    float3 treeVar = lerp(float3(0.86f, 0.93f, 0.88f), float3(1.12f, 1.07f, 0.95f), inst.tint);

    FoliageOut OUT;
    OUT.worldPos = wp;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldNormal = wn;
    OUT.color = IN.color * treeVar;
    OUT.uv = IN.uv;
    OUT.faceUp = IN.snow; /* Upward card alignment `faceUp` for exact world-space snow pillow calculation! */
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    return OUT;
}

float4 tree_foliage_fragment(FoliageOut IN,
                             bool frontFacing : SV_IsFrontFace) : SV_Target {
    /* Metal's `s` here (linear, mip linear, clamp_to_edge, max_anisotropy(4)) is the host's `sClampAniso`. */
    float4 card = coniferAtlas.Sample(sClampAniso, IN.uv);
    bool msaaOn = (u.postParams.w > 0.5f);
    float cut = msaaOn ? 0.14f : 0.34f;
    if (card.a < cut) discard;

    float3 P = IN.worldPos;
    float3 N = normalize(IN.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 viewVec = u.camPosTime.xyz - P;
    float dist = length(viewVec);
    float3 V = viewVec / max(dist, 1e-4f);
    bool ultra = (u.matParams.z > 0.5f);

    /* Exact world-space directional winter snow pillows (`game/slopeTrees.ts` L194-207):
     * Convert painted sRGB card tone to linear (matching Three.js `SRGBColorSpace` canvas textures)
     * so rich deep alpine evergreens stay vibrant while crisp snow rests naturally on upper boughs! */
    float drift = farNoise(float2(P.x * 0.45f + 3.1f, P.z * 0.45f + P.y * 0.25f)) * 0.67f
                + farNoise(float2(P.x * 0.90f + 6.2f, P.z * 0.90f + P.y * 0.50f)) * 0.33f;
    float crownUp = max(N.y, 0.0f);
    float snowAmt = smoothstep(0.0f, 1.0f, (crownUp * 0.52f + IN.faceUp * 0.36f + (drift - 0.50f) * 0.45f - 0.58f) / 0.34f);
    float snowW = snowAmt * 0.28f;

    float3 cardLin = pow(max(card.rgb, (float3)0.001f), (float3)2.0f);
    float3 evergreen = IN.color * (cardLin * 2.15f);
    float3 snowCol   = float3(0.80f, 0.84f, 0.90f) * (0.72f + 0.28f * card.r);
    float sideShade = frontFacing ? 1.0f : 0.84f;
    float3 albedo = lerp(evergreen, snowCol, snowW) * sideShade;

    float sh = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float directLit = min(sh, lerp(0.28f, 1.0f, IN.ridgeLit)) * cloudLit;
    float nightAmt = u.wxParams.x;
    float wxOver   = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float wxWhite  = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float sunDim   = lerp(lerp(1.0f, 0.30f, wxOver), 0.12f, wxWhite);
    float skyBoost = lerp(lerp(1.0f, 1.45f, wxOver), 1.62f, wxWhite);

    float ndl = max(dot(N, L), 0.0f);
    /* Exact `LeafLighting` in `src/render/vegetation.ts` L41-53:
     * warm backlit translucency through evergreen needles + matte suppression (`indirectSpecular = 0`, `gleam = 0.2`) */
    float against = pow(max(dot(-V, L), 0.0f), 3.0f);
    float behind  = max(-dot(N, L), 0.0f);
    float3 trans  = albedo * float3(1.20f, 1.25f, 0.55f) * (against * 0.90f + behind * 0.22f) * (1.0f - snowW * 0.72f);

    float3 sunCol = lerp(float3(1.24f, 1.14f, 0.98f) * sunDim, float3(0.20f, 0.28f, 0.45f), nightAmt);
    float3 skyAmb = lerp(lerp(float3(0.38f, 0.50f, 0.68f), float3(0.56f, 0.60f, 0.66f), wxOver) * skyBoost,
                         float3(0.05f, 0.08f, 0.16f), nightAmt)
                  * (0.58f + 0.42f * max(N.y, 0.0f));
    float3 snowBounce = lerp(float3(0.28f, 0.32f, 0.38f), float3(0.03f, 0.04f, 0.07f), nightAmt)
                      * max(-N.y, 0.0f) * 0.45f;

    float3 H = normalize(L + V);
    float directSpec = pow(max(dot(N, H), 0.0f), 18.0f) * 0.06f * directLit * (1.0f - snowW * 0.5f);

    float3 lit = albedo * (skyAmb + snowBounce + sunCol * (ndl * directLit * 1.20f))
               + sunCol * (trans * (directLit * 0.50f) + directSpec);

    /* Subtle snow crystal sparkle on sunlit snow-pillowed upper boughs */
    if (snowW > 0.18f && directLit > 0.15f && nightAmt < 0.5f) {
        float3 glint = computeSnowGlint(P, N, L, V, dist, 0.18f * snowW, ultra);
        lit += sunCol * glint * directLit * 0.65f;
    }

    lit += albedo * evalTorchLight(P, N, u);
    lit = applyAlpineFog(lit, P, u.camPosTime.xyz, L, u.flags.y, u.flags.z,
                         u.fxFlags.w, nightAmt, u.wxParams.y);
    float outAlpha = msaaOn ? saturate((card.a - 0.14f) / 0.42f) : 1.0f;
    return float4(maybeToneMap(lit, u), outAlpha);
}

/* ---------------- 3c. Distant Painted `farTrees` Billboards (`slopeTrees.ts` L215-226) ---------------- */

FoliageOut tree_far_vertex(FoliageVertex IN,
                           uint iid : SV_InstanceID) {
    TreeInstance inst = trees[instBase + iid];
    float3 wn;
    float3 wp = treeWorldPos(IN.pos, inst, u.camPosTime.w, wn, IN.norm);

    /* Exact `farTrees` winter conifer tint (`slopeTrees.ts` L216-220): 60% fir evergreen + 40% SNOWED */
    float k = 0.75f + 0.30f * frac(inst.tint * 7.3f);
    float3 c0 = (inst.tint < 0.333f) ? float3(0.05f, 0.12f, 0.05f)
              : ((inst.tint < 0.666f) ? float3(0.06f, 0.14f, 0.06f) : float3(0.07f, 0.15f, 0.07f));
    float3 col = (c0 * 0.60f + float3(0.80f, 0.84f, 0.90f) * 0.40f) * k;

    FoliageOut OUT;
    OUT.worldPos = wp;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldNormal = normalize(float3(wn.x * 0.4f, 0.82f, wn.z * 0.4f));
    OUT.color = col;
    OUT.uv = IN.uv;
    OUT.faceUp = 0.45f;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    return OUT;
}

float4 tree_far_fragment(FoliageOut IN) : SV_Target {
    /* Metal's `s` here (linear, mip linear, clamp_to_edge) is the host's `sClampMip`. */
    float4 card = coniferAtlas.Sample(sClampMip, IN.uv);
    bool msaaOn = (u.postParams.w > 0.5f);
    if (card.a < (msaaOn ? 0.18f : 0.38f)) discard;

    float3 P = IN.worldPos;
    float3 N = normalize(IN.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float nightAmt = u.wxParams.x;
    float wxOver   = smoothstep(0.0f, 0.45f, u.wxParams.y);
    float wxWhite  = smoothstep(0.45f, 1.00f, u.wxParams.y);
    float sunDim   = lerp(lerp(1.0f, 0.30f, wxOver), 0.12f, wxWhite);
    float skyBoost = lerp(lerp(1.0f, 1.45f, wxOver), 1.62f, wxWhite);
    float directLit = lerp(0.32f, 1.0f, IN.ridgeLit) * sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);

    float3 albedo = IN.color * (card.rgb * 1.32f);
    float3 sunCol = lerp(float3(1.22f, 1.12f, 0.98f) * sunDim, float3(0.20f, 0.28f, 0.45f), nightAmt);
    float3 skyAmb = lerp(lerp(float3(0.38f, 0.50f, 0.68f), float3(0.56f, 0.60f, 0.66f), wxOver) * skyBoost,
                         float3(0.05f, 0.08f, 0.16f), nightAmt) * 0.85f;
    float3 lit = albedo * (skyAmb + sunCol * (max(dot(N, L), 0.15f) * directLit * 1.10f));
    lit = applyAlpineFog(lit, P, u.camPosTime.xyz, L, u.flags.y, u.flags.z,
                         u.fxFlags.w, nightAmt, u.wxParams.y);
    float outAlpha = msaaOn ? saturate((card.a - 0.18f) / 0.45f) : 1.0f;
    return float4(maybeToneMap(lit, u), outAlpha);
}

/* ---------------- 3d. Grounded Tree Contact-Shadow Discs (`slopeTrees.ts` L325-347) ---------------- */

struct TreeDiscOut {
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
    float  nightAmt : TEXCOORD1;
    float  distFade : TEXCOORD2;
};

TreeDiscOut tree_shadow_disc_vertex(FoliageVertex IN,
                                    uint iid : SV_InstanceID) {
    TreeInstance inst = trees[instBase + iid];
    float r = inst.scale * 0.48f;
    float3 wp = float3(inst.x + IN.pos.x * r, inst.y + 0.42f, inst.z + IN.pos.z * r);
    TreeDiscOut OUT;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.uv = IN.uv;
    OUT.nightAmt = u.wxParams.x;
    float dist = length(wp - u.camPosTime.xyz);
    OUT.distFade = 1.0f - smoothstep(650.0f, 1600.0f, dist);
    return OUT;
}

float4 tree_shadow_disc_fragment(TreeDiscOut IN) : SV_Target {
    float d = length(IN.uv - (float2)0.5f);
    float a = smoothstep(0.50f, 0.08f, d) * 0.34f * (1.0f - IN.nightAmt * 0.72f) * IN.distFade;
    if (a < 0.01f) discard;
    return float4(0.20f, 0.27f, 0.42f, a);
}

/* ---------------- 3e. 1:1 Sculpted Snow Kickers (`kickerParts.snow` + `kickerParts.dye` in `game/slope.ts` L1425-1450) ---------------- */

struct KickerOut {
    float4 position    : SV_Position;
    float3 worldPos    : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float3 acrossDir   : TEXCOORD2;
    float2 uv          : TEXCOORD3;
    float  ridgeLit    : TEXCOORD4;
};

float4 kicker_shadow_vertex(FoliageVertex IN) : SV_Position {
    return mul(float4(IN.pos, 1.0f), u.shadowVP);
}

KickerOut kicker_vertex(FoliageVertex IN) {
    KickerOut OUT;
    OUT.worldPos    = IN.pos;
    OUT.position    = mul(float4(IN.pos, 1.0f), u.viewProj);
    OUT.worldNormal = normalize(IN.norm);
    OUT.acrossDir   = normalize(IN.color); /* stores kicker lateral unit vector (lx, 0, lz) for corduroy ridges */
    OUT.uv          = IN.uv;
    OUT.ridgeLit    = sampleRidgeLit(ridgeNear, ridgeFar, u, IN.pos.xz);
    return OUT;
}

static float3 shadeKickerSurface(float3 P, float3 N, float3 albedo, float glintAmt,
                                 float ridgeLit, FrameUniforms fu,
                                 Texture2D<float> smap) {
    float3 L = normalize(fu.sunDirMicro.xyz);
    float3 viewVec = fu.camPosTime.xyz - P;
    float farDist = length(viewVec);
    float3 V = viewVec / max(farDist, 1e-4f);
    bool ultra = (fu.matParams.z > 0.5f);

    float pcfShadow = sampleSunShadow(smap, fu.shadowVP, P, N, L, fu.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(P.xz, fu.camPosTime.w, fu.fxFlags.y);
    float sunVis    = min(pcfShadow, ridgeLit) * cloudLit;

    float ndl = dot(N, L);
    float directDiff = max(ndl, 0.0f);

    float wxOver   = smoothstep(0.0f, 0.45f, fu.wxParams.y);
    float wxWhite  = smoothstep(0.45f, 1.00f, fu.wxParams.y);
    float sunDim   = lerp(lerp(1.0f, 0.30f, wxOver), 0.12f, wxWhite);
    float skyBoost = lerp(lerp(1.0f, 1.48f, wxOver), 1.68f, wxWhite);
    float3 sunColor  = lerp(float3(1.52f, 1.40f, 1.24f) * sunDim, float3(0.18f, 0.28f, 0.48f), fu.wxParams.x);
    float3 daySkyAmb = lerp(float3(0.32f, 0.45f, 0.78f), float3(0.56f, 0.60f, 0.66f), wxOver) * skyBoost;
    float3 skyColor  = lerp(daySkyAmb, float3(0.05f, 0.09f, 0.20f), fu.wxParams.x);
    float3 snowBounce = lerp(float3(0.44f, 0.48f, 0.56f) * lerp(1.0f, 1.2f, wxOver), float3(0.04f, 0.07f, 0.14f), fu.wxParams.x)
                      * clamp(0.5f - N.y * 0.5f, 0.0f, 1.0f) * 0.90f;
    float3 irradiance = lerp(lerp(float3(0.24f, 0.33f, 0.54f) * skyBoost, float3(0.025f, 0.045f, 0.09f), fu.wxParams.x),
                             skyColor, N.y * 0.5f + 0.5f) + snowBounce;

    float wrap = max(max(ndl + 0.24f, 0.0f) / 1.24f - directDiff, 0.0f);
    float rim  = pow(max(dot(-V, L), 0.0f), 3.0f) * pow(1.0f - max(dot(N, V), 0.0f), 2.0f);
    float sheen = pow(1.0f - max(dot(N, V), 0.0f), 3.2f) * directDiff * 0.22f;
    float3 sss = (float3(0.68f, 0.84f, 1.0f) * (wrap * 0.26f)
                + float3(1.0f, 0.96f, 0.90f) * (rim * 0.34f)
                + float3(0.95f, 0.98f, 1.00f) * sheen) * sunVis;

    float3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0f), 34.0f) * 0.42f * sunVis;
    float3 glint = computeSnowGlint(P, N, L, V, farDist, glintAmt, ultra) * sunVis;
    float3 lit = albedo * (irradiance * 0.72f + sunColor * (directDiff * sunVis * 1.04f + sss) + evalTorchLight(P, N, fu))
               + sunColor * (spec + glint);
    return applyAlpineFog(lit, P, fu.camPosTime.xyz, L, fu.flags.y, fu.flags.z, fu.fxFlags.w, fu.wxParams.x, fu.wxParams.y);
}

/* Exact port of `kickerParts.snow` (`game/slope.ts` + `siteMaterial.ts`): 6 cm groomed corduroy + macro sheen + ice glints */
float4 kicker_snow_fragment(KickerOut IN) : SV_Target {
    /* Metal's `sWrap` here (linear, mip linear, repeat) is the host's `sWrap`. */
    float3 P = IN.worldPos;
    float kRidgePos = (IN.uv.x * 9.0f) / 0.06f;
    float2 dr = float2(ddx(kRidgePos), ddy(kRidgePos));
    float kRidgeSeen = 1.0f - smoothstep(0.08f, 0.22f, length(dr));
    float kRidge = sin(frac(kRidgePos) * 6.2831853f) * kRidgeSeen;
    float kMacro = turfMap.Sample(sWrap, P.xz / 41.0f + 0.37f).r;

    /* Seamless match to groomed piste snow albedo in `terrain_fragment` (`0.79, 0.83, 0.90`) */
    float3 albedo = float3(0.79f, 0.83f, 0.90f) * lerp(0.94f, 1.04f, kMacro) * (1.0f + kRidge * 0.015f);
    float3 cordTilt = IN.acrossDir * (cos(frac(kRidgePos) * 6.2831853f) * 0.10f * kRidgeSeen);
    float3 N = normalize(IN.worldNormal + cordTilt);

    float3 lit = shadeKickerSurface(P, N, albedo, 0.28f, IN.ridgeLit, u, shadowMap);
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* Exact port of `kickerParts.dye` (`game/slope.ts` L1438-1445): feathered sprayed alpine-blue food colouring across lip */
float4 kicker_dye_fragment(KickerOut IN) : SV_Target {
    float3 P = IN.worldPos;
    float2 duv = IN.uv;
    float sprayN = frac(sin(dot(floor(P.xz * 18.0f), float2(12.9898f, 78.233f))) * 43758.5453f);
    float spraySoft = sin(P.x * 7.3f + P.z * 5.1f) * 0.12f + sin(P.x * 19.7f - P.z * 14.3f) * 0.08f;
    float edgeV = smoothstep(0.0f, 0.28f, duv.y + spraySoft) * (1.0f - smoothstep(0.72f, 1.0f, duv.y - spraySoft));
    float edgeU = smoothstep(0.0f, 0.04f, duv.x) * (1.0f - smoothstep(0.96f, 1.0f, duv.x));
    float alpha = edgeV * edgeU * (sprayN * 0.22f + 0.66f);
    if (alpha < 0.02f) discard;

    float3 albedo = lerp(float3(0.14f, 0.34f, 0.72f), float3(0.24f, 0.48f, 0.84f), sprayN);
    float3 lit = shadeKickerSurface(P, normalize(IN.worldNormal), albedo, 0.24f, IN.ridgeLit, u, shadowMap);
    return float4(maybeToneMap(lit, u), alpha);
}

/* Exact animated flanking kicker lip flags (`game/slope.ts` L1423, L1467, L1484): wind-fluttering orange pennants */
PropOut kicker_flag_vertex(FoliageVertex IN) {
    /* IN.pos = pole base (px, py, pz); IN.norm = local vertex (0, ly, lz);
     * IN.color = (turn, kIndex, sideIndex); IN.uv.x = faceSign (+1/-1) */
    float t = u.camPosTime.w;
    float turn = IN.color.x
               + 0.24f * sin(t * 5.1f + IN.color.y * 1.7f + IN.color.z * 2.3f)
               + 0.09f * sin(t * 12.3f + IN.color.y + IN.color.z);
    float sy = sin(turn), cy = cos(turn);
    float3 lp = IN.norm;
    /* Rotate local (0, ly, lz) around Y by `turn` (Three.js rotation.y convention: x' = z*sin + x*cos, z' = z*cos - x*sin) */
    float3 rp = float3(lp.x * cy + lp.z * sy, lp.y, -lp.x * sy + lp.z * cy);
    float3 wp = IN.pos + rp;
    float3 wn = normalize(float3(cy * IN.uv.x, 0.0f, -sy * IN.uv.x));

    PropOut OUT;
    OUT.worldPos = wp;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldNormal = wn;
    OUT.color = float3(0.94f, 0.48f, 0.10f); /* 0xf07a1a */
    OUT.emissive = 0.0f;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    OUT.localXZ = (float2)0.0f;
    return OUT;
}

/* ---------------- 4. Frost-Shattered Snow-Capped Alpine Boulders (`slopeRocks.ts`) ---------------- */

static float3 boulderWorldPos(float3 lp, BoulderInstance b, inout float3 outN, float3 ln) {
    float3 sp = lp * float3(b.sx, b.sy, b.sz);
    float cp = cos(b.pitch), spc = sin(b.pitch);
    float3 p1 = float3(sp.x, sp.y * cp - sp.z * spc, sp.y * spc + sp.z * cp);
    float3 n1 = float3(ln.x, ln.y * cp - ln.z * spc, ln.y * spc + ln.z * cp);
    float cy = cos(b.yaw), sy = sin(b.yaw);
    outN = normalize(float3(n1.x * cy + n1.z * sy, n1.y, -n1.x * sy + n1.z * cy));
    return float3(b.x, b.y, b.z) + float3(p1.x * cy + p1.z * sy, p1.y, -p1.x * sy + p1.z * cy);
}

float4 boulder_shadow_vertex(MeshVertex IN,
                             uint iid : SV_InstanceID) : SV_Position {
    float3 dummyN;
    float3 wp = boulderWorldPos(IN.pos, boulders[instBase + iid], dummyN, IN.norm);
    return mul(float4(wp, 1.0f), u.shadowVP);
}

PropOut boulder_vertex(MeshVertex IN,
                       uint iid : SV_InstanceID) {
    float3 wn;
    float3 wp = boulderWorldPos(IN.pos, boulders[instBase + iid], wn, IN.norm);
    PropOut OUT;
    OUT.worldPos = wp;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldNormal = wn;
    OUT.color = (float3)1.0f;
    OUT.emissive = 0.0f;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, wp.xz);
    OUT.localXZ = (float2)0.0f;
    return OUT;
}

/* Exact port of `boulderMaterial()` in `game/slopeRocks.ts` */
float4 boulder_fragment(PropOut IN) : SV_Target {
    float3 P = IN.worldPos;
    float3 N = normalize(IN.worldNormal);
    float3 L = normalize(u.sunDirMicro.xyz);
    float3 viewVec = u.camPosTime.xyz - P;
    float dist = length(viewVec);
    float3 V = viewVec / max(dist, 1e-4f);
    bool ultra = (u.matParams.z > 0.5f);

    float broad = farNoise(P.xz * 0.55f + P.y * 0.35f + 2.3f);
    float fine  = farNoise(P.xz * 3.4f  + P.y * 2.1f  + 7.1f);
    float lichen = smoothstep(0.56f, 0.78f, farNoise(P.xz * 1.8f + 14.7f)) * smoothstep(0.05f, 0.55f, N.y);

    float3 rockBase = lerp(float3(0.24f, 0.245f, 0.26f), float3(0.42f, 0.40f, 0.38f), broad) * lerp(0.82f, 1.12f, fine);
    float3 rock = lerp(rockBase, float3(0.46f, 0.42f, 0.30f), lichen * 0.32f);

    float cap = smoothstep(0.46f, 0.70f, N.y + (broad - 0.5f) * 0.24f + (fine - 0.5f) * 0.14f);
    float lipAo = 1.0f - cap * (1.0f - cap) * 0.32f;
    float3 snow = float3(0.78f, 0.81f, 0.86f) * lerp(0.95f, 1.04f, broad);
    float3 albedo = lerp(rock, snow, cap) * lipAo;

    float pcf = sampleSunShadow(shadowMap, u.shadowVP, P, N, L, u.fxFlags.x, ultra);
    float cloudLit = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis = min(pcf, IN.ridgeLit) * cloudLit;

    float ndl = max(dot(N, L), 0.0f);
    float3 hemi = lerp(lerp(float3(0.32f, 0.38f, 0.50f), float3(0.05f, 0.08f, 0.14f), u.wxParams.x),
                       lerp(float3(0.40f, 0.55f, 0.80f), float3(0.07f, 0.12f, 0.22f), u.wxParams.x), N.y * 0.5f + 0.5f);
    float3 sunCol = lerp(float3(1.28f, 1.15f, 0.98f), float3(0.20f, 0.30f, 0.52f), u.wxParams.x);
    float3 glint = computeSnowGlint(P, N, L, V, dist, cap * 0.42f, ultra) * sunVis;

    float3 lit = albedo * (hemi * 0.68f + sunCol * ndl * sunVis * 1.02f + evalTorchLight(P, N, u)) + sunCol * glint;
    lit = applyAlpineFog(lit, P, u.camPosTime.xyz, L, u.flags.y, u.flags.z, u.fxFlags.w, u.wxParams.x, u.wxParams.y);
    return float4(maybeToneMap(lit, u), 1.0f);
}

/* ---------------- 5. Piste Poles, Slalom Gates, Village, Kickers & Skier ---------------- */

PropOut pole_vertex(MeshVertex IN,
                    uint iid : SV_InstanceID) {
    PoleInstance p = poles[instBase + iid];
    float3 lp = IN.pos;
    bool isFlag = IN.emissive > 0.5f;
    if (isFlag && p.flagYaw < 0.0f) {
        lp = (float3)0.0f;
    } else if (isFlag) {
        lp.z += sin(u.camPosTime.w * 7.5f + p.x * 0.2f + lp.x * 4.0f) * 0.07f * lp.x;
    }
    lp.y *= p.height;

    float yaw = p.flagYaw >= 0.0f ? p.flagYaw : 0.0f;
    float c = cos(yaw), s = sin(yaw);
    float3 rp = float3(lp.x * c + lp.z * s, lp.y, -lp.x * s + lp.z * c);
    float3 rn = normalize(float3(IN.norm.x * c + IN.norm.z * s, IN.norm.y, -IN.norm.x * s + IN.norm.z * c));

    PropOut OUT;
    OUT.worldPos = float3(p.x, p.y, p.z) + rp;
    OUT.position = mul(float4(OUT.worldPos, 1.0f), u.viewProj);
    OUT.worldNormal = rn;
    OUT.color = IN.color * float3(p.r, p.g, p.b);
    OUT.emissive = 0.0f;
    OUT.ridgeLit = 1.0f;
    OUT.localXZ = (float2)0.0f;
    return OUT;
}

float4 static_shadow_vertex(MeshVertex IN) : SV_Position {
    return mul(float4(IN.pos, 1.0f), u.shadowVP);
}

PropOut static_vertex(MeshVertex IN) {
    PropOut OUT;
    OUT.worldPos = IN.pos;
    OUT.position = mul(float4(IN.pos, 1.0f), u.viewProj);
    OUT.worldNormal = normalize(IN.norm);
    OUT.color = IN.color;
    OUT.emissive = IN.emissive;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, IN.pos.xz);
    OUT.localXZ = (float2)0.0f;
    return OUT;
}
