/**
 * The sea of a land that comes down to it (asked: "can you improve the ocean surface to be nice visually, like ocean would be in this
 * fjord"): one sheet at the water's level over all of it, seen where the land lies lower. Sheltered water in winter: dark and cold,
 * ruffled by a light wind in patches, with smooth slicks drawn out along it between them; giving back the sky and its clouds, and the
 * mountains across it, looked for along the way the light came over the land's own heights; and the sun, a path of glitter.
 *
 * Its ripples are one small picture of slopes, read at three sizes, each moving its own way; with the squares of the slopes kept beside
 * them, so that where ripples are finer than a point of the picture the water is rougher by as much, and not a mirror.
 */
import { ClampToEdgeWrapping, DataTexture, DataUtils, HalfFloatType, LinearFilter, LinearMipmapLinearFilter, Mesh, PlaneGeometry, RedFormat, RepeatWrapping, RGBAFormat, type Texture, Vector2 } from 'three';
import { MeshBasicNodeMaterial } from 'three/webgpu';
import * as TSL from 'three/tsl';
import { Rng } from '../src/core/rng';

type N = any; // eslint-disable-line @typescript-eslint/no-explicit-any

const { cameraPosition, clamp, dot, exp, float, Fn, If, length, Loop, max, min, mix, normalize, positionWorld, pow, reflect, smoothstep, texture, time, uniform, vec2, vec3, vec4 } = TSL as N;

/** Which way the wind goes over it, and how far the picture of its ripples reaches at each of its sizes, metres. */
const WIND = [0.86, 0.51], SIZES = [5.3, 23, 117] as const;
/** The heights the mirrored mountains are looked for in: metres between two; and the steps out along the light, each so much longer than the last. */
const HEIGHTS = 80, STEPS = 12;

let ripples: DataTexture | null = null;
/** The slopes of rippled water, repeating: across x and z, and the sum of their squares. */
export function rippleSlopes(): DataTexture {
  if (ripples) return ripples;
  const S = 256, rng = new Rng('sea'), sx = new Float32Array(S * S), sz = new Float32Array(S * S);
  // (Waves of whole numbers to the picture's side, so that it repeats, most of them going with the wind, the shorter the lower.)
  for (let w = 0; w < 54; w++) {
    const k = 2.5 * Math.pow(2, rng.range(0, 4.1)), a = (rng.range(-1, 1) + rng.range(-1, 1)) * 0.95;
    const kx = Math.round(k * Math.cos(a)), kz = Math.round(k * Math.sin(a)), at = rng.range(0, 6.283), n = Math.hypot(kx, kz);
    if (!n) continue;
    const steep = 0.02 * Math.pow(n / 8, -0.35);
    for (let j = 0; j < S; j++) for (let i = 0; i < S; i++) {
      // (Its crests narrower than its troughs.)
      const p = (6.28318 * (kx * i + kz * j)) / S + at, s = steep * (Math.cos(p) - 0.35 * Math.sin(2 * p));
      sx[j * S + i] += (s * kx) / n; sz[j * S + i] += (s * kz) / n;
    }
  }
  const out = new Uint16Array(S * S * 4), half = DataUtils.toHalfFloat;
  for (let k = 0; k < S * S; k++) { out[k * 4] = half(sx[k]); out[k * 4 + 1] = half(sz[k]); out[k * 4 + 2] = half(sx[k] ** 2 + sz[k] ** 2); out[k * 4 + 3] = half(1); }
  ripples = new DataTexture(out, S, S, RGBAFormat, HalfFloatType);
  ripples.wrapS = ripples.wrapT = RepeatWrapping; ripples.magFilter = LinearFilter; ripples.minFilter = LinearMipmapLinearFilter; ripples.generateMipmaps = true; ripples.anisotropy = 8;
  ripples.needsUpdate = true;
  return ripples;
}

/** What the sea is lit by: the sky the way it is given, its clouds and all; the way to the sun, its light and how much of it comes through; how dark it is. */
export interface SeaLight { sky: (dir: N) => N; sun: N; sunLight: N; sunLit: N; cloud: Texture }

/** The sea over `box` (x and z from, x and z to, in the land's own metres), `height` the land's height at a point. */
export function makeSea(box: readonly [number, number, number, number], height: (x: number, z: number) => number, light: SeaLight, mirrors = true): Mesh {
  const [x0, z0, x1, z1] = box, nx = Math.ceil((x1 - x0) / HEIGHTS), nz = Math.ceil((z1 - z0) / HEIGHTS);
  let land: DataTexture | null = null;
  if (mirrors) {
    const h = new Uint16Array(nx * nz);
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) { const y = height(x0 + (i + 0.5) * HEIGHTS, z0 + (j + 0.5) * HEIGHTS); h[j * nx + i] = DataUtils.toHalfFloat(y > 0 ? y : 0); }
    land = new DataTexture(h, nx, nz, RedFormat, HalfFloatType);
    land.wrapS = land.wrapT = ClampToEdgeWrapping; land.magFilter = land.minFilter = LinearFilter; land.needsUpdate = true;
  }
  const geometry = new PlaneGeometry(x1 - x0, z1 - z0).rotateX(-Math.PI / 2), m = new MeshBasicNodeMaterial({ polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -60 }), mesh = new Mesh(geometry, m), slopes = rippleSlopes();
  // (Its picture of the land's heights let go of with it: a material's pictures are not, by itself.)
  m.addEventListener('dispose', () => land?.dispose());
  // (A hand over the level the land's own flat water is drawn at, which it takes the place of.)
  mesh.position.set((x0 + x1) / 2, 0.05, (z0 + z1) / 2);
  mesh.name = 'sea';
  // (The box's first corner where the land stands in the scene, which it may be moved about in.)
  const corner = uniform(new Vector2()).onObjectUpdate(({ object }: { object: { matrixWorld: { elements: number[] } } }) => new Vector2(object.matrixWorld.elements[12] - (x1 - x0) / 2, object.matrixWorld.elements[14] - (z1 - z0) / 2)) as N;
  m.colorNode = Fn(() => {
    const P: N = positionWorld, to: N = cameraPosition.sub(P), away: N = length(to).toVar(), V: N = to.div(away).toVar(), at: N = P.xz;
    // Where the wind reaches the water, in patches some hundreds of metres across, and the slicks along it.
    const wind = vec2(WIND[0], WIND[1]), along: N = dot(at, wind), aside: N = dot(at, vec2(-WIND[1], WIND[0]));
    const read = (u: N): N => texture(light.cloud, u).r;
    const gusts: N = read(at.div(2900).add(wind.mul(time.mul(-0.0011)))), slick: N = read(vec2(along.div(5200), aside.div(640)).add(gusts.mul(0.05)));
    const ruffled: N = mix(float(0.22), 1, smoothstep(0.36, 0.62, gusts)).mul(mix(float(0.3), 1, smoothstep(0.38, 0.52, slick))).toVar();
    const slope: N = vec3(0).toVar();
    SIZES.forEach((size, k) => {
      const a = [0, 0.61, -0.43][k], c = Math.cos(a), s = Math.sin(a), go = wind.mul(time.mul(-[0.55, 1.1, 2.3][k]));
      const p: N = at.add(go), q: N = vec2(p.x.mul(c).sub(p.y.mul(s)), p.x.mul(s).add(p.y.mul(c))).div(size), r: N = texture(slopes, q).toVar(), w = [1, 0.8, 0.42][k];
      // (Turned back from the picture's own way to the world's.)
      slope.addAssign(vec3(r.x.mul(c).add(r.y.mul(s)).mul(w), r.y.mul(c).sub(r.x.mul(s)).mul(w), max(r.z.sub(r.x.mul(r.x)).sub(r.y.mul(r.y)), 0).mul(w * w)));
    });
    slope.mulAssign(vec3(ruffled, ruffled, ruffled.mul(ruffled)));
    const rough: N = slope.z.add(0.0004).toVar();
    const n: N = normalize(vec3(slope.x.negate(), 1, slope.y.negate())).toVar(), facing: N = clamp(dot(n, V), 0.02, 1).toVar();
    // (How much it mirrors, by how flat it is looked along; less than a still pool, flat along it, for the ripples hide one another.)
    const mirror: N = pow(float(1).sub(facing), 5).div(rough.mul(26).add(1)).mul(0.98).add(0.02).toVar();
    // (Ripples too fine to see still lift what is mirrored: on the whole they are seen on the side toward the eye.)
    const back: N = reflect(V.negate(), n).toVar();
    back.assign(normalize(vec3(back.x, max(back.y, 0.005).add(rough.sqrt().mul(0.55)), back.z)));
    const shown: N = light.sky(back).toVar();
    if (land) {
      const size = vec2(x1 - x0, z1 - z0), from: N = at.sub(corner).toVar();
      const heightAt = (p: N): N => texture(land!, p.div(size)).level(0).r;
      const far: N = float(90).toVar(), near: N = float(0).toVar(), beyond: N = float(-1).toVar(), hit: N = float(0).toVar(), found: N = vec2(0).toVar(), high: N = float(0).toVar();
      const over = (d: N): N => heightAt(from.add(back.xz.mul(d))).sub(back.y.mul(d));
      If(back.y.lessThan(0.75), () => {
        Loop(STEPS, () => {
          If(beyond.lessThan(0), () => {
            const o: N = over(far).toVar();
            If(o.greaterThan(0), () => { beyond.assign(far); }).Else(() => { hit.assign(max(hit, smoothstep(far.mul(-0.022).sub(4), 0, o).mul(0.5))); near.assign(far); });
            far.mulAssign(1.44);
          });
        });
        // (Between the last step clear of the land and the first in it, halved until it is found: by the steps alone, their ends were
        // edges across the mirrored mountains.)
        If(beyond.greaterThan(0), () => {
          Loop(5, () => {
            const mid: N = near.add(beyond).mul(0.5).toVar();
            If(over(mid).greaterThan(0), () => { beyond.assign(mid); }).Else(() => { near.assign(mid); });
          });
          hit.assign(1);
        }).Else(() => { beyond.assign(near); });
        found.assign(from.add(back.xz.mul(beyond))); high.assign(back.y.mul(beyond));
        If(hit.greaterThan(0), () => {
          // (Snow, lit as it faces; the woods dark along the shore under it.)
          const e = HEIGHTS, g: N = vec2(heightAt(found.add(vec2(e, 0))).sub(heightAt(found.sub(vec2(e, 0)))), heightAt(found.add(vec2(0, e))).sub(heightAt(found.sub(vec2(0, e))))).div(2 * e);
          const up: N = normalize(vec3(g.x.negate(), 1, g.y.negate())), steep: N = smoothstep(0.8, 0.62, up.y);
          const ground: N = mix(vec3(0.3, 0.34, 0.39), vec3(0.8, 0.84, 0.9), smoothstep(20, 300, high).mul(float(1).sub(steep.mul(0.5))));
          const lit: N = light.sunLight.mul(max(dot(up, light.sun), 0)).mul(0.318).add(light.sky(vec3(0, 1, 0)).mul(1.15));
          // (And the air between.)
          const air: N = exp(length(found.sub(from)).mul(-1 / 14000));
          shown.assign(mix(shown, mix(light.sky(normalize(vec3(back.x, 0.03, back.z))), ground.mul(lit), air), hit));
        });
      });
    }
    // The water itself, seen down into: a cold green-black, a little lighter where the sun goes into it.
    const zenith: N = light.sky(vec3(0, 1, 0)), into: N = max(light.sun.y, 0);
    const body: N = vec3(0.012, 0.05, 0.062).mul(zenith.mul(2.2).add(light.sunLight.mul(light.sunLit).mul(into).mul(0.16)));
    // The sun on the ripples: how many of them just now face halfway to it.
    const half: N = normalize(V.add(light.sun)).toVar(), lean: N = half.xz.div(max(half.y, 0.05)).add(vec2(slope.x, slope.y)), spread: N = rough.mul(1.0).add(0.00035).toVar();
    const facets: N = exp(dot(lean, lean).div(spread).negate()).div(spread.mul(3.14159)).div(pow(max(half.y, 0.1), 4));
    const glint: N = light.sunLight.mul(light.sunLit).mul(min(facets.mul(pow(float(1).sub(max(dot(half, V), 0)), 5).mul(0.98).add(0.02)).div(max(V.y, 0.06).mul(4)), 14));
    return vec4(mix(body, shown, mirror).add(glint), 1);
  })();
  mesh.updateMatrix();
  return mesh;
}
