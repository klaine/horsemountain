/**
 * A land already written, its run evened (`evened` in `bench.ts`) as `realLand.ts` evens one it cuts: for a land whose survey is not on this machine.
 * Once only on a land: each time takes a little more of its shape.
 *
 *   npx tsx tools/evenRun.ts lyngen/slopes/lyngen.json
 */
import { readFileSync, writeFileSync } from 'node:fs';
import { readSlice, writeSlice } from '../src/core/skiSlice';
import { evened } from './bench';

for (const file of process.argv.slice(2)) {
  const text = readFileSync(file, 'utf8');
  if (writeSlice(readSlice(text)) !== text) throw new Error(`${file} does not come out as it went in: written by another version of the tool`);
  writeFileSync(file, writeSlice(evened(readSlice(text))));
}
