#include "hm_files.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const hm_baked_file *s_files;
static int s_count;

void hm_files_bake(const hm_baked_file *files, int count) {
    s_files = files;
    s_count = count;
}

/* ---------------- Inflate (RFC 1951) ---------------- */

typedef struct {
    const uint8_t *in, *in_end;
    uint8_t *out;
    size_t   at, cap;
    uint64_t bits;    /* read ahead, the next one lowest */
    int      held;
    bool     spoilt;
} inflater;

/* A code's lengths as two tables: codes of up to FAST bits looked up at once, longer ones counted out length by length. */
enum { FAST = 10, MOST = 15 };
typedef struct {
    uint16_t fast[1 << FAST];  /* the symbol and its length (symbol << 4 | length), 0 where it is longer */
    uint16_t count[MOST + 1];
    uint16_t symbol[288];      /* in the order of their codes */
} huffman;

static void fill(inflater *z) {
    while (z->held <= 56 && z->in < z->in_end) {
        z->bits |= (uint64_t)*z->in++ << z->held;
        z->held += 8;
    }
}

static uint32_t take(inflater *z, int n) {
    if (z->held < n) fill(z);
    if (z->held < n) { z->spoilt = true; return 0; }
    uint32_t v = (uint32_t)(z->bits & ((1ull << n) - 1));
    z->bits >>= n;
    z->held -= n;
    return v;
}

static void lay_out(huffman *h, const uint8_t *lengths, int n) {
    uint16_t offs[MOST + 2], next[MOST + 2];
    memset(h, 0, sizeof(*h));
    for (int i = 0; i < n; i++) h->count[lengths[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    next[1] = 0;
    for (int l = 1; l <= MOST; l++) {
        offs[l + 1] = (uint16_t)(offs[l] + h->count[l]);
        next[l + 1] = (uint16_t)((next[l] + h->count[l]) << 1);
    }
    for (int i = 0; i < n; i++) {
        int l = lengths[i];
        if (!l) continue;
        h->symbol[offs[l]++] = (uint16_t)i;
        uint32_t code = next[l]++;
        if (l > FAST) continue;
        /* (Codes come highest bit first, and the bits are held lowest first: turned round for the table.) */
        uint32_t turned = 0;
        for (int b = 0; b < l; b++) if (code & (1u << b)) turned |= 1u << (l - 1 - b);
        for (uint32_t k = turned; k < (1u << FAST); k += 1u << l) h->fast[k] = (uint16_t)(i << 4 | l);
    }
}

static int decode(inflater *z, const huffman *h) {
    if (z->held < MOST) fill(z);
    uint16_t quick = h->fast[z->bits & ((1u << FAST) - 1)];
    if (quick) {
        int l = quick & 15;
        if (l > z->held) { z->spoilt = true; return -1; }
        z->bits >>= l;
        z->held -= l;
        return quick >> 4;
    }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l <= MOST; l++) {
        code |= (int)take(z, 1);
        if (z->spoilt) return -1;
        int count = h->count[l];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    z->spoilt = true;
    return -1;
}

static void inflate_codes(inflater *z, const huffman *lit, const huffman *dist) {
    static const uint16_t len_base[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t  len_more[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t far_base[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t  far_more[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    while (!z->spoilt) {
        int s = decode(z, lit);
        if (s < 0 || s == 256) return;
        if (s < 256) {
            if (z->at >= z->cap) { z->spoilt = true; return; }
            z->out[z->at++] = (uint8_t)s;
            continue;
        }
        s -= 257;
        if (s >= 29) { z->spoilt = true; return; }
        size_t len = len_base[s] + take(z, len_more[s]);
        int d = decode(z, dist);
        if (d < 0 || d >= 30) { z->spoilt = true; return; }
        size_t far = far_base[d] + take(z, far_more[d]);
        if (z->spoilt || far > z->at || len > z->cap - z->at) { z->spoilt = true; return; }
        /* (A byte at a time: what is copied may run into what is being written.) */
        for (uint8_t *to = z->out + z->at, *end = to + len; to < end; to++) *to = to[-(ptrdiff_t)far];
        z->at += len;
    }
}

static bool inflate_whole(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_len) {
    inflater z = { .in = in, .in_end = in + in_len, .out = out, .cap = out_len };
    huffman lit, dist;
    bool last = false;
    while (!last && !z.spoilt) {
        uint8_t lengths[320] = { 0 };
        last = take(&z, 1) != 0;
        switch (take(&z, 2)) {
        case 0: { /* as it is */
            take(&z, z.held & 7);
            uint32_t n = take(&z, 16), not_n = take(&z, 16);
            if (z.spoilt || n != (~not_n & 0xffffu) || n > z.cap - z.at) return false;
            for (uint32_t i = 0; i < n; i++) z.out[z.at++] = (uint8_t)take(&z, 8);
            break;
        }
        case 1: /* the codes the format itself gives */
            for (int i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lay_out(&lit, lengths, 288);
            memset(lengths, 5, 30);
            lay_out(&dist, lengths, 30);
            inflate_codes(&z, &lit, &dist);
            break;
        case 2: { /* its own codes, their lengths coded too */
            static const uint8_t order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
            int n_lit = (int)take(&z, 5) + 257, n_dist = (int)take(&z, 5) + 1, n_len = (int)take(&z, 4) + 4;
            if (z.spoilt || n_lit > 286 || n_dist > 30) return false;
            for (int i = 0; i < n_len; i++) lengths[order[i]] = (uint8_t)take(&z, 3);
            lay_out(&lit, lengths, 19);
            memset(lengths, 0, sizeof(lengths));
            for (int i = 0; i < n_lit + n_dist;) {
                int s = decode(&z, &lit);
                if (s < 0) return false;
                if (s < 16) { lengths[i++] = (uint8_t)s; continue; }
                if (s == 16 && i == 0) return false;
                uint8_t again = s == 16 ? lengths[i - 1] : 0;
                int times = s == 16 ? 3 + (int)take(&z, 2) : s == 17 ? 3 + (int)take(&z, 3) : 11 + (int)take(&z, 7);
                if (z.spoilt || i + times > n_lit + n_dist) return false;
                while (times--) lengths[i++] = again;
            }
            lay_out(&lit, lengths, n_lit);
            lay_out(&dist, lengths + n_lit, n_dist);
            inflate_codes(&z, &lit, &dist);
            break;
        }
        default: return false;
        }
    }
    return !z.spoilt && z.at == out_len;
}

static uint32_t crc32_of(const uint8_t *p, size_t n) {
    uint32_t table[256], c = 0xffffffffu;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t v = i;
        for (int k = 0; k < 8; k++) v = (v >> 1) ^ (0xedb88320u & (0u - (v & 1u)));
        table[i] = v;
    }
    for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 255u] ^ (c >> 8);
    return ~c;
}

/* ---------------- Reading ---------------- */

/* (Either slash, a host joining paths by its own.) */
static bool same_path(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if ((*a == '\\' ? '/' : *a) != (*b == '\\' ? '/' : *b)) return false;
    return *a == *b;
}

static uint8_t *read_baked(const char *name, size_t *out_len) {
    for (int i = 0; i < s_count; i++) {
        const hm_baked_file *f = &s_files[i];
        if (!same_path(f->name, name)) continue;
        uint8_t *buf = (uint8_t *)malloc((size_t)f->len + 1);
        if (!buf) return NULL;
        if (!inflate_whole(f->packed, f->packed_len, buf, f->len) || crc32_of(buf, f->len) != f->crc) { free(buf); return NULL; }
        buf[f->len] = 0;
        if (out_len) *out_len = f->len;
        return buf;
    }
    return NULL;
}

uint8_t *hm_file_read(const char *path, size_t *out_len) {
    if (strncmp(path, HM_BAKED, sizeof(HM_BAKED) - 1) == 0) return read_baked(path + sizeof(HM_BAKED) - 1, out_len);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = n < 0 ? NULL : (uint8_t *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    if (out_len) *out_len = got;
    return buf;
}
