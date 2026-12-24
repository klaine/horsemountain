/**
 * Senja cut for the game (asked: "Can you try to plan and pull together similar environment as lyngen for the island of Senja also in northern
 * norway"): all of Norway's second largest island, from its outer coast, where mountains stand straight up out of the sea, to the
 * woods along Gisundet, with its roads, tunnels and villages. A run down the north side of Keipen to
 * the shore of Øyfjorden, where no road comes, just inside the headland from Fjordgård and Segla. (Of the summits about the north coast and the ways
 * down them to the sea, all tried, it is the longest that nowhere goes flat: the way south, to Mefjordbotn, ends in most of a kilometre
 * of level valley, seven minutes to the foot. Most of the others are too steep on every side to have a piste at all.)
 *
 * Its sources are fetched by `fetch.py` beside this, which says what each is; read here from `terrain/senja/`, and cut by the same tool as Lyngen (`tools/realLand.ts`).
 *
 * Places are in metres from a point in Ørnfjorden, x east and z south: 604500 E, 7711500 N in EUREF89 / UTM 33N.
 *
 * Contains data from Kartverket (CC BY 4.0), ESA WorldCover (CC BY 4.0), and OpenStreetMap
 * by way of Overture Maps (ODbL): say so wherever the game shows this land.
 *
 *   npm run senja [-- --plan] [-- --picture <folder>] [-- --dressing]
 */
import { existsSync, readFileSync } from 'node:fs';
import { type Building, readFields } from '../../lyngen/tools/dressing';
import { laidRoads, laidTrails, type RoadLine } from '../../lyngen/tools/roads';
import { readTiff } from '../../lyngen/tools/survey';
import { cutLand, type RealLand } from '../../tools/realLand';
import { HOUSE } from '../../src/core/realGround';
import { type RealWoods, TREES } from '../../src/core/realWoods';

const AT: [number, number] = [604500, 7711500], FROM = 'terrain/senja';
if (!existsSync(`${FROM}/dtm4.tif`)) throw new Error(`nothing in ${FROM}: fetch it first, senja/tools/fetch.py`);
const read = <T,>(name: string) => JSON.parse(readFileSync(`${FROM}/${name}.json`, 'utf8')) as T;
/** A place as the maps give it, metres east and north. */
const at = (east: number, north: number): [number, number] => [east - AT[0], AT[1] - north];
const peak = (name: string, east: number, north: number): RealLand['peaks'][number] => [name, ...at(east, north)];
const town = (name: string, east: number, north: number, kind: 'village' | 'town' = 'village'): RealLand['towns'][number] => [name, kind, ...at(east, north)];

/** The forest: a square's trees by how high and how thick they stand. Which they are its sources do not say: birch, as nearly all of it is. */
const forest: RealWoods = (() => {
  const share = readTiff(`${FROM}/woods_share.tif`), high = readTiff(`${FROM}/woods_high.tif`), n = share.nx * share.ny, trees = new Uint8Array(n), crowns = new Uint8Array(n);
  for (let k = 0; k < n; k++) if (share.data[k] > 0) { trees[k] = (TREES.leaved << 6) | Math.max(1, Math.min(63, Math.round(high.data[k] * 2))); crowns[k] = Math.max(2, Math.min(12, Math.round(share.data[k] * 11))); }
  return { x0: share.east - AT[0], z0: AT[1] - share.north, cell: share.cell, nx: share.nx, nz: share.ny, trees, crowns };
})();

/**
 * Its roads. A tunnel's and a bridge's heights the map does not tell: each goes evenly from the ground at its one end to that at its other; and a long
 * bridge over the sea is carried up between them, as the one to Finnsnes is, for ships to go under.
 */
function roads(heightAt: (x: number, z: number) => number, within: (x: number, z: number) => boolean): RoadLine[] {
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
}
/** The ground at a road's end; by a tunnel's mouth, the lowest close about it: the point itself is partly the hillside's over it. */
function mouth(heightAt: (x: number, z: number) => number, x: number, z: number, tunnel: boolean): number {
  let y = heightAt(x, z);
  if (tunnel) for (let a = 0; a < 12; a++) y = Math.min(y, heightAt(x + 9 * Math.cos((a * Math.PI) / 6), z + 9 * Math.sin((a * Math.PI) / 6)));
  return y;
}

const BLOCKS = { cell: 16, squares: 160, margin: 2, west: 11, north: 2, east: 5, south: 20 }, tiles = new Set(read<string[]>('tiles'));
// (Its top is sought from a point west of the summit, and is some forty metres from it: from the summit itself the way turned right round on itself on
// the steepest of it, just where the season's last is fought, and a rider was carried out of the arena.)
cutLand({
  id: 'senja', name: 'Senja', at: AT, pistes: { senja: { top: at(606200, 7711830), grade: 'red', foot: at(604210, 7713920) } },
  peaks: [peak('Segla', 601391, 7713089), peak('Hesten', 600932, 7713796), peak('Grytetippen', 605376, 7711809), peak('Keipen', 606430, 7711961), peak('Barden', 603053, 7710700), peak('Kyle', 606844, 7715394), peak('Breidtind', 604021, 7706992), peak('Ytste-Kongen', 599490, 7716599)],
  towns: [town('Fjordgård', 602655, 7713342), town('Husøy', 603866, 7717307), town('Mefjordbotn', 605129, 7709013)],
  regions: { sea: 'Norskehavet', bay: 'Ørnfjorden', upland: 'Keipen', range: 'Senja' },
  whole: {
    peaks: [peak('Breidtind', 604021, 7706992), peak('Segla', 601391, 7713089), peak('Husfjellet', 588947, 7708450), peak('Stormoa', 599075, 7701497), peak('Kvænan', 584602, 7678823), peak('Istindan', 603082, 7700044), peak('Astritind', 610446, 7718305), peak('Lonketind', 576295, 7666038), peak('Eidefjellet', 585992, 7667786), peak('Tredje Svanfjell', 594801, 7689618)],
    towns: [town('Fjordgård', 602655, 7713342), town('Senjahopen', 597159, 7711631), town('Skaland', 590044, 7705640), town('Hamn', 584924, 7702403), town('Gryllefjord', 580821, 7696162), town('Torsken', 582905, 7693592), town('Sifjord', 584762, 7687662), town('Skrolsvik', 572371, 7662574), town('Stonglandseidet', 586609, 7665241), town('Vangsvik', 608760, 7675712), town('Silsand', 616621, 7684468), town('Finnsnes', 617950, 7682834, 'town'), town('Gibostad', 621003, 7696854), town('Botnhamn', 613375, 7713724)],
    regions: { sea: 'Norskehavet', bay: 'Bergsfjorden', upland: 'Ånderdalen', range: 'Senja' },
  },
  look: [0, 0], middle: [0, 0], wide: { cell: 80, across: 35, down: 41, west: 18, north: 9 }, blocks: BLOCKS,
  tiled: (r, c) => tiles.has(`${r}-${c}`), worth: 0.15, metre: true, forest,
  fields: () => readFields(`${FROM}/fields.json`, AT),
  houses: () => read<{ id: string; at: [number, number]; kind: keyof typeof HOUSE; boat: boolean; long: number; broad: number; way: number }[]>('houses').map((h): Building => { const [x, z] = at(...h.at); return { id: h.id, x, z, kind: HOUSE[h.kind], boat: h.boat, long: h.long, broad: h.broad, way: h.way }; }),
  roads,
});
