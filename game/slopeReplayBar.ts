/**
 * The replay's controls (asked: "with earhandles that the user can use to trim the playback and export it"): the last minute as a line
 * along the foot of the picture, a handle at each end of what is kept of it to be pulled in, what happened marked on it; played,
 * slowed and gone through; the camera it is seen by; the film made of it; and a problem in it told of. It holds only where the replay
 * is and how it is to be seen: the scene, the films and the reports are the game's (`Shown`).
 */
import type { Size } from './slopeFilm';

export type ReplayCamera = 'cinema' | 'played' | 'behind' | 'beside' | 'free';
export interface Shown {
  film(size: Size['id']): void; stopFilm(): void; report(said: string, how: 'copy' | 'save'): Promise<string>; exit(): void;
  /** The free camera turned by a drag, in points, and brought nearer or further. */
  turn(dx: number, dy: number): void; zoom(by: number): void;
}
const CAMERAS: [ReplayCamera, string, string][] = [['cinema', 'Cinema', '1'], ['played', 'As played', '2'], ['behind', 'Behind', '3'], ['beside', 'Beside', '4'], ['free', 'Free', '5']];
const SPEEDS = [0.25, 0.5, 1, 2];
const clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x));
const clock = (s: number) => `${Math.floor(s / 60)}:${(Math.floor((s % 60) * 10) / 10).toFixed(1).padStart(4, '0')}`;
/** The shortest that can be kept, seconds. */
const LEAST = 0.5;

export class ReplayBar {
  t = 0; a = 0; b = 0; length = 0; speed = 1; playing = true; camera: ReplayCamera = 'cinema';
  open = false; filming = false;
  /** Gone to a moment by hand, not come to by playing: the view is not eased there. */
  jumped = true;
  private readonly el: Record<string, HTMLElement> = {};
  private readonly cams: HTMLButtonElement[] = []; private readonly rates: HTMLButtonElement[] = [];
  private shownAt = -1;

  constructor(private readonly host: HTMLElement, private readonly on: Shown) {
    host.innerHTML = `
      <div class="rp-look" aria-hidden="true"></div>
      <div class="rp-top"><b>Replay</b><span class="rp-hint">Drag to look round · scroll or pinch to come nearer</span><button class="rp-exit" type="button" title="Back to the ride (Esc or L)">Back to the ride</button></div>
      <div class="rp-dock" role="group" aria-label="Replay">
        <div class="rp-line"><span class="rp-now">0:00.0</span>
          <div class="rp-track"><div class="rp-bar"></div><div class="rp-kept"></div><div class="rp-marks"></div>
            <div class="rp-head" role="slider" tabindex="0" aria-label="Where the replay is"></div>
            <div class="rp-ear in" role="slider" tabindex="0" aria-label="Where the cut begins" title="Pull to cut the beginning ([ sets it here)"><i></i></div>
            <div class="rp-ear out" role="slider" tabindex="0" aria-label="Where the cut ends" title="Pull to cut the end (] sets it here)"><i></i></div></div>
          <span class="rp-cut"></span></div>
        <div class="rp-row">
          <div class="rp-seg rp-go"><button class="rp-back" type="button" title="Five seconds back">−5 s</button><button class="rp-play" type="button" title="Play or pause (Space)">Pause</button><button class="rp-on" type="button" title="Five seconds on">+5 s</button></div>
          <div class="rp-seg rp-rates" role="group" aria-label="Speed"></div>
          <div class="rp-seg rp-cams" role="group" aria-label="Camera"></div>
          <div class="rp-seg rp-out"><button class="rp-small" type="button" title="Save what is between the handles as a video: 1280 by 720, 4 Mbit/s, 30 pictures a second">Save 720p</button><button class="rp-large" type="button" title="Save what is between the handles as a video: 1920 by 1080, 20 Mbit/s, 60 pictures a second">Save 1080p</button><button class="rp-tell" type="button" aria-expanded="false" title="Copy where it was and what happened, for the developer: no video">Report a problem</button></div>
        </div>
        <div class="rp-making" hidden role="status"><span></span><div class="rp-fill"><i></i></div><button type="button">Stop</button></div>
        <div class="rp-report" hidden><label for="rpSaid">What went wrong, and where in the picture?</label><textarea id="rpSaid" rows="2" maxlength="2000" placeholder="For example: the horse sank into the snow beside the second kicker"></textarea>
          <div class="rp-row"><div class="rp-seg"><button class="rp-copy" type="button">Copy the report</button><button class="rp-save" type="button">Save as a file</button></div><span class="rp-said" aria-live="polite">Where you were and what happened between the handles, your settings and your device. No video, no name.</span></div></div>
      </div>`;
    const q = (k: string, sel: string) => (this.el[k] = host.querySelector<HTMLElement>(sel)!);
    for (const [k, sel] of Object.entries({ look: '.rp-look', now: '.rp-now', track: '.rp-track', kept: '.rp-kept', marks: '.rp-marks', head: '.rp-head', in: '.rp-ear.in', out: '.rp-ear.out', cut: '.rp-cut', play: '.rp-play', making: '.rp-making', makingSays: '.rp-making span', fill: '.rp-fill i', report: '.rp-report', tell: '.rp-tell', said: '.rp-said', hint: '.rp-hint', text: '#rpSaid' })) q(k, sel);
    const click = (sel: string, f: () => void) => { host.querySelector<HTMLButtonElement>(sel)!.onclick = f; };
    click('.rp-exit', () => this.on.exit());
    click('.rp-back', () => this.go(this.t - 5)); click('.rp-on', () => this.go(this.t + 5)); click('.rp-play', () => this.toggle());
    click('.rp-small', () => this.on.film('720p')); click('.rp-large', () => this.on.film('1080p')); click('.rp-making button', () => this.on.stopFilm());
    click('.rp-tell', () => this.reporting(!!this.el.report.hidden));
    const send = (how: 'copy' | 'save') => async () => { this.el.said.textContent = 'Packing…'; this.el.said.textContent = await this.on.report((this.el.text as HTMLTextAreaElement).value.trim(), how); };
    click('.rp-copy', send('copy')); click('.rp-save', send('save'));
    for (const [c, label, key] of CAMERAS) this.cams.push(this.add('.rp-cams', label, `${label} (${key})`, () => this.see(c)));
    for (const s of SPEEDS) this.rates.push(this.add('.rp-rates', `${s === 0.25 ? '¼' : s === 0.5 ? '½' : s}×`, `At ${s} times its speed`, () => { this.speed = s; this.show(); }));

    // (The line: pressed anywhere, the replay goes there; a handle taken, the cut's end goes with the finger and the picture with it.)
    const at = (e: PointerEvent) => { const r = this.el.track.getBoundingClientRect(); return clamp((e.clientX - r.left) / r.width, 0, 1) * this.length; };
    let held: 'in' | 'out' | 'head' | null = null;
    const pull = (e: PointerEvent) => { if (held === 'in') this.cut(at(e), this.b, 'in'); else if (held === 'out') this.cut(this.a, at(e), 'out'); else if (held) this.go(at(e), true); };
    this.el.track.addEventListener('pointerdown', (e) => {
      if (this.filming) return;
      const x = e.clientX, near = (k: 'in' | 'out') => { const r = this.el[k].getBoundingClientRect(); return Math.abs((r.left + r.right) / 2 - x); }, a = near('in'), b = near('out'), reach = e.pointerType === 'mouse' ? 11 : 22;
      held = Math.min(a, b) <= reach ? (a < b || (a === b && this.a > this.length / 2) ? 'in' : 'out') : 'head';
      this.el.track.setPointerCapture(e.pointerId); pull(e); e.preventDefault();
    });
    this.el.track.addEventListener('pointermove', (e) => { if (held) pull(e); });
    for (const n of ['pointerup', 'pointercancel'] as const) this.el.track.addEventListener(n, () => { held = null; });
    // (The picture: dragged, the free camera turned about the skier; two fingers, nearer and further.)
    const fingers = new Map<number, { x: number; y: number }>();
    this.el.look.addEventListener('pointerdown', (e) => { fingers.set(e.pointerId, { x: e.clientX, y: e.clientY }); this.el.look.setPointerCapture(e.pointerId); });
    this.el.look.addEventListener('pointermove', (e) => {
      const f = fingers.get(e.pointerId);
      if (!f || this.filming) return;
      const other = [...fingers].find(([id]) => id !== e.pointerId)?.[1];
      if (other) this.on.zoom(Math.hypot(f.x - other.x, f.y - other.y) / Math.max(1, Math.hypot(e.clientX - other.x, e.clientY - other.y)));
      else if (Math.abs(e.clientX - f.x) + Math.abs(e.clientY - f.y) > 0) { if (this.camera !== 'free') this.see('free'); this.on.turn(e.clientX - f.x, e.clientY - f.y); }
      f.x = e.clientX; f.y = e.clientY;
    });
    for (const n of ['pointerup', 'pointercancel'] as const) this.el.look.addEventListener(n, (e) => fingers.delete(e.pointerId));
    this.el.look.addEventListener('wheel', (e) => { e.preventDefault(); if (this.filming) return; if (this.camera !== 'free') this.see('free'); this.on.zoom(Math.exp(clamp(e.deltaY, -80, 80) * 0.004)); }, { passive: false });
    // (Every key is the replay's while it is up, seen before the ride sees any.)
    addEventListener('keydown', (e) => { if (!this.open) return; e.stopImmediatePropagation(); this.key(e); }, true);
    addEventListener('keyup', (e) => { if (this.open) e.stopImmediatePropagation(); }, true);
  }
  private add(where: string, label: string, title: string, f: () => void): HTMLButtonElement {
    const b = document.createElement('button');
    b.type = 'button'; b.textContent = label; b.title = title; b.onclick = f;
    this.host.querySelector(where)!.appendChild(b);
    return b;
  }

  begin(length: number, marks: { t: number; what: string }[]): void {
    Object.assign(this, { length, a: 0, b: length, t: Math.max(0, length - 12), speed: 1, playing: true, camera: 'cinema', open: true, filming: false, jumped: true });
    this.el.marks.replaceChildren(...marks.map((m) => { const i = document.createElement('i'); i.style.left = `${(m.t / length) * 100}%`; i.title = `${clock(m.t)} ${m.what}`; return i; }));
    this.host.hidden = false; this.el.making.hidden = true;
    this.reporting(false); this.show();
    this.host.querySelector<HTMLButtonElement>('.rp-play')!.focus({ preventScroll: true });
  }
  end(): void { this.open = false; this.host.hidden = true; }
  /** On by `dt` seconds of the clock, round again from the cut's end. */
  step(dt: number): void {
    if (this.playing) { this.t += dt * this.speed; if (this.t >= this.b || this.t < this.a - 0.01) { this.t = this.a; this.jumped = true; } }
    if (this.t !== this.shownAt) this.place();
  }
  go(t: number, free = false): void { this.t = free ? clamp(t, 0, this.length) : clamp(t, this.a, this.b); if (free && this.playing && (this.t < this.a || this.t > this.b)) this.t = clamp(this.t, this.a, this.b - 0.01); this.jumped = true; this.place(); }
  cut(a: number, b: number, by: 'in' | 'out'): void {
    b = Math.min(b, this.length);
    if (by === 'in') a = clamp(a, 0, b - Math.min(LEAST, this.length)); else b = clamp(b, a + Math.min(LEAST, this.length), this.length);
    this.a = Math.max(0, a); this.b = b;
    // (Stood still at the end pulled, so that what is cut to is seen.)
    this.playing = false; this.t = by === 'in' ? this.a : this.b; this.jumped = true;
    this.show();
  }
  toggle(): void { this.playing = !this.playing; if (this.playing && this.t >= this.b - 0.05) { this.t = this.a; this.jumped = true; } this.show(); }
  see(c: ReplayCamera): void { this.camera = c; this.jumped = true; this.show(); }
  /** How much of the picture's foot the controls cover, in points: what is looked at is kept over it. */
  get covers(): number { return this.open && !this.filming ? this.host.querySelector<HTMLElement>('.rp-dock')!.offsetHeight + 12 : 0; }
  private reporting(on: boolean): void { this.el.report.hidden = !on; this.el.tell.setAttribute('aria-expanded', String(on)); this.el.tell.classList.toggle('on', on); if (on) { this.playing = false; this.show(); this.el.text.focus({ preventScroll: true }); } }
  /** A film being made: how far, and of what; `null`, done. */
  making(says: string | null, k = 0): void {
    this.filming = says !== null;
    this.host.classList.toggle('filming', this.filming);
    this.el.making.hidden = !this.filming;
    if (says !== null) { this.el.makingSays.textContent = says; this.el.fill.style.width = `${(k * 100).toFixed(1)}%`; }
  }
  /** Said in the bar's top corner a while: a film saved, or why not. */
  told(text: string): void { this.el.hint.textContent = text; this.el.hint.classList.add('told'); }

  private key(e: KeyboardEvent): void {
    const typing = e.target instanceof HTMLTextAreaElement;
    if (e.key === 'Escape') { e.preventDefault(); if (this.filming) this.on.stopFilm(); else if (!this.el.report.hidden) { this.reporting(false); this.host.querySelector<HTMLButtonElement>('.rp-play')!.focus({ preventScroll: true }); } else this.on.exit(); return; }
    if (typing || this.filming || e.ctrlKey || e.metaKey || e.altKey) return;
    const ear = e.target === this.el.in ? 'in' : e.target === this.el.out ? 'out' : null, by = e.key === 'ArrowLeft' ? -1 : e.key === 'ArrowRight' ? 1 : 0, k = e.key.toLowerCase();
    if (by) { const d = by * (e.shiftKey ? 1 : ear ? 0.1 : 1 / 30); if (ear === 'in') this.cut(this.a + d, this.b, 'in'); else if (ear) this.cut(this.a, this.b + d, 'out'); else { this.playing = false; this.go(this.t + d); this.show(); } }
    else if (k === ' ') this.toggle();
    else if (k === '[') this.cut(this.t, this.b, 'in');
    else if (k === ']') this.cut(this.a, this.t, 'out');
    else if (k === 'l') this.on.exit();
    else if (CAMERAS[Number(k) - 1]) this.see(CAMERAS[Number(k) - 1][0]);
    else return;
    e.preventDefault();
  }
  private place(): void {
    this.shownAt = this.t;
    const pc = (t: number) => `${(t / Math.max(0.01, this.length)) * 100}%`;
    this.el.now.textContent = clock(this.t); this.el.head.style.left = pc(this.t);
    this.el.head.setAttribute('aria-valuenow', this.t.toFixed(1)); this.el.head.setAttribute('aria-valuemax', this.length.toFixed(1)); this.el.head.setAttribute('aria-valuetext', clock(this.t));
  }
  private show(): void {
    const pc = (t: number) => `${(t / Math.max(0.01, this.length)) * 100}%`;
    this.el.in.style.left = pc(this.a); this.el.out.style.left = pc(this.b);
    this.el.kept.style.left = pc(this.a); this.el.kept.style.width = pc(this.b - this.a);
    for (const [k, v] of [['in', this.a], ['out', this.b]] as const) { this.el[k].setAttribute('aria-valuenow', v.toFixed(1)); this.el[k].setAttribute('aria-valuemax', this.length.toFixed(1)); this.el[k].setAttribute('aria-valuetext', clock(v)); }
    this.el.cut.textContent = `${(this.b - this.a).toFixed(1)} s kept`;
    this.el.play.textContent = this.playing ? 'Pause' : 'Play';
    CAMERAS.forEach(([c], i) => this.cams[i].classList.toggle('on', c === this.camera));
    SPEEDS.forEach((s, i) => this.rates[i].classList.toggle('on', s === this.speed));
    this.place();
  }
}
