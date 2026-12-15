#ifndef HM_PROC_DUNGEON_H
#define HM_PROC_DUNGEON_H

#include <stdint.h>
#include "hm_proc_mesh.h"

/*
 * Shared C11 Cave Mouth & Isometric Dungeon Generator
 * Compiled natively for macOS/iOS and to WebAssembly for Browser.
 */

#define HM_PROC_MOUND_W    21
#define HM_PROC_MOUND_ROWS 24
#define HM_PROC_MAX_ROOMS  12
#define HM_PROC_MAX_TORCH  24

typedef enum {
    HM_PROC_ROOM_CAMP    = 0,
    HM_PROC_ROOM_HALL    = 1,
    HM_PROC_ROOM_FLOODED = 2,
    HM_PROC_ROOM_CHASM   = 3,
    HM_PROC_ROOM_SHAFT   = 4,
    HM_PROC_ROOM_ALCOVE  = 5,
    HM_PROC_ROOM_TOMB    = 6
} hm_proc_room_tag;

typedef struct {
    float ox, oy, oz;
    float yaw;
    float cave_hw;          /* default 2.3 m */
    float cave_tall;        /* default 4.4 m */
    float cave_rough;       /* default 0.7 m */
    float hole_to;          /* default 11.5 m */
    int32_t seed;
    int32_t z_into_pos;     /* 0: cave runs into -z (Native world), 1: cave runs into +z (Browser Cave.frame) */
    int32_t include_tunnel; /* 1: emit recessed stone tunnel & floor (Native), 0: mound + face only (Browser has full tunnel) */
    float ground_grid[(HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W];
} hm_proc_cave_desc;

typedef struct {
    float x0, x1, z0, z1;
    float floor_y;
    int32_t tag;
} hm_proc_droom;

typedef struct {
    int32_t mode; /* 0 = Daily Isometric Dungeon, 1 = Deeps Glacial Crystal Cavern */
    int32_t room_count;
    int32_t torch_count;
    int32_t braziers_lit;
    int32_t door_unlocked;
    int32_t has_key;
    int32_t captive_present;
    int32_t captive_freed;
    int32_t chest_opened;
    int32_t include_escape_tunnel;
    float locked_door_z;
    float key_x, key_z;
    float captive_x, captive_z;
    float chest_x, chest_z;
    float hermit_x, hermit_z;
    float brazier_z[3];
    hm_proc_droom rooms[HM_PROC_MAX_ROOMS];
    float torch_xyz[HM_PROC_MAX_TORCH * 3];
} hm_proc_dungeon_desc;

void hm_proc_build_cave_mouth(const hm_proc_cave_desc *c, hm_proc_geom *out);
void hm_proc_build_dungeon(const hm_proc_dungeon_desc *d, hm_proc_geom *out);

#endif /* HM_PROC_DUNGEON_H */
