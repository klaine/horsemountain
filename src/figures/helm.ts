import { BufferAttribute, BufferGeometry, Color, SphereGeometry, Vector3 } from 'three';

/**
 * The rider's head: an open steel helmet over a close hood of cloth, and a cowl wound about the neck.
 *
 * The hood had been the head's own skin lifted off it, as the other garments are: a bald red cap with the ears swelling in it, torn along
 * the mesh's own edges about the face, with scraps of it across the mouth. These are surfaces of their own instead, laid round the head
 * by its measure (how broad and how deep it is at each height), with a smooth edge about the face; the head under them is drawn whole.
 */

/** A piece of it: its shape in the model's frame, its colour, what it is made of, and the bones each point of it moves with. */
export interface HelmPart { geo: BufferGeometry; colour: (p: Vector3) => Color; of: 'cloth' | 'steel'; weights: (p: Vector3) => [string, number][] }

export interface HelmLook { cloth: number; steel: number; trim: number; leather: number }

const mix = (a: number, b: number, t: number) => a + (b - a) * t;
const smooth = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
const grain = (p: Vector3) => { const h = Math.sin(p.x * 291.7 + p.y * 137.3 + p.z * 353.1) * 43758.5453; return h - Math.floor(h); };

/** A sheet of `rows` by `cols` squares, each point given by how far along it is each way; facing the way its points go round. */
function sheet(rows: number, cols: number, at: (v: number, u: number) => Vector3): BufferGeometry {
  const pos: number[] = [], index: number[] = [];
  for (let r = 0; r <= rows; r++) for (let c = 0; c <= cols; c++) pos.push(...at(r / rows, c / cols).toArray());
  for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) { const a = r * (cols + 1) + c, b = a + 1, d = a + cols + 1, e = d + 1; index.push(a, d, b, b, d, e); }
  const geo = new BufferGeometry();
  geo.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3));
  geo.setIndex(index);
  geo.computeVertexNormals();
  // (Where it comes round to where it began, its two edges share their normals, so that no crease shows down the join.)
  const N = geo.getAttribute('normal'), P = geo.getAttribute('position'), a = new Vector3(), b = new Vector3();
  for (let r = 0; r <= rows; r++) {
    const i = r * (cols + 1), j = i + cols;
    if (a.fromBufferAttribute(P, i).distanceToSquared(b.fromBufferAttribute(P, j)) > 1e-10) continue;
    a.fromBufferAttribute(N, i).add(b.fromBufferAttribute(N, j)).normalize();
    N.setXYZ(i, a.x, a.y, a.z); N.setXYZ(j, a.x, a.y, a.z);
  }
  return geo;
}

/** A round cord along a line of points, `r` thick (or so thick at each), closed on itself or not. */
function cord(line: Vector3[], r: number | ((t: number) => number), closed: boolean, sides = 7, flat = 1): BufferGeometry {
  const n = line.length;
  return sheet(closed ? n : n - 1, sides, (v, u) => {
    const i = Math.round(v * (closed ? n : n - 1)), at = line[i % n];
    const before = line[closed ? (i - 1 + n) % n : Math.max(0, i - 1)], after = line[closed ? (i + 1) % n : Math.min(n - 1, i + 1)];
    const along = after.clone().sub(before).normalize(), out = new Vector3(at.x, 0, at.z).normalize();
    const side = out.clone().addScaledVector(along, -out.dot(along)).normalize(), up = along.clone().cross(side);
    const th = -u * Math.PI * 2, k = typeof r === 'number' ? r : r(v);
    return at.clone().addScaledVector(side, Math.cos(th) * k * flat).addScaledVector(up, Math.sin(th) * k);
  });
}

/**
 * Made for a head: `points`, those of the body's skin the head and the neck move, `head`, the head's joint, and `base`, the height the
 * cowl lies at, about the foot of the neck.
 */
export function makeHelm(points: Vector3[], head: Vector3, base: number, look: HelmLook): HelmPart[] {
  const top = Math.max(...points.map((p) => p.y)), tall = top - head.y;
  /** How far the head stands out at a height, to the side, before and behind. */
  const across = (y: number) => {
    let w = 0.03, f = -1, b = 1;
    for (const p of points) if (Math.abs(p.y - y) < 0.022) { w = Math.max(w, Math.abs(p.x)); f = Math.max(f, p.z); b = Math.min(b, p.z); }
    return { w, f, b };
  };
  const brow = head.y + tall * 0.64, chin = Math.min(...points.filter((p) => p.z > head.z + 0.07).map((p) => p.y));
  const skull = [0.62, 0.7, 0.78].map((k) => across(head.y + tall * k)).reduce((a, q) => ({ w: Math.max(a.w, q.w), f: Math.max(a.f, q.f), b: Math.min(a.b, q.b) }));
  const parts: HelmPart[] = [];
  const onHead = (): [string, number][] => [['Head', 1]];
  const tint = (hex: number, by: number) => (p: Vector3) => new Color(hex).multiplyScalar(1 + by * (grain(p) * 2 - 1));

  // The helmet: a skull of steel drawn up a little to its crown, lower over the ears and lower still behind, where it turns out from the neck.
  const midZ = (skull.f + skull.b) / 2, W = skull.w + 0.02, D = (skull.f - skull.b) / 2 + 0.022, H = top - brow + 0.03;
  const rimAt = (th: number) => { const c = Math.cos(th); return c > 0 ? mix(-0.05, 0.006, smooth(0.2, 0.75, c)) : mix(-0.05, -0.078, smooth(0, 1, -c)); };
  /** The helmet's surface, round it by `th` (before at none) and from its crown (0) to its rim (1), standing `lift` off. */
  const shell = (th: number, v: number, lift = 0) => {
    const rim = rimAt(th), s = Math.sin(th), c = Math.cos(th);
    const a = v * (Math.PI / 2), round = Math.pow(Math.sin(a), 0.92), high = Math.max(0, Math.cos(a));
    // (Above the brow the dome; below it, a skirt that falls straight and turns out, more behind.)
    const y = mix(rim, H, Math.pow(high, 1.06)), out = 1 + (0.03 + 0.09 * smooth(0.1, 1, -c)) * smooth(0.02, -0.07, y);
    const crest = 1 + 0.018 * Math.exp(-((s / 0.12) ** 2)) * smooth(0, 0.5, v);
    return new Vector3(s * (W * round * out * crest + lift), brow + y + lift * high, midZ + c * (D * round * out * crest + lift));
  };
  const steel = (p: Vector3) => {
    // (Hammered by hand and worn: a little uneven, darker down by the rim, where it is not rubbed.)
    const dint = 0.5 + 0.5 * Math.sin(p.x * 83 + Math.sin(p.y * 61) * 2) * Math.sin(p.z * 71 + p.y * 47);
    return new Color(look.steel).multiplyScalar(0.8 + 0.14 * dint + 0.05 * grain(p) + 0.08 * smooth(brow - 0.05, brow + H, p.y));
  };
  parts.push({ geo: sheet(16, 44, (v, u) => shell(u * Math.PI * 2, v)), colour: steel, of: 'steel', weights: onHead });
  parts.push({ geo: sheet(10, 44, (v, u) => shell(-u * Math.PI * 2, 0.55 + 0.45 * v, -0.006)), colour: () => new Color(look.leather).multiplyScalar(0.6), of: 'cloth', weights: onHead });
  const ringOf = (v: number, lift: number, n = 44) => Array.from({ length: n }, (_, i) => shell((i / n) * Math.PI * 2, v, lift));
  parts.push({ geo: cord(ringOf(1, -0.001), 0.0048, true), colour: tint(look.trim, 0.08), of: 'steel', weights: onHead });
  // A band about the brow, and one over the crown from before to behind, riveted.
  const bandAt = (v: number) => { const t = Math.min(1, Math.max(0, v)); return mix(0.76, 0.955, t); };
  parts.push({ geo: sheet(5, 44, (v, u) => shell(u * Math.PI * 2, bandAt((v - 0.2) / 0.6), v === 0 || v === 1 ? 0 : 0.0042)), colour: tint(look.trim, 0.07), of: 'steel', weights: onHead });
  const over = (t: number) => { const a = t * 2 - 1; return { th: a < 0 ? 0 : Math.PI, v: Math.abs(a) * 0.8 }; };
  parts.push({
    geo: sheet(26, 6, (v, u) => {
      const { th, v: down } = over(v), p = shell(th, down, 0), w = 1 - u * 2;
      const lift = u === 0 || u === 1 ? -0.001 : 0.0045 + 0.007 * (1 - Math.abs(w) * 1.4 > 0 ? 1 - Math.abs(w) * 1.4 : 0);
      const n = new Vector3(0, (p.y - brow) / (H * H), (p.z - midZ) / (D * D)).normalize();
      return p.addScaledVector(n, lift).add(new Vector3(w * 0.0135, -(w * w) * 0.0012, 0));
    }), colour: tint(look.trim, 0.07), of: 'steel', weights: onHead,
  });
  for (let i = 0; i < 16; i++) {
    const p = shell(((i + 0.5) / 16) * Math.PI * 2, bandAt(0.5), 0.0045);
    parts.push({ geo: new SphereGeometry(0.0042, 6, 4).translate(p.x, p.y, p.z), colour: () => new Color(look.steel), of: 'steel', weights: onHead });
  }

  // The hood under it: round the head and the neck, open before the face from the brow to under the chin.
  const low = base - 0.03, high = brow + 0.03, rows = 26;
  const slices = Array.from({ length: rows + 1 }, (_, r) => across(mix(high, low, r / rows)));
  // (Below the last of the head's own points there is nothing to measure by: as wide as the row above.)
  slices.forEach((q, r) => { if (q.f < q.b && r > 0) slices[r] = { ...slices[r - 1] }; });
  // (The neck, which slopes, measured no broader than a little past the jaw: lower, it is the shoulders that are met with, not it.)
  const jaw = across(chin + 0.03);
  for (let r = 0; r <= rows; r++) { const y = mix(high, low, r / rows), s = slices[r]; s.w = Math.min(s.w, jaw.w + 0.012); if (y < chin) { s.f = Math.min(s.f, jaw.f - 0.03); s.b = Math.max(s.b, jaw.b - 0.05); } }
  for (let pass = 0; pass < 4; pass++) for (const k of ['w', 'f', 'b'] as const) { const was = slices.map((s) => s[k]); slices.forEach((s, r) => { s[k] = (was[Math.max(0, r - 1)] + 2 * was[r] + was[Math.min(rows, r + 1)]) / 4; }); }
  const sliceAt = (y: number) => { const t = Math.min(rows, Math.max(0, ((high - y) / (high - low)) * rows)), i = Math.min(rows - 1, Math.floor(t)), f = t - i, a = slices[i], b = slices[i + 1]; return { w: mix(a.w, b.w, f), f: mix(a.f, b.f, f), b: mix(a.b, b.b, f) }; };
  const hoodAt = (th: number, y: number, lift = 0) => {
    const q = sliceAt(y), off = 0.011 + lift - 0.016 * smooth(brow - 0.04, brow + 0.005, y), s = Math.sin(th), c = Math.cos(th), mid = (q.f + q.b) / 2 - 0.004, deep = (q.f - q.b) / 2;
    // (Squarer than round before, as the cheeks are; and a few soft folds where it is gathered at the neck.)
    const fold = 0.0035 * Math.sin(th * 9 + y * 60) * smooth(chin + 0.02, chin - 0.05, y);
    return new Vector3(s * (q.w + off + fold), y, mid + c * (deep + off + fold));
  };
  /** How far round from before the hood's edge stands at a height: open by the face, drawn in under the chin. */
  const openAt = (y: number) => 0.98 * Math.sqrt(smooth(chin - 0.012, chin + 0.075, y));
  const cloth = tint(look.cloth, 0.06);
  const byNeck = (p: Vector3): [string, number][] => { const t = smooth(chin + 0.03, chin - 0.05, p.y), d = smooth(base + 0.04, base - 0.02, p.y) * 0.6; return [['Head', 1 - t], ['neck_01', t * (1 - d)], ['spine_03', t * d]]; };
  parts.push({ geo: sheet(rows, 40, (v, u) => { const y = mix(high, low, v), o = openAt(y); return hoodAt(mix(o, Math.PI * 2 - o, u), y); }), colour: cloth, of: 'cloth', weights: byNeck });
  // (Its hem about the face, turned over and sewn.)
  const hem: Vector3[] = [];
  for (let i = 0; i <= 40; i++) { const k = i / 20 - 1, y = mix(chin - 0.012, brow + 0.01, Math.pow(Math.abs(k), 1.5)), o = openAt(y); hem.push(hoodAt(k < 0 ? -o : o, y, 0.001)); }
  parts.push({ geo: cord(hem, 0.0055, false, 6), colour: (p) => cloth(p).multiplyScalar(0.8), of: 'cloth', weights: byNeck });
  // The helmet's strap, down each cheek by the hood's edge and under the chin.
  for (const side of [-1, 1]) {
    const strap: Vector3[] = [];
    for (let i = 0; i <= 14; i++) { const t = i / 14, y = mix(brow - 0.045, chin - 0.012, Math.pow(t, 0.8)); strap.push(hoodAt(side * mix(1.32, 0.0, t * t), y, 0.004)); }
    parts.push({ geo: cord(strap, 0.0075, false, 6, 0.35), colour: tint(look.leather, 0.06), of: 'cloth', weights: byNeck });
  }

  // The cowl: the hood's skirts wound about the neck, in two loose rolls, over where the mantle ends.
  const foot = across(base);
  for (const [y0, fat, wide, turn] of [[base + 0.012, 0.04, 0.05, 0], [base + 0.052, 0.03, 0.024, 2.1]] as const) {
    const line = Array.from({ length: 40 }, (_, i) => {
      const th = (i / 40) * Math.PI * 2, s = Math.sin(th), c = Math.cos(th), w = Math.min(foot.w, jaw.w + 0.02) + wide;
      const f = Math.min(foot.f, jaw.f - 0.035) + wide, b = Math.max(foot.b, jaw.b - 0.035) - wide;
      return new Vector3(s * w, y0 - 0.022 * c + 0.005 * Math.sin(th * 3 + turn), (f + b) / 2 + c * ((f - b) / 2));
    });
    const roll = cord(line, (v) => fat * (1 + 0.13 * Math.sin(v * Math.PI * 10 + turn) + 0.07 * Math.sin(v * Math.PI * 26 + turn * 2)), true, 12);
    parts.push({ geo: roll, colour: (p) => cloth(p).multiplyScalar(0.92 + 0.12 * Math.sin(p.x * 60 + p.y * 90)), of: 'cloth', weights: () => [['neck_01', 0.55], ['spine_03', 0.45]] });
  }
  return parts;
}
