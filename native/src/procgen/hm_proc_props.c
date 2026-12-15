#include "hm_proc_props.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ============================================================================
 * Shared Primitive Helpers (CCW outward normals, arbitrary yaw+pitch+roll)
 * ============================================================================ */

static void emit_box_yp(hm_proc_geom *g,
                        float cx, float cy, float cz,
                        float hx, float hy, float hz,
                        float yaw, float pitch,
                        float r, float gr, float bl,
                        float emissive, float open, hm_proc_mat mat) {
    float cy_ = cosf(yaw), sy_ = sinf(yaw);
    float cp_ = cosf(pitch), sp_ = sinf(pitch);
    /* Matches slopeVillage.ts `boxInto`: pitch around X (y*cp + z*sp, -y*sp + z*cp), then yaw around Y. */
    #define XFORM_BP(lx, ly, lz) hm_v3( \
        cx + (lx) * cy_ + (-(ly) * sp_ + (lz) * cp_) * sy_, \
        cy + ((ly) * cp_ + (lz) * sp_), \
        cz - (lx) * sy_ + (-(ly) * sp_ + (lz) * cp_) * cy_ \
    )
    hm_vec3 v000 = XFORM_BP(-hx, -hy, -hz);
    hm_vec3 v100 = XFORM_BP( hx, -hy, -hz);
    hm_vec3 v110 = XFORM_BP( hx,  hy, -hz);
    hm_vec3 v010 = XFORM_BP(-hx,  hy, -hz);
    hm_vec3 v001 = XFORM_BP(-hx, -hy,  hz);
    hm_vec3 v101 = XFORM_BP( hx, -hy,  hz);
    hm_vec3 v111 = XFORM_BP( hx,  hy,  hz);
    hm_vec3 v011 = XFORM_BP(-hx,  hy,  hz);
    #undef XFORM_BP

    /* +X, -X, +Y, -Y, +Z, -Z (all CCW outward) */
    hm_pg_quad(g, v100, v110, v111, v101, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v001, v011, v010, v000, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v010, v011, v111, v110, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v001, v000, v100, v101, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v001, v101, v111, v011, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v100, v000, v010, v110, r, gr, bl, emissive, open, mat);
}

static void emit_box_ypr(hm_proc_geom *g,
                         float cx, float cy, float cz,
                         float hx, float hy, float hz,
                         float yaw, float roll,
                         float r, float gr, float bl,
                         float emissive, float open, hm_proc_mat mat) {
    float cy_ = cosf(yaw), sy_ = sinf(yaw);
    float cr_ = cosf(roll), sr_ = sinf(roll);
    #define XFORM_BR(lx, ly, lz) hm_v3( \
        cx + ((lx) * cr_ - (ly) * sr_) * cy_ + (lz) * sy_, \
        cy + ((lx) * sr_ + (ly) * cr_), \
        cz - ((lx) * cr_ - (ly) * sr_) * sy_ + (lz) * cy_ \
    )
    hm_vec3 v000 = XFORM_BR(-hx, -hy, -hz);
    hm_vec3 v100 = XFORM_BR( hx, -hy, -hz);
    hm_vec3 v110 = XFORM_BR( hx,  hy, -hz);
    hm_vec3 v010 = XFORM_BR(-hx,  hy, -hz);
    hm_vec3 v001 = XFORM_BR(-hx, -hy,  hz);
    hm_vec3 v101 = XFORM_BR( hx, -hy,  hz);
    hm_vec3 v111 = XFORM_BR( hx,  hy,  hz);
    hm_vec3 v011 = XFORM_BR(-hx,  hy,  hz);
    #undef XFORM_BR

    hm_pg_quad(g, v100, v110, v111, v101, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v001, v011, v010, v000, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v010, v011, v111, v110, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v001, v000, v100, v101, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v001, v101, v111, v011, r, gr, bl, emissive, open, mat);
    hm_pg_quad(g, v100, v000, v010, v110, r, gr, bl, emissive, open, mat);
}

static void emit_cylinder(hm_proc_geom *g, hm_vec3 p0, hm_vec3 p1,
                          float r0, float r1, int sides,
                          float r, float gr, float bl,
                          float emissive, float open, hm_proc_mat mat) {
    hm_vec3 ax = hm_v3_sub(p1, p0);
    float len = hm_v3_len(ax);
    if (len < 1e-4f) return;
    ax = hm_v3_scale(ax, 1.0f / len);
    hm_vec3 ref = (fabsf(ax.y) < 0.9f) ? hm_v3(0.0f, 1.0f, 0.0f) : hm_v3(1.0f, 0.0f, 0.0f);
    hm_vec3 t0 = hm_v3_norm(hm_v3_cross(ref, ax));
    hm_vec3 t1 = hm_v3_cross(ax, t0);
    for (int i = 0; i < sides; i++) {
        float a0 = (float)i / (float)sides * (float)(2.0 * M_PI);
        float a1 = (float)(i + 1) / (float)sides * (float)(2.0 * M_PI);
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);
        hm_vec3 d0 = hm_v3_add(hm_v3_scale(t0, c0), hm_v3_scale(t1, s0));
        hm_vec3 d1 = hm_v3_add(hm_v3_scale(t0, c1), hm_v3_scale(t1, s1));
        hm_vec3 q0 = hm_v3_add(p0, hm_v3_scale(d0, r0));
        hm_vec3 q1 = hm_v3_add(p0, hm_v3_scale(d1, r0));
        hm_vec3 q2 = hm_v3_add(p1, hm_v3_scale(d1, r1));
        hm_vec3 q3 = hm_v3_add(p1, hm_v3_scale(d0, r1));
        hm_pg_quad(g, q0, q1, q2, q3, r, gr, bl, emissive, open, mat);
        if (r1 > 1e-4f) hm_pg_tri(g, p1, q3, q2, r * 0.96f, gr * 0.96f, bl * 0.96f, emissive, open, mat);
        if (r0 > 1e-4f) hm_pg_tri(g, p0, q1, q0, r * 0.85f, gr * 0.85f, bl * 0.85f, emissive, open, mat);
    }
}

static void emit_sphere_xform(hm_proc_geom *g,
                              hm_vec3 origin, float yaw,
                              float lx, float ly, float lz,
                              float sx, float sy, float sz,
                              float rx_pitch,
                              float radius, int segs, int rings, float theta_max,
                              float r, float gr, float bl,
                              float emissive, float open, hm_proc_mat mat) {
    float cy = cosf(yaw), sy_ = sinf(yaw);
    float cp = cosf(rx_pitch), sp = sinf(rx_pitch);
    #define XFORM_SP(px, py, pz) ({ \
        float _x = (px) * sx, _y = (py) * sy, _z = (pz) * sz; \
        float _ry = _y * cp - _z * sp; \
        float _rz = _y * sp + _z * cp; \
        float _tx = _x + lx, _ty = _ry + ly, _tz = _rz + lz; \
        hm_v3(origin.x + _tx * cy + _tz * sy_, origin.y + _ty, origin.z - _tx * sy_ + _tz * cy); \
    })
    for (int ri = 0; ri < rings; ri++) {
        float th0 = ((float)ri / (float)rings) * theta_max;
        float th1 = ((float)(ri + 1) / (float)rings) * theta_max;
        float y0 = cosf(th0) * radius, rr0 = sinf(th0) * radius;
        float y1 = cosf(th1) * radius, rr1 = sinf(th1) * radius;
        for (int si = 0; si < segs; si++) {
            float ph0 = ((float)si / (float)segs) * (float)(2.0 * M_PI);
            float ph1 = ((float)(si + 1) / (float)segs) * (float)(2.0 * M_PI);
            hm_vec3 a = XFORM_SP(cosf(ph0) * rr0, y0, sinf(ph0) * rr0);
            hm_vec3 b = XFORM_SP(cosf(ph1) * rr0, y0, sinf(ph1) * rr0);
            hm_vec3 c = XFORM_SP(cosf(ph1) * rr1, y1, sinf(ph1) * rr1);
            hm_vec3 d = XFORM_SP(cosf(ph0) * rr1, y1, sinf(ph0) * rr1);
            if (ri > 0) hm_pg_tri(g, a, b, c, r, gr, bl, emissive, open, mat);
            if (ri < rings - 1 || theta_max < (float)M_PI - 0.01f) hm_pg_tri(g, a, c, d, r, gr, bl, emissive, open, mat);
        }
    }
    #undef XFORM_SP
}

static void emit_lathe_xform(hm_proc_geom *g,
                             hm_vec3 origin, float yaw,
                             float lx, float ly, float lz,
                             float sx, float sy, float sz,
                             const float (*pts)[2], int npts, int segs,
                             float r, float gr, float bl,
                             float emissive, float open, hm_proc_mat mat) {
    float cy = cosf(yaw), sy_ = sinf(yaw);
    #define XFORM_LT(px, py, pz) ({ \
        float _tx = (px) * sx + lx, _ty = (py) * sy + ly, _tz = (pz) * sz + lz; \
        hm_v3(origin.x + _tx * cy + _tz * sy_, origin.y + _ty, origin.z - _tx * sy_ + _tz * cy); \
    })
    for (int k = 0; k + 1 < npts; k++) {
        float r0 = pts[k][0], y0 = pts[k][1];
        float r1 = pts[k + 1][0], y1 = pts[k + 1][1];
        for (int si = 0; si < segs; si++) {
            float ph0 = ((float)si / (float)segs) * (float)(2.0 * M_PI);
            float ph1 = ((float)(si + 1) / (float)segs) * (float)(2.0 * M_PI);
            hm_vec3 a = XFORM_LT(cosf(ph0) * r0, y0, sinf(ph0) * r0);
            hm_vec3 b = XFORM_LT(cosf(ph1) * r0, y0, sinf(ph1) * r0);
            hm_vec3 c = XFORM_LT(cosf(ph1) * r1, y1, sinf(ph1) * r1);
            hm_vec3 d = XFORM_LT(cosf(ph0) * r1, y1, sinf(ph0) * r1);
            if (r0 > 1e-4f || r1 > 1e-4f) {
                /* Lathe profile goes upward (y0 -> y1); CCW outward around Y is (a, d, c) and (a, c, b). */
                if (r1 > 1e-4f) hm_pg_tri(g, a, d, c, r, gr, bl, emissive, open, mat);
                if (r0 > 1e-4f) hm_pg_tri(g, a, c, b, r, gr, bl, emissive, open, mat);
            }
        }
    }
    #undef XFORM_LT
}

/* ============================================================================
 * 1. Lakeside & Village Props (`slopeVillage.ts` + `slopeTown.ts`)
 * ============================================================================ */

void hm_proc_build_lamp(const hm_proc_lamp_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    float x = d->x, y = d->y, z = d->z, yaw = d->yaw;
    float sy = sinf(yaw), cy = cosf(yaw);
    /* Timber post (exact `lampAt`: 0.16 x 3.2 x 0.16) */
    emit_box_yp(out, x, y + 1.6f, z, 0.08f, 1.6f, 0.08f, yaw, 0.0f,
                0.30f, 0.22f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
    /* Wrought-iron bracket arm */
    emit_box_yp(out, x + sy * 0.30f, y + 3.10f, z + cy * 0.30f, 0.03f, 0.03f, 0.34f, yaw, 0.0f,
                0.14f, 0.14f, 0.15f, 0.0f, 1.0f, HM_MAT_METAL);
    /* Lantern iron cap & base */
    float lx = x + sy * 0.55f, lz = z + cy * 0.55f;
    emit_box_yp(out, lx, y + 2.98f, lz, 0.15f, 0.03f, 0.15f, yaw, 0.0f,
                0.14f, 0.14f, 0.15f, 0.0f, 1.0f, HM_MAT_METAL);
    emit_box_yp(out, lx, y + 2.60f, lz, 0.13f, 0.02f, 0.13f, yaw, 0.0f,
                0.14f, 0.14f, 0.15f, 0.0f, 1.0f, HM_MAT_METAL);
    /* Warm glowing lantern glass */
    if (d->include_glow) {
        emit_box_yp(out, lx, y + 2.79f, lz, 0.11f, 0.16f, 0.11f, yaw, 0.0f,
                    1.00f, 0.78f, 0.38f, 1.85f, 0.0f, HM_MAT_FLAME);
    }
}

void hm_proc_build_jetty(const hm_proc_jetty_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    float dx = d->bx - d->ax, dz = d->bz - d->az;
    float JL = sqrtf(dx * dx + dz * dz);
    if (JL < 0.5f) return;
    float jdx = dx / JL, jdz = dz / JL;
    float jyaw = atan2f(jdx, jdz);
    float jy = fmaxf(d->lake_level + 0.7f, d->y_start + 0.1f);

    /* Timber deck planks every 1.2m (exact `laidLakeside`) */
    for (float a = 0.0f; a < JL; a += 1.2f) {
        float seg = fminf(1.2f, JL - a);
        float cx = d->ax + jdx * (a + seg * 0.5f);
        float cz = d->az + jdz * (a + seg * 0.5f);
        emit_box_yp(out, cx, jy - 0.07f, cz, 1.0f, 0.07f, seg * 0.5f + 0.02f, jyaw, 0.0f,
                    0.50f, 0.36f, 0.24f, 0.0f, 1.0f, HM_MAT_WOOD);
        /* Subtle winter snow dusting on deck */
        emit_box_yp(out, cx, jy + 0.012f, cz, 0.88f, 0.015f, seg * 0.48f, jyaw, 0.0f,
                    0.82f, 0.85f, 0.90f, 0.0f, 1.0f, HM_MAT_SNOW);
    }
    /* Dark timber vertical pilings every 2.4m on both sides */
    for (float a = 0.0f; a <= JL + 0.01f; a += 2.4f) {
        float at = fminf(a, JL);
        for (int side = -1; side <= 1; side += 2) {
            float px = d->ax + jdx * at - jdz * (float)side * 0.9f;
            float pz = d->az + jdz * at + jdx * (float)side * 0.9f;
            float under = d->lake_level - 0.35f;
            float top = jy + 0.40f;
            float midy = 0.5f * (top + under);
            float hy = fmaxf(0.25f, 0.5f * (top - under));
            emit_box_yp(out, px, midy, pz, 0.10f, hy, 0.10f, jyaw, 0.0f,
                        0.34f, 0.24f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
        }
    }
    /* End lantern post */
    if (d->include_lamp) {
        hm_proc_lamp_desc lp = {
            d->bx - jdz * 1.1f, jy, d->bz + jdx * 1.1f,
            jyaw + (float)M_PI, 1
        };
        hm_proc_build_lamp(&lp, out);
    }
}

void hm_proc_build_ice_hut(const hm_proc_ice_hut_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    float x = d->x, y = d->lake_level, z = d->z;
    float yaw = (float)d->index * 1.3f;
    float cy = cosf(yaw), sy = sinf(yaw);
    /* Red-ochre or weathered timber boards (exact `laidLakeside`) */
    float wr = (d->index & 1) ? 0.55f : 0.50f;
    float wg = (d->index & 1) ? 0.20f : 0.42f;
    float wb = (d->index & 1) ? 0.13f : 0.32f;

    /* Main board cabin */
    emit_box_yp(out, x, y + 1.00f, z, 1.10f, 1.00f, 1.30f, yaw, 0.0f,
                wr, wg, wb, 0.0f, 0.0f, HM_MAT_WOOD);
    /* Pitched gable roof slopes (tilted symmetrically via roll ±0.34 rad) + snow blanket */
    for (int side = -1; side <= 1; side += 2) {
        float ox = cy * (float)side * 0.64f;
        float oz = -sy * (float)side * 0.64f;
        float roll = -(float)side * 0.34f;
        emit_box_ypr(out, x + ox, y + 2.24f, z + oz, 0.76f, 0.055f, 1.46f, yaw, roll,
                     0.34f, 0.24f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
        emit_box_ypr(out, x + ox, y + 2.31f, z + oz, 0.74f, 0.04f, 1.44f, yaw, roll,
                     0.84f, 0.87f, 0.92f, 0.0f, 1.0f, HM_MAT_SNOW);
    }
    /* Ridge beam + triangular gable fills */
    emit_box_yp(out, x, y + 2.46f, z, 0.12f, 0.08f, 1.46f, yaw, 0.0f,
                0.34f, 0.24f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
    for (int end = -1; end <= 1; end += 2) {
        float ez = (float)end * 1.28f;
        hm_vec3 p0 = hm_v3(x + (-1.08f) * cy + ez * sy, y + 2.00f, z - (-1.08f) * sy + ez * cy);
        hm_vec3 p1 = hm_v3(x + ( 1.08f) * cy + ez * sy, y + 2.00f, z - ( 1.08f) * sy + ez * cy);
        hm_vec3 pk = hm_v3(x + ez * sy,                y + 2.46f, z + ez * cy);
        if (end > 0) hm_pg_tri(out, p0, p1, pk, wr * 0.92f, wg * 0.92f, wb * 0.92f, 0.0f, 0.0f, HM_MAT_WOOD);
        else         hm_pg_tri(out, p1, p0, pk, wr * 0.92f, wg * 0.92f, wb * 0.92f, 0.0f, 0.0f, HM_MAT_WOOD);
    }
    /* Timber door on south/+Z face + warm glowing little window */
    emit_box_yp(out, x + sy * 1.31f, y + 0.85f, z + cy * 1.31f, 0.40f, 0.80f, 0.035f, yaw, 0.0f,
                0.34f, 0.24f, 0.16f, 0.0f, 0.0f, HM_MAT_WOOD);
    emit_box_yp(out, x + cy * 1.11f, y + 1.18f, z - sy * 1.11f, 0.03f, 0.28f, 0.28f, yaw, 0.0f,
                1.00f, 0.78f, 0.36f, 1.25f, 0.0f, HM_MAT_WINDOW);
    /* Iron stovepipe */
    emit_box_yp(out, x + 0.65f * cy - 0.30f * sy, y + 2.65f, z - 0.65f * sy - 0.30f * cy,
                0.07f, 0.52f, 0.07f, yaw, 0.0f,
                0.16f, 0.16f, 0.17f, 0.0f, 1.0f, HM_MAT_METAL);
}

static void boat_section(float t, float B, float D, float out_s[6][2]) {
    float s = sinf((float)M_PI * t);
    float half = B * powf(fmaxf(0.0f, s), 0.55f);
    float u = 2.0f * t - 1.0f;
    float sheer = D + 0.16f * u * u;
    float keel = 0.06f + 0.10f * (1.0f - s);
    float mid_h = D * 0.42f + keel * 0.5f;
    out_s[0][0] = -half;        out_s[0][1] = sheer;
    out_s[1][0] = -half * 0.82f; out_s[1][1] = mid_h;
    out_s[2][0] = -half * 0.35f; out_s[2][1] = keel;
    out_s[3][0] =  half * 0.35f; out_s[3][1] = keel;
    out_s[4][0] =  half * 0.82f; out_s[4][1] = mid_h;
    out_s[5][0] =  half;        out_s[5][1] = sheer;
}

void hm_proc_build_boat(const hm_proc_boat_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    const float L = 4.4f, B = 0.68f, D = 0.56f;
    const int N = 10;
    float sy = sinf(d->yaw), cy = cosf(d->yaw);
    float flip = d->upturned ? -1.0f : 1.0f;
    float base = d->upturned ? (D + 0.12f) : 0.0f;
    #define BOAT_PUT(a, c, h) hm_v3(d->x + sy * (a) + cy * (c), d->y + base + flip * (h), d->z + cy * (a) - sy * (c))

    for (int i = 0; i < N; i++) {
        float t0 = (float)i / (float)N;
        float t1 = (float)(i + 1) / (float)N;
        float s0[6][2], s1[6][2];
        boat_section(t0, B, D, s0);
        boat_section(t1, B, D, s1);
        float a0 = (t0 - 0.5f) * L, a1 = (t1 - 0.5f) * L;
        for (int k = 0; k < 5; k++) {
            float sh = (k & 1) ? 0.92f : 1.0f;
            hm_vec3 p0 = BOAT_PUT(a0, s0[k][0],     s0[k][1]);
            hm_vec3 p1 = BOAT_PUT(a1, s1[k][0],     s1[k][1]);
            hm_vec3 p2 = BOAT_PUT(a1, s1[k + 1][0], s1[k + 1][1]);
            hm_vec3 p3 = BOAT_PUT(a0, s0[k + 1][0], s0[k + 1][1]);
            /* Double-sided planking (exact `boatInto`) */
            hm_pg_quad(out, p0, p1, p2, p3, d->r * sh, d->g * sh, d->b * sh, 0.0f, 1.0f, HM_MAT_WOOD);
            hm_pg_quad(out, p0, p3, p2, p1, d->r * sh * 0.88f, d->g * sh * 0.88f, d->b * sh * 0.88f, 0.0f, 0.0f, HM_MAT_WOOD);
        }
    }
    /* 3 dark timber thwarts */
    const float thwarts[3] = { 0.32f, 0.55f, 0.78f };
    for (int ti = 0; ti < 3; ti++) {
        float t = thwarts[ti];
        float s[6][2];
        boat_section(t, B, D, s);
        float sheer = s[0][1];
        float half = B * powf(sinf((float)M_PI * t), 0.55f) - 0.04f;
        hm_vec3 p = BOAT_PUT((t - 0.5f) * L, 0.0f, sheer - 0.14f);
        emit_box_yp(out, p.x, p.y, p.z, fmaxf(0.15f, half), 0.025f, 0.11f, d->yaw, 0.0f,
                    d->r * 0.6f, d->g * 0.6f, d->b * 0.6f, 0.0f, 1.0f, HM_MAT_WOOD);
    }
    #undef BOAT_PUT
}

static void boathouse_turned_pt(const hm_proc_boathouse_boats_desc *d, float u, float v, float *ox, float *oz) {
    float fx = cosf(d->bh_turn), fz = sinf(d->bh_turn);
    /* Matches slopeVillage.ts `turnedPoint`: along front `u` = (fz, -fx), back `v` = (-fx, -fz). */
    *ox = d->bh_x + fz * u - fx * v;
    *oz = d->bh_z - fx * u - fz * v;
}

void hm_proc_build_boathouse_boats(const hm_proc_boathouse_boats_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    float fx = cosf(d->bh_turn), fz = sinf(d->bh_turn);
    float out_yaw = atan2f(fx, fz);
    float along_yaw = atan2f(fz, -fx);

    /* Slipway timbers down from boathouse doors onto the ice */
    const float sides[2] = { -0.55f, 0.55f };
    for (int i = 0; i < 2; i++) {
        float x0, z0, x1, z1;
        boathouse_turned_pt(d, sides[i], -0.2f, &x0, &z0);
        boathouse_turned_pt(d, sides[i], -4.2f, &x1, &z1);
        float y0 = d->bh_y - 0.06f;
        float y1 = d->y_ice_boat + 0.04f;
        emit_box_yp(out, 0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1),
                    0.09f, 0.07f, 2.02f, out_yaw, atan2f(y1 - y0, 4.0f),
                    0.42f, 0.30f, 0.20f, 0.0f, 1.0f, HM_MAT_WOOD);
    }
    /* Pale sage-green rowboat drawn up on the ice before doors */
    float bx, bz;
    boathouse_turned_pt(d, -0.6f, -4.6f, &bx, &bz);
    hm_proc_boat_desc b1 = { bx, d->y_ice_boat - 0.05f, bz, out_yaw + 0.18f, 0, 0.66f, 0.74f, 0.70f };
    hm_proc_build_boat(&b1, out);

    /* Two trestles + upturned barn-red rowboat laid up beside boathouse */
    float ux, uz;
    boathouse_turned_pt(d, d->bh_w * 0.5f + 1.6f, 1.2f, &ux, &uz);
    float uy = d->y_upturned;
    const float ta[2] = { -1.2f, 1.2f };
    for (int ti = 0; ti < 2; ti++) {
        float tx = ux + sinf(out_yaw) * ta[ti];
        float tz = uz + cosf(out_yaw) * ta[ti];
        for (int li = -1; li <= 1; li += 2) {
            float leg = (float)li * 0.32f;
            emit_box_yp(out, tx + sinf(along_yaw) * leg, uy + 0.36f, tz + cosf(along_yaw) * leg,
                        0.05f, 0.40f, 0.05f, out_yaw, 0.0f,
                        0.42f, 0.30f, 0.20f, 0.0f, 1.0f, HM_MAT_WOOD);
        }
        emit_box_yp(out, tx, uy + 0.76f, tz, 0.06f, 0.05f, 0.42f, along_yaw, 0.0f,
                    0.42f, 0.30f, 0.20f, 0.0f, 1.0f, HM_MAT_WOOD);
    }
    hm_proc_boat_desc b2 = { ux, uy + 0.80f, uz, out_yaw, 1, 0.78f, 0.34f, 0.22f };
    hm_proc_build_boat(&b2, out);
}

void hm_proc_build_rink(const hm_proc_rink_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    /* Optional snow bank torus swept around the skating rink (`slopeTown.ts` L255) */
    if (d->include_bank) {
        const int segs = 36, rings = 6;
        float R = d->rr + 0.45f, tr = 0.50f;
        for (int i = 0; i < segs; i++) {
            float a0 = (float)i / (float)segs * (float)(2.0 * M_PI);
            float a1 = (float)(i + 1) / (float)segs * (float)(2.0 * M_PI);
            float ca0 = cosf(a0), sa0 = sinf(a0);
            float ca1 = cosf(a1), sa1 = sinf(a1);
            for (int j = 0; j < rings; j++) {
                float b0 = (float)j / (float)rings * (float)(2.0 * M_PI);
                float b1 = (float)(j + 1) / (float)rings * (float)(2.0 * M_PI);
                float r0 = R + cosf(b0) * tr, y0 = d->y + sinf(b0) * tr * 0.5f;
                float r1 = R + cosf(b1) * tr, y1 = d->y + sinf(b1) * tr * 0.5f;
                hm_vec3 q0 = hm_v3(d->rx + ca0 * r0, y0, d->rz + sa0 * r0);
                hm_vec3 q1 = hm_v3(d->rx + ca1 * r0, y0, d->rz + sa1 * r0);
                hm_vec3 q2 = hm_v3(d->rx + ca1 * r1, y1, d->rz + sa1 * r1);
                hm_vec3 q3 = hm_v3(d->rx + ca0 * r1, y1, d->rz + sa0 * r1);
                hm_pg_quad(out, q0, q3, q2, q1, 0.86f, 0.89f, 0.94f, 0.0f, 1.0f, HM_MAT_SNOW);
            }
        }
    }
    /* 4 tall standing torches around the rink (`slopeTown.ts` L259) */
    for (int k = 0; k < 4; k++) {
        float a = (float)k * (float)(M_PI * 0.5) + 0.4f;
        hm_proc_town_prop_desc td = {
            HM_TOWN_PROP_TORCH,
            d->rx + cosf(a) * (d->rr + 1.5f),
            d->y - 0.1f,
            d->rz + sinf(a) * (d->rr + 1.5f),
            a, 1.0f
        };
        hm_proc_build_town_prop(&td, out);
    }
}

void hm_proc_build_town_prop(const hm_proc_town_prop_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    float s = (d->scale > 0.05f) ? d->scale : 1.0f;
    hm_vec3 o = hm_v3(d->x, d->y, d->z);
    float cy = cosf(d->yaw), sy = sinf(d->yaw);

    switch (d->kind) {
        case HM_TOWN_PROP_TORCH: {
            /* Standing iron/timber torch with iron basket cup + flame (`slopeTown.ts` standingTorch) */
            emit_cylinder(out, hm_v3(o.x, o.y, o.z), hm_v3(o.x, o.y + 1.95f * s, o.z),
                          0.055f * s, 0.042f * s, 6, 0.30f, 0.21f, 0.14f, 0.0f, 1.0f, HM_MAT_WOOD);
            emit_cylinder(out, hm_v3(o.x, o.y + 1.88f * s, o.z), hm_v3(o.x, o.y + 2.16f * s, o.z),
                          0.06f * s, 0.14f * s, 7, 0.15f, 0.15f, 0.17f, 0.0f, 1.0f, HM_MAT_IRON);
            hm_pg_flame_pyramid(out, o.x, o.y + 2.15f * s, o.z, 0.42f * s);
            break;
        }
        case HM_TOWN_PROP_BRAZIER: {
            /* Iron gathering brazier on 3 splayed legs with glowing coal bed + flame */
            for (int k = 0; k < 3; k++) {
                float a = d->yaw + (float)k * (float)(2.0 * M_PI / 3.0);
                hm_vec3 b0 = hm_v3(o.x + cosf(a) * 0.45f * s, o.y, o.z + sinf(a) * 0.45f * s);
                hm_vec3 b1 = hm_v3(o.x + cosf(a) * 0.25f * s, o.y + 0.65f * s, o.z + sinf(a) * 0.25f * s);
                emit_cylinder(out, b0, b1, 0.04f * s, 0.035f * s, 6, 0.16f, 0.16f, 0.18f, 0.0f, 1.0f, HM_MAT_IRON);
            }
            emit_cylinder(out, hm_v3(o.x, o.y + 0.56f * s, o.z), hm_v3(o.x, o.y + 0.88f * s, o.z),
                          0.28f * s, 0.46f * s, 10, 0.14f, 0.14f, 0.16f, 0.0f, 1.0f, HM_MAT_IRON);
            emit_cylinder(out, hm_v3(o.x, o.y + 0.82f * s, o.z), hm_v3(o.x, o.y + 0.90f * s, o.z),
                          0.38f * s, 0.34f * s, 8, 1.00f, 0.42f, 0.10f, 2.2f, 0.0f, HM_MAT_FLAME);
            hm_pg_flame_pyramid(out, o.x, o.y + 0.88f * s, o.z, 0.72f * s);
            break;
        }
        case HM_TOWN_PROP_WELL: {
            /* Stone circular village well with twin roof posts and snow-capped pitched roof */
            emit_cylinder(out, hm_v3(o.x, o.y, o.z), hm_v3(o.x, o.y + 0.88f * s, o.z),
                          0.82f * s, 0.78f * s, 12, 0.46f, 0.46f, 0.48f, 0.0f, 1.0f, HM_MAT_STONE);
            for (int side = -1; side <= 1; side += 2) {
                float px = o.x + cy * (float)side * 0.74f * s;
                float pz = o.z - sy * (float)side * 0.74f * s;
                emit_box_yp(out, px, o.y + 1.45f * s, pz, 0.07f * s, 0.70f * s, 0.07f * s, d->yaw, 0.0f,
                            0.36f, 0.25f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
            }
            for (int side = -1; side <= 1; side += 2) {
                float ox = sy * (float)side * 0.44f * s;
                float oz = cy * (float)side * 0.44f * s;
                emit_box_yp(out, o.x + ox, o.y + 2.34f * s, o.z + oz,
                            0.95f * s, 0.06f * s, 0.56f * s, d->yaw, -(float)side * 0.48f,
                            0.84f, 0.87f, 0.92f, 0.0f, 1.0f, HM_MAT_SNOW);
            }
            break;
        }
        case HM_TOWN_PROP_BENCH: {
            emit_box_yp(out, o.x, o.y + 0.46f * s, o.z, 0.90f * s, 0.045f * s, 0.24f * s, d->yaw, 0.0f,
                        0.46f, 0.32f, 0.20f, 0.0f, 1.0f, HM_MAT_WOOD);
            for (int side = -1; side <= 1; side += 2) {
                float lx = o.x + cy * (float)side * 0.70f * s;
                float lz = o.z - sy * (float)side * 0.70f * s;
                emit_box_yp(out, lx, o.y + 0.22f * s, lz, 0.06f * s, 0.22f * s, 0.20f * s, d->yaw, 0.0f,
                            0.34f, 0.24f, 0.15f, 0.0f, 1.0f, HM_MAT_WOOD);
            }
            break;
        }
        case HM_TOWN_PROP_BARREL: {
            emit_cylinder(out, hm_v3(o.x, o.y, o.z), hm_v3(o.x, o.y + 0.86f * s, o.z),
                          0.30f * s, 0.30f * s, 10, 0.44f, 0.30f, 0.18f, 0.0f, 1.0f, HM_MAT_WOOD);
            emit_cylinder(out, hm_v3(o.x, o.y + 0.18f * s, o.z), hm_v3(o.x, o.y + 0.25f * s, o.z),
                          0.32f * s, 0.32f * s, 10, 0.16f, 0.16f, 0.18f, 0.0f, 1.0f, HM_MAT_IRON);
            emit_cylinder(out, hm_v3(o.x, o.y + 0.62f * s, o.z), hm_v3(o.x, o.y + 0.69f * s, o.z),
                          0.32f * s, 0.32f * s, 10, 0.16f, 0.16f, 0.18f, 0.0f, 1.0f, HM_MAT_IRON);
            break;
        }
        case HM_TOWN_PROP_FIREWOOD: {
            for (int i = 0; i < 6; i++) {
                int row = (i < 3) ? 0 : 1;
                int k = (i < 3) ? i : (i - 3);
                float off = (-0.22f + 0.22f * (float)k + 0.11f * (float)row) * s;
                float ly = (0.10f + 0.17f * (float)row) * s;
                hm_vec3 p0 = hm_v3(o.x + cy * off - sy * 0.36f * s, o.y + ly, o.z - sy * off - cy * 0.36f * s);
                hm_vec3 p1 = hm_v3(o.x + cy * off + sy * 0.36f * s, o.y + ly, o.z - sy * off + cy * 0.36f * s);
                emit_cylinder(out, p0, p1, 0.085f * s, 0.09f * s, 7, 0.40f, 0.28f, 0.18f, 0.0f, 1.0f, HM_MAT_WOOD);
            }
            break;
        }
        case HM_TOWN_PROP_ANVIL: {
            emit_cylinder(out, hm_v3(o.x, o.y, o.z), hm_v3(o.x, o.y + 0.56f * s, o.z),
                          0.26f * s, 0.24f * s, 8, 0.38f, 0.26f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
            emit_box_yp(out, o.x, o.y + 0.72f * s, o.z, 0.16f * s, 0.16f * s, 0.34f * s, d->yaw, 0.0f,
                        0.18f, 0.18f, 0.20f, 0.0f, 1.0f, HM_MAT_IRON);
            break;
        }
        case HM_TOWN_PROP_NOTICE: {
            /* Village square bounty notice board (`slopeTown.ts`) */
            for (int side = -1; side <= 1; side += 2) {
                emit_box_yp(out, o.x + cy * (float)side * 0.95f * s, o.y + 1.25f * s, o.z - sy * (float)side * 0.95f * s,
                            0.07f * s, 1.25f * s, 0.07f * s, d->yaw, 0.0f,
                            0.36f, 0.24f, 0.14f, 0.0f, 1.0f, HM_MAT_WOOD);
            }
            emit_box_yp(out, o.x, o.y + 1.62f * s, o.z, 0.96f * s, 0.58f * s, 0.05f * s, d->yaw, 0.0f,
                        0.44f, 0.30f, 0.17f, 0.0f, 1.0f, HM_MAT_WOOD);
            emit_box_yp(out, o.x, o.y + 2.38f * s, o.z, 1.12f * s, 0.11f * s, 0.28f * s, d->yaw, 0.0f,
                        0.88f, 0.91f, 0.96f, 0.0f, 1.0f, HM_MAT_SNOW);
            /* Three pinned cream parchment notices */
            const float nx[3] = { -0.52f, 0.02f, 0.54f };
            const float ny[3] = {  1.72f, 1.56f, 1.68f };
            for (int k = 0; k < 3; k++) {
                emit_box_yp(out, o.x + cy * nx[k] * s + sy * 0.07f * s, o.y + ny[k] * s, o.z - sy * nx[k] * s + cy * 0.07f * s,
                            0.20f * s, 0.24f * s, 0.015f * s, d->yaw, 0.0f,
                            0.95f, 0.90f, 0.75f, 0.18f, 0.0f, HM_MAT_PLASTER);
            }
            break;
        }
        default: break;
    }
}

/* ============================================================================
 * 2. Alpine Granite Boulders (`slopeRocks.ts` `makeBoulderGeometry`)
 * ============================================================================ */

static float vnoise3(float x, float y, float z) {
    int xi = (int)floorf(x), yi = (int)floorf(y), zi = (int)floorf(z);
    float fx = x - (float)xi, fy = y - (float)yi, fz = z - (float)zi;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);
    float uz = fz * fz * (3.0f - 2.0f * fz);
    #define H3(ix, iy, iz) hm_hash_u32_f((uint32_t)((ix) * 374761393 + (iy) * 668265263 + (iz) * 2147483647))
    float c000 = H3(xi,   yi,   zi  ), c100 = H3(xi+1, yi,   zi  );
    float c010 = H3(xi,   yi+1, zi  ), c110 = H3(xi+1, yi+1, zi  );
    float c001 = H3(xi,   yi,   zi+1), c101 = H3(xi+1, yi,   zi+1);
    float c011 = H3(xi,   yi+1, zi+1), c111 = H3(xi+1, yi+1, zi+1);
    #undef H3
    float x00 = c000 + (c100 - c000) * ux, x10 = c010 + (c110 - c010) * ux;
    float x01 = c001 + (c101 - c001) * ux, x11 = c011 + (c111 - c011) * ux;
    float y0 = x00 + (x10 - x00) * uy, y1 = x01 + (x11 - x01) * uy;
    return (y0 + (y1 - y0) * uz) * 2.0f - 1.0f;
}

static float fbm3_proc(float x, float y, float z, int octaves) {
    float sum = 0.0f, amp = 0.5f, freq = 1.0f;
    for (int i = 0; i < octaves; i++) {
        sum += vnoise3(x * freq, y * freq, z * freq) * amp;
        freq *= 2.02f;
        amp *= 0.5f;
    }
    return sum;
}

typedef struct { hm_vec3 a, b, c; } tri3;

static hm_vec3 boulder_deform(hm_vec3 v, const hm_vec3 pn[4], const float pd[4],
                              float sx, float sy, float sz,
                              float ox, float oy, float oz) {
    v = hm_v3_norm(v);
    float n1 = fbm3_proc(v.x * 1.6f + ox, v.y * 1.6f + oy, v.z * 1.6f + oz, 3);
    float n2 = fbm3_proc(v.x * 3.8f - ox, v.y * 3.8f + oy, v.z * 3.8f - oz, 2);
    float sc = 0.86f + n1 * 0.24f + n2 * 0.08f;
    v = hm_v3_scale(v, sc);
    for (int p = 0; p < 4; p++) {
        float dist = hm_v3_dot(v, pn[p]);
        if (dist > pd[p]) {
            v = hm_v3_add(v, hm_v3_scale(pn[p], -(dist - pd[p]) * 0.85f));
        }
    }
    if (v.y < -0.25f) v.y = -0.25f + (v.y + 0.25f) * 0.4f;
    return hm_v3(v.x * sx, v.y * sy - 0.14f, v.z * sz);
}

void hm_proc_build_boulder(uint32_t seed, hm_proc_geom *out) {
    if (!out) return;
    hm_prng rng = { seed * 2654435761u + 97u };
    hm_vec3 pn[4];
    float pd[4];
    for (int p = 0; p < 4; p++) {
        pn[p] = hm_v3_norm(hm_v3(hm_prng_range(&rng, -1.0f, 1.0f),
                                 hm_prng_range(&rng, -0.3f, 0.9f),
                                 hm_prng_range(&rng, -1.0f, 1.0f)));
        pd[p] = hm_prng_range(&rng, 0.62f, 0.86f);
    }
    float sx = hm_prng_range(&rng, 0.95f, 1.35f);
    float sy = hm_prng_range(&rng, 0.56f, 0.84f);
    float sz = hm_prng_range(&rng, 0.85f, 1.25f);
    float ox = hm_prng_range(&rng, 0.0f, 40.0f);
    float oy = hm_prng_range(&rng, 0.0f, 40.0f);
    float oz = hm_prng_range(&rng, 0.0f, 40.0f);

    /* Base icosahedron (12 vertices, 20 faces) subdivided twice -> 320 crisp facets (`detail = 2`). */
    const float t = 1.61803398875f;
    hm_vec3 iv[12] = {
        hm_v3_norm(hm_v3(-1,  t,  0)), hm_v3_norm(hm_v3( 1,  t,  0)),
        hm_v3_norm(hm_v3(-1, -t,  0)), hm_v3_norm(hm_v3( 1, -t,  0)),
        hm_v3_norm(hm_v3( 0, -1,  t)), hm_v3_norm(hm_v3( 0,  1,  t)),
        hm_v3_norm(hm_v3( 0, -1, -t)), hm_v3_norm(hm_v3( 0,  1, -t)),
        hm_v3_norm(hm_v3( t,  0, -1)), hm_v3_norm(hm_v3( t,  0,  1)),
        hm_v3_norm(hm_v3(-t,  0, -1)), hm_v3_norm(hm_v3(-t,  0,  1))
    };
    static const int faces[20][3] = {
        {0,11,5}, {0,5,1},  {0,1,7},  {0,7,10}, {0,10,11},
        {1,5,9},  {5,11,4}, {11,10,2},{10,7,6}, {7,1,8},
        {3,9,4},  {3,4,2},  {3,2,6},  {3,6,8},  {3,8,9},
        {4,9,5},  {2,4,11}, {6,2,10}, {8,6,7},  {9,8,1}
    };

    tri3 cur[320], nxt[320];
    int cnt = 20;
    for (int f = 0; f < 20; f++) {
        cur[f].a = iv[faces[f][0]];
        cur[f].b = iv[faces[f][1]];
        cur[f].c = iv[faces[f][2]];
    }
    for (int sub = 0; sub < 2; sub++) {
        int nc = 0;
        for (int f = 0; f < cnt; f++) {
            hm_vec3 a = cur[f].a, b = cur[f].b, c = cur[f].c;
            hm_vec3 ab = hm_v3_norm(hm_v3_add(a, b));
            hm_vec3 bc = hm_v3_norm(hm_v3_add(b, c));
            hm_vec3 ca = hm_v3_norm(hm_v3_add(c, a));
            nxt[nc++] = (tri3){ a, ab, ca };
            nxt[nc++] = (tri3){ b, bc, ab };
            nxt[nc++] = (tri3){ c, ca, bc };
            nxt[nc++] = (tri3){ ab, bc, ca };
        }
        memcpy(cur, nxt, (size_t)nc * sizeof(tri3));
        cnt = nc;
    }

    for (int f = 0; f < cnt; f++) {
        hm_vec3 pa = boulder_deform(cur[f].a, pn, pd, sx, sy, sz, ox, oy, oz);
        hm_vec3 pb = boulder_deform(cur[f].b, pn, pd, sx, sy, sz, ox, oy, oz);
        hm_vec3 pc = boulder_deform(cur[f].c, pn, pd, sx, sy, sz, ox, oy, oz);
        hm_vec3 fn = hm_v3_norm(hm_v3_cross(hm_v3_sub(pb, pa), hm_v3_sub(pc, pa)));
        hm_vec3 mid = hm_v3_scale(hm_v3_add(hm_v3_add(pa, pb), pc), 1.0f / 3.0f);
        float broad = vnoise3(mid.x * 1.4f + ox, mid.y * 1.4f + oy, mid.z * 1.4f + oz) * 0.5f + 0.5f;
        float fine  = vnoise3(mid.x * 4.5f - ox, mid.y * 4.5f + oy, mid.z * 4.5f - oz) * 0.5f + 0.5f;
        float shade = 0.84f + 0.28f * fine;
        float rr = (0.24f + 0.18f * broad) * shade;
        float rg = (0.245f + 0.155f * broad) * shade;
        float rb = (0.26f + 0.12f * broad) * shade;
        /* Snow cap on upward-facing facets (`slopeRocks.ts`: smoothstep(0.46, 0.70, ny)) */
        float cap = hm_proc_smooth((fn.y + (broad - 0.5f) * 0.24f + (fine - 0.5f) * 0.14f - 0.46f) / 0.24f);
        float lip_ao = 1.0f - cap * (1.0f - cap) * 0.30f;
        float sr = 0.80f * (0.95f + 0.09f * broad);
        float sg = 0.83f * (0.95f + 0.09f * broad);
        float sb = 0.88f * (0.95f + 0.09f * broad);
        float cr = (rr + (sr - rr) * cap) * lip_ao;
        float cg = (rg + (sg - rg) * cap) * lip_ao;
        float cb = (rb + (sb - rb) * cap) * lip_ao;
        hm_pg_tri(out, pa, pb, pc, cr, cg, cb, 0.0f, cap, HM_MAT_STONE);
    }
}

/* ============================================================================
 * 3. Hooded & Robed Folk (`slopeFolk.ts` `folkShapes`)
 * ============================================================================ */

float hm_proc_build_folk(const hm_proc_folk_desc *d, hm_proc_geom *out) {
    if (!d || !out) return 0.0f;
    int pose = d->pose;
    float seat = (pose == HM_FOLK_SIT) ? 0.45f : (pose == HM_FOLK_KNEEL ? 0.25f : 0.0f);
    float tall = (pose == HM_FOLK_STAND) ? 1.42f : 0.72f;
    float head_at = seat + tall + 0.02f;

    int mask = (d->part_mask > 0) ? d->part_mask : 3;
    hm_vec3 origin = (mask == 3) ? hm_v3(d->x, d->y, d->z) : hm_v3(0.0f, 0.0f, 0.0f);
    float yaw = (mask == 3) ? d->yaw : 0.0f;

    /* Body (`part_mask & 1`) */
    if (mask & 1) {
        if (pose == HM_FOLK_STAND) {
            static const float stand_prof[9][2] = {
                {0.00f, 0.00f}, {0.34f, 0.00f}, {0.30f, 0.30f}, {0.24f, 0.75f},
                {0.20f, 1.00f}, {0.24f, 1.22f}, {0.20f, 1.38f}, {0.08f, 1.44f}, {0.00f, 1.44f}
            };
            emit_lathe_xform(out, origin, yaw, 0.0f, seat, 0.0f, 1.0f, 1.0f, 1.0f,
                             stand_prof, 9, 14, d->robe_r, d->robe_g, d->robe_b, 0.0f, 0.0f, HM_MAT_FABRIC);
        } else {
            static const float sit_prof[8][2] = {
                {0.00f, 0.00f}, {0.30f, 0.00f}, {0.26f, 0.25f}, {0.21f, 0.50f},
                {0.24f, 0.62f}, {0.20f, 0.70f}, {0.08f, 0.74f}, {0.00f, 0.74f}
            };
            emit_lathe_xform(out, origin, yaw, 0.0f, seat, 0.0f, 1.0f, 1.0f, 1.0f,
                             sit_prof, 8, 14, d->robe_r, d->robe_g, d->robe_b, 0.0f, 0.0f, HM_MAT_FABRIC);
            /* Lap & knees */
            emit_sphere_xform(out, origin, yaw, 0.0f, seat + 0.06f, 0.24f, 1.25f, 0.60f, 1.50f, 0.0f,
                              0.20f, 10, 6, (float)M_PI, d->robe_r, d->robe_g, d->robe_b, 0.0f, 0.0f, HM_MAT_FABRIC);
            if (pose == HM_FOLK_SIT) {
                static const float hem_prof[4][2] = {
                    {0.00f, 0.00f}, {0.26f, 0.00f}, {0.22f, 0.45f}, {0.00f, 0.45f}
                };
                emit_lathe_xform(out, origin, yaw, 0.0f, 0.0f, 0.42f, 1.0f, 1.0f, 0.80f,
                                 hem_prof, 4, 10, d->robe_r, d->robe_g, d->robe_b, 0.0f, 0.0f, HM_MAT_FABRIC);
            }
        }
        /* Sleeves & hands held before torso */
        float hands_y = seat + tall * 0.62f;
        for (int s = -1; s <= 1; s += 2) {
            emit_sphere_xform(out, origin, yaw, (float)s * 0.17f, hands_y, 0.20f, 1.0f, 1.2f, 1.4f, 0.0f,
                              0.075f, 8, 6, (float)M_PI, d->robe_r, d->robe_g, d->robe_b, 0.0f, 0.0f, HM_MAT_FABRIC);
            emit_sphere_xform(out, origin, yaw, (float)s * 0.07f, hands_y - 0.02f, 0.27f, 1.0f, 1.0f, 1.0f, 0.0f,
                              0.045f, 8, 6, (float)M_PI, d->skin_r, d->skin_g, d->skin_b, 0.0f, 0.0f, HM_MAT_PLASTER);
        }
    }

    /* Head (`part_mask & 2`) — centered at local origin when `part_mask == 2`, or raised to `head_at` when `part_mask == 3` */
    if (mask & 2) {
        float hy = (mask == 3) ? head_at : 0.0f;
        /* Deep hood */
        emit_sphere_xform(out, origin, yaw, 0.0f, hy + 0.13f, 0.0f, 1.0f, 1.15f, 1.10f, -0.20f,
                          0.17f, 14, 10, (float)(M_PI * 0.72), d->hood_r, d->hood_g, d->hood_b, 0.0f, 0.0f, HM_MAT_FABRIC);
        /* Dark shadowed face oval */
        emit_sphere_xform(out, origin, yaw, 0.0f, hy + 0.11f, 0.05f, 0.85f, 1.05f, 0.70f, 0.0f,
                          0.12f, 12, 8, (float)M_PI, 0.055f, 0.043f, 0.039f, 0.0f, 0.0f, HM_MAT_FABRIC);
        /* Nose/chin hint */
        emit_sphere_xform(out, origin, yaw, 0.0f, hy + 0.06f, 0.15f, 1.0f, 1.0f, 1.0f, 0.0f,
                          0.035f, 6, 4, (float)M_PI, d->skin_r, d->skin_g, d->skin_b, 0.0f, 0.0f, HM_MAT_PLASTER);
    }

    return head_at;
}

/* ============================================================================
 * 4. Cave Outdoor Camp (`slopeDungeon.ts` `layCamp` + seated Hermit)
 * ============================================================================ */

void hm_proc_build_camp(const hm_proc_camp_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    /* Frame matches `slopeDungeon.ts`: +t along (ax, az), +lat along (-az, ax) -> right-handed */
    float ax = d->ax, az = d->az;
    float lx = -az, lz = ax;
    float mx = d->mouth_x, my = d->mouth_y, mz = d->mouth_z;
    #define CAMP_PT(lat, t, dy) hm_v3(mx + lx * (lat) + ax * (t), my + (dy), mz + lz * (lat) + az * (t))

    hm_prng rng = { d->seed * 2654435761u + 31337u };
    float tc = -(d->camp_r - 0.5f); /* -7.0m in front of mouth */
    float fx = 2.7f, ft = tc + 0.8f;

    /* 1. 11-stone campfire ring */
    for (int i = 0; i < 11; i++) {
        float a = ((float)i / 11.0f) * (float)(2.0 * M_PI);
        float sx = fx + 0.62f * cosf(a);
        float st = ft + 0.62f * sinf(a);
        float sc = hm_prng_range(&rng, 0.80f, 1.20f);
        float shade = 0.82f + 0.25f * hm_prng_next(&rng);
        hm_vec3 sp = CAMP_PT(sx, st, 0.07f);
        emit_sphere_xform(out, sp, a * 3.0f, 0.0f, 0.0f, 0.0f, 1.0f * sc, 0.68f * sc, 1.0f * sc, 0.0f,
                          0.17f, 6, 4, (float)M_PI, 0.34f * shade, 0.35f * shade, 0.38f * shade, 0.0f, 1.0f, HM_MAT_STONE);
    }
    /* Glowing ember bed + 5 charred tepee fire logs + layered flame pyramid */
    hm_vec3 fp = CAMP_PT(fx, ft, 0.0f);
    emit_cylinder(out, hm_v3(fp.x, fp.y + 0.01f, fp.z), hm_v3(fp.x, fp.y + 0.09f, fp.z),
                  0.46f, 0.38f, 9, 0.95f, 0.34f, 0.08f, 1.9f, 0.0f, HM_MAT_FLAME);
    for (int i = 0; i < 5; i++) {
        float a = ((float)i / 5.0f) * (float)(2.0 * M_PI);
        hm_vec3 p0 = CAMP_PT(fx + 0.38f * cosf(a), ft + 0.38f * sinf(a), 0.06f);
        hm_vec3 p1 = CAMP_PT(fx + 0.04f * cosf(a), ft + 0.04f * sinf(a), 0.48f);
        emit_cylinder(out, p0, p1, 0.065f, 0.050f, 7, 0.26f, 0.19f, 0.14f, 0.0f, 0.0f, HM_MAT_WOOD);
    }
    hm_pg_flame_pyramid(out, fp.x, fp.y + 0.12f, fp.z, 1.05f);

    /* 2. Two heavy bench logs to sit on beside the fire (`slopeDungeon.ts` L2103-2104) */
    {
        float bx1 = fx + 1.75f, bt1 = ft - 0.40f;
        float a1 = (float)(M_PI * 0.5) + 0.25f;
        hm_vec3 p0 = CAMP_PT(bx1 - cosf(a1) * 0.95f, bt1 - sinf(a1) * 0.95f, 0.17f);
        hm_vec3 p1 = CAMP_PT(bx1 + cosf(a1) * 0.95f, bt1 + sinf(a1) * 0.95f, 0.17f);
        emit_cylinder(out, p0, p1, 0.20f, 0.19f, 9, 0.36f, 0.25f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);

        float bx2 = fx + 0.40f, bt2 = ft - 1.80f;
        float a2 = 0.15f;
        hm_vec3 q0 = CAMP_PT(bx2 - cosf(a2) * 0.95f, bt2 - sinf(a2) * 0.95f, 0.17f);
        hm_vec3 q1 = CAMP_PT(bx2 + cosf(a2) * 0.95f, bt2 + sinf(a2) * 0.95f, 0.17f);
        emit_cylinder(out, q0, q1, 0.20f, 0.19f, 9, 0.36f, 0.25f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);
    }

    /* 3. Ski rack across from fire (two posts + crossbar + optional leaning skis) */
    float rx = -3.4f, rt = tc + 1.2f;
    for (int s = -1; s <= 1; s += 2) {
        hm_vec3 p0 = CAMP_PT(rx, rt + (float)s * 0.95f, 0.0f);
        hm_vec3 p1 = CAMP_PT(rx, rt + (float)s * 0.95f, 1.45f);
        emit_cylinder(out, p0, p1, 0.06f, 0.05f, 6, 0.36f, 0.24f, 0.15f, 0.0f, 1.0f, HM_MAT_WOOD);
    }
    emit_cylinder(out, CAMP_PT(rx, rt - 1.02f, 1.32f), CAMP_PT(rx, rt + 1.02f, 1.32f),
                  0.042f, 0.042f, 6, 0.40f, 0.27f, 0.16f, 0.0f, 1.0f, HM_MAT_WOOD);

    if (d->include_skis) {
        float rack_yaw = atan2f(lx, lz);
        const float sk[4] = { -0.45f, -0.25f, 0.25f, 0.45f };
        for (int i = 0; i < 4; i++) {
            hm_vec3 sp = CAMP_PT(rx + 0.10f, rt + sk[i], 0.92f);
            float sr = (i < 2) ? 0.85f : 0.15f;
            float sg = (i < 2) ? 0.16f : 0.52f;
            float sb = (i < 2) ? 0.15f : 0.86f;
            emit_box_yp(out, sp.x, sp.y, sp.z, 0.02f, 0.92f, 0.055f, rack_yaw, 0.0f,
                        sr, sg, sb, 0.0f, 1.0f, HM_MAT_PLASTER);
        }
    }

    /* 4. 6-billet stacked firewood pile beside rack */
    for (int i = 0; i < 6; i++) {
        int row = (i < 3) ? 0 : 1;
        int k = (i < 3) ? i : (i - 3);
        float bx = rx - 0.9f + 0.17f * (float)k + 0.08f * (float)row;
        float bt = rt - 1.9f;
        float by = 0.09f + 0.15f * (float)row;
        hm_vec3 p0 = CAMP_PT(bx, bt - 0.37f, by);
        hm_vec3 p1 = CAMP_PT(bx, bt + 0.37f, by);
        emit_cylinder(out, p0, p1, 0.085f, 0.080f, 7, 0.38f, 0.26f, 0.17f, 0.0f, 1.0f, HM_MAT_WOOD);
    }

    /* 5. Two flanking mouth torch posts + iron cups & flames */
    for (int side = -1; side <= 1; side += 2) {
        float tx = (float)side * (d->mouth_hw + 0.7f);
        float tz = -0.9f;
        hm_vec3 p0 = CAMP_PT(tx, tz, 0.0f);
        hm_vec3 p1 = CAMP_PT(tx, tz, 2.10f);
        emit_cylinder(out, p0, p1, 0.06f, 0.045f, 6, 0.32f, 0.22f, 0.14f, 0.0f, 1.0f, HM_MAT_WOOD);
        emit_cylinder(out, CAMP_PT(tx, tz, 2.02f), CAMP_PT(tx, tz, 2.22f),
                      0.05f, 0.12f, 7, 0.15f, 0.15f, 0.17f, 0.0f, 1.0f, HM_MAT_IRON);
        hm_vec3 fl = CAMP_PT(tx, tz, 2.20f);
        hm_pg_flame_pyramid(out, fl.x, fl.y, fl.z, 0.42f);
    }

    /* 6. Seated hooded hermit on the bench log facing the campfire (`slopeDungeon.ts` L3308-3313) */
    if (d->include_hermit) {
        float hx = fx + 1.75f, ht = ft - 0.40f;
        hm_vec3 hp = CAMP_PT(hx, ht, -0.06f);
        hm_vec3 to_fire = hm_v3_sub(fp, hp);
        float hyaw = atan2f(to_fire.x, to_fire.z);
        hm_proc_folk_desc hd = {
            HM_FOLK_SIT, 3,
            hp.x, hp.y, hp.z, hyaw,
            0.24f, 0.29f, 0.23f, /* robe: 0x3d4a3a */
            0.48f, 0.20f, 0.16f, /* hood: 0x7a3328 */
            0.73f, 0.55f, 0.44f  /* skin: 0xb98c70 */
        };
        hm_proc_build_folk(&hd, out);
    }

    #undef CAMP_PT
}

/* ============================================================================
 * 5. Course Furniture (`slopeSign.ts` + `slopeFinish.ts`)
 * ============================================================================ */

void hm_proc_build_fork_sign(const hm_proc_fork_sign_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    const float W = 2.4f, H = 0.44f;
    hm_vec3 o = hm_v3(d->x, d->y, d->z);
    /* Tapered 8-sided timber post (`slopeSign.ts`: r=0.08..0.07, h=3.2) */
    emit_cylinder(out, o, hm_v3(o.x, o.y + 3.2f, o.z), 0.08f, 0.07f, 8,
                  0.36f, 0.25f, 0.18f, 0.0f, 1.0f, HM_MAT_WOOD);
    /* Two canted resort trail boards (upper left, lower right) */
    float cy = cosf(d->yaw), sy = sinf(d->yaw);
    for (int k = 0; k < 2; k++) {
        int to_right = (k == 1);
        float side = to_right ? 1.0f : -1.0f;
        float bx = side * (W * 0.5f + 0.06f);
        float by = 2.75f - (float)k * 0.56f;
        float byaw = d->yaw + (to_right ? -0.12f : 0.12f);
        float cx = o.x + bx * cy;
        float cz = o.z - bx * sy;
        /* Timber backing + cream border + deep resort green (#1f4a35) face + directional arrow */
        emit_box_yp(out, cx, o.y + by, cz, W * 0.5f, H * 0.5f, 0.03f, byaw, 0.0f,
                    0.36f, 0.25f, 0.18f, 0.0f, 1.0f, HM_MAT_WOOD);
        float fz_s = sinf(byaw), fz_c = cosf(byaw);
        emit_box_yp(out, cx + fz_s * 0.025f, o.y + by, cz + fz_c * 0.025f, W * 0.49f, H * 0.48f, 0.012f, byaw, 0.0f,
                    0.96f, 0.94f, 0.90f, 0.0f, 1.0f, HM_MAT_PLASTER);
        emit_box_yp(out, cx + fz_s * 0.034f, o.y + by, cz + fz_c * 0.034f, W * 0.46f, H * 0.40f, 0.010f, byaw, 0.0f,
                    0.12f, 0.29f, 0.21f, 0.0f, 1.0f, HM_MAT_PLASTER);
        /* Directional white arrow on pointing end */
        float ax = side * (W * 0.36f);
        emit_box_yp(out, cx + ax * fz_c + fz_s * 0.042f, o.y + by, cz - ax * fz_s + fz_c * 0.042f,
                    0.18f, 0.06f, 0.008f, byaw, 0.0f, 0.96f, 0.94f, 0.90f, 0.12f, 1.0f, HM_MAT_PLASTER);
    }
}

void hm_proc_build_finish_gate(const hm_proc_finish_gate_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    float dx = d->x1 - d->x0, dz = d->z1 - d->z0;
    float width = sqrtf(dx * dx + dz * dz);
    if (width < 2.0f) return;
    float top_y = fmaxf(d->y0, d->y1);
    float yaw = atan2f(-d->dir_x, -d->dir_z);

    /* Twin tall blue cylindrical posts (`slopeFinish.ts`: 0x1d63d8, r=0.12..0.10, h=7.0) */
    emit_cylinder(out, hm_v3(d->x0, d->y0, d->z0), hm_v3(d->x0, d->y0 + 7.0f, d->z0),
                  0.12f, 0.10f, 8, 0.114f, 0.388f, 0.847f, 0.0f, 1.0f, HM_MAT_METAL);
    emit_cylinder(out, hm_v3(d->x1, d->y1, d->z1), hm_v3(d->x1, d->y1 + 7.0f, d->z1),
                  0.12f, 0.10f, 8, 0.114f, 0.388f, 0.847f, 0.0f, 1.0f, HM_MAT_METAL);

    /* Overhead blue banner (`H = 2.2m`) with white/navy chequered top & bottom borders */
    float mx = 0.5f * (d->x0 + d->x1), mz = 0.5f * (d->z0 + d->z1);
    float by = top_y + 5.6f;
    float H = 2.2f;
    emit_box_yp(out, mx, by, mz, width * 0.5f, H * 0.5f, 0.04f, yaw, 0.0f,
                0.114f, 0.388f, 0.847f, 0.15f, 1.0f, HM_MAT_FABRIC);
    float cy = cosf(yaw), sy = sinf(yaw);
    float cell = H / 5.0f;
    int cols = (int)floorf(width / cell);
    if (cols < 4) cols = 4;
    if (cols > 40) cols = 40;
    float cw = width / (float)cols;
    for (int i = 0; i < cols; i++) {
        float u = -width * 0.5f + ((float)i + 0.5f) * cw;
        for (int row = 0; row < 2; row++) {
            float v = (row == 0) ? (H * 0.40f) : (-H * 0.40f);
            int light = ((i + row) & 1);
            float cr = light ? 0.96f : 0.05f;
            float cg = light ? 0.97f : 0.17f;
            float cb = light ? 1.00f : 0.42f;
            emit_box_yp(out, mx + u * cy + sy * 0.048f, by + v, mz - u * sy + cy * 0.048f,
                        cw * 0.49f, cell * 0.48f, 0.012f, yaw, 0.0f,
                        cr, cg, cb, 0.10f, 1.0f, HM_MAT_FABRIC);
        }
    }

    /* Blue & white painted snow finish bands across the line */
    if (d->include_paint) {
        float ux = dx / width, uz = dz / width;
        float fy = 0.5f * (d->y0 + d->y1) + 0.06f;
        /* Main 1.8m blue band */
        hm_vec3 b0 = hm_v3(d->x0 - ux * 0.5f, fy, d->z0 - uz * 0.5f);
        hm_vec3 b1 = hm_v3(d->x1 + ux * 0.5f, fy, d->z1 + uz * 0.5f);
        hm_vec3 b2 = hm_v3(b1.x + d->dir_x * 1.8f, fy, b1.z + d->dir_z * 1.8f);
        hm_vec3 b3 = hm_v3(b0.x + d->dir_x * 1.8f, fy, b0.z + d->dir_z * 1.8f);
        hm_pg_quad(out, b0, b3, b2, b1, 0.114f, 0.388f, 0.847f, 0.0f, 1.0f, HM_MAT_FABRIC);
        /* Leading 0.6m crisp white band */
        hm_vec3 w0 = hm_v3(b0.x - d->dir_x * 1.1f, fy, b0.z - d->dir_z * 1.1f);
        hm_vec3 w1 = hm_v3(b1.x - d->dir_x * 1.1f, fy, b1.z - d->dir_z * 1.1f);
        hm_vec3 w2 = hm_v3(b1.x - d->dir_x * 0.5f, fy, b1.z - d->dir_z * 0.5f);
        hm_vec3 w3 = hm_v3(b0.x - d->dir_x * 0.5f, fy, b0.z - d->dir_z * 0.5f);
        hm_pg_quad(out, w0, w3, w2, w1, 0.95f, 0.97f, 1.00f, 0.0f, 1.0f, HM_MAT_SNOW);
    }
}
