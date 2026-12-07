/**
 * A ghost of the best run (the roadmap's "Competition without a server: a ghost of your own best run"): where the skier was, five
 * times a second, down the run whose time is the best kept for its piste, kept in the browser with that time; and shown the next
 * time the piste is ridden from its top, a pale figure on the snow where the best run was at the same moment, to be raced.
 *
 * Kept as plain numbers, three to a moment (a place on the land, by the land's own measure, so that it holds wherever the land is
 * set in the scene), written as text for the browser's store: some twenty kilobytes for a run of four minutes. A run longer than
 * `GHOST.most` moments (ten minutes: one that went under the mountain and stayed) keeps none.
 */
import { CapsuleGeometry, BoxGeometry, Group, Mesh, MeshBasicMaterial, Vector3 } from 'three';

/** How often a moment is kept (seconds), the most kept, and how pale the figure is. */
export const GHOST = { every: 0.2, most: 3000, pale: 0.38 };

/** A run's moments as text, and back: nothing, where the text is not one. */
export const ghostText = (at: number[]): string => {
  const b = new Uint8Array(new Float32Array(at).buffer);
  let s = '';
  for (let i = 0; i < b.length; i += 0x2000) s += String.fromCharCode(...b.subarray(i, i + 0x2000));
  return btoa(s);
};
export const ghostOf = (text: string | null): number[] | null => {
  if (!text) return null;
  try {
    const s = atob(text), b = new Uint8Array(s.length);
    for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i);
    const at = Array.from(new Float32Array(b.buffer, 0, Math.floor(b.length / 12) * 3));
    return at.length >= 6 && at.every(Number.isFinite) ? at : null;
  } catch { return null; }
};

export class Ghost {
  readonly group = new Group();
  /** The run being ridden, as it goes: a moment each `GHOST.every` seconds of the ride. */
  private rec: number[] = [];
  /** The best run, shown. */
  private best: number[] | null = null;

  constructor() {
    this.group.name = 'ghost';
    // A figure of no one: a body and a pair of skis, pale and seen through, lit by nothing.
    const paint = new MeshBasicMaterial({ color: 0xcfe6ff, transparent: true, opacity: GHOST.pale, depthWrite: false });
    const body = new Mesh(new CapsuleGeometry(0.26, 0.95, 4, 10), paint);
    body.position.y = 0.95;
    const skis = [-0.16, 0.16].map((x) => { const m = new Mesh(new BoxGeometry(0.09, 0.03, 1.7), paint); m.position.set(x, 0.03, 0.1); return m; });
    this.group.add(body, ...skis);
    this.group.visible = false;
  }

  /** A run begun: nothing kept of it yet, and `best` (if any) the one to be shown. */
  begin(best: number[] | null): void { this.rec = []; this.best = best; this.group.visible = false; }

  /** The ride `t` seconds in, at `p` on the land: kept, if it is time for another moment. */
  keep(t: number, p: Vector3): void {
    const n = this.rec.length / 3;
    if (n > GHOST.most || t < n * GHOST.every) return;
    this.rec.push(p.x, p.y, p.z);
  }

  /** The run ridden, as kept: nothing, if it was too short to be one or too long to keep. */
  run(): number[] | null { const n = this.rec.length / 3; return n >= 10 && n <= GHOST.most ? this.rec.slice() : null; }

  /** How many moments are kept of the run being ridden, and of the best shown. */
  get kept(): { now: number; best: number } { return { now: this.rec.length / 3, best: (this.best?.length ?? 0) / 3 }; }

  /**
   * The best run's figure where it was `t` seconds in, the land set at `o` in the scene; not shown (`shown` false; or no best run;
   * or it had reached the foot by then). Where it is, on the land, if it is shown.
   */
  private readonly shownAt = new Vector3();

  show(t: number, o: Vector3, shown: boolean): Vector3 | null {
    const b = this.best, n = b ? b.length / 3 : 0, at = t / GHOST.every, i = Math.floor(at);
    if (!b || !shown || t <= 0 || i >= n - 1) { this.group.visible = false; return null; }
    const u = at - i, x = b[i * 3] + (b[i * 3 + 3] - b[i * 3]) * u, y = b[i * 3 + 1] + (b[i * 3 + 4] - b[i * 3 + 1]) * u, z = b[i * 3 + 2] + (b[i * 3 + 5] - b[i * 3 + 2]) * u;
    this.group.position.set(x + o.x, y + o.y, z + o.z);
    // (Turned the way it went, where it went anywhere.)
    const dx = b[i * 3 + 3] - b[i * 3], dz = b[i * 3 + 5] - b[i * 3 + 2];
    if (dx * dx + dz * dz > 0.01) this.group.rotation.y = Math.atan2(dx, dz);
    this.group.visible = true;
    return this.shownAt.set(x, y, z);
  }
}
