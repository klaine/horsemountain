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
import { AdditiveBlending, type BufferAttribute, BufferGeometry, BoxGeometry, CircleGeometry, CylinderGeometry, DoubleSide, Group, InstancedMesh, type Light, type Material, Matrix4, Mesh, MeshStandardMaterial, PlaneGeometry, Quaternion, TorusGeometry, Vector3, CanvasTexture, SRGBColorSpace } from 'three';
import { MeshBasicNodeMaterial, MeshStandardNodeMaterial } from 'three/webgpu';
import { attribute, float, lights as tslLights, positionWorld, select, sin, texture, time, uv, vec3 } from 'three/tsl';
import { Rng } from '../src/core/rng';
import { Folk } from './slopeFolk';
import { type PropKind, Props } from './slopeProps';
import { paintsOf, STUFF_LOOK, STUFF_PAINT, themePaints, webTexture } from './slopeDungeon';
import { makeRoofSnowMaterial } from '../src/render/siteMaterial';

type V3 = ReturnType<typeof vec3>;

/** The places in the town walked up to. */
export type Station = 'inn' | 'smith' | 'trader' | 'church' | 'board' | 'rack' | 'lodge';
/** What a house of the village is to the town (`VillageHouse.role`): its inn, smithy and shop about the square; its lodge and boathouse across the lake. */
export type HouseRole = 'inn' | 'smithy' | 'shop' | 'lodge' | 'boathouse';
/**
 * A house of the village as `VillageLook.list` gives it, in the land's frame: where, how high its floor, how broad and deep, which way its
 * front faces; what it is to the town, if anything (`VillageHouse.role`); and its door, the ground just out of it and the way out.
 */
export interface TownHouse { style: string; x: number; z: number; y: number; w: number; d: number; turn: number; role?: HouseRole; door: { x: number; z: number; nx: number; nz: number } }
/**
 * What else of the village the town is laid by (in the land's frame): its square (`VillageSquare`), where it has one; the bridge's deck
 * under a point, and its rails, as walked (`VillageLook.deckAt`, `railAt`).
 */
export interface TownPlan {
  square?: { x: number; z: number; ax: number; az: number; along: number; across: number };
  deckAt?: (x: number, z: number, y?: number) => number | null;
  railAt?: (x: number, z: number, r: number, y?: number) => boolean;
  /** The houses walked into (`VillageLook.insides`, `insideOf`): where things stand in them, and which one a point is in. */
  insides?: { role?: HouseRole; keeper: { x: number; z: number; face: number }; counter: { x: number; z: number; yaw: number; length: number }; served: { x: number; z: number }; seats: { x: number; z: number; face: number }[]; back: { x: number; z: number; yaw: number }[]; floor: number }[];
  insideOf?: (x: number, z: number) => { role?: HouseRole; x: number; z: number; reach: number; top: number; floor: number; lamps: [number, number, number][] } | null;
  /** By the lake: its ice's height, and its rink (`Lakeside`), and the bridge's ends; the path round its far side, where it has one. */
  lake?: { level: number; rink: [number, number, number]; bridge: [[number, number], [number, number]]; shore?: [number, number][] };
}
/** What came of a step through the town: a keeper (or the board, or the rack) come up to. */
export type TownEvent = { kind: 'station'; at: Station; name: string } | { kind: 'greet'; name: string; line: string };

/** How near one must come to a station for its keeper to speak (metres), and how far away again before they will a second time. */
const NEAR = 2.4, AWAY = 5;

export class Town {
  readonly group = new Group();
  /**
   * The square (where the village has one laid, up its street where the valley's floor levels out; else some way up the street from
   * the foot); the forecourt by the foot, where the runs end, and one riding into the village is set down on foot (`arrive`); the way
   * the view from above is turned.
   */
  readonly square: Vector3;
  readonly arrive: Vector3;
  readonly yaw: number;
  /** Each station: what, its name as said, where one stands to be spoken to, its keeper (none for the board and the rack), and whether come to and not yet left. */
  readonly stations: { kind: Station; name: string; at: Vector3; keeper: Folk | null; met: boolean }[] = [];
  /** Before the church's door, and the way in at it: where the stair to the crypt under it goes down from (its keeper is within, not at the door). */
  churchDoor: { at: Vector3; into: Vector3 } | null = null;
  /** Whether the inn is walked into in its own house (its keeper within, behind his counter), rather than its room apart (`rooms`). */
  readonly innInside: boolean;
  /** The rooms walked into, and the group they are drawn in (apart from the town's, the land not drawn while one is walked). */
  readonly rooms: Record<RoomKind, Interior>;
  readonly roomsGroup = new Group();
  /** Where a horse is left while its rider walks the town: by the rack. */
  readonly post: { x: number; z: number; heading: number };
  /** What stands in the way of one walking: round, (x, z, r). */
  private readonly posts: [number, number, number][] = [];
  /** The villagers walking (those of the far side of the lake, `far`, keeping to it, along the path round it). */
  private readonly walkers: { folk: Folk; pos: Vector3; path: Vector3[]; k: number; wait: number; pace: number; rng: Rng; far?: boolean }[] = [];
  /** The folk sat at the inn's tables. */
  private readonly sitting: Folk[] = [];
  /** Where the smith works, to be heard at his anvil (`slope.ts`); where the village gathers, about its brazier. */
  readonly smithAt: Vector3 | null = null;
  private gather: Vector3;
  /** The rink swept on the lake, and the skaters going round it. */
  private rink: { x: number; z: number; r: number; y: number } | null = null;
  private readonly skaters: { folk: Folk; r: number; a: number; w: number }[] = [];
  /** Where the villagers go to and stand about: doors, the square, the well, the bridge. */
  private readonly spots: Vector3[] = [];
  private readonly streetPath: Vector3[] = [];
  /** The far side of the lake: where its folk go to (the lodge's door, the boathouse, the fishing holes), and the path round it. */
  private readonly farSpots: Vector3[] = [];
  private readonly shorePath: Vector3[] = [];
  /** Dusk: the villagers gathered about the brazier. */
  private gathering = false;
  /** Those freed from under the mountain, come to live in the village, where they stand; the great ones' trophies, behind the inn's bar. */
  private readonly freedGroup = new Group();
  private freed: { folk: Folk; name: string; line: string; at: Vector3; met: boolean }[] = [];
  private readonly trophyGroup = new Group();
  private innBack: { x: number; z: number; yaw: number }[] = [];
  private innFloor = 0;
  private readonly textures: CanvasTexture[] = [];
  private readonly freedMat = new MeshStandardNodeMaterial({ vertexColors: true, roughness: 0.92 });

  constructor(
    private readonly houses: TownHouse[],
    foot: { x: number; z: number },
    street: { x: number; z: number }[],
    private readonly ground: (x: number, z: number) => number,
    private readonly wallOf: (x: number, z: number, y: number, r: number) => { nx: number; nz: number; into: number } | null,
    seed: string,
    lights: Light[] = [],
    private readonly plan: TownPlan = {},
  ) {
    this.group.name = 'town';
    const rng = new Rng(`town ${seed}`);
    // (Up the street from the foot, the way its first stretch goes, or the square's own way; across it, `v`.)
    const s0 = street[0] ?? foot, s1 = street[Math.min(3, street.length - 1)] ?? { x: foot.x + 1, z: foot.z }, sq = plan.square;
    const ul = Math.hypot(s1.x - s0.x, s1.z - s0.z) || 1, u = sq ? new Vector3(sq.ax, 0, sq.az) : new Vector3((s1.x - s0.x) / ul, 0, (s1.z - s0.z) / ul), v = new Vector3(u.z, 0, -u.x);
    this.square = sq ? new Vector3(sq.x, 0, sq.z) : this.clearSpot(new Vector3(foot.x, 0, foot.z).addScaledVector(u, 30), 9);
    this.square.y = ground(this.square.x, this.square.z);
    this.arrive = this.clearSpot(new Vector3(foot.x, 0, foot.z).addScaledVector(new Vector3((s1.x - s0.x) / ul, 0, (s1.z - s0.z) / ul), 10), 4);
    this.arrive.y = ground(this.arrive.x, this.arrive.z);
    this.yaw = Math.atan2(u.x, u.z) + Math.PI / 4;
    const at = (du: number, dv: number) => { const p = this.square.clone().addScaledVector(u, du).addScaledVector(v, dv); p.y = ground(p.x, p.z); return p; };
    const half = { along: sq?.along ?? 9, across: sq?.across ?? 7 };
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
    // The forecourt, at the foot where the runs end: the rack, and the post the horse is tied to by it.
    const rack = this.arrive.clone().addScaledVector(v, 4.5);
    rack.y = ground(rack.x, rack.z);
    put('workbench', rack, facing(u), 1, 1.1);
    this.post = { x: rack.x + u.x * 2.5, z: rack.z + u.z * 2.5, heading: facing(v.clone().negate()) };
    this.stations.push({ kind: 'rack', name: 'The lift and the ski rack', at: rack.clone().addScaledVector(v, -1.6), keeper: null, met: false });
    // The lift (asked: "a lift station on the square: you'd choose your next run there"): its hut beyond the rack, open to the forecourt,
    // the great wheel its cable turns round standing beside it, and its board.
    this.addLift(this.arrive.clone().addScaledVector(v, 9).addScaledVector(u, 1.5), facing(v.clone().negate()));
    this.gather = this.square.clone();
    // The houses, as the village laid them about its square: its inn, its smithy, its shop (else, where it has no square, the nearest
    // timber house to the square for the inn, the nearest other for the smithy, and a stall for the trader in the square); the church.
    const near = (h: TownHouse) => Math.hypot(h.x - this.square.x, h.z - this.square.z);
    const sorted = [...houses].sort((a, b) => near(a) - near(b)), church = houses.find((h) => h.style === 'chapel');
    const inn = houses.find((h) => h.role === 'inn') ?? sorted.find((h) => h.style === 'timber') ?? sorted.find((h) => h !== church);
    const smithy = houses.find((h) => h.role === 'smithy') ?? sorted.find((h) => h !== inn && h !== church), shop = houses.find((h) => h.role === 'shop') ?? null;
    /** Out of a house's door, `out` metres: where, the way out, and the way along its wall. */
    const door = (h: TownHouse, out: number) => { const f = new Vector3(h.door.nx, 0, h.door.nz), p = new Vector3(h.door.x, 0, h.door.z).addScaledVector(f, out); p.y = ground(p.x, p.z); return { p, f, side: new Vector3(f.z, 0, -f.x) }; };
    // In the houses walked into (asked: "real interiors in the inn, smithy and shop"): their keepers behind their counters along the
    // back of the room, what they sell behind them, the inn's folk sat at its tables; where one stands to be served, their stations.
    const inside = (role: HouseRole) => plan.insides?.find((q) => q.role === role) ?? null, innIn = inside('inn'), shopIn = inside('shop'), lodgeIn = inside('lodge');
    const lodge = houses.find((h) => h.role === 'lodge') ?? null, boathouse = houses.find((h) => h.role === 'boathouse') ?? null;
    this.innInside = !!innIn;
    const putIn = (k: PropKind, x: number, z: number, y: number, yaw = 0, scale: number | [number, number, number] = 1, r = -1) => { const reach = props.put(k, new Vector3(x, y, z), yaw, scale); if (r !== 0) this.posts.push([x, z, r > 0 ? r : reach]); };
    const indoor = (look: { robe: number; hood?: number; skin?: number }, x: number, z: number, y: number, face: number, pose: 'stand' | 'sit') => {
      const f = new Folk(look, pose, outdoor);
      f.group.position.set(x, y - (pose === 'sit' ? 0.06 : 0), z);
      f.group.rotation.y = face;
      this.group.add(f.group);
      this.posts.push([x, z, 0.42]);
      return f;
    };
    const counter = (q: NonNullable<typeof innIn>) => {
      const n = Math.max(2, Math.round(q.counter.length / 1.2)), dx = Math.sin(q.counter.yaw), dz = Math.cos(q.counter.yaw);
      for (let k = 0; k < n; k++) { const t = (k + 0.5) / n - 0.5; putIn('table', q.counter.x + dx * t * q.counter.length, q.counter.z + dz * t * q.counter.length, q.floor, q.counter.yaw, [1, 1.15, 0.6], 0.55); }
    };
    if (innIn) {
      this.innBack = innIn.back; this.innFloor = innIn.floor;
      counter(innIn);
      for (const b of innIn.back) { putIn('barrel', b.x, b.z, innIn.floor, b.yaw); putIn('barrel', b.x, b.z, innIn.floor + 0.92, b.yaw + 0.6, 0.8, 0); }
      putIn('candlestick', innIn.counter.x, innIn.counter.z, innIn.floor + 0.82, 0, 1, 0);
      const k = indoor({ robe: 0x7a5a3a, hood: 0xd8cbb0, skin: 0xd4a888 }, innIn.keeper.x, innIn.keeper.z, innIn.floor, innIn.keeper.face, 'stand');
      const looks = [{ robe: 0x5a4a6a, hood: 0x3a3048 }, { robe: 0x6a3a2a, hood: 0xc8b890 }, { robe: 0x3a5a3a, hood: 0x2a3a28 }, { robe: 0x2a3a5a, hood: 0xa04030 }];
      innIn.seats.forEach((s, i) => { if (i !== 1) this.sitting.push(indoor(looks[i % looks.length], s.x, s.z, innIn.floor, s.face, 'sit')); });
      this.stations.push({ kind: 'inn', name: 'Brannoc at the Frozen Hoof', at: new Vector3(innIn.served.x, innIn.floor, innIn.served.z), keeper: k, met: false });
    }
    if (shopIn) {
      counter(shopIn);
      shopIn.back.forEach((b, i) => putIn(i % 2 ? 'jarShelf' : 'bookcase', b.x, b.z, shopIn.floor, b.yaw, 1, 0.5));
      putIn('crate', shopIn.counter.x, shopIn.counter.z, shopIn.floor + 0.82, 0.4, 0.5, 0);
    }
    // The lodge across the lake (asked, of the village's far side: "make the village complete so"): Sigrun behind her counter, kegs and
    // a rack of bottles behind her, a pot of cider warming on it; the ice-fishers sat at her tables between going out on the ice.
    if (lodgeIn) {
      counter(lodgeIn);
      lodgeIn.back.forEach((b, i) => putIn(i % 2 ? 'wineRack' : 'barrel', b.x, b.z, lodgeIn.floor, b.yaw, 1, 0.5));
      putIn('pots', lodgeIn.counter.x, lodgeIn.counter.z, lodgeIn.floor + 0.82, 0.3, 0.7, 0);
      const k = indoor({ robe: 0x3e5e72, hood: 0xe6dcc4, skin: 0xe0b090 }, lodgeIn.keeper.x, lodgeIn.keeper.z, lodgeIn.floor, lodgeIn.keeper.face, 'stand');
      const fishers = [{ robe: 0x5a4632, hood: 0x8a2a22 }, { robe: 0x34404a, hood: 0xc8b890 }];
      lodgeIn.seats.forEach((q, i) => { if (i === 0 || i === 3) this.sitting.push(indoor(fishers[i % 2], q.x, q.z, lodgeIn.floor, q.face, 'sit')); });
      this.stations.push({ kind: 'lodge', name: 'Sigrun at the Lake Lodge', at: new Vector3(lodgeIn.served.x, lodgeIn.floor, lodgeIn.served.z), keeper: k, met: false });
    } else if (lodge) { const d = door(lodge, 1.2); this.stations.push({ kind: 'lodge', name: 'Sigrun at the Lake Lodge', at: d.p.clone(), keeper: keeper({ robe: 0x3e5e72, hood: 0xe6dcc4, skin: 0xe0b090 }, d.p.clone().addScaledVector(d.f, 0.8), facing(d.f)), met: false }); }
    // Their signs, by their doors.
    for (const [h, kind] of [[inn, 'inn'], [smithy, 'smith'], [shop, 'shop'], [lodge, 'lodge']] as [TownHouse | null | undefined, 'inn' | 'smith' | 'shop' | 'lodge'][]) if (h) { const d = door(h, 0); this.addSign(d.p.clone().addScaledVector(d.f, -0.9), d.f, d.side, kind); }
    // The trader's stall: before the shop's door, its awning over a table of what came out of the mountain; or in the square.
    const sd = shop ? door(shop, 3.4) : null, stall = sd ? sd.p : at(7, 6.5), out = sd ? sd.f : v.clone().negate(), along_ = sd ? sd.side : u;
    put('tent', stall, facing(out), 1, 1.7);
    put('table', stall.clone().addScaledVector(out, 1.6), facing(along_), 1);
    for (const [k, du] of [['crate', -1.6], ['barrel', 1.7], ['sack', 2.3], ['amphora', -2.4]] as [PropKind, number][]) put(k, stall.clone().addScaledVector(along_, du).addScaledVector(out, 0.8), rng.range(0, 6.3));
    put('pots', stall.clone().addScaledVector(out, 1.6).setY(0), 0, 0.8, 0);
    // (Ylva behind her counter in the shop, where it is walked into; else at her stall.)
    const trader = shopIn ? indoor({ robe: 0x2e6b6b, hood: 0xa8392c, skin: 0xd0a080 }, shopIn.keeper.x, shopIn.keeper.z, shopIn.floor, shopIn.keeper.face, 'stand') : keeper({ robe: 0x2e6b6b, hood: 0xa8392c, skin: 0xd0a080 }, stall.clone().addScaledVector(out, 0.4), facing(out));
    this.stations.push({ kind: 'trader', name: 'Ylva the trader', at: shopIn ? new Vector3(shopIn.served.x, shopIn.floor, shopIn.served.z) : stall.clone().addScaledVector(out, 3.2), keeper: trader, met: false });
    // The notice board at the square's foot, where it is come into from the finish, turned to those coming; a well and a brazier with
    // benches about it in the square, where the village gathers; barrels and firewood by the houses.
    const board = at(-half.along + 2.5, half.across - 3);
    this.addBoard(board, facing(u.clone().negate()));
    this.posts.push([board.x, board.z, 1.1]);
    this.stations.push({ kind: 'board', name: 'The notice board', at: board.clone().addScaledVector(u, -1.8), keeper: null, met: false });
    if (sq) {
      put('well', at(-5, -6), 0, 1.2);
      // (On the smithy's side of the street, clear of the inn's door: the town's `v` runs the other way across from the village's.)
      const fire = at(6, 5.5);
      this.gather = fire.clone();
      put('brazier', fire, 0, 1.6);
      for (const [a, turn] of [[0, 0], [2.1, 2.1], [4.2, 4.2]] as [number, number][]) put('bench', fire.clone().add(new Vector3(Math.sin(a) * 2.6, 0, Math.cos(a) * 2.6)), turn + Math.PI / 2, 1);
      for (const [du, dv] of [[-12, -8.5], [11, 8.5], [12, -8.8]] as [number, number][]) { put('firewood', at(du, dv), facing(v), 1); put('barrel', at(du + 1.6, dv), rng.range(0, 6.3)); }
    }
    if (inn) {
      const d = door(inn, 0.4);
      put('bench', d.p.clone().addScaledVector(d.side, 1.8).addScaledVector(d.f, 0.3), facing(d.f) + Math.PI / 2, 1);
      put('barrel', d.p.clone().addScaledVector(d.side, -1.7), rng.range(0, 6.3));
      put('lantern', d.p.clone().addScaledVector(d.side, -1.7).setY(0), 0, 1, 0);
      // (Its keeper within: its door walked up to, its room come into, `rooms`; or, walked into, behind his counter, above.)
      if (!innIn) this.stations.push({ kind: 'inn', name: 'Brannoc at the Frozen Hoof', at: d.p.clone(), keeper: null, met: false });
    }
    if (smithy) {
      const d = door(smithy, 1.8), forge = d.p.clone().addScaledVector(d.side, 2.4);
      put('anvil', d.p.clone().addScaledVector(d.side, 0.9), facing(d.side), 1);
      put('cookingFire', forge, 0, 1.2);
      put('grindstone', d.p.clone().addScaledVector(d.side, -1.6), facing(d.f), 1);
      put('toolRack', d.p.clone().addScaledVector(d.f, -1.5).addScaledVector(d.side, -0.4), facing(d.f), 1, 0.5);
      const k = keeper({ robe: 0x3c3028, hood: 0x2a221c, skin: 0xc09070 }, d.p.clone().addScaledVector(d.side, -0.2), facing(d.f));
      this.smithAt = d.p.clone().addScaledVector(d.side, 0.9);
      this.stations.push({ kind: 'smith', name: 'Hrafn the smith', at: d.p.clone().addScaledVector(d.f, 1.6), keeper: k, met: false });
    }
    if (church) {
      const d = door(church, 0.5);
      for (const sgn of [-1, 1]) put('standingTorch', d.p.clone().addScaledVector(d.side, sgn * 1.9).addScaledVector(d.f, 0.6), 0, 1, 0.3);
      this.stations.push({ kind: 'church', name: 'Mother Edda at the church', at: d.p.clone(), keeper: null, met: false });
      this.churchDoor = { at: door(church, 1.2).p, into: d.f.clone().negate() };
    }
    // The rink (asked: "the lake frozen over, with ice-fishing huts and a rink to skate on"): a round of the ice swept smooth, the snow banked
    // about it, torches at its edge, and skaters going round it.
    if (plan.lake) {
      // `frozenLake` in `slopeVillage.ts` already renders the swept rink directly into the ice sheet (with Snell-refracted cracks,
      // frozen bubbles, and criss-cross skate swirls); keep only the banked snow rim here so the flat disc does not hide it.
      const [rx, rz, rr] = plan.lake.rink, y = Math.max(plan.lake.level, this.ground(rx, rz)) + 0.06;
      this.rink = { x: rx, z: rz, r: rr, y };
      const bank = new Mesh(new TorusGeometry(rr + 0.45, 0.5, 8, 48).rotateX(Math.PI / 2).scale(1, 0.5, 1), makeRoofSnowMaterial());
      bank.position.set(rx, y, rz);
      bank.receiveShadow = bank.castShadow = true;
      this.group.add(bank);
      for (let k = 0; k < 4; k++) { const a = (k * Math.PI) / 2 + 0.4; put('standingTorch', new Vector3(rx + Math.cos(a) * (rr + 1.5), 0, rz + Math.sin(a) * (rr + 1.5)), 0, 1, 0.3); }
      const skating = [{ robe: 0x8a2a2a, hood: 0xe8e0d0 }, { robe: 0x2a4a7a, hood: 0xd8c090 }, { robe: 0x4a6a3a, hood: 0x8a3a2a }];
      skating.forEach((look, i) => { const f = new Folk(look, 'stand', outdoor); this.group.add(f.group); this.skaters.push({ folk: f, r: rr * (0.35 + 0.2 * i), a: rng.range(0, 6.3), w: (i % 2 ? -1 : 1) * rng.range(0.28, 0.42) }); });
    }
    // The far side of the lake: on the shore before the lodge's door a bench, its firewood and a lantern; out on the ice before it the
    // holes its fishers keep open, a stool and a bucket at each, one of them sat fishing; and its folk going between them, the lodge
    // and the boathouse, along the path round the lake.
    const lk = plan.lake;
    if (lk && lodge) {
      const d = door(lodge, 0.6);
      put('bench', d.p.clone().addScaledVector(d.side, 2.0).addScaledVector(d.f, 0.3), facing(d.f) + Math.PI / 2, 1);
      put('firewood', d.p.clone().addScaledVector(d.side, -2.3).addScaledVector(d.f, -0.3), facing(d.side), 1);
      put('lantern', d.p.clone().addScaledVector(d.side, -1.5).setY(0), 0, 1, 0);
      this.farSpots.push(d.p.clone().addScaledVector(d.f, 1.6));
      // (Out from its door down the shore to the ice, and on a few metres.)
      let ice: Vector3 | null = null;
      // (Straight out first, and if the ice is not that way, a little to either side: a small tarn may lie askew of the way its lodge's
      // ground falls, as Threewaters' does.)
      for (const askew of [0, 0.3, -0.3, 0.6, -0.6]) {
        const way = d.f.clone().applyAxisAngle(new Vector3(0, 1, 0), askew);
        for (let a = 2; a < 45 && !ice; a += 1) { const q = d.p.clone().addScaledVector(way, a); if (ground(q.x, q.z) < lk.level + 0.2) ice = q.addScaledVector(way, 5); }
        if (ice) break;
      }
      if (ice) [0, 1].forEach((k) => this.addHole(props, ice!.clone().addScaledVector(d.side, k ? 4.5 : 0).addScaledVector(d.f, k * 1.5), d.f, lk.level, k === 0, outdoor));
    }
    if (boathouse) { const d = door(boathouse, 1.4); this.farSpots.push(d.p.clone()); }
    if (lk?.shore && lk.shore.length > 1) {
      this.shorePath.push(...lk.shore.map(([x, z]) => new Vector3(x, 0, z)));
      this.farSpots.push(this.shorePath[0].clone(), this.shorePath[Math.floor(this.shorePath.length / 2)].clone());
    }
    this.drawProps(props);
    this.group.add(this.freedGroup, this.trophyGroup);
    // The rooms walked into, laid deep under the square, apart: the inn's, the church's.
    const below = this.square.clone().setY(this.square.y - 34);
    this.rooms = { inn: new Interior('inn', below.clone(), lights, seed), church: new Interior('church', below.clone().addScaledVector(u, 30), lights, seed) };
    this.roomsGroup.add(this.rooms.inn.group, this.rooms.church.group);
    // Villagers going about the village (asked: "villagers who go somewhere: they'd walk in and out of doors, stand chatting in pairs,
    // carry wood or shovel snow, gather at the fire at dusk"): each walks to a door, a corner of the square, the well, the bridge, by
    // the street, waits there a while, and goes on to another; at dusk, to the brazier, to stand about it.
    this.streetPath.push(...street.map((p) => new Vector3(p.x, 0, p.z)));
    for (const h of houses) if (h.style !== 'chapel' && this.streetPath.some((p) => Math.hypot(p.x - h.door.x, p.z - h.door.z) < 30)) this.spots.push(new Vector3(h.door.x + h.door.nx * 1.4, 0, h.door.z + h.door.nz * 1.4));
    for (const [du, dv] of [[-half.along + 1, 0], [half.along - 1, 0], [0, half.across - 2], [0, -half.across + 2], [-6, -6]]) this.spots.push(at(du, dv));
    if (plan.lake) for (const [x, z] of plan.lake.bridge) this.spots.push(new Vector3(x, 0, z));
    const looks = [{ robe: 0x5a4a6a, hood: 0x3a3048 }, { robe: 0x6a3a2a, hood: 0xc8b890 }, { robe: 0x3a5a3a, hood: 0x2a3a28 }, { robe: 0x8a7a5a, hood: 0x6a5a3a }, { robe: 0x2a3a5a, hood: 0xa04030 }, { robe: 0x7a6a4a, hood: 0x4a3a2a }, { robe: 0x3a3a4a, hood: 0xb0a080 }];
    const wr = rng.fork('villagers');
    if (this.spots.length >= 2) looks.forEach((look) => {
      const f = new Folk(look, 'stand', outdoor), from = wr.pick(this.spots).clone();
      f.group.position.copy(from);
      this.group.add(f.group);
      this.walkers.push({ folk: f, pos: from, path: [], k: 0, wait: wr.range(0, 6), pace: wr.range(0.9, 1.3), rng: wr.fork(`${look.robe}`) });
    });
    if (this.farSpots.length >= 2 && this.shorePath.length > 1) [{ robe: 0x4a3a2a, hood: 0x2e4a5a }, { robe: 0x6a2a24, hood: 0xd8cbb0 }].forEach((look, i) => {
      const f = new Folk(look, 'stand', outdoor), from = this.farSpots[i % this.farSpots.length].clone();
      f.group.position.copy(from);
      this.group.add(f.group);
      this.walkers.push({ folk: f, pos: from, path: [], k: 0, wait: wr.range(0, 6), pace: wr.range(0.8, 1.1), rng: wr.fork(`far ${look.robe}`), far: true });
    });
  }

  /** The way from `a` to `b` a villager walks: to the street (or, on the far side of the lake, the path round it), along it, and off it to where it goes. */
  private wayBetween(a: Vector3, b: Vector3, S = this.streetPath): Vector3[] {
    if (S.length < 2) return [b.clone()];
    const nearest = (p: Vector3) => { let k = 0, d = Infinity; S.forEach((q, i) => { const e = Math.hypot(q.x - p.x, q.z - p.z); if (e < d) { d = e; k = i; } }); return k; };
    const i = nearest(a), j = nearest(b), along = i <= j ? S.slice(i, j + 1) : S.slice(j, i + 1).reverse();
    // (Straight there if it is nearer than the street.)
    if (Math.hypot(a.x - b.x, a.z - b.z) < Math.hypot(a.x - S[i].x, a.z - S[i].z) + Math.hypot(b.x - S[j].x, b.z - S[j].z)) return [b.clone()];
    return [...along.map((p) => p.clone()), b.clone()];
  }

  /**
   * A hole kept open in the ice for fishing (`at`, on the ice, `toward` the way from the shore): the black water in it and the slush
   * about it, a stool and a bucket by it; and, `sat`, a fisher on the stool, a short rod out over the hole, its line down into it.
   */
  private addHole(props: Props, at: Vector3, toward: Vector3, level: number, sat: boolean, look: MeshStandardNodeMaterial): void {
    const y = Math.max(level, this.ground(at.x, at.z)) + 0.04;
    const water = new Mesh(new CircleGeometry(0.42, 20).rotateX(-Math.PI / 2), new MeshStandardNodeMaterial({ color: 0x0c1a24, roughness: 0.08, metalness: 0.2, polygonOffset: true, polygonOffsetFactor: -3 }));
    water.position.set(at.x, y, at.z);
    const slush = new Mesh(new TorusGeometry(0.55, 0.14, 5, 20).rotateX(Math.PI / 2).scale(1, 0.4, 1), new MeshStandardNodeMaterial({ color: 0xcfd8de, roughness: 0.7 }));
    slush.position.set(at.x, y, at.z);
    this.group.add(water, slush);
    const back = at.clone().addScaledVector(toward, -1.0), side = new Vector3(toward.z, 0, -toward.x);
    props.put('stool', back.clone().setY(y), 0, 1);
    props.put('bucket', back.clone().addScaledVector(side, 0.7).setY(y), 0, 0.8);
    this.posts.push([back.x, back.z, 0.4], [at.x, at.z, 0.45]);
    if (!sat) return;
    const f = new Folk({ robe: 0x3a4a3a, hood: 0x9a3a26, skin: 0xd8a880 }, 'sit', look);
    f.group.position.set(back.x, y - 0.06, back.z);
    f.group.rotation.y = Math.atan2(toward.x, toward.z);
    this.group.add(f.group);
    this.sitting.push(f);
    // (The rod from the fisher's hands out over the hole, and its line straight down into the water.)
    const hand = back.clone().addScaledVector(toward, 0.35).setY(y + 0.95), tip = at.clone().setY(y + 0.75), dir = tip.clone().sub(hand), len = dir.length();
    const rod = new Mesh(new CylinderGeometry(0.008, 0.016, len, 5), new MeshStandardNodeMaterial({ color: 0x5a3a22, roughness: 0.6 }));
    rod.position.copy(hand).addScaledVector(dir, 0.5);
    rod.quaternion.setFromUnitVectors(new Vector3(0, 1, 0), dir.normalize());
    const line = new Mesh(new CylinderGeometry(0.003, 0.003, 0.8, 3), new MeshStandardNodeMaterial({ color: 0xdedede, roughness: 0.5 }));
    line.position.copy(tip).setY(y + 0.35);
    this.group.add(rod, line);
  }

  /**
   * The lift's hut: of boards, open to the forecourt, its roof pitched; the great wheel its cable turns round, on a frame beside it; and
   * its board, LIFT, over its opening. At `p`, its opening facing `yaw`.
   */
  private addLift(p: Vector3, yaw: number): void {
    const g = new Group(), P = paintsOf(), wood = new MeshStandardNodeMaterial({ map: P.wood.map, color: 0x8a6448, roughness: 0.9 }), iron = new MeshStandardNodeMaterial({ color: 0x26262a, roughness: 0.5, metalness: 0.6 });
    const box = (w: number, h: number, d: number, x: number, y: number, z: number, m = wood, rx = 0) => { const b = new Mesh(new BoxGeometry(w, h, d), m); b.position.set(x, y, z); b.rotation.x = rx; g.add(b); return b; };
    box(4.2, 2.6, 0.15, 0, 1.3, -1.6); box(0.15, 2.6, 3.2, -2.05, 1.3, 0); box(0.15, 2.6, 3.2, 2.05, 1.3, 0);
    box(4.6, 0.12, 2.2, 0, 3.05, -0.75, wood, 0.42); box(4.6, 0.12, 2.2, 0, 3.05, 0.75, wood, -0.42);
    const wheel = new Mesh(new TorusGeometry(1.5, 0.11, 6, 28), iron);
    wheel.position.set(3.4, 3.4, 0); wheel.rotation.x = Math.PI / 2;
    g.add(wheel);
    box(0.25, 3.4, 0.25, 3.4, 1.7, 0, iron); box(0.12, 0.12, 3.0, 3.4, 3.4, 0, iron);
    const c = document.createElement('canvas');
    c.width = 256; c.height = 96;
    const x = c.getContext('2d')!;
    x.fillStyle = '#2a3a55'; x.fillRect(0, 0, 256, 96); x.strokeStyle = '#d4a84a'; x.lineWidth = 8; x.strokeRect(6, 6, 244, 84);
    x.fillStyle = '#f0e6cc'; x.font = 'bold 54px Georgia, serif'; x.textAlign = 'center'; x.textBaseline = 'middle'; x.fillText('LIFT', 128, 52);
    const t = new CanvasTexture(c);
    t.colorSpace = SRGBColorSpace;
    this.textures.push(t);
    const board = new Mesh(new PlaneGeometry(1.8, 0.66), new MeshStandardNodeMaterial({ map: t, roughness: 0.8 }));
    board.position.set(0, 2.85, 1.62);
    g.add(board);
    g.position.copy(p).setY(this.ground(p.x, p.z));
    g.rotation.y = yaw;
    g.traverse((o) => { o.castShadow = o.receiveShadow = true; });
    this.group.add(g);
    // (Its walls in the way of one walking: round, as what stands in the square is.)
    for (const [dx, dz] of [[-1.4, -1.2], [0, -1.4], [1.4, -1.2], [-1.9, 0], [1.9, 0]]) { const q = new Vector3(dx, 0, dz).applyAxisAngle(new Vector3(0, 1, 0), yaw).add(p); this.posts.push([q.x, q.z, 0.5]); }
    this.posts.push([p.x + Math.sin(yaw + Math.PI / 2) * 3.4, p.z + Math.cos(yaw + Math.PI / 2) * 3.4, 0.4]);
  }

  /** A spot near `p` at least `clear` metres from every house, looked for round it. */
  private clearSpot(p: Vector3, clear: number): Vector3 {
    const ok = (q: Vector3) => this.houses.every((h) => Math.hypot(q.x - h.x, q.z - h.z) > Math.max(h.w, h.d) / 2 + clear);
    if (ok(p)) return p;
    for (let r = 2; r <= 30; r += 2) for (let a = 0; a < 12; a++) { const q = p.clone().add(new Vector3(Math.cos((a / 12) * Math.PI * 2) * r, 0, Math.sin((a / 12) * Math.PI * 2) * r)); if (ok(q)) return q; }
    return p;
  }

  /**
   * A trade's sign (asked: "hanging signs over the trades (the inn's board, an anvil, a pack), so each can be found from the air"): an
   * iron bracket out from its wall beside its door, `p` at the wall, `out` the way out of it and `along` the way along it; and from it a
   * board, painted both sides with what is sold within and edged in gilt, standing out square to the wall to be seen along the street.
   */
  private addSign(p: Vector3, out: Vector3, along: Vector3, kind: 'inn' | 'smith' | 'shop' | 'lodge'): void {
    const g = new Group(), iron = new MeshStandardNodeMaterial({ color: 0x1c1c1e, roughness: 0.6, metalness: 0.5 });
    const arm = new Mesh(new BoxGeometry(0.05, 0.05, 1.15).translate(0, 0, 0.575), iron), brace = new Mesh(new BoxGeometry(0.035, 0.035, 0.75).translate(0, 0, 0.375), iron);
    brace.position.y = -0.45; brace.rotation.x = -0.62;
    g.add(arm, brace);
    const c = document.createElement('canvas');
    c.width = 256; c.height = 192;
    const x = c.getContext('2d')!;
    x.fillStyle = { inn: '#28482f', smith: '#5a2418', shop: '#22385a', lodge: '#1f4a5a' }[kind]; x.fillRect(0, 0, 256, 192);
    x.strokeStyle = '#d4a84a'; x.lineWidth = 10; x.strokeRect(8, 8, 240, 176);
    x.fillStyle = '#e8d8b0'; x.strokeStyle = '#e8d8b0'; x.lineWidth = 9;
    if (kind === 'inn') { x.fillRect(86, 62, 70, 88); x.beginPath(); x.arc(160, 104, 24, -Math.PI / 2, Math.PI / 2); x.stroke(); x.fillStyle = '#fff6e0'; x.beginPath(); x.ellipse(121, 60, 44, 16, 0, 0, Math.PI * 2); x.fill(); }
    if (kind === 'smith') { x.beginPath(); x.moveTo(52, 92); x.lineTo(200, 92); x.lineTo(176, 116); x.lineTo(150, 116); x.lineTo(156, 150); x.lineTo(98, 150); x.lineTo(104, 116); x.lineTo(70, 116); x.closePath(); x.fill(); x.fillRect(150, 40, 14, 48); x.fillRect(132, 34, 50, 18); }
    // (The lodge's a fish, and the steam off a cup over it.)
    if (kind === 'lodge') {
      x.beginPath(); x.ellipse(118, 120, 62, 26, 0, 0, Math.PI * 2); x.fill(); x.beginPath(); x.moveTo(172, 120); x.lineTo(212, 92); x.lineTo(212, 148); x.closePath(); x.fill();
      x.fillStyle = '#1f4a5a'; x.beginPath(); x.arc(84, 112, 6, 0, Math.PI * 2); x.fill();
      x.strokeStyle = '#e8d8b0'; x.lineWidth = 6; for (const sx of [96, 124, 152]) { x.beginPath(); x.moveTo(sx, 76); x.bezierCurveTo(sx - 12, 62, sx + 12, 52, sx, 34); x.stroke(); }
    }
    if (kind === 'shop') { x.beginPath(); x.ellipse(128, 110, 52, 46, 0, 0, Math.PI * 2); x.fill(); x.fillRect(108, 46, 40, 26); x.strokeStyle = '#7a5a30'; x.lineWidth = 7; x.beginPath(); x.moveTo(98, 76); x.lineTo(158, 76); x.stroke(); }
    const t = new CanvasTexture(c);
    t.colorSpace = SRGBColorSpace;
    this.textures.push(t);
    // (Thin across the way along the wall, out from it as far as the arm reaches: its two broad faces painted, seen from along the street
    // either way.)
    const paint = new MeshStandardNodeMaterial({ map: t, roughness: 0.8 }), board = new Mesh(new BoxGeometry(0.06, 0.62, 0.84), [paint, paint, iron, iron, iron, iron]);
    board.position.set(0, -0.42, 0.72);
    g.add(board);
    g.position.copy(p).setY(this.ground(p.x, p.z) + 3.0).addScaledVector(along, 1.25);
    g.rotation.y = Math.atan2(out.x, out.z);
    g.traverse((o) => { o.castShadow = true; });
    this.group.add(g);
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
    this.textures.push(t);
    const notes = new Mesh(new PlaneGeometry(1.8, 0.95).translate(0, 1.45, 0.035), new MeshStandardMaterial({ map: t, roughness: 0.95, transparent: true }));
    g.add(notes);
    g.position.copy(p).setY(this.ground(p.x, p.z));
    g.rotation.y = yaw;
    g.traverse((o) => { o.castShadow = o.receiveShadow = true; });
    this.group.add(g);
  }

  /** The props laid, drawn as the dungeon's are made but lit as the land is (the day, the sun's shadows). */
  private drawProps(props: Props, into: Group = this.group): void {
    const P = paintsOf();
    for (const { stuff, shape, at } of props.parts()) {
      const paint = STUFF_PAINT[stuff], m = new MeshStandardNodeMaterial({ vertexColors: true, ...STUFF_LOOK[stuff] });
      if (paint) { m.map = P[paint].map; m.normalMap = P[paint].normal; }
      if (stuff === 'web') { m.map = webTexture(); m.transparent = true; m.depthWrite = false; m.alphaTest = 0.08; }
      const mesh = new InstancedMesh(shape as BufferGeometry, m, at.length);
      at.forEach((x, i) => mesh.setMatrixAt(i, x));
      mesh.castShadow = mesh.receiveShadow = true;
      into.add(mesh);
    }
    // (The flames they hold, the forge's and the torches': two tongues of fire across each other, added to what is behind.)
    const flames = props.flames();
    if (!flames.length) return;
    const fire = new MeshBasicNodeMaterial({ map: P.flame, transparent: true, depthWrite: false, blending: AdditiveBlending, side: DoubleSide });
    fire.colorNode = (texture(P.flame, uv()).rgb as unknown as ReturnType<typeof vec3>).mul(vec3(2.2, 1.5, 1.0)).mul(sin(time.mul(9)).mul(0.08).add(0.92));
    const shape = new PlaneGeometry(1, 1).translate(0, 0.42, 0), m = new InstancedMesh(shape, fire, flames.length * 2), q = new Quaternion(), M = new Matrix4();
    flames.forEach((f, i) => { for (const k of [0, 1]) { q.setFromAxisAngle(new Vector3(0, 1, 0), k * Math.PI / 2); const size = 0.35 + 0.9 * f.power; m.setMatrixAt(i * 2 + k, M.compose(f.at.clone().setY(f.at.y - 0.05), q, new Vector3(size * 0.55, size, 1))); } });
    into.add(m);
  }

  /**
   * One on foot `r` across its middle moved from (`x`, `z`) toward (`tx`, `tz`), `y` high: as far as the houses and what stands in the
   * square let it, sliding along a wall rather than stopped by it, nor through the bridge's rails; and kept within two hundred and sixty
   * metres of the square, which takes in the lake.
   */
  walk(x: number, z: number, tx: number, tz: number, r: number, y: number): [number, number] {
    const free = (px: number, pz: number) => !this.wallOf(px, pz, y, r) && !this.plan.railAt?.(px, pz, r, y) && this.posts.every(([a, b, q]) => Math.hypot(px - a, pz - b) > q + r) && Math.hypot(px - this.square.x, pz - this.square.z) < 260;
    if (free(tx, tz)) return [tx, tz];
    // (Along whatever it came up against: the step turned a little and then more either way, shorter the more it is turned, the first
    // that is free. The houses stand at every angle, and a step slid only along the world's two ways was stopped dead against one
    // turned across them, a doorway not found unless it was walked into square.)
    const dx = tx - x, dz = tz - z;
    for (const a of [0.3, -0.3, 0.6, -0.6, 0.9, -0.9, 1.25, -1.25]) {
      const c = Math.cos(a), sn = Math.sin(a), px = x + (dx * c - dz * sn) * c, pz = z + (dx * sn + dz * c) * c;
      if (free(px, pz)) return [px, pz];
    }
    if (free(tx, z)) return [tx, z];
    if (free(x, tz)) return [x, tz];
    return free(x, z) ? [x, z] : [tx, tz];
  }

  /** What one on foot at (`x`, `z`) comes to: each station once as it is come up to, again only once it has been left. */
  tread(x: number, z: number): TownEvent[] {
    const out: TownEvent[] = [];
    for (const f of this.freed) {
      const d = Math.hypot(x - f.at.x, z - f.at.z);
      if (!f.met && d < 1.9) { f.met = true; out.push({ kind: 'greet', name: f.name, line: f.line }); }
      else if (f.met && d > 4.5) f.met = false;
    }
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
  /** The floor under one walking at a point: a house's walked into, the bridge's deck, where it is on them; else the land's (`null`). */
  floorAt(x: number, z: number, y?: number): number | null { return this.plan.insideOf?.(x, z)?.floor ?? this.plan.deckAt?.(x, z, y) ?? null; }
  /** The house walked into that a point is in, if any (`VillageLook.insideOf`). */
  insideOf(x: number, z: number) { return this.plan.insideOf?.(x, z) ?? null; }
  /** The villagers in the street, or indoors (a raid on). */
  set indoors(on: boolean) { for (const w of this.walkers) w.folk.group.visible = !on; }
  /** Each station let go of, as if walked away from (the town come into again). */
  forget(): void { for (const s of this.stations) s.met = false; }

  /** A moment on: the keepers breathing and turning to one who comes near (`me`, in the land); the villagers walking the street. */
  update(dt: number, seconds: number, me: Vector3 | null): void {
    for (const s of this.stations) s.keeper?.update(dt, seconds, me);
    for (const f of this.sitting) f.update(dt, seconds, me);
    for (const w of this.walkers) {
      if (w.wait > 0) {
        w.wait -= dt;
        if (w.wait <= 0) {
          // (Off to another place; at dusk, to the brazier.)
          // (Those of the far side keep to it, and do not come over to the brazier.)
          const to = this.gathering && !w.far ? this.gather.clone().add(new Vector3(w.rng.range(-3.2, 3.2), 0, w.rng.range(-3.2, 3.2))) : w.rng.pick(w.far ? this.farSpots : this.spots).clone().add(new Vector3(w.rng.range(-0.8, 0.8), 0, w.rng.range(-0.8, 0.8)));
          w.path = this.wayBetween(w.pos, to, w.far ? this.shorePath : this.streetPath); w.k = 0;
        }
        // Position is already snapped to ground on arrival; avoid per-frame terrain queries while idling.
      } else if (w.k < w.path.length) {
        const to = w.path[w.k], dx = to.x - w.pos.x, dz = to.z - w.pos.z, l = Math.hypot(dx, dz), step = w.pace * dt;
        if (l <= step) { w.pos.set(to.x, 0, to.z); w.k++; if (w.k >= w.path.length) w.wait = this.gathering ? w.rng.range(20, 40) : w.rng.range(4, 14); }
        else {
          // (Kept a little to their own side of the way, as people keep to the right.)
          w.pos.x += (dx / l) * step; w.pos.z += (dz / l) * step;
          w.folk.group.rotation.y = Math.atan2(dx, dz);
        }
        w.folk.group.position.set(w.pos.x + (dz / Math.max(l, 1e-3)) * 0.8, this.ground(w.pos.x, w.pos.z) + 0.03 * Math.abs(Math.sin(seconds * 6 * w.pace)), w.pos.z - (dx / Math.max(l, 1e-3)) * 0.8);
      } else w.wait = 1;
      w.folk.update(dt, seconds, me);
    }
    // (The skaters going round the rink, each its own way and pace.)
    const rk = this.rink;
    if (rk) for (const s of this.skaters) {
      s.a += s.w * dt;
      s.folk.group.position.set(rk.x + Math.cos(s.a) * s.r, rk.y, rk.z + Math.sin(s.a) * s.r);
      s.folk.group.rotation.y = Math.atan2(-Math.sin(s.a) * Math.sign(s.w), Math.cos(s.a) * Math.sign(s.w));
      s.folk.update(dt, seconds, null);
    }
    for (const f of this.freed) f.folk.update(dt, seconds, me);
  }
  /** Whether a point is on the rink's ice, where one on foot slides (`slope.ts`). */
  onRink(x: number, z: number): boolean { const r = this.rink; return !!r && Math.hypot(x - r.x, z - r.z) < r.r; }
  /** Dusk falling, or lifting: the villagers gathering to the brazier, or going about again. */
  set dusk(on: boolean) { if (on !== this.gathering) { this.gathering = on; this.walkers.forEach((w, i) => { w.wait = Math.min(w.wait, 0.5 + (i % 4) * 0.6); }); } }
  /**
   * Those freed from under the mountain, come to live in the village (asked: "freed captives and the hermit move in"): each stood about
   * the brazier, facing it, to be walked up to and say a word (`tread`). Six at the most.
   */
  setFreed(list: { name: string; line: string }[]): void {
    for (const f of this.freed) {
      f.folk.group.traverse((o) => { const m = o as Mesh; if (m.isMesh) m.geometry.dispose(); });
      f.folk.group.removeFromParent();
    }
    this.freed = list.slice(-6).map((q, i) => {
      const a = 0.6 + i * 1.05, at = this.gather.clone().add(new Vector3(Math.sin(a) * 3.6, 0, Math.cos(a) * 3.6));
      const folk = new Folk({ robe: [0x6a4a8a, 0x8a5a2a, 0x2a6a6a, 0x7a2a3a, 0x4a5a2a, 0x5a5a6a][i % 6], hood: 0xd0c0a0, skin: 0xd4a888 }, 'stand', this.freedMat);
      folk.group.position.copy(at).setY(this.ground(at.x, at.z));
      folk.group.rotation.y = Math.atan2(this.gather.x - at.x, this.gather.z - at.z);
      this.freedGroup.add(folk.group);
      return { folk, name: q.name, line: q.line, at, met: false };
    });
  }
  /**
   * The great ones' trophies (asked: "the great ones' trophies hang in the inn"): behind the inn's bar, on its kegs, a skull, a shield, a
   * war idol, a heap of gems, one for each great one felled under the mountain; four at the most.
   */
  setTrophies(titles: string[]): void {
    this.trophyGroup.traverse((o) => {
      const m = o as Mesh;
      if (!m.isMesh) return;
      m.geometry.dispose();
      for (const mat of Array.isArray(m.material) ? m.material : [m.material]) mat.dispose();
      (m as unknown as { dispose?: () => void }).dispose?.();
    });
    this.trophyGroup.clear();
    if (!this.innBack.length || !titles.length) return;
    const props = new Props(), kinds: PropKind[] = ['skull', 'shield', 'idol', 'gemPile'];
    titles.slice(0, 4).forEach((_, i) => { const b = this.innBack[i % this.innBack.length]; props.put(kinds[i], new Vector3(b.x + (i >= 2 ? 0.3 : -0.3) * Math.cos(b.yaw), this.innFloor + 1.84, b.z - (i >= 2 ? 0.3 : -0.3) * Math.sin(b.yaw)), b.yaw, kinds[i] === 'shield' ? 0.7 : 0.9); });
    this.drawProps(props, this.trophyGroup);
  }
  dispose(): void {
    const geos = new Set<BufferGeometry>(), mats = new Set<Material>();
    for (const root of [this.group, this.roomsGroup]) {
      root.traverse((o) => {
        const m = o as Mesh;
        if (!m.isMesh) return;
        geos.add(m.geometry);
        for (const mat of Array.isArray(m.material) ? m.material : [m.material]) if (mat && !mat.userData?.shared) mats.add(mat);
        (m as unknown as { dispose?: () => void }).dispose?.();
      });
    }
    for (const g of geos) g.dispose();
    for (const m of mats) m.dispose();
    for (const t of this.textures) t.dispose();
    this.textures.length = 0;
    this.freedMat.dispose();
    this.group.removeFromParent();
    this.roomsGroup.removeFromParent();
  }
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
  /**
   * The lights that fill it besides (asked, of the rooms: "the church room draws completely black", "the inn reads as one red box"): in
   * the inn a lamp's warm light over its middle and the day's, cool, by its door; in the church the day's through its windows down the
   * nave and the candles' warm by the altar. Lit by its fire and the lantern carried alone, the church was dark but at its altar, and the
   * inn all one red.
   */
  readonly fills: { at: Vector3; color: number; power: number }[];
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
    const wallM = litOf(new MeshStandardNodeMaterial(inn ? { map: T.wood.map, normalMap: T.wood.normal, color: 0xd8c4a8, roughness: 0.85 } : { map: stone.wall.map, normalMap: stone.wall.normal, color: 0xd8d4cc, roughness: 0.9 }), inn ? 0.16 : 0.22);
    const floorM = litOf(new MeshStandardNodeMaterial(inn ? { map: T.wood.map, normalMap: T.wood.normal, color: 0xa88a66, roughness: 0.8 } : { map: stone.floor.map, normalMap: stone.floor.normal, color: 0xc8c4bc, roughness: 0.85 }), inn ? 0.16 : 0.2);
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
      for (let k = 0; k < 4; k++) put('barrel', w / 2 - 0.5, -d / 2 + 2.2 + k * 1.1, rng.range(0, 6.3));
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
      this.fire = new Vector3(at.x, y + 1.6, at.z + d / 2 - 2.0); this.firePower = 9;
      this.fills = [{ at: new Vector3(at.x, y + 3.0, at.z), color: 0xffe0b8, power: 9 }, { at: new Vector3(at.x, y + 2.2, at.z - d / 2 + 1.2), color: 0xd8e4ff, power: 6 }];
    } else {
      // The nave: pews down either side of the aisle; the altar on its dais at the far end, candles, banners; the crypt's stair beside it.
      put('dais', 0, d / 2 - 2.2, Math.PI, [1.3, 1, 0.9]);
      put('altar', 0, d / 2 - 1.8, Math.PI, 1, 0.34);
      for (let k = 0; k < 5; k++) put('candlestick', -0.7 + k * 0.35, d / 2 - 1.8, 0, 1, 1.32, false);
      for (const s of [-1, 1]) { put('candelabrum', s * 1.9, d / 2 - 2.6, Math.PI, 1); put('banner', s * (w / 2 - 0.05), d / 2 - 3.5, s > 0 ? -Math.PI / 2 : Math.PI / 2, 1, 0, false); }
      for (let k = 0; k < 5; k++) for (const s of [-1, 1]) put('bench', s * 2.3, -d / 2 + 3 + k * 1.8, 0, [1.25, 1, 1]);
      this.keeperAt = new Vector3(at.x - 1.6, y, at.z + d / 2 - 3.6);
      for (const [x, z, look] of [[-2.3, -d / 2 + 4.6, { robe: 0x6a3a2a, hood: 0xc8b890 }], [2.3, -d / 2 + 8.2, { robe: 0x2a3a5a, hood: 0x3a4a6a }]] as [number, number, { robe: number; hood: number }][]) sit(look, x, z + 0.35, Math.PI);
      this.fire = new Vector3(at.x, y + 2.2, at.z + d / 2 - 2.2); this.firePower = 7;
      this.fills = [{ at: new Vector3(at.x, y + 4.5, at.z - d / 4), color: 0xdce6ff, power: 14 }, { at: new Vector3(at.x, y + 3.2, at.z + d / 4), color: 0xffdcaa, power: 10 }];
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
      if (stuff === 'web') { m.map = webTexture(); m.transparent = true; m.depthWrite = false; m.alphaTest = 0.08; }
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
