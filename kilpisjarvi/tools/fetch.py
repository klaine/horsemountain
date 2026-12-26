"""
What the land about Kilpisjärvi is made from, fetched and written into `terrain/kilpisjarvi/` (which git ignores), for `npm run kilpisjarvi` to read.
Three countries meet in it, and no one survey has all of it:

  - Kartverket's laser survey (hoydedata.no, CC BY 4.0), as Lyngen's and Senja's is: all of the Norwegian part, and, reaching over the border, Finland's
    north of the village with Saana itself. Where it was not flown the same service answers with coarser ground, ten metres to a point in Finland and
    fifty in Sweden: what stands on the ground (`DOM`) it has only where it was flown, and so says which is which;
  - the National Land Survey of Finland's ground at two metres (Maanmittauslaitos, CC BY 4.0), as the FUNET archive carries it: the rest of Finland;
  - ArcticDEM v4.1 at two metres (Polar Geospatial Center, CC BY 4.0), from satellite pictures: Sweden, whose own survey asks for an account;
  - ESA WorldCover 2021 at ten metres (CC BY 4.0): where trees stand;
  - Overture Maps (OpenStreetMap and Microsoft's buildings, ODbL): roads, paths, buildings, lakes, summits, Sweden's border.

ArcticDEM sees the tops of trees and of houses, and guesses on faces it saw badly: it is laid on the coarser ground as a difference from it, only where
its own measure of error is small and nothing stands. Over a lake it has noise: a lake is laid flat.

  python3 -m venv .venv && .venv/bin/pip install rasterio pyproj numpy scipy pyarrow shapely requests
  .venv/bin/python kilpisjarvi/tools/fetch.py [cover] [things] [raw] [finland] [heights]     (all of them, in that order, where none is named)
"""
import concurrent.futures as cf, json, math, os, sys, time
from pathlib import Path
import numpy as np, rasterio, requests, shapely, shapely.ops
from pyproj import Transformer
from rasterio.features import rasterize
from rasterio.transform import from_origin
from rasterio.vrt import WarpedVRT
from rasterio.warp import Resampling
from scipy import ndimage as nd

os.environ.update(GDAL_DISABLE_READDIR_ON_OPEN='EMPTY_DIR', GDAL_HTTP_MULTIPLEX='YES', GDAL_HTTP_MERGE_CONSECUTIVE_RANGES='YES', GDAL_HTTP_MAX_RETRY='5', GDAL_HTTP_RETRY_DELAY='1')
OUT = Path(__file__).resolve().parents[2] / 'terrain/kilpisjarvi'
CRS = 'EPSG:25833'
# The far land's middle, metres east and north, and how the land is laid about it: as `kilpisjarvi/tools/kilpisjarvi.ts` has them. Saana's summit is
# 1280 m east and south of it, and so in the very middle of the 25.6 km.
EAST, NORTH = 732070, 7671560
FAR, BLOCK, WEST, NORTHW, EASTW, SOUTH = 6400, 2560, 2, 2, 3, 3
X0, Z0 = -FAR - WEST * BLOCK, -FAR - NORTHW * BLOCK
SIDE = 2 * FAR + (WEST + EASTW) * BLOCK
SHEET = 4096
# All of it at two metres, and so many points more on every side: a point of it on every corner of the land's squares.
PAD = 64; N2 = SIDE // 2 + 1 + 2 * PAD; W2, T2 = EAST + X0 - 2 * PAD, NORTH - Z0 + 2 * PAD
# The country its woods are read over, at ten metres, wider than any of it: west, south, east, north.
BW, BS, BE, BN = 716000, 7653000, 751000, 7688000
SURVEY = 'https://hoydedata.no/arcgis/rest/services/NHM_{0}_25833/ImageServer/exportImage'
ARCTIC = '/vsicurl/https://pgc-opendata-dems.s3.us-west-2.amazonaws.com/arcticdem/mosaics/v4.1/2m/{0}/{0}_{1}_2m_v4.1_{2}.tif'
SHEETS = [('31_61', '1_2'), ('31_61', '2_2'), ('31_62', '1_1'), ('31_62', '2_1')]
FINNISH = 'https://www.nic.funet.fi/index/geodata/mml/dem2m/2008_latest/{0}/{1}/{2}.tif'
FINNISH_SHEETS = '''W3323F W3323H W3324D W3324E W3324F W3324G W3324H W3341B W3341D W3342A W3342B W3342C W3342D
                    W3413C W3413E W3413F W3413G W3431A W3431B W3431C W3431D W3432A W3432C'''.split()
RELEASE = 'overturemaps-us-west-2/release/2026-12-16.0/'


def cover():
    """Where trees stand, at ten metres: WorldCover's classes."""
    out = np.zeros(((BN - BS) // 10, (BE - BW) // 10), np.uint8)
    for k in ('N66E018', 'N66E021', 'N69E018', 'N69E021'):
        with rasterio.open(f'/vsicurl/https://esa-worldcover.s3.eu-central-1.amazonaws.com/v200/2021/map/ESA_WorldCover_10m_2021_v200_{k}_Map.tif') as d, WarpedVRT(d, crs=CRS, transform=from_origin(BW, BN, 10, 10), width=out.shape[1], height=out.shape[0], resampling=Resampling.nearest) as v:
            a = v.read(1); out = np.where(out == 0, a, out)
    np.save(OUT / 'cover.npy', out)
    print('cover:', {int(k): round(float(c) / out.size, 3) for k, c in zip(*np.unique(out, return_counts=True))})


def things():
    """Roads, paths, buildings, lakes and summits, each in metres east and north."""
    import pyarrow.compute as pc, pyarrow.dataset as ds
    from pyarrow.fs import S3FileSystem
    proxy = os.environ.get('HTTPS_PROXY') or os.environ.get('https_proxy')
    s3 = S3FileSystem(anonymous=True, region='us-west-2', **({'proxy_options': proxy.rstrip('/')} if proxy else {}))
    to = Transformer.from_crs(4326, CRS, always_xy=True)
    lon, lat = zip(*[Transformer.from_crs(CRS, 4326, always_xy=True).transform(EAST + x, NORTH - z) for x in (X0, X0 + SIDE) for z in (Z0, Z0 + SIDE)])
    def read(theme, kind, columns):
        b = lambda k: pc.field('bbox', k)
        rows = ds.dataset(f'{RELEASE}theme={theme}/type={kind}/', filesystem=s3, format='parquet').to_table(columns=columns + ['id', 'geometry'], filter=(b('xmin') < max(lon)) & (b('xmax') > min(lon)) & (b('ymin') < max(lat)) & (b('ymax') > min(lat))).to_pylist()
        for r in rows: r['shape'] = shapely.transform(shapely.from_wkb(r.pop('geometry')), lambda p: np.column_stack(to.transform(p[:, 0], p[:, 1])))
        return sorted(rows, key=lambda r: r['id'])
    def save(name, what): (OUT / name).write_text(json.dumps(what, ensure_ascii=False, separators=(',', ':')))
    with cf.ThreadPoolExecutor(6) as ex:
        land, ways, built, water, areas, places = (f.result() for f in [ex.submit(read, *q) for q in [
            ('base', 'land', ['class', 'names', 'elevation']), ('transportation', 'segment', ['subtype', 'class', 'subclass', 'names', 'road_surface', 'road_flags', 'width_rules']),
            ('buildings', 'building', ['class', 'subtype', 'names']), ('base', 'water', ['subtype', 'class', 'names']), ('divisions', 'division_area', ['subtype', 'country', 'class']), ('divisions', 'division', ['subtype', 'class', 'names'])]])
    name = lambda r: (r['names'] or {}).get('primary')
    ridden = shapely.box(EAST + X0, NORTH - Z0 - SIDE, EAST + X0 + SIDE, NORTH - Z0); shapely.prepare(ridden)
    save('peaks.json', [{'name': name(r), 'class': r['class'], 'high': r['elevation'], 'at': [round(r['shape'].centroid.x), round(r['shape'].centroid.y)]} for r in land if name(r) and r['class'] in ('peak', 'hill', 'mountain_range', 'ridge', 'cliff', 'valley', 'plateau') and ridden.intersects(r['shape'])]
         + [{'name': name(r), 'class': f"place {r['class']}", 'high': None, 'at': [round(r['shape'].centroid.x), round(r['shape'].centroid.y)]} for r in places if name(r) and ridden.intersects(r['shape'])])
    sweden = [r['shape'] for r in areas if r['country'] == 'SE' and r['subtype'] == 'country']
    (OUT / 'sweden.wkb').write_bytes(shapely.to_wkb(shapely.union_all(sweden).intersection(ridden.buffer(4000))))
    lakes = [r for r in water if r['shape'].geom_type.endswith('Polygon') and r['subtype'] not in ('ocean', 'river', 'stream', 'physical') and r['shape'].area > 900 and r['shape'].distance(ridden.centroid) < 40000]
    (OUT / 'lakes.wkb').write_bytes(shapely.to_wkb(shapely.MultiPolygon([p for r in lakes for p in getattr(r['shape'], 'geoms', [r['shape']])])))
    save('lakes.json', sorted(({'name': name(r), 'area': round(r['shape'].area / 1e6, 2), 'at': [round(r['shape'].centroid.x), round(r['shape'].centroid.y)]} for r in lakes if name(r)), key=lambda r: -r['area'])[:40])

    # Roads by what the map calls them: the one great road here is the E8, Finland's highway 21, from the south along the lake and over into Norway.
    KIND = {'trunk': 'E', 'primary': 'F', 'secondary': 'F', 'tertiary': 'K', 'unclassified': 'K', 'residential': 'K', 'service': 'P', 'track': 'S', 'cycleway': 'G', 'path': 'T', 'footway': 'T'}
    WIDE = {'trunk': 7.5, 'primary': 7, 'secondary': 5.5, 'tertiary': 4.5, 'unclassified': 4.5, 'residential': 4.5, 'service': 3.2, 'track': 3.2, 'cycleway': 2.4, 'path': 0.9, 'footway': 0.9}
    roads = []
    for r in ways:
        c = r['class']
        if r['subtype'] != 'road' or c not in KIND or r['subclass'] in ('driveway', 'parking_aisle', 'sidewalk', 'crosswalk') or not ridden.intersects(r['shape']): continue
        g, long = r['shape'], r['shape'].length
        if c in ('path', 'footway') and long < 250: continue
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
            roads.append({'kind': KIND[c], 'paved': of in ('paved', 'paving_stones') or (of is None and c in ('trunk', 'primary', 'secondary')), 'bridge': 'is_bridge' in is_, 'tunnel': 'is_tunnel' in is_, 'width': min(9, broad), 'name': name(r) or '', 'points': [[round(x, 2), round(y, 2)] for x, y in line.coords]})
    save('roads.json', roads)

    # A building by the map's word for it, or by its size where it has none; as long, as broad and lying as it does.
    IS = {**dict.fromkeys(('house', 'detached', 'semidetached_house', 'farm', 'residential', 'terrace', 'bungalow', 'dormitory'), 'home'), **dict.fromkeys(('cabin', 'hut', 'static_caravan'), 'cabin'), **dict.fromkeys(('barn', 'cowshed', 'stable', 'sty'), 'barn'),
          **dict.fromkeys(('garage', 'garages', 'shed', 'boathouse', 'carport', 'service', 'toilets', 'bunker', 'roof', 'farm_auxiliary', 'outbuilding', 'guardhouse', 'transformer_tower'), 'shed'), **dict.fromkeys(('church', 'chapel', 'religious'), 'church')}
    houses = []
    for r in built:
        if not r['shape'].intersects(ridden) or r['shape'].area < 9: continue
        q = shapely.minimum_rotated_rectangle(r['shape']); p = np.array(q.exterior.coords)[:3]; e = [p[1] - p[0], p[2] - p[1]]; l = [float(np.hypot(*v)) for v in e]; k = int(l[1] > l[0])
        area = r['shape'].area; c = q.centroid; kind = IS.get(r['class']) or ('hall' if r['class'] else 'shed' if area < 30 else 'cabin' if area < 90 else 'home' if area < 240 else 'hall')
        if kind == 'shed' and area > 160: kind = 'barn'
        houses.append({'id': r['id'], 'at': [round(c.x, 2), round(c.y, 2)], 'kind': kind, 'boat': r['class'] == 'boathouse', 'long': round(l[k], 1), 'broad': round(area / l[k], 1), 'way': round(math.atan2(-e[k][1], e[k][0]), 3)})
    save('houses.json', houses)
    print(f'{len(roads)} pieces of road; {len(houses)} buildings; {len(lakes)} lakes; Sweden on {shapely.union_all(sweden).intersection(ridden).area / ridden.area:.0%}')


# ------------------------------------------------------------------------------------------------------------------------ heights
def from_ten(grid, west, north, cell, w, h, order):
    """The grid at ten metres at the points of another, its first point's middle at `west`, `north`."""
    j, i = (BN - (north - cell * np.arange(h))) / 10 - 0.5, (west + cell * np.arange(w) - BW) / 10 - 0.5
    j0, i0 = max(0, int(j[0]) - 6), max(0, int(i[0]) - 6); part = np.array(grid[j0:int(j[-1]) + 8, i0:int(i[-1]) + 8])
    return nd.map_coordinates(part, np.meshgrid(j - j0, i - i0, indexing='ij'), order=order, mode='nearest')


web = requests.Session()
def survey(west, north, cell, w, h, what='DTM'):
    """The survey at a grid's points, its first at `west`, `north`: the ground (`DTM`), or what stands on it (`DOM`, nought where no laser was flown). A sheet at a time, not many at once: the server stops answering otherwise."""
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
            out[j:j + b, i:i + a] = np.where(np.isfinite(y) & (np.abs(y) < 3000), y, 0)
    return out


def arctic(asked):
    """ArcticDEM on a sheet of the grid at two metres; -9999 where it has nothing."""
    what, j, i, h, w = asked; out = np.full((h, w), -9999, np.float32); e = [W2 + 2 * i - 1, T2 - 2 * j + 1]
    box = Transformer.from_crs(CRS, 3413, always_xy=True).transform_bounds(e[0], e[1] - h * 2, e[0] + w * 2, e[1])
    for s, q in SHEETS:
        # (A sheet: the first number of its name its row, 100 km each, the second its column; quartered.)
        top, left = -4000000 + (int(s[:2]) - 1) * 100000 + (int(q[0]) - 1) * 50000, -4000000 + (int(s[3:]) - 1) * 100000 + (int(q[2]) - 1) * 50000
        if box[0] > left + 50100 or box[2] < left - 100 or box[1] > top + 50100 or box[3] < top - 100: continue
        # (Once in some hundred times the network drops one: asked for again.)
        for k in range(6):
            try:
                with rasterio.open(ARCTIC.format(s, q, what)) as d, WarpedVRT(d, crs=CRS, transform=from_origin(*e, 2, 2), width=w, height=h, nodata=-9999, resampling=Resampling.bilinear if what == 'mad' else Resampling.cubic) as v: a = v.read(1)
                break
            except rasterio.errors.RasterioError:
                if k == 5: raise
                time.sleep(2 * (k + 1))
        out = np.where(out == -9999, a, out)
    return asked, out


def raw():
    """What the services have, as they have it, over all of it: kept, so that putting it together can be tried again."""
    def one(name, make):
        if not (OUT / f'{name}.npy').exists(): np.save(OUT / 'part.npy', make()); (OUT / 'part.npy').rename(OUT / f'{name}.npy')
        print(name, flush=True)
    one('nhm2', lambda: survey(W2, T2, 2, N2, N2)); one('dom4', lambda: survey(W2, T2, 4, N2 // 2 + 1, N2 // 2 + 1, 'DOM'))
    def sheets(what):
        out = np.zeros((N2, N2), np.float32); n = 1024
        with cf.ProcessPoolExecutor(6) as ex:
            for (_, j, i, h, w), a in ex.map(arctic, [(what, j, i, min(n, N2 - j), min(n, N2 - i)) for j in range(0, N2, n) for i in range(0, N2, n)]): out[j:j + h, i:i + w] = a
        return out
    one('arc2', lambda: sheets('dem')); one('mad2', lambda: sheets('mad'))


def tiff(file, data, west, north, cell):
    """As the game's own reader has them (`survey.ts`): one band of floats, in tiles, packed; the first point's middle at `west`, `north`."""
    file.parent.mkdir(parents=True, exist_ok=True); part = file.with_suffix('.part')
    with rasterio.open(part, 'w', driver='GTiff', width=data.shape[1], height=data.shape[0], count=1, dtype='float32', crs=CRS, transform=from_origin(west - cell / 2, north + cell / 2, cell, cell), tiled=True, blockxsize=512, blockysize=512, compress='lzw', predictor=1) as d: d.write(data.astype(np.float32), 1)
    part.rename(file)


def finland():
    """The National Land Survey of Finland's ground at two metres, in its own sheets, on the grid of all the rest."""
    (OUT / 'mml').mkdir(exist_ok=True)
    def sheet(of):
        file = OUT / f'mml/{of}.tif'
        if not file.exists(): q = requests.get(FINNISH.format(of[:2], of[:3], of), timeout=120); q.raise_for_status(); file.write_bytes(q.content)
        return file
    with cf.ThreadPoolExecutor(3) as ex: sheets = list(ex.map(sheet, FINNISH_SHEETS))
    out = np.full((N2, N2), np.nan, np.float32); n = 2048
    for f in sheets:
        with rasterio.open(f) as d, WarpedVRT(d, crs=CRS, transform=from_origin(W2 - 1, T2 + 1, 2, 2), width=N2, height=N2, nodata=-9999, resampling=Resampling.bilinear) as v:
            for j in range(0, N2, n):
                a = v.read(1, window=((j, min(N2, j + n)), (0, N2))); g = out[j:j + n]; g[:] = np.where(np.isnan(g) & (a > -900) & (a < 3000), a, g)
    np.save(OUT / 'fin2.npy', out); print(f'the Finnish survey on {np.isfinite(out).mean():.0%} of it')


ease = lambda lo, hi, t: np.clip((t - lo) / (hi - lo), 0, 1)
def ground():
    """All of the land at two metres: each survey where it is the best there is, passing over into the next across some eighty metres."""
    at = from_origin(W2 - 1, T2 + 1, 2, 2); shape = (N2, N2)
    lakes = list(shapely.from_wkb((OUT / 'lakes.wkb').read_bytes()).geoms); numbers = rasterize([(g, k + 1) for k, g in enumerate(lakes)], shape, transform=at, dtype=np.int32)
    sweden = rasterize([shapely.from_wkb((OUT / 'sweden.wkb').read_bytes())], shape, transform=at).astype(bool)
    d = np.load(OUT / 'nhm2.npy'); up = lambda a: np.repeat(np.repeat(a, 2, 0), 2, 1)[:N2, :N2]
    # (Holes of a few points in what was flown, water mostly, are no edge of it.)
    flown = up(nd.binary_opening(nd.binary_closing(np.pad(np.load(OUT / 'dom4.npy') > 0, 12, mode='edge'), iterations=8), iterations=4)[12:-12, 12:-12])
    laser = ease(4, 44, nd.distance_transform_edt(flown).astype(np.float32))
    a, m = np.load(OUT / 'arc2.npy'), np.load(OUT / 'mad2.npy'); none = (a < -9000) | (m < 0)
    # ArcticDEM's heights are over the ellipsoid: how far that stands over the sea's level, a smooth surface through what it is off by on even open ground that was flown.
    c = from_ten(np.load(OUT / 'cover.npy'), W2, T2, 2, N2, N2, 0); s = np.s_[::16, ::16]; gy, gx = np.gradient(d[s], 32)
    ok = flown[s] & ~none[s] & (m[s] < 0.6) & (np.hypot(gx, gy) < 0.3) & (c[s] != 10) & (numbers[s] == 0); y, x = np.nonzero(ok); u, v = x * 16 / N2 - 0.5, y * 16 / N2 - 0.5; r = (a[s] - d[s])[ok]; keep = np.abs(r - np.median(r)) < 4; A = np.column_stack([np.ones_like(u), u, v])
    for _ in range(6): k = np.linalg.lstsq(A[keep], r[keep], rcond=None)[0]; e = r - A @ k; keep = np.abs(e) < 2.5 * 1.48 * np.median(np.abs(e[keep]))
    print(f'ArcticDEM stands {k[0]:.2f} m over the sea\'s level in the middle, {k[1]:.2f} more to the east and {k[2]:.2f} to the south; {np.median(np.abs(e)):.2f} m off it in the middling, by {keep.sum()} points', flush=True)
    line = np.linspace(-0.5, 0.5, N2, dtype=np.float32); r = nd.median_filter(a, 3) - (k[0] + k[1] * line[None, :] + k[2] * line[:, None]) - d; r[none] = 0; del a
    houses = json.loads((OUT / 'houses.json').read_text()); stand = rasterize([shapely.Point(o['at']).buffer(0.62 * math.hypot(o['long'], o['broad']) + 4) for o in houses], shape, transform=at).astype(bool)
    trees = nd.binary_dilation(c == 10, iterations=4); del c
    gy, gx = np.gradient(nd.gaussian_filter(d, 3), 2); steep = np.degrees(np.arctan(np.hypot(gx, gy))); del gy, gx
    # (Sweden's ground is at fifty metres to a point, and off by far more on its steeps than Finland's: there ArcticDEM is let stray further from it, and is had even among the trees, smoothed, and brought down by about their height.)
    among = nd.gaussian_filter((sweden & trees).astype(np.float32), 5); r = r * (1 - among) + (nd.gaussian_filter(r, 6) - 1.2) * among; del among
    sure = (1 - ease(1.5, 4, m)) * np.where(sweden, 1 - ease(45, 70, np.abs(r)), (1 - ease(9, 18, np.abs(r))) * (1 - ease(50, 60, steep))); del steep, m
    sure[none | (trees & ~sweden) | stand] = 0
    # (Let go of over some metres, and only inward, all of it gone by the edge: let go of less far in, each edge was a ledge in the snow.)
    sure = np.minimum(sure, nd.gaussian_filter(nd.minimum_filter(sure, 15), 3)).astype(np.float32)
    # (And what is not to be trusted in Sweden, its waters mostly, off its coarse ground by as much as what lies about it is: left on that ground, each tarn had a bank round it.)
    much = nd.gaussian_filter(sure, 20); about = nd.gaussian_filter(sure * r, 20) / np.maximum(much, 1e-4) * ease(0, 0.02, much); del much
    y = d + sure * r + np.where(sweden, (1 - sure) * about, 0); del about; print(f'flown {flown.mean():.0%}; of the rest ArcticDEM is had on {(sure[~flown] > 0.5).mean():.0%}, {np.abs(r[~flown & ~sweden]).mean():.2f} m from Finland\'s ground there and {np.abs(r[~flown & sweden]).mean():.2f} from Sweden\'s', flush=True); del r, sure
    if (OUT / 'fin2.npy').exists():
        f = np.load(OUT / 'fin2.npy'); there = np.isfinite(f) & ~sweden; w = ease(4, 44, nd.distance_transform_edt(there).astype(np.float32)); off = (f - d)[there & flown & (numbers == 0)]
        print(f'the Finnish survey against the Norwegian, where both are: {np.median(off):.2f} m, {1.48 * np.median(np.abs(off - np.median(off))):.2f} about that', flush=True)
        y = np.where(w > 0, y * (1 - w) + np.nan_to_num(f) * w, y); del f
    y = y * (1 - laser) + d * laser
    # (A lake at the level most of it lies at by all this together: by the ground at fifty metres alone, Sweden's tarns stood in rims of their own or on them.)
    ids = np.arange(1, len(lakes) + 1); level = nd.labeled_comprehension(y, numbers, ids, lambda q: float(np.median(q)), np.float32, np.nan); inside = numbers > 0; deep = nd.distance_transform_edt(inside).astype(np.float32); w = ease(0, 6, deep)
    flat = np.concatenate([[0], np.nan_to_num(level)])[numbers].astype(np.float32); hold = inside & (np.abs(y - flat) < 12); y = np.where(hold, y * (1 - w) + flat * w, y)
    return y.astype(np.float32), flown, laser, np.where(inside, flat, 0)


def at_one(two, laser, west, north, n):
    """The land at a metre: the survey's own where it was flown, elsewhere that at two, evenly between its points."""
    j, i = (T2 - (north - np.arange(n))) / 2, (west + np.arange(n) - W2) / 2; a, b = int(j[0]) - 4, int(i[0]) - 4; s = np.s_[a:int(j[-1]) + 6, b:int(i[-1]) + 6]; g = np.meshgrid(j - a, i - b, indexing='ij')
    y, w = nd.map_coordinates(two[s], g, order=3, mode='nearest'), nd.map_coordinates(laser[s], g, order=1, mode='nearest')
    return np.where(w > 0, y * (1 - w) + survey(west, north, 1, n, n) * w, y) if w.max() > 0 else y


def heights():
    """All of it at two and at four metres, the country at sixteen and eighty, the land about the run at one, and the woods."""
    y, flown, laser, lakes = ground(); p = PAD; n = SIDE // 16
    tiff(OUT / 'lakes.tif', lakes[p + 4:p + 4 + n * 8:8, p + 4:p + 4 + n * 8:8], EAST + X0 + 8, NORTH - Z0 - 8, 16)
    tiff(OUT / 'dtm4.tif', nd.gaussian_filter(y, 0.6)[p:-p:2, p:-p:2], EAST + X0, NORTH - Z0, 4)
    m = SHEET // 2; count = -(-SIDE // SHEET); big = np.pad(y, ((0, m), (0, m)), mode='edge')
    for R in range(count):
        for C in range(count): tiff(OUT / f'two/dtm2_r{R}c{C}.tif', big[p - 8 + R * m:p + R * m + m + 9, p - 8 + C * m:p + C * m + m + 9], EAST + X0 + C * SHEET - 16, NORTH - Z0 - R * SHEET + 16, 2)
    # (Each point the mean of the ground it stands for.)
    o = (-10240 - X0) // 2 + p; tiff(OUT / 'dtm16_far.tif', nd.uniform_filter(y, 7)[o:o + 10241:8, o:o + 10241:8], EAST - 10240, NORTH + 10240, 16)
    o = 9 * BLOCK; w = (SIDE + 2 * o) // 80 + 1; ring = survey(EAST + X0 - o, NORTH - Z0 + o, 80, w, w); q, n = o // 80, SIDE // 80 + 1; ring[q:q + n, q:q + n] = nd.uniform_filter(y, 39)[p:-p:40, p:-p:40]
    tiff(OUT / 'dtm80_ring_s.tif', ring, EAST + X0 - o, NORTH - Z0 + o, 80)
    for r in range(4):
        for c in range(4):
            W, N = EAST - 4096 + c * 2048 + 0.5, NORTH + 4096 - r * 2048 - 0.5; tiff(OUT / f'dtm1_r{r}c{c}.tif', at_one(y, laser, W, N, 2048), W, N, 1)
    print('written: highest', float(y.max()), 'lowest', float(y.min()), flush=True); woods(y, flown)


def woods(y, flown):
    """The woods in squares of sixteen metres: how much of each is under trees, and how high they are: where a laser was flown, by how far what it saw first stands over the ground."""
    n = SIDE // 16; W, N = EAST + X0 + 8, NORTH - Z0 - 8; p = PAD // 2; c = (np.load(OUT / 'cover.npy') == 10).astype(np.float32); squares = lambda a: a[p:p + n * 4, p:p + n * 4].reshape(n, 4, n, 4).swapaxes(1, 2).reshape(n, n, 16)
    share = from_ten(nd.uniform_filter(c, 2), W, N, 16, n, n, 1); high = y[::2, ::2]; h = squares(high).mean(2)
    over = np.partition(squares(np.load(OUT / 'dom4.npy') - np.load(OUT / 'nhm2.npy')[::2, ::2]), 13, axis=2)[..., 13]; seen = squares(flown[::2, ::2]).all(2)
    # (Not seen by a laser: mountain birch, some four metres by the lake and lower the higher it stands.)
    tall = np.clip(np.where(seen, over * 1.15, 4.6 - 2.4 * ease(480, 700, h)), 1.5, 12); on = share > 0.25
    # (Birch stands thinly on the fell's side, too thinly for a map at ten metres: the laser saw it.)
    thin = seen & (over > 1.2) & (h < 760) & ~on; share = np.where(thin, 0.3, share); on |= thin
    tiff(OUT / 'woods_share.tif', np.where(on, share, 0), W, N, 16); tiff(OUT / 'woods_high.tif', np.where(on, tall, 0), W, N, 16)
    print(f'woods on {on.mean():.0%} of it, {np.median(tall[on]):.1f} m high in the middling, {np.percentile(tall[on], 95):.1f} the highest twentieth; the highest wood at {np.percentile(h[on], 98):.0f} m', flush=True)


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True); all_ = [cover, things, raw, finland, heights]
    for f in [f for f in all_ if f.__name__ in sys.argv[1:]] or all_: f()
