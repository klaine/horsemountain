/**
 * The cinematic view's director (asked: "add a better cinematic camera that varies the angles and overall is "more cinematic" in it's
 * framings etc"): what shots there are, where each one's camera is at a moment of it, and which is cut to next.
 *
 * It films a `Track`, where the skier is from moment to moment: the demo run's and a replay's, known to the end, are cut into shots
 * once (`plan`), so that each is the same whenever it is seen; a ride, whose end nobody knows, a shot at a time (`next`), its way on
 * guessed at. A shot is chosen as an editor and a cameraman would: several tried, and the one taken from which the skier is seen all
 * through it, past the land and the trees; not of the size of the shot before it, nor from nearly the same side; and, along the snow,
 * kept to one side of the skier's way for as long as it can be, so that it does not turn round from one shot to the next. In the
 * picture the skier stands off the middle, with the room on the side it is going to.
 */
import { Vector3 } from 'three';
import type { Rng } from '../src/core/rng';

/** Where the skier is at a moment: its place, which way it goes (level), how fast. */
export interface Moment { p: Vector3; way: Vector3; speed: number; /** In a machine: how much larger than a skier what is filmed is (none, a skier); and whether it is high over the land, so that a camera set down hangs level with it. */ big?: number; high?: boolean }
/** Where it is from moment to moment, `from` to `to`; and when it is in the air. */
export interface Track { from: number; to: number; at(t: number, out: Moment): Moment; airs: [number, number][] }
/** What stands about: the snow's height, and the trees' feet within so far of a place. */
export interface Stage { ground(x: number, z: number): number; trees?(x: number, z: number, r: number): { x: number; z: number; r: number; tall: number }[] }

export type ShotKind =
  | 'chase' | 'low' | 'crane' | 'dolly' | 'lead' | 'arc' | 'top' // (going along with the skier)
  | 'pass' | 'tele' | 'wide'                                    // (set down, the skier coming by)
  | 'side' | 'lip' | 'landing' | 'under' | 'orbit'              // (jumps)
  | 'behind' | 'beside';                                        // (plain, for a replay)
/** A shot: its kind, from when to when, to which side; and what was made up for it: `a` and `b`, how it begins and ends; `eye`, where it is set down; `keep`, how many metres about the skier it keeps in the picture, if not its kind's. */
export interface Shot { kind: ShotKind; t0: number; t1: number; side: number; a: number; b: number; eye?: Vector3; keep?: number }
/** Where the eye is and what it looks at, how wide (degrees, up and down) and how far tipped to a side. */
export interface Framing { eye: Vector3; look: Vector3; fov: number; roll: number; up: Vector3 | null }

const UP = new Vector3(0, 1, 0);
const clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x));
const mix = (a: number, b: number, k: number) => a + (b - a) * k;
const smooth = (k: number) => { const x = clamp(k, 0, 1); return x * x * (3 - 2 * x); };
const leftOf = (d: Vector3) => new Vector3(d.z, 0, -d.x);
const SET_DOWN = new Set<ShotKind>(['pass', 'tele', 'wide', 'side', 'lip', 'landing', 'under']);
/** How large the skier is in each: 0 small in the land, 1 whole, 2 close. */
const SIZE: Partial<Record<ShotKind, number>> = { wide: 0, top: 0, tele: 1, crane: 1, arc: 1, chase: 1, dolly: 2, lead: 2, low: 2, pass: 2 };
/** The shots a rider can still steer by: from behind, or from over the skier, the way on in sight. */
const STEERED: ShotKind[] = ['chase', 'low', 'crane', 'chase', 'top'];
const LOOKS: ShotKind[] = ['dolly', 'lead', 'arc', 'pass', 'tele', 'wide'];
const SIZES: ShotKind[][] = [['wide', 'top'], ['arc', 'crane', 'chase', 'tele'], ['low', 'dolly', 'lead', 'pass']];

export const standsStill = (kind: ShotKind) => SET_DOWN.has(kind);

/** The skier as a camera follows it: its place, and that smoothed over a second, so that each bump of the snow does not shake the view. */
export interface Subject { p: Vector3; m: Vector3; way: Vector3; speed: number; big?: number; high?: boolean }
const spare: Moment = { p: new Vector3(), way: new Vector3(), speed: 0 };
export const subjectOf = (track: Track, t: number): Subject => {
  const now = track.at(clamp(t, track.from, track.to), { p: new Vector3(), way: new Vector3(), speed: 0 }), m = new Vector3(), way = new Vector3();
  let n = 0;
  for (let i = -4; i <= 4; i++) {
    const w = 1 - Math.abs(i) / 5;
    track.at(clamp(t + i * 0.13, track.from, track.to), spare);
    // (Not over a throw, or a way back to the top: from one place to another at once.)
    if (spare.p.distanceTo(now.p) > 40) continue;
    m.addScaledVector(spare.p, w); way.addScaledVector(spare.way, w); n += w;
  }
  m.divideScalar(n || 1);
  if (way.setY(0).lengthSq() < 1e-6) way.copy(now.way).setY(0);
  if (way.lengthSq() < 1e-6) way.set(0, 0, 1);
  return { p: now.p, m, way: way.normalize(), speed: now.speed, big: now.big, high: now.high };
};

export class Director {
  private cuts = 0;
  /** The kinds of the last few shots, not to be come back to at once. */
  private lately: ShotKind[] = [];
  constructor(private readonly stage: Stage, private readonly calm = false) {}

  /** An eye lifted as little as it takes for nothing of the land to stand between it and `to`, and to stand `up` over the snow. */
  private lift(eye: Vector3, to: Vector3, up: number): Vector3 {
    let raise = Math.max(0, this.stage.ground(eye.x, eye.z) + up - eye.y);
    for (let i = 1; i < 14; i++) {
      const k = i / 14, over = this.stage.ground(mix(eye.x, to.x, k), mix(eye.z, to.z, k)) + 0.35 - mix(eye.y, to.y, k);
      // (Lifting the eye lifts the line less the nearer the skier it is; not chased to the sky by a bump at its feet.)
      if (over > 0) raise = Math.max(raise, over / Math.max(0.25, 1 - k));
    }
    eye.y += raise;
    return eye;
  }

  /** Where the camera of a shot is at `t`. */
  frame(shot: Shot, t: number, s: Subject, aspect = 1.7): Framing {
    const k = clamp((t - shot.t0) / Math.max(0.1, shot.t1 - shot.t0), 0, 1), e = smooth(k), d = s.way, l = leftOf(d), side = shot.side;
    const eye = new Vector3(), look = s.p.clone().lerp(s.m, 0.55).addScaledVector(UP, 0.95), big = s.big ?? 1, middle = look.clone();
    let fov = 45, roll = 0, third = 0.26, sky = 0.1, over = 0.5, up: Vector3 | null = null, shake = 0;
    const about = (deg: number, far: number, high: number) => { const a = (deg * Math.PI) / 180; eye.copy(s.m).addScaledVector(d, Math.cos(a) * far).addScaledVector(l, side * Math.sin(a) * far).addScaledVector(UP, high); };
    // (Along with the skier, the way it is seen from given as degrees from ahead of it: 180 is from behind. Each moves of its own accord
    // too, a little and slowly, from `a` to `b`: a view that only keeps its place beside the skier is dead.)
    switch (shot.kind) {
      case 'behind': about(180, 9, 3.4); look.addScaledVector(d, 6); fov = 50; third = 0; break;
      case 'beside': about(105, 14, 2.4); fov = 46; break;
      case 'chase': about(mix(163, 176, shot.a), mix(6.5, 9, e), mix(1.7, 2.9, shot.b)); look.addScaledVector(d, 4.5); fov = 50; third = 0.12; shake = 0.5; break;
      case 'low': about(mix(158, 170, shot.a), mix(5, 3.9, e), 0.75); look.addScaledVector(d, 2.2).addScaledVector(UP, 0.25); fov = 63; third = 0.14; roll = 0.035 * side; shake = 1; over = 0.45; break;
      case 'crane': about(mix(168, 176, shot.a), mix(5.5, 17, shot.b > 0.5 ? e : 1 - e), mix(1.2, 12.5, shot.b > 0.5 ? e : 1 - e)); look.addScaledVector(d, 5); fov = 44; third = 0.1; break;
      case 'dolly': about(shot.b > 0.5 ? mix(128, 72, e) : mix(74, 122, e), mix(7.5, 9, shot.a), 1.15); fov = 36; third = 0.32; break;
      case 'lead': about(mix(16, 30, shot.a), mix(14, 8.5, e), 0.95); fov = 29; third = 0.2; sky = 0.05; shake = 0.4; break;
      case 'arc': about(mix(60, 150, shot.b > 0.5 ? e : 1 - e), mix(15, 19, shot.a), mix(6.5, 9.5, e)); fov = 38; sky = 0.02; break;
      case 'top': about(182, 4, mix(20, 28, e)); look.copy(s.m).addScaledVector(d, 3.5); fov = 40; third = 0; sky = 0; up = d.clone(); break;
      case 'orbit': about(mix(shot.b > 0.5 ? 150 : 35, shot.b > 0.5 ? 35 : 150, e), 7.6, 0.9); look.copy(s.p).addScaledVector(UP, 0.9); fov = 46; third = 0.08; roll = 0.05 * side * (1 - 2 * e); break;
      default: {
        eye.copy(shot.eye!);
        look.copy(s.p).addScaledVector(UP, 0.95);
        const far = Math.max(1, eye.distanceTo(s.p));
        // (Set down, it follows with its lens: so many metres of the picture kept about the skier, between so narrow and so wide.)
        const [most, narrow, wide] = ({ pass: [3.1, 20, 56], tele: [5.2, 7, 34], wide: [17, 24, 42], side: [3.8, 15, 42], lip: [4.6, 24, 58], landing: [3.8, 12, 48], under: [4.4, 26, 66] } as Record<string, number[]>)[shot.kind];
        fov = clamp((2 * Math.atan(((shot.keep ?? most) * big) / far) * 180) / Math.PI, narrow, wide);
        if (shot.kind === 'wide') { sky = 0.42; third = 0.34; }
        if (shot.kind === 'tele') { third = 0.12; shake = 0.25; }
        if (shot.kind === 'pass') { shake = 0.6; third = 0.18; }
        if (shot.kind === 'under') { third = 0; sky = -0.05; }
      }
    }
    // (A machine, from as much further off as it is larger.)
    if (big > 1 && !SET_DOWN.has(shot.kind)) { eye.sub(s.m).multiplyScalar(big).add(s.m); look.sub(middle).multiplyScalar(big).add(middle); }
    if (!SET_DOWN.has(shot.kind)) this.lift(eye, look, over);
    // (Off the middle: looked a little past the skier on the side it goes to, as much of that as goes across the picture; and a little
    // over it, for the mountains behind.)
    const see = look.clone().sub(eye), far = see.length(), half = far * Math.tan((fov * Math.PI) / 360), wide = half * Math.min(aspect, 1.9);
    see.normalize();
    const across = d.clone().addScaledVector(see, -d.dot(see));
    look.addScaledVector(across, third * wide).addScaledVector(UP, sky * half);
    if (shake && !this.calm) {
      // (Held by hand: a slow sway, more of it the faster the skier goes.)
      const w = 0.006 * shake * far * clamp(s.speed / 16, 0.3, 1.3);
      look.x += w * (Math.sin(t * 2.3) + 0.6 * Math.sin(t * 5.1 + 1)); look.y += w * (Math.sin(t * 2.9 + 2) + 0.5 * Math.sin(t * 6.3)); look.z += w * Math.sin(t * 2.6 + 4);
    }
    return { eye, look, fov, roll: this.calm ? 0 : roll, up };
  }

  /** How badly the skier is seen from `eye`: 0 all of it, 1 the land before it; and somewhat for a tree in the way. */
  hidden(eye: Vector3, to: Vector3): number {
    const n = 16, far = eye.distanceTo(to);
    for (let i = 0; i < n - 1; i++) {
      const k = i / n;
      if (this.stage.ground(mix(eye.x, to.x, k), mix(eye.z, to.z, k)) > mix(eye.y, to.y, k) + (i ? 0.05 : -0.15)) return 1;
    }
    let worst = 0;
    // (Trees: what stands by the camera hides all the picture, what stands far from it a little.)
    for (const c of far > 30 ? [0, 0.35, 0.7] : [0, 0.5]) {
      const cx = mix(eye.x, to.x, c), cz = mix(eye.z, to.z, c);
      for (const tree of this.stage.trees?.(cx, cz, Math.min(14, far * 0.5 + 2)) ?? []) {
        const dx = to.x - eye.x, dz = to.z - eye.z, ll = dx * dx + dz * dz || 1, u = ((tree.x - eye.x) * dx + (tree.z - eye.z) * dz) / ll;
        if (u < -0.05 || u > 0.97) continue;
        const off = Math.hypot(tree.x - eye.x - dx * u, tree.z - eye.z - dz * u), y = mix(eye.y, to.y, clamp(u, 0, 1)), foot = this.stage.ground(tree.x, tree.z);
        if (y > foot + tree.tall) continue;
        const broad = 0.2 * tree.tall * clamp(1 - (y - foot) / tree.tall, 0.1, 1) + 0.2;
        if (off < broad) worst = Math.max(worst, u < 0.35 ? 0.9 : 0.55);
      }
    }
    return worst;
  }

  /** A shot of a kind made up for a stretch of a track: set down where the skier will come by, if it stands still. */
  private make(kind: ShotKind, t0: number, t1: number, side: number, track: Track, rng: Rng): Shot {
    const shot: Shot = { kind, t0, t1, side, a: rng.next(), b: rng.next() };
    if (!SET_DOWN.has(kind)) return shot;
    const by = (t: number) => subjectOf(track, t), len = t1 - t0;
    const down = (s: Subject, ahead: number, aside: number, up: number) => {
      const big = s.big ?? 1, eye = s.p.clone().addScaledVector(s.way, ahead * big).addScaledVector(leftOf(s.way), side * aside * big), snow = this.stage.ground(eye.x, eye.z) + up;
      eye.y = s.high ? Math.max(snow, s.p.y - 1 + up) : snow;
      return eye;
    };
    if (kind === 'pass') shot.eye = down(by(t0 + len * 0.62), 0, mix(2.8, 4.4, shot.a), mix(0.45, 0.9, shot.b));
    else if (kind === 'tele') shot.eye = down(by(t1), mix(26, 48, shot.a), mix(3, 9, shot.b), 1.6);
    else if (kind === 'wide') { const s = by((t0 + t1) / 2); shot.eye = down(s, mix(10, 34, shot.a), mix(38, 62, shot.b), 9); shot.eye.y = Math.max(shot.eye.y, s.p.y + 7); }
    else {
      // (A jump: from the lip, `t0` a moment before it, to the snow.)
      const [a0, a1] = track.airs.find(([x, y]) => x < t1 && y > t0) ?? [t0, t1], lip = by(a0), land = by(a1), mid = by((a0 + a1) / 2);
      const flight = land.p.clone().sub(lip.p).setY(0), way = flight.lengthSq() > 1 ? flight.normalize() : lip.way.clone();
      const from = (p: Vector3, ahead: number, aside: number, up: number) => { const eye = p.clone().addScaledVector(way, ahead).addScaledVector(leftOf(way), side * aside); eye.y = this.stage.ground(eye.x, eye.z) + up; return eye; };
      if (kind === 'side') shot.eye = this.lift(from(mid.p, 0, mix(10, 14, shot.a), 1.3), mid.p, 1.3);
      else if (kind === 'lip') shot.eye = from(lip.p, -3, mix(3.6, 5, shot.a), 2.4);
      else if (kind === 'landing') shot.eye = this.lift(from(land.p, mix(11, 17, shot.a), mix(4, 6.5, shot.b), 1.2), mid.p, 1.2);
      else shot.eye = from(lip.p.clone().lerp(land.p, 0.58), 0, 1.5, 0.5);
    }
    return shot;
  }

  /** How poor a shot would be: what hides the skier in it, and how like it is to the one before. */
  private cost(shot: Shot, track: Track, last: Shot | null): number {
    let hid = 0, far = 0, big = 1;
    const n = 6;
    for (let i = 0; i <= n; i++) {
      const t = mix(shot.t0, shot.t1, i / n), s = subjectOf(track, t), f = this.frame(shot, t, s), see = s.p.clone().addScaledVector(UP, 0.9);
      hid += this.hidden(f.eye, see) / (n + 1);
      far = Math.max(far, f.eye.distanceTo(s.p)); big = Math.max(big, s.big ?? 1);
      // (Ridden over by the skier it was set down before.)
      if (SET_DOWN.has(shot.kind) && shot.kind !== 'under' && f.eye.distanceTo(see) < 1.6 * big) hid += 0.4;
    }
    // (From over it nothing ever hides the skier: taken for that alone, it was near every other shot.)
    let cost = 3 * hid + (far > 140 * big ? 2 : 0) + (shot.kind === 'top' ? 0.9 : 0);
    if (last) {
      if (last.kind === shot.kind) cost += 1.2;
      if (SIZE[last.kind] !== undefined && SIZE[last.kind] === SIZE[shot.kind]) cost += 0.35;
      if (last.side !== shot.side && shot.kind !== 'top' && last.kind !== 'top') cost += 0.22;
      // (Less than some thirty degrees round from the last, a cut looks like a slip.)
      const s = subjectOf(track, shot.t0), was = this.frame(last, shot.t0, s).eye.sub(s.p).normalize(), is = this.frame(shot, shot.t0, s).eye.sub(s.p).normalize();
      cost += 0.9 * smooth((was.dot(is) - 0.75) / 0.2);
    }
    return cost;
  }

  /** The best of several shots of these kinds over a stretch. */
  private best(kinds: readonly ShotKind[], t0: number, t1: number, track: Track, last: Shot | null, rng: Rng, tries = 6): Shot {
    let best: Shot | null = null, least = Infinity;
    const keep = last?.side ?? (rng.chance(0.5) ? 1 : -1);
    for (let i = 0; i < tries; i++) {
      const shot = this.make(kinds[(i + rng.int(0, kinds.length - 1)) % kinds.length], t0, t1, i % 2 ? -keep : keep, track, rng), cost = this.cost(shot, track, last) + 0.25 * rng.next() + (this.lately.includes(shot.kind) ? 0.5 : 0);
      if (cost < least) { least = cost; best = shot; }
    }
    // (Seen from nowhere among them: from behind, close, which there is nearly always room for.)
    const taken = least > 2.7 ? this.make('chase', t0, t1, keep, track, rng) : best!;
    this.lately = [...this.lately.slice(-3), taken.kind];
    return taken;
  }

  /** A track cut into shots, one after another, each worked out as it is asked for (a long run's, all at once, held the page up). */
  *cut(track: Track, rng: Rng): Generator<Shot, void> {
    let last: Shot | null = null;
    // (Sizes in turn, as a film goes from the place to the one in it and back: small in the land, whole, close, whole, close.)
    const sizes = [0, 1, 2, 1, 2, 0, 2, 1], self = this;
    let n = rng.int(0, 2);
    function* fill(from: number, to: number): Generator<Shot, void> {
      let t = from;
      while (to - t > 0.05) {
        const size = sizes[n++ % sizes.length];
        let len = size === 0 ? rng.range(4.2, 6) : size === 1 ? rng.range(3.4, 5.2) : rng.range(2.4, 3.8);
        if (to - (t + len) < 2) len = to - t > 7 ? (to - t) / 2 : to - t;
        yield (last = self.best(len < 1.8 ? ['chase', 'dolly', 'low'] : SIZES[size], t, t + len, track, last, rng));
        t += len;
      }
    }
    let cursor = track.from;
    for (const [a0, a1] of track.airs) {
      if (a1 - a0 < 0.55 || a1 < cursor) continue;
      const t0 = Math.max(cursor, a0 - 1.1), t1 = Math.min(track.to, a1 + 0.95);
      if (t1 - t0 < 0.4) continue;
      yield* fill(cursor, t0);
      if (a1 - a0 > 2.4) {
        // (Long in the air: seen off the lip, then come down to where it lands.)
        const half = mix(a0, a1, 0.52);
        yield (last = this.best(['orbit', 'lip', 'side', 'under'], t0, half, track, last, rng));
        yield (last = this.best(['landing', 'side', 'orbit'], half, t1, track, last, rng));
      } else yield (last = this.best(['side', 'orbit', 'landing', 'under', 'lip'], t0, t1, track, last, rng, 8));
      cursor = t1;
    }
    yield* fill(cursor, track.to + 0.5);
  }

  /**
   * Riding, the next shot from now: one to steer by, and between two of those a short look from elsewhere, if the way ahead is `open`
   * (nothing about to be ridden into, that the rider should see).
   */
  next(track: Track, last: Shot | null, open: boolean, rng: Rng): Shot {
    const t = track.from, look = open && this.cuts++ % 2 === 1;
    return look ? this.best(LOOKS, t, t + rng.range(2, 2.7), track, last, rng) : this.best(STEERED, t, t + rng.range(3.6, 5.6), track, last, rng, 4);
  }
  /** Riding, a jump just begun, `air` seconds long. */
  jump(track: Track, air: number, last: Shot | null, rng: Rng): Shot {
    return this.best(['side', 'orbit', 'landing', 'side'], track.from, track.from + air + 0.9, track, last, rng, 5);
  }
}
