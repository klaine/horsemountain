#ifndef HM_DUNGEON_H
#define HM_DUNGEON_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_combat.h"
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Procedural Seeded & Daily Mountain Dungeons, Church Crypt, Underground Deeps & Ice Escape Tunnel
 * Ports: `game/slopeDungeon.ts`, `game/slopeDeeps.ts`, `game/slopeProps.ts`.
 */

typedef enum {
    HM_CAVE_NONE       = 0,
    HM_CAVE_INSIDE     = 1,
    HM_CAVE_ICE_ESCAPE = 2,
    HM_CAVE_DEEPS      = 3  /* Subterranean cavern linking two pistes' caves (`slopeDeeps.ts`) */
} hm_cave_mode;

#define HM_DUNGEON_MAX_ROOMS   8
#define HM_DUNGEON_MAX_TORCHES 24
#define HM_DUNGEON_MAX_GUARDS  8

typedef enum {
    HM_ROOM_CAMP    = 0,
    HM_ROOM_PUZZLE  = 1,
    HM_ROOM_FLOODED = 2,
    HM_ROOM_CHASM   = 3,
    HM_ROOM_SHAFT   = 4,
    HM_ROOM_ALCOVE  = 5,
    HM_ROOM_TOMB    = 6
} hm_room_tag;

typedef struct {
    bool  alive;
    int   foe_kind; /* 0 = Orc, 5 = Draugr */
    float x, y, z, yaw;
    float hp, max_hp;
    float hit_flash;
    float attack_cd;
    float windup;   /* 0..1 attack telegraph progress (`Horde.windups` red ring!) */
} hm_dguard;

typedef struct {
    float x0, z0, x1, z1;
    float floor_y, ceil_y;
    hm_room_tag tag;
    bool has_dart_trap;
} hm_droom;

typedef struct {
    /* World-space cave mouth & camp clearing beside each piste (`slopeDungeon.ts`) */
    hm_vec3 mouth_pos[16];
    hm_vec3 camp_pos[16];
    float   mouth_yaw[16];
    int     mouth_count;

    /* Active procedural dungeon state */
    hm_cave_mode mode;
    int   from_run;
    bool  is_crypt;
    bool  daily_mode;
    uint32_t seed;
    char  seed_label[48];
    bool  mesh_dirty;       /* signals Metal host to rebuild `dungeonVB` for the new procedural layout */

    float px, py, pz, pyaw;
    float move_speed;
    float dodge_left, dodge_safe, dodge_cool;
    float dodge_dx, dodge_dz;
    bool  has_walk_to;
    float walk_to_x, walk_to_z;
    float attack_face_timer;
    float attack_swing_cd;
    float iso_yaw;          /* exact 45-deg isometric camera yaw (`isoYaw()` in `slope.ts`) */
    hm_droom rooms[HM_DUNGEON_MAX_ROOMS];
    int   room_count;
    hm_vec3 torches[HM_DUNGEON_MAX_TORCHES];
    int   torch_count;

    /* Procedural plot elements (`plotDungeon` in `slopeDungeon.ts`) */
    int   braziers_lit;
    float brazier_z[3];
    bool  has_key;
    bool  door_unlocked;
    float key_x, key_z;
    float locked_door_z;
    bool  captive_present;
    bool  captive_freed;
    float captive_x, captive_z;
    float hermit_x, hermit_z;
    float dart_cd;

    /* Guards & Barrow-King Boss */
    hm_dguard guards[HM_DUNGEON_MAX_GUARDS];
    int   guard_count;
    bool  boss_alive;
    float boss_x, boss_y, boss_z, boss_yaw;
    float boss_hp, boss_max_hp;
    float boss_hit_flash;
    float boss_attack_cd;
    float boss_windup;
    bool  chest_opened;
    float chest_x, chest_y, chest_z;

    /* High-speed banked Ice Escape Tunnel & Underground Deeps */
    float ice_along;
    float ice_lat;
    float ice_bank;
    float ice_speed;
    float collapse_behind;
    float shake;

    char  prompt[160];
} hm_dungeon;

void hm_dungeon_init(hm_dungeon *d, const hm_slice *slice);

/* Enter a procedurally generated dungeon (regular cave, daily seed, Church Crypt, or Underground Deeps). */
void hm_dungeon_enter(hm_dungeon *d, int run_idx, hm_score_sys *sc, bool daily, bool is_crypt, bool is_deeps);

void hm_dungeon_exit_to_slope(hm_dungeon *d, const hm_slice *slice,
                              float *out_x, float *out_y, float *out_z,
                              float *out_heading, float *out_speed, float *out_vy, bool *out_airborne);

bool hm_dungeon_near_mouth(const hm_dungeon *d, int run_idx, hm_vec3 pos);
bool hm_dungeon_in_camp(const hm_dungeon *d, int run_idx, hm_vec3 pos, float extra_r);

/* Step underground dungeon, deeps, or ice escape tunnel (isometric screen-relative controls + dodge + mouse aim/walk). */
bool hm_dungeon_step(hm_dungeon *d,
                     hm_score_sys *sc,
                     hm_combat *cb,
                     bool left, bool right, bool fwd, bool back,
                     bool walk_slow, bool dodge, bool interact, bool attack,
                     bool has_aim_pt, float aim_x, float aim_z, bool walk_to_aim,
                     float dt,
                     bool *out_boom_snd,
                     bool *out_loot_snd,
                     bool *out_captive_freed,
                     bool *out_deeps_switch_run);

#endif /* HM_DUNGEON_H */
