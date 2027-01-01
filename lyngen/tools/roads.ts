/**
 * The real roads of a surveyed land (asked: "can you also lay down roads (with thin packed snow only or visible asphalt for paved roads)
 * according to the real data in the game world"): from Statens vegvesen's national road database, NVDB (NLOD 2.0, to be named where they
 * are shown), as fetched into `terrain/<land>/roads/`: `net.json`, the net in segments, and the surfaces (241) and widths (583) laid
 * along it. The main and the county roads have their surface told, and are asphalt where it is; the municipal, private and forest roads
 * have none told, and are taken for ploughed snow. Ferries are left out.
 *
 * And the marked hiking routes (`readTrails`; asked: "also nature hiking paths could have some kind of footpath in the snow for the most
 * meaningful ones?"), from Kartverket's Turrutebasen (CC BY 4.0), `terrain/<land>/trails/Fotrute.gml`: the ones that are named and marked.
 */
import { readFileSync } from 'node:fs';

export interface RoadLine {
  /** E, F, K, P or S as the database has it (European, county, municipal, private, forest), or `G`, for walking and cycling. */
  kind: string; paved: boolean; bridge: boolean;
  /** Through the mountain (asked: "any tunnels worth boring in this world to complete the paved roads?"); and `closed`, where its far end is past the land's edge. */
  tunnel?: boolean; closed?: boolean;
  /** How broad what is driven on is, metres; and its line, metres east and south of the origin, with its height. */
  width: number; points: [number, number, number][];
}

interface Told { from: number; to: number; value: Record<string, string | number> }

export function readRoads(folder: string, [east, north]: [number, number], heightAt: (x: number, z: number) => number, within: (x: number, z: number) => boolean): RoadLine[] {
  const read = (n: string) => JSON.parse(readFileSync(`${folder}/${n}.json`, 'utf8')) as any[];
  const told = (list: any[]) => {
    const by = new Map<number, Told[]>();
    for (const o of list) for (const p of o.lokasjon?.stedfestinger ?? []) {
      const value = Object.fromEntries(o.egenskaper.map((e: any) => [e.navn, e.verdi]));
      by.set(p.veglenkesekvensid, [...(by.get(p.veglenkesekvensid) ?? []), { from: p.startposisjon, to: p.sluttposisjon, value }]);
    }
    return (id: number, at: number) => by.get(id)?.filter((t) => t.from <= at && at <= t.to).map((t) => t.value) ?? [];
  };
  const surface = told(read('surface')), breadth = told(read('width')), USUAL: Record<string, number> = { E: 6.5, F: 5.5, K: 4.5, P: 3.2, S: 3.2, G: 2.4 };
  const pieces: RoadLine[] = [];
  for (const s of read('net')) {
    const walked = /Gang/.test(s.typeVeg), medium = s.geometri.medium;
    if (!walked && !/bilveg|Kanalisert/.test(s.typeVeg) || (walked && medium === 'U') || s.detaljnivå === 'Vegtrase') continue;
    const kind = walked ? 'G' : s.vegsystemreferanse?.vegsystem?.vegkategori ?? 'P', at = (s.startposisjon + s.sluttposisjon) / 2;
    const mass = surface(s.veglenkesekvensid, at).map((v) => String(v['Massetype'] ?? '')).pop() ?? '', w = breadth(s.veglenkesekvensid, at).map((v) => Number(v['Dekkebredde'] ?? v['Vegbredde, totalt'] ?? 0)).filter((v) => v > 2.5).pop();
    // (A dressed surface, tar and chippings over gravel, is a black one too; gravel is not.)
    const paved = /asfalt|overflatebehandling/i.test(mass), bridge = medium === 'L', tunnel = medium === 'U';
    const points = [...String(s.geometri.wkt).matchAll(/(-?[\d.]+) (-?[\d.]+) (-?[\d.]+)/g)].map((m) => [Number(m[1]) - east, north - Number(m[2]), Number(m[3])] as [number, number, number]);
    pieces.push({ kind, paved, bridge, tunnel, width: Math.min(9, w ?? USUAL[kind] ?? 3.2), points });
  }
  return laidRoads(pieces, heightAt, within);
}

/** Roads in pieces, as any source has them, joined, cut to the land and laid on it. A bridge's and a tunnel's points have their own heights. */
export function laidRoads(pieces: RoadLine[], heightAt: (x: number, z: number) => number, within: (x: number, z: number) => boolean): RoadLine[] {
  const lines: RoadLine[] = [];
  for (const p of joined(pieces)) {
    // (Cut where it leaves the land.)
    let part: [number, number, number][] = [];
    const done = () => { if (part.length > 1) lines.push({ ...p, points: part, ...(p.tunnel && part.length < p.points.length ? { closed: true } : {}) }); part = []; };
    for (const q of p.points) if (within(q[0], q[1])) part.push(q); else done();
    done();
  }
  // (By a tunnel's mouth the survey's points are partly the hillside's over it: no higher there than the tunnel's own end is.)
  const mouths = lines.filter((l) => l.tunnel).flatMap((l) => [l.points[0], l.points[l.points.length - 1]]);
  const under = (x: number, z: number) => { let y = heightAt(x, z); for (const m of mouths) { const d = Math.hypot(x - m[0], z - m[1]); if (d < 60) y = Math.min(y, m[2] + 0.3 + Math.max(0, d - 12) * 0.12); } return y; };
  for (const l of lines) if (!l.tunnel) l.points = thinned(l.bridge ? l.points : grounded(l.points, under), 0.25);
  // (A tunnel's ends brought to the height of the roads that meet it there, over its first and last sixty metres.)
  for (const l of lines) if (l.tunnel) {
    const P = l.points, on = [0];
    for (let k = 1; k < P.length; k++) on.push(on[k - 1] + Math.hypot(P[k][0] - P[k - 1][0], P[k][1] - P[k - 1][1]));
    const long = on[on.length - 1], by = [P[0], P[P.length - 1]].map((e) => {
      for (const r of lines) if (!r.tunnel && r.kind === l.kind) for (const q of [r.points[0], r.points[r.points.length - 1]]) if (Math.hypot(q[0] - e[0], q[1] - e[1]) < 1.5) return q[2] - e[2];
      return 0;
    });
    const ease = (d: number) => { const t = Math.max(0, 1 - d / Math.min(60, long / 2)); return t * t * (3 - 2 * t); };
    l.points = thinned(P.map(([x, z, y], k) => [x, z, y + by[0] * ease(on[k]) + by[1] * ease(long - on[k])] as [number, number, number]), 0.1);
  }
  return lines.filter((l) => l.points.length > 1);
}

/** Pieces that go on from one another and are alike, as one: where just two such meet. */
export function joined(pieces: RoadLine[]): RoadLine[] {
  const key = (p: [number, number, number]) => `${Math.round(p[0] * 2)},${Math.round(p[1] * 2)}`, alike = (p: RoadLine) => p.tunnel ? `${p.kind}bored` : `${p.kind}${p.paved}${p.bridge}${Math.round(p.width)}`;
  const ends = new Map<string, number[]>(), used = new Uint8Array(pieces.length);
  pieces.forEach((p, i) => { for (const q of [p.points[0], p.points[p.points.length - 1]]) ends.set(key(q), [...(ends.get(key(q)) ?? []), i]); });
  const out: RoadLine[] = [];
  pieces.forEach((first, i) => {
    if (used[i]) return;
    used[i] = 1;
    let points = first.points.slice();
    for (const turned of [false, true]) {
      if (turned) points.reverse();
      for (;;) {
        const at = key(points[points.length - 1]), here = ends.get(at) ?? [], next = here.length === 2 ? here.find((k) => !used[k] && alike(pieces[k]) === alike(first)) : undefined;
        if (next === undefined) break;
        used[next] = 1;
        const more = pieces[next].points;
        points = points.concat((key(more[0]) === at ? more : more.slice().reverse()).slice(1));
      }
    }
    out.push({ ...first, points });
  });
  return out;
}

/** The road laid on the land as the survey has it, a point every six metres at the most, its heights evened along it: what the database has of them is of many ages. */
export function grounded(points: [number, number, number][], heightAt: (x: number, z: number) => number, REACH = 22, STEP = 6): [number, number, number][] {
  const fine: [number, number, number][] = [];
  points.forEach((p, k) => {
    if (k) { const a = points[k - 1], n = Math.ceil(Math.hypot(p[0] - a[0], p[1] - a[1]) / STEP); for (let i = 1; i < n; i++) { const t = i / n; fine.push([a[0] + (p[0] - a[0]) * t, a[1] + (p[1] - a[1]) * t, 0]); } }
    fine.push([p[0], p[1], 0]);
  });
  const on = [0];
  for (let k = 1; k < fine.length; k++) on.push(on[k - 1] + Math.hypot(fine[k][0] - fine[k - 1][0], fine[k][1] - fine[k - 1][1]));
  const raw = fine.map(([x, z]) => heightAt(x, z));
  return fine.map(([x, z], k) => {
    let sum = 0, all = 0;
    for (const d of [-1, 1]) for (let i = d < 0 ? k : k + 1; i >= 0 && i < fine.length && Math.abs(on[i] - on[k]) < REACH; i += d) { const w = 1 - Math.abs(on[i] - on[k]) / REACH; sum += raw[i] * w; all += w; }
    return [x, z, Math.max(0.9, sum / all)];
  });
}

/** The marked routes on foot, where they are not on a road already: narrow, going up and down as the ground does. */
export function readTrails(file: string, [east, north]: [number, number], heightAt: (x: number, z: number) => number, within: (x: number, z: number) => boolean, roads: RoadLine[]): RoadLine[] {
  const pieces: RoadLine[] = [];
  for (const [m] of readFileSync(file, 'utf8').matchAll(/<app:Fotrute [^]*?<\/app:Fotrute>/g)) {
    if (!/<app:rutenavn>[^<]/.test(m)) continue;
    for (const [, list] of m.matchAll(/<gml:posList>([^<]+)/g)) {
      const v = list.trim().split(/\s+/).map(Number), points: [number, number, number][] = [];
      for (let i = 0; i + 1 < v.length; i += 2) points.push([v[i] - east, north - v[i + 1], 0]);
      pieces.push({ kind: 'T', paved: false, bridge: false, width: 0.9, points });
    }
  }
  return laidTrails(pieces, heightAt, within, roads);
}

/** Paths in pieces, as any source has them, joined and laid on the ground where they are not on a road. */
export function laidTrails(pieces: RoadLine[], heightAt: (x: number, z: number) => number, within: (x: number, z: number) => boolean, roads: RoadLine[]): RoadLine[] {
  const cells = new Set<string>(), key = (x: number, z: number) => `${Math.floor(x / 5)},${Math.floor(z / 5)}`;
  for (const r of roads) if (!r.tunnel) for (let k = 1; k < r.points.length; k++) {
    const [a, b] = [r.points[k - 1], r.points[k]], n = Math.ceil(Math.hypot(b[0] - a[0], b[1] - a[1]) / 3);
    for (let i = 0; i <= n; i++) for (const [p, q] of [[0, 0], [4, 0], [-4, 0], [0, 4], [0, -4]]) cells.add(key(a[0] + ((b[0] - a[0]) * i) / n + p, a[1] + ((b[1] - a[1]) * i) / n + q));
  }
  const out: RoadLine[] = [];
  for (const p of joined(pieces)) {
    let part: [number, number, number][] = [];
    const done = () => { if (part.length > 2) out.push({ ...p, points: thinned(part, 0.18) }); part = []; };
    for (const q of grounded(p.points, heightAt, 5, 3)) if (within(q[0], q[1]) && !cells.has(key(q[0], q[1]))) part.push(q); else done();
    done();
  }
  return out;
}

/** With no more points than keep it within so much of where it is, its height counted. */
export function thinned(p: [number, number, number][], most: number): [number, number, number][] {
  const keep = new Uint8Array(p.length), todo: [number, number][] = [[0, p.length - 1]];
  keep[0] = keep[p.length - 1] = 1;
  while (todo.length) {
    const [a, b] = todo.pop()!, A = p[a], d = [p[b][0] - A[0], p[b][1] - A[1], p[b][2] - A[2]], l2 = d[0] ** 2 + d[1] ** 2 + d[2] ** 2 || 1;
    let far = 0, at = -1;
    for (let k = a + 1; k < b; k++) {
      const t = Math.max(0, Math.min(1, ((p[k][0] - A[0]) * d[0] + (p[k][1] - A[1]) * d[1] + (p[k][2] - A[2]) * d[2]) / l2)), off = Math.hypot(p[k][0] - A[0] - d[0] * t, p[k][1] - A[1] - d[1] * t, (p[k][2] - A[2] - d[2] * t) * 1.5);
      if (off > far) { far = off; at = k; }
    }
    if (far > most) { keep[at] = 1; todo.push([a, at], [at, b]); }
  }
  return p.filter((_, k) => keep[k]);
}

/** As the game reads them (`readRoadFile` in `game/slopeRoads.ts`): each line's points in decimetres, each from the one before. */
export function writeRoads(roads: RoadLine[]): string {
  return JSON.stringify({ roads: roads.map((r) => {
    const out: number[] = [];
    let was = [0, 0, 0];
    for (const p of r.points) { const q = p.map((v) => Math.round(v * 10)); out.push(q[0] - was[0], q[1] - was[1], q[2] - was[2]); was = q; }
    return { k: r.kind, p: r.paved ? 1 : 0, b: r.bridge ? 1 : 0, ...(r.tunnel ? { u: r.closed ? 2 : 1 } : {}), w: Math.round(r.width * 10), d: out };
  }) });
}
