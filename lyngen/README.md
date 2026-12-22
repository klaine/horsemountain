# The Lyngen Alps

Grand Horse Mountain on real land, served at https://horsemountain.klaine.net/lyngen/.

- `index.html`: the page, built by `npm run build` from `game.html`; it runs the same `play.js`, figures and service worker as the other
  games, a folder up. Not edited by hand.
- `slopes/`: the land as the game reads it. `lyngen.json`, the run and the country about it; `lyngen/`, its finer ground in tiles, fetched
  as the rider nears them; `lyngen-map.json` and `lyngen-map-all.json`, the two maps; `lyngen-roads.json`, roads, tunnels and footpaths;
  `lyngen-woods.bin`, the forest. In `lyngen/`: `<row>-<column>.bin` a tile at four metres, `f…` what the survey has at two over that, `m…` at one
  (about the run, where it was fetched), `b…` the country at sixteen, `near.bin` the land about the run at two.
- `tools/`: what writes `slopes/`, run by `npm run lyngen`: `lyngen.ts`, with `survey.ts` (reads the height models) `roads.ts` and `forest.ts` (reads the forest map).

What it is made from is not in the repository, only on the machine it was fetched to (`terrain/lyngen/`, which git ignores):

| | From | Licence |
|---|---|---|
| Heights at 1, 2, 4 and 80 metres (`dtm*.tif`, `two/`) | Kartverket, hoydedata.no | CC BY 4.0 |
| Roads, their surfaces and widths (`roads/`) | Statens vegvesen, NVDB | NLOD |
| The forest: species, height and crown cover on a 16 m grid (`forest/`, SR16 for Troms) | NIBIO, kart8.nibio.no | NLOD |
| Farmland, tilled and grazed (`fields/ar50.json`, AR50's areal type 20) | NIBIO, wfs.nibio.no | NLOD |
| Glaciers' outlines (`ice/bre-9.json`, layer 9 of Bre2) | NVE, kart.nve.no | NLOD |
| Buildings: where each is and what it is used for (`houses/bygning.gml`, Matrikkelen Bygningspunkt) | Kartverket, wfs.geonorge.no | CC BY 4.0 |
| Marked footpaths (`trails/`) | Kartverket, Turrutebasen | CC BY 4.0 |
