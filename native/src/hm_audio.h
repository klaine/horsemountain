#ifndef HM_AUDIO_H
#define HM_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Pure C11 procedural alpine & combat audio synthesizer:
 *   - Ski hiss on snow, edge carve scrape, speed^2 wind rush, landing thump
 *   - One-shot SFX: gate/trick alpine bell chimes, gunshot crack, rocket boom, hit thud, coin/loot jingle
 * Platform-independent DSP: called from Core Audio on macOS and iOS alike.
 */

typedef struct {
    float sample_rate;
    uint32_t rng_state;
    float ski_lp, ski_bp;
    float edge_lp, edge_bp;
    float wind_lp;
    float thump_env, thump_phase;

    /* Procedural one-shot SFX envelopes */
    float chime_env, chime_freq, chime_phase;
    float shot_env;
    float boom_env, boom_phase;
    float loot_env, loot_phase, loot_t;

    /* Smoothed control parameters */
    float speed;
    float skid;
    float air;
    bool muted;
} hm_audio;

void hm_audio_init(hm_audio *a, float sample_rate);
void hm_audio_update(hm_audio *a, float speed, float skid, bool airborne, float land_impulse);
void hm_audio_trigger(hm_audio *a, bool gate_chime, bool trick_chime, bool shot, bool boom, bool hit, bool loot);
void hm_audio_render(hm_audio *a, float *out_interleaved_stereo, int frames);

#endif /* HM_AUDIO_H */
