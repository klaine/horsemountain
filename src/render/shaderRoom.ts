/**
 * Room for the large shaders' variables, by WebGPU.
 *
 * three.js declares every variable of a fragment shader for the whole module (`var<private>`), and the language promises only 8192 bytes
 * of those together. Chrome lets more by; Safari's engine, which every browser on an iPad runs on, refuses the shader, and what it was to
 * draw is not drawn at all: the ground's three, of some ten to twelve thousand bytes, were refused, and the snow and the mountains were
 * gone, the sky showing where they had been (asked: "Ground is transparent on ipad pro m1 with detailed snow"). A function has as much
 * room again of its own, so what is past the first is declared in `main` instead, where all but a few are used: the same variables, zero
 * to begin with either way, and the same picture.
 */

/** How many bytes a shader may keep for its module, and as many again in one function; and how many are kept there here, leaving some for what else is. */
const ROOM = 8192, KEPT = 6800;

const SIZES: Record<string, number> = { f32: 4, i32: 4, u32: 4, bool: 4, vec2: 8, vec3: 16, vec4: 16, mat2x2: 16, mat3x3: 48, mat4x4: 64 };

/** The bytes a variable of a type takes; one not known here (a structure) counted as none, and left where it is. */
function bytesOf(type: string): number {
  const t = type.trim(), many = /^array<\s*(.+?)\s*,\s*(\d+)u?\s*>$/.exec(t);
  if (many) return bytesOf(many[1]) * Number(many[2]);
  return SIZES[t.replace(/<.*$/, '')] ?? 0;
}

interface ShaderData { vars: string; codes: string; flow: string }
interface Builder { _getWGSLFragmentCode(data: ShaderData): string }

/** The same shader, what is past the module's room declared in its main function; as it was, if there is room for it all. */
function roomFor(data: ShaderData): ShaderData {
  const lines = data.vars.split('\n');
  const vars = lines.map((line) => { const m = /^\s*var<private>\s*(\w+)\s*:\s*([^;=]+);\s*$/.exec(line); return m ? { name: m[1], bytes: bytesOf(m[2]) } : null; });
  const all = vars.reduce((n, v) => n + (v?.bytes ?? 0), 0);
  if (all <= KEPT) return data;
  // (One that another function of the shader names as well has to stay the module's.)
  const elsewhere = new Set(data.codes.match(/\b\w+\b/g) ?? []);
  const kept: string[] = [], moved: string[] = [];
  let left = all, inMain = 0;
  for (let k = lines.length - 1; k >= 0; k--) {
    const v = vars[k];
    if (v && v.bytes && left > KEPT && inMain + v.bytes < ROOM - 256 && !elsewhere.has(v.name)) { moved.unshift(lines[k].replace('var<private>', 'var')); left -= v.bytes; inMain += v.bytes; } else kept.unshift(lines[k]);
  }
  return { ...data, vars: kept.join('\n'), flow: `${moved.join('\n\t')}\n\n\t${data.flow}` };
}

/** Has a renderer's shaders made with room for their variables. (WebGL 2's, which have no such bound, are left alone.) */
export function makeShaderRoom(renderer: { backend: unknown }): void {
  const backend = renderer.backend as { isWebGPUBackend?: boolean; createNodeBuilder(...of: unknown[]): Builder };
  if (!backend.isWebGPUBackend) return;
  const make = backend.createNodeBuilder.bind(backend);
  backend.createNodeBuilder = (...of) => {
    const b = make(...of), write = b._getWGSLFragmentCode.bind(b);
    b._getWGSLFragmentCode = (data) => write(roomFor(data));
    return b;
  };
}

interface Built { cache: { nodesData: WeakMap<object, unknown> }; globalCache: { nodesData: WeakMap<object, unknown> }; nodes: Set<unknown>; sequentialNodes: Set<unknown>; hashNodes: Record<string, unknown> }

/**
 * What a shader was worked out with let go of once it is written.
 *
 * three.js keeps, for each thing drawn, all it noted about every part of its shader while writing it: the types, the names, the pieces of
 * code. None of it is asked for again, but it was held for as long as the thing was, and with the thousand materials there are at the
 * resort it was most of what the page held: three hundred and fifty megabytes in Chrome, and over a thousand in Safari's engine, where
 * an iPad lets a page have far less than a Mac does (asked: "The garway mountains shows btw just black on ipad").
 */
export function letBuildersGo(renderer: unknown): void {
  const nodes = (renderer as { _nodes?: { _createNodeBuilderState(b: Built): unknown } })._nodes;
  if (!nodes?._createNodeBuilderState) return;
  const keep = nodes._createNodeBuilderState.bind(nodes);
  nodes._createNodeBuilderState = (b) => {
    const state = keep(b);
    for (const c of [b.cache, b.globalCache]) if (c) c.nodesData = new WeakMap();
    b.nodes = new Set(); b.sequentialNodes = new Set(); b.hashNodes = {};
    return state;
  };
}
