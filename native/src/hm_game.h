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
#include "hm_peers.h"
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
    bool left, right, forward, stand_tall, brake, jump;
    bool fire, interact, grab, barrel_roll;
    bool free_up, free_down;
    float steer_axis;
    float mouse_steer_x;
    float mouse_steer_y;
    float mouse_dx, mouse_dy;
    bool mouse_look;
} hm_input;

typedef enum {
    HM_AIR_HOP    = 0,
    HM_AIR_AIR    = 1,
    HM_AIR_FLIGHT = 2,
    HM_AIR_FLIP   = 3,
    HM_AIR_ROLL   = 4
} hm_air_kind;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float heading;
    float ski_yaw;
    float speed;
    float ask_x;          /* -1 left .. +1 right (exact `ask.x` in `slope.ts`) */
    float ask_y;          /* -1 tall .. +1 tuck  (exact `ask.y` in `slope.ts`) */
    float held_turn;      /* how long left/right key held (ramps carve -> skid) */
    float steer_rate;
    float lean_angle;
    float tuck_amt;
    float tall_amt;       /* 0..1 standing tall (drag 0.012, backflip takeoff!) */
    float absorb;
    float sink;
    float skid;
    float brake_amt;
    float brake_side;
    float deep;           /* 0..1 off-piste deep powder (`DEEP` in `slope.ts`) */
    float stones;         /* 0..1 rocky ground (`STONES` in `slope.ts`) */
    float over_stones;
    float sunk;           /* visual ski sink into powder (m) */
    bool  skating;
    float skate;
    float stride;
    float out_bump;       /* kicker bump height last frame */
    float knoll_after;    /* cooldown timer for natural knoll airtime */
    float settle_spin;
    float settle_flip;
    float settle_left;

    /* Ground 180 (`G180` in `slope.ts`: pop / nose butter / smooth / tail butter) */
    bool  g180_active;
    int   g180_kind;
    int   g180_next;
    float g180_t;
    float g180_dir;
    float g180_rot;
    float g180_lift;

    /* Exact `Air` trick state from `slope.ts` (`takeOff` / `stepAir` / `timeToSnow`) */
    hm_air_kind air_kind;
    float air_T;
    float air_spin_to;
    float air_flip_to;
    float air_roll_to;
    float air_roll_at;
    float air_roll_for;
    float air_cork;
    float air_spin_dir;
    bool  air_holding;
    bool  air_flip_hold;
    bool  air_done;
    float air_done_t;
    float air_rate_spin;
    float air_rate_flip;
    float air_nose;
    float air_open;
    bool  air_plain;
    float air_from_x, air_from_z;

    hm_vec3 ground_n;
    float down_s;
    float left_off;
    float start_y;
    bool  airborne;
    bool  from_kicker;
    float air_time;
    float land_impulse;
    bool  riding_switch;
    bool  on_foot;
    bool  fallen;
    float fall_timer;
    float fall_roll;
    float grace_timer;
    char  fall_reason[64];

    /* Ground 180 butter/pop pitch & crouch + continuous rendered trick/settle angles */
    float g180_pitch;
    float g180_sink;
    float vis_spin;
    float vis_flip;
    float vis_roll;
    float vis_pitch;
} hm_skier;

typedef struct {
    bool gate_chime, trick_chime, shot, boom, hit, loot;
} hm_sfx_events;

typedef enum {
    HM_RET_NONE            = 0,
    HM_RET_ICE_JUMP        = 1, /* 60m Crystalline Ice Ski-Jump Tower & Mäkihyppy In-Run (`slopeIce.ts`) */
    HM_RET_WHIRLWIND_CHUTE = 2, /* Rising 90m Hurricane Snow Tornado + Steerable Parachute (`slopeStorm.ts` + `slopeArm.ts`) */
    HM_RET_INVERT_FOLD     = 3, /* Live GPU Earth-Inverting World Fold (`slopeInvert.ts`) */
    HM_RET_ROCKET_CART     = 4, /* Drivable Uphill Red Rocket Sled (`slopeCart.ts`) */
    HM_RET_UFO_ABDUCT      = 5, /* Metallic UFO Tractor-Beam Summit Abduction (`slopeSaucer.ts`) */
    HM_RET_SNOWMAN_DRIVE   = 6, /* Giant 20m Snowman Golf Drive + Parachute (`slopeSnowman.ts`) */
    HM_RET_BIPLANE_SNAG    = 7  /* Vintage Alpine Biplane Sky-Hook Tow Ride (`slopePlane.ts`) */
} hm_return_mode;

typedef struct {
    hm_return_mode mode;
    int   next_cycle;      /* cycles 1 -> 2 -> 3 when triggered with mode=0 */
    int   phase;           /* mode-specific sub-phase (0=rise/spin/invert, 1=inrun/chute/ski, 2=flight/unfold) */
    float timer;

    /* Ice Ski-Jump Tower (`slopeIce.ts`) */
    bool  ice_visible;
    float ice_x, ice_y, ice_z;
    float ice_yaw;
    float ice_rise;        /* 0..1 emergence from underground */
    float ice_track_s;     /* 0..81 m along curved in-run track */
    float ice_speed;

    /* Whirlwind Tornado + Parachute (`slopeStorm.ts` + `slopeArm.ts`) */
    bool  tornado_active;
    float tornado_x, tornado_y, tornado_z;
    float tornado_strength;
    bool  chute_open;
    float chute_sway;

    /* Drivable Rocket Sled (`slopeCart.ts`) & Vehicle/Hero Props (UFO / Snowman / Biplane) */
    bool  cart_active;
    float cart_thrust;
    bool  ride_prop_active;
    int   ride_prop_kind;  /* specVBs index: 0=Biplane, 1=UFO, 3=Snowman */
    float ride_prop_x, ride_prop_y, ride_prop_z;
    float ride_prop_scale, ride_prop_yaw, ride_prop_pitch;
    hm_vec3 ret_start;
    hm_vec3 ret_goal;

    /* Live GPU World-Inversion Fold (`slopeInvert.ts`) */
    bool  fold_active;
    float fold_from_k, fold_from_c;
    float fold_to_k,   fold_to_c;
    float fold_cx, fold_cz;
    float fold_front;
    float fold_width;
    float fold_glow;
    float fold_tinge;
    float fold_pivot_y;
} hm_return_sys;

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
    hm_peers         peers;
    hm_return_sys    ret;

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
void hm_game_trigger_return(hm_game *g, int mode_0_cycle_1_ice_2_storm_3_invert);
float hm_game_surface_height(const hm_game *g, float x, float z);
void hm_game_cycle_rider(hm_game *g);
void hm_game_cycle_weather(hm_game *g);
void hm_game_set_lod_preset(hm_game *g, int preset_0_to_6);
void hm_game_adjust_lod(hm_game *g, float delta_scale);
const char *hm_game_lod_name(const hm_game *g);
const char *hm_game_rider_name(hm_rider_kind k);
const char *hm_game_weather_name(hm_weather_kind w);

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h);

#endif /* HM_GAME_H */
