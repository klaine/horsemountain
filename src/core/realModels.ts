/**
 * The real buildings of a surveyed land as they are built: each wall and each side of each roof, where a state publishes them so (the Ahr's,
 * LVermGeoRP's 3D building models). Written by the land's tool (`ahr/tools/buildings.ts`), read and drawn by the game (`slopeModels.ts`). A land
 * whose register has only plans has `House` instead (`realGround.ts`).
 */
export const MODEL = { home: 0, shed: 1, hall: 2, church: 3, ruin: 4 } as const;
/** What its walls are of: plaster, timber framing over a plastered ground floor, slate hung over one, rubble. */
export const WALLS = { plaster: 0, timber: 1, slate: 2, stone: 3 } as const;

/** A flat piece of it: a wall or a roof's side, its corners against the clock as seen from outside. */
export interface Face { roof: boolean; corners: number[]; /** Of a roof: which of its edges, from that corner to the next, lie open, with no other roof against them, a bit to each. */ open: number }
/**
 * One body of a building, its points in metres from (x, z), their heights the land's own. `floor` is where its storeys are counted from. The
 * bodies of one building have the same `seed`, and so the same paint.
 */
export interface Model { x: number; z: number; floor: number; kind: number; walls: number; seed: number; points: [number, number, number][]; faces: Face[] }

export function packModels(list: Model[]): Uint8Array {
  const words: number[] = [list.length & 0xffff, list.length >>> 16], cm = (v: number) => { const c = Math.round(v * 100); if (c < -32768 || c > 32767) throw new Error(`${v} m is too far for a model`); return c & 0xffff; };
  for (const m of list) {
    const x = Math.round(m.x), z = Math.round(m.z), y = Math.round(m.floor);
    words.push(x & 0xffff, z & 0xffff, y & 0xffff, cm(m.floor - y), m.kind | (m.walls << 8), m.seed, m.points.length, m.faces.length);
    for (const p of m.points) words.push(cm(p[0] + m.x - x), cm(p[1] - y), cm(p[2] + m.z - z));
    for (const f of m.faces) words.push((f.roof ? 1 : 0) | (f.corners.length << 1), f.open & 0xffff, ...f.corners);
  }
  return new Uint8Array(Uint16Array.from(words).buffer);
}
export function unpackModels(b: Uint8Array): Model[] {
  const v = new DataView(b.buffer, b.byteOffset, b.length); let o = 0;
  const u = () => { const w = v.getUint16(o, true); o += 2; return w; }, s = () => { const w = v.getInt16(o, true); o += 2; return w; };
  const n = u() + u() * 65536, out: Model[] = [];
  for (let k = 0; k < n; k++) {
    const x = s(), z = s(), y = s(), floor = y + s() / 100, what = u(), seed = u(), np = u(), nf = u(), points: Model['points'] = [], faces: Face[] = [];
    for (let p = 0; p < np; p++) { const a = s() / 100, h = s() / 100 + y, c = s() / 100; points.push([a, h, c]); }
    for (let f = 0; f < nf; f++) { const head = u(), open = u(); faces.push({ roof: !!(head & 1), open, corners: Array.from({ length: head >> 1 }, u) }); }
    out.push({ x, z, floor, kind: what & 255, walls: what >> 8, seed, points, faces });
  }
  if (o !== b.length) throw new Error('not models of buildings');
  return out;
}
