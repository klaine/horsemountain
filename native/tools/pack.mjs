// What the Windows game is made with but is not program (its land, its village, its rider's figure and its shaders), deflated into one
// file for the program to be built with (`#embed` in platform/windows/hm_win_baked.c), and a table of what is where in it; so that
// horsemountain.exe is the whole of the game. Run by `make windows` and `build-windows.ps1`: node tools/pack.mjs
import { readFileSync, writeFileSync, mkdirSync, readdirSync } from 'node:fs';
import { crc32, deflateRawSync } from 'node:zlib';
import { fileURLToPath } from 'node:url';

const top = fileURLToPath(new URL('../../', import.meta.url)), out = `${top}native/build/baked/`;

/**
 * A figure without its pictures and its movements, which the native game does not read (`load_glb_human_look` in `src/hm_models.c`):
 * their bytes made nothings, which deflate to next to nothing, and all else left where it lies.
 */
const figureOnly = (glb) => {
  const bytes = Buffer.from(glb), jsonLength = bytes.readUInt32LE(12), bin = 28 + jsonLength;
  const gltf = JSON.parse(bytes.subarray(20, 20 + jsonLength).toString());
  const read = new Set();
  for (const mesh of gltf.meshes) for (const p of mesh.primitives) {
    for (const a of [p.attributes.POSITION, p.attributes.JOINTS_0, p.attributes.WEIGHTS_0, p.indices]) if (a !== undefined) read.add(gltf.accessors[a].bufferView);
  }
  // (Views may lie over one another, a mesh's points among each other: only what no view that is read touches is cleared.)
  const kept = Buffer.alloc(bytes.length - bin);
  for (const v of read) {
    const { byteOffset = 0, byteLength } = gltf.bufferViews[v];
    bytes.copy(kept, byteOffset, bin + byteOffset, bin + byteOffset + byteLength);
  }
  kept.copy(bytes, bin);
  return bytes;
};

const files = [
  ['slopes/g2.json', 'slopes/g2.json'],
  ['slopes/g2-threewaters.json', 'slopes/g2-threewaters.json'],
  ['figures/superhero-male.glb', 'figures/superhero-male.glb', figureOnly],
  ...readdirSync(`${top}native/shaders/hlsl`).filter((f) => /\.hlsli?$/.test(f)).sort().map((f) => [`hlsl/${f}`, `native/shaders/hlsl/${f}`]),
];

let at = 0, whole = 0;
const packed = [], table = [];
for (const [name, path, made] of files) {
  const bytes = made ? made(readFileSync(top + path)) : readFileSync(top + path);
  const small = deflateRawSync(bytes, { level: 9, memLevel: 9 });
  table.push(`    { "${name}", s_baked + ${at}, ${small.length}u, ${bytes.length}u, 0x${crc32(bytes).toString(16).padStart(8, '0')}u },`);
  packed.push(small);
  at += small.length;
  whole += bytes.length;
}
mkdirSync(out, { recursive: true });
writeFileSync(`${out}baked.bin`, Buffer.concat(packed));
writeFileSync(`${out}baked.inc`, `${table.join('\n')}\n`);
console.log(`baked ${files.length} files: ${whole} bytes in ${at}`);
