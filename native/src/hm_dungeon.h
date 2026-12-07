#ifndef HM_DUNGEON_H
#define HM_DUNGEON_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_combat.h"
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Mid-Run Mountain Caves, Underground Dungeons & Ice Escape Tunnel in pure C11.
 * Shared across macOS and iOS.
 */

typedef enum {
    HM_CAVE_NONE = 0,
    HM_CAVE_INSIDE = 1,
    HM_CAVE_ICE_ESCAPE = 2
} hm_cave_mode;

#define HM_DUNGEON_MAX_ROOMS   6
#define HM_DUNGEON_MAX_TORCHES 16
#define HM_DUNGEON_MAX_GUARDS  4

typedef struct {
    bool  alive;
    float x, y, z, yaw;
    float hp, max_hp;
    float hit_flash;
    float attack_cd;
} hm_dguard;

typedef struct {
    float x0, z0, x1, z1;
    float floor_y, ceil_y;
} hm_droom;

typedef struct {
    /* World-space cave mouth beside each piste */
    hm_vec3 mouth_pos[16];
    float   mouth_yaw[16];
    int     mouth_count;

    /* Active underground dungeon state */
    hm_cave_mode mode;
    int   from_run;
    float px, py, pz, pyaw; /* player coords inside dungeon */
    hm_droom rooms[HM_DUNGEON_MAX_ROOMS];
    int   room_count;
    hm_vec3 torches[HM_DUNGEON_MAX_TORCHES];
    int   torch_count;

    /* Dungeon puzzles, crypt guards, Barrow-King boss & treasure chest */
    int   braziers_lit;    /* 0..3 braziers along the hall */
    hm_dguard guards[HM_DUNGEON_MAX_GUARDS];
    int   guard_count;
    bool  boss_alive;
    float boss_x, boss_y, boss_z, boss_yaw;
    float boss_hp, boss_max_hp;
    float boss_hit_flash;
    float boss_attack_cd;
    bool  chest_opened;
    float chest_x, chest_y, chest_z;

    /* High-speed Ice Escape Tunnel after chest collapse */
    float ice_along;       /* 0..160 m along ice chute */
    float ice_lat;         /* -4..+4 m across banked ice chute */
    float ice_speed;
    float collapse_behind; /* chasing cave-in! */
    float shake;

    char  prompt[128];
} hm_dungeon;

void hm_dungeon_init(hm_dungeon *d, const hm_slice *slice);
void hm_dungeon_enter(hm_dungeon *d, int run_idx, hm_score_sys *sc);
void hm_dungeon_exit_to_slope(hm_dungeon *d, const hm_slice *slice,
                              float *out_x, float *out_y, float *out_z,
                              float *out_heading, float *out_speed, float *out_vy, bool *out_airborne);

bool hm_dungeon_near_mouth(const hm_dungeon *d, int run_idx, hm_vec3 pos);

/* Step underground dungeon or ice escape tunnel; returns true when player bursts out back onto the mountain! */
bool hm_dungeon_step(hm_dungeon *d,
                     hm_score_sys *sc,
                     hm_combat *cb,
                     bool left, bool right, bool fwd, bool back, bool interact, bool attack,
                     float dt,
                     bool *out_boom_snd,
                     bool *out_loot_snd);

#endif /* HM_DUNGEON_H */
