# Grand Horse Mountain — Native C11 + Metal (Apple Silicon)

A native `arm64` C11 + Metal vertical slice of **Grand Horse Mountain**, designed for Apple Silicon Macs (M1–M4+) with a clean platform boundary ready for iOS.

## Architecture

- **`src/` (100% pure C11, shared between macOS & iOS)**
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
| `X` | Cycle weather & hour (`Clear Sun` → `Snowfall` → `Whiteout` → `Aurora Night` with headlamp & stars!) |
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
