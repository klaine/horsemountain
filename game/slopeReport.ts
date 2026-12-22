/**
 * A stretch of a replay to be looked into (asked: "a debug functionality where player can copy the location and events (not video) of the
 * time frame in gzip package along with some description of what and where, which developer can paste for ai agent for further
 * debugging"): what the player says went wrong, where and when, how the skier went and what happened, as text to be pasted. The
 * first lines say in words what it is and how it is read; the rest is JSON, gzipped, in base64. `npm run report` reads it back
 * (`tools/report.mjs`), and `__slope.report(text)` goes to the place.
 */
export const REPORT = 'ghm-report-1';
export interface Report {
  kind: typeof REPORT; said: string; made: string;
  game: Record<string, unknown>; place: Record<string, unknown>;
  /** Seconds, from the replay's cut; `fields` names what each row of `track` holds. */
  length: number; fields: string[]; track: (number | string)[][];
  events: { t: number; what: string; at: number[]; more?: unknown }[]; problems: unknown;
}
const through = async (bytes: Uint8Array, by: CompressionStream | DecompressionStream) => new Uint8Array(await new Response(new Blob([bytes as BlobPart]).stream().pipeThrough(by as unknown as ReadableWritablePair<Uint8Array, BufferSource>)).arrayBuffer());
export const gzipped = (r: Report) => through(new TextEncoder().encode(JSON.stringify(r)), new CompressionStream('gzip'));
export const reportText = (r: Report, packed: Uint8Array): string => {
  let bin = '';
  for (let i = 0; i < packed.length; i += 8192) bin += String.fromCharCode(...packed.subarray(i, i + 8192));
  const lines = btoa(bin).match(/.{1,120}/g) ?? [], g = r.game, p = r.place;
  return [
    'Grand Horse Mountain: a problem seen in play',
    `What: ${r.said || '(not said)'}`,
    `Where: ${p.land}, ${p.run}; ${p.words}`,
    `When: ${r.made}, ${r.length.toFixed(1)} s of play, ${r.events.length} events; build ${g.build}`,
    'The block is gzipped JSON in base64: where the skier was some eight times a second (`track`, its columns in `fields`), what happened (`events`), the settings and the device.',
    'To read it, in the game\'s repository: `pbpaste | npm run -s report` (or `node tools/report.mjs <file>`; `--json` for all of it). Without: base64 -d | gunzip.',
    'To go there in the game: open the page in `game.page`, then `await __slope.report(<this text>)` in its console.',
    `-----BEGIN ${REPORT}-----`, ...lines, `-----END ${REPORT}-----`,
  ].join('\n');
};
export const readReport = async (text: string): Promise<Report> => {
  const m = text.match(/-----BEGIN ghm-report-1-----([\s\S]*?)-----END/);
  if (!m) throw new Error('no report in it');
  const bin = atob(m[1].replace(/\s+/g, ''));
  return JSON.parse(new TextDecoder().decode(await through(Uint8Array.from(bin, (c) => c.charCodeAt(0)), new DecompressionStream('gzip')))) as Report;
};
