/**
 * The woods drawn simply, for a phone or with *Plain* snow (asked, with a picture from one, of Lyngen: "here you can see the weird trees
 * on my mobile. theres a stupid high amount of them visible and the performance is bad"). They had been cones in two heaps, two hundred
 * thousand of them drawn every frame whichever way was looked, half of them casting shadows. The same trees now stand here as in the
 * detailed woods (`treesIn` in `slopeTrees.ts`: Lyngen's birches and alders, conifers in stands), drawn three ways:
 *
 * - about the eye, `NEAR` metres: one of a few trees grown once (`growTreeWasm`), turned and scaled, the only ones casting shadows;
 * - past that, one sheet to a tree with that same tree pictured on it, from the side it is seen from (`picturesOf`), turned to the eye, in blocks drawn only where they are in view, and fewer
 *   and a little larger the further off (`shareAt`);
 * - and from `ENDS` on none, the woods being painted on the land there (`woodsPaint`).
 *
 * All of it with one picture and two materials. Browser only: the native game has no such look.
 */
import {
  BufferAttribute, BufferGeometry, CanvasTexture, DataTexture, DoubleSide, DynamicDrawUsage, Group, InstancedBufferAttribute, InstancedBufferGeometry, InstancedMesh, LinearFilter,
  Color, LinearMipmapLinearFilter, Matrix4, Mesh, NoColorSpace, OrthographicCamera, Quaternion, RepeatWrapping, RGBAFormat, Scene, Sphere, SRGBColorSpace, type Texture, Vector3,
} from 'three';
import { MeshBasicNodeMaterial, MeshLambertNodeMaterial, RenderTarget, type WebGPURenderer } from 'three/webgpu';
import { atan, attribute, dot, float, floor, Fn, fract, fwidth, max, mix, mod, normalize, positionGeometry, positionLocal, positionPrevious, sin, smoothstep, step, texture, transformNormalToView, uniform, uniformArray, uv, varying, vec2, vec3 } from 'three/tsl';
import { giveWay } from '../src/render/giving';
import { Rng } from '../src/core/rng';
import { growTreeWasm, HM_PROC_CARD_FLOATS, HM_PROC_VERT_FLOATS } from '../src/procgen/wasm';
import { paintCards } from '../src/render/vegetation';
import { bareOf, treesIn, woodDepth, type Woods, type WoodsGround, type WorldTree } from './slopeTrees';

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;

/**
 * To where the trees grown stand, each its own way between the two; how far those cast their shadows; and how large the blocks of the painted
 * ones are, metres. (Asked, with a picture from an iPad, of a wood seen from the helicopter: "Here the tree pop in happens way too close". It
 * had been 38 to 58 metres.)
 */
const NEAR = [75, 110], CASTS = 58, BLOCK = 256;
// (`?whole=20`: from where on they are pictured, metres, to look at the same tree both ways, as in the detailed woods.)
{ const w = typeof location === 'undefined' ? 0 : Number(new URLSearchParams(location.search).get('whole')); if (w > 0) { NEAR[0] = w; NEAR[1] = w * 1.4; } }
/** From where to where fewer are drawn, and how many of them at the end of it; and, where the land has its woods painted on it, from where to where they go. */
const THIN = [220, 900] as const, LEAST = 0.3, ENDS = [2000, 2600] as const;
/**
 * And past the land about the run, how far on they stand, metres, and what share of a wood's: with none there, the woods ended along that
 * land's edge, and what lay past it was one grey (asked, with a picture: "the same white snow is not applied all the way").
 */
const ON = 1400, ON_SHARE = 0.36;
/** Where the painted woods come in on the land, metres off: under the last of the trees, so that none is seen to go. */
export const WOODS_PAINTED = [900, 2300] as const;

/** Woods from far off, as painted on the land: each tree a dark spot on the snow between (its red, how much of a point is tree), `SPOTS` metres to the picture. */
export const SPOTS = 230;
export function treeSpots(): Texture {
  const n = 512, c = document.createElement('canvas'), ctx = c.getContext('2d')!, rng = new Rng('spots');
  c.width = c.height = n;
  ctx.fillStyle = '#000'; ctx.fillRect(0, 0, n, n);
  for (let k = 0; k < 950; k++) {
    const x = rng.range(0, n), y = rng.range(0, n), r = rng.range(3, 6.5);
    ctx.fillStyle = `rgba(255,255,255,${rng.range(0.6, 1)})`;
    // (Over its edges too, so that the next picture goes on from it.)
    for (const dx of [-n, 0, n]) for (const dy of [-n, 0, n]) { ctx.beginPath(); ctx.arc(x + dx, y + dy, r, 0, Math.PI * 2); ctx.fill(); }
  }
  const t = new CanvasTexture(c);
  t.wrapS = t.wrapT = RepeatWrapping; t.anisotropy = 4;
  return t;
}

/** The one picture: four firs, three birches and a plain white patch (for the wood), a spray of twigs and one of needles. */
const ATLAS = 1024, CELL = 256;
let atlas: Texture | null = null;
function atlasOf(): Texture {
  if (atlas) return atlas;
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = ATLAS;
  const ctx = canvas.getContext('2d', { willReadFrequently: true })!;
  const put = (kind: 'fir' | 'birch' | 'twig' | 'needle', seed: number, x: number, y: number, size: number) => {
    const t = paintCards(kind, seed);
    ctx.drawImage(t.image as HTMLCanvasElement, x, y, size, size);
    t.dispose();
  };
  for (let k = 0; k < 4; k++) put('fir', k + 1, k * CELL, 0, CELL);
  for (let k = 0; k < 3; k++) put('birch', k + 1, k * CELL, CELL, CELL);
  ctx.fillStyle = '#fff'; ctx.fillRect(3 * CELL, CELL, CELL, CELL);
  put('twig', 1, 0, 2 * CELL, 2 * CELL); put('needle', 1, 2 * CELL, 2 * CELL, 2 * CELL);
  const px = ctx.getImageData(0, 0, ATLAS, ATLAS).data, out = new Uint8Array(px.length), at = (i: number, j: number) => (j * ATLAS + i) * 4;
  const soft = (a: number, b: number, v: number) => { const t = Math.min(1, Math.max(0, (v - a) / (b - a))); return t * t * (3 - 2 * t); };
  for (let j = 0; j < ATLAS; j++) for (let i = 0; i < ATLAS; i++) {
    const k = at(i, j), g = px[k] / 255;
    // (The conifers are painted light and dark only: dark is needles, light is snow.)
    if (j < CELL || (j >= 2 * CELL && i >= 2 * CELL)) {
      const snow = soft(0.6, 0.8, g), n = 0.55 + g * 1.1;
      out[k] = (66 * n) * (1 - snow) + 236 * g * snow; out[k + 1] = (88 * n) * (1 - snow) + 242 * g * snow; out[k + 2] = (77 * n) * (1 - snow) + 250 * g * snow;
    } else {
      // (The birches are painted in the browns of their bark, for the detailed woods' own light; in this one they came out orange.)
      const m = 0.3 * px[k] + 0.59 * px[k + 1] + 0.11 * px[k + 2];
      out[k] = m + (px[k] - m) * 0.2; out[k + 1] = m + (px[k + 1] - m) * 0.2; out[k + 2] = Math.min(255, m * 1.02 + (px[k + 2] - m) * 0.2);
    }
    out[k + 3] = px[k + 3];
  }
  // (What is clear has the picture's own middling colour, not black: drawn small, the two are mixed, and the trees had dark edges.)
  for (const [x, y, s] of [...[0, 1, 2, 3].flatMap((c) => [[c * CELL, 0, CELL], [c * CELL, CELL, CELL]]), [0, 512, 512], [512, 512, 512]]) {
    const sum = [0, 0, 0]; let all = 0;
    for (let j = y; j < y + s; j++) for (let i = x; i < x + s; i++) { const k = at(i, j); if (out[k + 3] > 128) { for (let c = 0; c < 3; c++) sum[c] += out[k + c]; all++; } }
    for (let j = y; j < y + s; j++) for (let i = x; i < x + s; i++) { const k = at(i, j); if (out[k + 3] < 40) for (let c = 0; c < 3; c++) out[k + c] = sum[c] / Math.max(1, all); }
  }
  const t = new DataTexture(out, ATLAS, ATLAS, RGBAFormat);
  t.colorSpace = SRGBColorSpace; t.generateMipmaps = true; t.minFilter = LinearMipmapLinearFilter; t.magFilter = LinearFilter; t.anisotropy = 2;
  t.needsUpdate = true;
  return (atlas = t);
}

/** The trees grown, once for every land: each kind's few, a metre tall, and which of them a tree is by its own number. */
const GROWN: { kind: WorldTree['kind']; tall: number; seed: number }[] = [
  { kind: 'birch', tall: 7, seed: 11 }, { kind: 'birch', tall: 8, seed: 23 }, { kind: 'birch', tall: 6, seed: 37 },
  { kind: 'alder', tall: 8, seed: 41 }, { kind: 'spruce', tall: 11, seed: 53 }, { kind: 'spruce', tall: 12, seed: 67 }, { kind: 'pine', tall: 12, seed: 71 },
  { kind: 'aspen', tall: 12, seed: 83 }, { kind: 'rowan', tall: 7, seed: 97 }, { kind: 'willow', tall: 4, seed: 101 },
  { kind: 'oak', tall: 12, seed: 113 }, { kind: 'beech', tall: 16, seed: 127 },
];
const grownAs = (t: WorldTree) => (t.kind === 'birch' ? Math.floor(t.own * 2.999) : t.kind === 'alder' ? 3 : t.kind === 'spruce' ? 4 + Math.floor(t.own * 1.999) : t.kind === 'pine' ? 6 : t.kind === 'aspen' ? 7 : t.kind === 'rowan' ? 8 : t.kind === 'oak' ? 10 : t.kind === 'beech' ? 11 : 9);
/** How light one tree is beside the next, by its own number: the same grown and pictured. */
function tone(own: number): number;
function tone(own: N): N;
function tone(own: N): N { return typeof own === 'number' ? own * 0.25 + 0.85 : own.mul(0.25).add(0.85); }
/** The bark of those that are not birch, white in the light. */
const BARKS: Partial<Record<WorldTree['kind'], number[]>> = { alder: [0.2, 0.18, 0.17], aspen: [0.3, 0.33, 0.26], rowan: [0.24, 0.21, 0.19], willow: [0.24, 0.21, 0.16], oak: [0.19, 0.165, 0.14], beech: [0.29, 0.29, 0.28] };
let shapes: BufferGeometry[] | null = null;
function shapesOf(): BufferGeometry[] {
  return (shapes ??= GROWN.map((g) => {
    const res = growTreeWasm(g.seed, g.kind, 0, 0, 0, g.tall, 0.18, 0.5, 0.25, true), bare = bareOf(g.kind);
    const pos: number[] = [], nor: number[] = [], col: number[] = [], uvs: number[] = [], k1 = 1 / g.tall;
    const bark = bare ? (BARKS[g.kind] ?? [0.4, 0.385, 0.38]) : [0.12, 0.085, 0.065];
    // (A pine's twigs under some four centimetres are left out, hidden in its needles: two thirds of its wood, and it eight times any other tree's work.)
    const edge = (i: number, j: number) => { const a = i * HM_PROC_VERT_FLOATS, b = j * HM_PROC_VERT_FLOATS, w = res.wood; return Math.hypot(w[a] - w[b], w[a + 1] - w[b + 1], w[a + 2] - w[b + 2]); };
    const twig = (i: number) => { const k = i - (i % 3); return Math.min(edge(k, k + 1), edge(k + 1, k + 2), edge(k + 2, k)) < 0.035; };
    for (let i = 0; i < res.woodCount; i++) {
      if (g.kind === 'pine' && twig(i)) continue;
      const o = i * HM_PROC_VERT_FLOATS, w = res.wood, up = Math.max(0, w[o + 4]), snow = up > 0.45 ? 0.8 : 0;
      pos.push(w[o] * k1, w[o + 1] * k1, w[o + 2] * k1); nor.push(w[o + 3], w[o + 4], w[o + 5]);
      for (const c of bark) col.push(c + (0.82 - c) * snow);
      uvs.push(3.5 * CELL / ATLAS, 1.5 * CELL / ATLAS);
    }
    const m = new Matrix4(), p = new Vector3(), n = new Vector3(), u0 = bare ? 0 : 0.5;
    for (let i = 0; i < res.cardCount; i++) {
      const o = i * HM_PROC_CARD_FLOATS, cv = res.cards;
      m.fromArray(cv, o);
      for (const [a, b] of [[-0.5, -0.5], [0.5, -0.5], [0.5, 0.5], [-0.5, -0.5], [0.5, 0.5], [-0.5, 0.5]]) {
        p.set(a, b, 0).applyMatrix4(m);
        // (Lit as parts of one crown, about its middle.)
        n.set(p.x - cv[o + 16], (p.y - g.tall * 0.45) * 0.5 + 0.35 * g.tall, p.z - cv[o + 18]).normalize();
        pos.push(p.x * k1, p.y * k1, p.z * k1); nor.push(n.x, n.y, n.z);
        const t = 0.85 + 0.3 * ((i * 0.618) % 1), tint = g.kind !== 'alder' && bare ? bare.twigs.map((c) => 0.95 * c) : bare ? bare.twigs : [t, t, t];
        col.push(tint[0], tint[1], tint[2]);
        uvs.push(u0 + (a + 0.5) * 0.5, 0.5 + (0.5 - b) * 0.5);
      }
    }
    const geo = new BufferGeometry();
    geo.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3)); geo.setAttribute('normal', new BufferAttribute(new Float32Array(nor), 3));
    geo.setAttribute('color', new BufferAttribute(new Float32Array(col), 3)); geo.setAttribute('uv', new BufferAttribute(new Float32Array(uvs), 2));
    geo.computeBoundingSphere();
    return geo;
  }));
}

/**
 * Pictures of the grown trees themselves, each from `VIEWS` sides over half a turn (from behind, a tree's outline is the same the other way
 * about), for the sheets further off: taken once, by the graphics card, as the woods are first laid. (Asked: "the tree models pop in
 * annoyingly close and in radically changing the shape currently when detail increases": the sheets had had painted trees of their own on
 * them, whichever tree was to stand there.) Their colours are kept as square roots, eight bits being few for dark bark.
 */
const VIEWS = 8, PICTURE = [128, 224] as const;
let pictures: { map: Texture; wide: number[]; high: number[] } | null = null, painter: WebGPURenderer | null = null;
/** What the pictures are taken with: told once, as the game opens. */
export const paintTreesWith = (r: WebGPURenderer): void => { painter = r; };
function picturesOf(): NonNullable<typeof pictures> {
  if (pictures) return pictures;
  const all = shapesOf(), rows = all.length, scene = new Scene(), wide: number[] = [], high: number[] = [], map = atlasOf();
  const m = new MeshBasicNodeMaterial({ side: DoubleSide }), t: N = texture(map, uv());
  m.colorNode = t.rgb.mul(attribute('color', 'vec3')).max(0).sqrt(); m.opacityNode = t.a.mul(step(0, positionGeometry.y)); m.alphaTestNode = float(0.3);
  all.forEach((geo, k) => {
    const p = geo.getAttribute('position'); let r = 0, top = 0;
    for (let i = 0; i < p.count; i++) { r = Math.max(r, Math.hypot(p.getX(i), p.getZ(i))); top = Math.max(top, p.getY(i)); }
    // (A little air about each, that none runs into its neighbour when it is drawn small.)
    wide.push(r * 2.1); high.push(top * 1.04);
    for (let v = 0; v < VIEWS; v++) {
      const one = new Mesh(geo, m), stand = new Group();
      one.rotation.y = -(v / VIEWS) * Math.PI; one.frustumCulled = false;
      stand.add(one); stand.scale.set(1 / wide[k], 1 / high[k], 1 / wide[k]); stand.position.set(v + 0.5, rows - 1 - k, 0);
      scene.add(stand);
    }
  });
  const rt = new RenderTarget(VIEWS * PICTURE[0], rows * PICTURE[1], { format: RGBAFormat, colorSpace: NoColorSpace, generateMipmaps: true, minFilter: LinearMipmapLinearFilter, magFilter: LinearFilter, depthBuffer: true });
  rt.texture.anisotropy = 2;
  const r = painter!, was = r.getRenderTarget(), mrt = r.getMRT(), clear = r.getClearColor(new Color() as never) as unknown as Color, had = clear.clone(), a = r.getClearAlpha();
  const cam = new OrthographicCamera(0, VIEWS, rows, 0, 0.1, 10); cam.position.z = 5;
  // (What is clear has a middling colour of theirs: drawn small, the two are mixed.)
  r.setMRT(null); r.setRenderTarget(rt); r.setClearColor(new Color(0.5, 0.49, 0.48), 0); r.clear(); r.render(scene, cam);
  r.setRenderTarget(was); r.setMRT(mrt); r.setClearColor(had, a);
  m.dispose();
  return (pictures = { map: rt.texture, wide, high });
}

/** The woods of the land about a run, drawn simply; `painted`, whether the land has its woods painted on it far off. */
export function plainWoods(g: WoodsGround, painted: boolean): Woods {
  const cv = g.cover, group = new Group(), [x0, z0, x1, z1] = g.box, buried = g.buried ?? 0;
  group.name = 'woods';
  const past = g.coverPast, depthIn = woodDepth(cv.data, cv.nx, cv.nz, cv.x0, cv.z0, cv.cell), depthPast = past && woodDepth(past.data, past.nx, past.nz, past.x0, past.z0, past.cell);
  const depth = (x: number, z: number) => (depthPast && (x < cv.x0 || z < cv.z0 || x > cv.x0 + (cv.nx - 1) * cv.cell || z > cv.z0 + (cv.nz - 1) * cv.cell) ? depthPast : depthIn)(x, z);
  const chance = (x: number, z: number) => { const s = Math.sin(x * 12.9898 + z * 78.233) * 43758.5453; return s - Math.floor(s); };
  const all = treesIn(x0, z0, Math.max(x1 - x0, z1 - z0) + 1, g, depth, g.box);
  // (Those further on, where the ground does not come and go in tiles that bring their own, `plant`; never come to: only to be seen, so the most of them are passed over before anything is asked of the ground.)
  const beyond = !painted || g.roams ? [] : (() => {
    const box: [number, number, number, number] = [Math.max(x0 - ON, cv.x0), Math.max(z0 - ON, cv.z0), Math.min(x1 + ON, cv.x0 + (cv.nx - 1) * cv.cell), Math.min(z1 + ON, cv.z0 + (cv.nz - 1) * cv.cell)];
    const keepOff = (x: number, z: number) => (x >= x0 && x <= x1 && z >= z0 && z <= z1) || chance(x, z) > ON_SHARE;
    return treesIn(box[0], box[1], Math.max(box[2] - box[0], box[3] - box[1]) + 1, { ...g, box, keepOff, thin: undefined }, depth, box);
  })();
  const map = atlasOf(), shown = picturesOf(), uEye: N = uniform(new Vector3()), uGrown: N = uniform(new Vector3(0, -1e5, 0));
  const alpha = (small: N): { rgb: N; a: N; test: N } => { const t: N = texture(map, uv()); return { rgb: t.rgb, a: t.a, test: mix(float(0.42), small, smoothstep(0.8, 2.2, fwidth(uv().y).mul(ATLAS))) }; };

  // The painted ones: where each stands and how tall, and which picture it has, its rank among its block's, and how light it is.
  const sheet = new MeshLambertNodeMaterial({ side: DoubleSide }), at: N = attribute('aAt', 'vec4'), as: N = attribute('aAs', 'vec4');
  const to: N = uEye.sub(at.xyz), off: N = to.length(), flat: N = normalize(vec3(to.x, 0.001, to.z)), side: N = vec3(flat.z, 0, flat.x.negate());
  const shareN: N = mix(float(1), float(LEAST), smoothstep(THIN[0], THIN[1], off)), keep: N = painted ? shareN.mul(smoothstep(ENDS[0], ENDS[1], off).oneMinus()) : shareN;
  // (Each goes as its rank is passed, shrinking; those left are the larger for it. And none where one grown stands: the same rule as `gather`.)
  const stands: N = smoothstep(0, 0.06, keep.sub(as.z)).mul(step(mix(float(NEAR[0]), float(NEAR[1]), as.w), uGrown.sub(at.xyz).length()));
  const size: N = at.w.mul(stands).mul(shareN.pow(-0.35)), wide: N = as.y;
  // (Said to have stood where it stands: else the picture's blur takes what the sheet is turned and moved by for its motion.)
  const still = (p: N): N => (Fn as N)(() => { const q = p.toVar(); (positionPrevious as N).assign(q); return q; })();
  const tops: N = uniformArray(shown.high, 'float');
  sheet.positionNode = still(at.xyz.add(side.mul(positionGeometry.x.mul(size).mul(wide))).add((vec3 as N)(0, positionGeometry.y.mul(size).mul(tops.element(as.x.add(0.5).toInt())), 0)));
  // (Turned to the eye by little: of a grown tree's sprays half have their lit side to the eye wherever the sun is, and a sheet turned from it was near black. Turned more than this, it was a fifth lighter than the tree it gives way to on one side of the sun, and a seventh darker on the other.)
  sheet.normalNode = transformNormalToView(varying(normalize(flat.mul(0.06).add(side.mul(positionGeometry.x.mul(1.1))).add(vec3(0, 0.9, 0)))));
  {
    // Which side of it is seen: the way to the eye, less how far the tree itself is turned (as `gather` turns those grown); and the picture on
    // either side of that, one going over into the other between them.
    const turn: N = fract(atan(to.x, to.z).sub(as.w.mul(47)).div(Math.PI * 2)).mul(VIEWS * 2), first: N = floor(turn);
    const picture = (v: N): N => {
      const n: N = mod(v, VIEWS * 2), back: N = step(VIEWS - 0.5, n), across: N = positionGeometry.x.mul(back.mul(-2).add(1)).add(0.5);
      return varying((vec2 as N)(n.sub(back.mul(VIEWS)).add(across).div(VIEWS), as.x.add(1).sub(positionGeometry.y).div(shown.high.length)));
    };
    const a: N = picture(first), b: N = picture(first.add(1)), t: N = mix(texture(shown.map, a), texture(shown.map, b), varying(smoothstep(0.3, 0.7, fract(turn))));
    const small: N = smoothstep(0.8, 2.2, fwidth(a.y).mul(shown.high.length * PICTURE[1]));
    sheet.colorNode = t.rgb.mul(t.rgb).mul(varying(tone(as.w)));
    // (Drawn small, a crown of twigs is half air: cut at one bar it came out solid and dark, or not at all. Each point is let through as often
    // as there is tree in it, by a grain that lies still on the picture.)
    const grain: N = fract(sin((dot as N)((floor as N)(a.mul(vec2(VIEWS * PICTURE[0], shown.high.length * PICTURE[1])).div((max as N)(fwidth(a.y).mul(shown.high.length * PICTURE[1]), 1))), vec2(12.9898, 78.233))).mul(43758.5453));
    sheet.opacityNode = t.a; sheet.alphaTestNode = mix(float(0.42), grain.mul(0.84).add(0.08), small);
  }
  const quad = new BufferAttribute(new Float32Array([-0.5, 0, 0, 0.5, 0, 0, 0.5, 1, 0, -0.5, 1, 0]), 3), corners = new BufferAttribute(new Uint16Array([0, 1, 2, 0, 2, 3]), 1);

  const lotsOf = (trees: WorldTree[]) => { const to = new Map<number, WorldTree[]>(); for (const t of trees) { const k = lot(t.x, t.z), had = to.get(k); if (had) had.push(t); else to.set(k, [t]); } return to; };
  const lot = (x: number, z: number) => (Math.floor(x / BLOCK) + 4096) * 8192 + Math.floor(z / BLOCK) + 4096;
  type Block = { mesh: Mesh; geo: InstancedBufferGeometry; n: number; share: number; c: Vector3; r: number };
  const lots = lotsOf(all), blocks = new Set<Block>(), near = new Set([lots]);
  const blockOf = (trees: WorldTree[], share: number): Block => {
    const n = trees.length, a = new Float32Array(n * 4), b = new Float32Array(n * 4), lo = new Vector3(Infinity, Infinity, Infinity), hi = new Vector3(-Infinity, -Infinity, -Infinity);
    // (Ranked by a number of their own, so that those that go first are from all over the block.)
    trees.map((t) => [(t.own * 97.31) % 1, t] as const).sort((p, q) => p[0] - q[0]).forEach(([, t], i) => {
      const y = g.heightAt(t.x, t.z) - buried - (share < 1 ? 1 : 0.15), k = grownAs(t);
      a.set([t.x, y, t.z, t.tall], i * 4);
      b.set([k, shown.wide[k], (i / n) * share, t.own], i * 4);
      lo.min(new Vector3(t.x, y, t.z)); hi.max(new Vector3(t.x, y + t.tall, t.z));
    });
    const geo = new InstancedBufferGeometry();
    geo.setAttribute('position', quad); geo.setIndex(corners);
    geo.setAttribute('aAt', new InstancedBufferAttribute(a, 4)); geo.setAttribute('aAs', new InstancedBufferAttribute(b, 4));
    geo.instanceCount = n;
    const c = lo.clone().add(hi).multiplyScalar(0.5), r = hi.distanceTo(lo) / 2 + 8;
    geo.boundingSphere = new Sphere(c, r);
    const mesh = new Mesh(geo, sheet);
    mesh.name = 'painted trees'; mesh.matrixAutoUpdate = false;
    return { mesh, geo, n, share, c, r };
  };
  const show = (b: Block) => { group.add(b.mesh); blocks.add(b); }, hide = (b: Block) => { b.mesh.removeFromParent(); blocks.delete(b); };
  for (const trees of lots.values()) show(blockOf(trees, 1));
  for (const trees of lotsOf(beyond).values()) show(blockOf(trees, ON_SHARE));

  // Those grown, gathered anew whenever the eye has gone a few metres.
  const real = new MeshLambertNodeMaterial({ side: DoubleSide });
  { const t = alpha(float(0.25)); real.colorNode = t.rgb.mul(attribute('color', 'vec3')); real.opacityNode = t.a; real.alphaTestNode = t.test; real.maskShadowNode = (texture(map, uv()) as N).a.greaterThan(0.4); real.positionNode = still((positionLocal as N).add(giveWay(positionLocal))); }
  // (Room for as many of one kind as can stand so near: where there was none, a tree was neither grown nor pictured, but missing.)
  const MOST = 1200, grown = shapesOf().map((geo) => {
    const m = new InstancedMesh(geo, real, MOST);
    m.instanceMatrix.setUsage(DynamicDrawUsage);
    m.setColorAt(0, new Color(1, 1, 1));
    m.name = 'grown trees'; m.count = 0; m.castShadow = true; m.frustumCulled = false; m.matrixAutoUpdate = false;
    // (Into the shadows' picture only those near enough to cast one, which stand first among them, `gather`; never one alone where there are more, which three.js takes for another kind of thing.)
    let all = 0;
    m.onBeforeShadow = () => { all = m.count; m.count = Math.min(all, Math.max(2, m.userData.casts as number)); };
    m.onAfterShadow = () => { m.count = all; };
    group.add(m);
    return m;
  });
  const last = new Vector3(0, -1e5, 0), M = new Matrix4(), Q = new Quaternion(), P = new Vector3(), S = new Vector3(), C = new Color(), UP = new Vector3(0, 1, 0);
  const gather = (eye: Vector3) => {
    last.copy(eye); (uGrown.value as Vector3).copy(eye);
    for (const m of grown) m.count = 0;
    const seen = new Set<number>();
    const steps = Math.ceil((2 * NEAR[1]) / BLOCK) + 1;
    for (let i = 0; i < steps; i++) for (let j = 0; j < steps; j++) seen.add(lot(eye.x + NEAR[1] * ((2 * i) / (steps - 1) - 1), eye.z + NEAR[1] * ((2 * j) / (steps - 1) - 1)));
    const far: [WorldTree, number][] = [];
    const stand = (t: WorldTree, y: number) => {
      const m = grown[grownAs(t)];
      if (m.count >= MOST) return;
      m.setMatrixAt(m.count++, M.compose(P.set(t.x, y, t.z), Q.setFromAxisAngle(UP, t.own * 47), S.setScalar(t.tall)));
      m.setColorAt(m.count - 1, C.setScalar(tone(t.own)));
    };
    for (const k of seen) for (const of of near) for (const t of of.get(k) ?? []) {
      // (Across the land first: the ground asked only where one may stand.)
      const reach = NEAR[0] + (NEAR[1] - NEAR[0]) * t.own, dx = t.x - eye.x, dz = t.z - eye.z;
      if (dx * dx + dz * dz >= reach * reach) continue;
      const y = g.heightAt(t.x, t.z) - buried - 0.15, off = Math.hypot(t.x - eye.x, y - eye.y, t.z - eye.z);
      if (off >= reach) continue;
      if (off < CASTS) stand(t, y); else far.push([t, y]);
    }
    for (const m of grown) m.userData.casts = m.count;
    for (const [t, y] of far) stand(t, y);
    for (const m of grown) { m.visible = m.count > 0;
      if (!m.visible) continue;
      // (Only those there are sent to the graphics card, not all there is room for.)
      for (const [a, of] of [[m.instanceMatrix, 16], [m.instanceColor!, 3]] as const) { a.clearUpdateRanges(); a.addUpdateRange(0, m.count * of); a.needsUpdate = true; }
    }
  };
  const shareAt = (d: number) => { const s = Math.min(1, Math.max(0, (d - THIN[0]) / (THIN[1] - THIN[0]))); return 1 - (1 - LEAST) * s * s * (3 - 2 * s); };

  group.userData.trees = all;
  return {
    group,
    update(eye) {
      (uEye.value as Vector3).copy(eye);
      if (eye.distanceToSquared(last) > 9) gather(eye);
      for (const b of blocks) {
        const d = Math.max(0, b.c.distanceTo(eye) - b.r);
        b.mesh.visible = !painted || d < ENDS[1];
        if (b.mesh.visible) b.geo.instanceCount = Math.min(b.n, Math.ceil((b.n * shareAt(d)) / b.share) + 1);
      }
    },
    dispose() { for (const b of blocks) b.geo.dispose(); for (const m of grown) m.dispose(); sheet.dispose(); real.dispose(); },
    // A tile's trees: all of them on the ground ridden on; further off a share, as past the land about a run that has no tiles.
    *plant(px, pz, size, afar) {
      const trees: WorldTree[] = [], quarter = size / 4, mine: Block[] = [], share = afar ? Math.min(afar, ON_SHARE) : 1;
      const keepOff = (x: number, z: number) => (x >= x0 && x <= x1 && z >= z0 && z <= z1) || chance(x, z) > share || g.keepOff(x, z);
      let done = false;
      const letGo = () => { for (const b of mine) { hide(b); b.geo.dispose(); } near.delete(own); last.set(0, -1e5, 0); };
      let own = new Map<number, WorldTree[]>();
      try {
        for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) { trees.push(...treesIn(px + i * quarter, pz + j * quarter, quarter, { ...g, keepOff }, depth)); yield; }
        own = lotsOf(trees);
        for (const t of own.values()) mine.push(blockOf(t, share));
        yield;
        done = true;
      } finally { if (!done) letGo(); }
      return { trees: afar ? [] : trees, show: (on) => { for (const b of mine) if (on) show(b); else hide(b); if (!afar) { if (on) near.add(own); else near.delete(own); last.set(0, -1e5, 0); } }, dispose: letGo };
    },
  };
}
