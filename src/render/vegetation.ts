import {
  CanvasTexture, DoubleSide, InstancedBufferAttribute, InstancedInterleavedBuffer, InstancedMesh, InterleavedBufferAttribute,
  Material, NoColorSpace, PlaneGeometry, BufferGeometry, Float32BufferAttribute, SRGBColorSpace, StaticDrawUsage, Texture, Vector2, Vector3,
  DataTexture, NearestFilter, RGBAFormat, UnsignedByteType,
} from 'three';
import { MeshStandardNodeMaterial, PhysicalLightingModel } from 'three/webgpu';
import * as TSL from 'three/tsl';
import { giveWay } from './giving';
import { firstOfMany } from './wideShade';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import { Rng } from '../core/rng';
import { CardSet } from './scene';

/**
 * Drawing what grows. Each kind of card has one small painted texture and one material; every
 * card of that kind in the scene is drawn together. The paint is pale and takes its colour from
 * the card, so one texture serves spring green, dry yellow and blossom alike.
 */

// (The pieces of shader program used below, taken untyped: see the note in `siteMaterial.ts`.)
// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;
const { Fn, abs, attribute, cameraPosition, clamp, cos, diffuseColor, distance, dot, faceDirection, float, floor, fwidth, length, max, min, mix, normalFlat, normalMap, normalView, normalViewGeometry, normalize, positionLocal, positionViewDirection, positionWorld, pow, sin, smoothstep, texture: tex, transformNormalToView, uniform, uv, vec2, vec3, vec4 } = TSL as N;

/**
 * `uGrassTall` multiplies how tall grass stands, and `uGrassVary` (0 to 1) makes it more unequal: at 0 it is as it was planted, at 1 some
 * tufts stand near twice as tall and others are cropped to a third, in drifts some metres across and tuft by tuft within them.
 */
export const vegetationUniforms: { uTime: { value: number }; uWind: { value: number }; uGrassTall: { value: number }; uGrassVary: { value: number } } = { uTime: uniform(0), uWind: uniform(1), uGrassTall: uniform(1), uGrassVary: uniform(0) };

/**
 * How light falls on a leaf. Light comes through a leaf as well as off it: seen against the sun
 * a crown glows, and its shaded side is not black. (The light used here has already been
 * through the shadow map, so leaves in shade stay dark.) And leaves and blades are matt: left
 * alone, every card would mirror the sky at a glancing angle, and a meadow seen from head
 * height is all glancing angles; it turns pale and blue.
 */
class LeafLighting extends (PhysicalLightingModel as N) {
  constructor(private readonly through: number, private readonly gleam = 0.2, private readonly snowPillow?: N) {
    super();
  }

  direct(data: N, builder: N): void {
    super.direct(data, builder);
    const against = dot(positionViewDirection.negate(), data.lightDirection).clamp().pow(3);
    const behind = dot(normalView, data.lightDirection).negate().clamp();
    const pillow: N = this.snowPillow ?? float(0);
    // Bare needles transmit warm yellow-green light; snow pillows suppress green transmission and take crisp cool-blue snow SSS instead.
    data.reflectedLight.directDiffuse.addAssign(
      data.lightColor.mul(diffuseColor.rgb).mul(vec3(1.2, 1.25, 0.55)).mul(against.mul(0.9).add(behind.mul(0.22))).mul(float(1).sub(pillow)).mul(this.through / Math.PI),
    );
    if (this.snowPillow) {
      const ndotl = dot(normalView, data.lightDirection);
      const ndotv = dot(normalView, positionViewDirection).clamp();
      const wrap = ndotl.add(0.24).div(1.24).sub(ndotl.max(0)).max(0);
      const lift = vec3(0.89, 0.92, 0.97).sub(diffuseColor.rgb).max(0).mul(ndotl.max(0)).mul(0.65 / Math.PI);
      const coolWrap = vec3(0.68, 0.84, 1.0).mul(wrap).mul(0.24 / Math.PI);
      const sheen = vec3(0.95, 0.98, 1.0).mul(float(1).sub(ndotv).pow(3.2)).mul(ndotl.max(0)).mul(0.2 / Math.PI);
      data.reflectedLight.directDiffuse.addAssign(data.lightColor.mul(lift.add(coolWrap).add(sheen)).mul(pillow));
    }
  }

  indirect(builder: N): void {
    super.indirect(builder);
    const reflected = builder.context.reflectedLight;
    if (this.snowPillow) {
      // Keep snow-draped conifer boughs bright cool-white in shadow rather than flat grey-green.
      const boost = vec3(0.89, 0.92, 0.97).div(diffuseColor.rgb.max(0.22)).clamp(1, 2.1);
      reflected.indirectDiffuse.mulAssign(mix(vec3(1), boost, this.snowPillow.mul(0.62)));
      reflected.directSpecular.mulAssign(mix(float(this.gleam), float(0.48), this.snowPillow));
    } else {
      reflected.directSpecular.mulAssign(this.gleam);
    }
    reflected.indirectSpecular.assign(vec3(0));
  }
}

/** Synthesize a tangent-space relief normal map from a painted foliage canvas's alpha/luminance heightfield. */
function reliefFromCanvas(src: HTMLCanvasElement, strength = 2.6): CanvasTexture {
  const w = src.width, h = src.height;
  const sctx = src.getContext('2d')!, px = sctx.getImageData(0, 0, w, h).data;
  const [rc, rctx] = canvasOf(w);
  const out = rctx.createImageData(w, h), d = out.data;
  const lum = (x: number, y: number) => {
    const cx = Math.max(0, Math.min(w - 1, x)), cy = Math.max(0, Math.min(h - 1, y));
    const k = (cy * w + cx) * 4;
    return (px[k] / 255) * (px[k + 3] / 255);
  };
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const gx = (lum(x + 1, y) - lum(x - 1, y)) * strength;
    const gy = (lum(x, y + 1) - lum(x, y - 1)) * strength;
    const len = Math.hypot(gx, gy, 1);
    const k = (y * w + x) * 4;
    d[k] = Math.round(((-gx / len) * 0.5 + 0.5) * 255);
    d[k + 1] = Math.round(((gy / len) * 0.5 + 0.5) * 255);
    d[k + 2] = Math.round(((1 / len) * 0.5 + 0.5) * 255);
    d[k + 3] = 255;
  }
  rctx.putImageData(out, 0, 0);
  const t = new CanvasTexture(rc);
  t.colorSpace = NoColorSpace;
  t.anisotropy = 4;
  return t;
}

function canvasOf(size: number): [HTMLCanvasElement, CanvasRenderingContext2D] {
  const c = document.createElement('canvas');
  c.width = c.height = size;
  return [c, c.getContext('2d')!];
}

const grey = (v: number, a = 1) => `rgba(${Math.round(v * 255)},${Math.round(v * 255)},${Math.round(v * 255)},${a})`;

/** Whether a kind of card is a whole tree with no leaves on it. */
const bareWhole = (kind: CardSet['kind']): boolean => kind === 'birch' || kind === 'oak';

/** Paints the texture for one kind of card. Light and dark only: colour comes from the card. */
export function paintCards(kind: CardSet['kind'], seed = 1): Texture {
  // Leaves are looked at closely and are worth four times the paint; conifer boughs (`needle`, `pine`) at 512 px with relief normals.
  const size = kind === 'leaf' ? 1024 : kind === 'pine' || kind === 'needle' || kind === 'twig' ? 512 : 256;
  const [canvas, ctx] = canvasOf(size);
  const rng = new Rng(`cards/${kind}/${seed}`);
  ctx.clearRect(0, 0, size, size);
  ctx.lineCap = 'round';
  if (kind === 'grass') {
    // Blades from the foot of the card, leaning and tapering, lighter towards the tip.
    for (let k = 0; k < 70; k++) {
      const x0 = rng.range(0.08, 0.92) * size, h = Math.pow(rng.next(), 0.6) * 0.95 * size, lean = rng.range(-0.22, 0.22) * size;
      const tone = rng.range(0.55, 1.0);
      const steps = 7;
      for (let s = 0; s < steps; s++) {
        const f0 = s / steps, f1 = (s + 1) / steps;
        ctx.strokeStyle = grey(tone * (0.55 + 0.45 * f1));
        ctx.lineWidth = Math.max(1, (1 - f0) * rng.range(3.5, 6.5));
        ctx.beginPath();
        ctx.moveTo(x0 + lean * f0 * f0, size - h * f0);
        ctx.lineTo(x0 + lean * f1 * f1, size - h * f1);
        ctx.stroke();
      }
    }
  } else if (kind === 'flower') {
    for (let k = 0; k < 9; k++) {
      const x0 = rng.range(0.15, 0.85) * size, h = rng.range(0.45, 0.92) * size, lean = rng.range(-0.1, 0.1) * size;
      // The stem is drawn very dark, so that the card's colour barely shows on it.
      ctx.strokeStyle = grey(0.16);
      ctx.lineWidth = 2.5;
      ctx.beginPath();
      ctx.moveTo(x0, size);
      ctx.quadraticCurveTo(x0, size - h * 0.5, x0 + lean, size - h);
      ctx.stroke();
      const r = rng.range(7, 12);
      for (let p = 0; p < 5; p++) {
        const a = (p / 5) * Math.PI * 2 + k;
        ctx.fillStyle = grey(rng.range(0.85, 1));
        ctx.beginPath();
        ctx.ellipse(x0 + lean + Math.cos(a) * r * 0.7, size - h + Math.sin(a) * r * 0.7, r * 0.62, r * 0.4, a, 0, Math.PI * 2);
        ctx.fill();
      }
    }
  } else if (kind === 'fern') {
    // Fronds arching out from the foot of the card, each a midrib with leaflets down both sides.
    for (let k = 0; k < 7; k++) {
      const lean = (k / 6 - 0.5) * 1.9 + rng.range(-0.12, 0.12), reach = rng.range(0.62, 0.95) * size, tone = rng.range(0.6, 1.0);
      let x = size / 2, y = size - 2, dir = -Math.PI / 2 + lean * 0.55;
      const steps = 22;
      for (let s = 0; s < steps; s++) {
        const f = s / steps, nx = x + Math.cos(dir) * (reach / steps), ny = y + Math.sin(dir) * (reach / steps);
        ctx.strokeStyle = grey(tone * 0.55);
        ctx.lineWidth = 2.2 * (1 - f) + 0.6;
        ctx.beginPath(); ctx.moveTo(x, y); ctx.lineTo(nx, ny); ctx.stroke();
        // Leaflets: longest a third of the way up, dwindling to the tip.
        const len = size * 0.085 * Math.sin(Math.min(1, f * 1.5 + 0.12) * Math.PI) * (1.15 - f * 0.5) + 2;
        for (const side of [-1, 1]) {
          ctx.strokeStyle = grey(tone * rng.range(0.75, 1.0));
          ctx.lineWidth = 3.2 * (1 - f * 0.6);
          ctx.beginPath();
          ctx.moveTo(nx, ny);
          ctx.lineTo(nx + Math.cos(dir + side * 1.25) * len, ny + Math.sin(dir + side * 1.25) * len);
          ctx.stroke();
        }
        x = nx; y = ny;
        dir += lean * 0.055;
      }
    }
  } else if (kind === 'herb') {
    // Tall stems with leaves low down and a flat head of small flowers at the top of each.
    for (let k = 0; k < 6; k++) {
      const x0 = rng.range(0.2, 0.8) * size, h = rng.range(0.6, 0.96) * size, lean = rng.range(-0.12, 0.12) * size;
      ctx.strokeStyle = grey(0.3);
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(x0, size);
      ctx.quadraticCurveTo(x0, size - h * 0.5, x0 + lean, size - h);
      ctx.stroke();
      for (let l = 0; l < 5; l++) {
        const f = rng.range(0.08, 0.6), side = l % 2 ? 1 : -1, len = rng.range(16, 30) * (1 - f * 0.7);
        ctx.fillStyle = grey(rng.range(0.4, 0.6));
        ctx.beginPath();
        ctx.ellipse(x0 + lean * f * f + side * len * 0.5, size - h * f - len * 0.15, len * 0.55, len * 0.2, -side * 0.5, 0, Math.PI * 2);
        ctx.fill();
      }
      const spread = rng.range(16, 26);
      for (let d = 0; d < 26; d++) {
        const a = rng.range(Math.PI, Math.PI * 2), r = Math.sqrt(rng.next()) * spread;
        ctx.fillStyle = grey(rng.range(0.85, 1));
        ctx.beginPath();
        ctx.arc(x0 + lean + Math.cos(a) * r, size - h + Math.sin(a) * r * 0.45 + 3, rng.range(2.2, 3.6), 0, Math.PI * 2);
        ctx.fill();
      }
    }
  } else if (kind === 'reed') {
    // Reeds: tall narrow blades from the foot of the card to its top, arching a little at the
    // tip, and among them stems that carry a dark head of seed.
    for (let k = 0; k < 46; k++) {
      const x0 = rng.range(0.1, 0.9) * size, h = rng.range(0.55, 0.98) * size, lean = rng.range(-0.16, 0.16) * size, tone = rng.range(0.5, 1.0);
      const steps = 10, wide = rng.range(2.6, 4.6);
      for (let s = 0; s < steps; s++) {
        const f0 = s / steps, f1 = (s + 1) / steps;
        ctx.strokeStyle = grey(tone * (0.5 + 0.5 * f1));
        ctx.lineWidth = Math.max(1, (1 - f0 * 0.85) * wide);
        ctx.beginPath();
        ctx.moveTo(x0 + lean * f0 * f0 * f0, size - h * f0);
        ctx.lineTo(x0 + lean * f1 * f1 * f1, size - h * f1);
        ctx.stroke();
      }
    }
    for (let k = 0; k < 7; k++) {
      const x0 = rng.range(0.15, 0.85) * size, h = rng.range(0.7, 0.95) * size, lean = rng.range(-0.05, 0.05) * size;
      ctx.strokeStyle = grey(0.5);
      ctx.lineWidth = 2;
      ctx.beginPath(); ctx.moveTo(x0, size); ctx.lineTo(x0 + lean, size - h); ctx.stroke();
      // (The head brown, painted warm so that the green each reed is tinted with leaves it a chocolate brown, and lighter on one side
      // than the other, as a round thing is. Painted dark grey, it came out a flat black cut-out against the water.)
      const hx = x0 + lean, hy = size - h + size * 0.02, hw = size * 0.014;
      const round = ctx.createLinearGradient(hx - hw, 0, hx + hw, 0);
      round.addColorStop(0, 'rgb(190,118,86)');
      round.addColorStop(0.45, 'rgb(158,92,66)');
      round.addColorStop(1, 'rgb(84,48,36)');
      ctx.fillStyle = round;
      ctx.beginPath();
      ctx.ellipse(hx, hy, hw, size * 0.055, lean * 0.01, 0, Math.PI * 2);
      ctx.fill();
    }
  } else if (kind === 'leaf') {
    // A spray: a twig across the card with lesser twigs off it, and on them leaves that can be
    // told apart. Each leaf is painted twice. Once as it looks: a pointed blade, darker at its
    // foot and lighter at its tip, one half a little darker than the other, with a pale midrib
    // and side veins, and a cast of its own (yellower for a young leaf, bluer for an old one).
    // And once as it lies: no leaf on a twig lies in the plane of the twig. Each is tipped its
    // own way, folded a little along its midrib, and droops from foot to tip; that is written
    // into a second picture as the way each point of the leaf faces, and the material lights
    // the leaf by it. A spray painted flat and lit flat is a paper cut-out, however it is drawn.
    const [reliefCanvas, lie] = canvasOf(size);
    lie.fillStyle = 'rgb(128,128,255)';
    lie.fillRect(0, 0, size, size);
    const cast = (tone: number, warm: number, a = 1) => {
      const c = (v: number) => Math.round(Math.min(1, Math.max(0, v)) * 255);
      return `rgba(${c(tone * (1 + 0.16 * warm))},${c(tone)},${c(tone * (1 - 0.3 * warm))},${a})`;
    };
    // (A picture's rows run downward and a card's upward, so the upward lean is written reversed.)
    const facing = (nx: number, ny: number) => {
      const l = Math.hypot(nx, ny, 1);
      return `rgb(${Math.round((nx / l) * 127.5 + 127.5)},${Math.round((-ny / l) * 127.5 + 127.5)},${Math.round((1 / l) * 127.5 + 127.5)})`;
    };
    const leaf = (x: number, y: number, turn: number, len: number, tone: number) => {
      const wide = len * rng.range(0.34, 0.46), c = Math.cos(turn), s = Math.sin(turn);
      const at = (u: number, v: number): [number, number] => [x + c * u * len - s * v * wide, y + s * u * len + c * v * wide];
      const warm = rng.range(-0.7, 1), tipX = rng.range(-0.55, 0.55), tipY = rng.range(-0.55, 0.55), droop = rng.range(0.15, 0.6), fold = rng.range(0.25, 0.6);
      const shade = tone * 0.86;
      for (const half of [-1, 1]) {
        const blade = (to: CanvasRenderingContext2D) => {
          to.beginPath();
          to.moveTo(...at(0, 0));
          to.bezierCurveTo(...at(0.25, half * 1.1), ...at(0.7, half * 0.8), ...at(1, 0));
          to.closePath();
          to.fill();
        };
        const k = half < 0 ? 0.82 : 1;
        const look = ctx.createLinearGradient(...at(0, 0), ...at(1, 0));
        look.addColorStop(0, cast(shade * k * 0.7, warm - 0.2));
        look.addColorStop(0.55, cast(shade * k, warm));
        look.addColorStop(1, cast(shade * k * 1.12, warm + 0.25));
        ctx.fillStyle = look;
        blade(ctx);
        // This half leans in towards the midrib (a leaf is a shallow trough), and the whole leaf leans back at its foot and forward at its tip.
        const px = -s * half, py = c * half;
        const lean = lie.createLinearGradient(...at(0, 0), ...at(1, 0));
        lean.addColorStop(0, facing(tipX - px * fold - c * droop, tipY - py * fold - s * droop));
        lean.addColorStop(1, facing(tipX - px * fold + c * droop, tipY - py * fold + s * droop));
        lie.fillStyle = lean;
        blade(lie);
        // Side veins, from the midrib out towards the edge and forward.
        ctx.strokeStyle = cast(shade * 1.16, warm + 0.3, 0.45);
        ctx.lineWidth = Math.max(1, size / 700);
        for (let v = 0; v < 4; v++) {
          const u = 0.16 + v * 0.19;
          ctx.beginPath(); ctx.moveTo(...at(u, 0)); ctx.lineTo(...at(u + 0.16, half * 0.62 * (1 - u * 0.75))); ctx.stroke();
        }
      }
      ctx.strokeStyle = cast(shade * 1.22, warm + 0.4, 0.85);
      ctx.lineWidth = Math.max(1, size / 340);
      ctx.beginPath(); ctx.moveTo(...at(0, 0)); ctx.lineTo(...at(0.95, 0)); ctx.stroke();
    };
    const twig = (x0: number, y0: number, dir: number, reach: number, width: number, depth: number) => {
      const steps = Math.max(3, Math.round(reach / (size * 0.05)));
      let x = x0, y = y0, d = dir;
      for (let k = 0; k < steps; k++) {
        const f = k / steps, nx = x + Math.cos(d) * (reach / steps), ny = y + Math.sin(d) * (reach / steps);
        // (Brown against the leaves' green, as far as paint that is multiplied by the card's green can be.)
        ctx.strokeStyle = cast(0.34, 2.2);
        ctx.lineWidth = width * (1 - 0.7 * f);
        ctx.beginPath(); ctx.moveTo(x, y); ctx.lineTo(nx, ny); ctx.stroke();
        x = nx; y = ny;
        d += rng.range(-0.22, 0.22);
        if (depth > 0 && k > 0 && k % 2 === 0) twig(x, y, d + (k % 4 ? 1 : -1) * rng.range(0.6, 1.0), reach * rng.range(0.35, 0.5) * (1 - f * 0.4), width * 0.6, depth - 1);
        // Leaves stand off the twig to either side, turned a little forward, and one at the end.
        for (const side of [-1, 1]) if (rng.chance(0.85)) leaf(x, y, d + side * rng.range(0.5, 1.1), size * rng.range(0.085, 0.125), rng.range(0.5, 1.0));
      }
      leaf(x, y, d, size * rng.range(0.09, 0.13), rng.range(0.6, 1.0));
    };
    for (let k = 0; k < 5; k++) {
      const a = (k / 5) * Math.PI * 2 + rng.range(-0.3, 0.3);
      twig(size / 2, size / 2, a, size * rng.range(0.3, 0.42), size * 0.012, 1);
    }
    const relief = new CanvasTexture(reliefCanvas);
    relief.colorSpace = NoColorSpace;
    relief.anisotropy = 4;
    const texture = new CanvasTexture(canvas);
    texture.colorSpace = SRGBColorSpace;
    texture.anisotropy = 4;
    // (It goes with the picture, for whoever makes a material of it.)
    texture.userData.relief = relief;
    // And one leaf by itself, lying along its picture, for leaves that are made one by one (see `sprigClump`).
    {
      const w = 256, h = 128, c1 = document.createElement('canvas');
      c1.width = w; c1.height = h;
      const one = c1.getContext('2d')!;
      const at = (u: number, v: number): [number, number] => [6 + u * (w - 12), h / 2 + v * (h / 2 - 5)];
      for (const half of [-1, 1]) {
        const look = one.createLinearGradient(...at(0, 0), ...at(1, 0));
        const k = half < 0 ? 0.84 : 1;
        look.addColorStop(0, cast(0.86 * k * 0.72, -0.1));
        look.addColorStop(0.55, cast(0.86 * k, 0.1));
        look.addColorStop(1, cast(0.86 * k * 1.12, 0.35));
        one.fillStyle = look;
        one.beginPath();
        one.moveTo(...at(0, 0));
        one.bezierCurveTo(...at(0.25, half * 1.1), ...at(0.7, half * 0.8), ...at(1, 0));
        one.closePath();
        one.fill();
        one.strokeStyle = cast(1, 0.4, 0.5);
        one.lineWidth = 1.5;
        for (let v = 0; v < 5; v++) {
          const u = 0.14 + v * 0.16;
          one.beginPath(); one.moveTo(...at(u, 0)); one.lineTo(...at(u + 0.15, half * 0.62 * (1 - u * 0.75))); one.stroke();
        }
      }
      one.strokeStyle = cast(1, 0.5, 0.9);
      one.lineWidth = 2.5;
      one.beginPath(); one.moveTo(...at(0, 0)); one.lineTo(...at(0.96, 0)); one.stroke();
      // (A plain patch in the corner, for twigs, which have no picture of their own.)
      one.fillStyle = 'rgb(255,255,255)';
      one.fillRect(0, 0, 14, 14);
      const single = new CanvasTexture(c1);
      single.colorSpace = SRGBColorSpace;
      single.anisotropy = 4;
      texture.userData.single = single;
    }
    return texture;
  } else if (kind === 'needle') {
    // A conifer bough seen from above: a stem up the card with side shoots, all bristling with
    // needles, broad at the foot of the card (the trunk end is at the top).
    const sc = size / 256;
    const shoot = (x0: number, y0: number, x1: number, y1: number, width: number) => {
      ctx.strokeStyle = grey(0.28);
      ctx.lineWidth = 2 * sc;
      ctx.beginPath(); ctx.moveTo(x0, y0); ctx.lineTo(x1, y1); ctx.stroke();
      const n = Math.round(Math.hypot(x1 - x0, y1 - y0) / (3.2 * sc));
      const nx = -(y1 - y0), ny = x1 - x0, nl = Math.hypot(nx, ny) || 1;
      for (let k = 0; k < n; k++) {
        const f = k / n, x = x0 + (x1 - x0) * f, y = y0 + (y1 - y0) * f;
        for (const side of [-1, 1]) {
          ctx.strokeStyle = grey(rng.range(0.45, 1.0));
          ctx.lineWidth = rng.range(1.6, 2.6) * sc;
          const l = width * sc * rng.range(0.7, 1.1);
          ctx.beginPath();
          ctx.moveTo(x, y);
          ctx.lineTo(x + (nx / nl) * side * l + (x1 - x0) * 0.06, y + (ny / nl) * side * l + (y1 - y0) * 0.06);
          ctx.stroke();
        }
      }
    };
    shoot(size / 2, 6 * sc, size / 2, size - 8 * sc, 15);
    for (let k = 0; k < 9; k++) {
      const f = 0.12 + 0.8 * (k / 9), y = 6 * sc + (size - 14 * sc) * f, reach = (0.16 + 0.3 * f) * size;
      for (const side of [-1, 1]) shoot(size / 2, y, size / 2 + side * reach * rng.range(0.8, 1.05), y + reach * rng.range(0.45, 0.75), 12);
    }
    // And one shoot by itself, lying along its picture: a twig with needles standing off it all the way along, leaning forward, the
    // newest at its tip the palest. Boughs that are made shoot by shoot wear it (see `boughSprig`).
    const w = 256, h = 64, c1 = document.createElement('canvas');
    c1.width = w; c1.height = h;
    const one = c1.getContext('2d')!;
    one.lineCap = 'round';
    one.strokeStyle = grey(0.26);
    one.lineWidth = 3;
    one.beginPath(); one.moveTo(3, h / 2); one.lineTo(w - 12, h / 2); one.stroke();
    for (let x = 4; x < w - 8; x += 2.2) {
      const f = x / w;
      for (const side of [-1, 1]) {
        one.strokeStyle = grey(rng.range(0.42, 0.9) * (0.8 + 0.3 * f));
        one.lineWidth = rng.range(1.5, 2.4);
        const l = (h / 2 - 3) * rng.range(0.6, 1) * (1 - 0.45 * Math.pow(f, 3));
        one.beginPath(); one.moveTo(x, h / 2); one.lineTo(x + l * rng.range(0.25, 0.6), h / 2 + side * l); one.stroke();
      }
    }
    const single = new CanvasTexture(c1);
    single.colorSpace = SRGBColorSpace;
    single.anisotropy = 4;
    const texture = new CanvasTexture(canvas);
    texture.colorSpace = SRGBColorSpace;
    texture.anisotropy = 4;
    texture.userData.single = single;
    texture.userData.relief = reliefFromCanvas(canvas, 2.8);
    return texture;
  } else if (kind === 'pine') {
    // A pine's brush of needles, seen from the side: long needles fanning out from the end of a twig at the foot of the card, most of
    // them forward and some out to the sides, dark where they leave the twig and pale at their tips, and the twig itself below them.
    ctx.strokeStyle = grey(0.24);
    ctx.lineWidth = size * 0.022;
    ctx.beginPath(); ctx.moveTo(size / 2, size); ctx.lineTo(size / 2, size * 0.8); ctx.stroke();
    for (let k = 0; k < 170; k++) {
      const spread = (rng.next() - 0.5) * 2, a = spread * Math.abs(spread) * 1.25 + rng.range(-0.12, 0.12);
      const from = size * (0.99 - 0.2 * rng.next()), len = size * rng.range(0.5, 0.86) * (1 - 0.3 * Math.abs(spread)), tone = rng.range(0.5, 1), wide = rng.range(2.6, 4.4) * (size / 512);
      const droop = rng.range(-0.12, 0.2) * (a < 0 ? -1 : 1);
      const steps = 5;
      for (let st = 0; st < steps; st++) {
        const f0 = st / steps, f1 = (st + 1) / steps, at = (f: number): [number, number] => [size / 2 + Math.sin(a + droop * f) * len * f, from - Math.cos(a + droop * f) * len * f];
        ctx.strokeStyle = grey(tone * (0.42 + 0.58 * f1));
        ctx.lineWidth = Math.max(1, wide * (1 - 0.6 * f0));
        ctx.beginPath(); ctx.moveTo(...at(f0)); ctx.lineTo(...at(f1)); ctx.stroke();
      }
    }
    const texture = new CanvasTexture(canvas);
    texture.colorSpace = SRGBColorSpace;
    texture.anisotropy = 4;
    texture.userData.relief = reliefFromCanvas(canvas, 2.4);
    return texture;
  } else if (kind === 'fir') {
    // A whole winter fir, as one stands across a valley: whorl under whorl of boughs, each bough drooping from the trunk and turned up
    // a little at its tip, no two of a length, with the dark of the tree between them, its needles hanging ragged under it and snow
    // lying along its back in lumps. (Thirteen even tiers, each a smooth pillow of snow on a smooth skirt, were a stack of paper cones.)
    ctx.fillStyle = grey(0.2);
    ctx.fillRect(size * 0.488, size * 0.1, size * 0.024, size * 0.9);
    ctx.lineCap = 'round';
    const WHORLS = 24, lean = rng.range(-0.012, 0.012) * size, px = size / 512;
    // (The body of it, seen dark between the boughs: narrower than they reach.)
    ctx.fillStyle = grey(0.27);
    ctx.beginPath(); ctx.moveTo(size / 2 + lean, size * 0.06);
    ctx.lineTo(size * 0.5 + size * 0.2, size * 0.9); ctx.lineTo(size * 0.5 - size * 0.2, size * 0.9); ctx.fill();
    for (let k = 0; k < WHORLS; k++) {
      const f = k / (WHORLS - 1), y0 = size * (0.035 + 0.83 * Math.pow(f, 0.94)), reach = size * (0.018 + 0.37 * Math.pow(f, 0.8));
      const boughs = 3 + Math.round(5 * f);
      for (let b = 0; b < boughs; b++) {
        // (How far round the trunk it points: out to one side, or towards the eye and so short.)
        const round = ((b + rng.next()) / boughs) * 2 - 1, long = reach * rng.range(0.68, 1.12) * (rng.next() < 0.1 ? 0.55 : 1);
        const x1 = Math.sign(round) * Math.sin(Math.abs(round) * 1.5) * long, sag = long * rng.range(0.24, 0.42) + (1 - Math.abs(round)) * size * 0.022, y = y0 + rng.range(-0.008, 0.008) * size;
        const cx = size / 2 + lean * (1 - f), at = (t: number): [number, number] => [cx + x1 * t, y + sag * (1.55 * t - 0.55 * t * t * t)];
        const steps = Math.max(5, Math.round((Math.abs(x1) + sag) / (5 * px))), dark = rng.range(0.3, 0.44) + 0.1 * (1 - f);
        for (let i = 0; i <= steps; i++) {
          const t = i / steps, [x, yy] = at(t), hang = (4 + 15 * Math.sin(Math.PI * Math.min(1, t * 0.8 + 0.16))) * px * (0.55 + 0.6 * f);
          for (let q = 0; q < 2; q++) {
            ctx.strokeStyle = grey(dark * rng.range(0.75, 1.2)); ctx.lineWidth = rng.range(1.6, 3.2) * px;
            ctx.beginPath(); ctx.moveTo(x, yy); ctx.lineTo(x + Math.sign(x1) * hang * rng.range(0.1, 0.6), yy + hang * rng.range(0.55, 1.15)); ctx.stroke();
          }
        }
        // (The snow on it: thick along its middle, lumped, broken here and there where it has slid, none on some boughs.)
        if (rng.next() < 0.14) continue;
        const from = rng.range(0.05, 0.3), to = rng.range(0.78, 1);
        for (let i = 0; i <= steps; i++) {
          const t = from + ((to - from) * i) / steps, [x, yy] = at(t), thick = (2.2 + 4.6 * Math.sin((Math.PI * i) / steps)) * px * (0.55 + 0.6 * f) * rng.range(0.6, 1.25);
          if (rng.next() < 0.13) continue;
          ctx.fillStyle = grey(rng.range(0.8, 1));
          ctx.beginPath(); ctx.ellipse(x, yy - thick * 0.45, thick * 1.35, thick * 0.78, Math.sign(x1) * 0.35, 0, Math.PI * 2); ctx.fill();
        }
      }
    }
  } else if (kind === 'twig' || bareWhole(kind)) {
    // Bare winter wood, in its own colours (the card's only setting one apart from another): a spray of a birch's twigs, forking from the
    // foot of the card and drooping at their ends; or a whole birch, as one stands across a valley, its pale stems and the brown haze of
    // its crown. Hoar frost and snow lie along the upper side of the wood. The strokes are thick for what they are, and the crown has a
    // body behind them: thinner, they were gone from a few metres off, as the picture is drawn smaller.
    const whole = bareWhole(kind), px = size / 512;
    const wood = (a: number) => { const t = rng.range(0.75, 1.2); return `rgba(${Math.round(134 * t)},${Math.round(108 * t)},${Math.round(90 * t)},${a})`; };
    const frost = () => { const t = Math.round(rng.range(196, 236)); return `rgb(${t - 6},${t},${Math.min(255, t + 9)})`; };
    const twig = (x: number, y: number, a: number, len: number, wide: number, level: number) => {
      const steps = 5;
      let px0 = x, py0 = y, dir = a;
      for (let k = 0; k < steps; k++) {
        const l = len / steps, x1 = px0 + Math.sin(dir) * l, y1 = py0 - Math.cos(dir) * l, w = Math.max(1.2 * px, wide * (1 - 0.6 * (k / steps)));
        ctx.strokeStyle = wood(1); ctx.lineWidth = w;
        ctx.beginPath(); ctx.moveTo(px0, py0); ctx.lineTo(x1, y1); ctx.stroke();
        if (rng.next() < 0.62) { ctx.strokeStyle = frost(); ctx.lineWidth = w * 0.62; ctx.beginPath(); ctx.moveTo(px0, py0 - w * 0.42); ctx.lineTo(x1, y1 - w * 0.42); ctx.stroke(); }
        if (level > 0) for (const side of [-1, 1]) if (rng.next() < 0.74) twig(x1, y1, dir + side * rng.range(0.35, 0.8), len * rng.range(0.36, 0.56), w * 0.66, level - 1);
        // (Drooping outward as it goes, as a birch's hang.)
        dir += Math.sign(dir || rng.range(-1, 1)) * rng.range(0, 0.16) + rng.range(-0.1, 0.1);
        px0 = x1; py0 = y1;
      }
    };
    if (kind === 'oak') {
      // An oak or a beech, the Ahr valley's: one trunk, bare a third of the way up, parting into heavy limbs that part again, and about
      // their ends the haze of a broad round crown, the sky through it. The trunk is dark, not a birch's white, frost only on its limbs.
      for (let k = 0; k < 230; k++) {
        const a = rng.range(0, Math.PI * 2), d = Math.pow(rng.next(), 0.42), x = 0.5 + 0.41 * d * Math.cos(a), y = 0.37 + 0.31 * d * Math.sin(a), out = Math.atan2(x - 0.5, 0.62 - y);
        if (Math.sin(x * 37 + y * 13) + Math.sin(y * 31 - x * 17) > 1) continue;
        const l = size * rng.range(0.025, 0.06), t = out + rng.range(-0.6, 0.6);
        ctx.strokeStyle = rng.next() < 0.3 ? frost() : wood(0.95); ctx.lineWidth = size * rng.range(0.004, 0.009);
        ctx.beginPath(); ctx.moveTo(size * x, size * y); ctx.lineTo(size * x + Math.sin(t) * l, size * y - Math.cos(t) * l); ctx.stroke();
      }
      const limb = (x: number, y: number, dir: number, len: number, wide: number, level: number) => {
        for (let k = 0; k < 4; k++) {
          const x1 = x + (Math.sin(dir) * len) / 4, y1 = y - (Math.cos(dir) * len) / 4, w = wide * (1 - 0.13 * k), t = rng.range(0.8, 1.05);
          ctx.strokeStyle = `rgb(${Math.round(104 * t)},${Math.round(94 * t)},${Math.round(86 * t)})`; ctx.lineWidth = size * w;
          ctx.beginPath(); ctx.moveTo(size * x, size * y); ctx.lineTo(size * x1, size * y1); ctx.stroke();
          if (level < 3 && Math.abs(dir) > 0.4) { ctx.strokeStyle = frost(); ctx.lineWidth = size * w * 0.4; ctx.beginPath(); ctx.moveTo(size * x, size * (y - w * 0.4)); ctx.lineTo(size * x1, size * (y1 - w * 0.4)); ctx.stroke(); }
          x = x1; y = y1; dir += rng.range(-0.16, 0.16);
          if (level > 0 && level < 3 && k > 0) limb(x, y, dir + (k % 2 ? 1 : -1) * rng.range(0.4, 0.75), len * rng.range(0.45, 0.65), w * 0.55, level - 1);
        }
        if (level === 3) for (const a of [-0.95, -0.42, 0.08, 0.5, 1]) limb(x, y, a + rng.range(-0.1, 0.1), rng.range(0.32, 0.4) * (1 - 0.12 * Math.abs(a)), wide * 0.5, 2);
      };
      limb(0.5, 1, 0, 0.36, 0.038, 3);
    } else if (whole) {
      // (Fanned out from the stems and broken by the sky between, a birch's crown being a broom and not a ball; small strokes, most
      // of them upright, a good part of them white.)
      for (let k = 0; k < 190; k++) {
        const up = Math.pow(rng.next(), 0.8), fan = (0.1 + 0.36 * Math.sin(Math.PI * Math.min(1, 0.18 + up * 0.78))) * (rng.next() + rng.next() - 1);
        if (Math.sin(fan * 34 + up * 11) + Math.sin(up * 23 - fan * 13) > 0.95) continue;
        const x = size * (0.5 + fan), y = size * (0.6 - 0.53 * up), l = size * rng.range(0.03, 0.075), a = fan * 1.9 + rng.range(-0.45, 0.45);
        ctx.strokeStyle = rng.next() < 0.42 ? frost() : wood(0.95); ctx.lineWidth = size * rng.range(0.005, 0.011);
        ctx.beginPath(); ctx.moveTo(x, y); ctx.lineTo(x + Math.sin(a) * l, y - Math.cos(a) * l); ctx.stroke();
      }
      for (const lean of [-0.17, 0.03, 0.19]) {
        const at = (t: number): [number, number] => [size * (0.5 + lean * Math.pow(t, 1.3) + 0.012 * Math.sin(t * 9 + lean * 20)), size * (1 - 0.84 * t)];
        for (let k = 0; k < 12; k++) {
          const f = k / 12, p = at(f), q = at(f + 1 / 12);
          ctx.strokeStyle = f > 0.6 ? wood(1) : `rgb(${200 - k * 5},${194 - k * 6},${186 - k * 6})`; ctx.lineWidth = size * (0.022 - 0.014 * f);
          ctx.beginPath(); ctx.moveTo(...p); ctx.lineTo(...q); ctx.stroke();
          if (k > 4) for (const side of [-1, 1]) if (rng.next() < 0.5) twig(p[0], p[1], side * rng.range(0.35, 0.95), size * rng.range(0.12, 0.24) * (1.1 - 0.5 * f), 3.6 * px, 1);
        }
      }
    } else for (const a of [-0.55, -0.18, 0.16, 0.52]) twig(size / 2, size * 0.99, a, size * rng.range(0.74, 0.92) * (1 - 0.2 * Math.abs(a)), 8.5 * px, 2);
  } else if (kind === 'tree') {
    // A whole broadleaved tree: a short trunk and a crown of rounded masses, lighter above.
    ctx.fillStyle = grey(0.28);
    ctx.fillRect(size * 0.475, size * 0.66, size * 0.05, size * 0.34);
    for (let k = 0; k < 46; k++) {
      const a = rng.range(0, Math.PI * 2), d = Math.sqrt(rng.next()), x = size * (0.5 + 0.34 * d * Math.cos(a)), y = size * (0.4 + 0.3 * d * Math.sin(a));
      ctx.fillStyle = grey(0.5 + 0.45 * (1 - y / (size * 0.72)) + rng.range(-0.08, 0.08));
      ctx.beginPath();
      ctx.ellipse(x, y, size * rng.range(0.07, 0.13), size * rng.range(0.06, 0.1), rng.range(0, 3), 0, Math.PI * 2);
      ctx.fill();
    }
  } else if (kind === 'thrift') {
    // Thrift: a low cushion of fine dark leaves, and over it round heads of flowers on bare stems.
    for (let k = 0; k < 60; k++) {
      const x0 = size * (0.5 + rng.range(-0.38, 0.38)), h = size * rng.range(0.12, 0.3), lean = rng.range(-0.15, 0.15) * size;
      ctx.strokeStyle = grey(rng.range(0.12, 0.2));
      ctx.lineWidth = rng.range(2, 3.5);
      ctx.beginPath(); ctx.moveTo(x0, size); ctx.lineTo(x0 + lean, size - h); ctx.stroke();
    }
    for (let k = 0; k < 11; k++) {
      const x0 = size * (0.5 + rng.range(-0.3, 0.3)), h = size * rng.range(0.45, 0.88), lean = rng.range(-0.12, 0.12) * size;
      ctx.strokeStyle = grey(0.22);
      ctx.lineWidth = 2;
      ctx.beginPath(); ctx.moveTo(x0, size); ctx.quadraticCurveTo(x0, size - h * 0.6, x0 + lean, size - h); ctx.stroke();
      const r = size * rng.range(0.045, 0.065);
      for (let d = 0; d < 24; d++) {
        const a = rng.range(0, Math.PI * 2), rr = Math.sqrt(rng.next()) * r;
        ctx.fillStyle = grey(rng.range(0.75, 1));
        ctx.beginPath(); ctx.arc(x0 + lean + Math.cos(a) * rr, size - h + Math.sin(a) * rr, rng.range(2.5, 4), 0, Math.PI * 2); ctx.fill();
      }
    }
  } else if (kind === 'marram') {
    // Marram: stiff blades rolled tight against the wind, arching over from a dense foot, pale at their tips.
    for (let k = 0; k < 64; k++) {
      const x0 = size * (0.5 + rng.range(-0.3, 0.3)), h = rng.range(0.55, 0.98) * size, lean = rng.range(-0.42, 0.42) * size;
      const steps = 9, wide = rng.range(2.2, 3.6), tone = rng.range(0.55, 1);
      for (let st = 0; st < steps; st++) {
        const f0 = st / steps, f1 = (st + 1) / steps;
        ctx.strokeStyle = grey(tone * (0.45 + 0.55 * f1));
        ctx.lineWidth = Math.max(1, (1 - f0 * 0.9) * wide);
        ctx.beginPath();
        ctx.moveTo(x0 + lean * f0 * f0, size - h * f0 + lean * 0.12 * f0 * f0 * f0 * Math.sign(lean) * Math.sign(lean));
        ctx.lineTo(x0 + lean * f1 * f1, size - h * f1 + Math.abs(lean) * 0.25 * f1 * f1 * f1);
        ctx.stroke();
      }
    }
  } else if (kind === 'bloom') {
    // Blossom without stems, crowded over a rounded mound: the flowers of gorse, laid over its spines.
    for (let k = 0; k < 340; k++) {
      const a = rng.range(Math.PI * 1.05, Math.PI * 1.95), d = Math.pow(rng.next(), 0.45);
      const cx = size / 2 + Math.cos(a) * d * size * 0.44, cy = size * 0.98 + Math.sin(a) * d * size * 0.86;
      ctx.fillStyle = grey(rng.range(0.7, 1));
      ctx.beginPath(); ctx.ellipse(cx, cy, rng.range(2.5, 4.2), rng.range(2, 3.4), rng.range(0, 3), 0, Math.PI * 2); ctx.fill();
    }
  } else if (kind === 'gorse') {
    // Gorse: a dense rounded mass of spines on green shoots, darker within, bristling at its edge.
    for (let k = 0; k < 520; k++) {
      const a = rng.range(Math.PI * 1.02, Math.PI * 1.98), d = Math.pow(rng.next(), 0.6);
      const cx = size / 2 + Math.cos(a) * d * size * 0.46, cy = size * 0.98 + Math.sin(a) * d * size * 0.9;
      const len = rng.range(5, 13), dir = a + rng.range(-0.6, 0.6);
      ctx.strokeStyle = grey((0.25 + 0.75 * d) * rng.range(0.55, 1));
      ctx.lineWidth = rng.range(1.4, 2.6);
      ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(cx + Math.cos(dir) * len, cy + Math.sin(dir) * len); ctx.stroke();
    }
  }
  const texture = new CanvasTexture(canvas);
  texture.colorSpace = SRGBColorSpace;
  texture.anisotropy = 4;
  return texture;
}

/**
 * A tuft of real blades, to stand where the painted tuft stands: some thirty strips, each
 * tapering to a point and bent over, in a spread as wide as the card and as tall as it. The shade
 * runs from dark at the foot to light at the tip, as the painted blades do. (`?blades=0` turns them off.)
 */
function bladeClump(): BufferGeometry {
  const P: number[] = [], C: number[] = [], U: number[] = [], I: number[] = [];
  let seed = 12345;
  const r = () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
  const segs = 2;
  for (let b = 0; b < 30; b++) {
    const x0 = (r() - 0.5) * 0.95, z0 = (r() - 0.5) * 0.25, h = 0.35 + 0.65 * Math.pow(r(), 0.6), hw = 0.02 * (0.7 + 0.6 * r());
    const th = r() * Math.PI, wx = Math.cos(th), wz = Math.sin(th), lean = (r() - 0.5) * 2, tone = 0.6 + 0.4 * r();
    const base = P.length / 3;
    for (let i = 0; i <= segs; i++) {
      const t = i / segs, w = hw * (1 - t) + 0.0006, bend = lean * t * t * h * 0.45;
      const cx = x0 + bend, cz = z0 + bend * 0.4, cy = t * h * (1 - 0.12 * t);
      P.push(cx - wx * w, cy, cz - wz * w, cx + wx * w, cy, cz + wz * w);
      const c = tone * (0.55 + 0.45 * t); C.push(c, c, c, c, c, c); U.push(0, t, 1, t);
      if (i < segs) { const a = base + i * 2; I.push(a, a + 1, a + 2, a + 1, a + 3, a + 2); }
    }
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new Float32BufferAttribute(P, 3)); g.setAttribute('color', new Float32BufferAttribute(C, 3));
  g.setAttribute('uv', new Float32BufferAttribute(U, 2)); g.setIndex(I); g.computeVertexNormals();
  return g;
}

/**
 * A sprig of real leaves, to hang where a painted spray hangs: three twigs out from the middle,
 * not in one plane, and on them two dozen leaves made one by one. Each leaf is its own small
 * surface, folded along its midrib, and each is turned its own way, as leaves are: mostly face
 * up, and no two alike. Seen from any side it is a thing with depth, where the painted spray is a
 * sheet, and seen edge on a sheet is a line. It fills the same square as the card does, so one
 * can stand for the other; this one is for trees near enough to walk under (`sprigRange`).
 */
/**
 * A conifer's bough made shoot by shoot, to hang where the painted bough hangs: a stem down the
 * card and side shoots off it to either side, as the painting has them, but each shoot is two
 * strips crossed along its length, so that it bristles all round and is a brush from any side;
 * and the side shoots do not lie in the card's plane but droop out of it, some one way and some
 * the other. The trunk end is at the top of the card, as in the painting.
 */
function boughSprig(): BufferGeometry {
  const P: number[] = [], Nn: number[] = [], C: number[] = [], U: number[] = [], I: number[] = [];
  let seed = 9173;
  const r = () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
  const cross = (a: number[], b: number[]) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
  const unit = (a: number[]) => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
  const shoot = (a: number[], b: number[], wide: number, tone: number) => {
    const dir = unit([b[0] - a[0], b[1] - a[1], b[2] - a[2]]);
    const s0 = unit(cross(dir, Math.abs(dir[2]) > 0.9 ? [1, 0, 0] : [0, 0, 1])), s1 = unit(cross(dir, s0));
    const turn = r() * Math.PI;
    for (let q = 0; q < 2; q++) {
      const an = turn + (q * Math.PI) / 2, c = Math.cos(an), sn = Math.sin(an);
      const side = [s0[0] * c + s1[0] * sn, s0[1] * c + s1[1] * sn, s0[2] * c + s1[2] * sn], n = unit(cross(dir, side));
      const base = P.length / 3;
      const pts = [[a, -1, 0], [a, 1, 0], [b, 1, 1], [b, -1, 1]] as const;
      for (const [at, sgn, u] of pts) {
        P.push(at[0] + side[0] * wide * sgn, at[1] + side[1] * wide * sgn, at[2] + side[2] * wide * sgn);
        Nn.push(n[0], n[1], n[2]); C.push(tone, tone, tone); U.push(u, sgn > 0 ? 1 : 0);
      }
      I.push(base, base + 1, base + 2, base, base + 2, base + 3);
    }
  };
  // The stem, in two lengths so that it can bow a little out of the card's plane.
  const bow = (r() - 0.5) * 0.16, top = [0, 0.48, 0], mid = [0, 0, bow], tip = [0, -0.48, 0];
  shoot(top, mid, 0.06, 0.8);
  shoot(mid, tip, 0.06, 1);
  for (let k = 0; k < 9; k++) {
    const f = 0.12 + 0.8 * (k / 9), y = 0.48 - 0.96 * f, reach = 0.16 + 0.3 * f, z0 = bow * (1 - Math.abs(y) / 0.48);
    for (const side of [-1, 1]) {
      const out = reach * (0.8 + 0.25 * r()), fall = reach * (0.45 + 0.3 * r()), hang = reach * (r() - 0.5) * 0.9;
      // Darker by the stem's upper end, where the old growth is, and paler outward.
      shoot([0, y, z0], [side * out, y - fall, z0 + hang], 0.047, 0.78 + 0.3 * f * r() + 0.08 * r());
    }
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new Float32BufferAttribute(P, 3)); g.setAttribute('normal', new Float32BufferAttribute(Nn, 3));
  g.setAttribute('color', new Float32BufferAttribute(C, 3)); g.setAttribute('uv', new Float32BufferAttribute(U, 2)); g.setIndex(I);
  return g;
}

function sprigClump(): BufferGeometry {
  const P: number[] = [], Nn: number[] = [], C: number[] = [], U: number[] = [], I: number[] = [];
  let seed = 4711;
  const r = () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
  const cross = (a: number[], b: number[]) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
  const unit = (a: number[]) => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
  const quad = (pts: number[][], uvs: number[][], colour: number[], n: number[]) => {
    const base = P.length / 3;
    pts.forEach((q, i) => { P.push(q[0], q[1], q[2]); Nn.push(n[0], n[1], n[2]); C.push(colour[0], colour[1], colour[2]); U.push(uvs[i][0], uvs[i][1]); });
    I.push(base, base + 1, base + 2, base, base + 2, base + 3);
  };
  const leaf = (b: number[], along: number[], face: number[], len: number) => {
    const a = unit(along), w = unit(cross(face, a)), n = unit(cross(a, w));
    const wide = len * (0.36 + 0.12 * r()), fold = wide * (0.25 + 0.5 * r()), tone = 0.62 + 0.38 * r(), warm = -0.5 + 1.5 * r();
    const colour = [tone * (1 + 0.14 * warm), tone, tone * (1 - 0.28 * warm)];
    const tip = [b[0] + a[0] * len, b[1] + a[1] * len, b[2] + a[2] * len];
    for (const half of [-1, 1]) {
      // The edge of this half stands up from the midrib: a leaf is a shallow trough.
      const e0 = [b[0] + w[0] * wide * half + n[0] * fold, b[1] + w[1] * wide * half + n[1] * fold, b[2] + w[2] * wide * half + n[2] * fold];
      const e1 = [tip[0] + w[0] * wide * half + n[0] * fold, tip[1] + w[1] * wide * half + n[1] * fold, tip[2] + w[2] * wide * half + n[2] * fold];
      const hn = unit(cross([tip[0] - b[0], tip[1] - b[1], tip[2] - b[2]], [e0[0] - b[0], e0[1] - b[1], e0[2] - b[2]]).map((v) => v * -half));
      const v = half < 0 ? 0.02 : 0.98;
      quad([b, tip, e1, e0], [[0.02, 0.5], [0.98, 0.5], [0.98, v], [0.02, v]], colour, hn);
    }
  };
  for (let t = 0; t < 3; t++) {
    // A twig out from the middle, rising or falling out of the card's plane, and bending as it goes.
    const az = (t / 3) * Math.PI * 2 + (r() - 0.5) * 0.9, lift = (r() - 0.5) * 0.9, reach = 0.36 + 0.12 * r();
    const dir = unit([Math.cos(az) * Math.cos(lift), Math.sin(az) * Math.cos(lift), Math.sin(lift)]);
    const bend = [(r() - 0.5) * 0.25, (r() - 0.5) * 0.25, (r() - 0.5) * 0.3];
    const on = (f: number) => [dir[0] * reach * f + bend[0] * f * f, dir[1] * reach * f + bend[1] * f * f, dir[2] * reach * f + bend[2] * f * f];
    // The twig itself: two thin strips crossed, dark, wearing the plain corner of the leaf's picture.
    const side = unit(cross(dir, [0, 0, 1])), up = unit(cross(side, dir));
    for (const q of [side, up]) {
      const a0 = on(0.05), a1 = on(1), th = 0.006;
      quad([[a0[0] - q[0] * th, a0[1] - q[1] * th, a0[2] - q[2] * th], [a0[0] + q[0] * th, a0[1] + q[1] * th, a0[2] + q[2] * th], [a1[0] + q[0] * th * 0.4, a1[1] + q[1] * th * 0.4, a1[2] + q[2] * th * 0.4], [a1[0] - q[0] * th * 0.4, a1[1] - q[1] * th * 0.4, a1[2] - q[2] * th * 0.4]],
        [[0.02, 0.95], [0.03, 0.95], [0.03, 0.94], [0.02, 0.94]], [1.3, 0.42, 0.5], unit(cross(dir, q)));
    }
    for (let k = 0; k < 8; k++) {
      // Leaves stand off the twig to either side by turns, pointing outward and forward, and the last one straight on.
      const f = 0.18 + 0.82 * (k / 7), b = on(f), sgn = k % 2 ? 1 : -1, last = k === 7;
      const out = last ? 0 : 0.75 + 0.5 * r();
      const along = [dir[0] + side[0] * sgn * out + up[0] * (r() - 0.5) * 0.9, dir[1] + side[1] * sgn * out + up[1] * (r() - 0.5) * 0.9, dir[2] + side[2] * sgn * out + up[2] * (r() - 0.5) * 0.9];
      // Its face is turned towards the card's own front, which the planting turns to the sky, and then tipped its own way.
      const face = [(r() - 0.5) * 1.5, (r() - 0.5) * 1.5, 1];
      leaf(b, along, face, 0.15 + 0.08 * r());
    }
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new Float32BufferAttribute(P, 3)); g.setAttribute('normal', new Float32BufferAttribute(Nn, 3));
  g.setAttribute('color', new Float32BufferAttribute(C, 3)); g.setAttribute('uv', new Float32BufferAttribute(U, 2)); g.setIndex(I);
  return g;
}

function shapeGeometry(shape: CardSet['shape'], folded = false): BufferGeometry {
  if (shape === 'card' && folded) {
    // A spray of leaves is not a flat sheet either: the card is creased down its middle, so that its two halves face different ways,
    // catch different light, and do not vanish together when seen edge on.
    const g = new PlaneGeometry(1, 1, 2, 1), p = g.getAttribute('position');
    for (let i = 0; i < p.count; i++) if (Math.abs(p.getX(i)) < 0.01) p.setZ(i, 0.16);
    return g;
  }
  if (shape === 'card') return new PlaneGeometry(1, 1);
  // Three upright sheets through one line, a third of a turn apart, with their feet on the ground.
  const sheets = [0, 1, 2].map((k) => {
    const g = new PlaneGeometry(1, 1);
    g.translate(0, 0.5, 0);
    g.rotateY((k * Math.PI) / 3);
    return g;
  });
  return mergeGeometries(sheets);
}

/**
 * How far off grass and flowers are still drawn in full. They shrink into the ground over the last third. Grass does not stop there:
 * beyond it one tuft in four is still drawn, made broader to stand for the other three, out to two and a half times as far (`FAR_GRASS`).
 * A meadow seen from across a valley is then still grass, and costs a quarter of what it would to draw whole.
 */
const FAR_GRASS = 2.5;
export const vegetationRange: { value: number } = uniform(75);

/** How near the eye grass is drawn as real blades, in metres; beyond it, as painted tufts. */
export const bladeRange = 15;
const bladeRangeUniform = uniform(bladeRange);

/** How near the eye a tree's leaves are made one by one, in sprigs; beyond it they are painted sprays on cards. (`?sprigs=0` keeps the cards alone.) */
export const sprigRange = 26;
const sprigRangeUniform = uniform(sprigRange);

/**
 * Trees drawn three ways, as the walk page draws the world's woods: whole near by, grown more simply further off, a single painted card
 * beyond. Where one way gives way to the next, each tree changes at a distance of its own within a band (`uNear` from whole to simple,
 * `uFar` from simple to painted, in metres), and over a few metres (`uSoft`): its cards shrink to nothing where they stand as the next
 * way's grow from nothing in the same place. So there is no ring at which a whole block of trees changes at once, only a belt in which
 * some trees have already changed and others not yet; and since every way of a tree reads the same foot and the same number, the two
 * ways of one tree always add up to one tree, with nothing doubled or missing. (Asked: "the pop in of more detailed trees is too
 * evident!": each 32-metre block of trees changed whole at once, at 120 and 320 metres, the changes coming in a block a frame.)
 */
export const treeLevels: { uNear: { value: Vector2 }; uFar: { value: Vector2 }; uSoft: { value: number } } = { uNear: uniform(new Vector2(110, 150)), uFar: uniform(new Vector2(300, 360)), uSoft: uniform(4) };
export type TreeLevel = 'whole' | 'simple' | 'painted';

/**
 * Which of a page's blocks of trees are grown, whole and simply, so that a tree whose nearer way is not grown yet is drawn the next way
 * out until it is (a page grows its blocks a few a frame, and flying fast, or just arrived, it is behind: the trees there were missing,
 * the painted cards no longer drawn so near). A texture of the world in blocks of `cell` metres, red whole, green simple, each 0 to 1:
 * a page raises a block's number over half a second or so once it is grown, so that it comes in gently, and lets it go to nothing when
 * the block is let go of. Made by the page, before any material that draws trees in levels; where none is made, every block counts as
 * grown.
 */
// (Sixty-four blocks each way, laid over the world again and again: only those about the eye are ever grown, a few hundred metres of it. It
// had been as wide as the land, and then the land was made wider: past it, over most of Lyngen, no tree was ever drawn but as a card.)
const GROWN = 64;
let grown: { map: DataTexture; cell: number } | null = null;
export function treeGrownMap(cell = 32): { set(bi: number, bj: number, level: 'whole' | 'simple', share: number): void; clear(): void; flush(): void } {
  const data = new Uint8Array(GROWN * GROWN * 4), map = new DataTexture(data, GROWN, GROWN, RGBAFormat, UnsignedByteType);
  map.magFilter = map.minFilter = NearestFilter; map.generateMipmaps = false; map.needsUpdate = true;
  grown = { map, cell };
  let dirty = false;
  return {
    set(bi, bj, level, share) {
      const k = ((bj & (GROWN - 1)) * GROWN + (bi & (GROWN - 1))) * 4 + (level === 'whole' ? 0 : 1), v = Math.round(255 * Math.min(1, Math.max(0, share)));
      if (data[k] !== v) { data[k] = v; dirty = true; }
    },
    clear() { data.fill(0); dirty = true; },
    // (Sent to the graphics card at most once a frame, however many blocks changed.)
    flush() { if (dirty) { map.needsUpdate = true; dirty = false; } },
  };
}

/** How much of a tree is drawn the given way, 0 to 1, from `tree`: its foot (`xyz`) and its own number (`w`). */
export function treeShare(level: TreeLevel, tree: N): N {
  // (Measured along the ground, as the blocks of each level are chosen: flying over a wood, the trees under one stay whole, where measured
  // through the air they would have been drawn at a level whose blocks were never grown there.)
  // (From the eye as the woods are given it, in their own land's metres: a land laid beside another stands off from the world's middle.)
  const dist: N = distance((leafEye as N).xz, tree.xz), own: N = tree.w, soft: N = treeLevels.uSoft as N;
  const near: N = mix((treeLevels.uNear as N).x, (treeLevels.uNear as N).y, own), far: N = mix((treeLevels.uFar as N).x, (treeLevels.uFar as N).y, own);
  const past: N = smoothstep(near.sub(soft), near.add(soft), dist), beyond: N = smoothstep(far.sub(soft), far.add(soft), dist);
  const whole: N = float(1).sub(past), simple: N = past.mul(float(1).sub(beyond));
  if (!grown) return level === 'whole' ? whole : level === 'simple' ? simple : beyond;
  // What is not grown yet goes to the next way out: whole to simple, simple to painted. (The three still add up to one tree.)
  const g = grown, at: N = floor(tree.xz.div(g.cell)).add(0.5).div(GROWN).fract();
  const has: N = (tex(g.map, at) as N).level(0), wholeNow: N = whole.mul(has.r), simpleNow: N = has.g.mul(simple.add(whole.mul(float(1).sub(has.r))));
  // (Each there whole by the middle of the change, the next come before the last has begun to go: both at half their size, a tree thinned out
  // and filled again as it was come to. Asked: "the tree models pop in annoyingly close and in radically changing the shape".)
  const full = (share: N): N => min(share.mul(2), 1);
  return full(level === 'whole' ? wholeNow : level === 'simple' ? simpleNow : float(1).sub(wholeNow).sub(simpleNow));
}

/**
 * How many of a tree's painted leaves are drawn at a distance: all within `near` metres, fewer beyond, down to `least` of them from `far`
 * on; those left grow a little, by the share to the power `grow`, so that a crown thins rather than shrinks and keeps most of its mass. (Asked for: lighter frames. A
 * valley holds two million cards of leaves in summer, a thousand to a tree, and every one was drawn wherever its tree stood: with all of
 * them shrunk to points a frame over the valley took ten milliseconds less, half of them in drawing the cards' points and half in
 * the cards' own overdraw, each tree's leaves lying a dozen deep. A wood a furlong off is a texture of crowns, and a third of its cards
 * draw it.) Each card has a rank in its block, dealt at random; it is drawn while its rank is under the share where it stands, and each
 * block draws only as many of its cards, lowest rank first, as the share at its nearest point allows (`cullCards`).
 */
export const LEAF_THIN = { near: 35, far: 140, least: 0.4, grow: 0.3 };
/** Where the eye is, for thinning: the player's, not the camera drawing (which for the sun's shadow stands hundreds of metres off, and would thin every tree's shadow). */
const leafEye = uniform(new Vector3());
const leafShare = (d: number) => { const t = Math.min(1, Math.max(0, (d - LEAF_THIN.near) / (LEAF_THIN.far - LEAF_THIN.near))); return 1 - (1 - LEAF_THIN.least) * t * t * (3 - 2 * t); };

/**
 * Builds the meshes for a set of cards. The cards are sorted into square blocks of ground, one
 * mesh to a block, so that blocks out of view are not drawn at all; blocks of grass and flowers
 * too far away to matter are dropped as well (see `cullCards`). `level`, for trees drawn in levels
 * whose cards say which tree they belong to (`set.trees`): which way these are drawn (`treeShare`).
 */
let cachedVegFlags: { blades: boolean; sprigs: boolean; thin: boolean; leafcut: number } | null = null;
function vegFlags() {
  if (cachedVegFlags) return cachedVegFlags;
  const q = typeof location !== 'undefined' ? new URLSearchParams(location.search) : null;
  cachedVegFlags = {
    blades: q?.get('blades') !== '0',
    sprigs: q?.get('sprigs') !== '0',
    thin: q?.get('thin') !== '0',
    leafcut: Number(q?.get('leafcut') ?? 0.7),
  };
  return cachedVegFlags;
}

export interface CardOptions {
  /** Whether to build near-eye 3D sprig meshes (`true` by default when supported). */
  sprigs?: boolean;
  /** Optional cache of shared materials keyed by `cards:<kind>:<level>:<layer>`. */
  materials?: Map<string, Material>;
  /** How far off they are drawn, in metres, shrinking away before it, where not at any distance; and how large the blocks they are drawn in. */
  reach?: number;
  block?: number;
  /** The corner those blocks are laid out from, x and z; nought, where not given. */
  from?: readonly [number, number];
}

/** How far a bare crown seen from afar hides what is behind it, for how much of its picture is wood. */
const HAZE = 1.9;

/**
 * How large the blocks of a kind of painted tree are to be: twice as large each way where it stands thinly. (A birch or a fir here and there
 * among the oaks was in as many blocks as the oaks were, some seventy trees to each, and four in ten of a frame's calls on the Ahr's hills.)
 */
function roomier(set: CardSet, block: number, [fromX, fromZ]: readonly [number, number] = [0, 0]): number {
  const held = new Set<number>(), count = set.matrices.length / 16;
  for (let i = 0; i < count; i++) held.add(Math.floor((set.matrices[i * 16 + 12] - fromX) / block) * 65536 + Math.floor((set.matrices[i * 16 + 14] - fromZ) / block));
  return count < held.size * SPARSE ? block * 2 : block;
}
/** How few of a kind to a block are few. */
const SPARSE = 120;

export function makeCards(set: CardSet, texture: Texture, level?: TreeLevel, options?: CardOptions): InstancedMesh[] {
  // Whole trees stand far off, are never dropped for distance, and are drawn in large lots.
  const whole = set.kind === 'fir' || set.kind === 'tree' || bareWhole(set.kind);
  const ground = set.kind !== 'leaf' && set.kind !== 'needle' && set.kind !== 'pine' && set.kind !== 'twig' && !whole;
  // (Each block is a draw call: at twelve metres to a block of grass an island had two and a half thousand of them, and the frame
  // was spent issuing them. Blocks four times the area cost a little more drawing at the edge of the range, where the cards shrink
  // away by themselves, and far fewer calls.)
  const block = options?.block ? (whole ? roomier(set, options.block, options.from) : options.block) : whole ? roomier(set, 220) : ground ? (set.kind === 'grass' ? 24 : 40) : 48;
  const flags = vegFlags();
  // Grass is drawn two ways: near the eye as real blades, farther off as painted tufts. Each block
  // gets both, and which is drawn, and where one gives way to the other, is settled in `cullCards`
  // and by the cards themselves shrinking away over the hand-over. (`?blades=0` keeps the painted tufts alone.)
  const split = set.kind === 'grass' && flags.blades;
  // Leaves likewise: near the eye, sprigs of leaves made one by one; farther off, the painted sprays.
  const sprigs = options?.sprigs !== false && (set.kind === 'leaf' || set.kind === 'needle') && !!texture.userData.single && flags.sprigs;
  const sway = whole ? 0.004 : ground ? 0.07 : set.kind === 'leaf' ? 0.035 : 0.02;
  const uTime = vegetationUniforms.uTime as N, uWind = vegetationUniforms.uWind as N, uRange = vegetationRange as N, uBlade = bladeRangeUniform as N, uSprig = sprigRangeUniform as N;
  // Where each card stands, and how large it is.
  const at: N = attribute('aAt', 'vec4');
  // (Drawn in levels only where every card says which tree it belongs to.)
  const levelled = level && set.trees && set.trees.length === set.matrices.length / 4 ? level : undefined;
  // (Leaves, needles and pines thin out with distance, but for trees drawn in levels, which have their own way of going.)
  // (`?thin=0` draws every card at every distance, as before, for comparing.)
  const thinned = (set.kind === 'leaf' || set.kind === 'needle' || set.kind === 'pine') && !levelled && flags.thin;
  const layerNameOf = (layer: 'painted' | 'blades' | 'sprigs' | 'far' | 'facing') => (layer === 'facing' ? 'facing' : layer === 'sprigs' ? 'sprigs' : layer === 'far' ? 'far' : split ? layer : sprigs ? 'sprays' : 'whole');
  /**
   * A tree far enough off is one sheet turned to the eye and not three crossed (asked: "we'll need a way to maintain good forest
   * fidelity while making it much lighter"): a third of the triangles, and a third of the picture painted over itself. Each block of
   * painted trees has both, sharing all that is kept for its trees, and is drawn as one or the other by how far it is (`cullCards`).
   */
  const turned = whole && level === 'painted';
  type Layer = 'painted' | 'blades' | 'sprigs' | 'far' | 'facing';
  const materialFor = (layer: Layer): MeshStandardNodeMaterial => {
    const cacheKey = options?.materials ? `cards:${set.kind}:${level ?? ''}:${layerNameOf(layer)}${options.reach ? `:${options.reach}` : ''}` : '';
    const cached = cacheKey ? options!.materials!.get(cacheKey) : undefined;
    if (cached) return cached as MeshStandardNodeMaterial;
    const real = layer === 'blades', sprig = layer === 'sprigs', far = layer === 'far';
    const material = new MeshStandardNodeMaterial({
      map: real ? null : sprig ? (texture.userData.single as Texture) : texture, alphaTest: real ? 0 : 0.42, side: DoubleSide, roughness: 0.82, metalness: 0, alphaToCoverage: !real, vertexColors: real || sprig,
    });
    // In the shadow map a crown's leaves are drawn smaller than they are (only the denser middle of
    // each card), so that some of the sun gets through the crown, as it does in life.
    if (set.kind === 'leaf' || set.kind === 'needle' || set.kind === 'pine' || set.kind === 'twig') {
      const cut = flags.leafcut;
      if (cut > 0.42 && !sprig) material.maskShadowNode = (tex(texture, uv()) as N).a.greaterThan(cut);
    }
    // Real blades came out a good deal lighter than the painted tufts they give way to, so that the belt between them was a change of
    // colour as well as of kind, and showed as an edge however gradually the two were mixed. Each is brought towards the other.
    if (split) material.color.setScalar(real ? 0.8 : 1.24);
    // (A bare crown is as much air as wood. Drawn smaller than it was painted, its picture is a haze, all of it over the bar or all under,
    // and a birch wood was dark balls. With a bar of each small piece's own, some drawn and some not, it was let through, but those
    // pieces are smaller than a point of the picture from a hundred metres off, and the wood glittered as the eye moved (asked:
    // "forest flickers a lot", "in lyngen, mid to far forest"): a fifth of the picture changed for four centimetres. So a wood's
    // trees are laid over what is behind them by as much as they cover, the haze they are; from the furthest
    // block to the nearest (`cullCards`).)
    const hazy = !!level && !sprig, isEvergreen = set.kind === 'needle' || set.kind === 'pine' || set.kind === 'fir';
    if (hazy && (set.kind === 'twig' || bareWhole(set.kind))) {
      const card: N = tex(texture, uv()), shrunk: N = smoothstep(0.8, 2.2, fwidth(uv().y).mul(bareWhole(set.kind) ? 256 : 512)).toVar();
      // (Its colour the wood's alone: drawn small, the picture's is mixed with the nothing between the twigs, which is black.)
      // (And darker than the hoar on it alone: seen through one another its twigs shade one another, and it was a pale mist on the snow.)
      material.colorNode = vec4(card.rgb.div(mix(float(1), max(card.a, 0.12), shrunk)).min(1).mul(mix(float(1), float(0.42), shrunk)), 1);
      material.opacityNode = mix(smoothstep(0.3, 0.55, card.a), card.a.mul(HAZE), shrunk).clamp();
      material.transparent = true; material.depthWrite = true; material.alphaTest = 0.08; material.alphaToCoverage = false;
      // (Drawn once: three.js draws what is seen through and has two sides twice over, its backs and then its fronts, unless told not to.
      // For flat sheets lit as round bodies that is the same leaves again, and it was a third of a frame in a birch wood.)
      material.forceSinglePass = true;
      material.userData.hazy = true;
      material.color.setRGB(1.42, 1.24, 0.98);
    } else if (set.kind === 'twig' || bareWhole(set.kind)) {
      const cells: N = floor(uv().mul(bareWhole(set.kind) ? vec2(46, 20) : vec2(44, 9))), deal: N = sin(dot(cells, vec2(127.1, 311.7)).add(attribute('aAt', 'vec4').x.mul(3.1))).mul(43758.5453).fract();
      const shrunk: N = smoothstep(1.2, 3.5, fwidth(uv().y).mul(bareWhole(set.kind) ? 256 : 512));
      material.alphaTestNode = mix(float(0.42), bareWhole(set.kind) ? mix(float(0.26), float(0.96), deal) : mix(float(0.12), float(0.7), deal), shrunk);
      // (And warmer than it is painted: lit by a blue sky, brown twigs came out violet.)
      material.color.setRGB(1.42, 1.24, 0.98);
    }
    // The sky lights leaves from all round, but as blue as it is it would turn them teal.
    material.envMapIntensity = 0.55;
    // Wind: the free end of each card moves, the fixed end does not. And grass and flowers shrink into the ground as they near the end of their range.
    material.positionNode = Fn(() => {
      // The hand-over: blades shrink to their feet as they near the blade range, and the painted tufts
      // grow from theirs to meet them. It is spread over half the range, and each tuft makes the change
      // at a distance of its own, a couple of metres nearer or farther than its neighbour: so there is
      // no ring on the ground where one kind of grass ends and the other begins, only a belt in which
      // some tufts are already blades and others not yet.
      const dist: N = distance(leafEye as N, at.xyz);
      const own: N = sin(dot(at.xz, vec2(127.1, 311.7))).mul(43758.5453).fract().toVar();
      const turn: N = dist.add(own.sub(0.5).mul(uBlade).mul(0.3));
      // (Leaves the same: sprigs shrink to nothing as they pass the sprig range, and the painted sprays grow from nothing to meet them.)
      const handOver: N = real ? float(1).sub(smoothstep(uBlade.mul(0.5), uBlade, turn))
        : far ? smoothstep(uRange.mul(0.5), uRange.mul(0.8), dist.add(own.sub(0.5).mul(uRange).mul(0.2)))
        : split ? smoothstep(uBlade.mul(0.4), uBlade.mul(0.9), turn)
        : sprig ? float(1).sub(smoothstep(uSprig.mul(0.82), uSprig, dist))
        : sprigs ? smoothstep(uSprig.mul(0.78), uSprig.mul(0.96), dist) : float(1);
      // (By the time this runs each card's points are already where the card stands in the world, not about the card's own foot. So "shrink
      // to its foot" is "draw towards where it stands". Multiplying the point by the share left, as this did, drew every blade towards the
      // middle of the world instead: across the last few metres of the blade range whole tufts slid over the ground as the eye moved.)
      const p: N = mix(at.xyz, positionLocal, handOver).toVar();
      if (layer === 'facing') {
        const away: N = normalize((leafEye as N).xz.sub(at.xz)), across: N = uv().x.sub(0.5).mul(at.w);
        p.x.assign(at.x.add(away.y.mul(across))); p.z.assign(at.z.sub(away.x.mul(across)));
      }
      if (options?.reach) p.assign(mix(p, at.xyz, smoothstep(options.reach * 0.6, options.reach, dist)));
      if (set.kind === 'grass') {
        // How tall it stands is settled here as well as in the planting, so that it can be changed while one watches.
        const drift = sin(at.x.mul(0.31).add(sin(at.z.mul(0.17)).mul(1.9))).add(sin(at.z.mul(0.23).add(at.x.mul(0.11)).add(1.3))).mul(0.25).add(0.5);
        const unequal = mix(float(1), mix(float(0.3), float(1.9), mix(drift, own, 0.45).clamp()), vegetationUniforms.uGrassVary as N);
        p.y.assign(at.y.add(p.y.sub(at.y).mul(vegetationUniforms.uGrassTall as N).mul(unequal)));
      }
      const free: N = set.shape === 'tuft' ? uv().y.mul(uv().y) : float(1);
      const gust = sin(uTime.mul(1.3).add(at.x.mul(0.21)).add(at.z.mul(0.17))).add(sin(uTime.mul(2.9).add(at.x.mul(0.6)).sub(at.z.mul(0.45))).mul(0.5));
      p.x.addAssign(free.mul(gust).mul(uWind).mul(at.w).mul(sway));
      p.z.addAssign(free.mul(cos(uTime.mul(1.7).add(at.z.mul(0.3)))).mul(uWind).mul(at.w).mul(sway * 0.6));
      // Leaves made one by one tremble one by one.
      if (sprig) p.addAssign(vec3(sin(uTime.mul(5.3).add(dot(positionLocal, vec3(31, 17, 23)))), sin(uTime.mul(4.1).add(dot(positionLocal, vec3(19, 29, 13)))), 0).mul(uWind).mul(at.w).mul(0.012).mul(handOver));
      const d: N = dist;
      if (far) {
        // One for four: broader, a little taller, and gone at last where even that is too small to see.
        p.assign(vec3(at.x.add(p.x.sub(at.x).mul(1.9)), at.y.add(p.y.sub(at.y).mul(1.2)), at.z.add(p.z.sub(at.z).mul(1.9))));
        // (It sinks into the ground over the whole of its reach, not over the last of it, and each tuft at its own pace: so the far edge
        // of the grass is not a step down onto the ground but grass getting shorter and thinner until none is left.)
        p.assign(mix(p, at.xyz, smoothstep(uRange.mul(FAR_GRASS * 0.3), uRange.mul(FAR_GRASS), d.add(own.sub(0.5).mul(uRange).mul(0.9))).pow(1.5)));
      } else if (ground) p.assign(mix(p, at.xyz, smoothstep(uRange.mul(0.66), uRange, d.add(own.sub(0.5).mul(uRange).mul(0.15)))));
      // A tree drawn in levels: as much of it as this level's share, each card shrinking to where it stands.
      if (levelled && (layer === 'painted' || layer === 'facing')) p.assign(mix(at.xyz, p, treeShare(levelled, attribute('aTree', 'vec4'))));
      // Thinned with distance (`LEAF_THIN`): a card whose rank is over the share where it stands shrinks to where it stands, over a
      // twentieth of the ranks, so that cards go one by one and not in a ring; and those left grow (`LEAF_THIN.grow`).
      if (thinned && layer === 'painted') {
        const share: N = float(1).sub(smoothstep(float(LEAF_THIN.near), float(LEAF_THIN.far), distance(leafEye as N, at.xyz)).mul(1 - LEAF_THIN.least)).toVar();
        const stays: N = clamp(share.sub(attribute('aRank', 'float')).div(0.05), 0, 1);
        p.assign(mix(at.xyz, p, stays.mul(pow(share, -LEAF_THIN.grow))));
      }
      // (Those near enough to be gone through, and the shrubs: bent out of the way, `giving.ts`.)
      if (levelled ? levelled !== 'painted' : !!options?.reach) p.addAssign(giveWay(p, !levelled));
      return p;
    })();
    // Shade every card as part of one rounded body about its centre, not as a flat sheet. (A normal
    // given like this is not turned round on back faces, which a two-sided material would do to its own.)
    // (A fir's boughs all hang facing out and up: rounded under as a bush is, the foot of every fir far off was lit by the ground alone.)
    const roundOut: N = positionWorld.sub(attribute('aCentre', 'vec3')), roundW: N = normalize(set.kind === 'fir' ? vec3(roundOut.x, max(roundOut.y, length(roundOut.xz).mul(0.45)), roundOut.z) : roundOut);
    const round: N = transformNormalToView(roundW);
    // Leaves and conifer sprays carry a painted relief normal map; leaves use tangent-space `normalMap` (they carry vertex normals),
    // while conifer cards perturb `round` directly to stay within WebGPU's 8-vertex-buffer limit.
    const leafRelief = set.kind === 'leaf' ? (texture.userData.relief as Texture | undefined) : undefined;
    const coniferRelief = !sprig && (set.kind === 'needle' || set.kind === 'pine') ? (texture.userData.relief as Texture | undefined) : undefined;
    const coniferPerturb: N = coniferRelief ? (tex(coniferRelief, uv()) as N).xyz.mul(2).sub(1) : null;
    material.normalNode = sprig ? normalize(round.mul(0.55).add(normalFlat.mul(faceDirection).mul(0.68)))
      : leafRelief ? normalize(round.mul(0.6).add((normalMap(tex(leafRelief, uv())) as N).mul(0.62)))
      : coniferPerturb ? normalize(round.add(vec3(coniferPerturb.x, coniferPerturb.y, float(0)).mul(0.36))) : round;
    if (leafRelief) { material.roughness = 0.58; material.color.setScalar(1.16); }
    // A painted spray seen edge on is a streak across the crown. As a card turns its edge to the eye it thins away instead.
    if (leafRelief && !sprig) material.opacityNode = smoothstep(0.05, 0.32, abs(dot(positionViewDirection, normalViewGeometry)));
    // (A painted bough the same, more gently: there are few of them to a tree, and a spruce must not go thin from one side.)
    if ((set.kind === 'needle' || set.kind === 'twig') && !sprig && !material.userData.hazy) material.opacityNode = smoothstep(0.02, 0.16, abs(dot(positionViewDirection, normalFlat)));
    // (The conifers from mid distance on: their boughs' edges laid over what is behind by as much as they cover, too, where one bar let
    // each point of the picture be all bough or all snow and change its mind with every step.)
    if (hazy && isEvergreen) {
      const a: N = (tex(texture, uv()) as N).a, small: N = smoothstep(0.8, 2.2, fwidth(uv().y).mul(set.kind === 'fir' ? 256 : 512));
      const covers: N = mix(smoothstep(0.3, 0.5, a), smoothstep(0.12, 0.52, a), small).div(max(a, 0.02));
      material.opacityNode = material.opacityNode ? (material.opacityNode as N).mul(covers) : covers;
      material.transparent = true; material.depthWrite = true; material.alphaTest = 0.4; material.alphaToCoverage = false; material.forceSinglePass = true;
      material.userData.hazy = true;
    }
    // (A whole fir under snow, `snowed`: its needles tinted green and the snow on it not. Tinted alike, by the colour of the two together,
    // the snow on a wood across the valley was the green of a pale lichen, and yellow where the light came through it.)
    if (set.kind === 'fir' && set.snowed) {
      const card: N = tex(texture, uv());
      material.colorNode = vec4(mix(vec3(0.44, 0.62, 0.47), vec3(0.86, 0.9, 0.96), smoothstep(0.3, 0.5, card.r)).mul(card.r), card.a);
    }
    // Per-texel winter snow pillows on snow-laden conifer cards (`needle`, `pine`, `fir`): bright snow SSS & crisp upper-bough caps
    // instead of flat grey-green tinting with yellow-green leaf translucency.
    const isConifer = set.kind === 'needle' || set.kind === 'pine' || set.kind === 'fir';
    let snowPillow: N | undefined;
    if (isConifer) {
      const snowCard: N = smoothstep(0.12, 0.36, diffuseColor.r);
      const lump: N = sin(positionWorld.x.mul(5.3).add(positionWorld.z.mul(3.7))).mul(sin(positionWorld.z.mul(6.1).sub(positionWorld.y.mul(4.3)))).mul(0.5).add(0.5);
      const upMask: N = set.kind === 'fir' ? smoothstep(0.62, 0.9, (tex(texture, uv()) as N).r) : smoothstep(-0.18, 0.52, roundW.y).mul(0.75).add(0.25);
      snowPillow = smoothstep(0.26, 0.64, snowCard.mul(0.85).add(upMask.mul(0.36)).add(lump.mul(0.24)).sub(0.2)).mul(smoothstep(0.05, 0.2, snowCard));
      material.roughnessNode = mix(float(0.84), float(0.6), snowPillow);
    }
    (material as N).setupLightingModel = () => new LeafLighting(set.kind === 'twig' || bareWhole(set.kind) ? 0 : whole ? 0.25 : 1, leafRelief ? 0.55 : 0.2, snowPillow);
    if (cacheKey) { material.userData.shared = true; options!.materials!.set(cacheKey, material); }
    return material;
  };
  const layers: { layer: Layer; base: BufferGeometry; material: MeshStandardNodeMaterial }[] = [];
  /**
   * Whether a layer's cards carry their shape's normals: only real blades and a leaf's creased sprays read them. (A graphics card
   * shares one shader among blocks of cards only while their names, with the matrices, colours and the matrices of the frame before,
   * are eight at the most: with the normals, a tree's cards were nine, and each block was made a shader of its own, as many as there
   * were sizes of block, each made as its block first came into sight, a tenth of a second and more each.)
   */
  const withNormal = (layer: Layer) => layer === 'blades' || (layer !== 'sprigs' && set.kind === 'leaf');
  if (split) layers.push({ layer: 'blades', base: bladeClump(), material: materialFor('blades') });
  layers.push({ layer: 'painted', base: shapeGeometry(set.shape, set.kind === 'leaf'), material: materialFor('painted') });
  if (set.kind === 'grass') layers.push({ layer: 'far', base: shapeGeometry(set.shape), material: materialFor('far') });

  if (turned) { const one = new PlaneGeometry(1, 1); one.translate(0, 0.5, 0); layers.push({ layer: 'facing', base: one, material: materialFor('facing') }); }

  // Which block each card falls in.
  const count = set.matrices.length / 16, [fromX, fromZ] = options?.from ?? [0, 0];
  const blocks = new Map<string, number[]>();
  for (let i = 0; i < count; i++) {
    const key = `${Math.floor((set.matrices[i * 16 + 12] - fromX) / block)},${Math.floor((set.matrices[i * 16 + 14] - fromZ) / block)}`;
    let list = blocks.get(key);
    if (!list) blocks.set(key, (list = []));
    list.push(i);
  }
  const meshes: InstancedMesh[] = [], halved = levelled === 'whole' && set.shadow && (set.kind === 'pine' || set.kind === 'needle');
  for (const block of blocks.values()) {
    // (Where cards thin out with distance, each block's in an order of their own, dealt from where each stands: the first are the last to go.)
    const list = thinned ? block.map((i) => ({ i, key: Math.sin(set.matrices[i * 16 + 12] * 12.9898 + set.matrices[i * 16 + 14] * 78.233 + set.matrices[i * 16 + 13] * 37.719) * 43758.5453 })).map((q) => ({ ...q, key: q.key - Math.floor(q.key) })).sort((a, b) => a.key - b.key).map((q) => q.i)
      // (A conifer's near by, every other one first: the sun's wide shadow picture is given those alone, `wideShade.ts`.)
      : halved ? [...block.filter((_, k) => !(k & 1)), ...block.filter((_, k) => k & 1)] : block;
    const n = list.length;
    const matrices = new Float32Array(n * 16), colours = new Float32Array(n * 3), centres = new Float32Array(n * 3), stands = new Float32Array(n * 4);
    const trees = levelled ? new Float32Array(n * 4) : null;
    list.forEach((i, k) => {
      if (trees) for (let c = 0; c < 4; c++) trees[k * 4 + c] = set.trees![i * 4 + c];
      for (let c = 0; c < 16; c++) matrices[k * 16 + c] = set.matrices[i * 16 + c];
      for (let c = 0; c < 3; c++) stands[k * 4 + c] = set.matrices[i * 16 + 12 + c];
      stands[k * 4 + 3] = Math.hypot(set.matrices[i * 16], set.matrices[i * 16 + 1], set.matrices[i * 16 + 2]);
      for (let c = 0; c < 3; c++) { colours[k * 3 + c] = set.colours[i * 3 + c]; centres[k * 3 + c] = set.centres[i * 3 + c]; }
    });
    let first: InstancedMesh | null = null;
    for (const { layer, base, material } of layers) {
      // Each block has its own geometry object, sharing the shape's buffers, because the centres are per card.
      const geometry = new BufferGeometry();
      geometry.setIndex(base.getIndex());
      for (const name of ['position', 'normal', 'uv', 'color']) if (base.getAttribute(name) && (name !== 'normal' || withNormal(layer))) geometry.setAttribute(name, base.getAttribute(name));
      // (Every card of the block; or, for grass far off, every fourth.)
      const every = layer === 'far' ? 4 : 1, m = Math.ceil(n / every);
      const pick = (from: Float32Array, size: number): Float32Array => {
        if (every === 1) return from;
        const to = new Float32Array(m * size);
        for (let k = 0; k < m; k++) for (let c = 0; c < size; c++) to[k * size + c] = from[k * every * size + c];
        return to;
      };
      if (layer === 'facing' && first) {
        for (const name of ['aCentre', 'aAt', 'aTree']) if (first.geometry.hasAttribute(name)) geometry.setAttribute(name, first.geometry.getAttribute(name));
        const mesh = new InstancedMesh(geometry, material, 0);
        mesh.instanceMatrix = first.instanceMatrix; mesh.instanceColor = first.instanceColor; mesh.count = m;
        mesh.name = first.name; mesh.boundingSphere = first.boundingSphere; mesh.receiveShadow = true; mesh.castShadow = false; mesh.matrixAutoUpdate = false; mesh.visible = false;
        mesh.userData = { ground: false, layer: 'facing', level: levelled };
        first.userData.layer = 'crossed';
        meshes.push(mesh);
        continue;
      }
      const own: [string, Float32Array, number][] = [['aCentre', pick(centres, 3), 3], ['aAt', pick(stands, 4), 4]];
      if (trees) own.push(['aTree', pick(trees, 4), 4]);
      if (thinned) own.push(['aRank', Float32Array.from({ length: n }, (_, k) => k / n), 1]);
      packCards(geometry, own, m);
      const mesh = new InstancedMesh(geometry, material, m);
      mesh.instanceMatrix.setUsage(StaticDrawUsage);
      (mesh.instanceMatrix.array as Float32Array).set(pick(matrices, 16));
      mesh.instanceColor = new InstancedBufferAttribute(pick(colours, 3), 3);
      mesh.name = `cards:${set.kind}`;
      mesh.computeBoundingSphere();
      mesh.receiveShadow = true;
      mesh.castShadow = set.shadow;
      if (halved) firstOfMany(mesh, 0.5);
      mesh.matrixAutoUpdate = false;
      mesh.userData.ground = ground;
      mesh.userData.layer = layer === 'far' ? 'far' : split ? layer : sprigs ? 'sprays' : 'whole';
      if (levelled) mesh.userData.level = levelled;
      if (thinned && layer === 'painted') mesh.userData.thin = m;
      if (options?.reach) mesh.userData.reach = options.reach;
      first ??= mesh;
      meshes.push(mesh);
    }
  }
  if (sprigs) { const shape = set.kind === 'needle' ? boughSprig() : sprigClump(); shape.deleteAttribute('normal'); meshes.push(nearSprigs(set, shape, materialFor('sprigs'))); }
  return meshes;
}

/**
 * What each card of a block has of its own (its crown's centre, where it stands, its tree, its rank), kept together in one buffer, a
 * card at a time, rather than each in a buffer of its own. A graphics card takes eight buffers to a draw at the most (WebGPU's limit),
 * and a card's shape has three or four, its matrices and colours two more; where the picture also keeps how each point moved since
 * the last frame (for a blur of what moves), the matrices of the frame before are one more: with three or four of a card's own besides,
 * nine and ten, the draw could not be made, its trees' leaves were not drawn, and every frame that tried was thrown away whole.
 */
function packCards(geometry: BufferGeometry, own: [string, Float32Array, number][], count: number): InstancedInterleavedBuffer {
  const stride = own.reduce((a, [, , size]) => a + size, 0), packed = new Float32Array(count * stride), buffer = new InstancedInterleavedBuffer(packed, stride);
  let offset = 0;
  for (const [name, from, size] of own) {
    for (let k = 0; k < count; k++) for (let c = 0; c < size; c++) packed[k * stride + offset + c] = from[k * size + c];
    geometry.setAttribute(name, new InterleavedBufferAttribute(buffer, size, offset));
    offset += size;
  }
  return buffer;
}

/**
 * The sprigs of a kind of leaf: one mesh holding those near the eye, and only those. A sprig is a hundred-odd triangles where a
 * painted spray is two, and sprigs are drawn only within `sprigRange`; beyond it each shrinks to a point. They were sorted into
 * blocks of ground as the sprays are, forty-eight metres square, and a block was drawn whole if any of it was within the range:
 * by a wood, fifty thousand sprigs and more than five million triangles in a frame, most of them shrunk to nothing, and as many
 * again in the mirror of a pond. Now the sprigs within the range and a few metres more are gathered into this mesh whenever the eye
 * has gone a few metres from where they were last gathered (the cards are kept sorted into cells of ground, so that only those in
 * the cells about the eye are looked at). It is not drawn into the sun's shadow: that is drawn from far off, where every sprig has
 * shrunk to nothing anyway, and the sprays throw the shade.
 */
function nearSprigs(set: CardSet, base: BufferGeometry, material: MeshStandardNodeMaterial): InstancedMesh {
  const count = set.matrices.length / 16;
  const geometry = new BufferGeometry();
  geometry.setIndex(base.getIndex());
  for (const name of ['position', 'normal', 'uv', 'color']) if (base.getAttribute(name)) geometry.setAttribute(name, base.getAttribute(name));
  // (Each sprig's centre and where it stands, in one buffer: `packCards`.)
  packCards(geometry, [['aCentre', new Float32Array(count * 3), 3], ['aAt', new Float32Array(count * 4), 4]], count);
  const mesh = new InstancedMesh(geometry, material, count);
  mesh.instanceColor = new InstancedBufferAttribute(new Float32Array(count * 3), 3);
  mesh.count = 0;
  mesh.name = `cards:${set.kind}`;
  mesh.frustumCulled = false;
  mesh.receiveShadow = true;
  mesh.castShadow = false;
  mesh.matrixAutoUpdate = false;
  mesh.userData.ground = false;
  mesh.userData.layer = 'sprigs';
  const cells = new Map<string, number[]>();
  for (let i = 0; i < count; i++) {
    const key = `${Math.floor(set.matrices[i * 16 + 12] / NEAR_CELL)},${Math.floor(set.matrices[i * 16 + 14] / NEAR_CELL)}`;
    let list = cells.get(key);
    if (!list) cells.set(key, (list = []));
    list.push(i);
  }
  mesh.userData.near = { set, cells, x: NaN, z: NaN };
  return mesh;
}
/** How large the cells are that sprigs are sorted into; how much further than the range they are gathered; how far the eye goes before they are gathered again. */
const NEAR_CELL = 8, NEAR_MARGIN = 5, NEAR_MOVE = 3.5;

/** Gathers the sprigs near the eye into their mesh, if the eye has gone far enough since they were last gathered. */
function gatherSprigs(mesh: InstancedMesh, eye: { x: number; y: number; z: number }): void {
  const near = mesh.userData.near as { set: CardSet; cells: Map<string, number[]>; x: number; z: number };
  if (Math.hypot(eye.x - near.x, eye.z - near.z) < NEAR_MOVE) return;
  near.x = eye.x; near.z = eye.z;
  const { set, cells } = near, reach = sprigRange + NEAR_MARGIN;
  const matrices = mesh.instanceMatrix.array as Float32Array, colours = mesh.instanceColor!.array as Float32Array;
  // (Each sprig's own, a sprig at a time: its centre, then where it stands and how large it is.)
  const own = (mesh.geometry.getAttribute('aCentre') as InterleavedBufferAttribute).data, oA = own.array as Float32Array, OWN = own.stride;
  let n = 0;
  const c0 = Math.floor((eye.x - reach) / NEAR_CELL), c1 = Math.floor((eye.x + reach) / NEAR_CELL);
  const r0 = Math.floor((eye.z - reach) / NEAR_CELL), r1 = Math.floor((eye.z + reach) / NEAR_CELL);
  for (let cx = c0; cx <= c1; cx++) for (let cz = r0; cz <= r1; cz++) {
    const list = cells.get(`${cx},${cz}`);
    if (!list) continue;
    for (const i of list) {
      const m = set.matrices, x = m[i * 16 + 12], y = m[i * 16 + 13], z = m[i * 16 + 14];
      // (Height counts as well: a crown overhead is as near as one beside the eye.)
      if ((x - eye.x) ** 2 + (y - eye.y) ** 2 + (z - eye.z) ** 2 > reach * reach) continue;
      for (let c = 0; c < 16; c++) matrices[n * 16 + c] = m[i * 16 + c];
      oA[n * OWN + 3] = x; oA[n * OWN + 4] = y; oA[n * OWN + 5] = z;
      oA[n * OWN + 6] = Math.hypot(m[i * 16], m[i * 16 + 1], m[i * 16 + 2]);
      for (let c = 0; c < 3; c++) { colours[n * 3 + c] = set.colours[i * 3 + c]; oA[n * OWN + c] = set.centres[i * 3 + c]; }
      n++;
    }
  }
  mesh.count = n;
  // (Only what was gathered is sent to the graphics card.)
  const send = (a: InstancedBufferAttribute | InstancedInterleavedBuffer, size: number) => { a.clearUpdateRanges(); a.addUpdateRange(0, Math.max(1, n) * size); a.needsUpdate = true; };
  send(mesh.instanceMatrix, 16); send(mesh.instanceColor!, 3); send(own as InstancedInterleavedBuffer, OWN);
}

/** From how near its nearest tree a block of painted trees is drawn as one sheet to a tree, turned to the eye, in metres. */
const FACING = 380;

/**
 * Hides blocks of grass and flowers that are wholly beyond the range at which they are drawn;
 * and, where grass comes in two kinds, blades beyond the blade range and tufts wholly inside it.
 */
export function cullCards(meshes: InstancedMesh[], eye: { x: number; y: number; z: number }): void {
  (leafEye.value as Vector3).set(eye.x, eye.y, eye.z);
  for (const m of meshes) {
    if (m.userData.layer === 'sprigs') { gatherSprigs(m, eye); m.visible = m.count > 0; continue; }
    const s = m.boundingSphere!;
    const d = Math.hypot(s.center.x - eye.x, s.center.y - eye.y, s.center.z - eye.z);
    // (What is laid over what is behind it, `hazy`: the furthest first.)
    if ((m.material as Material).userData.hazy) m.renderOrder = -1 - Math.round(d / 8);
    // (A block of leaves thinned with distance draws only as many of its cards as its nearest point keeps: the rest are shrunk away.)
    if (m.userData.thin) m.count = Math.min(m.userData.thin, Math.ceil(m.userData.thin * leafShare(Math.max(0, d - s.radius)) + 1));
    // Leaves: the sprigs gathered about the eye (above), and the painted sprays unless all of the block is within the sprigs' range.
    if (m.userData.layer === 'sprays') { m.visible = d + s.radius > sprigRange * 0.78; continue; }
    // (Whole trees painted: three sheets crossed near by, one turned to the eye beyond; and what is drawn only so far, not past it.)
    if (m.userData.layer === 'crossed') { m.visible = d - s.radius < FACING; continue; }
    if (m.userData.layer === 'facing') { m.visible = d - s.radius >= FACING; continue; }
    if (m.userData.reach) { m.visible = d - s.radius < m.userData.reach; continue; }
    if (m.userData.layer === 'far') { m.visible = d + s.radius > vegetationRange.value * 0.4 && d - s.radius < vegetationRange.value * FAR_GRASS; continue; }
    if (!m.userData.ground) continue;
    let show = d - s.radius < vegetationRange.value;
    // (With room for the belt in which the two give way to each other, tuft by tuft.)
    if (m.userData.layer === 'blades') show = show && d - s.radius < bladeRange * 1.15;
    else if (m.userData.layer === 'painted') show = show && d + s.radius > bladeRange * 0.25;
    m.visible = show;
  }
}
