/**
 * The helicopter (asked: "also add a helicopter the player can use to fly around the world (and drop to ski from)"): a mountain rescue
 * machine, made here in code: red over white, its cabin all windows ahead, its boom and tail with their small rotor, its great rotor
 * turning over it, its skids under it. A skier stands on the step along its left skid, by its open door; a horse, which no cabin takes,
 * on a deck slung under it by four lines. The page flies it (`slope.ts`); here it is shown, and heard.
 *
 * Its own frame faces +z, its nought where the skier stands level with the snow as it is down: the skids' soles, or the deck's.
 */
import { BoxGeometry, BufferAttribute, BufferGeometry, CircleGeometry, CylinderGeometry, Group, LineBasicMaterial, LineSegments, Mesh, MeshBasicMaterial, MeshStandardMaterial, Quaternion, SphereGeometry, Vector3 } from 'three';
import { sharedAudioContext } from './slopeSnow';

/** Where the skier stands: a person on the step by its door, or a horse on the deck; and how high the deck hangs under the skids. */
export const HELI = { step: new Vector3(1.42, 0.46, 0.55), deck: new Vector3(0, 0.16, 0), sling: 5.2 };

export class Helicopter {
  readonly group = new Group();
  private readonly craft = new Group();
  private readonly rotor = new Group();
  private readonly tail = new Group();
  private readonly deck = new Group();
  private readonly blur: MeshBasicMaterial;
  private spin = 0;
  private slung = false;

  constructor() {
    const red = new MeshStandardMaterial({ color: 0xc4261c, roughness: 0.42, metalness: 0.1 });
    const white = new MeshStandardMaterial({ color: 0xf1f0ec, roughness: 0.45, metalness: 0.1 });
    const glass = new MeshStandardMaterial({ color: 0x18242f, roughness: 0.08, metalness: 0.5 });
    const dark = new MeshStandardMaterial({ color: 0x24262a, roughness: 0.75 });
    const steel = new MeshStandardMaterial({ color: 0x8f959c, roughness: 0.4, metalness: 0.7 });
    const wood = new MeshStandardMaterial({ color: 0x8a6a45, roughness: 0.85 });
    const part = (g: BufferGeometry, m: MeshStandardMaterial, x = 0, y = 0, z = 0) => { const mesh = new Mesh(g, m); mesh.position.set(x, y, z); mesh.castShadow = true; return mesh; };
    const round = (rx: number, ry: number, rz: number) => new SphereGeometry(1, 22, 14).scale(rx, ry, rz);
    // The cabin, and the glass of its nose; the engine's housing over it; the boom back to the tail.
    const cabin = part(round(1.06, 1.05, 2.15), red, 0, 1.72, 0.2), belly = part(round(1.0, 0.72, 1.9), white, 0, 1.32, 0.15);
    const nose = part(round(0.96, 0.78, 1.2), glass, 0, 1.88, 1.26);
    const doors = [-1, 1].map((s) => part(new BoxGeometry(0.05, 0.72, 0.95), glass, 1.0 * s, 1.92, 0.15));
    const engine = part(round(0.62, 0.42, 1.3), white, 0, 2.72, -0.35), mast = part(new CylinderGeometry(0.09, 0.12, 0.6, 10), steel, 0, 3.1, 0);
    const boom = part(new CylinderGeometry(0.42, 0.15, 4.6, 12).rotateX(-Math.PI / 2), red, 0, 2.02, -3.9), band = part(new CylinderGeometry(0.262, 0.236, 0.4, 12).rotateX(-Math.PI / 2), white, 0, 2.02, -4.8);
    const fin = part(new BoxGeometry(0.1, 1.5, 0.75), white, 0, 2.6, -6.15), plane = part(new BoxGeometry(1.9, 0.07, 0.5), red, 0, 2.1, -5.4);
    fin.rotation.x = -0.35;
    // The skids, their legs, and the step along the left one.
    const skids = [-1, 1].flatMap((s) => {
      const legs = [-0.75, 0.95].map((z) => { const l = part(new CylinderGeometry(0.045, 0.045, 1.0, 8), steel, 0.98 * s, 0.52, z); l.rotation.z = 0.42 * s; return l; });
      const toe = part(new CylinderGeometry(0.05, 0.05, 0.5, 8).rotateX(Math.PI / 2), steel, 1.18 * s, 0.16, 1.95);
      toe.rotation.x = -0.5;
      return [part(new CylinderGeometry(0.05, 0.05, 3.3, 8).rotateX(Math.PI / 2), steel, 1.18 * s, 0.05, 0.1), toe, ...legs];
    });
    const step = part(new BoxGeometry(0.52, 0.05, 1.9), dark, HELI.step.x, HELI.step.y - 0.03, HELI.step.z);
    // The great rotor: four blades, and the disc they blur into; the tail's, on its side.
    const blades = [0, 1, 2, 3].map((k) => { const b = part(new BoxGeometry(0.24, 0.035, 5.1).translate(0, 0, 2.75), dark); b.rotation.y = (k * Math.PI) / 2; return b; });
    this.blur = new MeshBasicMaterial({ color: 0x1c1f24, transparent: true, opacity: 0.12, depthWrite: false, side: 2 });
    this.rotor.add(part(new CylinderGeometry(0.22, 0.22, 0.16, 12), steel), ...blades);
    this.rotor.position.set(0, 3.42, 0);
    const disc = new Mesh(new CircleGeometry(5.3, 48).rotateX(-Math.PI / 2), this.blur);
    disc.position.set(0, 3.43, 0);
    for (const k of [0, 1]) { const b = part(new BoxGeometry(0.03, 1.5, 0.13), dark); b.rotation.x = (k * Math.PI) / 2; this.tail.add(b); }
    this.tail.position.set(-0.16, 2.72, -6.2);
    this.craft.add(cabin, belly, nose, ...doors, engine, mast, boom, band, fin, plane, ...skids, step, this.rotor, disc, this.tail);
    // The deck for a horse, and its lines up to the skids.
    const y = HELI.deck.y, ends = [-1, 1].flatMap((x) => [-1, 1].map((z) => [x, z] as const)), lines = new Float32Array(ends.flatMap(([x, z]) => [0.95 * x, y, 1.75 * z, 1.1 * x, HELI.sling, 0.9 * z]));
    const rope = new BufferGeometry();
    rope.setAttribute('position', new BufferAttribute(lines, 3));
    this.deck.add(part(new BoxGeometry(2.1, 0.12, 3.8), wood, 0, y - 0.06, 0), ...[-1, 1].map((s) => part(new BoxGeometry(0.1, 0.14, 3.8), steel, 1.05 * s, y, 0)), new LineSegments(rope, new LineBasicMaterial({ color: 0x25272b })));
    this.group.add(this.craft, this.deck);
    this.group.visible = false;
    this.group.name = 'helicopter';
  }

  /** At a place, turned so; `slung`, with the deck under it. */
  place(at: Vector3, turn: Quaternion, slung: boolean) {
    this.group.visible = true;
    this.slung = slung;
    this.deck.visible = slung;
    this.craft.position.y = slung ? HELI.sling : 0;
    this.group.position.copy(at); this.group.quaternion.copy(turn);
    this.group.updateMatrixWorld(true);
  }
  /** Where the skier stands on it, in the world. */
  stand(out = new Vector3()) { return this.group.localToWorld(out.copy(this.slung ? HELI.deck : HELI.step)); }
  step(dt: number) {
    if (!this.group.visible) return;
    this.spin = (this.spin + dt * 34) % (2 * Math.PI);
    this.rotor.rotation.y = this.spin; this.tail.rotation.x = -this.spin * 3;
  }
  hide() { this.group.visible = false; }

  private heard: { out: GainNode; beat: OscillatorNode; whine: OscillatorNode; low: BiquadFilterNode; c: AudioContext } | null = null;
  /** Heard so loud (0 to 1), working so hard: its blades' beat over a low roar, and its turbine's whine. None, and it is let go of. */
  hear(loud: number, work: number) {
    try {
      if (!this.heard) {
        if (loud <= 0) return;
        const c = sharedAudioContext(), out = c.createGain(), len = c.sampleRate, buf = c.createBuffer(1, len, len), d = buf.getChannelData(0);
        // (A roar with nothing chosen by the game's own chances in it: a plain shuffle of numbers, the same each time.)
        for (let i = 0, a = 1; i < len; i++) { a = (a * 48271) % 2147483647; d[i] = (a / 2147483647) * 2 - 1; }
        const roar = c.createBufferSource(), low = c.createBiquadFilter(), chop = c.createGain(), beat = c.createOscillator(), depth = c.createGain(), whine = c.createOscillator(), thin = c.createGain();
        roar.buffer = buf; roar.loop = true; low.type = 'lowpass'; low.frequency.value = 260;
        chop.gain.value = 0.5; beat.type = 'sine'; beat.frequency.value = 13; depth.gain.value = 0.5;
        whine.type = 'triangle'; whine.frequency.value = 940; thin.gain.value = 0.012;
        out.gain.value = 0;
        roar.connect(low).connect(chop).connect(out); beat.connect(depth).connect(chop.gain); whine.connect(thin).connect(out); out.connect(c.destination);
        roar.start(); beat.start(); whine.start();
        this.heard = { out, beat, whine, low, c };
      }
      const { out, beat, whine, low, c } = this.heard, t = c.currentTime;
      out.gain.setTargetAtTime(0.5 * loud, t, 0.12); beat.frequency.setTargetAtTime(12.5 + 2.5 * work, t, 0.3); whine.frequency.setTargetAtTime(900 + 160 * work, t, 0.4); low.frequency.setTargetAtTime(230 + 160 * work, t, 0.3);
    } catch { /* (No sound to be had: flown without.) */ }
  }
}
