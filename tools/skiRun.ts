/**
 * Finds the ski runs in a world (`src/core/skiRun.ts`) and writes the slices of those asked for, the snow on the world's land about
 * each, for the game to ski: `slopes/<world>.json` for the first run kept, `slopes/<world>-<n>.json` for the `n`th (as `w2-3.json`,
 * the third). (As klaine/dungeons `tools/skiRun.ts`, which writes the first, or `PICK`, to its `public/slopes/<world>.json`; here a
 * search, some minutes long, lists every run kept, so that runs can be chosen from it, and writes as many of them as are asked for.)
 *
 * Says of each run kept where it starts and ends, how far it falls, how steep it is, how much of it keeps to a crest, the nearest of
 * the world's great peaks and its nearest village or town (to name it by); and of each written, how long its slice took and how large
 * the file is. With `--picture`, also draws the search over the whole world as shaded relief: the first ten runs kept in colours of
 * their own (red, orange, yellow, green, cyan, blue, purple, white, black, pink), the rest in brown, the places' and towns'
 * keep-away rings in magenta, the great peaks as black squares; and, for each run written, the country about it, that run in red.
 *
 * With `--map`, writes the map of the runs it names (`slopes/<world>-map.json`, `src/core/runMap.ts`): what the world's ink map needs
 * of the stretch of the world about them, on a lattice of `--cell` metres (sixteen), and each run's line and what it is like, from its
 * slice (made for it, and written only if it is named on its own too).
 *
 * A run named in `RAISED` is carried further up its mountain than the search began it, to the point given there; one named in `LAID`
 * has its line laid, or the rest of it, through points given there, to where another run ends. Each is listed, written and mapped so.
 *
 * A world named in `WORLDS` is made as it says there (a seed's world at another size, its range growing inland), and one named in
 * `PISTES` is not searched at all: its runs are pistes planned from tops given there down to a hub (`tools/piste.ts`).
 *
 *   npx tsx tools/skiRun.ts [world seed, w2] [which runs kept to write: 1 3 ...] [--picture <folder>] [--map 1,3,8,10] [--cell 16]
 *
 * (With no runs named it only lists them, and writes nothing.)
 */
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { deflateSync } from 'node:zlib';
import { COVER, world, type WorldSize } from '../src/core/world';
import { findSkiRun, RUN, skiableLand, sliceOfRun, smoothed, squash, type SkiRun } from '../src/core/skiRun';
import { gridAt, type Grid, readSlice, writeSlice, type SkiSlice } from '../src/core/skiSlice';
import { landOfWorld } from '../src/core/worldLand';
import { HeightField, leastPath, smoothLine } from '../src/core/terrain';
import { GRADES, type GradeName, planPiste } from './piste';
import { type MapRun, writeRunMap } from '../src/core/runMap';
import { offTarn, VILLAGES, type Lakeside } from '../game/slopeVillage';
import type { River, WorldWay } from '../src/core/world';

// (Each `--option` takes the word after it.)
const args = process.argv.slice(2), option = (name: string) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : undefined; };
const folder = option('--picture'), mapOf = option('--map')?.split(',').map(Number).filter((n) => n > 0), cell = Number(option('--cell')) || 16;
const plain = args.filter((a, i) => !a.startsWith('--') && !args[i - 1]?.startsWith('--'));
const seed = plain.find((a) => !/^\d+$/.test(a)) ?? 'w2', picks = plain.filter((a) => /^\d+$/.test(a)).map(Number);

/**
 * Worlds that are not a seed's own six kilometres by ten: by the name each is asked for and its slices are written under, the seed
 * and the size it is made at. `g2` is `w2`'s country four kilometres deeper, its range growing to twice the size at its inland edge
 * (`WorldPlan.grow`): asked, "if we made the mountains gradually grow taller and larger the more north we go?", for longer runs than
 * the world as it was has room or height for.
 */
const WORLDS: Record<string, { seed: string; size: WorldSize }> = { g2: { seed: 'w2', size: { x: 6000, z: 14000, grow: 2 } } };
/**
 * Worlds whose runs are planned, not searched for (`tools/piste.ts`): each run by its number, the top it sets off from, its grade,
 * and the foot it comes down to, at the hub's village. (Asked: "lets reimplement then afterwards our game with a hub village town
 * into the new grown world with larger pistes".) `g2`'s hub is Threewaters (`VILLAGES` in `game/slopeVillage.ts`), in the hollow
 * where three valleys of its range meet: its level floor is the village's street, and the pistes end at either end of it, those
 * down the valley from the north at its north end and those off the ridge to the south-east at its south end.
 */
const HUB = { north: [-1218, -3518] as [number, number], south: [-1300, -3322] as [number, number] };
const PISTES: Record<string, Record<number, { top: [number, number]; grade: GradeName; foot: [number, number] }>> = {
  g2: {
    1: { top: [-2472, -6696], grade: 'red', foot: HUB.north },
    2: { top: [1760, -2880], grade: 'blue', foot: HUB.north },
    3: { top: [-1336, -6304], grade: 'red', foot: HUB.north },
    4: { top: [1096, -2656], grade: 'red', foot: HUB.south },
    5: { top: [-680, -2176], grade: 'red', foot: HUB.south },
    6: { top: [-680, -2176], grade: 'black', foot: HUB.south },
  },
};
const made = WORLDS[seed], planned = PISTES[seed];
let t = performance.now();
const w = made ? world(made.seed, made.size) : world(seed);
console.log(`${seed} (${w.name}): world made in ${((performance.now() - t) / 1000).toFixed(1)} s`);
console.log(`  great peaks: ${w.peaks.map((q, k) => `${w.peakNames[k]} (${q.y.toFixed(0)} m)`).join(', ')}`);
t = performance.now();
// (A world of planned pistes is not searched: the search takes ten minutes over one so large, and none of what it kept would be used.)
const found: { kept: SkiRun[]; tried: number } = planned ? { kept: [], tried: 0 } : findSkiRun(w);
if (!planned) console.log(`  ${found.tried} starts tried, ${found.kept.length} runs kept, in ${((performance.now() - t) / 1000).toFixed(1)} s`);

/**
 * Runs carried further up than the search began them: by the world and their place among the runs kept, the point each is to start
 * from. (Asked: "Can we make the Lake wall run longer by making it start more from uphill as marked", on the map, at the knoll at the
 * head of the spur it comes down, some six hundred metres up the spur from where it began. The search lets a line go on only where
 * the land ahead falls by `RUN.gentle` at least, and the spur lies all but level for a hundred metres above where Lake Wall began, so
 * no line let go from higher up it came through.)
 */
const RAISED: Record<string, Record<number, [number, number]>> = { w2: { 14: [1664, -2244] } };

/** The world's land as the search reads it: brought lower above `RUN.squash.above`, smoothed, and where a path can be skied. */
let searched: { h: (x: number, z: number) => number; band: Uint8Array; cellOf: (x: number, z: number) => number; soft: HeightField } | null = null;
const searchLand = () => {
  if (searched) return searched;
  const f = new HeightField(w.field.x0, w.field.z0, w.field.cell, w.field.nx, w.field.nz);
  f.data.set(w.field.data.map(squash));
  const soft = smoothed(f, 1), { band } = skiableLand(w, f);
  const cellOf = (x: number, z: number) => {
    const i = Math.round((x - f.x0) / f.cell), j = Math.round((z - f.z0) / f.cell);
    return i < 0 || j < 0 || i >= f.nx || j >= f.nz ? -1 : j * f.nx + i;
  };
  return (searched = { h: (x, z) => soft.smoothAt(x, z), band, cellOf, soft });
};
const deg = (r: number) => (r * 180) / Math.PI;

/**
 * A run carried up to a point above its top: walked up from its top a step at a time, setting off the way the run comes down to it
 * turned about (so that it goes on into the run with no bend), turning toward the point no more sharply than a curve of `RUN.bend`
 * allows, over land where a path can be skied, never steeper than can be skied and never falling (as it is skied down, climbing no
 * more than half a metre in eight). Then measured again as the search measures a run.
 */
function raise(run: SkiRun, [tx, tz]: [number, number]): SkiRun {
  const { h, band, cellOf } = searchLand(), turnMost = RUN.step / RUN.bend, seg = RUN.ahead / 5, steep = Math.tan((RUN.steep * Math.PI) / 180);
  let [x, z] = run.points[0], a = Math.atan2(run.points[0][1] - run.points[1][1], run.points[0][0] - run.points[1][0]);
  const up: [number, number][] = [];
  while (Math.hypot(tx - x, tz - z) >= RUN.step) {
    if (up.length * RUN.step > RUN.longest) throw new Error(`run carried up to ${tx},${tz}: lost on the way`);
    // (Each way it could turn to, looking as far ahead as the search does, or only to the point, where it is nearer.)
    const toward = Math.atan2(tz - z, tx - x), look = Math.max(1, Math.min(5, Math.floor(Math.hypot(tx - x, tz - z) / seg)));
    let best = Infinity, to = a;
    for (let turn = -turnMost; turn <= turnMost + 1e-9; turn += turnMost / 3) {
      const b = a + turn, dx = Math.cos(b), dz = Math.sin(b);
      let prev = h(x, z), ok = true;
      for (let k = 1; k <= look && ok; k++) {
        const px = x + dx * seg * k, pz = z + dz * seg * k, c = cellOf(px, pz), y = h(px, pz);
        ok = c >= 0 && !!band[c] && y - prev <= steep * seg && y >= prev - 0.5;
        prev = y;
      }
      const off = Math.abs(Math.atan2(Math.sin(toward - b), Math.cos(toward - b)));
      if (ok && off < best) { best = off; to = b; }
    }
    if (best === Infinity) throw new Error(`run carried up to ${tx},${tz}: no way up from ${x.toFixed(0)},${z.toFixed(0)}`);
    a = to;
    x += Math.cos(a) * RUN.step; z += Math.sin(a) * RUN.step;
    up.push([x, z]);
  }
  return measured([...up.reverse(), ...run.points]);
}

/** A line measured as the search measures a run: how far and how steeply it falls, how much of it keeps to a crest. */
function measured(points: [number, number][]): SkiRun {
  const { h } = searchLand(), hs = points.map(([px, pz]) => h(px, pz));
  const length = (points.length - 1) * RUN.step, drop = hs[0] - hs[hs.length - 1];
  // (As the search measures a run: how much of it keeps to a crest, its steepest over the look ahead, its steepness on the whole.)
  const crestAt = (px: number, pz: number, b: number) => {
    const dx = Math.cos(b), dz = Math.sin(b), c = RUN.crest;
    return h(px, pz) - (h(px - dz * c, pz + dx * c) + h(px + dz * c, pz - dx * c)) / 2;
  };
  let crest = 0, steepest = 0;
  for (let k = 1; k < points.length; k++) { const [px, pz] = points[k], [qx, qz] = points[k - 1]; if (crestAt(px, pz, Math.atan2(pz - qz, px - qx)) > 5) crest += RUN.step; }
  const per = Math.round(RUN.ahead / RUN.step);
  for (let k = per; k < points.length; k += per) steepest = Math.max(steepest, deg(Math.atan((hs[k - per] - hs[k]) / RUN.ahead)));
  return { step: RUN.step, points, heights: hs, drop, length, score: drop + 2 * hs[0] + 0.25 * length + 0.6 * crest, steepest, mean: deg(Math.atan(drop / length)), crest };
}

/**
 * Runs laid by hand, wholly or from some way down: by the world and their place among the runs kept, the run whose line each keeps
 * the first metres of (`after`: itself, to lay only the rest of it anew; another, to set off from that one's top), the points its
 * line goes through, in turn, from there, and the run at whose foot it ends. (Asked: "route 3 and 6 to end in same location in
 * Ashbridge? route 8 to bend around and also end there in Ashbridge? Route 8 would start from route 3 start, but diverge": the game's
 * third, sixth and eighth runs, Ashbridge, Lake Wall and Arford, the eighth, fourteenth and twenty-fifth kept. Ashbridge comes down
 * to the head of the lake under the range; Lake Wall had come down to its far shore, 150 metres off across the water, and so is
 * kept to where it was about to drop to it, then laid across the slope above the lake to Ashbridge's foot. The twenty-fifth, which
 * had gone down to the shore above Arford, sets off down Ashbridge's first hundred metres, leaves it to the south, round the spur
 * the old one came down, and comes back east under Ashbridge to the same foot: turned east above the head of the gully, where it had
 * been laid through it first, and the demo run stood still on its level floor. Then, asked: "could we add an alternative path also
 * on the right side forking from run 6 (sharing same start)", along a line drawn on the map, "37 degrees for momentarily is fine",
 * "you can add bends if it helps": the fortieth, none the search kept (it keeps thirty-two), sets off down Lake Wall's first two
 * hundred metres, leaves it to the east, down the far side of its spur and round under it to the west, to the same foot. `steep`,
 * how steep a line laid may be at most, degrees, where it is more than the search's `RUN.steep`; and then over land the search would
 * not ski, though only where it must.)
 *
 * And a run may end at a point of its own (`to.at`) rather than at another's foot. (Asked: "think of how actual real ski slopes look,
 * they are not often just straight lines down the fall line", and of a line planned from the summit to low ground at a red's grade,
 * "Lay the summit red": the forty-first, Warden's Fall. The search lets a line go down the steepest skiable way and stops it where the
 * ground levels, so Warden's Spur, the second kept, turns west off the spur's back six hundred metres down and ends on a shelf at
 * 330 m; planned from the summit to the valley, the way down goes on south along the spur's back and down its end to the floor of
 * the glen east of it, above a small lake, two kilometres in all. It sets off down Warden's Spur to where that turns away, and is
 * laid through points of the planned way from there, to where the glen's floor levels out. `rise`, how much a line laid may rise, as a
 * slope: the spur's back is a shelf for three hundred metres there, falling five degrees on the whole over bumps of a few centimetres,
 * and a line that may never rise at all found no way along it.)
 */
const LAID: Record<string, Record<number, { after: { run: number; metres: number }; through: [number, number][]; to: { run: number } | { at: [number, number] }; steep?: number; rise?: number }>> = {
  w2: {
    14: { after: { run: 14, metres: 1360 }, through: [], to: { run: 8 } },
    25: { after: { run: 8, metres: 100 }, through: [[272, -1143]], to: { run: 8 } },
    40: { after: { run: 14, metres: 200 }, through: [[1454, -2014], [1320, -1771], [1340, -1600]], to: { run: 8 }, steep: 40 },
    41: { after: { run: 2, metres: 540 }, through: [[2775, -2547], [2812, -2354], [2793, -2165], [2719, -2013], [2768, -1858], [2824, -1691]], to: { at: [2794, -1495] }, rise: 0.02 },
  },
};

/**
 * A line laid from `from`, setting off `heading`, through each of `stops` in turn. First the way of least effort over the search's
 * land (`leastPath`, on the world's lattice): only where a path can be skied (or, `steep` given, dearer where it cannot), never
 * climbing (or by `rise` at most), never steeper than can be skied (or `steep`), and dear where it is flatter than glides well, steeper than the search aims
 * for, or tilted across more than a path may be. Then followed a step at a time, turning toward a point some way along it no more
 * sharply than the tightest curve, as the search's own lines turn, each step the way nearest that which does not climb. (The way
 * alone went in steps of the lattice, eight metres, and turned in eighths of a circle; and followed so, cut over the bumps between
 * its turns, climbing three metres at a time.)
 */
function lay(from: [number, number], heading: number, stops: [number, number][], steep = RUN.steep, rise = 0): [number, number][] {
  const { h, band } = searchLand(), f = w.field, rad = (d: number) => (d * Math.PI) / 180;
  const cost = (a: number, b: number) => {
    const wild = !band[b];
    if (wild && steep <= RUN.steep) return Infinity;
    const ax = f.x0 + (a % f.nx) * f.cell, az = f.z0 + Math.floor(a / f.nx) * f.cell, bx = f.x0 + (b % f.nx) * f.cell, bz = f.z0 + Math.floor(b / f.nx) * f.cell;
    const len = Math.hypot(bx - ax, bz - az), s = (h(ax, az) - h(bx, bz)) / len;
    if (s < -rise || s > Math.tan(rad(steep))) return Infinity;
    const ux = (bx - ax) / len, uz = (bz - az) / len, gx = (h(bx + 4, bz) - h(bx - 4, bz)) / 8, gz = (h(bx, bz + 4) - h(bx, bz - 4)) / 8;
    const across = Math.abs(-uz * gx + ux * gz);
    return (wild ? 3 : 1) * len * (1 + 6 * Math.max(0, Math.tan(rad(RUN.gentle + 3)) - s) + 2 * Math.max(0, s - Math.tan(rad(RUN.aim))) + 4 * Math.max(0, across - Math.tan(rad(RUN.across))));
  };
  const guide: [number, number][] = [from];
  for (const stop of stops) {
    const leg = leastPath(f.x0, f.z0, f.cell, f.nx, f.nz, guide[guide.length - 1], stop, cost);
    if (!leg) throw new Error(`run laid through ${stops.join(' ')}: no way down to ${stop}`);
    guide.push(...leg.slice(1), stop);
  }
  return follow(guide, heading, `run laid through ${stops.join(' ')}`);
}

/**
 * A way followed a step at a time, as a line of the search's goes: setting off the way given, turning toward a point some way along
 * the way no more sharply than the tightest curve, each step the way nearest that which does not climb.
 */
function follow(guide: [number, number][], heading: number, what: string, longest = RUN.longest, past = false): [number, number][] {
  const { h } = searchLand(), from = guide[0];
  const cum = [0];
  for (let i = 1; i < guide.length; i++) cum.push(cum[i - 1] + Math.hypot(guide[i][0] - guide[i - 1][0], guide[i][1] - guide[i - 1][1]));
  const along = (d: number): [number, number] => {
    let i = 1;
    while (i < guide.length - 1 && cum[i] < d) i++;
    const t = Math.min(1, Math.max(0, (d - cum[i - 1]) / (cum[i] - cum[i - 1] || 1)));
    return [guide[i - 1][0] + (guide[i][0] - guide[i - 1][0]) * t, guide[i - 1][1] + (guide[i][1] - guide[i - 1][1]) * t];
  };
  const end = guide[guide.length - 1], turnMost = RUN.step / RUN.bend;
  let [x, z] = from, a = heading, d = 0;
  const out: [number, number][] = [[x, z]];
  while (Math.hypot(end[0] - x, end[1] - z) > RUN.step) {
    if (out.length * RUN.step > longest) throw new Error(`${what}: lost on the way`);
    // (Where along the way it is: the nearest of it a little ahead of where it was; and toward the way some thirty metres on.)
    let near = Infinity;
    for (let k = d; k < Math.min(cum[cum.length - 1], d + 40); k += 2) { const [qx, qz] = along(k), e = Math.hypot(qx - x, qz - z); if (e < near) { near = e; d = k; } }
    // (`past`: done where it has come as far along as the way goes, though some metres to the side of its end: a planned piste's way
    // ends on another piste, across a hillside, where it would not climb the last metres to the very point and went round it for ever.)
    if (past && d >= cum[cum.length - 1] - RUN.step) break;
    const [tx, tz] = along(d + 28), want = Math.atan2(tz - z, tx - x), turn = Math.max(-turnMost, Math.min(turnMost, Math.atan2(Math.sin(want - a), Math.cos(want - a))));
    const here = h(x, z);
    let pick = a, climbs = Infinity, miss = Infinity;
    for (let t = -turnMost; t <= turnMost + 1e-9; t += turnMost / 4) {
      const b = a + t, up = Math.max(0, h(x + Math.cos(b) * RUN.step, z + Math.sin(b) * RUN.step) - here - 0.05), off = Math.abs(t - turn);
      if (up < climbs - 1e-9 || (Math.abs(up - climbs) <= 1e-9 && off < miss)) { climbs = up; miss = off; pick = b; }
    }
    a = pick;
    x += Math.cos(a) * RUN.step; z += Math.sin(a) * RUN.step;
    out.push([x, z]);
  }
  return out;
}

/**
 * A piste planned from a top down to its foot at the world's hub at its grade (`planPiste`), its way smoothed (it goes from point to point of
 * the lattice, up to three off) and then followed as a laid run's is. Longer than the search lets a line go, and meant to be.
 */
function pisteTo(n: number, o: { top: [number, number]; grade: GradeName; foot: [number, number] }, earlier: { run: SkiRun; foot: [number, number] }[] = []): { run: SkiRun; onto?: { run: SkiRun; at: number } } {
  const { soft } = searchLand(), wet = (k: number) => w.cover[k] === COVER.sea || w.cover[k] === COVER.lake || w.cover[k] === COVER.marsh;
  // (The pistes laid before it: come onto, those to its own foot; the others kept clear of, `KEEP` in `piste.ts`.)
  const laid = earlier.map(({ run, foot }) => ({ points: run.points, heights: run.heights, step: run.step, join: foot[0] === o.foot[0] && foot[1] === o.foot[1] }));
  const plan = planPiste({ x0: soft.x0, z0: soft.z0, cell: soft.cell, nx: soft.nx, nz: soft.nz, h: soft.data, wet }, o.top, o.foot, GRADES[o.grade], 6, laid);
  if (!plan) throw new Error(`piste ${n}: no way down from ${o.top} to its foot at ${o.foot} as a ${o.grade}`);
  const way = smoothLine(plan.way, 3), ahead = way[Math.min(way.length - 1, 4)], onto = plan.onto && { run: earlier[plan.onto.who].run, at: plan.onto.at };
  const run = measured(follow(way, Math.atan2(ahead[1] - way[0][1], ahead[0] - way[0][0]), `piste ${n}`, 4 * RUN.longest, !!onto && onto.run.points.length - 1 - onto.at >= 3));
  console.log(`  piste ${n}, ${o.grade}: planned ${Math.round(plan.length)} m${onto ? ` to where it comes onto another, ${(onto.run.points.length - 1 - onto.at) * RUN.step} m above the foot` : ''}, costing ${plan.cost.toFixed(2)} a metre${plan.cost > 1.35 ? ' (it does not hold its grade)' : ''}`);
  return { run, onto };
}

/**
 * Where a planned piste comes onto one planned before it and stays on it to the foot: by the piste, the one it joins, how far down
 * itself it does (a count of its points) and how far down the other. From there on it is the other's line, point for point, so that
 * the two are one piste below where they meet: one line, graded and benched once (`graded`, `terrace`), not two a metre or two apart
 * with a seam between their benches.
 */
const joins = new Map<SkiRun, { onto: SkiRun; from: number; at: number }>();
/**
 * A piste whose way ends on another's line, laid on down it: brought round onto the other's line over `ROUND` metres, from the way it
 * was going to the way the other goes, and the other's points from there. (Laid by following the other's line from where its own way
 * ended, as its own way is followed, it had turned no sharper than a run may bend and no way that climbed, and gone wide across the
 * other piste and down beside it for two hundred metres.)
 */
const ROUND = 100;
function joinedOnto(run: SkiRun, onto: { run: SkiRun; at: number }): SkiRun {
  const P = run.points, n = P.length, E = onto.run.points, step = RUN.step, last = P[n - 1];
  // (The other's point nearest where its own way ended; and none of the other's left to come round onto, its line ends where it is.)
  let at = onto.at, near = Infinity;
  E.forEach(([x, z], j) => { const d = Math.hypot(x - last[0], z - last[1]); if (d < near) { near = d; at = j; } });
  const over = Math.min(Math.round(ROUND / step), E.length - 1 - at);
  if (over < 3) return run;
  const back = P[Math.max(0, n - 4)], l = Math.hypot(last[0] - back[0], last[1] - back[1]) || 1, dx = (last[0] - back[0]) / l, dz = (last[1] - back[1]) / l;
  const ease = (u: number) => u * u * (3 - 2 * u);
  // Straight on as it was going, and the other's line, each a step at a time; from the one to the other.
  const curve: [number, number][] = [last];
  for (let j = 1; j <= over; j++) { const t = ease(j / over), sx = last[0] + dx * step * j, sz = last[1] + dz * step * j, [ox, oz] = E[at + j]; curve.push([sx + (ox - sx) * t, sz + (oz - sz) * t]); }
  // (And its points set a step apart along that, as a run's are; the last of them left out where the other's next is nearer than half a step.)
  const round: [number, number][] = [];
  let want = step, gone = 0;
  for (let k = 1; k < curve.length; k++) {
    const [ax, az] = curve[k - 1], [bx, bz] = curve[k], d = Math.hypot(bx - ax, bz - az);
    while (gone + d >= want) { const t = (want - gone) / (d || 1); round.push([ax + (bx - ax) * t, az + (bz - az) * t]); want += step; }
    gone += d;
  }
  const end = E[at + over], tail = round[round.length - 1];
  if (tail && Math.hypot(tail[0] - end[0], tail[1] - end[1]) < step / 2) round.pop();
  const joined = measured([...P, ...round, ...E.slice(at + over)]);
  joins.set(joined, { onto: onto.run, from: n + round.length, at: at + over });
  return joined;
}
const plannedRuns = (): (SkiRun | undefined)[] => {
  const out: (SkiRun | undefined)[] = [];
  for (let n = 1; n <= Math.max(...Object.keys(planned!).map(Number)); n++) {
    const before = out.flatMap((r, k) => (r ? [{ run: r, foot: planned![k + 1].foot }] : []));
    const o = planned![n], made = o && pisteTo(n, o, before), run = made && (made.onto ? joinedOnto(made.run, made.onto) : made.run), j = run && joins.get(run);
    if (j) console.log(`    piste ${n} joins piste ${out.indexOf(j.onto) + 1} ${j.from * RUN.step} m down, ${(run!.points.length - 1 - j.from) * RUN.step} m above their foot`);
    out.push(run);
  }
  return out;
};

/** The runs kept, those named in `RAISED` carried up, and then those in `LAID` laid (from the runs as carried up); or the world's planned pistes. */
const raised = planned ? plannedRuns() : found.kept.map((r, i) => {
  const top = RAISED[seed]?.[i + 1];
  return top ? raise(r, top) : r;
});
// (Laid runs numbered past those the search keeps are runs of their own: the list goes on to them, with none between.)
const laidPast = Object.keys(LAID[seed] ?? {}).map(Number).filter((n) => n > raised.length);
const kept: (SkiRun | undefined)[] = Array.from({ length: Math.max(raised.length, ...laidPast) }, (_, i) => raised[i]).map((r, i) => {
  const o = LAID[seed]?.[i + 1];
  if (!o) return r;
  const from = raised[o.after.run - 1], to = 'at' in o.to ? null : raised[o.to.run - 1];
  if (!from || ('run' in o.to && !to)) throw new Error(`run ${i + 1} laid from or to a run not kept`);
  const first = from.points.slice(0, Math.round(o.after.metres / RUN.step) + 1), [p, q] = [first[first.length - 1], first[first.length - 2]];
  const rest = lay(p, Math.atan2(p[1] - q[1], p[0] - q[0]), [...o.through, 'at' in o.to ? o.to.at : to!.points[to!.points.length - 1]], o.steep, o.rise);
  return measured([...first, ...rest.slice(1)]);
});

/** The nearest of a list to a point, and how far, kilometres. */
const nearest = <T extends { x: number; z: number }>(list: T[], [x, z]: [number, number]) =>
  list.reduce<{ it: T | null; d: number }>((best, it) => { const d = Math.hypot(it.x - x, it.z - z); return d < best.d ? { it, d } : best; }, { it: null, d: Infinity });
const peaks = w.peaks.map((q, k) => ({ ...q, name: w.peakNames[k] ?? '' }));
kept.forEach((r, i) => {
  if (!r) return;
  const [a, b] = [r.points[0], r.points[r.points.length - 1]], peak = nearest(peaks, a), town = nearest(w.towns, b);
  const more = planned ? ` (planned, ${planned[i + 1]?.grade})` : LAID[seed]?.[i + 1] ? ` (laid by hand: \`LAID\`)` : r === found.kept[i] ? '' : ` (carried ${r.length - found.kept[i]!.length} m further up than the search began it)`;
  console.log(`  ${String(i + 1).padStart(2)}. from ${a.map((v) => v.toFixed(0))} at ${r.heights[0].toFixed(0)} m to ${b.map((v) => v.toFixed(0))} at ${r.heights[r.heights.length - 1].toFixed(0)} m: ${r.length} m long, falling ${r.drop.toFixed(0)} m, ${r.mean.toFixed(1)} degrees on the whole, ${r.steepest.toFixed(1)} at most over ${RUN.ahead} m, ${r.crest} m along a crest; ${(peak.d / 1000).toFixed(1)} km from ${peak.it?.name}, its foot ${(town.d / 1000).toFixed(1)} km from ${town.it?.name} (${town.it?.kind})${more}`);
});

/**
 * The country a planned world's slices are laid in: about the middle of all its pistes, and two kilometres past the furthest of
 * them, so that the one land that carries them all (`forksOf`) has the mountains about every one of them, not only its first.
 */
const resort = () => {
  if (!planned) return undefined;
  const all = kept.filter((r): r is SkiRun => !!r).flatMap((r) => r.points), xs = all.map((q) => q[0]), zs = all.map((q) => q[1]);
  const [x0, x1, z0, z1] = [Math.min(...xs), Math.max(...xs), Math.min(...zs), Math.max(...zs)];
  return { x: Math.round((x0 + x1) / 2), z: Math.round((z0 + z1) / 2), far: Math.ceil((Math.max(x1 - x0, z1 - z0) / 2 + 2000) / 16) * 16 };
};

/**
 * A planned piste's line graded, as a piste is: its heights down the line, read off its snow at a metre, cut and filled until it
 * falls all the way, its grade's `least` degrees at the least. (The way is planned over the land smoothed at eight metres, and the snow at a
 * metre has humps the plan never saw: a line laid over them climbed six metres in twenty in one place, and the demo run, and any
 * skier, stopped at it.) Half of what would be cut were the line only ever cut down to falling ground, taken off the humps; then
 * filled up behind what is left, from the foot, which stays where it lies. A piste that joins another has the other's heights from
 * where it joins it, and is filled up from there.
 */
const grades = new Map<SkiRun, number[]>();
function graded(run: SkiRun, natural: number[]): number[] {
  const had = grades.get(run);
  if (had) return had;
  const least = GRADES[planned![kept.indexOf(run) + 1].grade].least;
  const fall = run.step * Math.tan((least * Math.PI) / 180), join = joins.get(run), n = join ? join.from : natural.length - 1;
  const cut = natural.slice(0, n + 1);
  for (let k = 1; k <= n; k++) cut[k] = Math.min(natural[k], cut[k - 1] - fall);
  const out = natural.slice();
  // (The heights it is filled up from: the foot's own, or the piste's it joins, which it then keeps to the foot.)
  if (join) { const theirs = grades.get(join.onto)!; for (let k = n; k < out.length; k++) out[k] = theirs[join.at + k - n]; }
  for (let k = n - 1; k >= 0; k--) out[k] = Math.max((cut[k] + natural[k]) / 2, out[k + 1] + fall);
  grades.set(run, out);
  return out;
}

/** A run's slice, made as it would be alone. */
const alone = new Map<SkiRun, SkiSlice>();
const sliceAlone = (run: SkiRun): SkiSlice => {
  const had = alone.get(run);
  if (had) return had;
  // (A piste that joins another is graded from the other's heights: the other's first.)
  const join = joins.get(run);
  if (join && !grades.has(join.onto)) sliceAlone(join.onto);
  // (The world's land keeps the tiles a slice makes, and the country about the next, read from them where they reach it, came out a
  // little different from the same run's slice written by itself.)
  landOfWorld(w).tiles.clear();
  // (A planned piste is benched all the way down: it is laid across hillsides, a third of it in places, as no run of the search's is.)
  // (And named for the world as it is asked for, where that is not its seed's own: its village's file is named by it.)
  const pick = kept.indexOf(run) + 1, slice = { ...sliceOfRun(w, run, resort()), world: seed }, bench = TERRACED[seed]?.[pick] ?? (planned ? { from: 0, most: 6, half: 14, bank: 16 } : undefined);
  // (A planned world's pistes all lie in one land, and each is benched to its own graded line whatever lies beside it: where two
  // come together they are one line, `joinedOnto`.)
  const made = !bench ? slice : planned ? terrace(slice, bench, [], graded(run, slice.run.heights)) : terrace(slice, bench, forksOf(pick).map((o) => kept[o - 1]!.points));
  alone.set(run, made);
  return made;
};

/**
 * Runs terraced (asked: "Can the lakewall east new route be somehow bit more landscaped/terraced so that it is not in so sideways
 * angled orientation often"): Lake Wall East, laid by hand across the far side of its spur, along a hillside that falls away across it
 * some twenty degrees as often as not, and forty in places, where the search's own runs tilt five. By the world and the run's place
 * among those kept: from how far down it (`from`, metres: past where it parts from the run it sets off down, so that the snow the two
 * share is the same in both their slices), how much across the bench may tilt at most (`most`, degrees), how far out either side of
 * the line the bench reaches at least (`half`, metres), and over how far beyond it its banks come back to the land (`bank`).
 */
const TERRACED: Record<string, Record<number, { from: number; most: number; half: number; bank: number }>> = { w2: { 40: { from: 215, most: 6, half: 11, bank: 14 } } };
/**
 * A run's snow cut and filled into a bench along it, as a road is cut along a hillside: across the line, level but for the land's own
 * lean, as much as `most` (eased along the run over sixteen metres either way); out to `half` either side of the line, and beyond, over
 * `bank` metres, back to the snow as it lay, a cut bank above it and a filled one below; eased in over forty metres from `from`. Along
 * the line nothing is changed: each point across the bench is at the line's own height there, but for the lean. The piste then as broad
 * as the bench at least, where it had been held narrow by how steep the land beside the line was. None where a run that parts from it
 * runs beside it, within thirty metres, easing in to sixty. And nothing changed toward a run that
 * parts from it (`others`, their lines): eased back to the snow as it lay by the time it is as near the other's line as its own, where
 * the slices of the two, each with the land of both (`forked`), take the other's snow; else there a step had stood between them.
 */
function terrace(slice: SkiSlice, o: { from: number; most: number; half: number; bank: number }, others: [number, number][][] = [], profile?: number[]): SkiSlice {
  // (`profile`: the line's heights as they are to be, graded; none, as they lie.)
  const { points: P, step, piste } = slice.run, Hs = profile ?? slice.run.heights, g = slice.snow, d = g.data, natural = Float32Array.from(d), n = P.length;
  const H = (x: number, z: number) => gridAt({ ...g, data: natural }, x, z);
  // (The left of the line at each point, as the piste's edges have it: positive to the left.)
  const left = P.map((_, k) => { const [ax, az] = P[Math.max(0, k - 1)], [bx, bz] = P[Math.min(n - 1, k + 1)], l = Math.hypot(bx - ax, bz - az) || 1; return [(bz - az) / l, -(bx - ax) / l] as [number, number]; });
  const lean = P.map(([px, pz], k) => { const [lx, lz] = left[k], a = 6, v = (H(px + lx * a, pz + lz * a) - H(px - lx * a, pz - lz * a)) / (2 * a); return Number.isNaN(v) ? 0 : v; });
  const most = Math.tan((o.most * Math.PI) / 180), span = Math.round(16 / step);
  const tilt = lean.map((_, k) => { const w = lean.slice(Math.max(0, k - span), k + span + 1), m = w.reduce((a, b) => a + b, 0) / w.length; return Math.max(-most, Math.min(most, m)); });
  // (Only where the run is out on its own (asked, of the shared stretches: "Not on the shares sections"): none while another run that
  // parts from it is within thirty metres of its line, all of it from sixty; and from `from` on.)
  const ease = (u: number) => { const v = Math.max(0, Math.min(1, u)); return v * v * (3 - 2 * v); };
  const apart = P.map(([px, pz]) => (others.length ? Math.min(...others.map((l) => offLine(l, px, pz))) : Infinity));
  const alone = apart.map((_, k) => Math.min(...apart.slice(Math.max(0, k - span), k + span + 1)));
  const on = (k: number) => { const i = Math.max(0, Math.min(n - 1, Math.round(k))); return ease((k * step - o.from) / 40) * ease((alone[i] - 30) / 30); };
  // Each point of the snow at a metre near the line: the nearest of the line to it (as a fraction of the way along its points), and
  // how far to the left of it it is.
  const R = o.half + o.bank + 2, best = new Float32Array(d.length).fill(Infinity), at = new Float32Array(d.length), off = new Float32Array(d.length);
  for (let k = 0; k < n - 1; k++) {
    if (on(k + 1) <= 0) continue;
    const [ax, az] = P[k], [bx, bz] = P[k + 1], dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz || 1;
    const i0 = Math.max(0, Math.floor(Math.min(ax, bx) - R - g.x0)), i1 = Math.min(g.nx - 1, Math.ceil(Math.max(ax, bx) + R - g.x0));
    const j0 = Math.max(0, Math.floor(Math.min(az, bz) - R - g.z0)), j1 = Math.min(g.nz - 1, Math.ceil(Math.max(az, bz) + R - g.z0));
    for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
      const c = j * g.nx + i;
      if (Number.isNaN(d[c])) continue;
      const x = g.x0 + i, z = g.z0 + j, t = Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / l2)), qx = ax + dx * t, qz = az + dz * t, e = Math.hypot(x - qx, z - qz);
      if (e >= best[c]) continue;
      const lx = left[k][0] + (left[k + 1][0] - left[k][0]) * t, lz = left[k][1] + (left[k + 1][1] - left[k][1]) * t;
      best[c] = e; at[c] = k + t; off[c] = (x - qx) * lx + (z - qz) * lz;
    }
  }
  for (let c = 0; c < d.length; c++) {
    if (!(best[c] <= R)) continue;
    const k0 = Math.min(n - 2, Math.floor(at[c])), t = at[c] - k0, w = on(at[c]);
    if (w <= 0) continue;
    const centre = Hs[k0] + (Hs[k0 + 1] - Hs[k0]) * t, lean_ = tilt[k0] + (tilt[k0 + 1] - tilt[k0]) * t, a = Math.abs(off[c]);
    let keep = a <= o.half ? 1 : 1 - ease((a - o.half) / o.bank);
    if (keep > 0 && others.length) { const x = g.x0 + (c % g.nx), z = g.z0 + Math.floor(c / g.nx); keep *= ease((Math.min(...others.map((l) => offLine(l, x, z))) - best[c] - 1) / 12); }
    d[c] = natural[c] + (centre + lean_ * off[c] - natural[c]) * keep * w;
  }
  const broad = piste.map(([r, l], k) => [Math.min(r, -o.half * on(k)), Math.max(l, o.half * on(k))] as [number, number]);
  // (Graded, the line's heights are the bench's along it.)
  return { ...slice, run: { ...slice.run, piste: broad, ...(profile ? { heights: P.map(([x, z], k) => { const v = gridAt(g, x, z); return Number.isNaN(v) ? Hs[k] : v; }) } : {}) } };
}
/** A run's name in the game, as its slice is named. */
const idOf = (pick: number) => (pick === 1 ? seed : `${seed}-${pick}`);

/**
 * Runs that set off down the same line and part (asked: "proceed with making the combined diverging runs"): Ashbridge and Ashbridge
 * Bend, Lake Wall and Lake Wall East. Each is written with the land of both, its own line its way down and the other's a branch off
 * it, from where the two part (`branches`, beside what a slice holds, which the game reads as it is), so that either can be ridden
 * down from the top whichever was chosen.
 */
const FORKS: Record<string, [number, number][]> = { w2: [[8, 25], [14, 40]] };
/**
 * A world of planned pistes is one land (asked: "lets make this one world, no seams, no slices - just one thing to load where player
 * can move along the pistes seamlessly"): its first run's slice carries every other's land and line, as a run that parts carries
 * its branch's, each from its own top. The others' slices are written alone, for looking at; the game reads only the first.
 */
const forksOf = (pick: number) => (planned ? (pick === 1 ? Object.keys(planned).map(Number).filter((n) => n !== 1) : []) : (FORKS[seed] ?? []).flatMap(([a, b]) => (a === pick ? [b] : b === pick ? [a] : [])));
/** How far a point lies from a line, in metres, from its points (a step apart, near enough for which of two lines is nearer). */
const offLine = (line: [number, number][], x: number, z: number) => { let d = Infinity; for (const [px, pz] of line) d = Math.min(d, (px - x) ** 2 + (pz - z) ** 2); return Math.sqrt(d); };
/**
 * A grid of `a` grown to reach as far as `b` does, on `a`'s own lattice: where only one has land, that one's; where both do, the one
 * whose run's line is nearer (`b`'s where `nearerB`). (The snow at a metre lies on the world's own lattice in every slice; the land
 * about the run, at four metres, on one begun where the slice begins, so `b`'s is read between its points.)
 */
function grown(a: Grid, b: Grid, nearerB: (x: number, z: number) => boolean | number): Grid {
  const c = a.cell, ax1 = a.x0 + (a.nx - 1) * c, az1 = a.z0 + (a.nz - 1) * c, bx1 = b.x0 + (b.nx - 1) * b.cell, bz1 = b.z0 + (b.nz - 1) * b.cell;
  const x0 = a.x0 - Math.ceil(Math.max(0, a.x0 - b.x0) / c) * c, z0 = a.z0 - Math.ceil(Math.max(0, a.z0 - b.z0) / c) * c;
  const nx = Math.round((ax1 + Math.ceil(Math.max(0, bx1 - ax1) / c) * c - x0) / c) + 1, nz = Math.round((az1 + Math.ceil(Math.max(0, bz1 - az1) / c) * c - z0) / c) + 1;
  const data = new Float32Array(nx * nz).fill(NaN);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = x0 + i * c, z = z0 + j * c, ai = Math.round((x - a.x0) / c), aj = Math.round((z - a.z0) / c);
    const va = ai < 0 || aj < 0 || ai >= a.nx || aj >= a.nz ? NaN : a.data[aj * a.nx + ai], vb = gridAt(b, x, z);
    // (`nearerB` may say how much of `b`'s, 0 to 1, where the two are brought over into one another.)
    const how = Number.isNaN(va) || Number.isNaN(vb) ? 0 : Number(nearerB(x, z));
    data[j * nx + i] = Number.isNaN(va) ? vb : Number.isNaN(vb) ? va : va + (vb - va) * how;
  }
  return { x0, z0, cell: c, nx, nz, data };
}
/** A run's slice with the land of the runs that part from it, and their lines as its branches. */
function forked(main: SkiSlice, others: { id: string; slice: SkiSlice }[]) {
  let { snow, near } = main;
  const lines = [main.run.points];
  const branches = others.map(({ id, slice: o }) => {
    const a = main.run.points, b = o.run.points;
    let k = 0;
    while (k < Math.min(a.length, b.length) - 1 && Math.hypot(a[k][0] - b[k][0], a[k][1] - b[k][1]) < 0.5) k++;
    // (A planned world's pistes, several in one land: each point of it from the piste whose line is nearest of them all, and across
    // `MEET` metres either side of where two are as near, from the one's bench over to the other's, so that where two come together
    // down a hillside at different heights there is a bank between them, not a step.)
    const before = lines.slice(), MEET = 6, ease = (u: number) => { const v = Math.max(0, Math.min(1, u)); return v * v * (3 - 2 * v); };
    const from = k * main.run.step, nearerB = planned
      ? (x: number, z: number) => ease((Math.min(...before.map((l) => offLine(l, x, z))) - offLine(b, x, z) + MEET) / (2 * MEET))
      : (x: number, z: number) => offLine(b, x, z) < offLine(a, x, z) - 1;
    snow = grown(snow, o.snow, nearerB);
    near = grown(near, o.near, nearerB);
    lines.push(b);
    return { id, from, run: o.run };
  });
  return { ...main, snow, near, branches };
}

/**
 * Runs that end where a village's runs do, and are skied into it from another side (`VILLAGES` in `game/slopeVillage.ts`): by the world
 * and their place among the runs kept, the run whose slice holds the village's land, and how far down that run's lines (and its
 * branches') the village begins. Each is written with that land, at a metre and at four, for as far about those lines from there on as
 * the village reaches, so that the village stands on the same snow from either side. (Asked: "make the lake wall also part of the
 * village ski area, now when i ride those down, the village is not there!": Lake Wall and Lake Wall East end where Ashbridge does, by
 * the lake, and held only a strip of the village's land, the rest of it the country at sixteen metres.) Write that run's slice first.
 */
const VILLAGE_LAND: Record<string, Record<number, { from: number; land: number }>> = { w2: { 14: { land: 8, from: 300 }, 40: { land: 8, from: 300 } } };
/** A slice's snow and land about its lines (its own and its branches') from `from` metres down them, `reach` either side; nothing beyond. */
function landAbout(s: SkiSlice, from: number, reach: number): { snow: Grid; near: Grid; lines: [number, number][][] } {
  const lines = [s.run, ...((s as SkiSlice & { branches?: { run: SkiSlice['run'] }[] }).branches ?? []).map((b) => b.run)].map((r) => r.points.slice(Math.floor(from / r.step)));
  // (Marked out from the lines' points, a disc about each, rather than every point of the grid measured against every point of them.)
  const keep = (g: Grid, more: number): Grid => {
    const data = new Float32Array(g.nx * g.nz).fill(NaN), r = reach + more, n = Math.ceil(r / g.cell);
    for (const l of lines) for (const [px, pz] of l) {
      const ci = Math.round((px - g.x0) / g.cell), cj = Math.round((pz - g.z0) / g.cell);
      for (let j = Math.max(0, cj - n); j <= Math.min(g.nz - 1, cj + n); j++) for (let i = Math.max(0, ci - n); i <= Math.min(g.nx - 1, ci + n); i++) {
        if (Math.hypot(g.x0 + i * g.cell - px, g.z0 + j * g.cell - pz) <= r) data[j * g.nx + i] = g.data[j * g.nx + i];
      }
    }
    return { ...g, data };
  };
  return { snow: keep(s.snow, 0), near: keep(s.near, 40), lines };
}

/**
 * The land along a village's valley (`valley` in `VILLAGES`), at a metre as about a run's line: a slice laid along the valley's floor as
 * if it were a run, for its snow and its land at four metres, grown into the slice of every run of the village (asked: "the intent that
 * the village is down in the valley ending of both sides"). And so for the rest of its ground laid at a metre (`ground`: the path round
 * its lake's far side, the hillside facing Lake Wall's finish; asked, "make the village complete so"), each only where it is nearer its own
 * line than the run's and those laid before it, and its land at four within ninety metres of its line, where its houses are. None for a
 * run of no village with a valley.
 */
const valleys = new Map<string, SkiSlice>();
function valleyLand(pick: number): { slice: SkiSlice; line: [number, number][]; reach: number }[] {
  const id = idOf(pick), entry = Object.entries(VILLAGES).find(([, v]) => v.valley && (v.ways.includes(id) || v.also?.includes(id)));
  if (!entry) return [];
  const [key, v] = entry;
  return [v.valley!, ...(v.ground ?? [])].map((pts, n) => {
    const line: [number, number][] = [];
    // (Its points a step of four metres apart along it, as a run's are.)
    for (let k = 0; k + 1 < pts.length; k++) { const [ax, az] = pts[k], [bx, bz] = pts[k + 1], m = Math.max(1, Math.round(Math.hypot(bx - ax, bz - az) / 4)); for (let i = 0; i < m; i++) line.push([ax + ((bx - ax) * i) / m, az + ((bz - az) * i) / m]); }
    line.push(pts[pts.length - 1]);
    let slice = valleys.get(`${key} ${n}`);
    if (!slice) {
      landOfWorld(w).tiles.clear();
      const length = (line.length - 1) * 4;
      slice = sliceOfRun(w, { step: 4, points: line, drop: 0, length, mean: 0, steepest: 0 } as unknown as SkiRun);
      valleys.set(`${key} ${n}`, slice);
    }
    return { slice, line, reach: n === 0 ? Infinity : 90 };
  });
}

/**
 * A slice's snow at a metre over the world's lakes brought up to their ice, as its land at four is (`sliceOfRun` lays the snow at a
 * metre over the land under the water, a metre and more below the ice in places): the lake by a village flat, its huts and its rink
 * standing on it, not over a hollow.
 */
function frozen(g: Grid): Grid {
  const p = w.plan, f8 = w.field, data = g.data.slice(), mirror = (v: number, h: number) => (v > h ? 2 * h - v : v < -h ? -2 * h - v : v);
  for (let k = 0; k < data.length; k++) {
    if (Number.isNaN(data[k])) continue;
    const x = g.x0 + (k % g.nx) * g.cell, z = g.z0 + Math.floor(k / g.nx) * g.cell;
    const ci = Math.round((mirror(x, p.hx - 4) - f8.x0) / f8.cell), cj = Math.round((mirror(z, p.hz - 4) - f8.z0) / f8.cell);
    const c = Math.max(0, Math.min(f8.nz - 1, cj)) * f8.nx + Math.max(0, Math.min(f8.nx - 1, ci));
    if (z <= p.hz && w.lake[c] > 0) data[k] = Math.max(data[k], squash(w.lake[c]));
  }
  return { ...g, data };
}

/**
 * A tarn made where the world has none (`made`, in a village's `lake`): the slice's land inside its shore, an oval, laid flat at the
 * ice's height, at a metre, at four and at sixteen, and banked up or down to the land as it lay over `bank` metres outside it; and
 * what lies there said to be a lake, for the land's colour and for the village, which keeps its houses off water. (Asked, of
 * Threewaters, which had none of what Ashbridge had by its lake, the rink, the ice-fishers and the lodge across it: "proceed with
 * both". The hollow it stands in has three streams and no lake: the nearest is a kilometre off and four hundred metres up.)
 */
function tarned(slice: SkiSlice, lake: Lakeside): SkiSlice {
  const m = lake.made!, ease = (u: number) => { const t = Math.max(0, Math.min(1, u)); return t * t * (3 - 2 * t); };
  const flat = (g: Grid): Grid => {
    const data = g.data.slice(), reach = m.long / 2 + m.bank + g.cell;
    const i0 = Math.max(0, Math.floor((m.at[0] - reach - g.x0) / g.cell)), i1 = Math.min(g.nx - 1, Math.ceil((m.at[0] + reach - g.x0) / g.cell));
    const j0 = Math.max(0, Math.floor((m.at[1] - reach - g.z0) / g.cell)), j1 = Math.min(g.nz - 1, Math.ceil((m.at[1] + reach - g.z0) / g.cell));
    for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
      const k = j * g.nx + i, d = offTarn(m, g.x0 + i * g.cell, g.z0 + j * g.cell);
      if (Number.isNaN(data[k]) || d >= m.bank) continue;
      data[k] = d <= 0 ? lake.level : lake.level + (data[k] - lake.level) * ease(d / m.bank);
    }
    return { ...g, data };
  };
  const far = slice.far, cover = slice.cover.slice();
  for (let j = 0; j < far.nz; j++) for (let i = 0; i < far.nx; i++) if (offTarn(m, far.x0 + i * far.cell, far.z0 + j * far.cell) <= 0) cover[j * far.nx + i] = COVER.lake;
  return { ...slice, snow: flat(slice.snow), near: flat(slice.near), far: flat(slice.far), cover };
}

for (const pick of picks) {
  const run = kept[pick - 1];
  if (!run) { console.log(`  no run ${pick} kept`); process.exitCode = 1; continue; }
  t = performance.now();
  const alone = sliceAlone(run), parts = forksOf(pick).map((o) => ({ id: idOf(o), slice: sliceAlone(kept[o - 1]!) }));
  let slice = parts.length ? forked(alone, parts) : alone;
  const village = VILLAGE_LAND[seed]?.[pick];
  if (village) {
    const other = readSlice(readFileSync(`slopes/${idOf(village.land)}.json`, 'utf8')), about = landAbout(other, village.from, other.half + 30);
    const own = [slice.run.points, ...((slice as SkiSlice & { branches?: { run: SkiSlice['run'] }[] }).branches ?? []).map((b) => b.run.points)];
    const nearerB = (x: number, z: number) => Math.min(...about.lines.map((l) => offLine(l, x, z))) < Math.min(...own.map((l) => offLine(l, x, z))) - 1;
    slice = { ...slice, snow: grown(slice.snow, about.snow, nearerB), near: grown(slice.near, about.near, nearerB) };
    console.log(`  run ${pick}: with the land of ${idOf(village.land)} about its village, from ${village.from} m down its lines`);
  }
  const grounds = valleyLand(pick), own = [slice.run.points, ...((slice as SkiSlice & { branches?: { run: SkiSlice['run'] }[] }).branches ?? []).map((b) => b.run.points)];
  for (const valley of grounds) {
    const nearerB = (x: number, z: number) => offLine(valley.line, x, z) < Math.min(...own.map((l) => offLine(l, x, z))) - 1;
    slice = { ...slice, snow: grown(slice.snow, valley.slice.snow, nearerB), near: grown(slice.near, valley.slice.near, (x, z) => nearerB(x, z) && offLine(valley.line, x, z) < valley.reach) };
    own.push(valley.line);
  }
  if (grounds.length) {
    slice = { ...slice, snow: frozen(slice.snow) };
    console.log(`  run ${pick}: with the land along its village's valley${grounds.length > 1 ? ` and ${grounds.length - 1} more of its ground` : ''}, its lake frozen flat`);
    const lake = Object.values(VILLAGES).find((v) => v.ways.includes(idOf(pick)) || v.also?.includes(idOf(pick)))?.lake;
    if (lake?.made) { slice = tarned(slice, lake); console.log(`  run ${pick}: a tarn made by its village, ${lake.made.long} by ${lake.made.broad} m at ${lake.level} m`); }
  }
  if (parts.length) console.log(`  run ${pick}: forked, its branches ${(slice as ReturnType<typeof forked>).branches.map((b) => `${b.id} from ${b.from} m`).join(', ')}`);
  const text = writeSlice(slice), out = `slopes/${idOf(pick)}.json`;
  mkdirSync('slopes', { recursive: true });
  writeFileSync(out, text);
  let inSlice = 0;
  for (const v of slice.snow.data) if (!Number.isNaN(v)) inSlice++;
  const broad = slice.run.piste.map(([r, l]) => l - r);
  console.log(`  run ${pick}: slice made in ${((performance.now() - t) / 1000).toFixed(1)} s: ${inSlice.toLocaleString()} points of snow at a metre, its path ${Math.min(...broad).toFixed(0)} to ${Math.max(...broad).toFixed(0)} m broad; below ${slice.peak}`);
  console.log(`    written to ${out}, ${(text.length / 1e6).toFixed(2)} MB`);
  // (How much its line climbs anywhere over twenty metres, in the slice's own snow: the land a line is laid over is the search's, at
  // eight metres and smoothed, and a hump of two or three metres under a line laid by hand, too small for it, stopped the demo run.)
  const hs = slice.run.heights, per = Math.round(20 / slice.run.step);
  let climb = 0, climbAt = 0;
  for (let k = per; k < hs.length; k++) if (hs[k] - hs[k - per] > climb) { climb = hs[k] - hs[k - per]; climbAt = k * slice.run.step; }
  if (climb > 0.3) console.log(`    its line climbs ${climb.toFixed(1)} m over twenty, ${climbAt} m down`);
  if (folder) picture(`${folder}/${seed}-${pick}-run.png`, run.points[Math.floor(run.points.length / 2)], 2500, 5, run);
}
if (folder) picture(`${folder}/${seed}-runs.png`, [0, 0], Math.max(w.plan.hx, w.plan.hz), 8);

if (mapOf?.length) {
  t = performance.now();
  const chosen = mapOf.map((n) => ({ n, run: kept[n - 1] })).filter((c): c is { n: number; run: SkiRun } => !!c.run);
  // The stretch: about the runs, half a kilometre more every way, within the world.
  const xs = chosen.flatMap((c) => c.run.points.map(([x]) => x)), zs = chosen.flatMap((c) => c.run.points.map(([, z]) => z)), margin = 500;
  const p = w.plan, area = {
    x0: Math.max(-p.hx, Math.floor((Math.min(...xs) - margin) / cell) * cell), x1: Math.min(p.hx, Math.ceil((Math.max(...xs) + margin) / cell) * cell),
    z0: Math.max(-p.hz, Math.floor((Math.min(...zs) - margin) / cell) * cell), z1: Math.min(p.hz, Math.ceil((Math.max(...zs) + margin) / cell) * cell),
  };
  // The world's land on the map's lattice; and what lies at each point, where the sea and the lakes are, from the world's nearest point.
  const nx = Math.round((area.x1 - area.x0) / cell) + 1, nz = Math.round((area.z1 - area.z0) / cell) + 1, f = w.field;
  const field = new HeightField(area.x0, area.z0, cell, nx, nz), sea = new Uint8Array(nx * nz), lake = new Float32Array(nx * nz), cover = new Uint8Array(nx * nz);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = area.x0 + i * cell, z = area.z0 + j * cell, k = j * nx + i;
    const ci = Math.min(f.nx - 1, Math.max(0, Math.round((x - f.x0) / f.cell))), cj = Math.min(f.nz - 1, Math.max(0, Math.round((z - f.z0) / f.cell))), wk = cj * f.nx + ci;
    field.data[k] = f.at(x, z); sea[k] = w.sea[wk]; lake[k] = w.lake[wk]; cover[k] = w.cover[wk];
  }
  // Rivers and ways, in the pieces of them that come within some way of the stretch (each piece a line of its own).
  const near = 300, inside = ([x, z]: [number, number]) => x > area.x0 - near && x < area.x1 + near && z > area.z0 - near && z < area.z1 + near;
  const pieces = <T extends { points: [number, number][] }>(lines: T[], make: (line: T, from: number, to: number) => T) => lines.flatMap((line) => {
    const out: T[] = [];
    let from = -1;
    line.points.forEach((q, i) => {
      if (inside(q) && from < 0) from = Math.max(0, i - 1);
      if ((!inside(q) || i === line.points.length - 1) && from >= 0) { out.push(make(line, from, Math.min(line.points.length, i + 1))); from = -1; }
    });
    return out.filter((o) => o.points.length > 1);
  });
  // (Each thinned to the points that turn it by more than a metre and a half, which the map, some four metres to a point of its
  // picture, cannot show: a river or a way has a point every few metres in the world.)
  const thin = (pts: [number, number][], tol = 1.5): number[] => {
    const keep = new Uint8Array(pts.length), stack: [number, number][] = [[0, pts.length - 1]];
    keep[0] = keep[pts.length - 1] = 1;
    while (stack.length) {
      const [a, b] = stack.pop()!, [ax, az] = pts[a], [bx, bz] = pts[b], l = Math.hypot(bx - ax, bz - az) || 1;
      let far = -1, most = tol;
      for (let i = a + 1; i < b; i++) { const d = Math.abs((pts[i][0] - ax) * (bz - az) - (pts[i][1] - az) * (bx - ax)) / l; if (d > most) { most = d; far = i; } }
      if (far >= 0) { keep[far] = 1; stack.push([a, far], [far, b]); }
    }
    return pts.map((_, i) => i).filter((i) => keep[i]);
  };
  const rivers = pieces<River>(w.rivers, (r, a, b) => { const pts = r.points.slice(a, b), ws = r.width.slice(a, b), k = thin(pts); return { points: k.map((i) => pts[i]), width: k.map((i) => ws[i]) }; });
  const ways = pieces<WorldWay>(w.ways, (r, a, b) => { const pts = r.points.slice(a, b); return { kind: r.kind, points: thin(pts).map((i) => pts[i]) }; });
  const towns = w.towns.filter((q) => inside([q.x, q.z]));
  // Each run, from its slice: its line and its snow's height every twelve metres; its top and foot as the world has them.
  const worldHeight = (y: number) => (y <= RUN.squash.above ? y : RUN.squash.above + (y - RUN.squash.above) / RUN.squash.keep);
  const every = 3, runs: MapRun[] = chosen.map(({ n, run }) => {
    const slice: SkiSlice = sliceAlone(run), pts = slice.run.points, hs = slice.run.heights, broad = slice.run.piste.map(([r, l]) => l - r);
    const keep = pts.map((_, k) => k).filter((k) => k % every === 0 || k === pts.length - 1);
    return {
      id: idOf(n), step: slice.run.step * every, points: keep.map((k) => pts[k]), heights: keep.map((k) => hs[k]),
      length: slice.run.length, top: worldHeight(hs[0]), foot: worldHeight(hs[hs.length - 1]),
      mean: run.mean, steepest: run.steepest, crest: run.crest, broad: [Math.min(...broad), Math.max(...broad)],
    };
  });
  const text = writeRunMap({
    world: seed, worldName: w.name, regions: w.regions, plan: { seed: p.seed, hx: p.hx, hz: p.hz }, area,
    peaks: w.peaks.map((q, k) => ({ x: q.x, z: q.z, y: q.y, name: w.peakNames[k] ?? '' })), towns, rivers, ways,
    field, sea, lake, cover, squash: { ...RUN.squash }, runs,
  }), out = `slopes/${seed}-map.json`;
  mkdirSync('slopes', { recursive: true });
  writeFileSync(out, text);
  console.log(`  map of runs ${chosen.map((c) => c.n).join(', ')} made in ${((performance.now() - t) / 1000).toFixed(1)} s: ${((area.x1 - area.x0) / 1000).toFixed(1)} by ${((area.z1 - area.z0) / 1000).toFixed(1)} km at ${cell} m, ${rivers.length} rivers, ${ways.length} ways, ${towns.length} towns`);
  console.log(`    written to ${out}, ${(text.length / 1e6).toFixed(2)} MB`);
}

/** Shaded relief about a point, `half` metres each way at `px` metres a pixel, its cover tinted, the runs kept drawn over it. */
function picture(file: string, [mx, mz]: [number, number], half: number, px: number, chosen?: SkiRun) {
  const f = w.field, W = Math.round((2 * half) / px), H = W, rgb = new Uint8Array(W * H * 3);
  for (let j = 0; j < H; j++) for (let i = 0; i < W; i++) {
    const x = mx - half + i * px, z = mz - half + j * px, hx = f.at(x + px, z) - f.at(x - px, z), hz = f.at(x, z + px) - f.at(x, z - px);
    const l = ((hx / (2 * px)) * 0.6 + (hz / (2 * px)) * 0.6 + 1) / Math.hypot(hx / (2 * px), hz / (2 * px), 1);
    const ci = Math.round((x - f.x0) / f.cell), cj = Math.round((z - f.z0) / f.cell), c = ci < 0 || cj < 0 || ci >= f.nx || cj >= f.nz ? 0 : w.cover[cj * f.nx + ci];
    const base = c <= 1 ? [70, 110, 160] : c === 6 ? [90, 130, 80] : c === 8 ? [160, 150, 140] : c === 9 ? [240, 240, 250] : c === 7 ? [150, 140, 100] : [170, 190, 120];
    for (let k = 0; k < 3; k++) rgb[(j * W + i) * 3 + k] = Math.min(255, base[k] * Math.max(0.25, Math.min(1.2, l)));
  }
  const dot = (x: number, z: number, col: number[], r = 1) => {
    const i = Math.round((x - mx + half) / px), j = Math.round((z - mz + half) / px);
    for (let a = -r; a <= r; a++) for (let b = -r; b <= r; b++) { const ii = i + a, jj = j + b; if (ii >= 0 && jj >= 0 && ii < W && jj < H) rgb.set(col, (jj * W + ii) * 3); }
  };
  const colours = [[230, 30, 30], [255, 140, 0], [255, 230, 0], [0, 200, 0], [0, 220, 220], [40, 80, 255], [200, 0, 255], [255, 255, 255], [0, 0, 0], [255, 120, 200]];
  if (chosen) {
    kept.filter((k): k is SkiRun => !!k && k !== chosen).forEach((k) => k.points.forEach(([x, z]) => dot(x, z, [255, 200, 0])));
    chosen.points.forEach(([x, z]) => dot(x, z, [230, 30, 30]));
  } else {
    kept.slice(10).forEach((k) => k?.points.forEach(([x, z]) => dot(x, z, [120, 60, 30], 0)));
    kept.slice(0, 10).forEach((k, i) => k?.points.forEach(([x, z]) => dot(x, z, colours[i])));
  }
  for (const q of [...w.places.map((p) => ({ ...p, r: RUN.place })), ...w.towns.map((t) => ({ ...t, r: RUN.town }))]) for (let a = 0; a < 200; a++) dot(q.x + Math.cos(a / 32) * q.r, q.z + Math.sin(a / 32) * q.r, [255, 0, 255], 0);
  for (const q of w.peaks) dot(q.x, q.z, [0, 0, 0], 4);
  mkdirSync(folder!, { recursive: true });
  writeFileSync(file, png(W, H, rgb));
  console.log(`  picture: ${file}`);
}

/** A PNG of RGB pixels. */
function png(w: number, h: number, rgb: Uint8Array): Buffer {
  const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
  const crc = (b: Buffer) => { let c = 0xffffffff; for (const x of b) c = crcTable[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
  const chunk = (type: string, data: Buffer) => { const t = Buffer.from(type), len = Buffer.alloc(4), c = Buffer.alloc(4); len.writeUInt32BE(data.length); c.writeUInt32BE(crc(Buffer.concat([t, data]))); return Buffer.concat([len, t, data, c]); };
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) { raw[y * (w * 3 + 1)] = 0; Buffer.from(rgb.buffer, rgb.byteOffset + y * w * 3, w * 3).copy(raw, y * (w * 3 + 1) + 1); }
  const head = Buffer.alloc(13); head.writeUInt32BE(w, 0); head.writeUInt32BE(h, 4); head[8] = 8; head[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
