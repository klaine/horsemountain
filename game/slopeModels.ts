/**
 * The buildings of a land whose survey has them as they are built (asked: "ok proceed with the building improvement"): every wall and every side
 * of every roof (`src/core/realModels.ts`), and on them, worked out by the graphics card from how long and high a wall is, what makes them the
 * Ahr's: storeys of windows with their shutters, framing in dark timber, slate, rubble, and slate roofs under snow.
 *
 * They lie in squares, each one thing to draw, its points laid as it first comes in reach. There is no second, simpler shape of them: a house is a
 * dozen flat pieces as it is, and what is painted on them fades by itself as it grows too small to be seen.
 */
import { BackSide, BufferAttribute, BufferGeometry, DoubleSide, Group, Mesh, MeshStandardNodeMaterial, ShapeUtils, Sphere, Vector2, Vector3 } from 'three/webgpu';
import { abs, attribute, float, floor, fract, frontFacing, fwidth, hash, max, min, mix, smoothstep, step, varying, vec2, vec3 } from 'three/tsl';
import { type Model, MODEL, WALLS } from '../src/core/realModels';
import { litAsLand } from '../src/render/siteMaterial';
import { type Houses, housesDusk } from './slopeHouses';

type N = any; // (As the other materials have it: the shading language's own types are not told apart here.)
type RGB = [number, number, number];
/** A square's side, metres; to where one is drawn, a shed less far; to where their roofs' edges are, and to where they cast shadows. */
const SQUARE = 512, REACH = { far: 9000, small: 1700, near: 900, shade: 500 }, SIMPLE = { far: 5000, small: 1500, near: 350, shade: 200 };
/** How thick snow lies on a roof, metres. */
const SNOW = 0.24;
/** What their plaster is painted, mostly white and cream. */
const PLASTER: RGB[] = [[0.76, 0.74, 0.69], [0.74, 0.72, 0.66], [0.78, 0.75, 0.68], [0.72, 0.64, 0.5], [0.7, 0.58, 0.38], [0.62, 0.46, 0.36], [0.64, 0.66, 0.62], [0.56, 0.58, 0.6]];
const BARN: RGB[] = [[0.5, 0.47, 0.42], [0.36, 0.27, 0.2], [0.58, 0.55, 0.49], [0.3, 0.24, 0.19]];

/** Its points, in cm where they say how far along a wall one lies, which is read back by this. */
const CM = 327.67;
interface Laid { geometry: BufferGeometry; triangles: number; bytes: number }
function lay(list: Model[], ox: number, oz: number, x0: number, z0: number, edges: boolean): Laid {
  const at: number[] = [], to: number[] = [], wall: number[] = [], look: number[] = [], tint: number[] = [], index: number[] = [];
  const u = new Vector3(), v = new Vector3(), n = new Vector3();
  const put = (p: number[], along: number, up: number, long: number, eave: number, l: number[], t: number[]) => { at.push(...p); to.push(Math.round(n.x * 127), Math.round(n.y * 127), Math.round(n.z * 127), 0); wall.push(...[along, up, long, eave].map((a) => Math.round(Math.max(-1, Math.min(1, a / CM)) * 32767))); look.push(...l); tint.push(...t); return at.length / 3 - 1; };
  for (const m of list) {
    const X = m.x - ox - x0, Z = m.z - oz - z0, seed = m.seed & 255, colour = m.kind === MODEL.shed ? BARN[m.seed % BARN.length] : m.kind === MODEL.church ? PLASTER[m.seed % 3] : PLASTER[(m.seed >> 3) % PLASTER.length], shade = 0.9 + 0.1 * ((m.seed % 97) / 97), paint = [...colour.map((c) => Math.round(255 * c * shade)), seed];
    const summit = Math.max(...m.faces.flatMap((f) => (f.roof ? f.corners.map((c) => m.points[c][1]) : [-1e9]))); let smoked = false;
    for (const f of m.faces) {
      const ring = f.corners.map((c) => m.points[c]), k = ring.length; if (k < 3) continue;
      n.set(0, 0, 0); for (let q = 0; q < k; q++) { const a = ring[q], b = ring[(q + 1) % k]; n.x += (a[1] - b[1]) * (a[2] + b[2]); n.y += (a[2] - b[2]) * (a[0] + b[0]); n.z += (a[0] - b[0]) * (a[1] + b[1]); }
      if (!(n.length() > 0.02)) continue; n.normalize();
      // (Seen flat, by two lines in it: along it level, and up it.)
      u.set(n.z, 0, -n.x); if (u.lengthSq() < 1e-6) u.set(1, 0, 0); u.normalize(); v.crossVectors(n, u);
      const flat = ring.map((p) => new Vector2(p[0] * u.x + p[1] * u.y + p[2] * u.z, p[0] * v.x + p[1] * v.y + p[2] * v.z)), low = Math.min(...flat.map((p) => p.x)), long = Math.max(...flat.map((p) => p.x)) - low, tops = ring.map((p) => p[1] - m.floor), peak = Math.max(...tops);
      // (To where a wall is as broad as it is long: over that is its gable. The lower of what stands over its two ends.)
      const end = (s: number) => Math.max(...flat.map((p, q) => (Math.abs(p.x - s) < 0.3 ? tops[q] : -9))), eave = Math.max(0, Math.min(end(low), end(low + long))), kind = [m.kind * 51, m.walls * 51, f.roof ? 255 : 0, Math.round(Math.min(255, Math.max(0, peak - eave) * 12))];
      const lift = f.roof && m.kind !== MODEL.ruin ? SNOW : f.roof ? 0.12 : 0, first = at.length / 3;
      ring.forEach((p, q) => put([p[0] + X, p[1] + lift, p[2] + Z], flat[q].x - low, tops[q], long, eave, kind, paint));
      for (const t of k === 3 ? [[0, 1, 2]] : ShapeUtils.triangulateShape(flat, [])) index.push(first + t[0], first + t[1], first + t[2]);
      if (!f.roof || !edges || m.kind === MODEL.ruin) continue;
      // (A chimney by the ridge of most houses: the highest edge of the roof, where that runs level.)
      if (m.kind === MODEL.home && !smoked && m.seed % 7) for (let q = 0; q < k; q++) {
        const a = ring[q], b = ring[(q + 1) % k], d = Math.hypot(b[0] - a[0], b[2] - a[2]); if (Math.abs(a[1] - b[1]) > 0.1 || a[1] < summit - 0.1 || d < 3) continue;
        const t = 0.22 + 0.56 * ((m.seed % 31) / 31), c = [a[0] + (b[0] - a[0]) * t + X, a[2] + (b[2] - a[2]) * t + Z], cu = ((b[0] - a[0]) / d) * 0.34, cw = ((b[2] - a[2]) / d) * 0.34, y0 = a[1] - 1, y1 = a[1] + 0.95, brick = [88, 52, 42, seed], bare = [MODEL.shed * 51, 0, 128, 0], corner = [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([e, g]) => [c[0] + cu * e - cw * g, c[1] + cw * e + cu * g]);
        smoked = true;
        for (let e = 0; e < 5; e++) {
          const p = corner[e % 4], r = corner[(e + 1) % 4], four = e < 4 ? [[r[0], y0, r[1]], [p[0], y0, p[1]], [p[0], y1, p[1]], [r[0], y1, r[1]]] : [corner[3], corner[2], corner[1], corner[0]].map((w) => [w[0], y1, w[1]]);
          u.set(four[1][0] - four[0][0], four[1][1] - four[0][1], four[1][2] - four[0][2]); v.set(four[2][0] - four[1][0], four[2][1] - four[1][1], four[2][2] - four[1][2]); n.crossVectors(u, v).normalize();
          const i = put(four[0], 0, e < 4 ? -1 : 1, 1, 1, bare, brick); for (let w = 1; w < 4; w++) put(four[w], 0, e < 4 ? -1 : 1, 1, 1, bare, brick);
          index.push(i, i + 1, i + 2, i, i + 2, i + 3);
        }
        break;
      }
      const edge = [...kind]; edge[2] = 128;
      for (let q = 0; q < k && q < 16; q++) {
        if (!(f.open & (1 << q))) continue;
        const a = ring[q], b = ring[(q + 1) % k]; n.set(-(b[2] - a[2]), 0, b[0] - a[0]); if (n.lengthSq() < 0.04) continue; n.normalize();
        const long2 = Math.hypot(b[0] - a[0], b[2] - a[2]), i = put([a[0] + X, a[1] - 0.08, a[2] + Z], 0, 0, long2, 1, edge, paint);
        put([b[0] + X, b[1] - 0.08, b[2] + Z], long2, 0, long2, 1, edge, paint); put([b[0] + X, b[1] + lift, b[2] + Z], long2, 1, long2, 1, edge, paint); put([a[0] + X, a[1] + lift, a[2] + Z], 0, 1, long2, 1, edge, paint);
        index.push(i, i + 1, i + 2, i, i + 2, i + 3);
      }
    }
  }
  const g = new BufferGeometry(), count = at.length / 3, pos = Float32Array.from(at);
  g.setAttribute('position', new BufferAttribute(pos, 3)); g.setAttribute('normal', new BufferAttribute(Int8Array.from(to), 4, true)); g.setAttribute('aWall', new BufferAttribute(Int16Array.from(wall), 4, true));
  g.setAttribute('aLook', new BufferAttribute(Uint8Array.from(look), 4, true)); g.setAttribute('aTint', new BufferAttribute(Uint8Array.from(tint), 4, true)); g.setIndex(new BufferAttribute(count > 65535 ? Uint32Array.from(index) : Uint16Array.from(index), 1));
  return { geometry: g, triangles: index.length / 3, bytes: count * 32 + index.length * (count > 65535 ? 4 : 2) };
}

function paintOf(simple: boolean): MeshStandardNodeMaterial {
  const m = new MeshStandardNodeMaterial({ roughness: 0.88, metalness: 0, side: DoubleSide, shadowSide: BackSide }); // (Shadows cast by the sides turned from the sun: by both, every roof had been finely striped with its own.)
  const w: N = (varying(attribute('aWall', 'vec4') as N) as N).mul(CM), look: N = varying(attribute('aLook', 'vec4') as N), tint: N = varying(attribute('aTint', 'vec4') as N);
  const x: N = w.x, y: N = w.y, long: N = w.z, eave: N = w.w, kind: N = look.x.mul(5).add(0.5).floor(), walls: N = look.y.mul(5).add(0.5).floor(), seed: N = tint.w.mul(255).add(0.5).floor(), gable: N = look.w.mul(255 / 12);
  const is = (a: N, b: number): N => step(abs(a.sub(b)), 0.5), not = (a: N): N => float(1).sub(a), roof: N = step(0.75, look.z), rim: N = step(0.25, look.z).mul(not(roof));
  // (How much of a metre a point of the picture is, for edges as soft as that, and nothing left of what is smaller than it.)
  const gx: N = fwidth(x).max(0.004).toVar(), gy: N = fwidth(y).max(0.004).toVar(), fine: N = not(smoothstep(0.12, 0.5, max(gx, gy))).toVar();
  const within = (d: N, half: N | number, g: N): N => smoothstep(g.mul(-0.6), g.mul(0.6), float(half).sub(abs(d))).mul(min(float(half).mul(2).div(g), 1));
  const home: N = is(kind, MODEL.home), shed: N = is(kind, MODEL.shed), hall: N = is(kind, MODEL.hall), church: N = is(kind, MODEL.church), ruin: N = is(kind, MODEL.ruin), lived: N = home.add(hall);

  // Storeys as high as come out even under the eaves, and windows as far apart as come out even along the wall.
  const storeys: N = max(floor(eave.div(2.75).add(0.35)), 1), tall: N = eave.div(storeys).clamp(2.1, 4).toVar(), bays: N = max(floor(long.div(2.7).add(0.25)), 1), bay: N = long.div(bays).toVar();
  const col: N = floor(x.div(bay)).toVar(), row: N = floor(y.div(tall)).toVar(), dx: N = fract(x.div(bay)).sub(0.5).mul(bay).toVar(), dy: N = fract(y.div(tall)).mul(tall).sub(tall.mul(0.56)).toVar();
  const under: N = step(0, y).mul(step(row.add(1).mul(tall).sub(0.25), eave)), side: N = floor(long.mul(7)).add(seed.mul(3)), luck: N = hash(col.add(row.mul(17)).add(side.mul(31))).toVar();
  const roomy: N = step(2.3, long).mul(step(2.1, eave)), door: N = is(row, 0).mul(step(abs(col.sub(floor(bays.mul(hash(side.add(5)))))), 0.5)).mul(step(5, long)).mul(under).mul(roomy).toVar();
  // (A gable's own window or two, in its middle.)
  const up: N = y.sub(eave).sub(1.25), loft: N = step(2.3, gable).mul(step(4.5, long)).mul(step(eave, y)), lx: N = mix(x.sub(long.mul(0.5)), abs(x.sub(long.mul(0.5))).sub(0.95), step(8, long).mul(step(3.4, gable)));
  const open: N = under.mul(roomy).mul(not(door)).mul(step(0.1, luck)).mul(lived).toVar();
  const box = (a: N, b: N, hw: number, hh: number): N => within(a, hw, gx).mul(within(b, hh, gy));
  const glass: N = max(box(dx, dy, 0.46, 0.62).mul(open), box(lx, up, 0.4, 0.5).mul(loft).mul(lived)).toVar(), frame: N = max(box(dx, dy, 0.58, 0.74).mul(open), box(lx, up, 0.51, 0.61).mul(loft).mul(lived)).toVar();
  const bars: N = max(max(within(dx, 0.03, gx).mul(open), within(dy.sub(0.18), 0.03, gy).mul(open)), within(lx, 0.03, gx).mul(loft)).mul(glass).mul(fine);
  const shutter: N = box(abs(dx).sub(0.84), dy, 0.24, 0.72).mul(open).mul(step(hash(seed.add(9)), 0.45)).mul(home).mul(step(2.3, bay)).mul(not(is(walls, WALLS.slate).mul(step(1, row))));

  // Timber: posts at each bay and its half, a beam at each floor, and a brace across some of the bays; over the ground floor, or from the foot up.
  const from: N = step(hash(seed.add(2)), 0.3).mul(-9).add(0.5), framed: N = is(walls, WALLS.timber).mul(step(from, row.add(0.001))).mul(step(0, y)).mul(step(2, long)).toVar(), q: N = fract(y.div(tall)).mul(tall).toVar(), half: N = bay.mul(0.5);
  const hx: N = fract(x.div(half)).sub(0.5).mul(half), posts: N = within(abs(hx).sub(half.mul(0.5)), 0.085, gx), beams: N = max(within(q, 0.15, gy), max(within(q.sub(tall.mul(0.3)), 0.07, gy), within(q.sub(tall), 0.12, gy)));
  const lean: N = dx.mul(mix(-1, 1, step(0.5, hash(col.add(side))))).mul(tall.mul(0.9).div(bay)).add(tall.mul(0.5)), brace: N = within(q.sub(lean), 0.12, max(gx, gy)).mul(step(0.5, luck.mul(7.7).fract())).mul(not(frame));
  const timber: N = max(max(posts, beams), brace).mul(framed).mul(not(frame)).mul(not(door)).toVar();

  // Rubble in rough courses, no two stones alike; slate in courses of its own.
  const course: N = floor(y.div(0.34)), off: N = x.div(0.62).add(hash(course.add(40)).mul(7)), stone: N = hash(floor(off).add(course.mul(57)).add(300)), joint: N = max(within(abs(fract(off).sub(0.5)).sub(0.5).mul(0.62), 0.025, gx), within(abs(fract(y.div(0.34)).sub(0.5)).sub(0.5).mul(0.34), 0.025, gy)).mul(fine);
  const rubble: N = mix(vec3(0.25, 0.235, 0.21), vec3(0.4, 0.37, 0.32), mix(float(0.5), stone, fine)).mul(not(joint.mul(0.4))).toVar();
  const tile: N = floor(y.div(0.2)), slate: N = mix(vec3(0.07, 0.078, 0.09), vec3(0.115, 0.125, 0.14), mix(float(0.5), hash(floor(x.div(0.24).add(tile.mul(0.5))).add(tile.mul(91)).add(900)), fine)).mul(not(within(fract(y.div(0.2)).sub(0.05).mul(0.2), 0.012, gy).mul(fine).mul(0.5)));

  let c: N = tint.rgb;
  c = mix(c, c.mul(0.35).add(vec3(0.5, 0.48, 0.44)), framed);
  c = mix(c, slate, is(walls, WALLS.slate).mul(step(tall, y)));
  c = mix(c, rubble, max(is(walls, WALLS.stone), ruin));
  // (A plinth of stone, grey under white.)
  c = mix(c, rubble, not(smoothstep(0.45, float(0.45).add(gy), y)).mul(not(ruin)));
  c = mix(c, vec3(0.095, 0.058, 0.036), timber);
  // Sheds: boarded, and a door to most of one's longer sides.
  const boards: N = not(within(fract(x.div(0.22)).sub(0.5).mul(0.22), 0.014, gx).mul(fine).mul(0.45)), gate: N = within(x.sub(long.mul(0.5)), 1.25, gx).mul(within(y.sub(1.05), 1.1, gy)).mul(step(3.1, long)).mul(step(hash(side), 0.55)).mul(shed).mul(step(2.1, eave));
  c = mix(c, c.mul(boards), shed.mul(is(walls, WALLS.plaster)).mul(step(0.5, hash(seed.add(4)))));
  c = mix(c, vec3(0.17, 0.115, 0.075).mul(boards), gate);
  // Doors, and at some of the old houses a wine grower's gate, broad and round over, in a surround of stone.
  const broad: N = step(hash(seed.add(12)), 0.35).mul(step(2.9, bay.add(0.5))).mul(home), hw: N = mix(0.52, 1.15, broad), top: N = mix(float(2.1), float(1.75).add(max(hw.mul(hw).sub(dx.mul(dx)), 0).sqrt().mul(0.6)), broad);
  const way: N = within(dx, hw, gx).mul(not(smoothstep(top, top.add(gy), y))).mul(door).mul(lived), surround: N = within(dx, hw.add(0.17), gx).mul(not(smoothstep(top.add(0.17), top.add(0.17).add(gy), y))).mul(door).mul(lived);
  c = mix(c, mix(vec3(0.72, 0.71, 0.68), vec3(0.34, 0.25, 0.2), broad), surround); c = mix(c, mix(vec3(0.12, 0.085, 0.06), vec3(0.06, 0.11, 0.08), step(0.6, hash(seed.add(21)))).mul(boards), way);
  c = mix(c, mix(vec3(0.07, 0.15, 0.1), vec3(0.25, 0.05, 0.04), step(0.6, hash(seed.add(7)))), shutter);
  c = mix(c, vec3(0.74, 0.74, 0.72), frame.mul(not(glass))); c = mix(c, vec3(0.045, 0.055, 0.07), glass); c = mix(c, vec3(0.7, 0.7, 0.68), bars);
  // A church: tall windows round over down its sides, a tower's sounding holes under its top, and a clock there.
  const tower: N = step(11, eave).mul(step(long, 9)).mul(church), nave: N = church.mul(not(tower)).mul(step(3.2, eave)).mul(step(3.4, long)), cb: N = long.div(max(floor(long.div(3.6)), 1)), cx: N = fract(x.div(cb)).sub(0.5).mul(cb), ch: N = eave.mul(0.72).add(max(float(0.2).sub(cx.mul(cx)), 0).sqrt());
  const lancet: N = within(cx, 0.46, gx).mul(smoothstep(eave.mul(0.28), eave.mul(0.28).add(gy), y)).mul(not(smoothstep(ch, ch.add(gy), y))).mul(nave), tx: N = abs(x.sub(long.mul(0.5))).sub(0.62), bell: N = within(tx, 0.4, gx).mul(within(y.sub(eave.sub(2.1)), 1.0, gy)).mul(tower);
  const r: N = vec2(x.sub(long.mul(0.5)), y.sub(eave.sub(4.6))).length(), face: N = not(smoothstep(0.95, float(0.95).add(gy), r)).mul(tower).mul(step(3.2, long)), ring: N = within(r.sub(0.82), 0.07, gy).add(within(x.sub(long.mul(0.5)), 0.05, gx).mul(within(y.sub(eave.sub(4.25)), 0.35, gy)));
  const quoin: N = within(min(x, long.sub(x)), mix(0.28, 0.45, step(0.5, fract(y.div(0.9)))), gx).mul(church).mul(not(step(eave, y)));
  c = mix(c, rubble.mul(1.15), quoin); c = mix(c, vec3(0.06, 0.07, 0.09), max(lancet, bell)); c = mix(c, vec3(0.035, 0.04, 0.05), face); c = mix(c, vec3(0.62, 0.45, 0.13), face.mul(ring).mul(fine));
  // A wall is dirtier low down and under its eaves darker, where no light comes.
  c = c.mul(mix(0.82, 1, smoothstep(0, 1.6, y))).mul(mix(1, 0.72, smoothstep(eave.sub(0.7), eave, y).mul(not(step(eave.add(0.02), y))).mul(not(ruin))));

  // (Unevenness without a pattern to be seen in it: chance at the corners of a lattice, and eased between.)
  const blot = (a: N, b: N): N => { const i: N = floor(a), j: N = floor(b), e = (t: N): N => t.mul(t).mul(float(3).sub(t.mul(2))), f: N = e(fract(a)), g: N = e(fract(b)), at2 = (p: number, q2: number): N => hash(i.add(p).add(200).add(j.add(q2).add(200).mul(157)).add(seed)); return mix(mix(at2(0, 0), at2(1, 0), f), mix(at2(0, 1), at2(1, 1), f), g); };
  // Roofs: snow, and slate where one is too steep to hold it, or a patch of it has slid.
  const steep: N = varying(attribute('normal', 'vec4').y as N), slid: N = hash(seed.add(33)), patch: N = blot(x.mul(0.7), y.mul(0.45)).mul(0.65).add(blot(x.mul(2.1), y.mul(1.1)).mul(0.35)).sub(0.5), lies: N = smoothstep(-0.035, 0.035, steep.sub(mix(0.44, 0.62, slid.mul(slid))).add(patch.mul(0.22))).toVar(), below: N = not(float(frontFacing as unknown as N));
  const white: N = vec3(0.871, 0.913, 0.977), cover: N = mix(slate, white, lies), skirt: N = mix(vec3(0.1, 0.085, 0.075), white, smoothstep(0.25, 0.3, y));
  c = mix(c, cover, roof); c = mix(c, vec3(0.085, 0.066, 0.052), roof.mul(below)); c = mix(c, mix(tint.rgb, skirt, step(-0.5, y)), rim);
  m.colorNode = c;
  const pane: N = max(glass.mul(not(bars)), lancet).mul(not(max(roof, rim))).toVar();
  m.roughnessNode = mix(float(0.88), float(0.14), pane);
  if (!simple) litAsLand(m, max(roof.mul(lies), rim.mul(step(0.3, y))).mul(not(below)));
  const lit: N = step(hash(col.mul(3).add(row.mul(13)).add(side)), 0.52).mul(smoothstep(0.15, 0.6, housesDusk as unknown as N)), warm: N = mix(0.45, 1.5, hash(col.add(row.mul(5)).add(seed)));
  m.emissiveNode = vec3(1, 0.62, 0.26).mul(pane).mul(lit).mul(warm);
  return m;
}

/** A body as a box on the ground, for what runs into it: as narrow as one fits its foot. */
interface Box { x: number; z: number; c: number; s: number; l: number; b: number; tall: number }
function boxOf(m: Model, ox: number, oz: number): Box | null {
  const foot = m.faces.filter((f) => !f.roof).flatMap((f) => f.corners.map((k) => m.points[k])); if (!foot.length) return null;
  let best: Box | null = null, least = Infinity; const tried = new Set<number>(), tall = Math.max(...foot.map((p) => p[1])) - m.floor;
  for (const f of m.faces) {
    if (f.roof) continue;
    const a = m.points[f.corners[0]], b = m.points[f.corners[1]], d = Math.hypot(b[0] - a[0], b[2] - a[2]); if (d < 0.5) continue;
    const way = Math.round((Math.atan2(b[2] - a[2], b[0] - a[0]) / Math.PI) * 180) % 90; if (tried.has(way)) continue; tried.add(way);
    const c = (b[0] - a[0]) / d, s = (b[2] - a[2]) / d; let u0 = Infinity, u1 = -Infinity, w0 = Infinity, w1 = -Infinity;
    for (const p of foot) { const u = p[0] * c + p[2] * s, w = p[2] * c - p[0] * s; u0 = Math.min(u0, u); u1 = Math.max(u1, u); w0 = Math.min(w0, w); w1 = Math.max(w1, w); }
    const size = (u1 - u0) * (w1 - w0); if (size >= least) continue;
    least = size; const u = (u0 + u1) / 2, w = (w0 + w1) / 2; best = { x: m.x - ox + u * c - w * s, z: m.z - oz + u * s + w * c, c, s, l: (u1 - u0) / 2, b: (w1 - w0) / 2, tall };
  }
  return best;
}

export function makeModels(list: Model[], [ox, oz]: readonly [number, number], simple: boolean): Houses {
  const group = new Group(), reach = simple ? SIMPLE : REACH, paint = paintOf(simple); group.name = 'houses';
  interface Square { x: number; z: number; round: number; small: boolean; of: Model[]; far?: { mesh: Mesh } & Laid; near?: { mesh: Mesh } & Laid }
  const squares = new Map<string, Square>();
  for (const m of list) {
    const small = m.kind === MODEL.shed, i = Math.floor((m.x - ox) / SQUARE), j = Math.floor((m.z - oz) / SQUARE), key = `${i},${j},${small}`;
    (squares.get(key) ?? squares.set(key, { x: (i + 0.5) * SQUARE, z: (j + 0.5) * SQUARE, round: SQUARE * 0.72 + 20, small, of: [] }).get(key)!).of.push(m);
  }
  const all = [...squares.values()], build = (s: Square, edges: boolean) => {
    const made = lay(s.of, ox, oz, s.x, s.z, edges), mesh = new Mesh(made.geometry, paint);
    mesh.position.set(s.x, 0, s.z); mesh.updateMatrix(); mesh.matrixAutoUpdate = false; mesh.receiveShadow = true; mesh.visible = false; mesh.name = edges ? 'houses near' : 'houses far';
    made.geometry.computeBoundingSphere(); if (!made.geometry.boundingSphere) made.geometry.boundingSphere = new Sphere();
    group.add(mesh); return { ...made, mesh };
  };
  const CELL = 48, cells = new Map<number, Box[]>(), key = (i: number, j: number) => (i + 32768) * 65536 + j + 32768, boxes = list.map((m) => boxOf(m, ox, oz)).filter((b): b is Box => !!b), widest = Math.max(0, ...boxes.map((b) => Math.hypot(b.l, b.b)));
  for (const h of boxes) { const k = key(Math.floor(h.x / CELL), Math.floor(h.z / CELL)), l = cells.get(k); if (l) l.push(h); else cells.set(k, [h]); }
  const round = function* (x: number, z: number, r: number) { for (let j = Math.floor((z - r) / CELL); j <= Math.floor((z + r) / CELL); j++) for (let i = Math.floor((x - r) / CELL); i <= Math.floor((x + r) / CELL); i++) yield* cells.get(key(i, j)) ?? []; };
  let shown = 0;
  return {
    group,
    update(from) {
      shown = 0; let laid = 0;
      for (const s of all) {
        const d = Math.max(0, Math.hypot(s.x - from.x, s.z - from.z) - s.round), want = d < (s.small ? reach.small : reach.far), close = want && d < reach.near;
        // (One laid in a frame, so that none is late for it; the one that is there stands in meanwhile. What is well behind is let go.)
        if (close && !s.near && laid < 1) { s.near = build(s, true); laid++; } else if (want && !close && !s.far && !(s.near && d < reach.near * 1.3) && laid < 1) { s.far = build(s, false); laid++; }
        if (s.near && d > reach.near * 1.5 && s.far) { s.near.mesh.removeFromParent(); s.near.geometry.dispose(); s.near = undefined; }
        const use = want ? (close || !s.far ? s.near ?? s.far : s.far) : undefined;
        if (s.near) { s.near.mesh.visible = use === s.near; s.near.mesh.castShadow = d < reach.shade; } if (s.far) s.far.mesh.visible = use === s.far;
        if (use) shown++;
      }
    },
    near(x, z, r) {
      let best: ReturnType<Houses['near']> = null, least = r;
      for (const h of round(x, z, r + widest)) {
        const u = (x - h.x) * h.c + (z - h.z) * h.s, w = -(x - h.x) * h.s + (z - h.z) * h.c, du = Math.abs(u) - h.l, dw = Math.abs(w) - h.b, d = du > 0 && dw > 0 ? Math.hypot(du, dw) : Math.max(du, dw);
        if (d >= least) continue;
        // (As `slopeHouses.ts` has it: out by a side, a trunk as thick as the house, straight in from there; off a corner, a thin one in the corner.)
        const e = Math.min(0.35, h.l, h.b), [cu, cw, thick] = du > 0 && dw > 0 ? [Math.sign(u) * (h.l - e), Math.sign(w) * (h.b - e), e] : du > dw ? [0, w, h.l] : [u, 0, h.b];
        least = d; best = { x: h.x + cu * h.c - cw * h.s, z: h.z + cu * h.s + cw * h.c, r: thick, tall: h.tall, house: true, of: h };
      }
      return best;
    },
    about(x, z, r) { const out = []; for (const h of round(x, z, r + widest)) { const thick = Math.hypot(h.l, h.b); if (Math.hypot(h.x - x, h.z - z) < r + thick) out.push({ x: h.x, z: h.z, r: thick, tall: h.tall }); } return out; },
    stats: () => { const laid = all.flatMap((s) => [s.near, s.far].filter((l) => !!l)); return { houses: list.length, squares: shown, triangles: laid.reduce((n, l) => n + (l!.mesh.visible ? l!.triangles : 0), 0), MB: +(laid.reduce((n, l) => n + l!.bytes, 0) / 1e6).toFixed(2) }; },
    dispose() { for (const s of all) for (const l of [s.near, s.far]) l?.geometry.dispose(); paint.dispose(); group.removeFromParent(); },
  };
}
