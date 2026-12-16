#ifndef HM_SCENE_H
#define HM_SCENE_H

#include <stdbool.h>
#include <stdint.h>

#include "hm_dungeon.h"
#include "hm_slice.h"
#include "hm_world.h"

/*
 * The scene's own geometry, built once on the CPU for a host to upload: the village and the lake, the kickers,
 * the cave mouths and camps, the dungeon, the conifer prototypes, boulders, poles, the unit box the dynamic props
 * are drawn with, and the lake's ice.
 *
 * Taken from the macOS host (`platform/macos/hm_macos.m`, which still keeps its own copy) so that every host
 * builds the same meshes; the vertex layouts are the ones the shaders read (`MeshVertex`, `FoliageVertex`,
 * `IceVertex` in `shaders/terrain.metal` and `shaders/hlsl/hm_common.hlsli`).
 */

/* Lit, coloured triangle vertex (`MeshVertex`; the same layout as `hm_mesh_vert`). */
typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float emissive;
} hm_scene_vert;

typedef struct {
    hm_scene_vert *data;
    int count;
    int cap;
} hm_scene_buf;

/* Alpha-tested conifer needle-spray card vertex, also used for bark and the kickers (`FoliageVertex`). */
typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float u, v;
    float snow;
} hm_foliage_vert;

typedef struct {
    hm_foliage_vert *data;
    int count;
    int cap;
} hm_foliage_buf;

/* Frozen lake vertex (`IceVertex`): position, radial distance to the shore, distance to the rink. */
typedef struct {
    float x, y, z;
    float shore, rink;
    float pad0, pad1, pad2;
} hm_ice_vert;

void hm_scene_buf_free(hm_scene_buf *mb);
void hm_foliage_buf_free(hm_foliage_buf *fb);

/* One conifer prototype (0..3 spruce, 4..7 pine as `is_pine`/`variant`), its bark into `wood` and its foliage
 * cards into `fol`: `whole` is the near tier (3D bough sprigs), otherwise the mid tier (creased cards). */
void hm_scene_conifer(hm_foliage_buf *wood, hm_foliage_buf *fol, int is_pine, int variant, bool whole);
void hm_scene_far_tree(hm_foliage_buf *fb);   /* crossed `farTrees` billboard */
void hm_scene_tree_disc(hm_foliage_buf *fb);  /* ground contact-shadow disc */
void hm_scene_unit_box(hm_scene_buf *mb);     /* [-0.5, 0.5]^3, for instanced dynamic props */
void hm_scene_pole(hm_scene_buf *mb);         /* piste pole with its flag (emissive 1 = flutters) */
void hm_scene_boulder(hm_scene_buf *mb);

/* The village, its square and street lamps, the lakeside, gate dye, finish gates, signposts and kicker poles. */
void hm_scene_static_world(hm_scene_buf *mb, const hm_world *w, const hm_slice *slice);
/* Cave mounds, mouths and their camps, appended to the static world. */
void hm_scene_cave_mouths(hm_scene_buf *mb, const hm_dungeon *d, const hm_slice *slice);
/* The kickers' snow bodies, their blue lip dye and their flags. */
void hm_scene_kickers(hm_foliage_buf *snow, hm_foliage_buf *dye, hm_foliage_buf *flag,
                      const hm_world *w, const hm_slice *slice);
/* The dungeon, crypt or deeps the player is in, with the ice escape tunnel. */
void hm_scene_dungeon(hm_scene_buf *mb, const hm_dungeon *d);
/* The lake's ice as a disc of rings; returns the vertex count and a malloc'd array (or 0 and NULL). */
int hm_scene_lake_ice(const hm_lake *lk, hm_ice_vert **out);

#endif /* HM_SCENE_H */
