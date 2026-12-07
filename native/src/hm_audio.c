#include "hm_audio.h"

#include <math.h>
#include <string.h>

static inline float fast_noise(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return ((float)(x & 0x00FFFFFF) / 8388608.0f) - 1.0f;
}

void hm_audio_init(hm_audio *a, float sample_rate) {
    memset(a, 0, sizeof(*a));
    a->sample_rate = sample_rate > 8000.0f ? sample_rate : 48000.0f;
    a->rng_state = 0x51A09E3Bu;
    a->chime_freq = 880.0f;
}

void hm_audio_update(hm_audio *a, float speed, float skid, bool airborne, float land_impulse) {
    a->speed = speed;
    a->skid = skid;
    a->air = airborne ? 1.0f : 0.0f;
    if (land_impulse > 0.05f && land_impulse > a->thump_env) {
        a->thump_env = land_impulse;
        a->thump_phase = 0.0f;
    }
}

void hm_audio_trigger(hm_audio *a, bool gate_chime, bool trick_chime, bool shot, bool boom, bool hit, bool loot) {
    if (gate_chime)  { a->chime_env = 0.55f; a->chime_freq = 784.0f;  a->chime_phase = 0.0f; }
    if (trick_chime) { a->chime_env = 0.72f; a->chime_freq = 1046.5f; a->chime_phase = 0.0f; }
    if (shot)        { a->shot_env = 0.78f; }
    if (hit)         { a->thump_env = fmaxf(a->thump_env, 0.55f); }
    if (boom)        { a->boom_env = 1.0f; a->boom_phase = 0.0f; }
    if (loot)        { a->loot_env = 0.65f; a->loot_phase = 0.0f; a->loot_t = 0.0f; }
}

void hm_audio_render(hm_audio *a, float *out_stereo, int frames) {
    if (a->muted) {
        memset(out_stereo, 0, (size_t)frames * 2 * sizeof(float));
        return;
    }

    float sr = a->sample_rate;
    float spd = a->speed < 0.0f ? 0.0f : (a->speed > 45.0f ? 45.0f : a->speed);
    float norm_spd = spd / 35.0f;
    float on_ground = 1.0f - a->air;

    float ski_fc = 650.0f + norm_spd * 2100.0f;
    float ski_f = 2.0f * sinf(3.14159265f * (ski_fc / sr));
    float ski_gain = on_ground * fminf(1.0f, norm_spd * 1.15f) * 0.13f;

    float edge_fc = 1400.0f + norm_spd * 1800.0f;
    float edge_f = 2.0f * sinf(3.14159265f * (edge_fc / sr));
    float edge_gain = on_ground * a->skid * fminf(1.0f, norm_spd * 1.5f) * 0.16f;

    float wind_fc = 140.0f + norm_spd * norm_spd * 620.0f;
    float wind_alpha = fminf(0.8f, (2.0f * 3.14159265f * wind_fc) / sr);
    float wind_gain = (0.015f + norm_spd * norm_spd * 0.20f);

    float thump_decay = expf(-11.0f / sr);
    float chime_decay = expf(-6.5f / sr);
    float shot_decay  = expf(-42.0f / sr);
    float boom_decay  = expf(-3.8f / sr);
    float loot_decay  = expf(-4.5f / sr);
    float inv_sr = 1.0f / sr;

    for (int i = 0; i < frames; i++) {
        float n0 = fast_noise(&a->rng_state);
        float n1 = fast_noise(&a->rng_state);

        float hp = n0 - a->ski_lp - 0.55f * a->ski_bp;
        a->ski_bp += ski_f * hp;
        a->ski_lp += ski_f * a->ski_bp;
        float s_ski = a->ski_bp * ski_gain;

        float ehp = n1 - a->edge_lp - 0.35f * a->edge_bp;
        a->edge_bp += edge_f * ehp;
        a->edge_lp += edge_f * a->edge_bp;
        float s_edge = a->edge_bp * edge_gain;

        a->wind_lp += wind_alpha * (n0 - a->wind_lp);
        float s_wind = a->wind_lp * wind_gain;

        float sfx = 0.0f;
        if (a->thump_env > 0.001f) {
            a->thump_phase += 6.2831853f * 68.0f * inv_sr;
            sfx += (sinf(a->thump_phase) * 0.7f + a->wind_lp * 0.5f) * a->thump_env * 0.42f;
            a->thump_env *= thump_decay;
        }
        if (a->chime_env > 0.001f) {
            a->chime_phase += 6.2831853f * a->chime_freq * inv_sr;
            sfx += (sinf(a->chime_phase) * 0.65f + sinf(a->chime_phase * 1.5f) * 0.35f) * a->chime_env * 0.28f;
            a->chime_env *= chime_decay;
        }
        if (a->shot_env > 0.002f) {
            sfx += (n1 * 0.75f + sinf(a->shot_env * 40.0f) * 0.25f) * a->shot_env * 0.36f;
            a->shot_env *= shot_decay;
        }
        if (a->boom_env > 0.002f) {
            a->boom_phase += 6.2831853f * (48.0f + a->boom_env * 35.0f) * inv_sr;
            sfx += (sinf(a->boom_phase) * 0.6f + a->wind_lp * 0.8f) * a->boom_env * 0.55f;
            a->boom_env *= boom_decay;
        }
        if (a->loot_env > 0.002f) {
            a->loot_t += inv_sr;
            float lf = a->loot_t < 0.08f ? 659.25f : (a->loot_t < 0.16f ? 880.0f : 1318.5f);
            a->loot_phase += 6.2831853f * lf * inv_sr;
            sfx += sinf(a->loot_phase) * a->loot_env * 0.24f;
            a->loot_env *= loot_decay;
        }

        float l = s_ski + s_edge * 0.9f + s_wind + sfx;
        float r = s_ski * 0.95f + s_edge + s_wind * 1.05f + sfx;
        out_stereo[i * 2 + 0] = tanhf(l);
        out_stereo[i * 2 + 1] = tanhf(r);
    }
}
