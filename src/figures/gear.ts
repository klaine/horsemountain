import { BoxGeometry, BufferAttribute, BufferGeometry, Color, CylinderGeometry, type Material, Matrix4, Mesh, MeshStandardMaterial, Object3D, Quaternion, SkinnedMesh, Vector3 } from 'three';
import { MeshPhysicalNodeMaterial } from 'three/webgpu';
import * as TSL from 'three/tsl';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';

/**
 * What a figure carries for a clip that wants it: skis and poles for the ski clips (`skiing.ts`). Without them a stride on skis read
 * as a strange lunge. Each is hung on a bone of the figure's own skeleton, so that it goes where the bone goes: a ski under the toes
 * where the binding holds it only there and the heel lifts (cross-country, jumping), under the whole foot where the boot is held
 * fast (downhill); a pole through the fist. They are laid out as the skeleton stands at rest, in its own frame (forward +z, up +y, its
 * left +x: the space its bind matrices are in), and put into each bone's own by the inverse of where that bone stood: so they fit any
 * body on the skeleton, whatever the length of its feet and arms.
 */
export type GearKind = 'classic' | 'alpine' | 'jump' | 'mounted';

/** Which clips want which gear: the downhill turns' jumps the turns' skis and poles. */
export const GEAR_OF: Record<string, GearKind> = {
  Ski_Classic_Loop: 'classic', Ski_Downhill_Loop: 'alpine', Ski_Jump: 'jump',
  Ski_Pop: 'alpine', Ski_Kicker: 'alpine', Ski_Kicker_360: 'alpine', Ski_Backflip: 'alpine', Ski_Cliff_Drop: 'alpine',
};

interface SkiSpec { length: number; width: number; ahead: number; on: 'toes' | 'foot'; colour: number; pole: number; twin?: boolean }
/**
 * The skis: how long and broad, how much of each lies ahead of the ball of the foot (cross-country and downhill skis are held about
 * their middle, a jumper's well back, with more than half the ski ahead), what holds it, its colour, and the poles' length (0: none);
 * and whether its tail turns up as its tip does, a twin tip (asked of the downhill skis: "we can make the skis twintip, since skiing
 * switch is perfectly possible").
 */
const SPECS: Record<GearKind, SkiSpec> = {
  classic: { length: 2.0, width: 0.047, ahead: 0.95, on: 'toes', colour: 0xe8edf2, pole: 1.48 },
  alpine: { length: 1.68, width: 0.075, ahead: 0.88, on: 'foot', colour: 0xc0322b, pole: 1.18, twin: true },
  jump: { length: 2.45, width: 0.11, ahead: 1.38, on: 'toes', colour: 0xf2c230, pole: 0 },
  // A rider on a skiing horse: no skis of its own, and poles long enough to reach the snow from the saddle.
  mounted: { length: 0, width: 0, ahead: 0, on: 'foot', colour: 0, pole: 2.3 },
};
/** How thick a ski is; the clips stand the feet this much over the ground, on it. */
export const SKI_THICK = 0.02;

const materials = new Map<number, MeshStandardMaterial>();
const material = (colour: number, metal = 0) => {
  let m = materials.get(colour);
  if (!m) { m = new MeshStandardMaterial({ color: colour, roughness: metal ? 0.35 : 0.5, metalness: metal }); materials.set(colour, m); }
  return m;
};
let skiPaint: MeshPhysicalNodeMaterial | null = null;
/** Glossy varnished ski topsheet decoupled from matte gunmetal bindings and bare metallic steel edges via vertex-colour masks. */
export function skiMaterial(): MeshPhysicalNodeMaterial {
  if (!skiPaint) {
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    const { dot, float, max, min, mix, smoothstep, vec3, vertexColor } = TSL as any;
    const m = new MeshPhysicalNodeMaterial({ vertexColors: true, roughness: 0.24, metalness: 0.12, clearcoat: 0.85, clearcoatRoughness: 0.14 });
    const vc = vertexColor().rgb;
    const lum = dot(vc, vec3(0.299, 0.587, 0.114));
    const chroma = max(vc.r, max(vc.g, vc.b)).sub(min(vc.r, min(vc.g, vc.b)));
    // Bright neutral grey-silver (`edgeCol` ~0xcbd2db) = bare steel edge; dark neutral gunmetal = bindings/sole.
    const steelEdge = smoothstep(0.55, 0.72, lum).mul(smoothstep(0.14, 0.04, chroma)).toVar();
    const binding = smoothstep(0.26, 0.12, lum).mul(smoothstep(0.12, 0.03, chroma)).toVar();
    m.roughnessNode = mix(mix(float(0.22), float(0.54), binding), float(0.24), steelEdge);
    m.metalnessNode = mix(mix(float(0.08), float(0.48), binding), float(0.92), steelEdge);
    m.clearcoatNode = mix(mix(float(0.86), float(0.08), binding), float(0.12), steelEdge);
    m.clearcoatRoughnessNode = float(0.14);
    skiPaint = m;
  }
  return skiPaint;
}

/**
 * Builds a cambered, sidecut ski with smoothly rockered tip (and twin-tip tail when `twin` is true), bevelled topsheet, metallic
 * steel edges along its base, a subtle alpine racing stripe, and dark gunmetal bindings at `bindings` along z.
 */
export function buildSkiGeometry(s: { length: number; width: number; ahead: number; colour: number; twin?: boolean; thick?: number; bindings?: number[] }): BufferGeometry {
  const thick = s.thick ?? SKI_THICK, back = s.length - s.ahead, tipLen = Math.min(0.26, s.length * 0.2), tailLen = s.twin ? Math.min(0.22, s.length * 0.17) : 0.04;
  const N = 24;
  const baseCol = new Color(s.colour), stripeCol = new Color(0xede6d8), capCol = new Color(0x23262d), edgeCol = new Color(0xcbd2db), soleCol = new Color(0x1b1e24);
  const pos: number[] = [], col: number[] = [], idx: number[] = [];
  const profile: [number, number, 'edge' | 'side' | 'top' | 'stripe'][] = [
    [-0.5, 0, 'edge'], [0.5, 0, 'edge'],
    [0.5, 0.32, 'side'], [0.43, 1, 'top'],
    [0.14, 1.06, 'stripe'], [-0.14, 1.06, 'stripe'],
    [-0.43, 1, 'top'], [-0.5, 0.32, 'side'],
  ];
  const P = profile.length;
  for (let i = 0; i <= N; i++) {
    const t = i / N, z = -back + t * s.length;
    const fromTip = s.ahead - z, fromTail = z + back;
    const waist = 0.86 + 0.22 * Math.pow(Math.abs(t - 0.52) * 2, 1.8);
    const tipRound = fromTip < tipLen ? Math.sqrt(Math.max(0.03, 1 - Math.pow(1 - fromTip / tipLen, 2.2))) : 1;
    const tailRound = fromTail < tailLen ? Math.sqrt(Math.max(0.08, 1 - Math.pow(1 - fromTail / tailLen, 2.2))) : 1;
    const w = s.width * waist * Math.min(tipRound, tailRound);
    const tipLift = fromTip < tipLen ? 0.11 * Math.pow(1 - fromTip / tipLen, 2.2) : 0;
    const tailLift = s.twin && fromTail < tailLen ? 0.085 * Math.pow(1 - fromTail / tailLen, 2.2) : 0;
    const camber = 0.008 * Math.sin(t * Math.PI);
    const y0 = tipLift + tailLift + camber;
    const h = thick * (0.45 + 0.55 * Math.min(tipRound, tailRound));
    const isCap = fromTip < tipLen * 0.52 || (s.twin && fromTail < tailLen * 0.45);
    for (let j = 0; j < P; j++) {
      const [px, py, kind] = profile[j];
      pos.push(px * w, y0 + py * h, z);
      const c = kind === 'edge' ? edgeCol : kind === 'side' ? soleCol : isCap ? capCol : kind === 'stripe' ? stripeCol : baseCol;
      col.push(c.r, c.g, c.b);
    }
  }
  for (let i = 0; i < N; i++) for (let j = 0; j < P; j++) {
    const j1 = (j + 1) % P, a = i * P + j, b = i * P + j1, c = (i + 1) * P + j, d = (i + 1) * P + j1;
    idx.push(a, c, b, b, c, d);
  }
  const ski = new BufferGeometry();
  ski.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3));
  ski.setAttribute('color', new BufferAttribute(new Float32Array(col), 3));
  ski.setIndex(idx);
  ski.computeVertexNormals();
  const nonIdx = ski.toNonIndexed();
  ski.dispose();

  const parts: BufferGeometry[] = [nonIdx];
  const paintBox = (g: BufferGeometry, hex: number) => {
    const b = g.index ? g.toNonIndexed() : g;
    b.deleteAttribute('uv');
    const c = new Color(hex), n = b.getAttribute('position').count, a = new Float32Array(n * 3);
    for (let k = 0; k < n; k++) { a[k * 3] = c.r; a[k * 3 + 1] = c.g; a[k * 3 + 2] = c.b; }
    b.setAttribute('color', new BufferAttribute(a, 3));
    return b;
  };
  for (const bz of s.bindings ?? [0]) {
    const bw = s.width * 0.92;
    parts.push(
      paintBox(new BoxGeometry(bw * 0.82, 0.014, 0.28).translate(0, thick + 0.01, bz), 0x1e2127),
      paintBox(new BoxGeometry(bw, 0.044, 0.068).translate(0, thick + 0.028, bz + 0.1), 0x2a2e36),
      paintBox(new BoxGeometry(bw * 0.96, 0.062, 0.056).translate(0, thick + 0.038, bz - 0.095), 0x262a32),
      paintBox(new BoxGeometry(bw * 1.04, 0.014, 0.024).translate(0, thick + 0.048, bz + 0.09), 0xa8b0ba),
      paintBox(new BoxGeometry(bw * 1.02, 0.014, 0.024).translate(0, thick + 0.062, bz - 0.09), 0xa8b0ba),
    );
  }
  return mergeGeometries(parts);
}

function skiGeometry(s: SkiSpec): BufferGeometry {
  return buildSkiGeometry({ ...s, bindings: [0] });
}
/** A pole along -z from a grip at the origin: shaft, grip and a small basket near its tip. */
function poleGeometry(length: number): BufferGeometry {
  const shaft = new CylinderGeometry(0.009, 0.006, length, 8).rotateX(Math.PI / 2).translate(0, 0, -length / 2 + 0.05);
  const grip = new CylinderGeometry(0.017, 0.015, 0.14, 8).rotateX(Math.PI / 2).translate(0, 0, 0.0);
  const basket = new CylinderGeometry(0.05, 0.05, 0.008, 12).rotateX(Math.PI / 2).translate(0, 0, -length + 0.12);
  return mergeGeometries([shaft, grip, basket]);
}

/**
 * Puts the gear of `kind` on a figure's model, each piece hung on its bone; gives back the pieces, to take off again (`takeOff`).
 * (A model without a skinned mesh, or without the bones, gets none.)
 */
export function putOn(model: Object3D, kind: GearKind): Object3D[] {
  let skinned: SkinnedMesh | null = null;
  model.traverse((o) => { if (!skinned && (o as SkinnedMesh).isSkinnedMesh) skinned = o as SkinnedMesh; });
  if (!skinned) return [];
  const skeleton = (skinned as SkinnedMesh).skeleton;
  const at = (name: string) => { const i = skeleton.bones.findIndex((b) => b.name === name); return i < 0 ? null : { bone: skeleton.bones[i], inverse: skeleton.boneInverses[i] }; };
  const rest = (name: string) => { const b = at(name); return b ? new Vector3().setFromMatrixPosition(b.inverse.clone().invert()) : null; };
  const s = SPECS[kind], out: Object3D[] = [];
  /** Hangs a piece laid out at rest by `placed` (in the skeleton's frame) on the bone `name`. */
  const hang = (name: string, geometry: BufferGeometry, mat: Material, placed: Matrix4) => {
    const b = at(name);
    if (!b) return;
    const m = new Mesh(geometry, mat);
    m.castShadow = true;
    m.matrixAutoUpdate = false;
    m.matrix.copy(b.inverse.clone().multiply(placed));
    m.matrix.decompose(m.position, m.quaternion, m.scale);
    b.bone.add(m);
    out.push(m);
  };
  const ski = s.length ? skiGeometry(s) : null, pole = s.pole ? poleGeometry(s.pole) : null;
  for (const k of ['l', 'r'] as const) {
    const ball = rest(`ball_${k}`);
    if (!ball) continue;
    // (Its sole on the ground under the ball of the foot as it stands at rest, the ball a little above it.)
    if (ski) hang(s.on === 'toes' ? `ball_${k}` : `foot_${k}`, ski, skiMaterial(), new Matrix4().makeTranslation(ball.x, ball.y - 0.015 - SKI_THICK, ball.z));
    const hand = rest(`hand_${k}`);
    if (pole && hand) {
      // Through the fist, which is a little beyond the wrist along the hand and under it, the palm being down as the arm rests level.
      const fist = hand.clone().add(new Vector3((k === 'l' ? 1 : -1) * 0.085, -0.02, 0));
      hang(`hand_${k}`, pole, material(0x2a2d33, 0.6), new Matrix4().compose(fist, new Quaternion(), new Vector3(1, 1, 1)));
    }
  }
  return out;
}

/** Takes gear off again. (Its geometry is let go of; the few materials are shared, and kept.) */
export function takeOff(pieces: Object3D[]): void {
  for (const p of pieces) { p.removeFromParent(); (p as Mesh).geometry?.dispose(); }
}
