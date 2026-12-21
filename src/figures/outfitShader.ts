import { Color, DoubleSide } from 'three';
import { MeshPhysicalNodeMaterial } from 'three/webgpu';
import * as TSL from 'three/tsl';

/**
 * Woven wool, leather and frost-dusted garments for the hero skier and rider (analogous to `horseCoat.ts`): replaces the flat
 * vertex-coloured cloth on desktop with a fine cross-woven fabric relief, soft cloth sheen, subtle leather sheen on dark boots and
 * straps, light snow dusting near the boot soles, and a gentle wind ripple on the hanging cloak driven by skiing speed.
 *
 * Read in rest pose (`positionGeometry`) so the weave stays fixed to the cloth as the skeleton bends.
 */
// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;
const {
  abs, clamp, cross, dFdx, dFdy, dot, faceDirection, float, fwidth, length, mix, mx_noise_float, normalViewGeometry, normalWorld, normalize, positionGeometry, positionLocal, positionView, select, sign,
  sin, smoothstep, time, uniform, vec3, vec4, vertexColor,
} = TSL as N;

/** Shared rider speed (0 standing, ~1 cruising, ~2 fast tuck) and dynamic snow dusting (`0..1`) for cloak, horse coat, and hair. */
export const heroWindUniforms: { uSpeed: { value: number }; uSnowDust: { value: number }; uSwing: { value: number } } = {
  uSpeed: uniform(0) as N,
  uSnowDust: uniform(0) as N,
  /** How hard it is coming round (-1 to 1, to the left positive), late and past it: what hangs loose swings out the other way. */
  uSwing: uniform(0) as N,
};

export function outfitClothMaterial(o: { cloak?: boolean } = {}): MeshPhysicalNodeMaterial {
  // (`vertexColors` omitted because `colorNode` reads `vertexColor()` directly so boot frost is not tinted dark.)
  const m = new MeshPhysicalNodeMaterial({ color: new Color(1, 1, 1), roughness: 0.86, metalness: 0, side: DoubleSide });
  const p: N = positionGeometry;
  const coarse: N = length(fwidth(p)).toVar();
  const fineSeen: N = float(1).sub(smoothstep(0.18, 0.52, coarse.mul(140))).toVar();
  const midSeen: N = float(1).sub(smoothstep(0.18, 0.52, coarse.mul(36))).toVar();

  // Woven wool crosshatch along x/y/z in rest space, plus broader fabric slub and crease variation.
  const warp: N = sin(p.x.mul(220).add(p.z.mul(140))).mul(0.5);
  const weft: N = sin(p.y.mul(240)).mul(0.5);
  const weave: N = warp.mul(weft).mul(fineSeen).toVar();
  const slub: N = mx_noise_float(p.mul(28).add(3.7)).mul(midSeen).toVar();
  const broad: N = mx_noise_float(p.mul(6.2).add(11.4)).toVar();

  // Boot/cuff frost plus dynamic snow dusting settling on upward-facing shoulders, hood, mantle, and cloak during powder & snowfall.
  const frostNoise: N = mx_noise_float(p.mul(18).add(7.1)).mul(0.5).add(0.5);
  // (The boots' fine as rime, thickest at the sole: in patches a hand across, half of them white and half bare, they were a cow's hide.)
  const bootRime: N = mx_noise_float(p.mul(130).add(7.1)).mul(0.3).add(mx_noise_float(p.mul(34).add(2.3)).mul(0.2)).add(0.6).clamp(0, 1);
  const bootFrost: N = o.cloak ? float(0) : smoothstep(0.2, 0.0, p.y).mul(bootRime).mul(0.3);
  const shoulderDust: N = smoothstep(0.38, 0.78, normalWorld.y).mul(smoothstep(0.32, 0.74, frostNoise)).mul((heroWindUniforms.uSnowDust as N).mul(0.68));
  const frost: N = clamp(bootFrost.add(shoulderDust), 0, 0.78).toVar();

  // Leather parts (dark warm-brown boots, gloves, bracers, belt) require both low luminance and warm brown cast so dark wool stays matt.
  const vc: N = vertexColor().rgb;
  const lum: N = dot(vc, vec3(0.3, 0.55, 0.15));
  const warmBrown: N = smoothstep(0.98, 1.22, vc.r.div(vc.b.max(0.01)));
  const leather: N = o.cloak ? float(0) : smoothstep(0.16, 0.055, lum).mul(warmBrown).toVar();

  // Folds, as wool hangs in them: creases a hand apart running down the cloth and gathered slantwise, sharp in their hollows and round
  // between; none in leather. Their hollows are a little darker.
  const foldSeen: N = float(1).sub(smoothstep(0.2, 0.6, coarse.mul(12))).toVar();
  const slant: N = mx_noise_float(vec3(p.x.mul(11), p.y.mul(4.2).add(p.x.mul(5)), p.z.mul(11)).add(5.3));
  const gather: N = mx_noise_float(vec3(p.x.mul(6), p.y.mul(17).add(p.z.mul(7)), p.z.mul(6)).add(9.1));
  const folds: N = abs(slant).oneMinus().mul(0.65).add(abs(gather).oneMinus().mul(0.35)).sub(0.75).mul(foldSeen).mul(float(1).sub(leather)).toVar();

  const shade: N = vec3(1).sub(smoothstep(0.02, 0.24, folds).mul(0.2)).add(weave.mul(0.1)).add(slub.mul(0.08)).add(broad.mul(0.07));
  m.colorNode = vec4(mix(vc.mul(shade), vec3(0.89, 0.92, 0.97), frost), 1);
  m.roughnessNode = mix(mix(float(0.88), float(0.48), leather).sub(slub.mul(0.06)), float(0.68), frost);
  m.sheenNode = mix(mix(vc, vec3(0.22, 0.2, 0.18), 0.35), vec3(0.03), leather);
  m.sheenRoughnessNode = float(0.62);

  // Micro-bump from the weave and fabric slub.
  const rise: N = weave.mul(0.0009).add(slub.mul(0.0014)).sub(folds.mul(o.cloak ? 0.022 : 0.013));
  const dx: N = dFdx(positionView), dy: N = dFdy(positionView), nv: N = normalViewGeometry.mul(faceDirection);
  const r1: N = cross(dy, nv), r2: N = cross(nv, dx), det: N = dot(dx, r1);
  const grad: N = sign(det).mul(dFdx(rise).mul(r1).add(dFdy(rise).mul(r2)));
  m.normalNode = select(abs(det).greaterThan(1e-10), normalize(abs(det).max(1e-12).mul(nv).sub(grad)), nv);

  if (o.cloak) {
    // Gentle wind ripple on the hanging lower edge of the cloak (`z < -0.1` behind the spine), stronger at speed.
    const hang: N = smoothstep(1.32, 0.82, p.y).mul(smoothstep(-0.08, -0.18, p.z));
    const spd: N = (heroWindUniforms.uSpeed as N).clamp(0, 2.2);
    const wave: N = sin(time.mul(spd.mul(7).add(4.5)).sub(p.y.mul(14)).add(p.x.mul(9))).mul(0.65)
      .add(sin(time.mul(spd.mul(11).add(7.2)).sub(p.y.mul(22)).sub(p.x.mul(13))).mul(0.35));
    const amp: N = hang.mul(spd.mul(0.022).add(0.004));
    m.positionNode = positionLocal.add(vec3(wave.mul(amp).mul(0.4).sub(hang.mul(heroWindUniforms.uSwing as N).mul(0.13)), hang.mul(spd).mul(0.03), wave.mul(amp).sub(hang.mul(spd).mul(0.07))));
  }
  return m;
}
