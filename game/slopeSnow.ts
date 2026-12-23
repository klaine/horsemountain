/**
 * What a run sounds like (asked, of the roadmap's "skis on snow, wind by speed, landings and the village would do more for feel than
 * any further graphics pass": "do all those autonomically"): the skis' hiss on the snow, louder and higher the faster they go and
 * sharper on an edge, carved, skidded or braked; duller in deep snow, and grating over stone; the wind past the ears, rising with the
 * square of the speed; the hush of a jump, only the wind, and the snow struck at its end, harder the longer the flight was; a fall. And
 * on foot: steps crunching in the snow or knocking on boards and stone, skates on the rink's ice, and a fire where there is a hearth.
 * Made as it is wanted, of noise and tones (no files), as the caves' sound is (`CaveEcho`) and the arms' (`GunSound`), with a context
 * of its own, and woken only from a click, as browsers require.
 */
import { Rng } from '../src/core/rng';

/** What is heard of a skier at a moment: how fast, in the air or fallen, how far the skis are across their way and how hard braked (0 to 1), how deep the snow and how much stone under them (0 to 1), and optional ambient weather gale (0 to 1). */
export interface SnowHeard { speed: number; air: boolean; fallen: boolean; skid: number; brake: number; powder: number; stones: number; gale?: number }

const clamp01 = (v: number) => Math.max(0, Math.min(1, v));

let sharedCtx: AudioContext | null = null;
/** Single shared AudioContext across SnowSound, CaveEcho, and GunSound to avoid concurrent context limits and extra audio threads. */
export function sharedAudioContext(): AudioContext {
  return (sharedCtx ??= new AudioContext());
}

export class SnowSound {
  private ctx: AudioContext | null = null;
  private out: GainNode | null = null;
  private noise: AudioBuffer | null = null;
  private skis: GainNode | null = null;
  private skisBand: BiquadFilterNode | null = null;
  private edge: GainNode | null = null;
  private wind: GainNode | null = null;
  private windLow: BiquadFilterNode | null = null;
  private grate: GainNode | null = null;
  private skates: GainNode | null = null;
  private meter: AnalyserNode | null = null;
  private readonly rng = new Rng('snow sound');
  /** As it was a moment before: in the air and for how long, fallen; and how far walked since the last step was heard. */
  private was = { air: false, airFor: 0, fallen: false, speed: 0 };
  private walked = 0;
  private left = false;

  /** Woken from a click (a browser lets a page make sound only after one). */
  wake(): void {
    try {
      if (!this.ctx) {
        const c = (this.ctx = sharedAudioContext());
        this.out = c.createGain();
        this.out.gain.value = 0.55;
        this.out.connect(c.destination);
        this.meter = c.createAnalyser();
        this.meter.fftSize = 2048;
        this.out.connect(this.meter);
        const len = c.sampleRate * 2, buf = c.createBuffer(1, len, c.sampleRate), d = buf.getChannelData(0);
        for (let i = 0; i < len; i++) d[i] = this.rng.range(-1, 1);
        this.noise = buf;
        /** A length of the noise going round for good, at a pace of its own so that no two layers are the same noise at once. */
        const going = (rate: number) => { const s = c.createBufferSource(); s.buffer = buf; s.loop = true; s.playbackRate.value = rate; s.start(0, this.rng.range(0, 1.9)); return s; };
        const gain = () => { const g = c.createGain(); g.gain.value = 0; return g; };
        // (What goes on all the while, the skis and the wind, brought up together: noise through a narrow band is quiet, and a knock is not.)
        const bed = c.createGain();
        bed.gain.value = 2.6;
        bed.connect(this.out);
        // (The skis: noise with its low end taken off, through a band that climbs with the speed.)
        const high = c.createBiquadFilter();
        high.type = 'highpass'; high.frequency.value = 500;
        this.skisBand = c.createBiquadFilter();
        this.skisBand.type = 'bandpass'; this.skisBand.frequency.value = 1600; this.skisBand.Q.value = 0.55;
        this.skis = gain();
        going(1).connect(high).connect(this.skisBand).connect(this.skis).connect(bed);
        // (An edge set in the snow: a narrower, higher band over it, the scrape of a skid.)
        const sharp = c.createBiquadFilter();
        sharp.type = 'bandpass'; sharp.frequency.value = 4600; sharp.Q.value = 1.1;
        this.edge = gain();
        going(1.31).connect(sharp).connect(this.edge).connect(bed);
        // (The wind: slower noise, low, its top opening as the speed rises, and swaying a little by itself.)
        this.windLow = c.createBiquadFilter();
        this.windLow.type = 'lowpass'; this.windLow.frequency.value = 300; this.windLow.Q.value = 0.9;
        const sway = c.createOscillator(), swayBy = c.createGain();
        sway.frequency.value = 0.21; swayBy.gain.value = 70;
        sway.connect(swayBy).connect(this.windLow.frequency);
        sway.start();
        this.wind = gain();
        going(0.62).connect(this.windLow).connect(this.wind).connect(bed);
        // (Stone under the skis: a narrow band of it, shaken thirty times a second.)
        const grit = c.createBiquadFilter(), shaken = c.createGain(), shake = c.createOscillator(), shakeBy = c.createGain();
        grit.type = 'bandpass'; grit.frequency.value = 950; grit.Q.value = 2.6;
        shaken.gain.value = 0.5; shake.type = 'square'; shake.frequency.value = 31; shakeBy.gain.value = 0.5;
        shake.connect(shakeBy).connect(shaken.gain);
        shake.start();
        this.grate = gain();
        going(0.83).connect(grit).connect(shaken).connect(this.grate).connect(bed);
        // (Skates on the rink: thin and high, a blade on ice.)
        const blade = c.createBiquadFilter();
        blade.type = 'bandpass'; blade.frequency.value = 6200; blade.Q.value = 2.2;
        this.skates = gain();
        going(1.17).connect(blade).connect(this.skates).connect(bed);
      }
      // (Safari's engine has a state of its own, `interrupted`, after a call or a lock: left in it, the game was silent until opened again.)
      if (this.ctx.state !== 'running' && this.ctx.state !== 'closed') void this.ctx.resume();
    } catch { /* (no sound where there is none to be had) */ }
  }

  /** How loud it is at this moment, for looking into it: whether it is going, each layer's gain, and what comes out of it all (its peak, and its level as a root mean square), 1 the loudest a sound can be. */
  levels(): { state: string; skis: number; edge: number; wind: number; grate: number; skates: number; peak: number; rms: number } | null {
    if (!this.ctx || !this.meter) return null;
    const d = new Float32Array(this.meter.fftSize);
    this.meter.getFloatTimeDomainData(d);
    let peak = 0, sum = 0;
    for (const v of d) { peak = Math.max(peak, Math.abs(v)); sum += v * v; }
    const r = (g: GainNode | null) => +(g?.gain.value ?? 0).toFixed(3);
    return { state: this.ctx.state, skis: r(this.skis), edge: r(this.edge), wind: r(this.wind), grate: r(this.grate), skates: r(this.skates), peak: +peak.toFixed(3), rms: +Math.sqrt(sum / d.length).toFixed(4) };
  }

  /** Heard no more, until woken again. */
  hush(): void { try { void this.ctx?.suspend(); } catch { /* (none to hush) */ } }

  /** A burst of the noise through a filter, risen in `rise` seconds and gone in `gone`. */
  private burst(kind: BiquadFilterType, from: number, to: number, loud: number, rise: number, gone: number, rate = 1): void {
    const c = this.ctx!, at = c.currentTime + 0.005, src = c.createBufferSource(), f = c.createBiquadFilter(), g = c.createGain();
    src.buffer = this.noise; src.loop = true; src.playbackRate.value = rate;
    f.type = kind; f.frequency.setValueAtTime(from, at); f.frequency.exponentialRampToValueAtTime(to, at + gone);
    g.gain.setValueAtTime(0.0001, at); g.gain.exponentialRampToValueAtTime(Math.max(0.0002, loud), at + rise); g.gain.exponentialRampToValueAtTime(0.0001, at + gone);
    src.connect(f).connect(g).connect(this.out!);
    src.onended = () => { src.disconnect(); f.disconnect(); g.disconnect(); };
    src.start(at, this.rng.range(0, 1.5)); src.stop(at + gone + 0.05);
  }
  /** A low knock: a tone falling from `from` to `to` hertz. */
  private knock(from: number, to: number, loud: number, gone: number): void {
    const c = this.ctx!, at = c.currentTime + 0.005, o = c.createOscillator(), g = c.createGain();
    o.type = 'sine'; o.frequency.setValueAtTime(from, at); o.frequency.exponentialRampToValueAtTime(to, at + gone);
    g.gain.setValueAtTime(0.0001, at); g.gain.exponentialRampToValueAtTime(Math.max(0.0002, loud), at + 0.006); g.gain.exponentialRampToValueAtTime(0.0001, at + gone);
    o.connect(g).connect(this.out!);
    o.onended = () => { o.disconnect(); g.disconnect(); };
    o.start(at); o.stop(at + gone + 0.05);
  }

  /**
   * A moment of a run, ridden or watched: what is heard of the skier as it is (`null`, nothing: on foot, carried off, the run held).
   * A jump's beginning and end, and a fall, are heard as they come, from one moment to the next; not across a moment that did not
   * pass (`dt` nothing: the demo dragged along its timeline, the ride paused).
   */
  step(dt: number, s: SnowHeard | null): void {
    const c = this.ctx;
    if (!c || c.state !== 'running' || !this.skis || !this.edge || !this.wind || !this.grate || !this.skisBand || !this.windLow) return;
    const t = c.currentTime, w = this.was;
    if (!s || dt <= 0) {
      for (const g of [this.skis, this.edge, this.wind, this.grate]) g.gain.setTargetAtTime(0, t, 0.12);
      if (!s) { w.air = false; w.fallen = false; w.airFor = 0; }
      return;
    }
    const k = clamp01(s.speed / 28), onSnow = !s.air && !s.fallen, bite = clamp01(s.skid * 1.6 + s.brake * 0.9), p = clamp01(s.powder);
    this.skis.gain.setTargetAtTime(onSnow ? (0.02 + 0.2 * k ** 0.8) * (0.5 + 0.5 * bite) * (1 - 0.45 * p) : 0, t, 0.05);
    this.skisBand.frequency.setTargetAtTime((1500 + 2600 * k) * (1 - p) + (700 + 600 * k) * p, t, 0.08);
    this.edge.gain.setTargetAtTime(onSnow ? 0.26 * bite * Math.sqrt(k) * (1 - 0.6 * p) : 0, t, 0.04);
    this.grate.gain.setTargetAtTime(onSnow ? 0.5 * clamp01(s.stones) * Math.sqrt(k) : 0, t, 0.04);
    // (A fallen skier hears the wind of how fast it slides, plus any active storm gale.)
    const gale = clamp01(s.gale ?? 0);
    this.wind.gain.setTargetAtTime((0.015 + 0.3 * k * k + 0.16 * gale) * (s.air ? 1.2 : 1), t, 0.15);
    this.windLow.frequency.setTargetAtTime(260 + 950 * k + 260 * gale, t, 0.2);
    // (Off the lip: the skis let go of the snow.)
    if (s.air && !w.air && !s.fallen) this.burst('bandpass', 600, 1500, 0.1 * Math.sqrt(k), 0.03, 0.2);
    // (Down again: the snow struck, and thrown up; harder the longer it was flown.)
    if (!s.air && w.air && !s.fallen) {
      const hard = clamp01(w.airFor / 2.4);
      this.knock(125, 46, 0.3 + 0.5 * hard, 0.16 + 0.1 * hard);
      this.burst('highpass', 1500, 2600, 0.14 + 0.3 * hard, 0.008, 0.28 + 0.2 * hard);
    }
    // (A fall: the body on the snow, and the slide and tumble after it.)
    if (s.fallen && !w.fallen) {
      this.knock(95, 34, 0.75, 0.32);
      this.burst('lowpass', 1400, 320, 0.34, 0.02, 1.1, 0.7);
    }
    w.airFor = s.air ? w.airFor + dt : 0;
    w.air = s.air; w.fallen = s.fallen; w.speed = s.speed;
  }

  /**
   * A moment on foot: how fast, and on what, snow, the boards and stone of a floor, or the rink's ice, slid on. A step is heard every
   * stride; on the ice, the blades. Nothing while not on foot (`null`).
   */
  tread(dt: number, on: { speed: number; under: 'snow' | 'floor' | 'ice' } | null): void {
    const c = this.ctx;
    if (!c || c.state !== 'running' || !this.skates) return;
    const t = c.currentTime;
    this.skates.gain.setTargetAtTime(on && dt > 0 && on.under === 'ice' ? 0.07 * clamp01(on.speed / 6) : 0, t, 0.08);
    if (!on || dt <= 0 || on.under === 'ice' || on.speed < 0.4) return;
    this.walked += on.speed * dt;
    if (this.walked < 0.8) return;
    this.walked = 0;
    this.left = !this.left;
    const pitch = this.left ? 1 : 0.9;
    // (Snow: a short crunch, pressed and let go. A floor: a boot's knock, with a little of the boards in it.)
    if (on.under === 'snow') { this.burst('bandpass', 1300 * pitch, 700 * pitch, 0.09, 0.012, 0.11, 0.8); this.burst('highpass', 3200, 2400, 0.03, 0.03, 0.09); }
    else { this.knock(190 * pitch, 120 * pitch, 0.14, 0.07); this.burst('bandpass', 900, 600, 0.03, 0.004, 0.05); }
  }

  /** A fire heard, `near` it (0 not at all, 1 beside it): its crackle, a pop now and then. */
  hearth(dt: number, near: number): void {
    const c = this.ctx;
    if (!c || c.state !== 'running' || near <= 0.02 || dt <= 0) return;
    if (this.rng.chance(Math.min(1, dt * 7 * near))) this.burst('highpass', this.rng.range(1800, 4200), 1500, this.rng.range(0.02, 0.1) * near, 0.002, this.rng.range(0.02, 0.07));
    if (this.rng.chance(Math.min(1, dt * 0.6 * near))) this.knock(this.rng.range(240, 420), 160, 0.07 * near, 0.05);
  }
}
