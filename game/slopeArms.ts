/**
 * The arms a rider takes up against the orcs, one after another as it brings them down (asked: "can we make a weapon progression
 * here: starting with the sword (currently on back) you can swing and slay or ride over enemies: 10 more killed, you get a pistol;
 * pistol doesnt have automatic fire, you click per shot; 15 more killed you get a shotgun; 20 more killed you get a flamethrower; 25
 * more killed you get the submachinegun; 30 more killed you get a lightning gun that shoots lightning that jumps from enemies to
 * nearby ones"; "the progression stays within the current session over repeated runs"; and, "one more tier after lightning gun: a
 * bazooka that fires missiles which cause similar explosions but in a smaller scale as the explosion transition and have area of
 * effect"): what each is and how it is used (`LADDER`), each made here in code as the tommy gun is (`slopeGun.ts`), laid along +z from
 * where the right fist holds it; and what they throw, which a round's tracer is not: the flamethrower's fire and the lightning
 * gun's bolts (`slopeBlaze.ts`), the bazooka's rockets (`Rockets`; where they strike, the run's end's explosion made small, `slopeBlast.ts`),
 * and the sword's sweep as it cuts (`Sweep`). The page holds them, aims them and fires them (`slope.ts`).
 */
import {
  AdditiveBlending, BoxGeometry, BufferAttribute, BufferGeometry, CanvasTexture, Color, ConeGeometry, CylinderGeometry, DoubleSide, Group,
  InstancedMesh, Matrix4, Mesh, MeshStandardMaterial, PlaneGeometry, Quaternion, type Scene, SphereGeometry,
  Vector3,
} from 'three';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import { attribute, float, sin, texture, time, uniform, uv, vec3 } from 'three/tsl';
import type { Rng } from '../src/core/rng';
import type { Stance } from '../src/figures/alpine';
import { buildWeaponWasm } from '../src/procgen/wasm';
import { FORE_GRIP, MUZZLE, tommyGun } from './slopeGun';

/** How an arm is used: swung; fired a round at a time, a click each; fired while held, round after round; a stream; a bolt. */
export type Firing = 'swing' | 'single' | 'auto' | 'stream' | 'bolt';
export type ArmKind = 'sword' | 'pistol' | 'shotgun' | 'flamer' | 'smg' | 'lightning' | 'bazooka';
export interface Arm {
  kind: ArmKind; name: string;
  /** How many more orcs brought down after the last arm was taken up, before this one is. */
  after: number;
  /** How it is used; seconds between rounds (or swings, or bolts); what is said of it when it is taken up. */
  firing: Firing; every: number; hint: string;
  /** Where its muzzle (or its blade's tip) is, and how far along it the left hand holds it. */
  muzzle: Vector3; fore: number;
  /** How far it kicks up as it fires (the tommy gun's, 1). */
  kick: number;
  /** Held out at arm's length, as a pistol is aimed (`Rider.point`); else held as `stance` says (`Rider.hold`; at the hip, if it says nothing). */
  out?: boolean;
  stance?: Stance;
  make: () => Group;
}

/** The bore's height over the grip, for the guns made here; the bazooka's tube's, which lies on the shoulder. */
const BORE = 0.065, TUBE = 0.12;
export const LADDER: Arm[] = [
  { kind: 'sword', name: 'Sword', after: 0, firing: 'swing', every: 1.5, hint: 'click or tap to cut at either side; hold to raise it and let go to cut harder; or ride them down', muzzle: new Vector3(0, 0, 1.12), fore: -0.13, kick: 0, make: () => sword() },
  { kind: 'pistol', name: 'Pistol', after: 10, firing: 'single', every: 0.16, hint: 'a click a shot', muzzle: new Vector3(0, BORE, 0.19), fore: 0.03, kick: 0.7, out: true, make: () => pistol() },
  { kind: 'shotgun', name: 'Shotgun', after: 15, firing: 'single', every: 0.75, hint: 'a click a blast, a spread of shot', muzzle: new Vector3(0, BORE, 0.78), fore: 0.36, kick: 1.8, stance: 'shoulder', make: () => shotgun() },
  { kind: 'flamer', name: 'Flamethrower', after: 20, firing: 'stream', every: 1 / 30, hint: 'hold to pour fire on them', muzzle: new Vector3(0, BORE, 0.66), fore: 0.32, kick: 0.35, make: () => flamer() },
  { kind: 'smg', name: 'Tommy gun', after: 25, firing: 'auto', every: 60 / 700, hint: 'hold to fire', muzzle: MUZZLE, fore: FORE_GRIP, kick: 1, stance: 'shoulder', make: () => tommyGun() },
  { kind: 'lightning', name: 'Lightning gun', after: 30, firing: 'bolt', every: 0.5, hint: 'hold to throw lightning, which leaps from orc to orc', muzzle: new Vector3(0, BORE + 0.01, 0.6), fore: 0.3, kick: 0.4, stance: 'shoulder', make: () => lightningGun() },
  { kind: 'bazooka', name: 'Bazooka', after: 35, firing: 'single', every: 1.1, hint: 'a click a rocket, which blows up all about where it strikes', muzzle: new Vector3(0, TUBE, 0.66), fore: 0.34, kick: 2.6, stance: 'tube', make: () => bazooka() },
];
/** The arm carried after `slain` orcs brought down; and the next, and how many more it wants. */
export function armAfter(slain: number): { arm: Arm; next: Arm | null; left: number } {
  let at = 0, i = 0;
  for (let k = 1; k < LADDER.length; k++) { if (slain >= at + LADDER[k].after) { at += LADDER[k].after; i = k; } else break; }
  const next = LADDER[i + 1] ?? null;
  return { arm: LADDER[i], next, left: next ? at + next.after - slain : 0 };
}

/** Build one of the 7 held weapons via shared C11 -> WASM `hm_proc_build_weapon` (1:1 parity with Native). */
function sharedWeapon(name: string, kind: number, roughness = 0.42, metalness = 0.55): Group {
  const g = new Group();
  const mesh = new Mesh(
    buildWeaponWasm(kind),
    new MeshStandardMaterial({ vertexColors: true, roughness, metalness }),
  );
  mesh.castShadow = true;
  g.add(mesh);
  g.name = name;
  return g;
}

function sword(): Group { return sharedWeapon('sword', 0, 0.28, 0.85); }
function pistol(): Group { return sharedWeapon('pistol', 1, 0.42, 0.65); }
function shotgun(): Group { return sharedWeapon('shotgun', 2, 0.44, 0.55); }

/** A flamethrower built via shared C11 -> WASM `hm_proc_build_weapon(3)`, with live blooming blue-white pilot flame at its nozzle. */
function flamer(): Group {
  const g = sharedWeapon('flamethrower', 3, 0.42, 0.60);
  const pilot = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: AdditiveBlending });
  pilot.colorNode = vec3(0.55, 0.82, 1.85);
  g.add(new Mesh(new SphereGeometry(0.015, 8, 6).scale(1, 1, 2.0).translate(0, BORE, 0.675), pilot));
  return g;
}

/** A lightning gun built via shared C11 -> WASM `hm_proc_build_weapon(5)`, with live pulsing electric-blue plasma globe & corona. */
function lightningGun(): Group {
  const g = sharedWeapon('lightning gun', 5, 0.34, 0.78);
  const glow = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: AdditiveBlending });
  glow.colorNode = vec3(0.42, 0.78, 2.2).mul(float(0.95).add(sin(time.mul(17)).mul(0.2)).add(sin(time.mul(41)).mul(0.15)));
  g.add(new Mesh(new SphereGeometry(0.042, 14, 10).translate(0, BORE + 0.01, 0.6), glow));
  return g;
}

function bazooka(): Group { return sharedWeapon('bazooka', 6, 0.56, 0.38); }

/** A soft round spot of light, brightest at its middle, painted once: what fire and lightning are drawn with. */
function spot(inner: string, mid: string, outer: string): CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 64;
  const g = c.getContext('2d')!, grad = g.createRadialGradient(32, 32, 0, 32, 32, 32);
  grad.addColorStop(0, inner); grad.addColorStop(0.35, mid); grad.addColorStop(1, outer);
  g.fillStyle = grad; g.fillRect(0, 0, 64, 64);
  return new CanvasTexture(c);
}

/**
 * Sparks thrown from where a blow strikes hard (a critical; asked: "we could have critical hits also"): short streaks of hot light
 * flying out and falling, drawn along the way they go, dimming as they cool.
 */
export class Sparks {
  private readonly at: { p: Vector3; v: Vector3; age: number; life: number }[] = [];
  private readonly mesh: InstancedMesh;
  private readonly m = new Matrix4();
  private readonly q = new Quaternion();
  private readonly s = new Vector3();
  private readonly d = new Vector3();
  constructor(scene: Scene, private readonly rng: Rng, colour: [number, number, number], private readonly most = 240) {
    const paint = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: AdditiveBlending });
    paint.colorNode = vec3(...colour);
    this.mesh = new InstancedMesh(new BoxGeometry(1, 1, 1).translate(0, 0, -0.5), paint, most);
    this.mesh.frustumCulled = false;
    this.mesh.count = 0;
    scene.add(this.mesh);
  }
  /** `n` sparks thrown out from `p` every way, upward more than down, `fast` metres a second at the most. */
  add(p: Vector3, n: number, fast = 9): void {
    for (let i = 0; i < n && this.at.length < this.most; i++) {
      const v = new Vector3(this.rng.range(-1, 1), this.rng.range(-0.3, 1.2), this.rng.range(-1, 1)).normalize().multiplyScalar(this.rng.range(0.3, 1) * fast);
      this.at.push({ p: p.clone(), v, age: 0, life: this.rng.range(0.25, 0.6) });
    }
  }
  step(dt: number): void {
    let n = 0;
    for (let i = 0; i < this.at.length; i++) {
      const s = this.at[i];
      s.age += dt;
      if (s.age >= s.life) { this.at.splice(i--, 1); continue; }
      s.v.y -= 9.8 * dt; s.v.multiplyScalar(Math.exp(-dt * 1.5));
      s.p.addScaledVector(s.v, dt);
      const speed = s.v.length(), k = 1 - s.age / s.life, w = 0.03 * k + 0.006;
      if (speed < 1e-3) continue;
      this.q.setFromUnitVectors(Z, this.d.copy(s.v).divideScalar(speed));
      this.mesh.setMatrixAt(n++, this.m.compose(s.p, this.q, this.s.set(w, w, Math.min(0.6, speed * 0.04) * k + 0.02)));
    }
    if (n || this.mesh.count) this.mesh.instanceMatrix.needsUpdate = true;
    this.mesh.count = n;
  }
  clear(): void { this.at.length = 0; this.mesh.count = 0; }
}
const Z = new Vector3(0, 0, 1);

/**
 * The sword's sweep as it cuts (asked: "the sword animations need to be improved, like proper slashing alternating on right and left
 * side of the horse flanks"): a ribbon through where the blade has been over the last moment, from near its hilt to its point, a
 * smear of the steel's grey, fading behind it and toward the hilt, as the eye keeps a blade swung fast. (Pale, as such sweeps are
 * mostly drawn, it was not to be seen against the snow and the sky.) Drawn stronger for a cut held and let go, and reddened once the
 * blade has drawn blood in the cut (asked: "improve the sword play").
 */
export class Sweep {
  private static readonly N = 24;
  /** (A fifth of a second, which reads as a stroke of the blade: at an eighth it was a flicker, gone before it was seen.) */
  private static readonly LIFE = 0.2;
  private readonly at: { a: Vector3; b: Vector3; age: number; glow: number }[] = [];
  private readonly mesh: Mesh;
  private readonly pos = new Float32Array(Sweep.N * 6);
  private readonly fade = new Float32Array(Sweep.N * 2);
  /** Its colour: steel grey, or, once the blade has drawn blood in this cut, red. */
  private readonly tint = uniform(new Color(0.5, 0.56, 0.66));
  private static readonly STEEL = new Color(0.5, 0.56, 0.66);
  private static readonly BLOOD = new Color(0.62, 0.05, 0.04);
  constructor(scene: Scene) {
    const geo = new BufferGeometry(), index: number[] = [];
    geo.setAttribute('position', new BufferAttribute(this.pos, 3));
    geo.setAttribute('aFade', new BufferAttribute(this.fade, 1));
    for (let i = 0; i < Sweep.N - 1; i++) { const k = 2 * i; index.push(k, k + 1, k + 2, k + 1, k + 3, k + 2); }
    geo.setIndex(index);
    const paint = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, side: DoubleSide });
    paint.colorNode = this.tint;
    paint.opacityNode = attribute('aFade', 'float');
    this.mesh = new Mesh(geo, paint);
    this.mesh.frustumCulled = false;
    this.mesh.renderOrder = 2;
    this.mesh.visible = false;
    scene.add(this.mesh);
  }
  /** The blade where it is now, from `a` (near its hilt) to `b` (its point), while it cuts; `glow`, how strongly it is drawn (a cut held and let go, up to twice). */
  add(a: Vector3, b: Vector3, glow = 1): void {
    this.at.unshift({ a: a.clone(), b: b.clone(), age: 0, glow });
    if (this.at.length > Sweep.N) this.at.pop();
  }
  /** Its colour, red once the blade has drawn blood in this cut, steel before. */
  redden(blood: boolean): void { this.tint.value.copy(blood ? Sweep.BLOOD : Sweep.STEEL); }
  /** A step on by `dt`: each place the blade was, older, and gone once it is old enough. */
  step(dt: number): void {
    for (const p of this.at) p.age += dt;
    while (this.at.length && this.at[this.at.length - 1].age > Sweep.LIFE) this.at.pop();
    const n = this.at.length;
    this.mesh.visible = n > 1;
    if (n < 2) return;
    this.at.forEach((p, i) => {
      const k = 1 - p.age / Sweep.LIFE;
      this.pos.set([p.a.x, p.a.y, p.a.z, p.b.x, p.b.y, p.b.z], i * 6);
      this.fade[i * 2] = Math.min(1, 0.1 * k * p.glow); this.fade[i * 2 + 1] = Math.min(0.95, 0.55 * k * p.glow);
    });
    const geo = this.mesh.geometry;
    geo.getAttribute('position').needsUpdate = true;
    geo.getAttribute('aFade').needsUpdate = true;
    geo.setDrawRange(0, (n - 1) * 6);
  }
  clear(): void { this.at.length = 0; this.mesh.visible = false; }
}

/** A rocket in flight: where it is, its way and speed, how long it has flown, and how long until its next puff of smoke. */
interface Rocket { p: Vector3; v: Vector3; age: number; due: number }

/**
 * The bazooka's rockets: each flown straight on from the mouth at some seventy metres a second, a flame at its tail and a trail of
 * smoke behind; on until it strikes an orc or the snow, or has flown a hundred and sixty metres, where it goes off. The page says
 * what it strikes (`strikes`), lays its smoke (`smoke`), and blows up what is about where it goes off (`boom`).
 */
export class Rockets {
  private readonly flying: Rocket[] = [];
  private readonly body: InstancedMesh;
  private readonly flame: InstancedMesh;
  private readonly m = new Matrix4();
  private readonly q = new Quaternion();
  private readonly s = new Vector3();
  private readonly p = new Vector3();
  constructor(scene: Scene, private readonly rng: Rng, private readonly most = 8) {
    const shape = mergeGeometries([
      new CylinderGeometry(0.04, 0.04, 0.42, 10).rotateX(Math.PI / 2),
      new ConeGeometry(0.04, 0.14, 10).rotateX(Math.PI / 2).translate(0, 0, 0.28),
      ...[0, 1, 2, 3].map((k) => new BoxGeometry(0.004, 0.09, 0.1).translate(0, 0.06, -0.18).rotateZ((k * Math.PI) / 2)),
    ].map((g) => { g.deleteAttribute('uv'); return g.index ? g.toNonIndexed() : g; }));
    this.body = new InstancedMesh(shape, new MeshStandardMaterial({ color: 0x5d6147, roughness: 0.5, metalness: 0.4 }), most);
    const glow = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: AdditiveBlending });
    glow.colorNode = vec3(2.2, 1.3, 0.5).mul(texture(spot('rgba(255,255,255,1)', 'rgba(255,255,255,0.5)', 'rgba(255,255,255,0)'), uv()).a);
    this.flame = new InstancedMesh(new PlaneGeometry(1, 1), glow, most);
    for (const m of [this.body, this.flame]) { m.frustumCulled = false; m.count = 0; scene.add(m); }
  }
  /** A rocket fired from `from` along `dir`. */
  launch(from: Vector3, dir: Vector3, speed = 70): void {
    if (this.flying.length >= this.most) return;
    this.flying.push({ p: from.clone(), v: dir.clone().normalize().multiplyScalar(speed), age: 0, due: 0 });
  }
  /**
   * A step on by `dt`: each rocket on (falling a little as it goes), its smoke laid behind it every hundredth of a second or so
   * (`smoke`, from its tail, going back); where it strikes something between where it was and where it is (`strikes`, giving back
   * where), or has flown far enough, gone off there (`boom`). Drawn, its flame turned to the eye (`eye`).
   */
  step(dt: number, eye: Quaternion, strikes: (from: Vector3, to: Vector3) => Vector3 | null, boom: (at: Vector3) => void, smoke: (at: Vector3, v: Vector3) => void): void {
    let n = 0;
    for (let i = 0; i < this.flying.length; i++) {
      const r = this.flying[i];
      if (dt > 0) {
        r.age += dt;
        r.v.y -= 1.5 * dt;
        const to = r.p.clone().addScaledVector(r.v, dt), hit = strikes(r.p, to);
        if (hit || r.age > 2.3) { boom(hit ?? to); this.flying.splice(i--, 1); continue; }
        for (r.due -= dt; r.due <= 0; r.due += 0.012) {
          const back = r.v.clone().normalize();
          smoke(r.p.clone().addScaledVector(back, -0.3 + this.rng.range(-1, 0) * r.v.length() * dt), back.multiplyScalar(-this.rng.range(1, 3)).add(new Vector3(this.rng.range(-0.6, 0.6), this.rng.range(-0.3, 0.8), this.rng.range(-0.6, 0.6))));
        }
        r.p.copy(to);
      }
      this.q.setFromUnitVectors(Z, this.p.copy(r.v).normalize());
      this.body.setMatrixAt(n, this.m.compose(r.p, this.q, this.s.set(1, 1, 1)));
      const flicker = this.rng.range(0.45, 0.65);
      this.flame.setMatrixAt(n++, this.m.compose(this.p.copy(r.p).addScaledVector(r.v, -0.26 / r.v.length()), eye, this.s.set(flicker, flicker, flicker)));
    }
    if (n || this.body.count) { this.body.instanceMatrix.needsUpdate = true; this.flame.instanceMatrix.needsUpdate = true; }
    this.body.count = this.flame.count = n;
  }
  clear(): void { this.flying.length = 0; this.body.count = this.flame.count = 0; }
}
