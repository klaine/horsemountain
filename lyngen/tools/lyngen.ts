/**
 * The Lyngen Alps cut for the game: real land, not a generated world's (asked: "i'd like to have lyngen alps based fork for my horse
 * mountain game"). Reads Kartverket's height model of the country about Lyngseidet, in the far north of Norway (`terrain/lyngen/`,
 * fetched from hoydedata.no and kept out of the repository), and has `tools/realLand.ts` plan a piste down it and write its slice and the
 * map of it: `lyngen/slopes/lyngen.json`, `lyngen-map.json` beside it.
 *
 * The survey is taken at a metre about the run (`dtm1_r<row>c<column>.tif`, four rows of four tiles of 2048 m from the north-west) and, for
 * the mountains round about, at sixteen (`dtm16_far.tif`, twenty kilometres across), and at eighty for those beyond (`dtm80_ring_s.tif`).
 *
 * Places are in metres from a point in the pass west of Lyngseidet, x east and z south: 700896 E, 7726696 N in EUREF89 / UTM 33N.
 *
 * Contains data from Kartverket, licensed CC BY 4.0: say so wherever the game shows this land.
 *
 *   npx tsx lyngen/tools/lyngen.ts [--plan] [--picture <folder>]     (`--plan`: only plan the pistes, and write no slice)
 */
import { readFields, readHouses, readIce } from './dressing';
import { readLayer } from './forest';
import { readRoads, readTrails } from './roads';
import { cutLand, FAR, type RealLand } from '../../tools/realLand';
import { type RealWoods, TREES } from '../../src/core/realWoods';

const AT: [number, number] = [700896, 7726696], FROM = 'terrain/lyngen';
/** The mountains and villages the map names, as Kartverket's register of place names has them. */
const PEAKS: RealLand['peaks'] = [
  ['Rørnestinden', -1944, 97], ['Kavringtinden', -1234, 2959], ['Store Kjostinden', -1594, -3604], ['Urdtinden', -3889, -2920], ['Rundtinden', -625, -2428], ['Goalsevárri', -2976, 4215],
];
const TOWNS: RealLand['towns'] = [['Lyngseidet', 'village', 2137, -604], ['Karnes', 'village', 2299, 1093], ['Kjosen', 'village', -417, -1167]];
/** And, on the map of the whole peninsula, those to the north: by the same register. */
const PEAKS_NORTH: typeof PEAKS = [
  ['Store Lenangstinden', -4054, -14957], ['Trolltinden', -6467, -13607], ['Store Reindalstinden', 1264, -19073], ['Stortinden', 3478, -28132], ['Storgalten', 482, -35067], ['Peppartinden', 3468, -34557], ['Store Kjostinden', -1594, -3604], ['Rørnestinden', -1944, 97],
  ['Jiehkkevárri', -10158, 12400], ['Store Fornestinden', -9041, 1587],
];
const TOWNS_NORTH: typeof TOWNS = [['Lyngseidet', 'village', 2137, -604], ['Koppangen', 'village', 2411, -12127], ['Svensby', 'village', -14391, -9016], ['Jægervatnet', 'village', -13375, -16657], ['Sør-Lenangen', 'village', -7552, -27031], ['Nord-Lenangen', 'village', -2254, -38851], ['Russelva', 'village', -1331, -41790], ['Furuflaten', 'village', 890, 14607]];
/** The mountains beyond (asked: "can we fill the surrounding world with some lower res elevation data?"). */
const WIDE = { cell: 80, across: 20, down: 36, west: 9, north: 22 };
/**
 * And past the far land, the rest of the peninsula to its tip (asked: "can we include in our lyngen world the whole peninsula north of
 * lynseidet, it might cut a bit short now?"): the country at sixteen metres in blocks, each five tiles across, with the tiles over it. So
 * many blocks before the far land's least corner, west and north, and past it east, and south (asked: "maybe we can extend the world
 * around 5-10km more south as well to get the highest lyngen mountains in?"): past Jiehkkevárri, the highest of them.
 */
const BLOCKS = { cell: 16, squares: 160, margin: 2, west: 4, north: 16, east: 1, south: 4 };

/**
 * The forest as it is mapped (`terrain/lyngen/forest/`, NIBIO's SR16 for Troms, from kart8.nibio.no): a square's tree, the height of its
 * tallest and its crowns' cover. (Where it has a tree but no height, a twentieth of it, a birch wood's of the treeline.)
 */
const forest: RealWoods = (() => {
  const [E, N] = AT, size = BLOCKS.cell * BLOCKS.squares, box = { west: E - FAR - BLOCKS.west * size - 400, east: E + FAR + BLOCKS.east * size + 400, north: N + FAR + BLOCKS.north * size + 400, south: N - FAR - BLOCKS.south * size - 400 };
  const [kind, tall, crown] = ['TRESLAG', 'OHOYDE', 'KRONEDEK'].map((k) => readLayer(`terrain/lyngen/forest/sr16_55_SRR${k}.tif`, box)), n = kind.nx * kind.ny;
  const trees = new Uint8Array(n), crowns = new Uint8Array(n);
  for (let k = 0; k < n; k++) {
    const of = kind.data[k];
    if (!(of >= TREES.spruce && of <= TREES.leaved)) continue;
    const high = tall.data[k] > 0 ? tall.data[k] / 10 : 5, over = crown.data[k] >= 0 ? crown.data[k] : 30;
    trees[k] = (of << 6) | Math.max(1, Math.min(63, Math.round(high * 2))); crowns[k] = Math.min(15, Math.round(over * 0.15));
  }
  return { x0: kind.east - E, z0: N - kind.north, cell: kind.cell, nx: kind.nx, nz: kind.ny, trees, crowns };
})();

cutLand({
  id: 'lyngen', name: 'Lyngen', at: AT, pistes: { lyngen: { top: [-1944, 97], grade: 'red', foot: [1640, -560] } },
  peaks: PEAKS, towns: TOWNS, regions: { sea: 'Lyngenfjorden', bay: 'Kjosen', upland: 'Rørnesfjellet', range: 'The Lyngen Alps' },
  whole: { peaks: PEAKS_NORTH, towns: TOWNS_NORTH, regions: { sea: 'Lyngenfjorden', bay: 'Ullsfjorden', upland: 'Lenangsøyra', range: 'The Lyngen peninsula' } },
  look: [0, -200], wide: WIDE, blocks: BLOCKS, metre: true, forest,
  fields: () => readFields(`${FROM}/fields/ar50.json`, AT), ice: () => readIce(FROM, AT), houses: () => readHouses(FROM, AT),
  roads: (heightAt, within) => { const read = readRoads(`${FROM}/roads`, AT, heightAt, within); return [...read, ...readTrails(`${FROM}/trails/Fotrute.gml`, AT, heightAt, within, read)]; },
});
