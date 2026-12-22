/**
 * What lies on a surveyed land besides its woods (asked: "Can you find some kind of info on glaciers? Should we have different material for
 * those?", "possible farmfields sources from real source could be nice", "And maybe something on buildings?"), as the land's tool writes it and
 * the game reads it: its glaciers and its fields, on a lattice, and its buildings, one by one. Lyngen's are written by `lyngen/tools/dressing.ts`.
 */
export interface RealGround {
  x0: number; z0: number; cell: number; nx: number; nz: number;
  /** How far inside a glacier's or a field's edge a point lies, half metres past 128, fewer outside; nought, near none. Which of the two, its height says (`ICE_ABOVE`). */
  edge: Uint8Array;
  /** On ice, how far it is broken up, of 255; on a field, which it is: from `TILLED` one that is tilled, under it one that is grazed. */
  kind: Uint8Array;
}
/** Glaciers lie above this height, metres, and fields below it: the tool sees to it that they do. */
export const ICE_ABOVE = 300;
export const TILLED = 128;
const HEAD = 20;

export function packGround(g: RealGround): Uint8Array {
  const n = g.nx * g.nz, out = new Uint8Array(HEAD + 2 * n), v = new DataView(out.buffer);
  [g.x0, g.z0, g.cell, g.nx, g.nz].forEach((a, k) => v.setInt32(4 * k, a, true));
  out.set(g.edge, HEAD); out.set(g.kind, HEAD + n);
  return out;
}
export function unpackGround(b: Uint8Array): RealGround {
  const v = new DataView(b.buffer, b.byteOffset, b.length), [x0, z0, cell, nx, nz] = [0, 1, 2, 3, 4].map((k) => v.getInt32(4 * k, true)), n = nx * nz;
  if (b.length !== HEAD + 2 * n) throw new Error('not a ground');
  return { x0, z0, cell, nx, nz, edge: b.slice(HEAD, HEAD + n), kind: b.slice(HEAD + n) };
}

/** What a building is, as it is drawn: each a shape of its own (`slopeHouses.ts`). */
export const HOUSE = { home: 0, shed: 1, cabin: 2, barn: 3, hall: 4, church: 5, bales: 6 } as const;
/** A building: its middle and its floor's height; which way its ridge runs (radians from x toward z); its length along that, its breadth and its height to the eaves, metres; its paint (`slopeHouses.ts`). */
export interface House { x: number; y: number; z: number; way: number; long: number; broad: number; tall: number; kind: number; paint: number }
const EACH = 16;

export function packHouses(list: House[]): Uint8Array {
  const out = new Uint8Array(EACH * list.length), v = new DataView(out.buffer);
  list.forEach((h, k) => {
    const o = k * EACH;
    v.setInt32(o, Math.round(h.x * 10), true); v.setInt32(o + 4, Math.round(h.z * 10), true); v.setInt16(o + 8, Math.round(h.y * 10), true);
    v.setUint8(o + 10, Math.round((((h.way / Math.PI) % 2) + 2) * 128) & 255);
    v.setUint8(o + 11, Math.round(h.long * 4)); v.setUint8(o + 12, Math.round(h.broad * 4)); v.setUint8(o + 13, Math.round(h.tall * 10)); v.setUint8(o + 14, h.kind); v.setUint8(o + 15, h.paint);
  });
  return out;
}
export function unpackHouses(b: Uint8Array): House[] {
  if (b.length % EACH) throw new Error('not houses');
  const v = new DataView(b.buffer, b.byteOffset, b.length);
  return Array.from({ length: b.length / EACH }, (_, k) => {
    const o = k * EACH;
    return { x: v.getInt32(o, true) / 10, z: v.getInt32(o + 4, true) / 10, y: v.getInt16(o + 8, true) / 10, way: (v.getUint8(o + 10) / 128) * Math.PI, long: v.getUint8(o + 11) / 4, broad: v.getUint8(o + 12) / 4, tall: v.getUint8(o + 13) / 10, kind: v.getUint8(o + 14), paint: v.getUint8(o + 15) };
  });
}
