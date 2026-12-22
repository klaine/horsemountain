#include "hm_anim.h"

#include <math.h>
#include <string.h>

static inline float deg2rad(float d) { return d * ((float)M_PI / 180.0f); }
static inline float smooth01(float t) { float u = hm_clampf(t, 0.0f, 1.0f); return u * u * (3.0f - 2.0f * u); }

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

static hm_vec3 mat_mul_pt(hm_mat4 m, hm_vec3 p) {
    return hm_v3(
        m.m[0] * p.x + m.m[4] * p.y + m.m[8]  * p.z + m.m[12],
        m.m[1] * p.x + m.m[5] * p.y + m.m[9]  * p.z + m.m[13],
        m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]
    );
}

static hm_vec3 mat_mul_dir(hm_mat4 m, hm_vec3 v) {
    return hm_v3(
        m.m[0] * v.x + m.m[4] * v.y + m.m[8]  * v.z,
        m.m[1] * v.x + m.m[5] * v.y + m.m[9]  * v.z,
        m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z
    );
}

/* Rotate around a local pivot point `(px, py, pz)` by Euler Y -> Z -> X (matches Three.js `qy * qz * qx`) + translation. */
static hm_mat4 mat_pivot_yzx(float px, float py, float pz, float rx, float ry, float rz, float tx, float ty, float tz) {
    hm_mat4 t_neg = mat_translate(-px, -py, -pz);
    hm_mat4 r = hm_mat4_mul(mat_rot_y(ry), hm_mat4_mul(mat_rot_z(rz), mat_rot_x(rx)));
    hm_mat4 t_pos = mat_translate(px + tx, py + ty, pz + tz);
    return hm_mat4_mul(t_pos, hm_mat4_mul(r, t_neg));
}

/* Rotate around a local pivot point `(px, py, pz)` by Euler Y -> X -> Z (matches ski `qy * qx * qz`). */
static hm_mat4 mat_pivot_yxz(float px, float py, float pz, float rx, float ry, float rz, float tx, float ty, float tz) {
    hm_mat4 t_neg = mat_translate(-px, -py, -pz);
    hm_mat4 r = hm_mat4_mul(mat_rot_y(ry), hm_mat4_mul(mat_rot_x(rx), mat_rot_z(rz)));
    hm_mat4 t_pos = mat_translate(px + tx, py + ty, pz + tz);
    return hm_mat4_mul(t_pos, hm_mat4_mul(r, t_neg));
}

/* Rotate around a local pivot point `(px, py, pz)` by Euler Z -> Y -> X. */
static hm_mat4 mat_pivot_rot(float px, float py, float pz, float rx, float ry, float rz, float tx, float ty, float tz) {
    hm_mat4 t_neg = mat_translate(-px, -py, -pz);
    hm_mat4 r = hm_mat4_mul(mat_rot_z(rz), hm_mat4_mul(mat_rot_y(ry), mat_rot_x(rx)));
    hm_mat4 t_pos = mat_translate(px + tx, py + ty, pz + tz);
    return hm_mat4_mul(t_pos, hm_mat4_mul(r, t_neg));
}

/* Build a rigid bone skinning matrix mapping rest segment `ra -> rb` (with lateral axis `s0`)
 * onto target segment `da -> db` (with lateral axis `s1`). Returns identity when unchanged. */
static hm_mat4 mat_bone_align(hm_vec3 ra, hm_vec3 rb, hm_vec3 s0_in,
                              hm_vec3 da, hm_vec3 db, hm_vec3 s1_in) {
    hm_vec3 u0 = hm_v3_norm(hm_v3_sub(rb, ra));
    hm_vec3 u1 = hm_v3_norm(hm_v3_sub(db, da));
    hm_vec3 s0 = hm_v3_sub(s0_in, hm_v3_scale(u0, hm_v3_dot(s0_in, u0)));
    if (hm_v3_len(s0) < 1e-4f) s0 = hm_v3(1.0f, 0.0f, 0.0f);
    s0 = hm_v3_norm(s0);
    hm_vec3 f0 = hm_v3_cross(s0, u0);

    hm_vec3 s1 = hm_v3_sub(s1_in, hm_v3_scale(u1, hm_v3_dot(s1_in, u1)));
    if (hm_v3_len(s1) < 1e-4f) s1 = s0;
    s1 = hm_v3_norm(s1);
    hm_vec3 f1 = hm_v3_cross(s1, u1);

    /* R = [s1 u1 f1] * [s0 u0 f0]^T */
    hm_mat4 m = hm_mat4_identity();
    m.m[0] = s1.x * s0.x + u1.x * u0.x + f1.x * f0.x;
    m.m[1] = s1.y * s0.x + u1.y * u0.x + f1.y * f0.x;
    m.m[2] = s1.z * s0.x + u1.z * u0.x + f1.z * f0.x;

    m.m[4] = s1.x * s0.y + u1.x * u0.y + f1.x * f0.y;
    m.m[5] = s1.y * s0.y + u1.y * u0.y + f1.y * f0.y;
    m.m[6] = s1.z * s0.y + u1.z * u0.y + f1.z * f0.y;

    m.m[8]  = s1.x * s0.z + u1.x * u0.z + f1.x * f0.z;
    m.m[9]  = s1.y * s0.z + u1.y * u0.z + f1.y * f0.z;
    m.m[10] = s1.z * s0.z + u1.z * u0.z + f1.z * f0.z;

    hm_vec3 r_ra = mat_mul_dir(m, ra);
    m.m[12] = da.x - r_ra.x;
    m.m[13] = da.y - r_ra.y;
    m.m[14] = da.z - r_ra.z;
    return m;
}

/* Analytical 2-bone IK solver: returns the middle joint `mid` between `top` and `end`,
 * bending toward `bend_hint` with upper length `L1` and lower length `L2`. */
static hm_vec3 solve_2bone_ik(hm_vec3 top, hm_vec3 end, float L1, float L2, hm_vec3 bend_hint) {
    hm_vec3 d = hm_v3_sub(end, top);
    float len = hm_v3_len(d);
    float min_l = fabsf(L1 - L2) + 0.04f;
    float max_l = (L1 + L2) * 0.996f;
    float reach = hm_clampf(len, min_l, max_l);
    hm_vec3 u = (len > 1e-4f) ? hm_v3_scale(d, 1.0f / len) : hm_v3(0.0f, -1.0f, 0.0f);
    hm_vec3 w = hm_v3_sub(bend_hint, hm_v3_scale(u, hm_v3_dot(bend_hint, u)));
    if (hm_v3_len(w) < 1e-4f) w = hm_v3(0.0f, 0.0f, 1.0f);
    w = hm_v3_norm(w);
    float cos_a = hm_clampf((L1 * L1 + reach * reach - L2 * L2) / fmaxf(2.0f * L1 * reach, 1e-4f), -1.0f, 1.0f);
    float sin_a = sqrtf(fmaxf(0.0f, 1.0f - cos_a * cos_a));
    return hm_v3_add(top, hm_v3_add(hm_v3_scale(u, cos_a * L1), hm_v3_scale(w, sin_a * L1)));
}

/* Exact `lifeAt(t)` from `src/figures/alpine.ts` L486-494 */
typedef struct { float breath, look, shift, hand_l, hand_r; } hm_life;
static hm_life life_at(float t) {
    const float TAU = 6.2831853f;
    hm_life L;
    L.breath = sinf(TAU * 0.27f * t);
    L.look   = 0.30f * sinf(TAU * 0.071f * t + 0.6f)
             + 0.16f * sinf(TAU * 0.19f  * t + 2.1f)
             + 0.06f * sinf(TAU * 0.53f  * t + 4.0f);
    L.shift  = 0.70f * sinf(TAU * 0.11f  * t + 1.3f)
             + 0.30f * sinf(TAU * 0.29f  * t + 0.2f);
    L.hand_l = 0.60f * sinf(TAU * 0.37f  * t + 0.4f)
             + 0.40f * sinf(TAU * 0.83f  * t + 1.9f);
    L.hand_r = 0.60f * sinf(TAU * 0.41f  * t + 3.1f)
             + 0.40f * sinf(TAU * 0.77f  * t + 5.2f);
    return L;
}

/* Exact `strideAt(stride)` from `src/figures/alpine.ts` L477-480 */
static void stride_at(float stride, int *out_side, float *out_push, float *out_lift) {
    float s = stride - floorf(stride);
    float q = fmodf(s, 0.5f) / 0.5f;
    *out_side = (s < 0.5f) ? 1 : -1; /* +1 = left, -1 = right */
    *out_push = sinf((float)M_PI * fminf(1.0f, q / 0.75f));
    *out_lift = (q > 0.7f) ? sinf((float)M_PI * (q - 0.7f) / 0.3f) : 0.0f;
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
    if (!rg->active || dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;
    rg->time += dt;

    /* Progressive fall braking (`FALL_BRAKE` in `slope.ts` L5467) so falls don't slide endlessly */
    float fric_rate = hm_clampf(3.6f + fmaxf(0.0f, rg->time - 1.5f) * 2.2f, 3.6f, 10.0f);
    float air_drag  = hm_clampf(0.03f + fmaxf(0.0f, rg->time - 3.0f) * 0.8f, 0.03f, 2.0f);

    for (int i = 0; i < 8; i++) {
        rg->vel[i].y -= 9.81f * dt;
        float ad = expf(-air_drag * dt);
        rg->vel[i] = hm_v3_scale(rg->vel[i], ad);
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
            float drag = expf(-fric_rate * dt);
            rg->vel[i].x *= drag;
            rg->vel[i].z *= drag;
            rg->angvel[i] = hm_v3_scale(rg->angvel[i], expf(-4.6f * dt));
        }
    }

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

/* ---------------- Exact Browser Horse Pose (`horseRidePose` + `horseAirPose` + `horseWalk`) ---------------- */

typedef struct {
    float x, z, up, yaw, pitch, edge;
} hm_ski_pose;

typedef struct {
    float height, body_x, body_z, yaw, roll, pitch, arch, twist;
    float neck, neck_yaw, head, ears, tail, tail_yaw;
    hm_ski_pose ski_l, ski_r;
} hm_horse_pose;

static hm_horse_pose horse_rest_pose(void) {
    hm_horse_pose h;
    memset(&h, 0, sizeof(h));
    return h;
}

static hm_horse_pose horse_mix(hm_horse_pose a, hm_horse_pose b, float w) {
    hm_horse_pose o;
    o.height   = hm_lerpf(a.height,   b.height,   w);
    o.body_x   = hm_lerpf(a.body_x,   b.body_x,   w);
    o.body_z   = hm_lerpf(a.body_z,   b.body_z,   w);
    o.yaw      = hm_lerpf(a.yaw,      b.yaw,      w);
    o.roll     = hm_lerpf(a.roll,     b.roll,     w);
    o.pitch    = hm_lerpf(a.pitch,    b.pitch,    w);
    o.arch     = hm_lerpf(a.arch,     b.arch,     w);
    o.twist    = hm_lerpf(a.twist,    b.twist,    w);
    o.neck     = hm_lerpf(a.neck,     b.neck,     w);
    o.neck_yaw = hm_lerpf(a.neck_yaw, b.neck_yaw, w);
    o.head     = hm_lerpf(a.head,     b.head,     w);
    o.ears     = hm_lerpf(a.ears,     b.ears,     w);
    o.tail     = hm_lerpf(a.tail,     b.tail,     w);
    o.tail_yaw = hm_lerpf(a.tail_yaw, b.tail_yaw, w);
    o.ski_l.x     = hm_lerpf(a.ski_l.x,     b.ski_l.x,     w);
    o.ski_l.z     = hm_lerpf(a.ski_l.z,     b.ski_l.z,     w);
    o.ski_l.up    = hm_lerpf(a.ski_l.up,    b.ski_l.up,    w);
    o.ski_l.yaw   = hm_lerpf(a.ski_l.yaw,   b.ski_l.yaw,   w);
    o.ski_l.pitch = hm_lerpf(a.ski_l.pitch, b.ski_l.pitch, w);
    o.ski_l.edge  = hm_lerpf(a.ski_l.edge,  b.ski_l.edge,  w);
    o.ski_r.x     = hm_lerpf(a.ski_r.x,     b.ski_r.x,     w);
    o.ski_r.z     = hm_lerpf(a.ski_r.z,     b.ski_r.z,     w);
    o.ski_r.up    = hm_lerpf(a.ski_r.up,    b.ski_r.up,    w);
    o.ski_r.yaw   = hm_lerpf(a.ski_r.yaw,   b.ski_r.yaw,   w);
    o.ski_r.pitch = hm_lerpf(a.ski_r.pitch, b.ski_r.pitch, w);
    o.ski_r.edge  = hm_lerpf(a.ski_r.edge,  b.ski_r.edge,  w);
    return o;
}

/* Exact `horseRidePose` from `src/figures/horse.ts` L539-601 */
static hm_horse_pose eval_horse_ride_pose(const hm_anim_pose_in *p, bool plain_stance) {
    hm_horse_pose h = horse_rest_pose();
    float s = plain_stance ? 0.0f : p->lean_s;
    float ski = plain_stance ? 0.0f : p->ski_rel;
    float tuck = plain_stance ? 0.0f : p->tuck;
    float brake = plain_stance ? 0.0f : p->brake;
    float tall = plain_stance ? 0.0f : p->tall;
    float skid = plain_stance ? 0.0f : p->skid;
    float absorb = plain_stance ? 0.0f : p->absorb;
    float nod = plain_stance ? 0.0f : fmaxf(p->flick_l, p->flick_r);

    h.height   = -0.08f - 0.16f * fabsf(s);
    h.body_x   = 0.12f * s;
    h.roll     = -deg2rad(18.0f) * s;
    h.yaw      = 0.95f * ski;
    h.neck_yaw = 0.25f * s - 0.4f * ski;
    h.neck     = deg2rad(8.0f);
    h.head     = deg2rad(6.0f);
    h.tail     = 0.15f + 0.10f * fabsf(s);

    float deep = (s >= 0.0f ? 1.0f : -1.0f) * fmaxf(0.0f, fabsf(s) - 0.6f) * (1.0f - skid);
    h.height -= 0.12f * fabsf(deep);
    h.body_x += 0.16f * deep;
    h.roll   -= deg2rad(18.0f) * deep;

    float edge = -deg2rad(28.0f) * s * (1.0f - 0.4f * skid) - deg2rad(22.0f) * deep - deg2rad(22.0f) * brake;
    float sx = -0.08f * s - 0.10f * deep;
    h.ski_l = (hm_ski_pose){ sx, 0.0f, 0.0f, ski, 0.0f, edge };
    h.ski_r = (hm_ski_pose){ sx, 0.0f, 0.0f, ski, 0.0f, edge };

    h.head += deg2rad(14.0f) * nod;
    h.neck += deg2rad(6.0f) * nod;

    /* Racehorse tuck */
    h.height -= 0.26f * tuck;
    h.pitch  += deg2rad(4.0f) * tuck;
    h.neck   += deg2rad(46.0f) * tuck;
    h.head   -= deg2rad(30.0f) * tuck;
    h.ears   += tuck;
    h.tail   += 0.70f * tuck;

    /* Standing tall */
    h.height += 0.04f * tall;
    h.neck   -= deg2rad(18.0f) * tall;
    h.head   += deg2rad(22.0f) * tall;
    h.tail   += 0.25f * tall;

    /* Reining horse sliding stop (braking & skidding) */
    float sit = fmaxf(brake, 0.35f * skid);
    h.pitch  -= deg2rad(6.0f) * sit;
    h.height -= 0.24f * sit;
    h.body_z -= 0.06f * sit;
    h.arch   += deg2rad(6.0f) * sit;
    h.neck   -= deg2rad(12.0f) * sit;
    h.head   += deg2rad(10.0f) * sit;
    h.tail   += 0.30f * sit;
    h.ears   += 0.30f * sit;

    /* Sunk into landing */
    h.height -= 0.20f * absorb;
    h.neck   += deg2rad(10.0f) * absorb;
    h.head   += deg2rad(6.0f) * absorb;
    h.arch   += deg2rad(7.0f) * absorb;
    h.twist  += 0.14f * s * (1.0f - tuck);

    if (plain_stance) return h;

    /* A hard landing deeper still; pressed down by a fast carve, light between two; and saving a landing, thrown to one side and up again */
    h.height -= 0.16f * fmaxf(0.0f, absorb - 0.75f) + 0.06f * p->load;
    h.neck   += deg2rad(5.0f) * p->load;
    if (p->save > 0.005f) {
        float save = p->save, sway = p->sway * save, sat = p->sat * save;
        hm_ski_pose *high = (sway > 0.0f) ? &h.ski_r : &h.ski_l;
        h.height   -= 0.08f * save;
        h.roll     -= deg2rad(13.0f) * sway;
        h.body_x   += 0.09f * sway;
        h.pitch    -= deg2rad(6.0f) * sat;
        h.neck     -= deg2rad(24.0f) * save;
        h.head     += deg2rad(16.0f) * save;
        h.neck_yaw -= 0.30f * sway;
        h.ears     += 0.70f * save;
        h.tail     += 0.50f * save;
        h.tail_yaw -= 0.50f * sway;
        high->up    += 0.13f * fabsf(sway);
        high->pitch -= deg2rad(6.0f) * fabsf(sway);
        h.ski_l.x += 0.06f * save;
        h.ski_r.x -= 0.06f * save;
    }

    /* Life movements (`lifeAt`) */
    hm_life L = life_at(p->time_sec);
    float easy = 1.0f - tuck;
    h.neck     += deg2rad(2.5f) * L.breath * easy;
    h.head     += deg2rad(3.0f) * sinf(6.2831853f * 0.6f * p->time_sec) * easy;
    h.neck_yaw += 0.20f * L.look * easy;
    h.tail_yaw += (0.22f * sinf(6.2831853f * 0.45f * p->time_sec)
                 + 0.10f * sinf(6.2831853f * 1.3f * p->time_sec + 2.0f)) * (1.0f - 0.6f * tuck);
    h.body_x   += 0.015f * L.shift * easy;
    h.roll     += deg2rad(1.5f) * L.shift * easy;

    /* Terrain undulation knee flex & switch look-back */
    h.height   -= 0.07f * p->flex;
    h.neck     += deg2rad(5.0f) * p->flex;
    h.neck_yaw += 0.70f * p->back;
    h.head     -= deg2rad(6.0f) * p->back;
    h.ears     += 0.30f * p->back;

    /* Nose / tail butter press */
    if (p->press > 0.0f) {
        h.neck   += deg2rad(20.0f) * p->press;
        h.head   -= deg2rad(8.0f)  * p->press;
        h.body_z += 0.08f * p->press;
        h.tail   += 0.40f * p->press;
    } else if (p->press < 0.0f) {
        float q = -p->press;
        h.height -= 0.18f * q;
        h.body_z -= 0.08f * q;
        h.arch   += deg2rad(5.0f) * q;
        h.neck   -= deg2rad(14.0f) * q;
        h.head   += deg2rad(10.0f) * q;
        h.tail   += 0.30f * q;
    }

    /* Skating V-stride (`horse.ts` L587-594) */
    if (p->skate > 0.005f) {
        int side = 1; float out = 0.0f, lift = 0.0f;
        stride_at(p->stride, &side, &out, &lift);
        float sk = p->skate, sgn = (float)side;
        h.ski_l.x += 0.13f * sk; h.ski_l.yaw += deg2rad(8.0f) * sk;
        h.ski_r.x -= 0.13f * sk; h.ski_r.yaw -= deg2rad(8.0f) * sk;
        hm_ski_pose *f = (side > 0) ? &h.ski_l : &h.ski_r;
        f->x    += sgn * 0.18f * out * sk;
        f->z    -= 0.08f * out * sk;
        f->up   += 0.10f * lift * sk;
        f->yaw  += sgn * deg2rad(5.0f) * out * sk;
        f->edge += sgn * deg2rad(18.0f) * out * sk;
        h.height -= 0.06f * sk;
        h.body_x -= sgn * 0.08f * (0.4f + 0.6f * out) * sk;
        h.roll   -= sgn * deg2rad(5.0f) * out * sk;
        h.neck   += deg2rad(7.0f) * out * sk;
        h.head   -= deg2rad(4.0f) * out * sk;
    }

    /* Wound up for a spin */
    h.neck_yaw -= 0.40f * p->wind;
    h.twist    -= 0.16f * p->wind;
    h.height   -= 0.04f * fabsf(p->wind);
    h.arch     += deg2rad(5.0f) * p->flex;

    /* Springing off kicker lip (`pop`) */
    if (p->pop > 0.001f) {
        h.height += (0.10f - h.height) * p->pop;
        h.neck   += (deg2rad(-10.0f) - deg2rad(18.0f) * tall - h.neck) * p->pop;
        h.head   += (deg2rad(10.0f) - h.head) * p->pop;
        h.ears   *= (1.0f - p->pop);
        h.pitch  += (deg2rad(-4.0f) - h.pitch) * p->pop;
    }
    return h;
}

/* Exact `horseAirPose` from `src/figures/horse.ts` L615-696 */
static hm_horse_pose eval_horse_air_pose(const hm_anim_pose_in *p) {
    float pop = p->air_pop, lead = hm_clampf(p->air_lead, -1.0f, 1.0f);
    float spot = p->air_spot, layout = p->air_layout, spread = p->air_spread, reach = p->air_reach;
    float whip = p->air_mute - p->air_tail, whip_w = fabsf(whip), side = (whip >= 0.0f) ? 1.0f : -1.0f;

    hm_horse_pose stance = eval_horse_ride_pose(p, true);
    hm_horse_pose tucked = stance;
    float draw = 0.44f + 0.12f * p->air_tuck - 0.16f * p->air_wrap;
    tucked.height -= 0.02f;
    tucked.ski_l.up += draw; tucked.ski_l.pitch -= deg2rad(6.0f);
    tucked.ski_r.up += draw; tucked.ski_r.pitch -= deg2rad(6.0f);
    tucked.arch += deg2rad(8.0f);
    tucked.neck += deg2rad(22.0f) + deg2rad(10.0f) * p->air_wrap;
    tucked.head += deg2rad(14.0f);
    tucked.tail = 0.55f;
    tucked.ears = 0.20f;

    /* Going round a flip, drawn up smaller, the chin in; the front flip's throw, the neck and head thrown down */
    tucked.ski_l.up += 0.10f * p->air_ball; tucked.ski_r.up += 0.10f * p->air_ball;
    tucked.neck += deg2rad(16.0f) * p->air_ball + deg2rad(34.0f) * p->air_dive;
    tucked.head += deg2rad(16.0f) * p->air_ball + deg2rad(12.0f) * p->air_dive;
    tucked.arch += deg2rad(5.0f) * p->air_ball;

    if (p->air_throw > 0.001f) {
        tucked.neck -= deg2rad(40.0f) * p->air_throw;
        tucked.head -= deg2rad(30.0f) * p->air_throw;
        tucked.tail += 0.30f * p->air_throw;
        tucked.arch -= deg2rad(6.0f) * p->air_throw;
    }

    hm_horse_pose flight = stance;
    flight.height = 0.0f; flight.neck = deg2rad(24.0f); flight.head = deg2rad(-30.0f);
    flight.ears = 1.0f; flight.tail = 1.0f; flight.arch = deg2rad(-5.0f);
    flight.ski_l.yaw =  deg2rad(5.0f); flight.ski_l.x =  0.03f; flight.ski_l.up = 0.0f; flight.ski_l.pitch = 0.0f;
    flight.ski_r.yaw = -deg2rad(5.0f); flight.ski_r.x = -0.03f; flight.ski_r.up = 0.0f; flight.ski_r.pitch = 0.0f;

    hm_horse_pose a = horse_mix(tucked, flight, p->air_flight);

    if (layout > 0.001f) {
        hm_horse_pose out = stance;
        out.height = 0.04f; out.neck = deg2rad(-6.0f); out.head = deg2rad(-24.0f);
        out.ears = 0.8f; out.tail = 1.0f; out.arch = deg2rad(-10.0f);
        out.ski_l.up = 0.06f; out.ski_r.up = 0.06f;
        a = horse_mix(a, out, layout);
    }

    if (spread > 0.001f) {
        hm_horse_pose wide = stance;
        wide.height = 0.02f; wide.neck = deg2rad(-8.0f); wide.head = deg2rad(-10.0f);
        wide.ears = 0.0f; wide.tail = 1.0f; wide.arch = deg2rad(-4.0f);
        wide.ski_l = (hm_ski_pose){  0.34f, 0.0f, 0.22f,  deg2rad(6.0f), 0.0f, -deg2rad(34.0f) };
        wide.ski_r = (hm_ski_pose){ -0.34f, 0.0f, 0.22f, -deg2rad(6.0f), 0.0f,  deg2rad(34.0f) };
        a = horse_mix(a, wide, spread);
    }

    /* A flying gallop, for a skier's daffy, and a levade, for its truck driver */
    if (p->air_daffy > 0.001f) {
        hm_horse_pose gallop = stance;
        gallop.height = -0.02f; gallop.neck = deg2rad(12.0f); gallop.head = deg2rad(-20.0f);
        gallop.ears = 0.5f; gallop.tail = 1.0f; gallop.arch = deg2rad(-7.0f); gallop.pitch = deg2rad(-4.0f);
        gallop.ski_l.z =  0.48f; gallop.ski_l.up = 0.30f; gallop.ski_l.pitch = deg2rad(-24.0f);
        gallop.ski_r.z = -0.48f; gallop.ski_r.up = 0.30f; gallop.ski_r.pitch = deg2rad(24.0f);
        a = horse_mix(a, gallop, p->air_daffy);
    }
    if (p->air_truck > 0.001f) {
        hm_horse_pose levade = stance;
        levade.height = 0.06f; levade.body_z = -0.16f; levade.pitch = deg2rad(-42.0f); levade.neck = deg2rad(20.0f);
        levade.head = deg2rad(26.0f); levade.ears = 0.0f; levade.tail = 0.7f; levade.arch = deg2rad(6.0f);
        levade.ski_l.up = 0.40f; levade.ski_l.pitch = deg2rad(-40.0f);
        levade.ski_r.up = 0.40f; levade.ski_r.pitch = deg2rad(-40.0f);
        a = horse_mix(a, levade, p->air_truck);
    }

    if (p->air_wrap > 0.001f) {
        float fling = p->air_wrap * (1.0f - p->air_open) * (1.0f - spread);
        a.ski_l.x += 0.24f * fling; a.ski_l.edge -= deg2rad(22.0f) * fling; a.ski_l.up += 0.06f * fling; a.ski_l.yaw += deg2rad(5.0f) * fling;
        a.ski_r.x -= 0.24f * fling; a.ski_r.edge += deg2rad(22.0f) * fling; a.ski_r.up += 0.06f * fling; a.ski_r.yaw -= deg2rad(5.0f) * fling;
        a.tail += 0.30f * fling; a.ears += 0.40f * fling;
    }

    if (whip_w > 0.001f) {
        a.ski_l.x += 0.42f * side * whip_w; a.ski_l.yaw += deg2rad(36.0f) * side * whip_w; a.ski_l.edge -= deg2rad(20.0f) * side * whip_w; a.ski_l.up += 0.10f * whip_w;
        a.ski_r.x += 0.42f * side * whip_w; a.ski_r.yaw += deg2rad(36.0f) * side * whip_w; a.ski_r.edge -= deg2rad(20.0f) * side * whip_w; a.ski_r.up += 0.10f * whip_w;
        a.roll     -= deg2rad(24.0f) * side * whip_w;
        a.yaw      -= deg2rad(10.0f) * side * whip_w;
        a.neck_yaw -= 0.50f * side * whip_w;
        a.tail_yaw += 0.60f * side * whip_w;
        a.tail     += 0.30f * whip_w;
    }

    if (pop > 0.001f) {
        hm_horse_pose sprung = stance;
        sprung.height = 0.10f; sprung.neck = deg2rad(-10.0f) - deg2rad(18.0f) * p->air_set;
        sprung.head = deg2rad(10.0f); sprung.ears = 0.0f; sprung.tail = 0.5f;
        sprung.pitch = deg2rad(-4.0f); sprung.arch = deg2rad(-4.0f);
        a = horse_mix(a, sprung, pop);
    }

    hm_horse_pose land = stance;
    land.height += 0.08f * reach;
    land.neck   -= deg2rad(8.0f) * reach;
    land.head   += deg2rad(6.0f) * reach;
    a = horse_mix(a, land, p->air_open);

    float held = 1.0f - p->air_open;
    a.neck_yaw += 0.70f * lead * held;
    a.twist    += 0.25f * lead * held;
    a.head     -= deg2rad(30.0f) * spot * held;
    a.neck     -= deg2rad(14.0f) * spot * held;
    a.ski_l.yaw += p->ski_rel;
    a.ski_r.yaw += p->ski_rel;
    a.yaw       += 0.95f * p->ski_rel;
    return a;
}

static hm_mat4 make_ski_mat(float base_x, float base_z, hm_ski_pose sp) {
    /* Pivot around binding center `(base_x, 0.02, base_z)` with yaw -> pitch -> edge + offset `(x, up, z)` */
    return mat_pivot_yxz(base_x, 0.02f, base_z, sp.pitch, sp.yaw, sp.edge, sp.x, sp.up, sp.z);
}

/* ---------------- Main 32-Bone Evaluation (`hm_anim_eval`) ---------------- */

void hm_anim_eval(hm_anim_state *a, const hm_anim_pose_in *p) {
    for (int i = 0; i < HM_MAX_BONES; i++) a->bones[i] = hm_mat4_identity();
    a->grab_style = p->grab;
    if (a->swing_timer > 0.0f) a->swing_timer = fmaxf(0.0f, a->swing_timer - p->dt * 2.8f);
    if (a->recoil > 0.0f)      a->recoil      = fmaxf(0.0f, a->recoil - p->dt * 8.0f);

    float want_sw = p->riding_switch ? 1.0f : 0.0f;
    a->switch_blend += (want_sw - a->switch_blend) * (1.0f - expf(-3.0f * p->dt));

    /* Advance locomotion cadence for on-foot walk/jog/trot */
    float foot_cad = p->on_foot ? (p->speed < 2.1f ? (0.75f + 0.18f * fabsf(p->speed)) : 1.35f) : 1.0f;
    float walk_cad = p->on_foot ? hm_clampf(fabsf(p->speed) * 1.45f, 0.0f, 9.0f) : 0.0f;
    a->stride_phase += (p->on_foot ? walk_cad : foot_cad) * p->dt;

    /* -------------------- CASE 1: MULTI-BODY PHYSICS RAGDOLL -------------------- */
    if (a->ragdoll.active) {
        const hm_ragdoll *rg = &a->ragdoll;
        float t = rg->time;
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
        a->bones[HM_BONE_SKI_L]   = a->bones[HM_BONE_CALF_L];
        a->bones[HM_BONE_SKI_R]   = a->bones[HM_BONE_CALF_R];
        hm_mat4 hbar = mat_pivot_rot(0, 1.25f, 0, sinf(rg->rot[7].x) * 0.25f, 0, 1.25f, 0, -0.65f, 0);
        for (int b = HM_BONE_H_SKIS; b <= HM_BONE_H_SKI_R; b++) a->bones[b] = hbar;
        return;
    }

    /* ==================== CASE 2: ARTICULATED ALPINE HORSE (`horse.ts` + 2-BONE LEG IK) ==================== */
    /* Evaluate horse BEFORE mounted rider so mounted rider sits directly on `HM_BONE_H_BARREL`! */
    hm_mat4 horse_barrel = hm_mat4_identity();
    {
        hm_horse_pose hp = p->airborne ? eval_horse_air_pose(p) : eval_horse_ride_pose(p, false);

        /* On foot: bare-hoof 4-beat walk -> 2-beat trot (`slopeFoot.ts`) */
        float h_drop = hp.height;
        float h_pitch = hp.pitch;
        float h_roll  = hp.roll;
        float h_yaw   = hp.yaw;
        float h_bx    = hp.body_x;
        float h_bz    = hp.body_z;
        float h_neck  = hp.neck + hp.arch * 0.5f; /* (the barrel is one bone here: its arch and its twist are the neck's) */
        float h_nyaw  = hp.neck_yaw + hp.twist * 0.5f;
        float h_head  = hp.head;
        float h_tail  = hp.tail;
        float h_tyaw  = hp.tail_yaw;

        if (p->on_foot) {
            float s_abs = fabsf(p->speed);
            float move_w = smooth01(s_abs / 0.45f);
            float trot_w = smooth01((s_abs - 1.8f) / 0.35f);
            float ph = p->time_sec * foot_cad;
            float bob = hm_lerpf(0.025f, 0.06f, trot_w);
            float nod = hm_lerpf(deg2rad(4.0f), deg2rad(1.5f), trot_w);
            h_drop  = -0.02f - bob * move_w * (0.5f + 0.5f * cosf(4.0f * (float)M_PI * ph));
            h_pitch = 0.0f;
            h_roll  = -hm_clampf(p->foot_turn, -1.0f, 1.0f) * deg2rad(3.0f) * smooth01(s_abs / 1.5f);
            h_yaw   = 0.0f; h_bx = 0.0f; h_bz = 0.0f;
            h_neck  = deg2rad(6.0f) + nod * move_w * sinf(4.0f * (float)M_PI * ph + 1.2f);
            h_head  = deg2rad(4.0f) - 0.5f * nod * move_w * sinf(4.0f * (float)M_PI * ph + 1.2f);
            h_nyaw  = hm_clampf(p->foot_turn, -1.0f, 1.0f) * 0.35f;
            h_tail  = 0.18f + 0.05f * sinf(p->time_sec * 2.1f);
            h_tyaw  = 0.25f * sinf(p->time_sec * 1.7f) + 0.10f * sinf(p->time_sec * 4.3f);
        }

        /* The neck, the head and the tail come after the pose on springs, a little late and a little past it (`loosely`) */
        {
            static const float W[5] = { 13.0f, 10.0f, 15.0f, 8.0f, 7.0f }, D[5] = { 0.55f, 0.60f, 0.50f, 0.32f, 0.30f };
            float *want[5] = { &h_neck, &h_nyaw, &h_head, &h_tail, &h_tyaw };
            bool fresh = !a->loose_on || p->dt > 0.25f;
            int steps = (int)ceilf(p->dt / 0.008f);
            for (int k = 0; k < 5; k++) {
                if (fresh) { a->loose[k] = *want[k]; a->loose_v[k] = 0.0f; }
                for (int i = 0; !fresh && i < steps; i++) {
                    float h = p->dt / (float)steps;
                    a->loose_v[k] += ((*want[k] - a->loose[k]) * W[k] * W[k] - 2.0f * D[k] * W[k] * a->loose_v[k]) * h;
                    a->loose[k] += a->loose_v[k] * h;
                }
                *want[k] = a->loose[k];
            }
            a->loose_on = true;
        }

        horse_barrel = mat_pivot_yzx(0.0f, 1.22f, 0.0f, h_pitch, h_yaw, h_roll, h_bx, h_drop, h_bz);
        hm_mat4 h_neck_m = hm_mat4_mul(horse_barrel, mat_pivot_yzx(0.0f, 1.38f, 0.62f, h_neck, h_nyaw, 0.0f, 0, 0, 0));
        hm_mat4 h_head_m = hm_mat4_mul(h_neck_m,     mat_pivot_yzx(0.0f, 2.00f, 1.12f, h_head, 0.0f,   0.0f, 0, 0, 0));
        hm_mat4 h_tail_m = hm_mat4_mul(horse_barrel, mat_pivot_yzx(0.0f, 1.44f, -0.84f, h_tail * 1.1f, h_tyaw, 0.0f, 0, 0, 0));

        /* Separate Left & Right Horse Skis (`HM_BONE_H_SKI_L`, `HM_BONE_H_SKI_R`) */
        hm_mat4 h_ski_l = make_ski_mat( 0.17f, 0.065f, hp.ski_l);
        hm_mat4 h_ski_r = make_ski_mat(-0.17f, 0.065f, hp.ski_r);

        a->bones[HM_BONE_H_SKIS]   = hm_mat4_identity();
        a->bones[HM_BONE_H_SKI_L]  = h_ski_l;
        a->bones[HM_BONE_H_SKI_R]  = h_ski_r;
        a->bones[HM_BONE_H_BARREL] = horse_barrel;
        a->bones[HM_BONE_H_NECK]   = h_neck_m;
        a->bones[HM_BONE_H_HEAD]   = h_head_m;
        a->bones[HM_BONE_H_TAIL]   = h_tail_m;

        /* 2-Bone Analytical Leg IK: keeps all 4 hooves LOCKED into the ski bindings (or stepping on bare hooves on foot)! */
        hm_vec3 body_fwd  = hm_v3_norm(mat_mul_dir(horse_barrel, hm_v3(0.0f, 0.0f, 1.0f)));
        hm_vec3 body_side = hm_v3_norm(mat_mul_dir(horse_barrel, hm_v3(1.0f, 0.0f, 0.0f)));

        for (int side_i = 0; side_i < 2; side_i++) {
            float sf = (side_i == 0) ? 1.0f : -1.0f; /* 0=Left (+X), 1=Right (-X) */
            hm_mat4 ski_m = (side_i == 0) ? h_ski_l : h_ski_r;
            hm_vec3 ski_side = hm_v3_norm(mat_mul_dir(ski_m, hm_v3(1.0f, 0.0f, 0.0f)));

            /* Rest coordinates matching `hm_models.c` L1031-1208 */
            hm_vec3 f_top_r  = hm_v3(0.20f * sf, 1.18f,  0.73f);
            hm_vec3 f_mid_r  = hm_v3(0.17f * sf, 0.52f,  0.59f);
            hm_vec3 f_hoof_r = hm_v3(0.15f * sf, 0.03f,  0.68f);
            hm_vec3 h_top_r  = hm_v3(0.22f * sf, 1.22f, -0.58f);
            hm_vec3 h_mid_r  = hm_v3(0.16f * sf, 0.56f, -0.70f);
            hm_vec3 h_hoof_r = hm_v3(0.15f * sf, 0.03f, -0.55f);

            hm_vec3 f_top_d  = mat_mul_pt(horse_barrel, f_top_r);
            hm_vec3 h_top_d  = mat_mul_pt(horse_barrel, h_top_r);
            hm_vec3 f_hoof_d = mat_mul_pt(ski_m, f_hoof_r);
            hm_vec3 h_hoof_d = mat_mul_pt(ski_m, h_hoof_r);

            if (p->on_foot) {
                /* Bare-hoof walk / trot trajectory (`slopeFoot.ts` L60-83) */
                float s_abs = fabsf(p->speed);
                float stride_len = hm_clampf(s_abs / fmaxf(foot_cad, 0.5f), 0.0f, 1.8f);
                float move_w = smooth01(stride_len / 0.9f);
                float trot_w = smooth01((s_abs - 1.8f) / 0.35f);
                float ph = p->time_sec * foot_cad;
                float f_off = hm_lerpf(side_i == 0 ? 0.25f : 0.75f, side_i == 0 ? 0.00f : 0.50f, trot_w);
                float h_off = hm_lerpf(side_i == 0 ? 0.00f : 0.50f, side_i == 0 ? 0.50f : 0.00f, trot_w);
                float duty  = hm_lerpf(0.64f, 0.45f, trot_w);
                float lift  = hm_lerpf(0.17f, 0.24f, trot_w);
                float qf = ph - f_off; qf -= floorf(qf);
                float qh = ph - h_off; qh -= floorf(qh);
                float fz = (qf < duty) ? (stride_len * (0.5f - qf / duty)) : (stride_len * (-0.5f + smooth01((qf - duty) / (1.0f - duty))));
                float fy = (qf < duty) ? 0.0f : (lift * sinf((float)M_PI * (qf - duty) / (1.0f - duty)) * move_w);
                float hz = (qh < duty) ? (stride_len * (0.5f - qh / duty)) : (stride_len * (-0.5f + smooth01((qh - duty) / (1.0f - duty))));
                float hy = (qh < duty) ? 0.0f : (lift * 0.8f * sinf((float)M_PI * (qh - duty) / (1.0f - duty)) * move_w);
                f_hoof_d = hm_v3(f_hoof_r.x, f_hoof_r.y + fy, f_hoof_r.z + fz);
                h_hoof_d = hm_v3(h_hoof_r.x, h_hoof_r.y + hy, h_hoof_r.z + hz);
                ski_side = body_side;
            }

            float f_L1 = hm_v3_len(hm_v3_sub(f_mid_r, f_top_r));
            float f_L2 = hm_v3_len(hm_v3_sub(f_hoof_r, f_mid_r));
            /* Foreleg carpus (knee) bends forward (`horse.ts` L376), hindleg hock bends backward */
            hm_vec3 f_bend = body_fwd;
            hm_vec3 f_mid_d = solve_2bone_ik(f_top_d, f_hoof_d, f_L1, f_L2, f_bend);

            float h_L1 = hm_v3_len(hm_v3_sub(h_mid_r, h_top_r));
            float h_L2 = hm_v3_len(hm_v3_sub(h_hoof_r, h_mid_r));
            hm_vec3 h_bend = hm_v3_scale(body_fwd, -1.0f); /* hock always points backward */
            hm_vec3 h_mid_d = solve_2bone_ik(h_top_d, h_hoof_d, h_L1, h_L2, h_bend);

            hm_vec3 rest_x = hm_v3(1.0f, 0.0f, 0.0f);
            int b_fu = (side_i == 0) ? HM_BONE_H_FORE_UL : HM_BONE_H_FORE_UR;
            int b_fl = (side_i == 0) ? HM_BONE_H_FORE_LL : HM_BONE_H_FORE_LR;
            int b_hu = (side_i == 0) ? HM_BONE_H_HIND_UL : HM_BONE_H_HIND_UR;
            int b_hl = (side_i == 0) ? HM_BONE_H_HIND_LL : HM_BONE_H_HIND_LR;

            a->bones[b_fu] = mat_bone_align(f_top_r, f_mid_r,  rest_x, f_top_d, f_mid_d,  body_side);
            a->bones[b_fl] = mat_bone_align(f_mid_r, f_hoof_r, rest_x, f_mid_d, f_hoof_d, ski_side);
            a->bones[b_hu] = mat_bone_align(h_top_r, h_mid_r,  rest_x, h_top_d, h_mid_d,  body_side);
            a->bones[b_hl] = mat_bone_align(h_mid_r, h_hoof_r, rest_x, h_mid_d, h_hoof_d, ski_side);
        }
    }

    /* ==================== CASE 3: HUMAN SKELETON (ON FOOT / MOUNTED RIDER / SOLO SKIER) ==================== */
    if (p->on_foot) {
        /* Browser `Walker` (`slopeFoot.ts` + `gait.ts`): smooth Idle -> Walk (1.9) -> Jog (4.4) */
        float s_abs = fabsf(p->speed);
        float moving  = smooth01(s_abs / 0.35f);
        float running = smooth01((s_abs - 1.5f) / 2.2f);
        float s = sinf(a->stride_phase) * moving;
        float leg_amp = hm_lerpf(0.42f, 0.72f, running);
        float arm_amp = hm_lerpf(0.36f, 0.68f, running);
        float bob = fabsf(cosf(a->stride_phase)) * hm_lerpf(0.032f, 0.068f, running) * moving;
        float lean_fwd = hm_lerpf(0.04f, 0.14f, running) * moving;
        float slash = sinf(a->swing_timer * (float)M_PI);

        hm_mat4 pelv  = mat_pivot_yzx(0.0f, 0.90f, 0.0f, lean_fwd * 0.5f, -s * 0.11f, s * 0.05f, 0.0f, bob, 0.0f);
        hm_mat4 torso = hm_mat4_mul(pelv, mat_pivot_yzx(0.0f, 0.96f, 0.0f, lean_fwd + slash * 0.18f, s * 0.18f + slash * 0.45f, 0.0f, 0, 0, 0));
        a->bones[HM_BONE_PELVIS]  = pelv;
        a->bones[HM_BONE_TORSO]   = torso;
        a->bones[HM_BONE_HEAD]    = hm_mat4_mul(torso, mat_pivot_yzx(0.0f, 1.56f, 0.0f, -lean_fwd * 0.7f, -s * 0.08f, 0.0f, 0, 0, 0));
        a->bones[HM_BONE_THIGH_L] = hm_mat4_mul(pelv, mat_pivot_rot( 0.11f, 0.90f, 0.0f, -s * leg_amp, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_CALF_L]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_L], mat_pivot_rot( 0.11f, 0.48f, 0.0f, fmaxf(0.0f,  s) * hm_lerpf(0.55f, 1.05f, running), 0, 0, 0, 0, 0));
        a->bones[HM_BONE_THIGH_R] = hm_mat4_mul(pelv, mat_pivot_rot(-0.11f, 0.90f, 0.0f,  s * leg_amp, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_CALF_R]  = hm_mat4_mul(a->bones[HM_BONE_THIGH_R], mat_pivot_rot(-0.11f, 0.48f, 0.0f, fmaxf(0.0f, -s) * hm_lerpf(0.55f, 1.05f, running), 0, 0, 0, 0, 0));
        float elb_bend = hm_lerpf(-0.22f, -0.82f, running) * moving;
        a->bones[HM_BONE_UARM_L]  = hm_mat4_mul(torso, mat_pivot_rot( 0.21f, 1.42f, 0.0f,  s * arm_amp, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_FARM_L]  = hm_mat4_mul(a->bones[HM_BONE_UARM_L], mat_pivot_rot( 0.28f, 1.12f, 0.04f, elb_bend, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_UARM_R]  = hm_mat4_mul(torso, mat_pivot_rot(-0.21f, 1.42f, 0.0f, -s * arm_amp - slash * 1.45f, slash * 0.35f, 0, 0, 0, 0));
        a->bones[HM_BONE_FARM_R]  = hm_mat4_mul(a->bones[HM_BONE_UARM_R], mat_pivot_rot(-0.28f, 1.12f, 0.08f, elb_bend - slash * 0.4f, 0, 0, 0, 0, 0));
        return;
    }

    /* Shared armed-weapon upper-body override (`Rider.hold` / `Rider.point` / `Rider.slash` in `alpine.ts`) */
    float arm_l_rx = 0.0f, arm_l_ry = 0.0f, arm_l_rz = 0.0f;
    float arm_r_rx = 0.0f, arm_r_ry = 0.0f, arm_r_rz = 0.0f;
    float farm_l_rx = 0.0f, farm_r_rx = 0.0f;
    float torso_aim_yaw = 0.0f, torso_aim_lean = 0.0f;

    if (p->mounted) {
        /* ==================== MOUNTED RIDER (`saddlePose` in `src/figures/horse.ts` L708-771) ==================== */
        /* Rider is parented directly to `horse_barrel` so they move with the horse's carve, tuck, stop & jumps! */
        const float y_base = 0.56f;
        float s     = p->airborne ? 0.0f : p->lean_s;
        float tuck  = p->airborne ? p->air_tuck : p->tuck;
        float tall  = p->airborne ? 0.0f : p->tall;
        float brake = p->airborne ? 0.0f : p->brake;
        float crouch = fmaxf(tuck, p->airborne ? fmaxf(p->air_flight, fmaxf(0.7f * p->air_ball, 0.8f * p->air_dive)) : 0.0f);
        float superman = p->airborne ? fmaxf(p->air_mute, p->air_tail) : 0.0f;
        float spread   = p->airborne ? p->air_spread : 0.0f;
        float layout   = p->airborne ? p->air_layout : 0.0f;
        float th       = p->airborne ? p->air_throw  : 0.0f;
        float wr       = p->airborne ? p->air_wrap   : 0.0f;
        float open     = p->airborne ? p->air_open   : 0.0f;
        float pop      = p->airborne ? p->air_pop    : p->pop;
        float lead     = p->airborne ? hm_clampf(p->air_lead, -1.0f, 1.0f) * (1.0f - open) : 0.0f;
        float spot     = p->airborne ? p->air_spot * (1.0f - open) : 0.0f;

        /* `GLB_POSE_MOUNTED` already bakes ~11 deg forward saddle lean, so keep crouch deltas calibrated to browser `saddlePose` */
        float hips_dy = 0.10f * crouch + 0.24f * superman + 0.06f * pop - 0.06f * p->absorb;
        float hips_dz = -0.06f * crouch - 0.30f * superman;
        float pelv_rx = deg2rad(26.0f) * crouch - deg2rad(6.0f) * tall - deg2rad(10.0f) * brake + deg2rad(72.0f) * superman;
        float chest_rz = deg2rad(8.0f) * s;
        float chest_rx = deg2rad(40.0f) * crouch - deg2rad(14.0f) * tall - deg2rad(18.0f) * brake
                       - deg2rad(20.0f) * th - deg2rad(30.0f) * layout - deg2rad(8.0f) * spread
                       + deg2rad(12.0f) * superman + deg2rad(14.0f) * p->press + deg2rad(6.0f) * pop + deg2rad(8.0f) * p->absorb;
        float chest_ry = 0.35f * p->back + 0.25f * lead - (p->airborne ? 0.0f : 0.40f * p->wind);
        float head_rx  = -deg2rad(38.0f) * crouch - deg2rad(26.0f) * th - deg2rad(10.0f) * layout
                       - deg2rad(12.0f) * spread - deg2rad(36.0f) * superman - deg2rad(24.0f) * spot;
        float head_ry  = 0.90f * p->back + 0.50f * lead;

        if (!p->airborne) {
            hm_life L = life_at(p->time_sec + 7.0f);
            float easy = 1.0f - crouch;
            chest_rx += deg2rad(1.5f) * L.breath;
            head_ry  += 0.50f * L.look * easy;
            chest_ry += 0.10f * L.look * easy;
            arm_l_rx += deg2rad(4.0f) * L.hand_l * easy;
            arm_r_rx += deg2rad(4.0f) * L.hand_r * easy;
        }

        /* Unarmed arms: jockey crouch, backflip throw, spin wrap, no-hander spread, superman pommel grip */
        arm_l_rx += -deg2rad(18.0f) * p->flick_l - deg2rad(35.0f) * crouch + deg2rad(10.0f) * tall
                  - deg2rad(110.0f) * th - deg2rad(26.0f) * layout - deg2rad(24.0f) * spread - deg2rad(60.0f) * superman;
        arm_r_rx += -deg2rad(18.0f) * p->flick_r - deg2rad(35.0f) * crouch + deg2rad(10.0f) * tall
                  - deg2rad(110.0f) * th - deg2rad(26.0f) * layout - deg2rad(24.0f) * spread - deg2rad(60.0f) * superman;
        float arm_out = deg2rad(14.0f) * brake + deg2rad(22.0f) * fabsf(p->press) + deg2rad(30.0f) * th
                      + deg2rad(50.0f) * layout + deg2rad(66.0f) * spread - deg2rad(20.0f) * crouch - deg2rad(18.0f) * wr;
        arm_l_rz =  arm_out;
        arm_r_rz = -arm_out;
        farm_l_rx = -deg2rad(30.0f) * crouch - deg2rad(35.0f) * wr;
        farm_r_rx = -deg2rad(30.0f) * crouch - deg2rad(35.0f) * wr;

        /* A flying gallop or a levade: one arm flung up to salute, the other kept low on the reins; and an arm flung up saving a landing */
        float salute = p->airborne ? fmaxf(p->air_daffy, p->air_truck) : 0.0f;
        if (salute > 0.001f) {
            hips_dy  += 0.09f * p->air_daffy;
            chest_rx += deg2rad(16.0f) * p->air_truck + deg2rad(8.0f) * p->air_daffy;
            chest_ry -= deg2rad(10.0f) * salute;
            head_rx  -= deg2rad(8.0f) * salute;
            arm_r_rx  = hm_lerpf(arm_r_rx, -deg2rad(138.0f), salute);
            arm_r_rz  = hm_lerpf(arm_r_rz, -deg2rad(12.0f), salute);
            farm_r_rx = hm_lerpf(farm_r_rx, deg2rad(30.0f), salute);
        }
        if (!p->airborne && p->save > 0.005f) {
            float save = p->save, sway = p->sway * save;
            float high_l = fmaxf(0.0f, sway), high_r = fmaxf(0.0f, -sway);
            chest_rz += deg2rad(20.0f) * sway;
            chest_rx += deg2rad(10.0f) * save - deg2rad(14.0f) * p->sat * save;
            arm_l_rz += deg2rad(70.0f) * high_l + deg2rad(14.0f) * save;
            arm_r_rz -= deg2rad(70.0f) * high_r + deg2rad(14.0f) * save;
        }

        if (p->armed && !p->airborne) {
            float kick = p->recoil_kick * 0.14f + a->recoil * 0.10f;
            float ay = hm_clampf(p->aim_yaw_local, -0.95f, 0.95f);
            float ap = hm_clampf(p->aim_pitch, -0.55f, 0.50f);
            if (p->weapon_kind == 0) {
                if (p->swing_active) {
                    float k = hm_clampf(p->swing_phase, 0.0f, 1.0f);
                    static const float marks[5] = { 0.0f, 0.38f, 0.52f, 0.66f, 1.0f };
                    static const float t_yaw[5] = { 0.0f, 0.36f, 0.54f, 0.64f, 0.0f };
                    static const float t_ln[5]  = { 0.0f, 0.06f, 0.18f, 0.26f, 0.0f };
                    static const float r_rx[5]  = { -0.52f, -2.05f, -0.82f, 0.32f, -0.52f };
                    static const float r_ry[5]  = {  0.10f, -0.45f,  0.65f, 0.95f,  0.10f };
                    static const float r_rz[5]  = { -0.18f, -0.62f,  0.24f, 0.48f, -0.18f };
                    int seg = 3;
                    for (int si = 0; si < 4; si++) if (k < marks[si + 1]) { seg = si; break; }
                    float u = hm_clampf((k - marks[seg]) / fmaxf(marks[seg + 1] - marks[seg], 1e-4f), 0.0f, 1.0f);
                    float e = (seg == 1) ? powf(u, 1.7f) : ((seg == 2) ? (1.0f - powf(1.0f - u, 1.7f)) : (u * u * (3.0f - 2.0f * u)));
                    float mult = (p->swing_side > 0.0f) ? 1.0f : 1.32f;
                    torso_aim_yaw  = -p->swing_side * hm_lerpf(t_yaw[seg], t_yaw[seg + 1], e) * mult;
                    torso_aim_lean =  p->swing_side * hm_lerpf(t_ln[seg],  t_ln[seg + 1],  e);
                    arm_r_rx = hm_lerpf(r_rx[seg], r_rx[seg + 1], e);
                    arm_r_ry = p->swing_side * hm_lerpf(r_ry[seg], r_ry[seg + 1], e);
                    arm_r_rz = p->swing_side * hm_lerpf(r_rz[seg], r_rz[seg + 1], e);
                    arm_l_rx = arm_r_rx * 0.75f - 0.18f;
                    arm_l_ry = -0.45f + arm_r_ry * 0.4f;
                    arm_l_rz = -0.35f;
                } else {
                    torso_aim_yaw = -0.25f + ay * 0.45f;
                    arm_r_rx = -0.52f - ap * 0.4f; arm_r_ry = 0.12f; arm_r_rz = -0.18f;
                    arm_l_rx = -0.48f; arm_l_ry = -0.45f; arm_l_rz = -0.32f;
                }
            } else if (p->weapon_kind == 1) {
                torso_aim_yaw = ay * 0.55f;
                arm_r_rx = -1.32f - ap - kick; arm_r_ry = 0.24f + ay * 0.42f; arm_r_rz =  0.14f;
                arm_l_rx = -1.28f - ap - kick; arm_l_ry = -0.28f + ay * 0.42f; arm_l_rz = -0.22f;
                farm_r_rx = -0.05f; farm_l_rx = -0.08f;
            } else if (p->weapon_kind == 3) {
                torso_aim_yaw = -0.30f + ay * 0.50f;
                arm_r_rx = -0.55f - ap * 0.7f - kick; arm_r_ry = 0.10f + ay * 0.45f; arm_r_rz = -0.18f;
                arm_l_rx = -0.68f - ap * 0.7f;        arm_l_ry = -0.52f + ay * 0.45f; arm_l_rz = -0.30f;
                farm_r_rx = -0.28f; farm_l_rx = -0.35f;
            } else if (p->weapon_kind == 6) {
                torso_aim_yaw = -0.22f + ay * 0.50f;
                arm_r_rx = -1.48f - ap - kick * 1.4f; arm_r_ry = 0.08f + ay * 0.45f; arm_r_rz = -0.32f;
                arm_l_rx = -1.24f - ap - kick * 1.1f; arm_l_ry = -0.48f + ay * 0.45f; arm_l_rz = -0.22f;
                farm_r_rx = -0.35f; farm_l_rx = -0.30f;
            } else {
                torso_aim_yaw = -0.42f + ay * 0.52f;
                arm_r_rx = -1.04f - ap - kick;        arm_r_ry = 0.16f + ay * 0.45f; arm_r_rz = -0.36f;
                arm_l_rx = -0.96f - ap - kick * 0.7f; arm_l_ry = -0.56f + ay * 0.45f; arm_l_rz = -0.25f;
                farm_r_rx = -0.26f; farm_l_rx = -0.22f;
            }
        }

        hm_mat4 pelv  = hm_mat4_mul(horse_barrel, mat_pivot_yzx(0.0f, 0.96f + y_base, -0.05f, pelv_rx, 0.0f, 0.0f, 0.0f, hips_dy, hips_dz));
        hm_mat4 torso = hm_mat4_mul(pelv, mat_pivot_yzx(0.0f, 1.02f + y_base, -0.05f, chest_rx, chest_ry + torso_aim_yaw, chest_rz + torso_aim_lean, 0, 0, 0));
        hm_mat4 head  = hm_mat4_mul(torso, mat_pivot_yzx(0.0f, 1.56f + y_base, 0.05f, head_rx + (p->armed ? p->aim_pitch * 0.5f : 0.0f), head_ry + (p->armed ? -torso_aim_yaw * 0.35f : 0.0f), 0.0f, 0, 0, 0));

        a->bones[HM_BONE_PELVIS] = pelv;
        a->bones[HM_BONE_TORSO]  = torso;
        a->bones[HM_BONE_HEAD]   = head;
        a->bones[HM_BONE_UARM_L] = hm_mat4_mul(torso, mat_pivot_rot( 0.21f, 1.40f + y_base, 0.04f, arm_l_rx, arm_l_ry, arm_l_rz, 0, 0, 0));
        a->bones[HM_BONE_FARM_L] = hm_mat4_mul(a->bones[HM_BONE_UARM_L], mat_pivot_rot( 0.32f, 1.12f + y_base, 0.14f, farm_l_rx, 0, 0, 0, 0, 0));
        a->bones[HM_BONE_UARM_R] = hm_mat4_mul(torso, mat_pivot_rot(-0.21f, 1.40f + y_base, 0.04f, arm_r_rx, arm_r_ry, arm_r_rz, 0, 0, 0));
        a->bones[HM_BONE_FARM_R] = hm_mat4_mul(a->bones[HM_BONE_UARM_R], mat_pivot_rot(-0.32f, 1.12f + y_base, 0.14f, farm_r_rx, 0, 0, 0, 0, 0));

        /* Mounted legs: stay astride the barrel normally, kick wide in spread eagle, or stream flat back in Superman! */
        float leg_back = deg2rad(70.0f) * superman;
        float leg_out  = deg2rad(22.0f) * spread - deg2rad(16.0f) * superman;
        a->bones[HM_BONE_THIGH_L] = hm_mat4_mul(pelv, mat_pivot_rot( 0.16f, 0.90f + y_base, -0.05f, leg_back, 0.0f,  leg_out, 0, 0, 0));
        a->bones[HM_BONE_CALF_L]  = a->bones[HM_BONE_THIGH_L];
        a->bones[HM_BONE_THIGH_R] = hm_mat4_mul(pelv, mat_pivot_rot(-0.16f, 0.90f + y_base, -0.05f, leg_back, 0.0f, -leg_out, 0, 0, 0));
        a->bones[HM_BONE_CALF_R]  = a->bones[HM_BONE_THIGH_R];
        return;
    }

    /* ==================== SOLO ALPINE SKIER (`riderPose` + `airPose` in `src/figures/alpine.ts` + 2-BONE LEG IK) ==================== */
    float hips_dy = 0.0f, hips_dx = 0.0f, hips_dz = -0.04f;
    float pelv_ry = 0.0f, pelv_rz = 0.0f, pelv_rx = 0.0f;
    float chest_ry = 0.0f, chest_rz = 0.0f, chest_rx = 0.0f;
    float head_rx = 0.0f, head_ry = 0.0f;
    hm_ski_pose ski_l = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    hm_ski_pose ski_r = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };

    if (!p->airborne) {
        /* Exact `riderPose` (`src/figures/alpine.ts` L500-614) */
        float s = p->lean_s, ski = p->ski_rel, tuck = p->tuck, brake = p->brake, tall = p->tall;
        float skid = p->skid, absorb = p->absorb, sw = p->back;

        /* Base carving stance (`carvePose`; `GLB_POSE_SKIER` already bakes ~10 deg forward athletic lean) */
        hips_dy  = -0.05f * fabsf(s);
        pelv_ry  =  0.45f * ski;
        pelv_rz  = -deg2rad(11.0f) * s;
        pelv_rx  =  0.0f;
        chest_ry = -0.10f * ski;
        chest_rz =  deg2rad(7.0f) * s;
        chest_rx =  deg2rad(6.0f);
        head_ry  =  0.10f * ski;

        float base_edge = -deg2rad(32.0f) * s * (1.0f - 0.4f * skid) - deg2rad(48.0f) * brake;
        ski_l = (hm_ski_pose){ -0.30f * s,  0.07f * s, 0.0f, ski, 0.0f, base_edge };
        ski_r = (hm_ski_pose){ -0.30f * s, -0.07f * s, 0.0f, ski, 0.0f, base_edge };

        /* Riding switch: outside ski forward in turn (`alpine.ts` L507) */
        if (sw > 0.005f) {
            ski_l.z -= 0.16f * s * sw;
            ski_r.z += 0.16f * s * sw;
        }

        /* Deep carve past 0.6 (`alpine.ts` L512-518) */
        float deep = (s >= 0.0f ? 1.0f : -1.0f) * fmaxf(0.0f, fabsf(s) - 0.6f) * (1.0f - skid);
        if (fabsf(deep) > 1e-4f) {
            hips_dy  -= 0.14f * fabsf(deep);
            pelv_rz  -= deg2rad(12.0f) * deep;
            chest_rz += deg2rad(5.0f) * deep;
            ski_l.x -= 0.20f * deep; ski_l.edge -= deg2rad(22.0f) * deep;
            ski_r.x -= 0.20f * deep; ski_r.edge -= deg2rad(22.0f) * deep;
        }

        /* At work in the turn: the inside hand up and ahead, the outside one low, the chest turned out of it; pressed down as the turn
         * weighs on it, light and long in the legs going over from one edge to the other (`riderPose`) */
        float turn_held = hm_clampf(s, -1.0f, 1.0f) * (1.0f - tuck) * (1.0f - brake) * (1.0f - sw);
        chest_ry -= 0.15f * turn_held;
        chest_rz += deg2rad(6.0f) * turn_held;
        hips_dy  -= (p->load > 0.0f ? 0.06f : 0.055f) * p->load;
        chest_rx += deg2rad(p->load > 0.0f ? 6.0f : 5.0f) * p->load;

        /* Skidding */
        if (skid > 0.001f) {
            hips_dy -= 0.04f * skid;
            pelv_rx -= deg2rad(4.0f) * skid;
            ski_l.z += 0.06f * skid;
            ski_r.z += 0.06f * skid;
        }

        /* Hockey-stop braking */
        hips_dy -= 0.10f * brake;
        pelv_rx -= deg2rad(8.0f) * brake;
        ski_l.z += 0.26f * brake;
        ski_r.z += 0.26f * brake;

        /* Aerodynamic racing tuck */
        hips_dy  -= 0.20f * tuck;
        pelv_rx  += deg2rad(30.0f) * tuck;
        chest_rx += deg2rad(30.0f) * tuck;
        head_rx  -= deg2rad(34.0f) * tuck;
        ski_l.z  -= 0.04f * tuck;
        ski_r.z  -= 0.04f * tuck;

        /* Standing tall */
        hips_dy  += 0.08f * tall;
        pelv_rx  -= deg2rad(10.0f) * tall;
        chest_rx -= deg2rad(14.0f) * tall;

        /* Landing absorption */
        hips_dy  -= 0.17f * absorb + 0.22f * fmaxf(0.0f, absorb - 0.75f);
        hips_dz  -= 0.04f * absorb;
        chest_rx += deg2rad(12.0f) * absorb;
        head_rx  -= deg2rad(8.0f) * absorb;

        /* Life movements (`alpine.ts` L563-573) */
        hm_life L = life_at(p->time_sec);
        float easy = (1.0f - tuck) * (1.0f - brake);
        float straight = 1.0f - fminf(1.0f, fabsf(s));
        chest_rx += deg2rad(1.4f) * L.breath;
        head_ry  += (0.55f * L.look * straight + 0.30f * s) * easy;
        chest_ry += 0.12f * L.look * straight * easy;
        head_rx  += deg2rad(4.0f) * sinf(L.look * 3.0f) * easy;
        hips_dx  += 0.022f * L.shift * easy;
        pelv_rz  += deg2rad(2.5f) * L.shift * easy;

        /* Terrain undulation knee flex & switch look-back */
        hips_dy  -= 0.07f * p->flex;
        chest_rx += deg2rad(4.0f) * p->flex;
        chest_ry += 0.42f * sw - 0.50f * p->wind;
        pelv_ry  -= 0.12f * p->wind;
        hips_dy  -= 0.03f * fabsf(p->wind);
        pelv_ry  += 0.12f * sw;
        head_ry  += 0.95f * sw;
        head_rx  -= deg2rad(4.0f) * sw;

        /* Nose / tail butter press */
        if (p->press > 0.0f) {
            hips_dz  += 0.08f * p->press;
            chest_rx += deg2rad(16.0f) * p->press;
            pelv_rx  += deg2rad(10.0f) * p->press;
            head_rx  -= deg2rad(14.0f) * p->press;
        } else if (p->press < 0.0f) {
            float q = -p->press;
            hips_dy  -= 0.10f * q;
            hips_dz  -= 0.12f * q;
            chest_rx -= deg2rad(14.0f) * q;
            pelv_rx  -= deg2rad(12.0f) * q;
            head_rx  -= deg2rad(6.0f) * q;
        }

        /* Skating V-stride (`alpine.ts` L593-601) */
        float sk_arm_l = 0.0f, sk_arm_r = 0.0f;
        if (p->skate > 0.005f) {
            int side = 1; float out = 0.0f, lift = 0.0f;
            stride_at(p->stride, &side, &out, &lift);
            float sk = p->skate, sgn = (float)side;
            ski_l.x += 0.14f * sk; ski_l.yaw += deg2rad(14.0f) * sk;
            ski_r.x -= 0.14f * sk; ski_r.yaw -= deg2rad(14.0f) * sk;
            hm_ski_pose *f = (side > 0) ? &ski_l : &ski_r;
            f->x    += sgn * 0.22f * out * sk;
            f->z    -= 0.10f * out * sk;
            f->up   += 0.12f * lift * sk;
            f->yaw  += sgn * deg2rad(6.0f) * out * sk;
            f->edge += sgn * deg2rad(22.0f) * out * sk;
            hips_dy  -= 0.07f * sk;
            hips_dx  -= sgn * 0.10f * (0.4f + 0.6f * out) * sk;
            chest_rx += deg2rad(12.0f) * sk;
            chest_rz += sgn * deg2rad(6.0f) * out * sk;
            if (side > 0) { sk_arm_l = deg2rad(28.0f) * out * sk; sk_arm_r = -deg2rad(30.0f) * out * sk; }
            else          { sk_arm_r = deg2rad(28.0f) * out * sk; sk_arm_l = -deg2rad(30.0f) * out * sk; }
        }

        /* Deep powder tip-up (`alpine.ts` L603-607) */
        if (p->powder > 0.005f) {
            hips_dy  -= 0.04f * p->powder;
            hips_dz  -= 0.05f * p->powder;
            chest_rx -= deg2rad(4.0f) * p->powder;
            ski_l.pitch -= deg2rad(16.0f) * p->powder;
            ski_r.pitch -= deg2rad(16.0f) * p->powder;
        }

        /* Unarmed skier arms: pole flicks, tuck egg, brake/absorb balance, skating swing */
        float arm_out = deg2rad(8.0f) * skid + deg2rad(14.0f) * brake + deg2rad(18.0f) * absorb
                      + deg2rad(28.0f) * fabsf(p->press) + deg2rad(10.0f) * p->powder - deg2rad(24.0f) * tuck;
        arm_l_rz =  0.10f + arm_out;
        arm_r_rz = -0.10f - arm_out;
        arm_l_rx = -deg2rad(16.0f) * p->flick_l - deg2rad(14.0f) * absorb - deg2rad(10.0f) * tuck + deg2rad(14.0f) * tall
                 - deg2rad(24.0f) * fmaxf(0.0f, p->press) + sk_arm_l - deg2rad(4.0f) * L.hand_l * easy;
        arm_r_rx = -deg2rad(16.0f) * p->flick_r - deg2rad(14.0f) * absorb - deg2rad(10.0f) * tuck + deg2rad(14.0f) * tall
                 - deg2rad(24.0f) * fmaxf(0.0f, p->press) + sk_arm_r - deg2rad(4.0f) * L.hand_r * easy;
        arm_l_ry = -deg2rad(22.0f) * tuck;
        arm_r_ry =  deg2rad(22.0f) * tuck;
        farm_l_rx = -deg2rad(38.0f) * tuck;
        farm_r_rx = -deg2rad(38.0f) * tuck;
        arm_l_rz += deg2rad(13.0f) * turn_held; arm_l_rx -= deg2rad(9.0f) * turn_held;
        arm_r_rz += deg2rad(13.0f) * turn_held; arm_r_rx += deg2rad(9.0f) * turn_held;

        /* A landing being saved: thrown to one side and low, that hand toward the snow, the other flung up, the far ski off the snow */
        if (p->save > 0.005f) {
            float save = p->save, sway = p->sway * save, sat = p->sat * save;
            float near_l = fmaxf(0.0f, sway), near_r = fmaxf(0.0f, -sway); /* (the hand on the side it is thrown to; the other is flung up) */
            hips_dy  -= 0.10f * save; hips_dx += 0.11f * sway; hips_dz -= 0.10f * sat;
            pelv_rz  -= deg2rad(9.0f) * sway;
            chest_rz -= deg2rad(24.0f) * sway;
            chest_ry += 0.22f * sway;
            chest_rx -= deg2rad(16.0f) * sat;
            head_rx  -= deg2rad(8.0f) * save;
            arm_l_rz += deg2rad(74.0f) * near_r + deg2rad(14.0f) * save - deg2rad(14.0f) * near_l;
            arm_r_rz -= deg2rad(74.0f) * near_l + deg2rad(14.0f) * save - deg2rad(14.0f) * near_r;
            arm_l_rx += deg2rad(16.0f) * near_l;
            arm_r_rx += deg2rad(16.0f) * near_r;
            farm_l_rx += deg2rad(30.0f) * fabsf(sway);
            farm_r_rx += deg2rad(30.0f) * fabsf(sway);
            ski_l.x += 0.07f * save; ski_l.up += 0.17f * near_r; ski_l.yaw += deg2rad(11.0f) * near_r; ski_l.pitch -= deg2rad(9.0f) * near_r;
            ski_r.x -= 0.07f * save; ski_r.up += 0.17f * near_l; ski_r.yaw -= deg2rad(11.0f) * near_l; ski_r.pitch -= deg2rad(9.0f) * near_l;
        }

        /* Kicker lip pop (`popUp` in `alpine.ts` L617-629) */
        if (p->pop > 0.001f) {
            hips_dy  += (0.12f - hips_dy) * p->pop;
            pelv_rx  += (deg2rad(4.0f) - pelv_rx) * p->pop;
            chest_rx += (-deg2rad(10.0f) - deg2rad(26.0f) * tall - chest_rx) * p->pop;
            head_rx  += (-deg2rad(6.0f) - deg2rad(18.0f) * tall - head_rx) * p->pop;
            float pop_arm = -deg2rad(65.0f) - deg2rad(75.0f) * tall;
            arm_l_rx += (pop_arm - arm_l_rx) * p->pop;
            arm_r_rx += (pop_arm - arm_r_rx) * p->pop;
        }
    } else {
        /* ==================== SOLO SKIER IN AIR (`airPose` in `src/figures/alpine.ts` L666-760) ==================== */
        float knees = 0.28f + 0.16f * p->air_tuck + 0.08f * p->air_wrap * (1.0f - p->air_spread);
        float fl = p->air_flight, open = p->air_open, th = p->air_throw, wr = p->air_wrap;
        float layout = p->air_layout, spread = p->air_spread, mute = p->air_mute, tail = p->air_tail;
        float reach = p->air_reach, cross = p->air_cross, pop = p->air_pop;
        float lead = hm_clampf(p->air_lead, -1.0f, 1.0f), spot = p->air_spot;

        /* Base tucked air pose */
        hips_dy  = -knees * 0.25f;
        chest_rx =  deg2rad(6.0f) + deg2rad(10.0f) * p->air_tuck + deg2rad(10.0f) * wr;
        head_rx  = -deg2rad(6.0f);
        ski_l = (hm_ski_pose){ 0.0f, knees * 0.15f, knees, 0.0f, -deg2rad(8.0f), 0.0f };
        ski_r = (hm_ski_pose){ 0.0f, knees * 0.15f, knees, 0.0f, -deg2rad(8.0f), 0.0f };
        arm_l_rz =  0.38f - 0.22f * wr;
        arm_r_rz = -0.38f + 0.22f * wr;
        arm_l_rx = -0.28f;
        arm_r_rx = -0.28f;
        farm_l_rx = -deg2rad(46.0f) * wr;
        farm_r_rx = -deg2rad(46.0f) * wr;

        /* Backflip throw */
        if (th > 0.001f) {
            chest_rx -= deg2rad(28.0f) * th;
            head_rx  -= deg2rad(28.0f) * th;
            arm_l_rx -= deg2rad(80.0f) * th; arm_r_rx -= deg2rad(80.0f) * th;
            arm_l_rz += deg2rad(25.0f) * th; arm_r_rz -= deg2rad(25.0f) * th;
            ski_l.up -= 0.12f * th; ski_r.up -= 0.12f * th;
        }

        /* Balled up to go round a flip, the knees to the chest, the hands on the shins; and the front flip's throw, down over the skis */
        float ball = p->air_ball, dive = p->air_dive;
        if (ball > 0.001f) {
            hips_dy  -= 0.05f * ball;
            chest_rx += deg2rad(20.0f) * ball;
            head_rx  += deg2rad(16.0f) * ball;
            ski_l.up += 0.14f * ball; ski_l.z += 0.05f * ball;
            ski_r.up += 0.14f * ball; ski_r.z += 0.05f * ball;
            arm_l_rx = hm_lerpf(arm_l_rx, -deg2rad(40.0f), ball); arm_l_rz = hm_lerpf(arm_l_rz,  0.02f, ball);
            arm_r_rx = hm_lerpf(arm_r_rx, -deg2rad(40.0f), ball); arm_r_rz = hm_lerpf(arm_r_rz, -0.02f, ball);
            farm_l_rx = hm_lerpf(farm_l_rx, deg2rad(14.0f), ball);
            farm_r_rx = hm_lerpf(farm_r_rx, deg2rad(14.0f), ball);
        }
        if (dive > 0.001f) {
            chest_rx += deg2rad(34.0f) * dive;
            head_rx  += deg2rad(26.0f) * dive;
            hips_dz  -= 0.05f * dive;
            arm_l_rx -= deg2rad(24.0f) * dive; farm_l_rx += deg2rad(20.0f) * dive;
            arm_r_rx -= deg2rad(24.0f) * dive; farm_r_rx += deg2rad(20.0f) * dive;
            ski_l.up -= 0.10f * dive; ski_l.z -= 0.06f * dive;
            ski_r.up -= 0.10f * dive; ski_r.z -= 0.06f * dive;
        }

        /* Ski-jump V-flight blend */
        if (fl > 0.001f) {
            hips_dy  = hm_lerpf(hips_dy,  0.14f, fl);
            pelv_rx  = hm_lerpf(pelv_rx,  deg2rad(34.0f), fl);
            chest_rx = hm_lerpf(chest_rx, deg2rad(16.0f), fl);
            head_rx  = hm_lerpf(head_rx, -deg2rad(34.0f), fl);
            arm_l_rx = hm_lerpf(arm_l_rx, deg2rad(42.0f), fl);
            arm_r_rx = hm_lerpf(arm_r_rx, deg2rad(42.0f), fl);
            arm_l_rz = hm_lerpf(arm_l_rz, 0.05f, fl);
            arm_r_rz = hm_lerpf(arm_r_rz, -0.05f, fl);
            ski_l.x = hm_lerpf(ski_l.x,  0.12f, fl); ski_l.up = hm_lerpf(ski_l.up, 0.0f, fl); ski_l.yaw = hm_lerpf(ski_l.yaw,  deg2rad(14.0f), fl); ski_l.pitch = hm_lerpf(ski_l.pitch, -deg2rad(32.0f), fl);
            ski_r.x = hm_lerpf(ski_r.x, -0.12f, fl); ski_r.up = hm_lerpf(ski_r.up, 0.0f, fl); ski_r.yaw = hm_lerpf(ski_r.yaw, -deg2rad(14.0f), fl); ski_r.pitch = hm_lerpf(ski_r.pitch, -deg2rad(32.0f), fl);
        }

        /* Layout flip */
        if (layout > 0.001f) {
            hips_dy  = hm_lerpf(hips_dy,  0.14f, layout);
            pelv_rx  = hm_lerpf(pelv_rx, -deg2rad(6.0f), layout);
            chest_rx = hm_lerpf(chest_rx, -deg2rad(14.0f), layout);
            head_rx  = hm_lerpf(head_rx,  -deg2rad(12.0f), layout);
            arm_l_rz = hm_lerpf(arm_l_rz,  1.05f, layout);
            arm_r_rz = hm_lerpf(arm_r_rz, -1.05f, layout);
            ski_l.up = hm_lerpf(ski_l.up, 0.0f, layout);
            ski_r.up = hm_lerpf(ski_r.up, 0.0f, layout);
        }

        /* Spread eagle */
        if (spread > 0.001f) {
            hips_dy  = hm_lerpf(hips_dy, 0.08f, spread);
            chest_rx = hm_lerpf(chest_rx, -deg2rad(4.0f), spread);
            head_rx  = hm_lerpf(head_rx, -deg2rad(12.0f), spread);
            arm_l_rz = hm_lerpf(arm_l_rz,  1.25f, spread);
            arm_r_rz = hm_lerpf(arm_r_rz, -1.25f, spread);
            arm_l_rx = hm_lerpf(arm_l_rx, -0.30f, spread);
            arm_r_rx = hm_lerpf(arm_r_rx, -0.30f, spread);
            ski_l.x = hm_lerpf(ski_l.x,  0.36f, spread); ski_l.up = hm_lerpf(ski_l.up, 0.24f, spread); ski_l.yaw = hm_lerpf(ski_l.yaw,  deg2rad(16.0f), spread); ski_l.edge = hm_lerpf(ski_l.edge, -deg2rad(30.0f), spread);
            ski_r.x = hm_lerpf(ski_r.x, -0.36f, spread); ski_r.up = hm_lerpf(ski_r.up, 0.24f, spread); ski_r.yaw = hm_lerpf(ski_r.yaw, -deg2rad(16.0f), spread); ski_r.edge = hm_lerpf(ski_r.edge,  deg2rad(30.0f), spread);
        }

        /* A daffy: a great stride, one ski kicked out ahead with its tip up, the other behind with its tip down, the arms against the legs */
        if (p->air_daffy > 0.001f) {
            float d = p->air_daffy;
            hips_dy  = hm_lerpf(hips_dy, 0.12f, d);
            pelv_ry  = hm_lerpf(pelv_ry, -deg2rad(14.0f), d);
            chest_ry = hm_lerpf(chest_ry, deg2rad(12.0f), d);
            chest_rx = hm_lerpf(chest_rx, -deg2rad(4.0f), d);
            head_rx  = hm_lerpf(head_rx, -deg2rad(4.0f), d);
            ski_l = (hm_ski_pose){ -0.03f,  0.64f * d + ski_l.z * (1.0f - d), hm_lerpf(ski_l.up, 0.42f, d), 0.0f, hm_lerpf(ski_l.pitch, -deg2rad(60.0f), d), 0.0f };
            ski_r = (hm_ski_pose){  0.03f, -0.54f * d + ski_r.z * (1.0f - d), hm_lerpf(ski_r.up, 0.30f, d), 0.0f, hm_lerpf(ski_r.pitch,  deg2rad(56.0f), d), 0.0f };
            arm_l_rx = hm_lerpf(arm_l_rx,  deg2rad(56.0f), d); arm_l_rz = hm_lerpf(arm_l_rz,  deg2rad(30.0f), d); farm_l_rx = hm_lerpf(farm_l_rx, deg2rad(30.0f), d);
            arm_r_rx = hm_lerpf(arm_r_rx, -deg2rad(42.0f), d); arm_r_rz = hm_lerpf(arm_r_rz, -deg2rad(20.0f), d); farm_r_rx = hm_lerpf(farm_r_rx, deg2rad(26.0f), d);
        }

        /* A truck driver: folded at the hips, the legs straight out ahead, the skis stood up before the chest and a hand on each */
        if (p->air_truck > 0.001f) {
            float d = p->air_truck;
            hips_dy  = hm_lerpf(hips_dy, -0.10f, d);
            hips_dz  = hm_lerpf(hips_dz, -0.10f, d);
            pelv_rx  = hm_lerpf(pelv_rx, -deg2rad(14.0f), d);
            chest_rx = hm_lerpf(chest_rx, deg2rad(36.0f), d);
            head_rx  = hm_lerpf(head_rx, -deg2rad(6.0f), d);
            ski_l.z = hm_lerpf(ski_l.z, 0.66f, d); ski_l.up = hm_lerpf(ski_l.up, 0.54f, d); ski_l.pitch = hm_lerpf(ski_l.pitch, -deg2rad(66.0f), d);
            ski_r.z = hm_lerpf(ski_r.z, 0.66f, d); ski_r.up = hm_lerpf(ski_r.up, 0.54f, d); ski_r.pitch = hm_lerpf(ski_r.pitch, -deg2rad(66.0f), d);
            arm_l_rx = hm_lerpf(arm_l_rx, -deg2rad(46.0f), d); arm_l_rz = hm_lerpf(arm_l_rz, -0.04f, d); farm_l_rx = hm_lerpf(farm_l_rx, deg2rad(28.0f), d);
            arm_r_rx = hm_lerpf(arm_r_rx, -deg2rad(46.0f), d); arm_r_rz = hm_lerpf(arm_r_rz,  0.04f, d); farm_r_rx = hm_lerpf(farm_r_rx, deg2rad(28.0f), d);
        }

        /* Mute grab (left hand across to right ski) & Tail grab (right hand back to right ski tail) */
        if (mute > 0.001f) {
            chest_rx -= deg2rad(10.0f) * mute; chest_ry -= deg2rad(20.0f) * mute; chest_rz -= deg2rad(10.0f) * mute;
            ski_l.up += 0.16f * mute; ski_r.up += 0.24f * mute; ski_r.x += 0.08f * mute; ski_r.yaw += deg2rad(14.0f) * mute;
            arm_l_rx = hm_lerpf(arm_l_rx, -0.95f, mute); arm_l_ry = hm_lerpf(arm_l_ry, -0.55f, mute); arm_l_rz = hm_lerpf(arm_l_rz, -0.45f, mute);
            arm_r_rz = hm_lerpf(arm_r_rz, -0.78f, mute);
            /* (Held on, pulled into shape: the skis turned further across, the free arm let out behind.) */
            float w = mute * p->air_tweak;
            ski_l.yaw += deg2rad(16.0f) * w; ski_r.yaw += deg2rad(16.0f) * w; pelv_ry += deg2rad(10.0f) * w; chest_ry -= deg2rad(8.0f) * w;
            arm_r_rz -= deg2rad(26.0f) * w; arm_r_rx += deg2rad(34.0f) * w;
        }
        if (tail > 0.001f) {
            chest_rx -= deg2rad(6.0f) * tail; chest_ry -= deg2rad(22.0f) * tail; chest_rz -= deg2rad(18.0f) * tail;
            ski_r.up += 0.26f * tail; ski_r.z -= 0.30f * tail; ski_r.pitch += deg2rad(18.0f) * tail; ski_l.up += 0.08f * tail;
            arm_r_rx = hm_lerpf(arm_r_rx, 0.78f, tail); arm_l_rz = hm_lerpf(arm_l_rz, 0.85f, tail);
            float w = tail * p->air_tweak;
            ski_l.up -= 0.20f * w; ski_l.z += 0.20f * w; ski_l.pitch -= deg2rad(16.0f) * w; arm_l_rz += deg2rad(22.0f) * w;
        }

        /* Iron cross (flip + spin together) */
        if (cross > 0.001f) {
            ski_l.yaw -= deg2rad(28.0f) * cross; ski_l.x -= 0.05f * cross; ski_l.up += 0.05f * cross; ski_l.edge += deg2rad(18.0f) * cross;
            ski_r.yaw += deg2rad(28.0f) * cross; ski_r.x += 0.05f * cross; ski_r.up += 0.05f * cross; ski_r.edge -= deg2rad(18.0f) * cross;
        }

        /* Fading lip pop */
        if (pop > 0.001f) {
            hips_dy  = hm_lerpf(hips_dy, 0.12f, pop);
            ski_l.up = hm_lerpf(ski_l.up, 0.0f, pop);
            ski_r.up = hm_lerpf(ski_r.up, 0.0f, pop);
            float pa = -deg2rad(65.0f) - deg2rad(75.0f) * p->air_set;
            arm_l_rx = hm_lerpf(arm_l_rx, pa, pop);
            arm_r_rx = hm_lerpf(arm_r_rx, pa, pop);
        }

        /* Open up & reach for snow before landing */
        if (open > 0.001f) {
            hips_dy  = hm_lerpf(hips_dy,  0.07f * reach, open);
            pelv_rx  = hm_lerpf(pelv_rx,  0.0f, open);
            chest_rx = hm_lerpf(chest_rx, -deg2rad(4.0f) * reach, open);
            chest_ry = hm_lerpf(chest_ry, 0.0f, open);
            chest_rz = hm_lerpf(chest_rz, 0.0f, open);
            head_rx  = hm_lerpf(head_rx,  0.0f, open);
            arm_l_rx = hm_lerpf(arm_l_rx, -deg2rad(10.0f) * reach, open);
            arm_r_rx = hm_lerpf(arm_r_rx, -deg2rad(10.0f) * reach, open);
            arm_l_rz = hm_lerpf(arm_l_rz,  0.18f + 0.14f * reach, open);
            arm_r_rz = hm_lerpf(arm_r_rz, -0.18f - 0.14f * reach, open);
            ski_l.x = hm_lerpf(ski_l.x, 0.0f, open); ski_l.z = hm_lerpf(ski_l.z, 0.0f, open); ski_l.up = hm_lerpf(ski_l.up, 0.0f, open); ski_l.yaw = hm_lerpf(ski_l.yaw, 0.0f, open); ski_l.pitch = hm_lerpf(ski_l.pitch, 0.0f, open); ski_l.edge = hm_lerpf(ski_l.edge, 0.0f, open);
            ski_r.x = hm_lerpf(ski_r.x, 0.0f, open); ski_r.z = hm_lerpf(ski_r.z, 0.0f, open); ski_r.up = hm_lerpf(ski_r.up, 0.0f, open); ski_r.yaw = hm_lerpf(ski_r.yaw, 0.0f, open); ski_r.pitch = hm_lerpf(ski_r.pitch, 0.0f, open); ski_r.edge = hm_lerpf(ski_r.edge, 0.0f, open);
        }

        /* Spin lead (shoulders & head look round toward landing ahead of hips) & flip spot */
        float held = 1.0f - open;
        pelv_ry  -= 0.22f * lead * held;
        chest_ry += 0.30f * lead * held;
        head_ry  += 0.55f * lead * held;
        head_rx  -= deg2rad(26.0f) * spot * held;
        /* (Its hands feeling for its balance, its head never quite still.) */
        float feel = held * (1.0f - 0.6f * wr), lt = p->time_sec;
        arm_l_rx -= deg2rad(6.0f) * sinf(lt * 6.1f) * feel; arm_l_rz += deg2rad(5.0f) * sinf(lt * 4.7f + 1.0f) * feel;
        arm_r_rx -= deg2rad(6.0f) * sinf(lt * 5.3f + 2.0f) * feel; arm_r_rz -= deg2rad(5.0f) * sinf(lt * 6.7f + 4.0f) * feel;
        head_rx  += deg2rad(3.0f) * sinf(lt * 2.9f) * feel; chest_rz += deg2rad(2.0f) * sinf(lt * 3.7f) * feel;
        ski_l.pitch += deg2rad(2.5f) * sinf(lt * 4.3f) * feel; ski_r.pitch += deg2rad(2.5f) * sinf(lt * 4.9f + 2.0f) * feel;
        ski_l.yaw += p->ski_rel;
        ski_r.yaw += p->ski_rel;
    }

    /* Armed solo skier weapon override */
    if (p->armed && !p->airborne) {
        float kick = p->recoil_kick * 0.14f + a->recoil * 0.10f;
        float ay = hm_clampf(p->aim_yaw_local, -0.95f, 0.95f);
        float ap = hm_clampf(p->aim_pitch, -0.55f, 0.50f);
        if (p->weapon_kind == 0) {
            if (p->swing_active) {
                float k = hm_clampf(p->swing_phase, 0.0f, 1.0f);
                static const float marks[5] = { 0.0f, 0.38f, 0.52f, 0.66f, 1.0f };
                static const float t_yaw[5] = { 0.0f, 0.36f, 0.54f, 0.64f, 0.0f };
                static const float t_ln[5]  = { 0.0f, 0.06f, 0.18f, 0.26f, 0.0f };
                static const float r_rx[5]  = { -0.52f, -2.05f, -0.82f, 0.32f, -0.52f };
                static const float r_ry[5]  = {  0.10f, -0.45f,  0.65f, 0.95f,  0.10f };
                static const float r_rz[5]  = { -0.18f, -0.62f,  0.24f, 0.48f, -0.18f };
                int seg = 3;
                for (int si = 0; si < 4; si++) if (k < marks[si + 1]) { seg = si; break; }
                float u = hm_clampf((k - marks[seg]) / fmaxf(marks[seg + 1] - marks[seg], 1e-4f), 0.0f, 1.0f);
                float e = (seg == 1) ? powf(u, 1.7f) : ((seg == 2) ? (1.0f - powf(1.0f - u, 1.7f)) : (u * u * (3.0f - 2.0f * u)));
                float mult = (p->swing_side > 0.0f) ? 1.0f : 1.32f;
                torso_aim_yaw  = -p->swing_side * hm_lerpf(t_yaw[seg], t_yaw[seg + 1], e) * mult;
                torso_aim_lean =  p->swing_side * hm_lerpf(t_ln[seg],  t_ln[seg + 1],  e);
                arm_r_rx = hm_lerpf(r_rx[seg], r_rx[seg + 1], e);
                arm_r_ry = p->swing_side * hm_lerpf(r_ry[seg], r_ry[seg + 1], e);
                arm_r_rz = p->swing_side * hm_lerpf(r_rz[seg], r_rz[seg + 1], e);
                arm_l_rx = arm_r_rx * 0.75f - 0.18f;
                arm_l_ry = -0.45f + arm_r_ry * 0.4f;
                arm_l_rz = -0.35f;
            } else {
                torso_aim_yaw = -0.25f + ay * 0.45f;
                arm_r_rx = -0.52f - ap * 0.4f; arm_r_ry = 0.12f; arm_r_rz = -0.18f;
                arm_l_rx = -0.48f; arm_l_ry = -0.45f; arm_l_rz = -0.32f;
            }
        } else if (p->weapon_kind == 1) {
            torso_aim_yaw = ay * 0.55f;
            arm_r_rx = -1.32f - ap - kick; arm_r_ry = 0.24f + ay * 0.42f; arm_r_rz =  0.14f;
            arm_l_rx = -1.28f - ap - kick; arm_l_ry = -0.28f + ay * 0.42f; arm_l_rz = -0.22f;
            farm_r_rx = -0.05f; farm_l_rx = -0.08f;
        } else if (p->weapon_kind == 3) {
            torso_aim_yaw = -0.30f + ay * 0.50f;
            arm_r_rx = -0.55f - ap * 0.7f - kick; arm_r_ry = 0.10f + ay * 0.45f; arm_r_rz = -0.18f;
            arm_l_rx = -0.68f - ap * 0.7f;        arm_l_ry = -0.52f + ay * 0.45f; arm_l_rz = -0.30f;
            farm_r_rx = -0.28f; farm_l_rx = -0.35f;
        } else if (p->weapon_kind == 6) {
            torso_aim_yaw = -0.22f + ay * 0.50f;
            arm_r_rx = -1.48f - ap - kick * 1.4f; arm_r_ry = 0.08f + ay * 0.45f; arm_r_rz = -0.32f;
            arm_l_rx = -1.24f - ap - kick * 1.1f; arm_l_ry = -0.48f + ay * 0.45f; arm_l_rz = -0.22f;
            farm_r_rx = -0.35f; farm_l_rx = -0.30f;
        } else {
            torso_aim_yaw = -0.42f + ay * 0.52f;
            arm_r_rx = -1.04f - ap - kick;        arm_r_ry = 0.16f + ay * 0.45f; arm_r_rz = -0.36f;
            arm_l_rx = -0.96f - ap - kick * 0.7f; arm_l_ry = -0.56f + ay * 0.45f; arm_l_rz = -0.25f;
            farm_r_rx = -0.26f; farm_l_rx = -0.22f;
        }
    }

    /* Assemble human skier bones */
    hm_mat4 s_ski_l = make_ski_mat( 0.17f, -0.04f, ski_l);
    hm_mat4 s_ski_r = make_ski_mat(-0.17f, -0.04f, ski_r);
    a->bones[HM_BONE_SKI_L] = s_ski_l;
    a->bones[HM_BONE_SKI_R] = s_ski_r;

    hm_mat4 pelv  = mat_pivot_yzx(0.0f, 0.87f, 0.0f, pelv_rx, pelv_ry, pelv_rz, hips_dx, hips_dy, hips_dz);
    hm_mat4 torso = hm_mat4_mul(pelv, mat_pivot_yzx(0.0f, 0.94f, 0.0f, chest_rx, chest_ry - pelv_ry + torso_aim_yaw, chest_rz - pelv_rz + torso_aim_lean, 0, 0, 0));
    hm_mat4 head  = hm_mat4_mul(torso, mat_pivot_yzx(0.0f, 1.54f, 0.11f, head_rx + (p->armed ? p->aim_pitch * 0.5f : 0.0f), head_ry + (p->armed ? -torso_aim_yaw * 0.35f : 0.0f), 0.0f, 0, 0, 0));

    a->bones[HM_BONE_PELVIS] = pelv;
    a->bones[HM_BONE_TORSO]  = torso;
    a->bones[HM_BONE_HEAD]   = head;
    a->bones[HM_BONE_UARM_L] = hm_mat4_mul(torso, mat_pivot_rot( 0.21f, 1.38f, 0.08f, arm_l_rx, arm_l_ry, arm_l_rz, 0, 0, 0));
    a->bones[HM_BONE_FARM_L] = hm_mat4_mul(a->bones[HM_BONE_UARM_L], mat_pivot_rot( 0.32f, 1.08f, 0.18f, farm_l_rx, 0, 0, 0, 0, 0));
    a->bones[HM_BONE_UARM_R] = hm_mat4_mul(torso, mat_pivot_rot(-0.21f, 1.38f, 0.08f, arm_r_rx, arm_r_ry, arm_r_rz, 0, 0, 0));
    a->bones[HM_BONE_FARM_R] = hm_mat4_mul(a->bones[HM_BONE_UARM_R], mat_pivot_rot(-0.32f, 1.08f, 0.18f, farm_r_rx, 0, 0, 0, 0, 0));

    /* 2-Bone Analytical Leg IK: locks human ski boots directly into `HM_BONE_SKI_L/R` bindings! */
    for (int side_i = 0; side_i < 2; side_i++) {
        float sf = (side_i == 0) ? 1.0f : -1.0f;
        hm_mat4 ski_m = (side_i == 0) ? s_ski_l : s_ski_r;
        hm_vec3 hip_r   = hm_v3(0.11f * sf, 0.87f, 0.00f);
        hm_vec3 knee_r  = hm_v3(0.14f * sf, 0.46f, 0.14f);
        hm_vec3 foot_r  = hm_v3(0.17f * sf, 0.06f, 0.00f);

        hm_vec3 hip_d   = mat_mul_pt(pelv, hip_r);
        hm_vec3 foot_d  = mat_mul_pt(ski_m, foot_r);
        hm_vec3 ski_fwd = hm_v3_norm(mat_mul_dir(ski_m, hm_v3(0.0f, 0.0f, 1.0f)));
        hm_vec3 ski_sx  = hm_v3_norm(mat_mul_dir(ski_m, hm_v3(1.0f, 0.0f, 0.0f)));

        float L1 = hm_v3_len(hm_v3_sub(knee_r, hip_r));
        float L2 = hm_v3_len(hm_v3_sub(foot_r, knee_r));
        hm_vec3 knee_d = solve_2bone_ik(hip_d, foot_d, L1, L2, ski_fwd);

        hm_vec3 rest_x = hm_v3(1.0f, 0.0f, 0.0f);
        int b_th = (side_i == 0) ? HM_BONE_THIGH_L : HM_BONE_THIGH_R;
        int b_cf = (side_i == 0) ? HM_BONE_CALF_L  : HM_BONE_CALF_R;
        a->bones[b_th] = mat_bone_align(hip_r,  knee_r, rest_x, hip_d,  knee_d, ski_sx);
        a->bones[b_cf] = mat_bone_align(knee_r, foot_r, rest_x, knee_d, foot_d, ski_sx);
    }

    /* A hand that has hold of a ski is on it, however the legs and the body are held (`grabsOf` in `alpine.ts`): the left on the other
     * ski's edge ahead of the boots for a mute grab, the right on the tail for a tail grab, and one on each for a truck driver */
    if (p->airborne) {
        float held = 1.0f - p->air_open, mute = p->air_mute, tail = p->air_tail;
        for (int side_i = 0; side_i < 2; side_i++) {
            float sf = (side_i == 0) ? 1.0f : -1.0f;
            float w = held * fmaxf(p->air_truck, side_i == 0 ? mute : tail);
            if (w < 0.01f) continue;
            bool  truck = p->air_truck > (side_i == 0 ? mute : tail);
            hm_mat4 on = truck ? (side_i == 0 ? s_ski_l : s_ski_r) : s_ski_r;
            hm_vec3 grip = truck ? hm_v3(0.19f * sf, 0.05f, 0.36f) : side_i == 0 ? hm_v3(-0.12f, 0.05f, 0.42f) : hm_v3(-0.20f, 0.05f, -0.55f);
            int b_up = (side_i == 0) ? HM_BONE_UARM_L : HM_BONE_UARM_R, b_fo = (side_i == 0) ? HM_BONE_FARM_L : HM_BONE_FARM_R;
            hm_vec3 sh_r = hm_v3(0.21f * sf, 1.38f, 0.08f), el_r = hm_v3(0.32f * sf, 1.08f, 0.18f), ha_r = hm_v3(0.44f * sf, 0.86f, 0.36f);
            hm_vec3 sh_d = mat_mul_pt(torso, sh_r), el_was = mat_mul_pt(a->bones[b_up], el_r), ha_was = mat_mul_pt(a->bones[b_fo], ha_r);
            hm_vec3 ha_d = hm_v3_add(ha_was, hm_v3_scale(hm_v3_sub(mat_mul_pt(on, grip), ha_was), w));
            float L1 = hm_v3_len(hm_v3_sub(el_r, sh_r)), L2 = hm_v3_len(hm_v3_sub(ha_r, el_r));
            hm_vec3 out = mat_mul_dir(torso, hm_v3(sf, 0.0f, -0.5f));
            hm_vec3 el_d = solve_2bone_ik(sh_d, ha_d, L1, L2, hm_v3_add(hm_v3_scale(hm_v3_sub(el_was, sh_d), 1.0f - w), hm_v3_scale(out, w)));
            hm_vec3 across = hm_v3(1.0f, 0.0f, 0.0f), across_d = mat_mul_dir(torso, across);
            a->bones[b_up] = mat_bone_align(sh_r, el_r, across, sh_d, el_d, across_d);
            a->bones[b_fo] = mat_bone_align(el_r, ha_r, across, el_d, ha_d, across_d);
        }
    }
}
