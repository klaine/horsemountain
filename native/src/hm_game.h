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
    HM_CAM_BESIDE = 1, /* Side tracking camera looking ahead (`view === 'beside'` in `slope.ts`) */
    HM_CAM_ISO    = 2, /* Overhead isometric skiing (`view === 'iso'` in `slope.ts`) */
    HM_CAM_CINEMA = 3, /* Dynamic cinematic shots + side-of-kicker jump cam (`view === 'cinema'`) */
    HM_CAM_FREE   = 4,
    HM_CAM_COUNT  = 5
} hm_cam_mode;

typedef enum {
    HM_AA_MSAA4 = 0,
    HM_AA_MSAA2 = 1,
    HM_AA_FXAA  = 2,
    HM_AA_TAA   = 3,
    HM_AA_OFF   = 4,
    HM_AA_COUNT = 5
} hm_aa_mode;

typedef enum {
    HM_TONE_ACES    = 0, /* three's `ACESFilmicToneMapping` */
    HM_TONE_AGX     = 1, /* Filmic AgX Punchy */
    HM_TONE_NEUTRAL = 2, /* Neutral linear-shoulder */
    HM_TONE_PHOTO   = 3, /* the browser's own (`photoTone` in `game/slopeSky.ts`): the default */
    HM_TONE_COUNT   = 4
} hm_tonemap_mode;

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
    HM_WX_EVENING  = 4, /* a clear day with the sun low (`WEATHER.evening`) */
    HM_WX_COUNT    = 5
} hm_weather_kind;

typedef struct {
    bool left, right, forward, stand_tall, brake, jump;
    bool fire, interact, grab, barrel_roll;
    bool dodge;            /* [C] on-foot / dungeon dodge roll (`DODGE` in `slope.ts`) */
    bool skate_hold;       /* [Z] hold skate boost (exact browser key!) */
    bool free_up, free_down;
    float steer_axis;      /* gamepad left stick X (-1 left .. +1 right) */
    float steer_y_axis;    /* gamepad left stick Y (-1 tall .. +1 tuck) */
    float mouse_steer_x;   /* browser `aim.x` (-1..1, wide reach + 5% deadzone) */
    float mouse_steer_y;   /* browser `aim.y` (-1..1, +1 up=tuck, -1 down=tall) */
    float mouse_ndc_x;     /* -1..1 viewport NDC for isometric floor raycast & iso ski steer */
    float mouse_ndc_y;
    bool  mouse_in_window; /* true while pointer is inside canvas */
    bool  mouse_aim_active;/* browser `aim.on`: pointer captured inside guide box */
    bool  mouse_left_down; /* left button held (brake unarmed / attack armed / walk unarmed on foot) */
    bool  mouse_right_down;/* right button held (walk to cursor on foot) */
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

/* Exact `DemoTrick` / `rideTrick` auto-planned kicker trick (`game/slope.ts` L5879-6157) */
typedef struct {
    bool        active;
    bool        in_air;
    int         kicker_idx;
    hm_air_kind kind;
    int         halves;    /* target 180-degree spin halves (0..10) */
    int         flips;     /* 0, 1, 2 (backflip / double backflip / double cork / roll turns) */
    bool        cork;
    int         style;     /* 0=none, 1=mute, 2=tail, 3=spread, 4=layout, 5=daffy, 6=truck driver */
    float       side;      /* -1 or +1 */
    bool        front;     /* the flip made forwards */
} hm_planned_trick;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float heading;
    float facing;         /* body facing world yaw (`ride.facing` + `chestTo` in `slope.ts`) */
    float ski_yaw;        /* root world yaw rendered by shader (matches `facing`) */
    float ski_rel;        /* skis yaw relative to body facing (rad, left +) */
    float speed;
    float ask_x;          /* -1 left .. +1 right (exact `ask.x` in `slope.ts`) */
    float ask_y;          /* -1 tall .. +1 tuck  (exact `ask.y` in `slope.ts`) */
    float held_turn;      /* how long left/right key held (ramps carve -> skid) */
    float steer_rate;
    float lean_angle;     /* browser `ride.lean` (-1.5..+1.5 normalized carve lean) */
    float lean_side;      /* previous carve side for turn-initiation pole flick / horse nod */
    float flick_l;        /* left pole flick timer (0..0.3s) */
    float flick_r;        /* right pole flick timer (0..0.3s) */
    float flex;           /* terrain undulation knee flex + chatter + stone jar (-1..+1) */
    float back_blend;     /* 0..1 switch look-back blend (`ride.back`, ease 3) */
    float shove_timer;    /* run-start pole push-off (`SHOVE = { 1.6, 3.5 }`) */
    float powder;         /* 0..1 powder planing (`powderNow()`) */
    float foot_turn;      /* smoothed on-foot turn rate (-1..1) */
    float dodge_left;     /* outdoor on-foot dodge burst timer (`DODGE`) */
    float dodge_cool;
    float dodge_dx, dodge_dz;
    float tuck_amt;
    float tall_amt;       /* 0..1 standing tall (drag 0.012, backflip takeoff!) */
    float sinking;      /* how fast `absorb` goes: a spring's */
    float wind;         /* wound up on a ramp for the spin asked for (-1..1, to the left positive) */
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
    float pop;            /* 0..1 kicker lip spring pop (`bumpShare` in `slope.ts`) */
    float knoll_after;    /* cooldown timer for natural knoll airtime */
    float settle_spin;
    float settle_flip;
    float settle_left;
    float settle_long;
    float save_left;      /* a landing not quite right being saved (`LANDED` & `ride.save` in `slope.ts`): time left of it */
    float save_long;
    float save_big;       /* how much is wrong, 0..1 */
    float save_side;
    float save_sat;
    float save_pose;      /* how far flung out just now, 0..1 */
    float load;           /* how the turn weighs on it, -1..1 */
    float slip;           /* how far its edges are giving, 0..1 (`GRIP`) */
    float coil;           /* how tucked it has just been, to spring up out of (`SPRING`) */
    int   checking_kicker;/* kicker index currently speed-checked (-1 = none) */
    int   told_kicker;    /* kicker index for which speed-check banner was shown */
    int   trick_picks;    /* deterministic per-kicker RNG counter */
    hm_planned_trick plan;/* active auto-planned kicker trick when `!tricks_by_hand` */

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
    float air_pop0;
    bool  air_plain;
    bool  air_hand;        /* true when made manually (`byHand()` -> 1.5x points) */
    bool  air_from_switch; /* true if skier took off riding switch */
    bool  air_front;       /* its flip made forwards */
    float air_front_at;    /* when it was thrown */
    float air_flown;       /* how far it still lies out in the flight it was thrown from */
    float air_style[6];    /* smoothed style blends: mute, tail, spread, layout, daffy, truck driver */
    float air_held[6];     /* accumulated seconds each style was held > 0.6 */
    float air_left;        /* live remaining time to snow (`timeToSnow`) */
    float air_from_x, air_from_z;
    char  air_trick_name[64];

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
    float g180_press;     /* +1 nose butter, -1 tail butter */
    float g180_shift_x;   /* world pivot shift keeping pressed ski tips/tails on snow */
    float g180_shift_z;
    float air_set;        /* tall amount at lip takeoff (`a.set`) */
    float air_roll_tuck;  /* barrel-roll mid-air knee tuck (`rollTuck`) */
    float vis_spin;
    float vis_flip;
    float vis_roll;
    float vis_pitch;
    float vis_cork;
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
    bool tricks_by_hand;  /* Pure manual aerial tricks vs browser auto-planned kicker tricks */
    float trick_wildness; /* 0..1 Mild -> Wild trick pool bias (`wildInput` in `slope.ts`) */
    int  tree_help;       /* How much the skier steers clear of trees by itself, 0..5 (`treeHelp` in `slope.ts`) */
    float weave, weave_to, weave_wait, weave_meant;  /* That steering now, the way it is making for, and until the trees about are looked for again */
    hm_vec3 weave_trees[256]; int weave_count;
    hm_giving giving; /* Trees bent by going through them (`hm_give.h`) */
    float brushed_x, brushed_z, brushed_for; /* The tree last run into, slowed for once (`brushed`) */
    bool off_piste_on;    /* Allow off-piste roaming vs edge turnback between poles (`offPisteOn`) */
    bool slow_mo_jumps;   /* Cinematic slow-motion kicker airs (`SLOWMO`) */
    bool bloom_on;        /* HDR Selective Bloom + AgX post-FX */
    float time_scale;     /* smoothed time dilation (0.35 in slow-mo, 1.0 normal) */
    float phys_accum;     /* fixed 120 Hz physics accumulator (`STEP = 1/120` in `slope.ts`) */

    /* Camera (`placeView`, `placeIsoView`, `placeCinema`, `SLOWMO` in `game/slope.ts`) */
    hm_cam_mode cam_mode;
    hm_vec3 cam_pos;
    hm_vec3 cam_target;
    hm_vec3 cam_ahead;
    hm_vec3 cam_travel;
    hm_vec3 cam_follow;
    hm_vec3 cam_eye_off;
    hm_vec3 cam_look_off;
    hm_vec3 cam_iso_turn;
    bool    cam_placed;
    float   cam_y, cam_vy, cam_was_y, cam_lift; /* how high the eye takes the skier to be (`eyeHeight`, `slope.ts`), and its lift clear of the snow */
    /* On-foot isometric camera swing transition (`ISO.swing = 0.9`) */
    bool    cam_was_foot;
    hm_vec3 cam_swing_from;
    hm_vec3 cam_swing_tgt_from;
    float   cam_swing_t;
    /* Cinematic & Slow-Mo kicker jump camera (`rideShots`, `SLOWMO` in `slope.ts`) */
    bool    slow_active;
    hm_cam_mode slow_prev_cam;
    float   slow_after;       /* holds 0.45s AFTER landing (`SLOWMO.hold`) */
    int     cinema_shot_kind; /* `hm_shot_kind` in hm_game.c, the kinds of `game/slopeCinema.ts` */
    float   cinema_shot_t0;
    float   cinema_shot_t1;
    float   cinema_shot_side;
    float   cinema_shot_a;    /* what was made up for it: how it begins, and how it ends */
    float   cinema_shot_b;
    float   cinema_lost;      /* how long its skier has been lost to it */
    float   cam_roll;         /* the picture tipped to a side */
    int     cinema_lately[4]; /* the last few kinds, plus one: not come back to at once */
    hm_vec3 cinema_shot_eye;
    int     cinema_shot_seq;
    bool    cinema_air_shot_set;
    float   blade_jolt;       /* melee impact camera shake (`bladeJolt`) */
    /* Free-cam orbit angles when dragging mouse in Free view */
    float cam_yaw;
    float cam_pitch;
    float fovy_deg;

    /* Live GPU Terrain LOD, Graphics & Visual Settings */
    hm_aa_mode      aa_mode;
    hm_tonemap_mode tonemap_mode;
    float lod_scale;
    int   lod_preset;
    bool  micro_detail;
    bool  ultra_materials;
    bool  shadows_on;
    bool  weather_on;
    bool  minimap_on;
    bool  hud_on;          /* top-left HUD bar, Pack/Map pills & minimap visibility (toggleable in Settings or [F1]) */
    bool  steer_guide_on;  /* desktop mouse steering guide overlay (`guideOn` in `slope.ts`, off by default) */
    bool  mouse_steer;
    bool  show_debug_hud;
    bool  wireframe;
    bool  lod_heatmap;
    bool  paused;
    float time_sec;
    float cam_dist_mult;   /* scroll-wheel distance zoom (`distance` in `slope.ts`, default 1.0, range 0.5..3.0) */
    float blur_level;      /* browser `blurLevel` (0 = off .. 2.0, default 0.5): distance DoF + camera motion blur */
    bool  camp_stopping;   /* smooth automatic camp braking approaching a cave (`stepCamp`) */
    int   camp_left_run;   /* run index whose camp we just walked out of (-1 = none) */

    /* Derived frame matrices, TAA jitter, DoF/motion-blur reprojection, weather & telemetry */
    hm_mat4 view_proj;
    hm_mat4 inv_view_proj;
    hm_mat4 unjittered_vp;
    hm_mat4 inv_unjittered_vp;
    hm_mat4 prev_unjittered_vp;
    bool    prev_vp_valid;
    float   focus_dist;     /* browser `uFocus`: camera-to-rider distance in metres (>= 3.0) */
    float   blur_shutter;   /* browser `uShutter`: frame-rate-normalized shutter scale * blur_level */
    float   proj_near;
    float   proj_far;
    hm_mat4 shadow_vp;
    uint32_t frame_index;
    float   jitter_x, jitter_y;
    hm_vec3 sun_dir;
    uint32_t sun_serial;    /* counted up each time the sun is moved and the ridges' shadows are worked out anew, to be sent again */
    float   night_amt;
    float   whiteout_amt;
    float   snow_dust;      /* 0..1 dynamic powder dusting clinging to horse, rider & skis */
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
void hm_game_cycle_wildness(hm_game *g);
void hm_game_set_aa_mode(hm_game *g, hm_aa_mode mode);
void hm_game_set_tonemap_mode(hm_game *g, hm_tonemap_mode mode);
void hm_game_set_lod_preset(hm_game *g, int preset_0_to_6);
void hm_game_adjust_lod(hm_game *g, float delta_scale);
const char *hm_game_lod_name(const hm_game *g);
const char *hm_game_rider_name(hm_rider_kind k);
const char *hm_game_weather_name(hm_weather_kind w);
const char *hm_game_wildness_name(float w);
const char *hm_game_aa_name(hm_aa_mode m);
const char *hm_game_tonemap_name(hm_tonemap_mode m);
const char *hm_game_cam_name(hm_cam_mode m);

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h);

#endif /* HM_GAME_H */
