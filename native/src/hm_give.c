/* Trees that give way (`game/slopeGive.ts`): thin ones skied through, pushed over and left swinging, and a stout one's boughs brushed by.
 * Its numbers are that file's: change them together. What is drawn of it is `giveWay` in the shaders. */
#include "hm_give.h"
#include <math.h>
#include <string.h>

static const float LEAST = 0.012f, MOST = 0.22f, BOUGHS = 0.04f, LEANS[2] = { 1.25f, 0.7f }, PUSH = 0.6f, SWINGS[2] = { 2.3f, 1.3f }, DIES = 0.15f;

float hm_give_core(float tall) { return tall < HM_GIVE_UNDER ? 0.0f : hm_clampf(0.048f * tall, 0.28f, 0.75f); }
static float share(float stout) { return hm_clampf((stout - 1.5f) / (HM_GIVE_UNDER - 1.5f), 0.0f, 1.0f); }

float hm_give_brushed(const hm_giving *g, float x, float y, float z, float body, float gone) {
    float left = 1.0f;
    for (int i = 0; i < g->met_n; i++) {
        const hm_give_tree *t = &g->met[i];
        float off = hypotf(t->x - x, t->z - z), r = t->r + body;
        if (off >= r || y - t->y > t->tall) continue;
        float all = t->core > 0.0f ? BOUGHS : hm_lerpf(LEAST, MOST, powf(share(t->tall), 1.6f));
        left *= 1.0f - fminf(0.5f, all * gone * fminf(1.0f, 1.6f * (1.0f - off / r) + 0.2f) / (2.0f * r));
    }
    return left;
}

int hm_give_step(hm_giving *g, float dt, bool there, float x, float y, float z, float body, hm_give_tree *fresh, hm_vec3 *going) {
    int n_fresh = 0;
    float vx = 0.0f, vz = 0.0f;
    if (there && g->was && dt > 0.0f) { vx = (x - g->px) / dt; vz = (z - g->pz) / dt; }
    /* (Put somewhere else, not ridden there.) */
    if (hypotf(vx, vz) > 90.0f) { vx = 0.0f; vz = 0.0f; }
    if (dt > 0.0f || !there) { g->was = there; g->px = x; g->py = y; g->pz = z; }
    if (going) *going = hm_v3(vx, 0.0f, vz);
    float speed = hypotf(vx, vz);
    for (int i = 0; i < g->n; i++) g->bent[i].held = false;
    if (speed > 0.4f) {
        float gx = vx / speed, gz = vz / speed;
        for (int i = 0; i < g->met_n; i++) {
            const hm_give_tree *t = &g->met[i];
            float dx = t->x - x, dz = t->z - z, on = dx * gx + dz * gz, side = dx * -gz + dz * gx, reach = t->r + body;
            bool whole = t->core <= 0.0f;
            /* (Pushed from as it is come to until it is skied off, a tall one's top trailing after it.) */
            if (fabsf(side) > reach || on > reach || on < -reach - (whole ? 0.3f * t->tall : 0.0f)) continue;
            if (y - t->y > (whole ? 0.8f : 1.0f) * t->tall || y - t->y < -3.0f) continue;
            hm_give_bent *b = NULL;
            for (int k = 0; k < g->n; k++) if (g->bent[k].t.x == t->x && g->bent[k].t.z == t->z) b = &g->bent[k];
            if (!b) {
                if (on < -reach) continue;
                /* (Where there are as many as can be, in place of the one that is bent least.) */
                int at = g->n;
                if (g->n >= HM_GIVING) {
                    float least = 1e9f;
                    for (int k = 0; k < g->n; k++) { float m = fabsf(g->bent[k].x) + fabsf(g->bent[k].z) + (g->bent[k].held ? 9.0f : 0.0f); if (m < least) { least = m; at = k; } }
                } else g->n++;
                b = &g->bent[at];
                *b = (hm_give_bent){ .t = *t, .at = hm_v3(t->x, t->y + 1.1f, t->z) };
                if (fresh && n_fresh < HM_GIVING) fresh[n_fresh++] = *t;
            }
            b->held = true;
            float close = hm_clampf((reach - fabsf(side)) / (0.6f * reach), 0.0f, 1.0f), fast = fminf(1.0f, 0.35f + speed / 8.0f), k = share(t->tall);
            float hard = (whole ? hm_lerpf(LEANS[0], LEANS[1], k) : PUSH) * close * fast;
            /* (On before the skier, and out to whichever side it is of it.) */
            float out = hm_clampf(side / (0.5f * reach), -1.0f, 1.0f) * 0.8f, wx = gx - gz * out, wz = gz + gx * out, l = hypotf(wx, wz), ease = 1.0f - expf(-(10.0f + 1.2f * speed) * dt), ox = b->x, oz = b->z;
            b->x += (wx / l * hard - b->x) * ease; b->z += (wz / l * hard - b->z) * ease;
            if (dt > 0.0f) { b->vx = hm_clampf((b->x - ox) / dt, -3.0f, 3.0f); b->vz = hm_clampf((b->z - oz) / dt, -3.0f, 3.0f); }
            if (!whole) b->at = hm_v3(t->x - dx * 0.85f, y + 1.1f, t->z - dz * 0.85f);
        }
    }
    for (int i = g->n - 1; i >= 0; i--) {
        hm_give_bent *b = &g->bent[i];
        if (b->held) continue;
        float w = 6.2831853f * (b->t.core > 0.0f ? 2.4f : hm_lerpf(SWINGS[0], SWINGS[1], share(b->t.tall)));
        int n = (int)ceilf(dt * 120.0f); if (n < 1) n = 1;
        float h = dt / (float)n;
        for (int k = 0; k < n; k++) {
            b->vx += (-w * w * b->x - 2.0f * DIES * w * b->vx) * h; b->vz += (-w * w * b->z - 2.0f * DIES * w * b->vz) * h;
            b->x += b->vx * h; b->z += b->vz * h;
        }
        if (hypotf(b->x, b->z) < 0.004f && hypotf(b->vx, b->vz) < 0.05f) { memmove(b, b + 1, (size_t)(g->n - i - 1) * sizeof(*b)); g->n--; }
    }
    memset(g->a, 0, sizeof(g->a)); memset(g->b, 0, sizeof(g->b));
    for (int i = 0; i < g->n; i++) {
        const hm_give_bent *b = &g->bent[i];
        if (b->t.core > 0.0f) { g->a[i] = (hm_vec4){ b->at.x, b->at.y, b->at.z, -1.1f }; g->b[i] = (hm_vec4){ b->x, b->z, b->t.x, b->t.z }; }
        else { g->a[i] = (hm_vec4){ b->t.x, b->t.y, b->t.z, 0.32f * b->t.tall + 0.35f }; g->b[i] = (hm_vec4){ b->x, b->z, b->t.tall, 0.0f }; }
    }
    return n_fresh;
}
