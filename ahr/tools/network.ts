/**
 * The Ahr valley's roads, its railway and its river (asked: "Lay the real roads, the railway and a visible Ahr"), from OpenStreetMap
 * (© OpenStreetMap contributors, ODbL), as the game's road file has them (`lyngen/tools/roads.ts`). The map gives lines on the flat only:
 * their heights are the survey's ground under them, but for a bridge, straight from one end's ground to the other's, and a tunnel, straight
 * from mouth to mouth.
 */
import { grounded, joined, type RoadLine, thinned } from '../../lyngen/tools/roads';

type Point = [number, number];
type Point3 = [number, number, number];
interface Way { tags: Record<string, string>; rings: Point[][] }
type Height = (x: number, z: number) => number;

/** What each kind of way is in the game: its rank there, whether its asphalt is kept bare, and how broad it is where the map does not say. What is not here is not laid. */
const KINDS: Record<string, [kind: string, paved: boolean, width: number]> = {
  primary: ['F', true, 6.5], secondary: ['K', true, 6], tertiary: ['K', true, 5.5], unclassified: ['P', false, 4.2], residential: ['P', false, 4.5], living_street: ['P', false, 4], service: ['P', false, 3.2], track: ['S', false, 2.8],
};
/** The railway: how steep it is at the most, and over how far it is evened after; over how far two of its lines come to one height where they meet, and a road to its height where it crosses it. */
const RAIL = { steep: 0.018, even: 45, meet: 160, cross: 45 };
/** The long ways on foot, known by their names. */
const ON_FOOT = /Rotweinwanderweg|Ahrsteig/i;

const run = (p: readonly (readonly number[])[]) => { const on = [0]; for (let k = 1; k < p.length; k++) on.push(on[k - 1] + Math.hypot(p[k][0] - p[k - 1][0], p[k][1] - p[k - 1][1])); return on; };

export function networkOf(ways: Way[], height: Height, far: number): RoadLine[] {
  const pieces: RoadLine[] = [], onRoad = new Set<string>(), key = (x: number, z: number) => `${Math.floor(x / 5)},${Math.floor(z / 5)}`;
  const flat = (p: Point[]): Point3[] => p.map(([x, z]) => [x, z, 0]);
  /** Which stretches are on a bridge (1) or in a tunnel (2), by their two ends. */
  const spans = new Map<string, number>(), spot = (p: readonly number[]) => `${Math.round(p[0] * 20)},${Math.round(p[1] * 20)}`, between = (a: readonly number[], b: readonly number[]) => [spot(a), spot(b)].sort().join(' ');
  for (const { tags: t, rings } of ways) {
    const rail = t.railway === 'rail', known = rail ? (['R', false, 3] as const) : KINDS[t.highway ?? ''];
    // (Not the ways into yards and between parked cars, nor tracks the map has as no more than two ruts in the grass.)
    if (!known || rings[0].length < 2 || /^(parking_aisle|driveway|drive-through)$/.test(rail ? '' : t.service ?? '') || t.tracktype === 'grade5' || t.area === 'yes') continue;
    const bridge = !!t.bridge && t.bridge !== 'no', tunnel = !!t.tunnel && t.tunnel !== 'no' && t.tunnel !== 'building_passage', width = Number.parseFloat(t.width ?? ''), points = flat(rings[0]);
    if (bridge || tunnel) for (let k = 1; k < points.length; k++) spans.set(between(points[k - 1], points[k]), tunnel ? 2 : 1);
    // (A bridge as broad as the road that goes over it usually is, so that the two are one line here.)
    // (A village's streets are paved unless the map says of what else: left as packed snow, white on white, the villages looked to have none. Of a way to
    // somebody's door or through the vines, only where it says so.)
    const made = /^(asphalt|paved|sett|paving_stones|concrete|cobblestone)/.test(t.surface ?? ''), street = /^(residential|living_street|unclassified)$/.test(t.highway ?? '');
    pieces.push({ kind: known[0], paved: known[1] || !rail && (made && t.highway !== 'track' || street && !t.surface), bridge: false, width: !rail && !bridge && !tunnel && width > 2.4 && width < 10 ? width : known[2], points });
  }
  const inside = (p: readonly number[]) => Math.max(Math.abs(p[0]), Math.abs(p[1])) < far - 14, lines: RoadLine[] = [];
  interface High { l: RoadLine; P: Point3[]; how: number[]; on: number[] }
  const highs: High[] = [];
  /** A line with its heights: the ground's under it, straight on from there across whatever is a bridge or a tunnel, all evened along it; and in pieces, by which it is. */
  const heighted = (l: RoadLine): void => {
    const P: Point3[] = [], how: number[] = [];
    l.points.forEach((p, k) => {
      if (k) { const a = l.points[k - 1], n = Math.max(1, Math.ceil(Math.hypot(p[0] - a[0], p[1] - a[1]) / 5)), h = spans.get(between(a, p)) ?? 0; for (let i = 1; i <= n; i++) { P.push([a[0] + ((p[0] - a[0]) * i) / n, a[1] + ((p[1] - a[1]) * i) / n, 0]); how.push(h); } } else P.push([p[0], p[1], 0]);
    });
    const on = run(P), n = P.length, reach = l.kind === 'R' ? 70 : 22, raw = P.map(([x, z]) => height(x, z));
    if (how.some((h) => h)) {
      // (By a bridge's end the ground falls away under it, and by a tunnel's mouth it is the hill's over it: neither is the road's.)
      const edges = how.flatMap((h, k) => (k && h !== how[k - 1] ? [{ at: on[k], off: Math.max(h, how[k - 1]) > 1 ? (l.kind === 'R' ? 26 : 7) : 4 }] : []));
      const own = P.map((_, k) => !(how[k - 1] || how[k]) && edges.every((e) => Math.abs(e.at - on[k]) >= e.off));
      // (One that begins or ends on a bridge, where roads meet: by the highest ground about that end.)
      for (const [k, q] of [[0, 0], [n - 1, n - 2]]) if (!own[k] && how[q]) { raw[k] = Math[how[q] === 1 ? 'max' : 'min'](...[[0, 0], [5, 0], [-5, 0], [0, 5], [0, -5]].map(([a, b]) => height(P[k][0] + a, P[k][1] + b))); own[k] = true; }
      for (let k = 0, last = -1; k < n; k++) if (own[k]) { if (last < k - 1) for (let i = last + 1; i < k; i++) raw[i] = last < 0 ? raw[k] : raw[last] + ((raw[k] - raw[last]) * (on[i] - on[last])) / (on[k] - on[last]); last = k; } else if (k === n - 1) for (let i = last + 1; i < n; i++) if (last >= 0) raw[i] = raw[last];
    }
    P.forEach((p, k) => { let sum = 0, all = 0; for (const d of [-1, 1]) for (let i = d < 0 ? k : k + 1; i >= 0 && i < n && Math.abs(on[i] - on[k]) < reach; i += d) { const w = 1 - Math.abs(on[i] - on[k]) / reach; sum += raw[i] * w; all += w; } p[2] = sum / all; });
    if (l.kind === 'R') eased(P, on);
    highs.push({ l, P, how, on });
  };
  /** The railway's heights, no steeper than `RAIL.steep`: midway between the lowest line over them and the highest under them that are not, which cuts what stands up and fills what dips. */
  const eased = (P: Point3[], on: number[]) => {
    const over = P.map((p) => p[2]), under = over.slice(), n = P.length;
    for (const [from, d] of [[1, -1], [n - 2, 1]]) for (let k = from; k >= 0 && k < n; k -= d) { const by = RAIL.steep * Math.abs(on[k] - on[k + d]); over[k] = Math.min(over[k], over[k + d] + by); under[k] = Math.max(under[k], under[k + d] - by); }
    const mid = over.map((y, k) => (y + under[k]) / 2);
    P.forEach((p, k) => { let sum = 0, all = 0; for (const d of [-1, 1]) for (let i = d < 0 ? k : k + 1; i >= 0 && i < n && Math.abs(on[i] - on[k]) < RAIL.even; i += d) { const w = 1 - Math.abs(on[i] - on[k]) / RAIL.even; sum += mid[i] * w; all += w; } p[2] = sum / all; });
  };
  /** The railway's lines brought to one height where they meet, each worked out by itself until here; and the roads to its height where they cross it on the level. */
  const met = () => {
    const rails = highs.filter((h) => h.l.kind === 'R'), ends = new Map<string, { h: High; last: boolean }[]>();
    for (const h of rails) for (const last of [false, true]) { const p = h.P[last ? h.P.length - 1 : 0], k = `${Math.round(p[0])},${Math.round(p[1])}`; ends.set(k, [...(ends.get(k) ?? []), { h, last }]); }
    for (const at of ends.values()) {
      const y = at.reduce((s, { h, last }) => s + h.P[last ? h.P.length - 1 : 0][2], 0) / at.length;
      for (const { h, last } of at) { const n = h.P.length, far = h.on[n - 1], by = y - h.P[last ? n - 1 : 0][2], reach = Math.min(RAIL.meet, far); h.P.forEach((p, k) => { const s = last ? far - h.on[k] : h.on[k]; if (s < reach) p[2] += by * (1 - s / reach); }); }
    }
    for (const h of highs) if (h.l.kind !== 'R') for (const r of rails) for (let i = 1; i < r.P.length; i++) if (!r.how[i - 1]) {
      const a = r.P[i - 1], b = r.P[i], rx = b[0] - a[0], rz = b[1] - a[1];
      for (let k = 1; k < h.P.length; k++) if (!h.how[k - 1] && Math.abs(h.P[k][0] - a[0]) < 20 && Math.abs(h.P[k][1] - a[1]) < 20) {
        const c = h.P[k - 1], d = h.P[k], dx = d[0] - c[0], dz = d[1] - c[1], x = rx * dz - rz * dx;
        if (Math.abs(x) < 1e-6) continue;
        const t = ((c[0] - a[0]) * dz - (c[1] - a[1]) * dx) / x, u = ((c[0] - a[0]) * rz - (c[1] - a[1]) * rx) / x;
        if (t < 0 || t >= 1 || u < 0 || u >= 1) continue;
        const at = h.on[k - 1] + (h.on[k] - h.on[k - 1]) * u, by = a[2] + (b[2] - a[2]) * t - c[2] - (d[2] - c[2]) * u;
        h.P.forEach((p, j) => { const s = Math.abs(h.on[j] - at); if (s < RAIL.cross) p[2] += by * Math.min(1, (RAIL.cross - s) / (RAIL.cross - 6)); });
      }
    }
  };
  for (const l of joined(pieces)) {
    let part: Point3[] = [];
    const done = () => { if (part.length > 1) heighted({ ...l, points: part }); part = []; };
    for (const q of l.points) if (inside(q)) part.push(q); else done();
    done();
  }
  met();
  for (const { l, P, how } of highs) for (let k = 0, n = P.length; k < n - 1;) { let e = k; while (e < n - 1 && how[e] === how[k]) e++; lines.push({ ...l, bridge: how[k] === 1, ...(how[k] === 2 ? { tunnel: true } : {}), points: P.slice(k, e + 1) }); k = e; }
  for (const l of lines) {
    if (!l.bridge && !l.tunnel) for (const p of l.points) for (const [a, b] of [[0, 0], [4, 0], [-4, 0], [0, 4], [0, -4]]) onRoad.add(key(p[0] + a, p[1] + b));
    l.points = thinned(l.points, l.tunnel ? 0.1 : 0.2);
  }
  // The ways on foot, where they are not on a road already.
  const walked: RoadLine[] = [];
  for (const w of ways) if (ON_FOOT.test(w.tags.name ?? '') && !w.tags.highway) for (const r of w.rings) if (r.length > 1) walked.push({ kind: 'T', paved: false, bridge: false, width: 0.9, points: flat(r) });
  for (const l of joined(walked)) {
    let part: Point3[] = [];
    const done = () => { if (part.length > 2) lines.push({ ...l, points: thinned(part, 0.18) }); part = []; };
    for (const q of grounded(l.points, height, 5, 3)) if (inside(q) && !onRoad.has(key(q[0], q[1]))) part.push(q); else done();
    done();
  }
  return lines.filter((l) => l.points.length > 1);
}

/** The river: a point every eight metres down it, the middle of its water there, its level, and half its breadth. */
export interface RiverLine { x: number; z: number; y: number; half: number }

/** `inWater`: whether the map has the river's water at a point. Its level is the survey's over the water, which only ever falls on the way down. */
export function riverOf(lines: Point[][], inWater: (x: number, z: number) => boolean, height: Height, far: number): RiverLine[][] {
  return joined(lines.map((p) => ({ kind: 'A', paved: false, bridge: false, width: 1, points: p.map(([x, z]) => [x, z, 0] as Point3) }))).map(({ points }) => {
    const on = run(points), long = on[on.length - 1], out: RiverLine[] = [];
    for (let s = 0, k = 1; s <= long; s += 8) {
      while (k < points.length - 1 && on[k] < s) k++;
      const a = points[k - 1], b = points[k], l = on[k] - on[k - 1] || 1, t = (s - on[k - 1]) / l, dx = (b[0] - a[0]) / l, dz = (b[1] - a[1]) / l, x = a[0] + (b[0] - a[0]) * t, z = a[1] + (b[1] - a[1]) * t;
      if (Math.max(Math.abs(x), Math.abs(z)) > far + 30) continue;
      const reach = (q: number) => { let o = 0; while (o < 18 && inWater(x - dz * (o + 0.5) * q, z + dx * (o + 0.5) * q)) o += 0.5; return o; }, r = reach(1), e = reach(-1), wide = r + e > 4, aside = wide ? (r - e) / 2 : 0, cx = x - dz * aside, cz = z + dx * aside;
      const about = [-3, -1.5, 0, 1.5, 3].map((o) => height(cx - dz * o, cz + dx * o)).sort((p, q) => p - q);
      out.push({ x: cx, z: cz, y: about[1], half: wide ? Math.min(16, (r + e) / 2) : 6 });
    }
    // (Whichever way the map has it drawn, down.)
    if (out.length > 1 && out[0].y < out[out.length - 1].y) out.reverse();
    const even = (of: (q: RiverLine) => number, n: number) => out.map((_, k) => { let sum = 0, c = 0; for (let i = Math.max(0, k - n); i <= Math.min(out.length - 1, k + n); i++) { sum += of(out[i]); c++; } return sum / c; });
    const ys = even((q) => q.y, 2), hs = even((q) => q.half, 2), xs = even((q) => q.x, 1), zs = even((q) => q.z, 1);
    let least = Infinity;
    return out.map((_, k) => ({ x: xs[k], z: zs[k], y: (least = Math.min(least, ys[k])), half: hs[k] }));
  }).filter((r) => r.length > 2);
}

/** The river's bed cut into the survey, `metre` by `S` from `-half`, whose ground there is its water's surface: shelving from its edges; and its banks no lower than keep it in. `snow`, how much lies on all of it afterwards. */
export function bedded(rivers: RiverLine[][], metre: Float32Array, S: number, half: number, snow: number): number {
  const DEEP = 1.5, BANKS = 8, at = new Map<number, [number, number]>();
  for (const r of rivers) for (let k = 1; k < r.length; k++) {
    const a = r[k - 1], b = r[k], m = Math.max(a.half, b.half) + BANKS, dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz || 1;
    for (let j = Math.max(0, Math.ceil(Math.min(a.z, b.z) - m + half)); j <= Math.min(S - 1, Math.max(a.z, b.z) + m + half); j++) for (let i = Math.max(0, Math.ceil(Math.min(a.x, b.x) - m + half)); i <= Math.min(S - 1, Math.max(a.x, b.x) + m + half); i++) {
      const x = i - half, z = j - half, t = Math.max(0, Math.min(1, ((x - a.x) * dx + (z - a.z) * dz) / l2)), past = Math.hypot(x - a.x - dx * t, z - a.z - dz * t) - a.half - (b.half - a.half) * t, had = at.get(j * S + i);
      if (past < BANKS && (!had || past < had[0])) at.set(j * S + i, [past, a.y + (b.y - a.y) * t]);
    }
  }
  for (const [k, [past, y]] of at) metre[k] = past < 0 ? y - snow - Math.min(DEEP, 0.3 - past * 0.7) : Math.max(metre[k], y - snow + 0.5 * Math.min(1, past / 1.5));
  return at.size;
}

/** As the game reads it (`game/slopeRiver.ts`): each river's points, in decimetres, each from the one before: x, z, level, half its breadth. */
export const writeRiver = (rivers: RiverLine[][]): { d: number[] }[] => rivers.map((r) => {
  const d: number[] = [];
  let was = [0, 0, 0, 0];
  for (const p of r) { const q = [p.x, p.z, p.y, p.half].map((v) => Math.round(v * 10)); d.push(...q.map((v, k) => v - was[k])); was = q; }
  return { d };
});

/** A station: its name as the map has it, and a point of its platform, or of the line by it. */
export interface Station { name: string; x: number; z: number }
/**
 * The ways the trains go (asked: "Run trains on the Ahr railway, through its bridges and tunnels"; `game/slopeTrain.ts`), from the line's
 * west end to its east one as it lies here: two, which are the same where there is one track, and where there are two each has its own, the
 * one going east the right-hand one. And where each station is along either, and to which side its platform lies (1, the right going east).
 */
export function trainWays(roads: RoadLine[], stations: Station[]): { ways: { d: number[] }[]; stops: { n: string; at: number[]; side: number[] }[] } {
  const pieces = roads.filter((r) => r.kind === 'R').flatMap((r) => [r.points, r.points.slice().reverse()]), key = (p: Point3) => `${Math.round(p[0])},${Math.round(p[1])}`, from = new Map<string, number[]>();
  pieces.forEach((p, i) => from.set(key(p[0]), [...(from.get(key(p[0])) ?? []), i]));
  const head = (p: Point3[], last: boolean) => { const a = p[last ? p.length - 2 : 0], b = p[last ? p.length - 1 : 1]; return Math.atan2(b[1] - a[1], b[0] - a[0]); }, long = pieces.map((p) => run(p).at(-1)!);
  const ends = pieces.map((_, i) => i).filter((i) => from.get(key(pieces[i][0]))!.length === 1), start = ends.reduce((a, b) => (pieces[b][0][0] < pieces[a][0][0] ? b : a)), goal = key(pieces[ends.reduce((a, b) => (pieces[b][0][0] > pieces[a][0][0] ? b : a))][0]);
  /** The shortest way along them, never turning sharply, as no train does; what is in `but` a little longer than it is. */
  const way = (but: Set<number>): number[] => {
    const cost = new Map([[start, long[start]]]), came = new Map<number, number>(), open = new Set([start]);
    while (open.size) {
      const i = [...open].reduce((a, b) => (cost.get(b)! < cost.get(a)! ? b : a));
      open.delete(i);
      if (key(pieces[i].at(-1)!) === goal) { const out = [i]; while (came.has(out[0])) out.unshift(came.get(out[0])!); return out; }
      for (const j of from.get(key(pieces[i].at(-1)!)) ?? []) {
        if (Math.cos(head(pieces[j], false) - head(pieces[i], true)) < 0.7) continue;
        const c = cost.get(i)! + long[j] * (but.has(j) ? 1.2 : 1);
        if (c < (cost.get(j) ?? Infinity)) { cost.set(j, c); came.set(j, i); open.add(j); }
      }
    }
    throw new Error('the railway does not go through');
  };
  const one = way(new Set()), two = way(new Set(one)), east: number[] = [], west: number[] = [];
  for (let a = 0, b = 0; a < one.length || b < two.length;) {
    if (one[a] === two[b]) { east.push(one[a++]); west.push(two[b++]); continue; }
    let e = a, f = b;
    while (e < one.length && !two.includes(one[e])) e++;
    while (f < two.length && !one.includes(two[f])) f++;
    const P = one.slice(a, e), Q = two.slice(b, f), line = P.flatMap((i) => pieces[i]), other = Q.flatMap((i) => pieces[i]), m = line[Math.floor(line.length / 2)], n = line[Math.floor(line.length / 2) + 1] ?? m, near = other.reduce((u, v) => (Math.hypot(v[0] - m[0], v[1] - m[1]) < Math.hypot(u[0] - m[0], u[1] - m[1]) ? v : u));
    const right = (near[0] - m[0]) * -(n[1] - m[1]) + (near[1] - m[1]) * (n[0] - m[0]) > 0;
    east.push(...(right ? Q : P)); west.push(...(right ? P : Q)); a = e; b = f;
  }
  const lines = [east, west].map((w) => w.flatMap((i, k) => pieces[i].slice(k ? 1 : 0)));
  const stops = stations.map((s) => {
    const at: number[] = [], side: number[] = [];
    for (const p of lines) {
      const on = run(p);
      let least = Infinity, s0 = 0, by = 1;
      for (let k = 1; k < p.length; k++) { const a = p[k - 1], dx = p[k][0] - a[0], dz = p[k][1] - a[1], l = Math.hypot(dx, dz) || 1, t = Math.max(0, Math.min(1, ((s.x - a[0]) * dx + (s.z - a[1]) * dz) / l ** 2)), ox = s.x - a[0] - dx * t, oz = s.z - a[1] - dz * t, d = Math.hypot(ox, oz); if (d < least) { least = d; s0 = on[k - 1] + l * t; by = ox * -dz + oz * dx > 0 ? 1 : -1; } }
      // (Ahrbrück's lies just past the edge of the land: its trains stop at the end of the line here.)
      if (least > 80) throw new Error(`${s.name} is ${least.toFixed(0)} m off the railway`);
      at.push(Math.round(s0 * 10) / 10); side.push(by);
    }
    return { n: s.name, at, side };
  }).sort((a, b) => a.at[0] - b.at[0]);
  return { ways: lines.map((p) => { const d: number[] = []; let was = [0, 0, 0]; for (const q of p) { const v = q.map((c) => Math.round(c * 10)); d.push(...v.map((c, k) => c - was[k])); was = v; } return { d }; }), stops };
}
