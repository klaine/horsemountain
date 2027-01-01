/**
 * The trains on the real railway of a land that has one (asked: "Add trains. Run trains on the Ahr railway, through its bridges and
 * tunnels"): two red railcars, each of two cars, going from one end of the line to the other and back, stopping at every station.
 *
 * The line has one track but for two stretches, and the timetable is laid so that the two always meet on those: one in Altenahr's
 * station, standing side by side, and the other on the long stretch by Dernau. Where each is follows from the clock alone, so that nothing
 * has to be kept of it. The land's tool writes the way each goes, and the stations (`trainWays` in `ahr/tools/network.ts`).
 */
import { BufferAttribute, BufferGeometry, CanvasTexture, DoubleSide, Group, Mesh, SRGBColorSpace, type Vector3 } from 'three';
import { MeshStandardNodeMaterial } from 'three/webgpu';
import { attribute, float, fwidth, max, mix, positionGeometry, smoothstep, texture, uniform, uv, varying, vec3 } from 'three/tsl';
import { litAsLand, SNOW } from '../src/render/siteMaterial';
import { housesDusk } from './slopeHouses';
import { sharedAudioContext } from './slopeSnow';

type N = any; // (As the other materials have it: the shading language's own types are not told apart here.)
export interface TrainFile { ways: { d: number[] }[]; stops: { n: string; at: number[]; side: number[] }[] }

/** How fast it goes at the most and how soon it is, metres and seconds; how long it stands at a station, and at the least at the line's ends. */
const RUNS = { speed: 19.5, gains: 0.6, stands: 32, turns: 60 };
/** A car: half its length, where its bogies are, half its breadth, its height; half the length of the whole train; and how high the rails are over the line's own height. */
const CAR = { half: 13.4, bogie: 9.3, side: 1.4, high: 3.95, train: 27.2, rail: 0.08 };
/** A platform: from how far off the middle of its track to how far, where its slope meets the ground beyond, how high, and half its length. */
const PLATFORM = { near: 1.62, far: 4.1, foot: 6.2, high: 0.62, half: 32 };

interface Way { x: Float64Array; z: Float64Array; y: Float64Array; on: Float64Array; long: number }
interface Spot { x: number; y: number; z: number }
/** Where a train is: on which of the two ways, how far along it, how fast, which way, and at which station it stands. */
export interface Train { way: number; s: number; speed: number; east: boolean; at: string }

/** The line and its timetable, with nothing of the picture in it, so that it can be tried by a script. */
export class TrainLine {
  readonly ways: Way[];
  readonly stops: { name: string; s: number[]; side: number[] }[];
  /** When each train, going either way, leaves each stop, from when it set off; how long all of it takes one way, and there and back. */
  private readonly legs: { from: number; to: number; starts: number; takes: number }[][];
  private readonly takes: number;
  private readonly west: number;
  private readonly east: number;
  private readonly after: number;
  readonly round: number;

  constructor(file: TrainFile, ox: number, oz: number) {
    this.ways = file.ways.map(({ d }) => {
      const n = d.length / 3, x = new Float64Array(n), z = new Float64Array(n), y = new Float64Array(n), on = new Float64Array(n);
      for (let i = 0, a = 0, b = 0, c = 0; i < n; i++) { a += d[3 * i]; b += d[3 * i + 1]; c += d[3 * i + 2]; x[i] = a / 10 - ox; z[i] = b / 10 - oz; y[i] = c / 10; if (i) on[i] = on[i - 1] + Math.hypot(x[i] - x[i - 1], z[i] - z[i - 1]); }
      return { x, z, y, on, long: on[n - 1] };
    });
    const ends = CAR.train + 2;
    this.stops = file.stops.map((q) => {
      const s = q.at.map((v, k) => Math.max(ends, Math.min(this.ways[k].long - ends, v)));
      // (Two tracks side by side: each train's platform on its own outer side.)
      return { name: q.n, s, side: this.apart(s[0]) > 2.5 ? [1, -1] : q.side };
    });
    this.legs = [0, 1].map((k) => {
      let t = 0;
      return this.stops.slice(1).map((q, i) => { const from = this.stops[i].s[k], to = q.s[k], takes = this.time(to - from), leg = { from, to, starts: t, takes }; t += takes + RUNS.stands; return leg; });
    });
    const last = this.legs[0][this.legs[0].length - 1];
    this.takes = last.starts + last.takes;
    // Where they meet: in the middle of the two longest stretches with two tracks; standing, where a station is on it.
    const two: { a: number; b: number }[] = [];
    for (let s = 0; s < this.ways[0].long; s += 10) if (this.apart(s) > 2.5) { const q = two[two.length - 1]; if (q && s - q.b < 15) q.b = s; else two.push({ a: s, b: s }); }
    const meets = two.sort((p, q) => q.b - q.a - (p.b - p.a)).slice(0, 2).sort((p, q) => p.a - q.a).map(({ a, b }) => {
      const i = this.stops.findIndex((q) => q.s[0] - CAR.train > a && q.s[0] + CAR.train < b);
      return i > 0 && i < this.stops.length - 1 ? this.legs[0][i].starts - RUNS.stands / 2 : this.when((a + b) / 2);
    });
    const [first, second] = meets.length > 1 ? meets : [0, this.takes], more = 2 * (first + second - this.takes);
    this.west = RUNS.turns + Math.max(0, -more); this.east = RUNS.turns + Math.max(0, more);
    this.after = 2 * first + this.west;
    this.round = 2 * this.takes + this.west + this.east;
  }
  /** How far the two ways lie from each other, `s` along the first. */
  private apart(s: number): number {
    const p = this.point(0, s), w = this.ways[1];
    let least = Infinity;
    for (let i = 1; i < w.x.length; i++) {
      const dx = w.x[i] - w.x[i - 1], dz = w.z[i] - w.z[i - 1], t = Math.max(0, Math.min(1, ((p.x - w.x[i - 1]) * dx + (p.z - w.z[i - 1]) * dz) / (dx * dx + dz * dz || 1)));
      least = Math.min(least, Math.hypot(p.x - w.x[i - 1] - dx * t, p.z - w.z[i - 1] - dz * t));
    }
    return least;
  }
  /** How long a stretch takes from a stand to a stand, and how far along it is after so long, and how fast. */
  private time(d: number): number { const { speed: v, gains: a } = RUNS; return d > (v * v) / a ? d / v + v / a : 2 * Math.sqrt(d / a); }
  private gone(d: number, t: number): [number, number] {
    const { gains: a } = RUNS, all = this.time(d), v = Math.min(RUNS.speed, Math.sqrt(d * a)), up = v / a;
    if (t <= 0) return [0, 0];
    if (t >= all) return [d, 0];
    return t < up ? [(a * t * t) / 2, a * t] : t > all - up ? [d - (a * (all - t) ** 2) / 2, a * (all - t)] : [(v * up) / 2 + v * (t - up), v];
  }
  /** When one going east is so far along. */
  private when(s: number): number { let a = 0, b = this.takes; for (let k = 0; k < 40; k++) { const m = (a + b) / 2; if (this.along(0, m).s < s) a = m; else b = m; } return a; }
  /** So long after setting off from the west end, along either way. */
  private along(k: number, t: number): { s: number; speed: number; at: string } {
    const legs = this.legs[k];
    for (let i = legs.length - 1; i >= 0; i--) if (t >= legs[i].starts) { const [d, speed] = this.gone(legs[i].to - legs[i].from, t - legs[i].starts); return { s: legs[i].from + d, speed, at: t >= legs[i].starts + legs[i].takes ? this.stops[i + 1].name : '' }; }
    // (Standing at a station between two legs is the end of the one before; before the first, at the line's own.)
    return { s: legs[0].from, speed: 0, at: this.stops[0].name };
  }
  /** Where one of the two is at a time. */
  train(which: number, clock: number): Train {
    const t = (((clock + which * this.after) % this.round) + this.round) % this.round, back = t - this.takes - this.east;
    if (t < this.takes + this.east) return { way: 0, east: true, ...this.along(0, Math.min(t, this.takes)) };
    // (Back again as it came, the other way round in time.)
    return { way: 1, east: false, ...this.along(1, Math.max(0, this.takes - back)) };
  }
  /** A point of a way. */
  point(k: number, s: number): Spot {
    const w = this.ways[k];
    let a = 0, b = w.on.length - 1;
    while (b - a > 1) { const m = (a + b) >> 1; if (w.on[m] <= s) a = m; else b = m; }
    const t = (s - w.on[a]) / (w.on[b] - w.on[a] || 1);
    return { x: w.x[a] + (w.x[b] - w.x[a]) * t, y: w.y[a] + (w.y[b] - w.y[a]) * t, z: w.z[a] + (w.z[b] - w.z[a]) * t };
  }
  /** The two cars of a train: the middle of each between its bogies, and which way it lies, its own front outward. */
  cars(t: Train): { x: number; y: number; z: number; dx: number; dy: number; dz: number; s: number }[] {
    return [1, -1].map((q) => {
      const s = t.s + q * (CAR.train / 2), a = this.point(t.way, s + q * CAR.bogie), b = this.point(t.way, s - q * CAR.bogie), l = Math.hypot(a.x - b.x, a.y - b.y, a.z - b.z) || 1;
      return { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 + CAR.rail, z: (a.z + b.z) / 2, dx: (a.x - b.x) / l, dy: (a.y - b.y) / l, dz: (a.z - b.z) / l, s };
    });
  }
}

/** What a train has run into, or what has run into it: which way out of it, how far; and how fast the train goes, each way. */
export interface Struck { nx: number; nz: number; out: number; vx: number; vz: number }

export class Trains {
  readonly group = new Group();
  readonly line: TrainLine;
  private readonly stands: { way: Way; from: number; to: number; side: number; box: [number, number, number, number]; x: number; z: number; sign: Sign; built: boolean }[] = [];
  private readonly cars: { mesh: Mesh; lamp: { value: number }; dark: { value: number } }[][];
  private paints: [MeshStandardNodeMaterial, MeshStandardNodeMaterial] | null = null;
  clock = 0;
  now: Train[] = [];

  /** `darkAt`, whether a point of the railway is in a tunnel, for its light there. */
  constructor(file: TrainFile, ox: number, oz: number, private readonly darkAt: (x: number, z: number) => boolean) {
    this.line = new TrainLine(file, ox, oz);
    this.group.name = 'trains';
    const shape = carShape();
    this.cars = [0, 1].map(() => [1, -1].map(() => {
      const lamp = uniform(0) as unknown as { value: number }, dark = uniform(0) as unknown as { value: number }, mesh = new Mesh(shape, carPaint(lamp as N, dark as N));
      mesh.castShadow = mesh.receiveShadow = true; mesh.name = 'train'; mesh.rotation.order = 'YZX';
      this.group.add(mesh);
      return { mesh, lamp, dark };
    }));
    for (const q of this.line.stops) for (const k of [0, 1]) {
      const way = this.line.ways[k], from = Math.max(2, q.s[k] - PLATFORM.half), to = Math.min(way.long - 2, q.s[k] + PLATFORM.half), p = this.line.point(k, q.s[k]);
      // (One for both, where they share the track.)
      if (k && Math.hypot(p.x - this.line.point(0, q.s[0]).x, p.z - this.line.point(0, q.s[0]).z) < 2.5) continue;
      const r = PLATFORM.half + PLATFORM.foot + 30;
      this.stands.push({ way, from, to, side: q.side[k], box: [p.x - r, p.z - r, p.x + r, p.z + r], x: p.x, z: p.z, sign: { name: q.name, way, s: Math.min(to - 4, q.s[k] + 12), side: q.side[k] }, built: false });
    }
    this.step(0);
  }

  /** How high a platform is at a point, `ground` the height of what it slopes down to; `NaN`, off them all. And whether one, or its slope, is within `by` of a point, for what is to keep off. */
  platform(x: number, z: number, ground: (x: number, z: number) => number): number {
    for (const q of this.stands) {
      const p = q.built && this.on(q, x, z, 0);
      if (!p) continue;
      const top = p.y + PLATFORM.high;
      // (Cut into a hillside, its back is under the snow there.)
      const foot = ground(x, z), k = Math.max(0, (p.off - PLATFORM.far) / (PLATFORM.foot - PLATFORM.far));
      return Math.max(foot, top + (foot - top) * k);
    }
    return NaN;
  }
  by(x: number, z: number, by: number): boolean { return this.stands.some((q) => !!this.on(q, x, z, by)); }
  private on(q: Trains['stands'][number], x: number, z: number, by: number): { off: number; y: number } | null {
    if (x < q.box[0] || z < q.box[1] || x > q.box[2] || z > q.box[3]) return null;
    const w = q.way;
    let least = Infinity, off = 0, s = 0, y = 0;
    for (let i = 1; i < w.x.length; i++) {
      if (w.on[i] < q.from - 5 || w.on[i - 1] > q.to + 5) continue;
      const l = w.on[i] - w.on[i - 1] || 1, dx = (w.x[i] - w.x[i - 1]) / l, dz = (w.z[i] - w.z[i - 1]) / l, u = Math.max(0, Math.min(l, (x - w.x[i - 1]) * dx + (z - w.z[i - 1]) * dz)), ax = x - w.x[i - 1] - dx * u, az = z - w.z[i - 1] - dz * u, d = Math.hypot(ax, az);
      if (d < least) { least = d; off = (ax * -dz + az * dx > 0 ? d : -d) * q.side; s = w.on[i - 1] + u; y = w.y[i - 1] + ((w.y[i] - w.y[i - 1]) * u) / l; }
    }
    return off > PLATFORM.near - by && off < PLATFORM.foot + by && s > q.from - by && s < q.to + by ? { off, y } : null;
  }

  /** The platforms within sight of a point built, one at a time, each once the ground about it has come: their slopes go down to it. */
  settle(x: number, z: number, ground: (x: number, z: number) => number, come: (x: number, z: number) => boolean): void {
    const q = this.stands.find((p) => !p.built && Math.hypot(p.x - x, p.z - z) < 1400 && come(p.x, p.z));
    if (q) { q.built = true; this.build(q, ground); }
  }
  /** A platform, and its station's name on it. */
  private build(one: Trains['stands'][number], ground: (x: number, z: number) => number): void {
    const p: number[] = [], n: number[] = [], c: number[] = [], index: number[] = [];
    const quad = (a: number[], b: number[], d: number[], e: number[], k: readonly number[]) => {
      const f = p.length / 3, u = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], v = [e[0] - a[0], e[1] - a[1], e[2] - a[2]], m = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]], l = Math.hypot(...m) || 1, up = m[1] < -1e-6 ? -1 : 1;
      p.push(...a, ...b, ...d, ...e);
      for (let q = 0; q < 4; q++) { n.push((m[0] / l) * up, (m[1] / l) * up, (m[2] / l) * up); c.push(...k); }
      index.push(f, f + 1, f + 2, f, f + 2, f + 3);
    };
    const across = (way: Way, s: number, side: number) => { const a = this.line.point(this.line.ways.indexOf(way), Math.max(0, s - 2)), b = this.line.point(this.line.ways.indexOf(way), Math.min(way.long, s + 2)), m = this.line.point(this.line.ways.indexOf(way), s), l = Math.hypot(b.x - a.x, b.z - a.z) || 1; return { m, rx: (-(b.z - a.z) / l) * side, rz: ((b.x - a.x) / l) * side, dx: (b.x - a.x) / l, dz: (b.z - a.z) / l }; };
    const stone = [0.36, 0.35, 0.33], line = [0.62, 0.62, 0.6], snow: readonly number[] = SNOW, { near, far, foot, high } = PLATFORM;
    for (const q of [one]) {
      const count = Math.ceil((q.to - q.from) / 4), rings = Array.from({ length: count + 1 }, (_, k) => {
        const { m, rx, rz } = across(q.way, q.from + ((q.to - q.from) * k) / count, q.side), at = (o: number, y: number) => [m.x + rx * o, y, m.z + rz * o], top = m.y + high, x = m.x + rx * foot, z = m.z + rz * foot;
        return [at(near, m.y - 1), at(near, top), at(near + 0.35, top), at(near + 0.5, top + 0.015), at(far, top + 0.015), at(foot, Math.min(top, ground(x, z)) - 0.3)];
      });
      for (let k = 0; k < count; k++) for (const [e, paint] of [stone, stone, line, snow, snow].entries()) quad(rings[k][e], rings[k + 1][e], rings[k + 1][e + 1], rings[k][e + 1], paint);
      for (const r of [rings[0], rings[count]]) quad(r[0], r[1], r[4], [r[4][0], r[0][1], r[4][2]], stone);
    }
    // The names, each on a board between two posts at the back of its platform, to be read from the train.
    const wide = 2.6, tall = 0.5, board: number[] = [], faces: number[] = [], uvs: number[] = [], tris: number[] = [], post = [0.2, 0.21, 0.23];
    const names = this.stands.map((q) => q.sign.name);
    for (const q of [one.sign]) {
      const i = names.indexOf(q.name);
      const { m, rx, rz, dx, dz } = across(q.way, q.s, q.side), o = far - 0.5, x = m.x + rx * o, z = m.z + rz * o, y = m.y + high;
      for (const e of [-1, 1]) {
        const at = (a: number, b: number, h: number) => [x + dx * (e * wide * 0.5 + a) + rx * b, y + h, z + dz * (e * wide * 0.5 + a) + rz * b], w = 0.05;
        for (const [a, b] of [[[-w, -w], [w, -w]], [[w, -w], [w, w]], [[w, w], [-w, w]], [[-w, w], [-w, -w]]]) quad(at(a[0], a[1], -0.1), at(b[0], b[1], -0.1), at(b[0], b[1], 2.5), at(a[0], a[1], 2.5), post);
      }
      for (const face of [-1, 1]) {
        // (Read from either side: along to the right of whoever stands before it.)
        const f = board.length / 3, g = face * 0.04, r = face * q.side;
        for (const [a, b] of [[0, 0], [1, 0], [1, 1], [0, 1]]) { const d = (a - 0.5) * wide * r; board.push(x + dx * d + rx * g, y + 1.85 + b * tall, z + dz * d + rz * g); faces.push(rx * face, 0, rz * face); uvs.push(a, 1 - (i + 1 - b) / names.length); }
        tris.push(f, f + 1, f + 2, f, f + 2, f + 3);
      }
      const at = (a: number, b: number, h: number) => [x + dx * a + rx * b, y + h, z + dz * a + rz * b];
      quad(at(-wide / 2 - 0.08, -0.09, 2.4), at(wide / 2 + 0.08, -0.09, 2.4), at(wide / 2 + 0.08, 0.09, 2.44), at(-wide / 2 - 0.08, 0.09, 2.44), snow);
    }
    const made = (at: number[], to: number[], tri: number[]) => { const g = new BufferGeometry(); g.setAttribute('position', new BufferAttribute(new Float32Array(at), 3)); g.setAttribute('normal', new BufferAttribute(new Float32Array(to), 3)); g.setIndex(tri); return g; };
    const g = made(p, n, index), boards = made(board, faces, tris);
    g.setAttribute('aPaint', new BufferAttribute(new Float32Array(c), 3)); boards.setAttribute('uv', new BufferAttribute(new Float32Array(uvs), 2));
    this.paints ??= standPaints(names);
    for (const [shape, paint] of [[g, this.paints[0]], [boards, this.paints[1]]] as const) {
      const o = new Mesh(shape, paint);
      o.receiveShadow = o.castShadow = shape === g; o.matrixAutoUpdate = false; o.name = 'platform'; this.group.add(o);
    }
  }

  step(dt: number): void {
    this.clock += dt;
    this.now = [0, 1].map((k) => this.line.train(k, this.clock));
    this.now.forEach((t, k) => this.line.cars(t).forEach((c, i) => {
      const { mesh, lamp, dark } = this.cars[k][i];
      mesh.position.set(c.x, c.y, c.z);
      mesh.rotation.y = Math.atan2(-c.dz, c.dx); mesh.rotation.z = Math.asin(Math.max(-1, Math.min(1, c.dy)));
      // (White ahead, red behind; the first car's front is the east end.)
      lamp.value = (i === 0) === t.east ? 1 : -1;
      const into = this.darkAt(c.x, c.z) ? 1 : 0;
      dark.value = dt ? dark.value + (into - dark.value) * (1 - Math.exp(-2.5 * dt)) : into;
    }));
  }

  /** What is at a point, so high and so broad, against either train; none, `null`. */
  hit(x: number, y: number, z: number, r: number): Struck | null {
    for (const t of this.now) for (const c of this.line.cars(t)) {
      const ax = x - c.x, az = z - c.z;
      if (Math.abs(ax) > 20 || Math.abs(az) > 20 || y > c.y + CAR.high || y < c.y - 2.2) continue;
      const l = Math.hypot(c.dx, c.dz) || 1, dx = c.dx / l, dz = c.dz / l, u = ax * dx + az * dz, v = ax * -dz + az * dx, endways = CAR.half + r - Math.abs(u), aside = CAR.side + r - Math.abs(v);
      if (endways <= 0 || aside <= 0) continue;
      // (Always out to a side: pushed on ahead of it, one is run into again at the next moment.)
      const q = v < 0 ? -1 : 1, by = this.line.ways[t.way], a = this.line.point(t.way, Math.max(0, t.s - 5)), b = this.line.point(t.way, Math.min(by.long, t.s + 5)), m = Math.hypot(b.x - a.x, b.z - a.z) || 1, go = t.east ? t.speed : -t.speed;
      return { nx: -dz * q, nz: dx * q, out: aside, vx: ((b.x - a.x) / m) * go, vz: ((b.z - a.z) / m) * go };
    }
    return null;
  }
  /** Whether someone at a point is on the track a little way ahead of a moving train: whistled at. */
  ahead(x: number, y: number, z: number): boolean {
    return this.now.some((t) => {
      if (t.speed < 3) return false;
      for (let d = CAR.train; d < CAR.train + 190; d += 4) { const s = t.s + (t.east ? d : -d); if (s < 0 || s > this.line.ways[t.way].long) return false; const p = this.line.point(t.way, s); if (Math.hypot(p.x - x, p.z - z) < 4 && Math.abs(p.y - y) < 4) return true; }
      return false;
    });
  }
  /** How loud the nearer train is from a point, 0 to 1, and how hard it goes. */
  from(eye: Vector3): { loud: number; speed: number } {
    return this.now.reduce((best, t) => {
      const d = Math.min(...this.line.cars(t).map((c) => Math.hypot(c.x - eye.x, c.y - eye.y, c.z - eye.z))), loud = (1 / (1 + (d / 32) ** 2)) * Math.max(0, Math.min(1, (700 - d) / 200));
      return loud > best.loud ? { loud, speed: t.speed } : best;
    }, { loud: 0, speed: 0 });
  }

  private heard: { out: GainNode; horn: GainNode; engine: OscillatorNode; roll: GainNode; beat: OscillatorNode; c: AudioContext; all: AudioScheduledSourceNode[] } | null = null;
  private blown = -Infinity;
  /** Heard so loud, going so fast: its engine, and its wheels over the joints. */
  hear(loud: number, speed: number): void {
    try {
      if (!this.heard) {
        if (loud < 0.002) return;
        const c = sharedAudioContext(), out = c.createGain(), horn = c.createGain(), len = c.sampleRate, buf = c.createBuffer(1, len, len), d = buf.getChannelData(0);
        for (let i = 0, a = 1; i < len; i++) { a = (a * 48271) % 2147483647; d[i] = (a / 2147483647) * 2 - 1; }
        const noise = c.createBufferSource(), low = c.createBiquadFilter(), roll = c.createGain(), chop = c.createGain(), beat = c.createOscillator(), depth = c.createGain(), engine = c.createOscillator(), dull = c.createBiquadFilter(), hum = c.createGain();
        noise.buffer = buf; noise.loop = true; low.type = 'lowpass'; low.frequency.value = 520; roll.gain.value = 0;
        chop.gain.value = 0.75; beat.type = 'triangle'; beat.frequency.value = 1; depth.gain.value = 0.25;
        engine.type = 'sawtooth'; engine.frequency.value = 42; dull.type = 'lowpass'; dull.frequency.value = 170; hum.gain.value = 0.3;
        out.gain.value = 0; horn.gain.value = 0;
        noise.connect(low).connect(chop).connect(roll).connect(out); beat.connect(depth).connect(chop.gain); engine.connect(dull).connect(hum).connect(out); out.connect(c.destination);
        // Its horn: two notes a little apart.
        const notes = [370, 466].map((f) => { const o = c.createOscillator(), g = c.createGain(); o.type = 'sawtooth'; o.frequency.value = f; g.gain.value = 0.3; o.connect(g).connect(horn); return o; }), soft = c.createBiquadFilter();
        soft.type = 'lowpass'; soft.frequency.value = 1500; horn.connect(soft).connect(c.destination);
        const all = [noise, beat, engine, ...notes];
        for (const o of all) o.start();
        this.heard = { out, horn, engine, roll, beat, c, all };
      }
      const { out, engine, roll, beat, c } = this.heard, t = c.currentTime, k = speed / RUNS.speed;
      out.gain.setTargetAtTime(0.7 * loud, t, 0.12); roll.gain.setTargetAtTime(0.9 * k, t, 0.2); engine.frequency.setTargetAtTime(38 + 34 * k, t, 0.5); beat.frequency.setTargetAtTime(0.4 + 2.2 * k, t, 0.3);
    } catch { /* (No sound to be had: run without.) */ }
  }
  /** Its horn blown, so loud, and not again for some seconds. */
  blow(loud: number): void {
    if (!this.heard || loud <= 0) return;
    const { horn, c } = this.heard, t = c.currentTime;
    if (t - this.blown < 5) return;
    this.blown = t;
    const g = Math.min(0.22, 0.05 + loud * 0.3);
    horn.gain.cancelScheduledValues(t); horn.gain.setValueAtTime(0, t);
    for (const [at, v] of [[0.05, g], [0.7, g], [0.78, 0], [0.95, 0], [1, g], [1.9, g], [2.05, 0]]) horn.gain.linearRampToValueAtTime(v, t + at);
  }
  dispose(): void {
    for (const o of this.heard?.all ?? []) try { o.stop(); } catch { /* stopped already */ }
    this.heard?.out.disconnect(); this.heard?.horn.disconnect(); this.heard = null;
  }
}
/** What the platforms are painted with, by each point's own colour; and their names. */
function standPaints(names: string[]): [MeshStandardNodeMaterial, MeshStandardNodeMaterial] {
  const m = new MeshStandardNodeMaterial({ roughness: 0.95, metalness: 0, side: DoubleSide }), b = new MeshStandardNodeMaterial({ roughness: 0.6, metalness: 0, side: DoubleSide }), paint: N = varying(attribute('aPaint', 'vec3') as N), said: N = texture(written(names), uv());
  m.colorNode = paint; m.forceSinglePass = b.forceSinglePass = true;
  litAsLand(m, smoothstep(0.7, 0.85, paint.y));
  b.colorNode = said.rgb; b.emissiveNode = said.rgb.mul(smoothstep(0.15, 0.6, housesDusk as unknown as N)).mul(0.6);
  litAsLand(b, float(0));
  return [m, b];
}
interface Sign { name: string; way: Way; s: number; side: number }

/** The stations' names one under another, white on blue, as the country's are. */
function written(names: string[]): CanvasTexture {
  const c = document.createElement('canvas'), w = 512, h = 98;
  c.width = w; c.height = h * names.length;
  const g = c.getContext('2d')!;
  names.forEach((n, i) => {
    g.fillStyle = '#10306e'; g.fillRect(0, i * h, w, h);
    g.fillStyle = '#f2f4f6'; g.font = '600 62px "Helvetica Neue", Arial, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    g.fillText(n, w / 2, (i + 0.53) * h, w - 40);
  });
  const t = new CanvasTexture(c);
  t.colorSpace = SRGBColorSpace; t.anisotropy = 8;
  return t;
}

/** A car's shape, its front toward x: one outline carried along it, drawn in and down at the front; its bogies and what hangs under its floor; and half of the bellows to the other. `aKind`: 0 the body, 1 what is dark under and behind it. */
function carShape(): BufferGeometry {
  const at: number[] = [], kind: number[] = [], H = CAR.high, W = CAR.side;
  const tri = (a: number[], b: number[], c: number[], k: number) => { at.push(...a, ...b, ...c); kind.push(k, k, k); }, quad = (a: number[], b: number[], c: number[], d: number[], k: number) => { tri(a, b, c, k); tri(a, c, d, k); };
  const half: [number, number][] = [[W * 0.9, 0.42], [W, 0.72], [W, 2.55], [W * 0.93, 3.1], [W * 0.72, 3.6], [W * 0.36, H - 0.06], [0, H]], outline = [...half, ...half.slice(0, -1).reverse().map(([z, y]) => [-z, y] as [number, number])];
  const ring = (x: number, narrow: number, top: number, back: number) => outline.map(([z, y]) => [x - back * Math.max(0, (y - 1.5) / (H - 1.5)), y > 1.5 ? 1.5 + (y - 1.5) * top : y, z * narrow]);
  const E = CAR.half, rings = [ring(-E + 0.35, 1, 1, 0), ring(E - 2.1, 1, 1, 0), ring(E - 1.1, 0.985, 0.99, 0.35), ring(E - 0.35, 0.92, 0.95, 1), ring(E, 0.8, 0.9, 1.35)];
  for (let r = 1; r < rings.length; r++) for (let k = 0; k < outline.length; k++) { const a = rings[r - 1], b = rings[r], m = (k + 1) % outline.length; quad(a[k], b[k], b[m], a[m], 0); }
  const face = (r: number[][], turn: boolean) => { const last = r.length - 1; for (let k = 0; k < last / 2; k++) { const q = [r[k], r[k + 1], r[last - k - 1], r[last - k]]; if (turn) q.reverse(); quad(q[0], q[1], q[2], q[3], 0); } };
  face(rings[0], false); face(rings[rings.length - 1], true);
  const box = (x0: number, y0: number, z0: number, x1: number, y1: number, z1: number) => {
    quad([x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1], 1); quad([x1, y0, z0], [x0, y0, z0], [x0, y1, z0], [x1, y1, z0], 1); quad([x1, y0, z1], [x1, y0, z0], [x1, y1, z0], [x1, y1, z1], 1);
    quad([x0, y0, z0], [x0, y0, z1], [x0, y1, z1], [x0, y1, z0], 1); quad([x0, y1, z1], [x1, y1, z1], [x1, y1, z0], [x0, y1, z0], 1); quad([x0, y0, z0], [x1, y0, z0], [x1, y0, z1], [x0, y0, z1], 1);
  };
  box(-E - 0.45, 0.6, -W * 0.82, -E + 0.4, 3.45, W * 0.82);
  box(-5.6, 0.22, -W * 0.85, 4.8, 0.5, W * 0.85);
  for (const b of [-CAR.bogie, CAR.bogie]) {
    box(b - 1.75, 0.3, -1, b + 1.75, 0.66, 1);
    // (Its wheels, each of eight sides.)
    for (const x of [b - 1.1, b + 1.1]) for (const z of [-0.75, 0.75]) for (let k = 0; k < 8; k++) {
      const p = (e: number, o: number) => { const a = ((k + e) * Math.PI) / 4; return [x + Math.cos(a) * 0.42, 0.42 + Math.sin(a) * 0.42, z + o]; }, mid = (o: number) => [x, 0.42, z + o];
      tri(mid(0.07), p(0, 0.07), p(1, 0.07), 1); tri(mid(-0.07), p(1, -0.07), p(0, -0.07), 1); quad(p(0, 0.07), p(0, -0.07), p(1, -0.07), p(1, 0.07), 1);
    }
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new BufferAttribute(new Float32Array(at), 3)); g.setAttribute('aKind', new BufferAttribute(new Float32Array(kind), 1));
  g.computeVertexNormals();
  return g;
}

/** Its paint, by where on the car a point is: red, a band of windows, its doors pale, snow on its roof; lit inside after dark and in a tunnel. `lamp`: 1 its front lamps white, -1 red; `dark`, how far it is in a tunnel, where no day reaches it. */
function carPaint(lamp: N, dark: N): MeshStandardNodeMaterial {
  const m = new MeshStandardNodeMaterial({ roughness: 0.4, metalness: 0, side: DoubleSide }), P: N = varying(positionGeometry as N), under: N = varying(attribute('aKind', 'float') as N), x: N = P.x, y: N = P.y, z: N = P.z.abs();
  // (Each edge as soft as a point of the picture is broad, so that nothing of it flickers from afar.)
  const soft: N = max(max(fwidth(x), fwidth(y)), 0.012), within = (v: N, a: number, b: number): N => smoothstep(float(a).sub(soft), float(a).add(soft), v).mul(smoothstep(float(b).add(soft), float(b).sub(soft), v));
  const side: N = smoothstep(CAR.side * 0.88, CAR.side * 0.94, z).mul(smoothstep(11.6, 11.4, x)), E = CAR.half;
  const pillar: N = smoothstep(float(0.11).add(soft), float(0.11).sub(soft), x.add(40).div(1.9).fract().sub(0.5).abs().mul(1.9)).mul(smoothstep(0.5, 0.15, soft));
  const doors: N = within(x, -6.6, -5.2).add(within(x, 4.9, 6.3)).mul(within(y, 0.74, 2.95)).mul(side), split: N = smoothstep(0.035, 0.015, x.add(5.9).abs().min(x.sub(5.6).abs()));
  const band: N = within(y, 1.62, 2.62).mul(within(x, -E + 0.9, 11)).mul(side), pane: N = mix(band.mul(pillar.oneMinus()), within(y, 1.35, 2.7).mul(within(x, -6.42, -5.38).add(within(x, 5.08, 6.12))), doors).toVar();
  // Its front's own window, and the black about it.
  const nose: N = smoothstep(11.75, 11.95, x), screen: N = nose.mul(within(y, 1.75, 2.95)), mask: N = nose.mul(within(y, 1.5, 3.2));
  const lamps: N = smoothstep(E - 0.75, E - 0.6, x).mul(smoothstep(0.15, 0.11, y.sub(1.12).abs())).mul(smoothstep(0.17, 0.13, z.sub(0.72).abs()));
  const roof: N = smoothstep(3.28, 3.42, y).mul(nose.oneMinus()), foot: N = smoothstep(0.78, 0.74, y);
  let c: N = mix(vec3(0.56, 0.022, 0.02), vec3(0.11, 0.11, 0.12), foot);
  c = mix(c, vec3(0.66, 0.66, 0.64), within(y, 1.18, 1.3).mul(side)); c = mix(c, vec3(0.62, 0.62, 0.6), doors); c = mix(c, vec3(0.1, 0.1, 0.1), doors.mul(split));
  const glass: N = pane.max(screen);
  c = mix(c, vec3(0.03, 0.03, 0.035), band.mul(doors.oneMinus()).max(mask)); c = mix(c, vec3(0.045, 0.055, 0.065), glass); c = mix(c, vec3(...SNOW), roof); c = mix(c, vec3(0.045, 0.043, 0.042), under);
  const day: N = dark.mul(0.9).oneMinus(), body: N = under.oneMinus();
  m.colorNode = c.mul(day);
  m.roughnessNode = mix(mix(float(0.42), float(0.1), glass), float(0.9), roof.max(under));
  const inside: N = pane.mul(body).mul(smoothstep(0.15, 0.6, housesDusk as unknown as N).max(dark)), on: N = lamps.mul(body);
  m.emissiveNode = vec3(1, 0.82, 0.56).mul(inside).mul(1.1).add(mix(vec3(3.2, 0.06, 0.04), vec3(5, 4.7, 4), lamp.mul(0.5).add(0.5)).mul(on)).add(c.mul(vec3(1, 0.86, 0.66)).mul(dark).mul(0.3));
  m.forceSinglePass = true;
  litAsLand(m, roof.mul(body).mul(day));
  return m;
}
