#ifndef HM_MATH_H
#define HM_MATH_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { float x, y; } hm_vec2;
typedef struct { float x, y, z; } hm_vec3;
typedef struct { float x, y, z, w; } hm_vec4;
typedef struct { float m[16]; } hm_mat4; /* column-major (Metal / OpenGL) */

typedef struct {
    hm_vec4 planes[6]; /* inward-pointing frustum planes: dot(n, p) + d >= 0 */
} hm_frustum;

static inline float hm_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float hm_lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline hm_vec3 hm_v3(float x, float y, float z) {
    return (hm_vec3){ x, y, z };
}

static inline hm_vec3 hm_v3_add(hm_vec3 a, hm_vec3 b) {
    return (hm_vec3){ a.x + b.x, a.y + b.y, a.z + b.z };
}

static inline hm_vec3 hm_v3_sub(hm_vec3 a, hm_vec3 b) {
    return (hm_vec3){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static inline hm_vec3 hm_v3_scale(hm_vec3 a, float s) {
    return (hm_vec3){ a.x * s, a.y * s, a.z * s };
}

static inline float hm_v3_dot(hm_vec3 a, hm_vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline hm_vec3 hm_v3_cross(hm_vec3 a, hm_vec3 b) {
    return (hm_vec3){
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

static inline float hm_v3_len(hm_vec3 a) {
    return sqrtf(hm_v3_dot(a, a));
}

static inline hm_vec3 hm_v3_norm(hm_vec3 a) {
    float l = hm_v3_len(a);
    return l > 1e-6f ? hm_v3_scale(a, 1.0f / l) : (hm_vec3){ 0.0f, 1.0f, 0.0f };
}

static inline hm_mat4 hm_mat4_identity(void) {
    hm_mat4 r = { { 0 } };
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

static inline hm_mat4 hm_mat4_mul(hm_mat4 a, hm_mat4 b) {
    hm_mat4 r;
    for (int c = 0; c < 4; c++) {
        for (int row = 0; row < 4; row++) {
            r.m[c * 4 + row] =
                a.m[0 * 4 + row] * b.m[c * 4 + 0] +
                a.m[1 * 4 + row] * b.m[c * 4 + 1] +
                a.m[2 * 4 + row] * b.m[c * 4 + 2] +
                a.m[3 * 4 + row] * b.m[c * 4 + 3];
        }
    }
    return r;
}

/* Right-handed perspective projection for Metal NDC z in [0, 1]. */
static inline hm_mat4 hm_mat4_perspective_metal(float fovy_rad, float aspect, float znear, float zfar) {
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    hm_mat4 r = { { 0 } };
    r.m[0]  = f / aspect;
    r.m[5]  = f;
    r.m[10] = zfar / (znear - zfar);
    r.m[11] = -1.0f;
    r.m[14] = (znear * zfar) / (znear - zfar);
    return r;
}

/* Right-handed lookAt matrix. */
static inline hm_mat4 hm_mat4_look_at(hm_vec3 eye, hm_vec3 target, hm_vec3 up) {
    hm_vec3 f = hm_v3_norm(hm_v3_sub(target, eye));
    hm_vec3 s = hm_v3_norm(hm_v3_cross(f, up));
    hm_vec3 u = hm_v3_cross(s, f);

    hm_mat4 r = { { 0 } };
    r.m[0]  = s.x;  r.m[4]  = s.y;  r.m[8]  = s.z;  r.m[12] = -hm_v3_dot(s, eye);
    r.m[1]  = u.x;  r.m[5]  = u.y;  r.m[9]  = u.z;  r.m[13] = -hm_v3_dot(u, eye);
    r.m[2]  = -f.x; r.m[6]  = -f.y; r.m[10] = -f.z; r.m[14] =  hm_v3_dot(f, eye);
    r.m[15] = 1.0f;
    return r;
}

/* Extract frustum planes for Metal clip space (-w <= x,y <= w, 0 <= z <= w). */
static inline hm_frustum hm_frustum_from_vp(hm_mat4 vp) {
    hm_frustum fr;
    hm_vec4 r0 = { vp.m[0], vp.m[4], vp.m[8],  vp.m[12] };
    hm_vec4 r1 = { vp.m[1], vp.m[5], vp.m[9],  vp.m[13] };
    hm_vec4 r2 = { vp.m[2], vp.m[6], vp.m[10], vp.m[14] };
    hm_vec4 r3 = { vp.m[3], vp.m[7], vp.m[11], vp.m[15] };

    hm_vec4 raw[6] = {
        { r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w }, /* left   */
        { r3.x - r0.x, r3.y - r0.y, r3.z - r0.z, r3.w - r0.w }, /* right  */
        { r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w }, /* bottom */
        { r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w }, /* top    */
        { r2.x,        r2.y,        r2.z,        r2.w        }, /* near (z >= 0) */
        { r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w }  /* far  (z <= w) */
    };

    for (int i = 0; i < 6; i++) {
        float l = sqrtf(raw[i].x * raw[i].x + raw[i].y * raw[i].y + raw[i].z * raw[i].z);
        if (l > 1e-6f) {
            fr.planes[i] = (hm_vec4){ raw[i].x / l, raw[i].y / l, raw[i].z / l, raw[i].w / l };
        } else {
            fr.planes[i] = raw[i];
        }
    }
    return fr;
}

static inline bool hm_frustum_aabb_visible(const hm_frustum *fr,
                                           float x0, float y0, float z0,
                                           float x1, float y1, float z1) {
    for (int i = 0; i < 6; i++) {
        hm_vec4 p = fr->planes[i];
        float px = p.x >= 0.0f ? x1 : x0;
        float py = p.y >= 0.0f ? y1 : y0;
        float pz = p.z >= 0.0f ? z1 : z0;
        if (p.x * px + p.y * py + p.z * pz + p.w < 0.0f) {
            return false;
        }
    }
    return true;
}

#endif /* HM_MATH_H */
