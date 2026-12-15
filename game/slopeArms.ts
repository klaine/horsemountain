/**
 * The arms a rider takes up against the orcs, one after another as it brings them down (asked: "can we make a weapon progression
 * here: starting with the sword (currently on back) you can swing and slay or ride over enemies: 10 more killed, you get a pistol;
 * pistol doesnt have automatic fire, you click per shot; 15 more killed you get a shotgun; 20 more killed you get a flamethrower; 25
 * more killed you get the submachinegun; 30 more killed you get a lightning gun that shoots lightning that jumps from enemies to
 * nearby ones"; "the progression stays within the current session over repeated runs"; and, "one more tier after lightning gun: a
 * bazooka that fires missiles which cause similar explosions but in a smaller scale as the explosion transition and have area of
 * effect"): what each is and how it is used (`LADDER`), each made here in code as the tommy gun is (`slopeGun.ts`), laid along +z from
 * where the right fist holds it; and what they throw, which a round's tracer is not: the flamethrower's fire (`Flames`), the lightning
 * gun's bolts (`Bolts`), the bazooka's rockets (`Rockets`; where they strike, the run's end's explosion made small, `slopeBlast.ts`),
 * and the sword's sweep as it cuts (`Sweep`). The page holds them, aims them and fires them (`slope.ts`).
 */
import {
  AdditiveBlending, BoxGeometry, BufferAttribute, BufferGeometry, CanvasTexture, Color, ConeGeometry, CylinderGeometry, DoubleSide, Group,
  InstancedBufferAttribute, InstancedMesh, Matrix4, Mesh, MeshStandardMaterial, PlaneGeometry, Quaternion, type Scene, SphereGeometry,
  Vector3,
} from 'three';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import { attribute, abs, clamp as clampNode, float, mix, mx_noise_float, sin, smoothstep, texture, time, uniform, uv, vec2, vec3 } from 'three/tsl';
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

const smooth01 = (t: number) => { const u = Math.min(1, Math.max(0, t)); return u * u * (3 - 2 * u); };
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
  glow.colorNode = vec3(0.42, 0.78, 2.2);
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

/** Fire as it burns: white-hot as it leaves the nozzle, orange, a dull red as it burns out; the smoke it leaves, black, greying as it rises. */
const WHITE_HOT = new Color(5, 3.6, 1.6), ORANGE = new Color(3, 1, 0.18), DULL = new Color(0.8, 0.16, 0.03);
const SOOTY = new Color(0.08, 0.07, 0.065), GREY = new Color(0.36, 0.35, 0.34);
/** A rocket's smoke, pale grey, and paler as it spreads. */
const PALE = new Color(0.55, 0.55, 0.57), PALER = new Color(0.74, 0.74, 0.76);

/** A soft blot of white, faintly lumpy, painted once: a puff of fire or of smoke seen anywhere. */
function lump(rng: Rng): CanvasTexture {
  const c = document.createElement('canvas');
  c.width = c.height = 64;
  const g = c.getContext('2d')!;
  const blot = (x: number, y: number, r: number, a: number) => {
    const grad = g.createRadialGradient(x, y, 0, x, y, r);
    grad.addColorStop(0, `rgba(255,255,255,${a})`); grad.addColorStop(1, 'rgba(255,255,255,0)');
    g.fillStyle = grad; g.fillRect(0, 0, 64, 64);
  };
  blot(32, 32, 31, 0.6);
  for (let i = 0; i < 7; i++) blot(32 + rng.range(-11, 11), 32 + rng.range(-11, 11), rng.range(7, 15), rng.range(0.15, 0.3));
  return new CanvasTexture(c);
}

/**
 * A tongue of fire, or a puff of smoke: where it is, which way and how fast it goes, how old it is and how long it lasts, how large it
 * is as it begins and how much it swells, how it is turned; whether it was thrown from the nozzle, and whether it has come down on
 * the snow; and, of smoke, whether it is a rocket's, pale.
 */
interface Lick { p: Vector3; v: Vector3; age: number; life: number; size: number; grow: number; roll: number; jet: boolean; down: boolean; pale?: boolean }
/** Fire left burning on the snow: where, how long it has burnt and will, how far across, and how far to its next tongue. */
interface Pool { p: Vector3; age: number; life: number; r: number; due: number }

interface Ember { p: Vector3; v: Vector3; age: number; life: number }

/**
 * The flamethrower's roaring pressurized inferno, and fire where an orc burns:
 * - Animated procedural TSL black-body turbulent fire tongues (blinding white-hot nozzle core -> solar yellow -> molten orange -> deep crimson licks)
 * - Swirling incandescent ember streaks flung from the high-pressure stream & burning snow pools
 * - Dense billowing oily charcoal-black smoke plumes rising out of the inferno
 */
export class Flames {
  private readonly licks: Lick[] = [];
  private readonly soot: Lick[] = [];
  private readonly embers: Ember[] = [];
  /** Fire burning on the snow, for the page to burn what walks into it. */
  readonly pools: Pool[] = [];
  private readonly fire: InstancedMesh;
  private readonly fireLook: InstancedBufferAttribute;
  private readonly firePhase: InstancedBufferAttribute;
  private readonly smoke: InstancedMesh;
  private readonly smokeLook: InstancedBufferAttribute;
  private readonly emberMesh: InstancedMesh;
  private readonly m = new Matrix4();
  private readonly q = new Quaternion();
  private readonly turn = new Quaternion();
  private readonly s = new Vector3();
  private readonly c = new Color();
  private readonly d = new Vector3();
  private static readonly POOLS = 36;
  private static readonly MOST_EMBERS = 520;
  constructor(scene: Scene, private readonly rng: Rng, private readonly ground: (x: number, z: number) => number = () => -Infinity, private readonly most = 1800, private readonly mostSoot = 720) {
    const tex = lump(rng.fork('lump'));
    // 1. Oily turbulent soot & rocket smoke layer
    {
      const shape = new PlaneGeometry(1, 1);
      const look = new InstancedBufferAttribute(new Float32Array(mostSoot * 4), 4);
      shape.setAttribute('aLook', look);
      const paint = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
      const l = attribute('aLook', 'vec4');
      const pUv = uv().sub(0.5).mul(2);
      const swirl = mx_noise_float(vec3(pUv.x.mul(2.4), pUv.y.mul(2.4).sub(time.mul(1.8)), time.mul(0.5)));
      const rad = pUv.length().add(swirl.mul(0.24));
      const mask = smoothstep(float(1.0), float(0.18), rad).mul(texture(tex, uv()).a.mul(0.65).add(0.45));
      paint.colorNode = l.xyz;
      paint.opacityNode = mask.mul(l.w);
      this.smoke = new InstancedMesh(shape, paint, mostSoot);
      this.smoke.frustumCulled = false; this.smoke.renderOrder = 3; this.smoke.count = 0;
      this.smokeLook = look;
      scene.add(this.smoke);
    }
    // 2. Turbulent black-body inferno flames (ragged animated flame licks + incandescent core!)
    {
      const shape = new PlaneGeometry(1, 1);
      const look = new InstancedBufferAttribute(new Float32Array(most * 4), 4);
      const phase = new InstancedBufferAttribute(new Float32Array(most * 2), 2); // x = random phase, y = heat [0..1]
      shape.setAttribute('aLook', look);
      shape.setAttribute('aPhase', phase);
      const paint = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
      const l = attribute('aLook', 'vec4');
      const ph = attribute('aPhase', 'vec2');
      const pUv = uv().sub(0.5).mul(2);
      const n1 = mx_noise_float(vec3(pUv.x.mul(2.6).add(ph.x), pUv.y.mul(2.6).sub(time.mul(6.8)), ph.x.mul(0.37)));
      const n2 = mx_noise_float(vec3(pUv.x.mul(5.8).sub(ph.x), pUv.y.mul(5.8).sub(time.mul(11.5)), ph.x.mul(0.71)));
      const turb = n1.mul(0.34).add(n2.mul(0.18));
      const warpedR = pUv.length().add(turb);
      const body = clampNode(float(1.0).sub(warpedR), 0, 1);
      const heat = clampNode(body.mul(1.08).mul(ph.y.mul(0.68).add(0.32)), 0, 1);
      const crimson = vec3(0.46, 0.02, 0.004);
      const molten = vec3(0.98, 0.22, 0.01);
      const solar = vec3(1.32, 0.72, 0.08);
      const whiteHot = vec3(2.25, 1.92, 1.12);
      const c1 = mix(crimson, molten, smoothstep(float(0.10), float(0.46), heat));
      const c2 = mix(c1, solar, smoothstep(float(0.46), float(0.78), heat));
      const finalCol = mix(c2, whiteHot, smoothstep(float(0.78), float(0.96), heat));
      paint.colorNode = mix(l.xyz, finalCol, float(0.92));
      paint.opacityNode = smoothstep(float(0.02), float(0.28), body).mul(l.w);
      this.fire = new InstancedMesh(shape, paint, most);
      this.fire.frustumCulled = false; this.fire.renderOrder = 4; this.fire.count = 0;
      this.fireLook = look;
      this.firePhase = phase;
      scene.add(this.fire);
    }
    // 3. Streaking glowing incandescent ember sparks flung from the inferno
    {
      const emberMat = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: AdditiveBlending });
      emberMat.colorNode = vec3(2.8, 1.15, 0.22);
      this.emberMesh = new InstancedMesh(new BoxGeometry(1, 1, 1).translate(0, 0, -0.5), emberMat, Flames.MOST_EMBERS);
      this.emberMesh.frustumCulled = false; this.emberMesh.renderOrder = 5; this.emberMesh.count = 0;
      scene.add(this.emberMesh);
    }
  }
  private spark(p: Vector3, v: Vector3, life = this.rng.range(0.35, 0.85)): void {
    if (this.embers.length >= Flames.MOST_EMBERS) return;
    this.embers.push({ p: p.clone(), v: v.clone(), age: 0, life });
  }
  /** `n` high-pressure tongues thrown from `from` along `dir` at `speed` (metres a second): roaring napalm jet + incandescent embers. */
  pour(from: Vector3, dir: Vector3, n: number, speed = 44, spread = 0.042): void {
    const count = Math.ceil(n * 1.45);
    for (let i = 0; i < count; i++) {
      if (this.licks.length >= this.most) return;
      const v = dir.clone().add(new Vector3(this.rng.range(-spread, spread), this.rng.range(-spread, spread), this.rng.range(-spread, spread))).normalize().multiplyScalar(speed * this.rng.range(0.88, 1.08));
      // Stagger along the stream step so the high-pressure fuel jet reads as a continuous solid inferno, never discrete beads.
      this.licks.push({ p: from.clone().addScaledVector(v, this.rng.range(0, 1 / 95)), v, age: 0, life: this.rng.range(0.62, 0.92), size: this.rng.range(0.20, 0.34), grow: this.rng.range(6.2, 9.2), roll: this.rng.range(0, 6.3), jet: true, down: false });
      if (this.rng.chance(0.28)) {
        const ev = v.clone().multiplyScalar(this.rng.range(0.45, 0.85)).add(new Vector3(this.rng.range(-5, 5), this.rng.range(0.5, 4.5), this.rng.range(-5, 5)));
        this.spark(from.clone().addScaledVector(v, this.rng.range(0.01, 0.06)), ev, this.rng.range(0.32, 0.78));
      }
    }
  }
  /** Fire about a point, as on an orc that burns: `n` tongues rising out of it, embers, and fire left burning on the snow under it. */
  burn(at: Vector3, n: number, r = 0.45): void {
    for (let i = 0; i < n; i++) this.lick(at.clone().add(new Vector3(this.rng.range(-r, r), this.rng.range(-r, r) * 0.6, this.rng.range(-r, r))), this.rng.range(0.36, 0.72));
    for (let i = 0; i < Math.min(10, n); i++) this.spark(at, new Vector3(this.rng.range(-4, 4), this.rng.range(2.5, 7.5), this.rng.range(-4, 4)), this.rng.range(0.35, 0.85));
    const p = at.clone();
    p.y = this.ground(p.x, p.z);
    if (Number.isFinite(p.y)) this.ignite(p, this.rng.range(4.5, 6.8), 1.0);
  }
  /** Fire left burning on the snow at `at`, for `life` seconds, `r` metres across; or the fire burning there already, kept burning. */
  ignite(at: Vector3, life = this.rng.range(3.0, 5.2), r = this.rng.range(0.55, 0.95)): void {
    const near = this.pools.find((q) => q.p.distanceToSquared(at) < 1.2);
    if (near) { near.life = Math.max(near.life, near.age + life * 0.65); return; }
    if (this.pools.length >= Flames.POOLS) this.pools.shift();
    this.pools.push({ p: at.clone(), age: 0, life, r, due: 0 });
  }
  /** A rocket's exhaust at `p`, going back from it at `v`: a short tongue of fire, and a puff of pale smoke left hanging in the air. */
  trail(p: Vector3, v: Vector3): void {
    if (this.licks.length < this.most) this.licks.push({ p: p.clone(), v: v.clone(), age: 0, life: this.rng.range(0.06, 0.12), size: this.rng.range(0.25, 0.4), grow: 1, roll: this.rng.range(0, 6.3), jet: false, down: true });
    if (this.soot.length < this.mostSoot) this.soot.push({ p: p.clone(), v: v.clone().multiplyScalar(0.3), age: 0, life: this.rng.range(1.2, 2), size: this.rng.range(0.3, 0.45), grow: 3, roll: this.rng.range(0, 6.3), jet: false, down: false, pale: true });
  }
  /** A tongue of fire rising from `p`, `size` across as it begins. */
  private lick(p: Vector3, size: number): void {
    if (this.licks.length >= this.most) return;
    this.licks.push({ p, v: new Vector3(this.rng.range(-0.6, 0.6), this.rng.range(1.8, 4.2), this.rng.range(-0.6, 0.6)), age: 0, life: this.rng.range(0.38, 0.82), size, grow: 2.4, roll: this.rng.range(0, 6.3), jet: false, down: true });
  }
  /** A puff of dense oily black smoke rising from `p`, `size` across as it begins. */
  private puff(p: Vector3, size: number): void {
    if (this.soot.length >= this.mostSoot) return;
    this.soot.push({ p: p.clone(), v: new Vector3(this.rng.range(-0.7, 0.7), this.rng.range(1.6, 3.4), this.rng.range(-0.7, 0.7)), age: 0, life: this.rng.range(1.6, 3.0), size, grow: 3.0, roll: this.rng.range(0, 6.3), jet: false, down: false });
  }
  step(dt: number, eye: Quaternion): void {
    if (dt > 0) {
      for (let i = 0; i < this.pools.length; i++) {
        const f = this.pools[i];
        f.age += dt;
        if (f.age >= f.life) { this.pools.splice(i--, 1); continue; }
        const strength = Math.min(1, f.age / 0.18) * (1 - (f.age / f.life) ** 2);
        for (f.due += dt * 38 * strength; f.due >= 1; f.due--) {
          const a = this.rng.range(0, 6.3), r = Math.sqrt(this.rng.next()) * f.r;
          const lp = f.p.clone().add(new Vector3(Math.cos(a) * r, 0.1, Math.sin(a) * r));
          this.lick(lp, this.rng.range(0.38, 0.68) * (0.55 + 0.45 * strength));
          if (this.rng.chance(0.16)) this.puff(f.p.clone().setY(f.p.y + 1.3), 0.85);
          if (this.rng.chance(0.14)) this.spark(lp, new Vector3(this.rng.range(-1.6, 1.6), this.rng.range(3.2, 6.8), this.rng.range(-1.6, 1.6)), this.rng.range(0.35, 0.85));
        }
      }
    }
    let n = 0;
    for (let i = 0; i < this.licks.length; i++) {
      const l = this.licks[i];
      if (dt > 0) {
        l.age += dt;
        if (l.age >= l.life) {
          if (this.rng.chance(l.jet ? 0.34 : 0.10)) this.puff(l.p, l.size * (1 + l.grow) * 0.78);
          this.licks.splice(i--, 1);
          continue;
        }
        const k = l.age / l.life, toss = 11 * k * dt;
        l.v.x += this.rng.range(-toss, toss); l.v.y += this.rng.range(-toss, toss); l.v.z += this.rng.range(-toss, toss);
        l.v.multiplyScalar(Math.exp(-(l.jet ? 1.45 : 2.3) * dt));
        l.v.y += (l.jet && !l.down ? -5.5 * (1 - k) ** 2 + 6.4 * k : 4.2) * dt;
        l.p.addScaledVector(l.v, dt);
        const g = this.ground(l.p.x, l.p.z) + 0.08;
        if (l.p.y < g) {
          l.p.y = g;
          if (!l.down) {
            l.down = true;
            const a = this.rng.range(-0.75, 0.75), cs = Math.cos(a), sn = Math.sin(a), x = l.v.x, z = l.v.z;
            l.v.set((x * cs - z * sn) * 0.72, Math.abs(l.v.y) * 0.18 + 0.85, (x * sn + z * cs) * 0.72);
            if (this.rng.chance(0.14)) this.ignite(l.p);
          } else l.v.y = Math.max(l.v.y, 0);
        }
      }
      const k = l.age / l.life, size = l.size * (1 + l.grow * Math.sqrt(k));
      this.c.copy(WHITE_HOT).lerp(ORANGE, smooth01(k / 0.28));
      if (k > 0.28) this.c.lerp(DULL, smooth01((k - 0.28) / 0.72));
      this.fire.setMatrixAt(n, this.facing(l, eye, size));
      const alpha = Math.min(1, 1.75 * (1 - k) ** 1.15) * smooth01(l.age / 0.025);
      this.fireLook.setXYZW(n, this.c.r, this.c.g, this.c.b, alpha);
      this.firePhase.setXY(n++, l.roll * 13.7, Math.max(0.08, (1 - k) * (l.jet ? 1.15 : 0.9)));
    }
    if (n || this.fire.count) { this.fire.instanceMatrix.needsUpdate = true; this.fireLook.needsUpdate = true; this.firePhase.needsUpdate = true; }
    this.fire.count = n;
    n = 0;
    for (let i = 0; i < this.soot.length; i++) {
      const s = this.soot[i];
      if (dt > 0) {
        s.age += dt;
        if (s.age >= s.life) { this.soot.splice(i--, 1); continue; }
        s.v.x *= Math.exp(-1.2 * dt); s.v.z *= Math.exp(-1.2 * dt); s.v.y = Math.min(s.v.y + (s.pale ? 0.3 : 1.8) * dt, 4.8);
        s.p.addScaledVector(s.v, dt);
      }
      const k = s.age / s.life;
      if (s.pale) this.c.copy(PALE).lerp(PALER, smooth01(k));
      else this.c.copy(SOOTY).lerp(GREY, smooth01(k));
      this.smoke.setMatrixAt(n, this.facing(s, eye, s.size * (1 + s.grow * Math.sqrt(k))));
      this.smokeLook.setXYZW(n++, this.c.r, this.c.g, this.c.b, 0.78 * smooth01(s.age / 0.16) * (1 - k) ** 1.2);
    }
    if (n || this.smoke.count) { this.smoke.instanceMatrix.needsUpdate = true; this.smokeLook.needsUpdate = true; }
    this.smoke.count = n;
    let en = 0;
    for (let i = 0; i < this.embers.length; i++) {
      const e = this.embers[i];
      if (dt > 0) {
        e.age += dt;
        if (e.age >= e.life) { this.embers.splice(i--, 1); continue; }
        e.v.y += (2.5 - 8.0 * (e.age / e.life)) * dt;
        e.v.multiplyScalar(Math.exp(-1.1 * dt));
        e.p.addScaledVector(e.v, dt);
      }
      const k = 1 - e.age / e.life, sp = e.v.length();
      if (sp < 0.05) continue;
      this.d.copy(e.v).divideScalar(sp);
      this.q.setFromUnitVectors(Z, this.d);
      const thick = 0.016 * k + 0.004;
      this.emberMesh.setMatrixAt(en++, this.m.compose(e.p, this.q, this.s.set(thick, thick, Math.min(0.65, sp * 0.045 * k + 0.06))));
    }
    if (en || this.emberMesh.count) this.emberMesh.instanceMatrix.needsUpdate = true;
    this.emberMesh.count = en;
  }
  /** A puff turned to the eye, and about its own middle as it goes, `size` across. */
  private facing(l: Lick, eye: Quaternion, size: number): Matrix4 {
    this.q.copy(eye).multiply(this.turn.setFromAxisAngle(Z, l.roll + l.age * 1.4));
    return this.m.compose(l.p, this.q, this.s.set(size, size, size));
  }
  clear(): void { this.licks.length = 0; this.soot.length = 0; this.embers.length = 0; this.pools.length = 0; this.fire.count = 0; this.smoke.count = 0; this.emberMesh.count = 0; }
}

/**
 * A bolt of lightning: primary high-voltage channel, secondary intertwined plasma arc, 2-level forked branches, and rapid restrike strobe.
 */
interface Bolt { through: Vector3[]; age: number; life: number; thick: number; path: Vector3[]; twin: Vector3[]; forks: Vector3[][]; redrawn: number }
interface Crackle { at: Vector3; r: number; age: number; life: number; arcs: Vector3[][]; redrawn: number }
interface Glow { at: Vector3; age: number; life: number; size: number }

/** High-voltage triple-restrike strobe: strikes blindingly, dips, restrikes twice, then crackles out. */
const restrike = (k: number) => (k < 0.16 ? 1.15 : k < 0.24 ? 0.22 : k < 0.38 ? 1.05 : k < 0.46 ? 0.18 : k < 0.60 ? 0.92 : 0.85 * (1 - (k - 0.6) / 0.4));

/**
 * High-voltage Tesla Lightning Gun bolts:
 * - 3-layer contrast stack (deep electric violet-indigo aura -> electric cyan-blue sheath -> blinding white-hot jagged core) so bolts pop violently even on sunlit snow
 * - Twin intertwined plasma channels + dense 2-level forked branches + spiky animated starburst electric coronas + body-crawling crackle tendrils
 */
export class Bolts {
  private readonly bolts: Bolt[] = [];
  private readonly crackles: Crackle[] = [];
  private readonly glows: Glow[] = [];
  private readonly core: InstancedMesh;
  private readonly sheath: InstancedMesh;
  private readonly aura: InstancedMesh;
  private readonly halo: InstancedMesh;
  private readonly m = new Matrix4();
  private readonly q = new Quaternion();
  private readonly s = new Vector3();
  private readonly p = new Vector3();
  private readonly mostHalo: number;
  constructor(scene: Scene, private readonly rng: Rng, private readonly most = 2200) {
    const box = new BoxGeometry(1, 1, 1).translate(0, 0, 0.5);
    // 1. Blinding white-hot jagged plasma core
    const paint = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
    paint.colorNode = vec3(1.5, 1.85, 2.4).mul(3.2);
    this.core = new InstancedMesh(box, paint, most);
    // 2. Electric cyan-blue corona sheath
    const blue = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
    blue.colorNode = vec3(0.18, 0.64, 2.1);
    blue.opacityNode = float(0.84);
    this.sheath = new InstancedMesh(box, blue, most);
    // 3. Deep electric violet-indigo outer contrast aura (carves razor contrast against bright alpine snow!)
    const indigo = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
    indigo.colorNode = vec3(0.12, 0.14, 0.95);
    indigo.opacityNode = float(0.46);
    this.aura = new InstancedMesh(box, indigo, most);
    // 4. Spiky animated electric starburst corona halo at muzzle, joints, and strike points
    const soft = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
    const cUv = uv().sub(0.5).mul(2);
    const rad = cUv.length();
    const fall = clampNode(float(1).sub(rad), 0, 1);
    const rays = abs(sin(cUv.x.mul(7.0).add(cUv.y.mul(5.0)).add(time.mul(22.0)))).mul(abs(sin(cUv.y.mul(9.0).sub(cUv.x.mul(6.0)).sub(time.mul(18.0)))));
    const corona = fall.pow(1.6).add(fall.pow(2.8).mul(rays).mul(1.2));
    soft.colorNode = mix(vec3(0.22, 0.45, 1.65), vec3(1.6, 1.95, 2.6), fall.pow(2.2));
    soft.opacityNode = clampNode(corona.mul(0.82), 0, 1);
    this.mostHalo = Math.round(most * 0.5);
    this.halo = new InstancedMesh(new PlaneGeometry(1, 1), soft, this.mostHalo);
    this.halo.renderOrder = 1; this.aura.renderOrder = 2; this.sheath.renderOrder = 3; this.core.renderOrder = 4;
    for (const mesh of [this.core, this.sheath, this.aura, this.halo]) { mesh.frustumCulled = false; mesh.count = 0; scene.add(mesh); }
  }
  /** A bolt through `through` (its mouth first), lasting `life` seconds, `thick` times as thick as the gun's; starburst coronas at every hop. */
  strike(through: Vector3[], life = 0.42, thick = 1.25): void {
    if (through.length < 2) return;
    this.bolts.push({ through: through.map((p) => p.clone()), age: 0, life, thick, path: [], twin: [], forks: [], redrawn: -1 });
    for (let i = 1; i < through.length; i++) this.flash(through[i], 4.8 * Math.sqrt(thick), life * 1.25);
    this.flash(through[0], 2.1, life * 0.9);
  }
  /** Arcs crackling violently over a body `r` metres about `at`, for `life` seconds. */
  crackle(at: Vector3, r: number, life = 0.85): void {
    this.crackles.push({ at: at.clone(), r, age: 0, life, arcs: [], redrawn: -1 });
  }
  /** A starburst corona flash at `at`, `size` metres across, gone in `life` seconds. */
  flash(at: Vector3, size: number, life = 0.28): void { this.glows.push({ at: at.clone(), age: 0, life, size }); }
  /** The crooked high-voltage course from point to point: jagged steps every ~0.75 m. */
  private crook(through: Vector3[], wild = 0.085, most = 1.15): Vector3[] {
    const out: Vector3[] = [through[0].clone()];
    for (let i = 1; i < through.length; i++) {
      const a = through[i - 1], b = through[i], len = a.distanceTo(b), steps = Math.max(3, Math.min(28, Math.round(len / 0.72)));
      for (let k = 1; k <= steps; k++) {
        const p = a.clone().lerp(b, k / steps);
        if (k < steps) { const w = Math.min(most, len * wild); p.add(new Vector3(this.rng.range(-w, w), this.rng.range(-w, w), this.rng.range(-w, w))); }
        out.push(p);
      }
    }
    return out;
  }
  /** Aggressive 2-level forked lightning branches shooting off into the air & snow. */
  private branch(path: Vector3[], into: Vector3[][], depth = 0): void {
    for (let k = 1; k < path.length - 1; k++) {
      if (!this.rng.chance(depth ? 0.22 : 0.44)) continue;
      const along = path[k + 1].clone().sub(path[k - 1]).normalize(), len = this.rng.range(1.6, 5.2) / (depth + 1);
      const off = new Vector3(this.rng.range(-1, 1), this.rng.range(-0.85, 0.6), this.rng.range(-1, 1)).normalize().add(along.multiplyScalar(0.55)).normalize();
      const fork = this.crook([path[k], path[k].clone().addScaledVector(off, len)], 0.18, 0.65);
      into.push(fork);
      if (depth < 1) this.branch(fork, into, depth + 1);
    }
  }
  step(dt: number, eye?: Quaternion): void {
    let n = 0, h = 0;
    const segment = (a: Vector3, c: Vector3, w: number) => {
      if (n >= this.most || w < 0.002) return;
      this.p.subVectors(c, a);
      const len = this.p.length();
      if (len < 1e-4) return;
      this.q.setFromUnitVectors(Z, this.p.divideScalar(len));
      this.core.setMatrixAt(n, this.m.compose(a, this.q, this.s.set(w, w, len)));
      this.sheath.setMatrixAt(n, this.m.compose(a, this.q, this.s.set(w * 3.4 + 0.028, w * 3.4 + 0.028, len)));
      this.aura.setMatrixAt(n++, this.m.compose(a, this.q, this.s.set(w * 6.8 + 0.055, w * 6.8 + 0.055, len)));
    };
    const bloom = (at: Vector3, size: number) => {
      if (h >= this.mostHalo || size < 0.02 || !eye) return;
      this.halo.setMatrixAt(h++, this.m.compose(at, eye, this.s.set(size, size, size)));
    };
    for (let i = 0; i < this.bolts.length; i++) {
      const b = this.bolts[i];
      b.age += dt;
      if (b.age >= b.life) { this.bolts.splice(i--, 1); continue; }
      // Re-jagged at 42 Hz for fierce high-voltage Tesla flicker!
      if (Math.floor(b.age / 0.024) !== b.redrawn) {
        b.redrawn = Math.floor(b.age / 0.024);
        b.path = this.crook(b.through, 0.085, 1.15);
        b.twin = this.crook(b.through, 0.145, 1.55);
        b.forks = [];
        this.branch(b.path, b.forks);
      }
      const bright = restrike(b.age / b.life), thick = (0.075 * bright + 0.014) * b.thick;
      for (let k = 1; k < b.path.length; k++) segment(b.path[k - 1], b.path[k], thick);
      for (let k = 1; k < b.twin.length; k++) segment(b.twin[k - 1], b.twin[k], thick * 0.56);
      for (const f of b.forks) for (let k = 1; k < f.length; k++) segment(f[k - 1], f[k], thick * 0.42);
      for (let k = 0; k < b.path.length; k += 2) bloom(b.path[k], 2.5 * bright * b.thick);
    }
    for (let i = 0; i < this.crackles.length; i++) {
      const c = this.crackles[i];
      c.age += dt;
      if (c.age >= c.life) { this.crackles.splice(i--, 1); continue; }
      const k = 1 - c.age / c.life;
      if (Math.floor(c.age / 0.036) !== c.redrawn) {
        c.redrawn = Math.floor(c.age / 0.036);
        c.arcs = [];
        const on = () => c.at.clone().add(new Vector3(this.rng.range(-1, 1), this.rng.range(-1.2, 1.1), this.rng.range(-1, 1)).normalize().multiplyScalar(c.r * this.rng.range(0.65, 1.25)));
        for (let a = 0, m = 2 + Math.round(5 * k); a < m; a++) c.arcs.push(this.crook([on(), on()], 0.30, 0.42));
      }
      for (const arc of c.arcs) for (let j = 1; j < arc.length; j++) segment(arc[j - 1], arc[j], 0.016 + 0.018 * k);
      bloom(c.at, c.r * 2.8 * k * (0.7 + 0.35 * this.rng.next()));
    }
    for (let i = 0; i < this.glows.length; i++) {
      const g = this.glows[i];
      g.age += dt;
      if (g.age >= g.life) { this.glows.splice(i--, 1); continue; }
      const k = g.age / g.life;
      bloom(g.at, g.size * (1 + 0.55 * k) * (1 - k) ** 1.4);
    }
    if (n || this.core.count) { this.core.instanceMatrix.needsUpdate = true; this.sheath.instanceMatrix.needsUpdate = true; this.aura.instanceMatrix.needsUpdate = true; }
    if (h || this.halo.count) this.halo.instanceMatrix.needsUpdate = true;
    this.core.count = n; this.sheath.count = n; this.aura.count = n;
    this.halo.count = h;
  }
  clear(): void { this.bolts.length = 0; this.crackles.length = 0; this.glows.length = 0; this.core.count = 0; this.sheath.count = 0; this.aura.count = 0; this.halo.count = 0; }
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
