#include "hm_proc_models.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---------------- Internal Primitive Emitters (CCW outward) ---------------- */

static void m_box(hm_proc_geom *g,
                  float cx, float cy, float cz,
                  float sx, float sy, float sz,
                  float rx, float ry, float rz,
                  float r, float gr, float bl, float em, hm_proc_mat mat) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    float cx_ = cosf(rx), sx_ = sinf(rx);
    float cy_ = cosf(ry), sy_ = sinf(ry);
    float cz_ = cosf(rz), sz_ = sinf(rz);
    /* XYZ Euler rotation (matches Three.js default Euler order) */
    #define XFORM_E(lx, ly, lz) ({ \
        float _x0 = (lx), _y0 = (ly), _z0 = (lz); \
        float _y1 = _y0 * cx_ - _z0 * sx_, _z1 = _y0 * sx_ + _z0 * cx_, _x1 = _x0; \
        float _x2 = _x1 * cy_ + _z1 * sy_, _z2 = -_x1 * sy_ + _z1 * cy_, _y2 = _y1; \
        float _x3 = _x2 * cz_ - _y2 * sz_, _y3 = _x2 * sz_ + _y2 * cz_, _z3 = _z2; \
        hm_v3(cx + _x3, cy + _y3, cz + _z3); \
    })
    hm_vec3 v000 = XFORM_E(-hx, -hy, -hz), v100 = XFORM_E( hx, -hy, -hz);
    hm_vec3 v110 = XFORM_E( hx,  hy, -hz), v010 = XFORM_E(-hx,  hy, -hz);
    hm_vec3 v001 = XFORM_E(-hx, -hy,  hz), v101 = XFORM_E( hx, -hy,  hz);
    hm_vec3 v111 = XFORM_E( hx,  hy,  hz), v011 = XFORM_E(-hx,  hy,  hz);
    #undef XFORM_E

    hm_pg_quad(g, v100, v110, v111, v101, r, gr, bl, em, 1.0f, mat);
    hm_pg_quad(g, v001, v011, v010, v000, r, gr, bl, em, 1.0f, mat);
    hm_pg_quad(g, v010, v011, v111, v110, r, gr, bl, em, 1.0f, mat);
    hm_pg_quad(g, v001, v000, v100, v101, r, gr, bl, em, 1.0f, mat);
    hm_pg_quad(g, v001, v101, v111, v011, r, gr, bl, em, 1.0f, mat);
    hm_pg_quad(g, v100, v000, v010, v110, r, gr, bl, em, 1.0f, mat);
}

static void m_cyl(hm_proc_geom *g, hm_vec3 p0, hm_vec3 p1,
                  float r0, float r1, int sides, int caps,
                  float r, float gr, float bl, float em, hm_proc_mat mat) {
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
        hm_vec3 d0 = hm_v3_add(hm_v3_scale(t0, cosf(a0)), hm_v3_scale(t1, sinf(a0)));
        hm_vec3 d1 = hm_v3_add(hm_v3_scale(t0, cosf(a1)), hm_v3_scale(t1, sinf(a1)));
        hm_vec3 q0 = hm_v3_add(p0, hm_v3_scale(d0, r0));
        hm_vec3 q1 = hm_v3_add(p0, hm_v3_scale(d1, r0));
        hm_vec3 q2 = hm_v3_add(p1, hm_v3_scale(d1, r1));
        hm_vec3 q3 = hm_v3_add(p1, hm_v3_scale(d0, r1));
        hm_pg_quad(g, q0, q1, q2, q3, r, gr, bl, em, 1.0f, mat);
        if (caps) {
            if (r1 > 1e-4f) hm_pg_tri(g, p1, q3, q2, r, gr, bl, em, 1.0f, mat);
            if (r0 > 1e-4f) hm_pg_tri(g, p0, q1, q0, r * 0.9f, gr * 0.9f, bl * 0.9f, em, 1.0f, mat);
        }
    }
}

static void m_sphere(hm_proc_geom *g,
                     float cx, float cy, float cz,
                     float rx, float ry, float rz,
                     int segs, int rings, float th_start, float th_len,
                     float r, float gr, float bl, float em, hm_proc_mat mat) {
    for (int ri = 0; ri < rings; ri++) {
        float th0 = th_start + ((float)ri / (float)rings) * th_len;
        float th1 = th_start + ((float)(ri + 1) / (float)rings) * th_len;
        float y0 = cosf(th0), s0 = sinf(th0);
        float y1 = cosf(th1), s1 = sinf(th1);
        for (int si = 0; si < segs; si++) {
            float ph0 = ((float)si / (float)segs) * (float)(2.0 * M_PI);
            float ph1 = ((float)(si + 1) / (float)segs) * (float)(2.0 * M_PI);
            hm_vec3 a = hm_v3(cx + cosf(ph0) * s0 * rx, cy + y0 * ry, cz + sinf(ph0) * s0 * rz);
            hm_vec3 b = hm_v3(cx + cosf(ph1) * s0 * rx, cy + y0 * ry, cz + sinf(ph1) * s0 * rz);
            hm_vec3 c = hm_v3(cx + cosf(ph1) * s1 * rx, cy + y1 * ry, cz + sinf(ph1) * s1 * rz);
            hm_vec3 d = hm_v3(cx + cosf(ph0) * s1 * rx, cy + y1 * ry, cz + sinf(ph0) * s1 * rz);
            if (th0 > 1e-4f) hm_pg_tri(g, a, b, c, r, gr, bl, em, 1.0f, mat);
            if (th1 < (float)M_PI - 1e-4f) hm_pg_tri(g, a, c, d, r, gr, bl, em, 1.0f, mat);
        }
    }
}

static void m_torus_xz(hm_proc_geom *g, float cx, float cy, float cz,
                       float R, float tr, int segs, int rings,
                       float r, float gr, float bl, float em, hm_proc_mat mat) {
    for (int i = 0; i < segs; i++) {
        float a0 = (float)i / (float)segs * (float)(2.0 * M_PI);
        float a1 = (float)(i + 1) / (float)segs * (float)(2.0 * M_PI);
        float ca0 = cosf(a0), sa0 = sinf(a0);
        float ca1 = cosf(a1), sa1 = sinf(a1);
        for (int j = 0; j < rings; j++) {
            float b0 = (float)j / (float)rings * (float)(2.0 * M_PI);
            float b1 = (float)(j + 1) / (float)rings * (float)(2.0 * M_PI);
            float r0 = R + cosf(b0) * tr, y0 = cy + sinf(b0) * tr;
            float r1 = R + cosf(b1) * tr, y1 = cy + sinf(b1) * tr;
            hm_vec3 q0 = hm_v3(cx + ca0 * r0, y0, cz + sa0 * r0);
            hm_vec3 q1 = hm_v3(cx + ca1 * r0, y0, cz + sa1 * r0);
            hm_vec3 q2 = hm_v3(cx + ca1 * r1, y1, cz + sa1 * r1);
            hm_vec3 q3 = hm_v3(cx + ca0 * r1, y1, cz + sa0 * r1);
            hm_pg_quad(g, q0, q3, q2, q1, r, gr, bl, em, 1.0f, mat);
        }
    }
}

/* ============================================================================
 * 1. Rocket Cart (`game/slopeCart.ts`)
 * ============================================================================ */

void hm_proc_build_rocket_cart(int32_t part_mask, hm_proc_geom *out) {
    if (!out) return;
    int mask = (part_mask > 0) ? part_mask : 3;
    const float D = 0.42f;
    /* Body (`part_mask & 1`): 0.5m wide x 1.0m long base unit scaled by caller */
    if (mask & 1) {
        m_box(out, 0, -0.03f, 0, 0.50f, 0.06f, 1.00f, 0, 0, 0, 0.784f, 0.212f, 0.169f, 0, HM_MAT_METAL); /* red deck */
        m_box(out, 0, -0.02f, 0.50f, 0.52f, 0.05f, 0.04f, 0, 0, 0, 0.941f, 0.722f, 0.110f, 0, HM_MAT_METAL); /* yellow bumper */
        m_cyl(out, hm_v3(-0.28f, -0.12f, 0.53f), hm_v3(0.28f, -0.12f, 0.53f),
              0.035f, 0.035f, 8, 1, 0.165f, 0.173f, 0.188f, 0, HM_MAT_IRON);
        for (int sx = -1; sx <= 1; sx += 2) {
            float x = (float)sx * 0.21f;
            m_box(out, x, -D + 0.015f, 0.0f, 0.035f, 0.03f, 1.02f, 0, 0, 0, 0.604f, 0.639f, 0.678f, 0, HM_MAT_METAL);
            m_box(out, x, -D + 0.06f, 0.57f, 0.035f, 0.03f, 0.18f, -0.6f, 0, 0, 0.604f, 0.639f, 0.678f, 0, HM_MAT_METAL);
            for (int sz = -1; sz <= 1; sz += 2) {
                m_box(out, x, -D * 0.5f - 0.03f, (float)sz * 0.32f, 0.03f, D - 0.06f, 0.03f, 0, 0, 0,
                      0.165f, 0.173f, 0.188f, 0, HM_MAT_IRON);
            }
        }
    }
    /* Engine (`part_mask & 2`): centered at local origin when mask==2, or mounted at tail when mask==3 */
    if (mask & 2) {
        float ey = (mask == 3) ? 0.20f : 0.0f;
        float ez = (mask == 3) ? -0.35f : 0.0f;
        m_cyl(out, hm_v3(0, ey, ez - 0.31f), hm_v3(0, ey, ez + 0.31f),
              0.15f, 0.15f, 16, 1, 0.604f, 0.639f, 0.678f, 0, HM_MAT_METAL);
        m_sphere(out, 0, ey, ez + 0.31f, 0.15f, 0.15f, 0.15f, 14, 7, 0.0f, (float)M_PI,
                 0.784f, 0.212f, 0.169f, 0, HM_MAT_METAL);
        m_cyl(out, hm_v3(0, ey, ez - 0.51f), hm_v3(0, ey, ez - 0.31f),
              0.16f, 0.10f, 14, 1, 0.165f, 0.173f, 0.188f, 0, HM_MAT_IRON);
        for (int k = 0; k < 4; k++) {
            float a = (float)k * (float)(M_PI * 0.5) + (float)(M_PI * 0.25);
            m_box(out, cosf(a) * 0.19f, ey + sinf(a) * 0.19f, ez - 0.20f,
                  0.015f, 0.16f, 0.20f, 0, 0, a - (float)(M_PI * 0.5),
                  0.784f, 0.212f, 0.169f, 0, HM_MAT_METAL);
        }
    }
}

/* ============================================================================
 * 2. High-Wing Cessna Airplane (`game/slopePlane.ts`)
 * ============================================================================ */

void hm_proc_build_plane(hm_proc_geom *out) {
    if (!out) return;
    /* White fuselage, red stripe & wingtips, dark glass, steel struts & prop */
    const float wr = 0.949f, wg = 0.949f, wb = 0.933f;
    const float rr = 0.722f, rg = 0.149f, rb = 0.118f;
    const float gr = 0.106f, gg = 0.157f, gb = 0.212f;
    const float dr = 0.133f, dg = 0.133f, db = 0.133f;
    const float sr = 0.604f, sg = 0.624f, sb = 0.651f;

    m_box(out, 0, 0, 0.2f, 1.2f, 1.35f, 2.6f, 0, 0, 0, wr, wg, wb, 0, HM_MAT_PLASTER);
    m_cyl(out, hm_v3(0, 0.12f, -5.3f), hm_v3(0, 0.12f, -1.1f), 0.22f, 0.62f, 10, 1, wr, wg, wb, 0, HM_MAT_PLASTER);
    m_cyl(out, hm_v3(0, -0.05f, 1.45f), hm_v3(0, -0.05f, 2.75f), 0.62f, 0.50f, 12, 1, wr, wg, wb, 0, HM_MAT_PLASTER);
    m_sphere(out, 0, -0.05f, 2.82f, 0.22f, 0.22f, 0.22f, 12, 7, 0, (float)M_PI, rr, rg, rb, 0, HM_MAT_METAL);
    m_box(out, 0, -0.2f, -0.9f, 1.24f, 0.14f, 6.6f, 0, 0, 0, rr, rg, rb, 0, HM_MAT_METAL);
    /* Windscreen & side windows */
    m_box(out, 0, 0.45f, 1.45f, 1.1f, 0.6f, 0.06f, -0.6f, 0, 0, gr, gg, gb, 0, HM_MAT_GLASS);
    for (int s = -1; s <= 1; s += 2) {
        m_box(out, 0.61f * (float)s, 0.35f, 0.3f, 0.04f, 0.55f, 1.6f, 0, 0, 0, gr, gg, gb, 0, HM_MAT_GLASS);
    }
    /* High wing + red tips + steel struts */
    m_box(out, 0, 0.78f, 0.25f, 11.0f, 0.14f, 1.55f, 0, 0, 0, wr, wg, wb, 0, HM_MAT_PLASTER);
    for (int s = -1; s <= 1; s += 2) {
        m_box(out, 5.2f * (float)s, 0.78f, 0.25f, 0.6f, 0.16f, 1.57f, 0, 0, 0, rr, rg, rb, 0, HM_MAT_METAL);
        m_cyl(out, hm_v3(0.55f * (float)s, -0.55f, 0.4f), hm_v3(2.85f * (float)s, 0.72f, 0.4f),
              0.04f, 0.04f, 6, 1, sr, sg, sb, 0, HM_MAT_METAL);
    }
    /* Tailplane + vertical fin + red fin tip */
    m_box(out, 0, 0.30f, -5.0f, 3.6f, 0.10f, 0.9f, 0, 0, 0, wr, wg, wb, 0, HM_MAT_PLASTER);
    m_box(out, 0, 0.95f, -5.05f, 0.10f, 1.40f, 1.1f, 0.25f, 0, 0, wr, wg, wb, 0, HM_MAT_PLASTER);
    m_box(out, 0, 1.60f, -5.25f, 0.12f, 0.35f, 0.9f, 0.25f, 0, 0, rr, rg, rb, 0, HM_MAT_METAL);
    /* Tricycle wheels */
    const float wx[3] = { -0.9f, 0.9f, 0.0f }, wz[3] = { 0.0f, 0.0f, 2.0f }, wy[3] = { -1.15f, -1.15f, -1.05f };
    for (int i = 0; i < 3; i++) {
        m_cyl(out, hm_v3(wx[i] * 0.6f, -0.55f, wz[i]), hm_v3(wx[i], wy[i], wz[i]),
              0.04f, 0.04f, 6, 1, sr, sg, sb, 0, HM_MAT_METAL);
        m_cyl(out, hm_v3(wx[i] - 0.08f, wy[i], wz[i]), hm_v3(wx[i] + 0.08f, wy[i], wz[i]),
              0.28f, 0.28f, 12, 1, dr, dg, db, 0, HM_MAT_IRON);
    }
    /* 2-blade propeller */
    m_box(out, 0, -0.05f, 2.92f, 0.16f, 1.80f, 0.05f, 0, 0, 0.2f, dr, dg, db, 0, HM_MAT_IRON);
}

/* ============================================================================
 * 3. Flying Saucer (`game/slopeSaucer.ts`)
 * ============================================================================ */

void hm_proc_build_saucer(hm_proc_geom *out) {
    if (!out) return;
    static const float outline[11][2] = {
        {0.01f, -0.85f}, {2.1f, -0.85f}, {2.4f, -1.0f}, {3.0f, -1.0f},
        {5.5f,  -0.70f}, {8.0f, -0.22f}, {9.0f,  0.0f}, {8.1f,  0.26f},
        {5.6f,   0.72f}, {3.6f,  1.00f}, {3.4f,  1.0f}
    };
    const int segs = 40;
    for (int k = 0; k < 10; k++) {
        float r0 = outline[k][0], y0 = outline[k][1];
        float r1 = outline[k + 1][0], y1 = outline[k + 1][1];
        for (int si = 0; si < segs; si++) {
            float a0 = (float)si / (float)segs * (float)(2.0 * M_PI);
            float a1 = (float)(si + 1) / (float)segs * (float)(2.0 * M_PI);
            hm_vec3 p0 = hm_v3(cosf(a0) * r0, y0, sinf(a0) * r0);
            hm_vec3 p1 = hm_v3(cosf(a1) * r0, y0, sinf(a1) * r0);
            hm_vec3 p2 = hm_v3(cosf(a1) * r1, y1, sinf(a1) * r1);
            hm_vec3 p3 = hm_v3(cosf(a0) * r1, y1, sinf(a0) * r1);
            float shade = (si & 1) ? 0.94f : 1.0f;
            hm_pg_quad(out, p0, p3, p2, p1, 0.70f * shade, 0.74f * shade, 0.78f * shade, 0.08f, 1.0f, HM_MAT_METAL);
        }
    }
    /* Cyan glass dome */
    m_sphere(out, 0, 1.0f, 0, 3.4f, 2.55f, 3.4f, 24, 9, 0.0f, (float)(M_PI * 0.5),
             0.62f, 0.85f, 1.0f, 0.45f, HM_MAT_GLASS);
    /* 18 glowing rim lights */
    for (int i = 0; i < 18; i++) {
        float a = ((float)i / 18.0f) * (float)(2.0 * M_PI);
        m_sphere(out, cosf(a) * 8.75f, 0.04f, sinf(a) * 8.75f, 0.34f, 0.34f, 0.34f, 8, 5, 0, (float)M_PI,
                 0.45f, 1.00f, 0.88f, 1.8f, HM_MAT_FLAME);
    }
    /* Glowing belly beam emitter ring */
    m_torus_xz(out, 0, -1.0f, 0, 2.7f, 0.22f, 28, 6, 0.40f, 1.00f, 0.88f, 1.6f, HM_MAT_FLAME);
}

/* ============================================================================
 * 4. Giant 20m Snowman (`game/slopeSnowman.ts`)
 * ============================================================================ */

void hm_proc_build_snowman(uint32_t seed, hm_proc_geom *out) {
    if (!out) return;
    (void)seed;
    const float br[3] = { 4.4f, 3.3f, 2.4f };
    const float by[3] = { 3.8f, 10.2f, 14.9f };
    for (int b = 0; b < 3; b++) {
        m_sphere(out, 0, by[b], 0, br[b], br[b] * 0.94f, br[b], 18, 12, 0, (float)M_PI,
                 0.94f, 0.96f, 0.98f, 0, HM_MAT_SNOW);
    }
    /* Coal eyes, 5-coal smile, 3 coal buttons, carrot nose */
    for (int s = -1; s <= 1; s += 2) {
        float ex = (float)s * 0.85f, ey = 0.55f;
        float ez = sqrtf(fmaxf(0.0f, br[2] * br[2] - ex * ex - ey * ey)) * 0.96f;
        m_sphere(out, ex, by[2] + ey, ez, 0.30f, 0.30f, 0.30f, 8, 6, 0, (float)M_PI, 0.08f, 0.08f, 0.09f, 0, HM_MAT_IRON);
    }
    for (int i = 0; i < 5; i++) {
        float a = -0.9f + ((float)i / 4.0f) * 1.8f;
        float mx = sinf(a) * 1.1f, my = -0.75f - cosf(a) * 0.35f;
        float mz = sqrtf(fmaxf(0.0f, br[2] * br[2] - mx * mx - my * my)) * 0.96f;
        m_sphere(out, mx, by[2] + my, mz, 0.20f, 0.20f, 0.20f, 6, 5, 0, (float)M_PI, 0.08f, 0.08f, 0.09f, 0, HM_MAT_IRON);
    }
    m_cyl(out, hm_v3(0, by[2], br[2] * 0.92f), hm_v3(0, by[2], br[2] * 0.92f + 2.6f),
          0.42f, 0.02f, 10, 1, 0.91f, 0.45f, 0.10f, 0, HM_MAT_PLASTER);
    const float bty[3] = { 1.3f, 0.0f, -1.3f };
    for (int i = 0; i < 3; i++) {
        float bz = sqrtf(fmaxf(0.0f, br[1] * br[1] - bty[i] * bty[i])) * 0.96f;
        m_sphere(out, 0, by[1] + bty[i], bz, 0.32f, 0.32f, 0.32f, 8, 6, 0, (float)M_PI, 0.08f, 0.08f, 0.09f, 0, HM_MAT_IRON);
    }
    /* Black top hat */
    m_cyl(out, hm_v3(0.2f, by[2] + br[2] * 0.84f, -0.1f), hm_v3(0.24f, by[2] + br[2] * 0.84f + 0.22f, -0.1f),
          2.6f, 2.6f, 20, 1, 0.11f, 0.11f, 0.13f, 0, HM_MAT_FABRIC);
    m_cyl(out, hm_v3(0.24f, by[2] + br[2] * 0.84f + 0.22f, -0.1f), hm_v3(0.56f, by[2] + br[2] * 0.84f + 2.72f, -0.1f),
          1.8f, 1.7f, 20, 1, 0.11f, 0.11f, 0.13f, 0, HM_MAT_FABRIC);
    /* Red scarf torus + hanging tail */
    m_torus_xz(out, 0, 12.7f, 0, 2.45f, 0.55f, 24, 8, 0.70f, 0.15f, 0.18f, 0, HM_MAT_FABRIC);
    m_box(out, 1.4f, 11.2f, 2.2f, 0.95f, 3.4f, 0.35f, 0.15f, 0, 0.12f, 0.70f, 0.15f, 0.18f, 0, HM_MAT_FABRIC);
    /* Stick arms + uprooted fir club */
    m_cyl(out, hm_v3(-3.0f, 10.9f, 0.4f), hm_v3(-6.2f, 13.5f, 2.4f), 0.28f, 0.17f, 8, 1, 0.35f, 0.24f, 0.16f, 0, HM_MAT_WOOD);
    m_cyl(out, hm_v3( 3.0f, 10.9f, 0.4f), hm_v3( 6.0f, 12.8f, 2.2f), 0.28f, 0.17f, 8, 1, 0.35f, 0.24f, 0.16f, 0, HM_MAT_WOOD);
}

/* ============================================================================
 * 5. Striped 16-Gore Alpine Parachute (`game/slopeArm.ts`)
 * ============================================================================ */

void hm_proc_build_parachute(hm_proc_geom *out) {
    if (!out) return;
    const int gores = 16, rings = 8;
    const float th0_min = 0.09f, th_edge = 1.18f;
    for (int g = 0; g < gores; g++) {
        float cr, cg, cb;
        if (g == 4 || g == 12) { cr = 0.12f; cg = 0.36f; cb = 0.78f; }
        else if (g & 1)        { cr = 0.95f; cg = 0.96f; cb = 0.98f; }
        else                   { cr = 0.94f; cg = 0.42f; cb = 0.12f; }
        float ph0 = ((float)g / (float)gores) * (float)(2.0 * M_PI);
        float ph1 = ((float)(g + 1) / (float)gores) * (float)(2.0 * M_PI);
        for (int r = 0; r < rings; r++) {
            float t0 = th0_min + ((float)r / (float)rings) * (th_edge - th0_min);
            float t1 = th0_min + ((float)(r + 1) / (float)rings) * (th_edge - th0_min);
            float y0 = cosf(t0), s0 = sinf(t0);
            float y1 = cosf(t1), s1 = sinf(t1);
            hm_vec3 a = hm_v3(cosf(ph0) * s0, y0, sinf(ph0) * s0);
            hm_vec3 b = hm_v3(cosf(ph1) * s0, y0, sinf(ph1) * s0);
            hm_vec3 c = hm_v3(cosf(ph1) * s1, y1, sinf(ph1) * s1);
            hm_vec3 d = hm_v3(cosf(ph0) * s1, y1, sinf(ph0) * s1);
            /* Double-sided canopy gore */
            hm_pg_quad(out, a, b, c, d, cr, cg, cb, 0.0f, 1.0f, HM_MAT_FABRIC);
            hm_pg_quad(out, a, d, c, b, cr * 0.85f, cg * 0.85f, cb * 0.85f, 0.0f, 0.0f, HM_MAT_FABRIC);
        }
    }
}

/* ============================================================================
 * 6. Crystalline Blue Ice Ski-Jump Tower & In-Run (`game/slopeIce.ts`)
 * ============================================================================ */

void hm_proc_build_ice_jump(float tall, uint32_t seed, hm_proc_geom *out) {
    if (!out) return;
    if (tall < 10.0f) tall = 60.0f;
    (void)seed;
    const int n_inrun = 55, n_curve = 20, n_flat = 6;
    const int n_pts = 1 + n_inrun + n_curve + n_flat;
    const float steep = 33.0f * (float)M_PI / 180.0f;
    const float table = -14.0f * (float)M_PI / 180.0f;
    hm_vec3 pts[90];
    pts[0] = hm_v3(0.0f, tall, 0.4f);
    int idx = 1;
    for (int s = 1; s <= n_inrun; s++) {
        hm_vec3 prev = pts[idx - 1];
        pts[idx++] = hm_v3(0.0f, prev.y - sinf(steep), prev.z + cosf(steep));
    }
    for (int s = 1; s <= n_curve; s++) {
        float a = steep + (table - steep) * ((float)s / (float)n_curve);
        hm_vec3 prev = pts[idx - 1];
        pts[idx++] = hm_v3(0.0f, prev.y - sinf(a), prev.z + cosf(a));
    }
    for (int s = 1; s <= n_flat; s++) {
        hm_vec3 prev = pts[idx - 1];
        pts[idx++] = hm_v3(0.0f, prev.y - sinf(table), prev.z + cosf(table));
    }

    const float half = 2.8f;
    /* Uneven 7-sided blue ice tower + snow cap */
    m_cyl(out, hm_v3(0, -30.0f, 0), hm_v3(0, tall, 0), 4.25f, 3.4f, 7, 1, 0.72f, 0.89f, 0.98f, 0.16f, HM_MAT_GLASS);
    m_cyl(out, hm_v3(0, tall - 0.1f, 0), hm_v3(0, tall + 0.2f, 0), 3.55f, 3.55f, 7, 1, 0.95f, 0.97f, 0.99f, 0.0f, HM_MAT_SNOW);

    /* Snow deck, ice under-slab, side ice rails, and support piers */
    for (int i = 0; i + 1 < n_pts; i++) {
        hm_vec3 p0 = pts[i], p1 = pts[i + 1];
        hm_vec3 d = hm_v3_norm(hm_v3_sub(p1, p0));
        hm_vec3 n = hm_v3(0.0f, d.z, -d.y);
        /* Snow surface deck */
        hm_vec3 a0 = hm_v3(-half, p0.y, p0.z), b0 = hm_v3(half, p0.y, p0.z);
        hm_vec3 a1 = hm_v3(-half, p1.y, p1.z), b1 = hm_v3(half, p1.y, p1.z);
        hm_pg_quad(out, a0, a1, b1, b0, 0.95f, 0.97f, 0.99f, 0.0f, 1.0f, HM_MAT_SNOW);
        /* Crystalline blue ice under-slab & side walls */
        hm_vec3 u0 = hm_v3(-half - 0.15f, p0.y - n.y * 1.4f, p0.z - n.z * 1.4f);
        hm_vec3 v0 = hm_v3( half + 0.15f, p0.y - n.y * 1.4f, p0.z - n.z * 1.4f);
        hm_vec3 u1 = hm_v3(-half - 0.15f, p1.y - n.y * 1.4f, p1.z - n.z * 1.4f);
        hm_vec3 v1 = hm_v3( half + 0.15f, p1.y - n.y * 1.4f, p1.z - n.z * 1.4f);
        hm_pg_quad(out, a0, u0, u1, a1, 0.68f, 0.86f, 0.98f, 0.18f, 1.0f, HM_MAT_GLASS);
        hm_pg_quad(out, b1, v1, v0, b0, 0.68f, 0.86f, 0.98f, 0.18f, 1.0f, HM_MAT_GLASS);
        /* Side ice safety rails */
        for (int sd = -1; sd <= 1; sd += 2) {
            float rx = (float)sd * (half + 0.12f);
            hm_vec3 r0 = hm_v3(rx, p0.y, p0.z), r1 = hm_v3(rx, p1.y, p1.z);
            hm_vec3 t0 = hm_v3(rx, p0.y + 0.90f, p0.z), t1 = hm_v3(rx, p1.y + 0.90f, p1.z);
            hm_pg_quad(out, r0, t0, t1, r1, 0.72f, 0.89f, 0.99f, 0.22f, 1.0f, HM_MAT_GLASS);
            hm_pg_quad(out, r0, r1, t1, t0, 0.72f, 0.89f, 0.99f, 0.22f, 1.0f, HM_MAT_GLASS);
        }
        /* Solid blue ice wall descending into the snow every 4m */
        if ((i % 4) == 0 && i > 4) {
            m_cyl(out, hm_v3(0, -30.0f, p0.z), hm_v3(0, p0.y - 1.2f, p0.z),
                  2.4f, 1.9f, 6, 0, 0.62f, 0.84f, 0.97f, 0.15f, HM_MAT_GLASS);
        }
    }
}

/* ============================================================================
 * 7. Seven Held 3D Weapons (`game/slopeArms.ts` + `game/slopeGun.ts`, exact 1:1)
 * ============================================================================ */

static void m_torus_xy(hm_proc_geom *g, float cx, float cy, float cz,
                       float R, float tr, int segs, int rings,
                       float r, float gr, float bl, float em, hm_proc_mat mat) {
    for (int i = 0; i < segs; i++) {
        float a0 = (float)i / (float)segs * (float)(2.0 * M_PI);
        float a1 = (float)(i + 1) / (float)segs * (float)(2.0 * M_PI);
        float ca0 = cosf(a0), sa0 = sinf(a0);
        float ca1 = cosf(a1), sa1 = sinf(a1);
        for (int j = 0; j < rings; j++) {
            float b0 = (float)j / (float)rings * (float)(2.0 * M_PI);
            float b1 = (float)(j + 1) / (float)rings * (float)(2.0 * M_PI);
            float r0 = R + cosf(b0) * tr, z0 = cz + sinf(b0) * tr;
            float r1 = R + cosf(b1) * tr, z1 = cz + sinf(b1) * tr;
            hm_vec3 q0 = hm_v3(cx + ca0 * r0, cy + sa0 * r0, z0);
            hm_vec3 q1 = hm_v3(cx + ca1 * r0, cy + sa1 * r0, z0);
            hm_vec3 q2 = hm_v3(cx + ca1 * r1, cy + sa1 * r1, z1);
            hm_vec3 q3 = hm_v3(cx + ca0 * r1, cy + sa0 * r1, z1);
            hm_pg_quad(g, q0, q1, q2, q3, r, gr, bl, em, 1.0f, mat);
        }
    }
}

void hm_proc_build_weapon(int32_t kind, hm_proc_geom *out) {
    if (!out) return;
    /* Built in hand-local space (+Z forward, +Y up) matching `slopeArms.ts` & `slopeGun.ts` */
    const float BORE = 0.065f, TBORE = 0.075f, TUBE = 0.12f;
    const float st_r = 0.141f, st_g = 0.149f, st_b = 0.169f; /* 0x24262b blued steel */
    const float bl_r = 0.722f, bl_g = 0.737f, bl_b = 0.769f; /* 0xb8bcc4 sword steel */
    const float wd_r = 0.361f, wd_g = 0.200f, wd_b = 0.090f; /* 0x5c3317 walnut */
    const float gr_r = 0.141f, gr_g = 0.098f, gr_b = 0.059f; /* 0x24190f dark grip */
    const float dr_r = 0.173f, dr_g = 0.188f, dr_b = 0.212f; /* 0x2c3036 drum steel */
    const float tk_r = 0.420f, tk_g = 0.165f, tk_b = 0.102f; /* 0x6b2a1a fuel tank */
    const float br_r = 0.690f, br_g = 0.541f, br_b = 0.227f; /* 0xb08a3a brass */
    const float cp_r = 0.722f, cp_g = 0.392f, cp_b = 0.227f; /* 0xb8643a copper */
    const float ol_r = 0.290f, ol_g = 0.322f, ol_b = 0.212f; /* 0x4a5236 olive drab */
    const float wh_r = 0.427f, wh_g = 0.416f, wh_b = 0.322f; /* 0x6d6a52 warhead */

    switch (kind) {
        case 0: { /* 0: Two-Handed Long Sword (`slopeArms.ts` L85-95) */
            /* Diamond-section broad tapering blade */
            const int segs = 3;
            const float bz[4]  = { 0.07f, 0.40f, 0.85f, 1.13f };
            const float bw[4]  = { 0.036f, 0.032f, 0.022f, 0.004f };
            const float bt[4]  = { 0.013f, 0.011f, 0.008f, 0.003f };
            for (int i = 0; i < segs; i++) {
                hm_vec3 a0 = hm_v3(-bw[i], 0, bz[i]),     a1 = hm_v3(0,  bt[i], bz[i]);
                hm_vec3 a2 = hm_v3( bw[i], 0, bz[i]),     a3 = hm_v3(0, -bt[i], bz[i]);
                hm_vec3 b0 = hm_v3(-bw[i+1], 0, bz[i+1]), b1 = hm_v3(0,  bt[i+1], bz[i+1]);
                hm_vec3 b2 = hm_v3( bw[i+1], 0, bz[i+1]), b3 = hm_v3(0, -bt[i+1], bz[i+1]);
                hm_pg_quad(out, a0, b0, b1, a1, bl_r, bl_g, bl_b, 0.04f, 1.0f, HM_MAT_METAL);
                hm_pg_quad(out, a1, b1, b2, a2, bl_r * 0.96f, bl_g * 0.96f, bl_b * 0.96f, 0.04f, 1.0f, HM_MAT_METAL);
                hm_pg_quad(out, a2, b2, b3, a3, bl_r * 0.88f, bl_g * 0.88f, bl_b * 0.88f, 0.04f, 1.0f, HM_MAT_METAL);
                hm_pg_quad(out, a3, b3, b0, a0, bl_r * 0.92f, bl_g * 0.92f, bl_b * 0.92f, 0.04f, 1.0f, HM_MAT_METAL);
            }
            m_box(out, 0, 0, 0.055f, 0.27f, 0.028f, 0.032f, 0, 0, 0, bl_r, bl_g, bl_b, 0, HM_MAT_METAL);
            m_cyl(out, hm_v3(0, 0, -0.21f), hm_v3(0, 0, 0.045f), 0.018f, 0.018f, 10, 1, gr_r, gr_g, gr_b, 0, HM_MAT_WOOD);
            m_sphere(out, 0, 0, -0.23f, 0.030f, 0.030f, 0.030f, 12, 8, 0, (float)M_PI, bl_r, bl_g, bl_b, 0, HM_MAT_METAL);
            break;
        }
        case 1: /* 1: Self-Loading Pistol (`slopeArms.ts` L98-104) */
            m_box(out, 0, BORE, 0.08f, 0.030f, 0.034f, 0.20f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, -0.005f, 0.03f, 0.008f, 0.012f, 0.05f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, -0.01f, -0.01f, 0.028f, 0.11f, 0.04f, 0.28f, 0, 0, 0.227f, 0.165f, 0.110f, 0, HM_MAT_WOOD);
            break;
        case 2: /* 2: Pump Shotgun (`slopeArms.ts` L107-116) */
            m_box(out, 0, BORE - 0.004f, 0.04f, 0.044f, 0.060f, 0.22f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(0, BORE + 0.012f, 0.14f), hm_v3(0, BORE + 0.012f, 0.78f), 0.013f, 0.013f, 10, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(0, BORE - 0.016f, 0.14f), hm_v3(0, BORE - 0.016f, 0.66f), 0.011f, 0.011f, 10, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(0, BORE - 0.016f, 0.30f), hm_v3(0, BORE - 0.016f, 0.46f), 0.022f, 0.022f, 12, 1, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            m_box(out, 0, BORE - 0.05f, -0.24f, 0.040f, 0.075f, 0.32f, -0.14f, 0, 0, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            m_box(out, 0, -0.012f, -0.012f, 0.034f, 0.10f, 0.04f, 0.26f, 0, 0, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            break;
        case 3: /* 3: Pressurized Napalm Flamethrower (`slopeArms.ts` L119-133) */
            m_box(out, 0, BORE - 0.005f, 0.04f, 0.050f, 0.070f, 0.24f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(0, BORE, 0.16f), hm_v3(0, BORE, 0.60f), 0.016f, 0.016f, 10, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* Heavy muzzle heat shroud + brass nozzle lip */
            m_cyl(out, hm_v3(0, BORE, 0.50f), hm_v3(0, BORE, 0.66f), 0.030f, 0.030f, 12, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_torus_xy(out, 0, BORE, 0.655f, 0.028f, 0.005f, 14, 6, br_r, br_g, br_b, 0, HM_MAT_GOLD);
            /* Pressurized red-oxide fuel tank + twin brass bands + feed pipe */
            m_cyl(out, hm_v3(0, BORE - 0.10f, 0.07f), hm_v3(0, BORE - 0.10f, 0.37f), 0.060f, 0.060f, 16, 1, tk_r, tk_g, tk_b, 0, HM_MAT_METAL);
            m_torus_xy(out, 0, BORE - 0.10f, 0.10f, 0.061f, 0.006f, 16, 6, br_r, br_g, br_b, 0, HM_MAT_GOLD);
            m_torus_xy(out, 0, BORE - 0.10f, 0.34f, 0.061f, 0.006f, 16, 6, br_r, br_g, br_b, 0, HM_MAT_GOLD);
            m_cyl(out, hm_v3(0, BORE - 0.05f, 0.35f), hm_v3(0, BORE - 0.01f, 0.44f), 0.009f, 0.009f, 8, 1, br_r, br_g, br_b, 0, HM_MAT_GOLD);
            m_box(out, 0, -0.012f, -0.012f, 0.034f, 0.10f, 0.04f, 0.26f, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* Blue-white gas pilot flame at nozzle tip */
            m_sphere(out, 0, BORE, 0.675f, 0.014f, 0.014f, 0.026f, 8, 6, 0, (float)M_PI, 0.48f, 0.74f, 1.00f, 2.4f, HM_MAT_FLAME);
            break;
        case 4: /* 4: Thompson Submachine Gun (`slopeGun.ts` L26-59) */
            m_box(out, 0, TBORE - 0.006f, 0.04f, 0.046f, 0.066f, 0.24f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(0, TBORE + 0.024f, 0.06f), hm_v3(0, TBORE + 0.049f, 0.06f), 0.008f, 0.008f, 8, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, -0.012f, 0.03f, 0.012f, 0.012f, 0.07f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, TBORE + 0.036f, -0.06f, 0.014f, 0.022f, 0.016f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, TBORE + 0.022f,  0.50f, 0.006f, 0.020f, 0.010f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* Finned barrel (11 cooling fins) + Cutts compensator */
            m_cyl(out, hm_v3(0, TBORE, 0.16f), hm_v3(0, TBORE, 0.47f), 0.012f, 0.012f, 10, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            for (int k = 0; k < 11; k++) {
                float fz = 0.17f + (float)k * 0.014f;
                m_cyl(out, hm_v3(0, TBORE, fz), hm_v3(0, TBORE, fz + 0.005f), 0.024f, 0.024f, 12, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            }
            m_cyl(out, hm_v3(0, TBORE, 0.47f), hm_v3(0, TBORE, 0.53f), 0.019f, 0.019f, 10, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* Walnut stock, buttplate, pistol grip, vertical foregrip */
            m_box(out, 0, TBORE - 0.050f, -0.23f,  0.040f, 0.075f, 0.30f, -0.14f, 0, 0, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            m_box(out, 0, TBORE - 0.075f, -0.385f, 0.042f, 0.110f, 0.02f, -0.14f, 0, 0, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            m_box(out, 0, -0.012f, -0.012f, 0.034f, 0.110f, 0.042f, 0.26f, 0, 0, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            m_box(out, 0, TBORE - 0.070f, 0.30f, 0.034f, 0.100f, 0.040f, 0.10f, 0, 0, wd_r, wd_g, wd_b, 0, HM_MAT_WOOD);
            /* Round drum magazine with side flanges */
            m_cyl(out, hm_v3(-0.023f, TBORE - 0.105f, 0.085f), hm_v3(0.023f, TBORE - 0.105f, 0.085f), 0.085f, 0.085f, 20, 1, dr_r, dr_g, dr_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(-0.029f, TBORE - 0.105f, 0.085f), hm_v3(-0.023f, TBORE - 0.105f, 0.085f), 0.060f, 0.060f, 16, 1, dr_r, dr_g, dr_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3( 0.023f, TBORE - 0.105f, 0.085f), hm_v3( 0.029f, TBORE - 0.105f, 0.085f), 0.060f, 0.060f, 16, 1, dr_r, dr_g, dr_b, 0, HM_MAT_IRON);
            break;
        case 5: /* 5: Tesla Lightning Gun (`slopeArms.ts` L136-148 + twin brass emitter prongs!) */
            m_box(out, 0, BORE - 0.004f, 0.03f, 0.050f, 0.070f, 0.22f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_cyl(out, hm_v3(0, BORE + 0.01f, 0.14f), hm_v3(0, BORE + 0.01f, 0.56f), 0.012f, 0.012f, 10, 1, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* 9 gleaming copper Tesla coils along the barrel */
            for (int k = 0; k < 9; k++) {
                m_torus_xy(out, 0, BORE + 0.01f, 0.18f + (float)k * 0.042f, 0.030f, 0.007f, 14, 6, cp_r, cp_g, cp_b, 0.04f, HM_MAT_GOLD);
            }
            /* Twin copper-brass arc discharge prongs curving around the plasma globe */
            for (int s = -1; s <= 1; s += 2) {
                m_cyl(out, hm_v3((float)s * 0.028f, BORE + 0.01f, 0.52f), hm_v3((float)s * 0.048f, BORE + 0.01f, 0.62f),
                      0.005f, 0.003f, 6, 1, cp_r, cp_g, cp_b, 0.08f, HM_MAT_GOLD);
            }
            m_box(out, 0, -0.012f, -0.012f, 0.034f, 0.10f, 0.04f, 0.26f, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, BORE - 0.05f, -0.20f, 0.040f, 0.075f, 0.26f, -0.14f, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* Glowing electric-cyan plasma emitter globe at muzzle */
            m_sphere(out, 0, BORE + 0.01f, 0.60f, 0.036f, 0.036f, 0.036f, 12, 8, 0, (float)M_PI, 0.42f, 0.78f, 1.00f, 2.8f, HM_MAT_FLAME);
            break;
        case 6: /* 6: Shoulder-Fired Bazooka (`slopeArms.ts` L154-164) */
        default:
            m_cyl(out, hm_v3(0, TUBE, -0.53f), hm_v3(0, TUBE, 0.65f), 0.048f, 0.048f, 16, 1, ol_r, ol_g, ol_b, 0, HM_MAT_METAL);
            m_cyl(out, hm_v3(0, TUBE, -0.67f), hm_v3(0, TUBE, -0.53f), 0.062f, 0.048f, 16, 1, ol_r, ol_g, ol_b, 0, HM_MAT_METAL);
            m_torus_xy(out, 0, TUBE, -0.28f, 0.050f, 0.007f, 16, 6, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_torus_xy(out, 0, TUBE,  0.10f, 0.050f, 0.007f, 16, 6, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_torus_xy(out, 0, TUBE,  0.52f, 0.050f, 0.007f, 16, 6, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, 0.03f, 0.00f, 0.030f, 0.10f, 0.050f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0, 0.03f, 0.34f, 0.030f, 0.10f, 0.045f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            m_box(out, 0.055f, TUBE + 0.035f, 0.42f, 0.010f, 0.065f, 0.025f, 0, 0, 0, st_r, st_g, st_b, 0, HM_MAT_IRON);
            /* Rocket warhead nose peeking from muzzle */
            m_cyl(out, hm_v3(0, TUBE, 0.62f), hm_v3(0, TUBE, 0.72f), 0.036f, 0.004f, 12, 1, wh_r, wh_g, wh_b, 0, HM_MAT_METAL);
            break;
    }
}
