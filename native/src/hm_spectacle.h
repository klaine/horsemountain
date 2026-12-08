#ifndef HM_SPECTACLE_H
#define HM_SPECTACLE_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"
#include "hm_slice.h"
#include "hm_world.h"

/*
 * Yeti Arena Half-Pipe Bowl, Boosters, Beaten-Yeti Launch Spectacles & Autonomous Demo Pilot
 * Ports: `slopeArena.ts`, `slopeSaucer.ts`, `slopePlane.ts`, `slopeStorm.ts`,
 *        `slopeArm.ts`, `slopeSnowman.ts`, `slopeCart.ts`, `slopeBlast.ts`, and `demo` pilot.
 */

typedef enum {
    HM_SPEC_NONE     = 0,
    HM_SPEC_SAUCER   = 1, /* UFO tractor-beam abduction */
    HM_SPEC_BIPLANE  = 2, /* Alpine biplane fly-by snag */
    HM_SPEC_TORNADO  = 3, /* Swirling snow tornado vortex */
    HM_SPEC_ROBOTARM = 4, /* Giant articulated robot arm fling */
    HM_SPEC_SNOWMAN  = 5, /* Towering alpine snowman sentinel */
    HM_SPEC_CART     = 6  /* Rocket sled blast-off */
} hm_spectacle_kind;

#define HM_MAX_BLASTS      16
#define HM_MAX_ICE_SPIRES  24
#define HM_MAX_SPLATTERS  384
#define HM_MAX_BLOOD_DROPS 160
#define HM_MAX_SPEC_PROPS 512

typedef struct {
    bool  active;
    float x, y, z;
    float radius, max_radius;
    float life, max_life;
    float r, g, b;
} hm_blast;

typedef struct {
    bool  active;
    float x, y, z;
    float target_y;
    float vy;
    float radius, height;
    float life;
} hm_ice_spire;

typedef struct {
    bool  active;
    float x, y, z;
    float size, stretch;
    float yaw, pitch;
    float age, spread_t; /* spread_t > 0 => pool growing over 1.6s */
    float r, g, b;
} hm_splatter;

typedef struct {
    bool  active;
    float x, y, z;
    float vx, vy, vz;
    float size;
    float age;
    bool  bloody;
} hm_blood_drop;

/* Generic instanced 3D box/prop emitted by spectacles, arena boosters, birds, etc. */
typedef struct {
    float x, y, z;
    float sx, sy, sz;
    float yaw, pitch;
    float r, g, b, emissive;
} hm_dyn_prop;

/* Dedicated sculpted 3D spectacle mesh transform (`hm_models_build_spectacle` 0..5) */
typedef struct {
    bool  active;
    int   model_kind; /* 0=Biplane, 1=UFO Saucer, 2=Minecart, 3=Snowman, 4=Catapult, 5=Boulder */
    float x, y, z;
    float scale;
    float yaw, pitch;
} hm_spec_model;

typedef struct {
    /* Yeti Arena Half-Pipe Bowl & Boosters */
    bool  arena_active;
    int   arena_run;
    float arena_s0, arena_s1;
    hm_vec3 booster_pos[6];
    int   booster_count;

    /* Active Beaten-Yeti Launch Spectacle */
    hm_spectacle_kind active_spec;
    hm_spec_model     hero_model;
    int   next_spec_cycle;
    float spec_time;
    float spec_duration;
    hm_vec3 spec_origin;
    float spec_yaw;

    /* Frost King Falling Glacial Ice Spires */
    hm_ice_spire spires[HM_MAX_ICE_SPIRES];

    /* 3D Blast Shockwaves & Exact `slopeSplatter.ts` Flying Blood Drops + Stretched Snow Splashes + Spreading Pools */
    hm_blast      blasts[HM_MAX_BLASTS];
    hm_splatter   splatters[HM_MAX_SPLATTERS];
    hm_blood_drop drops[HM_MAX_BLOOD_DROPS];
    int           splatter_cursor;
    int           drop_cursor;
    uint32_t      rng;

    /* Per-frame dynamic GPU props (UFO, Biplane, Tornado rings, Robot Arm, Snowman, Ice Spires, Arena Boosters) */
    hm_dyn_prop dyn_props[HM_MAX_SPEC_PROPS];
    int         dyn_prop_count;
} hm_spectacle_sys;

void hm_spectacle_init(hm_spectacle_sys *sp);
void hm_spectacle_reset(hm_spectacle_sys *sp);

/* Spawn a Yeti Arena half-pipe booster zone ahead on the piste (`slopeArena.ts`). */
void hm_spectacle_lay_arena(hm_spectacle_sys *sp, const hm_slice *slice, int run_idx, float start_s);

/* Trigger the next beaten-Yeti spectacle (UFO / Biplane / Tornado / Robot Arm / Snowman / Rocket Cart). */
const char *hm_spectacle_trigger_yeti_launch(hm_spectacle_sys *sp, hm_vec3 pos, float yaw);

/* Trigger a 3D blast shockwave & `slopeSplatter.ts` ballistic blood spray / spreading pool. */
void hm_spectacle_add_blast(hm_spectacle_sys *sp, hm_vec3 pos, float max_rad, float r, float g, float b);
void hm_spectacle_add_splatter(hm_spectacle_sys *sp, hm_vec3 pos, float size, bool bloody);
void hm_spectacle_spray_blood(hm_spectacle_sys *sp, const hm_slice *slice, hm_vec3 pos, hm_vec3 dir, int drops, bool bloody);
void hm_spectacle_blood_pool(hm_spectacle_sys *sp, const hm_slice *slice, hm_vec3 pos, float size, bool bloody);

/* Drop a Frost King glacial ice spire ahead of the skier (`LAST` in `slopeOrcs.ts`). */
void hm_spectacle_drop_spire(hm_spectacle_sys *sp, const hm_slice *slice, float x, float z);

/* Step all spectacles, boosters, blasts, ice spires & build dynamic GPU prop array. */
void hm_spectacle_step(hm_spectacle_sys *sp,
                       const hm_slice *slice,
                       hm_vec3 skier_pos,
                       float *io_skier_speed,
                       bool *out_spire_hit,
                       bool *out_boost_chime,
                       float dt,
                       float time_sec);

/* Autonomous Demo / Watch Pilot: steers down piste, threads gates, and lines up on kickers for tricks! */
void hm_demo_pilot(const hm_slice *slice,
                   const hm_world *world,
                   int run_idx,
                   float skier_x, float skier_z,
                   float skier_heading,
                   float skier_down_s,
                   bool airborne,
                   float *out_steer,
                   bool *out_tuck,
                   bool *out_brake,
                   bool *out_jump,
                   bool *out_grab);

#endif /* HM_SPECTACLE_H */
