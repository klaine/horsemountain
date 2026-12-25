#include "hm_common.hlsli"

/*
 * Grand Horse Mountain — Direct3D 11 shaders (Windows): orbs, carved ski tracks, particles and the post passes.
 *
 * A translation of `native/shaders/terrain.metal` from `OrbOut` to its end into HLSL (shader model 5.0), kept
 * function for function with it. Read `README.md` beside this file for the rules of the translation. Metal's
 * `in` and `out` are keywords here, so a stage's input is `IN` and what it returns is `OUT`.
 */

/* The post passes' textures (Metal `[[texture(0..3)]]`), by their Metal names; each pass uses
 * one name in each register. */
Texture2D<float4>   hdrTex       : register(t0);
Texture2D<float4>   srcTex       : register(t0);
Texture2D<float4>   currTex      : register(t0);
Texture2DMS<float>  depthMsaaTex : register(t0);
Texture2D<float4>   histTex      : register(t1);
Texture2D<float4>   bloomTex     : register(t1);
Texture2D<float>    depthTex     : register(t2);
Texture2D<float4>   dofTex       : register(t3);

/* ---------------- Glowing Projectiles, Flames, Rockets & Loot Beams ---------------- */

struct OrbOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float2 uv       : TEXCOORD1;
    float3 color    : TEXCOORD2;
    float  emissive : TEXCOORD3;
    nointerpolation float4 look : TEXCOORD4;
    nointerpolation float  kind : TEXCOORD5;
};

/* What the flamethrower and the lightning gun throw (`hm_blaze.h` says how it is told from the rest), as `game/slopeBlaze.ts` draws it. */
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

OrbOut orb_vertex(uint vid : SV_VertexID,
                  uint iid : SV_InstanceID) {
    static const float2 quad[6] = {
        float2(-1.0f, -1.0f), float2( 1.0f, -1.0f), float2(-1.0f,  1.0f),
        float2(-1.0f,  1.0f), float2( 1.0f, -1.0f), float2( 1.0f,  1.0f)
    };
    OrbInstance o = orbs[instBase + iid];
    float2 q = quad[vid];
    float3 toCam = normalize(u.camPosTime.xyz - float3(o.x, o.y, o.z));
    float3 right = normalize(cross(float3(0.0f, 1.0f, 0.0f), toCam));
    float3 up    = cross(toCam, right);
    float3 wp = float3(o.x, o.y, o.z) + (right * q.x + up * q.y) * o.size;

    OrbOut OUT;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldPos = wp;
    OUT.uv = q;
    OUT.color = float3(o.r, o.g, o.b);
    OUT.emissive = o.emissive;

    /* Fire and lightning. (Everything handed on is the same over the whole sheet but `uv`, and is not blended between its corners.) */
    OUT.look = float4(0.0f, 0.0f, 0.0f, 0.0f);
    OUT.kind = 0.0f;
    float3 at = float3(o.x, o.y, o.z), given = float3(o.r, o.g, o.b);
    if (blazePiece(o)) {
        /* Between two of a bolt's points, turned to the eye, meeting the pieces before and after it edge to edge, where they are of the same line. */
        bool wide = o.emissive < -29.5f;
        float e = q.y * 0.5f + 0.5f, w1 = o.size * (wide ? 1.0f : 0.6f);
        float3 on = normalize(given), before = on, after = on;
        if (iid > 0u) {
            OrbInstance a = orbs[instBase + iid - 1u];
            float3 d = float3(a.r, a.g, a.b);
            if (blazePiece(a) && length(float3(a.x, a.y, a.z) + d - at) < 0.002f) before = normalize(d);
        }
        OrbInstance z = orbs[instBase + iid + 1u];
        if (blazePiece(z) && length(at + given - float3(z.x, z.y, z.z)) < 0.002f) { after = normalize(float3(z.r, z.g, z.b)); w1 = z.size; }
        float3 p = at + given * e, way = normalize(on * 1.01f + (e < 0.5f ? before : after)), seen = u.camPosTime.xyz - p;
        float3 aside = normalize(cross(way, seen) + float3(1e-5f, 0.0f, 0.0f)), flat_ = normalize(cross(on, seen) + float3(1e-5f, 0.0f, 0.0f));
        float w = max(lerp(o.size, w1, e), length(seen) * 0.0009f) * 6.0f / max(dot(aside, flat_), 0.55f);
        OUT.worldPos = p + aside * (w * q.x);
        OUT.look = float4(-o.emissive - (wide ? 30.0f : 20.0f), 0.0f, 0.0f, 0.0f);
        OUT.kind = wide ? BLAZE_WIDE : BLAZE_LINE;
    } else if (o.emissive < -699.0f && o.emissive > -703.0f) {
        /* Laid along the snow, and drawn a little nearer the eye than it is, along the line it is seen on. */
        float strong = length(given);
        float3 n = given / max(strong, 1e-4f), side = normalize(cross(n, float3(0.0f, 0.0f, 1.0f))), on = cross(n, side);
        float3 p = at + (side * q.x + on * q.y) * o.size;
        OUT.worldPos = u.camPosTime.xyz + (p - u.camPosTime.xyz) * 0.965f;
        OUT.look = float4(strong, -o.emissive - 700.0f, 0.0f, 0.0f);
        OUT.kind = BLAZE_SHINE;
    } else if (o.emissive < -99.0f) {
        float code = -o.emissive, size = abs(o.size), tall = 1.0f, turn = 0.0f;
        if (code < 399.0f) {
            /* A tongue of fire, along its way as it is seen, drawn out the more the younger, if it is the jet's. */
            bool jet = o.size < 0.0f;
            float seed = floor(code - 100.0f), k = code - 100.0f - seed, x = dot(given, right), y = dot(given, up), side = length(float2(x, y)) / max(length(given), 1e-3f);
            tall = 1.0f + (jet ? 3.4f * (1.0f - k) * (1.0f - k) : 0.45f) * side;
            turn = (side > 0.05f ? atan2(x, y) : 0.0f) + (frac(seed * 0.618f) - 0.5f) * 0.7f;
            OUT.look = float4(k, (0.85f + 0.3f * frac(seed * 0.377f)) * (jet ? 1.3f - 0.75f * k : 1.12f - 0.5f * k), seed * 0.173f, 0.0f);
            OUT.kind = BLAZE_FIRE;
        } else if (code < 699.0f) {
            float seed = floor(code - 400.0f);
            turn = o.b;
            OUT.look = float4(code - 400.0f - seed, o.r, seed * 0.173f, o.g);
            OUT.kind = BLAZE_SMOKE;
        } else {
            OUT.look = float4(o.r, (code - 800.0f) * 0.17f, 0.0f, 0.0f);
            OUT.kind = BLAZE_FLARE;
        }
        float cs = cos(turn), sn = sin(turn);
        float2 d = float2(q.x, q.y * tall) * size;
        float3 p = at + right * (d.x * cs + d.y * sn) + up * (d.y * cs - d.x * sn);
        /* (A little nearer the eye than it is, as above, or the snow would cut a line through it.) */
        float3 off = p - u.camPosTime.xyz;
        OUT.worldPos = OUT.kind == BLAZE_FLARE ? p : u.camPosTime.xyz + off * (1.0f - min(0.4f / max(length(off), 0.4f), 0.15f));
    }
    if (OUT.kind > 0.5f) OUT.position = mul(float4(OUT.worldPos, 1.0f), u.viewProj);
    return OUT;
}

/* Light given off over what is behind it, hidden by as much as `hides`: neither is the other's share, as the blending would have it, so the light is given back what that takes. */
static float4 blazeOver(float3 light, float hides, FrameUniforms fu) {
    float a = clamp(hides, 0.004f, 1.0f);
    return float4(maybeToneMap(light / a, fu), a);
}

static float4 blazeColour(float kind, float4 l, float2 p, float3 P, FrameUniforms fu) {
    float r = length(p);
    if (kind < 2.5f) {
        /* A bolt: a white core, a close blue sheath; or the wide glow under it. */
        float a = abs(p.x), d = a * 6.0f;
        if (kind > 1.5f) { float wide = pow(max(1.0f - a, 0.0f), 2.2f); return blazeOver(float3(0.1f, 0.2f, 1.1f) * (wide * l.x), wide * 0.42f * l.x, fu); }
        float core = exp(-0.9f * d * d), sheath = exp(-0.75f * d) * (1.0f - a);
        return blazeOver((float3(5.5f, 7.0f, 9.5f) * core + float3(0.3f, 0.62f, 3.4f) * sheath) * l.x, (core + sheath * 0.95f) * l.x, fu);
    }
    if (kind < 3.5f) {
        /* Fire: noise run down it as it burns, itself bent by a slower one; eaten away from its edge in, the more the older; and let go of close to the eye, or it would fill the picture. */
        float2 own = float2(l.z, l.z * 1.7f), b0 = p * float2(0.2f, 0.14f) + own - float2(0.0f, l.x * 0.5f);
        float2 bend = float2(blazeNoise(b0, false), blazeNoise(b0 + float2(5.2f, 1.3f), false)) - 0.5f;
        float2 f0 = p * float2(0.36f, 0.22f) + own * 2.3f + bend * 0.3f - float2(0.0f, l.x * 1.1f);
        float fine = blazeNoise(f0, false), crease = blazeNoise(f0, true);
        float far = length(float2((p.x + bend.x * 0.5f) * (p.y * 0.4f + 1.2f), p.y + bend.y * 0.3f));
        float body = (1.0f - far) * 1.35f + (fine - 0.5f) * 1.25f - l.x * l.x * 1.05f;
        float thick = smoothstep(0.02f, 0.42f, body) * (1.0f - smoothstep(0.75f, 1.0f, max(abs(p.x), abs(p.y)))) * (1.0f - smoothstep(0.9f, 1.0f, l.x)) * smoothstep(1.5f, 5.0f, length(P - fu.camPosTime.xyz));
        float heat = clamp((body * 0.62f + crease * 0.6f - 0.14f) * l.y, 0.0f, 1.0f);
        float3 glow = lerp(float3(0.5f, 0.045f, 0.002f), float3(1.7f, 0.33f, 0.02f), smoothstep(0.1f, 0.42f, heat));
        glow = lerp(glow, float3(2.9f, 1.35f, 0.17f), smoothstep(0.4f, 0.74f, heat));
        glow = lerp(glow, float3(4.4f, 3.3f, 1.7f), smoothstep(0.78f, 1.0f, heat));
        return blazeOver(glow * (thick * 0.5f), thick * 0.84f, fu);
    }
    if (kind < 4.5f) {
        /* Smoke: lighter above, darker in its folds, and lit from under by the fire while it is young. */
        float2 own = float2(l.z, l.z * 1.7f), b0 = p * 0.16f + own - float2(0.0f, l.x * 0.22f);
        float2 bend = float2(blazeNoise(b0, false), blazeNoise(b0 + float2(5.2f, 1.3f), false)) - 0.5f;
        float n = blazeNoise(p * 0.24f + own * 2.3f + bend * 0.22f, false), body = (1.0f - r) * 1.5f + (n - 0.5f) * 1.15f - l.x * 0.35f;
        float thick = smoothstep(0.05f, 0.75f, body) * (1.0f - smoothstep(0.8f, 1.0f, r)) * (l.w * 0.1f + 1.0f) * l.y * smoothstep(1.5f, 5.0f, length(P - fu.camPosTime.xyz));
        float lit = (p.y * 0.25f + 0.75f) * (n * 0.7f + 0.5f), under = (1.0f - smoothstep(0.0f, 0.45f, l.x)) * (1.0f - smoothstep(-0.8f, 0.5f, p.y)) * (1.0f - l.w);
        float3 black = lerp(float3(0.035f, 0.03f, 0.028f), float3(0.2f, 0.19f, 0.185f), l.x), pale = lerp(float3(0.55f, 0.55f, 0.57f), float3(0.76f, 0.76f, 0.78f), l.x);
        return blazeOver((lerp(black, pale, l.w) * lit + float3(0.9f, 0.2f, 0.025f) * under) * thick, thick, fu);
    }
    if (kind < 5.5f) {
        /* On the snow: firelight, a bolt's light, or the dark a fire leaves. */
        float f = clamp(1.0f - r * (1.0f + (blazeNoise(P.xz * 0.21f, false) - 0.5f) * 0.16f), 0.0f, 1.0f), soft = f * f * (3.0f - 2.0f * f) * l.x;
        if (l.y < 0.5f) return blazeOver(float3(1.25f, 0.42f, 0.07f) * soft, soft * 0.45f, fu);
        if (l.y < 1.5f) return blazeOver(float3(0.16f, 0.36f, 1.15f) * soft, min(soft * 0.5f, 0.5f), fu);
        return blazeOver(float3(0.075f, 0.07f, 0.075f) * soft, soft, fu);
    }
    /* The flare where a bolt strikes: a white middle, a soft glow, a few uneven rays. */
    float2 way = p / max(r, 0.001f);
    float f = clamp(1.0f - r, 0.0f, 1.0f), rays = smoothstep(0.55f, 0.95f, blazeNoise(way * 0.19f + float2(l.y, l.y * 1.7f), false));
    float middle = exp(-170.0f * r * r), glow = f * f * f * 0.5f + pow(f, 2.2f) * rays * 0.6f;
    return blazeOver((float3(5.0f, 6.5f, 9.0f) * middle + float3(0.3f, 0.6f, 2.9f) * glow) * l.x, (middle + glow * 0.8f) * l.x, fu);
}

float4 orb_fragment(OrbOut IN) : SV_Target {
    float2 p = IN.uv;
    if (IN.kind > 0.5f) return blazeColour(IN.kind, IN.look, p, IN.worldPos, u);
    float r2 = dot(p, p);
    if (r2 > 1.0f) discard;
    float t = u.camPosTime.w;

    // 1. Turbulent oily black/grey smoke puff (`emissive < 0`: alpha = -emissive, zero white washout)
    if (IN.emissive < 0.0f) {
        float n1 = farNoise(p * 2.6f + IN.worldPos.xz * 0.45f - float2(0.0f, t * 1.4f));
        float n2 = farNoise(p * 5.4f - IN.worldPos.zx * 0.65f - float2(0.0f, t * 2.2f));
        float wR = sqrt(r2) + (n1 - 0.5f) * 0.36f + (n2 - 0.5f) * 0.18f;
        float alpha = smoothstep(0.98f, 0.18f, wR) * clamp(-IN.emissive, 0.0f, 1.0f);
        if (alpha < 0.01f) discard;
        float3 sootCol = IN.color * (0.75f + 0.35f * n1);
        return float4(maybeToneMap(sootCol, u), alpha);
    }

    // 2. Turbulent black-body inferno flame tongue (hot fire hue: r > 0.85, b < 0.52)
    if (IN.color.r > 0.85f && IN.color.b < 0.52f && IN.emissive > 1.2f) {
        float2 fp = p * 2.4f + float2(IN.worldPos.x * 0.7f, IN.worldPos.z * 0.7f);
        float n1 = farNoise(fp - float2(0.0f, t * 6.8f));
        float n2 = farNoise(fp * 2.3f - float2(t * 1.5f, t * 11.5f));
        float turb = (n1 - 0.5f) * 0.52f + (n2 - 0.5f) * 0.26f;
        float wR = sqrt(r2) + turb;
        float body = clamp(1.0f - wR, 0.0f, 1.0f);
        if (body < 0.02f) discard;
        // Black-body ramp: crimson edge -> molten orange -> solar yellow -> blinding HDR white-hot core
        float heat = clamp(body * 1.22f * clamp(IN.emissive * 0.28f, 0.45f, 1.25f), 0.0f, 1.0f);
        float3 crimson  = float3(0.72f, 0.05f, 0.01f);
        float3 molten   = float3(1.45f, 0.42f, 0.03f);
        float3 solar    = float3(2.20f, 1.45f, 0.28f);
        float3 whiteHot = float3(3.80f, 3.30f, 2.30f);
        float3 col = lerp(crimson, molten, smoothstep(0.08f, 0.40f, heat));
        col = lerp(col, solar, smoothstep(0.40f, 0.74f, heat));
        col = lerp(col, whiteHot, smoothstep(0.74f, 0.98f, heat));
        float alpha = smoothstep(0.02f, 0.30f, body);
        return float4(maybeToneMap(col, u), alpha);
    }

    // 3. Shocking electric plasma starburst corona (high-voltage blue/cyan hue: b > 0.82, r < 0.72)
    if (IN.color.b > 0.82f && IN.color.r < 0.72f && IN.emissive > 1.2f) {
        float dist = sqrt(r2);
        float fall = clamp(1.0f - dist, 0.0f, 1.0f);
        float ang = atan2(p.y, p.x);
        float r1 = abs(sin(ang * 7.0f + t * 24.0f + IN.worldPos.x));
        float r2s = abs(sin(ang * 13.0f - t * 31.0f + IN.worldPos.z));
        float spikes = pow(r1 * 0.6f + r2s * 0.4f, 2.4f);
        float corona = pow(fall, 2.2f) + pow(fall, 2.6f) * spikes * 1.65f;
        float3 elecBlue = float3(0.26f, 0.62f, 2.60f);
        float3 cyan     = float3(0.45f, 0.90f, 3.20f);
        float3 coreW    = float3(3.40f, 3.80f, 4.80f);
        float3 col = lerp(elecBlue, cyan, smoothstep(0.15f, 0.58f, fall));
        col = lerp(col, coreW, pow(fall, 2.4f));
        col *= (0.75f + 0.35f * clamp(IN.emissive * 0.35f, 0.4f, 1.8f));
        return float4(maybeToneMap(col, u), clamp(corona * 0.95f, 0.0f, 1.0f));
    }

    // 4. Default soft emissive orb / loot / flash
    float core = pow(1.0f - r2, 1.6f);
    float3 col = lerp(IN.color, (float3)1.0f, core * 0.55f) * IN.emissive;
    return float4(maybeToneMap(col, u), core);
}

/* ---------------- 6. Carved Twin Ski Tracks & Snow / Powder / Chimney Smoke Particles ---------------- */

struct TrackOut {
    float4 position    : SV_Position;
    float3 worldPos    : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float2 across      : TEXCOORD2;
    float4 params      : TEXCOORD3; // x = age, y = side, z = skid, w = deep
    float  ridgeLit    : TEXCOORD4;
};

TrackOut track_vertex(TrackVertex IN) {
    TrackOut OUT;
    OUT.worldPos = IN.pos;
    OUT.position = mul(float4(IN.pos, 1.0f), u.viewProj);
    OUT.worldNormal = normalize(IN.norm);
    OUT.across = IN.across;
    OUT.params = IN.params;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, IN.pos.xz);
    return OUT;
}

float4 track_fragment(TrackOut IN) : SV_Target {
    float age = IN.params.x;
    float side = IN.params.y;
    float skid = IN.params.z;
    float deep = IN.params.w;

    float tx = side * 2.0f - 1.0f;
    float ax = abs(tx);
    float3 n0 = normalize(IN.worldNormal);
    float3 acr = normalize(float3(IN.across.x, 0.0f, IN.across.y) + float3(1e-5f, 0.0f, 0.0f));
    acr = normalize(acr - n0 * dot(acr, n0));

    float trough = tx * smoothstep(0.95f, 0.45f, ax) * lerp(1.05f, 0.65f, skid);
    float berm = sign(tx) * smoothstep(0.50f, 0.74f, ax) * smoothstep(0.98f, 0.78f, ax) * (-0.62f - 0.25f * deep);
    float rail = sign(tx) * smoothstep(0.18f, 0.34f, ax) * smoothstep(0.50f, 0.34f, ax) * 0.26f * (1.0f - skid);
    float chatter = sin(dot(IN.worldPos.xz, float2(14.0f, 11.0f))) * 0.08f * skid;
    float3 N = normalize(n0 - acr * ((trough + berm + rail + chatter) * (0.68f + 0.6f * deep)));

    float3 P = IN.worldPos;
    float3 camPos = u.camPosTime.xyz;
    float3 V = normalize(camPos - P);
    float dist = length(camPos - P);
    float3 L = normalize(u.sunDirMicro.xyz);
    bool ultra = (u.matParams.z > 0.5f);

    float pcfShadow = sampleSunShadow(shadowMap, u.shadowVP, P, n0, L, u.fxFlags.x, ultra);
    float cloudLit  = sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float sunVis    = min(pcfShadow, IN.ridgeLit) * cloudLit;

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
    float3 grooveAo = lerp(0.80f - 0.22f * deep, 1.05f, smoothstep(0.32f, 0.78f, ax)) * lerp((float3)1.0f, lerp(float3(0.62f, 0.70f, 0.84f), float3(0.42f, 0.52f, 0.70f), deep), rimShade * (0.75f + 0.2f * deep));
    float3 albedo = lerp(lerp(carvedCol, scrapedCol, skid), trenchCol, 0.55f * deep) * paint * grooveAo;

    float ndlRaw = dot(N, L);
    float directDiff = max(ndlRaw, 0.0f);
    float wrapS = max((ndlRaw + 0.24f) / 1.24f - directDiff, 0.0f);
    float3 sss = float3(0.68f, 0.84f, 1.00f) * (wrapS * 0.20f * sunVis);
    float3 H = normalize(L + V);
    float rough = lerp(0.46f, 0.82f, smoothstep(0.28f, 0.82f, ax));
    float spec = pow(max(dot(N, H), 0.0f), lerp(12.0f, 54.0f, 1.0f - rough)) * 0.36f * sunVis;
    float bermMask = smoothstep(0.50f, 0.75f, ax) * smoothstep(0.98f, 0.78f, ax);
    float3 glint = computeSnowGlint(P, N, L, V, dist, bermMask * 0.48f, ultra) * glintSun(sunVis);
    float3 torchLit = evalTorchLight(P, N, u);

    float3 lit = albedo * (irradiance + bl.sun * (directDiff * sunVis) + torchLit) + bl.sun * (sss + spec + glint * 3.14159265f);
    lit = applyAlpineFog(lit, P, u);
    float alpha = (1.0f - age) * smoothstep(1.0f, 0.72f, ax) * lerp(0.68f, 0.88f, max(1.0f - skid, deep));
    return float4(maybeToneMap(lit, u), alpha);
}

struct PartOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float2 uv       : TEXCOORD1;
    float  alpha    : TEXCOORD2;
    float  kind     : TEXCOORD3;
    float  phase    : TEXCOORD4;
    float  ridgeLit : TEXCOORD5;
};

PartOut particle_vertex(uint vid : SV_VertexID,
                        uint iid : SV_InstanceID) {
    static const float2 quad[6] = {
        float2(-1.0f, -1.0f), float2( 1.0f, -1.0f), float2(-1.0f,  1.0f),
        float2(-1.0f,  1.0f), float2( 1.0f, -1.0f), float2( 1.0f,  1.0f)
    };
    GPUParticle pt = parts[instBase + iid];
    float2 q = quad[vid];
    float3 center = float3(pt.x, pt.y, pt.z);
    float3 toCam = normalize(u.camPosTime.xyz - center);
    float3 right = normalize(cross(float3(0.0f, 1.0f, 0.0f), toCam));
    float3 up    = cross(toCam, right);
    float3 wp;
    if (pt.kind < 0.5f && pt.pad1 > 0.05f) {
        /* Stretch falling snowflakes along screen-projected wind/fall direction during whiteout gales. */
        float3 windDir = normalize(float3(lerp(2.8f, 18.5f, pt.pad1), -lerp(4.4f, 9.2f, pt.pad1), lerp(1.2f, 8.5f, pt.pad1)));
        float wxScr = dot(windDir, right), wyScr = dot(windDir, up);
        float wLen = max(length(float2(wxScr, wyScr)), 0.001f);
        float3 along = right * (wxScr / wLen) + up * (wyScr / wLen);
        float3 across = right * (-wyScr / wLen) + up * (wxScr / wLen);
        float stretch = 1.0f + pt.pad1 * 2.6f;
        wp = center + (across * q.x + along * (q.y * stretch)) * pt.size;
    } else {
        wp = center + (right * q.x + up * q.y) * pt.size;
    }
    PartOut OUT;
    OUT.position = mul(float4(wp, 1.0f), u.viewProj);
    OUT.worldPos = wp;
    OUT.uv = q;
    OUT.alpha = pt.alpha;
    OUT.kind = pt.kind;
    OUT.phase = pt.pad0;
    OUT.ridgeLit = sampleRidgeLit(ridgeNear, ridgeFar, u, center.xz);
    return OUT;
}

float4 particle_fragment(PartOut IN) : SV_Target {
    float r2 = dot(IN.uv, IN.uv);
    if (r2 > 1.0f) discard;

    float3 P = IN.worldPos;
    float3 camPos = u.camPosTime.xyz;
    float3 V = normalize(camPos - P);
    float3 L = normalize(u.sunDirMicro.xyz);
    /* (The browser's lights, as a grain of snow facing a little up takes them: `BrowserLight`.) */
    BrowserLight bl = browserLightOf(u);
    float3 sunColor = bl.sun;
    float3 ambient = landSkyLight(bl, 0.36f);

    float shadow = sampleSunShadow(shadowMap, u.shadowVP, P, float3(0.0f, 1.0f, 0.0f), L, u.fxFlags.x, false);
    float sunVis = min(shadow, IN.ridgeLit) * sampleCloudLit(P.xz, u.camPosTime.w, u.fxFlags.y);
    float3 torchLit = evalTorchLight(P, float3(0.0f, 1.0f, 0.0f), u);

    if (IN.kind > 3.5f) {
        /* Cold-air exhaled breath vapor: soft sunlit/torchlit mist drifting off horse muzzle and rider head. */
        float wisp = 0.72f + 0.28f * sin(IN.uv.x * 4.5f + IN.phase) * cos(IN.uv.y * 4.5f - IN.phase);
        float soft = pow(max(1.0f - r2, 0.0f), 1.9f) * wisp;
        float fwd = pow(max(dot(-V, L), 0.0f), 2.2f);
        float3 breathLit = float3(0.95f, 0.97f, 1.00f) * (ambient * 0.80f + sunColor * ((0.52f + 0.75f * fwd) * sunVis) + torchLit * 1.4f);
        breathLit = applyAlpineFog(breathLit, P, u);
        return float4(maybeToneMap(breathLit, u), soft * IN.alpha);
    }

    if (IN.kind > 2.5f) {
        /* Sparkling airborne ice-crystal grains kicked up by skis (respects live sun/cloud/night lighting). */
        float r = sqrt(r2);
        float star = max(exp(-abs(IN.uv.x) * 7.0f) * (1.0f - r), exp(-abs(IN.uv.y) * 7.0f) * (1.0f - r));
        float core = pow(max(1.0f - r2, 0.0f), 2.4f);
        float twinkle = pow(max(0.5f + 0.5f * sin(u.camPosTime.w * 19.0f + IN.phase + dot(V, L) * 9.0f), 0.0f), 3.0f);
        float3 prism = 1.0f + 0.22f * cos(IN.phase + float3(0.0f, 2.094f, 4.188f));
        float3 grainLit = (ambient * 0.32f + sunColor * (0.45f + twinkle * 2.8f) * sunVis + torchLit * 1.25f) * prism;
        grainLit = applyAlpineFog(grainLit, P, u);
        float a = saturate((core * 0.7f + star * 0.9f) * (0.35f + 0.65f * twinkle) * IN.alpha);
        return float4(maybeToneMap(grainLit, u), a);
    }

    if (IN.kind > 1.5f) {
        /* Warm village hearth chimney smoke with subtle organic curl breakup and live sky/dusk tinting. */
        float curl = 0.76f + 0.24f * sin(IN.uv.x * 5.2f + u.camPosTime.w * 1.1f + IN.phase) * cos(IN.uv.y * 4.8f - IN.phase);
        float puff = pow(max(1.0f - r2, 0.0f), 1.5f) * curl;
        float3 smokeTint = lerp(float3(0.86f, 0.88f, 0.92f), float3(1.02f, 0.78f, 0.64f), u.wxParams.x * 0.45f);
        float3 smokeLit = smokeTint * (ambient * 0.85f + sunColor * (0.45f * sunVis) + torchLit * 0.5f);
        smokeLit = applyAlpineFog(smokeLit, P, u);
        return float4(maybeToneMap(smokeLit, u), puff * IN.alpha * 0.68f);
    }

    if (IN.kind > 0.5f) {
        /* Lit & shadowed ski powder spray with forward-scattered silver sun rim */
        float soft = pow(1.0f - r2, 1.8f);
        float fwd = pow(max(dot(-V, L), 0.0f), 2.5f);
        float3 sprayLit = float3(0.95f, 0.97f, 1.00f) * (ambient * 0.72f + sunColor * ((0.55f + 0.65f * fwd) * sunVis) + torchLit);
        sprayLit = applyAlpineFog(sprayLit, P, u);
        return float4(maybeToneMap(sprayLit, u), soft * IN.alpha);
    }

    /* Falling snowflakes tinted by sky, sun, warm night torchlight, and fog */
    float soft = smoothstep(1.0f, 0.15f, r2);
    float3 flakeLit = float3(0.98f, 0.99f, 1.00f) * (ambient * 0.78f + sunColor * (0.48f * sunVis) + torchLit * 1.8f);
    flakeLit = applyAlpineFog(flakeLit, P, u);
    return float4(maybeToneMap(flakeLit, u), soft * IN.alpha);
}

/* ---------------- 7. HDR Selective Bloom & AgX Filmic Tone Mapping Post-FX ---------------- */

struct PostOut {
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

/* One triangle over the whole target. NDC y is up and a texture's first row is its top in both Metal and
 * Direct3D, so the uv carries over unchanged: (-1, -1), the bottom left, reads (0, 1). The triangle winds
 * counter-clockwise on screen, so the host draws it with culling off, as Metal does by default. */
PostOut post_vertex(uint vid : SV_VertexID) {
    static const float2 pos[3] = { float2(-1.0f, -1.0f), float2(3.0f, -1.0f), float2(-1.0f, 3.0f) };
    PostOut OUT;
    OUT.position = float4(pos[vid], 0.0f, 1.0f);
    OUT.uv = float2(pos[vid].x * 0.5f + 0.5f, 0.5f - pos[vid].y * 0.5f);
    return OUT;
}

float4 bloom_extract_fragment(PostOut IN) : SV_Target {
    /* Metal's `constexpr sampler sLin(filter::linear, address::clamp_to_edge)` is the host's `sLin` (s0). */
    /* The browser's glare (`glareOf` in `game/slope.ts`): only what is brighter than sunlit snow, the sun's disc, glints, fire, flashes,
     * by its brightest channel, none below the threshold (1.05) and all above twice it; and none brighter than the sun's disc. (Taken by
     * luminance from 0.89 had let the snow in sun through, which veiled the whole picture.) */
    float3 c = hdrTex.Sample(sLin, IN.uv).rgb;
    float most = max(c.r, max(c.g, c.b));
    float thr = pu.texelDir.z;
    return float4(min(c * smoothstep(thr, thr * 2.0f, most), (float3)32.0f), 1.0f);
}

static float linearViewDepth(float rawD, float zNear, float zFar) {
    return (zNear * zFar) / max(zFar - rawD * (zFar - zNear), 1e-4f);
}

/* Min-depth resolve for MSAA depth targets so foreground skier edges never bleed background depth into DoF/motion blur. */
float depth_resolve_ms_fragment(PostOut IN) : SV_Target {
    uint w, h, samples;
    depthMsaaTex.GetDimensions(w, h, samples);
    int2 px = int2(IN.position.xy);
    float d = 1.0f;
    [loop] for (uint i = 0; i < samples; i++) {
        d = min(d, depthMsaaTex.Load(px, (int)i));
    }
    return d;
}

/* Premultiplied foreground-excluded background blur extract (`bgMask` in `game/slope.ts` L11096-11101):
 * pixels nearer than `1.2 * focusDist` contribute zero colour and zero alpha, preventing dark halo bleed from the horse/rider. */
float4 dof_extract_fragment(PostOut IN) : SV_Target {
    float3 c = hdrTex.SampleLevel(sLin, IN.uv, 0.0f).rgb;
    float d  = linearViewDepth(depthTex.SampleLevel(sLin, IN.uv, 0.0f), pu.blurParams.z, pu.blurParams.w);
    float focus = max(abs(pu.blurParams.x), 3.0f);
    float bgMask = smoothstep(focus * 1.2f, focus * 2.2f, d);
    return float4(c * bgMask, bgMask);
}

float4 bloom_blur_fragment(PostOut IN) : SV_Target {
    /* Metal's `constexpr sampler sLin(filter::linear, address::clamp_to_edge)` is the host's `sLin` (s0).
     * Preserves all 4 channels so the same separable Gaussian blurs both selective bloom and premultiplied DoF! */
    static const float w[5] = { 0.227027f, 0.1945946f, 0.1216216f, 0.054054f, 0.016216f };
    float2 stepUV = pu.texelDir.xy;
    float4 acc = srcTex.Sample(sLin, IN.uv) * w[0];
    [unroll] for (int i = 1; i < 5; i++) {
        float2 off = stepUV * float(i) * 1.35f;
        acc += srcTex.Sample(sLin, IN.uv + off) * w[i];
        acc += srcTex.Sample(sLin, IN.uv - off) * w[i];
    }
    return acc;
}

/* Blender / Troy Sobotka AgX Filmic Tone Mapping (exact parity with WebGPU AgXToneMapping!) */
static float3 agxDefaultContrastApprox(float3 x) {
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
 * Inputs and outputs are Linear-sRGB: the AgX contrast sigmoid outputs gamma-2.2 encoded values, so we MUST linearize
 * via `pow(v, 2.2)` before converting back to Linear-sRGB for the single `linearToSrgb` pass in `sampleTM` (omitting
 * `pow(v, 2.2)` double-gamma-encoded every pixel and severely overexposed sunlit snow and midtones). */
static float3 agxToneMap(float3 col) {
    /* Column vectors of Three.js's column-major matrices stored as HLSL rows so `mul(v, M)` == GLSL `M * v`. */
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
    float3 v = mul(max(col, (float3)0.0f), linearSrgbToRec2020);
    v = mul(v, agxInset);
    v = max(v, (float3)1e-10f);
    v = log2(v);
    v = (v - (-12.47393f)) / (4.026069f - (-12.47393f));
    v = saturate(v);
    v = agxDefaultContrastApprox(v);
    v = mul(v, agxOutset);
    v = pow(max(v, (float3)0.0f), (float3)2.2f);
    v = mul(v, linearRec2020ToSrgb);
    return saturate(v);
}

/* Khronos PBR Neutral tone mapping matching Three.js `NeutralToneMapping`. */
static float3 neutralToneMap(float3 c) {
    float x = min(c.r, min(c.g, c.b));
    float offset = (x < 0.08f) ? (x - 6.25f * x * x) : 0.04f;
    c -= offset;
    float peak = max(c.r, max(c.g, c.b));
    if (peak < 0.76f) return c;
    float d = 1.0f - 0.76f;
    float newPeak = 1.0f - d * d / (peak + d - 0.76f);
    c *= (newPeak / max(peak, 1e-5f));
    float g = 1.0f - 1.0f / (0.15f * (peak - newPeak) + 1.0f);
    return lerp(c, (float3)newPeak, g);
}

/* `photoTone` in `game/slopeSky.ts`: straight through the darks and the middle, then over a shoulder, hue held as it brightens. */
static float3 photoTone(float3 c) {
    const float from = 0.45f, over = 0.55f;
    float3 lit = max(c, (float3)0.0f);
    float most = max(max(lit.r, max(lit.g, lit.b)), 1e-4f);
    float3 each = min(lit, (float3)from) + (1.0f - exp(max(lit - from, (float3)0.0f) / -over)) * over;
    float top = min(most, from) + (1.0f - exp(max(most - from, 0.0f) / -over)) * over;
    float3 held = lerp(lit / most, (float3)1.0f, saturate((most - 1.0f) / (most + 2.0f)) * 0.6f) * top;
    return lerp(each, held, 0.6f);
}

static float3 applySelectedToneMap(float3 hdr, float mode) {
    if (mode > 2.5f) return saturate(photoTone(hdr));
    if (mode > 1.5f) return saturate(neutralToneMap(max(hdr, (float3)0.0f)));
    if (mode > 0.5f) return agxToneMap(hdr);
    /* three's ACESFilmicToneMapping, as the browser's (`game/slope.ts`: ACES, at an exposure of 1.02) */
    return saturate(acesFilm(max(hdr, (float3)0.0f)));
}

/* Weather-adaptive alpine color grading matching browser Phase 1 (`LOOKS.alpine` -> `overcast` -> `night`): shadow/highlight split tint,
 * adaptive S-curve/saturation/vignette, and Jimenez IGN anti-banding dither. */
static float3 browserGrade(float3 c, float2 uv, float2 pixel, float night, float over) {
    const float3 W = float3(0.2126f, 0.7152f, 0.0722f);
    float3 shTint = lerp(lerp(float3(0.95f, 0.985f, 1.05f), float3(0.97f, 1.00f, 1.03f), over), float3(0.88f, 0.94f, 1.12f), night);
    float3 hiTint = lerp(lerp(float3(1.01f, 1.00f, 0.98f), float3(1.00f, 1.00f, 1.01f), over), float3(1.04f, 0.98f, 0.94f), night);
    float l0 = dot(c, W);
    float3 tinted = c * lerp(shTint, hiTint, smoothstep(0.15f, 0.75f, l0));
    float curve = lerp(0.20f, 0.12f, over) + 0.04f * night;
    float sat   = lerp(1.06f, 0.84f, over);
    float fade  = lerp(0.01f, 0.04f, over);
    float vig   = 0.22f + 0.06f * night;
    float3 curved = lerp(tinted, tinted * tinted * (3.0f - 2.0f * tinted), curve);
    float3 rich = lerp((float3)dot(curved, W), curved, sat);
    float3 faded = lerp(rich, (float3)1.0f, fade);
    float edge = length((uv - 0.5f) * float2(1.0f, 0.78f));
    float grain = (frac(frac(dot(pixel, float2(0.06711056f, 0.00583715f))) * 52.9829189f) - 0.5f) / 255.0f;
    return faded * lerp(1.0f, 1.0f - vig, smoothstep(0.32f, 0.8f, edge)) + grain;
}

static float lumaOf(float3 c) {
    return dot(c, float3(0.299f, 0.587f, 0.114f));
}

/* Temporal Anti-Aliasing (TAA) Resolve Pass: 3x3 neighborhood min/max variance clamp + temporal blend */
float4 taa_resolve_fragment(PostOut IN) : SV_Target {
    /* Metal's `constexpr sampler sLin(filter::linear, address::clamp_to_edge)` is the host's `sLin` (s0). */
    float2 px = pu.texelDir.xy;
    float3 c  = currTex.Sample(sLin, IN.uv).rgb;
    float3 n  = currTex.Sample(sLin, IN.uv + float2( 0.0f, -px.y)).rgb;
    float3 s  = currTex.Sample(sLin, IN.uv + float2( 0.0f,  px.y)).rgb;
    float3 e  = currTex.Sample(sLin, IN.uv + float2( px.x,  0.0f)).rgb;
    float3 w  = currTex.Sample(sLin, IN.uv + float2(-px.x,  0.0f)).rgb;
    float3 ne = currTex.Sample(sLin, IN.uv + float2( px.x, -px.y)).rgb;
    float3 nw = currTex.Sample(sLin, IN.uv + float2(-px.x, -px.y)).rgb;
    float3 se = currTex.Sample(sLin, IN.uv + float2( px.x,  px.y)).rgb;
    float3 sw = currTex.Sample(sLin, IN.uv + float2(-px.x,  px.y)).rgb;

    float3 m1 = (c + n + s + e + w + ne + nw + se + sw) * (1.0f / 9.0f);
    float3 m2 = (c*c + n*n + s*s + e*e + w*w + ne*ne + nw*nw + se*se + sw*sw) * (1.0f / 9.0f);
    float3 sigma = sqrt(max(m2 - m1 * m1, (float3)0.0f));
    float3 cMin = m1 - sigma * 1.15f;
    float3 cMax = m1 + sigma * 1.15f;

    float2 histUV = IN.uv;
    float histW = pu.params1.z;
    if (histW > 0.001f) {
        float rawD = depthTex.SampleLevel(sLin, IN.uv, 0.0f);
        float4 ndc = float4(IN.uv.x * 2.0f - 1.0f, 1.0f - IN.uv.y * 2.0f, rawD, 1.0f);
        float4 wp = mul(ndc, pu.invViewProj);
        wp /= max(abs(wp.w), 1e-5f) * (wp.w < 0.0f ? -1.0f : 1.0f);
        float4 prevClip = mul(float4(wp.xyz, 1.0f), pu.prevViewProj);
        if (prevClip.w > 0.01f) {
            histUV = float2(prevClip.x / prevClip.w * 0.5f + 0.5f, 0.5f - prevClip.y / prevClip.w * 0.5f);
            if (histUV.x < 0.0f || histUV.x > 1.0f || histUV.y < 0.0f || histUV.y > 1.0f) histW = 0.0f;
        } else {
            histW = 0.0f;
        }
    }
    float3 hist = clamp(histTex.Sample(sLin, clamp(histUV, (float2)0.001f, (float2)0.999f)).rgb, cMin, cMax);
    float3 outC = lerp(c, hist, histW);
    return float4(outC, 1.0f);
}

/* Metal's lambda `sampleTM` in `composite_agx_fragment`, which captured `exposure` and `tmMode` (and the
 * textures, the sampler and `pu`, globals here): HLSL has no lambdas, so it is a function given those two.
 * FXAA calls it inside a branch that differs from pixel to pixel, where a pixel's neighbours may not run it;
 * `sLin` has no mips (Metal's samples level 0 whatever the gradients), so it samples level 0 outright. */
/* Sample linear HDR scene with browser distance DoF and optional 8-tap Jimenez-dithered camera motion blur (`game/slope.ts` L11077-11129). */
static float3 sampleSceneBlurred(float2 uv, float2 pixel, bool doMotion) {
    float blurLevel = pu.params1.w;
    if (blurLevel <= 0.001f) return hdrTex.SampleLevel(sLin, uv, 0.0f).rgb;

    float rawD = depthTex.SampleLevel(sLin, uv, 0.0f);
    float depthHere = linearViewDepth(rawD, pu.blurParams.z, pu.blurParams.w);
    float softBack = pu.blurParams.x < 0.0f ? 0.0f : blurLevel; /* (negative: the backdrop stays sharp) */
    float focus = max(abs(pu.blurParams.x), 3.0f);
    float shutter = pu.blurParams.y;

    float3 smeared = hdrTex.SampleLevel(sLin, uv, 0.0f).rgb;
    if (doMotion && shutter > 0.001f) {
        float4 ndc = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, rawD, 1.0f);
        float4 wp = mul(ndc, pu.invViewProj);
        wp /= max(abs(wp.w), 1e-5f) * (wp.w < 0.0f ? -1.0f : 1.0f);
        float4 prevClip = mul(float4(wp.xyz, 1.0f), pu.prevViewProj);
        if (prevClip.w > 0.01f) {
            float2 prevUV = float2(prevClip.x / prevClip.w * 0.5f + 0.5f, 0.5f - prevClip.y / prevClip.w * 0.5f);
            float2 moved = uv - prevUV;
            /* Keep skier/horse near `focus` sharp; smear foreground snow & passing mountains (`slope.ts` L11080-11092). */
            float focusMask = smoothstep(0.12f, 0.40f, abs(depthHere - focus) / focus);
            float2 streak = moved * shutter * focusMask;
            float slen = length(streak);
            float2 smear = streak * min(1.0f, 0.04f / max(slen, 1e-5f));
            float2 pxVel = smear / max(pu.texelDir.xy, (float2)1e-6f);
            if (length(pxVel) > 0.1f) {
                float off = frac(frac(dot(pixel, float2(0.06711056f, 0.00583715f))) * 52.9829189f);
                float3 sum = (float3)0.0f;
                [unroll] for (int i = 0; i < 8; i++) {
                    float2 suv = clamp(uv + smear * ((float(i) + off) * 0.125f - 0.5f), (float2)0.001f, (float2)0.999f);
                    sum += min(hdrTex.SampleLevel(sLin, suv, 0.0f).rgb, (float3)2.0f); /* a glint drawn out is not a white dash */
                }
                smeared = sum * 0.125f;
            }
        }
    }

    float4 softPremul = dofTex.SampleLevel(sLin, uv, 0.0f);
    float3 soft = softPremul.rgb / max(softPremul.a, 0.001f);
    float away = smoothstep(focus * 2.2f, focus * 9.0f, depthHere)
               * min(0.95f, softBack * 0.85f)
               * smoothstep(0.05f, 0.35f, softPremul.a);
    return lerp(smeared, soft, away);
}

static float3 sampleTM(float2 uv, float2 pixel, float exposure, float tmMode, bool doMotion) {
    float3 h = sampleSceneBlurred(uv, pixel, doMotion);
    float3 b = bloomTex.SampleLevel(sLin, uv, 0.0f).rgb * pu.params0.x;
    /* (Tone-mapped and encoded to sRGB as the browser's `renderOutput` is, before its smoothing and its grade, which both work on the
     * screen's tones.) */
    return linearToSrgb(applySelectedToneMap((h + b) * exposure, tmMode));
}

/* Final HDR Composite: Distance DoF + Camera Motion Blur + Selective Bloom + Tone Map (ACES/AgX/Neutral) + Optional FXAA 3.11! */
float4 composite_agx_fragment(PostOut IN) : SV_Target {
    /* Metal's `constexpr sampler sLin(filter::linear, address::clamp_to_edge)` is the host's `sLin` (s0). */
    float exposure = pu.texelDir.w;
    float tmMode   = pu.params1.x;
    bool  fxaaOn   = (pu.params1.y > 0.5f);

    float3 col = sampleTM(IN.uv, IN.position.xy, exposure, tmMode, true);
    if (fxaaOn) {
        /* FXAA 3.11 luma-contrast edge detection & sub-pixel anti-aliasing */
        float2 px = pu.texelDir.xy;
        float3 rgbNW = sampleTM(IN.uv + float2(-px.x, -px.y), IN.position.xy, exposure, tmMode, false);
        float3 rgbNE = sampleTM(IN.uv + float2( px.x, -px.y), IN.position.xy, exposure, tmMode, false);
        float3 rgbSW = sampleTM(IN.uv + float2(-px.x,  px.y), IN.position.xy, exposure, tmMode, false);
        float3 rgbSE = sampleTM(IN.uv + float2( px.x,  px.y), IN.position.xy, exposure, tmMode, false);
        float lM  = lumaOf(col);
        float lNW = lumaOf(rgbNW), lNE = lumaOf(rgbNE), lSW = lumaOf(rgbSW), lSE = lumaOf(rgbSE);
        float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
        float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
        if (lMax - lMin > max(0.0312f, lMax * 0.125f)) {
            float2 dir = float2(-((lNW + lNE) - (lSW + lSE)),
                                 ((lNW + lSW) - (lNE + lSE)));
            float dirRed = max((lNW + lNE + lSW + lSE) * (0.25f * 0.125f), 1.0f / 128.0f);
            float rcpDirMin = 1.0f / (min(abs(dir.x), abs(dir.y)) + dirRed);
            dir = clamp(dir * rcpDirMin, (float2)-8.0f, (float2)8.0f) * px;
            float3 rgbA = 0.5f * (sampleTM(IN.uv + dir * (1.0f / 3.0f - 0.5f), IN.position.xy, exposure, tmMode, false) +
                                  sampleTM(IN.uv + dir * (2.0f / 3.0f - 0.5f), IN.position.xy, exposure, tmMode, false));
            float3 rgbB = rgbA * 0.5f + 0.25f * (sampleTM(IN.uv + dir * -0.5f, IN.position.xy, exposure, tmMode, false) +
                                                 sampleTM(IN.uv + dir *  0.5f, IN.position.xy, exposure, tmMode, false));
            float lB = lumaOf(rgbB);
            col = (lB < lMin || lB > lMax) ? rgbA : rgbB;
        }
    }

    /* Weather-adaptive alpine grade, vignette, and combat hurt crimson edge pulse */
    col = browserGrade(col, IN.uv, IN.position.xy, pu.params0.z, pu.params0.w);
    float2 centered = IN.uv * 2.0f - 1.0f;
    float r2 = dot(centered, centered);
    if (pu.params0.y > 0.01f) {
        float edge = smoothstep(0.30f, 1.35f, r2) * pu.params0.y;
        col = lerp(col, float3(0.88f, 0.12f, 0.10f), saturate(edge * 0.65f));
    }
    return float4(col, 1.0f);
}
