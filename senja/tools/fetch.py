"""
What Senja is made from, fetched and written into `terrain/senja/` (which git ignores), for `npm run senja` to read:

  - Kartverket's laser survey (hoydedata.no, CC BY 4.0), as Lyngen's is: the ground at four metres over all of it, at two over its mountains, at one
    about the run, at sixteen and eighty beyond; and its survey of what stands on the ground, for how high the trees are;
  - ESA WorldCover 2021 at ten metres (CC BY 4.0): where trees stand;
  - Overture Maps (OpenStreetMap and Microsoft's buildings, ODbL): roads, paths, buildings, fields, the island's shore.

  python3 -m venv .venv && .venv/bin/pip install rasterio pyproj numpy scipy pyarrow shapely requests
  .venv/bin/python senja/tools/fetch.py [cover] [things] [heights] [two]     (all of them, in that order, where none is named)
"""
import concurrent.futures as cf, json, math, os, sys, time
from pathlib import Path
import numpy as np, rasterio, requests, shapely
from pyproj import Transformer
from rasterio.transform import from_origin
from rasterio.vrt import WarpedVRT
from rasterio.warp import Resampling
from scipy import ndimage as nd

os.environ.update(GDAL_DISABLE_READDIR_ON_OPEN='EMPTY_DIR', GDAL_HTTP_MULTIPLEX='YES', GDAL_HTTP_MERGE_CONSECUTIVE_RANGES='YES', GDAL_HTTP_MAX_RETRY='5', GDAL_HTTP_RETRY_DELAY='1')
OUT = Path(__file__).resolve().parents[2] / 'terrain/senja'
CRS = 'EPSG:25833'
# The middle of it all, metres east and north, and how the land is laid about it: as `senja/tools/senja.ts` has them.
EAST, NORTH = 604500, 7711500
FAR, BLOCK, WEST, NORTHW, EASTW, SOUTH = 6400, 2560, 11, 2, 5, 20
X0, Z0 = -FAR - WEST * BLOCK, -FAR - NORTHW * BLOCK
ACROSS, DOWN = 2 * FAR // BLOCK + WEST + EASTW, 2 * FAR // BLOCK + NORTHW + SOUTH
TILE, SHEET = 512, 4096
# The country its woods are read over, at ten metres, wider than any of it: west, south, east, north.
BW, BS, BE, BN = 548000, 7620000, 644000, 7744000
SURVEY = 'https://hoydedata.no/arcgis/rest/services/NHM_{0}_25833/ImageServer/exportImage'
RELEASE = 'overturemaps-us-west-2/release/2026-12-16.0/'


def cover():
    """Where trees stand, at ten metres: WorldCover's classes."""
    out = np.zeros(((BN - BS) // 10, (BE - BW) // 10), np.uint8)
    for k in ('N66E015', 'N66E018', 'N69E015', 'N69E018'):
        with rasterio.open(f'/vsicurl/https://esa-worldcover.s3.eu-central-1.amazonaws.com/v200/2021/map/ESA_WorldCover_10m_2021_v200_{k}_Map.tif') as d, WarpedVRT(d, crs=CRS, transform=from_origin(BW, BN, 10, 10), width=out.shape[1], height=out.shape[0], resampling=Resampling.nearest) as v:
            a = v.read(1); out = np.where(out == 0, a, out)
    np.save(OUT / 'cover.npy', out)
    print('cover:', {int(k): round(float(c) / out.size, 3) for k, c in zip(*np.unique(out, return_counts=True))})


def things():
    """Roads, paths, buildings and fields, each in metres east and north, and the shore of the island."""
    import pyarrow.compute as pc, pyarrow.dataset as ds
    from pyarrow.fs import S3FileSystem
    proxy = os.environ.get('HTTPS_PROXY') or os.environ.get('https_proxy')
    s3 = S3FileSystem(anonymous=True, region='us-west-2', **({'proxy_options': proxy.rstrip('/')} if proxy else {}))
    to = Transformer.from_crs(4326, CRS, always_xy=True)
    lon, lat = zip(*[Transformer.from_crs(CRS, 4326, always_xy=True).transform(EAST + x, NORTH - z) for x in (X0, X0 + ACROSS * BLOCK) for z in (Z0, Z0 + DOWN * BLOCK)])
    def read(theme, kind, columns):
        b = lambda k: pc.field('bbox', k)
        rows = ds.dataset(f'{RELEASE}theme={theme}/type={kind}/', filesystem=s3, format='parquet').to_table(columns=columns + ['id', 'geometry'], filter=(b('xmin') < max(lon)) & (b('xmax') > min(lon)) & (b('ymin') < max(lat)) & (b('ymax') > min(lat))).to_pylist()
        for r in rows: r['shape'] = shapely.transform(shapely.from_wkb(r.pop('geometry')), lambda p: np.column_stack(to.transform(p[:, 0], p[:, 1])))
        return sorted(rows, key=lambda r: r['id'])
    def save(name, what): (OUT / name).write_text(json.dumps(what, ensure_ascii=False, separators=(',', ':')))
    with cf.ThreadPoolExecutor(4) as ex:
        land, ways, built, used = (f.result() for f in [ex.submit(read, *q) for q in [
            ('base', 'land', ['class', 'names']), ('transportation', 'segment', ['subtype', 'class', 'subclass', 'names', 'road_surface', 'road_flags', 'width_rules']),
            ('buildings', 'building', ['class', 'subtype']), ('base', 'land_use', ['class'])]])
    name = lambda r: (r['names'] or {}).get('primary')
    isle = max((r['shape'] for r in land if r['class'] == 'island' and name(r) == 'Senja'), key=lambda g: g.area)
    about = isle.buffer(6000); shapely.prepare(about)
    # (The small islands about it with it, Husøy with its village among them; not Dyrøya, nor the mainland.)
    ours = shapely.union_all([isle] + [r['shape'] for r in land if r['class'] in ('island', 'islet') and r['shape'].geom_type.endswith('Polygon') and r['shape'].area < 15e6 and about.contains(r['shape'])])
    ridden = ours.simplify(20).buffer(700); shapely.prepare(ridden)
    tiles = [f'{r}-{c}' for r in range(DOWN * 5) for c in range(ACROSS * 5) if ridden.intersects(shapely.box(EAST + X0 + c * TILE, NORTH - Z0 - (r + 1) * TILE, EAST + X0 + (c + 1) * TILE, NORTH - Z0 - r * TILE))]
    save('tiles.json', tiles); (OUT / 'isle.wkb').write_bytes(shapely.to_wkb(ridden))

    # Roads by what the map calls them. (Senja's are the county's, none a European road; a street or a lane is the municipality's.)
    KIND = {'primary': 'F', 'secondary': 'F', 'tertiary': 'K', 'unclassified': 'K', 'residential': 'K', 'service': 'P', 'track': 'S', 'cycleway': 'G', 'path': 'T'}
    WIDE = {'primary': 6.5, 'secondary': 5.5, 'tertiary': 4.5, 'unclassified': 4.5, 'residential': 4.5, 'service': 3.2, 'track': 3.2, 'cycleway': 2.4, 'path': 0.9}
    roads = []
    for r in ways:
        c = r['class']
        if r['subtype'] != 'road' or c not in KIND or r['subclass'] in ('driveway', 'parking_aisle') or not ridden.intersects(r['shape']): continue
        g, long = r['shape'], r['shape'].length
        if c == 'path' and long < 250: continue
        # (A road's surface, and where it is a bridge or a tunnel, are told along parts of it: cut where any of them changes.)
        surface, flags = r['road_surface'] or [], r['road_flags'] or []
        at = sorted({0.0, 1.0, *(v for q in surface + flags for v in (q['between'] or []))})
        for a, b in zip(at, at[1:]):
            if (b - a) * long < 1: continue
            m = (a + b) / 2; on = lambda q: not q['between'] or q['between'][0] <= m <= q['between'][1]
            is_ = {v for q in flags if on(q) for v in q['values']}; of = next((q['value'] for q in surface if on(q)), None)
            if 'is_tunnel' in is_ and (KIND[c] in 'TPSG' or (b - a) * long < 40): is_.discard('is_tunnel')
            line = shapely.ops.substring(g, a, b, normalized=True) if (a, b) != (0.0, 1.0) else g
            broad = next((w['value'] for w in r['width_rules'] or [] if w['value'] > 2.5), WIDE[c])
            roads.append({'kind': KIND[c], 'paved': of in ('paved', 'paving_stones') or (of is None and c in ('primary', 'secondary')), 'bridge': 'is_bridge' in is_, 'tunnel': 'is_tunnel' in is_, 'width': min(9, broad), 'name': name(r) or '', 'points': [[round(x, 2), round(y, 2)] for x, y in line.coords]})
    save('roads.json', roads)

    # A building by the map's word for it, or by its size where it has none; as long, as broad and lying as it does.
    IS = {**dict.fromkeys(('house', 'detached', 'semidetached_house', 'farm', 'residential', 'terrace', 'bungalow', 'dormitory'), 'home'), **dict.fromkeys(('cabin', 'hut', 'static_caravan'), 'cabin'), **dict.fromkeys(('barn', 'cowshed', 'stable', 'sty'), 'barn'),
          **dict.fromkeys(('garage', 'garages', 'shed', 'boathouse', 'carport', 'service', 'toilets', 'bunker', 'roof', 'farm_auxiliary', 'outbuilding', 'guardhouse', 'transformer_tower'), 'shed'), **dict.fromkeys(('church', 'chapel', 'religious'), 'church')}
    houses = []
    for r in built:
        if not r['shape'].intersects(ridden) or r['shape'].area < 9: continue
        q = shapely.minimum_rotated_rectangle(r['shape']); p = np.array(q.exterior.coords)[:3]; e = [p[1] - p[0], p[2] - p[1]]; l = [float(np.hypot(*v)) for v in e]; k = int(l[1] > l[0])
        area = r['shape'].area; c = q.centroid; kind = IS.get(r['class']) or ('hall' if r['class'] else 'shed' if area < 45 else 'home' if area < 240 else 'hall')
        if kind == 'shed' and area > 160: kind = 'barn'
        houses.append({'id': r['id'], 'at': [round(c.x, 2), round(c.y, 2)], 'kind': kind, 'boat': r['class'] == 'boathouse', 'long': round(l[k], 1), 'broad': round(area / l[k], 1), 'way': round(math.atan2(-e[k][1], e[k][0]), 3)})
    save('houses.json', houses)
    fields = [{'id': r['id'], 'farm': 24 if r['class'] == 'farmland' else 25, 'rings': [[round(v, 1) for p in ring.coords for v in p] for g in getattr(r['shape'], 'geoms', [r['shape']]) for ring in [g.exterior, *g.interiors]]}
              for r in used if r['class'] in ('farmland', 'meadow') and r['shape'].geom_type.endswith('Polygon') and r['shape'].intersects(ridden)]
    save('fields.json', fields)
    print(f'{len(tiles)} tiles; {len(roads)} pieces of road; {len(houses)} buildings; {len(fields)} fields')


# ------------------------------------------------------------------------------------------------------------------------ heights
_kept = {}
def kept(name):
    if name not in _kept: _kept[name] = np.load(OUT / f'{name}.npy', mmap_mode='r')
    return _kept[name]


def from_ten(grid, west, north, cell, w, h, order):
    """The grid at ten metres at the points of another, its first point's middle at `west`, `north`."""
    j, i = (BN - (north - cell * np.arange(h))) / 10 - 0.5, (west + cell * np.arange(w) - BW) / 10 - 0.5
    j0, i0 = max(0, int(j[0]) - 6), max(0, int(i[0]) - 6); part = np.array(grid[j0:int(j[-1]) + 8, i0:int(i[-1]) + 8])
    return nd.map_coordinates(part, np.meshgrid(j - j0, i - i0, indexing='ij'), order=order, mode='nearest')


web = requests.Session()
def survey(west, north, cell, w, h, what='DTM'):
    """The laser survey at a grid's points, its first at `west`, `north`: the ground (`DTM`), or what stands on it (`DOM`). A sheet at a time, not many at once: the server stops answering otherwise."""
    out = np.zeros((h, w), np.float32); n = 2048
    for j in range(0, h, n):
        for i in range(0, w, n):
            a, b = min(n, w - i), min(n, h - j); W, N = west + i * cell - cell / 2, north - j * cell + cell / 2
            for k in range(7):
                try:
                    q = web.get(SURVEY.format(what), timeout=120, params={'bbox': f'{W},{N - b * cell},{W + a * cell},{N}', 'bboxSR': 25833, 'imageSR': 25833, 'size': f'{a},{b}', 'format': 'tiff', 'pixelType': 'F32', 'interpolation': 'RSP_BilinearInterpolation', 'f': 'image'}); q.raise_for_status()
                    with rasterio.MemoryFile(q.content) as m, m.open() as d:
                        if (d.width, d.height) != (a, b) or abs(d.transform.c - W) > 0.01 or abs(d.transform.f - N) > 0.01: raise ValueError(f'a sheet laid otherwise than asked: {d.transform}')
                        y = d.read(1)
                    break
                except (requests.RequestException, rasterio.errors.RasterioError):
                    if k == 6: raise
                    time.sleep(3 * (k + 1))
            # (Out where nothing was flown, open sea.)
            out[j:j + b, i:i + a] = np.where(np.isfinite(y) & (np.abs(y) < 3000), y, 0)
    return out


def tiff(file, data, west, north, cell):
    """As the game's own reader has them (`survey.ts`): one band of floats, in tiles, packed; the first point's middle at `west`, `north`."""
    file.parent.mkdir(parents=True, exist_ok=True); part = file.with_suffix('.part')
    with rasterio.open(part, 'w', driver='GTiff', width=data.shape[1], height=data.shape[0], count=1, dtype='float32', crs=CRS, transform=from_origin(west - cell / 2, north + cell / 2, cell, cell), tiled=True, blockxsize=512, blockysize=512, compress='lzw', predictor=1) as d: d.write(data.astype(np.float32), 1)
    part.rename(file)


def heights():
    """All of it at four metres, the country at sixteen and eighty, the land about the run at one, and the woods."""
    w, h = ACROSS * BLOCK // 4 + 1, DOWN * BLOCK // 4 + 1; west, north = EAST + X0, NORTH - Z0; o = 7 * BLOCK
    four = survey(west, north, 4, w, h); tiff(OUT / 'dtm4.tif', four, west, north, 4)
    print('at four metres:', four.shape, 'highest', float(four.max()), flush=True)
    tiff(OUT / 'dtm16_far.tif', survey(EAST - 10240, NORTH + 10240, 16, 1281, 1281), EAST - 10240, NORTH + 10240, 16)
    tiff(OUT / 'dtm80_ring_s.tif', survey(west - o, north + o, 80, (ACROSS * BLOCK + 2 * o) // 80 + 1, (DOWN * BLOCK + 2 * o) // 80 + 1), west - o, north + o, 80)
    for r in range(4):
        for c in range(4):
            W, N = EAST - 4096 + c * 2048 + 0.5, NORTH + 4096 - r * 2048 - 0.5
            tiff(OUT / f'dtm1_r{r}c{c}.tif', survey(W, N, 1, 2048, 2048), W, N, 1)
    print('at a metre about the run', flush=True)
    woods(four, west, north)


def woods(four, west, north):
    """The woods in squares of sixteen metres: how much of each is under trees, and how high they are, by how far what the survey saw first stands over the ground."""
    w, h = ACROSS * BLOCK // 16, DOWN * BLOCK // 16; W, N = west + 8, north - 8; c = (np.load(OUT / 'cover.npy', mmap_mode='r') == 10).astype(np.float32)
    share = from_ten(nd.uniform_filter(c, 2), W, N, 16, w, h, 1); d = four[2::4, 2::4][:h, :w]
    over = survey(west, north, 4, w * 4, h * 4, 'DOM') - four[:h * 4, :w * 4]
    # (The higher of its sixteen points, not the highest, which may be a mast or a cliff's edge; and over that a little, each being the mean of the crowns about it.)
    tall = np.clip(np.partition(over.reshape(h, 4, w, 4).swapaxes(1, 2).reshape(h, w, 16), 13, axis=2)[..., 13] * 1.15, 1.5, 24)
    on = (share > 0.25) & (d > 0.6)
    tiff(OUT / 'woods_share.tif', np.where(on, share, 0), W, N, 16); tiff(OUT / 'woods_high.tif', np.where(on, tall, 0), W, N, 16)
    print(f'woods on {on.sum() / (d > 0.6).sum():.0%} of the land, {np.median(tall[on]):.1f} m high in the middling, {np.percentile(tall[on], 95):.1f} the highest twentieth', flush=True)


def two():
    """At two metres, in sheets of eight tiles by eight, the island's mountains: where it is low and even four say as much."""
    tiles = {tuple(map(int, t.split('-'))) for t in json.loads((OUT / 'tiles.json').read_text())}; done = 0
    with rasterio.open(OUT / 'dtm4.tif') as f: four = f.read(1)[::4, ::4]
    for R in range(-(-DOWN * 5 // 8)):
        for C in range(-(-ACROSS * 5 // 8)):
            if not any((r, c) in tiles for r in range(R * 8, R * 8 + 8) for c in range(C * 8, C * 8 + 8)): continue
            m = SHEET // 16; W, N, n, file = EAST + X0 + C * SHEET - 16, NORTH - Z0 - R * SHEET + 16, SHEET // 2 + 17, OUT / f'two/dtm2_r{R}c{C}.tif'
            if four[R * m:R * m + m, C * m:C * m + m].max() <= 250: continue
            done += 1
            if not file.exists(): tiff(file, survey(W, N, 2, n, n), W, N, 2)
    print(done, 'sheets at two metres')


if __name__ == '__main__':
    import shapely.ops
    OUT.mkdir(parents=True, exist_ok=True); all_ = [cover, things, heights, two]
    for f in [f for f in all_ if f.__name__ in sys.argv[1:]] or all_: f()
