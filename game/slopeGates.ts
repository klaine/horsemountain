/**
 * Gates down the piste (asked: "find and implement gameplay improvements"): between its kickers a run was ridden straight, with nothing
 * on its snow to steer for; so, as a race course is set, pairs of poles stand across it in the stretches the kickers leave free, each
 * pair a gate to be ridden through, red and blue in turn, set to one side of the line and then the other so that taking them all is a
 * string of turns that still comes onto each kicker. Each has a flag on either pole, turned up the run to be seen coming down, and a
 * line of its colour dyed on the snow between them, as a course's are, which is what is seen of it from far up the run.
 *
 * Nothing is run into: a pole is clipped as a racer clips one, and a gate missed costs nothing but what it was worth. The page says
 * what is ridden through (`cross`), counts them, and pays for them (`slope.ts`); here they are laid, drawn and marked as they are taken:
 * gold once ridden through, grey once missed.
 *
 * Drawn as three shapes for the whole course (the poles, the flags, the dye), each gate a row in them, so that a course of thirty
 * gates is three draws and not a hundred and fifty.
 */
import { BoxGeometry, Color, CylinderGeometry, DoubleSide, Group, InstancedMesh, Matrix4, MeshStandardMaterial, PlaneGeometry, Vector3 } from 'three';
import { MeshStandardNodeMaterial } from 'three/webgpu';
import { dot, float, floor, fract, mix, positionLocal, positionWorld, sin, smoothstep, time, uv, vec2, vec3, vec4 } from 'three/tsl';
import type { Land } from './slopeLand';
import { snowGlints, snowLit } from '../src/render/siteMaterial';

/**
 * A gate's measures: how far apart its poles stand and how tall they are; how far outside a pole a skier still counts as through it
 * (clipping it); what one is worth, how much more each is worth for every gate taken before it without a miss, and the most; and what
 * a run is worth on which every gate was taken.
 */
export const GATE = { wide: 6.5, tall: 2.05, clip: 0.45, points: 50, more: 10, most: 150, sweep: 1000 };

/** Where a gate stands: so far down the way, its middle so far to the left of the way's line. */
export interface GateSpot { s: number; left: number }

/** A gate still to come, ridden through, missed, or taken away (where an arena has the snow). */
export type GateState = 'ahead' | 'passed' | 'missed' | 'away';

const INK: Record<GateState, number> = { ahead: 0, passed: 0xffc233, missed: 0x7d8490, away: 0 }, RED = 0xd8262c, BLUE = 0x1d63d8;

export class Gates {
  readonly group = new Group();
  readonly gates: { s: number; left: number; state: GateState }[];
  private readonly poles: InstancedMesh;
  private readonly flags: InstancedMesh;
  private readonly dye: InstancedMesh;
  private readonly placed: Matrix4[] = [];
  private readonly disposables: { dispose(): void }[] = [];

  /** The gates at `spots` down `way`, standing on the snow as `height` has it; in the scene's own coordinates, as the land's group is. */
  constructor(way: Pick<Land, 'at'>, height: (x: number, z: number) => number, spots: GateSpot[]) {
    this.group.name = 'gates';
    this.gates = spots.map((g) => ({ ...g, state: 'ahead' as GateState }));
    const n = Math.max(1, spots.length);
    const pole = new CylinderGeometry(0.035, 0.04, GATE.tall, 6).translate(0, GATE.tall / 2, 0);
    // Subdivided flag banner fluttering gently in the mountain wind from the pole outward.
    const flag = new BoxGeometry(0.78, 0.5, 0.02, 4, 2, 1).translate(0.43, GATE.tall - 0.3, 0);
    const line = new PlaneGeometry(1, 1).rotateX(-Math.PI / 2);
    const poleMat = new MeshStandardMaterial({ color: 0xffffff, roughness: 0.58 });
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    type N = any;
    const cloth = new MeshStandardNodeMaterial({ color: 0xffffff, roughness: 0.78, side: DoubleSide });
    const flagOut: N = smoothstep(0.06, 0.78, positionLocal.x);
    const flagWave: N = sin((time as N).mul(6.5).sub(positionLocal.x.mul(7)).add(positionWorld.z.mul(0.7))).mul(0.042).mul(flagOut);
    cloth.positionNode = positionLocal.add(vec3(float(0), flagWave.mul(0.22), flagWave));
    // Feathered sprayed-dye line soaked into snow with mottled edges and snow glints matching the kickers' sprayed lip dye.
    const dyed = new MeshStandardNodeMaterial({ color: 0xffffff, roughness: 0.68, metalness: 0, transparent: true, side: DoubleSide, polygonOffset: true, polygonOffsetFactor: -3, polygonOffsetUnits: -3, depthWrite: false });
    const duv: N = uv(), sprayN: N = fract(sin(dot(floor(positionWorld.xz.mul(18)), vec2(12.9898, 78.233))).mul(43758.5453));
    const spraySoft: N = sin(positionWorld.x.mul(6.7).add(positionWorld.z.mul(4.9))).mul(0.14).add(sin(positionWorld.x.mul(17.3).sub(positionWorld.z.mul(13.1))).mul(0.08));
    const edgeV: N = smoothstep(0.0, 0.3, duv.y.add(spraySoft)).mul(smoothstep(1.0, 0.7, duv.y.sub(spraySoft)));
    const edgeU: N = smoothstep(0.0, 0.05, duv.x).mul(smoothstep(1.0, 0.95, duv.x));
    dyed.opacityNode = edgeV.mul(edgeU).mul(sprayN.mul(0.2).add(0.56));
    snowLit(dyed, { snowSss: float(0.75), glint: snowGlints(float(0.22)), gleam: float(0.42) });
    this.poles = new InstancedMesh(pole, poleMat, n * 2);
    this.flags = new InstancedMesh(flag, cloth, n * 2);
    this.dye = new InstancedMesh(line, dyed, n);
    this.disposables.push(pole, flag, line, poleMat, cloth, dyed);
    for (const m of [this.poles, this.flags, this.dye]) { m.frustumCulled = false; m.count = spots.length; }
    this.poles.count = this.flags.count = spots.length * 2;
    this.poles.castShadow = this.flags.castShadow = true;
    this.dye.receiveShadow = true;

    const m = new Matrix4(), X = new Vector3(), Y = new Vector3(), Z = new Vector3();
    spots.forEach((g, i) => {
      const ends = [-1, 1].map((side) => { const p = way.at(g.s, g.left + (side * GATE.wide) / 2); return new Vector3(p.x, height(p.x, p.z), p.z); });
      ends.forEach((p, k) => {
        // (Each pole upright, turned so that its flag points at the other: the flag's breadth lies along the pole's own +x.)
        const to = ends[1 - k].clone().sub(p).setY(0).normalize();
        m.makeRotationY(Math.atan2(-to.z, to.x)).setPosition(p);
        this.poles.setMatrixAt(i * 2 + k, m);
        this.flags.setMatrixAt(i * 2 + k, m);
        this.placed[i * 2 + k] = m.clone();
      });
      // (The dye from pole to pole, lying as the snow lies there: across from one pole's foot to the other's, and down the run as the
      // snow falls a little above and below the line.)
      const above = way.at(g.s - 0.6, g.left), below = way.at(g.s + 0.6, g.left);
      X.copy(ends[1]).sub(ends[0]);
      Z.set(below.x - above.x, height(below.x, below.z) - height(above.x, above.z), below.z - above.z).normalize();
      Y.crossVectors(Z, X).normalize();
      if (Y.y < 0) Y.negate();
      Z.crossVectors(X.clone().normalize(), Y).multiplyScalar(0.5);
      m.makeBasis(X, Y, Z).setPosition(ends[0].clone().add(ends[1]).multiplyScalar(0.5).addScaledVector(Y, 0.04));
      this.dye.setMatrixAt(i, m);
    });
    this.group.add(this.dye, this.poles, this.flags);
    this.paint();
  }

  private readonly scratchColor = new Color();
  private readonly zeroMatrix = new Matrix4().makeScale(0, 0, 0);
  /** Each gate drawn as it stands: in its own colour (red and blue in turn), gold once ridden through, grey once missed; not at all, taken away. */
  private paint(): void {
    const c = this.scratchColor, none = this.zeroMatrix;
    this.gates.forEach((g, i) => {
      c.setHex(g.state === 'ahead' || g.state === 'away' ? (i % 2 ? BLUE : RED) : INK[g.state]);
      for (const k of [0, 1]) {
        this.poles.setColorAt(i * 2 + k, c); this.flags.setColorAt(i * 2 + k, c);
        this.poles.setMatrixAt(i * 2 + k, g.state === 'away' ? none : this.placed[i * 2 + k]);
        this.flags.setMatrixAt(i * 2 + k, g.state === 'away' ? none : this.placed[i * 2 + k]);
      }
      this.dye.setColorAt(i, c);
    });
    for (const m of [this.poles, this.flags, this.dye]) { m.instanceMatrix.needsUpdate = true; if (m.instanceColor) m.instanceColor.needsUpdate = true; }
    // (The dye of a gate taken away is left under the pipe's snow, where it is not seen; its poles and flags are what would stand through it.)
  }

  /**
   * The gates whose lines were crossed going down the way from `s0` to `s1`, `left` of its line: each ridden through, or missed. One
   * missed before may be taken on a second pass; one ridden through stays so.
   */
  cross(s0: number, s1: number, left: number): { i: number; passed: boolean }[] {
    const out: { i: number; passed: boolean }[] = [];
    this.gates.forEach((g, i) => {
      if (g.state === 'passed' || g.state === 'away' || !(s0 < g.s && s1 >= g.s)) return;
      const passed = Math.abs(left - g.left) <= GATE.wide / 2 + GATE.clip;
      g.state = passed ? 'passed' : 'missed';
      out.push({ i, passed });
    });
    if (out.length) this.paint();
    return out;
  }

  /** Every gate still to come again, as a run begins; none between `clear[0]` and `clear[1]` down the way, where something else has the snow. */
  reset(clear?: [number, number]): void {
    for (const g of this.gates) g.state = clear && g.s > clear[0] && g.s < clear[1] ? 'away' : 'ahead';
    this.paint();
  }

  /** The gates between `from` and `to` down the way taken away (an arena laid over them), those not yet come to. */
  takeAway(from: number, to: number): void {
    let any = false;
    for (const g of this.gates) if (g.state === 'ahead' && g.s > from && g.s < to) { g.state = 'away'; any = true; }
    if (any) this.paint();
  }

  /** How many have been ridden through, and how many missed. */
  count(): { passed: number; missed: number } {
    const of = (s: GateState) => this.gates.filter((g) => g.state === s).length;
    return { passed: of('passed'), missed: of('missed') };
  }

  dispose(): void {
    this.group.removeFromParent();
    for (const m of [this.poles, this.flags, this.dye]) m.dispose();
    for (const d of this.disposables) d.dispose();
  }
}
