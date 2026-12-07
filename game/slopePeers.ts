/**
 * Riding together (asked: "figure out how to make peer to peer multiplayer possible for this with still hosting on github pages").
 *
 * GitHub Pages serves files and nothing else: no program of ours runs there, so nothing there can pass one browser's word on to
 * another. Two browsers can talk straight to one another all the same (WebRTC, a data channel between them), once each has been told
 * how the other is reached: some hundreds of characters each way, an offer and an answer to it. Here the riders carry those
 * themselves, by whatever they already talk through: the one who invites is given a link to send, and the one who opens it a code to
 * send back. Nothing of ours stands between them, then or afterwards. (What each browser asks, to learn how it is reached from
 * outside its own network, is a public STUN server, `PEERS.stun`: it is told nothing but that it was asked. `?stun=0` asks none, and
 * then only riders on one network find each other. Two riders both behind the strictest kind of router cannot be joined this way at
 * all: that wants a relay, which is a server.)
 *
 * More than two ride as a star: the one who invited is its middle, with a link of its own to each of the others, and passes on to
 * each what the others send, so that a rider who joins makes one exchange, with the host, and not one with everyone.
 *
 * What is sent is where a rider is, ten times a second (which land and piste, a point on the land by the land's own measure, how
 * far into the run), and what happens: a rider come or gone, a run come down and its time, and the host's word to begin a piste
 * together. Each rider's mountain is its own: its foes, its weather and what it finds are not the others'. The others are seen on
 * it, a figure each in a colour of its own with its name over it, where they are on theirs.
 */
import { BoxGeometry, CanvasTexture, CapsuleGeometry, Group, LinearFilter, Mesh, MeshBasicMaterial, PlaneGeometry, type Quaternion, SRGBColorSpace, type Vector3 } from 'three';

/**
 * How many may join a host; how often a rider says where it is (seconds); how far behind the word the figures are shown, so that
 * there is always a later place to move toward (seconds); after how long with no word a figure is taken away; and whom a browser
 * asks how it is reached.
 */
export const PEERS = { most: 3, every: 0.1, late: 0.15, gone: 6, stun: ['stun:stun.cloudflare.com:3478', 'stun:stun.l.google.com:19302'] };

/** Where a rider is, as it is sent: the land and the piste, the point on the land, how far into the run (`s`, seconds), and whether it is riding (0), on foot (1) or its run is over (2). */
export interface PeerAt { k: string; p: string; x: number; y: number; z: number; s: number; m: 0 | 1 | 2 }

/** Another rider: who, and the last two places heard of it with when each was heard (the page's clock, milliseconds). */
export interface Rider { id: number; name: string; at: PeerAt | null; was: PeerAt | null; got: number; gotWas: number }

/** What happens among the riders, told to the game. */
export type PeerEvent =
  | { kind: 'joined' | 'left'; name: string }
  | { kind: 'alone' }
  | { kind: 'failed' }
  | { kind: 'go'; land: string; piste: string; name: string }
  | { kind: 'done'; name: string; piste: string; time: number };

type Word =
  | { t: 'hi'; name: string; you?: number }
  | { t: 'who'; riders: { id: number; name: string }[] }
  | ({ t: 's'; id?: number } & PeerAt)
  | { t: 'go'; land: string; piste: string; id?: number }
  | { t: 'done'; piste: string; time: number; id?: number };

// ------------------------------------------------------------------------------------------- the offer and the answer, as text

const toText = (b: Uint8Array) => { let s = ''; for (let i = 0; i < b.length; i += 0x2000) s += String.fromCharCode(...b.subarray(i, i + 0x2000)); return btoa(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, ''); };
const fromText = (s: string) => { const t = atob(s.replace(/-/g, '+').replace(/_/g, '/')), b = new Uint8Array(t.length); for (let i = 0; i < t.length; i++) b[i] = t.charCodeAt(i); return b; };
const through = async (b: Uint8Array, s: CompressionStream | DecompressionStream) => new Uint8Array(await new Response(new Blob([b as BlobPart]).stream().pipeThrough(s as unknown as ReadableWritablePair<Uint8Array, Uint8Array>)).arrayBuffer());

/** How a browser is reached (its SDP), pressed small and written in letters that pass in a link: `z` pressed, `p` plain where a browser cannot press. */
const pack = async (sdp: string): Promise<string> => {
  const b = new TextEncoder().encode(sdp);
  if (typeof CompressionStream === 'undefined') return `p${toText(b)}`;
  return `z${toText(await through(b, new CompressionStream('deflate-raw')))}`;
};
const unpack = async (text: string): Promise<string> => {
  const b = fromText(text.slice(1));
  return new TextDecoder().decode(text[0] === 'z' ? await through(b, new DecompressionStream('deflate-raw')) : b);
};

/** All the ways a browser has found to be reached, waited for: a few seconds at the most, and what there is by then. */
const gathered = (pc: RTCPeerConnection) => new Promise<void>((done) => {
  if (pc.iceGatheringState === 'complete') { done(); return; }
  const end = () => { pc.removeEventListener('icegatheringstatechange', heard); clearTimeout(late); done(); };
  const heard = () => { if (pc.iceGatheringState === 'complete') end(); };
  const late = setTimeout(end, 4000);
  pc.addEventListener('icegatheringstatechange', heard);
});

/** A code as it was pasted: what is about it trimmed off, and a whole link taken for the code at its end. */
export const codeIn = (pasted: string): string => { const s = pasted.trim(), at = s.lastIndexOf('with='); return (at >= 0 ? s.slice(at + 5) : s).replace(/[^\w.-]/g, ''); };

// ------------------------------------------------------------------------------------------------------------------- the riders

interface Link { id: number; pc: RTCPeerConnection; ch: RTCDataChannel | null; name: string; open: boolean }

const finite = (v: unknown): number => (typeof v === 'number' && Number.isFinite(v) ? v : 0);

export class Peers {
  /** Not riding with anyone; the middle of the star; or one of its points. */
  role: 'none' | 'host' | 'guest' = 'none';
  /** The others, by their number (the host's is 0). */
  readonly riders = new Map<number, Rider>();
  /** Told as the riders change, and as something happens among them. */
  onChange: () => void = () => {};
  onEvent: (e: PeerEvent) => void = () => {};
  /** This rider's own number among them. */
  me = 0;
  private links = new Map<number, Link>();
  /** Invitations made and not yet answered, by their slot. */
  private asked = new Map<string, Link>();
  private nextId = 1;
  private sent = 0;
  private gen = 0;
  private pendingInvites = 0;

  constructor(public name: string, private readonly stun: string[] = PEERS.stun) {}

  /** Whether anyone is linked. */
  get linked(): boolean {
    for (const l of this.links.values()) if (l.open) return true;
    return false;
  }
  /** How many invitations wait for their answer. */
  get waiting(): number { return this.asked.size; }

  private pc(): RTCPeerConnection { return new RTCPeerConnection({ iceServers: this.stun.length ? [{ urls: this.stun }] : [] }); }

  /**
   * An invitation (the host's): a link to it made ready, and the code that says how it is reached, for a rider to open. One for each
   * rider invited; its answer comes back by `admit`.
   */
  async invite(): Promise<string> {
    if (this.role === 'guest') throw new Error('You joined someone else: leave them to invite riders of your own');
    if (this.links.size + this.pendingInvites >= PEERS.most) throw new Error(`No more than ${PEERS.most} others`);
    // (An invitation never answered does not stand in a new one's way: the oldest of them is let go of.)
    while (this.links.size + this.asked.size + this.pendingInvites >= PEERS.most && this.asked.size > 0) {
      const [slot, old] = [...this.asked][0];
      this.asked.delete(slot);
      try { old.pc.close(); } catch { /* (closed already) */ }
    }
    const gen = this.gen, wasRole = this.role;
    this.role = 'host'; this.me = 0; this.pendingInvites++;
    const pc = this.pc(), link: Link = { id: this.nextId++, pc, ch: null, name: '', open: false };
    try {
      this.wire(link, pc.createDataChannel('ride'));
      await pc.setLocalDescription(await pc.createOffer());
      await gathered(pc);
      if (gen !== this.gen) { try { pc.close(); } catch { /* (closed already) */ } throw new Error('Left before the invitation was ready'); }
      const sdp = await pack(pc.localDescription!.sdp);
      if (gen !== this.gen) { try { pc.close(); } catch { /* (closed already) */ } throw new Error('Left before the invitation was ready'); }
      const slot = Math.random().toString(36).slice(2, 6).padEnd(4, '0');
      this.asked.set(slot, link);
      this.onChange();
      return `i${slot}${sdp}`;
    } catch (e) {
      try { pc.close(); } catch { /* (closed already) */ }
      if (gen === this.gen && !this.links.size && !this.asked.size && this.pendingInvites <= 1) { this.role = wasRole === 'host' ? 'host' : 'none'; this.onChange(); }
      throw e;
    } finally {
      this.pendingInvites = Math.max(0, this.pendingInvites - 1);
    }
  }

  /** The answer to an invitation, sent back by the rider who opened it: the link made. */
  async admit(code: string): Promise<void> {
    if (code[0] !== 'a') throw new Error(code[0] === 'i' ? 'That is an invitation, not the answer to one' : 'That is not an answer code');
    const slot = code.slice(1, 5), link = this.asked.get(slot);
    if (!link) throw new Error('That answers no invitation made here (one made before the page was opened again is gone)');
    await link.pc.setRemoteDescription({ type: 'answer', sdp: await unpack(code.slice(5)) });
    this.asked.delete(slot);
    this.links.set(link.id, link);
    this.onChange();
  }

  /** An invitation opened (a guest's): the link made ready from this end, and the code to send back to the one who invited. */
  async join(code: string): Promise<string> {
    if (code[0] !== 'i') throw new Error(code[0] === 'a' ? 'That is an answer, not an invitation' : 'That is not an invitation');
    if (this.role === 'host' && (this.links.size || this.asked.size)) throw new Error('You have invited riders of your own: leave them to join someone else');
    this.leave();
    const gen = this.gen;
    this.role = 'guest';
    const pc = this.pc(), link: Link = { id: 0, pc, ch: null, name: '', open: false };
    try {
      pc.addEventListener('datachannel', (e) => this.wire(link, e.channel));
      this.watch(link);
      await pc.setRemoteDescription({ type: 'offer', sdp: await unpack(code.slice(5)) });
      if (gen !== this.gen) { try { pc.close(); } catch { /* (closed already) */ } throw new Error('Left before joining'); }
      await pc.setLocalDescription(await pc.createAnswer());
      await gathered(pc);
      if (gen !== this.gen) { try { pc.close(); } catch { /* (closed already) */ } throw new Error('Left before joining'); }
      const sdp = await pack(pc.localDescription!.sdp);
      if (gen !== this.gen) { try { pc.close(); } catch { /* (closed already) */ } throw new Error('Left before joining'); }
      this.links.set(0, link);
      this.onChange();
      return `a${code.slice(1, 5)}${sdp}`;
    } catch (e) {
      try { pc.close(); } catch { /* (closed already) */ }
      if (gen === this.gen && !this.links.size) { this.role = 'none'; this.onChange(); }
      throw e;
    }
  }

  /** A link's channel: what comes down it heard, and its opening and closing. */
  private wire(link: Link, ch: RTCDataChannel): void {
    link.ch = ch;
    ch.addEventListener('open', () => {
      link.open = true;
      // (The host says who the rider is among them; the rider says its name back.)
      this.to(link, this.role === 'host' ? { t: 'hi', name: this.name, you: link.id } : { t: 'hi', name: this.name });
    });
    ch.addEventListener('message', (e) => { try { this.heard(link, JSON.parse(String(e.data)) as Word); } catch { /* (not a word of ours: let be) */ } });
    ch.addEventListener('close', () => this.lost(link));
    if (this.role === 'host') this.watch(link);
  }
  private watch(link: Link): void {
    link.pc.addEventListener('connectionstatechange', () => { if (link.pc.connectionState === 'failed' || link.pc.connectionState === 'closed') this.lost(link); });
  }

  private to(link: Link, w: Word): void { if (link.ch?.readyState === 'open') link.ch.send(JSON.stringify(w)); }
  private all(w: Word, but?: Link): void { for (const l of this.links.values()) if (l !== but && l.open) this.to(l, w); }
  private roster(): void { this.all({ t: 'who', riders: [{ id: 0, name: this.name }, ...[...this.links.values()].filter((l) => l.open && l.name).map((l) => ({ id: l.id, name: l.name }))] }); }
  private rider(id: number, name: string): Rider {
    let r = this.riders.get(id);
    if (!r) { r = { id, name, at: null, was: null, got: 0, gotWas: 0 }; this.riders.set(id, r); }
    if (name) r.name = name;
    return r;
  }

  private heard(link: Link, w: Word): void {
    const host = this.role === 'host';
    if (w.t === 'hi') {
      // (Said as a link opens, and again by a rider who changes its name.)
      const first = !link.name;
      link.name = String(w.name).slice(0, 24) || 'A rider';
      if (!host && typeof w.you === 'number') this.me = w.you;
      this.rider(link.id, link.name);
      if (first) this.onEvent({ kind: 'joined', name: link.name });
      if (host) this.roster();
      this.onChange();
      return;
    }
    if (w.t === 'who' && !host) {
      // (Who rides, as the host has it: those not yet known taken up, those no longer named let go of.)
      const named = new Set<number>();
      for (const r of w.riders) { if (r.id === this.me) continue; named.add(r.id); if (!this.riders.has(r.id) && r.id !== 0) this.onEvent({ kind: 'joined', name: r.name }); this.rider(r.id, String(r.name).slice(0, 24)); }
      for (const [id, r] of this.riders) if (!named.has(id)) { this.riders.delete(id); this.onEvent({ kind: 'left', name: r.name }); }
      this.onChange();
      return;
    }
    // (Whose word it is: the link's own rider's, to the host; to a guest, whose the host says it is.)
    const id = host ? link.id : typeof (w as { id?: number }).id === 'number' ? (w as { id: number }).id : 0;
    if (id === this.me && !host) return;
    // (To begin together is the host's word alone: a guest's is not heard, nor passed on.)
    if (w.t === 'go' && (host || id !== 0)) return;
    if (host) this.all({ ...w, id } as Word, link);
    const r = this.riders.get(id);
    if (!r) return;
    if (w.t === 's') { r.was = r.at; r.gotWas = r.got; r.at = { k: String(w.k).slice(0, 24), p: String(w.p).slice(0, 24), x: finite(w.x), y: finite(w.y), z: finite(w.z), s: finite(w.s), m: w.m === 1 || w.m === 2 ? w.m : 0 }; r.got = performance.now(); return; }
    if (w.t === 'go') this.onEvent({ kind: 'go', land: String(w.land).slice(0, 24), piste: String(w.piste).slice(0, 24), name: r.name });
    if (w.t === 'done' && finite(w.time) > 0) this.onEvent({ kind: 'done', name: r.name, piste: String(w.piste).slice(0, 24), time: finite(w.time) });
  }

  private lost(link: Link): void {
    if (this.links.get(link.id) !== link) return;
    this.links.delete(link.id);
    try { link.pc.close(); } catch { /* (closed already) */ }
    // (Never opened: the two browsers found no way to each other.)
    if (!link.open) this.onEvent({ kind: 'failed' });
    if (this.role === 'host') {
      const r = this.riders.get(link.id);
      this.riders.delete(link.id);
      if (r) this.onEvent({ kind: 'left', name: r.name });
      this.roster();
      if (!this.links.size && !this.asked.size) this.role = 'none';
    } else {
      // (The host gone, and with it all the others.)
      this.riders.clear(); this.role = 'none';
      if (link.open) this.onEvent({ kind: 'alone' });
    }
    this.onChange();
  }

  /** Where this rider is, said to the others: no oftener than `PEERS.every`, and asked for only then. */
  say(at: () => PeerAt, now: number): void {
    if (now - this.sent < PEERS.every * 1000 || !this.linked) return;
    this.sent = now;
    const a = at();
    this.all({ t: 's', k: a.k, p: a.p, x: +a.x.toFixed(2), y: +a.y.toFixed(2), z: +a.z.toFixed(2), s: +a.s.toFixed(1), m: a.m });
  }
  /** This rider's name changed: said again to the others. */
  rename(name: string): void {
    this.name = name;
    for (const l of this.links.values()) if (l.open) this.to(l, this.role === 'host' ? { t: 'hi', name, you: l.id } : { t: 'hi', name });
    if (this.role === 'host') this.roster();
  }
  /** A piste to be begun together (the host's word), and a run come down. */
  go(land: string, piste: string): void { this.all({ t: 'go', land, piste }); }
  done(piste: string, time: number): void { this.all({ t: 'done', piste, time: +time.toFixed(1) }); }

  /** Every link let go of. */
  leave(): void {
    this.gen++;
    for (const l of [...this.links.values(), ...this.asked.values()]) { try { l.ch?.close(); l.pc.close(); } catch { /* (closed already) */ } }
    this.links.clear(); this.asked.clear(); this.riders.clear();
    this.role = 'none'; this.me = 0;
    this.onChange();
  }
}

// ------------------------------------------------------------------------------------------------------------------ the figures

/** The others' colours, by their number. */
const COLOURS = [0xe0b070, 0x6fb7ff, 0xff7a6b, 0x8fe08a];

/** A rider's name as a picture, to stand over its figure. */
const nameCard = (name: string, colour: number): Mesh => {
  const c = document.createElement('canvas');
  c.width = 256; c.height = 64;
  const g = c.getContext('2d')!;
  g.font = '600 30px ui-sans-serif, system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
  const w = Math.min(244, g.measureText(name).width + 28);
  g.fillStyle = 'rgba(11, 10, 9, 0.62)';
  g.beginPath(); g.roundRect((256 - w) / 2, 8, w, 48, 14); g.fill();
  g.fillStyle = `#${colour.toString(16).padStart(6, '0')}`;
  g.fillText(name, 128, 33, 236);
  const tex = new CanvasTexture(c);
  tex.colorSpace = SRGBColorSpace; tex.minFilter = LinearFilter; tex.generateMipmaps = false;
  const m = new Mesh(new PlaneGeometry(2.6, 0.65), new MeshBasicMaterial({ map: tex, transparent: true, depthWrite: false, depthTest: false, fog: false }));
  m.position.y = 2.7; m.renderOrder = 20;
  return m;
};

/** The other riders on the snow: a figure each (a body and a pair of skis in its colour, lit by nothing, as the ghost's is) under its name. */
export class PeerFigures {
  readonly group = new Group();
  private made = new Map<number, { g: Group; card: Mesh; name: string }>();

  constructor() { this.group.name = 'riders'; }

  private figure(r: Rider): { g: Group; card: Mesh; name: string } {
    const was = this.made.get(r.id);
    if (was && was.name === r.name) return was;
    if (was) this.drop(r.id);
    const colour = COLOURS[r.id % COLOURS.length], paint = new MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.86 });
    const g = new Group(), body = new Mesh(new CapsuleGeometry(0.26, 0.95, 4, 10), paint), card = nameCard(r.name, colour);
    body.position.y = 0.95;
    for (const x of [-0.16, 0.16]) { const ski = new Mesh(new BoxGeometry(0.09, 0.03, 1.7), paint); ski.position.set(x, 0.03, 0.1); g.add(ski); }
    g.add(body, card);
    this.group.add(g);
    const f = { g, card, name: r.name };
    this.made.set(r.id, f);
    return f;
  }
  private drop(id: number): void {
    const f = this.made.get(id);
    if (!f) return;
    this.group.remove(f.g);
    f.g.traverse((o) => { const m = o as Mesh; if (m.isMesh) { m.geometry.dispose(); const mat = m.material as MeshBasicMaterial; mat.map?.dispose(); mat.dispose(); } });
    this.made.delete(id);
  }

  /**
   * Each rider's figure where it is on this land (`land`, set at `o` in the scene), a little behind what was last heard of it and
   * moving toward that; its name turned to the eye (`facing`) and kept legible from far off (`eye`). None for a rider on another
   * land, or not heard of for `PEERS.gone` seconds. How many are shown.
   */
  show(riders: Map<number, Rider>, land: string, o: Vector3, facing: Quaternion, eye: Vector3, now: number): number {
    let shown = 0;
    for (const id of [...this.made.keys()]) if (!riders.has(id)) this.drop(id);
    for (const r of riders.values()) {
      const a = r.at;
      if (!a || a.k !== land || now - r.got > PEERS.gone * 1000) { const f = this.made.get(r.id); if (f) f.g.visible = false; continue; }
      const f = this.figure(r), b = r.was && r.was.k === a.k && r.got > r.gotWas ? r.was : a;
      // (From the place before to the last, as the clock passes from when the one was heard to when the other was, `late` behind;
      // and on a little past the last, the same way, where the next is late.)
      const u = b === a ? 1 : Math.min(1.6, Math.max(0, (now - PEERS.late * 1000 - r.gotWas) / (r.got - r.gotWas)));
      const x = b.x + (a.x - b.x) * u, y = b.y + (a.y - b.y) * u, z = b.z + (a.z - b.z) * u;
      f.g.position.set(x + o.x, y + o.y, z + o.z);
      const dx = a.x - b.x, dz = a.z - b.z;
      if (dx * dx + dz * dz > 0.01) f.g.rotation.y = Math.atan2(dx, dz);
      // (The name: square to the eye whichever way the figure faces, and no smaller in the picture than it is at thirty metres.)
      f.card.quaternion.copy(f.g.quaternion).invert().multiply(facing);
      const far = Math.hypot(f.g.position.x - eye.x, f.g.position.y - eye.y, f.g.position.z - eye.z);
      f.card.scale.setScalar(Math.max(1, far / 30));
      f.card.position.y = 2.2 + 0.5 * Math.max(1, far / 30);
      f.g.visible = true;
      shown++;
    }
    return shown;
  }
}
