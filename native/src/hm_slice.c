#include "hm_slice.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- Minimal zero-dependency JSON scanner ---------------- */

typedef struct {
    const char *src;
    size_t len;
    size_t pos;
} jscan;

static void jskip_ws(jscan *j) {
    while (j->pos < j->len) {
        char c = j->src[j->pos];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') j->pos++;
        else break;
    }
}

static bool jmatch(jscan *j, char ch) {
    jskip_ws(j);
    if (j->pos < j->len && j->src[j->pos] == ch) {
        j->pos++;
        return true;
    }
    return false;
}

static bool jread_string_span(jscan *j, const char **out_ptr, size_t *out_len) {
    jskip_ws(j);
    if (j->pos >= j->len || j->src[j->pos] != '"') return false;
    j->pos++;
    const char *start = j->src + j->pos;
    while (j->pos < j->len) {
        char c = j->src[j->pos++];
        if (c == '\\') {
            if (j->pos < j->len) j->pos++;
        } else if (c == '"') {
            *out_ptr = start;
            *out_len = (size_t)((j->src + j->pos - 1) - start);
            return true;
        }
    }
    return false;
}

static bool jread_string_copy(jscan *j, char *dst, size_t cap) {
    const char *p = NULL;
    size_t n = 0;
    if (!jread_string_span(j, &p, &n)) return false;
    size_t copy = n < cap - 1 ? n : cap - 1;
    memcpy(dst, p, copy);
    dst[copy] = '\0';
    return true;
}

static bool jread_number(jscan *j, double *out) {
    jskip_ws(j);
    if (j->pos >= j->len) return false;
    char *end = NULL;
    double v = strtod(j->src + j->pos, &end);
    if (end == j->src + j->pos) return false;
    j->pos = (size_t)(end - j->src);
    *out = v;
    return true;
}

static bool jskip_value(jscan *j) {
    jskip_ws(j);
    if (j->pos >= j->len) return false;
    char c = j->src[j->pos];
    if (c == '"') {
        const char *p; size_t n;
        return jread_string_span(j, &p, &n);
    }
    if (c == '{') {
        j->pos++;
        if (jmatch(j, '}')) return true;
        while (j->pos < j->len) {
            const char *k; size_t kl;
            if (!jread_string_span(j, &k, &kl)) return false;
            if (!jmatch(j, ':')) return false;
            if (!jskip_value(j)) return false;
            if (jmatch(j, ',')) continue;
            return jmatch(j, '}');
        }
        return false;
    }
    if (c == '[') {
        j->pos++;
        if (jmatch(j, ']')) return true;
        while (j->pos < j->len) {
            if (!jskip_value(j)) return false;
            if (jmatch(j, ',')) continue;
            return jmatch(j, ']');
        }
        return false;
    }
    if (c == 't' && j->pos + 4 <= j->len && memcmp(j->src + j->pos, "true", 4) == 0)  { j->pos += 4; return true; }
    if (c == 'f' && j->pos + 5 <= j->len && memcmp(j->src + j->pos, "false", 5) == 0) { j->pos += 5; return true; }
    if (c == 'n' && j->pos + 4 <= j->len && memcmp(j->src + j->pos, "null", 4) == 0)  { j->pos += 4; return true; }
    double v;
    return jread_number(j, &v);
}

static bool jkey_eq(const char *k, size_t kl, const char *lit) {
    return strlen(lit) == kl && memcmp(k, lit, kl) == 0;
}

/* ---------------- Fast Base64 decoder ---------------- */

static uint8_t *b64_decode(const char *src, size_t len, size_t *out_len) {
    static int8_t tbl[256];
    static bool init = false;
    if (!init) {
        memset(tbl, -1, sizeof(tbl));
        for (int i = 0; i < 26; i++) tbl['A' + i] = (int8_t)i;
        for (int i = 0; i < 26; i++) tbl['a' + i] = (int8_t)(26 + i);
        for (int i = 0; i < 10; i++) tbl['0' + i] = (int8_t)(52 + i);
        tbl['+'] = 62;
        tbl['/'] = 63;
        init = true;
    }

    size_t max_out = (len / 4) * 3 + 4;
    uint8_t *buf = (uint8_t *)malloc(max_out);
    if (!buf) return NULL;

    size_t o = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '=') break;
        int8_t v = tbl[c];
        if (v < 0) continue;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            buf[o++] = (uint8_t)((acc >> bits) & 0xFF);
        }
    }
    *out_len = o;
    return buf;
}

/* ---------------- Grid & Run Parsers ---------------- */

static bool parse_grid(jscan *j, hm_grid *g) {
    memset(g, 0, sizeof(*g));
    if (!jmatch(j, '{')) return false;

    double base = 0.0, step = 0.01;
    const char *spans_b64 = NULL; size_t spans_len = 0;
    const char *rows_b64 = NULL;  size_t rows_len = 0;
    const char *heights_b64 = NULL; size_t heights_len = 0;

    if (!jmatch(j, '}')) {
        while (j->pos < j->len) {
            const char *k; size_t kl;
            if (!jread_string_span(j, &k, &kl)) return false;
            if (!jmatch(j, ':')) return false;

            double num = 0.0;
            if (jkey_eq(k, kl, "x0"))        { if (!jread_number(j, &num)) return false; g->x0 = (float)num; }
            else if (jkey_eq(k, kl, "z0"))   { if (!jread_number(j, &num)) return false; g->z0 = (float)num; }
            else if (jkey_eq(k, kl, "cell")) { if (!jread_number(j, &num)) return false; g->cell = (float)num; }
            else if (jkey_eq(k, kl, "nx"))   { if (!jread_number(j, &num)) return false; g->nx = (int)num; }
            else if (jkey_eq(k, kl, "nz"))   { if (!jread_number(j, &num)) return false; g->nz = (int)num; }
            else if (jkey_eq(k, kl, "base")) { if (!jread_number(j, &base)) return false; }
            else if (jkey_eq(k, kl, "step")) { if (!jread_number(j, &step)) return false; }
            else if (jkey_eq(k, kl, "spans"))   { if (!jread_string_span(j, &spans_b64, &spans_len)) return false; }
            else if (jkey_eq(k, kl, "rows"))    { if (!jread_string_span(j, &rows_b64, &rows_len)) return false; }
            else if (jkey_eq(k, kl, "heights")) { if (!jread_string_span(j, &heights_b64, &heights_len)) return false; }
            else { if (!jskip_value(j)) return false; }

            if (jmatch(j, ',')) continue;
            if (!jmatch(j, '}')) return false;
            break;
        }
    }

    if (g->nx <= 0 || g->nz <= 0 || g->cell <= 0.0f || !spans_b64 || !heights_b64) return false;
    if ((size_t)g->nz > SIZE_MAX / (size_t)g->nx / sizeof(float)) return false;

    size_t spans_bytes = 0, rows_bytes = 0, heights_bytes = 0;
    int32_t *spans = (int32_t *)b64_decode(spans_b64, spans_len, &spans_bytes);
    uint16_t *rows = rows_b64 ? (uint16_t *)b64_decode(rows_b64, rows_len, &rows_bytes) : NULL;
    uint16_t *q = (uint16_t *)b64_decode(heights_b64, heights_len, &heights_bytes);

    size_t total = (size_t)g->nx * (size_t)g->nz;
    g->data = (float *)malloc(total * sizeof(float));
    if (!spans || !q || !g->data) {
        free(spans); free(rows); free(q); free(g->data);
        g->data = NULL;
        return false;
    }

    for (size_t i = 0; i < total; i++) g->data[i] = NAN;

    size_t q_count = heights_bytes / sizeof(uint16_t);
    size_t s_count = spans_bytes / sizeof(int32_t);
    size_t rows_count = rows_bytes / sizeof(uint16_t);
    size_t n = 0, at = 0;
    for (int row = 0; row < g->nz; row++) {
        int stretches = rows ? (row < (int)rows_count ? (int)rows[row] : 0) : 1;
        for (int r = 0; r < stretches; r++, at += 2) {
            if (at + 1 >= s_count) break;
            int start = spans[at];
            int count = spans[at + 1];
            for (int col = start; col < start + count; col++) {
                if (n >= q_count) break;
                uint16_t v = q[n++];
                if (col >= 0 && col < g->nx) {
                    g->data[(size_t)row * (size_t)g->nx + (size_t)col] =
                        (v == 65535) ? NAN : (float)(base + (double)v * step);
                }
            }
        }
    }

    free(spans);
    free(rows);
    free(q);
    return true;
}

static bool parse_vec2_array(jscan *j, hm_vec2 **out_arr, int *out_count) {
    if (!jmatch(j, '[')) return false;
    int cap = 256, cnt = 0;
    hm_vec2 *arr = (hm_vec2 *)malloc((size_t)cap * sizeof(hm_vec2));
    if (!arr) return false;

    if (!jmatch(j, ']')) {
        while (j->pos < j->len) {
            if (!jmatch(j, '[')) { free(arr); return false; }
            double a = 0, b = 0;
            if (!jread_number(j, &a) || !jmatch(j, ',') || !jread_number(j, &b) || !jmatch(j, ']')) {
                free(arr); return false;
            }
            if (cnt >= cap) {
                cap *= 2;
                hm_vec2 *next = (hm_vec2 *)realloc(arr, (size_t)cap * sizeof(hm_vec2));
                if (!next) { free(arr); return false; }
                arr = next;
            }
            arr[cnt++] = (hm_vec2){ (float)a, (float)b };
            if (jmatch(j, ',')) continue;
            if (!jmatch(j, ']')) { free(arr); return false; }
            break;
        }
    }
    *out_arr = arr;
    *out_count = cnt;
    return true;
}

static bool parse_float_array(jscan *j, float **out_arr, int *out_count) {
    if (!jmatch(j, '[')) return false;
    int cap = 256, cnt = 0;
    float *arr = (float *)malloc((size_t)cap * sizeof(float));
    if (!arr) return false;

    if (!jmatch(j, ']')) {
        while (j->pos < j->len) {
            double v = 0;
            if (!jread_number(j, &v)) { free(arr); return false; }
            if (cnt >= cap) {
                cap *= 2;
                float *next = (float *)realloc(arr, (size_t)cap * sizeof(float));
                if (!next) { free(arr); return false; }
                arr = next;
            }
            arr[cnt++] = (float)v;
            if (jmatch(j, ',')) continue;
            if (!jmatch(j, ']')) { free(arr); return false; }
            break;
        }
    }
    *out_arr = arr;
    *out_count = cnt;
    return true;
}

static bool parse_run_obj(jscan *j, hm_run *r) {
    memset(r, 0, sizeof(*r));
    r->squash_above = 300.0f;
    r->squash_keep = 0.5f;
    if (!jmatch(j, '{')) return false;

    int pts_n = 0, h_n = 0, p_n = 0;
    if (!jmatch(j, '}')) {
        while (j->pos < j->len) {
            const char *k; size_t kl;
            if (!jread_string_span(j, &k, &kl)) return false;
            if (!jmatch(j, ':')) return false;

            double num = 0.0;
            if (jkey_eq(k, kl, "step"))        { if (!jread_number(j, &num)) return false; r->step = (float)num; }
            else if (jkey_eq(k, kl, "drop"))   { if (!jread_number(j, &num)) return false; r->drop = (float)num; }
            else if (jkey_eq(k, kl, "length")) { if (!jread_number(j, &num)) return false; r->length = (float)num; }
            else if (jkey_eq(k, kl, "points")) { if (!parse_vec2_array(j, &r->points, &pts_n)) return false; }
            else if (jkey_eq(k, kl, "heights")){ if (!parse_float_array(j, &r->heights, &h_n)) return false; }
            else if (jkey_eq(k, kl, "piste"))  { if (!parse_vec2_array(j, &r->piste, &p_n)) return false; }
            else if (jkey_eq(k, kl, "squash")) {
                if (!jmatch(j, '{')) return false;
                if (!jmatch(j, '}')) {
                    while (j->pos < j->len) {
                        const char *sk; size_t skl;
                        if (!jread_string_span(j, &sk, &skl) || !jmatch(j, ':')) return false;
                        if (jkey_eq(sk, skl, "above"))     { if (!jread_number(j, &num)) return false; r->squash_above = (float)num; }
                        else if (jkey_eq(sk, skl, "keep")) { if (!jread_number(j, &num)) return false; r->squash_keep = (float)num; }
                        else { if (!jskip_value(j)) return false; }
                        if (jmatch(j, ',')) continue;
                        if (!jmatch(j, '}')) return false;
                        break;
                    }
                }
            } else {
                if (!jskip_value(j)) return false;
            }

            if (jmatch(j, ',')) continue;
            if (!jmatch(j, '}')) return false;
            break;
        }
    }
    r->count = pts_n;
    return pts_n > 1 && h_n == pts_n && p_n == pts_n;
}

static bool parse_branches(jscan *j, hm_run **out_runs, int *out_count) {
    if (!jmatch(j, '[')) return false;
    int cap = 8, cnt = 0;
    hm_run *arr = (hm_run *)calloc((size_t)cap, sizeof(hm_run));
    if (!arr) return false;

    if (!jmatch(j, ']')) {
        while (j->pos < j->len) {
            if (!jmatch(j, '{')) { free(arr); return false; }
            hm_run br;
            memset(&br, 0, sizeof(br));
            char id_tmp[64] = { 0 };
            float from_tmp = 0.0f;

            if (!jmatch(j, '}')) {
                while (j->pos < j->len) {
                    const char *k; size_t kl;
                    if (!jread_string_span(j, &k, &kl) || !jmatch(j, ':')) goto br_fail;
                    double num = 0.0;
                    if (jkey_eq(k, kl, "id"))        { if (!jread_string_copy(j, id_tmp, sizeof(id_tmp))) goto br_fail; }
                    else if (jkey_eq(k, kl, "from")) { if (!jread_number(j, &num)) goto br_fail; from_tmp = (float)num; }
                    else if (jkey_eq(k, kl, "run"))  { if (!parse_run_obj(j, &br)) goto br_fail; }
                    else { if (!jskip_value(j)) goto br_fail; }
                    if (jmatch(j, ',')) continue;
                    if (!jmatch(j, '}')) goto br_fail;
                    break;
                }
            }
            strncpy(br.id, id_tmp, sizeof(br.id) - 1);
            br.from = from_tmp;

            if (cnt >= cap) {
                cap *= 2;
                hm_run *next = (hm_run *)realloc(arr, (size_t)cap * sizeof(hm_run));
                if (!next) goto br_fail;
                arr = next;
            }
            arr[cnt++] = br;
            if (jmatch(j, ',')) continue;
            if (!jmatch(j, ']')) {
                for (int i = 0; i < cnt; i++) { free(arr[i].points); free(arr[i].heights); free(arr[i].piste); }
                free(arr);
                return false;
            }
            break;
br_fail:
            free(br.points); free(br.heights); free(br.piste);
            for (int i = 0; i < cnt; i++) { free(arr[i].points); free(arr[i].heights); free(arr[i].piste); }
            free(arr);
            return false;
        }
    }
    *out_runs = arr;
    *out_count = cnt;
    return true;
}

bool hm_slice_load(const char *path, hm_slice *out, char *err_buf, int err_cap) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Cannot open slope file: %s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(f);
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Empty slope file: %s", path);
        return false;
    }
    char *text = (char *)malloc((size_t)sz + 1);
    if (!text) {
        fclose(f);
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Out of memory reading %s", path);
        return false;
    }
    size_t got = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[got] = '\0';

    jscan j = { text, got, 0 };
    if (!jmatch(&j, '{')) {
        free(text);
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Invalid JSON in %s", path);
        return false;
    }

    hm_run main_run;
    memset(&main_run, 0, sizeof(main_run));
    bool has_main = false;
    hm_run *branches = NULL;
    int branch_count = 0;

    if (!jmatch(&j, '}')) {
        while (j.pos < j.len) {
            const char *k; size_t kl;
            if (!jread_string_span(&j, &k, &kl) || !jmatch(&j, ':')) {
                goto fail;
            }
            double num = 0.0;
            if (jkey_eq(k, kl, "world"))           jread_string_copy(&j, out->world, sizeof(out->world));
            else if (jkey_eq(k, kl, "worldName"))  jread_string_copy(&j, out->world_name, sizeof(out->world_name));
            else if (jkey_eq(k, kl, "peak"))       jread_string_copy(&j, out->peak, sizeof(out->peak));
            else if (jkey_eq(k, kl, "half"))       { jread_number(&j, &num); out->half = (float)num; }
            else if (jkey_eq(k, kl, "snow"))       { if (!parse_grid(&j, &out->snow)) goto fail; }
            else if (jkey_eq(k, kl, "near"))       { if (!parse_grid(&j, &out->near_grid)) goto fail; }
            else if (jkey_eq(k, kl, "far"))        { if (!parse_grid(&j, &out->far_grid)) goto fail; }
            else if (jkey_eq(k, kl, "cover")) {
                const char *cb = NULL; size_t cl = 0;
                if (!jread_string_span(&j, &cb, &cl)) goto fail;
                size_t decoded = 0;
                out->cover = b64_decode(cb, cl, &decoded);
            } else if (jkey_eq(k, kl, "run")) {
                if (!parse_run_obj(&j, &main_run)) goto fail;
                has_main = true;
            } else if (jkey_eq(k, kl, "branches")) {
                if (!parse_branches(&j, &branches, &branch_count)) goto fail;
            } else {
                if (!jskip_value(&j)) goto fail;
            }

            if (jmatch(&j, ',')) continue;
            if (!jmatch(&j, '}')) goto fail;
            break;
        }
    }

    free(text);
    if (!has_main || !out->snow.data || !out->near_grid.data || !out->far_grid.data) {
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Missing required terrain grids in %s", path);
        hm_slice_free(out);
        free(branches);
        return false;
    }

    snprintf(main_run.id, sizeof(main_run.id), "%s", out->world[0] ? out->world : "run");
    out->run_count = 1 + branch_count;
    out->runs = (hm_run *)calloc((size_t)out->run_count, sizeof(hm_run));
    if (!out->runs) { out->run_count = 0; goto fail; }
    out->runs[0] = main_run;
    for (int i = 0; i < branch_count; i++) out->runs[1 + i] = branches[i];
    free(branches);

    hm_slice_build_piste_mask(out);
    return true;

fail:
    free(text);
    free(branches);
    hm_slice_free(out);
    if (err_buf) snprintf(err_buf, (size_t)err_cap, "Failed parsing slice JSON in %s", path);
    return false;
}

void hm_slice_free(hm_slice *s) {
    if (!s) return;
    free(s->snow.data);
    free(s->near_grid.data);
    free(s->far_grid.data);
    free(s->cover);
    free(s->piste_rgba);
    free(s->ridge_near);
    free(s->ridge_far);
    for (int i = 0; i < s->run_count; i++) {
        free(s->runs[i].points);
        free(s->runs[i].heights);
        free(s->runs[i].piste);
    }
    free(s->runs);
    memset(s, 0, sizeof(*s));
}

/* ---------------- Grid & Terrain Sampling ---------------- */

float hm_grid_sample(const hm_grid *g, float x, float z) {
    if (!g || !g->data || g->nx < 2 || g->nz < 2 || g->cell <= 0.0f) return NAN;
    float fx = (x - g->x0) / g->cell;
    float fz = (z - g->z0) / g->cell;
    if (fx < 0.0f || fz < 0.0f || fx > (float)(g->nx - 1) || fz > (float)(g->nz - 1)) return NAN;
    int i = (int)floorf(fx);
    int j = (int)floorf(fz);
    if (i > g->nx - 2) i = g->nx - 2;
    if (j > g->nz - 2) j = g->nz - 2;
    float tx = fx - (float)i;
    float tz = fz - (float)j;
    size_t k = (size_t)j * (size_t)g->nx + (size_t)i;
    float h00 = g->data[k];
    float h10 = g->data[k + 1];
    float h01 = g->data[k + (size_t)g->nx];
    float h11 = g->data[k + (size_t)g->nx + 1];
    if (isnan(h00) || isnan(h10) || isnan(h01) || isnan(h11)) return NAN;
    return h00 * (1.0f - tx) * (1.0f - tz) +
           h10 * tx * (1.0f - tz) +
           h01 * (1.0f - tx) * tz +
           h11 * tx * tz;
}

float hm_slice_height(const hm_slice *s, float x, float z) {
    float h = hm_grid_sample(&s->snow, x, z);
    if (!isnan(h)) return h;
    h = hm_grid_sample(&s->near_grid, x, z);
    if (!isnan(h)) return h;
    h = hm_grid_sample(&s->far_grid, x, z);
    return isnan(h) ? 0.0f : h;
}

hm_vec3 hm_slice_normal(const hm_slice *s, float x, float z) {
    const float eps = 1.5f;
    float hl = hm_slice_height(s, x - eps, z);
    float hr = hm_slice_height(s, x + eps, z);
    float hd = hm_slice_height(s, x, z - eps);
    float hu = hm_slice_height(s, x, z + eps);
    return hm_v3_norm((hm_vec3){ hl - hr, 2.0f * eps, hd - hu });
}

void hm_slice_build_piste_mask(hm_slice *s) {
    const hm_grid *ng = &s->near_grid;
    if (ng->nx <= 0 || ng->nz <= 0 || ng->cell <= 0.0f) return;
    s->piste_cell = ng->cell * 0.5f;
    s->piste_x0   = ng->x0;
    s->piste_z0   = ng->z0;
    s->piste_nx   = ng->nx * 2 - 1;
    s->piste_nz   = ng->nz * 2 - 1;
    size_t total = (size_t)s->piste_nx * (size_t)s->piste_nz;
    free(s->piste_rgba);
    s->piste_rgba = (uint8_t *)malloc(total * 4);
    if (!s->piste_rgba) return;
    /* Default: groom=0, dir=(0,1) encoded as (128, 255) */
    for (size_t i = 0; i < total; i++) {
        s->piste_rgba[i * 4 + 0] = 0;
        s->piste_rgba[i * 4 + 1] = 128;
        s->piste_rgba[i * 4 + 2] = 255;
        s->piste_rgba[i * 4 + 3] = 0;
    }

    /* Stamp every piste corridor + smoothly interpolated machine tangent direction at 2 m resolution. */
    for (int ri = 0; ri < s->run_count; ri++) {
        const hm_run *r = &s->runs[ri];
        for (int k = 0; k < r->count - 1; k++) {
            hm_vec2 p0 = r->points[k];
            hm_vec2 p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            if (seg < 1e-4f) continue;
            float tx = dx / seg, tz = dz / seg;
            float lx = tz, lz = -tx;

            /* Smooth endpoint tangents so corduroy lanes curve cleanly through bends */
            hm_vec2 pm = (k > 0) ? r->points[k - 1] : p0;
            hm_vec2 pn = (k + 2 < r->count) ? r->points[k + 2] : p1;
            float dx0 = p1.x - pm.x, dz0 = p1.y - pm.y, l0 = fmaxf(sqrtf(dx0 * dx0 + dz0 * dz0), 1e-4f);
            float dx1 = pn.x - p0.x, dz1 = pn.y - p0.y, l1 = fmaxf(sqrtf(dx1 * dx1 + dz1 * dz1), 1e-4f);
            float tx0 = dx0 / l0, tz0 = dz0 / l0;
            float tx1 = dx1 / l1, tz1 = dz1 / l1;

            float wr0 = fabsf(r->piste[k].x),     wr1 = fabsf(r->piste[k + 1].x);
            float wl0 = fabsf(r->piste[k].y),     wl1 = fabsf(r->piste[k + 1].y);
            float half_w = fmaxf(fmaxf(wr0, wr1), fmaxf(wl0, wl1)) + 5.0f;

            float cx = 0.5f * (p0.x + p1.x);
            float cz = 0.5f * (p0.y + p1.y);
            int i0 = (int)floorf((cx - half_w - s->piste_x0) / s->piste_cell);
            int i1 = (int)ceilf((cx + half_w - s->piste_x0) / s->piste_cell);
            int j0 = (int)floorf((cz - half_w - s->piste_z0) / s->piste_cell);
            int j1 = (int)ceilf((cz + half_w - s->piste_z0) / s->piste_cell);
            if (i0 < 0) i0 = 0;
            if (j0 < 0) j0 = 0;
            if (i1 >= s->piste_nx) i1 = s->piste_nx - 1;
            if (j1 >= s->piste_nz) j1 = s->piste_nz - 1;

            for (int j = j0; j <= j1; j++) {
                float wz = s->piste_z0 + (float)j * s->piste_cell;
                for (int i = i0; i <= i1; i++) {
                    float wx = s->piste_x0 + (float)i * s->piste_cell;
                    float rx = wx - p0.x, rz = wz - p0.y;
                    float along = rx * tx + rz * tz;
                    if (along < -2.5f || along > seg + 2.5f) continue;
                    float t = hm_clampf(along / seg, 0.0f, 1.0f);
                    float w_right = wr0 + (wr1 - wr0) * t;
                    float w_left  = wl0 + (wl1 - wl0) * t;
                    float lat = rx * lx + rz * lz;
                    float limit = lat >= 0.0f ? w_left : w_right;
                    float edge = limit - fabsf(lat);
                    if (edge > -4.5f) {
                        float v = hm_clampf((edge + 4.5f) / 6.5f, 0.0f, 1.0f);
                        uint8_t b = (uint8_t)(v * 255.0f);
                        size_t idx = ((size_t)j * (size_t)s->piste_nx + (size_t)i) * 4;
                        if (b > s->piste_rgba[idx]) {
                            float itx = tx0 + (tx1 - tx0) * t;
                            float itz = tz0 + (tz1 - tz0) * t;
                            float il = fmaxf(sqrtf(itx * itx + itz * itz), 1e-4f);
                            itx /= il; itz /= il;
                            s->piste_rgba[idx + 0] = b;
                            s->piste_rgba[idx + 1] = (uint8_t)(hm_clampf(itx * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f);
                            s->piste_rgba[idx + 2] = (uint8_t)(hm_clampf(itz * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f);
                            s->piste_rgba[idx + 3] = 255;
                        }
                    }
                }
            }
        }
    }
}

void hm_run_frame(const hm_run *r, float x, float z, float hint_s,
                  float *out_s, float *out_left, hm_vec2 *out_dir) {
    int lo = 0, hi = r->count - 2;
    if (hint_s >= 0.0f && r->step > 0.0f) {
        int c = (int)(hint_s / r->step);
        lo = c - 40; if (lo < 0) lo = 0;
        hi = c + 40; if (hi > r->count - 2) hi = r->count - 2;
    }

    float best_d2 = 1e30f;
    float best_s = 0.0f;
    float best_left = 0.0f;
    hm_vec2 best_dir = { 0.0f, 1.0f };

    for (int i = lo; i <= hi; i++) {
        hm_vec2 a = r->points[i];
        hm_vec2 b = r->points[i + 1];
        float dx = b.x - a.x, dz = b.y - a.y;
        float l2 = dx * dx + dz * dz;
        if (l2 < 1e-6f) continue;
        float t = hm_clampf(((x - a.x) * dx + (z - a.y) * dz) / l2, 0.0f, 1.0f);
        float px = a.x + dx * t, pz = a.y + dz * t;
        float ex = x - px, ez = z - pz;
        float d2 = ex * ex + ez * ez;
        if (d2 < best_d2) {
            best_d2 = d2;
            float invl = 1.0f / sqrtf(l2);
            float tx = dx * invl, tz = dz * invl;
            best_s = ((float)i + t) * r->step;
            best_left = ex * tz - ez * tx;
            best_dir = (hm_vec2){ tx, tz };
        }
    }

    if (out_s) *out_s = best_s;
    if (out_left) *out_left = best_left;
    if (out_dir) *out_dir = best_dir;
}

/*
 * Sweep heightmap toward the sun to compute soft mountain ridge self-shadows
 * (matches the visual effect of `ridgeShade` in `game/slopeLand.ts`).
 */
static void compute_ridge_grid(const hm_slice *s, const hm_grid *g, hm_vec3 sun_dir, uint8_t **out_buf) {
    size_t total = (size_t)g->nx * (size_t)g->nz;
    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) return;

    float flat = sqrtf(sun_dir.x * sun_dir.x + sun_dir.z * sun_dir.z);
    if (flat < 1e-4f) {
        memset(buf, 255, total);
        *out_buf = buf;
        return;
    }
    float dx = sun_dir.x / flat;
    float dz = sun_dir.z / flat;
    float sun_slope = sun_dir.y / flat;

    /* Fast adaptive horizon march toward the sun for each grid cell. */
    const float max_dist = (g->cell > 8.0f) ? 3200.0f : 2200.0f;
    for (int j = 0; j < g->nz; j++) {
        float wz = g->z0 + (float)j * g->cell;
        for (int i = 0; i < g->nx; i++) {
            float h0 = g->data[(size_t)j * (size_t)g->nx + (size_t)i];
            if (isnan(h0)) {
                buf[(size_t)j * (size_t)g->nx + (size_t)i] = 255;
                continue;
            }
            float wx = g->x0 + (float)i * g->cell;
            float max_over = -1e9f;
            float step = fmaxf(g->cell * 1.5f, 12.0f);
            for (float d = step; d < max_dist; d += step) {
                float sx = wx + dx * d;
                float sz = wz + dz * d;
                float sh = (d < 360.0f && g->cell < 8.0f)
                    ? hm_grid_sample(&s->near_grid, sx, sz)
                    : hm_grid_sample(&s->far_grid, sx, sz);
                if (isnan(sh)) sh = hm_grid_sample(&s->far_grid, sx, sz);
                if (!isnan(sh)) {
                    float ray_y = h0 + sun_slope * d;
                    float over = (sh - ray_y) / fmaxf(d * 0.055f, 8.0f);
                    if (over > max_over) max_over = over;
                    if (max_over > 1.2f) break;
                }
                step *= 1.16f;
            }
            /* Soft penumbra transition so ridge shadows look natural across snowfields */
            float shadow = hm_clampf(max_over * 0.85f + 0.15f, 0.0f, 1.0f);
            float lit = 1.0f - shadow * 0.82f;
            buf[(size_t)j * (size_t)g->nx + (size_t)i] = (uint8_t)(hm_clampf(lit, 0.0f, 1.0f) * 255.0f);
        }
    }
    *out_buf = buf;
}

void hm_slice_build_ridge_shade(hm_slice *s, hm_vec3 sun_dir) {
    free(s->ridge_far);  s->ridge_far = NULL;
    free(s->ridge_near); s->ridge_near = NULL;
    compute_ridge_grid(s, &s->far_grid, sun_dir, &s->ridge_far);
    compute_ridge_grid(s, &s->near_grid, sun_dir, &s->ridge_near);
}

void hm_run_edges(const hm_run *r, float s, float *out_lo, float *out_hi) {
    if (!r || r->count < 2) {
        if (out_lo) *out_lo = -12.0f;
        if (out_hi) *out_hi =  12.0f;
        return;
    }
    float f = hm_clampf(s / fmaxf(r->step, 1e-4f), 0.0f, (float)(r->count - 1));
    int k = (int)floorf(f);
    if (k > r->count - 2) k = r->count - 2;
    float t = f - (float)k;
    float lo = hm_lerpf(r->piste[k].x, r->piste[k + 1].x, t);
    float hi = hm_lerpf(r->piste[k].y, r->piste[k + 1].y, t);
    if (out_lo) *out_lo = lo;
    if (out_hi) *out_hi = hi;
}

const char *hm_run_label(const hm_run *r) {
    if (!r || !r->id[0]) return "Alpine Run";
    if (strcmp(r->id, "g2") == 0 || strcmp(r->id, "g2-1") == 0) return "The Spire";
    if (strcmp(r->id, "g2-2") == 0) return "The Long Blue";
    if (strcmp(r->id, "g2-3") == 0) return "Black Tooth";
    if (strcmp(r->id, "g2-4") == 0) return "Ridgeway";
    if (strcmp(r->id, "g2-5") == 0) return "South Face";
    if (strcmp(r->id, "g2-6") == 0) return "South Wall";
    if (strcmp(r->id, "w2") == 0 || strcmp(r->id, "w2-1") == 0) return "Silent Warden";
    if (strcmp(r->id, "w2-3") == 0) return "Pale Crown";
    if (strcmp(r->id, "w2-10") == 0) return "Carndale";
    if (strcmp(r->id, "w2-2") == 0) return "Warden's Spur";
    if (strcmp(r->id, "w2-17") == 0) return "Balestead";
    if (strcmp(r->id, "w2-41") == 0) return "Warden's Fall";
    return r->id;
}

static inline float smooth01f(float t) {
    float c = hm_clampf(t, 0.0f, 1.0f);
    return c * c * (3.0f - 2.0f * c);
}

static float outside_single_run(const hm_run *r, float x, float z) {
    float s = 0.0f, left = 0.0f;
    hm_run_frame(r, x, z, -1.0f, &s, &left, NULL);
    float lo = 0.0f, hi = 0.0f;
    hm_run_edges(r, s, &lo, &hi);
    float len = (float)(r->count - 1) * r->step;
    float d_lat = fmaxf(lo - left, left - hi);
    float d_end = fmaxf(-4.0f - s, s - len - 4.0f);
    return fmaxf(d_lat, d_end);
}

float hm_slice_outside_pistes(const hm_slice *s, int skip_run, float x, float z) {
    float best = 1e9f;
    for (int ri = 0; ri < s->run_count; ri++) {
        if (ri == skip_run) continue;
        float d = outside_single_run(&s->runs[ri], x, z);
        if (d < best) best = d;
    }
    return best;
}

void hm_slice_narrow_pistes(hm_slice *s) {
    /* Exact port of `narrowFoot` for hub pistes in `game/slopeVillage.ts` (L333, L357-362) */
    const float v_foot = 80.0f;
    const float narrow_outer = 22.0f;
    for (int ri = 0; ri < s->run_count; ri++) {
        hm_run *r = &s->runs[ri];
        if (r->count < 2) continue;
        hm_vec2 foot = r->points[r->count - 1];
        for (int k = 0; k < r->count; k++) {
            float dx = r->points[k].x - foot.x;
            float dz = r->points[k].y - foot.y;
            float dist = sqrtf(dx * dx + dz * dz);
            float w = 1.0f - smooth01f((dist - v_foot) / 30.0f);
            if (w <= 0.0f) continue;
            float ax = fabsf(r->piste[k].x);
            float ay = fabsf(r->piste[k].y);
            float sx = r->piste[k].x < 0.0f ? -1.0f : 1.0f;
            float sy = r->piste[k].y < 0.0f ? -1.0f : 1.0f;
            r->piste[k].x = sx * (ax + (fminf(ax, narrow_outer) - ax) * w);
            r->piste[k].y = sy * (ay + (fminf(ay, narrow_outer) - ay) * w);
        }
    }
    hm_slice_build_piste_mask(s);
}

void hm_slice_level_village(hm_slice *s, const hm_level_pad *pads, int pad_count, const hm_level_square *sq) {
    if ((!pads || pad_count <= 0) && (!sq || !sq->valid)) return;

    float bx0 = 1e9f, bz0 = 1e9f, bx1 = -1e9f, bz1 = -1e9f;
    float *reaches = (float *)malloc((size_t)(pad_count > 0 ? pad_count : 1) * sizeof(float));
    if (!reaches) return;

    for (int p = 0; p < pad_count; p++) {
        const hm_level_pad *b = &pads[p];
        float fx = cosf(b->turn), fz = sinf(b->turn);
        float hw = b->w * 0.5f, hd = b->d * 0.5f;
        float most = 0.0f;
        for (int cu = -1; cu <= 1; cu += 2) {
            for (int cv = -1; cv <= 1; cv += 2) {
                float u = (float)cu * hw;
                float out = (float)cv * hd;
                float wx = b->x + fx * out + fz * u;
                float wz = b->z + fz * out - fx * u;
                float gh = hm_slice_height(s, wx, wz);
                float diff = fabsf(gh - b->y);
                if (diff > most) most = diff;
            }
        }
        reaches[p] = hm_clampf(most * 1.4f, 3.0f, 9.0f);
        float r = reaches[p] + fmaxf(b->w, b->d) + 4.0f;
        if (b->x - r < bx0) bx0 = b->x - r;
        if (b->z - r < bz0) bz0 = b->z - r;
        if (b->x + r > bx1) bx1 = b->x + r;
        if (b->z + r > bz1) bz1 = b->z + r;
    }
    if (sq && sq->valid) {
        if (sq->x - 32.0f < bx0) bx0 = sq->x - 32.0f;
        if (sq->z - 32.0f < bz0) bz0 = sq->z - 32.0f;
        if (sq->x + 32.0f > bx1) bx1 = sq->x + 32.0f;
        if (sq->z + 32.0f > bz1) bz1 = sq->z + 32.0f;
    }

    /* Cache off-piste distances on a 2 m lattice covering the village bounding box (fast!) */
    int ox0 = (int)floorf(bx0 * 0.5f) - 2, oz0 = (int)floorf(bz0 * 0.5f) - 2;
    int ox1 = (int)ceilf(bx1 * 0.5f) + 2,  oz1 = (int)ceilf(bz1 * 0.5f) + 2;
    int ow = ox1 - ox0 + 1, oh = oz1 - oz0 + 1;
    float *off_cache = (float *)malloc((size_t)ow * (size_t)oh * sizeof(float));
    if (!off_cache) { free(reaches); return; }
    for (int j = 0; j < oh; j++) {
        float wz = (float)(oz0 + j) * 2.0f;
        for (int i = 0; i < ow; i++) {
            float wx = (float)(ox0 + i) * 2.0f;
            off_cache[(size_t)j * (size_t)ow + (size_t)i] = hm_slice_outside_pistes(s, -1, wx, wz);
        }
    }

    hm_grid *grids[2] = { &s->snow, &s->near_grid };
    for (int gi = 0; gi < 2; gi++) {
        hm_grid *g = grids[gi];
        int i0 = (int)floorf((bx0 - g->x0) / g->cell);
        int i1 = (int)ceilf((bx1 - g->x0) / g->cell);
        int j0 = (int)floorf((bz0 - g->z0) / g->cell);
        int j1 = (int)ceilf((bz1 - g->z0) / g->cell);
        if (i0 < 0) i0 = 0;
        if (j0 < 0) j0 = 0;
        if (i1 >= g->nx) i1 = g->nx - 1;
        if (j1 >= g->nz) j1 = g->nz - 1;

        for (int j = j0; j <= j1; j++) {
            float wz = g->z0 + (float)j * g->cell;
            int cj = (int)floorf(wz * 0.5f + 0.5f) - oz0;
            if (cj < 0) cj = 0;
            if (cj >= oh) cj = oh - 1;
            for (int i = i0; i <= i1; i++) {
                size_t idx = (size_t)j * (size_t)g->nx + (size_t)i;
                float orig = g->data[idx];
                if (isnan(orig)) continue;
                float wx = g->x0 + (float)i * g->cell;
                float h = orig;
                bool touched = false;

                /* House pads (exact `ownPoint` footprint + 1 m collar + smooth bank) */
                for (int p = 0; p < pad_count; p++) {
                    const hm_level_pad *b = &pads[p];
                    float reach = reaches[p];
                    float maxr = reach + fmaxf(b->w, b->d) + 2.0f;
                    if (fabsf(wx - b->x) > maxr || fabsf(wz - b->z) > maxr) continue;
                    float fx = cosf(b->turn), fz = sinf(b->turn);
                    float dx = wx - b->x, dz = wz - b->z;
                    float u = dx * fz - dz * fx;
                    float v = b->d * 0.5f - (dx * fx + dz * fz);
                    float o = fmaxf(fmaxf(-b->w * 0.5f - 1.0f - u, u - b->w * 0.5f - 1.0f),
                                    fmaxf(-1.0f - v, v - b->d - 1.0f));
                    if (o > reach) continue;
                    h = (o <= 0.0f) ? b->y : h + (b->y - h) * (1.0f - smooth01f(o / reach));
                    touched = true;
                }

                /* Village square floor */
                if (sq && sq->valid) {
                    float dx = wx - sq->x, dz = wz - sq->z;
                    float o = fmaxf(fabsf(dx * sq->ax + dz * sq->az) - sq->along,
                                    fabsf(-dx * sq->az + dz * sq->ax) - sq->across) - 1.0f;
                    if (o < 5.0f) {
                        h = (o <= 0.0f) ? sq->y : h + (sq->y - h) * (1.0f - smooth01f(o / 5.0f));
                        touched = true;
                    }
                }

                if (!touched) continue;
                int ci = (int)floorf(wx * 0.5f + 0.5f) - ox0;
                if (ci < 0) ci = 0;
                if (ci >= ow) ci = ow - 1;
                float off = off_cache[(size_t)cj * (size_t)ow + (size_t)ci];
                float keep = smooth01f((off - 1.0f) / 2.0f);
                if (keep > 0.0f) {
                    g->data[idx] = orig + (h - orig) * keep;
                }
            }
        }
    }

    free(off_cache);
    free(reaches);
}

static inline float cave_smooth01(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void hm_slice_carve_cave(hm_slice *s, hm_vec3 mouth_pos, float mouth_yaw, hm_vec3 camp_pos) {
    if (!s) return;
    /* In `cave_world(o, sy, cy, lat, y, -t)`:
     *   inward along tunnel (+t) = (-sy, -cy)
     *   lateral right (+lat)     = (cy, -sy) */
    float sy = sinf(mouth_yaw), cy = cosf(mouth_yaw);
    float ax = -sy, az = -cy;
    float lx =  cy, lz = -sy;
    float y0 = mouth_pos.y;
    const float camp_r = 7.5f, camp_blend = 4.5f;
    const float hole_hw = 3.65f, hole_blend = 1.65f;

    hm_grid *grids[2] = { &s->snow, &s->near_grid };
    for (int gi = 0; gi < 2; gi++) {
        hm_grid *g = grids[gi];
        if (!g->data || g->nx <= 0 || g->nz <= 0) continue;
        float bx0 = fminf(mouth_pos.x, camp_pos.x) - 22.0f;
        float bz0 = fminf(mouth_pos.z, camp_pos.z) - 22.0f;
        float bx1 = fmaxf(mouth_pos.x, camp_pos.x) + 22.0f;
        float bz1 = fmaxf(mouth_pos.z, camp_pos.z) + 22.0f;
        int i0 = (int)floorf((bx0 - g->x0) / g->cell);
        int i1 = (int)ceilf((bx1 - g->x0) / g->cell);
        int j0 = (int)floorf((bz0 - g->z0) / g->cell);
        int j1 = (int)ceilf((bz1 - g->z0) / g->cell);
        if (i0 < 0) i0 = 0;
        if (j0 < 0) j0 = 0;
        if (i1 >= g->nx) i1 = g->nx - 1;
        if (j1 >= g->nz) j1 = g->nz - 1;

        for (int j = j0; j <= j1; j++) {
            float wz = g->z0 + (float)j * g->cell;
            for (int i = i0; i <= i1; i++) {
                float wx = g->x0 + (float)i * g->cell;
                float h = g->data[j * g->nx + i];
                if (isnan(h)) continue;

                /* 1. Level outdoor camp pad smoothly to y0 (matches `carve` in `slopeDungeon.ts`) */
                float dc = hypotf(wx - camp_pos.x, wz - camp_pos.z);
                if (dc < camp_r + camp_blend) {
                    float w = 1.0f - cave_smooth01((dc - camp_r) / camp_blend);
                    h = h + (y0 - h) * w;
                }

                /* 2. Carve deep open tunnel throat (-0.5 .. 13.0 m inside mouth) so steep cliff terrain drops
                 *    well below the stone flagstone floor and never occludes the lit masonry interior! */
                float rx = wx - mouth_pos.x, rz = wz - mouth_pos.z;
                float t_in = rx * ax + rz * az;
                float lat  = rx * lx + rz * lz;
                if (t_in >= -0.1f && t_in <= 13.5f && fabsf(lat) <= hole_hw + hole_blend) {
                    float w_lat = 1.0f - cave_smooth01((fabsf(lat) - hole_hw) / hole_blend);
                    float w_t0  = cave_smooth01((t_in + 0.1f) / 0.9f);
                    float w_t1  = 1.0f - cave_smooth01((t_in - 11.8f) / 1.7f);
                    float w = w_lat * w_t0 * w_t1;
                    float target = y0 - 3.6f - fmaxf(0.0f, t_in - 2.0f) * 0.22f;
                    if (target < h) h = h + (target - h) * w;
                }

                g->data[j * g->nx + i] = h;
            }
        }
    }
}
