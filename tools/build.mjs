// The game as built, at the top of the repository, which GitHub Pages serves from `main`: `game.html` built with its program and
// three.js as one script, `play.js`, and six pages that run it, finding their figures (`figures/`) and their slices of the world
// (`slopes/`) beside them, wherever they are served from:
//
//   resort.html   the resort: one land of six pistes down to Threewaters;
//   light.html    the light game (`__light`): six of the runs there were before it, each fetched as it is chosen, no village;
//   lyngen/       the Lyngen Alps (`__lyngen`), `lyngen/index.html`: real land, cut from Kartverket's survey, its slices and tiles in
//                 a folder of its own (`lyngen/slopes/`), its program, figures and icons those of the others, a folder up;
//   senja/        Senja (`__senja`), `senja/index.html`: real land too, in the same way.
//   kilpisjarvi/  Kilpisjärvi (`__kilpisjarvi`), `kilpisjarvi/index.html`: and this.
//   ahr/          the Ahr valley (`__ahr`), `ahr/index.html`: real land too, cut from the state's survey, in a folder of its own as Lyngen is.
//
// `index.html`, the page the site opens on, is not built: it is written by hand, a few kilobytes, and only offers them. (Asked:
// "create a opening page where the user chooses between the light and heavy version before loading further". The game had been one
// page with its program written into it; two pages of the same program share it as a file, so that it is fetched and kept once, and
// each names it with a mark of what is in it, `?v=`, so that a page is never run with a program older than itself.)
//
//   npm run build        (node tools/build.mjs [folder], by default the repository's top)
import { build } from 'vite';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
// Rebuild shared C11 -> WebAssembly procedural generator before bundling JS.
execFileSync(process.execPath, [join(root, 'tools', 'buildWasm.mjs')], { stdio: 'inherit' });
const out = resolve(process.argv[2] ?? root);
let patient = false;
/**
 * three.js makes shaders ready eight milliseconds at a time, waiting after each for the next picture on the screen: right while riding,
 * but behind the loading screen a third and more of the time went in waiting. How long it works for is a constant of its own; here it
 * is asked of the page instead (`__compileSlice`, set by `readied` in `game/slope.ts`), and is eight unless the page says. (`npm run dev`
 * has three.js as it is, and opens a little slower.)
 */
const patience = {
  name: 'compile-slice',
  transform(code, id) {
    if (!/three\/(build\/three\.webgpu\.js|src\/renderers\/common\/Renderer\.js)/.test(id)) return null;
    const was = '>= _compileYieldInterval';
    if (code.split(was).length !== 2) throw new Error('three.js no longer waits as it did between shaders: see `patience` in tools/build.mjs');
    patient = true;
    return { code: code.replace(was, '>= ( globalThis.__compileSlice ?? _compileYieldInterval )'), map: null };
  },
};
const tmp = mkdtempSync(join(tmpdir(), 'horsemountain-'));
try {
  await build({
    root, configFile: false, base: './', logLevel: 'warn', plugins: [patience],
    build: {
      outDir: tmp, emptyOutDir: true, target: 'es2022', modulePreload: false, assetsInlineLimit: 1e9, cssCodeSplit: false,
      // (One input and its imports in one chunk.)
      rollupOptions: { input: { game: join(root, 'game.html') }, output: { codeSplitting: false } },
    },
  });
  if (!patient) throw new Error('three.js was not found to be patched: see `patience` in tools/build.mjs');
  let html = readFileSync(join(tmp, 'game.html'), 'utf8');
  html = html.replace(/<link rel="modulepreload"[^>]*>\s*/g, '');
  // (The manifest and the icons are files at the repository's top, written by hand and served as they are: named so again, where
  // the build gave them names of its own in a folder that is not kept.)
  html = html.replace(/\.\/assets\/(manifest|icon-180|icon)-[\w-]{6,}\.(webmanifest|svg|png)/g, '$1.$2');
  const scripts = [...html.matchAll(/<script type="module" crossorigin src="([^"]+)"><\/script>/g)];
  if (scripts.length !== 1) throw new Error(`expected one script in the built page, found ${scripts.length}`);
  const code = readFileSync(join(tmp, scripts[0][1]), 'utf8'), mark = createHash('sha256').update(code).digest('hex').slice(0, 10);
  html = html.replace(scripts[0][0], '');
  mkdirSync(out, { recursive: true });
  writeFileSync(join(out, 'play.js'), code);
  console.log(`${join(out, 'play.js')}: ${(code.length / 1e6).toFixed(2)} MB`);
  // (Its figures and slices beside it: so it finds them wherever it is served from, at the top of a domain or in a folder of one.)
  for (const [file, says, title, up = ''] of [['resort.html', '', 'Grand Horse Mountain'], ['light.html', ' window.__light = true;', 'Grand Horse Mountain: the old runs'], ['lyngen/index.html', ' window.__lyngen = true;', 'Grand Horse Mountain: the Lyngen Alps', '../'], ['senja/index.html', ' window.__senja = true;', 'Grand Horse Mountain: Senja', '../'], ['kilpisjarvi/index.html', ' window.__kilpisjarvi = true;', 'Grand Horse Mountain: Kilpisjärvi', '../'], ['ahr/index.html', ' window.__ahr = true;', 'Grand Horse Mountain: the Ahr valley', '../']]) {
    // (And the page kept for when there is no network, `sw.js`: over https, where it is served, not where it is being worked on.)
    const carried = `window.__figureBase = '${up}figures/'; window.__slopeBase = 'slopes/';${says} if ('serviceWorker' in navigator && location.protocol === 'https:') navigator.serviceWorker.register('${up}sw.js').catch(() => {});`;
    const page = html.replace(/(href=")(manifest\.webmanifest|icon-180\.png|icon\.svg)"/g, (_, a, b) => `${a}${up}${b}"`).replace(/<title>[^<]*<\/title>/, () => `<title>${title}</title>`).replace('</body>', () => `<script>${carried}</script>\n<script type="module" src="${up}play.js?v=${mark}"></script>\n</body>`);
    mkdirSync(dirname(join(out, file)), { recursive: true });
    writeFileSync(join(out, file), page);
    console.log(`${join(out, file)}: ${(page.length / 1e3).toFixed(0)} kB`);
  }
} finally {
  rmSync(tmp, { recursive: true, force: true });
}
