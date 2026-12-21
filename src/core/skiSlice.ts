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
  const { snow, near, far, cover, ...rest } = s;
  return JSON.stringify({ ...rest, snow: keepGrid(snow, 0.01), near: keepGrid(near, stepFor(near, 0.01)), far: keepGrid(far, 0.1), cover: toBase64(cover) });
}

/** A slice read back from its text. Pass `{ sparse: true }` to keep large `snow` lattices in 64×64 sparse tiles. */
export function readSlice(text: string, options?: { sparse?: boolean }): SkiSlice {
  const o = JSON.parse(text);
  return { ...o, snow: readGrid(o.snow, !!options?.sparse), near: readGrid(o.near), far: readGrid(o.far), cover: fromBase64(o.cover) };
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
