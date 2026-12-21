#include "hm_scene.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "procgen/hm_proc_mesh.h"
#include "procgen/hm_proc_trees.h"
#include "procgen/hm_proc_buildings.h"
#include "procgen/hm_proc_dungeon.h"
#include "procgen/hm_proc_props.h"

/* The builders below are the macOS host's, kept as they are there (`platform/macos/hm_macos.m`) so that a change
 * to either can be carried to the other; these names are theirs. */
typedef hm_scene_vert   mesh_vert;
typedef hm_scene_buf    mesh_buf;
typedef hm_foliage_vert foliage_vert;
typedef hm_foliage_buf  foliage_buf;

/* ---------------- Procedural Static & World Mesh Builder ---------------- */

static void mb_push(mesh_buf *mb, mesh_vert v) {
    if (mb->count >= mb->cap) {
        int next = mb->cap ? mb->cap * 2 : 4096;
        mesh_vert *arr = (mesh_vert *)realloc(mb->data, (size_t)next * sizeof(mesh_vert));
        if (!arr) return;
        mb->data = arr;
        mb->cap = next;
    }
    mb->data[mb->count++] = v;
}

static void mb_append_proc_geom(mesh_buf *mb, const hm_proc_geom *g) {
    if (!mb || !g) return;
    for (int32_t i = 0; i < g->count; i++) {
        const hm_proc_vert *v = &g->data[i];
        mb_push(mb, (mesh_vert){ v->px, v->py, v->pz, v->nx, v->ny, v->nz, v->r, v->g, v->b, v->emissive });
    }
}

static void mb_tri(mesh_buf *mb, hm_vec3 a, hm_vec3 b, hm_vec3 c,
                   float r, float g, float bl, float emissive) {
    hm_vec3 n = hm_v3_norm(hm_v3_cross(hm_v3_sub(b, a), hm_v3_sub(c, a)));
    mb_push(mb, (mesh_vert){ a.x, a.y, a.z, n.x, n.y, n.z, r, g, bl, emissive });
    mb_push(mb, (mesh_vert){ b.x, b.y, b.z, n.x, n.y, n.z, r, g, bl, emissive });
    mb_push(mb, (mesh_vert){ c.x, c.y, c.z, n.x, n.y, n.z, r, g, bl, emissive });
}

static void mb_quad(mesh_buf *mb, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                    float r, float g, float bl, float emissive) {
    mb_tri(mb, a, b, c, r, g, bl, emissive);
    mb_tri(mb, a, c, d, r, g, bl, emissive);
}

static void mb_box_xform(mesh_buf *mb,
                         hm_vec3 origin, float yaw,
                         float cx, float cy, float cz,
                         float sx, float sy, float sz,
                         float r, float g, float bl, float emissive) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    float co = cosf(yaw), si = sinf(yaw);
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
            pts[k] = hm_v3(origin.x + lx * co + lz * si, origin.y + ly, origin.z - lx * si + lz * co);
        }
        mb_quad(mb, pts[0], pts[1], pts[2], pts[3], r, g, bl, emissive);
    }
}

static void fb_push(foliage_buf *fb, foliage_vert v) {
    if (fb->count >= fb->cap) {
        int ncap = fb->cap ? fb->cap * 2 : 1024;
        foliage_vert *next = (foliage_vert *)realloc(fb->data, (size_t)ncap * sizeof(foliage_vert));
        if (!next) return;
        fb->data = next;
        fb->cap = ncap;
    }
    fb->data[fb->count++] = v;
}

static void fb_quad(foliage_buf *fb,
                    hm_vec3 p0, hm_vec3 p1, hm_vec3 p2, hm_vec3 p3,
                    hm_vec3 crown_center,
                    float r, float g, float b,
                    float u0, float v0, float u1, float v1,
                    float snow) {
    hm_vec3 pts[4] = { p0, p1, p2, p3 };
    float us[4] = { u0, u1, u1, u0 };
    float vs[4] = { v0, v0, v1, v1 };
    foliage_vert vs_out[4];
    for (int i = 0; i < 4; i++) {
        /* Spherical crown shading normal (`Planting.conifer` in `src/render/planting.ts`) */
        hm_vec3 cn = hm_v3_norm(hm_v3(pts[i].x - crown_center.x,
                                      (pts[i].y - crown_center.y) * 0.85f + 0.12f,
                                      pts[i].z - crown_center.z));
        vs_out[i] = (foliage_vert){
            pts[i].x, pts[i].y, pts[i].z,
            cn.x, cn.y, cn.z,
            r, g, b, us[i], vs[i], snow
        };
    }
    fb_push(fb, vs_out[0]); fb_push(fb, vs_out[1]); fb_push(fb, vs_out[2]);
    fb_push(fb, vs_out[0]); fb_push(fb, vs_out[2]); fb_push(fb, vs_out[3]);
}

/* ---------------- Shared C11 Conifer Expansion (`native/src/procgen/hm_proc_trees.c`) ---------------- */

/* Emit a creased 2-panel card (`shapeGeometry('card', folded=true)` in `vegetation.ts` L614-620) */
static void emit_creased_card(foliage_buf *fb, hm_vec3 center,
                              hm_vec3 bx, hm_vec3 by, hm_vec3 bz,
                              float sx, float sy, float sz,
                              hm_vec3 crown_c,
                              float r, float g, float b,
                              float u0, float v0, float u1, float v1,
                              float face_up) {
    float um = 0.5f * (u0 + u1);
    hm_vec3 hx = hm_v3_scale(bx, sx * 0.5f);
    hm_vec3 hy = hm_v3_scale(by, sy * 0.5f);
    hm_vec3 hz = hm_v3_scale(bz, sz * 0.16f); /* 0.16 midrib crease */
    hm_vec3 tl = hm_v3_add(hm_v3_sub(center, hx), hy);
    hm_vec3 tm = hm_v3_add(hm_v3_add(center, hy), hz);
    hm_vec3 tr = hm_v3_add(hm_v3_add(center, hx), hy);
    hm_vec3 bl = hm_v3_sub(hm_v3_sub(center, hx), hy);
    hm_vec3 bm = hm_v3_add(hm_v3_sub(center, hy), hz);
    hm_vec3 br_p = hm_v3_sub(hm_v3_add(center, hx), hy);
    fb_quad(fb, tl, tm, bm, bl, crown_c, r, g, b, u0, v0, um, v1, face_up);
    fb_quad(fb, tm, tr, br_p, bm, crown_c, r, g, b, um, v0, u1, v1, face_up);
}

/* Exact 3D `boughSprig()` (`src/render/vegetation.ts` L519-557): real 3D bowed stem + paired drooping side shoots
 * built from crossed strips mapped to the `single` shoot quadrant (`u: 0.01..0.49, v: 0.51..0.99`)! */
/* What the macOS host's blocks `toTree` and `shoot` captured, for plain C. */
typedef struct {
    foliage_buf *fb;
    hm_vec3 center, bx, by, bz, crown_c;
    float sx, sy, sz;
    float r, g, b, face_up;
    hm_prng rng;
} sprig_ctx;

static hm_vec3 sprig_to_tree(const sprig_ctx *c, float lx, float ly, float lz) {
    return hm_v3_add(c->center,
                     hm_v3_add(hm_v3_scale(c->bx, lx * c->sx),
                               hm_v3_add(hm_v3_scale(c->by, ly * c->sy), hm_v3_scale(c->bz, lz * c->sz))));
}

static void sprig_shoot(sprig_ctx *c, hm_vec3 a, hm_vec3 d_b, float wide_l, float tone) {
    hm_vec3 wa = sprig_to_tree(c, a.x, a.y, a.z);
    hm_vec3 wb = sprig_to_tree(c, d_b.x, d_b.y, d_b.z);
    hm_vec3 dir = hm_v3_norm(hm_v3_sub(wb, wa));
    hm_vec3 ref = (fabsf(dir.z) > 0.9f) ? hm_v3(1, 0, 0) : hm_v3(0, 0, 1);
    hm_vec3 s0 = hm_v3_norm(hm_v3_cross(dir, ref));
    hm_vec3 s1 = hm_v3_cross(dir, s0);
    float w_world = wide_l * c->sx;
    float turn = hm_prng_next(&c->rng) * 3.14159265f;
    for (int q = 0; q < 2; q++) {
        float an = turn + (float)q * 1.5707963f;
        hm_vec3 side = hm_v3_scale(hm_v3_add(hm_v3_scale(s0, cosf(an)), hm_v3_scale(s1, sinf(an))), w_world);
        hm_vec3 p0 = hm_v3_sub(wa, side);
        hm_vec3 p1 = hm_v3_add(wa, side);
        hm_vec3 p2 = hm_v3_add(wb, side);
        hm_vec3 p3 = hm_v3_sub(wb, side);
        fb_quad(c->fb, p0, p3, p2, p1, c->crown_c, c->r * tone, c->g * tone, c->b * tone,
                0.01f, 0.51f, 0.49f, 0.99f, c->face_up);
    }
}

static void emit_bough_sprig_3d(foliage_buf *fb, hm_vec3 center,
                                hm_vec3 bx, hm_vec3 by, hm_vec3 bz,
                                float sx, float sy, float sz,
                                hm_vec3 crown_c,
                                float r, float g, float b,
                                float face_up, uint32_t seed) {
    sprig_ctx ctx = { fb, center, bx, by, bz, crown_c, sx, sy, sz, r, g, b, face_up, { seed ^ 0x23D5u } };
    float bow = (hm_prng_next(&ctx.rng) - 0.5f) * 0.16f;
    hm_vec3 top = hm_v3(0, 0.48f, 0), mid = hm_v3(0, 0, bow), tip = hm_v3(0, -0.48f, 0);
    sprig_shoot(&ctx, top, mid, 0.145f, 0.82f);
    sprig_shoot(&ctx, mid, tip, 0.145f, 1.00f);
    for (int k = 0; k < 8; k++) {
        float f = 0.10f + 0.82f * ((float)k / 7.5f);
        float y = 0.48f - 0.96f * f;
        float reach = 0.20f + 0.34f * f;
        float z0 = bow * (1.0f - fabsf(y) / 0.48f);
        for (int si = -1; si <= 1; si += 2) {
            float out = reach * (0.85f + 0.25f * hm_prng_next(&ctx.rng));
            float fall = reach * (0.42f + 0.28f * hm_prng_next(&ctx.rng));
            float hang = reach * (hm_prng_next(&ctx.rng) - 0.5f) * 0.85f;
            float tone = 0.80f + 0.28f * f * hm_prng_next(&ctx.rng);
            sprig_shoot(&ctx, hm_v3(0, y, z0), hm_v3((float)si * out, y - fall, z0 + hang), 0.115f, tone);
        }
    }
}

/* Build 1 normalized-height (y in [0..1]) conifer prototype using the shared C11 `hm_proc_trees.c` generator! */
static void build_conifer_proto(foliage_buf *wood_fb, foliage_buf *fol_fb, int is_pine, int variant, bool whole) {
    const float H = 12.0f;
    uint32_t seed = (uint32_t)(0x51A7u + is_pine * 1931 + variant * 7919);
    float detail = whole ? 0.75f : 0.25f;
    float own = (float)variant * 0.25f + 0.12f;
    float girth = 0.18f + 0.10f * own;

    hm_proc_tree_out tout;
    hm_pt_init(&tout);
    /* `apply_winter_snow = false` because `foliage_fragment` blends winter snow using `face_up` dynamically! */
    hm_proc_grow_tree(seed, is_pine, 0.0f, 0.0f, 0.0f, H, girth, own, detail, true, false, &tout);

    for (int32_t i = 0; i < tout.wood.count; i++) {
        const hm_proc_vert *v = &tout.wood.data[i];
        foliage_vert fv = { v->px, v->py, v->pz, v->nx, v->ny, v->nz, v->r, v->g, v->b, v->u, v->v, v->open };
        fb_push(wood_fb, fv);
    }

    for (int32_t i = 0; i < tout.card_count; i++) {
        const hm_proc_card *c = &tout.cards[i];
        hm_vec3 c0 = hm_v3(c->m[0], c->m[1], c->m[2]);
        hm_vec3 c1 = hm_v3(c->m[4], c->m[5], c->m[6]);
        hm_vec3 c2 = hm_v3(c->m[8], c->m[9], c->m[10]);
        float sx = hm_v3_len(c0), sy = hm_v3_len(c1), sz = hm_v3_len(c2);
        if (sx < 1e-5f || sy < 1e-5f || sz < 1e-5f) continue;
        hm_vec3 bx = hm_v3_scale(c0, 1.0f / sx);
        hm_vec3 by = hm_v3_scale(c1, 1.0f / sy);
        hm_vec3 bz = hm_v3_scale(c2, 1.0f / sz);
        hm_vec3 pos = hm_v3(c->m[12], c->m[13], c->m[14]);
        hm_vec3 crown_c = hm_v3(c->cx, c->cy, c->cz);
        int kind = (int)(c->kind + 0.5f);

        if (kind == 1) {
            /* Pine brush: 3 crossed creased fans around local +Y for lush multi-angle silhouette */
            float psx = sx * 1.15f, psy = sy * 1.12f, psz = sz * 1.15f;
            for (int q = 0; q < 3; q++) {
                float a = (float)q * (3.14159265f / 3.0f);
                hm_vec3 rbx = hm_v3_add(hm_v3_scale(bx, cosf(a)), hm_v3_scale(bz, sinf(a)));
                hm_vec3 rbz = hm_v3_sub(hm_v3_scale(bz, cosf(a)), hm_v3_scale(bx, sinf(a)));
                emit_creased_card(fol_fb, pos, rbx, by, rbz, psx, psy, psz,
                                  crown_c, c->r, c->g, c->b, 0.51f, 0.01f, 0.99f, 0.49f, c->face_up);
            }
        } else if (whole && pos.y < 0.94f) {
            emit_bough_sprig_3d(fol_fb, pos, bx, by, bz, sx, sy, sz,
                                crown_c, c->r, c->g, c->b, c->face_up, seed ^ (uint32_t)(i * 2654435761u));
        } else {
            emit_creased_card(fol_fb, pos, bx, by, bz, sx, sy, sz,
                              crown_c, c->r, c->g, c->b, 0.01f, 0.01f, 0.49f, 0.49f, c->face_up);
        }
    }
    hm_pt_free(&tout);
}

/* Crossed `farTrees` distant conifer billboard (`slopeTrees.ts` L222: w = 0.42 * tall, h = tall, Bottom-Right `fir` tile) */
static void build_far_tree_mesh(foliage_buf *fb) {
    hm_vec3 cc = hm_v3(0, 0.45f, 0);
    for (int q = 0; q < 2; q++) {
        float a = (float)q * 1.5707963f;
        float hw = 0.21f; /* total width = 0.42 * scale */
        hm_vec3 rx = hm_v3(cosf(a) * hw, 0, sinf(a) * hw);
        hm_vec3 p0 = hm_v3(-rx.x, 1.00f, -rx.z);
        hm_vec3 p1 = hm_v3( rx.x, 1.00f,  rx.z);
        hm_vec3 p2 = hm_v3( rx.x, -0.04f,  rx.z);
        hm_vec3 p3 = hm_v3(-rx.x, -0.04f, -rx.z);
        fb_quad(fb, p0, p1, p2, p3, cc, 1.0f, 1.0f, 1.0f, 0.51f, 0.51f, 0.99f, 0.99f, 0.5f);
    }
}

/* Unit horizontal ground quad for soft cobalt-blue tree contact-shadow discs (`slopeTrees.ts` L326-346) */
static void build_tree_disc_mesh(foliage_buf *fb) {
    hm_vec3 cc = hm_v3(0, -1, 0);
    fb_quad(fb,
            hm_v3(-0.5f, 0, -0.5f), hm_v3( 0.5f, 0, -0.5f),
            hm_v3( 0.5f, 0,  0.5f), hm_v3(-0.5f, 0,  0.5f),
            cc, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f);
}

/* Unit Cube centered at origin ([-0.5..0.5]^3) for instanced Dynamic Props (Spectacles, Boosters, Spires, Birds). */
static void build_unit_box_mesh(mesh_buf *mb) {
    mb_box_xform(mb, hm_v3(0, 0, 0), 0.0f, 0, 0, 0, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f);
}

/* Piste marker pole + slalom gate banner (flag tagged emissive=1.0 for shader flutter). */
static void build_pole_mesh(mesh_buf *mb) {
    mb_box_xform(mb, hm_v3(0, 0, 0), 0.0f, 0.0f, 0.5f, 0.0f, 0.085f, 1.0f, 0.085f, 1.0f, 1.0f, 1.0f, 0.0f);
    for (int s = 0; s < 4; s++) {
        float x0 = 0.04f + (float)s * 0.18f;
        float x1 = x0 + 0.18f;
        hm_vec3 a = hm_v3(x0, 0.64f, 0.0f);
        hm_vec3 b = hm_v3(x1, 0.64f, 0.0f);
        hm_vec3 c = hm_v3(x1, 0.95f, 0.0f);
        hm_vec3 d = hm_v3(x0, 0.95f, 0.0f);
        mb_quad(mb, a, b, c, d, 0.96f, 0.96f, 0.96f, 1.0f);
        mb_quad(mb, b, a, d, c, 0.96f, 0.96f, 0.96f, 1.0f);
    }
}

static hm_ice_vert make_ice_vert(const hm_lake *lk, float f, float ang, float co, float si, float ly, float inv_r) {
    float u = cosf(ang) * lk->rx * f, v = sinf(ang) * lk->rz * f;
    float wx = lk->cx + u * co - v * si;
    float wz = lk->cz + u * si + v * co;
    float rk = lk->has_rink ? (hypotf(wx - lk->rink_x, wz - lk->rink_z) * inv_r) : 2.0f;
    return (hm_ice_vert){ wx, ly, wz, f, rk, 0.0f, 0.0f, 0.0f };
}

/* Batched Threewaters village (walkable interiors!), tarn, finish arches, fork signposts, gate dye & kickers. */
static void build_static_world_mesh(mesh_buf *mb, const hm_world *w, const hm_slice *slice) {
    /* 1. Threewaters Village Houses via shared C11 `hm_proc_buildings.c` (same code compiled to WASM for Browser!) */
    hm_proc_geom pg;
    hm_pg_init(&pg);
    for (int i = 0; i < w->house_count; i++) {
        const hm_house *h = &w->houses[i];
        float hw = h->w * 0.5f, hd = h->d * 0.5f;
        float fx = cosf(h->turn), fz = sinf(h->turn);
        float min_y = h->y;
        static const float crn[4][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1} };
        for (int k = 0; k < 4; k++) {
            float lx = crn[k][0] * (hw + 0.3f), lz = crn[k][1] * (hd + 0.3f);
            float gy = hm_slice_height(slice, h->x + fz * lx + fx * lz, h->z - fx * lx + fz * lz);
            if (gy < min_y) min_y = gy;
        }
        hm_proc_house_desc desc;
        memset(&desc, 0, sizeof(desc));
        desc.style    = (h->style == HM_STYLE_WOODEN) ? HM_PROC_STYLE_WOODEN : (h->style == HM_STYLE_CHAPEL ? HM_PROC_STYLE_CHAPEL : HM_PROC_STYLE_TIMBER);
        desc.role     = (int32_t)h->role;
        desc.storeys  = h->storeys;
        desc.bays     = h->bays;
        desc.dormers  = h->dormers;
        desc.end_door = h->end_door;
        desc.gable    = h->gable ? 1 : 0;
        desc.walkable = (h->role == HM_HOUSE_INN || h->role == HM_HOUSE_SHOP || h->role == HM_HOUSE_LODGE) ? 1 : 0;
        desc.seed     = (uint32_t)(i * 2654435761u + 17u);
        desc.x = h->x; desc.y = h->y; desc.z = h->z;
        desc.w = h->w; desc.d = h->d; desc.turn = h->turn;
        desc.drop     = fmaxf(0.8f, (h->y - min_y) + 0.7f);
        desc.basement = h->basement;
        desc.jetty    = h->jetty;
        desc.door     = h->door;
        for (int s = 0; s < 4; s++) desc.heights[s] = h->heights[s];
        desc.r = h->r; desc.g = h->g; desc.b = h->b;
        desc.chapel_tower_w = 4.6f;
        desc.chapel_tower_h = 14.9f;
        desc.chapel_spire_h = 10.3f;
        desc.chapel_choir_d = 3.7f;

        hm_pg_reset(&pg);
        hm_proc_build_house(&desc, &pg);
        mb_append_proc_geom(mb, &pg);

        /* Crystalline glacial-blue icicles hanging along chalet eaves (shaded by `prop_fragment`'s glacial ice branch). */
        if (!h->is_chapel) {
            float eave_y = h->y + h->h + 0.06f;
            float over_d = h->d * 0.5f + 0.42f;
            float span_w = h->w + 0.2f;
            int n_ic = (int)(span_w * 1.6f);
            if (n_ic > 18) n_ic = 18;
            for (int side = -1; side <= 1; side += 2) {
                for (int k = 0; k < n_ic; k++) {
                    uint32_t ih = (uint32_t)(i * 97 + (side + 2) * 31 + k * 131);
                    ih = (ih ^ (ih >> 13)) * 1274126177u;
                    float rnd = (float)((ih ^ (ih >> 16)) & 0xFFFFu) / 65535.0f;
                    if (rnd < 0.28f) continue;
                    float u_off = ((float)k + 0.35f + rnd * 0.3f) / (float)n_ic - 0.5f;
                    float lx = u_off * span_w;
                    float lz = (float)side * over_d;
                    float wx = h->x + fz * lx + fx * lz;
                    float wz = h->z - fx * lx + fz * lz;
                    float drop = 0.20f + 0.38f * ((ih & 255u) / 255.0f);
                    float rad = 0.028f + 0.022f * (drop / 0.58f);
                    hm_vec3 tip = hm_v3(wx, eave_y - drop, wz);
                    hm_vec3 b0 = hm_v3(wx - rad, eave_y, wz - rad);
                    hm_vec3 b1 = hm_v3(wx + rad, eave_y, wz - rad);
                    hm_vec3 b2 = hm_v3(wx + rad, eave_y, wz + rad);
                    hm_vec3 b3 = hm_v3(wx - rad, eave_y, wz + rad);
                    mb_tri(mb, b0, b1, tip, 0.72f, 0.90f, 1.0f, 0.0f);
                    mb_tri(mb, b1, b2, tip, 0.72f, 0.90f, 1.0f, 0.0f);
                    mb_tri(mb, b2, b3, tip, 0.72f, 0.90f, 1.0f, 0.0f);
                    mb_tri(mb, b3, b0, tip, 0.72f, 0.90f, 1.0f, 0.0f);
                }
            }
        }
    }
    hm_pg_free(&pg);

    /* 1b. Village Square trodden stone/snow floor + lamps + well + brazier + benches + notice board (shared C11 `hm_proc_props.c`) */
    hm_proc_geom ppg;
    hm_pg_init(&ppg);
    if (w->square.valid) {
        const hm_level_square *sq = &w->square;
        float sy = sq->y + 0.06f;
        float al = sq->along, ac = sq->across;
        hm_vec3 c0 = hm_v3(sq->x + sq->ax * (-al) - sq->az * (-ac), sy, sq->z + sq->az * (-al) + sq->ax * (-ac));
        hm_vec3 c1 = hm_v3(sq->x + sq->ax * ( al) - sq->az * (-ac), sy, sq->z + sq->az * ( al) + sq->ax * (-ac));
        hm_vec3 c2 = hm_v3(sq->x + sq->ax * ( al) - sq->az * ( ac), sy, sq->z + sq->az * ( al) + sq->ax * ( ac));
        hm_vec3 c3 = hm_v3(sq->x + sq->ax * (-al) - sq->az * ( ac), sy, sq->z + sq->az * (-al) + sq->ax * ( ac));
        mb_quad(mb, c0, c1, c2, c3, 0.56f, 0.58f, 0.62f, 0.0f);
        float sq_yaw = atan2f(sq->ax, sq->az);

        /* 6 lamps around the square (corners + side midpoints, exact `slopeVillage.ts` `lamps`) */
        static const float sq_lp[6][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1}, {0,-1}, {0,1} };
        for (int i = 0; i < 6; i++) {
            float lx = sq->x + sq->ax * sq_lp[i][0] * (al - 0.6f) - sq->az * sq_lp[i][1] * (ac - 0.6f);
            float lz = sq->z + sq->az * sq_lp[i][0] * (al - 0.6f) + sq->ax * sq_lp[i][1] * (ac - 0.6f);
            hm_proc_lamp_desc ld = { lx, hm_slice_height(slice, lx, lz), lz, atan2f(-(lx - sq->x), -(lz - sq->z)), 1 };
            hm_pg_reset(&ppg); hm_proc_build_lamp(&ld, &ppg); mb_append_proc_geom(mb, &ppg);
        }
        /* Notice board, stone well, gathering brazier + 3 benches, firewood & barrels (`slopeTown.ts`) */
        {
            float bx = sq->x + sq->ax * (-al + 2.5f) - sq->az * (ac - 3.0f);
            float bz = sq->z + sq->az * (-al + 2.5f) + sq->ax * (ac - 3.0f);
            hm_proc_town_prop_desc nb = { HM_TOWN_PROP_NOTICE, bx, hm_slice_height(slice, bx, bz), bz, sq_yaw + 3.1415926f, 1.0f };
            hm_pg_reset(&ppg); hm_proc_build_town_prop(&nb, &ppg); mb_append_proc_geom(mb, &ppg);

            float wx = sq->x + sq->ax * (-5.0f) - sq->az * (-6.0f);
            float wz = sq->z + sq->az * (-5.0f) + sq->ax * (-6.0f);
            hm_proc_town_prop_desc wl = { HM_TOWN_PROP_WELL, wx, hm_slice_height(slice, wx, wz), wz, sq_yaw, 1.2f };
            hm_pg_reset(&ppg); hm_proc_build_town_prop(&wl, &ppg); mb_append_proc_geom(mb, &ppg);

            float fx = sq->x + sq->ax * 6.0f - sq->az * 5.5f;
            float fz = sq->z + sq->az * 6.0f + sq->ax * 5.5f;
            hm_proc_town_prop_desc br = { HM_TOWN_PROP_BRAZIER, fx, hm_slice_height(slice, fx, fz), fz, 0.0f, 1.5f };
            hm_pg_reset(&ppg); hm_proc_build_town_prop(&br, &ppg); mb_append_proc_geom(mb, &ppg);

            static const float ba[3] = { 0.0f, 2.1f, 4.2f };
            for (int k = 0; k < 3; k++) {
                float px = fx + sinf(ba[k]) * 2.6f, pz = fz + cosf(ba[k]) * 2.6f;
                hm_proc_town_prop_desc bn = { HM_TOWN_PROP_BENCH, px, hm_slice_height(slice, px, pz), pz, ba[k] + 1.5708f, 1.0f };
                hm_pg_reset(&ppg); hm_proc_build_town_prop(&bn, &ppg); mb_append_proc_geom(mb, &ppg);
            }
            static const float fw[3][2] = { {-12.0f, -8.5f}, {11.0f, 8.5f}, {12.0f, -8.8f} };
            for (int k = 0; k < 3; k++) {
                float px = sq->x + sq->ax * fw[k][0] - sq->az * fw[k][1];
                float pz = sq->z + sq->az * fw[k][0] + sq->ax * fw[k][1];
                hm_proc_town_prop_desc fd = { HM_TOWN_PROP_FIREWOOD, px, hm_slice_height(slice, px, pz), pz, sq_yaw, 1.0f };
                hm_pg_reset(&ppg); hm_proc_build_town_prop(&fd, &ppg); mb_append_proc_geom(mb, &ppg);
                float px2 = px + sq->ax * 1.6f, pz2 = pz + sq->az * 1.6f;
                hm_proc_town_prop_desc bl = { HM_TOWN_PROP_BARREL, px2, hm_slice_height(slice, px2, pz2), pz2, (float)k * 1.7f, 1.0f };
                hm_pg_reset(&ppg); hm_proc_build_town_prop(&bl, &ppg); mb_append_proc_geom(mb, &ppg);
            }
        }
    }

    /* 1c. Street lamps every 21m along village street (`slopeVillage.ts` `lamps`) */
    if (w->lake.street_count > 1) {
        float s = 0.0f, next = 6.0f;
        int side = 1;
        for (int k = 0; k + 1 < w->lake.street_count; k++) {
            float ax = w->lake.street[k].x, az = w->lake.street[k].y;
            float bx = w->lake.street[k + 1].x, bz = w->lake.street[k + 1].y;
            float l = hypotf(bx - ax, bz - az);
            if (l < 0.1f) continue;
            float dx = (bx - ax) / l, dz = (bz - az) / l;
            while (next <= s + l) {
                float a = next - s;
                float lx = ax + dx * a - dz * (float)side * 3.1f;
                float lz = az + dz * a + dx * (float)side * 3.1f;
                bool in_sq = false;
                if (w->square.valid) {
                    const hm_level_square *sq = &w->square;
                    float du = fabsf((lx - sq->x) * sq->ax + (lz - sq->z) * sq->az);
                    float dv = fabsf(-(lx - sq->x) * sq->az + (lz - sq->z) * sq->ax);
                    in_sq = (du < sq->along + 3.0f && dv < sq->across + 3.0f);
                }
                if (!in_sq) {
                    hm_proc_lamp_desc ld = { lx, hm_slice_height(slice, lx, lz), lz, atan2f(dz * (float)side, -dx * (float)side), 1 };
                    hm_pg_reset(&ppg); hm_proc_build_lamp(&ld, &ppg); mb_append_proc_geom(mb, &ppg);
                }
                next += 21.0f;
                side = -side;
            }
            s += l;
        }
    }

    /* 2. Lakeside (shared C11 `hm_proc_buildings.c` + `hm_proc_props.c`): Arched Bridge, Jetty, Huts, Boats, Shore Lamps, Rink & Skaters */
    if (w->lake.valid) {
        if (w->lake.has_bridge) {
            hm_vec2 a = w->lake.bridge[0], b = w->lake.bridge[1];
            hm_proc_bridge_desc bd = {
                a.x, a.y, b.x, b.y,
                hm_slice_height(slice, a.x, a.y) + 0.25f,
                hm_slice_height(slice, b.x, b.y) + 0.25f,
                w->lake.level, 1.3f, 1.05f, 1.2f
            };
            hm_pg_reset(&ppg); hm_proc_build_bridge(&bd, &ppg); mb_append_proc_geom(mb, &ppg);
            /* Bridge end lamps (exact `laidLakeside`: at(t, 1.7) for t in {0, 1}) */
            float blen = hypotf(b.x - a.x, b.y - a.y);
            if (blen > 0.5f) {
                float dx = (b.x - a.x) / blen, dz = (b.y - a.y) / blen;
                for (int ti = 0; ti < 2; ti++) {
                    float px = (ti == 0 ? a.x : b.x) - dz * 1.7f;
                    float pz = (ti == 0 ? a.y : b.y) + dx * 1.7f;
                    hm_proc_lamp_desc ld = { px, hm_slice_height(slice, px, pz), pz, 0.0f, 1 };
                    hm_pg_reset(&ppg); hm_proc_build_lamp(&ld, &ppg); mb_append_proc_geom(mb, &ppg);
                }
            }
        }
        if (w->lake.has_jetty) {
            hm_vec2 a = w->lake.jetty[0], b = w->lake.jetty[1];
            hm_proc_jetty_desc jd = { a.x, a.y, b.x, b.y, hm_slice_height(slice, a.x, a.y), w->lake.level, 1 };
            hm_pg_reset(&ppg); hm_proc_build_jetty(&jd, &ppg); mb_append_proc_geom(mb, &ppg);
        }
        for (int i = 0; i < w->lake.hut_count; i++) {
            hm_proc_ice_hut_desc hd = { w->lake.huts[i].x, w->lake.huts[i].y, w->lake.level, i };
            hm_pg_reset(&ppg); hm_proc_build_ice_hut(&hd, &ppg); mb_append_proc_geom(mb, &ppg);
        }
        /* Boathouse slipway, ice-bound rowboat, trestles & upturned red rowboat (`slopeVillage.ts` `boatsBy`) */
        for (int i = 0; i < w->house_count; i++) {
            if (w->houses[i].role != HM_HOUSE_BOATHOUSE) continue;
            const hm_house *bh = &w->houses[i];
            float fx = cosf(bh->turn), fz = sinf(bh->turn);
            float bx = bh->x + fz * (-0.6f) - fx * (-4.6f);
            float bz = bh->z - fx * (-0.6f) - fz * (-4.6f);
            float ux = bh->x + fz * (bh->w * 0.5f + 1.6f) - fx * 1.2f;
            float uz = bh->z - fx * (bh->w * 0.5f + 1.6f) - fz * 1.2f;
            hm_proc_boathouse_boats_desc bbd = {
                bh->x, bh->y, bh->z, bh->w, bh->d, bh->turn,
                w->lake.level,
                fmaxf(w->lake.level, hm_slice_height(slice, bx, bz)),
                hm_slice_height(slice, ux, uz)
            };
            hm_pg_reset(&ppg); hm_proc_build_boathouse_boats(&bbd, &ppg); mb_append_proc_geom(mb, &ppg);
        }
        /* Shore lamps every 24m along the lakeside path (`slopeVillage.ts` `shoreLamps`) */
        if (w->lake.shore_count > 1) {
            float s = 0.0f, next = 10.0f;
            for (int k = 0; k + 1 < w->lake.shore_count; k++) {
                float ax = w->lake.shore[k].x, az = w->lake.shore[k].y;
                float bx = w->lake.shore[k + 1].x, bz = w->lake.shore[k + 1].y;
                float l = hypotf(bx - ax, bz - az);
                if (l < 0.1f) continue;
                float dx = (bx - ax) / l, dz = (bz - az) / l;
                while (next <= s + l) {
                    float a = next - s, mx = ax + dx * a, mz = az + dz * a;
                    float h_pos = hm_slice_height(slice, mx - dz * 3.0f, mz + dx * 3.0f);
                    float h_neg = hm_slice_height(slice, mx + dz * 3.0f, mz - dx * 3.0f);
                    int side = (h_pos >= h_neg) ? 1 : -1;
                    float lx = mx - dz * (float)side * 2.2f, lz = mz + dx * (float)side * 2.2f;
                    float ly = hm_slice_height(slice, lx, lz);
                    if (ly > w->lake.level + 0.3f) {
                        hm_proc_lamp_desc ld = { lx, ly, lz, atan2f(dz * (float)side, -dx * (float)side), 1 };
                        hm_pg_reset(&ppg); hm_proc_build_lamp(&ld, &ppg); mb_append_proc_geom(mb, &ppg);
                    }
                    next += 24.0f;
                }
                s += l;
            }
        }
        /* Swept Skating Rink snow bank + 4 flaming standing torches + 3 hooded skaters (`slopeTown.ts` L250-262) */
        if (w->lake.has_rink) {
            float ry = fmaxf(w->lake.level, hm_slice_height(slice, w->lake.rink_x, w->lake.rink_z)) + 0.10f;
            hm_proc_rink_desc rd = { w->lake.rink_x, w->lake.rink_z, w->lake.rink_r, ry, 1 };
            hm_pg_reset(&ppg); hm_proc_build_rink(&rd, &ppg); mb_append_proc_geom(mb, &ppg);

            static const float sk_col[3][6] = {
                { 0.54f, 0.16f, 0.16f, 0.91f, 0.88f, 0.82f },
                { 0.16f, 0.29f, 0.48f, 0.85f, 0.75f, 0.56f },
                { 0.29f, 0.42f, 0.23f, 0.54f, 0.23f, 0.16f }
            };
            for (int si = 0; si < 3; si++) {
                float rad = w->lake.rink_r * (0.35f + 0.20f * (float)si);
                float ang = 0.7f + (float)si * 2.1f;
                hm_proc_folk_desc fd = {
                    HM_FOLK_STAND, 3,
                    w->lake.rink_x + cosf(ang) * rad, ry, w->lake.rink_z + sinf(ang) * rad,
                    ang + 1.5708f,
                    sk_col[si][0], sk_col[si][1], sk_col[si][2],
                    sk_col[si][3], sk_col[si][4], sk_col[si][5],
                    0.78f, 0.63f, 0.53f
                };
                hm_pg_reset(&ppg); hm_proc_build_folk(&fd, &ppg); mb_append_proc_geom(mb, &ppg);
            }
        }
    }

    /* 2f. Colored Snow Dye Lines between every Slalom Gate's poles */
    for (int i = 0; i < w->gate_count; i++) {
        const hm_gate *g = &w->gates[i];
        float dx = g->x1 - g->x0, dz = g->z1 - g->z0;
        float len = sqrtf(dx * dx + dz * dz);
        if (len < 0.5f) continue;
        float px = -dz / len * 0.24f, pz = dx / len * 0.24f;
        float cr = g->is_red ? 0.85f : 0.14f;
        float cg = g->is_red ? 0.18f : 0.42f;
        float cb = g->is_red ? 0.20f : 0.88f;
        hm_vec3 a = hm_v3(g->x0 - px, g->y0 + 0.06f, g->z0 - pz);
        hm_vec3 b = hm_v3(g->x0 + px, g->y0 + 0.06f, g->z0 + pz);
        hm_vec3 c = hm_v3(g->x1 + px, g->y1 + 0.06f, g->z1 + pz);
        hm_vec3 d = hm_v3(g->x1 - px, g->y1 + 0.06f, g->z1 - pz);
        mb_quad(mb, a, b, c, d, cr, cg, cb, 0.0f);
    }

    /* 2g. Finish Line Gates & Resort Trail Fork Signposts via shared C11 `hm_proc_props.c` */
    for (int ri = 0; ri < slice->run_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        if (r->count < 8) continue;
        int fi = r->count - 4;
        float fx = r->points[fi].x, fz = r->points[fi].y;
        float dx = r->points[fi + 1].x - r->points[fi - 1].x;
        float dz = r->points[fi + 1].y - r->points[fi - 1].y;
        float dl = hypotf(dx, dz);
        if (dl > 1e-4f) { dx /= dl; dz /= dl; } else { dx = 0.0f; dz = 1.0f; }
        float lx = dz, lz = -dx;
        float lo = -10.0f, hi = 10.0f;
        hm_run_edges(r, (float)fi * r->step, &lo, &hi);
        float px0 = fx + lx * (hi + 1.8f), pz0 = fz + lz * (hi + 1.8f);
        float px1 = fx + lx * (lo - 1.8f), pz1 = fz + lz * (lo - 1.8f);
        hm_proc_finish_gate_desc fgd = {
            px0, hm_slice_height(slice, px0, pz0), pz0,
            px1, hm_slice_height(slice, px1, pz1), pz1,
            dx, dz, 1
        };
        hm_pg_reset(&ppg); hm_proc_build_finish_gate(&fgd, &ppg); mb_append_proc_geom(mb, &ppg);

        const float sign_fracs[2] = { 0.03f, 0.42f };
        for (int si = 0; si < 2; si++) {
            int idx = (int)((float)(r->count - 2) * sign_fracs[si]);
            if (idx < 1) idx = 1;
            if (idx >= r->count - 1) idx = r->count - 2;
            float sx = r->points[idx].x, sz = r->points[idx].y;
            float sdx = r->points[idx + 1].x - r->points[idx - 1].x;
            float sdz = r->points[idx + 1].y - r->points[idx - 1].y;
            float sdl = hypotf(sdx, sdz);
            if (sdl > 1e-4f) { sdx /= sdl; sdz /= sdl; } else { sdx = 0.0f; sdz = 1.0f; }
            float slx = sdz, slz = -sdx;
            float slo = -10.0f, shi = 10.0f;
            hm_run_edges(r, (float)idx * r->step, &slo, &shi);
            float wx = sx + slx * (shi + 1.8f), wz = sz + slz * (shi + 1.8f);
            hm_proc_fork_sign_desc fsd = { wx, hm_slice_height(slice, wx, wz), wz, atan2f(-sdx, -sdz) };
            hm_pg_reset(&ppg); hm_proc_build_fork_sign(&fsd, &ppg); mb_append_proc_geom(mb, &ppg);
        }
    }
    hm_pg_free(&ppg);

    /* 3. Flanking Kicker Lip Marker Poles (`0x23262b`, 1.7m, `slope.ts` L1421-1470); animated orange flags built in `build_kickers_mesh` */
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float half_w = k->width * 0.5f;
        float side = 1.2f * (k->length / 7.0f);
        float lip_a = k->length * 0.5f; /* `u = L` relative to ramp center `k->x, k->z` */
        float lx = k->dir_z, lz = -k->dir_x;
        float yaw = atan2f(k->dir_x, k->dir_z);
        for (int s = -1; s <= 1; s += 2) {
            float xoff = (float)s * (half_w + side + 0.4f);
            float px = k->x + k->dir_x * lip_a + lx * xoff;
            float pz = k->z + k->dir_z * lip_a + lz * xoff;
            float py = hm_slice_height(slice, px, pz);
            hm_vec3 po = hm_v3(px, py, pz);
            /* Charcoal pole (0x23262b, linear as three takes it; 1.7m tall, 0.06m wide) */
            mb_box_xform(mb, po, yaw, 0.0f, 0.85f, 0.0f, 0.06f, 1.72f, 0.06f, 0.0168f, 0.0194f, 0.0242f, 0.0f);
        }
    }
}

/* Exact 1:1 `kickerShape` + `kickerSurface` smooth 40x19 snow body & feathered blue lip dye (`game/slope.ts` L1398-1460)! */
static inline float kicker_shape_h(const hm_kicker *k, float u, float x) {
    float L = k->length, H = k->height, B = fmaxf(k->back, 0.5f);
    float f = 0.0f;
    if (u > 0.0f && u <= L) {
        float t = u / L;
        f = H * t * t;
    } else if (u > L && u < L + B) {
        f = H * (1.0f - (u - L) / B);
    }
    if (f <= 0.0f) return 0.0f;
    float half_w = k->width * 0.5f;
    float side = 1.2f * (L / 7.0f);
    float ax = fabsf(x);
    float q = hm_clampf((ax - half_w) / fmaxf(side, 0.2f), 0.0f, 1.0f);
    float s = 1.0f - q * q * (3.0f - 2.0f * q); /* (eased over at the top and out at the foot) */
    return f * s;
}

static void append_kicker_grid(foliage_buf *fb, const hm_kicker *k, const hm_slice *slice,
                               const float *us, int nu, const float *xs, int nx,
                               float lift, bool norm_uv) {
    int total = nu * nx;
    hm_vec3 *pos  = (hm_vec3 *)malloc((size_t)total * sizeof(hm_vec3));
    hm_vec3 *nrm  = (hm_vec3 *)calloc((size_t)total, sizeof(hm_vec3));
    float   *uarr = (float   *)malloc((size_t)total * sizeof(float));
    float   *varr = (float   *)malloc((size_t)total * sizeof(float));
    if (!pos || !nrm || !uarr || !varr) { free(pos); free(nrm); free(uarr); free(varr); return; }

    float half_l = k->length * 0.5f;
    float lx = k->dir_z, lz = -k->dir_x;
    float u_min = us[0], u_span = fmaxf(us[nu - 1] - u_min, 1e-4f);
    float x_min = xs[0], x_span = fmaxf(xs[nx - 1] - x_min, 1e-4f);

    for (int i = 0; i < nu; i++) {
        float u = us[i];
        float along = u - half_l;
        for (int j = 0; j < nx; j++) {
            float x = xs[j];
            float px = k->x + k->dir_x * along + lx * x;
            float pz = k->z + k->dir_z * along + lz * x;
            float kh = kicker_shape_h(k, u, x);
            float v_lift = lift;
            if (!norm_uv && (i == 0 || i == nu - 1 || j == 0 || j == nx - 1)) v_lift = -0.025f;
            float py = hm_slice_height(slice, px, pz) + kh + v_lift;
            int idx = i * nx + j;
            pos[idx]  = hm_v3(px, py, pz);
            uarr[idx] = norm_uv ? ((x - x_min) / x_span) : (x / 9.0f);
            varr[idx] = norm_uv ? ((u - u_min) / u_span) : (u / 9.0f);
        }
    }

    /* Smooth averaged vertex normals (`BufferGeometry.computeVertexNormals()`) */
    for (int i = 1; i < nu; i++) {
        for (int j = 1; j < nx; j++) {
            int a = (i - 1) * nx + (j - 1), b = a + 1, c = a + nx, d = c + 1;
            hm_vec3 n1 = hm_v3_cross(hm_v3_sub(pos[c], pos[a]), hm_v3_sub(pos[b], pos[a]));
            hm_vec3 n2 = hm_v3_cross(hm_v3_sub(pos[c], pos[b]), hm_v3_sub(pos[d], pos[b]));
            if (n1.y < 0.0f) n1 = hm_v3_scale(n1, -1.0f);
            if (n2.y < 0.0f) n2 = hm_v3_scale(n2, -1.0f);
            nrm[a] = hm_v3_add(nrm[a], n1); nrm[c] = hm_v3_add(nrm[c], n1); nrm[b] = hm_v3_add(nrm[b], n1);
            nrm[b] = hm_v3_add(nrm[b], n2); nrm[c] = hm_v3_add(nrm[c], n2); nrm[d] = hm_v3_add(nrm[d], n2);
        }
    }
    for (int idx = 0; idx < total; idx++) nrm[idx] = hm_v3_norm(nrm[idx]);
    if (!norm_uv) {
        for (int i = 0; i < nu; i++) {
            for (int j = 0; j < nx; j++) {
                if (i == 0 || i == nu - 1 || j == 0 || j == nx - 1) {
                    int idx = i * nx + j;
                    nrm[idx] = hm_slice_normal(slice, pos[idx].x, pos[idx].z);
                }
            }
        }
    }

    for (int i = 1; i < nu; i++) {
        for (int j = 1; j < nx; j++) {
            int ids[6] = {
                (i - 1) * nx + (j - 1), i * nx + (j - 1), (i - 1) * nx + j,
                (i - 1) * nx + j,       i * nx + (j - 1), i * nx + j
            };
            for (int t = 0; t < 6; t++) {
                int id = ids[t];
                foliage_vert fv = {
                    pos[id].x, pos[id].y, pos[id].z,
                    nrm[id].x, nrm[id].y, nrm[id].z,
                    lx, 0.0f, lz, /* store lateral corduroy axis in color slot */
                    uarr[id], varr[id], norm_uv ? 1.0f : 0.0f
                };
                fb_push(fb, fv);
            }
        }
    }
    free(pos); free(nrm); free(uarr); free(varr);
}

static void build_kickers_mesh(foliage_buf *snow_fb, foliage_buf *dye_fb, foliage_buf *flag_fb,
                               const hm_world *w, const hm_slice *slice) {
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float L = k->length, B = fmaxf(k->back, 0.5f);
        float half_w = k->width * 0.5f;
        float side = 1.2f * (L / 7.0f);

        /* Exact `buildKicker` cross-section (`game/slope.ts` L1453-1457): 6 side-berm + 11 deck + 6 side-berm = 25 pts */
        float xs[25];
        int nx = 0;
        for (int j = 0; j <= 6; j++) xs[nx++] = -half_w - side + (side * (float)j) / 6.0f;
        for (int j = 1; j < 12; j++) xs[nx++] = -half_w + (2.0f * half_w * (float)j) / 12.0f;
        for (int j = 0; j <= 6; j++) xs[nx++] =  half_w + (side * (float)j) / 6.0f;

        /* 40 lengthwise slices + exact lip row `u = L` so the crest line is razor-crisp! */
        float us[42];
        int nu = 0;
        bool has_lip = false;
        for (int s = 0; s <= 40; s++) {
            float u = ((L + B) * (float)s) / 40.0f;
            if (!has_lip && u > L + 1e-4f) { us[nu++] = L; has_lip = true; }
            if (fabsf(u - L) <= 1e-4f) has_lip = true;
            us[nu++] = u;
        }
        append_kicker_grid(snow_fb, k, slice, us, nu, xs, nx, 0.012f, false);

        /* Exact blue lip dye overlay (`u in [L - 0.38, L - 0.02]`, `x in [-half_w, +half_w]`, `lift = +0.024`) */
        float dus[4], dxs[13];
        for (int s = 0; s <= 3; s++)  dus[s] = (L - 0.38f) + (0.36f * (float)s) / 3.0f;
        for (int j = 0; j <= 12; j++) dxs[j] = -half_w + (2.0f * half_w * (float)j) / 12.0f;
        append_kicker_grid(dye_fb, k, slice, dus, 4, dxs, 13, 0.024f, true);

        /* Exact wind-fluttering orange triangular lip flags (`slope.ts` L1423, L1462-1470, L1484) */
        float lip_a = L * 0.5f;
        float lx = k->dir_z, lz = -k->dir_x;
        float turn = atan2f(k->dir_x, k->dir_z);
        static const float tri_pts[3][3] = {
            { 0.0f, 1.68f,  0.0f  },
            { 0.0f, 1.28f,  0.0f  },
            { 0.0f, 1.48f, -0.55f }
        };
        for (int si = 0; si < 2; si++) {
            float xoff = (si == 0 ? -1.0f : 1.0f) * (half_w + side + 0.4f);
            float px = k->x + k->dir_x * lip_a + lx * xoff;
            float pz = k->z + k->dir_z * lip_a + lz * xoff;
            float py = hm_slice_height(slice, px, pz);
            for (int fside = 0; fside < 2; fside++) {
                /* Metal default frontFacingWinding is CW: {0,1,2} is CW from -X, {1,0,2} is CW from +X */
                float fsign = (fside == 0) ? -1.0f : 1.0f;
                int order[3] = { fside == 0 ? 0 : 1, fside == 0 ? 1 : 0, 2 };
                for (int v = 0; v < 3; v++) {
                    const float *tp = tri_pts[order[v]];
                    foliage_vert fv = {
                        px, py, pz,
                        tp[0], tp[1], tp[2],
                        turn, (float)i, (float)si,
                        fsign, 0.0f, 0.0f
                    };
                    fb_push(flag_fb, fv);
                }
            }
        }
    }
}

static inline hm_vec3 cave_world(hm_vec3 base, float sy, float cy, float lat, float y_val, float z_out) {
    return hm_v3(base.x + lat * cy + z_out * sy, y_val, base.z - lat * sy + z_out * cy);
}

/* Shared C11 Cave Mound + Smooth Lofted Craggy Rock Face + Recessed Arch (`hm_proc_dungeon.c`) + Natural Camp! */
static void append_cave_mouths(mesh_buf *mb, const hm_dungeon *d, const hm_slice *slice) {
    const float CAVE_HW = 2.3f, CAVE_TALL = 4.4f, CAVE_ROUGH = 0.7f;
    const float HOLE_HALF = CAVE_HW + CAVE_ROUGH + 0.7f;
    const float MOUND_HALF = HOLE_HALF + 3.0f;
    const float T_HOLE = 11.5f;

    hm_proc_geom pg;
    hm_pg_init(&pg);

    for (int i = 0; i < d->mouth_count; i++) {
        hm_vec3 o = d->mouth_pos[i];
        float yaw = d->mouth_yaw[i];
        float sy = sinf(yaw), cy = cosf(yaw);
        float y0 = o.y;

        hm_proc_cave_desc cd;
        memset(&cd, 0, sizeof(cd));
        cd.ox = o.x; cd.oy = o.y; cd.oz = o.z;
        cd.yaw = yaw;
        cd.cave_hw = CAVE_HW;
        cd.cave_tall = CAVE_TALL;
        cd.cave_rough = CAVE_ROUGH;
        cd.hole_to = T_HOLE;
        cd.seed = i;
        cd.z_into_pos = 0;
        cd.include_tunnel = 1;
        float t_end = T_HOLE + 2.5f;
        for (int ri = 0; ri <= HM_PROC_MOUND_ROWS; ri++) {
            float t = (t_end * (float)ri) / (float)HM_PROC_MOUND_ROWS;
            for (int ci = 0; ci < HM_PROC_MOUND_W; ci++) {
                float lat = -MOUND_HALF + (2.0f * MOUND_HALF * (float)ci) / (float)(HM_PROC_MOUND_W - 1);
                hm_vec3 wp = cave_world(o, sy, cy, lat, y0, -t);
                cd.ground_grid[ri * HM_PROC_MOUND_W + ci] = hm_slice_height(slice, wp.x, wp.z);
            }
        }
        hm_pg_reset(&pg);
        hm_proc_build_cave_mouth(&cd, &pg);
        mb_append_proc_geom(mb, &pg);

        /* Outdoor Camp Clearing (`hm_proc_build_camp`: river-stone campfire, charred logs, bench logs, ski rack, firewood, mouth torches & seated Hermit!) */
        hm_proc_camp_desc cmp = {
            o.x, o.y, o.z,
            -sy, -cy,
            7.5f, CAVE_HW,
            1, 1, (uint32_t)(i + 1)
        };
        hm_pg_reset(&pg);
        hm_proc_build_camp(&cmp, &pg);
        mb_append_proc_geom(mb, &pg);
    }
    hm_pg_free(&pg);
}

/* Build dynamic procedural Dungeon / Church Crypt / Underground Deeps + Ice Escape Tunnel mesh via shared C11 `hm_proc_dungeon.c`. */
static void build_procedural_dungeon_mesh(mesh_buf *mb, const hm_dungeon *d) {
    hm_proc_dungeon_desc dd;
    memset(&dd, 0, sizeof(dd));
    dd.mode = (d->mode == HM_CAVE_DEEPS) ? 1 : 0;
    dd.room_count = d->room_count > HM_PROC_MAX_ROOMS ? HM_PROC_MAX_ROOMS : d->room_count;
    dd.torch_count = d->torch_count > HM_PROC_MAX_TORCH ? HM_PROC_MAX_TORCH : d->torch_count;
    dd.braziers_lit = d->braziers_lit;
    dd.door_unlocked = d->door_unlocked ? 1 : 0;
    dd.has_key = d->has_key ? 1 : 0;
    dd.captive_present = d->captive_present ? 1 : 0;
    dd.captive_freed = d->captive_freed ? 1 : 0;
    dd.chest_opened = d->chest_opened ? 1 : 0;
    dd.include_escape_tunnel = 1;
    dd.locked_door_z = d->locked_door_z;
    dd.key_x = d->key_x; dd.key_z = d->key_z;
    dd.captive_x = d->captive_x; dd.captive_z = d->captive_z;
    dd.chest_x = d->chest_x; dd.chest_z = d->chest_z;
    dd.hermit_x = d->hermit_x; dd.hermit_z = d->hermit_z;
    for (int i = 0; i < 3; i++) dd.brazier_z[i] = d->brazier_z[i];
    for (int i = 0; i < dd.room_count; i++) {
        dd.rooms[i].x0 = d->rooms[i].x0;
        dd.rooms[i].x1 = d->rooms[i].x1;
        dd.rooms[i].z0 = d->rooms[i].z0;
        dd.rooms[i].z1 = d->rooms[i].z1;
        dd.rooms[i].floor_y = d->rooms[i].floor_y;
        dd.rooms[i].tag = (int32_t)d->rooms[i].tag;
    }
    for (int i = 0; i < dd.torch_count; i++) {
        dd.torch_xyz[i * 3 + 0] = d->torches[i].x;
        dd.torch_xyz[i * 3 + 1] = d->torches[i].y;
        dd.torch_xyz[i * 3 + 2] = d->torches[i].z;
    }

    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_dungeon(&dd, &pg);
    mb_append_proc_geom(mb, &pg);
    hm_pg_free(&pg);
}

/* Shared C11 Frost-Shattered Alpine Granite Boulder (`hm_proc_props.c`, exact match to Browser `slopeRocks.ts`) */
static void build_boulder_mesh(mesh_buf *mb) {
    hm_proc_geom pg;
    hm_pg_init(&pg);
    hm_proc_build_boulder(0x424F554Cu, &pg);
    mb_append_proc_geom(mb, &pg);
    hm_pg_free(&pg);
}

/* ---------------- Public entry points (`hm_scene.h`) ---------------- */

void hm_scene_buf_free(hm_scene_buf *mb) {
    free(mb->data);
    memset(mb, 0, sizeof(*mb));
}

void hm_foliage_buf_free(hm_foliage_buf *fb) {
    free(fb->data);
    memset(fb, 0, sizeof(*fb));
}

void hm_scene_conifer(hm_foliage_buf *wood, hm_foliage_buf *fol, int is_pine, int variant, bool whole) {
    build_conifer_proto(wood, fol, is_pine, variant, whole);
}

void hm_scene_far_tree(hm_foliage_buf *fb)  { build_far_tree_mesh(fb); }
void hm_scene_tree_disc(hm_foliage_buf *fb) { build_tree_disc_mesh(fb); }
void hm_scene_unit_box(hm_scene_buf *mb)    { build_unit_box_mesh(mb); }
void hm_scene_pole(hm_scene_buf *mb)        { build_pole_mesh(mb); }
void hm_scene_boulder(hm_scene_buf *mb)     { build_boulder_mesh(mb); }

void hm_scene_static_world(hm_scene_buf *mb, const hm_world *w, const hm_slice *slice) {
    build_static_world_mesh(mb, w, slice);
}

void hm_scene_cave_mouths(hm_scene_buf *mb, const hm_dungeon *d, const hm_slice *slice) {
    append_cave_mouths(mb, d, slice);
}

void hm_scene_kickers(hm_foliage_buf *snow, hm_foliage_buf *dye, hm_foliage_buf *flag,
                      const hm_world *w, const hm_slice *slice) {
    build_kickers_mesh(snow, dye, flag, w, slice);
}

void hm_scene_dungeon(hm_scene_buf *mb, const hm_dungeon *d) {
    build_procedural_dungeon_mesh(mb, d);
}

/* 48 segments by 12 rings, a fan at the middle (the macOS host's renderer builds it so when it starts). */
int hm_scene_lake_ice(const hm_lake *lk, hm_ice_vert **out) {
    *out = NULL;
    if (!lk->valid) return 0;
    const int segs = 48, rings = 12;
    size_t maxv = (size_t)(segs * (1 + (rings - 1) * 2) * 3);
    hm_ice_vert *iv = (hm_ice_vert *)calloc(maxv, sizeof(hm_ice_vert));
    if (!iv) return 0;
    float co = cosf(lk->turn), si = sinf(lk->turn);
    float ly = lk->level + 0.08f;
    float inv_r = lk->has_rink ? (1.0f / fmaxf(lk->rink_r, 1.0f)) : 0.0f;
    hm_ice_vert center = make_ice_vert(lk, 0.0f, 0.0f, co, si, ly, inv_r);
    size_t cnt = 0;
    for (int r = 0; r < rings; r++) {
        float f0 = (float)r / (float)rings, f1 = (float)(r + 1) / (float)rings;
        for (int s = 0; s < segs; s++) {
            float a0 = (float)s * 6.2831853f / (float)segs;
            float a1 = (float)((s + 1) % segs) * 6.2831853f / (float)segs;
            if (r == 0) {
                iv[cnt++] = center;
                iv[cnt++] = make_ice_vert(lk, f1, a0, co, si, ly, inv_r);
                iv[cnt++] = make_ice_vert(lk, f1, a1, co, si, ly, inv_r);
            } else {
                hm_ice_vert p00 = make_ice_vert(lk, f0, a0, co, si, ly, inv_r), p10 = make_ice_vert(lk, f0, a1, co, si, ly, inv_r);
                hm_ice_vert p01 = make_ice_vert(lk, f1, a0, co, si, ly, inv_r), p11 = make_ice_vert(lk, f1, a1, co, si, ly, inv_r);
                iv[cnt++] = p00; iv[cnt++] = p01; iv[cnt++] = p10;
                iv[cnt++] = p10; iv[cnt++] = p01; iv[cnt++] = p11;
            }
        }
    }
    *out = iv;
    return (int)cnt;
}
