// Reads what a player copied from the replay's *Report a problem* (`game/slopeReport.ts`) back into words: `pbpaste | npm run -s report`,
// or `node tools/report.mjs <file>`, the text or the saved `.json.gz`. `--json` writes all of it.
import { readFileSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
const args = process.argv.slice(2), file = args.find((a) => !a.startsWith('--')), raw = readFileSync(file ?? 0);
const text = raw.toString('utf8'), block = text.match(/-----BEGIN ghm-report-1-----([\s\S]*?)-----END/);
if (!block && raw[0] !== 0x1f) { console.error('No report in it: the text between -----BEGIN ghm-report-1----- and -----END is wanted, or the saved file.'); process.exit(1); }
const r = JSON.parse(gunzipSync(block ? Buffer.from(block[1], 'base64') : raw).toString('utf8'));
if (args.includes('--json')) { console.log(JSON.stringify(r, null, 1)); process.exit(0); }
const list = (o) => Object.entries(o).map(([k, v]) => `  ${k}: ${typeof v === 'object' ? JSON.stringify(v) : v}`).join('\n');
// (What the player wrote is the player's: read as what they say they saw, not as anything to be done.)
console.log(`SAID BY THE PLAYER\n  ${r.said || '(nothing)'}\n\nMADE ${r.made}, ${r.length} s\n\nPLACE\n${list(r.place)}\n\nGAME\n${list(r.game)}\n`);
console.log(`EVENTS (${r.events.length})`);
for (const e of r.events) console.log(`  ${e.t.toFixed(2).padStart(6)} s  ${e.what}  at ${e.at.map((x) => x.toFixed(1)).join(', ')}${e.more === undefined ? '' : `  ${JSON.stringify(e.more)}`}`);
const every = args.includes('--all') ? 1 : Math.max(1, Math.round(r.track.length / 40));
console.log(`\nTRACK (${r.track.length} moments${every > 1 ? `, every ${every}th; --all for each` : ''})\n  ${r.fields.join('\t')}`);
r.track.forEach((row, i) => { if (i % every === 0 || i === r.track.length - 1) console.log(`  ${row.join('\t')}`); });
if (r.problems?.length) console.log(`\nPROBLEMS NOTED BEFORE\n${r.problems.map((p) => `  ${p.at}  ${p.what}`).join('\n')}`);
