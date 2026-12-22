#ifndef HM_PROC_MESH_H
#define HM_PROC_MESH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hm_math.h"

/*
 * Shared C11 Procedural Geometry Core (compiled natively for macOS/iOS AND to WebAssembly for Browser).
 * Zero platform headers, zero Objective-C, zero Three.js dependencies.
 */

typedef enum {
    HM_MAT_STONE       = 0,
    HM_MAT_PLASTER     = 1,
    HM_MAT_WOOD        = 2,
    HM_MAT_TILE        = 3,
    HM_MAT_METAL       = 4,
    HM_MAT_GLASS       = 5,
    HM_MAT_WINDOW      = 6,
    HM_MAT_SNOW        = 7,
    HM_MAT_DUNG_FLOOR  = 8,
    HM_MAT_DUNG_WALL   = 9,
    HM_MAT_DUNG_CAP    = 10,
    HM_MAT_DUNG_LIP    = 11,
    HM_MAT_IRON        = 12,
    HM_MAT_GOLD        = 13,
    HM_MAT_FABRIC      = 14,
    HM_MAT_FLAME       = 15,
    HM_MAT_BARK_FIR    = 16,
    HM_MAT_BARK_PINE   = 17,
    HM_MAT_ROCK_MOUND  = 18,
    HM_MAT_ROCK_FACE   = 19,
    HM_MAT_BARK_BIRCH  = 20,
    HM_MAT_COUNT       = 21
} hm_proc_mat;

/* 14 floats (56 bytes) — flat ABI shared identically between C11 Native and Float32Array in JS/WASM. */
typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float r, g, b;
    float emissive;
    float open;     /* 1.0 = outdoor / sky-exposed (snow eligible), 0.0 = interior (no snow); also snow blend for cave */
    float mat_id;   /* (float)hm_proc_mat */
} hm_proc_vert;

typedef struct {
    hm_proc_vert *data;
    int32_t count;
    int32_t cap;
} hm_proc_geom;

/* 24 floats (96 bytes) — foliage card transform + crown center + color + kind for trees. */
typedef struct {
    float m[16];          /* column-major 4x4 matrix (matches Three.js Matrix4 / InstancedMesh directly!) */
    float cx, cy, cz;     /* spherical crown shading centre in tree-local/world space */
    float r, g, b;        /* final snow-blended linear foliage RGB */
    float face_up;        /* [0..1] upward facing factor */
    float kind;           /* 0 = spruce needle, 1 = pine tuft, 2 = far conifer billboard, 3 = bare twigs */
} hm_proc_card;

typedef struct {
    hm_proc_geom wood;
    hm_proc_card *cards;
    int32_t card_count;
    int32_t card_cap;
} hm_proc_tree_out;

/* Deterministic LCG PRNG shared by trees, buildings, and dungeons. */
typedef struct {
    uint32_t s;
} hm_prng;

static inline uint32_t hm_prng_u32(hm_prng *r) {
    r->s = r->s * 1664525u + 1013904223u;
    return r->s;
}
static inline float hm_prng_next(hm_prng *r) {
    return (float)(hm_prng_u32(r) >> 8) * (1.0f / 16777216.0f);
}
static inline float hm_prng_range(hm_prng *r, float a, float b) {
    return a + (b - a) * hm_prng_next(r);
}
static inline int hm_prng_int(hm_prng *r, int a, int b) {
    return a + (int)(hm_prng_next(r) * (float)(b - a + 1) * 0.9999f);
}
static inline bool hm_prng_chance(hm_prng *r, float p) {
    return hm_prng_next(r) < p;
}
static inline float hm_hash_u32_f(uint32_t seed) {
    seed = (seed ^ 61u) ^ (seed >> 16);
    seed *= 9u;
    seed = seed ^ (seed >> 4);
    seed *= 0x27d4eb2du;
    seed = seed ^ (seed >> 15);
    return (float)(seed & 0xFFFFu) / 65536.0f;
}

/* Smoothstep and deterministic 2D noise / FBM shared across C11 and WASM. */
float hm_proc_smooth(float x);
float hm_proc_vnoise2(float x, float z, int seed);
float hm_proc_fbm2(float x, float z, int octaves);

/* Geometry buffer lifecycle & emission helpers. */
void hm_pg_init(hm_proc_geom *g);
void hm_pg_reset(hm_proc_geom *g);
void hm_pg_free(hm_proc_geom *g);
void hm_pg_push(hm_proc_geom *g, hm_proc_vert v);

void hm_pt_init(hm_proc_tree_out *t);
void hm_pt_reset(hm_proc_tree_out *t);
void hm_pt_free(hm_proc_tree_out *t);
void hm_pt_push_card(hm_proc_tree_out *t, hm_proc_card c);

void hm_pg_tri(hm_proc_geom *g, hm_vec3 a, hm_vec3 b, hm_vec3 c,
               float r, float gr, float bl, float emissive, float open, hm_proc_mat mat);
void hm_pg_tri_uv(hm_proc_geom *g,
                  hm_vec3 a, hm_vec3 na, float ua, float va, float ra, float ga, float ba, float oa,
                  hm_vec3 b, hm_vec3 nb, float ub, float vb, float rb, float gb, float bb, float ob,
                  hm_vec3 c, hm_vec3 nc, float uc, float vc, float rc, float gc, float bc, float oc,
                  float emissive, hm_proc_mat mat);
void hm_pg_quad(hm_proc_geom *g, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                float r, float gr, float bl, float emissive, float open, hm_proc_mat mat);
void hm_pg_quad_uv(hm_proc_geom *g, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                   float u0, float v0, float u1, float v1,
                   float r, float gr, float bl, float emissive, float open, hm_proc_mat mat);
void hm_pg_box_xform(hm_proc_geom *g, hm_vec3 origin, float yaw,
                     float cx, float cy, float cz,
                     float sx, float sy, float sz,
                     float r, float gr, float bl, float emissive, float open, hm_proc_mat mat);
void hm_pg_flame_pyramid(hm_proc_geom *g, float fx, float fy, float fz, float scale);

#endif /* HM_PROC_MESH_H */
