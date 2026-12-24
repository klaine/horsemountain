/**
 * A surveyed land's glaciers, fields and buildings (`src/core/realGround.ts`), from open sources (Senja's are its own, `senja/tools/senja.ts`);
 * Lyngen's, as fetched into `terrain/lyngen/` (`readIce`, `readFields`, `readHouses`):
 *  - `ice/bre-9.json`, the glaciers' outlines: NVE's glacier atlas (NLOD), taken from satellite in 2018 and 2019;
 *  - `fields/ar50.json`, the farmed land: NIBIO's AR50 (NLOD), drawn for 1:20 000 and coarser, tilled (24) apart from grazed (25);
 *  - `houses/bygning.gml`, the buildings: Kartverket's Matrikkelen Bygningspunkt (CC BY 4.0), each a point and what it is used for.
 * Where a glacier is broken up no source says: it is worked out here from the land's form. Nor is a building's size, its height or which way
 * it stands told: they are made up here, by what it is, by the road it stands on, and so that none stands in another.
 */
import { readFileSync } from 'node:fs';
import { Rng } from '../../src/core/rng';
import { HOUSE, type House, ICE_ABOVE, type RealGround, TILLED } from '../../src/core/realGround';
import type { RoadLine } from './roads';

type Height = (x: number, z: number) => number;
type Ring = [number, number][];
interface Shape { rings: Ring[]; box: [number, number, number, number] }
const shapeOf = (rings: Ring[]): Shape => { const x = rings.flat().map((p) => p[0]), z = rings.flat().map((p) => p[1]), least = (v: number[]) => v.reduce((a, b) => Math.min(a, b)), most = (v: number[]) => v.reduce((a, b) => Math.max(a, b)); return { rings, box: [least(x), least(z), most(x), most(z)] }; };
const within = (s: Shape, x: number, z: number) => {
  if (x < s.box[0] || z < s.box[1] || x > s.box[2] || z > s.box[3]) return false;
  let on = false;
  for (const r of s.rings) for (let i = 0, j = r.length - 1; i < r.length; j = i++) { const [a, b] = r[i], [p, q] = r[j]; if (b > z !== q > z && x < ((p - a) * (z - b)) / (q - b) + a) on = !on; }
  return on;
};
const off = (x: number, z: number, [a, b]: [number, number], [p, q]: [number, number]) => { const ux = p - a, uz = q - b, t = Math.max(0, Math.min(1, ((x - a) * ux + (z - b) * uz) / (ux * ux + uz * uz || 1))); return Math.hypot(x - a - ux * t, z - b - uz * t); };
const smooth = (a: number, b: number, v: number) => { const t = Math.max(0, Math.min(1, (v - a) / (b - a))); return t * t * (3 - 2 * t); };
const areaOf = (r: Ring) => Math.abs(r.reduce((n, [a, b], k) => { const [p, q] = r[(k + 1) % r.length]; return n + a * q - p * b; }, 0)) / 2;

/** A glacier's outline and a field's, in metres from the land's middle; a field tilled or grazed. */
export type Ice = Ring[];
export interface Field { id: string | number; tilled: boolean; rings: Ring[] }
export function readIce(folder: string, [east, north]: [number, number]): Ice[] {
  return (JSON.parse(readFileSync(`${folder}/ice/bre-9.json`, 'utf8')).features as { geometry: { rings: number[][][] } }[]).map((f) => f.geometry.rings.map((r) => r.map((p) => [p[0] - east, north - p[1]] as [number, number])));
}
export function readFields(file: string, [east, north]: [number, number]): Field[] {
  return (JSON.parse(readFileSync(file, 'utf8')) as { id: string | number; farm: number; rings: number[][] }[]).map((f) => ({ id: f.id, tilled: f.farm !== 25, rings: f.rings.map((r) => Array.from({ length: r.length / 2 }, (_, k) => [r[2 * k] - east, north - r[2 * k + 1]] as [number, number])) }));
}

export function groundOf(fields: Field[], glaciers: Ice[], box: { x0: number; z0: number; cell: number; nx: number; nz: number }, height: Height): { ground: RealGround; glaciers: number; ice: number; broken: number; fields: number; farmed: number; field: (x: number, z: number) => boolean } {
  const ice = glaciers.map(shapeOf);
  const farm = fields.map((f) => ({ ...shapeOf(f.rings), id: f.id, tilled: f.tilled }));
  const { x0, z0, cell, nx, nz } = box, n = nx * nz, sd = new Float32Array(n).fill(-1e9), kind = new Uint8Array(n), REACH = 63;
  let whole = 0, brokenUp = 0;
  /** A shape laid onto the lattice, each point as far inside its edge, or outside, as it is; `told` where it is further in than any before. */
  const lay = (s: Shape, real: (a: [number, number], b: [number, number]) => boolean, told: (k: number, x: number, z: number) => void) => {
    const i0 = Math.max(0, Math.floor((s.box[0] - REACH - x0) / cell)), i1 = Math.min(nx - 1, Math.ceil((s.box[2] + REACH - x0) / cell)), j0 = Math.max(0, Math.floor((s.box[1] - REACH - z0) / cell)), j1 = Math.min(nz - 1, Math.ceil((s.box[3] + REACH - z0) / cell));
    if (i1 < i0 || j1 < j0) return;
    const w = i1 - i0 + 1, d = new Float32Array(w * (j1 - j0 + 1)).fill(REACH);
    for (const r of s.rings) for (let k = 0; k < r.length; k++) {
      const a = r[k], b = r[(k + 1) % r.length];
      if (!real(a, b)) continue;
      for (let j = Math.max(j0, Math.floor((Math.min(a[1], b[1]) - REACH - z0) / cell)); j <= Math.min(j1, Math.ceil((Math.max(a[1], b[1]) + REACH - z0) / cell)); j++) for (let i = Math.max(i0, Math.floor((Math.min(a[0], b[0]) - REACH - x0) / cell)); i <= Math.min(i1, Math.ceil((Math.max(a[0], b[0]) + REACH - x0) / cell)); i++) {
        const q = (j - j0) * w + i - i0; d[q] = Math.min(d[q], off(x0 + i * cell, z0 + j * cell, a, b));
      }
    }
    for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
      const x = x0 + i * cell, z = z0 + j * cell, q = d[(j - j0) * w + i - i0], v = within(s, x, z) ? q : -q, k = j * nx + i;
      if (v > -REACH && v > sd[k]) { sd[k] = v; told(k, x, z); }
    }
  };
  // (Two glaciers that lie against one another are one ice: the edge between them is none.)
  const iceAt = (x: number, z: number) => ice.some((s) => within(s, x, z));
  for (const s of ice) {
    const area = s.rings.reduce((m, r) => Math.max(m, areaOf(r)), 0) / 1e6, big = smooth(0.08, 0.5, area);
    let lo = 1e9, hi = -1e9;
    for (const r of s.rings) for (const p of r) { const y = height(...p); if (y === y) { lo = Math.min(lo, y); hi = Math.max(hi, y); } }
    if (lo < ICE_ABOVE) throw new Error(`a glacier down to ${lo.toFixed(0)} m`);
    lay(s, (a, b) => { const l = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1, mx = (a[0] + b[0]) / 2, mz = (a[1] + b[1]) / 2, ox = ((b[1] - a[1]) / l) * 3, oz = (-(b[0] - a[0]) / l) * 3; return !(iceAt(mx + ox, mz + oz) && iceAt(mx - ox, mz - oz)); }, (k, x, z) => {
      // Broken where it is drawn over a brow, or falls steeply (not where it is too steep to be more than snow on a wall); and along its foot, where the ice comes out of the snow.
      const y = height(x, z), r = 24, slope = Math.atan(Math.hypot(height(x + r, z) - height(x - r, z), height(x, z + r) - height(x, z - r)) / (2 * r)) * 57.3;
      const brow = y - (height(x + 40, z) + height(x - 40, z) + height(x, z + 40) + height(x, z - 40)) / 4;
      const fall = Math.max(smooth(12, 20, slope) * smooth(0.5, 2.2, brow), 0.75 * smooth(21, 29, slope)) * (1 - smooth(36, 44, slope)), foot = smooth(0.13, 0.03, (y - lo) / Math.max(60, hi - lo)) * 0.7;
      kind[k] = Math.round(255 * big * Math.max(fall, foot)) || 0;
    });
  }
  for (let k = 0; k < n; k++) if (sd[k] > 0) { whole++; brokenUp += kind[k] / 255; }
  let farmed = 0;
  for (const s of farm) {
    const tone = new Rng('fields').fork(`${s.id}`).next();
    lay(s, () => true, (k, x, z) => { if (height(x, z) > ICE_ABOVE - 40) { sd[k] = -1e9; return; } kind[k] = s.tilled ? TILLED + Math.floor(tone * 127) : Math.floor(tone * 110); });
    farmed += areaOf(s.rings[0]) / 1e6;
  }
  const edge = new Uint8Array(n);
  for (let k = 0; k < n; k++) { if (sd[k] > -REACH) edge[k] = Math.max(1, Math.min(255, Math.round(128 + 2 * sd[k]))); else kind[k] = 0; }
  return { ground: { x0, z0, cell, nx, nz, edge, kind }, glaciers: ice.length, ice: (whole * cell * cell) / 1e6, broken: whole ? brokenUp / whole : 0, fields: farm.length, farmed, field: (x, z) => farm.some((s) => within(s, x, z)) };
}

/** By what a building is used for (the register's three figures): how it is drawn, and its length, breadth and height to the eaves, metres. */
function madeAs(use: string): [number, number, number, number] {
  const n = Number(use), t = Math.floor(n / 10);
  if (n === 671 || n === 672) return [HOUSE.church, 21, 9.5, 6];
  if (t === 11) return [HOUSE.home, 11, 8, 4.4];
  if (t === 12) return [HOUSE.home, 14, 8.5, 4.8];
  if (t === 13) return [HOUSE.home, 24, 8.5, 5];
  if (t === 14 || t === 15) return [HOUSE.hall, 26, 12, 7.5];
  if (t === 16) return [HOUSE.cabin, 8.5, 6.5, 2.6];
  if (t === 17) return [HOUSE.cabin, 6, 4.8, 2.3];
  if (n === 183) return [HOUSE.shed, 8.5, 5.2, 2.5];
  if (t === 18) return [HOUSE.shed, 7, 5.8, 2.5];
  if (t === 19) return [HOUSE.shed, 5, 4, 2.2];
  if (n === 241) return [HOUSE.barn, 23, 10.5, 5];
  if (t === 24) return [HOUSE.shed, 10, 7, 3.2];
  if (t < 24) return [HOUSE.hall, 24, 13, 5.5];
  if (t < 40) return [HOUSE.hall, 24, 14, 5];
  if (t < 60) return [HOUSE.hall, 20, 11, 5.6];
  if (n < 900) return [HOUSE.hall, 34, 15, 5.6];
  return [HOUSE.shed, 7, 5.5, 2.6];
}
/** Paints (`PAINTS` in `slopeHouses.ts`): white, red, ochre, grey blue, dark stain, weathered grey, grey green. */
const PAINTED: Record<number, number[]> = { [HOUSE.home]: [0, 0, 0, 0, 1, 1, 2, 2, 3, 4, 6], [HOUSE.shed]: [1, 1, 1, 5, 5, 0, 4], [HOUSE.cabin]: [4, 4, 4, 5, 1, 6], [HOUSE.barn]: [1, 1, 1, 1, 0, 5], [HOUSE.hall]: [0, 0, 3, 5, 6, 2], [HOUSE.church]: [0], [HOUSE.bales]: [0] };

/**
 * A building as its source has it, in metres from the land's middle: what it is used for, by the register's figures (`use`), or as it is drawn
 * (`kind`), and where the source has its outline, how long and broad it is and which way it lies; a boathouse lies end on to the water.
 */
export interface Building { id: string; x: number; z: number; use?: string; kind?: number; boat?: boolean; long?: number; broad?: number; way?: number; /** Allowed, and not built yet; or with no place told. */ status?: string }
export function readHouses(folder: string, [east, north]: [number, number]): Building[] {
  return readFileSync(`${folder}/houses/bygning.gml`, 'utf8').split('<wfs:member>').slice(1).map((m) => {
    const at = /<gml:pos>([\d.]+) ([\d.]+)/.exec(m), use = /bygningstype>(\d+)/.exec(m)?.[1] ?? '999';
    return { id: /bygningsnummer>(\d+)/.exec(m)?.[1] ?? '0', x: at ? Number(at[1]) - east : NaN, z: at ? north - Number(at[2]) : NaN, use, boat: use === '183', status: /bygningsstatus>(\w+)/.exec(m)?.[1] ?? '' };
  });
}
/** The usual measures of each kind, where its use is not told: its height to the eaves is always made up. */
const USUAL: Record<number, [number, number, number]> = { [HOUSE.home]: [11, 8, 4.4], [HOUSE.shed]: [7, 5.5, 2.5], [HOUSE.cabin]: [8.5, 6.5, 2.6], [HOUSE.barn]: [23, 10.5, 5], [HOUSE.hall]: [24, 13, 5.5], [HOUSE.church]: [21, 9.5, 6] };

export function housesOf(asked: Building[], height: Height, roads: RoadLine[], keepOff: (x: number, z: number, r: number) => boolean, field: (x: number, z: number) => boolean): { houses: House[]; read: number; left: Record<string, number> } {
  const left: Record<string, number> = {}, gone = (why: string) => { left[why] = (left[why] ?? 0) + 1; };
  const CELL = 64, key = (x: number, z: number) => `${Math.floor(x / CELL)},${Math.floor(z / CELL)}`;
  // The roads by squares, each piece of each, for the nearest to a house.
  const by = new Map<string, { a: [number, number]; b: [number, number]; half: number }[]>();
  for (const r of roads) if (!r.tunnel && r.kind !== 'T') for (let k = 1; k < r.points.length; k++) {
    const a: [number, number] = [r.points[k - 1][0], r.points[k - 1][1]], b: [number, number] = [r.points[k][0], r.points[k][1]], piece = { a, b, half: r.width / 2 }, m = Math.max(1, Math.ceil(Math.hypot(b[0] - a[0], b[1] - a[1]) / 30)), seen = new Set<string>();
    for (let t = 0; t <= m; t++) { const c = key(a[0] + ((b[0] - a[0]) * t) / m, a[1] + ((b[1] - a[1]) * t) / m); if (!seen.has(c)) { seen.add(c); by.set(c, [...(by.get(c) ?? []), piece]); } }
  }
  const about = <T,>(m: Map<string, T[]>, x: number, z: number, r: number) => { const out: T[] = []; for (let j = Math.floor((z - r) / CELL); j <= Math.floor((z + r) / CELL); j++) for (let i = Math.floor((x - r) / CELL); i <= Math.floor((x + r) / CELL); i++) out.push(...(m.get(`${i},${j}`) ?? [])); return out; };
  const placed = new Map<string, House[]>(), houses: House[] = [];
  const corners = (h: House, grow = 0) => { const c = Math.cos(h.way), s = Math.sin(h.way), l = h.long / 2 + grow, b = h.broad / 2 + grow; return ([[l, b], [l, -b], [-l, -b], [-l, b]] as const).map(([u, v]) => [h.x + u * c - v * s, h.z + u * s + v * c] as [number, number]); };
  /** Whether two stand in one another, or nearer than a metre and a half: no line between them, square to a side of either. */
  const clash = (p: House, q: House) => {
    const a = corners(p, 0.75), b = corners(q, 0.75);
    for (const w of [p.way, p.way + Math.PI / 2, q.way, q.way + Math.PI / 2]) { const c = Math.cos(w), s = Math.sin(w), on = (l: [number, number][]) => l.map(([x, z]) => x * c + z * s), A = on(a), B = on(b); if (Math.max(...A) < Math.min(...B) || Math.max(...B) < Math.min(...A)) return false; }
    return true;
  };
  const put = (h: House) => { houses.push(h); const k = key(h.x, h.z); placed.set(k, [...(placed.get(k) ?? []), h]); };
  const stands = (h: House) => !about(placed, h.x, h.z, 45).some((q) => clash(h, q)) && !about(by, h.x, h.z, 40).some((p) => [[h.x, h.z] as [number, number], ...corners(h)].some(([x, z]) => off(x, z, p.a, p.b) < p.half + 1));
  const jobs: { h: House; rng: Rng }[] = [];
  for (const o of asked) {
    // (Allowed to be begun, `IG`, is not yet built.)
    if (o.x !== o.x || o.status === 'IG') { gone(o.x === o.x ? 'not built yet' : 'no place'); continue; }
    const rng = new Rng('houses').fork(o.id), { x, z } = o, y = height(x, z);
    if (!(y > 0.8)) { gone('off the land or in the sea'); continue; }
    if (keepOff(x, z, 22)) { gone('on the piste'); continue; }
    const [kind, long, broad, tall] = o.kind === undefined ? madeAs(o.use ?? '999') : [o.kind, ...USUAL[o.kind]], told = o.long !== undefined && o.broad !== undefined, size = rng.range(0.86, 1.16);
    // Which way: along the road it stands by, or now and then end on to it; else along the hillside; a boathouse end on to the water.
    const near = about(by, x, z, 90).map((p) => ({ p, d: off(x, z, p.a, p.b) })).sort((a, b) => a.d - b.d)[0], gx = height(x + 10, z) - height(x - 10, z), gz = height(x, z + 10) - height(x, z - 10);
    const level = Math.atan2(gx, -gz), way = o.way !== undefined ? o.way : o.boat && y < 12 ? level + Math.PI / 2 : near && near.d < 90 ? Math.atan2(near.p.b[1] - near.p.a[1], near.p.b[0] - near.p.a[0]) + (rng.next() < 0.24 ? Math.PI / 2 : 0) : level + rng.range(-0.15, 0.15);
    const paints = PAINTED[kind];
    // (Told: as it is, but no longer nor broader than the file has room for, and its ridge along it.)
    const stout = rng.range(0.92, 1.08);
    jobs.push({ rng, h: { x, z, y, way, long: told ? Math.min(60, Math.max(3, o.long!)) : long * size, broad: told ? Math.min(30, Math.max(2.4, o.broad!)) : broad * stout * Math.sqrt(size), tall: tall * rng.range(0.92, 1.1), kind, paint: paints[Math.floor(rng.next() * paints.length)] } });
  }
  // The largest first, each where the register has it: turned as its neighbours are or made smaller until it stands clear of them, moved aside a little; else left out.
  jobs.sort((a, b) => b.h.long * b.h.broad - a.h.long * a.h.broad || a.h.x - b.h.x || a.h.z - b.h.z);
  for (const { h, rng } of jobs) {
    let done: House | null = null;
    for (const [shrink, move] of [[1, 0], [0.88, 0], [0.88, 3], [0.76, 3], [0.7, 6]] as const) {
      const turns = move ? 8 : 1, from = rng.range(0, 6.28);
      for (let t = 0; t < turns && !done; t++) for (const turn of [0, Math.PI / 2]) {
        const a = from + (t / turns) * 6.283, c: House = { ...h, x: h.x + Math.cos(a) * move, z: h.z + Math.sin(a) * move, way: h.way + turn, long: h.long * shrink, broad: h.broad * shrink };
        if (stands(c)) { done = c; break; }
      }
      if (done) break;
    }
    if (!done) { gone('no room'); continue; }
    // (Its floor just over the mean of the ground at its corners: its foundation, drawn, goes down as far as the ground falls away.)
    const ys = corners(done).map(([x, z]) => height(x, z));
    if (ys.some((y) => !(y > 0.3))) { gone('off the land or in the sea'); continue; }
    done.y = (Math.max(...ys) + ys.reduce((a, b) => a + b) / 4) / 2 + 0.25;
    put(done);
    // By some of the barns, wrapped bales in a row at the edge of its field.
    if (done.kind === HOUSE.barn && rng.next() < 0.5) for (let t = 0; t < 14; t++) {
      const a = rng.range(0, 6.28), r = rng.range(18, 60), x = done.x + Math.cos(a) * r, z = done.z + Math.sin(a) * r, y = height(x, z), b: House = { x, z, y, way: done.way, long: 1.35 * Math.ceil(rng.range(3, 9)), broad: 1.3, tall: 1.25, kind: HOUSE.bales, paint: 0 };
      if (!field(x, z) || Math.abs(height(x + 5, z) - y) > 0.5 || Math.abs(height(x, z + 5) - y) > 0.5 || !stands(b)) continue;
      put(b); break;
    }
  }
  return { houses, read: asked.length, left };
}
