/**
 * The snow buggy (asked: "add a quad / snow buggy vehicle that the player can drive on the roads, it can traverse also snow but not
 * superfast. this should have fun to play and drive physics to explore the roads"; and then "you can change the buggy into a traditional
 * style, the horse can be hidden when driving it"): an open dune buggy of the old kind, made here in code: a rounded tub on four fat studded
 * tyres, a cage of tube over it, two bucket seats, its engine bare behind them. Its driver sits at the wheel; a horse is not taken along.
 *
 * `Drive` is how it goes, with nothing of the picture in it, so that it can be tried without the game: one stiff body on four springs,
 * each wheel's grip its own, by what lies under it and how hard it is pressed to it. What makes it slide, squat, lean, leap and land is
 * only that. A few things are kinder than they are (`KIND`): it steers into its own slides, rights itself, and its tyres push it low
 * down, so that it slides where a real one would roll. The page says what lies under it, and stops it at trees and water (`slope.ts`).
 */
import { BoxGeometry, CatmullRomCurve3, CylinderGeometry, ExtrudeGeometry, Group, Mesh, MeshStandardMaterial, Quaternion, Shape, SphereGeometry, TorusGeometry, TubeGeometry, Vector3, type BufferGeometry } from 'three';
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
export const FRAME = { track: 0.8, base: 1.2, wheel: 0.42, deck: 0.62 };
export type Frame = typeof FRAME;

const G = 9.81, H = 1 / 120, SPRING = { k: 17, harder: 60, damp: 1.75, sags: G / 4 / 17, most: 0.5 };
const KIND = { counter: 0.42, loose: 0.12, low: 0.3, right: 7, airTurn: 1.1, airPitch: 1.2 };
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
  idle: 900, most: 6900, stall: 1700, gears: [21.5, 14, 10, 7.6, 6.1], back: 20, turbo: 0.75, weighs: 900, given: 0.9, shift: 0.2,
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
    t.set(t.x / (0.62 * b * b + 0.1), t.y / (0.62 * (b * b + tr * tr)), t.z / (0.75 * tr * tr + 0.1)).applyQuaternion(q);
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

/** The wheel it is steered by: where, how far tipped on, how large, and how far it is turned for the front wheels' turning. */
const COLUMN = { at: [0.3, 0.95, 0.17] as const, tilt: 0.5, r: 0.17, turns: 2.4 };
const SEAT = [0.3, 0.36, -0.27] as const, NOUGHT = new Vector3(...SEAT);

/** It as it is seen, and heard. Its own frame faces +z, its nought on the ground under its middle. */
export class Buggy {
  readonly group = new Group();
  private readonly body = new Group();
  private readonly wheels: Group[] = [];
  private readonly rolls: Group[] = [];
  private readonly flag = new Group();
  private readonly lamps: MeshStandardMaterial;
  private readonly tail: MeshStandardMaterial;
  private readonly column = new Group();
  private readonly wheel = new Group();

  constructor() {
    const paint = (color: number, roughness: number, metalness = 0) => new MeshStandardMaterial({ color, roughness, metalness });
    const red = paint(0xc2301f, 0.3, 0.1), cream = paint(0xeee3c8, 0.45), dark = paint(0x24262a, 0.7), hide = paint(0x3a2a20, 0.75), steel = paint(0xaab0b6, 0.28, 0.8), rubber = paint(0x17181a, 0.92);
    const glass = new MeshStandardMaterial({ color: 0xcfe4ee, roughness: 0.08, metalness: 0.2, transparent: true, opacity: 0.16, depthWrite: false });
    this.lamps = new MeshStandardMaterial({ color: 0xfff4d8, emissive: 0xffe9b8, emissiveIntensity: 2.2, roughness: 0.3 });
    this.tail = new MeshStandardMaterial({ color: 0x7a1512, emissive: 0xff2a1c, emissiveIntensity: 0.4, roughness: 0.4 });
    const part = (g: BufferGeometry, m: MeshStandardMaterial, into: Group = this.body, x = 0, y = 0, z = 0) => { const mesh = new Mesh(g, m); mesh.castShadow = m !== glass; mesh.receiveShadow = true; mesh.position.set(x, y, z); into.add(mesh); return mesh; };
    /** A piece by its outline from the side (each point how far on and how high; six numbers, a curve to the last two), so wide, about `x`, its edges rounded. */
    const slab = (m: MeshStandardMaterial, x: number, wide: number, outline: number[][], round = 0.03) => {
      const o = new Shape();
      outline.forEach((p, i) => (i === 0 ? o.moveTo(p[0], p[1]) : p.length === 2 ? o.lineTo(p[0], p[1]) : o.bezierCurveTo(p[0], p[1], p[2], p[3], p[4], p[5])));
      const g = new ExtrudeGeometry(o, { depth: Math.max(0.005, wide - 2 * round), bevelEnabled: true, bevelThickness: round, bevelSize: round, bevelSegments: 3, curveSegments: 10 });
      // (Drawn on across x and pushed out along z; turned so that on is on, and across is across.)
      g.translate(0, 0, -(wide - 2 * round) / 2); g.rotateY(-Math.PI / 2);
      return part(g, m, this.body, x);
    };
    const tube = (m: MeshStandardMaterial, r: number, points: number[][], into: Group = this.body) => part(new TubeGeometry(new CatmullRomCurve3(points.map(([x, y, z]) => new Vector3(x, y, z)), false, 'catmullrom', 0.12), points.length * 7, r, 8), m, into);
    const { track, base, wheel } = FRAME;
    // The tub: its floor, its sides cut low for getting in over, its nose rounded down between the front wheels, and its tail.
    slab(dark, 0, 1.2, [[-0.9, 0.32], [0.95, 0.32], [0.95, 0.35], [-0.9, 0.35]], 0.02);
    for (const s of [-1, 1]) slab(red, s * 0.6, 0.1, [[0.86, 0.32], [0.95, 0.86], [0.62, 0.88], [0.4, 0.84, 0.34, 0.62, 0.14, 0.6], [-0.16, 0.58], [-0.4, 0.6, -0.44, 0.84, -0.66, 0.86], [-0.9, 0.86], [-0.88, 0.32]]);
    slab(red, 0, 1.18, [[0.66, 0.4], [0.96, 0.4], [0.99, 0.84], [0.72, 0.92], [0.64, 0.9]]);
    slab(red, 0, 0.88, [[0.9, 0.38], [1.62, 0.38], [1.84, 0.4, 1.9, 0.58, 1.78, 0.68], [1.6, 0.82, 1.25, 0.88, 0.9, 0.9]], 0.06);
    slab(cream, 0, 0.2, [[0.9, 0.5], [1.62, 0.5], [1.84, 0.5, 1.915, 0.6, 1.795, 0.7], [1.6, 0.838, 1.25, 0.9, 0.9, 0.92]], 0.012).scale.set(1, 1, 1);
    slab(red, 0, 0.88, [[-0.8, 0.4], [-1.16, 0.46], [-1.34, 0.56, -1.36, 0.72, -1.22, 0.8], [-1.1, 0.86, -0.95, 0.88, -0.8, 0.88]], 0.05);
    slab(dark, 0, 1.04, [[0.52, 0.72], [0.66, 0.7], [0.66, 0.9], [0.56, 0.9]], 0.02);
    // The guards, swept over the wheels.
    for (const s of [-1, 1]) for (const e of [-1, 1]) {
      const o = new Shape(), from = 0.3, to = Math.PI - 0.35, r = wheel + 0.17;
      o.absarc(0, 0, r, from, to, false); o.absarc(0, 0, r - 0.03, to, from, true);
      const g = new ExtrudeGeometry(o, { depth: 0.4, bevelEnabled: true, bevelThickness: 0.02, bevelSize: 0.02, bevelSegments: 2, curveSegments: 18 });
      g.translate(0, 0, -0.2); g.rotateY(-Math.PI / 2);
      part(g, red, this.body, s * (track - 0.02), wheel + 0.02, e * base);
      tube(steel, 0.024, [[s * 0.36, 0.42, e * (base - 0.08)], [s * (track - 0.14), wheel, e * base]]);
      tube(steel, 0.02, [[s * 0.36, 0.42, e * (base + 0.12)], [s * (track - 0.14), wheel, e * base]]);
    }
    // The cage: a hoop behind the seats and one at the glass, the rails between them, and stays down to the tail.
    tube(cream, 0.03, [[-0.55, 0.6, -0.62], [-0.55, 1.3, -0.62], [-0.44, 1.72, -0.62], [0.44, 1.72, -0.62], [0.55, 1.3, -0.62], [0.55, 0.6, -0.62]]);
    tube(cream, 0.03, [[-0.55, 0.86, 0.76], [-0.5, 1.4, 0.46], [-0.43, 1.7, 0.24], [0.43, 1.7, 0.24], [0.5, 1.4, 0.46], [0.55, 0.86, 0.76]]);
    for (const s of [-1, 1]) {
      tube(cream, 0.027, [[s * 0.43, 1.71, 0.24], [s * 0.43, 1.73, -0.62]]);
      tube(cream, 0.027, [[s * 0.46, 1.62, -0.63], [s * 0.38, 0.84, -1.24]]);
      // The lamps: two in round pods on its nose, two on the cage; and its tail's.
      const pod = (r: number, x: number, y: number, z: number) => { const cup = part(new CylinderGeometry(r, r * 0.6, r * 1.3, 18), steel, this.body, x, y, z); cup.rotation.x = Math.PI / 2; const lens = part(new SphereGeometry(r * 0.9, 16, 10), this.lamps, this.body, x, y, z + r * 0.62); lens.scale.z = 0.35; };
      pod(0.12, s * 0.34, 0.86, 1.44); pod(0.075, s * 0.2, 1.8, 0.28);
      const lit = part(new CylinderGeometry(0.055, 0.055, 0.05, 14), this.tail, this.body, s * 0.33, 0.7, -1.36); lit.rotation.x = Math.PI / 2;
      // Its two pipes, up out of the engine; and the seats.
      tube(steel, 0.036, [[s * 0.16, 0.5, -1.4], [s * 0.24, 0.52, -1.72], [s * 0.26, 0.8, -1.82], [s * 0.26, 1.08, -1.86]]);
      const back = slab(hide, s * 0.3, 0.46, [[-0.47, 0.44], [-0.35, 0.44], [-0.44, 0.8, -0.5, 1.0, -0.53, 1.16], [-0.6, 1.16]], 0.035); back.name = 'seat';
      slab(hide, s * 0.3, 0.46, [[-0.46, 0.37], [0.1, 0.37], [0.12, 0.46], [-0.1, 0.44], [-0.46, 0.42]], 0.03);
    }
    // The glass, in its frame; the bull bar; and the engine, bare behind it, with its fan's round housing.
    slab(glass, 0, 0.94, [[0.735, 0.92], [0.53, 1.29], [0.525, 1.29], [0.73, 0.92]], 0.002);
    tube(steel, 0.014, [[-0.48, 0.92, 0.735], [-0.47, 1.3, 0.528], [0.47, 1.3, 0.528], [0.48, 0.92, 0.735]]);
    tube(steel, 0.028, [[-0.3, 0.4, 1.7], [-0.32, 0.46, 1.98], [-0.26, 0.72, 2.0], [0.26, 0.72, 2.0], [0.32, 0.46, 1.98], [0.3, 0.4, 1.7]]);
    tube(steel, 0.024, [[-0.32, 0.5, 1.99], [0.32, 0.5, 1.99]]);
    part(new BoxGeometry(0.62, 0.26, 0.34), dark, this.body, 0, 0.5, -1.5);
    for (const s of [-1, 1]) for (let i = 0; i < 4; i++) part(new BoxGeometry(0.16, 0.022, 0.3), steel, this.body, s * 0.37, 0.42 + i * 0.05, -1.5);
    const fan = part(new CylinderGeometry(0.17, 0.17, 0.12, 20), steel, this.body, 0, 0.78, -1.5); fan.rotation.x = Math.PI / 2;
    const pulley = part(new CylinderGeometry(0.07, 0.07, 0.16, 14), dark, this.body, 0, 0.78, -1.52); pulley.rotation.x = Math.PI / 2;
    const snail = part(new TorusGeometry(0.075, 0.045, 10, 20), steel, this.body, 0.3, 0.7, -1.62); snail.rotation.y = 0.5;
    // The wheel it is steered by, on its column; and a pennant on a whip at its tail, for being seen over a snowbank.
    this.column.position.set(...COLUMN.at); this.column.rotation.x = COLUMN.tilt;
    part(new TorusGeometry(COLUMN.r, 0.017, 8, 28), dark, this.wheel);
    for (let i = 0; i < 3; i++) { const a = Math.PI / 6 + (i * 2 * Math.PI) / 3, spoke = part(new BoxGeometry(COLUMN.r, 0.028, 0.008), steel, this.wheel, (Math.cos(a) * COLUMN.r) / 2, (Math.sin(a) * COLUMN.r) / 2); spoke.rotation.z = a; }
    const post = part(new CylinderGeometry(0.02, 0.02, 0.42, 8), dark, this.column, 0, 0, 0.2); post.rotation.x = Math.PI / 2;
    this.column.add(this.wheel);
    part(new CylinderGeometry(0.008, 0.012, 1.7, 6), dark, this.flag).position.y = 0.85;
    part(new BoxGeometry(0.015, 0.22, 0.38), cream, this.flag, 0, 1.56, -0.19);
    this.flag.position.set(-0.4, 0.84, -1.12);
    this.body.add(this.column, this.flag);
    // The wheels: a fat tyre with its lugs, a pale steel rim and its chromed cap.
    for (let i = 0; i < 4; i++) {
      const hub = new Group(), roll = new Group();
      const tyre = part(new TorusGeometry(0.72, 0.28, 12, 28), rubber, roll); tyre.rotation.y = Math.PI / 2; tyre.scale.z = 1.35;
      const rim = part(new CylinderGeometry(0.5, 0.5, 0.5, 20), cream, roll); rim.rotation.z = Math.PI / 2;
      for (let k = 0; k < 5; k++) { const a = (k * 2 * Math.PI) / 5, hole = part(new CylinderGeometry(0.09, 0.09, 0.52, 8), dark, roll, 0, Math.cos(a) * 0.33, Math.sin(a) * 0.33); hole.rotation.z = Math.PI / 2; }
      const cap = part(new CylinderGeometry(0.16, 0.16, 0.6, 14), steel, roll); cap.rotation.z = Math.PI / 2;
      for (let k = 0; k < 16; k++) { const a = (k * Math.PI) / 8, lug = part(new BoxGeometry(0.6, 0.07, 0.13), rubber, roll, 0, Math.cos(a) * 0.985, Math.sin(a) * 0.985); lug.rotation.x = a; }
      hub.add(roll); hub.scale.setScalar(wheel); this.group.add(hub);
      this.wheels.push(hub); this.rolls.push(roll);
    }
    this.group.add(this.body);
    this.group.visible = false;
    this.group.name = 'snow buggy';
  }
  private whip = 0;
  private whipRate = 0;
  /** As it is driven: its body, its wheels on their springs, steered and turned, and its pennant whipping. */
  place(d: Drive, dt: number, braking: boolean) {
    this.group.visible = true;
    d.foot(this.group.position); this.group.quaternion.copy(d.q);
    d.wheels.forEach((k, i) => {
      this.wheels[i].position.set(k.x, FRAME.wheel + Math.max(-0.12, Math.min(0.34, k.press - SPRING.sags)), k.z);
      this.wheels[i].rotation.y = k.front ? d.steer : 0;
      this.rolls[i].rotation.x = k.spin % (2 * Math.PI);
    });
    this.wheel.rotation.z = -d.steer * COLUMN.turns;
    const to = -Math.min(0.5, d.speed * 0.012) - d.w.x * 0.05;
    this.whipRate += ((to - this.whip) * 90 - this.whipRate * 4) * Math.min(dt, 0.03); this.whip += this.whipRate * Math.min(dt, 0.03);
    this.flag.rotation.set(this.whip, 0, 0);
    this.tail.emissiveIntensity = braking ? 3 : 0.4;
    this.group.updateMatrixWorld(true);
  }
  /** Where its driver's own nought is, in the world: on its floor, under the seat at its left. */
  stand(out = new Vector3()) { return this.group.localToWorld(out.set(...SEAT)); }
  /** Where the driver's two wrists are to be, as it holds the wheel, in its own frame (its nought where `stand` is). */
  grips(): { l: Vector3; r: Vector3 } {
    // (Turned with the wheel as far as arms go without crossing.)
    const turned = Math.max(-0.75, Math.min(0.75, this.wheel.rotation.z));
    const at = (a: number) => new Vector3(Math.cos(a + turned) * COLUMN.r, Math.sin(a + turned) * COLUMN.r - 0.015, -0.075).applyQuaternion(this.column.quaternion).add(this.column.position).sub(NOUGHT);
    return { l: at(0.35), r: at(Math.PI - 0.35) };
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
