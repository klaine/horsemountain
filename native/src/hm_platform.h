#ifndef HM_PLATFORM_H
#define HM_PLATFORM_H

#include "hm_game.h"

/*
 * Platform boundary between pure C11 core (`native/src/`) and its hosts
 * (`native/platform/macos/`, `native/platform/ios/` or `native/platform/windows/`).
 *
 * All shader uniform structs live here so CPU (C11) and GPU stay byte-for-byte
 * aligned: the Metal shaders (MSL) on macOS and iOS, and their HLSL translation
 * (`native/shaders/hlsl/hm_common.hlsli`) on Windows.
 */

typedef struct {
    hm_mat4 view_proj;
    hm_mat4 inv_view_proj;    /* inverse viewProj for exact perspective sky rays */
    hm_mat4 shadow_vp;
    hm_vec4 cam_pos_time;     /* xyz = cam_pos, w = time_sec */
    hm_vec4 sun_dir_micro;    /* xyz = sun_dir, w = micro_detail (0 or 1) */
    hm_vec4 snow_meta;        /* x0, z0, inv_cell, pad */
    hm_vec4 snow_size;        /* nx, nz, 0, 0 */
    hm_vec4 near_meta;        /* x0, z0, inv_cell, pad */
    hm_vec4 near_size;        /* nx, nz, 0, 0 */
    hm_vec4 far_meta;         /* x0, z0, inv_cell, pad */
    hm_vec4 far_size;         /* nx, nz, 0, 0 */
    hm_vec4 piste_meta;       /* x0, z0, inv_cell, pad (2 m mask) */
    hm_vec4 piste_size;       /* nx, nz, 0, 0 */
    hm_vec4 flags;            /* x = lod_heatmap, y = fog_near, z = fog_far, w = patch_res */
    hm_vec4 fx_flags;         /* x = shadows_on, y = weather_on, z = cam_yaw, w = (unused: the low haze is measured from the sea) */
    hm_vec4 mat_params;       /* x = squash_above, y = inv_squash_keep, z = ultra_materials, w = proj_scale_y */
    hm_vec4 wx_params;        /* x = night_amt, y = whiteout_amt, z = torch_on, w = dungeon_mode */
    hm_vec4 torch_pos;        /* xyz = headlamp / torch world pos, w = torch_radius */
    hm_vec4 room_cut;         /* x = room_x, y = room_z, z = room_r (0 = off), w = room_cut_y */
    hm_vec4 post_params;      /* x = bloom_strength, y = agx_on, z = hurt_flash, w = pad */
    hm_vec4 fold_ab;          /* World-Inversion Fold (`slopeInvert.ts`): x=from_k, y=from_c, z=to_k, w=to_c */
    hm_vec4 fold_wave;        /* x=center_x, y=center_z, z=front_radius, w=width */
    hm_vec4 fold_fx;          /* x=seam_glow, y=invert_tinge, z=active(0/1), w=pad */
    hm_vec4 dungeon_lights[16]; /* xyz = world pos, w = power (>0 warm torch/fire, <0 cool cyan crystal/runestone) */
    hm_vec4 give_a[8];        /* Trees bent aside (`hm_give.h`, `giveWay` in the shaders): x,y,z = foot or where its boughs are pushed, w = reach (<0 boughs, 0 none) */
    hm_vec4 give_b[8];        /* x,y = lean (rad) or push (m) along x and z; whole: z = its height; boughs: z,w = its foot */
} hm_gpu_frame_uniforms;

typedef struct {
    hm_mat4 view_proj;
    hm_mat4 shadow_vp;
    hm_vec4 pos_heading;      /* xyz = world pos, w = ski_yaw rad */
    hm_vec4 sun_dir_speed;    /* xyz = sun_dir, w = speed */
    hm_vec4 pose_params;      /* x = lean_angle, y = tuck_amt, z = spin_rad, w = flip_rad */
    hm_vec4 tint_alpha;       /* rgb = tint, w = alpha (1 = solid, 0.48 = ghost skier!) */
    hm_vec4 ground_n_absorb;  /* xyz = 3D snow normal for slope alignment, w = absorb crouch */
    hm_vec4 extra_pose;       /* x = roll_rad (barrel roll), y = cork_rad (off-axis tilt), z = ragdoll_on, w = pitch_rad */
} hm_gpu_skier_uniforms;

typedef struct {
    hm_vec4 params0;          /* x = bloom_strength, y = hurt_flash, z = night_amt, w = whiteout_amt */
    hm_vec4 texel_dir;        /* x = blur_dx (or inv_w), y = blur_dy (or inv_h), z = threshold, w = exposure */
    hm_vec4 params1;          /* x = tonemap (0=ACES,1=AgX,2=Neutral), y = fxaa_on (0/1), z = taa_blend, w = blur_level (0..2) */
    hm_vec4 blur_params;      /* x = focus_dist, y = shutter, z = proj_near, w = proj_far */
    hm_mat4 inv_view_proj;    /* unjittered inverse view-projection */
    hm_mat4 prev_view_proj;   /* previous frame unjittered view-projection */
} hm_gpu_post_uniforms;

#endif /* HM_PLATFORM_H */
