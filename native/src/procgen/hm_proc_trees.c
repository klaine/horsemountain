#include "hm_proc_trees.h"

#include <math.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const float SNOWED_RGB[3] = { 0.80f, 0.84f, 0.90f };

typedef struct {
    float lean_x, lean_z;
    float lean_at, lean;
    float bow_at, bow;
    float ox, oy, oz;
    float H;
    float inv_s;
    float girth;
    bool is_pine;
} tree_axis_params;

static hm_vec3 eval_tree_axis(const tree_axis_params *p, float t) {
    float bend = sinf(t * (float)M_PI) * 0.5f;
    if (p->is_pine) {
        return hm_v3(
            p->ox + cosf(p->lean_at) * p->lean * t * p->H * p->inv_s + cosf(p->bow_at) * p->bow * bend,
            p->oy + t * p->H * p->inv_s,
            p->oz + sinf(p->lean_at) * p->lean * t * p->H * p->inv_s + sinf(p->bow_at) * p->bow * bend
        );
    }
    return hm_v3(
        p->ox + p->lean_x * t * p->H * p->inv_s + cosf(p->bow_at) * p->bow * bend,
        p->oy + t * p->H * p->inv_s,
        p->oz + p->lean_z * t * p->H * p->inv_s + sinf(p->bow_at) * p->bow * bend
    );
}

static float pine_thick_at(const tree_axis_params *p, float t) {
    return p->girth * (1.0f - 0.8f * powf(t, 1.15f)) + 0.014f * p->inv_s;
}

static void lay_limb_textured(hm_proc_geom *wood,
                              const hm_vec3 *pts, const float *rad, int count,
                              int sides, float br, float bg, float bb,
                              float along0, float inv_scale,
                              bool lumpy, float flute_amp, int flute_lobes, float flute_phase,
                              float open_base, float open_top, uint32_t lump_seed,
                              hm_proc_mat mat) {
    if (count < 2) return;
    float total_len = 0.0f;
    for (int j = 1; j < count; j++) total_len += hm_v3_len(hm_v3_sub(pts[j], pts[j - 1]));
    if (total_len < 1e-5f) return;

    float r0_m = rad[0] / fmaxf(inv_scale, 1e-4f);
    int wraps = (int)floorf((6.2831853f * r0_m) / 0.7f + 0.5f);
    if (wraps < 1) wraps = 1;

    hm_vec3 side = hm_v3(1, 0, 0), fore = hm_v3(0, 0, 1);
    int ring_stride = sides + 1;
    hm_vec3 *ring_p = (hm_vec3 *)malloc((size_t)(count * ring_stride) * sizeof(hm_vec3));
    hm_vec3 *ring_n = (hm_vec3 *)malloc((size_t)(count * ring_stride) * sizeof(hm_vec3));
    float   *ring_v = (float   *)malloc((size_t)count * sizeof(float));
    if (!ring_p || !ring_n || !ring_v) { free(ring_p); free(ring_n); free(ring_v); return; }

    float v_coord = along0, run = 0.0f;
    for (int j = 0; j < count; j++) {
        int j0 = j > 0 ? j - 1 : 0;
        int j1 = j + 1 < count ? j + 1 : count - 1;
        hm_vec3 dir = hm_v3_norm(hm_v3_sub(pts[j1], pts[j0]));
        if (j == 0) {
            hm_vec3 ref = (fabsf(dir.y) > 0.9f) ? hm_v3(1, 0, 0) : hm_v3(0, 1, 0);
            side = hm_v3_norm(hm_v3_cross(dir, ref));
        } else {
            side = hm_v3_norm(hm_v3_sub(side, hm_v3_scale(dir, hm_v3_dot(side, dir))));
        }
        fore = hm_v3_cross(dir, side);
        if (j > 0) {
            float step = hm_v3_len(hm_v3_sub(pts[j], pts[j - 1]));
            v_coord += step / fmaxf(inv_scale, 1e-4f) * 0.5f;
            run += step;
        }
        ring_v[j] = v_coord;
        float t = run / total_len;
        float fade = fmaxf(0.0f, 1.0f - t / 0.5f);

        for (int i = 0; i <= sides; i++) {
            float a = ((float)(i % sides) / (float)sides) * 6.2831853f;
            float ca = cosf(a), sa = sinf(a);
            hm_vec3 out = hm_v3_add(hm_v3_scale(side, ca), hm_v3_scale(fore, sa));
            float swell = 1.0f + flute_amp * fade * cosf((float)flute_lobes * a + flute_phase);
            if (lumpy) {
                float ln = sinf(ca * 3.1f + t * 9.0f + (float)(lump_seed & 31u))
                         * cosf(sa * 3.7f - t * 7.0f + (float)((lump_seed >> 5) & 31u));
                swell += 0.045f * ln;
            }
            float rr = rad[j] * swell;
            ring_p[j * ring_stride + i] = hm_v3_add(pts[j], hm_v3_scale(out, rr));
            ring_n[j * ring_stride + i] = out;
        }
    }

    float mid = (float)mat;
    for (int j = 0; j < count - 1; j++) {
        float t0 = (float)j / (float)(count - 1);
        float t1 = (float)(j + 1) / (float)(count - 1);
        float op0 = hm_lerpf(open_base, open_top, t0);
        float op1 = hm_lerpf(open_base, open_top, t1);
        for (int i = 0; i < sides; i++) {
            float u0 = ((float)i / (float)sides) * (float)wraps;
            float u1 = ((float)(i + 1) / (float)sides) * (float)wraps;
            int a = j * ring_stride + i, b = a + 1;
            int c = (j + 1) * ring_stride + i, d = c + 1;
            hm_proc_vert va = { ring_p[a].x, ring_p[a].y, ring_p[a].z, ring_n[a].x, ring_n[a].y, ring_n[a].z, u0, ring_v[j], br, bg, bb, 0.0f, op0, mid };
            hm_proc_vert vb = { ring_p[b].x, ring_p[b].y, ring_p[b].z, ring_n[b].x, ring_n[b].y, ring_n[b].z, u1, ring_v[j], br, bg, bb, 0.0f, op0, mid };
            hm_proc_vert vc = { ring_p[c].x, ring_p[c].y, ring_p[c].z, ring_n[c].x, ring_n[c].y, ring_n[c].z, u0, ring_v[j + 1], br, bg, bb, 0.0f, op1, mid };
            hm_proc_vert vd = { ring_p[d].x, ring_p[d].y, ring_p[d].z, ring_n[d].x, ring_n[d].y, ring_n[d].z, u1, ring_v[j + 1], br, bg, bb, 0.0f, op1, mid };
            /* CCW outward winding so FrontSide (Browser Three.js) and Metal both render every bark face */
            hm_pg_push(wood, va); hm_pg_push(wood, vd); hm_pg_push(wood, vc);
            hm_pg_push(wood, va); hm_pg_push(wood, vb); hm_pg_push(wood, vd);
        }
    }
    free(ring_p); free(ring_n); free(ring_v);
}

static void emit_tree_card(hm_proc_tree_out *out,
                           hm_vec3 pos, hm_vec3 bx, hm_vec3 by, hm_vec3 bz,
                           float sx, float sy, float sz,
                           hm_vec3 crown_c,
                           float r, float g, float b,
                           float face_up,
                           int kind,
                           bool apply_winter_snow) {
    if (apply_winter_snow) {
        float dx = pos.x - crown_c.x;
        float dy = pos.y - crown_c.y;
        float dz = pos.z - crown_c.z;
        float len = sqrtf(dx * dx + dy * dy + dz * dz);
        float crown_up = len > 1e-4f ? (dy / len) : 0.0f;
        float drift = hm_proc_fbm2(pos.x * 0.45f + 3.1f, pos.z * 0.45f + pos.y * 0.25f, 2);
        float snow = hm_proc_smooth((crown_up * 0.45f + face_up * 0.45f + (drift - 0.45f) * 0.5f - 0.34f) / 0.38f);
        if (snow > 0.01f) {
            float w = snow * 0.56f;
            r += (SNOWED_RGB[0] - r) * w;
            g += (SNOWED_RGB[1] - g) * w;
            b += (SNOWED_RGB[2] - b) * w;
        }
    }

    hm_proc_card c;
    c.m[0]  = bx.x * sx; c.m[1]  = bx.y * sx; c.m[2]  = bx.z * sx; c.m[3]  = 0.0f;
    c.m[4]  = by.x * sy; c.m[5]  = by.y * sy; c.m[6]  = by.z * sy; c.m[7]  = 0.0f;
    c.m[8]  = bz.x * sz; c.m[9]  = bz.y * sz; c.m[10] = bz.z * sz; c.m[11] = 0.0f;
    c.m[12] = pos.x;     c.m[13] = pos.y;     c.m[14] = pos.z;     c.m[15] = 1.0f;
    c.cx = crown_c.x; c.cy = crown_c.y; c.cz = crown_c.z;
    c.r = r; c.g = g; c.b = b;
    c.face_up = face_up;
    c.kind = (float)kind;
    hm_pt_push_card(out, c);
}

static void emit_pine_brush(hm_proc_tree_out *out, hm_prng *rng,
                            hm_vec3 at, hm_vec3 way, float bsz, float light,
                            hm_vec3 heart, float inv_s,
                            float nr, float ng, float nb,
                            bool apply_winter_snow) {
    hm_vec3 by = hm_v3_norm(hm_v3_add(hm_v3_scale(way, 0.7f), hm_v3(0, 1, 0)));
    hm_vec3 ref = (fabsf(by.y) > 0.95f) ? hm_v3(1, 0, 0) : hm_v3(0, 1, 0);
    hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, ref));
    hm_vec3 bz = hm_v3_cross(bx, by);
    hm_vec3 cc = hm_v3((at.x + heart.x) * 0.5f, fminf(at.y, heart.y) - 1.2f * inv_s, (at.z + heart.z) * 0.5f);
    float tvar = hm_prng_range(rng, 0.75f, 1.22f);
    float cr = nr * tvar * light;
    float cg = ng * tvar * hm_prng_range(rng, 0.93f, 1.07f) * light;
    float cb = nb * tvar * light;
    float face_up = hm_clampf(fmaxf(fabsf(by.y), fabsf(bz.y)), 0.0f, 1.0f);
    float a = hm_prng_range(rng, 0.0f, (float)M_PI);
    float ca = cosf(a), sa = sinf(a);
    hm_vec3 rbx = hm_v3_add(hm_v3_scale(bx, ca), hm_v3_scale(bz, sa));
    hm_vec3 rbz = hm_v3_sub(hm_v3_scale(bz, ca), hm_v3_scale(bx, sa));
    hm_vec3 cpos = hm_v3_sub(at, hm_v3_scale(by, bsz * 0.12f));
    if (out) emit_tree_card(out, cpos, rbx, by, rbz, bsz * 0.85f, bsz, bsz * 0.85f, cc, cr, cg, cb, face_up, 1, apply_winter_snow);
}

static void grow_pine_limb(hm_proc_tree_out *out, hm_prng *rng,
                           hm_vec3 from, float az, float rise, float length, float thick,
                           int level, float f, bool rich, float inv_scale,
                           hm_vec3 heart, float R,
                           float br, float bg, float bb,
                           float nr, float ng, float nb,
                           bool apply_winter_snow) {
    int steps = (level == 0) ? 4 : (level == 1 ? 3 : 2);
    hm_vec3 pts[6], ways[6];
    float rads[6];
    pts[0] = from;
    rads[0] = thick;
    hm_vec3 d = hm_v3(cosf(az) * cosf(rise), sinf(rise), sinf(az) * cosf(rise));
    ways[0] = d;
    hm_vec3 p = from;
    for (int s = 1; s <= steps; s++) {
        float jitter = (level == 0) ? 0.13f : 0.20f;
        d.x += hm_prng_range(rng, -1.0f, 1.0f) * jitter;
        d.y += hm_prng_range(rng, -0.5f, 0.5f) * jitter + ((level == 0) ? 0.03f : 0.16f) + ((level == 0) ? 0.13f : 0.20f) * ((float)s / (float)steps);
        d.z += hm_prng_range(rng, -1.0f, 1.0f) * jitter;
        d = hm_v3_norm(d);
        p = hm_v3_add(p, hm_v3_scale(d, length / (float)steps));
        pts[s] = p;
        rads[s] = thick * (1.0f - 0.62f * ((float)s / (float)steps));
        ways[s] = d;
    }
    int sides = (level == 0) ? (rich ? 6 : 4) : (level == 1 ? 4 : 3);
    float bark_at = hm_prng_range(rng, 0.0f, 3.0f);
    if (!rich) sides = 3;
    if (rich || level < 2) lay_limb_textured(&out->wood, pts, rads, steps + 1, sides, br, bg, bb,
                      bark_at, inv_scale, false, 0.0f, 3, 0.0f,
                      0.70f, 0.85f, rng->s, HM_MAT_BARK_PINE);

    bool last = (level >= 2);
    if (!last) {
        int n = (level == 0) ? hm_prng_int(rng, 3, 5) : hm_prng_int(rng, 2, 3);
        for (int k = 0; k < n; k++) {
            float t = 0.34f + 0.60f * (((float)k + hm_prng_range(rng, 0.1f, 0.9f)) / (float)n);
            float g = fminf((float)steps - 1e-4f, t * (float)steps);
            int idx = (int)g;
            hm_vec3 bp = hm_v3_add(hm_v3_scale(pts[idx], 1.0f - (g - (float)idx)), hm_v3_scale(pts[idx + 1], g - (float)idx));
            hm_vec3 bw = ways[idx + 1];
            float side = ((k % 2) ? 1.0f : -1.0f) * hm_prng_range(rng, 0.55f, 1.15f);
            float n_az = atan2f(bw.z, bw.x) + side;
            float n_rise = asinf(hm_clampf(bw.y, -0.9f, 0.9f)) + hm_prng_range(rng, 0.05f, 0.35f);
            grow_pine_limb(out, rng, bp, n_az, n_rise,
                           length * hm_prng_range(rng, 0.42f, 0.58f) * (1.0f - 0.28f * t),
                           thick * (0.52f - 0.15f * t), level + 1, f, rich, inv_scale,
                           heart, R, br, bg, bb, nr, ng, nb, apply_winter_snow);
        }
    }

    hm_vec3 end = pts[steps];
    float bsz = 1.12f * inv_scale * hm_prng_range(rng, 0.85f, 1.20f);
    float depth = fminf(1.0f, hm_v3_len(hm_v3_sub(end, heart)) / fmaxf(R * 1.1f, 0.05f));
    float light = (0.55f + 0.50f * depth) * (end.y < heart.y ? 0.85f : 1.0f) * (0.90f + 0.20f * f);
    /* (Grown simply, one brush to a last twig, large enough for its four, and none along the way.) */
    emit_pine_brush(rich || last ? out : NULL, rng, end, ways[steps], rich ? bsz : bsz * 1.6f, light, heart, inv_scale, nr, ng, nb, apply_winter_snow);
    if (last) {
        int extra = 3;
        for (int k = 0; k < extra; k++) {
            float t = hm_prng_range(rng, 0.30f, 0.90f);
            float g = fminf((float)steps - 1e-4f, t * (float)steps);
            int idx = (int)g;
            hm_vec3 bp = hm_v3_add(hm_v3_scale(pts[idx], 1.0f - (g - (float)idx)), hm_v3_scale(pts[idx + 1], g - (float)idx));
            hm_vec3 rv = hm_v3_norm(hm_v3(hm_prng_range(rng, -1, 1), hm_prng_range(rng, 0, 0.8f), hm_prng_range(rng, -1, 1)));
            hm_vec3 any = hm_v3_norm(hm_v3_add(hm_v3_scale(rv, 0.8f), ways[idx + 1]));
            emit_pine_brush(rich ? out : NULL, rng, hm_v3_add(bp, hm_v3_scale(any, bsz * 0.2f)), any, bsz * hm_prng_range(rng, 0.75f, 1.0f),
                            light * 0.9f, heart, inv_scale, nr, ng, nb, apply_winter_snow);
        }
    }
}

/*
 * Mountain birch and grey alder, in winter (asked: "create needed new tree species", for the Lyngen Alps, whose woods are birch to the
 * treeline). Bare: two to four thin crooked stems from one root, leaning apart (an alder straighter, one or two), limbs rising off
 * their upper two thirds, and at the limbs' ends and along them sprays of fine twigs, a card each (`kind` 3). There are few of
 * those, a bare crown being mostly air: a birch is a third of a spruce's work to draw. `detail` over a half grows it whole; under, with
 * fewer limbs, each of three sides, and fewer, broader sprays. The bark is one picture for both, white; an alder's is tinted grey by its points.
 * (An oak's and a beech's are pictures of their own, in the browser: `slopeTrees.ts`.)
 * And the others that stand among them there (asked: "If we miss tree species, create such"): aspen, one straight grey-green stem, bare far
 * up; rowan, a stem or three with limbs swept steeply up, its twigs reddish; and willow, low and broad, many stems leaning out, its twigs yellow.
 * And the Ahr valley's (asked: "you can create needed new plants"): oak, broad and crooked, its limbs heavy and near level; and beech, one smooth
 * grey stem, its many limbs swept up into a tall crown.
 */
typedef struct {
    float bark[3], twig[3];
    int stems[2];
    float lean[2], thick, crook, rise[2];
    /* How far a limb bends as it goes, up or down; how dark it is by its stem; where up the stem they begin, and how many and how long. */
    float bend, dark, first, many, reach;
} bare_habit;
static const bare_habit BARE[] = {
    /* birch  */ { { 0.96f, 0.95f, 0.93f }, { 1.0f, 0.96f, 0.98f }, { 2, 4 }, { 0.12f, 0.42f }, 0.50f, 0.15f, { 0.55f, 1.0f }, -0.24f, 0.46f, 0.38f, 1.0f, 1.0f },
    /* alder  */ { { 0.50f, 0.50f, 0.46f }, { 0.80f, 0.84f, 0.80f }, { 1, 2 }, { 0.02f, 0.12f }, 0.62f, 0.05f, { 0.55f, 1.0f }, 0.06f, 0.8f, 0.38f, 1.0f, 1.0f },
    /* aspen  */ { { 0.66f, 0.72f, 0.58f }, { 0.86f, 0.88f, 0.78f }, { 1, 1 }, { 0.02f, 0.10f }, 0.72f, 0.05f, { 0.45f, 0.85f }, 0.10f, 0.78f, 0.52f, 1.15f, 0.82f },
    /* rowan  */ { { 0.56f, 0.52f, 0.48f }, { 0.98f, 0.76f, 0.70f }, { 1, 3 }, { 0.05f, 0.20f }, 0.55f, 0.07f, { 0.85f, 1.2f }, 0.14f, 0.75f, 0.30f, 0.9f, 1.05f },
    /* willow */ { { 0.52f, 0.48f, 0.40f }, { 1.08f, 0.92f, 0.62f }, { 4, 6 }, { 0.40f, 0.80f }, 0.42f, 0.16f, { 0.6f, 1.1f }, 0.05f, 0.85f, 0.22f, 0.6f, 1.15f },
    /* oak    */ { { 0.86f, 0.84f, 0.80f }, { 0.74f, 0.68f, 0.62f }, { 1, 2 }, { 0.06f, 0.22f }, 0.95f, 0.12f, { 0.20f, 0.75f }, 0.12f, 0.82f, 0.26f, 1.45f, 1.55f },
    /* beech  */ { { 0.92f, 0.94f, 0.92f }, { 0.80f, 0.72f, 0.67f }, { 1, 1 }, { 0.0f, 0.08f }, 0.82f, 0.04f, { 0.55f, 1.05f }, 0.10f, 0.9f, 0.32f, 1.6f, 1.2f },
};
static void grow_bare_tree(uint32_t seed, const bare_habit *is, float ox, float oy, float oz, float H, float girth, float own,
                           bool whole, float inv_s, bool apply_winter_snow, hm_proc_tree_out *out) {
    hm_prng rng = { seed ? seed : 0x51A7u };
    const float br = is->bark[0], bg = is->bark[1], bb = is->bark[2], tr = is->twig[0], tg = is->twig[1], tb = is->twig[2];
    int stems = hm_prng_int(&rng, is->stems[0], is->stems[1]);
    hm_vec3 heart = hm_v3(ox, oy + H * 0.5f * inv_s, oz);
    float az0 = hm_prng_range(&rng, 0.0f, 6.2831853f);
    for (int s = 0; s < stems; s++) {
        float az = az0 + 6.2831853f * ((float)s + hm_prng_range(&rng, -0.25f, 0.25f)) / (float)stems;
        float lean = hm_prng_range(&rng, is->lean[0], is->lean[1]) * (stems == 1 ? 0.4f : 1.0f);
        float tall = H * (s == 0 ? 1.0f : hm_prng_range(&rng, 0.68f, 0.96f)) * inv_s;
        float thick = girth * is->thick * (s == 0 ? 1.0f : 0.78f) * inv_s;
        enum { N = 7 };
        hm_vec3 pts[N]; float rads[N];
        const int count = N;
        hm_vec3 p = hm_v3(ox + cosf(az) * 0.10f * inv_s, oy - 0.4f * inv_s, oz + sinf(az) * 0.10f * inv_s);
        /* Out first and then up, as snow that has lain on a birch when young leaves it bent, and crooked from joint to joint. */
        hm_vec3 d = hm_v3_norm(hm_v3(cosf(az) * lean * 1.6f, 1.0f, sinf(az) * lean * 1.6f));
        float step = (tall + 0.4f * inv_s) / (float)(count - 1), wob = is->crook;
        for (int k = 0; k < count; k++) {
            float t = (float)k / (float)(count - 1);
            pts[k] = p;
            rads[k] = thick * (k == 0 ? 1.25f : 1.0f - 0.86f * t) + 0.006f * inv_s;
            d = hm_v3_norm(hm_v3(d.x * 0.86f + hm_prng_range(&rng, -wob, wob), d.y, d.z * 0.86f + hm_prng_range(&rng, -wob, wob)));
            p = hm_v3_add(p, hm_v3_scale(d, step));
        }
        /* (Grown simply, every other joint of the same stem.) */
        hm_vec3 sp[N]; float sr[N];
        int sn = 0;
        for (int k = 0; k < count; k += whole ? 1 : 2) { sp[sn] = pts[k]; sr[sn++] = rads[k]; }
        lay_limb_textured(&out->wood, sp, sr, sn, whole ? 7 : 4, br, bg, bb, hm_prng_range(&rng, 0.0f, 3.0f), inv_s,
                          false, 0.0f, 3, 0.0f, 0.9f, 0.7f, rng.s, HM_MAT_BARK_BIRCH);

        int limbs = (int)(9.0f * (s == 0 ? 1.0f : 0.72f) * (0.75f + 0.35f * own) * is->many + 0.5f);
        for (int b = 0; b < limbs; b++) {
            float t = is->first + (0.96f - is->first) * (((float)b + hm_prng_range(&rng, 0.1f, 0.9f)) / (float)limbs);
            float g = fminf((float)count - 1.0001f, t * (float)(count - 1));
            int i = (int)g; float f = g - (float)i;
            hm_vec3 from = hm_v3_add(hm_v3_scale(pts[i], 1.0f - f), hm_v3_scale(pts[i + 1], f));
            float r = (rads[i] * (1.0f - f) + rads[i + 1] * f) * 0.5f;
            float a = az + 2.39996f * (float)b + hm_prng_range(&rng, -0.4f, 0.4f), rise = hm_prng_range(&rng, is->rise[0], is->rise[1]);
            float len = H * inv_s * hm_prng_range(&rng, 0.17f, 0.30f) * (1.15f - 0.7f * t) * is->reach;
            hm_vec3 w = hm_v3(cosf(a) * cosf(rise), sinf(rise), sinf(a) * cosf(rise));
            hm_vec3 lp[4]; float lr[4];
            const int ln = 4;
            for (int k = 0; k < ln; k++) {
                float u = (float)k / (float)(ln - 1);
                /* A birch's limbs arch over and hang at their ends; an alder's go on up. */
                lp[k] = hm_v3_add(from, hm_v3_add(hm_v3_scale(w, len * u), hm_v3(hm_prng_range(&rng, -0.05f, 0.05f) * len * u, is->bend * len * u * u, hm_prng_range(&rng, -0.05f, 0.05f) * len * u)));
                lr[k] = r * (1.0f - 0.78f * u) + 0.003f * inv_s;
            }
            /* (The limbs darker than the stems: young birch wood is brown before it is white.) */
            float dark = is->dark;
            hm_vec3 ends[2] = { lp[0], lp[3] }; float endr[2] = { lr[0], lr[3] };
            lay_limb_textured(&out->wood, whole ? lp : ends, whole ? lr : endr, whole ? ln : 2, whole ? 4 : 3, br * dark, bg * dark * 0.92f, bb * dark * 0.86f, 0.0f, inv_s,
                              false, 0.0f, 3, 0.0f, 0.8f, 0.85f, rng.s, HM_MAT_BARK_BIRCH);
            /* (Two to a limb, not three, and smaller: asked, "the leaved trees are a tad too thick bushy".) */
            hm_vec3 at0 = from, by0 = w; float sz0 = 0.0f;
            for (int q = 0; q < 2; q++) {
                float u = 0.56f + 0.40f * (float)q;
                float gg = fminf((float)ln - 1.0001f, u * (float)(ln - 1));
                int k = (int)gg;
                hm_vec3 at = hm_v3_add(hm_v3_scale(lp[k], 1.0f - (gg - (float)k)), hm_v3_scale(lp[k + 1], gg - (float)k));
                float turn = a + hm_prng_range(&rng, -0.9f, 0.9f), up = hm_prng_range(&rng, 0.35f, 1.0f);
                hm_vec3 by = hm_v3_norm(hm_v3(cosf(turn) * cosf(up), sinf(up), sinf(turn) * cosf(up)));
                hm_vec3 any = hm_v3_norm(hm_v3(hm_prng_range(&rng, -1, 1), hm_prng_range(&rng, -0.4f, 0.4f), hm_prng_range(&rng, -1, 1)));
                hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, any)), bz = hm_v3_cross(bx, by);
                float sz = H * inv_s * hm_prng_range(&rng, 0.17f, 0.25f), tone = hm_prng_range(&rng, 0.82f, 1.12f);
                at = hm_v3_add(at, hm_v3_scale(by, sz * 0.36f));
                if (!whole) {
                    /* The limb's two sprays as one, midway and as large as both. */
                    if (q == 0) { at0 = at; by0 = by; sz0 = sz; continue; }
                    at = hm_v3_scale(hm_v3_add(at0, at), 0.5f);
                    by = hm_v3_norm(hm_v3_add(by0, by));
                    bx = hm_v3_norm(hm_v3_cross(by, any)); bz = hm_v3_cross(bx, by);
                    sz = 0.5f * (sz0 + sz) * 1.4f;
                }
                /* (Never whitened by its points: the frost on the twigs is in the picture, which a tint would only make pale all over.) */
                emit_tree_card(out, at, bx, by, bz, sz, sz, sz, heart, tr * tone, tg * tone, tb * tone, fabsf(bz.y), 3, false);
            }
        }
    }
    (void)apply_winter_snow;
}

void hm_proc_grow_tree(uint32_t seed,
                       int is_pine,
                       float ox, float oy, float oz,
                       float tall,
                       float girth,
                       float own,
                       float detail,
                       bool unit_normalize,
                       bool apply_winter_snow,
                       hm_proc_tree_out *out) {
    if (!out) return;
    float H = fmaxf(tall, 2.0f);
    float inv_s = unit_normalize ? (1.0f / H) : 1.0f;
    bool whole = detail > 0.5f;
    /*
     * A tree grown simply is the tree grown whole with much of it left out: the same numbers are drawn, in the same order, whatever is laid.
     * (Asked: "the tree models pop in annoyingly close and in radically changing the shape currently when detail increases": the simple one
     * drew fewer numbers, so that from its first limb on it was another tree.)
     */
    const float built = whole ? detail : 0.75f;
    if (is_pine >= HM_TREE_BIRCH && is_pine <= HM_TREE_BEECH) {
        grow_bare_tree(seed, &BARE[is_pine - HM_TREE_BIRCH], ox, oy, oz, H, girth, own, whole, inv_s, apply_winter_snow, out);
        return;
    }
    hm_prng rng = { seed ? seed : 0x51A7u };

    tree_axis_params ap;
    ap.ox = ox; ap.oy = oy; ap.oz = oz;
    ap.H = H;
    ap.inv_s = inv_s;
    ap.girth = girth * inv_s;
    ap.is_pine = (is_pine != 0);

    if (is_pine) {
        const float br = 0.98f, bg = 0.60f, bb = 0.42f;
        const float nr = 0.068f, ng = 0.155f, nb = 0.068f;
        float radius = (3.0f + 0.5f * own) * inv_s;
        float R = fmaxf(radius * 1.25f, 0.27f * (unit_normalize ? 1.0f : H * 0.1f));
        ap.lean_at = hm_prng_range(&rng, 0.0f, 6.2831853f);
        ap.lean    = hm_prng_range(&rng, 0.0f, 0.05f);
        ap.bow_at  = ap.lean_at + hm_prng_range(&rng, -1.0f, 1.0f);
        ap.bow     = hm_prng_range(&rng, -0.3f, 0.3f) * inv_s;
        ap.lean_x  = ap.lean_z = 0.0f;

        hm_vec3 stem[11];
        float rads[11];
        stem[0] = eval_tree_axis(&ap, 0.0f); stem[0].y -= 0.4f * inv_s; rads[0] = pine_thick_at(&ap, 0.0f) * 1.5f;
        stem[1] = eval_tree_axis(&ap, 0.02f); rads[1] = pine_thick_at(&ap, 0.0f) * 1.12f;
        for (int k = 1; k <= 8; k++) {
            float tk = ((float)k / 8.0f) * 0.97f;
            stem[k + 1] = eval_tree_axis(&ap, tk);
            rads[k + 1] = pine_thick_at(&ap, tk);
        }
        lay_limb_textured(&out->wood, stem, rads, 10, whole ? 12 : 5, br, bg, bb,
                          hm_prng_range(&rng, 0.0f, 3.0f), inv_s, whole, hm_prng_range(&rng, 0.05f, 0.14f) * (whole ? 1.0f : 0.0f),
                          hm_prng_int(&rng, 3, 5), hm_prng_range(&rng, 0.0f, 6.0f), 0.92f, 0.52f, rng.s, HM_MAT_BARK_PINE);

        float crownFrom = hm_prng_range(&rng, 0.30f, 0.40f);
        hm_vec3 heart = eval_tree_axis(&ap, crownFrom + (0.97f - crownFrom) * 0.45f);
        float lbr = br * 0.92f, lbg = bg * 0.90f, lbb = bb * 0.90f;
        float spacing = 1.05f / fmaxf(0.5f, built);
        int whorls = (int)floorf((H * (0.96f - crownFrom)) / spacing + 0.5f);
        if (whorls < 3) whorls = 3;
        float turn = hm_prng_range(&rng, 0.0f, 6.2831853f);
        for (int w = 0; w < whorls; w++) {
            float f = ((float)w + 0.5f) / (float)whorls;
            float tw = crownFrom + (0.96f - crownFrom) * f;
            hm_vec3 from = eval_tree_axis(&ap, tw);
            int around = hm_prng_int(&rng, 2, 4);
            turn += hm_prng_range(&rng, 0.9f, 2.2f);
            for (int k = 0; k < around; k++) {
                float az = turn + ((float)k / (float)around) * 6.2831853f + hm_prng_range(&rng, -0.4f, 0.4f);
                float len = R * (0.34f + 0.76f * sinf((float)M_PI * (0.15f + 0.75f * f))) * hm_prng_range(&rng, 0.75f, 1.15f);
                float rise = -0.12f + 0.60f * f + hm_prng_range(&rng, -0.15f, 0.15f);
                grow_pine_limb(out, &rng, from, az, rise, len,
                               pine_thick_at(&ap, tw) * hm_prng_range(&rng, 0.34f, 0.50f), 0, f, whole, inv_s,
                               heart, R, lbr, lbg, lbb, nr, ng, nb, apply_winter_snow);
            }
        }
        /* Leader crown tufts */
        hm_vec3 top = eval_tree_axis(&ap, 0.97f);
        for (int k = 0; k < 3; k++) {
            hm_vec3 at = hm_v3_add(top, hm_v3(hm_prng_range(&rng, -0.3f, 0.3f) * inv_s, hm_prng_range(&rng, -0.1f, 0.3f) * inv_s, hm_prng_range(&rng, -0.3f, 0.3f) * inv_s));
            hm_vec3 by = hm_v3_norm(hm_v3(hm_prng_range(&rng, -0.6f, 0.6f), 1.0f, hm_prng_range(&rng, -0.6f, 0.6f)));
            hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, hm_v3(1, 0, 0)));
            hm_vec3 bz = hm_v3_cross(bx, by);
            float bsz = 0.85f * inv_s;
            emit_tree_card(out, at, bx, by, bz, bsz * 0.85f, bsz, bsz * 0.85f, heart, nr * 1.05f, ng * 1.05f, nb * 1.05f, 0.92f, 1, apply_winter_snow);
        }
        if (whole) {
            int nstub = hm_prng_int(&rng, 4, 7);
            for (int k = 0; k < nstub; k++) {
                float t = hm_prng_range(&rng, 0.14f, crownFrom + 0.05f);
                hm_vec3 from = eval_tree_axis(&ap, t);
                float az = hm_prng_range(&rng, 0.0f, 6.2831853f);
                bool is_long = hm_prng_chance(&rng, 0.30f);
                float len = (is_long ? hm_prng_range(&rng, 1.2f, 2.6f) : hm_prng_range(&rng, 0.25f, 0.8f)) * inv_s;
                hm_vec3 dir = hm_v3_norm(hm_v3(cosf(az), hm_prng_range(&rng, -0.25f, 0.05f), sinf(az)));
                hm_vec3 mid = hm_v3_add(from, hm_v3_scale(dir, len * 0.55f));
                hm_vec3 end = hm_v3_add(hm_v3_add(mid, hm_v3_scale(dir, len * 0.45f)),
                                        hm_v3(0, -len * hm_prng_range(&rng, 0.1f, 0.3f), 0));
                hm_vec3 sp[3] = { from, mid, end };
                float sr[3] = { pine_thick_at(&ap, t) * (is_long ? 0.20f : 0.16f), pine_thick_at(&ap, t) * 0.10f, 0.012f * inv_s };
                lay_limb_textured(&out->wood, sp, sr, 3, 3, br * 0.5f, bg * 0.56f, bb * 0.62f, (float)k, inv_s,
                                  false, 0.0f, 3, 0.0f, 0.85f, 0.85f, rng.s, HM_MAT_BARK_PINE);
            }
        }
        return;
    }

    /* Spruce (`growConifer`) */
    const float br = 0.62f, bg = 0.50f, bb = 0.42f;
    const float nr = 0.048f, ng = 0.135f, nb = 0.048f;
    float radius = (2.5f + 0.7f * own) * inv_s;
    ap.lean_x = hm_prng_range(&rng, -0.02f, 0.02f);
    ap.lean_z = hm_prng_range(&rng, -0.02f, 0.02f);
    ap.bow    = hm_prng_range(&rng, -0.25f, 0.25f) * inv_s;
    ap.bow_at = hm_prng_range(&rng, 0.0f, 6.2831853f);
    ap.lean_at = ap.lean = 0.0f;

    hm_vec3 stem[8];
    float rads[8];
    stem[0] = eval_tree_axis(&ap, 0.0f); stem[0].y -= 0.4f * inv_s; rads[0] = ap.girth * 1.5f;
    stem[1] = eval_tree_axis(&ap, 0.02f); rads[1] = ap.girth * 1.12f;
    for (int k = 1; k <= 6; k++) {
        float fk = (float)k / 6.0f;
        stem[k + 1] = eval_tree_axis(&ap, fk * 0.97f);
        rads[k + 1] = ap.girth * (1.0f - 0.9f * fk) + 0.012f * inv_s;
    }
    lay_limb_textured(&out->wood, stem, rads, 8, whole ? 10 : 5, br, bg, bb,
                      hm_prng_range(&rng, 0.0f, 3.0f), inv_s, whole, whole ? 0.03f : 0.0f,
                      3, hm_prng_range(&rng, 0.0f, 6.0f), 0.90f, 0.45f, rng.s, HM_MAT_BARK_FIR);

    float crownFrom = hm_prng_range(&rng, 0.08f, 0.20f);
    float spacing = (0.42f + H * 0.012f) / fmaxf(0.45f, built);
    int whorls = (int)floorf((H * (0.97f - crownFrom)) / spacing + 0.5f);
    if (whorls < 4) whorls = 4;
    float turn = hm_prng_range(&rng, 0.0f, 6.2831853f);
    for (int w = 0; w < whorls; w++) {
        float f = ((float)w + 0.5f) / (float)whorls;
        hm_vec3 from = eval_tree_axis(&ap, crownFrom + (0.97f - crownFrom) * f);
        int around = 5;
        turn += 0.63f;
        for (int k = 0; k < around; k++) {
            if (hm_prng_chance(&rng, 0.08f)) continue;
            float az = turn + ((float)k / (float)around) * 6.2831853f + hm_prng_range(&rng, -0.3f, 0.3f);
            float length = radius * (powf(1.0f - f, 0.9f) * 0.95f + 0.07f) * hm_prng_range(&rng, 0.80f, 1.12f);
            float rise = -0.42f + 0.72f * f + hm_prng_range(&rng, -0.10f, 0.10f);
            float thick = (0.014f + 0.030f * (1.0f - f)) * (girth / 0.20f) * inv_s;

            hm_vec3 dir = hm_v3(cosf(az) * cosf(rise), sinf(rise), sinf(az) * cosf(rise));
            hm_vec3 mid = hm_v3_add(from, hm_v3_scale(dir, length * 0.55f));
            hm_vec3 tip_dir = hm_v3(cosf(az) * cosf(rise + 0.4f), sinf(rise + 0.4f), sinf(az) * cosf(rise + 0.4f));
            hm_vec3 end = hm_v3_add(mid, hm_v3_scale(tip_dir, length * 0.45f));

            if (whole && thick > 0.012f * inv_s) {
                hm_vec3 bp[3] = { from, mid, end };
                float brd[3] = { thick, thick * 0.6f, thick * 0.2f };
                lay_limb_textured(&out->wood, bp, brd, 3, 3, br * 0.7f, bg * 0.7f, bb * 0.7f, f * 9.0f, inv_s,
                                  false, 0.0f, 3, 0.0f, 0.54f, 0.32f, rng.s, HM_MAT_BARK_FIR);
            }

            float length_m = length / fmaxf(inv_s, 1e-4f);
            int sprays = (int)floorf((length_m / 0.55f) * fminf(1.0f, 0.45f + built * 0.6f) + 0.5f);
            if (sprays < 2) sprays = 2;
            if (sprays > 6) sprays = 6;
            hm_vec3 crown_c = hm_v3(ox, from.y - 0.8f * inv_s - length * 0.5f, oz);
            for (int si = 0; si < sprays; si++) {
                float t = ((float)si + 0.35f + 0.50f * hm_prng_next(&rng)) / (float)sprays;
                hm_vec3 at = (t < 0.55f)
                    ? hm_v3_add(hm_v3_scale(from, 1.0f - t / 0.55f), hm_v3_scale(mid, t / 0.55f))
                    : hm_v3_add(hm_v3_scale(mid, 1.0f - fminf(1.1f, (t - 0.55f) / 0.45f)),
                                hm_v3_scale(end, fminf(1.1f, (t - 0.55f) / 0.45f)));
                hm_vec3 along = (t < 0.55f) ? dir : tip_dir;
                hm_vec3 by = hm_v3_scale(along, -1.0f);
                hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, hm_v3(0, 1, 0)));
                hm_vec3 bz = hm_v3_cross(bx, by);
                float roll = (si % 2 == 1)
                    ? hm_prng_range(&rng, 0.90f, 1.35f) * (hm_prng_chance(&rng, 0.5f) ? 1.0f : -1.0f)
                    : hm_prng_range(&rng, -0.45f, 0.45f);
                float cr_r = cosf(roll), sr_r = sinf(roll);
                hm_vec3 rbx = hm_v3_add(hm_v3_scale(bx, cr_r), hm_v3_scale(bz, sr_r));
                hm_vec3 rbz = hm_v3_sub(hm_v3_scale(bz, cr_r), hm_v3_scale(bx, sr_r));
                float sz = (0.50f + 0.65f * sinf((float)M_PI * fminf(1.0f, t * 0.9f + 0.1f)))
                         * fminf(1.5f, 0.55f + length_m * 0.42f) * (whole ? 1.0f : 1.6f) * inv_s;
                if (fabsf(roll) > 0.8f) at.y -= sz * 0.22f;

                float tvar = hm_prng_range(&rng, 0.75f, 1.22f);
                float light = (0.50f + 0.50f * t) * (0.85f + 0.30f * f);
                float cr = nr * tvar * light;
                float cg = ng * tvar * hm_prng_range(&rng, 0.93f, 1.07f) * light;
                float cb = nb * tvar * light;
                float face_up = hm_clampf(fmaxf(fabsf(by.y), fabsf(rbz.y)), 0.0f, 1.0f);
                /* (Grown simply, one in three, counted from the tip, which gives the tree its outline.) */
                if (!whole && (sprays - 1 - si) % 3) continue;
                emit_tree_card(out, at, rbx, by, rbz, sz * 0.95f, sz * 1.15f, sz, crown_c, cr, cg, cb, face_up, 0, apply_winter_snow);
            }
        }
    }
    {
        for (int k = 0; k < 3; k++) {
            float t = hm_prng_range(&rng, 0.04f, crownFrom + 0.03f);
            hm_vec3 from = eval_tree_axis(&ap, t);
            float az = hm_prng_range(&rng, 0.0f, 6.2831853f);
            float len = hm_prng_range(&rng, 0.3f, 1.4f) * inv_s;
            hm_vec3 sp[2] = { from, hm_v3_add(from, hm_v3(cosf(az) * len, hm_prng_range(&rng, -0.15f, 0.1f) * len, sinf(az) * len)) };
            float sr[2] = { ap.girth * 0.14f, ap.girth * 0.05f };
            if (whole) lay_limb_textured(&out->wood, sp, sr, 2, 3, br * 0.6f, bg * 0.6f, bb * 0.6f, (float)k, inv_s,
                              false, 0.0f, 3, 0.0f, 0.85f, 0.85f, rng.s, HM_MAT_BARK_FIR);
        }
    }
    hm_vec3 top = eval_tree_axis(&ap, 0.97f);
    hm_vec3 apex_c = hm_v3(ox, oy + H * 0.60f * inv_s, oz);
    for (int s = 0; s < 2; s++) {
        float a = turn + (float)s * 1.5707963f;
        hm_vec3 lbx = hm_v3(cosf(a), 0, sinf(a));
        hm_vec3 lbz = hm_v3(-sinf(a), 0, cosf(a));
        float tvar = hm_prng_range(&rng, 0.85f, 1.15f);
        emit_tree_card(out, top, lbx, hm_v3(0, 1, 0), lbz, radius * 0.34f, H * 0.11f * inv_s, radius * 0.34f,
                       apex_c, nr * tvar, ng * tvar, nb * tvar, 0.45f, 0, apply_winter_snow);
    }
}
