import { BufferAttribute, BufferGeometry } from 'three';
import type { MeshBuilder } from '../render/geom/meshBuilder';
import { PROCGEN_WASM_BASE64 } from './procgenBytes';

/** Material IDs matching `hm_proc_mat` in `native/src/procgen/hm_proc_mesh.h`. */
export const HM_MAT = {
  STONE: 0,
  PLASTER: 1,
  WOOD: 2,
  TILE: 3,
  METAL: 4,
  GLASS: 5,
  WINDOW: 6,
  SNOW: 7,
  DUNG_FLOOR: 8,
  DUNG_WALL: 9,
  DUNG_CAP: 10,
  DUNG_LIP: 11,
  IRON: 12,
  GOLD: 13,
  FABRIC: 14,
  FLAME: 15,
  BARK_FIR: 16,
  BARK_PINE: 17,
  ROCK_MOUND: 18,
  ROCK_FACE: 19,
} as const;

export const HM_PROC_VERT_FLOATS = 14;
export const HM_PROC_CARD_FLOATS = 24;
export const HM_PROC_MOUND_W = 21;
export const HM_PROC_MOUND_ROWS = 24;

export interface HouseDesc {
  style: 0 | 1 | 2 | 3; // 0=timber, 1=wooden, 2=chapel, 3=shed
  role: number;
  storeys: number;
  bays: number;
  dormers: number;
  endDoor: number;
  gable: number;
  walkable: number;
  seed: number;
  x: number;
  y: number;
  z: number;
  w: number;
  d: number;
  turn: number;
  drop: number;
  basement: number;
  jetty: number;
  door: number;
  heights: readonly number[];
  r: number;
  g: number;
  b: number;
  chapelTowerW?: number;
  chapelTowerH?: number;
  chapelSpireH?: number;
  chapelChoirD?: number;
}

export interface CaveMouthDesc {
  ox: number;
  oy: number;
  oz: number;
  yaw: number;
  caveHw: number;
  caveTall: number;
  caveRough: number;
  holeTo: number;
  seed: number;
  zIntoPos: boolean;
  includeTunnel: boolean;
  groundGrid: Float32Array; // length 25 * 21 = 525
}

export interface DungeonRoomDesc {
  x0: number;
  x1: number;
  z0: number;
  z1: number;
  floorY: number;
  tag: number;
}

export interface DungeonDesc {
  mode: 0 | 1;
  rooms: readonly DungeonRoomDesc[];
  torches: readonly [number, number, number][];
  braziersLit: number;
  brazierZ?: readonly [number, number, number];
  doorUnlocked: boolean;
  lockedDoorZ?: number;
  hasKey: boolean;
  keyX?: number;
  keyZ?: number;
  captivePresent: boolean;
  captiveFreed: boolean;
  captiveX?: number;
  captiveZ?: number;
  chestOpened: boolean;
  chestX?: number;
  chestZ?: number;
  hermitX?: number;
  hermitZ?: number;
  includeEscapeTunnel: boolean;
}

export interface BridgeDesc {
  ax: number;
  az: number;
  bx: number;
  bz: number;
  y0: number;
  y1: number;
  lakeLevel: number;
  halfW?: number;
  railH?: number;
  archMin?: number;
}

interface ProcgenExports {
  memory: WebAssembly.Memory;
  _initialize?: () => void;
  hm_wasm_alloc: (bytes: number) => number;
  hm_wasm_free: (ptr: number) => void;
  hm_wasm_grow_tree: (
    seed: number, isPine: number,
    ox: number, oy: number, oz: number,
    tall: number, girth: number, own: number,
    detail: number, applyWinterSnow: number,
  ) => number;
  hm_wasm_fine_land: (inPtr: number, heldPtr: number, nx: number, nz: number, x0: number, z0: number, cell: number, deeper: number, outPtr: number) => void;
  hm_wasm_fine_rock: (inPtr: number, heldPtr: number, nx: number, nz: number, x0: number, z0: number, cell: number, outPtr: number) => void;
  hm_wasm_build_house: (descPtr: number) => number;
  hm_wasm_build_bridge: (descPtr: number) => number;
  hm_wasm_build_cave_mouth: (descPtr: number) => number;
  hm_wasm_build_dungeon: (descPtr: number) => number;
  hm_wasm_build_lamp: (descPtr: number) => number;
  hm_wasm_build_jetty: (descPtr: number) => number;
  hm_wasm_build_ice_hut: (descPtr: number) => number;
  hm_wasm_build_boathouse_boats: (descPtr: number) => number;
  hm_wasm_build_rink: (descPtr: number) => number;
  hm_wasm_build_town_prop: (descPtr: number) => number;
  hm_wasm_build_boulder: (seed: number) => number;
  hm_wasm_build_folk: (descPtr: number) => number;
  hm_wasm_build_camp: (descPtr: number) => number;
  hm_wasm_build_spectacle: (kind: number, arg0: number, farg0: number) => number;
  hm_wasm_build_weapon: (kind: number) => number;
}

let wasm: ProcgenExports | null = null;
let readyPromise: Promise<void> | null = null;
let scratchPtr = 0;
let scratchCap = 0;

function decodeBase64(b64: string): Uint8Array<ArrayBuffer> {
  const bin = atob(b64);
  const out = new Uint8Array(new ArrayBuffer(bin.length));
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

function ensureScratch(bytes: number): number {
  const w = requireWasm();
  if (bytes <= scratchCap && scratchPtr) return scratchPtr;
  if (scratchPtr) w.hm_wasm_free(scratchPtr);
  scratchCap = Math.max(bytes, 4096);
  scratchPtr = w.hm_wasm_alloc(scratchCap);
  if (!scratchPtr) throw new Error('procgen.wasm: scratch allocation failed');
  return scratchPtr;
}

function requireWasm(): ProcgenExports {
  if (!wasm) throw new Error('procgen.wasm not initialized: call await initProcgen() at startup');
  return wasm;
}

/** Initialize the shared C11 procedural generator WebAssembly module once at startup. */
export function initProcgen(): Promise<void> {
  if (wasm) return Promise.resolve();
  if (readyPromise) return readyPromise;
  readyPromise = (async () => {
    const bytes = decodeBase64(PROCGEN_WASM_BASE64);
    const { instance } = await WebAssembly.instantiate(bytes, {});
    const ex = instance.exports as unknown as ProcgenExports;
    ex._initialize?.();
    wasm = ex;
  })();
  return readyPromise;
}

export function procgenReady(): boolean {
  return wasm !== null;
}

/** Deterministic FNV-1a uint32 hash for seeding C11 generators from string keys or coordinates. */
export function procSeed(str: string): number {
  let h = 2166136261 >>> 0;
  for (let i = 0; i < str.length; i++) {
    h ^= str.charCodeAt(i);
    h = Math.imul(h, 16777619) >>> 0;
  }
  return h || 1;
}

/**
 * The land about the pistes at twice the points, its steep faces carved finer than its slice holds them (`hm_proc_fine.c`, which the
 * native game runs too): `heights`, nx by nz and NaN where there is none, from (x0, z0) in the world, `cell` apart; `held`, 1 where it
 * is to be left as it is; `deeper`, how many metres more snow lies in its hollows. Gives (2 nx - 1) by (2 nz - 1).
 */
export function fineLandWasm(heights: Float32Array, held: Uint8Array, nx: number, nz: number, x0: number, z0: number, cell: number, deeper: number): Float32Array {
  const w = requireWasm(), n = nx * nz, m = (nx * 2 - 1) * (nz * 2 - 1);
  const inPtr = w.hm_wasm_alloc(n * 4), heldPtr = w.hm_wasm_alloc(n), outPtr = w.hm_wasm_alloc(m * 4);
  // (Views made after all is allocated: the memory growing leaves those made before it empty.)
  new Float32Array(w.memory.buffer, inPtr, n).set(heights);
  new Uint8Array(w.memory.buffer, heldPtr, n).set(held);
  w.hm_wasm_fine_land(inPtr, heldPtr, nx, nz, x0, z0, cell, deeper, outPtr);
  const out = new Float32Array(w.memory.buffer, outPtr, m).slice();
  w.hm_wasm_free(inPtr); w.hm_wasm_free(heldPtr); w.hm_wasm_free(outPtr);
  return out;
}

/** A surveyed land at half its step, its steep rock and its sharp crests broken (`hm_proc_fine.h`); `held`, where it is to be left, or null for a tile of a larger. */
export function fineRockWasm(heights: Float32Array, held: Uint8Array | null, nx: number, nz: number, x0: number, z0: number, cell: number): Float32Array {
  const w = requireWasm(), n = nx * nz, m = (nx * 2 - 1) * (nz * 2 - 1);
  const inPtr = w.hm_wasm_alloc(n * 4), heldPtr = held ? w.hm_wasm_alloc(n) : 0, outPtr = w.hm_wasm_alloc(m * 4);
  new Float32Array(w.memory.buffer, inPtr, n).set(heights);
  if (held) new Uint8Array(w.memory.buffer, heldPtr, n).set(held);
  w.hm_wasm_fine_rock(inPtr, heldPtr, nx, nz, x0, z0, cell, outPtr);
  const out = new Float32Array(w.memory.buffer, outPtr, m).slice();
  w.hm_wasm_free(inPtr); if (held) w.hm_wasm_free(heldPtr); w.hm_wasm_free(outPtr);
  return out;
}

/** What a tree is, by the number the shared generator knows it by (`HM_TREE_*` in `hm_proc_trees.h`). */
export const TREE_KINDS = { spruce: 0, pine: 1, birch: 2, alder: 3, aspen: 4, rowan: 5, willow: 6, oak: 7, beech: 8 } as const;

/** Grow one tree using the shared C11 `hm_proc_trees.c` generator. */
export function growTreeWasm(
  seed: number,
  kind: keyof typeof TREE_KINDS,
  ox: number, oy: number, oz: number,
  tall: number, girth: number, own: number,
  detail: number,
  applyWinterSnow = true,
): { wood: Float32Array; woodCount: number; cards: Float32Array; cardCount: number } {
  const w = requireWasm();
  const resPtr = w.hm_wasm_grow_tree(
    seed >>> 0, TREE_KINDS[kind],
    ox, oy, oz,
    tall, girth, own,
    detail, applyWinterSnow ? 1 : 0,
  );
  const dv = new DataView(w.memory.buffer);
  const woodPtr = dv.getUint32(resPtr, true);
  const woodCount = dv.getInt32(resPtr + 4, true);
  const cardPtr = dv.getUint32(resPtr + 8, true);
  const cardCount = dv.getInt32(resPtr + 12, true);
  const wood = woodCount > 0 ? new Float32Array(w.memory.buffer, woodPtr, woodCount * HM_PROC_VERT_FLOATS) : new Float32Array(0);
  const cards = cardCount > 0 ? new Float32Array(w.memory.buffer, cardPtr, cardCount * HM_PROC_CARD_FLOATS) : new Float32Array(0);
  return { wood, woodCount, cards, cardCount };
}

/** Build one village house using the shared C11 `hm_proc_buildings.c` generator. */
export function buildHouseWasm(desc: HouseDesc): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(120);
  const dv = new DataView(w.memory.buffer);
  let o = ptr;
  dv.setInt32(o, desc.style, true); o += 4;
  dv.setInt32(o, desc.role, true); o += 4;
  dv.setInt32(o, desc.storeys, true); o += 4;
  dv.setInt32(o, desc.bays, true); o += 4;
  dv.setInt32(o, desc.dormers, true); o += 4;
  dv.setInt32(o, desc.endDoor, true); o += 4;
  dv.setInt32(o, desc.gable, true); o += 4;
  dv.setInt32(o, desc.walkable, true); o += 4;
  dv.setUint32(o, desc.seed >>> 0, true); o += 4;
  dv.setFloat32(o, desc.x, true); o += 4;
  dv.setFloat32(o, desc.y, true); o += 4;
  dv.setFloat32(o, desc.z, true); o += 4;
  dv.setFloat32(o, desc.w, true); o += 4;
  dv.setFloat32(o, desc.d, true); o += 4;
  dv.setFloat32(o, desc.turn, true); o += 4;
  dv.setFloat32(o, desc.drop, true); o += 4;
  dv.setFloat32(o, desc.basement, true); o += 4;
  dv.setFloat32(o, desc.jetty, true); o += 4;
  dv.setFloat32(o, desc.door, true); o += 4;
  for (let i = 0; i < 4; i++) { dv.setFloat32(o, desc.heights[i] ?? 2.8, true); o += 4; }
  dv.setFloat32(o, desc.r, true); o += 4;
  dv.setFloat32(o, desc.g, true); o += 4;
  dv.setFloat32(o, desc.b, true); o += 4;
  dv.setFloat32(o, desc.chapelTowerW ?? 4.6, true); o += 4;
  dv.setFloat32(o, desc.chapelTowerH ?? 14.9, true); o += 4;
  dv.setFloat32(o, desc.chapelSpireH ?? 10.3, true); o += 4;
  dv.setFloat32(o, desc.chapelChoirD ?? 3.7, true); o += 4;

  const resPtr = w.hm_wasm_build_house(ptr);
  const rdv = new DataView(w.memory.buffer);
  const vertPtr = rdv.getUint32(resPtr, true);
  const count = rdv.getInt32(resPtr + 4, true);
  const verts = count > 0 ? new Float32Array(w.memory.buffer, vertPtr, count * HM_PROC_VERT_FLOATS) : new Float32Array(0);
  return { verts, count };
}


export function buildBridgeWasm(desc: BridgeDesc): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(40);
  const dv = new DataView(w.memory.buffer);
  let o = ptr;
  dv.setFloat32(o, desc.ax, true); o += 4;
  dv.setFloat32(o, desc.az, true); o += 4;
  dv.setFloat32(o, desc.bx, true); o += 4;
  dv.setFloat32(o, desc.bz, true); o += 4;
  dv.setFloat32(o, desc.y0, true); o += 4;
  dv.setFloat32(o, desc.y1, true); o += 4;
  dv.setFloat32(o, desc.lakeLevel, true); o += 4;
  dv.setFloat32(o, desc.halfW ?? 1.3, true); o += 4;
  dv.setFloat32(o, desc.railH ?? 1.05, true); o += 4;
  dv.setFloat32(o, desc.archMin ?? 1.2, true); o += 4;

  const resPtr = w.hm_wasm_build_bridge(ptr);
  const rdv = new DataView(w.memory.buffer);
  const vertPtr = rdv.getUint32(resPtr, true);
  const count = rdv.getInt32(resPtr + 4, true);
  const verts = count > 0 ? new Float32Array(w.memory.buffer, vertPtr, count * HM_PROC_VERT_FLOATS) : new Float32Array(0);
  return { verts, count };
}


export function buildCaveMouthWasm(desc: CaveMouthDesc): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const gridN = (HM_PROC_MOUND_ROWS + 1) * HM_PROC_MOUND_W;
  const ptr = ensureScratch(44 + gridN * 4);
  const dv = new DataView(w.memory.buffer);
  let o = ptr;
  dv.setFloat32(o, desc.ox, true); o += 4;
  dv.setFloat32(o, desc.oy, true); o += 4;
  dv.setFloat32(o, desc.oz, true); o += 4;
  dv.setFloat32(o, desc.yaw, true); o += 4;
  dv.setFloat32(o, desc.caveHw, true); o += 4;
  dv.setFloat32(o, desc.caveTall, true); o += 4;
  dv.setFloat32(o, desc.caveRough, true); o += 4;
  dv.setFloat32(o, desc.holeTo, true); o += 4;
  dv.setInt32(o, desc.seed | 0, true); o += 4;
  dv.setInt32(o, desc.zIntoPos ? 1 : 0, true); o += 4;
  dv.setInt32(o, desc.includeTunnel ? 1 : 0, true); o += 4;
  new Float32Array(w.memory.buffer, o, gridN).set(desc.groundGrid.subarray(0, gridN));

  const resPtr = w.hm_wasm_build_cave_mouth(ptr);
  const rdv = new DataView(w.memory.buffer);
  const vertPtr = rdv.getUint32(resPtr, true);
  const count = rdv.getInt32(resPtr + 4, true);
  const verts = count > 0 ? new Float32Array(w.memory.buffer, vertPtr, count * HM_PROC_VERT_FLOATS) : new Float32Array(0);
  return { verts, count };
}


export function buildDungeonWasm(desc: DungeonDesc): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(664);
  const dv = new DataView(w.memory.buffer);
  new Uint8Array(w.memory.buffer, ptr, 664).fill(0);
  let o = ptr;
  const rc = Math.min(12, desc.rooms.length);
  const tc = Math.min(24, desc.torches.length);
  dv.setInt32(o, desc.mode, true); o += 4;
  dv.setInt32(o, rc, true); o += 4;
  dv.setInt32(o, tc, true); o += 4;
  dv.setInt32(o, desc.braziersLit | 0, true); o += 4;
  dv.setInt32(o, desc.doorUnlocked ? 1 : 0, true); o += 4;
  dv.setInt32(o, desc.hasKey ? 1 : 0, true); o += 4;
  dv.setInt32(o, desc.captivePresent ? 1 : 0, true); o += 4;
  dv.setInt32(o, desc.captiveFreed ? 1 : 0, true); o += 4;
  dv.setInt32(o, desc.chestOpened ? 1 : 0, true); o += 4;
  dv.setInt32(o, desc.includeEscapeTunnel ? 1 : 0, true); o += 4;
  dv.setFloat32(o, desc.lockedDoorZ ?? 0, true); o += 4;
  dv.setFloat32(o, desc.keyX ?? 0, true); o += 4;
  dv.setFloat32(o, desc.keyZ ?? 0, true); o += 4;
  dv.setFloat32(o, desc.captiveX ?? 0, true); o += 4;
  dv.setFloat32(o, desc.captiveZ ?? 0, true); o += 4;
  dv.setFloat32(o, desc.chestX ?? 0, true); o += 4;
  dv.setFloat32(o, desc.chestZ ?? 0, true); o += 4;
  dv.setFloat32(o, desc.hermitX ?? 0, true); o += 4;
  dv.setFloat32(o, desc.hermitZ ?? 0, true); o += 4;
  for (let i = 0; i < 3; i++) { dv.setFloat32(o, desc.brazierZ?.[i] ?? 0, true); o += 4; }
  for (let i = 0; i < 12; i++) {
    const r = desc.rooms[i];
    if (r) {
      dv.setFloat32(o, r.x0, true);
      dv.setFloat32(o + 4, r.x1, true);
      dv.setFloat32(o + 8, r.z0, true);
      dv.setFloat32(o + 12, r.z1, true);
      dv.setFloat32(o + 16, r.floorY, true);
      dv.setInt32(o + 20, r.tag | 0, true);
    }
    o += 24;
  }
  for (let i = 0; i < tc; i++) {
    dv.setFloat32(o + i * 12, desc.torches[i][0], true);
    dv.setFloat32(o + i * 12 + 4, desc.torches[i][1], true);
    dv.setFloat32(o + i * 12 + 8, desc.torches[i][2], true);
  }

  const resPtr = w.hm_wasm_build_dungeon(ptr);
  const rdv = new DataView(w.memory.buffer);
  const vertPtr = rdv.getUint32(resPtr, true);
  const count = rdv.getInt32(resPtr + 4, true);
  const verts = count > 0 ? new Float32Array(w.memory.buffer, vertPtr, count * HM_PROC_VERT_FLOATS) : new Float32Array(0);
  return { verts, count };
}

function readGeomRes(w: ProcgenExports, resPtr: number): { verts: Float32Array; count: number } {
  const rdv = new DataView(w.memory.buffer);
  const vertPtr = rdv.getUint32(resPtr, true);
  const count = rdv.getInt32(resPtr + 4, true);
  const verts = count > 0 ? new Float32Array(w.memory.buffer, vertPtr, count * HM_PROC_VERT_FLOATS) : new Float32Array(0);
  return { verts, count };
}

/** Build a village lamp post via shared C11 `hm_proc_build_lamp`. */
export function buildLampWasm(x: number, y: number, z: number, yaw = 0, includeGlow = false): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(20);
  const dv = new DataView(w.memory.buffer);
  dv.setFloat32(ptr, x, true);
  dv.setFloat32(ptr + 4, y, true);
  dv.setFloat32(ptr + 8, z, true);
  dv.setFloat32(ptr + 12, yaw, true);
  dv.setInt32(ptr + 16, includeGlow ? 1 : 0, true);
  return readGeomRes(w, w.hm_wasm_build_lamp(ptr));
}

/** Build the lakeside timber jetty via shared C11 `hm_proc_build_jetty`. */
export function buildJettyWasm(
  ax: number, az: number, bx: number, bz: number, yStart: number, lakeLevel: number, includeLamp = false,
): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(28);
  const dv = new DataView(w.memory.buffer);
  dv.setFloat32(ptr, ax, true);
  dv.setFloat32(ptr + 4, az, true);
  dv.setFloat32(ptr + 8, bx, true);
  dv.setFloat32(ptr + 12, bz, true);
  dv.setFloat32(ptr + 16, yStart, true);
  dv.setFloat32(ptr + 20, lakeLevel, true);
  dv.setInt32(ptr + 24, includeLamp ? 1 : 0, true);
  return readGeomRes(w, w.hm_wasm_build_jetty(ptr));
}

/** Build one lakeside ice-fishing hut via shared C11 `hm_proc_build_ice_hut`. */
export function buildIceHutWasm(x: number, z: number, lakeLevel: number, index: number): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(16);
  const dv = new DataView(w.memory.buffer);
  dv.setFloat32(ptr, x, true);
  dv.setFloat32(ptr + 4, z, true);
  dv.setFloat32(ptr + 8, lakeLevel, true);
  dv.setInt32(ptr + 12, index | 0, true);
  return readGeomRes(w, w.hm_wasm_build_ice_hut(ptr));
}

/** Build boathouse slipway, ice-bound rowboat, trestles & upturned rowboat via shared C11 `hm_proc_build_boathouse_boats`. */
export function buildBoathouseBoatsWasm(
  bhX: number, bhY: number, bhZ: number, bhW: number, bhD: number, bhTurn: number,
  lakeLevel: number, yIceBoat: number, yUpturned: number,
): { verts: Float32Array; count: number } {
  const w = requireWasm();
  const ptr = ensureScratch(36);
  const dv = new DataView(w.memory.buffer);
  dv.setFloat32(ptr, bhX, true);
  dv.setFloat32(ptr + 4, bhY, true);
  dv.setFloat32(ptr + 8, bhZ, true);
  dv.setFloat32(ptr + 12, bhW, true);
  dv.setFloat32(ptr + 16, bhD, true);
  dv.setFloat32(ptr + 20, bhTurn, true);
  dv.setFloat32(ptr + 24, lakeLevel, true);
  dv.setFloat32(ptr + 28, yIceBoat, true);
  dv.setFloat32(ptr + 32, yUpturned, true);
  return readGeomRes(w, w.hm_wasm_build_boathouse_boats(ptr));
}

/** Build one angular frost-shattered granite boulder via shared C11 `hm_proc_build_boulder`. */
export function buildBoulderWasm(seed: number): BufferGeometry {
  const w = requireWasm();
  const { verts, count } = readGeomRes(w, w.hm_wasm_build_boulder(seed >>> 0));
  return procGeomToBufferGeometry(verts, count, false);
}

/** Build a hooded & robed Folk mesh part (`partMask`: 1=body, 2=head, 3=combined) via shared C11 `hm_proc_build_folk`. */
export function buildFolkWasm(
  pose: 0 | 1 | 2,
  robeRgb: [number, number, number],
  hoodRgb: [number, number, number],
  skinRgb: [number, number, number],
  partMask: 1 | 2 | 3 = 3,
): BufferGeometry {
  const w = requireWasm();
  const ptr = ensureScratch(60);
  const dv = new DataView(w.memory.buffer);
  let o = ptr;
  dv.setInt32(o, pose, true); o += 4;
  dv.setInt32(o, partMask, true); o += 4;
  dv.setFloat32(o, 0, true); o += 4;
  dv.setFloat32(o, 0, true); o += 4;
  dv.setFloat32(o, 0, true); o += 4;
  dv.setFloat32(o, 0, true); o += 4;
  dv.setFloat32(o, robeRgb[0], true); o += 4;
  dv.setFloat32(o, robeRgb[1], true); o += 4;
  dv.setFloat32(o, robeRgb[2], true); o += 4;
  dv.setFloat32(o, hoodRgb[0], true); o += 4;
  dv.setFloat32(o, hoodRgb[1], true); o += 4;
  dv.setFloat32(o, hoodRgb[2], true); o += 4;
  dv.setFloat32(o, skinRgb[0], true); o += 4;
  dv.setFloat32(o, skinRgb[1], true); o += 4;
  dv.setFloat32(o, skinRgb[2], true); o += 4;
  const { verts, count } = readGeomRes(w, w.hm_wasm_build_folk(ptr));
  return procGeomToBufferGeometry(verts, count, true);
}

/** Build a shared C11 spectacle mesh (`0=plane, 1=saucer, 2=cart, 3=snowman, 4=parachute, 5=iceJump`). */
export function buildSpectacleWasm(kind: number, arg0 = 3, farg0 = 60): BufferGeometry {
  const w = requireWasm();
  const { verts, count } = readGeomRes(w, w.hm_wasm_build_spectacle(kind | 0, arg0 | 0, farg0));
  return procGeomToBufferGeometry(verts, count, true);
}

/** Build a shared C11 held weapon mesh (`0=sword..6=bazooka`). */
export function buildWeaponWasm(kind: number): BufferGeometry {
  const w = requireWasm();
  const { verts, count } = readGeomRes(w, w.hm_wasm_build_weapon(kind | 0));
  return procGeomToBufferGeometry(verts, count, true);
}

/** Convert a packed C11 `hm_proc_vert` array into a Three.js `BufferGeometry` (with optional vertex colors). */
export function procGeomToBufferGeometry(verts: Float32Array, count: number, withColor = true): BufferGeometry {
  const pos = new Float32Array(count * 3);
  const norm = new Float32Array(count * 3);
  const col = withColor ? new Float32Array(count * 3) : null;
  for (let i = 0; i < count; i++) {
    const k = i * HM_PROC_VERT_FLOATS;
    const j = i * 3;
    pos[j] = verts[k]; pos[j + 1] = verts[k + 1]; pos[j + 2] = verts[k + 2];
    norm[j] = verts[k + 3]; norm[j + 1] = verts[k + 4]; norm[j + 2] = verts[k + 5];
    if (col) {
      col[j] = verts[k + 8]; col[j + 1] = verts[k + 9]; col[j + 2] = verts[k + 10];
    }
  }
  const geo = new BufferGeometry();
  geo.setAttribute('position', new BufferAttribute(pos, 3));
  geo.setAttribute('normal', new BufferAttribute(norm, 3));
  if (col) geo.setAttribute('color', new BufferAttribute(col, 3));
  return geo;
}

/** Append lakeside wood/metal C11 vertices into Three.js `MeshBuilder`s (skipping Native-only snow/window overlays). */
export function appendLakesideVertsToBuilders(
  verts: Float32Array,
  count: number,
  wood: MeshBuilder,
  metal: MeshBuilder,
  colorBoost = 1.2,
): void {
  for (let i = 0; i + 2 < count; i += 3) {
    const k0 = i * HM_PROC_VERT_FLOATS;
    const matId = Math.round(verts[k0 + 13]);
    if (matId === HM_MAT.SNOW || matId === HM_MAT.FLAME || matId === HM_MAT.WINDOW) continue;
    const target = (matId === HM_MAT.METAL || matId === HM_MAT.IRON) ? metal : wood;
    const ids: [number, number, number] = [0, 0, 0];
    for (let c = 0; c < 3; c++) {
      const k = (i + c) * HM_PROC_VERT_FLOATS;
      const vid = target.addVertex(
        verts[k], verts[k + 1], verts[k + 2],
        verts[k + 3], verts[k + 4], verts[k + 5],
        verts[k + 6], verts[k + 7],
        Math.min(1, verts[k + 8] * colorBoost),
        Math.min(1, verts[k + 9] * colorBoost),
        Math.min(1, verts[k + 10] * colorBoost),
      );
      target.setOpen(vid, verts[k + 12]);
      ids[c] = vid;
    }
    target.addTriangle(ids[0], ids[1], ids[2]);
  }
}

const HOUSE_MAT_NAMES: Record<number, string> = {
  [HM_MAT.STONE]: 'stone',
  [HM_MAT.PLASTER]: 'plaster',
  [HM_MAT.WOOD]: 'wood',
  [HM_MAT.TILE]: 'tile',
  [HM_MAT.METAL]: 'metal',
  [HM_MAT.GLASS]: 'glass',
  [HM_MAT.WINDOW]: 'window',
  [HM_MAT.SNOW]: 'snow',
  [HM_MAT.FLAME]: 'window',
};

/** Unpack C11 `hm_proc_vert` triangles into Browser Three.js `MeshBuilder`s by material name. */
export function appendHouseVertsToMeshBuilders(
  verts: Float32Array,
  count: number,
  getMesh: (matName: string) => MeshBuilder,
): void {
  for (let t = 0; t + 2 < count; t += 3) {
    const k0 = t * HM_PROC_VERT_FLOATS;
    const matId = Math.round(verts[k0 + 13]);
    const r0 = verts[k0 + 8], g0 = verts[k0 + 9], b0 = verts[k0 + 10];
    // Painted clapboard siding & white/cream trim use `paintedWood` (neutral light albedo with wood grain/bevels) so Three.js's
    // dark-oak `wood` texture does not darken painted facades while preserving timber grain instead of lime plaster trowel marks.
    const isPaintedWood = matId === HM_MAT.WOOD && (r0 >= 0.42 || g0 >= 0.34 || b0 >= 0.34);
    const matName = isPaintedWood ? 'paintedWood' : (HOUSE_MAT_NAMES[matId] ?? 'plaster');
    const boost = matId === HM_MAT.SNOW ? 1.0 : isPaintedWood ? 1.24 : matId === HM_MAT.WOOD ? 1.45 : matId === HM_MAT.PLASTER ? 1.16 : 1.08;
    const mb = getMesh(matName);
    const ids: [number, number, number] = [0, 0, 0];
    for (let c = 0; c < 3; c++) {
      const k = (t + c) * HM_PROC_VERT_FLOATS;
      const r = matId === HM_MAT.SNOW ? 1.0 : Math.min(1.0, verts[k + 8] * boost);
      const g = matId === HM_MAT.SNOW ? 1.02 : Math.min(1.0, verts[k + 9] * boost);
      const b = matId === HM_MAT.SNOW ? 1.05 : Math.min(1.0, verts[k + 10] * boost);
      const vid = mb.addVertex(
        verts[k], verts[k + 1], verts[k + 2],
        verts[k + 3], verts[k + 4], verts[k + 5],
        verts[k + 6], verts[k + 7],
        r, g, b,
      );
      mb.setOpen(vid, verts[k + 12]);
      ids[c] = vid;
    }
    mb.addTriangle(ids[0], ids[1], ids[2]);
  }
}
