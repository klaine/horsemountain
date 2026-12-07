#ifndef HM_GAME_H
#define HM_GAME_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_cdlod.h"
#include "hm_combat.h"
#include "hm_dungeon.h"
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_slice.h"
#include "hm_village.h"
#include "hm_world.h"

typedef enum {
    HM_CAM_BEHIND = 0,
    HM_CAM_HIGH   = 1,
    HM_CAM_FREE   = 2
} hm_cam_mode;

typedef enum {
    HM_RIDER_MOUNTED = 0, /* Horse & Rider — iconic Grand Horse Mountain! */
    HM_RIDER_SKIER   = 1, /* Alpine Skier */
    HM_RIDER_HORSE   = 2  /* Solo Horse on quad skis */
} hm_rider_kind;

typedef enum {
    HM_WX_CLEAR    = 0,
    HM_WX_SNOW     = 1,
    HM_WX_WHITEOUT = 2,
    HM_WX_NIGHT    = 3,   /* Starry night + Aurora Borealis + headlamp! */
    HM_WX_COUNT    = 4
} hm_weather_kind;

typedef struct {
    bool left, right, forward, brake, jump;
    bool fire, interact, grab;
    bool free_up, free_down;
    float steer_axis;     /* -1..+1 analog gamepad steering */
    float mouse_steer_x;  /* -1..+1 normalized cursor X when mouse steering is active */
    float mouse_steer_y;  /* -1..+1 normalized cursor Y (up=tuck, down=tall) */
    float mouse_dx, mouse_dy;
    bool mouse_look;
} hm_input;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float heading;        /* travel direction in XZ plane (0 = +Z) */
    float ski_yaw;        /* visual ski yaw (includes skid pivot & 78-deg hockey-stop brake!) */
    float speed;          /* m/s along slope */
    float ask_x;          /* eased steering input (-1..+1) */
    float steer_rate;     /* current turn rate (rad/s) */
    float lean_angle;     /* centripetal carving lean (radians) */
    float tuck_amt;       /* 0..1 aerodynamic tuck crouch */
    float absorb;         /* 0..1 landing / kicker knee compression */
    float skid;           /* 0..1 skidded turn intensity */
    float brake_amt;      /* 0..1 hockey-stop brake */
    float brake_side;     /* -1 or +1 side skis swing during hockey stop */
    hm_vec3 ground_n;     /* smoothed 3D surface normal under skis for slope alignment */
    float down_s;
    float left_off;
    float start_y;
    bool  airborne;
    float air_time;
    float land_impulse;
    bool  on_foot;        /* strolling Threewaters village on foot */
    bool  fallen;         /* crashed / tumbling in the snow (`stepFallen` in slope.ts) */
    float fall_timer;
    float fall_roll;
    float grace_timer;    /* brief post-recovery collision grace */
    char  fall_reason[64];
} hm_skier;

typedef struct {
    bool gate_chime, trick_chime, shot, boom, hit, loot;
} hm_sfx_events;

typedef struct {
    hm_slice       slice;
    hm_cdlod       cdlod;
    hm_world       world;
    hm_score_sys   score;
    hm_combat      combat;
    hm_dungeon     dungeon;
    hm_village_sys village;

    int active_run;
    hm_skier skier;
    hm_rider_kind rider_kind;
    hm_weather_kind weather;
    bool king_due;

    /* Camera */
    hm_cam_mode cam_mode;
    hm_vec3 cam_pos;
    hm_vec3 cam_target;
    hm_vec3 cam_ahead;    /* smoothly blended runDir + travelDir (`placeView` in slope.ts) */
    hm_vec3 cam_follow;   /* laterally eased follow point */
    float cam_yaw;
    float cam_pitch;
    float fovy_deg;

    /* Live GPU Terrain LOD & Visual Settings */
    float lod_scale;
    int   lod_preset;
    bool  micro_detail;
    bool  ultra_materials;
    bool  shadows_on;
    bool  weather_on;
    bool  minimap_on;
    bool  mouse_steer;
    bool  show_debug_hud;
    bool  wireframe;
    bool  lod_heatmap;
    bool  paused;
    float time_sec;

    /* Derived frame matrices, weather & telemetry */
    hm_mat4 view_proj;
    hm_mat4 shadow_vp;
    hm_vec3 sun_dir;
    float   night_amt;       /* smooth 0..1 */
    float   whiteout_amt;    /* smooth 0..1 */
    float   proj_scale_y;
    float   fps_smooth;
    float   frame_ms;
    hm_sfx_events sfx;
    char    context_prompt[160];
} hm_game;

bool hm_game_init(hm_game *g, const char *slope_path, const char *village_path,
                  char *err_buf, int err_cap);
void hm_game_free(hm_game *g);

void hm_game_reset_run(hm_game *g, int run_index);
void hm_game_goto_village(hm_game *g);
void hm_game_enter_cave(hm_game *g);
void hm_game_summon_king(hm_game *g);
void hm_game_toggle_orcs(hm_game *g);
void hm_game_cycle_rider(hm_game *g);
void hm_game_cycle_weather(hm_game *g);
void hm_game_set_lod_preset(hm_game *g, int preset_0_to_6);
void hm_game_adjust_lod(hm_game *g, float delta_scale);
const char *hm_game_lod_name(const hm_game *g);
const char *hm_game_rider_name(hm_rider_kind k);
const char *hm_game_weather_name(hm_weather_kind w);

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h);

#endif /* HM_GAME_H */
