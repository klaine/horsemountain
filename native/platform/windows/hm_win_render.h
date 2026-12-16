#ifndef HM_WIN_RENDER_H
#define HM_WIN_RENDER_H

/*
 * The Direct3D 11 renderer of the Windows host: the macOS host's `HMMetalRenderer` (`platform/macos/hm_macos.m`)
 * pass for pass — the sun's shadow map, the 4x/2x MSAA HDR scene, TAA, half-resolution bloom, and ACES/AgX/Neutral
 * tone mapping with FXAA — drawn with the HLSL translation of its shaders (`shaders/hlsl/`).
 */

#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>

#include "hm_game.h"
#include "hm_models.h"
#include "hm_world.h"

typedef struct hm_renderer hm_renderer;

/* How many vertices each mesh was built with, for the self-test to print as the macOS host does. */
typedef struct {
    int skier, poles, walker, horse, mounted, npc;
    int weapon[HM_WEAP_COUNT];
    int foe[6];
    int folk[3];
    int spec[6];
    int ice_jump, chute, cart;
    int tree[HM_TREE_PROTO_COUNT], tree_fol[HM_TREE_PROTO_COUNT];
    int tree_mid[HM_TREE_PROTO_COUNT], tree_mid_fol[HM_TREE_PROTO_COUNT];
    int msaa;
    double compile_ms, bake_ms;
    int shaders_compiled, shaders_cached;
} hm_render_counts;

/* `hlsl_dir` holds the shaders, `cache_dir` (may be NULL) keeps them compiled, `glb_path` (may be NULL) is the
 * figure the skier, walker, horse and folk are skinned from. On failure returns NULL and says why in `err`. */
hm_renderer *hm_render_create(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                              const char *hlsl_dir, const char *cache_dir, const char *glb_path,
                              hm_game *game, char *err, int err_cap);
void hm_render_destroy(hm_renderer *r);

/* Draws one frame of `game` as it now stands into `final_rtv` (B8G8R8A8, `vw` by `vh` pixels). */
void hm_render_frame(hm_renderer *r, ID3D11RenderTargetView *final_rtv, float vw, float vh);

const hm_render_counts *hm_render_get_counts(const hm_renderer *r);

/* Shared with the overlay: compiles one entry point of a file in `hlsl_dir` (through the cache), or NULL. */
ID3DBlob *hm_render_compile(const char *hlsl_dir, const char *cache_dir, const char *file, const char *entry,
                            const char *target, char *err, int err_cap);

#endif /* HM_WIN_RENDER_H */
