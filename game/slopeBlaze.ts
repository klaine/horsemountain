/**
 * What the flamethrower and the lightning gun throw (asked: "improve the flamethrower and lightning gun visual effects, they are quite
 * bad now, especially the lightning gun"): fire (`Flames`, a rocket's exhaust and smoke too) and lightning (`Bolts`). `slopeArms.ts`
 * has the arms themselves, `slope.ts` says what they strike. The native game draws both by the same rules (`native/src/hm_blaze.c`,
 * and `orb_vertex` and `blazeColour` in its shaders): change both together.
 *
 * Both are seen against snow in the sun, near white already, where light laid on light is not to be seen at all. So neither is only
 * added to the picture: each gives off its light and hides some of what is behind it (`burning`), a bolt's glow standing blue on the
 * snow, a flame's edge red. And both light the snow under them (`Shine`), which is what sets them in the place.
 */
import {
  AddEquation, CustomBlending, DataTexture, InstancedBufferAttribute, InstancedMesh, LinearFilter, LinearMipmapLinearFilter, Matrix4, OneFactor, OneMinusSrcAlphaFactor,
  PlaneGeometry, Quaternion, RepeatWrapping, RGBAFormat, type Scene, UnsignedByteType, Vector3,
} from 'three';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import { abs, attribute, cameraPosition, clamp, cross, dot, exp, float, Fn, length, max, mix, normalize, positionGeometry, positionLocal, positionPrevious, positionWorld, select, smoothstep, texture, uv, varying, vec2, vec3 } from 'three/tsl';
import type { Rng } from '../src/core/rng';

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;
type Ground = (x: number, z: number) => number;
const smooth01 = (t: number) => { const u = Math.min(1, Math.max(0, t)); return u * u * (3 - 2 * u); };
const Z = new Vector3(0, 0, 1), Y = new Vector3(0, 1, 0);

/** Light given off (`colorNode`, as bright as it is) over what is behind it, hidden by as much as `opacityNode` says. */
function burning(): MeshBasicNodeMaterial {
  const m = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
  m.blending = CustomBlending; m.blendEquation = AddEquation; m.blendSrc = OneFactor; m.blendDst = OneMinusSrcAlphaFactor;
  // (The haze would be laid over the whole sheet, its empty corners too, there being no telling them apart where light is only added.)
  m.fog = false;
  return m;
}
/** How much of a sheet is left by how near the eye it is: a foe burning beside the eye, ridden past, had filled the whole picture with fire. */
const offTheEye = (): N => smoothstep(1.5, 5, length((positionWorld as N).sub(cameraPosition)));

/** Where a thing is drawn, said to have stood still: places in these sheets go from one flame to another, and the blur had smeared them across the picture. */
const still = (p: N): N => (Fn as N)(() => { const q = p.toVar(); (positionPrevious as N).assign(q); return q; })();

/** Three noises that repeat, painted once and read many times (worked out in the shader for each point of each flame, they were most of its cost): billows, others, and creases. */
function noises(rng: Rng): DataTexture {
  const SIZE = 128, data = new Uint8Array(SIZE * SIZE * 4);
  const field = (cells: number, r: Rng) => {
    const v = Float32Array.from({ length: cells * cells }, () => r.next());
    return (x: number, y: number) => {
      const fx = x * cells, fy = y * cells, i = Math.floor(fx), j = Math.floor(fy), u = smooth01(fx - i), w = smooth01(fy - j);
      const at = (a: number, b: number) => v[(b % cells) * cells + (a % cells)];
      return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - w) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * w;
    };
  };
  const sets = ['billows', 'others', 'creases'].map((name) => [4, 8, 16, 32].map((c) => field(c, rng.fork(`${name} ${c}`))));
  for (let y = 0; y < SIZE; y++) for (let x = 0; x < SIZE; x++) for (let k = 0; k < 4; k++) {
    let sum = 0, a = 0.5;
    if (k < 3) for (const f of sets[k]) { const n = f(x / SIZE, y / SIZE); sum += a * (k === 2 ? 1 - Math.abs(2 * n - 1) : n); a *= 0.55; }
    // (Drawn apart about its middle, so that it has blacks and whites, not greys alone.)
    data[(y * SIZE + x) * 4 + k] = k === 3 ? 255 : Math.round(255 * Math.min(1, Math.max(0, (sum / 1.02 - (k === 2 ? 0.62 : 0.5)) * 1.9 + 0.5)));
  }
  const t = new DataTexture(data, SIZE, SIZE, RGBAFormat, UnsignedByteType);
  t.wrapS = t.wrapT = RepeatWrapping; t.magFilter = LinearFilter; t.minFilter = LinearMipmapLinearFilter; t.generateMipmaps = true; t.needsUpdate = true;
  return t;
}

/** An instanced sheet with four numbers of its own to each: laid by `put`, and shown as many as were put. */
class Sheets {
  readonly mesh: InstancedMesh;
  private readonly look: InstancedBufferAttribute;
  n = 0;
  constructor(scene: Scene, paint: MeshBasicNodeMaterial, readonly most: number, order: number) {
    const shape = new PlaneGeometry(1, 1);
    shape.deleteAttribute('normal');
    this.look = new InstancedBufferAttribute(new Float32Array(most * 4), 4);
    shape.setAttribute('aLook', this.look);
    this.mesh = new InstancedMesh(shape, paint, most);
    this.mesh.frustumCulled = false; this.mesh.renderOrder = order; this.mesh.count = 0;
    scene.add(this.mesh);
  }
  put(m: Matrix4, a: number, b: number, c: number, d: number): void {
    if (this.n >= this.most) return;
    this.mesh.setMatrixAt(this.n, m); this.look.setXYZW(this.n++, a, b, c, d);
  }
  done(): void {
    if (this.n || this.mesh.count) { this.mesh.instanceMatrix.needsUpdate = true; this.look.needsUpdate = true; }
    this.mesh.count = this.n; this.n = 0;
  }
  clear(): void { this.n = 0; this.mesh.count = 0; }
}

/**
 * Light on the snow under a flame or a bolt, and the dark a fire leaves there: round patches laid along the ground's slope, ragged a
 * little. Each is drawn some hundredths nearer the eye than it is, along the line it is seen on, which moves nothing in the picture and
 * keeps the snow's own swells from cutting through it. (`aLook`: its colour, as light; how much of the snow it hides.)
 */
class Shine {
  private readonly sheets: Sheets;
  private readonly m = new Matrix4();
  private readonly q = new Quaternion();
  private readonly s = new Vector3();
  private readonly p = new Vector3();
  private readonly up = new Vector3();
  constructor(scene: Scene, noise: DataTexture, private readonly ground: Ground, most: number) {
    const paint = burning(), l: N = varying(attribute('aLook', 'vec4') as N), p: N = uv().sub(0.5).mul(2);
    const n: N = texture(noise, (positionWorld as N).xz.mul(0.21)).r.sub(0.5).mul(0.16);
    const f: N = clamp(float(1).sub(length(p).add(n.mul(length(p)))), 0, 1).toVar(), soft: N = f.mul(f).mul(float(3).sub(f.mul(2)));
    paint.positionNode = still((cameraPosition as N).add((positionLocal as N).sub(cameraPosition).mul(0.965)));
    paint.colorNode = l.xyz.mul(soft); paint.opacityNode = l.w.mul(soft);
    this.sheets = new Sheets(scene, paint, most, 1);
  }
  /** One at `x`, `z`, `size` across. */
  add(x: number, z: number, size: number, r: number, g: number, b: number, hides: number): void {
    const h = this.ground(x, z), e = Math.max(0.5, size * 0.25);
    if (!Number.isFinite(h)) return;
    this.up.set(this.ground(x - e, z) - this.ground(x + e, z), 2 * e, this.ground(x, z - e) - this.ground(x, z + e)).normalize();
    if (!Number.isFinite(this.up.x)) return;
    this.q.setFromUnitVectors(Z, this.up);
    this.sheets.put(this.m.compose(this.p.set(x, h + 0.06, z), this.q, this.s.set(size, size, size)), r, g, b, hides);
  }
  done(): void { this.sheets.done(); }
  clear(): void { this.sheets.clear(); }
}

/**
 * A tongue of fire, or a puff of smoke: where it is, which way and how fast it goes, how old it is and how long it lasts, how large it
 * is as it begins and how much it swells, how it is turned; how hot it burns; whether it was thrown from the nozzle, and whether it has
 * come down on the snow; and, of smoke, whether it is a rocket's, pale.
 */
interface Lick { p: Vector3; v: Vector3; age: number; life: number; size: number; grow: number; roll: number; hot: number; jet: boolean; down: boolean; pale?: boolean }
/** Fire left burning on the snow: where, how long it has burnt and will, how far across, and how far to its next tongue. */
interface Pool { p: Vector3; age: number; life: number; r: number; due: number }
interface Ember { p: Vector3; v: Vector3; age: number; life: number }

/**
 * The flamethrower's fire, and fire where an orc burns. A thin white-hot jet as it leaves the nozzle, thrown on with the skier's own way,
 * that swells and rolls over into torn tongues, yellow within and red at their edges, eaten away from the edge as they burn out; what is
 * left of them goes up as black smoke, lit from under while it is young. Where it comes down, it burns on the snow a while, and leaves
 * it scorched.
 */
export class Flames {
  private readonly licks: Lick[] = [];
  private readonly soot: Lick[] = [];
  private readonly embers: Ember[] = [];
  private readonly burnt: { p: Vector3; r: number; age: number; life: number }[] = [];
  /** Fire burning on the snow, for the page to burn what walks into it. */
  readonly pools: Pool[] = [];
  private readonly flames: Sheets;
  private readonly smokes: Sheets;
  private readonly sparks: Sheets;
  private readonly shine: Shine;
  private readonly m = new Matrix4();
  private readonly q = new Quaternion();
  private readonly turn = new Quaternion();
  private readonly s = new Vector3();
  private readonly d = new Vector3();
  private readonly right = new Vector3();
  private readonly up = new Vector3();
  private readonly bins = Array.from({ length: 7 }, () => ({ x: 0, z: 0, high: 0, n: 0 }));
  private clock = 0;
  private static readonly POOLS = 36;
  constructor(scene: Scene, private readonly rng: Rng, private readonly ground: Ground = () => -Infinity, private readonly most = 760, private readonly mostSoot = 300, private readonly mostEmbers = 260) {
    const noise = noises(rng.fork('noise')), p: N = uv().sub(0.5).mul(2);
    this.shine = new Shine(scene, noise, ground, 100);
    // Smoke. (`aLook`: how much of its life is gone; how thick; its own turn of the noise; pale, a rocket's.)
    {
      const paint = burning(), l: N = varying(attribute('aLook', 'vec4') as N), own: N = vec2(l.z, l.z.mul(1.7));
      const bend: N = texture(noise, p.mul(0.16).add(own).sub(vec2(0, l.x.mul(0.22)))).rg.sub(0.5);
      const n: N = texture(noise, p.mul(0.24).add(own.mul(2.3)).add(bend.mul(0.22))).r;
      const body: N = float(1).sub(length(p)).mul(1.5).add(n.sub(0.5).mul(1.15)).sub(l.x.mul(0.35)).toVar();
      const thick: N = smoothstep(0.05, 0.75, body).mul(smoothstep(1, 0.8, length(p))).mul(l.w.mul(0.1).add(1)).mul(l.y).mul(offTheEye()).toVar();
      // (Lighter above, where the sky is on it, and in its folds darker; while it is young, the fire's glow on its underside.)
      const lit: N = p.y.mul(0.25).add(0.75).mul(n.mul(0.7).add(0.5));
      const black: N = mix(vec3(0.035, 0.03, 0.028), vec3(0.2, 0.19, 0.185), l.x), pale: N = mix(vec3(0.55, 0.55, 0.57), vec3(0.76, 0.76, 0.78), l.x);
      const under: N = smoothstep(0.45, 0, l.x).mul(smoothstep(0.5, -0.8, p.y)).mul(float(1).sub(l.w));
      paint.positionNode = still(positionLocal);
      paint.colorNode = mix(black, pale, l.w).mul(lit).add(vec3(0.9, 0.2, 0.025).mul(under)).mul(thick);
      paint.opacityNode = thick;
      this.smokes = new Sheets(scene, paint, mostSoot, 3);
    }
    // Fire. (`aLook`: how much of its life is gone; how hot; its own turn of the noise; the snow's height under it.)
    {
      const paint = burning(), l: N = varying(attribute('aLook', 'vec4') as N), own: N = vec2(l.z, l.z.mul(1.7));
      // The noise runs down the tongue as it burns, so that it licks upward, or on along the jet, and is itself bent by a slower one.
      const bend: N = texture(noise, p.mul(vec2(0.2, 0.14)).add(own).sub(vec2(0, l.x.mul(0.5)))).rg.sub(0.5).toVar();
      const fine: N = texture(noise, p.mul(vec2(0.36, 0.22)).add(own.mul(2.3)).add(bend.mul(0.3)).sub(vec2(0, l.x.mul(1.1)))).rb.toVar();
      // Narrower toward its tip; and what is left of it eaten away by the noise from the edge in, the more the older.
      const r: N = length(vec2(p.x.add(bend.x.mul(0.5)).mul(p.y.mul(0.4).add(1.2)), p.y.add(bend.y.mul(0.3))));
      const body: N = float(1).sub(r).mul(1.35).add(fine.x.sub(0.5).mul(1.25)).sub(l.x.mul(l.x).mul(1.05)).toVar();
      const edge: N = smoothstep(1, 0.75, max(abs(p.x), abs(p.y)));
      // (Let fade into the snow it lies on, not cut off by it along a line.)
      const clear: N = smoothstep(-0.05, 0.45, (positionWorld as N).y.sub(l.w));
      const thick: N = smoothstep(0.02, 0.42, body).mul(edge).mul(clear).mul(smoothstep(1, 0.9, l.x)).mul(offTheEye()).toVar();
      const heat: N = clamp(body.mul(0.62).add(fine.y.mul(0.6)).sub(0.14).mul(l.y), 0, 1).toVar();
      const red: N = vec3(0.5, 0.045, 0.002), orange: N = vec3(1.7, 0.33, 0.02), yellow: N = vec3(2.9, 1.35, 0.17), white: N = vec3(4.4, 3.3, 1.7);
      const glow: N = mix(mix(mix(red, orange, smoothstep(0.1, 0.42, heat)), yellow, smoothstep(0.4, 0.74, heat)), white, smoothstep(0.78, 1, heat));
      paint.positionNode = still(positionLocal);
      paint.colorNode = glow.mul(thick).mul(0.5); paint.opacityNode = thick.mul(0.84);
      this.flames = new Sheets(scene, paint, most, 4);
    }
    // Embers, streaks along their way, cooling. (`aLook.x`: how hot still.)
    {
      const paint = burning(), l: N = varying(attribute('aLook', 'vec4') as N), across: N = float(1).sub(abs(p.x)), along: N = float(1).sub(abs(p.y));
      const f: N = across.mul(smoothstep(0, 0.5, along));
      paint.positionNode = still(positionLocal);
      paint.colorNode = mix(vec3(1.6, 0.18, 0.01), vec3(5, 2.6, 0.7), l.x).mul(f); paint.opacityNode = f;
      this.sparks = new Sheets(scene, paint, mostEmbers, 5);
    }
  }
  /** Those turned to the eye (the replay turns them to its own). */
  get facing(): InstancedMesh[] { return [this.flames.mesh, this.smokes.mesh, this.sparks.mesh]; }
  private spark(p: Vector3, v: Vector3, life = this.rng.range(0.35, 0.9)): void {
    if (this.embers.length < this.mostEmbers) this.embers.push({ p: p.clone(), v: v.clone(), age: 0, life });
  }
  /**
   * `n` tongues thrown from `from` along `dir` at `speed` (metres a second) over `carry`, the way the one who holds it goes: without it,
   * going fast, a skier rode into the fire he threw.
   */
  pour(from: Vector3, dir: Vector3, n: number, carry?: Vector3, speed = 40, spread = 0.03): void {
    const count = Math.ceil(n * 1.1), dt = n / 340;
    for (let i = 0; i < count && this.licks.length < this.most; i++) {
      const v = dir.clone().add(new Vector3(this.rng.range(-spread, spread), this.rng.range(-spread, spread), this.rng.range(-spread, spread))).normalize().multiplyScalar(speed * this.rng.range(0.86, 1.08));
      if (carry) v.addScaledVector(carry, 0.9);
      // (Each begun a part of a step further on, so that the jet is one stream and not beads.)
      const ago = this.rng.range(0, dt);
      this.licks.push({ p: from.clone().addScaledVector(v, ago), v, age: ago, life: this.rng.range(0.6, 0.98), size: this.rng.range(0.14, 0.22), grow: this.rng.range(14, 24), roll: this.rng.range(-0.4, 0.4), hot: this.rng.range(0.85, 1.2), jet: true, down: false });
      if (this.rng.chance(0.12)) this.spark(from, v.clone().multiplyScalar(this.rng.range(0.5, 0.9)).add(new Vector3(this.rng.range(-4, 4), this.rng.range(0, 4.5), this.rng.range(-4, 4))));
    }
  }
  /** Fire about a point, as on an orc that burns: `n` tongues rising out of it, embers, and fire left burning on the snow under it. */
  burn(at: Vector3, n: number, r = 0.45): void {
    for (let i = 0; i < n; i++) this.lick(at.clone().add(new Vector3(this.rng.range(-r, r), this.rng.range(-r, r) * 1.2, this.rng.range(-r, r))), this.rng.range(0.5, 1), 1.15);
    for (let i = 0; i < Math.min(12, n); i++) this.spark(at, new Vector3(this.rng.range(-4, 4), this.rng.range(2.5, 7.5), this.rng.range(-4, 4)));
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
    if (this.burnt.length >= Flames.POOLS) this.burnt.shift();
    this.burnt.push({ p: at.clone(), r: r * this.rng.range(2.6, 3.4), age: 0, life: life + 9 });
  }
  /** A rocket's exhaust at `p`, going back from it at `v`: a short tongue of fire, and a puff of pale smoke left hanging in the air. */
  trail(p: Vector3, v: Vector3): void {
    if (this.licks.length < this.most) this.licks.push({ p: p.clone(), v: v.clone(), age: 0, life: this.rng.range(0.06, 0.12), size: this.rng.range(0.35, 0.55), grow: 1, roll: 0, hot: 1.3, jet: false, down: true });
    if (this.soot.length < this.mostSoot) this.soot.push({ p: p.clone(), v: v.clone().multiplyScalar(0.3), age: 0, life: this.rng.range(1.2, 2), size: this.rng.range(0.4, 0.6), grow: 3, roll: this.rng.range(0, 6.3), hot: 0, jet: false, down: false, pale: true });
  }
  /** A tongue of fire rising from `p`, `size` across as it begins. */
  private lick(p: Vector3, size: number, hot = 1): void {
    if (this.licks.length >= this.most) return;
    this.licks.push({ p, v: new Vector3(this.rng.range(-0.5, 0.5), this.rng.range(1.4, 3.4), this.rng.range(-0.5, 0.5)), age: 0, life: this.rng.range(0.42, 0.9), size, grow: 0.9, roll: this.rng.range(-0.3, 0.3), hot: hot * this.rng.range(0.85, 1.1), jet: false, down: true });
  }
  /** A puff of black smoke rising from `p`, `size` across as it begins. */
  private puff(p: Vector3, size: number): void {
    if (this.soot.length >= this.mostSoot) return;
    this.soot.push({ p: p.clone(), v: new Vector3(this.rng.range(-0.7, 0.7), this.rng.range(1.6, 3.4), this.rng.range(-0.7, 0.7)), age: 0, life: this.rng.range(1.4, 2.8), size, grow: 1.5, roll: this.rng.range(-0.5, 0.5), hot: 0, jet: false, down: false });
  }
  step(dt: number, eye: Quaternion): void {
    this.clock += dt;
    this.right.set(1, 0, 0).applyQuaternion(eye); this.up.set(0, 1, 0).applyQuaternion(eye);
    const flicker = 0.86 + 0.09 * Math.sin(this.clock * 31) + 0.05 * Math.sin(this.clock * 53 + 1);
    for (let i = 0; i < this.burnt.length; i++) {
      const b = this.burnt[i];
      b.age += dt;
      if (b.age >= b.life) { this.burnt.splice(i--, 1); continue; }
      const a = 0.5 * smooth01(b.age / 0.8) * smooth01((b.life - b.age) / 6);
      this.shine.add(b.p.x, b.p.z, b.r, 0.075 * a, 0.07 * a, 0.075 * a, a);
    }
    for (let i = 0; i < this.pools.length; i++) {
      const f = this.pools[i];
      if (dt > 0) f.age += dt;
      if (f.age >= f.life) { this.pools.splice(i--, 1); continue; }
      const strength = Math.min(1, f.age / 0.18) * (1 - (f.age / f.life) ** 2);
      this.glow(f.p.x, f.p.z, 3.2 + f.r * 2.5, 0.5 * strength * flicker);
      if (dt > 0) for (f.due += dt * 15 * strength; f.due >= 1; f.due--) {
        const a = this.rng.range(0, 6.3), r = Math.sqrt(this.rng.next()) * f.r, lp = f.p.clone().add(new Vector3(Math.cos(a) * r, 0.22, Math.sin(a) * r));
        this.lick(lp, this.rng.range(0.6, 1.05) * (0.45 + 0.55 * strength), 0.95);
        if (this.rng.chance(0.13)) this.puff(f.p.clone().setY(f.p.y + 1.5), 0.8);
        if (this.rng.chance(0.2)) this.spark(lp, new Vector3(this.rng.range(-1.6, 1.6), this.rng.range(3.2, 6.8), this.rng.range(-1.6, 1.6)));
      }
    }
    for (const b of this.bins) b.x = b.z = b.high = b.n = 0;
    for (let i = 0; i < this.licks.length; i++) {
      const l = this.licks[i];
      let snow = this.ground(l.p.x, l.p.z);
      if (dt > 0) {
        l.age += dt;
        if (l.age >= l.life) {
          if (this.rng.chance(l.jet ? 0.16 : 0.07)) this.puff(l.p, 1.1);
          this.licks.splice(i--, 1);
          continue;
        }
        const k = l.age / l.life, toss = 13 * k * dt;
        l.v.x += this.rng.range(-toss, toss); l.v.y += this.rng.range(-toss, toss); l.v.z += this.rng.range(-toss, toss);
        l.v.multiplyScalar(Math.exp(-(l.jet ? 0.7 + 2.6 * k : 1.8) * dt));
        l.v.y += (l.jet && !l.down ? -5.5 * (1 - k) ** 2 + 9 * k : 4.2) * dt;
        l.p.addScaledVector(l.v, dt);
        snow = this.ground(l.p.x, l.p.z);
        if (l.p.y < snow + 0.15) {
          l.p.y = snow + 0.15;
          if (!l.down) {
            // (Come down on the snow, it splashes on along it, to either side, and may leave it burning.)
            l.down = true;
            const a = this.rng.range(-0.8, 0.8), cs = Math.cos(a), sn = Math.sin(a), x = l.v.x, z = l.v.z;
            l.v.set((x * cs - z * sn) * 0.6, Math.abs(l.v.y) * 0.2 + 1.2, (x * sn + z * cs) * 0.6);
            if (this.rng.chance(0.14)) this.ignite(l.p.clone().setY(snow));
          } else l.v.y = Math.max(l.v.y, 0);
        }
      }
      const k = l.age / l.life;
      if (l.jet) { const b = this.bins[Math.min(this.bins.length - 1, Math.floor(k * this.bins.length))]; b.x += l.p.x; b.z += l.p.z; b.high += l.p.y - snow; b.n++; }
      // (Thin for as long as it is a jet, and swelling as it slows; drawn out along its way, the more the younger and the more it is seen from the side.)
      const size = l.size * (1 + l.grow * (l.jet ? k ** 1.25 : Math.sqrt(k)));
      const x = l.v.dot(this.right), y = l.v.dot(this.up), fast = l.v.length() || 1, side = Math.hypot(x, y) / fast;
      const long = 1 + (l.jet ? 3.4 * (1 - k) ** 2 : 0.45) * side;
      this.q.copy(eye).multiply(this.turn.setFromAxisAngle(Z, (side > 0.05 ? -Math.atan2(x, y) : 0) + l.roll));
      const cool = l.hot * (l.jet ? 1.3 - 0.75 * k : 1.12 - 0.5 * k);
      this.flames.put(this.m.compose(l.p, this.q, this.s.set(size, size * long, size)), k, cool, l.roll * 7.3 + l.hot * 5.1, Number.isFinite(snow) ? snow : -1e4);
    }
    // (The jet's light on the snow under it, from the middle of each part of it, the higher it is the wider and the fainter.)
    for (const b of this.bins) if (b.n) { const high = Math.max(0, b.high / b.n); this.glow(b.x / b.n, b.z / b.n, 4.5 + high * 1.6, Math.min(0.5, b.n * 0.012) * flicker / (1 + high * 0.35)); }
    this.flames.done();
    for (let i = 0; i < this.soot.length; i++) {
      const s = this.soot[i];
      if (dt > 0) {
        s.age += dt;
        if (s.age >= s.life) { this.soot.splice(i--, 1); continue; }
        s.v.x *= Math.exp(-1.2 * dt); s.v.z *= Math.exp(-1.2 * dt); s.v.y = Math.min(s.v.y + (s.pale ? 0.3 : 1.8) * dt, 4.8);
        s.p.addScaledVector(s.v, dt);
      }
      const k = s.age / s.life, size = s.size * (1 + s.grow * Math.sqrt(k));
      this.q.copy(eye).multiply(this.turn.setFromAxisAngle(Z, s.roll + s.age * 0.4 * Math.sign(s.roll || 1)));
      this.smokes.put(this.m.compose(s.p, this.q, this.s.set(size, size, size)), k, (s.pale ? 0.8 : 0.62) * smooth01(s.age / (s.pale ? 0.1 : 0.25)) * (1 - k) ** 1.1, s.roll * 7.3 + s.life * 3.1, s.pale ? 1 : 0);
    }
    this.smokes.done();
    for (let i = 0; i < this.embers.length; i++) {
      const e = this.embers[i];
      if (dt > 0) {
        e.age += dt;
        if (e.age >= e.life) { this.embers.splice(i--, 1); continue; }
        e.v.y += (2.5 - 8.0 * (e.age / e.life)) * dt;
        e.v.x += this.rng.range(-18, 18) * dt; e.v.z += this.rng.range(-18, 18) * dt;
        e.v.multiplyScalar(Math.exp(-1.6 * dt));
        e.p.addScaledVector(e.v, dt);
      }
      const k = 1 - e.age / e.life, x = e.v.dot(this.right), y = e.v.dot(this.up), w = 0.022 + 0.022 * k;
      this.q.copy(eye).multiply(this.turn.setFromAxisAngle(Z, -Math.atan2(x, y)));
      this.sparks.put(this.m.compose(e.p, this.q, this.s.set(w, w + Math.min(0.5, Math.hypot(x, y) * 0.028), 1)), k, 0, 0, 0);
    }
    this.sparks.done();
    this.shine.done();
  }
  /** Firelight on the snow. */
  private glow(x: number, z: number, size: number, strong: number): void { this.shine.add(x, z, size, 1.25 * strong, 0.42 * strong, 0.07 * strong, 0.45 * strong); }
  clear(): void {
    this.licks.length = this.soot.length = this.embers.length = this.pools.length = this.burnt.length = 0;
    for (const s of [this.flames, this.smokes, this.sparks, this.shine]) s.clear();
  }
}

/** A place a bolt goes through: one that stays, or one asked for each moment (the gun's mouth, a foe), so that the bolt goes with it. */
export type Through = Vector3 | (() => Vector3);
/** A crooked line: along from one of the bolt's places to the next (`hop`, and `t` of the way), and how far off the straight way there. */
interface Bend { hop: number; t: number; off: Vector3 }
/** A fork off a line: from which of its points, its own points from there, how thick beside the line. */
interface Fork { from: number; points: Vector3[]; thick: number }
interface Bolt { through: Through[]; at: Vector3[]; age: number; life: number; thick: number; line: Bend[]; forks: Fork[]; strokes: number }
interface Arc { points: Vector3[]; age: number; life: number; thick: number }
interface Crackle { at: Through; r: number; age: number; life: number; due: number; arcs: Arc[] }
interface Flare { at: Through; age: number; life: number; size: number; snow: boolean }

/** When a bolt strikes, in seconds: its leader feeling its way out, faint; then the stroke, down the way it found; and that struck again, twice, each dimmer. */
const STROKES = [0.05, 0.135, 0.215], LEADER = STROKES[0];
/** How bright a bolt is so long after it is thrown, of its whole `life`: each stroke at once at its brightest, and dying away till the next. */
const bright = (age: number, life: number): number => {
  if (age < LEADER) return 0.45;
  let b = 0;
  STROKES.forEach((s, i) => { if (age >= s) b = [1.25, 0.95, 0.75][i] * Math.exp(-(age - s) * 13) + 0.12; });
  return b * smooth01((life - age) / 0.1);
};

/**
 * The lightning gun's bolts, and any other's. One crooked channel from place to place, bent as lightning is: a large bend, bent again by
 * half, and again, never doubling back on itself; forks off it onward, thinner and thinner to nothing. (It had been drawn as square
 * rods between points thrown at random about its way, all of it thrown anew forty times a second: a white scribble, in which nothing
 * could be made out, what it struck least of all.) It is the same channel from its leader to its last stroke, shaken a little at each,
 * and goes with the gun and with those it strikes. A white-hot core no thicker than a finger, a close blue sheath, a wide faint glow.
 * Over what it strikes, small arcs run, and out along the snow about its foot, which it lights.
 */
export class Bolts {
  private readonly bolts: Bolt[] = [];
  private readonly crackles: Crackle[] = [];
  private readonly flares: Flare[] = [];
  private readonly creeping: Arc[] = [];
  private readonly mesh: InstancedMesh;
  private readonly ends: InstancedBufferAttribute[];
  private readonly halo: Sheets;
  private readonly shine: Shine;
  private readonly m = new Matrix4();
  private readonly s = new Vector3();
  private readonly first = new Vector3();
  private readonly last = new Vector3();
  private n = 0;
  /** (No more than a thousand: past that three.js holds an instanced mesh's places in buffers of their own, of which a shader may have eight in all.) */
  constructor(scene: Scene, private readonly rng: Rng, private readonly ground: Ground = () => -Infinity, private readonly most = 1000) {
    const noise = noises(rng.fork('noise'));
    this.shine = new Shine(scene, noise, ground, 40);
    // A line's piece, between two of its points, with the one before and the one after, so that each meets the next edge to edge; turned
    // to the eye by its shader. (`w` of the two between: how thick there; of the two without: how bright at either end, less than nothing
    // for the wide glow, which has no core.)
    {
      const shape = new PlaneGeometry(2, 1).translate(0, 0.5, 0);
      shape.deleteAttribute('normal'); shape.deleteAttribute('uv');
      this.ends = ['aBefore', 'aFrom', 'aTo', 'aAfter'].map((name) => { const a = new InstancedBufferAttribute(new Float32Array(most * 4), 4); shape.setAttribute(name, a); return a; });
      const [before, from, to, after] = ['aBefore', 'aFrom', 'aTo', 'aAfter'].map((name) => attribute(name, 'vec4') as N), end: N = positionGeometry.y, side: N = positionGeometry.x;
      const paint = burning();
      paint.positionNode = still((Fn as N)(() => {
        const p: N = mix(from.xyz, to.xyz, end).toVar(), on: N = normalize(to.xyz.sub(from.xyz)).toVar();
        const other: N = select(end.lessThan(0.5), from.xyz.sub(before.xyz), after.xyz.sub(to.xyz)), way: N = normalize(on.add(normalize(other)).add(on.mul(0.01)));
        const seen: N = (cameraPosition as N).sub(p).toVar(), far: N = length(seen);
        const out: N = normalize(cross(way, seen).add(vec3(1e-5, 0, 0))).toVar(), flat: N = normalize(cross(on, seen).add(vec3(1e-5, 0, 0)));
        // (Never thinner than about a point of the picture, however far off, or it would be drawn in dots.)
        const w: N = max(mix(from.w, to.w, end), far.mul(0.0009)).mul(6).div(max(dot(out, flat), 0.55));
        return p.add(out.mul(w).mul(side));
      })());
      const a: N = abs(varying(side)), h: N = varying(mix(before.w, after.w, end) as N), strong: N = abs(h), d: N = a.mul(6);
      const core: N = exp(d.mul(d).mul(-0.9)), sheath: N = exp(d.mul(-0.75)).mul(float(1).sub(a)), wide: N = float(1).sub(a).pow(2.2), line: N = smoothstep(-0.001, 0.001, h);
      paint.colorNode = mix(vec3(0.1, 0.2, 1.1).mul(wide), vec3(5.5, 7, 9.5).mul(core).add(vec3(0.3, 0.62, 3.4).mul(sheath)), line).mul(strong);
      paint.opacityNode = clamp(mix(wide.mul(0.42), core.add(sheath.mul(0.95)), line).mul(strong), 0, 1);
      this.mesh = new InstancedMesh(shape, paint, most);
      this.mesh.frustumCulled = false; this.mesh.renderOrder = 6; this.mesh.count = 0;
      for (let i = 0; i < most; i++) this.mesh.setMatrixAt(i, this.m);
      scene.add(this.mesh);
    }
    // The flare where it leaves the gun and where it strikes: a white middle, a soft blue glow, a few uneven rays. (`aLook`: how bright, its own turn.)
    {
      const paint = burning(), l: N = varying(attribute('aLook', 'vec4') as N), p: N = uv().sub(0.5).mul(2), r: N = length(p).toVar(), way: N = p.div(max(r, 0.001));
      const rays: N = smoothstep(0.55, 0.95, texture(noise, way.mul(0.19).add(vec2(l.y, l.y.mul(1.7)))).r), f: N = clamp(float(1).sub(r), 0, 1).toVar();
      const middle: N = exp(r.mul(r).mul(-170)), glow: N = f.pow(3).mul(0.5).add(f.pow(2.2).mul(rays).mul(0.6));
      paint.positionNode = still(positionLocal);
      paint.colorNode = vec3(5, 6.5, 9).mul(middle).add(vec3(0.3, 0.6, 2.9).mul(glow)).mul(l.x);
      paint.opacityNode = clamp(middle.add(glow.mul(0.8)).mul(l.x), 0, 1);
      this.halo = new Sheets(scene, paint, 90, 5);
    }
  }
  /** Those turned to the eye (the replay turns them to its own; the bolts themselves are turned as they are drawn). */
  get facing(): InstancedMesh[] { return [this.halo.mesh]; }
  /** A bolt through `through` (its mouth first), lasting `life` seconds, `thick` times as thick as the gun's; flares, and the snow lit, at each place it strikes. */
  strike(through: Through[], life = 0.42, thick = 1): void {
    // (Bent less for the first few metres: seen along its length from behind the gun, a bend by the eye was a knot across half the picture.)
    if (through.length < 2) return;
    const at = through.map((p) => this.place(p).clone()), line: Bend[] = [{ hop: 0, t: 0, off: new Vector3() }];
    for (let i = 1; i < at.length; i++) {
      const a = at[i - 1], b = at[i], len = a.distanceTo(b), points = this.crook(a, b, Math.min(1.9, len * 0.085), 0.42);
      for (let k = 1; k < points.length; k++) { const t = k / (points.length - 1); line.push({ hop: i - 1, t, off: points[k].sub(new Vector3().lerpVectors(a, b, t)).multiplyScalar(i === 1 ? smooth01(0.15 + (t * len) / 7) : 1) }); }
    }
    const bolt: Bolt = { through, at, age: 0, life, thick, line, forks: [], strokes: 0 };
    const points = line.map((b) => this.on(bolt, b, new Vector3()));
    // Forks, off the outside of its bends, onward and out: some one to each three metres and a half of it, never by the gun itself.
    let long = 0;
    for (let i = 1; i < at.length; i++) long += at[i].distanceTo(at[i - 1]);
    for (let left = Math.min(9, Math.round(long / 3.5)); left > 0; left--) {
      const from = this.rng.int(Math.max(2, Math.floor(points.length * 0.12)), points.length - 2);
      if (from < 1 || from >= points.length - 1) continue;
      const on = points[from + 1].clone().sub(points[from - 1]).normalize(), len = Math.min(5.5, long * 0.3) * this.rng.range(0.35, 1);
      this.fork(points[from], on, len, bolt.forks, from, 0.5);
    }
    this.bolts.push(bolt);
    for (let i = 1; i < through.length; i++) this.flares.push({ at: through[i], age: -LEADER, life: life * 0.9, size: 2.6 * Math.sqrt(thick), snow: true });
    this.flares.push({ at: through[0], age: 0, life: life * 0.7, size: 1.1 * Math.sqrt(thick), snow: false });
    for (let i = 1; i < at.length; i++) this.creep(at[i]);
  }
  /** Arcs running over a body `r` metres about `at`, for `life` seconds, fewer and fewer. */
  crackle(at: Through, r: number, life = 0.85): void { this.crackles.push({ at, r, age: 0, life, due: 0, arcs: [] }); }
  private place(p: Through): Vector3 { return typeof p === 'function' ? p() : p; }
  private on(b: Bolt, k: Bend, into: Vector3): Vector3 { return into.lerpVectors(b.at[k.hop], b.at[k.hop + 1], k.t).add(k.off); }
  /** Kept over the snow, which a bend low down would otherwise go under. */
  private over(p: Vector3): Vector3 { const h = this.ground(p.x, p.z) + 0.1; if (p.y < h) p.y = h; return p; }
  /** Out from `on`, square to it, `by` metres, whichever way. */
  private aside(on: Vector3, by: number): Vector3 {
    const a = new Vector3().crossVectors(on, Math.abs(on.y) > 0.9 ? new Vector3(1, 0, 0) : Y).normalize(), turn = this.rng.range(0, Math.PI * 2);
    return a.multiplyScalar(Math.cos(turn)).add(new Vector3().crossVectors(on, a).normalize().multiplyScalar(Math.sin(turn))).multiplyScalar(by);
  }
  /** A crooked line from `a` to `b`: its middle put aside, by up to `wild` metres, then each half's by a little over half as much, until its pieces are about `fine` metres long. */
  private crook(a: Vector3, b: Vector3, wild: number, fine: number): Vector3[] {
    let line = [a.clone(), b.clone()];
    const on = b.clone().sub(a), times = Math.max(2, Math.min(5, Math.round(Math.log2(Math.max(on.length(), 0.01) / fine))));
    if (on.lengthSq() < 1e-8) return line;
    on.normalize();
    for (let i = 0; i < times; i++, wild *= 0.6) {
      const next = [line[0]];
      for (let k = 1; k < line.length; k++) next.push(line[k - 1].clone().lerp(line[k], 0.5).add(this.aside(on, wild * this.rng.range(0.45, 1))), line[k]);
      line = next;
    }
    return line;
  }
  /** A fork from `p`, onward (`on`) and out, `len` metres; and off it, one or two of its own. */
  private fork(p: Vector3, on: Vector3, len: number, into: Fork[], from: number, thick: number): void {
    const way = on.clone().multiplyScalar(0.85).add(this.aside(on, this.rng.range(0.45, 0.9))).normalize(), points = this.crook(p, p.clone().addScaledVector(way, len), len * 0.1, 0.45);
    into.push({ from, points: points.map((q) => q.clone().sub(p)), thick });
    if (thick < 0.4 || len < 1.6) return;
    for (let k = this.rng.int(1, 2); k > 0; k--) {
      const i = this.rng.int(1, points.length - 2), q = points[i], own = this.crook(q, q.clone().addScaledVector(way, len * 0.4).add(this.aside(way, len * 0.22)), len * 0.05, 0.4);
      into.push({ from, points: own.map((o) => o.sub(p)), thick: thick * 0.55 });
    }
  }
  /** Arcs out along the snow from under `at`, if the snow is near below it. */
  private creep(at: Vector3): void {
    const h = this.ground(at.x, at.z);
    if (!(at.y - h < 3.2)) return;
    for (let i = this.rng.int(4, 6), a = this.rng.range(0, 6.3); i > 0; i--) {
      a += this.rng.range(0.8, 1.6);
      const len = this.rng.range(1.1, 2.8), foot = new Vector3(at.x, h, at.z), points = this.crook(foot, foot.clone().add(new Vector3(Math.cos(a) * len, 0, Math.sin(a) * len)), len * 0.16, 0.3);
      for (const p of points) p.y = this.ground(p.x, p.z) + 0.06;
      this.creeping.push({ points, age: -LEADER - this.rng.range(0, 0.1), life: this.rng.range(0.14, 0.3), thick: 0.011 });
    }
  }
  /** A line drawn through `points`, from `w0` thick to `w1`, `glow` bright, as far as `upTo` of its way. */
  private draw(points: Vector3[], w0: number, w1: number, glow0: number, glow1: number, upTo = 1): void {
    const [before, from, to, after] = this.ends, last = points.length - 1, whole = Math.min(last, Math.ceil(last * upTo));
    for (let i = 0; i < whole && this.n < this.most; i++) {
      const a = points[i], b = points[i + 1], p = i ? points[i - 1] : this.first.copy(a).multiplyScalar(2).sub(b), q = i + 2 <= last ? points[i + 2] : this.last.copy(b).multiplyScalar(2).sub(a), t0 = i / last, t1 = (i + 1) / last;
      before.setXYZW(this.n, p.x, p.y, p.z, glow0 + (glow1 - glow0) * t0); from.setXYZW(this.n, a.x, a.y, a.z, w0 + (w1 - w0) * t0);
      to.setXYZW(this.n, b.x, b.y, b.z, w0 + (w1 - w0) * t1); after.setXYZW(this.n++, q.x, q.y, q.z, glow0 + (glow1 - glow0) * t1);
    }
  }
  /** An arc's brightness, so far through its life: up at once, flickering, and out. */
  private spent(a: Arc): number { return a.age < 0 ? 0 : (1 - (a.age / a.life) ** 2) * this.rng.range(0.65, 1.1); }
  step(dt: number, eye: Quaternion): void {
    this.n = 0;
    const lines: { b: Bolt; points: Vector3[]; k: number; upTo: number }[] = [];
    for (let i = 0; i < this.bolts.length; i++) {
      const b = this.bolts[i];
      b.age += dt;
      if (b.age >= b.life) { this.bolts.splice(i--, 1); continue; }
      b.through.forEach((p, k) => b.at[k].copy(this.place(p)));
      // (Struck again: the same way, its small bends shaken.)
      const strokes = STROKES.filter((s) => b.age >= s).length;
      if (strokes > b.strokes) { b.strokes = strokes; if (strokes > 1) for (const p of b.line) if (p.t > 0 && p.t < 1) p.off.add(this.s.set(this.rng.range(-1, 1), this.rng.range(-1, 1), this.rng.range(-1, 1)).multiplyScalar(0.11)); }
      // (And drifting apart, slowly, as hot air does.)
      if (dt > 0) for (const p of b.line) p.off.multiplyScalar(1 + 0.5 * dt);
      lines.push({ b, points: b.line.map((p) => this.over(this.on(b, p, new Vector3()))), k: bright(b.age, b.life), upTo: Math.min(1, b.age / LEADER) });
    }
    // The wide glow first, under all of them, along every fourth point, which is as crooked as it need be.
    for (const { b, points, k, upTo } of lines) if (upTo === 1) this.draw(points.filter((_, i) => i % 4 === 0 || i === points.length - 1), 0.085 * b.thick, 0.085 * b.thick, -0.8 * k, -0.8 * k);
    for (const { b, points, k, upTo } of lines) {
      const w = (0.017 + 0.02 * k) * b.thick;
      this.draw(points, w, w * 0.8, k, k, upTo);
      // (The forks belong to the leader and the first stroke; what is struck again goes down the channel alone.)
      const forks = k * (b.strokes > 1 ? 0.35 : 0.85);
      if (forks > 0.05) for (const f of b.forks) if (f.from / points.length < upTo) this.draw(f.points.map((p) => this.over(p.clone().add(points[f.from]))), w * f.thick, 0.003, forks, forks * 0.25);
    }
    for (let i = 0; i < this.creeping.length; i++) {
      const a = this.creeping[i];
      a.age += dt;
      if (a.age >= a.life) { this.creeping.splice(i--, 1); continue; }
      if (a.age > 0) this.draw(a.points, a.thick, 0.003, this.spent(a), 0.15, Math.min(1, a.age / 0.04));
    }
    for (let i = 0; i < this.crackles.length; i++) {
      const c = this.crackles[i], left = 1 - c.age / c.life;
      c.age += dt;
      if (c.age >= c.life) { this.crackles.splice(i--, 1); continue; }
      // Each arc from one point of the body to another not far round it, over it and not through it.
      for (c.due -= dt; c.due <= 0; c.due += 0.012 + 0.05 * (1 - left)) {
        const a = new Vector3(this.rng.range(-1, 1), this.rng.range(-1, 1), this.rng.range(-1, 1)).normalize(), b = a.clone().add(this.aside(a, this.rng.range(0.7, 1.5))).normalize();
        const points = this.crook(a, b, 0.22, 0.25).map((p) => { const far = 0.92 + 0.3 * Math.max(0, p.length() - 0.8); return p.normalize().multiplyScalar(c.r * far).multiply(this.s.set(0.85, 1.25, 0.85)); });
        c.arcs.push({ points, age: 0, life: this.rng.range(0.05, 0.13), thick: 0.006 + 0.008 * Math.min(1, c.r) });
      }
      const at = this.place(c.at);
      for (let k = 0; k < c.arcs.length; k++) {
        const a = c.arcs[k];
        a.age += dt;
        if (a.age >= a.life) { c.arcs.splice(k--, 1); continue; }
        const glow = this.spent(a) * (0.4 + 0.6 * left);
        this.draw(a.points.map((p) => p.clone().add(at)), a.thick, a.thick * 0.4, glow, glow * 0.4);
      }
    }
    for (let i = 0; i < this.flares.length; i++) {
      const f = this.flares[i];
      f.age += dt;
      if (f.age >= f.life) { this.flares.splice(i--, 1); continue; }
      if (f.age < 0) continue;
      const k = bright(f.age + LEADER, f.life + LEADER), at = this.place(f.at), size = f.size * (0.75 + 0.35 * k);
      this.halo.put(this.m.compose(at, eye, this.s.set(size, size, size)), Math.min(1, k), f.size * 3.7 + i * 0.31 + Math.floor(f.age / 0.08) * 0.17, 0, 0);
      const high = at.y - this.ground(at.x, at.z);
      if (f.snow && high < 4) this.shine.add(at.x, at.z, f.size * 3.2, 0.16 * k, 0.36 * k, 1.15 * k, 0.5 * Math.min(1, k));
    }
    if (this.n || this.mesh.count) for (const a of this.ends) a.needsUpdate = true;
    this.mesh.count = this.n;
    this.halo.done(); this.shine.done();
  }
  clear(): void { this.bolts.length = this.crackles.length = this.flares.length = this.creeping.length = 0; this.mesh.count = 0; this.halo.clear(); this.shine.clear(); }
}
