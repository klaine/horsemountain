/**
 * The mountains about a land's pistes given their full height and their shape: `npm run sculpt -- g2`, once the land and its village
 * are written (`npm run skirun`, `npm run village`), as the last thing done to it.
 *
 * A slice's land above `RUN.squash.above` is kept at half its height, so that a piste down it is one that can be skied; but the
 * mountains that stand over the pistes were halved with it, and what was a range stood about them as low round hills. Here
 * everything that has snow at a metre on it (the pistes, the valley, the village's ground) is left as it is to the centimetre, and
 * past it, more the further off, what stands higher than the pistes about it is raised to what it was in the world; then worn: water
 * cuts gullies into it, the ridges are left sharp between them (`liftAndErode`), hard beds stand out of the steep faces as bands of
 * cliff, and what falls from them lies below at the angle it comes to rest at (`wearByFrost`).
 */
import { readFileSync, writeFileSync } from 'node:fs';
import { type Grid, gridAt, readSlice, type SkiSlice, writeSlice } from '../src/core/skiSlice';
import { fbmd, HeightField, liftAndErode, ridgedFbm, wearByFrost } from '../src/core/terrain';
import { COVER } from '../src/core/world';

/** What it is worked on at, metres; from how far past the snow at a metre the land is let go, and by where it is wholly so. */
const CELL = 8, FROM = 6, TO = 330;
/** How many times what a height stands over the pistes about it is added to it; what the shading is to take the land as steeper by. */
const RAISE = 1.15, SHADE = 1.3;

const smooth01 = (t: number) => { const c = Math.min(1, Math.max(0, t)); return c * c * (3 - 2 * c); };
const name = process.argv[2] ?? 'g2', from = process.argv[3] ?? `slopes/${name}.json`, to = process.argv[4] ?? `slopes/${name}.json`;
const slice = readSlice(readFileSync(from, 'utf8')) as SkiSlice & { branches?: { run: SkiSlice['run'] }[] };
if (slice.run.squash.shade) { console.error(`${from} has been sculpted already: write the land again first (npm run skirun, npm run village)`); process.exit(1); }
const t0 = performance.now(), { snow, near, far } = slice;

// The lattice it is done on: the country's whole box.
const nx = Math.round(((far.nx - 1) * far.cell) / CELL) + 1, nz = Math.round(((far.nz - 1) * far.cell) / CELL) + 1, n = nx * nz;
const f = new HeightField(far.x0, far.z0, CELL, nx, nz), X = (i: number) => far.x0 + i * CELL, Z = (j: number) => far.z0 + j * CELL;
for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
  const a = gridAt(near, X(i), Z(j));
  f.data[j * nx + i] = Number.isNaN(a) ? gridAt(far, X(i), Z(j)) : a;
}
const before = f.data.slice();

// How far each point is from what is to be left alone: the snow at a metre, and still or open water.
const away = new Float32Array(n).fill(1e6);
for (let j = 0; j < snow.nz; j += 4) for (let i = 0; i < snow.nx; i += 4) if (!Number.isNaN(snow.data[j * snow.nx + i])) {
  const a = Math.round((snow.x0 + i - far.x0) / CELL), b = Math.round((snow.z0 + j - far.z0) / CELL);
  if (a >= 0 && b >= 0 && a < nx && b < nz) away[b * nx + a] = 0;
}
for (let j = 0; j < far.nz; j++) for (let i = 0; i < far.nx; i++) {
  const c = slice.cover[j * far.nx + i];
  if (c !== COVER.lake && c !== COVER.sea) continue;
  for (let b = -1; b <= 1; b++) for (let a = -1; a <= 1; a++) { const ii = i * 2 + a, jj = j * 2 + b; if (ii >= 0 && jj >= 0 && ii < nx && jj < nz) away[jj * nx + ii] = 0; }
}
/** Each point's distance from the nearest that is 0, by two passes over it (near enough a circle). */
const spread = (d: Float32Array, unit: number) => {
  const D = unit * Math.SQRT2;
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const k = j * nx + i; let v = d[k];
    if (i > 0) v = Math.min(v, d[k - 1] + unit);
    if (j > 0) { v = Math.min(v, d[k - nx] + unit); if (i > 0) v = Math.min(v, d[k - nx - 1] + D); if (i < nx - 1) v = Math.min(v, d[k - nx + 1] + D); }
    d[k] = v;
  }
  for (let j = nz - 1; j >= 0; j--) for (let i = nx - 1; i >= 0; i--) {
    const k = j * nx + i; let v = d[k];
    if (i < nx - 1) v = Math.min(v, d[k + 1] + unit);
    if (j < nz - 1) { v = Math.min(v, d[k + nx] + unit); if (i < nx - 1) v = Math.min(v, d[k + nx + 1] + D); if (i > 0) v = Math.min(v, d[k + nx - 1] + D); }
    d[k] = v;
  }
};
spread(away, CELL);
const free = away.map((d) => smooth01((d - FROM) / (TO - FROM)));

// How high the pistes run about each point: every sixtieth metre of them, the nearer the more; and further off than they reach,
// the height a valley's side starts at, so that the ranges behind stand up too.
const marks: [number, number, number][] = [];
for (const r of [slice.run, ...(slice.branches ?? []).map((b) => b.run)]) for (let k = 0; k < r.points.length; k += Math.round(60 / r.step)) marks.push([r.points[k][0], r.points[k][1], r.heights[k]]);
const C = 8, cx = Math.ceil(nx / C) + 1, cz = Math.ceil(nz / C) + 1, about: Grid = { x0: far.x0, z0: far.z0, cell: CELL * C, nx: cx, nz: cz, data: new Float32Array(cx * cz) };
for (let j = 0; j < cz; j++) for (let i = 0; i < cx; i++) {
  const x = about.x0 + i * about.cell, z = about.z0 + j * about.cell;
  let sum = 0, all = 0, close = Infinity;
  for (const [a, b, h] of marks) { const d2 = (a - x) ** 2 + (b - z) ** 2, w = 1 / (d2 + 2500) ** 1.5; sum += h * w; all += w; close = Math.min(close, d2); }
  const past = smooth01((Math.sqrt(close) - 500) / 1500);
  about.data[j * cx + i] = (sum / all) * (1 - past) + 420 * past;
}
for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
  const k = j * nx + i, ref = gridAt(about, X(i), Z(j)), over = before[k] - ref;
  // (Eased in over the first sixty metres it stands above them, or a crease would run round every hill at the pistes' height.)
  const up = over <= -30 ? 0 : over >= 30 ? over : (over + 30) ** 2 / 120;
  f.data[k] += up * RAISE * free[k];
}

// Worn by water, with what is left alone as where it drains to. (A little roughness first, or it would run in straight lines.)
const raised = f.data.slice(), outlet = new Uint8Array(n), uplift = new Float32Array(n);
for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
  const k = j * nx + i;
  f.data[k] += (ridgedFbm(X(i) / 420, Z(j) / 420, 5, 911) - 0.5) * 46 * free[k] * smooth01((raised[k] - 330) / 260);
  outlet[k] = i === 0 || j === 0 || i === nx - 1 || j === nz - 1 || away[k] === 0 ? 1 : 0;
}
liftAndErode(f, uplift, outlet, { steps: 14, dt: 2500, k: 4.2e-5, m: 0.45, creep: 0.0035, channel: 500 });
// (Never more than so far from where it stood: a gully, not a gorge.)
for (let k = 0; k < n; k++) f.data[k] = raised[k] + Math.max(-95, Math.min(30, f.data[k] - raised[k])) * free[k];

// Hard beds: on a steep face the height gathers onto ledges, some forty metres apart, tilted, and not everywhere.
const worn = f.data.slice();
for (let j = 1; j < nz - 1; j++) for (let i = 1; i < nx - 1; i++) {
  const k = j * nx + i, steep = Math.hypot(worn[k + 1] - worn[k - 1], worn[k + nx] - worn[k - nx]) / (2 * CELL);
  const here = smooth01((steep - 0.62) / 0.5) * free[k] * smooth01((fbmd(X(i) / 520, Z(j) / 520, 3, 77) + 0.12) / 0.3);
  if (here <= 0) continue;
  const bed = 42, y = worn[k] + X(i) * 0.09 - Z(j) * 0.05 + fbmd(X(i) / 210, Z(j) / 210, 3, 41) * 22, at = y / bed - Math.floor(y / bed);
  f.data[k] += (smooth01((at - 0.28) / 0.44) - at) * bed * 0.62 * here;
}
// What the frost brings down from them, at rest below.
wearByFrost(f, 10, 1.55, 0.5, free.map((v) => 1 - v));

// Its crests. Water and creep leave every top and every ridge between two valleys round, and against the sky a round line gives the
// whole mountain away: a real one is an edge, notched where the beds are weak, with towers left between, and blown over to its lee,
// where it breaks off under a cornice. So: how much each point stands over the ground about it, near by and wider (`crest`), and
// where it does, drawn up to an edge, cut into, and carried downwind.
const CREST = { near: 4, wide: 13, full: 9, most: 34, notch: 26, lee: 10 }, WIND = [0.918, 0.396];
/** The mean of `a` over a square `r` cells either way, twice over (near enough round). */
const mean = (a: Float32Array, r: number) => {
  let from = a;
  for (let pass = 0; pass < 2; pass++) for (const [step, lines, along, next] of [[1, nz, nx, nx], [nx, nx, nz, 1]]) {
    const out = new Float32Array(n);
    for (let q = 0; q < lines; q++) {
      const at = (i: number) => from[q * next + Math.min(along - 1, Math.max(0, i)) * step];
      let sum = 0; for (let i = -r; i <= r; i++) sum += at(i);
      for (let i = 0; i < along; i++) { out[q * next + i * step] = sum / (2 * r + 1); sum += at(i + r + 1) - at(i - r); }
    }
    from = out;
  }
  return from;
};
/**
 * The flanks either side of a point carried on up until they meet, as a roof's do: how high they do there. Each flank is read from
 * `d` to twice `d` cells out, and the lower of the two is the side the point is on; of the four ways across it, the one that makes
 * the most of an edge, which is the way across the ridge.
 */
const roof = (a: Float32Array, i: number, j: number, d: number) => {
  let best = -Infinity;
  for (const [u, v] of [[1, 0], [0, 1], [1, 1], [1, -1]]) {
    const at = (s: number) => a[Math.min(nz - 1, Math.max(0, j + v * s)) * nx + Math.min(nx - 1, Math.max(0, i + u * s))];
    best = Math.max(best, Math.min(2 * at(d) - at(2 * d), 2 * at(-d) - at(-2 * d)));
  }
  return best;
};
const small = mean(f.data, CREST.near), large = mean(f.data, CREST.wide), crest = new Float32Array(n), shaped = f.data.slice();
for (let k = 0; k < n; k++) crest[k] = free[k] * smooth01((shaped[k] - small[k]) / CREST.full) * smooth01((shaped[k] - large[k]) / (CREST.full * 2.6));
for (let j = 1; j < nz - 1; j++) for (let i = 1; i < nx - 1; i++) {
  const k = j * nx + i, c = crest[k];
  // (And what the wind takes off the crests lies in the gullies, some metres deep, their floors the broader for it.)
  f.data[k] += Math.min(7, Math.max(0, small[k] - shaped[k]) * 0.35) * free[k];
  if (c <= 0) continue;
  // (Taken from upwind of it, by more the nearer the crest: its windward side drawn out long, its lee cut short and steep.)
  const a = Math.max(0, i - (WIND[0] * CREST.lee * c) / CELL), b = Math.max(0, j - (WIND[1] * CREST.lee * c) / CELL), ia = Math.floor(a), ib = Math.floor(b), u = a - ia, v = b - ib, q = ib * nx + ia;
  const blown = (shaped[q] * (1 - u) + shaped[q + 1] * u) * (1 - v) + (shaped[q + nx] * (1 - u) + shaped[q + nx + 1] * u) * v;
  // (Notches and towers: cut deep and narrow, and not everywhere as deep, some of a ridge running whole.)
  const cut = ridgedFbm(X(i) / 130, Z(j) / 130, 4, 1207), some = 0.35 + 0.65 * smooth01(fbmd(X(i) / 380, Z(j) / 380, 2, 53) * 1.6 + 0.5);
  const edge = Math.max(roof(shaped, i, j, 2), roof(shaped, i, j, 4)) - shaped[k];
  f.data[k] = blown + Math.min(CREST.most, Math.max(0, edge)) * c + (cut - 0.62) * CREST.notch * some * c;
}

// Back onto the land's own grids: the country's as it is, the land about the runs with the change laid on it, and finer relief than
// eight metres can hold on its steep faces: ribs down the fall of them, and the flutes snow makes between.
const change: Grid = { x0: far.x0, z0: far.z0, cell: CELL, nx, nz, data: new Float32Array(n) };
for (let k = 0; k < n; k++) change.data[k] = f.data[k] - before[k];
/** The change at a point, by a curve through the lattice's points: straight from one to the next, every steep face was laid in tiles. */
const changeAt = (x: number, z: number) => {
  const a = (x - far.x0) / CELL, b = (z - far.z0) / CELL, i = Math.floor(a), j = Math.floor(b), u = a - i, v = b - j;
  if (i < 1 || j < 1 || i > nx - 3 || j > nz - 3) return gridAt(change, x, z);
  const w = (t: number) => [((2 - t) * t - 1) * t / 2, ((3 * t - 5) * t * t + 2) / 2, ((4 - 3 * t) * t + 1) * t / 2, ((t - 1) * t * t) / 2], wu = w(u), wv = w(v);
  let sum = 0;
  for (let q = 0; q < 4; q++) for (let p = 0; p < 4; p++) sum += wu[p] * wv[q] * change.data[(j - 1 + q) * nx + i - 1 + p];
  return sum;
};
const whole: Grid = { ...change, data: f.data }, freeAt: Grid = { ...change, data: free }, crestAt: Grid = { ...change, data: crest };
for (let j = 0; j < far.nz; j++) for (let i = 0; i < far.nx; i++) far.data[j * far.nx + i] = f.data[j * 2 * nx + i * 2];
for (let j = 0; j < near.nz; j++) for (let i = 0; i < near.nx; i++) {
  const k = j * near.nx + i, x = near.x0 + i * near.cell, z = near.z0 + j * near.cell, d = changeAt(x, z), loose = gridAt(freeAt, x, z);
  if (Number.isNaN(near.data[k]) || Number.isNaN(d) || loose <= 0) continue;
  const gx = (gridAt(whole, x + 8, z) - gridAt(whole, x - 8, z)) / 16 || 0, gz = (gridAt(whole, x, z + 8) - gridAt(whole, x, z - 8)) / 16 || 0, steep = Math.hypot(gx, gz);
  const across = steep > 1e-3 ? (x * gz - z * gx) / steep : 0;
  const ribs = (ridgedFbm(x / 34 + across * 0.004, z / 34, 3, 303) - 0.5) * 7;
  // (And along a crest its teeth, blocks some twelve metres across, that eight metres cannot hold.)
  const teeth = (ridgedFbm(x / 27, z / 27, 3, 619) - 0.55) * 11 * smooth01(gridAt(crestAt, x, z) * 1.4);
  near.data[k] += d + ribs * smooth01((steep - 0.55) / 0.5) * loose + teeth;
}
slice.run.squash.shade = SHADE;
writeFileSync(to, writeSlice(slice));
let most = -Infinity, sum = 0, high = 0; for (let k = 0; k < n; k++) { most = Math.max(most, f.data[k]); if (free[k] > 0.5) { sum += Math.abs(change.data[k]); high++; } }
console.log(`${name}: worn in ${((performance.now() - t0) / 1000).toFixed(0)} s; its highest ${most.toFixed(0)} m; moved ${(sum / high).toFixed(0)} m on the mean where it was free to be; written to ${to}`);
