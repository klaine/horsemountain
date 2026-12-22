/**
 * The last minute of the ride, kept to be seen again (asked: "add a replay functionality, for last minute"): what moved, not the picture,
 * so that it can be looked at again from anywhere, slowed, cut and filmed (`slopeFilm.ts`).
 *
 * Kept as the scene itself was, some thirty times a second: of everything in it but the land, which stands still, whatever is not as
 * it was a thirtieth of a second before. So nothing in the game has to know that it is kept, and what is added to it later is kept
 * without a word: a figure's bones, a foe thrown down, each grain of the spray, a parachute's cloth, how dark it was. Once a second
 * all that is seen is kept whole, for the replay to be begun from there. While it is played the ride itself stands still, and all of
 * it is put back as it was after (`leave`).
 */
import { BufferAttribute, type InstancedMesh, type Light, type Material, Matrix4, type Mesh, type Object3D, Quaternion, type Scene, Vector3 } from 'three';

/** A thing followed: what it was when last kept, so that only what has changed is kept again. */
interface Cell {
  o: Object3D; seen: number; shown: boolean; parent: Object3D | null; look: Material | Material[] | null;
  /** Its place, its size, its turn: as last kept; and as they are in the moment played. */
  was: Float64Array; now: Float64Array;
  laid: Float64Array | null; lit: Float64Array | null; count: number; range: number;
  /** An instanced one's places, as last kept, and as played. */
  many: Float32Array | null; playing: Float32Array | null;
  versions: Map<string, number> | null;
}
interface Sheet { cell: Cell; name: string; which: Uint16Array | null; data: Float32Array; count: number }
/** What changed in one moment. */
interface Frame<S> {
  t: number; key: boolean; bytes: number; state: S;
  placed: Cell[]; places: Float64Array; turned: Cell[]; turns: Int16Array; shown: Cell[]; shows: Uint8Array;
  links: [Cell, Object3D | null][]; looks: [Cell, Material | Material[]][]; laid: Cell[]; lays: Float64Array; lit: Cell[]; lights: Float32Array;
  counted: Cell[]; counts: Int32Array; sheets: Sheet[]; mood: Float32Array; eye: Float64Array;
}
/** One of the numbers a picture is made with that belongs to no thing in the scene (how dark it is, how far one sees). */
export interface Mood { value: unknown }
export interface Eye { p: Vector3; q: Quaternion; fov: number }
interface Found { t: number; what: string; at: [number, number, number]; more?: unknown }
export type Event = Found;

const KEY = 1;
const FULL = 32767;
/** How fast anything goes, metres a second, and some over: what is further off than that a moment later was put there, not gone there. (By a length alone, a helicopter went from moment to moment in leaps wherever a frame had been slow.) */
export const GOES_AT_MOST = 100;
type Parts = { toArray?(a: number[] | Float32Array, i: number): unknown; fromArray?(a: ArrayLike<number>, i: number): unknown };
const sizeOf = (v: unknown): number => (typeof v === 'number' ? 1 : v && typeof v === 'object' ? ('w' in v || 'isQuaternion' in v ? 4 : 'z' in v || 'isColor' in v ? 3 : 'y' in v ? 2 : 0) : 0);
/** Every number of its own a thing of the game draws with (its uniforms), whatever it calls them. */
export const moodsOf = (...things: unknown[]): Mood[] => things.flatMap((o) => (o ? Object.values(o as object) : [])).filter((v): v is Mood => !!v && typeof v === 'object' && (v as { isUniformNode?: boolean }).isUniformNode === true && sizeOf((v as Mood).value) > 0);

export class Replay<S> {
  private frames: Frame<S>[] = [];
  readonly events: Event[] = [];
  private cells = new Map<Object3D, Cell>();
  private stamp = 0;
  private clock = 0;
  private due = 0;
  private bytes = 0;
  private lastKey = -Infinity;
  /** While played: the frame shown, and what is to be put back after. */
  private i = -1;
  private undo: (() => void)[] | null = null;
  private saved = new Set<BufferAttribute>();
  private readonly turnBy = new Quaternion();

  /**
   * `roots` are what is followed, as the scene is now (`shallow` ones without what is in them, the land being such); `loose` are those
   * whose shape is laid on as they go and is not kept again and again, only how much of it was drawn: the tracks in the snow.
   */
  constructor(
    private readonly scene: Scene, private readonly skip: () => Set<Object3D>, private readonly shallow: () => Object3D[], private readonly loose: Set<Object3D>,
    private readonly moods: Mood[], private readonly long = 60, private readonly rate = 30, private readonly room = 90e6,
  ) {}

  get from(): number { return this.frames[0]?.t ?? 0; }
  get to(): number { return this.frames[this.frames.length - 1]?.t ?? 0; }
  get length(): number { return this.to - this.from; }
  get playing(): boolean { return !!this.undo; }
  get weight(): { frames: number; bytes: number; cells: number; events: number } { return { frames: this.frames.length, bytes: this.bytes, cells: this.cells.size, events: this.events.length }; }
  /** What takes the most room of what is kept, for finding out what does: megabytes, by thing and array. */
  heaviest(n = 8): string[] {
    const by = new Map<string, number>();
    for (const f of this.frames) for (const s of f.sheets) { const o = s.cell.o, k = `${o.name || o.type}${o.parent?.name ? ` of ${o.parent.name}` : ''} #${o.id} ${s.name || 'places'} ${s.data.length}`; by.set(k, (by.get(k) ?? 0) + s.data.byteLength); }
    return [...by].sort((a, b) => b[1] - a[1]).slice(0, n).map(([k, v]) => `${(v / 1e6).toFixed(2)} ${k}`);
  }
  /** All of it let go of: another land, another run of things. */
  clear(): void { if (this.playing) return; this.frames = []; this.events.length = 0; this.cells.clear(); this.bytes = 0; this.lastKey = -Infinity; this.due = 0; }
  note(what: string, at: Vector3, more?: unknown): void {
    if (this.playing) return;
    this.events.push({ t: this.clock, what, at: [at.x, at.y, at.z], more });
    if (this.events.length > 600) this.events.shift();
  }

  /** A frame of the game gone by, `dt` seconds of the clock on the wall: kept, if it is time to. */
  step(dt: number, eye: Eye, state: () => S): void {
    if (this.playing || dt <= 0) return;
    this.clock += dt;
    if ((this.due -= dt) > 0) return;
    this.due = Math.max(0, this.due + 1 / this.rate);
    this.keep(eye, state());
  }

  // ---------------------------------------------------------------- keeping

  private keep(eye: Eye, state: S): void {
    const key = this.clock - this.lastKey >= KEY, stamp = ++this.stamp;
    if (key) this.lastKey = this.clock;
    const placed: Cell[] = [], places: number[] = [], turned: Cell[] = [], turns: number[] = [], shown: Cell[] = [], shows: number[] = [], links: Frame<S>['links'] = [], looks: Frame<S>['looks'] = [];
    const laid: Cell[] = [], lays: number[] = [], lit: Cell[] = [], lights: number[] = [], counted: Cell[] = [], counts: number[] = [], sheets: Sheet[] = [];
    const walk = (o: Object3D, deep: boolean, loose: boolean) => {
      let c = this.cells.get(o);
      const fresh = !c;
      if (!c) {
        c = { o, seen: 0, shown: false, parent: null, look: null, was: new Float64Array(10), now: new Float64Array(10), laid: null, lit: null, count: -1, range: -1, many: null, playing: null, versions: null };
        this.cells.set(o, c);
      }
      // (Out of sight a while, or new: all of it, whatever it was before.)
      const all = key || fresh || c.seen !== stamp - 1;
      c.seen = stamp;
      if (all || c.parent !== o.parent) { c.parent = o.parent; links.push([c, o.parent]); }
      if (all || c.shown !== o.visible) { c.shown = o.visible; shown.push(c); shows.push(o.visible ? 1 : 0); }
      if (!o.visible) return;
      const w = c.was, p = o.position, s = o.scale, q = o.quaternion;
      if (!o.matrixAutoUpdate) {
        const e = o.matrix.elements;
        let same = !all && !!c.laid;
        if (same) for (let k = 0; k < 16; k++) if (c.laid![k] !== e[k]) { same = false; break; }
        if (!same) { (c.laid ??= new Float64Array(16)).set(e); laid.push(c); for (let k = 0; k < 16; k++) lays.push(e[k]); }
      } else {
        if (all || Math.abs(w[0] - p.x) + Math.abs(w[1] - p.y) + Math.abs(w[2] - p.z) > 1e-5 || Math.abs(w[3] - s.x) + Math.abs(w[4] - s.y) + Math.abs(w[5] - s.z) > 1e-5) {
          w[0] = p.x; w[1] = p.y; w[2] = p.z; w[3] = s.x; w[4] = s.y; w[5] = s.z;
          placed.push(c); places.push(p.x, p.y, p.z, s.x, s.y, s.z);
        }
        if (all || Math.abs(w[6] - q.x) + Math.abs(w[7] - q.y) + Math.abs(w[8] - q.z) + Math.abs(w[9] - q.w) > 4e-5) {
          w[6] = q.x; w[7] = q.y; w[8] = q.z; w[9] = q.w;
          turned.push(c); turns.push(Math.round(q.x * FULL), Math.round(q.y * FULL), Math.round(q.z * FULL), Math.round(q.w * FULL));
        }
      }
      const light = o as Light;
      if (light.isLight) {
        const l = (c.lit ??= new Float64Array(4)), k = light.color;
        if (all || l[0] !== light.intensity || l[1] !== k.r || l[2] !== k.g || l[3] !== k.b) { l[0] = light.intensity; l[1] = k.r; l[2] = k.g; l[3] = k.b; lit.push(c); lights.push(l[0], l[1], l[2], l[3]); }
      }
      const mesh = o as Mesh;
      if (mesh.isMesh) {
        if (all || c.look !== mesh.material) { c.look = mesh.material; looks.push([c, mesh.material]); }
        const many = (o as InstancedMesh).isInstancedMesh ? (o as InstancedMesh) : null, range = mesh.geometry.drawRange.count, n = many ? many.count : range;
        if (all || c.count !== (many ? n : -1) || c.range !== range) { c.count = many ? n : -1; c.range = range; counted.push(c); counts.push(c.count, Number.isFinite(range) ? range : -1); }
        if (!loose) this.shapes(c, mesh, many, all, sheets);
      }
      if (deep) for (const child of o.children) walk(child, true, loose || this.loose.has(child));
    };
    const skip = this.skip();
    for (const o of this.scene.children) if (!skip.has(o)) walk(o, true, this.loose.has(o));
    // (Nor where each tree of the land's woods stands: a phone's, all its firs in two meshes, were thirty megabytes, kept whole each second.)
    for (const o of this.shallow()) walk(o, false, true);
    // (What is no longer in sight: whether it is still in the scene at all. Long gone from it, no more thought of.)
    for (const [o, c] of this.cells) {
      if (c.seen === stamp) continue;
      if (c.parent !== o.parent) { c.parent = o.parent; links.push([c, o.parent]); }
      else if (key) links.push([c, c.parent]);
      if (!o.parent && c.seen < stamp - (this.long + 5) * this.rate) this.cells.delete(o);
    }
    const mood: number[] = [];
    for (const m of this.moods) { if (typeof m.value === 'number') mood.push(m.value); else (m.value as Parts).toArray?.(mood, mood.length); }
    const f: Frame<S> = {
      t: this.clock, key, bytes: 0, state, placed, places: Float64Array.from(places), turned, turns: Int16Array.from(turns), shown, shows: Uint8Array.from(shows), links, looks, laid, lays: Float64Array.from(lays),
      lit, lights: Float32Array.from(lights), counted, counts: Int32Array.from(counts), sheets, mood: Float32Array.from(mood), eye: Float64Array.of(eye.p.x, eye.p.y, eye.p.z, eye.q.x, eye.q.y, eye.q.z, eye.q.w, eye.fov),
    };
    f.bytes = f.places.byteLength + f.turns.byteLength + f.lays.byteLength + f.lights.byteLength + f.counts.byteLength + f.mood.byteLength + 8 * (placed.length + turned.length + shown.length + counted.length) + 48 * (links.length + looks.length) + 400
      + sheets.reduce((n, s) => n + s.data.byteLength + (s.which?.byteLength ?? 0) + 60, 0);
    this.frames.push(f);
    this.bytes += f.bytes;
    // (The oldest let go of, a second at a time: what is left always begins with a moment kept whole.)
    for (;;) {
      const next = this.frames.findIndex((g, k) => k > 0 && g.key);
      if (next < 0 || (this.clock - this.frames[next].t < this.long && this.bytes < this.room)) break;
      for (const g of this.frames.splice(0, next)) this.bytes -= g.bytes;
    }
    while (this.events.length && this.events[0].t < this.from) this.events.shift();
  }

  /** A mesh's shape, and where each of many is, where either has been laid anew. */
  private shapes(c: Cell, mesh: Mesh, many: InstancedMesh | null, all: boolean, sheets: Sheet[]): void {
    const seen = (c.versions ??= new Map<string, number>());
    if (many) {
      const a = many.instanceMatrix, n = many.count, first = !c.many;
      if (first) c.many = new Float32Array(a.array.length);
      if ((all || seen.get('') !== a.version) && n > 0) {
        const src = a.array as Float32Array, was = c.many!, which: number[] = [];
        for (let i = 0; i < n; i++) {
          const k = i * 16;
          let same = !all && !first;
          if (same) for (let j = 0; j < 15; j++) if (was[k + j] !== src[k + j]) { same = false; break; }
          if (!same) which.push(i);
        }
        if (which.length) {
          const data = new Float32Array(which.length * 12);
          which.forEach((i, x) => { for (let col = 0; col < 4; col++) for (let r = 0; r < 3; r++) { data[x * 12 + col * 3 + r] = src[i * 16 + col * 4 + r]; } });
          for (const i of which) was.set(src.subarray(i * 16, i * 16 + 16), i * 16);
          sheets.push({ cell: c, name: '', which: which.length === n ? null : Uint16Array.from(which), data, count: which.length });
        }
      }
      seen.set('', a.version);
    }
    const geometry = mesh.geometry, take = (name: string, a: BufferAttribute, each: boolean) => {
      const before = seen.get(name);
      seen.set(name, a.version);
      // (Never laid anew since it was made: it is as it was.)
      if (before === undefined && a.version < 2) return;
      if (before === a.version && !(all && a.version > 1)) return;
      const n = each && many ? Math.min(a.array.length, many.count * a.itemSize) : a.array.length;
      if (n && n < 24000 && a.array instanceof Float32Array) sheets.push({ cell: c, name, which: null, data: a.array.slice(0, n), count: n });
    };
    for (const name in geometry.attributes) { const a = geometry.attributes[name] as BufferAttribute & { isInstancedBufferAttribute?: boolean }; if (a.isBufferAttribute) take(name, a, !!a.isInstancedBufferAttribute); }
    if (many?.instanceColor) take('*', many.instanceColor, true);
  }

  // ---------------------------------------------------------------- playing

  /** The ride left as it is, to be put back: from here on `show` says how the scene is. */
  enter(): void {
    if (this.undo || !this.frames.length) return;
    const undo: (() => void)[] = (this.undo = []);
    this.saved.clear(); this.i = -1;
    for (const [o, c] of this.cells) {
      const parent = o.parent, visible = o.visible, p = o.position.clone(), q = o.quaternion.clone(), s = o.scale.clone(), m = o.matrixAutoUpdate ? null : o.matrix.clone();
      const mesh = (o as Mesh).isMesh ? (o as Mesh) : null, look = mesh?.material, count = (o as InstancedMesh).count, range = mesh?.geometry.drawRange.count, light = (o as Light).isLight ? (o as Light) : null, power = light?.intensity, colour = light?.color.clone();
      c.playing = null;
      undo.push(() => {
        this.hang(o, parent); o.visible = visible; o.position.copy(p); o.quaternion.copy(q); o.scale.copy(s);
        if (m) { o.matrix.copy(m); o.matrixWorldNeedsUpdate = true; }
        if (mesh) { mesh.material = look!; mesh.geometry.drawRange.count = range!; if ((o as InstancedMesh).isInstancedMesh) (o as InstancedMesh).count = count; }
        if (light) { light.intensity = power!; light.color.copy(colour!); }
        c.playing = null;
      });
    }
    for (const m of this.moods) { if (typeof m.value === 'number') { const v = m.value; undo.push(() => { m.value = v; }); } else { const a: number[] = []; (m.value as Parts).toArray?.(a, 0); undo.push(() => { (m.value as Parts).fromArray?.(a, 0); }); } }
  }
  /** The ride as it was before `enter`. */
  leave(): void {
    if (!this.undo) return;
    const undo = this.undo;
    this.undo = null; this.i = -1;
    for (const f of undo) f();
    this.saved.clear();
    // (All of it kept whole again next, nothing taken for granted.)
    this.lastKey = -Infinity; this.due = 0;
  }
  private hang(o: Object3D, parent: Object3D | null): void {
    if (o.parent === parent) return;
    if (o.parent) { const kids = o.parent.children, k = kids.indexOf(o); if (k >= 0) kids.splice(k, 1); }
    o.parent = parent;
    if (parent && !parent.children.includes(o)) parent.children.push(o);
  }
  /** An array about to be written over: as it is now, put back after. */
  private save(a: BufferAttribute): void {
    if (this.saved.has(a)) return;
    this.saved.add(a);
    const was = a.array.slice();
    this.undo!.push(() => { a.array.set(was); a.clearUpdateRanges(); a.needsUpdate = true; });
  }
  private attribute(c: Cell, name: string): BufferAttribute | null { return (name === '*' ? (c.o as InstancedMesh).instanceColor : ((c.o as Mesh).geometry.attributes[name] as BufferAttribute | undefined)) ?? null; }

  /** What changed in a frame, made so. */
  private commit(f: Frame<S>): void {
    if (f.key) { const there = new Set(f.links.map(([c]) => c)); for (const [o, c] of this.cells) if (!there.has(c)) this.hang(o, null); }
    for (const [c, p] of f.links) this.hang(c.o, p);
    f.shown.forEach((c, k) => { c.o.visible = f.shows[k] === 1; });
    for (const [c, m] of f.looks) (c.o as Mesh).material = m as Material;
    f.placed.forEach((c, k) => { for (let j = 0; j < 6; j++) c.now[j] = f.places[k * 6 + j]; this.put(c); });
    f.turned.forEach((c, k) => { for (let j = 0; j < 4; j++) c.now[6 + j] = f.turns[k * 4 + j] / FULL; this.put(c); });
    f.laid.forEach((c, k) => { c.o.matrix.fromArray(f.lays, k * 16); c.o.matrixWorldNeedsUpdate = true; });
    f.lit.forEach((c, k) => { const l = c.o as Light; l.intensity = f.lights[k * 4]; l.color.setRGB(f.lights[k * 4 + 1], f.lights[k * 4 + 2], f.lights[k * 4 + 3]); });
    f.counted.forEach((c, k) => { if (f.counts[k * 2] >= 0) (c.o as InstancedMesh).count = f.counts[k * 2]; (c.o as Mesh).geometry.drawRange.count = f.counts[k * 2 + 1] < 0 ? Infinity : f.counts[k * 2 + 1]; });
    for (const s of f.sheets) {
      if (s.name === '') this.spread(s, s.cell.playing ??= new Float32Array((s.cell.o as InstancedMesh).instanceMatrix.array as Float32Array), 1);
      else { const a = this.attribute(s.cell, s.name); if (a && a.array.length >= s.data.length) { this.save(a); a.array.set(s.data); a.clearUpdateRanges(); a.needsUpdate = true; } }
    }
  }
  /** A thing's place, size and turn, as they are in the moment played. */
  private put(c: Cell): void { const n = c.now, o = c.o; o.position.set(n[0], n[1], n[2]); o.scale.set(n[3], n[4], n[5]); o.quaternion.set(n[6], n[7], n[8], n[9]).normalize(); }
  /** The places of many written into `out`, or so far (`k`) toward them: not of one that has gone further than anything flies, another in its stead. */
  private spread(s: Sheet, out: Float32Array, k: number): void {
    for (let x = 0; x < s.count; x++) {
      const i = (s.which ? s.which[x] : x) * 16, d = x * 12;
      if (i + 16 > out.length) break;
      if (k < 1 && Math.abs(out[i + 12] - s.data[d + 9]) + Math.abs(out[i + 13] - s.data[d + 10]) + Math.abs(out[i + 14] - s.data[d + 11]) > 2.5) continue;
      for (let col = 0; col < 4; col++) for (let r = 0; r < 3; r++) { const to = s.data[d + col * 3 + r], j = i + col * 4 + r; out[j] = k < 1 ? out[j] + (to - out[j]) * k : to; }
      out[i + 3] = out[i + 7] = out[i + 11] = 0; out[i + 15] = 1;
    }
  }

  private find(t: number): number {
    let lo = 0, hi = this.frames.length - 1;
    while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (this.frames[mid].t <= t) lo = mid; else hi = mid - 1; }
    return lo;
  }
  /** What was kept with the frame at `t`, and with each. */
  stateAt(t: number): S { return this.frames[this.find(t)].state; }
  states(): { t: number; state: S }[] { return this.frames.map((f) => ({ t: f.t, state: f.state })); }
  /** The eye as it was at `t`. */
  eyeAt(t: number, out: Eye): Eye {
    const i = this.find(t), a = this.frames[i], b = this.frames[Math.min(this.frames.length - 1, i + 1)], k = b.t > a.t ? Math.min(1, Math.max(0, (t - a.t) / (b.t - a.t))) : 0;
    out.p.set(a.eye[0], a.eye[1], a.eye[2]); out.q.set(a.eye[3], a.eye[4], a.eye[5], a.eye[6]); out.fov = a.eye[7];
    const to = spareP.set(b.eye[0], b.eye[1], b.eye[2]), turn = spareQ.set(b.eye[3], b.eye[4], b.eye[5], b.eye[6]);
    // (Not across a cut.)
    if (to.distanceTo(out.p) < 4 + GOES_AT_MOST * (b.t - a.t) && Math.abs(turn.dot(out.q)) > 0.97) { out.p.lerp(to, k); out.q.slerp(turn, k); out.fov += (b.eye[7] - out.fov) * k; }
    return out;
  }

  /** The scene as it was at `t`, between the two moments kept about it. */
  show(t: number): void {
    if (!this.undo) return;
    const i = this.find(t);
    if (i !== this.i) {
      let from = this.i + 1;
      if (this.i < 0 || i < this.i || i - this.i > 40) { from = i; while (from > 0 && !this.frames[from].key) from--; }
      for (let k = from; k <= i; k++) this.commit(this.frames[k]);
      this.i = i;
    }
    const a = this.frames[i], b = this.frames[i + 1], k = b ? Math.min(1, Math.max(0, (t - a.t) / (b.t - a.t))) : 0;
    for (const c of this.cells.values()) if (c.playing) { const at = (c.o as InstancedMesh).instanceMatrix; this.save(at); (at.array as Float32Array).set(c.playing); at.clearUpdateRanges(); at.needsUpdate = true; }
    if (b) {
      b.placed.forEach((c, x) => {
        const n = c.now, d = b.places, j = x * 6;
        if (Math.abs(d[j] - n[0]) + Math.abs(d[j + 1] - n[1]) + Math.abs(d[j + 2] - n[2]) > 6 + 1.75 * GOES_AT_MOST * (b.t - a.t)) { this.put(c); return; }
        c.o.position.set(n[0] + (d[j] - n[0]) * k, n[1] + (d[j + 1] - n[1]) * k, n[2] + (d[j + 2] - n[2]) * k);
        c.o.scale.set(n[3] + (d[j + 3] - n[3]) * k, n[4] + (d[j + 4] - n[4]) * k, n[5] + (d[j + 5] - n[5]) * k);
      });
      b.turned.forEach((c, x) => { const j = x * 4, n = c.now; c.o.quaternion.set(n[6], n[7], n[8], n[9]).normalize().slerp(spareQ.set(b.turns[j], b.turns[j + 1], b.turns[j + 2], b.turns[j + 3]).normalize(), k); });
      for (const s of b.sheets) if (s.name === '' && s.cell.playing && k > 0) this.spread(s, (s.cell.o as InstancedMesh).instanceMatrix.array as Float32Array, Math.min(k, 0.999));
    }
    let at = 0;
    const mix = b ? a.mood.map((v, x) => v + (b.mood[x] - v) * k) : a.mood;
    for (const m of this.moods) { const n = sizeOf(m.value); if (typeof m.value === 'number') m.value = mix[at]; else (m.value as Parts).fromArray?.(mix, at); at += n; }
  }

  /**
   * What is turned to the eye (`userData.faces`: snow thrown up, fire, smoke) turned to the eye it is now seen by, having been kept as
   * it was turned to the one it was seen by then.
   */
  face(t: number, eye: Quaternion): void {
    this.eyeAt(t, spareEye);
    this.turnBy.copy(eye).multiply(spareEye.q.invert());
    if (Math.abs(this.turnBy.w) > 0.99999) return;
    turn.makeRotationFromQuaternion(this.turnBy);
    const e = turn.elements;
    for (const c of this.cells.values()) {
      if (!c.o.userData.faces || !c.o.visible) continue;
      if (!(c.o as InstancedMesh).isInstancedMesh) { c.o.quaternion.premultiply(this.turnBy); continue; }
      const at = (c.o as InstancedMesh).instanceMatrix.array as Float32Array;
      for (let i = 0, n = (c.o as InstancedMesh).count * 16; i < n; i += 16) for (let col = 0; col < 12; col += 4) {
        const x = at[i + col], y = at[i + col + 1], z = at[i + col + 2];
        at[i + col] = e[0] * x + e[4] * y + e[8] * z; at[i + col + 1] = e[1] * x + e[5] * y + e[9] * z; at[i + col + 2] = e[2] * x + e[6] * y + e[10] * z;
      }
    }
  }
}
const spareP = new Vector3(), spareQ = new Quaternion(), turn = new Matrix4(), spareEye: Eye = { p: new Vector3(), q: new Quaternion(), fov: 50 };
