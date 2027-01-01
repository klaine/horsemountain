#ifndef HM_GIVE_H
#define HM_GIVE_H
/* Trees that give way, as `game/slopeGive.ts` and `src/render/giving.ts` have them, number for number: change them together. */
#include <stdbool.h>
#include "hm_math.h"

#define HM_GIVING 8
#define HM_GIVE_UNDER 6.0f /* The tallest that gives, metres (`GIVE.under`; the native woods are conifers all) */
#define HM_GIVE_MET 48

/* A tree as it is met: its foot, how far its boughs reach, how tall it is, and how thick its trunk is to ski into (none, one that gives). */
typedef struct { float x, y, z, r, tall, core; } hm_give_tree;
typedef struct { hm_give_tree t; float x, z, vx, vz; bool held; hm_vec3 at; } hm_give_bent;
typedef struct {
    hm_give_bent bent[HM_GIVING]; int n;
    hm_give_tree met[HM_GIVE_MET]; int met_n; /* Those about whoever rides, found anew each frame */
    float px, py, pz; bool was;               /* Where that was a frame ago */
    hm_vec4 a[HM_GIVING], b[HM_GIVING];       /* For the shaders (`giveWay`) */
} hm_giving;

float hm_give_core(float tall);
/* What is left of one's speed, of 1, going `gone` metres on through those met. */
float hm_give_brushed(const hm_giving *g, float x, float y, float z, float body, float gone);
/* A frame of it, whoever rides now at x, y, z (`there`, or none does). Writes those first touched, at most HM_GIVING; how many. */
int hm_give_step(hm_giving *g, float dt, bool there, float x, float y, float z, float body, hm_give_tree *fresh, hm_vec3 *going);
#endif
