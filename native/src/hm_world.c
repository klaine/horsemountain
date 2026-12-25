#include "hm_world.h"
#include "hm_files.h"
#include "hm_proc_fine.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t wrng_next(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static inline float wrng_f(uint32_t *s) {
    return (float)(wrng_next(s) & 0x00FFFFFFu) / 16777216.0f;
}

/* ---------------- Lightweight Village JSON Loader (`g2-threewaters.json`) ---------------- */

static const char *find_key(const char *s, const char *end, const char *key) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t pl = strlen(pat);
    for (const char *p = s; p + pl < end; p++) {
        if (memcmp(p, pat, pl) == 0) {
            const char *q = p + pl;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
            if (q < end && *q == ':') {
                q++;
                while (q < end && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
                return q;
            }
        }
    }
    return NULL;
}

static bool parse_num_at(const char *p, const char *end, float *out) {
    if (!p || p >= end) return false;
    char *ep = NULL;
    double v = strtod(p, &ep);
    if (ep == p) return false;
    *out = (float)v;
    return true;
}

static bool parse_vec2_at(const char *p, const char *end, hm_vec2 *out, const char **after) {
    if (!p || p >= end) return false;
    while (p < end && *p != '[') p++;
    if (p >= end) return false;
    char *ep = NULL;
    double x = strtod(p + 1, &ep);
    if (!ep || ep == p + 1) return false;
    while (ep < end && (*ep == ' ' || *ep == ',')) ep++;
    char *ep2 = NULL;
    double z = strtod(ep, &ep2);
    if (!ep2 || ep2 == ep) return false;
    while (ep2 < end && *ep2 != ']') ep2++;
    if (ep2 < end && *ep2 == ']') ep2++;
    out->x = (float)x;
    out->y = (float)z;
    if (after) *after = ep2;
    return true;
}

static const char *skip_braced(const char *p, const char *end, char open_c, char close_c) {
    if (!p || p >= end || *p != open_c) return p;
    int depth = 0;
    while (p < end) {
        if (*p == open_c) depth++;
        else if (*p == close_c) { depth--; p++; if (depth == 0) break; continue; }
        p++;
    }
    return p;
}

static void load_village(hm_world *w, const hm_slice *slice, const char *path) {
    if (!path || !path[0]) return;
    size_t n = 0;
    char *buf = (char *)hm_file_read(path, &n);
    if (!buf) return;
    if (n == 0 || n > 4 * 1024 * 1024) { free(buf); return; }
    const char *end = buf + n;

    /* 1. Parse `"houses":[ { ... }, ... ]` */
    const char *hp = find_key(buf, end, "houses");
    if (hp && *hp == '[') {
        const char *p = hp + 1;
        while (p < end && *p != ']' && w->house_count < HM_MAX_HOUSES) {
            while (p < end && *p != '{' && *p != ']') p++;
            if (p >= end || *p == ']') break;
            const char *obj_start = p;
            const char *obj_end = skip_braced(p, end, '{', '}');
            p = obj_end;

            hm_house h;
            memset(&h, 0, sizeof(h));
            h.w = 7.0f; h.d = 6.0f; h.storeys = 2;
            h.r = 0.78f; h.g = 0.66f; h.b = 0.48f;
            h.style = HM_STYLE_TIMBER;
            h.role = HM_HOUSE_PLAIN;
            h.jetty = 0.38f;
            h.gable = true;
            h.door = 0.5f;
            h.basement = 1.1f;
            h.end_door = 1;
            h.dormers = 0;
            h.seed = w->house_count;
            for (int hi = 0; hi < 4; hi++) h.heights[hi] = 2.7f;

            float fx = 0, fz = 0, fy = 0, st = 2, bays_f = 0, ed_f = 1, dorm_f = 0;
            if (!parse_num_at(find_key(obj_start, obj_end, "x"), obj_end, &fx)) continue;
            if (!parse_num_at(find_key(obj_start, obj_end, "z"), obj_end, &fz)) continue;
            h.x = fx; h.z = fz;
            if (parse_num_at(find_key(obj_start, obj_end, "y"), obj_end, &fy)) h.y = fy;
            else h.y = hm_slice_height(slice, fx, fz);
            parse_num_at(find_key(obj_start, obj_end, "w"), obj_end, &h.w);
            parse_num_at(find_key(obj_start, obj_end, "d"), obj_end, &h.d);
            parse_num_at(find_key(obj_start, obj_end, "turn"), obj_end, &h.turn);
            if (parse_num_at(find_key(obj_start, obj_end, "storeys"), obj_end, &st)) h.storeys = (int)st;
            if (h.storeys < 1) h.storeys = 1;
            if (h.storeys > 4) h.storeys = 4;
            h.bays = (h.w > 7.4f) ? 3 : 2;
            if (parse_num_at(find_key(obj_start, obj_end, "bays"), obj_end, &bays_f)) h.bays = (int)bays_f;
            parse_num_at(find_key(obj_start, obj_end, "jetty"), obj_end, &h.jetty);
            parse_num_at(find_key(obj_start, obj_end, "door"), obj_end, &h.door);
            parse_num_at(find_key(obj_start, obj_end, "basement"), obj_end, &h.basement);
            if (parse_num_at(find_key(obj_start, obj_end, "endDoor"), obj_end, &ed_f)) h.end_door = (ed_f < 0.0f) ? -1 : 1;
            if (parse_num_at(find_key(obj_start, obj_end, "dormers"), obj_end, &dorm_f)) h.dormers = (int)dorm_f;
            const char *gb_s = find_key(obj_start, obj_end, "gable");
            if (gb_s && gb_s + 5 <= obj_end && memcmp(gb_s, "false", 5) == 0) h.gable = false;
            else if (gb_s && gb_s + 4 <= obj_end && memcmp(gb_s, "true", 4) == 0) h.gable = true;

            h.h = 0.0f;
            const char *hp_arr = find_key(obj_start, obj_end, "heights");
            if (hp_arr && *hp_arr == '[') {
                float sum = 0.0f;
                int hi = 0;
                const char *q = hp_arr + 1;
                while (q < obj_end && *q != ']') {
                    char *ep = NULL;
                    double v = strtod(q, &ep);
                    if (ep > q) {
                        if (hi < 4) h.heights[hi++] = (float)v;
                        sum += (float)v;
                        q = ep;
                    } else q++;
                }
                if (sum > 2.0f) h.h = sum;
            }
            if (h.h <= 0.1f) {
                float sum = 0.0f;
                for (int hi = 0; hi < h.storeys; hi++) sum += h.heights[hi];
                h.h = sum;
            }

            const char *cp = find_key(obj_start, obj_end, "colour");
            if (cp && *cp == '[') {
                float col[3] = { h.r, h.g, h.b };
                int ci = 0;
                const char *q = cp + 1;
                while (q < obj_end && *q != ']' && ci < 3) {
                    char *ep = NULL;
                    double v = strtod(q, &ep);
                    if (ep > q) { col[ci++] = (float)v; q = ep; }
                    else q++;
                }
                h.r = col[0]; h.g = col[1]; h.b = col[2];
            }

            const char *st_s = find_key(obj_start, obj_end, "style");
            if (st_s && st_s < obj_end) {
                if (st_s + 8 <= obj_end && memcmp(st_s, "\"chapel\"", 8) == 0) {
                    h.style = HM_STYLE_CHAPEL;
                    h.is_chapel = true;
                    h.role = HM_HOUSE_CHAPEL;
                } else if (st_s + 8 <= obj_end && memcmp(st_s, "\"wooden\"", 8) == 0) {
                    h.style = HM_STYLE_WOODEN;
                } else {
                    h.style = HM_STYLE_TIMBER;
                }
            }
            const char *ro_s = find_key(obj_start, obj_end, "role");
            if (ro_s && ro_s < obj_end) {
                if (ro_s + 5 <= obj_end && memcmp(ro_s, "\"inn\"", 5) == 0)            { h.role = HM_HOUSE_INN; h.is_inn = true; }
                else if (ro_s + 8 <= obj_end && memcmp(ro_s, "\"smithy\"", 8) == 0)    h.role = HM_HOUSE_SMITHY;
                else if (ro_s + 6 <= obj_end && memcmp(ro_s, "\"shop\"", 6) == 0)      h.role = HM_HOUSE_SHOP;
                else if (ro_s + 7 <= obj_end && memcmp(ro_s, "\"lodge\"", 7) == 0)     h.role = HM_HOUSE_LODGE;
                else if (ro_s + 11 <= obj_end && memcmp(ro_s, "\"boathouse\"", 11) == 0) h.role = HM_HOUSE_BOATHOUSE;
            }

            w->houses[w->house_count++] = h;
        }
    }

    /* 2. Parse `"foot":[x, z]` */
    const char *fp = find_key(buf, end, "foot");
    if (fp && parse_vec2_at(fp, end, &w->village_foot, NULL)) {
        w->has_village_foot = true;
    }

    /* 3. Parse `"square":{ "x":..., "z":..., "ax":..., "az":..., "along":..., "across":..., "y":... }` */
    const char *sp = find_key(buf, end, "square");
    if (sp && *sp == '{') {
        const char *se = skip_braced(sp, end, '{', '}');
        hm_level_square sq;
        memset(&sq, 0, sizeof(sq));
        if (parse_num_at(find_key(sp, se, "x"), se, &sq.x) &&
            parse_num_at(find_key(sp, se, "z"), se, &sq.z) &&
            parse_num_at(find_key(sp, se, "y"), se, &sq.y)) {
            sq.ax = 0.0f; sq.az = 1.0f; sq.along = 15.0f; sq.across = 11.0f;
            parse_num_at(find_key(sp, se, "ax"), se, &sq.ax);
            parse_num_at(find_key(sp, se, "az"), se, &sq.az);
            parse_num_at(find_key(sp, se, "along"), se, &sq.along);
            parse_num_at(find_key(sp, se, "across"), se, &sq.across);
            sq.valid = true;
            w->square = sq;
        }
    }

    /* 4. Parse `"lake":{ "level", "made":{ "at", "turn", "long", "broad" }, "bridge", "jetty", "rink", "huts" }` */
    const char *lp = find_key(buf, end, "lake");
    if (lp && *lp == '{') {
        const char *le = skip_braced(lp, end, '{', '}');
        float lvl = 0;
        parse_num_at(find_key(lp, le, "level"), le, &lvl);

        const char *mp = find_key(lp, le, "made");
        if (mp && *mp == '{') {
            const char *me = skip_braced(mp, le, '{', '}');
            hm_vec2 at = { 0, 0 };
            float turn = 0, lng = 62, brd = 40;
            parse_vec2_at(find_key(mp, me, "at"), me, &at, NULL);
            parse_num_at(find_key(mp, me, "turn"), me, &turn);
            parse_num_at(find_key(mp, me, "long"), me, &lng);
            parse_num_at(find_key(mp, me, "broad"), me, &brd);
            if (lng > 5.0f && brd > 5.0f) {
                w->lake.valid = true;
                w->lake.cx = at.x; w->lake.cz = at.y; w->lake.level = lvl;
                w->lake.turn = turn;
                /* `long` and `broad` in `slopeVillage.ts` are full diameters! Semi-axes are half! */
                w->lake.rx = lng * 0.5f;
                w->lake.rz = brd * 0.5f;
            }
        }

        const char *brp = find_key(lp, le, "bridge");
        if (brp && *brp == '[') {
            const char *after0 = NULL;
            if (parse_vec2_at(brp + 1, le, &w->lake.bridge[0], &after0) &&
                parse_vec2_at(after0, le, &w->lake.bridge[1], NULL)) {
                w->lake.has_bridge = true;
            }
        }
        const char *jtp = find_key(lp, le, "jetty");
        if (jtp && *jtp == '[') {
            const char *after0 = NULL;
            if (parse_vec2_at(jtp + 1, le, &w->lake.jetty[0], &after0) &&
                parse_vec2_at(after0, le, &w->lake.jetty[1], NULL)) {
                w->lake.has_jetty = true;
            }
        }
        const char *rkp = find_key(lp, le, "rink");
        if (rkp && *rkp == '[') {
            char *ep = NULL;
            double rx = strtod(rkp + 1, &ep);
            while (ep && ep < le && (*ep == ' ' || *ep == ',')) ep++;
            double rz = strtod(ep, &ep);
            while (ep && ep < le && (*ep == ' ' || *ep == ',')) ep++;
            double rr = strtod(ep, &ep);
            if (rr > 1.0) {
                w->lake.has_rink = true;
                w->lake.rink_x = (float)rx;
                w->lake.rink_z = (float)rz;
                w->lake.rink_r = (float)rr;
            }
        }
        const char *htp = find_key(lp, le, "huts");
        if (htp && *htp == '[') {
            const char *he = skip_braced(htp, le, '[', ']');
            const char *p = htp + 1;
            while (p < he && w->lake.hut_count < 8) {
                hm_vec2 pt;
                const char *next = NULL;
                if (!parse_vec2_at(p, he, &pt, &next)) break;
                w->lake.huts[w->lake.hut_count++] = pt;
                p = next;
            }
        }
        const char *shp = find_key(lp, le, "shore");
        if (shp && *shp == '[') {
            const char *se = skip_braced(shp, le, '[', ']');
            const char *p = shp + 1;
            while (p < se && w->lake.shore_count < 64) {
                hm_vec2 pt;
                const char *next = NULL;
                if (!parse_vec2_at(p, se, &pt, &next)) break;
                w->lake.shore[w->lake.shore_count++] = pt;
                p = next;
            }
        }
    }

    /* 5. Parse first village lane (`"lanes":[[[x,z],...],...]`) as main street for street lamps */
    const char *lnp = find_key(buf, end, "lanes");
    if (lnp && *lnp == '[') {
        const char *lne = skip_braced(lnp, end, '[', ']');
        const char *first = lnp + 1;
        while (first < lne && *first != '[') first++;
        if (first < lne && *first == '[') {
            const char *fe = skip_braced(first, lne, '[', ']');
            const char *p = first + 1;
            while (p < fe && w->lake.street_count < 64) {
                hm_vec2 pt;
                const char *next = NULL;
                if (!parse_vec2_at(p, fe, &pt, &next)) break;
                w->lake.street[w->lake.street_count++] = pt;
                p = next;
            }
        }
    }

    free(buf);
}

/* ---------------- Procedural Forest, Boulders, Piste Poles, Gates & Kickers ---------------- */

static uint8_t sample_piste(const hm_slice *s, float x, float z) {
    if (!s->piste_rgba || s->piste_nx <= 0 || s->piste_nz <= 0) return 0;
    int i = (int)floorf((x - s->piste_x0) / s->piste_cell + 0.5f);
    int j = (int)floorf((z - s->piste_z0) / s->piste_cell + 0.5f);
    if (i < 0 || j < 0 || i >= s->piste_nx || j >= s->piste_nz) return 0;
    return (uint8_t)(s->piste_rgba[((size_t)j * (size_t)s->piste_nx + (size_t)i) * 4] >> 8);
}

static bool near_village_or_lake(const hm_world *w, float x, float z, float extra_margin) {
    if (w->lake.valid) {
        float dx = x - w->lake.cx, dz = z - w->lake.cz;
        float r = fmaxf(w->lake.rx, w->lake.rz) + 12.0f + extra_margin;
        if (dx * dx + dz * dz < r * r) return true;
    }
    if (w->square.valid) {
        float dx = x - w->square.x, dz = z - w->square.z;
        float r = 24.0f + extra_margin;
        if (dx * dx + dz * dz < r * r) return true;
    }
    for (int i = 0; i < w->house_count; i++) {
        float dx = x - w->houses[i].x, dz = z - w->houses[i].z;
        float pad = fmaxf(w->houses[i].w, w->houses[i].d) * 0.65f + 7.5f + extra_margin;
        if (dx * dx + dz * dz < pad * pad) return true;
    }
    return false;
}

/* The browser's woods, so that the two plant the same trees: `smooth`, `woodDepth` and `treesIn` from `game/slopeTrees.ts`,
 * `woodsReaching` from `game/slopeLand.ts` and `fbm2` from `src/core/rng.ts`. Each is worked out where the browser's land has the
 * point, the world's less the first point of the main run (`sliceLand` shifts its grids so), and in doubles where JavaScript's
 * numbers are. (They had been worked out at the world's own points, with a noise of their own: the same rule, other trees.) */
static inline float w_smooth01(float t) {
    float c = hm_clampf(t, 0.0f, 1.0f);
    return c * c * (3.0f - 2.0f * c);
}

static inline double w_smooth_d(double t) {
    double c = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    return c * c * (3.0 - 2.0 * c);
}

/* `treesIn`'s own hash of a cell and a number */
static inline double w_hash_i(int i, int j, int k, uint32_t seed) {
    uint32_t h = ((uint32_t)i * 374761393u) ^ ((uint32_t)j * 668265263u) ^ (((uint32_t)k + seed) * 1274126177u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return (double)(h ^ (h >> 16)) / 4294967296.0;
}

/* `hash2`, `valueNoise2` and `fbm2` in `src/core/rng.ts` */
static double ts_hash2(int32_t x, int32_t y, int32_t seed) {
    uint32_t h = ((uint32_t)x * 374761393u) ^ ((uint32_t)y * 668265263u) ^ ((uint32_t)seed * 1274126177u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (double)h / 4294967296.0;
}

static double ts_value_noise2(double x, double y, int32_t seed) {
    double xi = floor(x), yi = floor(y), xf = x - xi, yf = y - yi;
    double u = xf * xf * (3.0 - 2.0 * xf), v = yf * yf * (3.0 - 2.0 * yf);
    int32_t ix = (int32_t)xi, iy = (int32_t)yi;
    double a = ts_hash2(ix, iy, seed), b = ts_hash2(ix + 1, iy, seed);
    double c = ts_hash2(ix, iy + 1, seed), d = ts_hash2(ix + 1, iy + 1, seed);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

static double ts_fbm2(double x, double y, int octaves, int32_t seed) {
    double sum = 0.0, amp = 0.5, norm = 0.0;
    for (int i = 0; i < octaves; i++) {
        sum += amp * ts_value_noise2(x, y, seed + i * 17);
        norm += amp;
        x *= 2.03;
        y *= 2.03;
        amp *= 0.5;
    }
    return sum / norm;
}

static float *build_wood_depth(const hm_slice *slice, const uint8_t *cover) {
    int nx = slice->far_grid.nx, nz = slice->far_grid.nz;
    int n = nx * nz;
    if (n <= 0 || !cover) return NULL;
    float *inn = (float *)malloc((size_t)n * sizeof(float));
    float *out = (float *)malloc((size_t)n * sizeof(float));
    float *sig = (float *)malloc((size_t)n * sizeof(float));
    if (!inn || !out || !sig) { free(inn); free(out); free(sig); return NULL; }

    const float c = slice->far_grid.cell;
    const float c2 = c * 1.41421356f;
    for (int pass = 0; pass < 2; pass++) {
        bool inside = (pass == 0);
        float *d = inside ? inn : out;
        for (int k = 0; k < n; k++) d[k] = ((cover[k] == 6) == inside) ? 1e9f : 0.0f;
        for (int j = 0; j < nz; j++) {
            for (int i = 0; i < nx; i++) {
                int k = j * nx + i;
                if (d[k] == 0.0f) continue;
                float m = d[k];
                if (i > 0) m = fminf(m, d[k - 1] + c);
                if (j > 0) {
                    m = fminf(m, d[k - nx] + c);
                    if (i > 0)      m = fminf(m, d[k - nx - 1] + c2);
                    if (i < nx - 1) m = fminf(m, d[k - nx + 1] + c2);
                }
                d[k] = m;
            }
        }
        for (int j = nz - 1; j >= 0; j--) {
            for (int i = nx - 1; i >= 0; i--) {
                int k = j * nx + i;
                if (d[k] == 0.0f) continue;
                float m = d[k];
                if (i < nx - 1) m = fminf(m, d[k + 1] + c);
                if (j < nz - 1) {
                    m = fminf(m, d[k + nx] + c);
                    if (i < nx - 1) m = fminf(m, d[k + nx + 1] + c2);
                    if (i > 0)      m = fminf(m, d[k + nx - 1] + c2);
                }
                d[k] = m;
            }
        }
    }
    for (int k = 0; k < n; k++) {
        sig[k] = (inn[k] > 0.0f) ? (inn[k] - c * 0.5f) : -(out[k] - c * 0.5f);
    }
    free(inn);
    free(out);
    return sig;
}

static float sample_wood_depth(const hm_slice *slice, const float *sig, float x, float z) {
    if (!sig) return -100.0f;
    const hm_grid *fg = &slice->far_grid;
    float fx = hm_clampf((x - fg->x0) / fg->cell, 0.0f, (float)fg->nx - 1.001f);
    float fz = hm_clampf((z - fg->z0) / fg->cell, 0.0f, (float)fg->nz - 1.001f);
    int i = (int)fx, j = (int)fz;
    float tx = fx - (float)i, tz = fz - (float)j;
    int k = j * fg->nx + i;
    return (sig[k] * (1.0f - tx) + sig[k + 1] * tx) * (1.0f - tz)
         + (sig[k + fg->nx] * (1.0f - tx) + sig[k + fg->nx + 1] * tx) * tz;
}

static inline float world_height_of(const hm_slice *slice, float h) {
    if (slice->run_count <= 0) return h;
    float above = slice->runs[0].squash_above;
    float keep  = slice->runs[0].squash_keep;
    if (keep <= 0.0f || keep >= 0.999f || h <= above) return h;
    return above + (h - above) / keep;
}

static inline float world_slope_of(const hm_slice *slice, float h) {
    if (slice->run_count <= 0) return 1.0f;
    float above = slice->runs[0].squash_above;
    float keep  = slice->runs[0].squash_keep;
    if (keep <= 0.0f || keep >= 0.999f || h <= above) return 1.0f;
    return slice->runs[0].squash_shade > 0.0f ? slice->runs[0].squash_shade : 1.0f / keep;
}

/* How high the woods reach on a land's mountain, in metres of its world, where they reach higher than the world's cover has them
 * (`WOODS_UP` in `game/slopeLand.ts`, which says why); and where the far land's woods reach on any other land (`FAR_WOODS`). */
static const struct { const char *world; float up; } WOODS_UP[] = { { "g2", 520.0f } };
#define FAR_WOODS_AT (60.0f + 0.37f * 600.0f)

static float woods_up_of(const hm_slice *slice) {
    for (size_t k = 0; k < sizeof(WOODS_UP) / sizeof(WOODS_UP[0]); k++) {
        if (strcmp(slice->world, WOODS_UP[k].world) == 0) return WOODS_UP[k].up;
    }
    return 0.0f;
}

/* `woodsReaching` in `game/slopeLand.ts`: the world's cover with woods (6) laid on wherever the far land paints them with its woods
 * reaching `up` metres: low ground, higher up the hollows, not steep, the edge ragged; never on water, its shore or a marsh (0..3).
 * (`ox`, `oz`: the main run's first point, where the browser's land has its origin.) */
static uint8_t *woods_reaching(const hm_slice *s, float up, float ox, float oz) {
    const hm_grid *fg = &s->far_grid;
    int nx = fg->nx, nz = fg->nz;
    if (!s->cover || nx <= 0 || nz <= 0) return NULL;
    uint8_t *out = (uint8_t *)malloc((size_t)nx * (size_t)nz);
    if (!out) return NULL;
    memcpy(out, s->cover, (size_t)nx * (size_t)nz);
    const double cell = fg->cell, line = ((double)up - 60.0) / 600.0;
#define WOODS_H(i, j) ((double)fg->data[(size_t)((j) < 0 ? 0 : ((j) >= nz ? nz - 1 : (j))) * (size_t)nx + (size_t)((i) < 0 ? 0 : ((i) >= nx ? nx - 1 : (i)))])
    for (int j = 0; j < nz; j++) {
        for (int i = 0; i < nx; i++) {
            size_t k = (size_t)j * (size_t)nx + (size_t)i;
            double y = WOODS_H(i, j);
            if (out[k] <= 3 || out[k] == 6 || isnan(y)) continue;
            double l = WOODS_H(i - 1, j), r = WOODS_H(i + 1, j), u = WOODS_H(i, j - 1), d = WOODS_H(i, j + 1);
            if (isnan(l) || isnan(r) || isnan(u) || isnan(d)) continue;
            double sl = world_slope_of(s, (float)y);
            double gx = sl * (r - l) / (2.0 * cell), gz = sl * (d - u) / (2.0 * cell);
            double hollow = (((l + r + u + d) / 4.0 - y) / cell) * 9.0;
            hollow = hollow < -1.0 ? -1.0 : (hollow > 1.0 ? 1.0 : hollow);
            double high = ((double)world_height_of(s, (float)y) - 60.0) / 600.0;
            high = high < 0.0 ? 0.0 : (high > 1.3 ? 1.3 : high);
            double ragged = ts_fbm2(((double)fg->x0 - ox + i * cell) * 0.03, ((double)fg->z0 - oz + j * cell) * 0.03, 3, 61) - 0.5;
            double steep = 1.0 - w_smooth_d((1.0 / sqrt(gx * gx + 1.0 + gz * gz) - 0.52) / 0.22);
            if (w_smooth_d((line - high + hollow * 0.13 + ragged * 0.42) / 0.05) * (1.0 - 0.85 * steep) > 0.5) out[k] = 6;
        }
    }
#undef WOODS_H
    return out;
}

static uint8_t cover_of(const hm_slice *s, const uint8_t *cover, float x, float z) {
    if (!cover) return 0;
    const hm_grid *fg = &s->far_grid;
    int i = (int)floorf((x - fg->x0) / fg->cell + 0.5f);
    int j = (int)floorf((z - fg->z0) / fg->cell + 0.5f);
    if (i < 0 || j < 0 || i >= fg->nx || j >= fg->nz) return 0;
    return cover[(size_t)j * (size_t)fg->nx + (size_t)i];
}

static void populate_forest(hm_world *w, const hm_slice *slice) {
    const hm_grid *ng = &slice->near_grid;
    /* The world's number, as `sliceLand` makes it from the world's name (FNV-1a) */
    uint32_t fnv = 2166136261u;
    for (const char *p = slice->world; *p; p++) {
        fnv = (fnv ^ (uint8_t)(*p)) * 16777619u;
    }
    uint32_t seed = fnv % 99991u;

    /* The browser's land has its origin at the main run's first point */
    float ox = 0.0f, oz = 0.0f;
    if (slice->run_count > 0 && slice->runs[0].count > 0) { ox = slice->runs[0].points[0].x; oz = slice->runs[0].points[0].y; }

    /* Where the woods reach higher than the world's cover has them, the trees stand by the cover with those woods laid on (and the
     * hosts paint the far woods from it) */
    float up = woods_up_of(slice);
    w->woods_cover = up > 0.0f ? woods_reaching(slice, up, ox, oz) : NULL;
    const uint8_t *cover = w->woods_cover ? w->woods_cover : slice->cover;
    const float lift = up > 0.0f ? up - FAR_WOODS_AT : 0.0f;

    float *depth_grid = build_wood_depth(slice, cover);

    int cap = 32768;
    w->all_trees = (hm_tree_instance *)malloc((size_t)cap * sizeof(hm_tree_instance));
    if (!w->all_trees) { free(depth_grid); return; }
    w->total_trees = 0;

    /* `treesIn` in `game/slopeTrees.ts`: cells of 7 m, two candidates to a cell, by how far into a wood, the cover and the world's height */
    const double CELL = 7.0;
    double bx0 = (double)ng->x0 + 8.0 - ox, bx1 = (double)ng->x0 + (double)(ng->nx - 1) * ng->cell - 8.0 - ox;
    double bz0 = (double)ng->z0 + 8.0 - oz, bz1 = (double)ng->z0 + (double)(ng->nz - 1) * ng->cell - 8.0 - oz;
    int i0 = (int)floor(bx0 / CELL), i1 = (int)ceil(bx1 / CELL);
    int j0 = (int)floor(bz0 / CELL), j1 = (int)ceil(bz1 / CELL);

    for (int gj = j0; gj < j1; gj++) {
        for (int gi = i0; gi < i1; gi++) {
            for (int pair = 0; pair < 2; pair++) {
                int o = pair * 10;
                /* Where the browser has it, and where that is in the world */
                double bx = ((double)gi + 0.1 + 0.8 * w_hash_i(gi, gj, 1 + o, seed)) * CELL;
                double bz = ((double)gj + 0.1 + 0.8 * w_hash_i(gi, gj, 2 + o, seed)) * CELL;
                if (bx < bx0 || bx > bx1 || bz < bz0 || bz > bz1) continue;
                float wx = (float)(bx + ox), wz = (float)(bz + oz);

                float ny_val = hm_grid_sample(&slice->near_grid, wx, wz);
                if (isnan(ny_val)) continue;

                /* `keepOff`: never on the run's snow (nor within 3 m of it), on a piste, or in the village or its lake */
                if (!isnan(hm_grid_sample(&slice->snow, wx, wz)) ||
                    !isnan(hm_grid_sample(&slice->snow, wx + 3.0f, wz)) ||
                    !isnan(hm_grid_sample(&slice->snow, wx - 3.0f, wz)) ||
                    !isnan(hm_grid_sample(&slice->snow, wx, wz + 3.0f)) ||
                    !isnan(hm_grid_sample(&slice->snow, wx, wz - 3.0f))) {
                    continue;
                }
                if (sample_piste(slice, wx, wz) > 6) continue;
                if (near_village_or_lake(w, wx, wz, 0.0f)) continue;

                uint8_t cv = cover_of(slice, cover, wx, wz);
                float sy = hm_slice_height(slice, wx, wz);
                float wy = world_height_of(slice, sy);
                float deep = sample_wood_depth(slice, depth_grid, wx, wz);
                double dense = ts_fbm2(bx * 0.012 + (double)seed * 0.01, bz * 0.012, 3, 0);

                /* The chance of a tree: in a wood by how far in (and a second in its heart); past it, in the open, fewer the further out;
                 * none on rock, snow or water (forest 6, pasture 5, moor 7, fields 4) */
                double open = (cv == 5) ? 1.0 : (cv == 7 ? 0.6 : (cv == 4 ? 0.2 : 0.0));
                double chance;
                /* The woods thin toward the top and go on above in ragged clumps (`treesIn` in `game/slopeTrees.ts`) */
                double up_here = (double)(wy - lift);
                double thin = 1.0 - 0.55 * w_smooth_d((up_here - 240.0) / 160.0);
                double straggle = (cv == 7 && !pair) ? 0.42 * w_smooth_d((dense - 0.42) / 0.2) * (1.0 - w_smooth_d((up_here - 300.0) / 170.0)) : 0.0;
                if (cv == 6) {
                    chance = thin * (pair
                        ? (0.3 * w_smooth_d((deep - 18.0) / 25.0) * w_smooth_d((dense - 0.3) / 0.3))
                        : ((0.32 + 0.6 * w_smooth_d(deep / 26.0)) * (0.8 + 0.2 * w_smooth_d((dense - 0.3) / 0.3))));
                } else {
                    chance = pair ? 0.0 : fmax(straggle, open * (0.022 + 0.2 * (1.0 - w_smooth_d(-deep / 45.0))));
                }
                if (wy < 2.0f || w_hash_i(gi, gj, 3 + o, seed) > chance) continue;

                /* `steepAt`: rise over run, as the world has it, at most 0.75 */
                float hx = hm_slice_height(slice, wx + 2.0f, wz) - hm_slice_height(slice, wx - 2.0f, wz);
                float hz = hm_slice_height(slice, wx, wz + 2.0f) - hm_slice_height(slice, wx, wz - 2.0f);
                float steep = (hypotf(hx, hz) * 0.25f) * world_slope_of(slice, sy);
                if (steep > 0.75f) continue;

                if (w->total_trees >= cap) {
                    cap *= 2;
                    hm_tree_instance *next = (hm_tree_instance *)realloc(w->all_trees, (size_t)cap * sizeof(hm_tree_instance));
                    if (!next) { free(depth_grid); return; }
                    w->all_trees = next;
                }

                /* Spruce, and pine higher, pine alone near the tree line; stunted near it (by the world's height, less `lift`) */
                float upy = wy - lift;
                float r_sp = (float)w_hash_i(gi, gj, 4 + o, seed);
                float high = w_smooth01((upy - 90.0f) / 120.0f);
                int is_pine = (upy > 260.0f || r_sp < high * 0.45f) ? 1 : 0;

                float s_sz = (float)w_hash_i(gi, gj, 6 + o, seed);
                float own  = (float)w_hash_i(gi, gj, 7 + o, seed);
                float stunt = (1.0f - 0.35f * w_smooth01((upy - 220.0f) / 120.0f))
                            * (0.85f + 0.15f * w_smooth01(deep / 20.0f));
                float tall = ((is_pine ? 10.0f : 9.0f) + 5.0f * s_sz) * stunt;

                /* One of 4 grown variants of each kind (`0..3` spruce, `4..7` pine) */
                int variant = (int)(own * 3.999f);
                if (variant < 0) variant = 0;
                if (variant >= HM_TREE_VARIANTS) variant = HM_TREE_VARIANTS - 1;
                int proto = is_pine * HM_TREE_VARIANTS + variant;

                w->all_trees[w->total_trees++] = (hm_tree_instance){
                    .x = wx,
                    .y = sy - 0.35f,
                    .z = wz,
                    .scale = tall,
                    .yaw = own * 6.2831853f,
                    .tint = own,
                    .lean = ((float)w_hash_i(gi, gj, 8 + o, seed) - 0.5f) * 0.04f,
                    .species = (float)proto
                };
            }
        }
    }
    free(depth_grid);
}

static void populate_boulders(hm_world *w, const hm_slice *slice) {
    const hm_grid *ng = &slice->near_grid;
    uint32_t rng = 0xB01D3871u;
    int cap = 8192;
    w->all_boulders = (hm_boulder_instance *)malloc((size_t)cap * sizeof(hm_boulder_instance));
    if (!w->all_boulders) return;
    w->total_boulders = 0;

    float sq_above = slice->run_count > 0 ? slice->runs[0].squash_above : 300.0f;
    float sq_keep  = slice->run_count > 0 ? slice->runs[0].squash_keep  : 0.5f;

    const float cell = 15.0f;
    float x0 = ng->x0 + 24.0f, x1 = ng->x0 + (float)(ng->nx - 1) * ng->cell - 24.0f;
    float z0 = ng->z0 + 24.0f, z1 = ng->z0 + (float)(ng->nz - 1) * ng->cell - 24.0f;

    for (float gz = z0; gz < z1; gz += cell) {
        for (float gx = x0; gx < x1; gx += cell) {
            float wx = gx + (wrng_f(&rng) - 0.5f) * cell * 0.9f;
            float wz = gz + (wrng_f(&rng) - 0.5f) * cell * 0.9f;

            float y = hm_grid_sample(&slice->near_grid, wx, wz);
            if (isnan(y)) continue;

            if (sample_piste(slice, wx, wz) > 10) continue;
            if (sample_piste(slice, wx + 5.0f, wz) > 40 || sample_piste(slice, wx - 5.0f, wz) > 40 ||
                sample_piste(slice, wx, wz + 5.0f) > 40 || sample_piste(slice, wx, wz - 5.0f) > 40) continue;
            if (near_village_or_lake(w, wx, wz, 2.0f)) continue;

            hm_vec3 n = hm_slice_normal(slice, wx, wz);
            float k = (y > sq_above && sq_keep > 0.05f) ? world_slope_of(slice, y) : 1.0f;
            float gx_s = (-n.x / fmaxf(n.y, 0.05f)) * k;
            float gz_s = (-n.z / fmaxf(n.y, 0.05f)) * k;
            float real_up = 1.0f / sqrtf(gx_s * gx_s + 1.0f + gz_s * gz_s);

            float rocky = hm_clampf((0.86f - real_up) / 0.30f, 0.0f, 1.0f);
            float prob = 0.025f + rocky * 0.24f;
            if (wrng_f(&rng) > prob) continue;

            float sy = hm_slice_height(slice, wx, wz);
            if (w->total_boulders >= cap) {
                cap *= 2;
                hm_boulder_instance *next = (hm_boulder_instance *)realloc(w->all_boulders, (size_t)cap * sizeof(hm_boulder_instance));
                if (!next) return;
                w->all_boulders = next;
            }

            float base = 1.1f + powf(wrng_f(&rng), 1.6f) * 3.4f;
            w->all_boulders[w->total_boulders++] = (hm_boulder_instance){
                .x = wx,
                .y = sy - 0.18f * base,
                .z = wz,
                .sx = base * (0.85f + wrng_f(&rng) * 0.55f),
                .sy = base * (0.55f + wrng_f(&rng) * 0.45f),
                .sz = base * (0.85f + wrng_f(&rng) * 0.55f),
                .yaw = wrng_f(&rng) * 6.2831853f,
                .pitch = (wrng_f(&rng) - 0.5f) * 0.35f
            };
        }
    }
}

static bool kicker_near_s(const hm_world *w, int run_idx, float s, float clearance) {
    for (int i = 0; i < w->kicker_count; i++) {
        if (w->kickers[i].run_idx == run_idx && fabsf(w->kickers[i].s - s) < clearance) {
            return true;
        }
    }
    return false;
}

static void populate_pistes_and_kickers(hm_world *w, const hm_slice *slice) {
    w->pole_count = 0;
    w->gate_count = 0;
    w->kicker_count = 0;
    uint32_t rng = 0x51A10311u;

    for (int ri = 0; ri < slice->run_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        float cave_s = (float)(r->count / 2) * r->step;

        /* 1. Sculpted Snow Kickers first (every ~155 m on suitable downhill pitches, clear of village & cave) */
        float last_kick_s = -40.0f;
        for (int k = 18; k < r->count - 22; k++) {
            float s = (float)k * r->step;
            if (s < 80.0f || s - last_kick_s < 145.0f) continue;
            if (fabsf(s - cave_s) < 42.0f) continue;
            if (w->kicker_count >= HM_MAX_KICKERS) break;

            hm_vec2 p0 = r->points[k];
            hm_vec2 p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            if (seg < 1e-4f) continue;
            float tx = dx / seg, tz = dz / seg;
            float lx = tz, lz = -tx;

            /* Check slope drop ahead (landing zone 16..36 m past lip) to size kicker safely */
            int k_land = k + 6 < r->count ? k + 6 : r->count - 1;
            float slope_drop = (r->heights[k] - r->heights[k_land]) / fmaxf((float)(k_land - k) * r->step, 1.0f);
            if (slope_drop < 0.11f || slope_drop > 0.58f) continue;
            if (near_village_or_lake(w, p0.x, p0.y, 14.0f)) continue;

            /* Don't duplicate kickers where a branch has merged onto an earlier run */
            bool dup = false;
            for (int e = 0; e < w->kicker_count; e++) {
                float ddx = p0.x - w->kickers[e].x, ddz = p0.y - w->kickers[e].z;
                if (ddx * ddx + ddz * ddz < 55.0f * 55.0f) { dup = true; break; }
            }
            if (dup) continue;

            float w_right = fabsf(r->piste[k].x);
            float w_left  = fabsf(r->piste[k].y);
            if (w_right < 6.0f || w_left < 6.0f) continue;

            /* Size kicker via exact ballistic landing test (`KICK_SIZES` in `game/slope.ts`) */
            static const float KICK_SIZES[7] = { 1.8f, 1.55f, 1.35f, 1.15f, 1.0f, 0.88f, 0.78f };
            float max_lat = fminf(fminf(w_right, w_left) - 6.0f, 7.0f);
            float lat = (wrng_f(&rng) * 2.0f - 1.0f) * fmaxf(0.0f, max_lat);
            float kx = p0.x + lx * lat;
            float kz = p0.y + lz * lat;

            float chosen_sz = 0.0f;
            for (int si = 0; si < 7; si++) {
                float sz = KICK_SIZES[si];
                float kL = 7.0f * sz, kH = 1.5f * powf(sz, 1.4f), kB = 2.4f * sz;
                float lip_x = kx + tx * (kL * 0.5f), lip_z = kz + tz * (kL * 0.5f);
                float h_m = hm_slice_height(slice, lip_x - tx, lip_z - tz);
                float h_p = hm_slice_height(slice, lip_x + tx, lip_z + tz);
                float ground_a = atanf((h_p - h_m) * 0.5f);
                float a = ground_a + atanf((2.0f * kH) / kL);
                float spd = 20.0f;
                float vx = tx * spd * cosf(a), vz = tz * spd * cosf(a), vy = spd * sinf(a);
                float qx = lip_x, qz = lip_z, qy = hm_slice_height(slice, lip_x, lip_z) + kH;
                float air_t = 0.0f;
                bool ok = false;
                for (int step = 0; step < 360; step++) {
                    float dt = 1.0f / 60.0f;
                    float vm = sqrtf(vx * vx + vy * vy + vz * vz);
                    vy -= 9.81f * dt;
                    vx -= 0.004f * vm * vx * dt;
                    vy -= 0.004f * vm * vy * dt;
                    vz -= 0.004f * vm * vz * dt;
                    qx += vx * dt; qy += vy * dt; qz += vz * dt;
                    air_t += dt;
                    float gh = hm_slice_height(slice, qx, qz);
                    if (qy <= gh) {
                        hm_vec3 gn = hm_slice_normal(slice, qx, qz);
                        float blow = -(vx * gn.x + vy * gn.y + vz * gn.z);
                        float reach_d = (qx - lip_x) * tx + (qz - lip_z) * tz;
                        if (blow <= 11.2f && reach_d > kB + 4.0f && air_t > 0.65f) ok = true;
                        break;
                    }
                }
                if (ok) { chosen_sz = sz; break; }
            }
            if (chosen_sz <= 0.0f) chosen_sz = 0.88f;

            last_kick_s = s;
            w->kickers[w->kicker_count++] = (hm_kicker){
                .run_idx = ri,
                .s = s,
                .x = kx,
                .y = hm_slice_height(slice, kx, kz),
                .z = kz,
                .dir_x = tx,
                .dir_z = tz,
                .width  = 5.0f * (0.8f + 0.2f * chosen_sz),
                .length = 7.0f * chosen_sz,
                .back   = 2.4f * chosen_sz,
                .height = 1.5f * powf(chosen_sz, 1.4f)
            };
        }

        /* 2. Piste Edge Marker Poles (skip poles that fall inside another merged piste!) */
        float last_pole_s = -100.0f;
        for (int k = 4; k < r->count - 6; k++) {
            float s = (float)k * r->step;
            if (s - last_pole_s < 38.0f || w->pole_count + 2 >= HM_MAX_POLES) continue;
            last_pole_s = s;

            hm_vec2 p0 = r->points[k];
            hm_vec2 p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            if (seg < 1e-4f) continue;
            float tx = dx / seg, tz = dz / seg;
            float lx = tz, lz = -tx;

            float w_right = fabsf(r->piste[k].x);
            float w_left  = fabsf(r->piste[k].y);
            if (w_right > 4.5f) {
                float rx = p0.x - lx * (w_right - 0.6f);
                float rz = p0.y - lz * (w_right - 0.6f);
                /* Only place edge pole if it does NOT sit inside another run's piste! */
                if (hm_slice_outside_pistes(slice, ri, rx, rz) > 1.5f && !near_village_or_lake(w, rx, rz, 0.0f)) {
                    w->poles[w->pole_count++] = (hm_pole_instance){
                        rx, hm_slice_height(slice, rx, rz), rz, 2.2f,
                        0.748f, 0.022f, 0.017f, -1.0f
                    };
                }
            }
            if (w_left > 4.5f && w->pole_count < HM_MAX_POLES) {
                float lpx = p0.x + lx * (w_left - 0.6f);
                float lpz = p0.y + lz * (w_left - 0.6f);
                if (hm_slice_outside_pistes(slice, ri, lpx, lpz) > 1.5f && !near_village_or_lake(w, lpx, lpz, 0.0f)) {
                    w->poles[w->pole_count++] = (hm_pole_instance){
                        lpx, hm_slice_height(slice, lpx, lpz), lpz, 2.2f,
                        0.017f, 0.163f, 0.748f, -1.0f
                    };
                }
            }
        }

        /* 3. Per-Run Slalom Gates in stretches between kickers (`slopeGates.ts`: 6.5 m wide, red/blue), 140 m apart or more (`GATES.every` in `slope.ts`) */
        float last_gate_s = 50.0f;
        bool gate_red = true;
        for (int k = 16; k < r->count - 20; k++) {
            float s = (float)k * r->step;
            if (s - last_gate_s < 140.0f) continue;
            if (kicker_near_s(w, ri, s, 32.0f)) continue;
            if (w->gate_count >= HM_MAX_GATES || w->pole_count + 2 >= HM_MAX_POLES) break;

            hm_vec2 p0 = r->points[k];
            hm_vec2 p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            if (seg < 1e-4f) continue;
            float tx = dx / seg, tz = dz / seg;
            float lx = tz, lz = -tx;
            if (near_village_or_lake(w, p0.x, p0.y, 12.0f)) continue;

            /* Avoid spawning overlapping gates on merged stretches already gated by an earlier run */
            bool dup_gate = false;
            for (int e = 0; e < w->gate_count; e++) {
                float mx = 0.5f * (w->gates[e].x0 + w->gates[e].x1);
                float mz = 0.5f * (w->gates[e].z0 + w->gates[e].z1);
                float ddx = p0.x - mx, ddz = p0.y - mz;
                if (ddx * ddx + ddz * ddz < 36.0f * 36.0f) { dup_gate = true; break; }
            }
            if (dup_gate) continue;

            float lo = r->piste[k].x, hi = r->piste[k].y;
            float wide = 6.5f; /* exact GATE.wide from slopeGates.ts */
            float half_g = wide * 0.5f;
            float margin = half_g + 2.5f;
            if (hi - lo < wide + 5.0f) continue;

            float mid = 0.5f * (lo + hi);
            float avail = fminf(hi - mid - margin, mid - lo - margin);
            float swing = fminf(fmaxf(avail, 0.0f), 4.8f);
            float left_off = mid + (gate_red ? -swing : swing);

            float gx0 = p0.x + lx * (left_off - half_g);
            float gz0 = p0.y + lz * (left_off - half_g);
            float gx1 = p0.x + lx * (left_off + half_g);
            float gz1 = p0.y + lz * (left_off + half_g);
            float gy0 = hm_slice_height(slice, gx0, gz0);
            float gy1 = hm_slice_height(slice, gx1, gz1);

            float cr = gate_red ? 0.6867f : 0.0123f; /* `RED` 0xd8262c, `BLUE` 0x1d63d8 (`slopeGates.ts`), linear */
            float cg = gate_red ? 0.0194f : 0.1248f;
            float cb = gate_red ? 0.0252f : 0.6867f;
            /* Pole 0 flag points inward (+lx, +lz); Pole 1 flag points inward (-lx, -lz) */
            float yaw0 = atan2f(-lz, lx);
            float yaw1 = atan2f( lz, -lx);

            int idx0 = w->pole_count++;
            w->poles[idx0] = (hm_pole_instance){ gx0, gy0, gz0, 2.35f, cr, cg, cb, yaw0 };
            int idx1 = w->pole_count++;
            w->poles[idx1] = (hm_pole_instance){ gx1, gy1, gz1, 2.35f, cr, cg, cb, yaw1 };

            w->gates[w->gate_count++] = (hm_gate){
                .run_idx = ri,
                .s = s,
                .left = left_off,
                .wide = wide,
                .pole0 = idx0,
                .pole1 = idx1,
                .is_red = gate_red,
                .state = HM_GATE_AHEAD,
                .x0 = gx0, .y0 = gy0, .z0 = gz0,
                .x1 = gx1, .y1 = gy1, .z1 = gz1
            };

            last_gate_s = s;
            gate_red = !gate_red;
        }
    }
    w->poles_dirty = true;
}

void hm_world_set_gate_state(hm_world *w, int gate_idx, hm_gate_state state) {
    if (gate_idx < 0 || gate_idx >= w->gate_count) return;
    hm_gate *g = &w->gates[gate_idx];
    if (g->state == state) return;
    g->state = state;

    float cr, cg, cb;
    if (state == HM_GATE_PASSED) {
        cr = 1.0f; cg = 0.5395f; cb = 0.0331f; /* Gold (`0xffc233`, linear) */
    } else if (state == HM_GATE_MISSED) {
        cr = 0.2051f; cg = 0.2307f; cb = 0.2789f; /* Grey (`0x7d8490`, linear) */
    } else {
        cr = g->is_red ? 0.6867f : 0.0123f;
        cg = g->is_red ? 0.0194f : 0.1248f;
        cb = g->is_red ? 0.0252f : 0.6867f;
    }
    if (g->pole0 >= 0 && g->pole0 < w->pole_count) {
        w->poles[g->pole0].r = cr; w->poles[g->pole0].g = cg; w->poles[g->pole0].b = cb;
    }
    if (g->pole1 >= 0 && g->pole1 < w->pole_count) {
        w->poles[g->pole1].r = cr; w->poles[g->pole1].g = cg; w->poles[g->pole1].b = cb;
    }
    w->poles_dirty = true;
}

void hm_world_reset_gates(hm_world *w, int run_idx) {
    for (int i = 0; i < w->gate_count; i++) {
        if (run_idx < 0 || w->gates[i].run_idx == run_idx) {
            hm_world_set_gate_state(w, i, HM_GATE_AHEAD);
        }
    }
}

static void where_free(hm_where *w) { free(w->start); free(w->item); memset(w, 0, sizeof(*w)); }

/* Lays out `n` things by where they stand: `x` and `z` the first one's, each next `stride` bytes on. Once they stand: they are not moved but up and down. */
static void where_lay(hm_where *w, const float *x, const float *z, size_t stride, int n) {
#define AT_(p, i) (*(const float *)((const char *)(p) + (size_t)(i) * stride))
    float x0 = AT_(x, 0), x1 = x0, z0 = AT_(z, 0), z1 = z0;
    for (int i = 1; i < n; i++) { x0 = fminf(x0, AT_(x, i)); x1 = fmaxf(x1, AT_(x, i)); z0 = fminf(z0, AT_(z, i)); z1 = fmaxf(z1, AT_(z, i)); }
    w->x0 = x0; w->z0 = z0; w->nx = (int)((x1 - x0) / HM_WHERE_CELL) + 1; w->nz = (int)((z1 - z0) / HM_WHERE_CELL) + 1;
    size_t cells = (size_t)w->nx * (size_t)w->nz;
    w->start = (int *)calloc(cells + 1, sizeof(int)); w->item = (int *)malloc((size_t)n * sizeof(int));
    int *next = (int *)malloc(cells * sizeof(int));
    if (!w->start || !w->item || !next) { free(next); where_free(w); return; }
#define SQUARE_(i) ((size_t)((AT_(z, i) - z0) / HM_WHERE_CELL) * (size_t)w->nx + (size_t)((AT_(x, i) - x0) / HM_WHERE_CELL))
    for (int i = 0; i < n; i++) w->start[SQUARE_(i) + 1]++;
    for (size_t c = 0; c < cells; c++) w->start[c + 1] += w->start[c];
    memcpy(next, w->start, cells * sizeof(int));
    for (int i = 0; i < n; i++) w->item[next[SQUARE_(i)]++] = i;
    free(next);
#undef SQUARE_
#undef AT_
}

void hm_world_build(hm_world *w, hm_slice *slice, const char *village_path) {
    memset(w, 0, sizeof(*w));
    w->rng_state = 0xC0FFEE19u;

    /* 1. Load village JSON first */
    load_village(w, slice, village_path);

    /* 2. Narrow pistes through Threewaters & level every house pad + square in `slice` BEFORE CDLOD! */
    if (w->house_count > 0) {
        hm_slice_narrow_pistes(slice);
        hm_level_pad pads[HM_MAX_HOUSES];
        for (int i = 0; i < w->house_count; i++) {
            pads[i] = (hm_level_pad){
                w->houses[i].x, w->houses[i].y, w->houses[i].z,
                w->houses[i].w, w->houses[i].d, w->houses[i].turn
            };
        }
        hm_slice_level_village(slice, pads, w->house_count, &w->square);
    }

    /* 3. Populate forest, boulders, pistes, gates & kickers against final leveled terrain */
    populate_forest(w, slice);
    populate_boulders(w, slice);
    if (w->total_trees > 0) where_lay(&w->trees_where, &w->all_trees[0].x, &w->all_trees[0].z, sizeof(hm_tree_instance), w->total_trees);
    if (w->total_boulders > 0) where_lay(&w->boulders_where, &w->all_boulders[0].x, &w->all_boulders[0].z, sizeof(hm_boulder_instance), w->total_boulders);
    w->boulders_reach = 0.0f;
    for (int i = 0; i < w->total_boulders; i++) w->boulders_reach = fmaxf(w->boulders_reach, fmaxf(w->all_boulders[i].sx, w->all_boulders[i].sz) * 0.78f);
    populate_pistes_and_kickers(w, slice);

    /* 3b. Collect Threewaters village street lamps, square brazier, bridge lamps, shore lamps & rink torches
     *     so both Windows and macOS upload the 16 nearest warm pools outdoors at night (`u.dungeon_lights`). */
    w->lamp_light_count = 0;
    if (w->square.valid) {
        const hm_level_square *sq = &w->square;
        float al = sq->along, ac = sq->across;
        static const float sq_lp[6][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1}, {0,-1}, {0,1} };
        for (int i = 0; i < 6 && w->lamp_light_count < HM_MAX_LAMP_LIGHTS; i++) {
            float lx = sq->x + sq->ax * sq_lp[i][0] * (al - 0.6f) - sq->az * sq_lp[i][1] * (ac - 0.6f);
            float lz = sq->z + sq->az * sq_lp[i][0] * (al - 0.6f) + sq->ax * sq_lp[i][1] * (ac - 0.6f);
            w->lamp_lights[w->lamp_light_count++] = (hm_vec4){ lx, hm_slice_height(slice, lx, lz) + 3.45f, lz, 1.38f };
        }
        if (w->lamp_light_count < HM_MAX_LAMP_LIGHTS) {
            float fx = sq->x + sq->ax * 6.0f - sq->az * 5.5f;
            float fz = sq->z + sq->az * 6.0f + sq->ax * 5.5f;
            w->lamp_lights[w->lamp_light_count++] = (hm_vec4){ fx, hm_slice_height(slice, fx, fz) + 1.35f, fz, 1.65f };
        }
    }
    if (w->lake.street_count > 1) {
        float s = 0.0f, next = 6.0f;
        int side = 1;
        for (int k = 0; k + 1 < w->lake.street_count && w->lamp_light_count < HM_MAX_LAMP_LIGHTS; k++) {
            float ax = w->lake.street[k].x, az = w->lake.street[k].y;
            float bx = w->lake.street[k + 1].x, bz = w->lake.street[k + 1].y;
            float l = hypotf(bx - ax, bz - az);
            if (l < 0.1f) continue;
            float dx = (bx - ax) / l, dz = (bz - az) / l;
            while (next <= s + l && w->lamp_light_count < HM_MAX_LAMP_LIGHTS) {
                float a = next - s;
                float lx = ax + dx * a - dz * (float)side * 3.1f;
                float lz = az + dz * a + dx * (float)side * 3.1f;
                bool in_sq = false;
                if (w->square.valid) {
                    const hm_level_square *sq = &w->square;
                    float du = fabsf((lx - sq->x) * sq->ax + (lz - sq->z) * sq->az);
                    float dv = fabsf(-(lx - sq->x) * sq->az + (lz - sq->z) * sq->ax);
                    in_sq = (du < sq->along + 3.0f && dv < sq->across + 3.0f);
                }
                if (!in_sq) {
                    w->lamp_lights[w->lamp_light_count++] = (hm_vec4){ lx, hm_slice_height(slice, lx, lz) + 3.45f, lz, 1.35f };
                }
                next += 21.0f;
                side = -side;
            }
            s += l;
        }
    }
    if (w->lake.valid) {
        if (w->lake.has_bridge) {
            hm_vec2 a = w->lake.bridge[0], b = w->lake.bridge[1];
            float blen = hypotf(b.x - a.x, b.y - a.y);
            if (blen > 0.5f) {
                float dx = (b.x - a.x) / blen, dz = (b.y - a.y) / blen;
                for (int ti = 0; ti < 2 && w->lamp_light_count < HM_MAX_LAMP_LIGHTS; ti++) {
                    float px = (ti == 0 ? a.x : b.x) - dz * 1.7f;
                    float pz = (ti == 0 ? a.y : b.y) + dx * 1.7f;
                    w->lamp_lights[w->lamp_light_count++] = (hm_vec4){ px, hm_slice_height(slice, px, pz) + 3.45f, pz, 1.35f };
                }
            }
        }
        if (w->lake.shore_count > 1) {
            float s = 0.0f, next = 10.0f;
            for (int k = 0; k + 1 < w->lake.shore_count && w->lamp_light_count < HM_MAX_LAMP_LIGHTS; k++) {
                float ax = w->lake.shore[k].x, az = w->lake.shore[k].y;
                float bx = w->lake.shore[k + 1].x, bz = w->lake.shore[k + 1].y;
                float l = hypotf(bx - ax, bz - az);
                if (l < 0.1f) continue;
                float dx = (bx - ax) / l, dz = (bz - az) / l;
                while (next <= s + l && w->lamp_light_count < HM_MAX_LAMP_LIGHTS) {
                    float a = next - s, mx = ax + dx * a, mz = az + dz * a;
                    float h_pos = hm_slice_height(slice, mx - dz * 3.0f, mz + dx * 3.0f);
                    float h_neg = hm_slice_height(slice, mx + dz * 3.0f, mz - dx * 3.0f);
                    int side = (h_pos >= h_neg) ? 1 : -1;
                    float lx = mx - dz * (float)side * 2.2f, lz = mz + dx * (float)side * 2.2f;
                    float ly = hm_slice_height(slice, lx, lz);
                    if (ly > w->lake.level + 0.3f) {
                        w->lamp_lights[w->lamp_light_count++] = (hm_vec4){ lx, ly + 3.45f, lz, 1.32f };
                    }
                    next += 24.0f;
                }
                s += l;
            }
        }
        if (w->lake.has_rink) {
            float ry = fmaxf(w->lake.level, hm_slice_height(slice, w->lake.rink_x, w->lake.rink_z)) + 0.10f;
            for (int ri = 0; ri < 4 && w->lamp_light_count < HM_MAX_LAMP_LIGHTS; ri++) {
                float ang = (float)ri * 1.5707963f + 0.785398f;
                float rx = w->lake.rink_x + cosf(ang) * (w->lake.rink_r + 1.0f);
                float rz = w->lake.rink_z + sinf(ang) * (w->lake.rink_r + 1.0f);
                w->lamp_lights[w->lamp_light_count++] = (hm_vec4){ rx, ry + 1.85f, rz, 1.25f };
            }
        }
    }

    for (int i = 0; i < HM_MAX_SNOW_FLAKES; i++) {
        w->snow_offsets[i * 4 + 0] = wrng_f(&w->rng_state) * 140.0f;
        w->snow_offsets[i * 4 + 1] = wrng_f(&w->rng_state) * 60.0f;
        w->snow_offsets[i * 4 + 2] = wrng_f(&w->rng_state) * 140.0f;
        w->snow_offsets[i * 4 + 3] = wrng_f(&w->rng_state) * 6.2831853f;
    }

    /* Populate soaring alpine birds (`slopeAir.ts`) circling high over peaks & Threewaters */
    w->bird_count = HM_MAX_BIRDS;
    for (int i = 0; i < w->bird_count; i++) {
        int ri = (slice->run_count > 0) ? (i % slice->run_count) : 0;
        const hm_run *r = &slice->runs[ri];
        int k = (r->count > 10) ? ((i * 73) % (r->count - 8) + 4) : 0;
        hm_vec2 p = r->points[k];
        float gy = hm_slice_height(slice, p.x, p.y);
        w->birds[i] = (hm_bird){
            .cx = p.x, .cy = gy + 45.0f + wrng_f(&w->rng_state) * 55.0f, .cz = p.y,
            .radius = 40.0f + wrng_f(&w->rng_state) * 55.0f,
            .speed = 0.22f + wrng_f(&w->rng_state) * 0.18f,
            .phase = wrng_f(&w->rng_state) * 6.2831853f,
            .x = p.x, .y = gy + 50.0f, .z = p.y, .yaw = 0, .wing_phase = 0
        };
    }

    /* Plan off-piste Forgotten Slope backcountry trail beside Run 0 (`slopeTrail.ts`) */
    w->trail_count = 0;
    if (slice->run_count > 0 && slice->runs[0].count > 80) {
        const hm_run *r = &slice->runs[0];
        for (int i = 0; i < HM_MAX_TRAIL_PTS; i++) {
            int k = 30 + (i * (r->count - 70)) / HM_MAX_TRAIL_PTS;
            hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = fmaxf(sqrtf(dx * dx + dz * dz), 1e-4f);
            float lx = dz / seg, lz = -dx / seg;
            float off = 32.0f + sinf((float)i * 0.55f) * 14.0f;
            float tx = p0.x + lx * off, tz = p0.y + lz * off;
            w->trail_pts[w->trail_count++] = hm_v3(tx, hm_slice_height(slice, tx, tz) + 0.4f, tz);
        }
    }
}

/* `farHash`, `farNoise` and `faceForm` of the shaders, off the graphics card: a face's ribs are to stand where they are drawn. */
static float rock_fract(float v) { return v - floorf(v); }
static float rock_hash(float x, float y) {
    float a = rock_fract(x * 0.1031f), b = rock_fract(y * 0.1031f), c = a;
    float d = a * (b + 33.33f) + b * (c + 33.33f) + c * (a + 33.33f);
    return rock_fract(((a + d) + (b + d)) * (c + d));
}
static float rock_noise(float x, float y) {
    float ix = floorf(x), iy = floorf(y), fx = x - ix, fy = y - iy, sx = fx * fx * (3.0f - 2.0f * fx), sy = fy * fy * (3.0f - 2.0f * fy);
    float a = rock_hash(ix, iy), b = rock_hash(ix + 1.0f, iy), c = rock_hash(ix, iy + 1.0f), d = rock_hash(ix + 1.0f, iy + 1.0f);
    return (a + (b - a) * sx) * (1.0f - sy) + (c + (d - c) * sx) * sy;
}
static float rock_line(float x, float y) {
    float t = rock_noise(x, y) * 2.0f - 1.0f, w = 1.0f - sqrtf(t * t + 0.0484f) + 0.22f;
    return w * w;
}
static float rock_form(float sx, float y) {
    float wv = rock_noise(sx / 37.0f + 5.3f, y / 61.0f + 5.3f);
    return rock_line(sx / 19.0f + wv * 1.6f + 1.7f, y / 48.0f + 1.7f) * 0.8f + rock_line(sx / 7.3f + wv * 2.4f + 8.2f, y / 17.0f + 8.2f) * 0.5f;
}
static float rock_smooth(float t) { t = hm_clampf(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

/* The land about the pistes laid higher where its rock stands out of the snow: `risenUp` in `game/slopeLand.ts` and `rockRiseAt` in
 * `src/render/siteMaterial.ts`, which say why. Here, once, and not by the graphics card at each point as it is drawn: carved over
 * afterwards it is whole crags, where each point raised by itself was a spike; and the ride goes over it as it is drawn. */
static void raise_rock(hm_slice *slice, const uint8_t *held, const hm_vec3 *clear, int n) {
    hm_grid *g = &slice->near_grid;
    const int nx = g->nx, nz = g->nz;
    const size_t all = (size_t)nx * (size_t)nz;
    float *was = (float *)malloc(all * sizeof(float));
    uint8_t *far = (uint8_t *)malloc(all);
    if (!was || !far) { free(was); free(far); return; }
    memcpy(was, g->data, all * sizeof(float));
    /* (How far each point is from the pistes' snow or a hole, in thirds of a cell: 255, far enough.) */
    #define FAR_AT(i, j) ((i) < 0 || (j) < 0 || (i) >= nx || (j) >= nz ? 255 : (int)far[(size_t)(j) * nx + (i)])
    #define NEARER(v, i, j, by) do { int o = FAR_AT(i, j) + (by); if (o < (v)) (v) = o; } while (0)
    for (size_t k = 0; k < all; k++) far[k] = (isnan(was[k]) || held[k]) ? 0 : 255;
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
        int v = far[(size_t)j * nx + i];
        NEARER(v, i - 1, j, 3); NEARER(v, i, j - 1, 3); NEARER(v, i - 1, j - 1, 4); NEARER(v, i + 1, j - 1, 4);
        far[(size_t)j * nx + i] = (uint8_t)v;
    }
    for (int j = nz - 1; j >= 0; j--) for (int i = nx - 1; i >= 0; i--) {
        int v = far[(size_t)j * nx + i];
        NEARER(v, i + 1, j, 3); NEARER(v, i, j + 1, 3); NEARER(v, i + 1, j + 1, 4); NEARER(v, i - 1, j + 1, 4);
        far[(size_t)j * nx + i] = (uint8_t)v;
    }
    #undef NEARER
    #undef FAR_AT
    const float s2 = 4.0f * g->cell;
    /* (What the snow's rule begins from, `SNOW_LIES` in the shaders.) */
    const float lies = 0.75f + 0.19f * HM_SNOW_DEEPER;
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
        size_t k = (size_t)j * nx + i;
        float y = was[k];
        if (isnan(y)) continue;
        float open = rock_smooth(((float)far[k] / 3.0f * g->cell - 4.0f) / 16.0f);
        if (open <= 0.0f) continue;
        int il = i < 2 ? 0 : i - 2, ir = i + 2 >= nx ? nx - 1 : i + 2, ju = j < 2 ? 0 : j - 2, jd = j + 2 >= nz ? nz - 1 : j + 2;
        float l = was[(size_t)j * nx + il], r = was[(size_t)j * nx + ir], u = was[(size_t)ju * nx + i], d = was[(size_t)jd * nx + i];
        if (isnan(l) || isnan(r) || isnan(u) || isnan(d)) continue;
        float w = world_slope_of(slice, y), gx = w * (r - l) / s2, gz = w * (d - u) / s2, up = 1.0f / sqrtf(gx * gx + 1.0f + gz * gz);
        if (up > 0.72f) continue;
        float x = g->x0 + (float)i * g->cell, z = g->z0 + (float)j * g->cell;
        for (int c = 0; c < n; c++) open *= rock_smooth((hypotf(x - clear[c].x, z - clear[c].z) - 14.0f) / 16.0f);
        if (open <= 0.0f) continue;
        float steep = rock_smooth((0.72f - up) / 0.2f), wz = gx * gx, wx = gz * gz;
        float form = (rock_form(x, y) * wx + rock_form(z, y) * wz) / fmaxf(wx + wz, 0.0001f);
        float bare = 1.0f - rock_smooth((lies + (up - 0.8f) * 2.4f - (form - 0.84f) * steep * 1.4f) / 0.12f);
        g->data[k] = y + open * bare * steep * (1.0f + 4.5f * fmaxf(form - 0.55f, 0.0f));
    }
    free(was); free(far);
}

void hm_world_refine_land(hm_world *w, hm_slice *slice, const hm_vec3 *clear, int n_clear) {
    hm_grid *g = &slice->near_grid;
    /* (The trees and the boulders standing deeper in the snow, on any land.) */
    for (int i = 0; i < w->total_trees; i++) w->all_trees[i].y -= HM_SNOW_DEEPER * 0.8f;
    for (int i = 0; i < w->total_boulders; i++) w->all_boulders[i].y -= HM_SNOW_DEEPER * 0.8f;
    /* (Only a land whose mountains have been sculpted, as in `sliceLand`.) */
    if (slice->run_count < 1 || slice->runs[0].squash_shade <= 0.0f || g->nx < 8 || g->nz < 8) return;
    size_t n = (size_t)g->nx * (size_t)g->nz, stood = (size_t)w->total_trees + (size_t)w->total_boulders;
    int fx = g->nx * 2 - 1, fz = g->nz * 2 - 1;
    uint8_t *held = (uint8_t *)malloc(n);
    float *fine = (float *)malloc((size_t)fx * (size_t)fz * sizeof(float)), *was = (float *)malloc((stood + 1) * sizeof(float));
    if (!held || !fine || !was) { free(held); free(fine); free(was); return; }
    for (int j = 0; j < g->nz; j++) for (int i = 0; i < g->nx; i++) {
        held[(size_t)j * g->nx + i] = !isnan(hm_grid_sample(&slice->snow, g->x0 + (float)i * g->cell, g->z0 + (float)j * g->cell));
    }
    for (int i = 0; i < w->total_trees; i++) was[i] = hm_slice_height(slice, w->all_trees[i].x, w->all_trees[i].z);
    for (int i = 0; i < w->total_boulders; i++) was[w->total_trees + i] = hm_slice_height(slice, w->all_boulders[i].x, w->all_boulders[i].z);
    raise_rock(slice, held, clear, n_clear);
    hm_proc_fine_land(g->data, held, g->nx, g->nz, g->x0, g->z0, g->cell, HM_SNOW_DEEPER, fine);
    free(g->data);
    g->data = fine; g->nx = fx; g->nz = fz; g->cell *= 0.5f;
    for (int i = 0; i < w->total_trees; i++) w->all_trees[i].y += hm_slice_height(slice, w->all_trees[i].x, w->all_trees[i].z) - was[i];
    for (int i = 0; i < w->total_boulders; i++) w->all_boulders[i].y += hm_slice_height(slice, w->all_boulders[i].x, w->all_boulders[i].z) - was[w->total_trees + i];
    free(held); free(was);
}

void hm_world_free(hm_world *w) {
    if (!w) return;
    free(w->all_trees);
    where_free(&w->trees_where); where_free(&w->boulders_where);
    free(w->woods_cover);
    free(w->all_boulders);
    memset(w, 0, sizeof(*w));
}

void hm_world_cull_trees(hm_world *w,
                         hm_vec3 cam_pos,
                         hm_vec3 focus_pos,
                         const hm_frustum *frustum,
                         float lod_scale) {
    w->visible_tree_count = 0;
    w->mid_tree_count = 0;
    w->far_tree_count = 0;
    w->shadow_tree_count = 0;

    /* Exact 3-tier `treeLevels` distances from `game/slopeTrees.ts` L287-290:
     *   - Near (`whole` w/ 3D boughSprig):  0 .. 75..105m (per-tree own jitter so no hard pop line!)
     *   - Mid  (`simple` w/ creased cards): 75..105m .. 230..290m
     *   - Far  (`painted` fir billboards):  230..290m .. 2400m */
    float lod_boost = hm_clampf(sqrtf(fmaxf(lod_scale, 0.45f)), 0.75f, 1.45f);
    float near_lo = 75.0f * lod_boost,  near_hi = 105.0f * lod_boost;
    float far_lo  = 230.0f * lod_boost, far_hi  = 290.0f * lod_boost;
    float max_dist = 2400.0f;
    float max_d2 = max_dist * max_dist;
    const float shadow_d2 = 105.0f * 105.0f;

    for (int i = 0; i < w->total_trees; i++) {
        const hm_tree_instance *t = &w->all_trees[i];

        float fx = t->x - focus_pos.x, fz = t->z - focus_pos.z;
        if (fx * fx + fz * fz < shadow_d2 && w->shadow_tree_count < HM_MAX_SHADOW_TREES) {
            w->shadow_trees[w->shadow_tree_count++] = *t;
        }

        float dx = t->x - cam_pos.x, dy = t->y - cam_pos.y, dz = t->z - cam_pos.z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > max_d2) continue;

        float r = t->scale * 0.42f;
        if (!hm_frustum_aabb_visible(frustum,
                                     t->x - r, t->y - 0.5f, t->z - r,
                                     t->x + r, t->y + t->scale * 1.05f, t->z + r)) {
            continue;
        }

        float d = sqrtf(d2);
        /* Per-tree randomized transition thresholds (`treeShare` using `own = t->tint`) */
        float cut_near = near_lo + (near_hi - near_lo) * t->tint;
        float cut_far  = far_lo  + (far_hi  - far_lo)  * t->tint;
        if (d < cut_near) {
            if (w->visible_tree_count < HM_MAX_VISIBLE_TREES) {
                w->visible_trees[w->visible_tree_count++] = *t;
            }
        } else if (d < cut_far) {
            if (w->mid_tree_count < HM_MAX_VISIBLE_TREES) {
                w->mid_trees[w->mid_tree_count++] = *t;
            }
        } else {
            if (w->far_tree_count < HM_MAX_VISIBLE_TREES) {
                w->far_trees[w->far_tree_count++] = *t;
            }
        }
    }

    w->visible_boulder_count = 0;
    w->shadow_boulder_count = 0;
    float bmax_d2 = fminf(max_d2, 900.0f * 900.0f);
    for (int i = 0; i < w->total_boulders; i++) {
        const hm_boulder_instance *b = &w->all_boulders[i];
        float fx = b->x - focus_pos.x, fz = b->z - focus_pos.z;
        if (fx * fx + fz * fz < shadow_d2 && w->shadow_boulder_count < HM_MAX_SHADOW_BOULDERS) {
            w->shadow_boulders[w->shadow_boulder_count++] = *b;
        }
        float dx = b->x - cam_pos.x, dy = b->y - cam_pos.y, dz = b->z - cam_pos.z;
        if (dx * dx + dy * dy + dz * dz > bmax_d2) continue;
        float r = fmaxf(b->sx, fmaxf(b->sy, b->sz)) * 1.25f;
        if (!hm_frustum_aabb_visible(frustum, b->x - r, b->y - r, b->z - r, b->x + r, b->y + r, b->z + r)) continue;
        if (w->visible_boulder_count < HM_MAX_VISIBLE_BOULDERS) {
            w->visible_boulders[w->visible_boulder_count++] = *b;
        }
    }
}

void hm_world_reset_tracks(hm_world *w) {
    w->track_head = 0;
    w->track_count = 0;
    w->track_active = false;
    w->track_vert_count = 0;
}

static void push_track_quad(hm_world *w,
                            hm_vec3 a0, hm_vec3 a1, hm_vec3 b0, hm_vec3 b1,
                            hm_vec3 n0, hm_vec3 n1,
                            float age0, float age1,
                            float skid0, float skid1,
                            float deep0, float deep1,
                            float ax0, float az0, float ax1, float az1) {
    if (w->track_vert_count + 6 > HM_TRACK_MAX_SEGMENTS * 24) return;
    hm_track_vert *v = &w->track_verts[w->track_vert_count];
    v[0] = (hm_track_vert){ a0.x, a0.y, a0.z, n0.x, n0.y, n0.z, age0, 0.0f, skid0, deep0, ax0, az0 };
    v[1] = (hm_track_vert){ b0.x, b0.y, b0.z, n1.x, n1.y, n1.z, age1, 0.0f, skid1, deep1, ax1, az1 };
    v[2] = (hm_track_vert){ a1.x, a1.y, a1.z, n0.x, n0.y, n0.z, age0, 1.0f, skid0, deep0, ax0, az0 };
    v[3] = (hm_track_vert){ a1.x, a1.y, a1.z, n0.x, n0.y, n0.z, age0, 1.0f, skid0, deep0, ax0, az0 };
    v[4] = (hm_track_vert){ b0.x, b0.y, b0.z, n1.x, n1.y, n1.z, age1, 0.0f, skid1, deep1, ax1, az1 };
    v[5] = (hm_track_vert){ b1.x, b1.y, b1.z, n1.x, n1.y, n1.z, age1, 1.0f, skid1, deep1, ax1, az1 };
    w->track_vert_count += 6;
}

void hm_world_update_fx(hm_world *w,
                        const hm_slice *slice,
                        hm_vec3 cam_pos,
                        hm_vec3 skier_pos,
                        float skier_heading,
                        float skier_speed,
                        float skier_skid,
                        bool skier_airborne,
                        bool on_foot,
                        bool in_interior,
                        float breath_h,
                        float breath_fwd,
                        float land_impulse,
                        float snow_intensity,
                        float dt,
                        float time_sec) {
    for (int i = 0; i < w->track_count; i++) {
        w->track_ring[i].age += dt * 0.008f;
    }

    float deep = 1.0f - (float)sample_piste(slice, skier_pos.x, skier_pos.z) / 255.0f;
    float skid_clamped = hm_clampf(skier_skid, 0.0f, 1.0f);

    if (on_foot && !skier_airborne && !in_interior) {
        /* Stamp alternating compact boot/hoof prints into snow while walking outdoors. */
        w->track_active = false;
        float ddx = skier_pos.x - w->last_foot_x;
        float ddz = skier_pos.z - w->last_foot_z;
        if (ddx * ddx + ddz * ddz > 0.62f * 0.62f) {
            float fx = sinf(skier_heading), fz = cosf(skier_heading);
            float rx = cosf(skier_heading), rz = -sinf(skier_heading);
            float side = w->foot_step_left ? -0.15f : 0.15f;
            w->foot_step_left = !w->foot_step_left;
            float cx = skier_pos.x + rx * side;
            float cz = skier_pos.z + rz * side;
            float bx = cx - fx * 0.14f, bz = cz - fz * 0.14f;
            float tx = cx + fx * 0.16f, tz = cz + fz * 0.16f;
            hm_vec3 nrm = hm_slice_normal(slice, cx, cz);

            hm_track_node heel;
            heel.lx = bx; heel.lz = bz; heel.ly = hm_slice_height(slice, bx, bz) + 0.045f;
            heel.rx = bx; heel.rz = bz; heel.ry = heel.ly;
            heel.heading = skier_heading;
            heel.age = 0.08f;
            heel.half_w = 0.085f;
            heel.skid = 0.18f;
            heel.deep = deep;
            heel.norm = nrm;
            heel.connected = false;
            w->track_ring[w->track_head] = heel;
            w->track_head = (w->track_head + 1) % HM_TRACK_MAX_SEGMENTS;
            if (w->track_count < HM_TRACK_MAX_SEGMENTS) w->track_count++;

            hm_track_node toe = heel;
            toe.lx = tx; toe.lz = tz; toe.ly = hm_slice_height(slice, tx, tz) + 0.045f;
            toe.rx = tx; toe.rz = tz; toe.ry = toe.ly;
            toe.connected = true;
            w->track_ring[w->track_head] = toe;
            w->track_head = (w->track_head + 1) % HM_TRACK_MAX_SEGMENTS;
            if (w->track_count < HM_TRACK_MAX_SEGMENTS) w->track_count++;

            w->last_foot_x = skier_pos.x;
            w->last_foot_z = skier_pos.z;
        }
    } else if (skier_airborne || on_foot) {
        w->track_active = false;
    } else {
        float ddx = skier_pos.x - w->last_track_x;
        float ddz = skier_pos.z - w->last_track_z;
        if (!w->track_active || ddx * ddx + ddz * ddz > 0.45f * 0.45f) {
            float rx = cosf(skier_heading), rz = -sinf(skier_heading);
            float lx = skier_pos.x - rx * 0.22f, lz = skier_pos.z - rz * 0.22f;
            float rpx = skier_pos.x + rx * 0.22f, rpz = skier_pos.z + rz * 0.22f;

            hm_track_node node;
            node.lx = lx; node.lz = lz; node.ly = hm_slice_height(slice, lx, lz) + 0.055f;
            node.rx = rpx; node.rz = rpz; node.ry = hm_slice_height(slice, rpx, rpz) + 0.055f;
            node.heading = skier_heading;
            node.age = 0.0f;
            node.half_w = 0.055f + 0.42f * skid_clamped + 0.09f * deep;
            node.skid = skid_clamped;
            node.deep = deep;
            node.norm = hm_slice_normal(slice, skier_pos.x, skier_pos.z);
            node.connected = w->track_active;

            w->track_ring[w->track_head] = node;
            w->track_head = (w->track_head + 1) % HM_TRACK_MAX_SEGMENTS;
            if (w->track_count < HM_TRACK_MAX_SEGMENTS) w->track_count++;

            w->last_track_x = skier_pos.x;
            w->last_track_z = skier_pos.z;
            w->track_active = true;
        }
    }

    w->track_vert_count = 0;
    int start = (w->track_count == HM_TRACK_MAX_SEGMENTS) ? w->track_head : 0;
    for (int k = 1; k < w->track_count; k++) {
        int i0 = (start + k - 1) % HM_TRACK_MAX_SEGMENTS;
        int i1 = (start + k) % HM_TRACK_MAX_SEGMENTS;
        const hm_track_node *n0 = &w->track_ring[i0];
        const hm_track_node *n1 = &w->track_ring[i1];
        if (!n1->connected || n0->age >= 1.0f) continue;

        float ax0 = cosf(n0->heading), az0 = -sinf(n0->heading);
        float ax1 = cosf(n1->heading), az1 = -sinf(n1->heading);
        float r0x = ax0 * n0->half_w, r0z = az0 * n0->half_w;
        float r1x = ax1 * n1->half_w, r1z = az1 * n1->half_w;
        float age0 = hm_clampf(n0->age, 0.0f, 1.0f), age1 = hm_clampf(n1->age, 0.0f, 1.0f);

        push_track_quad(w,
            hm_v3(n0->lx - r0x, n0->ly, n0->lz - r0z),
            hm_v3(n0->lx + r0x, n0->ly, n0->lz + r0z),
            hm_v3(n1->lx - r1x, n1->ly, n1->lz - r1z),
            hm_v3(n1->lx + r1x, n1->ly, n1->lz + r1z),
            n0->norm, n1->norm, age0, age1, n0->skid, n1->skid, n0->deep, n1->deep, ax0, az0, ax1, az1);
        push_track_quad(w,
            hm_v3(n0->rx - r0x, n0->ry, n0->rz - r0z),
            hm_v3(n0->rx + r0x, n0->ry, n0->rz + r0z),
            hm_v3(n1->rx - r1x, n1->ry, n1->rz - r1z),
            hm_v3(n1->rx + r1x, n1->ry, n1->rz + r1z),
            n0->norm, n1->norm, age0, age1, n0->skid, n1->skid, n0->deep, n1->deep, ax0, az0, ax1, az1);
    }

    int spawn = 0;
    if (!skier_airborne && !on_foot && skier_speed > 5.0f) {
        spawn = (int)((skier_speed * 0.18f + skier_skid * 8.0f) * (dt * 60.0f));
        if (spawn > 12) spawn = 12;
    }
    if (land_impulse > 0.15f) spawn += (int)(land_impulse * 28.0f);

    float fx = sinf(skier_heading), fz = cosf(skier_heading);
    float rx = cosf(skier_heading), rz = -sinf(skier_heading);

    for (int s = 0; s < spawn; s++) {
        hm_spray_part *p = &w->spray[w->spray_cursor];
        w->spray_cursor = (w->spray_cursor + 1) % HM_MAX_SPRAY_PARTS;
        float side = (wrng_f(&w->rng_state) > 0.5f ? 1.0f : -1.0f) * (0.22f + wrng_f(&w->rng_state) * 0.25f);
        p->x = skier_pos.x + rx * side - fx * (0.5f + wrng_f(&w->rng_state) * 0.6f);
        p->y = skier_pos.y + 0.15f + wrng_f(&w->rng_state) * 0.25f;
        p->z = skier_pos.z + rz * side - fz * (0.5f + wrng_f(&w->rng_state) * 0.6f);
        float lat_kick = (wrng_f(&w->rng_state) - 0.5f) * (2.5f + skier_skid * 5.0f);
        p->vx = -fx * (skier_speed * 0.18f) + rx * lat_kick;
        p->vy = 1.4f + wrng_f(&w->rng_state) * (2.2f + skier_speed * 0.09f + land_impulse * 4.0f);
        p->vz = -fz * (skier_speed * 0.18f) + rz * lat_kick;
        p->life = 0.0f;
        p->max_life = 0.45f + wrng_f(&w->rng_state) * 0.55f;
        p->size = 0.32f + wrng_f(&w->rng_state) * 0.45f;
    }

    /* The wind over the open snow: low scarves of it running along the ground across the way, more in a gale (`stepSpray` in
     * `game/slope.ts`). */
    if (!in_interior && dt > 0.0f) {
        float blown = (7.0f + 16.0f * hm_clampf(snow_intensity, 0.0f, 1.0f)) * dt + wrng_f(&w->rng_state);
        for (int s = (int)blown; s > 0; s--) {
            hm_spray_part *p = &w->spray[w->spray_cursor];
            w->spray_cursor = (w->spray_cursor + 1) % HM_MAX_SPRAY_PARTS;
            float ahead = 5.0f + 21.0f * wrng_f(&w->rng_state), aside = 28.0f * (wrng_f(&w->rng_state) - 0.5f);
            float gust = 6.0f + 5.0f * wrng_f(&w->rng_state);
            p->x = skier_pos.x + fx * ahead + rx * aside;
            p->z = skier_pos.z + fz * ahead + rz * aside;
            p->y = hm_slice_height(slice, p->x, p->z) + 0.12f;
            p->vx = 0.918f * gust; p->vy = 0.3f + 0.6f * wrng_f(&w->rng_state); p->vz = 0.396f * gust;
            p->life = 0.0f;
            p->max_life = 1.0f + 0.8f * wrng_f(&w->rng_state);
            p->size = 0.55f + 0.5f * wrng_f(&w->rng_state);
        }
    }

    int grain_spawn = 0;
    if (!skier_airborne && !on_foot && skier_speed > 4.0f) {
        grain_spawn = (int)((skier_speed * 0.12f + skid_clamped * 7.0f + deep * 3.5f) * (dt * 60.0f));
        if (grain_spawn > 10) grain_spawn = 10;
    }
    if (land_impulse > 0.15f) grain_spawn += (int)(land_impulse * 20.0f);
    for (int s = 0; s < grain_spawn; s++) {
        hm_grain_part *gp = &w->grains[w->grain_cursor];
        w->grain_cursor = (w->grain_cursor + 1) % HM_MAX_GRAIN_PARTS;
        float side = (wrng_f(&w->rng_state) > 0.5f ? 1.0f : -1.0f) * (0.20f + wrng_f(&w->rng_state) * 0.30f);
        gp->x = skier_pos.x + rx * side - fx * (0.4f + wrng_f(&w->rng_state) * 0.55f);
        gp->y = skier_pos.y + 0.12f + wrng_f(&w->rng_state) * 0.28f;
        gp->z = skier_pos.z + rz * side - fz * (0.4f + wrng_f(&w->rng_state) * 0.55f);
        float lat_kick = (wrng_f(&w->rng_state) - 0.5f) * (3.2f + skid_clamped * 6.0f);
        gp->vx = -fx * (skier_speed * 0.14f) + rx * lat_kick;
        gp->vy = 1.6f + wrng_f(&w->rng_state) * (2.6f + skier_speed * 0.11f + land_impulse * 4.5f);
        gp->vz = -fz * (skier_speed * 0.14f) + rz * lat_kick;
        gp->life = 0.0f;
        gp->max_life = 0.40f + wrng_f(&w->rng_state) * 0.55f;
        gp->size = 0.035f + wrng_f(&w->rng_state) * 0.040f;
        gp->phase = wrng_f(&w->rng_state) * 6.2831853f;
    }

    w->gpu_particle_count = 0;
    /* Snowflakes only during Snowfall (`0.55`) and furious wind-whipped Whiteout (`1.0`); Clear & Aurora Night have crisp snow-free skies! */
    int n_flakes = (snow_intensity > 0.02f) ? (int)((float)HM_MAX_SNOW_FLAKES * hm_clampf(snow_intensity, 0.0f, 1.0f)) : 0;
    float gale = hm_clampf((snow_intensity - 0.55f) / 0.45f, 0.0f, 1.0f);
    float bx = hm_lerpf(140.0f, 72.0f, gale);
    float by = hm_lerpf(60.0f,  42.0f, gale);
    float bz = hm_lerpf(140.0f, 72.0f, gale);
    float wx_drift = time_sec * hm_lerpf(2.8f, 18.5f, gale);
    float wy_fall  = -time_sec * hm_lerpf(4.4f, 9.2f, gale);
    float wz_drift = time_sec * hm_lerpf(1.2f, 8.5f, gale);

    for (int i = 0; i < n_flakes; i++) {
        float ox = w->snow_offsets[i * 4 + 0];
        float oy = w->snow_offsets[i * 4 + 1];
        float oz = w->snow_offsets[i * 4 + 2];
        float ph = w->snow_offsets[i * 4 + 3];

        float lx = fmodf(ox + wx_drift + sinf(time_sec * (1.3f + gale * 2.4f) + ph) * (1.8f + gale * 2.2f) - cam_pos.x, bx);
        if (lx < 0.0f) lx += bx;
        float ly = fmodf(oy + wy_fall - cam_pos.y, by);
        if (ly < 0.0f) ly += by;
        float lz = fmodf(oz + wz_drift + cosf(time_sec * (1.1f + gale * 2.2f) + ph) * (1.8f + gale * 2.0f) - cam_pos.z, bz);
        if (lz < 0.0f) lz += bz;

        float px = cam_pos.x + lx - bx * 0.5f;
        float py = cam_pos.y + ly - by * 0.35f;
        float pz = cam_pos.z + lz - bz * 0.5f;

        w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
            px, py, pz, (0.09f + 0.06f * sinf(ph)) * (1.0f + gale * 0.65f),
            hm_lerpf(0.68f, 0.92f, gale), 0.0f, ph, gale
        };
    }

    for (int i = 0; i < HM_MAX_SPRAY_PARTS && w->gpu_particle_count < HM_MAX_TOTAL_PARTS; i++) {
        hm_spray_part *p = &w->spray[i];
        if (p->max_life <= 0.0f || p->life >= p->max_life) continue;
        p->life += dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->z += p->vz * dt;
        p->vy -= 4.8f * dt;
        p->vx *= expf(-2.5f * dt);
        p->vz *= expf(-2.5f * dt);

        float t = p->life / p->max_life;
        float sz = p->size * (1.0f + t * 2.2f);
        float gy = hm_slice_height(slice, p->x, p->z);
        /* Soft ground-clearance fade prevents powder spray billboards from clipping the snow slope with sharp seams. */
        float clr = hm_clampf((p->y - gy + sz * 0.1f) / fmaxf(0.15f, sz * 1.1f), 0.0f, 1.0f); /* (`sz` is half its breadth here) */
        float alpha = (1.0f - t) * (1.0f - t) * 0.65f * clr * clr * (3.0f - 2.0f * clr);
        w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
            p->x, p->y, p->z, sz, alpha, 1.0f, 0.0f, 0.0f
        };
    }

    for (int i = 0; i < HM_MAX_GRAIN_PARTS && w->gpu_particle_count < HM_MAX_TOTAL_PARTS; i++) {
        hm_grain_part *gp = &w->grains[i];
        if (gp->max_life <= 0.0f || gp->life >= gp->max_life) continue;
        gp->life += dt;
        gp->x += gp->vx * dt;
        gp->y += gp->vy * dt;
        gp->z += gp->vz * dt;
        gp->vy -= 6.2f * dt;
        gp->vx *= expf(-1.6f * dt);
        gp->vz *= expf(-1.6f * dt);

        float t = gp->life / gp->max_life;
        float alpha = (1.0f - t) * 0.92f;
        w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
            gp->x, gp->y, gp->z, gp->size * (1.0f - t * 0.35f), alpha, 3.0f, gp->phase, 0.0f
        };
    }

    /* Rhythmic cold-air breath vapor exhaled from horse muzzle or rider in sub-zero alpine air */
    if (!in_interior && breath_h > 0.2f) {
        float cadence = hm_lerpf(1.85f, 1.05f, hm_clampf(skier_speed / 24.0f, 0.0f, 1.0f));
        w->breath_timer -= dt;
        if (w->breath_timer <= 0.0f) {
            w->breath_timer = cadence + (wrng_f(&w->rng_state) - 0.5f) * 0.35f;
            for (int b = 0; b < 2; b++) {
                hm_spray_part *bp = &w->breath[w->breath_cursor];
                w->breath_cursor = (w->breath_cursor + 1) % HM_MAX_BREATH_PARTS;
                float side = (b == 0 ? -0.07f : 0.07f) + (wrng_f(&w->rng_state) - 0.5f) * 0.05f;
                bp->x = skier_pos.x + fx * breath_fwd + rx * side;
                bp->y = skier_pos.y + breath_h + (wrng_f(&w->rng_state) - 0.5f) * 0.06f;
                bp->z = skier_pos.z + fz * breath_fwd + rz * side;
                bp->vx = fx * (skier_speed * 0.45f + 0.65f) + rx * (side * 3.2f);
                bp->vy = 0.48f + wrng_f(&w->rng_state) * 0.28f;
                bp->vz = fz * (skier_speed * 0.45f + 0.65f) + rz * (side * 3.2f);
                bp->life = 0.0f;
                bp->max_life = 0.72f + wrng_f(&w->rng_state) * 0.38f;
                bp->size = 0.14f + wrng_f(&w->rng_state) * 0.09f;
            }
        }
    }
    for (int i = 0; i < HM_MAX_BREATH_PARTS && w->gpu_particle_count < HM_MAX_TOTAL_PARTS; i++) {
        hm_spray_part *bp = &w->breath[i];
        if (bp->max_life <= 0.0f || bp->life >= bp->max_life) continue;
        bp->life += dt;
        bp->x += bp->vx * dt;
        bp->y += bp->vy * dt;
        bp->z += bp->vz * dt;
        bp->vx *= expf(-2.6f * dt);
        bp->vz *= expf(-2.6f * dt);
        bp->vy += 0.35f * dt;
        float t = bp->life / bp->max_life;
        float env = hm_clampf(t / 0.18f, 0.0f, 1.0f) * (1.0f - t) * (1.0f - t);
        w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
            bp->x, bp->y, bp->z, bp->size * (1.0f + t * 2.6f), env * 0.34f, 4.0f, (float)i * 1.13f, 0.0f
        };
    }

    /* Chimney smoke puffs rising gently from Threewaters village chalets */
    if (w->house_count > 0 && w->gpu_particle_count + 48 < HM_MAX_TOTAL_PARTS) {
        for (int i = 0; i < w->house_count && i < 16; i += 2) {
            const hm_house *h = &w->houses[i];
            float dx = h->x - cam_pos.x, dz = h->z - cam_pos.z;
            if (dx * dx + dz * dz > 280.0f * 280.0f) continue;
            for (int k = 0; k < 3 && w->gpu_particle_count < HM_MAX_TOTAL_PARTS; k++) {
                float u = fmodf(time_sec * 0.28f + (float)i * 0.19f + (float)k * 0.33f, 1.0f);
                float sx = h->x + u * 2.4f + sinf(time_sec + (float)i) * 0.4f * u;
                float sy = h->y + h->h + 2.8f + u * 8.5f;
                float sz = h->z + u * 1.1f;
                w->gpu_particles[w->gpu_particle_count++] = (hm_gpu_particle){
                    sx, sy, sz, 0.65f + u * 1.85f, (1.0f - u) * 0.28f, 2.0f, 0.0f, 0.0f
                };
            }
        }
    }

    /* Update soaring alpine birds */
    for (int i = 0; i < w->bird_count; i++) {
        hm_bird *b = &w->birds[i];
        float a = time_sec * b->speed + b->phase;
        float nx = b->cx + cosf(a) * b->radius;
        float nz = b->cz + sinf(a) * b->radius;
        b->yaw = atan2f(nx - b->x, nz - b->z);
        b->x = nx;
        b->y = b->cy + sinf(a * 2.0f) * 3.5f;
        b->z = nz;
        b->wing_phase = time_sec * 5.2f + b->phase;
    }
}

float hm_world_kicker_lift(const hm_world *w, float x, float z, float *out_share) {
    float best_h = 0.0f;
    float best_share = 0.0f;
    for (int i = 0; i < w->kicker_count; i++) {
        const hm_kicker *k = &w->kickers[i];
        float rx = x - k->x, rz = z - k->z;
        float along = rx * k->dir_x + rz * k->dir_z;
        float half_l = k->length * 0.5f;
        float u = along + half_l; /* 0 at ramp foot, L at lip, L+B at back end */
        if (u <= 0.0f || u >= k->length + k->back) continue;
        float lx = k->dir_z, lz = -k->dir_x;
        float lat = fabsf(rx * lx + rz * lz);
        float half_w = k->width * 0.5f;
        float side = 1.2f * (k->length / 7.0f);
        if (lat >= half_w + side) continue;

        float edge_t = hm_clampf((lat - half_w) / fmaxf(side, 0.2f), 0.0f, 1.0f);
        edge_t = edge_t * edge_t * (3.0f - 2.0f * edge_t); /* (eased, as `kickerShape` in `game/slope.ts`) */
        float edge = 1.0f - edge_t;
        float h = 0.0f;
        if (u <= k->length) {
            float t = u / k->length;
            h = k->height * t * t * edge;
        } else {
            h = k->height * (1.0f - (u - k->length) / fmaxf(k->back, 0.5f)) * edge;
        }
        if (h > best_h) {
            best_h = h;
            best_share = (k->height > 1e-4f) ? (h / k->height) : 0.0f;
        }
    }
    if (out_share) *out_share = best_share;
    return best_h;
}

/* ---------------- Exact World Collisions (`intoTree`, `intoHouse`, Boulders) ---------------- */

/* The squares that reach within `r` of a point; walked with `FOR_WHERE`, `i` each thing that stands in them. */
typedef struct { int i0, i1, j0, j1; } where_span;
static where_span where_near(const hm_where *w, float x, float z, float r) {
    if (!w->start) return (where_span){ 0, -1, 0, -1 };
    float c = 1.0f / HM_WHERE_CELL;
    int i0 = (int)floorf((x - r - w->x0) * c), i1 = (int)floorf((x + r - w->x0) * c), j0 = (int)floorf((z - r - w->z0) * c), j1 = (int)floorf((z + r - w->z0) * c);
    return (where_span){ i0 < 0 ? 0 : i0, i1 >= w->nx ? w->nx - 1 : i1, j0 < 0 ? 0 : j0, j1 >= w->nz ? w->nz - 1 : j1 };
}
#define FOR_WHERE(w, s, i) \
    for (int cj_ = (s).j0; cj_ <= (s).j1; cj_++) for (int ci_ = (s).i0; ci_ <= (s).i1; ci_++) \
        for (int k_ = (w)->start[cj_ * (w)->nx + ci_], i; k_ < (w)->start[cj_ * (w)->nx + ci_ + 1] && ((i = (w)->item[k_]), true); k_++)

hm_hit_info hm_world_collide_tree(const hm_world *w, float x, float z, float body_r) {
    hm_hit_info res = { 0 };
    where_span near = where_near(&w->trees_where, x, z, 3.5f);
    FOR_WHERE(&w->trees_where, near, i) {
        const hm_tree_instance *t = &w->all_trees[i];
        float dx = x - t->x;
        if (fabsf(dx) > 3.5f) continue;
        float dz = z - t->z;
        if (fabsf(dz) > 3.5f) continue;
        /* (Those thin enough are gone through, `hm_give.c`.) */
        float trunk_r = hm_give_core(t->scale);
        if (trunk_r <= 0.0f) continue;
        float lim = trunk_r + body_r;
        float d2 = dx * dx + dz * dz;
        if (d2 < lim * lim) {
            float d = sqrtf(d2);
            res.hit = true;
            if (d > 1e-4f) { res.nx = dx / d; res.nz = dz / d; }
            else { res.nx = 1.0f; res.nz = 0.0f; }
            res.into = lim - d;
            res.what = "ran into a tree";
            res.tx = t->x; res.tz = t->z;
            return res;
        }
    }
    return res;
}

int hm_world_trees_about(const hm_world *w, float x, float z, float r, hm_vec3 *out, int most) {
    int n = 0;
    where_span near = where_near(&w->trees_where, x, z, r);
    FOR_WHERE(&w->trees_where, near, i) {
        const hm_tree_instance *t = &w->all_trees[i];
        if (n >= most) return n;
        float dx = t->x - x, dz = t->z - z;
        if (fabsf(dx) > r || fabsf(dz) > r || dx * dx + dz * dz >= r * r) continue;
        out[n].x = t->x; out[n].z = t->z; out[n].y = hm_clampf(t->scale * 0.048f, 0.28f, 0.75f);
        n++;
    }
    return n;
}

int hm_world_trees_met(const hm_world *w, float x, float z, float r, hm_give_tree *out, int most) {
    int n = 0;
    where_span near = where_near(&w->trees_where, x, z, r);
    FOR_WHERE(&w->trees_where, near, i) {
        const hm_tree_instance *t = &w->all_trees[i];
        if (n >= most) return n;
        if (fabsf(t->x - x) > r || fabsf(t->z - z) > r) continue;
        out[n++] = (hm_give_tree){ t->x, t->y + 0.35f, t->z, hm_clampf(0.1f * t->scale, 0.5f, 1.5f), t->scale, hm_give_core(t->scale) };
    }
    return n;
}

void hm_world_shake_tree(hm_world *w, const hm_give_tree *t, hm_vec3 going) {
    int n = t->core > 0.0f ? 4 : (int)(3.0f + 0.9f * t->tall + 0.5f);
    for (int i = 0; i < n; i++) {
        hm_grain_part *gp = &w->grains[w->grain_cursor];
        w->grain_cursor = (w->grain_cursor + 1) % HM_MAX_GRAIN_PARTS;
        float high = t->tall * 0.9f < 3.0f ? t->tall * 0.9f : 3.0f;
        gp->x = t->x + wrng_f(&w->rng_state) - 0.5f;
        gp->y = t->y + 0.4f + wrng_f(&w->rng_state) * fmaxf(0.1f, high - 0.4f);
        gp->z = t->z + wrng_f(&w->rng_state) - 0.5f;
        gp->vx = going.x * 0.15f + wrng_f(&w->rng_state) * 2.0f - 1.0f;
        gp->vy = wrng_f(&w->rng_state) * 1.2f;
        gp->vz = going.z * 0.15f + wrng_f(&w->rng_state) * 2.0f - 1.0f;
        gp->life = 0.0f;
        gp->max_life = 0.6f + wrng_f(&w->rng_state) * 0.5f;
        gp->size = 0.05f + wrng_f(&w->rng_state) * 0.06f;
        gp->phase = wrng_f(&w->rng_state) * 6.2831853f;
    }
}

hm_hit_info hm_world_collide_boulder(const hm_world *w, float x, float z, float y, float body_r) {
    hm_hit_info res = { 0 };
    where_span near = where_near(&w->boulders_where, x, z, w->boulders_reach + body_r);
    FOR_WHERE(&w->boulders_where, near, i) {
        const hm_boulder_instance *b = &w->all_boulders[i];
        float rad = fmaxf(b->sx, b->sz) * 0.78f;
        float lim = rad + body_r;
        float dx = x - b->x;
        if (fabsf(dx) > lim) continue;
        float dz = z - b->z;
        if (fabsf(dz) > lim) continue;
        if (y > b->y + b->sy * 1.1f) continue;
        float d2 = dx * dx + dz * dz;
        if (d2 < lim * lim) {
            float d = sqrtf(d2);
            res.hit = true;
            if (d > 1e-4f) { res.nx = dx / d; res.nz = dz / d; }
            else { res.nx = 1.0f; res.nz = 0.0f; }
            res.into = lim - d;
            res.what = "ran into a boulder";
            return res;
        }
    }
    return res;
}

float hm_world_floor(const hm_world *w, float x, float z, float land) {
    for (int i = 0; i < w->house_count; i++) {
        const hm_house *b = &w->houses[i];
        if (b->role != HM_HOUSE_INN && b->role != HM_HOUSE_SHOP && b->role != HM_HOUSE_LODGE) continue;
        float fx = cosf(b->turn), fz = sinf(b->turn), dx = x - b->x, dz = z - b->z;
        if (fabsf(dx * fz - dz * fx) < b->w * 0.5f && fabsf(dx * fx + dz * fz) < b->d * 0.5f) return b->y + HM_HOUSE_FLOOR;
    }
    return land;
}

hm_hit_info hm_world_collide_house(const hm_world *w, float x, float z, float y, float body_r, bool on_foot) {
    /* Exact port of `VillageLook.wall` + `walkWall` open doors for Inn/Shop/Lake Lodge! */
    hm_hit_info res = { 0 };
    for (int i = 0; i < w->house_count; i++) {
        const hm_house *b = &w->houses[i];
        float reach = fmaxf(b->w, b->d) + 4.0f;
        if (fabsf(x - b->x) > reach || fabsf(z - b->z) > reach) continue;
        float top = b->y + b->h + fminf(b->w, b->d) * 0.55f + (b->is_chapel ? 10.0f : 0.0f);
        if (y > top) continue;

        float fx = cosf(b->turn), fz = sinf(b->turn);
        float dx = x - b->x, dz = z - b->z;
        float u = dx * fz - dz * fx;
        float v = b->d * 0.5f - (dx * fx + dz * fz);

        /* Walkable open interiors for Inn, Shop & Lake Lodge when on foot (`slopeVillage.ts` walkWall!) */
        if (on_foot && (b->role == HM_HOUSE_INN || b->role == HM_HOUSE_SHOP || b->role == HM_HOUSE_LODGE)) {
            bool in_door = (fabsf(u) < 1.15f && v >= -body_r && v <= 1.2f);
            bool in_room = (fabsf(u) < b->w * 0.5f - 0.65f && v > 0.35f && v < b->d - 0.65f);
            if (in_door || in_room) continue;
        }

        float p0 = u - (-b->w * 0.5f - body_r);
        float p1 = (b->w * 0.5f + body_r) - u;
        float p2 = v - (-body_r);
        float p3 = (b->d + body_r) - v;
        if (p0 <= 0.0f || p1 <= 0.0f || p2 <= 0.0f || p3 <= 0.0f) continue;

        float pens[4] = { p0, p1, p2, p3 };
        static const float nu[4] = { -1.0f, 1.0f,  0.0f, 0.0f };
        static const float nv[4] = {  0.0f, 0.0f, -1.0f, 1.0f };
        int k = 0;
        for (int m = 1; m < 4; m++) if (pens[m] < pens[k]) k = m;

        res.hit  = true;
        res.nx   =  nu[k] * fz - nv[k] * fx;
        res.nz   = -nu[k] * fx - nv[k] * fz;
        res.into = pens[k];
        res.what = b->is_chapel ? "ran into the church" : "ran into a house";
        return res;
    }
    return res;
}
