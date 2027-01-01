/**
 * The air over the mountain: the sky, the haze over what is far off, the clouds, and how a picture of so bright a place is brought into
 * what a screen can show. All of it plain sums that the native game's shaders work out the same (`browserSkyAt`, `applyAlpineFog`,
 * `cloudField` and `photoTone` in `native/shaders/terrain.metal`, and their twins in `native/shaders/hlsl/`): a number changed here is
 * to be changed there.
 */
import { DataTexture, LinearFilter, LinearMipmapLinearFilter, RedFormat, RepeatWrapping, UnsignedByteType } from 'three';
import { clamp, dot, exp, float, max, min, mix, pow, smoothstep, vec3 } from 'three/tsl';
import { Rng } from '../src/core/rng';

type N = any; // eslint-disable-line @typescript-eslint/no-explicit-any

/**
 * What the air scatters out of light, red, green and blue. `up`: of light coming straight down through all of it (some half more than
 * the air at the sea does, as the sky is seen deeper from high up over snow). `along`: for each metre looked through, some five times
 * the air's own, so that ranges three kilometres off stand one behind another in blue as ranges fifteen off do, which is how large they
 * are meant to look. `dust`: what the haze in it scatters, of every colour alike.
 */
export const AIR = { up: [0.07, 0.16, 0.38], dust: 0.018, along: [0.42e-4, 0.72e-4, 1.25e-4], bright: 0.64, tint: [0.78, 0.89, 1.04] } as const;

/**
 * The clear sky's light from the way `dir`, the sun lying the way `sun`: what the air along it has scattered towards the eye. There is
 * some thirty times as much air to look through along the horizon as overhead, where only the blue of the sunlight is scattered in any
 * strength: so it is deep blue above and pale at the horizon, and brighter and warmer about the sun, by the haze.
 */
export const clearSky = (dir: N, sun: N): N => {
  const h: N = clamp(dir.y, 0, 1), air: N = float(1).div(h.mul(0.97).add(0.035)), c: N = dot(dir, sun), to: N = max(c, 0);
  const blue: N = vec3(...AIR.up).mul(air), dust: N = air.mul(AIR.dust);
  const glow: N = pow(to, 5).mul(0.9).add(pow(to, 40).mul(3.2)).add(0.55);
  const from: N = blue.mul(c.mul(c).add(1).mul(0.75)).add(vec3(1, 0.92, 0.8).mul(dust.mul(glow))).div(blue.add(dust));
  return from.mul(float(1).sub(exp(blue.add(dust).negate()))).mul(vec3(...AIR.tint)).mul(AIR.bright).mul(lowTint(h, to, sun));
};

/** How low the sun stands: 0 as by day, 1 as at evening (`EVENING_SUN` in `slopeLand.ts`), whose light has come a long way through the air. */
export const lowSun = (sun: N): N => float(1).sub(smoothstep(0.33, 0.46, sun.y));
/**
 * What a low sun does to the sky's colour: its light has lost its blue on the way, so that what the air low down scatters of it is
 * gold, and more so toward the sun, while overhead, lit through less of the air, it is a deeper blue than by day.
 */
const lowTint = (h: N, to: N, sun: N): N => {
  const near: N = pow(float(1).sub(h), 5).mul(to.mul(to).mul(0.75).add(0.25));
  return mix(vec3(1), mix(vec3(0.8, 0.84, 0.94), vec3(1.42, 0.92, 0.56), near), lowSun(sun));
};
/** `clearSky` in plain numbers, for the small picture of the sky that the models are lit by (`bakeEnv` in `slope.ts`): the same sums. */
export function clearSkyAt(x: number, y: number, z: number, sun: [number, number, number]): [number, number, number] {
  const h = Math.min(1, Math.max(0, y)), air = 1 / (h * 0.97 + 0.035), c = x * sun[0] + y * sun[1] + z * sun[2], to = Math.max(c, 0);
  const s = Math.min(1, Math.max(0, (sun[1] - 0.33) / 0.13)), low = 1 - s * s * (3 - 2 * s), near = (1 - h) ** 5 * (to * to * 0.75 + 0.25);
  const dust = air * AIR.dust, glow = to ** 5 * 0.9 + to ** 40 * 3.2 + 0.55, warm = [1, 0.92, 0.8], deep = [0.8, 0.84, 0.94], gold = [1.42, 0.92, 0.56];
  return [0, 1, 2].map((k) => {
    const blue = AIR.up[k] * air, from = (blue * (c * c + 1) * 0.75 + warm[k] * dust * glow) / (blue + dust);
    return from * (1 - Math.exp(-(blue + dust))) * AIR.tint[k] * AIR.bright * (1 + (deep[k] + (gold[k] - deep[k]) * near - 1) * low);
  }) as [number, number, number];
}

/** How much of the light from something `away` metres off comes through the air between, by its colour: the blue lost first. */
export const airThrough = (away: N): N => exp(vec3(...AIR.along).mul(away).negate());

/**
 * What the screen shows of so much light, as a photograph takes it: straight through the darks and the middle, so that snow in the
 * shade, the sky and snow in the sun stand as far apart as they do, then over a shoulder, never burnt out. The curve is taken for each
 * colour alone, which turns fire yellow, and for the strongest of them with the rest in proportion, which keeps its hue but never
 * whitens it; the two mixed, the second paler the brighter it is.
 */
export const photoTone = (c: N): N => {
  const from = 0.45, over = 1 - from;
  const curve = (x: N): N => min(x, from).add(float(1).sub(exp(max(x.sub(from), 0).div(-over))).mul(over));
  const lit: N = max(c, vec3(0)), most: N = max(max(lit.r, max(lit.g, lit.b)), 1e-4);
  const held: N = mix(lit.div(most), vec3(1), clamp(most.sub(1).div(most.add(2)), 0, 1).mul(0.6)).mul(curve(most));
  return mix(curve(lit), held, 0.6);
};

/** How the clouds' picture is made: so many points across, repeating. */
const CLOUD_SIZE = 512;

/**
 * A picture of cloud that repeats: noise at seven sizes, bent by noise of its own as wind bends cloud, so that its edges are torn and
 * drawn out and no shape in it is a circle. Its middle values lie about a half. (It had been some hundreds of discs laid over one
 * another, and their hard edges showed all over the sky and in the clouds' shadows on the snow.)
 */
export function cloudPicture(): DataTexture {
  const S = CLOUD_SIZE, rng = new Rng('cloud');
  // (Each size's own lattice of numbers, `n` across, read round its edge: what makes the picture repeat.)
  const lattice = (n: number) => { const v = new Float32Array(n * n); for (let k = 0; k < v.length; k++) v[k] = rng.range(0, 1); return { n, v }; };
  const read = ({ n, v }: { n: number; v: Float32Array }, x: number, y: number) => {
    const fx = x * n, fy = y * n, i = Math.floor(fx), j = Math.floor(fy), tx = fx - i, ty = fy - j;
    const u = tx * tx * tx * (tx * (tx * 6 - 15) + 10), w = ty * ty * ty * (ty * (ty * 6 - 15) + 10);
    const at = (a: number, b: number) => v[(((b % n) + n) % n) * n + (((a % n) + n) % n)];
    return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - w) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * w;
  };
  const sizes = [4, 8, 16, 32, 64, 128, 256].map(lattice), bends = [3, 3, 9, 9].map(lattice);
  const out = new Float32Array(S * S);
  let lo = Infinity, hi = -Infinity;
  for (let j = 0; j < S; j++) for (let i = 0; i < S; i++) {
    const x = i / S, y = j / S;
    const bx = x + (read(bends[0], x, y) - 0.5) * 0.22 + (read(bends[2], x, y) - 0.5) * 0.07, by = y + (read(bends[1], x, y) - 0.5) * 0.22 + (read(bends[3], x, y) - 0.5) * 0.07;
    let sum = 0, share = 0.5;
    for (const l of sizes) { sum += read(l, bx, by) * share; share *= 0.53; }
    out[j * S + i] = sum;
    if (sum < lo) lo = sum;
    if (sum > hi) hi = sum;
  }
  const t = new DataTexture(Uint8Array.from(out, (v) => Math.round(((v - lo) / (hi - lo)) * 255)), S, S, RedFormat, UnsignedByteType);
  t.wrapS = t.wrapT = RepeatWrapping; t.magFilter = LinearFilter; t.minFilter = LinearMipmapLinearFilter; t.generateMipmaps = true;
  t.needsUpdate = true;
  return t;
}

/**
 * The clouds over the way `dir`, their light and how far they hide the sky (the fourth): high thin cloud drawn out in the wind, and under
 * it broken banks of cloud, lit on the side towards the sun and blue-grey on the other. `read` gives the clouds' picture at a point.
 */
export const cloudsOver = (dir: N, sun: N, drift: N, read: (at: N) => N): { light: N; hides: N; thick: N } => {
  // (Over a plane above, nearer the horizon further off: drawn out along it, as cloud is seen.)
  const over: N = dir.xz.div(max(dir.y, 0.03).add(0.1)), to: N = max(dot(dir, sun), 0);
  // (Turned across the wind, long and thin, and torn along its length by the same picture read smaller.)
  const along: N = over.x.mul(0.82).add(over.y.mul(0.57)), aside: N = over.y.mul(0.82).sub(over.x.mul(0.57));
  const high: N = vec3(along.mul(0.035), aside.mul(0.16), 0).xy.add(drift.mul(0.6)), fibre: N = vec3(along.mul(0.11), aside.mul(0.62), 0).xy.add(drift);
  const wisp: N = smoothstep(0.46, 0.86, read(high).mul(0.62).add(read(fibre).mul(0.38))).mul(0.55);
  const low: N = over.mul(0.085).add(drift.mul(1.7)).add(0.37);
  const thick: N = read(low).mul(0.68).add(read(low.mul(3.7)).mul(0.22)).add(read(low.mul(11.3)).mul(0.1)).toVar(), sunward: N = read(low.add(sun.xz.mul(0.035)));
  const bank: N = smoothstep(0.56, 0.72, thick);
  // (How deep in cloud the light has come through to reach here: little at the edge towards the sun, much on the far side.)
  const lit: N = clamp(thick.sub(sunward).mul(2.6).add(0.62).sub(bank.mul(0.22)), 0, 1);
  const silver: N = pow(to, 8).mul(0.7);
  const bankLight: N = mix(vec3(0.27, 0.34, 0.46), vec3(0.95, 0.9, 0.84), lit).add(vec3(1, 0.88, 0.7).mul(silver.mul(float(1).sub(bank.mul(0.6)))));
  const wispLight: N = vec3(0.7, 0.74, 0.8).add(vec3(1, 0.88, 0.7).mul(silver));
  // (By a low sun their lit sides gold, the high cloud rose.)
  const evening: N = lowSun(sun), bankTint: N = mix(vec3(1), mix(vec3(0.78, 0.76, 0.86), vec3(1.12, 0.82, 0.58), lit), evening), wispTint: N = mix(vec3(1), vec3(1.14, 0.84, 0.74), evening);
  // (Both gone into the haze low down, where the air hides them.)
  const seen: N = smoothstep(0.015, 0.2, dir.y), b: N = bank.mul(0.9).mul(seen).toVar(), w: N = wisp.mul(seen).mul(float(1).sub(b)).toVar();
  return { light: bankLight.mul(bankTint).mul(b).add(wispLight.mul(wispTint).mul(w)).div(max(b.add(w), 1e-3)), hides: b.add(w), thick };
};

/**
 * A sky all under cloud, but broken: the light an outer coast has most of its winter days (asked, of photographs of Segla: "see if there is
 * something that could be tuned to make it look more like it"). Banks of slate and pale grey, `thick` the clouds' own (`cloudsOver`), a glow where
 * the sun is behind them, and under their edge, along the horizon, a strip of pale clear air, warm toward the sun.
 */
export const cloudDeck = (dir: N, sun: N, thick: N): N => {
  const to: N = max(dot(dir, sun), 0), thin: N = smoothstep(0.66, 0.34, thick), away: N = smoothstep(0.02, 0.3, dir.y);
  const banks: N = mix(vec3(0.17, 0.22, 0.31), vec3(0.5, 0.57, 0.69), thin.mul(mix(0.45, 1, away))).add(vec3(1, 0.9, 0.76).mul(pow(to, 5).mul(thin.mul(0.5).add(0.08))));
  const strip: N = smoothstep(0.14, 0.03, dir.y.add(thick.sub(0.5).mul(0.1)));
  return mix(banks, mix(vec3(0.46, 0.55, 0.68), vec3(0.92, 0.78, 0.6), pow(to, 2)), strip);
};
