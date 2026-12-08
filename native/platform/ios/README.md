# Porting to iOS (iPhone / iPad)

Because `native/src/` is pure C11 and `native/shaders/*.metal` uses `MTLResourceStorageModeShared` and Apple-GPU-native `R32Float` reads, **all game code, CDLOD terrain, combat, peer multiplayer, Metal shaders, and audio DSP compile unchanged on iOS**.

## Ready-to-Build iOS Host (`hm_ios.m`)

`native/platform/ios/hm_ios.m` provides the UIKit + `MTKView` + `AVAudioSession` + `AudioQueue` + virtual multi-touch thumbstick + GameController host.

## Steps in Xcode

1. Create an **iOS App** target in Xcode (Objective-C or Swift with Objective-C bridging).
2. Add all `*.c` files in `native/src/` and `native/platform/ios/hm_ios.m` to **Compile Sources**, and add `native/src` to **Header Search Paths**.
3. Add `native/shaders/terrain.metal` and `native/shaders/bake_textures.metal` to **Compile Sources** (compiled automatically into `default.metallib`).
4. Add `slopes/g2.json`, `slopes/g2-threewaters.json`, and `figures/superhero-male.glb` to **Copy Bundle Resources**.
5. Link `Metal.framework`, `MetalKit.framework`, `AudioToolbox.framework`, `AVFoundation.framework`, and `GameController.framework`.
6. Present `HMIOSViewController` as the window's root view controller.
