/**
 * What the downhill run is skied on (`lab/slope.ts`): a land, with the snow's height at any point, the run's line through it (how far
 * along the run a point is and how far to its left), and what is seen of it.
 *
 * Two lands. The groomed slope the page began with: a plane falling at sixteen degrees, going on as far as it is ridden, firs either
 * side and its edges marked with poles. And a slice of a world (asked: "a 100m wide nearland slice of our actual winter gameworld
 * starting on high slopes at suitable location, no buildings or locations"), found in it and kept by `tools/skiRun.ts`
 * (`src/core/skiRun.ts`): the snow on the world's near land at a metre fifty metres either side of the run, the land about it at four
 * metres and the country round about at sixteen, in winter: snow on all of it but where the ground is too steep for snow to lie, the
 * lakes frozen, and trees where the world has woods. Scene coordinates are the world's, less the run's top.
 */
import { coreOf, type Met, stoutOf } from './slopeGive';
import { Roads } from './slopeRoads';
import { River } from './slopeRiver';
import { Trains } from './slopeTrain';
import {
  BufferAttribute, BufferGeometry, Color, ConeGeometry, CylinderGeometry, DataTexture, Group, InstancedInterleavedBuffer, InstancedMesh, InterleavedBufferAttribute, LinearFilter, type Material, Matrix4, Mesh,
  MeshStandardMaterial, Object3D, PlaneGeometry, Quaternion, RedFormat, RGFormat, type Texture, UnsignedByteType, Vector3,
} from 'three';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import { MeshStandardNodeMaterial } from 'three/webgpu';
import { abs, cameraPosition, dFdx, dFdy, distance, length, float, mix, normalLocal, positionLocal, positionWorld, smoothstep, step, texture, uv, vec2, vec3 } from 'three/tsl';
import { clearFarWoods, clearGroundMarks, FAR_WOODS, glinting, markedGround, setFarWoods, setGroundMarks, snowGlints } from '../src/render/siteMaterial';
import { type House, ICE_ABOVE, type RealGround } from '../src/core/realGround';
import { type Houses, makeHouses } from './slopeHouses';
import { makeModels } from './slopeModels';
import type { Model } from '../src/core/realModels';
import { makeVines, type Vines } from './slopeVines';
import { MeshBuilder } from '../src/render/geom/meshBuilder';
import { fbm2, Rng } from '../src/core/rng';
import { type Grid, gridAt, gridGet, gridHasBox, halved, type SkiSlice, unpackFine } from '../src/core/skiSlice';
import { fineLandWasm, fineRockWasm, initProcgen } from '../src/procgen/wasm';
import { FIT_SMALL, FIT_TILE, fitSmall, fitTile } from './slopeMesh';
import { finerOf, streamTiles, type Tile, type TileKind, type TileMade, type Tiles } from './slopeTiles';
import { type FarWoods, farWoods } from './slopeFarWoods';
import { forestShare, type RealWoods, squareOf } from '../src/core/realWoods';
import { plainWoods, SPOTS, treeSpots, WOODS_PAINTED } from './slopePlainTrees';
import { sliceWoods, type Woods, type WoodsGround } from './slopeTrees';
import { boulderMaterial, sliceRocks } from './slopeRocks';

/** How many pieces of the country each way lie in one mesh (`Heap`). */
const HEAPED = 5;
/** A piece of the land that is drawn or not by itself, whatever else lies in its mesh. */
interface Piece { show(on: boolean): void }
/**
 * Pieces of land in one mesh, each hidden by itself where finer land lies over it: its triangles left out of what is drawn. (A mesh to each had
 * been half of all that was asked of the graphics card in a frame of Lyngen, some of them five hundred triangles.)
 */
class Heap {
  builder = new MeshBuilder(4096);
  private readonly spans: { from: number; to: number; on: boolean }[] = [];
  private from = 0;
  private mesh: Mesh | null = null;
  private all: Uint16Array | Uint32Array | null = null;
  private stale = false;
  /** What has been laid in it since the last, as a piece. */
  piece(): Piece {
    const span = { from: this.from, to: (this.from = this.builder.indexCount), on: true };
    this.spans.push(span);
    return { show: (on) => { if (span.on === on) return; span.on = on; if (this.mesh) { this.stale = true; this.mesh.visible = this.spans.some((s) => s.on && s.to > s.from); } } };
  }
  laid(made: (B: MeshBuilder) => Mesh): Mesh {
    const mesh = (this.mesh = made(this.builder)), geometry = mesh.geometry;
    // (Its points are the mesh's now: not to be kept twice.)
    this.builder = null!;
    // (What is drawn is put together anew as it is next drawn, however many of its pieces have come and gone since.)
    this.stale = this.spans.some((s) => !s.on);
    mesh.onBeforeRender = () => {
      if (!this.stale) return;
      this.stale = false;
      const index = geometry.index!, out = index.array as Uint16Array | Uint32Array;
      this.all ??= out.slice();
      let n = 0;
      for (const s of this.spans) if (s.on) { out.set(this.all.subarray(s.from, s.to), n); n += s.to - s.from; }
      geometry.setDrawRange(0, n); index.needsUpdate = true;
    };
    return mesh;
  }
}

/** Where a point lies against the run: how far along it (`s`), how far to its left (`left`), and which way the run goes there. */
export interface Frame { s: number; left: number; dx: number; dz: number }

export interface Land {
  /** What it is called (and shortly), and what the run is like, for the page to say. */
  name: string; short: string; about: string;
  /** Which run it is, by its slice's name (none, the groomed slope): what is kept by run, its extra kickers among it. */
  run?: string;
  /** How long the run is, horizontally (`Infinity` for one that goes on); how far either side of its line its snow reaches. */
  length: number; half: number;
  /** How deep loose snow lies on its path, 0 to 1, where it is not groomed (`LOOSE`). */
  loose?: number;
  /**
   * How far below the run's top a point `y` high lies, in metres of height as the world has it (a slice's land above some height
   * having been brought lower); and how far below it the run's foot lies (`Infinity` for a slope that goes on).
   */
  drop(y: number): number; fall: number;
  /** Where the skiable path's edges are `s` along the run: how far to the left of its line each lies (the right edge less than nothing). */
  edges(s: number): [number, number];
  /** The snow's height at a point of the scene. */
  height(x: number, z: number): number;
  /**
   * How much snow lies at a point as it is drawn: 1, snow; 0, the mountain's stones, bare where it is too steep for snow to lie;
   * between, its ragged edge. (None given, snow everywhere.)
   */
  snowAt?(x: number, z: number): number;
  /**
   * The tree nearest a body `r` metres across its middle at (`x`, `z`) that it is into, if one is: where its trunk stands, how far out
   * from it its trunk and the dense lower boughs about it reach, and how tall it is. (Only off the piste: none stands on the run.)
   * `firm`: what stops one, a stout tree's trunk alone, its boughs giving way, and none of those thin enough to give (`slopeGive.ts`).
   */
  /** The nearest tree, or house's wall, within `r` metres; `of`, the house itself, one and the same all along its walls. */
  treeNear?(x: number, z: number, r: number, firm?: boolean): { x: number; z: number; r: number; tall: number; house?: boolean; of?: { x: number; z: number } } | null;
  /** The trees standing within `r` metres of a point, for steering between them. */
  treesAbout?(x: number, z: number, r: number): Met[];
  /** Where this land's own scene begins in the world it is cut from, metres east and south (for saying where in the world a place is). */
  origin?: [number, number];
  /** Whether a point can be ridden, off the piste: on the land drawn about the run (none given, anywhere). */
  roam?(x: number, z: number): boolean;
  /** Where a point lies against the run; `hint`, the `s` of a point near it, makes it quicker. */
  frame(x: number, z: number, hint?: number): Frame;
  /** The point `s` along the run and `left` to its left, and which way the run goes there. */
  at(s: number, left: number): { x: number; z: number; dx: number; dz: number };
  /** Whether a kicker may be built with its foot at (`s`, `left`): the land after its lip falls away enough to land on. */
  kickable(s: number, left: number, length: number, least?: number): boolean;
  /** What is seen of it, and keeping that about a point as it moves (the groomed slope's goes on with the skier). */
  group: Group;
  keepAbout(x: number, z: number, high?: number, room?: number): void;
  /** Whether its finer ground is being laid now. */
  laying?(): boolean;
  /**
   * Whether it may be gone about in, away from its run as far as its land goes (`slopeTiles.ts`), and not only out past the poles for a
   * moment: `roam` then says no more than whether the ground there has come. And how that ground comes and goes, for scripts.
   */
  open?: boolean;
  tileStats?(): ReturnType<Tiles['stats']>;
  /** What stands on a land that has none: its country's woods, its houses and its vines, for scripts. */
  standing?(): Record<string, unknown>;
  /** On open land: whether there is, or will be, ground to go about on at a point; and whether it has come. */
  lands?(x: number, z: number): boolean;
  tilesCome?(x: number, z: number): boolean;
  /** Whether the road at a point is no more than a footpath; and the nearest road (no footpath) to a point: where on it, and which way it goes. */
  trodden?(x: number, z: number): boolean;
  nearRoad?(x: number, z: number, reach: number, paved?: boolean): { x: number; z: number; way: number; paved: boolean } | null;
  /** Where the road at a point goes, for a buggy to follow (`Roads.ahead`). */
  roadAhead?(x: number, z: number, y: number, dx: number, dz: number, look: number): { x: number; z: number } | null;
  /** Whether a point is on a road: ploughed, so no loose snow to sink into. */
  onRoad?(x: number, z: number): boolean;
  /** Its river, on a land that has one laid; and whether a point is in its water, and not on a bridge over it. */
  river?: River;
  /** The trains on its railway, and its stations (`slopeTrain.ts`), on a land that has them. */
  trains?: Trains;
  wet?(x: number, z: number): boolean;
  /** How high the snow is drawn at a point off the run's own snow (its triangles stand off the land by up to `FIT_WITHIN`); nothing where that is not known. */
  drawnAt?(x: number, z: number): number;
  /** The one riding, at a point and a height, held between the walls of the tunnel it is in, if it is in one; `null`, not. And the eye held in it: how dark it is there. */
  goIn?(x: number, z: number, y: number): { x: number; z: number; touched: boolean; dx: number; dz: number } | null;
  eyeIn?(eye: { x: number; y: number; z: number }): number;
  /** The box of all of it that is drawn, mountains beyond what is gone about in and all: its least corner and its greatest. */
  bounds?: [number, number, number, number];
  /** Draws what is near the eye at (`x`, `z`) finely and the rest coarsely, where the land is made so. */
  lod?(x: number, z: number, detail?: TerrainLod | TerrainLodSpec): void;
  /** How many of the run's tiles are currently drawn finely, kept in memory, and in total. */
  lodStats?(): { fine: number; loaded: number; total: number; within: number; kept: number };
  /**
   * Lets go of what it has made, on the graphics card and off it, once another land is shown in its place: a run's land, drawn with
   * the game's materials, is some hundred megabytes of shapes, and kept, each run visited added to what the page held. (Made again
   * from its slice if it is wanted again.)
   */
  dispose?(): void;
  /** Grows the woods about the eye, where the land has the game's own trees (`slopeTrees.ts`); `seconds`, the page's clock, for the wind. */
  trees?(eye: Vector3, seconds: number): void;
  /** How far the air's haze begins and is whole; where the sun is (towards it); and how strong the sky's light is. */
  fog: [number, number]; sun: [number, number, number]; sky: number;
  /** How high the far land's woods reach while it is shown (`uFarTrees`), where not as high as any land's (`FAR_WOODS`). */
  farWoods?: number;
  /** The mountains' own shadows as its sun casts them over it (`ridgeShade`), where it has them. */
  shade?: RidgeShade;
  /** The evening's sun over it, and the shadows it casts then, worked out when they are first asked for (`WEATHER.evening`). */
  evening?: { sun: [number, number, number]; shade: () => RidgeShade };
  /**
   * The ways down a run that parts in two (its slice's `branches`, `FORKS` in `tools/skiRun.ts`), each to be asked of itself (`LandWay`):
   * the first its own, each other the run it is (by its slice's name), from where it parts from the first. What is laid on the run, or
   * comes along it, keeps to the way it is on and asks that way of it, not the land; the land's own `frame`, `at`, `edges`, `length` and
   * `kickable` are those of the way the skier rides (`way`, `setWay`), which only the ride changes. And the way whose path a point is
   * on, or nearest (`wayAt`). None for a run of one way.
   */
  ways?: LandWay[];
  way?(): number;
  setWay?(w: number): void;
  wayAt?(x: number, z: number): number;
}
/**
 * One way down a run that parts (`Land.ways`): its name (none, the run's own), where it parts from the first, how long it is, and where a
 * point lies against it, its path's edges, a point along and across it, and where a kicker may be built on it, as the land has them
 * for the way ridden.
 */
export interface LandWay extends Pick<Land, 'length' | 'frame' | 'at' | 'edges' | 'kickable'> { id?: string; from: number }

/** How far out the run's snow is drawn at a metre, and how far back fine tiles are kept before letting them go. */
export type TerrainLod = 'low' | 'normal' | 'high' | 'ultra';
export interface TerrainLodSpec { within: number; kept: number; perTurn: number }
export const TERRAIN_LOD: Record<TerrainLod, TerrainLodSpec> = {
  low: { within: 60, kept: 220, perTurn: 1 },
  normal: { within: 120, kept: 500, perTurn: 2 },
  high: { within: 260, kept: 750, perTurn: 3 },
  ultra: { within: 480, kept: 1100, perTurn: 4 },
};

/** A way down a run that parts from its own, as its slice carries it (`branches`, written by `tools/skiRun.ts`). */
export interface Branch { id: string; from: number; run: SkiSlice['run'] }

/**
 * Where the mountains shade the land from the sun (asked: "find ways to improve graphics by all means in this game with as little
 * negative performance impact as possible"): the sun's shadows are kept only some fourteen metres about the skier, and beyond them a
 * slope was dark only where it faced away from the sun; a ridge cast no shadow over the valley below it, nor a peak over the slopes
 * about its foot, and the land seen from a run, its glens and spurs under a sun low across them, was lit as though each slope stood
 * alone. Each run's sun stands still, so its shadows are worked out once, as the run is laid, and read as a picture: a sheet of how much
 * of the sun each point has (none to all), laid over the country at sixteen metres and over the land about the run at four.
 *
 * Worked out in one sweep across each grid, the side toward the sun first: the height above each point under which the sun cannot
 * reach, the higher of its own height and that of the point before it toward the sun less the fall of a ray of sunlight from there to
 * here; a point under it is in shadow. Over the land about the run, what lies before it toward the sun is the country's, as worked out
 * for it. A few tens of milliseconds for a run; nothing to draw but one more look at a picture for each point of what the sun lights
 * (`slope.ts`). The heights are the slice's, as the land is drawn, not the world's own (`worldHeight`, which the land's shading takes
 * its slopes from): the ridges seen cast shadows as long as they stand high, and the runs keep their sun (by the world's heights, twice
 * as high above three hundred metres, the Warden's Spur was ridden four fifths of the way in shadow, Ashbridge half of it).
 */
export interface RidgeShade {
  /**
   * The country's and the land about the run's, coarse to fine: each how much of the sun its points have (0 to 255, by rows, `nx` of
   * them by `nz`), and the box it covers (west, north, across, down). Drawn from a picture of `slope.ts`'s own, which they are laid in.
   */
  maps: { lit: Uint8Array; nx: number; nz: number; box: [number, number, number, number] }[];
}
export function ridgeShade(far: Grid, near: Grid, sun: [number, number, number]): RidgeShade {
  const flat = Math.hypot(sun[0], sun[2]), dx = sun[0] / flat, dz = sun[2] / flat, rise = sun[1] / flat;
  /** One grid swept: its heights, and what is cast over it from beyond it toward the sun (by where, in the scene). */
  const sweep = (g: Grid, H: Float32Array, beyond: (x: number, z: number) => number) => {
    const { nx, nz, cell } = g, alongX = Math.abs(dx) >= Math.abs(dz);
    // (Stepped a lattice line at a time along whichever way the sun lies more nearly, toward the sun, and across it by as much as the
    // sun's way leans across: a point's neighbour toward the sun is between two points of the line before, and blended from them.)
    const na = alongX ? nx : nz, nb = alongX ? nz : nx, pa = alongX ? dx : dz, pb = alongX ? dz : dx;
    const da = pa > 0 ? 1 : -1, db = pb / Math.abs(pa), drop = (cell / Math.abs(pa)) * rise;
    const at = (a: number, b: number) => (alongX ? b * nx + a : a * nx + b);
    const top = new Float32Array(nx * nz), lit = new Uint8Array(nx * nz);
    // (Shaded only where the light is cut off by more than a quarter of a cell, and wholly by three quarters more: so that a slope
    // facing the sun at nearly its own height is not speckled by the lattice, and a shadow's edge is soft over a few metres.)
    const bias = cell * 0.25, soft = cell * 0.75;
    for (let k = 0; k < na; k++) {
      const a = da > 0 ? na - 1 - k : k, up = a + da;
      for (let b = 0; b < nb; b++) {
        const h = H[at(a, b)], bu = b + db;
        let s: number;
        if (up < 0 || up >= na || bu < 0 || bu > nb - 1) s = beyond(g.x0 + (alongX ? up : bu) * cell, g.z0 + (alongX ? bu : up) * cell);
        else {
          const b0 = Math.floor(bu), t = bu - b0, b1 = Math.min(nb - 1, b0 + 1);
          s = top[at(up, b0)] * (1 - t) + top[at(up, b1)] * t;
        }
        s -= drop;
        lit[at(a, b)] = Math.round(255 * Math.min(1, Math.max(0, 1 - (s - h - bias) / soft)));
        top[at(a, b)] = Math.max(h, s);
      }
    }
    return { top, lit };
  };
  const heights = (g: Grid, fallback: (x: number, z: number) => number) => {
    const H = new Float32Array(g.nx * g.nz);
    for (let j = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++) {
      const v = g.data[j * g.nx + i];
      H[j * g.nx + i] = Number.isNaN(v) ? fallback(g.x0 + i * g.cell, g.z0 + j * g.cell) : v;
    }
    return H;
  };
  const country = sweep(far, heights(far, () => 0), () => -Infinity);
  const farTop: Grid = { ...far, data: country.top };
  const about = sweep(near, heights(near, (x, z) => { const h = gridAt(far, x, z); return Number.isNaN(h) ? 0 : h; }), (x, z) => { const s = gridAt(farTop, x, z); return Number.isNaN(s) ? -Infinity : s; });
  const map = (g: Grid, lit: Uint8Array) => {
    // (Each point of the lattice the middle of a texel of the picture.)
    return { lit, nx: g.nx, nz: g.nz, box: [g.x0 - g.cell / 2, g.z0 - g.cell / 2, g.nx * g.cell, g.nz * g.cell] as [number, number, number, number] };
  };
  return { maps: [map(far, country.lit), map(near, about.lit)] };
}

/**
 * How much more snow lies over the mountains than their slices were made for, in metres (asked: "What if we added 1m more snow overall"):
 * their hollows filled by it (`hm_proc_fine.c`), steeper faces holding it, near and far (`uSnow`, `uFarMore`), the trees and the boulders
 * standing the deeper in it. The pistes as they were. The native game's is `HM_SNOW_DEEPER`. (`?deep=0` for pictures without.)
 */
export const DEEPER = Math.min(3, Math.max(0, Number(new URLSearchParams(location.search).get('deep') ?? 1) || 0));
/** How far the land about the runs may stand from the triangles it is drawn with, in metres (`fitTile`; `?fit=`). */
const FIT_WITHIN = 0.7;
/** And a tile whose rock is broken at two metres. */
const BROKEN_WITHIN = 0.45;
/** And of a tile as the survey has it at two metres, and at one: close by, where a hand's breadth shows. */
const FINE_WITHIN = [0.3, 0.16] as const;
/** How far those of the country's finer tiles that are only looked at, and of the country itself in its pieces, keep to it, metres. */
const FAR_TILE_WITHIN = 1.2, COUNTRY_WITHIN = 2;
/** And how far the mountains beyond the country may (`SkiSlice.wide`): less than a point of the picture, from as near as they are ever seen. */
const BEYOND_WITHIN = 4;
const smooth01 = (t: number) => { const c = Math.min(1, Math.max(0, t)); return c * c * (3 - 2 * c); };

// -------------------------------------------------------------------------------------------------------------- how high the woods reach

/**
 * How high the woods reach on a land's mountain, in metres of its world, where they reach higher than the world's cover has them, by
 * the world each land is cut from (asked: "there used to be more forests"). The resort's world was grown, its mountains made twice as
 * large, and the world's cover keeps its woods below some 300 metres, under nearly all of the land about the pistes; the rest of what
 * is low and gentle there it calls heath, or, being steeper than the world it was grown from, rock. Here the woods stand on the lower
 * slopes about Threewaters and thin out up the mountain. In Lyngen and on Senja, seventy degrees north, they give out lower. (`WOODS_UP` in `native/src/hm_world.c` too.)
 */
const WOODS_UP: Record<string, number> = { g2: 520, lyngen: 380, senja: 380, kilpisjarvi: 620 };
/** The worlds whose woods are birch to the treeline (`BIRCHES` in `slopeTrees.ts`). */
const BIRCH_WOODS = new Set(['lyngen', 'senja', 'kilpisjarvi', 'ahr']);
/** And those where what is bare among them is oak and beech instead (`OAKS` there). */
const OAK_WOODS = new Set(['ahr']);
/**
 * Where the wind off the open sea keeps the steep faces bare (`uBlown`), by how much: Senja's, which in every photograph of them in winter are
 * dark rock streaked with snow, had been white to their tops. Saana's cliffs, a dark band round it over the snow, by less.
 */
export const BLOWN: Record<string, number> = { senja: 1, kilpisjarvi: 0.6 };
/**
 * A run left as the snow fell (asked: "can we have a bit deeper snow ungroomed piste here, but still have the jumps/kickers"): how deep
 * the loose snow on its path is to ride, as a share of what lies off a groomed one (`DEEP` in `slope.ts`), and no grooming drawn on it.
 */
const LOOSE: Record<string, number> = { lyngen: 0.45, senja: 0.45, kilpisjarvi: 0.45 };
/**
 * Trees on the run itself (asked: "the trees can also extend a bit more on the path, so there can be some sense of skiing between the
 * trees"): where its line lies `s` down it (to the left of the land's own), and how far to either side of that none stands. From there
 * out they come in thicker, from `GLADE.few` of a wood's to all of it at the path's edge.
 */
export interface Glade { line(s: number): number; clear(s: number): number }
const GLADE = { few: 0.16 };
/** Where the far land's woods reach on any other land, in metres of the world (`FAR_WOODS`). */
const FAR_WOODS_AT = 60 + FAR_WOODS * 600;

/**
 * The world's cover with woods laid on wherever the far land paints them (`woodLine` in `makeFarMaterial`) with its woods reaching
 * `up` metres: on low ground, higher up the hollows than on the spurs, not where it is steep, their edge ragged. As the far land's own,
 * but for the raggedness, worked out here once for each point of the cover's lattice and not for each point of the picture; never on
 * water, its shore or a marsh. The trees stand by it, and the native game paints its far woods by it (`woods_reaching` in
 * `native/src/hm_world.c`, which must give the same).
 */
function woodsReaching(far: Grid, cover: Uint8Array, up: number, worldHeight: (h: number) => number, worldSlope: (h: number) => number): Uint8Array {
  const out = cover.slice(), { nx, nz, cell } = far, line = (up - 60) / 600;
  const H = (i: number, j: number) => far.data[Math.max(0, Math.min(nz - 1, j)) * nx + Math.max(0, Math.min(nx - 1, i))];
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const k = j * nx + i, y = H(i, j);
    if (out[k] <= 3 || out[k] === COVER.forest || Number.isNaN(y)) continue;
    const l = H(i - 1, j), r = H(i + 1, j), u = H(i, j - 1), d = H(i, j + 1), s = worldSlope(y);
    const gx = (s * (r - l)) / (2 * cell), gz = (s * (d - u)) / (2 * cell);
    const hollow = Math.min(1, Math.max(-1, (((l + r + u + d) / 4 - y) / cell) * 9));
    const high = Math.min(1.3, Math.max(0, (worldHeight(y) - 60) / 600));
    const ragged = fbm2((far.x0 + i * cell) * 0.03, (far.z0 + j * cell) * 0.03, 3, 61) - 0.5;
    const steep = 1 - smooth01((1 / Math.hypot(gx, 1, gz) - 0.52) / 0.22);
    if (smooth01((line - high + hollow * 0.13 + ragged * 0.42) / 0.05) * (1 - 0.85 * steep) > 0.5) out[k] = COVER.forest;
  }
  return out;
}

// ------------------------------------------------------------------------------------------------------------------- the groomed slope

/** The groomed slope: a plane falling at sixteen degrees down +z, going on as far as it is ridden. */
export function groomedLand(snowMap: Texture, powderMap: Texture): Land {
  const ANGLE = (16 * Math.PI) / 180, tan = Math.tan(ANGLE);
  const FALL = new Vector3(0, -Math.sin(ANGLE), Math.cos(ANGLE)), LEFT = new Vector3(1, 0, 0);
  const onSlope = (down: number, left: number) => new Vector3().addScaledVector(FALL, down).addScaledVector(LEFT, left);
  const group = new Group();
  // The snow: a sheet moved along under the skier, so that the slope goes on; its pictures laid by where each point is, not on the
  // sheet, so that it is the same snow wherever the sheet has been moved to. Groomed between the poles, its corduroy a picture every
  // nine metres; beyond them loose snow, unlined, as off a world's run, coming in over the first six metres past the poles (asked:
  // "the groomed surface shouldn't be shown by the way off piste"; where the snow is deep to ride, `DEEP` in `slope.ts`).
  const W = 252, L = 720, paint = new MeshStandardNodeMaterial({ color: 0xffffff });
  const where = positionWorld.xz, loose = smoothstep(31, 37, abs(positionWorld.x));
  paint.colorNode = mix(texture(snowMap, where.div(9)), texture(powderMap, where.div(23)), loose);
  paint.roughnessNode = mix(float(0.92), float(0.95), loose);
  glinting(paint, snowGlints(mix(float(0.45), float(0.55), loose)));
  const snow = new Mesh(new PlaneGeometry(W, L), paint);
  snow.geometry.rotateX(-Math.PI / 2).rotateX(ANGLE);
  snow.receiveShadow = true;
  group.add(snow);
  // Beside the piste, firs on both sides and its edges marked with poles every twenty-five metres: a stretch of 300 metres of them,
  // laid three times, one after another, about wherever the skier is.
  const TILE = 300, tiles: Group[] = [];
  /** Where each fir of a stretch stands (down the slope and to its left), how far out its trunk and lower boughs reach, how tall it is. */
  const firSpots: { down: number; left: number; r: number; tall: number }[] = [];
  {
    const rng = new Rng('woods'), trees: Matrix4[] = [];
    for (let down = 0; down < TILE; down += rng.range(3, 7)) for (const side of [-1, 1]) {
      if (rng.chance(0.25)) continue;
      const h = rng.range(5, 11), left = side * rng.range(36, 100);
      firSpots.push({ down, left, r: 0.12 * h, tall: h });
      // (Turned each its own way, by where it stands, so as not to draw on the slope's random numbers.)
      trees.push(new Matrix4().compose(onSlope(down, left).add(new Vector3(0, -0.2, 0)), new Quaternion().setFromAxisAngle(new Vector3(0, 1, 0), (down * 7.3 + left * 3.1) % 6.28), new Vector3(h * 0.9, h * 0.86, h * 0.9)));
    }
    const marks: Matrix4[] = [];
    for (let down = 0; down < TILE; down += 25) for (const side of [-1, 1]) marks.push(new Matrix4().compose(onSlope(down, side * 30).add(new Vector3(0, 0.75, 0)), new Quaternion(), new Vector3(1, 1, 1)));
    // (The snowy firs of the world's runs, in tiers with snow on their boughs, in place of the plain green cones the slope had: asked,
    // "now find ways to improve visual impression without making the game much heavier"; some forty triangles more to a tree.)
    const firShape = snowyFir(3, 6, true), firPaint = new MeshStandardMaterial({ vertexColors: true, roughness: 0.9 });
    for (let k = 0; k < 3; k++) {
      const fir = new InstancedMesh(firShape, firPaint, trees.length), poles = new InstancedMesh(POLE, POLE_PAINT, marks.length);
      trees.forEach((m, i) => fir.setMatrixAt(i, m));
      marks.forEach((m, i) => poles.setMatrixAt(i, m));
      fir.castShadow = true;
      // (Moved as a whole: what is in it is not where its bounds were worked out.)
      fir.frustumCulled = poles.frustumCulled = false;
      const tile = new Group();
      tile.add(fir, poles);
      group.add(tile);
      tiles.push(tile);
    }
  }
  return {
    name: 'Groomed slope', short: 'groomed', about: 'a groomed slope at sixteen degrees', length: Infinity, half: 31,
    edges: () => [-31, 31],
    drop: (y) => -y, fall: Infinity,
    height: (_x, z) => -z * tan,
    frame: (x, z) => ({ s: z, left: x, dx: 0, dz: 1 }),
    at: (s, left) => ({ x: left, z: s, dx: 0, dz: 1 }),
    // (Each fir as it stands in every stretch of them, one after another down the slope: looked for in the stretch nearest.)
    treeNear: (x, z, r) => {
      const down = z / Math.cos(ANGLE);
      for (const t of firSpots) {
        const along = ((((down - t.down) % TILE) + TILE * 1.5) % TILE) - TILE / 2, dz = along * Math.cos(ANGLE);
        if (Math.hypot(x - t.left, dz) < t.r + r) return { x: t.left, z: z - dz, r: t.r, tall: t.tall };
      }
      return null;
    },
    kickable: () => true,
    group,
    keepAbout: (x, z) => {
      const down = z / Math.cos(ANGLE);
      snow.position.copy(onSlope(Math.round(down / 45) * 45 + 220, Math.round(x / 45) * 45));
      const first = Math.floor(down / TILE) * TILE - TILE;
      tiles.forEach((tile, k) => tile.position.copy(onSlope(first + k * TILE, 0)));
    },
    fog: [90, 520], sun: [-0.55, 0.75, -0.35], sky: 1.15,
  };
}

/** A piste's edge marker: an orange pole. */
const POLE = new CylinderGeometry(0.035, 0.035, 1.5, 6), POLE_PAINT = new MeshStandardMaterial({ color: 0xd9542b, roughness: 0.6 });

// ----------------------------------------------------------------------------------------------------------------- a slice of a world

/** What lies on the world's land (`COVER` in `src/core/world.ts`; the numbers it keeps, not the world's code, which the page does not need). */
const COVER = { sea: 0, lake: 1, shore: 2, pasture: 5, forest: 6, moor: 7, rock: 8, snow: 9 } as const;

/**
 * The game's own materials for land, in their winter forms (asked: "can we have some kind of optimized versions of the game side
 * landscape materials"): its ground drawn as only what shows of it under a full winter (`makeSnowMaterial`: snow, and the stones where
 * none lies), and its far country (`makeFarMaterial`), which paints its own woods, rock bands and snow; and the sky's colour, for the
 * light the land has from it.
 */
export interface GameLook {
  snow: Material; far: Material; sky: [number, number, number];
  /**
   * The snow as `snow`, but let go of in patches toward the near ground's edge, into the far land laid under it there
   * (`makeSnowMaterial`'s `edge`); without it, the near ground ends at its edge.
   */
  snowEdge?: Material;
  /**
   * Off the graphics card, how much snow the game's snow draws at a point that faces up by `up` (`snowLiesAt`): 1, snow; 0, stones.
   * (`face`: how high the point stands and which way it looks, for where on a steep face's form it lies.)
   */
  snowAt?: (up: number, x: number, z: number, face?: { y: number; nx: number; nz: number }) => number;
  /** How far the rock at a point stands out of the snow, in metres, the land about the runs laid so much higher there (`rockRiseAt`). */
  riseAt?: (up: number, x: number, z: number, face: { y: number; nx: number; nz: number }) => number;
}

type Snowed = ReturnType<typeof vec3>;
/**
 * The country's woods painted on it far off, where no trees are drawn (`slopePlainTrees.ts`): where they stand, on the country's lattice and,
 * past it, on the mountains' beyond, filled in once that is known; and a snow's colour with them over it.
 */
/** Where they come in on a land drawn in detail, metres off: under the last of its trees, which stand further out (`slopeFarWoods.ts`). */
const WOODS_PAINTED_FINE = [2600, 5000] as const;
function woodsPaint(powderMap: Texture, far: Grid, wide: Grid | null | undefined, birches: boolean, from: readonly [number, number] = WOODS_PAINTED_FINE, thick = 0) {
  const mapOf = (g: Grid) => {
    const t = new DataTexture(new Uint8Array(g.nx * g.nz), g.nx, g.nz, RedFormat);
    t.magFilter = t.minFilter = LinearFilter; t.unpackAlignment = 1; t.needsUpdate = true;
    return t;
  };
  const near = mapOf(far), past = wide ? mapOf(wide) : null, spots = treeSpots();
  const set = (t: DataTexture, cover: Uint8Array) => { const d = t.image.data as Uint8Array; for (let k = 0; k < d.length; k++) d[k] = cover[k] === COVER.forest ? 255 : 0; t.needsUpdate = true; };
  const p = positionLocal.xz, at = (t: Texture, g: Grid) => texture(t, p.sub(vec2(g.x0, g.z0)).div(g.cell).add(0.5).div(vec2(g.nx, g.nz))).r;
  const inside = (g: Grid) => { const q = p.sub(vec2(g.x0, g.z0)), w = (g.nx - 1) * g.cell, h = (g.nz - 1) * g.cell; return step(0, q.x).mul(step(q.x, w)).mul(step(0, q.y)).mul(step(q.y, h)); };
  return {
    /** Given no longer, if nothing else has been since. */
    take: () => clearFarWoods(near),
    fill: (cover: Uint8Array, beyond: Uint8Array | null) => { set(near, cover); if (past && beyond) set(past, beyond); },
    /** The same, given to the far land's own material, where that draws it. */
    give: () => {
      const of = (map: Texture, g: Grid) => { const sx = 1 / (g.nx * g.cell), sz = 1 / (g.nz * g.cell); return { map, at: [sx, sz, 0.5 / g.nx - g.x0 * sx, 0.5 / g.nz - g.z0 * sz] as [number, number, number, number] }; };
      setFarWoods({ spots, across: SPOTS, near: of(near, far), past: past && wide ? of(past, wide) : null, from, thick, tint: birches ? [0.36, 0.35, 0.36] : [0.2, 0.26, 0.25] });
    },
    over: (snowed: Snowed) => {
      // (Each tree a spot, and the woods thicker and thinner over a kilometre or so: as one tone laid over all of it, they were grey snow.)
      const trees = texture(spots, p.div(SPOTS)).r.mul(texture(spots, p.div(SPOTS * 9.7)).r.mul(0.5).add(0.75));
      const wood = past && wide ? mix(at(past, wide), at(near, far), inside(far)) : at(near, far);
      const thick = smoothstep(0.3, 0.7, wood).mul(smoothstep(0.74, 0.86, normalLocal.y)).mul(smoothstep(WOODS_PAINTED[0], WOODS_PAINTED[1], distance(cameraPosition, positionWorld)));
      return mix(snowed, birches ? vec3(0.36, 0.35, 0.36) : vec3(0.2, 0.26, 0.25), thick.mul(trees).mul(0.85));
    },
    dispose: () => { near.dispose(); past?.dispose(); spots.dispose(); },
  };
}

/** Where a land's glaciers and fields are, as its snow reads it: two bytes to a point of their lattice. */
function marksOf(g: RealGround): { map: Texture; at: [number, number, number, number] } {
  const n = g.nx * g.nz, d = new Uint8Array(2 * n), sx = 1 / (g.nx * g.cell), sz = 1 / (g.nz * g.cell);
  for (let k = 0; k < n; k++) { d[2 * k] = g.edge[k]; d[2 * k + 1] = g.kind[k]; }
  const map = new DataTexture(d, g.nx, g.nz, RGFormat);
  map.magFilter = map.minFilter = LinearFilter; map.unpackAlignment = 1; map.needsUpdate = true;
  return { map, at: [sx, sz, 0.5 / g.nx - g.x0 * sx, 0.5 / g.nz - g.z0 * sz] };
}

/** A land's two materials where it is drawn simply: snow, and bare rock where it is too steep for it to lie (as `gridMesh` has it), told by how each point faces. */
function plainLook(powderMap: Texture, far: Grid, wide: Grid | null | undefined, birches: boolean, blown: number): { look: GameLook; fill(cover: Uint8Array, beyond: Uint8Array | null): void; dispose(): void } {
  const paint = woodsPaint(powderMap, far, wide, birches);
  const of = (across: number, glints: boolean) => {
    const m = new MeshStandardNodeMaterial({ color: 0xffffff, roughness: 0.95 }), white = vec3(0.871, 0.913, 0.977), rock = vec3(0.34, 0.33, 0.32).mul(1 - 0.4 * blown);
    m.colorNode = paint.over(texture(powderMap, positionLocal.xz.div(across)).rgb.mul(mix(rock, markedGround(white, positionWorld, length(vec2(length(dFdx(positionWorld.xz)), length(dFdy(positionWorld.xz))))).rgb as unknown as Snowed, smoothstep(0.616 + 0.07 * blown, 0.788 + 0.05 * blown, normalLocal.y))) as unknown as Snowed);
    if (glints) glinting(m, snowGlints(float(0.45)));
    return m;
  };
  const snow = of(23, true), land = of(61, false);
  return { look: { snow, far: land, sky: [0.5, 0.6, 0.75] }, fill: paint.fill, dispose: () => { snow.dispose(); land.dispose(); paint.dispose(); } };
}

/**
 * The land of a world's ski run (`SkiSlice`), its scene's origin at the run's top; drawn with the game's materials if they are given,
 * and then, if `woods` is given (its textures' size), with the game's own trees (`slopeTrees.ts`) in place of the same drawn simply (`slopePlainTrees.ts`).
 */
/**
 * (`pause`, if given: called now and then as it goes, with how far it has got (0 to 1), and waited on, so that the page can be drawn
 * between its parts, a loading screen's bar moved on, rather than held for the whole of it: asked, "can we have loading that doesn't
 * fully freeze the app and that shows more granular progress indication to the user?")
 */
export async function sliceLand(slice: SkiSlice, snowMap: Texture, powderMap: Texture, asked?: GameLook, woods?: number, pause?: (k: number) => Promise<void>, keepOff?: (x: number, z: number) => boolean, glade?: Glade, files?: string, roadFile?: ConstructorParameters<typeof Roads>[0] | null, forest?: RealWoods | null, dress?: { ground: RealGround | null; houses: House[] | null; models?: Model[] | null; vines?: Int16Array | null }): Promise<Land> {
  const [ox, oz] = slice.run.points[0], step = slice.run.step;
  const shift = (g: Grid): Grid => ({ ...g, x0: g.x0 - ox, z0: g.z0 - oz });
  /** The real forest, about the land's own middle as its grids are. */
  const real = forest ? { ...forest, x0: forest.x0 - ox, z0: forest.z0 - oz } : null;
  /** Its real glaciers and fields, a picture for the snow to read (`markedGround`), and its real buildings (`slopeHouses.ts`), where it has them. */
  const laidOut = dress?.ground ? { ...dress.ground, x0: dress.ground.x0 - ox, z0: dress.ground.z0 - oz } : null, marksMap = laidOut && files !== undefined && slice.tiles ? marksOf(laidOut) : null;
  setGroundMarks(marksMap);
  const inField = (x: number, z: number) => { if (!laidOut) return false; const i = Math.round((x - laidOut.x0) / laidOut.cell), j = Math.round((z - laidOut.z0) / laidOut.cell); return i >= 0 && j >= 0 && i < laidOut.nx && j < laidOut.nz && laidOut.edge[j * laidOut.nx + i] > 132 && height(x, z) < ICE_ABOVE; };
  const snow = shift(slice.snow), near = shift(slice.near), far = shift(slice.far), wide = slice.wide && shift(slice.wide);
  // (Drawn simply, a land that has finer tiles is the same open mountain, its meshes, tiles and roads as the detailed one's, in two plain
  // materials: asked, of a phone, "i cant find the buggy or helicopter in simple snow mode". Without the rock broken finer, the boulders or
  // the detailed woods, which are what it cost.)
  const simple = !asked && slice.tiles && files !== undefined ? plainLook(powderMap, far, wide, BIRCH_WOODS.has(slice.world), BLOWN[slice.world] ?? 0) : null, game = asked ?? simple?.look;

  /** The snow at a metre on a smooth curve through the sixteen points about (Catmull and Rom's), where all of them are snow. */
  const catmull = (p0: number, p1: number, p2: number, p3: number, t: number) => p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)));
  const smoothSnow = (x: number, z: number): number => {
    const fx = x - snow.x0, fz = z - snow.z0, i = Math.floor(fx), j = Math.floor(fz);
    if (i < 1 || j < 1 || i > snow.nx - 3 || j > snow.nz - 3) return NaN;
    // (Its four rows each in a number of its own, not a list made for every height asked: this is asked more than anything else in the
    // game, by the ride, by every grain of snow in the air, by the views.)
    const tx = fx - i, tz = fz - j, s = snow.sparse;
    if (!s) {
      const d = snow.data, w = snow.nx;
      let k = (j - 1) * w + i;
      const r0 = catmull(d[k - 1], d[k], d[k + 1], d[k + 2], tx); k += w;
      const r1 = catmull(d[k - 1], d[k], d[k + 1], d[k + 2], tx); k += w;
      const r2 = catmull(d[k - 1], d[k], d[k + 1], d[k + 2], tx); k += w;
      const r3 = catmull(d[k - 1], d[k], d[k + 1], d[k + 2], tx);
      return catmull(r0, r1, r2, r3, tz);
    }
    const li = i & 63, lj = j & 63;
    if (li >= 1 && li <= 61 && lj >= 1 && lj <= 61) {
      const tile = s.tiles[(j >> 6) * s.tx + (i >> 6)];
      if (!tile) return NaN;
      let k = ((lj - 1) << 6) | li;
      const r0 = catmull(tile[k - 1], tile[k], tile[k + 1], tile[k + 2], tx); k += 64;
      const r1 = catmull(tile[k - 1], tile[k], tile[k + 1], tile[k + 2], tx); k += 64;
      const r2 = catmull(tile[k - 1], tile[k], tile[k + 1], tile[k + 2], tx); k += 64;
      const r3 = catmull(tile[k - 1], tile[k], tile[k + 1], tile[k + 2], tx);
      return catmull(r0, r1, r2, r3, tz);
    }
    const r0 = catmull(gridGet(snow, i - 1, j - 1), gridGet(snow, i, j - 1), gridGet(snow, i + 1, j - 1), gridGet(snow, i + 2, j - 1), tx);
    const r1 = catmull(gridGet(snow, i - 1, j), gridGet(snow, i, j), gridGet(snow, i + 1, j), gridGet(snow, i + 2, j), tx);
    const r2 = catmull(gridGet(snow, i - 1, j + 1), gridGet(snow, i, j + 1), gridGet(snow, i + 1, j + 1), gridGet(snow, i + 2, j + 1), tx);
    const r3 = catmull(gridGet(snow, i - 1, j + 2), gridGet(snow, i, j + 2), gridGet(snow, i + 1, j + 2), gridGet(snow, i + 2, j + 2), tx);
    return catmull(r0, r1, r2, r3, tz);
  };
  /** The land about the runs as it is drawn, ridden and stood on: its rock raised where it stands out of the snow (`risenUp`). */
  let nearGround: Grid = near;
  /** The country's finer tiles, as they come and go (`slopeTiles.ts`), on a land that has them. */
  let tiles: Tiles | null = null;
  /** And past the far land, the country under them, in its blocks. */
  let under16: Tiles | null = null;
  /** And the woods past the tiles. */
  /** All of the land at sixteen metres. */
  const farBox: [number, number, number, number] = [far.x0, far.z0, far.x0 + (far.nx - 1) * far.cell, far.z0 + (far.nz - 1) * far.cell];
  let outWoods: FarWoods | null = null;
  /** The country's height at a point: the far land's; past it, its block's, where that has come, or the mountains' beyond. */
  const countryAt = (x: number, z: number): number => {
    let h = gridAt(far, x, z);
    if (Number.isNaN(h) && under16) h = under16.height(x, z);
    if (Number.isNaN(h) && slice.blocks && wide) h = gridAt(wide, x, z);
    return h;
  };
  /** The real roads, on a land that has them (`slopeRoads.ts`): none over the run's own snow, nor just beside it. */
  const roads = roadFile && game ? new Roads(roadFile, ox, oz, (x, z) => [[0, 0], [9, 0], [-9, 0], [0, 9], [0, -9]].every(([a, b]) => Number.isNaN(gridAt(snow, x + a, z + b)))) : null;
  /** And its river, its bed in the land's own heights. */
  const river = roadFile?.rivers?.length ? new River(roadFile.rivers, ox, oz) : null, inRiver = (x: number, z: number) => !!river?.wet(x, z) && !roads?.at(x, z, 0.4);
  const trains = roads && roadFile?.trains ? new Trains(roadFile.trains, ox, oz, (x, z) => roads.railBored(x, z)) : null;
  // (Its buildings, stood clear of its roads.)
  const stood = dress?.houses?.flatMap((h) => { if (!roads) return [h]; const q = roads.clearOf({ ...h, x: h.x - ox, z: h.z - oz }); return q ? [{ ...q, x: q.x + ox, z: q.z + oz }] : []; });
  const houses: Houses | null = dress?.models && files !== undefined ? makeModels(dress.models, [ox, oz], !asked) : stood && files !== undefined && slice.tiles ? makeHouses(stood, [ox, oz], !asked) : null;
  /** The height of the ground; and as it is for the one riding, who may be in a tunnel under it, on its floor (`goIn`). */
  const heightHere = (x: number, z: number): number => { const y = roads ? roads.floor(x, z) : NaN; return y === y ? y : height(x, z); };
  const height = (x: number, z: number): number => {
    const h = smoothSnow(x, z);
    if (trains) { const on = trains.platform(x, z, besideRoads); if (on === on) return on; }
    if (roads && Number.isNaN(h)) { const on = roads.surface(x, z, besideRoads); if (on === on) return on; }
    return besideRoads(x, z, h);
  };
  /** The same, whatever road lies over it. */
  const besideRoads = (x: number, z: number, h = smoothSnow(x, z)): number => {
    if (Number.isNaN(h)) h = gridAt(snow, x, z);
    if (Number.isNaN(h)) h = Math.max(0, gridAt(nearGround, x, z));
    if (Number.isNaN(h) && tiles) h = Math.max(0, tiles.height(x, z));
    if (Number.isNaN(h)) h = countryAt(x, z);
    return Number.isNaN(h) ? 0 : h;
  };

  /**
   * A way down the run, from its line: where a point lies against it, its path's edges, a point along and across it. The run's own, and
   * on a run that parts in two (`branches`), each other way, from where it parts.
   */
  const wayOf = (run: SkiSlice['run'], id: string | undefined, from: number) => {
    const line = run.points.map(([x, z]) => [x - ox, z - oz] as [number, number]), n = line.length, length = (n - 1) * step;
    // Each stretch of the line: where it starts and which way it goes.
    const dirs = line.map((_, k) => {
      const [ax, az] = line[Math.max(0, Math.min(n - 2, k))], [bx, bz] = line[Math.max(1, Math.min(n - 1, k + 1))], l = Math.hypot(bx - ax, bz - az) || 1;
      return [(bx - ax) / l, (bz - az) / l] as [number, number];
    });
    // The line in groups of sixteen stretches, each by a circle about it: asked with no hint, a group whose circle lies further off than
    // another's far side cannot hold the nearest point, and is passed over. (Every stretch was gone through for each point asked of, and
    // that was most of the time it took to lay the land.)
    const GROUP = 16, groups: [number, number, number][] = [];
    for (let k0 = 0; k0 <= n - 2; k0 += GROUP) {
      const [cx, cz] = line[Math.min(n - 1, k0 + GROUP / 2)];
      let r = 0;
      for (let k = k0; k < Math.min(n - 1, k0 + GROUP); k++) for (const t of [0, step]) r = Math.max(r, Math.hypot(line[k][0] + dirs[k][0] * t - cx, line[k][1] + dirs[k][1] * t - cz));
      groups.push([cx, cz, r]);
    }
    /** Where a point lies against the line: the nearest point on it, from the stretches about `hint` if given. */
    const frame = (x: number, z: number, hint?: number): Frame => {
      // (About the nearer end, from well out past the top or the foot: looked along no stretch at all there, a skier a kilometre above
      // the top was taken to be stood at it.)
      const about = hint === undefined ? 0 : Math.max(0, Math.min(n - 2, Math.floor(hint / step)));
      const k0 = hint === undefined ? 0 : Math.max(0, about - 16), k1 = hint === undefined ? n - 2 : Math.min(n - 2, about + 16);
      let best = Infinity, out: Frame = { s: 0, left: 0, dx: dirs[0][0], dz: dirs[0][1] }, within = Infinity;
      if (hint === undefined) for (const [cx, cz, r] of groups) within = Math.min(within, Math.hypot(x - cx, z - cz) + r);
      for (let k = k0; k <= k1; k++) {
        // (Not the first and the last, whose line goes on past their circles.)
        if (hint === undefined && k % GROUP === 0 && k > 0 && k + GROUP < n - 1) {
          const [cx, cz, r] = groups[k / GROUP];
          if (Math.hypot(x - cx, z - cz) - r > within + 0.01) { k += GROUP - 1; continue; }
        }
        const [ax, az] = line[k], [dx, dz] = dirs[k], rx = x - ax, rz = z - az;
        // (Before the first stretch and past the last, the line goes on straight.)
        let t = (rx * dx + rz * dz) / step;
        if (k > 0) t = Math.max(0, t);
        if (k < n - 2) t = Math.min(1, t);
        const px = ax + dx * t * step, pz = az + dz * t * step, d = Math.hypot(x - px, z - pz);
        if (d < best) { best = d; out = { s: (k + t) * step, left: (x - px) * dz - (z - pz) * dx, dx, dz }; }
      }
      return out;
    };
    /** The skiable path's edges at `s` (from slices made before the path had its own edges, the snow's edge less four metres). */
    const piste = run.piste ?? line.map(() => [-(slice.half - 4), slice.half - 4] as [number, number]);
    const edges = (s: number): [number, number] => {
      const f = Math.max(0, Math.min(n - 1, s / step)), k = Math.min(n - 2, Math.floor(f)), t = f - k, [a, b] = piste[k], [c, d] = piste[k + 1];
      return [a + (c - a) * t, b + (d - b) * t];
    };
    const at = (s: number, left: number) => {
      const k = Math.max(0, Math.min(n - 2, Math.floor(s / step))), t = s / step - k, [ax, az] = line[k], [dx, dz] = dirs[k];
      const x = ax + dx * t * step, z = az + dz * t * step;
      return { x: x + dz * left, z: z - dx * left, dx, dz };
    };
    /** How far a place against the line lies outside its path, metres (less than nothing, inside), past its top and foot too. */
    const outside = (f: Frame) => { const [lo, hi] = edges(f.s); return Math.max(lo - f.left, f.left - hi, -4 - f.s, f.s - length - 4); };
    /**
     * As `frame`, from the stretches about `hint`; looked for along all of the line if the nearest found lies at the edge of those, where
     * the place may lie further on. (For what is asked again and again about the skier, on a run that parts: each way looked along all
     * of its line each time, several times a step of the ride.)
     */
    const near = (x: number, z: number, hint: number): Frame => {
      // (From past the top or the foot, along all of it: the end's own line goes on straight, and a place back beside the run was taken
      // to be out along that.)
      if (hint < 0 || hint > length) return frame(x, z);
      const f = frame(x, z, hint), k = Math.floor(hint / step), lo = Math.max(0, k - 16) * step, hi = (Math.min(n - 2, k + 16) + 1) * step;
      return (lo > 0 && f.s <= lo + 0.01) || (hi < length && f.s >= hi - 0.01) ? frame(x, z) : f;
    };
    return { id, from, length, frame, near, edges, at, outside, kickable: (s: number, left: number, kick: number, least?: number): boolean => kickableOn(at, length, s, left, kick, least) };
  };
  const ways = [wayOf(slice.run, undefined, 0), ...((slice as SkiSlice & { branches?: Branch[] }).branches ?? []).map((b) => wayOf(b.run, b.id, b.from))];
  let way = ways[0];
  const frame = (x: number, z: number, hint?: number) => way.frame(x, z, hint), edges = (s: number) => way.edges(s), at = (s: number, left: number) => way.at(s, left);
  /**
   * Of the ways down a run that parts, the one whose path a point is on or nearest, and where it lies against it: for what is drawn and
   * where the snow lies, alike whichever way is ridden. (`hints`, where the last point asked lay along each, to look about.)
   */
  const nearestWay = (x: number, z: number, hints?: number[]) => {
    // (`near`, not `frame`: past the end of the stretch looked along, a far way had seemed to be under the point.)
    const on = (w: number) => (hints ? ways[w].near(x, z, hints[w]) : ways[w].frame(x, z));
    let best = ways[0], f = on(0), out = best.outside(f);
    for (let w = 1; w < ways.length; w++) {
      const g = on(w), o = ways[w].outside(g);
      if (o < out) { best = ways[w]; f = g; out = o; }
    }
    return { w: best, f, out };
  };

  /** How steep the snow is about a point, in degrees, over `e` metres either way: alike whichever grid asks. */
  const steepAt = (x: number, z: number, e: number) => Math.atan(Math.hypot(height(x + e, z) - height(x - e, z), height(x, z + e) - height(x, z - e)) / (2 * e)) * (180 / Math.PI);
  /** A height of the slice as the world has it (undoing `squash` in `skiRun.ts`). */
  const sq = slice.run.squash, worldHeight = (h: number) => (!sq || h <= sq.above ? h : sq.above + (h - sq.above) / sq.keep);
  /**
   * How much steeper the world's own land is than the slice's at height `y` (where it was brought lower, by as much; or, its mountains
   * having been given their height back, `tools/sculpt.ts`, as much as that left it to be shaded by).
   */
  const steeper = sq ? sq.shade ?? 1 / sq.keep : 1, worldSlope = (y: number) => (!sq || y <= sq.above ? 1 : steeper);
  /** How steep the world's own land is where the slice's is `steep` degrees at height `y`. */
  const worldSteep = (steep: number, y: number) => (!sq || y <= sq.above ? steep : (Math.atan(Math.tan((steep * Math.PI) / 180) * steeper) * 180) / Math.PI);
  /** How high its woods reach, where higher than the world's cover has them (`WOODS_UP`). */
  const woodsUp: number | undefined = WOODS_UP[slice.world];

  /** The way whose path a point is on or nearest, as `nearestWay`, each looked along from where the last point asked lay (`near`). */
  const askHints = ways.map(() => 0);
  const nearestNow = (x: number, z: number) => {
    let best = ways[0], f = best.near(x, z, askHints[0]), out = best.outside(f);
    askHints[0] = f.s;
    for (let w = 1; w < ways.length; w++) {
      const g = ways[w].near(x, z, askHints[w]), o = ways[w].outside(g);
      askHints[w] = g.s;
      if (o < out) { best = ways[w]; f = g; out = o; }
    }
    return { w: best, f, out };
  };

  // How much snow lies at a point, as it is drawn (`Land.snowAt`), for the skis to know what they go over. With the game's snow, by its
  // own rule (`game.snowAt`), from how nearly the ground faces up there as the run's snow is made to (`nrm` in `gameMeshes`: over three
  // metres either way; off the skiable path, as steeply as the world's own land); drawn plainly, as `coloured` lays its rock.
  let snowHint = 0;
  const snowAt = (x: number, z: number) => {
    if (roads && (!Number.isNaN(roads.floor(x, z)) || roads.at(x, z))) return roads.snowAt(x, z);
    const y = height(x, z);
    let out: number;
    if (ways.length === 1) { const f = ways[0].near(x, z, snowHint); snowHint = f.s; out = ways[0].outside(f); } else out = nearestNow(x, z).out;
    const away = smooth01((out + 1) / 6);
    if (!game?.snowAt) return 1 - smooth01((worldSteep(steepAt(x, z, 4), y) - 38) / 14) * away;
    // (Over three metres either way on the run's own snow, eight on the land about it, as each is shaded, `nrm`.)
    const e = snowed(x, z) ? 3 : 8, k = away >= 0.5 ? worldSlope(y) : 1;
    const gx = (k * (height(x + e, z) - height(x - e, z))) / (2 * e), gz = (k * (height(x, z + e) - height(x, z - e))) / (2 * e);
    const l = Math.hypot(gx, 1, gz);
    return game.snowAt(1 / l, x, z, { y, nx: -gx / l, nz: -gz / l });
  };

  // ---- What is seen.
  const group = new Group(), rng = new Rng(`slice ${slice.world}`);
  const snowWhite = new Color(0.94, 0.96, 0.99), rock = new Color(0.34, 0.33, 0.32), ice = new Color(0.78, 0.85, 0.9), sea = new Color(0.09, 0.15, 0.21);
  const coverAt = (x: number, z: number) => {
    const i = Math.round((x - far.x0) / far.cell), j = Math.round((z - far.z0) / far.cell);
    return i < 0 || j < 0 || i >= far.nx || j >= far.nz ? coverPast(x, z) : slice.cover[j * far.nx + i];
  };
  /**
   * What the land past the far land is covered with, on the lattice of the mountains beyond it: its slice does not say, so it is told by how
   * high and how steep it is, as the far land's was (`coverAt` in `lyngen/tools/lyngen.ts`).
   */
  const wideCover = !(slice.blocks || real) || !wide ? null : (() => {
    const w = wide, out = new Uint8Array(w.nx * w.nz), H = (i: number, j: number) => { const v = w.data[Math.max(0, Math.min(w.nz - 1, j)) * w.nx + Math.max(0, Math.min(w.nx - 1, i))]; return v === v ? v : gridAt(far, w.x0 + i * w.cell, w.z0 + j * w.cell) || 0; };
    for (let j = 0, k = 0; j < w.nz; j++) for (let i = 0; i < w.nx; i++, k++) {
      const y = H(i, j);
      if (y < 0.4) { out[k] = COVER.sea; continue; }
      if (real && y >= 1.5 && forestShare(real, w.x0 + i * w.cell, w.z0 + j * w.cell, w.cell) >= 0.4) { out[k] = COVER.forest; continue; }
      const steep = (Math.atan(Math.hypot(H(i + 1, j) - H(i - 1, j), H(i, j + 1) - H(i, j - 1)) / (2 * w.cell)) * 180) / Math.PI, x = i * w.cell, z = j * w.cell;
      // (A little less steep than over the sixteen metres either way the far land's was told by.)
      out[k] = y < 2.5 ? COVER.shore : steep > 34 ? COVER.rock : y < 45 && steep < 5 ? COVER.pasture : !real && y < 380 + 50 * Math.sin(x / 170 + Math.sin(z / 230)) * Math.sin(z / 190) ? COVER.forest : y < 750 ? COVER.moor : COVER.snow;
    }
    return out;
  })();
  const coverPast = (x: number, z: number): number => {
    if (!wideCover || !wide || height(x, z) < 0.4) return COVER.sea;
    const i = Math.round((x - wide.x0) / wide.cell), j = Math.round((z - wide.z0) / wide.cell);
    return i < 0 || j < 0 || i >= wide.nx || j >= wide.nz ? COVER.sea : wideCover[j * wide.nx + i];
  };
  /**
   * A grid made a mesh: a point for each of its heights (`lift` moving some down out of sight under a finer grid over them), a
   * triangle pair for each square of four, its normals from the heights about each point, and its colour from how steep it is and
   * what lies there; with a skirt hanging from its outer edges, so that no crack shows where it meets the grid under it.
   */
  const gridMesh = (g: Grid, lift: (x: number, z: number) => number, uv: (x: number, z: number) => [number, number], skirt: number, coloured: boolean, off?: (x: number, z: number) => number, hole?: (x: number, z: number, cell: number) => boolean, fit?: { within: number; made: (geo: BufferGeometry) => void }) => {
    const idx = new Int32Array(g.nx * g.nz).fill(-1), pos: number[] = [], nor: number[] = [], col: number[] = [], uvs: number[] = [], index: number[] = [], other: number[] = [], kinds: boolean[] = [];
    const H = (i: number, j: number) => (i < 0 || j < 0 || i >= g.nx || j >= g.nz ? NaN : gridGet(g, i, j));
    const c = new Color();
    for (let j = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++) {
      const y = H(i, j);
      if (Number.isNaN(y)) continue;
      const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell;
      const l = H(i - 1, j), r = H(i + 1, j), u = H(i, j - 1), d = H(i, j + 1);
      const gx = ((Number.isNaN(r) ? y : r) - (Number.isNaN(l) ? y : l)) / ((Number.isNaN(r) || Number.isNaN(l) ? 1 : 2) * g.cell);
      const gz = ((Number.isNaN(d) ? y : d) - (Number.isNaN(u) ? y : u)) / ((Number.isNaN(d) || Number.isNaN(u) ? 1 : 2) * g.cell);
      const nl = Math.hypot(gx, 1, gz);
      idx[j * g.nx + i] = pos.length / 3;
      pos.push(x, y + lift(x, z), z);
      nor.push(-gx / nl, 1 / nl, -gz / nl);
      const [a, b] = uv(x, z);
      uvs.push(a, b);
      // (How far off the skiable path, 0 to 1: the path is groomed and white whatever lies under it, and beyond its edge the loose
      // snow, and the rock, come in over a few metres.)
      const away = off ? off(x, z) : 1;
      kinds.push(away > 0.5);
      if (coloured) {
        // Snow, but where it is too steep to lie (bare rock) or on water (frozen, or the open sea).
        const steep = steepAt(x, z, Math.max(4, g.cell / 2)), cv = coverAt(x, z);
        if (cv === COVER.sea && y < 0.5) c.copy(sea);
        else if (cv === COVER.lake) c.copy(ice);
        // (Bare rock where the world's own land is too steep for snow to lie: where the slice has its land brought lower, the steepness
        // it had. The skiable path's snow is groomed white whatever lies under it.)
        else c.copy(snowWhite).lerp(rock, smooth01((worldSteep(steep, y) - 38) / 14) * away);
        col.push(c.r, c.g, c.b);
      }
    }
    const v = (i: number, j: number) => (i < 0 || j < 0 || i >= g.nx || j >= g.nz ? -1 : idx[j * g.nx + i]);
    const whole = (i: number, j: number) => v(i, j) >= 0 && v(i + 1, j) >= 0 && v(i, j + 1) >= 0 && v(i + 1, j + 1) >= 0;
    const hang = (a: number, b: number) => {
      // (A strip down from the edge a–b, its normals as the edge's.)
      const base = pos.length / 3;
      for (const p of [a, b]) {
        pos.push(pos[p * 3], pos[p * 3 + 1] - skirt, pos[p * 3 + 2]);
        nor.push(nor[p * 3], nor[p * 3 + 1], nor[p * 3 + 2]);
        uvs.push(uvs[p * 2], uvs[p * 2 + 1]);
        if (coloured) col.push(col[p * 3], col[p * 3 + 1], col[p * 3 + 2]);
      }
      index.push(a, base, b, b, base, base + 1, a, b, base, b, base + 1, base);
    };
    // (In tiles, each with as few triangles as keep within so many metres of the land, and drawn only where it is in view: as one mesh of
    // every square, the land about Lyngen's run and its country were two million triangles a frame on a phone.)
    if (fit) {
      const T = FIT_TILE;
      for (let j0 = 0; j0 < g.nz - 1; j0 += T) for (let i0 = 0; i0 < g.nx - 1; i0 += T) {
        index.length = 0;
        if (!fitTile(i0, j0, fit.within, (i, j) => { const k = v(i, j); return k < 0 ? NaN : pos[k * 3 + 1]; }, (i, j) => i < g.nx - 1 && j < g.nz - 1 && whole(i, j) && !covered(g, i, j, hole),
          (ai, aj, bi, bj, ci, cj) => index.push(v(ai, aj), v(bi, bj), v(ci, cj)), (ai, aj, bi, bj) => hang(v(ai, aj), v(bi, bj)))) continue;
        const as = new Map<number, number>(), of: number[] = [], e = new Uint32Array(index.length);
        index.forEach((k, q) => { let n = as.get(k); if (n === undefined) { as.set(k, (n = of.length)); of.push(k); } e[q] = n; });
        const take = (from: number[], n: number) => { const a = new Float32Array(of.length * n); of.forEach((k, q) => { for (let c = 0; c < n; c++) a[q * n + c] = from[k * n + c]; }); return new BufferAttribute(a, n); };
        const piece = new BufferGeometry();
        piece.setAttribute('position', take(pos, 3)); piece.setAttribute('normal', take(nor, 3)); piece.setAttribute('uv', take(uvs, 2));
        if (coloured) piece.setAttribute('color', take(col, 3));
        piece.setIndex(new BufferAttribute(e, 1));
        piece.computeBoundingSphere();
        fit.made(piece);
      }
      return new BufferGeometry();
    }
    for (let j = 0; j < g.nz - 1; j++) for (let i = 0; i < g.nx - 1; i++) {
      if (!whole(i, j) || covered(g, i, j, hole)) continue;
      const a = v(i, j), b = v(i + 1, j), c2 = v(i, j + 1), d = v(i + 1, j + 1);
      // (A square with any corner of the other kind is of it: the path's edge falls a little outside its edge.)
      (kinds[a] || kinds[b] || kinds[c2] || kinds[d] ? other : index).push(a, c2, b, b, c2, d);
      if (skirt > 0) {
        if (!whole(i, j - 1)) hang(a, b);
        if (!whole(i, j + 1)) hang(c2, d);
        if (!whole(i - 1, j)) hang(a, c2);
        if (!whole(i + 1, j)) hang(b, d);
      }
    }
    const geo = new BufferGeometry();
    geo.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3));
    geo.setAttribute('normal', new BufferAttribute(new Float32Array(nor), 3));
    geo.setAttribute('uv', new BufferAttribute(new Float32Array(uvs), 2));
    if (coloured) geo.setAttribute('color', new BufferAttribute(new Float32Array(col), 3));
    // (Two kinds drawn with two materials: the first of the indices, then the other.)
    geo.setIndex([...index, ...other]);
    if (off) { geo.addGroup(0, index.length, 0); geo.addGroup(index.length, other.length, 1); }
    geo.computeBoundingSphere();
    return geo;
  };

  // The run's snow at a metre: the skiable path groomed, its corduroy laid along the run; beyond its edges loose snow, and bare rock
  // where it is too steep for snow to lie (each point's place against the line found from the last's).
  let hint = 0, last: Frame = { s: 0, left: 0, dx: 0, dz: 1 }, lastWay = ways[0];
  const hints = ways.map(() => 0);
  const pisteUv = (x: number, z: number): [number, number] => {
    if (ways.length > 1) {
      // (On a run that parts, against the way whose path it is on or nearest, each looked along from where its last point lay.)
      const { w, f } = nearestWay(x, z, hints);
      hints[ways.indexOf(w)] = f.s; last = f; lastWay = w;
      return [f.left / 9, f.s / 9];
    }
    // (Looked for along all of the line if the last point's place seems to have lost the way.)
    let f = frame(x, z, hint);
    if (Math.abs(f.left) > slice.half + 2) f = frame(x, z);
    hint = f.s; last = f;
    return [f.left / 9, f.s / 9];
  };
  // (None of it groomed where the snow lies loose, `LOOSE`: drawn simply, it had been lined; asked, "i see groomed piste corduroy surface
  // on the phone aspect screenshot above!")
  const offPiste = () => LOOSE[slice.world] ? 1 : smooth01((lastWay.outside(last) + 1) / 6);
  // The land about it at four metres, sunk a little out of sight under the run's snow; and the country at sixteen, sunk out of sight
  // under the land about the run. (Both drawn behind what lies over them where they meet, a little, so as not to flicker through it.)
  const plainUv = (x: number, z: number): [number, number] => [x / 23, z / 23];
  const underSnow = (x: number, z: number) => (Number.isNaN(gridAt(snow, x, z)) ? 0 : -1.2);
  const nearBox = [near.x0, near.z0, near.x0 + (near.nx - 1) * near.cell, near.z0 + (near.nz - 1) * near.cell];
  // Where the land about the run lies, which is not all of its box: a land of several pistes has each piste's own box of it and
  // nothing between them, the resort's some half of the box they lie in, and Lake Wall's seven tenths. (Taken for the whole box, the
  // country was left out under all of it, and the rest of the box was drawn by nothing: the sky seen through the mountainsides across
  // the valley, cut along straight lines, and from the air the pistes' snow alone over nothing; asked, "Plenty of transparent land".)
  // So, for each of its points, how far it is from the nearest that has no land, or from its box's edge: by steps of three to the
  // next point and four to the next across a corner, as far as it matters (some eighty points); none where it has no land itself.
  // (A hole cut in it is not its edge: a cave's, behind its mouth, `carve` in `slopeDungeon.ts`, a few points with land all round
  // them. Those count as land here, so that the country is not drawn across the cave's mouth, nor the skier kept thirty metres from
  // it, `roam`: taken for an edge, a skier riding down Ridgeway's line past its cave was put sixty metres off it.)
  const nearIn = new Uint8Array(near.nx * near.nz), HOLE = 100;
  {
    const { nx, nz, data } = near, d = nearIn, seen = new Uint8Array(nx * nz), stack: number[] = [], region: number[] = [];
    for (let k = 0; k < d.length; k++) d[k] = data[k] === data[k] ? 255 : 0;
    for (let k0 = 0; k0 < d.length; k0++) {
      if (d[k0] || seen[k0]) continue;
      // (All the points without land that touch one another, from this one: a hole if they are few and none is on the box's edge.)
      let open = false;
      region.length = 0; stack.push(k0); seen[k0] = 1;
      while (stack.length) {
        const k = stack.pop()!, i = k % nx, j = (k - i) / nx;
        if (region.length <= HOLE) region.push(k);
        if (i === 0 || j === 0 || i === nx - 1 || j === nz - 1) open = true;
        for (const q of [i > 0 ? k - 1 : k, i < nx - 1 ? k + 1 : k, j > 0 ? k - nx : k, j < nz - 1 ? k + nx : k]) if (!d[q] && !seen[q]) { seen[q] = 1; stack.push(q); }
      }
      if (!open && region.length <= HOLE) for (const k of region) d[k] = 255;
    }
    const at = (i: number, j: number) => (i < 0 || j < 0 || i >= nx || j >= nz ? 0 : d[j * nx + i]);
    for (let j = 0, k = 0; j < nz; j++) for (let i = 0; i < nx; i++, k++) if (d[k]) d[k] = Math.min(255, at(i - 1, j) + 3, at(i, j - 1) + 3, at(i - 1, j - 1) + 4, at(i + 1, j - 1) + 4);
    for (let j = nz - 1, k = nx * nz - 1; j >= 0; j--) for (let i = nx - 1; i >= 0; i--, k--) if (d[k]) d[k] = Math.min(d[k], at(i + 1, j) + 3, at(i, j + 1) + 3, at(i + 1, j + 1) + 4, at(i - 1, j + 1) + 4);
  }
  /**
   * How far inside the land about the run a point is, in metres from its nearest edge (less than nothing, outside it): the edge of
   * where it lies, its last points that have land, whether that is its box's edge or not.
   */
  const intoNear = (x: number, z: number) => {
    const fx = (x - near.x0) / near.cell, fz = (z - near.z0) / near.cell;
    if (fx < 0 || fz < 0 || fx > near.nx - 1 || fz > near.nz - 1) return Math.min(x - nearBox[0], nearBox[2] - x, z - nearBox[1], nearBox[3] - z);
    const i = Math.min(near.nx - 2, Math.floor(fx)), j = Math.min(near.nz - 2, Math.floor(fz)), tx = fx - i, tz = fz - j, k = j * near.nx + i, d = nearIn;
    return ((d[k] * (1 - tx) * (1 - tz) + d[k + 1] * tx * (1 - tz) + d[k + near.nx] * (1 - tx) * tz + d[k + near.nx + 1] * tx * tz - 3) / 3) * near.cell;
  };
  // (The country sunk the further in the deeper, a sixth of a metre for each, down to eight: so that a square of it reaching in under
  // the land about the run from beyond its edge is sunk under it, but at the edge itself, where the two meet, by two thirds of a metre
  // at the most, which the land about the run's skirt hides. Under it all, none is drawn, as `inNear` says. Sunk nowhere within twenty-four metres of the edge, as it was, the two lay at
  // the same height there, each its own grain, and flickered through each other along all its edges, the country's colours over the
  // snow's.)
  const underNear = (x: number, z: number) => -Math.min(8, Math.max(0, intoNear(x, z)) / 6);
  // Where a finer grid lies over a coarser one, the coarser has a hole: not drawn there at all, rather than drawn sunk out of sight.
  // (Sunk, every point of the picture there was worked out twice or three times over, the land about the run under the run's snow and
  // the country under both; it was a third and more of what a frame cost.) A square of the coarser is left out where all its corners
  // lie under the finer; where it reaches out from under it, it is kept, sunk where it is under, as before.
  // (And a square of the country only where the land about the run lies over all of it: every point of that land the country's
  // square reaches has land, or is in a hole cut in it.)
  const snowed = (x: number, z: number) => !Number.isNaN(gridAt(snow, x, z));
  /**
   * How high the ground is drawn at a point off the run's own snow, for what is laid on it (asked: "make sure a ski track is left behind
   * also offpiste"): in few triangles, `fitTile`, it stood over a third of the land there by more than a track lies above it, and hid it.
   * Each mesh's triangles are sorted into squares of sixteen metres when first asked about.
   */
  const sorted = new WeakMap<Mesh, Map<number, number[]>>(), SORT = 16, sortAt = (x: number, z: number) => (Math.floor(x / SORT) + 4096) * 8192 + Math.floor(z / SORT) + 4096;
  const drawnAt = (x: number, z: number): number => {
    let best = NaN;
    if (snowed(x, z)) return best;
    const y0 = height(x, z), key = sortAt(x, z);
    for (const g of group.children) {
      if (g.name !== 'about' && g.name !== 'about edge' && g.name !== 'tiles') continue;
      for (const m of g.children as Mesh[]) {
        if (!m.isMesh || !m.visible || !m.geometry.index) continue;
        if (!m.geometry.boundingBox) m.geometry.computeBoundingBox();
        const b = m.geometry.boundingBox!;
        if (x < b.min.x || x > b.max.x || z < b.min.z || z > b.max.z) continue;
        const e = m.geometry.index.array, p = m.geometry.getAttribute('position');
        let cells = sorted.get(m);
        if (!cells) {
          sorted.set(m, (cells = new Map()));
          for (let i = 0; i < e.length; i += 3) {
            const ax = p.getX(e[i]), bx = p.getX(e[i + 1]), cx = p.getX(e[i + 2]), az = p.getZ(e[i]), bz = p.getZ(e[i + 1]), cz = p.getZ(e[i + 2]);
            // (A skirt hangs straight down: nothing lies on it.)
            if (Math.abs((bx - ax) * (cz - az) - (cx - ax) * (bz - az)) < 1e-4) continue;
            for (let u = Math.floor(Math.min(ax, bx, cx) / SORT); u <= Math.floor(Math.max(ax, bx, cx) / SORT); u++) for (let v = Math.floor(Math.min(az, bz, cz) / SORT); v <= Math.floor(Math.max(az, bz, cz) / SORT); v++) {
              const k = (u + 4096) * 8192 + v + 4096, had = cells.get(k);
              if (had) had.push(i); else cells.set(k, [i]);
            }
          }
        }
        for (const i of cells.get(key) ?? []) {
          const ax = p.getX(e[i]), az = p.getZ(e[i]), ux = p.getX(e[i + 1]) - ax, uz = p.getZ(e[i + 1]) - az, vx = p.getX(e[i + 2]) - ax, vz = p.getZ(e[i + 2]) - az, d = ux * vz - vx * uz;
          const s = ((x - ax) * vz - vx * (z - az)) / d, t = (ux * (z - az) - (x - ax) * uz) / d;
          if (s < -1e-6 || t < -1e-6 || s + t > 1 + 1e-6) continue;
          const ay = p.getY(e[i]), y = ay + s * (p.getY(e[i + 1]) - ay) + t * (p.getY(e[i + 2]) - ay);
          if (Math.abs(y - y0) < 2 && !(y <= best)) best = y;
        }
      }
    }
    return best;
  };
  const inSlice = (x: number, z: number, cell: number) => snowed(x, z) && snowed(x + cell, z) && snowed(x, z + cell) && snowed(x + cell, z + cell);
  const inNear = (x: number, z: number, cell: number) => {
    const i0 = Math.floor((x - near.x0) / near.cell + 1e-6), i1 = Math.ceil((x + cell - near.x0) / near.cell - 1e-6);
    const j0 = Math.floor((z - near.z0) / near.cell + 1e-6), j1 = Math.ceil((z + cell - near.z0) / near.cell - 1e-6);
    if (i0 < 0 || j0 < 0 || i1 > near.nx - 1 || j1 > near.nz - 1) return false;
    for (let j = j0; j <= j1; j++) for (let i = i0, k = j * near.nx + i0; i <= i1; i++, k++) if (!nearIn[k]) return false;
    return true;
  };
  /**
   * The band inside the near ground's edge across which it is let go of into the country, with the game's materials (`snowEdge` in
   * `GameLook`, `nearEdgeCut` in `siteMaterial.ts`): metres. A square of the near ground is of the band where any of its corners is
   * within it; and a square of the country is left out only where every point of the near ground it reaches is past it, and with
   * land (a cave's hole counted as land, as above).
   */
  const EDGE_BAND = 100;
  const inBand = (x: number, z: number, cell: number) => Math.min(intoNear(x, z), intoNear(x + cell, z), intoNear(x, z + cell), intoNear(x + cell, z + cell)) < EDGE_BAND;
  const pastBand = (x: number, z: number, cell: number) => {
    const i0 = Math.floor((x - near.x0) / near.cell + 1e-6), i1 = Math.ceil((x + cell - near.x0) / near.cell - 1e-6);
    const j0 = Math.floor((z - near.z0) / near.cell + 1e-6), j1 = Math.ceil((z + cell - near.z0) / near.cell - 1e-6);
    if (i0 < 0 || j0 < 0 || i1 > near.nx - 1 || j1 > near.nz - 1) return false;
    // (`nearIn` counts three to a point: past the band and a point more.)
    const least = 3 + Math.ceil(((EDGE_BAND + near.cell) * 3) / near.cell);
    for (let j = j0; j <= j1; j++) for (let i = i0, k = j * near.nx + i0; i <= i1; i++, k++) if (nearIn[k] < least) return false;
    return true;
  };
  /**
   * How far each point of the country is sunk under the near ground's band, so that it lies under it wherever the near ground is drawn
   * (over the country as each of its triangles is drawn, `farPlane`), and no further: by how far the country stands over the near
   * ground there, if it does, and a little more, `EDGE_UNDER`, more the further in, where the near ground is let go of the less; all of
   * it from eight metres in, and less toward the edge, so that at the edge itself, where none of the near ground is drawn, the country
   * is not sunk at all and meets itself beyond it. (Not by the near ground's share there: near the eye the near ground is drawn whole
   * almost to its edge, `nearEdgeCut`, and the country stood through it there in triangles sixteen metres across.) Each point by the
   * most any point of the near ground in the four squares about it asks: so that every triangle, its three corners each sunk by as much
   * as any point over it asks, lies under all of them.
   * (Sunk by a sixth of a metre for each metre in, as it is under the rest, there were pits of the country seen where the near ground
   * is let go of, eight metres deep a hundred in.)
   */
  const EDGE_UNDER = [0.3, 1.7];
  const farPlane = (x: number, z: number) => {
    const fx = (x - far.x0) / far.cell, fz = (z - far.z0) / far.cell, i = Math.min(far.nx - 2, Math.max(0, Math.floor(fx))), j = Math.min(far.nz - 2, Math.max(0, Math.floor(fz))), u = fx - i, v = fz - j;
    const F = (a: number, b: number) => far.data[(j + b) * far.nx + i + a];
    // (As its two triangles are laid: a, c, b and b, c, d, split from b to c.)
    return u + v <= 1 ? F(0, 0) + u * (F(1, 0) - F(0, 0)) + v * (F(0, 1) - F(0, 0)) : F(1, 1) + (1 - u) * (F(0, 1) - F(1, 1)) + (1 - v) * (F(1, 0) - F(1, 1));
  };
  function farSunk(): Float32Array {
    const out = new Float32Array(far.nx * far.nz), cellAsks = new Float32Array((far.nx - 1) * (far.nz - 1)), per = Math.round(far.cell / near.cell);
    for (let j = 0; j < far.nz - 1; j++) for (let i = 0; i < far.nx - 1; i++) {
      const x = far.x0 + i * far.cell, z = far.z0 + j * far.cell, ni = Math.round((x - near.x0) / near.cell), nj = Math.round((z - near.z0) / near.cell);
      if (ni + per < 0 || nj + per < 0 || ni > near.nx - 1 || nj > near.nz - 1) continue;
      let most = 0;
      for (let b = Math.max(0, nj); b <= Math.min(near.nz - 1, nj + per); b++) for (let a = Math.max(0, ni); a <= Math.min(near.nx - 1, ni + per); a++) {
        const k = b * near.nx + a, y = near.data[k];
        if (y !== y || nearIn[k] === 0) continue;
        const px = near.x0 + a * near.cell, pz = near.z0 + b * near.cell, into = intoNear(px, pz), w = smooth01(into / EDGE_BAND), under = smooth01(into / 8);
        if (under > 0) most = Math.max(most, under * (Math.max(0, farPlane(px, pz) - y) + EDGE_UNDER[0] + EDGE_UNDER[1] * w));
      }
      cellAsks[j * (far.nx - 1) + i] = most;
    }
    for (let j = 0; j < far.nz; j++) for (let i = 0; i < far.nx; i++) {
      let most = 0;
      for (let b = Math.max(0, j - 1); b <= Math.min(far.nz - 2, j); b++) for (let a = Math.max(0, i - 1); a <= Math.min(far.nx - 2, i); a++) most = Math.max(most, cellAsks[b * (far.nx - 1) + a]);
      out[j * far.nx + i] = most;
    }
    return out;
  }
  /** Whether steep rock is laid finer than the slice has it. */
  /** The land about the run as the survey has it at two metres, over what its slice has at four (`packFine`, of nothing); none, its rock is made up between. */
  let nearFine: Float32Array | null = null;
  const FINE_ROCK = !simple && new URLSearchParams(location.search).get('fine') !== '0';
  /**
   * The land about the runs laid higher where its rock stands out of the snow (`GameLook.riseAt`): by how it faces as it is shaded (as
   * steeply as the world's own land, over eight metres either way, as `nrm` in `gameMeshes`) and how high it stands. Raised here, as
   * the land is laid, and not by the graphics card as it is drawn, so that what stands out is shaded as standing, and so that the ride
   * and all that stands on the land go over it as it is drawn (`height`): a skier off the piste is not drawn inside the rock. Only up:
   * the country is laid just under the near ground at its edge (`farSunk`), and lower it would show through. Let go of over the
   * twenty metres about the run's own snow and about a hole in the land, so that the two meet at one height: raised up to them, it
   * stood over the run's edge, and over a cave's mouth.
   */
  async function carvedFine(surveyed = false): Promise<Grid> {
    await initProcgen();
    const g = nearGround, held = new Uint8Array(g.nx * g.nz);
    for (let j = 0, k = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++, k++) if (snowed(g.x0 + i * g.cell, g.z0 + j * g.cell)) held[k] = 1;
    const data = surveyed ? fineRockWasm(g.data, held, g.nx, g.nz, g.x0 + ox, g.z0 + oz, g.cell) : fineLandWasm(g.data, held, g.nx, g.nz, g.x0 + ox, g.z0 + oz, g.cell, DEEPER);
    return { x0: g.x0, z0: g.z0, cell: g.cell / 2, nx: g.nx * 2 - 1, nz: g.nz * 2 - 1, data };
  }
  function risenUp(riseAt: NonNullable<GameLook['riseAt']>): Grid {
    const { nx, nz, cell, data } = near, out = data.slice();
    // (How far each point is from the run's snow or a hole, in thirds of a cell, as `nearIn` is reckoned: 255, far enough.)
    const clear = new Uint8Array(nx * nz);
    for (let j = 0, k = 0; j < nz; j++) for (let i = 0; i < nx; i++, k++) clear[k] = data[k] === data[k] && !snowed(near.x0 + i * cell, near.z0 + j * cell) ? 255 : 0;
    const c = (i: number, j: number) => (i < 0 || j < 0 || i >= nx || j >= nz ? 255 : clear[j * nx + i]);
    for (let j = 0, k = 0; j < nz; j++) for (let i = 0; i < nx; i++, k++) if (clear[k]) clear[k] = Math.min(255, c(i - 1, j) + 3, c(i, j - 1) + 3, c(i - 1, j - 1) + 4, c(i + 1, j - 1) + 4);
    for (let j = nz - 1, k = nx * nz - 1; j >= 0; j--) for (let i = nx - 1; i >= 0; i--, k--) if (clear[k]) clear[k] = Math.min(clear[k], c(i + 1, j) + 3, c(i, j + 1) + 3, c(i + 1, j + 1) + 4, c(i - 1, j + 1) + 4);
    const at = (i: number, j: number) => data[Math.max(0, Math.min(nz - 1, j)) * nx + Math.max(0, Math.min(nx - 1, i))];
    const s2 = 2 * cell * 2;
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
      const k = j * nx + i, y = data[k], free = smooth01(((clear[k] / 3) * cell - 4) / 16);
      if (y !== y || free <= 0) continue;
      const l = at(i - 2, j), r = at(i + 2, j), u = at(i, j - 2), d = at(i, j + 2);
      if (!(l === l && r === r && u === u && d === d)) continue;
      const w = worldSlope(y), gx = (w * (r - l)) / s2, gz = (w * (d - u)) / s2, n = Math.hypot(gx, 1, gz);
      if (1 / n > 0.72) continue;
      out[k] = y + free * riseAt(1 / n, near.x0 + i * cell, near.z0 + j * cell, { y, nx: -gx / n, nz: -gz / n });
    }
    return { ...near, data: out };
  }
  /** The least and the greatest corners of all the land that has tiles. */
  const landBox = (): [number, number, number, number] => {
    const t = slice.tiles, size = t ? t.cell * t.squares : 0, west = t?.west ?? 0, north = t?.north ?? 0;
    return [far.x0 - west * size, far.z0 - north * size, Math.max(far.x0 + (far.nx - 1) * far.cell, t ? far.x0 + (t.across - west) * size : -Infinity), Math.max(far.z0 + (far.nz - 1) * far.cell, t ? far.z0 + ((t.down ?? t.across) - north) * size : -Infinity)];
  };
  /** A tile's heights as a grid, its margin with them. */
  const tileGrid = (t: Tile): Grid => { const { cell, squares, margin } = slice.tiles!, n = squares + 1 + 2 * margin; return { x0: t.x0 - margin * cell, z0: t.z0 - margin * cell, cell, nx: n, nz: n, data: t.data! }; };
  /** A tile's heights as it is drawn and ridden: its rock raised out of the snow, by the rule `risenUp` has. (Not its two outermost points of margin, which have none beyond them to be told by.) */
  /**
   * The sea's bottom by the shore, in place of its level (asked, of the shore in steps as large as the survey's squares: "the coast lines
   * hopefully wont look this bad ingame"): as deep as the land by it is high, so that the ground goes on down under the water, and the
   * two meet where they would, between the points and not along them.
   */
  function seabed(d: Float32Array, nx: number, nz: number): Float32Array {
    let out = d;
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
      const k = j * nx + i;
      if (!(d[k] < 0.05)) continue;
      let sum = 0, all = 0;
      for (let q = Math.max(0, j - 2); q <= Math.min(nz - 1, j + 2); q++) for (let p = Math.max(0, i - 2); p <= Math.min(nx - 1, i + 2); p++) {
        const y = d[q * nx + p], w = 1 / ((p - i) ** 2 + (q - j) ** 2 || 1);
        if (y >= 0.05) { sum += Math.min(3, y) * w; all += w; }
      }
      if (out === d) out = d.slice();
      out[k] = all ? -Math.min(1.6, Math.max(0.3, (0.9 * sum) / all)) : -1.6;
    }
    if (out === d) return d;
    // (And evened, right by the shore, over the points about: one a hand higher than the next had drawn the water's edge out to a spike.)
    const even = out.slice();
    for (let j = 1; j < nz - 1; j++) for (let i = 1; i < nx - 1; i++) {
      const k = j * nx + i;
      if (Math.abs(out[k]) > 2.5) continue;
      let sum = 0, wet = false, dry = false;
      for (let q = -1; q <= 1; q++) for (let p = -1; p <= 1; p++) { const y = out[k + q * nx + p]; sum += Math.max(-1.6, Math.min(2.5, y)) * (p && q ? 1 : p || q ? 2 : 4); if (y < 0) wet = true; else dry = true; }
      if (wet && dry) even[k] = sum / 16;
    }
    return even;
  }
  function laidTile(t: Tile, riseAt: GameLook['riseAt']): Float32Array {
    const g = tileGrid(t), out = g.data.slice();
    if (riseAt) raised(g, out, riseAt, 0, g.nz);
    return out;
  }
  /** Some of a grid's rows with their rock raised, by how steep it is over eight metres either way, whatever its step. */
  function raised({ nx, nz, cell, x0, z0, data }: Grid, out: Float32Array, riseAt: NonNullable<GameLook['riseAt']>, from: number, to: number): void {
    const s = Math.round(8 / cell);
    for (let j = Math.max(s, from); j < Math.min(nz - s, to); j++) for (let i = s; i < nx - s; i++) {
      const k = j * nx + i, y = data[k], w = worldSlope(y) / (2 * s * cell), gx = w * (data[k + s] - data[k - s]), gz = w * (data[k + s * nx] - data[k - s * nx]), n = Math.hypot(gx, 1, gz);
      if (1 / n <= 0.72) out[k] = y + riseAt(1 / n, x0 + i * cell, z0 + j * cell, { y, nx: -gx / n, nz: -gz / n });
    }
  }
  /** A tile as the survey has it at half its step or a quarter (`by`), laid as the tile itself is, a step at a time. */
  function* finerTile(t: Tile, by: number, riseAt: GameLook['riseAt']): Generator<void, Grid> {
    const g = tileGrid(t), nx = (g.nx - 1) * by + 1, nz = (g.nz - 1) * by + 1, data = finerOf(t, g.nx, by), f: Grid = { x0: g.x0, z0: g.z0, cell: g.cell / by, nx, nz, data };
    yield;
    let out: Float32Array = data.slice();
    if (riseAt) for (let j = 0; j < nz; j += 48) { raised(f, out, riseAt, j, j + 48); yield; }
    // (A few rows at a time: all of a tile at a metre in one go was a third of a second, and a jolt.)
    if (roads) for (let j = 0; j < nz; j += 16) { const rows = out.subarray(j * nx, Math.min(nz, j + 16) * nx), low = roads.lower(rows, nx, rows.length / nx, g.x0, g.z0 + j * f.cell, f.cell); if (low !== rows) rows.set(low); yield; }
    let wet = false;
    for (let k = 0; k < out.length && !wet; k++) wet = out[k] < 0.05;
    // (Each lot of rows with three more either side, which is as far as a point of the sea's bottom is told by.)
    if (wet) {
      const was = out.slice();
      for (let j = 0; j < nz; j += 48) {
        const from = Math.max(0, j - 3), to = Math.min(nz, j + 51), end = Math.min(nz, j + 48), rows = was.subarray(from * nx, to * nx);
        out.set(seabed(rows, nx, to - from).subarray((j - from) * nx, (end - from) * nx), j * nx);
        yield;
      }
    }
    return { ...f, data: out };
  }
  /**
   * A tile at two metres, its rock broken (`hm_proc_fine_rock`), where any of it is steep enough to be rock; else as it is. Its outermost
   * points are left as they were: six of margin are enough that what is drawn is not told by them. `?fine=0`, none.
   */
  function brokenTile(t: Tile): Grid {
    const g = tileGrid(t), { nx, nz, cell, data: d } = g;
    if (!FINE_ROCK) return g;
    if (!t.fine || t.by !== 2 || t.kind === 'close') {
      let steep = false;
      t.fine = null; t.by = 2;
      for (let j = 1; j < nz - 1 && !steep; j++) for (let i = 1; i < nx - 1; i++) { const k = j * nx + i; if (Math.hypot(d[k + 1] - d[k - 1], d[k + nx] - d[k - nx]) > 1.6 * cell) { steep = true; break; } }
      if (!steep) return g;
      t.fine = fineRockWasm(d, null, nx, nz, g.x0 + ox, g.z0 + oz, cell);
    }
    return { x0: g.x0, z0: g.z0, cell: cell / 2, nx: nx * 2 - 1, nz: nz * 2 - 1, data: t.fine };
  }
  /** Whether a square of a grid is left out, a finer one lying over all of it (`hole`: asked of the square from a corner, so far across). */
  function covered(g: Grid, i: number, j: number, hole?: (x: number, z: number, cell: number) => boolean) {
    return !!hole && hole(g.x0 + i * g.cell, g.z0 + j * g.cell, g.cell);
  }
  // (Where the woods reach higher than the world's cover has them, `WOODS_UP`, the trees stand by the cover with those woods laid on.)
  const woodsCover = woodsUp && !real ? woodsReaching(far, slice.cover, woodsUp, worldHeight, worldSlope) : slice.cover;
  simple?.fill(woodsCover, wideCover);
  // (On a land whose woods its slice tells all the way out; another's far land has its own, `uFarTrees`.)
  const paintedFar = asked && (slice.tiles || real) ? woodsPaint(powderMap, far, wide, BIRCH_WOODS.has(slice.world), slice.tiles ? undefined : [2000, 3600], OAK_WOODS.has(slice.world) ? 0.55 : 0) : null;
  if (paintedFar) { paintedFar.fill(woodsCover, wideCover); paintedFar.give(); } else if (asked) setFarWoods(null);
  let runOf: (g: Grid) => Mesh, pisteMap: Texture | null = null, painted: ReturnType<typeof woodsPaint> | null = null;
  if (game?.riseAt) nearGround = risenUp(game.riseAt);
  // (And, on a land whose mountains have been sculpted, at two metres, its steep faces carved finer than its slice holds them:
  // `hm_proc_fine.c`. Not where the pistes' own snow lies, nor by the land's edge. `?fine=0`: at four, as the slice has it.)
  if (asked && sq?.shade && new URLSearchParams(location.search).get('fine') !== '0') nearGround = await carvedFine();
  // (And a surveyed land's, which has its real faces, broken only between its points.)
  if (game && slice.tiles?.fine && FINE_ROCK && files !== undefined) nearFine = await (async () => {
    try {
      const r = await fetch(`${files}${slice.tiles!.folder}/near.bin?v=${slice.tiles!.fine!.v}`);
      if (!r.ok || !r.body) return null;
      return unpackFine(new Uint8Array(await new Response(r.body.pipeThrough(new DecompressionStream('gzip'))).arrayBuffer()), new Float32Array(near.nx * near.nz), near.nx, near.nz);
    } catch { return null; }
  })();
  if (nearFine) {
    const g = nearGround, data = halved(g.data, g.nx, g.nz);
    for (let k = 0; k < data.length; k++) data[k] += nearFine[k];
    nearFine = null;
    nearGround = { x0: g.x0, z0: g.z0, cell: g.cell / 2, nx: 2 * g.nx - 1, nz: 2 * g.nz - 1, data };
  } else if (game && slice.tiles && FINE_ROCK) nearGround = await carvedFine(true);
  if (roads) nearGround = { ...nearGround, data: roads.lower(nearGround.data, nearGround.nx, nearGround.nz, nearGround.x0, nearGround.z0, nearGround.cell) };
  if (game && slice.tiles) nearGround = { ...nearGround, data: seabed(nearGround.data, nearGround.nx, nearGround.nz) };
  if (game) {
    const made = gameMeshes(game);
    group.add(...made.parts);
    runOf = made.runOf;
    if (slice.tiles && files !== undefined) tiles = streamTiles(slice.tiles, { base: files, x0: far.x0, z0: far.z0, fine: FINE_ROCK && !!game.riseAt, ...(simple ? { reach: { near: 900, far: 2600, more: 250 } } : {}), lay: (t) => { const y = laidTile(t, game.riseAt), g = tileGrid(t); return seabed(roads ? roads.lower(y, g.nx, g.nz, g.x0, g.z0, g.cell) : y, g.nx, g.nz); }, make: made.tile, covered: (t, on) => { made.covered(t, on); outWoods?.covered(t.x0, t.z0, on); } });
    // (Its blocks come well before the tiles over them, and from further off than the haze lets their coarser land be told from them.)
    if (slice.blocks && files !== undefined) under16 = streamTiles(slice.blocks, { base: files, x0: far.x0, z0: far.z0, name: 'b', reach: { near: 0, far: simple ? 6000 : 8000, more: 800 }, lay: (t) => t.data!, make: made.block, covered: made.blockCovered });
  } else {
    pisteMap = snowMap.clone();
    pisteMap.needsUpdate = true;
    const pisteMats = [
      glintingSnow({ vertexColors: true, map: pisteMap, roughness: 0.92 }, 0.28),
      glintingSnow({ vertexColors: true, map: powderMap, roughness: 0.95 }),
    ];
    runOf = (g) => { const m = new Mesh(gridMesh(g, () => 0, pisteUv, 1.5, true, offPiste), pisteMats); m.receiveShadow = true; return m; };
    const paint = (painted = woodsPaint(powderMap, far, wide, BIRCH_WOODS.has(slice.world)));
    paint.fill(woodsCover, wideCover);
    const powder = (offset: number) => {
      const m = new MeshStandardNodeMaterial({ color: 0xffffff, vertexColors: true, roughness: 0.95, polygonOffset: true, polygonOffsetFactor: offset, polygonOffsetUnits: offset });
      m.colorNode = paint.over(texture(powderMap, uv()).rgb as unknown as Snowed);
      return m;
    };
    const pieces = (name: string, g: Grid, lift: (x: number, z: number) => number, at: (x: number, z: number) => [number, number], skirt: number, hole: (x: number, z: number, cell: number) => boolean, within: number, paint: Material) => {
      const all = new Group();
      all.name = name;
      gridMesh(g, lift, at, skirt, true, undefined, hole, { within, made: (geo) => { const m = new Mesh(geo, paint); m.receiveShadow = g !== far; m.matrixAutoUpdate = false; all.add(m); } });
      group.add(all);
    };
    pieces('about', near, underSnow, plainUv, 3, inSlice, FIT_WITHIN, powder(1));
    pieces('country', far, underNear, (x, z) => [x / 61, z / 61], 14, inNear, COUNTRY_WITHIN, powder(2));
  }

  await pause?.(0.25);
  // The run's snow at a metre, in tiles of 64 metres, each made twice: at a metre, and at four (every fourth point). Only the tiles
  // within some 120 metres of the eye are drawn at a metre (`lod`); further off, a metre's triangle is smaller than a point of the
  // picture, and the material was worked out for each again and again. (Drawn whole at a metre, from behind the skier looking down
  // the run, it was a third of a frame.) Each tile's edges have skirts, so that a tile at a metre beside one at four leaves no crack.
  // (The tile at a metre is made when the eye first comes within reach of it, not as the land is laid (asked: "lets make this one
  // world, no seams, no slices - just one thing to load where player can move along the pistes seamlessly": a land that carries
  // every piste of a resort, seventeen kilometres of them, has nine hundred tiles, and made all at once at a metre they took half a
  // minute and a gigabyte, of which a ride ever comes near a few dozen. The nearest wanting one first, `FINE_A_TURN` a turn; until
  // its own is made, a tile is drawn at four metres. And let go of again once the eye is `FINE_KEPT` from it: kept, every tile a
  // long piste had been ridden past stayed made, and after three or four pistes the page ran out of memory and was opened again.)
  const TILE = 64, runTiles: { x0: number; z0: number; x1: number; z1: number; i0: number; j0: number; fine: Mesh | null; coarse: Mesh | null }[] = [];
  // (Far off, the tiles are drawn by the block, sixteen in one: each its own, there were some six hundred to be asked for every frame.
  // A block near enough for a tile of it to be made at a metre is drawn by its tiles instead, made as it is come to.)
  const BLOCK = TILE * 4, runBlocks: { whole: Mesh; tiles: typeof runTiles; apart: boolean }[] = [];
  let lastLod: TerrainLodSpec = TERRAIN_LOD.normal;
  const subGrid = (i0: number, j0: number, every: number, size = TILE): Grid => {
    const nx = Math.floor(Math.min(size, snow.nx - 1 - i0) / every) + 1, nz = Math.floor(Math.min(size, snow.nz - 1 - j0) / every) + 1, data = new Float32Array(nx * nz);
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) data[j * nx + i] = gridGet(snow, i0 + i * every, j0 + j * every);
    // Geomorph the outer 4 m ring of each 1 m fine tile onto the 4 m coarse bilinear heights so fine/coarse LOD swaps never visibly pop.
    if (every === 1 && nx > 8 && nz > 8) {
      const coarseAt = (i: number, j: number): number => {
        const ci = Math.min(nx - 5, Math.floor(i / 4) * 4), cj = Math.min(nz - 5, Math.floor(j / 4) * 4);
        const fi = (i - ci) / 4, fj = (j - cj) / 4;
        const a = data[cj * nx + ci], b = data[cj * nx + ci + 4], c = data[(cj + 4) * nx + ci], d = data[(cj + 4) * nx + ci + 4];
        if (!Number.isFinite(a) || !Number.isFinite(b) || !Number.isFinite(c) || !Number.isFinite(d)) return data[j * nx + i];
        return (a * (1 - fi) + b * fi) * (1 - fj) + (c * (1 - fi) + d * fi) * fj;
      };
      for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
        const edge = Math.min(i, nx - 1 - i, j, nz - 1 - j);
        if (edge >= 4) continue;
        const y = data[j * nx + i];
        if (!Number.isFinite(y)) continue;
        const t = 1 - edge / 4;
        data[j * nx + i] = y + (coarseAt(i, j) - y) * t;
      }
    }
    return { x0: snow.x0 + i0 * snow.cell, z0: snow.z0 + j0 * snow.cell, cell: snow.cell * every, nx, nz, data };
  };
  /** Whether any snow lies in a tile: looked for along its rows, without the tile being cut out. */
  const snowIn = (i0: number, j0: number, size = TILE) => gridHasBox(snow, i0, j0, Math.min(i0 + size, snow.nx - 1), Math.min(j0 + size, snow.nz - 1));
  const runGroup = new Group();
  runGroup.name = 'run';
  const blocks = Math.ceil((snow.nz - 1) / BLOCK) * Math.ceil((snow.nx - 1) / BLOCK);
  let blocksDone = 0;
  for (let bj = 0; bj < snow.nz - 1; bj += BLOCK) for (let bi = 0; bi < snow.nx - 1; bi += BLOCK) {
    blocksDone++;
    if (!snowIn(bi, bj, BLOCK)) continue;
    if (pause) await pause(0.25 + (0.55 * blocksDone) / blocks);
    const whole = runOf(subGrid(bi, bj, 4, BLOCK)), mine: typeof runTiles = [];
    runGroup.add(whole);
    for (let j0 = bj; j0 < Math.min(bj + BLOCK, snow.nz - 1); j0 += TILE) for (let i0 = bi; i0 < Math.min(bi + BLOCK, snow.nx - 1); i0 += TILE) if (snowIn(i0, j0)) mine.push({ x0: snow.x0 + i0 * snow.cell, z0: snow.z0 + j0 * snow.cell, x1: snow.x0 + Math.min(i0 + TILE, snow.nx - 1) * snow.cell, z1: snow.z0 + Math.min(j0 + TILE, snow.nz - 1) * snow.cell, i0, j0, fine: null, coarse: null });
    runTiles.push(...mine);
    runBlocks.push({ whole, tiles: mine, apart: false });
  }
  group.add(runGroup);
  const lod = (x: number, z: number, detail?: TerrainLod | TerrainLodSpec) => {
    const spec = typeof detail === 'string' ? TERRAIN_LOD[detail] : detail ?? TERRAIN_LOD.normal;
    lastLod = spec;
    let wanting: { t: (typeof runTiles)[number]; d: number }[] | null = null;
    const awayFrom = (t: (typeof runTiles)[number]) => Math.hypot(Math.max(t.x0 - x, 0, x - t.x1), Math.max(t.z0 - z, 0, z - t.z1));
    for (const b of runBlocks) {
      let least = Infinity;
      for (const t of b.tiles) least = Math.min(least, awayFrom(t));
      // (Put together again only once well past where it was taken apart, so that one at the edge of it is not made over and over.)
      const apart = least < spec.within || (b.apart && least <= spec.kept);
      if (apart === b.apart) continue;
      b.apart = apart; b.whole.visible = !apart;
      for (const t of b.tiles) {
        if (apart) runGroup.add(t.coarse = runOf(subGrid(t.i0, t.j0, 4)));
        else for (const m of [t.coarse, t.fine]) if (m) { m.removeFromParent(); m.geometry.dispose(); }
        if (!apart) t.coarse = t.fine = null;
      }
    }
    for (const b of runBlocks) if (b.apart) for (const t of b.tiles) {
      const d = awayFrom(t), near = d < spec.within;
      if (near && !t.fine) (wanting ??= []).push({ t, d });
      if (t.fine && d > spec.kept) { t.fine.removeFromParent(); t.fine.geometry.dispose(); t.fine = null; }
      if (t.fine) t.fine.visible = near;
      t.coarse!.visible = !near || !t.fine;
    }
    if (!wanting) return;
    wanting.sort((a, b) => a.d - b.d);
    // (The tile under the eye, and any hard by it, at once: a skier put at a top stands on it. The rest as the turns allow.)
    let made = 0;
    for (const { t, d } of wanting) {
      if (made >= spec.perTurn && d > 8) break;
      t.fine = runOf(subGrid(t.i0, t.j0, 1));
      runGroup.add(t.fine);
      t.coarse!.visible = false;
      made++;
    }
  };
  const lodStats = () => {
    let fine = 0, loaded = 0;
    for (const t of runTiles) {
      if (t.fine) { loaded++; if (t.fine.visible) fine++; }
    }
    return { fine, loaded, total: runTiles.length, within: lastLod.within, kept: lastLod.kept };
  };

  /**
   * The land drawn with the game's materials: each grid's points as the game's meshes carry them (the colour and the four fields its
   * materials read), a triangle pair to each square of four, all of it the winter ground (`makeSnowMaterial`), which leaves bare stone
   * where the snow does not lie, with skirts as above; the country as the game's far sheet, carrying how high each point stands and
   * how much of a hollow it is. And each point lit by the sky as the game lights what it does not bake. (Laid as snow or rock a square
   * at a time, as the game's rock material wants, the rock near the run came out in squares four metres across.)
   */
  function gameMeshes(look: GameLook): { parts: Object3D[]; runOf: (g: Grid) => Mesh; tile: (t: Tile, kind: 'far' | 'near') => Generator<void, TileMade>; covered: (t: Tile, on: boolean) => void; block: (t: Tile) => Generator<void, TileMade>; blockCovered: (t: Tile, on: boolean) => void } {
    // (Under the snow, where it does not lie, the mountain's stones, grey.)
    const tint = new Color(0.72, 0.71, 0.7);
    // (`fitted`: not one mesh of every square, but a mesh for each tile, as few triangles as keep within so many metres of the land.)
    const gridBuilder = (g: Grid, lift: (x: number, z: number) => number, skirt: number | ((x: number, z: number) => number), groomedHere: boolean, hole?: (x: number, z: number, cell: number) => boolean, fitted?: { within: number; made: (B: MeshBuilder) => void; only?: [number, number] }) => {
      const cap = hole ? Math.min(g.nx * g.nz + 4 * (g.nx + g.nz), 65536) : g.nx * g.nz + 4 * (g.nx + g.nz);
      let B = new MeshBuilder(fitted ? 4096 : cap);
      const ids = new Int32Array(g.nx * g.nz).fill(-1), used: number[] = [];
      const H = (i: number, j: number) => (i < 0 || j < 0 || i >= g.nx || j >= g.nz ? NaN : gridGet(g, i, j));
      // (Off the skiable path, each point faces as the world's own land does there: where the slice's land was brought lower, as steep
      // as it was. The snow lies by how a point faces, and the light shades it so: lowered, the walls were gentle slopes, snow lay over
      // every one, and the mountain's rock was gone.)
      // (And over several metres, as snow lies on a slope and not on each knob of it: from the next points, the snow's edges ran along
      // the grid's triangles.)
      const s = g.cell < 2 ? 3 : 2;
      // (And, of the pistes' snow, past its tile's edge, into the next one's, and into the land about it where the snow ends. By its own
      // points alone, a point on a tile's edge faced as the ground on one side of it does, its neighbour's as on the other, and the
      // light broke along a straight line between them.)
      const about = (i: number, j: number): number => {
        const y = H(i, j);
        // (By a road, as it lies with the road on it, not as it was brought down under it: its light broke along every road.)
        if (roads && y === y && !groomedHere) { const r = roads.at(g.x0 + i * g.cell, g.z0 + j * g.cell, 2.6, false); return r ? Math.max(y, r.y) : y; }
        if (y === y || !groomedHere) return y;
        const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell, v = gridAt(snow, x, z);
        return v === v ? v : gridAt(nearGround, x, z);
      };
      const span = (i: number, j: number, step: number, y: number): [number, number] => {
        const l = about(i - step, j), r = about(i + step, j), u = about(i, j - step), d = about(i, j + step);
        return [
          ((Number.isNaN(r) ? y : r) - (Number.isNaN(l) ? y : l)) / ((Number.isNaN(r) || Number.isNaN(l) ? 1 : 2) * step * g.cell),
          ((Number.isNaN(d) ? y : d) - (Number.isNaN(u) ? y : u)) / ((Number.isNaN(d) || Number.isNaN(u) ? 1 : 2) * step * g.cell),
        ];
      };
      const nrm = (i: number, j: number, onPath: boolean): [number, number, number, number] => {
        const y = H(i, j);
        let [gx, gz] = span(i, j, s, y);
        // (And how nearly level the ground itself lies there, as it is drawn: for the rock, which is drawn as a face only where it
        // stands as one, `cragOf`.)
        const lies = 1 / Math.hypot(gx, 1, gz);
        // Blend 70% fine (2 m span) with 30% macro (6 m span) on groomed pistes and gentle snow rolls so 1-2 m features stay crisp
        // without faceting steep off-piste rock borders.
        if (g.cell < 2 && (onPath || lies > 0.78)) {
          const [fx, fz] = span(i, j, 1, y);
          gx = fx * 0.7 + gx * 0.3;
          gz = fz * 0.7 + gz * 0.3;
        }
        if (!onPath) { const k = worldSlope(y); gx *= k; gz *= k; }
        const nl = Math.hypot(gx, 1, gz);
        return [-gx / nl, 1 / nl, -gz / nl, lies];
      };
      // (Each point's place against the line, once: how groomed it is, how far across the line and how far down it — only allocated when groomed.)
      const groom = groomedHere ? new Float32Array(g.nx * g.nz * 3) : null;
      // (Looked for along each way about where the middle of its own square of sixty-four metres lies, found along all of it: from the
      // last point's place, as it had been, a tile begun far from the last had only one way's place put right, and was groomed, faced
      // and shaded as snow somewhere else on the mountain, dark against its neighbour along a straight line. And along all of a way
      // again where the nearest found is at the end of the stretch looked along, `near`: a point far off, past that end and in line with
      // it, had seemed to lie on the way itself, and loose snow was groomed in patches with toothed edges. Only the ways that can reach
      // into the square are asked, and the nearest.)
      if (groom) {
        const per = Math.max(1, Math.round(64 / g.cell)), reach = per * g.cell * Math.SQRT1_2 + slice.half + 6;
        for (let j0 = 0; j0 < g.nz; j0 += per) for (let i0 = 0; i0 < g.nx; i0 += per) {
          let here: { w: (typeof ways)[number]; s: number; d: number }[] | null = null;
          for (let j = j0; j < Math.min(g.nz, j0 + per); j++) for (let i = i0; i < Math.min(g.nx, i0 + per); i++) {
            if (Number.isNaN(H(i, j))) continue;
            const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell;
            if (!here) {
              const mx = g.x0 + (i0 + per / 2) * g.cell, mz = g.z0 + (j0 + per / 2) * g.cell;
              const all = ways.map((w) => { const f = w.frame(mx, mz), p = w.at(f.s, 0); return { w, s: f.s, d: Math.hypot(mx - p.x, mz - p.z) }; }).sort((p, q) => p.d - q.d);
              here = all.filter((q, k) => k === 0 || q.d < reach);
            }
            let f = here[0].w.near(x, z, here[0].s), out = here[0].w.outside(f);
            for (let k = 1; k < here.length; k++) { const e = here[k].w.near(x, z, here[k].s), o = here[k].w.outside(e); if (o < out) { f = e; out = o; } }
            const o = (j * g.nx + i) * 3;
            groom[o] = 1 - smooth01((out + 1) / 6); groom[o + 1] = -f.left; groom[o + 2] = f.s;
          }
        }
      }
      const vertex = (i: number, j: number, drop = 0): number => {
        const k = j * g.nx + i;
        if (!drop && ids[k] >= 0) return ids[k];
        const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell, y = H(i, j) + lift(x, z) - drop;
        const path = groom ? groom[k * 3] : 0, g0 = LOOSE[slice.world] ? 0 : path, g1 = groom ? groom[k * 3 + 1] : 0, g2 = groom ? groom[k * 3 + 2] : 0;
        const [nx, ny, nz, lies] = nrm(i, j, path > 0.5);
        // (Off the piste, the first field says instead how much of a gully it lies in, less than nothing: snow lies deeper there.)
        let gully = 0;
        if (g0 <= 0) {
          const q = Math.max(1, Math.round(8 / g.cell)), y0 = about(i, j), l = about(i - q, j), r = about(i + q, j), u = about(i, j - q), d = about(i, j + q), sum = l + r + u + d;
          if (!Number.isNaN(sum)) gully = Math.min(1, Math.max(0, ((sum / 4 - y0) / (q * g.cell)) * 6));
        }
        const id = B.addVertex(x, y, z, nx, ny, nz, x * 2.3, z * 2.3, tint.r, tint.g, tint.b, g0 > 0 ? g0 : -gully, g1, g2, lies);
        if (!drop) { ids[k] = id; if (fitted) used.push(k); }
        return id;
      };
      const whole = (i: number, j: number) => !Number.isNaN(H(i, j)) && !Number.isNaN(H(i + 1, j)) && !Number.isNaN(H(i, j + 1)) && !Number.isNaN(H(i + 1, j + 1));
      const hangs = (i: number, j: number) => (typeof skirt === 'number' ? skirt : skirt(g.x0 + i * g.cell, g.z0 + j * g.cell));
      const addSkirt = (i0: number, j0: number, i1: number, j1: number) => {
        const P = vertex(i0, j0), Q = vertex(i1, j1), P1 = vertex(i0, j0, hangs(i0, j0)), Q1 = vertex(i1, j1, hangs(i1, j1));
        B.addTriangle(P, P1, Q); B.addTriangle(Q, P1, Q1); B.addTriangle(P, Q, P1); B.addTriangle(Q, Q1, P1);
      };
      if (fitted) {
        const drawn = (i: number, j: number) => i < g.nx - 1 && j < g.nz - 1 && whole(i, j) && !covered(g, i, j, hole);
        // (`only`: the one tile that begins so many points in, the rest of the grid being its margin.)
        const [firstI, firstJ] = fitted.only ?? [0, 0], one = !!fitted.only;
        for (let j0 = firstJ; j0 < (one ? firstJ + 1 : g.nz - 1); j0 += FIT_TILE) for (let i0 = firstI; i0 < (one ? firstI + 1 : g.nx - 1); i0 += FIT_TILE) {
          if (!fitTile(i0, j0, fitted.within, H, drawn, (ai, aj, bi, bj, ci, cj) => B.addTriangle(vertex(ai, aj), vertex(bi, bj), vertex(ci, cj)), addSkirt)) continue;
          fitted.made(B);
          for (const k of used) ids[k] = -1;
          used.length = 0; B = new MeshBuilder(4096);
        }
        return B;
      }
      for (let j = 0; j < g.nz - 1; j++) for (let i = 0; i < g.nx - 1; i++) {
        if (!whole(i, j) || covered(g, i, j, hole)) continue;
        const a = vertex(i, j), b = vertex(i + 1, j), c = vertex(i, j + 1), d = vertex(i + 1, j + 1);
        B.addTriangle(a, c, b); B.addTriangle(b, c, d);
        if (skirt !== 0) {
          if (!whole(i, j - 1)) addSkirt(i, j, i + 1, j);
          if (!whole(i, j + 1)) addSkirt(i, j + 1, i + 1, j + 1);
          if (!whole(i - 1, j)) addSkirt(i, j, i, j + 1);
          if (!whole(i + 1, j)) addSkirt(i + 1, j, i + 1, j + 1);
        }
      }
      return B;
    };
    // The country: the game's far sheet. How high each point stands in its range (0 at its foot, 1 about where rock takes over, from the
    // world's own heights) and how much of a hollow it is; water where the sea is (a lake is frozen, and snow lies on it).
    const fH = (i: number, j: number) => far.data[Math.max(0, Math.min(far.nz - 1, j)) * far.nx + Math.max(0, Math.min(far.nx - 1, i))];
    /**
     * A height as the coarse land's triangles are fitted to it, where they may stand `within` metres off: the sea far under the shore, not level
     * with it. Level with it, a triangle was let run from a low shore half a kilometre out over a fjord, a hand above the water, and lay there
     * as a tongue of snow or a dark sheet until finer land came; so, it is cut at the shore. (Only how they are cut: they are laid where they were.)
     */
    const cutAtShore = (y: number, within: number) => (slice.tiles && y < 0.05 ? y - 6 * within : y);
    // (With the near ground let go of at its edge, `look.snowEdge`: the country under its band, just under it, `farSunk`; else, as below.)
    const sunk = look.snowEdge ? farSunk() : null;
    const farY = (i: number, j: number) => fH(i, j) + (sunk ? -sunk[j * far.nx + i] : underNear(far.x0 + i * far.cell, far.z0 + j * far.cell));
    const farPoint = (B: MeshBuilder, i: number, j: number, drop = 0): number => {
      const x = far.x0 + i * far.cell, z = far.z0 + j * far.cell, y = fH(i, j);
      const k = worldSlope(y), gx = (k * (fH(i + 1, j) - fH(i - 1, j))) / (2 * far.cell), gz = (k * (fH(i, j + 1) - fH(i, j - 1))) / (2 * far.cell), nl = Math.hypot(gx, 1, gz);
      const hollow = Math.min(1, Math.max(-1, (((fH(i + 1, j) + fH(i - 1, j) + fH(i, j + 1) + fH(i, j - 1)) / 4 - y) / far.cell) * 9));
      const high = Math.min(1.3, Math.max(0, (worldHeight(y) - 60) / 600)), water = coverAt(x, z) === COVER.sea && y < 0.5 ? 1 : 0;
      return B.addVertex(x, farY(i, j) - drop, z, -gx / nl, 1 / nl, -gz / nl, x * 0.012, z * 0.012, 0.3, 0.3, 0.31, water, 0, hollow, high);
    };
    /** Whether a square of the country is left out, the near ground lying over all of it. */
    const farOut = (i: number, j: number) => covered(far, i, j, sunk ? pastBand : inNear);
    /**
     * The country, in pieces drawn only where they are in view (whole, it was over half of all the triangles of a frame of the resort, whichever
     * way was looked); on a land that has finer tiles as large as they are, each hidden while its tile is drawn: so that the country is
     * always there, whether its tiles have come or not; and drawn, as it had not been, only where it is in view. A skirt hangs from each,
     * the deeper the steeper it is there: the two stand apart by some metres on a cliff, and what lay between was sky.
     */
    const pieces: (Piece | null)[] = [];
    const steepOf = (x: number, z: number) => Math.hypot(countryAt(x + 8, z) - countryAt(x - 8, z), countryAt(x, z + 8) - countryAt(x, z - 8)) / 16 || 0;
    const countryPieces = (): Object3D => {
      const all = new Group(), per = slice.tiles ? Math.round((slice.tiles.squares * slice.tiles.cell) / far.cell) : FIT_SMALL;
      // (Past its edge, where it is no whole number of pieces across, as high as at it.)
      const high = (i: number, j: number) => { const a = Math.min(i, far.nx - 1), b = Math.min(j, far.nz - 1); return farY(a, b) + cutAtShore(fH(a, b), COUNTRY_WITHIN) - fH(a, b); };
      if (per !== FIT_SMALL) throw new Error('the tiles are not as large as the pieces of the country under them');
      const across = Math.ceil((far.nx - 1) / per), heaps = new Map<number, Heap>();
      for (let j0 = 0; j0 < far.nz - 1; j0 += per) for (let i0 = 0; i0 < far.nx - 1; i0 += per) {
        const at = Math.floor(j0 / per / HEAPED) * across + Math.floor(i0 / per / HEAPED);
        let heap = heaps.get(at);
        if (!heap) heaps.set(at, (heap = new Heap()));
        const B = heap.builder, ids = new Map<number, number>();
        const vertex = (i: number, j: number) => { const k = j * far.nx + i; let v = ids.get(k); if (v === undefined) ids.set(k, (v = farPoint(B, i, j))); return v; };
        const hung = (i: number, j: number) => farPoint(B, i, j, 4 + 18 * steepOf(far.x0 + i * far.cell, far.z0 + j * far.cell));
        const any = fitSmall(i0, j0, slice.tiles ? COUNTRY_WITHIN : FIT_WITHIN, high, (i, j) => i < far.nx - 1 && j < far.nz - 1 && !farOut(i, j), (ai, aj, bi, bj, ci, cj) => B.addTriangle(vertex(ai, aj), vertex(bi, bj), vertex(ci, cj)), (ai, aj, bi, bj) => {
          const a = vertex(ai, aj), b = vertex(bi, bj), c = hung(ai, aj), d = hung(bi, bj);
          B.addTriangle(a, b, c); B.addTriangle(b, d, c); B.addTriangle(a, c, b); B.addTriangle(b, c, d);
        });
        pieces.push(any ? heap.piece() : null);
      }
      for (const heap of heaps.values()) if (heap.builder.indexCount) all.add(heap.laid((B) => lit(B, look.far)));
      return all;
    };
    /**
     * The mountains beyond the country (`SkiSlice.wide`), as its sheet is, with as few triangles as show their shape from where they are
     * seen, six kilometres off and more; in tiles, each drawn only where it is in view.
     */
    const under = new Map<number, Piece>();
    const beyond = (w: Grid, made: (B: MeshBuilder) => Mesh): Object3D => {
      const all = new Group(), W = (i: number, j: number) => w.data[j * w.nx + i], e = w.cell, on = Math.round(e / far.cell);
      all.name = 'beyond';
      // (Next to the country, whose land is not kept again here, a slope is taken from the country's own.)
      const H = (i: number, j: number) => { const a = Math.max(0, Math.min(w.nx - 1, i)), b = Math.max(0, Math.min(w.nz - 1, j)), y = W(a, b); return Number.isNaN(y) ? gridAt(far, w.x0 + a * e, w.z0 + b * e) : y; };
      const drawn = (i: number, j: number) => {
        const x = w.x0 + (i + 0.5) * e, z = w.z0 + (j + 0.5) * e;
        return x < far.x0 || z < far.z0 || x > far.x0 + (far.nx - 1) * far.cell || z > far.z0 + (far.nz - 1) * far.cell;
      };
      // (Held a hair inside it: both begin from the run's top, and a sum of such numbers may fall just outside the lattice.)
      const edgeAt = (x: number, z: number) => gridAt(far, Math.min(far.x0 + (far.nx - 1) * far.cell - 1e-3, Math.max(far.x0 + 1e-3, x)), Math.min(far.z0 + (far.nz - 1) * far.cell - 1e-3, Math.max(far.z0 + 1e-3, z)));
      // (In pieces as large as the land's blocks where those lie, each hidden while its block is drawn.)
      const bs = slice.blocks, per = bs ? Math.round((bs.cell * bs.squares) / e) : FIT_SMALL, bi = bs ? Math.round((far.x0 - w.x0) / e / per) - bs.west! : 0, bj = bs ? Math.round((far.z0 - w.z0) / e / per) - bs.north! : 0;
      if (per !== FIT_SMALL) throw new Error("the land's blocks are not as large as the pieces of the mountains under them");
      const isBlock = (c: number, r: number) => { const k = (r - bj) * (bs?.across ?? 0) + c - bi; return !!bs && c >= bi && r >= bj && c < bi + bs.across && r < bj + bs.down! && ((atob(bs.has).charCodeAt(k >> 3) >> (k & 7)) & 1) === 1; };
      const N = FIT_TILE / FIT_SMALL, cuts: [number, number, boolean][] = [];
      for (let j0 = 0; j0 + FIT_TILE < w.nz; j0 += FIT_TILE) for (let i0 = 0; i0 + FIT_TILE < w.nx; i0 += FIT_TILE) {
        const own: [number, number, boolean][] = [];
        for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) own.push([i0 + i * per, j0 + j * per, true]);
        if (own.some(([i, j]) => isBlock(i / per, j / per))) cuts.push(...own); else cuts.push([i0, j0, false]);
      }
      const heaps = new Map<string, Heap>();
      for (const [i0, j0, small] of cuts) {
        // (The small ones four to a mesh.)
        const at = small ? `${Math.floor(i0 / per / 2)},${Math.floor(j0 / per / 2)}` : `${i0},${j0},whole`;
        let heap = heaps.get(at);
        if (!heap) heaps.set(at, (heap = new Heap()));
        const B = heap.builder, ids = new Map<number, number>();
        const point = (i: number, j: number, y: number, dx = 0, dz = 0) => {
          const h = H(i, j), k = worldSlope(h), gx = (k * (H(i + 1, j) - H(i - 1, j))) / (2 * e), gz = (k * (H(i, j + 1) - H(i, j - 1))) / (2 * e), nl = Math.hypot(gx, 1, gz);
          const hollow = Math.min(1, Math.max(-1, (((H(i + 1, j) + H(i - 1, j) + H(i, j + 1) + H(i, j - 1)) / 4 - h) / e) * 9)), x = w.x0 + i * e + dx, z = w.z0 + j * e + dz;
          return B.addVertex(x, y, z, -gx / nl, 1 / nl, -gz / nl, x * 0.012, z * 0.012, 0.3, 0.3, 0.31, h < 0.5 ? 1 : 0, 0, hollow, Math.min(1.3, Math.max(0, (worldHeight(h) - 60) / 600)));
        };
        const vertex = (i: number, j: number) => { const k = j * w.nx + i; let v = ids.get(k); if (v === undefined) ids.set(k, (v = point(i, j, H(i, j)))); return v; };
        const wall = (a: number, b: number, c: number, d: number) => { B.addTriangle(a, b, c); B.addTriangle(b, d, c); B.addTriangle(a, c, b); B.addTriangle(b, c, d); };
        const any = (small ? fitSmall : fitTile)(i0, j0, BEYOND_WITHIN, (i, j) => cutAtShore(H(i, j), BEYOND_WITHIN), drawn, (ai, aj, bi, bj, ci, cj) => B.addTriangle(vertex(ai, aj), vertex(bi, bj), vertex(ci, cj)), (ai, aj, bi, bj) => {
          // (Between two tiles a skirt, as deep as the two may stand apart. Along the country's edge what lies between that edge, with
          // its point every sixteen metres, and the straight side of a square here is filled: no crack, whichever is the higher.)
          const mi = (ai + bi) / 2, mj = (aj + bj) / 2, across = ai === bi, inner = across ? drawn(Math.floor(mi) - 1, Math.floor(mj)) !== drawn(Math.floor(mi), Math.floor(mj)) : drawn(Math.floor(mi), Math.floor(mj) - 1) !== drawn(Math.floor(mi), Math.floor(mj));
          if (!inner) { wall(vertex(ai, aj), vertex(bi, bj), point(ai, aj, H(ai, aj) - 2 * BEYOND_WITHIN), point(bi, bj, H(bi, bj) - 2 * BEYOND_WITHIN)); return; }
          let p = -1, q = -1;
          for (let k = 0; k <= on; k++) {
            const t = k / on, dx = (bi - ai) * e * t, dz = (bj - aj) * e * t, a = point(ai, aj, H(ai, aj) * (1 - t) + H(bi, bj) * t, dx, dz), b = point(ai, aj, edgeAt(w.x0 + ai * e + dx, w.z0 + aj * e + dz), dx, dz);
            if (k) wall(p, a, q, b);
            p = a; q = b;
          }
        });
        if (!any) continue;
        const piece = heap.piece();
        if (small && isBlock(i0 / per, j0 / per)) under.set((j0 / per - bj) * bs!.across + i0 / per - bi, piece);
      }
      for (const heap of heaps.values()) if (heap.builder.indexCount) all.add(heap.laid(made));
      return all;
    };
    const lit = (builder: MeshBuilder, material: Material) => {
      // (As the walk page lights the world's land, `meshOf`: the sky's light by the share of it each point sees, here all of it.)
      // (Alike at every point: so one value of each, which every point reads, set in place of the builder's, one for each point. Those
      // were 56 bytes a point of a land of hundreds of thousands, kept twice over, on the graphics card and off it: some twenty megabytes
      // each on the Silent Warden, more on the broader runs. All four in one buffer, as the builder lays them: in four, the snow's
      // material asked for nine buffers of its points, and WebGPU gives eight; it could not be drawn, and the game fell back to drawing
      // more simply.)
      const geometry = builder.build({ light: false }), L = look.sky, h = Math.PI / 2;
      // (The two plain materials read where a point is and how it faces, and nothing else: the rest was two thirds of the ground's room, some
      // seventy megabytes on a phone, which has little to spare. And its triangles' points in half the room, where there are few enough.)
      if (simple) {
        for (const name of ['uv', 'color', 'aField', 'aEdge']) geometry.deleteAttribute(name);
        const index = geometry.index!;
        if (geometry.getAttribute('position').count < 65535) geometry.setIndex(new BufferAttribute(new Uint16Array(index.array), 1));
        const mesh = new Mesh(geometry, material);
        mesh.receiveShadow = true; mesh.matrixAutoUpdate = false;
        return mesh;
      }
      const light = new InstancedInterleavedBuffer(new Float32Array([h * L[0], 0, h * L[0] * 0.8, 0, h * L[1], 0, h * L[1] * 0.8, 0, h * L[2], 0, h * L[2] * 0.8, 0, 1, 0.6]), 14, 1);
      geometry.setAttribute('aSHr', new InterleavedBufferAttribute(light, 4, 0));
      geometry.setAttribute('aSHg', new InterleavedBufferAttribute(light, 4, 4));
      geometry.setAttribute('aSHb', new InterleavedBufferAttribute(light, 4, 8));
      geometry.setAttribute('aBake', new InterleavedBufferAttribute(light, 2, 12));
      const mesh = new Mesh(geometry, material);
      mesh.receiveShadow = true; mesh.matrixAutoUpdate = false;
      return mesh;
    };
    // (The land about the runs in tiles, each drawn only where it is in view: as one mesh, all of it was drawn whichever way was looked.)
    const about = new Group(), fit = Number(new URLSearchParams(location.search).get('fit')) || FIT_WITHIN;
    about.name = 'about';
    gridBuilder(nearGround, underSnow, 3, false, look.snowEdge ? (x, z, cell) => inSlice(x, z, cell) || inBand(x, z, cell) : inSlice, { within: fit, made: (B) => about.add(lit(B, look.snow)) });
    // (The sea, where the land about the run comes down to it: flat over its bottom, `seabed`, a strip to each row of squares.)
    if (slice.tiles) {
      const g = nearGround, B = new MeshBuilder(1024), wet = (i: number, j: number) => { const k = j * g.nx + i, d = g.data; return d[k] < 0.05 || d[k + 1] < 0.05 || d[k + g.nx] < 0.05 || d[k + g.nx + 1] < 0.05; };
      const at = (i: number, j: number) => { const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell; return B.addVertex(x, 0, z, 0, 1, 0, x * 0.012, z * 0.012, 0.3, 0.3, 0.31, 1, 0, 0, 0); };
      let any = false;
      for (let j = 0; j < g.nz - 1; j++) for (let i = 0; i < g.nx - 1; i++) {
        if (!wet(i, j)) continue;
        const from = i;
        while (i < g.nx - 1 && wet(i, j) && i - from < 64) i++;
        const a = at(from, j), b = at(i, j), c = at(from, j + 1), d = at(i, j + 1);
        B.addTriangle(a, c, b); B.addTriangle(b, c, d);
        any = true; i--;
      }
      if (any) about.add(lit(B, look.far));
    }
    const country = countryPieces();
    country.name = 'country';
    const parts: Object3D[] = [about, country];
    if (wide) parts.push(beyond(wide, (B) => lit(B, look.far)));
    if (look.snowEdge) {
      // (Its band, drawn to be let go of: each point's share of the near ground with it, `aNear`, from how far inside its edge it is.)
      const band = new Group(), edge = look.snowEdge;
      band.name = 'about edge';
      gridBuilder(nearGround, underSnow, 3, false, (x, z, cell) => inSlice(x, z, cell) || !inBand(x, z, cell), {
        within: fit, made: (B) => {
          const m = lit(B, edge), at = m.geometry.getAttribute('position'), share = new Float32Array(at.count);
          for (let k = 0; k < at.count; k++) share[k] = smooth01(intoNear(at.getX(k), at.getZ(k)) / EDGE_BAND);
          m.geometry.setAttribute('aNear', new BufferAttribute(share, 1));
          band.add(m);
        },
      });
      parts.push(band);
    }
    const tileGroup = new Group();
    tileGroup.name = 'tiles';
    parts.push(tileGroup);
    const isSea = (g: Grid, i: number, j: number) => { const k = j * g.nx + i, d = g.data; return d[k] < 0.05 && d[k + 1] < 0.05 && d[k + g.nx] < 0.05 && d[k + g.nx + 1] < 0.05; };
    /** A tile as the far land is drawn, all of it or, where the rest is drawn as the ground ridden on, only its sea. */
    /** Whether a square has any of the sea in it. */
    const bySea = (g: Grid, i: number, j: number) => { const k = j * g.nx + i, d = g.data; return d[k] < 0.05 || d[k + 1] < 0.05 || d[k + g.nx] < 0.05 || d[k + g.nx + 1] < 0.05; };
    const farTile = (g: Grid, under: (x: number, z: number) => number, onlySea: boolean): Mesh | null => {
      // (At the water's level, whatever its bottom: `seabed`. The sea alone, all of it at that.)
      const m = slice.tiles!.margin, e = g.cell, B = new MeshBuilder(4096), ids = new Int32Array(g.nx * g.nz).fill(-1), D = onlySea ? new Float32Array(g.nx * g.nz) : g.data.map((y) => Math.max(0, y)), X = (i: number) => g.x0 + i * e, Z = (j: number) => g.z0 + j * e;
      const point = (i: number, j: number, drop = 0) => {
        const q = j * g.nx + i;
        if (!drop && ids[q] >= 0) return ids[q];
        // (Its slope over eight metres either way, and how hollow it lies over sixteen, as the country's own points have them: told by
        // its next points alone, all of it was hollows and knobs, and its rock and snow laid otherwise than on the country beside it.)
        const y = D[q], x = X(i), z = Z(j), k = worldSlope(y), gx = (k * (D[q + 2] - D[q - 2])) / (4 * e), gz = (k * (D[q + 2 * g.nx] - D[q - 2 * g.nx])) / (4 * e), nl = Math.hypot(gx, 1, gz);
        const hollow = Math.min(1, Math.max(-1, (((D[q + 4] + D[q - 4] + D[q + 4 * g.nx] + D[q - 4 * g.nx]) / 4 - y) / (4 * e)) * 9));
        const v = B.addVertex(x, y + under(x, z) - drop, z, -gx / nl, 1 / nl, -gz / nl, x * 0.012, z * 0.012, 0.3, 0.3, 0.31, y < 0.5 ? 1 : 0, 0, hollow, Math.min(1.3, Math.max(0, (worldHeight(y) - 60) / 600)));
        if (!drop) ids[q] = v;
        return v;
      };
      const any = fitTile(m, m, onlySea ? 0.3 : FAR_TILE_WITHIN, (i, j) => D[j * g.nx + i] + under(X(i), Z(j)), (i, j) => i >= m && j >= m && i < g.nx - 1 - m && j < g.nz - 1 - m && (!onlySea || bySea(g, i, j)) && !pastBand(X(i), Z(j), e), (ai, aj, bi, bj, ci, cj) => B.addTriangle(point(ai, aj), point(bi, bj), point(ci, cj)), (ai, aj, bi, bj) => {
        if (onlySea) return;
        const a = point(ai, aj), b = point(bi, bj), c = point(ai, aj, tileHangs(X(ai), Z(aj))), d = point(bi, bj, tileHangs(X(bi), Z(bj)));
        B.addTriangle(a, b, c); B.addTriangle(b, d, c); B.addTriangle(a, c, b); B.addTriangle(b, c, d);
      });
      return any ? lit(B, look.far) : null;
    };
    const tileHangs = (x: number, z: number) => 3 + 12 * steepOf(x, z);
    type TileWoods = { woods: { trees: { x: number; z: number; tall: number; kind?: string }[]; show(on: boolean): void; dispose(): void }; held: number; shown: boolean };
    const tileWoods = new Map<Tile, TileWoods>(), heightNow = height;
    const tile = function* (t: Tile, kind: TileKind): Generator<void, TileMade> {
      const g = tileGrid(t), size = slice.tiles!.squares * slice.tiles!.cell, made: Mesh[] = [];
      // (Under the edge of the land about the run, where that is let go of, just under it, as the country is, `farSunk`; and by as much
      // more as the two may stand apart, each drawn within so many metres of what it is.)
      const by = t.x0 < nearBox[2] && t.x0 + size > nearBox[0] && t.z0 < nearBox[3] && t.z0 + size > nearBox[1];
      const under = by ? (x: number, z: number) => {
        const into = intoNear(x, z);
        if (into <= 0) return 0;
        const y = gridAt(nearGround, x, z), over = Math.max(0, gridAt(g, x, z) - y);
        return -smooth01(into / 8) * ((over === over ? over : 0) + EDGE_UNDER[0] + EDGE_UNDER[1] * smooth01(into / EDGE_BAND) + (kind !== 'far' ? FIT_WITHIN : FAR_TILE_WITHIN));
      } : () => 0;
      // (Its trees stay as it is drawn finer or less so, near by: planted once, and let go of with the last that has them.)
      const finer = kind === 'close' || kind === 'here';
      let trees: TileWoods | null = null, ground: Grid | null = null, done = false;
      const letGo = () => { for (const m of made) { m.removeFromParent(); m.geometry.dispose(); } if (trees && !--trees.held) { trees.woods.dispose(); if (tileWoods.get(t) === trees) tileWoods.delete(t); if (trees.shown) for (const w of trees.woods.trees) dropTree(w.x, w.z); } trees = null; };
      try {
        if (kind === 'far') { const m = farTile(g, under, false); if (m) made.push(m); }
        else {
          // (At two metres where it is steep, a quarter of it at a step; and to within less of what it is, or what was broken was cut off again.)
          const f = finer ? (ground = yield* finerTile(t, kind === 'here' ? 4 : 2, game!.riseAt)) : brokenTile(t), by = Math.round(g.cell / f.cell), m = slice.tiles!.margin * by, squares = slice.tiles!.squares * by;
          yield;
          const hole = (x: number, z: number, cell: number) => { const i = Math.round((x - f.x0) / cell), j = Math.round((z - f.z0) / cell); return i < m || j < m || i >= f.nx - 1 - m || j >= f.nz - 1 - m || isSea(f, i, j) || pastBand(x, z, cell) || !!roads?.mouthAt(x, z, cell); };
          for (let j = 0; j < squares; j += FIT_TILE) for (let i = 0; i < squares; i += FIT_TILE) {
            gridBuilder(f, under, tileHangs, false, hole, { within: Number(new URLSearchParams(location.search).get('fit')) || (finer ? FINE_WITHIN[by > 2 ? 1 : 0] : by > 1 ? BROKEN_WITHIN : FIT_WITHIN), only: [m + i, m + j], made: (B) => made.push(lit(B, look.snow)) });
            yield;
          }
          const sea = farTile(g, under, true);
          if (sea) made.push(sea);
        }
        // (Its roads: seen from further off, over ground drawn the more roughly, held the higher over it.)
        // (Its banks in the ground's own snow, facing as the ground about them does: asked, "the snow next to roads seems different from the
        // surrounding snow, can we make it more seamless".)
        const S = new MeshBuilder(1024), afar = kind === 'far';
        // (By the ground it is to be drawn on, which is not yet what is ridden: that changes as this is shown.)
        const bare = (x: number, z: number): number => { const y = ground ? gridAt(ground, x, z) : NaN; return y === y && intoNear(x, z) <= 0 ? y : besideRoads(x, z); };
        const height = (x: number, z: number): number => {
          if (!ground) return heightNow(x, z);
          const on = roads ? roads.surface(x, z, bare) : NaN;
          return on === on ? on : bare(x, z);
        };
        const bank = (x: number, y: number, z: number, lx: number, lz: number) => {
          const k = worldSlope(y) / 16, gx = k * (height(x + 8, z) - height(x - 8, z)) + lx, gz = k * (height(x, z + 8) - height(x, z - 8)) + lz, n = Math.hypot(gx, 1, gz);
          return afar ? S.addVertex(x, y, z, -gx / n, 1 / n, -gz / n, x * 0.012, z * 0.012, 0.3, 0.3, 0.31, 0, 0, 0, Math.min(1.3, Math.max(0, (worldHeight(y) - 60) / 600)))
            : S.addVertex(x, y, z, -gx / n, 1 / n, -gz / n, x * 2.3, z * 2.3, tint.r, tint.g, tint.b, 0, 0, 0, 1);
        };
        const road = roads && (yield* roads.mesh(t.x0, t.z0, size, afar ? 1.2 : 0, height, bank, (a, b, c) => S.addTriangle(a, b, c)));
        if (road) made.push(road, lit(S, afar ? look.far : look.snow));
        const bore = kind !== 'far' ? roads?.bored(t.x0, t.z0, size) : null;
        if (bore) made.push(...(bore.children as Mesh[]).slice());
        const span = kind !== 'far' ? roads?.spans(t.x0, t.z0, size, bare) : null;
        if (span) made.push(span);
        yield;
        // (The woods on both: they had stopped where the ground ridden on does, along its tiles' edges, bare snow past them.)
        const stood = finer ? tileWoods.get(t) : undefined;
        if (stood) { stood.held++; trees = stood; }
        else if (woodsGrown) { trees = { woods: yield* woodsGrown.plant(t.x0, t.z0, size, kind === 'far' ? 1 : false), held: 1, shown: false }; if (kind !== 'far') tileWoods.set(t, trees); }
        done = true;
      } finally { if (!done) letGo(); }
      return {
        show: (on) => {
          for (const m of made) if (on) tileGroup.add(m); else m.removeFromParent();
          if (on && ground) { t.fine = ground.data; t.by = Math.round(slice.tiles!.cell / ground.cell); ground = null; }
          if (trees && trees.shown !== on) {
            trees.shown = on; trees.woods.show(on);
            if (on) for (const w of trees.woods.trees) keepTree(w.x, w.z, trunkOf(w.tall), w.tall, w.kind);
          }
        },
        dispose: letGo,
      };
    };
    /**
     * A block of the country past the far land (`SkiSlice.blocks`), as the far land's own is drawn and in the same pieces, each as large as
     * a tile and hidden while its tile is drawn: whichever of the two came first.
     */
    const blockPieces = new Map<number, Piece[]>(), tiled = new Set<number>(), blockGroup = new Group();
    blockGroup.name = 'blocks';
    parts.push(blockGroup);
    const block = function* (t: Tile): Generator<void, TileMade> {
      const { cell: e, squares, margin: m, across } = slice.blocks!, n = squares + 1 + 2 * m, D = t.data!, per = FIT_SMALL, many = squares / per, own: Piece[] = [], heap = new Heap();
      let mesh: Mesh | null = null;
      const H = (i: number, j: number) => D[(j + m) * n + i + m];
      const point = (B: MeshBuilder, i: number, j: number, drop = 0) => {
        const x = t.x0 + i * e, z = t.z0 + j * e, y = H(i, j), k = worldSlope(y), gx = (k * (H(i + 1, j) - H(i - 1, j))) / (2 * e), gz = (k * (H(i, j + 1) - H(i, j - 1))) / (2 * e), nl = Math.hypot(gx, 1, gz);
        const hollow = Math.min(1, Math.max(-1, (((H(i + 1, j) + H(i - 1, j) + H(i, j + 1) + H(i, j - 1)) / 4 - y) / e) * 9));
        return B.addVertex(x, y - drop, z, -gx / nl, 1 / nl, -gz / nl, x * 0.012, z * 0.012, 0.3, 0.3, 0.31, y < 0.5 ? 1 : 0, 0, hollow, Math.min(1.3, Math.max(0, (worldHeight(y) - 60) / 600)));
      };
      let done = false;
      const letGo = () => mesh?.geometry.dispose();
      try {
        for (let q = 0; q < many; q++) {
          for (let p = 0; p < many; p++) {
            const B = heap.builder, ids = new Map<number, number>();
            const vertex = (i: number, j: number) => { const k = j * n + i; let v = ids.get(k); if (v === undefined) ids.set(k, (v = point(B, i, j))); return v; };
            const hung = (i: number, j: number) => point(B, i, j, 6 + (18 * Math.hypot(H(i + 1, j) - H(i - 1, j), H(i, j + 1) - H(i, j - 1))) / (2 * e));
            fitSmall(p * per, q * per, COUNTRY_WITHIN, (i, j) => cutAtShore(H(i, j), COUNTRY_WITHIN), () => true, (ai, aj, bi, bj, ci, cj) => B.addTriangle(vertex(ai, aj), vertex(bi, bj), vertex(ci, cj)), (ai, aj, bi, bj) => {
              const a = vertex(ai, aj), b = vertex(bi, bj), c = hung(ai, aj), d = hung(bi, bj);
              B.addTriangle(a, b, c); B.addTriangle(b, d, c); B.addTriangle(a, c, b); B.addTriangle(b, c, d);
            });
            own.push(heap.piece());
          }
          yield;
        }
        mesh = heap.laid((B) => lit(B, look.far));
        yield;
        done = true;
      } finally { if (!done) letGo(); }
      const key = t.row * across + t.column, whole = mesh;
      return {
        // (By the tiles drawn as it is shown: some may have come, or gone, as it was being made.)
        show: (on) => {
          if (!on) { whole.removeFromParent(); return; }
          own.forEach((p, k) => p.show(!tiled.has((t.row * many + Math.floor(k / many)) * across * many + t.column * many + (k % many))));
          blockPieces.set(key, own); blockGroup.add(whole);
        },
        dispose: () => { blockPieces.delete(key); whole.removeFromParent(); letGo(); },
      };
    };
    const blockCovered = (t: Tile, on: boolean) => { const p = under.get(t.row * slice.blocks!.across + t.column); p?.show(!on); };
    const covers = (t: Tile, on: boolean) => {
      const { across, west = 0, north = 0, squares, cell } = slice.tiles!, c = t.column - west, r = t.row - north, wideOf = Math.round(((far.nx - 1) * far.cell) / (squares * cell));
      if (c >= 0 && r >= 0 && c < wideOf && r < wideOf) { pieces[r * wideOf + c]?.show(!on); return; }
      const key = t.row * across + t.column, bs = slice.blocks;
      if (on) tiled.add(key); else tiled.delete(key);
      if (!bs) return;
      const many = across / bs.across, p = blockPieces.get(Math.floor(t.row / many) * bs.across + Math.floor(t.column / many))?.[(t.row % many) * many + (t.column % many)];
      p?.show(!on);
    };
    return { parts, runOf: (g) => lit(gridBuilder(g, () => 0, 1.5, true), look.snow), tile, covered: covers, block, blockCovered };
  }

  // The path's edges marked with poles every twenty metres.
  // (On a run that parts, along each way from where it parts, and none standing on another's path.)
  const marks: Matrix4[] = [];
  for (const w of ways) for (let s = w.from && Math.ceil(w.from / 20) * 20; s <= w.length; s += 20) for (const side of [0, 1]) {
    const e = w.edges(s), p = w.at(s, e[side] + (side ? 1 : -1));
    if (ways.some((o) => o !== w && o.outside(o.frame(p.x, p.z)) < 0)) continue;
    marks.push(new Matrix4().makeTranslation(p.x, height(p.x, p.z) + 0.75, p.z));
  }
  const poles = new InstancedMesh(POLE, POLE_PAINT, marks.length);
  marks.forEach((m, i) => poles.setMatrixAt(i, m));
  poles.name = 'poles';
  group.add(poles);

  // The woods: the game's own, or, on a phone or with plain snow, drawn simply.
  let woodsGrown: Woods;
  {
    const onSnow = (x: number, z: number) => !Number.isNaN(gridAt(snow, x, z));
    /** How thick the trees stand on the run's own snow (`Glade`): none by its top and foot, nor where the cave's camp is. */
    const thin = glade && ((x: number, z: number) => {
      if (!onSnow(x, z)) return 1;
      const f = way.frame(x, z), [lo, hi] = edges(f.s);
      if (f.s < 40 || f.s > way.length - 70 || keepOff?.(x, z)) return 0;
      const line = glade.line(f.s), off = f.left - line, clear = glade.clear(f.s), room = Math.max(4, (off > 0 ? hi - line : line - lo) - clear);
      return Math.abs(off) < clear ? 0 : GLADE.few + (1 - GLADE.few) * smooth01((Math.abs(off) - clear) / room) ** 1.5;
    });
    const groundAt = (x: number, z: number) => intoNear(x, z) > 0 || !!tiles?.ready(x, z);
    const ground: WoodsGround = {
      buried: DEEPER * 0.8,
      box: [nearBox[0], nearBox[1], nearBox[2], nearBox[3]], heightAt: height, worldHeight,
      steepAt: (x, z) => (Math.hypot(height(x + 2, z) - height(x - 2, z), height(x, z + 2) - height(x, z - 2)) / 4) * worldSlope(height(x, z)),
      coverAt: (x, z) => {
        const i = Math.round((x - far.x0) / far.cell), j = Math.round((z - far.z0) / far.cell);
        return i < 0 || j < 0 || i >= far.nx || j >= far.nz ? coverPast(x, z) : woodsCover[j * far.nx + i];
      },
      cover: { data: woodsCover, nx: far.nx, nz: far.nz, x0: far.x0, z0: far.z0, cell: far.cell },
      coverPast: wideCover && wide ? { data: wideCover, nx: wide.nx, nz: wide.nz, x0: wide.x0, z0: wide.z0, cell: wide.cell } : undefined,
      lift: woodsUp ? woodsUp - FAR_WOODS_AT : 0,
      // (Nor where the land about the run does not lie, inside its box or not: the country there has its woods painted on it.)
      birches: BIRCH_WOODS.has(slice.world), oaks: OAK_WOODS.has(slice.world), thin,
      mapped: real ? (x, z) => {
        const k = squareOf(real, x, z), t = k < 0 ? 0 : real.trees[k];
        return t ? { of: (['spruce', 'pine', 'leaved'] as const)[(t >> 6) - 1], tall: (t & 63) / 2, crowns: real.crowns[k] / 15 } : null;
      } : undefined,
      roams: slice.tiles && files !== undefined ? {
        box: landBox(),
        ready: (x, z, size) => groundAt(x, z) && groundAt(x + size, z) && groundAt(x, z + size) && groundAt(x + size, z + size),
      } : real && asked && woods ? { box: farBox, ready: (x, z, size) => intoNear(x + size / 2, z + size / 2) > 0 } : undefined,
      keepOff: (x, z) => !!roads?.at(x, z, 2.2) || !!trains?.by(x, z, 1.5) || !!river?.wet(x, z, 1.5) || !!houses?.near(x, z, 2.5) || inField(x, z) || !tiles && !real && intoNear(x, z) <= 0 || !thin && (onSnow(x, z) || onSnow(x + 3, z) || onSnow(x - 3, z) || onSnow(x, z + 3) || onSnow(x, z - 3)),
      seed: [...slice.world].reduce((h, c) => Math.imul(h ^ c.charCodeAt(0), 16777619) >>> 0, 2166136261) % 99991, sky: game?.sky ?? [0.5, 0.6, 0.75],
    };
    // (Or drawn simply, the same trees in the same places: `slopePlainTrees.ts`.)
    woodsGrown = woods && game ? sliceWoods(ground, woods) : plainWoods(ground, !asked);
    group.add(woodsGrown.group);
    // (And past the tiles: those of the country at sixteen metres, once it is there. Drawn simply, only on land with no tile.)
    // (On a real land with no tiles at all, the Ahr's: all of its country past the run's own box so, thinner sooner, half of it being wood.)
    if (!slice.tiles && real && asked && woods) outWoods = farWoods({
      size: 512, x0: far.x0, z0: far.z0, box: farBox, from: 1200, reach: 3600, tiled: () => false, ready: () => true,
      wooded: (x0, z0, s) => { for (let z = z0; z <= z0 + s; z += real.cell) for (let x = x0; x <= x0 + s; x += real.cell) { const k = squareOf(real, x, z); if (k >= 0 && real.trees[k]) return true; } return false; },
      plant: (...a) => woodsGrown.plant(...a),
    });
    if (slice.tiles && tiles) {
      const size = slice.tiles.squares * slice.tiles.cell, inFar = (x: number, z: number) => x > far.x0 && z > far.z0 && x < far.x0 + (far.nx - 1) * far.cell && z < far.z0 + (far.nz - 1) * far.cell;
      outWoods = farWoods({
        size, x0: far.x0, z0: far.z0, box: landBox(), ...(simple ? { from: 2600, reach: 2600 } : { from: 3200 }), tiled: (x, z) => tiles!.has(x, z), ready: (x, z) => inFar(x, z) || !!under16?.drawn(x, z),
        wooded: real ? (x0, z0, s) => { for (let z = z0; z <= z0 + s; z += real.cell) for (let x = x0; x <= x0 + s; x += real.cell) { const k = squareOf(real, x, z); if (k >= 0 && real.trees[k]) return true; } return false; } : (x0, z0, s) => { for (let j = 0; j <= 8; j++) for (let i = 0; i <= 8; i++) { const c = ground.coverAt(x0 + (i * s) / 8, z0 + (j * s) / 8); if (c === COVER.forest || c === COVER.pasture || c === COVER.moor) return true; } return false; },
        plant: (...a) => woodsGrown.plant(...a),
      });
    }
  }

  // Instanced 3D snow-capped boulders along steep rock/snow borders and off-piste flanks to break up the 2.5D heightfield silhouette.
  let boulders: ReturnType<typeof sliceRocks> | undefined;
  if (asked) {
    boulders = sliceRocks({
      buried: DEEPER * 0.8,
      box: [nearBox[0], nearBox[1], nearBox[2], nearBox[3]],
      heightAt: height,
      snowAt,
      steepAt: (x, z) => (Math.hypot(height(x + 2, z) - height(x - 2, z), height(x, z + 2) - height(x, z - 2)) / 4) * worldSlope(height(x, z)),
      keepOff: (x, z) => intoNear(x, z) <= 20 || coverAt(x, z) === COVER.sea || coverAt(x, z) === COVER.lake || !!keepOff?.(x, z),
      nearPiste: (x, z) => nearestNow(x, z).out,
      seed: slice.world,
    });
    group.add(boulders.group);
  }

  if (houses) group.add(houses.group);
  const vines: Vines | null = dress?.vines ? makeVines(dress.vines, [ox, oz], (x, z) => height(x, z), (x, z) => !tiles?.has(x, z) || intoNear(x, z) > 0 || !Number.isNaN(tiles.height(x, z))) : null;
  if (vines) group.add(vines.group);
  await pause?.(0.92);
  // Where the trees drawn stand, for what goes into them (`Land.treeNear`): the game's own, or those drawn simply; kept in squares of
  // eight metres. How far out each one's trunk and lower boughs reach, from how tall it is.
  // Pack cell coordinates into a single integer key (supports +-32767 cells = +-262 km) to avoid 9 string allocations per `treeNear` call.
  const TREE_CELL = 8, treeCells = new Map<number, Met[]>();
  const treeKey = (i: number, j: number) => Math.imul(i + 32768, 65536) + (j + 32768);
  const keepTree = (x: number, z: number, r: number, tall: number, kind = 'spruce') => {
    const key = treeKey(Math.floor(x / TREE_CELL), Math.floor(z / TREE_CELL));
    let cell = treeCells.get(key);
    if (!cell) treeCells.set(key, (cell = []));
    const stout = stoutOf(tall, kind !== 'spruce' && kind !== 'pine');
    cell.push({ x, z, r, tall, stout, core: coreOf(tall, stout) });
  };
  /** (And one let go of, with the tile it stood on.) */
  const dropTree = (x: number, z: number) => {
    const key = treeKey(Math.floor(x / TREE_CELL), Math.floor(z / TREE_CELL)), cell = treeCells.get(key), k = cell?.findIndex((t) => t.x === x && t.z === z) ?? -1;
    if (k >= 0) cell!.splice(k, 1);
    if (cell && !cell.length) treeCells.delete(key);
  };
  const trunkOf = (tall: number) => Math.min(1.5, Math.max(0.5, 0.1 * tall));
  if (woodsGrown) for (const t of woodsGrown.group.userData.trees as { x: number; z: number; tall: number; kind?: string }[]) keepTree(t.x, t.z, trunkOf(t.tall), t.tall, t.kind);
  /** Every tree whose foot is within `r` metres. */
  const treesAbout = (x: number, z: number, r: number) => {
    const out: Met[] = [];
    for (let j = Math.floor((z - r) / TREE_CELL); j <= Math.floor((z + r) / TREE_CELL); j++) for (let i = Math.floor((x - r) / TREE_CELL); i <= Math.floor((x + r) / TREE_CELL); i++) {
      for (const t of treeCells.get(treeKey(i, j)) ?? []) if ((t.x - x) ** 2 + (t.z - z) ** 2 < r * r) out.push(t);
    }
    if (houses) out.push(...houses.about(x, z, r));
    return out;
  };
  const treeNear = (x: number, z: number, r: number, firm = false) => {
    const i0 = Math.floor(x / TREE_CELL), j0 = Math.floor(z / TREE_CELL);
    let best: { x: number; z: number; r: number; tall: number } | null = null, most = Infinity;
    for (let j = j0 - 1; j <= j0 + 1; j++) for (let i = i0 - 1; i <= i0 + 1; i++) for (const t of treeCells.get(treeKey(i, j)) ?? []) {
      if (firm && !t.core) continue;
      const d = Math.hypot(x - t.x, z - t.z) - (firm ? t.core! : t.r) - r;
      if (d < 0 && d < most) { most = d; best = firm ? { x: t.x, z: t.z, r: t.core!, tall: t.tall } : t; }
    }
    // (And a house's wall, as a trunk that would keep one as far out of it.)
    return best ?? houses?.near(x, z, r) ?? null;
  };

  // Where a kicker may stand: where the land falls away after its lip at least as steeply as a landing wants, and is not too steep
  // or too tilted across where it is built; and where it can be come up to (`kickerReachable`).
  function kickableOn(at: (s: number, left: number) => { x: number; z: number; dx: number; dz: number }, length: number, s: number, left: number, kick: number, least?: number) {
    if (s + kick + 40 > length - 30) return false;
    if (!kickerReachable(at, height, s, kick, least)) return false;
    const h = (u: number, l = left) => { const p = at(u, l); return height(p.x, p.z); };
    const fallAfter = (h(s + kick + 4) - h(s + kick + 30)) / 26, fallOn = (h(s) - h(s + kick)) / kick, tilt = Math.abs(h(s + kick / 2, left - 3) - h(s + kick / 2, left + 3)) / 6;
    return fallAfter > Math.tan((13 * Math.PI) / 180) && fallOn < Math.tan((30 * Math.PI) / 180) && fallOn > Math.tan((5 * Math.PI) / 180) && tilt < 0.2;
  }
  const kickable = (s: number, left: number, kick: number, least?: number) => way.kickable(s, left, kick, least);
  // (The mountains' shadows under its sun, worked out once: `ridgeShade`.)
  const SUN: [number, number, number] = [-0.6, 0.42, -0.5], shade = ridgeShade(far, near, SUN);
  // (The evening's stands some eighteen degrees up, and further round: from there it comes down along the valley, and lies on two
  // thirds of every piste of the resort and nearly all of most. A little to either side of it, half of them are in shadow from top to
  // foot. `EVENING_SUN` in `native/src/hm_game.c`.)
  const EVENING_SUN: [number, number, number] = [-0.39, 0.26, -0.676];
  let eveningShade: RidgeShade | null = null;

  /** Whether so at a point and forty metres about it, or it is the box's own ground there. */
  const about = (x: number, z: number, so: (x: number, z: number) => boolean) => [[0, 0], [40, 0], [-40, 0], [0, 40], [0, -40]].every(([a, b]) => intoNear(x + a, z + b) > 0 || so(x + a, z + b));
  /** Whether the finer ground has come at a point, to be gone about on. */
  const come = (x: number, z: number) => !!tiles && about(x, z, (a, b) => tiles!.ready(a, b));
  return {
    name: `${slice.worldName}, below ${slice.peak}`, short: `below ${slice.peak}`,
    // (Its heights as the world has them: the slice's land above some height was brought lower.)
    about: `${(ways[0].length / 1000).toFixed(2)} km from ${worldHeight(slice.run.heights[0]).toFixed(0)} m to ${worldHeight(slice.run.heights[slice.run.heights.length - 1]).toFixed(0)} m`,
    drop: (y: number) => worldHeight(slice.run.heights[0]) - worldHeight(y),
    fall: worldHeight(slice.run.heights[0]) - worldHeight(slice.run.heights[slice.run.heights.length - 1]),
    get length() { return way.length; },
    half: slice.half, origin: [ox, oz], loose: LOOSE[slice.world], edges, height: heightHere, snowAt, treeNear, treesAbout, frame, at, kickable, group,
    // (Which way down is ridden, on a run that parts: kept to the one ridden on until another's path is two metres nearer, so that
    // where the two paths lie side by side, as they part, it does not go to and fro.)
    ...(ways.length > 1 ? {
      ways,
      way: () => ways.indexOf(way),
      setWay: (w: number) => { way = ways[Math.max(0, Math.min(ways.length - 1, w))]; },
      wayAt: (x: number, z: number) => {
        const at = (w: (typeof ways)[number]) => { const i = ways.indexOf(w), f = w.near(x, z, askHints[i]); askHints[i] = f.s; return w.outside(f); };
        // (And where each way is a piste with a top of its own, only once another's path is six metres nearer: where two come
        // together, a skier between them went from the one to the other and back within a second.)
        let best = way, out = at(way) - (ways.some((q, n) => n > 0 && q.from === 0) ? 6 : 2);
        // (Never onto a way that is the one ridden, here: two pistes that have come together are one line to the foot, each with its
        // own breadth along it, and a skier wide of the one's was taken onto the other, its kickers and gates changed under it.)
        const mine = way.at(askHints[ways.indexOf(way)] ?? 0, 0);
        for (const w of ways) {
          if (w === way) continue;
          const o = at(w), theirs = w.at(askHints[ways.indexOf(w)] ?? 0, 0);
          if (Math.hypot(theirs.x - mine.x, theirs.z - mine.z) < 1.5 && theirs.dx * mine.dx + theirs.dz * mine.dz > 0.98) continue;
          if (o < out) { best = w; out = o; }
        }
        return ways.indexOf(best);
      },
    } : {}),
    // (Off the piste, as far out over the land about the run as it is drawn, short of its edge by thirty metres.)
    // (And over the country, where its finer ground has come, some way past there too, and it is not the sea.)
    roam: (x, z) => (intoNear(x, z) > 30 || come(x, z) && height(x, z) > 0.6) && !inRiver(x, z),
    ...(river ? { river, wet: inRiver } : {}),
    ...(trains ? { trains } : {}),
    ...(tiles ? { lands: (x: number, z: number) => about(x, z, (a, b) => tiles!.has(a, b)), tilesCome: come } : {}),
    drawnAt,
    ...(roads ? { onRoad: (x: number, z: number) => !Number.isNaN(roads.floor(x, z)) || !!roads.at(x, z, 0.4), trodden: (x: number, z: number) => (roads.at(x, z, 0.4)?.road.rank ?? 0) < 0, nearRoad: (x: number, z: number, reach: number, paved?: boolean) => roads.nearest(x, z, reach, paved), roadAhead: (x: number, z: number, y: number, dx: number, dz: number, look: number) => roads.ahead(x, z, y, dx, dz, look), goIn: (x: number, z: number, y: number) => roads.goIn(x, z, y), eyeIn: (p: { x: number; y: number; z: number }) => roads.eyeIn(p) } : {}),
    ...(wide ? { bounds: [wide.x0, wide.z0, wide.x0 + (wide.nx - 1) * wide.cell, wide.z0 + (wide.nz - 1) * wide.cell] as [number, number, number, number] } : {}),
    keepAbout: (x, z, high = 0, room = 0) => {
      const now = performance.now(), share = lastLod.within < TERRAIN_LOD.normal.within ? 0.6 : 1;
      under16?.update(x, z, now, share); tiles?.update(x, z, now, share, Math.max(0, high), room); outWoods?.update(x, z, share);
      trains?.settle(x, z, besideRoads, come);
    },
    ...(vines ? { standing: () => ({ woods: outWoods?.stats(), houses: houses?.stats(), vines: vines.stats() }) } : {}),
    ...(tiles ? { laying: () => tiles!.busy() } : {}),
    open: !!tiles, tileStats: tiles ? () => ({ ...tiles!.stats(), ...(under16 ? { blocks: under16.stats() } : {}), ...(outWoods ? { woods: outWoods.stats() } : {}), ...(houses ? { houses: houses.stats() } : {}) }) : undefined, lod, lodStats, fog: wide ? [5000, 24000] : [3000, 11000], sun: SUN, sky: 1.0, shade, evening: { sun: EVENING_SUN, shade: () => (eveningShade ??= ridgeShade(far, near, EVENING_SUN)) },
    // (None painted on a land whose finer tiles have trees of their own: seen from afar the painted woods were a grey band along every
    // shore, with the snow ending above it (asked: "because it is winter in this game, the snow line can go all the way down to coast
    // all over the map"). Snow then, down to the sea.)
    farWoods: slice.tiles || real ? -1 : woodsUp ? (woodsUp - 60) / 600 : undefined,
    trees: woodsGrown || houses || boulders || vines ? (eye, seconds) => { woodsGrown?.update(eye, seconds); houses?.update(eye); vines?.update(eye); boulders?.update(eye); } : undefined,
    dispose: () => {
      // (Every shape it made, and the materials of its own; not those every land shares, the game's snow and far land and the poles'
      // paint, nor the pictures of snow, but its own copy of one. The poles' shape is shared too, but let go of with the rest, as
      // the woods' cards are: it is made again on the graphics card when next drawn.)
      tiles?.dispose(); outWoods?.dispose(); houses?.dispose(); vines?.dispose();
      if (marksMap) { clearGroundMarks(marksMap.map); marksMap.map.dispose(); }
      if (paintedFar) { paintedFar.take(); paintedFar.dispose(); }
      under16?.dispose(); roads?.dispose(); trains?.dispose(); simple?.dispose();
      woodsGrown?.dispose();
      const shared = new Set<Material>([POLE_PAINT, boulderMaterial(), ...(asked ? [asked.snow, asked.far, ...(asked.snowEdge ? [asked.snowEdge] : [])] : [])]);
      const disposedMats = new Set<Material>();
      group.traverse((o) => {
        const m = o as Mesh;
        if (!m.isMesh) return;
        m.geometry.dispose();
        for (const material of Array.isArray(m.material) ? m.material : [m.material]) {
          if (!shared.has(material) && !material.userData?.shared && !disposedMats.has(material)) {
            disposedMats.add(material);
            material.dispose();
          }
        }
        (m as unknown as { dispose?: () => void }).dispose?.();
      });
      pisteMap?.dispose(); painted?.dispose();
      group.removeFromParent();
    },
  };
}

/**
 * A fir laden with snow: `tiers` cones one over another, dark green below each and white over, for a tree a metre high (scaled); open
 * underneath, which is never seen; with a trunk under it, or (far off, where it would not be seen) none.
 */
/**
 * Snow that glints near the eye, as the game's snow does (`snowGlints`, `glinting`): here and there a grain of ice that flashes the sun
 * where its face turns it to the eye (asked: "a bit of snow sparkle ... also close by groomed / snow surface?"); fewer on packed snow.
 */
function glintingSnow(o: { map: Texture; roughness: number; vertexColors?: boolean }, share = 0.45): MeshStandardNodeMaterial {
  const m = new MeshStandardNodeMaterial({ color: 0xffffff, ...o });
  glinting(m, snowGlints(float(share)));
  return m;
}

function snowyFir(tiers: number, sides: number, trunked: boolean): BufferGeometry {
  const parts: BufferGeometry[] = [], green = new Color(0.07, 0.15, 0.1), white = new Color(0.9, 0.93, 0.97), c = new Color();
  for (let t = 0; t < tiers; t++) {
    const r = 0.36 * (1 - t / (tiers + 0.6)), h = tiers === 1 ? 0.95 : 0.5, y0 = tiers === 1 ? 0.05 : 0.12 + t * 0.27;
    const g = new ConeGeometry(r, h, sides, 1, true).translate(0, y0 + h / 2, 0).toNonIndexed();
    const p = g.getAttribute('position'), col = new Float32Array(p.count * 3);
    for (let k = 0; k < p.count; k++) {
      const up = (p.getY(k) - y0) / h;
      c.copy(green).lerp(white, smooth01((up - 0.25) / 0.5) * 0.85);
      col.set([c.r, c.g, c.b], k * 3);
    }
    g.setAttribute('color', new BufferAttribute(col, 3));
    g.deleteAttribute('uv');
    parts.push(g);
  }
  if (trunked) {
    const trunk = new CylinderGeometry(0.035, 0.05, 0.2, 5, 1, true).translate(0, 0.1, 0).toNonIndexed();
    trunk.deleteAttribute('uv');
    trunk.setAttribute('color', new BufferAttribute(new Float32Array(trunk.getAttribute('position').count * 3).map((_, k) => [0.2, 0.13, 0.08][k % 3]), 3));
    parts.push(trunk);
  }
  return mergeGeometries(parts)!;
}

/**
 * Whether a kicker at `s` along a run, `kick` metres long, can be come up to and flown off: not where the run turns hard between a
 * little before it and past where a skier comes down, nor where the run gives too little speed to come up to it with. (Here, for the
 * land's own `kickable` and for the cave's, `sliceGround` in `slopeDungeon.ts`, which finds where the kickers will stand before the
 * land is made: kept apart, the cave kept out of the way of kickers that were never built.)
 *
 * A kicker throws straight on: at the end of Lake Wall laid by hand, `LAID` in `tools/skiRun.ts`, where the run turns 65 degrees, the
 * demo run came down off one on the slope beside the run, too hard. The runs the search found turn no more than 44 under any.
 *
 * And the speed, how fast a skier gliding down the line's last 150 metres comes up to it, from eight metres a second, as after a
 * landing, slowed by the snow and the air: Lake Wall's at 632 metres stood just past a col where the line all but levels out, found at
 * some 20 km/h, and the demo run, slowed for the kicker before, came up to it at 19 whatever it tried, and made no trick on it. Every
 * other kicker of every run is come up to at 45 and more.
 */
export function kickerReachable(at: (s: number, left: number) => { x: number; z: number; dx: number; dz: number }, height: (x: number, z: number) => number, s: number, kick: number, least = 35 / 3.6): boolean {
  const a = at(s - 10, 0), heading = Math.atan2(a.dz, a.dx);
  for (let u = s - 6; u <= s + kick + 40; u += 4) {
    const b = at(u, 0), d = Math.atan2(b.dz, b.dx) - heading;
    if (Math.abs(Math.atan2(Math.sin(d), Math.cos(d))) > (50 * Math.PI) / 180) return false;
  }
  let v = 8;
  for (let u = Math.max(0, s - 150); u < s; u += 4) {
    const p = at(u, 0), q = at(u + 4, 0), slope = Math.atan((height(p.x, p.z) - height(q.x, q.z)) / 4);
    v = Math.sqrt(Math.max(0, v * v + 2 * 4 * (9.8 * (Math.sin(slope) - 0.06 * Math.cos(slope)) - 0.003 * v * v)));
  }
  // (`least`: how fast it is to be come up to, metres a second; more is asked of a small kicker, which gives little time in the air.)
  return v >= least;
}
