/**
 * The river of a real land, the Ahr in its valley (asked: "a visible Ahr"): read with its roads (`ahr/tools/network.ts` writes it), a line of
 * points down the middle of its water, each with its level and how broad it is there. Its bed is cut into the land already; here the water
 * is laid in it, in squares four metres across that go in under its banks, so that the water's edge is where the ground comes up through it.
 *
 * It is a small quick river in winter: green-brown and not deep, its ripples drawn out and carried down it, white where it falls faster,
 * and ice along its edges with snow on it. It is not ridden into: `at` tells the ride where it is.
 */
import { BufferAttribute, BufferGeometry, Group, Mesh } from 'three';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import * as TSL from 'three/tsl';
import { rippleSlopes, type SeaLight } from './slopeSea';

type N = any; // eslint-disable-line @typescript-eslint/no-explicit-any
const { attribute, cameraPosition, clamp, dot, exp, float, Fn, length, max, min, mix, mx_noise_float, normalize, positionLocal, positionWorld, pow, reflect, smoothstep, texture, time, varying, vec2, vec3, vec4 } = TSL as N;

const CELL = 32, SQUARE = 4, BLOCK = 256, /** How far in under the banks it is laid; and how much over its level it is seen from afar, where the ground is drawn only roughly. */ UNDER = 4, LIFT = 1.3;
interface Line { fall: Float32Array; x: Float32Array; z: Float32Array; y: Float32Array; half: Float32Array; on: Float32Array }
/** What of it is nearest a point: how far past its edge that is (less than nothing, in it), its level, how far across and along it, its way, and how steeply it falls. */
interface Near { past: number; y: number; off: number; s: number; dx: number; dz: number; fall: number; half: number }

export class River {
  private readonly lines: Line[];
  private readonly cells = new Map<number, number[]>();

  constructor(file: { d: number[] }[], ox: number, oz: number) {
    this.lines = file.map(({ d }) => {
      const n = d.length / 4, l: Line = { fall: new Float32Array(n), x: new Float32Array(n), z: new Float32Array(n), y: new Float32Array(n), half: new Float32Array(n), on: new Float32Array(n) }, at = [0, 0, 0, 0];
      for (let i = 0; i < n; i++) {
        for (let k = 0; k < 4; k++) at[k] += d[4 * i + k];
        l.x[i] = at[0] / 10 - ox; l.z[i] = at[1] / 10 - oz; l.y[i] = at[2] / 10; l.half[i] = at[3] / 10;
        if (i) l.on[i] = l.on[i - 1] + Math.hypot(l.x[i] - l.x[i - 1], l.z[i] - l.z[i - 1]);
      }
      // (How steeply it falls at each point, over some fifty metres: its levels are told in decimetres, and from one to the next were steps.)
      for (let i = 0; i < n; i++) { const a = Math.max(0, i - 3), b = Math.min(n - 1, i + 3); l.fall[i] = (l.y[a] - l.y[b]) / (l.on[b] - l.on[a] || 1); }
      return l;
    });
    this.lines.forEach((l, id) => {
      for (let i = 1; i < l.x.length; i++) {
        const reach = Math.max(l.half[i], l.half[i - 1]) + 10;
        for (let q = Math.floor((Math.min(l.z[i], l.z[i - 1]) - reach) / CELL); q <= Math.floor((Math.max(l.z[i], l.z[i - 1]) + reach) / CELL); q++) for (let p = Math.floor((Math.min(l.x[i], l.x[i - 1]) - reach) / CELL); p <= Math.floor((Math.max(l.x[i], l.x[i - 1]) + reach) / CELL); p++) {
          const key = this.key(p, q), list = this.cells.get(key);
          if (list) list.push(id * 65536 + i); else this.cells.set(key, [id * 65536 + i]);
        }
      }
    });
  }
  private key(p: number, q: number) { return (q + 32768) * 65536 + p + 32768; }

  /** The river at a point, or within ten metres of one; `null` further off. */
  at(x: number, z: number): Near | null {
    let best: Near | null = null;
    for (const seg of this.cells.get(this.key(Math.floor(x / CELL), Math.floor(z / CELL))) ?? []) {
      const l = this.lines[Math.floor(seg / 65536)], i = seg % 65536, long = l.on[i] - l.on[i - 1] || 1, dx = (l.x[i] - l.x[i - 1]) / long, dz = (l.z[i] - l.z[i - 1]) / long, px = x - l.x[i - 1], pz = z - l.z[i - 1];
      const u = Math.max(0, Math.min(long, px * dx + pz * dz)), t = u / long, off = Math.hypot(px - dx * u, pz - dz * u), half = l.half[i - 1] + (l.half[i] - l.half[i - 1]) * t, past = off - half;
      if (!best || past < best.past) best = { past, y: l.y[i - 1] + (l.y[i] - l.y[i - 1]) * t, off: (pz * dx - px * dz < 0 ? -1 : 1) * off, s: l.on[i - 1] + u, dx, dz, fall: l.fall[i - 1] + (l.fall[i] - l.fall[i - 1]) * t, half };
    }
    return best;
  }
  /** Whether a point is in its water, or so near it. */
  wet(x: number, z: number, near = 0): boolean { const r = this.at(x, z); return !!r && r.past < near; }

  /** The water, in blocks each drawn where it is in view. */
  mesh(light: SeaLight): Group {
    const group = new Group(), m = water(light), blocks = new Map<string, { at: Map<number, number>; pos: number[]; flow: number[]; way: number[]; index: number[] }>(), seen = new Set<number>();
    group.name = 'river';
    for (const key of this.cells.keys()) {
      const p = (key % 65536) - 32768, q = Math.floor(key / 65536) - 32768, per = CELL / SQUARE;
      for (let b = 0; b < per; b++) for (let a = 0; a < per; a++) {
        const i = p * per + a, j = q * per + b, corner = [[i, j], [i + 1, j], [i, j + 1], [i + 1, j + 1]].map(([c, r]) => ({ c, r, n: this.at(c * SQUARE, r * SQUARE) }));
        if (corner.some((c) => !c.n) || !corner.some((c) => c.n!.past < UNDER) || seen.has(this.key(i, j))) continue;
        seen.add(this.key(i, j));
        const name = `${Math.floor((i * SQUARE) / BLOCK)},${Math.floor((j * SQUARE) / BLOCK)}`;
        let B = blocks.get(name);
        if (!B) blocks.set(name, (B = { at: new Map(), pos: [], flow: [], way: [], index: [] }));
        const v = corner.map(({ c, r, n }) => {
          const k = this.key(c, r), had = B!.at.get(k);
          if (had !== undefined) return had;
          const id = B!.pos.length / 3;
          B!.at.set(k, id);
          B!.pos.push(c * SQUARE, n!.y + 0.05, r * SQUARE); B!.flow.push(n!.off, n!.s, n!.past, n!.fall); B!.way.push(n!.dx, n!.dz);
          return id;
        });
        B.index.push(v[0], v[2], v[1], v[1], v[2], v[3]);
      }
    }
    for (const B of blocks.values()) {
      const g = new BufferGeometry();
      g.setAttribute('position', new BufferAttribute(new Float32Array(B.pos), 3));
      g.setAttribute('aFlow', new BufferAttribute(new Float32Array(B.flow), 4));
      g.setAttribute('aWay', new BufferAttribute(new Float32Array(B.way), 2));
      g.setIndex(B.index);
      const mesh = new Mesh(g, m);
      mesh.name = 'river'; mesh.matrixAutoUpdate = false;
      group.add(mesh);
    }
    return group;
  }
}

/** Its one material: told by each point how far across and along the river it is, how far past its edge, how steeply it falls there, and its way. */
function water(light: SeaLight): MeshBasicNodeMaterial {
  const m = new MeshBasicNodeMaterial(), flow: N = varying(attribute('aFlow', 'vec4')), way: N = varying(attribute('aWay', 'vec2')), slopes = rippleSlopes();
  m.positionNode = positionLocal.add(vec3(0, smoothstep(300, 1500, length(cameraPosition.sub(positionWorld))).mul(LIFT), 0));
  m.colorNode = Fn(() => {
    const P: N = positionWorld, to: N = cameraPosition.sub(P), away: N = length(to).toVar(), V: N = to.div(away).toVar(), d: N = normalize(way.add(vec2(1e-5, 0))).toVar(), across: N = vec2(d.y.negate(), d.x).toVar();
    const quick: N = smoothstep(0.003, 0.02, flow.w).toVar(), slope: N = vec3(0).toVar();
    // Its ripples, each size carried down it at its own speed, the longer way of them along it.
    [[1.9, 1.25, 1], [6.4, 0.9, 0.8]].forEach(([size, speed, w], k) => {
      const r: N = texture(slopes, vec2(flow.x.div(size).add(k * 0.37), flow.y.sub(time.mul(speed)).div(size * 1.8))).toVar();
      slope.addAssign(vec3(r.x.mul(w), r.y.mul(w), max(r.z.sub(r.x.mul(r.x)).sub(r.y.mul(r.y)), 0).mul(w * w)));
    });
    const ruffled: N = mix(float(0.5), 1.5, quick).toVar();
    slope.mulAssign(vec3(ruffled, ruffled, ruffled.mul(ruffled)));
    // (Never so still as a pool: seen from some way off with its ripples too small to see, it had thrown the sun back whole.)
    slope.z.assign(max(slope.z, smoothstep(40, 400, away).mul(0.012)));
    // (From across and along it to the world's own ways.)
    const lean: N = across.mul(slope.x).add(d.mul(slope.y)).toVar(), rough: N = slope.z.add(0.0006).toVar(), n: N = normalize(vec3(lean.x.negate(), 1, lean.y.negate())).toVar(), facing: N = clamp(dot(n, V), 0.02, 1);
    const mirror: N = pow(float(1).sub(facing), 5).div(rough.mul(26).add(1)).mul(0.98).add(0.02), back: N = reflect(V.negate(), n).toVar();
    back.assign(normalize(vec3(back.x, max(back.y, 0.01).add(rough.sqrt().mul(0.55)), back.z)));
    // (The sky low down is hidden by the valley's sides: what is mirrored there is their woods and snow, darker.)
    const shown: N = light.sky(back).mul(mix(float(0.42), 1, smoothstep(0.1, 0.42, back.y)));
    const zenith: N = light.sky(vec3(0, 1, 0)).toVar(), sun: N = light.sunLight.mul(light.sunLit).toVar(), lit: N = sun.mul(max(light.sun.y, 0)).mul(0.318).add(zenith.mul(1.1)).toVar();
    // Shallow by its edges, its stones and gravel seen through it.
    const deep: N = smoothstep(0.2, 3.4, flow.z.negate()), stones: N = mx_noise_float(P.xz.mul(1.3)).mul(0.5).add(0.5), body: N = mix(vec3(0.085, 0.075, 0.05).mul(stones.mul(0.7).add(0.6)), vec3(0.02, 0.042, 0.036), deep).mul(lit);
    // White water where it falls faster, in streaks along it; and the ice, in from each bank by more here and less there, snow on it.
    const streak: N = mx_noise_float(vec2(flow.x.mul(0.9), flow.y.sub(time.mul(1.5)).mul(0.28))).mul(0.6).add(mx_noise_float(vec2(flow.x.mul(2.7), flow.y.sub(time.mul(1.9)).mul(0.9))).mul(0.4));
    const foam: N = smoothstep(float(0.5).sub(quick.mul(0.42)), float(0.75).sub(quick.mul(0.3)), streak).mul(quick).mul(0.75);
    const shelf: N = flow.z.add(1.1).add(mx_noise_float(P.xz.mul(0.11)).mul(1.5)).add(mx_noise_float(P.xz.mul(0.7)).mul(0.35)), ice: N = smoothstep(-0.05, 0.1, shelf), rim: N = smoothstep(-0.5, 0, shelf).mul(ice.oneMinus());
    const half: N = normalize(V.add(light.sun)).toVar(), tilt: N = half.xz.div(max(half.y, 0.05)).add(lean), spread: N = rough.add(0.0006), glint: N = sun.mul(min(exp(dot(tilt, tilt).div(spread).negate()).div(spread.mul(3.14159)).mul(0.02).div(max(V.y, 0.06).mul(4)), 1.2).mul(mix(float(1), 0.16, smoothstep(30, 260, away))));
    let c: N = mix(body, shown, mirror).add(glint);
    c = mix(c, vec3(0.3, 0.36, 0.37).mul(lit), rim.mul(0.5));
    c = mix(c, vec3(0.72, 0.77, 0.8).mul(lit), foam);
    return vec4(mix(c, vec3(0.84, 0.88, 0.94).mul(lit), ice), 1);
  })();
  return m;
}
