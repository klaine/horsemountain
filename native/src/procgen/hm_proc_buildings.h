#ifndef HM_PROC_BUILDINGS_H
#define HM_PROC_BUILDINGS_H

#include <stdint.h>
#include "hm_proc_mesh.h"

/*
 * Shared C11 Alpine Village Building Generator (`timber`, `wooden`, `chapel`, `shed`)
 * Compiled natively for macOS/iOS and to WebAssembly for Browser (`VillageLook`).
 */

typedef enum {
    HM_PROC_STYLE_TIMBER = 0,
    HM_PROC_STYLE_WOODEN = 1,
    HM_PROC_STYLE_CHAPEL = 2,
    HM_PROC_STYLE_SHED   = 3
} hm_proc_house_style;

typedef enum {
    HM_PROC_ROLE_NONE      = 0,
    HM_PROC_ROLE_INN       = 1,
    HM_PROC_ROLE_SMITHY    = 2,
    HM_PROC_ROLE_SHOP      = 3,
    HM_PROC_ROLE_LODGE     = 4,
    HM_PROC_ROLE_BOATHOUSE = 5,
    HM_PROC_ROLE_CHAPEL    = 6
} hm_proc_house_role;

/* Flat POD struct passed identically by Native C and Browser WASM (30 scalars = 120 bytes). */
typedef struct {
    int32_t  style;
    int32_t  role;
    int32_t  storeys;
    int32_t  bays;
    int32_t  dormers;
    int32_t  end_door;
    int32_t  gable;
    int32_t  walkable;
    uint32_t seed;
    float    x, y, z;
    float    w, d, turn, drop;
    float    basement, jetty, door;
    float    heights[4];
    float    r, g, b;
    float    chapel_tower_w;
    float    chapel_tower_h;
    float    chapel_spire_h;
    float    chapel_choir_d;
} hm_proc_house_desc;

void hm_proc_build_house(const hm_proc_house_desc *h, hm_proc_geom *out);

/* Flat POD struct for the smooth arched lakeside timber bridge (10 floats = 40 bytes). */
typedef struct {
    float ax, az;
    float bx, bz;
    float y0, y1;       /* ground height + 0.25 at endpoints A and B */
    float lake_level;   /* frozen lake ice elevation */
    float half_w;       /* default 1.3 m */
    float rail_h;       /* default 1.05 m */
    float arch_min;     /* default 1.2 m */
} hm_proc_bridge_desc;

void hm_proc_build_bridge(const hm_proc_bridge_desc *b, hm_proc_geom *out);

#endif /* HM_PROC_BUILDINGS_H */
