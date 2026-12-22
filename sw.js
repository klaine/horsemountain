// The game kept for when there is no network (the roadmap's "an installable, offline page"): what the pages fetch is kept as it is
// fetched, and given back from what was kept only when the network gives nothing. So a page is never run from an old copy while
// the network is there, and with none, each game opens as it last did, once it has been opened: the resort whole, the light game
// with the runs that were chosen. The program, `play.js?v=`, is named by what is in it, so a copy kept under its name is the same
// thing for ever: given from what was kept at once, and the copies under older names let go of.
const KEPT = 'grand-horse-mountain-1';
const FIRST = ['./', 'index.html', 'manifest.webmanifest', 'icon.svg'];

self.addEventListener('install', (e) => { e.waitUntil(caches.open(KEPT).then((c) => c.addAll(FIRST)).catch(() => {}).then(() => self.skipWaiting())); });
self.addEventListener('activate', (e) => {
  e.waitUntil(caches.keys().then((names) => Promise.all(names.filter((n) => n !== KEPT && n.startsWith('grand-horse-mountain-')).map((n) => caches.delete(n)))).then(() => self.clients.claim()));
});

/** Whether an address is a tile's of the land, named by what is in it (`?v=`), so that one kept is never old. */
const tileOf = (url) => url.origin === location.origin && url.pathname.includes('/slopes/') && url.pathname.endsWith('.bin');

const keep = async (request, response) => {
  // (Only what came whole: not a part of a file, nor an error.)
  if (!response || (response.status !== 200 && response.type !== 'opaque')) return;
  const cache = await caches.open(KEPT);
  await cache.put(request, response);
  // (The program under a new name: the old ones let go of.)
  const url = new URL(request.url);
  if (url.origin === location.origin && url.pathname.endsWith('/play.js') && url.search) {
    for (const k of await cache.keys()) { const u = new URL(k.url); if (u.pathname === url.pathname && u.search !== url.search) await cache.delete(k); }
  }
  // Keep cached slope slices bounded (at most 6 JSON slices) so mobile storage doesn't grow unboundedly.
  if (url.origin === location.origin && url.pathname.includes('/slopes/') && url.pathname.endsWith('.json')) {
    const slices = (await cache.keys()).filter((k) => { const u = new URL(k.url); return u.pathname.includes('/slopes/') && u.pathname.endsWith('.json'); });
    while (slices.length > 6) await cache.delete(slices.shift());
  }
  // (And the land's fine tiles, some ten kilobytes each: as many as cover a land once, those kept longest let go of first.)
  if (tileOf(url)) {
    const tiles = (await cache.keys()).filter((k) => tileOf(new URL(k.url)));
    while (tiles.length > 700) await cache.delete(tiles.shift());
  }
};

self.addEventListener('fetch', (e) => {
  const request = e.request;
  if (request.method !== 'GET' || request.headers.has('range')) return;
  const url = new URL(request.url);
  if (url.protocol !== 'http:' && url.protocol !== 'https:') return;
  const named = url.origin === location.origin && url.pathname.endsWith('/play.js') && url.search.startsWith('?v=');
  e.respondWith((async () => {
    if (named || tileOf(url)) { const had = await caches.match(request); if (had) return had; }
    try {
      const response = await fetch(request);
      e.waitUntil(keep(request, response.clone()).catch(() => {}));
      return response;
    } catch (err) {
      // (No network: what was kept, the page's address without what was asked of it if not with it.)
      const had = (await caches.match(request)) ?? (request.mode === 'navigate' ? await caches.match(request, { ignoreSearch: true }) : undefined);
      if (had) return had;
      throw err;
    }
  })());
});
