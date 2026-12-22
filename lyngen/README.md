# The Lyngen Alps

Grand Horse Mountain on real land, served at https://horsemountain.klaine.net/lyngen/.

- `index.html`: the page, built by `npm run build` from `game.html`; it runs the same `play.js`, figures and service worker as the other
  games, a folder up. Not edited by hand.
- `slopes/`: the land as the game reads it. `lyngen.json`, the run and the country about it; `lyngen/`, its finer ground in tiles, fetched
  as the rider nears them; `lyngen-map.json` and `lyngen-map-all.json`, the two maps; `lyngen-roads.json`, roads, tunnels and footpaths.
- `tools/`: what writes `slopes/`, run by `npm run lyngen`: `lyngen.ts`, with `survey.ts` (reads the height models) and `roads.ts`.

What it is made from is not in the repository, only on the machine it was fetched to (`terrain/lyngen/`, which git ignores):

| | From | Licence |
|---|---|---|
| Heights at 1, 4 and 80 metres (`dtm*.tif`) | Kartverket, hoydedata.no | CC BY 4.0 |
| Roads, their surfaces and widths (`roads/`) | Statens vegvesen, NVDB | NLOD |
| Marked footpaths (`trails/`) | Kartverket, Turrutebasen | CC BY 4.0 |
