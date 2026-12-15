#include "hm_proc_dungeon.h"

#include <math.h>
#include <stdbool.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline hm_vec3 cave_pt(const hm_proc_cave_desc *c, float sy, float cy, float lat, float y_val, float t_into) {
    float z_loc = c->z_into_pos ? t_into : -t_into;
    if (c->yaw == 0.0f && c->ox == 0.0f && c->oz == 0.0f) {
        return hm_v3(lat, y_val, z_loc);
    }
    return hm_v3(c->ox + lat * cy + z_loc * sy, y_val, c->oz - lat * sy + z_loc * cy);
}

static void cave_arch_pt(float phi, float hw, float tall, float *out_lat, float *out_h) {
    *out_lat = -hw * cosf(phi);
    *out_h = tall * sqrtf(fmaxf(sinf(phi), 0.0f));
}

static void cave_arch_steps(int K, float hw, float tall, float *phis) {
    const int fine = 240;
    float len[241];
    len[0] = 0.0f;
    float p_lat = 0.0f, p_h = 0.0f;
    cave_arch_pt(0.0f, hw, tall, &p_lat, &p_h);
    for (int i = 1; i <= fine; i++) {
        float phi = ((float)i / (float)fine) * (float)M_PI;
        float cl, ch;
        cave_arch_pt(phi, hw, tall, &cl, &ch);
        len[i] = len[i - 1] + hypotf(cl - p_lat, ch - p_h);
        p_lat = cl; p_h = ch;
    }
    for (int j = 0; j <= K; j++) {
        float want = (len[fine] * (float)j) / (float)K;
        int i = 1;
        while (i < fine && len[i] < want) i++;
        float denom = fmaxf(len[i] - len[i - 1], 1e-5f);
        float f = (want - len[i - 1]) / denom;
        phis[j] = (((float)(i - 1) + f) / (float)fine) * (float)M_PI;
    }
}

static float cave_mound_eval(const hm_proc_cave_desc *c, float ground_y, float t, float lat) {
    float hole_half = c->cave_hw + c->cave_rough + 0.7f;
    float mound_half = hole_half + 3.0f;
    float e_lat = (fabsf(lat) - (hole_half + 0.8f)) / (mound_half - hole_half - 0.8f);
    float e_t = (t - (c->hole_to - 0.5f)) / 2.5f;
    float edge = hm_clampf(fmaxf(e_lat, e_t), 0.0f, 1.0f);
    float w = hole_half + 1.4f;
    float floor_t = c->oy - fmaxf(0.0f, t - 2.5f) * 0.25f;
    float dome = (t <= c->hole_to + 2.0f && fabsf(lat) < w)
               ? floor_t + (c->cave_tall + c->cave_rough + 0.8f) * sqrtf(fmaxf(0.0f, 1.0f - (lat / w) * (lat / w)))
               : -1e6f;
    float lump = 0.45f * (hm_proc_vnoise2(t * 0.6f + 2.1f, lat * 0.6f + (float)c->seed * 3.1f, 21) - 0.4f) * (1.0f - hm_proc_smooth(edge));
    /* Cap rock collar height near t = 0 so steep flank cliffs don't shoot a thin vertical spike up one side */
    float max_rim = c->oy + c->cave_tall + c->cave_rough + 2.2f + fmaxf(0.0f, t) * 1.15f;
    float base_y = fminf(ground_y + 0.30f - 0.95f * hm_proc_smooth(edge), max_rim);
    return fmaxf(base_y, dome) + lump;
}

void hm_proc_build_cave_mouth(const hm_proc_cave_desc *c, hm_proc_geom *out) {
    if (!c || !out) return;
    const float CAVE_HW = c->cave_hw > 0.5f ? c->cave_hw : 2.3f;
    const float CAVE_TALL = c->cave_tall > 0.5f ? c->cave_tall : 4.4f;
    const float CAVE_ROUGH = c->cave_rough > 0.1f ? c->cave_rough : 0.7f;
    const float HOLE_HALF = CAVE_HW + CAVE_ROUGH + 0.7f;
    const float MOUND_HALF = HOLE_HALF + 3.0f;
    const float T_HOLE = c->hole_to > 2.0f ? c->hole_to : 11.5f;
    const int W = HM_PROC_MOUND_W;
    const int ROWS = HM_PROC_MOUND_ROWS;
    float sy = sinf(c->yaw), cy = cosf(c->yaw);
    float y0 = c->oy;

    float phis[29];
    cave_arch_steps(28, CAVE_HW, CAVE_TALL, phis);

    /* 1. Smooth snow-draped hillside mound: 21 across x 24 rows along t */
    float t_end = T_HOLE + 2.5f;
    hm_vec3 m_pos[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
    hm_vec3 m_nrm[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
    float   m_snow[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
    float   m_u[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
    float   m_v[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
    float   m_top[HM_PROC_MOUND_W];

    for (int ci = 0; ci < W; ci++) {
        m_top[ci] = -MOUND_HALF + (2.0f * MOUND_HALF * (float)ci) / (float)(W - 1);
    }
    for (int ri = 0; ri <= ROWS; ri++) {
        float t = (t_end * (float)ri) / (float)ROWS;
        for (int ci = 0; ci < W; ci++) {
            int idx = ri * W + ci;
            float lat = m_top[ci];
            float my = cave_mound_eval(c, c->ground_grid[idx], t, lat);
            m_pos[idx] = cave_pt(c, sy, cy, lat, my, t);
            m_nrm[idx] = hm_v3(0.0f, 0.0f, 0.0f);
            m_u[idx] = lat / 3.0f;
            m_v[idx] = t / 3.0f;
        }
    }
    for (int ri = 0; ri < ROWS; ri++) {
        for (int ci = 0; ci < W - 1; ci++) {
            int a = ri * W + ci, b = a + 1, cv = a + W, dv = cv + 1;
            /* Consistent outward (+Y) winding regardless of z_into_pos */
            hm_vec3 n1 = c->z_into_pos
                ? hm_v3_cross(hm_v3_sub(m_pos[cv], m_pos[a]), hm_v3_sub(m_pos[b], m_pos[a]))
                : hm_v3_cross(hm_v3_sub(m_pos[b], m_pos[a]), hm_v3_sub(m_pos[cv], m_pos[a]));
            m_nrm[a] = hm_v3_add(m_nrm[a], n1); m_nrm[b] = hm_v3_add(m_nrm[b], n1); m_nrm[cv] = hm_v3_add(m_nrm[cv], n1);
            hm_vec3 n2 = c->z_into_pos
                ? hm_v3_cross(hm_v3_sub(m_pos[cv], m_pos[b]), hm_v3_sub(m_pos[dv], m_pos[b]))
                : hm_v3_cross(hm_v3_sub(m_pos[dv], m_pos[b]), hm_v3_sub(m_pos[cv], m_pos[b]));
            m_nrm[b] = hm_v3_add(m_nrm[b], n2); m_nrm[dv] = hm_v3_add(m_nrm[dv], n2); m_nrm[cv] = hm_v3_add(m_nrm[cv], n2);
        }
    }
    hm_vec3 m_col[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
    for (int idx = 0; idx < (ROWS + 1) * W; idx++) {
        hm_vec3 n = hm_v3_norm(m_nrm[idx]);
        m_nrm[idx] = n;
        float sn = hm_proc_smooth((n.y - 0.42f) / 0.28f) * (0.78f + 0.22f * hm_proc_vnoise2(m_pos[idx].x * 0.8f, m_pos[idx].z * 0.8f, 2));
        m_snow[idx] = sn;
        m_col[idx] = hm_v3(hm_lerpf(0.36f, 0.94f, sn), hm_lerpf(0.36f, 0.96f, sn), hm_lerpf(0.38f, 0.99f, sn));
    }
    for (int ri = 0; ri < ROWS; ri++) {
        for (int ci = 0; ci < W - 1; ci++) {
            int a = ri * W + ci, b = a + 1, cv = a + W, dv = cv + 1;
            if (c->z_into_pos) {
                hm_pg_tri_uv(out, m_pos[a], m_nrm[a], m_u[a], m_v[a], m_col[a].x, m_col[a].y, m_col[a].z, m_snow[a],
                                  m_pos[cv], m_nrm[cv], m_u[cv], m_v[cv], m_col[cv].x, m_col[cv].y, m_col[cv].z, m_snow[cv],
                                  m_pos[b], m_nrm[b], m_u[b], m_v[b], m_col[b].x, m_col[b].y, m_col[b].z, m_snow[b],
                                  0.0f, HM_MAT_ROCK_MOUND);
                hm_pg_tri_uv(out, m_pos[b], m_nrm[b], m_u[b], m_v[b], m_col[b].x, m_col[b].y, m_col[b].z, m_snow[b],
                                  m_pos[cv], m_nrm[cv], m_u[cv], m_v[cv], m_col[cv].x, m_col[cv].y, m_col[cv].z, m_snow[cv],
                                  m_pos[dv], m_nrm[dv], m_u[dv], m_v[dv], m_col[dv].x, m_col[dv].y, m_col[dv].z, m_snow[dv],
                                  0.0f, HM_MAT_ROCK_MOUND);
            } else {
                hm_pg_tri_uv(out, m_pos[a], m_nrm[a], m_u[a], m_v[a], m_col[a].x, m_col[a].y, m_col[a].z, m_snow[a],
                                  m_pos[cv], m_nrm[cv], m_u[cv], m_v[cv], m_col[cv].x, m_col[cv].y, m_col[cv].z, m_snow[cv],
                                  m_pos[b], m_nrm[b], m_u[b], m_v[b], m_col[b].x, m_col[b].y, m_col[b].z, m_snow[b],
                                  0.0f, HM_MAT_ROCK_MOUND);
                hm_pg_tri_uv(out, m_pos[b], m_nrm[b], m_u[b], m_v[b], m_col[b].x, m_col[b].y, m_col[b].z, m_snow[b],
                                  m_pos[cv], m_nrm[cv], m_u[cv], m_v[cv], m_col[cv].x, m_col[cv].y, m_col[cv].z, m_snow[cv],
                                  m_pos[dv], m_nrm[dv], m_u[dv], m_v[dv], m_col[dv].x, m_col[dv].y, m_col[dv].z, m_snow[dv],
                                  0.0f, HM_MAT_ROCK_MOUND);
            }
        }
    }

    /* 2. Smooth lofted granite rock cliff face: 31 inner arch pts -> 31 mound perimeter pts over 7 rings */
    const int N_ARCH = 31, J_RINGS = 7;
    float in_lat[31], in_y[31], out_lat[31], out_y[31];
    in_lat[0] = -CAVE_HW; in_y[0] = y0 - 1.4f;
    for (int k = 0; k <= 28; k++) {
        float al, ah;
        cave_arch_pt(phis[k], CAVE_HW, CAVE_TALL, &al, &ah);
        in_lat[1 + k] = al;
        in_y[1 + k] = y0 + ah;
    }
    in_lat[30] = CAVE_HW; in_y[30] = y0 - 1.4f;

    float topL  = cave_mound_eval(c, c->ground_grid[0], 0.0f, -MOUND_HALF);
    float footL = fminf(y0 - 1.4f, topL - 0.6f);
    for (int k = 0; k < 5; k++) {
        out_lat[k] = -MOUND_HALF;
        out_y[k] = footL + (topL - footL) * ((float)k / 5.0f);
    }
    for (int ci = 0; ci < W; ci++) {
        out_lat[5 + ci] = m_top[ci];
        out_y[5 + ci] = cave_mound_eval(c, c->ground_grid[ci], 0.0f, m_top[ci]);
    }
    float topR  = cave_mound_eval(c, c->ground_grid[W - 1], 0.0f, MOUND_HALF);
    float footR = fminf(y0 - 1.4f, topR - 0.6f);
    for (int k = 0; k < 5; k++) {
        out_lat[26 + k] = MOUND_HALF;
        out_y[26 + k] = footR + (topR - footR) * ((float)(4 - k) / 5.0f);
    }

    hm_vec3 f_pos[8 * 31], f_nrm[8 * 31], f_col[8 * 31];
    float f_u[8 * 31], f_v[8 * 31], f_snow[8 * 31];
    for (int j = 0; j <= J_RINGS; j++) {
        float s = powf((float)j / (float)J_RINGS, 1.15f);
        for (int k = 0; k < N_ARCH; k++) {
            float lat = hm_lerpf(in_lat[k], out_lat[k], s);
            float vy  = hm_lerpf(in_y[k], out_y[k], s);
            float bulge = 0.58f * sinf((float)M_PI * s) * (0.35f + 0.65f * hm_proc_vnoise2((float)k * 0.35f + 1.4f, (float)j * 0.6f + (float)c->seed, 4));
            int idx = j * N_ARCH + k;
            f_pos[idx] = cave_pt(c, sy, cy, lat, vy, -bulge);
            f_nrm[idx] = hm_v3(0.0f, 0.0f, 0.0f);
            f_u[idx] = lat / 3.0f;
            f_v[idx] = vy / 3.0f;
        }
    }
    for (int j = 0; j < J_RINGS; j++) {
        for (int k = 0; k < N_ARCH - 1; k++) {
            int a = j * N_ARCH + k, b = a + 1, cv = a + N_ARCH, dv = cv + 1;
            hm_vec3 n1 = c->z_into_pos
                ? hm_v3_cross(hm_v3_sub(f_pos[cv], f_pos[a]), hm_v3_sub(f_pos[b], f_pos[a]))
                : hm_v3_cross(hm_v3_sub(f_pos[b], f_pos[a]), hm_v3_sub(f_pos[cv], f_pos[a]));
            f_nrm[a] = hm_v3_add(f_nrm[a], n1); f_nrm[b] = hm_v3_add(f_nrm[b], n1); f_nrm[cv] = hm_v3_add(f_nrm[cv], n1);
            hm_vec3 n2 = c->z_into_pos
                ? hm_v3_cross(hm_v3_sub(f_pos[cv], f_pos[b]), hm_v3_sub(f_pos[dv], f_pos[b]))
                : hm_v3_cross(hm_v3_sub(f_pos[dv], f_pos[b]), hm_v3_sub(f_pos[cv], f_pos[b]));
            f_nrm[b] = hm_v3_add(f_nrm[b], n2); f_nrm[dv] = hm_v3_add(f_nrm[dv], n2); f_nrm[cv] = hm_v3_add(f_nrm[cv], n2);
        }
    }
    for (int j = 0; j <= J_RINGS; j++) {
        float s = powf((float)j / (float)J_RINGS, 1.15f);
        float rim_snow = hm_proc_smooth((s - 0.68f) / 0.32f);
        for (int k = 0; k < N_ARCH; k++) {
            int idx = j * N_ARCH + k;
            hm_vec3 n = hm_v3_norm(f_nrm[idx]);
            f_nrm[idx] = n;
            float sn_face = hm_proc_smooth((n.y - 0.32f) / 0.28f);
            float sn_rim  = rim_snow * hm_proc_smooth((n.y - 0.05f) / 0.35f);
            float sn = hm_clampf(fmaxf(sn_face, sn_rim), 0.0f, 1.0f);
            f_snow[idx] = sn;
            f_col[idx] = hm_v3(hm_lerpf(0.36f, 0.94f, sn), hm_lerpf(0.36f, 0.96f, sn), hm_lerpf(0.38f, 0.99f, sn));
        }
    }
    for (int j = 0; j < J_RINGS; j++) {
        for (int k = 0; k < N_ARCH - 1; k++) {
            int a = j * N_ARCH + k, b = a + 1, cv = a + N_ARCH, dv = cv + 1;
            if (c->z_into_pos) {
                hm_pg_tri_uv(out, f_pos[a], f_nrm[a], f_u[a], f_v[a], f_col[a].x, f_col[a].y, f_col[a].z, f_snow[a],
                                  f_pos[cv], f_nrm[cv], f_u[cv], f_v[cv], f_col[cv].x, f_col[cv].y, f_col[cv].z, f_snow[cv],
                                  f_pos[b], f_nrm[b], f_u[b], f_v[b], f_col[b].x, f_col[b].y, f_col[b].z, f_snow[b],
                                  0.0f, HM_MAT_ROCK_FACE);
                hm_pg_tri_uv(out, f_pos[b], f_nrm[b], f_u[b], f_v[b], f_col[b].x, f_col[b].y, f_col[b].z, f_snow[b],
                                  f_pos[cv], f_nrm[cv], f_u[cv], f_v[cv], f_col[cv].x, f_col[cv].y, f_col[cv].z, f_snow[cv],
                                  f_pos[dv], f_nrm[dv], f_u[dv], f_v[dv], f_col[dv].x, f_col[dv].y, f_col[dv].z, f_snow[dv],
                                  0.0f, HM_MAT_ROCK_FACE);
            } else {
                hm_pg_tri_uv(out, f_pos[a], f_nrm[a], f_u[a], f_v[a], f_col[a].x, f_col[a].y, f_col[a].z, f_snow[a],
                                  f_pos[b], f_nrm[b], f_u[b], f_v[b], f_col[b].x, f_col[b].y, f_col[b].z, f_snow[b],
                                  f_pos[cv], f_nrm[cv], f_u[cv], f_v[cv], f_col[cv].x, f_col[cv].y, f_col[cv].z, f_snow[cv],
                                  0.0f, HM_MAT_ROCK_FACE);
                hm_pg_tri_uv(out, f_pos[b], f_nrm[b], f_u[b], f_v[b], f_col[b].x, f_col[b].y, f_col[b].z, f_snow[b],
                                  f_pos[dv], f_nrm[dv], f_u[dv], f_v[dv], f_col[dv].x, f_col[dv].y, f_col[dv].z, f_snow[dv],
                                  f_pos[cv], f_nrm[cv], f_u[cv], f_v[cv], f_col[cv].x, f_col[cv].y, f_col[cv].z, f_snow[cv],
                                  0.0f, HM_MAT_ROCK_FACE);
            }
        }
    }

    if (!c->include_tunnel) return;

    /* 3. Deep 9.5 m open vaulted rock tunnel transitioning into an illuminated stone-masonry dungeon antechamber!
     *    Looking in from the outdoor camp shows stone vaulting, descending flagstones, dressed stone archway jambs,
     *    flickering warm wall torches, and the recessed timber-and-iron dungeon door — matching Browser's visible interior! */
    const int T_STEPS = 11;
    const float t_depths[11] = { -0.05f, 0.75f, 1.65f, 2.55f, 3.45f, 4.35f, 5.35f, 6.45f, 7.55f, 8.65f, 9.60f };
    hm_vec3 tun_p[11 * 31], tun_n[11 * 31], tun_c[11 * 31];
    float   tun_e[11 * 31];
    for (int ti = 0; ti < T_STEPS; ti++) {
        float t = t_depths[ti];
        float drop_y = fmaxf(0.0f, t - 2.2f) * 0.22f;
        /* Warm torchlight peaking near the two interior wall torches (t = 3.3 m right, t = 6.2 m left) */
        float warm_r = expf(-((t - 3.3f) * (t - 3.3f)) / 7.5f);
        float warm_l = expf(-((t - 6.2f) * (t - 6.2f)) / 8.5f);
        float day_in = expf(-fmaxf(0.0f, t) * 0.34f);
        for (int k = 0; k < N_ARCH; k++) {
            float rough = (ti > 0 && ti + 1 < T_STEPS && k > 1 && k < 29)
                        ? (hm_proc_vnoise2(t * 1.15f, (float)k * 0.55f, 7) - 0.5f) * (t < 3.0f ? 0.26f : 0.12f) : 0.0f;
            float lat = in_lat[k] * (1.0f + rough * 0.12f);
            float vy  = in_y[k] - drop_y + rough * 0.14f;
            int idx = ti * N_ARCH + k;
            tun_p[idx] = cave_pt(c, sy, cy, lat, vy, t);
            tun_n[idx] = hm_v3(0.0f, 0.0f, 0.0f);
            float side_r = hm_clampf(0.5f + lat / (2.0f * CAVE_HW), 0.18f, 1.0f);
            float side_l = hm_clampf(0.5f - lat / (2.0f * CAVE_HW), 0.18f, 1.0f);
            float glow = fminf(1.0f, warm_r * side_r * 1.25f + warm_l * side_l * 1.15f);
            /* Stone masonry coursing modulation inside the deeper antechamber (`t >= 2.2 m`) */
            float block_v = 1.0f;
            if (t >= 2.2f) {
                float by_c = floorf((vy - y0 + drop_y) * 2.1f);
                float bx_c = floorf(t * 1.4f + (fmodf(by_c, 2.0f) > 0.5f ? 0.5f : 0.0f));
                float bh = hm_proc_vnoise2(bx_c * 3.7f, by_c * 5.3f, 19);
                float fy_m = fmodf(fabsf((vy - y0 + drop_y) * 2.1f), 1.0f);
                float mortar = (fy_m < 0.10f || fy_m > 0.90f) ? 0.42f : 1.0f;
                block_v = (0.76f + 0.36f * bh) * mortar;
            }
            float base_r = (0.30f * day_in + 0.62f * glow + 0.08f) * block_v;
            float base_g = (0.32f * day_in + 0.43f * glow + 0.08f) * block_v;
            float base_b = (0.36f * day_in + 0.24f * glow + 0.09f) * block_v;
            tun_c[idx] = hm_v3(base_r, base_g, base_b);
            tun_e[idx] = 0.06f + 0.58f * glow * block_v;
        }
    }
    for (int ti = 0; ti < T_STEPS - 1; ti++) {
        for (int k = 0; k < N_ARCH - 1; k++) {
            int a = ti * N_ARCH + k, b = a + 1, cv = a + N_ARCH, dv = cv + 1;
            hm_vec3 n1 = hm_v3_cross(hm_v3_sub(tun_p[cv], tun_p[a]), hm_v3_sub(tun_p[b], tun_p[a]));
            tun_n[a] = hm_v3_add(tun_n[a], n1); tun_n[cv] = hm_v3_add(tun_n[cv], n1); tun_n[b] = hm_v3_add(tun_n[b], n1);
            hm_vec3 n2 = hm_v3_cross(hm_v3_sub(tun_p[cv], tun_p[b]), hm_v3_sub(tun_p[dv], tun_p[b]));
            tun_n[b] = hm_v3_add(tun_n[b], n2); tun_n[cv] = hm_v3_add(tun_n[cv], n2); tun_n[dv] = hm_v3_add(tun_n[dv], n2);
        }
    }
    for (int idx = 0; idx < T_STEPS * N_ARCH; idx++) tun_n[idx] = hm_v3_norm(tun_n[idx]);
    for (int ti = 0; ti < T_STEPS - 1; ti++) {
        for (int k = 0; k < N_ARCH - 1; k++) {
            int a = ti * N_ARCH + k, b = a + 1, cv = a + N_ARCH, dv = cv + 1;
            float em = 0.25f * (tun_e[a] + tun_e[b] + tun_e[cv] + tun_e[dv]);
            hm_pg_tri_uv(out, tun_p[a], tun_n[a], 0, 0, tun_c[a].x, tun_c[a].y, tun_c[a].z, 0.0f,
                              tun_p[cv], tun_n[cv], 0, 1, tun_c[cv].x, tun_c[cv].y, tun_c[cv].z, 0.0f,
                              tun_p[b], tun_n[b], 1, 0, tun_c[b].x, tun_c[b].y, tun_c[b].z, 0.0f,
                              em, HM_MAT_DUNG_WALL);
            hm_pg_tri_uv(out, tun_p[b], tun_n[b], 1, 0, tun_c[b].x, tun_c[b].y, tun_c[b].z, 0.0f,
                              tun_p[cv], tun_n[cv], 0, 1, tun_c[cv].x, tun_c[cv].y, tun_c[cv].z, 0.0f,
                              tun_p[dv], tun_n[dv], 1, 1, tun_c[dv].x, tun_c[dv].y, tun_c[dv].z, 0.0f,
                              em, HM_MAT_DUNG_WALL);
        }
    }

    /* 4. Descending lit flagstone tunnel floor (-0.55 .. 9.60 m) + grounded threshold apron */
    const int FL_NX = 9, FL_NZ = 12;
    hm_vec3 fl_p[12 * 9], fl_c[12 * 9];
    float   fl_e[12 * 9];
    hm_vec3 fl_up = hm_v3(0.0f, 1.0f, 0.0f);
    for (int fz = 0; fz < FL_NZ; fz++) {
        float ft = (float)fz / (float)(FL_NZ - 1);
        float t = -0.55f + ft * 10.15f;
        float drop_y = fmaxf(0.0f, t - 2.2f) * 0.22f;
        float warm = expf(-((t - 4.9f) * (t - 4.9f)) / 9.0f) + 0.9f * expf(-((t - 7.4f) * (t - 7.4f)) / 9.0f);
        float day_in = expf(-fmaxf(0.0f, t) * 0.35f);
        for (int fx = 0; fx < FL_NX; fx++) {
            float lat = -CAVE_HW - 0.15f + ((float)fx / (float)(FL_NX - 1)) * (2.0f * CAVE_HW + 0.30f);
            float tile_v = 0.84f + 0.22f * hm_proc_vnoise2(floorf(lat * 1.3f), floorf(t * 1.1f), 29);
            int idx = fz * FL_NX + fx;
            fl_p[idx] = cave_pt(c, sy, cy, lat, y0 - drop_y - 0.04f, t);
            fl_c[idx] = hm_v3((0.24f * day_in + 0.36f * warm + 0.06f) * tile_v,
                              (0.26f * day_in + 0.27f * warm + 0.06f) * tile_v,
                              (0.30f * day_in + 0.17f * warm + 0.07f) * tile_v);
            fl_e[idx] = 0.03f + 0.28f * fminf(1.0f, warm);
        }
    }
    for (int fz = 0; fz < FL_NZ - 1; fz++) {
        for (int fx = 0; fx < FL_NX - 1; fx++) {
            int a = fz * FL_NX + fx, b = a + 1, cv = a + FL_NX, dv = cv + 1;
            float em = 0.25f * (fl_e[a] + fl_e[b] + fl_e[cv] + fl_e[dv]);
            hm_pg_tri_uv(out, fl_p[a], fl_up, 0, 0, fl_c[a].x, fl_c[a].y, fl_c[a].z, 0.0f,
                              fl_p[cv], fl_up, 0, 1, fl_c[cv].x, fl_c[cv].y, fl_c[cv].z, 0.0f,
                              fl_p[b], fl_up, 1, 0, fl_c[b].x, fl_c[b].y, fl_c[b].z, 0.0f,
                              em, HM_MAT_DUNG_FLOOR);
            hm_pg_tri_uv(out, fl_p[b], fl_up, 1, 0, fl_c[b].x, fl_c[b].y, fl_c[b].z, 0.0f,
                              fl_p[cv], fl_up, 0, 1, fl_c[cv].x, fl_c[cv].y, fl_c[cv].z, 0.0f,
                              fl_p[dv], fl_up, 1, 1, fl_c[dv].x, fl_c[dv].y, fl_c[dv].z, 0.0f,
                              em, HM_MAT_DUNG_FLOOR);
        }
    }

    /* 5. Dressed stone inner masonry archway jambs + lintel (t = 4.2 m) + recessed oak dungeon door (t = 9.4 m) */
    {
        float arch_t = 4.2f, arch_y = y0 - fmaxf(0.0f, arch_t - 2.2f) * 0.22f;
        for (int s = -1; s <= 1; s += 2) {
            hm_vec3 jp = cave_pt(c, sy, cy, (float)s * (CAVE_HW - 0.34f), arch_y + 1.55f, arch_t);
            hm_pg_box_xform(out, jp, c->yaw, 0, 0, 0, 0.56f, 3.3f, 0.58f, 0.44f, 0.37f, 0.29f, 0.28f, 0.0f, HM_MAT_DUNG_WALL);
        }
        hm_vec3 lp = cave_pt(c, sy, cy, 0.0f, arch_y + 3.25f, arch_t);
        hm_pg_box_xform(out, lp, c->yaw, 0, 0, 0, CAVE_HW * 2.0f - 0.1f, 0.52f, 0.62f, 0.44f, 0.37f, 0.29f, 0.28f, 0.0f, HM_MAT_DUNG_WALL);

        /* Recessed heavy oak door with iron bands + dark stone backing at t = 9.45 m */
        float dt = 9.45f, dy = y0 - fmaxf(0.0f, dt - 2.2f) * 0.22f;
        hm_vec3 dp = cave_pt(c, sy, cy, 0.0f, dy + 1.65f, dt);
        hm_pg_box_xform(out, dp, c->yaw, 0, 0, 0, 2.2f, 3.3f, 0.24f, 0.34f, 0.21f, 0.12f, 0.18f, 0.0f, HM_MAT_WOOD);
        hm_pg_box_xform(out, cave_pt(c, sy, cy, 0.0f, dy + 0.9f, dt - 0.14f), c->yaw, 0, 0, 0, 2.1f, 0.14f, 0.06f, 0.16f, 0.17f, 0.19f, 0.08f, 0.0f, HM_MAT_IRON);
        hm_pg_box_xform(out, cave_pt(c, sy, cy, 0.0f, dy + 2.3f, dt - 0.14f), c->yaw, 0, 0, 0, 2.1f, 0.14f, 0.06f, 0.16f, 0.17f, 0.19f, 0.08f, 0.0f, HM_MAT_IRON);

        /* Back seal right behind the oak doorway so no sky leaks behind the tunnel */
        hm_vec3 seal_c = cave_pt(c, sy, cy, 0.0f, dy + 1.5f, 9.60f);
        for (int k = 0; k < N_ARCH - 1; k++) {
            hm_vec3 p0 = cave_pt(c, sy, cy, in_lat[k], in_y[k] - (y0 - dy), 9.60f);
            hm_vec3 p1 = cave_pt(c, sy, cy, in_lat[k + 1], in_y[k + 1] - (y0 - dy), 9.60f);
            hm_pg_tri(out, seal_c, p0, p1, 0.16f, 0.13f, 0.11f, 0.06f, 0.0f, HM_MAT_DUNG_WALL);
        }
        hm_pg_tri(out, seal_c,
                  cave_pt(c, sy, cy, in_lat[N_ARCH - 1], in_y[N_ARCH - 1] - (y0 - dy), 9.60f),
                  cave_pt(c, sy, cy, in_lat[0], in_y[0] - (y0 - dy), 9.60f),
                  0.16f, 0.13f, 0.11f, 0.06f, 0.0f, HM_MAT_DUNG_WALL);
    }

    /* 6. Two glowing wrought-iron wall torches visible inside the tunnel (t = 3.3 m right, t = 6.2 m left) */
    {
        const float t_ts[2] = { 3.3f, 6.2f };
        const float t_side[2] = { 1.0f, -1.0f };
        for (int ti = 0; ti < 2; ti++) {
            float tt = t_ts[ti];
            float fy = y0 - fmaxf(0.0f, tt - 2.2f) * 0.22f;
            float lat = t_side[ti] * (CAVE_HW - 0.36f);
            hm_vec3 wp = cave_pt(c, sy, cy, lat, fy + 2.15f, tt);
            hm_pg_box_xform(out, wp, c->yaw, 0, -0.22f, 0, 0.12f, 0.44f, 0.12f, 0.22f, 0.15f, 0.09f, 0.10f, 0.0f, HM_MAT_WOOD);
            hm_pg_box_xform(out, wp, c->yaw, 0, 0.02f, 0, 0.24f, 0.14f, 0.24f, 0.16f, 0.17f, 0.19f, 0.10f, 0.0f, HM_MAT_IRON);
            hm_pg_flame_pyramid(out, wp.x, wp.y + 0.08f, wp.z, 1.35f);
        }
    }
}

void hm_proc_build_dungeon(const hm_proc_dungeon_desc *d, hm_proc_geom *out) {
    if (!d || !out) return;
    hm_vec3 o = hm_v3(0.0f, 0.0f, 0.0f);

    if (d->mode == 1) {
        /* 130 m Vaulted Glowing Glacial Crystal Cavern (`slopeDeeps.ts`) */
        for (int s = 0; s < 28; s++) {
            float z0 = -6.0f + (float)s * 5.0f, z1 = z0 + 5.2f;
            float w = 8.2f + sinf((float)s * 0.45f) * 2.2f;
            hm_pg_box_xform(out, o, 0, 0, -0.4f, 0.5f * (z0 + z1), w * 2.0f, 0.8f, 5.2f, 0.20f, 0.24f, 0.30f, 0.0f, 0.0f, HM_MAT_DUNG_FLOOR);
            float cutH = 3.8f;
            hm_pg_box_xform(out, o, 0, -w, cutH * 0.5f, 0.5f * (z0 + z1), 1.4f, cutH, 5.2f, 0.22f, 0.24f, 0.30f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
            hm_pg_box_xform(out, o, 0,  w, cutH * 0.5f, 0.5f * (z0 + z1), 1.4f, cutH, 5.2f, 0.22f, 0.24f, 0.30f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
            hm_pg_box_xform(out, o, 0, -w, cutH + 0.06f, 0.5f * (z0 + z1), 1.5f, 0.12f, 5.2f, 0.04f, 0.045f, 0.06f, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
            hm_pg_box_xform(out, o, 0,  w, cutH + 0.06f, 0.5f * (z0 + z1), 1.5f, 0.12f, 5.2f, 0.04f, 0.045f, 0.06f, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
            if (s % 2 == 0) {
                hm_pg_box_xform(out, o, 0.4f, -w + 1.0f, 2.2f, z0 + 2.0f, 0.6f, 2.4f, 0.6f, 0.28f, 0.78f, 1.0f, 1.5f, 0.0f, HM_MAT_GLASS);
                hm_pg_box_xform(out, o, -0.4f,  w - 1.0f, 2.2f, z0 + 3.5f, 0.6f, 2.4f, 0.6f, 0.28f, 0.78f, 1.0f, 1.5f, 0.0f, HM_MAT_GLASS);
            }
        }
        hm_pg_box_xform(out, o, 0, 0, 3.0f, 128.0f, 7.0f, 6.0f, 0.8f, 0.72f, 0.92f, 1.0f, 2.2f, 0.0f, HM_MAT_GLASS);
        return;
    }

    const float floor_r = 0.34f, floor_g = 0.32f, floor_b = 0.30f;
    const float wall_r  = 0.38f, wall_g  = 0.36f, wall_b  = 0.33f;
    const float cap_r   = 0.04f, cap_g   = 0.045f, cap_b  = 0.055f;
    const float lip_r   = 0.26f, lip_g   = 0.24f, lip_b   = 0.21f;
    const float iron_r  = 0.16f, iron_g  = 0.17f, iron_b  = 0.19f;

    int rc = d->room_count > HM_PROC_MAX_ROOMS ? HM_PROC_MAX_ROOMS : d->room_count;
    for (int i = 0; i < rc; i++) {
        const hm_proc_droom *r = &d->rooms[i];
        float w = r->x1 - r->x0, l = r->z1 - r->z0;
        float cx = 0.5f * (r->x0 + r->x1), cz = 0.5f * (r->z0 + r->z1);
        float fy = r->floor_y;

        if (r->tag == HM_PROC_ROOM_CHASM) {
            hm_pg_box_xform(out, o, 0, cx, fy - 0.35f, cz, 4.2f, 0.7f, l + 0.6f, floor_r, floor_g, floor_b, 0.0f, 0.0f, HM_MAT_DUNG_FLOOR);
            hm_pg_box_xform(out, o, 0, cx - 2.0f, fy + 0.55f, cz, 0.25f, 0.8f, l, 0.30f, 0.29f, 0.28f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
            hm_pg_box_xform(out, o, 0, cx + 2.0f, fy + 0.55f, cz, 0.25f, 0.8f, l, 0.30f, 0.29f, 0.28f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
            hm_pg_box_xform(out, o, 0, cx, fy - 7.5f, cz, w + 1.0f, 0.8f, l, 0.03f, 0.04f, 0.07f, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
        } else {
            hm_pg_box_xform(out, o, 0, cx, fy - 0.4f, cz, w + 1.0f, 0.8f, l + 0.5f, floor_r, floor_g, floor_b, 0.0f, 0.0f, HM_MAT_DUNG_FLOOR);
        }
        if (r->tag == HM_PROC_ROOM_FLOODED) {
            hm_pg_box_xform(out, o, 0, cx, fy + 0.08f, cz, w - 0.6f, 0.12f, l - 0.6f, 0.14f, 0.38f, 0.58f, 0.25f, 0.0f, HM_MAT_GLASS);
        }
        float cutY = fy + 3.6f;
        if (r->tag == HM_PROC_ROOM_SHAFT) {
            hm_pg_box_xform(out, o, 0, cx, fy + 2.2f, cz, 3.2f, 4.4f, 3.2f, 0.72f, 0.86f, 1.0f, 0.42f, 0.0f, HM_MAT_GLASS);
        }

        /* Side ashlar masonry walls + dark obsidian cutaway caps + crisp chiseled stone inner lip */
        hm_pg_box_xform(out, o, 0, r->x0 - 0.5f, 0.5f * (fy + cutY), cz, 1.0f, cutY - fy, l, wall_r, wall_g, wall_b, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
        hm_pg_box_xform(out, o, 0, r->x1 + 0.5f, 0.5f * (fy + cutY), cz, 1.0f, cutY - fy, l, wall_r, wall_g, wall_b, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
        hm_pg_box_xform(out, o, 0, r->x0 - 0.65f, cutY + 0.06f, cz, 1.45f, 0.12f, l + 0.3f, cap_r, cap_g, cap_b, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
        hm_pg_box_xform(out, o, 0, r->x1 + 0.65f, cutY + 0.06f, cz, 1.45f, 0.12f, l + 0.3f, cap_r, cap_g, cap_b, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
        hm_pg_box_xform(out, o, 0, r->x0 + 0.04f, cutY + 0.07f, cz, 0.14f, 0.10f, l + 0.1f, lip_r, lip_g, lip_b, 0.0f, 0.0f, HM_MAT_DUNG_LIP);
        hm_pg_box_xform(out, o, 0, r->x1 - 0.04f, cutY + 0.07f, cz, 0.14f, 0.10f, l + 0.1f, lip_r, lip_g, lip_b, 0.0f, 0.0f, HM_MAT_DUNG_LIP);

        /* Continuous stepped stone wall baseboards */
        hm_pg_box_xform(out, o, 0, r->x0 + 0.11f, fy + 0.15f, cz, 0.22f, 0.30f, l, wall_r * 0.86f, wall_g * 0.86f, wall_b * 0.86f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
        hm_pg_box_xform(out, o, 0, r->x1 - 0.11f, fy + 0.15f, cz, 0.22f, 0.30f, l, wall_r * 0.86f, wall_g * 0.86f, wall_b * 0.86f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);

        /* Perimeter wall pilasters / buttresses */
        for (float pz = r->z0 + 3.5f; pz <= r->z1 - 3.0f; pz += 6.0f) {
            if (r->tag == HM_PROC_ROOM_ALCOVE) continue;
            for (int si = 0; si < 2; si++) {
                float px_w = (si == 0) ? (r->x0 + 0.16f) : (r->x1 - 0.16f);
                hm_pg_box_xform(out, o, 0, px_w, fy + 0.20f, pz, 0.42f, 0.40f, 0.68f, wall_r * 0.90f, wall_g * 0.90f, wall_b * 0.90f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
                hm_pg_box_xform(out, o, 0, px_w, 0.5f * (fy + cutY), pz, 0.32f, cutY - fy, 0.54f, wall_r * 1.04f, wall_g * 1.04f, wall_b * 1.04f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
                hm_pg_box_xform(out, o, 0, px_w, cutY + 0.06f, pz, 0.36f, 0.12f, 0.58f, cap_r, cap_g, cap_b, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
            }
        }

        /* Inter-room doorway partition piers */
        if (i > 0 && r->tag != HM_PROC_ROOM_ALCOVE && w > 5.8f) {
            float pw = fmaxf(0.8f, (w - 4.4f) * 0.5f);
            for (int si = -1; si <= 1; si += 2) {
                float px_j = (si < 0) ? (r->x0 + pw * 0.5f) : (r->x1 - pw * 0.5f);
                hm_pg_box_xform(out, o, 0, px_j, 0.5f * (fy + cutY), r->z0, pw, cutY - fy, 0.95f, wall_r, wall_g, wall_b, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
                hm_pg_box_xform(out, o, 0, px_j, cutY + 0.06f, r->z0, pw + 0.12f, 0.12f, 1.05f, cap_r, cap_g, cap_b, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
            }
        }

        /* 4-part tiered pillars in large halls */
        if (w > 12.0f && r->tag != HM_PROC_ROOM_ALCOVE) {
            float xs[2] = { r->x0 + 2.4f, r->x1 - 2.4f };
            float zs[2] = { cz - 4.0f, cz + 4.0f };
            for (int xi = 0; xi < 2; xi++) {
                for (int zi = 0; zi < 2; zi++) {
                    float px = xs[xi], pz = zs[zi];
                    hm_pg_box_xform(out, o, 0, px, fy + 0.22f, pz, 1.62f, 0.44f, 1.62f, wall_r * 0.92f, wall_g * 0.92f, wall_b * 0.92f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
                    hm_pg_box_xform(out, o, 0, px, 0.5f * (fy + cutY), pz, 1.08f, cutY - fy, 1.08f, wall_r * 1.05f, wall_g * 1.05f, wall_b * 1.05f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
                    hm_pg_box_xform(out, o, 0, px, cutY - 0.22f, pz, 1.32f, 0.34f, 1.32f, wall_r * 1.08f, wall_g * 1.08f, wall_b * 1.08f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
                    hm_pg_box_xform(out, o, 0, px, cutY + 0.06f, pz, 1.24f, 0.12f, 1.24f, cap_r, cap_g, cap_b, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
                }
            }
        }

        /* Weathered crimson-and-gold woven floor runner */
        if ((r->tag == HM_PROC_ROOM_CAMP || r->tag == HM_PROC_ROOM_SHAFT || r->tag == HM_PROC_ROOM_TOMB) && l > 8.0f) {
            float rl = l - 3.4f;
            hm_pg_box_xform(out, o, 0, cx, fy + 0.012f, cz, 1.82f, 0.022f, rl + 0.18f, 0.68f, 0.54f, 0.20f, 0.0f, 0.0f, HM_MAT_GOLD);
            hm_pg_box_xform(out, o, 0, cx, fy + 0.018f, cz, 1.50f, 0.026f, rl,         0.42f, 0.10f, 0.10f, 0.0f, 0.0f, HM_MAT_FABRIC);
        }

        /* Corner rubble / bone accents */
        if (r->tag != HM_PROC_ROOM_ALCOVE) {
            hm_pg_box_xform(out, o, 0.4f, r->x0 + 1.1f, fy + 0.07f, r->z0 + 2.2f, 0.42f, 0.14f, 0.32f, 0.58f, 0.55f, 0.48f, 0.0f, 0.0f, HM_MAT_STONE);
            hm_pg_box_xform(out, o, -0.5f, r->x1 - 1.2f, fy + 0.05f, r->z1 - 2.6f, 0.34f, 0.10f, 0.12f, 0.66f, 0.62f, 0.52f, 0.0f, 0.0f, HM_MAT_STONE);
        }

        if (r->tag == HM_PROC_ROOM_CAMP) {
            for (int st = 0; st < 8; st++) {
                float a = (float)st * (6.2831853f / 8.0f);
                hm_pg_box_xform(out, o, a, 2.2f + cosf(a) * 0.85f, 0.16f, 4.5f + sinf(a) * 0.85f, 0.34f, 0.30f, 0.32f, 0.36f, 0.35f, 0.34f, 0.0f, 0.0f, HM_MAT_STONE);
            }
            hm_pg_flame_pyramid(out, 2.2f, 0.24f, 4.5f, 1.45f);
            hm_pg_box_xform(out, o, 0.0f, 2.2f, 0.95f, 4.5f, 0.58f, 0.46f, 0.58f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
            hm_pg_box_xform(out, o, 0.25f, -3.9f, 0.42f, 2.8f, 0.85f, 0.84f, 0.85f, 0.44f, 0.30f, 0.17f, 0.0f, 0.0f, HM_MAT_WOOD);
            hm_pg_box_xform(out, o, -0.15f, -3.8f, 1.18f, 2.9f, 0.68f, 0.68f, 0.68f, 0.48f, 0.33f, 0.19f, 0.0f, 0.0f, HM_MAT_WOOD);
            for (int bi = 0; bi < 3; bi++) {
                float bx = -4.8f + (float)bi * 0.82f, bz = 5.4f + (bi == 1 ? 0.45f : 0.0f);
                hm_pg_box_xform(out, o, 0.2f * (float)bi, bx, 0.44f, bz, 0.62f, 0.88f, 0.62f, 0.46f, 0.31f, 0.18f, 0.0f, 0.0f, HM_MAT_WOOD);
                hm_pg_box_xform(out, o, 0.2f * (float)bi, bx, 0.22f, bz, 0.66f, 0.07f, 0.66f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
                hm_pg_box_xform(out, o, 0.2f * (float)bi, bx, 0.66f, bz, 0.66f, 0.07f, 0.66f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
            }
            for (int si = -1; si <= 1; si += 2) {
                float bx = (si < 0) ? (r->x0 + 0.08f) : (r->x1 - 0.08f);
                hm_pg_box_xform(out, o, 0, bx, 2.1f, 10.5f, 0.08f, 1.9f, 1.05f, 0.56f, 0.11f, 0.11f, 0.0f, 0.0f, HM_MAT_FABRIC);
                hm_pg_box_xform(out, o, 0, bx, 3.08f, 10.5f, 0.12f, 0.12f, 1.20f, 0.68f, 0.54f, 0.20f, 0.0f, 0.0f, HM_MAT_GOLD);
            }
            hm_pg_box_xform(out, o, 0.5f, d->hermit_x, 0.22f, d->hermit_z, 1.3f, 0.44f, 0.65f, 0.38f, 0.25f, 0.14f, 0.0f, 0.0f, HM_MAT_WOOD);
            hm_pg_box_xform(out, o, 0.0f, d->hermit_x + 0.9f, 0.35f, d->hermit_z - 0.5f, 0.22f, 0.30f, 0.22f, 1.0f, 0.78f, 0.28f, 2.0f, 0.0f, HM_MAT_FLAME);
        } else if (r->tag == HM_PROC_ROOM_FLOODED || r->tag == HM_PROC_ROOM_CHASM) {
            for (int mi = 0; mi < 6; mi++) {
                float mx = (mi % 2 == 0 ? r->x0 + 1.4f : r->x1 - 1.4f) + ((float)(mi % 3) - 1.0f) * 0.45f;
                float mz = r->z0 + 4.5f + (float)mi * 3.4f;
                hm_pg_box_xform(out, o, 0, mx, 0.24f, mz, 0.14f, 0.48f, 0.14f, 0.72f, 0.80f, 0.85f, 0.2f, 0.0f, HM_MAT_STONE);
                hm_pg_box_xform(out, o, 0, mx, 0.54f, mz, 0.46f, 0.18f, 0.46f, 0.24f, 0.86f, 1.00f, 1.8f, 0.0f, HM_MAT_GLASS);
            }
            hm_pg_box_xform(out, o, 0.2f, r->x0 + 1.8f, 1.4f, cz, 0.75f, 2.8f, 0.45f, 0.30f, 0.33f, 0.38f, 0.0f, 0.0f, HM_MAT_STONE);
            hm_pg_box_xform(out, o, 0.2f, r->x0 + 1.8f, 1.6f, cz + 0.24f, 0.26f, 1.4f, 0.06f, 0.32f, 0.88f, 1.00f, 2.2f, 0.0f, HM_MAT_GLASS);
            hm_pg_box_xform(out, o, 0, r->x1 - 2.1f, 0.06f, cz, 1.2f, 0.08f, 7.5f, 0.24f, 0.25f, 0.28f, 0.0f, 0.0f, HM_MAT_IRON);
            hm_pg_box_xform(out, o, 0, r->x1 - 2.1f, 0.65f, cz + 1.2f, 1.15f, 0.85f, 1.75f, 0.40f, 0.26f, 0.15f, 0.0f, 0.0f, HM_MAT_WOOD);
            hm_pg_box_xform(out, o, 0, r->x1 - 2.1f, 1.12f, cz + 1.2f, 0.85f, 0.32f, 1.20f, 0.94f, 0.76f, 0.22f, 0.8f, 0.0f, HM_MAT_GOLD);
        } else if (r->tag == HM_PROC_ROOM_TOMB) {
            hm_pg_box_xform(out, o, 0, 0.0f, 0.24f, cz + 4.5f, 7.2f, 0.48f, 5.2f, 0.30f, 0.31f, 0.35f, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
            hm_pg_box_xform(out, o, 0, 0.0f, 0.95f, cz + 4.5f, 2.6f, 1.05f, 4.0f, 0.38f, 0.40f, 0.44f, 0.0f, 0.0f, HM_MAT_STONE);
            hm_pg_box_xform(out, o, 0, 0.0f, 1.56f, cz + 4.5f, 2.8f, 0.22f, 4.2f, 0.46f, 0.48f, 0.52f, 0.0f, 0.0f, HM_MAT_STONE);
            for (int s = -1; s <= 1; s += 2) {
                float sx = (float)s * 6.8f;
                hm_pg_box_xform(out, o, 0, sx, 2.4f, cz + 2.0f, 1.1f, 4.8f, 1.1f, 0.26f, 0.28f, 0.34f, 0.0f, 0.0f, HM_MAT_STONE);
                hm_pg_box_xform(out, o, 0, sx, 4.9f, cz + 2.0f, 0.55f, 0.65f, 0.55f, 0.42f, 0.88f, 1.00f, 1.9f, 0.0f, HM_MAT_GLASS);
                hm_pg_box_xform(out, o, 0, (float)s * 10.2f, 4.2f, cz - 2.0f, 0.12f, 3.8f, 1.4f, 0.76f, 0.14f, 0.14f, 0.0f, 0.0f, HM_MAT_FABRIC);
                hm_pg_box_xform(out, o, 0, (float)s * 10.2f, 4.2f, cz + 6.0f, 0.12f, 3.8f, 1.4f, 0.76f, 0.14f, 0.14f, 0.0f, 0.0f, HM_MAT_FABRIC);
                hm_pg_box_xform(out, o, 0.4f, (float)s * 4.2f, 0.24f, cz + 6.8f, 1.5f, 0.48f, 1.4f, 0.96f, 0.78f, 0.20f, 1.1f, 0.0f, HM_MAT_GOLD);
                hm_pg_box_xform(out, o, -0.3f, (float)s * 4.5f, 0.52f, cz + 6.5f, 0.45f, 0.35f, 0.45f, 0.28f, 0.94f, 0.52f, 1.8f, 0.0f, HM_MAT_GLASS);
            }
        }
    }

    if (rc > 0) {
        hm_pg_box_xform(out, o, 0, 0.0f, 1.8f, -4.2f, 14.0f, 3.6f, 1.0f, wall_r, wall_g, wall_b, 0.0f, 0.0f, HM_MAT_DUNG_WALL);
        hm_pg_box_xform(out, o, 0, 0.0f, 3.66f, -4.2f, 14.4f, 0.12f, 1.35f, cap_r, cap_g, cap_b, 0.0f, 0.0f, HM_MAT_DUNG_CAP);
        hm_pg_box_xform(out, o, 0, 0.0f, 3.67f, -3.65f, 13.0f, 0.10f, 0.14f, lip_r, lip_g, lip_b, 0.0f, 0.0f, HM_MAT_DUNG_LIP);
    }

    int tc = d->torch_count > HM_PROC_MAX_TORCH ? HM_PROC_MAX_TORCH : d->torch_count;
    for (int i = 0; i < tc; i++) {
        float tx = d->torch_xyz[i * 3 + 0];
        float ty = d->torch_xyz[i * 3 + 1];
        float tz = d->torch_xyz[i * 3 + 2];
        float wall_x = tx;
        for (int ri = 0; ri < rc; ri++) {
            const hm_proc_droom *rr = &d->rooms[ri];
            if (tz >= rr->z0 - 0.5f && tz <= rr->z1 + 0.5f && rr->tag != HM_PROC_ROOM_ALCOVE) {
                wall_x = (tx < 0.0f) ? rr->x0 : rr->x1;
                break;
            }
        }
        float arm_cx = 0.5f * (wall_x + tx);
        float arm_w = fabsf(tx - wall_x) + 0.14f;
        hm_pg_box_xform(out, o, 0, wall_x, ty - 0.42f, tz, 0.10f, 0.36f, 0.16f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
        hm_pg_box_xform(out, o, 0, arm_cx, ty - 0.44f, tz, arm_w, 0.07f, 0.07f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
        hm_pg_box_xform(out, o, 0, tx,     ty - 0.36f, tz, 0.09f, 0.42f, 0.09f, 0.24f, 0.15f, 0.09f, 0.0f, 0.0f, HM_MAT_WOOD);
        hm_pg_box_xform(out, o, 0, tx,     ty - 0.12f, tz, 0.22f, 0.14f, 0.22f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
        hm_pg_flame_pyramid(out, tx, ty - 0.06f, tz, 1.0f);
    }

    for (int i = 0; i < 3; i++) {
        if (d->brazier_z[i] <= 0.01f) continue;
        bool lit = (i < d->braziers_lit);
        hm_pg_box_xform(out, o, 0, 0.0f, 0.55f, d->brazier_z[i], 0.85f, 1.1f, 0.85f, wall_r * 0.72f, wall_g * 0.72f, wall_b * 0.72f, 0.0f, 0.0f, HM_MAT_STONE);
        hm_pg_box_xform(out, o, 0, 0.0f, 1.15f, d->brazier_z[i], 1.05f, 0.26f, 1.05f, iron_r, iron_g, iron_b, 0.0f, 0.0f, HM_MAT_IRON);
        if (lit) hm_pg_flame_pyramid(out, 0.0f, 1.28f, d->brazier_z[i], 1.35f);
        else     hm_pg_box_xform(out, o, 0, 0.0f, 1.28f, d->brazier_z[i], 0.65f, 0.14f, 0.65f, 0.18f, 0.16f, 0.18f, 0.0f, 0.0f, HM_MAT_IRON);
    }

    if (!d->door_unlocked && d->locked_door_z > 1.0f) {
        for (int b = -3; b <= 3; b++) {
            hm_pg_box_xform(out, o, 0, (float)b * 0.95f, 3.2f, d->locked_door_z, 0.22f, 6.4f, 0.22f, 0.22f, 0.24f, 0.28f, 0.0f, 0.0f, HM_MAT_IRON);
        }
        hm_pg_box_xform(out, o, 0, 0.0f, 2.2f, d->locked_door_z, 6.4f, 0.28f, 0.28f, 0.24f, 0.24f, 0.28f, 0.0f, 0.0f, HM_MAT_IRON);
        hm_pg_box_xform(out, o, 0, 0.0f, 4.4f, d->locked_door_z, 6.4f, 0.28f, 0.28f, 0.24f, 0.24f, 0.28f, 0.0f, 0.0f, HM_MAT_IRON);
    }

    if (!d->has_key && (d->key_x != 0.0f || d->key_z != 0.0f)) {
        hm_pg_box_xform(out, o, 0, d->key_x, 0.55f, d->key_z, 0.9f, 1.1f, 0.9f, 0.32f, 0.32f, 0.36f, 0.0f, 0.0f, HM_MAT_STONE);
        hm_pg_box_xform(out, o, 0.4f, d->key_x, 1.45f, d->key_z, 0.55f, 0.22f, 0.22f, 1.0f, 0.85f, 0.18f, 2.2f, 0.0f, HM_MAT_GOLD);
    }

    if (d->captive_present && !d->captive_freed) {
        for (int b = -1; b <= 1; b++) {
            hm_pg_box_xform(out, o, 0, d->captive_x + (float)b * 0.7f, 1.2f, d->captive_z - 0.9f, 0.10f, 2.4f, 0.10f, 0.26f, 0.28f, 0.32f, 0.0f, 0.0f, HM_MAT_IRON);
        }
    }

    if (d->chest_x != 0.0f || d->chest_z != 0.0f) {
        hm_pg_box_xform(out, o, 0, d->chest_x, 0.65f, d->chest_z, 2.2f, 1.3f, 1.4f,
                        d->chest_opened ? 0.55f : 0.96f, d->chest_opened ? 0.42f : 0.76f, 0.18f, d->chest_opened ? 0.15f : 1.4f, 0.0f, HM_MAT_GOLD);
    }

    if (d->include_escape_tunnel) {
        for (int s = 0; s < 38; s++) {
            float a0 = (float)s * 4.0f, a1 = a0 + 4.2f;
            float x0 = sinf(a0 * 0.065f) * 6.0f, x1 = sinf(a1 * 0.065f) * 6.0f;
            float y0 = -a0 * 0.16f, y1 = -a1 * 0.16f;
            float z0 = 100.0f + a0, z1 = 100.0f + a1;
            float hw = 4.6f, ch = 5.4f;
            hm_vec3 fl0 = hm_v3(x0 - hw, y0, z0), fr0 = hm_v3(x0 + hw, y0, z0);
            hm_vec3 fl1 = hm_v3(x1 - hw, y1, z1), fr1 = hm_v3(x1 + hw, y1, z1);
            hm_vec3 cl0 = hm_v3(x0 - hw * 0.8f, y0 + ch, z0), cr0 = hm_v3(x0 + hw * 0.8f, y0 + ch, z0);
            hm_vec3 cl1 = hm_v3(x1 - hw * 0.8f, y1 + ch, z1), cr1 = hm_v3(x1 + hw * 0.8f, y1 + ch, z1);
            hm_pg_quad(out, fl0, fr0, fr1, fl1, 0.58f, 0.84f, 0.98f, 0.40f, 0.0f, HM_MAT_GLASS);
            hm_pg_quad(out, fl0, fl1, cl1, cl0, 0.34f, 0.66f, 0.92f, 0.30f, 0.0f, HM_MAT_GLASS);
            hm_pg_quad(out, fr1, fr0, cr0, cr1, 0.34f, 0.66f, 0.92f, 0.30f, 0.0f, HM_MAT_GLASS);
            hm_pg_quad(out, cl0, cl1, cr1, cr0, 0.26f, 0.56f, 0.86f, 0.24f, 0.0f, HM_MAT_GLASS);
        }
    }
}
