/**
 * What a run's making shares between the generated worlds' tool (`tools/skiRun.ts`) and the real land's (`lyngen/tools/lyngen.ts`): a way
 * followed as a skier would take it, a piste's snow cut and filled into a bench along its line, and a picture written out.
 */
import { deflateSync } from 'node:zlib';
import { RUN } from '../src/core/skiRun';
import { type Grid, gridAt, type SkiSlice } from '../src/core/skiSlice';

/**
 * A way followed a step at a time, as a line of the search's goes: setting off the way given, turning toward a point some way along
 * the way no more sharply than the tightest curve, each step the way nearest that which does not climb.
 */
export function follow(h: (x: number, z: number) => number, guide: [number, number][], heading: number, what: string, longest = RUN.longest, past = false): [number, number][] {
  const from = guide[0];
  const cum = [0];
  for (let i = 1; i < guide.length; i++) cum.push(cum[i - 1] + Math.hypot(guide[i][0] - guide[i - 1][0], guide[i][1] - guide[i - 1][1]));
  const along = (d: number): [number, number] => {
    let i = 1;
    while (i < guide.length - 1 && cum[i] < d) i++;
    const t = Math.min(1, Math.max(0, (d - cum[i - 1]) / (cum[i] - cum[i - 1] || 1)));
    return [guide[i - 1][0] + (guide[i][0] - guide[i - 1][0]) * t, guide[i - 1][1] + (guide[i][1] - guide[i - 1][1]) * t];
  };
  const end = guide[guide.length - 1], turnMost = RUN.step / RUN.bend;
  let [x, z] = from, a = heading, d = 0;
  const out: [number, number][] = [[x, z]];
  while (Math.hypot(end[0] - x, end[1] - z) > RUN.step) {
    if (out.length * RUN.step > longest) throw new Error(`${what}: lost on the way`);
    // (Where along the way it is: the nearest of it a little ahead of where it was; and toward the way some thirty metres on.)
    let near = Infinity;
    for (let k = d; k < Math.min(cum[cum.length - 1], d + 40); k += 2) { const [qx, qz] = along(k), e = Math.hypot(qx - x, qz - z); if (e < near) { near = e; d = k; } }
    // (`past`: done where it has come as far along as the way goes, though some metres to the side of its end: a planned piste's way
    // ends on another piste, across a hillside, where it would not climb the last metres to the very point and went round it for ever.)
    if (past && d >= cum[cum.length - 1] - RUN.step) break;
    const [tx, tz] = along(d + 28), want = Math.atan2(tz - z, tx - x), turn = Math.max(-turnMost, Math.min(turnMost, Math.atan2(Math.sin(want - a), Math.cos(want - a))));
    const here = h(x, z);
    let pick = a, climbs = Infinity, miss = Infinity;
    for (let t = -turnMost; t <= turnMost + 1e-9; t += turnMost / 4) {
      const b = a + t, up = Math.max(0, h(x + Math.cos(b) * RUN.step, z + Math.sin(b) * RUN.step) - here - 0.05), off = Math.abs(t - turn);
      if (up < climbs - 1e-9 || (Math.abs(up - climbs) <= 1e-9 && off < miss)) { climbs = up; miss = off; pick = b; }
    }
    a = pick;
    x += Math.cos(a) * RUN.step; z += Math.sin(a) * RUN.step;
    out.push([x, z]);
  }
  return out;
}

/** How far a point lies from a line, in metres, from its points (a step apart, near enough for which of two lines is nearer). */
export const offLine = (line: [number, number][], x: number, z: number) => { let d = Infinity; for (const [px, pz] of line) d = Math.min(d, (px - x) ** 2 + (pz - z) ** 2); return Math.sqrt(d); };

/**
 * A run's snow cut and filled into a bench along it, as a road is cut along a hillside: across the line, level but for the land's own
 * lean, as much as `most` (eased along the run over sixteen metres either way); out to `half` either side of the line, and beyond, over
 * `bank` metres, back to the snow as it lay, a cut bank above it and a filled one below; eased in over forty metres from `from`. Along
 * the line nothing is changed: each point across the bench is at the line's own height there, but for the lean. The piste then as broad
 * as the bench at least, where it had been held narrow by how steep the land beside the line was. None where a run that parts from it
 * runs beside it, within thirty metres, easing in to sixty. And nothing changed toward a run that
 * parts from it (`others`, their lines): eased back to the snow as it lay by the time it is as near the other's line as its own, where
 * the slices of the two, each with the land of both (`forked`), take the other's snow; else there a step had stood between them.
 */
export function terrace(slice: SkiSlice, o: { from: number; most: number; half: number; bank: number }, others: [number, number][][] = [], profile?: number[]): SkiSlice {
  // (`profile`: the line's heights as they are to be, graded; none, as they lie.)
  const { points: P, step, piste } = slice.run, Hs = profile ?? slice.run.heights, g = slice.snow, d = g.data, natural = Float32Array.from(d), n = P.length;
  const H = (x: number, z: number) => gridAt({ ...g, data: natural }, x, z);
  // (The left of the line at each point, as the piste's edges have it: positive to the left.)
  const left = P.map((_, k) => { const [ax, az] = P[Math.max(0, k - 1)], [bx, bz] = P[Math.min(n - 1, k + 1)], l = Math.hypot(bx - ax, bz - az) || 1; return [(bz - az) / l, -(bx - ax) / l] as [number, number]; });
  const lean = P.map(([px, pz], k) => { const [lx, lz] = left[k], a = 6, v = (H(px + lx * a, pz + lz * a) - H(px - lx * a, pz - lz * a)) / (2 * a); return Number.isNaN(v) ? 0 : v; });
  const most = Math.tan((o.most * Math.PI) / 180), span = Math.round(16 / step);
  const tilt = lean.map((_, k) => { const w = lean.slice(Math.max(0, k - span), k + span + 1), m = w.reduce((a, b) => a + b, 0) / w.length; return Math.max(-most, Math.min(most, m)); });
  // (Only where the run is out on its own (asked, of the shared stretches: "Not on the shares sections"): none while another run that
  // parts from it is within thirty metres of its line, all of it from sixty; and from `from` on.)
  const ease = (u: number) => { const v = Math.max(0, Math.min(1, u)); return v * v * (3 - 2 * v); };
  const apart = P.map(([px, pz]) => (others.length ? Math.min(...others.map((l) => offLine(l, px, pz))) : Infinity));
  const alone = apart.map((_, k) => Math.min(...apart.slice(Math.max(0, k - span), k + span + 1)));
  const on = (k: number) => { const i = Math.max(0, Math.min(n - 1, Math.round(k))); return ease((k * step - o.from) / 40) * ease((alone[i] - 30) / 30); };
  // Each point of the snow at a metre near the line: the nearest of the line to it (as a fraction of the way along its points), and
  // how far to the left of it it is.
  const R = o.half + o.bank + 2, best = new Float32Array(d.length).fill(Infinity), at = new Float32Array(d.length), off = new Float32Array(d.length);
  for (let k = 0; k < n - 1; k++) {
    if (on(k + 1) <= 0) continue;
    const [ax, az] = P[k], [bx, bz] = P[k + 1], dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz || 1;
    const i0 = Math.max(0, Math.floor(Math.min(ax, bx) - R - g.x0)), i1 = Math.min(g.nx - 1, Math.ceil(Math.max(ax, bx) + R - g.x0));
    const j0 = Math.max(0, Math.floor(Math.min(az, bz) - R - g.z0)), j1 = Math.min(g.nz - 1, Math.ceil(Math.max(az, bz) + R - g.z0));
    for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
      const c = j * g.nx + i;
      if (Number.isNaN(d[c])) continue;
      const x = g.x0 + i, z = g.z0 + j, t = Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / l2)), qx = ax + dx * t, qz = az + dz * t, e = Math.hypot(x - qx, z - qz);
      if (e >= best[c]) continue;
      const lx = left[k][0] + (left[k + 1][0] - left[k][0]) * t, lz = left[k][1] + (left[k + 1][1] - left[k][1]) * t;
      best[c] = e; at[c] = k + t; off[c] = (x - qx) * lx + (z - qz) * lz;
    }
  }
  for (let c = 0; c < d.length; c++) {
    if (!(best[c] <= R)) continue;
    const k0 = Math.min(n - 2, Math.floor(at[c])), t = at[c] - k0, w = on(at[c]);
    if (w <= 0) continue;
    const centre = Hs[k0] + (Hs[k0 + 1] - Hs[k0]) * t, lean_ = tilt[k0] + (tilt[k0 + 1] - tilt[k0]) * t, a = Math.abs(off[c]);
    let keep = a <= o.half ? 1 : 1 - ease((a - o.half) / o.bank);
    if (keep > 0 && others.length) { const x = g.x0 + (c % g.nx), z = g.z0 + Math.floor(c / g.nx); keep *= ease((Math.min(...others.map((l) => offLine(l, x, z))) - best[c] - 1) / 12); }
    d[c] = natural[c] + (centre + lean_ * off[c] - natural[c]) * keep * w;
  }
  const broad = piste.map(([r, l], k) => [Math.min(r, -o.half * on(k)), Math.max(l, o.half * on(k))] as [number, number]);
  // (Graded, the line's heights are the bench's along it.)
  return { ...slice, run: { ...slice.run, piste: broad, ...(profile ? { heights: P.map(([x, z], k) => { const v = gridAt(g, x, z); return Number.isNaN(v) ? Hs[k] : v; }) } : {}) } };
}

/** A line's heights as a piste's are graded (`graded` in `tools/skiRun.ts`): falling all the way, `least` degrees at the least, half cut and half filled. */
export function graded(natural: number[], least: number): number[] {
  const fall = RUN.step * Math.tan((least * Math.PI) / 180), cut = natural.slice(), out = natural.slice();
  for (let k = 1; k < cut.length; k++) cut[k] = Math.min(natural[k], cut[k - 1] - fall);
  for (let k = out.length - 2; k >= 0; k--) out[k] = Math.max((cut[k] + natural[k]) / 2, out[k + 1] + fall);
  return out;
}

/**
 * A grid of `a` grown to reach as far as `b` does, on `a`'s own lattice: where only one has land, that one's; where both do, the one
 * whose run's line is nearer (`b`'s where `nearerB`). (The snow at a metre lies on the world's own lattice in every slice; the land
 * about the run, at four metres, on one begun where the slice begins, so `b`'s is read between its points.)
 */
export function grown(a: Grid, b: Grid, nearerB: (x: number, z: number) => boolean | number): Grid {
  const c = a.cell, ax1 = a.x0 + (a.nx - 1) * c, az1 = a.z0 + (a.nz - 1) * c, bx1 = b.x0 + (b.nx - 1) * b.cell, bz1 = b.z0 + (b.nz - 1) * b.cell;
  const x0 = a.x0 - Math.ceil(Math.max(0, a.x0 - b.x0) / c) * c, z0 = a.z0 - Math.ceil(Math.max(0, a.z0 - b.z0) / c) * c;
  const nx = Math.round((ax1 + Math.ceil(Math.max(0, bx1 - ax1) / c) * c - x0) / c) + 1, nz = Math.round((az1 + Math.ceil(Math.max(0, bz1 - az1) / c) * c - z0) / c) + 1;
  const data = new Float32Array(nx * nz).fill(NaN);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = x0 + i * c, z = z0 + j * c, ai = Math.round((x - a.x0) / c), aj = Math.round((z - a.z0) / c);
    const va = ai < 0 || aj < 0 || ai >= a.nx || aj >= a.nz ? NaN : a.data[aj * a.nx + ai], vb = gridAt(b, x, z);
    // (`nearerB` may say how much of `b`'s, 0 to 1, where the two are brought over into one another.)
    const how = Number.isNaN(va) || Number.isNaN(vb) ? 0 : Number(nearerB(x, z));
    data[j * nx + i] = Number.isNaN(va) ? vb : Number.isNaN(vb) ? va : va + (vb - va) * how;
  }
  return { x0, z0, cell: c, nx, nz, data };
}

/**
 * A run's snow evened along its way (told of: "the made run has weird ripples that cause bumpy ride"). A bench is cut square across a line that turns
 * a little at each of its points, four metres apart, and is as high as the line is there: every such turn went out across the piste as a crease,
 * the higher the further from the middle, up to thirty centimetres eight metres out, and was ridden as a washboard. So each point within `half` of the
 * line is the mean of the snow some metres up and down the way from it (`EVEN.along`, and a little to either side), easing back to the snow as it lay
 * over `bank` metres more. Taken always of two points as far to either side of it, so that a slope is left as steep as it was.
 */
const EVEN = { along: 5, across: 1.2, half: 18, bank: 12 };
export function evened(slice: SkiSlice): SkiSlice {
  const { points: P, step } = slice.run, g = slice.snow, was = { ...g, data: Float32Array.from(g.data) }, n = P.length, span = Math.round(16 / step), R = EVEN.half + EVEN.bank;
  // (The way it goes at each point, over sixteen metres either side: not each little turn's.)
  const way = P.map((_, k) => { const a = P[Math.max(0, k - span)], b = P[Math.min(n - 1, k + span)], l = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1; return [(b[0] - a[0]) / l, (b[1] - a[1]) / l]; });
  const best = new Map<number, [number, number]>();
  P.forEach(([px, pz], k) => {
    for (let j = Math.max(0, Math.ceil(pz - R - g.z0)); j <= Math.min(g.nz - 1, pz + R - g.z0); j++) for (let i = Math.max(0, Math.ceil(px - R - g.x0)); i <= Math.min(g.nx - 1, px + R - g.x0); i++) {
      const c = j * g.nx + i, d = Math.hypot(g.x0 + i - px, g.z0 + j - pz), had = best.get(c);
      if (d <= R && !Number.isNaN(g.data[c]) && (!had || d < had[0])) best.set(c, [d, k]);
    }
  });
  const by: [number, number, number][] = [];
  for (let a = 0; a <= 3 * EVEN.along; a++) for (let b = -2; b <= 2; b++) if (a > 0 || b > 0) by.push([a, b, Math.exp(-0.5 * ((a / EVEN.along) ** 2 + (b / EVEN.across) ** 2))]);
  for (const [c, [d, k]] of best) {
    const x = g.x0 + (c % g.nx), z = g.z0 + Math.floor(c / g.nx), [ux, uz] = way[k], here = was.data[c];
    let sum = here, all = 1;
    for (const [a, b, w] of by) {
      const ox = ux * a - uz * b, oz = uz * a + ux * b, p = gridAt(was, x + ox, z + oz), q = gridAt(was, x - ox, z - oz);
      if (p === p && q === q) { sum += (p + q) * w; all += 2 * w; }
    }
    const t = Math.max(0, Math.min(1, (d - EVEN.half) / EVEN.bank));
    g.data[c] = here + (sum / all - here) * (1 - t * t * (3 - 2 * t));
  }
  return { ...slice, run: { ...slice.run, heights: P.map(([x, z], k) => { const v = gridAt(g, x, z); return Number.isNaN(v) ? slice.run.heights[k] : v; }) } };
}

/** A PNG of RGB pixels. */
export function png(w: number, h: number, rgb: Uint8Array): Buffer {
  const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
  const crc = (b: Buffer) => { let c = 0xffffffff; for (const x of b) c = crcTable[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
  const chunk = (type: string, data: Buffer) => { const t = Buffer.from(type), len = Buffer.alloc(4), c = Buffer.alloc(4); len.writeUInt32BE(data.length); c.writeUInt32BE(crc(Buffer.concat([t, data]))); return Buffer.concat([len, t, data, c]); };
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) { raw[y * (w * 3 + 1)] = 0; Buffer.from(rgb.buffer, rgb.byteOffset + y * w * 3, w * 3).copy(raw, y * (w * 3 + 1) + 1); }
  const head = Buffer.alloc(13); head.writeUInt32BE(w, 0); head.writeUInt32BE(h, 4); head[8] = 8; head[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
