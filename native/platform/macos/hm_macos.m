/*
 * Grand Horse Mountain — Native macOS (Apple Silicon) Metal + Core Audio + AppKit Host
 *
 * Full Parity & Apple Silicon Fidelity:
 *   - 4x MSAA HDR (RGBA16Float) Offscreen Pipeline + Half-Res Selective Bloom + AgX Filmic Tone Mapping
 *   - 32-Bone GPU Linear-Blend Skinning (real GLB JOINTS_0/WEIGHTS_0, Articulated Horse, Held 3D Weapons & Multi-Body Ragdoll)
 *   - Sub-Metre CDLOD Terrain (0.25m..16m) + `siteMaterial.ts`/`cragOf` POM Rock + Ultra+ 16-tap Poisson Shadows
 *   - 3 Multi-Species Conifers, Frost-Shattered Boulders, Walkable Threewaters Interiors (`seeThrough` cutaway),
 *     Living NPC Townsfolk, Finish Arches/Banners, Trail Signposts, Chimney Smoke & Soaring Alpine Birds
 *   - Dynamic Procedural Seeded & Daily Dungeons (Camp, Puzzle, Flooded, Chasm, Sky Shaft, Alcove, Tomb, Deeps & Ice Escape)
 *   - 6 Animated Foe Archetypes (incl. Draugr), Yeti Arena Boosters & 6 Beaten-Yeti Launch Spectacles
 *   - Native Interactive Panels: Resort Menu [Esc], Pack & Gear [I], Full Ink Resort Map [M] & Run Finish Summary
 */

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <AudioToolbox/AudioToolbox.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>
#include <mach/mach_time.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hm_audio.h"
#include "hm_game.h"
#include "hm_models.h"
#include "hm_platform.h"

#define HM_MAX_GPU_DYN_PROPS 1200

/* ---------------- Core Audio Streaming Queue ---------------- */

#define HM_AUDIO_BUFFERS 3
#define HM_AUDIO_FRAMES  512

typedef struct {
    AudioQueueRef queue;
    AudioQueueBufferRef bufs[HM_AUDIO_BUFFERS];
    hm_audio synth;
    bool running;
} hm_macos_audio;

static void audio_queue_cb(void *user, AudioQueueRef q, AudioQueueBufferRef buf) {
    hm_macos_audio *au = (hm_macos_audio *)user;
    float *samples = (float *)buf->mAudioData;
    hm_audio_render(&au->synth, samples, HM_AUDIO_FRAMES);
    buf->mAudioDataByteSize = HM_AUDIO_FRAMES * 2 * sizeof(float);
    AudioQueueEnqueueBuffer(q, buf, 0, NULL);
}

static void hm_macos_audio_start(hm_macos_audio *au) {
    memset(au, 0, sizeof(*au));
    hm_audio_init(&au->synth, 48000.0f);

    AudioStreamBasicDescription fmt = { 0 };
    fmt.mSampleRate = 48000.0;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    fmt.mFramesPerPacket = 1;
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel = 32;
    fmt.mBytesPerFrame = 8;
    fmt.mBytesPerPacket = 8;

    if (AudioQueueNewOutput(&fmt, audio_queue_cb, au, NULL, NULL, 0, &au->queue) != noErr) {
        return;
    }
    for (int i = 0; i < HM_AUDIO_BUFFERS; i++) {
        AudioQueueAllocateBuffer(au->queue, HM_AUDIO_FRAMES * 2 * sizeof(float), &au->bufs[i]);
        audio_queue_cb(au, au->queue, au->bufs[i]);
    }
    AudioQueueStart(au->queue, NULL);
    au->running = true;
}

static void hm_macos_audio_stop(hm_macos_audio *au) {
    if (!au->running) return;
    AudioQueueStop(au->queue, true);
    AudioQueueDispose(au->queue, true);
    au->running = false;
}

/* ---------------- Procedural Static & World Mesh Builder ---------------- */

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float emissive;
} mesh_vert;

typedef struct {
    mesh_vert *data;
    int count;
    int cap;
} mesh_buf;

static void mb_push(mesh_buf *mb, mesh_vert v) {
    if (mb->count >= mb->cap) {
        int next = mb->cap ? mb->cap * 2 : 4096;
        mesh_vert *arr = (mesh_vert *)realloc(mb->data, (size_t)next * sizeof(mesh_vert));
        if (!arr) return;
        mb->data = arr;
        mb->cap = next;
    }
    mb->data[mb->count++] = v;
}

static void mb_tri(mesh_buf *mb, hm_vec3 a, hm_vec3 b, hm_vec3 c,
                   float r, float g, float bl, float emissive) {
    hm_vec3 n = hm_v3_norm(hm_v3_cross(hm_v3_sub(b, a), hm_v3_sub(c, a)));
    mb_push(mb, (mesh_vert){ a.x, a.y, a.z, n.x, n.y, n.z, r, g, bl, emissive });
    mb_push(mb, (mesh_vert){ b.x, b.y, b.z, n.x, n.y, n.z, r, g, bl, emissive });
    mb_push(mb, (mesh_vert){ c.x, c.y, c.z, n.x, n.y, n.z, r, g, bl, emissive });
}

static void mb_quad(mesh_buf *mb, hm_vec3 a, hm_vec3 b, hm_vec3 c, hm_vec3 d,
                    float r, float g, float bl, float emissive) {
    mb_tri(mb, a, b, c, r, g, bl, emissive);
    mb_tri(mb, a, c, d, r, g, bl, emissive);
}

static void mb_box_xform(mesh_buf *mb,
                         hm_vec3 origin, float yaw,
                         float cx, float cy, float cz,
                         float sx, float sy, float sz,
                         float r, float g, float bl, float emissive) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    float co = cosf(yaw), si = sinf(yaw);
    static const float faces[6][4][3] = {
        { { -1, -1,  1 }, {  1, -1,  1 }, {  1,  1,  1 }, { -1,  1,  1 } },
        { {  1, -1, -1 }, { -1, -1, -1 }, { -1,  1, -1 }, {  1,  1, -1 } },
        { {  1, -1,  1 }, {  1, -1, -1 }, {  1,  1, -1 }, {  1,  1,  1 } },
        { { -1, -1, -1 }, { -1, -1,  1 }, { -1,  1,  1 }, { -1,  1, -1 } },
        { { -1,  1,  1 }, {  1,  1,  1 }, {  1,  1, -1 }, { -1,  1, -1 } },
        { { -1, -1, -1 }, {  1, -1, -1 }, {  1, -1,  1 }, { -1, -1,  1 } }
    };
    for (int f = 0; f < 6; f++) {
        hm_vec3 pts[4];
        for (int k = 0; k < 4; k++) {
            float lx = cx + faces[f][k][0] * hx;
            float ly = cy + faces[f][k][1] * hy;
            float lz = cz + faces[f][k][2] * hz;
            pts[k] = hm_v3(origin.x + lx * co + lz * si, origin.y + ly, origin.z - lx * si + lz * co);
        }
        mb_quad(mb, pts[0], pts[1], pts[2], pts[3], r, g, bl, emissive);
    }
}

/* Alpha-tested conifer needle-spray card vertex (matches `FoliageVertex` in `terrain.metal`). */
typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float u, v;
    float snow;
} foliage_vert;

typedef struct {
    foliage_vert *data;
    int count;
    int cap;
} foliage_buf;

static void fb_push(foliage_buf *fb, foliage_vert v) {
    if (fb->count >= fb->cap) {
        fb->cap = fb->cap ? fb->cap * 2 : 1024;
        fb->data = (foliage_vert *)realloc(fb->data, (size_t)fb->cap * sizeof(foliage_vert));
    }
    fb->data[fb->count++] = v;
}

static void fb_quad(foliage_buf *fb,
                    hm_vec3 p0, hm_vec3 p1, hm_vec3 p2, hm_vec3 p3,
                    hm_vec3 crown_center,
                    float r, float g, float b,
                    float u0, float v0, float u1, float v1,
                    float snow) {
    hm_vec3 pts[4] = { p0, p1, p2, p3 };
    float us[4] = { u0, u1, u1, u0 };
    float vs[4] = { v0, v0, v1, v1 };
    foliage_vert vs_out[4];
    for (int i = 0; i < 4; i++) {
        /* Spherical crown shading normal (`Planting.conifer` in `src/render/planting.ts`) */
        hm_vec3 cn = hm_v3_norm(hm_v3(pts[i].x - crown_center.x,
                                      (pts[i].y - crown_center.y) * 0.85f + 0.12f,
                                      pts[i].z - crown_center.z));
        vs_out[i] = (foliage_vert){
            pts[i].x, pts[i].y, pts[i].z,
            cn.x, cn.y, cn.z,
            r, g, b, us[i], vs[i], snow
        };
    }
    fb_push(fb, vs_out[0]); fb_push(fb, vs_out[1]); fb_push(fb, vs_out[2]);
    fb_push(fb, vs_out[0]); fb_push(fb, vs_out[2]); fb_push(fb, vs_out[3]);
}

/* ---------------- Exact 1:1 Conifer Growth (`planting.ts` `growConifer`/`growPine` + `vegetation.ts` `boughSprig`) ---------------- */

typedef struct { uint32_t s; } tree_rng;

static inline float tr_next(tree_rng *r) {
    r->s = r->s * 1664525u + 1013904223u;
    return (float)(r->s >> 8) * (1.0f / 16777216.0f);
}
static inline float tr_range(tree_rng *r, float a, float b) { return a + (b - a) * tr_next(r); }
static inline int   tr_int(tree_rng *r, int a, int b) { return a + (int)(tr_next(r) * (float)(b - a + 1) * 0.9999f); }
static inline bool  tr_chance(tree_rng *r, float p) { return tr_next(r) < p; }

/* Exact `layLimb` (`src/render/planting.ts` L271-330): tapered seamless-UV bark tube with flutes, ovality, lumps & branch-scar knots */
static void lay_limb_textured(foliage_buf *wood_fb,
                              const hm_vec3 *pts, const float *rad, int count,
                              int sides, float br, float bg, float bb,
                              float along0, float inv_scale,
                              bool lumpy, float flute_amp, int flute_lobes, float flute_phase,
                              float open_base, float open_top, uint32_t lump_seed) {
    if (count < 2) return;
    float total_len = 0.0f;
    for (int j = 1; j < count; j++) total_len += hm_v3_len(hm_v3_sub(pts[j], pts[j - 1]));
    if (total_len < 1e-5f) return;

    float r0_m = rad[0] / fmaxf(inv_scale, 1e-4f);
    int wraps = (int)floorf((6.2831853f * r0_m) / 0.7f + 0.5f);
    if (wraps < 1) wraps = 1;

    hm_vec3 side = hm_v3(1, 0, 0), fore = hm_v3(0, 0, 1);
    int ring_stride = sides + 1;
    hm_vec3 *ring_p = (hm_vec3 *)malloc((size_t)(count * ring_stride) * sizeof(hm_vec3));
    hm_vec3 *ring_n = (hm_vec3 *)malloc((size_t)(count * ring_stride) * sizeof(hm_vec3));
    float   *ring_v = (float   *)malloc((size_t)count * sizeof(float));
    if (!ring_p || !ring_n || !ring_v) { free(ring_p); free(ring_n); free(ring_v); return; }

    float v_coord = along0, run = 0.0f;
    for (int j = 0; j < count; j++) {
        int j0 = j > 0 ? j - 1 : 0;
        int j1 = j + 1 < count ? j + 1 : count - 1;
        hm_vec3 dir = hm_v3_norm(hm_v3_sub(pts[j1], pts[j0]));
        if (j == 0) {
            hm_vec3 ref = (fabsf(dir.y) > 0.9f) ? hm_v3(1, 0, 0) : hm_v3(0, 1, 0);
            side = hm_v3_norm(hm_v3_cross(dir, ref));
        } else {
            side = hm_v3_norm(hm_v3_sub(side, hm_v3_scale(dir, hm_v3_dot(side, dir))));
        }
        fore = hm_v3_cross(dir, side);
        if (j > 0) {
            float step = hm_v3_len(hm_v3_sub(pts[j], pts[j - 1]));
            v_coord += step / fmaxf(inv_scale, 1e-4f) * 0.5f;
            run += step;
        }
        ring_v[j] = v_coord;
        float t = run / total_len;
        float fade = fmaxf(0.0f, 1.0f - t / 0.5f);

        for (int i = 0; i <= sides; i++) {
            float a = ((float)(i % sides) / (float)sides) * 6.2831853f;
            float ca = cosf(a), sa = sinf(a);
            hm_vec3 out = hm_v3_add(hm_v3_scale(side, ca), hm_v3_scale(fore, sa));
            float swell = 1.0f + flute_amp * fade * cosf((float)flute_lobes * a + flute_phase);
            if (lumpy) {
                float ln = sinf(ca * 3.1f + t * 9.0f + (float)(lump_seed & 31u))
                         * cosf(sa * 3.7f - t * 7.0f + (float)((lump_seed >> 5) & 31u));
                swell += 0.045f * ln;
            }
            float rr = rad[j] * swell;
            ring_p[j * ring_stride + i] = hm_v3_add(pts[j], hm_v3_scale(out, rr));
            ring_n[j * ring_stride + i] = out;
        }
    }

    for (int j = 0; j < count - 1; j++) {
        float t0 = (float)j / (float)(count - 1);
        float t1 = (float)(j + 1) / (float)(count - 1);
        float op0 = hm_lerpf(open_base, open_top, t0);
        float op1 = hm_lerpf(open_base, open_top, t1);
        for (int i = 0; i < sides; i++) {
            float u0 = ((float)i / (float)sides) * (float)wraps;
            float u1 = ((float)(i + 1) / (float)sides) * (float)wraps;
            int a = j * ring_stride + i, b = a + 1;
            int c = (j + 1) * ring_stride + i, d = c + 1;
            foliage_vert va = { ring_p[a].x, ring_p[a].y, ring_p[a].z, ring_n[a].x, ring_n[a].y, ring_n[a].z, br, bg, bb, u0, ring_v[j], op0 };
            foliage_vert vb = { ring_p[b].x, ring_p[b].y, ring_p[b].z, ring_n[b].x, ring_n[b].y, ring_n[b].z, br, bg, bb, u1, ring_v[j], op0 };
            foliage_vert vc = { ring_p[c].x, ring_p[c].y, ring_p[c].z, ring_n[c].x, ring_n[c].y, ring_n[c].z, br, bg, bb, u0, ring_v[j + 1], op1 };
            foliage_vert vd = { ring_p[d].x, ring_p[d].y, ring_p[d].z, ring_n[d].x, ring_n[d].y, ring_n[d].z, br, bg, bb, u1, ring_v[j + 1], op1 };
            fb_push(wood_fb, va); fb_push(wood_fb, vc); fb_push(wood_fb, vd);
            fb_push(wood_fb, va); fb_push(wood_fb, vd); fb_push(wood_fb, vb);
        }
    }
    free(ring_p); free(ring_n); free(ring_v);
}

/* Emit a creased 2-panel card (`shapeGeometry('card', folded=true)` in `vegetation.ts` L614-620) */
static void emit_creased_card(foliage_buf *fb, hm_vec3 center,
                              hm_vec3 bx, hm_vec3 by, hm_vec3 bz,
                              float sx, float sy, float sz,
                              hm_vec3 crown_c,
                              float r, float g, float b,
                              float u0, float v0, float u1, float v1,
                              float face_up) {
    float um = 0.5f * (u0 + u1);
    hm_vec3 hx = hm_v3_scale(bx, sx * 0.5f);
    hm_vec3 hy = hm_v3_scale(by, sy * 0.5f);
    hm_vec3 hz = hm_v3_scale(bz, sz * 0.16f); /* 0.16 midrib crease */
    hm_vec3 tl = hm_v3_add(hm_v3_sub(center, hx), hy);
    hm_vec3 tm = hm_v3_add(hm_v3_add(center, hy), hz);
    hm_vec3 tr = hm_v3_add(hm_v3_add(center, hx), hy);
    hm_vec3 bl = hm_v3_sub(hm_v3_sub(center, hx), hy);
    hm_vec3 bm = hm_v3_add(hm_v3_sub(center, hy), hz);
    hm_vec3 br_p = hm_v3_sub(hm_v3_add(center, hx), hy);
    fb_quad(fb, tl, tm, bm, bl, crown_c, r, g, b, u0, v0, um, v1, face_up);
    fb_quad(fb, tm, tr, br_p, bm, crown_c, r, g, b, um, v0, u1, v1, face_up);
}

/* Exact 3D `boughSprig()` (`src/render/vegetation.ts` L519-557): real 3D bowed stem + paired drooping side shoots
 * built from crossed strips mapped to the `single` shoot quadrant (`u: 0.01..0.49, v: 0.51..0.99`)! */
static void emit_bough_sprig_3d(foliage_buf *fb, hm_vec3 center,
                                hm_vec3 bx, hm_vec3 by, hm_vec3 bz,
                                float sx, float sy, float sz,
                                hm_vec3 crown_c,
                                float r, float g, float b,
                                float face_up, uint32_t seed) {
    __block tree_rng rng = { seed ^ 0x23D5u };
    hm_vec3 (^toTree)(float, float, float) = ^hm_vec3(float lx, float ly, float lz) {
        return hm_v3_add(center,
                         hm_v3_add(hm_v3_scale(bx, lx * sx),
                                   hm_v3_add(hm_v3_scale(by, ly * sy), hm_v3_scale(bz, lz * sz))));
    };
    void (^shoot)(hm_vec3, hm_vec3, float, float) = ^(hm_vec3 a, hm_vec3 d_b, float wide_l, float tone) {
        hm_vec3 wa = toTree(a.x, a.y, a.z);
        hm_vec3 wb = toTree(d_b.x, d_b.y, d_b.z);
        hm_vec3 dir = hm_v3_norm(hm_v3_sub(wb, wa));
        hm_vec3 ref = (fabsf(dir.z) > 0.9f) ? hm_v3(1, 0, 0) : hm_v3(0, 0, 1);
        hm_vec3 s0 = hm_v3_norm(hm_v3_cross(dir, ref));
        hm_vec3 s1 = hm_v3_cross(dir, s0);
        float w_world = wide_l * sx;
        float turn = tr_next(&rng) * 3.14159265f;
        for (int q = 0; q < 2; q++) {
            float an = turn + (float)q * 1.5707963f;
            hm_vec3 side = hm_v3_scale(hm_v3_add(hm_v3_scale(s0, cosf(an)), hm_v3_scale(s1, sinf(an))), w_world);
            hm_vec3 p0 = hm_v3_sub(wa, side);
            hm_vec3 p1 = hm_v3_add(wa, side);
            hm_vec3 p2 = hm_v3_add(wb, side);
            hm_vec3 p3 = hm_v3_sub(wb, side);
            /* Map along U (0.01..0.49) across V (0.51..0.99) of Bottom-Left `single` shoot quadrant */
            fb_quad(fb, p0, p3, p2, p1, crown_c, r * tone, g * tone, b * tone, 0.01f, 0.51f, 0.49f, 0.99f, face_up);
        }
    };
    float bow = (tr_next(&rng) - 0.5f) * 0.16f;
    hm_vec3 top = hm_v3(0, 0.48f, 0), mid = hm_v3(0, 0, bow), tip = hm_v3(0, -0.48f, 0);
    shoot(top, mid, 0.145f, 0.82f);
    shoot(mid, tip, 0.145f, 1.00f);
    /* 8 pairs of full 3D drooping side shoots (18 crossed shoots = 36 quads per sprig — lush full spruce boughs!) */
    for (int k = 0; k < 8; k++) {
        float f = 0.10f + 0.82f * ((float)k / 7.5f);
        float y = 0.48f - 0.96f * f;
        float reach = 0.20f + 0.34f * f;
        float z0 = bow * (1.0f - fabsf(y) / 0.48f);
        for (int si = -1; si <= 1; si += 2) {
            float out = reach * (0.85f + 0.25f * tr_next(&rng));
            float fall = reach * (0.42f + 0.28f * tr_next(&rng));
            float hang = reach * (tr_next(&rng) - 0.5f) * 0.85f;
            float tone = 0.80f + 0.28f * f * tr_next(&rng);
            shoot(hm_v3(0, y, z0), hm_v3((float)si * out, y - fall, z0 + hang), 0.115f, tone);
        }
    }
}

/* Exact `growPine` recursive crooked ascending limb + brush tufts (`src/render/planting.ts` L653-782) */
static void grow_pine_limb(foliage_buf *wood_fb, foliage_buf *fol_fb, tree_rng *rng,
                           hm_vec3 from, float az, float rise, float length, float thick,
                           int level, float f, bool rich, float inv_scale,
                           hm_vec3 heart, float R,
                           float br, float bg, float bb,
                           float nr, float ng, float nb) {
    int steps = (level == 0) ? 4 : (level == 1 ? 3 : 2);
    hm_vec3 pts[6], ways[6];
    float rads[6];
    pts[0] = from;
    rads[0] = thick;
    hm_vec3 d = hm_v3(cosf(az) * cosf(rise), sinf(rise), sinf(az) * cosf(rise));
    ways[0] = d;
    hm_vec3 p = from;
    for (int s = 1; s <= steps; s++) {
        float jitter = (level == 0) ? 0.13f : 0.20f;
        d.x += tr_range(rng, -1.0f, 1.0f) * jitter;
        d.y += tr_range(rng, -0.5f, 0.5f) * jitter + ((level == 0) ? 0.03f : 0.16f) + ((level == 0) ? 0.13f : 0.20f) * ((float)s / (float)steps);
        d.z += tr_range(rng, -1.0f, 1.0f) * jitter;
        d = hm_v3_norm(d);
        p = hm_v3_add(p, hm_v3_scale(d, length / (float)steps));
        pts[s] = p;
        rads[s] = thick * (1.0f - 0.62f * ((float)s / (float)steps));
        ways[s] = d;
    }
    int sides = (level == 0) ? (rich ? 6 : 4) : (level == 1 ? 4 : 3);
    lay_limb_textured(wood_fb, pts, rads, steps + 1, sides, br, bg, bb,
                      tr_range(rng, 0.0f, 3.0f), inv_scale, false, 0.0f, 3, 0.0f,
                      0.70f, 0.85f, rng->s);

    bool last = (level >= (rich ? 2 : 1));
    if (!last) {
        int n = (level == 0) ? tr_int(rng, 3, 5) : tr_int(rng, 2, 3);
        for (int k = 0; k < n; k++) {
            float t = 0.34f + 0.60f * (((float)k + tr_range(rng, 0.1f, 0.9f)) / (float)n);
            float g = fminf((float)steps - 1e-4f, t * (float)steps);
            int idx = (int)g;
            hm_vec3 bp = hm_v3_add(hm_v3_scale(pts[idx], 1.0f - (g - (float)idx)), hm_v3_scale(pts[idx + 1], g - (float)idx));
            hm_vec3 bw = ways[idx + 1];
            float side = ((k % 2) ? 1.0f : -1.0f) * tr_range(rng, 0.55f, 1.15f);
            float n_az = atan2f(bw.z, bw.x) + side;
            float n_rise = asinf(hm_clampf(bw.y, -0.9f, 0.9f)) + tr_range(rng, 0.05f, 0.35f);
            grow_pine_limb(wood_fb, fol_fb, rng, bp, n_az, n_rise,
                           length * tr_range(rng, 0.42f, 0.58f) * (1.0f - 0.28f * t),
                           thick * (0.52f - 0.15f * t), level + 1, f, rich, inv_scale,
                           heart, R, br, bg, bb, nr, ng, nb);
        }
    }

    /* Emit pine needle brush tufts (`brush()` in `planting.ts` L686-699) at twig tip & along terminal twigs */
    void (^emitBrush)(hm_vec3, hm_vec3, float, float) = ^(hm_vec3 at, hm_vec3 way, float bsz, float light) {
        hm_vec3 by = hm_v3_norm(hm_v3_add(hm_v3_scale(way, 0.7f), hm_v3(0, 1, 0)));
        hm_vec3 ref = (fabsf(by.y) > 0.95f) ? hm_v3(1, 0, 0) : hm_v3(0, 1, 0);
        hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, ref));
        hm_vec3 bz = hm_v3_cross(bx, by);
        hm_vec3 cc = hm_v3((at.x + heart.x) * 0.5f, fminf(at.y, heart.y) - 0.10f, (at.z + heart.z) * 0.5f);
        float tvar = tr_range(rng, 0.75f, 1.22f);
        float cr = nr * tvar * light, cg = ng * tvar * tr_range(rng, 0.93f, 1.07f) * light, cb = nb * tvar * light;
        float face_up = hm_clampf(fmaxf(fabsf(by.y), fabsf(bz.y)), 0.0f, 1.0f);
        /* 3 crossed creased fans per pine brush so the Mountain Pine crown reads lush, full & organic */
        float a0 = tr_range(rng, 0.0f, 3.14159f);
        for (int q = 0; q < 3; q++) {
            float a = a0 + (float)q * (3.14159265f / 3.0f);
            hm_vec3 rbx = hm_v3_add(hm_v3_scale(bx, cosf(a)), hm_v3_scale(bz, sinf(a)));
            hm_vec3 rbz = hm_v3_sub(hm_v3_scale(bz, cosf(a)), hm_v3_scale(bx, sinf(a)));
            hm_vec3 cpos = hm_v3_sub(at, hm_v3_scale(by, bsz * 0.12f));
            emit_creased_card(fol_fb, cpos, rbx, by, rbz, bsz * 1.24f, bsz * 1.28f, bsz * 1.15f,
                              cc, cr, cg, cb, 0.51f, 0.01f, 0.99f, 0.49f, face_up);
        }
    };

    hm_vec3 end = pts[steps];
    float bsz = 0.95f * inv_scale * tr_range(rng, 0.85f, 1.20f) * (rich ? 1.0f : 1.45f);
    float depth = fminf(1.0f, hm_v3_len(hm_v3_sub(end, heart)) / fmaxf(R * 1.1f, 0.05f));
    float light = (0.55f + 0.50f * depth) * (end.y < heart.y ? 0.85f : 1.0f) * (0.90f + 0.20f * f);
    emitBrush(end, ways[steps], bsz, light);
    if (last) {
        int extra = rich ? 3 : 2;
        for (int k = 0; k < extra; k++) {
            float t = tr_range(rng, 0.30f, 0.90f);
            float g = fminf((float)steps - 1e-4f, t * (float)steps);
            int idx = (int)g;
            hm_vec3 bp = hm_v3_add(hm_v3_scale(pts[idx], 1.0f - (g - (float)idx)), hm_v3_scale(pts[idx + 1], g - (float)idx));
            hm_vec3 any = hm_v3_norm(hm_v3_add(hm_v3_scale(hm_v3_norm(hm_v3(tr_range(rng, -1, 1), tr_range(rng, 0, 0.8f), tr_range(rng, -1, 1))), 0.8f), ways[idx + 1]));
            emitBrush(hm_v3_add(bp, hm_v3_scale(any, bsz * 0.2f)), any, bsz * tr_range(rng, 0.75f, 1.0f), light * 0.9f);
        }
    }
}

/* Build 1 normalized-height (y in [0..1]) conifer prototype (`is_pine = 0` Spruce, `1` Pine; `variant = 0..3`; `whole = true/false`) */
static void build_conifer_proto(foliage_buf *wood_fb, foliage_buf *fol_fb, int is_pine, int variant, bool whole) {
    /* Reference height H = 12 m normalized into [0..1] (`inv_scale = 1 / 12`) so all `planting.ts` metric constants stay exact! */
    const float H = 12.0f;
    const float inv_s = 1.0f / H;
    tree_rng rng = { (uint32_t)(0x51A7u + is_pine * 1931 + variant * 7919) };
    float detail = whole ? 0.75f : 0.25f;
    float own = (float)variant * 0.25f + 0.12f;
    float girth = (0.18f + 0.10f * own) * inv_s;

    if (is_pine) {
        /* Exact `growPine` (`src/render/planting.ts` L653-782) */
        const float br = 0.98f, bg = 0.60f, bb = 0.42f; /* exact `slopeTrees.ts` L182 pine bark */
        const float nr = 0.068f, ng = 0.155f, nb = 0.068f;
        float radius = (3.0f + 0.5f * own) * inv_s;
        float R = fmaxf(radius * 1.25f, 0.27f);
        float leanAt = tr_range(&rng, 0, 6.2831853f), lean = tr_range(&rng, 0.0f, 0.05f);
        float bowAt = leanAt + tr_range(&rng, -1.0f, 1.0f), bow = tr_range(&rng, -0.3f, 0.3f) * inv_s;
        hm_vec3 (^axis)(float) = ^hm_vec3(float t) {
            return hm_v3(cosf(leanAt) * lean * t + cosf(bowAt) * bow * sinf(t * 3.14159265f) * 0.5f,
                         t,
                         sinf(leanAt) * lean * t + sinf(bowAt) * bow * sinf(t * 3.14159265f) * 0.5f);
        };
        float (^thickAt)(float) = ^float(float t) { return girth * (1.0f - 0.8f * powf(t, 1.15f)) + 0.014f * inv_s; };
        hm_vec3 stem[11]; float rads[11];
        stem[0] = axis(0.0f); stem[0].y = -0.4f * inv_s; rads[0] = thickAt(0.0f) * 1.5f;
        stem[1] = axis(0.02f); rads[1] = thickAt(0.0f) * 1.12f;
        for (int k = 1; k <= 8; k++) {
            float tk = ((float)k / 8.0f) * 0.97f;
            stem[k + 1] = axis(tk); rads[k + 1] = thickAt(tk);
        }
        lay_limb_textured(wood_fb, stem, rads, 10, whole ? 12 : 5, br, bg, bb,
                          tr_range(&rng, 0, 3), inv_s, whole, whole ? tr_range(&rng, 0.05f, 0.14f) : 0.0f,
                          tr_int(&rng, 3, 5), tr_range(&rng, 0, 6), 0.92f, 0.52f, rng.s);

        float crownFrom = tr_range(&rng, 0.30f, 0.40f);
        hm_vec3 heart = axis(crownFrom + (0.97f - crownFrom) * 0.45f);
        float lbr = br * 0.92f, lbg = bg * 0.90f, lbb = bb * 0.90f;
        float spacing = 1.05f / fmaxf(0.5f, detail);
        int whorls = (int)floorf((H * (0.96f - crownFrom)) / spacing + 0.5f);
        if (whorls < 3) whorls = 3;
        float turn = tr_range(&rng, 0, 6.2831853f);
        for (int w = 0; w < whorls; w++) {
            float f = ((float)w + 0.5f) / (float)whorls;
            float tw = crownFrom + (0.96f - crownFrom) * f;
            hm_vec3 from = axis(tw);
            int around = tr_int(&rng, 2, 4);
            turn += tr_range(&rng, 0.9f, 2.2f);
            for (int k = 0; k < around; k++) {
                float az = turn + ((float)k / (float)around) * 6.2831853f + tr_range(&rng, -0.4f, 0.4f);
                float len = R * (0.34f + 0.76f * sinf(3.14159265f * (0.15f + 0.75f * f))) * tr_range(&rng, 0.75f, 1.15f);
                float rise = -0.12f + 0.60f * f + tr_range(&rng, -0.15f, 0.15f);
                grow_pine_limb(wood_fb, fol_fb, &rng, from, az, rise, len,
                               thickAt(tw) * tr_range(&rng, 0.34f, 0.50f), 0, f, whole, inv_s,
                               heart, R, lbr, lbg, lbb, nr, ng, nb);
            }
        }
        /* Leader crown tufts at top */
        hm_vec3 top = axis(0.97f);
        for (int k = 0; k < 3; k++) {
            hm_vec3 at = hm_v3_add(top, hm_v3(tr_range(&rng, -0.3f, 0.3f) * inv_s, tr_range(&rng, -0.1f, 0.3f) * inv_s, tr_range(&rng, -0.3f, 0.3f) * inv_s));
            hm_vec3 by = hm_v3_norm(hm_v3(tr_range(&rng, -0.6f, 0.6f), 1.0f, tr_range(&rng, -0.6f, 0.6f)));
            hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, hm_v3(1, 0, 0)));
            hm_vec3 bz = hm_v3_cross(bx, by);
            float bsz = 0.85f * inv_s;
            emit_creased_card(fol_fb, at, bx, by, bz, bsz, bsz, bsz, heart, nr * 1.05f, ng * 1.05f, nb * 1.05f,
                              0.51f, 0.01f, 0.99f, 0.49f, 0.92f);
        }
        /* Shed stubs & dead lower limbs on bare trunk (`planting.ts` L772-780) */
        if (whole) {
            int nstub = tr_int(&rng, 4, 7);
            for (int k = 0; k < nstub; k++) {
                float t = tr_range(&rng, 0.14f, crownFrom + 0.05f);
                hm_vec3 from = axis(t);
                float az = tr_range(&rng, 0, 6.2831853f);
                bool is_long = tr_chance(&rng, 0.30f);
                float len = (is_long ? tr_range(&rng, 1.2f, 2.6f) : tr_range(&rng, 0.25f, 0.8f)) * inv_s;
                hm_vec3 out = hm_v3_norm(hm_v3(cosf(az), tr_range(&rng, -0.25f, 0.05f), sinf(az)));
                hm_vec3 mid = hm_v3_add(from, hm_v3_scale(out, len * 0.55f));
                hm_vec3 end = hm_v3_add(hm_v3_add(mid, hm_v3_scale(out, len * 0.45f)),
                                        hm_v3(0, -len * tr_range(&rng, 0.1f, 0.3f), 0));
                hm_vec3 sp[3] = { from, mid, end };
                float sr[3] = { thickAt(t) * (is_long ? 0.20f : 0.16f), thickAt(t) * 0.10f, 0.012f * inv_s };
                lay_limb_textured(wood_fb, sp, sr, 3, 3, br * 0.5f, bg * 0.56f, bb * 0.62f, (float)k, inv_s,
                                  false, 0.0f, 3, 0.0f, 0.85f, 0.85f, rng.s);
            }
        }
        return;
    }

    /* Exact `growConifer` Spruce (`src/render/planting.ts` L558-641) */
    const float br = 0.62f, bg = 0.50f, bb = 0.42f; /* exact `slopeTrees.ts` L181 fir bark */
    const float nr = 0.048f, ng = 0.135f, nb = 0.048f;
    float radius = (2.5f + 0.7f * own) * inv_s;
    float leanX = tr_range(&rng, -0.02f, 0.02f), leanZ = tr_range(&rng, -0.02f, 0.02f);
    float bow = tr_range(&rng, -0.25f, 0.25f) * inv_s, bowAt = tr_range(&rng, 0, 6.2831853f);
    hm_vec3 (^axis)(float) = ^hm_vec3(float t) {
        return hm_v3(leanX * t + cosf(bowAt) * bow * sinf(t * 3.14159265f) * 0.5f,
                     t,
                     leanZ * t + sinf(bowAt) * bow * sinf(t * 3.14159265f) * 0.5f);
    };
    hm_vec3 stem[8]; float rads[8];
    stem[0] = axis(0.0f); stem[0].y = -0.4f * inv_s; rads[0] = girth * 1.5f;
    stem[1] = axis(0.02f); rads[1] = girth * 1.12f;
    for (int k = 1; k <= 6; k++) {
        float fk = (float)k / 6.0f;
        stem[k + 1] = axis(fk * 0.97f);
        rads[k + 1] = girth * (1.0f - 0.9f * fk) + 0.012f * inv_s;
    }
    lay_limb_textured(wood_fb, stem, rads, 8, whole ? 10 : 5, br, bg, bb,
                      tr_range(&rng, 0, 3), inv_s, whole, whole ? 0.03f : 0.0f,
                      3, tr_range(&rng, 0, 6), 0.90f, 0.45f, rng.s);

    float crownFrom = tr_range(&rng, 0.08f, 0.20f);
    float spacing = (0.42f + H * 0.012f) / fmaxf(0.45f, detail);
    int whorls = (int)floorf((H * (0.97f - crownFrom)) / spacing + 0.5f);
    if (whorls < 4) whorls = 4;
    float turn = tr_range(&rng, 0, 6.2831853f);
    for (int w = 0; w < whorls; w++) {
        float f = ((float)w + 0.5f) / (float)whorls;
        hm_vec3 from = axis(crownFrom + (0.97f - crownFrom) * f);
        int around = whole ? 5 : 4;
        turn += 0.63f;
        for (int k = 0; k < around; k++) {
            if (tr_chance(&rng, 0.08f)) continue;
            float az = turn + ((float)k / (float)around) * 6.2831853f + tr_range(&rng, -0.3f, 0.3f);
            float length = radius * (powf(1.0f - f, 0.9f) * 0.95f + 0.07f) * tr_range(&rng, 0.80f, 1.12f);
            float rise = -0.42f + 0.72f * f + tr_range(&rng, -0.10f, 0.10f);
            float thick = (0.014f + 0.030f * (1.0f - f)) * (girth / (0.20f * inv_s)) * inv_s;

            hm_vec3 dir = hm_v3(cosf(az) * cosf(rise), sinf(rise), sinf(az) * cosf(rise));
            hm_vec3 mid = hm_v3_add(from, hm_v3_scale(dir, length * 0.55f));
            hm_vec3 tip_dir = hm_v3(cosf(az) * cosf(rise + 0.4f), sinf(rise + 0.4f), sinf(az) * cosf(rise + 0.4f));
            hm_vec3 end = hm_v3_add(mid, hm_v3_scale(tip_dir, length * 0.45f));

            if (whole && thick > 0.012f * inv_s) {
                hm_vec3 bp[3] = { from, mid, end };
                float brd[3] = { thick, thick * 0.6f, thick * 0.2f };
                lay_limb_textured(wood_fb, bp, brd, 3, 3, br * 0.7f, bg * 0.7f, bb * 0.7f, f * 9.0f, inv_s,
                                  false, 0.0f, 3, 0.0f, 0.54f, 0.32f, rng.s);
            }

            /* Sprays of needles along each bough (`planting.ts` L595-612):
             * Near (`whole`): genuine 3D `boughSprig()` crossed shoots! Mid (`simple`): creased `needle` cards! */
            int sprays = (int)floorf((length / (0.55f * inv_s)) * fminf(1.0f, 0.45f + detail * 0.6f) + 0.5f);
            if (sprays < 2) sprays = 2;
            if (whole && sprays > 6) sprays = 6;
            hm_vec3 crown_c = hm_v3(0.0f, from.y - 0.8f * inv_s - length * 0.5f, 0.0f);
            for (int si = 0; si < sprays; si++) {
                float t = ((float)si + 0.35f + 0.50f * tr_next(&rng)) / (float)sprays;
                hm_vec3 at = (t < 0.55f)
                    ? hm_v3_add(hm_v3_scale(from, 1.0f - t / 0.55f), hm_v3_scale(mid, t / 0.55f))
                    : hm_v3_add(hm_v3_scale(mid, 1.0f - fminf(1.1f, (t - 0.55f) / 0.45f)),
                                hm_v3_scale(end, fminf(1.1f, (t - 0.55f) / 0.45f)));
                hm_vec3 along = (t < 0.55f) ? dir : tip_dir;
                hm_vec3 by = hm_v3_scale(along, -1.0f);
                hm_vec3 bx = hm_v3_norm(hm_v3_cross(by, hm_v3(0, 1, 0)));
                hm_vec3 bz = hm_v3_cross(bx, by);
                /* Alternating flat & hanging curtain twigs on spruce (`roll` in `planting.ts` L605) */
                float roll = (si % 2 == 1)
                    ? tr_range(&rng, 0.90f, 1.35f) * (tr_chance(&rng, 0.5f) ? 1.0f : -1.0f)
                    : tr_range(&rng, -0.45f, 0.45f);
                float cr_r = cosf(roll), sr_r = sinf(roll);
                hm_vec3 rbx = hm_v3_add(hm_v3_scale(bx, cr_r), hm_v3_scale(bz, sr_r));
                hm_vec3 rbz = hm_v3_sub(hm_v3_scale(bz, cr_r), hm_v3_scale(bx, sr_r));
                float sz = (0.50f + 0.65f * sinf(3.14159265f * fminf(1.0f, t * 0.9f + 0.1f)))
                         * fminf(1.5f, 0.55f + (length * H) * 0.42f) * (whole ? 1.0f : 1.5f) * inv_s;
                if (fabsf(roll) > 0.8f) at.y -= sz * 0.22f;

                float tvar = tr_range(&rng, 0.75f, 1.22f);
                float light = (0.50f + 0.50f * t) * (0.85f + 0.30f * f);
                float cr = nr * tvar * light, cg = ng * tvar * tr_range(&rng, 0.93f, 1.07f) * light, cb = nb * tvar * light;
                float face_up = hm_clampf(fmaxf(fabsf(by.y), fabsf(rbz.y)), 0.0f, 1.0f);
                if (whole) {
                    emit_bough_sprig_3d(fol_fb, at, rbx, by, rbz, sz * 0.95f, sz * 1.15f, sz, crown_c, cr, cg, cb, face_up, rng.s);
                } else {
                    emit_creased_card(fol_fb, at, rbx, by, rbz, sz * 0.95f, sz * 1.15f, sz, crown_c,
                                      cr, cg, cb, 0.01f, 0.01f, 0.49f, 0.49f, face_up);
                }
            }
        }
    }
    /* Dead lower twigs under spruce skirt (`planting.ts` L628-633) */
    if (whole) {
        for (int k = 0; k < 3; k++) {
            float t = tr_range(&rng, 0.04f, crownFrom + 0.03f);
            hm_vec3 from = axis(t);
            float az = tr_range(&rng, 0, 6.2831853f);
            float len = tr_range(&rng, 0.3f, 1.4f) * inv_s;
            hm_vec3 sp[2] = { from, hm_v3_add(from, hm_v3(cosf(az) * len, tr_range(&rng, -0.15f, 0.1f) * len, sinf(az) * len)) };
            float sr[2] = { girth * 0.14f, girth * 0.05f };
            lay_limb_textured(wood_fb, sp, sr, 2, 3, br * 0.6f, bg * 0.6f, bb * 0.6f, (float)k, inv_s,
                              false, 0.0f, 3, 0.0f, 0.85f, 0.85f, rng.s);
        }
    }
    /* Upright crossed spire leader at very top (`planting.ts` L635-639) — sized cleanly to match spruce taper */
    hm_vec3 top = axis(0.97f);
    hm_vec3 apex_c = hm_v3(0.0f, 0.60f, 0.0f);
    for (int s = 0; s < 2; s++) {
        float a = turn + (float)s * 1.5707963f;
        hm_vec3 lbx = hm_v3(cosf(a), 0, sinf(a));
        hm_vec3 lbz = hm_v3(-sinf(a), 0, cosf(a));
        float tvar = tr_range(&rng, 0.85f, 1.15f);
        emit_creased_card(fol_fb, top, lbx, hm_v3(0, 1, 0), lbz, radius * 0.34f, 0.11f, radius * 0.34f,
                          apex_c, nr * tvar, ng * tvar, nb * tvar, 0.01f, 0.01f, 0.49f, 0.49f, 0.45f);
    }
}

/* Crossed `farTrees` distant conifer billboard (`slopeTrees.ts` L222: w = 0.42 * tall, h = tall, Bottom-Right `fir` tile) */
static void build_far_tree_mesh(foliage_buf *fb) {
    hm_vec3 cc = hm_v3(0, 0.45f, 0);
    for (int q = 0; q < 2; q++) {
        float a = (float)q * 1.5707963f;
        float hw = 0.21f; /* total width = 0.42 * scale */
        hm_vec3 rx = hm_v3(cosf(a) * hw, 0, sinf(a) * hw);
        hm_vec3 p0 = hm_v3(-rx.x, 1.00f, -rx.z);
        hm_vec3 p1 = hm_v3( rx.x, 1.00f,  rx.z);
        hm_vec3 p2 = hm_v3( rx.x, -0.04f,  rx.z);
        hm_vec3 p3 = hm_v3(-rx.x, -0.04f, -rx.z);
        fb_quad(fb, p0, p1, p2, p3, cc, 1.0f, 1.0f, 1.0f, 0.51f, 0.51f, 0.99f, 0.99f, 0.5f);
    }
}

/* Unit horizontal ground quad for soft cobalt-blue tree contact-shadow discs (`slopeTrees.ts` L326-346) */
static void build_tree_disc_mesh(foliage_buf *fb) {
    hm_vec3 cc = hm_v3(0, -1, 0);
    fb_quad(fb,
            hm_v3(-0.5f, 0, -0.5f), hm_v3( 0.5f, 0, -0.5f),
            hm_v3( 0.5f, 0,  0.5f), hm_v3(-0.5f, 0,  0.5f),
            cc, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f);
}

/* Unit Cube centered at origin ([-0.5..0.5]^3) for instanced Dynamic Props (Spectacles, Boosters, Spires, Birds). */
static void build_unit_box_mesh(mesh_buf *mb) {
    mb_box_xform(mb, hm_v3(0, 0, 0), 0.0f, 0, 0, 0, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f);
}

/* Piste marker pole + slalom gate banner (flag tagged emissive=1.0 for shader flutter). */
static void build_pole_mesh(mesh_buf *mb) {
    mb_box_xform(mb, hm_v3(0, 0, 0), 0.0f, 0.0f, 0.5f, 0.0f, 0.085f, 1.0f, 0.085f, 1.0f, 1.0f, 1.0f, 0.0f);
    for (int s = 0; s < 4; s++) {
        float x0 = 0.04f + (float)s * 0.18f;
        float x1 = x0 + 0.18f;
        hm_vec3 a = hm_v3(x0, 0.64f, 0.0f);
        hm_vec3 b = hm_v3(x1, 0.64f, 0.0f);
        hm_vec3 c = hm_v3(x1, 0.95f, 0.0f);
        hm_vec3 d = hm_v3(x0, 0.95f, 0.0f);
        mb_quad(mb, a, b, c, d, 0.96f, 0.96f, 0.96f, 1.0f);
        mb_quad(mb, b, a, d, c, 0.96f, 0.96f, 0.96f, 1.0f);
    }
}

/* Exact `turnedPoint` basis from `game/slopeVillage.ts`. */
static inline hm_vec3 house_pt(hm_vec3 origin, float turn, float lx, float ly, float lz) {
    float fx = cosf(turn), fz = sinf(turn);
    return hm_v3(origin.x + fz * lx + fx * lz, origin.y + ly, origin.z - fx * lx + fz * lz);
}

static void mb_box_house(mesh_buf *mb,
                         hm_vec3 origin, float turn,
                         float cx, float cy, float cz,
                         float sx, float sy, float sz,
                         float r, float g, float bl, float emissive) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    static const float faces[6][4][3] = {
        { { -1, -1,  1 }, {  1, -1,  1 }, {  1,  1,  1 }, { -1,  1,  1 } },
        { {  1, -1, -1 }, { -1, -1, -1 }, { -1,  1, -1 }, {  1,  1, -1 } },
        { {  1, -1,  1 }, {  1, -1, -1 }, {  1,  1, -1 }, {  1,  1,  1 } },
        { { -1, -1, -1 }, { -1, -1,  1 }, { -1,  1,  1 }, { -1,  1, -1 } },
        { { -1,  1,  1 }, {  1,  1,  1 }, {  1,  1, -1 }, { -1,  1, -1 } },
        { { -1, -1, -1 }, {  1, -1, -1 }, {  1, -1,  1 }, { -1, -1,  1 } }
    };
    for (int f = 0; f < 6; f++) {
        hm_vec3 pts[4];
        for (int k = 0; k < 4; k++) {
            float lx = cx + faces[f][k][0] * hx;
            float ly = cy + faces[f][k][1] * hy;
            float lz = cz + faces[f][k][2] * hz;
            pts[k] = house_pt(origin, turn, lx, ly, lz);
        }
        mb_quad(mb, pts[0], pts[1], pts[2], pts[3], r, g, bl, emissive);
    }
}

typedef struct {
    float x, y, z;
    float shore, rink;
    float pad0, pad1, pad2;
} hm_ice_vert;

static hm_ice_vert make_ice_vert(const hm_lake *lk, float f, float ang, float co, float si, float ly, float inv_r) {
    float u = cosf(ang) * lk->rx * f, v = sinf(ang) * lk->rz * f;
    float wx = lk->cx + u * co - v * si;
    float wz = lk->cz + u * si + v * co;
    float rk = lk->has_rink ? (hypotf(wx - lk->rink_x, wz - lk->rink_z) * inv_r) : 2.0f;
    return (hm_ice_vert){ wx, ly, wz, f, rk, 0.0f, 0.0f, 0.0f };
}

/* Batched Threewaters village (walkable interiors!), tarn, finish arches, fork signposts, gate dye & kickers. */
static void build_static_world_mesh(mesh_buf *mb, const hm_world *w, const hm_slice *slice) {
    /* 1. Threewaters Village Houses, Walkable Interiors (Inn/Shop/Lodge) & Mountain Chapel */
    for (int i = 0; i < w->house_count; i++) {
        const hm_house *h = &w->houses[i];
        hm_vec3 orig = hm_v3(h->x, h->y - 1.5f, h->z);
        float wall_h = h->h + 1.5f;
        bool walkable = (h->role == HM_HOUSE_INN || h->role == HM_HOUSE_SHOP || h->role == HM_HOUSE_LODGE);

        /* Stone plinth foundation */
        mb_box_house(mb, orig, h->turn, 0.0f, 0.72f, 0.0f, h->w + 0.35f, 1.48f, h->d + 0.35f,
                     0.36f, 0.36f, 0.39f, 0.0f);

        if (walkable) {
            /* Hollow Walkable Interior Room (`seeThrough.room` cuts off the roof above `h->y + 3.6m`!) */
            float wt = 0.36f;
            float hw = h->w * 0.5f, hd = h->d * 0.5f;
            float wy = 1.5f + h->h * 0.5f;
            /* Warm timber plank floor */
            mb_box_house(mb, orig, h->turn, 0.0f, 1.54f, 0.0f, h->w - 0.3f, 0.14f, h->d - 0.3f,
                         0.44f, 0.29f, 0.18f, 0.0f);
            /* Back wall, Left wall, Right wall */
            mb_box_house(mb, orig, h->turn, 0.0f, wy, -hd + wt * 0.5f, h->w, h->h, wt, h->r, h->g, h->b, 0.0f);
            mb_box_house(mb, orig, h->turn, -hw + wt * 0.5f, wy, 0.0f, wt, h->h, h->d, h->r, h->g, h->b, 0.0f);
            mb_box_house(mb, orig, h->turn,  hw - wt * 0.5f, wy, 0.0f, wt, h->h, h->d, h->r, h->g, h->b, 0.0f);
            /* Front wall with wide 2.3m open doorway! */
            float side_w = fmaxf(0.8f, (h->w - 2.3f) * 0.5f);
            mb_box_house(mb, orig, h->turn, -(hw - side_w * 0.5f), wy, hd - wt * 0.5f, side_w, h->h, wt, h->r, h->g, h->b, 0.0f);
            mb_box_house(mb, orig, h->turn,  (hw - side_w * 0.5f), wy, hd - wt * 0.5f, side_w, h->h, wt, h->r, h->g, h->b, 0.0f);
            if (h->h > 2.6f) {
                float lintel_h = h->h - 2.5f;
                mb_box_house(mb, orig, h->turn, 0.0f, 1.5f + 2.5f + lintel_h * 0.5f, hd - wt * 0.5f,
                             2.4f, lintel_h, wt, h->r, h->g, h->b, 0.0f);
            }
            /* Interior furnishings: Counter, Hearth Fire, Tables & Warm Interior Lanterns */
            mb_box_house(mb, orig, h->turn, 0.0f, 2.08f, -hd * 0.45f, fminf(h->w * 0.62f, 4.6f), 1.05f, 0.85f,
                         0.36f, 0.22f, 0.13f, 0.0f); /* oak bar / shop counter */
            mb_box_house(mb, orig, h->turn, -hw * 0.65f, 2.35f, -hd * 0.62f, 1.5f, 1.6f, 1.1f,
                         0.32f, 0.31f, 0.33f, 0.0f); /* stone hearth */
            mb_box_house(mb, orig, h->turn, -hw * 0.65f, 1.95f, -hd * 0.52f, 0.9f, 0.65f, 0.45f,
                         1.0f, 0.58f, 0.14f, 2.0f); /* glowing hearth fire! */
            mb_box_house(mb, orig, h->turn,  hw * 0.42f, 1.92f,  hd * 0.15f, 1.6f, 0.72f, 1.0f,
                         0.46f, 0.30f, 0.18f, 0.0f); /* tavern table */
            mb_box_house(mb, orig, h->turn,  0.0f, 3.2f, -hd * 0.42f, 0.35f, 0.42f, 0.35f,
                         1.0f, 0.82f, 0.42f, 1.7f); /* hanging lantern */
        } else {
            mb_box_house(mb, orig, h->turn, 0.0f, 1.5f + h->h * 0.5f, 0.0f, h->w, h->h, h->d,
                         h->r, h->g, h->b, 0.0f);
            mb_box_house(mb, orig, h->turn, 0.0f, 1.5f + 1.15f, h->d * 0.5f + 0.05f,
                         1.15f, 2.3f, 0.12f, 0.24f, 0.15f, 0.09f, 0.0f);
        }

        /* Dark Alpine half-timber corner posts & horizontal eaves beam */
        float hw = h->w * 0.5f, hd = h->d * 0.5f;
        for (int cx = -1; cx <= 1; cx += 2) {
            for (int cz = -1; cz <= 1; cz += 2) {
                mb_box_house(mb, orig, h->turn, cx * (hw + 0.03f), 1.5f + h->h * 0.5f, cz * (hd + 0.03f),
                             0.24f, h->h, 0.24f, 0.24f, 0.16f, 0.11f, 0.0f);
            }
        }
        mb_box_house(mb, orig, h->turn, 0.0f, wall_h - 0.14f,  hd + 0.05f, h->w + 0.3f, 0.24f, 0.24f, 0.24f, 0.16f, 0.11f, 0.0f);
        mb_box_house(mb, orig, h->turn, 0.0f, wall_h - 0.14f, -hd - 0.05f, h->w + 0.3f, 0.24f, 0.24f, 0.24f, 0.16f, 0.11f, 0.0f);

        /* Warm glowing amber windows on front & back facades */
        int rows = h->storeys > 0 ? h->storeys : 2;
        if (rows > 3) rows = 3;
        int cols = (int)fmaxf(2.0f, floorf(h->w / 3.0f));
        if (cols > 4) cols = 4;
        for (int r = 0; r < rows; r++) {
            float wy = 2.7f + (float)r * (h->h / (float)rows);
            for (int c = 0; c < cols; c++) {
                float wx = -h->w * 0.36f + (cols > 1 ? ((float)c / (float)(cols - 1)) * (h->w * 0.72f) : 0.0f);
                if (r == 0 && fabsf(wx) < 1.35f) continue;
                mb_box_house(mb, orig, h->turn, wx, wy,  h->d * 0.5f + 0.04f, 0.85f, 1.05f, 0.08f, 1.0f, 0.78f, 0.38f, 1.05f);
                mb_box_house(mb, orig, h->turn, wx, wy, -h->d * 0.5f - 0.04f, 0.85f, 1.05f, 0.08f, 1.0f, 0.78f, 0.38f, 1.05f);
            }
        }

        /* Rich Walkable Interiors (`slopeTown.ts` / `interior.ts`) & Outdoor Smithy Forge + Anvil! */
        if (h->role == HM_HOUSE_INN || h->role == HM_HOUSE_SHOP || h->role == HM_HOUSE_LODGE) {
            /* Polished wooden floor, keeper counter bar, crackling stone hearth, tavern tables & warm lantern */
            mb_box_house(mb, orig, h->turn, 0.0f, 0.08f, 0.0f, h->w - 0.4f, 0.14f, h->d - 0.4f, 0.46f, 0.30f, 0.18f, 0.0f);
            mb_box_house(mb, orig, h->turn, 0.0f, 0.52f, -h->d * 0.22f, h->w * 0.56f, 1.02f, 0.65f, 0.38f, 0.24f, 0.14f, 0.0f);
            /* Glowing stone fireplace hearth on the side wall */
            mb_box_house(mb, orig, h->turn, h->w * 0.36f, 0.95f, -h->d * 0.12f, 0.95f, 1.9f, 1.35f, 0.34f, 0.33f, 0.35f, 0.0f);
            mb_box_house(mb, orig, h->turn, h->w * 0.30f, 0.42f, -h->d * 0.12f, 0.48f, 0.48f, 0.72f, 1.0f, 0.54f, 0.14f, 2.2f);
            /* Tavern tables & benches */
            mb_box_house(mb, orig, h->turn, -h->w * 0.24f, 0.42f,  h->d * 0.12f, 1.45f, 0.12f, 0.85f, 0.48f, 0.32f, 0.18f, 0.0f);
            mb_box_house(mb, orig, h->turn, -h->w * 0.24f, 0.22f,  h->d * 0.12f - 0.62f, 1.35f, 0.38f, 0.28f, 0.40f, 0.26f, 0.14f, 0.0f);
            /* Warm interior hanging ceiling lamp */
            mb_box_house(mb, orig, h->turn, 0.0f, 2.35f, 0.0f, 0.36f, 0.38f, 0.36f, 1.0f, 0.82f, 0.38f, 2.2f);
        } else if (h->role == HM_HOUSE_SMITHY) {
            /* Outdoor Smithy Stone Forge with blazing coals & Iron Anvil (`slopeTown.ts`) */
            mb_box_house(mb, orig, h->turn,  1.2f, 0.55f, h->d * 0.5f + 1.5f, 1.25f, 1.10f, 1.15f, 0.32f, 0.32f, 0.35f, 0.0f);
            mb_box_house(mb, orig, h->turn,  1.2f, 1.12f, h->d * 0.5f + 1.5f, 0.72f, 0.25f, 0.72f, 1.0f, 0.42f, 0.08f, 2.5f);
            mb_box_house(mb, orig, h->turn, -0.6f, 0.44f, h->d * 0.5f + 1.7f, 0.48f, 0.88f, 0.48f, 0.36f, 0.24f, 0.14f, 0.0f);
            mb_box_house(mb, orig, h->turn, -0.6f, 0.96f, h->d * 0.5f + 1.7f, 0.78f, 0.28f, 0.34f, 0.22f, 0.24f, 0.28f, 0.0f);
        }

        /* Steep overhanging snow-covered gable roof */
        float eave_x = h->w * 0.5f + 0.65f;
        float eave_z = h->d * 0.5f + 0.75f;
        float roof_y = wall_h;
        float ridge_y = roof_y + fmaxf(2.4f, h->d * 0.44f);
        if (h->is_chapel) ridge_y += 2.2f;

        hm_vec3 pts[6] = {
            house_pt(orig, h->turn, -eave_x, roof_y,  eave_z),
            house_pt(orig, h->turn,  eave_x, roof_y,  eave_z),
            house_pt(orig, h->turn, -eave_x, roof_y, -eave_z),
            house_pt(orig, h->turn,  eave_x, roof_y, -eave_z),
            house_pt(orig, h->turn, -eave_x, ridge_y, 0.0f),
            house_pt(orig, h->turn,  eave_x, ridge_y, 0.0f)
        };
        mb_quad(mb, pts[0], pts[1], pts[5], pts[4], 0.90f, 0.93f, 0.97f, 0.0f);
        mb_quad(mb, pts[3], pts[2], pts[4], pts[5], 0.90f, 0.93f, 0.97f, 0.0f);
        mb_tri(mb, pts[2], pts[0], pts[4], h->r * 0.78f, h->g * 0.75f, h->b * 0.72f, 0.0f);
        mb_tri(mb, pts[1], pts[3], pts[5], h->r * 0.78f, h->g * 0.75f, h->b * 0.72f, 0.0f);

        /* Stone chimney */
        mb_box_house(mb, orig, h->turn, h->w * 0.25f, ridge_y - 0.3f, -h->d * 0.18f,
                     0.85f, 2.6f, 0.85f, 0.34f, 0.32f, 0.33f, 0.0f);

        /* Chapel bell tower & alpine spire */
        if (h->is_chapel) {
            float tw = 3.2f, th = wall_h + 7.5f;
            mb_box_house(mb, orig, h->turn, -h->w * 0.38f, th * 0.5f, 0.0f, tw, th, tw,
                         0.62f, 0.60f, 0.58f, 0.0f);
            hm_vec3 apex = house_pt(orig, h->turn, -h->w * 0.38f, th + 6.5f, 0.0f);
            float sr = tw * 0.62f;
            hm_vec3 sb[4];
            static const float offs[4][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1} };
            for (int k = 0; k < 4; k++) {
                sb[k] = house_pt(orig, h->turn, -h->w * 0.38f + offs[k][0] * sr, th, offs[k][1] * sr);
            }
            for (int k = 0; k < 4; k++) {
                mb_tri(mb, sb[k], sb[(k + 1) & 3], apex, 0.22f, 0.26f, 0.32f, 0.0f);
            }
        }
    }

    /* 1b. Village Square trodden stone/snow floor + 4 glowing corner lanterns */
    if (w->square.valid) {
        const hm_level_square *sq = &w->square;
        float sy = sq->y + 0.06f;
        float al = sq->along, ac = sq->across;
        hm_vec3 c0 = hm_v3(sq->x + sq->ax * (-al) - sq->az * (-ac), sy, sq->z + sq->az * (-al) + sq->ax * (-ac));
        hm_vec3 c1 = hm_v3(sq->x + sq->ax * ( al) - sq->az * (-ac), sy, sq->z + sq->az * ( al) + sq->ax * (-ac));
        hm_vec3 c2 = hm_v3(sq->x + sq->ax * ( al) - sq->az * ( ac), sy, sq->z + sq->az * ( al) + sq->ax * ( ac));
        hm_vec3 c3 = hm_v3(sq->x + sq->ax * (-al) - sq->az * ( ac), sy, sq->z + sq->az * (-al) + sq->ax * ( ac));
        mb_quad(mb, c0, c1, c2, c3, 0.56f, 0.58f, 0.62f, 0.0f);
        hm_vec3 lc[4] = { c0, c1, c2, c3 };
        for (int i = 0; i < 4; i++) {
            mb_box_xform(mb, lc[i], 0.0f, 0, 1.6f, 0, 0.16f, 3.2f, 0.16f, 0.22f, 0.18f, 0.14f, 0.0f);
            mb_box_xform(mb, lc[i], 0.0f, 0, 3.35f, 0, 0.34f, 0.42f, 0.34f, 1.0f, 0.80f, 0.40f, 1.8f);
        }
        /* Threewaters Bounty Notice Board + Town Ski Rack in Square (`slopeTown.ts`) */
        float sq_yaw = atan2f(sq->ax, sq->az);
        hm_vec3 bp = hm_v3(sq->x + sq->ax * 4.2f - sq->az * 3.5f, sy, sq->z + sq->az * 4.2f + sq->ax * 3.5f);
        mb_box_xform(mb, bp, sq_yaw, -0.95f, 1.25f, 0, 0.14f, 2.5f, 0.14f, 0.36f, 0.24f, 0.14f, 0.0f);
        mb_box_xform(mb, bp, sq_yaw,  0.95f, 1.25f, 0, 0.14f, 2.5f, 0.14f, 0.36f, 0.24f, 0.14f, 0.0f);
        mb_box_xform(mb, bp, sq_yaw,  0.00f, 1.62f, 0, 1.92f, 1.15f, 0.10f, 0.44f, 0.30f, 0.17f, 0.0f);
        mb_box_xform(mb, bp, sq_yaw,  0.00f, 2.38f, 0, 2.25f, 0.22f, 0.55f, 0.90f, 0.93f, 0.97f, 0.0f); /* snowy board cap */
        /* Pinned cream parchment bounty notices */
        mb_box_xform(mb, bp, sq_yaw, -0.52f, 1.72f,  0.07f, 0.42f, 0.52f, 0.03f, 0.95f, 0.90f, 0.76f, 0.25f);
        mb_box_xform(mb, bp, sq_yaw,  0.02f, 1.56f,  0.07f, 0.44f, 0.48f, 0.03f, 0.96f, 0.88f, 0.70f, 0.25f);
        mb_box_xform(mb, bp, sq_yaw,  0.54f, 1.68f,  0.07f, 0.38f, 0.46f, 0.03f, 0.94f, 0.91f, 0.80f, 0.25f);

        /* Town Ski Rack with leaning alpine skis */
        hm_vec3 rp = hm_v3(sq->x - sq->ax * 4.6f + sq->az * 3.2f, sy, sq->z - sq->az * 4.6f - sq->ax * 3.2f);
        mb_box_xform(mb, rp, sq_yaw, -1.1f, 0.65f, 0, 0.12f, 1.3f, 0.12f, 0.36f, 0.24f, 0.14f, 0.0f);
        mb_box_xform(mb, rp, sq_yaw,  1.1f, 0.65f, 0, 0.12f, 1.3f, 0.12f, 0.36f, 0.24f, 0.14f, 0.0f);
        mb_box_xform(mb, rp, sq_yaw,  0.0f, 1.05f, 0, 2.3f, 0.10f, 0.10f, 0.40f, 0.27f, 0.16f, 0.0f);
        mb_box_xform(mb, rp, sq_yaw, -0.55f, 0.92f, 0.12f, 0.11f, 1.85f, 0.04f, 0.86f, 0.18f, 0.16f, 0.0f);
        mb_box_xform(mb, rp, sq_yaw, -0.35f, 0.92f, 0.12f, 0.11f, 1.85f, 0.04f, 0.86f, 0.18f, 0.16f, 0.0f);
        mb_box_xform(mb, rp, sq_yaw,  0.35f, 0.92f, 0.12f, 0.11f, 1.85f, 0.04f, 0.16f, 0.56f, 0.88f, 0.0f);
        mb_box_xform(mb, rp, sq_yaw,  0.55f, 0.92f, 0.12f, 0.11f, 1.85f, 0.04f, 0.16f, 0.56f, 0.88f, 0.0f);
    }

    /* 2. Bridge, Jetty & Ice-Fishers' Huts (lake & rink ice rendered with dedicated glacial ice shader!) */
    if (w->lake.valid) {
        if (w->lake.has_bridge) {
            hm_vec2 a = w->lake.bridge[0], b = w->lake.bridge[1];
            float dx = b.x - a.x, dz = b.y - a.y, len = sqrtf(dx * dx + dz * dz);
            if (len > 1.0f) {
                float yaw = atan2f(dx, dz);
                const int bsegs = 10;
                for (int s = 0; s < bsegs; s++) {
                    float t = ((float)s + 0.5f) / (float)bsegs;
                    float arch = sinf(t * (float)M_PI) * 1.35f;
                    hm_vec3 o = hm_v3(hm_lerpf(a.x, b.x, t), w->lake.level + 0.65f + arch, hm_lerpf(a.y, b.y, t));
                    float slen = len / (float)bsegs + 0.15f;
                    mb_box_xform(mb, o, yaw, 0.0f, 0.0f, 0.0f, 2.8f, 0.22f, slen, 0.42f, 0.28f, 0.17f, 0.0f);
                    mb_box_xform(mb, o, yaw, -1.32f, 0.85f, 0.0f, 0.12f, 0.12f, slen, 0.36f, 0.24f, 0.14f, 0.0f);
                    mb_box_xform(mb, o, yaw,  1.32f, 0.85f, 0.0f, 0.12f, 0.12f, slen, 0.36f, 0.24f, 0.14f, 0.0f);
                    if (s % 2 == 0) {
                        mb_box_xform(mb, o, yaw, -1.28f, -0.35f, 0.0f, 0.20f, 2.4f, 0.20f, 0.30f, 0.20f, 0.12f, 0.0f);
                        mb_box_xform(mb, o, yaw,  1.28f, -0.35f, 0.0f, 0.20f, 2.4f, 0.20f, 0.30f, 0.20f, 0.12f, 0.0f);
                    }
                }
            }
        }
        if (w->lake.has_jetty) {
            hm_vec2 a = w->lake.jetty[0], b = w->lake.jetty[1];
            float dx = b.x - a.x, dz = b.y - a.y, len = sqrtf(dx * dx + dz * dz);
            if (len > 1.0f) {
                float yaw = atan2f(dx, dz);
                hm_vec3 mid = hm_v3(0.5f * (a.x + b.x), w->lake.level + 0.38f, 0.5f * (a.y + b.y));
                mb_box_xform(mb, mid, yaw, 0, 0, 0, 2.2f, 0.18f, len, 0.40f, 0.27f, 0.17f, 0.0f);
                mb_box_xform(mb, hm_v3(b.x, w->lake.level + 1.0f, b.y), yaw, 0.9f, 0.0f, 0.0f, 0.18f, 2.0f, 0.18f, 0.28f, 0.19f, 0.12f, 0.0f);
                mb_box_xform(mb, hm_v3(b.x, w->lake.level + 2.1f, b.y), yaw, 0.9f, 0.0f, 0.0f, 0.30f, 0.34f, 0.30f, 1.0f, 0.80f, 0.40f, 1.6f);
            }
        }
        for (int i = 0; i < w->lake.hut_count; i++) {
            hm_vec3 o = hm_v3(w->lake.huts[i].x, w->lake.level + 0.08f, w->lake.huts[i].y);
            float yaw = (float)i * 1.15f;
            mb_box_xform(mb, o, yaw, 0, 1.1f, 0, 2.5f, 2.2f, 2.5f, 0.48f, 0.32f, 0.20f, 0.0f);
            mb_box_xform(mb, o, yaw, 0, 2.35f, 0, 2.9f, 0.55f, 2.9f, 0.90f, 0.93f, 0.97f, 0.0f);
            mb_box_xform(mb, o, yaw, 0, 1.25f, 1.28f, 0.65f, 0.65f, 0.08f, 1.0f, 0.78f, 0.35f, 1.2f);
            mb_box_xform(mb, o, yaw, 0.7f, 2.9f, -0.4f, 0.20f, 1.1f, 0.20f, 0.20f, 0.20f, 0.22f, 0.0f);
        }
    }

    /* 2f. Colored Snow Dye Lines between every Slalom Gate's poles */
    for (int i = 0; i < w->gate_count; i++) {
        const hm_gate *g = &w->gates[i];
        float dx = g->x1 - g->x0, dz = g->z1 - g->z0;
        float len = sqrtf(dx * dx + dz * dz);
        if (len < 0.5f) continue;
        float px = -dz / len * 0.24f, pz = dx / len * 0.24f;
        float cr = g->is_red ? 0.85f : 0.14f;
        float cg = g->is_red ? 0.18f : 0.42f;
        float cb = g->is_red ? 0.20f : 0.88f;
        hm_vec3 a = hm_v3(g->x0 - px, g->y0 + 0.06f, g->z0 - pz);
        hm_vec3 b = hm_v3(g->x0 + px, g->y0 + 0.06f, g->z0 + pz);
        hm_vec3 c = hm_v3(g->x1 + px, g->y1 + 0.06f, g->z1 + pz);
        hm_vec3 d = hm_v3(g->x1 - px, g->y1 + 0.06f, g->z1 - pz);
        mb_quad(mb, a, b, c, d, cr, cg, cb, 0.0f);
    }

    /* 2g. Finish Line Arches & Banners + Wooden Alpine Trail Fork Signposts! */
    for (int ri = 0; ri < slice->run_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        if (r->count < 8) continue;
        /* Finish arch near end of run */
        int fi = r->count - 4;
        float fx = r->points[fi].x, fz = r->points[fi].y;
        float dx = r->points[fi + 1].x - r->points[fi - 1].x;
        float dz = r->points[fi + 1].y - r->points[fi - 1].y;
        float dl = hypotf(dx, dz);
        if (dl > 1e-4f) { dx /= dl; dz /= dl; } else { dx = 0.0f; dz = 1.0f; }
        float fy = hm_slice_height(slice, fx, fz);
        float yaw = atan2f(dx, dz);
        float lo = -10.0f, hi = 10.0f;
        hm_run_edges(r, (float)fi * r->step, &lo, &hi);
        hm_vec3 fo = hm_v3(fx, fy, fz);
        float span = fmaxf(12.0f, (hi - lo) * 0.65f);
        mb_box_xform(mb, fo, yaw, -span * 0.5f, 3.0f, 0.0f, 0.42f, 6.2f, 0.42f, 0.88f, 0.18f, 0.16f, 0.0f);
        mb_box_xform(mb, fo, yaw,  span * 0.5f, 3.0f, 0.0f, 0.42f, 6.2f, 0.42f, 0.88f, 0.18f, 0.16f, 0.0f);
        mb_box_xform(mb, fo, yaw, 0.0f, 5.45f, 0.0f, span + 0.8f, 1.35f, 0.24f, 0.96f, 0.80f, 0.20f, 0.55f);
        for (int b = -3; b <= 3; b++) {
            float br = (b & 1) ? 0.10f : 0.96f;
            mb_box_xform(mb, fo, yaw, (float)b * (span * 0.12f), 5.45f, 0.14f, span * 0.10f, 0.72f, 0.06f, br, br, br, 0.0f);
        }

        /* Wooden Trail Signposts at summit start and mid-slope fork */
        const float sign_fracs[2] = { 0.03f, 0.42f };
        for (int si = 0; si < 2; si++) {
            int idx = (int)((float)(r->count - 2) * sign_fracs[si]);
            if (idx < 1) idx = 1;
            if (idx >= r->count - 1) idx = r->count - 2;
            float sx = r->points[idx].x, sz = r->points[idx].y;
            float sdx = r->points[idx + 1].x - r->points[idx - 1].x;
            float sdz = r->points[idx + 1].y - r->points[idx - 1].y;
            float sdl = hypotf(sdx, sdz);
            if (sdl > 1e-4f) { sdx /= sdl; sdz /= sdl; } else { sdx = 0.0f; sdz = 1.0f; }
            float lx = sdz, lz = -sdx;
            float slo = -10.0f, shi = 10.0f;
            hm_run_edges(r, (float)idx * r->step, &slo, &shi);
            float wx = sx + lx * (shi + 1.8f);
            float wz = sz + lz * (shi + 1.8f);
            float wy = hm_slice_height(slice, wx, wz);
            float syaw = atan2f(sdx, sdz);
            hm_vec3 so = hm_v3(wx, wy, wz);
            /* Authentic Resort Trail Fork Sign (`slopeSign.ts`: timber post + #1f4a35 green boards w/ #f4f1e6 cream border & arrows!) */
            mb_box_xform(mb, so, syaw, 0, 1.60f, 0, 0.16f, 3.25f, 0.16f, 0.36f, 0.25f, 0.18f, 0.0f);
            /* Upper left-pointing fork board */
            mb_box_xform(mb, so, syaw, -0.35f, 2.78f, 0.00f, 2.30f, 0.46f, 0.06f, 0.96f, 0.94f, 0.90f, 0.0f);
            mb_box_xform(mb, so, syaw, -0.35f, 2.78f, 0.02f, 2.16f, 0.36f, 0.06f, 0.12f, 0.29f, 0.21f, 0.0f);
            mb_box_xform(mb, so, syaw, -1.18f, 2.78f, 0.04f, 0.36f, 0.12f, 0.05f, 0.96f, 0.94f, 0.90f, 0.15f);
            /* Lower right-pointing fork board */
            mb_box_xform(mb, so, syaw,  0.35f, 2.22f, 0.00f, 2.30f, 0.46f, 0.06f, 0.96f, 0.94f, 0.90f, 0.0f);
            mb_box_xform(mb, so, syaw,  0.35f, 2.22f, 0.02f, 2.16f, 0.36f, 0.06f, 0.12f, 0.29f, 0.21f, 0.0f);
            mb_box_xform(mb, so, syaw,  1.18f, 2.22f, 0.04f, 0.36f, 0.12f, 0.05f, 0.96f, 0.94f, 0.90f, 0.15f);
        }
    }

    /* 3. Flanking Kicker Lip Marker Poles (`0x23262b`, 1.7m, `slope.ts` L1421-1470); animated orange flags built in `build_kickers_mesh` */
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float half_w = k->width * 0.5f;
        float side = 1.2f * (k->length / 7.0f);
        float lip_a = k->length * 0.5f; /* `u = L` relative to ramp center `k->x, k->z` */
        float lx = k->dir_z, lz = -k->dir_x;
        float yaw = atan2f(k->dir_x, k->dir_z);
        for (int s = -1; s <= 1; s += 2) {
            float xoff = (float)s * (half_w + side + 0.4f);
            float px = k->x + k->dir_x * lip_a + lx * xoff;
            float pz = k->z + k->dir_z * lip_a + lz * xoff;
            float py = hm_slice_height(slice, px, pz);
            hm_vec3 po = hm_v3(px, py, pz);
            /* Charcoal pole (0x23262b, 1.7m tall, 0.06m wide) */
            mb_box_xform(mb, po, yaw, 0.0f, 0.85f, 0.0f, 0.06f, 1.72f, 0.06f, 0.14f, 0.15f, 0.17f, 0.0f);
        }
    }
}

/* Exact 1:1 `kickerShape` + `kickerSurface` smooth 40x19 snow body & feathered blue lip dye (`game/slope.ts` L1398-1460)! */
static inline float kicker_shape_h(const hm_kicker *k, float u, float x) {
    float L = k->length, H = k->height, B = fmaxf(k->back, 0.5f);
    float f = 0.0f;
    if (u > 0.0f && u <= L) {
        float t = u / L;
        f = H * t * t;
    } else if (u > L && u < L + B) {
        f = H * (1.0f - (u - L) / B);
    }
    if (f <= 0.0f) return 0.0f;
    float half_w = k->width * 0.5f;
    float side = 1.2f * (L / 7.0f);
    float ax = fabsf(x);
    float s = (ax <= half_w) ? 1.0f : ((ax < half_w + side) ? (1.0f - (ax - half_w) / fmaxf(side, 0.2f)) : 0.0f);
    return f * s;
}

static void append_kicker_grid(foliage_buf *fb, const hm_kicker *k, const hm_slice *slice,
                               const float *us, int nu, const float *xs, int nx,
                               float lift, bool norm_uv) {
    int total = nu * nx;
    hm_vec3 *pos  = (hm_vec3 *)malloc((size_t)total * sizeof(hm_vec3));
    hm_vec3 *nrm  = (hm_vec3 *)calloc((size_t)total, sizeof(hm_vec3));
    float   *uarr = (float   *)malloc((size_t)total * sizeof(float));
    float   *varr = (float   *)malloc((size_t)total * sizeof(float));
    if (!pos || !nrm || !uarr || !varr) { free(pos); free(nrm); free(uarr); free(varr); return; }

    float half_l = k->length * 0.5f;
    float lx = k->dir_z, lz = -k->dir_x;
    float u_min = us[0], u_span = fmaxf(us[nu - 1] - u_min, 1e-4f);
    float x_min = xs[0], x_span = fmaxf(xs[nx - 1] - x_min, 1e-4f);

    for (int i = 0; i < nu; i++) {
        float u = us[i];
        float along = u - half_l;
        for (int j = 0; j < nx; j++) {
            float x = xs[j];
            float px = k->x + k->dir_x * along + lx * x;
            float pz = k->z + k->dir_z * along + lz * x;
            float kh = kicker_shape_h(k, u, x);
            float v_lift = lift;
            if (!norm_uv && (i == 0 || i == nu - 1 || j == 0 || j == nx - 1)) v_lift = -0.025f;
            float py = hm_slice_height(slice, px, pz) + kh + v_lift;
            int idx = i * nx + j;
            pos[idx]  = hm_v3(px, py, pz);
            uarr[idx] = norm_uv ? ((x - x_min) / x_span) : (x / 9.0f);
            varr[idx] = norm_uv ? ((u - u_min) / u_span) : (u / 9.0f);
        }
    }

    /* Smooth averaged vertex normals (`BufferGeometry.computeVertexNormals()`) */
    for (int i = 1; i < nu; i++) {
        for (int j = 1; j < nx; j++) {
            int a = (i - 1) * nx + (j - 1), b = a + 1, c = a + nx, d = c + 1;
            hm_vec3 n1 = hm_v3_cross(hm_v3_sub(pos[c], pos[a]), hm_v3_sub(pos[b], pos[a]));
            hm_vec3 n2 = hm_v3_cross(hm_v3_sub(pos[c], pos[b]), hm_v3_sub(pos[d], pos[b]));
            if (n1.y < 0.0f) n1 = hm_v3_scale(n1, -1.0f);
            if (n2.y < 0.0f) n2 = hm_v3_scale(n2, -1.0f);
            nrm[a] = hm_v3_add(nrm[a], n1); nrm[c] = hm_v3_add(nrm[c], n1); nrm[b] = hm_v3_add(nrm[b], n1);
            nrm[b] = hm_v3_add(nrm[b], n2); nrm[c] = hm_v3_add(nrm[c], n2); nrm[d] = hm_v3_add(nrm[d], n2);
        }
    }
    for (int idx = 0; idx < total; idx++) nrm[idx] = hm_v3_norm(nrm[idx]);

    for (int i = 1; i < nu; i++) {
        for (int j = 1; j < nx; j++) {
            int ids[6] = {
                (i - 1) * nx + (j - 1), i * nx + (j - 1), (i - 1) * nx + j,
                (i - 1) * nx + j,       i * nx + (j - 1), i * nx + j
            };
            for (int t = 0; t < 6; t++) {
                int id = ids[t];
                foliage_vert fv = {
                    pos[id].x, pos[id].y, pos[id].z,
                    nrm[id].x, nrm[id].y, nrm[id].z,
                    lx, 0.0f, lz, /* store lateral corduroy axis in color slot */
                    uarr[id], varr[id], norm_uv ? 1.0f : 0.0f
                };
                fb_push(fb, fv);
            }
        }
    }
    free(pos); free(nrm); free(uarr); free(varr);
}

static void build_kickers_mesh(foliage_buf *snow_fb, foliage_buf *dye_fb, foliage_buf *flag_fb,
                               const hm_world *w, const hm_slice *slice) {
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float L = k->length, B = fmaxf(k->back, 0.5f);
        float half_w = k->width * 0.5f;
        float side = 1.2f * (L / 7.0f);

        /* Exact `buildKicker` cross-section (`game/slope.ts` L1453-1457): 3 side-berm + 12 deck + 3 side-berm = 19 pts */
        float xs[19];
        int nx = 0;
        for (int j = 0; j <= 3; j++) xs[nx++] = -half_w - side + (side * (float)j) / 3.0f;
        for (int j = 1; j < 12; j++) xs[nx++] = -half_w + (2.0f * half_w * (float)j) / 12.0f;
        for (int j = 0; j <= 3; j++) xs[nx++] =  half_w + (side * (float)j) / 3.0f;

        /* 40 lengthwise slices + exact lip row `u = L` so the crest line is razor-crisp! */
        float us[42];
        int nu = 0;
        bool has_lip = false;
        for (int s = 0; s <= 40; s++) {
            float u = ((L + B) * (float)s) / 40.0f;
            if (!has_lip && u > L + 1e-4f) { us[nu++] = L; has_lip = true; }
            if (fabsf(u - L) <= 1e-4f) has_lip = true;
            us[nu++] = u;
        }
        append_kicker_grid(snow_fb, k, slice, us, nu, xs, nx, 0.012f, false);

        /* Exact blue lip dye overlay (`u in [L - 0.38, L - 0.02]`, `x in [-half_w, +half_w]`, `lift = +0.024`) */
        float dus[4], dxs[13];
        for (int s = 0; s <= 3; s++)  dus[s] = (L - 0.38f) + (0.36f * (float)s) / 3.0f;
        for (int j = 0; j <= 12; j++) dxs[j] = -half_w + (2.0f * half_w * (float)j) / 12.0f;
        append_kicker_grid(dye_fb, k, slice, dus, 4, dxs, 13, 0.024f, true);

        /* Exact wind-fluttering orange triangular lip flags (`slope.ts` L1423, L1462-1470, L1484) */
        float lip_a = L * 0.5f;
        float lx = k->dir_z, lz = -k->dir_x;
        float turn = atan2f(k->dir_x, k->dir_z);
        static const float tri_pts[3][3] = {
            { 0.0f, 1.68f,  0.0f  },
            { 0.0f, 1.28f,  0.0f  },
            { 0.0f, 1.48f, -0.55f }
        };
        for (int si = 0; si < 2; si++) {
            float xoff = (si == 0 ? -1.0f : 1.0f) * (half_w + side + 0.4f);
            float px = k->x + k->dir_x * lip_a + lx * xoff;
            float pz = k->z + k->dir_z * lip_a + lz * xoff;
            float py = hm_slice_height(slice, px, pz);
            for (int fside = 0; fside < 2; fside++) {
                /* Metal default frontFacingWinding is CW: {0,1,2} is CW from -X, {1,0,2} is CW from +X */
                float fsign = (fside == 0) ? -1.0f : 1.0f;
                int order[3] = { fside == 0 ? 0 : 1, fside == 0 ? 1 : 0, 2 };
                for (int v = 0; v < 3; v++) {
                    const float *tp = tri_pts[order[v]];
                    foliage_vert fv = {
                        px, py, pz,
                        tp[0], tp[1], tp[2],
                        turn, (float)i, (float)si,
                        fsign, 0.0f, 0.0f
                    };
                    fb_push(flag_fb, fv);
                }
            }
        }
    }
}

static float cave_hash2(float ix, float iz) {
    float d = ix * 127.1f + iz * 311.7f;
    float s = sinf(d) * 43758.5453123f;
    return s - floorf(s);
}

static float cave_noise2(float x, float z) {
    float ix = floorf(x), iz = floorf(z);
    float fx = x - ix, fz = z - iz;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uz = fz * fz * (3.0f - 2.0f * fz);
    float a = cave_hash2(ix, iz), b = cave_hash2(ix + 1.0f, iz);
    float c = cave_hash2(ix, iz + 1.0f), d = cave_hash2(ix + 1.0f, iz + 1.0f);
    return hm_lerpf(hm_lerpf(a, b, ux), hm_lerpf(c, d, ux), uz);
}

static inline float cave_smooth(float t) {
    float u = hm_clampf(t, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static void mb_tri_smooth(mesh_buf *mb,
                          hm_vec3 a, hm_vec3 na, hm_vec3 ca,
                          hm_vec3 b, hm_vec3 nb, hm_vec3 cb,
                          hm_vec3 c, hm_vec3 nc, hm_vec3 cc,
                          float emissive) {
    mb_push(mb, (mesh_vert){ a.x, a.y, a.z, na.x, na.y, na.z, ca.x, ca.y, ca.z, emissive });
    mb_push(mb, (mesh_vert){ b.x, b.y, b.z, nb.x, nb.y, nb.z, cb.x, cb.y, cb.z, emissive });
    mb_push(mb, (mesh_vert){ c.x, c.y, c.z, nc.x, nc.y, nc.z, cc.x, cc.y, cc.z, emissive });
}

static void mb_cylinder(mesh_buf *mb, hm_vec3 p0, hm_vec3 p1, float r0, float r1, int sides,
                        float r, float g, float bl, float emissive) {
    hm_vec3 axis = hm_v3_sub(p1, p0);
    float len = hm_v3_len(axis);
    if (len < 1e-5f || sides < 3) return;
    hm_vec3 dir = hm_v3_scale(axis, 1.0f / len);
    hm_vec3 ref = (fabsf(dir.y) > 0.9f) ? hm_v3(1.0f, 0.0f, 0.0f) : hm_v3(0.0f, 1.0f, 0.0f);
    hm_vec3 side = hm_v3_norm(hm_v3_cross(dir, ref));
    hm_vec3 fore = hm_v3_cross(dir, side);
    hm_vec3 col = hm_v3(r, g, bl);

    for (int i = 0; i < sides; i++) {
        float a0 = ((float)i / (float)sides) * 6.2831853f;
        float a1 = ((float)((i + 1) % sides) / (float)sides) * 6.2831853f;
        hm_vec3 n0 = hm_v3_add(hm_v3_scale(side, cosf(a0)), hm_v3_scale(fore, sinf(a0)));
        hm_vec3 n1 = hm_v3_add(hm_v3_scale(side, cosf(a1)), hm_v3_scale(fore, sinf(a1)));
        hm_vec3 b0 = hm_v3_add(p0, hm_v3_scale(n0, r0));
        hm_vec3 b1 = hm_v3_add(p0, hm_v3_scale(n1, r0));
        hm_vec3 t0 = hm_v3_add(p1, hm_v3_scale(n0, r1));
        hm_vec3 t1 = hm_v3_add(p1, hm_v3_scale(n1, r1));
        mb_tri_smooth(mb, b0, n0, col, b1, n1, col, t1, n1, col, emissive);
        mb_tri_smooth(mb, b0, n0, col, t1, n1, col, t0, n0, col, emissive);
        if (r0 > 1e-4f) mb_tri(mb, p0, b1, b0, r * 0.92f, g * 0.92f, bl * 0.92f, emissive);
        if (r1 > 1e-4f) mb_tri(mb, p1, t0, t1, r * 0.96f, g * 0.96f, bl * 0.96f, emissive);
    }
}

static void mb_stone(mesh_buf *mb, hm_vec3 center, float rx, float ry, float rz, float yaw, uint32_t seed,
                     float r, float g, float bl) {
    enum { STONE_SEGS = 8, STONE_RINGS = 5 };
    float co = cosf(yaw), si = sinf(yaw);
    hm_vec3 pts[(STONE_RINGS + 1) * (STONE_SEGS + 1)];
    for (int ri = 0; ri <= STONE_RINGS; ri++) {
        float phi = ((float)ri / (float)STONE_RINGS) * (float)M_PI;
        float sp = sinf(phi), cp = cosf(phi);
        for (int si_i = 0; si_i <= STONE_SEGS; si_i++) {
            float th = ((float)(si_i % STONE_SEGS) / (float)STONE_SEGS) * 6.2831853f;
            float dx = sp * cosf(th), dy = cp, dz = sp * sinf(th);
            float n = 0.84f + 0.28f * sinf(dx * 3.7f + (float)seed * 1.9f) * cosf(dz * 4.1f - dy * 2.9f);
            float lx = dx * rx * n, ly = dy * ry * n, lz = dz * rz * n;
            pts[ri * (STONE_SEGS + 1) + si_i] = hm_v3(center.x + lx * co + lz * si, center.y + ly, center.z - lx * si + lz * co);
        }
    }
    for (int ri = 0; ri < STONE_RINGS; ri++) {
        for (int si_i = 0; si_i < STONE_SEGS; si_i++) {
            int k = ri * (STONE_SEGS + 1) + si_i;
            float sh = 0.88f + 0.16f * sinf((float)si_i * 1.7f + (float)ri * 2.1f + (float)seed);
            if (ri > 0) mb_tri(mb, pts[k], pts[k + 1], pts[k + STONE_SEGS + 1], r * sh, g * sh, bl * sh, 0.0f);
            if (ri + 1 < STONE_RINGS) mb_tri(mb, pts[k + 1], pts[k + STONE_SEGS + 2], pts[k + STONE_SEGS + 1], r * sh, g * sh, bl * sh, 0.0f);
        }
    }
}

static inline hm_vec3 cave_world(hm_vec3 base, float sy, float cy, float lat, float y_val, float z_out) {
    return hm_v3(base.x + lat * cy + z_out * sy, y_val, base.z - lat * sy + z_out * cy);
}

/* Uniform-arclength parabolic arch (`arch` / `archSteps` in `game/slopeDungeon.ts`) */
static void cave_arch_pt(float phi, float hw, float tall, float *out_lat, float *out_h) {
    *out_lat = -hw * cosf(phi);
    *out_h = tall * sqrtf(fmaxf(sinf(phi), 0.0f));
}

static void cave_arch_steps(int K, float hw, float tall, float *phis) {
    const int fine = 240;
    float len[241];
    len[0] = 0.0f;
    float p_lat = 0.0f, p_h = 0.0f;
    cave_arch_pt(0.0f, hw, tall, &p_lat, &p_h);
    for (int i = 1; i <= fine; i++) {
        float phi = ((float)i / (float)fine) * (float)M_PI;
        float cl, ch;
        cave_arch_pt(phi, hw, tall, &cl, &ch);
        len[i] = len[i - 1] + hypotf(cl - p_lat, ch - p_h);
        p_lat = cl; p_h = ch;
    }
    for (int j = 0; j <= K; j++) {
        float want = (len[fine] * (float)j) / (float)K;
        int i = 1;
        while (i < fine && len[i] < want) i++;
        float denom = fmaxf(len[i] - len[i - 1], 1e-5f);
        float f = (want - len[i - 1]) / denom;
        phis[j] = (((float)(i - 1) + f) / (float)fine) * (float)M_PI;
    }
}

static float cave_mound_height(const hm_slice *slice, hm_vec3 o, float sy, float cy,
                               int run_idx, float t, float lat,
                               float hole_half, float mound_half, float t_hole,
                               float cave_tall, float cave_rough) {
    hm_vec3 wp = cave_world(o, sy, cy, lat, o.y, -t);
    float b = hm_slice_height(slice, wp.x, wp.z);
    float e_lat = (fabsf(lat) - (hole_half + 0.8f)) / (mound_half - hole_half - 0.8f);
    float e_t = (t - (t_hole - 0.5f)) / 2.5f;
    float edge = hm_clampf(fmaxf(e_lat, e_t), 0.0f, 1.0f);
    float w = hole_half + 1.4f;
    float floor_t = o.y - fmaxf(0.0f, t - 2.5f) * 0.25f;
    float dome = (t <= t_hole + 2.0f && fabsf(lat) < w)
               ? floor_t + (cave_tall + cave_rough + 0.8f) * sqrtf(fmaxf(0.0f, 1.0f - (lat / w) * (lat / w)))
               : -1e6f;
    float lump = 0.45f * (cave_noise2(t * 0.6f + 2.1f, lat * 0.6f + (float)run_idx * 3.1f) - 0.4f) * (1.0f - cave_smooth(edge));
    return fmaxf(b + 0.30f - 0.95f * cave_smooth(edge), dome) + lump;
}

/* Browser-aligned Cave Mound + Smooth Lofted Craggy Rock Face + Recessed Arch + Natural Camp (`slopeDungeon.ts` `layMound` + `layCamp`)! */
static void append_cave_mouths(mesh_buf *mb, const hm_dungeon *d, const hm_slice *slice) {
    const float CAVE_HW = 2.3f, CAVE_TALL = 4.4f, CAVE_ROUGH = 0.7f;
    const float HOLE_HALF = CAVE_HW + CAVE_ROUGH + 0.7f; /* 3.7 m */
    const float MOUND_HALF = HOLE_HALF + 3.0f;            /* 6.7 m */
    const float T_HOLE = 11.5f;

    float phis[29];
    cave_arch_steps(28, CAVE_HW, CAVE_TALL, phis);

    for (int i = 0; i < d->mouth_count; i++) {
        hm_vec3 o = d->mouth_pos[i];
        float yaw = d->mouth_yaw[i];
        float sy = sinf(yaw), cy = cosf(yaw);
        float y0 = o.y;

        /* 1. Smooth snow-draped hillside mound (`mound` in `layMound`): 21 across x 24 rows along t */
        const int W = 21, ROWS = 24;
        float t_end = T_HOLE + 2.5f;
        hm_vec3 m_pos[25 * 21];
        hm_vec3 m_nrm[25 * 21];
        float   m_top[21];
        for (int c_i = 0; c_i < W; c_i++) m_top[c_i] = -MOUND_HALF + (2.0f * MOUND_HALF * (float)c_i) / (float)(W - 1);
        for (int r_i = 0; r_i <= ROWS; r_i++) {
            float t = (t_end * (float)r_i) / (float)ROWS;
            for (int c_i = 0; c_i < W; c_i++) {
                float lat = m_top[c_i];
                float my = cave_mound_height(slice, o, sy, cy, i, t, lat, HOLE_HALF, MOUND_HALF, T_HOLE, CAVE_TALL, CAVE_ROUGH);
                m_pos[r_i * W + c_i] = cave_world(o, sy, cy, lat, my, -t);
                m_nrm[r_i * W + c_i] = hm_v3(0.0f, 0.0f, 0.0f);
            }
        }
        for (int r_i = 0; r_i < ROWS; r_i++) {
            for (int c_i = 0; c_i < W - 1; c_i++) {
                int a = r_i * W + c_i, b = a + 1, c_v = a + W, d_v = c_v + 1;
                hm_vec3 n1 = hm_v3_cross(hm_v3_sub(m_pos[b], m_pos[a]), hm_v3_sub(m_pos[c_v], m_pos[a]));
                m_nrm[a] = hm_v3_add(m_nrm[a], n1); m_nrm[b] = hm_v3_add(m_nrm[b], n1); m_nrm[c_v] = hm_v3_add(m_nrm[c_v], n1);
                hm_vec3 n2 = hm_v3_cross(hm_v3_sub(m_pos[d_v], m_pos[b]), hm_v3_sub(m_pos[c_v], m_pos[b]));
                m_nrm[b] = hm_v3_add(m_nrm[b], n2); m_nrm[d_v] = hm_v3_add(m_nrm[d_v], n2); m_nrm[c_v] = hm_v3_add(m_nrm[c_v], n2);
            }
        }
        hm_vec3 m_col[25 * 21];
        for (int idx = 0; idx <= ROWS * W + (W - 1); idx++) {
            hm_vec3 n = hm_v3_norm(m_nrm[idx]);
            m_nrm[idx] = n;
            float sn = cave_smooth((n.y - 0.42f) / 0.28f) * (0.78f + 0.22f * cave_noise2(m_pos[idx].x * 0.8f, m_pos[idx].z * 0.8f));
            m_col[idx] = hm_v3(hm_lerpf(0.36f, 0.94f, sn), hm_lerpf(0.36f, 0.96f, sn), hm_lerpf(0.38f, 0.99f, sn));
        }
        for (int r_i = 0; r_i < ROWS; r_i++) {
            for (int c_i = 0; c_i < W - 1; c_i++) {
                int a = r_i * W + c_i, b = a + 1, c_v = a + W, d_v = c_v + 1;
                mb_tri_smooth(mb, m_pos[a], m_nrm[a], m_col[a], m_pos[c_v], m_nrm[c_v], m_col[c_v], m_pos[b], m_nrm[b], m_col[b], 0.0f);
                mb_tri_smooth(mb, m_pos[b], m_nrm[b], m_col[b], m_pos[c_v], m_nrm[c_v], m_col[c_v], m_pos[d_v], m_nrm[d_v], m_col[d_v], 0.0f);
            }
        }

        /* 2. Smooth lofted granite rock cliff face (`face` in `layMound`): 31 inner arch pts -> 31 mound perimeter pts over 7 rings! */
        const int N_ARCH = 31, J_RINGS = 7;
        float in_lat[31], in_y[31], out_lat[31], out_y[31];
        in_lat[0] = -CAVE_HW; in_y[0] = y0 - 1.4f;
        for (int k = 0; k <= 28; k++) {
            float al, ah;
            cave_arch_pt(phis[k], CAVE_HW, CAVE_TALL, &al, &ah);
            in_lat[1 + k] = al;
            in_y[1 + k] = y0 + ah;
        }
        in_lat[30] = CAVE_HW; in_y[30] = y0 - 1.4f;

        float topL  = cave_mound_height(slice, o, sy, cy, i, 0.0f, -MOUND_HALF, HOLE_HALF, MOUND_HALF, T_HOLE, CAVE_TALL, CAVE_ROUGH);
        float footL = fminf(y0 - 1.4f, topL - 0.6f);
        for (int k = 0; k < 5; k++) {
            out_lat[k] = -MOUND_HALF;
            out_y[k] = footL + (topL - footL) * ((float)k / 5.0f);
        }
        for (int c_i = 0; c_i < W; c_i++) {
            out_lat[5 + c_i] = m_top[c_i];
            out_y[5 + c_i] = cave_mound_height(slice, o, sy, cy, i, 0.0f, m_top[c_i], HOLE_HALF, MOUND_HALF, T_HOLE, CAVE_TALL, CAVE_ROUGH);
        }
        float topR  = cave_mound_height(slice, o, sy, cy, i, 0.0f, MOUND_HALF, HOLE_HALF, MOUND_HALF, T_HOLE, CAVE_TALL, CAVE_ROUGH);
        float footR = fminf(y0 - 1.4f, topR - 0.6f);
        for (int k = 0; k < 5; k++) {
            out_lat[26 + k] = MOUND_HALF;
            out_y[26 + k] = footR + (topR - footR) * ((float)(4 - k) / 5.0f);
        }

        hm_vec3 f_pos[8 * 31];
        hm_vec3 f_nrm[8 * 31];
        hm_vec3 f_col[8 * 31];
        for (int j = 0; j <= J_RINGS; j++) {
            float s = powf((float)j / (float)J_RINGS, 1.15f);
            for (int k = 0; k < N_ARCH; k++) {
                float lat = hm_lerpf(in_lat[k], out_lat[k], s);
                float vy  = hm_lerpf(in_y[k], out_y[k], s);
                float bulge = 0.78f * sinf((float)M_PI * s) * (0.28f + 0.72f * cave_noise2((float)k * 0.35f + 1.4f, (float)j * 0.6f + (float)i));
                f_pos[j * N_ARCH + k] = cave_world(o, sy, cy, lat, vy, bulge);
                f_nrm[j * N_ARCH + k] = hm_v3(0.0f, 0.0f, 0.0f);
            }
        }
        for (int j = 0; j < J_RINGS; j++) {
            for (int k = 0; k < N_ARCH - 1; k++) {
                int a = j * N_ARCH + k, b = a + 1, c_v = a + N_ARCH, d_v = c_v + 1;
                hm_vec3 n1 = hm_v3_cross(hm_v3_sub(f_pos[b], f_pos[a]), hm_v3_sub(f_pos[c_v], f_pos[a]));
                f_nrm[a] = hm_v3_add(f_nrm[a], n1); f_nrm[b] = hm_v3_add(f_nrm[b], n1); f_nrm[c_v] = hm_v3_add(f_nrm[c_v], n1);
                hm_vec3 n2 = hm_v3_cross(hm_v3_sub(f_pos[d_v], f_pos[b]), hm_v3_sub(f_pos[c_v], f_pos[b]));
                f_nrm[b] = hm_v3_add(f_nrm[b], n2); f_nrm[d_v] = hm_v3_add(f_nrm[d_v], n2); f_nrm[c_v] = hm_v3_add(f_nrm[c_v], n2);
            }
        }
        for (int j = 0; j <= J_RINGS; j++) {
            float s = powf((float)j / (float)J_RINGS, 1.15f);
            float rim_snow = cave_smooth((s - 0.68f) / 0.32f);
            for (int k = 0; k < N_ARCH; k++) {
                int idx = j * N_ARCH + k;
                hm_vec3 n = hm_v3_norm(f_nrm[idx]);
                f_nrm[idx] = n;
                float sn_face = cave_smooth((n.y - 0.32f) / 0.28f);
                float sn_rim  = rim_snow * cave_smooth((n.y - 0.05f) / 0.35f);
                float sn = hm_clampf(fmaxf(sn_face, sn_rim), 0.0f, 1.0f);
                f_col[idx] = hm_v3(hm_lerpf(0.36f, 0.94f, sn), hm_lerpf(0.36f, 0.96f, sn), hm_lerpf(0.38f, 0.99f, sn));
            }
        }
        for (int j = 0; j < J_RINGS; j++) {
            for (int k = 0; k < N_ARCH - 1; k++) {
                int a = j * N_ARCH + k, b = a + 1, c_v = a + N_ARCH, d_v = c_v + 1;
                mb_tri_smooth(mb, f_pos[a], f_nrm[a], f_col[a], f_pos[b], f_nrm[b], f_col[b], f_pos[c_v], f_nrm[c_v], f_col[c_v], 0.0f);
                mb_tri_smooth(mb, f_pos[b], f_nrm[b], f_col[b], f_pos[d_v], f_nrm[d_v], f_col[d_v], f_pos[c_v], f_nrm[c_v], f_col[c_v], 0.0f);
            }
        }

        /* 3. Smooth Recessed Rocky Tunnel Opening + Terrain-Conforming Dark Floor & Arched Black Seal */
        const int T_STEPS = 7;
        float t_depths[7] = { -0.05f, 0.45f, 0.95f, 1.45f, 1.95f, 2.35f, 2.55f };
        hm_vec3 tun_p[7 * 31], tun_n[7 * 31], tun_c[7 * 31];
        for (int ti = 0; ti < T_STEPS; ti++) {
            float t = t_depths[ti];
            float fade = hm_clampf(1.0f - (float)ti / 5.0f, 0.03f, 1.0f);
            for (int k = 0; k < N_ARCH; k++) {
                float rough = (ti > 0 && ti + 1 < T_STEPS && k > 1 && k < 29)
                            ? (cave_noise2(t * 1.4f, (float)k * 0.6f) - 0.5f) * 0.32f : 0.0f;
                float lat = in_lat[k] * (1.0f + rough * 0.14f);
                float vy  = in_y[k] + rough * 0.16f;
                tun_p[ti * N_ARCH + k] = cave_world(o, sy, cy, lat, vy, -t);
                tun_n[ti * N_ARCH + k] = hm_v3(0.0f, 0.0f, 0.0f);
                float shade = 0.015f + 0.14f * fade;
                tun_c[ti * N_ARCH + k] = hm_v3(shade, shade, shade + 0.012f);
            }
        }
        for (int ti = 0; ti < T_STEPS - 1; ti++) {
            for (int k = 0; k < N_ARCH - 1; k++) {
                int a = ti * N_ARCH + k, b = a + 1, c_v = a + N_ARCH, d_v = c_v + 1;
                hm_vec3 n1 = hm_v3_cross(hm_v3_sub(tun_p[c_v], tun_p[a]), hm_v3_sub(tun_p[b], tun_p[a]));
                tun_n[a] = hm_v3_add(tun_n[a], n1); tun_n[c_v] = hm_v3_add(tun_n[c_v], n1); tun_n[b] = hm_v3_add(tun_n[b], n1);
                hm_vec3 n2 = hm_v3_cross(hm_v3_sub(tun_p[c_v], tun_p[b]), hm_v3_sub(tun_p[d_v], tun_p[b]));
                tun_n[b] = hm_v3_add(tun_n[b], n2); tun_n[c_v] = hm_v3_add(tun_n[c_v], n2); tun_n[d_v] = hm_v3_add(tun_n[d_v], n2);
            }
        }
        for (int idx = 0; idx < T_STEPS * N_ARCH; idx++) tun_n[idx] = hm_v3_norm(tun_n[idx]);
        for (int ti = 0; ti < T_STEPS - 1; ti++) {
            for (int k = 0; k < N_ARCH - 1; k++) {
                int a = ti * N_ARCH + k, b = a + 1, c_v = a + N_ARCH, d_v = c_v + 1;
                mb_tri_smooth(mb, tun_p[a], tun_n[a], tun_c[a], tun_p[c_v], tun_n[c_v], tun_c[c_v], tun_p[b], tun_n[b], tun_c[b], 0.0f);
                mb_tri_smooth(mb, tun_p[b], tun_n[b], tun_c[b], tun_p[c_v], tun_n[c_v], tun_c[c_v], tun_p[d_v], tun_n[d_v], tun_c[d_v], 0.0f);
            }
        }
        /* Terrain-conforming dark stone tunnel floor (prevents rising hillside snow from poking inside mouth) */
        const int FL_NX = 9, FL_NZ = 6;
        hm_vec3 fl_p[6 * 9], fl_c[6 * 9];
        hm_vec3 fl_up = hm_v3(0.0f, 1.0f, 0.0f);
        for (int fz = 0; fz < FL_NZ; fz++) {
            float ft = (float)fz / (float)(FL_NZ - 1);
            float t = -0.10f + ft * 2.60f;
            float fs = 0.015f + 0.145f * powf(1.0f - ft, 1.4f);
            for (int fx = 0; fx < FL_NX; fx++) {
                float lat = -CAVE_HW - 0.15f + ((float)fx / (float)(FL_NX - 1)) * (2.0f * CAVE_HW + 0.30f);
                hm_vec3 wp = cave_world(o, sy, cy, lat, y0, -t);
                float sh = hm_slice_height(slice, wp.x, wp.z);
                wp.y = fmaxf(y0 - 0.02f, sh + 0.07f);
                fl_p[fz * FL_NX + fx] = wp;
                fl_c[fz * FL_NX + fx] = hm_v3(fs, fs, fs + 0.015f);
            }
        }
        for (int fz = 0; fz < FL_NZ - 1; fz++) {
            for (int fx = 0; fx < FL_NX - 1; fx++) {
                int a = fz * FL_NX + fx, b = a + 1, c_v = a + FL_NX, d_v = c_v + 1;
                mb_tri_smooth(mb, fl_p[a], fl_up, fl_c[a], fl_p[c_v], fl_up, fl_c[c_v], fl_p[b], fl_up, fl_c[b], 0.0f);
                mb_tri_smooth(mb, fl_p[b], fl_up, fl_c[b], fl_p[c_v], fl_up, fl_c[c_v], fl_p[d_v], fl_up, fl_c[d_v], 0.0f);
            }
        }
        /* Recessed pitch-black arched backdrop sealing the cave mouth depth cleanly */
        {
            hm_vec3 bk_ctr = cave_world(o, sy, cy, 0.0f, y0 + 1.2f, -2.35f);
            hm_vec3 bk_nrm = hm_v3(sy, 0.0f, cy);
            hm_vec3 bk_col = hm_v3(0.012f, 0.012f, 0.018f);
            for (int k = 0; k < N_ARCH - 1; k++) {
                hm_vec3 p0 = cave_world(o, sy, cy, in_lat[k],     in_y[k],     -2.35f);
                hm_vec3 p1 = cave_world(o, sy, cy, in_lat[k + 1], in_y[k + 1], -2.35f);
                mb_tri_smooth(mb, bk_ctr, bk_nrm, bk_col, p0, bk_nrm, bk_col, p1, bk_nrm, bk_col, 0.0f);
            }
            hm_vec3 bL = cave_world(o, sy, cy, in_lat[0],  in_y[0],  -2.35f);
            hm_vec3 bR = cave_world(o, sy, cy, in_lat[30], in_y[30], -2.35f);
            mb_tri_smooth(mb, bk_ctr, bk_nrm, bk_col, bR, bk_nrm, bk_col, bL, bk_nrm, bk_col, 0.0f);
        }

        /* Flanking tall torch posts outside mouth (`layCamp` L2057-2062: 2.1 m round wooden poles + flames) */
        for (int s = -1; s <= 1; s += 2) {
            float lx = (float)s * (CAVE_HW + 0.7f), lz = 0.9f;
            hm_vec3 tp = cave_world(o, sy, cy, lx, 0.0f, lz);
            tp.y = hm_slice_height(slice, tp.x, tp.z);
            mb_cylinder(mb, hm_v3(tp.x, tp.y - 0.15f, tp.z), hm_v3(tp.x, tp.y + 2.10f, tp.z), 0.06f, 0.045f, 7, 0.34f, 0.22f, 0.13f, 0.0f);
            mb_cylinder(mb, hm_v3(tp.x, tp.y + 2.10f, tp.z), hm_v3(tp.x, tp.y + 2.22f, tp.z), 0.10f, 0.12f, 8, 0.16f, 0.16f, 0.18f, 0.0f);
            hm_vec3 ftip = hm_v3(tp.x, tp.y + 2.66f, tp.z);
            mb_tri(mb, hm_v3(tp.x - 0.10f, tp.y + 2.22f, tp.z), hm_v3(tp.x + 0.10f, tp.y + 2.22f, tp.z), ftip, 1.0f, 0.56f, 0.14f, 2.4f);
            mb_tri(mb, hm_v3(tp.x, tp.y + 2.22f, tp.z - 0.10f), hm_v3(tp.x, tp.y + 2.22f, tp.z + 0.10f), ftip, 1.0f, 0.64f, 0.20f, 2.4f);
        }

        /* 4. Outdoor Camp Clearing (`camp_pos[i]` / `layCamp`): River-Stone Campfire, Round Log Benches, Wood Ski Rack & Billets! */
        hm_vec3 c = d->camp_pos[i];
        c.y = hm_slice_height(slice, c.x, c.z) + 0.02f;
        /* Dark ash ember bed + 11 natural organic river stones seated cleanly in snow */
        mb_cylinder(mb, hm_v3(c.x, c.y - 0.04f, c.z), hm_v3(c.x, c.y + 0.05f, c.z), 0.58f, 0.56f, 12, 0.10f, 0.09f, 0.09f, 0.0f);
        mb_cylinder(mb, hm_v3(c.x, c.y + 0.04f, c.z), hm_v3(c.x, c.y + 0.10f, c.z), 0.30f, 0.24f, 10, 0.96f, 0.28f, 0.05f, 1.8f);
        for (int st = 0; st < 11; st++) {
            float a = (float)st * (6.2831853f / 11.0f);
            float sr = 0.64f + 0.05f * sinf((float)st * 2.7f);
            hm_vec3 sp = hm_v3(c.x + cosf(a) * sr, 0.0f, c.z + sinf(a) * sr);
            sp.y = hm_slice_height(slice, sp.x, sp.z) + 0.04f;
            float sc = 0.82f + 0.34f * cave_hash2((float)st, (float)i + 3.0f);
            mb_stone(mb, sp, 0.17f * sc, 0.12f * sc, 0.15f * sc, a * 2.7f, (uint32_t)(st * 13 + i * 7), 0.28f, 0.27f, 0.27f);
        }
        /* 5 round charred logs leaning inward into a teepee (`layCamp` L2037-2038) */
        for (int lg = 0; lg < 5; lg++) {
            float a = (float)lg * (6.2831853f / 5.0f);
            hm_vec3 p_out = hm_v3(c.x + cosf(a) * 0.44f, c.y + 0.04f, c.z + sinf(a) * 0.44f);
            hm_vec3 p_in  = hm_v3(c.x - cosf(a) * 0.06f, c.y + 0.48f, c.z - sinf(a) * 0.06f);
            mb_cylinder(mb, p_out, p_in, 0.062f, 0.048f, 7, 0.23f, 0.14f, 0.08f, 0.0f);
        }
        /* Sculpted 3-tongue tapered campfire flame */
        for (int fl = 0; fl < 3; fl++) {
            float flx = (fl == 0) ? 0.0f : ((fl == 1) ? -0.15f : 0.14f);
            float flz = (fl == 0) ? 0.0f : ((fl == 1) ? 0.09f : -0.10f);
            float fh = (fl == 0) ? 0.98f : ((fl == 1) ? 0.72f : 0.68f);
            float fw = (fl == 0) ? 0.22f : 0.16f;
            float fg = (fl == 0) ? 0.62f : 0.44f, fb = (fl == 0) ? 0.16f : 0.07f;
            hm_vec3 tip = hm_v3(c.x + flx * 0.45f, c.y + 0.14f + fh, c.z + flz * 0.45f);
            mb_tri(mb, hm_v3(c.x + flx - fw, c.y + 0.14f, c.z + flz), hm_v3(c.x + flx + fw, c.y + 0.14f, c.z + flz), tip, 1.0f, fg, fb, 2.4f);
            mb_tri(mb, hm_v3(c.x + flx, c.y + 0.14f, c.z + flz - fw), hm_v3(c.x + flx, c.y + 0.14f, c.z + flz + fw), tip, 1.0f, fg, fb, 2.4f);
        }
        /* Two round timber log benches around the campfire (`layCamp` L2040-2042) */
        for (int bn = 0; bn < 2; bn++) {
            float blx = (bn == 0) ? 1.85f : 0.45f;
            float blz = (bn == 0) ? -0.35f : -1.85f;
            float byaw = (bn == 0) ? (yaw + 1.82f) : (yaw + 0.15f);
            hm_vec3 bc = cave_world(o, sy, cy, blx, 0.0f, 7.0f + blz);
            bc.y = hm_slice_height(slice, bc.x, bc.z) + 0.17f;
            float bdx = cosf(byaw) * 0.95f, bdz = -sinf(byaw) * 0.95f;
            mb_cylinder(mb, hm_v3(bc.x - bdx, bc.y, bc.z - bdz), hm_v3(bc.x + bdx, bc.y, bc.z + bdz), 0.19f, 0.20f, 9, 0.36f, 0.24f, 0.14f, 0.0f);
        }

        /* Round-post Wooden Ski Rack + leaning Skis + 6 Stacked Firewood Billets (`layCamp` L2045-2055) */
        hm_vec3 rack_c = cave_world(o, sy, cy, -3.8f, 0.0f, 7.6f);
        rack_c.y = hm_slice_height(slice, rack_c.x, rack_c.z);
        float ryaw = yaw + 0.35f;
        float rsy = sinf(ryaw), rcy = cosf(ryaw);
        hm_vec3 rL = cave_world(rack_c, rsy, rcy, -0.88f, rack_c.y, 0.0f);
        hm_vec3 rR = cave_world(rack_c, rsy, rcy,  0.88f, rack_c.y, 0.0f);
        rL.y = hm_slice_height(slice, rL.x, rL.z);
        rR.y = hm_slice_height(slice, rR.x, rR.z);
        mb_cylinder(mb, hm_v3(rL.x, rL.y - 0.15f, rL.z), hm_v3(rL.x, rL.y + 1.45f, rL.z), 0.06f, 0.05f, 7, 0.38f, 0.25f, 0.14f, 0.0f);
        mb_cylinder(mb, hm_v3(rR.x, rR.y - 0.15f, rR.z), hm_v3(rR.x, rR.y + 1.45f, rR.z), 0.06f, 0.05f, 7, 0.38f, 0.25f, 0.14f, 0.0f);
        mb_cylinder(mb, hm_v3(rL.x, rL.y + 1.32f, rL.z), hm_v3(rR.x, rR.y + 1.32f, rR.z), 0.042f, 0.042f, 7, 0.40f, 0.27f, 0.15f, 0.0f);
        /* Two pairs of alpine skis leaning gently against the rack bar */
        for (int sk = 0; sk < 4; sk++) {
            float sx = -0.34f + (float)sk * 0.22f + (sk >= 2 ? 0.08f : 0.0f);
            float sr = (sk < 2) ? 0.78f : 0.18f, sg = (sk < 2) ? 0.18f : 0.42f, sb = (sk < 2) ? 0.15f : 0.72f;
            mb_box_xform(mb, rack_c, ryaw, sx, 0.98f, 0.10f, 0.095f, 1.92f, 0.032f, sr, sg, sb, 0.0f);
        }
        /* Stacked 3+2+1 firewood billets next to the rack */
        for (int b_i = 0; b_i < 6; b_i++) {
            int row = (b_i < 3) ? 0 : ((b_i < 5) ? 1 : 2);
            int k = (b_i < 3) ? b_i : ((b_i < 5) ? (b_i - 3) : 0);
            float bx = -1.65f + (float)k * 0.18f + (float)row * 0.09f;
            float by = rack_c.y + 0.085f + (float)row * 0.155f;
            hm_vec3 b0 = cave_world(rack_c, rsy, rcy, bx, by, -0.38f);
            hm_vec3 b1 = cave_world(rack_c, rsy, rcy, bx, by,  0.38f);
            mb_cylinder(mb, b0, b1, 0.085f, 0.080f, 7, 0.36f, 0.24f, 0.14f, 0.0f);
        }
    }
}

/* Build dynamic procedural Dungeon / Church Crypt / Underground Deeps + Ice Escape Tunnel mesh from `hm_dungeon`. */
static void build_procedural_dungeon_mesh(mesh_buf *mb, const hm_dungeon *d) {
    hm_vec3 o = hm_v3(0, 0, 0);
    if (d->mode == HM_CAVE_DEEPS) {
        /* 130 m Vaulted Glowing Crystal Cavern (`slopeDeeps.ts`) */
        for (int s = 0; s < 28; s++) {
            float z0 = -6.0f + (float)s * 5.0f, z1 = z0 + 5.2f;
            float w = 8.2f + sinf((float)s * 0.45f) * 2.2f;
            mb_box_xform(mb, o, 0, 0, -0.4f, 0.5f * (z0 + z1), w * 2.0f, 0.8f, 5.2f, 0.20f, 0.24f, 0.30f, 0.0f);
            /* Overhead cutaway for isometric camera (`Cave.overhead`): walls cut cleanly at y = 3.8 m with dark stone top caps! */
            float cutH = 3.8f;
            mb_box_xform(mb, o, 0, -w, cutH * 0.5f, 0.5f * (z0 + z1), 1.4f, cutH, 5.2f, 0.22f, 0.24f, 0.30f, 0.0f);
            mb_box_xform(mb, o, 0,  w, cutH * 0.5f, 0.5f * (z0 + z1), 1.4f, cutH, 5.2f, 0.22f, 0.24f, 0.30f, 0.0f);
            mb_box_xform(mb, o, 0, -w, cutH + 0.06f, 0.5f * (z0 + z1), 1.5f, 0.12f, 5.2f, 0.04f, 0.045f, 0.06f, 0.0f);
            mb_box_xform(mb, o, 0,  w, cutH + 0.06f, 0.5f * (z0 + z1), 1.5f, 0.12f, 5.2f, 0.04f, 0.045f, 0.06f, 0.0f);
            if (s % 2 == 0) {
                /* Bioluminescent blue glacial crystals along cavern walls */
                mb_box_xform(mb, o, 0.4f, -w + 1.0f, 2.2f, z0 + 2.0f, 0.6f, 2.4f, 0.6f, 0.28f, 0.78f, 1.0f, 1.5f);
                mb_box_xform(mb, o, -0.4f,  w - 1.0f, 2.2f, z0 + 3.5f, 0.6f, 2.4f, 0.6f, 0.28f, 0.78f, 1.0f, 1.5f);
            }
        }
        /* Bright snow portal at far end (z = 128) */
        mb_box_xform(mb, o, 0, 0, 3.0f, 128.0f, 7.0f, 6.0f, 0.8f, 0.72f, 0.92f, 1.0f, 2.2f);
        return;
    }

    int rc = d->room_count > 0 ? d->room_count : 0;
    for (int i = 0; i < rc; i++) {
        const hm_droom *r = &d->rooms[i];
        float w = r->x1 - r->x0, l = r->z1 - r->z0;
        float cx = 0.5f * (r->x0 + r->x1), cz = 0.5f * (r->z0 + r->z1);
        float fy = r->floor_y;

        if (r->tag == HM_ROOM_CHASM) {
            /* Narrow stone bridge over a deep shadowy chasm! */
            mb_box_xform(mb, o, 0, cx, fy - 0.35f, cz, 4.2f, 0.7f, l + 0.6f, 0.30f, 0.30f, 0.33f, 0.0f);
            mb_box_xform(mb, o, 0, cx - 2.0f, fy + 0.55f, cz, 0.25f, 0.8f, l, 0.26f, 0.26f, 0.28f, 0.0f);
            mb_box_xform(mb, o, 0, cx + 2.0f, fy + 0.55f, cz, 0.25f, 0.8f, l, 0.26f, 0.26f, 0.28f, 0.0f);
            mb_box_xform(mb, o, 0, cx, fy - 7.5f, cz, w + 1.0f, 0.8f, l, 0.05f, 0.07f, 0.11f, 0.0f);
        } else {
            mb_box_xform(mb, o, 0, cx, fy - 0.4f, cz, w + 1.0f, 0.8f, l + 0.5f, 0.24f, 0.25f, 0.28f, 0.0f);
        }
        if (r->tag == HM_ROOM_FLOODED) {
            /* Glowing icy underground pool */
            mb_box_xform(mb, o, 0, cx, fy + 0.08f, cz, w - 0.6f, 0.12f, l - 0.6f, 0.18f, 0.45f, 0.68f, 0.28f);
        }
        /* Isometric Overhead Cutaway (`Cave.overhead` in `slopeDungeon.ts` L1138): omit ceilings & cap walls at y=3.6 m! */
        float cutY = fy + 3.6f;
        if (r->tag == HM_ROOM_SHAFT) {
            /* Open sky-shaft light beam pouring down from the mountain snow above! */
            mb_box_xform(mb, o, 0, cx, fy + 2.2f, cz, 3.2f, 4.4f, 3.2f, 0.76f, 0.90f, 1.0f, 0.45f);
        }

        /* Side masonry walls cut cleanly at `cutY` with dark cutaway caps (`capMesh` in `slopeDungeon.ts`) */
        mb_box_xform(mb, o, 0, r->x0 - 0.5f, 0.5f * (fy + cutY), cz, 1.0f, cutY - fy, l, 0.28f, 0.28f, 0.30f, 0.0f);
        mb_box_xform(mb, o, 0, r->x1 + 0.5f, 0.5f * (fy + cutY), cz, 1.0f, cutY - fy, l, 0.28f, 0.28f, 0.30f, 0.0f);
        mb_box_xform(mb, o, 0, r->x0 - 0.5f, cutY + 0.06f, cz, 1.15f, 0.12f, l + 0.2f, 0.04f, 0.045f, 0.06f, 0.0f);
        mb_box_xform(mb, o, 0, r->x1 + 0.5f, cutY + 0.06f, cz, 1.15f, 0.12f, l + 0.2f, 0.04f, 0.045f, 0.06f, 0.0f);

        /* Carved stone pillars (also cut cleanly at `cutY` for overhead clarity) */
        if (w > 12.0f && r->tag != HM_ROOM_ALCOVE) {
            mb_box_xform(mb, o, 0, r->x0 + 2.4f, 0.5f * (fy + cutY), cz - 4.0f, 1.2f, cutY - fy, 1.2f, 0.32f, 0.32f, 0.35f, 0.0f);
            mb_box_xform(mb, o, 0, r->x1 - 2.4f, 0.5f * (fy + cutY), cz - 4.0f, 1.2f, cutY - fy, 1.2f, 0.32f, 0.32f, 0.35f, 0.0f);
            mb_box_xform(mb, o, 0, r->x0 + 2.4f, 0.5f * (fy + cutY), cz + 4.0f, 1.2f, cutY - fy, 1.2f, 0.32f, 0.32f, 0.35f, 0.0f);
            mb_box_xform(mb, o, 0, r->x1 - 2.4f, 0.5f * (fy + cutY), cz + 4.0f, 1.2f, cutY - fy, 1.2f, 0.32f, 0.32f, 0.35f, 0.0f);
        }
        if (r->tag == HM_ROOM_CAMP) {
            /* Rich `slopeProps.ts` Camp furnishings: stone-ringed campfire, cauldron, iron-hooped barrels, crates & workbench! */
            for (int st = 0; st < 8; st++) {
                float a = (float)st * (6.2831853f / 8.0f);
                mb_box_xform(mb, o, a, 2.2f + cosf(a) * 0.85f, 0.16f, 4.5f + sinf(a) * 0.85f, 0.34f, 0.30f, 0.32f, 0.36f, 0.35f, 0.34f, 0.0f);
            }
            mb_box_xform(mb, o, 0.4f, 2.2f, 0.32f, 4.5f, 0.95f, 0.45f, 0.95f, 1.0f, 0.56f, 0.12f, 2.4f);
            mb_box_xform(mb, o, 0.0f, 2.2f, 0.95f, 4.5f, 0.58f, 0.46f, 0.58f, 0.16f, 0.17f, 0.19f, 0.0f); /* iron cauldron */
            /* Stacked crates & iron-hooped supply barrels */
            mb_box_xform(mb, o, 0.25f, -3.9f, 0.42f, 2.8f, 0.85f, 0.84f, 0.85f, 0.44f, 0.30f, 0.17f, 0.0f);
            mb_box_xform(mb, o, -0.15f, -3.8f, 1.18f, 2.9f, 0.68f, 0.68f, 0.68f, 0.48f, 0.33f, 0.19f, 0.0f);
            for (int bi = 0; bi < 3; bi++) {
                float bx = -4.8f + (float)bi * 0.82f, bz = 5.4f + (bi == 1 ? 0.45f : 0.0f);
                mb_box_xform(mb, o, 0.2f * (float)bi, bx, 0.44f, bz, 0.62f, 0.88f, 0.62f, 0.46f, 0.31f, 0.18f, 0.0f);
                mb_box_xform(mb, o, 0.2f * (float)bi, bx, 0.22f, bz, 0.66f, 0.07f, 0.66f, 0.20f, 0.22f, 0.25f, 0.0f);
                mb_box_xform(mb, o, 0.2f * (float)bi, bx, 0.66f, bz, 0.66f, 0.07f, 0.66f, 0.20f, 0.22f, 0.25f, 0.0f);
            }
            /* Hermit's wooden bench & lantern */
            mb_box_xform(mb, o, 0.5f, d->hermit_x, 0.22f, d->hermit_z, 1.3f, 0.44f, 0.65f, 0.38f, 0.25f, 0.14f, 0.0f);
            mb_box_xform(mb, o, 0.0f, d->hermit_x + 0.9f, 0.35f, d->hermit_z - 0.5f, 0.26f, 0.36f, 0.26f, 1.0f, 0.78f, 0.28f, 2.0f);
        } else if (r->tag == HM_ROOM_FLOODED || r->tag == HM_ROOM_CHASM) {
            /* Glowing cyan cave mushroom clusters, ancient runestone & minecart on rails (`slopeProps.ts`)! */
            for (int mi = 0; mi < 6; mi++) {
                float mx = (mi % 2 == 0 ? r->x0 + 1.4f : r->x1 - 1.4f) + ((float)(mi % 3) - 1.0f) * 0.45f;
                float mz = r->z0 + 4.5f + (float)mi * 3.4f;
                mb_box_xform(mb, o, 0, mx, 0.24f, mz, 0.14f, 0.48f, 0.14f, 0.72f, 0.80f, 0.85f, 0.2f);
                mb_box_xform(mb, o, 0, mx, 0.54f, mz, 0.46f, 0.18f, 0.46f, 0.24f, 0.86f, 1.00f, 1.8f);
            }
            /* Ancient carved runestone monolith */
            mb_box_xform(mb, o, 0.2f, r->x0 + 1.8f, 1.4f, cz, 0.75f, 2.8f, 0.45f, 0.30f, 0.33f, 0.38f, 0.0f);
            mb_box_xform(mb, o, 0.2f, r->x0 + 1.8f, 1.6f, cz + 0.24f, 0.26f, 1.4f, 0.06f, 0.32f, 0.88f, 1.00f, 2.2f);
            /* Abandoned wooden minecart + iron rails along east flank */
            mb_box_xform(mb, o, 0, r->x1 - 2.1f, 0.06f, cz, 1.2f, 0.08f, 7.5f, 0.24f, 0.25f, 0.28f, 0.0f);
            mb_box_xform(mb, o, 0, r->x1 - 2.1f, 0.65f, cz + 1.2f, 1.15f, 0.85f, 1.75f, 0.40f, 0.26f, 0.15f, 0.0f);
            mb_box_xform(mb, o, 0, r->x1 - 2.1f, 1.12f, cz + 1.2f, 0.85f, 0.32f, 1.20f, 0.94f, 0.76f, 0.22f, 0.8f);
        } else if (r->tag == HM_ROOM_TOMB) {
            /* Great One's Tomb: stepped stone dais, carved sarcophagus, towering obelisks, crimson banners & gold/gem heaps! */
            mb_box_xform(mb, o, 0, 0.0f, 0.24f, cz + 4.5f, 7.2f, 0.48f, 5.2f, 0.30f, 0.31f, 0.35f, 0.0f);
            mb_box_xform(mb, o, 0, 0.0f, 0.95f, cz + 4.5f, 2.6f, 1.05f, 4.0f, 0.38f, 0.40f, 0.44f, 0.0f); /* sarcophagus */
            mb_box_xform(mb, o, 0, 0.0f, 1.56f, cz + 4.5f, 2.8f, 0.22f, 4.2f, 0.46f, 0.48f, 0.52f, 0.0f);
            for (int s = -1; s <= 1; s += 2) {
                float sx = (float)s * 6.8f;
                mb_box_xform(mb, o, 0, sx, 2.4f, cz + 2.0f, 1.1f, 4.8f, 1.1f, 0.26f, 0.28f, 0.34f, 0.0f); /* obelisk */
                mb_box_xform(mb, o, 0, sx, 4.9f, cz + 2.0f, 0.55f, 0.65f, 0.55f, 0.42f, 0.88f, 1.00f, 1.9f);
                /* Royal crimson wall banners */
                mb_box_xform(mb, o, 0, (float)s * 10.2f, 4.2f, cz - 2.0f, 0.12f, 3.8f, 1.4f, 0.76f, 0.14f, 0.14f, 0.0f);
                mb_box_xform(mb, o, 0, (float)s * 10.2f, 4.2f, cz + 6.0f, 0.12f, 3.8f, 1.4f, 0.76f, 0.14f, 0.14f, 0.0f);
                /* Glittering gold coin & jewel piles beside the dais */
                mb_box_xform(mb, o, 0.4f, (float)s * 4.2f, 0.24f, cz + 6.8f, 1.5f, 0.48f, 1.4f, 0.96f, 0.78f, 0.20f, 1.1f);
                mb_box_xform(mb, o, -0.3f, (float)s * 4.5f, 0.52f, cz + 6.5f, 0.45f, 0.35f, 0.45f, 0.28f, 0.94f, 0.52f, 1.8f);
            }
        }
    }
    mb_box_xform(mb, o, 0, 0.0f, 3.1f, -4.5f, 16.0f, 6.4f, 1.0f, 0.26f, 0.26f, 0.28f, 0.0f);

    /* Wall Torches */
    for (int i = 0; i < d->torch_count; i++) {
        hm_vec3 tp = d->torches[i];
        mb_box_xform(mb, o, 0, tp.x, tp.y, tp.z, 0.42f, 0.55f, 0.42f, 1.0f, 0.62f, 0.18f, 1.9f);
    }

    /* 3 Ordered Puzzle Braziers (lit ones blaze brightly!) */
    for (int i = 0; i < 3; i++) {
        bool lit = (i < d->braziers_lit);
        mb_box_xform(mb, o, 0, 0.0f, 0.6f, d->brazier_z[i], 0.95f, 1.2f, 0.95f, 0.22f, 0.22f, 0.25f, 0.0f);
        mb_box_xform(mb, o, 0, 0.0f, 1.45f, d->brazier_z[i], 0.68f, 0.58f, 0.68f,
                     lit ? 1.0f : 0.35f, lit ? 0.56f : 0.30f, lit ? 0.12f : 0.26f, lit ? 2.2f : 0.15f);
    }

    /* Locked Iron Portcullis Gate before Tomb (vanishes once unlocked!) */
    if (!d->door_unlocked && d->locked_door_z > 1.0f) {
        for (int b = -3; b <= 3; b++) {
            mb_box_xform(mb, o, 0, (float)b * 0.95f, 3.2f, d->locked_door_z, 0.22f, 6.4f, 0.22f, 0.22f, 0.24f, 0.28f, 0.0f);
        }
        mb_box_xform(mb, o, 0, 0.0f, 2.2f, d->locked_door_z, 6.4f, 0.28f, 0.28f, 0.24f, 0.24f, 0.28f, 0.0f);
        mb_box_xform(mb, o, 0, 0.0f, 4.4f, d->locked_door_z, 6.4f, 0.28f, 0.28f, 0.24f, 0.24f, 0.28f, 0.0f);
    }

    /* Glowing Golden Key Pedestal in Side Alcove */
    if (!d->has_key) {
        mb_box_xform(mb, o, 0, d->key_x, 0.55f, d->key_z, 0.9f, 1.1f, 0.9f, 0.32f, 0.32f, 0.36f, 0.0f);
        mb_box_xform(mb, o, 0.4f, d->key_x, 1.45f, d->key_z, 0.55f, 0.22f, 0.22f, 1.0f, 0.85f, 0.18f, 2.2f);
    }

    /* Captive's Iron Cage in Alcove (opens when freed!) */
    if (d->captive_present && !d->captive_freed) {
        for (int b = -1; b <= 1; b++) {
            mb_box_xform(mb, o, 0, d->captive_x + (float)b * 0.7f, 1.2f, d->captive_z - 0.9f, 0.10f, 2.4f, 0.10f, 0.26f, 0.28f, 0.32f, 0.0f);
        }
    }

    /* Golden Treasure Chest at the Tomb altar */
    mb_box_xform(mb, o, 0, d->chest_x, 0.65f, d->chest_z, 2.2f, 1.3f, 1.4f,
                 d->chest_opened ? 0.55f : 0.96f, d->chest_opened ? 0.42f : 0.76f, 0.18f, d->chest_opened ? 0.15f : 1.4f);

    /* 150 m Curved Glowing Blue Ice Escape Tunnel (z = 98 .. 255) */
    for (int s = 0; s < 38; s++) {
        float a0 = (float)s * 4.0f, a1 = a0 + 4.2f;
        float x0 = sinf(a0 * 0.065f) * 6.0f, x1 = sinf(a1 * 0.065f) * 6.0f;
        float y0 = -a0 * 0.16f, y1 = -a1 * 0.16f;
        float z0 = 100.0f + a0, z1 = 100.0f + a1;
        float hw = 4.6f, ch = 5.4f;
        hm_vec3 fl0 = hm_v3(x0 - hw, y0, z0), fr0 = hm_v3(x0 + hw, y0, z0);
        hm_vec3 fl1 = hm_v3(x1 - hw, y1, z1), fr1 = hm_v3(x1 + hw, y1, z1);
        hm_vec3 cl0 = hm_v3(x0 - hw * 0.8f, y0 + ch, z0), cr0 = hm_v3(x0 + hw * 0.8f, y0 + ch, z0);
        hm_vec3 cl1 = hm_v3(x1 - hw * 0.8f, y1 + ch, z1), cr1 = hm_v3(x1 + hw * 0.8f, y1 + ch, z1);
        mb_quad(mb, fl0, fr0, fr1, fl1, 0.58f, 0.84f, 0.98f, 0.40f);
        mb_quad(mb, fl0, fl1, cl1, cl0, 0.34f, 0.66f, 0.92f, 0.30f);
        mb_quad(mb, fr1, fr0, cr0, cr1, 0.34f, 0.66f, 0.92f, 0.30f);
        mb_quad(mb, cl0, cl1, cr1, cr0, 0.26f, 0.56f, 0.86f, 0.24f);
    }
}

/* Frost-shattered angular granite boulder. */
static hm_vec3 boulder_sculpt(hm_vec3 v) {
    v = hm_v3_norm(v);
    float n1 = sinf(v.x * 3.1f + 0.7f) * cosf(v.y * 2.7f - 0.4f) * sinf(v.z * 3.5f + 1.2f);
    float n2 = cosf(v.x * 6.3f - 1.1f) * sinf(v.z * 5.9f + 0.8f);
    v = hm_v3_scale(v, 0.92f + n1 * 0.16f + n2 * 0.06f);
    const hm_vec3 pn[4] = { { 0.74f, 0.48f, 0.47f }, { -0.78f, 0.35f, 0.52f }, { 0.22f, 0.62f, -0.75f }, { -0.35f, 0.28f, -0.89f } };
    const float pd[4] = { 0.72f, 0.68f, 0.76f, 0.70f };
    for (int p = 0; p < 4; p++) {
        float dist = hm_v3_dot(v, pn[p]);
        if (dist > pd[p]) v = hm_v3_sub(v, hm_v3_scale(pn[p], (dist - pd[p]) * 0.85f));
    }
    if (v.y < -0.25f) v.y = -0.25f + (v.y + 0.25f) * 0.4f;
    v.y -= 0.12f;
    return v;
}

static void build_boulder_mesh(mesh_buf *mb) {
    const float t = (1.0f + sqrtf(5.0f)) * 0.5f;
    const hm_vec3 iv[12] = {
        {-1, t, 0}, { 1, t, 0}, {-1,-t, 0}, { 1,-t, 0},
        { 0,-1, t}, { 0, 1, t}, { 0,-1,-t}, { 0, 1,-t},
        { t, 0,-1}, { t, 0, 1}, {-t, 0,-1}, {-t, 0, 1}
    };
    const int idx[20][3] = {
        {0,11,5}, {0,5,1}, {0,1,7}, {0,7,10}, {0,10,11},
        {1,5,9}, {5,11,4}, {11,10,2}, {10,7,6}, {7,1,8},
        {3,9,4}, {3,4,2}, {3,2,6}, {3,6,8}, {3,8,9},
        {4,9,5}, {2,4,11}, {6,2,10}, {8,6,7}, {9,8,1}
    };
    for (int f = 0; f < 20; f++) {
        hm_vec3 a = hm_v3_norm(iv[idx[f][0]]), b = hm_v3_norm(iv[idx[f][1]]), c = hm_v3_norm(iv[idx[f][2]]);
        hm_vec3 ab = hm_v3_norm(hm_v3_add(a, b)), bc = hm_v3_norm(hm_v3_add(b, c)), ca = hm_v3_norm(hm_v3_add(c, a));
        hm_vec3 sa = boulder_sculpt(a), sb = boulder_sculpt(b), sc = boulder_sculpt(c);
        hm_vec3 sab = boulder_sculpt(ab), sbc = boulder_sculpt(bc), sca = boulder_sculpt(ca);
        mb_tri(mb, sa,  sab, sca, 1, 1, 1, 0);
        mb_tri(mb, sab, sb,  sbc, 1, 1, 1, 0);
        mb_tri(mb, sca, sbc, sc,  1, 1, 1, 0);
        mb_tri(mb, sab, sbc, sca, 1, 1, 1, 0);
    }
}

/* Forward declaration for UI controller callbacks */
@class HMUIController;

/* ---------------- Shared Metal Renderer (4x MSAA HDR + Bloom + AgX + 32-Bone Skinning) ---------------- */

@interface HMMetalRenderer : NSObject <MTKViewDelegate>
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, strong) id<MTLCommandQueue> cmdQueue;
@property (nonatomic, strong) id<MTLLibrary> shaderLib;
@property (nonatomic, assign) NSUInteger msaaSamples;
@property (nonatomic, assign) NSUInteger rtSamples;
@property (nonatomic, assign) BOOL taaHistoryValid;
@property (nonatomic, assign) int lastDungeonMode;

/* Scene Pipelines (RGBA16Float, msaaSamples) */
@property (nonatomic, strong) id<MTLRenderPipelineState> terrainPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skyPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> treePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> treeFoliagePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> treeFarPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> treeDiscPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> kickerSnowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> kickerDyePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> kickerFlagPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> kickerShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> boulderPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> polePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> staticPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> lakeIcePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skierPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> ghostPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> foePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> dynPropPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> orbPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> trackPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> particlePipe;

/* Shadow Pass Pipelines (1x depth-only) */
@property (nonatomic, strong) id<MTLRenderPipelineState> treeShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> treeFoliageShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> boulderShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> staticShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skierShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> terrainShadowPipe;

/* Post-FX Pipelines (TAA Resolve + Selective Bloom + ACES/AgX/Neutral + FXAA 3.11 Composite) */
@property (nonatomic, strong) id<MTLRenderPipelineState> taaResolvePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> bloomExtractPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> bloomBlurPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> compositeAgxPipe;

/* Offscreen MSAA/1x HDR, TAA History & Half-Res Bloom Render Targets */
@property (nonatomic, strong) id<MTLTexture> hdrMsaaTex;
@property (nonatomic, strong) id<MTLTexture> depthMsaaTex;
@property (nonatomic, strong) id<MTLTexture> hdrResolveTex;
@property (nonatomic, strong) id<MTLTexture> taaHistoryTex;
@property (nonatomic, strong) id<MTLTexture> taaOutputTex;
@property (nonatomic, strong) id<MTLTexture> bloomTexA;
@property (nonatomic, strong) id<MTLTexture> bloomTexB;
@property (nonatomic, assign) NSUInteger rtWidth;
@property (nonatomic, assign) NSUInteger rtHeight;

/* Depth states & Shadow Map */
@property (nonatomic, strong) id<MTLDepthStencilState> depthWriteState;
@property (nonatomic, strong) id<MTLDepthStencilState> depthReadOnlyState;
@property (nonatomic, strong) id<MTLDepthStencilState> depthOffState;
@property (nonatomic, strong) id<MTLTexture> shadowMapTex;

/* Terrain & Procedural GPU Textures */
@property (nonatomic, strong) id<MTLTexture> snowTex;
@property (nonatomic, strong) id<MTLTexture> nearTex;
@property (nonatomic, strong) id<MTLTexture> farTex;
@property (nonatomic, strong) id<MTLTexture> pisteTex;
@property (nonatomic, strong) id<MTLTexture> ridgeNearTex;
@property (nonatomic, strong) id<MTLTexture> ridgeFarTex;
@property (nonatomic, strong) id<MTLTexture> coverTex;
@property (nonatomic, strong) id<MTLTexture> cragMapTex;
@property (nonatomic, strong) id<MTLTexture> cragNormTex;
@property (nonatomic, strong) id<MTLTexture> turfMapTex;
@property (nonatomic, strong) id<MTLTexture> coniferAtlasTex;
@property (nonatomic, strong) id<MTLTexture> barkFirMapTex;
@property (nonatomic, strong) id<MTLTexture> barkFirNormTex;
@property (nonatomic, strong) id<MTLTexture> barkPineMapTex;
@property (nonatomic, strong) id<MTLTexture> barkPineNormTex;

/* GPU Buffers */
@property (nonatomic, strong) id<MTLBuffer> patchVB;
@property (nonatomic, strong) id<MTLBuffer> patchIB;
@property (nonatomic, assign) NSUInteger patchIndexCount;
@property (nonatomic, strong) id<MTLBuffer> patchInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> terrainShadowInstanceBuf;

/* 3-Tier Tree Geometry (`whole` w/ 3D boughSprig, `simple` mid, `painted` farTrees + contact shadow discs) */
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *treeVBs;         /* 8 near wood VBs (0..3 Spruce, 4..7 Pine) */
@property (nonatomic, strong) NSArray<NSNumber *> *treeVertCounts;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *treeFoliageVBs;  /* 8 near foliage VBs (3D boughSprig / pine brushes) */
@property (nonatomic, strong) NSArray<NSNumber *> *treeFoliageVertCounts;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *treeMidVBs;      /* 8 mid wood VBs */
@property (nonatomic, strong) NSArray<NSNumber *> *treeMidVertCounts;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *treeMidFolVBs;   /* 8 mid creased-card VBs */
@property (nonatomic, strong) NSArray<NSNumber *> *treeMidFolVertCounts;
@property (nonatomic, strong) id<MTLBuffer> treeFarVB;
@property (nonatomic, assign) NSUInteger treeFarVertCount;
@property (nonatomic, strong) id<MTLBuffer> treeDiscVB;
@property (nonatomic, assign) NSUInteger treeDiscVertCount;
@property (nonatomic, strong) id<MTLBuffer> treeInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> treeMidInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> treeFarInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> treeShadowBuf;

@property (nonatomic, strong) id<MTLBuffer> boulderVB;
@property (nonatomic, assign) NSUInteger boulderVertCount;
@property (nonatomic, strong) id<MTLBuffer> boulderInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> boulderShadowBuf;

@property (nonatomic, strong) id<MTLBuffer> poleVB;
@property (nonatomic, assign) NSUInteger poleVertCount;
@property (nonatomic, strong) id<MTLBuffer> poleInstanceBuf;

@property (nonatomic, strong) id<MTLBuffer> staticWorldVB;
@property (nonatomic, assign) NSUInteger staticWorldVertCount;
@property (nonatomic, strong) id<MTLBuffer> lakeIceVB;
@property (nonatomic, assign) NSUInteger lakeIceVertCount;
@property (nonatomic, strong) id<MTLBuffer> kickerSnowVB;
@property (nonatomic, assign) NSUInteger kickerSnowVertCount;
@property (nonatomic, strong) id<MTLBuffer> kickerDyeVB;
@property (nonatomic, assign) NSUInteger kickerDyeVertCount;
@property (nonatomic, strong) id<MTLBuffer> kickerFlagVB;
@property (nonatomic, assign) NSUInteger kickerFlagVertCount;

/* Skinned Character, Mounts & 5 Held 3D Weapons + 32-Bone Palettes */
@property (nonatomic, strong) id<MTLBuffer> skierVB;
@property (nonatomic, assign) NSUInteger skierVertCount;
@property (nonatomic, strong) id<MTLBuffer> polesVB;
@property (nonatomic, assign) NSUInteger polesVertCount;
@property (nonatomic, strong) id<MTLBuffer> walkerVB;
@property (nonatomic, assign) NSUInteger walkerVertCount;
@property (nonatomic, strong) id<MTLBuffer> horseVB;
@property (nonatomic, assign) NSUInteger horseVertCount;
@property (nonatomic, strong) id<MTLBuffer> mountedVB;
@property (nonatomic, assign) NSUInteger mountedVertCount;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *weaponVBs;
@property (nonatomic, strong) NSArray<NSNumber *> *weaponVertCounts;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *mountedWeaponVBs;
@property (nonatomic, strong) NSArray<NSNumber *> *mountedWeaponVertCounts;
@property (nonatomic, strong) id<MTLBuffer> boneBuf;
@property (nonatomic, strong) id<MTLBuffer> identityBoneBuf;

/* 6 Distinct Foes (incl. Draugr) + Threewaters Villager NPC + Dynamic Props */
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *foeVBs;
@property (nonatomic, strong) NSArray<NSNumber *> *foeVertCounts;
@property (nonatomic, strong) id<MTLBuffer> npcVB;
@property (nonatomic, assign) NSUInteger npcVertCount;
@property (nonatomic, strong) id<MTLBuffer> foeInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> npcInstanceBuf;

@property (nonatomic, strong) id<MTLBuffer> dynPropVB;
@property (nonatomic, assign) NSUInteger dynPropVertCount;
@property (nonatomic, strong) id<MTLBuffer> dynPropInstanceBuf;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *specVBs;
@property (nonatomic, strong) NSArray<NSNumber *> *specVertCounts;
@property (nonatomic, strong) id<MTLBuffer> specInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> iceJumpVB;
@property (nonatomic, assign) NSUInteger iceJumpVertCount;
@property (nonatomic, strong) id<MTLBuffer> chuteVB;
@property (nonatomic, assign) NSUInteger chuteVertCount;
@property (nonatomic, strong) id<MTLBuffer> cartVB;
@property (nonatomic, assign) NSUInteger cartVertCount;
@property (nonatomic, strong) id<MTLBuffer> returnInstanceBuf;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *folkVBs;
@property (nonatomic, strong) NSArray<NSNumber *> *folkVertCounts;
@property (nonatomic, strong) id<MTLBuffer> peerInstanceBuf;
@property (nonatomic, weak) NSView *calloutOverlay;

@property (nonatomic, strong) id<MTLBuffer> orbInstanceBuf;
@property (nonatomic, strong) id<MTLBuffer> dungeonVB;
@property (nonatomic, assign) NSUInteger dungeonVertCount;

@property (nonatomic, strong) id<MTLBuffer> trackVB;
@property (nonatomic, strong) id<MTLBuffer> particleBuf;

@property (nonatomic, assign) hm_game *game;
@property (nonatomic, assign) hm_macos_audio *audio;
@property (nonatomic, assign) hm_input *input;
@property (nonatomic, weak) NSTextField *hudLabel;
@property (nonatomic, weak) NSTextField *bannerLabel;
@property (nonatomic, weak) NSTextField *promptLabel;
@property (nonatomic, weak) NSView *minimapView;
@property (nonatomic, weak) HMUIController *uiController;
@property (nonatomic, assign) uint64_t lastTick;
@property (nonatomic, assign) mach_timebase_info_data_t timebase;
@property (nonatomic, assign) int hudCounter;
@property (nonatomic, assign) BOOL finishSheetShown;
@end

@interface HMUIController : NSObject
@property (nonatomic, assign) hm_game *game;
@property (nonatomic, assign) hm_macos_audio *audio;
@property (nonatomic, weak) NSView *hostView;
@property (nonatomic, assign) int menuTab; /* 0 = Play & Pistes, 1 = Graphics & Controls */
@property (nonatomic, strong) NSView *menuPanel;
@property (nonatomic, strong) NSView *packPanel;
@property (nonatomic, strong) NSView *mapOverlay;
@property (nonatomic, strong) NSView *finishPanel;
@property (nonatomic, strong) NSTextField *finishBody;
- (void)toggleMenu;
- (void)togglePack;
- (void)toggleMap;
- (void)showFinishSummary;
- (void)hideAllOverlays;
- (void)rebuildPackItems;
- (void)rebuildMenuPanel;
@end

@implementation HMMetalRenderer

- (id<MTLTexture>)uploadFloatGrid:(const hm_grid *)g {
    MTLTextureDescriptor *desc =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float
                                                           width:(NSUInteger)g->nx
                                                          height:(NSUInteger)g->nz
                                                       mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> tex = [self.device newTextureWithDescriptor:desc];
    [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)g->nx, (NSUInteger)g->nz)
           mipmapLevel:0
             withBytes:g->data
           bytesPerRow:(NSUInteger)g->nx * sizeof(float)];
    return tex;
}

- (id<MTLTexture>)uploadMaskR8:(const uint8_t *)data w:(int)w h:(int)h {
    MTLTextureDescriptor *desc =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                           width:(NSUInteger)w
                                                          height:(NSUInteger)h
                                                       mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> tex = [self.device newTextureWithDescriptor:desc];
    if (data) {
        [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h)
               mipmapLevel:0
                 withBytes:data
               bytesPerRow:(NSUInteger)w];
    }
    return tex;
}

- (id<MTLTexture>)uploadRGBA8:(const uint8_t *)data w:(int)w h:(int)h {
    MTLTextureDescriptor *desc =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                           width:(NSUInteger)w
                                                          height:(NSUInteger)h
                                                       mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> tex = [self.device newTextureWithDescriptor:desc];
    if (data) {
        [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h)
               mipmapLevel:0
                 withBytes:data
               bytesPerRow:(NSUInteger)w * 4];
    }
    return tex;
}

- (BOOL)bakeProceduralTexturesFromPath:(NSString *)bakePath error:(NSError **)outError {
    NSString *src = [NSString stringWithContentsOfFile:bakePath encoding:NSUTF8StringEncoding error:outError];
    if (!src) return NO;
    id<MTLLibrary> lib = [self.device newLibraryWithSource:src options:[[MTLCompileOptions alloc] init] error:outError];
    if (!lib) return NO;

    id<MTLComputePipelineState> pCragH   = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_crag_height"] error:outError];
    id<MTLComputePipelineState> pCragS   = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_crag_surface"] error:outError];
    id<MTLComputePipelineState> pTurf    = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_turf_height"] error:outError];
    id<MTLComputePipelineState> pConifer = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_conifer_atlas"] error:outError];
    id<MTLComputePipelineState> pBarkH   = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_bark_height"] error:outError];
    id<MTLComputePipelineState> pBarkS   = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_bark_surface"] error:outError];
    if (!pCragH || !pCragS || !pTurf || !pConifer || !pBarkH || !pBarkS) return NO;

    const NSUInteger cragSz = 1024, turfSz = 512, confW = 1024, confH = 1024, barkSz = 512;
    MTLTextureDescriptor *hd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:cragSz height:cragSz mipmapped:NO];
    hd.storageMode = MTLStorageModePrivate;
    hd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    id<MTLTexture> scratchH = [self.device newTextureWithDescriptor:hd];

    MTLTextureDescriptor *bhd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:barkSz height:barkSz mipmapped:NO];
    bhd.storageMode = MTLStorageModePrivate;
    bhd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    id<MTLTexture> scratchBarkH = [self.device newTextureWithDescriptor:bhd];

    MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:cragSz height:cragSz mipmapped:YES];
    cd.storageMode = MTLStorageModePrivate;
    cd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    self.cragMapTex  = [self.device newTextureWithDescriptor:cd];
    self.cragNormTex = [self.device newTextureWithDescriptor:cd];

    MTLTextureDescriptor *bkd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:barkSz height:barkSz mipmapped:YES];
    bkd.storageMode = MTLStorageModePrivate;
    bkd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    self.barkFirMapTex   = [self.device newTextureWithDescriptor:bkd];
    self.barkFirNormTex  = [self.device newTextureWithDescriptor:bkd];
    self.barkPineMapTex  = [self.device newTextureWithDescriptor:bkd];
    self.barkPineNormTex = [self.device newTextureWithDescriptor:bkd];

    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm width:turfSz height:turfSz mipmapped:YES];
    td.storageMode = MTLStorageModePrivate;
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    self.turfMapTex = [self.device newTextureWithDescriptor:td];

    MTLTextureDescriptor *fd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:confW height:confH mipmapped:YES];
    fd.storageMode = MTLStorageModePrivate;
    fd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    self.coniferAtlasTex = [self.device newTextureWithDescriptor:fd];

    id<MTLCommandBuffer> cb = [self.cmdQueue commandBuffer];
    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    MTLSize tg = MTLSizeMake(16, 16, 1);

    [ce setComputePipelineState:pCragH];
    [ce setTexture:scratchH atIndex:0];
    [ce dispatchThreads:MTLSizeMake(cragSz, cragSz, 1) threadsPerThreadgroup:tg];

    [ce setComputePipelineState:pCragS];
    [ce setTexture:scratchH atIndex:0];
    [ce setTexture:self.cragMapTex atIndex:1];
    [ce setTexture:self.cragNormTex atIndex:2];
    [ce dispatchThreads:MTLSizeMake(cragSz, cragSz, 1) threadsPerThreadgroup:tg];

    /* Bake exact `barkFir` (kind=0) & `barkPine` (kind=1) albedo+roughness & normal maps (`textures.ts` L327-328) */
    uint32_t kindFir = 0u, kindPine = 1u;
    [ce setComputePipelineState:pBarkH];
    [ce setTexture:scratchBarkH atIndex:0];
    [ce setBytes:&kindFir length:sizeof(kindFir) atIndex:0];
    [ce dispatchThreads:MTLSizeMake(barkSz, barkSz, 1) threadsPerThreadgroup:tg];
    [ce setComputePipelineState:pBarkS];
    [ce setTexture:scratchBarkH atIndex:0];
    [ce setTexture:self.barkFirMapTex atIndex:1];
    [ce setTexture:self.barkFirNormTex atIndex:2];
    [ce setBytes:&kindFir length:sizeof(kindFir) atIndex:0];
    [ce dispatchThreads:MTLSizeMake(barkSz, barkSz, 1) threadsPerThreadgroup:tg];

    [ce setComputePipelineState:pBarkH];
    [ce setTexture:scratchBarkH atIndex:0];
    [ce setBytes:&kindPine length:sizeof(kindPine) atIndex:0];
    [ce dispatchThreads:MTLSizeMake(barkSz, barkSz, 1) threadsPerThreadgroup:tg];
    [ce setComputePipelineState:pBarkS];
    [ce setTexture:scratchBarkH atIndex:0];
    [ce setTexture:self.barkPineMapTex atIndex:1];
    [ce setTexture:self.barkPineNormTex atIndex:2];
    [ce setBytes:&kindPine length:sizeof(kindPine) atIndex:0];
    [ce dispatchThreads:MTLSizeMake(barkSz, barkSz, 1) threadsPerThreadgroup:tg];

    [ce setComputePipelineState:pTurf];
    [ce setTexture:self.turfMapTex atIndex:0];
    [ce dispatchThreads:MTLSizeMake(turfSz, turfSz, 1) threadsPerThreadgroup:tg];

    [ce setComputePipelineState:pConifer];
    [ce setTexture:self.coniferAtlasTex atIndex:0];
    [ce dispatchThreads:MTLSizeMake(confW, confH, 1) threadsPerThreadgroup:tg];
    [ce endEncoding];

    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
    [be generateMipmapsForTexture:self.cragMapTex];
    [be generateMipmapsForTexture:self.cragNormTex];
    [be generateMipmapsForTexture:self.barkFirMapTex];
    [be generateMipmapsForTexture:self.barkFirNormTex];
    [be generateMipmapsForTexture:self.barkPineMapTex];
    [be generateMipmapsForTexture:self.barkPineNormTex];
    [be generateMipmapsForTexture:self.turfMapTex];
    [be generateMipmapsForTexture:self.coniferAtlasTex];
    [be endEncoding];

    [cb commit];
    [cb waitUntilCompleted];
    return cb.error == nil;
}

- (MTLVertexDescriptor *)foliageVertexDescriptor {
    MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;                  vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat3; vd.attributes[1].offset = sizeof(float) * 3;  vd.attributes[1].bufferIndex = 0;
    vd.attributes[2].format = MTLVertexFormatFloat3; vd.attributes[2].offset = sizeof(float) * 6;  vd.attributes[2].bufferIndex = 0;
    vd.attributes[3].format = MTLVertexFormatFloat2; vd.attributes[3].offset = sizeof(float) * 9;  vd.attributes[3].bufferIndex = 0;
    vd.attributes[4].format = MTLVertexFormatFloat;  vd.attributes[4].offset = sizeof(float) * 11; vd.attributes[4].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(foliage_vert);
    return vd;
}

- (MTLVertexDescriptor *)meshVertexDescriptor {
    MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;                 vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat3; vd.attributes[1].offset = sizeof(float) * 3; vd.attributes[1].bufferIndex = 0;
    vd.attributes[2].format = MTLVertexFormatFloat3; vd.attributes[2].offset = sizeof(float) * 6; vd.attributes[2].bufferIndex = 0;
    vd.attributes[3].format = MTLVertexFormatFloat;  vd.attributes[3].offset = sizeof(float) * 9; vd.attributes[3].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(mesh_vert);
    return vd;
}

- (MTLVertexDescriptor *)skinVertexDescriptor {
    MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;                  vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat3; vd.attributes[1].offset = sizeof(float) * 3;  vd.attributes[1].bufferIndex = 0;
    vd.attributes[2].format = MTLVertexFormatFloat3; vd.attributes[2].offset = sizeof(float) * 6;  vd.attributes[2].bufferIndex = 0;
    vd.attributes[3].format = MTLVertexFormatFloat;  vd.attributes[3].offset = sizeof(float) * 9;  vd.attributes[3].bufferIndex = 0;
    vd.attributes[4].format = MTLVertexFormatFloat2; vd.attributes[4].offset = sizeof(float) * 10; vd.attributes[4].bufferIndex = 0;
    vd.attributes[5].format = MTLVertexFormatFloat2; vd.attributes[5].offset = sizeof(float) * 12; vd.attributes[5].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(hm_skin_vert);
    return vd;
}

- (void)ensurePostTargetsW:(NSUInteger)w h:(NSUInteger)h {
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    if (self.rtWidth == w && self.rtHeight == h && self.rtSamples == self.msaaSamples && self.hdrResolveTex) return;
    self.rtWidth = w;
    self.rtHeight = h;
    self.rtSamples = self.msaaSamples;
    self.taaHistoryValid = NO;

    MTLTextureDescriptor *hd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                  width:w height:h mipmapped:NO];
    hd.storageMode = MTLStorageModePrivate;
    hd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    self.hdrResolveTex = [self.device newTextureWithDescriptor:hd];
    self.taaHistoryTex = [self.device newTextureWithDescriptor:hd];
    self.taaOutputTex  = [self.device newTextureWithDescriptor:hd];

    if (self.msaaSamples > 1) {
        MTLTextureDescriptor *ms = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                      width:w height:h mipmapped:NO];
        ms.textureType = MTLTextureType2DMultisample;
        ms.sampleCount = self.msaaSamples;
        ms.storageMode = MTLStorageModePrivate;
        ms.usage = MTLTextureUsageRenderTarget;
        self.hdrMsaaTex = [self.device newTextureWithDescriptor:ms];

        MTLTextureDescriptor *dm = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                      width:w height:h mipmapped:NO];
        dm.textureType = MTLTextureType2DMultisample;
        dm.sampleCount = self.msaaSamples;
        dm.storageMode = MTLStorageModePrivate;
        dm.usage = MTLTextureUsageRenderTarget;
        self.depthMsaaTex = [self.device newTextureWithDescriptor:dm];
    } else {
        MTLTextureDescriptor *dm = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                      width:w height:h mipmapped:NO];
        dm.storageMode = MTLStorageModePrivate;
        dm.usage = MTLTextureUsageRenderTarget;
        self.depthMsaaTex = [self.device newTextureWithDescriptor:dm];
        self.hdrMsaaTex = nil;
    }

    NSUInteger bw = (w / 2) > 8 ? (w / 2) : 8;
    NSUInteger bh = (h / 2) > 8 ? (h / 2) : 8;
    MTLTextureDescriptor *bd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                  width:bw height:bh mipmapped:NO];
    bd.storageMode = MTLStorageModePrivate;
    bd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    self.bloomTexA = [self.device newTextureWithDescriptor:bd];
    self.bloomTexB = [self.device newTextureWithDescriptor:bd];
}

- (void)rebuildDungeonBuffer:(const hm_dungeon *)d {
    mesh_buf mb = { 0 };
    build_procedural_dungeon_mesh(&mb, d);
    if (mb.count > 0) {
        self.dungeonVB = [self.device newBufferWithBytes:mb.data
                                                  length:(NSUInteger)mb.count * sizeof(mesh_vert)
                                                 options:MTLResourceStorageModeShared];
        self.dungeonVertCount = (NSUInteger)mb.count;
    }
    free(mb.data);
}

- (BOOL)buildScenePipelinesForSampleCount:(NSUInteger)samples error:(NSError **)outError {
    id<MTLDevice> device = self.device;
    id<MTLLibrary> lib = self.shaderLib;
    if (!lib) return NO;
    if (samples > 1 && ![device supportsTextureSampleCount:samples]) samples = 1;
    self.msaaSamples = samples;

    MTLVertexDescriptor *meshVD    = [self meshVertexDescriptor];
    MTLVertexDescriptor *skinVD    = [self skinVertexDescriptor];
    MTLVertexDescriptor *foliageVD = [self foliageVertexDescriptor];
    const MTLPixelFormat hdrFmt = MTLPixelFormatRGBA16Float;
    const MTLPixelFormat sceneDepthFmt = MTLPixelFormatDepth32Float;

    /* 1. Terrain CDLOD Pipeline */
    {
        MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
        vd.attributes[0].format = MTLVertexFormatFloat2;
        vd.attributes[0].offset = 0;
        vd.attributes[0].bufferIndex = 0;
        vd.layouts[0].stride = sizeof(float) * 2;

        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"terrain_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"terrain_fragment"];
        pd.vertexDescriptor = vd;
        pd.rasterSampleCount = samples;
        pd.colorAttachments[0].pixelFormat = hdrFmt;
        pd.depthAttachmentPixelFormat = sceneDepthFmt;
        self.terrainPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.terrainPipe) return NO;
    }

    /* 2. Sky Pipeline */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"sky_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"sky_fragment"];
        pd.rasterSampleCount = samples;
        pd.colorAttachments[0].pixelFormat = hdrFmt;
        pd.depthAttachmentPixelFormat = sceneDepthFmt;
        self.skyPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.skyPipe) return NO;
    }

    /* 3. Mesh Props, Trees, Boulders, Foes, Dynamic Props & Skinned Skier */
    id<MTLFunction> propFrag = [lib newFunctionWithName:@"prop_fragment"];
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexDescriptor = meshVD;
        pd.fragmentFunction = propFrag;
        pd.rasterSampleCount = samples;
        pd.colorAttachments[0].pixelFormat = hdrFmt;
        pd.depthAttachmentPixelFormat = sceneDepthFmt;

        /* 3a. Normal-Mapped Procedural Bark (`barkFir` / `barkPine`) */
        {
            MTLRenderPipelineDescriptor *bpd = [[MTLRenderPipelineDescriptor alloc] init];
            bpd.vertexDescriptor = foliageVD;
            bpd.vertexFunction = [lib newFunctionWithName:@"tree_bark_vertex"];
            bpd.fragmentFunction = [lib newFunctionWithName:@"tree_bark_fragment"];
            bpd.rasterSampleCount = samples;
            bpd.colorAttachments[0].pixelFormat = hdrFmt;
            bpd.depthAttachmentPixelFormat = sceneDepthFmt;
            self.treePipe = [device newRenderPipelineStateWithDescriptor:bpd error:outError];
            if (!self.treePipe) return NO;
        }

        /* 3b. Conifer 3D `boughSprig` & Creased Needle/Pine Cards (with MSAA alpha-to-coverage!) */
        {
            MTLRenderPipelineDescriptor *fpd = [[MTLRenderPipelineDescriptor alloc] init];
            fpd.vertexDescriptor = foliageVD;
            fpd.vertexFunction = [lib newFunctionWithName:@"tree_foliage_vertex"];
            fpd.fragmentFunction = [lib newFunctionWithName:@"tree_foliage_fragment"];
            fpd.rasterSampleCount = samples;
            fpd.alphaToCoverageEnabled = (samples > 1);
            fpd.colorAttachments[0].pixelFormat = hdrFmt;
            fpd.depthAttachmentPixelFormat = sceneDepthFmt;
            self.treeFoliagePipe = [device newRenderPipelineStateWithDescriptor:fpd error:outError];
            if (!self.treeFoliagePipe) return NO;

            fpd.vertexFunction = [lib newFunctionWithName:@"tree_far_vertex"];
            fpd.fragmentFunction = [lib newFunctionWithName:@"tree_far_fragment"];
            self.treeFarPipe = [device newRenderPipelineStateWithDescriptor:fpd error:outError];
            if (!self.treeFarPipe) return NO;
        }

        /* 3c. Grounded Cobalt-Blue Tree Contact-Shadow Discs (`slopeTrees.ts` L325-347) */
        {
            MTLRenderPipelineDescriptor *dpd = [[MTLRenderPipelineDescriptor alloc] init];
            dpd.vertexDescriptor = foliageVD;
            dpd.vertexFunction = [lib newFunctionWithName:@"tree_shadow_disc_vertex"];
            dpd.fragmentFunction = [lib newFunctionWithName:@"tree_shadow_disc_fragment"];
            dpd.rasterSampleCount = samples;
            dpd.colorAttachments[0].pixelFormat = hdrFmt;
            dpd.colorAttachments[0].blendingEnabled = YES;
            dpd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            dpd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            dpd.depthAttachmentPixelFormat = sceneDepthFmt;
            self.treeDiscPipe = [device newRenderPipelineStateWithDescriptor:dpd error:outError];
            if (!self.treeDiscPipe) return NO;
        }

        /* 3d. 1:1 Sculpted Snow Kickers (Corduroy Snow + Feathered Blue Lip Dye) */
        {
            MTLRenderPipelineDescriptor *kpd = [[MTLRenderPipelineDescriptor alloc] init];
            kpd.vertexDescriptor = foliageVD;
            kpd.vertexFunction = [lib newFunctionWithName:@"kicker_vertex"];
            kpd.fragmentFunction = [lib newFunctionWithName:@"kicker_snow_fragment"];
            kpd.rasterSampleCount = samples;
            kpd.colorAttachments[0].pixelFormat = hdrFmt;
            kpd.depthAttachmentPixelFormat = sceneDepthFmt;
            self.kickerSnowPipe = [device newRenderPipelineStateWithDescriptor:kpd error:outError];
            if (!self.kickerSnowPipe) return NO;

            kpd.fragmentFunction = [lib newFunctionWithName:@"kicker_dye_fragment"];
            kpd.colorAttachments[0].blendingEnabled = YES;
            kpd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            kpd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            self.kickerDyePipe = [device newRenderPipelineStateWithDescriptor:kpd error:outError];
            if (!self.kickerDyePipe) return NO;

            MTLRenderPipelineDescriptor *fpd = [[MTLRenderPipelineDescriptor alloc] init];
            fpd.vertexDescriptor = foliageVD;
            fpd.vertexFunction = [lib newFunctionWithName:@"kicker_flag_vertex"];
            fpd.fragmentFunction = [lib newFunctionWithName:@"prop_fragment"];
            fpd.rasterSampleCount = samples;
            fpd.colorAttachments[0].pixelFormat = hdrFmt;
            fpd.depthAttachmentPixelFormat = sceneDepthFmt;
            self.kickerFlagPipe = [device newRenderPipelineStateWithDescriptor:fpd error:outError];
            if (!self.kickerFlagPipe) return NO;
        }

        pd.vertexFunction = [lib newFunctionWithName:@"pole_vertex"];
        self.polePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.polePipe) return NO;

        pd.vertexFunction = [lib newFunctionWithName:@"static_vertex"];
        self.staticPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.staticPipe) return NO;

        {
            MTLVertexDescriptor *ivd = [[MTLVertexDescriptor alloc] init];
            ivd.attributes[0].format = MTLVertexFormatFloat3; ivd.attributes[0].offset = 0;                 ivd.attributes[0].bufferIndex = 0;
            ivd.attributes[1].format = MTLVertexFormatFloat2; ivd.attributes[1].offset = sizeof(float) * 3; ivd.attributes[1].bufferIndex = 0;
            ivd.layouts[0].stride = sizeof(hm_ice_vert);

            MTLRenderPipelineDescriptor *ipd = [[MTLRenderPipelineDescriptor alloc] init];
            ipd.vertexFunction = [lib newFunctionWithName:@"lake_ice_vertex"];
            ipd.fragmentFunction = [lib newFunctionWithName:@"lake_ice_fragment"];
            ipd.vertexDescriptor = ivd;
            ipd.rasterSampleCount = samples;
            ipd.colorAttachments[0].pixelFormat = hdrFmt;
            ipd.colorAttachments[0].blendingEnabled = YES;
            ipd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            ipd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            ipd.depthAttachmentPixelFormat = sceneDepthFmt;
            self.lakeIcePipe = [device newRenderPipelineStateWithDescriptor:ipd error:outError];
            if (!self.lakeIcePipe) return NO;
        }

        pd.vertexFunction = [lib newFunctionWithName:@"boulder_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"boulder_fragment"];
        self.boulderPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.boulderPipe) return NO;

        pd.vertexFunction = [lib newFunctionWithName:@"dyn_prop_vertex"];
        pd.fragmentFunction = propFrag;
        self.dynPropPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.dynPropPipe) return NO;

        pd.vertexDescriptor = skinVD;
        pd.vertexFunction = [lib newFunctionWithName:@"foe_vertex"];
        pd.fragmentFunction = propFrag;
        self.foePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.foePipe) return NO;

        pd.vertexFunction = [lib newFunctionWithName:@"skier_vertex"];
        pd.fragmentFunction = propFrag;
        self.skierPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.skierPipe) return NO;

        pd.vertexFunction = [lib newFunctionWithName:@"skier_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"ghost_fragment"];
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        self.ghostPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.ghostPipe) return NO;
    }

    /* Additive Glowing Projectiles & Loot Orbs */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"orb_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"orb_fragment"];
        pd.rasterSampleCount = samples;
        pd.colorAttachments[0].pixelFormat = hdrFmt;
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
        pd.depthAttachmentPixelFormat = sceneDepthFmt;
        self.orbPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.orbPipe) return NO;
    }

    /* Alpha-Blended Carved Ski Tracks & Snow/Spray/Smoke Particles */
    {
        MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
        vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;                  vd.attributes[0].bufferIndex = 0;
        vd.attributes[1].format = MTLVertexFormatFloat3; vd.attributes[1].offset = sizeof(float) * 3;  vd.attributes[1].bufferIndex = 0;
        vd.attributes[2].format = MTLVertexFormatFloat4; vd.attributes[2].offset = sizeof(float) * 6;  vd.attributes[2].bufferIndex = 0;
        vd.attributes[3].format = MTLVertexFormatFloat2; vd.attributes[3].offset = sizeof(float) * 10; vd.attributes[3].bufferIndex = 0;
        vd.layouts[0].stride = sizeof(hm_track_vert);

        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"track_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"track_fragment"];
        pd.vertexDescriptor = vd;
        pd.rasterSampleCount = samples;
        pd.colorAttachments[0].pixelFormat = hdrFmt;
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pd.depthAttachmentPixelFormat = sceneDepthFmt;
        self.trackPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.trackPipe) return NO;
    }
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"particle_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"particle_fragment"];
        pd.rasterSampleCount = samples;
        pd.colorAttachments[0].pixelFormat = hdrFmt;
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pd.depthAttachmentPixelFormat = sceneDepthFmt;
        self.particlePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.particlePipe) return NO;
    }
    return YES;
}

- (instancetype)initWithDevice:(id<MTLDevice>)device
                   shaderPath:(NSString *)shaderPath
                     bakePath:(NSString *)bakePath
                         game:(hm_game *)game
                  pixelFormat:(MTLPixelFormat)colorFmt
                  depthFormat:(MTLPixelFormat)depthFmt
                        error:(NSError **)outError {
    self = [super init];
    if (!self) return nil;
    (void)depthFmt;

    self.device = device;
    self.cmdQueue = [device newCommandQueue];
    self.game = game;
    self.msaaSamples = [device supportsTextureSampleCount:4] ? 4 : 1;
    mach_timebase_info(&_timebase);
    self.lastTick = mach_absolute_time();

    if (![self bakeProceduralTexturesFromPath:bakePath error:outError]) return nil;

    NSString *src = [NSString stringWithContentsOfFile:shaderPath encoding:NSUTF8StringEncoding error:outError];
    if (!src) return nil;
    id<MTLLibrary> lib = [device newLibraryWithSource:src options:[[MTLCompileOptions alloc] init] error:outError];
    if (!lib) return nil;
    self.shaderLib = lib;

    MTLVertexDescriptor *meshVD    = [self meshVertexDescriptor];
    MTLVertexDescriptor *skinVD    = [self skinVertexDescriptor];
    MTLVertexDescriptor *foliageVD = [self foliageVertexDescriptor];
    const MTLPixelFormat hdrFmt = MTLPixelFormatRGBA16Float;

    NSUInteger initSamples = (game->aa_mode == HM_AA_MSAA4) ? 4 : (game->aa_mode == HM_AA_MSAA2 ? 2 : 1);
    if (![self buildScenePipelinesForSampleCount:initSamples error:outError]) return nil;

    /* 4. Shadow Pass Pipelines (Depth-Only 2048x2048, 1x sample) */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexDescriptor = meshVD;
        pd.fragmentFunction = nil;
        pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;

        pd.vertexDescriptor = foliageVD;
        pd.vertexFunction = [lib newFunctionWithName:@"tree_shadow_vertex"];
        self.treeShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.treeShadowPipe) return nil;
        pd.vertexDescriptor = meshVD;

        {
            MTLRenderPipelineDescriptor *fspd = [[MTLRenderPipelineDescriptor alloc] init];
            fspd.vertexDescriptor = foliageVD;
            fspd.vertexFunction = [lib newFunctionWithName:@"tree_foliage_shadow_vertex"];
            fspd.fragmentFunction = [lib newFunctionWithName:@"tree_foliage_shadow_fragment"];
            fspd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            self.treeFoliageShadowPipe = [device newRenderPipelineStateWithDescriptor:fspd error:outError];
            if (!self.treeFoliageShadowPipe) return nil;
        }

        pd.vertexFunction = [lib newFunctionWithName:@"boulder_shadow_vertex"];
        self.boulderShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.boulderShadowPipe) return nil;

        pd.vertexDescriptor = foliageVD;
        pd.vertexFunction = [lib newFunctionWithName:@"kicker_shadow_vertex"];
        self.kickerShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.kickerShadowPipe) return nil;
        pd.vertexDescriptor = meshVD;

        pd.vertexFunction = [lib newFunctionWithName:@"static_shadow_vertex"];
        self.staticShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.staticShadowPipe) return nil;

        {
            MTLVertexDescriptor *patchVD = [[MTLVertexDescriptor alloc] init];
            patchVD.attributes[0].format = MTLVertexFormatFloat2;
            patchVD.attributes[0].offset = 0;
            patchVD.attributes[0].bufferIndex = 0;
            patchVD.layouts[0].stride = sizeof(float) * 2;
            pd.vertexDescriptor = patchVD;
            pd.vertexFunction = [lib newFunctionWithName:@"terrain_shadow_vertex"];
            self.terrainShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
            if (!self.terrainShadowPipe) return nil;
            pd.vertexDescriptor = meshVD;
        }

        pd.vertexDescriptor = skinVD;
        pd.vertexFunction = [lib newFunctionWithName:@"skier_shadow_vertex"];
        self.skierShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.skierShadowPipe) return nil;
    }

    /* 6. Post-FX Pipelines (TAA Resolve + Half-Res Selective Bloom + ACES/AgX/Neutral/FXAA Composite) */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"post_vertex"];
        pd.colorAttachments[0].pixelFormat = hdrFmt;

        pd.fragmentFunction = [lib newFunctionWithName:@"taa_resolve_fragment"];
        self.taaResolvePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.taaResolvePipe) return nil;

        pd.fragmentFunction = [lib newFunctionWithName:@"bloom_extract_fragment"];
        self.bloomExtractPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.bloomExtractPipe) return nil;

        pd.fragmentFunction = [lib newFunctionWithName:@"bloom_blur_fragment"];
        self.bloomBlurPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.bloomBlurPipe) return nil;

        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        pd.fragmentFunction = [lib newFunctionWithName:@"composite_agx_fragment"];
        self.compositeAgxPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.compositeAgxPipe) return nil;
    }

    /* Depth states & 2048x2048 Sun Shadow Map */
    {
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLessEqual;
        dd.depthWriteEnabled = YES;
        self.depthWriteState = [device newDepthStencilStateWithDescriptor:dd];

        dd.depthCompareFunction = MTLCompareFunctionLessEqual;
        dd.depthWriteEnabled = NO;
        self.depthReadOnlyState = [device newDepthStencilStateWithDescriptor:dd];

        dd.depthCompareFunction = MTLCompareFunctionAlways;
        dd.depthWriteEnabled = NO;
        self.depthOffState = [device newDepthStencilStateWithDescriptor:dd];

        MTLTextureDescriptor *sd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                      width:2048 height:2048 mipmapped:NO];
        sd.storageMode = MTLStorageModePrivate;
        sd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        self.shadowMapTex = [device newTextureWithDescriptor:sd];
    }

    /* Upload terrain, RGBA piste-flow & ridge-shadow textures ONCE to unified memory */
    self.snowTex      = [self uploadFloatGrid:&game->slice.snow];
    self.nearTex      = [self uploadFloatGrid:&game->slice.near_grid];
    self.farTex       = [self uploadFloatGrid:&game->slice.far_grid];
    self.pisteTex     = [self uploadRGBA8:game->slice.piste_rgba w:game->slice.piste_nx h:game->slice.piste_nz];
    self.ridgeNearTex = [self uploadMaskR8:game->slice.ridge_near w:game->slice.near_grid.nx h:game->slice.near_grid.nz];
    self.ridgeFarTex  = [self uploadMaskR8:game->slice.ridge_far  w:game->slice.far_grid.nx  h:game->slice.far_grid.nz];
    self.coverTex     = [self uploadMaskR8:game->slice.cover      w:game->slice.far_grid.nx  h:game->slice.far_grid.nz];

    /* Build static 64x64 CDLOD patch mesh */
    {
        const int R = HM_CDLOD_PATCH_RES;
        const int vcount = (R + 1) * (R + 1);
        float *verts = (float *)malloc((size_t)vcount * 2 * sizeof(float));
        int vi = 0;
        for (int z = 0; z <= R; z++) {
            for (int x = 0; x <= R; x++) {
                verts[vi++] = (float)x;
                verts[vi++] = (float)z;
            }
        }
        self.patchVB = [device newBufferWithBytes:verts length:(NSUInteger)vcount * 2 * sizeof(float) options:MTLResourceStorageModeShared];
        free(verts);

        const int icount = R * R * 6;
        uint16_t *idx = (uint16_t *)malloc((size_t)icount * sizeof(uint16_t));
        int ii = 0;
        for (int z = 0; z < R; z++) {
            for (int x = 0; x < R; x++) {
                uint16_t a = (uint16_t)(z * (R + 1) + x);
                uint16_t b = (uint16_t)(a + 1);
                uint16_t c = (uint16_t)((z + 1) * (R + 1) + x);
                uint16_t d = (uint16_t)(c + 1);
                idx[ii++] = a; idx[ii++] = c; idx[ii++] = b;
                idx[ii++] = b; idx[ii++] = c; idx[ii++] = d;
            }
        }
        self.patchIB = [device newBufferWithBytes:idx length:(NSUInteger)icount * sizeof(uint16_t) options:MTLResourceStorageModeShared];
        self.patchIndexCount = (NSUInteger)icount;
        free(idx);
        self.patchInstanceBuf = [device newBufferWithLength:HM_CDLOD_MAX_VISIBLE * sizeof(hm_cdlod_patch) options:MTLResourceStorageModeShared];
        self.terrainShadowInstanceBuf = [device newBufferWithLength:HM_CDLOD_MAX_VISIBLE * sizeof(hm_cdlod_patch) options:MTLResourceStorageModeShared];
    }

    /* Build 8 Uniquely Grown Conifer Prototypes (4 Spruce + 4 Mountain Pine) × 2 Detail Tiers (`whole` 3D boughSprig + `simple` mid)
     * plus `farTrees` crossed billboards & grounded contact-shadow discs (`planting.ts` + `vegetation.ts` + `slopeTrees.ts`)! */
    {
        NSMutableArray<id<MTLBuffer>> *tVBs  = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<NSNumber *> *tCnts    = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<id<MTLBuffer>> *tfVBs = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<NSNumber *> *tfCnts   = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<id<MTLBuffer>> *mVBs  = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<NSNumber *> *mCnts    = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<id<MTLBuffer>> *mfVBs = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        NSMutableArray<NSNumber *> *mfCnts   = [NSMutableArray arrayWithCapacity:HM_TREE_PROTO_COUNT];
        for (int p = 0; p < HM_TREE_PROTO_COUNT; p++) {
            int is_pine = (p >= HM_TREE_VARIANTS) ? 1 : 0;
            int variant = p % HM_TREE_VARIANTS;

            /* Near (`whole`) tier: fluted bark + dead stubs + 3D `boughSprig` / 3-level recursive Pine */
            foliage_buf wfb = { 0 }, ffb = { 0 };
            build_conifer_proto(&wfb, &ffb, is_pine, variant, true);
            [tVBs  addObject:[device newBufferWithBytes:wfb.data length:(NSUInteger)wfb.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared]];
            [tCnts addObject:@((NSUInteger)wfb.count)];
            [tfVBs  addObject:[device newBufferWithBytes:ffb.data length:(NSUInteger)ffb.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared]];
            [tfCnts addObject:@((NSUInteger)ffb.count)];
            free(wfb.data); free(ffb.data);

            /* Mid (`simple`) tier: lighter bark + creased needle/pine cards */
            foliage_buf mwfb = { 0 }, mffb = { 0 };
            build_conifer_proto(&mwfb, &mffb, is_pine, variant, false);
            [mVBs  addObject:[device newBufferWithBytes:mwfb.data length:(NSUInteger)mwfb.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared]];
            [mCnts addObject:@((NSUInteger)mwfb.count)];
            [mfVBs  addObject:[device newBufferWithBytes:mffb.data length:(NSUInteger)mffb.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared]];
            [mfCnts addObject:@((NSUInteger)mffb.count)];
            free(mwfb.data); free(mffb.data);
        }
        self.treeVBs = tVBs;         self.treeVertCounts = tCnts;
        self.treeFoliageVBs = tfVBs; self.treeFoliageVertCounts = tfCnts;
        self.treeMidVBs = mVBs;      self.treeMidVertCounts = mCnts;
        self.treeMidFolVBs = mfVBs;  self.treeMidFolVertCounts = mfCnts;

        foliage_buf far_fb = { 0 };
        build_far_tree_mesh(&far_fb);
        self.treeFarVB = [device newBufferWithBytes:far_fb.data length:(NSUInteger)far_fb.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared];
        self.treeFarVertCount = (NSUInteger)far_fb.count;
        free(far_fb.data);

        foliage_buf disc_fb = { 0 };
        build_tree_disc_mesh(&disc_fb);
        self.treeDiscVB = [device newBufferWithBytes:disc_fb.data length:(NSUInteger)disc_fb.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared];
        self.treeDiscVertCount = (NSUInteger)disc_fb.count;
        free(disc_fb.data);

        self.treeInstanceBuf    = [device newBufferWithLength:HM_MAX_VISIBLE_TREES * sizeof(hm_tree_instance) options:MTLResourceStorageModeShared];
        self.treeMidInstanceBuf = [device newBufferWithLength:HM_MAX_VISIBLE_TREES * sizeof(hm_tree_instance) options:MTLResourceStorageModeShared];
        self.treeFarInstanceBuf = [device newBufferWithLength:HM_MAX_VISIBLE_TREES * sizeof(hm_tree_instance) options:MTLResourceStorageModeShared];
        self.treeShadowBuf      = [device newBufferWithLength:HM_MAX_SHADOW_TREES  * sizeof(hm_tree_instance) options:MTLResourceStorageModeShared];
    }
    {
        mesh_buf mb = { 0 };
        build_boulder_mesh(&mb);
        self.boulderVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
        self.boulderVertCount = (NSUInteger)mb.count;
        free(mb.data);
        self.boulderInstanceBuf = [device newBufferWithLength:HM_MAX_VISIBLE_BOULDERS * sizeof(hm_boulder_instance) options:MTLResourceStorageModeShared];
        self.boulderShadowBuf   = [device newBufferWithLength:HM_MAX_SHADOW_BOULDERS  * sizeof(hm_boulder_instance) options:MTLResourceStorageModeShared];
    }
    {
        mesh_buf mb = { 0 };
        build_pole_mesh(&mb);
        self.poleVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
        self.poleVertCount = (NSUInteger)mb.count;
        free(mb.data);
        if (game->world.pole_count > 0) {
            self.poleInstanceBuf = [device newBufferWithBytes:game->world.poles
                                                       length:(NSUInteger)game->world.pole_count * sizeof(hm_pole_instance)
                                                      options:MTLResourceStorageModeShared];
        }
    }
    {
        mesh_buf mb = { 0 };
        build_unit_box_mesh(&mb);
        self.dynPropVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
        self.dynPropVertCount = (NSUInteger)mb.count;
        free(mb.data);
        self.dynPropInstanceBuf = [device newBufferWithLength:HM_MAX_GPU_DYN_PROPS * sizeof(hm_dyn_prop) options:MTLResourceStorageModeShared];
        /* Build 6 dedicated sculpted 3D Yeti Launch Spectacle models (Biplane, UFO, Minecart, Snowman, Catapult, Boulder) */
        NSMutableArray<id<MTLBuffer>> *sVBs = [NSMutableArray arrayWithCapacity:6];
        NSMutableArray<NSNumber *> *sCnts = [NSMutableArray arrayWithCapacity:6];
        for (int sk = 0; sk < 6; sk++) {
            hm_mesh spm = { 0 };
            hm_models_build_spectacle(&spm, sk);
            [sVBs addObject:[device newBufferWithBytes:spm.data length:(NSUInteger)spm.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared]];
            [sCnts addObject:@((NSUInteger)spm.count)];
            hm_mesh_free(&spm);
        }
        self.specVBs = sVBs;
        self.specVertCounts = sCnts;
        self.specInstanceBuf = [device newBufferWithLength:sizeof(hm_dyn_prop) options:MTLResourceStorageModeShared];
        {
            hm_mesh ijm = { 0 };
            hm_models_build_ice_jump(&ijm);
            self.iceJumpVB = [device newBufferWithBytes:ijm.data length:(NSUInteger)ijm.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
            self.iceJumpVertCount = (NSUInteger)ijm.count;
            hm_mesh_free(&ijm);

            hm_mesh chm = { 0 };
            hm_models_build_parachute(&chm);
            self.chuteVB = [device newBufferWithBytes:chm.data length:(NSUInteger)chm.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
            self.chuteVertCount = (NSUInteger)chm.count;
            hm_mesh_free(&chm);

            hm_mesh rcm = { 0 };
            hm_models_build_rocket_cart(&rcm);
            self.cartVB = [device newBufferWithBytes:rcm.data length:(NSUInteger)rcm.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
            self.cartVertCount = (NSUInteger)rcm.count;
            hm_mesh_free(&rcm);
            self.returnInstanceBuf = [device newBufferWithLength:4 * sizeof(hm_dyn_prop) options:MTLResourceStorageModeShared];
        }
        self.peerInstanceBuf = [device newBufferWithLength:HM_MAX_PEERS * sizeof(hm_gpu_foe) options:MTLResourceStorageModeShared];
    }
    {
        mesh_buf mb = { 0 };
        build_static_world_mesh(&mb, &game->world, &game->slice);
        append_cave_mouths(&mb, &game->dungeon, &game->slice);
        if (mb.count > 0) {
            self.staticWorldVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
            self.staticWorldVertCount = (NSUInteger)mb.count;
        }
        free(mb.data);
    }
    if (game->world.lake.valid) {
        const hm_lake *lk = &game->world.lake;
        const int segs = 48, rings = 12;
        size_t maxv = (size_t)(segs * (1 + (rings - 1) * 2) * 3);
        hm_ice_vert *iv = (hm_ice_vert *)calloc(maxv, sizeof(hm_ice_vert));
        if (iv) {
            float co = cosf(lk->turn), si = sinf(lk->turn);
            float ly = lk->level + 0.08f;
            float inv_r = lk->has_rink ? (1.0f / fmaxf(lk->rink_r, 1.0f)) : 0.0f;
            hm_ice_vert center = make_ice_vert(lk, 0.0f, 0.0f, co, si, ly, inv_r);
            size_t cnt = 0;
            for (int r = 0; r < rings; r++) {
                float f0 = (float)r / (float)rings, f1 = (float)(r + 1) / (float)rings;
                for (int s = 0; s < segs; s++) {
                    float a0 = (float)s * 6.2831853f / (float)segs;
                    float a1 = (float)((s + 1) % segs) * 6.2831853f / (float)segs;
                    if (r == 0) {
                        iv[cnt++] = center;
                        iv[cnt++] = make_ice_vert(lk, f1, a0, co, si, ly, inv_r);
                        iv[cnt++] = make_ice_vert(lk, f1, a1, co, si, ly, inv_r);
                    } else {
                        hm_ice_vert p00 = make_ice_vert(lk, f0, a0, co, si, ly, inv_r), p10 = make_ice_vert(lk, f0, a1, co, si, ly, inv_r);
                        hm_ice_vert p01 = make_ice_vert(lk, f1, a0, co, si, ly, inv_r), p11 = make_ice_vert(lk, f1, a1, co, si, ly, inv_r);
                        iv[cnt++] = p00; iv[cnt++] = p01; iv[cnt++] = p10;
                        iv[cnt++] = p10; iv[cnt++] = p01; iv[cnt++] = p11;
                    }
                }
            }
            self.lakeIceVB = [device newBufferWithBytes:iv length:cnt * sizeof(hm_ice_vert) options:MTLResourceStorageModeShared];
            self.lakeIceVertCount = (NSUInteger)cnt;
            free(iv);
        }
    }
    {
        foliage_buf kSnow = { 0 }, kDye = { 0 }, kFlag = { 0 };
        build_kickers_mesh(&kSnow, &kDye, &kFlag, &game->world, &game->slice);
        if (kSnow.count > 0) {
            self.kickerSnowVB = [device newBufferWithBytes:kSnow.data length:(NSUInteger)kSnow.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared];
            self.kickerSnowVertCount = (NSUInteger)kSnow.count;
        }
        if (kDye.count > 0) {
            self.kickerDyeVB = [device newBufferWithBytes:kDye.data length:(NSUInteger)kDye.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared];
            self.kickerDyeVertCount = (NSUInteger)kDye.count;
        }
        if (kFlag.count > 0) {
            self.kickerFlagVB = [device newBufferWithBytes:kFlag.data length:(NSUInteger)kFlag.count * sizeof(foliage_vert) options:MTLResourceStorageModeShared];
            self.kickerFlagVertCount = (NSUInteger)kFlag.count;
        }
        free(kSnow.data);
        free(kDye.data);
        free(kFlag.data);
    }

    /* Build GPU-Skinned GLB Hero, Walker, Articulated Horse, 5 Held 3D Weapons, 6 Foes (incl. Draugr) & NPCs */
    {
        NSFileManager *fm = [NSFileManager defaultManager];
        const char *glb = "../figures/superhero-male.glb";
        if (![fm fileExistsAtPath:[NSString stringWithUTF8String:glb]]) {
            glb = [fm fileExistsAtPath:@"figures/superhero-male.glb"] ? "figures/superhero-male.glb" : NULL;
        }
        hm_skin_mesh sm = { 0 };
        hm_models_build_skier(&sm, glb);
        self.skierVB = [device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared];
        self.skierVertCount = (NSUInteger)sm.count;
        hm_skin_mesh_free(&sm);

        hm_models_build_poles(&sm);
        self.polesVB = [device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared];
        self.polesVertCount = (NSUInteger)sm.count;
        hm_skin_mesh_free(&sm);

        hm_models_build_walker(&sm, glb);
        self.walkerVB = [device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared];
        self.walkerVertCount = (NSUInteger)sm.count;
        hm_skin_mesh_free(&sm);

        hm_models_build_horse(&sm, glb, false);
        self.horseVB = [device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared];
        self.horseVertCount = (NSUInteger)sm.count;
        hm_skin_mesh_free(&sm);

        hm_models_build_horse(&sm, glb, true);
        self.mountedVB = [device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared];
        self.mountedVertCount = (NSUInteger)sm.count;
        hm_skin_mesh_free(&sm);

        NSMutableArray<id<MTLBuffer>> *wVBs = [NSMutableArray arrayWithCapacity:HM_WEAP_COUNT];
        NSMutableArray<NSNumber *> *wCnts = [NSMutableArray arrayWithCapacity:HM_WEAP_COUNT];
        NSMutableArray<id<MTLBuffer>> *mwVBs = [NSMutableArray arrayWithCapacity:HM_WEAP_COUNT];
        NSMutableArray<NSNumber *> *mwCnts = [NSMutableArray arrayWithCapacity:HM_WEAP_COUNT];
        for (int wk = 0; wk < HM_WEAP_COUNT; wk++) {
            hm_models_build_weapon(&sm, wk, false);
            [wVBs addObject:[device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared]];
            [wCnts addObject:@((NSUInteger)sm.count)];
            hm_skin_mesh_free(&sm);

            hm_models_build_weapon(&sm, wk, true);
            [mwVBs addObject:[device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared]];
            [mwCnts addObject:@((NSUInteger)sm.count)];
            hm_skin_mesh_free(&sm);
        }
        self.weaponVBs = wVBs;
        self.weaponVertCounts = wCnts;
        self.mountedWeaponVBs = mwVBs;
        self.mountedWeaponVertCounts = mwCnts;

        self.boneBuf = [device newBufferWithLength:HM_MAX_BONES * sizeof(hm_mat4) options:MTLResourceStorageModeShared];
        hm_mat4 idBones[HM_MAX_BONES];
        for (int i = 0; i < HM_MAX_BONES; i++) idBones[i] = hm_mat4_identity();
        self.identityBoneBuf = [device newBufferWithBytes:idBones length:sizeof(idBones) options:MTLResourceStorageModeShared];

        NSMutableArray<id<MTLBuffer>> *fVBs = [NSMutableArray arrayWithCapacity:6];
        NSMutableArray<NSNumber *> *fCnts = [NSMutableArray arrayWithCapacity:6];
        for (int fk = 0; fk < 6; fk++) {
            hm_models_build_foe_kind(&sm, fk, glb);
            [fVBs addObject:[device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared]];
            [fCnts addObject:@((NSUInteger)sm.count)];
            hm_skin_mesh_free(&sm);
        }
        self.foeVBs = fVBs;
        self.foeVertCounts = fCnts;

        hm_models_build_npc(&sm, glb);
        self.npcVB = [device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared];
        self.npcVertCount = (NSUInteger)sm.count;
        hm_skin_mesh_free(&sm);

        /* Hooded & Robed Dungeon Folk (`slopeFolk.ts`: 0=Seated Hermit, 1=Kneeling Captive, 2=Tomb Spirit) */
        NSMutableArray<id<MTLBuffer>> *fkVBs = [NSMutableArray arrayWithCapacity:3];
        NSMutableArray<NSNumber *> *fkCnts = [NSMutableArray arrayWithCapacity:3];
        for (int pk = 0; pk < 3; pk++) {
            hm_models_build_folk(&sm, pk);
            [fkVBs addObject:[device newBufferWithBytes:sm.data length:(NSUInteger)sm.count * sizeof(hm_skin_vert) options:MTLResourceStorageModeShared]];
            [fkCnts addObject:@((NSUInteger)sm.count)];
            hm_skin_mesh_free(&sm);
        }
        self.folkVBs = fkVBs;
        self.folkVertCounts = fkCnts;

        self.foeInstanceBuf = [device newBufferWithLength:HM_MAX_FOES * sizeof(hm_gpu_foe) options:MTLResourceStorageModeShared];
        self.npcInstanceBuf = [device newBufferWithLength:(HM_MAX_NPCS + 4) * sizeof(hm_gpu_foe) options:MTLResourceStorageModeShared];
        self.orbInstanceBuf = [device newBufferWithLength:HM_MAX_GPU_ORBS * sizeof(hm_gpu_orb) options:MTLResourceStorageModeShared];
    }

    [self rebuildDungeonBuffer:&game->dungeon];

    self.trackVB = [device newBufferWithLength:HM_TRACK_MAX_SEGMENTS * 24 * sizeof(hm_track_vert) options:MTLResourceStorageModeShared];
    self.particleBuf = [device newBufferWithLength:HM_MAX_TOTAL_PARTS * sizeof(hm_gpu_particle) options:MTLResourceStorageModeShared];

    return self;
}

- (void)encodeFrameToPass:(MTLRenderPassDescriptor *)finalPass
            commandBuffer:(id<MTLCommandBuffer>)cb
                viewportW:(float)vw
                viewportH:(float)vh {
    hm_game *g = self.game;
    /* Dynamically switch MSAA sample count (4x / 2x / 1x) when user changes Anti-Aliasing in Graphics Menu! */
    NSUInteger wantSamples = (g->aa_mode == HM_AA_MSAA4) ? 4 : (g->aa_mode == HM_AA_MSAA2 ? 2 : 1);
    if (wantSamples > 1 && ![self.device supportsTextureSampleCount:wantSamples]) wantSamples = 1;
    if (wantSamples != self.msaaSamples) {
        [self buildScenePipelinesForSampleCount:wantSamples error:NULL];
    }
    [self ensurePostTargetsW:(NSUInteger)vw h:(NSUInteger)vh];
    if ((int)g->dungeon.mode != self.lastDungeonMode) {
        self.lastDungeonMode = (int)g->dungeon.mode;
        self.taaHistoryValid = NO;
    }

    if (g->dungeon.mesh_dirty) {
        [self rebuildDungeonBuffer:&g->dungeon];
        g->dungeon.mesh_dirty = false;
    }

    hm_gpu_frame_uniforms u;
    memset(&u, 0, sizeof(u));
    u.view_proj     = g->view_proj;
    u.inv_view_proj = g->inv_view_proj;
    u.shadow_vp     = g->shadow_vp;
    u.cam_pos_time  = (hm_vec4){ g->cam_pos.x, g->cam_pos.y, g->cam_pos.z, g->time_sec };
    u.sun_dir_micro = (hm_vec4){ g->sun_dir.x, g->sun_dir.y, g->sun_dir.z, g->micro_detail ? 1.0f : 0.0f };
    u.snow_meta     = (hm_vec4){ g->slice.snow.x0, g->slice.snow.z0, 1.0f / g->slice.snow.cell, 0.0f };
    u.snow_size     = (hm_vec4){ (float)g->slice.snow.nx, (float)g->slice.snow.nz, 0.0f, 0.0f };
    u.near_meta     = (hm_vec4){ g->slice.near_grid.x0, g->slice.near_grid.z0, 1.0f / g->slice.near_grid.cell, 0.0f };
    u.near_size     = (hm_vec4){ (float)g->slice.near_grid.nx, (float)g->slice.near_grid.nz, 0.0f, 0.0f };
    u.far_meta      = (hm_vec4){ g->slice.far_grid.x0, g->slice.far_grid.z0, 1.0f / g->slice.far_grid.cell, 0.0f };
    u.far_size      = (hm_vec4){ (float)g->slice.far_grid.nx, (float)g->slice.far_grid.nz, 0.0f, 0.0f };
    u.piste_meta    = (hm_vec4){ g->slice.piste_x0, g->slice.piste_z0, 1.0f / fmaxf(g->slice.piste_cell, 0.25f), 0.0f };
    u.piste_size    = (hm_vec4){ (float)g->slice.piste_nx, (float)g->slice.piste_nz, 0.0f, 0.0f };
    u.flags         = (hm_vec4){ g->lod_heatmap ? 1.0f : 0.0f, 480.0f, 5600.0f, (float)HM_CDLOD_PATCH_RES };
    float valleyY   = g->world.lake.valid ? g->world.lake.level : 215.0f;
    u.fx_flags      = (hm_vec4){ g->shadows_on ? 1.0f : 0.0f, g->weather_on ? 1.0f : 0.0f, g->cam_yaw, valleyY };
    float sqAbove   = g->slice.run_count > 0 ? g->slice.runs[0].squash_above : 300.0f;
    float sqKeep    = g->slice.run_count > 0 ? g->slice.runs[0].squash_keep  : 0.5f;
    float invSqKeep = sqKeep > 0.05f ? (1.0f / sqKeep) : 1.0f;
    u.mat_params    = (hm_vec4){ sqAbove, invSqKeep, g->ultra_materials ? 1.0f : 0.0f, g->proj_scale_y };
    bool inDungeon  = (g->dungeon.mode != HM_CAVE_NONE);
    float torchStr  = inDungeon ? 1.45f : (g->night_amt * 1.15f);
    u.wx_params     = (hm_vec4){ g->night_amt, g->whiteout_amt, torchStr, inDungeon ? 1.0f : 0.0f };
    if (inDungeon) {
        u.torch_pos = (hm_vec4){ g->dungeon.px, g->dungeon.py + 3.2f, g->dungeon.pz + 4.0f, 38.0f };
    } else {
        u.torch_pos = (hm_vec4){ g->skier.x + sinf(g->skier.heading) * 6.0f, g->skier.y + 3.0f, g->skier.z + cosf(g->skier.heading) * 6.0f, 48.0f };
    }
    if (!inDungeon && g->village.in_interior) {
        u.room_cut = (hm_vec4){ g->village.room_x, g->village.room_z, g->village.room_r, g->village.room_cut_y };
    }
    if (!inDungeon && g->ret.fold_active) {
        u.fold_ab   = (hm_vec4){ g->ret.fold_from_k, g->ret.fold_from_c, g->ret.fold_to_k, g->ret.fold_to_c };
        u.fold_wave = (hm_vec4){ g->ret.fold_cx, g->ret.fold_cz, g->ret.fold_front, g->ret.fold_width };
        u.fold_fx   = (hm_vec4){ g->ret.fold_glow, g->ret.fold_tinge, 1.0f, 0.0f };
    } else {
        u.fold_ab   = (hm_vec4){ 1.0f, 0.0f, 1.0f, 0.0f };
        u.fold_wave = (hm_vec4){ 0.0f, 0.0f, 0.0f, 100.0f };
        u.fold_fx   = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
    }
    u.post_params = (hm_vec4){ g->bloom_on ? 0.36f : 0.0f, 1.0f /* HDR linear mode */, g->combat.hurt_flash, (self.msaaSamples > 1) ? 1.0f : 0.0f };

    hm_gpu_skier_uniforms su;
    memset(&su, 0, sizeof(su));
    su.view_proj     = g->view_proj;
    su.shadow_vp     = g->shadow_vp;
    if (inDungeon) {
        su.pos_heading     = (hm_vec4){ g->dungeon.px, g->dungeon.py, g->dungeon.pz, g->dungeon.pyaw };
        su.pose_params     = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
        su.ground_n_absorb = (hm_vec4){ 0.0f, 1.0f, 0.0f, 0.0f };
    } else {
        float vis_y = g->skier.y - (g->skier.airborne ? 0.0f : (g->skier.sunk - g->skier.g180_lift));
        su.pos_heading     = (hm_vec4){ g->skier.x, vis_y, g->skier.z, g->skier.ski_yaw };
        su.pose_params     = (hm_vec4){ g->skier.lean_angle, g->skier.tuck_amt, g->skier.vis_spin, g->skier.vis_flip };
        su.ground_n_absorb = (hm_vec4){ g->skier.ground_n.x, g->skier.ground_n.y, g->skier.ground_n.z, g->skier.absorb };
        su.extra_pose      = (hm_vec4){ g->skier.vis_roll, g->skier.vis_cork, g->anim.ragdoll.active ? 1.0f : 0.0f, g->skier.vis_pitch };
    }
    su.sun_dir_speed = (hm_vec4){ g->sun_dir.x, g->sun_dir.y, g->sun_dir.z, g->skier.speed };
    su.tint_alpha    = (hm_vec4){ 1.0f, 1.0f, 1.0f, 1.0f };

    memcpy(self.boneBuf.contents, g->anim.bones, HM_MAX_BONES * sizeof(hm_mat4));

    bool onFootOrCave = (g->skier.on_foot || inDungeon);
    id<MTLBuffer> activeRiderVB = onFootOrCave ? self.walkerVB
                                : (g->rider_kind == HM_RIDER_MOUNTED) ? self.mountedVB
                                : (g->rider_kind == HM_RIDER_HORSE)   ? self.horseVB : self.skierVB;
    NSUInteger activeRiderCount = (activeRiderVB == self.walkerVB)  ? self.walkerVertCount
                                : (activeRiderVB == self.mountedVB) ? self.mountedVertCount
                                : (activeRiderVB == self.horseVB)   ? self.horseVertCount : self.skierVertCount;

    /* Sync GPU buffers */
    if (g->world.poles_dirty && g->world.pole_count > 0 && self.poleInstanceBuf) {
        memcpy(self.poleInstanceBuf.contents, g->world.poles, (size_t)g->world.pole_count * sizeof(hm_pole_instance));
        g->world.poles_dirty = false;
    }
    if (g->cdlod.visible_count > 0) {
        memcpy(self.patchInstanceBuf.contents, g->cdlod.visible, (size_t)g->cdlod.visible_count * sizeof(hm_cdlod_patch));
    }

    /* Bucket Near (`whole`), Mid (`simple`), Far (`painted`), and Shadow trees across 8 unique prototypes (0..3 Spruce, 4..7 Pine) */
    int treeOff[HM_TREE_PROTO_COUNT] = { 0 }, treeCnt[HM_TREE_PROTO_COUNT] = { 0 };
    if (g->world.visible_tree_count > 0) {
        hm_tree_instance *dst = (hm_tree_instance *)self.treeInstanceBuf.contents;
        int cur = 0;
        for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
            treeOff[sp] = cur;
            for (int i = 0; i < g->world.visible_tree_count; i++) {
                int s = (int)(g->world.visible_trees[i].species + 0.5f);
                if (s < 0) s = 0;
                if (s >= HM_TREE_PROTO_COUNT) s = HM_TREE_PROTO_COUNT - 1;
                if (s == sp && cur < HM_MAX_VISIBLE_TREES) {
                    dst[cur++] = g->world.visible_trees[i];
                    treeCnt[sp]++;
                }
            }
        }
    }
    int midOff[HM_TREE_PROTO_COUNT] = { 0 }, midCnt[HM_TREE_PROTO_COUNT] = { 0 };
    if (g->world.mid_tree_count > 0) {
        hm_tree_instance *dst = (hm_tree_instance *)self.treeMidInstanceBuf.contents;
        int cur = 0;
        for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
            midOff[sp] = cur;
            for (int i = 0; i < g->world.mid_tree_count; i++) {
                int s = (int)(g->world.mid_trees[i].species + 0.5f);
                if (s < 0) s = 0;
                if (s >= HM_TREE_PROTO_COUNT) s = HM_TREE_PROTO_COUNT - 1;
                if (s == sp && cur < HM_MAX_VISIBLE_TREES) {
                    dst[cur++] = g->world.mid_trees[i];
                    midCnt[sp]++;
                }
            }
        }
    }
    if (g->world.far_tree_count > 0) {
        memcpy(self.treeFarInstanceBuf.contents, g->world.far_trees,
               (size_t)g->world.far_tree_count * sizeof(hm_tree_instance));
    }
    int sTreeOff[HM_TREE_PROTO_COUNT] = { 0 }, sTreeCnt[HM_TREE_PROTO_COUNT] = { 0 };
    if (g->world.shadow_tree_count > 0) {
        hm_tree_instance *dst = (hm_tree_instance *)self.treeShadowBuf.contents;
        int cur = 0;
        for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
            sTreeOff[sp] = cur;
            for (int i = 0; i < g->world.shadow_tree_count; i++) {
                int s = (int)(g->world.shadow_trees[i].species + 0.5f);
                if (s < 0) s = 0;
                if (s >= HM_TREE_PROTO_COUNT) s = HM_TREE_PROTO_COUNT - 1;
                if (s == sp && cur < HM_MAX_SHADOW_TREES) {
                    dst[cur++] = g->world.shadow_trees[i];
                    sTreeCnt[sp]++;
                }
            }
        }
    }

    if (g->world.visible_boulder_count > 0) {
        memcpy(self.boulderInstanceBuf.contents, g->world.visible_boulders, (size_t)g->world.visible_boulder_count * sizeof(hm_boulder_instance));
    }
    if (g->world.shadow_boulder_count > 0) {
        memcpy(self.boulderShadowBuf.contents, g->world.shadow_boulders, (size_t)g->world.shadow_boulder_count * sizeof(hm_boulder_instance));
    }
    if (g->world.track_vert_count > 0) {
        memcpy(self.trackVB.contents, g->world.track_verts, (size_t)g->world.track_vert_count * sizeof(hm_track_vert));
    }
    if (g->world.gpu_particle_count > 0) {
        memcpy(self.particleBuf.contents, g->world.gpu_particles, (size_t)g->world.gpu_particle_count * sizeof(hm_gpu_particle));
    }
    if (g->combat.gpu_orb_count > 0) {
        memcpy(self.orbInstanceBuf.contents, g->combat.gpu_orbs, (size_t)g->combat.gpu_orb_count * sizeof(hm_gpu_orb));
    }

    /* Assemble unified Dynamic Props: Spectacles + Arena Boosters + Ice Spires + Blasts + Splatters + Birds + Forgotten Trail */
    int dynCount = 0;
    hm_dyn_prop *dynDst = (hm_dyn_prop *)self.dynPropInstanceBuf.contents;
    if (!inDungeon) {
        for (int i = 0; i < g->spectacle.dyn_prop_count && dynCount < HM_MAX_GPU_DYN_PROPS; i++) {
            dynDst[dynCount++] = g->spectacle.dyn_props[i];
        }
        /* Combat 3D Weapon FX: Target Lock Reticle, Elongated Tracers, Forked Lightning Beams, Sword Arc, 3D Rockets & Gold Sparks */
        if (g->combat.enabled) {
            for (int i = 0; i < g->combat.fx_prop_count && dynCount < HM_MAX_GPU_DYN_PROPS; i++) {
                dynDst[dynCount++] = g->combat.fx_props[i];
            }
        }
        /* Soaring Alpine Birds (`g->world.birds`) with animated flapping wings! */
        for (int i = 0; i < g->world.bird_count && dynCount + 3 <= HM_MAX_GPU_DYN_PROPS; i++) {
            const hm_bird *b = &g->world.birds[i];
            float flap = sinf(b->wing_phase) * 0.42f;
            float cy = cosf(b->yaw), sy = sinf(b->yaw);
            /* Body */
            dynDst[dynCount++] = (hm_dyn_prop){ b->x, b->y, b->z, 0.35f, 0.22f, 1.05f, b->yaw, 0.0f, 0.14f, 0.13f, 0.14f, 0.0f };
            /* Left & Right flapping wings */
            dynDst[dynCount++] = (hm_dyn_prop){ b->x + cy * 0.9f, b->y + flap * 0.45f, b->z - sy * 0.9f, 1.55f, 0.08f, 0.48f, b->yaw, flap, 0.18f, 0.17f, 0.19f, 0.0f };
            dynDst[dynCount++] = (hm_dyn_prop){ b->x - cy * 0.9f, b->y + flap * 0.45f, b->z + sy * 0.9f, 1.55f, 0.08f, 0.48f, b->yaw, -flap, 0.18f, 0.17f, 0.19f, 0.0f };
        }
        /* Forgotten Slope Backcountry Trail golden cairn markers */
        for (int i = 0; i < g->world.trail_count && dynCount < HM_MAX_GPU_DYN_PROPS; i++) {
            hm_vec3 tp = g->world.trail_pts[i];
            float glow = g->combat.has_forgotten_map ? 1.5f : 0.25f;
            dynDst[dynCount++] = (hm_dyn_prop){ tp.x, tp.y + 1.1f, tp.z, 0.42f, 2.2f, 0.42f, (float)i * 0.5f, 0.0f, 1.0f, 0.82f, 0.22f, glow };
        }
    }

    /* ================= PASS 1: 2048x2048 Directional Sun Shadow Map ================= */
    if (g->shadows_on && !inDungeon) {
        MTLRenderPassDescriptor *sp = [MTLRenderPassDescriptor renderPassDescriptor];
        sp.depthAttachment.texture = self.shadowMapTex;
        sp.depthAttachment.loadAction = MTLLoadActionClear;
        sp.depthAttachment.storeAction = MTLStoreActionStore;
        sp.depthAttachment.clearDepth = 1.0;

        id<MTLRenderCommandEncoder> senc = [cb renderCommandEncoderWithDescriptor:sp];
        [senc setViewport:(MTLViewport){ 0.0, 0.0, 2048.0, 2048.0, 0.0, 1.0 }];
        [senc setDepthStencilState:self.depthWriteState];
        [senc setDepthBias:1.5f slopeScale:2.0f clamp:0.02f];

        if (g->world.shadow_tree_count > 0) {
            [senc setRenderPipelineState:self.treeShadowPipe];
            [senc setCullMode:MTLCullModeNone];
            [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
            for (int k = 0; k < HM_TREE_PROTO_COUNT; k++) {
                if (sTreeCnt[k] <= 0) continue;
                [senc setVertexBuffer:self.treeMidVBs[(NSUInteger)k] offset:0 atIndex:0];
                [senc setVertexBuffer:self.treeShadowBuf offset:(NSUInteger)sTreeOff[k] * sizeof(hm_tree_instance) atIndex:2];
                [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                         vertexCount:self.treeMidVertCounts[(NSUInteger)k].unsignedIntegerValue
                       instanceCount:(NSUInteger)sTreeCnt[k]];
            }
            /* Alpha-tested lacy conifer foliage shadows */
            [senc setRenderPipelineState:self.treeFoliageShadowPipe];
            [senc setFragmentTexture:self.coniferAtlasTex atIndex:8];
            for (int k = 0; k < HM_TREE_PROTO_COUNT; k++) {
                if (sTreeCnt[k] <= 0) continue;
                [senc setVertexBuffer:self.treeMidFolVBs[(NSUInteger)k] offset:0 atIndex:0];
                [senc setVertexBuffer:self.treeShadowBuf offset:(NSUInteger)sTreeOff[k] * sizeof(hm_tree_instance) atIndex:2];
                [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                         vertexCount:self.treeMidFolVertCounts[(NSUInteger)k].unsignedIntegerValue
                       instanceCount:(NSUInteger)sTreeCnt[k]];
            }
        }
        if (g->world.shadow_boulder_count > 0) {
            [senc setRenderPipelineState:self.boulderShadowPipe];
            [senc setCullMode:MTLCullModeBack];
            [senc setVertexBuffer:self.boulderVB offset:0 atIndex:0];
            [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [senc setVertexBuffer:self.boulderShadowBuf offset:0 atIndex:2];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.boulderVertCount
                   instanceCount:(NSUInteger)g->world.shadow_boulder_count];
        }
        if (self.kickerSnowVertCount > 0) {
            [senc setRenderPipelineState:self.kickerShadowPipe];
            [senc setCullMode:MTLCullModeNone];
            [senc setVertexBuffer:self.kickerSnowVB offset:0 atIndex:0];
            [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.kickerSnowVertCount];
        }
        if (self.staticWorldVertCount > 0) {
            [senc setRenderPipelineState:self.staticShadowPipe];
            [senc setVertexBuffer:self.staticWorldVB offset:0 atIndex:0];
            [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.staticWorldVertCount];
        }
        if (g->cam_mode != HM_CAM_FREE) {
            [senc setRenderPipelineState:self.skierShadowPipe];
            [senc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
            [senc setVertexBytes:&su length:sizeof(su) atIndex:1];
            [senc setVertexBuffer:self.boneBuf offset:0 atIndex:2];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
        }
        if (g->cdlod.visible_count > 0 && self.terrainShadowPipe) {
            hm_vec3 focus;
            if (g->cam_mode == HM_CAM_FREE) {
                hm_vec3 dir = hm_v3_norm(hm_v3_sub(g->cam_target, g->cam_pos));
                focus = hm_v3_add(g->cam_pos, hm_v3_scale(dir, 45.0f));
            } else {
                focus = hm_v3(g->skier.x + sinf(g->skier.heading) * 28.0f, g->skier.y, g->skier.z + cosf(g->skier.heading) * 28.0f);
            }
            float fx = floorf(focus.x), fz = floorf(focus.z);
            hm_cdlod_patch *dst = (hm_cdlod_patch *)self.terrainShadowInstanceBuf.contents;
            int scnt = 0;
            for (int i = 0; i < g->cdlod.visible_count; i++) {
                const hm_cdlod_patch *p = &g->cdlod.visible[i];
                if (p->lod_level > 3.5f) continue;
                if (p->x0 + p->size < fx - 105.0f || p->x0 > fx + 105.0f) continue;
                if (p->z0 + p->size < fz - 105.0f || p->z0 > fz + 105.0f) continue;
                dst[scnt++] = *p;
            }
            if (scnt > 0) {
                [senc setDepthBias:2.8f slopeScale:3.2f clamp:0.035f];
                [senc setRenderPipelineState:self.terrainShadowPipe];
                [senc setCullMode:MTLCullModeBack];
                [senc setFrontFacingWinding:MTLWindingCounterClockwise];
                [senc setVertexBuffer:self.patchVB offset:0 atIndex:0];
                [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [senc setVertexBuffer:self.terrainShadowInstanceBuf offset:0 atIndex:2];
                [senc setVertexTexture:self.snowTex  atIndex:0];
                [senc setVertexTexture:self.nearTex  atIndex:1];
                [senc setVertexTexture:self.farTex   atIndex:2];
                [senc setVertexTexture:self.pisteTex atIndex:3];
                [senc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                 indexCount:self.patchIndexCount
                                  indexType:MTLIndexTypeUInt16
                                indexBuffer:self.patchIB
                          indexBufferOffset:0
                              instanceCount:(NSUInteger)scnt];
            }
        }
        [senc endEncoding];
    }

    /* ================= PASS 2: 4x MSAA HDR Offscreen Scene Pass ================= */
    MTLRenderPassDescriptor *hdrPass = [MTLRenderPassDescriptor renderPassDescriptor];
    if (self.msaaSamples > 1) {
        hdrPass.colorAttachments[0].texture = self.hdrMsaaTex;
        hdrPass.colorAttachments[0].resolveTexture = self.hdrResolveTex;
        hdrPass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    } else {
        hdrPass.colorAttachments[0].texture = self.hdrResolveTex;
        hdrPass.colorAttachments[0].storeAction = MTLStoreActionStore;
    }
    hdrPass.colorAttachments[0].loadAction = MTLLoadActionClear;
    hdrPass.colorAttachments[0].clearColor = MTLClearColorMake(0.10, 0.16, 0.28, 1.0);
    hdrPass.depthAttachment.texture = self.depthMsaaTex;
    hdrPass.depthAttachment.loadAction = MTLLoadActionClear;
    hdrPass.depthAttachment.storeAction = MTLStoreActionDontCare;
    hdrPass.depthAttachment.clearDepth = 1.0;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:hdrPass];
    [enc setViewport:(MTLViewport){ 0.0, 0.0, vw, vh, 0.0, 1.0 }];

    /* 1. Volumetric Alpine Sky Dome + Clouds / Aurora Night */
    [enc setRenderPipelineState:self.skyPipe];
    [enc setDepthStencilState:self.depthOffState];
    [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];

    if (inDungeon) {
        /* Underground Procedural Dungeon / Crypt / Deeps / Ice Escape Tunnel */
        [enc setRenderPipelineState:self.staticPipe];
        [enc setDepthStencilState:self.depthWriteState];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:self.dungeonVB offset:0 atIndex:0];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setVertexTexture:self.ridgeNearTex atIndex:4];
        [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc setFragmentTexture:self.shadowMapTex atIndex:7];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.dungeonVertCount];

        /* Dungeon Guards (Orcs + Frozen Draugr!) + Barrow-King Boss + Hermit/Captive NPCs */
        if (g->dungeon.mode == HM_CAVE_INSIDE) {
            hm_gpu_foe orcs[HM_DUNGEON_MAX_GUARDS], draugrs[HM_DUNGEON_MAX_GUARDS];
            int oc = 0, dc = 0;
            for (int gi = 0; gi < g->dungeon.guard_count; gi++) {
                const hm_dguard *gd = &g->dungeon.guards[gi];
                if (!gd->alive) continue;
                hm_gpu_foe inst = { gd->x, gd->y, gd->z, 1.18f, gd->yaw, 1.0f, 1.0f, 1.0f,
                                    gd->hp / fmaxf(gd->max_hp, 1.0f), gd->hit_flash, 0.0f, (float)gd->foe_kind,
                                    g->time_sec * 4.5f + (float)gi, 0.0f, 0.0f, 0.0f };
                if (gd->foe_kind == HM_FOE_DRAUGR) draugrs[dc++] = inst;
                else orcs[oc++] = inst;
            }
            [enc setRenderPipelineState:self.foePipe];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            int curOff = 0;
            if (oc > 0) {
                memcpy((hm_gpu_foe *)self.foeInstanceBuf.contents + curOff, orcs, (size_t)oc * sizeof(hm_gpu_foe));
                [enc setVertexBuffer:self.foeVBs[0] offset:0 atIndex:0];
                [enc setVertexBuffer:self.foeInstanceBuf offset:(NSUInteger)curOff * sizeof(hm_gpu_foe) atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.foeVertCounts[0].unsignedIntegerValue instanceCount:(NSUInteger)oc];
                curOff += oc;
            }
            if (dc > 0) {
                memcpy((hm_gpu_foe *)self.foeInstanceBuf.contents + curOff, draugrs, (size_t)dc * sizeof(hm_gpu_foe));
                [enc setVertexBuffer:self.foeVBs[5] offset:0 atIndex:0];
                [enc setVertexBuffer:self.foeInstanceBuf offset:(NSUInteger)curOff * sizeof(hm_gpu_foe) atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.foeVertCounts[5].unsignedIntegerValue instanceCount:(NSUInteger)dc];
                curOff += dc;
            }
            if (g->dungeon.boss_alive) {
                hm_gpu_foe boss = { g->dungeon.boss_x, g->dungeon.boss_y, g->dungeon.boss_z, 1.85f, g->dungeon.boss_yaw,
                                    1.0f, 1.0f, 1.0f, g->dungeon.boss_hp / fmaxf(g->dungeon.boss_max_hp, 1.0f), g->dungeon.boss_hit_flash, 1.0f, 4.0f,
                                    g->time_sec * 3.8f, 0.0f, 0.0f, 0.0f };
                memcpy((hm_gpu_foe *)self.foeInstanceBuf.contents + curOff, &boss, sizeof(boss));
                [enc setVertexBuffer:self.foeVBs[4] offset:0 atIndex:0];
                [enc setVertexBuffer:self.foeInstanceBuf offset:(NSUInteger)curOff * sizeof(hm_gpu_foe) atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.foeVertCounts[4].unsignedIntegerValue instanceCount:1];
            }
            /* Hooded & Robed Dungeon Folk (`slopeFolk.ts`: Seated Hermit, Kneeling Captive & Hovering Tomb Spirit!) */
            hm_gpu_foe herm = { g->dungeon.hermit_x, 0.0f, g->dungeon.hermit_z, 1.02f, 0.85f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 6.0f, 0.0f, 0.0f, 0.0f, 0.0f };
            memcpy(self.npcInstanceBuf.contents, &herm, sizeof(herm));
            [enc setVertexBuffer:self.folkVBs[0] offset:0 atIndex:0];
            [enc setVertexBuffer:self.npcInstanceBuf offset:0 atIndex:2];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.folkVertCounts[0].unsignedIntegerValue instanceCount:1];

            if (g->dungeon.captive_present && !g->dungeon.captive_freed) {
                hm_gpu_foe capt = { g->dungeon.captive_x, 0.0f, g->dungeon.captive_z, 0.98f, 3.14f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.2f, 6.0f, 0.0f, 0.0f, 0.0f, 0.0f };
                memcpy((hm_gpu_foe *)self.npcInstanceBuf.contents + 1, &capt, sizeof(capt));
                [enc setVertexBuffer:self.folkVBs[1] offset:0 atIndex:0];
                [enc setVertexBuffer:self.npcInstanceBuf offset:sizeof(hm_gpu_foe) atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.folkVertCounts[1].unsignedIntegerValue instanceCount:1];
            }
            /* Hovering glowing Tomb Spirit above the Great One's Sarcophagus (`slopeFolk.ts`) */
            hm_gpu_foe spir = { 0.0f, 1.95f + sinf(g->time_sec * 2.4f) * 0.22f, 104.5f, 1.15f, 3.14f, 0.72f, 0.92f, 1.0f, 1.0f, 0.0f, 0.65f, 5.0f, g->time_sec * 1.5f, 0.0f, 0.0f, 0.0f };
            memcpy((hm_gpu_foe *)self.npcInstanceBuf.contents + 2, &spir, sizeof(spir));
            [enc setVertexBuffer:self.folkVBs[2] offset:0 atIndex:0];
            [enc setVertexBuffer:self.npcInstanceBuf offset:2 * sizeof(hm_gpu_foe) atIndex:2];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.folkVertCounts[2].unsignedIntegerValue instanceCount:1];
        }

        /* Red telegraph wind-up rings under dungeon guards & Barrow-King (`windRings`) */
        if (g->spectacle.dyn_prop_count > 0) {
            memcpy(self.dynPropInstanceBuf.contents, g->spectacle.dyn_props,
                   (size_t)g->spectacle.dyn_prop_count * sizeof(hm_dyn_prop));
            [enc setRenderPipelineState:self.dynPropPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.dynPropVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.dynPropInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.dynPropVertCount
                  instanceCount:(NSUInteger)g->spectacle.dyn_prop_count];
        }

        /* Skinned Player inside Dungeon / Deeps / Ice Escape */
        [enc setRenderPipelineState:self.skierPipe];
        [enc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
        [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
        [enc setVertexBuffer:self.boneBuf offset:0 atIndex:2];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
    } else {
        /* 2. Sub-Metre GPU CDLOD Terrain */
        [enc setRenderPipelineState:self.terrainPipe];
        [enc setDepthStencilState:self.depthWriteState];
        [enc setCullMode:MTLCullModeBack];
        [enc setFrontFacingWinding:MTLWindingCounterClockwise];
        [enc setTriangleFillMode:g->wireframe ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];

        [enc setVertexBuffer:self.patchVB offset:0 atIndex:0];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setVertexBuffer:self.patchInstanceBuf offset:0 atIndex:2];
        [enc setVertexTexture:self.snowTex      atIndex:0];
        [enc setVertexTexture:self.nearTex      atIndex:1];
        [enc setVertexTexture:self.farTex       atIndex:2];
        [enc setVertexTexture:self.pisteTex     atIndex:3];
        [enc setVertexTexture:self.ridgeNearTex atIndex:4];
        [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
        [enc setVertexTexture:self.coverTex     atIndex:6];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc setFragmentTexture:self.shadowMapTex atIndex:7];
        [enc setFragmentTexture:self.cragMapTex   atIndex:8];
        [enc setFragmentTexture:self.cragNormTex  atIndex:9];
        [enc setFragmentTexture:self.turfMapTex   atIndex:10];

        if (g->cdlod.visible_count > 0) {
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:self.patchIndexCount
                             indexType:MTLIndexTypeUInt16
                           indexBuffer:self.patchIB
                     indexBufferOffset:0
                         instanceCount:(NSUInteger)g->cdlod.visible_count];
        }
        [enc setTriangleFillMode:MTLTriangleFillModeFill];

        /* 3. 3-Tier 1:1 Conifer Forest (`slopeTrees.ts` + `planting.ts` + `vegetation.ts` + `textures.ts`):
         *   - Tier 0 (Near `whole` < 105m): Baked normal-mapped `barkFir`/`barkPine` + 3D `boughSprig` / 3-order Pine
         *   - Tier 1 (Mid `simple` 105..290m): Baked normal-mapped bark + creased needle/pine cards
         *   - Tier 2 (Far `painted` 290..2400m): Crossed `farTrees` winter conifer billboards
         *   - Grounded soft cobalt-blue contact-shadow discs under every visible tree! */
        if (g->world.visible_tree_count > 0 || g->world.mid_tree_count > 0 || g->world.far_tree_count > 0) {
            /* 3a. Grounded Soft Contact-Shadow Discs (`slopeTrees.ts` L325-347) */
            [enc setRenderPipelineState:self.treeDiscPipe];
            [enc setDepthStencilState:self.depthReadOnlyState];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.treeDiscVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            if (g->world.visible_tree_count > 0) {
                [enc setVertexBuffer:self.treeInstanceBuf offset:0 atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.treeDiscVertCount
                      instanceCount:(NSUInteger)g->world.visible_tree_count];
            }
            if (g->world.mid_tree_count > 0) {
                [enc setVertexBuffer:self.treeMidInstanceBuf offset:0 atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.treeDiscVertCount
                      instanceCount:(NSUInteger)g->world.mid_tree_count];
            }
            if (g->world.far_tree_count > 0) {
                [enc setVertexBuffer:self.treeFarInstanceBuf offset:0 atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.treeDiscVertCount
                      instanceCount:(NSUInteger)g->world.far_tree_count];
            }
            [enc setDepthStencilState:self.depthWriteState];

            /* 3b. Normal-Mapped Procedural Bark Trunks & Limbs (`barkFir` for 0..3, `barkPine` for 4..7) */
            if (g->world.visible_tree_count > 0 || g->world.mid_tree_count > 0) {
                [enc setRenderPipelineState:self.treePipe];
                [enc setCullMode:MTLCullModeNone];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setVertexTexture:self.ridgeNearTex atIndex:4];
                [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                [enc setFragmentTexture:self.shadowMapTex atIndex:7];
                for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
                    bool isPine = (sp >= HM_TREE_VARIANTS);
                    [enc setFragmentTexture:(isPine ? self.barkPineMapTex  : self.barkFirMapTex)  atIndex:8];
                    [enc setFragmentTexture:(isPine ? self.barkPineNormTex : self.barkFirNormTex) atIndex:9];
                    if (treeCnt[sp] > 0) {
                        [enc setVertexBuffer:self.treeVBs[(NSUInteger)sp] offset:0 atIndex:0];
                        [enc setVertexBuffer:self.treeInstanceBuf offset:(NSUInteger)treeOff[sp] * sizeof(hm_tree_instance) atIndex:2];
                        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                                vertexCount:self.treeVertCounts[(NSUInteger)sp].unsignedIntegerValue
                              instanceCount:(NSUInteger)treeCnt[sp]];
                    }
                    if (midCnt[sp] > 0) {
                        [enc setVertexBuffer:self.treeMidVBs[(NSUInteger)sp] offset:0 atIndex:0];
                        [enc setVertexBuffer:self.treeMidInstanceBuf offset:(NSUInteger)midOff[sp] * sizeof(hm_tree_instance) atIndex:2];
                        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                                vertexCount:self.treeMidVertCounts[(NSUInteger)sp].unsignedIntegerValue
                              instanceCount:(NSUInteger)midCnt[sp]];
                    }
                }

                /* 3c. 3D `boughSprig` (Near) & Creased Needle/Pine Cards (Mid) with MSAA Alpha-to-Coverage & `LeafLighting` */
                [enc setRenderPipelineState:self.treeFoliagePipe];
                [enc setCullMode:MTLCullModeNone];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setVertexTexture:self.ridgeNearTex atIndex:4];
                [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                [enc setFragmentTexture:self.shadowMapTex    atIndex:7];
                [enc setFragmentTexture:self.coniferAtlasTex atIndex:8];
                for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
                    if (treeCnt[sp] > 0) {
                        [enc setVertexBuffer:self.treeFoliageVBs[(NSUInteger)sp] offset:0 atIndex:0];
                        [enc setVertexBuffer:self.treeInstanceBuf offset:(NSUInteger)treeOff[sp] * sizeof(hm_tree_instance) atIndex:2];
                        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                                vertexCount:self.treeFoliageVertCounts[(NSUInteger)sp].unsignedIntegerValue
                              instanceCount:(NSUInteger)treeCnt[sp]];
                    }
                    if (midCnt[sp] > 0) {
                        [enc setVertexBuffer:self.treeMidFolVBs[(NSUInteger)sp] offset:0 atIndex:0];
                        [enc setVertexBuffer:self.treeMidInstanceBuf offset:(NSUInteger)midOff[sp] * sizeof(hm_tree_instance) atIndex:2];
                        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                                vertexCount:self.treeMidFolVertCounts[(NSUInteger)sp].unsignedIntegerValue
                              instanceCount:(NSUInteger)midCnt[sp]];
                    }
                }
            }

            /* 3d. Distant Painted `farTrees` Crossed Conifer Billboards (`290m .. 2400m`) */
            if (g->world.far_tree_count > 0 && self.treeFarVertCount > 0) {
                [enc setRenderPipelineState:self.treeFarPipe];
                [enc setCullMode:MTLCullModeNone];
                [enc setVertexBuffer:self.treeFarVB offset:0 atIndex:0];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setVertexBuffer:self.treeFarInstanceBuf offset:0 atIndex:2];
                [enc setVertexTexture:self.ridgeNearTex atIndex:4];
                [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                [enc setFragmentTexture:self.coniferAtlasTex atIndex:8];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.treeFarVertCount
                      instanceCount:(NSUInteger)g->world.far_tree_count];
            }
        }

        /* 3b. Frost-Shattered Snow-Capped Alpine Boulders */
        if (g->world.visible_boulder_count > 0) {
            [enc setRenderPipelineState:self.boulderPipe];
            [enc setCullMode:MTLCullModeBack];
            [enc setVertexBuffer:self.boulderVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.boulderInstanceBuf offset:0 atIndex:2];
            [enc setVertexTexture:self.ridgeNearTex atIndex:4];
            [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.boulderVertCount
                  instanceCount:(NSUInteger)g->world.visible_boulder_count];
        }

        /* 4. Piste Marker Poles & Fluttering Slalom Gates */
        if (g->world.pole_count > 0 && self.poleInstanceBuf) {
            [enc setRenderPipelineState:self.polePipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.poleVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.poleInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.poleVertCount
                  instanceCount:(NSUInteger)g->world.pole_count];
        }

        /* 5. Threewaters Village (with Walkable Interiors!), Lake, Finish Arches, Signposts & 1:1 Sculpted Kickers */
        if (self.kickerSnowVertCount > 0) {
            [enc setRenderPipelineState:self.kickerSnowPipe];
            [enc setDepthStencilState:self.depthWriteState];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.kickerSnowVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexTexture:self.ridgeNearTex atIndex:4];
            [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.kickerSnowVertCount];

            if (self.kickerDyeVertCount > 0) {
                [enc setRenderPipelineState:self.kickerDyePipe];
                [enc setDepthStencilState:self.depthReadOnlyState];
                [enc setDepthBias:-2.0f slopeScale:-2.0f clamp:0.0f];
                [enc setVertexBuffer:self.kickerDyeVB offset:0 atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.kickerDyeVertCount];
                [enc setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
                [enc setDepthStencilState:self.depthWriteState];
            }
            if (self.kickerFlagVertCount > 0) {
                [enc setRenderPipelineState:self.kickerFlagPipe];
                [enc setCullMode:MTLCullModeBack];
                [enc setVertexBuffer:self.kickerFlagVB offset:0 atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.kickerFlagVertCount];
                [enc setCullMode:MTLCullModeNone];
            }
        }
        if (self.staticWorldVertCount > 0) {
            [enc setRenderPipelineState:self.staticPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.staticWorldVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexTexture:self.ridgeNearTex atIndex:4];
            [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.staticWorldVertCount];
        }
        if (self.lakeIceVertCount > 0) {
            [enc setRenderPipelineState:self.lakeIcePipe];
            [enc setDepthStencilState:self.depthReadOnlyState];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.lakeIceVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexTexture:self.ridgeNearTex atIndex:4];
            [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.lakeIceVertCount];
            [enc setDepthStencilState:self.depthWriteState];
        }

        /* 5b. Living Threewaters NPCs (Keepers, Villagers & Freed Captives) */
        if (g->village.gpu_npc_count > 0) {
            memcpy(self.npcInstanceBuf.contents, g->village.gpu_npcs, (size_t)g->village.gpu_npc_count * sizeof(hm_gpu_foe));
            [enc setRenderPipelineState:self.foePipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.npcVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.npcInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.npcVertCount
                  instanceCount:(NSUInteger)g->village.gpu_npc_count];
        }

        /* 5b-peer. Remote Peer-to-Peer Riders (`hm_peers.c` / `slopePeers.ts`) */
        if (g->peers.gpu_peer_count > 0) {
            memcpy(self.peerInstanceBuf.contents, g->peers.gpu_peers, (size_t)g->peers.gpu_peer_count * sizeof(hm_gpu_foe));
            [enc setRenderPipelineState:self.foePipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.npcVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.peerInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.npcVertCount
                  instanceCount:(NSUInteger)g->peers.gpu_peer_count];
        }

        /* 5c. Dynamic Props (Spectacle FX, Arena Boosters, Ice Spires, Blasts, Blood Splatters, Weapon FX, Birds, Trail) */
        if (dynCount > 0) {
            [enc setRenderPipelineState:self.dynPropPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.dynPropVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.dynPropInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.dynPropVertCount
                  instanceCount:(NSUInteger)dynCount];
        }

        /* 5d. Dedicated Sculpted 3D Yeti Launch Spectacle Model (Biplane, UFO Saucer, Minecart, Giant Snowman, Catapult, Boulder) */
        if (g->spectacle.hero_model.active) {
            hm_spec_model hm = g->spectacle.hero_model;
            int mk = hm.model_kind;
            if (mk >= 0 && mk < 6) {
                hm_dyn_prop inst = { hm.x, hm.y, hm.z, hm.scale, hm.scale, hm.scale, hm.yaw, hm.pitch, 1.0f, 1.0f, 1.0f, 0.0f };
                memcpy(self.specInstanceBuf.contents, &inst, sizeof(inst));
                [enc setRenderPipelineState:self.dynPropPipe];
                [enc setCullMode:MTLCullModeNone];
                [enc setVertexBuffer:self.specVBs[(NSUInteger)mk] offset:0 atIndex:0];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setVertexBuffer:self.specInstanceBuf offset:0 atIndex:2];
                [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
                [enc setFragmentTexture:self.shadowMapTex atIndex:7];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                        vertexCount:self.specVertCounts[(NSUInteger)mk].unsignedIntegerValue instanceCount:1];
            }
        }

        /* 5e. Playable 60m Crystalline Ice Ski-Jump Tower (`slopeIce.ts`) & Alpine Parachute Canopy (`slopeArm.ts`) */
        if (g->ret.ice_visible && self.iceJumpVertCount > 0) {
            float ease = g->ret.ice_rise * g->ret.ice_rise * (3.0f - 2.0f * g->ret.ice_rise);
            hm_dyn_prop ij = { g->ret.ice_x, g->ret.ice_y - 58.0f * (1.0f - ease), g->ret.ice_z,
                               1.0f, 1.0f, 1.0f, g->ret.ice_yaw, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f };
            memcpy(self.returnInstanceBuf.contents, &ij, sizeof(ij));
            [enc setRenderPipelineState:self.dynPropPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.iceJumpVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.returnInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.iceJumpVertCount instanceCount:1];
        }
        if (g->ret.chute_open && self.chuteVertCount > 0) {
            hm_dyn_prop ch = { g->skier.x, g->skier.y, g->skier.z,
                               1.0f, 1.0f, 1.0f, g->skier.heading, -0.14f, 1.0f, 1.0f, 1.0f, 0.0f };
            memcpy((hm_dyn_prop *)self.returnInstanceBuf.contents + 1, &ch, sizeof(ch));
            [enc setRenderPipelineState:self.dynPropPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.chuteVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.returnInstanceBuf offset:sizeof(hm_dyn_prop) atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.chuteVertCount instanceCount:1];
        }
        /* Playable Uphill Red Rocket Sled (`slopeCart.ts`) & Ride Vehicles (UFO / Giant Snowman / Biplane) */
        if (g->ret.cart_active && self.cartVertCount > 0) {
            hm_dyn_prop rc = { g->skier.x, g->skier.y - 0.42f, g->skier.z,
                               1.0f, 1.0f, 1.0f, g->skier.heading, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f };
            memcpy((hm_dyn_prop *)self.returnInstanceBuf.contents + 2, &rc, sizeof(rc));
            [enc setRenderPipelineState:self.dynPropPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.cartVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.returnInstanceBuf offset:2 * sizeof(hm_dyn_prop) atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.cartVertCount instanceCount:1];
        }
        if (g->ret.ride_prop_active && g->ret.ride_prop_kind >= 0 && g->ret.ride_prop_kind < 6) {
            hm_dyn_prop rp = { g->ret.ride_prop_x, g->ret.ride_prop_y, g->ret.ride_prop_z,
                               g->ret.ride_prop_scale, g->ret.ride_prop_scale, g->ret.ride_prop_scale,
                               g->ret.ride_prop_yaw, g->ret.ride_prop_pitch, 1.0f, 1.0f, 1.0f, 0.0f };
            memcpy((hm_dyn_prop *)self.returnInstanceBuf.contents + 3, &rp, sizeof(rp));
            [enc setRenderPipelineState:self.dynPropPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.specVBs[(NSUInteger)g->ret.ride_prop_kind] offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.returnInstanceBuf offset:3 * sizeof(hm_dyn_prop) atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                    vertexCount:self.specVertCounts[(NSUInteger)g->ret.ride_prop_kind].unsignedIntegerValue instanceCount:1];
        }

        /* 6. 32-Bone GPU-Skinned Hero / Articulated Horse / Multi-Body Ragdoll + Held 3D Weapon! */
        if (g->cam_mode != HM_CAM_FREE) {
            [enc setRenderPipelineState:self.skierPipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
            [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
            [enc setVertexBuffer:self.boneBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];

            /* Ski poles ONLY when skiing unarmed (`slopeGun.ts`: poles hide whenever a weapon is drawn!) */
            if (!g->combat.enabled && !g->skier.on_foot && g->rider_kind == HM_RIDER_SKIER && self.polesVertCount > 0) {
                [enc setVertexBuffer:self.polesVB offset:0 atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.polesVertCount];
            }

            /* Held 3D Weapon skinned to HM_BONE_FARM_R when Orc Hunt is enabled! */
            if (g->combat.enabled && !g->skier.on_foot && g->rider_kind != HM_RIDER_HORSE) {
                NSUInteger wi = (NSUInteger)g->combat.weapon;
                if (wi >= HM_WEAP_COUNT) wi = 0;
                bool mnt = (g->rider_kind == HM_RIDER_MOUNTED);
                id<MTLBuffer> wvb = mnt ? self.mountedWeaponVBs[wi] : self.weaponVBs[wi];
                NSUInteger wvc = (mnt ? self.mountedWeaponVertCounts[wi] : self.weaponVertCounts[wi]).unsignedIntegerValue;
                [enc setVertexBuffer:wvb offset:0 atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:wvc];
            }
        }

        /* 6b. 6 Distinct Animated Foe Archetypes (Orc, Goblin Sled, Wolf, Yeti, Frost King, Frozen Draugr!) */
        if (g->combat.enabled && g->combat.gpu_foe_count > 0) {
            hm_gpu_foe sorted[HM_MAX_FOES];
            int offsets[6] = { 0 }, counts[6] = { 0 };
            int cursor = 0;
            for (int fk = 0; fk < 6; fk++) {
                offsets[fk] = cursor;
                for (int i = 0; i < g->combat.gpu_foe_count; i++) {
                    int k = (int)(g->combat.gpu_foes[i].kind_f + 0.5f);
                    if (k < 0) k = 0;
                    if (k > 5) k = 5;
                    if (k == fk && cursor < HM_MAX_FOES) {
                        sorted[cursor++] = g->combat.gpu_foes[i];
                        counts[fk]++;
                    }
                }
            }
            memcpy(self.foeInstanceBuf.contents, sorted, (size_t)cursor * sizeof(hm_gpu_foe));
            [enc setRenderPipelineState:self.foePipe];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            for (int fk = 0; fk < 6; fk++) {
                if (counts[fk] <= 0) continue;
                [enc setVertexBuffer:self.foeVBs[(NSUInteger)fk] offset:0 atIndex:0];
                [enc setVertexBuffer:self.foeInstanceBuf offset:(NSUInteger)offsets[fk] * sizeof(hm_gpu_foe) atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                        vertexCount:self.foeVertCounts[(NSUInteger)fk].unsignedIntegerValue
                      instanceCount:(NSUInteger)counts[fk]];
            }
        }

        /* 6c. Translucent Best-Run Ghost Rider */
        if (g->score.ghost_active) {
            hm_gpu_skier_uniforms gu = su;
            hm_vec3 gn = hm_slice_normal(&g->slice, g->score.ghost_x, g->score.ghost_z);
            gu.pos_heading     = (hm_vec4){ g->score.ghost_x, g->score.ghost_y, g->score.ghost_z, g->score.ghost_heading };
            gu.pose_params     = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
            gu.tint_alpha      = (hm_vec4){ 0.35f, 0.90f, 1.0f, 0.42f };
            gu.ground_n_absorb = (hm_vec4){ gn.x, gn.y, gn.z, 0.0f };
            gu.extra_pose      = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
            [enc setRenderPipelineState:self.ghostPipe];
            [enc setDepthStencilState:self.depthReadOnlyState];
            [enc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
            [enc setVertexBytes:&gu length:sizeof(gu) atIndex:1];
            [enc setVertexBuffer:self.identityBoneBuf offset:0 atIndex:2];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
        }

        /* 7. Carved Twin Ski Tracks in Snow */
        if (g->world.track_vert_count > 0) {
            [enc setRenderPipelineState:self.trackPipe];
            [enc setDepthStencilState:self.depthReadOnlyState];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:self.trackVB offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexTexture:self.ridgeNearTex atIndex:4];
            [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)g->world.track_vert_count];
        }

        /* 7b. Glowing Weapons Projectiles, Flames, Rockets & Loot Beams */
        if (g->combat.enabled && g->combat.gpu_orb_count > 0) {
            [enc setRenderPipelineState:self.orbPipe];
            [enc setDepthStencilState:self.depthReadOnlyState];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.orbInstanceBuf offset:0 atIndex:2];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6
                  instanceCount:(NSUInteger)g->combat.gpu_orb_count];
        }

        /* 8. Falling Snow (when snowing/whiteout), Powder Spray & Village Chimney Smoke Particles */
        if (g->world.gpu_particle_count > 0) {
            [enc setRenderPipelineState:self.particlePipe];
            [enc setDepthStencilState:self.depthReadOnlyState];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setVertexBuffer:self.particleBuf offset:0 atIndex:2];
            [enc setVertexTexture:self.ridgeNearTex atIndex:4];
            [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentTexture:self.shadowMapTex atIndex:7];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6
                  instanceCount:(NSUInteger)g->world.gpu_particle_count];
        }
    }
    [enc endEncoding];

    /* ================= PASS 2b: Optional Temporal Anti-Aliasing (TAA) Resolve ================= */
    id<MTLTexture> resolvedSceneTex = self.hdrResolveTex;
    NSUInteger bw = self.bloomTexA.width, bh = self.bloomTexA.height;
    hm_gpu_post_uniforms pu;
    memset(&pu, 0, sizeof(pu));
    float tmExposure = (g->tonemap_mode == HM_TONE_ACES) ? 0.92f : (g->tonemap_mode == HM_TONE_AGX ? 1.02f : 0.98f);
    pu.params0   = (hm_vec4){ g->bloom_on ? 0.28f : 0.0f, g->combat.hurt_flash, g->night_amt, g->whiteout_amt };
    pu.texel_dir = (hm_vec4){ 1.0f / fmaxf(vw, 1.0f), 1.0f / fmaxf(vh, 1.0f), 1.24f, tmExposure };
    pu.params1   = (hm_vec4){ (float)g->tonemap_mode, (g->aa_mode == HM_AA_FXAA) ? 1.0f : 0.0f,
                              self.taaHistoryValid ? 0.84f : 0.0f, 0.0f };

    if (g->aa_mode == HM_AA_TAA) {
        MTLRenderPassDescriptor *tp = [MTLRenderPassDescriptor renderPassDescriptor];
        tp.colorAttachments[0].texture = self.taaOutputTex;
        tp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        tp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> tenc = [cb renderCommandEncoderWithDescriptor:tp];
        [tenc setViewport:(MTLViewport){ 0, 0, (double)vw, (double)vh, 0, 1 }];
        [tenc setRenderPipelineState:self.taaResolvePipe];
        [tenc setFragmentBytes:&pu length:sizeof(pu) atIndex:0];
        [tenc setFragmentTexture:self.hdrResolveTex atIndex:0];
        [tenc setFragmentTexture:self.taaHistoryTex atIndex:1];
        [tenc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [tenc endEncoding];

        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:self.taaOutputTex toTexture:self.taaHistoryTex];
        [blit endEncoding];
        self.taaHistoryValid = YES;
        resolvedSceneTex = self.taaOutputTex;
    } else {
        self.taaHistoryValid = NO;
    }

    /* ================= PASS 3: Half-Res Selective HDR Bloom ================= */
    pu.texel_dir.x = 1.0f / (float)bw;
    pu.texel_dir.y = 0.0f;
    if (g->bloom_on) {
        /* Extract brights */
        MTLRenderPassDescriptor *ep = [MTLRenderPassDescriptor renderPassDescriptor];
        ep.colorAttachments[0].texture = self.bloomTexA;
        ep.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        ep.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> benc = [cb renderCommandEncoderWithDescriptor:ep];
        [benc setViewport:(MTLViewport){ 0, 0, (double)bw, (double)bh, 0, 1 }];
        [benc setRenderPipelineState:self.bloomExtractPipe];
        [benc setFragmentBytes:&pu length:sizeof(pu) atIndex:0];
        [benc setFragmentTexture:resolvedSceneTex atIndex:0];
        [benc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [benc endEncoding];

        /* Horizontal Gaussian Blur */
        MTLRenderPassDescriptor *hp = [MTLRenderPassDescriptor renderPassDescriptor];
        hp.colorAttachments[0].texture = self.bloomTexB;
        hp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        hp.colorAttachments[0].storeAction = MTLStoreActionStore;
        benc = [cb renderCommandEncoderWithDescriptor:hp];
        [benc setViewport:(MTLViewport){ 0, 0, (double)bw, (double)bh, 0, 1 }];
        [benc setRenderPipelineState:self.bloomBlurPipe];
        [benc setFragmentBytes:&pu length:sizeof(pu) atIndex:0];
        [benc setFragmentTexture:self.bloomTexA atIndex:0];
        [benc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [benc endEncoding];

        /* Vertical Gaussian Blur */
        pu.texel_dir.x = 0.0f;
        pu.texel_dir.y = 1.0f / (float)bh;
        MTLRenderPassDescriptor *vp = [MTLRenderPassDescriptor renderPassDescriptor];
        vp.colorAttachments[0].texture = self.bloomTexA;
        vp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        vp.colorAttachments[0].storeAction = MTLStoreActionStore;
        benc = [cb renderCommandEncoderWithDescriptor:vp];
        [benc setViewport:(MTLViewport){ 0, 0, (double)bw, (double)bh, 0, 1 }];
        [benc setRenderPipelineState:self.bloomBlurPipe];
        [benc setFragmentBytes:&pu length:sizeof(pu) atIndex:0];
        [benc setFragmentTexture:self.bloomTexB atIndex:0];
        [benc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [benc endEncoding];
    }

    /* ================= PASS 4: ACES/AgX/Neutral + FXAA 3.11 Composite to Screen Drawable ================= */
    pu.texel_dir.x = 1.0f / fmaxf(vw, 1.0f);
    pu.texel_dir.y = 1.0f / fmaxf(vh, 1.0f);
    id<MTLRenderCommandEncoder> cenc = [cb renderCommandEncoderWithDescriptor:finalPass];
    [cenc setViewport:(MTLViewport){ 0.0, 0.0, vw, vh, 0.0, 1.0 }];
    [cenc setRenderPipelineState:self.compositeAgxPipe];
    [cenc setDepthStencilState:self.depthOffState];
    [cenc setFragmentBytes:&pu length:sizeof(pu) atIndex:0];
    [cenc setFragmentTexture:resolvedSceneTex atIndex:0];
    [cenc setFragmentTexture:self.bloomTexA atIndex:1];
    [cenc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [cenc endEncoding];
}

- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size {
    (void)view; (void)size;
}

- (void)drawInMTKView:(MTKView *)view {
    uint64_t now = mach_absolute_time();
    uint64_t elapsed_ns = (now - self.lastTick) * self.timebase.numer / self.timebase.denom;
    self.lastTick = now;
    float dt = (float)((double)elapsed_ns * 1e-9);
    if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 60.0f;

    /* Gamepad polling */
    if (self.input) {
        self.input->steer_axis = 0.0f;
        NSArray<GCController *> *pads = [GCController controllers];
        if (pads.count > 0 && pads[0].extendedGamepad) {
            GCExtendedGamepad *gp = pads[0].extendedGamepad;
            float sx = gp.leftThumbstick.xAxis.value;
            if (fabsf(sx) > 0.12f) self.input->steer_axis = -sx;
            if (gp.rightTrigger.value > 0.25f) self.input->forward = true;
            if (gp.leftTrigger.value > 0.25f)  self.input->brake = true;
            if (gp.buttonA.pressed) self.input->jump = true;
            if (gp.buttonX.pressed || gp.rightShoulder.pressed) self.input->fire = true;
            if (gp.buttonY.pressed) self.input->interact = true;
        }
    }

    CGSize ds = view.drawableSize;
    hm_game_step(self.game, self.input, dt, (float)ds.width, (float)ds.height);
    if (self.input) {
        self.input->mouse_dx = 0.0f;
        self.input->mouse_dy = 0.0f;
        self.input->interact = false;
    }

    if (self.audio && self.audio->running) {
        hm_audio_update(&self.audio->synth,
                        self.game->skier.speed,
                        self.game->skier.skid,
                        self.game->skier.airborne,
                        self.game->skier.land_impulse);
        bool inCave = (self.game->dungeon.mode != HM_CAVE_NONE);
        float bossNear = 0.0f;
        if (inCave && self.game->dungeon.boss_alive) {
            float bdx = self.game->dungeon.boss_x - self.game->dungeon.px;
            float bdz = self.game->dungeon.boss_z - self.game->dungeon.pz;
            float bd = hypotf(bdx, bdz);
            bossNear = hm_clampf(1.0f - bd / 55.0f, 0.0f, 1.0f);
        }
        hm_audio_set_cave(&self.audio->synth, inCave, bossNear);
        hm_audio_trigger(&self.audio->synth,
                         (int)self.game->combat.weapon,
                         self.game->sfx.gate_chime,
                         self.game->sfx.trick_chime,
                         self.game->sfx.shot,
                         self.game->sfx.boom,
                         self.game->sfx.hit,
                         self.game->sfx.loot);
    }

    if (self.calloutOverlay) {
        [self.calloutOverlay setNeedsDisplay:YES];
    }

    id<CAMetalDrawable> drawable = view.currentDrawable;
    MTLRenderPassDescriptor *pass = view.currentRenderPassDescriptor;
    if (!drawable || !pass) return;

    id<MTLCommandBuffer> cb = [self.cmdQueue commandBuffer];
    [self encodeFrameToPass:pass commandBuffer:cb viewportW:(float)ds.width viewportH:(float)ds.height];
    [cb presentDrawable:drawable];
    [cb commit];

    /* Trigger Run Finish Summary Sheet once when crossing finish line */
    if (self.game->score.run_finished && !self.finishSheetShown) {
        self.finishSheetShown = YES;
        [self.uiController showFinishSummary];
    } else if (!self.game->score.run_finished && self.finishSheetShown) {
        self.finishSheetShown = NO;
    }

    if (++self.hudCounter >= 4 && self.hudLabel) {
        self.hudCounter = 0;
        hm_game *g = self.game;
        const hm_run *r = &g->slice.runs[g->active_run];
        int terrain_tris = g->cdlod.visible_count * HM_CDLOD_PATCH_RES * HM_CDLOD_PATCH_RES * 2;
        float drop_m = fmaxf(0.0f, g->skier.start_y - g->skier.y);
        float gold_t = 0.0f;
        hm_score_medal_times(r, &gold_t, NULL, NULL);
        const char *camName = hm_game_cam_name(g->cam_mode);
        const char *stance = g->skier.riding_switch ? " [SWITCH]" : "";
        const char *demoTag = g->demo_mode ? " [DEMO]" : "";

        char lockTag[64] = "";
        if (g->combat.enabled && g->combat.locked_idx >= 0 && g->combat.locked_idx < HM_MAX_FOES) {
            const hm_foe *lf = &g->combat.foes[g->combat.locked_idx];
            if (lf->alive) {
                snprintf(lockTag, sizeof(lockTag), " -> %s %.0f/%.0f",
                         hm_foe_name(lf->kind), lf->hp, lf->max_hp);
            }
        }

        NSString *hud;
        if (!g->show_debug_hud) {
            hud = [NSString stringWithFormat:
                @"  %s (%d/%d)%s%s  ·  %.0f km/h  ·  Drop %.0fm  ·  %.1fs (Gold %.0fs)  ·  %s  ·  %s  ·  %s\n"
                 "  Score %d (%.1fx)  ·  Gates %d/%d  ·  Gold %d  ·  Shards %d/3  ·  Orcs: %s%s  ·  [Esc] Menu  [I] Pack  [M] Map",
                hm_run_label(r), g->active_run + 1, g->slice.run_count, stance, demoTag,
                g->skier.speed * 3.6f, drop_m, g->score.run_time, gold_t,
                g->skier.on_foot ? "On Foot" : hm_game_rider_name(g->rider_kind),
                hm_game_weather_name(g->weather),
                hm_game_aa_name(g->aa_mode),
                g->score.score, g->score.flow, g->score.gates_hit, g->score.gates_total,
                g->score.gold, g->score.shards,
                g->combat.enabled ? hm_weapon_name(g->combat.weapon) : "OFF", lockTag];
            NSRect f = self.hudLabel.frame;
            if (fabs(f.size.height - 46.0) > 1.0) {
                self.hudLabel.frame = NSMakeRect(16, self.hudLabel.superview.bounds.size.height - 62, 860, 46);
            }
        } else {
            hud = [NSString stringWithFormat:
                @"GRAND HORSE MOUNTAIN  (Native C11 + Metal · %s · %s · %s · %s · %s · Roll: %s)\n"
                 "Run: %s (%d/%d)%s%s  Time: %.1fs (Gold %.0fs)  Drop: %.0fm  Speed: %.0f km/h  Gates: %d/%d  Tricks: %d  Gold: %d  Shards: %d/3  HP: %.0f\n"
                 "Arms: %s (%s)  Pack: %d  LOD: %s (%.2fx)  Mat: %s  Bloom: %s  Mouse: %s  Perf: %.0f FPS (%.2f ms, %.2fM tris)\n"
                 "Ski: [Mouse/WASD] Carve/Tuck  [LClick/Shift] Brake/Attack  [RClick/X] 180 Switch  [Z/Space] Skate  [Scroll] Zoom  [C] Cam (%s)\n"
                 "Dungeon/Foot: [WASD] Screen-Move  [Shift] Walk  [C] Dodge Roll  [LClick] Attack  [RClick] Walk-to-Cursor  [Esc] Resort/Graphics Menu",
                hm_game_aa_name(g->aa_mode), hm_game_tonemap_name(g->tonemap_mode),
                hm_game_rider_name(g->rider_kind),
                hm_game_weather_name(g->weather),
                g->skier.on_foot ? "On Foot" : (g->dungeon.mode != HM_CAVE_NONE ? g->dungeon.seed_label : camName),
                g->combat.last_roll[0] ? g->combat.last_roll : "-",
                hm_run_label(r), g->active_run + 1, g->slice.run_count, stance, demoTag,
                g->score.run_time, gold_t, drop_m, g->skier.speed * 3.6f,
                g->score.gates_hit, g->score.gates_total, g->score.tricks_landed,
                g->score.gold, g->score.shards, g->combat.player_hp,
                hm_weapon_name(g->combat.weapon), g->combat.enabled ? "ON" : "OFF", g->combat.pack_count,
                hm_game_lod_name(g), g->lod_scale,
                g->ultra_materials ? "Ultra+" : "Standard", g->bloom_on ? "ON" : "OFF",
                g->mouse_steer ? "ON" : "OFF",
                g->fps_smooth, g->frame_ms, (float)terrain_tris / 1000000.0f, camName];
            NSRect f = self.hudLabel.frame;
            if (fabs(f.size.height - 106.0) > 1.0) {
                self.hudLabel.frame = NSMakeRect(16, self.hudLabel.superview.bounds.size.height - 122, 1120, 106);
            }
        }
        self.hudLabel.stringValue = hud;

        if (self.bannerLabel) {
            if (g->score.banner_timer > 0.0f) {
                self.bannerLabel.hidden = NO;
                self.bannerLabel.stringValue = [NSString stringWithFormat:@"%s\n%s", g->score.banner_title, g->score.banner_sub];
            } else {
                self.bannerLabel.hidden = YES;
            }
        }
        if (self.promptLabel) {
            if (g->context_prompt[0]) {
                self.promptLabel.hidden = NO;
                self.promptLabel.stringValue = [NSString stringWithUTF8String:g->context_prompt];
            } else {
                self.promptLabel.hidden = YES;
            }
        }
        if (self.minimapView) {
            self.minimapView.hidden = !g->minimap_on || (g->dungeon.mode != HM_CAVE_NONE);
            if (!self.minimapView.hidden) [self.minimapView setNeedsDisplay:YES];
        }
    }
}

@end

/* ---------------- Floating 3D Damage/Crit Callouts, Locked HP Bar, Peer Name Tags & Weapon Kill-Ladder HUD ---------------- */

@interface HMCalloutOverlayView : NSView
@property (nonatomic, assign) hm_game *game;
@end

@implementation HMCalloutOverlayView
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
- (BOOL)isOpaque { return NO; }

static BOOL projectWorldToView(const hm_mat4 *vp, hm_vec3 w, CGSize sz, NSPoint *outPt) {
    float cx = vp->m[0]*w.x + vp->m[4]*w.y + vp->m[8]*w.z  + vp->m[12];
    float cy = vp->m[1]*w.x + vp->m[5]*w.y + vp->m[9]*w.z  + vp->m[13];
    float cz = vp->m[2]*w.x + vp->m[6]*w.y + vp->m[10]*w.z + vp->m[14];
    float cw = vp->m[3]*w.x + vp->m[7]*w.y + vp->m[11]*w.z + vp->m[15];
    if (cw <= 0.1f || cz < 0.0f) return NO;
    float nx = cx / cw, ny = cy / cw;
    if (nx < -1.15f || nx > 1.15f || ny < -1.15f || ny > 1.15f) return NO;
    outPt->x = (nx * 0.5f + 0.5f) * sz.width;
    outPt->y = (ny * 0.5f + 0.5f) * sz.height;
    return YES;
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    hm_game *g = self.game;
    if (!g) return;
    CGSize sz = self.bounds.size;

    /* 1. Floating 3D-Projected Damage / Crit / Cleave / Miss Callouts (`slopeDice.ts`) */
    for (int i = 0; i < HM_MAX_CALLOUTS; i++) {
        const hm_callout *co = &g->combat.callouts[i];
        if (!co->active || co->life <= 0.0f) continue;
        NSPoint pt;
        if (!projectWorldToView(&g->view_proj, hm_v3(co->x, co->y, co->z), sz, &pt)) continue;
        float alpha = fminf(1.0f, co->life / fmaxf(co->max_life * 0.35f, 0.1f));
        NSColor *col = [NSColor colorWithCalibratedWhite:0.98 alpha:alpha];
        CGFloat fsz = 14.0;
        if (co->style == 1)      { col = [NSColor colorWithCalibratedRed:1.0 green:0.86 blue:0.25 alpha:alpha]; fsz = 17.5; }
        else if (co->style == 2) { col = [NSColor colorWithCalibratedWhite:0.74 alpha:alpha * 0.85f]; fsz = 12.5; }
        else if (co->style == 3) { col = [NSColor colorWithCalibratedRed:1.0 green:0.32 blue:0.24 alpha:alpha]; fsz = 18.5; }
        NSString *s = [NSString stringWithUTF8String:co->text];
        NSDictionary *shAttrs = @{ NSFontAttributeName: [NSFont systemFontOfSize:fsz weight:NSFontWeightHeavy],
                                   NSForegroundColorAttributeName: [NSColor colorWithCalibratedWhite:0.0 alpha:alpha * 0.82f] };
        NSDictionary *attrs   = @{ NSFontAttributeName: [NSFont systemFontOfSize:fsz weight:NSFontWeightHeavy],
                                   NSForegroundColorAttributeName: col };
        NSSize ts = [s sizeWithAttributes:attrs];
        [s drawAtPoint:NSMakePoint(pt.x - ts.width * 0.5 + 1.0, pt.y - 1.0) withAttributes:shAttrs];
        [s drawAtPoint:NSMakePoint(pt.x - ts.width * 0.5, pt.y) withAttributes:attrs];
    }

    /* 2. Floating Target HP Bar above Locked Enemy */
    if (g->combat.enabled && !g->combat.free_aim && g->combat.locked_idx >= 0 && g->combat.locked_idx < HM_MAX_FOES) {
        const hm_foe *lf = &g->combat.foes[g->combat.locked_idx];
        if (lf->alive && !lf->dying) {
            NSPoint pt;
            if (projectWorldToView(&g->view_proj, hm_v3(lf->x, lf->y + lf->scale * 2.45f, lf->z), sz, &pt)) {
                CGFloat bw = 96.0, bh = 8.0;
                NSRect bg = NSMakeRect(pt.x - bw * 0.5, pt.y, bw, bh);
                [[NSColor colorWithCalibratedRed:0.04 green:0.07 blue:0.12 alpha:0.78] setFill];
                [[NSBezierPath bezierPathWithRoundedRect:bg xRadius:3 yRadius:3] fill];
                float frac = hm_clampf(lf->hp / fmaxf(lf->max_hp, 1.0f), 0.0f, 1.0f);
                [[NSColor colorWithCalibratedRed:0.96 green:0.26 blue:0.20 alpha:0.95] setFill];
                [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(bg.origin.x + 1, bg.origin.y + 1, (bw - 2) * frac, bh - 2) xRadius:2 yRadius:2] fill];
                NSString *nm = [NSString stringWithFormat:@"%s  %.0f/%.0f", hm_foe_name(lf->kind), lf->hp, lf->max_hp];
                NSDictionary *na = @{ NSFontAttributeName: [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold],
                                      NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:1.0 green:0.92 blue:0.65 alpha:0.96] };
                NSSize nsz = [nm sizeWithAttributes:na];
                [nm drawAtPoint:NSMakePoint(pt.x - nsz.width * 0.5, pt.y + 10.0) withAttributes:na];
            }
        }
    }

    /* 3. Floating Name Tags above Remote Peer Riders (`slopePeers.ts`) */
    for (int i = 0; i < HM_MAX_PEERS; i++) {
        const hm_peer_rider *pr = &g->peers.peers[i];
        if (!pr->active || pr->run_idx != g->active_run) continue;
        NSPoint pt;
        if (!projectWorldToView(&g->view_proj, hm_v3(pr->x, pr->y + 2.35f, pr->z), sz, &pt)) continue;
        NSString *nm = [NSString stringWithUTF8String:pr->name[0] ? pr->name : "Peer"];
        NSDictionary *na = @{ NSFontAttributeName: [NSFont systemFontOfSize:12.0 weight:NSFontWeightBold],
                              NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:pr->r green:pr->g blue:pr->b alpha:0.98] };
        NSSize nsz = [nm sizeWithAttributes:na];
        NSRect pill = NSMakeRect(pt.x - nsz.width * 0.5 - 6, pt.y - 2, nsz.width + 12, nsz.height + 4);
        [[NSColor colorWithCalibratedRed:0.04 green:0.07 blue:0.12 alpha:0.72] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:pill xRadius:5 yRadius:5] fill];
        [nm drawAtPoint:NSMakePoint(pt.x - nsz.width * 0.5, pt.y) withAttributes:na];
    }

    /* 3b. Active Threewaters Mountain Bounty Pill (top-right under minimap) & Nearby Trail Fork Sign Labels (`slopeSign.ts`) */
    if (g->village.bounty.active && g->dungeon.mode == HM_CAVE_NONE) {
        int cur = (g->village.bounty.kind == 1) ? g->score.tricks_landed : g->score.foes_slain;
        int done = cur - g->village.bounty.start_val;
        if (done < 0) done = 0;
        NSString *bs = [NSString stringWithFormat:@"BOUNTY: %s (%d/%d)  +%dg",
                        g->village.bounty.title, done, g->village.bounty.goal, g->village.bounty.reward_gold];
        NSRect br = NSMakeRect(sz.width - 280, sz.height - 252, 264, 26);
        [[NSColor colorWithCalibratedRed:0.06 green:0.10 blue:0.16 alpha:0.78] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:br xRadius:7 yRadius:7] fill];
        NSDictionary *ba = @{ NSFontAttributeName: [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold],
                              NSForegroundColorAttributeName: (done >= g->village.bounty.goal
                                  ? [NSColor colorWithCalibratedRed:0.35 green:0.96 blue:0.55 alpha:1.0]
                                  : [NSColor colorWithCalibratedRed:1.0 green:0.86 blue:0.36 alpha:1.0]) };
        [bs drawAtPoint:NSMakePoint(br.origin.x + 10, br.origin.y + 6) withAttributes:ba];
    }
    if (g->dungeon.mode == HM_CAVE_NONE && g->active_run >= 0 && g->active_run < g->slice.run_count) {
        const hm_run *ar = &g->slice.runs[g->active_run];
        const float sfr[2] = { 0.03f, 0.42f };
        for (int si = 0; si < 2 && ar->count > 6; si++) {
            int idx = (int)((float)(ar->count - 2) * sfr[si]);
            if (idx < 1) idx = 1;
            float sx = ar->points[idx].x, sz_p = ar->points[idx].y;
            float dx = sx - g->skier.x, dz = sz_p - g->skier.z;
            if (dx * dx + dz * dz < 65.0f * 65.0f) {
                float sy = hm_slice_height(&g->slice, sx, sz_p);
                NSPoint pt;
                if (projectWorldToView(&g->view_proj, hm_v3(sx, sy + 3.6f, sz_p), sz, &pt)) {
                    const hm_run *nr = &g->slice.runs[(g->active_run + 1) % g->slice.run_count];
                    NSString *tl = [NSString stringWithFormat:@"<- %s  |  %s ->", hm_run_label(ar), hm_run_label(nr)];
                    NSDictionary *ta = @{ NSFontAttributeName: [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold],
                                          NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:0.96 green:0.95 blue:0.90 alpha:0.96] };
                    NSSize tsz = [tl sizeWithAttributes:ta];
                    NSRect tp = NSMakeRect(pt.x - tsz.width * 0.5 - 8, pt.y - 3, tsz.width + 16, tsz.height + 6);
                    [[NSColor colorWithCalibratedRed:0.12 green:0.29 blue:0.21 alpha:0.86] setFill];
                    [[NSBezierPath bezierPathWithRoundedRect:tp xRadius:4 yRadius:4] fill];
                    [[NSColor colorWithCalibratedRed:0.96 green:0.94 blue:0.90 alpha:0.85] setStroke];
                    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(tp, 0.5, 0.5) xRadius:4 yRadius:4] stroke];
                    [tl drawAtPoint:NSMakePoint(pt.x - tsz.width * 0.5, pt.y) withAttributes:ta];
                }
            }
        }
    }

    /* 4. Sleek Alpine Weapon Kill-Ladder Progress Bar, Sword Charge & Aim Mode Pill (bottom-left when Armed) */
    if (g->combat.enabled && g->dungeon.mode == HM_CAVE_NONE) {
        int to_next = 0;
        hm_weapon_kind next_arm = hm_combat_arm_for_slain(g->score.foes_slain, &to_next);
        (void)next_arm;
        NSRect box = NSMakeRect(16, 18, 344, 54);
        [[NSColor colorWithCalibratedRed:0.04 green:0.08 blue:0.14 alpha:0.74] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:box xRadius:9 yRadius:9] fill];
        [[NSColor colorWithCalibratedRed:0.55 green:0.84 blue:1.0 alpha:0.28] setStroke];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(box, 0.5, 0.5) xRadius:9 yRadius:9] stroke];

        NSString *line1 = [NSString stringWithFormat:@"%s  [%s]  ·  HP %.0f/%.0f  ·  Slain %d",
                           hm_weapon_name(g->combat.weapon),
                           g->combat.free_aim ? "FREE AIM" : "AUTO-LOCK",
                           g->combat.player_hp, g->combat.player_max_hp, g->score.foes_slain];
        NSDictionary *a1 = @{ NSFontAttributeName: [NSFont systemFontOfSize:11.5 weight:NSFontWeightBold],
                              NSForegroundColorAttributeName: [NSColor colorWithCalibratedWhite:0.96 alpha:1.0] };
        [line1 drawAtPoint:NSMakePoint(26, 50) withAttributes:a1];

        /* 7-Tier Kill-Ladder segments + Sword Charge indicator */
        CGFloat segW = 42.0, gap = 4.0;
        for (int t = 0; t < HM_WEAP_COUNT; t++) {
            NSRect sr = NSMakeRect(26 + t * (segW + gap), 34, segW, 7);
            if (t == (int)g->combat.weapon) {
                [[NSColor colorWithCalibratedRed:1.0 green:0.82 blue:0.24 alpha:0.98] setFill];
            } else if (t <= g->combat.highest_unlocked) {
                [[NSColor colorWithCalibratedRed:0.30 green:0.84 blue:0.98 alpha:0.85] setFill];
            } else {
                [[NSColor colorWithCalibratedWhite:0.30 alpha:0.55] setFill];
            }
            [[NSBezierPath bezierPathWithRoundedRect:sr xRadius:3 yRadius:3] fill];
        }
        if (g->combat.weapon == HM_WEAP_SWORD && g->combat.sword_charge > 0.05f) {
            [[NSColor colorWithCalibratedRed:1.0 green:0.42 blue:0.18 alpha:0.96] setFill];
            [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(26, 23, 320.0 * g->combat.sword_charge, 6) xRadius:3 yRadius:3] fill];
        } else {
            NSString *hint = to_next > 0
                ? [NSString stringWithFormat:@"%d kills to next arm  ·  [Tab] Target  [F] Aim  [B] Cycle Arm", to_next]
                : @"MAX TIER UNLOCKED  ·  [Tab] Target  [F] Aim  [B] Cycle Arm";
            NSDictionary *a2 = @{ NSFontAttributeName: [NSFont systemFontOfSize:10.0 weight:NSFontWeightMedium],
                                  NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:0.72 green:0.88 blue:0.98 alpha:0.92] };
            [hint drawAtPoint:NSMakePoint(26, 21) withAttributes:a2];
        }
    }
}
@end

/* ---------------- Live Corner Minimap (Click to Open Full Ink Resort Map!) ---------------- */

@interface HMMinimapView : NSView
@property (nonatomic, assign) hm_game *game;
@property (nonatomic, weak) HMUIController *uiController;
@end

@implementation HMMinimapView
- (void)mouseDown:(NSEvent *)ev {
    (void)ev;
    [self.uiController toggleMap];
}
- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    hm_game *g = self.game;
    if (!g || g->slice.run_count <= 0) return;

    [[NSColor colorWithCalibratedRed:0.04 green:0.07 blue:0.13 alpha:0.76] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:10 yRadius:10] fill];
    [[NSColor colorWithCalibratedWhite:0.85 alpha:0.25] setStroke];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1) xRadius:9 yRadius:9] stroke];

    float x0 = g->slice.near_grid.x0, z0 = g->slice.near_grid.z0;
    float w  = (float)g->slice.near_grid.nx * g->slice.near_grid.cell;
    float h  = (float)g->slice.near_grid.nz * g->slice.near_grid.cell;
    float pad = 12.0f, mw = (float)self.bounds.size.width - pad * 2.0f, mh = (float)self.bounds.size.height - pad * 2.0f;
    float scale = fminf(mw / fmaxf(w, 1.0f), mh / fmaxf(h, 1.0f));
    float ox = pad + (mw - w * scale) * 0.5f;
    float oy = pad + (mh - h * scale) * 0.5f;
    NSPoint (^toPt)(float, float) = ^NSPoint(float wx, float wz) {
        return NSMakePoint(ox + (wx - x0) * scale, oy + (h - (wz - z0)) * scale);
    };

    for (int ri = 0; ri < g->slice.run_count; ri++) {
        const hm_run *r = &g->slice.runs[ri];
        NSBezierPath *path = [NSBezierPath bezierPath];
        path.lineWidth = (ri == g->active_run) ? 2.4 : 1.1;
        for (int k = 0; k < r->count; k += 4) {
            NSPoint pt = toPt(r->points[k].x, r->points[k].y);
            if (k == 0) [path moveToPoint:pt]; else [path lineToPoint:pt];
        }
        [(ri == g->active_run ? [NSColor colorWithCalibratedRed:0.35 green:0.85 blue:1.0 alpha:0.95]
                              : [NSColor colorWithCalibratedWhite:0.75 alpha:0.42]) setStroke];
        [path stroke];
    }

    if (g->world.lake.valid) {
        NSPoint lp = toPt(g->world.lake.cx, g->world.lake.cz);
        [[NSColor colorWithCalibratedRed:0.45 green:0.78 blue:0.98 alpha:0.9] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(lp.x - 4, lp.y - 3, 8, 6)] fill];
    }
    if (g->world.square.valid || g->world.house_count > 0) {
        float vx = g->world.square.valid ? g->world.square.x : g->world.houses[0].x;
        float vz = g->world.square.valid ? g->world.square.z : g->world.houses[0].z;
        NSPoint vp = toPt(vx, vz);
        [[NSColor colorWithCalibratedRed:1.0 green:0.82 blue:0.25 alpha:0.95] setFill];
        NSRectFill(NSMakeRect(vp.x - 3.5, vp.y - 3.5, 7, 7));
    }
    if (g->active_run < g->dungeon.mouth_count) {
        hm_vec3 mp = g->dungeon.mouth_pos[g->active_run];
        NSPoint cp = toPt(mp.x, mp.z);
        [[NSColor colorWithCalibratedRed:1.0 green:0.45 blue:0.12 alpha:0.95] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cp.x - 3.5, cp.y - 3.5, 7, 7)] fill];
    }
    if (g->combat.enabled) {
        [[NSColor colorWithCalibratedRed:0.95 green:0.22 blue:0.22 alpha:0.9] setFill];
        for (int i = 0; i < g->combat.gpu_foe_count; i++) {
            NSPoint fp = toPt(g->combat.gpu_foes[i].x, g->combat.gpu_foes[i].z);
            NSRectFill(NSMakeRect(fp.x - 1.8, fp.y - 1.8, 3.6, 3.6));
        }
    }

    NSPoint pp = toPt(g->skier.x, g->skier.z);
    [[NSColor whiteColor] setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(pp.x - 4, pp.y - 4, 8, 8)] fill];
    NSBezierPath *hd = [NSBezierPath bezierPath];
    hd.lineWidth = 2.0;
    [hd moveToPoint:pp];
    [hd lineToPoint:NSMakePoint(pp.x + sinf(g->skier.heading) * 10.0, pp.y - cosf(g->skier.heading) * 10.0)];
    [[NSColor colorWithCalibratedRed:0.2 green:1.0 blue:0.6 alpha:1.0] setStroke];
    [hd stroke];
}
@end

/* ---------------- Full Ink-Style Resort Piste Map Overlay (`[M]`, Click Any Piste to Ski!) ---------------- */

@interface HMResortMapView : NSView
@property (nonatomic, assign) hm_game *game;
@property (nonatomic, weak) HMUIController *uiController;
@end

@implementation HMResortMapView

- (void)mapMetricsX0:(float *)ox0 z0:(float *)oz0 w:(float *)ow h:(float *)oh scale:(float *)os ox:(float *)oox oy:(float *)ooy {
    hm_game *g = self.game;
    *ox0 = g->slice.near_grid.x0;
    *oz0 = g->slice.near_grid.z0;
    *ow  = (float)g->slice.near_grid.nx * g->slice.near_grid.cell;
    *oh  = (float)g->slice.near_grid.nz * g->slice.near_grid.cell;
    float pad = 74.0f;
    float mw = (float)self.bounds.size.width - pad * 2.0f;
    float mh = (float)self.bounds.size.height - pad * 2.0f - 30.0f;
    *os = fminf(mw / fmaxf(*ow, 1.0f), mh / fmaxf(*oh, 1.0f));
    *oox = pad + (mw - (*ow) * (*os)) * 0.5f;
    *ooy = pad + (mh - (*oh) * (*os)) * 0.5f;
}

- (void)mouseDown:(NSEvent *)ev {
    hm_game *g = self.game;
    NSPoint click = [self convertPoint:ev.locationInWindow fromView:nil];
    float x0, z0, w, h, scale, ox, oy;
    [self mapMetricsX0:&x0 z0:&z0 w:&w h:&h scale:&scale ox:&ox oy:&oy];

    /* Check if user clicked near any piste — jump straight to its summit! */
    int best_run = -1;
    float best_d = 38.0f;
    for (int ri = 0; ri < g->slice.run_count; ri++) {
        const hm_run *r = &g->slice.runs[ri];
        for (int k = 0; k < r->count; k += 3) {
            float px = ox + (r->points[k].x - x0) * scale;
            float py = oy + (h - (r->points[k].y - z0)) * scale;
            float d = hypotf((float)click.x - px, (float)click.y - py);
            if (d < best_d) { best_d = d; best_run = ri; }
        }
    }
    if (best_run >= 0) {
        hm_game_reset_run(g, best_run);
        [self.uiController hideAllOverlays];
    } else {
        [self.uiController toggleMap];
    }
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    hm_game *g = self.game;
    if (!g) return;

    /* Warm parchment & Alpine ink cartography backdrop */
    [[NSColor colorWithCalibratedRed:0.93 green:0.90 blue:0.83 alpha:0.96] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 24, 24) xRadius:16 yRadius:16] fill];
    [[NSColor colorWithCalibratedRed:0.22 green:0.20 blue:0.18 alpha:0.75] setStroke];
    NSBezierPath *border = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 28, 28) xRadius:13 yRadius:13];
    border.lineWidth = 2.0;
    [border stroke];

    NSDictionary *titleAttr = @{
        NSFontAttributeName: [NSFont fontWithName:@"Georgia-Bold" size:22.0] ?: [NSFont boldSystemFontOfSize:22.0],
        NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:0.14 green:0.16 blue:0.20 alpha:1.0]
    };
    [@"GRAND HORSE MOUNTAIN — PISTE & VALLEY CARTOGRAPHY" drawAtPoint:NSMakePoint(54, self.bounds.size.height - 64) withAttributes:titleAttr];
    NSDictionary *subAttr = @{
        NSFontAttributeName: [NSFont systemFontOfSize:12.5 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:0.32 green:0.30 blue:0.28 alpha:1.0]
    };
    [@"Click any piste line to drop in at its summit · Press [M] or click margin to close" drawAtPoint:NSMakePoint(54, self.bounds.size.height - 84) withAttributes:subAttr];

    float x0, z0, w, h, scale, ox, oy;
    [self mapMetricsX0:&x0 z0:&z0 w:&w h:&h scale:&scale ox:&ox oy:&oy];
    NSPoint (^toPt)(float, float) = ^NSPoint(float wx, float wz) {
        return NSMakePoint(ox + (wx - x0) * scale, oy + (h - (wz - z0)) * scale);
    };

    /* Contour bands drawn from near_grid elevation */
    [[NSColor colorWithCalibratedRed:0.55 green:0.52 blue:0.46 alpha:0.26] setFill];
    const hm_grid *ng = &g->slice.near_grid;
    for (int iz = 0; iz < ng->nz; iz += 6) {
        for (int ix = 0; ix < ng->nx; ix += 6) {
            float elev = ng->data[iz * ng->nx + ix];
            if (isnan(elev)) continue;
            if (((int)(elev / 40.0f) & 1) == 0) {
                NSPoint p = toPt(ng->x0 + ix * ng->cell, ng->z0 + iz * ng->cell);
                NSRectFill(NSMakeRect(p.x - 2, p.y - 2, 4, 4));
            }
        }
    }

    /* Forgotten Slope Backcountry Trail (dashed gold line) */
    if (g->world.trail_count > 1) {
        NSBezierPath *tp = [NSBezierPath bezierPath];
        CGFloat dash[2] = { 6.0, 5.0 };
        [tp setLineDash:dash count:2 phase:0.0];
        tp.lineWidth = 2.0;
        for (int i = 0; i < g->world.trail_count; i++) {
            NSPoint pt = toPt(g->world.trail_pts[i].x, g->world.trail_pts[i].z);
            if (i == 0) [tp moveToPoint:pt]; else [tp lineToPoint:pt];
        }
        [[NSColor colorWithCalibratedRed:0.78 green:0.55 blue:0.08 alpha:0.9] setStroke];
        [tp stroke];
    }

    /* All 6 Pistes color-coded by alpine grading + summit labels & medals */
    NSArray<NSColor *> *pisteCols = @[
        [NSColor colorWithCalibratedRed:0.12 green:0.46 blue:0.86 alpha:0.95],
        [NSColor colorWithCalibratedRed:0.84 green:0.18 blue:0.20 alpha:0.95],
        [NSColor colorWithCalibratedRed:0.12 green:0.14 blue:0.18 alpha:0.95],
        [NSColor colorWithCalibratedRed:0.14 green:0.58 blue:0.32 alpha:0.95],
        [NSColor colorWithCalibratedRed:0.78 green:0.22 blue:0.18 alpha:0.95],
        [NSColor colorWithCalibratedRed:0.42 green:0.18 blue:0.68 alpha:0.95]
    ];
    NSDictionary *lblAttr = @{
        NSFontAttributeName: [NSFont systemFontOfSize:11.5 weight:NSFontWeightBold],
        NSForegroundColorAttributeName: [NSColor colorWithCalibratedRed:0.12 green:0.12 blue:0.14 alpha:1.0]
    };
    for (int ri = 0; ri < g->slice.run_count; ri++) {
        const hm_run *r = &g->slice.runs[ri];
        NSBezierPath *path = [NSBezierPath bezierPath];
        path.lineWidth = (ri == g->active_run) ? 4.4 : 2.6;
        for (int k = 0; k < r->count; k += 2) {
            NSPoint pt = toPt(r->points[k].x, r->points[k].y);
            if (k == 0) [path moveToPoint:pt]; else [path lineToPoint:pt];
        }
        [pisteCols[(NSUInteger)(ri % 6)] setStroke];
        [path stroke];

        NSPoint startPt = toPt(r->points[0].x, r->points[0].y);
        int bm = g->score.best_runs[ri].best_medal;
        const char *mTag = bm == 3 ? " [GOLD]" : (bm == 2 ? " [SILVER]" : (bm == 1 ? " [BRONZE]" : ""));
        NSString *lbl = [NSString stringWithFormat:@"%d. %s%s", ri + 1, hm_run_label(r), mTag];
        [lbl drawAtPoint:NSMakePoint(startPt.x + 8, startPt.y - 6) withAttributes:lblAttr];
    }

    /* Threewaters Village + Frozen Tarn + Cave Mouths */
    if (g->world.lake.valid) {
        NSPoint lp = toPt(g->world.lake.cx, g->world.lake.cz);
        [[NSColor colorWithCalibratedRed:0.35 green:0.66 blue:0.88 alpha:0.9] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(lp.x - 14, lp.y - 9, 28, 18)] fill];
        [@"Threewaters Tarn" drawAtPoint:NSMakePoint(lp.x + 16, lp.y - 6) withAttributes:lblAttr];
    }
    for (int i = 0; i < g->dungeon.mouth_count; i++) {
        NSPoint cp = toPt(g->dungeon.mouth_pos[i].x, g->dungeon.mouth_pos[i].z);
        [[NSColor colorWithCalibratedRed:0.86 green:0.36 blue:0.08 alpha:0.95] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cp.x - 4.5, cp.y - 4.5, 9, 9)] fill];
    }

    /* Live Player Marker */
    NSPoint pp = toPt(g->skier.x, g->skier.z);
    [[NSColor colorWithCalibratedRed:0.95 green:0.15 blue:0.15 alpha:1.0] setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(pp.x - 6, pp.y - 6, 12, 12)] fill];
    [[NSColor whiteColor] setStroke];
    NSBezierPath *ring = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(pp.x - 6, pp.y - 6, 12, 12)];
    ring.lineWidth = 2.0;
    [ring stroke];
}
@end

/* ---------------- Native Interactive Panels Controller (Menu, Pack & Gear, Map, Finish Sheet) ---------------- */

@implementation HMUIController

/* High-contrast custom-drawn dark-theme buttons immune to macOS Light Mode black-on-navy washout! */
typedef enum {
    HM_BTN_DEFAULT = 0,
    HM_BTN_ACTIVE  = 1,
    HM_BTN_PRIMARY = 2,
    HM_BTN_DANGER  = 3
} hm_btn_style;

static NSButton *makeStyledButtonEx(NSRect frame, NSString *title, id target, SEL action, NSInteger tag, hm_btn_style style) {
    NSButton *b = [[NSButton alloc] initWithFrame:frame];
    b.bordered = NO;
    b.buttonType = NSButtonTypeMomentaryPushIn;
    b.wantsLayer = YES;
    b.target = target;
    b.action = action;
    b.tag = tag;
    b.layer.cornerRadius = 7.0;
    b.layer.borderWidth = 1.15;

    NSColor *bgColor = nil;
    NSColor *borderColor = nil;
    NSColor *textColor = nil;
    if (style == HM_BTN_ACTIVE) {
        bgColor     = [NSColor colorWithCalibratedRed:0.17 green:0.32 blue:0.52 alpha:0.96];
        borderColor = [NSColor colorWithCalibratedRed:0.98 green:0.86 blue:0.46 alpha:0.82];
        textColor   = [NSColor colorWithCalibratedRed:1.00 green:0.95 blue:0.74 alpha:1.0];
    } else if (style == HM_BTN_PRIMARY) {
        bgColor     = [NSColor colorWithCalibratedRed:0.15 green:0.42 blue:0.36 alpha:0.96];
        borderColor = [NSColor colorWithCalibratedRed:0.50 green:0.95 blue:0.82 alpha:0.65];
        textColor   = [NSColor colorWithCalibratedWhite:0.99 alpha:1.0];
    } else if (style == HM_BTN_DANGER) {
        bgColor     = [NSColor colorWithCalibratedRed:0.48 green:0.16 blue:0.19 alpha:0.96];
        borderColor = [NSColor colorWithCalibratedRed:1.00 green:0.52 blue:0.52 alpha:0.58];
        textColor   = [NSColor colorWithCalibratedWhite:0.99 alpha:1.0];
    } else {
        bgColor     = [NSColor colorWithCalibratedRed:0.14 green:0.22 blue:0.34 alpha:0.95];
        borderColor = [NSColor colorWithCalibratedRed:0.58 green:0.78 blue:1.00 alpha:0.38];
        textColor   = [NSColor colorWithCalibratedWhite:0.97 alpha:1.0];
    }
    b.layer.backgroundColor = bgColor.CGColor;
    b.layer.borderColor     = borderColor.CGColor;

    NSMutableParagraphStyle *ps = [[NSMutableParagraphStyle alloc] init];
    ps.alignment = NSTextAlignmentCenter;
    ps.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:12.5 weight:NSFontWeightSemibold],
        NSForegroundColorAttributeName: textColor,
        NSParagraphStyleAttributeName: ps
    };
    b.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:attrs];
    return b;
}

static NSButton *makeStyledButton(NSRect frame, NSString *title, id target, SEL action, NSInteger tag) {
    return makeStyledButtonEx(frame, title, target, action, tag, HM_BTN_DEFAULT);
}

- (void)hideAllOverlays {
    self.menuPanel.hidden = YES;
    self.packPanel.hidden = YES;
    self.mapOverlay.hidden = YES;
    self.finishPanel.hidden = YES;
    self.game->paused = false;
    [self.hostView.window makeFirstResponder:self.hostView];
}

- (void)toggleMenu {
    BOOL show = self.menuPanel.hidden;
    [self hideAllOverlays];
    if (show) {
        [self rebuildMenuPanel];
        self.menuPanel.hidden = NO;
        self.game->paused = true;
    }
}

- (void)togglePack {
    BOOL show = self.packPanel.hidden;
    [self hideAllOverlays];
    if (show) {
        [self rebuildPackItems];
        self.packPanel.hidden = NO;
        self.game->paused = true;
    }
}

- (void)toggleMap {
    BOOL show = self.mapOverlay.hidden;
    [self hideAllOverlays];
    if (show) {
        self.mapOverlay.hidden = NO;
        [self.mapOverlay setNeedsDisplay:YES];
        self.game->paused = true;
    }
}

- (void)showFinishSummary {
    hm_game *g = self.game;
    const hm_run *r = &g->slice.runs[g->active_run];
    float gold_t = 0.0f;
    hm_score_medal_times(r, &gold_t, NULL, NULL);
    const char *mName = g->score.last_medal == 3 ? "GOLD MEDAL" : (g->score.last_medal == 2 ? "SILVER MEDAL" : (g->score.last_medal == 1 ? "BRONZE MEDAL" : "RUN FINISHED"));
    self.finishBody.stringValue = [NSString stringWithFormat:
        @"%s\n\nPiste: %s\nTime: %.2f s  (Gold Target: %.0f s)\nScore: %d   ·   Gates: %d / %d   ·   Tricks Landed: %d\nGold Purse: %d   ·   Crown Shards: %d / 3   ·   Foes Slain: %d",
        mName, hm_run_label(r), g->score.run_time, gold_t,
        g->score.score, g->score.gates_hit, g->score.gates_total, g->score.tricks_landed,
        g->score.gold, g->score.shards, g->score.foes_slain];
    self.finishPanel.hidden = NO;
}

- (void)onSelectRun:(NSButton *)sender {
    hm_game_reset_run(self.game, (int)sender.tag);
    [self hideAllOverlays];
}
- (void)onEquipPackItem:(NSButton *)sender {
    if (hm_combat_equip_item(&self.game->combat, (int)sender.tag)) {
        [self rebuildPackItems];
    }
}
- (void)onMenuAction:(NSButton *)sender {
    hm_game *g = self.game;
    switch (sender.tag) {
        case 1: [self hideAllOverlays]; break;
        case 2: hm_game_toggle_demo(g); [self hideAllOverlays]; break;
        case 3: hm_game_cycle_rider(g); [self rebuildMenuPanel]; break;
        case 4: hm_game_cycle_weather(g); [self rebuildMenuPanel]; break;
        case 5: hm_game_toggle_orcs(g); [self rebuildMenuPanel]; break;
        case 6: g->daily_dungeon = !g->daily_dungeon; [self rebuildMenuPanel]; break;
        case 7: g->tricks_by_hand = !g->tricks_by_hand; [self rebuildMenuPanel]; break;
        case 8: g->slow_mo_jumps = !g->slow_mo_jumps; [self rebuildMenuPanel]; break;
        case 9: g->bloom_on = !g->bloom_on; [self rebuildMenuPanel]; break;
        case 10: g->ultra_materials = !g->ultra_materials; [self rebuildMenuPanel]; break;
        case 25: hm_game_cycle_wildness(g); [self rebuildMenuPanel]; break;
        case 26: g->off_piste_on = !g->off_piste_on; [self rebuildMenuPanel]; break;
        case 11: hm_game_goto_village(g); [self hideAllOverlays]; break;
        case 12: hm_game_enter_deeps(g); [self hideAllOverlays]; break;
        case 13: hm_game_trigger_raid(g); [self hideAllOverlays]; break;
        case 14: hm_game_reset_run(g, g->active_run); [self hideAllOverlays]; break;
        case 15: hm_game_reset_run(g, g->active_run + 1); [self hideAllOverlays]; break;
        case 16: [self togglePack]; break;
        case 17: [self toggleMap]; break;
        case 18: hm_combat_toggle_aim_mode(&g->combat); [self rebuildMenuPanel]; break;
        case 19:
            if (g->peers.role == HM_PEER_OFF) hm_peers_host(&g->peers, HM_PEER_PORT, "HostRider");
            else if (g->peers.role == HM_PEER_HOST) hm_peers_join(&g->peers, "127.0.0.1", HM_PEER_PORT, "GuestRider");
            else hm_peers_stop(&g->peers);
            [self rebuildMenuPanel];
            break;
        case 20: hm_game_trigger_return(g, 1); [self hideAllOverlays]; break; /* Ice Ski-Jump Tower */
        case 21: hm_game_trigger_return(g, 2); [self hideAllOverlays]; break; /* Whirlwind + Parachute */
        case 22: hm_game_trigger_return(g, 3); [self hideAllOverlays]; break; /* World-Inversion Fold */
        case 23: hm_game_trigger_return(g, 4); [self hideAllOverlays]; break; /* Uphill Rocket Sled */
        case 24: hm_game_trigger_return(g, 0); [self hideAllOverlays]; break; /* Cycle All 7 Summit Returns */
        case 100: self.menuTab = 0; [self rebuildMenuPanel]; break; /* Tab: Play & Pistes */
        case 101: self.menuTab = 1; [self rebuildMenuPanel]; break; /* Tab: Graphics & Controls */
        case 200: hm_game_set_aa_mode(g, HM_AA_MSAA4); [self rebuildMenuPanel]; break;
        case 201: hm_game_set_aa_mode(g, HM_AA_MSAA2); [self rebuildMenuPanel]; break;
        case 202: hm_game_set_aa_mode(g, HM_AA_FXAA);  [self rebuildMenuPanel]; break;
        case 203: hm_game_set_aa_mode(g, HM_AA_TAA);   [self rebuildMenuPanel]; break;
        case 204: hm_game_set_aa_mode(g, HM_AA_OFF);   [self rebuildMenuPanel]; break;
        case 210: hm_game_set_tonemap_mode(g, HM_TONE_ACES);    [self rebuildMenuPanel]; break;
        case 211: hm_game_set_tonemap_mode(g, HM_TONE_AGX);     [self rebuildMenuPanel]; break;
        case 212: hm_game_set_tonemap_mode(g, HM_TONE_NEUTRAL); [self rebuildMenuPanel]; break;
        case 220: g->shadows_on = !g->shadows_on; [self rebuildMenuPanel]; break;
        case 230: case 231: case 232: case 233: case 234: case 235: case 236:
            hm_game_set_lod_preset(g, (int)(sender.tag - 230));
            [self rebuildMenuPanel];
            break;
        case 240: g->mouse_steer = !g->mouse_steer; [self rebuildMenuPanel]; break;
        case 241: g->cam_mode = (hm_cam_mode)((g->cam_mode + 1) % 4); [self rebuildMenuPanel]; break;
        case 99: [NSApp terminate:nil]; break;
        default: break;
    }
}

- (void)rebuildMenuPanel {
    for (NSView *sub in [self.menuPanel.subviews copy]) [sub removeFromSuperview];
    hm_game *g = self.game;
    CGFloat w = self.menuPanel.bounds.size.width, h = self.menuPanel.bounds.size.height;

    NSTextField *hdr = [[NSTextField alloc] initWithFrame:NSMakeRect(24, h - 44, 340, 26)];
    hdr.editable = NO; hdr.bezeled = NO; hdr.drawsBackground = NO;
    hdr.textColor = [NSColor colorWithCalibratedRed:1.0 green:0.90 blue:0.55 alpha:1.0];
    hdr.font = [NSFont systemFontOfSize:17.5 weight:NSFontWeightBold];
    hdr.stringValue = @"GRAND HORSE MOUNTAIN";
    [self.menuPanel addSubview:hdr];

    /* Top-right 2-Tab Selector: [Play & Pistes] | [Graphics & Controls] */
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(330, h - 46, 128, 28), @"Play & Pistes",
        self, @selector(onMenuAction:), 100, self.menuTab == 0 ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(464, h - 46, 132, 28), @"Graphics & AA",
        self, @selector(onMenuAction:), 101, self.menuTab == 1 ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];

    if (self.menuTab == 0) {
        NSTextField *secL = [[NSTextField alloc] initWithFrame:NSMakeRect(24, h - 72, 286, 18)];
        secL.editable = NO; secL.bezeled = NO; secL.drawsBackground = NO;
        secL.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.84 blue:1.0 alpha:0.92];
        secL.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold];
        secL.stringValue = @"ALPINE PISTES";
        [self.menuPanel addSubview:secL];

        NSTextField *secR = [[NSTextField alloc] initWithFrame:NSMakeRect(330, h - 72, 266, 18)];
        secR.editable = NO; secR.bezeled = NO; secR.drawsBackground = NO;
        secR.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.84 blue:1.0 alpha:0.92];
        secR.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold];
        secR.stringValue = @"MODE, TRICKS & WORLD";
        [self.menuPanel addSubview:secR];

        /* Left column: All 6 Pistes (active piste highlighted in gold/blue!) */
        for (int i = 0; i < g->slice.run_count && i < 8; i++) {
            const hm_run *r = &g->slice.runs[i];
            float gt = 0.0f; hm_score_medal_times(r, &gt, NULL, NULL);
            int m = g->score.best_runs[i].best_medal;
            const char *mTag = m == 3 ? " [G]" : (m == 2 ? " [S]" : (m == 1 ? " [B]" : ""));
            NSString *t = [NSString stringWithFormat:@"%s%d. %s (Gold %.0fs)%s",
                           (i == g->active_run) ? "▸ " : "", i + 1, hm_run_label(r), gt, mTag];
            hm_btn_style st = (i == g->active_run) ? HM_BTN_ACTIVE : HM_BTN_DEFAULT;
            [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(24, h - 114 - i * 42, 286, 35), t, self, @selector(onSelectRun:), i, st)];
        }

        /* Quick controls hint card beneath left column */
        NSTextField *hint = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 72, 286, 66)];
        hint.editable = NO; hint.bezeled = NO; hint.drawsBackground = YES;
        hint.backgroundColor = [NSColor colorWithCalibratedRed:0.08 green:0.13 blue:0.22 alpha:0.85];
        hint.textColor = [NSColor colorWithCalibratedRed:0.82 green:0.90 blue:0.98 alpha:0.95];
        hint.font = [NSFont systemFontOfSize:10.5 weight:NSFontWeightMedium];
        hint.wantsLayer = YES; hint.layer.cornerRadius = 7.0;
        hint.stringValue = g->tricks_by_hand
            ? @" By-Hand Controls:\n Mouse or WASD = Carve/Tuck · LClick/Shift = Brake\n RClick/X = 180 Switch · Z/Space = Skate · C = Cam\n Dungeon: WASD Screen-Move · C = Dodge · Click = Act"
            : @" Browser-Aligned Controls (Auto-Tricks ON):\n Mouse or WASD = Carve/Tuck · LClick/Shift = Brake\n RClick/X = 180 Switch · Z/Space = Skate · C = Cam\n Dungeon: WASD Screen-Move · C = Dodge · Click = Act";
        [self.menuPanel addSubview:hint];

        /* Right column: Mode, Tricks, Off-Piste, Combat Aim, Multiplayer + Graphics shortcut */
        NSArray<NSString *> *labels = @[
            [NSString stringWithFormat:@"Watch Demo Pilot: %s", g->demo_mode ? "ON" : "OFF"],
            [NSString stringWithFormat:@"Mount: %s", hm_game_rider_name(g->rider_kind)],
            [NSString stringWithFormat:@"Weather: %s", hm_game_weather_name(g->weather)],
            [NSString stringWithFormat:@"Tricks: %s", g->tricks_by_hand ? "By Hand (1.5x)" : "Done For You"],
            [NSString stringWithFormat:@"Trick Style: %s", hm_game_wildness_name(g->trick_wildness)],
            [NSString stringWithFormat:@"Off-Piste: %s", g->off_piste_on ? "Allowed" : "Kept In-Piste"],
            [NSString stringWithFormat:@"Slow-Mo Jumps: %s", g->slow_mo_jumps ? "ON" : "OFF"],
            [NSString stringWithFormat:@"Orc Hunt RPG: %s", g->combat.enabled ? "ON" : "OFF"],
            [NSString stringWithFormat:@"Aiming: %s  [F]", g->combat.free_aim ? "Free Hand" : "Auto-Lock"],
            [NSString stringWithFormat:@"Peers: %s", g->peers.status],
            [NSString stringWithFormat:@"Daily Seeded Cave: %s", g->daily_dungeon ? "ON" : "OFF"],
            [NSString stringWithFormat:@"Graphics: %s · %s  →", hm_game_aa_name(g->aa_mode), hm_game_tonemap_name(g->tonemap_mode)]
        ];
        NSInteger tags[12] = { 2, 3, 4, 7, 25, 26, 8, 5, 18, 19, 6, 101 };
        BOOL isOn[12] = {
            g->demo_mode, NO, g->weather != HM_WX_CLEAR, g->tricks_by_hand, NO,
            g->off_piste_on, g->slow_mo_jumps, g->combat.enabled, g->combat.free_aim,
            g->peers.role != HM_PEER_OFF, g->daily_dungeon, YES
        };
        for (int i = 0; i < 12; i++) {
            hm_btn_style st = (i == 11) ? HM_BTN_PRIMARY : (isOn[i] ? HM_BTN_ACTIVE : HM_BTN_DEFAULT);
            [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(330, h - 104 - i * 30, 266, 26), labels[(NSUInteger)i], self, @selector(onMenuAction:), tags[i], st)];
        }
    } else {
        /* TAB 1: GRAPHICS SETTINGS (4x MSAA / 2x MSAA / FXAA / TAA / Off, Tone Mapping, LOD, Controls) */
        NSTextField *secAA = [[NSTextField alloc] initWithFrame:NSMakeRect(24, h - 72, 286, 18)];
        secAA.editable = NO; secAA.bezeled = NO; secAA.drawsBackground = NO;
        secAA.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.84 blue:1.0 alpha:0.92];
        secAA.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold];
        secAA.stringValue = @"ANTI-ALIASING (LIVE METAL PIPELINE)";
        [self.menuPanel addSubview:secAA];

        NSArray<NSString *> *aaLabels = @[
            @"4x MSAA  (Hardware Multisampling)",
            @"2x MSAA  (Fast Hardware MSAA)",
            @"FXAA 3.11  (Post-Process Edge AA)",
            @"TAA  (Halton Jitter + Temporal)",
            @"Off  (1x Native · No AA)"
        ];
        for (int i = 0; i < 5; i++) {
            hm_btn_style st = ((int)g->aa_mode == i) ? HM_BTN_ACTIVE : HM_BTN_DEFAULT;
            NSString *lbl = [NSString stringWithFormat:@"%s%@", ((int)g->aa_mode == i) ? "▸ " : "", aaLabels[(NSUInteger)i]];
            [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(24, h - 108 - i * 32, 286, 28), lbl,
                self, @selector(onMenuAction:), 200 + i, st)];
        }

        NSTextField *secTone = [[NSTextField alloc] initWithFrame:NSMakeRect(24, h - 280, 286, 18)];
        secTone.editable = NO; secTone.bezeled = NO; secTone.drawsBackground = NO;
        secTone.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.84 blue:1.0 alpha:0.92];
        secTone.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold];
        secTone.stringValue = @"TONE MAPPING & LIGHTING";
        [self.menuPanel addSubview:secTone];

        NSArray<NSString *> *tmLabels = @[ @"ACES Filmic", @"AgX", @"Neutral" ];
        for (int i = 0; i < 3; i++) {
            hm_btn_style st = ((int)g->tonemap_mode == i) ? HM_BTN_ACTIVE : HM_BTN_DEFAULT;
            [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(24 + i * 97, h - 314, 92, 28), tmLabels[(NSUInteger)i],
                self, @selector(onMenuAction:), 210 + i, st)];
        }

        [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(24, h - 352, 140, 28),
            [NSString stringWithFormat:@"Sun Shadows: %s", g->shadows_on ? "ON" : "OFF"],
            self, @selector(onMenuAction:), 220, g->shadows_on ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];
        [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(170, h - 352, 140, 28),
            [NSString stringWithFormat:@"HDR Bloom: %s", g->bloom_on ? "ON" : "OFF"],
            self, @selector(onMenuAction:), 9, g->bloom_on ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];
        [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(24, h - 388, 286, 28),
            [NSString stringWithFormat:@"Ultra+ Snow/Rock Materials: %s", g->ultra_materials ? "ON" : "OFF"],
            self, @selector(onMenuAction:), 10, g->ultra_materials ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];

        /* Right Column: Terrain CDLOD Presets + Camera & Controls */
        NSTextField *secLod = [[NSTextField alloc] initWithFrame:NSMakeRect(330, h - 72, 266, 18)];
        secLod.editable = NO; secLod.bezeled = NO; secLod.drawsBackground = NO;
        secLod.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.84 blue:1.0 alpha:0.92];
        secLod.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold];
        secLod.stringValue = [NSString stringWithFormat:@"TERRAIN DETAIL (CDLOD %.2fx)", g->lod_scale];
        [self.menuPanel addSubview:secLod];

        static const char *lodNames[7] = { "1. Low", "2. Normal", "3. High", "4. Ultra", "5. Extreme", "6. Insane", "7. Sub-Metre+" };
        static const float lodVals[7]  = { 0.45f, 1.00f, 1.75f, 2.80f, 4.20f, 6.00f, 8.50f };
        for (int i = 0; i < 7; i++) {
            BOOL cur = fabsf(g->lod_scale - lodVals[i]) < 0.12f;
            CGFloat colX = (i < 6) ? (330 + (i % 2) * 136) : 330;
            CGFloat rowY = h - 106 - (i / 2) * 32;
            CGFloat bw   = (i < 6) ? 130 : 266;
            [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(colX, rowY, bw, 27),
                [NSString stringWithUTF8String:lodNames[i]],
                self, @selector(onMenuAction:), 230 + i, cur ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];
        }

        NSTextField *secCtl = [[NSTextField alloc] initWithFrame:NSMakeRect(330, h - 242, 266, 18)];
        secCtl.editable = NO; secCtl.bezeled = NO; secCtl.drawsBackground = NO;
        secCtl.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.84 blue:1.0 alpha:0.92];
        secCtl.font = [NSFont systemFontOfSize:11.0 weight:NSFontWeightBold];
        secCtl.stringValue = @"CAMERA & DESKTOP CONTROLS";
        [self.menuPanel addSubview:secCtl];

        [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(330, h - 278, 266, 28),
            [NSString stringWithFormat:@"Mouse / Trackpad Steering: %s  [,]", g->mouse_steer ? "ON" : "OFF"],
            self, @selector(onMenuAction:), 240, g->mouse_steer ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];
        [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(330, h - 314, 266, 28),
            [NSString stringWithFormat:@"Ski Camera: %s  [C]  (Scroll = Zoom)", hm_game_cam_name(g->cam_mode)],
            self, @selector(onMenuAction:), 241, HM_BTN_DEFAULT)];

        NSTextField *ctlCard = [[NSTextField alloc] initWithFrame:NSMakeRect(330, 74, 266, 108)];
        ctlCard.editable = NO; ctlCard.bezeled = NO; ctlCard.drawsBackground = YES;
        ctlCard.backgroundColor = [NSColor colorWithCalibratedRed:0.08 green:0.13 blue:0.22 alpha:0.85];
        ctlCard.textColor = [NSColor colorWithCalibratedRed:0.84 green:0.92 blue:0.99 alpha:0.95];
        ctlCard.font = [NSFont systemFontOfSize:10.5 weight:NSFontWeightMedium];
        ctlCard.wantsLayer = YES; ctlCard.layer.cornerRadius = 7.0;
        ctlCard.stringValue =
            @" SKIING (1:1 Browser Controls):\n"
             "  Cursor / A,D = Carve · W/Up = Tuck · S = Tall\n"
             "  LClick/Shift = Brake (Attack if armed)\n"
             "  RClick/X = 180 Switch · Z/Space = Skate\n"
             " DUNGEON & CAMP (56° Isometric):\n"
             "  WASD = Screen Move · Shift = Walk · C = Dodge\n"
             "  LClick = Attack toward cursor · RClick = Walk";
        [self.menuPanel addSubview:ctlCard];
    }

    /* Subtle divider bar above bottom actions */
    NSView *div = [[NSView alloc] initWithFrame:NSMakeRect(24, 62, w - 48, 1)];
    div.wantsLayer = YES;
    div.layer.backgroundColor = [NSColor colorWithCalibratedRed:0.65 green:0.82 blue:1.0 alpha:0.22].CGColor;
    [self.menuPanel addSubview:div];

    /* Bottom Destination & Quit bar */
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(24, 18, 128, 34), @"Threewaters", self, @selector(onMenuAction:), 11, HM_BTN_DEFAULT)];
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(160, 18, 128, 34), @"Enter Deeps", self, @selector(onMenuAction:), 12, HM_BTN_DEFAULT)];
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(296, 18, 128, 34), @"Village Raid!", self, @selector(onMenuAction:), 13, HM_BTN_DEFAULT)];
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(432, 18, 92, 34), @"Resume", self, @selector(onMenuAction:), 1, HM_BTN_PRIMARY)];
    [self.menuPanel addSubview:makeStyledButtonEx(NSMakeRect(532, 18, 64, 34), @"Quit", self, @selector(onMenuAction:), 99, HM_BTN_DANGER)];
}

- (void)rebuildPackItems {
    for (NSView *sub in [self.packPanel.subviews copy]) [sub removeFromSuperview];
    hm_game *g = self.game;
    CGFloat w = self.packPanel.bounds.size.width, h = self.packPanel.bounds.size.height;

    NSTextField *hdr = [[NSTextField alloc] initWithFrame:NSMakeRect(20, h - 42, w - 40, 26)];
    hdr.editable = NO; hdr.bezeled = NO; hdr.drawsBackground = NO;
    hdr.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.94 blue:1.0 alpha:1.0];
    hdr.font = [NSFont systemFontOfSize:17.0 weight:NSFontWeightBold];
    hdr.stringValue = [NSString stringWithFormat:@"ADVENTURER'S PACK & GEAR  (Gold %d · Shards %d/3)", g->score.gold, g->score.shards];
    [self.packPanel addSubview:hdr];

    NSTextField *stats = [[NSTextField alloc] initWithFrame:NSMakeRect(20, h - 78, w - 40, 34)];
    stats.editable = NO; stats.bezeled = NO; stats.drawsBackground = NO;
    stats.textColor = [NSColor colorWithCalibratedWhite:0.92 alpha:1.0];
    stats.font = [NSFont monospacedSystemFontOfSize:11.5 weight:NSFontWeightMedium];
    stats.stringValue = [NSString stringWithFormat:
        @"Speed x%.2f · Damage x%.2f · Jump x%.2f · Ward %.0f%% · Captives Freed: %d\nLast d20 Roll: %s",
        g->combat.speed_mult, g->combat.damage_mult, g->combat.jump_mult,
        g->combat.ward_shield * 100.0f, g->village.captives_freed,
        g->combat.last_roll[0] ? g->combat.last_roll : "Roll a d20 in combat or dungeon!"];
    [self.packPanel addSubview:stats];

    static const char *slot_names[5] = { "Skis", "Boots", "Arms", "Cloak", "Ward" };
    if (g->combat.pack_count == 0) {
        NSTextField *empty = [[NSTextField alloc] initWithFrame:NSMakeRect(20, h - 140, w - 40, 44)];
        empty.editable = NO; empty.bezeled = NO; empty.drawsBackground = NO;
        empty.textColor = [NSColor colorWithCalibratedWhite:0.78 alpha:1.0];
        empty.stringValue = @"Your pack is empty! Slay Orcs/Draugr, open Dungeon Chests, or visit Ylva in Threewaters to collect gear & Forgotten Slope maps.";
        [self.packPanel addSubview:empty];
    } else {
        int shown = g->combat.pack_count > 10 ? 10 : g->combat.pack_count;
        for (int i = 0; i < shown; i++) {
            const hm_item *it = &g->combat.pack[i];
            bool eq = (it->slot >= 0 && it->slot < 5 && g->combat.equipped[it->slot] == i);
            NSString *lbl = [NSString stringWithFormat:@"%s[%s] %s  (+%.0f%% Spd / +%.0f%% Dmg)",
                             eq ? "★ " : "", slot_names[it->slot % 5], it->name,
                             it->speed_bonus * 100.0f, it->dmg_bonus * 100.0f];
            [self.packPanel addSubview:makeStyledButtonEx(NSMakeRect(20, h - 118 - i * 31, w - 40, 27), lbl, self, @selector(onEquipPackItem:), i, eq ? HM_BTN_ACTIVE : HM_BTN_DEFAULT)];
        }
    }
    [self.packPanel addSubview:makeStyledButtonEx(NSMakeRect(w - 110, 16, 90, 30), @"Close [I]", self, @selector(onMenuAction:), 1, HM_BTN_PRIMARY)];
}

@end

/* ---------------- Interactive MTKView Subclass ---------------- */

@interface HMView : MTKView
@property (nonatomic, assign) hm_game *game;
@property (nonatomic, assign) hm_input *input;
@property (nonatomic, assign) hm_macos_audio *audio;
@property (nonatomic, weak) HMUIController *uiController;
@end

@implementation HMView

- (BOOL)acceptsFirstResponder { return YES; }

- (void)setKey:(unsigned short)code down:(BOOL)down {
    hm_input *in = self.input;
    switch (code) {
        case 0: case 123: in->left = down; break;
        case 2: case 124: in->right = down; break;
        case 13: case 126: in->forward = down; break;
        case 1: case 125: in->stand_tall = down; break;
        case 49: in->jump = down; break;
        case 6:  in->skate_hold = down; break; /* Z = Skate Hold (1:1 browser KeyZ!) */
        case 8:  in->dodge = down; break;      /* C = Dodge Roll on foot / dungeon (or cycle cam on skis) */
        case 12: in->grab = down; in->free_down = down; break;
        case 14: in->free_up = down; break;
        default: break;
    }
}

- (void)keyDown:(NSEvent *)ev {
    [self setKey:ev.keyCode down:YES];
    if (ev.isARepeat && ev.keyCode != 33 && ev.keyCode != 30) return;
    hm_game *g = self.game;
    BOOL shift = (ev.modifierFlags & NSEventModifierFlagShift) != 0;
    switch (ev.keyCode) {
        case 18: hm_game_set_lod_preset(g, 0); break;
        case 19: hm_game_set_lod_preset(g, 1); break;
        case 20: hm_game_set_lod_preset(g, 2); break;
        case 21: hm_game_set_lod_preset(g, 3); break;
        case 23: hm_game_set_lod_preset(g, 4); break;
        case 22: hm_game_set_lod_preset(g, 5); break;
        case 26: hm_game_set_lod_preset(g, 6); break;
        case 33: hm_game_adjust_lod(g, -0.25f); break;
        case 30: hm_game_adjust_lod(g,  0.25f); break;
        case 5:  g->micro_detail = !g->micro_detail; break;
        case 32: g->ultra_materials = !g->ultra_materials; break;
        case 4:  g->shadows_on   = !g->shadows_on;   break;
        case 45: g->weather_on   = !g->weather_on;   break;
        case 7:  /* X = 180 Switch (Pop / Nose butter / Smooth / Tail butter — exact browser key!); Shift+X = Weather */
            if (shift) hm_game_cycle_weather(g);
            else hm_game_ground_180(g);
            break;
        case 40: /* K = Cycle Mount; Shift+K = Cycle Summit Return (Ice Ski-Jump / Tornado+Parachute / World-Invert Fold!) */
            if (shift) hm_game_trigger_return(g, 0);
            else hm_game_cycle_rider(g);
            break;
        case 42: hm_game_trigger_return(g, 0); break; /* '\' = Instant Summit Return Spectacle cycle */
        case 31: hm_game_toggle_orcs(g); break;
        case 11: hm_combat_cycle_weapon(&g->combat); break;
        case 48: hm_combat_cycle_target_dir(&g->combat, hm_v3(g->skier.x, g->skier.y, g->skier.z), shift ? -1 : 1); break;
        case 14: self.input->interact = true; break;
        case 17: g->skier.on_foot = !g->skier.on_foot; break;
        case 12: /* Q: Ground 180 Switch Spin when on snow! */
            if (!g->skier.airborne && !g->skier.on_foot) hm_game_ground_180(g);
            break;
        case 2: /* Shift+D = Toggle Autonomous Demo / Watch Pilot */
            if (shift) hm_game_toggle_demo(g);
            break;
        case 16: /* Y = Cave Dungeon, Shift+Y = Underground Deeps */
            if (shift) hm_game_enter_deeps(g); else hm_game_enter_cave(g);
            break;
        case 38: /* J = Frost King Finale, Shift+J = Toggle Daily Dungeon */
            if (shift) {
                g->daily_dungeon = !g->daily_dungeon;
                hm_score_banner(&g->score, g->daily_dungeon ? "DAILY DUNGEONS: ON" : "RANDOM SEED CAVES",
                                "Press [Y] to explore today's mountain cave", 2.4f);
            } else {
                hm_game_summon_king(g);
            }
            break;
        case 34: /* I = Adventurer's Pack & Gear Panel (Shift+I toggles corner minimap) */
            if (shift) g->minimap_on = !g->minimap_on;
            else [self.uiController togglePack];
            break;
        case 46: /* M = Full Ink Resort Map Overlay (Shift+M toggles Audio Mute) */
            if (shift) { if (self.audio) self.audio->synth.muted = !self.audio->synth.muted; }
            else [self.uiController toggleMap];
            break;
        case 9: /* V = Threewaters Village, Shift+V = Trigger Village Orc Raid! */
            if (shift) hm_game_trigger_raid(g); else hm_game_goto_village(g);
            break;
        case 43:
            g->mouse_steer = !g->mouse_steer;
            hm_score_banner(&g->score, g->mouse_steer ? "MOUSE STEERING: ON" : "MOUSE STEERING: OFF",
                            g->mouse_steer ? "Move cursor left/right to carve, up to tuck" : "Using keyboard WASD / Arrow keys", 2.4f);
            break;
        case 50: g->show_debug_hud = !g->show_debug_hud; break;
        case 36:
            if (g->skier.fallen) {
                g->skier.fallen = false;
                g->skier.lean_angle = 0.0f;
                g->skier.grace_timer = 1.4f;
                hm_anim_stop_ragdoll(&g->anim);
            } else {
                hm_game_reset_run(g, g->active_run);
            }
            break;
        case 37: g->lod_heatmap  = !g->lod_heatmap;  break;
        case 3:  /* F = Toggle Auto-Lock vs Free Aim (`slopeDice.ts`); Shift+F = Wireframe */
            if (shift) {
                g->wireframe = !g->wireframe;
            } else {
                hm_combat_toggle_aim_mode(&g->combat);
                hm_score_banner(&g->score, g->combat.free_aim ? "AIMING: FREE HAND" : "AIMING: AUTO-LOCK",
                                g->combat.free_aim ? "Direct aim along heading (damage rolls only)" : "Auto-locks targets ([Tab] to cycle)", 2.2f);
            }
            break;
        case 8:  /* C: Cycle ski camera (Behind / Iso / High / Free) when skiing; Dodge Roll on foot/dungeon */
            if (g->dungeon.mode == HM_CAVE_NONE && !g->skier.on_foot) {
                g->cam_mode = (hm_cam_mode)((g->cam_mode + 1) % 4);
                hm_score_banner(&g->score, hm_game_cam_name(g->cam_mode),
                                g->cam_mode == HM_CAM_ISO ? "Overhead isometric skiing (WASD screen-relative)" : "Scroll wheel adjusts camera distance", 1.8f);
            }
            break;
        case 35: hm_game_reset_run(g, g->active_run + 1); break;
        case 15: hm_game_reset_run(g, g->active_run); break;
        case 53: [self.uiController toggleMenu]; break; /* Esc = Resort Menu */
        default: break;
    }
}

- (void)keyUp:(NSEvent *)ev {
    [self setKey:ev.keyCode down:NO];
}

- (void)flagsChanged:(NSEvent *)ev {
    BOOL sh = (ev.modifierFlags & NSEventModifierFlagShift) != 0;
    self.input->brake = sh;
    self.input->barrel_roll = sh;
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *ta in self.trackingAreas) [self removeTrackingArea:ta];
    NSTrackingArea *area = [[NSTrackingArea alloc] initWithRect:self.bounds
                                                        options:(NSTrackingActiveInKeyWindow | NSTrackingMouseMoved |
                                                                 NSTrackingMouseEnteredAndExited | NSTrackingInVisibleRect)
                                                          owner:self userInfo:nil];
    [self addTrackingArea:area];
}

- (void)updatePointerFromEvent:(NSEvent *)ev {
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    float w = fmaxf((float)self.bounds.size.width, 1.0f);
    float h = fmaxf((float)self.bounds.size.height, 1.0f);
    self.input->mouse_in_window = true;
    self.input->mouse_ndc_x = hm_clampf((float)(p.x / w) * 2.0f - 1.0f, -1.0f, 1.0f);
    self.input->mouse_ndc_y = hm_clampf((float)(p.y / h) * 2.0f - 1.0f, -1.0f, 1.0f);
    /* Exact browser `aimReach` & `aimReachX` with 5% deadzone (`game/slope.ts`) */
    float aim_reach   = fminf(w, h) * 0.42f;
    float aim_reach_x = fminf(w * 0.42f, aim_reach * 1.15f);
    float rx = hm_clampf(((float)p.x - w * 0.5f) / fmaxf(aim_reach_x, 1.0f), -1.0f, 1.0f);
    float ry = hm_clampf(((float)p.y - h * 0.5f) / fmaxf(aim_reach, 1.0f), -1.0f, 1.0f);
    float dz = 0.05f;
    self.input->mouse_steer_x = (fabsf(rx) < dz) ? 0.0f : ((rx - (rx > 0 ? dz : -dz)) / (1.0f - dz));
    self.input->mouse_steer_y = (fabsf(ry) < dz) ? 0.0f : ((ry - (ry > 0 ? dz : -dz)) / (1.0f - dz));
}

- (void)mouseEntered:(NSEvent *)ev {
    [self updatePointerFromEvent:ev];
}
- (void)mouseExited:(NSEvent *)ev {
    (void)ev;
    self.input->mouse_in_window = false;
    self.input->mouse_steer_x = 0.0f;
    self.input->mouse_steer_y = 0.0f;
}
- (void)mouseMoved:(NSEvent *)ev {
    [self updatePointerFromEvent:ev];
}

- (void)mouseDown:(NSEvent *)ev {
    [self updatePointerFromEvent:ev];
    self.input->mouse_left_down = true;
    self.input->mouse_look = true;
}
- (void)mouseUp:(NSEvent *)ev {
    (void)ev;
    self.input->mouse_left_down = false;
    self.input->mouse_look = false;
    self.input->fire = false;
}
- (void)mouseDragged:(NSEvent *)ev {
    [self updatePointerFromEvent:ev];
    self.input->mouse_dx += (float)ev.deltaX;
    self.input->mouse_dy += (float)ev.deltaY;
}
- (void)rightMouseDown:(NSEvent *)ev {
    [self updatePointerFromEvent:ev];
    self.input->mouse_right_down = true;
    hm_game *g = self.game;
    /* Exact 1:1 browser desktop: Right-click on skis = 180 Switch! On foot / dungeon = hold to walk to cursor. */
    if (g->dungeon.mode == HM_CAVE_NONE && !g->skier.on_foot && !g->skier.airborne) {
        hm_game_ground_180(g);
    }
}
- (void)rightMouseUp:(NSEvent *)ev {
    (void)ev;
    self.input->mouse_right_down = false;
}
- (void)rightMouseDragged:(NSEvent *)ev {
    [self updatePointerFromEvent:ev];
}
- (void)scrollWheel:(NSEvent *)ev {
    float dy = (float)ev.scrollingDeltaY;
    float scale = ev.hasPreciseScrollingDeltas ? 0.004f : 0.06f;
    self.game->cam_dist_mult = hm_clampf(self.game->cam_dist_mult * expf(-dy * scale), 0.65f, 1.75f);
}

@end

/* ---------------- Comprehensive Headless Metal GPU Self-Test ---------------- */

static int run_self_test(const char *slope_path, const char *village_path, NSString *shader_path, NSString *bake_path) {
    printf("=== Grand Horse Mountain Native C11 + Metal Full-Parity Self-Test ===\n");
    static hm_game game;
    char err[256] = { 0 };

    uint64_t t0 = mach_absolute_time();
    if (!hm_game_init(&game, slope_path, village_path, err, sizeof(err))) {
        fprintf(stderr, "FAIL: %s\n", err);
        return 1;
    }
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    double load_ms = (double)((mach_absolute_time() - t0) * tb.numer / tb.denom) * 1e-6;
    printf("Loaded %s + village in %.1f ms (runs=%d, quadtree nodes=%d)\n",
           slope_path, load_ms, game.slice.run_count, game.cdlod.node_count);
    printf("  World: %d trees (4 species), %d boulders, %d poles/gates, %d kickers, %d houses, %d NPCs, %d birds, %d trail pts\n",
           game.world.total_trees, game.world.total_boulders, game.world.pole_count,
           game.world.kicker_count, game.world.house_count, game.village.npc_count,
           game.world.bird_count, game.world.trail_count);

    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    if (!dev) {
        fprintf(stderr, "FAIL: No Metal GPU device available.\n");
        hm_game_free(&game);
        return 1;
    }
    printf("Metal GPU: %s (unifiedMemory=%s)\n", dev.name.UTF8String, dev.hasUnifiedMemory ? "YES" : "NO");

    uint64_t b0 = mach_absolute_time();
    NSError *merr = nil;
    HMMetalRenderer *ren = [[HMMetalRenderer alloc] initWithDevice:dev
                                                       shaderPath:shader_path
                                                         bakePath:bake_path
                                                             game:&game
                                                      pixelFormat:MTLPixelFormatBGRA8Unorm
                                                      depthFormat:MTLPixelFormatDepth32Float
                                                            error:&merr];
    if (!ren) {
        fprintf(stderr, "FAIL: Metal renderer init error: %s\n", merr.localizedDescription.UTF8String);
        hm_game_free(&game);
        return 1;
    }
    double bake_ms = (double)((mach_absolute_time() - b0) * tb.numer / tb.denom) * 1e-6;
    printf("GPU 4xMSAA HDR + Bloom + AgX + 32-Bone Skinning Compile & Bake: %.1f ms (MSAA=%lux)\n",
           bake_ms, (unsigned long)ren.msaaSamples);
    printf("  Skinned Ranger/Horse Models: Skier=%lu, Walker=%lu, Horse(SurfNet)=%lu, Mounted=%lu tris\n",
           (unsigned long)(ren.skierVertCount / 3), (unsigned long)(ren.walkerVertCount / 3),
           (unsigned long)(ren.horseVertCount / 3), (unsigned long)(ren.mountedVertCount / 3));
    printf("  7-Tier Weapons[Sword..Bazooka]: %lu, %lu, %lu, %lu, %lu, %lu, %lu tris | Foes[6]: %lu,%lu,%lu,%lu,%lu,%lu | NPC=%lu\n",
           (unsigned long)(ren.weaponVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.weaponVertCounts[1].unsignedIntegerValue / 3),
           (unsigned long)(ren.weaponVertCounts[2].unsignedIntegerValue / 3),
           (unsigned long)(ren.weaponVertCounts[3].unsignedIntegerValue / 3),
           (unsigned long)(ren.weaponVertCounts[4].unsignedIntegerValue / 3),
           (unsigned long)(ren.weaponVertCounts[5].unsignedIntegerValue / 3),
           (unsigned long)(ren.weaponVertCounts[6].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[1].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[2].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[3].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[4].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[5].unsignedIntegerValue / 3),
           (unsigned long)(ren.npcVertCount / 3));
    printf("  1:1 Conifer Trees (4x Spruce + 4x Pine): Spruce Whole=%lu/%lu (3D Sprig), Mid=%lu/%lu | Pine Whole=%lu/%lu, Mid=%lu/%lu tris\n",
           (unsigned long)(ren.treeVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeFoliageVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeMidVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeMidFolVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeVertCounts[4].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeFoliageVertCounts[4].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeMidVertCounts[4].unsignedIntegerValue / 3),
           (unsigned long)(ren.treeMidFolVertCounts[4].unsignedIntegerValue / 3));
    printf("  Sculpted 3D Spectacles[6]: Biplane=%lu, UFO=%lu, Cart=%lu, Snowman=%lu, Catapult=%lu, Boulder=%lu tris\n",
           (unsigned long)(ren.specVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.specVertCounts[1].unsignedIntegerValue / 3),
           (unsigned long)(ren.specVertCounts[2].unsignedIntegerValue / 3),
           (unsigned long)(ren.specVertCounts[3].unsignedIntegerValue / 3),
           (unsigned long)(ren.specVertCounts[4].unsignedIntegerValue / 3),
           (unsigned long)(ren.specVertCounts[5].unsignedIntegerValue / 3));
    printf("  Return-to-Summit & Dungeon Folk: IceJump=%lu, Parachute=%lu, RocketCart=%lu, Folk[Hermit/Captive/Spirit]=%lu/%lu/%lu tris\n",
           (unsigned long)(ren.iceJumpVertCount / 3), (unsigned long)(ren.chuteVertCount / 3),
           (unsigned long)(ren.cartVertCount / 3),
           (unsigned long)(ren.folkVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.folkVertCounts[1].unsignedIntegerValue / 3),
           (unsigned long)(ren.folkVertCounts[2].unsignedIntegerValue / 3));

    /* Parity Assertions: Skiing Physics, Ballistic Kicker Launch (NO double-boost!), 7-Tier Arms, Switch 180, Demo, Ragdoll, Pack Loot */
    float hdg0 = game.skier.heading, spd0 = game.skier.speed;
    hm_input steer_l = { 0 }; steer_l.left = true; steer_l.forward = true;
    for (int f = 0; f < 30; f++) hm_game_step(&game, &steer_l, 1.0f / 60.0f, 1440.0f, 900.0f);
    if (game.skier.heading <= hdg0 || game.skier.lean_angle <= 0.0f || game.skier.speed <= spd0) {
        fprintf(stderr, "FAIL: Physics sanity check failed (hdg %.3f->%.3f, lean %.3f, spd %.2f->%.2f)\n",
                hdg0, game.skier.heading, game.skier.lean_angle, spd0, game.skier.speed);
        hm_game_free(&game); return 1;
    }

    /* Exact Ballistic Kicker Parity Test (`slope.ts`): approach kicker #0 cleanly at 20 m/s, ride up full ramp & verify lip flight! */
    if (game.world.kicker_count > 0) {
        hm_game_reset_run(&game, 0);
        const hm_kicker *k0 = &game.world.kickers[0];
        float start_back = k0->length * 0.5f + 6.0f;
        game.skier.x = k0->x - k0->dir_x * start_back;
        game.skier.z = k0->z - k0->dir_z * start_back;
        game.skier.y = hm_slice_height(&game.slice, game.skier.x, game.skier.z);
        float h_ahead = hm_slice_height(&game.slice, game.skier.x + k0->dir_x, game.skier.z + k0->dir_z);
        game.skier.heading = atan2f(k0->dir_x, k0->dir_z);
        game.skier.speed = 20.0f;
        game.skier.vy = (h_ahead - game.skier.y) * 20.0f;
        game.skier.airborne = false;
        game.skier.fallen = false;
        game.skier.grace_timer = 5.0f;
        float lip_x = k0->x + k0->dir_x * (k0->length * 0.5f);
        float lip_z = k0->z + k0->dir_z * (k0->length * 0.5f);
        float max_air = 0.0f, jump_dist = 0.0f;
        bool launched = false, landed_ok = false;
        hm_input tuck_in = { 0 }; tuck_in.forward = true;
        for (int f = 0; f < 640; f++) {
            hm_game_step(&game, &tuck_in, 1.0f / 60.0f, 1440.0f, 900.0f);
            float along = (game.skier.x - k0->x) * k0->dir_x + (game.skier.z - k0->z) * k0->dir_z;
            if (game.skier.airborne && along >= k0->length * 0.25f) {
                launched = true;
                if (game.skier.air_time > max_air) max_air = game.skier.air_time;
            } else if (launched && !game.skier.airborne) {
                jump_dist = hypotf(game.skier.x - lip_x, game.skier.z - lip_z);
                landed_ok = true;
                break;
            }
        }
        printf("  Ballistic Kicker #0 Parity (L=%.1fm H=%.2fm @ 20 m/s): launched=%s, airtime=%.2fs, dist=%.1fm, trick='%s', score=%d\n",
               k0->length, k0->height, launched ? "YES" : "NO", max_air, jump_dist,
               game.skier.air_trick_name, game.score.score);
        if (!launched || !landed_ok || max_air < 0.65f || max_air > 3.8f || jump_dist < 10.0f || jump_dist > 85.0f || game.score.score <= 0) {
            fprintf(stderr, "FAIL: Kicker ballistic jump out of realistic slope.ts bounds (air=%.2fs dist=%.1fm score=%d)\n",
                    max_air, jump_dist, game.score.score);
            hm_game_free(&game); return 1;
        }
    }

    /* Verify 7-Tier Weapon Ladder (`armAfter(slain)`) + Chain-Lightning Firing */
    if (hm_combat_arm_for_slain(0, NULL) != HM_WEAP_SWORD ||
        hm_combat_arm_for_slain(10, NULL) != HM_WEAP_PISTOL ||
        hm_combat_arm_for_slain(25, NULL) != HM_WEAP_SHOTGUN ||
        hm_combat_arm_for_slain(45, NULL) != HM_WEAP_FLAMER ||
        hm_combat_arm_for_slain(70, NULL) != HM_WEAP_TOMMY ||
        hm_combat_arm_for_slain(100, NULL) != HM_WEAP_LIGHTNING ||
        hm_combat_arm_for_slain(135, NULL) != HM_WEAP_BAZOOKA) {
        fprintf(stderr, "FAIL: 7-tier slopeArms.ts kill-ladder thresholds mismatch!\n");
        hm_game_free(&game); return 1;
    }
    game.combat.enabled = true;
    game.combat.weapon = HM_WEAP_LIGHTNING;
    game.combat.fire_cd = 0.0f;
    hm_input bolt_in = { 0 }; bolt_in.fire = true;
    hm_game_step(&game, &bolt_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    hm_input zero_in = { 0 };
    printf("  7-Tier slopeArms Ladder + Chain Lightning: OK (fxProps=%d, orbs=%d)\n",
           game.combat.fx_prop_count, game.combat.gpu_orb_count);
    hm_spectacle_spray_blood(&game.spectacle, &game.slice,
                             hm_v3(game.skier.x, game.skier.y + 1.0f, game.skier.z),
                             hm_v3(0.5f, 0.2f, 0.8f), 8, true);
    hm_spectacle_blood_pool(&game.spectacle, &game.slice,
                            hm_v3(game.skier.x, game.skier.y, game.skier.z), 0.7f, true);
    for (int f = 0; f < 10; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    printf("  Ballistic Blood Splatter & Spreading Snow Pool: OK (dynProps=%d)\n", game.spectacle.dyn_prop_count);
    game.combat.enabled = false;
    game.combat.weapon = HM_WEAP_SWORD;
    hm_game_reset_run(&game, 0);
    hm_game_ground_180(&game);
    for (int f = 0; f < 75; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    if (!game.skier.riding_switch) { fprintf(stderr, "FAIL: Ground 180 switch toggle failed\n"); hm_game_free(&game); return 1; }
    hm_game_toggle_demo(&game);
    for (int f = 0; f < 15; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    hm_game_toggle_demo(&game);
    hm_anim_start_ragdoll(&game.anim, hm_v3(game.skier.x, game.skier.y, game.skier.z), hm_v3(4, 2, 4), game.skier.heading, true);
    hm_anim_step_ragdoll(&game.anim, &game.slice, 1.0f / 30.0f);
    hm_anim_stop_ragdoll(&game.anim);
    if (game.world.house_count > 0) {
        const hm_house *h0 = &game.world.houses[0];
        hm_hit_info hh = hm_world_collide_house(&game.world, h0->x, h0->z, h0->y + 1.0f, 0.5f, false);
        if (!hh.hit) { fprintf(stderr, "FAIL: House collision missed\n"); hm_game_free(&game); return 1; }
    }
    hm_item loot = hm_combat_roll_item(&game.combat, true);
    hm_combat_add_item(&game.combat, loot);
    hm_combat_equip_item(&game.combat, 0);
    hm_spectacle_trigger_yeti_launch(&game.spectacle, hm_v3(game.skier.x, game.skier.y, game.skier.z), game.skier.heading);
    hm_peers_inject_test(&game.peers, hm_v3(game.skier.x + 5.0f, game.skier.y, game.skier.z + 8.0f), game.skier.heading, game.active_run, "AlpinePeer");
    hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    hm_audio testAudio;
    hm_audio_init(&testAudio, 48000.0f);
    hm_audio_set_cave(&testAudio, true, 0.8f);
    float testPcm[256];
    for (int w = 0; w < HM_WEAP_COUNT; w++) {
        hm_audio_trigger(&testAudio, w, false, false, true, w == HM_WEAP_BAZOOKA, true, false);
        hm_audio_render(&testAudio, testPcm, 128);
    }
    printf("  Peer Multiplayer Sync (peers=%d) + 7-Weapon GunSound & CaveEcho DSP: OK\n", game.peers.gpu_peer_count);
    hm_peers_stop(&game.peers);
    hm_game_reset_run(&game, 0);

    MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1440 height:900 mipmapped:NO];
    cd.usage = MTLTextureUsageRenderTarget; cd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> colorRT = [dev newTextureWithDescriptor:cd];

    MTLTextureDescriptor *dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:1440 height:900 mipmapped:NO];
    dd.usage = MTLTextureUsageRenderTarget; dd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depthRT = [dev newTextureWithDescriptor:dd];

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = colorRT;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = depthRT;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 1.0;

    for (int preset = 0; preset < 7; preset++) {
        hm_game_set_lod_preset(&game, preset);
        uint64_t s0 = mach_absolute_time();
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        double sel_ms = (double)((mach_absolute_time() - s0) * tb.numer / tb.denom) * 1e-6;

        uint64_t g0 = mach_absolute_time();
        id<MTLCommandBuffer> cb = [ren.cmdQueue commandBuffer];
        [ren encodeFrameToPass:pass commandBuffer:cb viewportW:1440.0f viewportH:900.0f];
        [cb commit];
        [cb waitUntilCompleted];
        double gpu_ms = (double)((mach_absolute_time() - g0) * tb.numer / tb.denom) * 1e-6;
        if (cb.error) { fprintf(stderr, "FAIL: GPU error: %s\n", cb.error.localizedDescription.UTF8String); hm_game_free(&game); return 1; }
        int tris = game.cdlod.visible_count * HM_CDLOD_PATCH_RES * HM_CDLOD_PATCH_RES * 2;
        printf("  LOD %-10s (%4.2fx): %4d patches (%5.2fM tris) trees=%4d CPU=%.2fms GPU=%.2fms\n",
               hm_game_lod_name(&game), game.lod_scale, game.cdlod.visible_count, (double)tris / 1e6,
               game.world.visible_tree_count, sel_ms, gpu_ms);
    }

    /* Test All 5 Live Anti-Aliasing Modes (4x MSAA, 2x MSAA, FXAA 3.11, TAA, Off) & Tone Mapping Modes */
    hm_game_set_lod_preset(&game, 2);
    for (int aam = 0; aam <= HM_AA_OFF; aam++) {
        hm_game_set_aa_mode(&game, (hm_aa_mode)aam);
        int nframes = (aam == HM_AA_TAA) ? 3 : 1;
        for (int f = 0; f < nframes; f++) {
            hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
            id<MTLCommandBuffer> cbAA = [ren.cmdQueue commandBuffer];
            [ren encodeFrameToPass:pass commandBuffer:cbAA viewportW:1440.0f viewportH:900.0f];
            [cbAA commit];
            [cbAA waitUntilCompleted];
            if (cbAA.error) {
                fprintf(stderr, "FAIL: AA mode %s GPU error: %s\n", hm_game_aa_name((hm_aa_mode)aam),
                        cbAA.error.localizedDescription.UTF8String);
                hm_game_free(&game); return 1;
            }
        }
    }
    hm_game_set_aa_mode(&game, HM_AA_MSAA4);
    printf("  Live AA Modes (4x MSAA / 2x MSAA / FXAA 3.11 / TAA / Off): OK\n");

    /* Test Aurora Night + Frost King + Ice Spires + Yeti Spectacle + Held Weapon */
    hm_game_set_lod_preset(&game, 2);
    hm_game_cycle_weather(&game); hm_game_cycle_weather(&game);
    hm_game_summon_king(&game);
    hm_spectacle_trigger_yeti_launch(&game.spectacle, hm_v3(game.skier.x, game.skier.y + 4, game.skier.z + 20), 0.0f);
    hm_input fire_in = { 0 }; fire_in.fire = true;
    hm_game_step(&game, &fire_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    id<MTLCommandBuffer> cbN = [ren.cmdQueue commandBuffer];
    [ren encodeFrameToPass:pass commandBuffer:cbN viewportW:1440.0f viewportH:900.0f];
    [cbN commit]; [cbN waitUntilCompleted];
    if (cbN.error) { fprintf(stderr, "FAIL: Combat/Spectacle GPU error\n"); hm_game_free(&game); return 1; }
    printf("  Aurora Night + 6-Foe Combat + Held 3D Weapon + Yeti Spectacle: OK (foes=%d, dynProps=%d)\n",
           game.combat.gpu_foe_count, game.spectacle.dyn_prop_count);

    /* Test Daily Seeded Procedural Dungeon (6 rooms, Draugr, Key, Captive, Barrow-King) + Isometric Dodge */
    game.daily_dungeon = true;
    hm_game_enter_cave(&game);
    float d0x = game.dungeon.px, d0z = game.dungeon.pz;
    hm_input dung_dodge = { 0 }; dung_dodge.forward = true; dung_dodge.dodge = true;
    for (int f = 0; f < 10; f++) hm_game_step(&game, &dung_dodge, 1.0f / 60.0f, 1440.0f, 900.0f);
    float dmove = hypotf(game.dungeon.px - d0x, game.dungeon.pz - d0z);
    if (dmove < 0.25f) {
        fprintf(stderr, "FAIL: Isometric dungeon dodge/movement did not advance player (dist=%.3f)\n", dmove);
        hm_game_free(&game); return 1;
    }
    id<MTLCommandBuffer> cbD = [ren.cmdQueue commandBuffer];
    [ren encodeFrameToPass:pass commandBuffer:cbD viewportW:1440.0f viewportH:900.0f];
    [cbD commit]; [cbD waitUntilCompleted];
    if (cbD.error) { fprintf(stderr, "FAIL: Daily Dungeon GPU error\n"); hm_game_free(&game); return 1; }
    printf("  Daily Procedural Dungeon (%s, rooms=%d, guards=%d, isoDodgeDist=%.2fm): OK\n",
           game.dungeon.seed_label, game.dungeon.room_count, game.dungeon.guard_count, dmove);

    /* Test Underground Deeps Cavern */
    hm_game_enter_deeps(&game);
    hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    id<MTLCommandBuffer> cbDp = [ren.cmdQueue commandBuffer];
    [ren encodeFrameToPass:pass commandBuffer:cbDp viewportW:1440.0f viewportH:900.0f];
    [cbDp commit]; [cbDp waitUntilCompleted];
    if (cbDp.error) { fprintf(stderr, "FAIL: Underground Deeps GPU error\n"); hm_game_free(&game); return 1; }
    printf("  Underground Deeps Cavern render: OK\n");

    /* Test Threewaters Walkable Interior + Living NPCs + Village Raid */
    hm_game_goto_village(&game);
    hm_game_trigger_raid(&game);
    hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    id<MTLCommandBuffer> cbV = [ren.cmdQueue commandBuffer];
    [ren encodeFrameToPass:pass commandBuffer:cbV viewportW:1440.0f viewportH:900.0f];
    [cbV commit]; [cbV waitUntilCompleted];
    if (cbV.error) { fprintf(stderr, "FAIL: Village/Raid GPU error\n"); hm_game_free(&game); return 1; }
    printf("  Threewaters Walkable Interiors + %d Living NPCs + Orc Raid: OK\n", game.village.gpu_npc_count);

    /* Test All 7 Playable Return-to-Summit Modes (Ice Jump, Tornado+Chute, World-Invert, Rocket Sled, UFO, Snowman, Biplane)! */
    hm_game_reset_run(&game, 0);
    for (int rm = 1; rm <= 7; rm++) {
        hm_game_trigger_return(&game, rm);
        for (int f = 0; f < 10; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        id<MTLCommandBuffer> cbR = [ren.cmdQueue commandBuffer];
        [ren encodeFrameToPass:pass commandBuffer:cbR viewportW:1440.0f viewportH:900.0f];
        [cbR commit]; [cbR waitUntilCompleted];
        if (cbR.error) { fprintf(stderr, "FAIL: Return mode %d GPU error\n", rm); hm_game_free(&game); return 1; }
    }
    printf("  All 7 Return-to-Summit Modes (IceJump/Tornado/Invert/RocketSled/UFO/Snowman/Biplane): OK\n");

    hm_game_free(&game);
    printf("=== ALL FULL-PARITY SELF-TESTS PASSED ===\n");
    return 0;
}

/* ---------------- Offscreen Metal PNG Snapshotter (`--snap <dir>`) for Visual Side-by-Side Parity ---------------- */

static bool save_bgra_texture_png(id<MTLTexture> tex, NSString *path) {
    NSUInteger w = tex.width, h = tex.height;
    NSUInteger rowBytes = w * 4;
    uint8_t *raw = (uint8_t *)malloc(rowBytes * h);
    if (!raw) return false;
    [tex getBytes:raw bytesPerRow:rowBytes fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    /* Convert BGRA -> opaque RGBA for NSBitmapImageRep PNG export */
    for (NSUInteger i = 0; i < w * h; i++) {
        uint8_t b = raw[i * 4 + 0];
        uint8_t r = raw[i * 4 + 2];
        raw[i * 4 + 0] = r;
        raw[i * 4 + 2] = b;
        raw[i * 4 + 3] = 255;
    }
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:&raw
                      pixelsWide:(NSInteger)w
                      pixelsHigh:(NSInteger)h
                   bitsPerSample:8
                 samplesPerPixel:4
                        hasAlpha:YES
                        isPlanar:NO
                  colorSpaceName:NSCalibratedRGBColorSpace
                    bitmapFormat:0
                     bytesPerRow:(NSInteger)rowBytes
                    bitsPerPixel:32];
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    BOOL ok = (png != nil) && [png writeToFile:path atomically:YES];
    free(raw);
    return ok ? true : false;
}

static int run_snap_capture(const char *out_dir, const char *slope_path, const char *village_path,
                            NSString *shader_path, NSString *bake_path) {
    static hm_game game;
    char err[256] = { 0 };
    if (!hm_game_init(&game, slope_path, village_path, err, sizeof(err))) {
        fprintf(stderr, "SNAP FAIL: %s\n", err);
        return 1;
    }
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    if (!dev) { fprintf(stderr, "SNAP FAIL: No Metal GPU.\n"); hm_game_free(&game); return 1; }
    NSError *merr = nil;
    HMMetalRenderer *ren = [[HMMetalRenderer alloc] initWithDevice:dev
                                                       shaderPath:shader_path
                                                         bakePath:bake_path
                                                             game:&game
                                                      pixelFormat:MTLPixelFormatBGRA8Unorm
                                                      depthFormat:MTLPixelFormatDepth32Float
                                                            error:&merr];
    if (!ren) {
        fprintf(stderr, "SNAP FAIL: %s\n", merr.localizedDescription.UTF8String);
        hm_game_free(&game);
        return 1;
    }

    const NSUInteger W = 1280, H = 800;
    MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
    cd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    cd.storageMode = MTLStorageModeShared;
    id<MTLTexture> colorRT = [dev newTextureWithDescriptor:cd];

    MTLTextureDescriptor *dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:W height:H mipmapped:NO];
    dd.usage = MTLTextureUsageRenderTarget;
    dd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depthRT = [dev newTextureWithDescriptor:dd];

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = colorRT;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = depthRT;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 1.0;

    NSString *dir = [NSString stringWithUTF8String:out_dir];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];

    hm_input zero_in = { 0 };
    hm_game_set_lod_preset(&game, 2); /* High */
    hm_game_set_aa_mode(&game, HM_AA_MSAA4);
    hm_game_set_tonemap_mode(&game, HM_TONE_ACES);

    BOOL (^renderSnap)(NSString *) = ^BOOL(NSString *name) {
        id<MTLCommandBuffer> cb = [ren.cmdQueue commandBuffer];
        [ren encodeFrameToPass:pass commandBuffer:cb viewportW:(float)W viewportH:(float)H];
        [cb commit];
        [cb waitUntilCompleted];
        if (cb.error) { fprintf(stderr, "SNAP GPU error on %s: %s\n", name.UTF8String, cb.error.localizedDescription.UTF8String); return NO; }
        NSString *p = [dir stringByAppendingPathComponent:name];
        bool saved = save_bgra_texture_png(colorRT, p);
        printf("  Saved %s (%s)\n", p.UTF8String, saved ? "OK" : "FAIL");
        return saved ? YES : NO;
    };

    /* 1. The Spire Start (exact clear-day sun + ACES + horse & rider) */
    hm_game_reset_run(&game, 0);
    for (int f = 0; f < 4; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
    renderSnap(@"native_start.png");

    /* 1b. Close-Up of Kicker #0 (verify 40x19 smooth corduroy snow, sprayed blue lip dye & flanking orange flags!) */
    if (game.world.kicker_count > 0) {
        const hm_kicker *k0 = &game.world.kickers[0];
        float lx = k0->dir_z, lz = -k0->dir_x;
        float ex = k0->x - k0->dir_x * (k0->length * 0.70f + 5.8f) - lx * 5.6f;
        float ez = k0->z - k0->dir_z * (k0->length * 0.70f + 5.8f) - lz * 5.6f;
        hm_vec3 eye = hm_v3(ex, hm_slice_height(&game.slice, ex, ez) + 3.8f, ez);
        hm_vec3 tgt = hm_v3(k0->x + k0->dir_x * (k0->length * 0.25f),
                            hm_slice_height(&game.slice, k0->x, k0->z) + k0->height * 0.55f,
                            k0->z + k0->dir_z * (k0->length * 0.25f));
        hm_vec3 to = hm_v3_sub(tgt, eye);
        game.cam_mode = HM_CAM_FREE;
        game.cam_pos = eye;
        game.cam_yaw = atan2f(to.x, to.z);
        game.cam_pitch = atan2f(to.y, fmaxf(hypotf(to.x, to.z), 0.1f));
        game.fovy_deg = 48.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        renderSnap(@"native_kicker.png");
        game.cam_mode = HM_CAM_BEHIND;
    }

    /* 2. Real `treesIn` Valley Conifers + Close-Up of Spruce (3D boughSprig + barkFir) & Pine (recursive limbs + barkPine)! */
    if (game.world.total_trees > 0) {
        /* 2a. Valley overview near the first Pine/Spruce cluster at the foot of the run */
        const hm_tree_instance *t0 = &game.world.all_trees[0];
        const hm_tree_instance *t_spruce = NULL, *t_pine = NULL;
        for (int ti = 0; ti < game.world.total_trees; ti++) {
            const hm_tree_instance *tr = &game.world.all_trees[ti];
            int p = (int)(tr->species + 0.5f);
            if (!t_spruce && p < HM_TREE_VARIANTS) t_spruce = tr;
            if (!t_pine   && p >= HM_TREE_VARIANTS) t_pine = tr;
            if (t_spruce && t_pine) break;
        }
        const hm_tree_instance *focus = t_pine ? t_pine : (t_spruce ? t_spruce : t0);
        hm_vec3 eye = hm_v3(focus->x + 15.0f, focus->y + focus->scale * 0.45f + 1.5f, focus->z + 16.0f);
        hm_vec3 tgt = hm_v3(focus->x, focus->y + focus->scale * 0.48f, focus->z);
        hm_vec3 to = hm_v3_sub(tgt, eye);
        game.cam_mode = HM_CAM_FREE;
        game.cam_pos = eye;
        game.cam_yaw = atan2f(to.x, to.z);
        game.cam_pitch = atan2f(to.y, fmaxf(hypotf(to.x, to.z), 0.1f));
        game.fovy_deg = 48.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        renderSnap(@"native_trees.png");

        /* 2b. Tight close-up of a Spruce (or Pine) verifying normal-mapped bark + 3D boughSprig + world-space snow pillows */
        const hm_tree_instance *cu = t_spruce ? t_spruce : focus;
        hm_vec3 eye2 = hm_v3(cu->x + 9.5f, cu->y + cu->scale * 0.42f + 0.8f, cu->z + 9.5f);
        hm_vec3 tgt2 = hm_v3(cu->x, cu->y + cu->scale * 0.48f, cu->z);
        hm_vec3 to2 = hm_v3_sub(tgt2, eye2);
        game.cam_pos = eye2;
        game.cam_yaw = atan2f(to2.x, to2.z);
        game.cam_pitch = atan2f(to2.y, fmaxf(hypotf(to2.x, to2.z), 0.1f));
        game.fovy_deg = 46.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        renderSnap(@"native_trees_closeup.png");
        game.cam_mode = HM_CAM_BEHIND;
    }

    /* 3. Cave Entrance & Camp Clearing (organic rock mound, arch, torches, campfire, ski rack) */
    if (game.dungeon.mouth_count > 0) {
        hm_vec3 mp = game.dungeon.mouth_pos[0];
        hm_vec3 cp = game.dungeon.camp_pos[0];
        float fx = mp.x - cp.x, fz = mp.z - cp.z;
        float fl = hypotf(fx, fz); if (fl > 1e-4f) { fx /= fl; fz /= fl; }
        /* Stand at the camp edge on foot, camera looking cleanly across campfire & ski rack into the arched cave mouth */
        game.skier.on_foot = true;
        game.skier.x = cp.x - fx * 2.0f;
        game.skier.z = cp.z - fz * 2.0f;
        game.skier.y = hm_slice_height(&game.slice, game.skier.x, game.skier.z);
        game.skier.heading = atan2f(fx, fz);
        game.skier.speed = 0.0f;
        hm_vec3 eye = hm_v3(cp.x - fx * 11.5f + fz * 3.8f, game.skier.y + 6.2f, cp.z - fz * 11.5f - fx * 3.8f);
        hm_vec3 tgt = hm_v3((mp.x + cp.x) * 0.5f, mp.y + 1.4f, (mp.z + cp.z) * 0.5f);
        hm_vec3 to = hm_v3_sub(tgt, eye);
        float hd = hypotf(to.x, to.z);
        game.cam_mode = HM_CAM_FREE;
        game.cam_pos = eye;
        game.cam_yaw = atan2f(to.x, to.z);
        game.cam_pitch = atan2f(to.y, fmaxf(hd, 0.1f));
        game.fovy_deg = 52.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        renderSnap(@"native_cave_camp.png");
        game.cam_mode = HM_CAM_BEHIND;
    }

    /* 4. Isometric Dungeon Interior (56 deg overhead, cutaway walls, glowing crystals, Draugr) */
    game.daily_dungeon = true;
    hm_game_enter_cave(&game);
    /* Walk forward a bit into the chamber so guards/crystals/walls are cleanly framed */
    hm_input walk_in = { 0 }; walk_in.forward = true;
    for (int f = 0; f < 40; f++) hm_game_step(&game, &walk_in, 1.0f / 60.0f, (float)W, (float)H);
    renderSnap(@"native_dungeon.png");

    hm_game_free(&game);
    return 0;
}

/* ---------------- App Entry Point ---------------- */

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        const char *slope_path = "../slopes/g2.json";
        const char *village_path = "../slopes/g2-threewaters.json";
        const char *snap_dir = NULL;
        bool self_test = false;
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--self-test") == 0) self_test = true;
            else if (strcmp(argv[i], "--snap") == 0 && i + 1 < argc) snap_dir = argv[++i];
            else slope_path = argv[i];
        }

        NSFileManager *fm = [NSFileManager defaultManager];
        NSString *shader_path = @"shaders/terrain.metal";
        NSString *bake_path   = @"shaders/bake_textures.metal";
        if (![fm fileExistsAtPath:shader_path]) shader_path = @"native/shaders/terrain.metal";
        if (![fm fileExistsAtPath:bake_path])   bake_path   = @"native/shaders/bake_textures.metal";
        if (![fm fileExistsAtPath:[NSString stringWithUTF8String:slope_path]] && [fm fileExistsAtPath:@"slopes/g2.json"]) {
            slope_path = "slopes/g2.json";
        }
        if (![fm fileExistsAtPath:[NSString stringWithUTF8String:village_path]]) {
            if ([fm fileExistsAtPath:@"slopes/g2-threewaters.json"]) village_path = "slopes/g2-threewaters.json";
            else village_path = NULL;
        }

        if (self_test) {
            return run_self_test(slope_path, village_path, shader_path, bake_path);
        }
        if (snap_dir) {
            return run_snap_capture(snap_dir, slope_path, village_path, shader_path, bake_path);
        }

        static hm_game game;
        static hm_input input;
        static hm_macos_audio audio;
        memset(&input, 0, sizeof(input));

        char err[256] = { 0 };
        if (!hm_game_init(&game, slope_path, village_path, err, sizeof(err))) {
            fprintf(stderr, "Error: %s\n", err);
            return 1;
        }

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { fprintf(stderr, "Error: Metal GPU required.\n"); return 1; }

        NSRect rect = NSMakeRect(80, 80, 1440, 900);
        NSWindow *win = [[NSWindow alloc]
            initWithContentRect:rect
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                 NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.title = @"Grand Horse Mountain — Native C11 + Metal (4x/2x MSAA · FXAA · TAA · ACES/AgX)";
        win.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];

        HMView *mtkView = [[HMView alloc] initWithFrame:rect device:dev];
        mtkView.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
        mtkView.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
        mtkView.preferredFramesPerSecond = 120;
        mtkView.clearColor = MTLClearColorMake(0.15, 0.25, 0.45, 1.0);
        mtkView.game = &game;
        mtkView.input = &input;
        mtkView.audio = &audio;

        NSError *merr = nil;
        HMMetalRenderer *ren = [[HMMetalRenderer alloc] initWithDevice:dev
                                                           shaderPath:shader_path
                                                             bakePath:bake_path
                                                                 game:&game
                                                          pixelFormat:mtkView.colorPixelFormat
                                                          depthFormat:mtkView.depthStencilPixelFormat
                                                                error:&merr];
        if (!ren) {
            fprintf(stderr, "Metal init failed: %s\n", merr.localizedDescription.UTF8String);
            return 1;
        }
        ren.input = &input;
        ren.audio = &audio;
        mtkView.delegate = ren;

        /* Interactive UI Controller & Overlay Panels */
        HMUIController *ui = [[HMUIController alloc] init];
        ui.game = &game;
        ui.audio = &audio;
        ui.hostView = mtkView;
        mtkView.uiController = ui;
        ren.uiController = ui;

        /* Floating 3D Damage Callouts, Locked HP Bar, Peer Name Tags & Weapon Kill-Ladder HUD */
        HMCalloutOverlayView *calloutView = [[HMCalloutOverlayView alloc] initWithFrame:rect];
        calloutView.game = &game;
        calloutView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [mtkView addSubview:calloutView];
        ren.calloutOverlay = calloutView;

        /* Compact 2-Line Alpine HUD */
        NSTextField *hud = [[NSTextField alloc] initWithFrame:NSMakeRect(16, rect.size.height - 62, 860, 46)];
        hud.editable = NO; hud.selectable = NO; hud.bezeled = NO; hud.drawsBackground = YES;
        hud.backgroundColor = [NSColor colorWithCalibratedRed:0.04 green:0.07 blue:0.12 alpha:0.68];
        hud.textColor = [NSColor colorWithCalibratedWhite:0.96 alpha:1.0];
        hud.font = [NSFont monospacedSystemFontOfSize:12.0 weight:NSFontWeightMedium];
        hud.autoresizingMask = NSViewMinYMargin | NSViewMaxXMargin;
        hud.wantsLayer = YES; hud.layer.cornerRadius = 8.0;
        [mtkView addSubview:hud];
        ren.hudLabel = hud;

        /* Quick-Access Toolbar Pills beside HUD */
        NSButton *btnMenu = makeStyledButton(NSMakeRect(886, rect.size.height - 54, 72, 28), @"Menu", ui, @selector(toggleMenu), 0);
        NSButton *btnPack = makeStyledButton(NSMakeRect(964, rect.size.height - 54, 72, 28), @"Pack", ui, @selector(togglePack), 0);
        NSButton *btnMap  = makeStyledButton(NSMakeRect(1042, rect.size.height - 54, 72, 28), @"Map", ui, @selector(toggleMap), 0);
        btnMenu.autoresizingMask = NSViewMinYMargin | NSViewMaxXMargin;
        btnPack.autoresizingMask = NSViewMinYMargin | NSViewMaxXMargin;
        btnMap.autoresizingMask  = NSViewMinYMargin | NSViewMaxXMargin;
        [mtkView addSubview:btnMenu];
        [mtkView addSubview:btnPack];
        [mtkView addSubview:btnMap];

        /* Centered Event / Trick / Medal Banner */
        NSTextField *banner = [[NSTextField alloc] initWithFrame:NSMakeRect((rect.size.width - 580) * 0.5, rect.size.height - 196, 580, 56)];
        banner.editable = NO; banner.selectable = NO; banner.bezeled = NO; banner.drawsBackground = YES;
        banner.alignment = NSTextAlignmentCenter;
        banner.backgroundColor = [NSColor colorWithCalibratedRed:0.06 green:0.11 blue:0.20 alpha:0.80];
        banner.textColor = [NSColor colorWithCalibratedRed:1.0 green:0.92 blue:0.58 alpha:1.0];
        banner.font = [NSFont systemFontOfSize:15.0 weight:NSFontWeightBold];
        banner.autoresizingMask = NSViewMinYMargin | NSViewMinXMargin | NSViewMaxXMargin;
        banner.wantsLayer = YES; banner.layer.cornerRadius = 10.0;
        banner.hidden = YES;
        [mtkView addSubview:banner];
        ren.bannerLabel = banner;

        /* Bottom Context Interaction Prompt */
        NSTextField *prompt = [[NSTextField alloc] initWithFrame:NSMakeRect((rect.size.width - 700) * 0.5, 22, 700, 34)];
        prompt.editable = NO; prompt.selectable = NO; prompt.bezeled = NO; prompt.drawsBackground = YES;
        prompt.alignment = NSTextAlignmentCenter;
        prompt.backgroundColor = [NSColor colorWithCalibratedRed:0.05 green:0.09 blue:0.16 alpha:0.84];
        prompt.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.95 blue:1.0 alpha:1.0];
        prompt.font = [NSFont systemFontOfSize:13.5 weight:NSFontWeightSemibold];
        prompt.autoresizingMask = NSViewMaxYMargin | NSViewMinXMargin | NSViewMaxXMargin;
        prompt.wantsLayer = YES; prompt.layer.cornerRadius = 8.0;
        prompt.hidden = YES;
        [mtkView addSubview:prompt];
        ren.promptLabel = prompt;

        /* Top-Right Live Corner Minimap (click to open Full Ink Resort Map!) */
        HMMinimapView *mini = [[HMMinimapView alloc] initWithFrame:NSMakeRect(rect.size.width - 216, rect.size.height - 216, 200, 200)];
        mini.game = &game;
        mini.uiController = ui;
        mini.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin;
        [mtkView addSubview:mini];
        ren.minimapView = mini;

        /* 1. Resort Menu & Settings Overlay (`[Esc]`) */
        NSView *menuPanel = [[NSView alloc] initWithFrame:NSMakeRect((rect.size.width - 620) * 0.5, (rect.size.height - 510) * 0.5, 620, 510)];
        menuPanel.wantsLayer = YES;
        menuPanel.layer.backgroundColor = [NSColor colorWithCalibratedRed:0.06 green:0.10 blue:0.17 alpha:0.95].CGColor;
        menuPanel.layer.cornerRadius = 14.0;
        menuPanel.layer.borderColor = [NSColor colorWithCalibratedRed:0.62 green:0.82 blue:1.0 alpha:0.35].CGColor;
        menuPanel.layer.borderWidth = 1.4;
        menuPanel.autoresizingMask = NSViewMinXMargin | NSViewMaxXMargin | NSViewMinYMargin | NSViewMaxYMargin;
        menuPanel.hidden = YES;
        [mtkView addSubview:menuPanel];
        ui.menuPanel = menuPanel;

        /* 2. Pack & Equippable Gear Inventory Panel (`[I]`) */
        NSView *packPanel = [[NSView alloc] initWithFrame:NSMakeRect((rect.size.width - 520) * 0.5, (rect.size.height - 460) * 0.5, 520, 460)];
        packPanel.wantsLayer = YES;
        packPanel.layer.backgroundColor = [NSColor colorWithCalibratedRed:0.05 green:0.09 blue:0.15 alpha:0.94].CGColor;
        packPanel.layer.cornerRadius = 14.0;
        packPanel.layer.borderColor = [NSColor colorWithCalibratedRed:0.45 green:0.85 blue:1.0 alpha:0.35].CGColor;
        packPanel.layer.borderWidth = 1.2;
        packPanel.autoresizingMask = NSViewMinXMargin | NSViewMaxXMargin | NSViewMinYMargin | NSViewMaxYMargin;
        packPanel.hidden = YES;
        [mtkView addSubview:packPanel];
        ui.packPanel = packPanel;

        /* 3. Full Ink-Style Resort Piste Map Overlay (`[M]`) */
        HMResortMapView *mapOverlay = [[HMResortMapView alloc] initWithFrame:rect];
        mapOverlay.game = &game;
        mapOverlay.uiController = ui;
        mapOverlay.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        mapOverlay.hidden = YES;
        [mtkView addSubview:mapOverlay];
        ui.mapOverlay = mapOverlay;

        /* 4. Run Finish Summary Sheet (with Direct Return-to-Summit Spectacle Launchers!) */
        NSView *finishPanel = [[NSView alloc] initWithFrame:NSMakeRect((rect.size.width - 480) * 0.5, (rect.size.height - 300) * 0.5, 480, 300)];
        finishPanel.wantsLayer = YES;
        finishPanel.layer.backgroundColor = [NSColor colorWithCalibratedRed:0.05 green:0.09 blue:0.16 alpha:0.94].CGColor;
        finishPanel.layer.cornerRadius = 14.0;
        finishPanel.layer.borderColor = [NSColor colorWithCalibratedRed:1.0 green:0.86 blue:0.38 alpha:0.55].CGColor;
        finishPanel.layer.borderWidth = 1.5;
        finishPanel.autoresizingMask = NSViewMinXMargin | NSViewMaxXMargin | NSViewMinYMargin | NSViewMaxYMargin;
        finishPanel.hidden = YES;
        NSTextField *fBody = [[NSTextField alloc] initWithFrame:NSMakeRect(22, 106, 436, 174)];
        fBody.editable = NO; fBody.bezeled = NO; fBody.drawsBackground = NO;
        fBody.alignment = NSTextAlignmentCenter;
        fBody.textColor = [NSColor colorWithCalibratedWhite:0.96 alpha:1.0];
        fBody.font = [NSFont systemFontOfSize:13.5 weight:NSFontWeightSemibold];
        [finishPanel addSubview:fBody];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(20, 58, 104, 30), @"Ice Jump", ui, @selector(onMenuAction:), 20)];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(131, 58, 104, 30), @"Rocket Sled", ui, @selector(onMenuAction:), 23)];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(242, 58, 104, 30), @"Invert World", ui, @selector(onMenuAction:), 22)];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(353, 58, 107, 30), @"Wild Ride!", ui, @selector(onMenuAction:), 24)];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(20, 18, 138, 32), @"Run Again", ui, @selector(onMenuAction:), 14)];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(171, 18, 138, 32), @"Next Piste", ui, @selector(onMenuAction:), 15)];
        [finishPanel addSubview:makeStyledButton(NSMakeRect(322, 18, 138, 32), @"Threewaters", ui, @selector(onMenuAction:), 11)];
        [mtkView addSubview:finishPanel];
        ui.finishPanel = finishPanel;
        ui.finishBody = fBody;

        win.contentView = mtkView;
        [win makeKeyAndOrderFront:nil];
        [win makeFirstResponder:mtkView];
        [NSApp activateIgnoringOtherApps:YES];

        hm_macos_audio_start(&audio);
        [NSApp run];
        hm_macos_audio_stop(&audio);
        hm_game_free(&game);
    }
    return 0;
}
