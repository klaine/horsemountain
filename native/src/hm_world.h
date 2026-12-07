#ifndef HM_WORLD_H
#define HM_WORLD_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Living Alpine World Props & Atmosphere in pure C11 (shared across macOS & iOS):
 *   - Instanced winter conifer forest populated from `slice.cover` (20,000+ trees)
 *   - Red/blue piste marker poles & slalom gates along every piste
 *   - Rideable sculpted snow kickers (launch the skier into big air!)
 *   - Threewaters village loader (`slopes/g2-threewaters.json`: 64 timber/wooden buildings + chapel + frozen tarn)
 *   - Continuous carved twin ski tracks in the snow
 *   - Falling alpine snow & dynamic ski powder spray particles
 */

#define HM_MAX_VISIBLE_TREES    16384
#define HM_MAX_SHADOW_TREES      2048
#define HM_MAX_VISIBLE_BOULDERS  6144
#define HM_MAX_SHADOW_BOULDERS   1024
#define HM_MAX_POLES             4096
#define HM_MAX_KICKERS          256
#define HM_MAX_HOUSES           128
#define HM_TRACK_MAX_SEGMENTS   384
#define HM_MAX_SNOW_FLAKES     2400
#define HM_MAX_SPRAY_PARTS      768
#define HM_MAX_TOTAL_PARTS     (HM_MAX_SNOW_FLAKES + HM_MAX_SPRAY_PARTS)

/* GPU instance layout matching `TreeInstance` in `terrain.metal`. */
typedef struct {
    float x, y, z;
    float scale;      /* height / overall scale (6..19 m) */
    float yaw;        /* radians */
    float tint;       /* 0..1 spruce vs pine hue + snow load variation */
    float lean;       /* subtle slope lean */
    float pad;
} hm_tree_instance;

/* GPU instance layout matching `BoulderInstance` in `terrain.metal`. */
typedef struct {
    float x, y, z;
    float sx, sy, sz;
    float yaw;
    float pitch;
} hm_boulder_instance;

/* GPU instance layout for piste poles & gate banners. */
typedef struct {
    float x, y, z;
    float height;
    float r, g, b;
    float flag_yaw;   /* >= 0 draws a fluttering slalom banner; < 0 plain piste pole */
} hm_pole_instance;

/* Rideable snow kicker ramp along a piste. */
typedef struct {
    float x, y, z;
    float dir_x, dir_z; /* downhill unit vector */
    float width;
    float length;
    float height;
} hm_kicker;

/* Village building loaded from `slopes/g2-threewaters.json`. */
typedef struct {
    float x, y, z;
    float w, d, h;
    float turn;
    float r, g, b;
    int storeys;
    bool is_chapel;
    bool is_inn;
} hm_house;

/* Frozen alpine tarn from `g2-threewaters.json`. */
typedef struct {
    bool valid;
    float cx, cz, level;
    float turn;
    float rx, rz;
} hm_lake;

/* Carved ski track vertex (twin left/right grooves). */
typedef struct {
    float x, y, z;
    float age;        /* 0 = fresh, 1 = old faded */
    float side;       /* 0 = outer edge, 1 = groove center */
    float pad0, pad1, pad2;
} hm_track_vert;

typedef struct {
    float lx, ly, lz;
    float rx, ry, rz;
    float heading;
    float age;
    bool connected;
} hm_track_node;

/* GPU particle (falling snow flake or ski powder spray puff). */
typedef struct {
    float x, y, z;
    float size;
    float alpha;
    float kind;       /* 0 = crisp snow flake, 1 = billowing powder puff */
    float pad0, pad1;
} hm_gpu_particle;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float life, max_life;
    float size;
} hm_spray_part;

typedef struct {
    /* All generated forest trees */
    hm_tree_instance *all_trees;
    int total_trees;

    /* Per-frame culled GPU buffers */
    hm_tree_instance visible_trees[HM_MAX_VISIBLE_TREES];
    int visible_tree_count;
    hm_tree_instance shadow_trees[HM_MAX_SHADOW_TREES];
    int shadow_tree_count;

    /* Frost-shattered snow-capped alpine boulders (port of `game/slopeRocks.ts`) */
    hm_boulder_instance *all_boulders;
    int total_boulders;
    hm_boulder_instance visible_boulders[HM_MAX_VISIBLE_BOULDERS];
    int visible_boulder_count;
    hm_boulder_instance shadow_boulders[HM_MAX_SHADOW_BOULDERS];
    int shadow_boulder_count;

    /* Piste markers & slalom gates */
    hm_pole_instance poles[HM_MAX_POLES];
    int pole_count;

    /* Rideable snow kickers */
    hm_kicker kickers[HM_MAX_KICKERS];
    int kicker_count;

    /* Threewaters village */
    hm_house houses[HM_MAX_HOUSES];
    int house_count;
    hm_lake lake;

    /* Continuous carved ski tracks */
    hm_track_node track_ring[HM_TRACK_MAX_SEGMENTS];
    int track_head;
    int track_count;
    float last_track_x, last_track_z;
    bool track_active;
    hm_track_vert track_verts[HM_TRACK_MAX_SEGMENTS * 24]; /* 2 skis * 2 tris * 6 verts = 24 */
    int track_vert_count;

    /* Particles: falling snow + dynamic ski spray */
    float snow_offsets[HM_MAX_SNOW_FLAKES * 4]; /* local box x,y,z + phase */
    hm_spray_part spray[HM_MAX_SPRAY_PARTS];
    int spray_cursor;
    hm_gpu_particle gpu_particles[HM_MAX_TOTAL_PARTS];
    int gpu_particle_count;
    uint32_t rng_state;
} hm_world;

void hm_world_build(hm_world *w, const hm_slice *slice, const char *village_path);
void hm_world_free(hm_world *w);

/* Frustum-cull trees for main view and shadow pass. */
void hm_world_cull_trees(hm_world *w,
                         hm_vec3 cam_pos,
                         hm_vec3 focus_pos,
                         const hm_frustum *frustum,
                         float lod_scale);

/* Reset carved ski tracks (e.g., on restart/piste switch). */
void hm_world_reset_tracks(hm_world *w);

/* Update carved ski tracks & particles for the current frame. */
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
                        float time_sec);

/* Query kicker ramp elevation lift + launch impulse at world (x, z). */
float hm_world_kicker_lift(const hm_world *w, float x, float z, float *out_launch_vy);

#endif /* HM_WORLD_H */
