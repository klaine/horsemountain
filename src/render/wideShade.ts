/**
 * What the sun's wide shadow picture leaves out. The sun's shadows are drawn twice: finely close about the eye, and over three hundred metres
 * in one picture whose every point is some twenty centimetres across (the two of `csm` in `game/slope.ts`). All that casts a shadow was drawn
 * whole into both, and in a stand of pines on the Ahr's hills that was six and a half of a frame's nine million triangles, nine in ten of the
 * limbs' too thin for that picture to show. So into the wide one goes only what comes first in a mesh, its stoutest; into the fine one, all.
 * (`?fineshade=1`: all into both, as it was, to compare.)
 */
import { type BufferGeometry, type Camera, type InstancedMesh, type Mesh, type OrthographicCamera } from 'three/webgpu';

/** How wide a shadow picture is to be, in metres, for the thin to be left out of it. */
const WIDE = 120;
const ALL = typeof location !== 'undefined' && new URLSearchParams(location.search).get('fineshade') === '1';
const isWide = (c: Camera) => !ALL && (c as OrthographicCamera).right - (c as OrthographicCamera).left > WIDE;

/** Into the wide picture only the first `points` of a shape, as they are drawn. */
export function firstPoints(mesh: Mesh, points: number): void {
  let cut = false;
  mesh.onBeforeShadow = (_r, _o, _c, shadow) => { if (isWide(shadow)) { cut = true; mesh.geometry.setDrawRange(0, points); } };
  mesh.onAfterShadow = () => { if (cut) { cut = false; mesh.geometry.setDrawRange(0, Infinity); } };
}

/** Into the wide picture only the first `share` of what a mesh is many of. */
export function firstOfMany(mesh: InstancedMesh, share: number): void {
  let all = -1;
  mesh.onBeforeShadow = (_r, _o, _c, shadow) => { if (isWide(shadow)) { all = mesh.count; mesh.count = Math.ceil(all * share); } };
  mesh.onAfterShadow = () => { if (all >= 0) { mesh.count = all; all = -1; } };
}

/** A shape's triangles put in order, those at least `least` metres across first, each lot as it was; how many points those are. */
export function stoutFirst(geometry: BufferGeometry, least: number): number {
  const index = geometry.getIndex()!.array as Uint32Array, p = geometry.getAttribute('position').array as Float32Array, was = index.slice(), thin: number[] = [];
  let n = 0;
  for (let i = 0; i < was.length; i += 3) {
    const a = was[i] * 3, b = was[i + 1] * 3, c = was[i + 2] * 3;
    const ux = p[b] - p[a], uy = p[b + 1] - p[a + 1], uz = p[b + 2] - p[a + 2], vx = p[c] - p[a], vy = p[c + 1] - p[a + 1], vz = p[c + 2] - p[a + 2];
    const long = Math.max(ux * ux + uy * uy + uz * uz, vx * vx + vy * vy + vz * vz, (ux - vx) ** 2 + (uy - vy) ** 2 + (uz - vz) ** 2);
    // (How far across it is, its longest side taken as its length: twice its area over that.)
    const area2 = (uy * vz - uz * vy) ** 2 + (uz * vx - ux * vz) ** 2 + (ux * vy - uy * vx) ** 2;
    if (area2 >= least * least * long) { index[n++] = was[i]; index[n++] = was[i + 1]; index[n++] = was[i + 2]; } else thin.push(i);
  }
  let k = n;
  for (const i of thin) { index[k++] = was[i]; index[k++] = was[i + 1]; index[k++] = was[i + 2]; }
  return n;
}
