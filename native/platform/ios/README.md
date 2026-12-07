# Porting to iOS (iPhone / iPad)

Because `native/src/` is pure C11 and `native/shaders/terrain.metal` uses `MTLResourceStorageModeShared` and Apple-GPU-native `R32Float` reads, **all game code, CDLOD selection, Metal pipelines, shaders, and audio DSP compile unchanged on iOS**.

## Steps in Xcode

1. Create an **iOS App** target in Xcode (Objective-C, SwiftUI/UIKit).
2. Add all files in `native/src/` (`hm_slice.c`, `hm_cdlod.c`, `hm_game.c`, `hm_audio.c`) and add `native/src` to **Header Search Paths**.
3. Add `native/shaders/terrain.metal` to the target's **Compile Sources** (Xcode compiles it into the app bundle's default `.metallib`, so replace `newLibraryWithSource:` with `[device newDefaultLibrary]`).
4. Add `slopes/g2.json` (or selected `w2-*.json` slices) to **Copy Bundle Resources**.
5. Link `Metal.framework`, `MetalKit.framework`, `AudioToolbox.framework`, and optionally `GameController.framework`.
6. Replace the AppKit `NSWindow`/`HMView` wrapper in `platform/macos/hm_macos.m` with a `UIViewController` hosting an `MTKView` + touch gesture recognizers (or a virtual thumbstick) feeding `hm_input`:
   - `HMMetalRenderer` and `hm_macos_audio_*` (`AudioQueue`) work identically on iOS (just add an `AVAudioSession` activation and pause/resume in `applicationWillResignActive` / `applicationDidBecomeActive`).
   - Recommended iPhone default: call `hm_game_set_lod_preset(&game, 0)` (`Low` or `Normal`) on smaller-RAM devices, exposing the same live `hm_game_adjust_lod()` slider in a touch menu.
