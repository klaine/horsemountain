/**
 * The village walked (asked: "The town can also be made walkable and explorable etc if needed", of making the dungeons' side of the
 * game strong: a hub to come back to, its inn, its smithy, a trader, a notice board, the church): its square at the foot where its runs
 * end, by the lake, and its keepers standing out before their doors, as a town's in such a game are, each to be walked up to: the
 * innkeeper at the inn, the smith at his anvil, a trader at a stall in the square, the priest at the church's door; a notice board of
 * bounties in the square; the rack, where the skis are put on again and the horse waits. And villagers walking the street up the
 * valley and back. What one on foot walks into (the houses, the stalls), and where it comes to a keeper (`Town.tread`), the panels and
 * what they offer being the game's (`slope.ts`).
 *
 * Everything here is in the land's frame (the world's, less the run's top), as the village's own houses are (`VillageLook`).
 */
import { AdditiveBlending, type BufferAttribute, BufferGeometry, BoxGeometry, CylinderGeometry, DoubleSide, Group, InstancedMesh, type Light, Matrix4, Mesh, MeshStandardMaterial, PlaneGeometry, Quaternion, Vector3, CanvasTexture, SRGBColorSpace } from 'three';
import { MeshBasicNodeMaterial, MeshStandardNodeMaterial } from 'three/webgpu';
import { attribute, float, lights as tslLights, positionWorld, select, sin, texture, time, uv, vec3 } from 'three/tsl';
import { Rng } from '../src/core/rng';
import { Folk } from './slopeFolk';
import { type PropKind, Props } from './slopeProps';
import { paintsOf, STUFF_LOOK, STUFF_PAINT, themePaints } from './slopeDungeon';

type V3 = ReturnType<typeof vec3>;

/** The places in the town walked up to. */
export type Station = 'inn' | 'smith' | 'trader' | 'church' | 'board' | 'rack';
/** A house of the village as `VillageLook.list` gives it, in the land's frame: where, how high its floor, how broad and deep, which way its front faces. */
export interface TownHouse { style: string; x: number; z: number; y: number; w: number; d: number; turn: number }
/** What came of a step through the town: a keeper (or the board, or the rack) come up to. */
export type TownEvent = { kind: 'station'; at: Station; name: string };

/** How near one must come to a station for its keeper to speak (metres), and how far away again before they will a second time. */
const NEAR = 2.4, AWAY = 5;

export class Town {
  readonly group = new Group();
  /** The square, at the village's foot; the way up the street from it, and across it; the way the view from above is turned. */
  readonly square: Vector3;
  readonly yaw: number;
  /** Each station: what, its name as said, where one stands to be spoken to, its keeper (none for the board and the rack), and whether come to and not yet left. */
  readonly stations: { kind: Station; name: string; at: Vector3; keeper: Folk | null; met: boolean }[] = [];
  /** The rooms walked into, and the group they are drawn in (apart from the town's, the land not drawn while one is walked). */
  readonly rooms: Record<RoomKind, Interior>;
  readonly roomsGroup = new Group();
  /** Where a horse is left while its rider walks the town: by the rack. */
  readonly post: { x: number; z: number; heading: number };
  /** What stands in the way of one walking: round, (x, z, r). */
  private readonly posts: [number, number, number][] = [];
  private readonly walkers: { folk: Folk; path: Vector3[]; at: number; pace: number; dir: number }[] = [];

  constructor(
    private readonly houses: TownHouse[],
    foot: { x: number; z: number },
    street: { x: number; z: number }[],
    private readonly ground: (x: number, z: number) => number,
    private readonly wallOf: (x: number, z: number, y: number, r: number) => { nx: number; nz: number; into: number } | null,
    seed: string,
    lights: Light[] = [],
  ) {
    this.group.name = 'town';
    const rng = new Rng(`town ${seed}`);
    // (Up the street from the foot, the way its first stretch goes; across it, to its left.)
    const s0 = street[0] ?? foot, s1 = street[Math.min(3, street.length - 1)] ?? { x: foot.x + 1, z: foot.z };
    const ul = Math.hypot(s1.x - s0.x, s1.z - s0.z) || 1, u = new Vector3((s1.x - s0.x) / ul, 0, (s1.z - s0.z) / ul), v = new Vector3(u.z, 0, -u.x);
    // (Some way up the street from the foot itself, where the runs end and their finish is marked.)
    this.square = this.clearSpot(new Vector3(foot.x, 0, foot.z).addScaledVector(u, 30), 9);
    this.square.y = ground(this.square.x, this.square.z);
    this.yaw = Math.atan2(u.x, u.z) + Math.PI / 4;
    const at = (du: number, dv: number) => { const p = this.square.clone().addScaledVector(u, du).addScaledVector(v, dv); p.y = ground(p.x, p.z); return p; };
    const props = new Props(), put = (k: PropKind, p: Vector3, yaw = 0, scale = 1, r = -1) => { const reach = props.put(k, p.clone().setY(ground(p.x, p.z)), yaw, scale); if (r !== 0) this.posts.push([p.x, p.z, r > 0 ? r : reach]); };
    const facing = (dir: Vector3) => Math.atan2(dir.x, dir.z);
    const outdoor = new MeshStandardNodeMaterial({ vertexColors: true, roughness: 0.92 });
    const keeper = (look: { robe: number; hood?: number; skin?: number }, p: Vector3, face: number) => {
      const f = new Folk(look, 'stand', outdoor);
      f.group.position.copy(p).setY(ground(p.x, p.z));
      f.group.rotation.y = face;
      this.group.add(f.group);
      this.posts.push([p.x, p.z, 0.45]);
      return f;
    };
    // The square: the rack and the post by it; the trader's stall across the street from the notice board.
    const rack = at(-3, 5);
    put('workbench', rack, facing(u), 1, 1.1);
    this.post = { x: rack.x + u.x * 2.5, z: rack.z + u.z * 2.5, heading: facing(v.clone().negate()) };
    this.stations.push({ kind: 'rack', name: 'The ski rack', at: rack.clone().addScaledVector(v, -1.6), keeper: null, met: false });
    const stall = at(7, 6.5);
    put('tent', stall, facing(v.clone().negate()), 1, 1.7);
    put('table', stall.clone().addScaledVector(v, -1.6), facing(v), 1);
    for (const [k, du] of [['crate', -1.6], ['barrel', 1.7], ['sack', 2.3], ['amphora', -2.4]] as [PropKind, number][]) put(k, stall.clone().addScaledVector(u, du).addScaledVector(v, -0.8), rng.range(0, 6.3));
    put('pots', stall.clone().addScaledVector(v, -1.6).setY(0), 0, 0.8, 0);
    const trader = keeper({ robe: 0x2e6b6b, hood: 0xa8392c, skin: 0xd0a080 }, stall.clone().addScaledVector(v, -0.4), facing(v.clone().negate()));
    this.stations.push({ kind: 'trader', name: 'Ylva the trader', at: stall.clone().addScaledVector(v, -3.2), keeper: trader, met: false });
    const board = at(7, -6);
    this.addBoard(board, facing(v));
    this.posts.push([board.x, board.z, 1.1]);
    this.stations.push({ kind: 'board', name: 'The notice board', at: board.clone().addScaledVector(v, 1.8), keeper: null, met: false });
    // The houses: the inn, the nearest timber house to the square; the smithy, the nearest other house; the church.
    const near = (h: TownHouse) => Math.hypot(h.x - this.square.x, h.z - this.square.z);
    const sorted = [...houses].sort((a, b) => near(a) - near(b)), church = houses.find((h) => h.style === 'chapel');
    const inn = sorted.find((h) => h.style === 'timber') ?? sorted.find((h) => h !== church), smithy = sorted.find((h) => h !== inn && h !== church);
    const door = (h: TownHouse, out: number) => { const f = new Vector3(Math.cos(h.turn), 0, Math.sin(h.turn)), p = new Vector3(h.x, 0, h.z).addScaledVector(f, h.d / 2 + out); p.y = ground(p.x, p.z); return { p, f, side: new Vector3(f.z, 0, -f.x) }; };
    if (inn) {
      const d = door(inn, 1.1);
      put('bench', d.p.clone().addScaledVector(d.side, 1.8).addScaledVector(d.f, 0.3), facing(d.f) + Math.PI / 2, 1);
      put('barrel', d.p.clone().addScaledVector(d.side, -1.7), rng.range(0, 6.3));
      put('lantern', d.p.clone().addScaledVector(d.side, -1.7).setY(0), 0, 1, 0);
      // (Its keeper within: its door walked up to, its room come into, `rooms`.)
      this.stations.push({ kind: 'inn', name: 'Brannoc at the Frozen Hoof', at: d.p.clone().addScaledVector(d.f, 0.4), keeper: null, met: false });
    }
    if (smithy) {
      const d = door(smithy, 2.2), forge = d.p.clone().addScaledVector(d.side, 2.4);
      put('anvil', d.p.clone().addScaledVector(d.side, 0.9), facing(d.side), 1);
      put('cookingFire', forge, 0, 1.2);
      put('grindstone', d.p.clone().addScaledVector(d.side, -1.6), facing(d.f), 1);
      put('toolRack', d.p.clone().addScaledVector(d.f, -1.5).addScaledVector(d.side, -0.4), facing(d.f), 1, 0.5);
      const k = keeper({ robe: 0x3c3028, hood: 0x2a221c, skin: 0xc09070 }, d.p.clone().addScaledVector(d.side, -0.2), facing(d.f));
      this.stations.push({ kind: 'smith', name: 'Hrafn the smith', at: d.p.clone().addScaledVector(d.f, 1.6), keeper: k, met: false });
    }
    if (church) {
      const d = door(church, 1.2);
      for (const sgn of [-1, 1]) put('standingTorch', d.p.clone().addScaledVector(d.side, sgn * 1.9), 0, 1, 0.3);
      this.stations.push({ kind: 'church', name: 'Mother Edda at the church', at: d.p.clone().addScaledVector(d.f, 0.4), keeper: null, met: false });
    }
    this.drawProps(props);
    // The rooms walked into, laid deep under the square, apart: the inn's, the church's.
    const below = this.square.clone().setY(this.square.y - 34);
    this.rooms = { inn: new Interior('inn', below.clone(), lights, seed), church: new Interior('church', below.clone().addScaledVector(u, 30), lights, seed) };
    this.roomsGroup.add(this.rooms.inn.group, this.rooms.church.group);
    // Villagers, walking the street up the valley and back, each at its own pace, and across the square.
    const path = street.map((p) => new Vector3(p.x, 0, p.z));
    const looks = [{ robe: 0x5a4a6a, hood: 0x3a3048 }, { robe: 0x6a3a2a, hood: 0xc8b890 }, { robe: 0x3a5a3a, hood: 0x2a3a28 }, { robe: 0x8a7a5a, hood: 0x6a5a3a }, { robe: 0x2a3a5a, hood: 0xa04030 }];
    if (path.length >= 2) looks.forEach((look, i) => {
      const f = new Folk(look, 'stand', outdoor);
      this.group.add(f.group);
      this.walkers.push({ folk: f, path, at: rng.range(0, Math.min(path.length - 1, 10)), pace: rng.range(0.9, 1.4), dir: i % 2 ? 1 : -1 });
    });
  }

  /** A spot near `p` at least `clear` metres from every house, looked for round it. */
  private clearSpot(p: Vector3, clear: number): Vector3 {
    const ok = (q: Vector3) => this.houses.every((h) => Math.hypot(q.x - h.x, q.z - h.z) > Math.max(h.w, h.d) / 2 + clear);
    if (ok(p)) return p;
    for (let r = 2; r <= 30; r += 2) for (let a = 0; a < 12; a++) { const q = p.clone().add(new Vector3(Math.cos((a / 12) * Math.PI * 2) * r, 0, Math.sin((a / 12) * Math.PI * 2) * r)); if (ok(q)) return q; }
    return p;
  }

  /** The notice board: two posts, a board with a little roof over it, and notices pinned to it. */
  private addBoard(p: Vector3, yaw: number): void {
    const g = new Group(), P = paintsOf(), wood = new MeshStandardNodeMaterial({ map: P.wood.map, color: 0x8a6a4a, roughness: 0.9 });
    for (const s of [-0.9, 0.9]) { const post = new Mesh(new CylinderGeometry(0.07, 0.08, 2.3, 6).translate(0, 1.15, 0), wood); post.position.x = s; g.add(post); }
    const back = new Mesh(new BoxGeometry(1.9, 1.1, 0.06).translate(0, 1.45, 0), wood);
    const roof = new Mesh(new BoxGeometry(2.2, 0.06, 0.6).translate(0, 2.18, 0.05), wood);
    roof.rotation.x = 0.25;
    g.add(back, roof);
    const c = document.createElement('canvas');
    c.width = 256; c.height = 128;
    const x = c.getContext('2d')!, r = new Rng('notices');
    for (let i = 0; i < 6; i++) {
      x.save(); x.translate(20 + (i % 3) * 78 + r.range(0, 10), 10 + Math.floor(i / 3) * 58 + r.range(0, 6)); x.rotate(r.range(-0.08, 0.08));
      x.fillStyle = ['#efe6cf', '#e6dcc0', '#f4ecd8'][i % 3]; x.fillRect(0, 0, 60, 48);
      x.fillStyle = 'rgba(60,40,20,.65)'; for (let l = 0; l < 5; l++) x.fillRect(6, 8 + l * 8, 30 + r.range(0, 18), 2);
      x.fillStyle = '#a0281e'; x.beginPath(); x.arc(30, 3, 3, 0, Math.PI * 2); x.fill();
      x.restore();
    }
    const t = new CanvasTexture(c);
    t.colorSpace = SRGBColorSpace;
    const notes = new Mesh(new PlaneGeometry(1.8, 0.95).translate(0, 1.45, 0.035), new MeshStandardMaterial({ map: t, roughness: 0.95, transparent: true }));
    g.add(notes);
    g.position.copy(p).setY(this.ground(p.x, p.z));
    g.rotation.y = yaw;
    g.traverse((o) => { o.castShadow = o.receiveShadow = true; });
    this.group.add(g);
  }

  /** The props laid, drawn as the dungeon's are made but lit as the land is (the day, the sun's shadows). */
  private drawProps(props: Props): void {
    const P = paintsOf();
    for (const { stuff, shape, at } of props.parts()) {
      const paint = STUFF_PAINT[stuff], m = new MeshStandardNodeMaterial({ vertexColors: true, ...STUFF_LOOK[stuff] });
      if (paint) { m.map = P[paint].map; m.normalMap = P[paint].normal; }
      const mesh = new InstancedMesh(shape as BufferGeometry, m, at.length);
      at.forEach((x, i) => mesh.setMatrixAt(i, x));
      mesh.castShadow = mesh.receiveShadow = true;
      this.group.add(mesh);
    }
    // (The flames they hold, the forge's and the torches': two tongues of fire across each other, added to what is behind.)
    const flames = props.flames();
    if (!flames.length) return;
    const fire = new MeshBasicNodeMaterial({ map: P.flame, transparent: true, depthWrite: false, blending: AdditiveBlending, side: DoubleSide });
    fire.colorNode = (texture(P.flame, uv()).rgb as unknown as ReturnType<typeof vec3>).mul(vec3(2.2, 1.5, 1.0)).mul(sin(time.mul(9)).mul(0.08).add(0.92));
    const shape = new PlaneGeometry(1, 1).translate(0, 0.42, 0), m = new InstancedMesh(shape, fire, flames.length * 2), q = new Quaternion(), M = new Matrix4();
    flames.forEach((f, i) => { for (const k of [0, 1]) { q.setFromAxisAngle(new Vector3(0, 1, 0), k * Math.PI / 2); const size = 0.35 + 0.9 * f.power; m.setMatrixAt(i * 2 + k, M.compose(f.at.clone().setY(f.at.y - 0.05), q, new Vector3(size * 0.55, size, 1))); } });
    this.group.add(m);
  }

  /**
   * One on foot `r` across its middle moved from (`x`, `z`) toward (`tx`, `tz`), `y` high: as far as the houses and what stands in the
   * square let it, sliding along a wall rather than stopped by it; and kept within two hundred metres of the square.
   */
  walk(x: number, z: number, tx: number, tz: number, r: number, y: number): [number, number] {
    const free = (px: number, pz: number) => !this.wallOf(px, pz, y, r) && this.posts.every(([a, b, q]) => Math.hypot(px - a, pz - b) > q + r) && Math.hypot(px - this.square.x, pz - this.square.z) < 200;
    if (free(tx, tz)) return [tx, tz];
    if (free(tx, z)) return [tx, z];
    if (free(x, tz)) return [x, tz];
    return free(x, z) ? [x, z] : [tx, tz];
  }

  /** What one on foot at (`x`, `z`) comes to: each station once as it is come up to, again only once it has been left. */
  tread(x: number, z: number): TownEvent[] {
    const out: TownEvent[] = [];
    for (const s of this.stations) {
      const d = Math.hypot(x - s.at.x, z - s.at.z);
      if (!s.met && d < NEAR) { s.met = true; out.push({ kind: 'station', at: s.kind, name: s.name }); }
      else if (s.met && d > AWAY) s.met = false;
    }
    return out;
  }
  /**
   * Where a foe of a raid on the village comes from, for one at (`x`, `z`): out of the dusk some twelve to twenty metres off, along the street
   * or across the square, clear of the houses; none if nowhere near is.
   */
  raidFrom(rng: Rng, x: number, z: number): { x: number; z: number } | null {
    for (let k = 0; k < 16; k++) {
      const a = rng.range(0, Math.PI * 2), r = rng.range(12, 20), p = new Vector3(x + Math.cos(a) * r, 0, z + Math.sin(a) * r);
      if (this.houses.every((h) => Math.hypot(p.x - h.x, p.z - h.z) > Math.max(h.w, h.d) / 2 + 3) && Math.hypot(p.x - this.square.x, p.z - this.square.z) < 120) return { x: p.x, z: p.z };
    }
    return null;
  }
  /** The villagers in the street, or indoors (a raid on). */
  set indoors(on: boolean) { for (const w of this.walkers) w.folk.group.visible = !on; }
  /** Each station let go of, as if walked away from (the town come into again). */
  forget(): void { for (const s of this.stations) s.met = false; }

  /** A moment on: the keepers breathing and turning to one who comes near (`me`, in the land); the villagers walking the street. */
  update(dt: number, seconds: number, me: Vector3 | null): void {
    for (const s of this.stations) s.keeper?.update(dt, seconds, me);
    for (const w of this.walkers) {
      const n = w.path.length - 1;
      w.at += (w.dir * w.pace * dt) / Math.max(0.5, w.path[Math.min(n, Math.floor(w.at) + 1)].distanceTo(w.path[Math.floor(w.at)]) || 1);
      if (w.at >= n) { w.at = n - 0.001; w.dir = -1; }
      if (w.at <= 0) { w.at = 0; w.dir = 1; }
      const k = Math.floor(w.at), a = w.path[k], b = w.path[Math.min(n, k + 1)], p = a.clone().lerp(b, w.at - k);
      // (Kept to their own side of the street, as people keep to the right.)
      const along = b.clone().sub(a).normalize().multiplyScalar(w.dir), side = new Vector3(along.z, 0, -along.x);
      p.addScaledVector(side, -1.6);
      p.y = this.ground(p.x, p.z) + 0.03 * Math.abs(Math.sin(seconds * 6 * w.pace));
      w.folk.group.position.copy(p);
      w.folk.group.rotation.y = Math.atan2(along.x, along.z);
      w.folk.update(dt, seconds, me);
    }
  }
  dispose(): void { this.group.removeFromParent(); }
}

/** The rooms walked into out of the town: the inn's and the church's. */
export type RoomKind = 'inn' | 'church';
/** What came of a step through a room: its keeper come up to; its door (out); the crypt's stair (the church's, once open). */
export type RoomEvent = { kind: 'keeper' | 'door' | 'stair' };

/**
 * A room walked into out of the town (asked, of the town's keepers standing out before their doors: "continue with those", proper
 * interiors): the inn's, a long low room of boards, its hearth burning at its back, a counter along one side with the innkeeper behind
 * it and barrels and shelves behind him, tables with villagers sat at them; or the church's, a nave of stone, pews down it, the altar on
 * its dais at its end with candles burning, the priest by it, and, once the crypt is open, the stair down to it in the floor.
 *
 * Laid deep under the village (`at`, its floor's middle, in the land's frame), out of the land's way, the land not drawn while it is
 * walked (`slope.ts`); lit by the light carried in, and the light the dungeons' fire is given, set on its hearth or its candles
 * (`fire`). Its front, with its door, at its own -z; its keeper, its door and its stair where one stands to come to them.
 */
export class Interior {
  readonly group = new Group();
  readonly w: number;
  readonly d: number;
  readonly keeper: Folk;
  readonly keeperAt: Vector3;
  readonly door: Vector3;
  readonly stair: Vector3 | null = null;
  /** Where its fire's light stands, and how strong it is. */
  readonly fire: Vector3;
  readonly firePower: number;
  private readonly posts: [number, number, number][] = [];
  private readonly sitting: Folk[] = [];
  private readonly stairMesh: Mesh | null = null;
  private met = { keeper: false, door: true, stair: false };

  constructor(readonly kind: RoomKind, readonly at: Vector3, lights: Light[], seed: string) {
    const P = paintsOf(), rng = new Rng(`${kind} ${seed}`), inn = kind === 'inn';
    this.w = inn ? 11 : 9; this.d = inn ? 9 : 15;
    const w = this.w, d = this.d, H = inn ? 3.4 : 6.5, y = at.y;
    // (Lit by the lights given, the lantern, the fire and those that move; and a little of itself, warm, that its corners are not black.)
    const litOf = (m: MeshStandardNodeMaterial, warmth: number) => {
      m.lightsNode = lights.length ? tslLights(lights) : m.lightsNode;
      const base = (m.map ? (texture(m.map, uv()).rgb as unknown as V3).mul(vec3(m.color.r, m.color.g, m.color.b)) : vec3(m.color.r, m.color.g, m.color.b)) as unknown as V3;
      m.emissiveNode = base.mul(vec3(warmth, warmth * 0.8, warmth * 0.62));
      return m;
    };
    const T = paintsOf(), stone = themePaints('temple');
    const wallM = litOf(new MeshStandardNodeMaterial(inn ? { map: T.wood.map, normalMap: T.wood.normal, color: 0xc49a70, roughness: 0.85 } : { map: stone.wall.map, normalMap: stone.wall.normal, roughness: 0.9 }), inn ? 0.3 : 0.16);
    const floorM = litOf(new MeshStandardNodeMaterial(inn ? { map: T.wood.map, normalMap: T.wood.normal, color: 0xa07a54, roughness: 0.8 } : { map: stone.floor.map, normalMap: stone.floor.normal, roughness: 0.85 }), inn ? 0.26 : 0.14);
    // (Seen from above, as a dungeon's are: its walls cut away over a height above its floor, that what is in it is seen.)
    wallM.opacityNode = select(positionWorld.y.greaterThan(y + 2.6), float(0), float(1));
    wallM.alphaTestNode = float(0.5);
    const uvScale = (g: BufferGeometry, su: number, sv: number) => { const u = g.getAttribute('uv') as BufferAttribute; for (let k = 0; k < u.count; k++) u.setXY(k, u.getX(k) * su, u.getY(k) * sv); return g; };
    const floor = new Mesh(uvScale(new PlaneGeometry(w, d).rotateX(-Math.PI / 2), w / 2, d / 2), floorM);
    floor.position.set(at.x, y, at.z);
    floor.receiveShadow = true;
    this.group.add(floor);
    // (Its walls, each a box, the front's with the doorway left open in its middle.)
    const wall = (cx: number, cz: number, lx: number, lz: number) => { const m = new Mesh(uvScale(new BoxGeometry(lx, H, lz), Math.max(lx, lz) / 2, H / 2), wallM); m.position.set(at.x + cx, y + H / 2, at.z + cz); m.receiveShadow = m.castShadow = true; this.group.add(m); };
    const t = 0.3, dw = 1.6;
    wall(0, d / 2 + t / 2, w + 2 * t, t);
    wall(-w / 2 - t / 2, 0, t, d);
    wall(w / 2 + t / 2, 0, t, d);
    wall(-(w / 2 + dw / 2) / 2 - dw / 4, -d / 2 - t / 2, w / 2 - dw / 2 + t, t);
    wall((w / 2 + dw / 2) / 2 + dw / 4, -d / 2 - t / 2, w / 2 - dw / 2 + t, t);
    // (The doorway's dark, the day beyond it not drawn: a door standing open onto the street.)
    const out = new Mesh(new PlaneGeometry(dw, 2.3), new MeshBasicNodeMaterial({ color: 0xd8e0ea }));
    out.position.set(at.x, y + 1.15, at.z - d / 2 - t - 0.01);
    this.group.add(out);
    this.door = new Vector3(at.x, y, at.z - d / 2 + 0.8);
    const props = new Props(), put = (k: PropKind, x: number, z: number, yaw = 0, scale: number | [number, number, number] = 1, py = 0, block = true) => {
      const r = props.put(k, new Vector3(at.x + x, y + py, at.z + z), yaw, scale);
      if (block && r > 0) this.posts.push([at.x + x, at.z + z, r]);
    };
    const folkM = litOf(new MeshStandardNodeMaterial({ vertexColors: true, roughness: 0.9 }), 0.0);
    folkM.emissiveNode = (attribute('color', 'vec3') as unknown as V3).mul(0.14);
    const sit = (look: { robe: number; hood?: number }, x: number, z: number, yaw: number) => {
      const f = new Folk(look, 'sit', folkM);
      f.group.position.set(at.x + x, y - 0.06, at.z + z);
      f.group.rotation.y = yaw;
      this.group.add(f.group);
      this.sitting.push(f);
      this.posts.push([at.x + x, at.z + z, 0.4]);
    };
    if (inn) {
      // The hearth at the back; the counter down the right, the innkeeper behind it, his barrels and shelves behind him; tables.
      put('cookingFire', 0, d / 2 - 0.9, 0, 1.3);
      put('firewood', 1.5, d / 2 - 0.5, 0, 1);
      put('rug', 0, d / 2 - 2.6, 0, 1, 0, false);
      for (let k = 0; k < 3; k++) put('table', w / 2 - 2.0, -d / 2 + 2.6 + k * 1.6, Math.PI / 2, [1, 1.15, 0.6]);
      for (let k = 0; k < 4; k++) put(k % 2 ? 'barrel' : 'barrel', w / 2 - 0.5, -d / 2 + 2.2 + k * 1.1, rng.range(0, 6.3));
      put('jarShelf', w / 2 - 0.25, d / 2 - 1.2, -Math.PI / 2, 1, 0, false);
      put('lantern', w / 2 - 2.0, -d / 2 + 4.2, 0, 1, 0.82, false);
      this.keeperAt = new Vector3(at.x + w / 2 - 1.2, y, at.z - d / 2 + 4.2);
      for (const [x, z] of [[-2.8, -1.2], [-2.8, 2.2], [0.4, 0.6]] as [number, number][]) {
        put('table', x, z, rng.range(-0.2, 0.2), [0.7, 1, 1]);
        put('lantern', x + 0.3, z, 0, 0.8, 0.82, false);
        put('candlestick', x - 0.35, z + 0.1, 0, 1, 0.82, false);
      }
      const looks = [{ robe: 0x5a4a6a, hood: 0x3a3048 }, { robe: 0x6a3a2a, hood: 0xc8b890 }, { robe: 0x3a5a3a, hood: 0x2a3a28 }, { robe: 0x2a3a5a, hood: 0xa04030 }];
      sit(looks[0], -2.8, -2.2, 0); sit(looks[1], -2.8, -0.2, Math.PI); sit(looks[2], -2.8, 3.2, Math.PI); sit(looks[3], 1.5, 0.6, -Math.PI / 2);
      put('stool', -2.8, 1.2, 0); put('stool', -0.6, 0.6, 0);
      this.fire = new Vector3(at.x, y + 1.6, at.z + d / 2 - 2.0); this.firePower = 14;
    } else {
      // The nave: pews down either side of the aisle; the altar on its dais at the far end, candles, banners; the crypt's stair beside it.
      put('dais', 0, d / 2 - 2.2, Math.PI, [1.3, 1, 0.9]);
      put('altar', 0, d / 2 - 1.8, Math.PI, 1, 0.34);
      for (let k = 0; k < 5; k++) put('candlestick', -0.7 + k * 0.35, d / 2 - 1.8, 0, 1, 1.32, false);
      for (const s of [-1, 1]) { put('candelabrum', s * 1.9, d / 2 - 2.6, Math.PI, 1); put('banner', s * (w / 2 - 0.05), d / 2 - 3.5, s > 0 ? -Math.PI / 2 : Math.PI / 2, 1, 0, false); }
      for (let k = 0; k < 5; k++) for (const s of [-1, 1]) put('bench', s * 2.3, -d / 2 + 3 + k * 1.8, 0, [1.25, 1, 1]);
      this.keeperAt = new Vector3(at.x - 1.6, y, at.z + d / 2 - 3.6);
      for (const [x, z, look] of [[-2.3, -d / 2 + 4.6, { robe: 0x6a3a2a, hood: 0xc8b890 }], [2.3, -d / 2 + 8.2, { robe: 0x2a3a5a, hood: 0x3a4a6a }]] as [number, number, { robe: number; hood: number }][]) sit(look, x, z + 0.35, Math.PI);
      this.fire = new Vector3(at.x, y + 2.2, at.z + d / 2 - 2.2); this.firePower = 6;
      // (The crypt's stair: a dark well in the floor by the altar, shown once it is open.)
      this.stair = new Vector3(at.x + 2.8, y, at.z + d / 2 - 4.8);
      const well = new Mesh(new PlaneGeometry(1.4, 2.2).rotateX(-Math.PI / 2), new MeshBasicNodeMaterial({ color: 0x050505 }));
      well.position.copy(this.stair).setY(y + 0.012);
      well.visible = false;
      this.group.add(well);
      this.stairMesh = well;
    }
    this.keeper = new Folk(inn ? { robe: 0x7a5a3a, hood: 0xd8cbb0, skin: 0xd4a888 } : { robe: 0x1c1c22, hood: 0xe6e2d8, skin: 0xd4b098 }, 'stand', folkM);
    this.keeper.group.position.copy(this.keeperAt);
    this.keeper.group.rotation.y = inn ? -Math.PI / 2 : Math.PI;
    this.group.add(this.keeper.group);
    this.posts.push([this.keeperAt.x, this.keeperAt.z, 0.45]);
    // (Where one stands to speak to the keeper: before them, across the counter, or before the altar's step.)
    this.keeperAt = inn ? this.keeperAt.clone().add(new Vector3(-1.6, 0, 0)) : this.keeperAt.clone().add(new Vector3(0, 0, -1.6));
    for (const { stuff, shape, at: list } of props.parts()) {
      const paint = STUFF_PAINT[stuff], m = new MeshStandardNodeMaterial({ vertexColors: true, ...STUFF_LOOK[stuff] });
      if (paint) { m.map = P[paint].map; m.normalMap = P[paint].normal; }
      litOf(m, 0.12);
      m.emissiveNode = (m.map ? (texture(m.map, uv()).rgb as unknown as V3).mul(attribute('color', 'vec3') as unknown as V3) : (attribute('color', 'vec3') as unknown as V3)).mul(0.14);
      const mesh = new InstancedMesh(shape, m, list.length);
      list.forEach((x, i) => mesh.setMatrixAt(i, x));
      mesh.castShadow = mesh.receiveShadow = true;
      this.group.add(mesh);
    }
    flamesOf(this.group, props);
  }
  /** The crypt's stair shown, or not. */
  set cryptOpen(on: boolean) { if (this.stairMesh) this.stairMesh.visible = on; }
  get cryptOpen(): boolean { return !!this.stairMesh?.visible; }
  /** One on foot `r` across moved from (`x`, `z`) toward (`tx`, `tz`), within the walls, round what stands in the room. */
  walk(x: number, z: number, tx: number, tz: number, r: number): [number, number] {
    const a = this.at, free = (px: number, pz: number) => Math.abs(px - a.x) < this.w / 2 - r && pz - a.z < this.d / 2 - r && (pz - a.z > -this.d / 2 + r || Math.abs(px - a.x) < 0.8 - r * 0.3) && pz - a.z > -this.d / 2 - 0.5 && this.posts.every(([px2, pz2, q]) => Math.hypot(px - px2, pz - pz2) > q + r);
    if (free(tx, tz)) return [tx, tz];
    if (free(tx, z)) return [tx, z];
    if (free(x, tz)) return [x, tz];
    return [x, z];
  }
  /** What one on foot at (`x`, `z`) comes to: its keeper, its door (out through it), its stair (when open); each once, until left. */
  tread(x: number, z: number): RoomEvent[] {
    const out: RoomEvent[] = [], near = (p: Vector3, r: number) => Math.hypot(x - p.x, z - p.z) < r;
    const k = near(this.keeperAt, 1.6), d = z - this.at.z < -this.d / 2 + 0.2, s = !!this.stair && this.cryptOpen && near(this.stair, 1.0);
    if (k && !this.met.keeper) out.push({ kind: 'keeper' });
    if (d && !this.met.door) out.push({ kind: 'door' });
    if (s && !this.met.stair) out.push({ kind: 'stair' });
    this.met = { keeper: k || (this.met.keeper && near(this.keeperAt, 3)), door: d, stair: s };
    return out;
  }
  /** Come in by its door: its keeper not yet come to, and its door not to be gone out by at once. */
  enter(): void { this.met = { keeper: false, door: true, stair: false }; }
  update(dt: number, seconds: number, me: Vector3 | null): void {
    this.keeper.update(dt, seconds, me);
    for (const f of this.sitting) f.update(dt, seconds, me);
  }
}

/** The flames props hold (candles, lanterns, a hearth): two tongues of fire across each other, added to what is behind. */
function flamesOf(group: Group, props: Props): void {
  const P = paintsOf(), flames = props.flames();
  if (!flames.length) return;
  const fire = new MeshBasicNodeMaterial({ map: P.flame, transparent: true, depthWrite: false, blending: AdditiveBlending, side: DoubleSide });
  fire.colorNode = (texture(P.flame, uv()).rgb as unknown as V3).mul(vec3(2.2, 1.5, 1.0)).mul(sin(time.mul(9)).mul(0.08).add(0.92));
  const shape = new PlaneGeometry(1, 1).translate(0, 0.42, 0), m = new InstancedMesh(shape, fire, flames.length * 2), q = new Quaternion(), M = new Matrix4();
  flames.forEach((f, i) => { for (const k of [0, 1]) { q.setFromAxisAngle(new Vector3(0, 1, 0), (k * Math.PI) / 2); const size = 0.3 + 0.9 * f.power; m.setMatrixAt(i * 2 + k, M.compose(f.at.clone().setY(f.at.y - 0.05), q, new Vector3(size * 0.55, size, 1))); } });
  group.add(m);
}
