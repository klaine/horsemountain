/**
 * The woods past the fine tiles (asked: "The forests could be streamed also to the whole game area as per what is visible or so an in
 * suitable lod"). The tiles bring their own trees with them (`slopeTiles.ts`), every one of them; past where those reach, and on land that
 * has none, there had been bare snow, though the land says what is wood all the way out. Here the country is planted in squares as large as a
 * tile, about the eye as it goes: out to `REACH`, a share of a wood's trees, each the larger for it; and on land with no tile, all of
 * them where the eye is as near as it would have been to a tile's. Further off still the woods are painted on the land (`farWoods` in
 * `siteMaterial.ts`, or `woodsPaint` in `slopeLand.ts`), which costs no triangle.
 *
 * This keeps which squares are wanted and has them planted a step at a time, a little of each frame; what stands on one is the woods' own
 * (`Woods.plant`).
 */
import type { Woods } from './slopeTrees';

type Planted = { show(on: boolean): void; dispose(): void };
interface Square { i: number; j: number; share: number; woods: Planted | null; shown: boolean }

/** How far they stand, metres, and how much further before a square is let go of; what share of a wood's trees; and how much of a frame planting them may take, milliseconds. */
const REACH = 5600, MORE = 500, FEW = 0.3, BUDGET = 1.5;

export interface FarWoods {
  update(x: number, z: number, share: number): void;
  /** Told as a tile is drawn over a square, its own trees on it, or no longer. */
  covered(x: number, z: number, on: boolean): void;
  stats(): { squares: number; shown: number; waiting: number };
  dispose(): void;
}

export function farWoods(o: {
  /** A square's size, metres, and the least corner of one of them. */
  size: number; x0: number; z0: number;
  /** The whole of where they may stand: least x and z, greatest x and z. */
  box: [number, number, number, number];
  /** To where the tiles' own trees stand; and how far these do, if not as far as `REACH`. */
  from: number; reach?: number;
  /** Whether a square has a tile of its own; whether its ground is drawn as it will be seen from there; and whether there is any wood in it. */
  tiled(x: number, z: number): boolean; ready(x: number, z: number): boolean; wooded(x0: number, z0: number, size: number): boolean;
  plant: Woods['plant'];
}): FarWoods {
  const { size } = o, reach = o.reach ?? REACH, squares = new Map<number, Square>(), under = new Set<number>(), bare = new Set<number>();
  const key = (i: number, j: number) => (i + 32768) * 65536 + j + 32768, X = (i: number) => o.x0 + i * size, Z = (j: number) => o.z0 + j * size;
  let making: { q: Square; steps: Generator<void, Planted> } | null = null, waiting = 0;
  const letGo = (k: number, q: Square) => {
    q.woods?.dispose(); squares.delete(k);
  };
  const settle = (k: number, q: Square) => { const on = !under.has(k); if (q.woods && q.shown !== on) { q.shown = on; q.woods.show(on); } };
  return {
    update(x, z, share) {
      const far = reach * share, from = o.from * share, away = (i: number, j: number) => Math.hypot(Math.max(X(i) - x, 0, x - X(i) - size), Math.max(Z(j) - z, 0, z - Z(j) - size));
      const shareOf = (i: number, j: number, had: number | undefined) => (!o.tiled(X(i) + size / 2, Z(j) + size / 2) && away(i, j) < from + (had === 1 ? MORE : 0) ? 1 : FEW);
      for (const [k, q] of squares) {
        const d = away(q.i, q.j);
        if (d > far + MORE || (under.has(k) && d < from - 2 * MORE) || !o.ready(X(q.i) + size / 2, Z(q.j) + size / 2)) letGo(k, q);
      }
      // (One being planted that is no longer wanted, the eye gone far from it or its tile come, given up.)
      if (making) {
        const { i, j } = making.q, d = away(i, j);
        if (d > far + MORE || under.has(key(i, j)) || !o.ready(X(i) + size / 2, Z(j) + size / 2)) { making.steps.return(undefined as never); making = null; }
      }
      const until = performance.now() + BUDGET;
      let looked = false;
      do {
        if (!making) {
          if (looked && !waiting) break;
          // The nearest wanting to be planted, or to be planted anew, thicker or thinner.
          let best: { i: number; j: number; share: number; d: number } | null = null;
          waiting = 0; looked = true;
          const n = Math.ceil(far / size), ci = Math.floor((x - o.x0) / size), cj = Math.floor((z - o.z0) / size);
          for (let j = cj - n; j <= cj + n; j++) for (let i = ci - n; i <= ci + n; i++) {
            const d = away(i, j), k = key(i, j);
            if (d > far || bare.has(k) || under.has(k)) continue;
            const mx = X(i) + size / 2, mz = Z(j) + size / 2;
            if (mx < o.box[0] || mz < o.box[1] || mx > o.box[2] || mz > o.box[3]) continue;
            // (A tile's square nearer than its tile is drawn from has its tile coming.)
            if (d < from - MORE && o.tiled(mx, mz)) continue;
            const had = squares.get(k), wants = shareOf(i, j, had?.share);
            if (had?.share === wants || !o.ready(mx, mz)) continue;
            if (!o.wooded(X(i), Z(j), size)) { bare.add(k); continue; }
            waiting++;
            if (!best || d < best.d) best = { i, j, share: wants, d };
          }
          if (!best) break;
          making = { q: { i: best.i, j: best.j, share: best.share, woods: null, shown: false }, steps: o.plant(X(best.i), Z(best.j), size, best.share) };
        }
        const step = making.steps.next();
        if (step.done) {
          const { q } = making, k = key(q.i, q.j), had = squares.get(k);
          making = null;
          had?.woods?.dispose();
          q.woods = step.value; squares.set(k, q); settle(k, q);
        }
      } while (performance.now() < until);
    },
    covered(x, z, on) {
      const k = key(Math.floor((x - o.x0) / size + 0.5), Math.floor((z - o.z0) / size + 0.5)), q = squares.get(k);
      if (on) under.add(k); else under.delete(k);
      if (q) settle(k, q);
    },
    stats: () => ({ squares: squares.size, shown: [...squares.values()].filter((q) => q.shown).length, waiting }),
    dispose() { if (making) { making.steps.return(undefined as never); making = null; } for (const [k, q] of squares) letGo(k, q); },
  };
}
