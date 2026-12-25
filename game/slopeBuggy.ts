/**
 * The quad (asked: "add a quad / snow buggy vehicle that the player can drive on the roads, it can traverse also snow but not
 * superfast. this should have fun to play and drive physics to explore the roads"; a dune buggy for a while, and then "the buggy could
 * actually be a quad, something like this", with a picture of a sports one): made here in code, cream bodywork drawn to points over
 * a bare frame, yellow springs, knobbed tyres. (Still the buggy by name in the code and to scripts.) Its rider sits astride it, holding
 * its bars; a horse is not taken along.
 *
 * `Drive` is how it goes, with nothing of the picture in it, so that it can be tried without the game: one stiff body on four springs,
 * each wheel's grip its own, by what lies under it and how hard it is pressed to it. What makes it slide, squat, lean, leap and land is
 * only that. A few things are kinder than they are (`KIND`): it steers into its own slides, rights itself, and its tyres push it low
 * down, so that it slides where a real one would roll; and it is turned about as hard as a longer one is (`heavy`), or its tail, so near its nose, was out at every
 * touch of a key on a snowed road; and pitched as slowly (`steady`), or it went over its bars off a jump. The page says what lies under it, and stops it at trees and water (`slope.ts`).
 */
import { BoxGeometry, BufferGeometry, CatmullRomCurve3, CylinderGeometry, DoubleSide, ExtrudeGeometry, Float32BufferAttribute, FrontSide, Group, Mesh, MeshStandardMaterial, Quaternion, Shape, type Side, TorusGeometry, TubeGeometry, Vector3 } from 'three';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import { sharedAudioContext } from './slopeSnow';

/** What lies under a wheel: how well it holds, how fast it is driven over it at the most (m/s; on asphalt, what its engine has in it), and how deep the loose snow lies on it (m). */
export interface Under { grip: number; top: number; deep: number }
export const UNDER = {
  asphalt: { grip: 1.05, top: 60, deep: 0 }, packed: { grip: 0.78, top: 33, deep: 0 }, path: { grip: 0.6, top: 18, deep: 0.08 }, groomed: { grip: 0.6, top: 21, deep: 0.05 }, snow: { grip: 0.62, top: 17, deep: 0.42 },
} satisfies Record<string, Under>;
export interface World {
  height(x: number, z: number): number; under(x: number, z: number): Under;
  /** Where the road one is on goes: a point of it `look` metres on, as far to its side as one is now; nothing, off the roads. */
  road?(x: number, z: number, y: number, dx: number, dz: number, look: number): { x: number; z: number } | null;
}
/** (`help`, 0 to 1: how much it follows the road by itself.) */
export interface Drives { gas: number; steer: number; slide: boolean; help?: number }
interface Wheel { x: number; z: number; front: boolean; press: number; down: boolean; spin: number; turned: number; slip: number; at: Vector3; under: Under }

/** How big it is: half its track and half its wheels' distance, its wheels, and how high the middle of its weight is, and a hand more (m). */
export const FRAME = { track: 0.6, base: 0.78, wheel: 0.33, deck: 0.6 };
export type Frame = typeof FRAME;

const G = 9.81, H = 1 / 120, SPRING = { k: 17, harder: 60, damp: 1.75, sags: G / 4 / 17, most: 0.5 };
const KIND = { counter: 0.42, loose: 0.12, low: 0.3, right: 7, airTurn: 1.1, airPitch: 1.2, heavy: 0.4, steady: 0.3 };
const ENGINE = { back: 8, brake: 11 };
/**
 * How it is steered (reported: "Not sure what exactly makes the driving on the roads so difficult with the buggy now but it needs to be
 * better"). A key says only left or right, all of it at once: at ninety an hour that had asked for four times what its tyres can hold, and
 * each touch of a key was a slide. All of the key is now about what they hold there: `asks` of it on a hard road, `loose` of it in deep
 * snow, where it is to slide. The wheel is turned the slower the faster it goes, and let back quickly; and on a road, no key held, it is
 * steered along it, by no more than `help` of all it could be: a quick bend is still the driver's own. (And its back tyres hold as well as
 * its front ones on a road, where they had held an eighth less, and any bend taken with the gas down was a spin; in loose snow its tail still
 * comes out, `KIND.loose`, and anywhere by the handbrake.)
 */
const STEER = { most: 0.62, asks: 1, loose: 1.9, quick: 11, slow: 5, back: 12, help: 0.55, look: 0.7 };
/**
 * Its engine (asked: "make it have engine rpm with automatic 5 gear box and turbo, around 160hp?"): what it turns with at full boost, by its
 * revs (newton metres: 232 at 4,900 a minute is 119 kW, 160 horsepower, and so is 203 at 5,600), of which the turbo gives three sevenths,
 * once it has spun up; five gears and one back, each with the axle's own in it; and what it all weighs with its driver (kg).
 */
export const MOTOR = {
  pulls: [[800, 120], [1800, 165], [3000, 232], [4900, 232], [5600, 203], [6500, 165], [6900, 0]] as const,
  idle: 900, most: 6900, stall: 1700, gears: [16.9, 11, 7.86, 5.97, 4.79], back: 15.7, turbo: 0.75, weighs: 900, given: 0.9, shift: 0.2,
};
const pullAt = (rpm: number) => {
  const p = MOTOR.pulls;
  for (let i = 1; i < p.length; i++) if (rpm < p[i][0]) return p[i - 1][1] + ((p[i][1] - p[i - 1][1]) * Math.max(0, rpm - p[i - 1][0])) / (p[i][0] - p[i - 1][0]);
  return 0;
};

export class Drive {
  /** Where its weight's middle is, how fast that goes, how it is turned, and how fast it turns (about the world's axes). */
  readonly at = new Vector3();
  readonly v = new Vector3();
  readonly q = new Quaternion();
  readonly w = new Vector3();
  readonly wheels: Wheel[];
  /** How long off the ground, all four; how hard the last landing was (m/s), told once; how far it slides sideways (m/s); the engine's turning, 0 to 1. */
  air = 0;
  landed = 0;
  slide = 0;
  revs = 0;
  steer = 0;
  /** Its engine's revs a minute; the gear it is in (1 to 5, -1 back); how far its turbo is spun up, 0 to 1; how long since the gear was changed; and how hard boost was last let go of, told once. */
  rpm = MOTOR.idle;
  gear = 1;
  boost = 0;
  since = 1;
  blown = 0;
  /** How fast its back tyres spin over the ground (m/s). */
  spin = 0;
  private eased = 60;
  private gasWas = 0;
  private keeps = 0;
  /** How far its wheels are turned for the road it follows, and how well the ground under it holds. */
  private led = 0;
  private holds: Under = UNDER.snow;
  private left = 0;
  private over = 0;
  private readonly high: number;
  constructor(readonly frame: Frame) {
    this.high = frame.deck - 0.08;
    this.wheels = [[1, 1], [-1, 1], [1, -1], [-1, -1]].map(([x, z]) => ({ x: x * frame.track, z: z * frame.base, front: z > 0, press: 0, down: false, spin: 0, turned: 0, slip: 0, at: new Vector3(), under: UNDER.snow }));
  }
  /** Put down at a point on the ground, headed so, so high over it. */
  put(x: number, z: number, way: number, world: World, over = 0) {
    // (Lying as the ground under it does: put down level on a steep slope, it stood on its nose, and went over.)
    const e = this.frame.base, h = world.height, n = NORMAL.set((h(x - e, z) - h(x + e, z)) / (2 * e), 1, (h(x, z - e) - h(x, z + e)) / (2 * e)).normalize();
    this.at.set(x, h(x, z) + over, z).addScaledVector(n, this.high); this.v.set(0, 0, 0); this.w.set(0, 0, 0);
    this.q.setFromUnitVectors(UPS.set(0, 1, 0), n).multiply(BACK.setFromAxisAngle(FWD.set(0, 1, 0), way));
    this.air = this.landed = this.slide = this.over = this.left = this.spin = this.boost = this.blown = 0; this.gear = 1; this.rpm = MOTOR.idle;
  }
  dir(out = new Vector3()) { return out.set(0, 0, 1).applyQuaternion(this.q); }
  get speed() { return this.v.length(); }
  /** Where its frame's own nought is: on the ground under its middle, as it stands. */
  foot(out = new Vector3()) { return out.set(0, -this.high, 0).applyQuaternion(this.q).add(this.at); }

  step(dt: number, ask: Drives, world: World) {
    // (In small steps, the same however fast the pictures come; never more than a slow frame's worth.)
    this.left = Math.min(this.left + dt, 0.12);
    this.led = ask.help ? this.follows(world) * ask.help : 0;
    while (this.left >= H) { this.left -= H; this.tick(ask, world); }
  }
  /** How far its front wheels are to be turned to go on along the road it is on. */
  private follows(world: World): number {
    const fwd = FWD.set(0, 0, 1).applyQuaternion(this.q), l = Math.hypot(fwd.x, fwd.z), on = this.v.dot(fwd), look = Math.max(7, on * STEER.look);
    if (on < 2 || l < 0.5 || this.air > 0.3) return 0;
    const to = world.road?.(this.at.x, this.at.z, this.at.y, fwd.x / l, fwd.z / l, look);
    if (!to) return 0;
    const dx = to.x - this.at.x, dz = to.z - this.at.z, d = Math.hypot(dx, dz) || 1, across = (dx * fwd.z - dz * fwd.x) / (d * l);
    return Math.atan((4 * this.frame.base * across) / d) * smooth((on - 2) / 4);
  }
  private tick(ask: Drives, world: World) {
    const { frame, at, v, w, q, wheels } = this;
    const up = UPS.set(0, 1, 0).applyQuaternion(q), fwd = FWD.set(0, 0, 1).applyQuaternion(q), side = SIDE.set(1, 0, 0).applyQuaternion(q);
    const on = v.dot(fwd), across = v.dot(side), quick = Math.abs(on);
    // Steered: less the faster it goes; and into its own slide, as a good driver would, so that a slide is held and not a spin.
    // (As far as the tyres hold it there, and a little past that: `STEER`.)
    const lock = Math.min(STEER.most, Math.atan((2 * frame.base * this.holds.grip * G * (STEER.asks + (STEER.loose - STEER.asks) * Math.min(1, this.holds.deep * 3))) / Math.max(1, quick * quick))), slid = quick > 4 && on > 0 ? Math.atan2(across, on) : 0;
    const to = Math.max(-0.66, Math.min(0.66, -ask.steer * lock + KIND.counter * slid + Math.max(-STEER.help * lock, Math.min(STEER.help * lock, this.led)) * (1 - Math.min(1, Math.abs(ask.steer)))));
    const rate = Math.abs(to) < Math.abs(this.steer) || to * this.steer < 0 ? STEER.back : STEER.slow + (STEER.quick - STEER.slow) / (1 + (quick / 14) ** 2);
    this.steer += (to - this.steer) * (1 - Math.exp(-rate * H));
    const force = FORCE.set(0, -G, 0), turn = TURN.set(0, 0, 0);
    // The ground's own facing under it.
    const e = frame.track, nx = (world.height(at.x - e, at.z) - world.height(at.x + e, at.z)) / (2 * e), nz = (world.height(at.x, at.z - e) - world.height(at.x, at.z + e)) / (2 * e);
    const n = NORMAL.set(nx, 1, nz).normalize();
    const drives = this.engine(ask, on);
    let holds = 0, slip = 0, top = 0, spins = 0;
    for (const k of wheels) {
      const arm = ARM.set(k.x, 0, k.z).applyQuaternion(q), px = at.x + arm.x, pz = at.z + arm.z;
      // (A tyre is as long on the ground as it is: a step in it is rolled up over, not struck.)
      const r = frame.wheel * 0.75, h = 0.5 * world.height(px, pz) + 0.25 * (world.height(px + fwd.x * r, pz + fwd.z * r) + world.height(px - fwd.x * r, pz - fwd.z * r));
      const reach = this.high + SPRING.sags, press = reach - (at.y + arm.y - h) / Math.max(0.45, up.y);
      const rate = (press - k.press) / H;
      k.at.set(px, h, pz);
      k.down = press > 0 && up.y > 0.1;
      if (!k.down) { k.press = Math.max(press, -0.12); k.slip = 0; k.spin += H * (k.turned = ask.gas > 0.05 ? k.turned + ((quick + 9 * ask.gas) / frame.wheel - k.turned) * 0.03 : k.turned * 0.995); continue; }
      const was = k.press;
      k.press = press; holds++;
      const pushes = Math.min(60, Math.max(0, SPRING.k * press + SPRING.harder * Math.max(0, press - 0.3) + (was <= -0.1 ? 0 : SPRING.damp * Math.max(-12, Math.min(12, rate)))));
      k.under = world.under(px, pz);
      if (k.front) this.holds = k.under;
      top += k.under.top;
      // How the tyre goes over the ground: along the way it points, and across it.
      const a = k.front ? this.steer : 0, ahead = AHEAD.copy(fwd).multiplyScalar(Math.cos(a)).addScaledVector(side, Math.sin(a)).addScaledVector(n, -(fwd.dot(n) * Math.cos(a) + side.dot(n) * Math.sin(a))).normalize(), over = OVER.crossVectors(n, ahead);
      const low = LOW.copy(arm).addScaledVector(up, -this.high), go = GO.crossVectors(w, low).add(v), vf = go.dot(ahead), vs = go.dot(over);
      const slips = Math.abs(vs), grip = k.under.grip * (k.front ? 1 : 1 - KIND.loose * Math.min(1, k.under.deep * 5)) * pushes * (1 - 0.24 * smooth((slips - 1.5) / 6));
      // (Loose snow heaps up before a wheel that is held, and beside one that slides: it holds the better for it.)
      const rear = !k.front, locked = ask.slide && rear;
      // Its engine, on all four and the back the more; its brakes; let go of and all but still, it stays where it is.
      let along = 0;
      if (locked) along = -vf * 26;
      // (Rolling back down as it is asked on: held, and then driven.)
      else if (ask.gas > 0.02 && vf < -0.8) along = ENGINE.brake * ask.gas * 0.25;
      else if (ask.gas > 0.02) along = drives * (rear ? 0.31 : 0.19);
      else if (ask.gas < -0.02) along = vf > 0.8 ? -ENGINE.brake * -ask.gas * (rear ? 0.2 : 0.3) : -ENGINE.back * -ask.gas * Math.max(0, 1 + vf / 7) * 0.25;
      else along = quick < 0.7 ? -vf * 26 : -(0.14 + drives * 0.25) * Math.sign(vf);
      if (rear && ask.gas > 0.02 && !locked) spins += Math.max(0, along - grip) / 2;
      const most = grip * (ask.gas < -0.02 || locked || !ask.gas ? 1 + 0.9 * k.under.deep : 1);
      along = Math.max(-most, Math.min(most, along));
      // (What the engine takes of its grip is not there to hold it sideways: the gas pushed in a bend, its tail comes out.)
      const holdsSide = Math.sqrt(Math.max(0, grip * grip - (rear ? 0.84 : 0.5) * along * along)) * (locked ? 0.42 : 1) * (1 + 0.9 * k.under.deep), sideways = Math.max(-holdsSide, Math.min(holdsSide, -vs * 24));
      const f = PUSH.copy(ahead).multiplyScalar(along).addScaledVector(over, sideways);
      // (Ploughing through loose snow: held back by how deep it is, and the more the faster.)
      const speed = Math.hypot(vf, vs);
      if (speed > 0.05) f.addScaledVector(go.addScaledVector(n, -go.dot(n)), -(k.under.deep * (2.6 * Math.min(1, speed / 1.5) + 0.85 * speed) * 0.25) / speed);
      force.add(f).addScaledVector(n, pushes);
      turn.add(low.copy(arm).addScaledVector(up, -this.high * KIND.low).cross(f)).add(low.copy(arm).cross(f.copy(up).multiplyScalar(pushes)));
      k.slip = slips + (locked ? Math.abs(vf) : this.spin);
      slip += slips / 4;
      k.turned = locked ? 0 : vf / frame.wheel + (rear ? this.spin / frame.wheel : 0);
      k.spin += k.turned * H;
    }
    // The air holds it back, and presses it down a little.
    force.addScaledVector(v, -0.0016 * v.length() - 0.004);
    v.addScaledVector(force, H);
    at.addScaledVector(v, H);
    // Turned: about its own axes, each as hard to turn as it is.
    const back = BACK.copy(q).invert(), t = turn.applyQuaternion(back), b = frame.base, tr = frame.track;
    t.set(t.x / (0.62 * b * b + 0.1 + KIND.steady), t.y / (0.62 * (b * b + tr * tr) + KIND.heavy), t.z / (0.75 * tr * tr + 0.1)).applyQuaternion(q);
    // (Off the ground: brought level with what is under it, its nose and its way a little the driver's.)
    const level = holds === 0 ? KIND.right * 0.55 : up.dot(n) < 0.75 ? KIND.right * 2.2 : holds < 3 ? KIND.right * 0.6 : 0;
    if (level) t.add(LOW.crossVectors(up, n).multiplyScalar(level));
    if (holds === 0) t.addScaledVector(up, -ask.steer * KIND.airTurn).addScaledVector(side, -ask.gas * KIND.airPitch);
    w.addScaledVector(t, H).multiplyScalar(Math.exp(-(holds ? 1.6 : 1.1) * H));
    const spun = w.length();
    if (spun > 7) w.multiplyScalar(7 / spun);
    q.premultiply(BACK.set(w.x * H * 0.5, w.y * H * 0.5, w.z * H * 0.5, 1).normalize()).normalize();
    // Its belly never under the ground: set on it, and what of its going was into it taken away.
    const floor = world.height(at.x, at.z) + this.high * 0.42;
    if (at.y < floor) { at.y = floor; const into = v.dot(n); if (into < 0) { this.landed = Math.max(this.landed, -into); v.addScaledVector(n, -into * 1.02); v.multiplyScalar(0.997); } }
    if (holds) { if (this.air > 0.25) this.landed = Math.max(this.landed, Math.max(0, -v.dot(n)) + 0.01); this.air = 0; } else this.air += H;
    // (On its back and going nowhere: set on its wheels again.)
    this.over = up.y < 0.25 ? this.over + H : 0;
    if (this.over > 1.1) { const d = fwd.setY(0).normalize(); q.setFromAxisAngle(UPS.set(0, 1, 0), Math.atan2(d.x, d.z)); at.y = world.height(at.x, at.z) + this.high + 0.5; w.set(0, 0, 0); this.over = 0; }
    this.slide += (slip - this.slide) * 0.1;
    this.spin += ((holds ? Math.min(6, spins * 2.2) : 9 * Math.max(0, ask.gas)) - this.spin) * 0.06;
    if (holds) this.eased = top / holds;
  }
  /**
   * Its engine for one small step: its revs by its wheels and its gear, its turbo, and its gears changed. What it drives with, as metres a
   * second a second; or, let go of, holds back with.
   */
  private engine(ask: Drives, on: number): number {
    const M = MOTOR, back = ask.gas < -0.02 && on < 0.8;
    // (Its driver lifts, coming to as fast as the ground lets it be driven.)
    const gas = back ? -ask.gas : Math.max(0, ask.gas) ** 0.7 * Math.min(1, Math.max(0, (this.eased - on) / 3)), quick = Math.abs(on) + this.spin;
    this.since += H; this.keeps -= H;
    if (back) this.gear = -1; else if (this.gear < 0) { this.gear = 1; this.since = 1; }
    const ratio = back ? M.back : M.gears[this.gear - 1], turns = (quick / FRAME.wheel) * ratio * (30 / Math.PI), changing = this.since < M.shift;
    // (From a stand its clutch slips, the engine already pulling.)
    const to = Math.min(M.most, Math.max(M.idle, turns, M.idle + M.stall * gas));
    this.rpm += (to - this.rpm) * (changing ? 0.09 : 0.14);
    this.revs = this.rpm / M.most;
    // The turbo: by the exhaust there is, so late from low revs; its boost let go of as the gas is.
    const blows = gas * smooth((this.rpm - 1500) / 1900);
    if (this.gasWas - gas > 0.02 && gas < 0.3 && this.boost > 0.45) { this.blown = this.boost; this.boost *= 0.3; }
    this.gasWas += (gas - this.gasWas) * 0.2;
    this.boost += (blows - this.boost) * (blows > this.boost ? 0.017 : 0.05);
    // The gears: held long with the gas down, changed up early without; down again for more of a pull, and kept so a while: in deep snow it had gone up and down between two.
    if (!back && this.since > 0.55) {
      const up = 2600 + 3700 * gas, down = 1300 + 1700 * gas;
      if (turns > (this.keeps > 0 ? 6200 : up) && this.gear < M.gears.length && this.air < 0.05) { this.gear++; this.since = 0; if (this.boost > 0.6) this.blown = this.boost * 0.6; }
      else if (turns < down && this.gear > 1) { this.gear--; this.since = 0; if (gas > 0.1) this.keeps = 25; }
    }
    const pull = (ratio * M.given) / FRAME.wheel / M.weighs;
    if (gas <= 0.02) return Math.abs(on) > 0.7 ? (14 + this.rpm * 0.004) * pull : 0;
    // (Eased off by itself as it goes far sideways: with all its pull on snow, any bend with the gas down was a spin.)
    return changing ? 0 : (1 - 0.75 * smooth((this.slide - 3) / 5)) * (pullAt(this.rpm) / (1 + M.turbo)) * (1 + M.turbo * this.boost) * gas * pull;
  }
  /** Run into something standing at a point, `r` metres across its middle: put off it, and sent back a little. How hard, m/s. */
  bump(x: number, z: number, r: number): number {
    const dx = this.at.x - x, dz = this.at.z - z, d = Math.hypot(dx, dz) || 1e-3, need = r + this.frame.track;
    if (d >= need) return 0;
    const ux = dx / d, uz = dz / d, into = -(this.v.x * ux + this.v.z * uz);
    this.at.x += ux * (need - d); this.at.z += uz * (need - d);
    if (into <= 0) return 0;
    this.v.x += ux * into * 1.3; this.v.z += uz * into * 1.3; this.v.multiplyScalar(0.94);
    this.dir(FWD);
    this.w.y += (FWD.x * uz - FWD.z * ux) * Math.min(2.2, into * 0.16) * -1;
    return into;
  }
}
const UPS = new Vector3(), FWD = new Vector3(), SIDE = new Vector3(), FORCE = new Vector3(), TURN = new Vector3(), NORMAL = new Vector3(), ARM = new Vector3(), AHEAD = new Vector3(), OVER = new Vector3(), LOW = new Vector3(), GO = new Vector3(), PUSH = new Vector3(), BACK = new Quaternion();
const smooth = (x: number) => { const t = Math.max(0, Math.min(1, x)); return t * t * (3 - 2 * t); };

/** All that lies under `g`, put together, one mesh to a paint. */
function oneOfEach(g: Group): void {
  const by = new Map<MeshStandardMaterial, BufferGeometry[]>(), home = g.matrixWorld.clone();
  g.updateWorldMatrix(true, true); home.copy(g.matrixWorld).invert();
  g.traverse((o) => {
    if (!(o instanceof Mesh)) return;
    const from = o.geometry as BufferGeometry, flat = from.index ? from.toNonIndexed() : from.clone();
    for (const k of Object.keys(flat.attributes)) if (k !== 'position' && k !== 'normal') flat.deleteAttribute(k);
    flat.applyMatrix4(home.clone().multiply(o.matrixWorld));
    const m = o.material as MeshStandardMaterial; if (!by.has(m)) by.set(m, []); by.get(m)!.push(flat);
    from.dispose();
  });
  g.clear();
  for (const [m, all] of by) { const mesh = new Mesh(mergeGeometries(all)!, m); mesh.castShadow = mesh.receiveShadow = true; g.add(mesh); for (const x of all) x.dispose(); }
}

/** Its handlebars: where their stem comes out of it, how far that leans back, how far up it they are and how far out their grips; and how far they turn for the front wheels' turning. */
const BARS = { at: [0, 0.7, 0.45] as const, tilt: -0.4, high: 0.5, out: 0.37, turns: 1.15 };
/** Where its rider's own nought is: under the saddle, its feet on the pegs. */
const SEAT = [0, 0.27, -0.2] as const, NOUGHT = new Vector3(...SEAT);
/** Its front arms: where they are fast to its frame, and where the springs' upper ends are. */
const ARMS = { x: 0.17, y: 0.36, spring: [0.15, 0.74, 0.02] as const }, SWING = { y: 0.38, z: -0.18 };

/** It as it is seen, and heard. Its own frame faces +z, its nought on the ground under its middle. */
export class Buggy {
  readonly group = new Group();
  private readonly body = new Group();
  private readonly wheels: Group[] = [];
  private readonly rolls: Group[] = [];
  private readonly tail: MeshStandardMaterial;
  private readonly column = new Group();
  private readonly bars = new Group();
  private readonly arms: Group[] = [];
  private readonly springs: Group[] = [];
  private readonly axle = new Group();
  private readonly swing = new Group();
  private readonly shock: Group;

  constructor() {
    const paint = (color: number, roughness: number, metalness = 0, side: Side = FrontSide) => new MeshStandardMaterial({ color, roughness, metalness, side });
    const cream = paint(0xe6dcc2, 0.4, 0.05, DoubleSide), mauve = paint(0x93808d, 0.45, 0.05, DoubleSide), yellow = paint(0xe8b416, 0.4, 0.1), dark = paint(0x1f2125, 0.6, 0.2), hide = paint(0x55585a, 0.85), steel = paint(0x9ba1a8, 0.3, 0.8), rubber = paint(0x1b1b1d, 0.95);
    const lamps = new MeshStandardMaterial({ color: 0xfff4d8, emissive: 0xffe9b8, emissiveIntensity: 2.2, roughness: 0.3 });
    this.tail = new MeshStandardMaterial({ color: 0x7a1512, emissive: 0xff2a1c, emissiveIntensity: 0.4, roughness: 0.4 });
    const part = (g: BufferGeometry, m: MeshStandardMaterial, into: Group = this.body, x = 0, y = 0, z = 0) => { const mesh = new Mesh(g, m); mesh.position.set(x, y, z); into.add(mesh); return mesh; };
    /** A piece by its outline from the side (each point how far on and how high; six numbers, a curve to the last two), so wide, about `x`, its edges rounded. */
    const slab = (m: MeshStandardMaterial, x: number, wide: number, outline: number[][], round = 0.03) => {
      const o = new Shape();
      outline.forEach((q, i) => (i === 0 ? o.moveTo(q[0], q[1]) : q.length === 2 ? o.lineTo(q[0], q[1]) : o.bezierCurveTo(q[0], q[1], q[2], q[3], q[4], q[5])));
      const g = new ExtrudeGeometry(o, { depth: Math.max(0.005, wide - 2 * round), bevelEnabled: true, bevelThickness: round, bevelSize: round, bevelSegments: 3, curveSegments: 10 });
      // (Drawn on across x and pushed out along z; turned so that on is on, and across is across.)
      g.translate(0, 0, -(wide - 2 * round) / 2); g.rotateY(-Math.PI / 2);
      return part(g, m, this.body, x);
    };
    const tube = (m: MeshStandardMaterial, r: number, points: number[][], into: Group = this.body, tight = 0.12) => part(new TubeGeometry(new CatmullRomCurve3(points.map(([x, y, z]) => new Vector3(x, y, z)), false, 'catmullrom', tight), points.length * 6, r, 8), m, into);
    /** A sheet of its bodywork, drawn smoothly through rows of points; `s`, -1 for its other side's. */
    const sheet = (m: MeshStandardMaterial, rows: number[][][], s = 1, fine = 5) => {
      const line = (ps: Vector3[], n: number) => new CatmullRomCurve3(ps, false, 'centripetal').getPoints(n), across = rows.map((r) => line(r.map(([x, y, z]) => new Vector3(x * s, y, z)), (r.length - 1) * fine));
      const down = across[0].map((_, i) => line(across.map((r) => r[i]), (rows.length - 1) * fine)), w = down.length, h = down[0].length, at: number[] = [], of: number[] = [];
      for (const l of down) for (const q of l) at.push(q.x, q.y, q.z);
      for (let i = 0; i + 1 < w; i++) for (let j = 0; j + 1 < h; j++) { const k = i * h + j; if (s > 0) of.push(k, k + 1, k + h, k + 1, k + h + 1, k + h); else of.push(k, k + h, k + 1, k + 1, k + h, k + h + 1); }
      const g = new BufferGeometry(); g.setAttribute('position', new Float32BufferAttribute(at, 3)); g.setIndex(of); g.computeVertexNormals();
      return part(g, m);
    };
    /** A coil spring about its damper, a metre long down from its group's nought, to be drawn as short as it is pressed. */
    const spring = (r: number, turns: number) => {
      const g = new Group(), coil: Vector3[] = [];
      for (let i = 0; i <= turns * 12; i++) { const a = (i * Math.PI) / 6; coil.push(new Vector3(Math.cos(a) * r, -0.12 - (0.66 * i) / (turns * 12), Math.sin(a) * r)); }
      part(new TubeGeometry(new CatmullRomCurve3(coil), turns * 14, 0.0145, 6), yellow, g);
      part(new CylinderGeometry(r * 0.5, r * 0.5, 0.62, 10), steel, g, 0, -0.32, 0); part(new CylinderGeometry(0.012, 0.012, 1, 8), steel, g, 0, -0.5, 0);
      for (const y of [-0.1, -0.79]) part(new CylinderGeometry(r * 1.2, r * 1.2, 0.03, 14), dark, g, 0, y, 0);
      this.group.add(g);
      return g;
    };
    const { track, base, wheel } = FRAME;
    // Its frame of tube, bare below: two rails each side from the bar before it to its tail, and what holds them apart.
    for (const s of [-1, 1]) {
      tube(dark, 0.02, [[s * 0.12, 0.3, 0.98], [s * 0.15, 0.27, 0.7], [s * 0.15, 0.27, -0.2], [s * 0.13, 0.5, -0.42], [s * 0.12, 0.8, -0.95]]);
      tube(dark, 0.018, [[s * 0.12, 0.3, 0.98], [s * 0.14, 0.62, 0.74], [s * 0.12, 0.76, 0.4], [s * 0.12, 0.74, -0.2], [s * 0.12, 0.8, -0.95]]);
      tube(dark, 0.016, [[s * 0.15, 0.27, 0.3], [s * 0.12, 0.75, 0.36]]);
      // The bar before it, bent round its front, and its rungs.
      tube(dark, 0.02, [[s * 0.12, 0.3, 0.9], [s * 0.17, 0.32, 1.1], [s * 0.17, 0.52, 1.13], [s * 0.1, 0.62, 1.0], [s * 0.1, 0.66, 0.86]]);
      // The pegs the feet are on, their guards behind them, out to the back wheel.
      const peg = part(new CylinderGeometry(0.022, 0.022, 0.2, 10), steel, this.body, s * 0.28, 0.3, 0.04); peg.rotation.z = Math.PI / 2;
      tube(dark, 0.014, [[s * 0.36, 0.32, 0.12], [s * 0.4, 0.31, -0.05], [s * 0.36, 0.31, -0.24], [s * 0.15, 0.32, -0.26]]);
    }
    for (const [y, z] of [[0.36, 1.12], [0.5, 1.135]]) tube(dark, 0.016, [[-0.17, y, z], [0.17, y, z]]);
    // Its engine, bare between them: the case, the barrel with its fins, the head; its pipe round and back to the silencer under its tail.
    slab(dark, 0, 0.26, [[-0.2, 0.3], [0.24, 0.3], [0.3, 0.42], [0.1, 0.52], [-0.22, 0.5]], 0.03);
    for (const s of [-1, 1]) { const lid = part(new CylinderGeometry(0.095, 0.105, 0.05, 20), steel, this.body, s * 0.15, 0.4, s > 0 ? 0.0 : 0.05); lid.rotation.z = Math.PI / 2; }
    for (let i = 0; i < 6; i++) part(new BoxGeometry(0.2, 0.012, 0.2), steel, this.body, 0, 0.53 + i * 0.026, 0.1);
    part(new BoxGeometry(0.15, 0.24, 0.15), dark, this.body, 0, 0.6, 0.1);
    tube(steel, 0.022, [[-0.03, 0.64, 0.2], [-0.12, 0.6, 0.3], [-0.19, 0.52, 0.16], [-0.18, 0.58, -0.3], [-0.17, 0.68, -0.6]]);
    const can = part(new CylinderGeometry(0.055, 0.05, 0.42, 16), steel, this.body, -0.17, 0.73, -0.8); can.rotation.x = Math.PI / 2 + 0.2;
    // The bodywork: the nose, sharp and drawn back up to the bars; its side sheets; the guards, small ones before and long ones swept up behind.
    const arch = (w: number, y: number, z: number, deep = 0.09) => [[-w, y - deep, z - 0.02], [-w * 0.6, y - 0.012, z], [0, y + 0.012, z + 0.01], [w * 0.6, y - 0.012, z], [w, y - deep, z - 0.02]];
    sheet(cream, [arch(0.05, 0.6, 1.02, 0.03), arch(0.12, 0.72, 0.9), arch(0.18, 0.86, 0.7), arch(0.19, 0.95, 0.5), arch(0.15, 0.97, 0.36)]);
    for (const s of [-1, 1]) {
      sheet(cream, [[[0.05, 0.57, 1.02], [0.06, 0.52, 0.98]], [[0.12, 0.63, 0.88], [0.15, 0.55, 0.84]], [[0.18, 0.77, 0.68], [0.22, 0.62, 0.66]], [[0.19, 0.86, 0.48], [0.235, 0.7, 0.44]], [[0.15, 0.88, 0.34], [0.2, 0.74, 0.28]]], s);
      sheet(mauve, [[[0.2, 0.74, 0.5], [0.24, 0.62, 0.52], [0.23, 0.5, 0.5]], [[0.17, 0.86, 0.3], [0.24, 0.66, 0.24], [0.22, 0.5, 0.26]], [[0.14, 0.86, 0.02], [0.2, 0.7, -0.02], [0.17, 0.58, 0.0]], [[0.12, 0.82, -0.3], [0.15, 0.74, -0.3], [0.14, 0.68, -0.3]]], s);
      // (The lamps: a dark slot either side of the nose, lit within; and two black vents over them.)
      const slot = part(new BoxGeometry(0.05, 0.03, 0.2), dark, this.body, s * 0.105, 0.795, 0.815); slot.rotation.set(0.6, s * 0.32, s * -0.42);
      const lamp = part(new BoxGeometry(0.034, 0.03, 0.15), lamps, this.body, s * 0.108, 0.802, 0.822); lamp.rotation.copy(slot.rotation);
      const vent = part(new BoxGeometry(0.03, 0.012, 0.17), dark, this.body, s * 0.07, 0.925, 0.6); vent.rotation.set(0.42, s * 0.12, s * -0.12);
      sheet(cream, [[[0.17, 0.72, 0.84], [0.27, 0.77, 0.93], [0.4, 0.75, 0.95]], [[0.19, 0.8, 0.66], [0.36, 0.86, 0.74], [0.56, 0.83, 0.76]], [[0.2, 0.84, 0.48], [0.38, 0.89, 0.5], [0.61, 0.85, 0.5]], [[0.19, 0.82, 0.32], [0.33, 0.86, 0.26], [0.5, 0.83, 0.2]]], s);
      const back = [[[0.14, 0.78, -0.12], [0.24, 0.64, -0.2], [0.3, 0.46, -0.24]], [[0.13, 0.86, -0.34], [0.34, 0.83, -0.34], [0.52, 0.66, -0.3]], [[0.12, 0.89, -0.6], [0.38, 0.93, -0.62], [0.62, 0.87, -0.62]], [[0.12, 0.93, -0.9], [0.34, 0.99, -0.94], [0.55, 0.97, -0.98]], [[0.13, 0.97, -1.1], [0.26, 1.03, -1.2], [0.4, 1.05, -1.3]]];
      sheet(cream, back, s);
      tube(yellow, 0.007, back.map((r) => [r[2][0] * s, r[2][1], r[2][2]]));
    }
    slab(cream, 0, 0.25, [[-0.62, 0.84], [-1.06, 0.92], [-1.12, 0.98], [-0.62, 0.92]], 0.02);
    const lit = part(new BoxGeometry(0.16, 0.035, 0.03), this.tail, this.body, 0, 0.945, -1.14); lit.rotation.x = 0.3;
    // The saddle, from the tank down to where one sits and up again behind.
    slab(cream, 0, 0.24, [[0.4, 0.8], [0.42, 0.93], [0.24, 0.965], [0.04, 0.9], [0.0, 0.8]], 0.035);
    slab(hide, 0, 0.23, [[0.14, 0.8], [0.18, 0.935], [0.02, 0.9, -0.1, 0.835, -0.25, 0.84], [-0.45, 0.85, -0.6, 0.9, -0.78, 0.955], [-0.8, 0.88], [-0.5, 0.78]], 0.045);
    // Its handlebars, on their stem: the bar, its cross-piece and its pad, the grips, levers and guards' ends; its clock before it, and its cables.
    this.column.position.set(...BARS.at); this.column.rotation.x = BARS.tilt;
    const bar = this.bars, H1 = BARS.high;
    part(new CylinderGeometry(0.024, 0.028, H1, 10), dark, bar, 0, H1 / 2, 0);
    tube(dark, 0.013, [[-0.44, H1 + 0.03, -0.09], [-0.24, H1 + 0.045, -0.03], [-0.1, H1 - 0.05, 0], [0.1, H1 - 0.05, 0], [0.24, H1 + 0.045, -0.03], [0.44, H1 + 0.03, -0.09]], bar);
    tube(dark, 0.01, [[-0.2, H1 + 0.03, -0.02], [0.2, H1 + 0.03, -0.02]], bar);
    part(new BoxGeometry(0.24, 0.06, 0.09), dark, bar, 0, H1 + 0.025, -0.01);
    part(new BoxGeometry(0.1, 0.075, 0.05), dark, bar, -0.2, H1 + 0.075, 0.02);
    for (const s of [-1, 1]) {
      const grip = part(new CylinderGeometry(0.019, 0.019, 0.13, 12), hide, bar, s * (BARS.out + 0.01), H1 + 0.034, -0.075); grip.rotation.set(0, s * 0.3, Math.PI / 2);
      tube(steel, 0.006, [[s * 0.27, H1 + 0.03, 0.0], [s * 0.34, H1 + 0.02, 0.02], [s * 0.45, H1 + 0.01, -0.01]], bar);
      tube(yellow, 0.008, [[s * 0.24, H1 + 0.03, 0.01], [s * 0.15, H1 + 0.09, 0.09], [s * 0.06, H1 - 0.05, 0.12], [s * 0.04, 0.12, 0.05]], bar, 0.6);
    }
    this.column.add(bar); this.body.add(this.column);
    // What its wheels are held by, moving with them: before, two arms a side and a yellow spring; behind, one arm to the axle between them.
    const reach = track - ARMS.x - 0.1;
    for (const s of [1, -1]) {
      const arm = new Group();
      for (const y of [0, 0.13]) { tube(dark, 0.014, [[0, y, -0.15], [s * reach, y * 0.8, 0]], arm); tube(dark, 0.014, [[0, y, 0.13], [s * reach, y * 0.8, 0]], arm); }
      part(new BoxGeometry(0.045, 0.17, 0.06), steel, arm, s * reach, 0.05, 0);
      arm.position.set(s * ARMS.x, ARMS.y - 0.05, base); this.group.add(arm); this.arms.push(arm);
      this.springs.push(spring(0.045, 7));
    }
    const across = part(new CylinderGeometry(0.024, 0.024, 2 * track - 0.1, 12), steel, this.axle); across.rotation.z = Math.PI / 2;
    const cog = part(new CylinderGeometry(0.11, 0.11, 0.012, 28), dark, this.axle, 0.13, 0, 0); cog.rotation.z = Math.PI / 2;
    const disc = part(new CylinderGeometry(0.085, 0.085, 0.01, 24), steel, this.axle, -0.14, 0, 0); disc.rotation.z = Math.PI / 2;
    const case_ = part(new CylinderGeometry(0.05, 0.05, 0.2, 14), dark, this.axle); case_.rotation.z = Math.PI / 2;
    const far = base + SWING.z;
    for (const s of [-1, 1]) tube(dark, 0.024, [[s * 0.09, 0, 0], [s * 0.09, 0.01, -far * 0.5], [s * 0.07, 0, -far]], this.swing);
    for (const y of [-0.06, 0.085]) tube(dark, 0.007, [[0.13, y * 0.7, -0.02], [0.13, y, -far]], this.swing);
    this.swing.position.set(0, SWING.y, SWING.z);
    this.shock = spring(0.05, 7);
    this.group.add(this.axle, this.swing);
    // The wheels: a fat tyre with its knobs in slanting rows, wider behind, and a dished grey rim.
    for (let i = 0; i < 4; i++) {
      const hub = new Group(), roll = new Group(), wide = i < 2 ? 1.05 : 1.35, s = i % 2 ? -1 : 1;
      const tyre = part(new TorusGeometry(0.7, 0.27, 12, 30), rubber, roll); tyre.rotation.y = Math.PI / 2; tyre.scale.z = wide;
      for (let k = 0; k < 20; k++) for (const e of [-1, 0, 1]) {
        const a = ((k + (e ? 0.5 : 0)) * Math.PI) / 10, out = e ? 0.925 : 0.975, spin = new Group(), knob = part(new BoxGeometry((e ? 0.17 : 0.2) * wide, 0.075, 0.13), rubber, spin, e * 0.17 * wide, out, 0);
        knob.rotation.set(0, e ? e * 0.5 : k % 2 ? 0.45 : -0.45, e * -0.5); spin.rotation.x = a; roll.add(spin);
      }
      const rim = part(new CylinderGeometry(0.5, 0.5, 0.36 * wide, 24, 1, true), steel, roll); rim.rotation.z = Math.PI / 2;
      const lip = part(new TorusGeometry(0.5, 0.035, 8, 28), steel, roll, s * 0.19 * wide); lip.rotation.y = Math.PI / 2;
      const dish = part(new CylinderGeometry(0.48, 0.3, 0.1, 24), dark, roll, s * 0.08); dish.rotation.z = s * -Math.PI / 2;
      for (let k = 0; k < 8; k++) { const a = (k * Math.PI) / 4, spoke = part(new BoxGeometry(0.03, 0.42, 0.07), steel, roll, s * 0.13, Math.cos(a) * 0.29, Math.sin(a) * 0.29); spoke.rotation.x = a; }
      const cap = part(new CylinderGeometry(0.13, 0.15, 0.12, 14), steel, roll, s * 0.17); cap.rotation.z = s * -Math.PI / 2;
      hub.add(roll); hub.scale.setScalar(wheel); this.group.add(hub);
      this.wheels.push(hub); this.rolls.push(roll);
    }
    this.group.add(this.body);
    // (All of one paint that moves together, one thing to draw: it had been some hundreds.)
    this.bars.removeFromParent();
    for (const g of [this.body, this.bars, this.axle, this.swing, this.shock, ...this.arms, ...this.springs, ...this.rolls]) oneOfEach(g);
    this.column.add(this.bars); this.body.add(this.column);
    this.group.visible = false;
    this.group.name = 'quad';
  }
  /** As it is driven: its body, its wheels on their springs, steered and turned, and its arms and springs as those have them. */
  place(d: Drive, _dt: number, braking: boolean) {
    this.group.visible = true;
    d.foot(this.group.position); this.group.quaternion.copy(d.q);
    d.wheels.forEach((k, i) => {
      this.wheels[i].position.set(k.x, FRAME.wheel + Math.max(-0.12, Math.min(0.2, k.press - SPRING.sags)), k.z);
      this.wheels[i].rotation.y = k.front ? d.steer : 0;
      this.rolls[i].rotation.x = k.spin % (2 * Math.PI);
    });
    this.bars.rotation.y = d.steer * BARS.turns;
    const between = (g: Group, from: Vector3, to: Vector3) => { g.position.copy(from); const l = from.distanceTo(to); g.quaternion.setFromUnitVectors(LOW.set(0, -1, 0), to.clone().sub(from).normalize()); g.scale.set(1, l, 1); };
    for (const i of [0, 1]) {
      const s = i ? -1 : 1, w = this.wheels[i].position, long = FRAME.track - ARMS.x - 0.1, rise = Math.asin(Math.max(-0.7, Math.min(0.7, (w.y - 0.05 - this.arms[i].position.y) / long)));
      this.arms[i].rotation.z = s * rise;
      between(this.springs[i], new Vector3(s * ARMS.spring[0], ARMS.spring[1], FRAME.base + ARMS.spring[2]), new Vector3(s * (ARMS.x + long * 0.66 * Math.cos(rise)), this.arms[i].position.y + long * 0.66 * Math.sin(rise) + 0.03, FRAME.base));
    }
    const l = this.wheels[2].position, r = this.wheels[3].position, mid = (l.y + r.y) / 2;
    this.axle.position.set(0, mid, -FRAME.base); this.axle.rotation.set(0, 0, Math.atan2(l.y - r.y, l.x - r.x));
    this.swing.rotation.x = Math.atan2(mid - SWING.y, FRAME.base + SWING.z);
    between(this.shock, new Vector3(0, 0.76, -0.36), new Vector3(0, SWING.y + (mid - SWING.y) * 0.62 + 0.03, SWING.z - (FRAME.base + SWING.z) * 0.62));
    this.tail.emissiveIntensity = braking ? 3 : 0.4;
    this.group.updateMatrixWorld(true);
  }
  /** Where its rider's own nought is, in the world: under its saddle, as high as its pegs. */
  stand(out = new Vector3()) { return this.group.localToWorld(out.set(...SEAT)); }
  /** Where the rider's two wrists are to be, as it holds the bars, in its own frame (its nought where `stand` is). */
  grips(): { l: Vector3; r: Vector3 } {
    const at = (s: number) => new Vector3(s * BARS.out, BARS.high + 0.065, -0.145).applyQuaternion(this.bars.quaternion).applyQuaternion(this.column.quaternion).add(this.column.position).sub(NOUGHT);
    return { l: at(1), r: at(-1) };
  }
  hide() { this.group.visible = false; }

  private heard: { out: GainNode; low: OscillatorNode; beat: OscillatorNode; tone: BiquadFilterNode; tyres: GainNode; whistle: OscillatorNode; spun: GainNode; psh: GainNode; c: AudioContext } | null = null;
  /**
   * Heard so loud (0 to 1): its engine as fast as it turns (four cylinders, two of them fired each turn), quieter as its gear is changed; its
   * turbo's whistle, and the sigh of its boost let go; and its tyres sliding. None, and nothing is begun for it.
   */
  hear(loud: number, d: Drive | null, gas: number) {
    const revs = d?.revs ?? 0, sliding = d && d.air === 0 ? d.slide + d.spin * 0.6 : 0;
    try {
      if (!this.heard) {
        if (loud <= 0) return;
        const c = sharedAudioContext(), out = c.createGain(), low = c.createOscillator(), beat = c.createOscillator(), half = c.createGain(), tone = c.createBiquadFilter(), tyres = c.createGain(), hiss = c.createBiquadFilter(), whistle = c.createOscillator(), spun = c.createGain(), psh = c.createGain(), sigh = c.createBiquadFilter(), noise = c.createBufferSource(), buf = c.createBuffer(1, c.sampleRate, c.sampleRate), d = buf.getChannelData(0);
        for (let i = 0, a = 7; i < d.length; i++) { a = (a * 48271) % 2147483647; d[i] = (a / 2147483647) * 2 - 1; }
        low.type = 'sawtooth'; beat.type = 'square'; half.gain.value = 0.35; tone.type = 'lowpass'; tone.Q.value = 2.5;
        noise.buffer = buf; noise.loop = true; hiss.type = 'bandpass'; hiss.frequency.value = 900; hiss.Q.value = 0.6; tyres.gain.value = 0; out.gain.value = 0;
        low.connect(tone); beat.connect(half).connect(tone); tone.connect(out); noise.connect(hiss).connect(tyres).connect(out); out.connect(c.destination);
        whistle.type = 'sine'; spun.gain.value = 0; psh.gain.value = 0; sigh.type = 'highpass'; sigh.frequency.value = 2600;
        whistle.connect(spun).connect(out); noise.connect(sigh).connect(psh).connect(out);
        low.start(); beat.start(); noise.start(); whistle.start();
        this.heard = { out, low, beat, tone, tyres, whistle, spun, psh, c };
      }
      const h = this.heard, t = h.c.currentTime, turns = (revs * MOTOR.most) / 30, works = d && d.since < MOTOR.shift ? 0.35 : 0.45 + 0.55 * Math.max(0, gas);
      h.out.gain.setTargetAtTime(0.13 * loud * (0.7 + 0.3 * works), t, 0.06); h.low.frequency.setTargetAtTime(turns, t, 0.05); h.beat.frequency.setTargetAtTime(turns / 2, t, 0.05);
      h.tone.frequency.setTargetAtTime((260 + 1700 * revs * revs) * (0.5 + 0.5 * works), t, 0.05); h.tyres.gain.setTargetAtTime(1.6 * Math.min(1, sliding / 7), t, 0.08);
      h.whistle.frequency.setTargetAtTime(2400 + 5200 * (d?.boost ?? 0), t, 0.08); h.spun.gain.setTargetAtTime(0.045 * (d?.boost ?? 0) ** 2, t, 0.08);
      if (d && d.blown > 0) { h.psh.gain.cancelScheduledValues(t); h.psh.gain.setValueAtTime(0.5 * d.blown, t); h.psh.gain.setTargetAtTime(0, t + 0.04, 0.09); }
    } catch { /* (No sound to be had: driven without.) */ }
    if (d) d.blown = 0;
  }
}
