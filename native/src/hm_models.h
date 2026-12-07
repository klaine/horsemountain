#ifndef HM_MODELS_H
#define HM_MODELS_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"

/*
 * High-Poly 3D Character & Creature Models in pure C11 (shared across macOS & iOS):
 *   - Real `.glb` binary loader reading `figures/superhero-male.glb` (12,566 smooth triangles!)
 *     with athletic skiing & horseback riding pose deformation + alpine gear + curved twin skis
 *   - Smooth organic sculpted Alpine Horse matching `src/figures/horse.ts` & `horseSculpt.ts`
 *     (lofted muscular barrel/withers/croup, crested arched neck, tapered head/muzzle/ears,
 *      4 anatomical articulated legs/hooves, flowing mane & tail, saddle, curved long skis)
 *   - Smooth sculpted organic Foes (broad-shouldered alpine warriors/monsters, zero boxy bricks)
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

/* Build alpine skier using real `figures/superhero-male.glb` (graceful sculpted fallback if missing). */
void hm_models_build_skier(hm_mesh *out, const char *glb_path);

/* Build smooth sculpted organic Horse (and optional mounted `.glb` Rider!). */
void hm_models_build_horse(hm_mesh *out, const char *glb_path, bool with_rider);

/* Build smooth sculpted organic Foe (armored horned warrior/beast scaled per foe archetype). */
void hm_models_build_foe(hm_mesh *out);

#endif /* HM_MODELS_H */
