/**
 * The rider's face for the native game, which draws its figures in one colour a point and reads no pictures: what each point of the
 * head, the eyes and the eyebrows is coloured in the body's own pictures, written as `native/src/hm_face_colours.h`.
 *
 *   node tools/faceColours.mjs        (needs `ffmpeg`, to read the pictures with)
 */
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';

/** From how high up the body its points are given (`FACE_FROM` there: the same). */
const FROM = 1.45;
const raw = readFileSync('figures/superhero-male.glb'), jsonLong = raw.readUInt32LE(12), J = JSON.parse(raw.subarray(20, 20 + jsonLong).toString()), bin = raw.subarray(28 + jsonLong);
const view = (k) => { const v = J.bufferViews[k]; return bin.subarray(v.byteOffset ?? 0, (v.byteOffset ?? 0) + v.byteLength); };
const floats = (k, n) => { const a = J.accessors[k], b = view(a.bufferView), stride = J.bufferViews[a.bufferView].byteStride ?? n * 4; return (i, q) => b.readFloatLE((a.byteOffset ?? 0) + i * stride + q * 4); };
const linear = (c) => (c / 255) ** 2.2, coded = (c) => Math.round(Math.min(1, c) ** (1 / 2.2) * 255);
/** The eyebrows come white, to be coloured: the brown the browser gives them (`outfit.ts`). */
const BROWN = [0x4a, 0x30, 0x20];

const parts = [];
for (const mesh of J.meshes) {
  const prim = mesh.primitives[0], material = J.materials[prim.material], image = J.images[J.textures[material.pbrMetallicRoughness.baseColorTexture.index].source];
  const file = view(image.bufferView), probe = execFileSync('ffprobe', ['-v', 'error', '-show_entries', 'stream=width,height', '-of', 'csv=p=0', '-'], { input: file }).toString().trim().split(',').map(Number);
  const [w, h] = probe, px = execFileSync('ffmpeg', ['-v', 'error', '-i', '-', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], { input: file, maxBuffer: 1 << 28 });
  const at = floats(prim.attributes.POSITION, 3), uv = floats(prim.attributes.TEXCOORD_0, 2), n = J.accessors[prim.attributes.POSITION].count;
  const kind = /hair/i.test(material.name) ? 'BROW' : /eye/i.test(material.name) ? 'EYE' : 'HEAD', colours = [];
  for (let i = 0; i < n; i++) {
    if (kind === 'HEAD' && at(i, 1) <= FROM) continue;
    const sum = [0, 0, 0], x = Math.floor((uv(i, 0) - Math.floor(uv(i, 0))) * w), y = Math.floor((uv(i, 1) - Math.floor(uv(i, 1))) * h);
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) for (let q = 0; q < 3; q++) sum[q] += linear(px[(Math.min(h - 1, Math.max(0, y + a)) * w + Math.min(w - 1, Math.max(0, x + b))) * 3 + q]) / 9;
    const c = sum.map((s, q) => coded(kind === 'BROW' ? s * linear(BROWN[q]) : s));
    colours.push(`0x${c.map((v) => v.toString(16).padStart(2, '0')).join('')}`);
  }
  const lines = [];
  for (let i = 0; i < colours.length; i += 14) lines.push(`    ${colours.slice(i, i + 14).join(',')},`);
  parts.push(`#define HM_FACE_${kind}_POINTS ${n}\nstatic const uint32_t HM_FACE_${kind}[${colours.length}] = {\n${lines.join('\n')}\n};\n`);
  console.log(kind, n, 'points,', colours.length, 'coloured');
}
writeFileSync('native/src/hm_face_colours.h', `/* Written by tools/faceColours.mjs, not by hand: the colours of the rider's face, a point at a time, in the order of the body's points
 * (\`figures/superhero-male.glb\`): of the head, those of its points standing over HM_FACE_FROM metres; of the eyes and the eyebrows, all. */
#ifndef HM_FACE_COLOURS_H
#define HM_FACE_COLOURS_H
#include <stdint.h>

#define HM_FACE_FROM ${FROM}f

${parts.join('\n')}
#endif
`);
