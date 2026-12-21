/*
 * Grand Horse Mountain — Windows Direct3D 11 renderer.
 *
 * The macOS host's `HMMetalRenderer` (`platform/macos/hm_macos.m`) carried to Direct3D 11, kept in the same order
 * and with the same names, so that a change to one can be carried to the other. Where Metal and Direct3D differ:
 *   - A Metal pipeline holds its sample count and blending; here the blending is a blend state chosen per draw, and
 *     the sample count is the render target's, so changing the anti-aliasing only makes the targets again.
 *   - Metal binds an instance buffer at an offset; here the whole buffer is bound and the draw says where its
 *     instances begin (`instBase`, `DrawCB`), since `SV_InstanceID` does not count `StartInstanceLocation`.
 *   - A Metal encoder keeps its cull mode, winding, fill and depth bias from draw to draw; so does this renderer
 *     (`rs_*`), so each pass sees the same states in the same order.
 *   - Buffers the Metal renderer wrote piecemeal between draws (foes, folk, the return-to-summit props) are put
 *     together first and sent to the GPU once, as Metal's GPU only ever saw them once they were complete.
 */

#include "hm_win_render.h"

#include <d3dcompiler.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hm_platform.h"
#include "hm_scene.h"

#define HM_MAX_GPU_DYN_PROPS 1200
#define HM_SHADOW_SIZE 2048

#define SAFE_RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

/* ---------------- Shader compiling, with a cache of what was compiled ---------------- */

/* The compiler is loaded when it is first wanted (every Windows 10 and 11 has `d3dcompiler_47.dll`), so the
 * program links against nothing but Direct3D and DXGI. */
typedef HRESULT (WINAPI *create_blob_fn)(SIZE_T, ID3DBlob **);
static pD3DCompile s_compile;
static create_blob_fn s_create_blob;

static bool load_compiler(void) {
    if (s_compile && s_create_blob) return true;
    HMODULE m = LoadLibraryA("d3dcompiler_47.dll");
    if (!m) return false;
    s_compile = (pD3DCompile)(void *)GetProcAddress(m, "D3DCompile");
    s_create_blob = (create_blob_fn)(void *)GetProcAddress(m, "D3DCreateBlob");
    return s_compile != NULL && s_create_blob != NULL;
}

static char *read_text_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    if (out_len) *out_len = got;
    return buf;
}

static uint64_t fnv1a(uint64_t h, const void *data, size_t n) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

/* The shaders include one header, `hm_common.hlsli`; it is put in place here (with `#line`s, so the compiler's
 * messages still name the right file and line) rather than through an include handler, so that the source the
 * cache is keyed on is the whole of what is compiled. */
static char *expand_source(const char *hlsl_dir, const char *file, size_t *out_len) {
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\%s", hlsl_dir, file);
    size_t flen = 0;
    char *src = read_text_file(path, &flen);
    if (!src) return NULL;
    const char *inc = "#include \"hm_common.hlsli\"";
    char *at = strstr(src, inc);
    if (!at) { *out_len = flen; return src; }
    snprintf(path, sizeof(path), "%s\\hm_common.hlsli", hlsl_dir);
    size_t clen = 0;
    char *common = read_text_file(path, &clen);
    if (!common) { free(src); return NULL; }
    int line_after = 2;
    for (const char *c = src; c < at; c++) if (*c == '\n') line_after++;
    const char *rest = at + strlen(inc);
    size_t cap = flen + clen + 512;
    char *out = (char *)malloc(cap);
    if (!out) { free(src); free(common); return NULL; }
    int n = snprintf(out, cap, "%.*s\n#line 1 \"hm_common.hlsli\"\n%s\n#line %d \"%s\"\n%s",
                     (int)(at - src), src, common, line_after - 1, file, rest);
    free(src);
    free(common);
    *out_len = (size_t)n;
    return out;
}

static const UINT k_compile_flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;

ID3DBlob *hm_render_compile(const char *hlsl_dir, const char *cache_dir, const char *file, const char *entry,
                            const char *target, char *err, int err_cap) {
    if (!load_compiler()) {
        snprintf(err, (size_t)err_cap, "d3dcompiler_47.dll could not be loaded");
        return NULL;
    }
    size_t len = 0;
    char *src = expand_source(hlsl_dir, file, &len);
    if (!src) {
        snprintf(err, (size_t)err_cap, "cannot read %s\\%s", hlsl_dir, file);
        return NULL;
    }
    uint64_t h = 14695981039346656037ull;
    h = fnv1a(h, src, len);
    h = fnv1a(h, entry, strlen(entry));
    h = fnv1a(h, target, strlen(target));
    h = fnv1a(h, &k_compile_flags, sizeof(k_compile_flags));

    char cache_path[MAX_PATH] = { 0 };
    if (cache_dir) {
        snprintf(cache_path, sizeof(cache_path), "%s\\%s-%016llx.cso", cache_dir, entry, (unsigned long long)h);
        size_t blen = 0;
        char *bytes = read_text_file(cache_path, &blen);
        if (bytes && blen > 0) {
            ID3DBlob *blob = NULL;
            if (SUCCEEDED(s_create_blob(blen, &blob))) {
                memcpy(ID3D10Blob_GetBufferPointer(blob), bytes, blen);
                free(bytes);
                free(src);
                return blob;
            }
        }
        free(bytes);
    }

    ID3DBlob *code = NULL, *msgs = NULL;
    HRESULT hr = s_compile(src, len, file, NULL, NULL, entry, target, k_compile_flags, 0, &code, &msgs);
    free(src);
    if (FAILED(hr) || !code) {
        snprintf(err, (size_t)err_cap, "%s (%s): %s", entry, file,
                 msgs ? (const char *)ID3D10Blob_GetBufferPointer(msgs) : "compile failed");
        SAFE_RELEASE(msgs);
        SAFE_RELEASE(code);
        return NULL;
    }
    SAFE_RELEASE(msgs);
    if (cache_dir && cache_path[0]) {
        CreateDirectoryA(cache_dir, NULL);
        FILE *f = fopen(cache_path, "wb");
        if (f) {
            fwrite(ID3D10Blob_GetBufferPointer(code), 1, ID3D10Blob_GetBufferSize(code), f);
            fclose(f);
        }
    }
    return code;
}

/* ---------------- The shaders the renderer is made of ---------------- */

typedef enum { ST_VS, ST_PS, ST_CS } shader_stage;

typedef struct {
    const char *file;
    const char *entry;
    shader_stage stage;
} shader_def;

enum {
    SH_TERRAIN_VS, SH_TERRAIN_PS, SH_TERRAIN_SHADOW_VS,
    SH_SKY_VS, SH_SKY_PS,
    SH_LAKE_ICE_VS, SH_LAKE_ICE_PS,
    SH_TREE_SHADOW_VS, SH_TREE_BARK_VS, SH_TREE_BARK_PS,
    SH_TREE_FOL_SHADOW_VS, SH_TREE_FOL_SHADOW_PS, SH_TREE_FOL_VS, SH_TREE_FOL_PS,
    SH_TREE_FAR_VS, SH_TREE_FAR_PS, SH_TREE_DISC_VS, SH_TREE_DISC_PS,
    SH_KICKER_SHADOW_VS, SH_KICKER_VS, SH_KICKER_SNOW_PS, SH_KICKER_DYE_PS, SH_KICKER_FLAG_VS,
    SH_BOULDER_SHADOW_VS, SH_BOULDER_VS, SH_BOULDER_PS,
    SH_POLE_VS, SH_STATIC_SHADOW_VS, SH_STATIC_VS,
    SH_PROP_PS, SH_ACTOR_PS, SH_SKIER_SHADOW_VS, SH_SKIER_VS, SH_GHOST_PS, SH_FOE_VS, SH_DYN_PROP_VS,
    SH_ORB_VS, SH_ORB_PS, SH_TRACK_VS, SH_TRACK_PS, SH_PARTICLE_VS, SH_PARTICLE_PS,
    SH_POST_VS, SH_DEPTH_RESOLVE_PS, SH_DOF_EXTRACT_PS, SH_BLOOM_EXTRACT_PS, SH_BLOOM_BLUR_PS, SH_TAA_PS, SH_COMPOSITE_PS,
    SH_BAKE_CRAG_H, SH_BAKE_CRAG_S, SH_BAKE_BARK_H, SH_BAKE_BARK_S, SH_BAKE_TURF, SH_BAKE_CONIFER,
    SH_COUNT
};

static const shader_def k_shaders[SH_COUNT] = {
    [SH_TERRAIN_VS]         = { "hm_terrain.hlsl", "terrain_vertex", ST_VS },
    [SH_TERRAIN_PS]         = { "hm_terrain.hlsl", "terrain_fragment", ST_PS },
    [SH_TERRAIN_SHADOW_VS]  = { "hm_terrain.hlsl", "terrain_shadow_vertex", ST_VS },
    [SH_SKY_VS]             = { "hm_world.hlsl", "sky_vertex", ST_VS },
    [SH_SKY_PS]             = { "hm_world.hlsl", "sky_fragment", ST_PS },
    [SH_LAKE_ICE_VS]        = { "hm_world.hlsl", "lake_ice_vertex", ST_VS },
    [SH_LAKE_ICE_PS]        = { "hm_world.hlsl", "lake_ice_fragment", ST_PS },
    [SH_TREE_SHADOW_VS]     = { "hm_world.hlsl", "tree_shadow_vertex", ST_VS },
    [SH_TREE_BARK_VS]       = { "hm_world.hlsl", "tree_bark_vertex", ST_VS },
    [SH_TREE_BARK_PS]       = { "hm_world.hlsl", "tree_bark_fragment", ST_PS },
    [SH_TREE_FOL_SHADOW_VS] = { "hm_world.hlsl", "tree_foliage_shadow_vertex", ST_VS },
    [SH_TREE_FOL_SHADOW_PS] = { "hm_world.hlsl", "tree_foliage_shadow_fragment", ST_PS },
    [SH_TREE_FOL_VS]        = { "hm_world.hlsl", "tree_foliage_vertex", ST_VS },
    [SH_TREE_FOL_PS]        = { "hm_world.hlsl", "tree_foliage_fragment", ST_PS },
    [SH_TREE_FAR_VS]        = { "hm_world.hlsl", "tree_far_vertex", ST_VS },
    [SH_TREE_FAR_PS]        = { "hm_world.hlsl", "tree_far_fragment", ST_PS },
    [SH_TREE_DISC_VS]       = { "hm_world.hlsl", "tree_shadow_disc_vertex", ST_VS },
    [SH_TREE_DISC_PS]       = { "hm_world.hlsl", "tree_shadow_disc_fragment", ST_PS },
    [SH_KICKER_SHADOW_VS]   = { "hm_world.hlsl", "kicker_shadow_vertex", ST_VS },
    [SH_KICKER_VS]          = { "hm_world.hlsl", "kicker_vertex", ST_VS },
    [SH_KICKER_SNOW_PS]     = { "hm_world.hlsl", "kicker_snow_fragment", ST_PS },
    [SH_KICKER_DYE_PS]      = { "hm_world.hlsl", "kicker_dye_fragment", ST_PS },
    [SH_KICKER_FLAG_VS]     = { "hm_world.hlsl", "kicker_flag_vertex", ST_VS },
    [SH_BOULDER_SHADOW_VS]  = { "hm_world.hlsl", "boulder_shadow_vertex", ST_VS },
    [SH_BOULDER_VS]         = { "hm_world.hlsl", "boulder_vertex", ST_VS },
    [SH_BOULDER_PS]         = { "hm_world.hlsl", "boulder_fragment", ST_PS },
    [SH_POLE_VS]            = { "hm_world.hlsl", "pole_vertex", ST_VS },
    [SH_STATIC_SHADOW_VS]   = { "hm_world.hlsl", "static_shadow_vertex", ST_VS },
    [SH_STATIC_VS]          = { "hm_world.hlsl", "static_vertex", ST_VS },
    [SH_PROP_PS]            = { "hm_actors.hlsl", "prop_fragment", ST_PS },
    [SH_ACTOR_PS]           = { "hm_actors.hlsl", "actor_fragment", ST_PS },
    [SH_SKIER_SHADOW_VS]    = { "hm_actors.hlsl", "skier_shadow_vertex", ST_VS },
    [SH_SKIER_VS]           = { "hm_actors.hlsl", "skier_vertex", ST_VS },
    [SH_GHOST_PS]           = { "hm_actors.hlsl", "ghost_fragment", ST_PS },
    [SH_FOE_VS]             = { "hm_actors.hlsl", "foe_vertex", ST_VS },
    [SH_DYN_PROP_VS]        = { "hm_actors.hlsl", "dyn_prop_vertex", ST_VS },
    [SH_ORB_VS]             = { "hm_fx.hlsl", "orb_vertex", ST_VS },
    [SH_ORB_PS]             = { "hm_fx.hlsl", "orb_fragment", ST_PS },
    [SH_TRACK_VS]           = { "hm_fx.hlsl", "track_vertex", ST_VS },
    [SH_TRACK_PS]           = { "hm_fx.hlsl", "track_fragment", ST_PS },
    [SH_PARTICLE_VS]        = { "hm_fx.hlsl", "particle_vertex", ST_VS },
    [SH_PARTICLE_PS]        = { "hm_fx.hlsl", "particle_fragment", ST_PS },
    [SH_POST_VS]            = { "hm_fx.hlsl", "post_vertex", ST_VS },
    [SH_DEPTH_RESOLVE_PS]   = { "hm_fx.hlsl", "depth_resolve_ms_fragment", ST_PS },
    [SH_DOF_EXTRACT_PS]     = { "hm_fx.hlsl", "dof_extract_fragment", ST_PS },
    [SH_BLOOM_EXTRACT_PS]   = { "hm_fx.hlsl", "bloom_extract_fragment", ST_PS },
    [SH_BLOOM_BLUR_PS]      = { "hm_fx.hlsl", "bloom_blur_fragment", ST_PS },
    [SH_TAA_PS]             = { "hm_fx.hlsl", "taa_resolve_fragment", ST_PS },
    [SH_COMPOSITE_PS]       = { "hm_fx.hlsl", "composite_agx_fragment", ST_PS },
    [SH_BAKE_CRAG_H]        = { "hm_bake.hlsl", "bake_crag_height", ST_CS },
    [SH_BAKE_CRAG_S]        = { "hm_bake.hlsl", "bake_crag_surface", ST_CS },
    [SH_BAKE_BARK_H]        = { "hm_bake.hlsl", "bake_bark_height", ST_CS },
    [SH_BAKE_BARK_S]        = { "hm_bake.hlsl", "bake_bark_surface", ST_CS },
    [SH_BAKE_TURF]          = { "hm_bake.hlsl", "bake_turf_height", ST_CS },
    [SH_BAKE_CONIFER]       = { "hm_bake.hlsl", "bake_conifer_atlas", ST_CS },
};

/* Compiling them all one after another takes a while the first time (FXC is slow on the terrain's materials),
 * so they are compiled on as many threads as there are processors; D3DCompile may be called from any thread. */
typedef struct {
    const char *hlsl_dir;
    const char *cache_dir;
    ID3DBlob *blobs[SH_COUNT];
    volatile LONG next;
    volatile LONG failed;
    volatile LONG compiled;
    char err[2048];
    CRITICAL_SECTION lock;
} compile_job;

static DWORD WINAPI compile_worker(LPVOID arg) {
    compile_job *job = (compile_job *)arg;
    for (;;) {
        LONG i = InterlockedIncrement(&job->next) - 1;
        if (i >= SH_COUNT) break;
        const shader_def *d = &k_shaders[i];
        const char *target = d->stage == ST_VS ? "vs_5_0" : (d->stage == ST_PS ? "ps_5_0" : "cs_5_0");
        char err[2048];
        LARGE_INTEGER t0;
        QueryPerformanceCounter(&t0);
        job->blobs[i] = hm_render_compile(job->hlsl_dir, job->cache_dir, d->file, d->entry, target, err, sizeof(err));
        if (!job->blobs[i]) {
            EnterCriticalSection(&job->lock);
            if (!job->failed) snprintf(job->err, sizeof(job->err), "%s", err);
            job->failed = 1;
            LeaveCriticalSection(&job->lock);
        }
    }
    return 0;
}

/* ---------------- GPU resources ---------------- */

typedef struct {
    ID3D11Buffer *buf;
    int count;
} vbuf;

/* A dynamic StructuredBuffer the CPU fills each frame (Metal's `MTLResourceStorageModeShared` instance buffers). */
typedef struct {
    ID3D11Buffer *buf;
    ID3D11ShaderResourceView *srv;
    int stride;
    int cap;
} sbuf;

typedef struct {
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    ID3D11RenderTargetView *rtv;
    ID3D11UnorderedAccessView *uav;
} gtex;

typedef enum { LAYOUT_NONE, LAYOUT_PATCH, LAYOUT_MESH, LAYOUT_SKIN, LAYOUT_FOLIAGE, LAYOUT_TRACK, LAYOUT_ICE } layout_kind;
typedef enum { BLEND_OPAQUE, BLEND_ALPHA, BLEND_A2C } blend_kind;

typedef struct {
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11InputLayout *il;
    blend_kind blend;
} pipe;

typedef enum { CULL_NONE = 0, CULL_BACK = 1, CULL_FRONT = 2 } cull_mode;
typedef enum { BIAS_NONE = 0, BIAS_SHADOW = 1, BIAS_TERRAIN_SHADOW = 2, BIAS_DYE = 3 } bias_kind;

struct hm_renderer {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    hm_game *game;
    hm_render_counts counts;

    int msaa_samples;
    int rt_samples;
    bool taa_history_valid;
    int last_dungeon_mode;

    /* Scene pipelines */
    pipe terrain, sky, tree, tree_foliage, tree_far, tree_disc;
    pipe kicker_snow, kicker_dye, kicker_flag;
    pipe boulder, pole, static_p, lake_ice, skier, ghost, foe, dyn_prop, orb, track, particle;
    /* Shadow pass pipelines */
    pipe tree_shadow, tree_foliage_shadow, boulder_shadow, kicker_shadow, static_shadow, terrain_shadow, skier_shadow;
    /* Post */
    pipe depth_resolve_ms, dof_extract, taa_resolve, bloom_extract, bloom_blur, composite;
    ID3D11ComputeShader *cs[6];

    /* States */
    ID3D11BlendState *blend_opaque, *blend_alpha, *blend_a2c;
    ID3D11DepthStencilState *depth_write, *depth_read_only, *depth_off;
    ID3D11RasterizerState *rs_cache[3][2][2][4];
    cull_mode rs_cull;
    bool rs_ccw, rs_wire;
    bias_kind rs_bias;
    ID3D11SamplerState *samplers[5];
    ID3D11SamplerState *sampler_cmp;

    /* Constant buffers (`hm_common.hlsli`: b0..b5) */
    ID3D11Buffer *cb_frame, *cb_skier, *cb_post, *cb_bones, *cb_identity_bones, *cb_bake, *cb_draw;
    UINT draw_inst_base;
    bool draw_cb_valid;

    /* Offscreen MSAA/1x HDR, TAA history, resolved depth & half-res bloom/DoF targets */
    gtex hdr_msaa, hdr_resolve, taa_history, taa_output, depth_resolve, bloom_a, bloom_b, dof_a, dof_b;
    ID3D11Texture2D *depth_tex;
    ID3D11DepthStencilView *depth_dsv;
    ID3D11ShaderResourceView *depth_srv;
    int rt_w, rt_h, bloom_w, bloom_h;

    /* Shadow map */
    ID3D11Texture2D *shadow_tex;
    ID3D11DepthStencilView *shadow_dsv;
    ID3D11ShaderResourceView *shadow_srv;

    /* Terrain & procedural textures */
    gtex snow, near_t, far_t, piste, ridge_near, ridge_far, cover;
    uint32_t sun_serial;
    gtex crag_map, crag_norm, turf_map, conifer_atlas, bark_fir_map, bark_fir_norm, bark_pine_map, bark_pine_norm;

    /* Geometry */
    ID3D11Buffer *patch_vb, *patch_ib;
    int patch_index_count;
    sbuf patch_inst, terrain_shadow_inst;

    vbuf tree_vb[HM_TREE_PROTO_COUNT], tree_fol_vb[HM_TREE_PROTO_COUNT];
    vbuf tree_mid_vb[HM_TREE_PROTO_COUNT], tree_mid_fol_vb[HM_TREE_PROTO_COUNT];
    vbuf tree_far_vb, tree_disc_vb;
    sbuf tree_inst, tree_mid_inst, tree_far_inst, tree_shadow_inst;

    vbuf boulder_vb;
    sbuf boulder_inst, boulder_shadow_inst;
    vbuf pole_vb;
    sbuf pole_inst;

    vbuf static_world_vb, lake_ice_vb, kicker_snow_vb, kicker_dye_vb, kicker_flag_vb;

    vbuf skier_vb, poles_vb, walker_vb, horse_vb, mounted_vb;
    vbuf weapon_vb[HM_WEAP_COUNT], mounted_weapon_vb[HM_WEAP_COUNT];
    vbuf foe_vb[6], npc_vb, folk_vb[3];
    sbuf foe_inst, npc_inst, peer_inst;

    vbuf dyn_prop_vb;
    sbuf dyn_prop_inst;
    vbuf spec_vb[6];
    sbuf spec_inst;
    vbuf ice_jump_vb, chute_vb, cart_vb;
    sbuf return_inst;

    sbuf orb_inst;
    vbuf dungeon_vb;
    ID3D11Buffer *track_vb;
    sbuf particle_inst;

    /* CPU staging for the instance lists put together each frame */
    hm_tree_instance *tree_stage;
    hm_cdlod_patch *patch_stage;
    hm_dyn_prop *dyn_stage;
};

static const char *k_stage_names[] = { "vertex", "pixel", "compute" };

/* ---------------- Resource helpers ---------------- */

static bool make_vb(hm_renderer *r, vbuf *out, const void *data, int count, size_t stride) {
    out->buf = NULL;
    out->count = 0;
    if (!data || count <= 0) return true;
    D3D11_BUFFER_DESC bd = { 0 };
    bd.ByteWidth = (UINT)((size_t)count * stride);
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init = { data, 0, 0 };
    if (FAILED(ID3D11Device_CreateBuffer(r->dev, &bd, &init, &out->buf))) return false;
    out->count = count;
    return true;
}

static bool make_sbuf(hm_renderer *r, sbuf *out, int cap, int stride) {
    memset(out, 0, sizeof(*out));
    if (cap < 1) cap = 1;
    D3D11_BUFFER_DESC bd = { 0 };
    bd.ByteWidth = (UINT)(cap * stride);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = (UINT)stride;
    if (FAILED(ID3D11Device_CreateBuffer(r->dev, &bd, NULL, &out->buf))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd;
    memset(&sd, 0, sizeof(sd));
    sd.Format = DXGI_FORMAT_UNKNOWN;
    sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sd.Buffer.FirstElement = 0;
    sd.Buffer.NumElements = (UINT)cap;
    if (FAILED(ID3D11Device_CreateShaderResourceView(r->dev, (ID3D11Resource *)out->buf, &sd, &out->srv))) return false;
    out->stride = stride;
    out->cap = cap;
    return true;
}

static void sbuf_upload(hm_renderer *r, sbuf *b, const void *data, int count) {
    if (!b->buf || count <= 0) return;
    if (count > b->cap) count = b->cap;
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(r->ctx, (ID3D11Resource *)b->buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, data, (size_t)count * (size_t)b->stride);
        ID3D11DeviceContext_Unmap(r->ctx, (ID3D11Resource *)b->buf, 0);
    }
}

static ID3D11Buffer *make_cb(hm_renderer *r, UINT size, const void *init_data) {
    D3D11_BUFFER_DESC bd = { 0 };
    bd.ByteWidth = (size + 15u) & ~15u;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA init = { init_data, 0, 0 };
    if (init_data) {
        bd.Usage = D3D11_USAGE_IMMUTABLE;
    } else {
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    }
    ID3D11Buffer *b = NULL;
    ID3D11Device_CreateBuffer(r->dev, &bd, init_data ? &init : NULL, &b);
    return b;
}

static void cb_update(hm_renderer *r, ID3D11Buffer *b, const void *data, size_t size) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(r->ctx, (ID3D11Resource *)b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, data, size);
        ID3D11DeviceContext_Unmap(r->ctx, (ID3D11Resource *)b, 0);
    }
}

static void gtex_release(gtex *t) {
    SAFE_RELEASE(t->srv);
    SAFE_RELEASE(t->rtv);
    SAFE_RELEASE(t->uav);
    SAFE_RELEASE(t->tex);
}

/* Metal's `uploadFloatGrid`, `uploadMaskR8` and `uploadRGBA8`: textures read once, as uploaded. */
static bool upload_tex(hm_renderer *r, gtex *t, DXGI_FORMAT fmt, int w, int h, const void *data, UINT pitch) {
    memset(t, 0, sizeof(*t));
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    D3D11_TEXTURE2D_DESC td = { 0 };
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init = { data, pitch, 0 };
    void *zeros = NULL;
    if (!data) {
        size_t bpp = (fmt == DXGI_FORMAT_R8_UNORM) ? 1 : 4;
        zeros = calloc((size_t)w * (size_t)h, bpp);
        init.pSysMem = zeros;
        init.SysMemPitch = (UINT)((size_t)w * bpp);
    }
    HRESULT hr = ID3D11Device_CreateTexture2D(r->dev, &td, &init, &t->tex);
    free(zeros);
    if (FAILED(hr)) return false;
    return SUCCEEDED(ID3D11Device_CreateShaderResourceView(r->dev, (ID3D11Resource *)t->tex, NULL, &t->srv));
}

/* A texture the bake writes (UAV) and the scene samples (SRV), with mips made after (`generateMipmapsForTexture`). */
static bool make_bake_tex(hm_renderer *r, gtex *t, DXGI_FORMAT fmt, int w, int h, bool mips) {
    memset(t, 0, sizeof(*t));
    D3D11_TEXTURE2D_DESC td = { 0 };
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = mips ? 0 : 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | (mips ? D3D11_BIND_RENDER_TARGET : 0);
    td.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    if (FAILED(ID3D11Device_CreateTexture2D(r->dev, &td, NULL, &t->tex))) return false;
    if (FAILED(ID3D11Device_CreateShaderResourceView(r->dev, (ID3D11Resource *)t->tex, NULL, &t->srv))) return false;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud;
    memset(&ud, 0, sizeof(ud));
    ud.Format = fmt;
    ud.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    ud.Texture2D.MipSlice = 0;
    return SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(r->dev, (ID3D11Resource *)t->tex, &ud, &t->uav));
}

static bool make_rt(hm_renderer *r, gtex *t, DXGI_FORMAT fmt, int w, int h, int samples, bool srv) {
    memset(t, 0, sizeof(*t));
    D3D11_TEXTURE2D_DESC td = { 0 };
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = (UINT)samples;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | (srv ? D3D11_BIND_SHADER_RESOURCE : 0);
    if (FAILED(ID3D11Device_CreateTexture2D(r->dev, &td, NULL, &t->tex))) return false;
    if (FAILED(ID3D11Device_CreateRenderTargetView(r->dev, (ID3D11Resource *)t->tex, NULL, &t->rtv))) return false;
    if (srv && FAILED(ID3D11Device_CreateShaderResourceView(r->dev, (ID3D11Resource *)t->tex, NULL, &t->srv))) return false;
    return true;
}

/* ---------------- Pipelines ---------------- */

static bool make_layout(hm_renderer *r, layout_kind kind, ID3DBlob *vs_code, ID3D11InputLayout **out) {
    *out = NULL;
    D3D11_INPUT_ELEMENT_DESC e[6];
    UINT n = 0;
#define EL(i, fmt, off) do { e[n].SemanticName = "ATTR"; e[n].SemanticIndex = (i); e[n].Format = (fmt); \
    e[n].InputSlot = 0; e[n].AlignedByteOffset = (off); e[n].InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA; \
    e[n].InstanceDataStepRate = 0; n++; } while (0)
    switch (kind) {
        case LAYOUT_NONE: return true;
        case LAYOUT_PATCH:
            EL(0, DXGI_FORMAT_R32G32_FLOAT, 0);
            break;
        case LAYOUT_MESH:
            EL(0, DXGI_FORMAT_R32G32B32_FLOAT, 0);
            EL(1, DXGI_FORMAT_R32G32B32_FLOAT, 12);
            EL(2, DXGI_FORMAT_R32G32B32_FLOAT, 24);
            EL(3, DXGI_FORMAT_R32_FLOAT, 36);
            break;
        case LAYOUT_SKIN:
            EL(0, DXGI_FORMAT_R32G32B32_FLOAT, 0);
            EL(1, DXGI_FORMAT_R32G32B32_FLOAT, 12);
            EL(2, DXGI_FORMAT_R32G32B32_FLOAT, 24);
            EL(3, DXGI_FORMAT_R32_FLOAT, 36);
            EL(4, DXGI_FORMAT_R32G32_FLOAT, 40);
            EL(5, DXGI_FORMAT_R32G32_FLOAT, 48);
            break;
        case LAYOUT_FOLIAGE:
            EL(0, DXGI_FORMAT_R32G32B32_FLOAT, 0);
            EL(1, DXGI_FORMAT_R32G32B32_FLOAT, 12);
            EL(2, DXGI_FORMAT_R32G32B32_FLOAT, 24);
            EL(3, DXGI_FORMAT_R32G32_FLOAT, 36);
            EL(4, DXGI_FORMAT_R32_FLOAT, 44);
            break;
        case LAYOUT_TRACK:
            EL(0, DXGI_FORMAT_R32G32B32_FLOAT, 0);
            EL(1, DXGI_FORMAT_R32G32B32_FLOAT, 12);
            EL(2, DXGI_FORMAT_R32G32B32A32_FLOAT, 24);
            EL(3, DXGI_FORMAT_R32G32_FLOAT, 40);
            break;
        case LAYOUT_ICE:
            EL(0, DXGI_FORMAT_R32G32B32_FLOAT, 0);
            EL(1, DXGI_FORMAT_R32G32_FLOAT, 12);
            break;
    }
#undef EL
    return SUCCEEDED(ID3D11Device_CreateInputLayout(r->dev, e, n, ID3D10Blob_GetBufferPointer(vs_code),
                                                    ID3D10Blob_GetBufferSize(vs_code), out));
}

static bool make_pipe(hm_renderer *r, pipe *p, ID3DBlob **blobs, int vs, int ps, layout_kind layout, blend_kind blend) {
    memset(p, 0, sizeof(*p));
    p->blend = blend;
    if (FAILED(ID3D11Device_CreateVertexShader(r->dev, ID3D10Blob_GetBufferPointer(blobs[vs]),
                                               ID3D10Blob_GetBufferSize(blobs[vs]), NULL, &p->vs))) return false;
    if (ps >= 0 && FAILED(ID3D11Device_CreatePixelShader(r->dev, ID3D10Blob_GetBufferPointer(blobs[ps]),
                                                          ID3D10Blob_GetBufferSize(blobs[ps]), NULL, &p->ps))) return false;
    return make_layout(r, layout, blobs[vs], &p->il);
}

static void pipe_release(pipe *p) {
    SAFE_RELEASE(p->vs);
    SAFE_RELEASE(p->ps);
    SAFE_RELEASE(p->il);
}

static void use_pipe(hm_renderer *r, const pipe *p) {
    ID3D11DeviceContext_IASetInputLayout(r->ctx, p->il);
    ID3D11DeviceContext_VSSetShader(r->ctx, p->vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(r->ctx, p->ps, NULL, 0);
    ID3D11BlendState *bs = r->blend_opaque;
    if (p->blend == BLEND_ALPHA) bs = r->blend_alpha;
    else if (p->blend == BLEND_A2C && r->msaa_samples > 1) bs = r->blend_a2c;
    float factor[4] = { 0, 0, 0, 0 };
    ID3D11DeviceContext_OMSetBlendState(r->ctx, bs, factor, 0xffffffffu);
}

/* ---------------- Encoder state, kept as a Metal render encoder keeps it ---------------- */

static void rs_apply(hm_renderer *r) {
    ID3D11RasterizerState **slot = &r->rs_cache[r->rs_cull][r->rs_ccw][r->rs_wire][r->rs_bias];
    if (!*slot) {
        D3D11_RASTERIZER_DESC rd;
        memset(&rd, 0, sizeof(rd));
        rd.FillMode = r->rs_wire ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
        rd.CullMode = r->rs_cull == CULL_BACK ? D3D11_CULL_BACK : (r->rs_cull == CULL_FRONT ? D3D11_CULL_FRONT : D3D11_CULL_NONE);
        rd.FrontCounterClockwise = r->rs_ccw ? TRUE : FALSE;
        rd.DepthClipEnable = TRUE;
        rd.MultisampleEnable = TRUE;
        /* Metal's `setDepthBias:slopeScale:clamp:` — the same formula for a float depth buffer, but D3D11 takes the
         * constant part as a whole number. */
        switch (r->rs_bias) {
            case BIAS_SHADOW:         rd.DepthBias = 2;  rd.SlopeScaledDepthBias = 2.0f;  rd.DepthBiasClamp = 0.02f;  break;
            case BIAS_TERRAIN_SHADOW: rd.DepthBias = 3;  rd.SlopeScaledDepthBias = 3.2f;  rd.DepthBiasClamp = 0.035f; break;
            case BIAS_DYE:            rd.DepthBias = -2; rd.SlopeScaledDepthBias = -2.0f; rd.DepthBiasClamp = 0.0f;   break;
            default: break;
        }
        ID3D11Device_CreateRasterizerState(r->dev, &rd, slot);
    }
    ID3D11DeviceContext_RSSetState(r->ctx, *slot);
}

static void rs_reset(hm_renderer *r) {
    r->rs_cull = CULL_NONE;
    r->rs_ccw = false;
    r->rs_wire = false;
    r->rs_bias = BIAS_NONE;
    rs_apply(r);
}

static void set_cull(hm_renderer *r, cull_mode c) { r->rs_cull = c; rs_apply(r); }
static void set_ccw(hm_renderer *r, bool ccw)    { r->rs_ccw = ccw; rs_apply(r); }
static void set_wire(hm_renderer *r, bool w)     { r->rs_wire = w; rs_apply(r); }
static void set_bias(hm_renderer *r, bias_kind b) { r->rs_bias = b; rs_apply(r); }

static void set_depth(hm_renderer *r, ID3D11DepthStencilState *ds) {
    ID3D11DeviceContext_OMSetDepthStencilState(r->ctx, ds, 0);
}

static void set_viewport(hm_renderer *r, float w, float h) {
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, w, h, 0.0f, 1.0f };
    ID3D11DeviceContext_RSSetViewports(r->ctx, 1, &vp);
}

/* Textures keep their Metal index as register, for both stages (as `setVertexTexture` and `setFragmentTexture`). */
static void set_tex(hm_renderer *r, UINT slot, ID3D11ShaderResourceView *srv) {
    ID3D11DeviceContext_VSSetShaderResources(r->ctx, slot, 1, &srv);
    ID3D11DeviceContext_PSSetShaderResources(r->ctx, slot, 1, &srv);
}

static void unbind_all_srvs(hm_renderer *r) {
    ID3D11ShaderResourceView *none[24] = { 0 };
    ID3D11DeviceContext_VSSetShaderResources(r->ctx, 0, 24, none);
    ID3D11DeviceContext_PSSetShaderResources(r->ctx, 0, 24, none);
}

/* Instance buffers (`hm_common.hlsli`: t16 patches .. t23 particles) are read by the vertex stage only. */
static void set_inst(hm_renderer *r, UINT slot, const sbuf *b, int base) {
    ID3D11DeviceContext_VSSetShaderResources(r->ctx, slot, 1, (ID3D11ShaderResourceView *const *)&b->srv);
    if (!r->draw_cb_valid || r->draw_inst_base != (UINT)base) {
        UINT d[4] = { (UINT)base, 0, 0, 0 };
        cb_update(r, r->cb_draw, d, sizeof(d));
        r->draw_inst_base = (UINT)base;
        r->draw_cb_valid = true;
    }
}

static void set_vb(hm_renderer *r, ID3D11Buffer *vb, UINT stride) {
    UINT offset = 0;
    ID3D11DeviceContext_IASetVertexBuffers(r->ctx, 0, 1, &vb, &stride, &offset);
}

static void draw(hm_renderer *r, int vertex_count, int instance_count) {
    if (vertex_count <= 0 || instance_count <= 0) return;
    if (instance_count == 1) ID3D11DeviceContext_Draw(r->ctx, (UINT)vertex_count, 0);
    else ID3D11DeviceContext_DrawInstanced(r->ctx, (UINT)vertex_count, (UINT)instance_count, 0, 0);
}

static void draw_vb(hm_renderer *r, const vbuf *vb, UINT stride, int instance_count) {
    if (!vb->buf || vb->count <= 0) return;
    set_vb(r, vb->buf, stride);
    draw(r, vb->count, instance_count);
}

static void set_cbs(hm_renderer *r) {
    ID3D11Buffer *cbs[6] = { r->cb_frame, r->cb_skier, r->cb_post, r->cb_bones, r->cb_bake, r->cb_draw };
    ID3D11DeviceContext_VSSetConstantBuffers(r->ctx, 0, 6, cbs);
    ID3D11DeviceContext_PSSetConstantBuffers(r->ctx, 0, 6, cbs);
}

static void set_bones(hm_renderer *r, ID3D11Buffer *b) {
    ID3D11DeviceContext_VSSetConstantBuffers(r->ctx, 3, 1, &b);
}

/* ---------------- Render targets (Metal's `ensurePostTargetsW:h:`) ---------------- */

static int supported_samples(hm_renderer *r, int want) {
    while (want > 1) {
        UINT q1 = 0, q2 = 0;
        ID3D11Device_CheckMultisampleQualityLevels(r->dev, DXGI_FORMAT_R16G16B16A16_FLOAT, (UINT)want, &q1);
        ID3D11Device_CheckMultisampleQualityLevels(r->dev, DXGI_FORMAT_D32_FLOAT, (UINT)want, &q2);
        if (q1 > 0 && q2 > 0) return want;
        want /= 2;
    }
    return 1;
}

static void ensure_post_targets(hm_renderer *r, int w, int h) {
    if (w < 16) w = 16;
    if (h < 16) h = 16;
    if (r->rt_w == w && r->rt_h == h && r->rt_samples == r->msaa_samples && r->hdr_resolve.tex) return;
    gtex_release(&r->hdr_msaa);
    gtex_release(&r->hdr_resolve);
    gtex_release(&r->taa_history);
    gtex_release(&r->taa_output);
    gtex_release(&r->depth_resolve);
    gtex_release(&r->bloom_a);
    gtex_release(&r->bloom_b);
    gtex_release(&r->dof_a);
    gtex_release(&r->dof_b);
    SAFE_RELEASE(r->depth_srv);
    SAFE_RELEASE(r->depth_dsv);
    SAFE_RELEASE(r->depth_tex);
    r->rt_w = w;
    r->rt_h = h;
    r->rt_samples = r->msaa_samples;
    r->taa_history_valid = false;

    make_rt(r, &r->hdr_resolve, DXGI_FORMAT_R16G16B16A16_FLOAT, w, h, 1, true);
    make_rt(r, &r->taa_history, DXGI_FORMAT_R16G16B16A16_FLOAT, w, h, 1, true);
    make_rt(r, &r->taa_output, DXGI_FORMAT_R16G16B16A16_FLOAT, w, h, 1, true);
    if (r->msaa_samples > 1) {
        make_rt(r, &r->hdr_msaa, DXGI_FORMAT_R16G16B16A16_FLOAT, w, h, r->msaa_samples, false);
        make_rt(r, &r->depth_resolve, DXGI_FORMAT_R32_FLOAT, w, h, 1, true);
    }
    D3D11_TEXTURE2D_DESC dd = { 0 };
    dd.Width = (UINT)w;
    dd.Height = (UINT)h;
    dd.MipLevels = 1;
    dd.ArraySize = 1;
    dd.Format = DXGI_FORMAT_R32_TYPELESS;
    dd.SampleDesc.Count = (UINT)r->msaa_samples;
    dd.Usage = D3D11_USAGE_DEFAULT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(r->dev, &dd, NULL, &r->depth_tex))) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dsvd = { 0 };
        dsvd.Format = DXGI_FORMAT_D32_FLOAT;
        dsvd.ViewDimension = (r->msaa_samples > 1) ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
        ID3D11Device_CreateDepthStencilView(r->dev, (ID3D11Resource *)r->depth_tex, &dsvd, &r->depth_dsv);

        D3D11_SHADER_RESOURCE_VIEW_DESC srvd = { 0 };
        srvd.Format = DXGI_FORMAT_R32_FLOAT;
        srvd.ViewDimension = (r->msaa_samples > 1) ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
        if (r->msaa_samples <= 1) srvd.Texture2D.MipLevels = 1;
        ID3D11Device_CreateShaderResourceView(r->dev, (ID3D11Resource *)r->depth_tex, &srvd, &r->depth_srv);
    }
    r->bloom_w = (w / 2) > 8 ? (w / 2) : 8;
    r->bloom_h = (h / 2) > 8 ? (h / 2) : 8;
    make_rt(r, &r->bloom_a, DXGI_FORMAT_R16G16B16A16_FLOAT, r->bloom_w, r->bloom_h, 1, true);
    make_rt(r, &r->bloom_b, DXGI_FORMAT_R16G16B16A16_FLOAT, r->bloom_w, r->bloom_h, 1, true);
    make_rt(r, &r->dof_a,   DXGI_FORMAT_R16G16B16A16_FLOAT, r->bloom_w, r->bloom_h, 1, true);
    make_rt(r, &r->dof_b,   DXGI_FORMAT_R16G16B16A16_FLOAT, r->bloom_w, r->bloom_h, 1, true);
}

static void rebuild_dungeon_buffer(hm_renderer *r, const hm_dungeon *d) {
    hm_scene_buf mb = { 0 };
    hm_scene_dungeon(&mb, d);
    if (mb.count > 0) {
        vbuf fresh = { 0 };
        if (make_vb(r, &fresh, mb.data, mb.count, sizeof(hm_scene_vert))) {
            SAFE_RELEASE(r->dungeon_vb.buf);
            r->dungeon_vb = fresh;
        }
    }
    hm_scene_buf_free(&mb);
}

/* ---------------- The bake (Metal's `bakeProceduralTexturesFromPath:`) ---------------- */

static void cs_run(hm_renderer *r, int kernel, ID3D11ShaderResourceView *in0,
                   ID3D11UnorderedAccessView *u0, ID3D11UnorderedAccessView *u1, ID3D11UnorderedAccessView *u2,
                   int w, int h) {
    ID3D11DeviceContext *c = r->ctx;
    ID3D11UnorderedAccessView *uavs[3] = { u0, u1, u2 };
    ID3D11DeviceContext_CSSetShader(c, r->cs[kernel], NULL, 0);
    ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &in0);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 3, uavs, NULL);
    ID3D11DeviceContext_CSSetConstantBuffers(c, 4, 1, &r->cb_bake);
    ID3D11DeviceContext_Dispatch(c, (UINT)((w + 15) / 16), (UINT)((h + 15) / 16), 1);
    /* Unbound after each dispatch, so the next may read as a texture what this one wrote. */
    ID3D11UnorderedAccessView *no_uav[3] = { 0 };
    ID3D11ShaderResourceView *no_srv = NULL;
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 3, no_uav, NULL);
    ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &no_srv);
}

static bool bake_procedural_textures(hm_renderer *r) {
    const int cragSz = 1024, turfSz = 512, confW = 1024, confH = 1024, barkSz = 512;
    gtex scratchH, scratchBarkH;
    if (!make_bake_tex(r, &scratchH, DXGI_FORMAT_R32_FLOAT, cragSz, cragSz, false)) return false;
    if (!make_bake_tex(r, &scratchBarkH, DXGI_FORMAT_R32_FLOAT, barkSz, barkSz, false)) return false;
    bool ok = make_bake_tex(r, &r->crag_map, DXGI_FORMAT_R8G8B8A8_UNORM, cragSz, cragSz, true)
           && make_bake_tex(r, &r->crag_norm, DXGI_FORMAT_R8G8B8A8_UNORM, cragSz, cragSz, true)
           && make_bake_tex(r, &r->bark_fir_map, DXGI_FORMAT_R8G8B8A8_UNORM, barkSz, barkSz, true)
           && make_bake_tex(r, &r->bark_fir_norm, DXGI_FORMAT_R8G8B8A8_UNORM, barkSz, barkSz, true)
           && make_bake_tex(r, &r->bark_pine_map, DXGI_FORMAT_R8G8B8A8_UNORM, barkSz, barkSz, true)
           && make_bake_tex(r, &r->bark_pine_norm, DXGI_FORMAT_R8G8B8A8_UNORM, barkSz, barkSz, true)
           && make_bake_tex(r, &r->turf_map, DXGI_FORMAT_R8_UNORM, turfSz, turfSz, true)
           && make_bake_tex(r, &r->conifer_atlas, DXGI_FORMAT_R8G8B8A8_UNORM, confW, confH, true);
    if (ok) {
        UINT kind[4] = { 0, 0, 0, 0 };
        cb_update(r, r->cb_bake, kind, sizeof(kind));
        cs_run(r, 0, NULL, scratchH.uav, NULL, NULL, cragSz, cragSz);
        cs_run(r, 1, scratchH.srv, NULL, r->crag_map.uav, r->crag_norm.uav, cragSz, cragSz);

        /* Exact `barkFir` (kind=0) & `barkPine` (kind=1) albedo+roughness & normal maps (`textures.ts` L327-328) */
        cs_run(r, 2, NULL, scratchBarkH.uav, NULL, NULL, barkSz, barkSz);
        cs_run(r, 3, scratchBarkH.srv, NULL, r->bark_fir_map.uav, r->bark_fir_norm.uav, barkSz, barkSz);
        kind[0] = 1;
        cb_update(r, r->cb_bake, kind, sizeof(kind));
        cs_run(r, 2, NULL, scratchBarkH.uav, NULL, NULL, barkSz, barkSz);
        cs_run(r, 3, scratchBarkH.srv, NULL, r->bark_pine_map.uav, r->bark_pine_norm.uav, barkSz, barkSz);

        cs_run(r, 4, NULL, r->turf_map.uav, NULL, NULL, turfSz, turfSz);
        cs_run(r, 5, NULL, r->conifer_atlas.uav, NULL, NULL, confW, confH);

        ID3D11DeviceContext_GenerateMips(r->ctx, r->crag_map.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->crag_norm.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->bark_fir_map.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->bark_fir_norm.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->bark_pine_map.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->bark_pine_norm.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->turf_map.srv);
        ID3D11DeviceContext_GenerateMips(r->ctx, r->conifer_atlas.srv);
        ID3D11DeviceContext_Flush(r->ctx);
    }
    gtex_release(&scratchH);
    gtex_release(&scratchBarkH);
    return ok;
}

/* ---------------- Making the renderer (Metal's `initWithDevice:...`) ---------------- */

static double now_ms(void) {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

static bool make_mesh_vb(hm_renderer *r, vbuf *out, hm_scene_buf *mb) {
    bool ok = make_vb(r, out, mb->data, mb->count, sizeof(hm_scene_vert));
    hm_scene_buf_free(mb);
    return ok;
}

static bool make_foliage_vb(hm_renderer *r, vbuf *out, hm_foliage_buf *fb) {
    bool ok = make_vb(r, out, fb->data, fb->count, sizeof(hm_foliage_vert));
    hm_foliage_buf_free(fb);
    return ok;
}

static bool make_skin_vb(hm_renderer *r, vbuf *out, hm_skin_mesh *sm) {
    bool ok = make_vb(r, out, sm->data, sm->count, sizeof(hm_skin_vert));
    hm_skin_mesh_free(sm);
    memset(sm, 0, sizeof(*sm));
    return ok;
}

static bool make_model_vb(hm_renderer *r, vbuf *out, hm_mesh *m) {
    bool ok = make_vb(r, out, m->data, m->count, sizeof(hm_mesh_vert));
    hm_mesh_free(m);
    memset(m, 0, sizeof(*m));
    return ok;
}

hm_renderer *hm_render_create(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                              const char *hlsl_dir, const char *cache_dir, const char *glb_path,
                              hm_game *game, char *err, int err_cap) {
    hm_renderer *r = (hm_renderer *)calloc(1, sizeof(hm_renderer));
    if (!r) { snprintf(err, (size_t)err_cap, "out of memory"); return NULL; }
    r->dev = dev;
    r->ctx = ctx;
    r->game = game;
    r->last_dungeon_mode = -1;
    hm_game *g = game;

    /* 0. Compile every shader (or take it from the cache) */
    double t0 = now_ms();
    compile_job job;
    memset(&job, 0, sizeof(job));
    job.hlsl_dir = hlsl_dir;
    job.cache_dir = cache_dir;
    InitializeCriticalSection(&job.lock);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int nthreads = (int)si.dwNumberOfProcessors;
    if (nthreads < 1) nthreads = 1;
    if (nthreads > 16) nthreads = 16;
    HANDLE threads[16];
    for (int i = 0; i < nthreads; i++) threads[i] = CreateThread(NULL, 0, compile_worker, &job, 0, NULL);
    WaitForMultipleObjects((DWORD)nthreads, threads, TRUE, INFINITE);
    for (int i = 0; i < nthreads; i++) CloseHandle(threads[i]);
    DeleteCriticalSection(&job.lock);
    r->counts.compile_ms = now_ms() - t0;
    if (job.failed) {
        snprintf(err, (size_t)err_cap, "shader compile failed: %s", job.err);
        for (int i = 0; i < SH_COUNT; i++) SAFE_RELEASE(job.blobs[i]);
        free(r);
        return NULL;
    }
    ID3DBlob **b = job.blobs;
    (void)k_stage_names;

    bool ok = true;
    /* Scene pipelines */
    ok = ok && make_pipe(r, &r->terrain, b, SH_TERRAIN_VS, SH_TERRAIN_PS, LAYOUT_PATCH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->sky, b, SH_SKY_VS, SH_SKY_PS, LAYOUT_NONE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->tree, b, SH_TREE_BARK_VS, SH_TREE_BARK_PS, LAYOUT_FOLIAGE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->tree_foliage, b, SH_TREE_FOL_VS, SH_TREE_FOL_PS, LAYOUT_FOLIAGE, BLEND_A2C);
    ok = ok && make_pipe(r, &r->tree_far, b, SH_TREE_FAR_VS, SH_TREE_FAR_PS, LAYOUT_FOLIAGE, BLEND_A2C);
    ok = ok && make_pipe(r, &r->tree_disc, b, SH_TREE_DISC_VS, SH_TREE_DISC_PS, LAYOUT_FOLIAGE, BLEND_ALPHA);
    ok = ok && make_pipe(r, &r->kicker_snow, b, SH_KICKER_VS, SH_KICKER_SNOW_PS, LAYOUT_FOLIAGE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->kicker_dye, b, SH_KICKER_VS, SH_KICKER_DYE_PS, LAYOUT_FOLIAGE, BLEND_ALPHA);
    ok = ok && make_pipe(r, &r->kicker_flag, b, SH_KICKER_FLAG_VS, SH_PROP_PS, LAYOUT_FOLIAGE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->pole, b, SH_POLE_VS, SH_PROP_PS, LAYOUT_MESH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->static_p, b, SH_STATIC_VS, SH_PROP_PS, LAYOUT_MESH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->lake_ice, b, SH_LAKE_ICE_VS, SH_LAKE_ICE_PS, LAYOUT_ICE, BLEND_ALPHA);
    ok = ok && make_pipe(r, &r->boulder, b, SH_BOULDER_VS, SH_BOULDER_PS, LAYOUT_MESH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->dyn_prop, b, SH_DYN_PROP_VS, SH_PROP_PS, LAYOUT_MESH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->foe, b, SH_FOE_VS, SH_ACTOR_PS, LAYOUT_SKIN, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->skier, b, SH_SKIER_VS, SH_ACTOR_PS, LAYOUT_SKIN, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->ghost, b, SH_SKIER_VS, SH_GHOST_PS, LAYOUT_SKIN, BLEND_ALPHA);
    ok = ok && make_pipe(r, &r->orb, b, SH_ORB_VS, SH_ORB_PS, LAYOUT_NONE, BLEND_ALPHA);
    ok = ok && make_pipe(r, &r->track, b, SH_TRACK_VS, SH_TRACK_PS, LAYOUT_TRACK, BLEND_ALPHA);
    ok = ok && make_pipe(r, &r->particle, b, SH_PARTICLE_VS, SH_PARTICLE_PS, LAYOUT_NONE, BLEND_ALPHA);
    /* Shadow pass pipelines (depth only, 2048x2048) */
    ok = ok && make_pipe(r, &r->tree_shadow, b, SH_TREE_SHADOW_VS, -1, LAYOUT_FOLIAGE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->tree_foliage_shadow, b, SH_TREE_FOL_SHADOW_VS, SH_TREE_FOL_SHADOW_PS, LAYOUT_FOLIAGE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->boulder_shadow, b, SH_BOULDER_SHADOW_VS, -1, LAYOUT_MESH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->kicker_shadow, b, SH_KICKER_SHADOW_VS, -1, LAYOUT_FOLIAGE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->static_shadow, b, SH_STATIC_SHADOW_VS, -1, LAYOUT_MESH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->terrain_shadow, b, SH_TERRAIN_SHADOW_VS, -1, LAYOUT_PATCH, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->skier_shadow, b, SH_SKIER_SHADOW_VS, -1, LAYOUT_SKIN, BLEND_OPAQUE);
    /* Post-FX (MSAA depth min-resolve + DoF extract + TAA resolve + half-res selective bloom + ACES/AgX/Neutral/FXAA composite) */
    ok = ok && make_pipe(r, &r->depth_resolve_ms, b, SH_POST_VS, SH_DEPTH_RESOLVE_PS, LAYOUT_NONE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->dof_extract, b, SH_POST_VS, SH_DOF_EXTRACT_PS, LAYOUT_NONE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->taa_resolve, b, SH_POST_VS, SH_TAA_PS, LAYOUT_NONE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->bloom_extract, b, SH_POST_VS, SH_BLOOM_EXTRACT_PS, LAYOUT_NONE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->bloom_blur, b, SH_POST_VS, SH_BLOOM_BLUR_PS, LAYOUT_NONE, BLEND_OPAQUE);
    ok = ok && make_pipe(r, &r->composite, b, SH_POST_VS, SH_COMPOSITE_PS, LAYOUT_NONE, BLEND_OPAQUE);
    for (int k = 0; k < 6 && ok; k++) {
        ID3DBlob *cb = b[SH_BAKE_CRAG_H + k];
        ok = SUCCEEDED(ID3D11Device_CreateComputeShader(dev, ID3D10Blob_GetBufferPointer(cb), ID3D10Blob_GetBufferSize(cb),
                                                         NULL, &r->cs[k]));
    }
    for (int i = 0; i < SH_COUNT; i++) SAFE_RELEASE(job.blobs[i]);
    if (!ok) {
        snprintf(err, (size_t)err_cap, "creating the Direct3D shaders failed (input layouts or bytecode)");
        hm_render_destroy(r);
        return NULL;
    }

    /* States */
    {
        D3D11_BLEND_DESC bd;
        memset(&bd, 0, sizeof(bd));
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        ID3D11Device_CreateBlendState(dev, &bd, &r->blend_opaque);
        bd.AlphaToCoverageEnable = TRUE;
        ID3D11Device_CreateBlendState(dev, &bd, &r->blend_a2c);
        bd.AlphaToCoverageEnable = FALSE;
        /* Metal's blending as the host sets it: colour by source alpha, the alpha channel left at One/Zero. */
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        ID3D11Device_CreateBlendState(dev, &bd, &r->blend_alpha);

        D3D11_DEPTH_STENCIL_DESC dd;
        memset(&dd, 0, sizeof(dd));
        dd.DepthEnable = TRUE;
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        ID3D11Device_CreateDepthStencilState(dev, &dd, &r->depth_write);
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        ID3D11Device_CreateDepthStencilState(dev, &dd, &r->depth_read_only);
        dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
        ID3D11Device_CreateDepthStencilState(dev, &dd, &r->depth_off);

        /* The shaders' `constexpr sampler`s: sLin, sWrap, sWrapAniso, sClampMip, sClampAniso, then sCmp (s5). */
        D3D11_SAMPLER_DESC sd;
        memset(&sd, 0, sizeof(sd));
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = 0.0f; /* Metal's default `mip_filter::none` reads the base level only */
        ID3D11Device_CreateSamplerState(dev, &sd, &r->samplers[0]);
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        ID3D11Device_CreateSamplerState(dev, &sd, &r->samplers[1]);
        sd.Filter = D3D11_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = 8;
        ID3D11Device_CreateSamplerState(dev, &sd, &r->samplers[2]);
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.MaxAnisotropy = 0;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        ID3D11Device_CreateSamplerState(dev, &sd, &r->samplers[3]);
        sd.Filter = D3D11_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = 8;
        ID3D11Device_CreateSamplerState(dev, &sd, &r->samplers[4]);
        sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sd.MaxAnisotropy = 0;
        sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        ID3D11Device_CreateSamplerState(dev, &sd, &r->sampler_cmp);

        r->cb_frame = make_cb(r, sizeof(hm_gpu_frame_uniforms), NULL);
        r->cb_skier = make_cb(r, sizeof(hm_gpu_skier_uniforms), NULL);
        r->cb_post  = make_cb(r, sizeof(hm_gpu_post_uniforms), NULL);
        r->cb_bones = make_cb(r, HM_MAX_BONES * sizeof(hm_mat4), NULL);
        hm_mat4 id_bones[HM_MAX_BONES];
        for (int i = 0; i < HM_MAX_BONES; i++) id_bones[i] = hm_mat4_identity();
        r->cb_identity_bones = make_cb(r, sizeof(id_bones), id_bones);
        r->cb_bake = make_cb(r, 16, NULL);
        r->cb_draw = make_cb(r, 16, NULL);

        D3D11_TEXTURE2D_DESC td = { 0 };
        td.Width = td.Height = HM_SHADOW_SIZE;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_TYPELESS;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Device_CreateTexture2D(dev, &td, NULL, &r->shadow_tex);
        D3D11_DEPTH_STENCIL_VIEW_DESC dsv;
        memset(&dsv, 0, sizeof(dsv));
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)r->shadow_tex, &dsv, &r->shadow_dsv);
        D3D11_SHADER_RESOURCE_VIEW_DESC srv;
        memset(&srv, 0, sizeof(srv));
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = 1;
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)r->shadow_tex, &srv, &r->shadow_srv);
        if (!r->blend_opaque || !r->depth_write || !r->samplers[4] || !r->sampler_cmp || !r->cb_frame || !r->cb_draw ||
            !r->shadow_dsv || !r->shadow_srv) {
            snprintf(err, (size_t)err_cap, "creating the Direct3D states failed");
            hm_render_destroy(r);
            return NULL;
        }
    }
    {
        int want = (g->aa_mode == HM_AA_MSAA4) ? 4 : (g->aa_mode == HM_AA_MSAA2 ? 2 : 1);
        r->msaa_samples = supported_samples(r, want);
        r->counts.msaa = supported_samples(r, 4);
    }

    /* Procedural textures, baked once on the GPU */
    double b0 = now_ms();
    if (!bake_procedural_textures(r)) {
        snprintf(err, (size_t)err_cap, "baking the procedural textures failed");
        hm_render_destroy(r);
        return NULL;
    }
    r->counts.bake_ms = now_ms() - b0;

    /* Upload terrain, RGBA piste-flow & ridge-shadow textures once */
    upload_tex(r, &r->snow, DXGI_FORMAT_R32_FLOAT, g->slice.snow.nx, g->slice.snow.nz, g->slice.snow.data,
               (UINT)g->slice.snow.nx * sizeof(float));
    upload_tex(r, &r->near_t, DXGI_FORMAT_R32_FLOAT, g->slice.near_grid.nx, g->slice.near_grid.nz, g->slice.near_grid.data,
               (UINT)g->slice.near_grid.nx * sizeof(float));
    upload_tex(r, &r->far_t, DXGI_FORMAT_R32_FLOAT, g->slice.far_grid.nx, g->slice.far_grid.nz, g->slice.far_grid.data,
               (UINT)g->slice.far_grid.nx * sizeof(float));
    upload_tex(r, &r->piste, DXGI_FORMAT_R16G16B16A16_UNORM, g->slice.piste_nx, g->slice.piste_nz, g->slice.piste_rgba,
               (UINT)g->slice.piste_nx * 8u);
    upload_tex(r, &r->ridge_near, DXGI_FORMAT_R8_UNORM, g->slice.near_grid.nx, g->slice.near_grid.nz, g->slice.ridge_near,
               (UINT)g->slice.near_grid.nx);
    upload_tex(r, &r->ridge_far, DXGI_FORMAT_R8_UNORM, g->slice.far_grid.nx, g->slice.far_grid.nz, g->slice.ridge_far,
               (UINT)g->slice.far_grid.nx);
    /* The far woods are painted where the trees go by (`woods_cover`: the world's cover, woods laid on below `WOODS_UP`) */
    upload_tex(r, &r->cover, DXGI_FORMAT_R8_UNORM, g->slice.far_grid.nx, g->slice.far_grid.nz,
               g->world.woods_cover ? g->world.woods_cover : g->slice.cover,
               (UINT)g->slice.far_grid.nx);

    /* Static 64x64 CDLOD patch mesh */
    {
        const int R = HM_CDLOD_PATCH_RES;
        const int vcount = (R + 1) * (R + 1);
        float *verts = (float *)malloc((size_t)vcount * 2 * sizeof(float));
        int vi = 0;
        for (int z = 0; z <= R; z++) {
            for (int x = 0; x <= R; x++) {
                verts[vi++] = (float)x;
                verts[vi++] = (float)z;
            }
        }
        vbuf pv = { 0 };
        make_vb(r, &pv, verts, vcount, 2 * sizeof(float));
        r->patch_vb = pv.buf;
        free(verts);

        const int icount = R * R * 6;
        uint16_t *idx = (uint16_t *)malloc((size_t)icount * sizeof(uint16_t));
        int ii = 0;
        for (int z = 0; z < R; z++) {
            for (int x = 0; x < R; x++) {
                uint16_t a = (uint16_t)(z * (R + 1) + x);
                uint16_t bb = (uint16_t)(a + 1);
                uint16_t c = (uint16_t)((z + 1) * (R + 1) + x);
                uint16_t d = (uint16_t)(c + 1);
                idx[ii++] = a; idx[ii++] = c; idx[ii++] = bb;
                idx[ii++] = bb; idx[ii++] = c; idx[ii++] = d;
            }
        }
        D3D11_BUFFER_DESC ibd = { 0 };
        ibd.ByteWidth = (UINT)((size_t)icount * sizeof(uint16_t));
        ibd.Usage = D3D11_USAGE_IMMUTABLE;
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA init = { idx, 0, 0 };
        ID3D11Device_CreateBuffer(dev, &ibd, &init, &r->patch_ib);
        r->patch_index_count = icount;
        free(idx);
        make_sbuf(r, &r->patch_inst, HM_CDLOD_MAX_VISIBLE, sizeof(hm_cdlod_patch));
        make_sbuf(r, &r->terrain_shadow_inst, HM_CDLOD_MAX_VISIBLE, sizeof(hm_cdlod_patch));
    }

    /* 8 uniquely grown conifer prototypes (4 spruce + 4 mountain pine) x 2 detail tiers, `farTrees` billboards
     * and grounded contact-shadow discs */
    for (int p = 0; p < HM_TREE_PROTO_COUNT; p++) {
        int is_pine = (p >= HM_TREE_VARIANTS) ? 1 : 0;
        int variant = p % HM_TREE_VARIANTS;
        hm_foliage_buf wfb = { 0 }, ffb = { 0 };
        hm_scene_conifer(&wfb, &ffb, is_pine, variant, true);
        r->counts.tree[p] = wfb.count;
        r->counts.tree_fol[p] = ffb.count;
        make_foliage_vb(r, &r->tree_vb[p], &wfb);
        make_foliage_vb(r, &r->tree_fol_vb[p], &ffb);

        hm_foliage_buf mwfb = { 0 }, mffb = { 0 };
        hm_scene_conifer(&mwfb, &mffb, is_pine, variant, false);
        r->counts.tree_mid[p] = mwfb.count;
        r->counts.tree_mid_fol[p] = mffb.count;
        make_foliage_vb(r, &r->tree_mid_vb[p], &mwfb);
        make_foliage_vb(r, &r->tree_mid_fol_vb[p], &mffb);
    }
    {
        hm_foliage_buf far_fb = { 0 }, disc_fb = { 0 };
        hm_scene_far_tree(&far_fb);
        make_foliage_vb(r, &r->tree_far_vb, &far_fb);
        hm_scene_tree_disc(&disc_fb);
        make_foliage_vb(r, &r->tree_disc_vb, &disc_fb);
        make_sbuf(r, &r->tree_inst, HM_MAX_VISIBLE_TREES, sizeof(hm_tree_instance));
        make_sbuf(r, &r->tree_mid_inst, HM_MAX_VISIBLE_TREES, sizeof(hm_tree_instance));
        make_sbuf(r, &r->tree_far_inst, HM_MAX_VISIBLE_TREES, sizeof(hm_tree_instance));
        make_sbuf(r, &r->tree_shadow_inst, HM_MAX_SHADOW_TREES, sizeof(hm_tree_instance));
    }
    {
        hm_scene_buf mb = { 0 };
        hm_scene_boulder(&mb);
        make_mesh_vb(r, &r->boulder_vb, &mb);
        make_sbuf(r, &r->boulder_inst, HM_MAX_VISIBLE_BOULDERS, sizeof(hm_boulder_instance));
        make_sbuf(r, &r->boulder_shadow_inst, HM_MAX_SHADOW_BOULDERS, sizeof(hm_boulder_instance));
    }
    {
        hm_scene_buf mb = { 0 };
        hm_scene_pole(&mb);
        make_mesh_vb(r, &r->pole_vb, &mb);
        if (g->world.pole_count > 0) {
            make_sbuf(r, &r->pole_inst, g->world.pole_count, sizeof(hm_pole_instance));
            sbuf_upload(r, &r->pole_inst, g->world.poles, g->world.pole_count);
        }
    }
    {
        hm_scene_buf mb = { 0 };
        hm_scene_unit_box(&mb);
        make_mesh_vb(r, &r->dyn_prop_vb, &mb);
        make_sbuf(r, &r->dyn_prop_inst, HM_MAX_GPU_DYN_PROPS, sizeof(hm_dyn_prop));
        /* 6 dedicated sculpted 3D yeti-launch spectacle models (biplane, UFO, minecart, snowman, catapult, boulder) */
        for (int sk = 0; sk < 6; sk++) {
            hm_mesh spm = { 0 };
            hm_models_build_spectacle(&spm, sk);
            r->counts.spec[sk] = spm.count;
            make_model_vb(r, &r->spec_vb[sk], &spm);
        }
        make_sbuf(r, &r->spec_inst, 1, sizeof(hm_dyn_prop));
        hm_mesh m = { 0 };
        hm_models_build_ice_jump(&m);
        r->counts.ice_jump = m.count;
        make_model_vb(r, &r->ice_jump_vb, &m);
        hm_models_build_parachute(&m);
        r->counts.chute = m.count;
        make_model_vb(r, &r->chute_vb, &m);
        hm_models_build_rocket_cart(&m);
        r->counts.cart = m.count;
        make_model_vb(r, &r->cart_vb, &m);
        make_sbuf(r, &r->return_inst, 4, sizeof(hm_dyn_prop));
        make_sbuf(r, &r->peer_inst, HM_MAX_PEERS, sizeof(hm_gpu_foe));
    }
    {
        hm_scene_buf mb = { 0 };
        hm_scene_static_world(&mb, &g->world, &g->slice);
        hm_scene_cave_mouths(&mb, &g->dungeon, &g->slice);
        make_mesh_vb(r, &r->static_world_vb, &mb);
    }
    {
        hm_ice_vert *iv = NULL;
        int n = hm_scene_lake_ice(&g->world.lake, &iv);
        make_vb(r, &r->lake_ice_vb, iv, n, sizeof(hm_ice_vert));
        free(iv);
    }
    {
        hm_foliage_buf kSnow = { 0 }, kDye = { 0 }, kFlag = { 0 };
        hm_scene_kickers(&kSnow, &kDye, &kFlag, &g->world, &g->slice);
        make_foliage_vb(r, &r->kicker_snow_vb, &kSnow);
        make_foliage_vb(r, &r->kicker_dye_vb, &kDye);
        make_foliage_vb(r, &r->kicker_flag_vb, &kFlag);
    }

    /* GPU-skinned GLB hero, walker, articulated horse, 5 held 3D weapons, 6 foes (incl. draugr) & NPCs */
    {
        hm_skin_mesh sm = { 0 };
        hm_models_build_skier(&sm, glb_path);
        r->counts.skier = sm.count;
        make_skin_vb(r, &r->skier_vb, &sm);
        hm_models_build_poles(&sm);
        r->counts.poles = sm.count;
        make_skin_vb(r, &r->poles_vb, &sm);
        hm_models_build_walker(&sm, glb_path);
        r->counts.walker = sm.count;
        make_skin_vb(r, &r->walker_vb, &sm);
        hm_models_build_horse(&sm, glb_path, false);
        r->counts.horse = sm.count;
        make_skin_vb(r, &r->horse_vb, &sm);
        hm_models_build_horse(&sm, glb_path, true);
        r->counts.mounted = sm.count;
        make_skin_vb(r, &r->mounted_vb, &sm);
        for (int wk = 0; wk < HM_WEAP_COUNT; wk++) {
            hm_models_build_weapon(&sm, wk, false);
            r->counts.weapon[wk] = sm.count;
            make_skin_vb(r, &r->weapon_vb[wk], &sm);
            hm_models_build_weapon(&sm, wk, true);
            make_skin_vb(r, &r->mounted_weapon_vb[wk], &sm);
        }
        for (int fk = 0; fk < 6; fk++) {
            hm_models_build_foe_kind(&sm, fk, glb_path);
            r->counts.foe[fk] = sm.count;
            make_skin_vb(r, &r->foe_vb[fk], &sm);
        }
        hm_models_build_npc(&sm, glb_path);
        r->counts.npc = sm.count;
        make_skin_vb(r, &r->npc_vb, &sm);
        /* Hooded & robed dungeon folk (`slopeFolk.ts`: 0 = seated hermit, 1 = kneeling captive, 2 = tomb spirit) */
        for (int pk = 0; pk < 3; pk++) {
            hm_models_build_folk(&sm, pk);
            r->counts.folk[pk] = sm.count;
            make_skin_vb(r, &r->folk_vb[pk], &sm);
        }
        make_sbuf(r, &r->foe_inst, HM_MAX_FOES, sizeof(hm_gpu_foe));
        make_sbuf(r, &r->npc_inst, HM_MAX_NPCS + 4, sizeof(hm_gpu_foe));
        make_sbuf(r, &r->orb_inst, HM_MAX_GPU_ORBS, sizeof(hm_gpu_orb));
    }

    rebuild_dungeon_buffer(r, &g->dungeon);

    {
        D3D11_BUFFER_DESC bd = { 0 };
        bd.ByteWidth = (UINT)(HM_TRACK_MAX_SEGMENTS * 24 * sizeof(hm_track_vert));
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Device_CreateBuffer(dev, &bd, NULL, &r->track_vb);
    }
    make_sbuf(r, &r->particle_inst, HM_MAX_TOTAL_PARTS, sizeof(hm_gpu_particle));

    r->tree_stage = (hm_tree_instance *)malloc(HM_MAX_VISIBLE_TREES * sizeof(hm_tree_instance));
    r->patch_stage = (hm_cdlod_patch *)malloc(HM_CDLOD_MAX_VISIBLE * sizeof(hm_cdlod_patch));
    r->dyn_stage = (hm_dyn_prop *)malloc(HM_MAX_GPU_DYN_PROPS * sizeof(hm_dyn_prop));
    if (!r->tree_stage || !r->patch_stage || !r->dyn_stage || !r->patch_vb || !r->patch_ib || !r->track_vb) {
        snprintf(err, (size_t)err_cap, "creating the scene's buffers failed");
        hm_render_destroy(r);
        return NULL;
    }
    return r;
}

static void vbuf_release(vbuf *v) { SAFE_RELEASE(v->buf); v->count = 0; }
static void sbuf_release(sbuf *b) { SAFE_RELEASE(b->srv); SAFE_RELEASE(b->buf); }

void hm_render_destroy(hm_renderer *r) {
    if (!r) return;
    if (r->ctx) {
        ID3D11DeviceContext_ClearState(r->ctx);
        ID3D11DeviceContext_Flush(r->ctx);
    }
    pipe *pipes[] = {
        &r->terrain, &r->sky, &r->tree, &r->tree_foliage, &r->tree_far, &r->tree_disc, &r->kicker_snow, &r->kicker_dye,
        &r->kicker_flag, &r->boulder, &r->pole, &r->static_p, &r->lake_ice, &r->skier, &r->ghost, &r->foe, &r->dyn_prop,
        &r->orb, &r->track, &r->particle, &r->tree_shadow, &r->tree_foliage_shadow, &r->boulder_shadow,
        &r->kicker_shadow, &r->static_shadow, &r->terrain_shadow, &r->skier_shadow, &r->depth_resolve_ms, &r->dof_extract,
        &r->taa_resolve, &r->bloom_extract, &r->bloom_blur, &r->composite
    };
    for (size_t i = 0; i < sizeof(pipes) / sizeof(pipes[0]); i++) pipe_release(pipes[i]);
    for (int i = 0; i < 6; i++) SAFE_RELEASE(r->cs[i]);
    SAFE_RELEASE(r->blend_opaque); SAFE_RELEASE(r->blend_alpha); SAFE_RELEASE(r->blend_a2c);
    SAFE_RELEASE(r->depth_write); SAFE_RELEASE(r->depth_read_only); SAFE_RELEASE(r->depth_off);
    for (int a = 0; a < 3; a++) for (int b = 0; b < 2; b++) for (int c = 0; c < 2; c++) for (int d = 0; d < 4; d++)
        SAFE_RELEASE(r->rs_cache[a][b][c][d]);
    for (int i = 0; i < 5; i++) SAFE_RELEASE(r->samplers[i]);
    SAFE_RELEASE(r->sampler_cmp);
    SAFE_RELEASE(r->cb_frame); SAFE_RELEASE(r->cb_skier); SAFE_RELEASE(r->cb_post); SAFE_RELEASE(r->cb_bones);
    SAFE_RELEASE(r->cb_identity_bones); SAFE_RELEASE(r->cb_bake); SAFE_RELEASE(r->cb_draw);
    gtex *texs[] = {
        &r->hdr_msaa, &r->hdr_resolve, &r->taa_history, &r->taa_output, &r->depth_resolve, &r->bloom_a, &r->bloom_b, &r->dof_a, &r->dof_b,
        &r->snow, &r->near_t, &r->far_t, &r->piste, &r->ridge_near, &r->ridge_far, &r->cover,
        &r->crag_map, &r->crag_norm, &r->turf_map, &r->conifer_atlas, &r->bark_fir_map, &r->bark_fir_norm,
        &r->bark_pine_map, &r->bark_pine_norm
    };
    for (size_t i = 0; i < sizeof(texs) / sizeof(texs[0]); i++) gtex_release(texs[i]);
    SAFE_RELEASE(r->depth_srv); SAFE_RELEASE(r->depth_dsv); SAFE_RELEASE(r->depth_tex);
    SAFE_RELEASE(r->shadow_srv); SAFE_RELEASE(r->shadow_dsv); SAFE_RELEASE(r->shadow_tex);
    SAFE_RELEASE(r->patch_vb); SAFE_RELEASE(r->patch_ib); SAFE_RELEASE(r->track_vb);
    vbuf *vbs[] = {
        &r->tree_far_vb, &r->tree_disc_vb, &r->boulder_vb, &r->pole_vb, &r->static_world_vb, &r->lake_ice_vb,
        &r->kicker_snow_vb, &r->kicker_dye_vb, &r->kicker_flag_vb, &r->skier_vb, &r->poles_vb, &r->walker_vb,
        &r->horse_vb, &r->mounted_vb, &r->npc_vb, &r->dyn_prop_vb, &r->ice_jump_vb, &r->chute_vb, &r->cart_vb,
        &r->dungeon_vb
    };
    for (size_t i = 0; i < sizeof(vbs) / sizeof(vbs[0]); i++) vbuf_release(vbs[i]);
    for (int i = 0; i < HM_TREE_PROTO_COUNT; i++) {
        vbuf_release(&r->tree_vb[i]); vbuf_release(&r->tree_fol_vb[i]);
        vbuf_release(&r->tree_mid_vb[i]); vbuf_release(&r->tree_mid_fol_vb[i]);
    }
    for (int i = 0; i < HM_WEAP_COUNT; i++) { vbuf_release(&r->weapon_vb[i]); vbuf_release(&r->mounted_weapon_vb[i]); }
    for (int i = 0; i < 6; i++) { vbuf_release(&r->foe_vb[i]); vbuf_release(&r->spec_vb[i]); }
    for (int i = 0; i < 3; i++) vbuf_release(&r->folk_vb[i]);
    sbuf *sbs[] = {
        &r->patch_inst, &r->terrain_shadow_inst, &r->tree_inst, &r->tree_mid_inst, &r->tree_far_inst,
        &r->tree_shadow_inst, &r->boulder_inst, &r->boulder_shadow_inst, &r->pole_inst, &r->foe_inst, &r->npc_inst,
        &r->peer_inst, &r->dyn_prop_inst, &r->spec_inst, &r->return_inst, &r->orb_inst, &r->particle_inst
    };
    for (size_t i = 0; i < sizeof(sbs) / sizeof(sbs[0]); i++) sbuf_release(sbs[i]);
    free(r->tree_stage);
    free(r->patch_stage);
    free(r->dyn_stage);
    free(r);
}

const hm_render_counts *hm_render_get_counts(const hm_renderer *r) {
    return &r->counts;
}

/* Bucket a list of trees by prototype (0..3 spruce, 4..7 pine) into `dst`, as the Metal renderer does. */
static int bucket_trees(const hm_tree_instance *src, int n, hm_tree_instance *dst, int cap,
                        int off[HM_TREE_PROTO_COUNT], int cnt[HM_TREE_PROTO_COUNT]) {
    int cur = 0;
    for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
        off[sp] = cur;
        cnt[sp] = 0;
        for (int i = 0; i < n; i++) {
            int s = (int)(src[i].species + 0.5f);
            if (s < 0) s = 0;
            if (s >= HM_TREE_PROTO_COUNT) s = HM_TREE_PROTO_COUNT - 1;
            if (s == sp && cur < cap) {
                dst[cur++] = src[i];
                cnt[sp]++;
            }
        }
    }
    return cur;
}

/* ---------------- One frame (Metal's `encodeFrameToPass:commandBuffer:viewportW:viewportH:`) ---------------- */

void hm_render_frame(hm_renderer *r, ID3D11RenderTargetView *final_rtv, float vw, float vh) {
    hm_game *g = r->game;
    ID3D11DeviceContext *ctx = r->ctx;
    /* Switch MSAA sample count (4x / 2x / 1x) when the anti-aliasing is changed in the Graphics menu */
    int wantSamples = (g->aa_mode == HM_AA_MSAA4) ? 4 : (g->aa_mode == HM_AA_MSAA2 ? 2 : 1);
    wantSamples = supported_samples(r, wantSamples);
    if (wantSamples != r->msaa_samples) r->msaa_samples = wantSamples;
    unbind_all_srvs(r);
    ensure_post_targets(r, (int)vw, (int)vh);
    if ((int)g->dungeon.mode != r->last_dungeon_mode) {
        r->last_dungeon_mode = (int)g->dungeon.mode;
        r->taa_history_valid = false;
    }
    if (r->sun_serial != g->sun_serial) { /* the sun moved: its ridges' shadows again */
        gtex_release(&r->ridge_near);
        gtex_release(&r->ridge_far);
        upload_tex(r, &r->ridge_near, DXGI_FORMAT_R8_UNORM, g->slice.near_grid.nx, g->slice.near_grid.nz, g->slice.ridge_near,
                   (UINT)g->slice.near_grid.nx);
        upload_tex(r, &r->ridge_far, DXGI_FORMAT_R8_UNORM, g->slice.far_grid.nx, g->slice.far_grid.nz, g->slice.ridge_far,
                   (UINT)g->slice.far_grid.nx);
        r->sun_serial = g->sun_serial;
    }
    if (g->dungeon.mesh_dirty) {
        rebuild_dungeon_buffer(r, &g->dungeon);
        g->dungeon.mesh_dirty = false;
    }

    hm_gpu_frame_uniforms u;
    memset(&u, 0, sizeof(u));
    u.view_proj     = g->view_proj;
    u.inv_view_proj = g->inv_view_proj;
    u.shadow_vp     = g->shadow_vp;
    u.cam_pos_time  = (hm_vec4){ g->cam_pos.x, g->cam_pos.y, g->cam_pos.z, g->time_sec };
    u.sun_dir_micro = (hm_vec4){ g->sun_dir.x, g->sun_dir.y, g->sun_dir.z, g->micro_detail ? 1.0f : 0.0f };
    u.snow_meta     = (hm_vec4){ g->slice.snow.x0, g->slice.snow.z0, 1.0f / g->slice.snow.cell, 0.0f };
    u.snow_size     = (hm_vec4){ (float)g->slice.snow.nx, (float)g->slice.snow.nz, 0.0f, 0.0f };
    u.near_meta     = (hm_vec4){ g->slice.near_grid.x0, g->slice.near_grid.z0, 1.0f / g->slice.near_grid.cell, 0.0f };
    u.near_size     = (hm_vec4){ (float)g->slice.near_grid.nx, (float)g->slice.near_grid.nz, 0.0f, 0.0f };
    u.far_meta      = (hm_vec4){ g->slice.far_grid.x0, g->slice.far_grid.z0, 1.0f / g->slice.far_grid.cell, 0.0f };
    u.far_size      = (hm_vec4){ (float)g->slice.far_grid.nx, (float)g->slice.far_grid.nz, 0.0f, 0.0f };
    u.piste_meta    = (hm_vec4){ g->slice.piste_x0, g->slice.piste_z0, 1.0f / fmaxf(g->slice.piste_cell, 0.25f), 0.0f };
    u.piste_size    = (hm_vec4){ (float)g->slice.piste_nx, (float)g->slice.piste_nz, 0.0f, 0.0f };
    /* The resort's haze, from 3000 to 11000 m (`fog` in `game/slopeLand.ts`) */
    u.flags         = (hm_vec4){ g->lod_heatmap ? 1.0f : 0.0f, 3000.0f, 11000.0f, (float)HM_CDLOD_PATCH_RES };
    u.fx_flags      = (hm_vec4){ g->shadows_on ? 1.0f : 0.0f, g->weather_on ? 1.0f : 0.0f, g->cam_yaw, g->snow_dust };
    float sqAbove   = g->slice.run_count > 0 ? g->slice.runs[0].squash_above : 300.0f;
    float sqKeep    = g->slice.run_count > 0 ? g->slice.runs[0].squash_keep  : 0.5f;
    float invSqKeep = sqKeep > 0.05f ? (1.0f / sqKeep) : 1.0f;
    if (g->slice.run_count > 0 && g->slice.runs[0].squash_shade > 0.0f) invSqKeep = g->slice.runs[0].squash_shade; /* (its mountains given their height back) */
    u.mat_params    = (hm_vec4){ sqAbove, invSqKeep, g->ultra_materials ? 1.0f : 0.0f, g->proj_scale_y };
    bool inDungeon  = (g->dungeon.mode != HM_CAVE_NONE);
    float torchStr  = inDungeon ? 0.72f : (g->night_amt * 1.15f);
    u.wx_params     = (hm_vec4){ g->night_amt, g->whiteout_amt, torchStr, inDungeon ? 1.0f : 0.0f };
    memset(u.dungeon_lights, 0, sizeof(u.dungeon_lights));
    if (inDungeon) {
        u.torch_pos = (hm_vec4){
            g->dungeon.px + sinf(g->dungeon.pyaw) * 1.4f,
            g->dungeon.py + 2.5f,
            g->dungeon.pz + cosf(g->dungeon.pyaw) * 1.4f,
            14.5f
        };
        /* Collect dungeon torches, braziers, campfire & cyan crystals and upload the 16 nearest */
        hm_vec4 cands[96];
        int nc = 0;
        for (int ti = 0; ti < g->dungeon.torch_count && nc < 96; ti++) {
            cands[nc++] = (hm_vec4){ g->dungeon.torches[ti].x, g->dungeon.torches[ti].y + 0.15f, g->dungeon.torches[ti].z, 1.15f };
        }
        if (g->dungeon.mode == HM_CAVE_INSIDE && nc + 4 < 96) {
            cands[nc++] = (hm_vec4){ 2.2f, 0.9f, 4.5f, 1.65f }; /* Campfire */
            cands[nc++] = (hm_vec4){ g->dungeon.hermit_x + 0.9f, 0.65f, g->dungeon.hermit_z - 0.5f, 0.75f };
            for (int bi = 0; bi < g->dungeon.braziers_lit && bi < 3; bi++) {
                cands[nc++] = (hm_vec4){ 0.0f, 1.75f, g->dungeon.brazier_z[bi], 1.45f };
            }
            for (int ri = 0; ri < g->dungeon.room_count && nc + 2 < 96; ri++) {
                const hm_droom *rr = &g->dungeon.rooms[ri];
                if (rr->tag == HM_ROOM_FLOODED || rr->tag == HM_ROOM_CHASM) {
                    cands[nc++] = (hm_vec4){ rr->x0 + 1.8f, rr->floor_y + 1.6f, 0.5f * (rr->z0 + rr->z1), -0.85f };
                }
            }
        }
        for (int li = 0; li < 16 && li < nc; li++) {
            int best = li;
            float best_d2 = 1e30f;
            for (int j = li; j < nc; j++) {
                float dx = cands[j].x - g->dungeon.px, dz = cands[j].z - g->dungeon.pz;
                float d2 = dx * dx + dz * dz;
                if (d2 < best_d2) { best_d2 = d2; best = j; }
            }
            if (best_d2 > 1e20f) break;
            hm_vec4 tmp = cands[li]; cands[li] = cands[best]; cands[best] = tmp;
            u.dungeon_lights[li] = cands[li];
        }
    } else {
        u.torch_pos = (hm_vec4){ g->skier.x + sinf(g->skier.heading) * 6.0f, g->skier.y + 3.0f, g->skier.z + cosf(g->skier.heading) * 6.0f, 48.0f };
        /* Outdoors at night/dusk, upload the 16 nearest Threewaters village lamps & rink torches into `u.dungeon_lights`! */
        if (g->night_amt > 0.02f && g->world.lamp_light_count > 0) {
            hm_vec4 cands[HM_MAX_LAMP_LIGHTS];
            int nc = g->world.lamp_light_count;
            if (nc > HM_MAX_LAMP_LIGHTS) nc = HM_MAX_LAMP_LIGHTS;
            for (int i = 0; i < nc; i++) cands[i] = g->world.lamp_lights[i];
            float ref_x = (g->cam_mode == HM_CAM_FREE) ? g->cam_pos.x : g->skier.x;
            float ref_z = (g->cam_mode == HM_CAM_FREE) ? g->cam_pos.z : g->skier.z;
            for (int li = 0; li < 16 && li < nc; li++) {
                int best = li;
                float best_d2 = 1e30f;
                for (int j = li; j < nc; j++) {
                    float dx = cands[j].x - ref_x, dz = cands[j].z - ref_z;
                    float d2 = dx * dx + dz * dz;
                    if (d2 < best_d2) { best_d2 = d2; best = j; }
                }
                if (best_d2 > 220.0f * 220.0f) break;
                hm_vec4 tmp = cands[li]; cands[li] = cands[best]; cands[best] = tmp;
                u.dungeon_lights[li] = (hm_vec4){ cands[li].x, cands[li].y, cands[li].z, cands[li].w * g->night_amt };
            }
        }
    }
    if (!inDungeon && g->village.in_interior) {
        u.room_cut = (hm_vec4){ g->village.room_x, g->village.room_z, g->village.room_r, g->village.room_cut_y };
    }
    if (!inDungeon && g->ret.fold_active) {
        u.fold_ab   = (hm_vec4){ g->ret.fold_from_k, g->ret.fold_from_c, g->ret.fold_to_k, g->ret.fold_to_c };
        u.fold_wave = (hm_vec4){ g->ret.fold_cx, g->ret.fold_cz, g->ret.fold_front, g->ret.fold_width };
        u.fold_fx   = (hm_vec4){ g->ret.fold_glow, g->ret.fold_tinge, 1.0f, 0.0f };
    } else {
        u.fold_ab   = (hm_vec4){ 1.0f, 0.0f, 1.0f, 0.0f };
        u.fold_wave = (hm_vec4){ 0.0f, 0.0f, 0.0f, 100.0f };
        u.fold_fx   = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
    }
    u.post_params = (hm_vec4){ g->bloom_on ? 0.36f : 0.0f, 1.0f /* HDR linear mode */, g->combat.hurt_flash,
                               (r->msaa_samples > 1) ? 1.0f : 0.0f };

    hm_gpu_skier_uniforms su;
    memset(&su, 0, sizeof(su));
    su.view_proj     = g->view_proj;
    su.shadow_vp     = g->shadow_vp;
    if (inDungeon) {
        su.pos_heading     = (hm_vec4){ g->dungeon.px, g->dungeon.py, g->dungeon.pz, g->dungeon.pyaw };
        su.pose_params     = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
        su.ground_n_absorb = (hm_vec4){ 0.0f, 1.0f, 0.0f, 0.0f };
    } else {
        float vis_y = g->skier.y - (g->skier.airborne ? 0.0f : (g->skier.sunk - g->skier.g180_lift));
        su.pos_heading     = (hm_vec4){ g->skier.x + g->skier.g180_shift_x, vis_y, g->skier.z + g->skier.g180_shift_z, g->skier.ski_yaw };
        su.pose_params     = (hm_vec4){ 0.0f, g->skier.tuck_amt, g->skier.vis_spin, g->skier.vis_flip };
        su.ground_n_absorb = (hm_vec4){ g->skier.ground_n.x, g->skier.ground_n.y, g->skier.ground_n.z, g->skier.absorb };
        su.extra_pose      = (hm_vec4){ g->skier.vis_roll, g->skier.vis_cork, g->anim.ragdoll.active ? 1.0f : 0.0f, g->skier.vis_pitch };
    }
    su.sun_dir_speed = (hm_vec4){ g->sun_dir.x, g->sun_dir.y, g->sun_dir.z, g->skier.speed };
    su.tint_alpha    = (hm_vec4){ 1.0f, 1.0f, 1.0f, 1.0f };

    cb_update(r, r->cb_frame, &u, sizeof(u));
    cb_update(r, r->cb_skier, &su, sizeof(su));
    cb_update(r, r->cb_bones, g->anim.bones, HM_MAX_BONES * sizeof(hm_mat4));
    r->draw_cb_valid = false;
    set_cbs(r);
    ID3D11SamplerState *smps[6] = { r->samplers[0], r->samplers[1], r->samplers[2], r->samplers[3], r->samplers[4], r->sampler_cmp };
    ID3D11DeviceContext_VSSetSamplers(ctx, 0, 6, smps);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 6, smps);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    bool onFootOrCave = (g->skier.on_foot || inDungeon);
    const vbuf *activeRider = onFootOrCave ? &r->walker_vb
                            : (g->rider_kind == HM_RIDER_MOUNTED) ? &r->mounted_vb
                            : (g->rider_kind == HM_RIDER_HORSE)   ? &r->horse_vb : &r->skier_vb;
    const UINT SKIN = sizeof(hm_skin_vert), MESH = sizeof(hm_scene_vert), FOL = sizeof(hm_foliage_vert);

    /* Sync GPU buffers */
    if (g->world.poles_dirty && g->world.pole_count > 0 && r->pole_inst.buf) {
        sbuf_upload(r, &r->pole_inst, g->world.poles, g->world.pole_count);
        g->world.poles_dirty = false;
    }
    if (g->cdlod.visible_count > 0) {
        sbuf_upload(r, &r->patch_inst, g->cdlod.visible, g->cdlod.visible_count);
    }

    /* Bucket near (`whole`), mid (`simple`), far (`painted`) and shadow trees across the 8 prototypes */
    int treeOff[HM_TREE_PROTO_COUNT] = { 0 }, treeCnt[HM_TREE_PROTO_COUNT] = { 0 };
    if (g->world.visible_tree_count > 0) {
        int n = bucket_trees(g->world.visible_trees, g->world.visible_tree_count, r->tree_stage, HM_MAX_VISIBLE_TREES, treeOff, treeCnt);
        sbuf_upload(r, &r->tree_inst, r->tree_stage, n);
    }
    int midOff[HM_TREE_PROTO_COUNT] = { 0 }, midCnt[HM_TREE_PROTO_COUNT] = { 0 };
    if (g->world.mid_tree_count > 0) {
        int n = bucket_trees(g->world.mid_trees, g->world.mid_tree_count, r->tree_stage, HM_MAX_VISIBLE_TREES, midOff, midCnt);
        sbuf_upload(r, &r->tree_mid_inst, r->tree_stage, n);
    }
    if (g->world.far_tree_count > 0) {
        sbuf_upload(r, &r->tree_far_inst, g->world.far_trees, g->world.far_tree_count);
    }
    int sTreeOff[HM_TREE_PROTO_COUNT] = { 0 }, sTreeCnt[HM_TREE_PROTO_COUNT] = { 0 };
    if (g->world.shadow_tree_count > 0) {
        int n = bucket_trees(g->world.shadow_trees, g->world.shadow_tree_count, r->tree_stage, HM_MAX_SHADOW_TREES, sTreeOff, sTreeCnt);
        sbuf_upload(r, &r->tree_shadow_inst, r->tree_stage, n);
    }
    if (g->world.visible_boulder_count > 0) {
        sbuf_upload(r, &r->boulder_inst, g->world.visible_boulders, g->world.visible_boulder_count);
    }
    if (g->world.shadow_boulder_count > 0) {
        sbuf_upload(r, &r->boulder_shadow_inst, g->world.shadow_boulders, g->world.shadow_boulder_count);
    }
    if (g->world.track_vert_count > 0) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)r->track_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            memcpy(m.pData, g->world.track_verts, (size_t)g->world.track_vert_count * sizeof(hm_track_vert));
            ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)r->track_vb, 0);
        }
    }
    if (g->world.gpu_particle_count > 0) {
        sbuf_upload(r, &r->particle_inst, g->world.gpu_particles, g->world.gpu_particle_count);
    }
    if (g->combat.gpu_orb_count > 0) {
        sbuf_upload(r, &r->orb_inst, g->combat.gpu_orbs, g->combat.gpu_orb_count);
    }

    /* Assemble unified dynamic props: spectacles + arena boosters + ice spires + blasts + splatters + birds + trail */
    int dynCount = 0;
    hm_dyn_prop *dynDst = r->dyn_stage;
    if (!inDungeon) {
        for (int i = 0; i < g->spectacle.dyn_prop_count && dynCount < HM_MAX_GPU_DYN_PROPS; i++) {
            dynDst[dynCount++] = g->spectacle.dyn_props[i];
        }
        /* Combat 3D weapon FX: target lock reticle, tracers, forked lightning, sword arc, rockets & gold sparks */
        if (g->combat.enabled) {
            for (int i = 0; i < g->combat.fx_prop_count && dynCount < HM_MAX_GPU_DYN_PROPS; i++) {
                dynDst[dynCount++] = g->combat.fx_props[i];
            }
        }
        /* Soaring alpine birds with flapping wings */
        for (int i = 0; i < g->world.bird_count && dynCount + 3 <= HM_MAX_GPU_DYN_PROPS; i++) {
            const hm_bird *bd = &g->world.birds[i];
            float flap = sinf(bd->wing_phase) * 0.42f;
            float cy = cosf(bd->yaw), sy = sinf(bd->yaw);
            dynDst[dynCount++] = (hm_dyn_prop){ bd->x, bd->y, bd->z, 0.35f, 0.22f, 1.05f, bd->yaw, 0.0f, 0.14f, 0.13f, 0.14f, 0.0f };
            dynDst[dynCount++] = (hm_dyn_prop){ bd->x + cy * 0.9f, bd->y + flap * 0.45f, bd->z - sy * 0.9f, 1.55f, 0.08f, 0.48f, bd->yaw, flap, 0.18f, 0.17f, 0.19f, 0.0f };
            dynDst[dynCount++] = (hm_dyn_prop){ bd->x - cy * 0.9f, bd->y + flap * 0.45f, bd->z + sy * 0.9f, 1.55f, 0.08f, 0.48f, bd->yaw, -flap, 0.18f, 0.17f, 0.19f, 0.0f };
        }
        /* Forgotten slope backcountry trail golden cairn markers */
        for (int i = 0; i < g->world.trail_count && dynCount < HM_MAX_GPU_DYN_PROPS; i++) {
            hm_vec3 tp = g->world.trail_pts[i];
            float glow = g->combat.has_forgotten_map ? 1.5f : 0.25f;
            dynDst[dynCount++] = (hm_dyn_prop){ tp.x, tp.y + 1.1f, tp.z, 0.42f, 2.2f, 0.42f, (float)i * 0.5f, 0.0f, 1.0f, 0.82f, 0.22f, glow };
        }
        if (dynCount > 0) sbuf_upload(r, &r->dyn_prop_inst, dynDst, dynCount);
    } else if (g->spectacle.dyn_prop_count > 0) {
        sbuf_upload(r, &r->dyn_prop_inst, g->spectacle.dyn_props, g->spectacle.dyn_prop_count);
    }

    /* ================= PASS 1: 2048x2048 directional sun shadow map ================= */
    if (g->shadows_on && !inDungeon) {
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, r->shadow_dsv);
        ID3D11DeviceContext_ClearDepthStencilView(ctx, r->shadow_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
        set_viewport(r, (float)HM_SHADOW_SIZE, (float)HM_SHADOW_SIZE);
        set_depth(r, r->depth_write);
        rs_reset(r);
        set_bias(r, BIAS_SHADOW);

        if (g->world.shadow_tree_count > 0) {
            use_pipe(r, &r->tree_shadow);
            set_cull(r, CULL_NONE);
            for (int k = 0; k < HM_TREE_PROTO_COUNT; k++) {
                if (sTreeCnt[k] <= 0) continue;
                set_inst(r, 17, &r->tree_shadow_inst, sTreeOff[k]);
                draw_vb(r, &r->tree_mid_vb[k], FOL, sTreeCnt[k]);
            }
            /* Alpha-tested lacy conifer foliage shadows */
            use_pipe(r, &r->tree_foliage_shadow);
            set_tex(r, 8, r->conifer_atlas.srv);
            for (int k = 0; k < HM_TREE_PROTO_COUNT; k++) {
                if (sTreeCnt[k] <= 0) continue;
                set_inst(r, 17, &r->tree_shadow_inst, sTreeOff[k]);
                draw_vb(r, &r->tree_mid_fol_vb[k], FOL, sTreeCnt[k]);
            }
        }
        if (g->world.shadow_boulder_count > 0) {
            use_pipe(r, &r->boulder_shadow);
            set_cull(r, CULL_BACK);
            set_inst(r, 18, &r->boulder_shadow_inst, 0);
            draw_vb(r, &r->boulder_vb, MESH, g->world.shadow_boulder_count);
        }
        if (r->kicker_snow_vb.count > 0) {
            use_pipe(r, &r->kicker_shadow);
            set_cull(r, CULL_NONE);
            draw_vb(r, &r->kicker_snow_vb, FOL, 1);
        }
        if (r->static_world_vb.count > 0) {
            use_pipe(r, &r->static_shadow);
            draw_vb(r, &r->static_world_vb, MESH, 1);
        }
        if (g->cam_mode != HM_CAM_FREE) {
            use_pipe(r, &r->skier_shadow);
            set_bones(r, r->cb_bones);
            draw_vb(r, activeRider, SKIN, 1);
        }
        if (g->cdlod.visible_count > 0) {
            hm_vec3 focus;
            if (g->cam_mode == HM_CAM_FREE) {
                hm_vec3 dir = hm_v3_norm(hm_v3_sub(g->cam_target, g->cam_pos));
                focus = hm_v3_add(g->cam_pos, hm_v3_scale(dir, 45.0f));
            } else {
                focus = hm_v3(g->skier.x + sinf(g->skier.heading) * 28.0f, g->skier.y, g->skier.z + cosf(g->skier.heading) * 28.0f);
            }
            float fx = floorf(focus.x), fz = floorf(focus.z);
            hm_cdlod_patch *dst = r->patch_stage;
            int scnt = 0;
            for (int i = 0; i < g->cdlod.visible_count; i++) {
                const hm_cdlod_patch *p = &g->cdlod.visible[i];
                if (p->lod_level > 3.5f) continue;
                if (p->x0 + p->size < fx - 105.0f || p->x0 > fx + 105.0f) continue;
                if (p->z0 + p->size < fz - 105.0f || p->z0 > fz + 105.0f) continue;
                dst[scnt++] = *p;
            }
            if (scnt > 0) {
                sbuf_upload(r, &r->terrain_shadow_inst, dst, scnt);
                set_bias(r, BIAS_TERRAIN_SHADOW);
                use_pipe(r, &r->terrain_shadow);
                set_cull(r, CULL_BACK);
                set_ccw(r, true);
                set_vb(r, r->patch_vb, 2 * sizeof(float));
                set_inst(r, 16, &r->terrain_shadow_inst, 0);
                set_tex(r, 0, r->snow.srv);
                set_tex(r, 1, r->near_t.srv);
                set_tex(r, 2, r->far_t.srv);
                set_tex(r, 3, r->piste.srv);
                ID3D11DeviceContext_IASetIndexBuffer(ctx, r->patch_ib, DXGI_FORMAT_R16_UINT, 0);
                ID3D11DeviceContext_DrawIndexedInstanced(ctx, (UINT)r->patch_index_count, (UINT)scnt, 0, 0, 0);
            }
        }
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    }

    /* ================= PASS 2: MSAA HDR offscreen scene pass ================= */
    ID3D11RenderTargetView *sceneRtv = (r->msaa_samples > 1) ? r->hdr_msaa.rtv : r->hdr_resolve.rtv;
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &sceneRtv, r->depth_dsv);
    {
        float clear[4] = { 0.10f, 0.16f, 0.28f, 1.0f };
        ID3D11DeviceContext_ClearRenderTargetView(ctx, sceneRtv, clear);
        ID3D11DeviceContext_ClearDepthStencilView(ctx, r->depth_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    }
    set_viewport(r, vw, vh);
    rs_reset(r);
    set_depth(r, r->depth_off);
    /* Everything the scene samples: heights, piste, ridge shadows and forest cover for the vertex stage; the sun's
     * shadow map and the baked crag/turf maps for the pixel stage (t8/t9 change per draw below) */
    set_tex(r, 0, r->snow.srv);
    set_tex(r, 1, r->near_t.srv);
    set_tex(r, 2, r->far_t.srv);
    set_tex(r, 3, r->piste.srv);
    set_tex(r, 4, r->ridge_near.srv);
    set_tex(r, 5, r->ridge_far.srv);
    set_tex(r, 6, r->cover.srv);
    set_tex(r, 7, r->shadow_srv);
    set_tex(r, 10, r->turf_map.srv);

    /* 1. Volumetric alpine sky dome + clouds / aurora night */
    use_pipe(r, &r->sky);
    set_depth(r, r->depth_off);
    draw(r, 3, 1);

    if (inDungeon) {
        /* Underground procedural dungeon / crypt / deeps / ice escape tunnel */
        use_pipe(r, &r->static_p);
        set_depth(r, r->depth_write);
        set_cull(r, CULL_NONE);
        draw_vb(r, &r->dungeon_vb, MESH, 1);

        /* Dungeon guards (orcs + frozen draugr) + barrow-king boss + hermit/captive NPCs */
        if (g->dungeon.mode == HM_CAVE_INSIDE) {
            hm_gpu_foe all[HM_DUNGEON_MAX_GUARDS * 2 + 1];
            hm_gpu_foe orcs[HM_DUNGEON_MAX_GUARDS], draugrs[HM_DUNGEON_MAX_GUARDS];
            int oc = 0, dc = 0;
            for (int gi = 0; gi < g->dungeon.guard_count && gi < HM_DUNGEON_MAX_GUARDS; gi++) {
                const hm_dguard *gd = &g->dungeon.guards[gi];
                if (!gd->alive) continue;
                hm_gpu_foe inst = { gd->x, gd->y, gd->z, 1.18f, gd->yaw, 1.0f, 1.0f, 1.0f,
                                    gd->hp / fmaxf(gd->max_hp, 1.0f), gd->hit_flash, 0.0f, (float)gd->foe_kind,
                                    g->time_sec * 4.5f + (float)gi, 0.0f, 0.0f, 0.0f };
                if (gd->foe_kind == HM_FOE_DRAUGR) draugrs[dc++] = inst;
                else orcs[oc++] = inst;
            }
            int n = 0;
            for (int i = 0; i < oc; i++) all[n++] = orcs[i];
            for (int i = 0; i < dc; i++) all[n++] = draugrs[i];
            if (g->dungeon.boss_alive) {
                hm_gpu_foe boss = { g->dungeon.boss_x, g->dungeon.boss_y, g->dungeon.boss_z, 1.85f, g->dungeon.boss_yaw,
                                    1.0f, 1.0f, 1.0f, g->dungeon.boss_hp / fmaxf(g->dungeon.boss_max_hp, 1.0f), g->dungeon.boss_hit_flash, 1.0f, 4.0f,
                                    g->time_sec * 3.8f, 0.0f, 0.0f, 0.0f };
                all[n++] = boss;
            }
            if (n > 0) sbuf_upload(r, &r->foe_inst, all, n);
            use_pipe(r, &r->foe);
            if (oc > 0) {
                set_inst(r, 20, &r->foe_inst, 0);
                draw_vb(r, &r->foe_vb[0], SKIN, oc);
            }
            if (dc > 0) {
                set_inst(r, 20, &r->foe_inst, oc);
                draw_vb(r, &r->foe_vb[5], SKIN, dc);
            }
            if (g->dungeon.boss_alive) {
                set_inst(r, 20, &r->foe_inst, oc + dc);
                draw_vb(r, &r->foe_vb[4], SKIN, 1);
            }
            /* Hooded & robed dungeon folk (`slopeFolk.ts`: seated hermit, kneeling captive & hovering tomb spirit) */
            hm_gpu_foe folk[3];
            folk[0] = (hm_gpu_foe){ g->dungeon.hermit_x, 0.0f, g->dungeon.hermit_z, 1.02f, 0.85f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 6.0f, 0.0f, 0.0f, 0.0f, 0.0f };
            folk[1] = (hm_gpu_foe){ g->dungeon.captive_x, 0.0f, g->dungeon.captive_z, 0.98f, 3.14f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.2f, 6.0f, 0.0f, 0.0f, 0.0f, 0.0f };
            /* Hovering glowing tomb spirit above the great one's sarcophagus (`slopeFolk.ts`) */
            folk[2] = (hm_gpu_foe){ 0.0f, 1.95f + sinf(g->time_sec * 2.4f) * 0.22f, 104.5f, 1.15f, 3.14f, 0.72f, 0.92f, 1.0f, 1.0f, 0.0f, 0.65f, 5.0f, g->time_sec * 1.5f, 0.0f, 0.0f, 0.0f };
            sbuf_upload(r, &r->npc_inst, folk, 3);
            set_inst(r, 20, &r->npc_inst, 0);
            draw_vb(r, &r->folk_vb[0], SKIN, 1);
            if (g->dungeon.captive_present && !g->dungeon.captive_freed) {
                set_inst(r, 20, &r->npc_inst, 1);
                draw_vb(r, &r->folk_vb[1], SKIN, 1);
            }
            if (g->dungeon.boss_alive) {
                set_inst(r, 20, &r->npc_inst, 2);
                draw_vb(r, &r->folk_vb[2], SKIN, 1);
            }
        }

        /* Red telegraph wind-up rings under dungeon guards & barrow-king (`windRings`) */
        if (g->spectacle.dyn_prop_count > 0) {
            use_pipe(r, &r->dyn_prop);
            set_cull(r, CULL_NONE);
            set_inst(r, 21, &r->dyn_prop_inst, 0);
            draw_vb(r, &r->dyn_prop_vb, MESH, g->spectacle.dyn_prop_count);
        }

        /* Skinned player inside dungeon / deeps / ice escape */
        use_pipe(r, &r->skier);
        set_bones(r, r->cb_bones);
        draw_vb(r, activeRider, SKIN, 1);
    } else {
        /* 2. Sub-metre GPU CDLOD terrain */
        use_pipe(r, &r->terrain);
        set_depth(r, r->depth_write);
        set_cull(r, CULL_BACK);
        set_ccw(r, true);
        set_wire(r, g->wireframe);
        set_vb(r, r->patch_vb, 2 * sizeof(float));
        set_inst(r, 16, &r->patch_inst, 0);
        set_tex(r, 8, r->crag_map.srv);
        set_tex(r, 9, r->crag_norm.srv);
        if (g->cdlod.visible_count > 0) {
            ID3D11DeviceContext_IASetIndexBuffer(ctx, r->patch_ib, DXGI_FORMAT_R16_UINT, 0);
            ID3D11DeviceContext_DrawIndexedInstanced(ctx, (UINT)r->patch_index_count, (UINT)g->cdlod.visible_count, 0, 0, 0);
        }
        set_wire(r, false);

        /* 3. 3-tier conifer forest: near `whole` bark + 3D bough sprigs, mid `simple` cards, far `painted`
         * billboards, and a soft contact-shadow disc under every visible tree */
        if (g->world.visible_tree_count > 0 || g->world.mid_tree_count > 0 || g->world.far_tree_count > 0) {
            /* 3a. Grounded soft contact-shadow discs (`slopeTrees.ts` L325-347) */
            use_pipe(r, &r->tree_disc);
            set_depth(r, r->depth_read_only);
            set_cull(r, CULL_NONE);
            if (g->world.visible_tree_count > 0) {
                set_inst(r, 17, &r->tree_inst, 0);
                draw_vb(r, &r->tree_disc_vb, FOL, g->world.visible_tree_count);
            }
            if (g->world.mid_tree_count > 0) {
                set_inst(r, 17, &r->tree_mid_inst, 0);
                draw_vb(r, &r->tree_disc_vb, FOL, g->world.mid_tree_count);
            }
            if (g->world.far_tree_count > 0) {
                set_inst(r, 17, &r->tree_far_inst, 0);
                draw_vb(r, &r->tree_disc_vb, FOL, g->world.far_tree_count);
            }
            set_depth(r, r->depth_write);

            /* 3b. Normal-mapped procedural bark trunks & limbs (`barkFir` for 0..3, `barkPine` for 4..7) */
            if (g->world.visible_tree_count > 0 || g->world.mid_tree_count > 0) {
                use_pipe(r, &r->tree);
                set_cull(r, CULL_NONE);
                for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
                    bool isPine = (sp >= HM_TREE_VARIANTS);
                    set_tex(r, 8, isPine ? r->bark_pine_map.srv : r->bark_fir_map.srv);
                    set_tex(r, 9, isPine ? r->bark_pine_norm.srv : r->bark_fir_norm.srv);
                    if (treeCnt[sp] > 0) {
                        set_inst(r, 17, &r->tree_inst, treeOff[sp]);
                        draw_vb(r, &r->tree_vb[sp], FOL, treeCnt[sp]);
                    }
                    if (midCnt[sp] > 0) {
                        set_inst(r, 17, &r->tree_mid_inst, midOff[sp]);
                        draw_vb(r, &r->tree_mid_vb[sp], FOL, midCnt[sp]);
                    }
                }

                /* 3c. 3D `boughSprig` (near) & creased needle/pine cards (mid), MSAA alpha-to-coverage */
                use_pipe(r, &r->tree_foliage);
                set_cull(r, CULL_NONE);
                set_tex(r, 8, r->conifer_atlas.srv);
                for (int sp = 0; sp < HM_TREE_PROTO_COUNT; sp++) {
                    if (treeCnt[sp] > 0) {
                        set_inst(r, 17, &r->tree_inst, treeOff[sp]);
                        draw_vb(r, &r->tree_fol_vb[sp], FOL, treeCnt[sp]);
                    }
                    if (midCnt[sp] > 0) {
                        set_inst(r, 17, &r->tree_mid_inst, midOff[sp]);
                        draw_vb(r, &r->tree_mid_fol_vb[sp], FOL, midCnt[sp]);
                    }
                }
            }

            /* 3d. Distant painted `farTrees` crossed conifer billboards (290 m .. 2400 m) */
            if (g->world.far_tree_count > 0 && r->tree_far_vb.count > 0) {
                use_pipe(r, &r->tree_far);
                set_cull(r, CULL_NONE);
                set_tex(r, 8, r->conifer_atlas.srv);
                set_inst(r, 17, &r->tree_far_inst, 0);
                draw_vb(r, &r->tree_far_vb, FOL, g->world.far_tree_count);
            }
        }

        /* 3b. Frost-shattered snow-capped alpine boulders */
        if (g->world.visible_boulder_count > 0) {
            use_pipe(r, &r->boulder);
            set_cull(r, CULL_BACK);
            set_inst(r, 18, &r->boulder_inst, 0);
            draw_vb(r, &r->boulder_vb, MESH, g->world.visible_boulder_count);
        }

        /* 4. Piste marker poles & fluttering slalom gates */
        if (g->world.pole_count > 0 && r->pole_inst.buf) {
            use_pipe(r, &r->pole);
            set_cull(r, CULL_NONE);
            set_inst(r, 19, &r->pole_inst, 0);
            draw_vb(r, &r->pole_vb, MESH, g->world.pole_count);
        }

        /* 5. Threewaters village (with walkable interiors), lake, finish arches, signposts & sculpted kickers */
        if (r->kicker_snow_vb.count > 0) {
            use_pipe(r, &r->kicker_snow);
            set_depth(r, r->depth_write);
            set_cull(r, CULL_NONE);
            draw_vb(r, &r->kicker_snow_vb, FOL, 1);

            if (r->kicker_dye_vb.count > 0) {
                use_pipe(r, &r->kicker_dye);
                set_depth(r, r->depth_read_only);
                set_bias(r, BIAS_DYE);
                draw_vb(r, &r->kicker_dye_vb, FOL, 1);
                set_bias(r, BIAS_NONE);
                set_depth(r, r->depth_write);
            }
            if (r->kicker_flag_vb.count > 0) {
                use_pipe(r, &r->kicker_flag);
                set_cull(r, CULL_BACK);
                draw_vb(r, &r->kicker_flag_vb, FOL, 1);
                set_cull(r, CULL_NONE);
            }
        }
        if (r->static_world_vb.count > 0) {
            use_pipe(r, &r->static_p);
            set_cull(r, CULL_NONE);
            draw_vb(r, &r->static_world_vb, MESH, 1);
        }
        if (r->lake_ice_vb.count > 0) {
            use_pipe(r, &r->lake_ice);
            set_depth(r, r->depth_read_only);
            set_cull(r, CULL_NONE);
            draw_vb(r, &r->lake_ice_vb, sizeof(hm_ice_vert), 1);
            set_depth(r, r->depth_write);
        }

        /* 5b. Living Threewaters NPCs (keepers, villagers & freed captives) */
        if (g->village.gpu_npc_count > 0) {
            sbuf_upload(r, &r->npc_inst, g->village.gpu_npcs, g->village.gpu_npc_count);
            use_pipe(r, &r->foe);
            set_cull(r, CULL_NONE);
            set_inst(r, 20, &r->npc_inst, 0);
            draw_vb(r, &r->npc_vb, SKIN, g->village.gpu_npc_count);
        }

        /* 5b-peer. Remote peer-to-peer riders (`hm_peers.c` / `slopePeers.ts`) */
        if (g->peers.gpu_peer_count > 0) {
            sbuf_upload(r, &r->peer_inst, g->peers.gpu_peers, g->peers.gpu_peer_count);
            use_pipe(r, &r->foe);
            set_cull(r, CULL_NONE);
            set_inst(r, 20, &r->peer_inst, 0);
            draw_vb(r, &r->npc_vb, SKIN, g->peers.gpu_peer_count);
        }

        /* 5c. Dynamic props (spectacle FX, arena boosters, ice spires, blasts, blood, weapon FX, birds, trail) */
        if (dynCount > 0) {
            use_pipe(r, &r->dyn_prop);
            set_cull(r, CULL_NONE);
            set_inst(r, 21, &r->dyn_prop_inst, 0);
            draw_vb(r, &r->dyn_prop_vb, MESH, dynCount);
        }

        /* 5d. Dedicated sculpted 3D yeti-launch spectacle model (biplane, UFO, minecart, snowman, catapult, boulder) */
        if (g->spectacle.hero_model.active) {
            hm_spec_model hm = g->spectacle.hero_model;
            int mk = hm.model_kind;
            if (mk >= 0 && mk < 6) {
                hm_dyn_prop inst = { hm.x, hm.y, hm.z, hm.scale, hm.scale, hm.scale, hm.yaw, hm.pitch, 1.0f, 1.0f, 1.0f, 0.0f };
                sbuf_upload(r, &r->spec_inst, &inst, 1);
                use_pipe(r, &r->dyn_prop);
                set_cull(r, CULL_NONE);
                set_inst(r, 21, &r->spec_inst, 0);
                draw_vb(r, &r->spec_vb[mk], MESH, 1);
            }
        }

        /* 5e. Playable 60 m crystalline ice ski-jump tower (`slopeIce.ts`), alpine parachute canopy (`slopeArm.ts`),
         * uphill red rocket sled (`slopeCart.ts`) & ride vehicles (UFO / giant snowman / biplane) */
        {
            hm_dyn_prop ret[4];
            memset(ret, 0, sizeof(ret));
            bool showIce   = g->ret.ice_visible && r->ice_jump_vb.count > 0;
            bool showChute = g->ret.chute_open && r->chute_vb.count > 0;
            bool showCart  = g->ret.cart_active && r->cart_vb.count > 0;
            bool showRide  = g->ret.ride_prop_active && g->ret.ride_prop_kind >= 0 && g->ret.ride_prop_kind < 6;
            if (showIce) {
                float ease = g->ret.ice_rise * g->ret.ice_rise * (3.0f - 2.0f * g->ret.ice_rise);
                ret[0] = (hm_dyn_prop){ g->ret.ice_x, g->ret.ice_y - 58.0f * (1.0f - ease), g->ret.ice_z,
                                        1.0f, 1.0f, 1.0f, g->ret.ice_yaw, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f };
            }
            if (showChute) {
                ret[1] = (hm_dyn_prop){ g->skier.x, g->skier.y, g->skier.z,
                                        1.0f, 1.0f, 1.0f, g->skier.heading, -0.14f, 1.0f, 1.0f, 1.0f, 0.0f };
            }
            if (showCart) {
                ret[2] = (hm_dyn_prop){ g->skier.x, g->skier.y - 0.42f, g->skier.z,
                                        1.0f, 1.0f, 1.0f, g->skier.heading, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f };
            }
            if (showRide) {
                ret[3] = (hm_dyn_prop){ g->ret.ride_prop_x, g->ret.ride_prop_y, g->ret.ride_prop_z,
                                        g->ret.ride_prop_scale, g->ret.ride_prop_scale, g->ret.ride_prop_scale,
                                        g->ret.ride_prop_yaw, g->ret.ride_prop_pitch, 1.0f, 1.0f, 1.0f, 0.0f };
            }
            if (showIce || showChute || showCart || showRide) {
                sbuf_upload(r, &r->return_inst, ret, 4);
                use_pipe(r, &r->dyn_prop);
                set_cull(r, CULL_NONE);
                if (showIce)   { set_inst(r, 21, &r->return_inst, 0); draw_vb(r, &r->ice_jump_vb, MESH, 1); }
                if (showChute) { set_inst(r, 21, &r->return_inst, 1); draw_vb(r, &r->chute_vb, MESH, 1); }
                if (showCart)  { set_inst(r, 21, &r->return_inst, 2); draw_vb(r, &r->cart_vb, MESH, 1); }
                if (showRide)  { set_inst(r, 21, &r->return_inst, 3); draw_vb(r, &r->spec_vb[g->ret.ride_prop_kind], MESH, 1); }
            }
        }

        /* 6. 32-bone GPU-skinned hero / articulated horse / multi-body ragdoll + held 3D weapon */
        if (g->cam_mode != HM_CAM_FREE) {
            use_pipe(r, &r->skier);
            set_cull(r, CULL_NONE);
            set_bones(r, r->cb_bones);
            draw_vb(r, activeRider, SKIN, 1);

            /* Ski poles only when skiing unarmed (`slopeGun.ts`: poles hide whenever a weapon is drawn) */
            if (!g->combat.enabled && !g->skier.on_foot && g->rider_kind == HM_RIDER_SKIER && r->poles_vb.count > 0) {
                draw_vb(r, &r->poles_vb, SKIN, 1);
            }
            /* Held 3D weapon skinned to HM_BONE_FARM_R when the orc hunt is on */
            if (g->combat.enabled && !g->skier.on_foot && g->rider_kind != HM_RIDER_HORSE) {
                int wi = (int)g->combat.weapon;
                if (wi < 0 || wi >= HM_WEAP_COUNT) wi = 0;
                bool mnt = (g->rider_kind == HM_RIDER_MOUNTED);
                draw_vb(r, mnt ? &r->mounted_weapon_vb[wi] : &r->weapon_vb[wi], SKIN, 1);
            }
        }

        /* 6b. 6 distinct animated foe archetypes (orc, goblin sled, wolf, yeti, frost king, frozen draugr) */
        if (g->combat.enabled && g->combat.gpu_foe_count > 0) {
            hm_gpu_foe sorted[HM_MAX_FOES];
            int offsets[6] = { 0 }, counts[6] = { 0 };
            int cursor = 0;
            for (int fk = 0; fk < 6; fk++) {
                offsets[fk] = cursor;
                for (int i = 0; i < g->combat.gpu_foe_count; i++) {
                    int k = (int)(g->combat.gpu_foes[i].kind_f + 0.5f);
                    if (k < 0) k = 0;
                    if (k > 5) k = 5;
                    if (k == fk && cursor < HM_MAX_FOES) {
                        sorted[cursor++] = g->combat.gpu_foes[i];
                        counts[fk]++;
                    }
                }
            }
            sbuf_upload(r, &r->foe_inst, sorted, cursor);
            use_pipe(r, &r->foe);
            set_cull(r, CULL_NONE);
            for (int fk = 0; fk < 6; fk++) {
                if (counts[fk] <= 0) continue;
                set_inst(r, 20, &r->foe_inst, offsets[fk]);
                draw_vb(r, &r->foe_vb[fk], SKIN, counts[fk]);
            }
        }

        /* 6c. Translucent best-run ghost rider */
        if (g->score.ghost_active) {
            hm_gpu_skier_uniforms gu = su;
            hm_vec3 gn = hm_slice_normal(&g->slice, g->score.ghost_x, g->score.ghost_z);
            gu.pos_heading     = (hm_vec4){ g->score.ghost_x, g->score.ghost_y, g->score.ghost_z, g->score.ghost_heading };
            gu.pose_params     = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
            gu.tint_alpha      = (hm_vec4){ 0.35f, 0.90f, 1.0f, 0.42f };
            gu.ground_n_absorb = (hm_vec4){ gn.x, gn.y, gn.z, 0.0f };
            gu.extra_pose      = (hm_vec4){ 0.0f, 0.0f, 0.0f, 0.0f };
            cb_update(r, r->cb_skier, &gu, sizeof(gu));
            use_pipe(r, &r->ghost);
            set_depth(r, r->depth_read_only);
            set_bones(r, r->cb_identity_bones);
            draw_vb(r, activeRider, SKIN, 1);
            set_bones(r, r->cb_bones);
        }

        /* 7. Carved twin ski tracks in snow */
        if (g->world.track_vert_count > 0) {
            use_pipe(r, &r->track);
            set_depth(r, r->depth_read_only);
            set_cull(r, CULL_NONE);
            set_vb(r, r->track_vb, sizeof(hm_track_vert));
            draw(r, g->world.track_vert_count, 1);
        }

        /* 7b. Glowing weapons projectiles, flames, rockets & loot beams */
        if (g->combat.enabled && g->combat.gpu_orb_count > 0) {
            use_pipe(r, &r->orb);
            set_depth(r, r->depth_read_only);
            set_cull(r, CULL_NONE);
            set_inst(r, 22, &r->orb_inst, 0);
            ID3D11DeviceContext_DrawInstanced(ctx, 6, (UINT)g->combat.gpu_orb_count, 0, 0);
        }

        /* 8. Falling snow (when snowing/whiteout), powder spray & village chimney smoke particles */
        if (g->world.gpu_particle_count > 0) {
            use_pipe(r, &r->particle);
            set_depth(r, r->depth_read_only);
            set_cull(r, CULL_NONE);
            set_inst(r, 23, &r->particle_inst, 0);
            ID3D11DeviceContext_DrawInstanced(ctx, 6, (UINT)g->world.gpu_particle_count, 0, 0);
        }
    }
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    if (r->msaa_samples > 1) {
        ID3D11DeviceContext_ResolveSubresource(ctx, (ID3D11Resource *)r->hdr_resolve.tex, 0,
                                               (ID3D11Resource *)r->hdr_msaa.tex, 0, DXGI_FORMAT_R16G16B16A16_FLOAT);
    }
    unbind_all_srvs(r);
    rs_reset(r);
    set_depth(r, r->depth_off);

    /* ================= PASS 2b: optional temporal anti-aliasing (TAA) resolve ================= */
    ID3D11ShaderResourceView *resolvedScene = r->hdr_resolve.srv;
    int bw = r->bloom_w, bh = r->bloom_h;
    hm_gpu_post_uniforms pu;
    memset(&pu, 0, sizeof(pu));
    /* As the browser's `EXPOSURE` (`game/slope.ts`): 1.04 for its own tones, 1.15 for AgX. */
    float tmExposure = (g->tonemap_mode == HM_TONE_PHOTO) ? 1.04f : (g->tonemap_mode == HM_TONE_AGX) ? 1.15f : 1.02f;
    pu.params0   = (hm_vec4){ g->bloom_on ? 0.24f : 0.0f /* the near and wide glare together, 0.1 + 0.14 */, g->combat.hurt_flash, g->night_amt, g->whiteout_amt };
    pu.texel_dir = (hm_vec4){ 1.0f / fmaxf(vw, 1.0f), 1.0f / fmaxf(vh, 1.0f), 1.05f /* glare from (`glareOf`) */, tmExposure };
    pu.params1        = (hm_vec4){ (float)g->tonemap_mode, (g->aa_mode == HM_AA_FXAA) ? 1.0f : 0.0f,
                                   r->taa_history_valid ? 0.84f : 0.0f, g->blur_level };
    pu.blur_params    = (hm_vec4){ (g->cam_mode == HM_CAM_CINEMA) ? g->focus_dist : -g->focus_dist /* the backdrop sharp but in staged shots */, g->blur_shutter, g->proj_near, g->proj_far };
    pu.inv_view_proj  = g->inv_unjittered_vp;
    pu.prev_view_proj = g->prev_unjittered_vp;

    /* ================= PASS 2c: Resolve depth for distance DoF & camera motion blur ================= */
    ID3D11ShaderResourceView *resolvedDepth = r->depth_srv;
    if ((g->blur_level > 0.001f || g->aa_mode == HM_AA_TAA) && r->msaa_samples > 1 && r->depth_resolve.rtv && r->depth_srv) {
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->depth_resolve.rtv, NULL);
        set_viewport(r, vw, vh);
        use_pipe(r, &r->depth_resolve_ms);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &r->depth_srv);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);
        resolvedDepth = r->depth_resolve.srv;
    }

    if (g->aa_mode == HM_AA_TAA) {
        cb_update(r, r->cb_post, &pu, sizeof(pu));
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->taa_output.rtv, NULL);
        set_viewport(r, vw, vh);
        use_pipe(r, &r->taa_resolve);
        ID3D11ShaderResourceView *in[3] = { r->hdr_resolve.srv, r->taa_history.srv, resolvedDepth };
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 3, in);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);
        /* Ping-pong TAA history/output to eliminate a full-resolution HDR CopyResource every frame. */
        gtex tmp_taa = r->taa_history;
        r->taa_history = r->taa_output;
        r->taa_output = tmp_taa;
        r->taa_history_valid = true;
        resolvedScene = r->taa_history.srv;
    } else {
        r->taa_history_valid = false;
    }

    /* ================= PASS 3: half-res selective HDR bloom ================= */
    pu.texel_dir.x = 1.0f / (float)bw;
    pu.texel_dir.y = 0.0f;
    if (g->bloom_on) {
        /* Extract brights */
        cb_update(r, r->cb_post, &pu, sizeof(pu));
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->bloom_a.rtv, NULL);
        set_viewport(r, (float)bw, (float)bh);
        use_pipe(r, &r->bloom_extract);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &resolvedScene);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);

        /* Horizontal Gaussian blur */
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->bloom_b.rtv, NULL);
        use_pipe(r, &r->bloom_blur);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &r->bloom_a.srv);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);

        /* Vertical Gaussian blur */
        pu.texel_dir.x = 0.0f;
        pu.texel_dir.y = 1.0f / (float)bh;
        cb_update(r, r->cb_post, &pu, sizeof(pu));
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->bloom_a.rtv, NULL);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &r->bloom_b.srv);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);
    }

    /* ================= PASS 3b: half-res premultiplied foreground-excluded distance DoF blur ================= */
    if (g->blur_level > 0.001f && resolvedDepth && r->dof_a.rtv) {
        pu.texel_dir.x = 1.0f / (float)bw;
        pu.texel_dir.y = 0.0f;
        cb_update(r, r->cb_post, &pu, sizeof(pu));
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->dof_a.rtv, NULL);
        set_viewport(r, (float)bw, (float)bh);
        use_pipe(r, &r->dof_extract);
        ID3D11ShaderResourceView *din[3] = { resolvedScene, NULL, resolvedDepth };
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 3, din);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);

        /* Horizontal Gaussian blur (preserves premultiplied RGBA) */
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->dof_b.rtv, NULL);
        use_pipe(r, &r->bloom_blur);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &r->dof_a.srv);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);

        /* Vertical Gaussian blur */
        pu.texel_dir.x = 0.0f;
        pu.texel_dir.y = 1.0f / (float)bh;
        cb_update(r, r->cb_post, &pu, sizeof(pu));
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &r->dof_a.rtv, NULL);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &r->dof_b.srv);
        draw(r, 3, 1);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        unbind_all_srvs(r);
    }

    /* ================= PASS 4: Distance DoF + Motion Blur + ACES/AgX/Neutral + FXAA 3.11 composite ================= */
    pu.texel_dir.x = 1.0f / fmaxf(vw, 1.0f);
    pu.texel_dir.y = 1.0f / fmaxf(vh, 1.0f);
    cb_update(r, r->cb_post, &pu, sizeof(pu));
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &final_rtv, NULL);
    set_viewport(r, vw, vh);
    use_pipe(r, &r->composite);
    set_depth(r, r->depth_off);
    ID3D11ShaderResourceView *cin[4] = { resolvedScene, r->bloom_a.srv, resolvedDepth, r->dof_a.srv };
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 4, cin);
    draw(r, 3, 1);
    unbind_all_srvs(r);
}
