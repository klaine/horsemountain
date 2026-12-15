#include "hm_proc_mesh.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

float hm_proc_smooth(float x) {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    return x * x * (3.0f - 2.0f * x);
}

static float proc_hash2i(int ix, int iz, int seed) {
    uint32_t h = (uint32_t)ix * 374761393u + (uint32_t)iz * 668265263u + (uint32_t)seed * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return (float)(h & 0xFFFFFFu) / 16777216.0f;
}

float hm_proc_vnoise2(float x, float z, int seed) {
    int ix = (int)floorf(x), iz = (int)floorf(z);
    float fx = x - (float)ix, fz = z - (float)iz;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uz = fz * fz * (3.0f - 2.0f * fz);
    float a = proc_hash2i(ix, iz, seed);
    float b = proc_hash2i(ix + 1, iz, seed);
    float c = proc_hash2i(ix, iz + 1, seed);
    float d = proc_hash2i(ix + 1, iz + 1, seed);
    return a + (b - a) * ux + (c - a) * uz + (a - b - c + d) * ux * uz;
}

float hm_proc_fbm2(float x, float z, int octaves) {
    float v = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int i = 0; i < octaves; i++) {
        v += amp * hm_proc_vnoise2(x, z, 11 + i * 31);
        norm += amp;
        x *= 2.03f;
        z *= 2.03f;
        amp *= 0.5f;
    }
    return norm > 0.0f ? (v / norm) : 0.0f;
}

void hm_pg_init(hm_proc_geom *g) {
    g->data = NULL;
    g->count = 0;
    g->cap = 0;
}

void hm_pg_reset(hm_proc_geom *g) {
    g->count = 0;
}

void hm_pg_free(hm_proc_geom *g) {
    if (!g) return;
    free(g->data);
    g->data = NULL;
    g->count = 0;
    g->cap = 0;
}

void hm_pg_push(hm_proc_geom *g, hm_proc_vert v) {
    if (g->count >= g->cap) {
        int32_t next = g->cap ? g->cap * 2 : 1024;
        hm_proc_vert *arr = (hm_proc_vert *)realloc(g->data, (size_t)next * sizeof(hm_proc_vert));
        if (!arr) return;
        g->data = arr;
        g->cap = next;
    }
    g->data[g->count++] = v;
}

void hm_pt_init(hm_proc_tree_out *t) {
    hm_pg_init(&t->wood);
    t->cards = NULL;
    t->card_count = 0;
    t->card_cap = 0;
}

void hm_pt_reset(hm_proc_tree_out *t) {
    hm_pg_reset(&t->wood);
    t->card_count = 0;
}

void hm_pt_free(hm_proc_tree_out *t) {
    if (!t) return;
    hm_pg_free(&t->wood);
    free(t->cards);
    t->cards = NULL;
    t->card_count = 0;
    t->card_cap = 0;
}

void hm_pt_push_card(hm_proc_tree_out *t, hm_proc_card c) {
    if (t->card_count >= t->card_cap) {
        int32_t next = t->card_cap ? t->card_cap * 2 : 256;
        hm_proc_card *arr = (hm_proc_card *)realloc(t->cards, (size_t)next * sizeof(hm_proc_card));
        if (!arr) return;
        t->cards = arr;
        t->card_cap = next;
    }
    t->cards[t->card_count++] = c;
}

void hm_pg_tri(hm_proc_geom *g, hm_vec3 a, hm_vec3 b, hm_vec3 c,
               float r, float gr, float bl, float emissive, float open, hm_proc_mat mat) {
    hm_vec3 e1 = hm_v3_sub(b, a);
    hm_vec3 e2 = hm_v3_sub(c, a);
    hm_vec3 n = hm_v3_norm(hm_v3_cross(e1, e2));
    /* Planar world-metre UVs aligned with triangle edge e1 so stone/wood/plaster textures tile naturally */
    float len1 = hm_v3_len(e1);
    hm_vec3 u_axis = len1 > 1e-4f ? hm_v3_scale(e1, 1.0f / len1) : hm_v3(1, 0, 0);
    hm_vec3 v_axis = hm_v3_norm(hm_v3_cross(n, u_axis));
    float uv_scale = 0.5f;
    float ua = 0.0f, va = 0.0f;
    float ub = len1 * uv_scale, vb = 0.0f;
    float uc = hm_v3_dot(e2, u_axis) * uv_scale;
    float vc = hm_v3_dot(e2, v_axis) * uv_scale;
    float mid = (float)mat;
    hm_pg_push(g, (hm_proc_vert){ a.x, a.y, a.z, n.x, n.y, n.z, ua, va, r, gr, bl, emissive, open, mid });
    hm_pg_push(g, (hm_proc_vert){ b.x, b.y, b.z, n.x, n.y, n.z, ub, vb, r, gr, bl, emissive, open, mid });
    hm_pg_push(g, (hm_proc_vert){ c.x, c.y, c.z, n.x, n.y, n.z, uc, vc, r, gr, bl, emissive, open, mid });
}

void hm_pg_tri_uv(hm_proc_geom *g,
                  hm_vec3 a, hm_vec3 na, float ua, float va, float ra, float ga, float ba, float oa,
                  hm_vec3 b, hm_vec3 nb, float ub, float vb, float rb, float gb, float bb, float ob,
                  hm_vec3 c, hm_vec3 nc, float uc, float vc, float rc, float gc, float bc, float oc,
                  float emissive, hm_proc_mat mat) {
    float mid = (float)mat;
    hm_pg_push(g, (hm_proc_vert){ a.x, a.y, a.z, na.x, na.y, na.z, ua, va, ra, ga, ba, emissive, oa, mid });
    hm_pg_push(g, (hm_proc_vert){ b.x, b.y, b.z, nb.x, nb.y, nb.z, ub, vb, rb, gb, bb, emissive, ob, mid });
    hm_pg_push(g, (hm_proc_vert){ c.x, c.y, c.z, nc.x, nc.y, nc.z, uc, vc, rc, gc, bc, emissive, oc, mid });
}

void hm_pg_quad_uv(hm_proc_geom *g, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                   float u0, float v0, float u1, float v1,
                   float r, float gr, float bl, float emissive, float open, hm_proc_mat mat) {
    hm_vec3 n = hm_v3_norm(hm_v3_cross(hm_v3_sub(b, a), hm_v3_sub(c, a)));
    float mid = (float)mat;
    hm_proc_vert va = { a.x, a.y, a.z, n.x, n.y, n.z, u0, v0, r, gr, bl, emissive, open, mid };
    hm_proc_vert vb = { b.x, b.y, b.z, n.x, n.y, n.z, u1, v0, r, gr, bl, emissive, open, mid };
    hm_proc_vert vc = { c.x, c.y, c.z, n.x, n.y, n.z, u1, v1, r, gr, bl, emissive, open, mid };
    hm_proc_vert vd = { d.x, d.y, d.z, n.x, n.y, n.z, u0, v1, r, gr, bl, emissive, open, mid };
    hm_pg_push(g, va); hm_pg_push(g, vb); hm_pg_push(g, vc);
    hm_pg_push(g, va); hm_pg_push(g, vc); hm_pg_push(g, vd);
}

void hm_pg_quad(hm_proc_geom *g, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                float r, float gr, float bl, float emissive, float open, hm_proc_mat mat) {
    float wu = hm_v3_len(hm_v3_sub(b, a)) * 0.5f;
    float wv = hm_v3_len(hm_v3_sub(d, a)) * 0.5f;
    hm_pg_quad_uv(g, a, b, c, d, 0.0f, 0.0f, wu, wv, r, gr, bl, emissive, open, mat);
}

void hm_pg_box_xform(hm_proc_geom *g, hm_vec3 origin, float yaw,
                     float cx, float cy, float cz,
                     float sx, float sy, float sz,
                     float r, float gr, float bl, float emissive, float open, hm_proc_mat mat) {
    float co = cosf(yaw), si = sinf(yaw);
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    static const float faces[6][4][3] = {
        { { -1, -1,  1 }, {  1, -1,  1 }, {  1,  1,  1 }, { -1,  1,  1 } },
        { {  1, -1, -1 }, { -1, -1, -1 }, { -1,  1, -1 }, {  1,  1, -1 } },
        { {  1, -1,  1 }, {  1, -1, -1 }, {  1,  1, -1 }, {  1,  1,  1 } },
        { { -1, -1, -1 }, { -1, -1,  1 }, { -1,  1,  1 }, { -1,  1, -1 } },
        { { -1,  1,  1 }, {  1,  1,  1 }, {  1,  1, -1 }, { -1,  1, -1 } },
        { { -1, -1, -1 }, {  1, -1, -1 }, {  1, -1,  1 }, { -1, -1,  1 } }
    };
    for (int f = 0; f < 6; f++) {
        hm_vec3 pts[4];
        for (int k = 0; k < 4; k++) {
            float lx = cx + faces[f][k][0] * hx;
            float ly = cy + faces[f][k][1] * hy;
            float lz = cz + faces[f][k][2] * hz;
            pts[k] = hm_v3(origin.x + lx * co + lz * si,
                           origin.y + ly,
                           origin.z - lx * si + lz * co);
        }
        hm_pg_quad(g, pts[0], pts[1], pts[2], pts[3], r, gr, bl, emissive, open, mat);
    }
}

void hm_pg_flame_pyramid(hm_proc_geom *g, float fx, float fy, float fz, float scale) {
    float r_out = 0.13f * scale, h_out = 0.44f * scale;
    float r_in  = 0.065f * scale, h_in = 0.28f * scale;
    hm_vec3 b0 = hm_v3(fx - r_out, fy, fz), b1 = hm_v3(fx, fy, fz + r_out);
    hm_vec3 b2 = hm_v3(fx + r_out, fy, fz), b3 = hm_v3(fx, fy, fz - r_out);
    hm_vec3 tip = hm_v3(fx, fy + h_out, fz);
    hm_pg_tri(g, b0, b1, tip, 1.0f, 0.54f, 0.14f, 1.85f, 0.0f, HM_MAT_FLAME);
    hm_pg_tri(g, b1, b2, tip, 1.0f, 0.54f, 0.14f, 1.85f, 0.0f, HM_MAT_FLAME);
    hm_pg_tri(g, b2, b3, tip, 1.0f, 0.54f, 0.14f, 1.85f, 0.0f, HM_MAT_FLAME);
    hm_pg_tri(g, b3, b0, tip, 1.0f, 0.54f, 0.14f, 1.85f, 0.0f, HM_MAT_FLAME);
    hm_vec3 i0 = hm_v3(fx - r_in, fy + 0.03f, fz), i1 = hm_v3(fx, fy + 0.03f, fz + r_in);
    hm_vec3 i2 = hm_v3(fx + r_in, fy + 0.03f, fz), i3 = hm_v3(fx, fy + 0.03f, fz - r_in);
    hm_vec3 itip = hm_v3(fx, fy + h_in, fz);
    hm_pg_tri(g, i0, i1, itip, 1.0f, 0.94f, 0.62f, 2.60f, 0.0f, HM_MAT_FLAME);
    hm_pg_tri(g, i1, i2, itip, 1.0f, 0.94f, 0.62f, 2.60f, 0.0f, HM_MAT_FLAME);
    hm_pg_tri(g, i2, i3, itip, 1.0f, 0.94f, 0.62f, 2.60f, 0.0f, HM_MAT_FLAME);
    hm_pg_tri(g, i3, i0, itip, 1.0f, 0.94f, 0.62f, 2.60f, 0.0f, HM_MAT_FLAME);
}
