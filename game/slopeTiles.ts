/**
 * The country in fine tiles, fetched as the eye comes near them and let go of behind it (`SkiSlice.tiles`; asked: "what kind of adaptive
 * streaming we could implement for the high res elevation detail to enable more roaming", and "Build streaming"). The country at sixteen
 * metres is always there, whole (or, past the far land, comes first itself, in blocks: `SkiSlice.blocks`); a tile of it is drawn finer where one has come: out to `REACH.far` as the far land is drawn, and
 * within `REACH.near` as the land about the run is, with trees standing on it, to be ridden.
 *
 * This keeps which tiles are wanted, fetches them, and has them made a step at a time, a little of each frame; how one is drawn is its
 * land's (`gameMeshes` in `slopeLand.ts`), which is asked for its steps.
 */
import { type TileSet, unpackFine, unpackTile } from '../src/core/skiSlice';

/** How near a tile is drawn as the ground ridden on, and how near finer than the country at all, in metres; how much further before it is let go of. */
const REACH = { near: 1400, far: 3200, more: 250 };
/** How many are fetched at once; how long until one that did not come is asked for again, at first and at most (seconds). */
const FETCHES = 6, AGAIN = [2, 30];
/**
 * How much of a frame making them may take, milliseconds (a step begun is finished): at least, and, where the frame has the time to spare
 * (`room`), up to so much of that and no more than the most; and at least, while any of the ground to be ridden on about here is not there yet, as after a leap (`bare`). At a
 * steady three, a minute and more went by after coming down by parachute before the ground about was all there. How far ahead of the eye they are wanted, seconds.
 */
const BUDGET = { least: 3, most: 12, share: 0.7, bare: 6 }, AHEAD = 8;
/** How long a tile's finer heights are waited for before it is made without them, where there is another to make meanwhile, ms. */
const PATIENCE = 2500;

/**
 * And finer still, close about the eye, where the land has them (`TileSet.fine`; asked: "Fine terrain could be streamed for the vicinity?",
 * and "1m where we have it already, 2m elsewhere"): how near a tile is drawn as the survey has it at half its step, and at a quarter;
 * how much further before it is let go of. By the eye's height over the ground too: from high up none is wanted.
 */
const FINE = { close: 650, here: 330, more: 150 };

export type TileKind = 'far' | 'near' | 'close' | 'here';
const RANK: Record<TileKind, number> = { far: 0, near: 1, close: 2, here: 3 };
/** What a tile is drawn with, once made: shown or not, and let go of. */
export interface TileMade { show(on: boolean): void; dispose(): void }
export interface Tile {
  row: number; column: number;
  /** Its least corner in the scene, and its points' heights with the margin's (`TileSet.margin`), as they are ridden and drawn. */
  x0: number; z0: number; data: Float32Array | null;
  /** And at a half or a quarter of their step (`by`), its margin with it: as the survey has it there, once it is drawn so; or its rock broken (`fineRockWasm`), on a tile with steep ground drawn as the ground ridden on. */
  fine: Float32Array | null; by: number;
  /** What came of it: the tile itself, and what the survey has over it at half its step and at a quarter (`unpackFine`). */
  came: Uint8Array | null; half: Uint8Array | null; quarter: Uint8Array | null;
  /** How it is drawn now. */
  kind: TileKind | null;
}
interface Kept extends Tile { has: boolean; /** When its heights came. */ since: number; fetching: AbortController | null; finer: AbortController | null; tries: number; after: number; /** When it may be made again, having failed to be. */ remake: number; made: TileMade | null }

export interface Tiles {
  /** A frame of it, the eye at a point, so `high` over the ground: `share` of its reach, less on a device that is spared. */
  /** `room`: what the last frame left unused of its time, in milliseconds, this among what it used. */
  update(x: number, z: number, now: number, share: number, high?: number, room?: number): void;
  /** The ground's height at a point, as its tile has it; `NaN` where none has come. */
  height(x: number, z: number): number;
  /** Whether a tile lies at a point, made as the ground that is ridden. */
  ready(x: number, z: number): boolean;
  /** Whether a tile lies at a point, made either way. */
  drawn(x: number, z: number): boolean;
  /** Whether there is a tile there at all, come or not. */
  has(x: number, z: number): boolean;
  /** Whether any is being made, or was in the last frame: between two of them none is for a moment. */
  busy(): boolean;
  stats(): { fetched: number; near: number; close: number; here: number; far: number; fetching: number; waiting: number; failed: number; bytes: number; longest: number; /** How many have been made, and how long that took in all, ms. */ made: number; spent: number };
  dispose(): void;
}

export function streamTiles(set: TileSet, o: {
  /** Where the tiles' files are (their folder's own), and the least corner of them all in the scene. */
  base: string; x0: number; z0: number;
  /** A tile's heights as they came, made what is ridden and drawn (its rock raised). */
  lay(tile: Tile): Float32Array;
  /** What its files' names begin with; and how near it is drawn each way, in metres, where not as `REACH` has it. */
  name?: string; /** Whether it is drawn finer still, close to. */ fine?: boolean; reach?: { near: number; far: number; more: number };
  /** The steps of making a tile one way: each does a little; the last gives what it is drawn with. */
  make(tile: Tile, kind: TileKind): Generator<void, TileMade>;
  /** Told as a tile is drawn finer than the country, or no longer: the country's own there hidden, or shown. */
  covered(tile: Tile, on: boolean): void;
}): Tiles {
  const { across, squares, margin, cell } = set, down = set.down ?? across, west = set.west ?? 0, north = set.north ?? 0, REACHES = o.reach ?? REACH, size = squares * cell, n = squares + 1 + 2 * margin, bits = atob(set.has), half = o.fine && set.fine ? atob(set.fine.has) : '', metre = half ? atob(set.fine!.metre) : '';
  const tiles: Kept[] = Array.from({ length: across * down }, (_, k) => ({
    row: Math.floor(k / across), column: k % across, x0: o.x0 + ((k % across) - west) * size, z0: o.z0 + (Math.floor(k / across) - north) * size,
    data: null, fine: null, by: 1, came: null, half: null, quarter: null, finer: null, has: ((bits.charCodeAt(k >> 3) >> (k & 7)) & 1) === 1, since: 0, fetching: null, tries: 0, after: 0, remake: 0, kind: null, made: null,
  }));
  let making: { t: Kept; kind: TileKind; steps: Generator<void, TileMade> } | null = null, gone = false, bytes = 0, longest = 0, count = 0, spent = 0, lately = 0;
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
      t.came = new Uint8Array(whole);
      t.data = unpackTile(t.came, n);
      t.data = o.lay(t);
      t.since = performance.now();
      t.tries = 0; bytes += packed.size;
    } catch {
      // (Not come: asked for again, each time after twice as long; one let go of as it was fetched, whenever it is next wanted.)
      if (t.fetching === stop && !stop.signal.aborted) t.after = now + 1000 * Math.min(AGAIN[1], AGAIN[0] * 2 ** t.tries++);
    } finally { if (t.fetching === stop) t.fetching = null; }
  };
  const told = (in_: string, t: Kept) => ((in_.charCodeAt((t.row * across + t.column) >> 3) >> ((t.row * across + t.column) & 7)) & 1) === 1;
  /** What a tile has over itself at half its step, or, that come, at a quarter. Not come, it is asked for again as a tile is. */
  const getFiner = async (t: Kept, now: number) => {
    const stop = (t.finer = new AbortController()), quarter = !!t.half;
    try {
      const r = await fetch(`${o.base}${set.folder}/${quarter ? 'm' : 'f'}${t.row}-${t.column}.bin?v=${set.fine!.v}`, { signal: stop.signal });
      if (!r.ok || !r.body) throw new Error(`${r.status}`);
      const packed = await r.blob(), whole = new Uint8Array(await new Response(packed.stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer());
      if (gone || t.finer !== stop) return;
      const w = (n - 1) * (quarter ? 4 : 2) + 1;
      if (whole.length !== 2 * w * w) throw new Error('not a finer tile');
      if (quarter) t.quarter = whole; else t.half = whole;
      t.tries = 0; bytes += packed.size;
    } catch {
      if (t.finer === stop && !stop.signal.aborted) t.after = now + 1000 * Math.min(AGAIN[1], AGAIN[0] * 2 ** t.tries++);
    } finally { if (t.finer === stop) t.finer = null; }
  };
  const letGo = (t: Kept) => {
    t.fetching?.abort(); t.fetching = null; t.finer?.abort(); t.finer = null;
    if (making?.t === t) giveUp();
    if (t.made) { o.covered(t, false); t.made.dispose(); }
    t.made = null; t.kind = null; t.data = null; t.fine = null; t.by = 1; t.came = t.half = t.quarter = null;
  };
  /** The one being made given up: what it had made so far let go of by its own steps (`finally`). */
  const giveUp = () => { making?.steps.return(undefined as never); making = null; };

  return {
    update(x, z, now, share, high = 0, room = 0) {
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
        // (Most lie far from here, and are nothing yet: passed over at once.)
        if (!t.data && !t.fetching && (t.x0 > Math.max(x, px) + far || t.x0 + size < Math.min(x, px) - far || t.z0 > Math.max(z, pz) + far || t.z0 + size < Math.min(z, pz) - far)) continue;
        const d = Math.min(from(t, x, z), from(t, px, pz));
        if (d > far + REACHES.more) { if (t.data || t.fetching) letGo(t); continue; }
        if (t.fetching) fetching++;
        if (d < far || t.data) wanted.push({ t, d });
      }
      wanted.sort((a, b) => a.d - b.d);
      // (Some of the fetches left for those close by, once they have come: with all of them taken, the ground underfoot had waited for its finer
      // heights until the last tile three kilometres off was there.)
      const close = FINE.close * share, here = FINE.here * share, finerWanted = ({ t, d }: { t: Kept; d: number }) => !!half && !!t.data && told(half, t) && Math.hypot(d, high) < close && (!t.half || (!t.quarter && told(metre, t) && Math.hypot(d, high) < here));
      const some = wanted.some((w) => finerWanted(w) && !w.t.finer) ? FETCHES / 2 : FETCHES;
      for (const { t } of wanted) {
        if (fetching >= some) break;
        if (t.data || t.fetching || now < t.after) continue;
        fetching++; void get(t, now);
      }
      // (Those close by asked for finer, once they have come, the nearest first.)
      if (half) for (const { t, d } of wanted) {
        if (!told(half, t)) continue;
        const from = Math.hypot(d, high);
        if (from > close + FINE.more) { if (d > close + FINE.more && RANK[t.kind ?? 'far'] < 2) { t.finer?.abort(); t.finer = t.half = t.quarter = null; } continue; }
        if (from > close || fetching >= FETCHES || !t.data || t.finer || now < t.after || (t.half && (t.quarter || !told(metre, t) || from > here))) { if (t.finer) fetching++; continue; }
        fetching++; void getFiner(t, now);
      }
      // (Each the way its distance asks, and once made one way kept so until well past where it would be the other.)
      const kindOf = ({ t, d }: { t: Kept; d: number }): TileKind => {
        const is = RANK[t.kind ?? 'far'], from = Math.hypot(d, high);
        if (t.quarter && from < here + (is > 2 ? FINE.more : 0)) return 'here';
        if (t.half && from < close + (is > 1 ? FINE.more : 0)) return 'close';
        return d < near + (is > 0 ? REACHES.more : 0) ? 'near' : 'far';
      };
      // (One whose finer heights are on their way left until they are here, if there is another to make: each had been made two and three times over,
      // as the one came and then the other.)
      const soon = (w: { t: Kept; d: number }) => finerWanted(w) && w.t.tries === 0 && now - w.t.since < PATIENCE;
      const begun = performance.now(), bare = wanted.some((w) => w.d < near && !!w.t.data && RANK[w.t.kind ?? 'far'] < 1);
      const until = begun + Math.min(BUDGET.most, Math.max(bare ? BUDGET.bare : BUDGET.least, BUDGET.share * (room + lately)));
      do {
        if (!making) {
          const due = (w: { t: Kept; d: number }) => !!w.t.data && w.t.kind !== kindOf(w) && now >= w.t.remake, next = wanted.find((w) => due(w) && !soon(w)) ?? wanted.find(due);
          if (!next) break;
          const kind = kindOf(next);
          making = { t: next.t, kind, steps: o.make(next.t, kind) };
        }
        const t0 = performance.now(), { t, kind } = making;
        let step: IteratorResult<void, TileMade>;
        // (One that cannot be made, for want of memory say, leaves what is there standing and is tried again in a while: it had been let go
        // of for nothing, and the ground there was a hole.)
        try { step = making.steps.next(); } catch (e) { console.warn('a piece of the land could not be made', e); making = null; t.remake = now + 5000; break; }
        longest = Math.max(longest, performance.now() - t0);
        if (step.done) {
          making = null; count++;
          t.made?.dispose();
          t.made = step.value; t.kind = kind;
          t.made.show(true); o.covered(t, true);
        }
      } while (performance.now() < until);
      spent += lately = performance.now() - begun;
    },
    height(x, z) {
      const t = at(x, z);
      if (!t?.data) return NaN;
      const by = t.fine ? t.by : 1, d = t.fine ?? t.data, w = (n - 1) * by + 1, fx = ((x - t.x0) / cell + margin) * by, fz = ((z - t.z0) / cell + margin) * by, i = Math.floor(fx), j = Math.floor(fz), u = fx - i, v = fz - j, k = j * w + i;
      return (d[k] * (1 - u) + d[k + 1] * u) * (1 - v) + (d[k + w] * (1 - u) + d[k + w + 1] * u) * v;
    },
    ready: (x, z) => RANK[at(x, z)?.kind ?? 'far'] > 0,
    drawn: (x, z) => !!at(x, z)?.kind,
    has: (x, z) => !!at(x, z)?.has,
    busy: () => !!making || lately > 0.5,
    stats: () => ({
      fetched: tiles.filter((t) => t.data).length, near: tiles.filter((t) => t.kind && t.kind !== 'far').length, close: tiles.filter((t) => t.kind === 'close').length, here: tiles.filter((t) => t.kind === 'here').length, far: tiles.filter((t) => t.kind === 'far').length,
      fetching: tiles.filter((t) => t.fetching || t.finer).length, waiting: tiles.filter((t) => t.data && !t.kind).length, failed: tiles.filter((t) => t.tries > 0).length, bytes, longest: Math.round(longest), made: count, spent: Math.round(spent),
    }),
    dispose() { gone = true; for (const t of tiles) letGo(t); giveUp(); },
  };
}

/** A tile's own heights as they came, at half its step or a quarter of it, as the survey has them there. */
export function finerOf(t: Tile, n: number, by: number): Float32Array {
  const half = unpackFine(t.half!, unpackTile(t.came!, n), n, n);
  return by < 4 ? half : unpackFine(t.quarter!, half, 2 * n - 1, 2 * n - 1);
}
