#ifndef HM_COMBAT_H
#define HM_COMBAT_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Orc Hunt, Foes, Weapons Arsenal, Bosses & Loot Pack in pure C11.
 * Shared across macOS and iOS.
 */

#define HM_MAX_FOES   96
#define HM_MAX_PROJS 192
#define HM_MAX_LOOT   48

typedef enum {
    HM_FOE_ORC = 0,
    HM_FOE_GOBLIN_SLED = 1,
    HM_FOE_WOLF = 2,
    HM_FOE_YETI = 3,
    HM_FOE_FROST_KING = 4
} hm_foe_kind;

typedef enum {
    HM_WEAP_TOMMY = 0,
    HM_WEAP_BOLT = 1,
    HM_WEAP_FLAME = 2,
    HM_WEAP_ROCKET = 3,
    HM_WEAP_SWORD = 4,
    HM_WEAP_COUNT = 5
} hm_weapon_kind;

typedef struct {
    bool alive;
    hm_foe_kind kind;
    float x, y, z;
    float vx, vy, vz;
    float heading;
    float hp, max_hp;
    float scale;
    float hit_flash;
    float anim_phase;
    float attack_cd;
    bool  launched; /* Yeti / boss sent flying when defeated */
} hm_foe;

typedef struct {
    bool active;
    bool from_foe;
    hm_weapon_kind kind;
    float x, y, z;
    float vx, vy, vz;
    float life;
    float radius;
    float damage;
} hm_proj;

typedef struct {
    bool active;
    int  rarity; /* 0=common, 1=uncommon, 2=rare, 3=ancient */
    int  slot;   /* 0=skis, 1=boots, 2=weapon, 3=cloak */
    float x, y, z;
    float vy;
    float age;
    char name[64];
} hm_loot_drop;

/* GPU instance structs matching `terrain.metal` */
typedef struct {
    float x, y, z;
    float scale;
    float heading;
    float r, g, b;
    float hp_frac;
    float hit_flash;
    float locked;
    float kind_f;
} hm_gpu_foe;

typedef struct {
    float x, y, z;
    float size;
    float r, g, b;
    float emissive;
} hm_gpu_orb;

typedef struct {
    bool enabled;
    hm_weapon_kind weapon;
    float fire_cd;
    int   locked_idx;
    float player_hp;
    float player_max_hp;
    float hurt_flash;

    /* Equipped gear bonuses from loot & smithy upgrades */
    float speed_mult;
    float damage_mult;
    float jump_mult;
    int   smith_level;
    int   items_found;
    char  last_loot[64];

    hm_foe foes[HM_MAX_FOES];
    hm_proj projs[HM_MAX_PROJS];
    hm_loot_drop loot[HM_MAX_LOOT];

    /* Per-frame GPU upload arrays */
    hm_gpu_foe gpu_foes[HM_MAX_FOES];
    int gpu_foe_count;
    hm_gpu_orb gpu_orbs[HM_MAX_PROJS + HM_MAX_LOOT];
    int gpu_orb_count;

    uint32_t rng;
} hm_combat;

void hm_combat_init(hm_combat *c);
void hm_combat_populate_run(hm_combat *c, const hm_slice *slice, int run_idx, bool spawn_king);
void hm_combat_spawn_boss(hm_combat *c, const hm_slice *slice, hm_vec3 ahead_pos, hm_foe_kind kind);
void hm_combat_cycle_target(hm_combat *c, hm_vec3 player_pos);
void hm_combat_cycle_weapon(hm_combat *c);
const char *hm_weapon_name(hm_weapon_kind w);

void hm_combat_step(hm_combat *c,
                    const hm_slice *slice,
                    hm_score_sys *sc,
                    hm_vec3 player_pos,
                    float player_heading,
                    float player_speed,
                    bool fire_held,
                    float dt,
                    bool *out_shot_snd,
                    bool *out_boom_snd,
                    bool *out_hit_snd,
                    bool *out_loot_snd);

#endif /* HM_COMBAT_H */
