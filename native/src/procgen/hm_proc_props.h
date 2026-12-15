#ifndef HM_PROC_PROPS_H
#define HM_PROC_PROPS_H

#include <stdint.h>
#include "hm_proc_mesh.h"

/*
 * Shared C11 Procedural World Props, Village Lakeside, Cave Camp, Boulders, Folk & Course Furniture.
 * Compiled natively into macOS/iOS AND to WebAssembly (`procgen.wasm`) for Browser 1:1 parity.
 */

/* ---------------- 1. Lakeside & Village Props ---------------- */

typedef struct {
    float x, y, z;
    float yaw;
    int32_t include_glow; /* 1 = emit warm lantern glass box (`HM_MAT_FLAME`) */
} hm_proc_lamp_desc;

typedef struct {
    float ax, az;
    float bx, bz;
    float y_start;     /* ground(ax, az) */
    float lake_level;
    int32_t include_lamp; /* 1 = emit end lantern post */
} hm_proc_jetty_desc;

typedef struct {
    float x, z;
    float lake_level;
    int32_t index;     /* drives yaw = index * 1.3f and red vs weathered palette */
} hm_proc_ice_hut_desc;

typedef struct {
    float x, y, z;
    float yaw;
    int32_t upturned;  /* 0 = upright keel on ice/ground, 1 = upturned on trestles */
    float r, g, b;
} hm_proc_boat_desc;

typedef struct {
    float bh_x, bh_y, bh_z;
    float bh_w, bh_d, bh_turn;
    float lake_level;
    float y_ice_boat;  /* max(lake_level, ground(bx, bz)) */
    float y_upturned;  /* ground(ux, uz) */
} hm_proc_boathouse_boats_desc;

typedef struct {
    float rx, rz, rr;
    float y;           /* max(lake_level, ground(rx, rz)) + 0.1f */
    int32_t include_bank; /* 1 = emit snow bank torus around rink */
} hm_proc_rink_desc;

typedef enum {
    HM_TOWN_PROP_WELL       = 0,
    HM_TOWN_PROP_BRAZIER    = 1,
    HM_TOWN_PROP_BENCH      = 2,
    HM_TOWN_PROP_BARREL     = 3,
    HM_TOWN_PROP_FIREWOOD   = 4,
    HM_TOWN_PROP_TORCH      = 5,
    HM_TOWN_PROP_ANVIL      = 6,
    HM_TOWN_PROP_NOTICE     = 7
} hm_proc_town_prop_kind;

typedef struct {
    int32_t kind;
    float x, y, z;
    float yaw;
    float scale;
} hm_proc_town_prop_desc;

void hm_proc_build_lamp(const hm_proc_lamp_desc *d, hm_proc_geom *out);
void hm_proc_build_jetty(const hm_proc_jetty_desc *d, hm_proc_geom *out);
void hm_proc_build_ice_hut(const hm_proc_ice_hut_desc *d, hm_proc_geom *out);
void hm_proc_build_boat(const hm_proc_boat_desc *d, hm_proc_geom *out);
void hm_proc_build_boathouse_boats(const hm_proc_boathouse_boats_desc *d, hm_proc_geom *out);
void hm_proc_build_rink(const hm_proc_rink_desc *d, hm_proc_geom *out);
void hm_proc_build_town_prop(const hm_proc_town_prop_desc *d, hm_proc_geom *out);

/* ---------------- 2. Alpine Granite Boulders ---------------- */

/* Exact `slopeRocks.ts` makeBoulderGeometry: detail-2 icosahedron + 3D FBM + 4 cleavage planes. */
void hm_proc_build_boulder(uint32_t seed, hm_proc_geom *out);

/* ---------------- 3. Hooded & Robed Folk (Hermit, Skaters, Captive, Spirit, Keepers) ---------------- */

typedef enum {
    HM_FOLK_STAND = 0,
    HM_FOLK_SIT   = 1,
    HM_FOLK_KNEEL = 2
} hm_proc_folk_pose;

typedef struct {
    int32_t pose;       /* hm_proc_folk_pose */
    int32_t part_mask;  /* 1 = body only, 2 = head only (at local origin), 3 = combined in world space */
    float x, y, z;      /* world placement (used when part_mask == 3) */
    float yaw;          /* world yaw facing +Z in local space */
    float robe_r, robe_g, robe_b;
    float hood_r, hood_g, hood_b;
    float skin_r, skin_g, skin_b;
} hm_proc_folk_desc;

/* Returns head_y (vertical offset of head origin above feet). */
float hm_proc_build_folk(const hm_proc_folk_desc *d, hm_proc_geom *out);

/* ---------------- 4. Cave Outdoor Camp ---------------- */

typedef struct {
    float mouth_x, mouth_y, mouth_z;
    float ax, az;       /* inward unit vector */
    float camp_r;       /* 7.5f */
    float mouth_hw;     /* 2.8f */
    int32_t include_hermit; /* 1 = emit seated green/red hooded hermit on bench log */
    int32_t include_skis;   /* 1 = emit leaning alpine skis on ski rack */
    uint32_t seed;
} hm_proc_camp_desc;

void hm_proc_build_camp(const hm_proc_camp_desc *d, hm_proc_geom *out);

/* ---------------- 5. Course Furniture (Fork Signs & Finish Line Gates) ---------------- */

typedef struct {
    float x, y, z;
    float yaw;
} hm_proc_fork_sign_desc;

typedef struct {
    float x0, y0, z0;   /* left post base */
    float x1, y1, z1;   /* right post base */
    float dir_x, dir_z; /* downhill unit direction */
    int32_t include_paint; /* 1 = emit blue & white snow finish bands */
} hm_proc_finish_gate_desc;

void hm_proc_build_fork_sign(const hm_proc_fork_sign_desc *d, hm_proc_geom *out);
void hm_proc_build_finish_gate(const hm_proc_finish_gate_desc *d, hm_proc_geom *out);

#endif /* HM_PROC_PROPS_H */
