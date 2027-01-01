/**
 * A height survey read from the GeoTIFFs Kartverket serves (hoydedata.no): one band of 32-bit floats in tiles, plain or packed by LZW,
 * which is all their service writes; or in strips, each number told as what it is over the one before it (LVermGeoRP's, `ahr/tools/ahr.ts`).
 * Only what those files need of the format; anything else is refused by name, not misread.
 */
import { existsSync, readFileSync } from 'node:fs';
import type { Grid } from '../../src/core/skiSlice';

/** Heights on a lattice, x east and z south of an origin: the first point's place, the spacing, how many each way, by rows from the north-west. */
export interface Heights { x0: number; z0: number; cell: number; nx: number; nz: number; data: Float32Array }
export const deg = (r: number) => (r * 180) / Math.PI;

/** LZW as TIFF has it: codes of nine to twelve bits, highest bit first, the width growing one code early. */
function unLzw(src: Uint8Array, size: number): Uint8Array {
  const out = new Uint8Array(size), from = new Int32Array(4096), long = new Int32Array(4096);
  let n = 0, bits = 0, held = 0, width = 9, next = 258, prevAt = -1, prevLong = 0;
  for (let i = 0; ;) {
    while (held < width) { if (i >= src.length) return out; bits = ((bits << 8) | src[i++]) >>> 0; held += 8; }
    const code = (bits >>> (held - width)) & ((1 << width) - 1);
    held -= width; bits &= (1 << held) - 1;
    if (code === 257) return out;
    if (code === 256) { width = 9; next = 258; prevAt = -1; continue; }
    // (Each entry is a stretch of what is already written: the one before it, and the byte that follows it there.)
    const start = n;
    if (code < 256) out[n++] = code;
    else {
      if (code >= next && !(code === next && prevAt >= 0)) throw new Error('LZW: a code before it was made');
      const a = code < next ? from[code] : prevAt, l = code < next ? long[code] : prevLong + 1;
      for (let k = 0; k < l && n < size; k++) out[n++] = out[a + k];
    }
    if (prevAt >= 0 && next < 4096) { from[next] = prevAt; long[next] = prevLong + 1; next++; }
    // (The table as the writer had it when it chose the next code's width.)
    width = next >= 2047 ? 12 : next >= 1023 ? 11 : next >= 511 ? 10 : 9;
    prevAt = start; prevLong = n - start;
    if (n >= size) return out;
  }
}

/** One GeoTIFF: its heights, and where its first point's middle lies, metres east and north. */
export function readTiff(file: string): { east: number; north: number; cell: number; nx: number; ny: number; data: Float32Array } {
  const b = readFileSync(file), little = b.toString('latin1', 0, 2) === 'II', v = new DataView(b.buffer, b.byteOffset, b.length);
  if (v.getUint16(2, little) !== 42) throw new Error(`${file}: not a TIFF`);
  const tags = new Map<number, number[]>(), dir = v.getUint32(4, little), sizes: Record<number, number> = { 1: 1, 3: 2, 4: 4, 12: 8 };
  for (let k = 0, m = v.getUint16(dir, little); k < m; k++) {
    const e = dir + 2 + 12 * k, type = v.getUint16(e + 2, little), count = v.getUint32(e + 4, little), size = sizes[type];
    if (!size) continue;
    const at = size * count > 4 ? v.getUint32(e + 8, little) : e + 8;
    tags.set(v.getUint16(e, little), Array.from({ length: count }, (_, i) => (type === 12 ? v.getFloat64(at + 8 * i, little) : type === 4 ? v.getUint32(at + 4 * i, little) : type === 3 ? v.getUint16(at + 2 * i, little) : v.getUint8(at + i))));
  }
  const one = (tag: number, or?: number) => { const g = tags.get(tag)?.[0] ?? or; if (g === undefined) throw new Error(`${file}: no tag ${tag}`); return g; };
  const nx = one(256), ny = one(257), pack = one(259, 1), strips = tags.has(273), over = one(317, 1), tw = strips ? nx : one(322), th = strips ? one(278) : one(323), offs = tags.get(strips ? 273 : 324)!, counts = tags.get(strips ? 279 : 325)!, scale = tags.get(33550), tie = tags.get(33922);
  if (one(258) !== 32 || one(339, 1) !== 3 || one(277, 1) !== 1 || (over !== 1 && over !== 2) || (pack !== 1 && pack !== 5) || !scale || !tie) throw new Error(`${file}: not heights as the surveys read here are written`);
  const data = new Float32Array(nx * ny), across = Math.ceil(nx / tw);
  offs.forEach((off, k) => {
    // (A square of it that is all sea is left out of the file: nought.)
    if (!counts[k]) return;
    const packed = b.subarray(off, off + counts[k]), raw = pack === 5 ? unLzw(packed, tw * th * 4) : packed, r = new DataView(raw.buffer, raw.byteOffset, raw.length), x = (k % across) * tw, y = Math.floor(k / across) * th;
    if (over === 2) for (let j = 0; j < th; j++) for (let i = 1; i < tw; i++) { const o = (j * tw + i) * 4; r.setUint32(o, (r.getUint32(o, little) + r.getUint32(o - 4, little)) >>> 0, little); }
    for (let j = 0; j < th && y + j < ny; j++) for (let i = 0; i < tw && x + i < nx; i++) data[(y + j) * nx + x + i] = r.getFloat32((j * tw + i) * 4, little);
  });
  return { east: tie[3] + scale[0] / 2, north: tie[4] - scale[1] / 2, cell: scale[0], nx, ny, data };
}

/** The survey in a folder, four rows of four tiles at a metre as one, the country at sixteen and at four, and the mountains beyond it at eighty; about an origin given in metres east and north. */
export function survey(folder: string, [east, north]: [number, number]): { near: Heights; far: Heights; wide: Heights; four: Heights; north: Heights; south: Heights } {
  const wide = readTiff(`${folder}/dtm16_far.tif`), widest = readTiff(`${folder}/dtm80_ring_s.tif`), T = 2048, near: Heights = { x0: 0, z0: 0, cell: 1, nx: 4 * T, nz: 4 * T, data: new Float32Array(16 * T * T) };
  for (let r = 0; r < 4; r++) for (let c = 0; c < 4; c++) {
    const t = readTiff(`${folder}/dtm1_r${r}c${c}.tif`);
    if (t.nx !== T || t.ny !== T || t.cell !== 1) throw new Error(`tile r${r}c${c}: not ${T} m at a metre`);
    if (!r && !c) { near.x0 = Math.floor(t.east - east); near.z0 = Math.floor(north - t.north); }
    else if (Math.floor(t.east - east) !== near.x0 + c * T || Math.floor(north - t.north) !== near.z0 + r * T) throw new Error(`tile r${r}c${c}: not where it should lie`);
    for (let j = 0; j < T; j++) near.data.set(t.data.subarray(j * T, (j + 1) * T), (r * T + j) * near.nx + c * T);
  }
  for (const d of [near.data, wide.data, widest.data]) for (const y of d) if (!(y > -50 && y < 2500)) throw new Error(`a height of ${y} m in the survey`);
  const about = (t: ReturnType<typeof readTiff>): Heights => ({ x0: t.east - east, z0: north - t.north, cell: t.cell, nx: t.nx, nz: t.ny, data: t.data });
  // (At four, all of it as one sheet, where it was written so.)
  if (existsSync(`${folder}/dtm4.tif`)) { const all = about(readTiff(`${folder}/dtm4.tif`)); for (const y of all.data) if (!(y > -50 && y < 2500)) throw new Error(`a height of ${y} m in the survey`); return { near, far: about(wide), wide: about(widest), four: all, north: all, south: all }; }
  // (At four, in four tiles from the north-west.)
  let four: Heights | null = null;
  for (const [name, c, r] of [['nw', 0, 0], ['ne', 1, 0], ['sw', 0, 1], ['se', 1, 1]] as const) {
    const t = about(readTiff(`${folder}/dtm4_${name}.tif`)), n = t.nx;
    four ??= { x0: t.x0, z0: t.z0, cell: t.cell, nx: 2 * n, nz: 2 * n, data: new Float32Array(4 * n * n) };
    if (t.nz !== n || t.cell !== 4 || t.x0 !== four.x0 + c * n * 4 || t.z0 !== four.z0 + r * n * 4) throw new Error(`dtm4_${name}: not where it should lie`);
    for (let j = 0; j < n; j++) four.data.set(t.data.subarray(j * n, (j + 1) * n), (r * n + j) * four.nx + c * n);
  }
  for (const y of four!.data) if (!(y > -50 && y < 2500)) throw new Error(`a height of ${y} m in the survey`);
  // (And at four again, all the peninsula to its north, seven rows of four; and to its south, three.)
  const sheets = (name: string, rows: number): Heights => {
    let all: Heights | null = null;
    for (let r = 0; r < rows; r++) for (let c = 0; c < 4; c++) {
      const t = about(readTiff(`${folder}/${name}_r${r}c${c}.tif`));
      all ??= { x0: t.x0, z0: t.z0, cell: 4, nx: 4 * t.nx, nz: rows * t.nz, data: new Float32Array(4 * rows * t.nx * t.nz) };
      if (t.nx * 4 !== all.nx || t.nz * rows !== all.nz || t.cell !== 4 || t.x0 !== all.x0 + c * t.nx * 4 || t.z0 !== all.z0 + r * t.nz * 4) throw new Error(`${name}_r${r}c${c}: not where it should lie`);
      for (let j = 0; j < t.nz; j++) for (let i = 0; i < t.nx; i++) { const y = t.data[j * t.nx + i]; if (!(y > -50 && y < 2500)) throw new Error(`${name}_r${r}c${c}: a height of ${y} m`); all.data[(r * t.nz + j) * all.nx + c * t.nx + i] = y; }
    }
    return all!;
  };
  return { near, far: about(wide), wide: about(widest), four: four!, north: sheets('dtm4n', 7), south: sheets('dtm4s', 3) };
}

/** A height between the four points about a place, its edge carried on past it. */
export function sampler(g: Heights, x: number, z: number): number {
  const fx = Math.max(0, Math.min(g.nx - 1.001, (x - g.x0) / g.cell)), fz = Math.max(0, Math.min(g.nz - 1.001, (z - g.z0) / g.cell)), i = Math.floor(fx), j = Math.floor(fz), u = fx - i, v = fz - j, k = j * g.nx + i, d = g.data;
  return (d[k] * (1 - u) + d[k + 1] * u) * (1 - v) + (d[k + g.nx] * (1 - u) + d[k + g.nx + 1] * u) * v;
}

const eased = (t: number) => { const u = Math.max(0, Math.min(1, t)); return u * u * (3 - 2 * u); };

/**
 * What the ground as it was measured has over the ground smoothed, `soft`, where it is a face or a crest (asked: "bring back some more
 * lifelikeness then to the 4m area with the smoothed peaks"): smoothing is for snow, which lies on neither, and it took a metre and a
 * half off half the crests, and thirteen off one. A crest at its highest within two metres, or a lattice of four metres steps over it.
 */
export function sharper(g: Grid, x: number, z: number, soft: number): number {
  const i = Math.round(x - g.x0), j = Math.round(z - g.z0);
  if (i < 12 || j < 12 || i >= g.nx - 12 || j >= g.nz - 12) return 0;
  // (Asked at every metre of a land: nothing made for it on the way.)
  const d = g.data, n = g.nx, k = j * n + i, y = d[k];
  const face = eased((Math.hypot(d[k + 4] - d[k - 4], d[k + 4 * n] - d[k - 4 * n]) / 8 - 0.75) / 0.35);
  const proud = y - Math.min(Math.max(d[k + 10], d[k - 10]), Math.max(d[k + 10 * n], d[k - 10 * n]), Math.max(d[k + 7 * n + 7], d[k - 7 * n - 7]), Math.max(d[k - 7 * n + 7], d[k + 7 * n - 7])), crest = eased((proud - 1.5) / 2.5);
  if (!face && !crest) return 0;
  let top = y;
  if (crest) for (let b = -2; b <= 2; b++) for (let a = -2; a <= 2; a++) top = Math.max(top, d[k + b * n + a]);
  return Math.max(face, crest) * (y + (top - y) * crest - soft);
}
