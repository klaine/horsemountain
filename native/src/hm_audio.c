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
    a->next_drip = 1.2f;
    a->next_rumble = 9.0f;
    a->drip_freq = 1480.0f;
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

void hm_audio_set_cave(hm_audio *a, bool in_cave, float boss_near) {
    a->in_cave = in_cave;
    a->boss_near = boss_near < 0.0f ? 0.0f : (boss_near > 1.0f ? 1.0f : boss_near);
}

void hm_audio_trigger(hm_audio *a, int weapon_kind, bool gate_chime, bool trick_chime, bool shot, bool boom, bool hit, bool loot) {
    if (gate_chime)  { a->chime_env = 0.55f; a->chime_freq = 784.0f;  a->chime_phase = 0.0f; }
    if (trick_chime) { a->chime_env = 0.72f; a->chime_freq = 1046.5f; a->chime_phase = 0.0f; }
    if (shot)        { a->shot_weapon = weapon_kind; a->shot_env = 1.0f; a->shot_phase = 0.0f; a->shot_t = 0.0f; }
    if (hit)         { a->thump_env = fmaxf(a->thump_env, 0.58f); }
    if (boom)        { a->boom_env = 1.0f; a->boom_phase = 0.0f; }
    if (loot)        { a->loot_env = 0.65f; a->loot_phase = 0.0f; a->loot_t = 0.0f; }
}

void hm_audio_set_weather(hm_audio *a, float gale) {
    a->gale = gale < 0.0f ? 0.0f : (gale > 1.0f ? 1.0f : gale);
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

    float wind_fc = 140.0f + norm_spd * norm_spd * 620.0f + a->gale * 260.0f;
    float wind_alpha = fminf(0.8f, (2.0f * 3.14159265f * wind_fc) / sr);
    float wind_gain = (0.015f + norm_spd * norm_spd * 0.20f + a->gale * 0.14f);

    float thump_decay  = expf(-11.0f / sr);
    float chime_decay  = expf(-6.5f / sr);
    float boom_decay   = expf(-3.8f / sr);
    float loot_decay   = expf(-4.5f / sr);
    float drip_decay   = expf(-38.0f / sr);
    float rumble_decay = expf(-1.2f / sr);
    float shot_decays[7] = {
        expf(-11.5f / sr), expf(-36.0f / sr), expf(-13.0f / sr),
        expf(-14.0f / sr), expf(-54.0f / sr), expf(-9.5f / sr), expf(-8.0f / sr),
    };
    float inv_sr = 1.0f / sr;

    /* `CaveEcho` delay tap (~0.23 s stone echo, 0.42 feedback, 2200 Hz lowpass) */
    int delay_samps = (int)(0.23f * sr);
    if (delay_samps >= HM_ECHO_BUF_LEN) delay_samps = HM_ECHO_BUF_LEN - 1;
    float echo_lp_a = fminf(0.9f, (2.0f * 3.14159265f * 2200.0f) * inv_sr);

    for (int i = 0; i < frames; i++) {
        float n0 = fast_noise(&a->rng_state);
        float n1 = fast_noise(&a->rng_state);

        float cave_tgt = a->in_cave ? 1.0f : 0.0f;
        a->cave_blend += (cave_tgt - a->cave_blend) * (3.0f * inv_sr);
        float out_env = 1.0f - a->cave_blend * 0.85f;

        float hp = n0 - a->ski_lp - 0.55f * a->ski_bp;
        a->ski_bp += ski_f * hp;
        a->ski_lp += ski_f * a->ski_bp;
        float s_ski = a->ski_bp * ski_gain * out_env;

        float ehp = n1 - a->edge_lp - 0.35f * a->edge_bp;
        a->edge_bp += edge_f * ehp;
        a->edge_lp += edge_f * a->edge_bp;
        float s_edge = a->edge_bp * edge_gain * out_env;

        a->wind_lp += wind_alpha * (n0 - a->wind_lp);
        float s_wind = a->wind_lp * wind_gain * out_env;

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

        /* 7 Distinct Per-Weapon `GunSound` Voices (`slopeGun.ts`)! */
        if (a->shot_env > 0.0015f) {
            a->shot_t += inv_sr;
            int w = a->shot_weapon;
            float decay = 40.0f;
            float ws = 0.0f;
            if (w == 0) {
                /* Sword: crisp steel air whoosh + high shimmer */
                float fc = 550.0f + a->shot_env * 1650.0f;
                a->shot_lp += fminf(0.85f, 6.2831853f * fc * inv_sr) * (n1 - a->shot_lp);
                a->shot_phase += 6.2831853f * (340.0f + a->shot_env * 420.0f) * inv_sr;
                ws = ((n1 - a->shot_lp) * 0.55f + sinf(a->shot_phase) * 0.22f) * a->shot_env * 0.36f;
                decay = 11.5f;
            } else if (w == 1) {
                /* Pistol: tight punchy crack */
                a->shot_phase += 6.2831853f * (95.0f + a->shot_env * 180.0f) * inv_sr;
                ws = (n1 * 0.72f + sinf(a->shot_phase) * 0.42f) * a->shot_env * 0.42f;
                decay = 36.0f;
            } else if (w == 2) {
                /* Shotgun: heavy chest-thump boom + wide scatter blast */
                a->shot_phase += 6.2831853f * (42.0f + a->shot_env * 115.0f) * inv_sr;
                a->shot_lp += 0.14f * (n1 - a->shot_lp);
                ws = (sinf(a->shot_phase) * 0.65f + a->shot_lp * 1.15f + n0 * 0.45f) * a->shot_env * 0.56f;
                decay = 13.0f;
            } else if (w == 3) {
                /* Flamethrower: roaring band-pass liquid fire jet + sputter */
                a->shot_lp += 0.075f * (n0 - a->shot_lp);
                float sput = (fabsf(n1) > 0.94f) ? n1 * 0.5f : 0.0f;
                ws = (a->shot_lp * 1.4f + sput) * a->shot_env * 0.32f;
                decay = 14.0f;
            } else if (w == 4) {
                /* Tommy gun: rapid crisp mechanical staccato rattle */
                a->shot_phase += 6.2831853f * (160.0f + a->shot_env * 240.0f) * inv_sr;
                ws = (n1 * 0.68f + sinf(a->shot_phase) * 0.32f) * a->shot_env * 0.34f;
                decay = 54.0f;
            } else if (w == 5) {
                /* Lightning gun: electric 120 Hz saw-buzz + high-voltage crackling arc! */
                a->shot_phase += 120.0f * inv_sr;
                if (a->shot_phase > 1.0f) a->shot_phase -= 1.0f;
                float saw = a->shot_phase * 2.0f - 1.0f;
                float crackle = (fabsf(n1) > 0.86f) ? n1 * 1.25f : n0 * 0.35f;
                ws = (saw * 0.45f + crackle * 0.70f) * a->shot_env * 0.44f;
                decay = 9.5f;
            } else {
                /* Bazooka: hollow launch tube thump + rocket whoosh */
                a->shot_phase += 6.2831853f * (52.0f + a->shot_env * 120.0f) * inv_sr;
                a->shot_lp += 0.09f * (n0 - a->shot_lp);
                ws = (sinf(a->shot_phase) * 0.72f + a->shot_lp * 1.35f) * a->shot_env * 0.54f;
                decay = 8.0f;
            }
            sfx += ws;
            int wi = (a->shot_weapon >= 0 && a->shot_weapon < 7) ? a->shot_weapon : 0;
            a->shot_env *= shot_decays[wi];
            (void)decay;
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

        /* Exact `CaveEcho` (`slopeEcho.ts`): echoing drips, distant cave rumbles, stone reverb & Barrow-King drone */
        float cave_out = 0.0f;
        if (a->cave_blend > 0.01f) {
            float dry_cave = 0.0f;
            a->next_drip -= inv_sr;
            if (a->next_drip <= 0.0f) {
                float r0 = (fast_noise(&a->rng_state) * 0.5f + 0.5f);
                a->next_drip = 0.9f + r0 * 2.8f;
                a->drip_env = 0.28f + 0.22f * r0;
                a->drip_freq = 1050.0f + r0 * 920.0f;
                a->drip_phase = 0.0f;
            }
            if (a->drip_env > 0.001f) {
                a->drip_freq += 1800.0f * inv_sr; /* upward water-droplet chirp */
                a->drip_phase += 6.2831853f * a->drip_freq * inv_sr;
                dry_cave += sinf(a->drip_phase) * a->drip_env * 0.35f;
                a->drip_env *= drip_decay;
            }
            a->next_rumble -= inv_sr;
            if (a->next_rumble <= 0.0f) {
                a->next_rumble = 9.0f + (fast_noise(&a->rng_state) * 0.5f + 0.5f) * 14.0f;
                a->rumble_env = 0.25f;
                a->rumble_phase = 0.0f;
            }
            if (a->rumble_env > 0.001f) {
                a->rumble_phase += 6.2831853f * 42.0f * inv_sr;
                dry_cave += (sinf(a->rumble_phase) * 0.5f + a->wind_lp * 0.9f) * a->rumble_env * 0.35f;
                a->rumble_env *= rumble_decay;
            }
            /* Swelling subterranean Barrow-King boss-room drone (46 Hz + 69 Hz fifth) */
            if (a->boss_near > 0.01f) {
                a->drone_phase += 6.2831853f * 46.0f * inv_sr;
                float dr = (sinf(a->drone_phase) * 0.65f + sinf(a->drone_phase * 1.498f) * 0.35f);
                dry_cave += dr * a->boss_near * 0.24f;
            }
            /* Stone reverb delay feedback (`0.23s`, `0.42` feedback, `2200 Hz` LP darkening) */
            int ridx = (a->echo_idx - delay_samps + HM_ECHO_BUF_LEN) % HM_ECHO_BUF_LEN;
            float delayed = a->echo_buf[ridx];
            a->echo_lp += echo_lp_a * (delayed - a->echo_lp);
            a->echo_buf[a->echo_idx] = dry_cave + sfx * 0.45f + a->echo_lp * 0.42f;
            a->echo_idx = (a->echo_idx + 1) % HM_ECHO_BUF_LEN;
            cave_out = (dry_cave + a->echo_lp * 0.55f) * a->cave_blend;
        } else if (a->echo_lp != 0.0f) {
            /* Clear residual stone reverb when fully outdoors so old echoes don't replay on re-entry. */
            memset(a->echo_buf, 0, sizeof(a->echo_buf));
            a->echo_lp = 0.0f;
            a->echo_idx = 0;
        }

        float l = s_ski + s_edge * 0.9f + s_wind + sfx + cave_out;
        float r = s_ski * 0.95f + s_edge + s_wind * 1.05f + sfx + cave_out * 0.94f;
        out_stereo[i * 2 + 0] = tanhf(l);
        out_stereo[i * 2 + 1] = tanhf(r);
    }
}
