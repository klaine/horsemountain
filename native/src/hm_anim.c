#include "hm_anim.h"

#include <math.h>
#include <string.h>

static hm_mat4 mat_translate(float x, float y, float z) {
    hm_mat4 m = hm_mat4_identity();
    m.m[12] = x; m.m[13] = y; m.m[14] = z;
    return m;
}

static hm_mat4 mat_rot_x(float a) {
    hm_mat4 m = hm_mat4_identity();
    float c = cosf(a), s = sinf(a);
    m.m[5] = c; m.m[6] = s; m.m[9] = -s; m.m[10] = c;
    return m;
}

static hm_mat4 mat_rot_y(float a) {
    hm_mat4 m = hm_mat4_identity();
    float c = cosf(a), s = sinf(a);
    m.m[0] = c; m.m[2] = -s; m.m[8] = s; m.m[10] = c;
    return m;
}

static hm_mat4 mat_rot_z(float a) {
    hm_mat4 m = hm_mat4_identity();
    float c = cosf(a), s = sinf(a);
    m.m[0] = c; m.m[1] = s; m.m[4] = -s; m.m[5] = c;
    return m;
}

/* Rotate around a local pivot point `(px, py, pz)` by Euler XYZ `(rx, ry, rz)` + translation offset. */
static hm_mat4 mat_pivot_rot(float px, float py, float pz, float rx, float ry, float rz, float tx, float ty, float tz) {
    hm_mat4 t_neg = mat_translate(-px, -py, -pz);
    hm_mat4 r = hm_mat4_mul(mat_rot_z(rz), hm_mat4_mul(mat_rot_y(ry), mat_rot_x(rx)));
    hm_mat4 t_pos = mat_translate(px + tx, py + ty, pz + tz);
    return hm_mat4_mul(t_pos, hm_mat4_mul(r, t_neg));
}

void hm_anim_init(hm_anim_state *a) {
    memset(a, 0, sizeof(*a));
    for (int i = 0; i < HM_MAX_BONES; i++) {
        a->bones[i] = hm_mat4_identity();
    }
}

void hm_anim_start_ragdoll(hm_anim_state *a, hm_vec3 world_pos, hm_vec3 world_vel, float heading, bool mounted) {
    hm_ragdoll *rg = &a->ragdoll;
    memset(rg, 0, sizeof(*rg));
    rg->active = true;
    float sh = sinf(heading), ch = cosf(heading);
    float rx = ch, rz = -sh;
    float y_off = mounted ? 0.55f : 0.0f;

    /* 0=pelvis, 1=torso, 2=head, 3=armL, 4=armR, 5=legL, 6=legR, 7=horse */
    const hm_vec3 offs[8] = {
        { 0.0f,  0.90f + y_off,  0.00f },
        { 0.0f,  1.32f + y_off,  0.04f },
        { 0.0f,  1.68f + y_off,  0.08f },
        { 0.36f, 1.26f + y_off,  0.14f },
        {-0.36f, 1.26f + y_off,  0.14f },
        { 0.16f, 0.45f + y_off,  0.02f },
        {-0.16f, 0.45f + y_off,  0.02f },
        { 0.0f,  1.15f,          0.00f }
    };
    for (int i = 0; i < 8; i++) {
        rg->pos[i] = hm_v3(
            world_pos.x + rx * offs[i].x + sh * offs[i].z,
            world_pos.y + offs[i].y,
            world_pos.z + rz * offs[i].x + ch * offs[i].z
        );
        float jitter = ((float)((i * 37) % 11) - 5.0f) * 0.35f;
        rg->vel[i] = hm_v3(world_vel.x + rx * jitter, world_vel.y + 2.4f + fabsf(jitter) * 0.4f, world_vel.z + rz * jitter);
        rg->angvel[i] = hm_v3(4.5f + jitter, 3.0f - jitter, 5.2f * (i % 2 ? 1.0f : -1.0f));
    }
}

void hm_anim_stop_ragdoll(hm_anim_state *a) {
    a->ragdoll.active = false;
}

void hm_anim_step_ragdoll(hm_anim_state *a, const hm_slice *slice, float dt) {
    hm_ragdoll *rg = &a->ragdoll;
    if (!rg->active) return;
    rg->time += dt;

    /* 1. Ballistic integration + terrain bounce & snow friction per body part */
    for (int i = 0; i < 8; i++) {
        rg->vel[i].y -= 9.81f * dt;
        rg->pos[i] = hm_v3_add(rg->pos[i], hm_v3_scale(rg->vel[i], dt));
        rg->rot[i] = hm_v3_add(rg->rot[i], hm_v3_scale(rg->angvel[i], dt));

        float gh = hm_slice_height(slice, rg->pos[i].x, rg->pos[i].z) + 0.16f;
        if (rg->pos[i].y < gh) {
            hm_vec3 n = hm_slice_normal(slice, rg->pos[i].x, rg->pos[i].z);
            rg->pos[i].y = gh;
            float vn = hm_v3_dot(rg->vel[i], n);
            if (vn < 0.0f) {
                rg->vel[i] = hm_v3_sub(rg->vel[i], hm_v3_scale(n, vn * 1.22f));
            }
            float drag = expf(-3.6f * dt);
            rg->vel[i].x *= drag;
            rg->vel[i].z *= drag;
            rg->angvel[i] = hm_v3_scale(rg->angvel[i], expf(-4.2f * dt));
        }
    }

    /* 2. Soft anatomical distance constraints linking pelvis <-> torso <-> head / limbs */
    static const int links[6][2] = { {0, 1}, {1, 2}, {1, 3}, {1, 4}, {0, 5}, {0, 6} };
    static const float rest[6]   = { 0.44f, 0.36f, 0.42f, 0.42f, 0.50f, 0.50f };
    for (int iter = 0; iter < 3; iter++) {
        for (int k = 0; k < 6; k++) {
            int ia = links[k][0], ib = links[k][1];
            hm_vec3 d = hm_v3_sub(rg->pos[ib], rg->pos[ia]);
            float len = hm_v3_len(d);
            if (len < 1e-4f) continue;
            float corr = (len - rest[k]) / len * 0.45f;
            hm_vec3 off = hm_v3_scale(d, corr);
            rg->pos[ia] = hm_v3_add(rg->pos[ia], off);
            rg->pos[ib] = hm_v3_sub(rg->pos[ib], off);
        }
    }
}

void hm_anim_eval(hm_anim_state *a,
                  bool mounted,
                  bool on_foot,
                  bool airborne,
                  bool armed,
                  int  weapon_kind,
                  float aim_yaw_local,
                  float aim_pitch,
                  bool swing_active,
                  float swing_phase,
                  float swing_side,
                  float recoil_kick,
                  bool riding_switch,
                  hm_grab_style grab,
                  float speed,
                  float lean_angle,
                  float tuck_amt,
                  float absorb,
                  float skid,
                  float brake_amt,
                  float time_sec,
                  float dt) {
    for (int i = 0; i < HM_MAX_BONES; i++) a->bones[i] = hm_mat4_identity();
    a->grab_style = grab;
    if (a->swing_timer > 0.0f) a->swing_timer = fmaxf(0.0f, a->swing_timer - dt * 2.8f);
    if (a->recoil > 0.0f)      a->recoil      = fmaxf(0.0f, a->recoil - dt * 8.0f);

    float want_sw = riding_switch ? 1.0f : 0.0f;
    a->switch_blend += (want_sw - a->switch_blend) * (1.0f - expf(-3.5f * dt)); /* matches `ride.back` ease(dt, 3) */

    /* Advance locomotion cadence */
    float rate = on_foot ? (speed * 1.45f) : (mounted ? (1.8f + speed * 0.38f) : (0.8f + speed * 0.14f));
    a->stride_phase += rate * dt;

    /* -------------------- CASE 1: MULTI-BODY PHYSICS RAGDOLL -------------------- */
    if (a->ragdoll.active) {
        const hm_ragdoll *rg = &a->ragdoll;
        float t = rg->time;
        /* Drive limbs with independent multi-body tumbling rotations around anatomical pivots */
        hm_mat4 pelv = mat_pivot_rot(0.0f, 0.90f, 0.0f,
                                     rg->rot[0].x * 0.5f, rg->rot[0].y * 0.35f, rg->rot[0].z * 0.6f,
                                     0.0f, -0.58f * hm_clampf(t * 2.5f, 0.0f, 1.0f), 0.0f);
        a->bones[HM_BONE_PELVIS]  = pelv;
        a->bones[HM_BONE_TORSO]   = hm_mat4_mul(pelv, mat_pivot_rot(0, 1.05f, 0, sinf(rg->rot[1].x) * 0.45f, 0, sinf(rg->rot[1].z) * 0.4f, 0, 0, 0));
        a->bones[HM_BONE_HEAD]    = hm_mat4_mul(a->bones[HM_BONE_TORSO], mat_pivot_rot(0, 1.56f, 0, sinf(rg->rot[2].x) * 0.6f, sinf(rg->rot[2].y) * 0.5f, 0, 0, 0, 0));
        a->bones[HM_BONE_UARM_L]  = hm_mat4_mul(a->bones[HM_BONE_TORSO], mat_pivot_rot( 0.22f, 1.40f, 0, -0.8f + sinf(rg->rot[3].x) * 0.8f, 0,  0.7f + cosf(rg->rot[3].z) * 0.5f, 0, 0, 0));
        a->bones[HM_BONE_FARM_L]  = hm_mat4_mul(a->bones[HM_BONE_UARM_L], mat_pivot_rot( 0.38f, 1.10f, 0.12f, -0.5f, 0, 0.3f, 0, 0, 0));
        a->bones[HM_BONE_UARM_R]  = hm_mat4_mul(a->bones[HM_BONE_TORSO], mat_pivot_rot(-0.22f, 1.40f, 0, -0.8f + cosf(rg->rot[4].x) * 0.8f, 0, -0.7f - sinf(rg->rot[4].z) * 0.5f, 0, 0, 0));
        a->bones[HM_BONE_FARM_R]  = hm_mat4_mul(a->bones[HM_BONE_UARM_R], mat_pivot_rot(-0.38f, 1.10f, 0.12f, -0.5f, 0, -0.3f, 0, 0, 0));
        a->bones[HM_BONE_THIGH_L] = hm_mat4_mul(pelv, mat_pivot_rot( 0.12f, 0.86f, 0, 0.5f + sinf(rg->rot[5].x) * 0.7f, 0,  0.35f, 0, 0, 0));
        a->bones[HM_BONE_CALF_L]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_L], mat_pivot_rot( 0.16f, 0.46f, 0.08f, -0.6f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_THIGH_R] = hm_mat4_mul(pelv, mat_pivot_rot(-0.12f, 0.86f, 0, 0.5f + cosf(rg->rot[6].x) * 0.7f, 0, -0.35f, 0, 0, 0));
        a->bones[HM_BONE_CALF_R]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_R], mat_pivot_rot(-0.16f, 0.46f, 0.08f, -0.6f, 0, 0, 0, 0, 0));
        /* Horse ragdoll roll */
        hm_mat4 hbar = mat_pivot_rot(0, 1.25f, 0, sinf(rg->rot[7].x) * 0.25f, 0, 1.25f, 0, -0.65f, 0);
        for (int b = HM_BONE_H_BARREL; b <= HM_BONE_H_HIND_LR; b++) a->bones[b] = hbar;
        return;
    }

    /* -------------------- CASE 2: HUMAN SKELETON (SKIER / WALKER / MOUNTED RIDER) -------------------- */
    float y_base = mounted ? 0.52f : 0.0f;
    float crouch = hm_clampf(tuck_amt * 0.85f + absorb * 0.75f, 0.0f, 1.2f);

    if (on_foot) {
        /* Rhythmic walking/jogging stride + sword slash */
        float walk_w = hm_clampf(speed / 5.0f, 0.0f, 1.0f);
        float s = sinf(a->stride_phase) * walk_w;
        float bob = fabsf(cosf(a->stride_phase)) * 0.055f * walk_w;
        float slash = sinf(a->swing_timer * (float)M_PI);

        hm_mat4 pelv = mat_translate(0.0f, bob, 0.0f);
        hm_mat4 torso = hm_mat4_mul(pelv, mat_pivot_rot(0, 0.96f, 0, 0.06f * walk_w + slash * 0.18f, -s * 0.14f + slash * 0.45f, 0, 0, 0, 0));
        a->bones[HM_BONE_PELVIS]  = pelv;
        a->bones[HM_BONE_TORSO]   = torso;
        a->bones[HM_BONE_HEAD]    = hm_mat4_mul(torso, mat_pivot_rot(0, 1.56f, 0, -0.05f, s * 0.10f, 0, 0, 0, 0));
        a->bones[HM_BONE_THIGH_L] = hm_mat4_mul(pelv, mat_pivot_rot( 0.11f, 0.90f, 0, -s * 0.55f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_CALF_L]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_L], mat_pivot_rot( 0.11f, 0.48f, 0, fmaxf(0.0f, s) * 0.65f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_THIGH_R] = hm_mat4_mul(pelv, mat_pivot_rot(-0.11f, 0.90f, 0,  s * 0.55f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_CALF_R]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_R], mat_pivot_rot(-0.11f, 0.48f, 0, fmaxf(0.0f, -s) * 0.65f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_UARM_L]  = hm_mat4_mul(torso, mat_pivot_rot( 0.21f, 1.42f, 0,  s * 0.48f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_FARM_L]  = a->bones[HM_BONE_UARM_L];
        a->bones[HM_BONE_UARM_R]  = hm_mat4_mul(torso, mat_pivot_rot(-0.21f, 1.42f, 0, -s * 0.48f - slash * 1.45f, slash * 0.35f, 0, 0, 0, 0));
        a->bones[HM_BONE_FARM_R]  = hm_mat4_mul(a->bones[HM_BONE_UARM_R], mat_pivot_rot(-0.28f, 1.12f, 0.08f, -slash * 0.4f, 0, 0, 0, 0, 0));
    } else {
        /* Alpine Skiing / Mounted Riding / Aerial Grabs / Switch Stance / Deep Landing Absorption */
        float abs_c = hm_clampf(absorb, 0.0f, 1.0f);
        float drop_y = mounted ? (-crouch * 0.12f - abs_c * 0.08f) : (-crouch * 0.22f - abs_c * 0.16f);
        float hip_z  = mounted ? 0.0f : (-crouch * 0.07f - abs_c * 0.06f);
        /* Dynamic subtle snow-bump knee absorption */
        float bump = airborne ? 0.0f : (sinf(a->stride_phase * 2.1f) * 0.025f * hm_clampf(speed / 20.0f, 0.0f, 1.0f));
        float counter_yaw = -lean_angle * 0.35f - brake_amt * 0.45f + a->switch_blend * 0.72f; /* look downhill over shoulder when riding switch! */

        float torso_pitch = (mounted ? 0.14f : 0.22f) + crouch * 0.36f + abs_c * 0.26f;
        float arm_l_rx = 0.0f, arm_l_ry = 0.0f, arm_l_rz = 0.0f;
        float arm_r_rx = 0.0f, arm_r_ry = 0.0f, arm_r_rz = 0.0f;
        float farm_l_rx = 0.0f, farm_r_rx = 0.0f;
        float torso_aim_yaw = 0.0f, torso_aim_lean = 0.0f;
        float leg_l_rx = 0.0f, leg_r_rx = 0.0f;

        if (airborne) {
            if (grab == HM_GRAB_MUTE) {
                drop_y += 0.14f; torso_pitch += 0.45f;
                leg_l_rx = -0.65f; leg_r_rx = -0.65f;
                arm_l_rx = -0.95f; arm_l_rz = -0.55f;
                arm_r_rx = -0.25f; arm_r_rz = -0.65f;
            } else if (grab == HM_GRAB_TAIL) {
                drop_y += 0.10f; torso_pitch += 0.20f;
                leg_l_rx = 0.42f; leg_r_rx = 0.42f;
                arm_r_rx = 0.75f; arm_l_rz = 0.65f;
            } else if (grab == HM_GRAB_SPREAD) {
                torso_pitch = -0.18f;
                arm_l_rz =  1.05f; arm_r_rz = -1.05f;
                arm_l_rx = -0.25f; arm_r_rx = -0.25f;
            } else if (grab == HM_GRAB_LAYOUT) {
                torso_pitch = -0.35f;
                arm_l_rx = -1.25f; arm_r_rx = -1.25f;
            } else {
                leg_l_rx = -0.28f; leg_r_rx = -0.28f;
                arm_l_rz = 0.25f; arm_r_rz = -0.25f;
            }
        } else {
            /* Carving arm balance + wide athletic arms-out landing stabilization (`absorb`) */
            arm_l_rz =  0.14f + fabsf(lean_angle) * 0.28f + skid * 0.25f + abs_c * 0.36f;
            arm_r_rz = -0.14f - fabsf(lean_angle) * 0.28f - skid * 0.25f - abs_c * 0.36f;
            arm_l_rx = -abs_c * 0.24f;
            arm_r_rx = -abs_c * 0.24f;
        }

        if (armed && !airborne) {
            /* Exact `Rider.hold` / `Rider.point` / `Rider.slash` weapon stances (`src/figures/alpine.ts` L781-948)! */
            float kick = recoil_kick * 0.14f + a->recoil * 0.10f;
            float ay = hm_clampf(aim_yaw_local, -0.95f, 0.95f);
            float ap = hm_clampf(aim_pitch, -0.55f, 0.50f);

            if (weapon_kind == 0) {
                /* 0 = Two-Handed Longsword: ready stance or alternating left/right diagonal slash (`SLASH_MARKS`)! */
                if (swing_active) {
                    float k = hm_clampf(swing_phase, 0.0f, 1.0f);
                    /* Keyframes: 0=ready, 0.38=drawn high over shoulder, 0.52=fast cut across flank, 0.66=follow-through low, 1=return */
                    static const float marks[5] = { 0.0f, 0.38f, 0.52f, 0.66f, 1.0f };
                    static const float t_yaw[5] = { 0.0f, 0.36f, 0.54f, 0.64f, 0.0f };
                    static const float t_ln[5]  = { 0.0f, 0.06f, 0.18f, 0.26f, 0.0f };
                    static const float r_rx[5]  = { -0.52f, -2.05f, -0.82f,  0.32f, -0.52f };
                    static const float r_ry[5]  = {  0.10f, -0.45f,  0.65f,  0.95f,  0.10f };
                    static const float r_rz[5]  = { -0.18f, -0.62f,  0.24f,  0.48f, -0.18f };
                    int seg = 3;
                    for (int s = 0; s < 4; s++) if (k < marks[s + 1]) { seg = s; break; }
                    float u = hm_clampf((k - marks[seg]) / fmaxf(marks[seg + 1] - marks[seg], 1e-4f), 0.0f, 1.0f);
                    float e = (seg == 1) ? powf(u, 1.7f) : ((seg == 2) ? (1.0f - powf(1.0f - u, 1.7f)) : (u * u * (3.0f - 2.0f * u)));
                    float mult = (swing_side > 0.0f) ? 1.0f : 1.32f;
                    torso_aim_yaw  = -swing_side * hm_lerpf(t_yaw[seg], t_yaw[seg + 1], e) * mult;
                    torso_aim_lean =  swing_side * hm_lerpf(t_ln[seg],  t_ln[seg + 1],  e);
                    arm_r_rx = hm_lerpf(r_rx[seg], r_rx[seg + 1], e);
                    arm_r_ry = swing_side * hm_lerpf(r_ry[seg], r_ry[seg + 1], e);
                    arm_r_rz = swing_side * hm_lerpf(r_rz[seg], r_rz[seg + 1], e);
                    arm_l_rx = arm_r_rx * 0.75f - 0.18f;
                    arm_l_ry = -0.45f + arm_r_ry * 0.4f;
                    arm_l_rz = -0.35f;
                } else {
                    /* Held ready low-forward in both hands */
                    torso_aim_yaw = -0.25f + ay * 0.45f;
                    arm_r_rx = -0.52f - ap * 0.4f; arm_r_ry = 0.12f; arm_r_rz = -0.18f;
                    arm_l_rx = -0.48f; arm_l_ry = -0.45f; arm_l_rz = -0.32f;
                }
            } else if (weapon_kind == 1) {
                /* 1 = Pistol (`Rider.point`): BOTH arms straight out in front of chest/eyes aiming along `aim_dir`! */
                torso_aim_yaw = ay * 0.55f;
                arm_r_rx = -1.32f - ap - kick; arm_r_ry = 0.24f + ay * 0.42f; arm_r_rz =  0.14f;
                arm_l_rx = -1.28f - ap - kick; arm_l_ry = -0.28f + ay * 0.42f; arm_l_rz = -0.22f;
                farm_r_rx = -0.05f; farm_l_rx = -0.08f;
            } else if (weapon_kind == 3) {
                /* 3 = Flamethrower (`STANCES.hip`): braced low at right hip in both hands */
                torso_aim_yaw = -0.30f + ay * 0.50f;
                arm_r_rx = -0.55f - ap * 0.7f - kick; arm_r_ry = 0.10f + ay * 0.45f; arm_r_rz = -0.18f;
                arm_l_rx = -0.68f - ap * 0.7f;        arm_l_ry = -0.52f + ay * 0.45f; arm_l_rz = -0.30f;
                farm_r_rx = -0.28f; farm_l_rx = -0.35f;
            } else if (weapon_kind == 6) {
                /* 6 = Bazooka (`STANCES.tube`): heavy tube raised onto right shoulder, big recoil kick! */
                torso_aim_yaw = -0.22f + ay * 0.50f;
                arm_r_rx = -1.48f - ap - kick * 1.4f; arm_r_ry = 0.08f + ay * 0.45f; arm_r_rz = -0.32f;
                arm_l_rx = -1.24f - ap - kick * 1.1f; arm_l_ry = -0.48f + ay * 0.45f; arm_l_rz = -0.22f;
                farm_r_rx = -0.35f; farm_l_rx = -0.30f;
            } else {
                /* 2=Shotgun, 4=Tommy gun, 5=Lightning gun (`STANCES.shoulder`): bladed chest, stock in right shoulder, left hand on foregrip! */
                torso_aim_yaw = -0.42f + ay * 0.52f;
                arm_r_rx = -1.04f - ap - kick; arm_r_ry = 0.16f + ay * 0.45f; arm_r_rz = -0.36f;
                arm_l_rx = -0.96f - ap - kick * 0.7f; arm_l_ry = -0.56f + ay * 0.45f; arm_l_rz = -0.25f;
                farm_r_rx = -0.26f; farm_l_rx = -0.22f;
            }
        }

        hm_mat4 pelv = mat_pivot_rot(0.0f, 0.90f + y_base, 0.0f, 0.0f, counter_yaw * 0.35f, -lean_angle * 0.22f,
                                     0.0f, drop_y + bump, hip_z);
        hm_mat4 torso = hm_mat4_mul(pelv, mat_pivot_rot(0.0f, 0.96f + y_base, 0.0f, torso_pitch, counter_yaw * 0.65f + torso_aim_yaw, -lean_angle * 0.18f + torso_aim_lean, 0, 0, 0));
        hm_mat4 head  = hm_mat4_mul(torso, mat_pivot_rot(0.0f, 1.56f + y_base, 0.0f, -torso_pitch * 0.55f + (armed ? aim_pitch * 0.5f : 0.0f), a->switch_blend * 0.55f - lean_angle * 0.25f + (armed ? -torso_aim_yaw * 0.35f : 0.0f), 0, 0, 0, 0));

        a->bones[HM_BONE_PELVIS] = pelv;
        a->bones[HM_BONE_TORSO]  = torso;
        a->bones[HM_BONE_HEAD]   = head;
        a->bones[HM_BONE_UARM_L] = hm_mat4_mul(torso, mat_pivot_rot( 0.21f, 1.40f + y_base, 0.0f, arm_l_rx, arm_l_ry, arm_l_rz, 0, 0, 0));
        a->bones[HM_BONE_FARM_L] = hm_mat4_mul(a->bones[HM_BONE_UARM_L], mat_pivot_rot( 0.32f, 1.12f + y_base, 0.08f, farm_l_rx, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_UARM_R] = hm_mat4_mul(torso, mat_pivot_rot(-0.21f, 1.40f + y_base, 0.0f, arm_r_rx, arm_r_ry, arm_r_rz, 0, 0, 0));
        a->bones[HM_BONE_FARM_R] = hm_mat4_mul(a->bones[HM_BONE_UARM_R], mat_pivot_rot(-0.32f, 1.12f + y_base, 0.08f, farm_r_rx, 0, 0, 0, 0, 0));

        if (!mounted) {
            /* Deep athletic knee flex on landing & carving while feet stay locked in bindings */
            float kf = crouch * 0.44f + abs_c * 0.34f;
            a->bones[HM_BONE_THIGH_L] = hm_mat4_mul(pelv, mat_pivot_rot( 0.14f, 0.86f, 0.0f, leg_l_rx - kf, 0, 0, 0, 0, 0));
            a->bones[HM_BONE_CALF_L]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_L], mat_pivot_rot( 0.16f, 0.45f, 0.10f, kf * 1.25f - leg_l_rx * 0.6f, 0, 0, 0, 0, 0));
            a->bones[HM_BONE_THIGH_R] = hm_mat4_mul(pelv, mat_pivot_rot(-0.14f, 0.86f, 0.0f, leg_r_rx - kf, 0, 0, 0, 0, 0));
            a->bones[HM_BONE_CALF_R]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_R], mat_pivot_rot(-0.16f, 0.45f, 0.10f, kf * 1.25f - leg_r_rx * 0.6f, 0, 0, 0, 0, 0));
        } else {
            a->bones[HM_BONE_THIGH_L] = pelv;
            a->bones[HM_BONE_CALF_L]  = pelv;
            a->bones[HM_BONE_THIGH_R] = pelv;
            a->bones[HM_BONE_CALF_R]  = pelv;
        }
    }

    /* -------------------- CASE 3: ARTICULATED ALPINE HORSE SKELETON (`slopeFoot.ts` WALK/TROT + GALLOP) -------------------- */
    {
        /* Exact `slopeFoot.ts` bare-hoof gaits:
         *   - Walk (< 2.1 m/s): 4-beat sequence { h_l: 0, f_l: 0.25, h_r: 0.50, f_r: 0.75 }
         *   - Trot (2.1..7.5 m/s): 2-beat diagonal pairs { f_l: 0, h_r: 0, f_r: 0.50, h_l: 0.50 }
         *   - Fast Ski / Gallop (> 7.5 m/s): sweeping alpine downhill carve & gallop! */
        float s_abs = fabsf(speed);
        float trot_blend = hm_clampf((s_abs - 1.8f) / 1.4f, 0.0f, 1.0f);
        float ski_blend  = hm_clampf((s_abs - 6.0f) / 4.5f, 0.0f, 1.0f);
        float move_w = hm_clampf(s_abs / 0.45f, 0.0f, 1.0f);
        float cadence = (s_abs < 2.1f) ? (0.75f + 0.18f * s_abs) : (s_abs < 7.5f ? 1.35f : 1.75f);
        float g_ph = time_sec * cadence * 6.2831853f;

        float walk_fl = sinf(g_ph + 0.25f * 6.2831853f) * 0.34f * move_w;
        float walk_fr = sinf(g_ph + 0.75f * 6.2831853f) * 0.34f * move_w;
        float walk_hl = sinf(g_ph + 0.00f * 6.2831853f) * 0.32f * move_w;
        float walk_hr = sinf(g_ph + 0.50f * 6.2831853f) * 0.32f * move_w;

        float trot_fl = sinf(g_ph + 0.00f * 6.2831853f) * 0.46f;
        float trot_fr = sinf(g_ph + 0.50f * 6.2831853f) * 0.46f;
        float trot_hl = sinf(g_ph + 0.50f * 6.2831853f) * 0.44f;
        float trot_hr = sinf(g_ph + 0.00f * 6.2831853f) * 0.44f;

        float gallop_amp = airborne ? 0.18f : hm_clampf(speed / 16.0f, 0.0f, 1.0f) * 0.22f;
        float ph = a->stride_phase;
        float h_drop = -absorb * 0.18f - tuck_amt * 0.06f + sinf(ph) * 0.03f * gallop_amp
                     + (1.0f - ski_blend) * fabsf(sinf(g_ph)) * 0.045f * move_w;
        float h_pitch = airborne ? (-0.16f + tuck_amt * 0.25f) : (sinf(ph) * 0.05f * gallop_amp);

        hm_mat4 barrel = mat_pivot_rot(0.0f, 1.24f, 0.0f, h_pitch, 0.0f, 0.0f, 0.0f, h_drop, 0.0f);
        /* Expressive arched neck & head nodding with walk/trot & looking into the carve! */
        float neck_pitch = 0.06f + tuck_amt * 0.22f + sinf(ph - 0.6f) * 0.07f
                         + (1.0f - ski_blend) * sinf(g_ph * 2.0f) * 0.06f * move_w;
        float neck_yaw   = lean_angle * 0.45f;
        hm_mat4 neck = hm_mat4_mul(barrel, mat_pivot_rot(0.0f, 1.30f, 0.50f, neck_pitch, neck_yaw, 0.0f, 0, 0, 0));
        hm_mat4 head = hm_mat4_mul(neck,   mat_pivot_rot(0.0f, 2.00f, 1.12f, -neck_pitch * 0.45f, neck_yaw * 0.35f, 0.0f, 0, 0, 0));
        /* Streaming tail waving in mountain wind */
        float tail_wave = sinf(time_sec * 4.2f) * (0.12f + hm_clampf(speed / 22.0f, 0.0f, 0.30f));
        float tail_lift = hm_clampf(speed / 25.0f, 0.0f, 0.55f);
        hm_mat4 tail = hm_mat4_mul(barrel, mat_pivot_rot(0.0f, 1.38f, -0.82f, -tail_lift, tail_wave, 0.0f, 0, 0, 0));

        a->bones[HM_BONE_H_SKIS]   = hm_mat4_identity();
        a->bones[HM_BONE_H_BARREL] = barrel;
        a->bones[HM_BONE_H_NECK]   = neck;
        a->bones[HM_BONE_H_HEAD]   = head;
        a->bones[HM_BONE_H_TAIL]   = tail;

        /* Blend 4-beat Walk -> 2-beat Diagonal Trot -> Downhill Alpine Gallop smoothly */
        float flex = absorb * 0.45f + (airborne ? 0.35f : 0.0f);
        float fl = hm_lerpf(hm_lerpf(walk_fl, trot_fl, trot_blend), sinf(ph) * gallop_amp, ski_blend) - flex;
        float fr = hm_lerpf(hm_lerpf(walk_fr, trot_fr, trot_blend), sinf(ph + 0.8f) * gallop_amp, ski_blend) - flex;
        float hl = hm_lerpf(hm_lerpf(walk_hl, trot_hl, trot_blend), sinf(ph + 3.14f) * gallop_amp, ski_blend) + flex;
        float hr = hm_lerpf(hm_lerpf(walk_hr, trot_hr, trot_blend), sinf(ph + 3.94f) * gallop_amp, ski_blend) + flex;

        a->bones[HM_BONE_H_FORE_UL] = hm_mat4_mul(barrel, mat_pivot_rot( 0.20f, 1.22f,  0.54f, fl, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_FORE_LL] = hm_mat4_mul(a->bones[HM_BONE_H_FORE_UL], mat_pivot_rot( 0.21f, 0.54f,  0.65f, -fl * 0.85f - fmaxf(0.0f, fl) * 0.45f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_FORE_UR] = hm_mat4_mul(barrel, mat_pivot_rot(-0.20f, 1.22f,  0.54f, fr, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_FORE_LR] = hm_mat4_mul(a->bones[HM_BONE_H_FORE_UR], mat_pivot_rot(-0.21f, 0.54f,  0.65f, -fr * 0.85f - fmaxf(0.0f, fr) * 0.45f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_HIND_UL] = hm_mat4_mul(barrel, mat_pivot_rot( 0.20f, 1.22f, -0.56f, hl, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_HIND_LL] = hm_mat4_mul(a->bones[HM_BONE_H_HIND_UL], mat_pivot_rot( 0.21f, 0.54f, -0.66f, -hl * 0.85f, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_HIND_UR] = hm_mat4_mul(barrel, mat_pivot_rot(-0.20f, 1.22f, -0.56f, hr, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_H_HIND_LR] = hm_mat4_mul(a->bones[HM_BONE_H_HIND_UR], mat_pivot_rot(-0.21f, 0.54f, -0.66f, -hr * 0.85f, 0, 0, 0, 0, 0));
    }
}
