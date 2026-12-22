/**
 * The forest as it is mapped: NIBIO's SR16 (nibio.no, open under NLOD), a square of sixteen metres at a time, read from the county's GeoTIFFs as
 * they are served: one row to a strip, deflated, in the large form of the format. Only what those files need of it; anything else is refused by name.
 */
import { readFileSync } from 'node:fs';
import { inflateSync } from 'node:zlib';

/** A piece of one of its layers: the first point's middle, metres east and north, and the first band's values by rows from the north-west; NaN where it has none. */
export interface Layer { east: number; north: number; cell: number; nx: number; ny: number; data: Float32Array }

export function readLayer(file: string, box: { west: number; east: number; south: number; north: number }): Layer {
  const b = readFileSync(file), v = new DataView(b.buffer, b.byteOffset, b.length), big = (at: number) => Number(v.getBigUint64(at, true));
  if (b.toString('latin1', 0, 2) !== 'II' || v.getUint16(2, true) !== 43) throw new Error(`${file}: not a large TIFF`);
  const tags = new Map<number, { type: number; count: number; at: number }>(), dir = big(8), sizes: Record<number, number> = { 1: 1, 2: 1, 3: 2, 4: 4, 12: 8, 16: 8 };
  for (let k = 0, m = big(dir); k < m; k++) {
    const e = dir + 8 + 20 * k, type = v.getUint16(e + 2, true), count = big(e + 4);
    tags.set(v.getUint16(e, true), { type, count, at: (sizes[type] ?? 1) * count > 8 ? big(e + 12) : e + 12 });
  }
  const one = (tag: number, k = 0) => {
    const t = tags.get(tag);
    if (!t) throw new Error(`${file}: no tag ${tag}`);
    return t.type === 12 ? v.getFloat64(t.at + 8 * k, true) : t.type === 16 ? big(t.at + 8 * k) : t.type === 4 ? v.getUint32(t.at + 4 * k, true) : v.getUint16(t.at + 2 * k, true);
  };
  const wide = one(256), high = one(257), bits = one(258), bands = one(277), kind = one(339), cell = one(33550), west = one(33922, 3), top = one(33922, 4), size = bits / 8;
  if (one(259) !== 8 || one(278) !== 1 || one(317) !== 1 || !((bits === 16 && kind === 2) || (bits === 32 && kind === 3))) throw new Error(`${file}: not a layer as SR16's are written`);
  const c0 = Math.max(0, Math.floor((box.west - west) / cell)), c1 = Math.min(wide, Math.ceil((box.east - west) / cell)), r0 = Math.max(0, Math.floor((top - box.north) / cell)), r1 = Math.min(high, Math.ceil((top - box.south) / cell));
  const nx = c1 - c0, ny = r1 - r0, data = new Float32Array(nx * ny).fill(NaN);
  for (let r = 0; r < ny; r++) {
    const at = one(273, r0 + r), count = one(279, r0 + r);
    if (!count) continue;
    const row = inflateSync(b.subarray(at, at + count)), w = new DataView(row.buffer, row.byteOffset, row.length);
    for (let c = 0; c < nx; c++) { const o = (c0 + c) * bands * size, y = bits === 16 ? w.getInt16(o, true) : w.getFloat32(o, true); if (y !== -9999) data[r * nx + c] = y; }
  }
  return { east: west + (c0 + 0.5) * cell, north: top - (r0 + 0.5) * cell, cell, nx, ny, data };
}
