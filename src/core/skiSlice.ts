/**
 * A ski run's slice of a world, as it is kept and read (`skiRun.ts` makes it; `lab/slope.ts` skis it): the run's line, and the snow
 * lying on the world's land about it, at three grains.
 *
 * - `snow`: within `half` metres of the line, at a metre: the near land as the walk page makes it (`makeSquare` in `stream.ts`),
 *   smoothed a little as snow lies on it and a little deeper. Nothing (`NaN`) further off. Of it, the skiable path is what lies within
 *   the run's `piste`; the rest is there to be seen.
 * - `near`: the same snow about the run, some hundreds of metres out, at four metres.
 * - `far`: the land of the country round about, some kilometres out, at sixteen metres; and what lies on it (`COVER`), at the same grain.
 *
 * Heights are kept in steps (a centimetre, a decimetre) above the lowest, in sixteen bits, written out as base 64: a file of about a
 * megabyte rather than four.
 */

/** Sparse 64×64 tile storage for large grids (like a multi-kilometre resort's 1 m snow lattice, ~95% empty). */
export const SPARSE_TILE = 64;
export interface SparseTiles { tile: number; tx: number; tz: number; tiles: (Float32Array | null)[] }

/** Heights on a lattice: the first point's place, the spacing, how many each way, and the heights by rows from the north-west. */
export interface Grid { x0: number; z0: number; cell: number; nx: number; nz: number; data: Float32Array; sparse?: SparseTiles }

/** Reads a single cell of a dense or sparse `Grid` (`NaN` if empty). */
export function gridGet(g: Grid, i: number, j: number): number {
  const s = g.sparse;
  if (!s) return g.data[j * g.nx + i];
  const tile = s.tiles[(j >> 6) * s.tx + (i >> 6)];
  return tile ? tile[((j & 63) << 6) | (i & 63)] : NaN;
}

/** Writes a single cell of a dense or sparse `Grid`, lazily allocating a 64×64 tile only for non-`NaN` writes. */
export function gridSet(g: Grid, i: number, j: number, v: number): void {
  const s = g.sparse;
  if (!s) { g.data[j * g.nx + i] = v; return; }
  const tk = (j >> 6) * s.tx + (i >> 6);
  let tile = s.tiles[tk];
  if (!tile) {
    if (Number.isNaN(v)) return;
    tile = new Float32Array(SPARSE_TILE * SPARSE_TILE).fill(NaN);
    s.tiles[tk] = tile;
  }
  tile[((j & 63) << 6) | (i & 63)] = v;
}

/** Whether any non-`NaN` cell exists in `[i0..i1] × [j0..j1]` (inclusive). */
export function gridHasBox(g: Grid, i0: number, j0: number, i1: number, j1: number): boolean {
  const s = g.sparse;
  if (!s) {
    for (let j = j0; j <= j1; j++) for (let i = i0, k = j * g.nx + i0; i <= i1; i++, k++) if (g.data[k] === g.data[k]) return true;
    return false;
  }
  const ti0 = i0 >> 6, ti1 = i1 >> 6, tj0 = j0 >> 6, tj1 = j1 >> 6;
  for (let tj = tj0; tj <= tj1; tj++) for (let ti = ti0; ti <= ti1; ti++) {
    const tile = s.tiles[tj * s.tx + ti];
    if (!tile) continue;
    const x0 = Math.max(i0, ti << 6) & 63, x1 = Math.min(i1, (ti << 6) + 63) & 63;
    const y0 = Math.max(j0, tj << 6) & 63, y1 = Math.min(j1, (tj << 6) + 63) & 63;
    for (let y = y0; y <= y1; y++) for (let x = x0, k = (y << 6) + x0; x <= x1; x++, k++) if (tile[k] === tile[k]) return true;
  }
  return false;
}

export interface SkiSlice {
  /** The world's seed and name; the peak the run comes down from, and how far from it. */
  world: string; worldName: string; peak: string;
  /** What lies beside the slice, its woods, houses and vines, named by what is in them (`?v=`): the service worker keeps such a file for good by its name. */
  dressed?: string;
  /**
   * The line (a point every `step` metres from its top, in the world's coordinates), the snow's height along it, and what it is like;
   * at each point of it, how far to its right (less than nothing) and its left the skiable path reaches (`piste`); and how the land
   * above some height was brought lower for the slice (`squash`: heights over `above` kept at `keep` of what they were over it;
   * and, once its mountains have been given their height back, `tools/sculpt.ts`, `shade`: how much steeper than it stands it is still to be shaded).
   */
  run: { step: number; points: [number, number][]; heights: number[]; drop: number; length: number; mean: number; steepest: number; piste: [number, number][]; squash: { above: number; keep: number; shade?: number } };
  /** How far either side of the line the snow at a metre reaches. */
  half: number;
  snow: Grid; near: Grid; far: Grid;
  /** What lies at each point of `far` (`COVER` in `world.ts`). */
  cover: Uint8Array;
  /**
   * The mountains beyond `far`, on real land only: a coarser lattice all about it, its points on `far`'s own along `far`'s edge, and
   * nothing kept within that (`NaN`). To be looked at, never ridden.
   */
  wide?: Grid;
  /** Past the far land, where its finer tiles go on: the country under them at the far land's own step, in blocks each of so many tiles, fetched as they are come near. */
  blocks?: TileSet;
  /** The country finer than `far` has it, in tiles fetched as the eye comes near them (`game/slopeTiles.ts`); on real land only. */
  tiles?: TileSet;
}

/**
 * Where a land's tiles are, and which there are: `across` by `across` of them over all of `far`, each `squares` by `squares` of `cell`
 * metres, kept with `margin` points more all round (so that each can be shaded, and its rock raised, without asking the next), as
 * `<folder>/<row>-<column>.bin` beside the slice; `has`, a bit for each by rows, none where there is only sea; `v`, changed with what
 * is in them, so that no old one is taken for a new.
 */
/** (`down`, `west` and `north`, on a land whose tiles reach past its far land: how many rows there are, and how many columns and rows lie before the far land's least corner.) */
export interface TileSet { folder: string; cell: number; squares: number; margin: number; across: number; down?: number; west?: number; north?: number; has: string; v: string;
  /** The same tiles at half their step (`packFine`), for close about the eye: their files `f` before the name, what is in them told by `v`; which of them there are, and which there are at a quarter too, over that (`m`). */
  fine?: { v: string; has: string; metre: string } }
/** The least step a tile's heights are kept in, metres. */
export const TILE_STEP = 0.05;

/**
 * A tile's heights packed, before it is compressed: the lowest, then for each point by how many steps it differs from what the three
 * before it would have it be, which for land is nearly nothing, the low halves of those numbers first and then the high.
 */
export function packTile(data: Float32Array, n: number): Uint8Array {
  let base = Infinity;
  for (const y of data) base = Math.min(base, y);
  const q = Int32Array.from(data, (y) => Math.round((y - base) / TILE_STEP)), out = new Uint8Array(4 + 2 * n * n);
  if (q.some((v) => v > 32767)) throw new Error('a tile higher from foot to top than its steps can say');
  new DataView(out.buffer).setFloat32(0, base, true);
  for (let j = 0, k = 0; j < n; j++) for (let i = 0; i < n; i++, k++) {
    const l = i ? q[k - 1] : 0, u = j ? q[k - n] : 0, d = q[k] - (i && j ? l + u - q[k - n - 1] : l + u), z = ((d << 1) ^ (d >> 31)) & 0xffff;
    out[4 + k] = z & 255; out[4 + n * n + k] = z >> 8;
  }
  return out;
}
/** And unpacked: its heights by rows; or an error, if it is not what a tile `n` points across should be. */
export function unpackTile(b: Uint8Array, n: number): Float32Array {
  if (b.length !== 4 + 2 * n * n) throw new Error('not a tile');
  const base = new DataView(b.buffer, b.byteOffset).getFloat32(0, true), q = new Int32Array(n * n), out = new Float32Array(n * n);
  for (let j = 0, k = 0; j < n; j++) for (let i = 0; i < n; i++, k++) {
    const z = b[4 + k] | (b[4 + n * n + k] << 8), d = (z >>> 1) ^ -(z & 1), l = i ? q[k - 1] : 0, u = j ? q[k - n] : 0;
    // (To sixteen bits, as they were packed.)
    q[k] = (d + (i && j ? l + u - q[k - n - 1] : l + u)) & 0xffff;
    out[k] = base + q[k] * TILE_STEP;
  }
  return out;
}

/** The step what a tile at half the step has over the tile is kept in, metres: less than that of snow is nothing. */
export const FINE_STEP = 0.1;
/** Heights at half their step, by a smooth curve through the four about each new point: what the ground most likely does between them. */
export function halved(d: Float32Array, nx: number, nz: number): Float32Array {
  const mx = nx * 2 - 1, mz = nz * 2 - 1, out = new Float32Array(mx * mz);
  // (By a hole in the ground, straight between the two either side.)
  const mid = (a: number, b: number, c: number, e: number) => (a === a && e === e ? (9 * (b + c) - a - e) / 16 : (b + c) / 2);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const k = j * nx + i, o = 2 * j * mx + 2 * i;
    out[o] = d[k];
    if (i < nx - 1) out[o + 1] = i && i < nx - 2 ? mid(d[k - 1], d[k], d[k + 1], d[k + 2]) : (d[k] + d[k + 1]) / 2;
  }
  for (let j = 1; j < mz; j += 2) for (let i = 0; i < mx; i++) {
    const k = j * mx + i, b = out[k - mx], c = out[k + mx];
    out[k] = j > 1 && j < mz - 2 ? mid(out[k - 3 * mx], b, c, out[k + 3 * mx]) : (b + c) / 2;
  }
  return out;
}
/** The ground at half a grid's step packed, before it is compressed: at each point, by how many steps it differs from what that grid would have it be (`halved`), the low halves first. */
export function packFine(fine: Float32Array, of: Float32Array, nx: number, nz: number): Uint8Array {
  const by = halved(of, nx, nz), m = by.length, out = new Uint8Array(2 * m);
  if (fine.length !== m) throw new Error('not at half the step of its tile');
  for (let k = 0; k < m; k++) {
    const d = Math.round((fine[k] - by[k]) / FINE_STEP), z = ((d << 1) ^ (d >> 31)) & 0xffff;
    if (Math.abs(d) > 32767) throw new Error('a tile further from its coarser one than its steps can say');
    out[k] = z & 255; out[m + k] = z >> 8;
  }
  return out;
}
/** And unpacked, from the grid it is told by; or an error, if it is not of that grid's size. */
export function unpackFine(b: Uint8Array, of: Float32Array, nx: number, nz: number): Float32Array {
  const out = halved(of, nx, nz), m = out.length;
  if (b.length !== 2 * m) throw new Error('not a tile at half the step');
  for (let k = 0; k < m; k++) { const z = b[k] | (b[m + k] << 8); if (z) out[k] += ((z >>> 1) ^ -(z & 1)) * FINE_STEP; }
  return out;
}

const toBase64 = (b: Uint8Array) => { let s = ''; for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode(...b.subarray(i, i + 0x8000)); return btoa(s); };
const fromBase64 = (s: string) => { const t = atob(s), b = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) b[i] = t.charCodeAt(i); return b; };

/**
 * A grid as kept: heights in steps of `step` above `base`, 65535 for none; of each row only what lies from its first point to its
 * last (`spans`, where each row's starts and how many it keeps), so that the slice at a metre, a band through a broad box, is small.
 * A row with a long gap in it (`GAP` points with none: two runs' bands, far apart, in one land) is kept as the stretches either side
 * of the gap, not across it: `rows` then says how many stretches each row has, and `spans` holds them all in order. (None, one each.)
 */
interface KeptGrid { x0: number; z0: number; cell: number; nx: number; nz: number; base: number; step: number; spans: string; rows?: string; heights: string }
const GAP = 16;
const keepGrid = (g: Grid, step: number): KeptGrid => {
  let base = Infinity;
  for (let j = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++) { const v = gridGet(g, i, j); if (!Number.isNaN(v)) base = Math.min(base, v); }
  const spans: number[] = [], rows = new Uint16Array(g.nz), kept: number[] = [];
  let parted = false;
  for (let j = 0; j < g.nz; j++) {
    // (The row's stretches: each from a point with a height to the last before a gap of `GAP` without.)
    let a = -1, b = -1;
    const close = () => {
      spans.push(a, b - a + 1); rows[j]++;
      for (let i = a; i <= b; i++) { const v = gridGet(g, i, j); kept.push(Number.isNaN(v) ? 65535 : Math.min(65534, Math.round((v - base) / step))); }
    };
    for (let i = 0; i < g.nx; i++) if (!Number.isNaN(gridGet(g, i, j))) { if (a >= 0 && i - b > GAP) { close(); a = -1; } if (a < 0) a = i; b = i; }
    if (a >= 0) close(); else { spans.push(0, 0); rows[j] = 1; }
    if (rows[j] !== 1) parted = true;
  }
  return { x0: g.x0, z0: g.z0, cell: g.cell, nx: g.nx, nz: g.nz, base, step, spans: toBase64(new Uint8Array(new Int32Array(spans).buffer)), ...(parted ? { rows: toBase64(new Uint8Array(rows.buffer)) } : {}), heights: toBase64(new Uint8Array(new Uint16Array(kept).buffer)) };
};
const readGrid = (k: KeptGrid, sparse = false): Grid => {
  const spans = new Int32Array(fromBase64(k.spans).buffer), rows = k.rows ? new Uint16Array(fromBase64(k.rows).buffer) : null, q = new Uint16Array(fromBase64(k.heights).buffer);
  if (sparse) {
    const tx = Math.ceil(k.nx / SPARSE_TILE), tz = Math.ceil(k.nz / SPARSE_TILE), tiles: (Float32Array | null)[] = new Array(tx * tz).fill(null);
    const g: Grid = { x0: k.x0, z0: k.z0, cell: k.cell, nx: k.nx, nz: k.nz, data: new Float32Array(0), sparse: { tile: SPARSE_TILE, tx, tz, tiles } };
    let n = 0, at = 0;
    for (let j = 0; j < k.nz; j++) {
      const tj = (j >> 6) * tx, ly = (j & 63) << 6;
      for (let r = rows ? rows[j] : 1; r > 0; r--, at += 2) {
        const end = spans[at] + spans[at + 1];
        for (let i = spans[at]; i < end; i++) {
          const v = q[n++];
          if (v === 65535) continue;
          const tk = tj + (i >> 6);
          let tile = tiles[tk];
          if (!tile) tiles[tk] = tile = new Float32Array(SPARSE_TILE * SPARSE_TILE).fill(NaN);
          tile[ly | (i & 63)] = k.base + v * k.step;
        }
      }
    }
    return g;
  }
  const data = new Float32Array(k.nx * k.nz).fill(NaN);
  let n = 0, at = 0;
  for (let j = 0; j < k.nz; j++) for (let r = rows ? rows[j] : 1; r > 0; r--, at += 2) for (let i = spans[at]; i < spans[at] + spans[at + 1]; i++) { const v = q[n++]; data[j * k.nx + i] = v === 65535 ? NaN : k.base + v * k.step; }
  return { x0: k.x0, z0: k.z0, cell: k.cell, nx: k.nx, nz: k.nz, data };
};

/** The step a grid's heights are kept in: `least`, or as many times it as sixteen bits need to reach from its lowest to its highest. */
const stepFor = (g: Grid, least: number) => {
  let lo = Infinity, hi = -Infinity;
  for (const v of g.data) if (v < lo) lo = v; else if (v > hi) hi = v;
  return least * Math.max(1, Math.ceil((hi - lo) / (least * 65000)));
};

/** A slice written out as text (JSON). */
export function writeSlice(s: SkiSlice): string {
  const { snow, near, far, cover, wide, ...rest } = s;
  return JSON.stringify({ ...rest, snow: keepGrid(snow, stepFor(snow, 0.01)), near: keepGrid(near, stepFor(near, 0.01)), far: keepGrid(far, 0.1), cover: toBase64(cover), ...(wide ? { wide: keepGrid(wide, 0.1) } : {}) });
}

/** A slice read back from its text. Pass `{ sparse: true }` to keep large `snow` lattices in 64×64 sparse tiles. */
export function readSlice(text: string, options?: { sparse?: boolean }): SkiSlice {
  const o = JSON.parse(text);
  return { ...o, snow: readGrid(o.snow, !!options?.sparse), near: readGrid(o.near), far: readGrid(o.far), cover: fromBase64(o.cover), ...(o.wide ? { wide: readGrid(o.wide) } : {}) };
}

/** The height on a grid at a point, blended between the four lattice points about it; `NaN` where any of them is none, or off it. */
export function gridAt(g: Grid, x: number, z: number): number {
  const fx = (x - g.x0) / g.cell, fz = (z - g.z0) / g.cell;
  if (fx < 0 || fz < 0 || fx > g.nx - 1 || fz > g.nz - 1) return NaN;
  const i = Math.min(g.nx - 2, Math.floor(fx)), j = Math.min(g.nz - 2, Math.floor(fz)), tx = fx - i, tz = fz - j;
  const s = g.sparse;
  if (!s) {
    const k = j * g.nx + i, d = g.data;
    return d[k] * (1 - tx) * (1 - tz) + d[k + 1] * tx * (1 - tz) + d[k + g.nx] * (1 - tx) * tz + d[k + g.nx + 1] * tx * tz;
  }
  const li = i & 63, lj = j & 63;
  if (li < 63 && lj < 63) {
    const tile = s.tiles[(j >> 6) * s.tx + (i >> 6)];
    if (!tile) return NaN;
    const k = (lj << 6) | li;
    return tile[k] * (1 - tx) * (1 - tz) + tile[k + 1] * tx * (1 - tz) + tile[k + 64] * (1 - tx) * tz + tile[k + 65] * tx * tz;
  }
  return gridGet(g, i, j) * (1 - tx) * (1 - tz) + gridGet(g, i + 1, j) * tx * (1 - tz) + gridGet(g, i, j + 1) * (1 - tx) * tz + gridGet(g, i + 1, j + 1) * tx * tz;
}
