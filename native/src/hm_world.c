#include "hm_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t wrng_next(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static inline float wrng_f(uint32_t *s) {
    return (float)(wrng_next(s) & 0x00FFFFFFu) / 16777216.0f;
}

/* ---------------- Lightweight Village JSON Loader (`g2-threewaters.json`) ---------------- */

static const char *find_key(const char *s, const char *end, const char *key) {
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

static bool parse_num_at(const char *p, const char *end, float *out) {
    if (!p || p >= end) return false;
    char *ep = NULL;
    double v = strtod(p, &ep);
    if (ep == p) return false;
    *out = (float)v;
    return true;
}

static void load_village(hm_world *w, const hm_slice *slice, const char *path) {
    if (!path || !path[0]) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 * 1024 * 1024) { fclose(f); return; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    const char *end = buf + n;

    /* 1. Parse `"houses":[ { ... }, ... ]` */
    const char *hp = find_key(buf, end, "houses");
    if (hp && *hp == '[') {
        const char *p = hp + 1;
        while (p < end && *p != ']' && w->house_count < HM_MAX_HOUSES) {
            while (p < end && *p != '{' && *p != ']') p++;
            if (p >= end || *p == ']') break;
            const char *obj_start = p;
            int depth = 0;
            while (p < end) {
                if (*p == '{') depth++;
                else if (*p == '}') { depth--; p++; if (depth == 0) break; continue; }
                p++;
            }
            const char *obj_end = p;

            hm_house h;
            memset(&h, 0, sizeof(h));
            h.w = 7.0f; h.d = 6.0f; h.storeys = 2;
            h.r = 0.78f; h.g = 0.66f; h.b = 0.48f;

            float fx = 0, fz = 0, fy = 0, st = 2;
            if (!parse_num_at(find_key(obj_start, obj_end, "x"), obj_end, &fx)) continue;
            if (!parse_num_at(find_key(obj_start, obj_end, "z"), obj_end, &fz)) continue;
            h.x = fx; h.z = fz;
            if (parse_num_at(find_key(obj_start, obj_end, "y"), obj_end, &fy)) h.y = fy;
            else h.y = hm_slice_height(slice, fx, fz);
            parse_num_at(find_key(obj_start, obj_end, "w"), obj_end, &h.w);
            parse_num_at(find_key(obj_start, obj_end, "d"), obj_end, &h.d);
            parse_num_at(find_key(obj_start, obj_end, "turn"), obj_end, &h.turn);
            if (parse_num_at(find_key(obj_start, obj_end, "storeys"), obj_end, &st)) h.storeys = (int)st;
            h.h = 2.6f * (float)(h.storeys > 0 ? h.storeys : 2) + 0.6f;

            /* Parse heights array sum if present */
            const char *hp_arr = find_key(obj_start, obj_end, "heights");
            if (hp_arr && *hp_arr == '[') {
                float sum = 0.0f;
                const char *q = hp_arr + 1;
                while (q < obj_end && *q != ']') {
                    char *ep = NULL;
                    double v = strtod(q, &ep);
                    if (ep > q) { sum += (float)v; q = ep; }
                    else q++;
                }
                if (sum > 2.0f) h.h = sum;
            }

            /* Parse colour `[r, g, b]` */
            const char *cp = find_key(obj_start, obj_end, "colour");
            if (cp && *cp == '[') {
                float col[3] = { h.r, h.g, h.b };
                int ci = 0;
                const char *q = cp + 1;
                while (q < obj_end && *q != ']' && ci < 3) {
                    char *ep = NULL;
                    double v = strtod(q, &ep);
                    if (ep > q) { col[ci++] = (float)v; q = ep; }
                    else q++;
                }
                h.r = col[0]; h.g = col[1]; h.b = col[2];
            }

            const char *st_s = find_key(obj_start, obj_end, "style");
            if (st_s && st_s + 8 < obj_end && memcmp(st_s, "\"chapel\"", 8) == 0) {
                h.is_chapel = true;
            }
            const char *ro_s = find_key(obj_start, obj_end, "role");
            if (ro_s && ro_s + 5 < obj_end && memcmp(ro_s, "\"inn\"", 5) == 0) {
                h.is_inn = true;
            }

            /* Anchor slightly into terrain so foundations never float on slopes */
            float ground_y = hm_slice_height(slice, h.x, h.z);
            if (fabsf(ground_y - h.y) > 4.0f) h.y = ground_y;
            w->houses[w->house_count++] = h;
        }
    }

    /* 2. Parse `"lake":{ "level":..., "made":{ "at":[x,z], "turn":..., "long":..., "broad":... } }` */
    const char *lp = find_key(buf, end, "lake");
    if (lp && *lp == '{') {
        float lvl = 0;
        parse_num_at(find_key(lp, end, "level"), end, &lvl);
        const char *mp = find_key(lp, end, "made");
        if (mp && *mp == '{') {
            const char *atp = find_key(mp, end, "at");
            float ax = 0, az = 0, turn = 0, lng = 50, brd = 35;
            if (atp && *atp == '[') {
                char *ep = NULL;
                ax = (float)strtod(atp + 1, &ep);
                if (ep && *ep == ',') az = (float)strtod(ep + 1, &ep);
            }
            parse_num_at(find_key(mp, end, "turn"), end, &turn);
            parse_num_at(find_key(mp, end, "long"), end, &lng);
            parse_num_at(find_key(mp, end, "broad"), end, &brd);
            if (lng > 5.0f && brd > 5.0f) {
                w->lake.valid = true;
                w->lake.cx = ax; w->lake.cz = az; w->lake.level = lvl;
                w->lake.turn = turn; w->lake.rx = lng; w->lake.rz = brd;
            }
        }
    }

    free(buf);
}

/* ---------------- Procedural Forest, Piste Poles, Gates & Kickers ---------------- */

static uint8_t sample_cover(const hm_slice *s, float x, float z) {
    if (!s->cover) return 0;
    const hm_grid *fg = &s->far_grid;
    int i = (int)floorf((x - fg->x0) / fg->cell + 0.5f);
    int j = (int)floorf((z - fg->z0) / fg->cell + 0.5f);
    if (i < 0 || j < 0 || i >= fg->nx || j >= fg->nz) return 0;
    return s->cover[(size_t)j * (size_t)fg->nx + (size_t)i];
}

static uint8_t sample_piste(const hm_slice *s, float x, float z) {
    if (!s->piste_rgba) return 0;
    const hm_grid *ng = &s->near_grid;
    int i = (int)floorf((x - ng->x0) / ng->cell + 0.5f);
    int j = (int)floorf((z - ng->z0) / ng->cell + 0.5f);
    if (i < 0 || j < 0 || i >= ng->nx || j >= ng->nz) return 0;
    return s->piste_rgba[((size_t)j * (size_t)ng->nx + (size_t)i) * 4];
}

static bool near_village_or_lake(const hm_world *w, float x, float z) {
    if (w->lake.valid) {
        float dx = x - w->lake.cx, dz = z - w->lake.cz;
        float r = fmaxf(w->lake.rx, w->lake.rz) + 10.0f;
        if (dx * dx + dz * dz < r * r) return true;
    }
    for (int i = 0; i < w->house_count; i++) {
        float dx = x - w->houses[i].x, dz = z - w->houses[i].z;
        float pad = fmaxf(w->houses[i].w, w->houses[i].d) + 8.0f;
        if (dx * dx + dz * dz < pad * pad) return true;
    }
    return false;
}

static void populate_forest(hm_world *w, const hm_slice *slice) {
    /*
     * Scatter deterministic winter conifers across the entire `near_grid` (covering all pistes
     * and valleys) using `COVER.forest == 6` (dense) and alpine meadows (`pasture == 5`, `moor == 7`)
     * for natural treeline scatter.
     */
    const hm_grid *ng = &slice->near_grid;
    uint32_t rng = 0x71E3A51Du;

    int cap = 32768;
    w->all_trees = (hm_tree_instance *)malloc((size_t)cap * sizeof(hm_tree_instance));
    if (!w->all_trees) return;
    w->total_trees = 0;

    const float cell = 8.0f;
    float x0 = ng->x0 + 16.0f, x1 = ng->x0 + (float)(ng->nx - 1) * ng->cell - 16.0f;
    float z0 = ng->z0 + 16.0f, z1 = ng->z0 + (float)(ng->nz - 1) * ng->cell - 16.0f;

    /* Determine summit & valley heights to create a realistic alpine treeline gradient */
    float valley_y = w->lake.valid ? w->lake.level : 220.0f;
    float treeline_y = valley_y + 330.0f; /* sparse alpine pines up to ~550 m, bare summit peaks above */

    for (float gz = z0; gz < z1; gz += cell) {
        for (float gx = x0; gx < x1; gx += cell) {
            float wx = gx + (wrng_f(&rng) - 0.5f) * cell * 0.90f;
            float wz = gz + (wrng_f(&rng) - 0.5f) * cell * 0.90f;

            float y = hm_grid_sample(&slice->near_grid, wx, wz);
            if (isnan(y)) continue;

            uint8_t cov = sample_cover(slice, wx, wz);
            /* Natural clustered alpine groves via smooth trigonometric patchiness */
            float grove = 0.5f + 0.5f * sinf(wx * 0.011f + cosf(wz * 0.009f) * 2.1f)
                                      * cosf(wz * 0.012f - sinf(wx * 0.008f) * 1.9f);
            float elev_t = hm_clampf((treeline_y - y) / 260.0f, 0.0f, 1.0f);

            float prob = 0.0f;
            if (cov == 6) prob = 0.78f;
            else if (cov == 5 || cov == 7) prob = 0.34f + 0.36f * grove;
            else if ((cov == 8 || cov == 9) && elev_t > 0.02f) {
                /* Sub-alpine snow-laden pines clustering in sheltered glades below treeline */
                prob = elev_t * elev_t * (0.14f + 0.54f * grove);
            } else if (cov == 4 || cov == 3) {
                prob = 0.16f;
            } else {
                continue;
            }

            if (wrng_f(&rng) > prob) continue;

            /* Keep pistes completely clear of trees (with comfortable safety margin) */
            if (sample_piste(slice, wx, wz) > 6) continue;
            if (sample_piste(slice, wx + 4.5f, wz) > 28 || sample_piste(slice, wx - 4.5f, wz) > 28 ||
                sample_piste(slice, wx, wz + 4.5f) > 28 || sample_piste(slice, wx, wz - 4.5f) > 28) {
                continue;
            }

            /* Keep cliffs & very steep faces clear */
            hm_vec3 n = hm_slice_normal(slice, wx, wz);
            if (n.y < 0.74f) continue;

            if (near_village_or_lake(w, wx, wz)) continue;

            float sy = hm_slice_height(slice, wx, wz);

            if (w->total_trees >= cap) {
                cap *= 2;
                hm_tree_instance *next = (hm_tree_instance *)realloc(w->all_trees, (size_t)cap * sizeof(hm_tree_instance));
                if (!next) return;
                w->all_trees = next;
            }

            /* Shorter wind-stunted pines near treeline, tall alpine spruces in lower valleys */
            float stunt = 0.62f + 0.38f * elev_t;
            float scale = (8.0f + wrng_f(&rng) * 11.0f) * stunt;

            w->all_trees[w->total_trees++] = (hm_tree_instance){
                .x = wx,
                .y = sy - 0.35f,
                .z = wz,
                .scale = scale,
                .yaw = wrng_f(&rng) * 6.2831853f,
                .tint = wrng_f(&rng),
                .lean = (wrng_f(&rng) - 0.5f) * 0.08f,
                .pad = 0.0f
            };
        }
    }
}

/* Scatter frost-shattered snow-capped alpine boulders along steep rock/snow borders & off-piste flanks (`slopeRocks.ts`). */
static void populate_boulders(hm_world *w, const hm_slice *slice) {
    const hm_grid *ng = &slice->near_grid;
    uint32_t rng = 0xB01D3871u;
    int cap = 8192;
    w->all_boulders = (hm_boulder_instance *)malloc((size_t)cap * sizeof(hm_boulder_instance));
    if (!w->all_boulders) return;
    w->total_boulders = 0;

    float sq_above = slice->run_count > 0 ? slice->runs[0].squash_above : 300.0f;
    float sq_keep  = slice->run_count > 0 ? slice->runs[0].squash_keep  : 0.5f;

    const float cell = 15.0f;
    float x0 = ng->x0 + 24.0f, x1 = ng->x0 + (float)(ng->nx - 1) * ng->cell - 24.0f;
    float z0 = ng->z0 + 24.0f, z1 = ng->z0 + (float)(ng->nz - 1) * ng->cell - 24.0f;

    for (float gz = z0; gz < z1; gz += cell) {
        for (float gx = x0; gx < x1; gx += cell) {
            float wx = gx + (wrng_f(&rng) - 0.5f) * cell * 0.9f;
            float wz = gz + (wrng_f(&rng) - 0.5f) * cell * 0.9f;

            float y = hm_grid_sample(&slice->near_grid, wx, wz);
            if (isnan(y)) continue;

            /* Keep off groomed pistes & village/lake */
            if (sample_piste(slice, wx, wz) > 10) continue;
            if (sample_piste(slice, wx + 5.0f, wz) > 40 || sample_piste(slice, wx - 5.0f, wz) > 40 ||
                sample_piste(slice, wx, wz + 5.0f) > 40 || sample_piste(slice, wx, wz - 5.0f) > 40) continue;
            if (near_village_or_lake(w, wx, wz)) continue;

            /* Compute unsquashed world steepness (matching `worldSlope(y)` in `slopeLand.ts`) */
            hm_vec3 n = hm_slice_normal(slice, wx, wz);
            float k = (y > sq_above && sq_keep > 0.05f) ? (1.0f / sq_keep) : 1.0f;
            float gx_s = (-n.x / fmaxf(n.y, 0.05f)) * k;
            float gz_s = (-n.z / fmaxf(n.y, 0.05f)) * k;
            float real_up = 1.0f / sqrtf(gx_s * gx_s + 1.0f + gz_s * gz_s);

            /* Cluster boulders near steep rock/snow transitions and rocky outcrops */
            float rocky = hm_clampf((0.86f - real_up) / 0.30f, 0.0f, 1.0f);
            float prob = 0.025f + rocky * 0.24f;
            if (wrng_f(&rng) > prob) continue;

            float sy = hm_slice_height(slice, wx, wz);
            if (w->total_boulders >= cap) {
                cap *= 2;
                hm_boulder_instance *next = (hm_boulder_instance *)realloc(w->all_boulders, (size_t)cap * sizeof(hm_boulder_instance));
                if (!next) return;
                w->all_boulders = next;
            }

            float base = 1.1f + powf(wrng_f(&rng), 1.6f) * 3.4f;
            w->all_boulders[w->total_boulders++] = (hm_boulder_instance){
                .x = wx,
                .y = sy - 0.18f * base,
                .z = wz,
                .sx = base * (0.85f + wrng_f(&rng) * 0.55f),
                .sy = base * (0.55f + wrng_f(&rng) * 0.45f),
                .sz = base * (0.85f + wrng_f(&rng) * 0.55f),
                .yaw = wrng_f(&rng) * 6.2831853f,
                .pitch = (wrng_f(&rng) - 0.5f) * 0.35f
            };
        }
    }
}

static void populate_pistes_and_kickers(hm_world *w, const hm_slice *slice) {
    w->pole_count = 0;
    w->kicker_count = 0;

    for (int ri = 0; ri < slice->run_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        float last_pole_s = -100.0f;
        float last_gate_s = 70.0f;
        float last_kick_s = 120.0f;
        bool gate_red = true;

        for (int k = 4; k < r->count - 6; k++) {
            float s = (float)k * r->step;
            hm_vec2 p0 = r->points[k];
            hm_vec2 p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            if (seg < 1e-4f) continue;
            float tx = dx / seg, tz = dz / seg;
            float lx = tz, lz = -tx;

            /* Piste edge marker poles every ~36 m on both edges */
            if (s - last_pole_s >= 36.0f && w->pole_count + 2 < HM_MAX_POLES) {
                last_pole_s = s;
                float w_right = fabsf(r->piste[k].x);
                float w_left  = fabsf(r->piste[k].y);
                if (w_right > 4.0f && w_left > 4.0f) {
                    /* Right border pole (warm crimson) */
                    float rx = p0.x - lx * (w_right - 0.8f);
                    float rz = p0.y - lz * (w_right - 0.8f);
                    w->poles[w->pole_count++] = (hm_pole_instance){
                        rx, hm_slice_height(slice, rx, rz), rz, 2.3f,
                        0.88f, 0.16f, 0.14f, -1.0f
                    };
                    /* Left border pole (alpine cobalt) */
                    float lpx = p0.x + lx * (w_left - 0.8f);
                    float lpz = p0.y + lz * (w_left - 0.8f);
                    w->poles[w->pole_count++] = (hm_pole_instance){
                        lpx, hm_slice_height(slice, lpx, lpz), lpz, 2.3f,
                        0.14f, 0.44f, 0.88f, -1.0f
                    };
                }
            }

            /* Slalom gates every ~115 m alternating red/blue */
            if (s - last_gate_s >= 115.0f && w->pole_count + 2 < HM_MAX_POLES) {
                last_gate_s = s;
                float side_bias = gate_red ? -2.8f : 2.8f;
                float gx0 = p0.x + lx * (side_bias - 3.6f);
                float gz0 = p0.y + lz * (side_bias - 3.6f);
                float gx1 = p0.x + lx * (side_bias + 3.6f);
                float gz1 = p0.y + lz * (side_bias + 3.6f);
                float cr = gate_red ? 0.92f : 0.14f;
                float cg = gate_red ? 0.18f : 0.48f;
                float cb = gate_red ? 0.16f : 0.92f;
                float yaw = atan2f(lx, lz);
                w->poles[w->pole_count++] = (hm_pole_instance){
                    gx0, hm_slice_height(slice, gx0, gz0), gz0, 3.0f, cr, cg, cb, yaw
                };
                w->poles[w->pole_count++] = (hm_pole_instance){
                    gx1, hm_slice_height(slice, gx1, gz1), gz1, 3.0f, cr, cg, cb, yaw
                };
                gate_red = !gate_red;
            }

            /* Sculpted snow kickers every ~290 m on steeper skiable pitches */
            if (s - last_kick_s >= 290.0f && w->kicker_count < HM_MAX_KICKERS) {
                float h_here = r->heights[k];
                float h_down = r->heights[k + 4 < r->count ? k + 4 : r->count - 1];
                float slope_drop = (h_here - h_down) / (4.0f * r->step);
                if (slope_drop > 0.10f && !near_village_or_lake(w, p0.x, p0.y)) {
                    last_kick_s = s;
                    float kx = p0.x + lx * ((ri % 2 == 0) ? 1.5f : -1.5f);
                    float kz = p0.y + lz * ((ri % 2 == 0) ? 1.5f : -1.5f);
                    w->kickers[w->kicker_count++] = (hm_kicker){
                        .x = kx,
                        .y = hm_slice_height(slice, kx, kz),
                        .z = kz,
                        .dir_x = tx,
                        .dir_z = tz,
                        .width = 7.5f,
                        .length = 11.0f,
                        .height = 2.1f
                    };
                }
            }
        }
    }
}

void hm_world_build(hm_world *w, const hm_slice *slice, const char *village_path) {
    memset(w, 0, sizeof(*w));
    w->rng_state = 0xC0FFEE19u;

    load_village(w, slice, village_path);
    populate_forest(w, slice);
    populate_boulders(w, slice);
    populate_pistes_and_kickers(w, slice);

    /* Initialize wrapping 3D falling snow flake field */
    for (int i = 0; i < HM_MAX_SNOW_FLAKES; i++) {
        w->snow_offsets[i * 4 + 0] = wrng_f(&w->rng_state) * 140.0f;
        w->snow_offsets[i * 4 + 1] = wrng_f(&w->rng_state) * 60.0f;
        w->snow_offsets[i * 4 + 2] = wrng_f(&w->rng_state) * 140.0f;
        w->snow_offsets[i * 4 + 3] = wrng_f(&w->rng_state) * 6.2831853f;
    }
}

void hm_world_free(hm_world *w) {
    if (!w) return;
    free(w->all_trees);
    free(w->all_boulders);
    memset(w, 0, sizeof(*w));
}

void hm_world_cull_trees(hm_world *w,
                         hm_vec3 cam_pos,
                         hm_vec3 focus_pos,
                         const hm_frustum *frustum,
                         float lod_scale) {
    w->visible_tree_count = 0;
    w->shadow_tree_count = 0;

    float max_dist = hm_clampf(620.0f * sqrtf(fmaxf(lod_scale, 0.35f)), 380.0f, 1600.0f);
    float max_d2 = max_dist * max_dist;
    const float shadow_d2 = 105.0f * 105.0f;

    for (int i = 0; i < w->total_trees; i++) {
        const hm_tree_instance *t = &w->all_trees[i];

        /* Shadow casters near skier/focus */
        float fx = t->x - focus_pos.x, fz = t->z - focus_pos.z;
        if (fx * fx + fz * fz < shadow_d2 && w->shadow_tree_count < HM_MAX_SHADOW_TREES) {
            w->shadow_trees[w->shadow_tree_count++] = *t;
        }

        float dx = t->x - cam_pos.x, dy = t->y - cam_pos.y, dz = t->z - cam_pos.z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > max_d2) continue;

        float r = t->scale * 0.38f;
        if (!hm_frustum_aabb_visible(frustum,
                                     t->x - r, t->y - 0.5f, t->z - r,
                                     t->x + r, t->y + t->scale * 1.05f, t->z + r)) {
            continue;
        }

        if (w->visible_tree_count < HM_MAX_VISIBLE_TREES) {
            w->visible_trees[w->visible_tree_count++] = *t;
        }
    }

    /* Frustum-cull alpine boulders */
    w->visible_boulder_count = 0;
    w->shadow_boulder_count = 0;
    float bmax_d2 = fminf(max_d2, 900.0f * 900.0f);
    for (int i = 0; i < w->total_boulders; i++) {
        const hm_boulder_instance *b = &w->all_boulders[i];
        float fx = b->x - focus_pos.x, fz = b->z - focus_pos.z;
        if (fx * fx + fz * fz < shadow_d2 && w->shadow_boulder_count < HM_MAX_SHADOW_BOULDERS) {
            w->shadow_boulders[w->shadow_boulder_count++] = *b;
        }
        float dx = b->x - cam_pos.x, dy = b->y - cam_pos.y, dz = b->z - cam_pos.z;
        if (dx * dx + dy * dy + dz * dz > bmax_d2) continue;
        float r = fmaxf(b->sx, fmaxf(b->sy, b->sz)) * 1.25f;
        if (!hm_frustum_aabb_visible(frustum, b->x - r, b->y - r, b->z - r, b->x + r, b->y + r, b->z + r)) continue;
        if (w->visible_boulder_count < HM_MAX_VISIBLE_BOULDERS) {
            w->visible_boulders[w->visible_boulder_count++] = *b;
        }
    }
}

void hm_world_reset_tracks(hm_world *w) {
    w->track_head = 0;
    w->track_count = 0;
    w->track_active = false;
    w->track_vert_count = 0;
}

static void push_track_quad(hm_world *w,
                            hm_vec3 a0, hm_vec3 a1, hm_vec3 b0, hm_vec3 b1,
                            float age0, float age1) {
    if (w->track_vert_count + 6 > HM_TRACK_MAX_SEGMENTS * 24) return;
    hm_track_vert *v = &w->track_verts[w->track_vert_count];
    v[0] = (hm_track_vert){ a0.x, a0.y, a0.z, age0, 0.0f, 0, 0, 0 };
    v[1] = (hm_track_vert){ b0.x, b0.y, b0.z, age1, 0.0f, 0, 0, 0 };
    v[2] = (hm_track_vert){ a1.x, a1.y, a1.z, age0, 1.0f, 0, 0, 0 };
    v[3] = (hm_track_vert){ a1.x, a1.y, a1.z, age0, 1.0f, 0, 0, 0 };
    v[4] = (hm_track_vert){ b0.x, b0.y, b0.z, age1, 0.0f, 0, 0, 0 };
    v[5] = (hm_track_vert){ b1.x, b1.y, b1.z, age1, 1.0f, 0, 0, 0 };
    w->track_vert_count += 6;
}

void hm_world_update_fx(hm_world *w,
                        const hm_slice *slice,
                        hm_vec3 cam_pos,
                        hm_vec3 skier_pos,
                        float skier_heading,
                        float skier_speed,
                        float skier_skid,
                        bool skier_airborne,
                        float land_impulse,
                        float dt,
                        float time_sec) {
    /* 1. Age and append carved twin ski tracks */
    for (int i = 0; i < w->track_count; i++) {
        w->track_ring[i].age += dt * 0.025f;
    }

    if (skier_airborne) {
        w->track_active = false;
    } else {
        float ddx = skier_pos.x - w->last_track_x;
        float ddz = skier_pos.z - w->last_track_z;
        if (!w->track_active || ddx * ddx + ddz * ddz > 0.85f * 0.85f) {
            float rx = cosf(skier_heading), rz = -sinf(skier_heading);
            float lx = skier_pos.x - rx * 0.24f, lz = skier_pos.z - rz * 0.24f;
            float rpx = skier_pos.x + rx * 0.24f, rpz = skier_pos.z + rz * 0.24f;

            hm_track_node node;
            node.lx = lx; node.lz = lz; node.ly = hm_slice_height(slice, lx, lz) + 0.055f;
            node.rx = rpx; node.rz = rpz; node.ry = hm_slice_height(slice, rpx, rpz) + 0.055f;
            node.heading = skier_heading;
            node.age = 0.0f;
            node.connected = w->track_active;

            w->track_ring[w->track_head] = node;
            w->track_head = (w->track_head + 1) % HM_TRACK_MAX_SEGMENTS;
            if (w->track_count < HM_TRACK_MAX_SEGMENTS) w->track_count++;

            w->last_track_x = skier_pos.x;
            w->last_track_z = skier_pos.z;
            w->track_active = true;
        }
    }

    /* Rebuild twin ski-track ribbon mesh from ring buffer */
    w->track_vert_count = 0;
    int start = (w->track_count == HM_TRACK_MAX_SEGMENTS) ? w->track_head : 0;
    for (int k = 1; k < w->track_count; k++) {
        int i0 = (start + k - 1) % HM_TRACK_MAX_SEGMENTS;
        int i1 = (start + k) % HM_TRACK_MAX_SEGMENTS;
        const hm_track_node *n0 = &w->track_ring[i0];
        const hm_track_node *n1 = &w->track_ring[i1];
        if (!n1->connected || n0->age >= 1.0f) continue;

        float r0x = cosf(n0->heading) * 0.11f, r0z = -sinf(n0->heading) * 0.11f;
        float r1x = cosf(n1->heading) * 0.11f, r1z = -sinf(n1->heading) * 0.11f;

        /* Left ski groove */
        push_track_quad(w,
            hm_v3(n0->lx - r0x, n0->ly, n0->lz - r0z),
            hm_v3(n0->lx + r0x, n0->ly, n0->lz + r0z),
            hm_v3(n1->lx - r1x, n1->ly, n1->lz - r1z),
            hm_v3(n1->lx + r1x, n1->ly, n1->lz + r1z),
            hm_clampf(n0->age, 0.0f, 1.0f), hm_clampf(n1->age, 0.0f, 1.0f));
        /* Right ski groove */
        push_track_quad(w,
            hm_v3(n0->rx - r0x, n0->ry, n0->rz - r0z),
            hm_v3(n0->rx + r0x, n0->ry, n0->rz + r0z),
            hm_v3(n1->rx - r1x, n1->ry, n1->rz - r1z),
            hm_v3(n1->rx + r1x, n1->ry, n1->rz + r1z),
            hm_clampf(n0->age, 0.0f, 1.0f), hm_clampf(n1->age, 0.0f, 1.0f));
    }

    /* 2. Spawn dynamic ski powder spray rooster-tail */
    int spawn = 0;
    if (!skier_airborne && skier_speed > 5.0f) {
        spawn = (int)((skier_speed * 0.18f + skier_skid * 8.0f) * (dt * 60.0f));
        if (spawn > 12) spawn = 12;
    }
    if (land_impulse > 0.15f) spawn += (int)(land_impulse * 28.0f);

    float fx = sinf(skier_heading), fz = cosf(skier_heading);
    float rx = cosf(skier_heading), rz = -sinf(skier_heading);

    for (int s = 0; s < spawn; s++) {
        hm_spray_part *p = &w->spray[w->spray_cursor];
        w->spray_cursor = (w->spray_cursor + 1) % HM_MAX_SPRAY_PARTS;
        float side = (wrng_f(&w->rng_state) > 0.5f ? 1.0f : -1.0f) * (0.22f + wrng_f(&w->rng_state) * 0.25f);
        p->x = skier_pos.x + rx * side - fx * (0.5f + wrng_f(&w->rng_state) * 0.6f);
        p->y = skier_pos.y + 0.15f + wrng_f(&w->rng_state) * 0.25f;
        p->z = skier_pos.z + rz * side - fz * (0.5f + wrng_f(&w->rng_state) * 0.6f);
        float lat_kick = (wrng_f(&w->rng_state) - 0.5f) * (2.5f + skier_skid * 5.0f);
        p->vx = -fx * (skier_speed * 0.18f) + rx * lat_kick;
        p->vy = 1.4f + wrng_f(&w->rng_state) * (2.2f + skier_speed * 0.09f + land_impulse * 4.0f);
        p->vz = -fz * (skier_speed * 0.18f) + rz * lat_kick;
        p->life = 0.0f;
        p->max_life = 0.45f + wrng_f(&w->rng_state) * 0.55f;
        p->size = 0.32f + wrng_f(&w->rng_state) * 0.45f;
    }

    /* 3. Assemble combined GPU particle array (snow flakes + spray puffs) */
    w->gpu_particle_count = 0;

    /* Wrapping 3D alpine snowfall box around the camera */
    const float bx = 140.0f, by = 60.0f, bz = 140.0f;
    float wx_drift = time_sec * 2.4f;
    float wy_fall  = -time_sec * 4.2f;
    float wz_drift = time_sec * 1.1f;

    for (int i = 0; i < HM_MAX_SNOW_FLAKES; i++) {
        float ox = w->snow_offsets[i * 4 + 0];
        float oy = w->snow_offsets[i * 4 + 1];
        float oz = w->snow_offsets[i * 4 + 2];
        float ph = w->snow_offsets[i * 4 + 3];

        float lx = fmodf(ox + wx_drift + sinf(time_sec * 1.3f + ph) * 1.8f - cam_pos.x, bx);
        if (lx < 0.0f) lx += bx;
        float ly = fmodf(oy + wy_fall - cam_pos.y, by);
        if (ly < 0.0f) ly += by;
        float lz = fmodf(oz + wz_drift + cosf(time_sec * 1.1f + ph) * 1.8f - cam_pos.z, bz);
        if (lz < 0.0f) lz += bz;

        float px = cam_pos.x + lx - bx * 0.5f;
        float py = cam_pos.y + ly - by * 0.35f;
        float pz = cam_pos.z + lz - bz * 0.5f;

        w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
            px, py, pz,
            0.09f + 0.06f * sinf(ph),
            0.72f,
            0.0f,
            0.0f, 0.0f
        };
    }

    /* Active ski spray puffs */
    for (int i = 0; i < HM_MAX_SPRAY_PARTS; i++) {
        hm_spray_part *p = &w->spray[i];
        if (p->max_life <= 0.0f || p->life >= p->max_life) continue;
        p->life += dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->z += p->vz * dt;
        p->vy -= 4.8f * dt;
        p->vx *= expf(-2.5f * dt);
        p->vz *= expf(-2.5f * dt);

        float t = p->life / p->max_life;
        float alpha = (1.0f - t) * (1.0f - t) * 0.65f;
        w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
            p->x, p->y, p->z,
            p->size * (1.0f + t * 2.2f),
            alpha,
            1.0f,
            0.0f, 0.0f
        };
    }
}

float hm_world_kicker_lift(const hm_world *w, float x, float z, float *out_launch_vy) {
    if (out_launch_vy) *out_launch_vy = 0.0f;
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float rx = x - k->x, rz = z - k->z;
        float along = rx * k->dir_x + rz * k->dir_z;
        if (along < -k->length * 0.5f || along > k->length * 0.5f) continue;
        float lx = k->dir_z, lz = -k->dir_x;
        float lat = fabsf(rx * lx + rz * lz);
        if (lat > k->width * 0.5f) continue;

        float u = (along + k->length * 0.5f) / k->length; /* 0 at base, 1 at lip */
        float edge = 1.0f - hm_clampf((lat - k->width * 0.35f) / (k->width * 0.15f), 0.0f, 1.0f);
        float lift = u * u * k->height * edge;
        if (out_launch_vy && u > 0.85f) {
            *out_launch_vy = 8.5f * edge;
        }
        return lift;
    }
    return 0.0f;
}
