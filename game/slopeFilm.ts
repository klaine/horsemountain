/**
 * A replay made into a film (asked: "export it as either 720p 4mbps video or 1080p 20mbps - check from the fantasyhockey repo how it is
 * done there"): as there, each picture drawn one after another at its own moment, however long it takes, and put into an MP4 by the
 * browser's own encoder (WebCodecs) and `mp4-muxer`; so that none is dropped by a slow machine. Where a browser has no such encoder
 * the replay is played through and what is seen recorded (`MediaRecorder`), at the pace it plays.
 * Nothing is written on it (asked: "I dont think the credits need to be burned onto replay videos"): whose the land is, the game says.
 */
import { ArrayBufferTarget, Muxer } from 'mp4-muxer';

export interface Size { id: '720p' | '1080p'; w: number; h: number; rate: number; fps: number; codecs: string[] }
export const SIZES: Size[] = [
  { id: '720p', w: 1280, h: 720, rate: 4_000_000, fps: 30, codecs: ['avc1.64001f', 'avc1.4d001f', 'avc1.42001f', 'avc1.42E01F'] },
  { id: '1080p', w: 1920, h: 1080, rate: 20_000_000, fps: 60, codecs: ['avc1.64002a', 'avc1.4d002a', 'avc1.640028', 'avc1.42002a'] },
];
export interface Making {
  /** Seconds of film; and one picture of it drawn, at `at` seconds in, on the canvas given back. */
  length: number; draw(at: number, dt: number): HTMLCanvasElement;
  progress(k: number): void; stop: AbortSignal;
}
export interface Film { blob: Blob; ext: 'mp4' | 'webm' }

const pause = () => new Promise<void>((r) => { const c = new MessageChannel(); c.port1.onmessage = () => { c.port1.close(); r(); }; c.port2.postMessage(0); });
const stopped = () => new DOMException('stopped', 'AbortError');

const configFor = async (s: Size): Promise<VideoEncoderConfig | null> => {
  if (typeof VideoEncoder === 'undefined' || typeof VideoFrame === 'undefined') return null;
  for (const codec of s.codecs) {
    const config: VideoEncoderConfig = { codec, width: s.w, height: s.h, bitrate: s.rate, framerate: s.fps, bitrateMode: 'variable', latencyMode: 'quality', avc: { format: 'avc' } };
    try { if ((await VideoEncoder.isConfigSupported(config)).supported) return config; } catch { /* (the next) */ }
  }
  return null;
};

export const makeFilm = async (s: Size, m: Making): Promise<Film> => {
  const sheet = document.createElement('canvas');
  sheet.width = s.w; sheet.height = s.h;
  const g = sheet.getContext('2d', { alpha: false })!;
  const paint = (at: number, dt: number) => {
    // (Taken off the graphics' canvas at once, in the same breath as it is drawn: a moment later it may be empty.)
    g.drawImage(m.draw(at, dt), 0, 0, s.w, s.h);
  };
  const config = await configFor(s);
  return config ? encoded(s, m, config, sheet, paint) : recorded(s, m, sheet, paint);
};

const encoded = async (s: Size, m: Making, config: VideoEncoderConfig, sheet: HTMLCanvasElement, paint: (at: number, dt: number) => void): Promise<Film> => {
  const target = new ArrayBufferTarget(), muxer = new Muxer({ target, video: { codec: 'avc', width: s.w, height: s.h, frameRate: s.fps }, fastStart: 'in-memory' });
  let failed: Error | null = null;
  const encoder = new VideoEncoder({ output: (chunk, meta) => muxer.addVideoChunk(chunk, meta), error: (e) => { failed = e; } });
  try {
    encoder.configure(config);
    const n = Math.max(1, Math.round(m.length * s.fps)), dt = 1 / s.fps;
    for (let i = 0; i < n; i++) {
      if (m.stop.aborted) throw stopped();
      if (failed) throw failed;
      paint(i * dt, dt);
      const frame = new VideoFrame(sheet, { timestamp: Math.round((i * 1e6) / s.fps), duration: Math.round(1e6 / s.fps) });
      encoder.encode(frame, { keyFrame: i % (s.fps * 2) === 0 });
      frame.close();
      // (No more than a few waiting to be encoded: each is eight megabytes.)
      while (encoder.encodeQueueSize > 6 && !failed && !m.stop.aborted) await new Promise((r) => setTimeout(r, 4));
      m.progress((i + 1) / n);
      await pause();
    }
    await encoder.flush();
    if (failed) throw failed;
    muxer.finalize();
    return { blob: new Blob([target.buffer], { type: 'video/mp4' }), ext: 'mp4' };
  } finally { if (encoder.state !== 'closed') encoder.close(); }
};

const recorded = async (s: Size, m: Making, sheet: HTMLCanvasElement, paint: (at: number, dt: number) => void): Promise<Film> => {
  if (typeof MediaRecorder === 'undefined' || !sheet.captureStream) throw new Error('this browser cannot make videos');
  const type = ['video/mp4;codecs=avc1.42E01E', 'video/mp4', 'video/webm;codecs=vp9', 'video/webm'].find((t) => MediaRecorder.isTypeSupported(t));
  if (!type) throw new Error('this browser cannot make videos');
  paint(0, 1 / 30);
  const recorder = new MediaRecorder(sheet.captureStream(30), { mimeType: type, videoBitsPerSecond: s.rate }), parts: Blob[] = [];
  recorder.ondataavailable = (e) => { if (e.data.size) parts.push(e.data); };
  // (A film cut short by a fault is said to have failed, not saved; and out of sight, where nothing is drawn, it waits.)
  let failed = false, from = performance.now(), last = 0;
  const done = new Promise<void>((ok) => { recorder.onstop = () => ok(); recorder.onerror = () => { failed = true; ok(); }; });
  recorder.start(1000);
  try {
    for (;;) {
      if (m.stop.aborted) throw stopped();
      if (failed) throw new Error('the recording failed');
      if (document.hidden) {
        const gone = performance.now();
        recorder.pause();
        while (document.hidden && !m.stop.aborted) await new Promise((r) => setTimeout(r, 200));
        recorder.resume(); from += performance.now() - gone;
        continue;
      }
      const at = Math.min(m.length, (performance.now() - from) / 1000);
      paint(at, Math.max(1 / 120, at - last)); last = at;
      m.progress(at / m.length);
      if (at >= m.length) break;
      await new Promise((r) => requestAnimationFrame(r));
    }
  } finally { if (recorder.state !== 'inactive') recorder.stop(); await done; }
  if (failed || !parts.length) throw new Error('the recording failed');
  return { blob: new Blob(parts, { type: type.split(';')[0] }), ext: type.startsWith('video/mp4') ? 'mp4' : 'webm' };
};

export const saveAs = (blob: Blob, name: string) => {
  const a = document.createElement('a'), url = URL.createObjectURL(blob);
  a.href = url; a.download = name; document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 60000);
};
