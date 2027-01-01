#ifndef HM_PROC_TREES_H
#define HM_PROC_TREES_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_proc_mesh.h"

/*
 * Shared C11 Tree Generator (`spruce`, `pine`, and bare in winter `birch`, `alder`, `aspen`, `rowan`, `willow`, `oak` & `beech`) — compiled natively for macOS/iOS and to WASM for Browser.
 * Emits:
 *   - `out->wood`: seamless-UV bark-textured trunk, root flare, branches & dead lower twigs
 *   - `out->cards`: oriented foliage spray/brush cards with column-major 4x4 matrices, crown shading centres,
 *                   and winter directional snow-pillow blending.
 *
 * Coordinate space:
 *   - When `ox = oy = oz = 0` and `tall = 12.0f` with `unit_normalize = true`, outputs a normalized height-[0..1]
 *     prototype suitable for GPU instancing (Native).
 *   - When `unit_normalize = false`, outputs directly at `(ox, oy, oz)` in world metres (Browser chunk blocks).
 */
/* What `is_pine` may say: a spruce (0), a pine (1), or one of the bare trees: the north's, and the Ahr valley's oak and beech. */
enum { HM_TREE_SPRUCE = 0, HM_TREE_PINE = 1, HM_TREE_BIRCH = 2, HM_TREE_ALDER = 3, HM_TREE_ASPEN = 4, HM_TREE_ROWAN = 5, HM_TREE_WILLOW = 6, HM_TREE_OAK = 7, HM_TREE_BEECH = 8 };

void hm_proc_grow_tree(uint32_t seed,
                       int is_pine,
                       float ox, float oy, float oz,
                       float tall,
                       float girth,
                       float own,
                       float detail,
                       bool unit_normalize,
                       bool apply_winter_snow,
                       hm_proc_tree_out *out);

#endif /* HM_PROC_TREES_H */
