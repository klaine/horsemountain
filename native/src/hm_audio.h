#ifndef HM_AUDIO_H
#define HM_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Pure C11 procedural alpine, combat & cave audio synthesizer:
 *   - Ski hiss on snow, edge carve scrape, speed^2 wind rush, landing thump
 *   - Exact 7-weapon `GunSound` voices (`Sword`, `Pistol`, `Shotgun`, `Flamethrower`, `Tommy`, `Lightning`, `Bazooka`)
 *   - Exact `CaveEcho` (`game/slopeEcho.ts`): 0.23s stone reverb delay with dark low-pass feedback,
 *     echoing water drips, distant cave rumbles, and swelling Barrow-King boss-room sub-bass drone
 * Platform-independent DSP: called from Core Audio on macOS and iOS alike.
 */

#define HM_ECHO_BUF_LEN 16384

typedef struct {
    float sample_rate;
    uint32_t rng_state;
    float ski_lp, ski_bp;
    float edge_lp, edge_bp;
    float wind_lp;
    float thump_env, thump_phase;

    /* Procedural one-shot SFX envelopes & per-weapon `GunSound` state */
    float chime_env, chime_freq, chime_phase;
    int   shot_weapon;
    float shot_env, shot_phase, shot_t, shot_lp;
    float boom_env, boom_phase;
    float loot_env, loot_phase, loot_t;

    /* Exact `CaveEcho` (`slopeEcho.ts`): 0.23s feedback stone delay + drips + distant rumble + boss drone */
    bool  in_cave;
    float cave_blend;
    float boss_near;
    float echo_buf[HM_ECHO_BUF_LEN];
    int   echo_idx;
    float echo_lp;
    float next_drip;
    float drip_env, drip_phase, drip_freq;
    float next_rumble;
    float rumble_env, rumble_phase;
    float drone_phase;

    /* Smoothed control parameters */
    float speed;
    float skid;
    float air;
    float gale;
    bool muted;
} hm_audio;

void hm_audio_init(hm_audio *a, float sample_rate);
void hm_audio_update(hm_audio *a, float speed, float skid, bool airborne, float land_impulse);
void hm_audio_set_weather(hm_audio *a, float gale);
void hm_audio_set_cave(hm_audio *a, bool in_cave, float boss_near);
void hm_audio_trigger(hm_audio *a, int weapon_kind, bool gate_chime, bool trick_chime, bool shot, bool boom, bool hit, bool loot);
void hm_audio_render(hm_audio *a, float *out_interleaved_stereo, int frames);

#endif /* HM_AUDIO_H */
