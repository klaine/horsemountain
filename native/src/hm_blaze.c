#include "hm_blaze.h"

#include <math.h>
#include <string.h>

/* (As `game/slopeBlaze.ts` has it, number for number, but where a comment says otherwise.) */

static float rnd(hm_blaze *b) {
    uint32_t x = b->rng ? b->rng : 0x5EED1E57u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    b->rng = x;
    return (float)(x & 0x00FFFFFFu) / 16777216.0f;
}
static float range(hm_blaze *b, float lo, float hi) { return lo + (hi - lo) * rnd(b); }
static int range_i(hm_blaze *b, int lo, int hi) { return hi <= lo ? lo : lo + (int)(rnd(b) * (float)(hi - lo + 1)); }
static hm_vec3 rnd_v(hm_blaze *b, float x, float y, float z) {
    float a = range(b, -x, x), c = range(b, -y, y), d = range(b, -z, z);
    return hm_v3(a, c, d);
}
static float smooth01(float t) { float u = hm_clampf(t, 0.0f, 1.0f); return u * u * (3.0f - 2.0f * u); }
static hm_vec3 mixv(hm_vec3 a, hm_vec3 b, float t) { return hm_v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }

/* ---------------------------------------------------------------- what is drawn */

/* (One place kept free at the end: a bolt's piece looks at the one after it.) */
static void put(hm_blaze *b, hm_gpu_orb o) { if (*b->orb_n < b->most - 1) b->orbs[(*b->orb_n)++] = o; }

/* A patch laid on the snow at `x`, `z`, `size` across: light, or the dark a fire leaves (`kind`). */
static void shine(hm_blaze *b, const hm_slice *s, float x, float z, float size, int kind, float strong) {
    float h = hm_slice_height(s, x, z), e = fmaxf(0.5f, size * 0.25f);
    hm_vec3 up = hm_v3_norm(hm_v3(hm_slice_height(s, x - e, z) - hm_slice_height(s, x + e, z), 2.0f * e,
                                  hm_slice_height(s, x, z - e) - hm_slice_height(s, x, z + e)));
    if (!isfinite(h) || !isfinite(up.x) || strong < 0.01f) return;
    put(b, (hm_gpu_orb){ x, h + 0.06f, z, size * 0.5f, up.x * strong, up.y * strong, up.z * strong, -700.0f - (float)kind });
}

/* A line through `points`, from `w0` thick to `w1`, `glow0` bright to `glow1` (less than nothing: the wide glow), as far as `up_to` of its way. */
static void draw_line(hm_blaze *b, const hm_vec3 *points, int n, float w0, float w1, float glow0, float glow1, float up_to) {
    int last = n - 1, whole = (int)fminf((float)last, ceilf((float)last * up_to));
    for (int i = 0; i < whole; i++) {
        float t = ((float)i + 0.5f) / (float)last, glow = glow0 + (glow1 - glow0) * t;
        hm_vec3 d = hm_v3_sub(points[i + 1], points[i]);
        put(b, (hm_gpu_orb){ points[i].x, points[i].y, points[i].z, w0 + (w1 - w0) * (float)i / (float)last, d.x, d.y, d.z,
                             (glow < 0.0f ? -30.0f : -20.0f) - fminf(fabsf(glow), 5.0f) });
    }
}

/* ---------------------------------------------------------------- fire */

static hm_lick *free_of(hm_lick *l, int n) { for (int i = 0; i < n; i++) if (!l[i].on) return &l[i]; return NULL; }

void hm_blaze_pour(hm_blaze *b, hm_vec3 from, hm_vec3 dir, hm_vec3 carry, int n, float dt) {
    for (int i = 0; i < n; i++) {
        hm_lick *l = free_of(b->licks, HM_BLAZE_LICKS);
        if (!l) return;
        hm_vec3 v = hm_v3_scale(hm_v3_norm(hm_v3_add(dir, rnd_v(b, 0.03f, 0.03f, 0.03f))), 40.0f * range(b, 0.86f, 1.08f));
        v = hm_v3_add(v, hm_v3_scale(carry, 0.9f));
        float ago = range(b, 0.0f, dt);
        *l = (hm_lick){ true, true, false, false, hm_v3_add(from, hm_v3_scale(v, ago)), v, ago, range(b, 0.6f, 0.98f),
                        range(b, 0.14f, 0.22f), range(b, 14.0f, 24.0f), 0.0f, range_i(b, 0, 199) };
    }
}

static void lick(hm_blaze *b, hm_vec3 p, float size) {
    hm_lick *l = free_of(b->licks, HM_BLAZE_LICKS);
    if (!l) return;
    hm_vec3 v = hm_v3(range(b, -0.5f, 0.5f), range(b, 1.4f, 3.4f), range(b, -0.5f, 0.5f));
    *l = (hm_lick){ true, false, true, false, p, v, 0.0f, range(b, 0.42f, 0.9f), size, 0.9f, 0.0f, range_i(b, 0, 199) };
}

static void puff(hm_blaze *b, hm_vec3 p, float size) {
    hm_lick *l = free_of(b->soot, HM_BLAZE_SOOT);
    if (!l) return;
    hm_vec3 v = hm_v3(range(b, -0.7f, 0.7f), range(b, 1.6f, 3.4f), range(b, -0.7f, 0.7f));
    *l = (hm_lick){ true, false, false, false, p, v, 0.0f, range(b, 1.4f, 2.8f), size, 1.5f, range(b, -0.5f, 0.5f), range_i(b, 0, 199) };
}

void hm_blaze_burn(hm_blaze *b, hm_vec3 at, int n) {
    for (int i = 0; i < n; i++) lick(b, hm_v3_add(at, rnd_v(b, 0.45f, 0.54f, 0.45f)), range(b, 0.5f, 1.0f));
}

void hm_blaze_scorch(hm_blaze *b, hm_vec3 at, float r, float life) {
    if (b->burnt_n >= HM_BLAZE_BURNT) { memmove(b->burnt, b->burnt + 1, (HM_BLAZE_BURNT - 1) * sizeof(b->burnt[0])); b->burnt_n--; }
    b->burnt[b->burnt_n++] = (hm_burnt){ at, r * range(b, 2.6f, 3.4f), 0.0f, life + 9.0f };
}

static float flicker(const hm_blaze *b) { return 0.86f + 0.09f * sinf(b->clock * 31.0f) + 0.05f * sinf(b->clock * 53.0f + 1.0f); }

void hm_blaze_pool(hm_blaze *b, const hm_slice *s, hm_vec3 at, float r, float strong, float dt) {
    if (b->orbs) shine(b, s, at.x, at.z, 3.2f + r * 2.5f, 0, 0.5f * strong * flicker(b));
    if (rnd(b) > dt * 15.0f * strong) return;
    float a = range(b, 0.0f, 6.28f), d = sqrtf(rnd(b)) * r;
    lick(b, hm_v3(at.x + cosf(a) * d, at.y + 0.22f, at.z + sinf(a) * d), range(b, 0.6f, 1.05f) * (0.45f + 0.55f * strong));
    if (rnd(b) < 0.13f) puff(b, hm_v3(at.x, at.y + 1.5f, at.z), 0.8f);
}

static void step_fire(hm_blaze *b, const hm_slice *s, float dt) {
    for (int i = 0; i < b->burnt_n; i++) {
        hm_burnt *q = &b->burnt[i];
        q->age += dt;
        if (q->age >= q->life) { memmove(q, q + 1, (size_t)(b->burnt_n - i - 1) * sizeof(*q)); b->burnt_n--; i--; continue; }
        shine(b, s, q->p.x, q->p.z, q->r, 2, 0.5f * smooth01(q->age / 0.8f) * smooth01((q->life - q->age) / 6.0f));
    }
    /* The jet's light on the snow, from the middle of each part of it, the higher it is the wider and the fainter. */
    struct { float x, z, high; int n; } bins[7];
    memset(bins, 0, sizeof(bins));
    for (int i = 0; i < HM_BLAZE_LICKS; i++) {
        hm_lick *l = &b->licks[i];
        if (!l->on) continue;
        l->age += dt;
        if (l->age >= l->life) { l->on = false; if (rnd(b) < (l->jet ? 0.16f : 0.07f)) puff(b, l->p, 1.1f); continue; }
        float k = l->age / l->life, toss = 13.0f * k * dt, drag = expf(-(l->jet ? 0.7f + 2.6f * k : 1.8f) * dt);
        l->v = hm_v3_scale(hm_v3_add(l->v, rnd_v(b, toss, toss, toss)), drag);
        l->v.y += (l->jet && !l->down ? -5.5f * (1.0f - k) * (1.0f - k) + 9.0f * k : 4.2f) * dt;
        l->p = hm_v3_add(l->p, hm_v3_scale(l->v, dt));
        float snow = hm_slice_height(s, l->p.x, l->p.z);
        if (l->p.y < snow + 0.15f) {
            l->p.y = snow + 0.15f;
            if (!l->down) {
                l->down = true;
                float a = range(b, -0.8f, 0.8f), cs = cosf(a), sn = sinf(a), x = l->v.x, z = l->v.z;
                l->v = hm_v3((x * cs - z * sn) * 0.6f, fabsf(l->v.y) * 0.2f + 1.2f, (x * sn + z * cs) * 0.6f);
            } else l->v.y = fmaxf(l->v.y, 0.0f);
        }
        if (l->jet) {
            int q = (int)(k * 7.0f); if (q > 6) q = 6;
            bins[q].x += l->p.x; bins[q].z += l->p.z; bins[q].high += l->p.y - snow; bins[q].n++;
        }
    }
    float f = flicker(b);
    for (int q = 0; q < 7; q++) if (bins[q].n) {
        float n = (float)bins[q].n, high = fmaxf(0.0f, bins[q].high / n);
        shine(b, s, bins[q].x / n, bins[q].z / n, 4.5f + high * 1.6f, 0, fminf(0.5f, n * 0.012f) * f / (1.0f + high * 0.35f));
    }
    /* Smoke under the fire, not over it. */
    for (int i = 0; i < HM_BLAZE_SOOT; i++) {
        hm_lick *l = &b->soot[i];
        if (!l->on) continue;
        l->age += dt;
        if (l->age >= l->life) { l->on = false; continue; }
        float d = expf(-1.2f * dt), k = l->age / l->life;
        l->v = hm_v3(l->v.x * d, fminf(l->v.y + 1.8f * dt, 4.8f), l->v.z * d);
        l->p = hm_v3_add(l->p, hm_v3_scale(l->v, dt));
        put(b, (hm_gpu_orb){ l->p.x, l->p.y, l->p.z, 0.5f * l->size * (1.0f + l->grow * sqrtf(k)),
                             0.62f * smooth01(l->age / 0.25f) * powf(1.0f - k, 1.1f), 0.0f, l->roll + l->age * 0.4f * (l->roll < 0.0f ? -1.0f : 1.0f),
                             -400.0f - (float)l->seed - fminf(k, 0.998f) });
    }
    for (int i = 0; i < HM_BLAZE_LICKS; i++) {
        const hm_lick *l = &b->licks[i];
        if (!l->on) continue;
        float k = l->age / l->life, size = 0.5f * l->size * (1.0f + l->grow * (l->jet ? powf(k, 1.25f) : sqrtf(k)));
        put(b, (hm_gpu_orb){ l->p.x, l->p.y, l->p.z, l->jet ? -size : size, l->v.x, l->v.y, l->v.z, -100.0f - (float)l->seed - fminf(k, 0.998f) });
    }
}

/* ---------------------------------------------------------------- lightning */

/* When a bolt strikes, in seconds: its leader feeling its way out, faint; the stroke, down the way it found; and that struck again, twice. */
static const float STROKES[3] = { 0.05f, 0.135f, 0.215f }, STRONG[3] = { 1.25f, 0.95f, 0.75f };
#define LEADER 0.05f

static float bright(float age, float life) {
    if (age < LEADER) return 0.45f;
    float k = 0.0f;
    for (int i = 0; i < 3; i++) if (age >= STROKES[i]) k = STRONG[i] * expf(-(age - STROKES[i]) * 13.0f) + 0.12f;
    return k * smooth01((life - age) / 0.1f);
}

/* Out from `on`, square to it, `by` metres, whichever way. */
static hm_vec3 aside(hm_blaze *b, hm_vec3 on, float by) {
    hm_vec3 a = hm_v3_norm(hm_v3_cross(on, fabsf(on.y) > 0.9f ? hm_v3(1.0f, 0.0f, 0.0f) : hm_v3(0.0f, 1.0f, 0.0f))), c = hm_v3_norm(hm_v3_cross(on, a));
    float turn = range(b, 0.0f, 6.2831853f);
    return hm_v3_scale(hm_v3_add(hm_v3_scale(a, cosf(turn)), hm_v3_scale(c, sinf(turn))), by);
}

/* A crooked line from `a` to `z`: its middle put aside by up to `wild` metres, then each half's by a little over half as much, until its
 * pieces are about `fine` metres long, or `out` (of `room`) is full. Gives back how many points. */
static int crook(hm_blaze *b, hm_vec3 a, hm_vec3 z, float wild, float fine, hm_vec3 *out, int room) {
    hm_vec3 on = hm_v3_sub(z, a);
    float len = hm_v3_len(on);
    out[0] = a; out[1] = z;
    if (len < 1e-4f) return 2;
    on = hm_v3_scale(on, 1.0f / len);
    int times = (int)lroundf(log2f(len / fine)), n = 2;
    times = times < 2 ? 2 : (times > 5 ? 5 : times);
    for (int i = 0; i < times && 2 * n - 1 <= room; i++, wild *= 0.6f) {
        for (int k = n - 1; k > 0; k--) {
            out[2 * k] = out[k];
            out[2 * k - 1] = hm_v3_add(mixv(out[k - 1], out[k], 0.5f), aside(b, on, wild * range(b, 0.45f, 1.0f)));
        }
        n = 2 * n - 1;
    }
    return n;
}

static void fork_off(hm_blaze *b, hm_bolt *q, hm_vec3 p, hm_vec3 on, float len, int from) {
    if (q->forks >= HM_BOLT_FORKS) return;
    hm_vec3 way = hm_v3_norm(hm_v3_add(hm_v3_scale(on, 0.85f), aside(b, on, range(b, 0.45f, 0.9f)))), line[HM_FORK_POINTS];
    int n = crook(b, p, hm_v3_add(p, hm_v3_scale(way, len)), len * 0.1f, 0.45f, line, HM_FORK_POINTS);
    hm_fork *f = &q->fork[q->forks++];
    f->from = from; f->n = n; f->thick = 0.5f;
    for (int i = 0; i < n; i++) f->points[i] = hm_v3_sub(line[i], p);
    if (len < 1.6f) return;
    for (int k = range_i(b, 1, 2); k > 0 && q->forks < HM_BOLT_FORKS; k--) {
        hm_vec3 o = line[range_i(b, 1, n - 2)];
        hm_fork *g = &q->fork[q->forks++];
        g->from = from; g->thick = 0.275f;
        g->n = crook(b, o, hm_v3_add(hm_v3_add(o, hm_v3_scale(way, len * 0.4f)), aside(b, way, len * 0.22f)), len * 0.05f, 0.4f, g->points, HM_FORK_POINTS);
        for (int i = 0; i < g->n; i++) g->points[i] = hm_v3_sub(g->points[i], p);
    }
}

static hm_arc *new_arc(hm_blaze *b) { for (int i = 0; i < HM_BLAZE_ARCS; i++) if (!b->arcs[i].on) return &b->arcs[i]; return NULL; }

/* Arcs out along the snow from under `at`, if the snow is near below it. */
static void creep(hm_blaze *b, const hm_slice *s, hm_vec3 at) {
    float h = hm_slice_height(s, at.x, at.z);
    if (!(at.y - h < 3.2f)) return;
    float a = range(b, 0.0f, 6.28f);
    for (int i = range_i(b, 4, 6); i > 0; i--) {
        hm_arc *c = new_arc(b);
        if (!c) return;
        a += range(b, 0.8f, 1.6f);
        float len = range(b, 1.1f, 2.8f);
        hm_vec3 foot = hm_v3(at.x, h, at.z);
        c->n = crook(b, foot, hm_v3(foot.x + cosf(a) * len, h, foot.z + sinf(a) * len), len * 0.16f, 0.3f, c->points, HM_ARC_POINTS);
        for (int k = 0; k < c->n; k++) c->points[k].y = hm_slice_height(s, c->points[k].x, c->points[k].z) + 0.06f;
        c->on = true; c->at = (hm_blaze_place){ hm_v3(0.0f, 0.0f, 0.0f), HM_BLAZE_STAYS };
        c->age = -LEADER - range(b, 0.0f, 0.1f); c->life = range(b, 0.14f, 0.3f); c->thick = 0.011f; c->glow = 1.0f;
    }
}

static void flare(hm_blaze *b, hm_blaze_place at, float age, float life, float size, bool snow) {
    for (int i = 0; i < HM_BLAZE_FLARES; i++) if (!b->flares[i].on) { b->flares[i] = (hm_flare){ true, snow, at, age, life, size, range_i(b, 0, 180) }; return; }
}

void hm_blaze_strike(hm_blaze *b, const hm_slice *s, const hm_blaze_place *at, int n, float life, float thick) {
    if (n < 2) return;
    if (n > HM_BOLT_PLACES) n = HM_BOLT_PLACES;
    hm_bolt *q = &b->bolts[0];
    for (int i = 0; i < HM_BLAZE_BOLTS; i++) {
        if (!b->bolts[i].on) { q = &b->bolts[i]; break; }
        if (b->bolts[i].age > q->age) q = &b->bolts[i];
    }
    memset(q, 0, sizeof(*q));
    q->on = true; q->places = n; q->life = life; q->thick = thick;
    memcpy(q->at, at, (size_t)n * sizeof(*at));
    hm_vec3 points[HM_BOLT_BENDS], hop[33];
    points[0] = at[0].p; q->line[0] = (hm_bend){ 0, 0.0f, hm_v3(0.0f, 0.0f, 0.0f) }; q->bends = 1;
    float whole = 0.0f;
    for (int i = 1; i < n; i++) {
        hm_vec3 a = at[i - 1].p, z = at[i].p;
        float len = hm_v3_len(hm_v3_sub(z, a));
        int m = crook(b, a, z, fminf(1.9f, len * 0.085f), 0.42f, hop, 33);
        for (int k = 1; k < m; k++) {
            float t = (float)k / (float)(m - 1);
            /* (Bent less for the first few metres: seen along its length from behind the gun, a bend by the eye was a knot across half the picture.) */
            hm_vec3 off = hm_v3_scale(hm_v3_sub(hop[k], mixv(a, z, t)), i == 1 ? smooth01(0.15f + t * len / 7.0f) : 1.0f);
            points[q->bends] = hm_v3_add(mixv(a, z, t), off);
            q->line[q->bends++] = (hm_bend){ i - 1, t, off };
        }
        whole += len;
    }
    /* Forks, onward and out: some one to each three metres and a half of it, never by the gun itself. */
    for (int left = (int)fminf(9.0f, roundf(whole / 3.5f)); left > 0; left--) {
        int lo = (int)((float)q->bends * 0.12f), from = range_i(b, lo < 2 ? 2 : lo, q->bends - 2);
        if (from < 1 || from >= q->bends - 1) continue;
        fork_off(b, q, points[from], hm_v3_norm(hm_v3_sub(points[from + 1], points[from - 1])), fminf(5.5f, whole * 0.3f) * range(b, 0.35f, 1.0f), from);
    }
    for (int i = 1; i < n; i++) { flare(b, at[i], -LEADER, life * 0.9f, 2.6f * sqrtf(thick), true); creep(b, s, at[i].p); }
    flare(b, at[0], 0.0f, life * 0.7f, 1.1f * sqrtf(thick), false);
}

void hm_blaze_crackle(hm_blaze *b, hm_blaze_place at, float r, float life) {
    for (int i = 0; i < HM_BLAZE_CRACKLES; i++) if (!b->crackles[i].on) { b->crackles[i] = (hm_crackle){ true, at, r, 0.0f, life, 0.0f }; return; }
}

static void step_lightning(hm_blaze *b, const hm_slice *s, float dt, hm_vec3 mouth, hm_blaze_foe_at foe_at, const void *ctx) {
    /* What goes with the gun, or with a foe, gone with it; a foe that is gone, or somewhere else at once, let go of. */
#define FOLLOW(pl) do { hm_vec3 f_; \
        if ((pl).with == HM_BLAZE_MOUTH) (pl).p = mouth; \
        else if ((pl).with >= 0) { if (foe_at && foe_at(ctx, (pl).with, &f_) && hm_v3_len(hm_v3_sub(f_, (pl).p)) < 2.0f) (pl).p = f_; else (pl).with = HM_BLAZE_STAYS; } } while (0)
    for (int i = 0; i < HM_BLAZE_FLARES; i++) {
        hm_flare *f = &b->flares[i];
        if (!f->on) continue;
        f->age += dt;
        if (f->age >= f->life) { f->on = false; continue; }
        FOLLOW(f->at);
        if (f->age < 0.0f) continue;
        float k = bright(f->age + LEADER, f->life + LEADER);
        if (f->snow && f->at.p.y - hm_slice_height(s, f->at.p.x, f->at.p.z) < 4.0f) shine(b, s, f->at.p.x, f->at.p.z, f->size * 3.2f, 1, k);
        put(b, (hm_gpu_orb){ f->at.p.x, f->at.p.y, f->at.p.z, 0.5f * f->size * (0.75f + 0.35f * k), fminf(1.0f, k), 0.0f, 0.0f, -800.0f - (float)f->seed - floorf(f->age / 0.08f) });
    }
    for (int i = 0; i < HM_BLAZE_BOLTS; i++) {
        hm_bolt *q = &b->bolts[i];
        if (!q->on) continue;
        q->age += dt;
        if (q->age >= q->life) { q->on = false; continue; }
        for (int k = 0; k < q->places; k++) FOLLOW(q->at[k]);
        int strokes = 0;
        for (int k = 0; k < 3; k++) strokes += q->age >= STROKES[k];
        /* Struck again: the same way, its small bends shaken; and drifting apart, slowly, as hot air does. */
        bool again = strokes > q->strokes && strokes > 1;
        q->strokes = strokes;
        hm_vec3 points[HM_BOLT_BENDS], wide[HM_BOLT_BENDS / 4 + 2];
        int wides = 0;
        for (int k = 0; k < q->bends; k++) {
            hm_bend *e = &q->line[k];
            if (again && e->t > 0.0f && e->t < 1.0f) e->off = hm_v3_add(e->off, rnd_v(b, 0.11f, 0.11f, 0.11f));
            e->off = hm_v3_scale(e->off, 1.0f + 0.5f * dt);
            points[k] = hm_v3_add(mixv(q->at[e->hop].p, q->at[e->hop + 1].p, e->t), e->off);
            points[k].y = fmaxf(points[k].y, hm_slice_height(s, points[k].x, points[k].z) + 0.1f);
            if (k % 4 == 0 || k == q->bends - 1) wide[wides++] = points[k];
        }
        float k = bright(q->age, q->life), up_to = fminf(1.0f, q->age / LEADER), w = (0.017f + 0.02f * k) * q->thick;
        if (up_to >= 1.0f) draw_line(b, wide, wides, 0.085f * q->thick, 0.085f * q->thick, -0.8f * k, -0.8f * k, 1.0f);
        draw_line(b, points, q->bends, w, w * 0.8f, k, k, up_to);
        float forks = k * (q->strokes > 1 ? 0.35f : 0.85f);
        if (forks > 0.05f) for (int j = 0; j < q->forks; j++) {
            const hm_fork *f = &q->fork[j];
            if ((float)f->from / (float)q->bends >= up_to) continue;
            hm_vec3 line[HM_FORK_POINTS];
            for (int m = 0; m < f->n; m++) { line[m] = hm_v3_add(f->points[m], points[f->from]); line[m].y = fmaxf(line[m].y, hm_slice_height(s, line[m].x, line[m].z) + 0.1f); }
            draw_line(b, line, f->n, w * f->thick, 0.003f, forks, forks * 0.25f, 1.0f);
        }
    }
    for (int i = 0; i < HM_BLAZE_CRACKLES; i++) {
        hm_crackle *c = &b->crackles[i];
        if (!c->on) continue;
        c->age += dt;
        if (c->age >= c->life) { c->on = false; continue; }
        FOLLOW(c->at);
        float left = 1.0f - c->age / c->life;
        for (c->due -= dt; c->due <= 0.0f; c->due += 0.012f + 0.05f * (1.0f - left)) {
            hm_arc *a = new_arc(b);
            if (!a) break;
            hm_vec3 from = hm_v3_norm(rnd_v(b, 1.0f, 1.0f, 1.0f)), to = hm_v3_norm(hm_v3_add(from, aside(b, from, range(b, 0.7f, 1.5f))));
            a->n = crook(b, from, to, 0.22f, 0.25f, a->points, HM_ARC_POINTS);
            for (int k = 0; k < a->n; k++) {
                float far = c->r * (0.92f + 0.3f * fmaxf(0.0f, hm_v3_len(a->points[k]) - 0.8f));
                hm_vec3 p = hm_v3_norm(a->points[k]);
                a->points[k] = hm_v3(p.x * far * 0.85f, p.y * far * 1.25f, p.z * far * 0.85f);
            }
            a->on = true; a->at = c->at; a->age = 0.0f; a->life = range(b, 0.05f, 0.13f); a->thick = 0.006f + 0.008f * fminf(1.0f, c->r); a->glow = 0.4f + 0.6f * left;
        }
    }
    for (int i = 0; i < HM_BLAZE_ARCS; i++) {
        hm_arc *a = &b->arcs[i];
        if (!a->on) continue;
        a->age += dt;
        if (a->age >= a->life) { a->on = false; continue; }
        FOLLOW(a->at);
        if (a->age <= 0.0f) continue;
        hm_vec3 line[HM_ARC_POINTS];
        for (int k = 0; k < a->n; k++) line[k] = hm_v3_add(a->points[k], a->at.p);
        float spent = a->age / a->life, glow = a->glow * (1.0f - spent * spent) * range(b, 0.65f, 1.1f);
        draw_line(b, line, a->n, a->thick, a->thick * 0.35f, glow, glow * 0.3f, fminf(1.0f, a->age / 0.04f));
    }
#undef FOLLOW
}

void hm_blaze_step(hm_blaze *b, const hm_slice *s, float dt, hm_vec3 mouth, hm_blaze_foe_at foe_at, const void *ctx,
                   hm_gpu_orb *orbs, int *orb_n, int most) {
    b->orbs = orbs; b->orb_n = orb_n; b->most = most;
    b->clock += dt;
    step_fire(b, s, dt);
    step_lightning(b, s, dt, mouth, foe_at, ctx);
}
