#include "hm_cdlod.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int alloc_node(hm_cdlod *q) {
    if (q->node_count >= q->node_cap) {
        int next = q->node_cap ? q->node_cap * 2 : 8192;
        hm_cdlod_node *arr = (hm_cdlod_node *)realloc(q->nodes, (size_t)next * sizeof(hm_cdlod_node));
        if (!arr) return -1;
        q->nodes = arr;
        q->node_cap = next;
    }
    int idx = q->node_count++;
    hm_cdlod_node *n = &q->nodes[idx];
    n->x0 = n->z0 = n->size = 0.0f;
    n->min_y = 1e9f;
    n->max_y = -1e9f;
    n->level = 0;
    n->children[0] = n->children[1] = n->children[2] = n->children[3] = -1;
    return idx;
}

static bool grid_minmax_in_box(const hm_grid *g, float x0, float z0, float x1, float z1,
                               float *min_y, float *max_y) {
    int i0 = (int)floorf((x0 - g->x0) / g->cell);
    int i1 = (int)ceilf((x1 - g->x0) / g->cell);
    int j0 = (int)floorf((z0 - g->z0) / g->cell);
    int j1 = (int)ceilf((z1 - g->z0) / g->cell);
    if (i1 < 0 || j1 < 0 || i0 >= g->nx || j0 >= g->nz) return false;
    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 >= g->nx) i1 = g->nx - 1;
    if (j1 >= g->nz) j1 = g->nz - 1;

    bool found = false;
    int step = (i1 - i0 > 48) ? 2 : 1;
    for (int j = j0; j <= j1; j += step) {
        const float *row = g->data + (size_t)j * (size_t)g->nx;
        for (int i = i0; i <= i1; i += step) {
            float v = row[i];
            if (!isnan(v)) {
                if (v < *min_y) *min_y = v;
                if (v > *max_y) *max_y = v;
                found = true;
            }
        }
    }
    return found;
}

static int build_rec(hm_cdlod *q, const hm_slice *s, float x0, float z0, float size, int level) {
    float x1 = x0 + size;
    float z1 = z0 + size;

    if (x1 <= q->world_x0 || x0 >= q->world_x1 || z1 <= q->world_z0 || z0 >= q->world_z1) {
        return -1;
    }

    int idx = alloc_node(q);
    if (idx < 0) return -1;

    q->nodes[idx].x0 = x0;
    q->nodes[idx].z0 = z0;
    q->nodes[idx].size = size;
    q->nodes[idx].level = level;

    /*
     * Leaf decision:
     *   - Level 0 (16 m = 0.25 m quads): always leaf
     *   - Level 1 (32 m = 0.50 m quads): only split to 16 m where `snow` 1 m data exists
     *   - Level 2 (64 m = 1.00 m quads): only split to 32 m where `near` 4 m data exists
     * This gives full 0.25 m sub-metre geometry on every piste and village while keeping
     * distant far-mountain regions compact!
     */
    bool stop_here = (level == 0);
    float mn = 1e9f, mx = -1e9f;
    bool has_bounds = false;

    if (level == 1) {
        has_bounds = grid_minmax_in_box(&s->snow, x0, z0, x1, z1, &mn, &mx);
        if (!has_bounds) stop_here = true;
    } else if (level == 2) {
        bool has_near = grid_minmax_in_box(&s->near_grid, x0, z0, x1, z1, &mn, &mx);
        if (!has_near) {
            stop_here = true;
            has_bounds = grid_minmax_in_box(&s->far_grid, x0, z0, x1, z1, &mn, &mx);
        } else {
            has_bounds = true;
        }
    }

    if (stop_here) {
        if (!has_bounds) {
            if (grid_minmax_in_box(&s->snow, x0, z0, x1, z1, &mn, &mx)) has_bounds = true;
            if (grid_minmax_in_box(&s->near_grid, x0, z0, x1, z1, &mn, &mx)) has_bounds = true;
            if (!has_bounds) has_bounds = grid_minmax_in_box(&s->far_grid, x0, z0, x1, z1, &mn, &mx);
        }
        if (!has_bounds) {
            float c = hm_slice_height(s, x0 + size * 0.5f, z0 + size * 0.5f);
            mn = c - 8.0f;
            mx = c + 8.0f;
        }
        q->nodes[idx].min_y = mn - 3.0f;
        q->nodes[idx].max_y = mx + 3.0f;
        return idx;
    }

    float half = size * 0.5f;
    float cmn = 1e9f, cmx = -1e9f;
    bool any_child = false;
    int ch[4];
    ch[0] = build_rec(q, s, x0,        z0,        half, level - 1);
    ch[1] = build_rec(q, s, x0 + half, z0,        half, level - 1);
    ch[2] = build_rec(q, s, x0,        z0 + half, half, level - 1);
    ch[3] = build_rec(q, s, x0 + half, z0 + half, half, level - 1);

    for (int c = 0; c < 4; c++) {
        q->nodes[idx].children[c] = ch[c];
        if (ch[c] >= 0) {
            any_child = true;
            if (q->nodes[ch[c]].min_y < cmn) cmn = q->nodes[ch[c]].min_y;
            if (q->nodes[ch[c]].max_y > cmx) cmx = q->nodes[ch[c]].max_y;
        }
    }
    if (!any_child) return -1;
    q->nodes[idx].min_y = cmn;
    q->nodes[idx].max_y = cmx;
    return idx;
}

bool hm_cdlod_build(hm_cdlod *q, const hm_slice *slice) {
    memset(q, 0, sizeof(*q));
    const hm_grid *fg = &slice->far_grid;
    q->world_x0 = fg->x0;
    q->world_z0 = fg->z0;
    q->world_x1 = fg->x0 + (float)(fg->nx - 1) * fg->cell;
    q->world_z1 = fg->z0 + (float)(fg->nz - 1) * fg->cell;

    float span = fmaxf(q->world_x1 - q->world_x0, q->world_z1 - q->world_z0);

    float root_size = HM_CDLOD_LEAF_SIZE;
    int level = 0;
    while (root_size < span && level < HM_CDLOD_MAX_LEVELS - 1) {
        root_size *= 2.0f;
        level++;
    }
    q->max_level = level;

    float ox = floorf(q->world_x0 / HM_CDLOD_LEAF_SIZE) * HM_CDLOD_LEAF_SIZE;
    float oz = floorf(q->world_z0 / HM_CDLOD_LEAF_SIZE) * HM_CDLOD_LEAF_SIZE;

    q->root_idx = build_rec(q, slice, ox, oz, root_size, level);
    return q->root_idx >= 0;
}

void hm_cdlod_free(hm_cdlod *q) {
    if (!q) return;
    free(q->nodes);
    memset(q, 0, sizeof(*q));
}

static float aabb_distance_sq(hm_vec3 p, float x0, float y0, float z0, float x1, float y1, float z1) {
    float dx = p.x < x0 ? (x0 - p.x) : (p.x > x1 ? (p.x - x1) : 0.0f);
    float dy = p.y < y0 ? (y0 - p.y) : (p.y > y1 ? (p.y - y1) : 0.0f);
    float dz = p.z < z0 ? (z0 - p.z) : (p.z > z1 ? (p.z - z1) : 0.0f);
    return dx * dx + dy * dy + dz * dz;
}

static void emit_patch(hm_cdlod *q, const hm_cdlod_node *n) {
    if (q->visible_count >= HM_CDLOD_MAX_VISIBLE) return;
    float r = q->ranges[n->level];
    hm_cdlod_patch p;
    p.x0 = n->x0;
    p.z0 = n->z0;
    p.size = n->size;
    p.lod_level = (float)n->level;
    p.morph_start = r * 0.62f;
    p.morph_end   = r * 0.97f;
    p.pad0 = 0.0f;
    p.pad1 = 0.0f;
    q->visible[q->visible_count++] = p;
    if (n->level >= 0 && n->level < HM_CDLOD_MAX_LEVELS) {
        q->per_level_counts[n->level]++;
    }
}

static bool has_children(const hm_cdlod_node *n) {
    return (n->children[0] | n->children[1] | n->children[2] | n->children[3]) >= 0;
}

static void select_rec(hm_cdlod *q, int idx, hm_vec3 cam, const hm_frustum *fr) {
    if (idx < 0) return;
    const hm_cdlod_node *n = &q->nodes[idx];

    if (!hm_frustum_aabb_visible(fr, n->x0, n->min_y, n->z0,
                                 n->x0 + n->size, n->max_y, n->z0 + n->size)) {
        return;
    }

    if (n->level == 0 || !has_children(n)) {
        emit_patch(q, n);
        return;
    }

    float d2 = aabb_distance_sq(cam, n->x0, n->min_y, n->z0,
                                n->x0 + n->size, n->max_y, n->z0 + n->size);
    float child_r = q->ranges[n->level - 1];
    if (d2 >= child_r * child_r) {
        emit_patch(q, n);
        return;
    }

    for (int c = 0; c < 4; c++) {
        int ci = n->children[c];
        if (ci < 0) continue;
        const hm_cdlod_node *cn = &q->nodes[ci];
        if (!hm_frustum_aabb_visible(fr, cn->x0, cn->min_y, cn->z0,
                                     cn->x0 + cn->size, cn->max_y, cn->z0 + cn->size)) {
            continue;
        }
        float cd2 = aabb_distance_sq(cam, cn->x0, cn->min_y, cn->z0,
                                     cn->x0 + cn->size, cn->max_y, cn->z0 + cn->size);
        if (cn->level == 0 || !has_children(cn) || cd2 >= q->ranges[cn->level - 1] * q->ranges[cn->level - 1]) {
            emit_patch(q, cn);
        } else {
            select_rec(q, ci, cam, fr);
        }
    }
}

void hm_cdlod_select(hm_cdlod *q,
                     hm_vec3 camera_pos,
                     const hm_frustum *frustum,
                     float fovy_rad,
                     float viewport_height,
                     float lod_scale) {
    q->visible_count = 0;
    memset(q->per_level_counts, 0, sizeof(q->per_level_counts));

    /*
     * LOD 0 = 0.25 m quad spacing, LOD 1 = 0.5 m, LOD 2 = 1.0 m, LOD 4 = 4.0 m, LOD 6 = 16.0 m.
     * Base range R0 is for 0.25 m sub-metre quads:
     *   At Normal (1.0x): 0.25 m <= ~42 m, 0.5 m <= ~84 m, 1.0 m <= ~168 m
     *   At Extreme (4.2x): 0.25 m <= ~176 m, 0.5 m <= ~352 m, 1.0 m <= ~704 m
     *   At Sub-Metre+ (8.5x): 0.25 m <= ~357 m, 0.5 m <= ~714 m, 1.0 m <= ~1428 m!
     */
    float proj_scale = (viewport_height > 64.0f ? viewport_height : 900.0f) / (2.0f * tanf(fovy_rad * 0.5f));
    float target_px = 4.2f / hm_clampf(lod_scale, 0.25f, 10.0f);
    float r0 = hm_clampf((proj_scale * 0.25f) / target_px, 16.0f, 450.0f);

    float r = r0;
    for (int l = 0; l < HM_CDLOD_MAX_LEVELS; l++) {
        q->ranges[l] = r;
        r *= 2.0f;
    }

    select_rec(q, q->root_idx, camera_pos, frustum);
}
