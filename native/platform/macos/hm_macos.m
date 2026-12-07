/*
 * Grand Horse Mountain — Native macOS (Apple Silicon) Metal + Core Audio Host
 *
 * Parity & Beyond Pass:
 *   - Sub-metre CDLOD terrain (0.25m / 0.5m / 1m..16m) + bicubic snow + GPU micro-displacement
 *   - 2048x2048 PCF Directional Sun Shadow Map + Mountain Ridge Self-Shadows + Drifting Cloud Shadows
 *   - Instanced Winter Conifer Forest (20,000+ snow-laden spruces from g2.json `cover`)
 *   - Piste marker poles, fluttering slalom gates, rideable sculpted snow kickers
 *   - Threewaters alpine village (64 chalets with glowing windows + chapel + frozen tarn)
 *   - Continuous twin carved ski tracks & GPU falling snow + ski powder spray particles
 *
 * Uses MTLResourceStorageModeShared throughout so the exact same Metal renderer
 * drops straight into a UIKit/MTKView iOS target.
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

/* ---------------- Procedural Mesh Builder (Trees, Poles, Village, Kickers, Skier) ---------------- */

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

/* Multi-tiered winter spruce/pine (normalized height 0..1, scaled by TreeInstance.scale). */
static void build_conifer_mesh(mesh_buf *mb) {
    const int segs = 7;
    /* Tapered bark trunk */
    for (int i = 0; i < segs; i++) {
        float a0 = (float)i * 6.2831853f / (float)segs;
        float a1 = (float)(i + 1) * 6.2831853f / (float)segs;
        float rb = 0.048f, rt = 0.015f;
        hm_vec3 b0 = hm_v3(cosf(a0) * rb, 0.0f, sinf(a0) * rb);
        hm_vec3 b1 = hm_v3(cosf(a1) * rb, 0.0f, sinf(a1) * rb);
        hm_vec3 t0 = hm_v3(cosf(a0) * rt, 0.72f, sinf(a0) * rt);
        hm_vec3 t1 = hm_v3(cosf(a1) * rt, 0.72f, sinf(a1) * rt);
        mb_quad(mb, b0, b1, t1, t0, 0.24f, 0.17f, 0.12f, 0.0f);
    }

    /* 5 overlapping snow-laden evergreen bough whorls */
    static const float tier_y0[5] = { 0.16f, 0.32f, 0.48f, 0.65f, 0.80f };
    static const float tier_y1[5] = { 0.46f, 0.62f, 0.76f, 0.90f, 1.02f };
    static const float tier_r[5]  = { 0.29f, 0.25f, 0.20f, 0.145f, 0.085f };

    for (int t = 0; t < 5; t++) {
        float y0 = tier_y0[t], y1 = tier_y1[t], rad = tier_r[t];
        float ym = y0 + (y1 - y0) * 0.48f;
        float rm = rad * 0.56f;
        float phase = (float)t * 0.45f;

        for (int i = 0; i < segs; i++) {
            float a0 = phase + (float)i * 6.2831853f / (float)segs;
            float a1 = phase + (float)(i + 1) * 6.2831853f / (float)segs;
            float am = 0.5f * (a0 + a1);
            /* Slight jagged branch silhouette */
            float r0 = rad * (0.90f + 0.18f * (i % 2));
            float r1 = rad * (0.90f + 0.18f * ((i + 1) % 2));

            hm_vec3 b0 = hm_v3(cosf(a0) * r0, y0, sinf(a0) * r0);
            hm_vec3 b1 = hm_v3(cosf(a1) * r1, y0, sinf(a1) * r1);
            hm_vec3 m0 = hm_v3(cosf(a0) * rm, ym, sinf(a0) * rm);
            hm_vec3 m1 = hm_v3(cosf(a1) * rm, ym, sinf(a1) * rm);
            hm_vec3 tip = hm_v3(0.0f, y1, 0.0f);
            hm_vec3 bot = hm_v3(cosf(am) * (rad * 0.2f), y0 + 0.01f, sinf(am) * (rad * 0.2f));

            /* Lower skirt: rich dark alpine spruce needles */
            mb_quad(mb, b0, b1, m1, m0, 0.09f, 0.20f, 0.13f, 0.0f);
            /* Upper bough cap: heavy sunlit winter snow sitting on the pine branches */
            mb_tri(mb, m0, m1, tip, 0.86f, 0.90f, 0.95f, 0.15f);
            /* Underside shadow closure */
            mb_tri(mb, b1, b0, bot, 0.05f, 0.11f, 0.08f, 0.0f);
        }
    }
}

/* Piste marker pole + slalom gate banner (flag tagged emissive=1.0 for shader flutter). */
static void build_pole_mesh(mesh_buf *mb) {
    mb_box_xform(mb, hm_v3(0, 0, 0), 0.0f, 0.0f, 0.5f, 0.0f, 0.085f, 1.0f, 0.085f, 1.0f, 1.0f, 1.0f, 0.0f);
    /* Slalom cloth flag near top (x in 0..0.75, y in 0.62..0.95) */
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

/* Exact `turnedPoint` basis from `game/slopeVillage.ts` (L281): u across width along (sin, -cos), out toward front (+d/2) along (cos, sin). */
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

/* Batched Threewaters village buildings, lakeside bridge/jetty/rink/huts, gate snow dye & sculpted snow kickers. */
static void build_static_world_mesh(mesh_buf *mb, const hm_world *w, const hm_slice *slice) {
    /* 1. Threewaters Village Houses & Chapel (exact `turnedPoint` orientation!) */
    for (int i = 0; i < w->house_count; i++) {
        const hm_house *h = &w->houses[i];
        hm_vec3 orig = hm_v3(h->x, h->y - 1.5f, h->z); /* stone footing extends into slope */
        float wall_h = h->h + 1.5f;

        /* Stone plinth foundation */
        mb_box_house(mb, orig, h->turn, 0.0f, 0.9f, 0.0f, h->w + 0.35f, 1.8f, h->d + 0.35f,
                     0.36f, 0.36f, 0.38f, 0.0f);
        /* Timber / plaster main walls */
        mb_box_house(mb, orig, h->turn, 0.0f, 1.5f + h->h * 0.5f, 0.0f, h->w, h->h, h->d,
                     h->r, h->g, h->b, 0.0f);
        /* Carved oak front door facing street (+d/2) */
        mb_box_house(mb, orig, h->turn, 0.0f, 1.5f + 1.15f, h->d * 0.5f + 0.05f,
                     1.15f, 2.3f, 0.12f, 0.24f, 0.15f, 0.09f, 0.0f);

        /* Warm glowing amber windows on front & back facades */
        int rows = h->storeys > 0 ? h->storeys : 2;
        if (rows > 3) rows = 3;
        int cols = (int)fmaxf(2.0f, floorf(h->w / 3.0f));
        if (cols > 4) cols = 4;
        for (int r = 0; r < rows; r++) {
            float wy = 2.7f + (float)r * (h->h / (float)rows);
            for (int c = 0; c < cols; c++) {
                float wx = -h->w * 0.36f + (cols > 1 ? ((float)c / (float)(cols - 1)) * (h->w * 0.72f) : 0.0f);
                if (r == 0 && fabsf(wx) < 0.85f) continue; /* leave front door clear */
                mb_box_house(mb, orig, h->turn, wx, wy,  h->d * 0.5f + 0.04f, 0.85f, 1.05f, 0.08f, 1.0f, 0.78f, 0.38f, 0.85f);
                mb_box_house(mb, orig, h->turn, wx, wy, -h->d * 0.5f - 0.04f, 0.85f, 1.05f, 0.08f, 1.0f, 0.78f, 0.38f, 0.85f);
            }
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
            mb_box_xform(mb, lc[i], 0.0f, 0, 3.35f, 0, 0.34f, 0.42f, 0.34f, 1.0f, 0.80f, 0.40f, 1.6f);
        }
    }

    /* 2. Frozen Alpine Tarn (exact semi-axes rx=long/2, rz=broad/2 & inverse `offTarn` turn!) */
    if (w->lake.valid) {
        const int segs = 40;
        float co = cosf(w->lake.turn), si = sinf(w->lake.turn);
        hm_vec3 center = hm_v3(w->lake.cx, w->lake.level + 0.08f, w->lake.cz);
        for (int i = 0; i < segs; i++) {
            float a0 = (float)i * 6.2831853f / (float)segs;
            float a1 = (float)(i + 1) * 6.2831853f / (float)segs;
            float u0 = cosf(a0) * w->lake.rx, v0 = sinf(a0) * w->lake.rz;
            float u1 = cosf(a1) * w->lake.rx, v1 = sinf(a1) * w->lake.rz;
            /* Inverse of `offTarn`: x = cx + u*c - v*s, z = cz + u*s + v*c */
            hm_vec3 p0 = hm_v3(w->lake.cx + u0 * co - v0 * si, center.y, w->lake.cz + u0 * si + v0 * co);
            hm_vec3 p1 = hm_v3(w->lake.cx + u1 * co - v1 * si, center.y, w->lake.cz + u1 * si + v1 * co);
            mb_tri(mb, center, p0, p1, 0.62f, 0.78f, 0.90f, 0.0f);
        }

        /* 2b. Swept Ice Rink on the frozen tarn */
        if (w->lake.has_rink) {
            hm_vec3 rc = hm_v3(w->lake.rink_x, w->lake.level + 0.14f, w->lake.rink_z);
            for (int i = 0; i < 24; i++) {
                float a0 = (float)i * 6.2831853f / 24.0f;
                float a1 = (float)(i + 1) * 6.2831853f / 24.0f;
                hm_vec3 q0 = hm_v3(rc.x + cosf(a0) * w->lake.rink_r, rc.y, rc.z + sinf(a0) * w->lake.rink_r);
                hm_vec3 q1 = hm_v3(rc.x + cosf(a1) * w->lake.rink_r, rc.y, rc.z + sinf(a1) * w->lake.rink_r);
                mb_tri(mb, rc, q0, q1, 0.76f, 0.89f, 0.97f, 0.08f);
            }
        }

        /* 2c. Timber Footbridge across the tarn bay (`lake.bridge`) */
        if (w->lake.has_bridge) {
            hm_vec2 a = w->lake.bridge[0], b = w->lake.bridge[1];
            float dx = b.x - a.x, dz = b.y - a.y;
            float len = sqrtf(dx * dx + dz * dz);
            if (len > 1.0f) {
                float yaw = atan2f(dx, dz);
                const int bsegs = 10;
                for (int s = 0; s < bsegs; s++) {
                    float t = ((float)s + 0.5f) / (float)bsegs;
                    float arch = sinf(t * (float)M_PI) * 1.35f;
                    hm_vec3 o = hm_v3(hm_lerpf(a.x, b.x, t), w->lake.level + 0.65f + arch, hm_lerpf(a.y, b.y, t));
                    float slen = len / (float)bsegs + 0.15f;
                    /* Plank deck */
                    mb_box_xform(mb, o, yaw, 0.0f, 0.0f, 0.0f, 2.8f, 0.22f, slen, 0.42f, 0.28f, 0.17f, 0.0f);
                    /* Side timber handrails */
                    mb_box_xform(mb, o, yaw, -1.32f, 0.85f, 0.0f, 0.12f, 0.12f, slen, 0.36f, 0.24f, 0.14f, 0.0f);
                    mb_box_xform(mb, o, yaw,  1.32f, 0.85f, 0.0f, 0.12f, 0.12f, slen, 0.36f, 0.24f, 0.14f, 0.0f);
                    if (s % 2 == 0) {
                        /* Support pilings into ice + rail posts */
                        mb_box_xform(mb, o, yaw, -1.28f, -0.35f, 0.0f, 0.20f, 2.4f, 0.20f, 0.30f, 0.20f, 0.12f, 0.0f);
                        mb_box_xform(mb, o, yaw,  1.28f, -0.35f, 0.0f, 0.20f, 2.4f, 0.20f, 0.30f, 0.20f, 0.12f, 0.0f);
                    }
                }
            }
        }

        /* 2d. Wooden Jetty out onto the ice (`lake.jetty`) */
        if (w->lake.has_jetty) {
            hm_vec2 a = w->lake.jetty[0], b = w->lake.jetty[1];
            float dx = b.x - a.x, dz = b.y - a.y;
            float len = sqrtf(dx * dx + dz * dz);
            if (len > 1.0f) {
                float yaw = atan2f(dx, dz);
                hm_vec3 mid = hm_v3(0.5f * (a.x + b.x), w->lake.level + 0.38f, 0.5f * (a.y + b.y));
                mb_box_xform(mb, mid, yaw, 0, 0, 0, 2.2f, 0.18f, len, 0.40f, 0.27f, 0.17f, 0.0f);
                mb_box_xform(mb, hm_v3(b.x, w->lake.level + 1.0f, b.y), yaw, 0.9f, 0.0f, 0.0f, 0.18f, 2.0f, 0.18f, 0.28f, 0.19f, 0.12f, 0.0f);
                mb_box_xform(mb, hm_v3(b.x, w->lake.level + 2.1f, b.y), yaw, 0.9f, 0.0f, 0.0f, 0.30f, 0.34f, 0.30f, 1.0f, 0.80f, 0.40f, 1.5f);
            }
        }

        /* 2e. Cozy Ice-Fishers' Huts on the tarn (`lake.huts`) */
        for (int i = 0; i < w->lake.hut_count; i++) {
            hm_vec3 o = hm_v3(w->lake.huts[i].x, w->lake.level + 0.08f, w->lake.huts[i].y);
            float yaw = (float)i * 1.15f;
            mb_box_xform(mb, o, yaw, 0, 1.1f, 0, 2.5f, 2.2f, 2.5f, 0.48f, 0.32f, 0.20f, 0.0f);
            mb_box_xform(mb, o, yaw, 0, 2.35f, 0, 2.9f, 0.55f, 2.9f, 0.90f, 0.93f, 0.97f, 0.0f); /* snow roof */
            mb_box_xform(mb, o, yaw, 0, 1.25f, 1.28f, 0.65f, 0.65f, 0.08f, 1.0f, 0.78f, 0.35f, 1.1f); /* warm window */
            mb_box_xform(mb, o, yaw, 0.7f, 2.9f, -0.4f, 0.20f, 1.1f, 0.20f, 0.20f, 0.20f, 0.22f, 0.0f); /* stovepipe */
        }
    }

    /* 2f. Colored Snow Dye Lines between every Slalom Gate's poles (`Gates.dye` in `slopeGates.ts`) */
    for (int i = 0; i < w->gate_count; i++) {
        const hm_gate *g = &w->gates[i];
        float dx = g->x1 - g->x0, dz = g->z1 - g->z0;
        float len = sqrtf(dx * dx + dz * dz);
        if (len < 0.5f) continue;
        /* Perpendicular strip width along piste (~0.45 m) */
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

    /* 3. Sculpted 3D Snow Kickers with smooth sloped backs (matching `hm_world_kicker_lift`) */
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float lx = k->dir_z, lz = -k->dir_x;
        const int steps = 6;
        float hw = k->width * 0.44f;
        float ow = k->width * 0.58f;
        for (int s = 0; s < steps; s++) {
            float u0 = (float)s / (float)steps;
            float u1 = (float)(s + 1) / (float)steps;
            float a0 = (u0 - 0.5f) * k->length;
            float a1 = (u1 - 0.5f) * k->length;
            float lift0 = u0 * u0 * k->height;
            float lift1 = u1 * u1 * k->height;

            float x0l = k->x + k->dir_x * a0 + lx * hw, z0l = k->z + k->dir_z * a0 + lz * hw;
            float x0r = k->x + k->dir_x * a0 - lx * hw, z0r = k->z + k->dir_z * a0 - lz * hw;
            float x1l = k->x + k->dir_x * a1 + lx * hw, z1l = k->z + k->dir_z * a1 + lz * hw;
            float x1r = k->x + k->dir_x * a1 - lx * hw, z1r = k->z + k->dir_z * a1 - lz * hw;

            hm_vec3 p0l = hm_v3(x0l, hm_slice_height(slice, x0l, z0l) + lift0, z0l);
            hm_vec3 p0r = hm_v3(x0r, hm_slice_height(slice, x0r, z0r) + lift0, z0r);
            hm_vec3 p1l = hm_v3(x1l, hm_slice_height(slice, x1l, z1l) + lift1, z1l);
            hm_vec3 p1r = hm_v3(x1r, hm_slice_height(slice, x1r, z1r) + lift1, z1r);

            mb_quad(mb, p0l, p0r, p1r, p1l, 0.90f, 0.94f, 0.99f, 0.0f);

            float ox0l = k->x + k->dir_x * a0 + lx * ow, oz0l = k->z + k->dir_z * a0 + lz * ow;
            float ox1l = k->x + k->dir_x * a1 + lx * ow, oz1l = k->z + k->dir_z * a1 + lz * ow;
            float ox0r = k->x + k->dir_x * a0 - lx * ow, oz0r = k->z + k->dir_z * a0 - lz * ow;
            float ox1r = k->x + k->dir_x * a1 - lx * ow, oz1r = k->z + k->dir_z * a1 - lz * ow;
            hm_vec3 g0l = hm_v3(ox0l, hm_slice_height(slice, ox0l, oz0l) - 0.25f, oz0l);
            hm_vec3 g1l = hm_v3(ox1l, hm_slice_height(slice, ox1l, oz1l) - 0.25f, oz1l);
            hm_vec3 g0r = hm_v3(ox0r, hm_slice_height(slice, ox0r, oz0r) - 0.25f, oz0r);
            hm_vec3 g1r = hm_v3(ox1r, hm_slice_height(slice, ox1r, oz1r) - 0.25f, oz1r);
            mb_quad(mb, g0l, p0l, p1l, g1l, 0.84f, 0.89f, 0.96f, 0.0f);
            mb_quad(mb, p0r, g0r, g1r, p1r, 0.84f, 0.89f, 0.96f, 0.0f);

            /* Sloped back behind lip down to snow (`k->back`) */
            if (s == steps - 1) {
                float ab = k->length * 0.5f + k->back;
                float blx = k->x + k->dir_x * ab + lx * hw, blz = k->z + k->dir_z * ab + lz * hw;
                float brx = k->x + k->dir_x * ab - lx * hw, brz = k->z + k->dir_z * ab - lz * hw;
                hm_vec3 f1l = hm_v3(blx, hm_slice_height(slice, blx, blz) - 0.2f, blz);
                hm_vec3 f1r = hm_v3(brx, hm_slice_height(slice, brx, brz) - 0.2f, brz);
                mb_quad(mb, p1l, p1r, f1r, f1l, 0.80f, 0.86f, 0.95f, 0.0f);
            }
        }
    }
}

/* Add torchlit mid-run Mountain Cave archways beside each piste. */
static void append_cave_mouths(mesh_buf *mb, const hm_dungeon *d) {
    for (int i = 0; i < d->mouth_count; i++) {
        hm_vec3 o = d->mouth_pos[i];
        float yaw = d->mouth_yaw[i];
        /* Left & right rough stone pillars + lintel + dark cave recess */
        mb_box_xform(mb, o, yaw, -3.2f, 2.5f, 0.0f, 1.8f, 5.5f, 2.8f, 0.30f, 0.31f, 0.34f, 0.0f);
        mb_box_xform(mb, o, yaw,  3.2f, 2.5f, 0.0f, 1.8f, 5.5f, 2.8f, 0.30f, 0.31f, 0.34f, 0.0f);
        mb_box_xform(mb, o, yaw,  0.0f, 5.2f, 0.0f, 8.4f, 1.8f, 3.2f, 0.34f, 0.35f, 0.38f, 0.0f);
        mb_box_xform(mb, o, yaw,  0.0f, 6.2f, 0.0f, 8.0f, 0.7f, 2.8f, 0.88f, 0.91f, 0.96f, 0.0f); /* snow cap */
        mb_box_xform(mb, o, yaw,  0.0f, 2.2f, -0.8f, 4.8f, 4.4f, 1.2f, 0.04f, 0.04f, 0.06f, 0.0f); /* dark tunnel mouth */
        /* Twin warm glowing entrance torches */
        mb_box_xform(mb, o, yaw, -2.5f, 3.1f, 1.6f, 0.28f, 1.2f, 0.28f, 0.35f, 0.22f, 0.14f, 0.0f);
        mb_box_xform(mb, o, yaw,  2.5f, 3.1f, 1.6f, 0.28f, 1.2f, 0.28f, 0.35f, 0.22f, 0.14f, 0.0f);
        mb_box_xform(mb, o, yaw, -2.5f, 3.9f, 1.6f, 0.48f, 0.55f, 0.48f, 1.0f, 0.62f, 0.16f, 1.6f);
        mb_box_xform(mb, o, yaw,  2.5f, 3.9f, 1.6f, 0.48f, 0.55f, 0.48f, 1.0f, 0.62f, 0.16f, 1.6f);
    }
}

/* Build underground stone dungeon chambers + glowing braziers + chest + curved blue Ice Escape Tunnel! */
static void build_dungeon_mesh(mesh_buf *mb) {
    /* 4 connected vaulted stone halls (matches `hm_dungeon_enter`) */
    const float rooms[4][6] = {
        { -6.5f, -4.0f,  6.5f, 20.0f, 0.0f, 6.2f },
        { -4.0f, 20.0f,  4.0f, 44.0f, 0.0f, 5.4f },
        { -9.5f, 44.0f,  9.5f, 70.0f, 0.0f, 7.8f },
        {-11.0f, 70.0f, 11.0f, 98.0f, 0.0f, 9.2f }
    };
    for (int i = 0; i < 4; i++) {
        float x0 = rooms[i][0], z0 = rooms[i][1], x1 = rooms[i][2], z1 = rooms[i][3];
        float fy = rooms[i][4], cy = rooms[i][5];
        float w = x1 - x0, l = z1 - z0, cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
        hm_vec3 o = hm_v3(0, 0, 0);
        /* Flagstone floor & vaulted stone ceiling */
        mb_box_xform(mb, o, 0, cx, fy - 0.4f, cz, w + 1.0f, 0.8f, l + 0.5f, 0.24f, 0.25f, 0.28f, 0.0f);
        mb_box_xform(mb, o, 0, cx, cy + 0.4f, cz, w + 1.0f, 0.8f, l + 0.5f, 0.18f, 0.19f, 0.22f, 0.0f);
        /* Left & right masonry walls */
        mb_box_xform(mb, o, 0, x0 - 0.5f, 0.5f * (fy + cy), cz, 1.0f, cy - fy, l, 0.28f, 0.28f, 0.30f, 0.0f);
        mb_box_xform(mb, o, 0, x1 + 0.5f, 0.5f * (fy + cy), cz, 1.0f, cy - fy, l, 0.28f, 0.28f, 0.30f, 0.0f);
    }
    /* Back wall at z = -4 */
    mb_box_xform(mb, hm_v3(0,0,0), 0, 0.0f, 3.1f, -4.5f, 14.0f, 6.2f, 1.0f, 0.26f, 0.26f, 0.28f, 0.0f);

    /* Flickering wall torches + 3 glowing corridor braziers */
    for (float z = 4.0f; z <= 92.0f; z += 13.0f) {
        float hw = (z < 20.0f) ? 5.8f : (z < 44.0f ? 3.4f : (z < 70.0f ? 8.8f : 10.2f));
        mb_box_xform(mb, hm_v3(0,0,0), 0, -hw, 3.2f, z, 0.45f, 0.55f, 0.45f, 1.0f, 0.62f, 0.18f, 1.7f);
        mb_box_xform(mb, hm_v3(0,0,0), 0,  hw, 3.2f, z, 0.45f, 0.55f, 0.45f, 1.0f, 0.62f, 0.18f, 1.7f);
    }
    const float bz[3] = { 26.0f, 33.0f, 40.0f };
    for (int i = 0; i < 3; i++) {
        mb_box_xform(mb, hm_v3(0,0,0), 0, 0.0f, 0.6f, bz[i], 0.9f, 1.2f, 0.9f, 0.22f, 0.22f, 0.24f, 0.0f);
        mb_box_xform(mb, hm_v3(0,0,0), 0, 0.0f, 1.45f, bz[i], 0.65f, 0.55f, 0.65f, 1.0f, 0.52f, 0.12f, 1.6f);
    }
    /* Golden Treasure Chest at the Tomb altar (z = 93) */
    mb_box_xform(mb, hm_v3(0,0,0), 0, 0.0f, 0.65f, 93.0f, 2.2f, 1.3f, 1.4f, 0.94f, 0.72f, 0.18f, 0.95f);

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
        /* Glacial blue-white ice floor, walls & ceiling with subtle luminescence */
        mb_quad(mb, fl0, fr0, fr1, fl1, 0.58f, 0.84f, 0.98f, 0.35f);
        mb_quad(mb, fl0, fl1, cl1, cl0, 0.34f, 0.66f, 0.92f, 0.25f);
        mb_quad(mb, fr1, fr0, cr0, cr1, 0.34f, 0.66f, 0.92f, 0.25f);
        mb_quad(mb, cl0, cl1, cr1, cr0, 0.26f, 0.56f, 0.86f, 0.20f);
    }
}

/* Frost-shattered angular granite boulder (`makeBoulderGeometry` in `game/slopeRocks.ts`). */
static hm_vec3 boulder_sculpt(hm_vec3 v) {
    v = hm_v3_norm(v);
    float n1 = sinf(v.x * 3.1f + 0.7f) * cosf(v.y * 2.7f - 0.4f) * sinf(v.z * 3.5f + 1.2f);
    float n2 = cosf(v.x * 6.3f - 1.1f) * sinf(v.z * 5.9f + 0.8f);
    v = hm_v3_scale(v, 0.92f + n1 * 0.16f + n2 * 0.06f);
    /* 4 cleavage planes flatten sides into crisp angular granite facets */
    const hm_vec3 pn[4] = {
        {  0.74f,  0.48f,  0.47f },
        { -0.78f,  0.35f,  0.52f },
        {  0.22f,  0.62f, -0.75f },
        { -0.35f,  0.28f, -0.89f }
    };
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
    /* 1-level subdivided icosahedron (80 flat-shaded angular triangles) */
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
        hm_vec3 a = hm_v3_norm(iv[idx[f][0]]);
        hm_vec3 b = hm_v3_norm(iv[idx[f][1]]);
        hm_vec3 c = hm_v3_norm(iv[idx[f][2]]);
        hm_vec3 ab = hm_v3_norm(hm_v3_add(a, b));
        hm_vec3 bc = hm_v3_norm(hm_v3_add(b, c));
        hm_vec3 ca = hm_v3_norm(hm_v3_add(c, a));
        hm_vec3 sa = boulder_sculpt(a), sb = boulder_sculpt(b), sc = boulder_sculpt(c);
        hm_vec3 sab = boulder_sculpt(ab), sbc = boulder_sculpt(bc), sca = boulder_sculpt(ca);
        mb_tri(mb, sa,  sab, sca, 1, 1, 1, 0);
        mb_tri(mb, sab, sb,  sbc, 1, 1, 1, 0);
        mb_tri(mb, sca, sbc, sc,  1, 1, 1, 0);
        mb_tri(mb, sab, sbc, sca, 1, 1, 1, 0);
    }
}

/* ---------------- Shared Metal Renderer (macOS Apple Silicon + iOS Ready) ---------------- */

@interface HMMetalRenderer : NSObject <MTKViewDelegate>
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, strong) id<MTLCommandQueue> cmdQueue;

/* Pipelines */
@property (nonatomic, strong) id<MTLRenderPipelineState> terrainPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skyPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> treePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> boulderPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> polePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> staticPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skierPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> ghostPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> foePipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> orbPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> trackPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> particlePipe;

/* Shadow Pass Pipelines */
@property (nonatomic, strong) id<MTLRenderPipelineState> treeShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> boulderShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> staticShadowPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skierShadowPipe;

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

/* GPU Buffers */
@property (nonatomic, strong) id<MTLBuffer> patchVB;
@property (nonatomic, strong) id<MTLBuffer> patchIB;
@property (nonatomic, assign) NSUInteger patchIndexCount;
@property (nonatomic, strong) id<MTLBuffer> patchInstanceBuf;

@property (nonatomic, strong) id<MTLBuffer> treeVB;
@property (nonatomic, assign) NSUInteger treeVertCount;
@property (nonatomic, strong) id<MTLBuffer> treeInstanceBuf;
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

@property (nonatomic, strong) id<MTLBuffer> skierVB;
@property (nonatomic, assign) NSUInteger skierVertCount;
@property (nonatomic, strong) id<MTLBuffer> walkerVB;
@property (nonatomic, assign) NSUInteger walkerVertCount;
@property (nonatomic, strong) id<MTLBuffer> horseVB;
@property (nonatomic, assign) NSUInteger horseVertCount;
@property (nonatomic, strong) id<MTLBuffer> mountedVB;
@property (nonatomic, assign) NSUInteger mountedVertCount;
@property (nonatomic, strong) NSArray<id<MTLBuffer>> *foeVBs;
@property (nonatomic, strong) NSArray<NSNumber *> *foeVertCounts;
@property (nonatomic, strong) id<MTLBuffer> foeInstanceBuf;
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
@property (nonatomic, assign) uint64_t lastTick;
@property (nonatomic, assign) mach_timebase_info_data_t timebase;
@property (nonatomic, assign) int hudCounter;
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

/* Bake 1024x1024 `crag` (albedo+height + normal map) and 512x512 `turf` textures on the GPU in ~2 ms! */
- (BOOL)bakeProceduralTexturesFromPath:(NSString *)bakePath error:(NSError **)outError {
    NSString *src = [NSString stringWithContentsOfFile:bakePath encoding:NSUTF8StringEncoding error:outError];
    if (!src) return NO;
    id<MTLLibrary> lib = [self.device newLibraryWithSource:src options:[[MTLCompileOptions alloc] init] error:outError];
    if (!lib) return NO;

    id<MTLComputePipelineState> pCragH = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_crag_height"] error:outError];
    id<MTLComputePipelineState> pCragS = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_crag_surface"] error:outError];
    id<MTLComputePipelineState> pTurf  = [self.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bake_turf_height"] error:outError];
    if (!pCragH || !pCragS || !pTurf) return NO;

    const NSUInteger cragSz = 1024, turfSz = 512;
    MTLTextureDescriptor *hd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:cragSz height:cragSz mipmapped:NO];
    hd.storageMode = MTLStorageModePrivate;
    hd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    id<MTLTexture> scratchH = [self.device newTextureWithDescriptor:hd];

    MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:cragSz height:cragSz mipmapped:YES];
    cd.storageMode = MTLStorageModePrivate;
    cd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    self.cragMapTex  = [self.device newTextureWithDescriptor:cd];
    self.cragNormTex = [self.device newTextureWithDescriptor:cd];

    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm width:turfSz height:turfSz mipmapped:YES];
    td.storageMode = MTLStorageModePrivate;
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    self.turfMapTex = [self.device newTextureWithDescriptor:td];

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

    [ce setComputePipelineState:pTurf];
    [ce setTexture:self.turfMapTex atIndex:0];
    [ce dispatchThreads:MTLSizeMake(turfSz, turfSz, 1) threadsPerThreadgroup:tg];
    [ce endEncoding];

    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
    [be generateMipmapsForTexture:self.cragMapTex];
    [be generateMipmapsForTexture:self.cragNormTex];
    [be generateMipmapsForTexture:self.turfMapTex];
    [be endEncoding];

    [cb commit];
    [cb waitUntilCompleted];
    return cb.error == nil;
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

- (instancetype)initWithDevice:(id<MTLDevice>)device
                   shaderPath:(NSString *)shaderPath
                     bakePath:(NSString *)bakePath
                         game:(hm_game *)game
                  pixelFormat:(MTLPixelFormat)colorFmt
                  depthFormat:(MTLPixelFormat)depthFmt
                        error:(NSError **)outError {
    self = [super init];
    if (!self) return nil;

    self.device = device;
    self.cmdQueue = [device newCommandQueue];
    self.game = game;
    mach_timebase_info(&_timebase);
    self.lastTick = mach_absolute_time();

    if (![self bakeProceduralTexturesFromPath:bakePath error:outError]) return nil;

    NSString *src = [NSString stringWithContentsOfFile:shaderPath encoding:NSUTF8StringEncoding error:outError];
    if (!src) return nil;
    id<MTLLibrary> lib = [device newLibraryWithSource:src options:[[MTLCompileOptions alloc] init] error:outError];
    if (!lib) return nil;

    MTLVertexDescriptor *meshVD = [self meshVertexDescriptor];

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
        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.depthAttachmentPixelFormat = depthFmt;
        self.terrainPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.terrainPipe) return nil;
    }

    /* 2. Sky Pipeline */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"sky_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"sky_fragment"];
        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.depthAttachmentPixelFormat = depthFmt;
        self.skyPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.skyPipe) return nil;
    }

    /* 3. Trees, Poles, Village/Kickers, Skier (shared PBR `prop_fragment`) */
    id<MTLFunction> propFrag = [lib newFunctionWithName:@"prop_fragment"];
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexDescriptor = meshVD;
        pd.fragmentFunction = propFrag;
        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.depthAttachmentPixelFormat = depthFmt;

        pd.vertexFunction = [lib newFunctionWithName:@"tree_vertex"];
        self.treePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.treePipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"pole_vertex"];
        self.polePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.polePipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"static_vertex"];
        self.staticPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.staticPipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"skier_vertex"];
        self.skierPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.skierPipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"boulder_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"boulder_fragment"];
        self.boulderPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.boulderPipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"foe_vertex"];
        pd.fragmentFunction = propFrag;
        self.foePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.foePipe) return nil;

        /* Translucent Best-Run Ghost Skier Pipeline */
        pd.vertexFunction = [lib newFunctionWithName:@"skier_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"ghost_fragment"];
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        self.ghostPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.ghostPipe) return nil;
    }

    /* Glowing Projectiles, Flames, Rockets & Loot Orbs Pipeline */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"orb_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"orb_fragment"];
        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne; /* additive glow! */
        pd.depthAttachmentPixelFormat = depthFmt;
        self.orbPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.orbPipe) return nil;
    }

    /* 4. Shadow Pass Pipelines (Depth-Only 2048x2048) */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexDescriptor = meshVD;
        pd.fragmentFunction = nil;
        pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;

        pd.vertexFunction = [lib newFunctionWithName:@"tree_shadow_vertex"];
        self.treeShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.treeShadowPipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"boulder_shadow_vertex"];
        self.boulderShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.boulderShadowPipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"static_shadow_vertex"];
        self.staticShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.staticShadowPipe) return nil;

        pd.vertexFunction = [lib newFunctionWithName:@"skier_shadow_vertex"];
        self.skierShadowPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.skierShadowPipe) return nil;
    }

    /* 5. Alpha-Blended Carved Ski Tracks Pipeline */
    {
        MTLVertexDescriptor *vd = [[MTLVertexDescriptor alloc] init];
        vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;                 vd.attributes[0].bufferIndex = 0;
        vd.attributes[1].format = MTLVertexFormatFloat;  vd.attributes[1].offset = sizeof(float) * 3; vd.attributes[1].bufferIndex = 0;
        vd.attributes[2].format = MTLVertexFormatFloat;  vd.attributes[2].offset = sizeof(float) * 4; vd.attributes[2].bufferIndex = 0;
        vd.layouts[0].stride = sizeof(hm_track_vert);

        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"track_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"track_fragment"];
        pd.vertexDescriptor = vd;
        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pd.depthAttachmentPixelFormat = depthFmt;
        self.trackPipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.trackPipe) return nil;
    }

    /* 6. Alpha-Blended GPU Snow & Powder Spray Particles Pipeline */
    {
        MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
        pd.vertexFunction = [lib newFunctionWithName:@"particle_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"particle_fragment"];
        pd.colorAttachments[0].pixelFormat = colorFmt;
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pd.depthAttachmentPixelFormat = depthFmt;
        self.particlePipe = [device newRenderPipelineStateWithDescriptor:pd error:outError];
        if (!self.particlePipe) return nil;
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
    self.pisteTex     = [self uploadRGBA8:game->slice.piste_rgba w:game->slice.near_grid.nx h:game->slice.near_grid.nz];
    self.ridgeNearTex = [self uploadMaskR8:game->slice.ridge_near w:game->slice.near_grid.nx h:game->slice.near_grid.nz];
    self.ridgeFarTex  = [self uploadMaskR8:game->slice.ridge_far  w:game->slice.far_grid.nx  h:game->slice.far_grid.nz];
    self.coverTex     = [self uploadMaskR8:game->slice.cover      w:game->slice.far_grid.nx  h:game->slice.far_grid.nz];

    /* Build single static 64x64 CDLOD patch mesh */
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

        self.patchInstanceBuf = [device newBufferWithLength:HM_CDLOD_MAX_VISIBLE * sizeof(hm_cdlod_patch)
                                                    options:MTLResourceStorageModeShared];
    }

    /* Build conifer tree, piste pole, static village+kickers+lake, and skier meshes */
    {
        mesh_buf mb = { 0 };
        build_conifer_mesh(&mb);
        self.treeVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
        self.treeVertCount = (NSUInteger)mb.count;
        free(mb.data);
        self.treeInstanceBuf = [device newBufferWithLength:HM_MAX_VISIBLE_TREES * sizeof(hm_tree_instance) options:MTLResourceStorageModeShared];
        self.treeShadowBuf   = [device newBufferWithLength:HM_MAX_SHADOW_TREES  * sizeof(hm_tree_instance) options:MTLResourceStorageModeShared];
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
        build_static_world_mesh(&mb, &game->world, &game->slice);
        append_cave_mouths(&mb, &game->dungeon);
        if (mb.count > 0) {
            self.staticWorldVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
            self.staticWorldVertCount = (NSUInteger)mb.count;
        }
        free(mb.data);
    }
    /* Load real `figures/superhero-male.glb` + build smooth sculpted Horse, Mounted Rider & Foe meshes! */
    {
        NSFileManager *fm = [NSFileManager defaultManager];
        const char *glb = "../figures/superhero-male.glb";
        if (![fm fileExistsAtPath:[NSString stringWithUTF8String:glb]]) {
            glb = [fm fileExistsAtPath:@"figures/superhero-male.glb"] ? "figures/superhero-male.glb" : NULL;
        }
        hm_mesh m = { 0 };
        hm_models_build_skier(&m, glb);
        self.skierVB = [device newBufferWithBytes:m.data length:(NSUInteger)m.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
        self.skierVertCount = (NSUInteger)m.count;
        hm_mesh_free(&m);

        hm_models_build_walker(&m, glb);
        self.walkerVB = [device newBufferWithBytes:m.data length:(NSUInteger)m.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
        self.walkerVertCount = (NSUInteger)m.count;
        hm_mesh_free(&m);

        hm_models_build_horse(&m, glb, false);
        self.horseVB = [device newBufferWithBytes:m.data length:(NSUInteger)m.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
        self.horseVertCount = (NSUInteger)m.count;
        hm_mesh_free(&m);

        hm_models_build_horse(&m, glb, true);
        self.mountedVB = [device newBufferWithBytes:m.data length:(NSUInteger)m.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
        self.mountedVertCount = (NSUInteger)m.count;
        hm_mesh_free(&m);

        NSMutableArray<id<MTLBuffer>> *fVBs = [NSMutableArray arrayWithCapacity:5];
        NSMutableArray<NSNumber *> *fCnts = [NSMutableArray arrayWithCapacity:5];
        for (int fk = 0; fk < 5; fk++) {
            hm_models_build_foe_kind(&m, fk);
            id<MTLBuffer> vb = [device newBufferWithBytes:m.data length:(NSUInteger)m.count * sizeof(hm_mesh_vert) options:MTLResourceStorageModeShared];
            [fVBs addObject:vb];
            [fCnts addObject:@((NSUInteger)m.count)];
            hm_mesh_free(&m);
        }
        self.foeVBs = fVBs;
        self.foeVertCounts = fCnts;

        self.foeInstanceBuf = [device newBufferWithLength:HM_MAX_FOES * sizeof(hm_gpu_foe) options:MTLResourceStorageModeShared];
        self.orbInstanceBuf = [device newBufferWithLength:(HM_MAX_PROJS + HM_MAX_LOOT) * sizeof(hm_gpu_orb) options:MTLResourceStorageModeShared];
    }
    {
        mesh_buf mb = { 0 };
        build_dungeon_mesh(&mb);
        self.dungeonVB = [device newBufferWithBytes:mb.data length:(NSUInteger)mb.count * sizeof(mesh_vert) options:MTLResourceStorageModeShared];
        self.dungeonVertCount = (NSUInteger)mb.count;
        free(mb.data);
    }

    /* Dynamic track & particle buffers */
    self.trackVB = [device newBufferWithLength:HM_TRACK_MAX_SEGMENTS * 24 * sizeof(hm_track_vert) options:MTLResourceStorageModeShared];
    self.particleBuf = [device newBufferWithLength:HM_MAX_TOTAL_PARTS * sizeof(hm_gpu_particle) options:MTLResourceStorageModeShared];

    return self;
}

- (void)encodeFrameToPass:(MTLRenderPassDescriptor *)pass
            commandBuffer:(id<MTLCommandBuffer>)cb
                viewportW:(float)vw
                viewportH:(float)vh {
    hm_game *g = self.game;

    hm_gpu_frame_uniforms u;
    memset(&u, 0, sizeof(u));
    u.view_proj     = g->view_proj;
    u.shadow_vp     = g->shadow_vp;
    u.cam_pos_time  = (hm_vec4){ g->cam_pos.x, g->cam_pos.y, g->cam_pos.z, g->time_sec };
    u.sun_dir_micro = (hm_vec4){ g->sun_dir.x, g->sun_dir.y, g->sun_dir.z, g->micro_detail ? 1.0f : 0.0f };
    u.snow_meta     = (hm_vec4){ g->slice.snow.x0, g->slice.snow.z0, 1.0f / g->slice.snow.cell, 0.0f };
    u.snow_size     = (hm_vec4){ (float)g->slice.snow.nx, (float)g->slice.snow.nz, 0.0f, 0.0f };
    u.near_meta     = (hm_vec4){ g->slice.near_grid.x0, g->slice.near_grid.z0, 1.0f / g->slice.near_grid.cell, 0.0f };
    u.near_size     = (hm_vec4){ (float)g->slice.near_grid.nx, (float)g->slice.near_grid.nz, 0.0f, 0.0f };
    u.far_meta      = (hm_vec4){ g->slice.far_grid.x0, g->slice.far_grid.z0, 1.0f / g->slice.far_grid.cell, 0.0f };
    u.far_size      = (hm_vec4){ (float)g->slice.far_grid.nx, (float)g->slice.far_grid.nz, 0.0f, 0.0f };
    u.flags         = (hm_vec4){ g->lod_heatmap ? 1.0f : 0.0f, 480.0f, 5600.0f, (float)HM_CDLOD_PATCH_RES };
    float valleyY   = g->world.lake.valid ? g->world.lake.level : 215.0f;
    u.fx_flags      = (hm_vec4){ g->shadows_on ? 1.0f : 0.0f, g->weather_on ? 1.0f : 0.0f, g->cam_yaw, valleyY };
    float sqAbove   = g->slice.run_count > 0 ? g->slice.runs[0].squash_above : 300.0f;
    float sqKeep    = g->slice.run_count > 0 ? g->slice.runs[0].squash_keep  : 0.5f;
    float invSqKeep = sqKeep > 0.05f ? (1.0f / sqKeep) : 1.0f;
    u.mat_params    = (hm_vec4){ sqAbove, invSqKeep, g->ultra_materials ? 1.0f : 0.0f, g->proj_scale_y };
    bool inDungeon  = (g->dungeon.mode != HM_CAVE_NONE);
    float torchStr  = inDungeon ? 1.35f : (g->night_amt * 1.15f);
    u.wx_params     = (hm_vec4){ g->night_amt, g->whiteout_amt, torchStr, inDungeon ? 1.0f : 0.0f };
    if (inDungeon) {
        u.torch_pos = (hm_vec4){ g->dungeon.px, g->dungeon.py + 3.2f, g->dungeon.pz + 4.0f, 38.0f };
    } else {
        u.torch_pos = (hm_vec4){ g->skier.x + sinf(g->skier.heading) * 6.0f, g->skier.y + 3.0f, g->skier.z + cosf(g->skier.heading) * 6.0f, 48.0f };
    }

    hm_gpu_skier_uniforms su;
    su.view_proj     = g->view_proj;
    su.shadow_vp     = g->shadow_vp;
    if (inDungeon) {
        su.pos_heading     = (hm_vec4){ g->dungeon.px, g->dungeon.py, g->dungeon.pz, g->dungeon.pyaw };
        su.pose_params     = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
        su.ground_n_absorb = (hm_vec4){ 0.0f, 1.0f, 0.0f, 0.0f };
    } else {
        su.pos_heading     = (hm_vec4){ g->skier.x, g->skier.y, g->skier.z, g->skier.ski_yaw };
        su.pose_params     = (hm_vec4){ g->skier.lean_angle, g->skier.tuck_amt, g->score.spin_rad, g->score.flip_rad };
        su.ground_n_absorb = (hm_vec4){ g->skier.ground_n.x, g->skier.ground_n.y, g->skier.ground_n.z, g->skier.absorb };
    }
    su.sun_dir_speed = (hm_vec4){ g->sun_dir.x, g->sun_dir.y, g->sun_dir.z, g->skier.speed };
    su.tint_alpha    = (hm_vec4){ 1.0f, 1.0f, 1.0f, 1.0f };

    id<MTLBuffer> activeRiderVB = (g->skier.on_foot || inDungeon) ? self.walkerVB
                                : (g->rider_kind == HM_RIDER_MOUNTED) ? self.mountedVB
                                : (g->rider_kind == HM_RIDER_HORSE)   ? self.horseVB : self.skierVB;
    NSUInteger activeRiderCount = (activeRiderVB == self.walkerVB)  ? self.walkerVertCount
                                : (activeRiderVB == self.mountedVB) ? self.mountedVertCount
                                : (activeRiderVB == self.horseVB)   ? self.horseVertCount : self.skierVertCount;

    /* Copy per-frame dynamic GPU instance buffers (unified memory memcpy) */
    if (g->world.poles_dirty && g->world.pole_count > 0 && self.poleInstanceBuf) {
        memcpy(self.poleInstanceBuf.contents, g->world.poles, (size_t)g->world.pole_count * sizeof(hm_pole_instance));
        g->world.poles_dirty = false;
    }
    if (g->cdlod.visible_count > 0) {
        memcpy(self.patchInstanceBuf.contents, g->cdlod.visible, (size_t)g->cdlod.visible_count * sizeof(hm_cdlod_patch));
    }
    if (g->world.visible_tree_count > 0) {
        memcpy(self.treeInstanceBuf.contents, g->world.visible_trees, (size_t)g->world.visible_tree_count * sizeof(hm_tree_instance));
    }
    if (g->world.shadow_tree_count > 0) {
        memcpy(self.treeShadowBuf.contents, g->world.shadow_trees, (size_t)g->world.shadow_tree_count * sizeof(hm_tree_instance));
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
    if (g->combat.gpu_foe_count > 0) {
        memcpy(self.foeInstanceBuf.contents, g->combat.gpu_foes, (size_t)g->combat.gpu_foe_count * sizeof(hm_gpu_foe));
    }
    if (g->combat.gpu_orb_count > 0) {
        memcpy(self.orbInstanceBuf.contents, g->combat.gpu_orbs, (size_t)g->combat.gpu_orb_count * sizeof(hm_gpu_orb));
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

        /* Shadow-casting trees & alpine boulders near skier */
        if (g->world.shadow_tree_count > 0) {
            [senc setRenderPipelineState:self.treeShadowPipe];
            [senc setCullMode:MTLCullModeNone];
            [senc setVertexBuffer:self.treeVB offset:0 atIndex:0];
            [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [senc setVertexBuffer:self.treeShadowBuf offset:0 atIndex:2];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.treeVertCount
                   instanceCount:(NSUInteger)g->world.shadow_tree_count];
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
        /* Village buildings & kickers */
        if (self.staticWorldVertCount > 0) {
            [senc setRenderPipelineState:self.staticShadowPipe];
            [senc setVertexBuffer:self.staticWorldVB offset:0 atIndex:0];
            [senc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.staticWorldVertCount];
        }
        /* Skier / Horse shadow */
        if (g->cam_mode != HM_CAM_FREE) {
            [senc setRenderPipelineState:self.skierShadowPipe];
            [senc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
            [senc setVertexBytes:&su length:sizeof(su) atIndex:1];
            [senc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
        }
        [senc endEncoding];
    }

    /* ================= PASS 2: Main Alpine Scene OR Underground Dungeon Pass ================= */
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
    [enc setViewport:(MTLViewport){ 0.0, 0.0, vw, vh, 0.0, 1.0 }];

    /* 1. Volumetric Alpine Sky Dome + Sunlit Clouds / Starry Aurora Night */
    [enc setRenderPipelineState:self.skyPipe];
    [enc setDepthStencilState:self.depthOffState];
    [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];

    if (inDungeon) {
        /* Render underground stone chambers, braziers, golden chest & curved blue Ice Escape Tunnel! */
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

        /* Crypt Orc Guards (Room 2) + Crowned Barrow-King (Room 3) inside dungeon */
        if (g->dungeon.mode == HM_CAVE_INSIDE) {
            hm_gpu_foe dguards[HM_DUNGEON_MAX_GUARDS];
            int dgc = 0;
            for (int gi = 0; gi < g->dungeon.guard_count; gi++) {
                const hm_dguard *gd = &g->dungeon.guards[gi];
                if (!gd->alive) continue;
                dguards[dgc++] = (hm_gpu_foe){
                    gd->x, gd->y, gd->z, 1.18f, gd->yaw,
                    1.0f, 1.0f, 1.0f, gd->hp / fmaxf(gd->max_hp, 1.0f), gd->hit_flash, 0.0f, 0.0f
                };
            }
            if (dgc > 0) {
                memcpy(self.foeInstanceBuf.contents, dguards, (size_t)dgc * sizeof(hm_gpu_foe));
                [enc setRenderPipelineState:self.foePipe];
                [enc setVertexBuffer:self.foeVBs[0] offset:0 atIndex:0];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setVertexBuffer:self.foeInstanceBuf offset:0 atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                        vertexCount:self.foeVertCounts[0].unsignedIntegerValue instanceCount:(NSUInteger)dgc];
            }
            if (g->dungeon.boss_alive) {
                hm_gpu_foe boss = {
                    g->dungeon.boss_x, g->dungeon.boss_y, g->dungeon.boss_z, 1.85f, g->dungeon.boss_yaw,
                    1.0f, 1.0f, 1.0f, g->dungeon.boss_hp / fmaxf(g->dungeon.boss_max_hp, 1.0f), g->dungeon.boss_hit_flash, 1.0f, 4.0f
                };
                memcpy((uint8_t *)self.foeInstanceBuf.contents + (size_t)dgc * sizeof(hm_gpu_foe), &boss, sizeof(boss));
                [enc setRenderPipelineState:self.foePipe];
                [enc setVertexBuffer:self.foeVBs[4] offset:0 atIndex:0];
                [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
                [enc setVertexBuffer:self.foeInstanceBuf offset:(NSUInteger)dgc * sizeof(hm_gpu_foe) atIndex:2];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0
                        vertexCount:self.foeVertCounts[4].unsignedIntegerValue instanceCount:1];
            }
        }

        /* Player inside dungeon / ice tunnel */
        [enc setRenderPipelineState:self.skierPipe];
        [enc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
        [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
        [enc endEncoding];
        return;
    }

    /* 2. Sub-Metre GPU CDLOD Terrain (single instanced draw call!) */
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

    /* 3. Instanced Winter Conifer Forest */
    if (g->world.visible_tree_count > 0) {
        [enc setRenderPipelineState:self.treePipe];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:self.treeVB offset:0 atIndex:0];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setVertexBuffer:self.treeInstanceBuf offset:0 atIndex:2];
        [enc setVertexTexture:self.ridgeNearTex atIndex:4];
        [enc setVertexTexture:self.ridgeFarTex  atIndex:5];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc setFragmentTexture:self.shadowMapTex atIndex:7];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:self.treeVertCount
              instanceCount:(NSUInteger)g->world.visible_tree_count];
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

    /* 5. Threewaters Village Chalets, Frozen Lake & Snow Kickers */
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

    /* 6. Expressive Skier / Horse / Horse & Rider */
    if (g->cam_mode != HM_CAM_FREE) {
        [enc setRenderPipelineState:self.skierPipe];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
        [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc setFragmentTexture:self.shadowMapTex atIndex:7];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
    }

    /* 6b. Orc Hunt Foes — each of the 5 archetypes drawn with its own distinct sculpted 3D mesh! */
    if (g->combat.enabled && g->combat.gpu_foe_count > 0) {
        hm_gpu_foe sorted[HM_MAX_FOES];
        int offsets[5] = { 0 }, counts[5] = { 0 };
        int cursor = 0;
        for (int fk = 0; fk < 5; fk++) {
            offsets[fk] = cursor;
            for (int i = 0; i < g->combat.gpu_foe_count; i++) {
                int k = (int)(g->combat.gpu_foes[i].kind_f + 0.5f);
                if (k < 0) k = 0;
                if (k > 4) k = 4;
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
        for (int fk = 0; fk < 5; fk++) {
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
        [enc setRenderPipelineState:self.ghostPipe];
        [enc setDepthStencilState:self.depthReadOnlyState];
        [enc setVertexBuffer:activeRiderVB offset:0 atIndex:0];
        [enc setVertexBytes:&gu length:sizeof(gu) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:activeRiderCount];
    }

    /* 7. Carved Twin Ski Tracks in Snow (Alpha-blended, depth read-only) */
    if (g->world.track_vert_count > 0) {
        [enc setRenderPipelineState:self.trackPipe];
        [enc setDepthStencilState:self.depthReadOnlyState];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:self.trackVB offset:0 atIndex:0];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)g->world.track_vert_count];
    }

    /* 7b. Glowing Weapons Projectiles, Flames, Rockets & Loot Beams */
    if (g->combat.enabled && g->combat.gpu_orb_count > 0) {
        [enc setRenderPipelineState:self.orbPipe];
        [enc setDepthStencilState:self.depthReadOnlyState];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setVertexBuffer:self.orbInstanceBuf offset:0 atIndex:2];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6
              instanceCount:(NSUInteger)g->combat.gpu_orb_count];
    }

    /* 8. Falling Alpine Snow & Dynamic Ski Powder Spray Particles */
    if (g->weather_on && g->world.gpu_particle_count > 0) {
        [enc setRenderPipelineState:self.particlePipe];
        [enc setDepthStencilState:self.depthReadOnlyState];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setVertexBuffer:self.particleBuf offset:0 atIndex:2];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6
              instanceCount:(NSUInteger)g->world.gpu_particle_count];
    }

    [enc endEncoding];
}

- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size {
    (void)view; (void)size;
}

- (void)drawInMTKView:(MTKView *)view {
    uint64_t now = mach_absolute_time();
    uint64_t elapsed_ns = (now - self.lastTick) * self.timebase.numer / self.timebase.denom;
    self.lastTick = now;
    float dt = (float)((double)elapsed_ns * 1e-9);

    /* Poll connected GameController (Xbox / PlayStation / MFi) if present */
    if (self.input && [GCController controllers].count > 0) {
        GCController *pad = [GCController controllers].firstObject;
        GCExtendedGamepad *gp = pad.extendedGamepad;
        if (gp) {
            self.input->steer_axis = gp.leftThumbstick.xAxis.value;
            if (gp.leftThumbstick.yAxis.value > 0.25f) self.input->forward = true;
            if (gp.leftTrigger.value > 0.25f)          self.input->brake = true;
            if (gp.rightTrigger.value > 0.25f)         self.input->fire = true;
            if (gp.buttonA.isPressed)                  self.input->jump = true;
            if (gp.buttonX.isPressed)                  self.input->grab = true;
            if (gp.buttonY.isPressed)                  self.input->interact = true;
        }
    }

    CGSize ds = view.drawableSize;
    hm_game_step(self.game, self.input, dt, (float)ds.width, (float)ds.height);
    if (self.input) {
        self.input->mouse_dx = 0.0f;
        self.input->mouse_dy = 0.0f;
        self.input->interact = false; /* edge-triggered */
    }
    if (self.audio && self.audio->running) {
        hm_audio_update(&self.audio->synth,
                        self.game->skier.speed,
                        self.game->skier.skid,
                        self.game->skier.airborne,
                        self.game->skier.land_impulse);
        hm_audio_trigger(&self.audio->synth,
                         self.game->sfx.gate_chime,
                         self.game->sfx.trick_chime,
                         self.game->sfx.shot,
                         self.game->sfx.boom,
                         self.game->sfx.hit,
                         self.game->sfx.loot);
    }

    id<CAMetalDrawable> drawable = view.currentDrawable;
    MTLRenderPassDescriptor *pass = view.currentRenderPassDescriptor;
    if (!drawable || !pass) return;

    id<MTLCommandBuffer> cb = [self.cmdQueue commandBuffer];
    [self encodeFrameToPass:pass commandBuffer:cb viewportW:(float)ds.width viewportH:(float)ds.height];
    [cb presentDrawable:drawable];
    [cb commit];

    if (++self.hudCounter >= 4 && self.hudLabel) {
        self.hudCounter = 0;
        hm_game *g = self.game;
        const hm_run *r = &g->slice.runs[g->active_run];
        int terrain_tris = g->cdlod.visible_count * HM_CDLOD_PATCH_RES * HM_CDLOD_PATCH_RES * 2;
        float drop_m = fmaxf(0.0f, g->skier.start_y - g->skier.y);
        float gold_t = 0.0f;
        hm_score_medal_times(r, &gold_t, NULL, NULL);
        const char *camName = g->cam_mode == HM_CAM_BEHIND ? "Behind" : (g->cam_mode == HM_CAM_HIGH ? "High" : "Free-Fly");

        NSString *hud;
        if (!g->show_debug_hud) {
            /* Clean, sleek alpine game HUD (press ` for full GPU telemetry & keybind reference) */
            hud = [NSString stringWithFormat:
                @"  %s (%d/%d)  ·  %.0f km/h  ·  Drop %.0fm  ·  %.1fs (Gold %.0fs)  ·  %s  ·  %s\n"
                 "  Score %d (%.1fx)  ·  Gates %d/%d  ·  Gold %d  ·  Shards %d/3  ·  Orcs: %s  ·  [`] Help/Perf",
                hm_run_label(r), g->active_run + 1, g->slice.run_count,
                g->skier.speed * 3.6f, drop_m, g->score.run_time, gold_t,
                g->skier.on_foot ? "On Foot" : hm_game_rider_name(g->rider_kind),
                hm_game_weather_name(g->weather),
                g->score.score, g->score.flow, g->score.gates_hit, g->score.gates_total,
                g->score.gold, g->score.shards,
                g->combat.enabled ? hm_weapon_name(g->combat.weapon) : "OFF"];
            NSRect f = self.hudLabel.frame;
            if (fabs(f.size.height - 46.0) > 1.0) {
                self.hudLabel.frame = NSMakeRect(16, self.hudLabel.superview.bounds.size.height - 62, 820, 46);
            }
        } else {
            hud = [NSString stringWithFormat:
                @"GRAND HORSE MOUNTAIN  (Native C11 + Metal · %s · %s · %s · MouseSteer: %s)\n"
                 "Run: %s (%d/%d)  Time: %.1fs (Gold %.0fs)  Drop: %.0fm  Speed: %.0f km/h  Gates: %d/%d  Score: %d (%.1fx)  Gold: %d  Shards: %d/3  HP: %.0f\n"
                 "Arms: %s (%s)  Slain: %d  LOD: %s (%.2fx, 0.25m<=%.0fm)  Mat: %s  Perf: %.0f FPS (%.2f ms, %.2fM tris)\n"
                 "[WASD/Arrows] Steer/Tuck  [Shift] Brake  [Space] Jump  [,] MouseSteer  [K] Mount  [X] Weather/Night  [O] Orcs  [Z/Click] Fire  [B] Arms  [Tab] Lock\n"
                 "[E] Interact  [T] Walk/Skis  [V] Threewaters  [Y] Cave  [J] Frost King  [P] Next Piste  [R/Enter] Restart  [1-7] LOD  [U] Ultra+  [I] Map  [`] Compact HUD",
                hm_game_rider_name(g->rider_kind),
                hm_game_weather_name(g->weather),
                g->skier.on_foot ? "On Foot" : (g->dungeon.mode != HM_CAVE_NONE ? "Dungeon" : camName),
                g->mouse_steer ? "ON" : "OFF",
                hm_run_label(r), g->active_run + 1, g->slice.run_count,
                g->score.run_time, gold_t, drop_m, g->skier.speed * 3.6f,
                g->score.gates_hit, g->score.gates_total,
                g->score.score, g->score.flow, g->score.gold, g->score.shards, g->combat.player_hp,
                hm_weapon_name(g->combat.weapon), g->combat.enabled ? "ON" : "OFF", g->score.foes_slain,
                hm_game_lod_name(g), g->lod_scale, g->cdlod.ranges[0],
                g->ultra_materials ? "Ultra+" : "Standard",
                g->fps_smooth, g->frame_ms, (float)terrain_tris / 1000000.0f];
            NSRect f = self.hudLabel.frame;
            if (fabs(f.size.height - 104.0) > 1.0) {
                self.hudLabel.frame = NSMakeRect(16, self.hudLabel.superview.bounds.size.height - 120, 1080, 104);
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

/* ---------------- Live Corner Minimap (All 6 Pistes, Player, Foes, Village & Cave) ---------------- */

@interface HMMinimapView : NSView
@property (nonatomic, assign) hm_game *game;
@end

@implementation HMMinimapView
- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    hm_game *g = self.game;
    if (!g || g->slice.run_count <= 0) return;

    [[NSColor colorWithCalibratedRed:0.04 green:0.07 blue:0.13 alpha:0.74] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:10 yRadius:10] fill];
    [[NSColor colorWithCalibratedWhite:0.85 alpha:0.25] setStroke];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1) xRadius:9 yRadius:9] stroke];

    /* Map near_grid bounds into North-Up minimap rectangle (-Z = North = Top of NSView!) */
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

    /* Draw all 6 pistes */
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

    /* Threewaters Frozen Tarn & Village Square markers */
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

    /* Active run cave mouth (orange dot) */
    if (g->active_run < g->dungeon.mouth_count) {
        hm_vec3 mp = g->dungeon.mouth_pos[g->active_run];
        NSPoint cp = toPt(mp.x, mp.z);
        [[NSColor colorWithCalibratedRed:1.0 green:0.45 blue:0.12 alpha:0.95] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cp.x - 3.5, cp.y - 3.5, 7, 7)] fill];
    }

    /* Nearby live foes (red dots) */
    if (g->combat.enabled) {
        [[NSColor colorWithCalibratedRed:0.95 green:0.22 blue:0.22 alpha:0.9] setFill];
        for (int i = 0; i < g->combat.gpu_foe_count; i++) {
            NSPoint fp = toPt(g->combat.gpu_foes[i].x, g->combat.gpu_foes[i].z);
            NSRectFill(NSMakeRect(fp.x - 1.8, fp.y - 1.8, 3.6, 3.6));
        }
    }

    /* Live player dot + North-Up heading arrow */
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

/* ---------------- Interactive MTKView Subclass ---------------- */

@interface HMView : MTKView
@property (nonatomic, assign) hm_game *game;
@property (nonatomic, assign) hm_input *input;
@property (nonatomic, assign) hm_macos_audio *audio;
@end

@implementation HMView

- (BOOL)acceptsFirstResponder { return YES; }

- (void)setKey:(unsigned short)code down:(BOOL)down {
    hm_input *in = self.input;
    switch (code) {
        case 0: case 123: in->left = down; break;      /* A / Left */
        case 2: case 124: in->right = down; break;     /* D / Right */
        case 13: case 126: in->forward = down; break;  /* W / Up */
        case 1: case 125: in->brake = down; break;     /* S / Down */
        case 49: in->jump = down; break;               /* Space */
        case 6:  in->fire = down; break;               /* Z = Fire weapon */
        case 12: in->grab = down; in->free_down = down; break; /* Q = Grab / Free-Down */
        case 14: in->free_up = down; break;            /* E = Interact / Free-Up */
        default: break;
    }
}

- (void)keyDown:(NSEvent *)ev {
    [self setKey:ev.keyCode down:YES];
    if (ev.isARepeat && ev.keyCode != 33 && ev.keyCode != 30) return;
    hm_game *g = self.game;
    switch (ev.keyCode) {
        case 18: hm_game_set_lod_preset(g, 0); break;             /* 1 Low */
        case 19: hm_game_set_lod_preset(g, 1); break;             /* 2 Normal */
        case 20: hm_game_set_lod_preset(g, 2); break;             /* 3 High */
        case 21: hm_game_set_lod_preset(g, 3); break;             /* 4 Ultra */
        case 23: hm_game_set_lod_preset(g, 4); break;             /* 5 Extreme */
        case 22: hm_game_set_lod_preset(g, 5); break;             /* 6 Insane */
        case 26: hm_game_set_lod_preset(g, 6); break;             /* 7 Sub-Metre+ */
        case 33: hm_game_adjust_lod(g, -0.25f); break;            /* [ */
        case 30: hm_game_adjust_lod(g,  0.25f); break;            /* ] */
        case 5:  g->micro_detail = !g->micro_detail; break;       /* G */
        case 32: g->ultra_materials = !g->ultra_materials; break; /* U */
        case 4:  g->shadows_on   = !g->shadows_on;   break;       /* H */
        case 45: g->weather_on   = !g->weather_on;   break;       /* N */
        case 7:  hm_game_cycle_weather(g); break;                 /* X = Weather / Aurora Night */
        case 40: hm_game_cycle_rider(g); break;                   /* K = Horse & Rider / Skier / Horse */
        case 31: hm_game_toggle_orcs(g); break;                   /* O = Orc Hunt toggle */
        case 11: hm_combat_cycle_weapon(&g->combat); break;       /* B = Next weapon */
        case 48: hm_combat_cycle_target(&g->combat, hm_v3(g->skier.x, g->skier.y, g->skier.z)); break; /* Tab = Lock foe */
        case 14: self.input->interact = true; break;              /* E = Interact (Village / Cave / Chest) */
        case 17: g->skier.on_foot = !g->skier.on_foot; break;     /* T = On-Foot / Skis toggle */
        case 2:  break;                                           /* D is right; use Y (16) or cave mouth [E] */
        case 16: hm_game_enter_cave(g); break;                    /* Y = Enter/Exit Mountain Cave */
        case 38: hm_game_summon_king(g); break;                   /* J = Summon Frost King Finale! */
        case 34: g->minimap_on = !g->minimap_on; break;           /* I = Minimap toggle */
        case 43: /* , = Toggle Mouse Steering (matching browser pointer steer!) */
            g->mouse_steer = !g->mouse_steer;
            hm_score_banner(&g->score, g->mouse_steer ? "MOUSE STEERING: ON" : "MOUSE STEERING: OFF",
                            g->mouse_steer ? "Move cursor left/right to carve, up to tuck" : "Using keyboard WASD / Arrow keys", 2.4f);
            break;
        case 50: g->show_debug_hud = !g->show_debug_hud; break;   /* ` = Toggle Full Telemetry & Help Overlay */
        case 36: /* Enter/Return = Restart run (or stand up after crash) */
            if (g->skier.fallen) { g->skier.fallen = false; g->skier.lean_angle = 0.0f; g->skier.grace_timer = 1.4f; }
            else hm_game_reset_run(g, g->active_run);
            break;
        case 37: g->lod_heatmap  = !g->lod_heatmap;  break;       /* L */
        case 3:  g->wireframe    = !g->wireframe;    break;       /* F */
        case 8:  g->cam_mode = (hm_cam_mode)((g->cam_mode + 1) % 3); break; /* C */
        case 35: hm_game_reset_run(g, g->active_run + 1); break;  /* P */
        case 15: hm_game_reset_run(g, g->active_run); break;      /* R */
        case 9:  hm_game_goto_village(g); break;                  /* V */
        case 46: if (self.audio) self.audio->synth.muted = !self.audio->synth.muted; break; /* M */
        case 53: [NSApp terminate:nil]; break;                   /* Esc */
        default: break;
    }
}

- (void)keyUp:(NSEvent *)ev {
    [self setKey:ev.keyCode down:NO];
}

- (void)flagsChanged:(NSEvent *)ev {
    self.input->brake = (ev.modifierFlags & NSEventModifierFlagShift) != 0;
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *ta in self.trackingAreas) [self removeTrackingArea:ta];
    NSTrackingArea *area = [[NSTrackingArea alloc] initWithRect:self.bounds
                                                        options:(NSTrackingActiveInKeyWindow | NSTrackingMouseMoved | NSTrackingInVisibleRect)
                                                          owner:self userInfo:nil];
    [self addTrackingArea:area];
}

- (void)mouseMoved:(NSEvent *)ev {
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    float w = fmaxf((float)self.bounds.size.width, 1.0f);
    float h = fmaxf((float)self.bounds.size.height, 1.0f);
    self.input->mouse_steer_x = hm_clampf((float)(p.x / w) * 2.0f - 1.0f, -1.0f, 1.0f);
    self.input->mouse_steer_y = hm_clampf((float)(p.y / h) * 2.0f - 1.0f, -1.0f, 1.0f);
}

- (void)mouseDown:(NSEvent *)ev {
    (void)ev;
    self.input->mouse_look = true;
    if (self.game->cam_mode != HM_CAM_FREE && self.game->combat.enabled) self.input->fire = true;
}
- (void)mouseUp:(NSEvent *)ev {
    (void)ev;
    self.input->mouse_look = false;
    self.input->fire = false;
}
- (void)mouseDragged:(NSEvent *)ev {
    self.input->mouse_dx += (float)ev.deltaX;
    self.input->mouse_dy += (float)ev.deltaY;
}

@end

/* ---------------- Headless Metal Self-Test ---------------- */

static int run_self_test(const char *slope_path, const char *village_path, NSString *shader_path, NSString *bake_path) {
    printf("=== Grand Horse Mountain Native C11 + Metal Self-Test (Full siteMaterial/cragOf + Ultra+) ===\n");
    hm_game game;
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
    printf("  World: %d trees, %d boulders, %d poles/gates, %d kickers, %d Threewaters houses (lake=%s)\n",
           game.world.total_trees, game.world.total_boulders, game.world.pole_count,
           game.world.kicker_count, game.world.house_count, game.world.lake.valid ? "YES" : "NO");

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
    printf("GPU Pipeline Compile + 1024x1024 Crag/Turf Compute Bake: %.1f ms\n", bake_ms);
    printf("  Models loaded: Skier=%lu, Walker=%lu, Horse=%lu, Mounted=%lu tris | Foes: Orc=%lu, Goblin=%lu, Wolf=%lu, Yeti=%lu, King=%lu tris\n",
           (unsigned long)(ren.skierVertCount / 3), (unsigned long)(ren.walkerVertCount / 3),
           (unsigned long)(ren.horseVertCount / 3), (unsigned long)(ren.mountedVertCount / 3),
           (unsigned long)(ren.foeVertCounts[0].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[1].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[2].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[3].unsignedIntegerValue / 3),
           (unsigned long)(ren.foeVertCounts[4].unsignedIntegerValue / 3));

    /* Gameplay & Content Parity Assertions */
    printf("  Parity Checks: Run0='%s' (gates=%d), Tarn=(%.0fx%.0fm, bridge=%s, jetty=%s, rink=%s, huts=%d), OrcsDefault=%s\n",
           hm_run_label(&game.slice.runs[0]), game.score.gates_total,
           game.world.lake.rx * 2.0f, game.world.lake.rz * 2.0f,
           game.world.lake.has_bridge ? "YES" : "NO", game.world.lake.has_jetty ? "YES" : "NO",
           game.world.lake.has_rink ? "YES" : "NO", game.world.lake.hut_count,
           game.combat.enabled ? "ON" : "OFF");
    if (game.world.lake.valid && (game.world.lake.rx > 40.0f || !game.world.lake.has_bridge)) {
        fprintf(stderr, "FAIL: Threewaters lake geometry mismatch (rx=%.1f)\n", game.world.lake.rx);
        hm_game_free(&game); return 1;
    }
    if (game.score.gates_total <= 0 || game.score.gates_total > 40) {
        fprintf(stderr, "FAIL: Per-run gate count out of expected bounds (%d)\n", game.score.gates_total);
        hm_game_free(&game); return 1;
    }
    /* Verify carving left increases heading & lean_angle positively, and downhill gravity accelerates skier */
    float hdg0 = game.skier.heading, spd0 = game.skier.speed;
    hm_input steer_l = { 0 }; steer_l.left = true; steer_l.forward = true;
    for (int f = 0; f < 30; f++) hm_game_step(&game, &steer_l, 1.0f / 60.0f, 1440.0f, 900.0f);
    if (game.skier.heading <= hdg0 || game.skier.lean_angle <= 0.0f || game.skier.speed <= spd0) {
        fprintf(stderr, "FAIL: Physics sanity check failed (dh=%.3f, lean=%.3f, spd=%.2f->%.2f)\n",
                game.skier.heading - hdg0, game.skier.lean_angle, spd0, game.skier.speed);
        hm_game_free(&game); return 1;
    }
    /* Verify Threewaters house collision works */
    if (game.world.house_count > 0) {
        const hm_house *h0 = &game.world.houses[0];
        hm_hit_info hh = hm_world_collide_house(&game.world, h0->x, h0->z, h0->y + 1.0f, 0.5f);
        if (!hh.hit) {
            fprintf(stderr, "FAIL: House collision query missed building center!\n");
            hm_game_free(&game); return 1;
        }
    }
    hm_game_reset_run(&game, 0);

    MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1440 height:900 mipmapped:NO];
    cd.usage = MTLTextureUsageRenderTarget;
    cd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> colorRT = [dev newTextureWithDescriptor:cd];

    MTLTextureDescriptor *dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:1440 height:900 mipmapped:NO];
    dd.usage = MTLTextureUsageRenderTarget;
    dd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depthRT = [dev newTextureWithDescriptor:dd];

    hm_input zero_in = { 0 };
    for (int preset = 0; preset < 7; preset++) {
        hm_game_set_lod_preset(&game, preset);
        uint64_t s0 = mach_absolute_time();
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        double sel_ms = (double)((mach_absolute_time() - s0) * tb.numer / tb.denom) * 1e-6;

        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = colorRT;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0.2, 0.4, 0.7, 1.0);
        pass.depthAttachment.texture = depthRT;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionDontCare;
        pass.depthAttachment.clearDepth = 1.0;

        uint64_t g0 = mach_absolute_time();
        id<MTLCommandBuffer> cb = [ren.cmdQueue commandBuffer];
        [ren encodeFrameToPass:pass commandBuffer:cb viewportW:1440.0f viewportH:900.0f];
        [cb commit];
        [cb waitUntilCompleted];
        double gpu_ms = (double)((mach_absolute_time() - g0) * tb.numer / tb.denom) * 1e-6;
        if (cb.error) {
            fprintf(stderr, "FAIL: GPU command buffer error: %s\n", cb.error.localizedDescription.UTF8String);
            hm_game_free(&game);
            return 1;
        }
        int tris = game.cdlod.visible_count * HM_CDLOD_PATCH_RES * HM_CDLOD_PATCH_RES * 2;
        printf("  LOD %-10s (%4.2fx, 0.25m<=%3.0fm, 1m<=%4.0fm): %4d patches (%5.2fM tris)  trees=%4d  CPU=%.2fms  GPU=%.2fms\n",
               hm_game_lod_name(&game), game.lod_scale, game.cdlod.ranges[0], game.cdlod.ranges[2],
               game.cdlod.visible_count, (double)tris / 1e6, game.world.visible_tree_count, sel_ms, gpu_ms);
    }

    /* Smoke-test Aurora Night, Combat + Frost King, Village & Underground Cave/Dungeon render paths */
    hm_game_set_lod_preset(&game, 2);
    hm_game_cycle_weather(&game); /* Snow -> Whiteout */
    hm_game_cycle_weather(&game); /* Whiteout -> Aurora Night */
    hm_game_summon_king(&game);
    hm_input fire_in = { 0 };
    fire_in.fire = true;
    hm_game_step(&game, &fire_in, 1.0f / 60.0f, 1440.0f, 900.0f);

    MTLRenderPassDescriptor *pNight = [MTLRenderPassDescriptor renderPassDescriptor];
    pNight.colorAttachments[0].texture = colorRT;
    pNight.colorAttachments[0].loadAction = MTLLoadActionClear;
    pNight.colorAttachments[0].storeAction = MTLStoreActionStore;
    pNight.depthAttachment.texture = depthRT;
    pNight.depthAttachment.loadAction = MTLLoadActionClear;
    pNight.depthAttachment.storeAction = MTLStoreActionDontCare;
    pNight.depthAttachment.clearDepth = 1.0;
    id<MTLCommandBuffer> cbN = [ren.cmdQueue commandBuffer];
    [ren encodeFrameToPass:pNight commandBuffer:cbN viewportW:1440.0f viewportH:900.0f];
    [cbN commit];
    [cbN waitUntilCompleted];
    if (cbN.error) { fprintf(stderr, "FAIL: Night/Combat GPU error\n"); hm_game_free(&game); return 1; }
    printf("  Aurora Night + Combat + Frost King + Horse/Rider render: OK (foes=%d, orbs=%d)\n",
           game.combat.gpu_foe_count, game.combat.gpu_orb_count);

    hm_game_enter_cave(&game);
    hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
    id<MTLCommandBuffer> cbD = [ren.cmdQueue commandBuffer];
    [ren encodeFrameToPass:pNight commandBuffer:cbD viewportW:1440.0f viewportH:900.0f];
    [cbD commit];
    [cbD waitUntilCompleted];
    if (cbD.error) { fprintf(stderr, "FAIL: Dungeon GPU error\n"); hm_game_free(&game); return 1; }
    printf("  Underground Cave Dungeon & Ice Escape Tunnel render: OK\n");

    hm_game_free(&game);
    printf("=== SELF-TEST PASSED ===\n");
    return 0;
}

/* ---------------- App Entry Point ---------------- */

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        const char *slope_path = "../slopes/g2.json";
        const char *village_path = "../slopes/g2-threewaters.json";
        bool self_test = false;
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--self-test") == 0) self_test = true;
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
        if (!dev) {
            fprintf(stderr, "Error: Metal GPU required.\n");
            return 1;
        }

        NSRect rect = NSMakeRect(80, 80, 1440, 900);
        NSWindow *win = [[NSWindow alloc]
            initWithContentRect:rect
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                 NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.title = @"Grand Horse Mountain — Native C11 + Metal (Sub-Metre CDLOD)";

        HMView *mtkView = [[HMView alloc] initWithFrame:rect device:dev];
        mtkView.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
        mtkView.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
        mtkView.preferredFramesPerSecond = 120;
        mtkView.clearColor = MTLClearColorMake(0.2, 0.4, 0.7, 1.0);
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

        NSTextField *hud = [[NSTextField alloc] initWithFrame:NSMakeRect(16, rect.size.height - 62, 820, 46)];
        hud.editable = NO; hud.selectable = NO; hud.bezeled = NO; hud.drawsBackground = YES;
        hud.backgroundColor = [NSColor colorWithCalibratedRed:0.04 green:0.07 blue:0.12 alpha:0.68];
        hud.textColor = [NSColor colorWithCalibratedWhite:0.96 alpha:1.0];
        hud.font = [NSFont monospacedSystemFontOfSize:12.0 weight:NSFontWeightMedium];
        hud.autoresizingMask = NSViewMinYMargin | NSViewMaxXMargin;
        hud.wantsLayer = YES; hud.layer.cornerRadius = 8.0;
        [mtkView addSubview:hud];
        ren.hudLabel = hud;

        /* Centered Event / Trick / Medal Banner */
        NSTextField *banner = [[NSTextField alloc] initWithFrame:NSMakeRect((rect.size.width - 560) * 0.5, rect.size.height - 196, 560, 56)];
        banner.editable = NO; banner.selectable = NO; banner.bezeled = NO; banner.drawsBackground = YES;
        banner.alignment = NSTextAlignmentCenter;
        banner.backgroundColor = [NSColor colorWithCalibratedRed:0.06 green:0.11 blue:0.20 alpha:0.78];
        banner.textColor = [NSColor colorWithCalibratedRed:1.0 green:0.92 blue:0.58 alpha:1.0];
        banner.font = [NSFont systemFontOfSize:15.0 weight:NSFontWeightBold];
        banner.autoresizingMask = NSViewMinYMargin | NSViewMinXMargin | NSViewMaxXMargin;
        banner.wantsLayer = YES; banner.layer.cornerRadius = 10.0;
        banner.hidden = YES;
        [mtkView addSubview:banner];
        ren.bannerLabel = banner;

        /* Bottom Context Interaction Prompt (Village Stations / Caves / Bosses) */
        NSTextField *prompt = [[NSTextField alloc] initWithFrame:NSMakeRect((rect.size.width - 680) * 0.5, 22, 680, 34)];
        prompt.editable = NO; prompt.selectable = NO; prompt.bezeled = NO; prompt.drawsBackground = YES;
        prompt.alignment = NSTextAlignmentCenter;
        prompt.backgroundColor = [NSColor colorWithCalibratedRed:0.05 green:0.09 blue:0.16 alpha:0.82];
        prompt.textColor = [NSColor colorWithCalibratedRed:0.65 green:0.95 blue:1.0 alpha:1.0];
        prompt.font = [NSFont systemFontOfSize:13.5 weight:NSFontWeightSemibold];
        prompt.autoresizingMask = NSViewMaxYMargin | NSViewMinXMargin | NSViewMaxXMargin;
        prompt.wantsLayer = YES; prompt.layer.cornerRadius = 8.0;
        prompt.hidden = YES;
        [mtkView addSubview:prompt];
        ren.promptLabel = prompt;

        /* Top-Right Live Corner Minimap */
        HMMinimapView *mini = [[HMMinimapView alloc] initWithFrame:NSMakeRect(rect.size.width - 216, rect.size.height - 216, 200, 200)];
        mini.game = &game;
        mini.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin;
        [mtkView addSubview:mini];
        ren.minimapView = mini;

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
