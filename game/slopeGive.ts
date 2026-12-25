/**
 * Trees that give way (asked: "when skiing in short / not thick trees, or thin branches, they should give way with animation"; "they can
 * slow the skier slightly while they bend and give way, very minimally if very thin, more if thicker but still thin enough to not really
 * block"). A tree thin enough is skied through: pushed over the way the skier goes and aside, and left swinging behind it; a stout one's
 * trunk still stops it (`intoTree`), but the boughs about that only brush by. What is drawn of it is `src/render/giving.ts`. The same,
 * number for number, as `native/src/hm_give.c`: change both together.
 */
import { GIVING, givingAt, givingCount, givingThrough } from '../src/render/giving';

export const GIVE = {
  /** The tallest that gives, metres, as a conifer is stout for its height; a bare tree is as stout as a conifer of `bare` its height. */
  under: 6, bare: 0.75,
  /** How much of its speed a skier loses going through the middle of one: the thinnest, and the stoutest that gives; and through a stout one's boughs. */
  least: 0.012, most: 0.22, boughs: 0.04,
  /** How far over it is pushed, radians: the thinnest, and the stoutest. And a stout one's boughs, metres. */
  leans: [1.25, 0.7] as const, push: 0.6,
  /** How often it swings a second once let go, thin and stout, and how soon that dies. */
  swings: [2.3, 1.3] as const, dies: 0.15,
};
/** A tree as it is met: its foot, how far its boughs reach there, how tall it is, how stout (`stoutOf`), and how thick its trunk; none, one that gives. */
export interface Met { x: number; z: number; r: number; tall: number; stout?: number; core?: number }
const clamp = (x: number, a: number, b: number) => Math.max(a, Math.min(b, x)), mix = (a: number, b: number, t: number) => a + (b - a) * t;

/** How tall a conifer would be that is as stout; whether it gives; and how thick its trunk is to ski into, metres to its middle. */
export const stoutOf = (tall: number, bare: boolean) => tall * (bare ? GIVE.bare : 1);
export const coreOf = (tall: number, stout: number) => (stout < GIVE.under ? 0 : clamp(0.05 * tall, 0.28, 0.75));
/** From nought, the thinnest, to 1, the stoutest that gives. */
const share = (stout: number) => clamp((stout - 1.5) / (GIVE.under - 1.5), 0, 1);
/** What part of its speed is lost by one going `gone` metres on, so far from the middle of a tree (`off`) that reaches `r` to it. */
export function givesDrag(t: Met, off: number, r: number, gone: number): number {
  const all = t.core ? GIVE.boughs : mix(GIVE.least, GIVE.most, share(t.stout ?? 9) ** 1.6);
  return Math.min(0.5, (all * gone * Math.min(1, 1.6 * (1 - off / r) + 0.2)) / (2 * r));
}

/** One bent: which tree, how far (its lean, or its boughs' push) and how fast that changes; `held`, being pushed now; `at`, where its boughs are. */
interface Bent { t: Met; x: number; z: number; vx: number; vz: number; held: boolean; at: [number, number, number]; reach: number; y: number }
export interface Through { x: number; y: number; z: number; vx: number; vz: number; body: number }

export class Giving {
  private readonly bent: Bent[] = [];
  clear() { this.bent.length = 0; givingCount.value = 0; givingThrough.value.set(0, -1e5, 0, 0); }
  now() { return this.bent.map((b) => ({ tall: +b.t.tall.toFixed(1), gives: !b.t.core, by: +Math.hypot(b.x, b.z).toFixed(2), held: b.held })); }
  /**
   * A frame of it: what goes through (`by`, where and how fast), the trees about it, and how high the ground is; `ox` and `oz`, `oy`,
   * where the land lies in the scene. Gives back those first touched now, for their snow to be shaken off.
   */
  step(dt: number, by: Through | null, about: Met[], ground: (x: number, z: number) => number, ox = 0, oy = 0, oz = 0): Met[] {
    const fresh: Met[] = [], speed = by ? Math.hypot(by.vx, by.vz) : 0;
    for (const b of this.bent) b.held = false;
    if (by && speed > 0.4) {
      const gx = by.vx / speed, gz = by.vz / speed;
      for (const t of about) {
        if (t.stout === undefined) continue;
        const dx = t.x - by.x, dz = t.z - by.z, on = dx * gx + dz * gz, side = dx * -gz + dz * gx, whole = !t.core, reach = t.r + by.body;
        // (Pushed from as it is come to until it is skied off, a tall one's top trailing after it.)
        if (Math.abs(side) > reach || on > reach || on < -reach - (whole ? 0.3 * t.tall : 0)) continue;
        const y = ground(t.x, t.z);
        if (by.y - y > (whole ? 0.8 : 1) * t.tall || by.y - y < -3) continue;
        let b = this.bent.find((q) => q.t.x === t.x && q.t.z === t.z);
        if (!b) {
          if (on < -reach) continue;
          // (Where there are as many as can be, in place of the one that is bent least.)
          if (this.bent.length >= GIVING) { let k = 0; this.bent.forEach((q, i) => { const p = this.bent[k]; if (Math.abs(q.x) + Math.abs(q.z) + (q.held ? 9 : 0) < Math.abs(p.x) + Math.abs(p.z) + (p.held ? 9 : 0)) k = i; }); this.bent.splice(k, 1); }
          this.bent.push((b = { t, x: 0, z: 0, vx: 0, vz: 0, held: true, at: [t.x, y + 1.1, t.z], reach: 0.32 * t.tall + 0.35, y }));
          fresh.push(t);
        }
        b.held = true;
        const close = clamp((reach - Math.abs(side)) / (0.6 * reach), 0, 1), fast = Math.min(1, 0.35 + speed / 8), k = share(t.stout), hard = (whole ? mix(GIVE.leans[0], GIVE.leans[1], k) : GIVE.push) * close * fast;
        // (On before the skier, and out to whichever side it is of it.)
        const out = clamp(side / (0.5 * reach), -1, 1) * 0.8, wx = gx - gz * out, wz = gz + gx * out, l = Math.hypot(wx, wz), ease = 1 - Math.exp(-(10 + 1.2 * speed) * dt), px = b.x, pz = b.z;
        b.x += ((wx / l) * hard - b.x) * ease; b.z += ((wz / l) * hard - b.z) * ease;
        // (As fast as it is pushed, as far as that goes to its swing back; no more, or it lay flat before it.)
        if (dt > 0) { b.vx = clamp((b.x - px) / dt, -3, 3); b.vz = clamp((b.z - pz) / dt, -3, 3); }
        if (!whole) b.at = [t.x - dx * 0.85, by.y + 1.1, t.z - dz * 0.85];
      }
    }
    for (let k = this.bent.length - 1; k >= 0; k--) {
      const b = this.bent[k];
      if (!b.held) {
        const w = 2 * Math.PI * (b.t.core ? 2.4 : mix(GIVE.swings[0], GIVE.swings[1], share(b.t.stout!))), n = Math.max(1, Math.ceil(dt * 120)), h = dt / n;
        for (let i = 0; i < n; i++) { b.vx += (-w * w * b.x - 2 * GIVE.dies * w * b.vx) * h; b.vz += (-w * w * b.z - 2 * GIVE.dies * w * b.vz) * h; b.x += b.vx * h; b.z += b.vz * h; }
        if (Math.hypot(b.x, b.z) < 0.004 && Math.hypot(b.vx, b.vz) < 0.05) { this.bent.splice(k, 1); continue; }
      }
    }
    this.bent.forEach((b, i) => {
      if (b.t.core) { givingAt.a[i].set(b.at[0] - ox, b.at[1] - oy, b.at[2] - oz, -1.1); givingAt.b[i].set(b.x, b.z, b.t.x - ox, b.t.z - oz); }
      else { givingAt.a[i].set(b.t.x - ox, b.y - oy, b.t.z - oz, b.reach); givingAt.b[i].set(b.x, b.z, b.t.tall, 0); }
    });
    givingCount.value = this.bent.length;
    if (by) givingThrough.value.set(by.x - ox, by.y - oy, by.z - oz, Math.min(1, speed / 3)); else givingThrough.value.w = 0;
    return fresh;
  }
}
