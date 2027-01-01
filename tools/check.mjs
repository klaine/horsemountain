// The checks `CLAUDE.md` asks for after a change to the ride, the kickers, the tricks, the poses or a run, made by a script and not
// by hand: the game opened in a browser without a window (Chrome, driven over its debugging port: no package is needed for it), and
// asked, through `__slope`, on every piste of the resort and on the groomed slope, and on every run of the light game:
//
//   demo     that the demo run lands every trick, for each skier;
//   medals   that gold can still be had tucked straight down, from the top;
//   gates    that the gates can still be taken on the way from one kicker to the next;
//   finale   that the season's last can be fought through to the season won, on the first piste: throwing its ice, calling its
//            wolves and raging on the way, and the sky it brought snow from given back after;
//   errors   that the page threw nothing and its graphics refused nothing, switching pistes and flying the demos, and did not fall
//            back to drawing more simply.
//
//   npm run check                     (node tools/check.mjs: the built pages, resort.html, light.html, lyngen/, senja/, kilpisjarvi/ and ahr/, served from the repository)
//   npm run check -- --game light     (one of them, or more, by commas)
//   npm run check -- --only demo      (one or more of demo, medals, gates, finale, by commas)
//   npm run check -- --heap           (says what holds the memory once a game is open: the largest things held, and by what
//                                      they are held, from the browser's own picture of its heap; with `--url
//                                      http://localhost:5173/game.html`, the page being worked on, by its own names)
//   npm run check -- --quick          (one skier for the demo, not four)
//   npm run check -- --url http://localhost:5173/game.html     (a page already served, the dev server's)
//   npm run check -- --lands g2-3,g2-6     (only those slopes)
//   npm run check -- --plain     (drawn simply, as with *Plain* snow: its land and its woods are others' work)
//   npm run check -- --say            (each pilot's ride said, not only the best)
//   npm run check -- --show           (the browser with its window, to watch it)
//
// `CHROME=/path/to/chrome` names the browser where it is not found; `CHECK_SOFTWARE=1` has the page drawn by the processor, as it
// is on Linux, where the checks run on every push. It ends with 0 when all held, 1 when not, saying which.
import { spawn } from 'node:child_process';
import { createReadStream, existsSync, mkdtempSync, readFileSync, rmSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { dirname, extname, join, normalize, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2), flag = (name) => args.includes(`--${name}`), valueOf = (name) => { const i = args.indexOf(`--${name}`); return i < 0 ? undefined : args[i + 1]; };
if (flag('help') || flag('h')) { console.log(readFileSync(fileURLToPath(import.meta.url), 'utf8').split('\n').filter((l) => l.startsWith('//')).map((l) => l.slice(3)).join('\n')); process.exit(0); }
const only = valueOf('only')?.split(',') ?? ['demo', 'medals', 'gates', 'finale'];
/** The two games as built, and the slopes of each: the resort's pistes and the groomed slope, and the light game's six runs. */
const GAMES = { resort: ['g2', 'g2-2', 'g2-3', 'g2-4', 'g2-5', 'g2-6', 'groomed'], light: ['w2', 'w2-3', 'w2-10', 'w2-2', 'w2-17', 'w2-41'], lyngen: ['lyngen'], senja: ['senja'], kilpisjarvi: ['kilpisjarvi'], ahr: ['ahr', 'ahr-2'] };
/** Those of real land, each in a folder of its own. */
const REAL = ['lyngen', 'senja', 'kilpisjarvi', 'ahr'];
const LANDS = valueOf('lands')?.split(',') ?? null;
const SKIERS = flag('quick') ? [['mounted', 'pair']] : [['mounted', 'pair'], ['person', 'pair'], ['horse', 'four'], ['mounted', 'four']];

/** The repository served as it lies, for the built page and what it fetches from beside it. */
const TYPES = { '.html': 'text/html; charset=utf-8', '.json': 'application/json', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.glb': 'model/gltf-binary', '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp', '.svg': 'image/svg+xml', '.wasm': 'application/wasm', '.mp3': 'audio/mpeg', '.ogg': 'audio/ogg' };
const serve = () => new Promise((done) => {
  const server = createServer((req, res) => {
    const path = normalize(join(root, decodeURIComponent(new URL(req.url, 'http://x').pathname)));
    if (path !== root && !path.startsWith(root + sep)) { res.writeHead(403).end(); return; }
    const file = existsSync(path) && statSync(path).isDirectory() ? join(path, 'index.html') : path;
    if (!existsSync(file)) { res.writeHead(404).end(); return; }
    res.writeHead(200, { 'content-type': TYPES[extname(file)] ?? 'application/octet-stream', 'content-length': statSync(file).size });
    createReadStream(file).pipe(res);
  });
  server.listen(0, '127.0.0.1', () => done(server));
});

const chromeAt = () => {
  const named = [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/Applications/Chromium.app/Contents/MacOS/Chromium', '/usr/bin/google-chrome', '/usr/bin/google-chrome-stable', '/usr/bin/chromium', '/usr/bin/chromium-browser', 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe'];
  const found = named.find((p) => p && existsSync(p));
  if (!found) throw new Error('no Chrome found: name one with CHROME=/path/to/chrome');
  return found;
};
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** The browser started, and one page of it to talk to: `evaluate(text)` runs it in the page and waits for what it comes to. */
const openOnce = async (url) => {
  const profile = mkdtempSync(join(tmpdir(), 'horsemountain-check-'));
  // (Without a graphics card, as where the checks run on every push, the page is drawn by the processor: allowed, and the window
  // small, so that it is not all the time there is. The ride is stepped by the script, not by the frames, and is the same.)
  const software = process.platform === 'linux' || process.env.CHECK_SOFTWARE ? ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', ...(process.platform === 'linux' ? ['--no-sandbox', '--disable-gpu-sandbox', '--disable-dev-shm-usage'] : [])] : [];
  const chrome = spawn(chromeAt(), [...(flag('show') ? [] : ['--headless=new']), '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--password-store=basic', '--use-mock-keychain', '--disable-background-networking', '--disable-default-apps', '--disable-extensions', '--disable-sync', '--mute-audio', '--window-size=480,360', '--disable-background-timer-throttling', '--disable-renderer-backgrounding', '--disable-backgrounding-occluded-windows', ...software, 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'], detached: process.platform !== 'win32' });
  let port = 0, exited = null;
  const stderr = [];
  chrome.stderr?.setEncoding('utf8');
  chrome.stderr?.on('data', (chunk) => {
    for (const line of chunk.split(/\r?\n/)) {
      if (!line) continue;
      const m = line.match(/DevTools listening on ws:\/\/(?:127\.0\.0\.1|localhost|\[::1\]):(\d+)\//);
      if (m) port = Number(m[1]);
      stderr.push(line);
      if (stderr.length > 20) stderr.shift();
    }
  });
  chrome.on('exit', (code, signal) => { exited = signal ?? code ?? 0; });
  const close = () => {
    try { if (process.platform !== 'win32' && chrome.pid) process.kill(-chrome.pid, 'SIGKILL'); } catch { /* gone already */ }
    try { chrome.kill('SIGKILL'); } catch { /* gone already */ }
    for (let k = 0; k < 5; k++) { try { rmSync(profile, { recursive: true, force: true }); break; } catch { /* its files still held: once more */ } }
  };
  try {
    // (A cold Linux runner can take well past ten seconds to bring headless Chrome and SwiftShader up; stop at once if it exits.)
    for (let k = 0; k < 450 && !port && exited === null; k++) {
      await sleep(100);
      if (!port) try { port = Number(readFileSync(join(profile, 'DevToolsActivePort'), 'utf8').split('\n')[0]); } catch { /* not written yet */ }
    }
    if (!port) {
      const tail = stderr.slice(-6).join(' | ');
      throw new Error(`Chrome did not say where it listens${exited !== null ? ` (exited ${exited})` : ''}${tail ? `: ${tail}` : ''}`);
    }
    let page = null;
    for (let k = 0; k < 50 && !page; k++) {
      try { page = (await (await fetch(`http://127.0.0.1:${port}/json/list`)).json()).find((t) => t.type === 'page'); } catch { /* not ready yet */ }
      if (!page) await sleep(100);
    }
    if (!page) throw new Error('Chrome opened without a page');
    const ws = new WebSocket(page.webSocketDebuggerUrl);
    await new Promise((ok, bad) => { ws.onopen = ok; ws.onerror = () => bad(new Error('no word from Chrome')); });
    let id = 0;
    const waiting = new Map(), errors = [], chunks = [];
    const said = (a) => (a.value !== undefined ? String(a.value) : a.description ?? a.type);
    ws.onmessage = (m) => {
      const d = JSON.parse(m.data);
      if (d.id) { const w = waiting.get(d.id); waiting.delete(d.id); if (d.error) w.bad(new Error(d.error.message)); else w.ok(d.result); return; }
      if (d.method === 'HeapProfiler.addHeapSnapshotChunk') { chunks.push(d.params.chunk); return; }
      if (d.method === 'Runtime.exceptionThrown') errors.push(`thrown: ${d.params.exceptionDetails.exception?.description ?? d.params.exceptionDetails.text}`);
      if (d.method === 'Runtime.consoleAPICalled' && d.params.type === 'error') errors.push(`console: ${d.params.args.map(said).join(' ')}`);
    };
    const send = (method, params = {}) => new Promise((ok, bad) => { const i = ++id; waiting.set(i, { ok, bad }); ws.send(JSON.stringify({ id: i, method, params })); });
    await send('Runtime.enable');
    await send('Page.enable');
    // (`--heap`: how much is held, each quarter of a second as it opens. Nothing else is put into the page: an earlier way, which
    // overheard each array of numbers being made, stood in for the arrays' own makers, and three's graphics no longer knew them.)
    if (flag('heap')) {
      await send('HeapProfiler.enable');
      await send('Page.addScriptToEvaluateOnNewDocument', { source: `(() => {
        const line = [], t0 = performance.now();
        setInterval(() => line.push([Math.round(performance.now() - t0), Math.round((performance.memory?.usedJSHeapSize ?? 0) / 1e6)]), 250);
        globalThis.__heapLine = () => line;
      })()` });
    }
    await send('Page.navigate', { url });
    const evaluate = async (expression) => {
      const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
      if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
      return r.result.value;
    };
    /** The browser's picture of the page's heap, as it gives it: every thing held, and what holds what. */
    const snapshot = async () => { chunks.length = 0; await send('HeapProfiler.takeHeapSnapshot', { reportProgress: false }); const text = chunks.join(''); chunks.length = 0; return JSON.parse(text); };
    return { evaluate, errors, send, snapshot, close: () => { ws.close(); close(); } };
  } catch (e) { close(); throw e; }
};
const open = async (url) => {
  try { return await openOnce(url); }
  catch (e) {
    // (A cold runner sometimes fails to bring Chrome up on the first try: once more before giving up.)
    if (String(e?.message ?? e).startsWith('Chrome ')) return await openOnce(url);
    throw e;
  }
};

/**
 * What holds the memory, from the browser's picture of the heap: the sum by kind of thing, and the largest things each with the
 * way to it from the page's roots (the nearest way: what holds it, and what holds that), which is what says whose it is. Most of
 * this game's memory is arrays of numbers, which belong to no function's objects and which sampling what is allocated does not
 * count; here each is one thing with its size, held by an array's view, held by a geometry or a grid, held by a name.
 */
const heapSaid = (snap) => {
  const { node_fields: NF, edge_fields: EF, node_types: NT, edge_types: ET } = snap.snapshot.meta, { nodes, edges, strings } = snap;
  const nf = NF.length, ef = EF.length, T = NF.indexOf('type'), N = NF.indexOf('name'), S = NF.indexOf('self_size'), C = NF.indexOf('edge_count');
  const eT = EF.indexOf('type'), eN = EF.indexOf('name_or_index'), eTo = EF.indexOf('to_node'), kinds = NT[0], ekinds = ET[0];
  const count = nodes.length / nf, first = new Uint32Array(count + 1);
  for (let i = 0; i < count; i++) first[i + 1] = first[i] + nodes[i * nf + C];
  // (The nearest way to each thing from the roots, by what holds it strongly: breadth first.)
  const by = new Int32Array(count).fill(-1), edge = new Int32Array(count).fill(-1), queue = new Uint32Array(count);
  let head = 0, tail = 0;
  by[0] = 0; queue[tail++] = 0;
  while (head < tail) {
    const i = queue[head++];
    for (let e = first[i]; e < first[i + 1]; e++) {
      const kind = ekinds[edges[e * ef + eT]];
      if (kind === 'weak' || kind === 'shortcut') continue;
      const to = edges[e * ef + eTo] / nf;
      if (by[to] < 0) { by[to] = i; edge[to] = e; queue[tail++] = to; }
    }
  }
  const named = (i) => `${strings[nodes[i * nf + N]].slice(0, 48) || kinds[nodes[i * nf + T]]}`;
  const way = (i) => {
    const steps = [];
    for (let k = i, n = 0; k > 0 && by[k] >= 0 && n < 9; k = by[k], n++) {
      const e = edge[k], kind = ekinds[edges[e * ef + eT]], name = kind === 'element' || kind === 'hidden' ? `[${edges[e * ef + eN]}]` : strings[edges[e * ef + eN]];
      steps.push(`${named(by[k])}.${String(name).slice(0, 40)}`);
    }
    return steps.join(' < ');
  };
  const sums = new Map(), big = [];
  let all = 0;
  for (let i = 0; i < count; i++) {
    const size = nodes[i * nf + S];
    all += size;
    const kind = kinds[nodes[i * nf + T]], k = kind === 'native' || kind === 'object' ? `${kind} ${named(i)}` : kind;
    sums.set(k, (sums.get(k) ?? 0) + size);
    if (size >= 1 << 20) big.push(i);
  }
  const mb = (n) => (n / 1e6).toFixed(0).padStart(5);
  const lines = [`  held in all, by the browser's count of each thing's own size: ${(all / 1e6).toFixed(0)} MB, of it by kind:`];
  for (const [k, v] of [...sums].sort((a, b) => b[1] - a[1]).slice(0, 10)) lines.push(`    ${mb(v)} MB  ${k}`);
  // (The largest: those held the same way said once, with how many and their sum.)
  const ways = new Map();
  for (const i of big) { const w = way(i).replace(/\[\d+\]/g, '[n]'), at = ways.get(w) ?? [0, 0]; at[0] += nodes[i * nf + S]; at[1]++; ways.set(w, at); }
  lines.push(`  the things of a megabyte and more (${big.length} of them, ${(big.reduce((a, i) => a + nodes[i * nf + S], 0) / 1e6).toFixed(0)} MB), by what holds them:`);
  for (const [w, [size, n]] of [...ways].sort((a, b) => b[1][0] - a[1][0]).slice(0, 40)) lines.push(`    ${mb(size)} MB${n > 1 ? ` in ${n}` : ''}  ${w}`);
  return lines;
};

// What is asked of the page. Each is a function written out into it, with what it is given, and comes to plain values.
const inPage = (fn, ...given) => `(${fn})(${given.map((g) => JSON.stringify(g)).join(', ')})`;

/** The page ready to be asked: `__slope` there and the first run laid. */
const ready = async () => {
  for (let k = 0; k < 2400; k++) {
    if (typeof __slope !== 'undefined' && __slope.loadTimes().some(([stage]) => stage === 'shaders')) return { times: __slope.loadTimes(), safe: localStorage.getItem('slope.safe'), heap: Math.round((performance.memory?.usedJSHeapSize ?? 0) / 1e6) };
    await new Promise((r) => setTimeout(r, 250));
  }
  throw new Error(`the game did not open in ten minutes: ${document.body.innerText.slice(0, 200)}`);
};

/** The demo run flown on a slope for a skier: what it landed, how many tries each kicker took, and where it fell, if it did. */
const demoOf = async (land, who, skis) => {
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  await __slope.setLand(land);
  __slope.setSkier(who, skis);
  await wait(300);
  document.getElementById('watchDemo').click();
  let last = '', same = 0;
  for (let k = 0; k < 400; k++) {
    await wait(300);
    const d = __slope.demo && __slope.demo(), now = d ? JSON.stringify([d.length, d.landed, d.tries, d.fell]) : '';
    if (now && now === last) { if (++same >= 5) break; } else { same = 0; last = now; }
  }
  const d = __slope.demo();
  return { landed: d.landed.length, tries: d.tries.join(''), fell: d.fell, length: Math.round(d.length) };
};

/**
 * A piste ridden from its top by a pilot, the ride stepped thirty times a second: tucked, steered back to the line it began on
 * (`gates` not asked) or to each gate in turn; braked over `top` metres a second. How long it took, whether it fell, and the gates.
 */
const rideOf = async (land, kp, kd, top, gates) => {
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  await __slope.setLand(land);
  __slope.setSkier('mounted', 'pair');
  __slope.byHand(false);
  __slope.setMode('ride');
  __slope.restart();
  // (The game's own frames stilled: the ride is moved by the steps asked here and by nothing else, so that it is the same each time.)
  __slope.pause(true);
  await wait(300);
  // (Where two pistes meet the skier is on the one steered onto, and how far down it is, and its gates, are that one's from there.)
  const W = __slope.ways();
  // (A land of one run has no ways: its length is the land's own.)
  const lengthOf = (w) => W.ways?.[w]?.length ?? W.length ?? Infinity;
  let way = W.way, length = lengthOf(way), G = __slope.gates().at.map((g) => ({ s: g.s, left: g.left }));
  let prev = __slope.ride(), n = 0, fell = null, furthest = prev.down, moved = 0;
  const set = G.length;
  for (; n < 60000; n++) {
    // (Asked every half second; and at once where how far down it is has leapt, which is another piste's measure of it: left for
    // the next asking, the old piste's length was held against the new one's distance, and the ride taken for over.)
    const r = __slope.ride(), st = __slope.state(), on = n % 15 && Math.abs(r.down - prev.down) < 30 ? way : __slope.ways().way;
    if (on !== way) { way = on; length = lengthOf(way); G = __slope.gates().at.map((g) => ({ s: g.s, left: g.left })); prev = r; furthest = r.down; moved = n; }
    if (r.ended || r.down >= length - 3) break;
    if (st.crash) { fell = `${st.crash.why} ${Math.round(r.down)} m down`; break; }
    // (A pilot spun uphill or stopped dead on the snow would otherwise sit out all 60,000 steps.)
    if (r.down > furthest + 1) { furthest = r.down; moved = n; }
    else if (n - moved > 450) { fell = `stopped ${Math.round(r.down)} m down`; break; }
    const next = gates ? G.find((g) => g.s > r.down + 1) : null, want = next ? next.left : 0;
    const dd = Math.max(0.05, r.down - prev.down), x = Math.max(-1, Math.min(1, kp * (r.left - want) + (kd * (r.left - prev.left)) / dd));
    __slope.steer(st.air ? 0 : x, 1);
    __slope.brake(r.speed > top);
    prev = r;
    __slope.step(1 / 30);
    if (n % 600 === 599) await wait(0);
  }
  __slope.brake(false);
  const r = __slope.ride(), g = __slope.gates(), m = __slope.medals();
  return { time: +r.time.toFixed(1), ended: !!r.ended, down: Math.round(r.down), fell, gold: m.times[0], passed: g.passed, missed: g.missed, set, missedAt: gates ? g.at.filter((q) => q.state === 'missed').map((q) => q.s) : [] };
};

/**
 * The season's last fought through on a slope (`__slope.finale`): brought up ahead of the rider, who is kept to its arena, and struck with the lightning gun, fired at whatever is locked on, until it is sent off and the season won. What it did on the way, and
 * the sky after. (By the page's own frames, not stepped: the foes and the arms go on with the frames.)
 */
const finaleOf = async (land) => {
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  __slope.pause(false);
  await __slope.setLand(land);
  __slope.setSkier('mounted', 'pair');
  __slope.setMode('ride');
  __slope.weather('clear');
  // (Chosen on the map, as a player chooses it: the map the game opens on holds the ride until a run is chosen, and the rider had
  // stood at the top, out of the season's last's reach, for as long as the check waited.)
  __slope.rideTo(land);
  await wait(1500);
  // (Kept to the run, as on every other land: where the whole mountain is open this pilot, which steers only going down, rode out of
  // the arena and off over it, half a kilometre from a foe a blow from beaten, about every other time.)
  const piste = document.querySelectorAll('#pisteSeg button'), off = !__slope.offPiste().allowed;
  piste[1].click();
  __slope.season({ won: false });
  __slope.slain(100);
  __slope.finale(80);
  __slope.trigger(true);
  // (Steered, gently, toward the middle of its arena going down, and let be coming back up: left alone, a rider on a broad piste had
  // gone round the end of the arena's pipe and on to the foot of the run.)
  let prev = __slope.ride();
  const pilot = setInterval(() => {
    const r = __slope.ride(), a = __slope.arena(), dd = r.down - prev.down;
    // (Not until it has moved on: drawn by the processor, a frame takes longer than this comes round, and the steering was let go of
    // between one and the next, so that the rider went off over the open mountain.)
    if (r.time === prev.time) return;
    // (Come back up past the head of the arena, turned round, as any rider would: always pushing on, it had climbed at a walk past the great one and
    // away, and on Senja, whose arena is just under the summit, over the top and down the other side, there to stay.)
    if (a?.pen && dd < 0.02 && r.down < a.pen.lo + 4) { __slope.steer(1, 0); prev = r; return; }
    __slope.steer(a && dd > 0.05 ? Math.max(-1, Math.min(1, 0.15 * (r.left - a.mid) + (3 * (r.left - prev.left)) / dd)) : 0, 1);
    prev = r;
  }, 100);
  const t0 = performance.now(), at = __slope.ride();
  let f = __slope.finale(), seen = null, part = 0, wolves = 0, storm = false, moved = t0, was = [at.x, at.y, at.z], tLast = at.time, fightSecs = 0, gone = 0;
  // (Given up on as soon as the rider has not moved for a minute, or past three minutes of ride time; wall-clock cap is wide because
  // drawing the resort on the processor caps each frame at a tenth of a second, so a minute of ride time takes ten on the wall.)
  while (fightSecs < 180 && performance.now() - t0 < 1200000 && !f.won && performance.now() - moved < 60000) {
    await wait(500);
    f = __slope.finale();
    if (f.fight) { seen = f.fight; part = Math.max(part, f.fight.part); wolves = Math.max(wolves, f.fight.wolves); }
    storm ||= f.storm;
    const q = __slope.ride();
    if (q.time > tLast) fightSecs += q.time - tLast;
    // (Thrown over the pipe's lip aslant and gone on down the mountain, the foe left behind: the run taken again, as a rider would, not waited out.)
    if (f.fight || !seen || seen.hp <= 0) gone = 0; else if (q.time > tLast) gone += q.time - tLast;
    if (gone > 5) { gone = 0; __slope.rideTo(land); await wait(1500); __slope.finale(80); __slope.trigger(true); prev = __slope.ride(); tLast = prev.time; continue; }
    tLast = q.time;
    if (Math.hypot(q.x - was[0], q.y - was[1], q.z - was[2]) > 0.5) { moved = performance.now(); was = [q.x, q.y, q.z]; }
  }
  __slope.trigger(false);
  clearInterval(pilot);
  __slope.steer(0, 0);
  if (!off) piste[0].click();
  const secs = Math.round((performance.now() - t0) / 1000), r = __slope.ride();
  // (Said where it did not end in the season won: where the rider was, and the one it fought.)
  const rider = { down: Math.round(r.down), left: Math.round(r.left), speed: +r.speed.toFixed(1), body: document.body.className, focus: document.hasFocus(), hidden: document.hidden, fight: seen && { hp: seen.hp, at: seen.at, state: seen.state } };
  // (Sent off, it is some seconds gone, and its arena some more going down into the snow: measured in the ride's own seconds, as
  // drawn by the processor each frame is capped at a tenth of a second and ten of the ride's seconds take a minute and more.)
  if (f.won) {
    let w0 = performance.now(), tPrev = r.time, gameSecs = 0;
    while (gameSecs < 20 && performance.now() - w0 < 600000 && (__slope.finale().spires.n || __slope.finale().arena)) {
      await wait(500);
      const tNow = __slope.ride().time;
      if (tNow > tPrev) gameSecs += tNow - tPrev;
      tPrev = tNow;
    }
  }
  const after = __slope.finale();
  return { won: f.won, secs, thrown: seen?.thrown ?? 0, struck: seen?.struck ?? 0, part, wolves, storm, rider, after: { storm: after.storm, weather: after.weather, spires: after.spires.n, up: after.spires.up, arena: after.arena } };
};

const failed = [];
const fail = (what) => { failed.push(what); console.log(`  FAILED  ${what}`); };
// (A pilot is not a rider: what one way of steering cannot do another may. A piste is held to have failed only when none of them could.)
const PILOTS = (valueOf('tops')?.split(',').map(Number) ?? [26, 24, 30, 34]).flatMap((top) => [[0.1, 3.5, top], [0.12, 3.5, top]]);

/** One of the two games, opened and asked about each of its slopes. */
const checkGame = async (name, url, lands) => {
  const t0 = Date.now();
  let page;
  try {
    // (No tutorial: shown on a first ride in a browser that has seen none, as this one has not, it holds the ride while it is up.)
    page = await open(`${url}${url.includes('?') ? '&' : '?'}nointro&tutorial=0${flag('plain') ? '&snow=plain' : ''}`);
    const opened = await page.evaluate(inPage(ready));
    // (What it holds, once what it has done with is let go of: asked as it opens, half of the figure was what laying the land had
    // thrown away and the browser had not yet swept up.)
    await page.send('HeapProfiler.collectGarbage');
    opened.heap = (await page.evaluate('Math.round((performance.memory?.usedJSHeapSize ?? 0) / 1e6)')) || opened.heap;
    console.log(`${name}: opened in ${((Date.now() - t0) / 1000).toFixed(0)} s (${opened.times.map(([stage, ms]) => `${stage} ${(ms / 1000).toFixed(1)}`).join(', ')})${opened.heap ? `, holding ${opened.heap} MB` : ''}`);
    if (flag('heap')) {
      console.log(`  held, each half second as it opened (ms: MB): ${(await page.evaluate('__heapLine()')).filter((_, i) => i % 2 === 0).map(([t, mb]) => `${t}: ${mb}`).join(', ')}`);
      for (const line of heapSaid(await page.snapshot())) console.log(line);
    }
    const pistes = lands.filter((l) => l !== 'groomed');
    if (only.includes('demo')) {
      console.log('the demo run: every trick landed, for each skier');
      for (const [who, skis] of SKIERS) for (const land of lands) {
        const d = await page.evaluate(inPage(demoOf, land, who, skis));
        const said = `${land} ${who} ${skis}: landed ${d.landed}, tries ${d.tries}${d.fell ? `, fell: ${d.fell}` : ''}`;
        if (d.fell || !d.landed) fail(`demo ${said}`); else console.log(`  ${said}`);
      }
    }
    if (only.includes('medals')) {
      console.log('the medals: gold had tucked straight down, from the top');
      for (const land of pistes) {
        let best = null;
        for (const [kp, kd, top] of PILOTS) {
          const r = await page.evaluate(inPage(rideOf, land, kp, kd, top, false));
          if (flag('say')) console.log(`    ${land} ${kp} ${kd} ${top}: ${JSON.stringify(r)}`);
          if (!r.fell && r.ended && (!best || r.time < best.time)) best = r;
          if (best && best.time <= best.gold && !flag('say')) break;
        }
        if (!best) fail(`medals ${land}: no pilot came down it without a fall`);
        else if (best.time > best.gold) fail(`medals ${land}: ${best.time} s tucked, and gold is ${best.gold} s`);
        else console.log(`  ${land}: ${best.time} s tucked, gold at ${best.gold} s`);
      }
    }
    if (only.includes('gates')) {
      console.log('the gates: taken on the way between the kickers');
      // (Slower than a tucked run, as one riding the gates is: braked over twenty metres a second and less.)
      for (const land of pistes) {
        let best = null;
        // (The calmer, slower pilots first: they sweep most pistes cleanly on the first try, before the harder-turning ones.)
        for (const [kp, kd, top] of [[0.2, 4, 15], [0.16, 3.5, 17], [0.12, 3.5, 20], [0.1, 3, 22], [0.3, 2.5, 20]]) {
          const r = await page.evaluate(inPage(rideOf, land, kp, kd, top, true));
          if (flag('say')) console.log(`    ${land} ${kp} ${kd} ${top}: ${JSON.stringify(r)}`);
          if (!r.fell && r.ended && (!best || r.passed > best.passed)) best = r;
          if (best && best.set && !best.missed) break;
        }
        // (Nine in ten of them: the pilot steers at one gate at a time, and a rider who looks two ahead takes the rest.)
        const met = best ? best.passed + best.missed : 0;
        if (!best) fail(`gates ${land}: no pilot came down it without a fall`);
        else if (!best.set || !met) fail(`gates ${land}: none set`);
        else if (best.passed < Math.ceil(met * 0.9)) fail(`gates ${land}: ${best.passed} of ${met} taken, the last missed at ${best.missedAt.join(', ')} m`);
        else console.log(`  ${land}: ${best.passed} of ${met} taken${best.missed ? `, ${best.missed} missed` : ''}`);
      }
    }
    // (Not a check: the picture of the map of all of a real land, drawn and kept beside it; after the land or the map's ink is changed.)
    if (only.includes('map') && REAL.includes(name)) {
      const { writeFileSync } = await import('node:fs'), url64 = await page.evaluate(`(async () => await __slope.mapPicture())()`), bytes = Buffer.from(url64.split(',')[1], 'base64');
      writeFileSync(new URL(`../${name}/slopes/${name}-map-all.webp`, import.meta.url), bytes);
      console.log(`  the map of all of it drawn: ${bytes.length} bytes`);
    }
    if (only.includes('finale')) {
      console.log("the season's last: fought through to the season won");
      // (A second try where the first was not won, as the demo's pilots have theirs: a fight rolls its dice and throws its ice as it will,
      // and once in some half a dozen it went down on its knees just behind the rider, where the gun does not turn, and was lost.)
      const land = pistes[0];
      let f = await page.evaluate(inPage(finaleOf, land));
      if (!f.won) { console.log(`  ${land}: not won in ${f.secs} s; once more`); f = await page.evaluate(inPage(finaleOf, land)); }
      const said = `${land}: ${f.won ? `won in ${f.secs} s` : `not won in ${f.secs} s`}, ${f.thrown} throws of ice, ${f.struck} struck, ${f.wolves} wolves called, its parts to ${f.part}${f.storm ? ', under snow' : ''}`;
      if (!f.won || !f.thrown || f.part < 2 || !f.wolves || !f.storm) fail(`finale ${said}; the rider ${JSON.stringify(f.rider)}`);
      else if (f.after.storm || f.after.weather !== 'clear' || f.after.spires) fail(`finale ${land}: the sky or the spires not given back after: ${JSON.stringify(f.after)}`);
      else console.log(`  ${said}`);
    }
    const safe = await page.evaluate(`localStorage.getItem('slope.safe')`);
    if (safe) fail(`${name}: the page fell back to drawing more simply: ${safe}`);
    for (const e of [...new Set(page.errors)].slice(0, 12)) fail(`${name}, the page: ${e.slice(0, 400)}`);
  } catch (e) {
    // (A page that opened again under the checks has most often given up on its graphics: it says why as it does.)
    let safe = null;
    try { await sleep(3000); safe = await page?.evaluate(`localStorage.getItem('slope.safe')`); } catch { /* no page to ask */ }
    fail(`${name}: the checks could not be made: ${e?.message ?? e}${safe ? `; the page fell back to drawing more simply: ${safe}` : ''}`);
    for (const x of [...new Set(page?.errors ?? [])].slice(0, 12)) fail(`${name}, the page: ${x.slice(0, 400)}`);
  } finally {
    page?.close();
  }
};

const began = Date.now(), server = valueOf('url') ? null : await serve();
try {
  if (valueOf('url')) await checkGame('the page', valueOf('url'), LANDS ?? GAMES.resort);
  else for (const game of valueOf('game')?.split(',') ?? Object.keys(GAMES)) {
    if (!GAMES[game]) { fail(`no game ${game}: ${Object.keys(GAMES).join(', ')}`); continue; }
    const lands = LANDS ? GAMES[game].filter((l) => LANDS.includes(l)) : GAMES[game];
    if (lands.length) await checkGame(game, `http://127.0.0.1:${server.address().port}/${REAL.includes(game) ? `${game}/` : `${game}.html`}`, lands);
  }
} finally {
  server?.close();
}
console.log(failed.length ? `\n${failed.length} failed, in ${((Date.now() - began) / 1000).toFixed(0)} s` : `\nall held, in ${((Date.now() - began) / 1000).toFixed(0)} s`);
process.exit(failed.length ? 1 : 0);
