/**
 * Orcs coming up the slope, to be shot (asked: "the player can mow down and shoot at hordes of goblins crawling up the slope"; then
 * "lets make the goblins more like orcs (so larger and wearing similar clothes as the player but brown grayish outfit color)"): hordes
 * of them, a few to nine or so together, crouched and coming up the run towards the skier from well ahead of it, edging across towards
 * its line as they come; each the skier's own body, a little larger than the skier, its skin a greenish grey, with pointed ears and
 * tusks, dressed as the skier is (`dressAdventurer`) but in browns and greys, its sword at its hip; going in its crouched walk. Struck
 * by a round (`strike`), or run down by the skier, one falls as it is struck, thrown along the way it was struck, and lies a while
 * before it sinks into the snow. Those the skier has gone by are let go of, and more come.
 *
 * And not only orcs (asked: "we need more monster variety besides our orcs"): each horde is of one kind of foe (`FOES`,
 * `slopeFoes.ts`), goblins, wolves, the frozen dead or yetis as well as orcs, each its own size, pace and pack, and some taking more
 * than one blow to bring down: struck and not brought down, one reels a moment and comes on.
 */
import {
  CylinderGeometry, Group, IcosahedronGeometry, InstancedMesh, Matrix4, Mesh, MeshBasicMaterial, MeshStandardMaterial, type Object3D, Quaternion, RingGeometry, type Scene,
  SphereGeometry, TorusGeometry, Vector3,
} from 'three';
import { Rng } from '../src/core/rng';
import type { FigureLibrary } from '../src/figures/library';
import { FOES, type FoeKind, type FoeName, type Gait, type Maker } from './slopeFoes';

export type { FoeKind } from './slopeFoes';

/** The run the orcs come up: its snow's height, a point along and across it and which way it goes, its path's edges, its length. */
export interface HordeGround {
  ground(x: number, z: number): number;
  at(s: number, left: number): { x: number; z: number; dx: number; dz: number };
  edges(s: number): [number, number];
  length: number;
  /**
   * On a run that parts in two (`Land.ways`): which way is ridden, and the run seen along another, with where the skier is against it.
   * Each foe keeps to the way it came up (`Foe.way`): had all of them been reckoned along the way ridden, every one there was would
   * have leapt onto the other as the skier crossed from one way's path onto the other's (asked: "the two path runs like lakewall
   * (east) still have some kind of split that causes enemies to appear and disappear when crossing the invisible boundary").
   */
  way?: number;
  /** How many ways the run has (`other` is asked of each but `way`). */
  ways?: number;
  other?(w: number): HordeWay;
}
/** The run along one of its ways not ridden, and where the skier is against it (`HordeGround.other`). */
export interface HordeWay { at: HordeGround['at']; edges: HordeGround['edges']; length: number; down: number; left: number }
/** Where the skier is: in the scene, along the run and across it, and how fast it goes; and how near a body must come to be run down. */
export interface Quarry { at: Vector3; down: number; left: number; v: Vector3; reach: number }
/**
 * Somewhere walled the orcs come at the one on foot through, rather than up a run (a dungeon): where one may come from, out of the way
 * of `from`; which way to go from `p` to come at `to`, round the walls; the floor's height; and a step from (`x`, `z`) toward (`tx`, `tz`)
 * as the walls let a body `r` across its middle go. Each is told, `y`, the height the one asking is at, for a place where one way passes
 * over another (the deeps), so that a floor is the one it stands on and not the one above or below it.
 */
export interface Den {
  spawn(rng: Rng, from: Vector3): Vector3 | null;
  way(p: Vector3, to: Vector3): Vector3;
  floor(x: number, z: number, y?: number): number;
  walk(x: number, z: number, tx: number, tz: number, r: number, y?: number): [number, number];
  /** Whether what stands at a point is to be drawn: in sight of the one on foot (the dark of the dungeon hides the rest). */
  shows?(p: Vector3): boolean;
  /**
   * What lies where one knocked back would go: the chasm's pit, which it falls into; a trap's plate, which looses its darts at it; or
   * nothing.
   */
  hazard?(x: number, z: number, y: number): 'pit' | 'trap' | null;
  /** How much more (or less) often each kind comes here than its own chance has it: a tomb's dead, a prison's orcs, a vault's goblins. */
  favour?(kind: string): number;
}

/**
 * How many there may be out at once (each is the skier's body and its clothes, some thirty thousand triangles), of every kind together;
 * how far ahead of the skier they come from.
 */
const MOST = 26, AHEAD: [number, number] = [120, 230];
/** How far from the skier one coming up a way of the run it is not on sinks away (`HordeGround.other`): further than any comes from, and too far to be made out. */
const SINKS = 260;
/**
 * How far beyond the edge of a way not ridden the skier may be for a horde to come up that way rather than the one ridden, and how
 * often one does then: near where a run parts, where either way is in sight of the other.
 */
const NEAR = 60, ACROSS = 0.5;
/** How hard the skier strikes what it runs down: enough to bring down any but the great ones and the dead. */
const RUN_DOWN = 3;
/**
 * The season's last, on the snow below the summit (`Horde.due` with `last`; asked: "The season's last fight", the roadmap's "the last
 * one has no arena or fight of its own, only a name and three times the strength"). Larger than any yeti met before it (`grown`). It
 * throws ice at the skier: it lifts a boulder of it over its head, which grows there as it is held (`lift`, seconds, in each of its three
 * parts), and heaves it at where the skier will be when it comes down, the snow there marked from the throw until it lands; the skier
 * within `reach` of where it lands, and no higher over the snow than `over`, is struck, slowed hard, its flow lost, and the great one
 * has some of its strength back (`back`, of all of it; never more than it had as its part began). It throws every so often (`every`),
 * from between `range` metres off, the ice in the air for as long as the throw is far (`flight`). (Tried by script: a rider going
 * on down its line was struck by none of five throws, and one stood still by nearly every one, which is what it is to teach.) At three fifths of its strength it
 * calls a pack of wolves down into its pen (`wolves`), which come between it and the skier; at three tenths it rages, quicker, and
 * throws two at a time, one where the skier will be and one where it is.
 */
export const LAST = {
  grown: 1.3, every: [4.6, 3.4, 2.4], lift: [1.0, 0.85, 0.7], range: [9, 55] as [number, number], reach: 2.6, over: 1.8,
  flight: [0.95, 1.7] as [number, number], back: 0.05, wolves: 4, first: 3,
};
/** How much ice may be in the air at once, and held over a head. */
const ICE = 8;
/** A boulder of ice in the air: from where, to where, how long it has flown and will fly, how high it goes over the line between. */
interface Ice { from: Vector3; to: Vector3; t: number; of: number; high: number; spin: Vector3 }

interface Foe {
  kind: FoeKind; gait: Gait; size: number;
  /** Where it is along the run and across it, and in the scene; how fast it comes; which way it faces; how many more blows it takes. */
  s: number; left: number; p: Vector3; pace: number; yaw: number; hp: number;
  /** Which way down a run that parts it came up, and keeps to (`HordeGround.way`); how long it has been sinking away, off another. */
  way: number; sunk: number;
  /**
   * `come` while it comes up the slope; `down` once it has fallen (how long since, and how it was thrown); `taken`, its body the page's
   * a while, sent off far away (`onTaken`); `gone`, waiting to come.
   */
  state: 'come' | 'down' | 'taken' | 'gone'; since: number; v: Vector3;
  /** Beaten and on its knees, waiting for the last blow (`FoeKind.kneels`). */
  kneeling: boolean;
  /** How much longer it reels from a blow that did not bring it down; how much longer before the skier can run it down again. */
  reel: number; bumped: number;
  /** Whether its meshes are drawn into the sun's shadows now: only near the skier, about which those are kept. */
  casts: boolean;
  /** For a great one: the name it goes by this time it comes; whether the skier has come to it (`bosses`); how many times it has come. */
  title: string; met: boolean; comes: number;
  /** Kept within the pen where it came (`Horde.pen`), not let go of behind the skier. */
  penned: boolean;
  /** In a den, when it may strike again. */
  next: number;
  /**
   * In a den, how long is left of its wind-up to a blow (none while it is not winding up), and how long the wind-up it began was: it
   * stands and turns to the one it strikes at, and lunges at the end; and how hard it was knocked, still going (metres a second).
   */
  wind: number; windOf: number; kb: Vector3;
  /**
   * In a den, what it does there (asked: "three enemy roles (archer, shield, rising dead) and a boss with phases"): comes at it and
   * strikes (`brute`); keeps its distance and looses arrows (`archer`, a goblin); turns aside blows from in front, but while it winds up
   * (`shield`, an orc, a shield on its arm, `gear`); gets up again once, a while after it falls (`riser`, one of the dead; `rise`, how
   * long until it does, and whether it has); and a great one's phase, as its strength goes (`phase`).
   */
  role: 'brute' | 'archer' | 'shield' | 'riser' | 'sled'; gear: Object3D | null; rise: number; risen: boolean; phase: number;
  /** On a tea tray down the run (`sleds`): how much gold it has snatched, and is making off with. */
  stole: number;
  /** How many times as strong as its kind it is (a crypt's lord, `summon`). */
  strong: number;
  /**
   * The season's last (`LAST`): whether this is it; how much larger than its own size it has been made, to be made its own size again
   * when it is let go of; how long until it throws again; how long is left of its lifting the ice over its head (none while it is not);
   * and how strong it was as its part began, as strong as a strike lets it come back to.
   */
  last: boolean; grown: number; throwIn: number; lifting: number; partTop: number;
}
/** How long each kind winds up to a blow in a den, in seconds: a goblin quick, the dead slow, the barrow-king slowest; seen, to be stepped out of. */
const WIND: Partial<Record<string, number>> = { goblin: 0.42, orc: 0.58, draugr: 0.72, 'barrow-king': 0.9 };
/**
 * Where a great one is kept while it is fought (`slope.ts` lays a pipe below it): along the run from `lo` to `hi`, and `half` either
 * side of `mid` across it.
 */
export interface Pen { lo: number; hi: number; mid: number; half: number }
/** A great one the skier has come to: which (the same while it comes), its name, how strong it is still, and whether it has fallen. */
export interface Boss { id: string; title: string; kind: FoeName; hp: number; most: number; down: boolean; kneeling: boolean; last: boolean }
/** How near a great one comes before the skier is reckoned to have come to it; how long its bar stays once it has fallen. */
const MEET = 55, FELLED = 2.6;

export class Horde {
  private readonly foes: Foe[] = [];
  private readonly rng = new Rng('orcs');
  /** (The great ones' names drawn apart: drawn from `rng`, every horde after the first yeti came somewhere else.) */
  private readonly naming = this.rng.fork('titles');
  /** (Which way a horde comes up, where a run parts, drawn apart too: hordes on a run of one way come as they always did.) */
  private readonly parting = this.rng.fork('parting');
  /** In a den: how long it has been gone through, and when a great one last came there. */
  private denClock = 0;
  private greatAt = -Infinity;
  /** Whether the one struck at in a den is out of the way of blows a moment (`slope.ts`, its dodge): each wind-up ending then misses. */
  dodging = false;
  /** A great one on foot under the mountain let go of, too far behind. */
  onLeft?: () => void;
  /** Told of a blow that fell on nothing, of one knocked into a pit, and of one knocked onto a trap's plate (and whether it fell). */
  onWhiff: ((at: Vector3, kind: FoeKind) => void) | null = null;
  onPit: ((at: Vector3, kind: FoeKind, who: number) => void) | null = null;
  onTrap: ((at: Vector3, down: boolean, kind: FoeKind, who: number) => void) | null = null;
  /**
   * A raid of goblins on tea trays (asked: "Goblins raiding on tea-tray sleds and you chase them down the piste"): `n` of them, out on the
   * run some way up behind the skier (`q`), coming down after it (`update`). Gives back how many came (none while too few bodies are made).
   */
  sleds(n: number, g: HordeGround, q: Quarry): number {
    const k = FOES.find((f) => f.name === 'goblin');
    if (!k) return 0;
    const waiting = this.foes.filter((b) => b.kind === k && b.state === 'gone').slice(0, n);
    waiting.forEach((b, i) => {
      Object.assign(b, { state: 'come', since: 1, pace: 0, next: 0, hp: k.hp, reel: 0, bumped: 0, penned: false, met: false, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3(), way: g.way ?? 0, sunk: 0 });
      this.roleOf(b, 'sled');
      b.s = q.down - 26 - i * 5 - this.rng.range(0, 4); b.left = q.left + this.rng.range(-5, 5);
      const at = g.at(b.s, b.left);
      b.p.set(at.x, g.ground(at.x, at.z), at.z);
      b.gait.go(0, this.rng.range(0, 1));
      b.gait.model.visible = true;
    });
    return waiting.length;
  }
  /** Told of a snatch at the skier's gold (gives back how much was taken), and of gold dropped by a thief brought down. */
  onSteal: ((at: Vector3) => number) | null = null;
  onRecover: ((at: Vector3, gold: number) => void) | null = null;
  /** Told of a blow turned aside by a shield, of one of the dead got up again, and of a great one's phase (its strength going). */
  onBlock: ((at: Vector3, kind: FoeKind) => void) | null = null;
  onRise: ((at: Vector3, kind: FoeKind) => void) | null = null;
  onPhase: ((at: Vector3, kind: FoeKind, phase: number, title: string) => void) | null = null;
  private static gearAssets: {
    wood: MeshStandardMaterial; iron: MeshStandardMaterial; tray: MeshStandardMaterial;
    sledBase: CylinderGeometry; sledRim: TorusGeometry; shieldDisc: CylinderGeometry; shieldRim: TorusGeometry; shieldBoss: SphereGeometry; bow: TorusGeometry;
  } | null = null;
  private static gearKit() {
    return (Horde.gearAssets ??= {
      wood: new MeshStandardMaterial({ color: 0x6a4a2c, roughness: 0.85 }),
      iron: new MeshStandardMaterial({ color: 0x55555c, roughness: 0.5, metalness: 0.7 }),
      tray: new MeshStandardMaterial({ color: 0xc0c4c8, roughness: 0.25, metalness: 0.85 }),
      sledBase: new CylinderGeometry(0.55, 0.5, 0.05, 20),
      sledRim: new TorusGeometry(0.53, 0.025, 4, 24).rotateX(Math.PI / 2).translate(0, 0.04, 0),
      shieldDisc: new CylinderGeometry(0.4, 0.4, 0.06, 16).rotateX(Math.PI / 2),
      shieldRim: new TorusGeometry(0.4, 0.03, 4, 20),
      shieldBoss: new SphereGeometry(0.08, 8, 6),
      bow: new TorusGeometry(0.42, 0.018, 4, 16, Math.PI * 1.1).rotateZ(-Math.PI * 0.55),
    });
  }
  /** One given its role in a den, and what it carries for it: a shield on its arm, a bow in its hand; nothing else. */
  private roleOf(b: Foe, role: Foe['role']): void {
    b.role = role; b.risen = false; b.rise = 0; b.phase = 0; b.strong = 1; b.stole = 0;
    if (b.gear) { b.gear.removeFromParent(); b.gear = null; }
    if (role !== 'shield' && role !== 'archer' && role !== 'sled') return;
    const g = new Group(), k = Horde.gearKit();
    if (role === 'sled') {
      // (A tea tray, its rim turned up, under its feet.)
      g.add(new Mesh(k.sledBase, k.tray), new Mesh(k.sledRim, k.tray));
      g.position.set(0, 0.02, 0);
      g.scale.setScalar(1 / Math.max(0.5, b.gait.model.scale.x || 1));
      b.gait.model.add(g);
    } else if (role === 'shield') {
      g.add(new Mesh(k.shieldDisc, k.wood), new Mesh(k.shieldRim, k.iron), new Mesh(k.shieldBoss, k.iron));
      const arm = b.gait.model.getObjectByName('lowerarm_l');
      if (arm) {
        // Attach to the left forearm bone so the shield swings naturally with the foe's stride and attacks instead of floating rigidly.
        g.position.set(0, 0.14, 0.09);
        g.rotation.set(Math.PI * 0.5, 0, 0);
        arm.add(g);
      } else {
        g.position.set(0.28, 0.95, 0.38);
        g.scale.setScalar(1 / Math.max(0.5, b.gait.model.scale.x || 1));
        b.gait.model.add(g);
      }
    } else {
      g.add(new Mesh(k.bow, k.wood));
      const hand = b.gait.model.getObjectByName('hand_l');
      if (hand) {
        g.position.set(0, 0.06, 0.04);
        g.rotation.set(0, Math.PI * 0.5, Math.PI * 0.5);
        hand.add(g);
      } else {
        g.position.set(-0.3, 0.8, 0.3);
        g.scale.setScalar(1 / Math.max(0.5, b.gait.model.scale.x || 1));
        b.gait.model.add(g);
      }
    }
    b.gear = g;
  }
  /** The arrows loosed by archers, in flight: where each is, how fast and which way, how long it has flown, and who loosed it. */
  private readonly arrows: { p: Vector3; v: Vector3; t: number; who: number }[] = [];
  private arrowMesh: InstancedMesh | null = null;
  /** An arrow loosed by `b` at where `to` is now, a little ahead of it, fast. */
  private loose(b: Foe, to: Vector3): void {
    const from = b.p.clone().setY(b.p.y + 1.1 * b.size), aim = to.clone().setY(to.y + 1.1), v = aim.sub(from).normalize().multiplyScalar(17);
    this.arrows.push({ p: from, v, t: 0, who: this.foes.indexOf(b) });
    this.onLoose?.(from, b.kind);
  }
  /** Told of an arrow loosed (for its sound). */
  onLoose: ((at: Vector3, kind: FoeKind) => void) | null = null;
  private readonly arrowM = new Matrix4();
  private readonly arrowQ = new Quaternion();
  private readonly arrowZ = new Vector3(0, 0, 1);
  private readonly arrowOne = new Vector3(1, 1, 1);
  private readonly arrowTmp = new Vector3();
  private readonly arrowStep = new Vector3();
  private readonly arrowWas = new Vector3();
  private readonly arrowAt = new Vector3();
  private readonly arrowNear = new Vector3();
  /** The arrows a moment on: flown, and striking the one aimed at as it passes, unless it is out of the way (`dodging`); into a wall, gone. */
  private flyArrows(dt: number, den: Den, q: Quarry, strike: (from: Vector3, kind: FoeKind, who: number) => void): void {
    if (!this.arrows.length) {
      if (this.arrowMesh && this.arrowMesh.count !== 0) { this.arrowMesh.count = 0; this.arrowMesh.instanceMatrix.needsUpdate = true; }
      return;
    }
    if (!this.arrowMesh) {
      const shaft = new CylinderGeometry(0.012, 0.012, 0.7, 4).rotateX(Math.PI / 2);
      this.arrowMesh = new InstancedMesh(shaft, new MeshStandardMaterial({ color: 0x8a6a40, roughness: 0.8 }), 16);
      this.arrowMesh.frustumCulled = false;
      this.scene.add(this.arrowMesh);
    }
    const m = this.arrowM, turn = this.arrowQ, Z = this.arrowZ, one = this.arrowOne, step = this.arrowStep, was = this.arrowWas, at = this.arrowAt, near = this.arrowNear, tmp = this.arrowTmp;
    for (let i = this.arrows.length - 1; i >= 0; i--) {
      const a = this.arrows[i];
      a.t += dt;
      step.copy(a.v).multiplyScalar(dt); was.copy(a.p);
      a.p.add(step);
      // (Past the one aimed at: within half a metre of the line it flew this moment.)
      at.set(q.at.x, q.at.y + 1.1, q.at.z);
      const u = Math.max(0, Math.min(1, tmp.subVectors(at, was).dot(step) / (step.lengthSq() || 1)));
      const d = near.copy(was).addScaledVector(step, u).distanceTo(at);
      const [wx, wz] = den.walk(was.x, was.z, a.p.x, a.p.z, 0.05, a.p.y), walled = Math.hypot(wx - a.p.x, wz - a.p.z) > 0.05;
      if (d < 0.55 && !this.dodging) { const b = this.foes[a.who]; if (b) strike(a.p.clone(), b.kind, a.who); this.arrows.splice(i, 1); continue; }
      if (walled || a.t > 1.2) { this.arrows.splice(i, 1); continue; }
    }
    for (let i = 0, n = Math.min(16, this.arrows.length); i < n; i++) {
      const a = this.arrows[i];
      this.arrowMesh.setMatrixAt(i, m.compose(a.p, turn.setFromUnitVectors(Z, tmp.copy(a.v).normalize()), one));
    }
    this.arrowMesh.count = Math.min(16, this.arrows.length);
    this.arrowMesh.instanceMatrix.needsUpdate = true;
  }
  /** The middle of the nearest great one still coming within `r` metres of `at`, for a light to be set on it; none. */
  greatNear(at: Vector3, r = 30): Vector3 | null {
    let best: Foe | null = null, d = r;
    for (const b of this.foes) if (b.state === 'come' && b.kind.titles && b.p.distanceTo(at) < d) { d = b.p.distanceTo(at); best = b; }
    return best ? this.middleOf(best) : null;
  }
  /** Each winding up to a blow in a den: where it stands, how far into its wind-up (0 to 1), and how large it is. */
  windups(): { at: Vector3; k: number; size: number }[] { return this.foes.filter((b) => b.state === 'come' && b.wind > 0).map((b) => ({ at: b.p.clone(), k: 1 - b.wind / b.windOf, size: b.size })); }
  /** The den last gone through (`within`): for a script calling a pack out at a place in it (`comeAt`). */
  private den: Den | null = null;
  private making = false;
  private readonly scratch = new Vector3();
  private readonly ball = new Vector3();
  /** Each kind's body, made once, and a maker of copies of it. */
  private readonly bodies = new Map<FoeName, Promise<Maker>>();
  /** How many have been brought down this run. */
  downed = 0;
  /** Only this kind to come, if any (for a script trying it), wherever down the run. */
  only: FoeName | null = null;
  /**
   * Told of each horde of great ones as it comes, where (along the run, across it): may lay a pen for them (`pen`), which they are kept
   * in. And the pen, while there is one.
   */
  onGreat: ((s: number, left: number, last: boolean) => void) | null = null;
  pen: Pen | null = null;
  /**
   * A great one due up the run under a name of its own, so many times as strong as its kind (the season's last, at the summit:
   * `slope.ts`): brought on alone as the skier comes within reach of where it waits, `s` along the run, whatever else was to come,
   * its ring laid for it as any great one's is. Forgotten once it has come.
   */
  due: { kind: FoeName; s: number; title: string; strong: number; last?: boolean } | null = null;
  /** How much harder every blow strikes than it is given (a weapon found, `slopeLoot.ts`; 1, as it is). */
  might = 1;
  /** The name of the last great one brought down, for what it leaves (`slopeLoot.ts`). */
  lastGreat = '';
  /**
   * Told of one brought to its knees and struck again: its body, where it is, how large; the page sends it off far away and hands it
   * back (`release`) once it is gone.
   */
  onTaken: ((model: Object3D, at: Vector3, size: number, kind: FoeKind) => void) | null = null;
  /** Told of ice thrown by the season's last (where from), and of where it came down: whether it struck the skier, and how much strength that gave back. */
  onHurl: ((from: Vector3) => void) | null = null;
  onIce: ((at: Vector3, struck: boolean, back: number) => void) | null = null;
  /** How many throws of ice the season's last has made, and how many struck, this run. */
  private hurled = { thrown: 0, struck: 0 };
  private readonly ice: Ice[] = [];
  private readonly iceMesh: InstancedMesh;
  private readonly markMesh: InstancedMesh;
  /** How far ahead of the skier a horde comes from (nearer, for a script that would see them soon). */
  ahead: [number, number] = AHEAD;
  /** How many there may be out at once, coming and fallen (each kind's share of it waiting besides); a horde comes while fewer than two fifths of as many are coming. */
  most = MOST;
  /**
   * `onStruck`, told where each struck is (its middle), how it was thrown, how large it is, whether it fell, and whether it bleeds (a
   * blade or a round brings it down; not fire or lightning, and not the frozen dead), for its blood to be spilt.
   */
  constructor(private readonly library: FigureLibrary, private readonly scene: Scene, private readonly dress: (o: Object3D) => void, private readonly onStruck?: (at: Vector3, push: Vector3, size: number, fell: boolean, bloody: boolean) => void) {
    // (The season's last's ice, and the marks on the snow where it will come down: made now and kept in the scene unseen, so that what
    // they are drawn with is made ready as the page opens, and not as the first is thrown.)
    this.iceMesh = new InstancedMesh(new IcosahedronGeometry(0.75, 1), new MeshStandardMaterial({ color: 0xd8ebff, roughness: 0.22, emissive: 0x27496e, emissiveIntensity: 0.6, flatShading: true }), ICE);
    this.markMesh = new InstancedMesh(new RingGeometry(0.82, 1, 40).rotateX(-Math.PI / 2), new MeshBasicMaterial({ color: 0xc0281e, transparent: true, opacity: 0.8, depthWrite: false }), ICE);
    for (const m of [this.iceMesh, this.markMesh]) { m.frustumCulled = false; m.visible = false; m.count = 1; m.setMatrixAt(0, new Matrix4().makeScale(0, 0, 0)); scene.add(m); }
    this.markMesh.renderOrder = 1;
  }

  private bodyOf(k: FoeKind): Promise<Maker> {
    let made = this.bodies.get(k.name);
    if (!made) { made = k.body(this.library); this.bodies.set(k.name, made); }
    return made;
  }
  /** How many of a kind there may be. */
  private cap(k: FoeKind): number { return Math.max(1, Math.round(this.most * k.share)); }

  /**
   * Every kind's body made ahead of need (each takes some part of a second, which riding along would feel), while the page is opening,
   * the orc's first; and the first of each made from them, hidden, so that what it is drawn with can be made ready before any comes.
   */
  async prepare(): Promise<void> {
    await this.bodyOf(FOES[0]);
    await Promise.all(FOES.map((k) => this.bodyOf(k)));
    if (this.making) return;
    this.making = true;
    try { for (const k of FOES) if (!this.foes.some((b) => b.kind === k)) await this.make(k); } finally { this.making = false; }
  }

  /** One made (one a frame or so until there are enough of each kind): a copy of its kind's body, its size its own. */
  private async make(kind: FoeKind): Promise<void> {
    const maker = await this.bodyOf(kind), size = this.rng.range(...kind.size), gait = maker(size, this.rng.next());
    this.dress(gait.model);
    gait.model.visible = false;
    this.scene.add(gait.model);
    this.foes.push({ kind, gait, size, s: 0, left: 0, way: 0, sunk: 0, p: new Vector3(), pace: 1, yaw: 0, hp: kind.hp, state: 'gone', since: 0, v: new Vector3(), reel: 0, bumped: 0, casts: true, title: '', met: false, comes: 0, penned: false, next: 0, kneeling: false, wind: 0, windOf: 0, kb: new Vector3(), last: false, grown: 1, throwIn: 0, lifting: 0, partTop: 0, role: 'brute', gear: null, rise: 0, risen: false, phase: 0, strong: 1, stole: 0 });
  }
  /** The kind fewest of which have been made, against how many there may be; none, when there are enough of each. */
  private wanting(): FoeKind | null {
    let best: FoeKind | null = null, least = 1;
    for (const k of FOES) {
      const made = this.foes.filter((b) => b.kind === k).length / this.cap(k);
      if (made < least) { least = made; best = k; }
    }
    return best;
  }

  /**
   * A frame on, by `dt`: more come where there are too few ahead; each comes on, or lies where it fell. Gives back those the skier ran
   * down: where, and what they were.
   */
  update(dt: number, g: HordeGround, q: Quarry): { at: Vector3; kind: FoeKind }[] {
    const ran: { at: Vector3; kind: FoeKind }[] = [];
    if (!this.making) { const k = this.wanting(); if (k) { this.making = true; void this.make(k).finally(() => { this.making = false; }); } }
    // A horde comes, from well ahead, when there are too few coming: of a kind drawn by chance from those that come this far down the
    // run and have enough waiting.
    // (Where from is drawn by chance only when a horde may come: drawn every frame, which hordes came where went by how many frames
    // had been drawn, and the orc hunt was never twice the same.)
    // (Each kind keeps bodies of its own waiting, more of them all told than `most`; but no more than `most` are out on the run at once,
    // coming or fallen, which is what costs the drawing.)
    const coming = this.foes.filter((b) => b.state === 'come').length, room = this.most - this.about;
    if (this.due && !this.pen && this.due.s - q.down < this.ahead[1] && this.due.s > q.down + 30 && this.due.s < g.length - 40) {
      const d = this.due, k = FOES.find((f) => f.name === d.kind && f.titles && f.from <= 1), b = k && this.foes.find((x) => x.kind === k && x.state === 'gone');
      if (k && b) {
        const [lo, hi] = g.edges(d.s), mid = (lo + hi) / 2;
        Object.assign(b, { s: d.s, left: mid, way: g.way ?? 0, sunk: 0, state: 'come', since: 0, pace: this.rng.range(...k.pace), hp: k.hp * d.strong, reel: 0, bumped: 0, met: false, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3() });
        this.roleOf(b, 'brute');
        b.title = d.title; b.strong = d.strong;
        if (d.last) {
          b.last = true; b.grown = LAST.grown; b.size *= LAST.grown; b.gait.model.scale.multiplyScalar(LAST.grown);
          b.throwIn = LAST.first; b.lifting = 0; b.partTop = b.hp;
        }
        b.gait.go(b.pace, this.rng.next());
        b.gait.model.visible = true;
        this.due = null;
        if (this.onGreat) { this.onGreat(d.s, mid, !!d.last); if (this.pen) b.penned = true; }
      }
    }
    if (coming < Math.round(this.most * 0.4)) {
      const free = (k: FoeKind) => this.foes.filter((b) => b.kind === k && b.state === 'gone');
      const ready = FOES.filter((k) => (this.only ? k.name === this.only : q.down >= k.from * g.length) && Math.min(free(k).length, room) >= Math.min(k.pack[0], this.cap(k)));
      const s0 = ready.length ? q.down + this.rng.range(...this.ahead) : Infinity;
      if (s0 < g.length - 40) {
        let pick = this.rng.range(0, ready.reduce((n, k) => n + k.chance, 0)), kind = ready[0];
        for (const k of ready) { if (pick < k.chance) { kind = k; break; } pick -= k.chance; }
        // Near where the run parts, up either way: the way not ridden is in sight there, and only ever empty, with every horde coming
        // up the one ridden, it was a run of its own and not one place (asked: foes "near the fork", the two ways "one connected area").
        // A great one comes up the way ridden only, where its ring is laid. (Up the other, as far ahead along it as the skier is along
        // its own, and only where it is near enough to be seen: further, it would sink away again as soon as it had come.)
        let way = g.way ?? 0, on: HordeWay | null = null, at0 = s0;
        if (!kind.titles && g.other && (g.ways ?? 1) > 1) {
          const near: { w: number; o: HordeWay; s: number }[] = [];
          for (let w = 0; w < g.ways!; w++) {
            if (w === way) continue;
            const o = g.other(w), [lo, hi] = o.edges(Math.max(0, Math.min(o.length, o.down))), s = o.down + (s0 - q.down);
            if (o.down < 0 || o.down > o.length || Math.max(lo - o.left, o.left - hi) > NEAR || s >= o.length - 40) continue;
            const p = o.at(s, (lo + hi) / 2);
            if (Math.hypot(p.x - q.at.x, p.z - q.at.z) < SINKS - 40) near.push({ w, o, s });
          }
          if (near.length && this.parting.chance(ACROSS)) { const c = near[this.parting.int(0, near.length - 1)]; way = c.w; on = c.o; at0 = c.s; }
        }
        const waiting = free(kind), [lo, hi] = (on ?? g).edges(at0), mid = this.rng.range(lo + 3, hi - 3), n = Math.min(waiting.length, room, this.rng.int(...kind.pack));
        for (let k = 0; k < n; k++) {
          const b = waiting[k], s = at0 + this.rng.range(-kind.spread, kind.spread), left = mid + this.rng.range(-0.8, 0.8) * kind.spread;
          Object.assign(b, { s, left, way, sunk: 0, state: 'come', since: 0, pace: this.rng.range(...kind.pace), hp: kind.hp, reel: 0, bumped: 0, met: false, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3() });
          // (Whatever it was under the mountain or on a tea tray, it is not now: a body that had carried a shield in a den came up the
          // run still turning aside every blow from in front, and one that had ridden a tray was let go the moment it came.)
          this.roleOf(b, 'brute');
          if (kind.titles) b.title = this.naming.pick(kind.titles);
          b.gait.go(b.pace, this.rng.next());
          b.gait.model.visible = true;
        }
        if (kind.titles && this.onGreat && !this.pen) {
          this.onGreat(s0, mid, false);
          if (this.pen) for (let k = 0; k < n; k++) waiting[k].penned = true;
        }
      }
    }
    for (const b of this.foes) {
      if (b.state === 'gone' || b.state === 'taken') continue;
      b.since += dt;
      if (b.state === 'come' && b.kneeling) {
        // (On its knees: where it went down, turned to the skier, waiting. Left far behind up the run, let go of, as one still coming
        // is: it had knelt there for the rest of the run, its bar across the picture, and its body not to be had for another.)
        if (b.s < q.down - 60 && !(b.penned && this.pen)) { this.letGo(b); continue; }
        b.p.y = g.ground(b.p.x, b.p.z);
        const want = Math.atan2(q.at.x - b.p.x, q.at.z - b.p.z);
        b.yaw += Math.max(-dt, Math.min(dt, ((want - b.yaw + 3 * Math.PI) % (2 * Math.PI)) - Math.PI));
      } else if (b.state === 'come' && b.role === 'sled') {
        // On a tea tray, down the run after the skier from behind, quicker than it and drawing in to its line; come up to it, a snatch at
        // its gold (`onSteal`), then away on down ahead of it with it, quicker still, and off to one side: brought down, it drops it
        // (`onRecover`). Ridden into before it has snatched anything, run down. Far behind or far ahead, let go of.
        b.reel = Math.max(0, b.reel - dt); b.bumped = Math.max(0, b.bumped - dt);
        const speed = q.v.length(), behind = q.down - b.s, chase = b.stole ? speed + 6 : speed + (behind > 4 ? 5 : behind > -1 ? 2 : -1);
        const was = g.at(b.s, b.left);
        b.s += Math.max(4, chase) * (b.reel > 0 ? 0.4 : 1) * dt;
        const toward = b.stole ? q.left + (b.left > q.left ? 9 : -9) : q.left;
        b.left += Math.max(-3.5 * dt, Math.min(3.5 * dt, toward - b.left));
        const at = g.at(b.s, b.left), mx = at.x - was.x, mz = at.z - was.z;
        if (Math.hypot(mx, mz) > 1e-5) b.yaw = Math.atan2(mx, mz);
        b.p.set(at.x, g.ground(at.x, at.z) + 0.05, at.z);
        if (b.s < q.down - 70 || b.s > q.down + 60 || b.s > g.length - 30) { this.letGo(b); continue; }
        if (b.bumped <= 0 && Math.hypot(b.p.x - q.at.x, b.p.z - q.at.z) < q.reach + 0.5 && Math.abs(b.p.y - q.at.y) < 2) {
          b.bumped = 1;
          if (!b.stole && behind > -1.5) { b.stole = this.onSteal?.(this.middleOf(b)) ?? 0; }
          else { const at2 = this.middleOf(b), struck = this.strike(b, q.v.clone().multiplyScalar(0.6).add(new Vector3(0, 4, 0)), RUN_DOWN); if (struck?.down) ran.push({ at: at2, kind: b.kind }); }
        }
      } else if (b.state === 'come') {
        // Up the run, and across towards the skier's line, the nearer the more; hardly at all while it reels from a blow.
        b.reel = Math.max(0, b.reel - dt); b.bumped = Math.max(0, b.bumped - dt);
        const slow = b.reel > 0 ? 0.2 : 1, pen = b.penned ? this.pen : null;
        // (Along its own way, and after the skier as it lies against that way: on a run of one way, or on the way ridden, the run's.)
        const w = b.way !== (g.way ?? 0) && g.other ? g.other(b.way) : null, at_ = w ? w.at : g.at, down = w ? w.down : q.down, left = w ? w.left : q.left;
        // (Off a way not ridden and far from the skier, sinking back into the snow as it climbed out of it, and then let go of: it would
        // have gone on up its own way, unseen, long after the skier had gone down the other, and kept fewer coming where it rides.)
        if (w && !b.penned && (b.sunk > 0 || Math.hypot(b.p.x - q.at.x, b.p.z - q.at.z) > SINKS)) {
          b.sunk += dt;
          b.p.y = g.ground(b.p.x, b.p.z) - (b.sunk / 1.2) * 1.9 * b.size;
          b.gait.model.position.copy(b.p);
          b.gait.update(dt, true);
          if (b.sunk > 1.2) this.letGo(b);
          continue;
        }
        const was = at_(b.s, b.left), across = Math.max(-1, Math.min(1, (left - b.left) / 12)) * 0.6 * b.kind.hunt;
        if (pen) {
          // Penned: after the skier, up or down the run and across it, as far as the pen goes; standing its ground once it is there.
          const ts = Math.max(pen.lo, Math.min(pen.hi, down)), tl = Math.max(pen.mid - pen.half, Math.min(pen.mid + pen.half, left));
          const ds = ts - b.s, dl = tl - b.left, far = Math.hypot(ds, dl), step = Math.min(far, b.pace * slow * (b.lifting > 0 ? 0.25 : 1) * dt);
          if (far > 0.05) { b.s += (ds / far) * step; b.left += (dl / far) * step; }
        } else { b.s -= b.pace * slow * dt; b.left += across * slow * dt; }
        const at = at_(b.s, b.left), mx = at.x - was.x, mz = at.z - was.z;
        if (Math.hypot(mx, mz) > 1e-5) b.yaw = Math.atan2(mx, mz);
        // (Climbing up out of the snow over its first moments, as it sinks into it when it is done with: none stands there all at once.)
        b.p.set(at.x, g.ground(at.x, at.z) - Math.max(0, 1 - b.since / 0.9) * 1.9 * b.size, at.z);
        if (b.last && pen) this.lastFights(b, dt, g, q, pen);
        // (Gone by: let go of. Run down: thrown on along the skier's way and up.)
        if (b.s < down - 30 && !(b.penned && this.pen)) { this.letGo(b); continue; }
        if (b.kind.titles && Math.hypot(b.p.x - q.at.x, b.p.z - q.at.z) < MEET) b.met = true;
        if (b.bumped <= 0 && Math.hypot(b.p.x - q.at.x, b.p.z - q.at.z) < q.reach + 0.2 * b.size * (b.kind.balls[0][2] / 0.42) && Math.abs(b.p.y - q.at.y) < 2 + Math.max(0, b.size - 1.2)) {
          const at2 = this.middleOf(b), struck = this.strike(b, q.v.clone().multiplyScalar(0.6).add(new Vector3(0, 4, 0)), RUN_DOWN);
          if (struck?.down) ran.push({ at: at2, kind: b.kind });
          b.bumped = 0.8;
        }
      } else {
        // Thrown, and sliding to a stop on the snow; lying a while; then sinking into it, and gone.
        b.v.y -= 9.8 * dt;
        b.p.addScaledVector(b.v, dt);
        const y = g.ground(b.p.x, b.p.z), lies = b.kind.lies;
        if (b.p.y <= y) { b.p.y = y; b.v.y = 0; b.v.multiplyScalar(Math.exp(-3 * dt)); }
        if (b.since > lies) b.p.y = y - (b.since - lies) * 0.6 * b.size;
        if (b.since > lies + 1.8) { this.letGo(b); continue; }
      }
      const model = b.gait.model;
      model.position.copy(b.p);
      // (Drawn into the sun's shadows only within fifty metres of the skier, about whom they are kept fourteen metres out: its skinned
      // body is never passed over as out of sight, and every orc on the run, a hundred metres off and more, was drawn into them each frame.)
      const casts = b.p.distanceToSquared(q.at) < 50 * 50;
      if (casts !== b.casts) { b.casts = casts; for (const m of b.gait.meshes) m.castShadow = casts; }
      model.rotation.set(0, b.yaw, 0);
      b.gait.update(dt, b.p.distanceToSquared(q.at) > 70 * 70);
    }
    if (this.ice.length || this.iceMesh.visible || this.foes.some((b) => b.lifting > 0)) this.flyIce(dt, g, q);
    return ran;
  }

  /**
   * A pack of `kind` come out at once about (`x`, `z`) in the den last gone through, on its floor nearest `y` (in the scene, as the one on
   * foot is), up to `n` of those made and not out: for a script staging a fight in sight (`__slope.denPack`); each comes on as any pack
   * does. How many came.
   */
  comeAt(kind: string, x: number, z: number, y: number, n = 3): number {
    const k = FOES.find((f) => f.name === kind && f.den), den = this.den;
    if (!k || !den) return 0;
    const waiting = this.foes.filter((b) => b.kind === k && b.state === 'gone').slice(0, n);
    for (const b of waiting) {
      Object.assign(b, { state: 'come', since: 1, pace: this.rng.range(...k.den!.pace), next: 0, hp: k.hp, reel: 0, bumped: 0, penned: false, met: false, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3() });
      this.roleOf(b, k.name === 'draugr' ? 'riser' : 'brute');
      b.p.set(x + this.rng.range(-0.9, 0.9), 0, z + this.rng.range(-0.9, 0.9));
      b.p.y = den.floor(b.p.x, b.p.z, y);
      b.gait.go(b.pace * 0.9, this.rng.range(0, 1));
      b.gait.model.visible = true;
    }
    return waiting.length;
  }

  /**
   * A great one of `kind` raised at a point of the den last gone through, under a name of its own (`title`): whoever a dungeon was made
   * for, risen as one comes into their room (`slopeDungeon.ts`, `Cave.tread`). None while none of that kind is made yet, or all are out.
   */
  summon(kind: string, x: number, z: number, y: number, title: string, strong = 1): boolean {
    const k = FOES.find((f) => f.name === kind && f.den && f.titles), den = this.den, b = k && den ? this.foes.find((q) => q.kind === k && q.state === 'gone') : undefined;
    if (!k || !den || !b) return false;
    this.roleOf(b, 'brute');
    Object.assign(b, { state: 'come', since: 1, pace: this.rng.range(...k.den!.pace), next: 0.8, hp: k.hp, reel: 0, bumped: 0, penned: false, met: true, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3(), title });
    b.p.set(x, 0, z);
    b.p.y = den.floor(x, z, y);
    b.gait.go(b.pace * 0.9, this.rng.range(0, 1));
    b.gait.model.visible = true;
    this.greatAt = this.denClock;
    b.strong = strong; b.hp = k.hp * strong;
    return true;
  }

  /**
   * A frame on, by `dt`, in a den (`Den`) rather than on a run: a few at a time out of its rooms, out of the way of the one on foot
   * (`q.at`), more as fewer come; each coming at it round the walls, faster than up a run; and, come up to it, striking (`strike`, told
   * where from, and what it is), then a moment back before it may again. Fallen, as on the snow, on the floor. Far off, let go of.
   * Each pack of one kind of those that come there (`FoeKind.den`: orcs, goblins, the draugr), drawn by chance; and now and then, none of
   * them coming already and none for a minute and a half, a great one alone in a pack's stead (the barrow-king), its strength shown in
   * the bar across the foot of the picture as it comes (`bosses`). (Wolves and yetis keep to the snow.)
   */
  within(dt: number, den: Den, q: Quarry, strike: (from: Vector3, kind: FoeKind, who: number) => void, most = 9): void {
    this.den = den;
    this.denClock += dt;
    this.flyArrows(dt, den, q, strike);
    // (Only one kind, if a script asks for it (`only`); a great one so asked, at once.)
    const kinds = FOES.filter((k) => k.den && (!this.only || k.name === this.only)), packs = kinds.filter((k) => !k.titles), greats = kinds.filter((k) => k.titles);
    const of = (k: FoeKind) => this.foes.filter((b) => b.kind === k), free = (k: FoeKind) => of(k).filter((b) => b.state === 'gone');
    // (Bodies made for each kind as it is wanted, one at a time, as many as its biggest pack, and one besides.)
    if (!this.making) {
      const short = kinds.find((k) => of(k).length < Math.min(this.most, k.den!.pack[1] + 1));
      if (short) { this.making = true; void this.make(short).finally(() => { this.making = false; }); }
    }
    const coming = this.foes.filter((b) => b.state === 'come').length;
    if (dt > 0 && coming < most * 0.5 && this.rng.chance(dt * 0.8)) {
      const greatOn = this.foes.some((b) => b.state === 'come' && b.kind.titles);
      const odds = (k: FoeKind) => k.den!.chance * (den.favour?.(k.name) ?? 1);
      const great = !greatOn && (this.only || this.denClock - this.greatAt > 90) && greats.find((k) => free(k).length && (this.only || this.rng.chance(odds(k))));
      let kind: FoeKind | undefined = great || undefined;
      if (!kind) {
        let pick = this.rng.range(0, packs.reduce((n, k) => n + odds(k), 0));
        for (const k of packs) { if (pick < odds(k)) { kind = k; break; } pick -= odds(k); }
      }
      const waiting = kind ? free(kind) : [], from = kind && waiting.length >= Math.min(2, kind.den!.pack[0]) ? den.spawn(this.rng, q.at) : null;
      if (kind && from) {
        const d = kind.den!;
        if (kind.titles) this.greatAt = this.denClock;
        for (let k = 0, n = Math.min(waiting.length, this.rng.int(...d.pack)); k < n; k++) {
          const b = waiting[k];
          Object.assign(b, { state: 'come', since: 1, pace: this.rng.range(...d.pace), next: 0, hp: kind.hp, reel: 0, bumped: 0, penned: false, met: false, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3() });
          if (kind.titles) b.title = this.naming.pick(kind.titles);
          this.roleOf(b, kind.name === 'goblin' && this.rng.chance(0.4) ? 'archer' : kind.name === 'orc' && this.rng.chance(0.35) ? 'shield' : kind.name === 'draugr' ? 'riser' : 'brute');
          b.p.set(from.x + this.rng.range(-0.8, 0.8), 0, from.z + this.rng.range(-0.8, 0.8));
          b.p.y = den.floor(b.p.x, b.p.z, from.y);
          b.gait.go(b.pace * 0.9, this.rng.range(0, 1));
          b.gait.model.visible = true;
        }
      }
    }
    for (const b of this.foes) {
      if (b.state === 'gone' || b.state === 'taken') continue;
      b.since += dt;
      if (b.state === 'come') {
        b.reel = Math.max(0, b.reel - dt);
        const to = q.at, d = Math.hypot(to.x - b.p.x, to.z - b.p.z), reach = 0.75 + 0.35 * b.size;
        if (d > 45) { this.letGo(b); if (b.kind.titles) this.onLeft?.(); continue; }
        // (On one floor with it: they had struck through the floor of a stair, and up at one in a room under the village.)
        const level = Math.abs(to.y - b.p.y) < (b.role === 'archer' ? 6 : 2.5);
        // (Knocked back by a blow: carried on as far as the walls let it, into the pit if that is where it goes, onto a trap's plate.)
        if (b.kb.lengthSq() > 0.01) {
          const tx = b.p.x + b.kb.x * dt, tz = b.p.z + b.kb.z * dt, h = den.hazard?.(tx, tz, b.p.y) ?? null;
          b.kb.multiplyScalar(Math.exp(-5 * dt));
          if (h === 'pit') {
            b.p.set(tx, b.p.y, tz); b.state = 'down'; b.since = 0; b.v.copy(b.kb).multiplyScalar(0.6).setY(-1); b.kb.set(0, 0, 0); b.wind = 0; b.rise = 0;
            b.gait.fall(); this.downed++;
            if (b.kind.titles) this.lastGreat = b.title;
            this.onPit?.(b.p.clone(), b.kind, this.foes.indexOf(b));
            continue;
          }
          const [kx, kz] = den.walk(b.p.x, b.p.z, tx, tz, 0.3 * b.size, b.p.y);
          b.p.set(kx, den.floor(kx, kz, b.p.y), kz);
          if (h === 'trap') { const hurt = this.strike(b, b.kb.clone().setY(1), 0.8, true); this.onTrap?.(b.p.clone(), hurt?.down ?? false, b.kind, this.foes.indexOf(b)); if (b.state !== 'come') continue; }
        }
        // (A great one, as its strength goes: at three fifths, it calls the dead up about it; at three tenths, it rages, quicker.)
        if (b.kind.titles && b.phase < 2) {
          const left = b.hp / (b.kind.hp * b.strong);
          if ((b.phase === 0 && left < 0.6) || (b.phase === 1 && left < 0.3)) {
            b.phase++;
            if (b.phase === 1) for (const a of [1.2, -1.2]) this.comeAt('draugr', b.p.x + Math.cos(b.yaw) * 2.5 * a, b.p.z - Math.sin(b.yaw) * 2.5 * a, b.p.y, 1);
            b.pace *= b.phase === 1 ? 1.15 : 1.25;
            this.onPhase?.(b.p.clone(), b.kind, b.phase, b.title);
          }
        }
        // (An archer, between five and ten metres off: winds up its shot standing, and looses it; nearer, backs away.)
        const archer = b.role === 'archer', shoots = archer && d > 4 && d < 11;
        // (Come up to it: it winds up, standing and turning to it, then lunges; still in reach at the end, it strikes; stepped out of
        // reach, or away (`dodging`), the blow falls on nothing.)
        if (level && (archer ? shoots : d < reach + 0.15) && b.since > b.next && b.wind <= 0) { b.wind = b.windOf = (archer ? 0.85 : WIND[b.kind.name] ?? 0.6) * (b.phase === 2 ? 0.7 : 1); }
        if (b.wind > 0) {
          b.wind -= dt;
          if (b.wind <= 0) {
            b.wind = 0;
            b.next = b.since + (archer ? 2.2 : 1.6);
            if (archer) this.loose(b, to);
            else if (level && d < reach + 0.6 && !this.dodging) strike(b.p.clone(), b.kind, this.foes.indexOf(b)); else this.onWhiff?.(b.p.clone(), b.kind);
          }
        }
        // (A great one met as it comes near enough to be seen in the dark.)
        if (b.kind.titles && d < 25) b.met = true;
        const back = b.since < b.next - 1.1 || (archer && d < 4.5), way = den.way(b.p, to), step = (back ? (archer ? -1.6 : -0.8) : d > (archer ? 7 : reach) && b.wind <= 0 ? b.pace * (b.reel > 0 ? 0.2 : 1) : 0) * dt;
        // (Something in the way, a coffin, a stack of crates: round it, veering a little and then more, one side and then the other.)
        let x = b.p.x, z = b.p.z;
        for (const a of [0, 0.5, -0.5, 1.0, -1.0, 1.6, -1.6]) {
          const c = Math.cos(a), sn = Math.sin(a), wx = way.x * c + way.z * sn, wz = way.z * c - way.x * sn;
          const [nx, nz] = den.walk(b.p.x, b.p.z, b.p.x + wx * step, b.p.z + wz * step, 0.3 * b.size, b.p.y);
          if (Math.abs(step) < 1e-6 || Math.hypot(nx - b.p.x, nz - b.p.z) > Math.abs(step) * 0.6) { x = nx; z = nz; break; }
        }
        b.p.set(x, den.floor(x, z, b.p.y), z);
        const face = d < 4 ? new Vector3(to.x - b.p.x, 0, to.z - b.p.z) : way;
        if (Math.hypot(face.x, face.z) > 1e-4) b.yaw = Math.atan2(face.x, face.z);
      } else {
        b.v.y -= 9.8 * dt;
        b.p.addScaledVector(b.v, dt);
        const y = den.floor(b.p.x, b.p.z, b.p.y);
        if (b.p.y <= y) { b.p.y = y; b.v.y = 0; b.v.multiplyScalar(Math.exp(-4 * dt)); }
        const [x, z] = den.walk(b.p.x - b.v.x * dt, b.p.z - b.v.z * dt, b.p.x, b.p.z, 0.25, b.p.y);
        b.p.x = x; b.p.z = z;
        // (One of the dead, fallen the first time and not into a pit: up again a while after, half as strong.)
        if (b.rise > 0 && (b.rise -= dt) <= 0) {
          Object.assign(b, { state: 'come', since: 1, hp: b.kind.hp * 0.5, reel: 0.6, next: 1.5, risen: true, wind: 0 });
          b.v.set(0, 0, 0); b.kb.set(0, 0, 0);
          b.gait.go(b.pace * 0.9, 0);
          this.onRise?.(b.p.clone(), b.kind);
          continue;
        }
        if (b.since > 4.5) b.p.y = y - (b.since - 4.5) * 0.5;
        if (b.since > 6.5) { this.letGo(b); continue; }
      }
      b.gait.model.position.copy(b.p);
      // (The lunge at the end of a wind-up: thrown forward a little, the way it faces, and back.)
      if (b.state === 'come' && b.wind > 0 && b.windOf > 0) { const k = 1 - b.wind / b.windOf, lunge = k > 0.7 ? Math.sin(((k - 0.7) / 0.3) * Math.PI) * 0.45 * b.size : -0.12 * b.size * Math.sin((k / 0.7) * Math.PI); b.gait.model.position.add(this.scratch.set(Math.sin(b.yaw) * lunge, 0, Math.cos(b.yaw) * lunge)); }
      // (Only those in sight drawn: out of it, round a corner, in a room not yet come to, the dark has them.)
      b.gait.model.visible = !den.shows || den.shows(b.p.clone().setY(b.p.y + b.kind.mid * b.size));
      const casts = b.p.distanceToSquared(q.at) < 30 * 30;
      if (casts !== b.casts) { b.casts = casts; for (const m of b.gait.meshes) m.castShadow = casts; }
      b.gait.model.rotation.set(0, b.yaw, 0);
      b.gait.update(dt, !b.gait.model.visible || b.p.distanceToSquared(q.at) > 30 * 30);
    }
  }

  /**
   * The nearest still coming that a line from `from` along `dir` (of length one) passes through, before `reach` metres: which, and how
   * far along. Each is reckoned as a few balls as large as it is: an orc's crouched body and its head; a wolf's chest, haunches and head.
   */
  hit(from: Vector3, dir: Vector3, reach: number): { t: number; orc: number } | null {
    let best: { t: number; orc: number } | null = null;
    const c = this.scratch;
    this.foes.forEach((b, i) => {
      if (b.state !== 'come') return;
      const fx = Math.sin(b.yaw), fz = Math.cos(b.yaw);
      for (const [fwd, up, r] of b.kind.balls) {
        c.set(b.p.x + fx * fwd * b.size, b.p.y + up * b.size, b.p.z + fz * fwd * b.size).sub(from);
        const t = c.dot(dir), rr = r * b.size;
        if (t < 0 || t > reach || (best && t >= best.t)) continue;
        if (c.lengthSq() - t * t < rr * rr) best = { t, orc: i };
      }
    });
    return best;
  }
  private middleOf(b: Foe): Vector3 { return this.ball.set(b.p.x, b.p.y + b.kind.mid * b.size, b.p.z).clone(); }
  /** Where one's middle is, for snow to be thrown from where it falls. */
  middle(i: number): Vector3 { return this.middleOf(this.foes[i]); }
  /** What one is. */
  kindOf(i: number): FoeKind | null { return this.foes[i]?.kind ?? null; }
  /** How many blows one takes, all told (the flamethrower's fire must be kept on the harder the longer). */
  tough(i: number): number { return this.foes[i]?.kind.hp ?? 1; }

  /**
   * Each still coming within `r` metres of `at`, across the snow, and not further above or below it than the run's steepest snow could
   * rise or fall over as far (with three metres more): which, and where its middle is (for what strikes all about a point, or leaps from
   * one to the next). (Kept to three metres above or below, an orc a few metres down a steep run was out of reach.)
   */
  near(at: Vector3, r: number): { orc: number; at: Vector3 }[] {
    const out: { orc: number; at: Vector3 }[] = [];
    this.foes.forEach((b, i) => {
      if (b.state !== 'come') return;
      const across = Math.hypot(b.p.x - at.x, b.p.z - at.z), mid = this.middleOf(b);
      if (across > r || Math.abs(mid.y - at.y) > 3 + 0.85 * across) return;
      out.push({ orc: i, at: mid });
    });
    return out;
  }

  /**
   * One struck by a blow `blow` blows hard, thrown by `push` if it falls, if it is still coming (`bloody`, by a blade or a round, which
   * spills blood if it bleeds; not by fire or lightning). Struck and not brought down, it reels. Gives back what it was, and whether it
   * fell; nothing, if it was not there to be struck.
   */
  strike(i: number | Foe, push: Vector3, blow = 1, bloody = true): { kind: FoeKind; down: boolean; blocked?: boolean } | null {
    const b = typeof i === 'number' ? this.foes[i] : i;
    if (!b || b.state !== 'come') return null;
    const bleeds = bloody && b.kind.bloody;
    b.met = true;
    // (On its knees, beaten: the next blow, whatever it is, sends it off far away, its body the page's until it is gone.)
    if (b.kneeling && this.onTaken) {
      b.state = 'taken'; b.since = 0; b.kneeling = false;
      this.downed++;
      // (The season's last sent off: the wolves it called scatter, no longer kept to its pen, and its arena goes down with it, rather
      // than standing until the last of them had been run down.)
      if (b.last) for (const w of this.foes) if (w !== b && w.penned) w.penned = false;
      if (b.kind.titles) this.lastGreat = b.title;
      this.onStruck?.(this.middleOf(b), push, b.size, false, bleeds);
      this.onTaken(b.gait.model, b.p.clone(), b.size, b.kind);
      return { kind: b.kind, down: true };
    }
    // (A shield turns aside a blow from in front, but not while it is winding up its own.)
    if (b.role === 'shield' && b.wind <= 0 && push.lengthSq() > 1e-4) {
      const fx = Math.sin(b.yaw), fz = Math.cos(b.yaw), l = Math.hypot(push.x, push.z) || 1;
      if ((push.x * fx + push.z * fz) / l < -0.35) { b.reel = 0.2; b.kb.set(push.x, 0, push.z).multiplyScalar(0.15); this.onBlock?.(this.middleOf(b), b.kind); return { kind: b.kind, down: false, blocked: true }; }
    }
    b.hp -= blow * this.might;
    // (Beaten, one that kneels goes down on its knees rather than falling, waiting for the last blow.)
    if (b.hp <= 0 && b.kind.kneels && this.onTaken && b.gait.kneel) {
      b.hp = 0; b.kneeling = true; b.reel = 0; b.lifting = 0;
      b.gait.kneel();
      this.onStruck?.(this.middleOf(b), push, b.size, false, bleeds);
      return { kind: b.kind, down: false };
    }
    if (b.hp > 0) {
      b.reel = 0.45;
      // (Knocked back, along the level, the more the lighter it is; a wind-up broken off, to begin again a moment later.)
      b.kb.set(push.x, 0, push.z).multiplyScalar(0.55 / Math.max(0.7, b.size));
      if (b.wind > 0) { b.wind = 0; b.next = b.since + 0.5; }
      b.gait.flinch();
      this.onStruck?.(this.middleOf(b), push, b.size, false, bleeds);
      return { kind: b.kind, down: false };
    }
    // (A yeti's weight thrown less far.)
    b.state = 'down'; b.since = 0; b.v.copy(push).multiplyScalar(Math.min(1, 1.6 / b.size));
    // (A goblin making off with gold: dropped as it falls.)
    if (b.stole) { this.onRecover?.(this.middleOf(b), b.stole); b.stole = 0; }
    // (One of the dead, the first time, to get up again: `within`.)
    b.rise = this.den && b.role === 'riser' && !b.risen ? 3.4 : 0;
    b.gait.fall();
    this.downed++;
    if (b.kind.titles) this.lastGreat = b.title;
    this.onStruck?.(this.middleOf(b), push, b.size, true, bleeds);
    return { kind: b.kind, down: true };
  }

  private letGo(b: Foe): void {
    b.state = 'gone'; b.penned = false; b.gait.model.visible = false; b.gait.stop();
    // (The season's last made its own size again: its body is one of the yetis', which come again as any yeti.)
    if (b.grown !== 1) { b.gait.model.scale.multiplyScalar(1 / b.grown); b.size /= b.grown; b.grown = 1; }
    b.last = false; b.lifting = 0;
  }
  /** How many penned are still coming (none, and the fight is done). */
  get penned(): number { return this.foes.filter((b) => b.penned && (b.state === 'come' || b.state === 'taken')).length; }
  /** One sent off far away handed back, gone: fallen, as far as the count and its bar are concerned, and not drawn. */
  release(model: Object3D): void {
    const b = this.foes.find((f) => f.gait.model === model && f.state === 'taken');
    if (!b) return;
    b.state = 'down'; b.since = 0; b.v.set(0, 0, 0); b.penned = false;
    b.gait.stop();
    b.gait.model.visible = false;
  }
  /** The pen taken away: those in it go on as the rest do. */
  unpen(): void { this.pen = null; for (const b of this.foes) b.penned = false; }

  /**
   * Every one let go of, and the count begun again (a new run, or no gun); or, `keepCount`, the count kept: going into the cave on foot
   * and out of it again lets the run's foes go, but the run goes on, and its count had dropped to nothing mid-run.
   */
  clear(keepCount = false): void {
    for (const b of this.foes) if (b.state !== 'gone') this.letGo(b);
    if (!keepCount) { this.downed = 0; this.hurled = { thrown: 0, struck: 0 }; }
    this.pen = null; this.ice.length = 0; this.showIce();
    this.arrows.length = 0;
    if (this.arrowMesh && this.arrowMesh.count !== 0) { this.arrowMesh.count = 0; this.arrowMesh.instanceMatrix.needsUpdate = true; }
  }
  /** How many are about. */
  get about(): number { return this.foes.filter((b) => b.state !== 'gone').length; }
  /** Where each still coming stands, for a script that drives the page; and what it is. */
  where(): Vector3[] { return this.foes.filter((b) => b.state === 'come').map((b) => b.p.clone()); }
  kinds(): FoeName[] { return this.foes.filter((b) => b.state === 'come').map((b) => b.kind.name); }
  /** Which way of a run that parts each coming keeps to, as `where` lists them. */
  ways(): number[] { return this.foes.filter((b) => b.state === 'come').map((b) => b.way); }
  /**
   * The season's last a moment on, penned (`LAST`): its parts as its strength goes, its wolves called down, and its ice lifted and thrown.
   * (On its knees, beaten, it does nothing more.)
   */
  private lastFights(b: Foe, dt: number, g: HordeGround, q: Quarry, pen: Pen): void {
    if (b.kneeling || b.since < 1) return;
    const most = b.kind.hp * b.strong;
    if (b.phase < 2 && ((b.phase === 0 && b.hp < 0.6 * most) || (b.phase === 1 && b.hp < 0.3 * most))) {
      b.phase++;
      b.partTop = b.hp;
      b.pace *= b.phase === 1 ? 1.15 : 1.25;
      if (b.phase === 1) this.wolvesDown(g, pen, LAST.wolves);
      // (Its new part shown at once: the next throw soon.)
      b.throwIn = Math.min(b.throwIn, 1.2);
      this.onPhase?.(this.middleOf(b), b.kind, b.phase, b.title);
    }
    const far = Math.hypot(q.at.x - b.p.x, q.at.z - b.p.z);
    if (b.lifting > 0) {
      // (Turned to the skier as it holds the ice up; and thrown at the end.)
      b.yaw = Math.atan2(q.at.x - b.p.x, q.at.z - b.p.z);
      b.lifting -= dt;
      if (b.lifting <= 0) { b.lifting = 0; this.hurl(b, g, q, far); }
      return;
    }
    b.throwIn -= dt;
    if (b.throwIn <= 0 && b.reel <= 0 && far > LAST.range[0] && far < LAST.range[1] && this.ice.length + 2 <= ICE) b.lifting = LAST.lift[b.phase];
  }
  /** Ice thrown by `b` at the skier, `far` metres off: where it will be as the ice comes down, and, raging, where it is too. */
  private hurl(b: Foe, g: HordeGround, q: Quarry, far: number): void {
    const from = new Vector3(b.p.x, b.p.y + 2.05 * b.size, b.p.z), of = Math.max(LAST.flight[0], Math.min(LAST.flight[1], far / 24));
    // (Where the skier will be, going on as it goes, a little short of all of it: it may turn.)
    const lead = q.at.clone().addScaledVector(new Vector3(q.v.x, 0, q.v.z), of * 0.85), to = b.phase === 2 ? [lead, q.at.clone()] : [lead];
    for (const p of to) {
      p.y = g.ground(p.x, p.z);
      this.ice.push({ from: from.clone(), to: p, t: 0, of, high: 2.5 + far * 0.12, spin: new Vector3(this.rng.range(-1, 1), this.rng.range(-1, 1), this.rng.range(-1, 1)).normalize() });
    }
    b.throwIn = LAST.every[b.phase];
    this.hurled.thrown++;
    b.gait.flinch();
    this.onHurl?.(from);
  }
  /** A pack of wolves called down into the pen by the season's last, from its top, after the skier as any penned are. */
  private wolvesDown(g: HordeGround, pen: Pen, n: number): void {
    const k = FOES.find((f) => f.name === 'wolf');
    if (!k) return;
    for (const b of this.foes.filter((x) => x.kind === k && x.state === 'gone').slice(0, n)) {
      const s = pen.lo + this.rng.range(0, 10), left = pen.mid + this.rng.range(-0.7, 0.7) * pen.half;
      Object.assign(b, { s, left, way: g.way ?? 0, sunk: 0, state: 'come', since: 0, pace: this.rng.range(...k.pace), hp: k.hp, reel: 0, bumped: 0, met: false, comes: b.comes + 1, kneeling: false, wind: 0, kb: new Vector3(), penned: true });
      this.roleOf(b, 'brute');
      b.gait.go(b.pace, this.rng.next());
      b.gait.model.visible = true;
    }
  }
  /**
   * The ice a moment on: flown, and come down where it was thrown, where it strikes the skier if it is there and not well up off the
   * snow, and gives back some of the thrower's strength; and drawn, with the mark under each where it will come down, and the ice held
   * over the head of the one lifting it.
   */
  private flyIce(dt: number, g: HordeGround, q: Quarry): void {
    for (let i = this.ice.length - 1; i >= 0; i--) {
      const c = this.ice[i];
      c.t += dt;
      if (c.t < c.of) continue;
      this.ice.splice(i, 1);
      const struck = Math.hypot(q.at.x - c.to.x, q.at.z - c.to.z) < LAST.reach && q.at.y - g.ground(q.at.x, q.at.z) < LAST.over;
      let back = 0;
      if (struck) {
        this.hurled.struck++;
        const b = this.foes.find((x) => x.last && x.state === 'come' && !x.kneeling);
        if (b) { const was = b.hp; b.hp = Math.min(b.partTop, b.hp + LAST.back * b.kind.hp * b.strong); back = b.hp - was; }
      }
      this.onIce?.(c.to.clone(), struck, back);
    }
    this.showIce(g);
  }
  private showIce(g?: HordeGround): void {
    const m = new Matrix4(), turn = new Quaternion(), up = new Vector3(0, 1, 0), n = new Vector3(), p = new Vector3(), s = new Vector3();
    let k = 0, j = 0;
    for (const c of g ? this.ice : []) {
      const u = c.t / c.of;
      p.lerpVectors(c.from, c.to, u).y += c.high * 4 * u * (1 - u);
      this.iceMesh.setMatrixAt(k++, m.compose(p, turn.setFromAxisAngle(c.spin, c.t * 7), s.setScalar(1)));
      // (The mark lying on the snow as it lies, drawn in as the ice comes down to it.)
      const h = (x: number, z: number) => g!.ground(x, z);
      n.set(h(c.to.x - 1, c.to.z) - h(c.to.x + 1, c.to.z), 2, h(c.to.x, c.to.z - 1) - h(c.to.x, c.to.z + 1)).normalize();
      this.markMesh.setMatrixAt(j++, m.compose(c.to.clone().addScaledVector(n, 0.12), turn.setFromUnitVectors(up, n), s.setScalar(LAST.reach * (1.45 - 0.45 * u))));
    }
    for (const b of g ? this.foes : []) {
      if (!b.last || b.lifting <= 0 || b.state !== 'come' || k >= ICE) continue;
      const held = 1 - b.lifting / LAST.lift[b.phase];
      p.set(b.p.x, b.p.y + (1.75 + 0.35 * held) * b.size, b.p.z);
      this.iceMesh.setMatrixAt(k++, m.compose(p, turn.setFromAxisAngle(up, held * 3), s.setScalar(0.3 + 0.7 * held)));
    }
    this.iceMesh.count = k; this.markMesh.count = j;
    this.iceMesh.visible = k > 0; this.markMesh.visible = j > 0;
    this.iceMesh.instanceMatrix.needsUpdate = this.markMesh.instanceMatrix.needsUpdate = true;
  }
  /** Where each piece of ice in the air will come down, and how long until it does. */
  iceDue(): { at: Vector3; in: number }[] { return this.ice.map((c) => ({ at: c.to.clone(), in: c.of - c.t })); }
  /** The season's last as it is fought, for a script: how strong it is still and was, its part, whether it is lifting ice; and the ice thrown, in the air, and struck. */
  lastFight(): { hp: number; most: number; part: number; lifting: boolean; kneeling: boolean; state: string; at: number[]; thrown: number; struck: number; flying: number; wolves: number } | null {
    const b = this.foes.find((x) => x.last);
    if (!b) return null;
    const wolves = this.foes.filter((x) => x.kind.name === 'wolf' && x.penned && x.state === 'come').length;
    return { hp: +Math.max(0, b.hp).toFixed(2), most: b.kind.hp * b.strong, part: b.phase, lifting: b.lifting > 0, kneeling: b.kneeling, state: b.state, at: [b.s, b.left].map((v) => +v.toFixed(1)), ...this.hurled, flying: this.ice.length, wolves };
  }

  /**
   * The great ones the skier has come to (within `MEET` metres, or struck), still coming, or fallen a moment ago; nearest first, two at
   * the most.
   */
  bosses(at: Vector3): Boss[] {
    return this.foes
      .map((b, i) => ({ b, i, far: Math.hypot(b.p.x - at.x, b.p.z - at.z) }))
      .filter(({ b }) => b.kind.titles && b.met && (b.state === 'come' || b.state === 'taken' || (b.state === 'down' && b.since < FELLED)))
      .sort((x, y) => x.far - y.far).slice(0, 2)
      .map(({ b, i }) => ({ id: `${i}.${b.comes}`, title: b.title, kind: b.kind.name, hp: Math.max(0, b.hp), most: b.kind.hp * b.strong, down: b.state === 'down', kneeling: b.kneeling || b.state === 'taken', last: b.last }));
  }
  /** Whether one is still coming (to be struck, or locked on). */
  coming(i: number): boolean { return this.foes[i]?.state === 'come'; }
  /** How strong one is still, and was, in blows; whether it is on its knees, beaten. */
  health(i: number): { hp: number; most: number; kneeling: boolean } | null {
    const b = this.foes[i];
    return b ? { hp: Math.max(0, b.hp), most: b.kind.hp * b.strong, kneeling: b.kneeling } : null;
  }
  /** One's name: a great one's own, else its kind's. */
  titleOf(i: number): string { const b = this.foes[i]; return !b ? '' : b.kind.titles && b.title ? b.title : b.kind.name; }
  /** Each still coming and drawn (in a den, only those in sight): which, where its middle is, and how tall it stands. */
  marks(): { orc: number; at: Vector3; tall: number }[] {
    const out: { orc: number; at: Vector3; tall: number }[] = [];
    this.foes.forEach((b, i) => { if (b.state === 'come' && b.gait.model.visible) out.push({ orc: i, at: this.middleOf(b), tall: (b.kind.mid * 2 + 0.2) * b.size }); });
    return out;
  }
  /** Where each still coming is to be aimed at: its middle. */
  aims(): Vector3[] { return this.foes.filter((b) => b.state === 'come').map((b) => this.middleOf(b)); }
}
