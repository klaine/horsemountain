/**
 * The Ahr's buildings (asked: "how could we best improve the buildings"): LVermGeoRP's 3D building models (LoD2, CityGML, dl-de/by-2-0), every
 * wall and every roof's side as surveyed, from `terrain/ahr/lod2/`. What they do not say is the game's guess: which are framed in timber, hung
 * with slate or plastered. And its ruins, which no register has as they stand, built up here on their plans in OpenStreetMap.
 */
import { readdirSync, readFileSync } from 'node:fs';
import { Rng } from '../../src/core/rng';
import { type Face, MODEL, type Model, WALLS } from '../../src/core/realModels';

type P3 = [number, number, number];
type Point = [number, number];
/** How far a roof stands out over its walls, and how far the walls go on down into the ground, for the snow's own height and a slope, metres. */
const OUT = 0.35, DOWN = 1.6;
const near = (a: P3, b: P3, e = 0.03) => Math.abs(a[0] - b[0]) < e && Math.abs(a[1] - b[1]) < e && Math.abs(a[2] - b[2]) < e;
/** Square to a flat piece, whatever its corners, by Newell's way; as long as twice its area. */
const normal = (p: P3[]): P3 => { const n: P3 = [0, 0, 0]; p.forEach((a, k) => { const b = p[(k + 1) % p.length]; n[0] += (a[1] - b[1]) * (a[2] + b[2]); n[1] += (a[2] - b[2]) * (a[0] + b[0]); n[2] += (a[0] - b[0]) * (a[1] + b[1]); }); return n; };
/** A ring with no corner twice and none that lies on the line between its neighbours. */
function plain(ring: P3[]): P3[] {
  let p = ring.filter((a, k) => !near(a, ring[(k + 1) % ring.length]));
  for (let again = true; again && p.length > 3;) {
    again = false;
    for (let k = 0; k < p.length; k++) {
      const a = p[(k + p.length - 1) % p.length], b = p[k], c = p[(k + 1) % p.length], u = b.map((v, i) => v - a[i]), w = c.map((v, i) => v - b[i]), x = Math.hypot(u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]);
      if (x < 0.02 * Math.hypot(...w.map((v, i) => v + u[i]))) { p = p.filter((_, i) => i !== k); again = true; break; }
    }
  }
  return p;
}
/** A roof's side drawn out past the walls along its open edges: every edge moved out, and the corners where the edges moved meet. */
function eaves(p: P3[], open: boolean[]): P3[] {
  const n = normal(p), l = Math.hypot(...n); if (!(n[1] > 0.25 * l)) return p;
  const out = n[1] > 0.995 * l ? 0 : n[1] < 0.5 * l ? OUT * 0.4 : OUT, turn = p.length;
  if (!out) return p;
  const line = p.map((a, k) => { const b = p[(k + 1) % turn], d = Math.hypot(b[0] - a[0], b[2] - a[2]) || 1, u = (b[0] - a[0]) / d, w = (b[2] - a[2]) / d, o = open[k] ? out : 0; return { u, w, x: a[0] - w * o, z: a[2] + u * o }; });
  return p.map((a, k) => {
    const e = line[(k + turn - 1) % turn], f = line[k], x = e.u * f.w - e.w * f.u;
    let q: Point = [f.x + (e.x - f.x) / 2, f.z + (e.z - f.z) / 2];
    if (Math.abs(x) > 0.08) { const t = ((f.x - e.x) * f.w - (f.z - e.z) * f.u) / x; q = [e.x + e.u * t, e.z + e.w * t]; } else q = [a[0] + (e.x === f.x ? 0 : -f.w * out), a[2] + f.u * out];
    const far = Math.hypot(q[0] - a[0], q[1] - a[2]); if (far > 3 * out) q = [a[0] + ((q[0] - a[0]) * 3 * out) / far, a[2] + ((q[1] - a[2]) * 3 * out) / far];
    if (!open[k] && !open[(k + turn - 1) % turn]) return a;
    return [q[0], a[1] - (n[0] * (q[0] - a[0]) + n[2] * (q[1] - a[2])) / n[1], q[1]];
  });
}
/** A body of its points, each kept once, and its faces. */
function body(faces: { roof: boolean; ring: P3[]; open?: boolean[] }[], o: { kind: number; walls: number; seed: number; floor: number }): Model {
  const points: P3[] = [], at = new Map<string, number>(); let x = 0, z = 0, n = 0;
  for (const f of faces) for (const p of f.ring) { x += p[0]; z += p[2]; n++; }
  x = Math.round(x / n); z = Math.round(z / n);
  const of = (p: P3) => { const q: P3 = [p[0] - x, p[1], p[2] - z], k = q.map((v) => Math.round(v * 100)).join(); return at.get(k) ?? (at.set(k, points.length), points.push(q) - 1); };
  const made: Face[] = faces.map((f) => ({ roof: f.roof, corners: f.ring.map(of), open: (f.open ?? []).reduce((m, v, k) => (v && k < 16 ? m | (1 << k) : m), 0) }));
  return { x, z, ...o, points, faces: made };
}

interface Around { from: string; east: number; north: number; half: number; drawn: (x: number, z: number) => number; clear: (x: number, z: number, r: number) => boolean; rng: Rng }
export function modelsIn(o: Around): { models: Model[]; left: number; buildings: number } {
  const models: Model[] = [], all: { b: string; id: string; fn: string }[] = []; let left = 0, buildings = 0;
  const seen = new Set<string>();
  for (const file of readdirSync(o.from).filter((f) => f.endsWith('.gml')).sort()) for (const b of readFileSync(`${o.from}/${file}`, 'utf8').match(/<bldg:Building [\s\S]*?<\/bldg:Building>/g) ?? []) {
    const id = /gml:id="([^"]+)"/.exec(b)![1]; if (seen.has(id)) continue; seen.add(id);
    all.push({ b, id, fn: /<bldg:function>([^<]*)/.exec(b)?.[1] ?? '' });
  }
  const place = (text: string): P3[] => { const v = text.trim().split(/\s+/).map(Number), r: P3[] = []; for (let k = 0; k + 2 < v.length; k += 3) r.push([v[k] - o.east, v[k + 2], o.north - v[k + 1]]); return r; };
  const surfaces = (s: string, what: string) => (s.match(new RegExp(`<bldg:${what} [\\s\\S]*?</bldg:${what}>`, 'g')) ?? []).flatMap((w) => [...w.matchAll(/<gml:posList[^>]*>([^<]+)/g)].map((m) => plain(place(m[1])))).filter((p) => p.length > 2);
  // (Where the old hearts of the villages are: about their churches.)
  const hearts: Point[] = [];
  for (const { b, fn } of all) if (/_304[13]$/.test(fn)) { const p = surfaces(b, 'GroundSurface')[0]?.[0]; if (p) hearts.push([p[0], p[2]]); }
  for (const { b, id, fn } of all) {
    const cut = b.indexOf('<bldg:consistsOfBuildingPart'), bodies = (cut < 0 ? [b] : [b.slice(0, cut), ...(b.match(/<bldg:BuildingPart [\s\S]*?<\/bldg:BuildingPart>/g) ?? [])]).map((s) => ({ roofs: surfaces(s, 'RoofSurface'), walls: surfaces(s, 'WallSurface'), ground: surfaces(s, 'GroundSurface') })).filter((s) => s.roofs.length && s.walls.length);
    const plan = bodies.flatMap((s) => s.ground); if (!plan.length) { left++; continue; }
    const area = plan.reduce((a, p) => a + Math.abs(normal(p)[1]) / 2, 0), xs = plan.flat().map((p) => p[0]), zs = plan.flat().map((p) => p[2]), x = (Math.min(...xs) + Math.max(...xs)) / 2, z = (Math.min(...zs) + Math.max(...zs)) / 2, round = Math.hypot(Math.max(...xs) - Math.min(...xs), Math.max(...zs) - Math.min(...zs)) / 2;
    if (area < 9 || Math.max(Math.abs(x), Math.abs(z)) > o.half - 40 || !o.clear(x, z, round)) { left++; continue; }
    buildings++;
    const r = o.rng.fork(id), heart = Math.min(...hearts.map(([a, c]) => Math.hypot(a - x, c - z))), tops = Math.max(...bodies.flatMap((s) => s.roofs).flat().map((p) => p[1])), low = Math.min(...plan.flat().map((p) => p[1]));
    const kind = /_304[0-9]$/.test(fn) && area > 20 ? MODEL.church : /_(2463|2523|2513|1610|272\d|2728)$/.test(fn) || area < 42 || tops - low < 3.4 ? MODEL.shed : /_(2000|3\d\d\d)$/.test(fn) ? (area > 260 ? MODEL.hall : heart < 260 ? MODEL.home : MODEL.shed) : MODEL.home;
    const old = heart < 130 ? 0.5 : heart < 260 ? 0.24 : 0.03, c = r.next();
    const walls = area < 110 && tops - low > 10 && kind !== MODEL.home && kind !== MODEL.church ? WALLS.stone : kind === MODEL.church ? WALLS.plaster : kind !== MODEL.home ? (kind === MODEL.shed && heart < 260 && c < 0.25 ? WALLS.stone : WALLS.plaster) : area < 330 && c < old ? WALLS.timber : c > 0.9 ? WALLS.slate : c > 0.84 && heart < 300 ? WALLS.stone : WALLS.plaster, seed = Math.floor(r.next() * 65536);
    // (An edge of a roof lies open where no other roof of the same building has it too.)
    const key = (p: P3) => p.map((v) => Math.round(v * 20)).join(), edges = new Map<string, number>();
    const edge = (a: P3, c2: P3) => [key(a), key(c2)].sort().join('|');
    for (const s of bodies) for (const p of s.roofs) p.forEach((a, k) => { const e = edge(a, p[(k + 1) % p.length]); edges.set(e, (edges.get(e) ?? 0) + 1); });
    for (const s of bodies) {
      const base = s.ground.length ? Math.min(...s.ground.flat().map((p) => p[1])) : low, under = (s.ground.length ? s.ground : plan).flat(), stands = under.map((p) => o.drawn(p[0], p[2])), mean = stands.reduce((a, v) => a + v, 0) / stands.length, least = Math.min(...stands), floor = Math.max(base, mean - 0.3);
      // (A wall's foot is brought down under the snow as it is drawn, wherever that lies lower than the survey's own ground.)
      const sunk = (p: P3): P3 => (p[1] < base + 0.06 ? [p[0], Math.min(p[1], least) - DOWN, p[2]] : p);
      models.push(body([
        ...s.walls.filter((p) => Math.hypot(...normal(p)) > 0.3).map((p) => ({ roof: false, ring: p.map(sunk) })),
        ...s.roofs.map((p) => { const n = normal(p), ring = n[1] < 0 ? [...p].reverse() : p, open = ring.map((a, k) => edges.get(edge(a, ring[(k + 1) % ring.length])) === 1); return { roof: true, ring: eaves(ring, open), open }; }),
      ], { kind, walls, seed, floor }));
    }
  }
  return { models, left, buildings };
}

/** A length of broken wall along a line, in pieces each as high as the weather has left it. */
export function brokenWall(line: Point[], ground: (x: number, z: number) => number, rng: Rng, o: { thick: number; least: number; most: number; gaps: number }): Model[] {
  const out: Model[] = []; let high = rng.range(o.least, o.most);
  for (let k = 1; k < line.length; k++) {
    const [ax, az] = line[k - 1], [bx, bz] = line[k], long = Math.hypot(bx - ax, bz - az), n = Math.max(1, Math.round(long / 2.6)), ux = (bx - ax) / long, uz = (bz - az) / long;
    if (!(long > 0.5)) continue;
    for (let q = 0; q < n; q++) {
      const next = Math.max(o.least, Math.min(o.most, high + rng.range(-1.7, 1.7)));
      if (rng.chance(o.gaps)) { high = o.least; continue; }
      const a = (q / n) * long - (q ? 0 : o.thick / 2), b = ((q + 1) / n) * long + (q === n - 1 ? o.thick / 2 : 0), at = (s: number, side: number, y: number): P3 => [ax + ux * s - uz * side, y, az + uz * s + ux * side], t = o.thick / 2;
      const ga = ground(ax + ux * a, az + uz * a), gb = ground(ax + ux * b, az + uz * b), foot = Math.min(ga, gb) - 2.5, ya = ga + high, yb = gb + next;
      const c = [at(a, t, foot), at(b, t, foot), at(b, -t, foot), at(a, -t, foot)], d = [at(a, t, ya), at(b, t, yb), at(b, -t, yb), at(a, -t, ya)];
      out.push(body([...[0, 1, 2, 3].map((i) => ({ roof: false, ring: [c[i], c[(i + 1) % 4], d[(i + 1) % 4], d[i]] })), { roof: true, ring: d, open: [false, false, false, false] }], { kind: MODEL.ruin, walls: WALLS.stone, seed: 30000, floor: Math.min(ga, gb) }));
      high = next;
    }
  }
  return out;
}
