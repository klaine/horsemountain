#ifndef HM_GAME_H
#define HM_GAME_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_anim.h"
#include "hm_cdlod.h"
#include "hm_combat.h"
#include "hm_dungeon.h"
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_slice.h"
#include "hm_spectacle.h"
#include "hm_village.h"
#include "hm_world.h"

typedef enum {
    HM_CAM_BEHIND = 0,
    HM_CAM_HIGH   = 1,
    HM_CAM_FREE   = 2
} hm_cam_mode;

typedef enum {
    HM_RIDER_MOUNTED = 0, /* Horse & Rider */
    HM_RIDER_SKIER   = 1, /* Alpine Skier */
    HM_RIDER_HORSE   = 2  /* Solo Horse on quad skis */
} hm_rider_kind;

typedef enum {
    HM_WX_CLEAR    = 0,
    HM_WX_SNOW     = 1,
    HM_WX_WHITEOUT = 2,
    HM_WX_NIGHT    = 3,
    HM_WX_COUNT    = 4
} hm_weather_kind;

typedef struct {
    bool left, right, forward, brake, jump;
    bool fire, interact, grab, barrel_roll;
    bool free_up, free_down;
    float steer_axis;
    float mouse_steer_x;
    float mouse_steer_y;
    float mouse_dx, mouse_dy;
    bool mouse_look;
} hm_input;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float heading;
    float ski_yaw;
    float speed;
    float ask_x;
    float steer_rate;
    float lean_angle;
    float tuck_amt;
    float absorb;
    float skid;
    float brake_amt;
    float brake_side;
    hm_vec3 ground_n;
    float down_s;
    float left_off;
    float start_y;
    bool  airborne;
    bool  from_kicker;
    float air_time;
    float land_impulse;
    bool  riding_switch;  /* 180 deg backwards switch skiing! */
    bool  on_foot;
    bool  fallen;
    float fall_timer;
    float fall_roll;
    float grace_timer;
    char  fall_reason[64];
} hm_skier;

typedef struct {
    bool gate_chime, trick_chime, shot, boom, hit, loot;
} hm_sfx_events;

typedef struct {
    hm_slice         slice;
    hm_cdlod         cdlod;
    hm_world         world;
    hm_score_sys     score;
    hm_combat        combat;
    hm_dungeon       dungeon;
    hm_village_sys   village;
    hm_anim_state    anim;
    hm_spectacle_sys spectacle;

    int active_run;
    hm_skier skier;
    hm_rider_kind rider_kind;
    hm_weather_kind weather;
    bool king_due;

    /* Modes & Options */
    bool demo_mode;       /* Autonomous Demo / Watch Pilot */
    bool daily_dungeon;   /* Daily UTC-seeded dungeons */
    bool tricks_by_hand;  /* Pure manual aerial tricks vs assisted takeoff tricks */
    bool slow_mo_jumps;   /* Cinematic slow-motion kicker airs */
    bool bloom_on;        /* HDR Selective Bloom + AgX post-FX */
    float time_scale;     /* smoothed time dilation (0.45 in slow-mo, 1.0 normal) */

    /* Camera */
    hm_cam_mode cam_mode;
    hm_vec3 cam_pos;
    hm_vec3 cam_target;
    hm_vec3 cam_ahead;
    hm_vec3 cam_follow;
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
    float   night_amt;
    float   whiteout_amt;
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
void hm_game_enter_deeps(hm_game *g);
void hm_game_trigger_raid(hm_game *g);
void hm_game_summon_king(hm_game *g);
void hm_game_toggle_orcs(hm_game *g);
void hm_game_toggle_demo(hm_game *g);
void hm_game_ground_180(hm_game *g);
void hm_game_cycle_rider(hm_game *g);
void hm_game_cycle_weather(hm_game *g);
void hm_game_set_lod_preset(hm_game *g, int preset_0_to_6);
void hm_game_adjust_lod(hm_game *g, float delta_scale);
const char *hm_game_lod_name(const hm_game *g);
const char *hm_game_rider_name(hm_rider_kind k);
const char *hm_game_weather_name(hm_weather_kind w);

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h);

#endif /* HM_GAME_H */
