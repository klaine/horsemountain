#include "hm_models.h"
#include "hm_face_colours.h"
#include "hm_anim.h"
#include "procgen/hm_proc_mesh.h"
#include "procgen/hm_proc_props.h"
#include "procgen/hm_proc_models.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void m_push(hm_mesh *m, hm_mesh_vert v) {
    if (m->count >= m->cap) {
        int next = m->cap ? m->cap * 2 : 8192;
        hm_mesh_vert *arr = (hm_mesh_vert *)realloc(m->data, (size_t)next * sizeof(hm_mesh_vert));
        if (!arr) return;
        m->data = arr;
        m->cap = next;
    }
    m->data[m->count++] = v;
}

static void sm_push(hm_skin_mesh *m, hm_skin_vert v) {
    if (m->count >= m->cap) {
        int next = m->cap ? m->cap * 2 : 8192;
        hm_skin_vert *arr = (hm_skin_vert *)realloc(m->data, (size_t)next * sizeof(hm_skin_vert));
        if (!arr) return;
        m->data = arr;
        m->cap = next;
    }
    m->data[m->count++] = v;
}

void hm_mesh_free(hm_mesh *m) {
    if (!m) return;
    free(m->data);
    m->data = NULL;
    m->count = m->cap = 0;
}

void hm_skin_mesh_free(hm_skin_mesh *m) {
    if (!m) return;
    free(m->data);
    m->data = NULL;
    m->count = m->cap = 0;
}

/* Deterministic 3D spatial hash in [0, 1) (matches `slopeFoes.ts` `furCoat` tuft noise) */
static inline float m_hash3(hm_vec3 p) {
    float d = sinf(p.x * 127.1f + p.y * 311.7f + p.z * 74.7f) * 43758.5453123f;
    return d - floorf(d);
}

/* ---------------- Smooth Organic Lofted Tube & Ellipsoid Primitives ---------------- */

typedef struct {
    hm_vec3 c;
    float rx, ry;
    float r, g, b;
} loft_ring;

static void add_loft_tube_ex(hm_mesh *m, hm_skin_mesh *sm, const loft_ring *rings, int n_rings, int segs,
                             bool cap_ends, float bone0, float bone1) {
    if (n_rings < 2 || segs < 3) return;
    hm_vec3 *pts = (hm_vec3 *)malloc((size_t)(n_rings * segs) * sizeof(hm_vec3));
    hm_vec3 *nrm = (hm_vec3 *)malloc((size_t)(n_rings * segs) * sizeof(hm_vec3));
    if (!pts || !nrm) { free(pts); free(nrm); return; }

    for (int i = 0; i < n_rings; i++) {
        hm_vec3 tang;
        if (i == 0) tang = hm_v3_sub(rings[1].c, rings[0].c);
        else if (i == n_rings - 1) tang = hm_v3_sub(rings[i].c, rings[i - 1].c);
        else tang = hm_v3_sub(rings[i + 1].c, rings[i - 1].c);
        tang = hm_v3_norm(tang);

        hm_vec3 ref = (fabsf(tang.x) < 0.85f) ? hm_v3(1.0f, 0.0f, 0.0f) : hm_v3(0.0f, 1.0f, 0.0f);
        hm_vec3 side = hm_v3_norm(hm_v3_cross(hm_v3_cross(tang, ref), tang));
        if (hm_v3_len(side) < 0.01f) side = hm_v3(1.0f, 0.0f, 0.0f);
        if (fabsf(tang.x) < 0.85f && side.x < 0.0f) side = hm_v3_scale(side, -1.0f);
        hm_vec3 up = hm_v3_norm(hm_v3_cross(tang, side));

        for (int s = 0; s < segs; s++) {
            float a = (float)s * (2.0f * (float)M_PI) / (float)segs;
            float ca = cosf(a), sa = sinf(a);
            hm_vec3 off = hm_v3_add(hm_v3_scale(side, ca * rings[i].rx),
                                    hm_v3_scale(up,   sa * rings[i].ry));
            pts[i * segs + s] = hm_v3_add(rings[i].c, off);
            hm_vec3 sn = hm_v3_add(hm_v3_scale(side, ca / fmaxf(rings[i].rx, 0.005f)),
                                   hm_v3_scale(up,   sa / fmaxf(rings[i].ry, 0.005f)));
            nrm[i * segs + s] = hm_v3_norm(sn);
        }
    }

    for (int i = 0; i < n_rings - 1; i++) {
        const loft_ring *r0 = &rings[i], *r1 = &rings[i + 1];
        float t0 = (float)i / (float)(n_rings - 1);
        float t1 = (float)(i + 1) / (float)(n_rings - 1);
        for (int s = 0; s < segs; s++) {
            int sn = (s + 1) % segs;
            hm_vec3 p00 = pts[i * segs + s],       n00 = nrm[i * segs + s];
            hm_vec3 p01 = pts[i * segs + sn],      n01 = nrm[i * segs + sn];
            hm_vec3 p10 = pts[(i + 1) * segs + s], n10 = nrm[(i + 1) * segs + s];
            hm_vec3 p11 = pts[(i + 1) * segs + sn],n11 = nrm[(i + 1) * segs + sn];
            if (m) {
                hm_mesh_vert v00 = { p00.x, p00.y, p00.z, n00.x, n00.y, n00.z, r0->r, r0->g, r0->b, 0.0f };
                hm_mesh_vert v01 = { p01.x, p01.y, p01.z, n01.x, n01.y, n01.z, r0->r, r0->g, r0->b, 0.0f };
                hm_mesh_vert v10 = { p10.x, p10.y, p10.z, n10.x, n10.y, n10.z, r1->r, r1->g, r1->b, 0.0f };
                hm_mesh_vert v11 = { p11.x, p11.y, p11.z, n11.x, n11.y, n11.z, r1->r, r1->g, r1->b, 0.0f };
                m_push(m, v00); m_push(m, v10); m_push(m, v01);
                m_push(m, v01); m_push(m, v10); m_push(m, v11);
            }
            if (sm) {
                hm_skin_vert v00 = { p00.x, p00.y, p00.z, n00.x, n00.y, n00.z, r0->r, r0->g, r0->b, 0, bone0, bone1, 1.0f - t0, t0 };
                hm_skin_vert v01 = { p01.x, p01.y, p01.z, n01.x, n01.y, n01.z, r0->r, r0->g, r0->b, 0, bone0, bone1, 1.0f - t0, t0 };
                hm_skin_vert v10 = { p10.x, p10.y, p10.z, n10.x, n10.y, n10.z, r1->r, r1->g, r1->b, 0, bone0, bone1, 1.0f - t1, t1 };
                hm_skin_vert v11 = { p11.x, p11.y, p11.z, n11.x, n11.y, n11.z, r1->r, r1->g, r1->b, 0, bone0, bone1, 1.0f - t1, t1 };
                sm_push(sm, v00); sm_push(sm, v10); sm_push(sm, v01);
                sm_push(sm, v01); sm_push(sm, v10); sm_push(sm, v11);
            }
        }
    }

    if (cap_ends) {
        hm_vec3 t0 = hm_v3_norm(hm_v3_sub(rings[0].c, rings[1].c));
        hm_vec3 t1 = hm_v3_norm(hm_v3_sub(rings[n_rings - 1].c, rings[n_rings - 2].c));
        for (int s = 0; s < segs; s++) {
            int sn = (s + 1) % segs;
            hm_vec3 a0 = pts[s], b0 = pts[sn], c0 = rings[0].c;
            int base = (n_rings - 1) * segs;
            hm_vec3 a1 = pts[base + s], b1 = pts[base + sn], c1 = rings[n_rings - 1].c;
            if (m) {
                m_push(m, (hm_mesh_vert){ c0.x, c0.y, c0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
                m_push(m, (hm_mesh_vert){ b0.x, b0.y, b0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
                m_push(m, (hm_mesh_vert){ a0.x, a0.y, a0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
                m_push(m, (hm_mesh_vert){ c1.x, c1.y, c1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
                m_push(m, (hm_mesh_vert){ a1.x, a1.y, a1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
                m_push(m, (hm_mesh_vert){ b1.x, b1.y, b1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
            }
            if (sm) {
                sm_push(sm, (hm_skin_vert){ c0.x, c0.y, c0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0, bone0, bone0, 1, 0 });
                sm_push(sm, (hm_skin_vert){ b0.x, b0.y, b0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0, bone0, bone0, 1, 0 });
                sm_push(sm, (hm_skin_vert){ a0.x, a0.y, a0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0, bone0, bone0, 1, 0 });
                sm_push(sm, (hm_skin_vert){ c1.x, c1.y, c1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0, bone1, bone1, 1, 0 });
                sm_push(sm, (hm_skin_vert){ a1.x, a1.y, a1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0, bone1, bone1, 1, 0 });
                sm_push(sm, (hm_skin_vert){ b1.x, b1.y, b1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0, bone1, bone1, 1, 0 });
            }
        }
    }
    free(pts);
    free(nrm);
}

static void add_loft_tube(hm_mesh *m, const loft_ring *rings, int n_rings, int segs, bool cap_ends) {
    add_loft_tube_ex(m, NULL, rings, n_rings, segs, cap_ends, 0, 0);
}

static void add_skin_loft(hm_skin_mesh *sm, const loft_ring *rings, int n_rings, int segs, bool cap_ends, float b0, float b1) {
    add_loft_tube_ex(NULL, sm, rings, n_rings, segs, cap_ends, b0, b1);
}

static void add_ellipsoid_ex(hm_mesh *m, hm_skin_mesh *sm, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                             float r, float g, float b, float emissive, float bone) {
    for (int i = 0; i < stacks; i++) {
        float p0 = (float)M_PI * ((float)i / (float)stacks - 0.5f);
        float p1 = (float)M_PI * ((float)(i + 1) / (float)stacks - 0.5f);
        float cp0 = cosf(p0), sp0 = sinf(p0);
        float cp1 = cosf(p1), sp1 = sinf(p1);
        for (int j = 0; j < slices; j++) {
            float t0 = 2.0f * (float)M_PI * ((float)j / (float)slices);
            float t1 = 2.0f * (float)M_PI * ((float)(j + 1) / (float)slices);
            hm_vec3 d[4] = {
                { cp0 * cosf(t0), sp0, cp0 * sinf(t0) },
                { cp0 * cosf(t1), sp0, cp0 * sinf(t1) },
                { cp1 * cosf(t0), sp1, cp1 * sinf(t0) },
                { cp1 * cosf(t1), sp1, cp1 * sinf(t1) }
            };
            hm_mesh_vert v[4];
            hm_skin_vert sv[4];
            for (int k = 0; k < 4; k++) {
                hm_vec3 p = { center.x + d[k].x * rad.x, center.y + d[k].y * rad.y, center.z + d[k].z * rad.z };
                hm_vec3 n = hm_v3_norm((hm_vec3){ d[k].x / fmaxf(rad.x, 1e-3f), d[k].y / fmaxf(rad.y, 1e-3f), d[k].z / fmaxf(rad.z, 1e-3f) });
                v[k]  = (hm_mesh_vert){ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, emissive };
                sv[k] = (hm_skin_vert){ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, emissive, bone, bone, 1.0f, 0.0f };
            }
            if (m) {
                m_push(m, v[0]); m_push(m, v[2]); m_push(m, v[1]);
                m_push(m, v[1]); m_push(m, v[2]); m_push(m, v[3]);
            }
            if (sm) {
                sm_push(sm, sv[0]); sm_push(sm, sv[2]); sm_push(sm, sv[1]);
                sm_push(sm, sv[1]); sm_push(sm, sv[2]); sm_push(sm, sv[3]);
            }
        }
    }
}

static void add_ellipsoid(hm_mesh *m, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                          float r, float g, float b, float emissive) {
    add_ellipsoid_ex(m, NULL, center, rad, stacks, slices, r, g, b, emissive, 0);
}

static void add_skin_ellipsoid(hm_skin_mesh *sm, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                               float r, float g, float b, float emissive, float bone) {
    add_ellipsoid_ex(NULL, sm, center, rad, stacks, slices, r, g, b, emissive, bone);
}

/* ---------------- Exact Browser Colors & Geometry Helpers (`outfit.ts` / `horseBody.ts` / `gear.ts`) ---------------- */

static inline hm_vec3 hex_rgb(uint32_t hex) {
    float r = (float)((hex >> 16) & 0xFF) / 255.0f;
    float g = (float)((hex >>  8) & 0xFF) / 255.0f;
    float b = (float)((hex >>  0) & 0xFF) / 255.0f;
    return hm_v3(powf(r, 2.2f), powf(g, 2.2f), powf(b, 2.2f));
}

static inline float m_smooth(float t) {
    float u = hm_clampf(t, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static inline hm_vec3 m_mottle(hm_vec3 c, hm_vec3 p, float by) {
    float h = sinf(p.x * 91.7f + p.y * 37.3f + p.z * 53.1f) * 43758.5453f;
    float f = h - floorf(h);
    float k = 1.0f + by * (f * 2.0f - 1.0f);
    return hm_v3(c.x * k, c.y * k, c.z * k);
}

static inline hm_vec3 v3_lerp(hm_vec3 a, hm_vec3 b, float t) {
    return hm_v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

static void add_skin_tri(hm_skin_mesh *sm, hm_vec3 a, hm_vec3 b, hm_vec3 c,
                         hm_vec3 col, float emissive, float b0, float b1, float w0, float w1) {
    hm_vec3 n = hm_v3_norm(hm_v3_cross(hm_v3_sub(b, a), hm_v3_sub(c, a)));
    sm_push(sm, (hm_skin_vert){ a.x, a.y, a.z, n.x, n.y, n.z, col.x, col.y, col.z, emissive, b0, b1, w0, w1 });
    sm_push(sm, (hm_skin_vert){ b.x, b.y, b.z, n.x, n.y, n.z, col.x, col.y, col.z, emissive, b0, b1, w0, w1 });
    sm_push(sm, (hm_skin_vert){ c.x, c.y, c.z, n.x, n.y, n.z, col.x, col.y, col.z, emissive, b0, b1, w0, w1 });
}

static void add_skin_quad(hm_skin_mesh *sm, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                          hm_vec3 col, float emissive, float b0, float b1, float w0, float w1) {
    add_skin_tri(sm, a, b, c, col, emissive, b0, b1, w0, w1);
    add_skin_tri(sm, a, c, d, col, emissive, b0, b1, w0, w1);
}

static void add_skin_box_rot(hm_skin_mesh *sm, hm_vec3 center, hm_vec3 size, float rx, float ry, float rz,
                             hm_vec3 col, float emissive, float b0, float b1, float w0, float w1) {
    float hx = size.x * 0.5f, hy = size.y * 0.5f, hz = size.z * 0.5f;
    float cx = cosf(rx), sx = sinf(rx), cy = cosf(ry), sy = sinf(ry), cz = cosf(rz), sz = sinf(rz);
    static const float faces[6][4][3] = {
        { { -1,-1, 1 }, {  1,-1, 1 }, {  1, 1, 1 }, { -1, 1, 1 } },
        { {  1,-1,-1 }, { -1,-1,-1 }, { -1, 1,-1 }, {  1, 1,-1 } },
        { {  1,-1, 1 }, {  1,-1,-1 }, {  1, 1,-1 }, {  1, 1, 1 } },
        { { -1,-1,-1 }, { -1,-1, 1 }, { -1, 1, 1 }, { -1, 1,-1 } },
        { { -1, 1, 1 }, {  1, 1, 1 }, {  1, 1,-1 }, { -1, 1,-1 } },
        { { -1,-1,-1 }, {  1,-1,-1 }, {  1,-1, 1 }, { -1,-1, 1 } }
    };
    for (int f = 0; f < 6; f++) {
        hm_vec3 pts[4];
        for (int k = 0; k < 4; k++) {
            float x = faces[f][k][0] * hx, y = faces[f][k][1] * hy, z = faces[f][k][2] * hz;
            float y1 = y * cx - z * sx, z1 = y * sx + z * cx;
            float x2 = x * cy + z1 * sy, z2 = -x * sy + z1 * cy;
            float x3 = x2 * cz - y1 * sz, y3 = x2 * sz + y1 * cz;
            pts[k] = hm_v3(center.x + x3, center.y + y3, center.z + z2);
        }
        add_skin_quad(sm, pts[0], pts[1], pts[2], pts[3], col, emissive, b0, b1, w0, w1);
    }
}

/* Exact `buildSkiGeometry` from `src/figures/gear.ts`: 24-section cambered twin-tip skis + steel edges + racing stripe! */
static void add_twintip_ski_skin(hm_skin_mesh *sm, float x_off, float length, float width, float ahead,
                                 float thick, uint32_t hex_col, const float *bind_z, int bind_count, float bone) {
    const int N = 24, P = 8;
    float back = length - ahead;
    float tip_len = fminf(0.26f, length * 0.2f);
    float tail_len = fminf(0.22f, length * 0.17f);
    hm_vec3 base_col = hex_rgb(hex_col), stripe_col = hex_rgb(0xede6d8), cap_col = hex_rgb(0x23262d), edge_col = hex_rgb(0xcbd2db), sole_col = hex_rgb(0x1b1e24);
    static const float prof_x[8] = { -0.5f, 0.5f, 0.5f, 0.43f, 0.14f, -0.14f, -0.43f, -0.5f };
    static const float prof_y[8] = {  0.0f, 0.0f, 0.32f, 1.0f, 1.06f,  1.06f,  1.0f,  0.32f };
    static const int   prof_k[8] = {  0,    0,    1,     2,    3,      3,      2,     1     };

    hm_vec3 pts[25][8], cols[25][8];
    for (int i = 0; i <= N; i++) {
        float t = (float)i / (float)N, z = -back + t * length;
        float from_tip = ahead - z, from_tail = z + back;
        float waist = 0.86f + 0.22f * powf(fabsf(t - 0.52f) * 2.0f, 1.8f);
        float tip_r = (from_tip < tip_len) ? sqrtf(fmaxf(0.03f, 1.0f - powf(1.0f - from_tip / tip_len, 2.2f))) : 1.0f;
        float tail_r = (from_tail < tail_len) ? sqrtf(fmaxf(0.08f, 1.0f - powf(1.0f - from_tail / tail_len, 2.2f))) : 1.0f;
        float w = width * waist * fminf(tip_r, tail_r);
        float tip_lift = (from_tip < tip_len) ? 0.11f * powf(1.0f - from_tip / tip_len, 2.2f) : 0.0f;
        float tail_lift = (from_tail < tail_len) ? 0.085f * powf(1.0f - from_tail / tail_len, 2.2f) : 0.0f;
        float y0 = tip_lift + tail_lift + 0.008f * sinf(t * (float)M_PI);
        float h = thick * (0.45f + 0.55f * fminf(tip_r, tail_r));
        bool is_cap = (from_tip < tip_len * 0.52f) || (from_tail < tail_len * 0.45f);
        for (int j = 0; j < P; j++) {
            pts[i][j] = hm_v3(x_off + prof_x[j] * w, y0 + prof_y[j] * h, z);
            int pk = prof_k[j];
            cols[i][j] = (pk == 0) ? edge_col : (pk == 1) ? sole_col : is_cap ? cap_col : (pk == 3) ? stripe_col : base_col;
        }
    }
    for (int i = 0; i < N; i++) {
        for (int j = 0; j < P; j++) {
            int j1 = (j + 1) % P;
            add_skin_quad(sm, pts[i][j], pts[i + 1][j], pts[i + 1][j1], pts[i][j1], cols[i][j], 0.0f, bone, bone, 1.0f, 0.0f);
        }
    }
    for (int bi = 0; bi < bind_count; bi++) {
        add_skin_box_rot(sm, hm_v3(x_off, thick + 0.018f, bind_z[bi]), hm_v3(width * 0.85f, 0.032f, 0.28f),
                         0, 0, 0, cap_col, 0.0f, bone, bone, 1.0f, 0.0f);
    }
}

/* ---------------- Binary GLB Loader + Exact `dressAdventurer` Ranger Outfit (`outfit.ts`) ---------------- */

static const char *find_json_key(const char *s, const char *end, const char *key) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t pl = strlen(pat);
    for (const char *p = s; p + pl < end; p++) {
        if (memcmp(p, pat, pl) == 0) {
            const char *q = p + pl;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
            if (q < end && *q == ':') {
                q++;
                while (q < end && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
                return q;
            }
        }
    }
    return NULL;
}

static bool parse_int_val(const char *p, const char *end, int *out) {
    if (!p || p >= end) return false;
    char *ep = NULL;
    long v = strtol(p, &ep, 10);
    if (ep == p) return false;
    *out = (int)v;
    return true;
}

static int map_glb_joint(int j) {
    if (j <= 1) return HM_BONE_PELVIS;
    if (j <= 4 || j == 7 || j == 31) return HM_BONE_TORSO;
    if (j <= 6) return HM_BONE_HEAD;
    if (j == 8) return HM_BONE_UARM_L;
    if (j <= 30) return HM_BONE_FARM_L;
    if (j == 32) return HM_BONE_UARM_R;
    if (j <= 54) return HM_BONE_FARM_R;
    if (j == 55) return HM_BONE_THIGH_L;
    if (j <= 59) return HM_BONE_CALF_L;
    if (j == 60) return HM_BONE_THIGH_R;
    return HM_BONE_CALF_R;
}

typedef struct { int buffer_view, byte_offset, count, comp_type; } glb_accessor;
typedef struct { int byte_offset, byte_length, byte_stride; } glb_view;

typedef enum {
    GLB_POSE_SKIER   = 0,
    GLB_POSE_MOUNTED = 1,
    GLB_POSE_WALKER  = 2,
    GLB_POSE_ORC     = 3,
    GLB_POSE_GOBLIN  = 4,
    GLB_POSE_DRAUGR  = 5,
    GLB_POSE_YETI    = 6,
    GLB_POSE_KING    = 7
} glb_pose_mode;

typedef struct {
    uint32_t tunic, trousers, boots, leather, cloak, metal, grip, skin, eye;
    float eye_emissive;
    float broad_x;
    bool is_yeti_fur;
    bool has_sword_back;
    bool has_accessories;
    bool has_helm;      /* a steel helmet, a close hood and a cowl, and the face in its own colours (`src/figures/helm.ts`) */
} glb_look;

typedef enum {
    GARM_BARE = 0, GARM_GLOVE = 1, GARM_BOOT = 2, GARM_TROUSERS = 3,
    GARM_TUNIC = 4, GARM_HOOD = 5, GARM_BRACER = 6, GARM_MANTLE = 7
} ranger_garment;

static hm_vec3 pose_human_rest_pt(hm_vec3 p, glb_pose_mode mode, float broad_x) {
    float x = p.x * broad_x, y = p.y, z = p.z * broad_x;
    if (fabsf(p.x) > 0.19f && y > 1.15f && y < 1.62f) {
        float sgn = p.x >= 0.0f ? 1.0f : -1.0f;
        float sh_x = sgn * 0.20f * broad_x, sh_y = 1.44f, sh_z = -0.02f;
        float ax = fabsf(p.x) - 0.20f, ay = y - sh_y, az = z - sh_z;
        float w = hm_clampf(ax / 0.10f, 0.0f, 1.0f);
        float ang_dn = 1.04f, ang_fw = 0.62f;
        if (mode == GLB_POSE_WALKER)      { ang_dn = 1.32f; ang_fw = 0.22f; }
        else if (mode == GLB_POSE_MOUNTED){ ang_dn = 0.96f; ang_fw = 0.78f; }
        else if (mode == GLB_POSE_ORC)    { ang_dn = 0.92f; ang_fw = 0.72f; }
        else if (mode == GLB_POSE_GOBLIN) { ang_dn = 0.85f; ang_fw = 0.88f; }
        else if (mode == GLB_POSE_DRAUGR) { ang_dn = 0.35f; ang_fw = 1.32f; }
        else if (mode == GLB_POSE_YETI)   { ang_dn = 0.88f; ang_fw = 0.66f; }
        else if (mode == GLB_POSE_KING)   { ang_dn = 0.75f; ang_fw = 0.95f; }
        ang_dn *= w; ang_fw *= w;
        float rx = ax * cosf(ang_dn) + ay * sinf(ang_dn);
        float ry = -ax * sinf(ang_dn) + ay * cosf(ang_dn);
        float fx = rx * cosf(ang_fw) - az * sinf(ang_fw);
        float fz = rx * sinf(ang_fw) + az * sinf(ang_fw);
        if (ax > 0.30f && mode != GLB_POSE_WALKER && mode != GLB_POSE_DRAUGR) {
            float ef = hm_clampf((ax - 0.30f) / 0.25f, 0.0f, 1.0f);
            fz += ef * 0.20f;
            ry += ef * 0.13f;
        }
        x = sh_x + sgn * fx; y = sh_y + ry; z = sh_z + fz;
    }
    if (mode == GLB_POSE_MOUNTED) {
        if (y < 0.96f) {
            float leg_t = hm_clampf((0.96f - y) / 0.96f, 0.0f, 1.0f);
            float sgn = x >= 0.0f ? 1.0f : -1.0f;
            x += sgn * (0.21f * sinf(leg_t * 2.1f) + 0.08f * leg_t);
            z += sinf(leg_t * (float)M_PI) * 0.28f - leg_t * 0.06f;
            y = 0.96f - leg_t * 0.74f;
        } else {
            float dy = y - 0.96f;
            z += dy * 0.20f; y = 0.96f + dy * 0.96f;
        }
        y += 0.56f; z -= 0.05f;
    } else if (mode == GLB_POSE_SKIER) {
        if (y < 0.94f) {
            float t = hm_clampf(y / 0.94f, 0.0f, 1.0f);
            z += sinf(t * (float)M_PI) * 0.15f;
            y = y * 0.88f + 0.045f;
            x += (x >= 0.0f ? 0.055f : -0.055f) * (1.0f - t * 0.5f);
        } else {
            float dy = y - 0.94f, la = 0.18f;
            y = 0.87f + dy * cosf(la) - z * sinf(la);
            z = dy * sinf(la) + z * cosf(la);
        }
    } else if (mode == GLB_POSE_ORC || mode == GLB_POSE_GOBLIN) {
        float crouch = (mode == GLB_POSE_ORC) ? 0.28f : 0.22f;
        if (y < 0.94f) {
            float t = hm_clampf(y / 0.94f, 0.0f, 1.0f);
            z += sinf(t * (float)M_PI) * 0.14f;
            y = y * 0.86f + 0.01f;
        } else {
            float dy = y - 0.94f;
            y = 0.82f + dy * cosf(crouch) - z * sinf(crouch);
            z = dy * sinf(crouch) + z * cosf(crouch);
        }
    } else if (mode == GLB_POSE_DRAUGR) {
        if (y >= 0.94f) {
            float dy = y - 0.94f, la = 0.18f;
            y = 0.94f + dy * cosf(la) - z * sinf(la);
            z = dy * sinf(la) + z * cosf(la);
        }
        y += 0.01f;
    } else {
        y += 0.01f;
    }
    return hm_v3(x, y, z);
}

/* Exact `dressAdventurer` (`outfit.ts`) & `furCoat` (`slopeFoes.ts` Yeti) on `figures/superhero-male.glb`! */
/* ---------------- The Rider's Helmet, Hood & Cowl (`src/figures/helm.ts`) ----------------
 * Surfaces of their own laid round the head by its measure, the head under them drawn whole: the hood had been the head's own skin
 * lifted off it, torn along the mesh's edges about the face, the ears swelling in it. The same shapes as the browser's. */

#define HELM_PI 3.14159265f
typedef struct { float w, f, b; } helm_slice;
typedef enum { HELM_STEEL, HELM_LINING, HELM_TRIM, HELM_CLOTH, HELM_HEM, HELM_ROLL, HELM_LEATHER } helm_paint;
typedef enum { HELM_ON_HEAD, HELM_BY_NECK, HELM_ON_COWL } helm_bones;

#define HELM_ROWS 26
#define HELM_GRID 48
typedef struct {
    hm_skin_mesh *out; glb_pose_mode mode; float broad_x;
    const hm_vec3 *pts; int n;
    float brow, chin, base, W, D, H, mid_z, high, low;
    helm_slice rows[HELM_ROWS + 1];
    hm_vec3 cloth, leather;
    hm_vec3 g[(HELM_GRID + 1) * (HELM_GRID + 1)], posed[(HELM_GRID + 1) * (HELM_GRID + 1)], nrm[(HELM_GRID + 1) * (HELM_GRID + 1)];
} helm_ctx;

static inline float helm_mix(float a, float b, float t) { return a + (b - a) * t; }
static inline float helm_step(float a, float b, float x) { return m_smooth((x - a) / (b - a)); }
static float helm_grain(hm_vec3 p) { float h = sinf(p.x * 291.7f + p.y * 137.3f + p.z * 353.1f) * 43758.5453f; return h - floorf(h); }

/* How far the head stands out at a height, to the side, before and behind. */
static helm_slice helm_across(const helm_ctx *c, float y) {
    helm_slice s = { 0.03f, -1.0f, 1.0f };
    for (int i = 0; i < c->n; i++) {
        hm_vec3 p = c->pts[i];
        if (fabsf(p.y - y) >= 0.022f) continue;
        s.w = fmaxf(s.w, fabsf(p.x)); s.f = fmaxf(s.f, p.z); s.b = fminf(s.b, p.z);
    }
    return s;
}

static hm_vec3 helm_colour(const helm_ctx *c, helm_paint paint, hm_vec3 p) {
    float n = helm_grain(p) * 2.0f - 1.0f;
    switch (paint) {
        case HELM_STEEL: {
            /* (Grey with next to no colour in it, and of a middling brightness, which is what the shader knows steel by.) */
            float dint = 0.5f + 0.5f * sinf(p.x * 83.0f + sinf(p.y * 61.0f) * 2.0f) * sinf(p.z * 71.0f + p.y * 47.0f);
            return hm_v3_scale(hm_v3(0.455f, 0.463f, 0.480f), 0.94f + 0.07f * dint + 0.02f * n + 0.05f * helm_step(c->brow - 0.05f, c->brow + c->H, p.y));
        }
        case HELM_LINING:  return hm_v3_scale(c->leather, 0.6f);
        /* (Brass, as bright and as yellow as the shader knows the tack's gold by.) */
        case HELM_TRIM:    return hm_v3_scale(hm_v3(0.535f, 0.350f, 0.130f), 1.0f + 0.01f * n);
        case HELM_HEM:     return hm_v3_scale(c->cloth, 0.8f * (1.0f + 0.06f * n));
        case HELM_ROLL:    return hm_v3_scale(c->cloth, (1.0f + 0.06f * n) * (0.92f + 0.12f * sinf(p.x * 60.0f + p.y * 90.0f)));
        case HELM_LEATHER: return hm_v3_scale(c->leather, 1.0f + 0.06f * n);
        default:           return hm_v3_scale(c->cloth, 1.0f + 0.06f * n);
    }
}

/* A point as the body is posed. (What is worn about the neck goes no way round with the arms, however wide of it it stands: past the
 * shoulders' breadth the pose bends a point with them, and it had torn the cowl's sides off into shards.) */
static hm_vec3 helm_posed(const helm_ctx *c, hm_vec3 p) {
    float over = p.x - hm_clampf(p.x, -0.185f, 0.185f);
    hm_vec3 q = pose_human_rest_pt(hm_v3(p.x - over, p.y, p.z), c->mode, c->broad_x);
    q.x += over * c->broad_x;
    return q;
}

/* What is laid out in the grid drawn: smooth, and where it comes round to where it began, with no crease down the join. */
static void helm_emit(helm_ctx *c, int rows, int cols, helm_paint paint, helm_bones bones) {
    int across = cols + 1, all = (rows + 1) * across;
    for (int i = 0; i < all; i++) { c->posed[i] = helm_posed(c, c->g[i]); c->nrm[i] = hm_v3(0, 0, 0); }
    for (int r = 0; r < rows; r++) for (int k = 0; k < cols; k++) {
        int a = r * across + k, b = a + 1, d = a + across, e = d + 1;
        hm_vec3 n0 = hm_v3_cross(hm_v3_sub(c->posed[d], c->posed[a]), hm_v3_sub(c->posed[b], c->posed[a]));
        hm_vec3 n1 = hm_v3_cross(hm_v3_sub(c->posed[d], c->posed[b]), hm_v3_sub(c->posed[e], c->posed[b]));
        /* (The second square's half goes b, d, e.) */
        c->nrm[a] = hm_v3_add(c->nrm[a], n0); c->nrm[d] = hm_v3_add(c->nrm[d], hm_v3_add(n0, n1)); c->nrm[b] = hm_v3_add(c->nrm[b], hm_v3_add(n0, n1)); c->nrm[e] = hm_v3_add(c->nrm[e], n1);
    }
    for (int r = 0; r <= rows; r++) {
        int i = r * across, j = i + cols;
        if (hm_v3_len(hm_v3_sub(c->g[i], c->g[j])) > 1e-5f) continue;
        c->nrm[i] = c->nrm[j] = hm_v3_add(c->nrm[i], c->nrm[j]);
    }
    for (int r = 0; r < rows; r++) for (int k = 0; k < cols; k++) {
        int a = r * across + k, b = a + 1, d = a + across, e = d + 1, six[6] = { a, d, b, b, d, e };
        for (int q = 0; q < 6; q++) {
            hm_vec3 rest = c->g[six[q]], p = c->posed[six[q]], n = hm_v3_norm(c->nrm[six[q]]), col = helm_colour(c, paint, rest);
            float body = bones == HELM_ON_HEAD ? 0.0f : bones == HELM_ON_COWL ? 0.62f : 0.6f * helm_step(c->chin + 0.03f, c->chin - 0.05f, rest.y);
            sm_push(c->out, (hm_skin_vert){ p.x, p.y, p.z, n.x, n.y, n.z, col.x, col.y, col.z, 0.0f, (float)HM_BONE_HEAD, (float)HM_BONE_TORSO, 1.0f - body, body });
        }
    }
}

static float helm_rim(float c) { return c > 0.0f ? helm_mix(-0.05f, 0.006f, helm_step(0.2f, 0.75f, c)) : helm_mix(-0.05f, -0.078f, m_smooth(-c)); }

/* The helmet's surface, round it by `th` (before at none) and from its crown (0) to its rim (1), standing `lift` off. */
static hm_vec3 helm_shell(const helm_ctx *h, float th, float v, float lift) {
    float s = sinf(th), c = cosf(th), rim = helm_rim(c), a = v * HELM_PI * 0.5f;
    float round = powf(fmaxf(0.0f, sinf(a)), 0.92f), high = fmaxf(0.0f, cosf(a));
    float y = helm_mix(rim, h->H, powf(high, 1.06f)), out = 1.0f + (0.03f + 0.09f * helm_step(0.1f, 1.0f, -c)) * helm_step(0.02f, -0.07f, y);
    float crest = 1.0f + 0.018f * expf(-(s / 0.12f) * (s / 0.12f)) * helm_step(0.0f, 0.5f, v);
    return hm_v3(s * (h->W * round * out * crest + lift), h->brow + y + lift * high, h->mid_z + c * (h->D * round * out * crest + lift));
}

static helm_slice helm_slice_at(const helm_ctx *c, float y) {
    float t = hm_clampf((c->high - y) / (c->high - c->low), 0.0f, 1.0f) * (float)HELM_ROWS;
    int i = (int)t; if (i > HELM_ROWS - 1) i = HELM_ROWS - 1;
    float f = t - (float)i; helm_slice a = c->rows[i], b = c->rows[i + 1];
    return (helm_slice){ helm_mix(a.w, b.w, f), helm_mix(a.f, b.f, f), helm_mix(a.b, b.b, f) };
}

static hm_vec3 helm_hood(const helm_ctx *h, float th, float y, float lift) {
    helm_slice q = helm_slice_at(h, y);
    float off = 0.011f + lift - 0.016f * helm_step(h->brow - 0.04f, h->brow + 0.005f, y), s = sinf(th), c = cosf(th);
    float mid = (q.f + q.b) * 0.5f - 0.004f, deep = (q.f - q.b) * 0.5f, fold = 0.0035f * sinf(th * 9.0f + y * 60.0f) * helm_step(h->chin + 0.02f, h->chin - 0.05f, y);
    return hm_v3(s * (q.w + off + fold), y, mid + c * (deep + off + fold));
}
/* How far round from before the hood's edge stands at a height: open by the face, drawn in under the chin. */
static float helm_open(const helm_ctx *h, float y) { return 0.98f * sqrtf(helm_step(h->chin - 0.012f, h->chin + 0.075f, y)); }

/* A round cord along a line of points, so thick at each, closed on itself or not. */
static void helm_cord(helm_ctx *c, const hm_vec3 *line, const float *thick, int n, bool closed, int sides, float flat, helm_paint paint, helm_bones bones) {
    int rows = closed ? n : n - 1;
    for (int r = 0; r <= rows; r++) {
        int i = r % n;
        hm_vec3 at = line[i], before = line[closed ? (r - 1 + n) % n : (r > 0 ? r - 1 : 0)], after = line[closed ? (r + 1) % n : (r < n - 1 ? r + 1 : n - 1)];
        hm_vec3 along = hm_v3_norm(hm_v3_sub(after, before)), out = hm_v3_norm(hm_v3(at.x, 0.0f, at.z));
        hm_vec3 side = hm_v3_norm(hm_v3_sub(out, hm_v3_scale(along, hm_v3_dot(out, along)))), up = hm_v3_cross(along, side);
        for (int k = 0; k <= sides; k++) {
            float th = -(float)(k % sides) / (float)sides * HELM_PI * 2.0f;
            c->g[r * (sides + 1) + k] = hm_v3_add(at, hm_v3_add(hm_v3_scale(side, cosf(th) * thick[i] * flat), hm_v3_scale(up, sinf(th) * thick[i])));
        }
    }
    helm_emit(c, rows, sides, paint, bones);
}

static void add_helm(hm_skin_mesh *out, const hm_vec3 *pts, int n, hm_vec3 head, float base, hm_vec3 cloth, hm_vec3 leather, glb_pose_mode mode, float broad_x) {
    helm_ctx *c = (helm_ctx *)calloc(1, sizeof(helm_ctx));
    if (!c || n < 50) { free(c); return; }
    c->out = out; c->mode = mode; c->broad_x = broad_x; c->pts = pts; c->n = n; c->cloth = cloth; c->leather = leather; c->base = base;
    float top = -1e9f; c->chin = 1e9f;
    for (int i = 0; i < n; i++) { top = fmaxf(top, pts[i].y); if (pts[i].z > head.z + 0.07f) c->chin = fminf(c->chin, pts[i].y); }
    const float tall = top - head.y, share[3] = { 0.62f, 0.70f, 0.78f }, turn = HELM_PI * 2.0f;
    c->brow = head.y + tall * 0.64f;
    helm_slice skull = helm_across(c, head.y + tall * share[0]);
    for (int k = 1; k < 3; k++) { helm_slice q = helm_across(c, head.y + tall * share[k]); skull.w = fmaxf(skull.w, q.w); skull.f = fmaxf(skull.f, q.f); skull.b = fminf(skull.b, q.b); }
    c->mid_z = (skull.f + skull.b) * 0.5f; c->W = skull.w + 0.02f; c->D = (skull.f - skull.b) * 0.5f + 0.022f; c->H = top - c->brow + 0.03f;

    hm_vec3 line[HELM_GRID]; float thick[HELM_GRID];
    /* The helmet, its lining, and the roll of its rim. */
    for (int r = 0; r <= 16; r++) for (int k = 0; k <= 44; k++) c->g[r * 45 + k] = helm_shell(c, (float)(k % 44) / 44.0f * turn, (float)r / 16.0f, 0.0f);
    helm_emit(c, 16, 44, HELM_STEEL, HELM_ON_HEAD);
    for (int r = 0; r <= 10; r++) for (int k = 0; k <= 44; k++) c->g[r * 45 + k] = helm_shell(c, -(float)(k % 44) / 44.0f * turn, 0.55f + 0.045f * (float)r, -0.006f);
    helm_emit(c, 10, 44, HELM_LINING, HELM_ON_HEAD);
    for (int k = 0; k < 44; k++) { line[k] = helm_shell(c, (float)k / 44.0f * turn, 1.0f, -0.001f); thick[k] = 0.0048f; }
    helm_cord(c, line, thick, 44, true, 7, 1.0f, HELM_TRIM, HELM_ON_HEAD);
    /* A band about the brow, and one over the crown from before to behind, riveted. */
    for (int r = 0; r <= 5; r++) for (int k = 0; k <= 44; k++) {
        float v = hm_clampf(((float)r / 5.0f - 0.2f) / 0.6f, 0.0f, 1.0f);
        c->g[r * 45 + k] = helm_shell(c, (float)(k % 44) / 44.0f * turn, helm_mix(0.76f, 0.955f, v), (r == 0 || r == 5) ? 0.0f : 0.0042f);
    }
    helm_emit(c, 5, 44, HELM_TRIM, HELM_ON_HEAD);
    for (int r = 0; r <= 26; r++) for (int k = 0; k <= 6; k++) {
        float a = (float)r / 13.0f - 1.0f, w = 1.0f - (float)k / 3.0f;
        hm_vec3 p = helm_shell(c, a < 0.0f ? 0.0f : HELM_PI, fabsf(a) * 0.8f, 0.0f);
        float lift = (k == 0 || k == 6) ? -0.001f : 0.0045f + 0.007f * fmaxf(0.0f, 1.0f - fabsf(w) * 1.4f);
        hm_vec3 nn = hm_v3_norm(hm_v3(0.0f, (p.y - c->brow) / (c->H * c->H), (p.z - c->mid_z) / (c->D * c->D)));
        c->g[r * 7 + k] = hm_v3_add(hm_v3_add(p, hm_v3_scale(nn, lift)), hm_v3(w * 0.0135f, -(w * w) * 0.0012f, 0.0f));
    }
    helm_emit(c, 26, 6, HELM_TRIM, HELM_ON_HEAD);
    for (int i = 0; i < 16; i++) {
        hm_vec3 p = pose_human_rest_pt(helm_shell(c, ((float)i + 0.5f) / 16.0f * turn, helm_mix(0.76f, 0.955f, 0.5f), 0.0045f), mode, broad_x);
        add_skin_ellipsoid(out, p, hm_v3(0.0042f, 0.0042f, 0.0042f), 4, 6, 0.56f, 0.57f, 0.59f, 0.0f, (float)HM_BONE_HEAD);
    }

    /* The hood under it, open before the face from the brow to under the chin. */
    c->low = base - 0.03f; c->high = c->brow + 0.03f;
    helm_slice jaw = helm_across(c, c->chin + 0.03f), foot = helm_across(c, base);
    for (int r = 0; r <= HELM_ROWS; r++) {
        float y = helm_mix(c->high, c->low, (float)r / (float)HELM_ROWS); helm_slice s = helm_across(c, y);
        /* (Below the last of the head's own points there is nothing to measure by: as wide as the row above.) */
        if (s.f < s.b && r > 0) s = c->rows[r - 1];
        s.w = fminf(s.w, jaw.w + 0.012f);
        if (y < c->chin) { s.f = fminf(s.f, jaw.f - 0.03f); s.b = fmaxf(s.b, jaw.b - 0.05f); }
        c->rows[r] = s;
    }
    for (int pass = 0; pass < 4; pass++) {
        helm_slice was[HELM_ROWS + 1]; memcpy(was, c->rows, sizeof(was));
        for (int r = 0; r <= HELM_ROWS; r++) {
            helm_slice a = was[r > 0 ? r - 1 : 0], m = was[r], b = was[r < HELM_ROWS ? r + 1 : HELM_ROWS];
            c->rows[r] = (helm_slice){ (a.w + 2.0f * m.w + b.w) * 0.25f, (a.f + 2.0f * m.f + b.f) * 0.25f, (a.b + 2.0f * m.b + b.b) * 0.25f };
        }
    }
    for (int r = 0; r <= HELM_ROWS; r++) for (int k = 0; k <= 40; k++) {
        float y = helm_mix(c->high, c->low, (float)r / (float)HELM_ROWS), o = helm_open(c, y);
        c->g[r * 41 + k] = helm_hood(c, helm_mix(o, turn - o, (float)k / 40.0f), y, 0.0f);
    }
    helm_emit(c, HELM_ROWS, 40, HELM_CLOTH, HELM_BY_NECK);
    for (int i = 0; i <= 40; i++) {
        float k = (float)i / 20.0f - 1.0f, y = helm_mix(c->chin - 0.012f, c->brow + 0.01f, powf(fabsf(k), 1.5f)), o = helm_open(c, y);
        line[i] = helm_hood(c, k < 0.0f ? -o : o, y, 0.001f); thick[i] = 0.0055f;
    }
    helm_cord(c, line, thick, 41, false, 6, 1.0f, HELM_HEM, HELM_BY_NECK);
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i <= 14; i++) {
            float t = (float)i / 14.0f, y = helm_mix(c->brow - 0.045f, c->chin - 0.012f, powf(t, 0.8f));
            line[i] = helm_hood(c, (float)side * helm_mix(1.32f, 0.0f, t * t), y, 0.004f); thick[i] = 0.0075f;
        }
        helm_cord(c, line, thick, 15, false, 6, 0.35f, HELM_LEATHER, HELM_BY_NECK);
    }

    /* The cowl: the hood's skirts wound about the neck, in two loose rolls, over where the mantle ends. */
    static const float ROLLS[2][4] = { { 0.012f, 0.040f, 0.050f, 0.0f }, { 0.052f, 0.030f, 0.024f, 2.1f } };
    for (int q = 0; q < 2; q++) {
        float y0 = base + ROLLS[q][0], fat = ROLLS[q][1], wide = ROLLS[q][2], at = ROLLS[q][3];
        float w = fminf(foot.w, jaw.w + 0.02f) + wide, f = fminf(foot.f, jaw.f - 0.035f) + wide, b = fmaxf(foot.b, jaw.b - 0.035f) - wide;
        for (int i = 0; i < 40; i++) {
            float v = (float)i / 40.0f, th = v * turn;
            line[i] = hm_v3(sinf(th) * w, y0 - 0.022f * cosf(th) + 0.005f * sinf(th * 3.0f + at), (f + b) * 0.5f + cosf(th) * (f - b) * 0.5f);
            thick[i] = fat * (1.0f + 0.13f * sinf(v * HELM_PI * 10.0f + at) + 0.07f * sinf(v * HELM_PI * 26.0f + at * 2.0f));
        }
        helm_cord(c, line, thick, 40, true, 12, 1.0f, HELM_ROLL, HELM_ON_COWL);
    }
    free(c);
}

/* The body keeps a point twice, or more, along each seam of its picture: the first of those standing at one place, for each point. */
static int *weld_points(const hm_vec3 *p, int n) {
    int size = 1; while (size < n * 2) size <<= 1;
    int *table = (int *)malloc((size_t)size * sizeof(int)), *weld = (int *)malloc((size_t)n * sizeof(int));
    if (!table || !weld) { free(table); free(weld); return NULL; }
    for (int i = 0; i < size; i++) table[i] = -1;
    for (int i = 0; i < n; i++) {
        int32_t x = (int32_t)lroundf(p[i].x * 1e4f), y = (int32_t)lroundf(p[i].y * 1e4f), z = (int32_t)lroundf(p[i].z * 1e4f);
        uint32_t at = ((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u) & (uint32_t)(size - 1);
        for (;; at = (at + 1u) & (uint32_t)(size - 1)) {
            int k = table[at];
            if (k < 0) { table[at] = i; weld[i] = i; break; }
            if (lroundf(p[k].x * 1e4f) == x && lroundf(p[k].y * 1e4f) == y && lroundf(p[k].z * 1e4f) == z) { weld[i] = k; break; }
        }
    }
    free(table);
    return weld;
}
/* What has been summed at each point (and of how many, `cnt`, where given) shared among those at one place: smoothed or lifted each by
 * its own side of a seam alone, a garment opened there, at the shoulders and down the back of the head. */
static void weld_sums(hm_vec3 *sum, int *cnt, const int *weld, int n) {
    if (!weld) return;
    for (int i = 0; i < n; i++) if (weld[i] != i) { sum[weld[i]] = hm_v3_add(sum[weld[i]], sum[i]); if (cnt) cnt[weld[i]] += cnt[i]; }
    for (int i = 0; i < n; i++) if (weld[i] != i) { sum[i] = sum[weld[i]]; if (cnt) cnt[i] = cnt[weld[i]]; }
}

static bool load_glb_human_look(hm_skin_mesh *out, const char *glb_path, glb_pose_mode mode, const glb_look *lk) {
    if (!glb_path || !glb_path[0]) return false;
    FILE *f = fopen(glb_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 32) { fclose(f); return false; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return false; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return false; }
    fclose(f);

    uint32_t magic, version, total_len, json_len, json_type;
    memcpy(&magic, buf, 4); memcpy(&version, buf + 4, 4); memcpy(&total_len, buf + 8, 4);
    memcpy(&json_len, buf + 12, 4); memcpy(&json_type, buf + 16, 4);
    if (magic != 0x46546C67u || version != 2 || json_type != 0x4E4F534Au || 20 + json_len + 8 > (uint32_t)sz) { free(buf); return false; }
    const char *json = (const char *)(buf + 20), *jend = json + json_len;
    uint32_t bin_len, bin_type;
    memcpy(&bin_len, buf + 20 + json_len, 4); memcpy(&bin_type, buf + 24 + json_len, 4);
    if (bin_type != 0x004E4942u) { free(buf); return false; }
    const uint8_t *bin = buf + 28 + json_len;

    glb_view views[128]; int view_count = 0;
    const char *bvp = find_json_key(json, jend, "bufferViews");
    if (bvp && *bvp == '[') {
        const char *p = bvp + 1;
        while (p < jend && *p != ']' && view_count < 128) {
            while (p < jend && *p != '{' && *p != ']') p++;
            if (p >= jend || *p == ']') break;
            const char *os = p; int d = 0;
            while (p < jend) { if (*p == '{') d++; else if (*p == '}') { d--; p++; if (d == 0) break; continue; } p++; }
            glb_view v = { 0, 0, 0 };
            parse_int_val(find_json_key(os, p, "byteOffset"), p, &v.byte_offset);
            parse_int_val(find_json_key(os, p, "byteLength"), p, &v.byte_length);
            parse_int_val(find_json_key(os, p, "byteStride"), p, &v.byte_stride);
            views[view_count++] = v;
        }
    }
    glb_accessor accs[128]; int acc_count = 0;
    const char *acp = find_json_key(json, jend, "accessors");
    if (acp && *acp == '[') {
        const char *p = acp + 1;
        while (p < jend && *p != ']' && acc_count < 128) {
            while (p < jend && *p != '{' && *p != ']') p++;
            if (p >= jend || *p == ']') break;
            const char *os = p; int d = 0;
            while (p < jend) { if (*p == '{') d++; else if (*p == '}') { d--; p++; if (d == 0) break; continue; } p++; }
            glb_accessor a = { -1, 0, 0, 0 };
            parse_int_val(find_json_key(os, p, "bufferView"), p, &a.buffer_view);
            parse_int_val(find_json_key(os, p, "byteOffset"), p, &a.byte_offset);
            parse_int_val(find_json_key(os, p, "count"), p, &a.count);
            parse_int_val(find_json_key(os, p, "componentType"), p, &a.comp_type);
            accs[acc_count++] = a;
        }
    }

    const hm_vec3 COL_TUNIC    = hex_rgb(lk->tunic);
    const hm_vec3 COL_TROUSERS = hex_rgb(lk->trousers);
    const hm_vec3 COL_BOOTS    = hex_rgb(lk->boots);
    const hm_vec3 COL_SOLE     = hex_rgb(0x1c1410);
    const hm_vec3 COL_LEATHER  = hex_rgb(lk->leather);
    const hm_vec3 COL_CLOAK    = hex_rgb(lk->cloak);
    const hm_vec3 COL_METAL    = hex_rgb(lk->metal);
    const hm_vec3 COL_GRIP     = hex_rgb(lk->grip);
    const hm_vec3 COL_SKIN     = hex_rgb(lk->skin);
    const float broad_x        = lk->broad_x > 0.1f ? lk->broad_x : 1.0f;

    const char *mp = find_json_key(json, jend, "meshes");
    if (!mp || *mp != '[') { free(buf); return false; }
    const char *p = mp; int tris_loaded = 0;

    while (p < jend) {
        const char *ap = find_json_key(p, jend, "attributes");
        if (!ap || *ap != '{') break;
        const char *ao_end = ap; int d = 0;
        while (ao_end < jend) { if (*ao_end == '{') d++; else if (*ao_end == '}') { d--; ao_end++; if (d == 0) break; continue; } ao_end++; }
        int pos_acc = -1, jnt_acc = -1, wgt_acc = -1, idx_acc = -1;
        parse_int_val(find_json_key(ap, ao_end, "POSITION"),  ao_end, &pos_acc);
        parse_int_val(find_json_key(ap, ao_end, "JOINTS_0"),  ao_end, &jnt_acc);
        parse_int_val(find_json_key(ap, ao_end, "WEIGHTS_0"), ao_end, &wgt_acc);
        const char *prim_end = ao_end;
        while (prim_end < jend && *prim_end != '}') prim_end++;
        parse_int_val(find_json_key(ao_end, prim_end, "indices"), prim_end, &idx_acc);
        p = prim_end;
        if (pos_acc < 0 || pos_acc >= acc_count || idx_acc < 0 || idx_acc >= acc_count) continue;
        glb_accessor pa = accs[pos_acc], ia = accs[idx_acc];
        if (pa.buffer_view < 0 || pa.buffer_view >= view_count || ia.buffer_view < 0 || ia.buffer_view >= view_count) continue;

        const uint8_t *p_ptr = bin + views[pa.buffer_view].byte_offset + pa.byte_offset;
        int p_stride = views[pa.buffer_view].byte_stride ? views[pa.buffer_view].byte_stride : 12;
        const uint8_t *j_ptr = NULL, *w_ptr = NULL; int j_stride = 4, w_stride = 16, j_comp = 5121;
        if (jnt_acc >= 0 && jnt_acc < acc_count && accs[jnt_acc].buffer_view >= 0) {
            j_comp = accs[jnt_acc].comp_type;
            j_ptr = bin + views[accs[jnt_acc].buffer_view].byte_offset + accs[jnt_acc].byte_offset;
            j_stride = views[accs[jnt_acc].buffer_view].byte_stride ? views[accs[jnt_acc].buffer_view].byte_stride : (j_comp == 5123 ? 8 : 4);
        }
        if (wgt_acc >= 0 && wgt_acc < acc_count && accs[wgt_acc].buffer_view >= 0) {
            w_ptr = bin + views[accs[wgt_acc].buffer_view].byte_offset + accs[wgt_acc].byte_offset;
            w_stride = views[accs[wgt_acc].buffer_view].byte_stride ? views[accs[wgt_acc].buffer_view].byte_stride : 16;
        }
        const uint8_t *i_ptr = bin + views[ia.buffer_view].byte_offset + ia.byte_offset;
        int nv = pa.count, ni = ia.count;

        hm_vec3 *rest_p = (hm_vec3 *)malloc((size_t)nv * sizeof(hm_vec3));
        hm_vec3 *rest_n = (hm_vec3 *)calloc((size_t)nv, sizeof(hm_vec3));
        uint32_t *idx   = (uint32_t *)malloc((size_t)ni * sizeof(uint32_t));
        int *b0_arr     = (int *)malloc((size_t)nv * sizeof(int));
        int *b1_arr     = (int *)malloc((size_t)nv * sizeof(int));
        float *w0_arr   = (float *)malloc((size_t)nv * sizeof(float));
        float *w1_arr   = (float *)malloc((size_t)nv * sizeof(float));
        uint8_t *under  = (uint8_t *)malloc((size_t)nv);
        if (!rest_p || !rest_n || !idx || !b0_arr || !b1_arr || !w0_arr || !w1_arr || !under) {
            free(rest_p); free(rest_n); free(idx); free(b0_arr); free(b1_arr); free(w0_arr); free(w1_arr); free(under);
            continue;
        }
        for (int ii = 0; ii < ni; ii++) {
            if (ia.comp_type == 5123) { uint16_t v; memcpy(&v, i_ptr + (size_t)ii * 2, 2); idx[ii] = v; }
            else { memcpy(&idx[ii], i_ptr + (size_t)ii * 4, 4); }
        }
        for (int vi = 0; vi < nv; vi++) {
            float fp[3]; memcpy(fp, p_ptr + (size_t)vi * (size_t)p_stride, 12);
            rest_p[vi] = hm_v3(fp[0], fp[1], fp[2]);
            int b0 = HM_BONE_TORSO, b1 = HM_BONE_TORSO; float bw0 = 1.0f, bw1 = 0.0f;
            if (j_ptr && w_ptr) {
                float w4[4]; memcpy(w4, w_ptr + (size_t)vi * (size_t)w_stride, 16);
                int raw_j[4];
                if (j_comp == 5123) { uint16_t jj[4]; memcpy(jj, j_ptr + (size_t)vi * (size_t)j_stride, 8); for (int k = 0; k < 4; k++) raw_j[k] = map_glb_joint((int)jj[k]); }
                else { const uint8_t *jj = j_ptr + (size_t)vi * (size_t)j_stride; for (int k = 0; k < 4; k++) raw_j[k] = map_glb_joint((int)jj[k]); }
                float accum[12] = { 0 };
                for (int k = 0; k < 4; k++) if (raw_j[k] >= 0 && raw_j[k] < 12) accum[raw_j[k]] += w4[k];
                float best0 = -1.0f, best1 = -1.0f;
                for (int b = 0; b < 12; b++) {
                    if (accum[b] > best0) { best1 = best0; b1 = b0; best0 = accum[b]; b0 = b; }
                    else if (accum[b] > best1) { best1 = accum[b]; b1 = b; }
                }
                float sum = fmaxf(best0 + fmaxf(best1, 0.0f), 1e-4f);
                bw0 = fmaxf(best0, 0.0f) / sum; bw1 = fmaxf(best1, 0.0f) / sum;
            }
            b0_arr[vi] = b0; b1_arr[vi] = b1; w0_arr[vi] = bw0; w1_arr[vi] = bw1;
        }
        for (int ii = 0; ii + 2 < ni; ii += 3) {
            uint32_t i0 = idx[ii], i1 = idx[ii + 1], i2 = idx[ii + 2];
            if ((int)i0 < nv && (int)i1 < nv && (int)i2 < nv) {
                hm_vec3 fn = hm_v3_cross(hm_v3_sub(rest_p[i1], rest_p[i0]), hm_v3_sub(rest_p[i2], rest_p[i0]));
                rest_n[i0] = hm_v3_add(rest_n[i0], fn); rest_n[i1] = hm_v3_add(rest_n[i1], fn); rest_n[i2] = hm_v3_add(rest_n[i2], fn);
            }
        }
        int *weld = weld_points(rest_p, nv);
        weld_sums(rest_n, NULL, weld, nv);
        for (int vi = 0; vi < nv; vi++) rest_n[vi] = hm_v3_norm(rest_n[vi]);

        const float knee_y = 0.50f, hip_y = 0.94f, chest_y = 1.32f;
        const hm_vec3 head_c = hm_v3(0.0f, 1.62f, 0.01f);
        const float span = 0.22f, wrist_x = 0.72f, elbow_x = 0.45f, shoulder_x = 0.21f;

        for (int vi = 0; vi < nv; vi++) {
            hm_vec3 pt = rest_p[vi], nm = rest_n[vi]; float ax = fabsf(pt.x); int b = b0_arr[vi];
            if ((b == HM_BONE_FARM_L || b == HM_BONE_FARM_R) && ax > wrist_x - 0.045f) under[vi] = GARM_GLOVE;
            else if ((b == HM_BONE_CALF_L || b == HM_BONE_CALF_R) && pt.y < knee_y - 0.04f) under[vi] = GARM_BOOT;
            else if ((b == HM_BONE_THIGH_L || b == HM_BONE_THIGH_R || b == HM_BONE_CALF_L || b == HM_BONE_CALF_R) && pt.y < hip_y - 0.14f) under[vi] = GARM_TROUSERS;
            else if (b == HM_BONE_HEAD || pt.y > 1.54f) {
                /* (With a helmet, the head is drawn whole under what is made for it. Else, what is well forward is face whichever way it
                 * faces: the nostrils and between the lips had been given a hood of their own, in scraps across the mouth.) */
                bool is_face = (lk->has_helm && b == HM_BONE_HEAD) || ((nm.z > 0.22f || pt.z > head_c.z + 0.18f * span) && pt.z > head_c.z && pt.y < head_c.y + 0.62f * span && pt.y > head_c.y - 0.42f * span && ax < 0.34f * span);
                under[vi] = is_face ? GARM_BARE : lk->has_helm ? GARM_TUNIC : GARM_HOOD;
            } else under[vi] = GARM_TUNIC;
        }

        /* The face in its own colours, a point at a time (`hm_face_colours.h`), where the body is the one they were taken from. */
        const uint32_t *face = NULL; bool face_all = true;
        if (lk->has_helm) {
            if (nv == HM_FACE_HEAD_POINTS) { face = HM_FACE_HEAD; face_all = false; }
            else if (nv == HM_FACE_EYE_POINTS) face = HM_FACE_EYE;
            else if (nv == HM_FACE_BROW_POINTS) face = HM_FACE_BROW;
        }
        /* (Which of them is each point's: those of the body are of its points over so high alone. And its normals, smooth, as posed.) */
        int *face_of = face ? (int *)malloc((size_t)nv * sizeof(int)) : NULL;
        hm_vec3 *face_n = face ? (hm_vec3 *)calloc((size_t)nv, sizeof(hm_vec3)) : NULL;
        if (face_of && face_n) {
            int next = 0;
            for (int vi = 0; vi < nv; vi++) face_of[vi] = (face_all || rest_p[vi].y > HM_FACE_FROM) ? next++ : -1;
            for (int ii = 0; ii + 2 < ni; ii += 3) {
                uint32_t a = idx[ii], b = idx[ii + 1], c = idx[ii + 2];
                if ((int)a >= nv || (int)b >= nv || (int)c >= nv) continue;
                hm_vec3 pa = pose_human_rest_pt(rest_p[a], mode, broad_x), pb = pose_human_rest_pt(rest_p[b], mode, broad_x), pc = pose_human_rest_pt(rest_p[c], mode, broad_x);
                hm_vec3 fn = hm_v3_cross(hm_v3_sub(pb, pa), hm_v3_sub(pc, pa));
                face_n[a] = hm_v3_add(face_n[a], fn); face_n[b] = hm_v3_add(face_n[b], fn); face_n[c] = hm_v3_add(face_n[c], fn);
            }
            weld_sums(face_n, NULL, weld, nv);
        }

        /* Bare skin ONLY on the face */
        for (int ii = 0; ii + 2 < ni; ii += 3) {
            uint32_t tri[3] = { idx[ii], idx[ii + 1], idx[ii + 2] };
            if ((int)tri[0] >= nv || (int)tri[1] >= nv || (int)tri[2] >= nv) continue;
            if (under[tri[0]] == GARM_BARE || under[tri[1]] == GARM_BARE || under[tri[2]] == GARM_BARE) {
                hm_vec3 tp[3];
                for (int k = 0; k < 3; k++) tp[k] = pose_human_rest_pt(rest_p[tri[k]], mode, broad_x);
                hm_vec3 fn = hm_v3_norm(hm_v3_cross(hm_v3_sub(tp[1], tp[0]), hm_v3_sub(tp[2], tp[0])));
                for (int k = 0; k < 3; k++) {
                    uint32_t v = tri[k];
                    hm_vec3 c = m_mottle(COL_SKIN, rest_p[v], 0.04f);
                    if (face_of && face_n && face_of[v] >= 0) { c = hex_rgb(face[face_of[v]]); fn = hm_v3_norm(face_n[v]); }
                    sm_push(out, (hm_skin_vert){ tp[k].x, tp[k].y, tp[k].z, fn.x, fn.y, fn.z, c.x, c.y, c.z, 0.0f,
                                                 (float)b0_arr[v], (float)b1_arr[v], w0_arr[v], w1_arr[v] });
                }
                tris_loaded++;
            }
        }
        free(face_of); free(face_n);

        if (lk->has_helm && nv == HM_FACE_HEAD_POINTS) {
            hm_vec3 *about = (hm_vec3 *)malloc((size_t)nv * sizeof(hm_vec3)); int na = 0;
            if (about) { for (int vi = 0; vi < nv; vi++) if (b0_arr[vi] == HM_BONE_HEAD) about[na++] = rest_p[vi]; }
            /* (The joints of the head and of the neck, as the body has them.) */
            if (about) add_helm(out, about, na, hm_v3(0.0f, 1.5998f, -0.0174f), 1.5205f + 0.02f, COL_CLOAK, COL_LEATHER, mode, broad_x);
            free(about);
        }

        /* Lifted & Laplacian-smoothed garment shells (`outfit.ts`) OR Yeti Shaggy Fur Coat (`furCoat` in `slopeFoes.ts`) */
        static const float THICK[8]   = { 0.0f, 0.008f, 0.020f, 0.014f, 0.028f, 0.050f, 0.036f, 0.062f };
        static const int   SMOOTHS[8] = { 0, 1, 3, 4, 6, 3, 3, 8 };
        hm_vec3 *lifted = (hm_vec3 *)malloc((size_t)nv * sizeof(hm_vec3));
        hm_vec3 *acc    = (hm_vec3 *)malloc((size_t)nv * sizeof(hm_vec3));
        int     *cnt    = (int *)malloc((size_t)nv * sizeof(int));
        uint8_t *in_g   = (uint8_t *)malloc((size_t)nv);
        hm_vec3 *snrm   = (hm_vec3 *)malloc((size_t)nv * sizeof(hm_vec3));

        if (lifted && acc && cnt && in_g && snrm) {
            if (lk->is_yeti_fur) {
                const hm_vec3 WHITE = hex_rgb(0xe9eef2);
                for (int vi = 0; vi < nv; vi++) {
                    hm_vec3 pt = rest_p[vi]; int b = b0_arr[vi];
                    bool is_face = (under[vi] == GARM_BARE);
                    in_g[vi] = is_face ? 0 : 1;
                    float d = 0.040f;
                    if (b == HM_BONE_FARM_L || b == HM_BONE_FARM_R) d = (fabsf(pt.x) > wrist_x - 0.04f) ? 0.012f : 0.055f;
                    else if ((b == HM_BONE_CALF_L || b == HM_BONE_CALF_R) && pt.y < 0.14f) d = 0.020f;
                    else if (b == HM_BONE_CALF_L || b == HM_BONE_CALF_R) d = 0.055f;
                    else if (pt.y > chest_y - 0.05f && (b == HM_BONE_TORSO || b == HM_BONE_UARM_L || b == HM_BONE_UARM_R)) {
                        d += 0.038f * hm_clampf((pt.y - (chest_y - 0.05f)) / 0.20f, 0.0f, 1.0f) * (pt.z < 0.0f ? 1.3f : 0.85f);
                    }
                    lifted[vi] = hm_v3_add(pt, hm_v3_scale(rest_n[vi], d));
                }
                for (int pass = 0; pass < 3; pass++) {
                    memset(acc, 0, (size_t)nv * sizeof(hm_vec3));
                    memset(cnt, 0, (size_t)nv * sizeof(int));
                    for (int ii = 0; ii + 2 < ni; ii += 3) {
                        uint32_t t0 = idx[ii], t1 = idx[ii + 1], t2 = idx[ii + 2];
                        if ((int)t0 >= nv || (int)t1 >= nv || (int)t2 >= nv || !(in_g[t0] && in_g[t1] && in_g[t2])) continue;
                        acc[t0] = hm_v3_add(acc[t0], hm_v3_add(lifted[t1], lifted[t2])); cnt[t0] += 2;
                        acc[t1] = hm_v3_add(acc[t1], hm_v3_add(lifted[t0], lifted[t2])); cnt[t1] += 2;
                        acc[t2] = hm_v3_add(acc[t2], hm_v3_add(lifted[t0], lifted[t1])); cnt[t2] += 2;
                    }
                    weld_sums(acc, cnt, weld, nv);
                    for (int vi = 0; vi < nv; vi++) {
                        if (in_g[vi] && cnt[vi] >= 6) lifted[vi] = v3_lerp(lifted[vi], hm_v3_scale(acc[vi], 1.0f / (float)cnt[vi]), 0.50f);
                    }
                }
                float *shag_arr = (float *)calloc((size_t)nv, sizeof(float));
                for (int vi = 0; vi < nv; vi++) {
                    if (!in_g[vi]) continue;
                    hm_vec3 p = rest_p[vi];
                    float tuft = 0.5f + 0.5f * m_hash3(hm_v3_scale(p, 22.0f));
                    float h = m_hash3(hm_v3(p.x * 41.3f + 7.0f, p.y * 53.7f, p.z * 37.1f));
                    float spike = (h > 0.78f) ? ((h - 0.78f) / 0.22f) : 0.0f;
                    float thin = (fabsf(p.x) > wrist_x - 0.05f || p.y < 0.14f) ? 0.35f : 1.0f;
                    float out_d = thin * (0.012f + 0.030f * tuft + 0.072f * spike);
                    if (shag_arr) shag_arr[vi] = out_d;
                    hm_vec3 sh_p = hm_v3_add(lifted[vi], hm_v3_scale(rest_n[vi], out_d));
                    sh_p.y -= 0.60f * fmaxf(0.0f, out_d - 0.03f);
                    acc[vi] = pose_human_rest_pt(sh_p, mode, broad_x);
                }
                memset(snrm, 0, (size_t)nv * sizeof(hm_vec3));
                for (int ii = 0; ii + 2 < ni; ii += 3) {
                    uint32_t t0 = idx[ii], t1 = idx[ii + 1], t2 = idx[ii + 2];
                    if ((int)t0 >= nv || (int)t1 >= nv || (int)t2 >= nv || !(in_g[t0] || in_g[t1] || in_g[t2])) continue;
                    hm_vec3 p0 = in_g[t0] ? acc[t0] : pose_human_rest_pt(lifted[t0], mode, broad_x);
                    hm_vec3 p1 = in_g[t1] ? acc[t1] : pose_human_rest_pt(lifted[t1], mode, broad_x);
                    hm_vec3 p2 = in_g[t2] ? acc[t2] : pose_human_rest_pt(lifted[t2], mode, broad_x);
                    hm_vec3 fn = hm_v3_cross(hm_v3_sub(p1, p0), hm_v3_sub(p2, p0));
                    snrm[t0] = hm_v3_add(snrm[t0], fn); snrm[t1] = hm_v3_add(snrm[t1], fn); snrm[t2] = hm_v3_add(snrm[t2], fn);
                }
                weld_sums(snrm, NULL, weld, nv);
                for (int ii = 0; ii + 2 < ni; ii += 3) {
                    uint32_t tri[3] = { idx[ii], idx[ii + 1], idx[ii + 2] };
                    if ((int)tri[0] >= nv || (int)tri[1] >= nv || (int)tri[2] >= nv || !(in_g[tri[0]] || in_g[tri[1]] || in_g[tri[2]])) continue;
                    for (int k = 0; k < 3; k++) {
                        uint32_t v = tri[k];
                        hm_vec3 pv = in_g[v] ? acc[v] : pose_human_rest_pt(lifted[v], mode, broad_x);
                        hm_vec3 nv3 = hm_v3_norm(snrm[v]);
                        float out_d = shag_arr ? shag_arr[v] : 0.02f;
                        float under_s = fmaxf(0.0f, -rest_n[v].y);
                        float m = hm_clampf(0.74f + 0.14f * (m_hash3(hm_v3_scale(rest_p[v], 6.0f)) - 0.5f)
                                            + 3.0f * fmaxf(0.0f, out_d - 0.02f) - 0.18f * under_s, 0.45f, 1.04f);
                        hm_vec3 c = hm_v3(WHITE.x * m * 0.98f, WHITE.y * m, WHITE.z * m * 1.03f);
                        sm_push(out, (hm_skin_vert){ pv.x, pv.y, pv.z, nv3.x, nv3.y, nv3.z, c.x, c.y, c.z, 0.0f,
                                                     (float)b0_arr[v], (float)b1_arr[v], w0_arr[v], w1_arr[v] });
                    }
                    tris_loaded++;
                }
                free(shag_arr);
            } else {
                /* What the mantle lies over, a little in from its hem: the tunic is drawn close to the body there, and not at all where the
                 * mantle hides all of it. (An arm raised, it came through the mantle's folds at the shoulder in patches of green.) */
                #define UNDER_MANTLE(p, b, in) ((p).y > chest_y + ((p).z > 0.0f ? 0.08f : -0.05f) + (in) && (p).y < 1.56f - (in) && ((b) == HM_BONE_TORSO \
                    || (((b) == HM_BONE_UARM_L || (b) == HM_BONE_UARM_R) && fabsf((p).x) < shoulder_x + 0.14f - (in))))
                for (int gk = GARM_GLOVE; gk <= GARM_MANTLE; gk++) {
                    memset(in_g, 0, (size_t)nv);
                    for (int vi = 0; vi < nv; vi++) {
                        hm_vec3 pt = rest_p[vi]; float ax = fabsf(pt.x); int b = b0_arr[vi];
                        bool covers = false;
                        if (gk == GARM_BRACER) covers = (b == HM_BONE_FARM_L || b == HM_BONE_FARM_R) && ax > elbow_x + 0.04f && ax < wrist_x - 0.02f;
                        else if (gk == GARM_MANTLE) {
                            float hem = chest_y + (pt.z > 0.0f ? 0.08f : -0.05f);
                            covers = (pt.y > hem && pt.y < 1.56f) && (b == HM_BONE_TORSO || ((b == HM_BONE_UARM_L || b == HM_BONE_UARM_R) && ax < shoulder_x + 0.14f));
                        } else covers = (under[vi] == (uint8_t)gk);
                        in_g[vi] = covers ? 1 : 0;
                        float th = THICK[gk];
                        if (gk == GARM_BOOT && pt.y > knee_y - 0.15f) th += 0.010f;
                        if (gk == GARM_TUNIC && UNDER_MANTLE(pt, b, 0.0f)) th *= 0.3f;
                        if (gk == GARM_TUNIC && pt.y < hip_y) th += fminf(0.055f, (hip_y - pt.y) * 0.24f);
                        if (gk == GARM_MANTLE) th += fmaxf(0.0f, chest_y + 0.12f - pt.y) * 0.24f;
                        /* (Under a cowl, close about the foot of the neck, that its edge is hidden there.) */
                        if (gk == GARM_MANTLE && lk->has_helm) th *= 1.0f - 0.6f * hm_clampf((0.2f - hypotf(pt.x, pt.z)) / 0.08f, 0.0f, 1.0f) * hm_clampf((pt.y - 1.4405f) / 0.06f, 0.0f, 1.0f);
                        if (gk == GARM_HOOD) {
                            hm_vec3 peak = hm_v3(head_c.x, head_c.y + 0.20f, head_c.z - 0.10f);
                            float dp = hm_v3_len(hm_v3_sub(pt, peak));
                            th += fmaxf(0.0f, head_c.z - pt.z) * 0.16f + 0.075f * expf(-(dp / 0.085f) * (dp / 0.085f))
                                - 0.025f * hm_clampf((pt.z - head_c.z) / 0.08f, 0.0f, 1.0f);
                        }
                        lifted[vi] = hm_v3_add(pt, hm_v3_scale(rest_n[vi], th));
                    }
                    for (int pass = 0; pass < SMOOTHS[gk]; pass++) {
                        memset(acc, 0, (size_t)nv * sizeof(hm_vec3));
                        memset(cnt, 0, (size_t)nv * sizeof(int));
                        for (int ii = 0; ii + 2 < ni; ii += 3) {
                            uint32_t t0 = idx[ii], t1 = idx[ii + 1], t2 = idx[ii + 2];
                            if ((int)t0 >= nv || (int)t1 >= nv || (int)t2 >= nv || !(in_g[t0] && in_g[t1] && in_g[t2])) continue;
                            acc[t0] = hm_v3_add(acc[t0], hm_v3_add(lifted[t1], lifted[t2])); cnt[t0] += 2;
                            acc[t1] = hm_v3_add(acc[t1], hm_v3_add(lifted[t0], lifted[t2])); cnt[t1] += 2;
                            acc[t2] = hm_v3_add(acc[t2], hm_v3_add(lifted[t0], lifted[t1])); cnt[t2] += 2;
                        }
                        weld_sums(acc, cnt, weld, nv);
                        for (int vi = 0; vi < nv; vi++) {
                            if (in_g[vi] && cnt[vi] >= 6) lifted[vi] = v3_lerp(lifted[vi], hm_v3_scale(acc[vi], 1.0f / (float)cnt[vi]), 0.45f);
                        }
                    }
                    memset(snrm, 0, (size_t)nv * sizeof(hm_vec3));
                    for (int vi = 0; vi < nv; vi++) if (in_g[vi]) acc[vi] = pose_human_rest_pt(lifted[vi], mode, broad_x);
                    for (int ii = 0; ii + 2 < ni; ii += 3) {
                        uint32_t t0 = idx[ii], t1 = idx[ii + 1], t2 = idx[ii + 2];
                        if ((int)t0 >= nv || (int)t1 >= nv || (int)t2 >= nv || !(in_g[t0] || in_g[t1] || in_g[t2])) continue;
                        hm_vec3 p0 = in_g[t0] ? acc[t0] : pose_human_rest_pt(lifted[t0], mode, broad_x);
                        hm_vec3 p1 = in_g[t1] ? acc[t1] : pose_human_rest_pt(lifted[t1], mode, broad_x);
                        hm_vec3 p2 = in_g[t2] ? acc[t2] : pose_human_rest_pt(lifted[t2], mode, broad_x);
                        hm_vec3 fn = hm_v3_cross(hm_v3_sub(p1, p0), hm_v3_sub(p2, p0));
                        snrm[t0] = hm_v3_add(snrm[t0], fn); snrm[t1] = hm_v3_add(snrm[t1], fn); snrm[t2] = hm_v3_add(snrm[t2], fn);
                    }
                    weld_sums(snrm, NULL, weld, nv);
                    hm_vec3 gcol = (gk == GARM_GLOVE || gk == GARM_BRACER) ? COL_LEATHER
                                 : (gk == GARM_BOOT) ? COL_BOOTS : (gk == GARM_TROUSERS) ? COL_TROUSERS
                                 : (gk == GARM_TUNIC) ? COL_TUNIC : COL_CLOAK;
                    for (int ii = 0; ii + 2 < ni; ii += 3) {
                        uint32_t tri[3] = { idx[ii], idx[ii + 1], idx[ii + 2] };
                        if ((int)tri[0] >= nv || (int)tri[1] >= nv || (int)tri[2] >= nv || !(in_g[tri[0]] || in_g[tri[1]] || in_g[tri[2]])) continue;
                        if (gk == GARM_TUNIC && UNDER_MANTLE(rest_p[tri[0]], b0_arr[tri[0]], 0.02f) && UNDER_MANTLE(rest_p[tri[1]], b0_arr[tri[1]], 0.02f)
                            && UNDER_MANTLE(rest_p[tri[2]], b0_arr[tri[2]], 0.02f)) continue;
                        for (int k = 0; k < 3; k++) {
                            uint32_t v = tri[k];
                            hm_vec3 pv = in_g[v] ? acc[v] : pose_human_rest_pt(lifted[v], mode, broad_x);
                            hm_vec3 nv3 = hm_v3_norm(snrm[v]);
                            hm_vec3 c = m_mottle(gcol, rest_p[v], 0.07f);
                            if (gk == GARM_TUNIC && (b0_arr[v] == HM_BONE_TORSO || b0_arr[v] == HM_BONE_PELVIS) && fmodf((rest_p[v].y + 10.0f) / 0.07f, 1.0f) < 0.18f) c = hm_v3_scale(c, 0.78f);
                            if (gk == GARM_BOOT && rest_p[v].y < 0.035f) c = COL_SOLE;
                            sm_push(out, (hm_skin_vert){ pv.x, pv.y, pv.z, nv3.x, nv3.y, nv3.z, c.x, c.y, c.z, 0.0f,
                                                         (float)b0_arr[v], (float)b1_arr[v], w0_arr[v], w1_arr[v] });
                        }
                        tris_loaded++;
                    }
                }
            }
        }
        free(lifted); free(acc); free(cnt); free(in_g); free(snrm);
        free(rest_p); free(rest_n); free(idx); free(b0_arr); free(b1_arr); free(w0_arr); free(w1_arr); free(under); free(weld);
    }

    if (tris_loaded > 500 && lk->eye_emissive > 0.01f) {
        hm_vec3 ec = hex_rgb(lk->eye);
        for (int s = -1; s <= 1; s += 2) {
            hm_vec3 ep = pose_human_rest_pt(hm_v3((float)s * 0.034f, 1.665f, 0.102f), mode, broad_x);
            add_skin_ellipsoid(out, ep, hm_v3(0.014f, 0.010f, 0.012f), 5, 6, ec.x, ec.y, ec.z, lk->eye_emissive, (float)HM_BONE_HEAD);
        }
    }

    if (tris_loaded > 500 && lk->has_accessories) {
        const float belt_y = 1.01f;
        for (int s = 0; s < 24; s++) {
            float a0 = (float)s * 6.2831853f / 24.0f, a1 = (float)(s + 1) * 6.2831853f / 24.0f;
            hm_vec3 p0 = pose_human_rest_pt(hm_v3(sinf(a0) * 0.21f, belt_y - 0.025f, cosf(a0) * 0.155f), mode, broad_x);
            hm_vec3 p1 = pose_human_rest_pt(hm_v3(sinf(a1) * 0.21f, belt_y - 0.025f, cosf(a1) * 0.155f), mode, broad_x);
            hm_vec3 p2 = pose_human_rest_pt(hm_v3(sinf(a1) * 0.21f, belt_y + 0.025f, cosf(a1) * 0.155f), mode, broad_x);
            hm_vec3 p3 = pose_human_rest_pt(hm_v3(sinf(a0) * 0.21f, belt_y + 0.025f, cosf(a0) * 0.155f), mode, broad_x);
            add_skin_quad(out, p0, p1, p2, p3, COL_LEATHER, 0.0f, (float)HM_BONE_PELVIS, (float)HM_BONE_PELVIS, 1, 0);
        }
        add_skin_box_rot(out, pose_human_rest_pt(hm_v3(0.0f, belt_y, 0.165f), mode, broad_x), hm_v3(0.055f, 0.055f, 0.018f), 0, 0, 0, COL_METAL, 0, (float)HM_BONE_PELVIS, (float)HM_BONE_PELVIS, 1, 0);
        add_skin_box_rot(out, pose_human_rest_pt(hm_v3(-0.22f, belt_y - 0.07f, 0.03f), mode, broad_x), hm_v3(0.06f, 0.13f, 0.11f), 0, 0, 0, COL_LEATHER, 0, (float)HM_BONE_PELVIS, (float)HM_BONE_PELVIS, 1, 0);

        const int cols = 8, rows = 9;
        hm_vec3 cpts[10][9];
        for (int r = 0; r <= rows; r++) {
            float v = (float)r / (float)rows, y = 1.44f - v * 0.62f, half_w = 0.21f + 0.075f * v;
            for (int c = 0; c <= cols; c++) {
                float u = (float)c / (float)cols, x = (u * 2.0f - 1.0f) * half_w;
                float z = -0.17f - 0.075f * v - 0.035f * fabsf(u * 2.0f - 1.0f) * (1.0f - v);
                cpts[r][c] = pose_human_rest_pt(hm_v3(x, y, z), mode, broad_x);
            }
        }
        for (int r = 0; r < rows; r++) {
            float v = ((float)r + 0.5f) / (float)rows, wt = 1.0f - v * 0.6f, wp = v * 0.6f;
            for (int c = 0; c < cols; c++) {
                hm_vec3 col = m_mottle(COL_CLOAK, cpts[r][c], 0.06f);
                add_skin_quad(out, cpts[r][c], cpts[r + 1][c], cpts[r + 1][c + 1], cpts[r][c + 1], col, 0, (float)HM_BONE_TORSO, (float)HM_BONE_PELVIS, wt, wp);
                add_skin_quad(out, cpts[r][c], cpts[r][c + 1], cpts[r + 1][c + 1], cpts[r + 1][c], hm_v3_scale(col, 0.85f), 0, (float)HM_BONE_TORSO, (float)HM_BONE_PELVIS, wt, wp);
            }
        }
        if (lk->has_sword_back) {
            hm_vec3 sw_hi = pose_human_rest_pt(hm_v3(-0.14f, 1.54f, -0.22f), mode, broad_x);
            hm_vec3 sw_lo = pose_human_rest_pt(hm_v3( 0.16f, 0.90f, -0.26f), mode, broad_x);
            hm_vec3 sw_d = hm_v3_norm(hm_v3_sub(sw_lo, sw_hi));
            hm_vec3 hilt_top = hm_v3_sub(sw_hi, hm_v3_scale(sw_d, 0.24f));
            loft_ring scab[3] = {
                { sw_hi, 0.036f, 0.018f, COL_BOOTS.x, COL_BOOTS.y, COL_BOOTS.z },
                { v3_lerp(sw_hi, sw_lo, 0.5f), 0.034f, 0.016f, COL_BOOTS.x, COL_BOOTS.y, COL_BOOTS.z },
                { sw_lo, 0.028f, 0.014f, COL_METAL.x, COL_METAL.y, COL_METAL.z }
            };
            add_skin_loft(out, scab, 3, 6, true, (float)HM_BONE_TORSO, (float)HM_BONE_TORSO);
            loft_ring grip[2] = { { sw_hi, 0.018f, 0.018f, COL_GRIP.x, COL_GRIP.y, COL_GRIP.z }, { hilt_top, 0.016f, 0.016f, COL_GRIP.x, COL_GRIP.y, COL_GRIP.z } };
            add_skin_loft(out, grip, 2, 6, true, (float)HM_BONE_TORSO, (float)HM_BONE_TORSO);
            add_skin_box_rot(out, hm_v3_sub(sw_hi, hm_v3_scale(sw_d, 0.02f)), hm_v3(0.26f, 0.028f, 0.028f), 0, 0, -0.45f, COL_METAL, 0, (float)HM_BONE_TORSO, (float)HM_BONE_TORSO, 1, 0);
            add_skin_ellipsoid(out, hilt_top, hm_v3(0.032f, 0.032f, 0.032f), 6, 8, COL_METAL.x, COL_METAL.y, COL_METAL.z, 0, (float)HM_BONE_TORSO);
            hm_vec3 b_hi = pose_human_rest_pt(hm_v3(-0.14f, 1.46f, 0.16f), mode, broad_x), b_lo = pose_human_rest_pt(hm_v3(0.17f, 1.03f, 0.15f), mode, broad_x);
            loft_ring baldric[3] = { { b_hi, 0.028f, 0.012f, COL_LEATHER.x, COL_LEATHER.y, COL_LEATHER.z }, { v3_lerp(b_hi, b_lo, 0.5f), 0.028f, 0.012f, COL_LEATHER.x, COL_LEATHER.y, COL_LEATHER.z }, { b_lo, 0.028f, 0.012f, COL_LEATHER.x, COL_LEATHER.y, COL_LEATHER.z } };
            add_skin_loft(out, baldric, 3, 6, true, (float)HM_BONE_TORSO, (float)HM_BONE_TORSO);
        }
    }

    free(buf);
    return tris_loaded > 500;
}

static bool load_glb_human_skinned(hm_skin_mesh *out, const char *glb_path, glb_pose_mode mode) {
    static const glb_look RANGER = {
        0x41613a, 0x55504a, 0x3a261a, 0x6a4428, 0x7a3023, 0xbab4a8, 0x2e1d12, 0xd8a88a, 0,
        0.0f, 1.0f, false, true, true, true
    };
    return load_glb_human_look(out, glb_path, mode, &RANGER);
}

/* ---------------- Sculpted Organic Bay Horse (`horseSculpt.ts` + `horseBody.ts` + Medieval Tack) ---------------- */

typedef struct {
    hm_vec3 c, side, along, depth, r;
    float blend, reach, rmax;
    int bone0, bone1;
} horse_mass;

static inline float hm_smin(float a, float b, float k) {
    if (k <= 0.0f) return fminf(a, b);
    float h = fmaxf(k - fabsf(a - b), 0.0f) / k;
    return fminf(a, b) - h * h * k * 0.25f;
}

static void add_hmass(horse_mass *arr, int *n, int cap, hm_vec3 c, hm_vec3 along, hm_vec3 r, float blend, int b0, int b1) {
    if (*n >= cap) return;
    along = hm_v3_norm(along);
    hm_vec3 side = hm_v3_sub(hm_v3(1, 0, 0), hm_v3_scale(along, along.x));
    if (hm_v3_dot(side, side) < 1e-4f) side = hm_v3_sub(hm_v3(0, 0, 1), hm_v3_scale(along, along.z));
    side = hm_v3_norm(side);
    hm_vec3 depth = hm_v3_norm(hm_v3_cross(along, side));
    float rmax = fmaxf(r.x, fmaxf(r.y, r.z));
    arr[(*n)++] = (horse_mass){ c, side, along, depth, r, blend, rmax + blend + 0.25f, rmax, b0, b1 };
}

static float horse_sdf_eval(const horse_mass *ms, int nm, hm_vec3 p, int *out_bone) {
    float d = 1e9f, best_single = 1e9f;
    int best_b = HM_BONE_H_BARREL;
    for (int i = 0; i < nm; i++) {
        const horse_mass *m = &ms[i];
        hm_vec3 v = hm_v3_sub(p, m->c);
        float far = hm_v3_len(v);
        if (far > m->reach) {
            float e = far - m->rmax;
            if (e < d) d = e;
            continue;
        }
        float ax = hm_v3_dot(v, m->side)  / m->r.x;
        float ay = hm_v3_dot(v, m->along) / m->r.y;
        float az = hm_v3_dot(v, m->depth) / m->r.z;
        float k0 = sqrtf(ax * ax + ay * ay + az * az);
        float bx = ax / m->r.x, by = ay / m->r.y, bz = az / m->r.z;
        float k1 = sqrtf(bx * bx + by * by + bz * bz);
        float dm = (k1 > 1e-7f) ? (k0 * (k0 - 1.0f)) / k1 : -m->rmax;
        if (dm < best_single) { best_single = dm; best_b = m->bone0; }
        d = hm_smin(d, dm, m->blend);
    }
    if (out_bone) *out_bone = best_b;
    return d;
}

static hm_vec3 horse_sdf_normal(const horse_mass *ms, int nm, hm_vec3 p) {
    const float e = 0.005f;
    float gx = horse_sdf_eval(ms, nm, hm_v3(p.x + e, p.y, p.z), NULL) - horse_sdf_eval(ms, nm, hm_v3(p.x - e, p.y, p.z), NULL);
    float gy = horse_sdf_eval(ms, nm, hm_v3(p.x, p.y + e, p.z), NULL) - horse_sdf_eval(ms, nm, hm_v3(p.x, p.y - e, p.z), NULL);
    float gz = horse_sdf_eval(ms, nm, hm_v3(p.x, p.y, p.z + e), NULL) - horse_sdf_eval(ms, nm, hm_v3(p.x, p.y, p.z - e), NULL);
    return hm_v3_norm(hm_v3(gx, gy, gz));
}

static hm_vec3 horse_sdf_surface(const horse_mass *ms, int nm, hm_vec3 from, hm_vec3 dir, hm_vec3 *out_n) {
    dir = hm_v3_norm(dir);
    float lo = 0.0f, hi = 0.02f;
    while (hi < 1.2f && horse_sdf_eval(ms, nm, hm_v3_add(from, hm_v3_scale(dir, hi)), NULL) < 0.0f) { lo = hi; hi += 0.02f; }
    for (int i = 0; i < 16; i++) {
        float mid = 0.5f * (lo + hi);
        if (horse_sdf_eval(ms, nm, hm_v3_add(from, hm_v3_scale(dir, mid)), NULL) < 0.0f) lo = mid; else hi = mid;
    }
    hm_vec3 at = hm_v3_add(from, hm_v3_scale(dir, 0.5f * (lo + hi)));
    if (out_n) *out_n = horse_sdf_normal(ms, nm, at);
    return at;
}

/* ---------------- Public Skinned Character, Mount & Exact 7-Tier Weapon Builders ---------------- */

void hm_models_build_skier(hm_skin_mesh *out, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    const float bind0[1] = { -0.04f };
    add_twintip_ski_skin(out, -0.17f, 1.68f, 0.082f, 0.88f, 0.020f, 0xc0322b, bind0, 1, (float)HM_BONE_SKI_R);
    add_twintip_ski_skin(out,  0.17f, 1.68f, 0.082f, 0.88f, 0.020f, 0xc0322b, bind0, 1, (float)HM_BONE_SKI_L);

    if (!load_glb_human_skinned(out, glb_path, GLB_POSE_SKIER)) {
        hm_vec3 tun = hex_rgb(0x41613a), clk = hex_rgb(0x7a3023);
        add_skin_ellipsoid(out, hm_v3(0, 1.12f, 0.05f), hm_v3(0.24f, 0.36f, 0.18f), 10, 14, tun.x, tun.y, tun.z, 0, (float)HM_BONE_TORSO);
        add_skin_ellipsoid(out, hm_v3(0, 1.62f, 0.12f), hm_v3(0.14f, 0.16f, 0.16f), 10, 14, clk.x, clk.y, clk.z, 0, (float)HM_BONE_HEAD);
    }
}

void hm_models_build_poles(hm_skin_mesh *out) {
    memset(out, 0, sizeof(*out));
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s * 0.44f;
        float b = (s > 0) ? (float)HM_BONE_FARM_L : (float)HM_BONE_FARM_R;
        loft_ring pr[2] = {
            { hm_v3(sx, 0.86f, 0.36f), 0.013f, 0.013f, 0.18f, 0.20f, 0.24f },
            { hm_v3(sx * 1.18f, 0.34f, -0.78f), 0.007f, 0.007f, 0.18f, 0.20f, 0.24f }
        };
        add_skin_loft(out, pr, 2, 6, true, b, b);
        add_skin_ellipsoid(out, hm_v3(sx * 1.15f, 0.40f, -0.68f), hm_v3(0.045f, 0.045f, 0.014f), 5, 8, 0.12f, 0.12f, 0.14f, 0.0f, b);
    }
}

void hm_models_build_walker(hm_skin_mesh *out, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    if (!load_glb_human_skinned(out, glb_path, GLB_POSE_WALKER)) {
        hm_vec3 tun = hex_rgb(0x41613a), clk = hex_rgb(0x7a3023);
        add_skin_ellipsoid(out, hm_v3(0, 1.12f, 0.0f), hm_v3(0.24f, 0.38f, 0.17f), 10, 14, tun.x, tun.y, tun.z, 0, (float)HM_BONE_TORSO);
        add_skin_ellipsoid(out, hm_v3(0, 1.66f, 0.02f), hm_v3(0.14f, 0.16f, 0.15f), 10, 14, clk.x, clk.y, clk.z, 0, (float)HM_BONE_HEAD);
    }
    hm_vec3 steel = hex_rgb(0xb8bcc4), grip = hex_rgb(0x24190f);
    loft_ring sw[4] = {
        { hm_v3(-0.30f, 0.82f, 0.06f), 0.018f, 0.018f, grip.x, grip.y, grip.z },
        { hm_v3(-0.30f, 0.84f, 0.22f), 0.135f, 0.016f, steel.x, steel.y, steel.z },
        { hm_v3(-0.30f, 0.96f, 0.88f), 0.032f, 0.010f, steel.x, steel.y, steel.z },
        { hm_v3(-0.30f, 1.02f, 1.24f), 0.006f, 0.006f, steel.x, steel.y, steel.z }
    };
    add_skin_loft(out, sw, 4, 6, true, (float)HM_BONE_FARM_R, (float)HM_BONE_FARM_R);
}

void hm_models_build_horse(hm_skin_mesh *out, const char *glb_path, bool with_rider) {
    memset(out, 0, sizeof(*out));
    const hm_vec3 BAY     = hex_rgb(0x743e1f);
    const hm_vec3 DARK    = hex_rgb(0x28211d);
    const hm_vec3 MUZZLE  = hex_rgb(0x362821);
    const hm_vec3 HOOF    = hex_rgb(0x352f2b);
    const hm_vec3 STAR    = hex_rgb(0xe9e4dc);
    const hm_vec3 CLOTH   = hex_rgb(0x2d3c5a);
    const hm_vec3 BORDER  = hex_rgb(0xc8a64a);
    const hm_vec3 LEATHER = hex_rgb(0x4e2f1a);
    const hm_vec3 STEEL   = hex_rgb(0xa8a298);

    /* 1. Exact Twin-Tip Horse Pair Skis (`horse.ts`: length=2.88m, ahead=1.49m, width=0.11m) */
    const float hbinds[2] = { -0.55f, 0.68f };
    add_twintip_ski_skin(out, -0.17f, 2.88f, 0.115f, 1.49f, 0.028f, 0xc0322b, hbinds, 2, (float)HM_BONE_H_SKI_R);
    add_twintip_ski_skin(out,  0.17f, 2.88f, 0.115f, 1.49f, 0.028f, 0xc0322b, hbinds, 2, (float)HM_BONE_H_SKI_L);

    /* 2. Exact Sculpted Organic Horse Solid (`horseMasses` + Surface Nets at 0.030 m) */
    horse_mass ms[96];
    int nm = 0;
    add_hmass(ms, &nm, 96, hm_v3(0, 1.19f,  0.02f), hm_v3(0, 0, 1),    hm_v3(0.275f, 0.57f, 0.33f), 0.00f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    add_hmass(ms, &nm, 96, hm_v3(0, 1.26f,  0.37f), hm_v3(0, 0, 1),    hm_v3(0.250f, 0.33f, 0.33f), 0.08f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    add_hmass(ms, &nm, 96, hm_v3(0, 1.15f,  0.56f), hm_v3(0, 0, 1),    hm_v3(0.195f, 0.18f, 0.18f), 0.08f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    add_hmass(ms, &nm, 96, hm_v3(0, 1.47f,  0.36f), hm_v3(0, 0.3f, 1), hm_v3(0.090f, 0.24f, 0.12f), 0.08f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    add_hmass(ms, &nm, 96, hm_v3(0, 1.42f, -0.22f), hm_v3(0, 0, 1),    hm_v3(0.200f, 0.30f, 0.13f), 0.08f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    add_hmass(ms, &nm, 96, hm_v3(0, 1.34f, -0.55f), hm_v3(0, 0, 1),    hm_v3(0.245f, 0.27f, 0.22f), 0.08f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    for (int s = -1; s <= 1; s += 2) {
        add_hmass(ms, &nm, 96, hm_v3(0.10f * s, 1.24f, -0.68f), hm_v3(0, -0.3f, 1), hm_v3(0.12f, 0.13f, 0.19f), 0.06f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
    }
    const hm_vec3 nkeys[5] = { {0,1.30f,0.52f}, {0,1.45f,0.70f}, {0,1.61f,0.85f}, {0,1.78f,0.97f}, {0,1.93f,1.06f} };
    const hm_vec3 nrads[5] = { {0.20f,0.20f,0.26f}, {0.17f,0.20f,0.225f}, {0.14f,0.18f,0.19f}, {0.12f,0.16f,0.16f}, {0.10f,0.13f,0.13f} };
    for (int q = 0; q <= 12; q++) {
        float u = ((float)q / 12.0f) * 4.0f; int i = (int)u; if (i > 3) i = 3; float t = u - (float)i;
        hm_vec3 c = v3_lerp(nkeys[i], nkeys[i + 1], t);
        hm_vec3 dir = hm_v3_norm(hm_v3_sub(nkeys[i + 1], nkeys[i]));
        hm_vec3 crest = hm_v3_norm(hm_v3_scale(hm_v3_cross(hm_v3(1, 0, 0), dir), -1.0f));
        hm_vec3 rr = v3_lerp(nrads[i], nrads[i + 1], t);
        int nb = (u < 1.0f) ? HM_BONE_H_BARREL : ((u > 3.6f) ? HM_BONE_H_HEAD : HM_BONE_H_NECK);
        add_hmass(ms, &nm, 96, c, dir, hm_v3(rr.x, 0.14f, rr.z), 0.05f, nb, nb);
        if (u > 0.6f && u < 3.7f) add_hmass(ms, &nm, 96, hm_v3_add(c, hm_v3_scale(crest, rr.z * 0.5f)), dir, hm_v3(rr.x * 0.6f, 0.13f, rr.z * 0.5f), 0.05f, nb, nb);
    }
    for (int s = -1; s <= 1; s += 2) {
        float sf = (float)s;
        int b_hu = (s > 0) ? HM_BONE_H_HIND_UL : HM_BONE_H_HIND_UR;
        int b_fu = (s > 0) ? HM_BONE_H_FORE_UL : HM_BONE_H_FORE_UR;
        hm_vec3 stifle = hm_v3(0.21f * sf, 0.92f, -0.36f), hock = hm_v3(0.16f * sf, 0.56f, -0.70f);
        hm_vec3 blade  = hm_v3(0.15f * sf, 1.48f,  0.42f), point = hm_v3(0.20f * sf, 1.18f, 0.73f);
        hm_vec3 elbow  = hm_v3(0.19f * sf, 0.95f,  0.53f), knee  = hm_v3(0.17f * sf, 0.52f, 0.59f);

        add_hmass(ms, &nm, 96, hm_v3(0.19f * sf, 1.40f, -0.44f), hm_v3(0, 0, 1), hm_v3(0.06f, 0.09f, 0.06f), 0.08f, HM_BONE_H_BARREL, HM_BONE_H_BARREL);
        add_hmass(ms, &nm, 96, hm_v3(0.16f * sf, 1.17f, -0.57f), hm_v3(0.01f * sf, 1, -0.04f), hm_v3(0.105f, 0.21f, 0.20f), 0.08f, b_hu, b_hu);
        add_hmass(ms, &nm, 96, hm_v3(0.175f * sf, 0.93f, -0.53f), hm_v3(0.02f * sf, 1, 0.12f), hm_v3(0.065f, 0.12f, 0.12f), 0.08f, b_hu, b_hu);
        add_hmass(ms, &nm, 96, hm_v3_add(stifle, hm_v3(-0.01f * sf, 0.03f, 0)), hm_v3(0, 1, 0), hm_v3(0.055f, 0.075f, 0.06f), 0.06f, b_hu, b_hu);
        add_hmass(ms, &nm, 96, hm_v3(0.15f * sf, 0.86f, -0.715f), hm_v3(0, -0.48f, 0.04f), hm_v3(0.05f, 0.24f, 0.062f), 0.06f, b_hu, b_hu);
        add_hmass(ms, &nm, 96, hm_v3_add(v3_lerp(stifle, hock, 0.42f), hm_v3(-0.01f * sf, 0, -0.03f)), hm_v3_sub(hock, stifle), hm_v3(0.062f, 0.25f, 0.095f), 0.05f, b_hu, b_hu);
        add_hmass(ms, &nm, 96, hm_v3_add(hock, hm_v3(0, 0.035f, -0.025f)), hm_v3_sub(hock, stifle), hm_v3(0.048f, 0.075f, 0.062f), 0.05f, b_hu, b_hu);

        add_hmass(ms, &nm, 96, hm_v3_add(v3_lerp(blade, point, 0.5f), hm_v3(0.02f * sf, 0, 0)), hm_v3_sub(point, blade), hm_v3(0.10f, 0.26f, 0.15f), 0.10f, HM_BONE_H_BARREL, b_fu);
        add_hmass(ms, &nm, 96, hm_v3_add(v3_lerp(point, elbow, 0.5f), hm_v3(-0.01f * sf, 0, -0.025f)), hm_v3_sub(elbow, point), hm_v3(0.085f, 0.19f, 0.11f), 0.07f, b_fu, b_fu);
        add_hmass(ms, &nm, 96, hm_v3_add(elbow, hm_v3(-0.01f * sf, 0.03f, -0.055f)), hm_v3(0, 1, 0), hm_v3(0.048f, 0.055f, 0.05f), 0.05f, b_fu, b_fu);
        add_hmass(ms, &nm, 96, v3_lerp(elbow, knee, 0.33f), hm_v3_sub(knee, elbow), hm_v3(0.072f, 0.24f, 0.088f), 0.06f, b_fu, b_fu);
        add_hmass(ms, &nm, 96, v3_lerp(elbow, knee, 0.75f), hm_v3_sub(knee, elbow), hm_v3(0.050f, 0.14f, 0.055f), 0.04f, b_fu, b_fu);
    }

    {
        const float cell = 0.030f;
        const hm_vec3 bmin = hm_v3(-0.42f, 0.44f, -0.96f), bmax = hm_v3(0.42f, 2.08f, 1.18f);
        int nx = (int)ceilf((bmax.x - bmin.x) / cell), ny = (int)ceilf((bmax.y - bmin.y) / cell), nz = (int)ceilf((bmax.z - bmin.z) / cell);
        int sx = nx + 1, sy = ny + 1, sz = nz + 1;
        float *val = (float *)malloc((size_t)(sx * sy * sz) * sizeof(float));
        hm_skin_vert *cverts = (hm_skin_vert *)malloc((size_t)(nx * ny * nz) * sizeof(hm_skin_vert));
        uint8_t *chas = (uint8_t *)calloc((size_t)(nx * ny * nz), 1);
        if (val && cverts && chas) {
            for (int k = 0; k <= nz; k++) {
                float pz = bmin.z + k * cell;
                for (int j = 0; j <= ny; j++) {
                    float py = bmin.y + j * cell;
                    for (int i = 0; i <= nx; i++) val[(k * sy + j) * sx + i] = horse_sdf_eval(ms, nm, hm_v3(bmin.x + i * cell, py, pz), NULL);
                }
            }
            static const int ce[12][2] = { {0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},{0,4},{1,5},{2,6},{3,7} };
            for (int k = 0; k < nz; k++) for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) {
                float cv[8]; int mask = 0;
                for (int c = 0; c < 8; c++) {
                    cv[c] = val[((k + ((c >> 2) & 1)) * sy + (j + ((c >> 1) & 1))) * sx + (i + (c & 1))];
                    if (cv[c] < 0.0f) mask |= (1 << c);
                }
                if (mask == 0 || mask == 255) continue;
                hm_vec3 avg = hm_v3(0, 0, 0); int crossings = 0;
                for (int e = 0; e < 12; e++) {
                    int a = ce[e][0], b = ce[e][1];
                    if ((cv[a] < 0.0f) == (cv[b] < 0.0f)) continue;
                    float t = cv[a] / (cv[a] - cv[b]);
                    avg = hm_v3_add(avg, hm_v3(
                        bmin.x + ((float)i + hm_lerpf((float)(a & 1), (float)(b & 1), t)) * cell,
                        bmin.y + ((float)j + hm_lerpf((float)((a >> 1) & 1), (float)((b >> 1) & 1), t)) * cell,
                        bmin.z + ((float)k + hm_lerpf((float)((a >> 2) & 1), (float)((b >> 2) & 1), t)) * cell));
                    crossings++;
                }
                if (crossings > 0) {
                    hm_vec3 q = hm_v3_scale(avg, 1.0f / (float)crossings);
                    int b0 = HM_BONE_H_BARREL; horse_sdf_eval(ms, nm, q, &b0);
                    hm_vec3 n = horse_sdf_normal(ms, nm, q);
                    hm_vec3 col = hm_v3_scale(BAY, 1.0f - 0.25f * m_smooth((n.y - 0.45f) / 0.45f));
                    col = m_mottle(v3_lerp(col, DARK, m_smooth((0.68f - q.y) / 0.16f)), q, 0.06f);
                    int cid = (k * ny + j) * nx + i;
                    chas[cid] = 1;
                    cverts[cid] = (hm_skin_vert){ q.x, q.y, q.z, n.x, n.y, n.z, col.x, col.y, col.z, 0.0f, (float)b0, (float)b0, 1.0f, 0.0f };
                }
            }
            for (int k = 1; k < nz; k++) for (int j = 1; j < ny; j++) for (int i = 1; i < nx; i++) {
                float v0 = val[(k * sy + j) * sx + i];
                if (i < nx - 1) {
                    float v1 = val[(k * sy + j) * sx + (i + 1)];
                    if ((v0 < 0.0f) != (v1 < 0.0f)) {
                        int c0 = ((k - 1) * ny + (j - 1)) * nx + i, c1 = ((k - 1) * ny + j) * nx + i;
                        int c2 = (k * ny + j) * nx + i,             c3 = (k * ny + (j - 1)) * nx + i;
                        if (chas[c0] && chas[c1] && chas[c2] && chas[c3]) {
                            if (v0 < 0.0f) { sm_push(out, cverts[c0]); sm_push(out, cverts[c1]); sm_push(out, cverts[c2]); sm_push(out, cverts[c0]); sm_push(out, cverts[c2]); sm_push(out, cverts[c3]); }
                            else           { sm_push(out, cverts[c0]); sm_push(out, cverts[c2]); sm_push(out, cverts[c1]); sm_push(out, cverts[c0]); sm_push(out, cverts[c3]); sm_push(out, cverts[c2]); }
                        }
                    }
                }
                if (j < ny - 1) {
                    float v1 = val[(k * sy + (j + 1)) * sx + i];
                    if ((v0 < 0.0f) != (v1 < 0.0f)) {
                        int c0 = ((k - 1) * ny + j) * nx + (i - 1), c1 = (k * ny + j) * nx + (i - 1);
                        int c2 = (k * ny + j) * nx + i,             c3 = ((k - 1) * ny + j) * nx + i;
                        if (chas[c0] && chas[c1] && chas[c2] && chas[c3]) {
                            if (v0 < 0.0f) { sm_push(out, cverts[c0]); sm_push(out, cverts[c1]); sm_push(out, cverts[c2]); sm_push(out, cverts[c0]); sm_push(out, cverts[c2]); sm_push(out, cverts[c3]); }
                            else           { sm_push(out, cverts[c0]); sm_push(out, cverts[c2]); sm_push(out, cverts[c1]); sm_push(out, cverts[c0]); sm_push(out, cverts[c3]); sm_push(out, cverts[c2]); }
                        }
                    }
                }
                if (k < nz - 1) {
                    float v1 = val[((k + 1) * sy + j) * sx + i];
                    if ((v0 < 0.0f) != (v1 < 0.0f)) {
                        int c0 = (k * ny + (j - 1)) * nx + (i - 1), c1 = (k * ny + (j - 1)) * nx + i;
                        int c2 = (k * ny + j) * nx + i,             c3 = (k * ny + j) * nx + (i - 1);
                        if (chas[c0] && chas[c1] && chas[c2] && chas[c3]) {
                            if (v0 < 0.0f) { sm_push(out, cverts[c0]); sm_push(out, cverts[c1]); sm_push(out, cverts[c2]); sm_push(out, cverts[c0]); sm_push(out, cverts[c2]); sm_push(out, cverts[c3]); }
                            else           { sm_push(out, cverts[c0]); sm_push(out, cverts[c2]); sm_push(out, cverts[c1]); sm_push(out, cverts[c0]); sm_push(out, cverts[c3]); sm_push(out, cverts[c2]); }
                        }
                    }
                }
            }
        }
        free(val); free(cverts); free(chas);
    }

    /* 3. Exact Lofted Horse Head (Cheeks, Deep Jaw, Dark Muzzle, White Star, Eyes, Nostrils & Leaf Ears) */
    const hm_vec3 poll = hm_v3(0, 2.02f, 1.14f), muzzle = hm_v3(0, 1.58f, 1.62f);
    hm_vec3 hdir = hm_v3_norm(hm_v3_sub(muzzle, poll));
    hm_vec3 face_up = hm_v3_norm(hm_v3_scale(hm_v3_cross(hm_v3(1, 0, 0), hdir), -1.0f));
    float hlen = hm_v3_len(hm_v3_sub(muzzle, poll));
    {
        static const float ss[9] = { -0.08f, 0.05f, 0.20f, 0.38f, 0.60f, 0.80f, 0.93f, 1.02f, 1.07f };
        static const float sh[9][3] = {
            {0.085f,0.080f,0.090f}, {0.105f,0.080f,0.150f}, {0.120f,0.072f,0.190f},
            {0.108f,0.068f,0.130f}, {0.085f,0.062f,0.095f}, {0.078f,0.062f,0.090f},
            {0.082f,0.066f,0.095f}, {0.070f,0.058f,0.080f}, {0.040f,0.035f,0.045f}
        };
        const int around = 22, nsec = 25;
        hm_vec3 hpts[25][22], hcols[25][22];
        hm_vec3 star_at = hm_v3_add(hm_v3_add(poll, hm_v3_scale(hdir, 0.30f * hlen)), hm_v3_scale(face_up, 0.065f));
        for (int i = 0; i < nsec; i++) {
            float u = (float)i / (float)(nsec - 1) * 8.0f; int k = (int)u; if (k > 7) k = 7;
            float e = m_smooth(u - (float)k), s = hm_lerpf(ss[k], ss[k + 1], u - (float)k);
            float w = hm_lerpf(sh[k][0], sh[k + 1][0], e), tp = hm_lerpf(sh[k][1], sh[k + 1][1], e), bt = hm_lerpf(sh[k][2], sh[k + 1][2], e);
            hm_vec3 c = hm_v3_add(hm_v3_add(poll, hm_v3_scale(hdir, s * hlen)), hm_v3_scale(face_up, -(bt - tp) * 0.35f));
            for (int j = 0; j < around; j++) {
                float th = (float)j * 6.2831853f / (float)around, cs = cosf(th), sn = sinf(th);
                float px = w * (cs >= 0 ? 1.0f : -1.0f) * powf(fabsf(cs), 0.8f);
                float py = (sn >= 0 ? tp : bt) * (sn >= 0 ? 1.0f : -1.0f) * powf(fabsf(sn), 0.8f);
                hm_vec3 pt = hm_v3_add(hm_v3_add(c, hm_v3(px, 0, 0)), hm_v3_scale(face_up, py));
                hm_vec3 col = m_mottle(v3_lerp(BAY, MUZZLE, m_smooth((s - 0.62f) / 0.30f)), pt, 0.05f);
                col = v3_lerp(col, STAR, m_smooth((0.042f - hm_v3_len(hm_v3_sub(pt, star_at))) / 0.02f));
                hpts[i][j] = pt; hcols[i][j] = col;
            }
        }
        for (int i = 0; i < nsec - 1; i++) for (int j = 0; j < around; j++) {
            int j1 = (j + 1) % around;
            add_skin_quad(out, hpts[i][j], hpts[i][j1], hpts[i + 1][j1], hpts[i + 1][j], hcols[i][j], 0.0f, (float)HM_BONE_H_HEAD, (float)HM_BONE_H_HEAD, 1, 0);
        }
        for (int s = -1; s <= 1; s += 2) {
            float sf = (float)s;
            hm_vec3 ep = hm_v3_add(hm_v3_add(poll, hm_v3_scale(hdir, 0.26f * hlen)), hm_v3_add(hm_v3_scale(face_up, 0.012f), hm_v3(sf * 0.095f, 0, 0)));
            add_skin_ellipsoid(out, ep, hm_v3(0.022f, 0.026f, 0.026f), 6, 8, 0.03f, 0.02f, 0.02f, 0, (float)HM_BONE_H_HEAD);
            hm_vec3 np = hm_v3_add(hm_v3_add(poll, hm_v3_scale(hdir, 0.93f * hlen)), hm_v3_add(hm_v3_scale(face_up, 0.015f), hm_v3(sf * 0.052f, 0, 0)));
            add_skin_ellipsoid(out, np, hm_v3(0.018f, 0.014f, 0.018f), 5, 6, 0.02f, 0.015f, 0.015f, 0, (float)HM_BONE_H_HEAD);
            hm_vec3 em = v3_lerp(BAY, DARK, 0.45f);
            loft_ring ear[4] = {
                { hm_v3(sf * 0.070f, 2.06f, 1.11f), 0.040f, 0.020f, BAY.x, BAY.y, BAY.z },
                { hm_v3(sf * 0.082f, 2.13f, 1.11f), 0.044f, 0.018f, BAY.x, BAY.y, BAY.z },
                { hm_v3(sf * 0.092f, 2.20f, 1.10f), 0.036f, 0.014f, em.x, em.y, em.z },
                { hm_v3(sf * 0.100f, 2.27f, 1.09f), 0.005f, 0.004f, DARK.x, DARK.y, DARK.z }
            };
            add_skin_loft(out, ear, 4, 10, true, (float)HM_BONE_H_HEAD, (float)HM_BONE_H_HEAD);
        }
    }

    /* 4. Lofted Lower Legs (Knee/Hock -> Cannon -> Fetlock -> Pastern -> Horn Hoof!) */
    for (int s = -1; s <= 1; s += 2) {
        float sf = (float)s;
        int bl_f = (s > 0) ? HM_BONE_H_FORE_LL : HM_BONE_H_FORE_LR;
        int bl_h = (s > 0) ? HM_BONE_H_HIND_LL : HM_BONE_H_HIND_LR;
        loft_ring fl[6] = {
            { hm_v3(0.17f * sf, 0.62f, 0.57f), 0.050f, 0.052f, BAY.x * 0.7f, BAY.y * 0.7f, BAY.z * 0.7f },
            { hm_v3(0.17f * sf, 0.52f, 0.59f), 0.056f, 0.054f, DARK.x, DARK.y, DARK.z },
            { hm_v3(0.16f * sf, 0.34f, 0.60f), 0.042f, 0.044f, DARK.x, DARK.y, DARK.z },
            { hm_v3(0.15f * sf, 0.17f, 0.61f), 0.050f, 0.052f, DARK.x, DARK.y, DARK.z },
            { hm_v3(0.15f * sf, 0.07f, 0.66f), 0.054f, 0.056f, HOOF.x, HOOF.y, HOOF.z },
            { hm_v3(0.15f * sf, 0.02f, 0.68f), 0.062f, 0.064f, HOOF.x, HOOF.y, HOOF.z }
        };
        add_skin_loft(out, fl, 6, 14, true, (float)bl_f, (float)bl_f);
        loft_ring hl[6] = {
            { hm_v3(0.17f * sf, 0.66f, -0.62f), 0.052f, 0.058f, BAY.x * 0.7f, BAY.y * 0.7f, BAY.z * 0.7f },
            { hm_v3(0.16f * sf, 0.56f, -0.70f), 0.055f, 0.066f, DARK.x, DARK.y, DARK.z },
            { hm_v3(0.155f * sf, 0.36f, -0.67f), 0.042f, 0.048f, DARK.x, DARK.y, DARK.z },
            { hm_v3(0.15f * sf, 0.17f, -0.64f), 0.050f, 0.054f, DARK.x, DARK.y, DARK.z },
            { hm_v3(0.15f * sf, 0.07f, -0.57f), 0.054f, 0.058f, HOOF.x, HOOF.y, HOOF.z },
            { hm_v3(0.15f * sf, 0.02f, -0.55f), 0.062f, 0.064f, HOOF.x, HOOF.y, HOOF.z }
        };
        add_skin_loft(out, hl, 6, 14, true, (float)bl_h, (float)bl_h);
    }

    /* 5. Flowing Black Mane & 20-Strand Flowing Tail */
    for (int i = 0; i < 24; i++) {
        float u = (float)i / 23.0f;
        hm_vec3 c = v3_lerp(hm_v3(0, 1.98f, 1.09f), hm_v3(0, 1.38f, 0.54f), u);
        hm_vec3 root = horse_sdf_surface(ms, nm, c, hm_v3(0, 0.7f, -0.7f), NULL);
        float len = 0.17f + 0.11f * sinf(u * (float)M_PI);
        hm_vec3 tip = hm_v3(root.x + 0.09f + len * 0.45f, root.y - len * 0.85f, root.z - 0.03f);
        float mb = (u < 0.7f) ? (float)HM_BONE_H_NECK : (float)HM_BONE_H_BARREL;
        add_skin_quad(out, hm_v3(root.x + 0.01f, root.y + 0.01f, root.z - 0.028f), hm_v3(root.x + 0.01f, root.y + 0.01f, root.z + 0.028f),
                      hm_v3(tip.x, tip.y, tip.z + 0.012f), hm_v3(tip.x, tip.y, tip.z - 0.012f), DARK, 0, mb, mb, 1, 0);
    }
    for (int q = 0; q < 20; q++) {
        float a = (float)q * 6.2831853f / 20.0f, sp = 0.025f + 0.035f * (float)(q % 3) * 0.5f;
        hm_vec3 off = hm_v3(cosf(a) * sp, 0, sinf(a) * sp), wv = hm_v3(-sinf(a) * 0.032f, 0, cosf(a) * 0.032f);
        hm_vec3 p0 = hm_v3_add(hm_v3(0, 1.42f, -0.86f), hm_v3_scale(off, 0.6f));
        hm_vec3 p1 = hm_v3_add(hm_v3(0, 1.15f, -1.01f), hm_v3_scale(off, 1.2f));
        hm_vec3 p2 = hm_v3_add(hm_v3(0, 0.54f, -1.05f), hm_v3_scale(off, 1.9f));
        add_skin_quad(out, hm_v3_add(p0, wv), hm_v3_sub(p0, wv), hm_v3_sub(p1, wv), hm_v3_add(p1, wv), DARK, 0, (float)HM_BONE_H_TAIL, (float)HM_BONE_H_TAIL, 1, 0);
        add_skin_quad(out, hm_v3_add(p1, wv), hm_v3_sub(p1, wv), hm_v3_sub(p2, hm_v3_scale(wv, 0.5f)), hm_v3_add(p2, hm_v3_scale(wv, 0.5f)), DARK, 0, (float)HM_BONE_H_TAIL, (float)HM_BONE_H_TAIL, 1, 0);
    }

    /* 6. Exact Medieval Tack + Mounted Ranger Rider */
    if (with_rider) {
        const int nu = 10, nv = 18;
        hm_vec3 spts[11][19];
        for (int i = 0; i <= nu; i++) {
            float u = (float)i / (float)nu, z = hm_lerpf(-0.36f, 0.30f, u);
            for (int j = 0; j <= nv; j++) {
                float v = (float)j / (float)nv, th = hm_lerpf(-1.75f, 1.75f, v);
                hm_vec3 sn; hm_vec3 hit = horse_sdf_surface(ms, nm, hm_v3(0, 1.20f, z), hm_v3(sinf(th), cosf(th), 0), &sn);
                spts[i][j] = hm_v3_add(hit, hm_v3_scale(sn, 0.015f));
            }
        }
        for (int i = 0; i < nu; i++) for (int j = 0; j < nv; j++) {
            float u = ((float)i + 0.5f) / (float)nu, v = ((float)j + 0.5f) / (float)nv;
            hm_vec3 col = (u < 0.09f || u > 0.91f || v < 0.08f || v > 0.92f) ? BORDER : CLOTH;
            add_skin_quad(out, spts[i][j], spts[i][j + 1], spts[i + 1][j + 1], spts[i + 1][j], col, 0, (float)HM_BONE_H_BARREL, (float)HM_BONE_H_BARREL, 1, 0);
        }
        for (int i = 0; i <= 10; i++) {
            float u = (float)i / 10.0f, z = hm_lerpf(-0.24f, 0.20f, u);
            for (int j = 0; j <= 12; j++) {
                float v = (float)j / 12.0f, th = hm_lerpf(-0.85f, 0.85f, v);
                float lift = 0.032f + 0.11f * m_smooth((0.20f - u) / 0.20f) * (1.0f - fabsf(v * 2.0f - 1.0f) * 0.6f)
                           + 0.085f * m_smooth((u - 0.80f) / 0.20f) * (1.0f - fabsf(v * 2.0f - 1.0f) * 0.5f);
                hm_vec3 sn; hm_vec3 hit = horse_sdf_surface(ms, nm, hm_v3(0, 1.20f, z), hm_v3(sinf(th), cosf(th), 0), &sn);
                spts[i][j] = hm_v3_add(hit, hm_v3_scale(sn, lift));
            }
        }
        for (int i = 0; i < 10; i++) for (int j = 0; j < 12; j++) {
            add_skin_quad(out, spts[i][j], spts[i][j + 1], spts[i + 1][j + 1], spts[i + 1][j], LEATHER, 0, (float)HM_BONE_H_BARREL, (float)HM_BONE_H_BARREL, 1, 0);
        }
        for (int s = -1; s <= 1; s += 2) {
            float sf = (float)s;
            hm_vec3 st_top = horse_sdf_surface(ms, nm, hm_v3(0, 1.20f, -0.02f), hm_v3(sinf(sf * 1.15f), cosf(sf * 1.15f), 0), NULL);
            hm_vec3 st_ft  = hm_v3(sf * 0.36f, 0.99f, 0.0f);
            loft_ring strap[2] = { { st_top, 0.012f, 0.005f, LEATHER.x, LEATHER.y, LEATHER.z }, { st_ft, 0.012f, 0.005f, LEATHER.x, LEATHER.y, LEATHER.z } };
            add_skin_loft(out, strap, 2, 6, true, (float)HM_BONE_H_BARREL, (float)HM_BONE_H_BARREL);
            add_skin_box_rot(out, hm_v3(st_ft.x, st_ft.y - 0.04f, st_ft.z), hm_v3(0.02f, 0.09f, 0.10f), 0, 0, 0, STEEL, 0, (float)HM_BONE_H_BARREL, (float)HM_BONE_H_BARREL, 1, 0);
            hm_vec3 bit_at = hm_v3_add(hm_v3_add(poll, hm_v3_scale(hdir, 0.86f * hlen)), hm_v3_add(hm_v3_scale(face_up, -0.06f), hm_v3(sf * 0.09f, 0, 0)));
            loft_ring cheek[2] = { { hm_v3_add(poll, hm_v3(sf * 0.12f, 0.02f, 0.02f)), 0.010f, 0.006f, LEATHER.x, LEATHER.y, LEATHER.z }, { bit_at, 0.010f, 0.006f, LEATHER.x, LEATHER.y, LEATHER.z } };
            add_skin_loft(out, cheek, 2, 6, true, (float)HM_BONE_H_HEAD, (float)HM_BONE_H_HEAD);
            add_skin_ellipsoid(out, bit_at, hm_v3(0.012f, 0.028f, 0.028f), 5, 8, STEEL.x, STEEL.y, STEEL.z, 0, (float)HM_BONE_H_HEAD);
            loft_ring rein[3] = {
                { bit_at, 0.008f, 0.008f, LEATHER.x, LEATHER.y, LEATHER.z },
                { hm_v3(sf * 0.24f, 1.62f, 0.92f), 0.008f, 0.008f, LEATHER.x, LEATHER.y, LEATHER.z },
                { hm_v3(sf * 0.36f, 1.64f, 0.42f), 0.008f, 0.008f, LEATHER.x, LEATHER.y, LEATHER.z }
            };
            add_skin_loft(out, rein, 3, 6, true, (float)HM_BONE_H_HEAD, (float)HM_BONE_TORSO);
        }
        if (!load_glb_human_skinned(out, glb_path, GLB_POSE_MOUNTED)) {
            hm_vec3 tun = hex_rgb(0x41613a), clk = hex_rgb(0x7a3023);
            add_skin_ellipsoid(out, hm_v3(0, 1.98f, 0.02f), hm_v3(0.24f, 0.34f, 0.18f), 10, 14, tun.x, tun.y, tun.z, 0, (float)HM_BONE_TORSO);
            add_skin_ellipsoid(out, hm_v3(0, 2.46f, 0.10f), hm_v3(0.14f, 0.16f, 0.16f), 10, 14, clk.x, clk.y, clk.z, 0, (float)HM_BONE_HEAD);
        }
    }
}

/* Exact 7-Tier Weapon Models via shared C11 `hm_proc_build_weapon` (identical mesh across Native & Browser WASM!)
   0 = Sword, 1 = Pistol, 2 = Shotgun, 3 = Flamethrower, 4 = Tommy gun, 5 = Lightning gun, 6 = Bazooka */
void hm_models_build_weapon(hm_skin_mesh *out, int weapon_kind, bool mounted) {
    memset(out, 0, sizeof(*out));
    const float b = (float)HM_BONE_FARM_R;
    const float hx = -0.34f, hy = mounted ? 1.54f : 0.96f, hz = 0.44f;
    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_weapon(weapon_kind, &pg);
    for (int i = 0; i < pg.count; i++) {
        const hm_proc_vert *v = &pg.data[i];
        hm_skin_vert sv = {
            v->px + hx, v->py + hy, v->pz + hz,
            v->nx, v->ny, v->nz,
            v->r, v->g, v->b, v->emissive,
            b, b, 1.0f, 0.0f
        };
        sm_push(out, sv);
    }
    hm_pg_free(&pg);
}

/* ---------------- 6 Distinct Sculpted 3D Foe Archetypes (`game/slopeFoes.ts`) + NPC ---------------- */

static void build_orc(hm_mesh *out) {
    const loft_ring torso[5] = {
        { hm_v3(0, 0.72f, -0.04f), 0.25f, 0.22f, 0.32f, 0.26f, 0.20f },
        { hm_v3(0, 1.00f,  0.02f), 0.34f, 0.26f, 0.36f, 0.31f, 0.25f },
        { hm_v3(0, 1.32f,  0.10f), 0.40f, 0.29f, 0.40f, 0.35f, 0.29f },
        { hm_v3(0, 1.54f,  0.16f), 0.32f, 0.24f, 0.48f, 0.60f, 0.32f },
        { hm_v3(0, 1.62f,  0.20f), 0.16f, 0.15f, 0.48f, 0.60f, 0.32f }
    };
    add_loft_tube(out, torso, 5, 12, true);
    add_ellipsoid(out, hm_v3(0, 1.76f, 0.26f), hm_v3(0.20f, 0.21f, 0.21f), 8, 12, 0.48f, 0.60f, 0.32f, 0);

    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[2] = { { hm_v3(sx * 0.18f, 1.78f, 0.24f), 0.045f, 0.035f, 0.48f, 0.60f, 0.32f },
                             { hm_v3(sx * 0.34f, 1.84f, 0.20f), 0.010f, 0.010f, 0.44f, 0.56f, 0.28f } };
        add_loft_tube(out, ear, 2, 6, true);
        loft_ring tusk[2] = { { hm_v3(sx * 0.06f, 1.66f, 0.42f), 0.022f, 0.022f, 0.94f, 0.91f, 0.80f },
                              { hm_v3(sx * 0.08f, 1.76f, 0.46f), 0.006f, 0.006f, 0.98f, 0.96f, 0.88f } };
        add_loft_tube(out, tusk, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 0.07f, 1.80f, 0.45f), hm_v3(0.025f, 0.018f, 0.018f), 5, 6, 1.0f, 0.70f, 0.15f, 1.4f);

        loft_ring leg[4] = {
            { hm_v3(sx * 0.20f, 0.78f, 0.00f), 0.14f, 0.15f, 0.26f, 0.23f, 0.20f },
            { hm_v3(sx * 0.23f, 0.44f, 0.09f), 0.11f, 0.12f, 0.26f, 0.23f, 0.20f },
            { hm_v3(sx * 0.22f, 0.12f, 0.00f), 0.09f, 0.10f, 0.17f, 0.14f, 0.11f },
            { hm_v3(sx * 0.22f, 0.02f, 0.08f), 0.11f, 0.07f, 0.15f, 0.12f, 0.10f }
        };
        add_loft_tube(out, leg, 4, 8, true);
        add_ellipsoid(out, hm_v3(sx * 0.44f, 1.44f, 0.12f), hm_v3(0.16f, 0.14f, 0.16f), 6, 8, 0.34f, 0.32f, 0.30f, 0);
        loft_ring arm[3] = {
            { hm_v3(sx * 0.45f, 1.38f, 0.14f), 0.11f, 0.11f, 0.48f, 0.60f, 0.32f },
            { hm_v3(sx * 0.50f, 1.04f, 0.26f), 0.095f, 0.095f, 0.46f, 0.58f, 0.30f },
            { hm_v3(sx * 0.44f, 0.80f, 0.46f), 0.09f, 0.09f, 0.44f, 0.55f, 0.28f }
        };
        add_loft_tube(out, arm, 3, 8, true);
    }
    loft_ring blade[3] = {
        { hm_v3(0.44f, 0.80f, 0.50f), 0.025f, 0.04f, 0.25f, 0.18f, 0.12f },
        { hm_v3(0.44f, 0.92f, 0.96f), 0.020f, 0.11f, 0.52f, 0.54f, 0.56f },
        { hm_v3(0.44f, 0.96f, 1.24f), 0.008f, 0.07f, 0.60f, 0.62f, 0.65f }
    };
    add_loft_tube(out, blade, 3, 6, true);
}

static void build_goblin_sled(hm_mesh *out) {
    const loft_ring tray[5] = {
        { hm_v3(0, 0.18f, -0.78f), 0.46f, 0.045f, 0.68f, 0.70f, 0.74f },
        { hm_v3(0, 0.06f, -0.42f), 0.58f, 0.040f, 0.74f, 0.76f, 0.80f },
        { hm_v3(0, 0.05f,  0.00f), 0.62f, 0.040f, 0.78f, 0.80f, 0.84f },
        { hm_v3(0, 0.07f,  0.46f), 0.56f, 0.040f, 0.74f, 0.76f, 0.80f },
        { hm_v3(0, 0.26f,  0.86f), 0.42f, 0.045f, 0.68f, 0.70f, 0.74f }
    };
    add_loft_tube(out, tray, 5, 12, true);
    add_ellipsoid(out, hm_v3(0, 0.56f, -0.06f), hm_v3(0.28f, 0.34f, 0.26f), 8, 10, 0.48f, 0.34f, 0.18f, 0);
    add_ellipsoid(out, hm_v3(0, 1.00f,  0.14f), hm_v3(0.22f, 0.22f, 0.23f), 8, 10, 0.56f, 0.74f, 0.24f, 0);
    loft_ring hood[3] = {
        { hm_v3(0, 1.06f,  0.04f), 0.24f, 0.22f, 0.62f, 0.46f, 0.16f },
        { hm_v3(0, 1.18f, -0.18f), 0.16f, 0.15f, 0.62f, 0.46f, 0.16f },
        { hm_v3(0, 1.16f, -0.46f), 0.03f, 0.03f, 0.56f, 0.40f, 0.14f }
    };
    add_loft_tube(out, hood, 3, 8, true);
    loft_ring nose[2] = { { hm_v3(0, 0.98f, 0.34f), 0.045f, 0.045f, 0.56f, 0.74f, 0.24f },
                          { hm_v3(0, 0.94f, 0.58f), 0.010f, 0.010f, 0.50f, 0.68f, 0.20f } };
    add_loft_tube(out, nose, 2, 6, true);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[2] = { { hm_v3(sx * 0.20f, 1.04f, 0.10f), 0.05f, 0.04f, 0.56f, 0.74f, 0.24f },
                             { hm_v3(sx * 0.56f, 1.12f, 0.02f), 0.01f, 0.01f, 0.50f, 0.68f, 0.20f } };
        add_loft_tube(out, ear, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 0.08f, 1.04f, 0.34f), hm_v3(0.032f, 0.026f, 0.022f), 5, 6, 1.0f, 0.24f, 0.10f, 1.6f);
        loft_ring arm[2] = { { hm_v3(sx * 0.26f, 0.74f, 0.06f), 0.07f, 0.07f, 0.56f, 0.74f, 0.24f },
                             { hm_v3(sx * 0.36f, 0.26f, 0.58f), 0.06f, 0.06f, 0.52f, 0.68f, 0.22f } };
        add_loft_tube(out, arm, 2, 6, true);
    }
}

static void build_wolf(hm_mesh *out) {
    const float gr = 0.46f, gg = 0.49f, gb = 0.54f, lt = 0.74f;
    const loft_ring body[7] = {
        { hm_v3(0, 0.72f, -0.74f), 0.10f, 0.11f, gr * 0.88f, gg * 0.88f, gb * 0.88f },
        { hm_v3(0, 0.75f, -0.54f), 0.19f, 0.21f, gr, gg, gb },
        { hm_v3(0, 0.70f, -0.22f), 0.16f, 0.18f, gr * 0.96f, gg * 0.96f, gb * 0.96f },
        { hm_v3(0, 0.73f,  0.14f), 0.21f, 0.25f, gr * 1.05f, gg * 1.05f, gb * 1.05f },
        { hm_v3(0, 0.78f,  0.44f), 0.22f, 0.24f, lt * 0.85f, lt * 0.88f, lt * 0.92f },
        { hm_v3(0, 0.86f,  0.64f), 0.15f, 0.17f, gr, gg, gb },
        { hm_v3(0, 0.92f,  0.76f), 0.12f, 0.13f, gr, gg, gb }
    };
    add_loft_tube(out, body, 7, 12, true);
    const loft_ring head[4] = {
        { hm_v3(0, 0.95f, 0.72f), 0.14f, 0.14f, gr, gg, gb },
        { hm_v3(0, 0.94f, 0.88f), 0.11f, 0.10f, gr * 1.05f, gg * 1.05f, gb * 1.05f },
        { hm_v3(0, 0.89f, 1.08f), 0.065f,0.060f,lt * 0.9f, lt * 0.92f, lt * 0.95f },
        { hm_v3(0, 0.88f, 1.18f), 0.032f,0.030f,0.12f, 0.12f, 0.14f }
    };
    add_loft_tube(out, head, 4, 10, true);
    const loft_ring tail[5] = {
        { hm_v3(0, 0.74f, -0.72f), 0.06f, 0.06f, gr, gg, gb },
        { hm_v3(0, 0.70f, -0.94f), 0.10f, 0.10f, gr * 0.9f, gg * 0.9f, gb * 0.92f },
        { hm_v3(0, 0.62f, -1.16f), 0.11f, 0.11f, gr * 0.8f, gg * 0.8f, gb * 0.84f },
        { hm_v3(0, 0.56f, -1.36f), 0.08f, 0.08f, 0.85f, 0.88f, 0.92f },
        { hm_v3(0, 0.54f, -1.48f), 0.02f, 0.02f, 0.90f, 0.92f, 0.96f }
    };
    add_loft_tube(out, tail, 5, 8, true);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[2] = { { hm_v3(sx * 0.09f, 1.04f, 0.78f), 0.042f, 0.038f, gr, gg, gb },
                             { hm_v3(sx * 0.12f, 1.22f, 0.80f), 0.008f, 0.008f, 0.24f, 0.25f, 0.28f } };
        add_loft_tube(out, ear, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 0.075f, 0.97f, 0.94f), hm_v3(0.024f, 0.020f, 0.022f), 5, 6, 1.0f, 0.76f, 0.18f, 1.5f);
        loft_ring fl[4] = {
            { hm_v3(sx * 0.16f, 0.68f, 0.36f), 0.085f, 0.095f, gr, gg, gb },
            { hm_v3(sx * 0.17f, 0.42f, 0.48f), 0.058f, 0.062f, gr * 0.92f, gg * 0.92f, gb * 0.94f },
            { hm_v3(sx * 0.17f, 0.18f, 0.62f), 0.042f, 0.044f, lt * 0.9f, lt * 0.92f, lt * 0.95f },
            { hm_v3(sx * 0.17f, 0.04f, 0.68f), 0.055f, 0.040f, 0.84f, 0.86f, 0.90f }
        };
        add_loft_tube(out, fl, 4, 8, true);
        loft_ring hl[4] = {
            { hm_v3(sx * 0.16f, 0.68f, -0.48f), 0.105f, 0.125f, gr, gg, gb },
            { hm_v3(sx * 0.17f, 0.44f, -0.62f), 0.068f, 0.078f, gr * 0.92f, gg * 0.92f, gb * 0.94f },
            { hm_v3(sx * 0.17f, 0.18f, -0.72f), 0.045f, 0.048f, lt * 0.9f, lt * 0.92f, lt * 0.95f },
            { hm_v3(sx * 0.17f, 0.04f, -0.68f), 0.055f, 0.040f, 0.84f, 0.86f, 0.90f }
        };
        add_loft_tube(out, hl, 4, 8, true);
    }
}

static void build_yeti(hm_mesh *out) {
    const float wr = 0.88f, wg = 0.91f, wb = 0.95f, sr = 0.72f, sg = 0.77f, sb = 0.84f;
    const loft_ring torso[6] = {
        { hm_v3(0, 0.68f, -0.06f), 0.34f, 0.30f, sr, sg, sb },
        { hm_v3(0, 0.98f,  0.00f), 0.46f, 0.36f, wr, wg, wb },
        { hm_v3(0, 1.32f,  0.10f), 0.56f, 0.42f, wr, wg, wb },
        { hm_v3(0, 1.62f,  0.22f), 0.50f, 0.38f, wr, wg, wb },
        { hm_v3(0, 1.80f,  0.24f), 0.34f, 0.28f, wr, wg, wb },
        { hm_v3(0, 1.86f,  0.26f), 0.18f, 0.16f, wr, wg, wb }
    };
    add_loft_tube(out, torso, 6, 14, true);
    add_ellipsoid(out, hm_v3(0, 1.78f, 0.38f), hm_v3(0.24f, 0.25f, 0.24f), 8, 12, wr, wg, wb, 0);
    add_ellipsoid(out, hm_v3(0, 1.75f, 0.52f), hm_v3(0.16f, 0.17f, 0.12f), 8, 10, 0.30f, 0.34f, 0.40f, 0);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        add_ellipsoid(out, hm_v3(sx * 0.07f, 1.80f, 0.62f), hm_v3(0.032f, 0.022f, 0.020f), 5, 6, 0.65f, 0.94f, 1.0f, 1.8f);
        loft_ring fang[2] = { { hm_v3(sx * 0.055f, 1.68f, 0.62f), 0.018f, 0.018f, 0.96f, 0.95f, 0.90f },
                              { hm_v3(sx * 0.060f, 1.60f, 0.63f), 0.004f, 0.004f, 0.98f, 0.98f, 0.95f } };
        add_loft_tube(out, fang, 2, 6, true);
        loft_ring leg[4] = {
            { hm_v3(sx * 0.26f, 0.74f, -0.02f), 0.20f, 0.21f, wr, wg, wb },
            { hm_v3(sx * 0.28f, 0.42f,  0.06f), 0.17f, 0.18f, sr, sg, sb },
            { hm_v3(sx * 0.28f, 0.14f,  0.00f), 0.15f, 0.16f, wr, wg, wb },
            { hm_v3(sx * 0.28f, 0.03f,  0.10f), 0.17f, 0.10f, 0.28f, 0.31f, 0.36f }
        };
        add_loft_tube(out, leg, 4, 10, true);
        loft_ring arm[4] = {
            { hm_v3(sx * 0.56f, 1.56f, 0.14f), 0.21f, 0.21f, wr, wg, wb },
            { hm_v3(sx * 0.68f, 1.12f, 0.22f), 0.18f, 0.18f, sr, sg, sb },
            { hm_v3(sx * 0.64f, 0.68f, 0.38f), 0.17f, 0.17f, wr, wg, wb },
            { hm_v3(sx * 0.58f, 0.52f, 0.46f), 0.15f, 0.14f, 0.30f, 0.34f, 0.40f }
        };
        add_loft_tube(out, arm, 4, 10, true);
    }
}

static void build_frost_king(hm_mesh *out) {
    const loft_ring torso[5] = {
        { hm_v3(0, 0.78f, -0.02f), 0.26f, 0.22f, 0.18f, 0.22f, 0.28f },
        { hm_v3(0, 1.10f,  0.00f), 0.34f, 0.25f, 0.22f, 0.28f, 0.36f },
        { hm_v3(0, 1.44f,  0.02f), 0.42f, 0.28f, 0.24f, 0.30f, 0.38f },
        { hm_v3(0, 1.66f,  0.02f), 0.32f, 0.22f, 0.20f, 0.38f, 0.54f },
        { hm_v3(0, 1.76f,  0.02f), 0.16f, 0.15f, 0.72f, 0.86f, 0.94f }
    };
    add_loft_tube(out, torso, 5, 12, true);
    const loft_ring cape[5] = {
        { hm_v3(0, 1.66f, -0.18f), 0.44f, 0.06f, 0.16f, 0.38f, 0.58f },
        { hm_v3(0, 1.32f, -0.28f), 0.52f, 0.06f, 0.14f, 0.34f, 0.54f },
        { hm_v3(0, 0.90f, -0.38f), 0.60f, 0.06f, 0.12f, 0.30f, 0.50f },
        { hm_v3(0, 0.46f, -0.48f), 0.66f, 0.06f, 0.10f, 0.26f, 0.46f },
        { hm_v3(0, 0.12f, -0.56f), 0.70f, 0.05f, 0.12f, 0.30f, 0.52f }
    };
    add_loft_tube(out, cape, 5, 10, true);
    add_ellipsoid(out, hm_v3(0, 1.94f, 0.05f), hm_v3(0.18f, 0.21f, 0.19f), 8, 12, 0.76f, 0.88f, 0.96f, 0.15f);
    add_ellipsoid(out, hm_v3(-0.07f, 1.96f, 0.22f), hm_v3(0.030f, 0.022f, 0.020f), 5, 6, 0.45f, 0.96f, 1.0f, 2.2f);
    add_ellipsoid(out, hm_v3( 0.07f, 1.96f, 0.22f), hm_v3(0.030f, 0.022f, 0.020f), 5, 6, 0.45f, 0.96f, 1.0f, 2.2f);

    const loft_ring band[2] = {
        { hm_v3(0, 2.08f, 0.04f), 0.20f, 0.20f, 0.86f, 0.68f, 0.22f },
        { hm_v3(0, 2.18f, 0.04f), 0.21f, 0.21f, 0.92f, 0.74f, 0.26f }
    };
    add_loft_tube(out, band, 2, 12, false);
    for (int i = 0; i < 8; i++) {
        float a = (float)i * (6.2831853f / 8.0f), sh = (i % 2 == 0) ? 0.26f : 0.16f;
        float sx = sinf(a) * 0.19f, sz = cosf(a) * 0.19f + 0.04f;
        loft_ring sp[2] = { { hm_v3(sx, 2.16f, sz), 0.032f, 0.032f, 0.92f, 0.74f, 0.26f },
                            { hm_v3(sx * 1.12f, 2.16f + sh, sz), 0.005f, 0.005f, 1.0f, 0.86f, 0.40f } };
        add_loft_tube(out, sp, 2, 5, true);
    }
    for (int i = -2; i <= 2; i++) {
        float bx = (float)i * 0.045f, bl = 0.24f - fabsf((float)i) * 0.04f;
        loft_ring ic[2] = { { hm_v3(bx, 1.80f, 0.18f), 0.022f, 0.022f, 0.78f, 0.94f, 1.0f },
                            { hm_v3(bx, 1.80f - bl, 0.19f), 0.004f, 0.004f, 0.90f, 0.98f, 1.0f } };
        add_loft_tube(out, ic, 2, 5, true);
    }
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring leg[3] = {
            { hm_v3(sx * 0.20f, 0.82f, 0.0f), 0.14f, 0.15f, 0.20f, 0.24f, 0.30f },
            { hm_v3(sx * 0.22f, 0.40f, 0.04f), 0.11f, 0.12f, 0.18f, 0.22f, 0.28f },
            { hm_v3(sx * 0.22f, 0.04f, 0.04f), 0.11f, 0.09f, 0.14f, 0.16f, 0.20f }
        };
        add_loft_tube(out, leg, 3, 8, true);
        add_ellipsoid(out, hm_v3(sx * 0.46f, 1.58f, 0.02f), hm_v3(0.18f, 0.14f, 0.18f), 6, 8, 0.82f, 0.65f, 0.24f, 0);
        loft_ring arm[3] = {
            { hm_v3(sx * 0.48f, 1.50f, 0.04f), 0.11f, 0.11f, 0.22f, 0.28f, 0.36f },
            { hm_v3(sx * 0.54f, 1.12f, 0.18f), 0.10f, 0.10f, 0.20f, 0.26f, 0.34f },
            { hm_v3(sx * 0.48f, 0.86f, 0.38f), 0.09f, 0.09f, 0.72f, 0.86f, 0.94f }
        };
        add_loft_tube(out, arm, 3, 8, true);
    }
    loft_ring sword[4] = {
        { hm_v3(0.48f, 0.86f, 0.38f), 0.025f, 0.025f, 0.86f, 0.68f, 0.22f },
        { hm_v3(0.48f, 0.94f, 0.58f), 0.16f,  0.030f, 0.86f, 0.68f, 0.22f },
        { hm_v3(0.48f, 1.28f, 1.48f), 0.055f, 0.020f, 0.55f, 0.90f, 1.00f },
        { hm_v3(0.48f, 1.44f, 1.88f), 0.008f, 0.008f, 0.80f, 0.98f, 1.00f }
    };
    add_loft_tube(out, sword, 4, 6, true);
}

static void build_draugr(hm_mesh *out) {
    const loft_ring torso[5] = {
        { hm_v3(0, 0.78f, -0.02f), 0.20f, 0.16f, 0.36f, 0.40f, 0.44f },
        { hm_v3(0, 1.08f,  0.00f), 0.26f, 0.19f, 0.46f, 0.52f, 0.56f },
        { hm_v3(0, 1.38f,  0.04f), 0.31f, 0.21f, 0.52f, 0.60f, 0.66f },
        { hm_v3(0, 1.56f,  0.06f), 0.24f, 0.17f, 0.66f, 0.74f, 0.80f },
        { hm_v3(0, 1.66f,  0.08f), 0.13f, 0.13f, 0.82f, 0.93f, 1.00f }
    };
    add_loft_tube(out, torso, 5, 10, true);
    const loft_ring cloak[4] = {
        { hm_v3(0, 1.56f, -0.14f), 0.34f, 0.05f, 0.66f, 0.74f, 0.80f },
        { hm_v3(0, 1.15f, -0.22f), 0.38f, 0.05f, 0.54f, 0.62f, 0.68f },
        { hm_v3(0, 0.70f, -0.28f), 0.40f, 0.04f, 0.44f, 0.50f, 0.56f },
        { hm_v3(0, 0.32f, -0.32f), 0.34f, 0.04f, 0.38f, 0.44f, 0.50f }
    };
    add_loft_tube(out, cloak, 4, 8, true);
    add_ellipsoid(out, hm_v3(0, 1.80f, 0.10f), hm_v3(0.16f, 0.19f, 0.17f), 8, 10, 0.82f, 0.93f, 1.00f, 0.12f);
    add_ellipsoid(out, hm_v3(-0.06f, 1.82f, 0.25f), hm_v3(0.026f, 0.020f, 0.018f), 5, 6, 0.48f, 0.90f, 1.0f, 2.0f);
    add_ellipsoid(out, hm_v3( 0.06f, 1.82f, 0.25f), hm_v3(0.026f, 0.020f, 0.018f), 5, 6, 0.48f, 0.90f, 1.0f, 2.0f);
    for (int i = -1; i <= 1; i++) {
        loft_ring ic[2] = { { hm_v3((float)i * 0.05f, 1.66f, 0.22f), 0.016f, 0.016f, 0.80f, 0.94f, 1.0f },
                            { hm_v3((float)i * 0.05f, 1.50f, 0.23f), 0.004f, 0.004f, 0.92f, 0.98f, 1.0f } };
        add_loft_tube(out, ic, 2, 5, true);
    }
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring leg[3] = {
            { hm_v3(sx * 0.16f, 0.80f, 0.0f), 0.10f, 0.11f, 0.34f, 0.39f, 0.43f },
            { hm_v3(sx * 0.17f, 0.40f, 0.04f), 0.08f, 0.09f, 0.28f, 0.32f, 0.36f },
            { hm_v3(sx * 0.17f, 0.04f, 0.06f), 0.09f, 0.07f, 0.22f, 0.25f, 0.28f }
        };
        add_loft_tube(out, leg, 3, 8, true);
        loft_ring arm[3] = {
            { hm_v3(sx * 0.34f, 1.44f, 0.06f), 0.08f, 0.08f, 0.46f, 0.52f, 0.58f },
            { hm_v3(sx * 0.36f, 1.30f, 0.34f), 0.07f, 0.07f, 0.58f, 0.68f, 0.74f },
            { hm_v3(sx * 0.32f, 1.24f, 0.64f), 0.065f, 0.065f, 0.82f, 0.93f, 1.00f }
        };
        add_loft_tube(out, arm, 3, 8, true);
    }
    loft_ring sw[3] = {
        { hm_v3(0.32f, 1.24f, 0.64f), 0.02f, 0.03f, 0.40f, 0.44f, 0.48f },
        { hm_v3(0.32f, 1.32f, 1.18f), 0.03f, 0.015f, 0.76f, 0.86f, 0.92f },
        { hm_v3(0.32f, 1.36f, 1.42f), 0.006f, 0.006f, 0.88f, 0.95f, 1.00f }
    };
    add_loft_tube(out, sw, 3, 6, true);
}

static void copy_mesh_to_skin(hm_skin_mesh *dst, const hm_mesh *src, float bone) {
    for (int i = 0; i < src->count; i++) {
        const hm_mesh_vert *v = &src->data[i];
        sm_push(dst, (hm_skin_vert){ v->px, v->py, v->pz, v->nx, v->ny, v->nz,
                                     v->r, v->g, v->b, v->emissive, bone, bone, 1.0f, 0.0f });
    }
}

static void build_wolf_skin(hm_skin_mesh *out) {
    const float gr = 0.46f, gg = 0.49f, gb = 0.54f, lt = 0.74f;
    const loft_ring body[7] = {
        { hm_v3(0, 0.72f, -0.74f), 0.10f, 0.11f, gr * 0.88f, gg * 0.88f, gb * 0.88f },
        { hm_v3(0, 0.75f, -0.54f), 0.19f, 0.21f, gr, gg, gb },
        { hm_v3(0, 0.70f, -0.22f), 0.16f, 0.18f, gr * 0.96f, gg * 0.96f, gb * 0.96f },
        { hm_v3(0, 0.73f,  0.14f), 0.21f, 0.25f, gr * 1.05f, gg * 1.05f, gb * 1.05f },
        { hm_v3(0, 0.78f,  0.44f), 0.22f, 0.24f, lt * 0.85f, lt * 0.88f, lt * 0.92f },
        { hm_v3(0, 0.86f,  0.64f), 0.15f, 0.17f, gr, gg, gb },
        { hm_v3(0, 0.92f,  0.76f), 0.12f, 0.13f, gr, gg, gb }
    };
    add_skin_loft(out, body, 7, 12, true, HM_BONE_TORSO, HM_BONE_TORSO);
    const loft_ring head[4] = {
        { hm_v3(0, 0.95f, 0.72f), 0.14f, 0.14f, gr, gg, gb },
        { hm_v3(0, 0.94f, 0.88f), 0.11f, 0.10f, gr * 1.05f, gg * 1.05f, gb * 1.05f },
        { hm_v3(0, 0.89f, 1.08f), 0.065f,0.060f,lt * 0.9f, lt * 0.92f, lt * 0.95f },
        { hm_v3(0, 0.88f, 1.18f), 0.032f,0.030f,0.12f, 0.12f, 0.14f }
    };
    add_skin_loft(out, head, 4, 10, true, HM_BONE_HEAD, HM_BONE_HEAD);
    const loft_ring tail[5] = {
        { hm_v3(0, 0.74f, -0.72f), 0.06f, 0.06f, gr, gg, gb },
        { hm_v3(0, 0.70f, -0.94f), 0.10f, 0.10f, gr * 0.9f, gg * 0.9f, gb * 0.92f },
        { hm_v3(0, 0.62f, -1.16f), 0.11f, 0.11f, gr * 0.8f, gg * 0.8f, gb * 0.84f },
        { hm_v3(0, 0.56f, -1.36f), 0.08f, 0.08f, 0.85f, 0.88f, 0.92f },
        { hm_v3(0, 0.54f, -1.48f), 0.02f, 0.02f, 0.90f, 0.92f, 0.96f }
    };
    add_skin_loft(out, tail, 5, 8, true, HM_BONE_PELVIS, HM_BONE_PELVIS);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        float fb = (s < 0) ? (float)HM_BONE_UARM_L : (float)HM_BONE_UARM_R;
        float hb = (s < 0) ? (float)HM_BONE_THIGH_L : (float)HM_BONE_THIGH_R;
        loft_ring ear[2] = { { hm_v3(sx * 0.09f, 1.04f, 0.78f), 0.042f, 0.038f, gr, gg, gb },
                             { hm_v3(sx * 0.12f, 1.22f, 0.80f), 0.008f, 0.008f, 0.24f, 0.25f, 0.28f } };
        add_skin_loft(out, ear, 2, 6, true, HM_BONE_HEAD, HM_BONE_HEAD);
        add_skin_ellipsoid(out, hm_v3(sx * 0.075f, 0.97f, 0.94f), hm_v3(0.024f, 0.020f, 0.022f), 5, 6, 1.0f, 0.76f, 0.18f, 1.5f, HM_BONE_HEAD);
        loft_ring fl[4] = {
            { hm_v3(sx * 0.16f, 0.68f, 0.36f), 0.085f, 0.095f, gr, gg, gb },
            { hm_v3(sx * 0.17f, 0.42f, 0.48f), 0.058f, 0.062f, gr * 0.92f, gg * 0.92f, gb * 0.94f },
            { hm_v3(sx * 0.17f, 0.18f, 0.62f), 0.042f, 0.044f, lt * 0.9f, lt * 0.92f, lt * 0.95f },
            { hm_v3(sx * 0.17f, 0.04f, 0.68f), 0.055f, 0.040f, 0.84f, 0.86f, 0.90f }
        };
        add_skin_loft(out, fl, 4, 8, true, fb, fb);
        loft_ring hl[4] = {
            { hm_v3(sx * 0.16f, 0.68f, -0.48f), 0.105f, 0.125f, gr, gg, gb },
            { hm_v3(sx * 0.17f, 0.44f, -0.62f), 0.068f, 0.078f, gr * 0.92f, gg * 0.92f, gb * 0.94f },
            { hm_v3(sx * 0.17f, 0.18f, -0.72f), 0.045f, 0.048f, lt * 0.9f, lt * 0.92f, lt * 0.95f },
            { hm_v3(sx * 0.17f, 0.04f, -0.68f), 0.055f, 0.040f, 0.84f, 0.86f, 0.90f }
        };
        add_skin_loft(out, hl, 4, 8, true, hb, hb);
    }
}

void hm_models_build_foe_kind(hm_skin_mesh *out, int kind, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    if (kind == 2) {
        build_wolf_skin(out);
        (void)build_wolf;
        return;
    }

    /* Exact `game/slopeFoes.ts` humanoid foes built on GPU-skinned `figures/superhero-male.glb`! */
    static const glb_look LOOK_ORC    = { 0x5b5349, 0x433d36, 0x2b221a, 0x4b3726, 0x574c42, 0x7c776e, 0x24190f, 0x7c9a52, 0xffb030, 1.8f, 1.04f, false, false, true, false };
    static const glb_look LOOK_GOBLIN = { 0x6b4c2c, 0x4d3b27, 0x2a1f15, 0x3e2a1a, 0x8a6a28, 0x7a5c44, 0x24190f, 0x93bb48, 0xff4a1c, 2.0f, 0.94f, false, true,  true, false };
    static const glb_look LOOK_YETI   = { 0xe9eef2, 0xe9eef2, 0xe9eef2, 0xe9eef2, 0xe9eef2, 0xe9eef2, 0x24190f, 0x56606c, 0xa8ecff, 2.2f, 1.14f, true,  false, false, false };
    static const glb_look LOOK_KING   = { 0x3d4652, 0x2c3138, 0x1d1f22, 0x4a3a2a, 0x2e5a7a, 0xc9a24a, 0x2a2018, 0xc8e4f2, 0x9ff0ff, 2.5f, 1.06f, false, true,  true, false };
    static const glb_look LOOK_DRAUGR = { 0x76858f, 0x5a646c, 0x3a3f44, 0x5b5650, 0xa9bac6, 0xc4d2da, 0x2a2520, 0xd8f0ff, 0x7fe3ff, 2.3f, 0.98f, false, false, true, false };

    const glb_look *lk = &LOOK_ORC;
    glb_pose_mode mode = GLB_POSE_ORC;
    if (kind == 1)      { lk = &LOOK_GOBLIN; mode = GLB_POSE_GOBLIN; }
    else if (kind == 3) { lk = &LOOK_YETI;   mode = GLB_POSE_YETI; }
    else if (kind == 4) { lk = &LOOK_KING;   mode = GLB_POSE_KING; }
    else if (kind == 5) { lk = &LOOK_DRAUGR; mode = GLB_POSE_DRAUGR; }

    if (load_glb_human_look(out, glb_path, mode, lk)) {
        float bx = lk->broad_x;
        /* Right-hand grip point in posed local space (attached to HM_BONE_FARM_R so enemies swing weapons!) */
        hm_vec3 rhand = pose_human_rest_pt(hm_v3(0.68f, 1.38f, 0.04f), mode, bx);

        if (kind == 0) {
            /* Orc: pointed ears, lower tusks (HM_BONE_HEAD) + brutal iron battle-axe (HM_BONE_FARM_R) */
            hm_vec3 sk = hex_rgb(0x6f8a4a), iv = hex_rgb(0xe8e0c8);
            for (int s = -1; s <= 1; s += 2) {
                float sf = (float)s;
                hm_vec3 e0 = pose_human_rest_pt(hm_v3(sf * 0.080f, 1.67f, -0.005f), mode, bx);
                hm_vec3 e1 = pose_human_rest_pt(hm_v3(sf * 0.195f, 1.72f, -0.045f), mode, bx);
                loft_ring ear[2] = { { e0, 0.026f, 0.022f, sk.x, sk.y, sk.z }, { e1, 0.004f, 0.004f, sk.x, sk.y, sk.z } };
                add_skin_loft(out, ear, 2, 6, true, HM_BONE_HEAD, HM_BONE_HEAD);
                hm_vec3 t0 = pose_human_rest_pt(hm_v3(sf * 0.024f, 1.595f, 0.095f), mode, bx);
                hm_vec3 t1 = pose_human_rest_pt(hm_v3(sf * 0.029f, 1.640f, 0.106f), mode, bx);
                loft_ring tusk[2] = { { t0, 0.011f, 0.011f, iv.x, iv.y, iv.z }, { t1, 0.003f, 0.003f, iv.x, iv.y, iv.z } };
                add_skin_loft(out, tusk, 2, 6, true, HM_BONE_HEAD, HM_BONE_HEAD);
            }
            loft_ring haft[2] = {
                { hm_v3(rhand.x, rhand.y - 0.18f, rhand.z - 0.05f), 0.022f, 0.022f, 0.30f, 0.20f, 0.12f },
                { hm_v3(rhand.x, rhand.y + 0.36f, rhand.z + 0.62f), 0.024f, 0.024f, 0.28f, 0.18f, 0.10f }
            };
            add_skin_loft(out, haft, 2, 6, true, HM_BONE_FARM_R, HM_BONE_FARM_R);
            add_skin_ellipsoid(out, hm_v3(rhand.x, rhand.y + 0.30f, rhand.z + 0.56f), hm_v3(0.025f, 0.16f, 0.19f),
                               6, 8, 0.36f, 0.39f, 0.43f, 0.0f, HM_BONE_FARM_R);
        } else if (kind == 1) {
            /* Goblin: long sideways ears, pointed nose (HM_BONE_HEAD) + jagged steel dagger (HM_BONE_FARM_R) */
            hm_vec3 sk = hex_rgb(0x86a83c);
            for (int s = -1; s <= 1; s += 2) {
                float sf = (float)s;
                hm_vec3 e0 = pose_human_rest_pt(hm_v3(sf * 0.075f, 1.66f, -0.01f), mode, bx);
                hm_vec3 e1 = pose_human_rest_pt(hm_v3(sf * 0.305f, 1.70f, -0.05f), mode, bx);
                loft_ring ear[2] = { { e0, 0.030f, 0.022f, sk.x, sk.y, sk.z }, { e1, 0.004f, 0.004f, sk.x, sk.y, sk.z } };
                add_skin_loft(out, ear, 2, 6, true, HM_BONE_HEAD, HM_BONE_HEAD);
            }
            hm_vec3 n0 = pose_human_rest_pt(hm_v3(0, 1.635f, 0.095f), mode, bx);
            hm_vec3 n1 = pose_human_rest_pt(hm_v3(0, 1.622f, 0.175f), mode, bx);
            loft_ring nose[2] = { { n0, 0.020f, 0.020f, sk.x, sk.y, sk.z }, { n1, 0.004f, 0.004f, sk.x, sk.y, sk.z } };
            add_skin_loft(out, nose, 2, 6, true, HM_BONE_HEAD, HM_BONE_HEAD);
            loft_ring dag[3] = {
                { hm_v3(rhand.x, rhand.y, rhand.z),         0.018f, 0.018f, 0.28f, 0.18f, 0.11f },
                { hm_v3(rhand.x, rhand.y + 0.05f, rhand.z + 0.14f), 0.034f, 0.014f, 0.62f, 0.66f, 0.72f },
                { hm_v3(rhand.x, rhand.y + 0.10f, rhand.z + 0.44f), 0.005f, 0.005f, 0.76f, 0.80f, 0.86f }
            };
            add_skin_loft(out, dag, 3, 6, true, HM_BONE_FARM_R, HM_BONE_FARM_R);
        } else if (kind == 3) {
            /* Yeti: upper ivory fangs (HM_BONE_HEAD) */
            hm_vec3 iv = hex_rgb(0xe8e0c8);
            for (int s = -1; s <= 1; s += 2) {
                hm_vec3 f0 = pose_human_rest_pt(hm_v3((float)s * 0.024f, 1.61f, 0.092f), mode, bx);
                hm_vec3 f1 = pose_human_rest_pt(hm_v3((float)s * 0.026f, 1.56f, 0.098f), mode, bx);
                loft_ring fang[2] = { { f0, 0.012f, 0.012f, iv.x, iv.y, iv.z }, { f1, 0.003f, 0.003f, iv.x, iv.y, iv.z } };
                add_skin_loft(out, fang, 2, 6, true, HM_BONE_HEAD, HM_BONE_HEAD);
            }
        } else if (kind == 4) {
            /* Frost King: gilded 8-spike crown + beard icicles (HM_BONE_HEAD) + Ice Scepter (HM_BONE_FARM_R) */
            hm_vec3 gilt = hex_rgb(0xd4a83c), ice = hex_rgb(0xcfeefa);
            hm_vec3 cb0 = pose_human_rest_pt(hm_v3(0, 1.72f, -0.01f), mode, bx);
            hm_vec3 cb1 = pose_human_rest_pt(hm_v3(0, 1.77f, -0.01f), mode, bx);
            loft_ring band[2] = { { cb0, 0.118f, 0.118f, gilt.x, gilt.y, gilt.z }, { cb1, 0.122f, 0.122f, gilt.x, gilt.y, gilt.z } };
            add_skin_loft(out, band, 2, 16, false, HM_BONE_HEAD, HM_BONE_HEAD);
            for (int i = 0; i < 8; i++) {
                float a = (float)i * (6.2831853f / 8.0f);
                float sh = (i % 2 == 0) ? 0.095f : 0.060f;
                hm_vec3 s0 = pose_human_rest_pt(hm_v3(sinf(a) * 0.116f, 1.76f, cosf(a) * 0.116f - 0.01f), mode, bx);
                hm_vec3 s1 = pose_human_rest_pt(hm_v3(sinf(a) * 0.122f, 1.76f + sh, cosf(a) * 0.122f - 0.01f), mode, bx);
                loft_ring sp[2] = { { s0, 0.016f, 0.016f, gilt.x, gilt.y, gilt.z }, { s1, 0.003f, 0.003f, gilt.x, gilt.y, gilt.z } };
                add_skin_loft(out, sp, 2, 5, true, HM_BONE_HEAD, HM_BONE_HEAD);
            }
            static const float bx_ic[4] = { -0.034f, -0.014f, 0.008f, 0.028f };
            static const float bh_ic[4] = { 0.085f, 0.115f, 0.095f, 0.075f };
            for (int i = 0; i < 4; i++) {
                hm_vec3 i0 = pose_human_rest_pt(hm_v3(bx_ic[i], 1.56f, 0.085f), mode, bx);
                hm_vec3 i1 = pose_human_rest_pt(hm_v3(bx_ic[i], 1.56f - bh_ic[i], 0.088f), mode, bx);
                loft_ring ic[2] = { { i0, 0.010f, 0.010f, ice.x, ice.y, ice.z }, { i1, 0.002f, 0.002f, ice.x, ice.y, ice.z } };
                add_skin_loft(out, ic, 2, 5, true, HM_BONE_HEAD, HM_BONE_HEAD);
            }
            loft_ring staff[2] = {
                { hm_v3(rhand.x, rhand.y - 0.72f, rhand.z + 0.04f), 0.024f, 0.024f, gilt.x * 0.75f, gilt.y * 0.75f, gilt.z * 0.75f },
                { hm_v3(rhand.x, rhand.y + 0.92f, rhand.z + 0.18f), 0.028f, 0.028f, gilt.x, gilt.y, gilt.z }
            };
            add_skin_loft(out, staff, 2, 8, true, HM_BONE_FARM_R, HM_BONE_FARM_R);
            add_skin_ellipsoid(out, hm_v3(rhand.x, rhand.y + 1.06f, rhand.z + 0.20f), hm_v3(0.085f, 0.18f, 0.085f),
                               6, 8, 0.55f, 0.92f, 1.0f, 2.8f, HM_BONE_FARM_R);
        } else if (kind == 5) {
            /* Draugr: chin icicles (HM_BONE_HEAD) + frosted Viking broadsword (HM_BONE_FARM_R) */
            hm_vec3 ice = hex_rgb(0xcfeefa);
            static const float dx_ic[4] = { -0.030f, -0.012f, 0.008f, 0.026f };
            static const float dh_ic[4] = { 0.055f, 0.080f, 0.065f, 0.050f };
            for (int i = 0; i < 4; i++) {
                hm_vec3 i0 = pose_human_rest_pt(hm_v3(dx_ic[i], 1.56f, 0.085f), mode, bx);
                hm_vec3 i1 = pose_human_rest_pt(hm_v3(dx_ic[i], 1.56f - dh_ic[i], 0.088f), mode, bx);
                loft_ring ic[2] = { { i0, 0.008f, 0.008f, ice.x, ice.y, ice.z }, { i1, 0.002f, 0.002f, ice.x, ice.y, ice.z } };
                add_skin_loft(out, ic, 2, 5, true, HM_BONE_HEAD, HM_BONE_HEAD);
            }
            loft_ring bsw[3] = {
                { hm_v3(rhand.x, rhand.y, rhand.z),                0.022f, 0.022f, 0.36f, 0.40f, 0.44f },
                { hm_v3(rhand.x, rhand.y + 0.14f, rhand.z + 0.58f), 0.036f, 0.014f, 0.68f, 0.82f, 0.90f },
                { hm_v3(rhand.x, rhand.y + 0.22f, rhand.z + 0.96f), 0.005f, 0.005f, 0.85f, 0.95f, 1.00f }
            };
            add_skin_loft(out, bsw, 3, 6, true, HM_BONE_FARM_R, HM_BONE_FARM_R);
        }
        return;
    }

    hm_mesh fb = { 0 };
    switch (kind) {
        case 0: build_orc(&fb); break;
        case 1: build_goblin_sled(&fb); break;
        case 3: build_yeti(&fb); break;
        case 4: build_frost_king(&fb); break;
        default: build_draugr(&fb); break;
    }
    copy_mesh_to_skin(out, &fb, HM_BONE_TORSO);
    hm_mesh_free(&fb);
}

void hm_models_build_npc(hm_skin_mesh *out, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    static const glb_look LOOK_VILLAGER = {
        0x5a4838, 0x3f3934, 0x2c2018, 0x614228, 0x3b4d5c, 0xa8a49c, 0x2a1d12, 0xd8a88a, 0,
        0.0f, 1.0f, false, false, true, false
    };
    if (load_glb_human_look(out, glb_path, GLB_POSE_WALKER, &LOOK_VILLAGER)) {
        return;
    }
    hm_mesh fb = { 0 };
    const loft_ring coat[5] = {
        { hm_v3(0, 0.38f, 0.0f), 0.28f, 0.24f, 0.82f, 0.82f, 0.84f },
        { hm_v3(0, 0.78f, 0.0f), 0.24f, 0.20f, 0.92f, 0.92f, 0.94f },
        { hm_v3(0, 1.16f, 0.0f), 0.28f, 0.22f, 1.00f, 1.00f, 1.00f },
        { hm_v3(0, 1.44f, 0.0f), 0.24f, 0.19f, 0.95f, 0.95f, 0.96f },
        { hm_v3(0, 1.54f, 0.0f), 0.12f, 0.12f, 0.85f, 0.76f, 0.68f }
    };
    add_loft_tube(&fb, coat, 5, 10, true);
    add_ellipsoid(&fb, hm_v3(0, 1.68f, 0.02f), hm_v3(0.14f, 0.16f, 0.15f), 8, 10, 0.86f, 0.68f, 0.56f, 0);
    add_ellipsoid(&fb, hm_v3(0, 1.80f, 0.00f), hm_v3(0.16f, 0.10f, 0.16f), 6, 10, 0.42f, 0.32f, 0.24f, 0);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring leg[2] = { { hm_v3(sx * 0.12f, 0.44f, 0), 0.09f, 0.09f, 0.24f, 0.20f, 0.17f },
                             { hm_v3(sx * 0.12f, 0.04f, 0), 0.08f, 0.09f, 0.18f, 0.14f, 0.11f } };
        add_loft_tube(&fb, leg, 2, 6, true);
        loft_ring arm[2] = { { hm_v3(sx * 0.30f, 1.38f, 0.0f), 0.08f, 0.08f, 0.90f, 0.90f, 0.92f },
                             { hm_v3(sx * 0.32f, 0.88f, 0.12f), 0.065f, 0.065f, 0.84f, 0.66f, 0.54f } };
        add_loft_tube(&fb, arm, 2, 6, true);
    }
    copy_mesh_to_skin(out, &fb, HM_BONE_TORSO);
    hm_mesh_free(&fb);
}

/* ---------------- Sculpted 3D Yeti Launch Spectacle Meshes (`slopePlane`, `slopeSaucer`, `slopeCart`, `slopeSnowman`, `slopeInvert`) ---------------- */

static void add_mesh_box(hm_mesh *m, hm_vec3 c, hm_vec3 h, float r, float g, float b, float em) {
    static const float F[6][4][3] = {
        { { -1,-1, 1 },{  1,-1, 1 },{  1, 1, 1 },{ -1, 1, 1 } },
        { {  1,-1,-1 },{ -1,-1,-1 },{ -1, 1,-1 },{  1, 1,-1 } },
        { {  1,-1, 1 },{  1,-1,-1 },{  1, 1,-1 },{  1, 1, 1 } },
        { { -1,-1,-1 },{ -1,-1, 1 },{ -1, 1, 1 },{ -1, 1,-1 } },
        { { -1, 1, 1 },{  1, 1, 1 },{  1, 1,-1 },{ -1, 1,-1 } },
        { { -1,-1,-1 },{  1,-1,-1 },{  1,-1, 1 },{ -1,-1, 1 } }
    };
    static const float N[6][3] = { {0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0} };
    for (int f = 0; f < 6; f++) {
        hm_mesh_vert v[4];
        for (int k = 0; k < 4; k++) {
            v[k] = (hm_mesh_vert){
                c.x + F[f][k][0] * h.x, c.y + F[f][k][1] * h.y, c.z + F[f][k][2] * h.z,
                N[f][0], N[f][1], N[f][2], r, g, b, em
            };
        }
        m_push(m, v[0]); m_push(m, v[1]); m_push(m, v[2]);
        m_push(m, v[0]); m_push(m, v[2]); m_push(m, v[3]);
    }
}

static void append_proc_to_mesh(hm_mesh *out, const hm_proc_geom *g,
                                float sx, float sy, float sz,
                                float ox, float oy, float oz) {
    for (int i = 0; i < g->count; i++) {
        const hm_proc_vert *v = &g->data[i];
        hm_mesh_vert mv = {
            v->px * sx + ox, v->py * sy + oy, v->pz * sz + oz,
            v->nx, v->ny, v->nz,
            v->r, v->g, v->b, v->emissive
        };
        m_push(out, mv);
    }
}

static void append_proc_to_skin(hm_skin_mesh *out, const hm_proc_geom *g,
                                int bone, float extra_emissive) {
    for (int i = 0; i < g->count; i++) {
        const hm_proc_vert *v = &g->data[i];
        hm_skin_vert sv = {
            v->px, v->py, v->pz,
            v->nx, v->ny, v->nz,
            v->r, v->g, v->b, v->emissive + extra_emissive,
            (float)bone, (float)bone, 1.0f, 0.0f
        };
        sm_push(out, sv);
    }
}

void hm_models_build_spectacle(hm_mesh *out, int kind) {
    memset(out, 0, sizeof(*out));
    hm_proc_geom pg;
    hm_pg_init(&pg);
    if (kind == 0) {
        /* 0: High-Wing Cessna Airplane (`hm_proc_build_plane`, exact match to `slopePlane.ts`) */
        hm_proc_build_plane(&pg);
        append_proc_to_mesh(out, &pg, 0.62f, 0.62f, 0.62f, 0.0f, 0.0f, 0.0f);
    } else if (kind == 1) {
        /* 1: Metallic UFO Flying Saucer (`hm_proc_build_saucer`, exact match to `slopeSaucer.ts`) */
        hm_proc_build_saucer(&pg);
        append_proc_to_mesh(out, &pg, 0.42f, 0.42f, 0.42f, 0.0f, 0.0f, 0.0f);
    } else if (kind == 2) {
        /* 2: Red Rocket Cart (`hm_proc_build_rocket_cart`, exact match to `slopeCart.ts`) */
        hm_proc_build_rocket_cart(3, &pg);
        append_proc_to_mesh(out, &pg, 2.0f, 1.0f, 2.4f, 0.0f, 0.42f, 0.0f);
    } else if (kind == 3) {
        /* 3: Giant Snowman (`hm_proc_build_snowman`, exact match to `slopeSnowman.ts`) */
        hm_proc_build_snowman(42u, &pg);
        append_proc_to_mesh(out, &pg, 0.28f, 0.28f, 0.28f, 0.0f, 0.0f, 0.0f);
    } else if (kind == 4) {
        /* 4: Glacial Crystal Catapult / Launch Tower (`slopeInvert.ts`) */
        add_mesh_box(out, hm_v3(0, 0.35f, 0), hm_v3(1.6f, 0.32f, 2.2f), 0.36f, 0.24f, 0.14f, 0.0f);
        add_mesh_box(out, hm_v3(0, 1.65f, 0.65f), hm_v3(0.28f, 1.55f, 0.35f), 0.42f, 0.82f, 1.0f, 1.4f);
        add_ellipsoid(out, hm_v3(0, 3.25f, 0.75f), hm_v3(0.65f, 0.65f, 0.65f), 8, 12, 0.55f, 0.94f, 1.0f, 2.2f);
    } else {
        /* 5: Shared Frost-Shattered Avalanche Boulder (`hm_proc_build_boulder`) */
        hm_proc_build_boulder(0x524F4C4Cu, &pg);
        append_proc_to_mesh(out, &pg, 1.65f, 1.65f, 1.65f, 0.0f, 1.4f, 0.0f);
    }
    hm_pg_free(&pg);
}

/* ---------------- 60 m Crystalline Ice Ski-Jump Tower & In-Run (`hm_proc_build_ice_jump`) ---------------- */

void hm_models_build_ice_jump(hm_mesh *out) {
    memset(out, 0, sizeof(*out));
    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_ice_jump(58.0f, 1u, &pg);
    append_proc_to_mesh(out, &pg, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f);
    hm_pg_free(&pg);
}

/* ---------------- Sculpted 16-Gore Striped Alpine Parachute (`hm_proc_build_parachute`) ---------------- */

void hm_models_build_parachute(hm_mesh *out) {
    memset(out, 0, sizeof(*out));
    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_parachute(&pg);
    const float rad = 3.4f, deep = 2.6f, top_y = 5.4f;
    append_proc_to_mesh(out, &pg, rad, deep, rad, 0.0f, top_y - deep, 0.0f);
    hm_pg_free(&pg);

    /* 8 taut rigging suspension cords converging from canopy skirt down to rider's shoulder harness (y=1.45) */
    float rim_r = sinf(1.18f) * rad;
    float rim_y = top_y - deep + cosf(1.18f) * deep;
    for (int i = 0; i < 8; i++) {
        float a = (float)i * (6.2831853f / 8.0f);
        hm_vec3 top = hm_v3(cosf(a) * rim_r, rim_y, sinf(a) * rim_r);
        hm_vec3 bot = hm_v3(cosf(a) * 0.24f, 1.45f, sinf(a) * 0.14f);
        loft_ring cord[2] = {
            { bot, 0.016f, 0.016f, 0.18f, 0.18f, 0.20f },
            { top, 0.014f, 0.014f, 0.22f, 0.22f, 0.25f }
        };
        add_loft_tube(out, cord, 2, 4, false);
    }
}

/* ---------------- Playable Red Rocket Sled Cart (`hm_proc_build_rocket_cart`) ---------------- */

void hm_models_build_rocket_cart(hm_mesh *out) {
    memset(out, 0, sizeof(*out));
    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_rocket_cart(1, &pg);
    append_proc_to_mesh(out, &pg, 2.0f, 1.0f, 2.4f, 0.0f, 0.42f, 0.0f);
    hm_pg_reset(&pg);
    hm_proc_build_rocket_cart(2, &pg);
    append_proc_to_mesh(out, &pg, 1.2f, 1.2f, 1.2f, 0.0f, 0.62f, -1.08f);
    hm_pg_free(&pg);
}

/* ---------------- Hooded & Robed Dungeon Folk (`hm_proc_build_folk`: Hermit, Captive, Tomb Spirit) ---------------- */

void hm_models_build_folk(hm_skin_mesh *out, int pose_kind) {
    memset(out, 0, sizeof(*out));
    /* pose_kind: 0=Seated Hermit (0x3d4a3a robe, 0x7a3328 hood), 1=Kneeling Captive (0x6c675c), 2=Tomb Spirit (glowing frost) */
    hm_proc_folk_desc fd;
    memset(&fd, 0, sizeof(fd));
    fd.pose = (pose_kind == 0) ? HM_FOLK_SIT : (pose_kind == 1 ? HM_FOLK_KNEEL : HM_FOLK_STAND);
    fd.part_mask = 3;
    if (pose_kind == 0) {
        fd.robe_r = 0.24f; fd.robe_g = 0.29f; fd.robe_b = 0.23f;
        fd.hood_r = 0.48f; fd.hood_g = 0.20f; fd.hood_b = 0.16f;
        fd.skin_r = 0.73f; fd.skin_g = 0.55f; fd.skin_b = 0.44f;
    } else if (pose_kind == 1) {
        fd.robe_r = 0.42f; fd.robe_g = 0.40f; fd.robe_b = 0.36f;
        fd.hood_r = 0.35f; fd.hood_g = 0.33f; fd.hood_b = 0.30f;
        fd.skin_r = 0.78f; fd.skin_g = 0.63f; fd.skin_b = 0.53f;
    } else {
        fd.robe_r = 0.68f; fd.robe_g = 0.88f; fd.robe_b = 0.98f;
        fd.hood_r = 0.56f; fd.hood_g = 0.78f; fd.hood_b = 0.94f;
        fd.skin_r = 0.78f; fd.skin_g = 0.94f; fd.skin_b = 1.00f;
    }
    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_folk(&fd, &pg);
    append_proc_to_skin(out, &pg, HM_BONE_TORSO, (pose_kind == 2) ? 0.75f : 0.0f);
    hm_pg_free(&pg);
}
