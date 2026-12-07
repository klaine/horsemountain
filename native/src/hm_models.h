#ifndef HM_MODELS_H
#define HM_MODELS_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"

/*
 * High-Poly 3D Character & Creature Models in pure C11 (shared across macOS & iOS):
 *   - Real `.glb` binary loader reading `figures/superhero-male.glb` with smooth
 *     area-weighted vertex normals, athletic skiing/riding/walking poses, ski poles,
 *     reins, belted sword & curved twin alpine skis
 *   - Smooth organic sculpted Alpine Horse matching `src/figures/horse.ts` & `horseSculpt.ts`
 *   - 5 Distinct Sculpted 3D Foe Archetypes matching `game/slopeFoes.ts`:
 *       0 = Orc Raider (hunched green warrior with tusks, pauldrons & cleaver)
 *       1 = Goblin Tea-Tray Sledder (long-eared goblin riding curved metallic tea-tray)
 *       2 = Frost Wolf (true quadruped galloping alpine wolf with snout, ears & bushy tail)
 *       3 = Alpine Yeti (towering hunched shaggy white-furred mountain beast with fangs)
 *       4 = Frost King / Barrow-King (crowned undead king with spiked gold crown, ice cape & greatsword)
 */

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float emissive;
} hm_mesh_vert;

typedef struct {
    hm_mesh_vert *data;
    int count;
    int cap;
} hm_mesh;

void hm_mesh_free(hm_mesh *m);

/* Build alpine skier using real `figures/superhero-male.glb` (smooth normals + aligned poles + skis). */
void hm_models_build_skier(hm_mesh *out, const char *glb_path);

/* Build booted on-foot adventurer (no skis/poles, belted sword at hip) for Village & Dungeons. */
void hm_models_build_walker(hm_mesh *out, const char *glb_path);

/* Build smooth sculpted organic Horse (and optional mounted `.glb` Rider with bridle & reins!). */
void hm_models_build_horse(hm_mesh *out, const char *glb_path, bool with_rider);

/* Build distinct sculpted 3D mesh for each foe archetype (0=Orc, 1=Goblin Sled, 2=Wolf, 3=Yeti, 4=Frost King). */
void hm_models_build_foe_kind(hm_mesh *out, int kind);

#endif /* HM_MODELS_H */
