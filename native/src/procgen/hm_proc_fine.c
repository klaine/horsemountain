#include "hm_proc_fine.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static float smooth01(float t) { t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t); return t * t * (3.0f - 2.0f * t); }

static float hash2(int x, int z, uint32_t seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)z * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xffffffu) * (2.0f / 16777215.0f) - 1.0f;
}

/* Smooth noise of -1 to 1, one lattice step to a unit. */
static float noise2(float x, float z, uint32_t seed) {
    float fx = floorf(x), fz = floorf(z), u = x - fx, v = z - fz;
    int i = (int)fx, j = (int)fz;
    u = u * u * (3.0f - 2.0f * u);
    v = v * v * (3.0f - 2.0f * v);
    float a = hash2(i, j, seed), b = hash2(i + 1, j, seed), c = hash2(i, j + 1, seed), d = hash2(i + 1, j + 1, seed);
    return (a * (1.0f - u) + b * u) * (1.0f - v) + (c * (1.0f - u) + d * u) * v;
}

/* Each size turned from the last, so that the lattice shows in none. */
static float fbm2(float x, float z, int sizes, uint32_t seed) {
    float sum = 0.0f, share = 0.5f;
    for (int i = 0; i < sizes; i++) {
        sum += noise2(x, z, seed + (uint32_t)i * 17u) * share;
        share *= 0.5f;
        float qx = 1.6f * x - 1.2f * z, qz = 1.2f * x + 1.6f * z;
        x = qx; z = qz;
    }
    return sum;
}

/* Sharp along its ridges: 0 to about 1. */
static float ridged2(float x, float z, int sizes, uint32_t seed) {
    float sum = 0.0f, share = 0.5f, w = 1.0f;
    for (int i = 0; i < sizes; i++) {
        float r = 1.0f - fabsf(noise2(x, z, seed + (uint32_t)i * 13u));
        r *= r * w;
        w = r * 2.0f > 1.0f ? 1.0f : r * 2.0f;
        sum += r * share;
        share *= 0.5f;
        float qx = 1.6f * x - 1.2f * z, qz = 1.2f * x + 1.6f * z;
        x = qx; z = qz;
    }
    return sum;
}

/* What gathers a height onto ledges `bed` metres apart: flat above each, steep below it. */
static float ledge(float y, float bed) {
    float at = y / bed;
    at -= floorf(at);
    return (smooth01((at - 0.25f) / 0.5f) - at) * bed;
}

/* The carving at a point: its height `y`, how the land falls there, how far it stands over what is about it, and how free it is. */
static float carved(float x, float z, float y, float gx, float gz, float proud, float loose) {
    float steep = sqrtf(gx * gx + gz * gz);
    /* (From some thirty degrees, whole at forty-five: what is ridden off the piste is left as smooth as it was.) */
    float face = smooth01((steep - 0.58f) / 0.42f) * loose;
    float crest = smooth01((proud - 0.5f) / 1.6f) * loose;
    if (face <= 0.0f && crest <= 0.0f) return 0.0f;
    float add = 0.0f;
    if (face > 0.0f) {
        float bent = fbm2(x / 45.0f, z / 45.0f, 3, 42u);
        float tilt = x * 0.16f - z * 0.10f;
        /* (Beds in some faces and not in others; between them the same faces run in chutes.) */
        float bedded = smooth01((fbm2(x / 110.0f, z / 110.0f, 2, 78u) + 0.22f) / 0.4f);
        add += ledge(y + tilt + bent * 17.0f, 12.0f) * 0.62f * bedded * face;
        add += ledge(y + tilt * 1.3f + bent * 9.0f + 3.0f, 4.6f) * 0.40f * bedded * face;
        float chute = ridged2(x / 31.0f + bent * 0.6f, z / 31.0f, 3, 71u);
        add -= smooth01((chute - 0.42f) / 0.35f) * 4.2f * (1.0f - 0.55f * bedded) * face;
        add += (ridged2(x / 13.0f, z / 13.0f, 3, 303u) - 0.45f) * 2.6f * face;
    }
    if (crest > 0.0f) add += (ridged2(x / 10.0f, z / 10.0f, 2, 619u) - 0.42f) * 3.4f * crest;
    return add;
}

static float cubic(float a, float b, float c, float d) { return (9.0f * (b + c) - a - d) * 0.0625f; }

/* Each point's distance from the nearest that is 0, by two passes over them, in metres (near enough a circle). */
static void spread(float *away, int nx, int nz, float cell) {
    const float D = cell * 1.41421356f;
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
        float *a = away + (size_t)j * nx + i;
        if (i > 0) a[0] = fminf(a[0], a[-1] + cell);
        if (j > 0) {
            a[0] = fminf(a[0], a[-nx] + cell);
            if (i > 0) a[0] = fminf(a[0], a[-nx - 1] + D);
            if (i < nx - 1) a[0] = fminf(a[0], a[-nx + 1] + D);
        }
    }
    for (int j = nz - 1; j >= 0; j--) for (int i = nx - 1; i >= 0; i--) {
        float *a = away + (size_t)j * nx + i;
        if (i < nx - 1) a[0] = fminf(a[0], a[1] + cell);
        if (j < nz - 1) {
            a[0] = fminf(a[0], a[nx] + cell);
            if (i < nx - 1) a[0] = fminf(a[0], a[nx + 1] + D);
            if (i > 0) a[0] = fminf(a[0], a[nx - 1] + D);
        }
    }
}

/* How free each point is of what is held and of the land's edge, 0 to 1, in `away`; `edge`, room to work in. */
static void loosened(const float *in, const uint8_t *held, int nx, int nz, float cell, float *away, float *edge) {
    size_t n = (size_t)nx * (size_t)nz;
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
        size_t k = (size_t)j * nx + i;
        away[k] = held[k] ? 0.0f : 1e6f;
        edge[k] = (isnan(in[k]) || i == 0 || j == 0 || i == nx - 1 || j == nz - 1) ? 0.0f : 1e6f;
    }
    spread(away, nx, nz, cell);
    spread(edge, nx, nz, cell);
    for (size_t k = 0; k < n; k++) away[k] = smooth01((away[k] - 8.0f) / 32.0f) * smooth01((edge[k] - 100.0f) / 50.0f);
}

/* A land's points and those half way between them. */
static void halved(const float *in, int nx, int nz, float *out) {
    int fx = nx * 2 - 1;
    /* The points between, on a curve along each row and then between the rows: straight between, where one of the four has no land. */
#define IN(i, j) in[(size_t)(j) * nx + (i)]
    for (int j = 0; j < nz; j++) {
        float *row = out + (size_t)(j * 2) * fx;
        for (int i = 0; i < nx; i++) {
            row[i * 2] = IN(i, j);
            if (i == nx - 1) continue;
            float b = IN(i, j), c = IN(i + 1, j), m = i > 0 && i < nx - 2 ? cubic(IN(i - 1, j), b, c, IN(i + 2, j)) : NAN;
            row[i * 2 + 1] = isnan(m) ? (b + c) * 0.5f : m;
        }
    }
    for (int j = 0; j < nz - 1; j++) {
        float *b = out + (size_t)(j * 2) * fx, *m = b + fx, *c = m + fx, *a = j > 0 ? b - 2 * fx : NULL, *d = j < nz - 2 ? c + 2 * fx : NULL;
        for (int i = 0; i < fx; i++) {
            float v = a && d ? cubic(a[i], b[i], c[i], d[i]) : NAN;
            m[i] = isnan(v) ? (b[i] + c[i]) * 0.5f : v;
        }
    }
#undef IN
}

/* Rock broken into blocks: about each of a scatter of points, one to a cell, a plane tilted its own way, the highest of them standing;
 * so that it is of flat faces meeting in sharp grooves. About nought on the whole, some 0.5 either way. */
static float blocks2(float x, float z, uint32_t seed) {
    int i = (int)floorf(x), j = (int)floorf(z);
    float best = -9.0f;
    for (int b = j - 1; b <= j + 1; b++) for (int a = i - 1; a <= i + 1; a++) {
        float dx = x - (float)a - 0.5f - 0.4f * hash2(a, b, seed), dz = z - (float)b - 0.5f - 0.4f * hash2(a, b, seed + 7u);
        float h = 0.3f * hash2(a, b, seed + 19u) - 0.8f * (dx * hash2(a, b, seed + 31u) + dz * hash2(a, b, seed + 43u)) - 0.35f * (dx * dx + dz * dz);
        if (h > best) best = h;
    }
    return best - 0.22f;
}

/* What a surveyed face has between points four metres apart, which they do not hold. */
static float rugged(float x, float z, float y, float gx, float gz, float proud, float loose) {
    float steep = sqrtf(gx * gx + gz * gz);
    /* (From some forty degrees: what holds snow, and is ridden, is left as the survey has it.) */
    float face = smooth01((steep - 0.8f) / 0.45f) * loose, crest = smooth01((proud - 1.4f) / 2.6f) * loose, add = 0.0f;
    if (face <= 0.0f && crest <= 0.0f) return 0.0f;
    float bent = fbm2(x / 38.0f, z / 38.0f, 2, 142u), stone = blocks2(x / 5.3f + bent, z / 5.3f - bent, 911u);
    if (face > 0.0f) {
        /* (As much of it as the rock of the Lyngen Alps has at that steepness, by its survey at a metre.) */
        float much = 1.05f * steep * sqrtf(steep);
        if (much > 5.0f) much = 5.0f;
        float bedded = smooth01((fbm2(x / 90.0f, z / 90.0f, 2, 178u) + 0.3f) / 0.5f);
        add += much * face * (1.5f * stone + 0.34f * ledge(y + x * 0.13f - z * 0.09f + bent * 9.0f, 5.5f) * bedded + 0.9f * (ridged2(x / 8.5f, z / 8.5f, 2, 503u) - 0.42f));
    }
    /* (A crest broken into teeth, with notches between them.) */
    if (crest > 0.0f) add += crest * (1.9f * stone - 2.4f * smooth01((ridged2(x / 14.0f, z / 14.0f, 2, 719u) - 0.5f) / 0.2f) + 0.5f);
    return add;
}

void hm_proc_fine_rock(const float *in, const uint8_t *held, int nx, int nz, float x0, float z0, float cell, float *out) {
    size_t n = (size_t)nx * (size_t)nz;
    int fx = nx * 2 - 1, fz = nz * 2 - 1;
    halved(in, nx, nz, out);
    float *away = held ? (float *)malloc(n * sizeof(float)) : NULL, *edge = held ? (float *)malloc(n * sizeof(float)) : NULL;
    if (held && (!away || !edge)) { free(away); free(edge); return; }
    if (held) loosened(in, held, nx, nz, cell, away, edge);
#define IN(i, j) in[(size_t)(j) * nx + (i)]
#define MID(q, r) (0.25f * (IN(a + (q), b + (r)) + IN(a1 + (q), b + (r)) + IN(a + (q), b1 + (r)) + IN(a1 + (q), b1 + (r))))
    for (int j = 4; j < fz - 4; j++) for (int i = 4; i < fx - 4; i++) {
        float *o = out + (size_t)j * fx + i;
        if (isnan(*o)) continue;
        int a = i >> 1, b = j >> 1, a1 = a + (i & 1), b1 = b + (j & 1);
        float loose = away ? 0.25f * (away[(size_t)b * nx + a] + away[(size_t)b * nx + a1] + away[(size_t)b1 * nx + a] + away[(size_t)b1 * nx + a1]) : 1.0f;
        if (loose <= 0.0f) continue;
        float gx = (MID(1, 0) - MID(-1, 0)) / (2.0f * cell), gz = (MID(0, 1) - MID(0, -1)) / (2.0f * cell);
        /* (How far it stands over the ground eight metres off, on whichever line across it that falls away from it most.) */
        float m = MID(0, 0), p1 = m - fmaxf(MID(-2, 0), MID(2, 0)), p2 = m - fmaxf(MID(0, -2), MID(0, 2)), p3 = m - fmaxf(MID(-2, -2), MID(2, 2)), p4 = m - fmaxf(MID(-2, 2), MID(2, -2));
        float proud = fmaxf(fmaxf(p1, p2), fmaxf(p3, p4));
        if (isnan(gx) || isnan(gz) || isnan(proud)) continue;
        *o += rugged(x0 + (float)i * cell * 0.5f, z0 + (float)j * cell * 0.5f, *o, gx, gz, proud, loose);
    }
#undef MID
#undef IN
    free(away);
    free(edge);
}

void hm_proc_fine_land(const float *in, const uint8_t *held, int nx, int nz, float x0, float z0, float cell, float deeper, float *out) {
    int fx = nx * 2 - 1, fz = nz * 2 - 1;
    size_t n = (size_t)nx * (size_t)nz;
    /* How free each point is: none within eight metres of what is held, all of it forty off; and by the land's own edge, where the
     * country lies just under it over a band of a hundred metres (`EDGE_BAND` in `slopeLand.ts`), none until past that. */
    float *away = (float *)malloc(n * sizeof(float)), *edge = (float *)malloc(n * sizeof(float));
    if (away && edge) loosened(in, held, nx, nz, cell, away, edge);
    halved(in, nx, nz, out);
#define IN(i, j) in[(size_t)(j) * nx + (i)]
    if (!away || !edge) { free(away); free(edge); return; }
    /* Then the carving, by how the four-metre land falls and stands about each point. */
    float half = cell * 0.5f;
    for (int j = 0; j < fz; j++) for (int i = 0; i < fx; i++) {
        float *o = out + (size_t)j * fx + i;
        if (isnan(*o)) continue;
        int a = i >> 1, b = j >> 1, a1 = a + (i & 1), b1 = b + (j & 1);
        float loose = 0.25f * (away[(size_t)b * nx + a] + away[(size_t)b * nx + a1] + away[(size_t)b1 * nx + a] + away[(size_t)b1 * nx + a1]);
        if (loose <= 0.0f) continue;
        if (a < 2 || b < 2 || a1 > nx - 3 || b1 > nz - 3) continue;
#define MID(q, r) (0.25f * (IN(a + (q), b + (r)) + IN(a1 + (q), b + (r)) + IN(a + (q), b1 + (r)) + IN(a1 + (q), b1 + (r))))
        float w = MID(-1, 0), e = MID(1, 0), s = MID(0, -1), t = MID(0, 1);
        float gx = (e - w) / (2.0f * cell), gz = (t - s) / (2.0f * cell);
        float proud = MID(0, 0) - 0.25f * (MID(-2, 0) + MID(2, 0) + MID(0, -2) + MID(0, 2));
        if (isnan(gx) || isnan(gz) || isnan(proud)) continue;
        *o += carved(x0 + (float)i * half, z0 + (float)j * half, *o, gx, gz, proud, loose);
#undef MID
    }
#undef IN
    /* Last, the snow lying deeper: each hollow filled toward the mean of the land ten metres about it, by no more than `deeper`, so that
     * gullies, ledges and the feet of the crags are drifted over and what stands proud is not. (Added evenly it would change nothing:
     * the land only stood higher.) The mean taken from the four-metre points of what has been carved, along the rows and then down. */
    float *mean = deeper > 0.0f ? (float *)malloc(n * sizeof(float)) : NULL;
    if (mean) {
        for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
            float sum = 0.0f; int c = 0;
            for (int q = i > 2 ? i - 2 : 0; q <= i + 2 && q < nx; q++) { float v = out[(size_t)(j * 2) * fx + q * 2]; if (!isnan(v)) { sum += v; c++; } }
            edge[(size_t)j * nx + i] = c ? sum / (float)c : NAN;
        }
        for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
            float sum = 0.0f; int c = 0;
            for (int q = j > 2 ? j - 2 : 0; q <= j + 2 && q < nz; q++) { float v = edge[(size_t)q * nx + i]; if (!isnan(v)) { sum += v; c++; } }
            mean[(size_t)j * nx + i] = c ? sum / (float)c : NAN;
        }
        for (int j = 0; j < fz; j++) for (int i = 0; i < fx; i++) {
            float *o = out + (size_t)j * fx + i;
            size_t p = (size_t)(j >> 1) * nx + (i >> 1), q = p + (size_t)(i & 1), r = p + (size_t)(j & 1) * nx, s = r + (size_t)(i & 1);
            float loose = 0.25f * (away[p] + away[q] + away[r] + away[s]);
            float under = 0.25f * (mean[p] + mean[q] + mean[r] + mean[s]) - *o;
            if (loose > 0.0f && under > 0.0f) *o += deeper * (1.0f - expf(-under / deeper)) * loose;
        }
        free(mean);
    }
    free(away);
    free(edge);
}
