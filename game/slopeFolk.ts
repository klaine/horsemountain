/**
 * The folk met at and in the dungeons (asked: "what new materials, decorations, ways to shape the spaces, npcs etc we need?" and then
 * "proceed autonomously to make these all dungeon improvements"): the hermit keeping the fire at a cave's camp, someone left captive
 * below, and the ghost of whoever the place was made for. Each a robed and hooded figure of a few simple shapes, as the props are
 * (`slopeProps.ts`), so that none needs a skeleton or clips of its own: a long robe turned on a lathe, its hood, the dark under it,
 * two hands out of the sleeves. One shape of all its parts, coloured by its vertices, for the caller to give a material that lights
 * it as where it stands is lit; posed sitting, standing or kneeling, and stirred a little as it breathes (`Folk.update`).
 */
import { type BufferGeometry, Color, Group, Mesh, type Material, Vector3 } from 'three';
import { buildFolkWasm } from '../src/procgen/wasm';

export type FolkPose = 'sit' | 'stand' | 'kneel';
/** What a figure wears: its robe's colour, its hood's (a shade of the robe's, unless given), its skin's. */
export interface FolkLook { robe: number; hood?: number; skin?: number }

/**
 * A figure's shape built via shared C11 -> WASM `hm_proc_build_folk`: identical hooded & robed body and head across Browser and Native.
 */
export function folkShapes(look: FolkLook, pose: FolkPose): { body: BufferGeometry; head: BufferGeometry; headAt: number } {
  const robeC = new Color(look.robe);
  const hoodC = look.hood !== undefined ? new Color(look.hood) : robeC.clone().multiplyScalar(0.8);
  const skinC = new Color(look.skin ?? 0xc8a088);
  const poseIdx: 0 | 1 | 2 = pose === 'sit' ? 1 : pose === 'kneel' ? 2 : 0;
  const seat = pose === 'sit' ? 0.45 : pose === 'kneel' ? 0.25 : 0;
  const tall = pose === 'stand' ? 1.42 : 0.72;
  const headAt = seat + tall + 0.02;
  const robeRgb: [number, number, number] = [robeC.r, robeC.g, robeC.b];
  const hoodRgb: [number, number, number] = [hoodC.r, hoodC.g, hoodC.b];
  const skinRgb: [number, number, number] = [skinC.r, skinC.g, skinC.b];
  return {
    body: buildFolkWasm(poseIdx, robeRgb, hoodRgb, skinRgb, 1),
    head: buildFolkWasm(poseIdx, robeRgb, hoodRgb, skinRgb, 2),
    headAt,
  };
}

/**
 * A figure made and posed, its parts in `group` (stood where it is wanted by the caller), drawn with `material` (vertex colours on);
 * its head turned to look at a point near it (`update`), and its body stirred by its breathing; a ghost bobbing in the air too.
 */
export class Folk {
  readonly group = new Group();
  private readonly head: Mesh;
  private readonly body: Mesh;
  /** Where a ghost was set, before it bobs: taken as it is first stirred. */
  private baseY: number | null = null;
  private look = 0;
  constructor(look: FolkLook, pose: FolkPose, material: Material, private readonly ghost = false) {
    const { body, head, headAt } = folkShapes(look, pose);
    this.body = new Mesh(body, material);
    this.head = new Mesh(head, material);
    this.head.position.y = headAt;
    this.body.castShadow = this.head.castShadow = !ghost;
    this.group.add(this.body, this.head);
  }
  /** The shapes' materials and shapes let go of. */
  dispose(): void { for (const m of [this.body, this.head]) m.geometry.dispose(); }
  /**
   * A moment on, at `seconds`: breathing; the head turned toward `toward` (in the group's parent's frame) while it is within six
   * metres, else back to before it.
   */
  update(dt: number, seconds: number, toward: Vector3 | null): void {
    const breath = Math.sin(seconds * 1.7);
    this.body.scale.set(1 + 0.012 * breath, 1 + 0.008 * breath, 1 + 0.012 * breath);
    let want = 0;
    if (toward) {
      const g = this.group, dx = toward.x - g.position.x, dz = toward.z - g.position.z;
      if (dx * dx + dz * dz < 36) want = Math.max(-1.1, Math.min(1.1, wrap(Math.atan2(dx, dz) - g.rotation.y)));
    }
    this.look += (want - this.look) * Math.min(1, dt * 3);
    this.head.rotation.y = this.look;
    this.head.rotation.x = 0.05 * Math.sin(seconds * 0.6);
    if (this.ghost) { this.baseY ??= this.group.position.y; this.group.position.y = this.baseY + this.hover + 0.12 * Math.sin(seconds * 1.3); }
  }
  /** How high a ghost floats over where it was set. */
  hover = 0;
}
const wrap = (a: number) => Math.atan2(Math.sin(a), Math.cos(a));
