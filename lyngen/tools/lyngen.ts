/**
 * The Lyngen Alps cut for the game: real land, not a generated world's (asked: "i'd like to have lyngen alps based fork for my horse
 * mountain game"). Reads Kartverket's height model of the country about Lyngseidet, in the far north of Norway (`terrain/lyngen/`,
 * fetched from hoydedata.no and kept out of the repository), plans a piste down it as the resort's are planned (`tools/piste.ts`),
 * and writes its slice and the map of it: `lyngen/slopes/lyngen.json`, `lyngen-map.json` beside it.
 *
 * The game's snow is a metre to a point near the piste, four about it and sixteen beyond, and so the survey is taken at a metre
 * (`dtm1_r<row>c<column>.tif`, four rows of four tiles of 2048 m from the north-west) and, for the mountains round about, at sixteen
 * (`dtm16_far.tif`, twenty kilometres across), and at eighty for those beyond (`dtm80_wide.tif`, sixty-five across). The land keeps its own height: nothing is brought lower (`squash` keeps all of it).
 *
 * Places are in metres from a point in the pass west of Lyngseidet, x east and z south: 700896 E, 7726696 N in EUREF89 / UTM 33N.
 *
 * Contains data from Kartverket, licensed CC BY 4.0: say so wherever the game shows this land.
 *
 *   npx tsx lyngen/tools/lyngen.ts [--plan] [--picture <folder>]     (`--plan`: only plan the pistes, and write no slice)
 */
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readdirSync, readFileSync, unlinkSync, writeFileSync } from 'node:fs';
import { gunzipSync, gzipSync } from 'node:zlib';
import { readLayer } from './forest';
import { groundOf, housesOf } from './dressing';
import { packGround, packHouses } from '../../src/core/realGround';
import { type RoadLine, readRoads, readTrails, writeRoads } from './roads';
import { deg, readTiff, sampler, survey } from './survey';

/** The roads once read (`roads`). */
const keptRoads: { read?: RoadLine[] } = {};
import { follow, png, terrace } from '../../tools/bench';
import { GRADES, type GradeName, planPiste } from '../../tools/piste';
import { smoothed, RUN, SLICE, sliceFrom, type SkiRun, type SliceLand } from '../../src/core/skiRun';
import { type Grid, gridAt, halved, packFine, packTile, unpackFine, type SkiSlice, type TileSet, unpackTile, writeSlice } from '../../src/core/skiSlice';
import { HeightField, smoothLine } from '../../src/core/terrain';
import { type MapRun, writeRunMap } from '../../src/core/runMap';
import { COVER } from '../../src/core/world';
import { forestShare, packWoods, type RealWoods, TREES } from '../../src/core/realWoods';

const args = process.argv.slice(2), at = args.indexOf('--picture'), folder = at >= 0 ? args[at + 1] : undefined, planOnly = args.includes('--plan');

/** The run by its name in the game: the top it is to set off from (the nearest place to it a way goes down from is taken), its grade, its foot. */
const PISTES: Record<string, { top: [number, number]; grade: GradeName; foot: [number, number] }> = {
  lyngen: { top: [-1944, 97], grade: 'red', foot: [1640, -560] },
};
/** The mountains and villages the map names, as Kartverket's register of place names has them. */
const PEAKS: [string, number, number][] = [
  ['Rørnestinden', -1944, 97], ['Kavringtinden', -1234, 2959], ['Store Kjostinden', -1594, -3604], ['Urdtinden', -3889, -2920], ['Rundtinden', -625, -2428], ['Goalsevárri', -2976, 4215],
];
const TOWNS: [string, 'village' | 'town', number, number][] = [['Lyngseidet', 'village', 2137, -604], ['Karnes', 'village', 2299, 1093], ['Kjosen', 'village', -417, -1167]];
/** And, on the map of the whole peninsula, those to the north: by the same register. */
const PEAKS_NORTH: typeof PEAKS = [
  ['Store Lenangstinden', -4054, -14957], ['Trolltinden', -6467, -13607], ['Store Reindalstinden', 1264, -19073], ['Stortinden', 3478, -28132], ['Storgalten', 482, -35067], ['Peppartinden', 3468, -34557], ['Store Kjostinden', -1594, -3604], ['Rørnestinden', -1944, 97],
  ['Jiehkkevárri', -10158, 12400], ['Store Fornestinden', -9041, 1587],
];
const TOWNS_NORTH: [string, 'village' | 'town', number, number][] = [['Lyngseidet', 'village', 2137, -604], ['Koppangen', 'village', 2411, -12127], ['Svensby', 'village', -14391, -9016], ['Jægervatnet', 'village', -13375, -16657], ['Sør-Lenangen', 'village', -7552, -27031], ['Nord-Lenangen', 'village', -2254, -38851], ['Russelva', 'village', -1331, -41790], ['Furuflaten', 'village', 890, 14607]];
/** A sheet that has land on it and is not here: its tiles are left as they are at four metres. */
class Missing extends Error {}
/** The sheets at two metres read last, `twoAt`. */
const sheets2 = new Map<string, ReturnType<typeof readTiff> | null>();
/** How far the mountains round about reach from the middle of the runs, and the land at four metres from a run, metres. */
const FAR = 6400, NEAR = 500;
/**
 * The mountains beyond that (asked: "can we fill the surrounding world with some lower res elevation data?"): so many squares of so many
 * metres. In pieces as large as the blocks below, so many across and down, so many of them before the far land's least corner: as many as
 * make whole tiles of the game's (`FIT_TILE`), and past the blocks on every side.
 */
const WIDE = { cell: 80, across: 20, down: 36, west: 9, north: 22 };
/**
 * The present land again, finer, in tiles fetched as they are come near (asked: "what kind of adaptive streaming we could implement for the
 * high res elevation detail to enable more roaming", and "Build streaming"): each so many squares of so many metres, with so many points
 * more all round.
 */
const TILES = { folder: 'lyngen', cell: 4, squares: 128, margin: 6 };
/**
 * And past the far land, the rest of the peninsula to its tip (asked: "can we include in our lyngen world the whole peninsula north of
 * lynseidet, it might cut a bit short now?"): the country at sixteen metres in blocks, each five tiles across, with the tiles over it. So
 * many blocks before the far land's least corner, west and north, and past it east, and south (asked: "maybe we can extend the world
 * around 5-10km more south as well to get the highest lyngen mountains in?"): past Jiehkkevárri, the highest of them.
 */
const BLOCKS = { cell: 16, squares: 160, margin: 2, west: 4, north: 16, east: 1, south: 4 }, PER = (BLOCKS.cell * BLOCKS.squares) / (TILES.cell * TILES.squares);
/** How high woods grow here, metres: birch, which gives out lower than any wood further south. */
const WOODS = 380;

let t = performance.now();
const said = (what: string) => { console.log(`${what} (${((performance.now() - t) / 1000).toFixed(1)} s)`); t = performance.now(); };
/** Where all that it writes goes: beside the page of its own, `lyngen/index.html`. */
const OUT = 'lyngen/slopes';
const s = survey('terrain/lyngen', [700896, 7726696]);
said(`survey read: ${s.near.nx} by ${s.near.nz} points at a metre, ${s.far.nx} by ${s.far.nz} at sixteen`);

// The land at eight metres, each point the mean of the sixty-four about it: what a piste is planned over.
const CELL = 8, N = s.near.nx / CELL, field = new HeightField(s.near.x0 + CELL / 2 - 0.5, s.near.z0 + CELL / 2 - 0.5, CELL, N, N);
for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) {
  let sum = 0;
  for (let b = 0; b < CELL; b++) for (let a = 0; a < CELL; a++) sum += s.near.data[(j * CELL + b) * s.near.nx + i * CELL + a];
  field.data[j * N + i] = sum / (CELL * CELL);
}
const soft = smoothed(field, 1), h = (x: number, z: number) => soft.smoothAt(x, z);
/** The country at a point: the land at eight metres where the survey at a metre reaches, passing over its outermost hundred metres to that at sixteen. */
const reach = -s.near.x0 - 24;
const country = (x: number, z: number) => {
  const wide = sampler(s.far, x, z), into = reach - Math.max(Math.abs(x), Math.abs(z));
  if (into <= 0) return wide;
  const u = Math.min(1, into / 100);
  return wide + (field.at(x, z) - wide) * u;
};
/** The survey at four metres, of the land about the runs and of the peninsula to the north and the south. */
const fourAt = (x: number, z: number) => { const g = s.four, e = 8; return x > g.x0 + e && z > g.z0 + e && x < g.x0 + (g.nx - 1) * 4 - e && z < g.z0 + (g.nz - 1) * 4 - e ? sampler(g, x, z) : sampler(z < -1280 ? s.north : s.south, x, z); };
/** The sea lies at nought in the survey (a metre under, here and there, where it was flown at low water). */
const isSea = (v: number) => v < 0.4;
/**
 * The forest as it is mapped (`terrain/lyngen/forest/`, NIBIO's SR16 for Troms, from kart8.nibio.no): a square's tree, the height of its
 * tallest and its crowns' cover. (Where it has a tree but no height, a twentieth of it, a birch wood's of the treeline.)
 */
const forest: RealWoods = (() => {
  const [E, N] = [700896, 7726696], size = BLOCKS.cell * BLOCKS.squares, box = { west: E - FAR - BLOCKS.west * size - 400, east: E + FAR + BLOCKS.east * size + 400, north: N + FAR + BLOCKS.north * size + 400, south: N - FAR - BLOCKS.south * size - 400 };
  const [kind, tall, crown] = ['TRESLAG', 'OHOYDE', 'KRONEDEK'].map((k) => readLayer(`terrain/lyngen/forest/sr16_55_SRR${k}.tif`, box)), n = kind.nx * kind.ny;
  const trees = new Uint8Array(n), crowns = new Uint8Array(n);
  for (let k = 0; k < n; k++) {
    const of = kind.data[k];
    if (!(of >= TREES.spruce && of <= TREES.leaved)) continue;
    const high = tall.data[k] > 0 ? tall.data[k] / 10 : 5, over = crown.data[k] >= 0 ? crown.data[k] : 30;
    trees[k] = (of << 6) | Math.max(1, Math.min(63, Math.round(high * 2))); crowns[k] = Math.min(15, Math.round(over * 0.15));
  }
  return { x0: kind.east - E, z0: N - kind.north, cell: kind.cell, nx: kind.nx, nz: kind.ny, trees, crowns };
})();
const coverAt = (x: number, z: number, land = country, e = 16): number => {
  const y = land(x, z), steep = deg(Math.atan(Math.hypot(land(x + e, z) - land(x - e, z), land(x, z + e) - land(x, z - e)) / (2 * e)));
  if (isSea(y)) return COVER.sea;
  if (y < 2.5) return COVER.shore;
  if (forestShare(forest, x, z, e) >= 0.4) return COVER.forest;
  if (steep > 38) return COVER.rock;
  // (The fields lie along the shore, where it is level.)
  if (y < 45 && steep < 7) return COVER.pasture;
  return y < 750 ? COVER.moor : COVER.snow;
};

const measured = (points: [number, number][]): SkiRun => {
  const hs = points.map(([x, z]) => h(x, z)), length = (points.length - 1) * RUN.step, drop = hs[0] - hs[hs.length - 1], per = Math.round(RUN.ahead / RUN.step), c = RUN.crest;
  let crest = 0, steepest = 0;
  for (let k = 1; k < points.length; k++) {
    const [x, z] = points[k], b = Math.atan2(z - points[k - 1][1], x - points[k - 1][0]), dx = Math.cos(b), dz = Math.sin(b);
    if (h(x, z) - (h(x - dz * c, z + dx * c) + h(x + dz * c, z - dx * c)) / 2 > 5) crest += RUN.step;
  }
  for (let k = per; k < points.length; k += per) steepest = Math.max(steepest, deg(Math.atan((hs[k - per] - hs[k]) / RUN.ahead)));
  return { step: RUN.step, points, heights: hs, drop, length, score: 0, steepest, mean: deg(Math.atan(drop / length)), crest };
};

/** A piste planned from the nearest place to its top that a way goes down from, and followed. */
function pisteOf(id: string): SkiRun {
  const o = PISTES[id], g = GRADES[o.grade], land = { x0: soft.x0, z0: soft.z0, cell: CELL, nx: N, nz: N, h: soft.data, wet: (k: number) => isSea(field.data[k]) };
  const tops: [number, number][] = [];
  for (let r = 0; r <= 480; r += 24) for (let a = 0, n = Math.max(1, Math.round(r / 6)); a < n; a++) tops.push([o.top[0] + r * Math.cos((2 * Math.PI * a) / n), o.top[1] + r * Math.sin((2 * Math.PI * a) / n)]);
  // (Highest first of those near enough, so that what is given up is distance from the summit and not height.)
  tops.sort((a, b) => h(...b) - h(...a));
  let tries = 0;
  for (const top of tops) {
    tries++;
    const plan = planPiste(land, top, o.foot, g, 8);
    if (!plan) continue;
    const way = smoothLine(plan.way, 3), on = way[Math.min(way.length - 1, 4)];
    const run = measured(follow(h, way, Math.atan2(on[1] - way[0][1], on[0] - way[0][0]), id, 4 * RUN.longest));
    const [a, b] = [run.points[0], run.points[run.points.length - 1]];
    said(`${id}, ${o.grade}: from ${a.map((v) => v.toFixed(0))} at ${run.heights[0].toFixed(0)} m, ${Math.hypot(a[0] - o.top[0], a[1] - o.top[1]).toFixed(0)} m from the summit (top ${tries} tried), to ${b.map((v) => v.toFixed(0))} at ${run.heights[run.heights.length - 1].toFixed(0)} m: ${run.length} m long, falling ${run.drop.toFixed(0)} m, ${run.mean.toFixed(1)} degrees on the whole, ${run.steepest.toFixed(1)} at the most, costing ${plan.cost.toFixed(2)} a metre`);
    return run;
  }
  throw new Error(`${id}: no way down from within 480 m of ${o.top} to ${o.foot} as a ${o.grade}`);
}

/**
 * Its glaciers, its fields and its buildings (`dressing.ts`), each file read by the game beside the land, over the same squares as the
 * forest's: written with the land, or by themselves over the land as it is written (`npm run lyngen -- --dressing`, a quarter of a minute).
 */
function dressing() {
  const at: [number, number] = [700896, 7726696], size = BLOCKS.cell * BLOCKS.squares, x0 = -FAR - BLOCKS.west * size, z0 = -FAR - BLOCKS.north * size, cell = 16;
  const g = groundOf('terrain/lyngen', at, { x0, z0, cell, nx: Math.round((2 * FAR + (BLOCKS.west + BLOCKS.east) * size) / cell) + 1, nz: Math.round((2 * FAR + (BLOCKS.north + BLOCKS.south) * size) / cell) + 1 }, fourAt), ground = gzipSync(packGround(g.ground), { level: 9 });
  writeFileSync(`${OUT}/lyngen-ground.bin`, ground);
  said(`${OUT}/lyngen-ground.bin: ${g.ground.nx} by ${g.ground.nz} at ${cell} m, ${(ground.length / 1e6).toFixed(2)} MB; ${g.glaciers} glaciers, ${g.ice.toFixed(1)} km2, ${(100 * g.broken).toFixed(0)}% of it broken up; ${g.fields} fields, ${g.farmed.toFixed(1)} km2`);
  const lines = Object.keys(PISTES).map((id) => (JSON.parse(readFileSync(`${OUT}/${id}.json`, 'utf8')) as { run: { points: [number, number][] } }).run.points);
  const onPiste = (x: number, z: number, r: number) => lines.some((l) => l.some((p) => Math.abs(p[0] - x) < r + 30 && Math.hypot(p[0] - x, p[1] - z) < r + 14));
  const h = housesOf('terrain/lyngen', at, fourAt, roads(), onPiste, g.field), houses = gzipSync(packHouses(h.houses), { level: 9 });
  writeFileSync(`${OUT}/lyngen-houses.bin`, houses);
  said(`${OUT}/lyngen-houses.bin: ${h.houses.length} buildings of ${h.read} read, ${(houses.length / 1e3).toFixed(0)} kB; left out: ${Object.entries(h.left).map(([k, n]) => `${k} ${n}`).join(', ')}`);
}
if (args.includes('--dressing')) { dressing(); process.exit(0); }

const runs = Object.keys(PISTES).map((id) => ({ id, run: pisteOf(id) }));
if (folder) picture(`${folder}/lyngen-runs.png`, [0, -200], 2600, 4);

if (!planOnly) {
  const land: SliceLand = {
    world: 'lyngen', worldName: 'Lyngen', peaks: PEAKS.map(([, x, z]) => ({ x, z })), peakNames: PEAKS.map(([n]) => n), hx: -s.near.x0 - 1, hz: -s.near.z0 - 1,
    ground: (x0, z0, nx, nz) => {
      const out = new Float32Array(nx * nz);
      for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) out[j * nx + i] = s.near.data[(z0 + j - s.near.z0) * s.near.nx + x0 + i - s.near.x0];
      return out;
    },
    country, beyond: snowOn, water: (x, z, v) => (isSea(country(x, z)) ? Math.max(0, v) : v), coverAt, squash: { above: 300, keep: 1 },
  };
  const mapRuns: MapRun[] = [];
  for (const { id, run } of runs) {
    const xs = run.points.map((p) => p[0]), zs = run.points.map((p) => p[1]), mid = (v: number[]) => Math.round((Math.min(...v) + Math.max(...v)) / 2);
    const natural = sliceFrom(land, run, { x: mid(xs), z: mid(zs), far: FAR }, NEAR), slice = terrace(natural, { from: 0, most: 6, half: 14, bank: 16 }, [], graded(natural.run.heights, GRADES[PISTES[id].grade].least));
    sharpened(slice);
    slice.wide = beyond(slice.far);
    Object.assign(slice, ridden(slice.far, slice.near, slice.snow));
    const text = writeSlice(slice), hs = slice.run.heights, broad = slice.run.piste.map(([r, l]) => l - r), per = Math.round(20 / RUN.step);
    let climb = 0;
    for (let k = per; k < hs.length; k++) climb = Math.max(climb, hs[k] - hs[k - per]);
    mkdirSync(OUT, { recursive: true });
    writeFileSync(`${OUT}/${id}.json`, text);
    said(`${OUT}/${id}.json: ${(text.length / 1e6).toFixed(2)} MB, path ${Math.min(...broad).toFixed(0)} to ${Math.max(...broad).toFixed(0)} m broad, climbing at most ${climb.toFixed(1)} m over twenty; below ${slice.peak}`);
    const keep = run.points.map((_, k) => k).filter((k) => k % 3 === 0 || k === run.points.length - 1);
    mapRuns.push({ id, step: RUN.step * 3, points: keep.map((k) => run.points[k]), heights: keep.map((k) => hs[k]), length: run.length, top: hs[0], foot: hs[hs.length - 1], mean: run.mean, steepest: run.steepest, crest: run.crest, broad: [Math.min(...broad), Math.max(...broad)] });
  }
  writeFileSync(`${OUT}/lyngen-roads.json`, writeRoads(roads()));
  said(`${OUT}/lyngen-roads.json: ${roads().length} roads, ${(['E', 'F', 'K', 'P', 'S', 'G', 'T'] as const).map((k) => `${k} ${(roads().filter((r) => r.kind === k).reduce((n, r) => n + lengthOf(r), 0) / 1000).toFixed(1)}`).join(', ')} km; tunnels ${roads().filter((r) => r.tunnel).map((r) => `${lengthOf(r).toFixed(0)}${r.closed ? ' (shut)' : ''}`).join(', ')} m; asphalt ${(roads().filter((r) => r.paved).reduce((n, r) => n + lengthOf(r), 0) / 1000).toFixed(1)} km`);
  const wood = gzipSync(packWoods(forest), { level: 9 });
  writeFileSync(`${OUT}/lyngen-woods.bin`, wood);
  said(`${OUT}/lyngen-woods.bin: ${forest.nx} by ${forest.nz} at ${forest.cell} m, ${(wood.length / 1e6).toFixed(2)} MB, forest on ${(100 * forest.trees.reduce((n, t) => n + (t ? 1 : 0), 0) / forest.trees.length).toFixed(0)}%`);
  dressing();
  writeMap(mapRuns);
  writeWholeMap(mapRuns);
  // (`--sheet <file>`: that map once more from finer heights, to be drawn large, `drawInkWorld`; not the game's.)
  if (args.includes('--sheet')) writeWholeMap(mapRuns, args[args.indexOf('--sheet') + 1], 20);
}

/**
 * The snow's height at a point of the survey's own metres, as the land about a run has it (`sliceFrom`): the ground smoothed over a few
 * metres, twice, and a little deeper; past the survey at a metre, from that at four. The sea at nought.
 */
function snowOn(x: number, z: number): number {
  if (isSea(fourAt(x, z))) return 0;
  const into = Math.min(x - s.near.x0, z - s.near.z0, s.near.x0 + s.near.nx - 1 - x, s.near.z0 + s.near.nz - 1 - z) - 8, wide = fourAt(x, z);
  if (into <= 0) return wide + SLICE.depth;
  const r = 2 * SLICE.blur, w = (d: number) => r + 1 - Math.abs(d), i = Math.round(x - s.near.x0), j = Math.round(z - s.near.z0);
  let sum = 0;
  for (let b = -r; b <= r; b++) for (let a = -r; a <= r; a++) sum += w(a) * w(b) * s.near.data[(j + b) * s.near.nx + i + a];
  return wide + (sum / (r + 1) ** 4 - wide + sharper(x, z, sum / (r + 1) ** 4)) * Math.min(1, into / 100) + SLICE.depth;
}

/**
 * What the ground as it was measured has over the ground smoothed, `soft`, where it is a face or a crest (asked: "bring back some more
 * lifelikeness then to the 4m area with the smoothed peaks"): smoothing is for snow, which lies on neither, and it took a metre and a
 * half off half the crests, and thirteen off one. A crest at its highest within two metres, or a lattice of four metres steps over it.
 */
function sharper(x: number, z: number, soft: number): number {
  const g = s.near, i = Math.round(x - g.x0), j = Math.round(z - g.z0);
  if (i < 12 || j < 12 || i >= g.nx - 12 || j >= g.nz - 12) return 0;
  const H = (a: number, b: number) => g.data[(j + b) * g.nx + i + a], ease = (t: number) => { const u = Math.max(0, Math.min(1, t)); return u * u * (3 - 2 * u); }, y = H(0, 0);
  const face = ease((Math.hypot(H(4, 0) - H(-4, 0), H(0, 4) - H(0, -4)) / 8 - 0.75) / 0.35);
  const proud = Math.max(...[[10, 0], [0, 10], [7, 7], [7, -7]].map(([a, b]) => y - Math.max(H(a, b), H(-a, -b)))), crest = ease((proud - 1.5) / 2.5);
  if (!face && !crest) return 0;
  let top = y;
  if (crest) for (let b = -2; b <= 2; b++) for (let a = -2; a <= 2; a++) top = Math.max(top, H(a, b));
  return Math.max(face, crest) * (y + (top - y) * crest - soft);
}

/** The land about a run given its sharp ground too, but by the run's own snow (within twelve metres of it none, forty off all) and by its own edge. */
function sharpened(slice: SkiSlice): void {
  const g = slice.near, sn = slice.snow, r = 2 * SLICE.blur, w = (d: number) => r + 1 - Math.abs(d), n = s.near, far = 10;
  const snowed = (i: number, j: number) => { const v = gridAt(sn, g.x0 + i * g.cell, g.z0 + j * g.cell); return v === v; };
  for (let j = far; j < g.nz - far; j++) for (let i = far; i < g.nx - far; i++) {
    const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell, k = j * g.nx + i;
    if (Number.isNaN(g.data[k])) continue;
    let sum = 0;
    const a0 = Math.round(x - n.x0), b0 = Math.round(z - n.z0);
    if (a0 < 12 || b0 < 12 || a0 >= n.nx - 12 || b0 >= n.nz - 12) continue;
    for (let b = -r; b <= r; b++) for (let a = -r; a <= r; a++) sum += w(a) * w(b) * n.data[(b0 + b) * n.nx + a0 + a];
    const add = sharper(x, z, sum / (r + 1) ** 4);
    if (!add) continue;
    let away = far + 1;
    for (let b = -far; b <= far; b++) for (let a = -far; a <= far; a++) { const d = Math.hypot(a, b); if (d < away && (snowed(i + a, j + b) || Number.isNaN(g.data[(j + b) * g.nx + i + a]))) away = d; }
    g.data[k] += add * Math.max(0, Math.min(1, (away * g.cell - 12) / 28));
  }
}

/** The blocks past the far land, by row and column of all of them: whether there is one. */
function blockAt(r: number, c: number): boolean {
  const n = (2 * FAR) / (BLOCKS.cell * BLOCKS.squares), over = r >= BLOCKS.north && r < BLOCKS.north + n && c >= BLOCKS.west && c < BLOCKS.west + n;
  return !over && r >= 0 && c >= 0 && c < BLOCKS.west + n + BLOCKS.east && r < BLOCKS.north + n + BLOCKS.south;
}

/** Tiles or blocks written beside the slice, those there before let go of, and which there are: `height`, of a point; `there`, whether one may be. */
function tilesOf(o: { name: string; cell: number; squares: number; margin: number; across: number; down: number; west: number; north: number }, x0: number, z0: number, there: (r: number, c: number) => boolean, height: (x: number, z: number) => number): TileSet {
  const { cell, squares, margin, across, down } = o, size = squares * cell, n = squares + 1 + 2 * margin, to = `${OUT}/${TILES.folder}`, mine = new RegExp(`^${o.name}\\d+-\\d+\\.bin$`);
  mkdirSync(to, { recursive: true });
  for (const f of readdirSync(to)) if (mine.test(f)) unlinkSync(`${to}/${f}`);
  const has = new Uint8Array(Math.ceil((across * down) / 8)), all = createHash('sha256');
  let bytes = 0, count = 0, most = 0;
  for (let r = 0; r < down; r++) for (let c = 0; c < across; c++) {
    if (!there(r, c)) continue;
    const data = new Float32Array(n * n);
    let land = false;
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) if ((data[j * n + i] = height(x0 + (c - o.west) * size + (i - margin) * cell, z0 + (r - o.north) * size + (j - margin) * cell)) > 0) land = true;
    if (!land) continue;
    const packed = packTile(data, n), back = unpackTile(packed, n), file = gzipSync(packed, { level: 9 }), k = r * across + c;
    for (let q = 0; q < data.length; q++) most = Math.max(most, Math.abs(back[q] - data[q]));
    writeFileSync(`${to}/${o.name}${r}-${c}.bin`, file);
    has[k >> 3] |= 1 << (k & 7); all.update(packed); bytes += file.length; count++;
  }
  said(`${to}/${o.name}*: ${count} of ${across * down}, ${(bytes / 1e6).toFixed(1)} MB, ${(bytes / count / 1e3).toFixed(1)} kB each, at most ${most.toFixed(3)} m from what they were`);
  if (most > 0.03) throw new Error('the tiles do not say what the land is');
  return { folder: TILES.folder, cell, squares, margin, across, down, west: o.west, north: o.north, has: Buffer.from(has).toString('base64'), v: all.digest('hex').slice(0, 10) };
}

/**
 * The survey at two metres (asked: "Fine terrain could be streamed for the vicinity?", and "2m everywhere"), in sheets of eight tiles by
 * eight and sixteen metres more on every side, a point of each on every point of the tiles: `terrain/lyngen/two/dtm2_r<row>c<column>.tif`,
 * from the tiles' own north-west corner. Read as they are come to; the last few kept.
 */
function twoAt(x: number, z: number, corner: { x0: number; z0: number }): number {
  const size = 8 * TILES.squares * TILES.cell, R = Math.max(0, Math.floor((z - corner.z0) / size)), C = Math.max(0, Math.floor((x - corner.x0) / size)), key = `r${R}c${C}`;
  let t = sheets2.get(key);
  if (t === undefined) {
    if (sheets2.size > 9) sheets2.delete(sheets2.keys().next().value!);
    // (None where there is no tile: the sea.)
    const file = `terrain/lyngen/two/dtm2_${key}.tif`;
    sheets2.set(key, (t = existsSync(file) ? readTiff(file) : null));
    if (t && (t.cell !== 2 || t.east - 700896 !== corner.x0 + C * size - 16 || 7726696 - t.north !== corner.z0 + R * size - 16)) throw new Error(`dtm2_${key}: not where it should lie`);
  }
  if (!t) { if (isSea(fourAt(x, z))) return 0; throw new Missing(); }
  const i = Math.max(0, Math.min(t.nx - 1, Math.round((x - (t.east - 700896)) / 2))), j = Math.max(0, Math.min(t.ny - 1, Math.round((z - (7726696 - t.north)) / 2))), y = t.data[j * t.nx + i];
  if (!(y > -50 && y < 2500)) throw new Error(`dtm2_${key}: a height of ${y} m`);
  return y;
}
/**
 * Each tile at two metres, beside it: what the survey has there over the tile. Within the survey at a metre, from that, as the tiles are
 * (`snowOn`); and there at a metre too (asked: "1m where we have it already, 2m elsewhere"), what that has over the one at two.
 */
function finer(set: TileSet, far: Grid, near: Grid, snow: Grid): NonNullable<TileSet['fine']> {
  const { across, squares, margin } = set, size = squares * set.cell, n = squares + 1 + 2 * margin, m = 2 * n - 1, to = `${OUT}/${TILES.folder}`, bits = Buffer.from(set.has, 'base64'), all = createHash('sha256');
  const corner = { x0: far.x0 - (set.west ?? 0) * size, z0: far.z0 - (set.north ?? 0) * size };
  for (const f of readdirSync(to)) if (/^[fm]\d+-\d+\.bin$/.test(f)) unlinkSync(`${to}/${f}`);
  const has = new Uint8Array(bits.length), metre = new Uint8Array(bits.length), inside = (x: number, z: number) => Math.min(x - s.near.x0, z - s.near.z0, s.near.x0 + s.near.nx - 1 - x, s.near.z0 + s.near.nz - 1 - z) - 8;
  let bytes1 = 0, count1 = 0, without = 0;
  let bytes = 0, count = 0, most = 0, off = 0, points = 0;
  for (let r = 0; r < set.down!; r++) for (let c = 0; c < across; c++) {
    const k = r * across + c;
    if (!((bits[k >> 3] >> (k & 7)) & 1)) continue;
    const of = unpackTile(gunzipSync(readFileSync(`${to}/${r}-${c}.bin`)), n), data = new Float32Array(m * m), x0 = corner.x0 + c * size - margin * set.cell, z0 = corner.z0 + r * size - margin * set.cell;
    try { for (let j = 0; j < m; j++) for (let i = 0; i < m; i++) {
      const x = x0 + 2 * i, z = z0 + 2 * j, u = Math.max(0, Math.min(1, inside(x, z) / 100)), y = u < 1 ? twoAt(x, z, corner) : 1;
      if (isSea(y)) continue;
      data[j * m + i] = (u < 1 ? (y + SLICE.depth) * (1 - u) : 0) + (u > 0 ? snowOn(x, z) * u : 0);
    } } catch (e) { if (!(e instanceof Missing)) throw e; without++; continue; }
    const packed = packFine(data, of, n, n), back = unpackFine(packed, of, n, n), file = gzipSync(packed, { level: 9 });
    for (let q = 0; q < data.length; q++) { most = Math.max(most, Math.abs(back[q] - data[q])); off += Math.abs(packed[q] ? 1 : 0); points++; }
    writeFileSync(`${to}/f${r}-${c}.bin`, file);
    has[k >> 3] |= 1 << (k & 7); all.update(packed); bytes += file.length; count++;
    const w = 2 * (m - 1);
    if (Math.min(inside(x0, z0), inside(x0 + w, z0 + w)) < 100) continue;
    const q1 = 2 * m - 1, one = new Float32Array(q1 * q1);
    for (let j = 0; j < q1; j++) for (let i = 0; i < q1; i++) one[j * q1 + i] = snowOn(x0 + i, z0 + j);
    const packed1 = packFine(one, back, m, m), file1 = gzipSync(packed1, { level: 9 });
    writeFileSync(`${to}/m${r}-${c}.bin`, file1);
    metre[k >> 3] |= 1 << (k & 7); all.update(packed1); bytes1 += file1.length; count1++;
  }
  said(`${to}/m*: ${count1} at a metre, ${(bytes1 / 1e6).toFixed(1)} MB, ${(bytes1 / count1 / 1e3).toFixed(1)} kB each`);
  said(`${to}/f*: ${count}, ${(bytes / 1e6).toFixed(1)} MB, ${(bytes / count / 1e3).toFixed(1)} kB each, at most ${most.toFixed(3)} m from what they were, ${((100 * off) / points).toFixed(0)}% of points told${without ? `; ${without} left out, their sheets not in terrain/lyngen/two` : ''}`);
  if (most > 0.06) throw new Error('the finer tiles do not say what the land is');
  all.update(aboutRun(near, snow, to));
  return { v: all.digest('hex').slice(0, 10), has: Buffer.from(has).toString('base64'), metre: Buffer.from(metre).toString('base64') };
}

/**
 * And the land about the run, which its slice holds at four metres: what the survey has at two over that, `near.bin`; let go of toward the
 * run's own snow, a hole and the edge, as what is sharp in it is (`sharpened`), so that it meets each of them.
 */
function aboutRun(g: Grid, snow: Grid, to: string): Uint8Array {
  const by = halved(g.data, g.nx, g.nz), mx = 2 * g.nx - 1, mz = 2 * g.nz - 1, more = new Float32Array(mx * mz), away = new Float32Array(g.nx * g.nz);
  for (let j = 0, k = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++, k++) { const v = gridAt(snow, g.x0 + i * g.cell, g.z0 + j * g.cell); away[k] = v === v || Number.isNaN(g.data[k]) || !i || !j || i === g.nx - 1 || j === g.nz - 1 ? 0 : 1e6; }
  const at = (i: number, j: number) => (i < 0 || j < 0 || i >= g.nx || j >= g.nz ? 1e6 : away[j * g.nx + i]), c = g.cell, c2 = c * Math.SQRT2;
  for (let j = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++) away[j * g.nx + i] = Math.min(at(i, j), at(i - 1, j) + c, at(i, j - 1) + c, at(i - 1, j - 1) + c2, at(i + 1, j - 1) + c2);
  for (let j = g.nz - 1; j >= 0; j--) for (let i = g.nx - 1; i >= 0; i--) away[j * g.nx + i] = Math.min(at(i, j), at(i + 1, j) + c, at(i, j + 1) + c, at(i + 1, j + 1) + c2, at(i - 1, j + 1) + c2);
  for (let j = 0; j < mz; j++) for (let i = 0; i < mx; i++) {
    const k = j * mx + i, u = Math.max(0, Math.min(1, (away[(j >> 1) * g.nx + (i >> 1)] - 12) / 28));
    if (u > 0 && by[k] > 0) more[k] = (snowOn(g.x0 + i * c / 2, g.z0 + j * c / 2) - by[k]) * u;
  }
  const packed = packFine(more, new Float32Array(g.nx * g.nz), g.nx, g.nz), file = gzipSync(packed, { level: 9 });
  writeFileSync(`${to}/near.bin`, file);
  said(`${to}/near.bin: the land about the run at two metres, ${(file.length / 1e6).toFixed(1)} MB, at most ${more.reduce((m, v) => Math.max(m, Math.abs(v)), 0).toFixed(1)} m from what its slice has`);
  return packed;
}

/** The tiles at four metres over all of the land that is ridden, and the blocks under those past the far land. */
function ridden(far: Grid, near: Grid, snow: Grid): { tiles: TileSet; blocks: TileSet } {
  const n = ((far.nx - 1) * far.cell) / (BLOCKS.cell * BLOCKS.squares), across = BLOCKS.west + n + BLOCKS.east, down = BLOCKS.north + n + BLOCKS.south, over = (r: number, c: number) => r >= BLOCKS.north && r < BLOCKS.north + n && c >= BLOCKS.west && c < BLOCKS.west + n;
  if (!Number.isInteger(n) || far.nx !== far.nz) throw new Error('the far land is not so many whole blocks across');
  const x1 = far.x0 + (far.nx - 1) * far.cell, z1 = far.z0 + (far.nz - 1) * far.cell;
  // (The mean of the survey at four metres about each point; by the far land's edge, the far land's own heights, so that the two meet.)
  const block = (x: number, z: number) => {
    const out = Math.max(far.x0 - x, x - x1, far.z0 - z, z - z1), u = Math.max(0, Math.min(1, out / 300));
    let sum = 0;
    if (u > 0) for (let b = -6; b <= 6; b += 4) for (let a = -6; a <= 6; a += 4) sum += fourAt(x + a, z + b);
    const y = u >= 1 ? sum / 16 : (sum / 16) * u + country(x, z) * (1 - u);
    return isSea(y) ? 0 : y;
  };
  const tiles = tilesOf({ name: '', ...TILES, across: across * PER, down: down * PER, west: BLOCKS.west * PER, north: BLOCKS.north * PER }, far.x0, far.z0, (r, c) => { const p = Math.floor(r / PER), q = Math.floor(c / PER); return over(p, q) || blockAt(p, q); }, snowOn);
  tiles.fine = finer(tiles, far, near, snow);
  return { tiles, blocks: tilesOf({ name: 'b', ...BLOCKS, across, down }, far.x0, far.z0, blockAt, block) };
}

/** The mountains about the land at sixteen metres: none kept inside it, and along its edge its own heights, so that the two meet. */
function beyond(far: Grid): Grid {
  const { cell } = WIDE, piece = (BLOCKS.cell * BLOCKS.squares) / cell, nx = WIDE.across * piece + 1, nz = WIDE.down * piece + 1, over = 10240 - 200, n = (far.nx - 1) * far.cell / cell;
  if (!Number.isInteger(piece) || !Number.isInteger(n) || far.nx !== far.nz) throw new Error('the far land does not lie on the lines of the land beyond it');
  const a = WIDE.west * piece, b = WIDE.north * piece, g: Grid = { x0: far.x0 - a * cell, z0: far.z0 - b * cell, cell, nx, nz, data: new Float32Array(nx * nz) };
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = g.x0 + i * cell, z = g.z0 + j * cell;
    // (From the survey at sixteen metres as far as it reaches, passing over its last kilometre to that at eighty.)
    const u = Math.max(0, Math.min(1, (over - Math.max(Math.abs(x), Math.abs(z))) / 1000)), y = u > 0 ? country(x, z) * u + sampler(s.wide, x, z) * (1 - u) : sampler(s.wide, x, z);
    const inside = i > a && i < a + n && j > b && j < b + n, edge = !inside && i >= a && i <= a + n && j >= b && j <= b + n;
    g.data[j * nx + i] = inside ? NaN : edge ? gridAt(far, x, z) : isSea(y) ? Math.max(0, y) : y;
  }
  return g;
}

/** A line's heights as a piste's are graded (`graded` in `tools/skiRun.ts`): falling all the way, `least` degrees at the least, half cut and half filled. */
function graded(natural: number[], least: number): number[] {
  const fall = RUN.step * Math.tan((least * Math.PI) / 180), cut = natural.slice(), out = natural.slice();
  for (let k = 1; k < cut.length; k++) cut[k] = Math.min(natural[k], cut[k - 1] - fall);
  for (let k = out.length - 2; k >= 0; k--) out[k] = Math.max((cut[k] + natural[k]) / 2, out[k + 1] + fall);
  return out;
}

/** The real roads, on all of the land that is ridden (`roads.ts`). */
function roads(kept: { read?: RoadLine[] } = keptRoads): RoadLine[] {
  const size = BLOCKS.cell * BLOCKS.squares, x0 = -FAR - BLOCKS.west * size, x1 = FAR + BLOCKS.east * size, z0 = -FAR - BLOCKS.north * size, z1 = FAR + BLOCKS.south * size;
  if (kept.read) return kept.read;
  const within = (x: number, z: number) => x > x0 + 20 && x < x1 - 20 && z > z0 + 20 && z < z1 - 20, read = readRoads('terrain/lyngen/roads', [700896, 7726696], fourAt, within);
  return (kept.read = [...read, ...readTrails('terrain/lyngen/trails/Fotrute.gml', [700896, 7726696], fourAt, within, read)]);
}
function lengthOf(r: RoadLine) { return r.points.reduce((n, p, k) => (k ? n + Math.hypot(p[0] - r.points[k - 1][0], p[1] - r.points[k - 1][1]) : 0), 0); }
/** Those a map shows: the greater as roads, the municipal as tracks; the drives to houses and the woods' roads not. */
function waysOn(a: { x0: number; x1: number; z0: number; z1: number }) { return roads().filter((r) => 'EFK'.includes(r.kind) && lengthOf(r) > 150 && r.points.some(([x, z]) => x > a.x0 && x < a.x1 && z > a.z0 && z < a.z1))
  .map((r) => ({ kind: r.kind === 'K' ? 'track' as const : 'road' as const, points: r.points.map(([x, z]) => [x, z] as [number, number]) })); }

function writeMap(mapRuns: MapRun[]) {
  // (Well out past the runs: a point of it is where one may be dropped by parachute, `dropAt` in `game/slope.ts`. Short of the country's own edge.)
  const cell = 16, all = mapRuns.flatMap((r) => r.points), margin = 2900, most = FAR - 160, snap = (v: number) => Math.round(v / cell) * cell;
  const held = (v: number) => snap(Math.max(-most, Math.min(most, v)));
  const area = { x0: held(Math.min(...all.map((p) => p[0])) - margin), x1: held(Math.max(...all.map((p) => p[0])) + margin), z0: held(Math.min(...all.map((p) => p[1])) - margin), z1: held(Math.max(...all.map((p) => p[1])) + margin) };
  const nx = (area.x1 - area.x0) / cell + 1, nz = (area.z1 - area.z0) / cell + 1, f = new HeightField(area.x0, area.z0, cell, nx, nz), sea = new Uint8Array(nx * nz), cover = new Uint8Array(nx * nz);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = area.x0 + i * cell, z = area.z0 + j * cell, k = j * nx + i;
    f.data[k] = country(x, z); cover[k] = coverAt(x, z); sea[k] = cover[k] === COVER.sea ? 1 : 0;
  }
  const text = writeRunMap({
    world: 'lyngen', worldName: 'Lyngen', regions: { sea: 'Lyngenfjorden', bay: 'Kjosen', upland: 'Rørnesfjellet', range: 'The Lyngen Alps' }, plan: { seed: 'lyngen', hx: FAR, hz: FAR }, area,
    peaks: PEAKS.map(([name, x, z]) => ({ name, x, z, y: summit(x, z) })), towns: TOWNS.map(([name, kind, x, z]) => ({ name, kind, x, z, y: country(x, z) })),
    rivers: [], ways: waysOn(area), field: f, sea, lake: new Float32Array(nx * nz), cover, squash: { above: 300, keep: 1 }, runs: mapRuns,
  });
  writeFileSync(`${OUT}/lyngen-map.json`, text);
  said(`${OUT}/lyngen-map.json: ${(text.length / 1e6).toFixed(2)} MB`);
}

/** And the map of all of the peninsula that is ridden, on the lattice of the mountains beyond: to be dropped onto by parachute anywhere on it. */
function writeWholeMap(mapRuns: MapRun[], file = `${OUT}/lyngen-map-all.json`, cell = WIDE.cell) {
  const size = BLOCKS.cell * BLOCKS.squares, first = mapRuns[0].points[0], snap = (v: number) => Math.round(v / WIDE.cell) * WIDE.cell;
  const area = { x0: snap(-FAR - BLOCKS.west * size), x1: snap(FAR + BLOCKS.east * size), z0: snap(-FAR - (BLOCKS.north - 0.5) * size), z1: snap(FAR + (BLOCKS.south - 0.5) * size) }, wide = (x: number, z: number) => sampler(s.wide, x, z);
  const land = cell >= WIDE.cell ? wide : fourAt;
  if (!first) throw new Error('no run to show on the map');
  const nx = (area.x1 - area.x0) / cell + 1, nz = (area.z1 - area.z0) / cell + 1, f = new HeightField(area.x0, area.z0, cell, nx, nz), sea = new Uint8Array(nx * nz), cover = new Uint8Array(nx * nz);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = area.x0 + i * cell, z = area.z0 + j * cell, k = j * nx + i;
    f.data[k] = land(x, z); cover[k] = coverAt(x, z, land, cell); sea[k] = cover[k] === COVER.sea ? 1 : 0;
  }
  const top = (x: number, z: number) => { let y = 0; for (let b = -200; b <= 200; b += 4) for (let a = -200; a <= 200; a += 4) y = Math.max(y, fourAt(x + a, z + b)); return y; };
  const text = writeRunMap({
    world: 'lyngen', worldName: 'Lyngen', regions: { sea: 'Lyngenfjorden', bay: 'Ullsfjorden', upland: 'Lenangsøyra', range: 'The Lyngen peninsula' }, plan: { seed: 'lyngen', hx: 30000, hz: 50000 }, area,
    peaks: PEAKS_NORTH.map(([name, x, z]) => ({ name, x, z, y: top(x, z) })), towns: TOWNS_NORTH.map(([name, kind, x, z]) => ({ name, kind, x, z, y: land(x, z) })),
    rivers: [], ways: waysOn(area), field: f, sea, lake: new Float32Array(nx * nz), cover, squash: { above: 300, keep: 1 }, runs: mapRuns,
  });
  writeFileSync(file, text);
  said(`${file}: ${nx} by ${nz}, ${(text.length / 1e6).toFixed(2)} MB; ${PEAKS_NORTH.map(([n, x, z]) => `${n} ${top(x, z).toFixed(0)}`).join(', ')}`);
}

/** The highest ground within a hundred metres and a half of a point: a summit, where the register's point is a little off it. */
function summit(x: number, z: number): number {
  let y = -Infinity;
  for (let b = -150; b <= 150; b += 2) for (let a = -150; a <= 150; a += 2) y = Math.max(y, Math.max(Math.abs(x + a), Math.abs(z + b)) < reach ? gridAt(s.near as Grid, x + a, z + b) : sampler(s.far, x + a, z + b));
  return y;
}

/** The land in shaded relief about a point, `half` metres each way at `px` metres a pixel, the runs drawn over it and the summits marked. */
function picture(file: string, [mx, mz]: [number, number], half: number, px: number) {
  const W = Math.round((2 * half) / px), rgb = new Uint8Array(W * W * 3);
  for (let j = 0; j < W; j++) for (let i = 0; i < W; i++) {
    const x = mx - half + i * px, z = mz - half + j * px, gx = (country(x + 8, z) - country(x - 8, z)) / 16, gz = (country(x, z + 8) - country(x, z - 8)) / 16;
    const lit = (gx * 0.6 + gz * 0.6 + 1) / Math.hypot(gx, gz, 1), c = coverAt(x, z), y = country(x, z);
    const base = c === COVER.sea ? [70, 110, 160] : c === COVER.forest ? [150, 175, 150] : c === COVER.rock ? [150, 145, 140] : c === COVER.pasture ? [205, 210, 185] : [238, 240, 246];
    const line = c !== COVER.sea && Math.floor(y / 100) !== Math.floor(country(x + px, z) / 100) ? 0.8 : 1;
    for (let k = 0; k < 3; k++) rgb[(j * W + i) * 3 + k] = Math.min(255, base[k] * line * Math.max(0.25, Math.min(1.12, lit)));
  }
  const dot = (x: number, z: number, col: number[], r: number) => {
    const i = Math.round((x - mx + half) / px), j = Math.round((z - mz + half) / px);
    for (let a = -r; a <= r; a++) for (let b = -r; b <= r; b++) if (a * a + b * b <= r * r + 1 && i + a >= 0 && j + b >= 0 && i + a < W && j + b < W) rgb.set(col, ((j + b) * W + i + a) * 3);
  };
  for (const { run } of runs) { run.points.forEach(([x, z]) => dot(x, z, [215, 30, 35], 2)); dot(...run.points[0], [215, 30, 35], 7); dot(...run.points[run.points.length - 1], [20, 90, 210], 7); }
  for (const [, x, z] of PEAKS) dot(x, z, [0, 0, 0], 4);
  mkdirSync(folder!, { recursive: true });
  writeFileSync(file, png(W, W, rgb));
  said(`picture: ${file}`);
}
