/**
 * A resort village where a run parts and comes together again (asked: "a town / village to the Ashbridge with access to both sides";
 * "lets build the resort village! fetch the village generator logic and building generator logics from the dungeons repository and
 * adapt them"; "timbered houses and classical wood houses probably are the best fit with a small church or so"; and, of where, "Both:
 * lanes from the spur to the foot"). Its houses stand on the spur between the two ways and go on down to the lake where the ways meet:
 * along the inner edge of each piste, their fronts to it, so that the village is skied into from either way, and along lanes grown
 * across the spur between them, as dungeons grows a village (`growWays`, `lineWays` in `src/core/grown.ts`, after watabou's village
 * generator). Its houses are the dungeons valleys' own, built by its builders (`buildBuilding` in `src/render/buildings.ts`): timber
 * houses, plastered between their frames and jettied, and classical houses of painted weatherboards on granite basements, and one
 * small church of coursed stone with a tower; all shut, seen only from outside.
 *
 * The land is steep there, twenty to thirty degrees nearly everywhere, so each house's ground is levelled where it stands, at its
 * front's height, the land cut back behind it and filled before it over short banks (`levelVillage`, in the slice before its land is
 * made from it, as the cave's camp is), and a footing of stone is built under it wherever the ground still falls away below its floor,
 * as the half basements of houses on a hillside are. Neither the pistes nor the caves are touched: no house, lane or bank comes onto
 * a piste, and none near a cave or the forgotten slope's way.
 *
 * It is laid out once, by `npm run village` (`tools/village.ts`), in the world's coordinates from the slice of the first of its runs,
 * and kept beside the slices (`slopes/<world>-<village>.json`), so that it is the same village from whichever of its runs it is come to:
 * each run's slice carries the other's line as its branch, but its own copy of the land, which differs from the other's by a centimetre
 * here and there and at the edges of its band, and laid out from each the village came out with a house more or less. The pistes are
 * narrowed through it as the slice is read (`narrowPistes`), alike in both, which carry the same two lines; the caves and the
 * forgotten slope's way are then found clear of it (`villageClear`), and its ground levelled (`levelVillage`).
 */
import { BufferAttribute, BufferGeometry, CanvasTexture, Color, DynamicDrawUsage, Group, InstancedBufferAttribute, InstancedMesh, Material, Matrix4, Mesh, PlaneGeometry, Quaternion, SRGBColorSpace, Vector3, Vector4 } from 'three';
import { MeshBasicNodeMaterial, MeshStandardNodeMaterial } from 'three/webgpu';
import { abs, attribute, cameraPosition, clamp, cos, dot, float, floor, fract, length, max, min, mix, normalize, positionWorld, pow, select, sin, smoothstep, texture, transformNormalToView, uniform, uv, vec2, vec3, vec4 } from 'three/tsl';
import { dealChapel, footprintOf, planTimber, TIMBER, timberFloor, timberStair } from '../src/core/building';
import { clearOfWays, type GivenWay, type GrowLand, type GrowOptions, growWays, lineWays, type Pt } from '../src/core/grown';
import { Rng } from '../src/core/rng';
import type { Building } from '../src/core/site';
import { gridAt, gridGet, gridSet, type Grid, type SkiSlice } from '../src/core/skiSlice';
import { COVER } from '../src/core/world';
import { makeBuiltMaterials, makeWindowFor } from '../src/render/builtMaterials';
import { buildBuilding } from '../src/render/buildings';
import { MeshBuilder } from '../src/render/geom/meshBuilder';
import { placeHouse } from '../src/render/housePlacing';
import type { Colour } from '../src/render/planting';
import { glinting, snowGlints, snowUniforms } from '../src/render/siteMaterial';
import { generateTextureSet, type TextureSet } from '../src/render/textures';
import type { Branch } from './slopeLand';

/**
 * The villages, each where two runs that part (`FORKS` in `tools/skiRun.ts`) are one area (`area` in the game's list of runs): its
 * name, and the runs it lies between, by their slices' names; the first the way whose left the spur is on is found, not given.
 */
/**
 * The path round the far side of Ashbridge's lake (asked, of a boathouse and a lodge across the bridge and houses facing the other way,
 * so that the village faces both ways: "make the village complete so"): from the bridge's east end up the strip of shore between the ice and Lake Wall's
 * piste, round the north-east corner, where the shore opens out and the lodge stands, along the north shore behind the boathouse, and
 * down the west shore to the jetty; read off the shore at a metre, a few metres up from the ice, never steeper than one in twenty.
 */
const ASHBRIDGE_SHORE: Pt[] = [
  [707, -1166], [711, -1160], [718, -1151], [726, -1143], [733, -1136], [740, -1129], [746, -1122], [752, -1114], [757, -1106], [759, -1098], [757, -1089],
  [751, -1080], [740, -1078], [728, -1080], [716, -1082], [706, -1086], [698, -1090], [688, -1098], [680, -1106], [672, -1114], [666, -1122], [664, -1131],
];
/**
 * Or (`hub`) a village that no two runs part about: one that runs come down to from tops of their own, on every side, as a resort's
 * village is come down to (asked: "lets reimplement then afterwards our game with a hub village town into the new grown world with
 * larger pistes"). Its foot is given, there being no two ways to meet at it; `ways` is the one run whose slice carries them all, as
 * its branches, on which it is laid out; it has no spur, and is its street along the valley, its square, and what stands about its foot.
 */
export const VILLAGES: Record<string, { name: string; ways: string[]; also?: string[]; hub?: Pt; valley?: Pt[]; square?: number; lake?: Lakeside; ground?: Pt[][] }> = {
  // (And Lake Wall and Lake Wall East, which end where Ashbridge does, by the lake, and are skied into the village from the other side
  // (asked: "make the lake wall also part of the village ski area"; "the intent that the village is down in the valley ending of both
  // sides"): their slices carry its land (`VILLAGE_LAND` in `tools/skiRun.ts`), and their pistes are narrowed about the foot.)
  // (`valley`: the floor of the valley up from the foot, where all four runs end, traced once up its lowest ground: the village's heart,
  // its street along it, the land along it laid at a metre in all four runs' slices (`VALLEY_LAND` in `tools/skiRun.ts`). Some
  // fifty metres broad within six of its floor, rising nine metres over the first eighty and then all but level for two hundred.)
  ashbridge: {
    name: 'Ashbridge', ways: ['w2-8', 'w2-25'], also: ['w2-14', 'w2-40'],
    valley: [[662, -1213.6], [658.1, -1233.2], [654.2, -1252.8], [645.4, -1270.6], [635.1, -1287.8], [627.5, -1306.2], [621.1, -1325.1], [614.7, -1344.1], [608.2, -1363], [602.1, -1382], [601.5, -1402], [601.9, -1422], [601.6, -1442], [591.5, -1458.8], [578.3, -1473.6]],
    // (The square seventy-five metres up the street, where the valley's floor all but levels out. The lake, frozen, lies at 33.6 metres,
    // some eighty metres across, its south bay reaching to twenty-five metres from the foot: the bridge across the bay, the jetty off its
    // west shore, the rink and the ice-fishers' huts out on it, read off its shore at a metre.)
    square: 75,
    lake: {
      level: 33.6, bridge: [[647, -1166], [707, -1166]], jetty: [[664, -1131], [684, -1131]], rink: [705, -1118, 14], huts: [[690, -1098], [716, -1095], [729, -1137], [683, -1148]],
      // (The far side: the path round it, the lodge where the north-east corner opens out, some fifteen metres up from the ice and gently
      // sloped; the boathouse on the north shore, its front out on the ice.)
      shore: ASHBRIDGE_SHORE, lodge: [772, -1097], boathouse: [742, -1086],
    },
    // (The rest of its ground laid at a metre in all four runs' slices, as the valley is (`valleyLand` in `tools/skiRun.ts`): the far
    // side of the lake, which lay at four metres in all of them; and the hillside between the street and Lake Wall's finish, in Ashbridge's.)
    ground: [ASHBRIDGE_SHORE, [[690, -1268], [745, -1272]]],
  },
  // (Threewaters, the grown world's hub (`g2`, `WORLDS` and `PISTES` in `tools/skiRun.ts`): in the hollow where three valleys of the
  // range meet, 216 to 222 metres up. Its street is the hollow's floor, level for two hundred metres and some fifty broad, traced down
  // its lowest ground from north to south; the pistes from the north (the summit's red, the long blue and the red between them) end at
  // its north end, the foot, where the valley they come down runs out onto the floor, and those from the ridge to the south-east at
  // its south end, where the ground opens into a gentle apron: the square is there, a hundred and sixty metres down the street.)
  threewaters: {
    name: 'Threewaters', ways: ['g2'], hub: [-1218, -3518],
    valley: [[-1218, -3518], [-1228, -3498], [-1234, -3484], [-1236, -3470], [-1246, -3456], [-1248, -3442], [-1250, -3428], [-1262, -3414], [-1272, -3400], [-1278, -3386], [-1288, -3372], [-1296, -3358], [-1304, -3344], [-1310, -3330]],
    square: 160,
    // (Its tarn (asked, of Threewaters, which had none of what Ashbridge has by its lake, the rink, the ice-fishers and the lodge across
    // it: "proceed with both"). The hollow has three streams and no lake, the nearest a kilometre off and four hundred metres up: so one
    // is made (`made`, `tarned` in `tools/skiRun.ts`), an oval of sixty-two metres by forty in the gully that comes down to the square's
    // south-west, lengthways along it, where its floor is a shelf at 221 to 227 metres: cut five metres into it at the most, at its far
    // end, and filled two at the end by the street. Its bridge across its bay by the street, from shore to shore; the jetty off its
    // north-west shore; the rink toward the street and the huts toward the far end; the path round it from the bridge's one end to its
    // other, out behind the boathouse on its south shore and past the lodge beyond its far end, on the shelf the gully goes on up.)
    lake: {
      level: 223, made: { at: [-1353, -3299], turn: 2.4859, long: 62, broad: 40, bank: 12 },
      bridge: [[-1346.8, -3325.4], [-1325.9, -3298.2]], jetty: [[-1374.9, -3307.9], [-1367.6, -3298.3]], rink: [-1350.6, -3300.8, 9],
      huts: [[-1361.2, -3285.1], [-1372.5, -3291.6], [-1348.2, -3286.3]],
      shore: [
        [-1325.9, -3298.2], [-1326.9, -3293.4], [-1332.1, -3286.5], [-1338.7, -3280.4], [-1346.1, -3275.3], [-1352.9, -3271.2], [-1359.8, -3266.7], [-1366.6, -3262.6], [-1374.1, -3263.5], [-1380.4, -3268.6], [-1384.3, -3274.9],
        [-1385.7, -3281.9], [-1384.9, -3289], [-1382.9, -3295.8], [-1380.4, -3302.2], [-1375.9, -3309], [-1371.9, -3313.7], [-1365.9, -3318.7], [-1359.2, -3322.7], [-1352.3, -3325.5], [-1346.8, -3325.4],
      ],
      lodge: [-1393.4, -3267.9], boathouse: [-1364.3, -3272.9], houses: 4,
    },
    // (The gully laid at a metre, from the street's end along the tarn and up the shelf past the lodge.)
    ground: [[[-1322.1, -3322.8], [-1412.4, -3253.3]]],
  },
};
/**
 * What is laid by a village's lake (asked, of the village: "the lake beside the foot is unused", "the ash bridge itself"): its ice's
 * height; a footbridge of timber across a bay of it, from shore to shore; a jetty out from a shore; a rink swept on the ice (its middle,
 * and how far across); the huts the ice-fishers sit in. And its far side, where there is one: the path round it from the bridge's far
 * end, houses along it where they fit; its lodge, walked into, where they sell a hot drink and fish through the ice; and its boathouse;
 * each about where it is given, stood where it fits nearest, facing down to the ice.
 * `made`: a tarn made where the world has no lake (Threewaters'), an oval: its middle, which way its length lies, how long and how broad,
 * and over how many metres outside its shore the land is banked to it. `houses`: how many along the path round it at the most.
 */
export interface Lakeside { level: number; bridge: [Pt, Pt]; jetty: [Pt, Pt]; rink: [number, number, number]; huts: Pt[]; shore?: Pt[]; lodge?: Pt; boathouse?: Pt; made?: Tarn; houses?: number }
export interface Tarn { at: Pt; turn: number; long: number; broad: number; bank: number }
/** How far outside a made tarn's shore a point is, metres, as near as an oval lets it be said simply; less than nothing, out on its ice. */
export function offTarn(m: Tarn, x: number, z: number): number {
  const c = Math.cos(m.turn), sn = Math.sin(m.turn), dx = x - m.at[0], dz = z - m.at[1], u = dx * c + dz * sn, v = -dx * sn + dz * c, r = Math.hypot(u / (m.long / 2), v / (m.broad / 2));
  return r < 1e-6 ? -Math.min(m.long, m.broad) / 2 : Math.hypot(u, v) * (1 - 1 / r);
}

/**
 * A house of the village, as the builders take it, and the height of its floor (the ground before its door, levelled); and, for those
 * that face the square, what it is to the town (`slopeTown.ts`): its inn, its smithy, its shop; and by the lake, its lodge and boathouse.
 */
export type VillageHouse = Building & { y: number; role?: 'inn' | 'smithy' | 'shop' | 'lodge' | 'boathouse' };
/**
 * The village's square: its middle, the way its street runs up through it (`ax`, `az`), how far it reaches either way along the street
 * and across it, and its floor's height (levelled, `levelVillage`).
 */
export interface VillageSquare { x: number; z: number; ax: number; az: number; along: number; across: number; y: number }

export interface Village {
  name: string;
  /** Its houses and its church, in the world's coordinates. */
  houses: VillageHouse[];
  /** The lanes grown across the spur, in the world's coordinates. */
  lanes: Pt[][];
  /** Where the runs it lies between meet again, and those that come into it from another side end: the village's foot, by the lake. */
  foot: Pt;
  /** Its square, where there is one; and what is laid by its lake. */
  square?: VillageSquare;
  lake?: Lakeside;
}

/** The file a run's village is kept in, beside the slices (`slopes/`), if the run is one of a village's: `w2-ashbridge.json`. */
export function villageFile(world: string, id: string): string | null {
  const key = Object.keys(VILLAGES).find((k) => VILLAGES[k].ways.includes(id) || VILLAGES[k].also?.includes(id));
  return key ? `${world}-${key}.json` : null;
}

const smooth01 = (t: number) => { const c = Math.min(1, Math.max(0, t)); return c * c * (3 - 2 * c); };
const round = (v: number) => Math.round(v * 10) / 10;

/**
 * Measures: how far the two ways must be apart for the spur between them to be settled; how far about the point where they meet again
 * the village reaches, and over how far it thins out to nothing beyond that; how far either side of its valley's street; how far a house keeps off a piste's edge (further than the
 * yetis' arena reaches past it, `PIPE.wider` in `slopeArena.ts`, so that one laid beside the village does not go into a house), a lane off it,
 * a bank of levelled ground off it; how far beyond a house, and a lane, a cave or the forgotten slope's way keeps; how many metres of
 * fall across a house's ground it may stand on (its footing takes the rest); the lattice the village's ground is read on.
 */
const V = { apart: 30, foot: 80, footFade: 45, valley: 32, offPiste: 4, laneOff: 1.5, bankOff: 1, clear: 10, laneClear: 5, fall: 5, cell: 2 };
/**
 * How far from its line each piste reaches at most on the village's side of it, through the village; and on its other side about the
 * foot, where the village reaches round the pistes' ends. (The pistes were laid as broad as the land allowed, up to forty-six metres
 * either side of their lines: through the spur they lay over all of it but a strip, and round the foot over all of it.) Over how many
 * points of the line the narrowing comes in.
 */
const NARROW = { inner: 16, outer: 22, over: 15 };

/** Washes on the timber houses' plaster, and paints on the wooden houses' boards, as dungeons deals them. */
const WASHES: Colour[] = [[0.86, 0.8, 0.66], [0.82, 0.62, 0.3], [0.78, 0.5, 0.44], [0.55, 0.66, 0.74], [0.6, 0.68, 0.5], [0.88, 0.87, 0.82], [0.74, 0.36, 0.26]];
const BOARDS: Colour[] = [[0.8, 0.55, 0.18], [0.78, 0.52, 0.2], [0.55, 0.2, 0.12], [0.86, 0.72, 0.36], [0.62, 0.68, 0.58], [0.72, 0.74, 0.72], [0.85, 0.6, 0.52]];

/** A way's line, as a slice keeps it: where a point lies against it, its piste's edges there, and the point along and across it. */
function lineOf(run: SkiSlice['run']) {
  const p = run.points, n = p.length, step = run.step;
  const dirs = p.map((_, k) => {
    const [ax, az] = p[Math.max(0, Math.min(n - 2, k))], [bx, bz] = p[Math.max(1, Math.min(n - 1, k + 1))], l = Math.hypot(bx - ax, bz - az) || 1;
    return [(bx - ax) / l, (bz - az) / l] as [number, number];
  });
  // (The line in stretches of sixteen of its lengths, each with the box about it: a point asks the lengths of the stretches that may
  // hold the nearest only, which is what asking them all had found. Asked: to take the seconds the caves' sites and the village's
  // ground took off the resort's opening; nearly all of both was this, every length of every piste asked for every point. The first
  // length and the last reach on past the line's ends, so their stretches are always asked.)
  const CH = 16, nc = Math.ceil((n - 1) / CH), boxes = new Float64Array(nc * 4);
  for (let c = 0; c < nc; c++) {
    let x0 = Infinity, z0 = Infinity, x1 = -Infinity, z1 = -Infinity;
    for (let k = c * CH; k < Math.min(n - 1, (c + 1) * CH); k++) for (const t of [0, step]) {
      const x = p[k][0] + dirs[k][0] * t, z = p[k][1] + dirs[k][1] * t;
      x0 = Math.min(x0, x); z0 = Math.min(z0, z); x1 = Math.max(x1, x); z1 = Math.max(z1, z);
    }
    boxes.set([x0, z0, x1, z1], c * 4);
  }
  const frame = (x: number, z: number) => {
    // (No nearer than the nearest of the stretches' first points, the nearest of the line is; a stretch whose box is farther than that
    // holds nothing nearer.)
    let within = Infinity;
    for (let c = 0; c < nc; c++) { const q = p[c * CH], d = Math.hypot(x - q[0], z - q[1]); if (d < within) within = d; }
    within += 1e-6;
    let best = Infinity, s = 0, left = 0;
    for (let c = 0; c < nc; c++) {
      if (c > 0 && c < nc - 1 && Math.hypot(Math.max(boxes[c * 4] - x, 0, x - boxes[c * 4 + 2]), Math.max(boxes[c * 4 + 1] - z, 0, z - boxes[c * 4 + 3])) > within) continue;
      for (let k = c * CH, k1 = Math.min(n - 1, k + CH); k < k1; k++) {
        const [ax, az] = p[k], [dx, dz] = dirs[k], t = Math.max(k > 0 ? 0 : -Infinity, Math.min(k < n - 2 ? 1 : Infinity, ((x - ax) * dx + (z - az) * dz) / step));
        const px = ax + dx * t * step, pz = az + dz * t * step, d = Math.hypot(x - px, z - pz);
        if (d < best) { best = d; s = (k + t) * step; left = (x - px) * dz - (z - pz) * dx; }
      }
    }
    return { s, left };
  };
  const edges = (s: number): [number, number] => {
    const f = Math.max(0, Math.min(n - 1, s / step)), k = Math.min(n - 2, Math.floor(f)), t = f - k, [a, b] = run.piste[k], [c, d] = run.piste[k + 1];
    return [a + (c - a) * t, b + (d - b) * t];
  };
  /** How far a point lies outside the piste (less than nothing, on it), past its top and foot too. */
  const outside = (x: number, z: number) => { const f = frame(x, z), [lo, hi] = edges(f.s); return Math.max(lo - f.left, f.left - hi, -4 - f.s, f.s - (n - 1) * step - 4); };
  const at = (k: number, left: number): Pt => { const [x, z] = p[k], [dx, dz] = dirs[k]; return [x + dz * left, z - dx * left]; };
  return { points: p, n, step, frame, edges, outside, at };
}
type Line = ReturnType<typeof lineOf>;

/** Whether a point is within a ring of points. */
function inRing(ring: Pt[], x: number, z: number): boolean {
  let inside = false;
  for (let i = 0, j = ring.length - 1; i < ring.length; j = i++) {
    const [ax, az] = ring[i], [bx, bz] = ring[j];
    if ((az > z) !== (bz > z) && x < ((bx - ax) * (z - az)) / (bz - az || 1e-9) + ax) inside = !inside;
  }
  return inside;
}

/** How far a point is from a line of points. */
function offLine(pts: Pt[], x: number, z: number): number {
  let best = Infinity;
  for (let k = 0; k + 1 < pts.length; k++) {
    const [ax, az] = pts[k], [bx, bz] = pts[k + 1], dx = bx - ax, dz = bz - az, t = Math.min(1, Math.max(0, ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz || 1)));
    best = Math.min(best, Math.hypot(x - ax - dx * t, z - az - dz * t));
  }
  return best;
}

/** The point `s` metres along a line of points from its start, and the way the line goes there. */
function alongLine(pts: Pt[], s: number): { x: number; z: number; ax: number; az: number } {
  let left = s;
  for (let k = 0; k + 1 < pts.length; k++) {
    const [ax, az] = pts[k], [bx, bz] = pts[k + 1], l = Math.hypot(bx - ax, bz - az) || 1;
    if (left <= l || k + 2 === pts.length) { const t = Math.min(1, left / l); return { x: ax + (bx - ax) * t, z: az + (bz - az) * t, ax: (bx - ax) / l, az: (bz - az) / l }; }
    left -= l;
  }
  return { x: pts[0][0], z: pts[0][1], ax: 1, az: 0 };
}
/** An oblong `w` across its front and `d` deep about (x, z), its front facing the bearing `th`, grown by `grow`: its corners. */
function oblong(x: number, z: number, w: number, d: number, th: number, grow = 0): Pt[] {
  const c = Math.cos(th), sn = Math.sin(th), hw = w / 2 + grow, hd = d / 2 + grow;
  return [[-hw, -hd], [hw, -hd], [hw, hd], [-hw, hd]].map(([u, dd]) => [x + u * sn + dd * c, z - u * c + dd * sn] as Pt);
}
/** Whether two turned oblongs are apart: some line square to one of their sides parts them. */
function parted(a: Pt[], b: Pt[]): boolean {
  for (const poly of [a, b]) for (let i = 0; i < poly.length; i++) {
    const [x0, z0] = poly[i], [x1, z1] = poly[(i + 1) % poly.length], nx = z1 - z0, nz = x0 - x1;
    const pa = a.map(([x, z]) => x * nx + z * nz), pb = b.map(([x, z]) => x * nx + z * nz);
    if (Math.max(...pa) < Math.min(...pb) || Math.max(...pb) < Math.min(...pa)) return true;
  }
  return false;
}

/** Where a point of a building's own measures (across its front from its middle, `u`; back from its front, `v`) is. */
function turnedPoint(b: Building, u: number, v: number): Pt {
  const f = b.turn ?? Math.PI, fx = Math.cos(f), fz = Math.sin(f), out = b.d / 2 - v;
  return [b.x + fx * out + fz * u, b.z + fz * out - fx * u];
}
/** A point in a building's own measures: across its front from its middle, and back from its front. */
function ownPoint(b: Building, x: number, z: number): [number, number] {
  const f = b.turn ?? Math.PI, fx = Math.cos(f), fz = Math.sin(f), dx = x - b.x, dz = z - b.z;
  return [dx * fz - dz * fx, b.d / 2 - (dx * fx + dz * fz)];
}
/** The corners of each part of a building's footprint, where they stand. */
function cornersOf(b: Building): Pt[][] {
  return footprintOf(b).map((r) => [[r.u0, r.v0], [r.u1, r.v0], [r.u1, r.v1], [r.u0, r.v1]].map(([u, v]) => turnedPoint(b, u, v)));
}

/**
 * Where a village lies on a slice of one of its runs (`VILLAGES`): its two ways' lines, from where on each they are far enough apart
 * for the spur between them, which hand of each the spur is on, the spur's outline, and the point where the ways meet again. Nothing
 * where the slice is of no village's runs.
 */
function spurOf(slice: SkiSlice, id: string) {
  const entry = Object.entries(VILLAGES).find(([, v]) => v.ways.includes(id));
  if (!entry) return null;
  const [key, plan] = entry;
  if (plan.hub) return null;
  const runs = new Map<string, SkiSlice['run']>([[id, slice.run], ...((slice as SkiSlice & { branches?: Branch[] }).branches ?? []).map((b) => [b.id, b.run] as [string, SkiSlice['run']])]);
  const runA = runs.get(plan.ways[0]), runB = runs.get(plan.ways[1]);
  if (!runA || !runB) return null;
  const A = lineOf(runA), B = lineOf(runB);
  const apartAt = (a: Line, b: Line, k: number) => { const [x, z] = a.points[k]; return Math.abs(b.frame(x, z).left); };
  const firstApart = (a: Line, b: Line) => { let k = 0; while (k < a.n - 1 && apartAt(a, b, k) < V.apart) k++; return k; };
  const iA = firstApart(A, B), iB = firstApart(B, A);
  if (iA >= A.n - 4 || iB >= B.n - 4) return null;
  const spur: Pt[] = [...A.points.slice(iA), ...B.points.slice(iB).reverse()];
  const [ea, eb] = [A.points[A.n - 1], B.points[B.n - 1]], foot: Pt = [(ea[0] + eb[0]) / 2, (ea[1] + eb[1]) / 2];
  // (Which hand of each way the spur is on: towards the other's middle.)
  const midOf = (l: Line, i0: number) => l.points[Math.floor((i0 + l.n) / 2)];
  const handOf = (l: Line, o: Pt) => Math.sign(l.frame(o[0], o[1]).left) || 1;
  const handA = handOf(A, midOf(B, iB)), handB = handOf(B, midOf(A, iA));
  return { key, plan, A, B, runA, runB, iA, iB, handA, handB, spur, foot };
}

/**
 * The pistes of a village's runs narrowed through it, in the slice as it is read and before anything is found or laid on it: so that
 * its land is made with them so, their poles, their grooming and what is built on them keeping to them. Each the same from either run's
 * slice, which carry the same two lines. Gives back whether the slice is of a village's runs.
 */
export function narrowPistes(slice: SkiSlice, id: string, v?: Pick<Village, 'foot'>): boolean {
  // (A run that comes into the village from another side: its pistes, its own and its branch's, narrowed either side about the foot.)
  if (v && Object.values(VILLAGES).some((q) => q.also?.includes(id))) { for (const run of linesOf(slice)) narrowFoot(run, v.foot); return true; }
  // (A hub's runs, every one of them: about its foot, which its plan gives.)
  const hub = hubOf(id);
  // (Each about its own end: they end at either end of its street, not all at its foot.)
  if (hub) { for (const run of linesOf(slice)) narrowFoot(run, run.points[run.points.length - 1]); return true; }
  const at = spurOf(slice, id);
  if (!at) return false;
  const { A, B, runA, runB, handA, handB, iA, iB, foot } = at;
  for (const [l, run, hand, i0] of [[A, runA, handA, iA], [B, runB, handB, iB]] as const) {
    for (let k = 0; k < l.n; k++) {
      const [x, z] = l.points[k], fromFoot = Math.hypot(x - foot[0], z - foot[1]);
      // (Coming in from where the spur begins, not before it: begun sixty metres up the run, it squeezed a kicker there against its
      // edge, which the demo then missed twice.)
      const inner = smooth01((k - i0) / NARROW.over), outer = 1 - smooth01((fromFoot - V.foot) / 30);
      const e = run.piste[k], side = hand > 0 ? 1 : 0;
      const cap = (v: number, most: number, w: number) => Math.sign(v) * (Math.abs(v) + (Math.min(Math.abs(v), most) - Math.abs(v)) * w);
      e[side] = cap(e[side], NARROW.inner, inner);
      e[1 - side] = cap(e[1 - side], NARROW.outer, outer);
    }
  }
  return true;
}

/** The hub a run comes down to (`hub` in `VILLAGES`), if it does. */
const hubOf = (id: string) => { const e = Object.entries(VILLAGES).find(([, v]) => v.hub && (v.ways.includes(id) || v.also?.includes(id))); return e ? { key: e[0], plan: e[1] } : null; };
/** A slice's lines: its own run's and its branches'. */
const linesOf = (slice: SkiSlice): SkiSlice['run'][] => [slice.run, ...((slice as SkiSlice & { branches?: Branch[] }).branches ?? []).map((b) => b.run)];
/** A run that comes into the village from another side: its piste narrowed either side about the village's foot, as its own runs' are. */
function narrowFoot(run: SkiSlice['run'], foot: Pt) {
  run.points.forEach(([x, z], k) => {
    const w = 1 - smooth01((Math.hypot(x - foot[0], z - foot[1]) - V.foot) / 30), e = run.piste[k];
    for (const side of [0, 1]) e[side] = Math.sign(e[side]) * (Math.abs(e[side]) + (Math.min(Math.abs(e[side]), NARROW.outer) - Math.abs(e[side])) * w);
  });
}

/**
 * The village where the two runs a slice carries part and meet again, laid out on the slice's land, its pistes narrowed through it
 * (`narrowPistes`, first), in the world's coordinates (`tools/village.ts`, once; the game reads what it wrote). Nothing where the slice
 * is of no village's runs, or where too few houses fit.
 */
export function layVillage(slice: SkiSlice, id: string, others: SkiSlice[] = []): Village | null {
  const at = spurOf(slice, id), hub = at ? null : hubOf(id);
  if (!at && !hub) return null;
  const { key, plan } = (at ?? hub)!, spur: Pt[] = at?.spur ?? [], foot: Pt = at?.foot ?? hub!.plan.hub!;
  // (The pistes of the runs that come into it from another side, narrowed about its foot as they will be: kept off as its own are.
  // A hub's runs all come into it so, the one it is laid out on with the rest: narrowed already, `narrowPistes`.)
  const more = [...(hub ? linesOf(slice).map(lineOf) : []), ...others.flatMap((o) => linesOf(o)).map((run) => { narrowFoot(run, hub ? run.points[run.points.length - 1] : foot); return lineOf(run); })];
  const outside = (x: number, z: number) => Math.min(...(at ? [at.A.outside(x, z), at.B.outside(x, z)] : []), ...more.map((l) => l.outside(x, z)));
  const rng = new Rng(`${slice.world} ${key} village`);

  // The land as both runs have it: the snow at a metre, and below it what lies on the country (a lake, frozen).
  const height = (x: number, z: number) => { const h = gridAt(slice.snow, x, z); return Number.isNaN(h) ? gridAt(slice.near, x, z) : h; };
  const onSnow = (x: number, z: number) => !Number.isNaN(gridAt(slice.snow, x, z));
  const far = slice.far, coverAt = (x: number, z: number) => {
    const i = Math.round((x - far.x0) / far.cell), j = Math.round((z - far.z0) / far.cell);
    return i < 0 || j < 0 || i >= far.nx || j >= far.nz ? COVER.sea : slice.cover[j * far.nx + i];
  };
  // (A made tarn by its own shore, and its bank: what covers the land is said every sixteen metres, too coarsely for sixty of ice.)
  const tarn = plan.lake?.made;
  const wet = (x: number, z: number) => (!!tarn && offTarn(tarn, x, z) < tarn.bank / 2) || [[0, 0], [5, 0], [-5, 0], [0, 5], [0, -5]].some(([dx, dz]) => { const c = coverAt(x + dx, z + dz); return c === COVER.lake || c === COVER.sea; });

  // What is asked of the land over and over as the lanes grow and the houses are dealt, read once onto a lattice of two metres over the
  // village's box: how far off either piste a point is, how thickly settled it is, and whether a lane may cross it.
  // (And the valley up from the foot, where the village's street runs: its heart, with the foot, where all its runs end.)
  const valley = plan.valley ?? [];
  // The square (asked: "a real square where the valley floor levels out, ... the church closing the top end, so its spire is the view
  // straight up from the finish"): so far up the street, the way the street runs there, kept clear of the street's own houses.
  const sq = valley.length > 2 && plan.square ? alongLine(valley, plan.square) : null;
  const SQ = { along: 15, across: 11 };
  const inSquare = (x: number, z: number, grow: number) => {
    if (!sq) return false;
    const dx = x - sq.x, dz = z - sq.z;
    return Math.abs(dx * sq.ax + dz * sq.az) < SQ.along + grow && Math.abs(-dx * sq.az + dz * sq.ax) < SQ.across + grow;
  };
  const all = [...spur, ...valley.flatMap(([x, z]): Pt[] => [[x - V.valley - 20, z - V.valley - 20], [x + V.valley + 20, z + V.valley + 20]]), ...[0, 1, 2, 3].map((k): Pt => [foot[0] + Math.cos(k * Math.PI / 2) * (V.foot + V.footFade), foot[1] + Math.sin(k * Math.PI / 2) * (V.foot + V.footFade)])];
  const bx0 = Math.min(...all.map((p) => p[0])) - 20, bz0 = Math.min(...all.map((p) => p[1])) - 20, bx1 = Math.max(...all.map((p) => p[0])) + 20, bz1 = Math.max(...all.map((p) => p[1])) + 20;
  const gnx = Math.ceil((bx1 - bx0) / V.cell) + 1, gnz = Math.ceil((bz1 - bz0) / V.cell) + 1;
  // (How far off the pistes a point is is read as it is first asked: most of the box is never asked.)
  const offPiste = new Float32Array(gnx * gnz).fill(NaN), settled = new Float32Array(gnx * gnz), crossable = new Uint8Array(gnx * gnz);
  const cellOf = (x: number, z: number) => { const i = Math.round((x - bx0) / V.cell), j = Math.round((z - bz0) / V.cell); return i < 0 || j < 0 || i >= gnx || j >= gnz ? -1 : j * gnx + i; };
  const offAt = (x: number, z: number) => {
    const k = cellOf(x, z);
    if (k < 0) return outside(x, z);
    if (Number.isNaN(offPiste[k])) offPiste[k] = outside(bx0 + (k % gnx) * V.cell, bz0 + Math.floor(k / gnx) * V.cell);
    return offPiste[k];
  };
  for (let j = 0; j < gnz; j++) for (let i = 0; i < gnx; i++) {
    const x = bx0 + i * V.cell, z = bz0 + j * V.cell, k = j * gnx + i;
    const fromFoot = Math.hypot(x - foot[0], z - foot[1]), inSpur = inRing(spur, x, z), fromValley = valley.length ? offLine(valley, x, z) : Infinity;
    const heart = Math.max(1 - smooth01((fromFoot - V.foot) / V.footFade), 1 - smooth01((fromValley - V.valley) / 15));
    const region = Math.max(inSpur ? 1 : 0, heart);
    if (region <= 0 || !onSnow(x, z) || wet(x, z) || inSquare(x, z, 0.5)) continue;
    const off = offAt(x, z);
    // (Thinner on steep ground, where a house wants a deep footing; thicker near the pistes it is skied into from and near the foot.)
    const e = 2, g = Math.hypot(height(x + e, z) - height(x - e, z), height(x, z + e) - height(x, z - e)) / (2 * e);
    // (Thickest in the heart, the valley and the foot; on the spur, along the pistes, thinner.)
    const steep = 1 - smooth01((g - 0.5) / 0.35), skiIn = 0.6 + 0.4 * (1 - smooth01(Math.max(0, off) / 45)), low = 0.7 + 0.3 * heart;
    settled[k] = region * steep * skiIn * low;
    crossable[k] = off > V.laneOff && steep > 0.05 ? 1 : 0;
  }

  const houses: VillageHouse[] = [], kept: Pt[][] = [];
  const free = (ring: Pt[]) => kept.every((q) => parted(ring, q));
  const inKept = (x: number, z: number) => kept.some((r) => inRing(r, x, z));
  /**
   * Whether a building may stand where it is put: on settled snow, off the pistes, clear of the others, on ground falling no more than
   * its footing takes; and if so, the height of its floor, the ground before its door.
   */
  const sits = (b: Building, ring: Pt[]): number | null => {
    for (const [x, z] of [...ring, [b.x, b.z] as Pt]) {
      const k = cellOf(x, z);
      if (k < 0 || settled[k] <= 0 || offAt(x, z) < V.offPiste) return null;
    }
    if (!free(ring)) return null;
    const heights = cornersOf(b).flat().map(([x, z]) => height(x, z)), front = turnedPoint(b, 0, -1.2), y = height(front[0], front[1]);
    if (Math.max(...heights) - Math.min(...heights) > V.fall || Math.max(...heights) - y > V.fall) return null;
    return round(y);
  };
  const place = (b: Building): boolean => {
    const ring = oblong(b.x, b.z, b.w, b.d, b.turn!, 0.4), y = sits(b, ring);
    if (y === null) return false;
    houses.push({ ...b, y });
    kept.push(ring);
    return true;
  };

  // The lanes, grown from the inner edge of each piste across the spur, and the houses along them and along the pistes' edges.
  const edgeLine = (l: Line, hand: number, from: number): Pt[] => {
    const out: Pt[] = [];
    for (let k = from; k < l.n; k++) { const [lo, hi] = l.edges(k * l.step); out.push(l.at(k, (hand > 0 ? hi : lo) + hand * 0.5)); }
    return out;
  };
  // (Both edges at the foot, where the village reaches round the pistes' ends to the lake.)
  const footFrom = (l: Line) => { let k = l.n - 1; while (k > 0 && Math.hypot(l.points[k][0] - foot[0], l.points[k][1] - foot[1]) < V.foot + V.footFade) k--; return k; };
  const given: GivenWay[] = [
    ...(at ? [
      { points: edgeLine(at.A, at.handA, at.iA), clear: 2.2, setback: 3.4, span: [0, Infinity] as [number, number] },
      { points: edgeLine(at.B, at.handB, at.iB), clear: 2.2, setback: 3.4, span: [0, Infinity] as [number, number] },
      { points: edgeLine(at.A, -at.handA, footFrom(at.A)), clear: 2.2, setback: 3.4, span: [0, Infinity] as [number, number] },
      { points: edgeLine(at.B, -at.handB, footFrom(at.B)), clear: 2.2, setback: 3.4, span: [0, Infinity] as [number, number] },
    ] : []),
    // (The street up the valley from the foot, houses either side of it.)
    { points: valley, clear: 3, setback: 4, span: [0, Infinity] as [number, number] },
  ].filter((g) => g.points.length > 2);
  const gq = rng.fork('grown');
  const land: GrowLand = {
    open: (x, z) => { const k = cellOf(x, z); return k >= 0 && crossable[k] === 1 && !inKept(x, z); },
    density: (x, z) => { const k = cellOf(x, z); return k < 0 ? 0 : settled[k]; },
    height,
  };
  const grow: GrowOptions = { step: 3, block: gq.range(16, 22), rigid: gq.range(0.06, 0.16), laneClear: 1.6, laneSetback: 2.6, longest: gq.range(50, 80), most: gq.int(10, 15), trail: [6, 14], houses: 90, apart: 9 };
  const ways = growWays(given, land, grow, gq.fork('ways'));
  const lanes = ways.slice(given.length).filter((w) => w.kind !== 'trail').map((w) => w.points);
  // The square's houses, facing in across it: the inn on one long side, the shop beside it; the smithy across from them, a house
  // beside it; each where it fits, nudged along its side if not, its floor at the square's own height where its ground is near it. Then
  // across the head of the square, beyond it, the church, its front to the square and its tower by the street, so that its spire stands
  // up the street from the finish; and a house across the street from it.
  let square: VillageSquare | null = null, churched = false;
  if (sq) {
    const sy = round(height(sq.x, sq.z)), roles = rng.fork('square');
    square = { x: round(sq.x), z: round(sq.z), ax: Math.round(sq.ax * 1000) / 1000, az: Math.round(sq.az * 1000) / 1000, along: SQ.along, across: SQ.across, y: sy };
    const atSq = (along: number, across: number): Pt => [sq.x + sq.ax * along - sq.az * across, sq.z + sq.az * along + sq.ax * across];
    /** A house of the square, `side` of it (1 its right going up the street, where `across` points), so far along, its front to the square (or, `head`, down the street). */
    const stand = (house: Omit<Building, 'x' | 'z' | 'faces' | 'turn'>, side: number, along: number, role?: VillageHouse['role'], head = false) => {
      for (const nudge of [0, 2.5, -2.5, 5, -5]) {
        const th = head ? Math.atan2(-sq.az, -sq.ax) : Math.atan2(-side * sq.ax, side * sq.az);
        const [x, z] = head ? atSq(SQ.along + 1.5 + house.d / 2, side * (5 + house.w / 2 + nudge)) : atSq(along + nudge, side * (SQ.across + 1.2 + house.d / 2));
        const b = { ...house, x: round(x), z: round(z), faces: Math.cos(th) < 0 ? 'w' : 'e', turn: Math.round(th * 1000) / 1000 } as Building;
        const ring = oblong(b.x, b.z, b.w, b.d, th, 0.4), y = sits(b, ring);
        if (y === null) continue;
        houses.push({ ...b, y: Math.abs(y - sy) < 1.5 ? sy : y, ...(role ? { role } : {}) });
        kept.push(ring);
        return true;
      }
      return false;
    };
    const timber = (w: number, d: number, storeys: number, colour: Colour, door: number) => {
      const t = roles.fork(`heights ${w}`), heights = [round(t.range(3.0, 3.3)), ...Array.from({ length: storeys - 1 }, (_, m) => round(t.range(2.6, 2.9) - m * 0.1))];
      return { style: 'timber' as const, w, d, storeys, heights, bays: w > 7.4 ? 3 : 2, colour, jetty: 0.4, gable: true, door };
    };
    stand(timber(9.6, 7.8, 3, WASHES[1], 0.24), 1, 3, 'inn');
    stand(timber(7.6, 7, 2, WASHES[3], 0.76), 1, -9, 'shop');
    // (The smithy a low timber house, its door in its front to the square, its forge before it: a wooden house's door is in its end wall.)
    stand(timber(9, 7.4, 1, WASHES[6], 0.5), -1, -6, 'smithy');
    // (And houses to close its sides, where they fit: each tried, and left out if it does not.)
    for (const [side, along, k] of [[-1, 10, 4], [-1, -12, 6], [1, 13, 0], [-1, 6, 2]] as [number, number, number][]) stand(timber(round(7.2 + (k % 3) * 0.6), 7, 2, WASHES[k], k % 2 ? 0.76 : 0.24), side, along);
    // (The church: its tower nearest the street, on whichever side of it it fits, as far along as it must be.)
    const cq = rng.fork('church'), { W, D, H, chapel } = dealChapel(cq);
    for (const [side, more] of [[1, 0], [-1, 0], [1, 4], [-1, 4], [1, 8], [-1, 8]] as [number, number][]) {
      const th = Math.atan2(-sq.az, -sq.ax), span = W / 2 + chapel.tower - 0.4, [x, z] = atSq(SQ.along + 1.5 + more + D / 2, side * (4.5 + span));
      // (Its own `u`, along its front, runs the way `across` does: its tower's end, `end`, the street's side of it, the low end on the right.)
      const b: Building = { style: 'chapel', w: W, d: D, storeys: 1, heights: [H], bays: 1, colour: [0.9, 0.88, 0.82], x: round(x), z: round(z), faces: Math.cos(th) < 0 ? 'w' : 'e', turn: Math.round(th * 1000) / 1000, chapel: { end: (side > 0 ? -1 : 1) as -1 | 1, ...chapel } };
      const rects = footprintOf(b), u0 = Math.min(...rects.map((r) => r.u0)), u1 = Math.max(...rects.map((r) => r.u1)), v1 = Math.max(...rects.map((r) => r.v1));
      const ring = [[u0 - 0.6, -0.6], [u1 + 0.6, -0.6], [u1 + 0.6, v1 + 0.6], [u0 - 0.6, v1 + 0.6]].map(([u, v]) => turnedPoint(b, u, v));
      const y = sits(b, ring);
      if (y === null) continue;
      houses.push({ ...b, y });
      kept.push(ring);
      churched = true;
      // (And a house across the street from it, closing the head's other side.)
      stand(timber(7.4, 7, 2, WASHES[0], 0.76), -side, 0, undefined, true);
      break;
    }
  }
  // The church, where there is no square, or it did not stand at its head: a small one of stone (`dealChapel`, as dungeons deals a
  // village's), its long side to the valley's street or a lane, as near the heart of the village as it fits. (Along a lane, which keeps to the lie of the land, and not a piste, which falls down it: along a piste the
  // church, some fourteen metres long, fell six and more, and it was never built.) (Its own stream.)
  if (!churched) {
    const cq = rng.fork('church'), { W, D, H, chapel } = dealChapel(cq);
    // (In the heart, on the valley's street some hundred metres up from the foot, where there is one; else the middle of the spur.)
    const mid = valley.length > 5 ? valley[5] : spur.reduce((a, p) => [a[0] + p[0] / spur.length, a[1] + p[1] / spur.length], [0, 0]);
    const tries: { x: number; z: number; th: number; d: number }[] = [];
    for (const lane of [valley, ...lanes]) for (let k = 0; k + 1 < lane.length; k++) {
      const [ax, az] = lane[k], [bx, bz] = lane[k + 1], l = Math.hypot(bx - ax, bz - az) || 1, dx = (bx - ax) / l, dz = (bz - az) / l;
      for (const side of [-1, 1]) {
        const nx = -dz * side, nz = dx * side, off = (lane === valley ? 4 : grow.laneSetback) + 1 + D / 2, x = (ax + bx) / 2 + nx * off, z = (az + bz) / 2 + nz * off;
        tries.push({ x, z, th: Math.atan2(-nz, -nx), d: Math.hypot(x - mid[0], z - mid[1]) });
      }
    }
    tries.sort((p, q) => p.d - q.d);
    for (const t of tries) {
      const b: Building = { style: 'chapel', w: W, d: D, storeys: 1, heights: [H], bays: 1, colour: [0.9, 0.88, 0.82], x: round(t.x), z: round(t.z), faces: Math.cos(t.th) < 0 ? 'w' : 'e', turn: Math.round(t.th * 1000) / 1000, chapel: { end: 1, ...chapel } };
      const rects = footprintOf(b), u0 = Math.min(...rects.map((r) => r.u0)), u1 = Math.max(...rects.map((r) => r.u1)), v1 = Math.max(...rects.map((r) => r.v1));
      const ring = [[u0 - 0.6, -0.6], [u1 + 0.6, -0.6], [u1 + 0.6, v1 + 0.6], [u0 - 0.6, v1 + 0.6]].map(([u, v]) => turnedPoint(b, u, v));
      if (!clearOfWays([valley, ...lanes].filter((l) => l.length > 1).map((points) => ({ points })), b.x, b.z, Math.max(...rects.map((r) => r.u1 - r.u0)), v1, t.th, grow.laneClear)) continue;
      const y = sits(b, ring);
      if (y === null) continue;
      houses.push({ ...b, y });
      kept.push(ring);
      break;
    }
  }
  /** A house of the village: a timber house or, two in five, a wooden one; larger where the village is thicker. */
  let n = 0;
  const deal = (density: number) => {
    const q = rng.fork(`house${n++}`);
    if (q.chance(0.4)) {
      const w = round(q.range(8.5, 12.5)), d = round(q.range(7, 8.8)), storeys = q.chance(0.3 + 0.3 * density) ? 2 : 1, tall = q.fork('heights');
      const heights = storeys === 1 ? [round(tall.range(3.1, 3.6))] : [round(tall.range(3.0, 3.4)), round(tall.range(2.8, 3.2))];
      return { style: 'wooden' as const, w, d, storeys, heights, bays: Math.max(3, Math.round((w - 2) / 2.2)), colour: q.pick(BOARDS), basement: round(q.range(0.8, 1.5)), endDoor: (q.chance(0.5) ? -1 : 1) as -1 | 1, dormers: q.int(0, w > 11 ? 3 : 2) };
    }
    const big = density > 0.6 && q.chance(0.6), small = density < 0.4 && q.chance(0.55), tall = q.fork('heights');
    const w = round(big ? q.range(8, 9.6) : small ? q.range(5.4, 6.6) : q.range(6, 8.6)), d = round(small ? q.range(5.6, 6.6) : q.range(6.2, 7.8));
    const storeys = big ? 3 : small ? (q.chance(0.6) ? 1 : 2) : q.chance(0.4) ? 3 : 2;
    const heights = [round(tall.range(2.6, 3.3)), ...Array.from({ length: storeys - 1 }, (_, m) => round(tall.range(2.35, 2.9) - m * 0.1))];
    return { style: 'timber' as const, w, d, storeys, heights, bays: w > 7.4 ? 3 : 2, colour: WASHES[(n * 3 + 1) % WASHES.length], jetty: round(q.range(0.3, 0.45)), gable: q.chance(small ? 0.35 : 0.6), door: q.pick([0.24, 0.76]) };
  };
  lineWays(ways, given, land, grow, gq.fork('houses'), (_, d) => deal(d), (lot) => {
    // (Clear of the lanes too, which `lineWays` asks only of the way a house fronts and those before it.)
    if (!clearOfWays(lanes.map((points) => ({ points })), lot.x, lot.z, lot.house.w, lot.house.d, lot.turn, grow.laneClear - 0.2)) return false;
    return place({ ...lot.house, x: round(lot.x), z: round(lot.z), faces: Math.cos(lot.turn) < 0 ? 'w' : 'e', turn: Math.round(lot.turn * 1000) / 1000 } as Building);
  });
  if (houses.filter((h) => h.style !== 'chapel').length < 6) return null;
  // Lanes that end in nothing joined on (asked: "lanes that loop"): from each end of a lane that comes to no other, straight on to the
  // nearest point of another lane or the street it can be walked to, clear of the houses, off the pistes, and not too steep; between
  // eight and forty-five metres off.
  const ways_ = [...(valley.length ? [valley] : []), ...lanes], joins: Pt[][] = [];
  const clearRun = (a: Pt, b: Pt) => {
    const l = Math.hypot(b[0] - a[0], b[1] - a[1]), nx = (a[1] - b[1]) / l, nz = (b[0] - a[0]) / l;
    if (Math.abs(height(b[0], b[1]) - height(a[0], a[1])) / l > 0.28) return false;
    for (let t = 1; t < l; t += 1) for (const off of [-1.4, 0, 1.4]) {
      const x = a[0] + ((b[0] - a[0]) * t) / l + nx * off, z = a[1] + ((b[1] - a[1]) * t) / l + nz * off;
      if (inKept(x, z) || offAt(x, z) < V.laneOff + 1 || wet(x, z)) return false;
    }
    return true;
  };
  for (const lane of lanes) for (const end of [lane[0], lane[lane.length - 1]]) {
    if (ways_.some((w) => w !== lane && offLine(w, end[0], end[1]) < 4) || joins.some((j) => offLine(j, end[0], end[1]) < 4)) continue;
    let best: Pt | null = null, bd = Infinity;
    for (const w of ways_) {
      if (w === lane) continue;
      for (let k = 0; k + 1 < w.length; k++) {
        const [ax, az] = w[k], [bx, bz] = w[k + 1], l = Math.hypot(bx - ax, bz - az);
        for (let t = 0; t <= l; t += 2) {
          const p: Pt = [ax + ((bx - ax) * t) / l, az + ((bz - az) * t) / l], d = Math.hypot(p[0] - end[0], p[1] - end[1]);
          if (d < 8 || d > 45 || d >= bd || !clearRun(end, p)) continue;
          best = p; bd = d;
        }
      }
    }
    if (best) joins.push([end, best]);
  }
  // The lake's far side, and the other side's pistes (asked, of a lodge and a boathouse across the bridge, a path to them, and houses
  // facing the other way, so that the village faces both ways: "make the village complete so"): its lodge and its boathouse, each stood nearest where it is given that it fits, facing down to the ice; then houses along the path round the lake,
  // on its landward side, and along the edges of the pistes of the runs that come into the village from the other side (Lake Wall's,
  // about the foot), their fronts to them. After all else, on streams of their own, so that the village laid before them is as it was.
  const lk = plan.lake, shore = lk?.shore ?? [], walked = [...ways_, ...joins, ...(shore.length > 1 ? [shore] : [])].map((points) => ({ points }));
  const clearOfWalks = (b: Building, m: number) => clearOfWays(walked, b.x, b.z, b.w, b.d, b.turn!, m);
  const byLake = (): void => {
    if (!lk || shore.length <= 1) return;
    /**
     * Whether a house may stand by the lake: off the pistes, clear of the others and of the ways walked, its ground falling no more
     * than its footing takes; dry (its ground half a metre over the ice), unless it is the boathouse, whose front stands out on the ice.
     * If so, its floor's height: the ground before its door, and no lower than the ice.
     */
    const sitsBy = (b: Building, ring: Pt[], dry: boolean): number | null => {
      for (const [x, z] of [...ring, [b.x, b.z] as Pt]) if (!onSnow(x, z) || offAt(x, z) < V.offPiste || (dry && height(x, z) < lk.level + 0.5)) return null;
      if (!free(ring) || !clearOfWalks(b, grow.laneClear)) return null;
      const heights = cornersOf(b).flat().map(([x, z]) => height(x, z)), front = turnedPoint(b, 0, -1.2), y = Math.max(lk.level + 0.3, height(front[0], front[1]));
      if (Math.max(...heights) - Math.min(...heights) > V.fall || Math.max(...heights) - y > V.fall) return null;
      return round(y);
    };
    /** A house stood about `at`: at the nearest point to it, within eight metres, where it fits facing down to the ice (the way the ground falls there), or nearly. */
    const standBy = (house: Omit<Building, 'x' | 'z' | 'faces' | 'turn'>, at: Pt, role: VillageHouse['role'], dry: boolean): boolean => {
      for (let r = 0; r <= 8; r++) for (let a = 0, m = Math.max(1, r * 3); a < m; a++) {
        const x = at[0] + Math.cos((a / m) * Math.PI * 2) * r, z = at[1] + Math.sin((a / m) * Math.PI * 2) * r, e = 4;
        const down = Math.atan2(height(x, z - e) - height(x, z + e), height(x - e, z) - height(x + e, z));
        for (const nudge of [0, 0.25, -0.25]) {
          const turn = Math.round((down + nudge) * 1000) / 1000, b = { ...house, x: round(x), z: round(z), faces: Math.cos(turn) < 0 ? 'w' : 'e', turn } as Building;
          const ring = oblong(b.x, b.z, b.w, b.d, turn, 0.4), y = sitsBy(b, ring, dry);
          if (y === null) continue;
          houses.push({ ...b, y, role });
          kept.push(ring);
          return true;
        }
      }
      return false;
    };
    const lq = rng.fork('lakeside');
    // (The lodge a timber house of two storeys, walked into as the inn is; the boathouse of boards, the old red, low on its stone.)
    if (lk.lodge && !standBy({ style: 'timber', w: 9.4, d: 7.8, storeys: 2, heights: [round(lq.range(3.0, 3.3)), round(lq.range(2.6, 2.9))], bays: 3, colour: WASHES[2], jetty: 0.4, gable: true, door: 0.24 }, lk.lodge, 'lodge', true)) console.warn(`${plan.name}: no lodge stood by the lake`);
    if (lk.boathouse && !standBy({ style: 'wooden', w: 8.4, d: 6.2, storeys: 1, heights: [3.0], bays: 3, colour: BOARDS[2], basement: 0.4, endDoor: 1, dormers: 0 }, lk.boathouse, 'boathouse', false)) console.warn(`${plan.name}: no boathouse stood by the lake`);
    // (The houses along the path: thinly, within thirty metres of it.)
    const byShore: GivenWay[] = [{ points: shore, clear: 2.2, setback: 3.4, span: [0, Infinity] }];
    const shoreLand: GrowLand = { open: () => true, density: (x, z) => (offLine(shore, x, z) < 30 ? 0.45 : 0), height };
    lineWays(byShore.map((g) => ({ points: g.points, kind: 'road' as const, end: 'given' as const, lined: Infinity })), byShore, shoreLand, { ...grow, houses: lk.houses ?? 14 }, lq.fork('houses'), (_, d) => deal(d), (lot) => {
      const b = { ...lot.house, x: round(lot.x), z: round(lot.z), faces: Math.cos(lot.turn) < 0 ? 'w' : 'e', turn: Math.round(lot.turn * 1000) / 1000 } as Building;
      const ring = oblong(b.x, b.z, b.w, b.d, b.turn!, 0.4), y = sitsBy(b, ring, true);
      if (y === null) return false;
      houses.push({ ...b, y });
      kept.push(ring);
      return true;
    });
  };
  // (A made tarn's, Threewaters', after the rows along the pistes, which were laid before it had one and are to stay as they were.)
  if (!lk?.made) byLake();
  // (Along the other side's pistes, within the village as it is settled about the foot.)
  const otherSide: GivenWay[] = more.flatMap((l) => [edgeLine(l, 1, footFrom(l)), edgeLine(l, -1, footFrom(l))]).filter((p) => p.length > 2).map((points) => ({ points, clear: 2.2, setback: 3.4, span: [0, Infinity] as [number, number] }));
  if (otherSide.length) lineWays(otherSide.map((g) => ({ points: g.points, kind: 'road' as const, end: 'given' as const, lined: Infinity })), otherSide, land, { ...grow, houses: 12 }, rng.fork('other side'), (_, d) => deal(d), (lot) => {
    const b = { ...lot.house, x: round(lot.x), z: round(lot.z), faces: Math.cos(lot.turn) < 0 ? 'w' : 'e', turn: Math.round(lot.turn * 1000) / 1000 } as Building;
    return clearOfWalks(b, grow.laneClear) && place(b);
  });
  if (lk?.made) byLake();
  // (What is laid by the lake, which is given, kept off the pistes: said, if not, for it to be moved.)
  if (plan.lake) for (const [x, z] of [...plan.lake.bridge, ...plan.lake.jetty, ...plan.lake.huts, [plan.lake.rink[0], plan.lake.rink[1]] as Pt]) if (outside(x, z) < 3) console.warn(`${plan.name}: by the lake, (${x}, ${z}) is ${outside(x, z).toFixed(1)} m off a piste`);
  // (The valley's street among the lanes, for its ground cut level across as theirs is, and for being in the village.)
  return {
    name: plan.name, houses, lanes: [...ways_, ...joins, ...(shore.length > 1 ? [shore] : [])].map((l) => l.map(([x, z]): Pt => [round(x), round(z)])), foot: [round(foot[0]), round(foot[1])],
    ...(square ? { square } : {}), ...(plan.lake ? { lake: plan.lake } : {}),
  };
}

/**
 * The village's ground made in the slice, before its land is made from it: each house's ground levelled at its floor's height over its
 * footprint and a metre about it, the land cut back and filled to it over a bank as broad as the cut or fill is high and three metres
 * at least; and each lane cut level across, a bench of three and a half metres along the hillside, as a track is cut. Never on a piste,
 * nor within a metre of one: the banks come back to the land before it. (In the snow at a metre and the land at four alike, so that
 * neither shows through the other.)
 */
export function levelVillage(slice: SkiSlice, v: Village): void {
  // (How far off the slice's own pistes a point is, its run's and its branches': read on a lattice of two metres as it is first asked.)
  const own = linesOf(slice).map(lineOf), offs = new Map<number, number>();
  const offPiste = (x: number, z: number) => {
    const i = Math.round(x / V.cell), j = Math.round(z / V.cell), k = i * 100003 + j;
    let o = offs.get(k);
    if (o === undefined) offs.set(k, (o = Math.min(...own.map((l) => l.outside(i * V.cell, j * V.cell)))));
    return o;
  };
  const sq = v.square;
  type Pad = { b: VillageHouse; reach: number };
  const pads: Pad[] = v.houses.map((b) => ({ b, reach: 3 }));
  for (const p of pads) {
    let most = 0;
    for (const ring of cornersOf(p.b)) for (const [x, z] of ring) most = Math.max(most, Math.abs(gridAt(slice.snow, x, z) - p.b.y) || 0);
    p.reach = Math.max(3, Math.min(9, most * 1.4));
  }
  /** How far a point is outside a house's footprint and the metre about it (less than nothing, within). */
  const outOf = (b: Building, x: number, z: number) => {
    const [u, w] = ownPoint(b, x, z);
    let best = Infinity;
    for (const r of footprintOf(b)) best = Math.min(best, Math.max(r.u0 - 1 - u, u - r.u1 - 1, r.v0 - 1 - w, w - r.v1 - 1));
    return best;
  };
  // (Each lane and each house with the box about it, so that a point of the lattice asks only those near it.)
  const lanes = v.lanes.map((points) => ({ points, box: [Math.min(...points.map((q) => q[0])) - 5, Math.min(...points.map((q) => q[1])) - 5, Math.max(...points.map((q) => q[0])) + 5, Math.max(...points.map((q) => q[1])) + 5] }));
  // (And each house in the squares of sixteen metres its ground and bank reach into: the village is ninety houses and more, and each
  // point of the lattice, asking every one, took two seconds laying a run.)
  const SQ = 16, bySquare = new Map<number, Pad[]>(), squareOf = (i: number, j: number) => i * 100003 + j;
  for (const p of pads) {
    const r = p.reach + Math.max(p.b.w, p.b.d) + 2;
    for (let i = Math.floor((p.b.x - r) / SQ); i <= Math.floor((p.b.x + r) / SQ); i++) for (let j = Math.floor((p.b.z - r) / SQ); j <= Math.floor((p.b.z + r) / SQ); j++) {
      const l = bySquare.get(squareOf(i, j));
      if (l) l.push(p); else bySquare.set(squareOf(i, j), [p]);
    }
  }
  const box = v.houses.reduce((a, b) => [Math.min(a[0], b.x - 30), Math.min(a[1], b.z - 30), Math.max(a[2], b.x + 30), Math.max(a[3], b.z + 30)], [Infinity, Infinity, -Infinity, -Infinity]);
  for (const p of v.lanes) for (const [x, z] of p) { box[0] = Math.min(box[0], x - 10); box[1] = Math.min(box[1], z - 10); box[2] = Math.max(box[2], x + 10); box[3] = Math.max(box[3], z + 10); }
  if (sq) { box[0] = Math.min(box[0], sq.x - 30); box[1] = Math.min(box[1], sq.z - 30); box[2] = Math.max(box[2], sq.x + 30); box[3] = Math.max(box[3], sq.z + 30); }
  for (const g of [slice.snow, slice.near]) {
    const i0 = Math.max(0, Math.floor((box[0] - g.x0) / g.cell)), i1 = Math.min(g.nx - 1, Math.ceil((box[2] - g.x0) / g.cell));
    const j0 = Math.max(0, Math.floor((box[1] - g.z0) / g.cell)), j1 = Math.min(g.nz - 1, Math.ceil((box[3] - g.z0) / g.cell));
    // (The land as it was, kept of the box alone and not of the whole lattice, which for the resort's snow was ninety-five megabytes
    // copied to remember under one of them; read as `gridAt` reads the lattice itself, to the same height.)
    const pw = i1 - i0 + 1, was = new Float32Array(pw * Math.max(0, j1 - j0 + 1));
    if (!g.sparse) {
      for (let j = j0; j <= j1; j++) was.set(g.data.subarray(j * g.nx + i0, j * g.nx + i1 + 1), (j - j0) * pw);
    } else {
      for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) was[(j - j0) * pw + i - i0] = gridGet(g, i, j);
    }
    const wasAt = (i: number, j: number) => (i >= i0 && i <= i1 && j >= j0 && j <= j1 ? was[(j - j0) * pw + i - i0] : gridGet(g, i, j));
    const natural = (x: number, z: number) => {
      const fx = (x - g.x0) / g.cell, fz = (z - g.z0) / g.cell;
      if (fx < 0 || fz < 0 || fx > g.nx - 1 || fz > g.nz - 1) return gridAt(slice.near, x, z);
      const i = Math.min(g.nx - 2, Math.floor(fx)), j = Math.min(g.nz - 2, Math.floor(fz)), tx = fx - i, tz = fz - j;
      const h = wasAt(i, j) * (1 - tx) * (1 - tz) + wasAt(i + 1, j) * tx * (1 - tz) + wasAt(i, j + 1) * (1 - tx) * tz + wasAt(i + 1, j + 1) * tx * tz;
      return Number.isNaN(h) ? gridAt(slice.near, x, z) : h;
    };
    for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
      const x = g.x0 + i * g.cell, z = g.z0 + j * g.cell, w = (j - j0) * pw + i - i0;
      if (Number.isNaN(was[w])) continue;
      let h = was[w], touched = false;
      // A lane's bench: level across at the lane's own height, its banks over three metres.
      for (const l of lanes) {
        if (x < l.box[0] || z < l.box[1] || x > l.box[2] || z > l.box[3]) continue;
        let best = Infinity, at = 0;
        for (let m = 0; m + 1 < l.points.length; m++) {
          const [ax, az] = l.points[m], [bx, bz] = l.points[m + 1], dx = bx - ax, dz = bz - az, t = Math.min(1, Math.max(0, ((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz || 1)));
          const d = Math.hypot(x - ax - dx * t, z - az - dz * t);
          if (d < best) { best = d; at = natural(ax + dx * t, az + dz * t); }
        }
        if (best < 4.75) { h = h + (at - h) * (1 - smooth01((best - 1.75) / 3)); touched = true; }
      }
      // Each house's ground, level within its footprint and a metre about it, and its bank about that.
      for (const p of bySquare.get(squareOf(Math.floor(x / SQ), Math.floor(z / SQ))) ?? []) {
        const o = outOf(p.b, x, z);
        if (o > p.reach) continue;
        h = o <= 0 ? p.b.y : h + (p.b.y - h) * (1 - smooth01(o / p.reach));
        touched = true;
      }
      // The square's floor, level at its own height a metre beyond its edges, and its bank over five more.
      if (sq) {
        const dx = x - sq.x, dz = z - sq.z, o = Math.max(Math.abs(dx * sq.ax + dz * sq.az) - sq.along, Math.abs(-dx * sq.az + dz * sq.ax) - sq.across) - 1;
        if (o < 5) { h = o <= 0 ? sq.y : h + (sq.y - h) * (1 - smooth01(o / 5)); touched = true; }
      }
      if (!touched) continue;
      // (Off the pistes: nothing within a metre of one is changed, and the change comes in over the next two.)
      const keep = smooth01((offPiste(x, z) - V.bankOff) / 2);
      if (keep > 0) gridSet(g, i, j, was[w] + (h - was[w]) * keep);
    }
  }
}

/**
 * Whether a point of a run's scene (its top at (`ox`, `oz`) in the world) is clear of the village: not within `V.clear` of a house
 * nor `V.laneClear` of a lane. For a cave and the forgotten slope's way, which are found after it, to keep out of it.
 */
export function villageClear(v: Village, ox: number, oz: number): (x: number, z: number) => boolean {
  const houses = v.houses.map((b) => ({ x: b.x - ox, z: b.z - oz, r: Math.hypot(b.w, b.d) / 2 + V.clear }));
  // (Each lane with the box about it, and one about the whole village: a cave's site is looked for along the whole middle of every
  // piste, nearly all of it nowhere near the village, and each place tried had asked every length of every lane, which was half the
  // time the sites took.)
  const lanes = v.lanes.map((l) => {
    const points = l.map(([x, z]): Pt => [x - ox, z - oz]), by = V.laneClear + 0.01;
    return { points, box: [Math.min(...points.map((q) => q[0])) - by, Math.min(...points.map((q) => q[1])) - by, Math.max(...points.map((q) => q[0])) + by, Math.max(...points.map((q) => q[1])) + by] };
  });
  const all = [Infinity, Infinity, -Infinity, -Infinity];
  for (const h of houses) { all[0] = Math.min(all[0], h.x - h.r - 0.01); all[1] = Math.min(all[1], h.z - h.r - 0.01); all[2] = Math.max(all[2], h.x + h.r + 0.01); all[3] = Math.max(all[3], h.z + h.r + 0.01); }
  for (const l of lanes) { all[0] = Math.min(all[0], l.box[0]); all[1] = Math.min(all[1], l.box[1]); all[2] = Math.max(all[2], l.box[2]); all[3] = Math.max(all[3], l.box[3]); }
  return (x, z) => x < all[0] || z < all[1] || x > all[2] || z > all[3]
    || (houses.every((h) => Math.hypot(x - h.x, z - h.z) > h.r) && lanes.every((l) => x < l.box[0] || z < l.box[1] || x > l.box[2] || z > l.box[3] || offLine(l.points, x, z) > V.laneClear));
}

/** A village as it is kept (`tools/village.ts` writes it), and read back. */
export const writeVillage = (v: Village): string => JSON.stringify(v);
export const readVillage = (text: string): Village => JSON.parse(text) as Village;

/** What the village is made of: the textures dungeons paints for what is built, and the materials it makes of them. */
let kit: { textures: Record<'stone' | 'wood' | 'moss' | 'plaster' | 'tile' | 'castle', TextureSet>; materials: Record<string, Material>; indoors: Record<string, Material> } | null = null;
function kitOf(size: number) {
  if (kit) return kit;
  const textures = {
    stone: generateTextureSet('stone', size, 3), wood: generateTextureSet('wood', size, 5), moss: generateTextureSet('moss', size / 2, 9),
    plaster: generateTextureSet('plaster', size, 41), tile: generateTextureSet('tile', size, 43), castle: generateTextureSet('castle', Math.min(size * 2, 2048), 89),
  };
  // (No brick is built here: the brick materials, which `makeBuiltMaterials` always makes, are made on the plaster and never drawn.)
  const materials = makeBuiltMaterials({ ...textures, redBrick: textures.plaster, buffBrick: textures.plaster }, { weathered: true, snowed: true });
  materials.window = makeWindowFor(0, textures);
  // (The glass of the houses walked into, seen through both ways: clear, and lit (`litWindows`). The builders name it so for a house
  // with its insides built, `buildBuilding`.)
  const pane = new MeshStandardNodeMaterial({ color: 0xa8bccb, roughness: 0.06, metalness: 0.1, transparent: true, opacity: 0.22, depthWrite: false });
  const paneLit = new MeshStandardNodeMaterial({ color: 0xa8bccb, roughness: 0.06, metalness: 0.1, transparent: true, opacity: 0.3, depthWrite: false });
  litWindows(paneLit);
  Object.assign(materials, { pane, paneLit });
  // (Every run is in winter: the snow on its roofs as on the land, which the game's look of the land says, and the plain look did not.)
  snowUniforms.uSnow.value = 1;
  // (And the same without the snow, for what is indoors in the houses walked into: snowed, every floor and table in them lay under snow.)
  const indoors = makeBuiltMaterials({ ...textures, redBrick: textures.plaster, buffBrick: textures.plaster }, { weathered: true, snowed: false });
  for (const m of [...Object.values(materials), ...Object.values(indoors)]) m.userData.shared = true;
  kit = { textures, materials, indoors };
  return kit;
}

/**
 * The way kept open to one walking the village, seen from above (`slope.ts`, on foot in the town): whatever of its houses stands
 * between the eye (`eye`) and it (`at`), within a few metres of the line between them, not drawn while `on`, as such a game cuts away
 * the roof one would otherwise walk under.
 */
export const seeThrough = { on: uniform(0), at: uniform(new Vector3()), eye: uniform(new Vector3()), room: uniform(new Vector4(0, 0, 0, 0)) };
/** The village's materials given the cut, once each. */
function seeThroughOf(m: MeshStandardNodeMaterial): void {
  if (m.userData.seeThrough) return;
  m.userData.seeThrough = true;
  type N = any; // eslint-disable-line @typescript-eslint/no-explicit-any
  const C = seeThrough.eye as N, d = (seeThrough.at as N).sub(C), u = (positionWorld as N).sub(C).dot(d).div(d.dot(d));
  // (Narrower toward the eye than at the one walking: cut as broad as it had been, the view lower over the houses cut great rings out of them.)
  // (Nor what is under the one walking's knees: the floor of a house walked into was cut out about its feet, the snow under it showing.)
  const off = (positionWorld as N).sub(C.add(d.mul(u.clamp(0, 1)))).length(), between = u.greaterThan(0.05).and(u.lessThan(0.93)).and(off.lessThan(float(1.4).add(u.mul(1.7)))).and((positionWorld as N).y.greaterThan((seeThrough.at as N).y.sub(0.55)));
  // (And walking in a house (asked: "you'd walk in through the house's own door ... and the cut-away from above"): all of it over its
  // ground storey's ceiling not drawn, within its reach (`room`: its middle, its reach, the height cut over), as the dungeons' rooms are.)
  const R = seeThrough.room as N, inRoom = (positionWorld as N).xz.sub(R.xy).length().lessThan(R.z).and((positionWorld as N).y.greaterThan(R.w)).and(R.z.greaterThan(0));
  const keep = select(between.and(seeThrough.on.greaterThan(0.5)).or(inRoom), float(0), float(1));
  const was = (m as N).opacityNode;
  (m as N).opacityNode = was ? was.mul(keep) : keep;
  (m as N).alphaTestNode = (m as N).alphaTestNode ?? float(0.5);
}

/**
 * The village drawn, laid in a run's land, whose top is at (`ox`, `oz`) in the world: its houses built by dungeons' builders and set
 * on their ground (`placeHouse`), with a footing of stone under each where the ground falls away below its floor; and what a skier
 * runs into (`wall`).
 */
export class VillageLook {
  readonly group = new Group();
  private readonly houses: VillageHouse[];
  private readonly lanes: Pt[][];
  private readonly geometries: BufferGeometry[] = [];
  /** The smoke from its chimneys and huts: where each column rises from (and its own moment, `w`), the puffs, and how faded each is. */
  private smoke: { spots: { x: number; y: number; z: number; w: number }[]; mesh: InstancedMesh; fade: InstancedBufferAttribute; tex: CanvasTexture } | null = null;
  /** The lakeside's bridge, as walked: its two ends and its deck's height along it (`deckAt`). */
  private bridge: { a: Pt; b: Pt; y: (t: number) => number } | null = null;
  /** The houses walked into: their rooms and what is in the way in them (`walkedHouse`). */
  private readonly entered: Walked[] = [];

  constructor(v: Village, ox: number, oz: number, ground: (x: number, z: number) => number, texSize = 512) {
    this.group.name = 'village';
    this.houses = v.houses.map((b) => ({ ...b, x: b.x - ox, z: b.z - oz }));
    this.lanes = v.lanes.map((l) => l.map(([x, z]): Pt => [x - ox, z - oz]));
    const { materials } = kitOf(texSize), into = new Map<string, MeshBuilder>(), mesh = (m: string) => { let b = into.get(m); if (!b) into.set(m, (b = new MeshBuilder())); return b; };
    // (The inn, which its builder gives a second table: the house the square gives it, else the first timber house.)
    const stone: Colour = [0.62, 0.6, 0.56], rng = new Rng(`${v.name} village look`), inn = Math.max(this.houses.findIndex((b) => b.role === 'inn'), this.houses.some((b) => b.role === 'inn') ? -1 : this.houses.findIndex((b) => b.style === 'timber'));
    this.houses.forEach((b, n) => {
      const local = new Map<string, MeshBuilder>();
      // (The inn, the shop and the lodge with their insides, to be walked into (asked: "real interiors ... walk in through the house's own door"):
      // a timber house's plan, its hall and stair and the room beside it, chambers over them, `planTimber`, built by its builder.)
      const entered = b.style === 'timber' && (b.role === 'inn' || b.role === 'shop' || b.role === 'lodge'), plan = entered ? planTimber(b) : undefined;
      if (entered && plan) this.entered.push(walkedHouse(b, plan));
      // (Built facing west at the middle, as the builders make them, and turned to face its bearing: by that bearing less a half turn.)
      buildBuilding({ ...b, x: 0, z: 0, faces: 'w', turn: undefined, ...(plan ? { plan } : {}) }, b.y, (m) => { let l = local.get(m); if (!l) local.set(m, (l = new MeshBuilder(4096))); return l; }, rng.fork(`house${n}`), stone, n === inn);
      const turn = (b.turn ?? Math.PI) - Math.PI;
      placeHouse(b, b.y, local, mesh, { facing: b.turn ?? Math.PI, foot: ground, turn: { angle: turn, x: b.x, z: b.z } });
      // The footing: from its floor down below the lowest ground under it, under each part of it.
      for (const ring of cornersOf(b)) {
        const low = Math.min(...ring.map(([x, z]) => ground(x, z)));
        if (low > b.y - 0.05) continue;
        footing(mesh('stone'), ring, low - 0.6, b.y + 0.02, [stone[0] * 0.85, stone[1] * 0.85, stone[2] * 0.85]);
      }
    });
    // What is about the houses (asked, of the village: "streets and the square drawn as trodden snow", "lamp posts lit at dusk, lit
    // windows, and chimney smoke", "the ash bridge itself", "a lakeside"): its windows lit; its ground trodden; its lamps; by its lake
    // the bridge across the bay, the jetty and the ice-fishers' huts; and smoke from its chimneys.
    litWindows(materials.window as MeshStandardNodeMaterial);
    const local = (p: Pt): Pt => [p[0] - ox, p[1] - oz], sq = v.square ? { ...v.square, x: v.square.x - ox, z: v.square.z - oz } : null;
    const lake = v.lake ? { ...v.lake, bridge: v.lake.bridge.map(local) as [Pt, Pt], jetty: v.lake.jetty.map(local) as [Pt, Pt], huts: v.lake.huts.map(local), rink: [v.lake.rink[0] - ox, v.lake.rink[1] - oz, v.lake.rink[2]] as [number, number, number], shore: v.lake.shore?.map(local) } : null;
    const foot = local(v.foot), lanes = this.lanes, street = lanes[0] ?? [];
    // (The street broad, the lanes narrower, the ways that join them narrower still; and paths from the foot down to the bridge and the
    // jetty, and from the street's start to the foot, where the runs end.)
    // (The path round the lake, the last of them where there is one, a narrow footpath.)
    const paths: { points: Pt[]; wide: number }[] = lanes.map((points, i) => ({ points, wide: i === 0 ? 4.4 : points.length <= 2 ? 2 : lake?.shore && i === lanes.length - 1 ? 2.2 : 2.8 }));
    // (To a made tarn, which is not by the foot, from the street where it comes nearest, to both ends of its bridge: the path round it goes by its jetty.)
    const nearest = (to: Pt): Pt => lanes[0].reduce((best, q) => (Math.hypot(q[0] - to[0], q[1] - to[1]) < Math.hypot(best[0] - to[0], best[1] - to[1]) ? q : best));
    if (lake) for (const end of lake.made ? lake.bridge : [lake.bridge[0], lake.jetty[0]]) paths.push({ points: [lake.made ? nearest(end) : foot, end], wide: 2.4 });
    if (street.length) paths.push({ points: [foot, street[0]], wide: 4.4 });
    this.group.add(trodden(paths, sq, ground, kitOf(texSize).textures));
    const wood = mesh('wood'), metal = mesh('metal'), glow: [number, number, number][] = [];
    if (lake) {
      const fl = frozenLake(lake, ground, ox, oz);
      if (fl) {
        this.geometries.push(fl.geometry);
        this.group.add(fl.mesh);
      }
      const lk = laidLakeside(lake, ground, wood, metal, glow);
      // (And by the boathouse, its boats: one drawn up on the ice before its doors, one upturned on trestles beside it, its slipway.)
      for (const b of this.houses) if (b.role === 'boathouse') boatsBy(b, lake.level, ground, wood);
      this.bridge = lk.bridge;
    }
    lamps(street, sq, lake, ground, wood, metal, glow);
    if (lake?.shore) shoreLamps(lake.shore, lake.level, ground, wood, metal, glow);
    this.group.add(lampGlass(glow));
    // (Smoke from most of the houses' chimneys, at a ridge's end, and from each hut's stovepipe.)
    const spots: { x: number; y: number; z: number; w: number }[] = [];
    const sr = new Rng(`${v.name} smoke`);
    for (const b of this.houses) {
      if (b.style === 'chapel' || !sr.chance(0.6)) continue;
      const top = b.y + b.heights.reduce((a, h) => a + h, 0) + (b.basement ?? 0) + Math.min(b.w, b.d) * 0.45 + 0.3;
      const [x, z] = turnedPoint(b, sr.pick([-1, 1]) * b.w * 0.28, b.d / 2);
      spots.push({ x, y: top, z, w: sr.next() });
    }
    if (lake) for (const [x, z] of lake.huts) spots.push({ x: x + 0.7, y: lake.level + 3.1, z, w: sr.next() });
    if (spots.length) this.smoke = smokeOf(spots, this.group);
    const { indoors } = kitOf(texSize);
    for (const [name, b] of into) {
      if (!b.triangleCount) continue;
      // (What is indoors, as its builder marks it, the sky not seen from it, drawn without the snow that lies on all else built facing
      // up: what is wholly so, a group of its own after what is not.)
      const g = b.build(), outdoor = materials[name] ?? materials.plaster, inner = indoors[name], idx = g.index!.array, outT: number[] = [], inT: number[] = [];
      for (let t = 0; t < idx.length; t += 3) (b.openAt(idx[t]) < 0.5 && b.openAt(idx[t + 1]) < 0.5 && b.openAt(idx[t + 2]) < 0.5 ? inT : outT).push(idx[t], idx[t + 1], idx[t + 2]);
      if (inner && inT.length) { g.setIndex([...outT, ...inT]); g.addGroup(0, outT.length, 0); g.addGroup(outT.length, inT.length, 1); }
      const m = new Mesh(g, inner && inT.length ? [outdoor, inner] : outdoor);
      for (const q of Array.isArray(m.material) ? m.material : [m.material]) if ((q as MeshStandardNodeMaterial).isNodeMaterial) seeThroughOf(q as MeshStandardNodeMaterial);
      if (!materials[name]) console.warn(`the village: no material "${name}", drawn as plaster`);
      m.castShadow = true; m.receiveShadow = true; m.name = `village ${name}`;
      this.geometries.push(g);
      this.group.add(m);
    }
  }

  /**
   * What a body `r` metres across its middle at (`x`, `z`) and `y` high is into, if it is into a house below its roof's top: how far it
   * is in, and the way out (along the ground), as the cave's rock face says it (`Cave.skiWall`).
   */
  wall(x: number, z: number, y: number, r: number): { nx: number; nz: number; into: number; what: string } | null {
    for (const b of this.houses) {
      const reach = Math.hypot(b.w, b.d) + 6;
      if (Math.abs(x - b.x) > reach || Math.abs(z - b.z) > reach) continue;
      const top = b.y + b.heights.reduce((s, h) => s + h, 0) + (b.basement ?? 0) + Math.min(b.w, b.d) * 0.6 + (b.chapel ? b.chapel.height - b.heights[0] + b.chapel.spireHeight : 0);
      if (y > top) continue;
      const [u, v] = ownPoint(b, x, z);
      for (const p of footprintOf(b)) {
        const pen = [u - (p.u0 - r), p.u1 + r - u, v - (p.v0 - r), p.v1 + r - v];
        if (pen.some((d) => d <= 0)) continue;
        const k = pen.indexOf(Math.min(...pen)), f = b.turn ?? Math.PI, fx = Math.cos(f), fz = Math.sin(f);
        // (Out across its front, `u`, is along (fz, −fx); back from its front, `v`, along (−fx, −fz).)
        const [nu, nv] = [[-1, 0], [1, 0], [0, -1], [0, 1]][k];
        return { nx: nu * fz - nv * fx, nz: -nu * fx - nv * fz, into: pen[k], what: b.style === 'chapel' ? 'ran into the church' : 'ran into a house' };
      }
    }
    return null;
  }

  /**
   * What one walking `r` across its middle at (`x`, `z`), `y` high, is into (`slopeTown.ts`): as `wall` for the houses that are shut; in a
   * house walked into, its walls but at its door and its doorways, its stair, and what stands in its room (its tables and benches, its
   * stove, as its builder lays them).
   */
  walkWall(x: number, z: number, y: number, r: number): { nx: number; nz: number; into: number } | null {
    for (const e of this.entered) {
      const [u, v] = ownPoint(e.b, x, z);
      if (u < -e.b.w / 2 - r || u > e.b.w / 2 + r || v < -r || v > e.b.d + r) continue;
      return walkedFree(e, u, v, r) ? null : { nx: 0, nz: 0, into: r };
    }
    return this.wall(x, z, y, r);
  }
  /**
   * The house walked into that a point is in (in the land's frame), if any: what it is, its middle and how far it reaches, and the height
   * its ground storey's ceiling is cut away over (`seeThrough.room`); where its lamps hang; and its floor's height.
   */
  insideOf(x: number, z: number): { role: VillageHouse['role']; x: number; z: number; reach: number; top: number; floor: number; lamps: [number, number, number][] } | null {
    for (const e of this.entered) {
      const [u, v] = ownPoint(e.b, x, z);
      if (u < -e.b.w / 2 || u > e.b.w / 2 || v < 0.15 || v > e.b.d) continue;
      return { role: e.b.role, x: e.b.x, z: e.b.z, reach: Math.hypot(e.b.w, e.b.d) / 2 + 1.5, top: e.top, floor: e.floor, lamps: e.lamps };
    }
    return null;
  }
  /**
   * Where things stand in the houses walked into, for the town to put its keepers and their furniture there and its folk at the tables
   * (`slopeTown.ts`): by each house's role, in the land's frame: the keeper behind the counter along the back of the room, and the
   * counter's middle, its way along and its length; the seats at the builder's tables, and the way each faces; where one stands to be
   * served; the floor's height.
   */
  insides(): { role: VillageHouse['role']; keeper: { x: number; z: number; face: number }; counter: { x: number; z: number; yaw: number; length: number }; served: { x: number; z: number }; seats: { x: number; z: number; face: number }[]; back: { x: number; z: number; yaw: number }[]; floor: number }[] {
    return this.entered.map((e) => ({ role: e.b.role, ...e.spots, floor: e.floor }));
  }
  /**
   * The bridge's deck under a point (in the land's frame), if the point is on it, and one walking at `y` is up on it rather than under
   * it, on the ice: for one walking it (`slopeTown.ts`).
   */
  deckAt(x: number, z: number, y = Infinity): number | null {
    const br = this.bridge;
    if (!br) return null;
    const [ax, az] = br.a, [bx, bz] = br.b, dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz, t = ((x - ax) * dx + (z - az) * dz) / l2;
    if (t < 0 || t > 1) return null;
    const off = Math.abs((x - ax) * dz - (z - az) * dx) / Math.sqrt(l2);
    return off < BRIDGE.half - 0.15 && y > br.y(t) - 1.2 ? br.y(t) : null;
  }
  /** Whether a point is beside the bridge's deck, within its rails' reach, where one walking up on it at `y` is kept on it: its rails. */
  railAt(x: number, z: number, r: number, y = Infinity): boolean {
    const br = this.bridge;
    if (!br) return false;
    const [ax, az] = br.a, [bx, bz] = br.b, dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz, t = ((x - ax) * dx + (z - az) * dz) / l2;
    if (t < 0.03 || t > 0.97) return false;
    const off = Math.abs((x - ax) * dz - (z - az) * dx) / Math.sqrt(l2);
    return Math.abs(off - BRIDGE.half) < r + 0.1 && Math.abs(y - br.y(t)) < 1.2;
  }
  /**
   * Whether a point is in the village: on a lane or a few metres off it, or about a house. There a skier is off the piste but not out
   * of bounds, as on a forgotten slope's way: the village is skied into and through.
   */
  holds(x: number, z: number): boolean {
    return this.houses.some((b) => Math.hypot(x - b.x, z - b.z) < Math.max(b.w, b.d) / 2 + 10) || this.lanes.some((l) => offLine(l, x, z) < 5);
  }

  /**
   * Where each house stands, in the land's own measures, for a script (`__slope.village()`) and the town (`slopeTown.ts`): and what it is
   * to the town, and its door, as its builder makes it (a timber house's in its front so far along it, a wooden house's in an end wall
   * near the front, the church's in its front toward its tower), the ground just out of it and the way out.
   */
  list(): { style: string; x: number; z: number; y: number; w: number; d: number; turn: number; role?: VillageHouse['role']; door: { x: number; z: number; nx: number; nz: number } }[] {
    return this.houses.map((b) => {
      const f = b.turn ?? Math.PI, fx = Math.cos(f), fz = Math.sin(f);
      const [u, v, nx, nz] = b.style === 'wooden' && b.endDoor ? [b.endDoor * (b.w / 2 + 0.9), 1.5, fz * b.endDoor, -fx * b.endDoor] : b.style === 'chapel' ? [(b.chapel?.end ?? 1) * (b.w / 4), -0.9, fx, fz] : [b.w * ((b.door ?? 0.24) - 0.5), -0.9, fx, fz];
      const [x, z] = turnedPoint(b, u, v);
      return { style: b.style, x: round(b.x), z: round(b.z), y: b.y, w: b.w, d: b.d, turn: f, ...(b.role ? { role: b.role } : {}), door: { x: round(x), z: round(z), nx, nz } };
    });
  }
  /**
   * A moment on: the smoke from its chimneys and its ice-fishers' stovepipes drifting up, each puff turned to the eye (`eye`, in the
   * land's frame, as the village is laid).
   */
  private readonly smokeM = new Matrix4();
  private readonly smokeQ = new Quaternion();
  private readonly smokeSc = new Vector3();
  private readonly smokeP = new Vector3();

  update(dt: number, seconds: number, eye: Vector3): void {
    const s = this.smoke;
    if (!s) return;
    const m = this.smokeM, q = this.smokeQ, sc = this.smokeSc, p = this.smokeP;
    s.spots.forEach((at, i) => {
      for (let k = 0; k < SMOKE.puffs; k++) {
        const n = i * SMOKE.puffs + k, life = fract1(seconds / SMOKE.rise + k / SMOKE.puffs + at.w), size = SMOKE.size[0] + (SMOKE.size[1] - SMOKE.size[0]) * life;
        p.set(at.x + Math.sin(seconds * 0.4 + n) * 0.3 * life + SMOKE.drift[0] * life, at.y + life * SMOKE.high, at.z + SMOKE.drift[1] * life);
        q.setFromAxisAngle(UP, Math.atan2(eye.x - p.x, eye.z - p.z));
        s.mesh.setMatrixAt(n, m.compose(p, q, sc.set(size, size, 1)));
        s.fade.setX(n, 0.42 * Math.min(1, life / 0.12) * (1 - life));
      }
    });
    void dt;
    s.mesh.instanceMatrix.needsUpdate = true;
    s.fade.needsUpdate = true;
  }

  dispose(): void {
    for (const g of this.geometries) g.dispose();
    this.smoke?.tex.dispose();
    this.group.removeFromParent();
  }
}

/** A block of stone under a house: its four corners, from `y0` up to `y1`, its sides (its top is the house's floor). */
function footing(m: MeshBuilder, ring: Pt[], y0: number, y1: number, c: Colour): void {
  const face = (pts: [number, number, number][], nx: number, ny: number, nz: number) => {
    const ids = pts.map(([x, y, z], i) => m.addVertex(x, y, z, nx, ny, nz, i === 1 || i === 2 ? 1 : 0, i >= 2 ? 1 : 0, c[0], c[1], c[2]));
    m.addTriangle(ids[0], ids[1], ids[2]); m.addTriangle(ids[0], ids[2], ids[3]);
  };
  // (Each side facing out of the ring, whichever way round the ring goes, told from its middle; and its corners going round
  // anticlockwise as it is seen from outside, from the corner on the left as one looks at it, which is the one along (−nz, nx).)
  const cx = ring.reduce((s, p) => s + p[0], 0) / ring.length, cz = ring.reduce((s, p) => s + p[1], 0) / ring.length;
  for (let i = 0; i < ring.length; i++) {
    const [ax, az] = ring[i], [bx, bz] = ring[(i + 1) % ring.length], l = Math.hypot(bx - ax, bz - az) || 1;
    let nx = (bz - az) / l, nz = -(bx - ax) / l;
    if (((ax + bx) / 2 - cx) * nx + ((az + bz) / 2 - cz) * nz < 0) { nx = -nx; nz = -nz; }
    const [p, q] = (bx - ax) * nz - (bz - az) * nx > 0 ? [[ax, az], [bx, bz]] : [[bx, bz], [ax, az]];
    face([[p[0], y0, p[1]], [q[0], y0, q[1]], [q[0], y1, q[1]], [p[0], y1, p[1]]], nx, 0, nz);
  }
}

const UP = new Vector3(0, 1, 0);
const fract1 = (x: number) => x - Math.floor(x);
type N = any; // eslint-disable-line @typescript-eslint/no-explicit-any

/**
 * How far the light has gone toward dusk (0 the day, 1 dusk), which the village's lit windows and lamps follow, a few lit by day and all
 * of them at dusk: the game's (`slope.ts`, the dusk a raid comes in).
 */
export const villageDusk = uniform(0);
/** How well the village is doing (0 to 1), more of its windows lit the more (asked: "houses light up as the town does well"): the game's, by the dungeons cleared. */
export const villageCheer = uniform(0);

/** The village's windows lit (asked: "lit windows"): warm, each pane its own by where it is, a third of them by day and most at dusk. */
function litWindows(m: MeshStandardNodeMaterial): void {
  if (m.userData.lit) return;
  m.userData.lit = true;
  const p = positionWorld as N, cell = p.xz.div(1.3).floor().add(p.y.div(2.6).floor().mul(7.31)) as N;
  const seed = fract(sin(cell.dot(vec2(12.9898, 78.233))).mul(43758.5453)) as N;
  const on = smoothstep(float(0.66).sub((villageDusk as N).mul(0.5)).sub((villageCheer as N).mul(0.3)), float(0.7).sub((villageDusk as N).mul(0.5)).sub((villageCheer as N).mul(0.3)), seed) as N;
  m.emissiveNode = vec3(1.0, 0.62, 0.3).mul(on).mul(float(0.35).add((villageDusk as N).mul(1.6)));
}

/**
 * The village's ground trodden (asked: "streets and the square drawn as trodden snow, with ruts, footprints, cobbles showing through on
 * the square and sledge tracks"): along each of its ways a band of snow packed grey and rutted, its edges fading into the snow about it;
 * its square cobbled, the stones showing through the snow between them; laid a hand over the ground, drawn over it.
 */
function trodden(ways: { points: Pt[]; wide: number }[], sq: VillageSquare | null, ground: (x: number, z: number) => number, t: Record<string, TextureSet>): Mesh {
  const pos: number[] = [], uvs: number[] = [], fade: number[] = [], cob: number[] = [], idx: number[] = [];
  const ACROSS = [-1, -0.55, 0, 0.55, 1], FADE = [0, 0.8, 1, 0.8, 0];
  for (const { points, wide } of ways) {
    // (Every metre and a half along, a row across it.)
    const rows: { x: number; z: number; dx: number; dz: number; s: number }[] = [];
    let s = 0;
    for (let k = 0; k + 1 < points.length; k++) {
      const [ax, az] = points[k], [bx, bz] = points[k + 1], l = Math.hypot(bx - ax, bz - az);
      if (l < 0.01) continue;
      for (let a = 0; a < l; a += 1.5) rows.push({ x: ax + ((bx - ax) * a) / l, z: az + ((bz - az) * a) / l, dx: (bx - ax) / l, dz: (bz - az) / l, s: s + a });
      s += l;
      if (k + 2 === points.length) rows.push({ x: bx, z: bz, dx: (bx - ax) / l, dz: (bz - az) / l, s });
    }
    if (rows.length < 2) continue;
    const first = pos.length / 3;
    for (const r of rows) for (let k = 0; k < ACROSS.length; k++) {
      const off = (ACROSS[k] * wide) / 2, x = r.x - r.dz * off, z = r.z + r.dx * off;
      pos.push(x, ground(x, z) + 0.06, z); uvs.push(r.s / 3, off / 3); fade.push(FADE[k]); cob.push(0);
    }
    for (let i = 0; i + 1 < rows.length; i++) for (let k = 0; k + 1 < ACROSS.length; k++) {
      const a = first + i * ACROSS.length + k, b = a + 1, c = a + ACROSS.length, d = c + 1;
      idx.push(a, c, b, b, c, d);
    }
  }
  if (sq) {
    // (The square, a lattice of a metre and a half over it and a metre and a half beyond its edges, fading there.)
    const first = pos.length / 3, nA = Math.ceil((sq.along + 1.5) / 1.5) * 2 + 1, nB = Math.ceil((sq.across + 1.5) / 1.5) * 2 + 1;
    for (let i = 0; i < nA; i++) for (let j = 0; j < nB; j++) {
      const a = -(sq.along + 1.5) + (i * 2 * (sq.along + 1.5)) / (nA - 1), b = -(sq.across + 1.5) + (j * 2 * (sq.across + 1.5)) / (nB - 1);
      const x = sq.x + sq.ax * a - sq.az * b, z = sq.z + sq.az * a + sq.ax * b, out = Math.max(Math.abs(a) - sq.along, Math.abs(b) - sq.across);
      pos.push(x, ground(x, z) + 0.07, z); uvs.push(a / 2.2, b / 2.2); fade.push(Math.max(0, Math.min(1, 1 - out / 1.5))); cob.push(1);
    }
    for (let i = 0; i + 1 < nA; i++) for (let j = 0; j + 1 < nB; j++) {
      const a = first + i * nB + j, b = a + 1, c = a + nB, d = c + 1;
      idx.push(a, b, c, b, d, c);
    }
  }
  const g = new BufferGeometry();
  g.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3));
  g.setAttribute('uv', new BufferAttribute(new Float32Array(uvs), 2));
  g.setAttribute('aFade', new BufferAttribute(new Float32Array(fade), 1));
  g.setAttribute('aCobble', new BufferAttribute(new Float32Array(cob), 1));
  g.setIndex(idx);
  g.computeVertexNormals();
  // (Packed snow, a little grey, darker and browner in its ruts and where it is worn through; on the square, the cobbles' stone showing
  // where the snow is thin over them, white between them.)
  const m = new MeshStandardNodeMaterial({ roughness: 0.92, transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2 });
  const grain = texture(t.plaster.map, (uv() as N).mul(0.7)) as N, wear = texture(t.moss.map, (uv() as N).mul(0.23)) as N, stone = texture(t.stone.map, uv()) as N;
  const ruts = smoothstep(0.45, 0.75, (wear.r as N).add((grain.g as N).mul(0.3))) as N;
  // (Darker than the snow by enough to be seen as a way from above: packed grey, its ruts brown where wheels and runners wore it through.)
  const packed = mix(vec3(0.7, 0.7, 0.72), vec3(0.46, 0.41, 0.37), ruts.mul(0.85)) as N;
  const cobbled = mix(vec3(0.86, 0.88, 0.92), (stone.rgb as N).mul(0.85), smoothstep(0.42, 0.58, stone.a as N).mul(0.8)) as N;
  m.colorNode = mix(packed, cobbled, attribute('aCobble', 'float') as N);
  m.opacityNode = (attribute('aFade', 'float') as N).mul(0.88);
  const mesh = new Mesh(g, m);
  mesh.receiveShadow = true;
  mesh.name = 'village ground';
  mesh.renderOrder = 1;
  return mesh;
}

/**
 * Glacial frozen alpine tarn & swept skating rink ice: two-layer refracted parallax fracture cracks and frozen air-bubble clusters
 * suspended inside clear dark blue-teal winter ice (`ior = 1.31`), with criss-cross skate-blade swirls on the swept rink and
 * wind-blown snow feathering along the shoreline and rink snowbank rim.
 */
function frozenLake(lake: Lakeside, ground: (x: number, z: number) => number, ox: number, oz: number): { mesh: Mesh; geometry: BufferGeometry } | null {
  const pos: number[] = [], shoreAttr: number[] = [], rinkAttr: number[] = [], idx: number[] = [];
  const y = lake.level + 0.05;
  const [rx0, rz0, rinkR] = lake.rink;
  const invRink = 1 / Math.max(rinkR, 1);

  if (lake.made) {
    const cx = lake.made.at[0] - ox, cz = lake.made.at[1] - oz;
    const ax = lake.made.long * 0.5, bz = lake.made.broad * 0.5;
    const co = Math.cos(lake.made.turn), si = Math.sin(lake.made.turn);
    const segs = 48, rings = 12;
    pos.push(cx, y, cz);
    shoreAttr.push(0);
    rinkAttr.push(Math.hypot(cx - rx0, cz - rz0) * invRink);
    for (let r = 1; r <= rings; r++) {
      const f = r / rings;
      for (let s = 0; s < segs; s++) {
        const a = (s * Math.PI * 2) / segs;
        const u = Math.cos(a) * ax * f, v = Math.sin(a) * bz * f;
        const wx = cx + u * co - v * si, wz = cz + u * si + v * co;
        pos.push(wx, y, wz);
        shoreAttr.push(f);
        rinkAttr.push(Math.hypot(wx - rx0, wz - rz0) * invRink);
      }
    }
    for (let s = 0; s < segs; s++) idx.push(0, 1 + ((s + 1) % segs), 1 + s);
    for (let r = 1; r < rings; r++) {
      const b0 = 1 + (r - 1) * segs, b1 = 1 + r * segs;
      for (let s = 0; s < segs; s++) {
        const s1 = (s + 1) % segs;
        idx.push(b0 + s, b0 + s1, b1 + s, b0 + s1, b1 + s1, b1 + s);
      }
    }
  } else {
    const pts: Pt[] = [...(lake.shore ?? []), ...lake.bridge, ...lake.jetty, ...lake.huts, [rx0, rz0]];
    if (!pts.length) return null;
    let minX = Infinity, maxX = -Infinity, minZ = Infinity, maxZ = -Infinity;
    for (const [px, pz] of pts) {
      if (px < minX) minX = px;
      if (px > maxX) maxX = px;
      if (pz < minZ) minZ = pz;
      if (pz > maxZ) maxZ = pz;
    }
    const pad = 28, step = 2.0;
    const x0 = Math.floor((minX - pad) / step) * step, x1 = Math.ceil((maxX + pad) / step) * step;
    const z0 = Math.floor((minZ - pad) / step) * step, z1 = Math.ceil((maxZ + pad) / step) * step;
    const nx = Math.max(2, Math.round((x1 - x0) / step) + 1), nz = Math.max(2, Math.round((z1 - z0) / step) + 1);
    const gh = new Float32Array(nx * nz);
    const vid = new Int32Array(nx * nz).fill(-1);
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) gh[j * nx + i] = ground(x0 + i * step, z0 + j * step);
    const addV = (i: number, j: number): number => {
      const k = j * nx + i;
      if (vid[k] >= 0) return vid[k];
      const wx = x0 + i * step, wz = z0 + j * step;
      const v = pos.length / 3;
      vid[k] = v;
      pos.push(wx, y, wz);
      shoreAttr.push(Math.max(0, Math.min(1, (gh[k] - (lake.level - 0.15)) / 0.45)));
      rinkAttr.push(Math.hypot(wx - rx0, wz - rz0) * invRink);
      return v;
    };
    for (let j = 0; j + 1 < nz; j++) for (let i = 0; i + 1 < nx; i++) {
      const k00 = j * nx + i, k10 = k00 + 1, k01 = k00 + nx, k11 = k01 + 1;
      if (Math.min(gh[k00], gh[k10], gh[k01], gh[k11]) <= lake.level + 0.3) {
        const a = addV(i, j), b = addV(i + 1, j), c = addV(i, j + 1), d = addV(i + 1, j + 1);
        idx.push(a, c, b, b, c, d);
      }
    }
  }
  if (!idx.length) return null;

  const g = new BufferGeometry();
  g.setAttribute('position', new BufferAttribute(new Float32Array(pos), 3));
  g.setAttribute('aShore', new BufferAttribute(new Float32Array(shoreAttr), 1));
  g.setAttribute('aRink', new BufferAttribute(new Float32Array(rinkAttr), 1));
  g.setIndex(idx);
  g.computeVertexNormals();

  const iceHash = (p: N): N => fract(sin(dot(p, vec2(127.1, 311.7))).mul(43758.5453123));
  const iceNoise = (p: N): N => {
    const i: N = floor(p), f: N = fract(p), u: N = f.mul(f).mul(float(3).sub(f.mul(2)));
    return mix(mix(iceHash(i), iceHash(i.add(vec2(1, 0))), u.x), mix(iceHash(i.add(vec2(0, 1))), iceHash(i.add(vec2(1, 1))), u.x), u.y);
  };
  const ridgeCrack = (p: N): N => smoothstep(0.92, 0.99, float(1).sub(abs(iceNoise(p).mul(2).sub(1))));
  const bubbleCluster = (p: N): N => {
    const c: N = floor(p), f: N = fract(p);
    const seed: N = iceHash(c.add(vec2(19.3, 41.7)));
    const center: N = vec2(fract(seed.mul(13.7)).mul(0.5).add(0.25), fract(seed.mul(29.3)).mul(0.5).add(0.25));
    return smoothstep(0.22, 0.04, length(f.sub(center))).mul(smoothstep(0.45, 0.75, seed));
  };

  const P = positionWorld as N;
  const shore = attribute('aShore', 'float') as N;
  const rink = attribute('aRink', 'float') as N;
  const V: N = normalize((cameraPosition as N).sub(P));
  // Snell refraction (ior = 1.31) off flat ice sheet into sub-surface parallax crack & bubble layers.
  const sinT2: N = max(float(0), float(1).sub(V.y.mul(V.y))).div(1.7161);
  const cosT: N = max(pow(max(float(0.0625), float(1).sub(sinT2)), 0.5), 0.25);
  const refrSlope: N = V.xz.negate().div(float(1.31).mul(cosT));
  const p1 = P.xz.add(refrSlope.mul(0.28)), p2 = P.xz.add(refrSlope.mul(0.72));

  const crack1 = ridgeCrack(p1.mul(0.55)).mul(0.85).add(ridgeCrack(p1.mul(1.9).add(4.2)).mul(0.45));
  const crack2 = ridgeCrack(p2.mul(0.42).add(9.1)).mul(0.65).add(ridgeCrack(p2.mul(1.35).add(2.7)).mul(0.32));
  const cracks = clamp(crack1.add(crack2.mul(0.62)), 0, 1);
  const bubbles = clamp(bubbleCluster(p1.mul(4.5)).mul(0.65).add(bubbleCluster(p2.mul(2.8).add(7.1)).mul(0.45)), 0, 1);

  const deepCol = mix(vec3(0.05, 0.16, 0.25), vec3(0.16, 0.34, 0.44), clamp(shore.mul(0.85), 0, 1));
  const iceInterior = deepCol.add(vec3(0.28, 0.46, 0.56).mul(cracks.mul(0.55))).add(vec3(0.64, 0.78, 0.88).mul(bubbles.mul(0.55)));

  const rinkMask = smoothstep(1.04, 0.86, rink);
  const swirl = abs(sin(rink.mul(36).add(iceNoise(P.xz.mul(1.6)).mul(4.2)))).mul(0.5)
    .add(abs(sin((P.x.add(P.z)).mul(7.5).add(iceNoise(P.xz.mul(2.9)).mul(2.4)))).mul(0.5));
  const skateMarks = smoothstep(0.72, 0.98, swirl).mul(rinkMask);
  const rinkRimSnow = smoothstep(0.90, 0.99, rink).mul(smoothstep(1.12, 1.01, rink)).mul(0.88);
  const shoreDrift = iceNoise(P.xz.mul(0.22)).mul(0.6).add(iceNoise(P.xz.mul(0.85)).mul(0.4));
  const snowMask = clamp(smoothstep(0.62, 0.96, shore.add(shoreDrift.sub(0.5).mul(0.26))).mul(float(1).sub(rinkMask.mul(0.85))).add(rinkRimSnow), 0, 1);

  const fresnel = pow(max(float(0), float(1).sub(max(V.y, 0))), 4);
  const skyTint = vec3(0.56, 0.72, 0.94);
  const iceSurface = mix(iceInterior.sub(vec3(0.02, 0.03, 0.03).mul(rinkMask)).add(vec3(0.26, 0.31, 0.36).mul(skateMarks.mul(0.42))), skyTint, fresnel.mul(0.58));

  // Subtle surface ripple + swept rink skate-cut normal perturbation transformed cleanly to view space.
  const nPert = vec2(iceNoise(P.xz.mul(0.9).add(vec2(0.15, 0))).sub(iceNoise(P.xz.mul(0.9).sub(vec2(0.15, 0)))), iceNoise(P.xz.mul(0.9).add(vec2(0, 0.15))).sub(iceNoise(P.xz.mul(0.9).sub(vec2(0, 0.15)))));
  const surfN = normalize(vec3(nPert.x.mul(-0.18), 1, nPert.y.mul(-0.18)));

  const m = new MeshStandardNodeMaterial({ roughness: 0.14, metalness: 0.04, transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -1, polygonOffsetUnits: -1 });
  m.normalNode = transformNormalToView(surfN);
  m.colorNode = vec4(mix(iceSurface, vec3(0.92, 0.95, 0.99), snowMask), 1);
  m.roughnessNode = mix(clamp(float(0.12).add(skateMarks.mul(0.16)).sub(rinkMask.mul(0.03)), 0.08, 0.34), float(0.78), snowMask);
  m.opacityNode = smoothstep(1.0, 0.86, shore).mul(mix(0.94, 0.98, snowMask));
  glinting(m, snowGlints(mix(float(0.14), float(0.42), snowMask)));

  const mesh = new Mesh(g, m);
  mesh.receiveShadow = true;
  mesh.name = 'village frozen lake';
  mesh.renderOrder = 1;
  return { mesh, geometry: g };
}

/** The bridge's measures: half its deck's breadth, its rails' height, how often its posts and its trestles stand, how high it arches. */
const BRIDGE = { half: 1.3, rail: 1.05, posts: 2.4, trestles: 6, arch: 1.2 };

/**
 * A bridge's deck: how high it is, `t` of the way across. Made out here and not where the bridge is laid: it is kept for as long as
 * the village is, to be walked on, and made in there it kept all that the bridge was laid with too, the village's builders of wood
 * and metal with every point they had been given, eighty megabytes of them.
 */
const deckOf = (y0: number, y1: number, lift: number) => (t: number) => y0 + (y1 - y0) * t + lift * Math.sin(Math.PI * t);

/**
 * What is laid by the lake (`Lakeside`): the bridge across its bay, of timber, its deck arched a little over the ice between its
 * shores, railed either side, on trestles where it stands up off the ice; the jetty off its shore, on posts; the ice-fishers' huts, of
 * boards, each with a door and a stovepipe. Into the village's own meshes; what glows (the lamps on the bridge's and the jetty's ends)
 * given back in `glow`. Gives back the bridge as walked.
 */
function laidLakeside(lake: Lakeside, ground: (x: number, z: number) => number, wood: MeshBuilder, metal: MeshBuilder, glow: [number, number, number][]) {
  const timber: Colour = [0.5, 0.36, 0.24], dark: Colour = [0.34, 0.24, 0.16], iron: Colour = [0.16, 0.16, 0.17];
  const [[ax, az], [bx, bz]] = lake.bridge, L = Math.hypot(bx - ax, bz - az), dx = (bx - ax) / L, dz = (bz - az) / L, yaw = Math.atan2(dx, dz);
  const y0 = ground(ax, az) + 0.25, y1 = ground(bx, bz) + 0.25, lift = Math.max(BRIDGE.arch, lake.level + 2.2 - (y0 + y1) / 2);
  const deck = deckOf(y0, y1, lift);
  const at = (t: number, off: number): Pt => [ax + dx * L * t - dz * off, az + dz * L * t + dx * off];
  // (The deck, a plank's length at a time, tipped as it climbs and falls.)
  for (let a = 0; a < L; a += 1.2) {
    const t0 = a / L, t1 = Math.min(1, (a + 1.2) / L), [cx, cz] = at((t0 + t1) / 2, 0), pitch = Math.atan2(deck(t1) - deck(t0), (t1 - t0) * L);
    boxInto(wood, [cx, (deck(t0) + deck(t1)) / 2 - 0.08, cz], [BRIDGE.half, 0.08, ((t1 - t0) * L) / 2 + 0.02], yaw, timber, pitch);
  }
  // (Its rails: posts either side, a rail along their tops; its trestles where it stands up off the ice or the ground.)
  for (let a = 0; a <= L + 0.01; a += BRIDGE.posts) {
    const t = Math.min(1, a / L);
    for (const side of [-1, 1]) {
      const [px, pz] = at(t, side * (BRIDGE.half - 0.08));
      boxInto(wood, [px, deck(t) + BRIDGE.rail / 2, pz], [0.07, BRIDGE.rail / 2, 0.07], yaw, dark);
      if (a + BRIDGE.posts <= L + 0.01) {
        const t1 = Math.min(1, (a + BRIDGE.posts) / L), [qx, qz] = at((t + t1) / 2, side * (BRIDGE.half - 0.08)), pitch = Math.atan2(deck(t1) - deck(t), (t1 - t) * L);
        boxInto(wood, [qx, (deck(t) + deck(t1)) / 2 + BRIDGE.rail, qz], [0.05, 0.06, ((t1 - t) * L) / 2 + 0.05], yaw, dark, pitch);
      }
    }
  }
  for (let a = BRIDGE.trestles / 2; a < L; a += BRIDGE.trestles) {
    const t = a / L, [cx, cz] = at(t, 0), under = Math.min(ground(cx, cz), lake.level), top = deck(t) - 0.16;
    if (top - under < 0.6) continue;
    for (const side of [-1, 1]) { const [px, pz] = at(t, side * (BRIDGE.half - 0.25)); boxInto(wood, [px, (top + under) / 2 - 0.2, pz], [0.12, (top - under) / 2 + 0.2, 0.12], yaw, dark); }
    boxInto(wood, [cx, top - 0.12, cz], [BRIDGE.half - 0.1, 0.1, 0.12], yaw, dark);
  }
  // (Lamps on posts at its two ends.)
  for (const t of [0, 1]) { const [px, pz] = at(t, 1.7); lampAt(px, ground(px, pz), pz, wood, metal, glow); }
  // The jetty: level a little over the ice, out from the shore, on posts.
  const [[jx, jz], [kx, kz]] = lake.jetty, JL = Math.hypot(kx - jx, kz - jz), jdx = (kx - jx) / JL, jdz = (kz - jz) / JL, jyaw = Math.atan2(jdx, jdz), jy = Math.max(lake.level + 0.7, ground(jx, jz) + 0.1);
  for (let a = 0; a < JL; a += 1.2) {
    const cx = jx + jdx * (a + 0.6), cz = jz + jdz * (a + 0.6);
    boxInto(wood, [cx, jy - 0.07, cz], [1.0, 0.07, 0.62], jyaw, timber);
  }
  for (let a = 0; a <= JL; a += 2.4) for (const side of [-1, 1]) {
    const px = jx + jdx * a - jdz * side * 0.9, pz = jz + jdz * a + jdx * side * 0.9, under = Math.min(ground(px, pz), lake.level);
    boxInto(wood, [px, (jy + 0.4 + under) / 2 - 0.2, pz], [0.1, (jy + 0.4 - under) / 2 + 0.2, 0.1], jyaw, dark);
  }
  lampAt(kx - jdz * 1.1, jy, kz + jdx * 1.1, wood, metal, glow);
  // The huts on the ice: of boards, red or weathered, a pitched roof, a door to the south, a stovepipe.
  lake.huts.forEach(([x, z], i) => {
    const yaw_ = i * 1.3, y = lake.level, c: Colour = i % 2 ? [0.55, 0.2, 0.13] : [0.5, 0.42, 0.32];
    boxInto(wood, [x, y + 1.0, z], [1.1, 1.0, 1.3], yaw_, c);
    for (const side of [-1, 1]) boxInto(wood, [x + Math.cos(yaw_) * side * 0.62, y + 2.25, z - Math.sin(yaw_) * side * 0.62], [0.7, 0.05, 1.45], yaw_, dark, 0);
    boxInto(wood, [x, y + 2.42, z], [0.12, 0.08, 1.45], yaw_, dark);
    boxInto(wood, [x + Math.sin(yaw_) * 1.31, y + 0.85, z + Math.cos(yaw_) * 1.31], [0.4, 0.8, 0.03], yaw_, dark);
    boxInto(metal, [x + 0.7, y + 2.6, z], [0.07, 0.5, 0.07], 0, iron);
  });
  return { bridge: { a: lake.bridge[0], b: lake.bridge[1], y: deck } };
}

/** A lamp on a post: a post, an arm, the lantern hung from it (its glass, which glows, given back in `glow`). */
function lampAt(x: number, y: number, z: number, wood: MeshBuilder, metal: MeshBuilder, glow: [number, number, number][], yaw = 0): void {
  const iron: Colour = [0.14, 0.14, 0.15];
  boxInto(wood, [x, y + 1.6, z], [0.08, 1.6, 0.08], yaw, [0.3, 0.22, 0.16]);
  boxInto(metal, [x + Math.sin(yaw) * 0.3, y + 3.1, z + Math.cos(yaw) * 0.3], [0.03, 0.03, 0.34], yaw, iron);
  const lx = x + Math.sin(yaw) * 0.55, lz = z + Math.cos(yaw) * 0.55;
  boxInto(metal, [lx, y + 2.98, lz], [0.15, 0.03, 0.15], yaw, iron);
  boxInto(metal, [lx, y + 2.6, lz], [0.13, 0.02, 0.13], yaw, iron);
  glow.push([lx, y + 2.78, lz]);
}

/**
 * The lamps of the village (asked: "lamp posts lit at dusk"): along its street every twenty metres or so, either side of it in turn
 * a little off its trodden way; about its square, at its corners and the middles of its sides.
 */
function lamps(street: Pt[], sq: VillageSquare | null, lake: unknown, ground: (x: number, z: number) => number, wood: MeshBuilder, metal: MeshBuilder, glow: [number, number, number][]): void {
  void lake;
  let s = 0, next = 6, side = 1;
  for (let k = 0; k + 1 < street.length; k++) {
    const [ax, az] = street[k], [bx, bz] = street[k + 1], l = Math.hypot(bx - ax, bz - az), dx = (bx - ax) / l, dz = (bz - az) / l;
    while (next <= s + l) {
      const a = next - s, x = ax + dx * a - dz * side * 3.1, z = az + dz * a + dx * side * 3.1;
      const inSq = sq && Math.abs((x - sq.x) * sq.ax + (z - sq.z) * sq.az) < sq.along + 3 && Math.abs(-(x - sq.x) * sq.az + (z - sq.z) * sq.ax) < sq.across + 3;
      if (!inSq) lampAt(x, ground(x, z), z, wood, metal, glow, Math.atan2(dz * side, -dx * side));
      next += 21; side = -side;
    }
    s += l;
  }
  if (sq) for (const [a, b] of [[-1, -1], [1, -1], [1, 1], [-1, 1], [0, -1], [0, 1]]) {
    const x = sq.x + sq.ax * a * (sq.along - 0.6) - sq.az * b * (sq.across - 0.6), z = sq.z + sq.az * a * (sq.along - 0.6) + sq.ax * b * (sq.across - 0.6);
    lampAt(x, ground(x, z), z, wood, metal, glow, Math.atan2(-(x - sq.x), -(z - sq.z)));
  }
}

/**
 * The lamps along the path round the lake's far side, every twenty-four metres or so, on its landward side: the way across the bridge to
 * the lodge to be seen at dusk from the village.
 */
function shoreLamps(shore: Pt[], level: number, ground: (x: number, z: number) => number, wood: MeshBuilder, metal: MeshBuilder, glow: [number, number, number][]): void {
  let s = 0, next = 10;
  for (let k = 0; k + 1 < shore.length; k++) {
    const [ax, az] = shore[k], [bx, bz] = shore[k + 1], l = Math.hypot(bx - ax, bz - az) || 1, dx = (bx - ax) / l, dz = (bz - az) / l;
    while (next <= s + l) {
      const a = next - s, mx = ax + dx * a, mz = az + dz * a;
      // (Whichever side of the path is the higher: away from the ice.)
      const side = ground(mx - dz * 3, mz + dx * 3) >= ground(mx + dz * 3, mz - dx * 3) ? 1 : -1, x = mx - dz * side * 2.2, z = mz + dx * side * 2.2;
      if (ground(x, z) > level + 0.3) lampAt(x, ground(x, z), z, wood, metal, glow, Math.atan2(dz * side, -dx * side));
      next += 24;
    }
    s += l;
  }
}

/**
 * A rowing boat of boards (into `m`): its hull in sections from stem to stern, pointed at both ends and its sheer rising to them, open,
 * and its thwarts; at (`x`, `y`, `z`), its keel's bottom at `y`, along `yaw`; or upturned, its gunwale at `y`, as boats are laid up for
 * the winter. Both sides of its boards drawn.
 */
function boatInto(m: MeshBuilder, x: number, y: number, z: number, yaw: number, upturned: boolean, col: Colour): void {
  const L = 4.4, B = 0.68, D = 0.56, N = 10, sy = Math.sin(yaw), cy = Math.cos(yaw), flip = upturned ? -1 : 1, base = upturned ? D + 0.12 : 0;
  // (A point of the hull in its own measures: along it from its middle, across, and up from its keel; turned and set where it lies.)
  const put = (a: number, c: number, h: number): [number, number, number] => [x + sy * a + cy * c, y + base + flip * h, z + cy * a - sy * c];
  const section = (t: number): [number, number][] => {
    const half = B * Math.pow(Math.sin(Math.PI * t), 0.55), sheer = D + 0.16 * (2 * t - 1) ** 2, keel = 0.06 + 0.1 * (1 - Math.sin(Math.PI * t));
    return [[-half, sheer], [-half * 0.82, D * 0.42 + keel * 0.5], [-half * 0.35, keel], [half * 0.35, keel], [half * 0.82, D * 0.42 + keel * 0.5], [half, sheer]];
  };
  const quad = (p: [number, number, number][], shade: number) => {
    const [a, b, c] = p, ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    let nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    const nl = Math.hypot(nx, ny, nz) || 1;
    nx /= nl; ny /= nl; nz /= nl;
    for (const side of [1, -1]) {
      const ids = p.map((q, i) => m.addVertex(q[0], q[1], q[2], nx * side, ny * side, nz * side, i === 1 || i === 2 ? 1 : 0, i >= 2 ? 1 : 0, col[0] * shade, col[1] * shade, col[2] * shade));
      if (side > 0) { m.addTriangle(ids[0], ids[1], ids[2]); m.addTriangle(ids[0], ids[2], ids[3]); } else { m.addTriangle(ids[0], ids[2], ids[1]); m.addTriangle(ids[0], ids[3], ids[2]); }
    }
  };
  for (let i = 0; i < N; i++) {
    const t0 = i / N, t1 = (i + 1) / N, s0 = section(t0), s1 = section(t1), a0 = (t0 - 0.5) * L, a1 = (t1 - 0.5) * L;
    for (let k = 0; k + 1 < s0.length; k++) quad([put(a0, ...s0[k]), put(a1, ...s1[k]), put(a1, ...s1[k + 1]), put(a0, ...s0[k + 1])], k % 2 ? 0.92 : 1);
  }
  // (Its thwarts, across it between its gunwales, and its gunwales' rails, darker.)
  const dark: Colour = [col[0] * 0.6, col[1] * 0.6, col[2] * 0.6];
  for (const t of [0.32, 0.55, 0.78]) { const [, sheer] = section(t)[0], [px, py, pz] = put((t - 0.5) * L, 0, sheer - 0.14); boxInto(m, [px, py, pz], [B * Math.pow(Math.sin(Math.PI * t), 0.55) - 0.04, 0.025, 0.11], yaw, dark); }
}

/**
 * What is about the boathouse: a boat drawn up on the ice before its front, frozen in; another laid up upturned
 * on two trestles beside it; and its slipway, two timbers down from its front onto the ice.
 */
function boatsBy(b: VillageHouse, level: number, ground: (x: number, z: number) => number, wood: MeshBuilder): void {
  const f = b.turn ?? Math.PI, fx = Math.cos(f), fz = Math.sin(f), out = Math.atan2(fx, fz), along = Math.atan2(fz, -fx);
  const timber: Colour = [0.42, 0.3, 0.2], hull: Colour = [0.66, 0.74, 0.7], hull2: Colour = [0.78, 0.34, 0.22];
  // (The slipway: from its front's middle out four metres, falling from its floor to the ice.)
  for (const side of [-0.55, 0.55]) {
    const [x0, z0] = turnedPoint(b, side, -0.2), [x1, z1] = turnedPoint(b, side, -4.2), y0 = b.y - 0.06, y1 = Math.max(level, ground(x1, z1)) + 0.04;
    boxInto(wood, [(x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2], [0.09, 0.07, 2.02], out, timber, Math.atan2(y1 - y0, 4));
  }
  // (The boat out on the ice, its bow to the doors, a little off the slipway's line.)
  const [bx, bz] = turnedPoint(b, -0.6, -4.6);
  boatInto(wood, bx, Math.max(level, ground(bx, bz)) - 0.05, bz, out + 0.18, false, hull);
  // (Laid up beside it, keel up on two trestles, its length out toward the ice.)
  const [ux, uz] = turnedPoint(b, b.w / 2 + 1.6, 1.2), uy = ground(ux, uz);
  for (const a of [-1.2, 1.2]) {
    const tx = ux + Math.sin(out) * a, tz = uz + Math.cos(out) * a;
    for (const leg of [-0.32, 0.32]) boxInto(wood, [tx + Math.sin(along) * leg, uy + 0.36, tz + Math.cos(along) * leg], [0.05, 0.4, 0.05], out, timber);
    boxInto(wood, [tx, uy + 0.76, tz], [0.06, 0.05, 0.42], along, timber);
  }
  boatInto(wood, ux, uy + 0.8, uz, out, true, hull2);
}

/** The lanterns' glass, glowing warm: faint by day, bright at dusk (`villageDusk`). */
function lampGlass(at: [number, number, number][]): Group {
  const g = new Group();
  if (!at.length) return g;
  const m = new MeshBasicNodeMaterial();
  m.colorNode = vec3(1.0, 0.7, 0.36).mul(float(0.55).add((villageDusk as N).mul(1.4)));
  const box = new InstancedMesh(new PlaneGeometry(0.22, 0.3), m, at.length * 2), M = new Matrix4(), q = new Quaternion();
  at.forEach(([x, y, z], i) => { for (const k of [0, 1]) box.setMatrixAt(i * 2 + k, M.compose(new Vector3(x, y, z), q.setFromAxisAngle(UP, (k * Math.PI) / 2), new Vector3(1, 1, 1))); });
  (m as N).side = 2;
  g.add(box);
  return g;
}

/** How the smoke rises: puffs to a column, how long each takes to rise, how high, how big it grows, which way it drifts. */
const SMOKE = { puffs: 5, rise: 7, high: 7, size: [0.5, 2.4], drift: [1.6, -0.8] };
/** The smoke's puffs, soft grey-white, each its own faded, over the spots it rises from. */
function smokeOf(spots: { x: number; y: number; z: number; w: number }[], into: Group) {
  const c = document.createElement('canvas');
  c.width = c.height = 64;
  const x = c.getContext('2d')!, gr = x.createRadialGradient(32, 32, 2, 32, 32, 31);
  gr.addColorStop(0, 'rgba(255,255,255,1)'); gr.addColorStop(0.5, 'rgba(255,255,255,0.45)'); gr.addColorStop(1, 'rgba(255,255,255,0)');
  x.fillStyle = gr; x.fillRect(0, 0, 64, 64);
  const tex = new CanvasTexture(c);
  tex.colorSpace = SRGBColorSpace;
  const n = spots.length * SMOKE.puffs, fade = new InstancedBufferAttribute(new Float32Array(n), 1);
  fade.setUsage(DynamicDrawUsage);
  const g = new PlaneGeometry(1, 1);
  g.setAttribute('aFade', fade);
  const m = new MeshBasicNodeMaterial({ transparent: true, depthWrite: false });
  m.colorNode = vec3(0.86, 0.86, 0.88);
  m.opacityNode = (texture(tex, uv()) as N).a.mul(attribute('aFade', 'float') as N);
  const mesh = new InstancedMesh(g, m, n);
  mesh.frustumCulled = false;
  mesh.instanceMatrix.setUsage(DynamicDrawUsage);
  into.add(mesh);
  void Color;
  return { spots, mesh, fade, tex };
}

/** A box laid into `m`: its middle, half its breadth (across), height and length (along `yaw`), tipped `pitch` up along its length. */
function boxInto(m: MeshBuilder, c: [number, number, number], h: [number, number, number], yaw: number, col: Colour, pitch = 0): void {
  const cy = Math.cos(yaw), sy = Math.sin(yaw), cp = Math.cos(pitch), sp = Math.sin(pitch);
  const turn = (x: number, y: number, z: number): [number, number, number] => { const yy = y * cp + z * sp, zz = -y * sp + z * cp; return [x * cy + zz * sy, yy, -x * sy + zz * cy]; };
  const [a, b, d] = h;
  const faces: [[number, number, number], [number, number, number][]][] = [
    [[1, 0, 0], [[a, -b, -d], [a, b, -d], [a, b, d], [a, -b, d]]],
    [[-1, 0, 0], [[-a, -b, d], [-a, b, d], [-a, b, -d], [-a, -b, -d]]],
    [[0, 1, 0], [[-a, b, -d], [-a, b, d], [a, b, d], [a, b, -d]]],
    [[0, -1, 0], [[-a, -b, d], [-a, -b, -d], [a, -b, -d], [a, -b, d]]],
    [[0, 0, 1], [[a, -b, d], [a, b, d], [-a, b, d], [-a, -b, d]]],
    [[0, 0, -1], [[-a, -b, -d], [-a, b, -d], [a, b, -d], [a, -b, -d]]],
  ];
  for (const [n, q] of faces) {
    const nn = turn(...n), la = Math.hypot(q[3][0] - q[0][0], q[3][1] - q[0][1], q[3][2] - q[0][2]), lb = Math.hypot(q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2]);
    const ids = q.map((p, i) => { const w = turn(...p); return m.addVertex(c[0] + w[0], c[1] + w[1], c[2] + w[2], nn[0], nn[1], nn[2], (i >= 2 ? la : 0) / 1.5, (i === 1 || i === 2 ? lb : 0) / 1.5, col[0], col[1], col[2]); });
    m.addTriangle(ids[0], ids[1], ids[2]); m.addTriangle(ids[0], ids[2], ids[3]);
  }
}

/** A rectangle in a building's own measures: across its front (`u`) and back from its front (`v`). */
type Rect = { u0: number; u1: number; v0: number; v1: number };
/**
 * A house walked into, as its plan and its builder lay it: its ground storey's rooms; its front door's gap; the doorway through the wall
 * between its hall and its room; what is in the way (its stair, its tables and benches and its stove, as `buildBuilding` lays them); its
 * floor's and its ceiling's heights; its lamps; and where things stand in it, in the land's frame (`VillageLook.insides`).
 */
type Walked = {
  b: VillageHouse; rooms: Rect[]; door: [number, number]; part: { u: number; c: number; w: number } | null; blocks: Rect[]; floor: number; top: number; lamps: [number, number, number][];
  spots: { keeper: { x: number; z: number; face: number }; counter: { x: number; z: number; yaw: number; length: number }; served: { x: number; z: number }; seats: { x: number; z: number; face: number }[]; back: { x: number; z: number; yaw: number }[] };
};
function walkedHouse(b: VillageHouse, plan: NonNullable<Building['plan']>): Walked {
  const st = timberStair(b), W = b.w, G = TIMBER.ground, rooms = plan.rooms.filter((r) => (r.storey ?? 0) === 0), d0 = plan.doors.find((d) => (d.storey ?? 0) === 0) ?? null;
  const room = rooms.find((r) => r.kind === 'front') ?? rooms[0], away = -st.side, near = st.side < 0 ? room.u0 : room.u1, far = st.side < 0 ? room.u1 : room.u0;
  const span = (a: number, c: number, v0: number, v1: number): Rect => ({ u0: Math.min(a, c), u1: Math.max(a, c), v0, v1 });
  const first = b.role === 'inn' || b.role === 'lodge', tables = first && room.v1 - room.v0 > 4.6 ? [room.v0 + 0.45, room.v1 - 2.1] : [room.v0 + 0.45], mid = (room.v0 + room.v1) / 2;
  const blocks: Rect[] = [{ u0: st.u0, u1: st.u1, v0: st.v0, v1: st.v1 }, ...tables.map((t) => span(far, far - away * 1.72, t - 0.05, t + 1.55)), span(near, near + away * 0.75, mid + 0.24, mid + 1.16)];
  const floor = b.y + timberFloor(b, 0), top = b.y + timberFloor(b, 1) - 0.12, door = -W / 2 + W * (b.door ?? 0.24);
  const at = (u: number, v: number): Pt => turnedPoint(b, u, v), f = b.turn ?? Math.PI, fx = Math.cos(f), fz = Math.sin(f);
  // (Facings in the land: back into the house, and across it the way `u` grows.)
  const backFace = Math.atan2(-fx, -fz), uFace = Math.atan2(fz, -fx);
  // The counter along the back of the room, from beside the stove to short of the back table; its keeper behind it, against the wall.
  const c0 = near + away * 1.0, c1 = far - away * (first ? 1.95 : 0.6), cv = room.v1 - 1.25, [cx, cz] = at((c0 + c1) / 2, cv), [kx, kz] = at((c0 + c1) / 2, room.v1 - 0.6);
  const [sx, sz] = at((c0 + c1) / 2, cv - 1.25), seats: { x: number; z: number; face: number }[] = [];
  for (const t of tables) for (const du of [0.23, 1.51]) { const [x, z] = at(far - away * du, t + 0.75); seats.push({ x, z, face: du < 1 ? Math.atan2(-away * fz, away * fx) : Math.atan2(away * fz, -away * fx) }); }
  const back = [0.25, 0.75].map((k) => { const [x, z] = at(c0 + (c1 - c0) * k, room.v1 - 0.22); return { x, z, yaw: backFace }; });
  const [lx, lz] = at((room.u0 + room.u1) / 2, mid), [hx, hz] = at((rooms.find((r) => r.kind === 'hall') ?? room).u0 / 2 + (rooms.find((r) => r.kind === 'hall') ?? room).u1 / 2, mid);
  return {
    b, rooms: rooms.map((r) => ({ u0: r.u0, u1: r.u1, v0: r.v0, v1: r.v1 })), door: [door - 0.45, door + 0.45], part: d0 ? { u: d0.at, c: d0.c, w: d0.w } : null, blocks, floor, top,
    lamps: [[lx, top - 0.5, lz], [hx, top - 0.5, hz]],
    spots: { keeper: { x: kx, z: kz, face: Math.atan2(fx, fz) }, counter: { x: cx, z: cz, yaw: uFace, length: Math.abs(c1 - c0) }, served: { x: sx, z: sz }, seats, back },
  };
}
/** Whether one walking `r` across may stand at (`u`, `v`) in or about a house walked into: in a room, or in its door or its doorway; not in what stands in the way. */
function walkedFree(e: Walked, u: number, v: number, r: number): boolean {
  const G = TIMBER.ground, P = TIMBER.partition;
  const inRoom = e.rooms.some((q) => u > q.u0 + r && u < q.u1 - r && v > q.v0 + r && v < q.v1 - r);
  const inDoor = u > e.door[0] + r * 0.4 && u < e.door[1] - r * 0.4 && v < G + r + 0.15;
  const inPart = !!e.part && Math.abs(u - e.part.u) < P / 2 + r + 0.08 && Math.abs(v - e.part.c) < e.part.w / 2 - r * 0.3;
  return (inRoom || inDoor || inPart) && !e.blocks.some((q) => u > q.u0 - r && u < q.u1 + r && v > q.v0 - r && v < q.v1 + r);
}
