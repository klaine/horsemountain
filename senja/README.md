# Senja

Grand Horse Mountain on real land, after the Lyngen Alps: Norway's second largest island, all of it, served at
https://horsemountain.klaine.net/senja/. The run goes from Keipen down its north side to the shore of Øyfjorden, where no road comes, with Husøy out across the water, and Fjordgård and Segla round the headland, over Ørnfjorden.

- `index.html`: the page, built by `npm run build` from `game.html`; it runs the same `play.js`, figures and service worker as the other
  games, a folder up. Not edited by hand.
- `slopes/`: the land as the game reads it, file for file as Lyngen's is (`lyngen/README.md`): `senja.json`, `senja/` its tiles, the two
  maps, the roads, the woods, the fields and the buildings. Its tiles lie on the island and the small islands by it; the mainland and
  Kvaløya across the sounds are the country at sixteen metres, to be looked at.
- `tools/`: `fetch.py` fetches what it is made from into `terrain/senja/` (which git ignores); `senja.ts`, run by `npm run senja`, says what
  and where Senja is, and has `tools/realLand.ts`, which cuts Lyngen too, plan its run and write `slopes/`.

To make it again (some half an hour, most of it fetching, and some 5 GB of disk):

    python3 -m venv .venv && .venv/bin/pip install rasterio pyproj numpy scipy pyarrow shapely requests
    .venv/bin/python senja/tools/fetch.py
    npm run senja && npm run build && npm run check -- --game senja --only map

What it is made from:

| | From | Licence |
|---|---|---|
| Heights at 1, 2, 4, 16 and 80 metres; and of what stands on the ground, for the height of its trees | Kartverket's laser survey, hoydedata.no | CC BY 4.0 |
| Where trees stand | ESA WorldCover 2021 | CC BY 4.0 |
| Roads, tunnels, paths, buildings, fields, place names | OpenStreetMap contributors and Microsoft, through Overture Maps | ODbL |

All are to be named wherever the land is shown (`.land-credit` in `game.html`, the card in `index.html`). The ODbL asks more: a database made from
its data and given to others, as `senja-roads.json` and `senja-houses.bin` are, is to be offered under the ODbL too.

What it does not have, that Lyngen has:

- which trees stand where (NIBIO's forest map): all are birch and its fellows, as nearly all are, as high as the survey found them;
- the heights of tunnels and bridges, which go evenly from end to end (Statens vegvesen's register has Lyngen's);
- glaciers, there being none.
