#ifndef HM_COMBAT_H
#define HM_COMBAT_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_slice.h"
#include "hm_spectacle.h"

/*
 * Full RPG Orc Hunt, 6 Foe Archetypes (incl. Draugr), d20 Attack/Guard Dice Rolls (`slopeDice.ts`),
 * Equippable Item Pack & Ward Rings (`slopeLoot.ts`), Trick-Meter Weapon Ladder (`slopeArms.ts`),
 * Multi-Phase Frost King Finale (Ice Spires + Wolf Packs) & Beaten-Yeti Launch Spectacles.
 */

#define HM_MAX_FOES       96
#define HM_MAX_PROJS     512
#define HM_MAX_LOOT       48
#define HM_MAX_BOLTS     160
#define HM_MAX_POOLS      36
#define HM_MAX_SPARKS    256
#define HM_MAX_CALLOUTS   24
#define HM_MAX_COMBAT_FX 1600
#define HM_MAX_GPU_ORBS (HM_MAX_PROJS + HM_MAX_LOOT + 768)
#define HM_PACK_MAX       24

typedef enum {
    HM_FOE_ORC = 0,
    HM_FOE_GOBLIN_SLED = 1,
    HM_FOE_WOLF = 2,
    HM_FOE_YETI = 3,
    HM_FOE_FROST_KING = 4,
    HM_FOE_DRAUGR = 5
} hm_foe_kind;

/* Exact 7-tier `LADDER` from `game/slopeArms.ts`:
 *   0=Sword (0) -> 1=Pistol (+10) -> 2=Shotgun (+15) -> 3=Flamethrower (+20)
 *   -> 4=Tommy gun (+25) -> 5=Lightning gun (+30) -> 6=Bazooka (+35). */
typedef enum {
    HM_WEAP_SWORD     = 0,
    HM_WEAP_PISTOL    = 1,
    HM_WEAP_SHOTGUN   = 2,
    HM_WEAP_FLAMER    = 3,
    HM_WEAP_TOMMY     = 4,
    HM_WEAP_LIGHTNING = 5,
    HM_WEAP_BAZOOKA   = 6,
    HM_WEAP_COUNT     = 7
} hm_weapon_kind;

typedef struct {
    bool  valid;
    int   rarity;       /* 0=Common, 1=Alpine, 2=Glacier, 3=Ancient */
    int   slot;         /* 0=Skis, 1=Boots, 2=Arms, 3=Cloak, 4=Ward Ring */
    float speed_bonus;
    float dmg_bonus;
    float jump_bonus;
    float ward_bonus;
    bool  is_map;       /* Forgotten Slope Treasure Map (`slopeTrail.ts`) */
    char  name[64];
} hm_item;

typedef struct {
    bool alive;
    bool dying;         /* true during ragdoll death tumble & corpse rest on snow */
    hm_foe_kind kind;
    float x, y, z;
    float vx, vy, vz;
    float heading;
    float hp, max_hp;
    int   guard_ac;     /* d20 target armor class (`FOES[k].guard`) */
    bool  bloody;       /* false for Draugr / Frost King */
    float scale;
    float hit_flash;
    float anim_phase;
    float attack_cd;
    float attack_anim;  /* 0..1 active weapon swing / lunge / staff cast animation */
    float spire_cd;     /* Frost King glacial spire timer */
    float dead_timer;   /* seconds since death (ragdoll collapse -> snow rest -> fade) */
    float fall_pitch;   /* ragdoll tumble pitch angle (rad) */
    float fall_vel;     /* angular velocity for tumble */
    bool  launched;
} hm_foe;

typedef struct {
    bool active;
    bool from_foe;
    hm_weapon_kind kind;
    float x, y, z;
    float vx, vy, vz;
    float life;
    float max_life;
    float radius;
    float damage;
} hm_proj;

typedef struct {
    bool active;
    hm_item item;
    float x, y, z;
    float vy;
    float age;
} hm_loot_drop;

/* 64-byte GPU-aligned articulated foe / NPC / peer instance (`foe_vertex`) */
typedef struct {
    float x, y, z;
    float scale;
    float heading;
    float r, g, b;
    float hp_frac;
    float hit_flash;
    float locked;
    float kind_f;
    float anim_phase;   /* walk / gallop / idle phase */
    float attack_anim;  /* 0..1 weapon swing / staff cast */
    float dead_t;       /* 0 = alive, >0 = ragdoll collapse & limp limbs */
    float fall_pitch;   /* pitch tumble angle (rad) */
} hm_gpu_foe;

/* Floating 3D-projected damage / crit / miss / roll callout above enemies (`slopeDice.ts`) */
typedef struct {
    bool  active;
    float x, y, z;
    float vy;
    float life;
    float max_life;
    int   style;        /* 0=normal hit, 1=crit gold, 2=miss/glance grey, 3=charged cleave crimson */
    char  text[32];
} hm_callout;

typedef struct {
    float x, y, z;
    float size;
    float r, g, b;
    float emissive;
} hm_gpu_orb;

typedef struct {
    bool  active;
    float x0, y0, z0;
    float x1, y1, z1;
    float life;
    float max_life;
} hm_bolt_seg;

typedef struct {
    bool  active;
    float x, y, z;
    float radius;
    float life;
} hm_fire_pool;

typedef struct {
    bool  active;
    float x, y, z;
    float vx, vy, vz;
    float life;
    float max_life;
    bool  electric;     /* true = high-voltage cyan-white electric spark; false = hot orange-gold ember/crit spark */
} hm_spark;

typedef struct {
    bool enabled;
    hm_weapon_kind weapon;
    int   highest_unlocked; /* tracks `armAfter(slain)` auto-unlocks on the 7-tier ladder */
    float fire_cd;

    /* Smooth targeting slew (`gunAim` in `slope.ts`) & per-weapon animation state (`alpine.ts`) */
    bool    free_aim;       /* false = Auto-Lock + d20 roll; true = Free Aim (`slopeDice.ts`) */
    float   recoil_penalty; /* cumulative shooting accuracy kick (`kick` / `SETTLE` in `slopeDice.ts`) */
    float   sword_charge;   /* 0..1 charged heavy cleave when holding fire with Sword */
    bool    fire_was_held;  /* edge detector for releasing a charged sword swing */
    hm_vec3 aim_dir;        /* smoothed world aim vector slewing toward locked foe or forward */
    float   aim_yaw_local;  /* local aim yaw relative to rider heading (for torso/arm/gun tracking) */
    float   aim_pitch;      /* local aim pitch (radians) */
    float   muzzle_flash;   /* >0 starburst flash timer at muzzle (`Gunfire.flashLeft`) */
    hm_vec3 muzzle_pos;     /* world-space muzzle tip for flash & tracers */
    float   swing_phase;    /* 0..1 sword slash progression (`Rider.slash` / `SLASH_MARKS`) */
    bool    swing_active;
    float   swing_side;     /* +1 = right flank slash, -1 = left flank slash (alternates!) */
    bool    swing_hit;      /* turns sword Sweep arc crimson blood-red after striking a foe */
    float   swing_flash;    /* >0 right after a sword swing */
    float   recoil_kick;    /* weapon-specific recoil kick (0.35..2.6 matching `LADDER.kick`) */

    int   locked_idx;
    float player_hp;
    float player_max_hp;
    float hurt_flash;
    float ward_shield;  /* damage reduction from Ward Ring */

    /* Equippable Inventory Pack (`slopeLoot.ts`) */
    hm_item pack[HM_PACK_MAX];
    int     pack_count;
    int     equipped[5]; /* indices into `pack` for Skis, Boots, Arms, Cloak, Ward (-1 = none) */
    bool    has_forgotten_map;

    /* Derived total bonuses */
    float speed_mult;
    float damage_mult;
    float jump_mult;
    int   smith_level;
    int   items_found;
    char  last_loot[64];
    char  last_roll[96]; /* Live d20 dice roll feedback (`slopeDice.ts`) */

    hm_foe foes[HM_MAX_FOES];
    hm_proj projs[HM_MAX_PROJS];
    hm_loot_drop loot[HM_MAX_LOOT];
    hm_bolt_seg bolts[HM_MAX_BOLTS];
    hm_fire_pool pools[HM_MAX_POOLS];
    hm_spark sparks[HM_MAX_SPARKS];
    hm_callout callouts[HM_MAX_CALLOUTS];

    hm_gpu_foe gpu_foes[HM_MAX_FOES];
    int gpu_foe_count;
    hm_gpu_orb gpu_orbs[HM_MAX_GPU_ORBS];
    int gpu_orb_count;
    /* Oriented 3D weapon FX: golden tracer streaks, forked lightning beams, sword sweep arcs,
       3D finned rockets, gold crit sparks & 3D glowing target-lock reticle! */
    hm_dyn_prop fx_props[HM_MAX_COMBAT_FX];
    int fx_prop_count;
    bool charged_swing;

    uint32_t rng;
} hm_combat;

void hm_combat_init(hm_combat *c);
void hm_combat_populate_run(hm_combat *c, const hm_slice *slice, int run_idx, bool spawn_king);
void hm_combat_spawn_boss(hm_combat *c, const hm_slice *slice, hm_vec3 ahead_pos, hm_foe_kind kind);
void hm_combat_spawn_raid(hm_combat *c, const hm_slice *slice, hm_vec3 square_pos);
void hm_combat_cycle_target(hm_combat *c, hm_vec3 player_pos);
void hm_combat_cycle_target_dir(hm_combat *c, hm_vec3 player_pos, int dir);
void hm_combat_toggle_aim_mode(hm_combat *c);
void hm_combat_cycle_weapon(hm_combat *c);
void hm_combat_recalc_gear(hm_combat *c);
bool hm_combat_equip_item(hm_combat *c, int pack_idx);
hm_item hm_combat_roll_item(hm_combat *c, bool is_boss);
bool hm_combat_add_item(hm_combat *c, hm_item it);
const char *hm_weapon_name(hm_weapon_kind w);
const char *hm_foe_name(hm_foe_kind k);
hm_weapon_kind hm_combat_arm_for_slain(int slain, int *out_kills_to_next);

void hm_combat_step(hm_combat *c,
                    const hm_slice *slice,
                    hm_score_sys *sc,
                    hm_spectacle_sys *spec,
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
