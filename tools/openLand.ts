/**
 * What stands on a real land, read from the open sources its `fetch.py` fetches (Senja's, Kilpisjärvi's): the woods, the roads and paths, the
 * buildings, as `tools/realLand.ts` asks for them. Lyngen's come from Norway's own registers, and are read by its own tools.
 */
import { readFileSync } from 'node:fs';
import type { Building } from '../lyngen/tools/dressing';
import { laidRoads, laidTrails, type RoadLine } from '../lyngen/tools/roads';
import { readTiff } from '../lyngen/tools/survey';
import { HOUSE } from '../src/core/realGround';
import { type RealWoods, TREES } from '../src/core/realWoods';
import type { RealLand } from './realLand';

/** The ground at a road's end; by a tunnel's mouth, the lowest close about it: the point itself is partly the hillside's over it. */
function mouth(heightAt: (x: number, z: number) => number, x: number, z: number, tunnel: boolean): number {
  let y = heightAt(x, z);
  if (tunnel) for (let a = 0; a < 12; a++) y = Math.min(y, heightAt(x + 9 * Math.cos((a * Math.PI) / 6), z + 9 * Math.sin((a * Math.PI) / 6)));
  return y;
}

/** All of it from a folder, about a middle given in metres east and north. */
export function openLand(from: string, [east, north]: [number, number]): Pick<RealLand, 'forest' | 'houses' | 'roads'> {
  const read = <T,>(name: string) => JSON.parse(readFileSync(`${from}/${name}.json`, 'utf8')) as T, at = (e: number, n: number): [number, number] => [e - east, north - n];
  /** The forest: a square's trees by how high and how thick they stand. Which they are its sources do not say: birch, as nearly all of it is. */
  const forest: RealWoods = (() => {
    const share = readTiff(`${from}/woods_share.tif`), high = readTiff(`${from}/woods_high.tif`), n = share.nx * share.ny, trees = new Uint8Array(n), crowns = new Uint8Array(n);
    for (let k = 0; k < n; k++) if (share.data[k] > 0) { trees[k] = (TREES.leaved << 6) | Math.max(1, Math.min(63, Math.round(high.data[k] * 2))); crowns[k] = Math.max(2, Math.min(12, Math.round(share.data[k] * 11))); }
    return { x0: share.east - east, z0: north - share.north, cell: share.cell, nx: share.nx, nz: share.ny, trees, crowns };
  })();
  return {
    forest,
    houses: () => read<{ id: string; at: [number, number]; kind: keyof typeof HOUSE; boat: boolean; long: number; broad: number; way: number }[]>('houses').map((h): Building => { const [x, z] = at(...h.at); return { id: h.id, x, z, kind: HOUSE[h.kind], boat: h.boat, long: h.long, broad: h.broad, way: h.way }; }),
    /**
     * Its roads. A tunnel's and a bridge's heights the map does not tell: each goes evenly from the ground at its one end to that at its other; and a long
     * bridge over the sea is carried up between them, as the one to Finnsnes is, for ships to go under.
     */
    roads: (heightAt, within) => {
      const all = read<{ kind: string; paved: boolean; bridge: boolean; tunnel: boolean; width: number; points: [number, number][] }[]>('roads').map((r): RoadLine => {
        const flat = r.points.map(([e, n]) => at(e, n)), on = [0];
        for (let k = 1; k < flat.length; k++) on.push(on[k - 1] + Math.hypot(flat[k][0] - flat[k - 1][0], flat[k][1] - flat[k - 1][1]));
        const long = on[on.length - 1], ends = [flat[0], flat[flat.length - 1]].map(([x, z]) => mouth(heightAt, x, z, r.tunnel) + (r.bridge ? 0.4 : 0)), rise = r.bridge && long > 250 ? Math.min(34, long * 0.03) : 0;
        const more: [number, number, number][] = [], step = rise ? 25 : 1e9;
        flat.forEach(([x, z], k) => {
          const lay = (x: number, z: number, s: number) => { const u = long ? s / long : 0; more.push([x, z, Math.max(r.bridge ? 1.6 : 0.9, ends[0] + (ends[1] - ends[0]) * u) + rise * Math.sin(Math.PI * u) ** 1.5]); };
          if (k) { const m = Math.ceil((on[k] - on[k - 1]) / step); for (let i = 1; i < m; i++) { const t = i / m; lay(flat[k - 1][0] + (x - flat[k - 1][0]) * t, flat[k - 1][1] + (z - flat[k - 1][1]) * t, on[k - 1] + (on[k] - on[k - 1]) * t); } }
          lay(x, z, on[k]);
        });
        return { kind: r.kind, paved: r.paved, bridge: r.bridge, tunnel: r.tunnel, width: r.width, points: more };
      });
      const laid = laidRoads(all.filter((r) => r.kind !== 'T'), heightAt, within);
      return [...laid, ...laidTrails(all.filter((r) => r.kind === 'T'), heightAt, within, laid)];
    },
  };
}
