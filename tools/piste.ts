/**
 * Pistes planned, as a resort lays them: from a top to a foot at a grade asked for, winding and traversing across a hillside where
 * the fall line would be too steep for it, rather than let go down the fall line as the search's runs are (`findSkiRun`). (Asked:
 * "think of how actual real ski slopes look, they are not often just straight lines down the fall line", and then for a hub village
 * with larger pistes coming down to it.) A run let go down the fall line ends where the mountain's first valley floor does, a
 * kilometre and a half down at most in these worlds; one planned holds a blue's or a red's fall for three to five.
 *
 * The way is the least costly over the world's lattice (the land as the search reads it: brought lower above `RUN.squash.above`,
 * and smoothed): a step costs its length, more the further its fall is from the grade's, and more across a hillside steep enough
 * that the piste must be benched into it (`terrace`, in `skiRun.ts`, cuts the bench). Never up, never steeper than the grade may be
 * anywhere, never over water, never across a hillside too steep to bench.
 *
 * And among the pistes laid before it, as a resort's are: it comes onto one of them and is that piste from there to the foot, or it
 * keeps well clear of it; never beside it a few metres off, where each would be benched into the other. (Two planned from one top, a
 * red and a black, had gone down eight hundred metres ten to twenty metres apart, the snow between them cut to one's bench and then
 * the other's.)
 */

/**
 * A grade: the fall a piste of it keeps to, degrees, least and most; the steepest it may be anywhere; the steepest hillside a bench is
 * cut across; what a metre of it costs for each part in one it falls short of `lo` (`flat`: 8, where none is given); and the least
 * its line is graded to fall anywhere, once laid (`graded`, in `skiRun.ts`).
 *
 * A blue pays five times what the others do for flat ground, and is graded to fall 4.7 degrees at the least. (Asked, of the blue as
 * it had been, 4.8 km round a cirque and down a valley: "Regrade it", so that it keeps its speed on its flats. A skier here is held
 * by the snow on anything under three and a half degrees, and glides at walking pace until near five. A red or a black is in no
 * danger of that; a blue's own fall is so near it that the plan had spent the blue's height in its first two kilometres and then run
 * two more along a valley floor falling three degrees, where no grading short of a thirty-metre causeway gives it speed. Priced so,
 * the plan keeps a blue to ground that falls all the way, and its top was moved to a ridge that has such ground: `PISTES`.)
 */
export interface Grade { name: string; lo: number; hi: number; most: number; bench: number; flat?: number; least: number }
export const GRADES = {
  blue: { name: 'blue', lo: 5.5, hi: 10, most: 22, bench: 38, flat: 40, least: 4.7 },
  red: { name: 'red', lo: 7, hi: 15, most: 30, bench: 38, least: 2.5 },
  black: { name: 'black', lo: 13, hi: 24, most: 36, bench: 40, least: 2.5 },
} satisfies Record<string, Grade>;
export type GradeName = keyof typeof GRADES;

/**
 * A piste laid before: its line and the land's heights along it, a point every `step` metres; and whether the one being planned may
 * come onto it and go on down it (one to the same foot), or only cross it.
 */
export interface Laid { points: [number, number][]; heights: number[]; step: number; join: boolean }
/**
 * How pistes keep to one another, metres: on one, within `on` of its line; beside it, within `beside`, which costs `toll` times a
 * step's length; no nearer than free of all that until `leave` from its own top, where it may begin on another's; and none come onto
 * before `apart` down its own way, so that two from one top are two pistes.
 */
const KEEP = { on: 12, beside: 64, toll: 4, leave: 100, apart: 600 };

/** The land a piste is planned over: a lattice of heights, and where it is water. */
export interface PisteLand { x0: number; z0: number; cell: number; nx: number; nz: number; h: Float32Array; wet: (k: number) => boolean }

const rad = (d: number) => (d * Math.PI) / 180;
const gcd = (a: number, b: number): number => (b ? gcd(b, a % b) : a);
// (Thirty-two ways on from a point, up to three points off, so that a traverse can hold a grade across a hillside: with eight, it
// could only go along the hill or half down it.)
const MOVES: [number, number][] = [];
for (let dj = -3; dj <= 3; dj++) for (let di = -3; di <= 3; di++) if ((di || dj) && gcd(Math.abs(di), Math.abs(dj)) === 1) MOVES.push([di, dj]);

/**
 * The piste from `top` to the nearest it can come to `foot` (within `within` metres of it; none, if it cannot come so near): the
 * points of its way, on the lattice, top first; how far it goes; and what it cost for each metre of it (1, holding its grade all
 * the way on open ground: a piste costing much over a third more does not hold its grade, and is another grade's). Where it comes
 * onto one of `laid` instead, its way ends there: which (`onto.who`, its place among them) and where along it (`onto.at`, the point).
 */
export function planPiste(land: PisteLand, top: [number, number], foot: [number, number], g: Grade, within = 120, laid: Laid[] = []): { way: [number, number][]; length: number; cost: number; onto?: { who: number; at: number } } | null {
  const { x0, z0, cell, nx, nz, h, wet } = land, n = nx * nz;
  const cellOf = (x: number, z: number) => Math.min(nz - 1, Math.max(0, Math.round((z - z0) / cell))) * nx + Math.min(nx - 1, Math.max(0, Math.round((x - x0) / cell)));
  const at = (k: number): [number, number] => [x0 + (k % nx) * cell, z0 + Math.floor(k / nx) * cell];
  // (The land's own slope at a point, east and south, over two points of the lattice.)
  const gx = (k: number) => (h[k + 1] - h[k - 1]) / (2 * cell), gz = (k: number) => (h[k + nx] - h[k - nx]) / (2 * cell);
  const best = new Float64Array(n).fill(Infinity), far = new Float32Array(n), came = new Int32Array(n).fill(-1), done = new Uint8Array(n);
  const heap: number[] = [], key: number[] = [];
  const push = (k: number, v: number) => { heap.push(k); key.push(v); for (let i = heap.length - 1; i > 0;) { const p = (i - 1) >> 1; if (key[p] <= key[i]) break; [heap[p], heap[i]] = [heap[i], heap[p]]; [key[p], key[i]] = [key[i], key[p]]; i = p; } };
  const pop = (): number => {
    const t = heap[0], lk = heap.pop()!, lv = key.pop()!;
    if (heap.length) { heap[0] = lk; key[0] = lv; for (let i = 0; ;) { const l = 2 * i + 1, r = l + 1; let m = i; if (l < heap.length && key[l] < key[m]) m = l; if (r < heap.length && key[r] < key[m]) m = r; if (m === i) break; [heap[m], heap[i]] = [heap[i], heap[m]]; [key[m], key[i]] = [key[i], key[m]]; i = m; } }
    return t;
  };
  const lo = Math.tan(rad(g.lo)), hi = Math.tan(rad(g.hi)), most = Math.tan(rad(g.most)), bench = Math.tan(rad(g.bench)), level = Math.tan(rad(12));
  const flat = g.flat ?? 8;
  const start = cellOf(top[0], top[1]), goal = cellOf(foot[0], foot[1]), [fx, fz] = at(goal);
  // Where the pistes laid before lie: at each point of the lattice, how near the nearest of them is (0, clear of them all; 1, beside
  // one; 2, on one), which, and where along it; and what going on down it from there to the foot would cost this grade.
  const zone = new Uint8Array(n), who = new Int16Array(n).fill(-1), where = new Int32Array(n), near = new Float32Array(n).fill(Infinity), rest: Float64Array[] = [];
  laid.forEach((l, li) => {
    const m = l.points.length, down = new Float64Array(m);
    for (let k = m - 2; k >= 0; k--) { const f = (l.heights[k] - l.heights[k + 1]) / l.step; down[k] = down[k + 1] + l.step * (1 + flat * Math.max(0, lo - f) + 6 * Math.max(0, f - hi)); }
    rest.push(down);
    const r = Math.ceil(KEEP.beside / cell);
    l.points.forEach(([px, pz], k) => {
      const ci = Math.round((px - x0) / cell), cj = Math.round((pz - z0) / cell);
      for (let j = Math.max(0, cj - r); j <= Math.min(nz - 1, cj + r); j++) for (let i = Math.max(0, ci - r); i <= Math.min(nx - 1, ci + r); i++) {
        const d = Math.hypot(x0 + i * cell - px, z0 + j * cell - pz), q = j * nx + i;
        if (d > KEEP.beside || d >= near[q]) continue;
        near[q] = d; who[q] = li; where[q] = k; zone[q] = d <= KEEP.on ? 2 : 1;
      }
    });
  });
  const fromTop = (k: number) => Math.hypot(x0 + (k % nx) * cell - top[0], z0 + Math.floor(k / nx) * cell - top[1]);
  // (No further afield than it need go: a kilometre past the further of the two from the point midway between them.)
  const mid = [(top[0] + foot[0]) / 2, (top[1] + foot[1]) / 2], reach = Math.hypot(top[0] - foot[0], top[1] - foot[1]) / 2 + 1000;
  best[start] = 0; push(start, 0);
  let end = -1, endCost = Infinity, onto: { who: number; at: number } | undefined;
  while (heap.length) {
    const k = pop();
    if (done[k]) continue;
    // (Popped in the order of their cost: none after this one ends for less than what has been found.)
    if (best[k] >= endCost) break;
    done[k] = 1;
    const i = k % nx, j = (k - i) / nx;
    // (The first within reach of the foot is the least costly of those that come to it themselves.)
    if (Math.hypot(x0 + i * cell - fx, z0 + j * cell - fz) <= within) { end = k; endCost = best[k]; onto = undefined; break; }
    // (On a piste to the same foot, far enough down its own way: it may end here, and be that piste the rest of the way. Never gone
    // on from: it is on that piste or off it.)
    if (zone[k] === 2 && laid[who[k]].join && far[k] >= KEEP.apart) {
      const all = best[k] + rest[who[k]][where[k]];
      if (all < endCost) { end = k; endCost = all; onto = { who: who[k], at: where[k] }; }
      continue;
    }
    for (const [di, dj] of MOVES) {
      const ii = i + di, jj = j + dj;
      if (ii < 3 || jj < 3 || ii >= nx - 3 || jj >= nz - 3) continue;
      if (Math.hypot(x0 + ii * cell - mid[0], z0 + jj * cell - mid[1]) > reach) continue;
      const q = jj * nx + ii;
      if (done[q] || wet(q)) continue;
      const m = Math.round(j + dj / 2) * nx + Math.round(i + di / 2);
      if (wet(m) || Math.hypot(gx(m), gz(m)) > bench) continue;
      const len = cell * Math.hypot(di, dj), s = (h[k] - h[q]) / len;
      if (s < -0.005 || s > most) continue;
      if (Math.hypot(gx(q), gz(q)) > bench) continue;
      const across = Math.abs((-dj * gx(q) + di * gz(q)) / Math.hypot(di, dj));
      // (Beside a piste laid before, or on one it may not come onto, at a toll: crossed where it must be, never gone along.)
      const toll = zone[q] && fromTop(q) > KEEP.leave && !(zone[q] === 2 && laid[who[q]].join && far[k] + len >= KEEP.apart) ? KEEP.toll : 1;
      const c = best[k] + len * (toll + flat * Math.max(0, lo - s) + 6 * Math.max(0, s - hi) + 1.2 * Math.max(0, across - level));
      if (c < best[q]) { best[q] = c; far[q] = far[k] + len; came[q] = k; push(q, c); }
    }
  }
  if (end < 0) return null;
  const way: [number, number][] = [];
  for (let c = end; c >= 0; c = came[c]) way.push(at(c));
  return { way: way.reverse(), length: far[end], cost: best[end] / Math.max(1, far[end]), onto };
}
