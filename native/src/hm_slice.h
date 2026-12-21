#ifndef HM_SLICE_H
#define HM_SLICE_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"

/*
 * Native C11 reader for Grand Horse Mountain slope slices (`slopes/g2.json`, `slopes/w2-*.json`),
 * matching `src/core/skiSlice.ts` exactly:
 *   - `snow`: 1 m grid along pistes (sparse rows packed via `spans`/`rows`, NaN outside)
 *   - `near`: 4 m grid around the runs
 *   - `far`: 16 m grid for surrounding mountain ranges
 *   - `cover`: uint8 land-cover codes aligned with `far`
 *   - `run` + optional `branches`: ski run polylines and piste half-widths
 */

typedef struct {
    float x0, z0;
    float cell;
    int nx, nz;
    float *data; /* size = nx * nz; NaN where absent */
} hm_grid;

typedef struct {
    char id[64];
    float from;       /* distance along main run where branch departs (0 for resort pistes) */
    float step;       /* metres between polyline points (4 m) */
    float drop;
    float length;
    float squash_above;
    float squash_keep;
    float squash_shade; /* how much steeper than it stands the land above is shaded (1 / keep, or what `tools/sculpt.ts` left it) */
    int count;
    hm_vec2 *points;  /* [count] world (x, z) */
    float *heights;   /* [count] snow height along centerline */
    hm_vec2 *piste;   /* [count] (right <= 0, left >= 0) widths */
} hm_run;

typedef struct {
    char world[64];
    char world_name[128];
    char peak[128];
    float half;
    hm_grid snow;
    hm_grid near_grid;
    hm_grid far_grid;
    uint8_t *cover;   /* far_grid.nx * far_grid.nz */
    int run_count;    /* 1 main run + branches */
    hm_run *runs;     /* runs[0] is main run, runs[1..] are branches */
    /* Precomputed piste grooming & machine flow map at 2 m resolution (RGBA16: R=how far groomed; G, metres
     * across the run's line, 64 either way; B, metres down it, to 8192; A, 65535 where a run's line reaches) */
    uint16_t *piste_rgba;
    int piste_nx, piste_nz;
    float piste_x0, piste_z0, piste_cell;
    /* Precomputed mountain ridge self-shadow maps (0 = deep peak shadow, 255 = direct sun) */
    uint8_t *ridge_near; /* aligned with near_grid */
    uint8_t *ridge_far;  /* aligned with far_grid */
} hm_slice;

bool hm_slice_load(const char *path, hm_slice *out, char *err_buf, int err_cap);
void hm_slice_free(hm_slice *s);

/* Bilinear height sample on a single grid (returns NAN if outside or any corner is NAN). */
float hm_grid_sample(const hm_grid *g, float x, float z);

/* Combined 3-tier height sample (snow -> near -> far), with optional surface normal. */
float hm_slice_height(const hm_slice *s, float x, float z);
hm_vec3 hm_slice_normal(const hm_slice *s, float x, float z);

/* Build the `near_grid`-resolution piste grooming mask for GPU shading. */
void hm_slice_build_piste_mask(hm_slice *s);

/* Compute mountain ridge self-shadow maps (`ridge_far` and `ridge_near`) for sun direction. */
void hm_slice_build_ridge_shade(hm_slice *s, hm_vec3 sun_dir);

/* Query point (x, z) along a run: returns closest arc-length s, lateral offset, and tangent. */
void hm_run_frame(const hm_run *r, float x, float z, float hint_s,
                  float *out_s, float *out_left, hm_vec2 *out_dir);

/* Interpolated piste (right <= 0, left >= 0) half-widths at arc-length s along a run. */
void hm_run_edges(const hm_run *r, float s, float *out_lo, float *out_hi);

/* Human-readable alpine run name matching `RESORT` / `OLD_RUNS` in `game/slope.ts`. */
const char *hm_run_label(const hm_run *r);

/* Distance outside all pistes (< 0 means on a groomed piste); skip_run >= 0 excludes one run. */
float hm_slice_outside_pistes(const hm_slice *s, int skip_run, float x, float z);

/* Narrow pistes around their ends near Threewaters village (`narrowPistes` in `slopeVillage.ts`). */
void hm_slice_narrow_pistes(hm_slice *s);

/* Level house pads and village square in both `snow` and `near_grid` (`levelVillage` in `slopeVillage.ts`). */
typedef struct {
    float x, y, z;
    float w, d, turn;
} hm_level_pad;

typedef struct {
    bool valid;
    float x, y, z;
    float ax, az;
    float along, across;
} hm_level_square;

void hm_slice_level_village(hm_slice *s, const hm_level_pad *pads, int pad_count, const hm_level_square *sq);

/* Level outdoor cave camp pad and carve the tunnel throat in `snow` and `near_grid` (`carve` in `slopeDungeon.ts`). */
void hm_slice_carve_cave(hm_slice *s, hm_vec3 mouth_pos, float mouth_yaw, hm_vec3 camp_pos);

#endif /* HM_SLICE_H */
