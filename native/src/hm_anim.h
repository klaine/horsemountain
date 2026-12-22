#ifndef HM_ANIM_H
#define HM_ANIM_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"
#include "hm_slice.h"

/*
 * Real-Time 32-Bone GPU Linear-Blend Skinning & Multi-Body Ragdoll Physics (C11, macOS + iOS).
 *   Bones  0..15: Human Hero (Skis, Pelvis, Torso, Head, L/R UpperArm & Forearm, L/R Thigh & Calf)
 *   Bones 16..31: Articulated Alpine Horse (Skis, Barrel, Neck, Head, Tail, 4 Upper/Lower Legs)
 */

#define HM_MAX_BONES 32

enum {
    HM_BONE_ROOT        = 0,
    HM_BONE_PELVIS      = 1,
    HM_BONE_TORSO       = 2,
    HM_BONE_HEAD        = 3,
    HM_BONE_UARM_L      = 4,
    HM_BONE_FARM_L      = 5,
    HM_BONE_UARM_R      = 6,
    HM_BONE_FARM_R      = 7,
    HM_BONE_THIGH_L     = 8,
    HM_BONE_CALF_L      = 9,
    HM_BONE_THIGH_R     = 10,
    HM_BONE_CALF_R      = 11,
    HM_BONE_SKI_L       = 12,
    HM_BONE_SKI_R       = 13,

    HM_BONE_H_SKIS      = 16,
    HM_BONE_H_BARREL    = 17,
    HM_BONE_H_NECK      = 18,
    HM_BONE_H_HEAD      = 19,
    HM_BONE_H_TAIL      = 20,
    HM_BONE_H_FORE_UL   = 21,
    HM_BONE_H_FORE_LL   = 22,
    HM_BONE_H_FORE_UR   = 23,
    HM_BONE_H_FORE_LR   = 24,
    HM_BONE_H_HIND_UL   = 25,
    HM_BONE_H_HIND_LL   = 26,
    HM_BONE_H_HIND_UR   = 27,
    HM_BONE_H_HIND_LR   = 28,
    HM_BONE_H_SKI_L     = 29,
    HM_BONE_H_SKI_R     = 30
};

typedef enum {
    HM_GRAB_NONE   = 0,
    HM_GRAB_MUTE   = 1,
    HM_GRAB_TAIL   = 2,
    HM_GRAB_SPREAD = 3,
    HM_GRAB_LAYOUT = 4,
    HM_GRAB_DAFFY  = 5,
    HM_GRAB_TRUCK  = 6
} hm_grab_style;

/* Exact browser RideControls + AirControls + weapon/foot animation inputs (`alpine.ts` & `horse.ts`) */
typedef struct {
    bool  mounted;
    bool  on_foot;
    bool  airborne;
    bool  armed;
    int   weapon_kind;
    float aim_yaw_local;
    float aim_pitch;
    bool  swing_active;
    float swing_phase;
    float swing_side;
    float recoil_kick;
    bool  riding_switch;
    hm_grab_style grab;

    /* RideControls (`alpine.ts` L435) */
    float speed;
    float lean_s;       /* browser `s` (-1.5..+1.5, already mirrored for switch) */
    float ski_rel;      /* skis yaw relative to body facing (rad, left +) */
    float tuck;         /* 0..1 */
    float tall;         /* 0..1 */
    float brake;        /* 0..1 */
    float skid;         /* 0..1 */
    float absorb;       /* 0..1 */
    float flick_l;      /* 0..1 left pole flick / horse nod */
    float flick_r;      /* 0..1 right pole flick / horse nod */
    float pop;          /* 0..1 kicker lip pop */
    float wind;         /* -1..1 wound up on a ramp for a spin, to the left positive (`RideControls.wind`) */
    float flex;         /* -1..+1 terrain undulation knee flex */
    float back;         /* 0..1 switch look-back blend */
    float press;        /* -1 tail butter .. +1 nose butter */
    float skate;        /* 0..1 skating blend */
    float stride;       /* 0..1 skating stride phase */
    float powder;       /* 0..1 deep powder planing */
    float foot_turn;    /* on-foot turn rate (-1..1) */
    float load;         /* -1..1 pressed down by a fast carve (+), light between two (-) (`RideControls.load`) */
    float save;         /* 0..1 a landing not quite right being saved */
    float sway;         /* -1..1 which side it is thrown to just now, to the left positive */
    float sat;          /* -1 over its tips .. +1 back onto its tails */

    /* AirControls (`alpine.ts` L650) */
    float air_tuck;     /* 0..1 */
    float air_flight;   /* 0..1 ski-jump V-flight */
    float air_open;     /* 0..1 opening up to land */
    float air_throw;    /* 0..1 backflip throw */
    float air_wrap;     /* 0..1 spin wrap */
    float air_pop;      /* 0..1 fading lip pop */
    float air_set;      /* 0..1 tall set for backflip */
    float air_lead;     /* rad remaining spin lead */
    float air_spot;     /* 0..1 spotting snow in flip */
    float air_layout;   /* 0..1 layout flip */
    float air_spread;   /* 0..1 spread eagle / capriole */
    float air_mute;     /* 0..1 mute grab / whip left / superman */
    float air_tail;     /* 0..1 tail grab / whip right / superman */
    float air_reach;    /* 0..1 reaching legs for snow */
    float air_cross;    /* 0..1 iron cross */
    float air_ball;     /* 0..1 drawn up small to go round a flip */
    float air_dive;     /* 0..1 front flip's throw, chest and arms down over the skis */
    float air_daffy;    /* 0..1 daffy / flying gallop */
    float air_truck;    /* 0..1 truck driver / levade */
    float air_tweak;    /* 0..1 how far a grab held on has been pulled into shape */

    float time_sec;
    float dt;
} hm_anim_pose_in;

typedef struct {
    bool  active;
    float time;
    /* 8 articulated physics nodes in world space: 0=pelvis, 1=torso, 2=head, 3=armL, 4=armR, 5=legL, 6=legR, 7=horse */
    hm_vec3 pos[8];
    hm_vec3 vel[8];
    hm_vec3 rot[8];
    hm_vec3 angvel[8];
} hm_ragdoll;

typedef struct {
    hm_mat4 bones[HM_MAX_BONES];
    hm_ragdoll ragdoll;
    float stride_phase;
    float swing_timer;    /* melee sword / pole flick timer */
    float recoil;         /* weapon firing kickback */
    /* What of a horse is loose, on springs after its pose (`loosely` in `src/figures/horse.ts`): neck, its yaw, head, tail, its yaw */
    float loose[5], loose_v[5];
    bool  loose_on;
    float switch_blend;   /* 0 = regular forward, 1 = riding switch (180 deg) */
    hm_grab_style grab_style;
} hm_anim_state;

void hm_anim_init(hm_anim_state *a);

/* Trigger multi-body ragdoll launch from skier's world position & velocity (`ragdoll.ts`). */
void hm_anim_start_ragdoll(hm_anim_state *a, hm_vec3 world_pos, hm_vec3 world_vel, float heading, bool mounted);
void hm_anim_stop_ragdoll(hm_anim_state *a);

/* Step multi-body ragdoll physics against the mountain heightfield. */
void hm_anim_step_ragdoll(hm_anim_state *a, const hm_slice *slice, float dt);

/* Evaluate all 32 GPU bone skinning matrices matching browser `alpine.ts`, `horse.ts`, `slopeFoot.ts`. */
void hm_anim_eval(hm_anim_state *a, const hm_anim_pose_in *p);

#endif /* HM_ANIM_H */
