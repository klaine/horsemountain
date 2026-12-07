#ifndef HM_CDLOD_H
#define HM_CDLOD_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Sub-Metre Continuous Distance-Dependent LOD (CDLOD) Quadtree in pure C11.
 *
 * Each rendered node is an instanced 64x64-quad GPU patch (`HM_CDLOD_PATCH_RES = 64`):
 *   LOD 0:   16 m node ->  0.25 m grid spacing (sub-metre bicubic + GPU micro-displacement!)
 *   LOD 1:   32 m node ->  0.50 m grid spacing (sub-metre snow)
 *   LOD 2:   64 m node ->  1.00 m grid spacing (matches `snow` 1:1)
 *   LOD 3:  128 m node ->  2.00 m grid spacing
 *   LOD 4:  256 m node ->  4.00 m grid spacing (matches `near` 1:1)
 *   LOD 5:  512 m node ->  8.00 m grid spacing
 *   LOD 6: 1024 m node -> 16.00 m grid spacing (matches `far` 1:1)
 *   LOD 7+: 2048 m..   -> 32.00 m+ grid spacing for distant peaks
 *
 * Sub-metre leaf nodes (LOD 0 = 16 m) are only expanded where `snow` data exists,
 * keeping load time fast while delivering ultra-dense 0.25 m geometry across every piste.
 */

#define HM_CDLOD_PATCH_RES   64
#define HM_CDLOD_LEAF_SIZE   16.0f
#define HM_CDLOD_MAX_LEVELS  12
#define HM_CDLOD_MAX_VISIBLE 8192

/* GPU instance struct — layout matches `CDLODPatch` in `shaders/terrain.metal`. */
typedef struct {
    float x0;
    float z0;
    float size;
    float lod_level;
    float morph_start;
    float morph_end;
    float pad0;
    float pad1;
} hm_cdlod_patch;

typedef struct {
    float x0, z0, size;
    float min_y, max_y;
    int32_t level;
    int32_t children[4]; /* -1 if leaf or empty */
} hm_cdlod_node;

typedef struct {
    hm_cdlod_node *nodes;
    int node_count;
    int node_cap;
    int root_idx;
    int max_level;
    float world_x0, world_z0, world_x1, world_z1;
    /* Selection output (updated every frame in < 0.1 ms) */
    hm_cdlod_patch visible[HM_CDLOD_MAX_VISIBLE];
    int visible_count;
    int per_level_counts[HM_CDLOD_MAX_LEVELS];
    float ranges[HM_CDLOD_MAX_LEVELS];
} hm_cdlod;

bool hm_cdlod_build(hm_cdlod *q, const hm_slice *slice);
void hm_cdlod_free(hm_cdlod *q);

void hm_cdlod_select(hm_cdlod *q,
                     hm_vec3 camera_pos,
                     const hm_frustum *frustum,
                     float fovy_rad,
                     float viewport_height,
                     float lod_scale);

#endif /* HM_CDLOD_H */
