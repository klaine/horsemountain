#ifndef HM_PROC_MODELS_H
#define HM_PROC_MODELS_H

#include <stdint.h>
#include "hm_proc_mesh.h"

/*
 * Shared C11 Procedural Spectacle & Weapon Models.
 * Compiled natively into macOS/iOS (`hm_models.c`) AND to WebAssembly (`procgen.wasm`) for Browser 1:1 parity.
 */

typedef enum {
    HM_PROC_SPEC_PLANE    = 0,
    HM_PROC_SPEC_SAUCER   = 1,
    HM_PROC_SPEC_CART     = 2,
    HM_PROC_SPEC_SNOWMAN  = 3,
    HM_PROC_SPEC_PARACHUTE = 4,
    HM_PROC_SPEC_ICE_JUMP = 5
} hm_proc_spectacle_kind;

void hm_proc_build_rocket_cart(int32_t part_mask, hm_proc_geom *out); /* 1=body, 2=engine, 3=both */
void hm_proc_build_plane(hm_proc_geom *out);
void hm_proc_build_saucer(hm_proc_geom *out);
void hm_proc_build_snowman(uint32_t seed, hm_proc_geom *out);
void hm_proc_build_parachute(hm_proc_geom *out);
void hm_proc_build_ice_jump(float tall, uint32_t seed, hm_proc_geom *out);

/* 0=Sword, 1=Pistol, 2=Shotgun, 3=Flamethrower, 4=Tommy gun, 5=Lightning gun, 6=Bazooka */
void hm_proc_build_weapon(int32_t kind, hm_proc_geom *out);

#endif /* HM_PROC_MODELS_H */
