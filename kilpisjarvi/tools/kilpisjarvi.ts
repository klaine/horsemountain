/**
 * The fells about Kilpisjärvi cut for the game (asked: "create a 25x25 km similar world around kilpisjärvi / saana fell in the center"): Finland's
 * far north-western corner, with Saana in the middle of it, the long lake under it, frozen, and what of Norway and of Sweden lies within
 * the square, to where the three countries meet.
 *
 * Its sources are fetched by `fetch.py` beside this, which says what each is; read here from `terrain/kilpisjarvi/`, and cut by the same tool as
 * Lyngen and Senja (`tools/realLand.ts`).
 *
 * Places are in metres from a point beside Saana, x east and z south: 732070 E, 7671560 N in EUREF89 / UTM 33N (whose north is some five
 * degrees off the true one, this far from its middle: the Norwegian survey's own, which the ground here is mostly from).
 *
 * Contains data from Kartverket (CC BY 4.0), the Polar Geospatial Center's ArcticDEM (CC BY 4.0), ESA WorldCover (CC BY 4.0), and
 * OpenStreetMap by way of Overture Maps (ODbL): say so wherever the game shows this land.
 *
 *   npm run kilpisjarvi [-- --plan] [-- --picture <folder>] [-- --dressing]
 */
import { existsSync } from 'node:fs';
import { readTiff } from '../../lyngen/tools/survey';
import { openLand } from '../../tools/openLand';
import { cutLand, type RealLand } from '../../tools/realLand';

const AT: [number, number] = [732070, 7671560], FROM = 'terrain/kilpisjarvi';
if (!existsSync(`${FROM}/dtm4.tif`)) throw new Error(`nothing in ${FROM}: fetch it first, kilpisjarvi/tools/fetch.py`);
/** The lakes, in squares of sixteen metres: the level of the ice, or nought. */
const ice = readTiff(`${FROM}/lakes.tif`), lakes = (x: number, z: number) => {
  const i = Math.round((x + AT[0] - ice.east) / ice.cell), j = Math.round((z - AT[1] + ice.north) / ice.cell);
  return i < 0 || j < 0 || i >= ice.nx || j >= ice.ny ? 0 : ice.data[j * ice.nx + i];
};
const peaks: RealLand['peaks'] = [['Saana', 1387, 1170], ['Jiehkkáš', 51, -3477], ['Iso-Malla', -7402, -1815], ['Pikku-Malla', -3099, 68], ['Iso-Jehkas', 3223, -581]];
const village: RealLand['towns'][number] = ['Kilpisjärvi', 'village', 2342, 4122];
cutLand({
  id: 'kilpisjarvi', name: 'Kilpisjärvi', at: AT, pistes: { kilpisjarvi: { top: [1387, 1170], grade: 'red', foot: [-1050, 745] } },
  peaks, towns: [village], regions: { sea: '', bay: '', upland: 'Käsivarsi', range: 'Saana' },
  whole: {
    peaks: [...peaks, ['Allaleattan', 2793, -9671], ['Beaivvášnjunni', 10650, 6780], ['Salmivaarat', 11431, 989], ['Másetvárri', 7667, 1695], ['Salmivaara', 600, 7699], ['Muurivaara', 9514, 1361]],
    towns: [village], regions: { sea: '', bay: '', upland: 'Käsivarsi', range: 'Kilpisjärvi' },
  },
  look: [0, 0], middle: [0, 0], wide: { cell: 80, across: 28, down: 28, west: 11, north: 11 }, blocks: { cell: 16, squares: 160, margin: 2, west: 2, north: 2, east: 3, south: 3 },
  worth: 0.15, metre: true, lakes, fields: () => [], ...openLand(FROM, AT),
});
