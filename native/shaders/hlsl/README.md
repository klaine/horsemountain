# Direct3D 11 shaders (Windows)

These are the Metal shaders in `native/shaders/` (`terrain.metal`, `bake_textures.metal`) translated into HLSL for
shader model 5.0, for the Windows host (`native/platform/windows/hm_windows.c`). They are kept function for function
and line for line with the Metal, with the Metal's names, so that a change made to one can be carried to the other.
The host compiles them when it starts (`D3DCompileFromFile`, from `d3dcompiler_47.dll`, which every Windows 10 and 11
has) and keeps what it compiled in a cache beside the program, so only the first start pays for it.

| File | Metal it comes from |
|---|---|
| `hm_common.hlsli` | `terrain.metal` up to `terrainDisplaceDelta`: the uniforms, instance records, vertex layouts, noise, shadow, height and fog helpers, and `PropOut` |
| `hm_terrain.hlsl` | `terrain_shadow_vertex`, `terrain_vertex`, `terrain_fragment` |
| `hm_world.hlsl` | lake ice, sky, trees, kickers, boulders, poles, the static world |
| `hm_actors.hlsl` | `prop_fragment`, the skinned skier, ghost, foes, dynamic props |
| `hm_fx.hlsl` | orbs, ski tracks, particles, and the post passes (TAA, bloom, tone mapping, FXAA) |
| `hm_bake.hlsl` | `bake_textures.metal`: the crag, bark, turf and conifer atlas bakes |
| `hm_ui.hlsl` | none: the Windows overlay's own shader (the macOS host draws its overlay with AppKit) |

## Rules of the translation

- **Matrices.** `#pragma pack_matrix(row_major)` makes every matrix the transpose of its Metal twin (the C side
  writes column-major `hm_mat4`s; a matrix built in a shader from vectors takes rows where Metal takes columns).
  So Metal's `A * B`, with either a matrix, is always `mul(B, A)`: `u.viewProj * float4(p, 1)` is
  `mul(float4(p, 1), u.viewProj)`, and `rot * p` is `mul(p, rot)`. Constructors keep their arguments,
  `M[i]` is the same column in both, `transpose` and `(float3x3)M` mean the same.
- **Uniforms** are globals, by kind, whatever `[[buffer(n)]]` Metal gave them: `u` (`FrameUniforms`, `b0`),
  `su` (`SkierUniforms`, `b1`), `pu` (`PostUniforms`, `b2`), `bones[32]` (`b3`), `bakeKind` (`b4`). A helper that
  took `constant FrameUniforms &u` takes `FrameUniforms fu` (passed `u`): `applyAlpineFog(lit, P, u)`,
  `browserLightOf(u)`, `maybeToneMap(lit, u)`.
- **Instance buffers** (`const device T *name [[buffer(2)]]`) are the `StructuredBuffer`s in `hm_common.hlsli`,
  each kind at a register of its own (`t16`..`t23`), and are read at `name[instBase + iid]`: Metal binds them
  at an offset, and D3D11's `SV_InstanceID` does not count where a draw's instances begin, so the host says it.
- **Textures** keep their Metal index as their register (`[[texture(7)]]` is `t7`). The globals in
  `hm_common.hlsli` carry the Metal names; several names may share one register, as long as one shader uses
  one of them. `tex.read(uint2)` is `HM_READ(tex, uint2)`; `depth2d` is `Texture2D<float>` and
  `sample_compare` is `SampleCmpLevelZero(sCmp, ...)`; `get_width()` is `GetDimensions`.
- **Samplers** are Metal's `constexpr sampler`s, made by the host: `sLin` (`s0`, linear, clamp, no mips),
  `sWrap` (`s1`, trilinear, repeat), `sWrapAniso` (`s2`, as `sWrap` with anisotropy 4), `sClampMip` (`s3`,
  trilinear, clamp), `sClampAniso` (`s4`, as `sClampMip` with anisotropy 4), `sCmp` (`s5`, less-or-equal compare).
  A `sample` inside a loop that is not unrolled is a `SampleLevel` or `SampleGrad`, with the level or gradients
  the loop's own sample would have had.
- **Vertex attributes** `[[attribute(n)]]` are the semantic `ATTRn`; a stage's outputs after `SV_Position` are
  `TEXCOORD0`, `TEXCOORD1`, ... in the order of the Metal struct; `[[flat]]` is `nointerpolation`;
  `[[vertex_id]]`, `[[instance_id]]`, `[[front_facing]]` are `SV_VertexID`, `SV_InstanceID`, `SV_IsFrontFace`.
- **Language.** `mix` is `lerp`, `fract` is `frac`, `dfdx`/`dfdy` are `ddx`/`ddy`, `discard_fragment()` is
  `discard`, `select(a, b, c)` is `c ? b : a`, `as_type<T>` is `asuint`/`asfloat`, `thread T &x` is
  `inout T x`. A one-number vector, `float3(0.0f)`, is `(float3)0.0f`. A constant array is `static const`.
  `in` and `out` are keywords, so a stage's structs are named `IN`/`OUT` (or `input`/`output`). A lambda is a
  function of its own, given what it captured.
- **`?:` evaluates both arms** in FXC, side effects and all: a Metal `?:` whose arms write (an `inout`
  argument) is an `if` here, or the second arm's write always wins.
  `isnan` is redefined in `hm_common.hlsli` to look at the bits, since the heightmaps mark land outside a slice
  with NaN and FXC otherwise assumes there are none.
