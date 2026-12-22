/**
 * A real forest, as it is mapped (asked: "Do the public sources contain info on where and which trees/plants actually grow?"): on a lattice of
 * sixteen metres over the land, what tree a square is mostly of, how high its tallest stand and how much of the ground their crowns cover.
 * Lyngen's is NIBIO's SR16, written by `lyngen/tools/lyngen.ts` and read by the game, which plants its trees by it (`treesIn`).
 */
export interface RealWoods {
  x0: number; z0: number; cell: number; nx: number; nz: number;
  /** What a square is mostly of (`TREES`) in the high two bits, and how high its trees stand, in half metres, in the rest; nought, no forest. */
  trees: Uint8Array;
  /** How much of it their crowns cover, in fifteenths. */
  crowns: Uint8Array;
}
export const TREES = { none: 0, spruce: 1, pine: 2, leaved: 3 } as const;
const HEAD = 20;

/** Packed, before it is compressed: where it lies, and the two after one another, the crowns two squares to a byte. */
export function packWoods(w: RealWoods): Uint8Array {
  const n = w.nx * w.nz, out = new Uint8Array(HEAD + n + ((n + 1) >> 1)), v = new DataView(out.buffer);
  [w.x0, w.z0, w.cell, w.nx, w.nz].forEach((a, k) => v.setInt32(4 * k, a, true));
  out.set(w.trees, HEAD);
  for (let k = 0; k < n; k++) out[HEAD + n + (k >> 1)] |= w.crowns[k] << (k & 1 ? 4 : 0);
  return out;
}
export function unpackWoods(b: Uint8Array): RealWoods {
  const v = new DataView(b.buffer, b.byteOffset, b.length), [x0, z0, cell, nx, nz] = [0, 1, 2, 3, 4].map((k) => v.getInt32(4 * k, true)), n = nx * nz;
  if (b.length !== HEAD + n + ((n + 1) >> 1)) throw new Error('not a forest');
  const crowns = new Uint8Array(n);
  for (let k = 0; k < n; k++) crowns[k] = (b[HEAD + n + (k >> 1)] >> (k & 1 ? 4 : 0)) & 15;
  return { x0, z0, cell, nx, nz, trees: b.slice(HEAD, HEAD + n), crowns };
}
/** The square a point lies in, or -1, off the lattice. */
export function squareOf(w: RealWoods, x: number, z: number): number {
  const i = Math.round((x - w.x0) / w.cell), j = Math.round((z - w.z0) / w.cell);
  return i < 0 || j < 0 || i >= w.nx || j >= w.nz ? -1 : j * w.nx + i;
}
/** How much of the ground about a point is forest, 0 to 1, of the squares in a piece `size` metres across. */
export function forestShare(w: RealWoods, x: number, z: number, size: number): number {
  const r = Math.max(0, Math.round((size / w.cell - 1) / 2));
  let n = 0;
  for (let b = -r; b <= r; b++) for (let a = -r; a <= r; a++) { const k = squareOf(w, x + a * w.cell, z + b * w.cell); if (k >= 0 && w.trees[k]) n++; }
  return n / (2 * r + 1) ** 2;
}
