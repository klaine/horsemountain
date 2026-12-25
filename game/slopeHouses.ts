/**
 * The real buildings of a surveyed land (asked: "And maybe something on buildings? Maybe not all but major settlements, enough for mocking at
 * least the layout? These could be also lod/visibility streamed?"): each where the register has it (`src/core/realGround.ts`), in one of a few
 * shapes by what it is used for, made as long, broad and high as it is.
 *
 * All of them are laid once, in squares, and never moved again: a square is drawn or not by how far off it is, and each house in it is drawn
 * by one of two shapes, close by with its windows, its eaves and its chimney, further off walls and a roof under snow, whichever the graphics
 * card finds it to be near enough for. So nothing is worked out for them as one goes but which squares are in reach.
 */
import { BufferGeometry, Float32BufferAttribute, Group, InstancedBufferAttribute, InstancedMesh, Matrix4, MeshStandardNodeMaterial, Quaternion, Vector3 } from 'three/webgpu';
import { attribute, distance, float, mix, positionLocal, smoothstep, step, uniform, varying, vec3 } from 'three/tsl';
import { HOUSE, type House } from '../src/core/realGround';
import { litAsLand } from '../src/render/siteMaterial';

type N = any; // (As the other materials have it: the shading language's own types are not told apart here.)
type RGB = [number, number, number];
/** The snow on them, as the ground's (`SNOW` in `siteMaterial.ts`). */
const SNOWY: RGB = [0.871, 0.913, 0.977];
/** Their paints, by the number the land's tool gave each: white, red, ochre, grey blue, dark stain, weathered grey, grey green. */
const PAINTS: RGB[] = [[0.74, 0.73, 0.69], [0.3, 0.052, 0.036], [0.62, 0.4, 0.13], [0.24, 0.31, 0.37], [0.085, 0.052, 0.034], [0.33, 0.31, 0.29], [0.27, 0.33, 0.27]];
/** The squares, metres; to where a house has its windows, and to where any is drawn at all, a small one less far. */
const SQUARE = { near: 768, far: 3072 }, REACH = { near: 420, far: 9000, small: 3600 }, SIMPLE = { near: 260, far: 5000, small: 1800 };

/** A shape of a house a metre long, broad and high to its eaves, its ridge along x and its floor at nought; each point's colour, and with it 1 for the wall's own paint, 2 for a window, 3 for snow. */
class Shape {
  private readonly at: number[] = []; private readonly to: number[] = []; private readonly part: number[] = [];
  /** A flat piece of three or four corners, going round against the clock as seen from in front. */
  face(p: RGB[], c: RGB, kind = 0): this {
    if (c === SNOWY && !kind) kind = 3;
    const u = new Vector3(...p[1]).sub(new Vector3(...p[0])), n = u.cross(new Vector3(...p[2]).sub(new Vector3(...p[0]))).normalize();
    for (const k of p.length === 4 ? [0, 1, 2, 0, 2, 3] : [0, 1, 2]) { this.at.push(...p[k]); this.to.push(n.x, n.y, n.z); this.part.push(...c, kind); }
    return this;
  }
  /** A box, without its underside. */
  box(x0: number, y0: number, z0: number, x1: number, y1: number, z1: number, c: RGB, kind = 0, top: RGB = c): this {
    return this.face([[x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1]], c, kind).face([[x1, y0, z0], [x0, y0, z0], [x0, y1, z0], [x1, y1, z0]], c, kind)
      .face([[x1, y0, z1], [x1, y0, z0], [x1, y1, z0], [x1, y1, z1]], c, kind).face([[x0, y0, z0], [x0, y0, z1], [x0, y1, z1], [x0, y1, z0]], c, kind).face([[x0, y1, z1], [x1, y1, z1], [x1, y1, z0], [x0, y1, z0]], top, top === c ? kind : 0);
  }
  /** Walls to the eaves and a gable at each end, on a foundation that goes well down into the ground, for a slope. */
  walls(rise: number): this {
    const stone: RGB = [0.32, 0.32, 0.33], w = 0.5;
    this.box(-w, 0, -w, w, 1, w, SNOWY, 1).box(-w * 0.995, -0.95, -w * 0.995, w * 0.995, 0, w * 0.995, stone);
    return this.face([[w, 1, w], [w, 1, -w], [w, 1 + rise, 0]], SNOWY, 1).face([[-w, 1, -w], [-w, 1, w], [-w, 1 + rise, 0]], SNOWY, 1);
  }
  /** A roof under snow, standing out over the walls by `out`, `thick` through; `under`, its underside and the boards along its edges too. */
  roof(rise: number, out: number, thick: number, under: boolean): this {
    const X = 0.5 + out * 0.7, Z = 0.5 + out, slope = rise / 0.5, y0 = 1 - out * slope, y1 = 1 + rise, board: RGB = [0.6, 0.6, 0.58], dark: RGB = [0.1, 0.09, 0.08];
    for (const s of [1, -1]) {
      const q = (p: RGB[]) => (s > 0 ? p : p.map(([x, y, z]) => [-x, y, -z] as RGB));
      this.face(q([[-X, y0 + thick, Z], [X, y0 + thick, Z], [X, y1 + thick, 0], [-X, y1 + thick, 0]]), SNOWY);
      this.face(q([[-X, y0, Z], [X, y0, Z], [X, y0 + thick, Z], [-X, y0 + thick, Z]]), SNOWY);
      this.face(q([[X, y0, Z], [X, y1, 0], [X, y1 + thick, 0], [X, y0 + thick, Z]]), under ? board : SNOWY).face(q([[X, y1, 0], [X, y0, -Z], [X, y0 + thick, -Z], [X, y1 + thick, 0]]), under ? board : SNOWY);
      if (under) this.face(q([[X, y0, Z], [-X, y0, Z], [-X, y1, 0], [X, y1, 0]]), dark);
    }
    return this;
  }
  /** A window or a door on one of the four sides, its middle so far along and up it, in a white frame. */
  opening(side: 'z+' | 'z-' | 'x+' | 'x-', along: number, up: number, wide: number, high: number, c: RGB = [0.05, 0.06, 0.075], kind = 2, frame: RGB | null = [0.78, 0.78, 0.76]): this {
    const lay = (w: number, h: number, out: number, col: RGB, k: number) => {
      const o = 0.5 + out, p = ([[-w, -h], [w, -h], [w, h], [-w, h]] as const).map(([a, b]) => { const u = along + a / 2, y = up + b / 2; return (side === 'z+' ? [u, y, o] : side === 'z-' ? [-u, y, -o] : side === 'x+' ? [o, y, -u] : [-o, y, u]) as RGB; });
      this.face(p, col, k);
    };
    if (frame) lay(wide * 1.28, high * 1.2, 0.004, frame, 0);
    lay(wide, high, 0.007, c, kind);
    return this;
  }
  made(): BufferGeometry {
    const g = new BufferGeometry();
    g.setAttribute('position', new Float32BufferAttribute(this.at, 3)); g.setAttribute('normal', new Float32BufferAttribute(this.to, 3)); g.setAttribute('aPart', new Float32BufferAttribute(this.part, 4));
    return g;
  }
}
const DOOR: RGB = [0.16, 0.13, 0.11], BRICK: RGB = [0.34, 0.2, 0.16];
/** A house's shape by its kind; `near`, with what is seen of it close by. */
function shapeOf(kind: number, near: boolean): BufferGeometry {
  const s = new Shape();
  if (kind === HOUSE.bales) return s.box(-0.5, 0, -0.5, 0.5, 0.86, 0.5, [0.74, 0.78, 0.74], 0, SNOWY).box(-0.49, 0.86, -0.4, 0.49, 1, 0.4, SNOWY).made();
  const rise = kind === HOUSE.hall ? 0.34 : kind === HOUSE.church ? 0.85 : kind === HOUSE.home ? 0.62 : kind === HOUSE.barn ? 0.7 : 0.6;
  s.walls(rise);
  if (kind === HOUSE.church) {
    // Its tower at its west end, its spire over that; tall windows down its sides.
    s.roof(rise, 0.04, 0.05, near).box(-0.72, 0, -0.24, -0.48, 2, 0.24, SNOWY, 1);
    const top: RGB = [-0.6, 3.7, 0], c: RGB[] = [[-0.74, 2, 0.27], [-0.46, 2, 0.27], [-0.46, 2, -0.27], [-0.74, 2, -0.27]];
    for (let k = 0; k < 4; k++) s.face([c[k], c[(k + 1) % 4], top], [0.12, 0.13, 0.14]);
    for (const side of ['z+', 'z-'] as const) for (const x of [-0.3, -0.08, 0.14, 0.36]) s.opening(side, side === 'z+' ? x : -x, 0.55, 0.06, 0.5);
    return s.made();
  }
  s.roof(rise, kind === HOUSE.hall ? 0.025 : 0.06, kind === HOUSE.home || kind === HOUSE.hall ? 0.055 : 0.1, near);
  if (!near) return s.made();
  const both = ['z+', 'z-'] as const, ends = ['x+', 'x-'] as const;
  if (kind === HOUSE.home) {
    for (const side of both) for (const x of [-0.34, -0.12, 0.12, 0.34]) { s.opening(side, x, 0.76, 0.1, 0.22); if (side === 'z-' || x !== 0.12) s.opening(side, x, 0.3, 0.1, 0.24); }
    for (const side of ends) { s.opening(side, -0.2, 0.3, 0.13, 0.24).opening(side, 0.2, 0.3, 0.13, 0.24).opening(side, 0, 1.12, 0.15, 0.24); }
    s.opening('z+', 0.12, 0.23, 0.09, 0.44, DOOR, 0).box(0.13, 1.4, -0.06, 0.2, 1.95, 0.06, BRICK, 0, SNOWY).box(0.03, 0, 0.5, 0.21, 0.04, 0.68, [0.4, 0.38, 0.36], 0, SNOWY);
  } else if (kind === HOUSE.cabin) {
    s.opening('z+', -0.24, 0.55, 0.16, 0.34).opening('z+', 0.24, 0.55, 0.16, 0.34).opening('z+', 0.02, 0.4, 0.12, 0.76, DOOR, 0).opening('z-', 0, 0.55, 0.16, 0.34);
    for (const side of ends) s.opening(side, 0, 0.55, 0.22, 0.34);
    s.box(-0.24, 1.4, -0.07, -0.15, 2, 0.07, BRICK, 0, SNOWY);
  } else if (kind === HOUSE.shed) {
    s.opening('x+', 0, 0.42, 0.52, 0.82, [0.45, 0.44, 0.42], 0).opening('z+', 0.1, 0.55, 0.12, 0.28);
  } else if (kind === HOUSE.barn) {
    s.opening('z+', -0.12, 0.4, 0.17, 0.78, [0.13, 0.08, 0.06], 0).opening('x+', 0, 0.4, 0.34, 0.78, [0.13, 0.08, 0.06], 0).opening('x+', 0, 1.2, 0.14, 0.24, [0.13, 0.08, 0.06], 0);
    for (const side of both) for (const x of [0.12, 0.22, 0.32, 0.42]) s.opening(side, x, 0.36, 0.045, 0.13);
  } else {
    for (const side of both) for (let k = 0; k < 8; k++) { s.opening(side, -0.42 + k * 0.12, 0.72, 0.075, 0.2); if (k !== 3) s.opening(side, -0.42 + k * 0.12, 0.28, 0.075, 0.2); }
    s.opening('z+', -0.06, 0.2, 0.08, 0.38, DOOR, 0).opening('x+', 0, 0.32, 0.36, 0.6, [0.4, 0.41, 0.42], 0);
  }
  return s.made();
}

/** The place the picture is seen from, for which of its two shapes a house has: not the camera's own, which for a shadow is the sun's. */
const eye = uniform(new Vector3()) as N, change = uniform(REACH.near) as N;
/** How dark it is, 0 day to 1 night: the windows of two houses in three are lit by it. */
export const housesDusk = uniform(0) as unknown as { value: number };
function paintOf(near: boolean, simple: boolean): MeshStandardNodeMaterial {
  const m = new MeshStandardNodeMaterial({ roughness: 0.85, metalness: 0 }), part: N = varying(attribute('aPart', 'vec4') as N), paint: N = varying(attribute('aPaint', 'vec4') as N), at: N = attribute('aAt', 'vec2') as N;
  // (Off by the one and on by the other at the same length: never both, and never neither. The one not drawn is all in a point.)
  const off: N = distance(vec3(at.x, 0, at.y), vec3(eye.x, 0, eye.z)), on: N = near ? step(off, change) : float(1).sub(step(off, change));
  m.positionNode = mix(vec3(at.x, -5000, at.y), positionLocal, on);
  const wall: N = step(0.5, part.w).mul(step(part.w, 1.5)), pane: N = step(1.5, part.w).mul(step(part.w, 2.5));
  m.colorNode = mix(part.rgb, paint.rgb, wall);
  m.roughnessNode = mix(float(0.85), float(0.12), pane);
  // (Lit as the ground they stand on is, where that has a light of its own: by the scene's, their shaded sides were a bright blue on its grey.)
  if (!simple) litAsLand(m, step(2.5, part.w));
  const lit: N = step(paint.w, 0.66).mul(smoothstep(0.15, 0.6, housesDusk as unknown as N));
  m.emissiveNode = vec3(1, 0.62, 0.26).mul(pane).mul(lit).mul(mix(0.5, 1.5, paint.w.mul(7.3).fract()));
  return m;
}

export interface Houses {
  group: Group;
  /** The squares in reach drawn, from where the eye is. */
  update(eye: Vector3): void;
  /** The nearest wall within `r` metres of a point, as a trunk that would keep one as far out of it (`Land.treeNear`). */
  near(x: number, z: number, r: number): { x: number; z: number; r: number; tall: number; house: true; of: { x: number; z: number } } | null;
  about(x: number, z: number, r: number): { x: number; z: number; r: number; tall: number }[];
  stats(): { houses: number; squares: number; triangles: number; MB: number };
  dispose(): void;
}

export function makeHouses(list: House[], [ox, oz]: readonly [number, number], simple: boolean): Houses {
  const group = new Group(), reach = simple ? SIMPLE : REACH, houses = list.map((h) => ({ ...h, x: h.x - ox, z: h.z - oz })), shapes = new Map<string, BufferGeometry>(), paints = { near: paintOf(true, simple), far: paintOf(false, simple) };
  group.name = 'houses'; change.value = reach.near;
  const squares: { mesh: InstancedMesh; x: number; z: number; round: number; within: number }[] = [], turn = new Quaternion(), up = new Vector3(0, 1, 0), m = new Matrix4(), v = new Vector3(), size = new Vector3();
  const lay = (of: House[], kind: number, near: boolean, within: number) => {
    const name = `${kind} ${near}`, base = shapes.get(name) ?? shapes.set(name, shapeOf(kind, near)).get(name)!, g = new BufferGeometry();
    // (The shape's own points shared; only where each house stands and its paint are the square's.)
    for (const a of ['position', 'normal', 'aPart']) g.setAttribute(a, base.getAttribute(a));
    const at = new Float32Array(of.length * 2), paint = new Float32Array(of.length * 4), mesh = new InstancedMesh(g, near ? paints.near : paints.far, of.length);
    of.forEach((h, k) => {
      at.set([h.x, h.z], 2 * k); const seed = Math.abs(Math.sin(h.x * 12.9898 + h.z * 78.233) * 43758.5453) % 1, shade = 0.86 + 0.24 * ((seed * 13) % 1);
      paint.set([...PAINTS[h.paint].map((c) => c * shade), seed], 4 * k);
      mesh.setMatrixAt(k, m.compose(v.set(h.x, h.y, h.z), turn.setFromAxisAngle(up, -h.way), size.set(h.long, h.tall, h.broad)));
    });
    g.setAttribute('aAt', new InstancedBufferAttribute(at, 2)); g.setAttribute('aPaint', new InstancedBufferAttribute(paint, 4));
    mesh.computeBoundingSphere();
    const s = mesh.boundingSphere!;
    mesh.castShadow = near; mesh.receiveShadow = true; mesh.visible = false; mesh.matrixAutoUpdate = false; mesh.name = near ? 'houses near' : 'houses far';
    squares.push({ mesh, x: s.center.x, z: s.center.z, round: s.radius, within });
  };
  const by = <K,>(items: House[], key: (h: House) => K) => { const out = new Map<K, House[]>(); for (const h of items) { const k = key(h), l = out.get(k); if (l) l.push(h); else out.set(k, [h]); } return out; };
  const cell = (size: number) => (h: House) => `${Math.floor(h.x / size)},${Math.floor(h.z / size)}`;
  for (const [, here] of by(houses, cell(SQUARE.near))) for (const [kind, of] of by(here, (h) => h.kind)) lay(of, kind, true, reach.near);
  // (Far off, a house, a hall and a barn are one shape, a shed and a cabin another; the church keeps its spire.)
  for (const [, here] of by(houses.filter((h) => h.kind !== HOUSE.bales), cell(SQUARE.far))) for (const [kind, of] of by(here, (h) => (h.kind === HOUSE.church ? HOUSE.church : h.kind === HOUSE.shed || h.kind === HOUSE.cabin ? HOUSE.shed : h.kind === HOUSE.hall ? HOUSE.hall : HOUSE.home))) lay(of, kind, false, kind === HOUSE.shed ? reach.small : reach.far);

  const CELL = 48, cells = new Map<number, House[]>(), key = (i: number, j: number) => (i + 32768) * 65536 + j + 32768, turned = new Map(houses.map((h) => [h, [Math.cos(h.way), Math.sin(h.way)] as const]));
  for (const h of houses) { const k = key(Math.floor(h.x / CELL), Math.floor(h.z / CELL)), l = cells.get(k); if (l) l.push(h); else cells.set(k, [h]); }
  const round = function* (x: number, z: number, r: number) { for (let j = Math.floor((z - r) / CELL); j <= Math.floor((z + r) / CELL); j++) for (let i = Math.floor((x - r) / CELL); i <= Math.floor((x + r) / CELL); i++) yield* cells.get(key(i, j)) ?? []; };
  let shown = 0;
  // (One of each kind there always, seen or not, for its shaders to be made as the page opens.)
  const kept = new Set([true, false].flatMap((near) => squares.find((s) => s.mesh.castShadow === near)?.mesh ?? []));
  for (const m of kept) group.add(m);
  return {
    group,
    // (Only those in reach are in the scene at all: Senja has some three thousand squares, a dozen or two of them in sight, and the rest, hidden, were
    // gone through all the same by every frame, for whether any of them had moved.)
    update(from) {
      eye.value.copy(from); shown = 0;
      for (const s of squares) {
        const seen = Math.hypot(s.x - from.x, s.z - from.z) - s.round < s.within;
        if (seen) shown++;
        s.mesh.visible = seen;
        if (kept.has(s.mesh) || seen === (s.mesh.parent === group)) continue;
        if (seen) { group.add(s.mesh); s.mesh.matrixWorldNeedsUpdate = true; } else group.remove(s.mesh);
      }
    },
    near(x, z, r) {
      let best: ReturnType<Houses['near']> = null, least = r;
      for (const h of round(x, z, r + 24)) {
        // (A church, and its tower at its west end, a box of its own: it was ridden through.)
        for (let part = h.kind === HOUSE.church ? 1 : 0; part >= 0; part--) {
        const [c, s] = turned.get(h)!, mid = part ? -0.6 * h.long : 0, u = (x - h.x) * c + (z - h.z) * s - mid, w = -(x - h.x) * s + (z - h.z) * c, l = part ? 0.12 * h.long : h.long / 2, b = part ? 0.24 * h.broad : h.broad / 2, du = Math.abs(u) - l, dw = Math.abs(w) - b, d = du > 0 && dw > 0 ? Math.hypot(du, dw) : Math.max(du, dw);
        if (d >= least) continue;
        // (Out by a side: a trunk as thick as the house is there, straight in from it; off a corner, a thin one in the corner.)
        const [cu, cw, thick] = du > 0 && dw > 0 ? [Math.sign(u) * (l - 0.35), Math.sign(w) * (b - 0.35), 0.35] : du > dw ? [0, w, l] : [u, 0, b], on = cu + mid;
        least = d; best = { x: h.x + on * c - cw * s, z: h.z + on * s + cw * c, r: thick, tall: h.tall * (part ? 2.4 : 1.3), house: true, of: h };
        }
      }
      return best;
    },
    about(x, z, r) { const out = []; for (const h of round(x, z, r + 24)) { const thick = Math.hypot(h.long, h.broad) / 2 + (h.kind === HOUSE.church ? 0.2 * h.long : 0); if (Math.hypot(h.x - x, h.z - z) < r + thick) out.push({ x: h.x, z: h.z, r: thick, tall: h.tall * 1.3 }); } return out; },
    stats: () => ({ houses: houses.length, squares: shown, triangles: squares.reduce((n, s) => n + (s.mesh.visible ? (s.mesh.geometry.getAttribute('position').count / 3) * s.mesh.count : 0), 0), MB: +(squares.reduce((n, s) => n + s.mesh.count * 88, 0) / 1e6).toFixed(2) }),
    dispose() { for (const s of squares) { s.mesh.geometry.dispose(); s.mesh.dispose(); } for (const g of shapes.values()) g.dispose(); paints.near.dispose(); paints.far.dispose(); group.removeFromParent(); },
  };
}
