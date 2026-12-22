/**
 * The country in fine tiles, fetched as the eye comes near them and let go of behind it (`SkiSlice.tiles`; asked: "what kind of adaptive
 * streaming we could implement for the high res elevation detail to enable more roaming", and "Build streaming"). The country at sixteen
 * metres is always there, whole (or, past the far land, comes first itself, in blocks: `SkiSlice.blocks`); a tile of it is drawn finer where one has come: out to `REACH.far` as the far land is drawn, and
 * within `REACH.near` as the land about the run is, with trees standing on it, to be ridden.
 *
 * This keeps which tiles are wanted, fetches them, and has them made a step at a time, a little of each frame; how one is drawn is its
 * land's (`gameMeshes` in `slopeLand.ts`), which is asked for its steps.
 */
import { type TileSet, unpackTile } from '../src/core/skiSlice';

/** How near a tile is drawn as the ground ridden on, and how near finer than the country at all, in metres; how much further before it is let go of. */
const REACH = { near: 1400, far: 3200, more: 250 };
/** How many are fetched at once; how long until one that did not come is asked for again, at first and at most (seconds). */
const FETCHES = 6, AGAIN = [2, 30];
/** How much of a frame making them may take, milliseconds (a step begun is finished); how far ahead of the eye they are wanted, seconds. */
const BUDGET = 3, AHEAD = 8;

export type TileKind = 'far' | 'near';
/** What a tile is drawn with, once made: shown or not, and let go of. */
export interface TileMade { show(on: boolean): void; dispose(): void }
export interface Tile {
  row: number; column: number;
  /** Its least corner in the scene, and its points' heights with the margin's (`TileSet.margin`), as they are ridden and drawn. */
  x0: number; z0: number; data: Float32Array | null;
  /** And at half their step, its margin with it, its rock broken (`fineRockWasm`): on a tile with steep ground, once it has been drawn as the ground ridden on. */
  fine: Float32Array | null;
}
interface Kept extends Tile { has: boolean; fetching: AbortController | null; tries: number; after: number; kind: TileKind | null; made: TileMade | null }

export interface Tiles {
  /** A frame of it, the eye at a point: `share` of its reach, less on a device that is spared. */
  update(x: number, z: number, now: number, share: number): void;
  /** The ground's height at a point, as its tile has it; `NaN` where none has come. */
  height(x: number, z: number): number;
  /** Whether a tile lies at a point, made as the ground that is ridden. */
  ready(x: number, z: number): boolean;
  /** Whether there is a tile there at all, come or not. */
  has(x: number, z: number): boolean;
  stats(): { fetched: number; near: number; far: number; fetching: number; waiting: number; failed: number; bytes: number; longest: number };
  dispose(): void;
}

export function streamTiles(set: TileSet, o: {
  /** Where the tiles' files are (their folder's own), and the least corner of them all in the scene. */
  base: string; x0: number; z0: number;
  /** A tile's heights as they came, made what is ridden and drawn (its rock raised). */
  lay(tile: Tile): Float32Array;
  /** What its files' names begin with; and how near it is drawn each way, in metres, where not as `REACH` has it. */
  name?: string; reach?: { near: number; far: number; more: number };
  /** The steps of making a tile one way: each does a little; the last gives what it is drawn with. */
  make(tile: Tile, kind: TileKind): Generator<void, TileMade>;
  /** Told as a tile is drawn finer than the country, or no longer: the country's own there hidden, or shown. */
  covered(tile: Tile, on: boolean): void;
}): Tiles {
  const { across, squares, margin, cell } = set, down = set.down ?? across, west = set.west ?? 0, north = set.north ?? 0, REACHES = o.reach ?? REACH, size = squares * cell, n = squares + 1 + 2 * margin, bits = atob(set.has);
  const tiles: Kept[] = Array.from({ length: across * down }, (_, k) => ({
    row: Math.floor(k / across), column: k % across, x0: o.x0 + ((k % across) - west) * size, z0: o.z0 + (Math.floor(k / across) - north) * size,
    data: null, fine: null, has: ((bits.charCodeAt(k >> 3) >> (k & 7)) & 1) === 1, fetching: null, tries: 0, after: 0, kind: null, made: null,
  }));
  let making: { t: Kept; kind: TileKind; steps: Generator<void, TileMade> } | null = null, gone = false, bytes = 0, longest = 0;
  let last: { x: number; z: number; now: number } | null = null, vx = 0, vz = 0;
  const from = (t: Kept, x: number, z: number) => Math.hypot(Math.max(t.x0 - x, 0, x - t.x0 - size), Math.max(t.z0 - z, 0, z - t.z0 - size));
  const at = (x: number, z: number): Kept | null => {
    const c = Math.floor((x - o.x0) / size) + west, r = Math.floor((z - o.z0) / size) + north;
    return c < 0 || r < 0 || c >= across || r >= down ? null : tiles[r * across + c];
  };

  const get = async (t: Kept, now: number) => {
    const stop = (t.fetching = new AbortController());
    try {
      const r = await fetch(`${o.base}${set.folder}/${o.name ?? ''}${t.row}-${t.column}.bin?v=${set.v}`, { signal: stop.signal });
      if (!r.ok || !r.body) throw new Error(`${r.status}`);
      const packed = await r.blob(), whole = await new Response(packed.stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
      if (gone || t.fetching !== stop) return;
      t.data = unpackTile(new Uint8Array(whole), n);
      t.data = o.lay(t);
      t.tries = 0; bytes += packed.size;
    } catch {
      // (Not come: asked for again, each time after twice as long; one let go of as it was fetched, whenever it is next wanted.)
      if (t.fetching === stop && !stop.signal.aborted) t.after = now + 1000 * Math.min(AGAIN[1], AGAIN[0] * 2 ** t.tries++);
    } finally { if (t.fetching === stop) t.fetching = null; }
  };
  const letGo = (t: Kept) => {
    t.fetching?.abort(); t.fetching = null;
    if (making?.t === t) giveUp();
    if (t.made) { o.covered(t, false); t.made.dispose(); }
    t.made = null; t.kind = null; t.data = null; t.fine = null;
  };
  /** The one being made given up: what it had made so far let go of by its own steps (`finally`). */
  const giveUp = () => { making?.steps.return(undefined as never); making = null; };

  return {
    update(x, z, now, share) {
      // (Wanted from a little ahead of where the eye is, the way it goes; not after a leap, as onto another piste's top.)
      if (last && now > last.now) {
        const dt = (now - last.now) / 1000, k = Math.min(1, dt), dx = (x - last.x) / dt, dz = (z - last.z) / dt;
        if (Math.hypot(dx, dz) > 120) vx = vz = 0; else { vx += (dx - vx) * k; vz += (dz - vz) * k; }
      }
      last = { x, z, now };
      const px = x + vx * AHEAD, pz = z + vz * AHEAD, near = REACHES.near * share, far = REACHES.far * share;
      let fetching = 0;
      const wanted: { t: Kept; d: number }[] = [];
      for (const t of tiles) {
        if (!t.has) continue;
        const d = Math.min(from(t, x, z), from(t, px, pz));
        if (d > far + REACHES.more) { if (t.data || t.fetching) letGo(t); continue; }
        if (t.fetching) fetching++;
        if (d < far || t.data) wanted.push({ t, d });
      }
      wanted.sort((a, b) => a.d - b.d);
      for (const { t } of wanted) {
        if (fetching >= FETCHES) break;
        if (t.data || t.fetching || now < t.after) continue;
        fetching++; void get(t, now);
      }
      // (Each the way its distance asks, and once made one way kept so until well past where it would be the other.)
      const kindOf = ({ t, d }: { t: Kept; d: number }): TileKind => (d < near + (t.kind === 'near' ? REACHES.more : 0) ? 'near' : 'far');
      const until = performance.now() + BUDGET;
      do {
        if (!making) {
          const next = wanted.find((w) => w.t.data && w.t.kind !== kindOf(w));
          if (!next) break;
          const kind = kindOf(next);
          making = { t: next.t, kind, steps: o.make(next.t, kind) };
        }
        const t0 = performance.now(), step = making.steps.next(), { t, kind } = making;
        longest = Math.max(longest, performance.now() - t0);
        if (step.done) {
          making = null;
          t.made?.dispose();
          t.made = step.value; t.kind = kind;
          t.made.show(true); o.covered(t, true);
        }
      } while (performance.now() < until);
    },
    height(x, z) {
      const t = at(x, z);
      if (!t?.data) return NaN;
      const by = t.fine ? 2 : 1, d = t.fine ?? t.data, w = (n - 1) * by + 1, fx = ((x - t.x0) / cell + margin) * by, fz = ((z - t.z0) / cell + margin) * by, i = Math.floor(fx), j = Math.floor(fz), u = fx - i, v = fz - j, k = j * w + i;
      return (d[k] * (1 - u) + d[k + 1] * u) * (1 - v) + (d[k + w] * (1 - u) + d[k + w + 1] * u) * v;
    },
    ready: (x, z) => at(x, z)?.kind === 'near',
    has: (x, z) => !!at(x, z)?.has,
    stats: () => ({
      fetched: tiles.filter((t) => t.data).length, near: tiles.filter((t) => t.kind === 'near').length, far: tiles.filter((t) => t.kind === 'far').length,
      fetching: tiles.filter((t) => t.fetching).length, waiting: tiles.filter((t) => t.data && !t.kind).length, failed: tiles.filter((t) => t.tries > 0).length, bytes, longest: Math.round(longest),
    }),
    dispose() { gone = true; for (const t of tiles) letGo(t); giveUp(); },
  };
}
