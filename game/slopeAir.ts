/**
 * What is in the air over a run (asked: "find ways to make the content and the world better", "find and implement ways to improve
 * graphics and visual fidelity"): the air had been empty, the sky a picture behind the land, and nothing in it said how fast it was
 * gone through, nor that anything lived on the mountain but what came up the run.
 *
 * Ice in the air, as there is on a clear cold day: fine crystals hanging and drifting on the wind all about the eye, each flashing
 * as it turns its face to the sun, dim otherwise; seen against the sky and the shadows, lost against sunlit snow, as they are. They
 * stand in the world, not on the picture, so that riding, they stream past, the nearer the faster, which is most of what tells the
 * speed of a thing going through clear air. Kept about the eye by wrapping round a box of air that goes with it (one that leaves it
 * on one side comes in on the other), and all of it worked out as it is drawn, from one number each: nothing is moved here from
 * frame to frame but where the eye is and how far the wind has carried them.
 *
 * And birds, ravens wheeling over the run: a few, each round and round over its own place beside the piste, some tens of metres up,
 * banked into its turn, its wings beating slowly. Dark shapes against the sky and the far snow, drawn as one.
 */
import { AdditiveBlending, BufferAttribute, BufferGeometry, DoubleSide, Group, InstancedBufferAttribute, InstancedMesh, Matrix4, PlaneGeometry, Vector3 } from 'three';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import { attribute, float, fract, length, positionLocal, pow, sin, smoothstep, time, uniform, uv, vec3 } from 'three/tsl';
import type { Rng } from '../src/core/rng';

/** The ice in the air: the box of it kept about the eye (metres across and high), how large a crystal is, and how the wind carries them (metres a second; they sink a little). */
export const ICE = { box: [38, 20, 38], size: 0.035, wind: [1.6, -0.35, 0.7] };

/** The birds: how broad across the wings, how far up and how wide they wheel, and how fast they fly (metres a second). */
export const BIRD = { span: 1.9, up: [26, 58], round: [16, 38], speed: [7, 10] };

type N = any; // eslint-disable-line @typescript-eslint/no-explicit-any

export class Air {
  readonly group = new Group();
  private readonly ice: InstancedMesh;
  private readonly uEye = uniform(new Vector3());
  private readonly uRight = uniform(new Vector3(1, 0, 0));
  private readonly uUp = uniform(new Vector3(0, 1, 0));
  private readonly uDrift = uniform(new Vector3());
  private readonly uShown = uniform(1);
  private readonly birds: InstancedMesh;
  private flights: { at: Vector3; round: number; speed: number; phase: number; way: number; bob: number }[] = [];
  private t = 0;

  /** `crystals`, how many hang in the box of air about the eye; `most`, how many birds there may be. */
  constructor(private readonly rng: Rng, crystals: number, most = 12) {
    this.group.name = 'air';
    // The ice: each crystal a small square turned to the eye, set in the box by its three numbers, carried by the wind and wrapped
    // round the eye; brighter than the snow for the moment it flashes.
    const shape = new PlaneGeometry(1, 1), seeds = new Float32Array(crystals * 4), r = rng.fork('ice');
    for (let i = 0; i < seeds.length; i++) seeds[i] = r.next();
    shape.setAttribute('aSeed', new InstancedBufferAttribute(seeds, 4));
    const paint = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false, blending: AdditiveBlending });
    const seed: N = attribute('aSeed', 'vec4'), box: N = vec3(...ICE.box);
    const rel: N = fract(seed.xyz.add(this.uDrift.sub(this.uEye).div(box)).add(0.5)).sub(0.5);
    const corner: N = positionLocal.xy.mul(float(ICE.size).mul(seed.w.mul(0.9).add(0.55)));
    paint.positionNode = rel.mul(box).add(this.uEye).add((this.uRight as N).mul(corner.x)).add((this.uUp as N).mul(corner.y));
    // (Faded out toward the faces of the box, so that none is seen to come or go as it wraps round; and close to the eye, where one
    // would be a blot across the picture.)
    const edge: N = smoothstep(0.5, 0.36, length(rel)), near: N = smoothstep(0.03, 0.09, length(rel));
    const flash: N = pow(sin(time.mul(seed.w.mul(5).add(4)).add(seed.x.mul(61))).mul(0.5).add(0.5), 14);
    paint.colorNode = vec3(1, 0.97, 0.9).mul(flash.mul(7).add(0.22));
    paint.opacityNode = smoothstep(0.5, 0.1, length(uv().sub(0.5))).mul(edge).mul(near).mul(this.uShown);
    this.ice = new InstancedMesh(shape, paint, crystals);
    this.ice.frustumCulled = false;
    this.ice.name = 'ice in the air';

    // The birds: a body and two wings in one flat shape, the wings' tips beaten up and down as it is drawn.
    const bird = new BufferGeometry(), h = BIRD.span / 2;
    bird.setAttribute('position', new BufferAttribute(new Float32Array([
      0, 0, 0.42, -0.09, 0, -0.1, 0.09, 0, -0.1, // (the body, its head forward)
      0, 0, -0.1, -0.12, 0, -0.5, 0.12, 0, -0.5, // (the tail)
      -0.06, 0, 0.2, -h, 0, -0.02, -0.06, 0, -0.16, -h, 0, -0.02, -h * 0.72, 0, -0.3, -0.06, 0, -0.16, // (the left wing, swept back)
      0.06, 0, 0.2, 0.06, 0, -0.16, h, 0, -0.02, h, 0, -0.02, 0.06, 0, -0.16, h * 0.72, 0, -0.3, // (the right)
    ]), 3));
    const beat = new Float32Array(most);
    for (let i = 0; i < most; i++) beat[i] = rng.fork(`bird ${i}`).range(0, 6.28);
    bird.setAttribute('aBeat', new InstancedBufferAttribute(beat, 1));
    const dark = new MeshBasicNodeMaterial({ side: DoubleSide });
    dark.colorNode = vec3(0.035, 0.035, 0.045);
    // (A wing's tip lifted and dropped the further out it is: gliding most of the time, a few beats now and then.)
    // (How far out along the wing, by the shape's own measure: where the shape's points are asked for here they have been set in the
    // world already, each bird's place and turn given them.)
    const out: N = attribute('position', 'vec3').x.abs().div(h), beats: N = sin(time.mul(7.5).add(attribute('aBeat', 'float'))), now: N = smoothstep(0.1, 0.6, sin(time.mul(0.55).add(attribute('aBeat', 'float').mul(3))));
    dark.positionNode = positionLocal.add(vec3(0, out.mul(out).mul(beats.mul(now).mul(0.34).add(0.1)).mul(h), 0));
    this.birds = new InstancedMesh(bird, dark, most);
    this.birds.count = 0;
    this.birds.frustumCulled = false;
    this.birds.name = 'birds';
    this.group.add(this.ice, this.birds);
  }

  /**
   * The birds set wheeling over a run: one about each of `places` (points beside its piste, on the snow), as many as there are (and no
   * more than were made).
   */
  roost(places: Vector3[]): void {
    this.flights = places.slice(0, this.birds.instanceMatrix.count).map((p, i) => {
      const r = this.rng.fork(`flight ${i} ${p.x.toFixed(0)} ${p.z.toFixed(0)}`);
      return { at: p.clone().setY(p.y + r.range(BIRD.up[0], BIRD.up[1])), round: r.range(BIRD.round[0], BIRD.round[1]), speed: r.range(BIRD.speed[0], BIRD.speed[1]), phase: r.range(0, 6.28), way: r.chance(0.5) ? 1 : -1, bob: r.range(0.5, 1.5) };
    });
    this.birds.count = this.flights.length;
  }

  /**
   * A step on by `dt` seconds: the ice carried on by the wind and kept about the eye at `eye`, turned to it (`right` and `up`, the
   * eye's own); the birds flown on round. `shown`, whether any of it is to be seen (not under the mountain).
   */
  step(dt: number, eye: Vector3, right: Vector3, up: Vector3, shown: boolean): void {
    this.group.visible = shown;
    if (!shown) return;
    this.t += dt;
    this.uEye.value.copy(eye); this.uRight.value.copy(right); this.uUp.value.copy(up);
    this.uDrift.value.set(ICE.wind[0] * this.t, ICE.wind[1] * this.t, ICE.wind[2] * this.t);
    const m = new Matrix4(), x = new Vector3(), y = new Vector3(), z = new Vector3(), p = new Vector3();
    this.flights.forEach((f, i) => {
      const a = f.phase + (f.way * f.speed * this.t) / f.round;
      p.set(f.at.x + Math.cos(a) * f.round, f.at.y + 2.5 * Math.sin(this.t * 0.31 * f.bob + f.phase), f.at.z + Math.sin(a) * f.round);
      // (Its head the way it flies round, banked into the turn as a bird that wheels is.)
      z.set(-Math.sin(a) * f.way, 0, Math.cos(a) * f.way);
      y.set(-Math.cos(a) * 0.42, 1, -Math.sin(a) * 0.42).normalize();
      x.crossVectors(y, z).normalize();
      y.crossVectors(z, x);
      this.birds.setMatrixAt(i, m.makeBasis(x, y, z).setPosition(p));
    });
    if (this.flights.length) this.birds.instanceMatrix.needsUpdate = true;
  }

  /** The ice shown so much (none, 0; all of it, 1): for a land or a view that wants less of it. */
  showIce(shown: number): void { this.uShown.value = shown; }
}
