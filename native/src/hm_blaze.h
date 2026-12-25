#ifndef HM_BLAZE_H
#define HM_BLAZE_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"
#include "hm_slice.h"

/*
 * What the flamethrower and the lightning gun throw, as `game/slopeBlaze.ts` has it in the browser: change both together. How each
 * moves, bends and dies away is worked out here; it is drawn with the glowing orbs (`orb_vertex`, `orb_fragment` in
 * `native/shaders/terrain.metal` and `native/shaders/hlsl/hm_fx.hlsl`), told from them by an `emissive` far below nothing:
 *
 *   -20 - glow   a piece of a bolt: from x,y,z along r,g,b, `size` thick; joined to the pieces before and after it in the list
 *   -30 - glow   the same, the wide faint glow under it, with no core
 *   -100 - seed - age    a tongue of fire: r,g,b its way and speed; `size` less than nothing, one of the jet's
 *   -400 - seed - age    a puff of smoke: r how thick, g how pale, b how it is turned
 *   -700, -701, -702     light on the snow, a fire's, a bolt's, and the dark a fire leaves: r,g,b the way up from the snow there, as long as it is strong
 *   -800 - seed          the flare where a bolt strikes: r how bright
 *
 * (`age` how much of its life is gone, 0 to 0.998; `seed` a whole number under 200.)
 */

/* Floating glow, flame, bolt or light, one instance (32 bytes, `OrbInstance` in the shaders) */
typedef struct {
    float x, y, z;
    float size;
    float r, g, b;
    float emissive;
} hm_gpu_orb;

#define HM_BLAZE_LICKS    640
#define HM_BLAZE_SOOT     240
#define HM_BLAZE_BURNT     36
#define HM_BLAZE_BOLTS      8
#define HM_BLAZE_CRACKLES  12
#define HM_BLAZE_ARCS      96
#define HM_BLAZE_FLARES    40
#define HM_BOLT_PLACES      6
#define HM_BOLT_BENDS     (32 * (HM_BOLT_PLACES - 1) + 1)
#define HM_BOLT_FORKS      20
#define HM_FORK_POINTS     33
#define HM_ARC_POINTS      17

/* What a place goes with: nothing, the gun's mouth, or the foe of that number (0 and up). */
enum { HM_BLAZE_STAYS = -1, HM_BLAZE_MOUTH = -2 };
typedef struct { hm_vec3 p; int with; } hm_blaze_place;

typedef struct { bool on, jet, down, pale; hm_vec3 p, v; float age, life, size, grow, roll; int seed; } hm_lick;
typedef struct { hm_vec3 p; float r, age, life; } hm_burnt;
typedef struct { int hop; float t; hm_vec3 off; } hm_bend;
typedef struct { int from, n; float thick; hm_vec3 points[HM_FORK_POINTS]; } hm_fork;
typedef struct {
    bool on;
    int places, bends, forks, strokes;
    float age, life, thick;
    hm_blaze_place at[HM_BOLT_PLACES];
    hm_bend line[HM_BOLT_BENDS];
    hm_fork fork[HM_BOLT_FORKS];
} hm_bolt;
typedef struct { bool on; hm_blaze_place at; float r, age, life, due; } hm_crackle;
typedef struct { bool on; int n; float age, life, thick, glow; hm_blaze_place at; hm_vec3 points[HM_ARC_POINTS]; } hm_arc;
typedef struct { bool on, snow; hm_blaze_place at; float age, life, size; int seed; } hm_flare;

typedef struct {
    uint32_t rng;
    float clock;
    hm_lick  licks[HM_BLAZE_LICKS];
    hm_lick  soot[HM_BLAZE_SOOT];
    hm_burnt burnt[HM_BLAZE_BURNT];
    int      burnt_n;
    hm_bolt  bolts[HM_BLAZE_BOLTS];
    hm_crackle crackles[HM_BLAZE_CRACKLES];
    hm_arc   arcs[HM_BLAZE_ARCS];
    hm_flare flares[HM_BLAZE_FLARES];
    /* What is to be drawn is put here, up to `most`. */
    hm_gpu_orb *orbs;
    int *orb_n;
    int most;
} hm_blaze;

/* Where a foe's middle is now; false, once it is gone. */
typedef bool (*hm_blaze_foe_at)(const void *ctx, int foe, hm_vec3 *out);

/* `n` tongues thrown from `from` along `dir`, over the way its bearer goes (`carry`). Drawn only: what burns is the page's rounds. */
void hm_blaze_pour(hm_blaze *b, hm_vec3 from, hm_vec3 dir, hm_vec3 carry, int n, float dt);
/* Fire about a point, `n` tongues rising out of it. */
void hm_blaze_burn(hm_blaze *b, hm_vec3 at, int n);
/* A tongue rising off the snow where it burns, `strong` (0 to 1), and now and then a puff of smoke; and the light it throws, each frame. */
void hm_blaze_pool(hm_blaze *b, const hm_slice *s, hm_vec3 at, float r, float strong, float dt);
/* The snow scorched at `at`. */
void hm_blaze_scorch(hm_blaze *b, hm_vec3 at, float r, float life);
/* A bolt through `n` places. */
void hm_blaze_strike(hm_blaze *b, const hm_slice *s, const hm_blaze_place *at, int n, float life, float thick);
/* Arcs running over a body `r` metres about a place. */
void hm_blaze_crackle(hm_blaze *b, hm_blaze_place at, float r, float life);
/* All of it a moment on, and drawn into `orbs`. */
void hm_blaze_step(hm_blaze *b, const hm_slice *s, float dt, hm_vec3 mouth, hm_blaze_foe_at foe_at, const void *ctx,
                   hm_gpu_orb *orbs, int *orb_n, int most);

#endif /* HM_BLAZE_H */
