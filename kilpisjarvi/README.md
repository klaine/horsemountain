# Kilpisjärvi

Grand Horse Mountain on real land, after Lyngen and Senja: 25.6 km each way of the fells about Kilpisjärvi, Saana in the middle, served at
https://horsemountain.klaine.net/kilpisjarvi/. Some half of it is Finland; Norway lies to the north, Sweden to the south-west, across the lake, and the
three meet in it. The run goes from the summit of Saana along its back, the way the path comes up, round its north-western shoulder and down through the birches to
just above the E8, which goes by the lake; past the road the ice may be ridden on over.

- `index.html`: the page, built by `npm run build` from `game.html`; it runs the same `play.js`, figures and service worker as the other
  games, a folder up. Not edited by hand.
- `slopes/`: the land as the game reads it, file for file as Lyngen's is (`lyngen/README.md`): `kilpisjarvi.json`, `kilpisjarvi/` its tiles, the two maps,
  the roads, the woods and the buildings.
- `tools/`: `fetch.py` fetches what it is made from into `terrain/kilpisjarvi/` (which git ignores) and puts the three countries' ground together;
  `kilpisjarvi.ts`, run by `npm run kilpisjarvi`, says what and where it is, and has `tools/realLand.ts`, which cuts Lyngen and Senja too, plan its
  run and write `slopes/`.

To make it again (some ten minutes, and some 5 GB of disk and as much memory):

    python3 -m venv .venv && .venv/bin/pip install rasterio pyproj numpy scipy pyarrow shapely requests
    .venv/bin/python kilpisjarvi/tools/fetch.py
    npm run kilpisjarvi && npm run build && npm run check -- --game kilpisjarvi --only map

What it is made from:

| | From | Licence |
|---|---|---|
| Heights in Norway, and in Finland north of the village, Saana with it: at one metre and two; and how high the trees are there | Kartverket's laser survey, hoydedata.no | CC BY 4.0 |
| Heights in the rest of Finland, at two metres | National Land Survey of Finland, elevation model 2 m, by way of the FUNET archive | CC BY 4.0 |
| Heights in Sweden, at two metres | ArcticDEM v4.1, Polar Geospatial Center, laid over Kartverket's coarse ground there | CC BY 4.0 |
| Where trees stand | ESA WorldCover 2021 | CC BY 4.0 |
| Roads, paths, buildings, lakes, summits | OpenStreetMap contributors and Microsoft, through Overture Maps | ODbL |

All are to be named wherever the land is shown (`.land-credit` in `game.html`, the card in `index.html`). The ODbL asks more: a database made from
its data and given to others, as `kilpisjarvi-roads.json` and `kilpisjarvi-houses.bin` are, is to be offered under the ODbL too.

What is guessed: that every tree is a birch, as nearly all are; how high those are where no laser was flown; what a building looks like. Sweden's
ground is from satellite pictures, and softer than the rest. There is no sea in it, and none is laid (`inland` in `game/realLands.ts`).
