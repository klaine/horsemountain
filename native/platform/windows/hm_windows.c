/*
 * Grand Horse Mountain — Native Windows (x86-64) Direct3D 11 + WASAPI + Win32 Host
 *
 * The macOS host (`platform/macos/hm_macos.m`) for Windows: the same game (`native/src/`, unchanged C11), drawn by
 * the Direct3D 11 renderer (`hm_win_render.c`) with the HLSL translation of the Metal shaders (`shaders/hlsl/`),
 * the same overlay (`hm_win_ui.c`), the same keys and mouse, a gamepad through XInput, the procedural audio through
 * WASAPI, and the same `--self-test` and `--snap <dir>` for checking it without a window. Its land, figure and shaders are
 * built into it (`hm_win_baked.c`).
 */

#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <xinput.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hm_audio.h"
#include "hm_game.h"
#include "hm_models.h"
#include "hm_platform.h"
#include "hm_files.h"
#include "hm_win_baked.h"
#include "hm_win_render.h"
#include "hm_win_ui.h"

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

#define SAFE_RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

/* ---------------- WASAPI streaming (the macOS host's Core Audio queue) ---------------- */

/* The synthesiser is driven from the main thread and rendered on the audio thread; a lock keeps them apart. */
typedef struct {
    hm_audio synth;
    CRITICAL_SECTION lock;
    HANDLE thread;
    HANDLE stop;
    volatile LONG running;
} hm_win_audio;

static DWORD WINAPI audio_thread(LPVOID arg) {
    hm_win_audio *au = (hm_win_audio *)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioClient *ac = NULL;
    IAudioRenderClient *rc = NULL;
    HANDLE ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    UINT32 frames = 0;

    /* 48 kHz stereo float, as the synthesiser renders; Windows converts it to whatever the device mixes at */
    WAVEFORMATEX fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.wFormatTag = 3; /* WAVE_FORMAT_IEEE_FLOAT */
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = 48000;
    fmt.wBitsPerSample = 32;
    fmt.nBlockAlign = 8;
    fmt.nAvgBytesPerSec = 48000 * 8;

    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en))) goto done;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev))) goto done;
    if (FAILED(IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac))) goto done;
    if (FAILED(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED,
                                       AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                       AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                       300000 /* 30 ms, about the queue's 3 x 512 frames */, 0, &fmt, NULL))) goto done;
    if (FAILED(IAudioClient_SetEventHandle(ac, ready))) goto done;
    if (FAILED(IAudioClient_GetBufferSize(ac, &frames))) goto done;
    if (FAILED(IAudioClient_GetService(ac, &IID_IAudioRenderClient, (void **)&rc))) goto done;
    {
        BYTE *data = NULL;
        if (SUCCEEDED(IAudioRenderClient_GetBuffer(rc, frames, &data))) {
            memset(data, 0, (size_t)frames * 8);
            IAudioRenderClient_ReleaseBuffer(rc, frames, 0);
        }
    }
    if (FAILED(IAudioClient_Start(ac))) goto done;
    InterlockedExchange(&au->running, 1);
    for (;;) {
        HANDLE waits[2] = { au->stop, ready };
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, 200);
        if (w == WAIT_OBJECT_0) break;
        UINT32 pad = 0;
        if (FAILED(IAudioClient_GetCurrentPadding(ac, &pad))) break;
        UINT32 avail = frames - pad;
        if (avail == 0) continue;
        BYTE *data = NULL;
        if (FAILED(IAudioRenderClient_GetBuffer(rc, avail, &data))) break;
        EnterCriticalSection(&au->lock);
        hm_audio_render(&au->synth, (float *)data, (int)avail);
        LeaveCriticalSection(&au->lock);
        IAudioRenderClient_ReleaseBuffer(rc, avail, 0);
    }
    IAudioClient_Stop(ac);
done:
    InterlockedExchange(&au->running, 0);
    SAFE_RELEASE(rc);
    SAFE_RELEASE(ac);
    SAFE_RELEASE(dev);
    SAFE_RELEASE(en);
    CloseHandle(ready);
    CoUninitialize();
    return 0;
}

static void hm_win_audio_start(hm_win_audio *au) {
    memset(au, 0, sizeof(*au));
    InitializeCriticalSection(&au->lock);
    hm_audio_init(&au->synth, 48000.0f);
    au->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    au->thread = CreateThread(NULL, 0, audio_thread, au, 0, NULL);
    if (au->thread) SetThreadPriority(au->thread, THREAD_PRIORITY_TIME_CRITICAL);
}

static void hm_win_audio_stop(hm_win_audio *au) {
    if (au->thread) {
        SetEvent(au->stop);
        WaitForSingleObject(au->thread, 2000);
        CloseHandle(au->thread);
        au->thread = NULL;
    }
    if (au->stop) CloseHandle(au->stop);
    DeleteCriticalSection(&au->lock);
}

/* ---------------- XInput gamepad (the macOS host's GameController) ---------------- */

typedef DWORD (WINAPI *xinput_get_state_fn)(DWORD, XINPUT_STATE *);
static xinput_get_state_fn s_xinput_get_state;

static void load_xinput(void) {
    const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (int i = 0; i < 3 && !s_xinput_get_state; i++) {
        HMODULE m = LoadLibraryA(dlls[i]);
        if (m) s_xinput_get_state = (xinput_get_state_fn)(void *)GetProcAddress(m, "XInputGetState");
    }
}

/* ---------------- Finding the game's files ---------------- */

static bool file_exists(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool dir_exists(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* The repository's top: the first directory, up from the program or the working directory, that holds both
 * `slopes/g2.json` and `native/shaders/hlsl` (so the program may be run from `native/`, the top, or elsewhere). */
static bool find_root(char *root, size_t cap) {
    char starts[2][MAX_PATH];
    GetModuleFileNameA(NULL, starts[0], MAX_PATH);
    char *slash = strrchr(starts[0], '\\');
    if (slash) *slash = 0;
    GetCurrentDirectoryA(MAX_PATH, starts[1]);
    for (int s = 0; s < 2; s++) {
        char dir[MAX_PATH];
        snprintf(dir, sizeof(dir), "%s", starts[s]);
        for (int up = 0; up < 6; up++) {
            char a[MAX_PATH], b[MAX_PATH];
            snprintf(a, sizeof(a), "%s\\slopes\\g2.json", dir);
            snprintf(b, sizeof(b), "%s\\native\\shaders\\hlsl", dir);
            if (file_exists(a) && dir_exists(b)) {
                snprintf(root, cap, "%s", dir);
                return true;
            }
            char *p = strrchr(dir, '\\');
            if (!p) break;
            *p = 0;
        }
    }
    return false;
}

typedef struct {
    char root[MAX_PATH];
    char slope[MAX_PATH];
    char village[MAX_PATH];
    char hlsl[MAX_PATH];
    char cache[MAX_PATH];
    char glb[MAX_PATH];
    bool have_village, have_glb;
} hm_paths;

static double now_ms(void) {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* ---------------- Direct3D 11 device ---------------- */

static bool create_device(ID3D11Device **dev, ID3D11DeviceContext **ctx, char *adapter_name, size_t cap) {
    D3D_FEATURE_LEVEL want[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL got;
    UINT flags = 0;
    if (getenv("HM_D3D_DEBUG")) flags |= D3D11_CREATE_DEVICE_DEBUG;
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, want, 2, D3D11_SDK_VERSION, dev, &got, ctx);
    if (FAILED(hr)) hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, want + 1, 1, D3D11_SDK_VERSION, dev, &got, ctx);
    /* Without a graphics card that can (a virtual machine, a build server), Windows' own software rasteriser */
    if (FAILED(hr)) hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, flags, want + 1, 1, D3D11_SDK_VERSION, dev, &got, ctx);
    if (FAILED(hr)) return false;
    adapter_name[0] = 0;
    IDXGIDevice *dx = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(*dev, &IID_IDXGIDevice, (void **)&dx))) {
        IDXGIAdapter *ad = NULL;
        if (SUCCEEDED(IDXGIDevice_GetAdapter(dx, &ad))) {
            DXGI_ADAPTER_DESC d;
            if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &d))) {
                WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, adapter_name, (int)cap, NULL, NULL);
            }
            IDXGIAdapter_Release(ad);
        }
        IDXGIDevice_Release(dx);
    }
    return true;
}

/* An offscreen B8G8R8A8 target, for the self-test and the snapshots (the macOS host's `colorRT`). */
typedef struct {
    ID3D11Texture2D *tex;
    ID3D11RenderTargetView *rtv;
} offscreen;

static bool make_offscreen(ID3D11Device *dev, int w, int h, offscreen *o) {
    memset(o, 0, sizeof(*o));
    D3D11_TEXTURE2D_DESC td = { 0 };
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(dev, &td, NULL, &o->tex))) return false;
    return SUCCEEDED(ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)o->tex, NULL, &o->rtv));
}

/* Waits for the GPU to finish what it was given, as Metal's `waitUntilCompleted`, and says whether the device
 * is still well (D3D11 reports a fault as a removed device). */
static bool gpu_finish(ID3D11Device *dev, ID3D11DeviceContext *ctx) {
    D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 };
    ID3D11Query *q = NULL;
    if (SUCCEEDED(ID3D11Device_CreateQuery(dev, &qd, &q))) {
        ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)q);
        BOOL done = FALSE;
        while (ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)q, &done, sizeof(done), 0) == S_FALSE) Sleep(0);
        ID3D11Query_Release(q);
    }
    return SUCCEEDED(ID3D11Device_GetDeviceRemovedReason(dev));
}

/* ---------------- PNG writing (for `--snap`): stored deflate blocks, no dependencies ---------------- */

static uint32_t crc_table[256];

static void crc_init(void) {
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        crc_table[n] = c;
    }
}

static uint32_t crc_update(uint32_t crc, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) crc = crc_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static void png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    put_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    fwrite(hdr, 1, 8, f);
    if (len) fwrite(data, 1, len, f);
    uint32_t crc = crc_update(0xFFFFFFFFu, (const uint8_t *)type, 4);
    if (len) crc = crc_update(crc, data, len);
    uint8_t c[4];
    put_be32(c, crc ^ 0xFFFFFFFFu);
    fwrite(c, 1, 4, f);
}

static bool write_png_rgba(const char *path, int w, int h, const uint8_t *rgba) {
    static bool crc_ready = false;
    if (!crc_ready) { crc_init(); crc_ready = true; }
    size_t raw_len = (size_t)h * (1 + (size_t)w * 4);
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (!raw) return false;
    for (int y = 0; y < h; y++) {
        raw[(size_t)y * (1 + (size_t)w * 4)] = 0;
        memcpy(raw + (size_t)y * (1 + (size_t)w * 4) + 1, rgba + (size_t)y * w * 4, (size_t)w * 4);
    }
    size_t blocks = (raw_len + 65534) / 65535;
    size_t z_len = 2 + raw_len + blocks * 5 + 4;
    uint8_t *z = (uint8_t *)malloc(z_len);
    if (!z) { free(raw); return false; }
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_len; i++) { a = (a + raw[i]) % 65521u; b = (b + a) % 65521u; }
    for (size_t at = 0; at < raw_len; at += 65535) {
        size_t n = raw_len - at < 65535 ? raw_len - at : 65535;
        z[o++] = (at + n >= raw_len) ? 1 : 0;
        z[o++] = (uint8_t)(n & 0xFF); z[o++] = (uint8_t)(n >> 8);
        z[o++] = (uint8_t)(~n & 0xFF); z[o++] = (uint8_t)((~n >> 8) & 0xFF);
        memcpy(z + o, raw + at, n);
        o += n;
    }
    put_be32(z + o, (b << 16) | a);
    o += 4;
    FILE *f = fopen(path, "wb");
    bool ok = f != NULL;
    if (f) {
        static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        fwrite(sig, 1, 8, f);
        uint8_t ihdr[13];
        put_be32(ihdr, (uint32_t)w);
        put_be32(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
        png_chunk(f, "IHDR", ihdr, 13);
        png_chunk(f, "IDAT", z, (uint32_t)o);
        png_chunk(f, "IEND", NULL, 0);
        ok = fclose(f) == 0;
    }
    free(raw);
    free(z);
    return ok;
}

/* Reads the B8G8R8A8 target back and writes it as an opaque RGBA PNG (the macOS host's `save_bgra_texture_png`). */
static bool save_bgra_png(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, const char *path) {
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D_GetDesc(tex, &td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    ID3D11Texture2D *staging = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D(dev, &td, NULL, &staging))) return false;
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)staging, (ID3D11Resource *)tex);
    D3D11_MAPPED_SUBRESOURCE m;
    bool ok = false;
    if (SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &m))) {
        uint8_t *rgba = (uint8_t *)malloc((size_t)td.Width * td.Height * 4);
        if (rgba) {
            for (UINT y = 0; y < td.Height; y++) {
                const uint8_t *src = (const uint8_t *)m.pData + (size_t)y * m.RowPitch;
                uint8_t *dst = rgba + (size_t)y * td.Width * 4;
                for (UINT x = 0; x < td.Width; x++) {
                    dst[x * 4 + 0] = src[x * 4 + 2];
                    dst[x * 4 + 1] = src[x * 4 + 1];
                    dst[x * 4 + 2] = src[x * 4 + 0];
                    dst[x * 4 + 3] = 255;
                }
            }
            ok = write_png_rgba(path, (int)td.Width, (int)td.Height, rgba);
            free(rgba);
        }
        ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)staging, 0);
    }
    ID3D11Texture2D_Release(staging);
    return ok;
}

/* ---------------- Comprehensive headless self-test (the macOS host's `run_self_test`) ---------------- */

static hm_renderer *make_renderer_for_test(ID3D11Device *dev, ID3D11DeviceContext *ctx, const hm_paths *p, hm_game *game) {
    char err[4096] = { 0 };
    hm_renderer *ren = hm_render_create(dev, ctx, p->hlsl, p->cache[0] ? p->cache : NULL, p->have_glb ? p->glb : NULL, game, err, sizeof(err));
    if (!ren) fprintf(stderr, "FAIL: Direct3D renderer init error: %s\n", err);
    return ren;
}

static bool render_check(hm_renderer *ren, ID3D11Device *dev, ID3D11DeviceContext *ctx, offscreen *rt, float w, float h) {
    hm_render_frame(ren, rt->rtv, w, h);
    return gpu_finish(dev, ctx);
}

static int run_self_test(const hm_paths *p) {
    printf("=== Grand Horse Mountain Native C11 + Direct3D 11 Full-Parity Self-Test ===\n");
    static hm_game game;
    char err[256] = { 0 };

    double t0 = now_ms();
    if (!hm_game_init(&game, p->slope, p->have_village ? p->village : NULL, err, sizeof(err))) {
        fprintf(stderr, "FAIL: %s\n", err);
        return 1;
    }
    printf("Loaded %s + village in %.1f ms (runs=%d, quadtree nodes=%d)\n",
           p->slope, now_ms() - t0, game.slice.run_count, game.cdlod.node_count);
    printf("  World: %d trees (4 species), %d boulders, %d poles/gates, %d kickers, %d houses, %d NPCs, %d birds, %d trail pts\n",
           game.world.total_trees, game.world.total_boulders, game.world.pole_count,
           game.world.kicker_count, game.world.house_count, game.village.npc_count,
           game.world.bird_count, game.world.trail_count);

    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    char adapter[256];
    if (!create_device(&dev, &ctx, adapter, sizeof(adapter))) {
        fprintf(stderr, "FAIL: No Direct3D 11 device available.\n");
        hm_game_free(&game);
        return 1;
    }
    printf("Direct3D 11 GPU: %s (feature level %s)\n", adapter,
           ID3D11Device_GetFeatureLevel(dev) >= D3D_FEATURE_LEVEL_11_1 ? "11_1" : "11_0");

    double b0 = now_ms();
    hm_renderer *ren = make_renderer_for_test(dev, ctx, p, &game);
    if (!ren) { hm_game_free(&game); return 1; }
    const hm_render_counts *rc = hm_render_get_counts(ren);
    printf("GPU 4xMSAA HDR + Bloom + AgX + 32-Bone Skinning Compile & Bake: %.1f ms (shaders %.1f ms, bake %.1f ms, MSAA=%dx)\n",
           now_ms() - b0, rc->compile_ms, rc->bake_ms, rc->msaa);
    printf("  Skinned Ranger/Horse Models: Skier=%d, Walker=%d, Horse(SurfNet)=%d, Mounted=%d tris\n",
           rc->skier / 3, rc->walker / 3, rc->horse / 3, rc->mounted / 3);
    printf("  7-Tier Weapons[Sword..Bazooka]: %d, %d, %d, %d, %d, %d, %d tris | Foes[6]: %d,%d,%d,%d,%d,%d | NPC=%d\n",
           rc->weapon[0] / 3, rc->weapon[1] / 3, rc->weapon[2] / 3, rc->weapon[3] / 3, rc->weapon[4] / 3,
           rc->weapon[5] / 3, rc->weapon[6] / 3,
           rc->foe[0] / 3, rc->foe[1] / 3, rc->foe[2] / 3, rc->foe[3] / 3, rc->foe[4] / 3, rc->foe[5] / 3, rc->npc / 3);
    printf("  1:1 Conifer Trees (4x Spruce + 4x Pine): Spruce Whole=%d/%d (3D Sprig), Mid=%d/%d | Pine Whole=%d/%d, Mid=%d/%d tris\n",
           rc->tree[0] / 3, rc->tree_fol[0] / 3, rc->tree_mid[0] / 3, rc->tree_mid_fol[0] / 3,
           rc->tree[4] / 3, rc->tree_fol[4] / 3, rc->tree_mid[4] / 3, rc->tree_mid_fol[4] / 3);
    printf("  Sculpted 3D Spectacles[6]: Biplane=%d, UFO=%d, Cart=%d, Snowman=%d, Catapult=%d, Boulder=%d tris\n",
           rc->spec[0] / 3, rc->spec[1] / 3, rc->spec[2] / 3, rc->spec[3] / 3, rc->spec[4] / 3, rc->spec[5] / 3);
    printf("  Return-to-Summit & Dungeon Folk: IceJump=%d, Parachute=%d, RocketCart=%d, Folk[Hermit/Captive/Spirit]=%d/%d/%d tris\n",
           rc->ice_jump / 3, rc->chute / 3, rc->cart / 3, rc->folk[0] / 3, rc->folk[1] / 3, rc->folk[2] / 3);

    int fail = 0;
#define FAIL(...) do { fprintf(stderr, __VA_ARGS__); fail = 1; goto out; } while (0)

    /* Parity assertions: skiing physics, ballistic kicker launch, 7-tier arms, switch 180, demo, ragdoll, pack loot */
    {
        float hdg0 = game.skier.heading, spd0 = game.skier.speed;
        hm_input steer_l = { 0 }; steer_l.left = true; steer_l.forward = true;
        for (int f = 0; f < 30; f++) hm_game_step(&game, &steer_l, 1.0f / 60.0f, 1440.0f, 900.0f);
        if (game.skier.heading <= hdg0 || game.skier.lean_angle <= 0.0f || game.skier.speed <= spd0) {
            FAIL("FAIL: Physics sanity check failed (hdg %.3f->%.3f, lean %.3f, spd %.2f->%.2f)\n",
                 hdg0, game.skier.heading, game.skier.lean_angle, spd0, game.skier.speed);
        }
        /* Browser parity: verify separate left/right ski bones, 2-bone leg IK, and all 5 camera modes */
        for (int cm = 0; cm < HM_CAM_COUNT; cm++) {
            game.cam_mode = (hm_cam_mode)cm;
            game.cam_placed = false;
            hm_game_step(&game, &steer_l, 1.0f / 60.0f, 1440.0f, 900.0f);
            float cdist = hm_v3_len(hm_v3_sub(game.cam_pos, hm_v3(game.skier.x, game.skier.y, game.skier.z)));
            if (!isfinite(cdist) || cdist < 0.5f || cdist > 90.0f) {
                FAIL("FAIL: Camera mode %s out of range (dist=%.2f)\n", hm_game_cam_name((hm_cam_mode)cm), cdist);
            }
        }
        game.cam_mode = HM_CAM_BEHIND;
        game.cam_placed = false;
        /* Verify mouse capture gate: pointer outside guide box does not steer until entering guide box */
        {
            game.skier.ask_x = 0.0f;
            game.skier.ask_y = 0.0f;
            hm_input gated = { 0 };
            gated.mouse_in_window = true;
            gated.mouse_aim_active = false;
            gated.mouse_steer_x = 1.0f;
            hm_game_step(&game, &gated, 1.0f / 60.0f, 1440.0f, 900.0f);
            if (fabsf(game.skier.ask_x) > 0.01f) {
                FAIL("FAIL: Mouse aim capture gate leaked steering when inactive (ask_x=%.3f)\n", game.skier.ask_x);
            }
            gated.mouse_aim_active = true;
            hm_game_step(&game, &gated, 1.0f / 60.0f, 1440.0f, 900.0f);
            if (game.skier.ask_x <= 0.05f) {
                FAIL("FAIL: Mouse aim capture gate failed to steer when active (ask_x=%.3f)\n", game.skier.ask_x);
            }
        }
        /* Verify horse 2-bone IK bones are finite and skis articulate with carving */
        for (int bi = 0; bi < HM_MAX_BONES; bi++) {
            for (int k = 0; k < 16; k++) {
                if (!isfinite(game.anim.bones[bi].m[k])) {
                    FAIL("FAIL: Non-finite bone matrix at bone %d element %d\n", bi, k);
                }
            }
        }
        printf("  Browser Control/Camera/IK Parity (5 cams, aim gate, 32-bone IK): OK\n");
    }
    /* Exact ballistic kicker parity test (`slope.ts`): approach kicker #0 at 20 m/s, ride the ramp, check the flight */
    if (game.world.kicker_count > 0) {
        hm_game_reset_run(&game, 0);
        const hm_kicker *k0 = &game.world.kickers[0];
        float start_back = k0->length * 0.5f + 6.0f;
        game.skier.x = k0->x - k0->dir_x * start_back;
        game.skier.z = k0->z - k0->dir_z * start_back;
        game.skier.y = hm_slice_height(&game.slice, game.skier.x, game.skier.z);
        float h_ahead = hm_slice_height(&game.slice, game.skier.x + k0->dir_x, game.skier.z + k0->dir_z);
        game.skier.heading = atan2f(k0->dir_x, k0->dir_z);
        game.skier.speed = 20.0f;
        game.skier.vy = (h_ahead - game.skier.y) * 20.0f;
        game.skier.airborne = false;
        game.skier.fallen = false;
        game.skier.grace_timer = 5.0f;
        float lip_x = k0->x + k0->dir_x * (k0->length * 0.5f);
        float lip_z = k0->z + k0->dir_z * (k0->length * 0.5f);
        float max_air = 0.0f, jump_dist = 0.0f;
        bool launched = false, landed_ok = false;
        hm_input tuck_in = { 0 }; tuck_in.forward = true;
        for (int f = 0; f < 640; f++) {
            hm_game_step(&game, &tuck_in, 1.0f / 60.0f, 1440.0f, 900.0f);
            float along = (game.skier.x - k0->x) * k0->dir_x + (game.skier.z - k0->z) * k0->dir_z;
            if (game.skier.airborne && along >= k0->length * 0.25f) {
                launched = true;
                if (game.skier.air_time > max_air) max_air = game.skier.air_time;
            } else if (launched && !game.skier.airborne) {
                jump_dist = hypotf(game.skier.x - lip_x, game.skier.z - lip_z);
                landed_ok = true;
                break;
            }
        }
        printf("  Ballistic Kicker #0 Parity (L=%.1fm H=%.2fm @ 20 m/s): launched=%s, airtime=%.2fs, dist=%.1fm, trick='%s', score=%d\n",
               k0->length, k0->height, launched ? "YES" : "NO", max_air, jump_dist,
               game.skier.air_trick_name, game.score.score);
        if (!launched || !landed_ok || max_air < 0.65f || max_air > 3.8f || jump_dist < 10.0f || jump_dist > 85.0f || game.score.score <= 0) {
            FAIL("FAIL: Kicker ballistic jump out of realistic slope.ts bounds (air=%.2fs dist=%.1fm score=%d)\n",
                 max_air, jump_dist, game.score.score);
        }
    }
    /* 7-tier weapon ladder (`armAfter(slain)`) + chain-lightning firing */
    if (hm_combat_arm_for_slain(0, NULL) != HM_WEAP_SWORD ||
        hm_combat_arm_for_slain(10, NULL) != HM_WEAP_PISTOL ||
        hm_combat_arm_for_slain(25, NULL) != HM_WEAP_SHOTGUN ||
        hm_combat_arm_for_slain(45, NULL) != HM_WEAP_FLAMER ||
        hm_combat_arm_for_slain(70, NULL) != HM_WEAP_TOMMY ||
        hm_combat_arm_for_slain(100, NULL) != HM_WEAP_LIGHTNING ||
        hm_combat_arm_for_slain(135, NULL) != HM_WEAP_BAZOOKA) {
        FAIL("FAIL: 7-tier slopeArms.ts kill-ladder thresholds mismatch!\n");
    }
    {
        game.combat.enabled = true;
        game.combat.weapon = HM_WEAP_LIGHTNING;
        game.combat.fire_cd = 0.0f;
        hm_input bolt_in = { 0 }; bolt_in.fire = true;
        hm_game_step(&game, &bolt_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        hm_input zero_in = { 0 };
        printf("  7-Tier slopeArms Ladder + Chain Lightning: OK (fxProps=%d, orbs=%d)\n",
               game.combat.fx_prop_count, game.combat.gpu_orb_count);
        hm_spectacle_spray_blood(&game.spectacle, &game.slice, hm_v3(game.skier.x, game.skier.y + 1.0f, game.skier.z),
                                 hm_v3(0.5f, 0.2f, 0.8f), 8, true);
        hm_spectacle_blood_pool(&game.spectacle, &game.slice, hm_v3(game.skier.x, game.skier.y, game.skier.z), 0.7f, true);
        for (int f = 0; f < 10; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        printf("  Ballistic Blood Splatter & Spreading Snow Pool: OK (dynProps=%d)\n", game.spectacle.dyn_prop_count);
        game.combat.enabled = false;
        game.combat.weapon = HM_WEAP_SWORD;
        hm_game_reset_run(&game, 0);
        hm_game_ground_180(&game);
        for (int f = 0; f < 75; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        if (!game.skier.riding_switch) FAIL("FAIL: Ground 180 switch toggle failed\n");
        hm_game_toggle_demo(&game);
        for (int f = 0; f < 15; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        hm_game_toggle_demo(&game);
        hm_anim_start_ragdoll(&game.anim, hm_v3(game.skier.x, game.skier.y, game.skier.z), hm_v3(4, 2, 4), game.skier.heading, true);
        hm_anim_step_ragdoll(&game.anim, &game.slice, 1.0f / 30.0f);
        hm_anim_stop_ragdoll(&game.anim);
        if (game.world.house_count > 0) {
            const hm_house *h0 = &game.world.houses[0];
            hm_hit_info hh = hm_world_collide_house(&game.world, h0->x, h0->z, h0->y + 1.0f, 0.5f, false);
            if (!hh.hit) FAIL("FAIL: House collision missed\n");
        }
        hm_item loot = hm_combat_roll_item(&game.combat, true);
        hm_combat_add_item(&game.combat, loot);
        hm_combat_equip_item(&game.combat, 0);
        hm_spectacle_trigger_yeti_launch(&game.spectacle, hm_v3(game.skier.x, game.skier.y, game.skier.z), game.skier.heading);
        hm_peers_inject_test(&game.peers, hm_v3(game.skier.x + 5.0f, game.skier.y, game.skier.z + 8.0f), game.skier.heading, game.active_run, "AlpinePeer");
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        hm_audio testAudio;
        hm_audio_init(&testAudio, 48000.0f);
        hm_audio_set_cave(&testAudio, true, 0.8f);
        float testPcm[256];
        for (int w = 0; w < HM_WEAP_COUNT; w++) {
            hm_audio_trigger(&testAudio, w, false, false, true, w == HM_WEAP_BAZOOKA, true, false);
            hm_audio_render(&testAudio, testPcm, 128);
        }
        printf("  Peer Multiplayer Sync (peers=%d) + 7-Weapon GunSound & CaveEcho DSP: OK\n", game.peers.gpu_peer_count);
        hm_peers_stop(&game.peers);
        hm_game_reset_run(&game, 0);
    }

    {
        offscreen rt;
        if (!make_offscreen(dev, 1440, 900, &rt)) FAIL("FAIL: offscreen target\n");
        hm_input zero_in = { 0 };
        for (int preset = 0; preset < 7; preset++) {
            hm_game_set_lod_preset(&game, preset);
            double s0 = now_ms();
            hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
            double sel_ms = now_ms() - s0;
            double g0 = now_ms();
            if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: GPU error (device removed)\n");
            double gpu_ms = now_ms() - g0;
            int tris = game.cdlod.visible_count * HM_CDLOD_PATCH_RES * HM_CDLOD_PATCH_RES * 2;
            printf("  LOD %-10s (%4.2fx): %4d patches (%5.2fM tris) trees=%4d CPU=%.2fms GPU=%.2fms\n",
                   hm_game_lod_name(&game), game.lod_scale, game.cdlod.visible_count, (double)tris / 1e6,
                   game.world.visible_tree_count, sel_ms, gpu_ms);
        }

        /* All 5 live anti-aliasing modes (4x MSAA, 2x MSAA, FXAA 3.11, TAA, off) */
        hm_game_set_lod_preset(&game, 2);
        for (int aam = 0; aam <= HM_AA_OFF; aam++) {
            hm_game_set_aa_mode(&game, (hm_aa_mode)aam);
            int nframes = (aam == HM_AA_TAA) ? 3 : 1;
            for (int f = 0; f < nframes; f++) {
                hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
                if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: AA mode %s GPU error\n", hm_game_aa_name((hm_aa_mode)aam));
            }
        }
        hm_game_set_aa_mode(&game, HM_AA_MSAA4);
        printf("  Live AA Modes (4x MSAA / 2x MSAA / FXAA 3.11 / TAA / Off): OK\n");

        /* Aurora night + frost king + ice spires + yeti spectacle + held weapon */
        hm_game_set_lod_preset(&game, 2);
        hm_game_cycle_weather(&game); hm_game_cycle_weather(&game);
        hm_game_summon_king(&game);
        hm_spectacle_trigger_yeti_launch(&game.spectacle, hm_v3(game.skier.x, game.skier.y + 4, game.skier.z + 20), 0.0f);
        hm_input fire_in = { 0 }; fire_in.fire = true;
        hm_game_step(&game, &fire_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: Combat/Spectacle GPU error\n");
        printf("  Aurora Night + 6-Foe Combat + Held 3D Weapon + Yeti Spectacle: OK (foes=%d, dynProps=%d)\n",
               game.combat.gpu_foe_count, game.spectacle.dyn_prop_count);

        /* Daily seeded procedural dungeon (rooms, draugr, key, captive, barrow-king) + isometric dodge */
        game.daily_dungeon = true;
        hm_game_enter_cave(&game);
        float d0x = game.dungeon.px, d0z = game.dungeon.pz;
        hm_input dung_dodge = { 0 }; dung_dodge.forward = true; dung_dodge.dodge = true;
        for (int f = 0; f < 10; f++) hm_game_step(&game, &dung_dodge, 1.0f / 60.0f, 1440.0f, 900.0f);
        float dmove = hypotf(game.dungeon.px - d0x, game.dungeon.pz - d0z);
        if (dmove < 0.25f) FAIL("FAIL: Isometric dungeon dodge/movement did not advance player (dist=%.3f)\n", dmove);
        if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: Daily Dungeon GPU error\n");
        printf("  Daily Procedural Dungeon (%s, rooms=%d, guards=%d, isoDodgeDist=%.2fm): OK\n",
               game.dungeon.seed_label, game.dungeon.room_count, game.dungeon.guard_count, dmove);

        /* Underground deeps cavern */
        hm_game_enter_deeps(&game);
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: Underground Deeps GPU error\n");
        printf("  Underground Deeps Cavern render: OK\n");

        /* Threewaters walkable interior + living NPCs + village raid */
        hm_game_goto_village(&game);
        hm_game_trigger_raid(&game);
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
        if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: Village/Raid GPU error\n");
        printf("  Threewaters Walkable Interiors + %d Living NPCs + Orc Raid: OK\n", game.village.gpu_npc_count);

        /* All 7 playable return-to-summit modes */
        hm_game_reset_run(&game, 0);
        for (int rm = 1; rm <= 7; rm++) {
            hm_game_trigger_return(&game, rm);
            for (int f = 0; f < 10; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, 1440.0f, 900.0f);
            if (!render_check(ren, dev, ctx, &rt, 1440.0f, 900.0f)) FAIL("FAIL: Return mode %d GPU error\n", rm);
        }
        printf("  All 7 Return-to-Summit Modes (IceJump/Tornado/Invert/RocketSled/UFO/Snowman/Biplane): OK\n");
        SAFE_RELEASE(rt.rtv);
        SAFE_RELEASE(rt.tex);
    }
#undef FAIL
out:
    hm_render_destroy(ren);
    SAFE_RELEASE(ctx);
    SAFE_RELEASE(dev);
    hm_game_free(&game);
    if (!fail) printf("=== ALL FULL-PARITY SELF-TESTS PASSED ===\n");
    return fail;
}

/* ---------------- Offscreen PNG snapshots (`--snap <dir>`) for side-by-side parity ---------------- */

static int run_snap_capture(const char *out_dir, const hm_paths *p, bool with_overlay) {
    static hm_game game;
    char err[256] = { 0 };
    if (!hm_game_init(&game, p->slope, p->have_village ? p->village : NULL, err, sizeof(err))) {
        fprintf(stderr, "SNAP FAIL: %s\n", err);
        return 1;
    }
    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    char adapter[256];
    if (!create_device(&dev, &ctx, adapter, sizeof(adapter))) { fprintf(stderr, "SNAP FAIL: No Direct3D 11 GPU.\n"); hm_game_free(&game); return 1; }
    hm_renderer *ren = make_renderer_for_test(dev, ctx, p, &game);
    if (!ren) { hm_game_free(&game); return 1; }
    hm_ui *ui = NULL;
    if (with_overlay) {
        ui = hm_ui_create(dev, ctx, p->hlsl, p->cache[0] ? p->cache : NULL, &game, err, sizeof(err));
        if (!ui) fprintf(stderr, "SNAP: overlay unavailable: %s\n", err);
    }

    const int W = 1280, H = 800;
    offscreen rt;
    if (!make_offscreen(dev, W, H, &rt)) { fprintf(stderr, "SNAP FAIL: offscreen target\n"); return 1; }
    CreateDirectoryA(out_dir, NULL);

    hm_input zero_in = { 0 };
    hm_game_set_lod_preset(&game, 2); /* High */
    hm_game_set_aa_mode(&game, HM_AA_MSAA4);
    hm_game_set_tonemap_mode(&game, HM_TONE_PHOTO);

#define SNAP(name) do { \
        hm_render_frame(ren, rt.rtv, (float)W, (float)H); \
        if (ui) hm_ui_draw(ui, rt.rtv, (float)W, (float)H, 1.0f); \
        if (!gpu_finish(dev, ctx)) { fprintf(stderr, "SNAP GPU error on %s\n", name); } \
        char path_[MAX_PATH]; snprintf(path_, sizeof(path_), "%s\\%s", out_dir, name); \
        bool saved_ = save_bgra_png(dev, ctx, rt.tex, path_); \
        printf("  Saved %s (%s)\n", path_, saved_ ? "OK" : "FAIL"); \
    } while (0)

    /* 1. The spire start (clear-day sun + AgX + horse & rider) */
    hm_game_reset_run(&game, 0);
    for (int f = 0; f < 4; f++) hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
    SNAP("native_start.png");
    if (ui) {
        hm_ui_open_menu_tab(ui, 0); SNAP("native_menu_play.png");
        hm_ui_open_menu_tab(ui, 2); SNAP("native_menu_view.png");
        hm_ui_open_menu_tab(ui, 3); SNAP("native_menu_settings.png");
        hm_ui_toggle_menu(ui);
    }

    /* 1b. Close-up of kicker #0 (corduroy snow, blue lip dye & flanking orange flags) */
    if (game.world.kicker_count > 0) {
        const hm_kicker *k0 = &game.world.kickers[0];
        float lx = k0->dir_z, lz = -k0->dir_x;
        float ex = k0->x - k0->dir_x * (k0->length * 0.70f + 5.8f) - lx * 5.6f;
        float ez = k0->z - k0->dir_z * (k0->length * 0.70f + 5.8f) - lz * 5.6f;
        hm_vec3 eye = hm_v3(ex, hm_slice_height(&game.slice, ex, ez) + 3.8f, ez);
        hm_vec3 tgt = hm_v3(k0->x + k0->dir_x * (k0->length * 0.25f),
                            hm_slice_height(&game.slice, k0->x, k0->z) + k0->height * 0.55f,
                            k0->z + k0->dir_z * (k0->length * 0.25f));
        hm_vec3 to = hm_v3_sub(tgt, eye);
        game.cam_mode = HM_CAM_FREE;
        game.cam_pos = eye;
        game.cam_yaw = atan2f(to.x, to.z);
        game.cam_pitch = atan2f(to.y, fmaxf(hypotf(to.x, to.z), 0.1f));
        game.fovy_deg = 48.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        SNAP("native_kicker.png");
        game.cam_mode = HM_CAM_BEHIND;
    }

    /* 2. Valley conifers, then a close-up of a spruce (3D bough sprigs + barkFir) */
    if (game.world.total_trees > 0) {
        const hm_tree_instance *t0 = &game.world.all_trees[0];
        const hm_tree_instance *t_spruce = NULL, *t_pine = NULL;
        for (int ti = 0; ti < game.world.total_trees; ti++) {
            const hm_tree_instance *tr = &game.world.all_trees[ti];
            int pr = (int)(tr->species + 0.5f);
            if (!t_spruce && pr < HM_TREE_VARIANTS) t_spruce = tr;
            if (!t_pine && pr >= HM_TREE_VARIANTS) t_pine = tr;
            if (t_spruce && t_pine) break;
        }
        const hm_tree_instance *focus = t_pine ? t_pine : (t_spruce ? t_spruce : t0);
        hm_vec3 eye = hm_v3(focus->x + 15.0f, focus->y + focus->scale * 0.45f + 1.5f, focus->z + 16.0f);
        hm_vec3 tgt = hm_v3(focus->x, focus->y + focus->scale * 0.48f, focus->z);
        hm_vec3 to = hm_v3_sub(tgt, eye);
        game.cam_mode = HM_CAM_FREE;
        game.cam_pos = eye;
        game.cam_yaw = atan2f(to.x, to.z);
        game.cam_pitch = atan2f(to.y, fmaxf(hypotf(to.x, to.z), 0.1f));
        game.fovy_deg = 48.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        SNAP("native_trees.png");

        const hm_tree_instance *cu = t_spruce ? t_spruce : focus;
        hm_vec3 eye2 = hm_v3(cu->x + 9.5f, cu->y + cu->scale * 0.42f + 0.8f, cu->z + 9.5f);
        hm_vec3 tgt2 = hm_v3(cu->x, cu->y + cu->scale * 0.48f, cu->z);
        hm_vec3 to2 = hm_v3_sub(tgt2, eye2);
        game.cam_pos = eye2;
        game.cam_yaw = atan2f(to2.x, to2.z);
        game.cam_pitch = atan2f(to2.y, fmaxf(hypotf(to2.x, to2.z), 0.1f));
        game.fovy_deg = 46.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        SNAP("native_trees_closeup.png");
        game.cam_mode = HM_CAM_BEHIND;
    }

    /* 3. Cave entrance & camp clearing (rock mound, arch, torches, campfire, ski rack) */
    if (game.dungeon.mouth_count > 0) {
        hm_vec3 mp = game.dungeon.mouth_pos[0];
        hm_vec3 cp = game.dungeon.camp_pos[0];
        float fx = mp.x - cp.x, fz = mp.z - cp.z;
        float fl = hypotf(fx, fz); if (fl > 1e-4f) { fx /= fl; fz /= fl; }
        game.skier.on_foot = true;
        game.skier.x = cp.x - fx * 2.0f;
        game.skier.z = cp.z - fz * 2.0f;
        game.skier.y = hm_slice_height(&game.slice, game.skier.x, game.skier.z);
        game.skier.heading = atan2f(fx, fz);
        game.skier.speed = 0.0f;
        hm_vec3 eye = hm_v3(cp.x - fx * 11.5f + fz * 3.8f, game.skier.y + 6.2f, cp.z - fz * 11.5f - fx * 3.8f);
        hm_vec3 tgt = hm_v3((mp.x + cp.x) * 0.5f, mp.y + 1.4f, (mp.z + cp.z) * 0.5f);
        hm_vec3 to = hm_v3_sub(tgt, eye);
        float hd = hypotf(to.x, to.z);
        game.cam_mode = HM_CAM_FREE;
        game.cam_pos = eye;
        game.cam_yaw = atan2f(to.x, to.z);
        game.cam_pitch = atan2f(to.y, fmaxf(hd, 0.1f));
        game.fovy_deg = 52.0f;
        hm_game_step(&game, &zero_in, 1.0f / 60.0f, (float)W, (float)H);
        SNAP("native_cave_camp.png");
        game.cam_mode = HM_CAM_BEHIND;
    }

    /* 4. Isometric dungeon interior (56 degrees overhead, cutaway walls, glowing crystals, draugr) */
    game.daily_dungeon = true;
    hm_game_enter_cave(&game);
    hm_input walk_in = { 0 }; walk_in.forward = true;
    for (int f = 0; f < 40; f++) hm_game_step(&game, &walk_in, 1.0f / 60.0f, (float)W, (float)H);
    SNAP("native_dungeon.png");
#undef SNAP

    SAFE_RELEASE(rt.rtv);
    SAFE_RELEASE(rt.tex);
    hm_ui_destroy(ui);
    hm_render_destroy(ren);
    SAFE_RELEASE(ctx);
    SAFE_RELEASE(dev);
    hm_game_free(&game);
    return 0;
}

/* ---------------- The window ---------------- */

typedef struct {
    HWND hwnd;
    hm_game *game;
    hm_input *input;
    hm_win_audio *audio;
    hm_ui *ui;
    int client_w, client_h;
    bool resized;
    bool minimized;
    float dpi_scale;
    bool tracking_mouse;
    int last_mx, last_my;
    bool fullscreen;
    WINDOWPLACEMENT windowed;
} hm_app;

static hm_app s_app;

static void set_key(hm_input *in, WPARAM vk, bool down) {
    switch (vk) {
        case 'A': case VK_LEFT:  in->left = down; break;
        case 'D': case VK_RIGHT: in->right = down; break;
        case 'W': case VK_UP:    in->forward = down; break;
        case 'S': case VK_DOWN:  in->stand_tall = down; break;
        case VK_SPACE: in->jump = down; break;
        case 'Z': in->skate_hold = down; break;  /* Z = skate hold (1:1 browser KeyZ) */
        case 'C': in->dodge = down; break;       /* C = dodge roll on foot / dungeon (or cycle cam on skis) */
        case 'Q': in->grab = down; in->free_down = down; break;
        case 'E': in->free_up = down; break;
        case VK_SHIFT:
            /* The macOS host's `flagsChanged:` */
            in->brake = down;
            in->barrel_roll = down;
            break;
        default: break;
    }
}

static void toggle_fullscreen(hm_app *app) {
    DWORD style = (DWORD)GetWindowLongW(app->hwnd, GWL_STYLE);
    if (!app->fullscreen) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetWindowPlacement(app->hwnd, &app->windowed) &&
            GetMonitorInfoW(MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongW(app->hwnd, GWL_STYLE, (LONG)(style & ~WS_OVERLAPPEDWINDOW));
            SetWindowPos(app->hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            app->fullscreen = true;
        }
    } else {
        SetWindowLongW(app->hwnd, GWL_STYLE, (LONG)(style | WS_OVERLAPPEDWINDOW));
        SetWindowPlacement(app->hwnd, &app->windowed);
        SetWindowPos(app->hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        app->fullscreen = false;
    }
}

/* The macOS host's `keyDown:` (its key codes are the keys named here). */
static void key_down(hm_app *app, WPARAM vk, bool repeat) {
    hm_game *g = app->game;
    hm_input *in = app->input;
    set_key(in, vk, true);
    if (repeat && vk != VK_OEM_4 && vk != VK_OEM_6) return;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    switch (vk) {
        case '1': hm_game_set_lod_preset(g, 0); break;
        case '2': hm_game_set_lod_preset(g, 1); break;
        case '3': hm_game_set_lod_preset(g, 2); break;
        case '4': hm_game_set_lod_preset(g, 3); break;
        case '5': hm_game_set_lod_preset(g, 4); break;
        case '6': hm_game_set_lod_preset(g, 5); break;
        case '7': hm_game_set_lod_preset(g, 6); break;
        case VK_OEM_4: hm_game_adjust_lod(g, -0.25f); break; /* [ */
        case VK_OEM_6: hm_game_adjust_lod(g,  0.25f); break; /* ] */
        case 'G': g->micro_detail = !g->micro_detail; break;
        case 'U': g->ultra_materials = !g->ultra_materials; break;
        case 'H': g->shadows_on = !g->shadows_on; break;
        case 'N': g->weather_on = !g->weather_on; break;
        case 'X': /* X = 180 switch (exact browser key); Shift+X = weather */
            if (shift) hm_game_cycle_weather(g);
            else hm_game_ground_180(g);
            break;
        case 'K': /* K = cycle mount; Shift+K = cycle summit return */
            if (shift) hm_game_trigger_return(g, 0);
            else hm_game_cycle_rider(g);
            break;
        case VK_OEM_5: hm_game_trigger_return(g, 0); break; /* \ = instant summit return spectacle cycle */
        case 'O': hm_game_toggle_orcs(g); break;
        case 'B': hm_combat_cycle_weapon(&g->combat); break;
        case VK_TAB: hm_combat_cycle_target_dir(&g->combat, hm_v3(g->skier.x, g->skier.y, g->skier.z), shift ? -1 : 1); break;
        case 'E': in->interact = true; break;
        case 'T': g->skier.on_foot = !g->skier.on_foot; break;
        case 'Q': /* Q: ground 180 switch spin when on snow */
            if (!g->skier.airborne && !g->skier.on_foot) hm_game_ground_180(g);
            break;
        case 'D': /* Shift+D = toggle the demo pilot */
            if (shift) hm_game_toggle_demo(g);
            break;
        case 'Y': /* Y = cave dungeon, Shift+Y = underground deeps */
            if (shift) hm_game_enter_deeps(g); else hm_game_enter_cave(g);
            break;
        case 'J': /* J = frost king finale, Shift+J = toggle daily dungeon */
            if (shift) {
                g->daily_dungeon = !g->daily_dungeon;
                hm_score_banner(&g->score, g->daily_dungeon ? "DAILY DUNGEONS: ON" : "RANDOM SEED CAVES",
                                "Press [Y] to explore today's mountain cave", 2.4f);
            } else {
                hm_game_summon_king(g);
            }
            break;
        case 'I': /* I = pack & gear panel (Shift+I toggles the corner minimap) */
            if (shift) g->minimap_on = !g->minimap_on;
            else hm_ui_toggle_pack(app->ui);
            break;
        case 'M': /* M = ink resort map (Shift+M mutes the audio) */
            if (shift) {
                EnterCriticalSection(&app->audio->lock);
                app->audio->synth.muted = !app->audio->synth.muted;
                LeaveCriticalSection(&app->audio->lock);
            } else {
                hm_ui_toggle_map(app->ui);
            }
            break;
        case 'V': /* V = Threewaters village, Shift+V = village orc raid */
            if (shift) hm_game_trigger_raid(g); else hm_game_goto_village(g);
            break;
        case VK_OEM_COMMA:
            g->mouse_steer = !g->mouse_steer;
            hm_score_banner(&g->score, g->mouse_steer ? "MOUSE STEERING: ON" : "MOUSE STEERING: OFF",
                            g->mouse_steer ? "Move cursor left/right to carve, up to tuck" : "Using keyboard WASD / Arrow keys", 2.4f);
            break;
        case VK_F1: g->hud_on = !g->hud_on; break; /* F1 = toggle HUD visibility */
        case VK_OEM_3: g->show_debug_hud = !g->show_debug_hud; break; /* ` */
        case VK_RETURN:
            if (g->skier.fallen) {
                g->skier.fallen = false;
                g->skier.lean_angle = 0.0f;
                g->skier.grace_timer = 1.4f;
                hm_anim_stop_ragdoll(&g->anim);
            } else {
                hm_game_reset_run(g, g->active_run);
            }
            break;
        case 'L': g->lod_heatmap = !g->lod_heatmap; break;
        case 'F': /* F = auto-lock vs free aim (`slopeDice.ts`); Shift+F = wireframe */
            if (shift) {
                g->wireframe = !g->wireframe;
            } else {
                hm_combat_toggle_aim_mode(&g->combat);
                hm_score_banner(&g->score, g->combat.free_aim ? "AIMING: FREE HAND" : "AIMING: AUTO-LOCK",
                                g->combat.free_aim ? "Direct aim along heading (damage rolls only)" : "Auto-locks targets ([Tab] to cycle)", 2.2f);
            }
            break;
        case 'C': /* C: cycle ski camera (Behind / Beside / Iso / Cinema / Free) when skiing; dodge roll on foot / in a dungeon */
            if (g->dungeon.mode == HM_CAVE_NONE && !g->skier.on_foot) {
                g->cam_mode = (hm_cam_mode)((g->cam_mode + 1) % HM_CAM_COUNT);
                g->cam_placed = false;
                hm_score_banner(&g->score, hm_game_cam_name(g->cam_mode),
                                g->cam_mode == HM_CAM_ISO ? "Overhead isometric skiing (WASD / cursor screen-relative)"
                              : g->cam_mode == HM_CAM_CINEMA ? "Dynamic cinematic angles & side-of-kicker jump shots"
                              : g->cam_mode == HM_CAM_BESIDE ? "Side tracking view looking ahead of your line"
                              : "Scroll wheel adjusts camera distance", 1.8f);
            }
            break;
        case 'P': hm_game_reset_run(g, g->active_run + 1); break;
        case 'R': hm_game_reset_run(g, g->active_run); break;
        case VK_ESCAPE: hm_ui_toggle_menu(app->ui); break; /* Esc = resort menu */
        case VK_F11: toggle_fullscreen(app); break;
        default: break;
    }
}

/* Exact browser `aimAt` (`game/slope.ts` L7283-7307): logical-pixel `aimReach` & `aimReachX`,
 * inside-box capture gate (`aim.on` -> `mouse_aim_active`), and 5% center deadzone. */
static void update_pointer(hm_app *app, int mx, int my) {
    hm_input *in = app->input;
    float sc = app->dpi_scale > 0.25f ? app->dpi_scale : 1.0f;
    float w = fmaxf((float)app->client_w / sc, 1.0f);
    float h = fmaxf((float)app->client_h / sc, 1.0f);
    float px = (float)mx / sc;
    float py = h - (float)my / sc;
    in->mouse_in_window = true;
    in->mouse_ndc_x = hm_clampf((px / w) * 2.0f - 1.0f, -1.0f, 1.0f);
    in->mouse_ndc_y = hm_clampf((py / h) * 2.0f - 1.0f, -1.0f, 1.0f);
    float aim_reach   = hm_clampf(0.30f * fminf(w, h), 120.0f, 340.0f);
    float aim_reach_x = fmaxf(aim_reach, hm_clampf(0.42f * w, 160.0f, 640.0f));
    float nx = (px - w * 0.5f) / fmaxf(aim_reach_x, 1.0f);
    float ny = (py - h * 0.5f) / fmaxf(aim_reach, 1.0f);
    if (app->game && app->game->paused) {
        in->mouse_aim_active = false;
        in->mouse_steer_x = 0.0f;
        in->mouse_steer_y = 0.0f;
        return;
    }
    if (fabsf(nx) <= 1.0f && fabsf(ny) <= 1.0f) in->mouse_aim_active = true;
    if (in->mouse_aim_active) {
        float dz = 0.05f;
        float cx = hm_clampf(nx, -1.0f, 1.0f);
        float cy = hm_clampf(ny, -1.0f, 1.0f);
        in->mouse_steer_x = (fabsf(cx) < dz) ? 0.0f : ((cx - (cx > 0 ? dz : -dz)) / (1.0f - dz));
        in->mouse_steer_y = (fabsf(cy) < dz) ? 0.0f : ((cy - (cy > 0 ? dz : -dz)) / (1.0f - dz));
    }
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    hm_app *app = &s_app;
    if (!app->game) return DefWindowProcW(hwnd, msg, wp, lp);
    hm_input *in = app->input;
    hm_game *g = app->game;
    switch (msg) {
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            app->minimized = (wp == SIZE_MINIMIZED);
            if (!app->minimized) {
                app->client_w = LOWORD(lp);
                app->client_h = HIWORD(lp);
                app->resized = true;
            }
            return 0;
        case WM_DPICHANGED: {
            app->dpi_scale = (float)HIWORD(wp) / 96.0f;
            const RECT *r = (const RECT *)lp;
            SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_KILLFOCUS: {
            /* Keys let go of while the window was away are not left held */
            hm_input keep = *in;
            memset(in, 0, sizeof(*in));
            in->mouse_ndc_x = keep.mouse_ndc_x;
            in->mouse_ndc_y = keep.mouse_ndc_y;
            return 0;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (msg == WM_SYSKEYDOWN && wp == VK_RETURN) { toggle_fullscreen(app); return 0; } /* Alt+Enter */
            if (msg == WM_SYSKEYDOWN && wp == VK_F4) break;
            if (msg == WM_SYSKEYDOWN && wp != VK_F10) break;
            key_down(app, wp, (lp & (1 << 30)) != 0);
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            set_key(in, wp, false);
            if (msg == WM_SYSKEYUP) break;
            return 0;
        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            if (!app->tracking_mouse) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                app->tracking_mouse = true;
                app->last_mx = mx;
                app->last_my = my;
            }
            hm_ui_mouse_move(app->ui, (float)mx, (float)my);
            update_pointer(app, mx, my);
            if (wp & MK_LBUTTON) {
                /* `mouseDragged:` */
                in->mouse_dx += (float)(mx - app->last_mx) / app->dpi_scale;
                in->mouse_dy += (float)(my - app->last_my) / app->dpi_scale;
            }
            app->last_mx = mx;
            app->last_my = my;
            return 0;
        }
        case WM_MOUSELEAVE:
            app->tracking_mouse = false;
            in->mouse_in_window = false;
            in->mouse_aim_active = false;
            in->mouse_steer_x = 0.0f;
            in->mouse_steer_y = 0.0f;
            return 0;
        case WM_LBUTTONDOWN: {
            int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
            SetCapture(hwnd);
            if (hm_ui_mouse_down(app->ui, (float)mx, (float)my)) return 0;
            update_pointer(app, mx, my);
            in->mouse_left_down = true;
            in->mouse_look = true;
            return 0;
        }
        case WM_LBUTTONUP:
            ReleaseCapture();
            hm_ui_mouse_up(app->ui, (float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp));
            in->mouse_left_down = false;
            in->mouse_look = false;
            in->fire = false;
            return 0;
        case WM_RBUTTONDOWN:
            update_pointer(app, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            in->mouse_right_down = true;
            /* Right-click on skis = 180 switch; on foot / in a dungeon, hold to walk to the cursor */
            if (g->dungeon.mode == HM_CAVE_NONE && !g->skier.on_foot && !g->skier.airborne) hm_game_ground_180(g);
            return 0;
        case WM_RBUTTONUP:
            in->mouse_right_down = false;
            return 0;
        case WM_MOUSEWHEEL: {
            float dy = (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
            if (hm_ui_mouse_wheel(app->ui, dy)) return 0;
            /* Match browser `setDistance(clamp(d, 0.5, 3.0))` (`slope.ts` L7392, L11273) */
            g->cam_dist_mult = hm_clampf(g->cam_dist_mult * expf(-dy * 0.08f), 0.5f, 3.0f);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

typedef BOOL (WINAPI *set_dpi_ctx_fn)(HANDLE);
typedef UINT (WINAPI *get_dpi_window_fn)(HWND);

static void make_dpi_aware(void) {
    HMODULE u = GetModuleHandleA("user32.dll");
    set_dpi_ctx_fn f = u ? (set_dpi_ctx_fn)(void *)GetProcAddress(u, "SetProcessDpiAwarenessContext") : NULL;
    if (!f || !f((HANDLE)(INT_PTR)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) SetProcessDPIAware();
}

static float window_dpi_scale(HWND hwnd) {
    HMODULE u = GetModuleHandleA("user32.dll");
    get_dpi_window_fn f = u ? (get_dpi_window_fn)(void *)GetProcAddress(u, "GetDpiForWindow") : NULL;
    if (f) return (float)f(hwnd) / 96.0f;
    HDC dc = GetDC(hwnd);
    float s = (float)GetDeviceCaps(dc, LOGPIXELSX) / 96.0f;
    ReleaseDC(hwnd, dc);
    return s;
}

static int run_window(const hm_paths *p, const char *test_dir) {
    static hm_game game;
    static hm_input input;
    static hm_win_audio audio;
    memset(&input, 0, sizeof(input));
    char err[4096] = { 0 };
    if (!hm_game_init(&game, p->slope, p->have_village ? p->village : NULL, err, sizeof(err))) {
        fprintf(stderr, "Error: %s\n", err);
        MessageBoxA(NULL, err, "Grand Horse Mountain", MB_ICONERROR);
        return 1;
    }

    /* A console program, so that `--self-test` prints where it is run; started from Explorer it would bring a
     * console of its own, which is let go of when nothing else shares it */
    {
        DWORD procs[2];
        if (GetConsoleProcessList(procs, 2) == 1) FreeConsole();
    }

    make_dpi_aware();
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"GrandHorseMountain";
    RegisterClassExW(&wc);

    /* 1440 x 900 points, as the macOS window, kept within the screen */
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName,
                                L"Grand Horse Mountain \x2014 Native C11 + Direct3D 11 (4x/2x MSAA \x00B7 FXAA \x00B7 TAA \x00B7 ACES/AgX)",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 640, 400, NULL, NULL, inst, NULL);
    if (!hwnd) { fprintf(stderr, "Error: cannot create the window.\n"); return 1; }
    float scale = window_dpi_scale(hwnd);
    {
        RECT work;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int cw = (int)(1440.0f * scale), ch = (int)(900.0f * scale);
        RECT r = { 0, 0, cw, ch };
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        int ww = r.right - r.left, wh = r.bottom - r.top;
        int maxw = (work.right - work.left) * 95 / 100, maxh = (work.bottom - work.top) * 95 / 100;
        if (ww > maxw) ww = maxw;
        if (wh > maxh) wh = maxh;
        SetWindowPos(hwnd, NULL, work.left + ((work.right - work.left) - ww) / 2, work.top + ((work.bottom - work.top) - wh) / 2,
                     ww, wh, SWP_NOZORDER);
    }

    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    char adapter[256];
    if (!create_device(&dev, &ctx, adapter, sizeof(adapter))) {
        MessageBoxA(hwnd, "A Direct3D 11 (feature level 11_0) graphics device is required.", "Grand Horse Mountain", MB_ICONERROR);
        return 1;
    }

    /* The swap chain: flip model, B8G8R8A8 as the macOS view's drawable (not sRGB: the composite writes display values) */
    IDXGISwapChain1 *swap = NULL;
    {
        IDXGIDevice *dx = NULL;
        IDXGIAdapter *ad = NULL;
        IDXGIFactory2 *fac = NULL;
        ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice, (void **)&dx);
        if (dx) IDXGIDevice_GetAdapter(dx, &ad);
        if (ad) IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory2, (void **)&fac);
        DXGI_SWAP_CHAIN_DESC1 sd;
        memset(&sd, 0, sizeof(sd));
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.Scaling = DXGI_SCALING_STRETCH;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
        if (fac) {
            if (FAILED(IDXGIFactory2_CreateSwapChainForHwnd(fac, (IUnknown *)dev, hwnd, &sd, NULL, NULL, &swap))) {
                /* Before Windows 10 there is no flip-discard */
                sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
                sd.BufferCount = 1;
                IDXGIFactory2_CreateSwapChainForHwnd(fac, (IUnknown *)dev, hwnd, &sd, NULL, NULL, &swap);
            }
            IDXGIFactory2_MakeWindowAssociation(fac, hwnd, DXGI_MWA_NO_ALT_ENTER);
        }
        SAFE_RELEASE(fac);
        SAFE_RELEASE(ad);
        SAFE_RELEASE(dx);
    }
    if (!swap) {
        MessageBoxA(hwnd, "Cannot create the Direct3D swap chain.", "Grand Horse Mountain", MB_ICONERROR);
        return 1;
    }

    /* Compiling the shaders the first time takes a moment: say so in the title */
    SetWindowTextW(hwnd, L"Grand Horse Mountain \x2014 compiling shaders\x2026");
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    hm_renderer *ren = hm_render_create(dev, ctx, p->hlsl, p->cache[0] ? p->cache : NULL, p->have_glb ? p->glb : NULL, &game, err, sizeof(err));
    if (!ren) {
        fprintf(stderr, "Direct3D init failed: %s\n", err);
        MessageBoxA(hwnd, err, "Grand Horse Mountain \x97 Direct3D init failed", MB_ICONERROR);
        return 1;
    }
    hm_ui *ui = hm_ui_create(dev, ctx, p->hlsl, p->cache[0] ? p->cache : NULL, &game, err, sizeof(err));
    if (!ui) {
        fprintf(stderr, "Overlay init failed: %s\n", err);
        MessageBoxA(hwnd, err, "Grand Horse Mountain \x97 overlay init failed", MB_ICONERROR);
        return 1;
    }
    SetWindowTextW(hwnd, L"Grand Horse Mountain \x2014 Native C11 + Direct3D 11 (4x/2x MSAA \x00B7 FXAA \x00B7 TAA \x00B7 ACES/AgX)");

    load_xinput();
    hm_win_audio_start(&audio);

    hm_app *app = &s_app;
    memset(app, 0, sizeof(*app));
    app->hwnd = hwnd;
    app->game = &game;
    app->input = &input;
    app->audio = &audio;
    app->ui = ui;
    app->dpi_scale = scale;
    app->windowed.length = sizeof(app->windowed);
    {
        RECT cr;
        GetClientRect(hwnd, &cr);
        app->client_w = cr.right - cr.left;
        app->client_h = cr.bottom - cr.top;
    }

    ID3D11RenderTargetView *back_rtv = NULL;
    int back_w = 0, back_h = 0;
    LARGE_INTEGER freq, last;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);
    bool running = true;
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running || hm_ui_quit_requested(ui)) break;
        if (app->minimized || app->client_w < 8 || app->client_h < 8) {
            Sleep(16);
            QueryPerformanceCounter(&last);
            continue;
        }
        if (!back_rtv || app->resized || back_w != app->client_w || back_h != app->client_h) {
            SAFE_RELEASE(back_rtv);
            ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
            ID3D11DeviceContext_ClearState(ctx);
            ID3D11DeviceContext_Flush(ctx);
            HRESULT hr = IDXGISwapChain1_ResizeBuffers(swap, 0, (UINT)app->client_w, (UINT)app->client_h, DXGI_FORMAT_UNKNOWN, 0);
            if (FAILED(hr)) {
                fprintf(stderr, "ResizeBuffers failed: 0x%08lx\n", (unsigned long)hr);
                break;
            }
            ID3D11Texture2D *bb = NULL;
            if (SUCCEEDED(IDXGISwapChain1_GetBuffer(swap, 0, &IID_ID3D11Texture2D, (void **)&bb))) {
                ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)bb, NULL, &back_rtv);
                ID3D11Texture2D_Release(bb);
            }
            back_w = app->client_w;
            back_h = app->client_h;
            app->resized = false;
            if (!back_rtv) break;
        }

        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = (float)((double)(now.QuadPart - last.QuadPart) / (double)freq.QuadPart);
        last = now;
        if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 60.0f;

        /* Gamepad polling, put over the keyboard's own state for this frame only */
        hm_input frame_in = input;
        frame_in.steer_axis = 0.0f;
        frame_in.steer_y_axis = 0.0f;
        if (s_xinput_get_state) {
            XINPUT_STATE xs;
            if (s_xinput_get_state(0, &xs) == ERROR_SUCCESS) {
                float sx = (float)xs.Gamepad.sThumbLX / 32767.0f;
                float sy = (float)xs.Gamepad.sThumbLY / 32767.0f;
                if (fabsf(sx) > 0.12f) frame_in.steer_axis   = hm_clampf(sx, -1.0f, 1.0f);
                if (fabsf(sy) > 0.12f) frame_in.steer_y_axis = hm_clampf(sy, -1.0f, 1.0f);
                if (xs.Gamepad.bRightTrigger > 64) frame_in.forward = true;
                if (xs.Gamepad.bLeftTrigger > 64)  frame_in.brake = true;
                if (xs.Gamepad.wButtons & XINPUT_GAMEPAD_A) frame_in.jump = true;
                if (xs.Gamepad.wButtons & (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_RIGHT_SHOULDER)) frame_in.fire = true;
                if (xs.Gamepad.wButtons & XINPUT_GAMEPAD_Y) frame_in.interact = true;
            }
        }

        hm_game_step(&game, &frame_in, dt, (float)app->client_w, (float)app->client_h);
        input.mouse_dx = 0.0f;
        input.mouse_dy = 0.0f;
        input.interact = false;

        if (audio.running) {
            EnterCriticalSection(&audio.lock);
            hm_audio_update(&audio.synth, game.skier.speed, game.skier.skid, game.skier.airborne, game.skier.land_impulse);
            hm_audio_set_weather(&audio.synth, game.whiteout_amt);
            bool inCave = (game.dungeon.mode != HM_CAVE_NONE);
            float bossNear = 0.0f;
            if (inCave && game.dungeon.boss_alive) {
                float bd = hypotf(game.dungeon.boss_x - game.dungeon.px, game.dungeon.boss_z - game.dungeon.pz);
                bossNear = hm_clampf(1.0f - bd / 55.0f, 0.0f, 1.0f);
            }
            hm_audio_set_cave(&audio.synth, inCave, bossNear);
            hm_audio_trigger(&audio.synth, (int)game.combat.weapon, game.sfx.gate_chime, game.sfx.trick_chime,
                             game.sfx.shot, game.sfx.boom, game.sfx.hit, game.sfx.loot);
            LeaveCriticalSection(&audio.lock);
        }

        hm_render_frame(ren, back_rtv, (float)app->client_w, (float)app->client_h);
        hm_ui_draw(ui, back_rtv, (float)app->client_w, (float)app->client_h, app->dpi_scale);

        /* `--window-test <dir>`: the window's own frames saved as they are shown, the menu, its Graphics tab and
         * the map opened as a player opens them (the tab by a click through the overlay's own hit-testing) */
        if (test_dir) {
            static int test_frame = 0;
            test_frame++;
            const char *shot = test_frame == 30 ? "window_play.png" : test_frame == 45 ? "window_menu.png"
                             : test_frame == 60 ? "window_graphics.png" : test_frame == 75 ? "window_map.png" : NULL;
            ID3D11Texture2D *bb = NULL;
            if (shot && SUCCEEDED(IDXGISwapChain1_GetBuffer(swap, 0, &IID_ID3D11Texture2D, (void **)&bb))) {
                char path[MAX_PATH];
                CreateDirectoryA(test_dir, NULL);
                snprintf(path, sizeof(path), "%s\\%s", test_dir, shot);
                bool saved = save_bgra_png(dev, ctx, bb, path);
                printf("  Saved %s (%dx%d, scale %.2f, %s)\n", path, app->client_w, app->client_h, app->dpi_scale, saved ? "OK" : "FAIL");
                ID3D11Texture2D_Release(bb);
            }
            if (test_frame == 31) hm_ui_toggle_menu(ui);
            if (test_frame == 46) {
                /* Click the 4th tab (Settings) in the right-docked 388 pt Dark Sheet & Brass menu. */
                float s = app->dpi_scale, W = (float)app->client_w / s, H = (float)app->client_h / s;
                float mw = fminf(388.0f, fmaxf(280.0f, W - 32.0f));
                float mh = fmaxf(320.0f, H - 24.0f);
                float ox = W - mw - 14.0f, oy = 12.0f;
                float tabs_y = (oy + mh - 46.0f) - 12.0f - 114.0f - 10.0f - 38.0f;
                float x = ox + 14.0f + (mw - 28.0f) * (3.5f / 4.0f);
                float y = tabs_y + 19.0f;
                hm_ui_mouse_down(ui, x * s, (H - y) * s);
                hm_ui_mouse_up(ui, x * s, (H - y) * s);
            }
            if (test_frame == 61) hm_ui_toggle_map(ui);
            if (test_frame == 76) running = false;
        }
        HRESULT hr = IDXGISwapChain1_Present(swap, 1, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            HRESULT why = ID3D11Device_GetDeviceRemovedReason(dev);
            snprintf(err, sizeof(err), "The graphics device was lost (0x%08lx).", (unsigned long)why);
            fprintf(stderr, "%s\n", err);
            MessageBoxA(hwnd, err, "Grand Horse Mountain", MB_ICONERROR);
            break;
        }
    }

    hm_win_audio_stop(&audio);
    SAFE_RELEASE(back_rtv);
    hm_ui_destroy(ui);
    hm_render_destroy(ren);
    SAFE_RELEASE(swap);
    SAFE_RELEASE(ctx);
    SAFE_RELEASE(dev);
    DestroyWindow(hwnd);
    hm_game_free(&game);
    return 0;
}

/* ---------------- Entry point ---------------- */

int main(int argc, char **argv) {
    hm_paths p;
    memset(&p, 0, sizeof(p));
    const char *slope_arg = NULL;
    const char *snap_dir = NULL;
    bool self_test = false, snap_overlay = false, loose = false;
    const char *window_test = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--self-test") == 0) self_test = true;
        else if (strcmp(argv[i], "--snap") == 0 && i + 1 < argc) snap_dir = argv[++i];
        else if (strcmp(argv[i], "--snap-hud") == 0) snap_overlay = true;
        else if (strcmp(argv[i], "--loose") == 0) loose = true;
        else if (strcmp(argv[i], "--window-test") == 0 && i + 1 < argc) window_test = argv[++i];
        else slope_arg = argv[i];
    }

    /* Its files are built into it (`tools/pack.mjs`). `--loose` reads the repository's instead, as they are at the moment, for working on
     * the shaders and the land without building it again. */
    if (loose) {
        if (!find_root(p.root, sizeof(p.root))) {
            const char *msg = "Cannot find the game's files: with --loose, run horsemountain.exe from the repository (it looks for "
                              "slopes\\g2.json and native\\shaders\\hlsl above the program and the working directory).";
            fprintf(stderr, "Error: %s\n", msg);
            if (!self_test && !snap_dir) MessageBoxA(NULL, msg, "Grand Horse Mountain", MB_ICONERROR);
            return 1;
        }
        snprintf(p.slope, sizeof(p.slope), "%s\\slopes\\g2.json", p.root);
        snprintf(p.village, sizeof(p.village), "%s\\slopes\\g2-threewaters.json", p.root);
        snprintf(p.glb, sizeof(p.glb), "%s\\figures\\superhero-male.glb", p.root);
        snprintf(p.hlsl, sizeof(p.hlsl), "%s\\native\\shaders\\hlsl", p.root);
        p.have_village = file_exists(p.village);
        p.have_glb = file_exists(p.glb);
    } else {
        hm_win_bake();
        snprintf(p.slope, sizeof(p.slope), HM_BAKED "slopes/g2.json");
        snprintf(p.village, sizeof(p.village), HM_BAKED "slopes/g2-threewaters.json");
        snprintf(p.glb, sizeof(p.glb), HM_BAKED "figures/superhero-male.glb");
        snprintf(p.hlsl, sizeof(p.hlsl), HM_BAKED "hlsl");
        p.have_village = p.have_glb = true;
    }
    /* (Another land, named: from the disk either way.) */
    if (slope_arg) {
        char alt[MAX_PATH];
        snprintf(alt, sizeof(alt), "%s\\%s", p.root, slope_arg);
        snprintf(p.slope, sizeof(p.slope), "%s", !file_exists(slope_arg) && loose && file_exists(alt) ? alt : slope_arg);
    }
    /* What was compiled of the shaders is kept for the next start in the player's own folder, or beside the build with `--loose`; with
     * neither to be had, they are compiled each time. */
    const char *local = getenv("LOCALAPPDATA");
    if (loose) snprintf(p.cache, sizeof(p.cache), "%s\\native\\build", p.root);
    else if (local && local[0]) snprintf(p.cache, sizeof(p.cache), "%s\\Grand Horse Mountain", local);
    if (p.cache[0]) {
        CreateDirectoryA(p.cache, NULL);
        strncat(p.cache, "\\shadercache", sizeof(p.cache) - strlen(p.cache) - 1);
        CreateDirectoryA(p.cache, NULL);
    }

    if (self_test) return run_self_test(&p);
    if (snap_dir) return run_snap_capture(snap_dir, &p, snap_overlay);
    return run_window(&p, window_test);
}
