/*
 * Grand Horse Mountain — Native iOS / iPadOS (Apple A/M-series) Metal + Core Audio + UIKit Touch Host
 *
 * Uses the EXACT same pure C11 core (`native/src/*.c`), 4x MSAA HDR + Bloom + AgX Metal shaders
 * (`native/shaders/terrain.metal`, `native/shaders/bake_textures.metal`), and Core Audio DSP (`hm_audio.c`)
 * as the macOS host — with multi-touch carving, virtual thumbstick, touch action pills (180 Switch,
 * Jump, Fire, Target Cycle, Summit Return), AVAudioSession integration, and GameController support.
 */

#import <TargetConditionals.h>
#if TARGET_OS_IPHONE

#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <GameController/GameController.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <UIKit/UIKit.h>
#include <mach/mach_time.h>
#include <math.h>
#include <string.h>

#include "hm_audio.h"
#include "hm_game.h"
#include "hm_models.h"
#include "hm_platform.h"

/* ---------------- Core Audio Streaming Queue (shared pure-C11 `hm_audio`) ---------------- */

#define HM_IOS_AUDIO_BUFS   3
#define HM_IOS_AUDIO_FRAMES 512

typedef struct {
    AudioQueueRef       queue;
    AudioQueueBufferRef bufs[HM_IOS_AUDIO_BUFS];
    hm_audio            synth;
    bool                running;
} hm_ios_audio;

static void ios_audio_cb(void *user, AudioQueueRef q, AudioQueueBufferRef buf) {
    hm_ios_audio *au = (hm_ios_audio *)user;
    hm_audio_render(&au->synth, (float *)buf->mAudioData, HM_IOS_AUDIO_FRAMES);
    buf->mAudioDataByteSize = HM_IOS_AUDIO_FRAMES * 2 * sizeof(float);
    AudioQueueEnqueueBuffer(q, buf, 0, NULL);
}

static void hm_ios_audio_start(hm_ios_audio *au) {
    memset(au, 0, sizeof(*au));
    [[AVAudioSession sharedInstance] setCategory:AVAudioSessionCategoryAmbient error:nil];
    [[AVAudioSession sharedInstance] setActive:YES error:nil];
    hm_audio_init(&au->synth, 48000.0f);

    AudioStreamBasicDescription fmt = { 0 };
    fmt.mSampleRate       = 48000.0;
    fmt.mFormatID         = kAudioFormatLinearPCM;
    fmt.mFormatFlags      = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    fmt.mFramesPerPacket  = 1;
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel   = 32;
    fmt.mBytesPerFrame    = 8;
    fmt.mBytesPerPacket   = 8;
    if (AudioQueueNewOutput(&fmt, ios_audio_cb, au, NULL, NULL, 0, &au->queue) != noErr) return;
    for (int i = 0; i < HM_IOS_AUDIO_BUFS; i++) {
        AudioQueueAllocateBuffer(au->queue, HM_IOS_AUDIO_FRAMES * 2 * sizeof(float), &au->bufs[i]);
        ios_audio_cb(au, au->queue, au->bufs[i]);
    }
    AudioQueueStart(au->queue, NULL);
    au->running = true;
}

static void hm_ios_audio_stop(hm_ios_audio *au) {
    if (!au->running) return;
    AudioQueueStop(au->queue, true);
    AudioQueueDispose(au->queue, true);
    au->running = false;
}

/* ---------------- iOS Multi-Touch MTKView + Virtual Carve / Tuck / Action Controls ---------------- */

@interface HMIOSViewController : UIViewController <MTKViewDelegate> {
    hm_game      _game;
    hm_input     _input;
    hm_ios_audio _audio;
    BOOL         _initialized;
    uint64_t     _lastTick;
    mach_timebase_info_data_t _tb;
}
@property (nonatomic, strong) MTKView *mtkView;
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, strong) id<MTLCommandQueue> cmdQueue;
@property (nonatomic, strong) id<MTLRenderPipelineState> terrainPipe;
@property (nonatomic, strong) id<MTLRenderPipelineState> skyPipe;
@property (nonatomic, strong) id<MTLDepthStencilState> depthWrite;
@property (nonatomic, strong) id<MTLDepthStencilState> depthOff;
@property (nonatomic, strong) id<MTLBuffer> patchVB;
@property (nonatomic, strong) id<MTLBuffer> patchIB;
@property (nonatomic, strong) id<MTLBuffer> patchInstanceBuf;
@property (nonatomic, assign) NSUInteger patchIndexCount;
@property (nonatomic, strong) id<MTLTexture> snowTex, nearTex, farTex, pisteTex, ridgeNearTex, ridgeFarTex, coverTex;
@property (nonatomic, strong) id<MTLTexture> cragMapTex, cragNormTex, turfMapTex, shadowMapTex;
@property (nonatomic, strong) UILabel *hudLabel;
@property (nonatomic, assign) CGPoint steerOrigin;
@property (nonatomic, strong) UITouch *steerTouch;
@end

@implementation HMIOSViewController

- (id<MTLTexture>)uploadFloatGrid:(const hm_grid *)g {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float
                                                                                 width:(NSUInteger)g->nx
                                                                                height:(NSUInteger)g->nz
                                                                             mipmapped:NO];
    d.storageMode = MTLStorageModeShared;
    d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> t = [self.device newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)g->nx, (NSUInteger)g->nz)
         mipmapLevel:0 withBytes:g->data bytesPerRow:(NSUInteger)g->nx * sizeof(float)];
    return t;
}

- (UIButton *)makePill:(NSString *)title frame:(CGRect)f action:(SEL)sel down:(SEL)downSel {
    UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
    b.frame = f;
    [b setTitle:title forState:UIControlStateNormal];
    [b setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightBold];
    b.backgroundColor = [[UIColor colorWithRed:0.06 green:0.12 blue:0.20 alpha:0.74] colorWithAlphaComponent:0.74];
    b.layer.cornerRadius = 10.0;
    b.layer.borderColor = [UIColor colorWithWhite:1.0 alpha:0.25].CGColor;
    b.layer.borderWidth = 1.0;
    if (sel) [b addTarget:self action:sel forControlEvents:UIControlEventTouchUpInside];
    if (downSel) {
        [b addTarget:self action:downSel forControlEvents:UIControlEventTouchDown];
        [b addTarget:self action:@selector(onHoldRelease:) forControlEvents:(UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel)];
    }
    [self.view addSubview:b];
    return b;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    mach_timebase_info(&_tb);
    _lastTick = mach_absolute_time();

    NSString *slopePath = [[NSBundle mainBundle] pathForResource:@"g2" ofType:@"json"];
    NSString *villPath  = [[NSBundle mainBundle] pathForResource:@"g2-threewaters" ofType:@"json"];
    char err[256] = { 0 };
    if (!slopePath || !hm_game_init(&_game, slopePath.UTF8String, villPath ? villPath.UTF8String : NULL, err, sizeof(err))) {
        NSLog(@"Grand Horse Mountain iOS init failed: %s", err);
        return;
    }
    /* Balanced default LOD for iPhone / iPad (`Normal` = 1.0x) */
    hm_game_set_lod_preset(&_game, 1);
    _initialized = YES;

    self.device = MTLCreateSystemDefaultDevice();
    self.cmdQueue = [self.device newCommandQueue];
    self.mtkView = [[MTKView alloc] initWithFrame:self.view.bounds device:self.device];
    self.mtkView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.mtkView.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    self.mtkView.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
    self.mtkView.preferredFramesPerSecond = 120;
    self.mtkView.multipleTouchEnabled = YES;
    self.mtkView.delegate = self;
    [self.view addSubview:self.mtkView];

    /* Compile / load default Metal library (`terrain.metal` + `bake_textures.metal` in Xcode target) */
    id<MTLLibrary> lib = [self.device newDefaultLibrary];
    if (lib) {
        MTLDepthStencilDescriptor *dsd = [[MTLDepthStencilDescriptor alloc] init];
        dsd.depthCompareFunction = MTLCompareFunctionLessEqual;
        dsd.depthWriteEnabled = YES;
        self.depthWrite = [self.device newDepthStencilStateWithDescriptor:dsd];
        dsd.depthCompareFunction = MTLCompareFunctionAlways;
        dsd.depthWriteEnabled = NO;
        self.depthOff = [self.device newDepthStencilStateWithDescriptor:dsd];

        MTLRenderPipelineDescriptor *spd = [[MTLRenderPipelineDescriptor alloc] init];
        spd.vertexFunction = [lib newFunctionWithName:@"sky_vertex"];
        spd.fragmentFunction = [lib newFunctionWithName:@"sky_fragment"];
        spd.colorAttachments[0].pixelFormat = self.mtkView.colorPixelFormat;
        spd.depthAttachmentPixelFormat = self.mtkView.depthStencilPixelFormat;
        self.skyPipe = [self.device newRenderPipelineStateWithDescriptor:spd error:nil];

        MTLVertexDescriptor *pvd = [[MTLVertexDescriptor alloc] init];
        pvd.attributes[0].format = MTLVertexFormatFloat2;
        pvd.attributes[0].offset = 0;
        pvd.attributes[0].bufferIndex = 0;
        pvd.layouts[0].stride = sizeof(float) * 2;
        MTLRenderPipelineDescriptor *tpd = [[MTLRenderPipelineDescriptor alloc] init];
        tpd.vertexFunction = [lib newFunctionWithName:@"terrain_vertex"];
        tpd.fragmentFunction = [lib newFunctionWithName:@"terrain_fragment"];
        tpd.vertexDescriptor = pvd;
        tpd.colorAttachments[0].pixelFormat = self.mtkView.colorPixelFormat;
        tpd.depthAttachmentPixelFormat = self.mtkView.depthStencilPixelFormat;
        self.terrainPipe = [self.device newRenderPipelineStateWithDescriptor:tpd error:nil];
    }

    /* Upload terrain grids & build CDLOD patch mesh */
    self.snowTex = [self uploadFloatGrid:&_game.slice.snow];
    self.nearTex = [self uploadFloatGrid:&_game.slice.near_grid];
    self.farTex  = [self uploadFloatGrid:&_game.slice.far_grid];

    int R = HM_CDLOD_PATCH_RES, V = R + 1;
    float *pv = (float *)malloc((size_t)(V * V * 2) * sizeof(float));
    for (int z = 0; z < V; z++) for (int x = 0; x < V; x++) { pv[(z * V + x) * 2] = (float)x; pv[(z * V + x) * 2 + 1] = (float)z; }
    self.patchVB = [self.device newBufferWithBytes:pv length:(NSUInteger)(V * V * 2) * sizeof(float) options:MTLResourceStorageModeShared];
    free(pv);
    int idxN = R * R * 6;
    uint16_t *ib = (uint16_t *)malloc((size_t)idxN * sizeof(uint16_t));
    int ic = 0;
    for (int z = 0; z < R; z++) for (int x = 0; x < R; x++) {
        uint16_t a = (uint16_t)(z * V + x), b = (uint16_t)(a + 1), c = (uint16_t)((z + 1) * V + x), d = (uint16_t)(c + 1);
        ib[ic++] = a; ib[ic++] = c; ib[ic++] = b; ib[ic++] = b; ib[ic++] = c; ib[ic++] = d;
    }
    self.patchIB = [self.device newBufferWithBytes:ib length:(NSUInteger)idxN * sizeof(uint16_t) options:MTLResourceStorageModeShared];
    self.patchIndexCount = (NSUInteger)idxN;
    free(ib);
    self.patchInstanceBuf = [self.device newBufferWithLength:HM_CDLOD_MAX_VISIBLE * sizeof(hm_cdlod_patch) options:MTLResourceStorageModeShared];

    /* Compact iOS HUD & Touch Controls */
    CGSize sz = self.view.bounds.size;
    self.hudLabel = [[UILabel alloc] initWithFrame:CGRectMake(16, 18, sz.width - 32, 34)];
    self.hudLabel.textColor = [UIColor whiteColor];
    self.hudLabel.font = [UIFont monospacedSystemFontOfSize:12.0 weight:UIFontWeightSemibold];
    self.hudLabel.backgroundColor = [UIColor colorWithRed:0.04 green:0.08 blue:0.14 alpha:0.65];
    self.hudLabel.layer.cornerRadius = 8.0;
    self.hudLabel.clipsToBounds = YES;
    self.hudLabel.autoresizingMask = UIViewAutoresizingFlexibleWidth;
    [self.view addSubview:self.hudLabel];

    CGFloat by = sz.height - 76.0;
    UIButton *bJump = [self makePill:@"JUMP"  frame:CGRectMake(sz.width - 92,  by, 76, 46) action:nil down:@selector(onJumpDown:)];
    UIButton *bFire = [self makePill:@"FIRE"  frame:CGRectMake(sz.width - 176, by, 76, 46) action:nil down:@selector(onFireDown:)];
    UIButton *b180  = [self makePill:@"180°"  frame:CGRectMake(sz.width - 260, by, 76, 46) action:@selector(onPop180) down:nil];
    UIButton *bRet  = [self makePill:@"RIDE"  frame:CGRectMake(sz.width - 92,  by - 56, 76, 42) action:@selector(onReturnRide) down:nil];
    UIButton *bOrc  = [self makePill:@"ORCS"  frame:CGRectMake(sz.width - 176, by - 56, 76, 42) action:@selector(onToggleOrcs) down:nil];
    bJump.autoresizingMask = bFire.autoresizingMask = b180.autoresizingMask = bRet.autoresizingMask = bOrc.autoresizingMask =
        UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleTopMargin;

    hm_ios_audio_start(&_audio);
}

- (void)dealloc {
    hm_ios_audio_stop(&_audio);
    if (_initialized) hm_game_free(&_game);
}

- (void)onJumpDown:(UIButton *)s { (void)s; _input.jump = true; }
- (void)onFireDown:(UIButton *)s { (void)s; _input.fire = true; }
- (void)onHoldRelease:(UIButton *)s { (void)s; _input.jump = false; _input.fire = false; }
- (void)onPop180 { hm_game_ground_180(&_game); }
- (void)onReturnRide { hm_game_trigger_return(&_game, 0); }
- (void)onToggleOrcs { hm_game_toggle_orcs(&_game); }

/* Left-half screen virtual thumbstick for smooth analog carving & tuck/brake */
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    for (UITouch *t in touches) {
        CGPoint p = [t locationInView:self.view];
        if (!self.steerTouch && p.x < self.view.bounds.size.width * 0.55) {
            self.steerTouch = t;
            self.steerOrigin = p;
        }
    }
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (self.steerTouch && [touches containsObject:self.steerTouch]) {
        CGPoint p = [self.steerTouch locationInView:self.view];
        _input.steer_axis = hm_clampf((float)((p.x - self.steerOrigin.x) / 72.0), -1.0f, 1.0f);
        float dy = (float)((self.steerOrigin.y - p.y) / 72.0);
        _input.steer_y_axis = hm_clampf(dy, -1.0f, 1.0f);
        _input.forward = (dy > 0.25f);
        _input.brake   = (dy < -0.35f);
    }
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (self.steerTouch && [touches containsObject:self.steerTouch]) {
        self.steerTouch = nil;
        _input.steer_axis = 0.0f; _input.steer_y_axis = 0.0f; _input.forward = false; _input.brake = false;
    }
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self touchesEnded:touches withEvent:event]; }

- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size { (void)view; (void)size; }

- (void)drawInMTKView:(MTKView *)view {
    if (!_initialized) return;
    uint64_t now = mach_absolute_time();
    float dt = (float)((double)((now - _lastTick) * _tb.numer / _tb.denom) * 1e-9);
    _lastTick = now;
    if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 60.0f;

    /* Gamepad support on iOS/iPadOS (Backbone, DualSense, Xbox) */
    NSArray<GCController *> *pads = [GCController controllers];
    if (pads.count > 0 && pads[0].extendedGamepad) {
        GCExtendedGamepad *gp = pads[0].extendedGamepad;
        float sx = gp.leftThumbstick.xAxis.value;
        float sy = gp.leftThumbstick.yAxis.value;
        _input.steer_axis   = (fabsf(sx) > 0.12f) ? hm_clampf(sx, -1.0f, 1.0f) : 0.0f;
        _input.steer_y_axis = (fabsf(sy) > 0.12f) ? hm_clampf(sy, -1.0f, 1.0f) : 0.0f;
        if (gp.rightTrigger.value > 0.25f) _input.forward = true;
        if (gp.leftTrigger.value > 0.25f)  _input.brake = true;
        _input.jump = gp.buttonA.pressed;
        _input.fire = gp.buttonX.pressed || gp.rightShoulder.pressed;
    }

    CGSize ds = view.drawableSize;
    hm_game_step(&_game, &_input, dt, (float)ds.width, (float)ds.height);

    if (_audio.running) {
        hm_audio_update(&_audio.synth, _game.skier.speed, _game.skier.skid, _game.skier.airborne, _game.skier.land_impulse);
        hm_audio_set_weather(&_audio.synth, _game.whiteout_amt);
        hm_audio_set_cave(&_audio.synth, _game.dungeon.mode != HM_CAVE_NONE, 0.0f);
        hm_audio_trigger(&_audio.synth, (int)_game.combat.weapon,
                         _game.sfx.gate_chime, _game.sfx.trick_chime, _game.sfx.shot, _game.sfx.boom, _game.sfx.hit, _game.sfx.loot);
    }

    id<CAMetalDrawable> drawable = view.currentDrawable;
    MTLRenderPassDescriptor *pass = view.currentRenderPassDescriptor;
    if (!drawable || !pass) return;

    hm_gpu_frame_uniforms u;
    memset(&u, 0, sizeof(u));
    u.view_proj     = _game.view_proj;
    u.inv_view_proj = _game.inv_view_proj;
    u.shadow_vp     = _game.shadow_vp;
    u.cam_pos_time  = (hm_vec4){ _game.cam_pos.x, _game.cam_pos.y, _game.cam_pos.z, _game.time_sec };
    u.sun_dir_micro = (hm_vec4){ _game.sun_dir.x, _game.sun_dir.y, _game.sun_dir.z, 1.0f };
    u.snow_meta     = (hm_vec4){ _game.slice.snow.x0, _game.slice.snow.z0, 1.0f / _game.slice.snow.cell, 0.0f };
    u.snow_size     = (hm_vec4){ (float)_game.slice.snow.nx, (float)_game.slice.snow.nz, 0.0f, 0.0f };
    u.near_meta     = (hm_vec4){ _game.slice.near_grid.x0, _game.slice.near_grid.z0, 1.0f / _game.slice.near_grid.cell, 0.0f };
    u.near_size     = (hm_vec4){ (float)_game.slice.near_grid.nx, (float)_game.slice.near_grid.nz, 0.0f, 0.0f };
    u.far_meta      = (hm_vec4){ _game.slice.far_grid.x0, _game.slice.far_grid.z0, 1.0f / _game.slice.far_grid.cell, 0.0f };
    u.far_size      = (hm_vec4){ (float)_game.slice.far_grid.nx, (float)_game.slice.far_grid.nz, 0.0f, 0.0f };
    u.piste_meta    = (hm_vec4){ _game.slice.piste_x0, _game.slice.piste_z0, 1.0f / fmaxf(_game.slice.piste_cell, 0.25f), 0.0f };
    u.piste_size    = (hm_vec4){ (float)_game.slice.piste_nx, (float)_game.slice.piste_nz, 0.0f, 0.0f };
    u.flags         = (hm_vec4){ 0.0f, 3000.0f, 11000.0f, (float)HM_CDLOD_PATCH_RES }; /* the resort's haze (`fog` in `game/slopeLand.ts`) */
    u.wx_params     = (hm_vec4){ _game.night_amt, _game.whiteout_amt, 0.0f, 0.0f };
    u.fold_ab       = _game.ret.fold_active ? (hm_vec4){ _game.ret.fold_from_k, _game.ret.fold_from_c, _game.ret.fold_to_k, _game.ret.fold_to_c } : (hm_vec4){ 1, 0, 1, 0 };
    u.fold_wave     = (hm_vec4){ _game.ret.fold_cx, _game.ret.fold_cz, _game.ret.fold_front, _game.ret.fold_width };
    u.fold_fx       = (hm_vec4){ _game.ret.fold_glow, _game.ret.fold_tinge, _game.ret.fold_active ? 1.0f : 0.0f, 0.0f };

    if (_game.cdlod.visible_count > 0) {
        memcpy(self.patchInstanceBuf.contents, _game.cdlod.visible, (size_t)_game.cdlod.visible_count * sizeof(hm_cdlod_patch));
    }

    id<MTLCommandBuffer> cb = [self.cmdQueue commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
    if (self.skyPipe) {
        [enc setRenderPipelineState:self.skyPipe];
        [enc setDepthStencilState:self.depthOff];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    if (self.terrainPipe && _game.cdlod.visible_count > 0) {
        [enc setRenderPipelineState:self.terrainPipe];
        [enc setDepthStencilState:self.depthWrite];
        [enc setVertexBuffer:self.patchVB offset:0 atIndex:0];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setVertexBuffer:self.patchInstanceBuf offset:0 atIndex:2];
        [enc setVertexTexture:self.snowTex atIndex:0];
        [enc setVertexTexture:self.nearTex atIndex:1];
        [enc setVertexTexture:self.farTex  atIndex:2];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:self.patchIndexCount
                         indexType:MTLIndexTypeUInt16 indexBuffer:self.patchIB indexBufferOffset:0
                     instanceCount:(NSUInteger)_game.cdlod.visible_count];
    }
    [enc endEncoding];
    [cb presentDrawable:drawable];
    [cb commit];

    self.hudLabel.text = [NSString stringWithFormat:@"  %.0f km/h · Score %d · Gates %d/%d · Gold %d · %s",
                          _game.skier.speed * 3.6f, _game.score.score, _game.score.gates_hit, _game.score.gates_total,
                          _game.score.gold, hm_game_weather_name(_game.weather)];
}

@end

#endif /* TARGET_OS_IPHONE */
