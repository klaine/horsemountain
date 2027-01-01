/**
 * The Ahr valley cut for the game: real land, as the Lyngen Alps are (`lyngen/tools/lyngen.ts`), the wooded hills and vineyards about
 * Mayschoß, Rech and Kesseling in the west of Germany (asked: "can you find an suitable 10x10 km or less are in Ahr valley, maybe around
 * Mayschoß or so", then "Build it with Rech and Kesseling, two ways down from one summit"). Reads the survey in `terrain/ahr/`, kept out of
 * the repository, plans two pistes down the Steinerberg (`tools/piste.ts`), and writes one land that carries both, the second as a way of the
 * first's slice, as the resort's pistes are (`branches`): `ahr/slopes/ahr.json`, and beside it its map, woods, houses and vines.
 *
 * What it reads:
 * - `dgm1_32_<east>_<north>_1_rp_<year>.tif`: the ground at a metre, eight kilometres by eight, from geobasis-rlp.de/data/dgm1.
 *   ©GeoBasis-DE / LVermGeoRP, dl-de/by-2-0.
 * - `osm/ways.json`, `osm/cover.json`: river, roads, railway, buildings; woods, fields, vineyards: OpenStreetMap by its Overpass service,
 *   `out geom`. © OpenStreetMap contributors, ODbL.
 * - `osm/stations.json`: the railway's stations and platforms, from the same;
 * - `osm/tracks.json`: the small roads, tracks, named ways on foot and the river's own water, from the same.
 * - `ring/<x>_<y>.png`: the hills beyond, only looked at: Terrain Tiles (registry.opendata.aws/terrain-tiles), level 13, heights in their colours;
 *   here made from EU-DEM (Copernicus) and SRTM (USGS).
 * All are to be named wherever the land is shown.
 *
 * Places are in metres from 360000 E, 5597000 N in ETRS89 / UTM 32N, x east and z south.
 *
 *   npm run ahr [-- --plan | --roads]     (`--plan`: only plan the pistes, and write nothing; `--roads`: only the roads, the railway and the river)
 */
import { createHash } from 'node:crypto';
import { mkdirSync, readdirSync, readFileSync, unlinkSync, writeFileSync } from 'node:fs';
import { gzipSync, inflateSync } from 'node:zlib';
import { writeRoads } from '../../lyngen/tools/roads';
import { deg, readTiff, sharper } from '../../lyngen/tools/survey';
import { follow, graded, grown, offLine, terrace } from '../../tools/bench';
import { type GradeName, GRADES, planPiste } from '../../tools/piste';
import { bedded, networkOf, riverOf, trainWays, writeRiver } from './network';
import { packModels } from '../../src/core/realModels';
import { brokenWall, modelsIn } from './buildings';
import { packWoods, TREES } from '../../src/core/realWoods';
import { RUN, type SkiRun, SLICE, type SliceLand, sliceFrom } from '../../src/core/skiRun';
import { type Grid, gridAt, halved, packFine, packTile, type SkiSlice, type TileSet, unpackFine, unpackTile, writeSlice } from '../../src/core/skiSlice';
import { type MapRun, writeRunMap } from '../../src/core/runMap';
import { HeightField, smoothLine } from '../../src/core/terrain';
import { COVER } from '../../src/core/world';
import { Rng } from '../../src/core/rng';

type Point = [number, number];
const EAST = 360000, NORTH = 5597000, FROM = 'terrain/ahr', OUT = 'ahr/slopes', planOnly = process.argv.includes('--plan'), roadsOnly = process.argv.includes('--roads');
/** Half of the survey's breadth, metres; of the land's at sixteen metres, on the lines of the hills beyond; and of theirs. How far about the runs it is at four. */
const HALF = 4000, FAR = 3840, WIDE = 10240, NEAR = 800;
/** The runs, by their names in the game: each from a top of its own on the Steinerberg's back, so that they are two ways down and not one that parts. */
const PISTES: Record<string, { top: Point; grade: GradeName; foot: Point }> = {
  ahr: { top: [-615, 1215], grade: 'red', foot: [468, -628] },
  'ahr-2': { top: [-680, 1340], grade: 'red', foot: [-940, 2630] },
};
const PEAKS: [string, number, number][] = [['Steinerberg', 50.4962, 7.0159], ['Häuschen', 50.5042, 7.0736], ['Krausberg', 50.5276, 7.0522], ['Koppen', 50.5111, 7.0247], ['Schrock', 50.5091, 7.007]];
const TOWNS: [string, number, number][] = [['Mayschoß', 50.522, 7.0198], ['Rech', 50.5132, 7.0369], ['Dernau', 50.5344, 7.0435], ['Altenahr', 50.5169, 6.9921], ['Kesseling', 50.4819, 7.0247], ['Ahrbrück', 50.4838, 6.984], ['Staffel', 50.4839, 7.0563]];

let t = performance.now();
const said = (what: string) => { console.log(`${what} (${((performance.now() - t) / 1000).toFixed(1)} s)`); t = performance.now(); };

/** Latitude and longitude to the land's metres: the transverse Mercator projection of zone 32, to a centimetre here. */
function placeOf(lat: number, lon: number): Point {
  const r = Math.PI / 180, a = 6378137, f = 1 / 298.257222101, e2 = f * (2 - f), ep = e2 / (1 - e2), p = lat * r, N = a / Math.sqrt(1 - e2 * Math.sin(p) ** 2), T = Math.tan(p) ** 2, C = ep * Math.cos(p) ** 2, A = (lon - 9) * r * Math.cos(p);
  const M = a * ((1 - e2 / 4 - (3 * e2 ** 2) / 64 - (5 * e2 ** 3) / 256) * p - ((3 * e2) / 8 + (3 * e2 ** 2) / 32 + (45 * e2 ** 3) / 1024) * Math.sin(2 * p) + ((15 * e2 ** 2) / 256 + (45 * e2 ** 3) / 1024) * Math.sin(4 * p) - ((35 * e2 ** 3) / 3072) * Math.sin(6 * p));
  const east = 500000 + 0.9996 * N * (A + ((1 - T + C) * A ** 3) / 6 + ((5 - 18 * T + T * T + 72 * C - 58 * ep) * A ** 5) / 120), north = 0.9996 * (M + N * Math.tan(p) * ((A * A) / 2 + ((5 - T + 9 * C + 4 * C * C) * A ** 4) / 24));
  return [east - EAST, NORTH - north];
}

// ------------------------------------------------------------------------------------------------------------------- the ground
/** The survey as one, its first point's middle half a metre in from the corner: taken as lying on the whole metre. */
const S = 2 * HALF, metre = new Float32Array(S * S).fill(NaN);
for (const file of readdirSync(FROM).filter((f) => f.endsWith('.tif'))) {
  const g = readTiff(`${FROM}/${file}`), c = Math.floor(g.east) - EAST + HALF, r = NORTH + HALF - Math.ceil(g.north);
  if (g.cell !== 1 || g.nx !== 1000 || g.ny !== 1000 || c % 1000 || r % 1000 || c < 0 || r < 0 || c >= S || r >= S) throw new Error(`${file}: not where it should lie`);
  for (let j = 0; j < 1000; j++) metre.set(g.data.subarray(j * 1000, (j + 1) * 1000), (r + j) * S + c);
}
for (const y of metre) if (!(y > 50 && y < 800)) throw new Error(`a height of ${y} m in the survey: is a tile missing?`);
said(`survey read: ${S} by ${S} points at a metre`);

/** At eight metres, each point the mean of the sixty-four about it, and that smoothed a little: what a piste is planned over. */
const CELL = 8, n8 = S / CELL, field = new HeightField(-HALF + 3.5, -HALF + 3.5, CELL, n8, n8), soft = new HeightField(-HALF + 3.5, -HALF + 3.5, CELL, n8, n8);
for (let j = 0; j < n8; j++) for (let i = 0; i < n8; i++) { let sum = 0; for (let b = 0; b < CELL; b++) for (let a = 0; a < CELL; a++) sum += metre[(j * CELL + b) * S + i * CELL + a]; field.data[j * n8 + i] = sum / CELL ** 2; }
for (let j = 0; j < n8; j++) for (let i = 0; i < n8; i++) { let sum = 0, k = 0; for (let b = Math.max(0, j - 1); b <= Math.min(n8 - 1, j + 1); b++) for (let a = Math.max(0, i - 1); a <= Math.min(n8 - 1, i + 1); a++) { sum += field.data[b * n8 + a]; k++; } soft.data[j * n8 + i] = sum / k; }
const h = (x: number, z: number) => soft.smoothAt(x, z), country = (x: number, z: number) => field.at(x, z);
const steepAt = (x: number, z: number, e = 16) => deg(Math.atan(Math.hypot(country(x + e, z) - country(x - e, z), country(x, z + e) - country(x, z - e)) / (2 * e)));

// ----------------------------------------------------------------------------------------------------------- what lies on it
interface Thing { tags: Record<string, string>; rings: Point[][] }
interface Element { type: string; tags?: Record<string, string>; geometry?: { lat: number; lon: number }[]; members?: { geometry?: { lat: number; lon: number }[] }[] }
const read = (file: string): Thing[] => (JSON.parse(readFileSync(`${FROM}/osm/${file}`, 'utf8')) as { elements: Element[] }).elements.map((e) => ({
  tags: e.tags ?? {}, rings: (e.geometry ? [e.geometry] : (e.members ?? []).flatMap((m) => (m.geometry ? [m.geometry] : []))).map((l) => l.filter(Boolean).map((p) => placeOf(p.lat, p.lon))),
}));
const ways = read('ways.json'), small = read('tracks.json'), areas = read('cover.json');
/** Where a line across at `z` goes in and out of an area, west to east: by its edges' crossings, whichever ring each is of. */
const crossings = (rings: Point[][], z: number): number[] => {
  const xs: number[] = [];
  for (const r of rings) for (let k = 1; k < r.length; k++) { const [ax, az] = r[k - 1], [bx, bz] = r[k]; if (az > z !== bz > z) xs.push(ax + ((z - az) * (bx - ax)) / (bz - az)); }
  return xs.sort((a, b) => a - b);
};
/** Each square of a lattice, `n` by `n` of `cell` metres from `x0` both ways, that lies in one of some areas. */
function squares(list: Thing[], x0: number, cell: number, n: number, set: (k: number, of: Thing) => void): void {
  for (const a of list) {
    let least = Infinity, most = -Infinity;
    for (const r of a.rings) for (const [, z] of r) { least = Math.min(least, z); most = Math.max(most, z); }
    for (let j = Math.max(0, Math.ceil((least - x0) / cell)); j <= Math.min(n - 1, Math.floor((most - x0) / cell)); j++) {
      const xs = crossings(a.rings, x0 + j * cell);
      for (let q = 0; q + 1 < xs.length; q += 2) for (let i = Math.max(0, Math.ceil((xs[q] - x0) / cell)); i <= Math.min(n - 1, Math.floor((xs[q + 1] - x0) / cell)); i++) set(j * n + i, a);
    }
  }
}
/** A lattice's points within `r` of some lines. */
function along(list: Thing[], x0: number, cell: number, n: number, r: number, out: Uint8Array): Uint8Array {
  for (const { rings } of list) for (const p of rings) for (let k = 1; k < p.length; k++) {
    const [ax, az] = p[k - 1], [bx, bz] = p[k], m = Math.max(1, Math.ceil(Math.hypot(bx - ax, bz - az) / 3));
    for (let q = 0; q <= m; q++) { const x = ax + ((bx - ax) * q) / m, z = az + ((bz - az) * q) / m; for (let j = Math.ceil((z - r - x0) / cell); j <= (z + r - x0) / cell; j++) for (let i = Math.ceil((x - r - x0) / cell); i <= (x + r - x0) / cell; i++) if (i >= 0 && j >= 0 && i < n && j < n && Math.hypot(x0 + i * cell - x, x0 + j * cell - z) <= r) out[j * n + i] = 1; }
  }
  return out;
}
const river = ways.filter((w) => w.tags.waterway === 'river'), buildings = ways.filter((w) => w.tags.building), use = (a: Thing) => a.tags.landuse ?? a.tags.natural ?? '';
const vineyards = areas.filter((a) => use(a) === 'vineyard'), wooded = areas.filter((a) => /^(forest|wood)$/.test(use(a)));

// ------------------------------------------------------------------------------------------------------------------ the pistes
/** Not over the river, nor through a house. */
const shut = along(buildings, field.x0, CELL, n8, 10, along(river, field.x0, CELL, n8, 16, new Uint8Array(n8 * n8)));
const measured = (points: Point[]): SkiRun => {
  const hs = points.map(([x, z]) => h(x, z)), length = (points.length - 1) * RUN.step, drop = hs[0] - hs[hs.length - 1], per = Math.round(RUN.ahead / RUN.step), c = RUN.crest;
  let crest = 0, steepest = 0;
  for (let k = 1; k < points.length; k++) {
    const [x, z] = points[k], b = Math.atan2(z - points[k - 1][1], x - points[k - 1][0]), dx = Math.cos(b), dz = Math.sin(b);
    if (h(x, z) - (h(x - dz * c, z + dx * c) + h(x + dz * c, z - dx * c)) / 2 > 5) crest += RUN.step;
  }
  for (let k = per; k < points.length; k += per) steepest = Math.max(steepest, deg(Math.atan((hs[k - per] - hs[k]) / RUN.ahead)));
  return { step: RUN.step, points, heights: hs, drop, length, score: 0, steepest, mean: deg(Math.atan(drop / length)), crest };
};
const runs = Object.entries(PISTES).map(([id, o]) => {
  const plan = planPiste({ x0: field.x0, z0: field.z0, cell: CELL, nx: n8, nz: n8, h: soft.data, wet: (k) => !!shut[k] }, o.top, o.foot, GRADES[o.grade], 16);
  if (!plan) throw new Error(`${id}: no way down from ${o.top} to ${o.foot} as a ${o.grade}`);
  const way = smoothLine(plan.way, 3), on = way[Math.min(way.length - 1, 4)], run = measured(follow(h, way, Math.atan2(on[1] - way[0][1], on[0] - way[0][0]), id, 4 * RUN.longest));
  said(`${id}, ${o.grade}: from ${run.heights[0].toFixed(0)} m to ${run.heights[run.heights.length - 1].toFixed(0)} m, ${run.length} m long, falling ${run.drop.toFixed(0)} m, ${run.mean.toFixed(1)} degrees on the whole, ${run.steepest.toFixed(1)} at the most, costing ${plan.cost.toFixed(2)} a metre`);
  return { id, run, grade: o.grade };
});
if (planOnly) process.exit(0);

// ------------------------------------------------------------------------------------------- the river, the roads and the railway
/** The Ahr, its bed cut into the survey, which has its water's surface for ground: from here on the ground is the valley's with no water in it. (The land at sixteen metres is left as it was: it is only seen from afar.) */
const rivers = (() => {
  const isWater = new Uint8Array(S * S);
  squares([...ways, ...areas, ...small].filter((a) => a.tags.water === 'river'), -HALF, 1, S, (k) => { isWater[k] = 1; });
  const at = (x: number, z: number) => Math.max(0, Math.min(S - 1, Math.round(z + HALF))) * S + Math.max(0, Math.min(S - 1, Math.round(x + HALF)));
  return riverOf(river.filter((r) => r.tags.name === 'Ahr').map((r) => r.rings[0]), (x, z) => isWater[at(x, z)] === 1, (x, z) => metre[at(x, z)], FAR);
})();
for (const r of rivers) said(`the Ahr: ${((r.length * 8) / 1000).toFixed(1)} km, from ${r[0].y.toFixed(1)} m to ${r[r.length - 1].y.toFixed(1)} m, ${(2 * Math.min(...r.map((p) => p.half))).toFixed(0)} to ${(2 * Math.max(...r.map((p) => p.half))).toFixed(0)} m broad`);
bedded(rivers, metre, S, HALF, SLICE.depth);
/** The survey smoothed as the land about a run is (`sliceFrom`), all of it: twice over a few metres, which is once with weights that fall off evenly. */
const even = (() => {
  const r = 2 * SLICE.blur, all = (r + 1) ** 2, half = new Float32Array(S * S), out = new Float32Array(S * S), held = (i: number) => Math.max(0, Math.min(S - 1, i));
  for (let j = 0; j < S; j++) for (let i = 0; i < S; i++) { let sum = 0; for (let a = -r; a <= r; a++) sum += (r + 1 - Math.abs(a)) * metre[j * S + held(i + a)]; half[j * S + i] = sum / all; }
  for (let b = -r; b <= r; b++) for (let j = 0; j < S; j++) { const w = (r + 1 - Math.abs(b)) / all, from = held(j + b) * S, to = j * S; for (let i = 0; i < S; i++) out[to + i] += w * half[from + i]; }
  return out;
})();
const survey: Grid = { x0: -HALF, z0: -HALF, cell: 1, nx: S, nz: S, data: metre };
/** The snow's height at one of the survey's own metres: the ground evened, its faces and crests left sharp, and as much snow on it as lies everywhere. */
const snowOn = (x: number, z: number) => { const y = even[(z + HALF) * S + x + HALF]; return y + sharper(survey, x, z, y) + SLICE.depth; };
const roads = networkOf([...ways, ...small], (x, z) => gridAt({ ...survey, data: even }, x, z), FAR);
{
  const km = (kinds: string) => (roads.filter((r) => kinds.includes(r.kind)).reduce((s, r) => s + r.points.reduce((l, p, k) => (k ? l + Math.hypot(p[0] - r.points[k - 1][0], p[1] - r.points[k - 1][1]) : 0), 0), 0) / 1000).toFixed(0);
  for (const [kinds, most] of [['R', 0.045], ['FK', 0.16]] as const) for (const r of roads) if (kinds.includes(r.kind)) r.points.forEach((p, k) => { const q = r.points[k - 1]; if (k && Math.abs(p[2] - q[2]) > most * Math.hypot(p[0] - q[0], p[1] - q[1]) + 0.3) console.log(`  steep: ${r.kind}${r.bridge ? ', a bridge' : r.tunnel ? ', a tunnel' : ''} at ${p.map(Math.round)}, ${((100 * (p[2] - q[2])) / Math.hypot(p[0] - q[0], p[1] - q[1])).toFixed(0)}%`); });
  said(`laid: ${km('FKP')} km of roads, ${km('S')} of tracks, ${km('T')} on foot, ${km('R')} of railway; ${roads.filter((r) => r.bridge).length} bridges, ${roads.filter((r) => r.tunnel).length} tunnels`);
}
mkdirSync(OUT, { recursive: true });
{
  // (A station is where its platforms are; the map has more than one of some.)
  const named = new Map<string, Point[]>();
  for (const p of read('stations.json')) if (p.rings.length && /\S/.test(p.tags.name ?? '')) { const n = p.tags.name.replace(/ (\d|\(.*\))$/, ''); named.set(n, [...(named.get(n) ?? []), ...p.rings[0]]); }
  const trains = trainWays(roads, [...named].map(([name, p]) => ({ name, x: p.reduce((s, q) => s + q[0], 0) / p.length, z: p.reduce((s, q) => s + q[1], 0) / p.length })));
  said(`the trains: ${trains.stops.map((s) => `${s.n} ${s.at.join('/')} ${s.side.join('/')}`).join(', ')}`);
  const text = JSON.stringify({ ...(JSON.parse(writeRoads(roads)) as object), rivers: writeRiver(rivers), trains });
  writeFileSync(`${OUT}/ahr-roads.json`, text);
  said(`${OUT}/ahr-roads.json: ${(text.length / 1e3).toFixed(0)} kB`);
}
if (roadsOnly) process.exit(0);
/** What has a road or the railway over it, or just beside, every two metres. */
const RN = HALF + 1, underRoad = new Uint8Array(RN * RN);
for (const r of roads) if (!r.tunnel) along([{ tags: {}, rings: [r.points.map(([x, z]) => [x, z] as Point)] }], -HALF, 2, RN, r.width / 2 + 1.6, underRoad);
const byRoad = (x: number, z: number) => underRoad[Math.round((z + HALF) / 2) * RN + Math.round((x + HALF) / 2)] === 1;

// ------------------------------------------------------------------------------------------------------- its woods and its cover
/**
 * The woods on a lattice of sixteen metres, out over the hills beyond (`realWoods.ts`): where the map has them; and what the map does
 * not say, told by the ground. Most of them are only "forest" there: nearly all of it is leaved here, with stands of spruce, and pine on
 * the dry crests; low where it is steep, the old coppice. Past the map, what is steep is wooded, as it is nearly everywhere here.
 */
const beyondAt = ringOf(), land = (x: number, z: number) => (Math.max(Math.abs(x), Math.abs(z)) < HALF - 20 ? country(x, z) : beyondAt(x, z));
const wn = (2 * WIDE) / 16 + 1, trees = new Uint8Array(wn * wn), crowns = new Uint8Array(wn * wn), leaf = new Map<number, string>();
squares(wooded, -WIDE, 16, wn, (k, a) => leaf.set(k, a.tags.leaf_type ?? leaf.get(k) ?? ''));
{
  const noise = new Rng('ahr woods'), waves = Array.from({ length: 10 }, () => { const a = noise.range(0, 6.283), w = 6.283 / noise.range(260, 900); return [Math.cos(a) * w, Math.sin(a) * w, noise.range(0, 6.283)]; });
  const slow = (x: number, z: number) => waves.reduce((s, [a, b, c]) => s + Math.sin(a * x + b * z + c), 0) / Math.sqrt(waves.length / 2) / 2;
  for (let j = 0, k = 0; j < wn; j++) for (let i = 0; i < wn; i++, k++) {
    const x = -WIDE + i * 16, z = -WIDE + j * 16, mapped = Math.max(Math.abs(x), Math.abs(z)) < HALF - 40, e = 24, steep = deg(Math.atan(Math.hypot(land(x + e, z) - land(x - e, z), land(x, z + e) - land(x, z - e)) / (2 * e)));
    if (mapped ? !leaf.has(k) : steep < 7 + 5 * slow(z, x)) continue;
    const of = leaf.get(k) ?? '', s = slow(x, z), kind = of === 'broadleaved' ? TREES.leaved : of === 'needleleaved' || s > (of === 'mixed' ? 0.35 : 0.75) ? (steep > 24 ? TREES.pine : TREES.spruce) : TREES.leaved;
    const tall = Math.max(9, 23 - 0.4 * Math.max(0, steep - 6)) * (1 + 0.12 * slow(x + 5000, z));
    trees[k] = (kind << 6) | Math.min(63, Math.round(tall * 2)); crowns[k] = Math.round(15 * Math.max(0.45, 0.8 - 0.008 * steep));
  }
}
/** What lies at each point of the land at sixteen metres. */
const fn = (2 * FAR) / 16 + 1, cover = new Uint8Array(fn * fn), wet16 = along(river, -FAR, 16, fn, 14, new Uint8Array(fn * fn));
squares(areas, -FAR, 16, fn, (k, a) => { const u = use(a), c = u === 'water' ? COVER.lake : /^(vineyard|farmland|orchard|residential|commercial|industrial)$/.test(u) ? COVER.fields : /^(scrub|heath)$/.test(u) ? COVER.moor : /^(bare_rock|quarry)$/.test(u) ? COVER.rock : COVER.pasture; if (!/^(forest|wood)$/.test(u)) cover[k] = c; });
const coverAt = (x: number, z: number): number => {
  const i = Math.round((x + FAR) / 16), j = Math.round((z + FAR) / 16), k = j * fn + i, w = Math.round((z + WIDE) / 16) * wn + Math.round((x + WIDE) / 16);
  if (i < 0 || j < 0 || i >= fn || j >= fn) return trees[w] ? COVER.forest : COVER.pasture;
  return wet16[k] ? COVER.lake : steepAt(x, z) > 40 ? COVER.rock : trees[w] ? COVER.forest : cover[k] || COVER.pasture;
};

// ------------------------------------------------------------------------------------------------------------------- the slice
const sliced: SliceLand = {
  world: 'ahr', worldName: 'Ahr valley', peaks: PEAKS.map(([, a, b]) => { const [x, z] = placeOf(a, b); return { x, z }; }), peakNames: PEAKS.map(([n]) => n), hx: HALF - 1, hz: HALF - 1,
  ground: (x0, z0, nx, nz) => { const out = new Float32Array(nx * nz); for (let j = 0; j < nz; j++) out.set(metre.subarray((z0 + j + HALF) * S + x0 + HALF, (z0 + j + HALF) * S + x0 + HALF + nx), j * nx); return out; },
  country, water: (_x, _z, v) => v, coverAt, squash: { above: 300, keep: 1 },
};
const parts = runs.map(({ id, run, grade }) => {
  const natural = sliceFrom(sliced, run, { x: 0, z: 0, far: FAR }, NEAR), slice = terrace(natural, { from: 0, most: 6, half: 14, bank: 16 }, [], graded(natural.run.heights, GRADES[grade].least));
  said(`${id}: cut and benched`);
  return { id, slice };
});
const [first, ...others] = parts, lines: Point[][] = [first.slice.run.points], ease = (u: number) => { const v = Math.max(0, Math.min(1, u)); return v * v * (3 - 2 * v); };
let { snow, near } = first.slice;
for (const { slice: o } of others) {
  // (Each point from the piste whose line is nearer, and across six metres either side of where both are as near, from the one over to the other: `forked` in `tools/skiRun.ts`.)
  const before = lines.slice(), nearer = (x: number, z: number) => ease((Math.min(...before.map((l) => offLine(l, x, z))) - offLine(o.run.points, x, z) + 6) / 12);
  snow = grown(snow, o.snow, nearer); near = grown(near, o.near, nearer); lines.push(o.run.points);
}
const wide = ring(first.slice.far), whole: SkiSlice & { branches: unknown[] } = { ...first.slice, snow, near, wide, branches: others.map(({ id, slice }) => ({ id, from: 0, run: slice.run })) };
mkdirSync(OUT, { recursive: true });
const named = createHash('sha256');
const pack = (name: string, b: Uint8Array, what: string) => { const z = gzipSync(b, { level: 9 }); named.update(b); writeFileSync(`${OUT}/ahr-${name}.bin`, z); said(`${OUT}/ahr-${name}.bin: ${(z.length / 1e3).toFixed(0)} kB, ${what}`); };
pack('woods', packWoods({ x0: -WIDE, z0: -WIDE, cell: 16, nx: wn, nz: wn, trees, crowns }), `forest on ${((100 * trees.reduce((n, v) => n + (v ? 1 : 0), 0)) / trees.length).toFixed(0)}%`);

/** The ground as the game draws it: at four metres about the runs, at sixteen past that. */
const drawn = (x: number, z: number) => { const y = gridAt(near, x, z); return Number.isNaN(y) ? gridAt(whole.far, x, z) : y; };
const offPiste = (x: number, z: number) => Math.min(...lines.map((l) => offLine(l, x, z)));
{
  const rng = new Rng('ahr houses'), { models, left, buildings: stood } = modelsIn({ from: `${FROM}/lod2`, east: EAST, north: NORTH, half: FAR, drawn, clear: (x, z, r) => offPiste(x, z) > 26 + r, rng });
  // Its ruins, each on its plan: Burg Are over Altenahr, its gate, and the church of Marienthal's convent; and the Saffenburg, of which the map has only
  // a point, its walls round the top of its rock where that begins to fall away, and what is left of its keep.
  const sights = read('sights.json'), named = (n: RegExp) => { const t = sights.find((a) => n.test(a.tags.name ?? '') && a.rings.length); if (!t) throw new Error(`no plan of ${n}`); return t.rings[0]; }, before = models.length;
  models.push(...brokenWall(named(/^Burg Are$/), drawn, rng.fork('are'), { thick: 1.4, least: 1.2, most: 7, gaps: 0.1 }), ...brokenWall(named(/^Gymnicher Porz$/), drawn, rng.fork('porz'), { thick: 1.1, least: 3, most: 6.5, gaps: 0.04 }),
    ...brokenWall(named(/^Klosterruine Marienthal$/), drawn, rng.fork('marienthal'), { thick: 1.0, least: 5, most: 10, gaps: 0.03 }));
  {
    let [x, z] = placeOf(50.5198704, 7.0231707);
    for (let q = 0; q < 40; q++) for (const [a, b] of [[4, 0], [-4, 0], [0, 4], [0, -4]]) if (drawn(x + a, z + b) > drawn(x, z)) { x += a; z += b; }
    const top = drawn(x, z), r = rng.fork('saffenburg'), ring = Array.from({ length: 21 }, (_, k): Point => { const a = ((k % 20) / 20) * 2 * Math.PI; let d = 8; while (d < 42 && drawn(x + Math.cos(a) * d, z + Math.sin(a) * d) > top - 5) d += 1; return [x + Math.cos(a) * d, z + Math.sin(a) * d]; });
    models.push(...brokenWall(ring, drawn, r, { thick: 1.5, least: 0.8, most: 5.5, gaps: 0.16 }), ...brokenWall([[x - 4, z - 4], [x + 4, z - 4], [x + 4, z + 4], [x - 4, z + 4], [x - 4, z - 4]], drawn, r, { thick: 1.8, least: 5, most: 11, gaps: 0 }));
    said(`the Saffenburg at ${x.toFixed(0)}, ${z.toFixed(0)}, ${top.toFixed(0)} m`);
  }
  pack('models', packModels(models), `${stood} buildings in ${before} bodies, ${models.reduce((n, m) => n + m.faces.length, 0)} faces, ${models.length - before} pieces of ruins, ${left} left out`);
}
{
  // The vines (asked: "you can create needed new plants and accessories"): in rows up and down the slope, as they stand on the Ahr's, each piece
  // of a vineyard some ninety metres across with a way of its own, as the ground falls there. Each row's two ends, in quarters of a metre.
  const PIECE = 96, APART = 3, rows: number[] = [];
  let metres = 0;
  const wetAt = along(river, -HALF, 8, 1001, 14, new Uint8Array(1001 * 1001));
  const standing = (x: number, z: number, list: Thing[]) => list.some((a) => { const xs = crossings(a.rings, z); let n = 0; for (const v of xs) if (v < x) n++; return n % 2 === 1; });
  const boxes = vineyards.map((a) => { const p = a.rings.flat(); return { a, x0: Math.min(...p.map((q) => q[0])), x1: Math.max(...p.map((q) => q[0])), z0: Math.min(...p.map((q) => q[1])), z1: Math.max(...p.map((q) => q[1])) }; });
  for (let cz = -FAR; cz < FAR; cz += PIECE) for (let cx = -FAR; cx < FAR; cx += PIECE) {
    const here = boxes.filter((b) => b.x1 > cx && b.x0 < cx + PIECE && b.z1 > cz && b.z0 < cz + PIECE).map((b) => b.a);
    if (!here.length) continue;
    const mx = cx + PIECE / 2, mz = cz + PIECE / 2, gx = country(mx + 40, mz) - country(mx - 40, mz), gz = country(mx, mz + 40) - country(mx, mz - 40), l = Math.hypot(gx, gz), [dx, dz] = l > 2.5 ? [gx / l, gz / l] : [0, 1], R = PIECE * 0.75;
    for (let o = -R; o <= R; o += APART) {
      let from: number | null = null;
      for (let d = -R; d <= R + 2; d += 2) {
        const x = mx - dz * o + dx * d, z = mz + dx * o + dz * d, on = d <= R && x >= cx + 1 && z >= cz + 1 && x < cx + PIECE - 1 && z < cz + PIECE - 1 && standing(x, z, here) && !wetAt[Math.round((z + HALF) / 8) * 1001 + Math.round((x + HALF) / 8)] && offPiste(x, z) > 24 && !byRoad(x, z);
        if (on) from ??= d;
        else if (from !== null) { const to = d - 2; if (to - from >= 8) { for (const e of [from, to]) rows.push(Math.round((mx - dz * o + dx * e) * 4), Math.round((mz + dx * o + dz * e) * 4)); metres += to - from; } from = null; }
      }
    }
  }
  pack('vines', new Uint8Array(new Int16Array(rows).buffer), `${rows.length / 4} rows, ${(metres / 1000).toFixed(0)} km`);
}

// ------------------------------------------------------------------------------------------------ the land again, finer, in tiles
/**
 * All of the land at four metres, two and one, in tiles (asked: "Make all 8 km rideable, with sled, helicopter and buggy as in Lyngen"), as
 * Lyngen's are (`TileSet`), the survey being as fine everywhere: what opens it past the poles. And `near.bin`, what the survey has over the
 * land about the runs as the slice holds it, let go of toward the pistes' own snow and the edge.
 */
const tiles = ((): TileSet => {
  const cell = 4, size = 128, margin = 6, across = (2 * FAR) / (cell * size), folder = 'ahr', to = `${OUT}/${folder}`, n = size + 1 + 2 * margin, has = new Uint8Array(Math.ceil(across ** 2 / 8)).fill(0), coarse = createHash('sha256'), fine = createHash('sha256');
  if (!Number.isInteger(across)) throw new Error('the land is not so many whole tiles across');
  mkdirSync(to, { recursive: true });
  for (const f of readdirSync(to)) if (/^[fm]?\d+-\d+\.bin$/.test(f)) unlinkSync(`${to}/${f}`);
  const bytes = [0, 0, 0];
  let most = 0;
  const off = (a: Float32Array, b: Float32Array) => { for (let k = 0; k < a.length; k++) most = Math.max(most, Math.abs(a[k] - b[k])); }, put = (name: string, b: Uint8Array, k: number) => { const z = gzipSync(b, { level: 9 }); writeFileSync(`${to}/${name}.bin`, z); bytes[k] += z.length; };
  for (let r = 0; r < across; r++) for (let c = 0; c < across; c++) {
    const x0 = -FAR + c * cell * size - margin * cell, z0 = -FAR + r * cell * size - margin * cell, q1 = (n - 1) * cell + 1, one = new Float32Array(q1 * q1), by = (step: number) => { const m = (q1 - 1) / step + 1, d = new Float32Array(m * m); for (let j = 0; j < m; j++) for (let i = 0; i < m; i++) d[j * m + i] = one[j * step * q1 + i * step]; return d; };
    for (let j = 0; j < q1; j++) for (let i = 0; i < q1; i++) one[j * q1 + i] = snowOn(x0 + i, z0 + j);
    const four = by(4), a = packTile(four, n), four2 = unpackTile(a, n), two = by(2), b = packFine(two, four2, n, n), two2 = unpackFine(b, four2, n, n), e = packFine(one, two2, 2 * n - 1, 2 * n - 1), k = r * across + c;
    off(four, four2); off(two, two2); off(one, unpackFine(e, two2, 2 * n - 1, 2 * n - 1));
    put(`${r}-${c}`, a, 0); put(`f${r}-${c}`, b, 1); put(`m${r}-${c}`, e, 2); // (Each over the one before it.)
    coarse.update(a); fine.update(b); fine.update(e);
    has[k >> 3] |= 1 << (k & 7);
  }
  if (most > 0.06) throw new Error(`the tiles are ${most} m from what the land is`);
  const g = near, mx = 2 * g.nx - 1, mz = 2 * g.nz - 1, was = halved(g.data, g.nx, g.nz), more = new Float32Array(mx * mz), away = new Float32Array(g.nx * g.nz), d2 = g.cell * Math.SQRT2;
  for (let j = 0, k = 0; j < g.nz; j++) for (let i = 0; i < g.nx; i++, k++) away[k] = !Number.isNaN(gridAt(snow, g.x0 + i * g.cell, g.z0 + j * g.cell)) || Number.isNaN(g.data[k]) || !i || !j || i === g.nx - 1 || j === g.nz - 1 ? 0 : 1e6;
  const at = (i: number, j: number) => (i < 0 || j < 0 || i >= g.nx || j >= g.nz ? 1e6 : away[j * g.nx + i]);
  for (const s of [1, -1]) for (let q = 0; q < g.nx * g.nz; q++) { const k = s > 0 ? q : g.nx * g.nz - 1 - q, i = k % g.nx, j = (k - i) / g.nx; away[k] = Math.min(away[k], at(i - s, j) + g.cell, at(i, j - s) + g.cell, at(i - s, j - s) + d2, at(i + s, j - s) + d2); }
  for (let j = 0; j < mz; j++) for (let i = 0; i < mx; i++) { const k = j * mx + i, u = Math.max(0, Math.min(1, (away[(j >> 1) * g.nx + (i >> 1)] - 12) / 28)); if (u > 0 && was[k] > 0) more[k] = (snowOn(Math.round(g.x0 + (i * g.cell) / 2), Math.round(g.z0 + (j * g.cell) / 2)) - was[k]) * u; }
  const packed = packFine(more, new Float32Array(g.nx * g.nz), g.nx, g.nz);
  put('near', packed, 1); fine.update(packed);
  said(`${to}: ${across ** 2} tiles at four metres, two and one, ${bytes.map((b) => (b / 1e6).toFixed(1)).join(', ')} MB, at most ${most.toFixed(3)} m from what they were`);
  const all = Buffer.from(has).toString('base64');
  return { folder, cell, squares: size, margin, across, down: across, west: 0, north: 0, has: all, v: coarse.digest('hex').slice(0, 10), fine: { v: fine.digest('hex').slice(0, 10), has: all, metre: all } };
})();
// (The slice last: it names what lies beside it by what is in it.)
const text = writeSlice({ ...whole, tiles, dressed: named.digest('hex').slice(0, 10) });
writeFileSync(`${OUT}/ahr.json`, text);
said(`${OUT}/ahr.json: ${(text.length / 1e6).toFixed(2)} MB, about the runs ${near.nx} by ${near.nz} at four metres`);

// --------------------------------------------------------------------------------------------------------------------- the map
/** The map of the land about the runs; and of all of it, for a place to be dropped to (`game/slopeMap.ts`). */
for (const [sheet, margin] of [['map', 1400], ['map-all', 1e5]] as const) {
  const cell = 16, all = lines.flat(), clamp = (v: number) => Math.max(-FAR, Math.min(FAR, Math.round(v / cell) * cell));
  const area = { x0: clamp(Math.min(...all.map((p) => p[0])) - margin), x1: clamp(Math.max(...all.map((p) => p[0])) + margin), z0: clamp(Math.min(...all.map((p) => p[1])) - margin), z1: clamp(Math.max(...all.map((p) => p[1])) + margin) };
  const nx = (area.x1 - area.x0) / cell + 1, nz = (area.z1 - area.z0) / cell + 1, f = new HeightField(area.x0, area.z0, cell, nx, nz), what = new Uint8Array(nx * nz);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) { const x = area.x0 + i * cell, z = area.z0 + j * cell, c = coverAt(x, z); f.data[j * nx + i] = country(x, z); what[j * nx + i] = c === COVER.lake ? COVER.pasture : c; }
  // (A line's points within the stretch, each piece of it by itself, a point every ten metres or so.)
  const pieces = (l: Point[]): Point[][] => { const out: Point[][] = []; let on: Point[] = []; for (const p of l) { if (p[0] > area.x0 && p[0] < area.x1 && p[1] > area.z0 && p[1] < area.z1) { const q = on[on.length - 1]; if (!q || Math.hypot(p[0] - q[0], p[1] - q[1]) > 10) on.push([Math.round(p[0]), Math.round(p[1])]); } else if (on.length) { out.push(on); on = []; } } if (on.length) out.push(on); return out.filter((p) => p.length > 1); };
  const mapRuns: MapRun[] = parts.map(({ id, slice }, k) => {
    const r = slice.run, broad = r.piste.map(([a, b]) => b - a), keep = r.points.map((_, i) => i).filter((i) => i % 3 === 0 || i === r.points.length - 1);
    return { id, step: r.step * 3, points: keep.map((i) => r.points[i]), heights: keep.map((i) => r.heights[i]), length: r.length, top: r.heights[0], foot: r.heights[r.heights.length - 1], mean: r.mean, steepest: r.steepest, crest: runs[k].run.crest, broad: [Math.min(...broad), Math.max(...broad)] };
  });
  const inside = ([x, z]: Point) => x > area.x0 && x < area.x1 && z > area.z0 && z < area.z1;
  const map = writeRunMap({
    world: 'ahr', worldName: 'The Ahr valley', regions: { sea: '', bay: '', upland: 'Ahrgebirge', range: 'Ahrgebirge' }, plan: { seed: 'ahr', hx: HALF, hz: HALF }, area,
    peaks: PEAKS.map(([name, a, b]) => { const [x, z] = placeOf(a, b); let y = 0; for (let e = -120; e <= 120; e += 8) for (let d = -120; d <= 120; d += 8) y = Math.max(y, country(x + d, z + e)); return { name, x, z, y }; }).filter((p) => inside([p.x, p.z])),
    towns: TOWNS.map(([name, a, b]) => { const [x, z] = placeOf(a, b); return { name, kind: 'village' as const, x, z, y: country(x, z) }; }).filter((p) => inside([p.x, p.z])),
    rivers: river.flatMap((r) => pieces(r.rings[0])).map((points) => ({ points, width: points.map(() => 16) })),
    ways: ways.filter((w) => /^(primary|secondary|tertiary|trunk|unclassified)$/.test(w.tags.highway ?? '') && !w.tags.tunnel).flatMap((w) => pieces(w.rings[0]).map((points) => ({ kind: w.tags.highway === 'unclassified' ? ('track' as const) : ('road' as const), points }))),
    field: f, sea: new Uint8Array(nx * nz), lake: new Float32Array(nx * nz), cover: what, squash: { above: 300, keep: 1 }, runs: mapRuns,
  });
  writeFileSync(`${OUT}/ahr-${sheet}.json`, map);
  said(`${OUT}/ahr-${sheet}.json: ${(map.length / 1e6).toFixed(2)} MB`);
}

// ----------------------------------------------------------------------------------------------------------- the hills beyond
/** The heights in the ring's pictures, by place: brought over to the survey's own along its edge, over eight hundred metres, so that the two meet. */
function ringOf(): (x: number, z: number) => number {
  const Z = 2 ** 13, held = new Map<string, Uint8Array>();
  for (const f of readdirSync(`${FROM}/ring`)) held.set(f.replace('.png', ''), pixels(readFileSync(`${FROM}/ring/${f}`)));
  // (The land's metres back to latitude and longitude: near enough by two straight lines each, set from the projection about the middle, and set right once.)
  const back = (x: number, z: number): Point => { let lat = 50.508, lon = 7.0255; for (let k = 0; k < 4; k++) { const [px, pz] = placeOf(lat, lon); lat += (pz - z) / 111230; lon += (x - px) / (111320 * Math.cos((lat * Math.PI) / 180)); } return [lat, lon]; };
  const one = (i: number, j: number) => { const p = held.get(`${i >> 8}_${j >> 8}`); if (!p) throw new Error(`the ring has no picture ${i >> 8}_${j >> 8}`); const k = ((j & 255) * 256 + (i & 255)) * 3; return p[k] * 256 + p[k + 1] + p[k + 2] / 256 - 32768; };
  const raw = (x: number, z: number) => { const [lat, lon] = back(x, z), u = ((lon + 180) / 360) * Z * 256 - 0.5, v = ((1 - Math.asinh(Math.tan((lat * Math.PI) / 180)) / Math.PI) / 2) * Z * 256 - 0.5, i = Math.floor(u), j = Math.floor(v), a = u - i, b = v - j; return (one(i, j) * (1 - a) + one(i + 1, j) * a) * (1 - b) + (one(i, j + 1) * (1 - a) + one(i + 1, j + 1) * a) * b; };
  return (x, z) => {
    const e = FAR, px = Math.max(-e, Math.min(e, x)), pz = Math.max(-e, Math.min(e, z)), d = Math.hypot(x - px, z - pz), y = raw(x, z);
    return d >= 800 ? y : y + (country(px, pz) - raw(px, pz)) * (1 - d / 800);
  };
}
/** A PNG's pixels, three bytes each: eight bits a colour, with or without a fourth. */
function pixels(b: Buffer): Uint8Array {
  let w = 0, hh = 0, c = 3;
  const data: Buffer[] = [];
  for (let p = 8; p < b.length;) { const l = b.readUInt32BE(p), kind = b.toString('latin1', p + 4, p + 8), d = b.subarray(p + 8, p + 8 + l); if (kind === 'IHDR') { w = d.readUInt32BE(0); hh = d.readUInt32BE(4); c = d[9] === 6 ? 4 : 3; if (d[8] !== 8 || (d[9] !== 2 && d[9] !== 6) || d[12]) throw new Error('a picture of another kind'); } if (kind === 'IDAT') data.push(d); p += 12 + l; }
  const r = inflateSync(Buffer.concat(data)), row = w * c, o = new Uint8Array(row * hh), out = new Uint8Array(w * hh * 3);
  for (let y = 0; y < hh; y++) for (let x = 0, f = r[y * (row + 1)]; x < row; x++) {
    const a = x >= c ? o[y * row + x - c] : 0, u = y ? o[(y - 1) * row + x] : 0, q = x >= c && y ? o[(y - 1) * row + x - c] : 0, k = a + u - q, A = Math.abs(k - a), B = Math.abs(k - u), C = Math.abs(k - q);
    o[y * row + x] = r[y * (row + 1) + 1 + x] + (f === 1 ? a : f === 2 ? u : f === 3 ? (a + u) >> 1 : f === 4 ? (A <= B && A <= C ? a : B <= C ? u : q) : 0);
  }
  for (let k = 0; k < w * hh; k++) for (let q = 0; q < 3; q++) out[k * 3 + q] = o[k * c + q];
  return out;
}
/** The hills beyond at eighty metres (`SkiSlice.wide`): nothing inside the land at sixteen, its own heights along its edge. */
function ring(far: Grid): Grid {
  const cell = 80, n = (2 * WIDE) / cell + 1, g: Grid = { x0: -WIDE, z0: -WIDE, cell, nx: n, nz: n, data: new Float32Array(n * n) };
  for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const x = -WIDE + i * cell, z = -WIDE + j * cell, m = Math.max(Math.abs(x), Math.abs(z)); g.data[j * n + i] = m < FAR ? NaN : m === FAR ? gridAt(far, x, z) : beyondAt(x, z); }
  return g;
}
