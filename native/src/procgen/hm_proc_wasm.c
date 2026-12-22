#ifdef __wasm__

#include <stdint.h>
#include <stdlib.h>
#include "hm_proc_mesh.h"
#include "hm_proc_trees.h"
#include "hm_proc_buildings.h"
#include "hm_proc_dungeon.h"
#include "hm_proc_props.h"
#include "hm_proc_models.h"
#include "hm_proc_fine.h"

/*
 * Zero-import WebAssembly ABI for the shared C11 procedural generators.
 * Buffers are reused across calls to keep allocation overhead near zero.
 */

typedef struct {
    uintptr_t wood_ptr;
    int32_t   wood_count;
    uintptr_t card_ptr;
    int32_t   card_count;
} hm_wasm_tree_res;

typedef struct {
    uintptr_t vert_ptr;
    int32_t   vert_count;
} hm_wasm_geom_res;

static hm_proc_tree_out g_tree_out = { { NULL, 0, 0 }, NULL, 0, 0 };
static hm_proc_geom     g_geom_out = { NULL, 0, 0 };
static hm_wasm_tree_res g_tree_res;
static hm_wasm_geom_res g_geom_res;

__attribute__((export_name("hm_wasm_alloc")))
void *hm_wasm_alloc(uint32_t bytes) {
    return malloc((size_t)bytes);
}

__attribute__((export_name("hm_wasm_free")))
void hm_wasm_free(void *ptr) {
    free(ptr);
}

__attribute__((export_name("hm_wasm_fine_land")))
void hm_wasm_fine_land(const float *in, const uint8_t *held, int32_t nx, int32_t nz, float x0, float z0, float cell, float deeper, float *out) {
    hm_proc_fine_land(in, held, nx, nz, x0, z0, cell, deeper, out);
}

__attribute__((export_name("hm_wasm_fine_rock")))
void hm_wasm_fine_rock(const float *in, const uint8_t *held, int32_t nx, int32_t nz, float x0, float z0, float cell, float *out) {
    hm_proc_fine_rock(in, held, nx, nz, x0, z0, cell, out);
}

__attribute__((export_name("hm_wasm_grow_tree")))
const hm_wasm_tree_res *hm_wasm_grow_tree(uint32_t seed, int32_t is_pine,
                                          float ox, float oy, float oz,
                                          float tall, float girth, float own,
                                          float detail, int32_t apply_winter_snow) {
    hm_pt_reset(&g_tree_out);
    hm_proc_grow_tree(seed, is_pine, ox, oy, oz, tall, girth, own, detail, false, apply_winter_snow != 0, &g_tree_out);
    g_tree_res.wood_ptr   = (uintptr_t)g_tree_out.wood.data;
    g_tree_res.wood_count = g_tree_out.wood.count;
    g_tree_res.card_ptr   = (uintptr_t)g_tree_out.cards;
    g_tree_res.card_count = g_tree_out.card_count;
    return &g_tree_res;
}

__attribute__((export_name("hm_wasm_build_house")))
const hm_wasm_geom_res *hm_wasm_build_house(const hm_proc_house_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_house(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_bridge")))
const hm_wasm_geom_res *hm_wasm_build_bridge(const hm_proc_bridge_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_bridge(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_cave_mouth")))
const hm_wasm_geom_res *hm_wasm_build_cave_mouth(const hm_proc_cave_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_cave_mouth(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_dungeon")))
const hm_wasm_geom_res *hm_wasm_build_dungeon(const hm_proc_dungeon_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_dungeon(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_lamp")))
const hm_wasm_geom_res *hm_wasm_build_lamp(const hm_proc_lamp_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_lamp(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_jetty")))
const hm_wasm_geom_res *hm_wasm_build_jetty(const hm_proc_jetty_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_jetty(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_ice_hut")))
const hm_wasm_geom_res *hm_wasm_build_ice_hut(const hm_proc_ice_hut_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_ice_hut(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_boathouse_boats")))
const hm_wasm_geom_res *hm_wasm_build_boathouse_boats(const hm_proc_boathouse_boats_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_boathouse_boats(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_rink")))
const hm_wasm_geom_res *hm_wasm_build_rink(const hm_proc_rink_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_rink(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_town_prop")))
const hm_wasm_geom_res *hm_wasm_build_town_prop(const hm_proc_town_prop_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_town_prop(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_boulder")))
const hm_wasm_geom_res *hm_wasm_build_boulder(uint32_t seed) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_boulder(seed, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_folk")))
const hm_wasm_geom_res *hm_wasm_build_folk(const hm_proc_folk_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_folk(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_camp")))
const hm_wasm_geom_res *hm_wasm_build_camp(const hm_proc_camp_desc *desc) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_camp(desc, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_spectacle")))
const hm_wasm_geom_res *hm_wasm_build_spectacle(int32_t kind, int32_t arg0, float farg0) {
    hm_pg_reset(&g_geom_out);
    switch (kind) {
        case HM_PROC_SPEC_PLANE:     hm_proc_build_plane(&g_geom_out); break;
        case HM_PROC_SPEC_SAUCER:    hm_proc_build_saucer(&g_geom_out); break;
        case HM_PROC_SPEC_CART:      hm_proc_build_rocket_cart(arg0, &g_geom_out); break;
        case HM_PROC_SPEC_SNOWMAN:   hm_proc_build_snowman((uint32_t)arg0, &g_geom_out); break;
        case HM_PROC_SPEC_PARACHUTE: hm_proc_build_parachute(&g_geom_out); break;
        case HM_PROC_SPEC_ICE_JUMP:  hm_proc_build_ice_jump(farg0, (uint32_t)arg0, &g_geom_out); break;
        default: break;
    }
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

__attribute__((export_name("hm_wasm_build_weapon")))
const hm_wasm_geom_res *hm_wasm_build_weapon(int32_t kind) {
    hm_pg_reset(&g_geom_out);
    hm_proc_build_weapon(kind, &g_geom_out);
    g_geom_res.vert_ptr   = (uintptr_t)g_geom_out.data;
    g_geom_res.vert_count = g_geom_out.count;
    return &g_geom_res;
}

#endif /* __wasm__ */
