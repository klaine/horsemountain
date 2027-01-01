/**
 * The vineyards of the Ahr (asked: "you can create needed new plants and accessories"): rows of vines up and down the slopes, as the land's
 * tool laid them over the real ones (`ahr/tools/ahr.ts`), each a row of stakes with wires between, and at every metre or so a vine as it
 * stands in winter: a gnarled stem knee high, and the one cane left on it bent over along the wire.
 *
 * There are more than a thousand kilometres of them, so they are stood on the ground only as the eye comes near, square by square: whole
 * within `NEAR`; out to `REACH` as stakes and one dark line; and past that, to `AFAR`, each row a low dark band, which is all there is to be
 * seen of them across the valley: the hatching on its slopes. They are to be looked
 * at: a skier goes through them, as through the shrubs.
 */
import { firstPoints } from '../src/render/wideShade';
import { BufferGeometry, Float32BufferAttribute, Group, InstancedBufferAttribute, InstancedMesh, Matrix4, Vector3 } from 'three';
import { attribute, distance, mix, positionLocal, step, uniform, vec3 } from 'three/tsl';
import { MeshStandardNodeMaterial } from 'three/webgpu';

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;

/** Squares, metres; how far each is drawn; how far from stake to stake; and how many squares are stood in one frame at the most. */
const NEAR = { square: 96, reach: 130 }, REACH = { square: 288, reach: 420 }, AFAR = { square: 768, reach: 3000 }, STAKES = 6, AT_ONCE = 1;
type RGB = [number, number, number];
const WOOD: RGB = [0.2, 0.17, 0.14], STEM: RGB = [0.1, 0.075, 0.055], CANE: RGB = [0.24, 0.14, 0.08], WIRE: RGB = [0.3, 0.3, 0.31], /* (A row seen from afar: as much snow and air as wood.) */ HAZE: RGB = [0.31, 0.28, 0.27], SNOWY: RGB = [0.86, 0.9, 0.96];

/** How many of a whole stretch's points are its stake and its five stems: eleven sticks of three sides. */
const BULK = 11 * 18;
/** A stretch of a row from one stake to the next, along x from nought: 0 whole, 1 as it is seen from some way off, 2 from across the valley. */
function stretch(level: number): BufferGeometry {
  const at: number[] = [], to: number[] = [], col: number[] = [];
  const quad = (a: RGB, b: RGB, c: RGB, d: RGB, colour: RGB) => {
    const n = new Vector3(b[0] - a[0], b[1] - a[1], b[2] - a[2]).cross(new Vector3(c[0] - a[0], c[1] - a[1], c[2] - a[2])).normalize();
    for (const p of [a, b, c, a, c, d]) { at.push(...p); to.push(n.x, n.y, n.z); col.push(...colour); }
  };
  /** A stick from one point to another, three-sided. */
  const stick = (a: RGB, b: RGB, r0: number, r1: number, colour: RGB) => {
    const d = new Vector3(b[0] - a[0], b[1] - a[1], b[2] - a[2]).normalize(), u = Math.abs(d.y) > 0.9 ? new Vector3(1, 0, 0) : new Vector3(0, 1, 0), v = d.clone().cross(u).normalize(), w = v.clone().cross(d);
    const p = (o: RGB, r: number, k: number): RGB => { const c = Math.cos((k * 2 * Math.PI) / 3) * r, s = Math.sin((k * 2 * Math.PI) / 3) * r; return [o[0] + v.x * c + w.x * s, o[1] + v.y * c + w.y * s, o[2] + v.z * c + w.z * s]; };
    for (let k = 0; k < 3; k++) quad(p(a, r0, k), p(a, r0, k + 1), p(b, r1, k + 1), p(b, r1, k), colour);
  };
  if (level === 2) {
    // (Not all of its length: the snow seen between, or a slope of them was one grey sheet.)
    const h = 1.1, l = STAKES * 0.5;
    quad([0, -0.2, 0.08], [l, -0.2, 0.08], [l, h, 0], [0, h, 0], HAZE); quad([l, -0.2, -0.08], [0, -0.2, -0.08], [0, h, 0], [l, h, 0], HAZE);
  } else stick([0, -0.4, 0], [0, 1.85, 0], 0.055, 0.05, WOOD);
  if (level === 1) { stick([0, 0.82, 0], [STAKES, 0.82, 0], 0.075, 0.075, CANE); stick([0, 1.2, 0], [STAKES, 1.2, 0], 0.03, 0.03, HAZE); stick([STAKES / 2, -0.3, 0], [STAKES / 2, 0.85, 0], 0.05, 0.04, STEM); }
  else if (!level) {
    // (The stakes and stems first, then what is thin: the sun's wide shadow picture is given the first alone, `BULK`.)
    for (const thin of [false, true]) for (let k = 0; k < 5; k++) {
      const x = 0.6 + k * 1.2, s = Math.sin(k * 7.1), lean = 0.12 * s, knee: RGB = [x + lean, 0.42, 0.07 * Math.cos(k * 5.3)], head: RGB = [x - lean * 0.4, 0.78, 0];
      if (thin) {
        // (Its cane, up from the head and bent down along the wire; and a spur or two of last year's.)
        stick(head, [x + 0.4, 1.02 + 0.06 * s, 0.03], 0.014, 0.011, CANE); stick([x + 0.4, 1.02 + 0.06 * s, 0.03], [x + 0.98, 0.8, 0], 0.011, 0.007, CANE);
        stick(head, [x - 0.12, 1.06, -0.04 * s], 0.012, 0.006, CANE);
      } else stick([x, -0.3, 0], knee, 0.045, 0.036, STEM), stick(knee, head, 0.036, 0.042, STEM);
    }
    stick([0, 1.85, 0], [0, 1.92, 0], 0.075, 0.04, SNOWY);
    for (const y of [0.8, 1.25, 1.7]) stick([0, y, 0], [STAKES, y, 0], 0.006, 0.006, WIRE);
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new Float32BufferAttribute(at, 3)); g.setAttribute('normal', new Float32BufferAttribute(to, 3)); g.setAttribute('color', new Float32BufferAttribute(col, 3));
  return g;
}

export interface Vines { group: Group; update(eye: Vector3): void; stats(): { rows: number; stretches: number; squares: number }; dispose(): void }

/** `rows`: each row's two ends, x and z, in quarters of a metre of the land's own; `[ox, oz]`, the middle of the scene in those; the ground they stand on, and whether it has come at a point: stood before, on the land as it is known from afar, they hung over it. */
export function makeVines(rows: Int16Array, [ox, oz]: readonly [number, number], heightAt: (x: number, z: number) => number, ready: (x: number, z: number) => boolean = () => true): Vines {
  const group = new Group(), seen = uniform(new Vector3()) as N;
  /** Drawn from so far to so far by where each stretch stands, as the houses are (`paintOf` there): the one level ends where the next begins. (What is not drawn is all in a point.) */
  const paint = (from: number, to: number) => {
    const m = new MeshStandardNodeMaterial({ vertexColors: true, roughness: 0.95, metalness: 0 }), at: N = attribute('aAt', 'vec2'), off: N = distance(vec3(at.x, 0, at.y), vec3(seen.x, 0, seen.z));
    m.positionNode = mix(vec3(at.x, -5000, at.y), positionLocal, step(uniform(from) as N, off).mul(step(off, uniform(to) as N)));
    return m;
  };
  group.name = 'vines';
  const levels = [{ ...NEAR, from: 0, long: STAKES }, { ...REACH, from: NEAR.reach, long: STAKES }, { ...AFAR, from: REACH.reach, long: 2 * STAKES }].map((o, level) => {
    const squares = new Map<string, { x: number; z: number; rows: number[]; mesh: InstancedMesh | null }>();
    for (let k = 0; k < rows.length; k += 4) {
      const i = Math.floor(((rows[k] + rows[k + 2]) / 8 - ox) / o.square), j = Math.floor(((rows[k + 1] + rows[k + 3]) / 8 - oz) / o.square), key = `${i},${j}`;
      let q = squares.get(key);
      if (!q) squares.set(key, (q = { x: (i + 0.5) * o.square, z: (j + 0.5) * o.square, rows: [], mesh: null }));
      q.rows.push(k);
    }
    return { ...o, level, shape: stretch(level), material: paint(o.from, o.reach), squares: [...squares.values()] };
  });
  let stretches = 0, shown = 0;
  const m = new Matrix4(), X = new Vector3(), Y = new Vector3(0, 1, 0), Z = new Vector3();
  const stood = (of: number[], shape: BufferGeometry, material: MeshStandardNodeMaterial, level: number, long: number): InstancedMesh => {
    const each = of.map((k) => { const x0 = rows[k] / 4 - ox, z0 = rows[k + 1] / 4 - oz, x1 = rows[k + 2] / 4 - ox, z1 = rows[k + 3] / 4 - oz; return { of: k / 4, x0, z0, x1, z1, n: Math.max(1, Math.round(Math.hypot(x1 - x0, z1 - z0) / long)) }; });
    const count = each.reduce((s, r) => s + r.n, 0), own = new BufferGeometry(), places = new Float32Array(2 * count);
    // (The shape's points shared; where each stretch stands, this square's own.)
    for (const name of ['position', 'normal', 'color']) own.setAttribute(name, shape.getAttribute(name));
    own.setAttribute('aAt', new InstancedBufferAttribute(places, 2));
    const mesh = new InstancedMesh(own, material, count);
    let at = 0;
    for (const r of each) {
      let y = heightAt(r.x0, r.z0);
      for (let k = 0; k < r.n; k++) {
        const a = k / r.n, b = (k + 1) / r.n, xa = r.x0 + (r.x1 - r.x0) * a, za = r.z0 + (r.z1 - r.z0) * a, xb = r.x0 + (r.x1 - r.x0) * b, zb = r.z0 + (r.z1 - r.z0) * b, next = heightAt(xb, zb), l = Math.hypot(xb - xa, zb - za) || 1;
        // (Leaned over along the slope, its stakes still upright.)
        X.set((xb - xa) / STAKES, (next - y) / STAKES, (zb - za) / STAKES); Z.set(-(zb - za) / l, 0, (xb - xa) / l);
        places[2 * at] = (xa + xb) / 2; places[2 * at + 1] = (za + zb) / 2;
        // (Seen from afar, each row's gaps set along from its neighbours': in line, they were bands across the slope.)
        const on = level < 2 ? 0 : 0.5 * ((r.of * 0.6180339) % 1);
        mesh.setMatrixAt(at++, m.makeBasis(X, Y, Z).setPosition(xa + (xb - xa) * on, y + (next - y) * on, za + (zb - za) * on));
        y = next;
      }
    }
    mesh.computeBoundingSphere();
    mesh.castShadow = !level; if (!level) firstPoints(mesh, BULK); mesh.receiveShadow = level < 2; mesh.matrixAutoUpdate = false; mesh.name = `vines ${level}`;
    stretches += count;
    return mesh;
  };
  return {
    group,
    update(eye) {
      let stand = AT_ONCE;
      shown = 0;
      seen.value.copy(eye);
      for (const o of levels) for (const q of o.squares) {
        const off = Math.hypot(q.x - eye.x, q.z - eye.z) - o.square * 0.71, on = off < o.reach;
        if (on && !q.mesh && stand > 0 && [[0, 0], [1, 1], [1, -1], [-1, 1], [-1, -1]].every(([a, b]) => ready(q.x + a * 0.45 * o.square, q.z + b * 0.45 * o.square))) { stand--; group.add((q.mesh = stood(q.rows, o.shape, o.material, o.level, o.long))); }
        // (Let go of when well out of reach.)
        else if (q.mesh && off > o.reach * 1.5) { stretches -= q.mesh.count; q.mesh.removeFromParent(); q.mesh.geometry.dispose(); q.mesh.dispose(); q.mesh = null; }
        if (q.mesh) { q.mesh.visible = on; if (on) shown++; }
      }
    },
    stats: () => ({ rows: rows.length / 4, stretches, squares: shown }),
    dispose() { for (const o of levels) { for (const q of o.squares) { q.mesh?.geometry.dispose(); q.mesh?.dispose(); } o.shape.dispose(); o.material.dispose(); } group.removeFromParent(); },
  };
}
