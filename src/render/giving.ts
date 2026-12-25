/**
 * Trees that give way (asked: "when skiing in short / not thick trees, or thin branches, they should give way with animation"): a few of
 * them at a time bent aside where someone goes through, and springing back. How far each is bent is reckoned elsewhere
 * (`game/slopeGive.ts`; `native/src/hm_give.c`); here is what that does to every point of a tree, the same for its bark and its leaves,
 * so that they go together. Number for number as `giveWay` in the native shaders (`terrain.metal`, `hlsl/hm_common.hlsli`).
 */
import { Vector4 } from 'three/webgpu';
import { clamp, cos, dot, exp, float, Fn, If, Loop, max, positionPrevious, sin, smoothstep, uniform, uniformArray, vec3 } from 'three/tsl';

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;
/** How many are bent at once. */
export const GIVING = 8;
/**
 * A whole tree: `a`, its foot and how far out it reaches; `b`, how far it leans, radians, along x and z, and how tall it is. Or a few
 * boughs of a stout one: `a`, where they are pushed and, less than nothing, how far about that; `b`, by how much, metres, and its foot.
 */
export const givingAt = { a: Array.from({ length: GIVING }, () => new Vector4()), b: Array.from({ length: GIVING }, () => new Vector4()) };
export const givingCount = uniform(0) as unknown as { value: number };
/** What goes through the shrubs: where, and how much of it is there. */
export const givingThrough = uniform(new Vector4(0, -1e5, 0, 0)) as unknown as { value: Vector4 };
const A: N = uniformArray(givingAt.a, 'vec4'), B: N = uniformArray(givingAt.b, 'vec4');

/** A point of a tree (`shrub`, of one knee high), and how far it is moved; asked within an `Fn`. Said to have been there before as well, or the picture's blur would take it for motion. */
export const giveWay = (p: N, shrub = false): N => (Fn as N)(() => {
  const by: N = (vec3(0) as N).toVar();
  if (shrub) {
    const t: N = givingThrough, off: N = p.xz.sub(t.xz), l: N = max(off.length(), 0.05), k: N = smoothstep(1.2, 0.25, l).mul(t.w).mul(smoothstep(2, 1, p.y.sub(t.y).abs()));
    by.assign(vec3(off.x.div(l).mul(k).mul(0.45), k.mul(-0.3), off.y.div(l).mul(k).mul(0.45)));
  } else If((givingCount as N).greaterThan(0), () => {
    (Loop as N)(GIVING, ({ i }: { i: N }) => {
      const a: N = A.element(i).toVar(), b: N = B.element(i).toVar(), off: N = p.xz.sub(a.xz).toVar();
      If(float(i).lessThan(givingCount as N).and(dot(off, off).lessThan(100)), () => {
        If(a.w.greaterThan(0), () => {
          // (Bent most by its foot, and from there up little more: it is pushed over by the shins, not blown.)
          const h: N = max(p.y.sub(a.y), 0).toVar(), lean: N = max(b.xy.length(), 1e-4), angle: N = lean.mul(clamp(h.div(0.6), 0, 1)).mul(clamp(h.div(b.z), 0, 1).mul(0.25).add(0.75)), its: N = smoothstep(a.w, a.w.mul(1.35), off.length()).oneMinus().mul(h);
          by.addAssign(vec3(b.x.div(lean).mul(sin(angle)), cos(angle).sub(1), b.y.div(lean).mul(sin(angle))).mul(its));
        }).Else(() => {
          const q: N = vec3(off.x, p.y.sub(a.y).mul(0.7), off.y), near: N = exp(dot(q, q).div(a.w.mul(a.w)).negate()).mul(smoothstep(0.2, 0.9, p.xz.sub(b.zw).length()));
          by.addAssign(vec3(b.x, b.xy.length().mul(-0.35), b.y).mul(near));
        });
      });
    });
  });
  (positionPrevious as N).addAssign(by);
  return by;
})();
