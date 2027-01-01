/**
 * The real roads of the land (asked: "can you also lay down roads (with thin packed snow only or visible asphalt for paved roads) according
 * to the real data in the game world"): read from beside its slice (`lyngen/tools/roads.ts` writes them). Each is a strip laid on the ground: where
 * it is paved, asphalt, snow left along its edges and blown over it, its lines painted; elsewhere thin packed snow, two tracks worn in it;
 * and along both the bank the plough has thrown up. The marked hiking routes are laid the same way, as footpaths trodden in the snow. The ground under a road is brought down below it (`lower`), so that the two never cross.
 *
 * Where a road goes through the mountain it is a tunnel (`Bore`; asked: "any tunnels worth boring in this world to complete the paved
 * roads?"): a lit tube along the road's line, a concrete mouth at each end, the ground kept over it and left out only across its mouths. The
 * land has one height at each place, so one in a tunnel is on its floor only once gone in by a mouth (`goIn`), until out by one.
 */
import { BufferAttribute, BufferGeometry, DoubleSide, Group, Mesh } from 'three';
import { MeshBasicNodeMaterial, MeshStandardNodeMaterial } from 'three/webgpu';
import type { TrainFile } from './slopeTrain';
import { litAsLand, SNOW } from '../src/render/siteMaterial';
import { laidLines, ROAD_RANK, type RoadFile } from './slopeRoadLines';
import { attribute, float, fwidth, mix, mx_noise_float, positionWorld, smoothstep, varying, vec2, vec3 } from 'three/tsl';

type N = any;
/** (`over`: which is on top, and is ridden on, where two lie over one another, the higher (`Laid`); `into` and `onto`: which way the road comes into this piece of it and goes on from it, so that the strips of two meet edge to edge.) */
interface Road { paved: boolean; bridge: boolean; /** The railway. */ rail: boolean; half: number; bank: number; rank: number; over: number; x: Float32Array; z: Float32Array; y: Float32Array; on: Float32Array; into: [number, number] | null; onto: [number, number] | null }
/** What lies nearest a point: how far off its middle is, to which side; its height there; and the road. */
export interface OnRoad { off: number; y: number; road: Road; x: number; z: number }

/** One in a tunnel: how far from its middle, which way that is, its floor, how far along; and how long it is. */
export interface InBore { off: number; side: number; y: number; s: number; dx: number; dz: number; x: number; z: number; road: Bore }
interface Bore extends Road { closed: boolean; shutStart: boolean }

const CELL = 48;
/** And those a point is asked about in, metres (`by`); how far off a road's edge its stretches are kept in the squares' lists, and in those for what is asked close by one only. */
const SMALL = 8, BY = 12, BESIDE = 3.5;
/** A stretch of a road as a point is asked of it: its first end, how far it goes on and that squared, and whether it is the road's last either way. */
interface Stretch { road: Road; i: number; ax: number; az: number; dx: number; dz: number; long: number; ends: boolean }
/** What a strip is, for its material (`aRoad`): packed snow 0, asphalt 1, the same in a tunnel 2; a footpath, the railway, and that in a tunnel. */
const TROD = -1, RAILS = -3, BORED_RAILS = -4;
/** A built bridge (`spans`): how far past its road its walls stand, how thick they and its deck are, and from pier to pier. */
const SPAN = { past: 0.9, wall: 0.28, deck: 1, pier: 15 };
/** A tunnel: how much broader than its road, how high; how far its mouth's concrete stands out before it and goes back; and how far to its sides. */
const TUBE = { more: 0.7, wall: 2.4, high: 5.4, out: 6, back: 10, wing: 5, top: 7.4 };
/** How far past a road's edge its bank goes, and its foot under the ground; and how far down the ground under it is brought. */
const BANK = 1.1, FOOT = 3.4, UNDER = 0.9;

export class Roads {
  private readonly roads: Road[] = [];
  private readonly cells = new Map<number, number[]>();
  private readonly bores: Bore[] = [];
  private readonly boreCells = new Map<number, number[]>();
  private readonly paint: MeshStandardNodeMaterial;
  private readonly alone = new Map<number, boolean>();
  private readonly tube = tubeMaterial();
  private readonly stone = stoneMaterial();
  /** Whether the one riding is in a tunnel (`goIn`): its floor is then the ground about it. */
  private within: InBore | null = null;
  /**
   * Where the one riding was last, and how high. The land has one height at each place, and where a bridge goes over a road, or over the
   * ground, it is the one the rider is on: come to from above, the bridge; from under it, what lies there.
   */
  private rider = { x: Infinity, z: 0, y: 0 };
  /** Whether its bridges are built (`spans`), or only the road and its snow carried across. */
  private readonly built: boolean;

  constructor(file: RoadFile & { trains?: TrainFile }, ox: number, oz: number, private readonly clear: (x: number, z: number) => boolean) {
    this.built = !!file.rivers;
    this.paint = roadMaterial(this.built ? [0.7, 0.7, 0.68] : [0.62, 0.42, 0.06], this.built ? 2.6 : 3.1);
    // (Their bends rounded, and those that go on from one another made to meet, `slopeRoadLines.ts`.)
    for (const r of laidLines(file)) {
      const { x, z, y } = r, n = x.length, on = new Float32Array(n);
      // (How far along the whole road, not this piece of it, for its painted lines to go on over the joints; a tunnel's from its own mouth.)
      on[0] = r.bore ? 0 : r.from;
      for (let i = 0; i < n; i++) { x[i] -= ox; z[i] -= oz; if (i) on[i] = on[i - 1] + Math.hypot(x[i] - x[i - 1], z[i] - z[i - 1]); }
      const { into, onto } = r;
      if (r.bore) {
        // (Shut, where it goes out past the land's edge: at whichever of its ends is further from the middle of it.)
        const closed = r.bore === 2, bore: Bore = { paved: r.k !== 'R', rail: r.k === 'R', bridge: false, half: r.width / 2, bank: 0, rank: 4, over: 4, x, z, y, on, into, onto, closed, shutStart: closed && Math.hypot(x[0] + ox, z[0] + oz) > Math.hypot(x[n - 1] + ox, z[n - 1] + oz) }, id = this.bores.push(bore) - 1, reach = 16;
        for (let i = 1; i < n; i++) for (let q = Math.floor((Math.min(z[i], z[i - 1]) - reach) / CELL); q <= Math.floor((Math.max(z[i], z[i - 1]) + reach) / CELL); q++) for (let p = Math.floor((Math.min(x[i], x[i - 1]) - reach) / CELL); p <= Math.floor((Math.max(x[i], x[i - 1]) + reach) / CELL); p++) {
          const key = this.key(p, q), list = this.boreCells.get(key), seg = id * 65536 + i;
          if (list) list.push(seg); else this.boreCells.set(key, [seg]);
        }
        continue;
      }
      const id = this.roads.push({ paved: r.paved, bridge: r.bridge, rail: r.k === 'R', half: r.width / 2, bank: r.bridge ? 0 : r.k === 'R' ? 0.16 : r.k === 'T' ? 0.2 : r.k === 'G' ? 0.18 : r.width > 6.1 ? 0.42 : 0.3, rank: ROAD_RANK[r.k] ?? 0, over: r.over, x, z, y, on, into, onto }) - 1, reach = r.width / 2 + BY;
      for (let i = 1; i < n; i++) {
        const seg = id * 65536 + i, x0 = Math.floor((Math.min(x[i], x[i - 1]) - reach) / CELL), x1 = Math.floor((Math.max(x[i], x[i - 1]) + reach) / CELL), z0 = Math.floor((Math.min(z[i], z[i - 1]) - reach) / CELL), z1 = Math.floor((Math.max(z[i], z[i - 1]) + reach) / CELL);
        for (let q = z0; q <= z1; q++) for (let p = x0; p <= x1; p++) {
          // (Of a long straight, only the squares it goes by.)
          const mx = (p + 0.5) * CELL, mz = (q + 0.5) * CELL;
          if (this.from(this.roads[id], i, mx, mz) > reach + CELL * 0.71) continue;
          const key = this.key(p, q), list = this.cells.get(key);
          if (list) list.push(seg); else this.cells.set(key, [seg]);
        }
      }
    }
  }
  /** (Within thirty bits, which a browser keeps as a whole number: larger, each was looked up as a fraction is, several times as slowly.) */
  private key(p: number, q: number) { return (q + 16384) * 32768 + p + 16384; }
  private t = 0;
  /** How far a point is from a road's `i`th stretch; `t`, how far along that is, left behind. */
  private from(r: Road, i: number, x: number, z: number) {
    const ax = r.x[i - 1], az = r.z[i - 1], dx = r.x[i] - ax, dz = r.z[i] - az, t = (this.t = Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz || 1))));
    // (No `hypot`, which is slow: this is asked a great many times as a road is laid.)
    const u = x - ax - dx * t, v = z - az - dz * t;
    return Math.sqrt(u * u + v * v);
  }
  /**
   * The stretches of road that may be within `reach` of a point, in the order they were laid. Of a square of `CELL` metres, those by the point's own
   * small square alone, picked out when first asked for: a tile of the ground asks at each of its points, and again about each for its slopes, nearly
   * all of them by no road, and going over every stretch of the large square for each was most of what laying a tile took. A minute after
   * coming down by parachute on the Ahr the ground about was still being laid.
   */
  private by(x: number, z: number, reach: number): Stretch[] | null {
    const p = Math.floor(x / CELL), q = Math.floor(z / CELL);
    // (Asked point after point, nearly always of the square last asked of.)
    if (p !== this.lastP || q !== this.lastQ) {
      const key = this.key(p, q), list = this.cells.get(key);
      let here = list ? this.squares.get(key) : null;
      if (list && !here) this.squares.set(key, (here = { all: list.map((seg) => this.stretch(seg)), beside: [], about: [] }));
      this.lastP = p; this.lastQ = q; this.lastSquare = here ?? null;
    }
    const here = this.lastSquare;
    if (!here || reach > BY) return here && here.all;
    const n = CELL / SMALL, a = Math.min(n - 1, Math.floor((x - p * CELL) / SMALL)), b = Math.min(n - 1, Math.floor((z - q * CELL) / SMALL)), k = b * n + a, far = reach > BESIDE ? BY : BESIDE, lists = reach > BESIDE ? here.about : here.beside;
    return (lists[k] ??= here.all.filter(({ road, i }) => this.from(road, i, p * CELL + (a + 0.5) * SMALL, q * CELL + (b + 0.5) * SMALL) <= road.half + far + SMALL * 0.71));
  }
  private readonly squares = new Map<number, { all: Stretch[]; beside: Stretch[][]; about: Stretch[][] }>();
  private lastP = NaN; private lastQ = NaN; private lastSquare: { all: Stretch[]; beside: Stretch[][]; about: Stretch[][] } | null = null;
  private readonly stretches = new Map<number, Stretch>();
  private stretch(seg: number): Stretch {
    let s = this.stretches.get(seg);
    if (!s) {
      const road = this.roads[Math.floor(seg / 65536)], i = seg % 65536, ax = road.x[i - 1], az = road.z[i - 1], dx = road.x[i] - ax, dz = road.z[i] - az;
      this.stretches.set(seg, (s = { road, i, ax, az, dx, dz, long: dx * dx + dz * dz || 1, ends: i === 1 || i === road.x.length - 1 }));
    }
    return s;
  }
  /** The road a point is on or nearest beside, by its edge, within `reach` of that; the greater where two are ridden over at once. */
  at(x: number, z: number, reach = 0, bridges = true, but?: Road): OnRoad | null {
    const list = this.by(x, z, reach);
    if (!list) return null;
    let best: Road | null = null, bestAt = 0, bestT = 0, bestOff = 0, least = reach;
    for (let k = 0; k < list.length; k++) {
      const { road, i, ax, az, dx, dz, long, ends } = list[k];
      if (road === but || (!bridges && road.bridge)) continue;
      const t = Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / long)), u = x - ax - dx * t, v = z - az - dz * t, far = u * u + v * v, most = road.half + least;
      // (Further off than the best so far can be bettered from: most are.)
      if (far > most * most * 1.000001 + 1e-9) continue;
      const off = Math.sqrt(far);
      // (Under it by more than a wheel's height: not there for the one riding. Over it, or nobody near, before whatever it crosses.)
      if (road.bridge && Math.abs(this.rider.x - x) < 60 && Math.abs(this.rider.z - z) < 60 && this.rider.y < road.y[i - 1] + (road.y[i] - road.y[i - 1]) * t - 2) continue;
      // (Past a road's end, only where there is no other: about where a side road ends, on the middle of a road going uphill, all had been level with that end, and a step to be driven over.)
      const past = Math.max(-0.01 * (road.bridge ? road.over + 6 : road.over), off - road.half) + (ends && ((t === 0 && i === 1) || (t === 1 && i === road.x.length - 1)) ? 0.1 : 0);
      // (Of two that are as good, the nearer: on a road all its stretches near by are. Taking the first, the road had stayed level some way past
      // each of its points going uphill, and then stepped up by as much as forty centimetres, where it was drawn even.)
      if (past < least || (best && past === least && off < bestOff)) { least = past; best = road; bestAt = i; bestT = t; bestOff = off; }
    }
    if (!best || !this.clear(x, z)) return null;
    const i = bestAt, t = bestT, r = best;
    return { off: bestOff, y: r.y[i - 1] + (r.y[i] - r.y[i - 1]) * t, road: r, x: r.x[i - 1] + (r.x[i] - r.x[i - 1]) * t, z: r.z[i - 1] + (r.z[i] - r.z[i - 1]) * t };
  }
  /**
   * Where the road at a point goes, for a buggy to follow (`Drive.follows`): a point of it `look` metres on the way (`dx`, `dz`), as far to
   * its side as the one asking is now, and no nearer its edge than a wheel has room. Nothing, off the roads, or going across one.
   */
  ahead(x: number, z: number, y: number, dx: number, dz: number, look: number): { x: number; z: number } | null {
    const bore = this.within, here = bore ? this.boreAt(x, z, 14) : this.at(x, z, 0.6);
    if (!here || here.road.rank < 0 || Math.abs(here.y - y) > 2.5) return null;
    // (Which way it goes there: from a point of it a little back to one a little on.)
    const on = (u: number) => (bore ? this.boreAt(x + dx * u, z + dz * u, 24) : this.at(x + dx * u, z + dz * u, 9)), a = on(-3), b = on(3), p = on(look), q = on(look + 5);
    if (!a || !b || !p) return null;
    const way = (m: { x: number; z: number }, n: { x: number; z: number }): [number, number] | null => { const u = n.x - m.x, v = n.z - m.z, l = Math.hypot(u, v); return l > 0.5 ? [u / l, v / l] : null; };
    const w = way(a, b), e = (q && way(p, q)) ?? w;
    if (!w || !e || w[0] * dx + w[1] * dz < 0.75) return null;
    const room = Math.max(0, here.road.half - 1.3), side = Math.max(-room, Math.min(room, (x - here.x) * w[1] - (z - here.z) * w[0]));
    return { x: p.x + e[1] * side, z: p.z - e[0] * side };
  }
  /**
   * A building stood clear of the roads: the registers have some fifty with a corner in one, and more since the roads are drawn broader than
   * they are (`roadWidth`). Put straight out from its middle, by no more than a few metres; nothing, where it would stand in one even so.
   */
  clearOf<H extends { x: number; z: number; way: number; long: number; broad: number }>(h: H): H | null {
    const c = Math.cos(h.way), s = Math.sin(h.way), deepest = (x0: number, z0: number) => {
      let deep = 0, ux = 0, uz = 0;
      for (const u of [-0.5, -0.25, 0, 0.25, 0.5]) for (const v of [-0.5, 0, 0.5]) {
        const x = x0 + c * u * h.long - s * v * h.broad, z = z0 + s * u * h.long + c * v * h.broad, r = this.at(x, z, 0);
        if (r && r.road.rank > 0 && r.road.half - r.off > deep) { const l = Math.hypot(x0 - r.x, z0 - r.z) || 1; deep = r.road.half - r.off; ux = (x0 - r.x) / l; uz = (z0 - r.z) / l; }
      }
      return { deep, ux, uz };
    };
    let { x, z } = h, d = deepest(x, z);
    if (d.deep < 0.1) return h;
    for (let k = 0; k < 6 && d.deep > 0.05; k++) { x += d.ux * (d.deep + 0.6); z += d.uz * (d.deep + 0.6); d = deepest(x, z); }
    return d.deep > 0.05 || Math.hypot(x - h.x, z - h.z) > 7 ? null : { ...h, x, z };
  }
  /** The nearest road for driving on, no footpath, within `reach` of a point: where on it, and which way it goes. */
  nearest(x: number, z: number, reach: number, paved = false): { x: number; z: number; way: number; paved: boolean } | null {
    let best: { x: number; z: number; way: number; paved: boolean } | null = null, least = reach;
    for (const r of this.within ? [...this.roads, this.within.road] : this.roads) if (r.rank >= 0 && !r.rail && (r.paved || !paved)) for (let i = 1; i < r.x.length; i++) {
      if (Math.abs(r.x[i] - x) > least + 200 || Math.abs(r.z[i] - z) > least + 200) continue;
      const d = this.from(r, i, x, z);
      if (d < least) { least = d; best = { x: r.x[i - 1] + (r.x[i] - r.x[i - 1]) * this.t, z: r.z[i - 1] + (r.z[i] - r.z[i - 1]) * this.t, way: Math.atan2(r.x[i] - r.x[i - 1], r.z[i] - r.z[i - 1]), paved: r.paved }; }
    }
    return best;
  }
  /**
   * The height of a road's strip and its banks at a point, `ground` the snow's about it; `NaN` off them. The banks out to their feet, as they are
   * drawn (`across`): ridden no further than their crests, what lay past them was the ground as it is brought down under a road
   * (`lower`), a ditch not to be seen with a wall a metre and more high up to the road. (Reported: "The road banks are somehow very
   * hard to drive over to enter the roads on buggy when coming from the snowfields".)
   */
  surface(x: number, z: number, ground: (x: number, z: number) => number): number {
    const r = this.at(x, z, FOOT);
    if (!r) return NaN;
    const { road } = r, past = r.off - road.half;
    if (past <= 0.15) return r.y + 0.03;
    if (road.bridge) return past < BANK ? r.y : NaN;
    const k = Math.min(1, (past - 0.15) / (BANK - 0.15)), top = r.y + 0.03 + (road.bank - 0.03) * k * k * (3 - 2 * k);
    if (past < BANK) return top;
    const out = (road.half + FOOT) / r.off, fx = r.x + (x - r.x) * out, fz = r.z + (z - r.z) * out, other = this.at(fx, fz, 0.4, true, road);
    const here = ground(x, z), foot = other ? other.y : ground(fx, fz), line = top + (foot - top) * ((past - BANK) / (FOOT - BANK));
    return line === line ? (here > line ? here : line) : here;
  }
  /** The tunnel under (or about) a point, along it or just before its mouths: `s` less than nothing before the first, more than its length past the last. */
  boreAt(x: number, z: number, reach: number): InBore | null {
    let best: InBore | null = null, least = reach;
    for (const seg of this.boreCells.get(this.key(Math.floor(x / CELL), Math.floor(z / CELL))) ?? []) {
      const r = this.bores[Math.floor(seg / 65536)], i = seg % 65536, long = r.on[i] - r.on[i - 1] || 1, dx = (r.x[i] - r.x[i - 1]) / long, dz = (r.z[i] - r.z[i - 1]) / long;
      const u = (x - r.x[i - 1]) * dx + (z - r.z[i - 1]) * dz, v = Math.max(i === 1 ? -Infinity : 0, Math.min(i === r.x.length - 1 ? Infinity : long, u)), px = r.x[i - 1] + dx * v, pz = r.z[i - 1] + dz * v, off = Math.hypot(x - px, z - pz);
      if (off >= least) continue;
      least = off;
      const t = Math.max(0, Math.min(1, v / long));
      best = { off, side: (x - px) * -dz + (z - pz) * dx < 0 ? -1 : 1, y: r.y[i - 1] + (r.y[i] - r.y[i - 1]) * t, s: r.on[i - 1] + v, dx, dz, x: px, z: pz, road: r };
    }
    return best;
  }
  /** The one riding, at a point and a height: gone into a tunnel by its mouth, or in it, held between its walls; or not in one. */
  goIn(x: number, z: number, y: number) : { x: number; z: number; touched: boolean; dx: number; dz: number } | null {
    this.rider.x = x; this.rider.z = z; this.rider.y = y;
    const b = this.boreCells.size ? this.boreAt(x, z, 14) : null, long = b ? b.road.on[b.road.on.length - 1] : 0;
    if (!b || b.s < -TUBE.out || b.s > long + TUBE.out || (!this.within && (b.off > b.road.half + 0.6 || Math.abs(y - b.y) > 3 || b.road.closed))) { this.within = null; return null; }
    this.within = b;
    const most = b.road.half - 0.25;
    if (b.off <= most) return { x, z, touched: false, dx: b.dx, dz: b.dz };
    const k = most / b.off;
    return { x: b.x + (x - b.x) * k, z: b.z + (z - b.z) * k, touched: true, dx: b.dx, dz: b.dz };
  }
  /** The floor of the tunnel ridden in, about there; `NaN`, not in one. */
  floor(x: number, z: number): number { return this.within ? this.boreAt(x, z, 60)?.y ?? this.within.y : NaN; }
  /** Whether a point of the railway is in a tunnel: what goes through it, and not the one riding. */
  railBored(x: number, z: number): boolean { const b = this.boreAt(x, z, 1.5); return !!b?.road.rail && b.s > 0 && b.s < b.road.on[b.road.on.length - 1]; }
  /** The eye, kept within the tunnel it is in, clear of its walls and its roof; and how dark it is there, by how far in. */
  eyeIn(p: { x: number; y: number; z: number }): number {
    const b = this.within && this.boreAt(p.x, p.z, 60);
    if (!b) return 0;
    const long = b.road.on[b.road.on.length - 1], deep = Math.min(b.s, long - b.s);
    if (deep < -TUBE.out) return 0;
    const most = b.road.half + TUBE.more - 0.5;
    if (b.off > most) { p.x = b.x + ((p.x - b.x) * most) / b.off; p.z = b.z + ((p.z - b.z) * most) / b.off; }
    p.y = Math.min(Math.max(p.y, b.y + 0.5), b.y + (TUBE.high - 0.7) - 1.6 * (Math.min(b.off, most) / most) ** 2);
    return Math.max(0, Math.min(1, (deep + 4) / 34));
  }
  /** Whether a square of the ground lies across a tunnel's mouth, and is left out. */
  mouthAt(x: number, z: number, cell: number): boolean {
    if (!this.boreCells.size) return false;
    const c = this.boreAt(x + cell / 2, z + cell / 2, 12);
    if (!c || c.off > c.road.half + TUBE.more + 0.4 + cell * 0.71) return false;
    const long = c.road.on[c.road.on.length - 1], at = [[0, 0], [1, 0], [0, 1], [1, 1]].map(([a, b]) => (x + a * cell) * c.dx + (z + b * cell) * c.dz - (x + cell / 2) * c.dx - (z + cell / 2) * c.dz + c.s);
    // (Its points are four metres apart as it is cut, and those between them midway in height: so all that lies between two of them there.)
    const a = Math.min(...at), b = Math.max(...at);
    return (a < 6 && b > -6) || (a < long + 6 && b > long - 6);
  }

  /** Snow on it (1), or none (0): asphalt is bare but for its edges. */
  snowAt(x: number, z: number): number { if (this.within) return 1; const r = this.at(x, z); return r?.road.paved && r.off < r.road.half - 0.35 ? 0.3 : 1; }

  /** A lattice's heights with what lies under the roads brought down below them; the same array, if none is there. */
  lower(d: Float32Array, nx: number, nz: number, x0: number, z0: number, cell: number): Float32Array {
    let out = d;
    for (let q = Math.floor(z0 / CELL); q <= Math.floor((z0 + nz * cell) / CELL); q++) for (let p = Math.floor(x0 / CELL); p <= Math.floor((x0 + nx * cell) / CELL); p++) {
      if (!this.cells.has(this.key(p, q))) continue;
      for (let j = Math.max(0, Math.ceil((q * CELL - z0) / cell)); j < nz && z0 + j * cell < (q + 1) * CELL; j++) for (let i = Math.max(0, Math.ceil((p * CELL - x0) / cell)); i < nx && x0 + i * cell < (p + 1) * CELL; i++) {
        const x = x0 + i * cell, z = z0 + j * cell;
        if (this.covers(x, z, d[j * nx + i]) !== null) continue;
        const r = this.at(x, z, 11, false);
        if (!r) continue;
        // (Level under it; from there up as steep as a cutting's side, until it is the land's own.)
        const past = Math.max(0, r.off - r.road.half - Math.max(1.6, cell * 0.5)), most = r.y - UNDER + past * 0.85, k = j * nx + i;
        if (d[k] > most) { if (out === d) out = d.slice(); out[k] = most; }
      }
    }
    // (Over a tunnel, snow enough to cover it, where the hill by its mouth is lower than its roof.)
    if (this.boreCells.size) for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
      const y = this.covers(x0 + i * cell, z0 + j * cell, d[j * nx + i]);
      if (y !== null && y !== d[j * nx + i]) { if (out === d) out = d.slice(); out[j * nx + i] = y; }
    }
    return out;
  }
  /** The ground over a tunnel: as high as it is, or as covers it; `null` where there is none under it. */
  private covers(x: number, z: number, y: number): number | null {
    if (!this.boreCells.has(this.key(Math.floor(x / CELL), Math.floor(z / CELL)))) return null;
    const b = this.boreAt(x, z, 12);
    if (!b || b.s < 0 || b.s > b.road.on[b.road.on.length - 1]) return null;
    return Math.max(y, b.y + TUBE.high + 0.9 - Math.max(0, b.off - b.road.half - 2) * 0.8);
  }

  /** The tunnels' parts in a square of the land: their tubes, floors and mouths. */
  bored(x0: number, z0: number, size: number): Group | null {
    const seen = new Set<number>();
    if (!this.boreCells.size) return null;
    for (let q = Math.floor(z0 / CELL); q <= Math.floor((z0 + size) / CELL); q++) for (let p = Math.floor(x0 / CELL); p <= Math.floor((x0 + size) / CELL); p++) for (const s of this.boreCells.get(this.key(p, q)) ?? []) seen.add(s);
    if (!seen.size) return null;
    const mine = (x: number, z: number) => x >= x0 && x < x0 + size && z >= z0 && z < z0 + size;
    const T = { p: [] as number[], a: [] as number[], i: [] as number[] }, F = { p: [] as number[], n: [] as number[], a: [] as number[], i: [] as number[] }, C = { p: [] as number[], n: [] as number[], c: [] as number[], i: [] as number[] };
    // The tube's shape across: up its walls and over in an arch.
    const shape = (h: number) => { const w = h + TUBE.more, out: [number, number][] = [[-w, -0.1], [-w, TUBE.wall]]; for (let k = 1; k < 12; k++) { const a = Math.PI * (1 - k / 12); out.push([Math.cos(a) * w, TUBE.wall + Math.sin(a) * (TUBE.high - TUBE.wall)]); } out.push([w, TUBE.wall], [w, -0.1]); return out; };
    for (const seg of [...seen].sort((a, b) => a - b)) {
      const r = this.bores[Math.floor(seg / 65536)], i = seg % 65536, last = r.x.length - 1, long = r.on[last], S = shape(r.half), l = r.on[i] - r.on[i - 1];
      if (l < 0.01) continue;
      const way = (k: number): [number, number] => { const m = r.on[k] - r.on[k - 1] || 1; return [(r.x[k] - r.x[k - 1]) / m, (r.z[k] - r.z[k - 1]) / m]; }, own = way(i), before = i > 1 ? way(i - 1) : r.into ?? own, after = i < last ? way(i + 1) : r.onto ?? own;
      const ring = (u: number) => {
        const t = Math.max(0, Math.min(1, u / l)); let dx = ((before[0] + own[0]) / 2) * (1 - t) + ((own[0] + after[0]) / 2) * t, dz = ((before[1] + own[1]) / 2) * (1 - t) + ((own[1] + after[1]) / 2) * t;
        const m = Math.hypot(dx, dz) || 1; dx /= m; dz /= m;
        const x = r.x[i - 1] + own[0] * u, z = r.z[i - 1] + own[1] * u, y = r.y[i - 1] + (r.y[i] - r.y[i - 1]) * t, s = r.on[i - 1] + u, open = Math.min(r.closed && r.shutStart ? 1e4 : s, r.closed && !r.shutStart ? 1e4 : long - s), at = T.p.length / 3, fl = F.p.length / 3;
        for (const [o, h] of S) { T.p.push(x - dz * o, y + h, z + dx * o); T.a.push(o, s, h, open); }
        for (const o of [-r.half - TUBE.more, -r.half, 0, r.half, r.half + TUBE.more]) { F.p.push(x - dz * o, y + (Math.abs(o) > r.half ? 0.14 : 0.02), z + dx * o); F.n.push(0, 1, 0); F.a.push(o, s, r.half, r.rail ? BORED_RAILS : 2); }
        return [at, fl];
      };
      // (Of a shut one, only its first few metres, to its door.)
      const from = i === 1 ? -TUBE.out : 0, to = i === last ? l + TUBE.out : l, n = Math.max(1, Math.ceil((to - from) / 8));
      for (let k = 0; k < n; k++) {
        const a = from + ((to - from) * k) / n, b = from + ((to - from) * (k + 1)) / n, m = (a + b) / 2, s = r.on[i - 1] + m;
        if (!mine(r.x[i - 1] + own[0] * m, r.z[i - 1] + own[1] * m) || (r.closed && (r.shutStart ? long - s : s) > 9)) continue;
        const [p, f] = ring(a), [q, g] = ring(b);
        for (let e = 0; e < S.length - 1; e++) T.i.push(p + e, p + e + 1, q + e, p + e + 1, q + e + 1, q + e);
        for (let e = 0; e < 4; e++) F.i.push(f + e, f + e + 1, g + e, f + e + 1, g + e + 1, g + e);
      }
      for (const end of [0, 1]) {
        if (i !== (end ? last : 1) || (r.closed && end === (r.shutStart ? 0 : 1))) continue;
        const x = r.x[end ? last : 0], z = r.z[end ? last : 0], y = r.y[end ? last : 0], dx = end ? own[0] : -own[0], dz = end ? own[1] : -own[1];
        if (mine(x, z)) this.mouth(C, S, r.half + TUBE.wing, x, y, z, dx, dz, r.closed);
      }
    }
    if (!T.i.length && !C.i.length) return null;
    const g = new Group(), add = (B: { p: number[]; i: number[]; n?: number[]; a?: number[]; c?: number[] }, name: string, m: Mesh['material']) => {
      if (!B.i.length) return;
      const o = new BufferGeometry(); o.setAttribute('position', new BufferAttribute(new Float32Array(B.p), 3));
      if (B.n) o.setAttribute('normal', new BufferAttribute(new Float32Array(B.n), 3));
      if (B.a) o.setAttribute(name, new BufferAttribute(new Float32Array(B.a), 4));
      if (B.c) o.setAttribute('color', new BufferAttribute(new Float32Array(B.c), 3));
      o.setIndex(B.i);
      const mesh = new Mesh(o, m); mesh.matrixAutoUpdate = false; mesh.name = 'tunnel'; mesh.receiveShadow = !!B.n; g.add(mesh);
    };
    add(T, 'aBore', this.tube); add(F, 'aRoad', this.paint); add(C, '', this.stone);
    g.name = 'tunnel';
    return g;
  }
  /** A tunnel's mouth, looking out along (`dx`, `dz`): its front with the arch in it, and its top and sides, snow lying on it; a door in it, if it is shut. */
  private mouth(C: { p: number[]; n: number[]; c: number[]; i: number[] }, S: [number, number][], w: number, x: number, y: number, z: number, dx: number, dz: number, shut: boolean) {
    const at = (o: number, h: number, d: number): [number, number, number] => [x - dz * o + dx * d, y + h, z + dx * o + dz * d];
    const quad = (a: number[], b: number[], c: number[], d: number[], n: number[], k: number[]) => { const f = C.p.length / 3; C.p.push(...a, ...b, ...c, ...d); for (let e = 0; e < 4; e++) { C.n.push(...n); C.c.push(...k); } C.i.push(f, f + 1, f + 2, f, f + 2, f + 3); };
    const grey = [0.3, 0.3, 0.29], dark = [0.2, 0.2, 0.2], snow: number[] = SNOW, o = TUBE.out, b = -TUBE.back, top = TUBE.top, out = [dx, 0, dz], side = [-dz, 0, dx];
    // Each stretch of the arch joined to where a line out from its middle meets the front's edge.
    const edge = ([p, h]: [number, number]): [number, number] => { const u = p, v = Math.max(0.001, h - 1), k = Math.min(w / Math.max(0.001, Math.abs(u)), (top - 1) / v); return h < 1 ? [Math.sign(p) * w, -1.5] : [u * k, 1 + v * k]; };
    for (let k = 0; k < S.length - 1; k++) {
      const A = edge(S[k]), B = edge(S[k + 1]);
      quad(at(S[k][0], S[k][1], o), at(S[k + 1][0], S[k + 1][1], o), at(B[0], B[1], o), at(A[0], A[1], o), out, grey);
      // (The corner between a side and the top, which that line cuts off.)
      if (Math.abs(A[0]) !== Math.abs(B[0]) && A[1] !== B[1]) { const c = at(Math.sign(A[0] + B[0]) * w, top, o); quad(at(A[0], A[1], o), at(B[0], B[1], o), c, c, out, grey); }
    }
    quad(at(-w, top, o), at(w, top, o), at(w, top, b), at(-w, top, b), [0, 1, 0], snow);
    quad(at(-w, top + 0.35, o - 0.2), at(w, top + 0.35, o - 0.2), at(w, top, o + 0.05), at(-w, top, o + 0.05), out, snow);
    quad(at(-w, top + 0.35, o - 0.2), at(w, top + 0.35, o - 0.2), at(w, top + 0.35, b), at(-w, top + 0.35, b), [0, 1, 0], snow);
    for (const q of [-1, 1]) quad(at(q * w, -1.5, o), at(q * w, top, o), at(q * w, top, b), at(q * w, -1.5, b), side.map((v) => v * q), dark);
    if (shut) for (let k = 1; k < S.length - 2; k++) quad(at(S[0][0], -0.1, 1), at(S[k][0], S[k][1], 1), at(S[k + 1][0], S[k + 1][1], 1), at(S[S.length - 1][0], -0.1, 1), out, [0.1, 0.13, 0.11]);
  }

  /** The strips over a square of the land, `size` across from (`x0`, `z0`), raised by `lift`; none, nothing. Their banks are given point by point to `bank`, which way each leans with it, and by threes to `tri`: they are the ground's own snow. */
  *mesh(x0: number, z0: number, size: number, lift: number, heightAt: (x: number, z: number) => number, bank: (x: number, y: number, z: number, lx: number, lz: number) => number, tri: (a: number, b: number, c: number) => void): Generator<void, Mesh | null> {
    let laid = 0;
    const seen = new Set<number>(), pos: number[] = [], nrm: number[] = [], own: number[] = [], index: number[] = [];
    for (let q = Math.floor(z0 / CELL); q <= Math.floor((z0 + size) / CELL); q++) for (let p = Math.floor(x0 / CELL); p <= Math.floor((x0 + size) / CELL); p++) for (const s of this.cells.get(this.key(p, q)) ?? []) seen.add(s);
    // (A little at a time: in a village it is long work, and a jolt.)
    for (const seg of [...seen].sort((a, b) => a - b)) {
      if (index.length - laid > 2400) { laid = index.length; yield; }
      const r = this.roads[Math.floor(seg / 65536)], i = seg % 65536, long = r.on[i] - r.on[i - 1], n = Math.max(1, Math.ceil(long / 9));
      // (Not the footpaths, seen from afar: narrower there than can be drawn.)
      if (long < 0.01 || (lift && r.rank < 0)) continue;
      for (let k = 0; k < n; k++) {
        const m = (k + 0.5) / n, mx = r.x[i - 1] + (r.x[i] - r.x[i - 1]) * m, mz = r.z[i - 1] + (r.z[i] - r.z[i - 1]) * m;
        // (Each piece in the one square its middle is in; and none over the run's own snow.)
        if (mx < x0 || mx >= x0 + size || mz < z0 || mz >= z0 + size || !this.clear(mx, mz)) continue;
        // (A little of it at a step: a hillside of vineyard tracks in one was a jolt.)
        if (++laid % 40 === 0) yield;
        // (Laid in short steps where another road comes in, for its edge to be found there: the lesser goes under the greater, `across`.)
        const joins = !lift && this.meets(r, i, mx, mz), fine = joins ? Math.ceil(long / n / 1.3) : 1;
        let [a, A] = this.across(r, i, k / n, pos, nrm, own, lift, heightAt, bank, joins);
        for (let f = 1; f <= fine; f++) {
          const [b, B] = this.across(r, i, (k + f / fine) / n, pos, nrm, own, lift, heightAt, bank, joins);
          for (let e = 0; e < 4; e++) index.push(a + e, a + e + 1, b + e, a + e + 1, b + e + 1, b + e);
          for (const e of [0, 1, 2, 4, 5, 6]) { tri(A[e], A[e + 1], B[e]); tri(A[e + 1], B[e + 1], B[e]); }
          a = b; A = B;
        }
      }
    }
    if (!index.length) return null;
    const g = new BufferGeometry();
    g.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3));
    g.setAttribute('normal', new BufferAttribute(new Float32Array(nrm), 3));
    g.setAttribute('aRoad', new BufferAttribute(new Float32Array(own), 4));
    g.setIndex(index);
    const mesh = new Mesh(g, this.paint);
    mesh.receiveShadow = true; mesh.matrixAutoUpdate = false; mesh.name = 'road';
    return mesh;
  }
  /** Points across a road, from its left to its right: five over what is driven on, its middle a little higher; and four to each bank, from its foot over it to the road's edge. */
  /** Whether another road comes in beside a stretch of one, or it into another: asked a little out from each of its edges. */
  private meets(r: Road, i: number, x: number, z: number): boolean {
    // (No other about at all, for the most part: known of each square once.)
    const key = this.key(Math.floor(x / CELL), Math.floor(z / CELL));
    let alone = this.alone.get(key);
    if (alone === undefined) { const here = (this.cells.get(key) ?? []).map((s) => this.roads[Math.floor(s / 65536)]).filter((q) => q.rank >= 0); alone = here.every((q) => q.over === here[0].over); this.alone.set(key, alone); }
    if (alone) return false;
    const l = r.on[i] - r.on[i - 1] || 1, dx = (r.x[i] - r.x[i - 1]) / l, dz = (r.z[i] - r.z[i - 1]) / l;
    for (const u of [-3, 3]) for (const o of [-r.half - 2, r.half + 2]) { const q = this.at(x + dx * u - dz * o, z + dz * u + dx * o, 1.6, true, r); if (q && q.road.over !== r.over && q.road.rank >= 0) return true; }
    return false;
  }
  private across(r: Road, i: number, t: number, pos: number[], nrm: number[], own: number[], lift: number, heightAt: (x: number, z: number) => number, bank: (x: number, y: number, z: number, lx: number, lz: number) => number, joins: boolean): [number, number[]] {
    const first = pos.length / 3, n = r.x.length, way = (k: number): [number, number] => { const l = r.on[k] - r.on[k - 1] || 1; return [(r.x[k] - r.x[k - 1]) / l, (r.z[k] - r.z[k - 1]) / l]; };
    // (Square to its way there: at a bend, to the mean of the two ways, so that one piece ends where the next begins.)
    const [ax, az] = way(i), [bx, bz] = i > 1 ? way(i - 1) : r.into ?? [ax, az], [cx, cz] = i < n - 1 ? way(i + 1) : r.onto ?? [ax, az];
    let dx = (bx + ax) / 2 * (1 - t) + (ax + cx) / 2 * t, dz = (bz + az) / 2 * (1 - t) + (az + cz) / 2 * t;
    const l = Math.hypot(dx, dz) || 1; dx /= l; dz /= l;
    const x = r.x[i - 1] + (r.x[i] - r.x[i - 1]) * t, z = r.z[i - 1] + (r.z[i] - r.z[i - 1]) * t, y = r.y[i - 1] + (r.y[i] - r.y[i - 1]) * t + 0.02 + 0.008 * r.over, on = r.on[i - 1] + (r.on[i] - r.on[i - 1]) * t, rise = (r.y[i] - r.y[i - 1]) / (r.on[i] - r.on[i - 1] || 1);
    const h = r.half, up = r.bank;
    // (Where it runs into a greater road, or over it, it is under that one: its square end had lain across the other to the middle. Not where
    // it goes over it on a bridge.)
    const under = (px: number, pz: number, py: number): number => { const g = !joins ? null : this.at(px, pz, 0.15, true, r); return g && g.road.over > r.over && Math.abs(g.y - y) < 1 ? Math.min(py, g.y - 0.12) : py; };
    for (const [o, high] of [[-h - 0.15, 0], [-h * 0.5, 0.03], [0, 0.05], [h * 0.5, 0.03], [h + 0.15, 0]]) {
      const px = x - dz * o, pz = z + dx * o;
      pos.push(px, under(px, pz, y + high) + lift, pz);
      const lean = o < -h ? 0.12 : o > h ? -0.12 : 0, nx = -dz * lean - dx * rise, nz = dx * lean - dz * rise, nl = Math.hypot(nx, 1, nz);
      nrm.push(nx / nl, 1 / nl, nz / nl);
      own.push(o, on, h, r.paved ? 1 : r.rail ? RAILS : r.rank < 0 ? TROD : 0);
    }
    // (Its crest here and there higher and lower, as what a plough throws up is; its foot down in the ground, or hanging under a bridge's
    // edge; and no bank where another road comes in.)
    // (On a built bridge, within its walls.)
    const wall = r.bridge && this.built, e1 = wall ? SPAN.past : FOOT, e2 = wall ? SPAN.past * 0.9 : BANK * 1.35, e3 = wall ? SPAN.past * 0.5 : BANK * 0.75;
    const banks: number[] = [], rough = 0.75 + 0.25 * Math.sin(on * 0.31 + r.half) + 0.2 * Math.sin(on * 0.83);
    for (const [o, part, lean] of [[-h - e1, 0, 0], [-h - e2, 0.8, -0.1], [-h - e3, 1, 0.12], [-h + 0.08, 0, 0.1], [h - 0.08, 0, -0.1], [h + e3, 1, -0.12], [h + e2, 0.8, 0.1], [h + e1, 0, 0]]) {
      const px = x - dz * o, pz = z + dx * o, edge = Math.abs(o) < h;
      let py = edge ? under(px, pz, y + 0.025) : part ? y + up * part * rough : wall ? y - 0.1 : r.bridge ? y - 1.4 : Math.min(y + up, heightAt(px, pz)) - 0.35;
      if (!edge) { const other = this.at(px, pz, 0.4, true, r); if (other) py = Math.min(py, other.y - 0.35); }
      banks.push(bank(px, py + lift, pz, dz * lean, -dx * lean));
    }
    return [first, banks];
  }
  /** The bridges in a square of the land as they are built: a wall along either side of the road, the deck under it, and piers down to `groundAt`. */
  spans(x0: number, z0: number, size: number, groundAt: (x: number, z: number) => number): Mesh | null {
    if (!this.built) return null;
    const p: number[] = [], nr: number[] = [], c: number[] = [], index: number[] = [], seen = new Set<number>(), stone = [0.3, 0.28, 0.25], dark = [0.2, 0.19, 0.18], snow: number[] = SNOW;
    const quad = (a: number[], b: number[], d: number[], e: number[], n: number[], k: number[]) => { const f = p.length / 3; p.push(...a, ...b, ...d, ...e); for (let q = 0; q < 4; q++) { nr.push(...n); c.push(...k); } index.push(f, f + 1, f + 2, f, f + 2, f + 3); };
    for (let q = Math.floor(z0 / CELL); q <= Math.floor((z0 + size) / CELL); q++) for (let u = Math.floor(x0 / CELL); u <= Math.floor((x0 + size) / CELL); u++) for (const s of this.cells.get(this.key(u, q)) ?? []) if (this.roads[Math.floor(s / 65536)].bridge) seen.add(s);
    const mine = (x: number, z: number) => x >= x0 && x < x0 + size && z >= z0 && z < z0 + size;
    for (const seg of [...seen].sort((a, b) => a - b)) {
      const r = this.roads[Math.floor(seg / 65536)], i = seg % 65536, long = r.on[i] - r.on[i - 1], all = r.on[r.on.length - 1];
      if (long < 0.01 || !mine((r.x[i] + r.x[i - 1]) / 2, (r.z[i] + r.z[i - 1]) / 2) || !this.clear((r.x[i] + r.x[i - 1]) / 2, (r.z[i] + r.z[i - 1]) / 2)) continue;
      const way = (k: number): [number, number] => { const l = r.on[k] - r.on[k - 1] || 1; return [(r.x[k] - r.x[k - 1]) / l, (r.z[k] - r.z[k - 1]) / l]; }, own = way(i), ends = [i - 1, i].map((k) => {
        const o = k === i ? (i < r.x.length - 1 ? way(i + 1) : own) : i > 1 ? way(i - 1) : own, dx = own[0] + o[0], dz = own[1] + o[1], l = Math.hypot(dx, dz) || 1;
        return (across: number, up: number) => [r.x[k] - (dz / l) * across, r.y[k] + up, r.z[k] + (dx / l) * across];
      }), side = [-own[1], 0, own[0]], high = r.rail ? 0.25 : r.half < 1.6 ? 0.9 : 0.8, a = r.half + SPAN.past, b = a + SPAN.wall, [A, B] = ends;
      for (const k of [-1, 1]) {
        quad(A(k * b, -SPAN.deck), B(k * b, -SPAN.deck), B(k * b, high), A(k * b, high), side.map((v) => v * k), stone);
        quad(A(k * a, -0.2), B(k * a, -0.2), B(k * a, high), A(k * a, high), side.map((v) => -v * k), stone);
        quad(A(k * (b + 0.05), high), B(k * (b + 0.05), high), B(k * (a - 0.05), high + 0.1), A(k * (a - 0.05), high + 0.1), [0, 1, 0], snow);
      }
      quad(A(-b, -SPAN.deck), B(-b, -SPAN.deck), B(b, -SPAN.deck), A(b, -SPAN.deck), [0, -1, 0], dark);
      // (Its piers evenly along all of it, so many as its length asks.)
      const n = Math.round(all / SPAN.pier);
      for (let k = 1; k < n; k++) {
        const s = (all * k) / n;
        if (s < r.on[i - 1] || s >= r.on[i]) continue;
        const t = (s - r.on[i - 1]) / long, x = r.x[i - 1] + (r.x[i] - r.x[i - 1]) * t, z = r.z[i - 1] + (r.z[i] - r.z[i - 1]) * t, top = r.y[i - 1] + (r.y[i] - r.y[i - 1]) * t - SPAN.deck, foot = groundAt(x, z) - 1.2;
        if (top - foot < 2) continue;
        const w = b * 0.86, e = 0.7, at = (o: number, d: number, y: number) => [x - own[1] * o + own[0] * d, y, z + own[0] * o + own[1] * d];
        for (const g of [-1, 1]) {
          quad(at(-w, g * e, foot), at(w, g * e, foot), at(w, g * e, top), at(-w, g * e, top), [own[0] * g, 0, own[1] * g], stone);
          quad(at(g * w, -e, foot), at(g * w, e, foot), at(g * w, e, top), at(g * w, -e, top), side.map((v) => v * g), stone);
        }
      }
    }
    if (!index.length) return null;
    const g = new BufferGeometry();
    g.setAttribute('position', new BufferAttribute(new Float32Array(p), 3)); g.setAttribute('normal', new BufferAttribute(new Float32Array(nr), 3)); g.setAttribute('color', new BufferAttribute(new Float32Array(c), 3)); g.setIndex(index);
    const mesh = new Mesh(g, this.stone);
    mesh.receiveShadow = mesh.castShadow = true; mesh.matrixAutoUpdate = false; mesh.name = 'bridge';
    return mesh;
  }
  dispose() { this.paint.dispose(); this.tube.dispose(); this.stone.dispose(); }
}

/** One material for them all, told by each point how far across its road it is, how far along, how broad the road is, and whether it is paved. */
function roadMaterial(middle: [number, number, number], lanes: number): MeshStandardNodeMaterial {
  const m = new MeshStandardNodeMaterial({ roughness: 1, metalness: 0 }), a: N = varying(attribute('aRoad', 'vec4') as N);
  const off: N = a.x.abs(), on: N = a.y, half: N = a.z, paved: N = a.w.clamp(0, 1), bored: N = a.w.sub(1).clamp(0, 1).max(a.w.add(3).negate().clamp(0, 1)), rails: N = a.w.add(2).negate().clamp(0, 1), trod: N = a.w.negate().clamp(0, 1).sub(rails), P: N = positionWorld.xz;
  const grain: N = fwidth(a.x).max(fwidth(a.y)), drift: N = (mx_noise_float(P.mul(0.16)) as N).mul(0.5).add(0.5), fine: N = (mx_noise_float(P.mul(1.7)) as N).mul(smoothstep(0.7, 0.1, grain));
  // How near a wheel's track it is: two on a narrow road, one pair to each lane on a broad one.
  const lane: N = off.sub(half.mul(0.5)).abs(), narrow: N = smoothstep(3.1, 2.8, half), track: N = mix(smoothstep(0.55, 0.15, lane.sub(0.75).abs()), smoothstep(0.5, 0.15, off.sub(0.8).abs()), narrow);
  // Asphalt: dark, its edges under snow, and thin snow blown over it between the wheels' tracks.
  const edge: N = smoothstep(half.sub(0.75), half.sub(0.1), off.add(drift.mul(0.5)).add(fine.mul(0.12)));
  const blown: N = smoothstep(0.52, 0.86, drift.add(fine.mul(0.14))).mul(float(1).sub(track.mul(0.75))).mul(0.6);
  const thin: N = float(1).sub(smoothstep(0.05, 0.4, grain));
  // Its lines: the middle's yellow (Norway's; Germany's white), broken, on a road of two lanes; the edges' white.
  const dash: N = smoothstep(0.24, 0.26, on.div(12).fract()).oneMinus(), broad: N = smoothstep(lanes, lanes + 0.2, half);
  const yellow: N = smoothstep(0.075, 0.055, off).mul(dash).mul(broad).mul(thin), white: N = smoothstep(0.06, 0.045, off.sub(half.sub(0.42)).abs()).mul(broad).mul(thin);
  let tar: N = mix(vec3(0.052, 0.055, 0.06), vec3(0.085, 0.087, 0.09), track.mul(0.5).add(fine.mul(0.2)));
  tar = mix(tar, vec3(...middle), yellow.mul(0.85)); tar = mix(tar, vec3(0.7, 0.7, 0.68), white.mul(0.8));
  const snow: N = vec3(...SNOW);
  tar = mix(tar, snow, edge.max(blown).mul(bored.oneMinus()));
  // Packed snow: greyer than what lies beside it, its tracks worn smooth and a little darker, grit in it here and there.
  const road: N = mix(vec3(0.8, 0.83, 0.88), vec3(0.6, 0.63, 0.69), track.mul(0.7)).mul(drift.mul(0.12).add(0.92)).sub(smoothstep(0.35, 0.7, fine).mul(0.08));
  // A footpath: the snow trodden, a step's print to either side in turn, each in the shade of its own edge.
  const step: N = on.div(1.5).fract(), print = (at: number, x: number): N => { const d: N = vec2(step.sub(at).mul(1.5 / 0.17), a.x.sub(x).div(0.075)); return smoothstep(1.25, 0.7, d.length()); };
  const path: N = mix(vec3(0.87, 0.9, 0.95), vec3(0.63, 0.67, 0.74), smoothstep(half.add(0.15), half.sub(0.25), off).mul(0.75)).sub(print(0.25, 0.15).max(print(0.75, -0.15)).mul(thin).mul(0.24)).add(fine.mul(0.03));
  // The railway: two rails worn bright, the snow between and beside them blown thin over the ballast, the sleepers' ends showing through it.
  const iron: N = smoothstep(0.055, 0.035, off.sub(0.75).abs()), groove: N = smoothstep(0.2, 0.06, off.sub(0.75).abs()), sleeper: N = smoothstep(0.2, 0.14, on.div(0.6).fract().sub(0.5).abs().mul(0.6)).mul(smoothstep(1.35, 1.25, off)).mul(smoothstep(0.35, 0.1, grain));
  const ballast: N = mix(vec3(0.72, 0.75, 0.8), vec3(0.2, 0.19, 0.18), smoothstep(0.42, 0.75, drift.add(fine.mul(0.3))).mul(0.7).max(bored)), bed: N = mix(mix(ballast, vec3(0.3, 0.27, 0.24), sleeper.mul(0.55)), vec3(0.12, 0.1, 0.09), groove.mul(smoothstep(0.9, 0.3, grain)).mul(0.75));
  const track2: N = mix(bed, vec3(0.34, 0.34, 0.36), iron.mul(thin));
  const packed: N = mix(mix(road, path, trod), track2, rails);
  const bank: N = smoothstep(half.sub(0.05), half.add(0.25), off).mul(bored.oneMinus());
  m.colorNode = mix(mix(packed, tar, paved), snow, bank);
  // (In a tunnel, lit by its lamps.)
  m.emissiveNode = mix(tar, track2, rails).mul(lampsAt(on).mul(1.1).add(0.35)).mul(bored);
  m.roughnessNode = mix(mix(float(0.7), float(0.88), paved), float(0.66), bank);
  litAsLand(m, mix(paved.oneMinus(), 1, bank));
  return m;
}

/** How much light the lamps along a tunnel's roof, one each twenty metres, give the stretch under them. */
const lampsAt = (on: N): N => { const d: N = on.div(20).fract().sub(0.5).mul(20); return d.mul(d).div(-34).exp(); };
/** A tunnel's walls: sprayed concrete, a darker foot to them, lamps along the roof, and the day coming in some way at its mouths. Its own light, no sun reaching it. */
function tubeMaterial(): MeshBasicNodeMaterial {
  const m = new MeshBasicNodeMaterial({ side: DoubleSide }), a: N = varying(attribute('aBore', 'vec4') as N), o: N = a.x, on: N = a.y, h: N = a.z, open: N = a.w;
  const rough: N = (mx_noise_float(vec2(on.mul(0.9), h.add(o).mul(1.3))) as N).mul(0.5).add(0.5), stain: N = (mx_noise_float(vec2(on.mul(0.23), h.mul(0.35))) as N).mul(0.5).add(0.5);
  const wall: N = vec3(0.34, 0.33, 0.31).mul(rough.mul(0.35).add(0.7)).mul(stain.mul(0.4).add(0.7)).mul(smoothstep(-0.2, 1.4, h).mul(0.45).add(0.55));
  const lamp: N = lampsAt(on), day: N = open.max(0).div(-11).exp(), lit: N = vec3(1, 0.86, 0.66).mul(lamp.mul(1.05).add(0.22)).add(vec3(0.75, 0.86, 1).mul(day.mul(1.5)));
  const tube: N = smoothstep(0.2, 0.16, o.abs()).mul(smoothstep(TUBE.high - 0.5, TUBE.high - 0.1, h)).mul(smoothstep(1.1, 1.0, on.div(20).fract().sub(0.5).mul(20).abs()));
  m.colorNode = mix(wall.mul(lit), vec3(3.2, 2.9, 2.3), tube);
  return m;
}

function stoneMaterial(): MeshStandardNodeMaterial {
  const m = new MeshStandardNodeMaterial({ roughness: 0.95, metalness: 0, vertexColors: true, side: DoubleSide }), stain: N = (mx_noise_float(positionWorld.mul(vec3(0.9, 0.22, 0.9))) as N).mul(0.16).add(0.92);
  m.colorNode = (attribute('color', 'vec3') as N).mul(stain); m.vertexColors = false;
  litAsLand(m, float(0));
  return m;
}
