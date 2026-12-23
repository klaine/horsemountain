/**
 * What is too small to be seen from where the eye is, not drawn: the pieces of a finish, of a cave's mouth and camp, of the village. From
 * the top of a run on the resort six finishes at three kilometres, six camps and the village's stalls had been some four hundred of a
 * picture's twelve hundred draw calls, none of them a point of the picture across.
 *
 * It is by its layers that a piece is left out, not by `visible`, which is others' to set (whoever is indoors, a stair opened).
 */
import { InstancedMesh, Material, Matrix4, Mesh, Vector3, type Object3D } from 'three';

/** How many times its own breadth off a thing is last drawn, seen as widely as one rides (`WIDE`): about a point of the picture there. */
const TIMES = 800, WIDE = Math.tan((60 * Math.PI) / 360);
/** How far the eye goes before they are looked over again, metres. */
const MOVED = 6;

interface Small { of: Mesh; centre: Vector3; /** How broad it is, metres; as far as it is seen, if that is given (`userData.seenTo`). */ broad: number; to: number }

export class Smalls {
  private readonly all: Small[] = [];
  private readonly last = new Vector3(Infinity, 0, 0);
  private wide = 0;
  /** Those under `roots`, but not under any of `but`, which look to themselves. Their places are taken as they stand when looked over. */
  constructor(roots: Object3D[], but: ReadonlySet<Object3D> = new Set()) {
    const take = (o: Object3D) => {
      if (but.has(o)) return;
      const m = o as Mesh;
      // (Not what glows or is smoke: a torch is seen in the dark from far further than its breadth says. Nor what is many in one, whose own sizes may change.)
      if (m.isMesh && !(m as unknown as InstancedMesh).isInstancedMesh && !(m as unknown as { isSkinnedMesh?: boolean }).isSkinnedMesh && ![m.material].flat().some((a: Material) => a.transparent)) {
        if (!m.geometry.boundingSphere) m.geometry.computeBoundingSphere();
        const s = m.geometry.boundingSphere!;
        if (Number.isFinite(s.radius)) this.all.push({ of: m, centre: s.center.clone(), broad: 2 * s.radius, to: Number(m.userData.seenTo) || 0 });
      }
      for (const c of o.children) take(c);
    };
    for (const r of roots) take(r);
  }
  /** Looked over, the eye having gone far enough (in the scene's own coordinates), or seeing more widely or more narrowly (`fov`, degrees up and down). */
  update(eye: Vector3, fov: number): void {
    const wide = Math.tan((fov * Math.PI) / 360);
    if (this.last.distanceToSquared(eye) < MOVED * MOVED && Math.abs(wide - this.wide) < 0.1 * this.wide) return;
    this.last.copy(eye); this.wide = wide;
    const nearer = Math.min(1, wide / WIDE);
    for (const s of this.all) {
      const e = (s.of.matrixWorld as Matrix4).elements, at = P.copy(s.centre).applyMatrix4(s.of.matrixWorld), size = Math.hypot(e[0], e[1], e[2]);
      const to = s.to || s.broad * size * TIMES;
      // (Once more drawn a little nearer than it was let go of, that it may not come and go.)
      const off = at.distanceTo(eye) * nearer, on = s.of.layers.mask !== 0;
      if (on ? off > to * 1.05 : off < to) s.of.layers.mask = on ? 0 : 1;
    }
  }
  /** How many are left out just now, and of how many. */
  get told(): { out: number; of: number } { return { out: this.all.filter((s) => s.of.layers.mask === 0).length, of: this.all.length }; }
}
const P = new Vector3();
