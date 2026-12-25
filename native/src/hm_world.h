#ifndef HM_WORLD_H
#define HM_WORLD_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_give.h"
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Living Alpine World Props & Atmosphere in pure C11 (shared across macOS & iOS):
 *   - Instanced winter conifer forest populated from `slice.cover`
 *   - Frost-shattered snow-capped alpine boulders (`slopeRocks.ts`)
 *   - Piste marker poles (culled at merged junctions) & per-run slalom gates (`slopeGates.ts`)
 *   - Rideable sculpted snow kickers with parabolic ramps + sloped backs (`KICK` in `slope.ts`)
 *   - Threewaters village (`g2-threewaters.json`: houses with exact roles/orientations, square,
 *     accurately sized frozen tarn, bridge, jetty, ice rink, and ice-fishers' huts)
 *   - Exact tree, boulder, and village house collision queries (`intoTree`, `intoHouse`)
 *   - Continuous carved twin ski tracks & falling snow / ski powder spray particles
 */

#define HM_MAX_VISIBLE_TREES    16384
#define HM_MAX_SHADOW_TREES      2048
#define HM_TREE_VARIANTS            4
#define HM_TREE_PROTO_COUNT         8 /* 0..3 = 4 unique growConifer Spruces; 4..7 = 4 unique growPine Mountain Pines */
#define HM_MAX_VISIBLE_BOULDERS  6144
#define HM_MAX_SHADOW_BOULDERS   1024
#define HM_MAX_POLES             4096
#define HM_MAX_GATES              512
#define HM_MAX_KICKERS            256
#define HM_MAX_HOUSES             128
#define HM_TRACK_MAX_SEGMENTS    1024
#define HM_MAX_SNOW_FLAKES       2400
#define HM_MAX_SPRAY_PARTS        768
#define HM_MAX_GRAIN_PARTS        512
#define HM_MAX_BREATH_PARTS        32
#define HM_MAX_LAMP_LIGHTS         64
#define HM_MAX_TOTAL_PARTS     (HM_MAX_SNOW_FLAKES + HM_MAX_SPRAY_PARTS + HM_MAX_GRAIN_PARTS + HM_MAX_BREATH_PARTS + 64)

typedef struct {
    float x, y, z;
    float scale;
    float yaw;
    float tint;       /* exact `own` in [0,1] from `treesIn` */
    float lean;
    float species;    /* 0..3 = Spruce variants 0..3, 4..7 = Mountain Pine variants 0..3 */
} hm_tree_instance;

typedef struct {
    float x, y, z;
    float sx, sy, sz;
    float yaw;
    float pitch;
} hm_boulder_instance;

typedef struct {
    float x, y, z;
    float height;
    float r, g, b;
    float flag_yaw;   /* >= 0 draws a fluttering slalom banner; < 0 plain piste pole */
} hm_pole_instance;

typedef enum {
    HM_GATE_AHEAD  = 0,
    HM_GATE_PASSED = 1,
    HM_GATE_MISSED = 2
} hm_gate_state;

typedef struct {
    int   run_idx;
    float s;          /* arc-length down its run */
    float left;       /* lateral offset left of centerline */
    float wide;       /* pole-to-pole width (6.5 m) */
    int   pole0, pole1;
    bool  is_red;
    hm_gate_state state;
    float x0, y0, z0; /* left/right pole ground coordinates for snow dye line */
    float x1, y1, z1;
} hm_gate;

typedef struct {
    int   run_idx;
    float s;          /* arc-length down its run */
    float x, y, z;
    float dir_x, dir_z;
    float width;
    float length;     /* ramp length up to lip */
    float back;       /* sloped back behind lip */
    float height;     /* lip height over terrain */
    float cached_safe_off; /* lazy-cached fastest safe lip speed (<= 13 m/s blow) */
} hm_kicker;

typedef enum {
    HM_HOUSE_PLAIN     = 0,
    HM_HOUSE_INN       = 1,
    HM_HOUSE_SMITHY    = 2,
    HM_HOUSE_SHOP      = 3,
    HM_HOUSE_LODGE     = 4,
    HM_HOUSE_BOATHOUSE = 5,
    HM_HOUSE_CHAPEL    = 6
} hm_house_role;

typedef enum {
    HM_STYLE_TIMBER = 0,
    HM_STYLE_WOODEN = 1,
    HM_STYLE_CHAPEL = 2
} hm_house_style;

typedef struct {
    float x, y, z;
    float w, d, h;
    float heights[4];
    float turn;       /* exact `Building.turn` bearing from `slopeVillage.ts` */
    float r, g, b;
    int   storeys;
    int   bays;
    float jetty;
    bool  gable;
    float door;
    float basement;
    int   end_door;
    int   dormers;
    int   seed;
    hm_house_style style;
    hm_house_role role;
    bool  is_chapel;
    bool  is_inn;
} hm_house;

typedef struct {
    bool  valid;
    float cx, cz, level;
    float turn;
    float rx, rz;     /* semi-axes: long/2 and broad/2! */
    bool  has_bridge;
    hm_vec2 bridge[2];
    bool  has_jetty;
    hm_vec2 jetty[2];
    bool  has_rink;
    float rink_x, rink_z, rink_r;
    int   hut_count;
    hm_vec2 huts[8];
    int   shore_count;
    hm_vec2 shore[64];
    int   street_count;
    hm_vec2 street[64];
} hm_lake;

typedef struct {
    float x, y, z;
    float nx, ny, nz;
    float age, side, skid, deep;
    float across_x, across_z;
} hm_track_vert;

typedef struct {
    float lx, ly, lz;
    float rx, ry, rz;
    float heading;
    float age;
    float half_w;
    float skid;
    float deep;
    hm_vec3 norm;
    bool connected;
} hm_track_node;

typedef struct {
    float x, y, z;
    float size;
    float alpha;
    float kind;
    float pad0, pad1;
} hm_gpu_particle;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float life, max_life;
    float size;
} hm_spray_part;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float life, max_life;
    float size;
    float phase;
} hm_grain_part;

typedef struct {
    bool  hit;
    float nx, nz;     /* outward push normal */
    float into;       /* penetration depth (m) */
    const char *what; /* "ran into a tree", "ran into a house", etc. */
    float tx, tz;     /* Where the tree run into stands (trees only) */
} hm_hit_info;

#define HM_MAX_BIRDS      18
#define HM_MAX_TRAIL_PTS  24

typedef struct {
    float cx, cy, cz;
    float radius, speed, phase;
    float x, y, z, yaw, wing_phase;
} hm_bird;

/* Which of many things stand where, by squares of `HM_WHERE_CELL` metres, so that those near a point are found without asking all of them:
 * `item` has them square by square, in their own order within one, and `start` where each square's begin (one more than there are squares). */
#define HM_WHERE_CELL 16.0f
typedef struct { float x0, z0; int nx, nz; int *start, *item; } hm_where;

typedef struct {
    hm_tree_instance *all_trees;
    int total_trees;
    hm_where trees_where, boulders_where;
    /* The land's cover as its trees go by, aligned with `far_grid`: the world's, with woods laid on below `WOODS_UP` (`woodsReaching`
     * in `game/slopeLand.ts`); the hosts paint the far woods from it */
    uint8_t *woods_cover;

    hm_tree_instance visible_trees[HM_MAX_VISIBLE_TREES]; /* Near (`whole`): 3D boughSprig + high-detail growConifer (< 105m) */
    int visible_tree_count;
    hm_tree_instance mid_trees[HM_MAX_VISIBLE_TREES];     /* Mid (`simple`): creased needle cards + simplified wood (105..290m) */
    int mid_tree_count;
    hm_tree_instance far_trees[HM_MAX_VISIBLE_TREES];     /* Far (`painted`): crossed `farTrees` fir billboards (290..2400m) */
    int far_tree_count;
    hm_tree_instance shadow_trees[HM_MAX_SHADOW_TREES];
    int shadow_tree_count;

    hm_boulder_instance *all_boulders;
    int total_boulders;
    float boulders_reach; /* How far out the broadest of them is run into, metres */
    hm_boulder_instance visible_boulders[HM_MAX_VISIBLE_BOULDERS];
    int visible_boulder_count;
    hm_boulder_instance shadow_boulders[HM_MAX_SHADOW_BOULDERS];
    int shadow_boulder_count;

    hm_pole_instance poles[HM_MAX_POLES];
    int pole_count;
    bool poles_dirty;

    hm_gate gates[HM_MAX_GATES];
    int gate_count;

    hm_kicker kickers[HM_MAX_KICKERS];
    int kicker_count;

    hm_house houses[HM_MAX_HOUSES];
    int house_count;
    hm_level_square square;
    hm_vec2 village_foot;
    bool has_village_foot;
    hm_lake lake;
    hm_vec4 lamp_lights[HM_MAX_LAMP_LIGHTS]; /* xyz = lantern bulb pos, w = base intensity */
    int lamp_light_count;

    /* Soaring alpine birds (`slopeAir.ts`) & Forgotten Slope backcountry trail (`slopeTrail.ts`) */
    hm_bird birds[HM_MAX_BIRDS];
    int bird_count;
    hm_vec3 trail_pts[HM_MAX_TRAIL_PTS];
    int trail_count;

    hm_track_node track_ring[HM_TRACK_MAX_SEGMENTS];
    int track_head;
    int track_count;
    float last_track_x, last_track_z;
    bool track_active;
    hm_track_vert track_verts[HM_TRACK_MAX_SEGMENTS * 24];
    int track_vert_count;

    float snow_offsets[HM_MAX_SNOW_FLAKES * 4];
    hm_spray_part spray[HM_MAX_SPRAY_PARTS];
    int spray_cursor;
    hm_grain_part grains[HM_MAX_GRAIN_PARTS];
    int grain_cursor;
    hm_spray_part breath[HM_MAX_BREATH_PARTS];
    int breath_cursor;
    float breath_timer;
    float last_foot_x, last_foot_z;
    bool foot_step_left;
    hm_gpu_particle gpu_particles[HM_MAX_TOTAL_PARTS];
    int gpu_particle_count;
    uint32_t rng_state;
} hm_world;

/* Build the entire world; narrows pistes & levels village pads on `slice` in-place BEFORE CDLOD build! */
void hm_world_build(hm_world *w, hm_slice *slice, const char *village_path);
void hm_world_free(hm_world *w);
/* How much more snow lies over the mountains, in metres: `DEEPER` in `game/slopeLand.ts`, and `SNOW_LIES` in the shaders. */
#define HM_SNOW_DEEPER 1.0f
/* The land about the pistes brought to two metres, its steep faces carved finer (`hm_proc_fine.c`), and what stands on it seated again. */
/* First its rock is laid higher where it stands out of the snow (`risenUp` in `game/slopeLand.ts`), but by the `n` places in `clear`
 * (the caves' mouths and camps), which are to stay as they were dug. */
void hm_world_refine_land(hm_world *w, hm_slice *slice, const hm_vec3 *clear, int n);

/* Reset all slalom gates on `run_idx` to fresh red/blue and mark GPU pole buffer dirty. */
void hm_world_reset_gates(hm_world *w, int run_idx);

/* Update a gate's visual state (Gold on pass, Grey on miss) and flag GPU sync. */
void hm_world_set_gate_state(hm_world *w, int gate_idx, hm_gate_state state);

/* Frustum-cull trees & boulders for main view and shadow pass. */
void hm_world_cull_trees(hm_world *w,
                         hm_vec3 cam_pos,
                         hm_vec3 focus_pos,
                         const hm_frustum *frustum,
                         float lod_scale);

void hm_world_reset_tracks(hm_world *w);

void hm_world_update_fx(hm_world *w,
                        const hm_slice *slice,
                        hm_vec3 cam_pos,
                        hm_vec3 skier_pos,
                        float skier_heading,
                        float skier_speed,
                        float skier_skid,
                        bool skier_airborne,
                        bool on_foot,
                        bool in_interior,
                        float breath_h,
                        float breath_fwd,
                        float land_impulse,
                        float snow_intensity,
                        float dt,
                        float time_sec);

/* Query kicker ramp elevation lift + ramp fraction (`bumpShare`, 0..1) at world (x, z). */
float hm_world_kicker_lift(const hm_world *w, float x, float z, float *out_share);

/* Exact collision queries (`intoTree`, `intoHouse` with open doors for Inn/Shop/Lodge, boulders). */
hm_hit_info hm_world_collide_tree(const hm_world *w, float x, float z, float body_r);
/* The trees whose feet are within `r` metres, for steering between them (`treesAbout`): x, z and reach of each; how many. */
int hm_world_trees_about(const hm_world *w, float x, float z, float r, hm_vec3 *out, int most);
/* The same, for going through them (`hm_give.h`); and the snow shaken off one gone into, going so fast. */
int hm_world_trees_met(const hm_world *w, float x, float z, float r, hm_give_tree *out, int most);
void hm_world_shake_tree(hm_world *w, const hm_give_tree *t, hm_vec3 going);
hm_hit_info hm_world_collide_boulder(const hm_world *w, float x, float z, float y, float body_r);
hm_hit_info hm_world_collide_house(const hm_world *w, float x, float z, float y, float body_r, bool on_foot);

/* How high the boards of a house walked into (the inn, the shop, the lodge) lie over its foot: `timberFloor`, and the boards' top in
 * `hm_proc_buildings.c`. */
#define HM_HOUSE_FLOOR 0.48f
/* What one on foot stands on at a point: the boards of a house walked into, within its walls, and the `land` anywhere else. */
float hm_world_floor(const hm_world *w, float x, float z, float land);

#endif /* HM_WORLD_H */
