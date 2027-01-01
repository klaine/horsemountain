/**
 * The woods of a world's run as the game grows them (asked: "we need better graphics for desktop, can we bring the actual dungeons game
 * side trees?"): its own trees, as its walk over the world plants them on the world's land (klaine/dungeons, `src/worldwalk/dress.ts`,
 * and from it `treesIn`, `woodDepth`, `growTrees` and `farTrees` here, kept as they are there but for the winter and the kinds), in
 * winter as its valleys have it: the spruces and pines keeping their needles, snow on two in five of their sprays. And only those
 * (asked: "what if we just replaced the broadleaf trees with firs and spruce in this skiing game"): where the game would grow an oak or
 * an ash, low down, a spruce stands, so that the woods are snowy conifers to the foot of the run. (Grown as the game grows them in
 * winter, bare, every twig drawn, a wood of oaks and ashes on the foothills had cost more than all the rest of a frame.) Planted on the
 * land about the run (`Land`'s near grid), where the world has woods, and none on the run's own snow; beyond it the country has its
 * woods painted on it, as the game's far land does.
 *
 * Each tree is grown by the game's own `growConifer` (`src/render/planting.ts`): a trunk and its wood in the game's meshes, drawn with
 * its bark (`makeSiteMaterial`, the barks painted by `textures.ts`), and its needles as cards
 * (`src/render/vegetation.ts`). Drawn three ways, as the walk draws the world's woods: whole near the eye, grown more simply further
 * off, one painted card beyond, each tree giving way from one to the next at a distance of its own (`treeLevels`, `treeShare`). The
 * painted cards are made at once for every tree; the trees whole and simply are grown in blocks of thirty-two metres about the eye as
 * it goes, the nearest first, a few a frame, coming in over half a second (`treeGrownMap`), and let go of once far behind.
 */
import { BufferAttribute, Group, InstancedMesh, type Material, Matrix4, Mesh, MultiplyBlending, type Object3D, PlaneGeometry, Quaternion, type Texture, Vector3 } from 'three';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import { attribute, cameraPosition, distance, Fn, length, mix, positionLocal, positionWorld, smoothstep, step, uv, vec3 } from 'three/tsl';
import { fbm2 } from '../src/core/rng';
import { growTreeWasm, HM_PROC_CARD_FLOATS, HM_PROC_VERT_FLOATS, procSeed } from '../src/procgen/wasm';
import { MeshBuilder } from '../src/render/geom/meshBuilder';
import { type Colour, Planting } from '../src/render/planting';
import type { CardSet } from '../src/render/scene';
import { makeSiteMaterial } from '../src/render/siteMaterial';
import { doneGenerating, generateTextureSet, type TextureSet } from '../src/render/textures';
import { cullCards, makeCards, paintCards, treeGrownMap, treeLevels, type TreeLevel, treeShare, vegetationUniforms } from '../src/render/vegetation';
import { firstPoints, stoutFirst } from '../src/render/wideShade';
import { giveWay } from '../src/render/giving';

/** What lies on the world's land (`COVER` in the game's `src/core/world.ts`). */
const COVER = { sea: 0, lake: 1, shore: 2, marsh: 3, fields: 4, pasture: 5, forest: 6, moor: 7, rock: 8, snow: 9 } as const;
const smooth = (t: number) => { const c = Math.min(1, Math.max(0, t)); return c * c * (3 - 2 * c); };

/** The ground the woods stand on, as the land about the run has it. */
export interface WoodsGround {
  /** Where trees may stand: the land about the run, from its least x and z to its greatest. */
  box: [number, number, number, number];
  /** The snow's height at a point; and a height as the world has it (where the slice's land was brought lower). */
  heightAt(x: number, z: number): number;
  /** How deep the trees' feet stand in the snow, in metres, past what they are grown for. */
  buried?: number;
  worldHeight(y: number): number;
  /** How steep the world's own land is at a point (rise over run). */
  steepAt(x: number, z: number): number;
  /** What lies there (`COVER`), and the world's cover as it is kept, on the far grid's lattice, for how far inside a wood a point is. */
  coverAt(x: number, z: number): number;
  cover: { data: Uint8Array; nx: number; nz: number; x0: number; z0: number; cell: number };
  /** And past that lattice, on a coarser one, where the land goes on. */
  coverPast?: { data: Uint8Array; nx: number; nz: number; x0: number; z0: number; cell: number };
  /** Where none may stand: on the run's snow. */
  keepOff(x: number, z: number): boolean;
  /** The world's own number, for each tree's choices; the sky's light, which lights the wood. */
  seed: number;
  sky: Colour;
  /**
   * How much higher than the world's woods these reach, in metres (`WOODS_UP` in `slopeLand.ts`): the pine and the stunted trees
   * come in as much higher up, so that they still come in toward the woods' upper edge.
   */
  lift?: number;
  /**
   * How far these woods are the bare birches of the far north (`BIRCHES`, with grey alders by the shore), and not spruce and pine to the
   * top: said for Lyngen alone. None, the woods as they were.
   */
  birches?: boolean;
  /** Whether what the map calls only "leaved" is oak and beech, as it is about the Ahr (`OAKS`), and not the north's birch and alder. */
  oaks?: boolean;
  /**
   * What the real forest is about a point, where the land's is mapped (`src/core/realWoods.ts`): what it is mostly of, how high its tallest
   * stand and how much their crowns cover, 0 to 1; null, no forest. Given, the trees stand by it and by nothing else.
   */
  mapped?(x: number, z: number): { of: 'spruce' | 'pine' | 'leaved'; tall: number; crowns: number } | null;
  /** How much thinner than a wood the trees stand at a point, 0 (none) to 1 (as thick): on a run skied between them. */
  thin?(x: number, z: number): number;
  /**
   * Where the ground comes and goes under the eye (`slopeTiles.ts`): the whole of where trees may be grown, `box` being then only where
   * they always stand; and whether the ground of a square is there yet, `size` metres from its least corner. The rest are stood on it by `plant`.
   */
  roams?: { box: [number, number, number, number]; ready(x0: number, z0: number, size: number): boolean };
}

/**
 * Lyngen's woods (asked: "and create needed new tree species"): at seventy degrees north the forest is mountain birch, all the way up
 * to the treeline, where it stands low and crooked; pine and spruce only in stands on the lower ground, fewer the higher, gone between
 * the heights of `conifers`; and grey alder among the birches near the sea, below `alder` metres. A stand is where a slow noise is over
 * `stands`. Heights are the land's own, in metres.
 */
const BIRCHES = { conifers: [90, 260], stands: [0.47, 0.56], most: 0.85, alder: [25, 70], alders: 0.4 } as const;

export interface Woods {
  group: Group;
  /** A frame of it: grows what the eye wants near it and lets go of what is far, and moves the wind (`seconds`, the page's clock). */
  update(eye: Vector3, seconds: number): void;
  /** Lets go of every block grown, when its land is let go of. */
  dispose(): void;
  /**
   * The trees of a piece of ground that has come (its least corner, and how far across), stood on it a step at a time: which they are, for
   * what goes into them, and how to let go of them. None where the woods always stand. (`afar`: only looked at, from past where the
   * shadows at their feet and the shrubs are drawn: the painted trees alone, and this share of them, each the larger the fewer there are.)
   */
  plant(x0: number, z0: number, size: number, afar: number | false): Generator<void, { trees: { x: number; z: number; tall: number; kind?: string }[]; show(on: boolean): void; dispose(): void }>;
}

// ---------------------------------------------------------------- where they stand (`treesIn`, `woodDepth` in the game's `dress.ts`)

/** A tree of the world: where it stands, what it is, how tall and stout, and a number of its own. */
export interface WorldTree { x: number; z: number; kind: 'spruce' | 'pine' | keyof typeof BARE; tall: number; girth: number; own: number }
/** Those bare in winter: how light their twigs are and of what colour, seen far off, by a birch's; and how broad a crown is for its height. */
export const BARE = {
  birch: { twigs: [1, 1, 1], broad: 0.76 }, alder: { twigs: [0.72, 0.72, 0.72], broad: 0.76 }, aspen: { twigs: [0.84, 0.88, 0.76], broad: 0.5 },
  rowan: { twigs: [0.92, 0.74, 0.7], broad: 0.66 }, willow: { twigs: [1.04, 0.9, 0.64], broad: 1.15 },
  oak: { twigs: [0.92, 0.88, 0.82], broad: 1 }, beech: { twigs: [1.02, 0.98, 0.96], broad: 0.76 },
} as const;
export const bareOf = (kind: WorldTree['kind']) => (kind === 'spruce' || kind === 'pine' ? null : BARE[kind]);
/**
 * What the map does not tell apart, only "leaved" (asked: "If we miss tree species, create such"): birch is nearly all of it here, and what
 * else stands among it goes by the ground: how often, and up to what height, metres; aspen in stands of its own where the trees are tall,
 * rowan one by one, willow where they are low and by the water.
 */
const AMONG = { aspen: { share: 0.55, stands: [0.56, 0.64], over: 8, up: 260 }, rowan: { share: 0.05, up: 330 }, willow: { share: 0.05, low: 0.16, under: 6, up: 420 } } as const;

/**
 * The Ahr valley's leaved woods (asked: "you can create needed new plants"): oak on the dry slopes that face the sun and low down, beech on the
 * shaded ones and up on the backs of the hills, in stands; and among them this share of birch and rowan. A guess by the ground: the map says only "leaved".
 */
const OAKS = { others: 0.1 } as const;

/**
 * How far a point lies inside the world's woods, in metres: more than nothing in a wood (how far in from its edge), less than nothing
 * outside one (how far out), from the world's cover on its lattice, worked out once (two sweeps each way). Read between the lattice's points.
 */
export function woodDepth(cover: Uint8Array, nx: number, nz: number, x0: number, z0: number, cell: number): (x: number, z: number) => number {
  const sweep = (inside: boolean): Float32Array => {
    const d = new Float32Array(nx * nz), c = cell, c2 = cell * Math.SQRT2;
    for (let k = 0; k < d.length; k++) d[k] = (cover[k] === COVER.forest) === inside ? 1e9 : 0;
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
      const k = j * nx + i;
      if (!d[k]) continue;
      let m = d[k];
      if (i > 0) m = Math.min(m, d[k - 1] + c);
      if (j > 0) { m = Math.min(m, d[k - nx] + c); if (i > 0) m = Math.min(m, d[k - nx - 1] + c2); if (i < nx - 1) m = Math.min(m, d[k - nx + 1] + c2); }
      d[k] = m;
    }
    for (let j = nz - 1; j >= 0; j--) for (let i = nx - 1; i >= 0; i--) {
      const k = j * nx + i;
      if (!d[k]) continue;
      let m = d[k];
      if (i < nx - 1) m = Math.min(m, d[k + 1] + c);
      if (j < nz - 1) { m = Math.min(m, d[k + nx] + c); if (i < nx - 1) m = Math.min(m, d[k + nx + 1] + c2); if (i > 0) m = Math.min(m, d[k + nx - 1] + c2); }
      d[k] = m;
    }
    return d;
  };
  const inn = sweep(true), out = sweep(false), signed = new Float32Array(nx * nz);
  for (let k = 0; k < signed.length; k++) signed[k] = inn[k] ? inn[k] - cell / 2 : -(out[k] - cell / 2);
  return (x, z) => {
    const fx = Math.min(nx - 1.001, Math.max(0, (x - x0) / cell)), fz = Math.min(nz - 1.001, Math.max(0, (z - z0) / cell)), i = Math.floor(fx), j = Math.floor(fz), tx = fx - i, tz = fz - j, k = j * nx + i;
    return (signed[k] * (1 - tx) + signed[k + 1] * tx) * (1 - tz) + (signed[k + nx] * (1 - tx) + signed[k + nx + 1] * tx) * tz;
  };
}

/**
 * The trees in a square of ground (`size` metres from `x0`, `z0`), as the game plants the world's: one to a cell of seven metres where
 * the world has woods, and in a wood's heart now and then a second; fewer towards a wood's edge; past it single trees in the open,
 * fewer the further out; none on rock, snow or water, nor on ground too steep. Spruce, and pine higher, pine alone near the treeline
 * (by the world's own heights, less `lift`); spruce too low down, where the game grows oaks and ashes. The same trees whoever asks, so that a tree
 * drawn far off as a card and near by whole is the same tree.
 */
export function treesIn(x0: number, z0: number, size: number, g: WoodsGround, depthAt: (x: number, z: number) => number, box = g.roams?.box ?? g.box): WorldTree[] {
  const CELL = 7, out: WorldTree[] = [], seed = g.seed;
  const hash = (i: number, j: number, k: number) => { let h = Math.imul(i, 374761393) ^ Math.imul(j, 668265263) ^ Math.imul(k + seed, 1274126177); h = Math.imul(h ^ (h >>> 13), 1274126177); return ((h ^ (h >>> 16)) >>> 0) / 4294967296; };
  const [bx0, bz0, bx1, bz1] = box;
  for (let j = Math.floor(z0 / CELL); j < Math.ceil((z0 + size) / CELL); j++) for (let i = Math.floor(x0 / CELL); i < Math.ceil((x0 + size) / CELL); i++) {
    for (let pair = 0; pair < 2; pair++) {
      const o = pair * 10, x = (i + 0.1 + 0.8 * hash(i, j, 1 + o)) * CELL, z = (j + 0.1 + 0.8 * hash(i, j, 2 + o)) * CELL;
      if (x < x0 || x >= x0 + size || z < z0 || z >= z0 + size || x < bx0 || x > bx1 || z < bz0 || z > bz1 || g.keepOff(x, z)) continue;
      if (g.mapped) {
        // (Asked at a point a little off its own, or the map's squares would show along a wood's edges.)
        const m = g.mapped(x + 14 * (hash(i, j, 11 + o) - 0.5), z + 14 * (hash(i, j, 12 + o) - 0.5));
        if (!m) continue;
        // (Up to two to a cell, some four hundred to the hectare, which is what the middle of its woods have.)
        const chance = pair ? 0.6 * smooth((m.crowns - 0.4) / 0.6) : 0.14 + 0.82 * smooth(m.crowns / 0.75);
        if (hash(i, j, 3 + o) > chance * (g.thin?.(x, z) ?? 1)) continue;
        const y = g.worldHeight(g.heightAt(x, z));
        if (!(y >= 1.5) || g.steepAt(x, z) > 1.3) continue;
        // (What a square is mostly of is most of what is in it; birch comes in everywhere here. Alder low down by the sea.)
        const s = hash(i, j, 6 + o), other = hash(i, j, 8 + o), leaved = m.of === 'leaved' || other < (m.of === 'pine' ? 0.25 : 0.06);
        if (g.oaks && leaved) {
          const facing = (g.heightAt(x, z - 12) - g.heightAt(x, z + 12)) / 24, dry = smooth((facing + 0.35) / 0.7), up = smooth((y - 180) / 300);
          const r = hash(i, j, 13 + o), oaks = OAKS.others + (1 - OAKS.others) * Math.min(1, Math.max(0, 0.5 + 0.55 * (dry - 0.5) - 0.7 * (up - 0.5) + 1.6 * (fbm2(x * 0.009 + 17, z * 0.009 + seed * 0.01, 3) - 0.5)));
          const own = r < OAKS.others * 0.7 ? 'birch' : r < OAKS.others ? 'rowan' : r < oaks ? 'oak' : 'beech';
          // (Coppiced for the tanners and the vines' stakes for centuries, the oaks of the steep slopes are low; beeches stand as high as the map says.)
          const high = own === 'oak' ? Math.min(16, m.tall * 0.8) : own === 'rowan' ? 7 : own === 'birch' ? 13 : Math.min(24, m.tall);
          out.push({ x, z, kind: own, tall: Math.max(3, high * (0.66 + 0.36 * s)), girth: (own === 'birch' || own === 'rowan' ? 0.14 : 0.2) + 0.1 * s, own: hash(i, j, 7 + o) });
          continue;
        }
        const kind: WorldTree['kind'] = !leaved ? (m.of as 'spruce' | 'pine') : hash(i, j, 9 + o) < BIRCHES.alders * (1 - smooth((y - BIRCHES.alder[0]) / (BIRCHES.alder[1] - BIRCHES.alder[0]))) ? 'alder' : 'birch';
        let tree: WorldTree['kind'] = kind;
        if (kind === 'birch') {
          const r = hash(i, j, 13 + o), aspens = m.tall > AMONG.aspen.over && y < AMONG.aspen.up ? AMONG.aspen.share * smooth((fbm2(x * 0.011 + 71, z * 0.011 + seed * 0.01, 3) - AMONG.aspen.stands[0]) / (AMONG.aspen.stands[1] - AMONG.aspen.stands[0])) : 0;
          const rowans = y < AMONG.rowan.up ? AMONG.rowan.share : 0, willows = y < AMONG.willow.up ? (m.tall < AMONG.willow.under || y < 12 ? AMONG.willow.low : AMONG.willow.share) : 0;
          tree = r < aspens ? 'aspen' : r < aspens + rowans ? 'rowan' : r < aspens + rowans + willows ? 'willow' : 'birch';
        }
        // (Its tallest as tall as it says, the rest down to six tenths of that; a willow never much over a man's height or two.)
        const most = tree === 'willow' ? 5 : tree === 'rowan' ? 9 : tree === 'aspen' ? 19 : leaved ? 15 : 24;
        out.push({ x, z, kind: tree, tall: Math.min(most, Math.max(2.5, m.tall * (0.6 + 0.42 * s))), girth: leaved ? 0.14 + 0.08 * s : 0.18 + 0.1 * s, own: hash(i, j, 7 + o) });
        continue;
      }
      const cv = g.coverAt(x, z), y = g.worldHeight(g.heightAt(x, z)), deep = depthAt(x, z);
      const dense = fbm2(x * 0.012 + seed * 0.01, z * 0.012, 3);
      const open = cv === COVER.pasture ? 1 : cv === COVER.moor ? 0.6 : cv === COVER.fields ? 0.2 : 0;
      // (The woods do not stop at a line: they thin toward the top, and go on above it in ragged clumps up the sheltered ground, fewer
      // and more stunted, as a mountain's do.)
      const upHere = y - (g.lift ?? 0), thin = 1 - 0.55 * smooth((upHere - 240) / 160);
      const straggle = cv === COVER.moor && !pair ? 0.42 * smooth((dense - 0.42) / 0.2) * (1 - smooth((upHere - 300) / 170)) : 0;
      const chance = cv === COVER.forest
        ? thin * (pair ? 0.3 * smooth((deep - 18) / 25) * smooth((dense - 0.3) / 0.3) : (0.32 + 0.6 * smooth(deep / 26)) * (0.8 + 0.2 * smooth((dense - 0.3) / 0.3)))
        : pair ? 0 : Math.max(straggle, open * (0.022 + 0.2 * (1 - smooth(-deep / 45))));
      if (y < 2 || hash(i, j, 3 + o) > chance * (g.thin?.(x, z) ?? 1)) continue;
      if (g.steepAt(x, z) > 0.75) continue;
      const up = y - (g.lift ?? 0), r = hash(i, j, 4 + o), high = smooth((up - 90) / 120);
      const kind: WorldTree['kind'] = up > 260 || r < high * 0.45 ? 'pine' : 'spruce';
      if (g.birches) {
        const stand = smooth((fbm2(x * 0.0065 + 31, z * 0.0065 + seed * 0.01, 3) - BIRCHES.stands[0]) / (BIRCHES.stands[1] - BIRCHES.stands[0]));
        const conifer = BIRCHES.most * stand * (1 - smooth((y - BIRCHES.conifers[0]) / (BIRCHES.conifers[1] - BIRCHES.conifers[0])));
        if (hash(i, j, 8 + o) >= conifer) {
          const alder = hash(i, j, 9 + o) < BIRCHES.alders * (1 - smooth((y - BIRCHES.alder[0]) / (BIRCHES.alder[1] - BIRCHES.alder[0])));
          // (Eight or nine metres in the valley, half that at the treeline.)
          const s = hash(i, j, 6 + o), low = 1 - 0.5 * smooth((up + 60) / 300);
          out.push({ x, z, kind: alder ? 'alder' : 'birch', tall: (alder ? 7 + 3 * s : 6 + 3.5 * s) * low, girth: 0.14 + 0.08 * s, own: hash(i, j, 7 + o) });
          continue;
        }
      }
      const s = hash(i, j, 6 + o), stunt = (1 - 0.35 * smooth((up - 220) / 120)) * (0.85 + 0.15 * smooth(deep / 20));
      const tall = (kind === 'spruce' ? 9 + 5 * s : 10 + 5 * s) * stunt;
      out.push({ x, z, kind, tall, girth: 0.18 + 0.1 * s, own: hash(i, j, 7 + o) });
    }
  }
  return out;
}

// ---------------------------------------------------------------- how they are grown and drawn

/** Snow on a bough, matching the mountain's snow albedo. */
const SNOWED: Colour = [0.8, 0.84, 0.9];

/**
 * Marks what is grown between `begin` and `end` as one tree's: every card added to the planting's sets and every point added to the
 * wood's meshes, whose numbers `owners` gives, four to a point, once all is grown (for the levels to give way tree by tree).
 */
function tagger(planting: Planting, wood: Map<string, MeshBuilder>) {
  const sets = (): CardSet[] => [planting.leaves, planting.needles, planting.pines, planting.firs, planting.farTrees, planting.twigs, planting.birches];
  const runs = new Map<string, number[]>();
  let cardsBefore: number[] = [], woodBefore = new Map<string, number>();
  return {
    begin() { cardsBefore = sets().map((s) => s.matrices.length / 16); woodBefore = new Map([...wood].map(([k, b]) => [k, b.vertexCount])); },
    end(x: number, y: number, z: number, own: number) {
      sets().forEach((s, k) => { const list = (s.trees ??= []); for (let c = cardsBefore[k]; c < s.matrices.length / 16; c++) list.push(x, y, z, own); });
      for (const [k, b] of wood) { let r = runs.get(k); if (!r) runs.set(k, (r = [])); r.push(woodBefore.get(k) ?? 0, b.vertexCount, x, y, z, own); }
    },
    owners(): Map<string, Float32Array> {
      const out = new Map<string, Float32Array>();
      for (const [k, b] of wood) {
        const a = new Float32Array(b.vertexCount * 4), r = runs.get(k) ?? [];
        for (let q = 0; q < r.length; q += 6) for (let v = r[q]; v < r[q + 1]; v++) a.set([r[q + 2], r[q + 3], r[q + 4], r[q + 5]], v * 4);
        out.set(k, a);
      }
      return out;
    },
  };
}

/**
 * Trees grown via the shared C11 -> WebAssembly tree generator (`native/src/procgen/hm_proc_trees.c`),
 * producing byte-for-byte identical spruce & pine geometry, branches, cards, and directional winter snow pillows
 * across both Browser and Native.
 */
function treeGrower(heightAt: (x: number, z: number) => number, light: boolean) {
  const detail = light ? 0.25 : 0.75;
  const planting = new Planting(), wood = new Map<string, MeshBuilder>();
  const mesh = (name: string) => { let m = wood.get(name); if (!m) wood.set(name, (m = new MeshBuilder(4096))); return m; };
  const tag = tagger(planting, wood);
  /** Which of a tree's points was laid where (its number in the builder, and one), by a hash of its place and of its place on the bark. */
  let laid = new Int32Array(1 << 14), laidAs = new Int32Array(1 << 14);
  return {
    grow(t: WorldTree) {
      const y = heightAt(t.x, t.z);
      const seed = procSeed(`tree/${t.x.toFixed(1)},${t.z.toFixed(1)}`);
      tag.begin();
      const res = growTreeWasm(seed, t.kind, t.x, y, t.z, t.tall, t.girth, t.own, detail, true);
      const wb = mesh(t.kind === 'pine' ? 'barkPine' : t.kind === 'spruce' ? 'barkFir' : t.kind === 'oak' ? 'bark' : t.kind === 'beech' ? 'barkAsh' : 'barkBirch');
      const wv = res.wood;
      // (A limb's points each come from the generator as often as there are triangles about them, six times over. Laid once, and shared:
      // told by their places and where they lie on the bark, bit for bit, as the generator gives the same point the same numbers each
      // time. The bark of the woods about the eye had taken five and eight hundred megabytes, more than all the rest of the page.)
      const bits = new Uint32Array(wv.buffer, wv.byteOffset, res.woodCount * HM_PROC_VERT_FLOATS);
      while (laid.length < res.woodCount * 2) { laid = new Int32Array(laid.length * 2); laidAs = new Int32Array(laid.length); }
      laid.fill(0);
      const mask = laid.length - 1;
      const point = (i: number): number => {
        const k = i * HM_PROC_VERT_FLOATS;
        let h = 0;
        for (let c = 0; c < 8; c++) { h = Math.imul(h ^ bits[k + c], 0x9e3779b1); h ^= h >>> 15; }
        for (let at = h & mask; ; at = (at + 1) & mask) {
          if (!laid[at]) {
            const id = wb.addVertex(wv[k], wv[k + 1], wv[k + 2], wv[k + 3], wv[k + 4], wv[k + 5], wv[k + 6], wv[k + 7], wv[k + 8], wv[k + 9], wv[k + 10]);
            wb.setOpen(id, wv[k + 12]);
            laid[at] = i + 1; laidAs[at] = id;
            return id;
          }
          const o = (laid[at] - 1) * HM_PROC_VERT_FLOATS;
          let same = true;
          for (let c = 0; c < 13 && same; c++) same = bits[o + c] === bits[k + c];
          if (same) return laidAs[at];
        }
      };
      for (let i = 0; i + 2 < res.woodCount; i += 3) wb.addTriangle(point(i), point(i + 1), point(i + 2));
      const cv = res.cards;
      for (let i = 0; i < res.cardCount; i++) {
        const k = i * HM_PROC_CARD_FLOATS;
        const set = cv[k + 23] > 2.5 ? planting.twigs : cv[k + 23] > 0.5 ? planting.pines : planting.needles;
        for (let m = 0; m < 16; m++) set.matrices.push(cv[k + m]);
        set.centres.push(cv[k + 16], cv[k + 17], cv[k + 18]);
        set.colours.push(cv[k + 19], cv[k + 20], cv[k + 21]);
      }
      tag.end(t.x, y, t.z, t.own);
    },
    done: (): { wood: Map<string, MeshBuilder>; sets: CardSet[]; owners: Map<string, Float32Array> } => ({
      wood, sets: planting.sets, owners: tag.owners(),
    }),
  };
}

/** Trees far off, each one card with a whole tree painted on it, as the game's valleys paint a conifer in winter: green and white together. */
function farTrees(trees: WorldTree[], heightAt: (x: number, z: number) => number): CardSet[] {
  const planting = new Planting(), firs: Colour[] = [[0.92, 0.97, 1], [0.97, 1, 0.97], [1, 0.99, 0.94]];
  const tag = tagger(planting, new Map());
  for (const t of trees) {
    const k = 0.8 + 0.3 * ((t.own * 7.3) % 1), y = heightAt(t.x, t.z), c0 = firs[Math.floor(t.own * 2.999)];
    // (Its needles' green and its snow's white are the card's, `snowed`: this only sets one tree a little apart from the next.)
    const c: Colour = [c0[0] * k, c0[1] * k, c0[2] * k];
    tag.begin();
    const bare = bareOf(t.kind);
    if (bare) planting.farBare(t.kind !== 'oak' && t.kind !== 'beech', t.x, y - 0.3, t.z, t.tall * bare.broad, t.tall * 1.06, t.own * 6.283, [bare.twigs[0] * k, bare.twigs[1] * k, bare.twigs[2] * k]);
    else planting.farTree(true, t.x, y - 0.5, t.z, t.tall * 0.42, t.tall, t.own * 6.283, c);
    tag.end(t.x, y, t.z, t.own);
  }
  planting.firs.snowed = true;
  return planting.sets;
}

/**
 * What every slope's woods share, made once: which blocks of trees are grown (`treeGrownMap`, made before any material that draws trees
 * in levels); the barks, each drawn at one level or the other and drawn into a point at its
 * tree's foot at the other (as the walk's are, `makeMaterials` in `dress.ts`); the painted cards; and the cards' materials, one of each
 * kind for each level and layer, which every block draws with. (`makeCards` makes its own for each block; each material made is put
 * together again before it is first drawn, at some milliseconds each, and a block came in with a jolt.)
 */
const LOW = 32;
let kit: { grown: ReturnType<typeof treeGrownMap>; moss: TextureSet; barks: Record<string, Material>; painted: Map<string, Texture>; cards: Map<string, Material>; active: unknown } | null = null;
/** A bark's two materials, for trees whole and simple. */
function addBark(barks: Record<string, Material>, name: string, bark: TextureSet, moss: TextureSet, o: { deep: number; hollow: number }): void {
  for (const level of ['whole', 'simple'] as const) {
    const m = makeSiteMaterial(bark, moss, { normalScale: 2, mossScale: 2.5, matt: true, snowed: true, ...o }) as Material & { positionNode: unknown }, tree = attribute('aTree', 'vec4');
    m.positionNode = (Fn as unknown as (f: () => unknown) => () => unknown)(() => { const p = mix(tree.xyz, positionLocal, step(0.5, treeShare(level, tree))).toVar(); p.addAssign(giveWay(p)); return p; })();
    m.userData.shared = true;
    barks[`${name}:${level}`] = m;
  }
}
/** The birches' bark, painted once and only for a land that has them. */
function birchBark(k: NonNullable<typeof kit>, texSize: number): void {
  if (k.barks['barkBirch:whole']) return;
  addBark(k.barks, 'barkBirch', generateTextureSet('barkBirch', texSize, 71), k.moss, { deep: 0.01, hollow: 0.2 });
  doneGenerating();
}
/** An oak's furrowed bark and a beech's smooth grey, only for a land whose woods are of them. */
function oakBark(k: NonNullable<typeof kit>, texSize: number): void {
  if (k.barks['bark:whole']) return;
  addBark(k.barks, 'bark', generateTextureSet('bark', texSize, 73), k.moss, { deep: 0.04, hollow: 0.5 });
  addBark(k.barks, 'barkAsh', generateTextureSet('barkAsh', texSize, 79), k.moss, { deep: 0.01, hollow: 0.2 });
  doneGenerating();
}
function kitOf(texSize: number) {
  if (kit) return kit;
  const grown = treeGrownMap(LOW);
  const moss = generateTextureSet('moss', texSize / 2, 9), barks: Record<string, Material> = {};
  addBark(barks, 'barkPine', generateTextureSet('barkPine', texSize, 61), moss, { deep: 0.04, hollow: 0.35 });
  addBark(barks, 'barkFir', generateTextureSet('barkFir', texSize, 67), moss, { deep: 0.03, hollow: 0.6 });
  doneGenerating();
  return (kit = { grown, moss, barks, painted: new Map(), cards: new Map(), active: null });
}

/** Cards of a planting made into meshes, each kind's painting made once; trees' cards at the level they are drawn at, with the kit's materials. */
/** (`block`, how large a piece of ground each mesh of them has, metres, if not as its kind has.) */
function cardsOf(k: NonNullable<typeof kit>, sets: CardSet[], level: TreeLevel, block?: number, from?: readonly [number, number]): InstancedMesh[] {
  const out: InstancedMesh[] = [];
  for (const set of sets) {
    let t = k.painted.get(set.kind);
    if (!t) k.painted.set(set.kind, (t = paintCards(set.kind)));
    // (Sprigs only for trees grown whole, and cached materials reused directly without constructing throwaway TSL graphs per block.)
    for (const m of makeCards(set, t, level, { sprigs: level === 'whole', materials: k.cards, ...(block ? { block } : {}), from })) out.push(m);
  }
  return out;
}

/** Wood as the game's meshes carry it, lit by the sky as the game lights what it does not bake, by each point's share of it. */
function woodMesh(builder: MeshBuilder, material: Material, sky: Colour): Mesh {
  const geometry = builder.build();
  const sh = [geometry.getAttribute('aSHr'), geometry.getAttribute('aSHg'), geometry.getAttribute('aSHb')] as BufferAttribute[], bk = geometry.getAttribute('aBake') as BufferAttribute;
  for (let i = 0; i < builder.vertexCount; i++) {
    const open = 0.3 + 0.7 * builder.openAt(i);
    for (let c = 0; c < 3; c++) sh[c].setXYZW(i, (Math.PI / 2) * sky[c] * open, 0, (Math.PI / 2) * sky[c] * 0.8 * open, 0);
    bk.setXY(i, open, 0.6);
  }
  const mesh = new Mesh(geometry, material);
  mesh.receiveShadow = true; mesh.castShadow = true; mesh.matrixAutoUpdate = false;
  return mesh;
}

/**
 * Where each tree gives way from whole to simple and from simple to painted, nearer than the walk has them (110 to 150 metres, 300 to
 * 360): the eye here follows the skier, the trees stand fifty metres and more off the run, and a wood drawn out to the walk's
 * distances, a thousand and more trees grown simply about the eye and some three hundred whole, doubled what a frame cost.
 */
/**
 * And by how much detail the woods are asked for in (*Trees* in the menu; asked: "how could we optimize the transparent foliage a bit,
 * maybe provide a detail setting for that?"): from where to where the trees grown whole give way to those grown simply (`whole`), and
 * those to the painted ones (`painted`), metres. The leaves are soft in all three: what is saved is trees grown, not how they look near by.
 */
export type TreeDetail = 'low' | 'normal' | 'high';
export const TREE_DETAIL: Record<TreeDetail, { whole: [number, number]; painted: [number, number] }> = {
  low: { whole: [45, 65], painted: [125, 160] },
  normal: { whole: [75, 105], painted: [230, 290] },
  high: { whole: [110, 150], painted: [300, 360] },
};
treeLevels.uSoft.value = 7;
/** (`?whole=20`: from where on they are grown simply, metres, to look at the same tree both ways.) */
const WHOLE_ASKED = typeof location === 'undefined' ? 0 : Number(new URLSearchParams(location.search).get('whole')) || 0;
/** Where the painted ones begin at the furthest where they are painted nearer (`paintNearer`). */
const PAINTED_NEAR = [150, 185] as const;
/**
 * How near a block must lie to be grown whole, how far and how near to be grown simply (grown a little past where each way is seen,
 * as the walk grows them: `WHOLE`, `SIMPLE_FROM`, `MID` in its `main.ts`); how long a block just grown takes to come in; and how much
 * of each frame growing may take, in milliseconds.
 */
const BEYOND = 6, RISE = 600, BUDGET = 3;
let WHOLE = 0, SIMPLE_FROM = 0, MID = 0, detail: TreeDetail = 'normal', paintedNear = false;
/** The distances set, for the shader and for the blocks grown: no shader made again, nor any tree but those between the old and the new. */
const setLevels = () => {
  const { whole, painted } = TREE_DETAIL[detail], soft = treeLevels.uSoft.value + BEYOND;
  treeLevels.uNear.value.set(...(WHOLE_ASKED > 0 ? [WHOLE_ASKED, WHOLE_ASKED * 1.4] as const : whole));
  treeLevels.uFar.value.set(paintedNear ? Math.min(PAINTED_NEAR[0], painted[0]) : painted[0], paintedNear ? Math.min(PAINTED_NEAR[1], painted[1]) : painted[1]);
  WHOLE = treeLevels.uNear.value.y + soft; SIMPLE_FROM = treeLevels.uNear.value.x - soft; MID = treeLevels.uFar.value.y + soft;
};
setLevels();
/** How much detail the woods are drawn in from now on. */
export function setTreeDetail(d: TreeDetail): void { detail = d; setLevels(); }
/**
 * The trees painted nearer (`on`) or as far as they were: a step *Auto* takes on a computer whose frames still come slowly with the blur
 * and the finer shadows gone (`slope.ts`). The trees grown simply had been half of a frame in a thick wood, and not for their points
 * drawn (as many at half the points each way) but for their shapes, the ring of them from 160 to 300 metres the most of it; nor did
 * painting them from nearer by the shader alone save any, the blocks still grown and passed through it. So the blocks are grown to
 * where the painted ones take over, and that is brought in to 150 to 185 metres: a little darker and flatter there, and a quarter of the
 * frame or so given back.
 */
export function paintNearer(on: boolean): void { paintedNear = on; setLevels(); }

/**
 * How far off, in metres, the soft shadows at the trees' feet are drawn, and in blocks how large; and the shrubs, knee high (they were
 * drawn to the far side of the valley, where none is a point of the picture: four in five of all the woods' draw calls).
 */
/** How far across a conifer's limb is to be, metres, for the sun's wide shadow picture, whose points are three times that. */
const STOUT = 0.06;
const SHADED = 620, SHADE_LOT = 160, SHRUBS = 170;

/** The woods of the land about a run; its textures `texSize` across. */
export function sliceWoods(g: WoodsGround, texSize: number): Woods {
  const k = kitOf(texSize), group = new Group();
  if (g.birches) birchBark(k, texSize);
  if (g.oaks) oakBark(k, texSize);
  group.name = 'woods';
  const cv = g.cover, far = g.coverPast, depthIn = woodDepth(cv.data, cv.nx, cv.nz, cv.x0, cv.z0, cv.cell), depthPast = far && woodDepth(far.data, far.nx, far.nz, far.x0, far.z0, far.cell);
  const depthAt = (x: number, z: number) => (depthPast && (x < cv.x0 || z < cv.z0 || x > cv.x0 + (cv.nx - 1) * cv.cell || z > cv.z0 + (cv.nz - 1) * cv.cell) ? depthPast : depthIn)(x, z);
  const [x0, z0, x1, z1] = g.box;
  // The painted trees, every one of them, made at once (drawn only beyond where each is drawn simply, or where its nearer way is not
  // grown yet), and casting no shadow, as the walk's.
  const footAt = (x: number, z: number) => g.heightAt(x, z) - (g.buried ?? 0);
  const all = treesIn(x0, z0, Math.max(x1 - x0, z1 - z0) + 1, g, depthAt, g.box);
  /** What is there whether the eye is near or not: the painted trees, the shadows at their feet and the shrubs, each block shown by how far it is. */
  const standing: InstancedMesh[] = [];
  let shade: { disc: PlaneGeometry; mat: MeshBasicNodeMaterial } | null = null;
  const shadeOf = () => {
    if (shade) return shade;
    const disc = new PlaneGeometry(1, 1);
    disc.rotateX(-Math.PI / 2);
    const shadeMat = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: MultiplyBlending, premultipliedAlpha: true, polygonOffset: true, polygonOffsetFactor: -1, polygonOffsetUnits: -1 });
    // Multiplicative grounding shadow (`dst * mix(1, tint, mask)`): stays cool blue-grey on sunlit snow and darkens proportionally
    // inside ridge shadows and at night instead of glowing as an unlit blue disc.
    const shadeMask = smoothstep(0.5, 0.08, length(uv().sub(0.5))).mul(0.52).mul(smoothstep(SHADED, SHADED * 0.7, distance(cameraPosition, positionWorld)));
    shadeMat.colorNode = vec3(0.42, 0.50, 0.66).mul(shadeMask);
    shadeMat.opacityNode = shadeMask;
    return (shade = { disc, mat: shadeMat });
  };
  /** The painted trees of some, the shadows at their feet and the shrubs by them, each given as it is made. */
  function* stand(all: WorldTree[], afar = false, lots?: { block: number; from: readonly [number, number] }): Generator<InstancedMesh> {
  // (Far off, a square's all in one: cut in nine as near by, the far woods were six hundred more calls to draw what one in nine does.)
  for (const m of cardsOf(k, farTrees(all, footAt), 'painted', afar ? 1e6 : lots?.block, lots?.from)) { m.castShadow = false; yield m; }
  if (afar) return;
  // Grounded soft contact-shadow discs under every tree trunk so distant evergreens outside the directional shadow box still read as
  // anchored to the snow instead of floating on white. Tilted to each tree's local slope; in blocks, so that those out of sight are not
  // drawn, and none past `SHADED`, fading out before it: they had all been drawn, a hundred and twenty thousand, whichever way the eye looked.
  if (all.length) {
    const { disc, mat: shadeMat } = shadeOf();
    const lots = new Map<number, WorldTree[]>();
    for (const t of all) { const key = Math.floor(t.x / SHADE_LOT) * 65536 + Math.floor(t.z / SHADE_LOT), lot = lots.get(key); if (lot) lot.push(t); else lots.set(key, [t]); }
    const m4 = new Matrix4(), q = new Quaternion(), sc = new Vector3(), p = new Vector3(), n = new Vector3(), up = new Vector3(0, 1, 0);
    for (const lot of lots.values()) {
    const blobs = new InstancedMesh(disc, shadeMat, lot.length);
    lot.forEach((t, i) => {
      const y = g.heightAt(t.x, t.z);
      const gx = (g.heightAt(t.x + 1.5, t.z) - g.heightAt(t.x - 1.5, t.z)) / 3;
      const gz = (g.heightAt(t.x, t.z + 1.5) - g.heightAt(t.x, t.z - 1.5)) / 3;
      n.set(-gx, 1, -gz).normalize();
      q.setFromUnitVectors(up, n);
      const r = t.tall * (bareOf(t.kind) ? 0.34 : 0.48);
      m4.compose(p.set(t.x, y + 0.06, t.z), q, sc.set(r, 1, r));
      blobs.setMatrixAt(i, m4);
    });
    blobs.computeBoundingSphere();
    blobs.renderOrder = 1;
    blobs.name = 'tree contact shadows';
    blobs.userData.reach = SHADED;
    yield blobs;
    }
    // Snow-laden alpine understory shrubs (dwarf juniper / krummholz cushions) scattered sparingly along forest edges to bridge the
    // bare transition between snowfields, boulders, and 12 m conifers. Built as one instanced `needle` tuft set with snow pillows.
    const shrubMatrices: number[] = [], shrubColours: number[] = [], shrubCentres: number[] = [];
    const sm = new Matrix4(), sq = new Quaternion(), ssc = new Vector3(), sp = new Vector3(), sup = new Vector3(0, 1, 0);
    for (let i = 0; i < all.length; i += 3) {
      const t = all[i];
      const ang = t.own * Math.PI * 2 * 5.7, dist = 1.9 + ((t.own * 13.3) % 2.4);
      const sx = t.x + Math.cos(ang) * dist, sz = t.z + Math.sin(ang) * dist;
      if (g.keepOff(sx, sz) || g.steepAt(sx, sz) > 0.72) continue;
      const sy = g.heightAt(sx, sz);
      const wide = 0.75 + ((t.own * 7.1) % 0.65), high = wide * (0.55 + ((t.own * 3.7) % 0.25));
      sq.setFromAxisAngle(sup, ang);
      sm.compose(sp.set(sx, sy - 0.05 - (g.buried ?? 0) * 0.8, sz), sq, ssc.set(wide, high, wide));
      for (let c = 0; c < 16; c++) shrubMatrices.push(sm.elements[c]);
      // Snow-dusted dark spruce cushion color so `vegetation.ts` snow-pillow shader caps the upper needles in bright snow.
      const snowMix = 0.42 + ((t.own * 9.1) % 0.28);
      shrubColours.push(0.06 + 0.74 * snowMix, 0.13 + 0.71 * snowMix, 0.07 + 0.83 * snowMix);
      shrubCentres.push(sx, sy + high * 0.35, sz);
    }
    if (shrubMatrices.length) {
      const shrubSet: CardSet = { kind: 'needle', shape: 'tuft', shadow: false, matrices: shrubMatrices, colours: shrubColours, centres: shrubCentres };
      let nt = k.painted.get('needle');
      if (!nt) k.painted.set('needle', (nt = paintCards('needle')));
      for (const m of makeCards(shrubSet, nt, undefined, { materials: k.cards, sprigs: false, reach: SHRUBS, block: 96 })) {
        m.castShadow = false;
        m.name = 'alpine shrubs';
        yield m;
      }
    }
  }
  }
  for (const m of stand(all)) { group.add(m); standing.push(m); }
  // (Where each tree stands and what it is, for a script that drives the page: `__slope.trees()`.)
  group.userData.trees = all;
  // One tree of each kind grown each way, as a block's are, and kept, never shown (asked: "I feel that we might not be precaching all
  // new things anymore"): their bark and their cards made now, with the materials every block will share, for the page to make ready
  // as it opens with all else in the scene. Each kind and way's had been made with the first block that wanted it, riding down into
  // woods of the other kind, and its shaders made then, a moment's halt.
  const samples: Object3D[] = [];
  for (const simply of [false, true]) {
    const level = simply ? 'simple' : 'whole', grower = treeGrower(footAt, simply);
    for (const kind of g.oaks ? ['pine', 'spruce', 'birch', 'oak', 'beech'] as const : g.birches ? ['pine', 'spruce', 'birch'] as const : ['pine', 'spruce'] as const) grower.grow({ x: x0 + 3, z: z0 + 3, kind, tall: 10, girth: 0.2, own: 0.5 });
    const d = grower.done(), made: Object3D[] = [];
    for (const [name, builder] of d.wood) {
      if (builder.triangleCount <= 0) continue;
      const m = woodMesh(builder, k.barks[`${name}:${level}`], g.sky);
      m.geometry.setAttribute('aTree', new BufferAttribute(d.owners.get(name)!, 4));
      made.push(m);
    }
    made.push(...cardsOf(k, d.sets, level, Infinity));
    // (As a block grown simply: casting no shadow, so its shadows' shaders are not made for nothing.)
    if (simply) for (const m of made) m.castShadow = false;
    samples.push(...made);
  }
  for (const m of samples) { m.visible = false; group.add(m); }
  const [gx0, gz0, gx1, gz1] = g.roams?.box ?? g.box, bi0 = Math.floor(gx0 / LOW), bi1 = Math.floor(gx1 / LOW), bj0 = Math.floor(gz0 / LOW), bj1 = Math.floor(gz1 / LOW);
  // (Each block by a number of its own, its place kept with it: named by a string, each was named again, and read back apart, for every
  // block about the eye every frame.)
  const blockKey = (i: number, j: number) => i * 65536 + j;
  const nears = new Map<number, { bi: number; bj: number; meshes: Object3D[] }>(), mids = new Map<number, { bi: number; bj: number; meshes: Object3D[] }>();
  const rising = new Map<string, { bi: number; bj: number; level: 'whole' | 'simple'; t0: number }>();
  let flushedAt = 0;
  /**
   * The block being grown: its trees grown one at a time, then its wood made into meshes one bark at a time, then its cards, a little of
   * it each frame (`BUDGET`), so that no frame waits on a whole block. (Grown at once, a block of whole trees in a thick wood took forty
   * milliseconds, and riding through a wood the picture jolted every few frames.)
   */
  let growing: {
    bi: number; bj: number; simply: boolean; trees: WorldTree[]; next: number; grower: ReturnType<typeof treeGrower>;
    made: { wood: [string, MeshBuilder][]; sets: CardSet[]; owners: Map<string, Float32Array> } | null; out: Object3D[];
  } | null = null;
  const start = (bi: number, bj: number, simply: boolean) => {
    growing = { bi, bj, simply, trees: treesIn(bi * LOW, bj * LOW, LOW, g, depthAt), next: 0, grower: treeGrower(footAt, simply), made: null, out: [] };
  };
  /** A step of growing: a tree, or a bark's mesh, or the cards and the block done. */
  const grow = () => {
    const b = growing!, level = b.simply ? 'simple' : 'whole';
    if (b.next < b.trees.length) { b.grower.grow(b.trees[b.next++]); return; }
    if (!b.made) { const d = b.grower.done(); b.made = { wood: [...d.wood].filter(([, w]) => w.triangleCount > 0), sets: d.sets, owners: d.owners }; return; }
    const w = b.made.wood.pop();
    if (w) {
      const [name, builder] = w, m = woodMesh(builder, k.barks[`${name}:${level}`], g.sky);
      // (A conifer's thin limbs are hidden in its needles, and left out of the sun's wide shadow picture; a bare crown's are its shadow.)
      if (!b.simply && (name === 'barkPine' || name === 'barkFir')) firstPoints(m, stoutFirst(m.geometry, STOUT));
      // (Each point of wood says which tree it is, for the level it is drawn at: `aTree`.)
      m.geometry.setAttribute('aTree', new BufferAttribute(b.made.owners.get(name)!, 4));
      b.out.push(m);
      return;
    }
    // (A block's all in one, whatever its size: cut again by a grid of their own, forty-eight metres to a grown block's thirty-two, each
    // block's twigs were up to four calls to draw what one does.)
    b.out.push(...cardsOf(k, b.made.sets, level, Infinity));
    // (Those grown simply are well beyond the sun's shadows about the skier, and cast none.)
    for (const m of b.out) { if (b.simply) m.castShadow = false; group.add(m); }
    (b.simply ? mids : nears).set(blockKey(b.bi, b.bj), { bi: b.bi, bj: b.bj, meshes: b.out });
    rising.set(`${level}:${b.bi},${b.bj}`, { bi: b.bi, bj: b.bj, level, t0: performance.now() });
    growing = null;
  };
  const drop = (meshes: Object3D[]) => {
    for (const m of meshes) {
      m.removeFromParent();
      // (The wood's geometry is its own; the cards' blocks share their shape's buffers, which are made again when next drawn.)
      (m as Mesh).geometry?.dispose();
      // (And what the renderer keeps for the mesh itself, its matrices and colours on the graphics card among it, let go of now: left
      // to be found unused, it was kept as long as the materials, which every block shares, and riding through a wood it only grew.)
      m.dispose();
    }
  };
  const letGo = (bi: number, bj: number, level: 'whole' | 'simple') => { rising.delete(`${level}:${bi},${bj}`); k.grown.set(bi, bj, level, 0); };
  const dropAll = () => {
    for (const { bi, bj, meshes } of nears.values()) { drop(meshes); letGo(bi, bj, 'whole'); }
    for (const { bi, bj, meshes } of mids.values()) { drop(meshes); letGo(bi, bj, 'simple'); }
    nears.clear(); mids.clear(); rising.clear();
    if (growing) { drop(growing.out); growing = null; }
  };
  const self = { dropAll };
  return {
    group,
    update(eye, seconds) {
      // (Another run's woods had the blocks: theirs let go of, and the map of what is grown cleared for these.)
      if (k.active !== self) { (k.active as typeof self | null)?.dropAll(); k.grown.clear(); k.active = self; }
      const blockNear = (i: number, j: number) => Math.hypot(Math.max(0, i * LOW - eye.x, eye.x - (i + 1) * LOW), Math.max(0, j * LOW - eye.z, eye.z - (j + 1) * LOW));
      const blockFar = (i: number, j: number) => Math.hypot(Math.max(eye.x - i * LOW, (i + 1) * LOW - eye.x), Math.max(eye.z - j * LOW, (j + 1) * LOW - eye.z));
      // (A block being grown that the eye has since gone far from, as a cut of the cinematic view can take it, is given up.)
      if (growing && blockNear(growing.bi, growing.bj) > (growing.simply ? MID + 50 : WHOLE + 40)) { drop(growing.out); growing = null; }
      // What is wanted: the nearest block not grown whole within reach, or else the nearest not grown simply; a little of it each frame.
      const deadline = performance.now() + BUDGET;
      while (performance.now() < deadline) {
        if (!growing) {
          const r = Math.ceil(MID / LOW) + 1, ci = Math.floor(eye.x / LOW), cj = Math.floor(eye.z / LOW);
          let whole: [number, number, number] | null = null, simple: [number, number, number] | null = null;
          for (let j = Math.max(bj0, cj - r); j <= Math.min(bj1, cj + r); j++) for (let i = Math.max(bi0, ci - r); i <= Math.min(bi1, ci + r); i++) {
            const d = blockNear(i, j), key = blockKey(i, j);
            const near = d < WHOLE && !nears.has(key) && (!whole || d < whole[2]), mid = d < MID && blockFar(i, j) > SIMPLE_FROM && !mids.has(key) && (!simple || d < simple[2]);
            // (Not before its ground has come: grown then, it was grown with no trees on it, and kept so. Asked last, and only of those wanted.)
            if (!(near || mid) || (g.roams && !g.roams.ready(i * LOW, j * LOW, LOW))) continue;
            if (near) whole = [i, j, d];
            if (mid) simple = [i, j, d];
          }
          const next = whole ?? simple;
          if (!next) break;
          start(next[0], next[1], !whole);
        }
        grow();
      }
      const cards: InstancedMesh[] = [];
      const show = (meshes: Object3D[], on: boolean) => { for (const m of meshes) { m.visible = on; if (on && (m as InstancedMesh).isInstancedMesh) cards.push(m as InstancedMesh); } };
      // Each level let go of well past where it is drawn, and, while kept, not drawn at all where every tree in the block is drawn the
      // other way (the shader would draw it into nothing, at the cost of its points).
      for (const [key, { bi: i, bj: j, meshes }] of nears) {
        const d = blockNear(i, j);
        if (d > WHOLE + 40) { drop(meshes); nears.delete(key); letGo(i, j, 'whole'); continue; }
        show(meshes, d < WHOLE - BEYOND);
      }
      for (const [key, { bi: i, bj: j, meshes }] of mids) {
        const d = blockNear(i, j), far = blockFar(i, j);
        if (d > MID + 50 || far < SIMPLE_FROM - 20) { drop(meshes); mids.delete(key); letGo(i, j, 'simple'); continue; }
        show(meshes, far > SIMPLE_FROM + BEYOND && d < MID - BEYOND);
      }
      // (The cards of the blocks that are drawn, each then drawn or not by how near it is: `cullCards` after the blocks are settled,
      // and only for those left on. Before them, over every block kept, it turned the spruces' cards back on in blocks just turned
      // off, to be drawn into nothing at the cost of all their points.)
      cullCards(cards, eye);
      cullCards(standing, eye);
      // Blocks just grown come in, and the shader is told.
      const now = performance.now();
      for (const [key, b] of rising) { const t = (now - b.t0) / RISE; k.grown.set(b.bi, b.bj, b.level, t); if (t >= 1) rising.delete(key); }
      // (The map sent again some twenty times a second while blocks come in, which is as smooth as half a second's fade needs: sent every
      // frame, the whole of it went to the graphics card nearly every frame of a ride. With none coming in, what changed is sent at once.)
      if (!rising.size || now - flushedAt > 50) { k.grown.flush(); flushedAt = now; }
      vegetationUniforms.uTime.value = seconds;
    },
    *plant(px, pz, size, afar) {
      const trees: WorldTree[] = [], mine: InstancedMesh[] = [], [ax, az, bx, bz] = g.box, QUARTER = size / 4, share = afar || 1, larger = share ** -0.35;
      // (Those left out passed over before anything is asked of the ground: the same ones each time.)
      const some = share < 1 ? { ...g, keepOff: (x: number, z: number) => { const s = Math.sin(x * 12.9898 + z * 78.233) * 43758.5453; return s - Math.floor(s) > share || g.keepOff(x, z); } } : g;
      let done = false;
      const letGoOf = () => { drop(mine); const held = new Set(mine); for (let i = standing.length - 1; i >= 0; i--) if (held.has(standing[i])) standing.splice(i, 1); };
      try {
        // (Those of the land about the run stand there already.)
        for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) { for (const t of treesIn(px + i * QUARTER, pz + j * QUARTER, QUARTER, some, depthAt)) if (t.x < ax || t.x > bx || t.z < az || t.z > bz) trees.push(share < 1 ? { ...t, tall: t.tall * larger } : t); yield; }
        // (A tile's painted trees in four, by its own corner: by a grid of their own, two hundred and twenty metres to a tile's five hundred, they
        // were in up to sixteen, most of them slivers, and each a call for every kind of tree: half of a frame's calls on a wooded hillside.)
        for (const m of stand(trees, afar !== false, { block: size / 2, from: [px, pz] })) { m.visible = false; mine.push(m); group.add(m); yield; }
        done = true;
      } finally { if (!done) letGoOf(); }
      return { trees, show: (on) => { for (const m of mine) { m.visible = on; if (on) standing.push(m); } }, dispose: letGoOf };
    },
    dispose() {
      drop(samples);
      // (As when another run's woods take the blocks over; and, were these the woods last grown, the map of what is grown cleared, so
      // that nothing is left holding on to them.)
      dropAll();
      if (k.active === self) { k.grown.clear(); k.grown.flush(); k.active = null; }
    },
  };
}
