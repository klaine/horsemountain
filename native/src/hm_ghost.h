#ifndef HM_GHOST_H
#define HM_GHOST_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"
#include "hm_slice.h"
#include "hm_world.h"

/*
 * Tricks, Slalom Gates, Flow Multiplier, Medals, Best-Run Ghost & Persistent Progress
 * Pure C11 — shared across macOS and iOS.
 */

#define HM_GHOST_MAX_SAMPLES 2400   /* ~4 minutes at 10 Hz */
#define HM_MAX_RUNS_SAVED      16

typedef struct {
    float t;
    float x, y, z;
    float heading;
} hm_ghost_sample;

typedef struct {
    float best_time;
    int   best_score;
    int   best_medal;  /* 0=none, 1=bronze, 2=silver, 3=gold */
    int   sample_count;
    hm_ghost_sample samples[HM_GHOST_MAX_SAMPLES];
} hm_ghost_run;

typedef struct {
    /* Current run score, flow & timers */
    int   score;
    float flow;          /* 1.0 .. 8.0 multiplier */
    float flow_timer;    /* decays if no gates/tricks/foes/near-misses */
    int   gate_streak;
    int   gates_hit;
    int   gates_total;
    float run_time;
    bool  run_finished;
    int   last_medal;

    /* Aerial trick state (spins, flips, corks, barrel rolls & 4 grabs!) */
    float spin_rad;      /* accumulated Y spin in current jump */
    float flip_rad;      /* accumulated X flip in current jump */
    float roll_rad;      /* accumulated Z barrel roll in current jump */
    float auto_spin_rate;/* initial spin rate from kicker takeoff */
    float auto_flip_rate;/* initial flip rate from kicker takeoff */
    float auto_roll_rate;/* initial barrel roll rate */
    bool  grab_held;
    int   grab_kind;     /* 0=none, 1=Mute, 2=Tail, 3=Spread Eagle, 4=Layout */
    int   tricks_landed; /* count of tricks landed on current run */
    float trick_meter;   /* 0..1 charges up special weapons / boosts */
    char  banner_title[64];
    char  banner_sub[128];
    float banner_timer;

    /* Near-miss cooldown */
    float near_miss_cd;
    int   gates_missed;

    /* Ghost recording & playback */
    hm_ghost_sample rec_buf[HM_GHOST_MAX_SAMPLES];
    int   rec_count;
    float rec_accum;
    hm_ghost_run best_runs[HM_MAX_RUNS_SAVED];

    /* Live ghost interpolated pose */
    bool  ghost_active;
    float ghost_x, ghost_y, ghost_z, ghost_heading;

    /* Season & progression stats (saved to disk) */
    int   gold;
    int   shards;          /* Crown Shards (3 open the Crypt / Frost King) */
    int   dungeons_cleared;
    int   foes_slain;
    bool  season_won;
} hm_score_sys;

void hm_score_init(hm_score_sys *sc);
void hm_score_load_save(hm_score_sys *sc);
void hm_score_write_save(const hm_score_sys *sc);

void hm_score_begin_run(hm_score_sys *sc, hm_world *world, int run_idx);
void hm_score_reset_flow(hm_score_sys *sc);
void hm_score_banner(hm_score_sys *sc, const char *title, const char *sub, float duration);
void hm_score_add_points(hm_score_sys *sc, int base_pts, float flow_boost, const char *label);

/* Compute medal target times (gold, silver, bronze) matching `MEDAL` in `game/slope.ts`. */
void hm_score_medal_times(const hm_run *r, float *gold_s, float *silver_s, float *bronze_s);

/* Per-frame update: checks active-run slalom gates, near-miss trees, aerial tricks, ghost playback & finish. */
void hm_score_step(hm_score_sys *sc,
                   const hm_slice *slice,
                   hm_world *world,
                   int active_run,
                   hm_vec3 skier_pos,
                   float skier_heading,
                   float skier_speed,
                   float prev_down_s,
                   float skier_down_s,
                   float skier_left_off,
                   bool airborne,
                   bool landed_this_frame,
                   bool steer_l, bool steer_r, bool fwd, bool brake, bool grab,
                   bool barrel_roll,
                   float dt,
                   bool *out_gate_chime,
                   bool *out_trick_chime,
                   bool *out_bad_landing,
                   bool *out_toggle_switch);

#endif /* HM_GHOST_H */
