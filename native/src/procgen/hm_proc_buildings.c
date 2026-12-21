#include "hm_proc_buildings.h"

#include <math.h>
#include <stdbool.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Exact `turnedPoint` basis matching `game/slopeVillage.ts`. */
static inline hm_vec3 house_pt(hm_vec3 origin, float turn, float lx, float ly, float lz) {
    float fx = cosf(turn), fz = sinf(turn);
    return hm_v3(origin.x + fz * lx + fx * lz, origin.y + ly, origin.z - fx * lx + fz * lz);
}

static void h_box(hm_proc_geom *g, hm_vec3 orig, float turn,
                  float cx, float cy, float cz,
                  float sx, float sy, float sz,
                  float r, float gr, float bl, float emissive, float open, hm_proc_mat mat) {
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
            pts[k] = house_pt(orig, turn, lx, ly, lz);
        }
        hm_pg_quad(g, pts[0], pts[1], pts[2], pts[3], r, gr, bl, emissive, open, mat);
    }
}

static void h_stick(hm_proc_geom *g, hm_vec3 orig, float turn,
                    hm_vec3 a_loc, hm_vec3 b_loc,
                    float thick_u, float thick_v,
                    float r, float gr, float bl, float open, hm_proc_mat mat) {
    hm_vec3 d = hm_v3_sub(b_loc, a_loc);
    float len = hm_v3_len(d);
    if (len < 1e-4f) return;
    hm_vec3 dir = hm_v3_scale(d, 1.0f / len);
    hm_vec3 ref = (fabsf(dir.z) < 0.7f) ? hm_v3(0.0f, 0.0f, 1.0f) : hm_v3(1.0f, 0.0f, 0.0f);
    hm_vec3 u = hm_v3_norm(hm_v3_cross(ref, dir));
    hm_vec3 v = hm_v3_norm(hm_v3_cross(dir, u));
    float hu = thick_u * 0.5f, hv = thick_v * 0.5f;

    hm_vec3 c[8];
    for (int e = 0; e < 2; e++) {
        hm_vec3 base = (e == 0) ? a_loc : b_loc;
        static const float sq[4][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1} };
        for (int k = 0; k < 4; k++) {
            hm_vec3 lp = hm_v3_add(base, hm_v3_add(hm_v3_scale(u, sq[k][0] * hu),
                                                   hm_v3_scale(v, sq[k][1] * hv)));
            c[e * 4 + k] = house_pt(orig, turn, lp.x, lp.y, lp.z);
        }
    }
    hm_pg_quad(g, c[0], c[3], c[2], c[1], r, gr, bl, 0.0f, open, mat);
    hm_pg_quad(g, c[4], c[5], c[6], c[7], r, gr, bl, 0.0f, open, mat);
    hm_pg_quad(g, c[0], c[1], c[5], c[4], r, gr, bl, 0.0f, open, mat);
    hm_pg_quad(g, c[1], c[2], c[6], c[5], r, gr, bl, 0.0f, open, mat);
    hm_pg_quad(g, c[2], c[3], c[7], c[6], r, gr, bl, 0.0f, open, mat);
    hm_pg_quad(g, c[3], c[0], c[4], c[7], r, gr, bl, 0.0f, open, mat);
}

static void h_wall_box(hm_proc_geom *g, hm_vec3 orig, float turn,
                       int face, float plane_pos,
                       float s0, float s1, float y0, float y1, float out0, float out1,
                       float r, float gr, float bl, float emissive, float open, hm_proc_mat mat) {
    float cs = (s0 + s1) * 0.5f, cy = (y0 + y1) * 0.5f, co = plane_pos + (out0 + out1) * 0.5f;
    float ws = fabsf(s1 - s0), wy = fabsf(y1 - y0), wo = fabsf(out1 - out0);
    if (ws < 1e-4f || wy < 1e-4f || wo < 1e-4f) return;
    if (face == 0)      h_box(g, orig, turn,  cs, cy,  co, ws, wy, wo, r, gr, bl, emissive, open, mat);
    else if (face == 1) h_box(g, orig, turn, -cs, cy, -co, ws, wy, wo, r, gr, bl, emissive, open, mat);
    else if (face == 2) h_box(g, orig, turn,  co, cy, -cs, wo, wy, ws, r, gr, bl, emissive, open, mat);
    else                h_box(g, orig, turn, -co, cy,  cs, wo, wy, ws, r, gr, bl, emissive, open, mat);
}

static void h_window(hm_proc_geom *g, hm_vec3 orig, float turn,
                     int face, float plane_pos,
                     float s0, float s1, float y0, float y1,
                     int cols, int rows, bool lit,
                     float fr, float fg, float fb,
                     bool shutters, float sr, float sg, float sb,
                     bool wooden_trim) {
    float ww = s1 - s0, wh = y1 - y0;
    if (lit) {
        h_wall_box(g, orig, turn, face, plane_pos, s0 + 0.04f, s1 - 0.04f, y0 + 0.04f, y1 - 0.04f,
                   -0.02f, 0.015f, 1.0f, 0.78f, 0.36f, 0.85f, 0.0f, HM_MAT_WINDOW);
    } else {
        h_wall_box(g, orig, turn, face, plane_pos, s0 + 0.04f, s1 - 0.04f, y0 + 0.04f, y1 - 0.04f,
                   -0.02f, 0.015f, 0.06f, 0.09f, 0.19f, 0.0f, 0.0f, HM_MAT_GLASS);
    }
    h_wall_box(g, orig, turn, face, plane_pos, s0, s0 + 0.06f, y0, y1, -0.01f, 0.04f, fr, fg, fb, 0.0f, 0.0f, HM_MAT_WOOD);
    h_wall_box(g, orig, turn, face, plane_pos, s1 - 0.06f, s1, y0, y1, -0.01f, 0.04f, fr, fg, fb, 0.0f, 0.0f, HM_MAT_WOOD);
    h_wall_box(g, orig, turn, face, plane_pos, s0, s1, y0, y0 + 0.06f, -0.01f, 0.04f, fr, fg, fb, 0.0f, 0.0f, HM_MAT_WOOD);
    h_wall_box(g, orig, turn, face, plane_pos, s0, s1, y1 - 0.06f, y1, -0.01f, 0.04f, fr, fg, fb, 0.0f, 0.0f, HM_MAT_WOOD);
    for (int c = 1; c < cols; c++) {
        float sc = s0 + ww * ((float)c / (float)cols);
        h_wall_box(g, orig, turn, face, plane_pos, sc - 0.02f, sc + 0.02f, y0 + 0.05f, y1 - 0.05f,
                   0.005f, 0.038f, fr, fg, fb, 0.0f, 0.0f, HM_MAT_WOOD);
    }
    for (int r = 1; r < rows; r++) {
        float yr = y0 + wh * ((float)r / (float)rows);
        h_wall_box(g, orig, turn, face, plane_pos, s0 + 0.05f, s1 - 0.05f, yr - 0.02f, yr + 0.02f,
                   0.005f, 0.038f, fr, fg, fb, 0.0f, 0.0f, HM_MAT_WOOD);
    }
    if (wooden_trim) {
        h_wall_box(g, orig, turn, face, plane_pos, s0 - 0.12f, s0, y0 - 0.04f, y1 + 0.04f, 0.0f, 0.06f, fr, fg, fb, 0.0f, 1.0f, HM_MAT_WOOD);
        h_wall_box(g, orig, turn, face, plane_pos, s1, s1 + 0.12f, y0 - 0.04f, y1 + 0.04f, 0.0f, 0.06f, fr, fg, fb, 0.0f, 1.0f, HM_MAT_WOOD);
        h_wall_box(g, orig, turn, face, plane_pos, s0 - 0.19f, s1 + 0.19f, y0 - 0.09f, y0, 0.0f, 0.11f, fr, fg, fb, 0.0f, 1.0f, HM_MAT_WOOD);
        h_wall_box(g, orig, turn, face, plane_pos, s0 - 0.16f, s1 + 0.16f, y1 + 0.04f, y1 + 0.20f, 0.0f, 0.07f, fr, fg, fb, 0.0f, 1.0f, HM_MAT_WOOD);
        h_wall_box(g, orig, turn, face, plane_pos, s0 - 0.23f, s1 + 0.23f, y1 + 0.20f, y1 + 0.28f, 0.0f, 0.14f, fr, fg, fb, 0.0f, 1.0f, HM_MAT_WOOD);
    } else if (shutters) {
        float sw = fminf(0.38f, ww * 0.44f);
        h_wall_box(g, orig, turn, face, plane_pos, s0 - sw - 0.02f, s0 - 0.02f, y0, y1, 0.01f, 0.045f, sr, sg, sb, 0.0f, 1.0f, HM_MAT_WOOD);
        h_wall_box(g, orig, turn, face, plane_pos, s1 + 0.02f, s1 + sw + 0.02f, y0, y1, 0.01f, 0.045f, sr, sg, sb, 0.0f, 1.0f, HM_MAT_WOOD);
    }
}

void hm_proc_build_house(const hm_proc_house_desc *h, hm_proc_geom *out) {
    if (!h || !out) return;

    static const float SHUTTERS[4][3] = {
        { 0.16f, 0.28f, 0.20f }, { 0.20f, 0.26f, 0.36f },
        { 0.36f, 0.14f, 0.11f }, { 0.30f, 0.24f, 0.14f }
    };
    static const float ROOF_TONES[4][3] = {
        { 0.14f, 0.14f, 0.16f }, { 0.19f, 0.20f, 0.21f },
        { 0.26f, 0.28f, 0.30f }, { 0.30f, 0.19f, 0.15f }
    };

    hm_vec3 orig = hm_v3(h->x, h->y, h->z);
    float hw = h->w * 0.5f, hd = h->d * 0.5f;
    uint32_t hseed = h->seed ? h->seed : 17u;
    float drop = fmaxf(0.8f, h->drop);

    const float stone_r = 0.53f, stone_g = 0.52f, stone_b = 0.50f;
    const float oak_r   = 0.17f, oak_g   = 0.11f, oak_b   = 0.07f;
    const float cream_r = 0.74f, cream_g = 0.72f, cream_b = 0.66f;
    const float tile_r  = 0.32f, tile_g  = 0.21f, tile_b  = 0.16f;
    const float snow_r  = 0.90f, snow_g  = 0.93f, snow_b  = 0.97f;
    const float *shut   = SHUTTERS[(hseed >> 3) & 3];
    const float *rtone  = ROOF_TONES[(hseed >> 5) & 3];

    if (h->style == HM_PROC_STYLE_CHAPEL) {
        float H = h->heights[0] > 3.0f ? h->heights[0] : 6.8f;
        float plinth_h = drop + 0.35f;
        h_box(out, orig, h->turn, 0.0f, -drop + plinth_h * 0.5f, 0.0f,
              h->w + 0.24f, plinth_h, h->d + 0.24f, stone_r * 0.86f, stone_g * 0.86f, stone_b * 0.86f, 0.0f, 1.0f, HM_MAT_STONE);
        h_box(out, orig, h->turn, 0.0f, H * 0.5f, 0.0f,
              h->w, H, h->d, 0.66f, 0.65f, 0.61f, 0.0f, 1.0f, HM_MAT_STONE);
        h_box(out, orig, h->turn, 0.0f, H - 0.1f, 0.0f,
              h->w + 0.22f, 0.20f, h->d + 0.22f, stone_r, stone_g, stone_b, 0.0f, 1.0f, HM_MAT_STONE);
        /* Buttresses along nave sides */
        for (int b = 0; b <= 3; b++) {
            float sx = -hw + 0.25f + (h->w - 0.5f) * ((float)b / 3.0f);
            h_wall_box(out, orig, h->turn, 0, hd, sx - 0.22f, sx + 0.22f, 0.0f, H * 0.72f, 0.0f, 0.36f, stone_r * 0.92f, stone_g * 0.92f, stone_b * 0.92f, 0.0f, 1.0f, HM_MAT_STONE);
            h_wall_box(out, orig, h->turn, 1, hd, sx - 0.22f, sx + 0.22f, 0.0f, H * 0.72f, 0.0f, 0.36f, stone_r * 0.92f, stone_g * 0.92f, stone_b * 0.92f, 0.0f, 1.0f, HM_MAT_STONE);
        }
        /* Nave lancet windows along front & back */
        for (int b = 0; b < 3; b++) {
            float sx = -hw * 0.45f + (float)b * (hw * 0.45f);
            bool lit = (b == 1);
            h_wall_box(out, orig, h->turn, 0, hd, sx - 0.28f, sx + 0.28f, 1.8f, H - 1.4f, -0.02f, 0.04f,
                       lit ? 0.95f : 0.06f, lit ? 0.74f : 0.09f, lit ? 0.32f : 0.18f,
                       lit ? 0.75f : 0.0f, 0.0f, lit ? HM_MAT_WINDOW : HM_MAT_GLASS);
            h_wall_box(out, orig, h->turn, 1, hd, sx - 0.28f, sx + 0.28f, 1.8f, H - 1.4f, -0.02f, 0.04f,
                       0.06f, 0.09f, 0.18f, 0.0f, 0.0f, HM_MAT_GLASS);
        }
        /* Front arched chapel portal */
        h_wall_box(out, orig, h->turn, 0, hd, -0.7f, 0.7f, 0.0f, 2.7f, -0.02f, 0.10f, stone_r, stone_g, stone_b, 0.0f, 1.0f, HM_MAT_STONE);
        h_wall_box(out, orig, h->turn, 0, hd, -0.52f, 0.52f, 0.1f, 2.5f, 0.02f, 0.12f, 0.22f, 0.14f, 0.08f, 0.0f, 0.0f, HM_MAT_WOOD);
        /* Steep tiled nave roof + snow cap */
        float pitch = tanf(55.0f * ((float)M_PI / 180.0f)), eave = 0.40f;
        float rise = (hd + eave) * pitch, r_top = H - eave * pitch + rise;
        float ex = hw + 0.30f, ez = hd + eave;
        hm_vec3 rp[6] = {
            house_pt(orig, h->turn, -ex, H - eave * pitch,  ez),
            house_pt(orig, h->turn,  ex, H - eave * pitch,  ez),
            house_pt(orig, h->turn, -ex, H - eave * pitch, -ez),
            house_pt(orig, h->turn,  ex, H - eave * pitch, -ez),
            house_pt(orig, h->turn, -ex, r_top, 0.0f),
            house_pt(orig, h->turn,  ex, r_top, 0.0f)
        };
        hm_pg_quad(out, rp[0], rp[1], rp[5], rp[4], tile_r, tile_g, tile_b, 0.0f, 1.0f, HM_MAT_TILE);
        hm_pg_quad(out, rp[3], rp[2], rp[4], rp[5], tile_r, tile_g, tile_b, 0.0f, 1.0f, HM_MAT_TILE);
        hm_pg_tri(out, rp[2], rp[0], rp[4], 0.66f, 0.65f, 0.61f, 0.0f, 1.0f, HM_MAT_STONE);
        hm_pg_tri(out, rp[1], rp[3], rp[5], 0.66f, 0.65f, 0.61f, 0.0f, 1.0f, HM_MAT_STONE);
        hm_vec3 sp[6] = {
            house_pt(orig, h->turn, -ex + 0.18f, H - eave * 0.45f * pitch + 0.08f,  ez * 0.85f),
            house_pt(orig, h->turn,  ex - 0.18f, H - eave * 0.45f * pitch + 0.08f,  ez * 0.85f),
            house_pt(orig, h->turn, -ex + 0.18f, H - eave * 0.45f * pitch + 0.08f, -ez * 0.85f),
            house_pt(orig, h->turn,  ex - 0.18f, H - eave * 0.45f * pitch + 0.08f, -ez * 0.85f),
            house_pt(orig, h->turn, -ex + 0.18f, r_top + 0.09f, 0.0f),
            house_pt(orig, h->turn,  ex - 0.18f, r_top + 0.09f, 0.0f)
        };
        hm_pg_quad(out, sp[0], sp[1], sp[5], sp[4], snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        hm_pg_quad(out, sp[3], sp[2], sp[4], sp[5], snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        /* Choir apse & stone bell tower + slate spire + cross */
        float choir_d = h->chapel_choir_d > 0.5f ? h->chapel_choir_d : 3.7f;
        h_box(out, orig, h->turn, hw + choir_d * 0.5f, (H - 1.2f) * 0.5f, 0.0f, choir_d, H - 1.2f, h->d * 0.72f, 0.66f, 0.65f, 0.61f, 0.0f, 1.0f, HM_MAT_STONE);
        float tw = h->chapel_tower_w > 1.0f ? h->chapel_tower_w : 4.6f;
        float th = h->chapel_tower_h > 4.0f ? h->chapel_tower_h : 14.9f;
        float sh = h->chapel_spire_h > 2.0f ? h->chapel_spire_h : 10.3f;
        float tx = -hw - tw * 0.5f;
        h_box(out, orig, h->turn, tx, (-drop + th) * 0.5f, 0.0f, tw, th + drop, tw, 0.64f, 0.63f, 0.59f, 0.0f, 1.0f, HM_MAT_STONE);
        /* Belfry louvers near tower crown */
        h_box(out, orig, h->turn, tx, th - 1.7f, tw * 0.5f + 0.02f, 1.0f, 1.8f, 0.12f, 0.12f, 0.11f, 0.10f, 0.0f, 0.0f, HM_MAT_WOOD);
        h_box(out, orig, h->turn, tx, th - 1.7f, -tw * 0.5f - 0.02f, 1.0f, 1.8f, 0.12f, 0.12f, 0.11f, 0.10f, 0.0f, 0.0f, HM_MAT_WOOD);
        hm_vec3 apex = house_pt(orig, h->turn, tx, th + sh, 0.0f);
        float sr = tw * 0.56f;
        hm_vec3 sb[4];
        static const float offs[4][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1} };
        for (int k = 0; k < 4; k++) sb[k] = house_pt(orig, h->turn, tx + offs[k][0] * sr, th, offs[k][1] * sr);
        for (int k = 0; k < 4; k++) hm_pg_tri(out, sb[k], sb[(k + 1) & 3], apex, 0.24f, 0.26f, 0.30f, 0.0f, 1.0f, HM_MAT_TILE);
        /* Finial iron cross atop spire */
        h_box(out, orig, h->turn, tx, th + sh + 0.65f, 0.0f, 0.09f, 1.3f, 0.09f, 0.18f, 0.19f, 0.21f, 0.0f, 1.0f, HM_MAT_METAL);
        h_box(out, orig, h->turn, tx, th + sh + 0.88f, 0.0f, 0.72f, 0.09f, 0.09f, 0.18f, 0.19f, 0.21f, 0.0f, 1.0f, HM_MAT_METAL);
        return;
    }

    if (h->style == HM_PROC_STYLE_WOODEN || h->style == HM_PROC_STYLE_SHED) {
        float Bm = fmaxf(0.4f, h->basement);
        float wr = fminf(0.64f, h->r * 0.72f), wg = h->g * 0.72f, wb = h->b * 0.72f;
        int storeys = h->storeys > 0 ? h->storeys : 1;
        if (storeys > 4) storeys = 4;
        float base_h = drop + Bm;
        h_box(out, orig, h->turn, 0.0f, -drop + base_h * 0.5f, 0.0f,
              h->w + 0.06f, base_h, h->d + 0.06f, stone_r, stone_g, stone_b, 0.0f, 1.0f, HM_MAT_STONE);
        h_box(out, orig, h->turn, 0.0f, Bm + 0.03f, 0.0f,
              h->w + 0.22f, 0.18f, h->d + 0.22f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);

        float top = Bm;
        for (int s = 0; s < storeys; s++) top += (h->heights[s] > 0.5f ? h->heights[s] : 2.8f);
        float body_h = top - Bm;

        h_box(out, orig, h->turn, 0.0f, Bm + body_h * 0.5f, 0.0f,
              h->w, body_h, h->d, wr, wg, wb, 0.0f, 1.0f, HM_MAT_WOOD);
        if (h->role == HM_PROC_ROLE_BOATHOUSE) {
            h_wall_box(out, orig, h->turn, (h->end_door >= 0) ? 2 : 3, hw, -1.6f, 1.6f, Bm, Bm + 2.35f,
                       0.0f, 0.08f, 0.28f, 0.16f, 0.10f, 0.0f, 0.0f, HM_MAT_WOOD);
        }
        /* Corner trim boards & frieze under eaves */
        for (int cx = -1; cx <= 1; cx += 2) {
            for (int cz = -1; cz <= 1; cz += 2) {
                h_box(out, orig, h->turn, cx * (hw - 0.08f), Bm + body_h * 0.5f, cz * (hd - 0.08f),
                      0.34f, body_h + 0.04f, 0.34f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);
            }
        }
        h_box(out, orig, h->turn, 0.0f, top - 0.18f, 0.0f,
              h->w + 0.10f, 0.36f, h->d + 0.10f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);
        float fy_acc = Bm;
        for (int s = 1; s < storeys; s++) {
            fy_acc += (h->heights[s - 1] > 0.5f ? h->heights[s - 1] : 2.8f);
            h_box(out, orig, h->turn, 0.0f, fy_acc, 0.0f, h->w + 0.10f, 0.20f, h->d + 0.10f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);
        }
        int nb = h->bays > 0 ? h->bays : 3;
        for (int f = 0; f < 4; f++) {
            float flen = (f < 2) ? h->w : h->d;
            float pl = (f < 2) ? hd : hw;
            int cnt = (f < 2) ? nb : (int)fmaxf(1.0f, roundf((flen - 1.4f) / 2.3f));
            float marg = (f < 2) ? 1.0f : 0.9f;
            float pit = (flen - 2.0f * marg) / (float)cnt;
            int door_face = (h->end_door >= 0) ? 2 : 3;
            float door_s = (h->end_door >= 0) ? (1.5f - flen * 0.5f) : (flen * 0.5f - 1.5f);
            for (int b = 0; b < cnt; b++) {
                float sc = -flen * 0.5f + marg + ((float)b + 0.5f) * pit;
                if (f == door_face && fabsf(sc - door_s) < 1.35f) continue;
                if (Bm > 0.7f) {
                    h_wall_box(out, orig, h->turn, f, pl, sc - 0.34f, sc + 0.34f, Bm - 0.58f, Bm - 0.16f,
                               0.0f, 0.06f, 0.06f, 0.09f, 0.18f, 0.0f, 0.0f, HM_MAT_GLASS);
                }
                float ycur = Bm;
                for (int st = 0; st < storeys; st++) {
                    float sh = h->heights[st] > 0.5f ? h->heights[st] : 2.8f;
                    float wy0 = ycur + (st > 0 ? 0.62f : 0.72f), wy1 = ycur + sh - (st > 0 ? 0.62f : 0.55f);
                    bool is_lit = hm_hash_u32_f(hseed ^ (uint32_t)(f * 31 + b * 7 + st * 13)) < 0.38f;
                    h_window(out, orig, h->turn, f, pl, sc - 0.52f, sc + 0.52f, wy0, wy1,
                             2, 3, is_lit, cream_r, cream_g, cream_b, false, 0, 0, 0, true);
                    ycur += sh;
                }
            }
            if (f == door_face && h->role != HM_PROC_ROLE_BOATHOUSE) {
                h_wall_box(out, orig, h->turn, f, pl, door_s - 0.70f, door_s + 0.70f, Bm, Bm + 2.40f,
                           0.0f, 0.06f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);
                h_wall_box(out, orig, h->turn, f, pl, door_s - 0.55f, door_s + 0.55f, Bm + 0.04f, Bm + 2.02f,
                           0.03f, 0.08f, 0.24f, 0.16f, 0.11f, 0.0f, 0.0f, HM_MAT_WOOD);
                h_wall_box(out, orig, h->turn, f, pl, door_s - 0.85f, door_s + 0.85f, Bm + 2.65f, Bm + 2.88f,
                           0.0f, 0.95f, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            }
        }
        /* White eaves soffit + low 24-deg hipped slate roof + snow blanket + dormers + chimneys */
        float e = 0.48f, ry = top + 0.18f;
        h_box(out, orig, h->turn, 0.0f, top + 0.08f, 0.0f,
              h->w + e * 2.0f, 0.16f, h->d + e * 2.0f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);
        float u0 = -hw - e, u1 = hw + e, v0 = -hd - e, v1 = hd + e;
        float spanU = u1 - u0, spanV = v1 - v0;
        float half = fminf(spanU, spanV) * 0.5f;
        float h_slope = tanf(24.0f * ((float)M_PI / 180.0f));
        float h_rise = half * h_slope;
        hm_vec3 c0 = house_pt(orig, h->turn, u0, ry, v1);
        hm_vec3 c1 = house_pt(orig, h->turn, u1, ry, v1);
        hm_vec3 c2 = house_pt(orig, h->turn, u1, ry, v0);
        hm_vec3 c3 = house_pt(orig, h->turn, u0, ry, v0);
        hm_vec3 r0 = (spanU >= spanV) ? house_pt(orig, h->turn, u0 + half, ry + h_rise, 0.0f)
                                      : house_pt(orig, h->turn, 0.0f, ry + h_rise, v1 - half);
        hm_vec3 r1 = (spanU >= spanV) ? house_pt(orig, h->turn, u1 - half, ry + h_rise, 0.0f)
                                      : house_pt(orig, h->turn, 0.0f, ry + h_rise, v0 + half);
        if (spanU >= spanV) {
            hm_pg_quad(out, c0, c1, r1, r0, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            hm_pg_quad(out, c2, c3, r0, r1, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            hm_pg_tri(out, c1, c2, r1, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            hm_pg_tri(out, c3, c0, r0, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
        } else {
            hm_pg_quad(out, c3, c0, r0, r1, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            hm_pg_quad(out, c1, c2, r1, r0, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            hm_pg_tri(out, c0, c1, r0, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            hm_pg_tri(out, c2, c3, r1, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
        }
        float se = 0.22f, sy0 = ry + (e - se) * h_slope + 0.06f;
        float su0 = -hw - se, su1 = hw + se, sv0 = -hd - se, sv1 = hd + se;
        float shalf = fminf(su1 - su0, sv1 - sv0) * 0.5f;
        float s_rise = shalf * h_slope;
        hm_vec3 sc0 = house_pt(orig, h->turn, su0, sy0, sv1);
        hm_vec3 sc1 = house_pt(orig, h->turn, su1, sy0, sv1);
        hm_vec3 sc2 = house_pt(orig, h->turn, su1, sy0, sv0);
        hm_vec3 sc3 = house_pt(orig, h->turn, su0, sy0, sv0);
        hm_vec3 sr0 = (spanU >= spanV) ? house_pt(orig, h->turn, su0 + shalf, sy0 + s_rise + 0.04f, 0.0f)
                                       : house_pt(orig, h->turn, 0.0f, sy0 + s_rise + 0.04f, sv1 - shalf);
        hm_vec3 sr1 = (spanU >= spanV) ? house_pt(orig, h->turn, su1 - shalf, sy0 + s_rise + 0.04f, 0.0f)
                                       : house_pt(orig, h->turn, 0.0f, sy0 + s_rise + 0.04f, sv0 + shalf);
        if (spanU >= spanV) {
            hm_pg_quad(out, sc0, sc1, sr1, sr0, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
            hm_pg_quad(out, sc2, sc3, sr0, sr1, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
            hm_pg_tri(out, sc1, sc2, sr1, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
            hm_pg_tri(out, sc3, sc0, sr0, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        } else {
            hm_pg_quad(out, sc3, sc0, sr0, sr1, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
            hm_pg_quad(out, sc1, sc2, sr1, sr0, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
            hm_pg_tri(out, sc0, sc1, sr0, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
            hm_pg_tri(out, sc2, sc3, sr1, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        }
        for (int d_idx = 0; d_idx < h->dormers; d_idx++) {
            float du = (-0.5f + ((float)d_idx + 0.5f) / (float)h->dormers) * (h->w * 0.58f);
            float dv = hd - 0.45f, dy = ry + (e + 0.45f) * h_slope + 0.1f;
            h_box(out, orig, h->turn, du, dy + 0.34f, dv - 0.55f, 1.24f, 0.78f, 1.35f, rtone[0], rtone[1], rtone[2], 0.0f, 1.0f, HM_MAT_TILE);
            h_box(out, orig, h->turn, du, dy + 0.34f, dv + 0.10f, 1.06f, 0.62f, 0.12f, cream_r, cream_g, cream_b, 0.0f, 1.0f, HM_MAT_WOOD);
            h_box(out, orig, h->turn, du, dy + 0.34f, dv + 0.17f, 0.84f, 0.44f, 0.06f, 0.06f, 0.09f, 0.18f, 0.0f, 0.0f, HM_MAT_GLASS);
            h_box(out, orig, h->turn, du, dy + 0.80f, dv - 0.55f, 1.28f, 0.14f, 1.45f, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        }
        for (int ch = 0; ch < 2; ch++) {
            float cu = (ch == 0 ? -0.25f : 0.25f) * fmaxf(1.6f, h->w - h->d);
            float cz = (ch == 0 ? 0.6f : -0.6f);
            h_box(out, orig, h->turn, cu, ry + h_rise + 0.35f, cz, 0.72f, 1.35f, 0.60f, 0.46f, 0.44f, 0.42f, 0.0f, 1.0f, HM_MAT_STONE);
            h_box(out, orig, h->turn, cu, ry + h_rise + 1.06f, cz, 0.88f, 0.14f, 0.76f, 0.36f, 0.34f, 0.32f, 0.0f, 1.0f, HM_MAT_STONE);
        }
        return;
    }

    /* ---------------- Half-Timbered (`HM_PROC_STYLE_TIMBER` / Fachwerk Chalet) ---------------- */
    int storeys = h->storeys > 0 ? h->storeys : 2;
    if (storeys > 4) storeys = 4;
    bool walkable = (h->walkable != 0);
    float H0 = h->heights[0] > 0.5f ? h->heights[0] : 2.9f;
    float PLINTH = 0.32f;
    float plinth_h = drop + PLINTH + 0.14f;
    h_box(out, orig, h->turn, 0.0f, -drop + plinth_h * 0.5f, 0.0f,
          h->w + 0.14f, plinth_h, h->d + 0.14f, stone_r * 0.86f, stone_g * 0.86f, stone_b * 0.86f, 0.0f, 1.0f, HM_MAT_STONE);

    float lwr = 0.74f, lwg = 0.72f, lwb = 0.67f;
    float gy_mid = PLINTH + H0 * 0.5f;
    float door_x = -hw + h->w * h->door;
    if (walkable) {
        float wt = 0.44f;
        /* (The boards' top at `timberFloor`, 0.48, where one walking stands: three centimetres lower they lay under the plinth's top,
         * which is out of doors, and the floor was snow.) */
        h_box(out, orig, h->turn, 0.0f, PLINTH + 0.09f, 0.0f, h->w - 0.3f, 0.14f, h->d - 0.3f, 0.42f, 0.28f, 0.17f, 0.0f, 0.0f, HM_MAT_WOOD);
        h_box(out, orig, h->turn, 0.0f, gy_mid, -hd + wt * 0.5f, h->w, H0, wt, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        h_box(out, orig, h->turn, -hw + wt * 0.5f, gy_mid, 0.0f, wt, H0, h->d, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        h_box(out, orig, h->turn,  hw - wt * 0.5f, gy_mid, 0.0f, wt, H0, h->d, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        float d0 = fmaxf(-hw + 0.3f, door_x - 1.05f), d1 = fminf(hw - 0.3f, door_x + 1.05f);
        if (d0 > -hw) h_box(out, orig, h->turn, (-hw + d0) * 0.5f, gy_mid, hd - wt * 0.5f, d0 + hw, H0, wt, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        if (d1 <  hw) h_box(out, orig, h->turn, (d1 + hw) * 0.5f, gy_mid, hd - wt * 0.5f, hw - d1, H0, wt, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        if (H0 > 2.4f) {
            float lh = H0 - 2.35f;
            h_box(out, orig, h->turn, (d0 + d1) * 0.5f, PLINTH + 2.35f + lh * 0.5f, hd - wt * 0.5f, d1 - d0, lh, wt, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        }
        /* Interior bar counter, stone hearth + glowing fire, table & hanging lantern (`open = 0.0` so no indoor snow!) */
        h_box(out, orig, h->turn, 0.0f, PLINTH + 0.56f, -hd * 0.42f, fminf(h->w * 0.58f, 4.4f), 1.02f, 0.80f, 0.36f, 0.22f, 0.13f, 0.0f, 0.0f, HM_MAT_WOOD);
        h_box(out, orig, h->turn, -hw * 0.62f, PLINTH + 0.86f, -hd * 0.60f, 1.4f, 1.6f, 1.0f, stone_r * 0.72f, stone_g * 0.72f, stone_b * 0.72f, 0.0f, 0.0f, HM_MAT_STONE);
        h_box(out, orig, h->turn, -hw * 0.62f, PLINTH + 0.48f, -hd * 0.50f, 0.85f, 0.60f, 0.42f, 1.0f, 0.56f, 0.14f, 2.0f, 0.0f, HM_MAT_FLAME);
        h_box(out, orig, h->turn,  hw * 0.40f, PLINTH + 0.42f,  hd * 0.12f, 1.5f, 0.72f, 0.95f, 0.44f, 0.29f, 0.17f, 0.0f, 0.0f, HM_MAT_WOOD);
        h_box(out, orig, h->turn,  0.0f, PLINTH + 1.85f, -hd * 0.28f, 0.34f, 0.38f, 0.34f, 1.0f, 0.82f, 0.42f, 1.7f, 0.0f, HM_MAT_WINDOW);
    } else {
        h_box(out, orig, h->turn, 0.0f, gy_mid, 0.0f, h->w, H0, h->d, lwr, lwg, lwb, 0.0f, 1.0f, HM_MAT_PLASTER);
        h_wall_box(out, orig, h->turn, 0, hd, door_x - 0.52f, door_x + 0.52f, PLINTH, PLINTH + 2.28f, -0.02f, 0.04f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
        h_wall_box(out, orig, h->turn, 0, hd, door_x - 0.40f, door_x + 0.40f, PLINTH + 0.02f, PLINTH + 2.15f, 0.01f, 0.06f, shut[0], shut[1], shut[2], 0.0f, 0.0f, HM_MAT_WOOD);
        h_wall_box(out, orig, h->turn, 0, hd, door_x - 0.72f, door_x + 0.72f, 0.0f, PLINTH + 0.02f, 0.0f, 0.45f, stone_r, stone_g, stone_b, 0.0f, 1.0f, HM_MAT_STONE);
    }
    if (h->role == HM_PROC_ROLE_SMITHY) {
        h_box(out, orig, h->turn,  1.2f, 0.55f, hd + 1.5f, 1.25f, 1.10f, 1.15f, 0.34f, 0.34f, 0.36f, 0.0f, 1.0f, HM_MAT_STONE);
        h_box(out, orig, h->turn,  1.2f, 1.12f, hd + 1.5f, 0.72f, 0.25f, 0.72f, 1.0f, 0.42f, 0.08f, 2.5f, 0.0f, HM_MAT_FLAME);
        h_box(out, orig, h->turn, -0.6f, 0.44f, hd + 1.7f, 0.48f, 0.88f, 0.48f, 0.36f, 0.24f, 0.14f, 0.0f, 1.0f, HM_MAT_WOOD);
        h_box(out, orig, h->turn, -0.6f, 0.96f, hd + 1.7f, 0.78f, 0.28f, 0.34f, 0.22f, 0.24f, 0.28f, 0.0f, 1.0f, HM_MAT_METAL);
    }

    int gbays = h->bays > 0 ? h->bays : 2;
    float gpitch = h->w / (float)gbays;
    for (int b = 0; b < gbays; b++) {
        float wx = -hw + ((float)b + 0.5f) * gpitch;
        if (fabsf(wx - door_x) > 1.35f) {
            bool is_lit = hm_hash_u32_f(hseed ^ (uint32_t)(b * 17 + 1)) < 0.38f;
            h_window(out, orig, h->turn, 0, hd, wx - 0.46f, wx + 0.46f, PLINTH + 0.95f, PLINTH + 1.98f,
                     2, 2, is_lit, cream_r, cream_g, cream_b, true, shut[0], shut[1], shut[2], false);
        }
    }
    for (int f = 1; f <= 3; f++) {
        float pl = (f == 1) ? hd : hw;
        bool is_lit = hm_hash_u32_f(hseed ^ (uint32_t)(f * 19 + 5)) < 0.38f;
        h_window(out, orig, h->turn, f, pl, -0.38f, 0.38f, PLINTH + 1.12f, PLINTH + 1.92f,
                 2, 2, is_lit, cream_r, cream_g, cream_b, false, 0, 0, 0, false);
    }

    /* Jettied upper Fachwerk storeys */
    float y_acc = PLINTH + H0;
    float front_over = 0.0f;
    float wall_r = h->r * 0.78f, wall_g = h->g * 0.78f, wall_b = h->b * 0.78f;
    for (int s = 1; s < storeys; s++) {
        float sh = h->heights[s] > 0.5f ? h->heights[s] : 2.6f;
        float y0 = y_acc, y1 = y_acc + sh;
        float prev_over = front_over;
        front_over += h->jetty;
        float d_eff = h->d + front_over;
        float cz = front_over * 0.5f;
        float fz_wall = hd + front_over;

        h_box(out, orig, h->turn, 0.0f, y0 - 0.14f, hd + (prev_over + front_over) * 0.5f,
              h->w + 0.04f, 0.12f, h->jetty + 0.10f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
        for (float jx = -hw + 0.25f; jx <= hw - 0.20f; jx += 0.56f) {
            h_box(out, orig, h->turn, jx, y0 - 0.24f, hd + prev_over + h->jetty * 0.45f,
                  0.13f, 0.14f, h->jetty + 0.12f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
        }
        h_stick(out, orig, h->turn, hm_v3(-hw + 0.12f, y0 - 0.85f, hd + prev_over - 0.02f),
                hm_v3(-hw + 0.12f, y0 - 0.26f, fz_wall - 0.05f), 0.14f, 0.14f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
        h_stick(out, orig, h->turn, hm_v3( hw - 0.12f, y0 - 0.85f, hd + prev_over - 0.02f),
                hm_v3( hw - 0.12f, y0 - 0.26f, fz_wall - 0.05f), 0.14f, 0.14f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);

        h_box(out, orig, h->turn, 0.0f, (y0 + y1) * 0.5f, cz,
              h->w - 0.10f, sh, d_eff - 0.10f, wall_r, wall_g, wall_b, 0.0f, 1.0f, HM_MAT_PLASTER);

        float sill_y = y0 + 0.96f, head_y = fminf(sill_y + 1.12f, y1 - 0.34f);
        for (int f = 0; f < 4; f++) {
            float flen = (f < 2) ? h->w : d_eff;
            float pl = (f == 0) ? fz_wall : (f == 1) ? hd : hw;
            float s_off = (f == 2) ? cz : (f == 3) ? -cz : 0.0f;
            int bays = (int)fmaxf(2.0f, roundf(flen / 1.55f));
            float pit = flen / (float)bays;

            h_wall_box(out, orig, h->turn, f, pl, -flen * 0.5f + s_off, flen * 0.5f + s_off,
                       y0 - 0.10f, y0 + 0.20f, -0.06f, 0.05f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
            h_wall_box(out, orig, h->turn, f, pl, -flen * 0.5f + s_off, flen * 0.5f + s_off,
                       y1 - 0.20f, y1, -0.06f, 0.04f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
            for (int b = 0; b <= bays; b++) {
                float pw = (b == 0 || b == bays) ? 0.11f : 0.08f;
                float sp_x = -flen * 0.5f + s_off + (float)b * pit;
                h_wall_box(out, orig, h->turn, f, pl, sp_x - pw, sp_x + pw, y0 + 0.18f, y1 - 0.18f,
                           -0.06f, 0.04f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
            }
            h_wall_box(out, orig, h->turn, f, pl, -flen * 0.5f + s_off + 0.08f, flen * 0.5f + s_off - 0.08f,
                       sill_y, sill_y + 0.14f, -0.06f, 0.03f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);

            for (int b = 0; b < bays; b++) {
                float ba = -flen * 0.5f + s_off + (float)b * pit + 0.09f;
                float bc = -flen * 0.5f + s_off + (float)(b + 1) * pit - 0.09f;
                bool has_win = (f == 0) ? ((gbays >= 3) ? (b % 2 == 0 || bays <= 3) : (b == 0 || b == bays - 1)) : (b == bays / 2);
                if (has_win && head_y > sill_y + 0.45f) {
                    h_wall_box(out, orig, h->turn, f, pl, ba, bc, head_y, head_y + 0.13f, -0.06f, 0.03f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
                    h_wall_box(out, orig, h->turn, f, pl, ba, ba + 0.11f, sill_y + 0.14f, head_y, -0.06f, 0.03f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
                    h_wall_box(out, orig, h->turn, f, pl, bc - 0.11f, bc, sill_y + 0.14f, head_y, -0.06f, 0.03f, oak_r, oak_g, oak_b, 0.0f, 1.0f, HM_MAT_WOOD);
                    bool is_lit = hm_hash_u32_f(hseed ^ (uint32_t)(f * 41 + s * 13 + b * 5)) < 0.38f;
                    h_window(out, orig, h->turn, f, pl, ba + 0.11f, bc - 0.11f, sill_y + 0.14f, head_y,
                             2, 2, is_lit, cream_r, cream_g, cream_b, (f == 0), shut[0], shut[1], shut[2], false);
                    if (f == 0) {
                        h_wall_box(out, orig, h->turn, 0, pl, ba + 0.05f, bc - 0.05f, sill_y + 0.02f, sill_y + 0.18f,
                                   0.01f, 0.16f, oak_r * 1.35f, oak_g * 1.35f, oak_b * 1.35f, 0.0f, 1.0f, HM_MAT_WOOD);
                        h_wall_box(out, orig, h->turn, 0, pl, ba + 0.08f, bc - 0.08f, sill_y + 0.18f, sill_y + 0.27f,
                                   0.02f, 0.15f, 0.62f, 0.12f, 0.14f, 0.0f, 1.0f, HM_MAT_PLASTER);
                        h_stick(out, orig, h->turn, hm_v3(ba, y0 + 0.20f, pl - 0.01f), hm_v3(bc, sill_y, pl - 0.01f), 0.13f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                        h_stick(out, orig, h->turn, hm_v3(bc, y0 + 0.20f, pl - 0.01f), hm_v3(ba, sill_y, pl - 0.01f), 0.13f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                    } else if (f == 1) {
                        h_stick(out, orig, h->turn, hm_v3(-ba, y0 + 0.20f, -pl + 0.01f), hm_v3(-bc, sill_y, -pl + 0.01f), 0.13f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                        h_stick(out, orig, h->turn, hm_v3(-bc, y0 + 0.20f, -pl + 0.01f), hm_v3(-ba, sill_y, -pl + 0.01f), 0.13f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                    }
                } else {
                    float b_lo = (b < bays / 2) ? ba : bc, b_hi = (b < bays / 2) ? bc : ba;
                    if (f == 0)      h_stick(out, orig, h->turn, hm_v3(b_lo, y0 + 0.20f, pl - 0.01f), hm_v3(b_hi, y1 - 0.20f, pl - 0.01f), 0.14f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                    else if (f == 1) h_stick(out, orig, h->turn, hm_v3(-b_lo, y0 + 0.20f, -pl + 0.01f), hm_v3(-b_hi, y1 - 0.20f, -pl + 0.01f), 0.14f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                    else if (f == 2) h_stick(out, orig, h->turn, hm_v3(pl - 0.01f, y0 + 0.20f, -b_lo), hm_v3(pl - 0.01f, y1 - 0.20f, -b_hi), 0.14f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                    else             h_stick(out, orig, h->turn, hm_v3(-pl + 0.01f, y0 + 0.20f, b_lo), hm_v3(-pl + 0.01f, y1 - 0.20f, b_hi), 0.14f, 0.08f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
                }
            }
        }
        y_acc = y1;
    }

    float roof_y = y_acc;
    float pitch = tanf((h->gable ? 54.0f : 50.0f) * ((float)M_PI / 180.0f));
    float eave = 0.45f, verge = 0.38f;
    float fz_eave = hd + front_over + verge, bz_eave = -hd - verge;

    if (h->gable) {
        float rise = (hw + eave) * pitch, drop_r = eave * pitch;
        float apex_y = roof_y - drop_r + rise;
        float rx = hw + eave;
        float z_g[2] = { hd + front_over, -hd };
        for (int gi = 0; gi < 2; gi++) {
            float gz = z_g[gi], dir_z = (gi == 0) ? 1.0f : -1.0f;
            hm_vec3 g0 = house_pt(orig, h->turn, -hw, roof_y, gz - dir_z * 0.05f);
            hm_vec3 g1 = house_pt(orig, h->turn,  hw, roof_y, gz - dir_z * 0.05f);
            hm_vec3 gt = house_pt(orig, h->turn, 0.0f, roof_y + hw * pitch, gz - dir_z * 0.05f);
            if (gi == 0) hm_pg_tri(out, g0, g1, gt, wall_r, wall_g, wall_b, 0.0f, 1.0f, HM_MAT_PLASTER);
            else         hm_pg_tri(out, g1, g0, gt, wall_r, wall_g, wall_b, 0.0f, 1.0f, HM_MAT_PLASTER);
            h_stick(out, orig, h->turn, hm_v3(-hw + 0.05f, roof_y + 0.05f, gz - dir_z * 0.02f),
                    hm_v3(0.0f, roof_y + hw * pitch - 0.08f, gz - dir_z * 0.02f), 0.15f, 0.12f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
            h_stick(out, orig, h->turn, hm_v3( hw - 0.05f, roof_y + 0.05f, gz - dir_z * 0.02f),
                    hm_v3(0.0f, roof_y + hw * pitch - 0.08f, gz - dir_z * 0.02f), 0.15f, 0.12f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
            float cy = roof_y + hw * pitch * 0.48f, cx_c = (hw * pitch * 0.48f) / pitch;
            h_stick(out, orig, h->turn, hm_v3(-hw + cx_c + 0.1f, cy, gz - dir_z * 0.02f),
                    hm_v3( hw - cx_c - 0.1f, cy, gz - dir_z * 0.02f), 0.14f, 0.12f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
            h_stick(out, orig, h->turn, hm_v3(0.0f, cy + 0.1f, gz - dir_z * 0.02f),
                    hm_v3(0.0f, roof_y + hw * pitch - 0.25f, gz - dir_z * 0.02f), 0.13f, 0.12f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
            h_window(out, orig, h->turn, gi, gz, -0.34f, 0.34f, roof_y + 0.48f, fminf(cy - 0.08f, roof_y + 1.32f),
                     2, 1, false, cream_r, cream_g, cream_b, false, 0, 0, 0, false);
        }
        hm_vec3 fl = house_pt(orig, h->turn, -rx, roof_y - drop_r, fz_eave);
        hm_vec3 bl = house_pt(orig, h->turn, -rx, roof_y - drop_r, bz_eave);
        hm_vec3 fr = house_pt(orig, h->turn,  rx, roof_y - drop_r, fz_eave);
        hm_vec3 br = house_pt(orig, h->turn,  rx, roof_y - drop_r, bz_eave);
        hm_vec3 af = house_pt(orig, h->turn, 0.0f, apex_y, fz_eave);
        hm_vec3 ab = house_pt(orig, h->turn, 0.0f, apex_y, bz_eave);
        hm_pg_quad(out, bl, fl, af, ab, tile_r, tile_g, tile_b, 0.0f, 1.0f, HM_MAT_TILE);
        hm_pg_quad(out, fr, br, ab, af, tile_r, tile_g, tile_b, 0.0f, 1.0f, HM_MAT_TILE);
        h_stick(out, orig, h->turn, hm_v3(-rx, roof_y - drop_r - 0.05f, fz_eave), hm_v3(0.0f, apex_y - 0.05f, fz_eave), 0.06f, 0.22f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
        h_stick(out, orig, h->turn, hm_v3( rx, roof_y - drop_r - 0.05f, fz_eave), hm_v3(0.0f, apex_y - 0.05f, fz_eave), 0.06f, 0.22f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
        float sy_l = roof_y - drop_r * 0.40f + 0.08f, srx = hw + eave * 0.40f;
        hm_vec3 sfl = house_pt(orig, h->turn, -srx, sy_l, fz_eave - 0.16f);
        hm_vec3 sbl = house_pt(orig, h->turn, -srx, sy_l, bz_eave + 0.16f);
        hm_vec3 sfr = house_pt(orig, h->turn,  srx, sy_l, fz_eave - 0.16f);
        hm_vec3 sbr = house_pt(orig, h->turn,  srx, sy_l, bz_eave + 0.16f);
        hm_vec3 saf = house_pt(orig, h->turn, 0.0f, apex_y + 0.09f, fz_eave - 0.16f);
        hm_vec3 sab = house_pt(orig, h->turn, 0.0f, apex_y + 0.09f, bz_eave + 0.16f);
        hm_pg_quad(out, sbl, sfl, saf, sab, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        hm_pg_quad(out, sfr, sbr, sab, saf, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        h_box(out, orig, h->turn, hw * 0.34f, apex_y - 0.25f, 0.0f, 0.72f, 1.85f, 0.72f, stone_r, stone_g, stone_b, 0.0f, 1.0f, HM_MAT_STONE);
    } else {
        float d_roof = h->d + front_over;
        float cz_r = front_over * 0.5f;
        float rise = (d_roof * 0.5f + eave) * pitch, drop_r = eave * pitch;
        float apex_y = roof_y - drop_r + rise;
        float ux = hw + verge;
        for (int si = 0; si < 2; si++) {
            float gx = (si == 0) ? hw : -hw, dir_x = (si == 0) ? 1.0f : -1.0f;
            hm_vec3 g0 = house_pt(orig, h->turn, gx - dir_x * 0.05f, roof_y, hd + front_over);
            hm_vec3 g1 = house_pt(orig, h->turn, gx - dir_x * 0.05f, roof_y, -hd);
            hm_vec3 gt = house_pt(orig, h->turn, gx - dir_x * 0.05f, roof_y + (d_roof * 0.5f) * pitch, cz_r);
            if (si == 0) hm_pg_tri(out, g0, g1, gt, wall_r, wall_g, wall_b, 0.0f, 1.0f, HM_MAT_PLASTER);
            else         hm_pg_tri(out, g1, g0, gt, wall_r, wall_g, wall_b, 0.0f, 1.0f, HM_MAT_PLASTER);
            h_stick(out, orig, h->turn, hm_v3(gx - dir_x * 0.02f, roof_y + 0.05f, hd + front_over),
                    hm_v3(gx - dir_x * 0.02f, roof_y + (d_roof * 0.5f) * pitch - 0.05f, cz_r), 0.15f, 0.12f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
            h_stick(out, orig, h->turn, hm_v3(gx - dir_x * 0.02f, roof_y + 0.05f, -hd),
                    hm_v3(gx - dir_x * 0.02f, roof_y + (d_roof * 0.5f) * pitch - 0.05f, cz_r), 0.15f, 0.12f, oak_r, oak_g, oak_b, 1.0f, HM_MAT_WOOD);
        }
        hm_vec3 fl = house_pt(orig, h->turn, -ux, roof_y - drop_r, hd + front_over + eave);
        hm_vec3 fr = house_pt(orig, h->turn,  ux, roof_y - drop_r, hd + front_over + eave);
        hm_vec3 bl = house_pt(orig, h->turn, -ux, roof_y - drop_r, -hd - eave);
        hm_vec3 br = house_pt(orig, h->turn,  ux, roof_y - drop_r, -hd - eave);
        hm_vec3 al = house_pt(orig, h->turn, -ux, apex_y, cz_r);
        hm_vec3 ar = house_pt(orig, h->turn,  ux, apex_y, cz_r);
        hm_pg_quad(out, fl, fr, ar, al, tile_r, tile_g, tile_b, 0.0f, 1.0f, HM_MAT_TILE);
        hm_pg_quad(out, br, bl, al, ar, tile_r, tile_g, tile_b, 0.0f, 1.0f, HM_MAT_TILE);
        float sy_l = roof_y - drop_r * 0.40f + 0.08f, sux = hw + verge * 0.5f;
        hm_vec3 sfl = house_pt(orig, h->turn, -sux, sy_l, hd + front_over + eave * 0.40f);
        hm_vec3 sfr = house_pt(orig, h->turn,  sux, sy_l, hd + front_over + eave * 0.40f);
        hm_vec3 sbl = house_pt(orig, h->turn, -sux, sy_l, -hd - eave * 0.40f);
        hm_vec3 sbr = house_pt(orig, h->turn,  sux, sy_l, -hd - eave * 0.40f);
        hm_vec3 sal = house_pt(orig, h->turn, -sux, apex_y + 0.09f, cz_r);
        hm_vec3 sar = house_pt(orig, h->turn,  sux, apex_y + 0.09f, cz_r);
        hm_pg_quad(out, sfl, sfr, sar, sal, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        hm_pg_quad(out, sbr, sbl, sal, sar, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        int nd = gbays >= 3 ? 2 : 1;
        for (int di = 0; di < nd; di++) {
            float du = (nd == 1) ? 0.0f : (di == 0 ? -1.0f : 1.0f) * h->w * 0.24f;
            float dv = hd + front_over - 0.55f;
            float dy = roof_y + (0.55f + eave) * pitch - drop_r;
            h_box(out, orig, h->turn, du, dy + 0.40f, dv - 0.50f, 1.16f, 1.45f, 1.25f, wall_r, wall_g, wall_b, 0.0f, 1.0f, HM_MAT_PLASTER);
            h_wall_box(out, orig, h->turn, 0, dv + 0.12f, du - 0.44f, du + 0.44f, dy + 0.28f, dy + 1.06f, -0.02f, 0.05f, 0.06f, 0.09f, 0.18f, 0.0f, 0.0f, HM_MAT_GLASS);
            h_box(out, orig, h->turn, du, dy + 1.18f, dv - 0.48f, 1.32f, 0.20f, 1.45f, snow_r, snow_g, snow_b, 0.0f, 1.0f, HM_MAT_SNOW);
        }
        h_box(out, orig, h->turn, hw * 0.28f, apex_y - 0.25f, cz_r - 0.35f, 0.72f, 1.85f, 0.72f, stone_r, stone_g, stone_b, 0.0f, 1.0f, HM_MAT_STONE);
    }
}

/* Oriented timber box pitched along the bridge arch slope (matches `boxInto(..., yaw, pitch)` in `slopeVillage.ts`). */
static void bridge_box(hm_proc_geom *g,
                       float cx, float cy, float cz,
                       float hx, float hy, float hz,
                       float yaw, float pitch,
                       float r, float gr, float bl, float open, hm_proc_mat mat) {
    float sy = sinf(yaw), cyw = cosf(yaw);
    float sp = sinf(pitch), cp = cosf(pitch);
    /* Local X = right across bridge (+cos(yaw), 0, -sin(yaw)), Local Z = forward along bridge (+sin(yaw), 0, +cos(yaw))
     * Pitch tilts local +Z upward by +pitch (so local Y tilts back by -sin(pitch)). */
    hm_vec3 rx = hm_v3(cyw, 0.0f, -sy);
    hm_vec3 rz = hm_v3(sy * cp, sp, cyw * cp);
    hm_vec3 ry = hm_v3(-sy * sp, cp, -cyw * sp);

    static const float faces[6][4][3] = {
        { { -1, -1,  1 }, {  1, -1,  1 }, {  1,  1,  1 }, { -1,  1,  1 } },
        { {  1, -1, -1 }, { -1, -1, -1 }, { -1,  1, -1 }, {  1,  1, -1 } },
        { {  1, -1,  1 }, {  1, -1, -1 }, {  1,  1, -1 }, {  1,  1,  1 } },
        { { -1, -1, -1 }, { -1, -1,  1 }, { -1,  1,  1 }, { -1,  1, -1 } },
        { { -1,  1,  1 }, {  1,  1,  1 }, {  1,  1, -1 }, { -1,  1, -1 } },
        { { -1, -1, -1 }, {  1, -1, -1 }, {  1, -1,  1 }, { -1, -1,  1 } }
    };
    hm_vec3 ctr = hm_v3(cx, cy, cz);
    for (int f = 0; f < 6; f++) {
        hm_vec3 pts[4];
        for (int k = 0; k < 4; k++) {
            float lx = faces[f][k][0] * hx;
            float ly = faces[f][k][1] * hy;
            float lz = faces[f][k][2] * hz;
            pts[k] = hm_v3_add(ctr, hm_v3_add(hm_v3_scale(rx, lx), hm_v3_add(hm_v3_scale(ry, ly), hm_v3_scale(rz, lz))));
        }
        hm_pg_quad(g, pts[0], pts[1], pts[2], pts[3], r, gr, bl, 0.0f, open, mat);
    }
}

void hm_proc_build_bridge(const hm_proc_bridge_desc *b, hm_proc_geom *out) {
    if (!b || !out) return;
    float ddx = b->bx - b->ax, ddz = b->bz - b->az;
    float L = sqrtf(ddx * ddx + ddz * ddz);
    if (L < 1.0f) return;
    float dx = ddx / L, dz = ddz / L;
    float yaw = atan2f(dx, dz);

    float half_w = b->half_w > 0.2f ? b->half_w : 1.3f;
    float rail_h = b->rail_h > 0.2f ? b->rail_h : 1.05f;
    float arch_min = b->arch_min > 0.1f ? b->arch_min : 1.2f;
    float lift = fmaxf(arch_min, b->lake_level + 2.2f - 0.5f * (b->y0 + b->y1));

    const float tr = 0.44f, tg = 0.30f, tb = 0.19f; /* weathered plank deck */
    const float dr = 0.24f, dg = 0.16f, db = 0.10f; /* dark oak posts, rails, stringers & trestles */
    const float sr = 0.88f, sg = 0.92f, sb = 0.97f; /* snow dust lying across arched deck */

    /* 1. Smooth arched deck & continuous arched side stringers (pitched along tangent every 1.2 m) */
    const float plank_step = 1.2f;
    for (float a = 0.0f; a < L; a += plank_step) {
        float a1 = fminf(L, a + plank_step);
        float t0 = a / L, t1 = a1 / L, tm = 0.5f * (t0 + t1);
        float y_a = b->y0 + (b->y1 - b->y0) * t0 + lift * sinf((float)M_PI * t0);
        float y_b = b->y0 + (b->y1 - b->y0) * t1 + lift * sinf((float)M_PI * t1);
        float seg_l = a1 - a;
        float pitch = atan2f(y_b - y_a, seg_l);
        float slope_l = sqrtf(seg_l * seg_l + (y_b - y_a) * (y_b - y_a));
        float cx = b->ax + dx * L * tm;
        float cz = b->az + dz * L * tm;
        float ym = 0.5f * (y_a + y_b);

        /* Timber deck planks */
        bridge_box(out, cx, ym - 0.08f, cz, half_w, 0.08f, slope_l * 0.5f + 0.02f, yaw, pitch, tr, tg, tb, 1.0f, HM_MAT_WOOD);
        /* Thin snow blanket lying cleanly over deck center */
        bridge_box(out, cx, ym + 0.015f, cz, half_w - 0.12f, 0.02f, slope_l * 0.5f + 0.01f, yaw, pitch, sr, sg, sb, 1.0f, HM_MAT_SNOW);
        /* Continuous arched side fascia stringers beneath deck edges */
        for (int s = -1; s <= 1; s += 2) {
            float off = (float)s * (half_w - 0.07f);
            float sx = cx - dz * off, sz = cz + dx * off;
            bridge_box(out, sx, ym - 0.16f, sz, 0.08f, 0.10f, slope_l * 0.5f + 0.03f, yaw, pitch, dr, dg, db, 1.0f, HM_MAT_WOOD);
        }
    }

    /* 2. Vertical railing posts & smooth continuous pitched top + mid handrails every 2.4 m */
    const float post_step = 2.4f;
    for (float a = 0.0f; a <= L + 0.01f; a += post_step) {
        float t0 = fminf(1.0f, a / L);
        float y_a = b->y0 + (b->y1 - b->y0) * t0 + lift * sinf((float)M_PI * t0);
        for (int s = -1; s <= 1; s += 2) {
            float off = (float)s * (half_w - 0.08f);
            float px = b->ax + dx * L * t0 - dz * off;
            float pz = b->az + dz * L * t0 + dx * off;
            bridge_box(out, px, y_a + rail_h * 0.5f, pz, 0.065f, rail_h * 0.5f + 0.04f, 0.065f, yaw, 0.0f, dr, dg, db, 1.0f, HM_MAT_WOOD);

            if (a + 0.05f < L) {
                float a1 = fminf(L, a + post_step);
                float t1 = a1 / L, tm = 0.5f * (t0 + t1);
                float y_b = b->y0 + (b->y1 - b->y0) * t1 + lift * sinf((float)M_PI * t1);
                float seg_l = a1 - a;
                float pitch = atan2f(y_b - y_a, seg_l);
                float slope_l = sqrtf(seg_l * seg_l + (y_b - y_a) * (y_b - y_a));
                float qx = b->ax + dx * L * tm - dz * off;
                float qz = b->az + dz * L * tm + dx * off;
                float ym = 0.5f * (y_a + y_b);
                /* Smooth continuous pitched top rail + mid knee-rail */
                bridge_box(out, qx, ym + rail_h, qz, 0.055f, 0.055f, slope_l * 0.5f + 0.05f, yaw, pitch, dr, dg, db, 1.0f, HM_MAT_WOOD);
                bridge_box(out, qx, ym + rail_h * 0.52f, qz, 0.04f, 0.04f, slope_l * 0.5f + 0.04f, yaw, pitch, dr, dg, db, 1.0f, HM_MAT_WOOD);
            }
        }
    }

    /* 3. Sturdy timber trestle piles & cross-beams every 6.0 m */
    const float trestle_step = 6.0f;
    for (float a = trestle_step * 0.5f; a < L; a += trestle_step) {
        float t = a / L;
        float top = b->y0 + (b->y1 - b->y0) * t + lift * sinf((float)M_PI * t) - 0.16f;
        float under = b->lake_level - 0.25f;
        if (top - under < 0.45f) continue;
        float cx = b->ax + dx * L * t;
        float cz = b->az + dz * L * t;
        for (int s = -1; s <= 1; s += 2) {
            float off = (float)s * (half_w - 0.24f);
            float px = cx - dz * off, pz = cz + dx * off;
            bridge_box(out, px, 0.5f * (top + under), pz, 0.12f, 0.5f * (top - under) + 0.15f, 0.12f, yaw, 0.0f, dr, dg, db, 1.0f, HM_MAT_WOOD);
        }
        bridge_box(out, cx, top - 0.12f, cz, half_w - 0.10f, 0.10f, 0.12f, yaw, 0.0f, dr, dg, db, 1.0f, HM_MAT_WOOD);
    }
}
