/**
 * The roads' lines, made fit to be driven (reported: "i see some road discontinuities and curves on roads that need to be smoothed"). The
 * registers have a road in pieces, each a line of straight stretches, laid on the ground one by one: two that meet had stood a third of a
 * metre apart in height, for the most part, and now and then two metres; each bend was a row of corners; and the lines painted along them
 * began anew at each piece. Here, as they are read (`Roads`), those that go on from one another are taken together, the straightest on
 * first; their bends and their rises rounded, the greater the road the more; and each lesser road brought to the height of the greater
 * where the two meet, over some way. What is in the file is left as the register has it. Nothing of the picture is in here.
 */
export interface RoadFile { roads: { k: string; p: number; b: number; w: number; u?: number; d: number[] }[]; /** The Ahr's, whose roads lie in narrow streets: as broad as they are, no broader. */ rivers?: { d: number[] }[] }
/** A piece of road as it is laid: which goes over which where two lie over one another (`over`, 5 to nought; a footpath's -1): the one whose height the other was brought to; its points; how far along the whole road it begins; which way the road comes into it and goes on from it. */
export interface Laid { k: string; over: number; paved: boolean; bridge: boolean; bore: number; width: number; x: Float32Array; z: Float32Array; y: Float32Array; from: number; into: [number, number] | null; onto: [number, number] | null }

export const ROAD_RANK: Record<string, number> = { E: 5, F: 4, K: 3, P: 2, R: 2, S: 1, G: 0, T: -1 };
/**
 * How broad each kind is at the least, metres, and how much broader all are than they are told to be (asked: "Do the lanes need to be a bit
 * wider?"): seen from behind and above, and driven at twice what is allowed there, a real road's lane is a narrow thing.
 */
const BROAD: Record<string, number> = { E: 7.8, F: 6.8, K: 5.4, P: 4.4, S: 4.4 }, BROADER = 1.2;
/** Over how far its bends are rounded, and its rises, metres; and how far a bend may be moved in by it at the most. */
const BENDS: Record<string, number> = { E: 11, F: 10, K: 6.5, P: 4.5, S: 4.5, G: 4 }, RISES: Record<string, number> = { E: 18, F: 17, K: 12, P: 9, S: 9, G: 6 }, MOVED = 2.8;
const STEP = 3, EASED = 50, SQUARE = 24;

interface Piece { k: string; p: number; b: number; u: number; w: number; pts: [number, number, number][] }
/** Pieces going on from one another, as one line of points a step apart: `cuts`, where each piece begins and ends in it. */
interface Chain { rank: number; long: number; x: Float64Array; z: Float64Array; y: Float64Array; on: Float64Array; half: Float32Array; owner: Int32Array; parts: { piece: Piece; a: number; b: number }[] }

export const roadWidth = (k: string, told: number) => (k in BROAD ? Math.max(BROAD[k], told * BROADER) : told);

export function laidLines(file: RoadFile): Laid[] {
  const pieces: Piece[] = file.roads.map((r) => {
    const pts: [number, number, number][] = [];
    let a = 0, b = 0, c = 0;
    for (let i = 0; i < r.d.length; i += 3) { a += r.d[i]; b += r.d[i + 1]; c += r.d[i + 2]; if (!i || r.d[i] || r.d[i + 1]) pts.push([a / 10, b / 10, c / 10]); }
    return { k: r.k, p: r.p, b: r.b, u: r.u ?? 0, w: file.rivers ? r.w / 10 : roadWidth(r.k, r.w / 10), pts };
  });
  const out: Laid[] = [];
  // (The footpaths go up and down and round as the ground does.)
  for (const p of pieces) if (p.k === 'T' && p.pts.length > 1) out.push(laid(p, p.pts, -1, 0, null, null));
  // (A railway as it is in the file: its trains run on that line, and it was made even there. What crosses it is ridden on, not it.)
  const rails = pieces.filter((p) => p.k === 'R' && p.pts.length > 1);
  for (const p of rails) out.push(laid(p, p.pts, -0.5, 0, null, null));
  const chains = chained(pieces.filter((p) => p.k !== 'T' && p.k !== 'R' && p.pts.length > 1)).map(resampled).sort((a, b) => b.rank - a.rank || b.long - a.long);
  // (And the rails first of what is done, for the roads to be brought to their height where they cross them.)
  chains.unshift(...rails.map((p) => resampled([p])));
  const done = new Map<number, number[]>(), first = rails.length;
  chains.forEach((c, id) => { if (id >= first) rounded(c); if (id > first || (first && id === first)) met(c, id, chains, done); keep(c, id, done); });
  chains.forEach((c, id) => { if (id >= first) for (const { piece, a, b } of c.parts) {
    const kept = thinned(c, a, b), way = (i: number, j: number): [number, number] => { const dx = c.x[j] - c.x[i], dz = c.z[j] - c.z[i], l = Math.hypot(dx, dz) || 1; return [dx / l, dz / l]; };
    out.push(laid(piece, kept.map((i) => [c.x[i], c.z[i], c.y[i]]), 5 * (1 - id / chains.length), c.on[a], a > 0 ? way(a - 1, a) : null, b < c.x.length - 1 ? way(b, b + 1) : null));
  } });
  return out;
}

function laid(p: Piece, pts: [number, number, number][], over: number, from: number, into: Laid['into'], onto: Laid['onto']): Laid {
  return { k: p.k, over, paved: !!p.p, bridge: !!p.b, bore: p.u, width: p.w, x: Float32Array.from(pts, (q) => q[0]), z: Float32Array.from(pts, (q) => q[1]), y: Float32Array.from(pts, (q) => q[2]), from, into, onto };
}

/** Pieces put end to end: where some meet, those two together that go on the straightest, and are of a kind. */
function chained(pieces: Piece[]): Piece[][] {
  // (An end is a number: twice its piece's, and one more for its last.)
  const at = (e: number) => { const p = pieces[e >> 1].pts; return e & 1 ? p[p.length - 1] : p[0]; }, nodes = new Map<string, number[][]>(), mate = new Int32Array(pieces.length * 2).fill(-1);
  const all: number[][] = [];
  for (let e = 0; e < pieces.length * 2; e++) {
    const [x, z] = at(e), i = Math.floor(x / 2), j = Math.floor(z / 2);
    let node: number[] | undefined;
    for (let a = -1; a < 2 && !node; a++) for (let b = -1; b < 2 && !node; b++) node = nodes.get(`${i + a},${j + b}`)?.find((n) => { const q = at(n[0]); return Math.hypot(q[0] - x, q[1] - z) < 1.2; });
    if (node) { node.push(e); continue; }
    node = [e]; all.push(node);
    const key = `${i},${j}`, here = nodes.get(key);
    if (here) here.push(node); else nodes.set(key, [node]);
  }
  /** Which way an end's piece leaves it, over its first few metres. */
  const leaves = (e: number): number => {
    const p = pieces[e >> 1].pts, n = p.length, o = at(e);
    for (let i = 1; i < n; i++) { const q = p[e & 1 ? n - 1 - i : i]; if (Math.hypot(q[0] - o[0], q[1] - o[1]) > 7 || i === n - 1) return Math.atan2(q[0] - o[0], q[1] - o[1]); }
    return 0;
  };
  for (const n of all) if (n.length > 1) {
    const o = at(n[0]), pairs: [number, number, number][] = [], ways = n.map(leaves);
    for (let a = 0; a < n.length; a++) for (let b = a + 1; b < n.length; b++) {
      const turn = Math.abs(Math.PI - Math.abs(Math.atan2(Math.sin(ways[a] - ways[b]), Math.cos(ways[a] - ways[b])))), A = pieces[n[a] >> 1], B = pieces[n[b] >> 1];
      if (n[a] >> 1 !== n[b] >> 1 && turn < (n.length === 2 ? 1.3 : 0.8)) pairs.push([turn + (A.k === B.k ? 0 : 0.35) + (A.p === B.p ? 0 : 0.15), n[a], n[b]]);
    }
    for (const [, a, b] of pairs.sort((p, q) => p[0] - q[0])) if (mate[a] < 0 && mate[b] < 0) { mate[a] = b; mate[b] = a; }
    for (const e of n) { const q = at(e); q[0] = o[0]; q[1] = o[1]; }
  }
  const used = new Uint8Array(pieces.length), out: Piece[][] = [];
  const walk = (e: number) => {
    const c: Piece[] = [];
    // (Into a piece by its end `e`, and out by its other; turned round, where that is its last.)
    for (let k = e; k >= 0 && !used[k >> 1]; k = mate[k ^ 1]) { const p = pieces[k >> 1]; used[k >> 1] = 1; if (k & 1) p.pts.reverse(); c.push(p); }
    if (c.length) out.push(c);
  };
  for (let e = 0; e < mate.length; e++) if (mate[e] < 0 && !used[e >> 1]) walk(e);
  // (And those that go round.)
  for (let e = 0; e < mate.length; e += 2) if (!used[e >> 1]) walk(e);
  return out;
}

function resampled(c: Piece[]): Chain {
  const x: number[] = [], z: number[] = [], y: number[] = [], half: number[] = [], owner: number[] = [], parts: Chain['parts'] = [];
  c.forEach((piece, id) => {
    const p = piece.pts, a = Math.max(0, x.length - 1), on = [0];
    for (let i = 1; i < p.length; i++) on.push(on[i - 1] + Math.hypot(p[i][0] - p[i - 1][0], p[i][1] - p[i - 1][1]));
    const long = on[on.length - 1], n = Math.max(1, Math.round(long / STEP));
    // (Where two meet at two heights: midway between them.)
    if (id) y[a] = c[id - 1].b || c[id - 1].u ? y[a] : piece.b || piece.u ? p[0][2] : (y[a] + p[0][2]) / 2;
    for (let k = id ? 1 : 0, i = 1; k <= n; k++) {
      const s = (long * k) / n;
      while (i < p.length - 1 && on[i] < s) i++;
      const t = Math.min(1, Math.max(0, (s - on[i - 1]) / (on[i] - on[i - 1] || 1)));
      x.push(p[i - 1][0] + (p[i][0] - p[i - 1][0]) * t); z.push(p[i - 1][1] + (p[i][1] - p[i - 1][1]) * t); y.push(p[i - 1][2] + (p[i][2] - p[i - 1][2]) * t);
      half.push(piece.w / 2); owner.push(id);
    }
    parts.push({ piece, a, b: x.length - 1 });
  });
  const o: Chain = { rank: Math.max(...c.map((p) => ROAD_RANK[p.k] ?? 0)), long: 0, x: Float64Array.from(x), z: Float64Array.from(z), y: Float64Array.from(y), on: new Float64Array(x.length), half: Float32Array.from(half), owner: Int32Array.from(owner), parts };
  measured(o);
  return o;
}
function measured(c: Chain) { for (let i = 1; i < c.x.length; i++) { const dx = c.x[i] - c.x[i - 1], dz = c.z[i] - c.z[i - 1]; c.on[i] = c.on[i - 1] + Math.sqrt(dx * dx + dz * dz); } c.long = c.on[c.on.length - 1]; }

/** How much one so far off counts, by fortieths of how wide it is asked. (Reckoned each time, it was a third of a second as a land opens.) */
const BELL = Float64Array.from({ length: 100 }, (_, i) => Math.exp(-0.5 * ((i + 0.5) / 40) ** 2));
/** Values along a line, each the mean of those about it as near as `wide` says there; its ends as they are. */
function softened(v: Float64Array, on: Float64Array, wide: (i: number) => number): Float64Array {
  const n = v.length, out = v.slice();
  for (let i = 1; i < n - 1; i++) {
    // (Never further to one side than there is to the other: the line would be drawn in from its end.)
    const s = Math.min(wide(i), (on[i] - on[0]) / 2.4, (on[n - 1] - on[i]) / 2.4);
    if (s < 0.5) continue;
    const reach = 2.4 * s, k = 40 / s, o = on[i];
    let sum = v[i], all = 1;
    for (let j = i - 1; j >= 0 && o - on[j] <= reach; j--) { const w = BELL[((o - on[j]) * k) | 0]; sum += v[j] * w; all += w; }
    for (let j = i + 1; j < n && on[j] - o <= reach; j++) { const w = BELL[((on[j] - o) * k) | 0]; sum += v[j] * w; all += w; }
    out[i] = sum / all;
  }
  return out;
}

function rounded(c: Chain) {
  const kind = (i: number) => c.parts[c.owner[i]].piece.k, bend = (i: number) => BENDS[kind(i)] ?? 4.5;
  let x = softened(c.x, c.on, bend), z = softened(c.z, c.on, bend);
  // (A hairpin, which would be drawn in too far: rounded less, there and about it.)
  let tight = false;
  const less = new Float64Array(x.length).fill(1);
  for (let i = 0; i < x.length; i++) { const d = Math.hypot(x[i] - c.x[i], z[i] - c.z[i]); if (d > MOVED) { tight = true; for (let j = Math.max(0, i - 6); j <= Math.min(x.length - 1, i + 6); j++) less[j] = Math.min(less[j], (MOVED / d) ** 0.8); } }
  if (tight) { const soft = softened(less, c.on, () => 9); x = softened(c.x, c.on, (i) => bend(i) * soft[i]); z = softened(c.z, c.on, (i) => bend(i) * soft[i]); }
  c.x = x; c.z = z;
  measured(c);
  c.y = softened(c.y, c.on, (i) => RISES[kind(i)] ?? 9);
}

const cellOf = (x: number, z: number) => (Math.floor(z / SQUARE) + 32768) * 65536 + Math.floor(x / SQUARE) + 32768;
/** A line that is done, put where lesser ones will find it. */
function keep(c: Chain, id: number, done: Map<number, number[]>) {
  for (let i = 1; i < c.x.length; i++) {
    const seg = id * 65536 + i, r = c.half[i] + 8, x0 = Math.floor((Math.min(c.x[i], c.x[i - 1]) - r) / SQUARE), x1 = Math.floor((Math.max(c.x[i], c.x[i - 1]) + r) / SQUARE), z0 = Math.floor((Math.min(c.z[i], c.z[i - 1]) - r) / SQUARE), z1 = Math.floor((Math.max(c.z[i], c.z[i - 1]) + r) / SQUARE);
    for (let q = z0; q <= z1; q++) for (let p = x0; p <= x1; p++) { const key = (q + 32768) * 65536 + p + 32768, list = done.get(key); if (list) list.push(seg); else done.set(key, [seg]); }
  }
}

/** A lesser line where it meets those done before it: its ends brought onto their middles, and its height to theirs for as long as the two lie over one another. */
function met(c: Chain, id: number, chains: Chain[], done: Map<number, number[]>) {
  const n = c.x.length, near = (x: number, z: number, end = false) => {
    let best: { off: number; past: number; x: number; z: number; y: number; high: boolean } | null = null;
    for (const seg of done.get(cellOf(x, z)) ?? []) {
      const o = chains[Math.floor(seg / 65536)], i = seg % 65536, ax = o.x[i - 1], az = o.z[i - 1], dx = o.x[i] - ax, dz = o.z[i] - az, t = Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz || 1))), off = Math.hypot(x - ax - dx * t, z - az - dz * t), past = off - o.half[i];
      if (best && past >= best.past) continue;
      const p = o.parts[o.owner[i]].piece;
      if (end && p.k === 'R') continue; // (No road ends on a railway.)
      best = { off, past, x: ax + dx * t, z: az + dz * t, y: o.y[i - 1] + (o.y[i] - o.y[i - 1]) * t, high: !!(p.b || p.u) };
    }
    return best;
  };
  const move = (v: Float64Array, by: number, end: number, over: number) => { for (let k = 0; k < n; k++) { const i = end ? n - 1 - k : k, d = Math.abs(c.on[i] - c.on[end ? n - 1 : 0]); if (d > over) break; v[i] += by * (1 - smooth(d / over)); } };
  for (const end of [0, 1]) {
    const i = end ? n - 1 : 0, m = near(c.x[i], c.z[i], true);
    if (!m || m.past > 2 || Math.abs(m.y - c.y[i]) > 3) continue;
    const over = Math.min(22, c.long * 0.6), dx = m.x - c.x[i], dz = m.z - c.z[i];
    move(c.x, dx, end, over); move(c.z, dz, end, over);
  }
  measured(c);
  const touch = new Uint8Array(n), by = new Float64Array(n);
  let any = false;
  for (let i = 0; i < n; i++) {
    const m = near(c.x[i], c.z[i]);
    if (!m || m.past > c.half[i] - 0.3) continue;
    const p = c.parts[c.owner[i]].piece, d = m.y - c.y[i];
    // (Over it on a bridge, or under it in a tunnel, is not met with it.)
    if (Math.abs(d) > (m.high || p.b || p.u ? 1.4 : 3)) continue;
    touch[i] = 1; by[i] = d; any = true;
  }
  if (!any) return;
  // What each is moved by, eased out to nothing over some way; between two such near one another, from the one to the other.
  const back = new Int32Array(n).fill(-1), on = new Int32Array(n).fill(-1);
  for (let i = 0; i < n; i++) back[i] = touch[i] ? i : i ? back[i - 1] : -1;
  for (let i = n - 1; i >= 0; i--) on[i] = touch[i] ? i : i < n - 1 ? on[i + 1] : -1;
  for (let i = 0; i < n; i++) if (!touch[i]) {
    const a = back[i], b = on[i], gap = a >= 0 && b >= 0 ? c.on[b] - c.on[a] : Infinity, over = Math.min(EASED, gap);
    by[i] = (a >= 0 ? by[a] * (1 - smooth((c.on[i] - c.on[a]) / over)) : 0) + (b >= 0 ? by[b] * (1 - smooth((c.on[b] - c.on[i]) / over)) : 0);
  }
  for (let i = 0; i < n; i++) c.y[i] += by[i];
  // (And its rise there rounded, coming level onto the other.)
  const y = softened(c.y, c.on, () => 4.5);
  for (let i = 0; i < n; i++) if (!touch[i]) c.y[i] = y[i];
}
const smooth = (x: number) => { const t = Math.max(0, Math.min(1, x)); return t * t * (3 - 2 * t); };

/** Which of a stretch's points are needed to keep it within a few centimetres of where it is. */
function thinned(c: Chain, a: number, b: number): number[] {
  const { x: cx, z: cz, y: cy } = c, kept = new Uint8Array(b - a + 1), todo: [number, number][] = [[a, b]];
  kept[0] = kept[b - a] = 1;
  while (todo.length) {
    const [i, j] = todo.pop()!, ax = cx[i], az = cz[i], ay = cy[i], dx = cx[j] - ax, dz = cz[j] - az, dy = cy[j] - ay, l2 = dx * dx + dz * dz || 1;
    let far = 0, at = -1;
    for (let k = i + 1; k < j; k++) {
      // (Squared, and no `hypot`, which is slow: this is asked some millions of times as a land opens.)
      const ex = cx[k] - ax, ez = cz[k] - az, t = Math.max(0, Math.min(1, (ex * dx + ez * dz) / l2)), ox = ex - dx * t, oz = ez - dz * t, oy = (cy[k] - ay - dy * t) * 2, off = ox * ox + oz * oz + oy * oy;
      if (off > far) { far = off; at = k; }
    }
    if (far > 0.06 ** 2) { kept[at - a] = 1; todo.push([i, at], [at, j]); }
  }
  const out: number[] = [];
  for (let k = 0; k < kept.length; k++) if (kept[k]) out.push(a + k);
  return out;
}
