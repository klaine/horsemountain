# Grand Horse Mountain — Native C11 + Metal (Apple Silicon) and Direct3D 11 (Windows x86-64)

A native C11 vertical slice of **Grand Horse Mountain**: `arm64` + Metal for Apple Silicon Macs (M1–M4+), with a clean platform boundary ready for iOS, and `x86-64` + Direct3D 11 for Windows 10 and 11 (see [Windows](#windows-x86-64)).

## Architecture

- **`src/` (100% pure C11, shared between macOS, iOS & Windows)**
  - `hm_slice.c/.h`: Zero-dependency JSON + Base64 + RLE span decoder that reads the exact `slopes/g2.json` and `slopes/w2-*.json` slices used by the web game (`snow` 1 m, `near` 4 m, `far` 16 m, `cover`, `run`, and `branches`), and bakes a `near`-resolution piste grooming mask.
  - `hm_cdlod.c/.h`: Continuous Distance-Dependent LOD (CDLOD) quadtree with tight 3D frustum culling and sub-millisecond per-frame patch selection.
  - `hm_game.c/.h`: Downhill skiing physics, multi-piste switching, camera modes, and live Terrain LOD controls.
  - `hm_audio.c/.h`: Pure C11 procedural alpine audio synthesizer (ski hiss, edge carve, wind rush, landing thump).
- **`shaders/terrain.metal` (shared Metal shaders for macOS & iOS)**
  - Uploads `snow` (1 m), `near` (4 m), and `far` (16 m) heightmaps once as `R32Float` GPU textures (`MTLResourceStorageModeShared`).
  - Draws the entire mountain range in a **single instanced draw call** using 32×32-quad CDLOD patches with **smooth crack-free GPU vertex morphing** (1 m → 2 m → 4 m → 8 m → 16 m+, zero skirts, zero CPU mesh rebuilding).
  - Live-togglable GPU procedural FBM micro-displacement, snow/rock PBR shading, groomed corduroy piste lines, alpine fog, and LOD ring heat-map mode.
- **`platform/macos/hm_macos.m`**
  - Thin AppKit + `MTKView` (120 FPS ProMotion) + Core Audio (`AudioQueue`) host with Retina HUD overlay and `--self-test` headless GPU verification.
- **`platform/ios/README.md`**
  - Guide for dropping `src/` and `shaders/terrain.metal` into an iOS `UIKit` + `MTKView` Xcode target.
- **`platform/windows/` + `shaders/hlsl/`**
  - Win32 + Direct3D 11 + WASAPI + XInput host, with the Metal shaders translated to HLSL (see [Windows](#windows-x86-64)).

## Build & Run

```bash
cd native
make          # builds ./horsemountain for arm64 Apple Silicon
make test     # runs headless Metal GPU + CDLOD self-test on ../slopes/g2.json
make run      # launches interactive 120 FPS Metal window on Grand Horse Mountain
```

You can also pass any slope file directly:

```bash
./horsemountain ../slopes/w2-8.json
```

## Controls

| Key | Action |
|---|---|
| `W`/`S` or `Up`/`Down` | Tuck / Brake (and Frontflip / Backflip in air!) |
| `A`/`D` or `Left`/`Right` | Carve left / right (and 360° / 720° spins in air!) |
| `Shift` | Hard brake (or fast fly in Free-Fly camera) |
| `Space` | Jump off terrain/kickers (or melee strike inside dungeons) |
| `Q` | Hold in air for Grab tricks (or descend in Free-Fly) |
| `Z` or Left Click | Fire active weapon (`Tommy Gun`, `Frost Crossbow`, `Dragon Flamer`, `Avalanche Rocket`, `Runed Greatsword`) |
| `B` / `Tab` / `O` | Switch weapon / Cycle locked target / Toggle Orc Hunt |
| `K` | Cycle mount (`Horse & Rider` → `Skier` → `Horse`) |
| `X` | Cycle weather & hour (`Clear Sun` → `Snowfall` → `Whiteout` → `Aurora Night` with headlamp & stars → `Evening Sun`, low and gold) |
| `E` | Interact (Threewaters Inn, Smithy, Trader, Church, Lift Rack, Lake Lodge Ice Fishing, Cave Mouth, Treasure Chest) |
| `T` | Toggle On-Foot walking / Skis |
| `Y` | Enter / exit mid-run Mountain Cave Dungeon & Ice Escape Tunnel |
| `V` | Jump to Threewaters village & frozen tarn |
| `J` | Summon the **Frost King** Season Finale boss |
| `I` | Toggle live top-right Minimap |
| `1` – `7` / `[` `]` | Live sub-metre Terrain LOD preset (`Low`..`Sub-Metre+`) & smooth scale |
| `U` | Toggle Material Fidelity (`Ultra+`: 32-step POM / 8-step cleft shadows / 16-tap Poisson PCF vs `Standard`) |
| `H` / `N` / `G` / `L` / `F` | Toggle Shadows / Snow+Clouds / GPU Micro / CDLOD Rings / Wireframe |
| `C` / `P` / `R` / `M` | Camera (`Behind`/`High`/`Free-Fly`) / Next Piste / Restart / Mute |
| Gamepad | Plug-and-play Xbox / PlayStation / MFi controller via `GameController.framework` |

## Windows (x86-64)

The same game for Windows 10 and 11 on x86-64: the C11 core in `src/` unchanged, with a Win32 host drawing it through
Direct3D 11 (feature level 11_0, which any graphics card from the last decade has; with none, Windows' own software
rasteriser, WARP, stands in).

- **`platform/windows/hm_windows.c`**: the window (per-monitor DPI aware, F11 or Alt+Enter for borderless full screen),
  the macOS host's keys and mouse, an Xbox-style gamepad through XInput, the procedural audio through WASAPI, and the
  same `--self-test` and `--snap <dir>` (`--snap-hud` adds the overlay) as the macOS host. `--window-test <dir>` runs
  the real window for a few frames, opens the menu, clicks its Graphics tab and opens the map, and saves each frame.
- **`platform/windows/hm_win_render.c`**: the macOS host's Metal renderer pass for pass in Direct3D 11 — the 2048²
  sun shadow map, the 4x/2x MSAA HDR scene, TAA, half-resolution bloom, ACES/AgX/Neutral tone mapping with FXAA, the
  browser's grade and sRGB output, the GPU bake of the crag, bark, turf and conifer textures, and the live anti-aliasing switch.
- **`platform/windows/hm_win_ui.c`**: the AppKit overlay (HUD, banner, prompt, callouts, minimap, ink resort map,
  resort menu with its graphics tab, pack, finish sheet) laid out in the same points and drawn by Direct3D, its text
  rasterised by GDI.
- **`src/hm_scene.c`**: the scene's CPU-built geometry (village, lake, kickers, caves, dungeon, conifer prototypes),
  taken from the macOS host into plain C so a host can share it. The macOS host still keeps its own copy.
- **`shaders/hlsl/`**: `terrain.metal` and `bake_textures.metal` translated to HLSL function for function, compiled by
  the program when it starts (`d3dcompiler_47.dll`, part of Windows) and kept for the next start; its
  [README](shaders/hlsl/README.md) gives the rules of the translation, so a change to the Metal can be carried over.

It builds with [Zig](https://ziglang.org)'s C compiler (`winget install zig.zig`), clang with the MinGW headers; MSVC's
`cl` cannot, as the procgen core uses GNU statement expressions. From PowerShell:

```powershell
cd native
.\build-windows.ps1          # builds .\horsemountain.exe
.\build-windows.ps1 test     # headless Direct3D self-test
.\build-windows.ps1 run      # opens the game on Grand Horse Mountain
.\build-windows.ps1 snap     # renders the parity snapshots into build\snap
```

From macOS or Linux with Zig installed, `make windows` cross-compiles the same `horsemountain.exe` (CI does this on
every push). Building needs [Node](https://nodejs.org) too: `tools/pack.mjs` deflates the land, the village, the rider's
figure and the shaders, and they are built into the program (`platform/windows/hm_win_baked.c`, read by `src/hm_files.c`),
so `horsemountain.exe` is the whole game and runs from anywhere by itself. The first start compiles the shaders (a few
seconds), later ones load them from `%LOCALAPPDATA%\Grand Horse Mountain\shadercache`. `--loose` reads the repository's own
`slopes/`, `figures/` and `native/shaders/hlsl/` instead (found above the program or the working directory), to try a change to
them without building again; another land can be given by its path, as `horsemountain.exe ..\slopes\w2-8.json`.

On Windows the keys are the macOS host's, plus F11 / Alt+Enter for full screen; the gamepad's left stick steers,
the right trigger tucks, the left trigger brakes, A jumps, X or the right shoulder fires and Y interacts.
