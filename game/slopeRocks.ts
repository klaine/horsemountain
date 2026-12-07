import { BufferAttribute, BufferGeometry, Group, IcosahedronGeometry, InstancedMesh, Matrix4, Quaternion, Vector3 } from 'three';
import { MeshStandardNodeMaterial } from 'three/webgpu';
import * as TSL from 'three/tsl';
import { fbm3, Rng } from '../src/core/rng';
import { glinting, snowGlints } from '../src/render/siteMaterial';

/**
 * Instanced 3D snow-capped alpine boulders and rocky outcrops placed along steep snow/rock borders and off-piste flanks.
 * Breaks up the 2.5D heightfield silhouette with frost-shattered angular granite blocks whose upward-facing surfaces carry a crisp
 * snow cap matching the mountain snow (`SNOW`) and glinting in direct sun. Drawn in three instanced calls with shadow casting.
 */

// eslint-disable-next-line @typescript-eslint/no-explicit-any
type N = any;
const { float, mix, mx_noise_float, normalWorld, positionWorld, smoothstep, vec3, vec4 } = TSL as N;

/** One angular frost-shattered boulder variant, embedded slightly below y = 0 so it sits solidly into steep hillsides. */
function makeBoulderGeometry(seed: string): BufferGeometry {
  const rng = new Rng(seed);
  const g = new IcosahedronGeometry(1, 2);
  const pos = g.getAttribute('position') as BufferAttribute;
  // Three to four random cleavage planes flatten sides into natural angular granite faces instead of round pebbles.
  const planes: { n: Vector3; d: number }[] = [];
  for (let p = 0; p < 4; p++) {
    const n = new Vector3(rng.range(-1, 1), rng.range(-0.3, 0.9), rng.range(-1, 1)).normalize();
    planes.push({ n, d: rng.range(0.62, 0.86) });
  }
  const sx = rng.range(0.95, 1.35), sy = rng.range(0.56, 0.84), sz = rng.range(0.85, 1.25);
  const ox = rng.range(0, 40), oy = rng.range(0, 40), oz = rng.range(0, 40);
  const v = new Vector3();
  for (let i = 0; i < pos.count; i++) {
    v.fromBufferAttribute(pos, i);
    const n1 = fbm3(v.x * 1.6 + ox, v.y * 1.6 + oy, v.z * 1.6 + oz, 3);
    const n2 = fbm3(v.x * 3.8 - ox, v.y * 3.8 + oy, v.z * 3.8 - oz, 2);
    v.multiplyScalar(0.86 + n1 * 0.24 + n2 * 0.08);
    for (const pl of planes) {
      const dist = v.dot(pl.n);
      if (dist > pl.d) v.addScaledVector(pl.n, -(dist - pl.d) * 0.85);
    }
    // Flatten underside slightly and shift down so the base stays buried on sloped terrain.
    if (v.y < -0.25) v.y = -0.25 + (v.y + 0.25) * 0.4;
    v.set(v.x * sx, v.y * sy - 0.14, v.z * sz);
    pos.setXYZ(i, v.x, v.y, v.z);
  }
  // Non-indexed so flat/creased rock faces catch sharp alpine sunlight.
  const crisp = g.toNonIndexed();
  g.dispose();
  crisp.deleteAttribute('uv');
  crisp.computeVertexNormals();
  return crisp;
}

let sharedMat: MeshStandardNodeMaterial | null = null;
/** Shared TSL material for snow-capped alpine granite boulders: weathered slate rock sides + crisp glinting snow cap on top. */
export function boulderMaterial(): MeshStandardNodeMaterial {
  if (sharedMat) return sharedMat;
  const m = new MeshStandardNodeMaterial({ roughness: 0.92, metalness: 0 });
  const P: N = positionWorld, nw: N = normalWorld;
  const broad: N = mx_noise_float(P.mul(0.55).add(2.3)).mul(0.5).add(0.5).toVar();
  const fine: N = mx_noise_float(P.mul(3.4).add(7.1)).mul(0.5).add(0.5).toVar();
  const lichen: N = smoothstep(0.56, 0.78, mx_noise_float(P.mul(1.8).add(14.7)).mul(0.5).add(0.5)).mul(smoothstep(0.05, 0.55, nw.y));
  const rockBase: N = mix(vec3(0.24, 0.245, 0.26), vec3(0.42, 0.4, 0.38), broad).mul(mix(0.82, 1.12, fine));
  const rock: N = mix(rockBase, vec3(0.46, 0.42, 0.3), lichen.mul(0.32));
  // Snow cap settles on upward-facing facets (`nw.y > 0.45`), with a dark contact lip along the snow/stone rim.
  const cap: N = smoothstep(0.46, 0.7, nw.y.add(broad.sub(0.5).mul(0.24)).add(fine.sub(0.5).mul(0.14))).toVar();
  const lipAo: N = float(1).sub(cap.mul(float(1).sub(cap)).mul(0.32));
  const snow: N = vec3(0.78, 0.81, 0.86).mul(mix(0.95, 1.04, broad));
  m.colorNode = vec4(mix(rock, snow, cap).mul(lipAo), 1);
  m.roughnessNode = mix(float(0.94), float(0.62), cap);
  glinting(m, snowGlints(cap.mul(0.42)));
  return (sharedMat = m);
}

export interface RockGround {
  box: [number, number, number, number];
  heightAt(x: number, z: number): number;
  snowAt(x: number, z: number): number;
  steepAt(x: number, z: number): number;
  /** True where no boulder may sit: on any groomed piste, water, outside near land, or inside a village/camp. */
  keepOff(x: number, z: number): boolean;
  /** Distance to nearest piste edge (metres): focuses boulders where the rider actually skis past them. */
  nearPiste(x: number, z: number): number;
  seed: string;
}

/** Scatters instanced snow-capped boulders across rocky off-piste borders and hillsides; returns a group with shared material. */
export function sliceRocks(g: RockGround): Group {
  const group = new Group();
  group.name = 'boulders';
  const rng = new Rng(`boulders/${g.seed}`);
  const [x0, z0, x1, z1] = g.box;
  const CELL = 13;
  const buckets: Matrix4[][] = [[], [], []];
  const q = new Quaternion(), up = new Vector3(0, 1, 0), sc = new Vector3(), pos = new Vector3();

  for (let z = z0 + CELL * 0.5; z < z1; z += CELL) {
    for (let x = x0 + CELL * 0.5; x < x1; x += CELL) {
      const px = x + rng.range(-CELL * 0.42, CELL * 0.42);
      const pz = z + rng.range(-CELL * 0.42, CELL * 0.42);
      const dist = g.nearPiste(px, pz);
      if (dist > 130 || dist < 4.5 || g.keepOff(px, pz)) continue;
      const snow = g.snowAt(px, pz), steep = g.steepAt(px, pz);
      // Concentrate boulders at rock/snow borders and steep flanks, plus occasional solitary alpine outcrops beside the run.
      const edgeBand = snow < 0.88 && snow > 0.04 ? 0.48 : steep > 0.45 ? 0.24 : dist < 32 ? 0.075 : 0.03;
      if (!rng.chance(edgeBand)) continue;
      const y = g.heightAt(px, pz);
      if (y < 1.5) continue;
      const size = rng.chance(0.22) ? rng.range(2.0, 3.6) : rng.range(0.85, 2.0);
      // Embed deeper on steeper slopes so no underside hangs in the air.
      pos.set(px, y - size * (0.18 + Math.min(0.35, steep * 0.3)), pz);
      q.setFromAxisAngle(up, rng.range(0, Math.PI * 2));
      sc.set(size * rng.range(0.82, 1.2), size * rng.range(0.7, 1.1), size * rng.range(0.82, 1.2));
      const bIdx = rng.int(0, 2);
      buckets[bIdx].push(new Matrix4().compose(pos, q, sc));
      // Occasionally pair a larger boulder with 1–2 smaller talus companions beside it.
      if (size > 1.7 && rng.chance(0.55)) {
        const sub = rng.int(1, 2);
        for (let k = 0; k < sub; k++) {
          const ang = rng.range(0, Math.PI * 2), rad = size * rng.range(0.75, 1.35);
          const sx = px + Math.cos(ang) * rad, sz = pz + Math.sin(ang) * rad;
          if (g.keepOff(sx, sz) || g.nearPiste(sx, sz) < 4) continue;
          const ss = size * rng.range(0.35, 0.62);
          pos.set(sx, g.heightAt(sx, sz) - ss * 0.25, sz);
          q.setFromAxisAngle(up, rng.range(0, Math.PI * 2));
          sc.set(ss * rng.range(0.8, 1.25), ss * rng.range(0.65, 1.05), ss * rng.range(0.8, 1.25));
          buckets[(bIdx + k + 1) % 3].push(new Matrix4().compose(pos, q, sc));
        }
      }
    }
  }

  const mat = boulderMaterial();
  buckets.forEach((list, k) => {
    if (!list.length) return;
    const geo = makeBoulderGeometry(`boulder/${k}`);
    const mesh = new InstancedMesh(geo, mat, list.length);
    list.forEach((m, i) => mesh.setMatrixAt(i, m));
    mesh.castShadow = true;
    mesh.receiveShadow = true;
    mesh.name = `boulders ${k}`;
    mesh.computeBoundingSphere();
    group.add(mesh);
  });
  return group;
}
