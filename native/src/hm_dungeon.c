#include "hm_dungeon.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static inline uint32_t drng_next(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static inline float drng_f(uint32_t *s) {
    return (float)(drng_next(s) & 0x00FFFFFFu) / 16777216.0f;
}

static float cave_site_eval(const hm_slice *slice, float mx, float mz, float ax, float az,
                            float *out_y0, float *out_cx, float *out_cz, float *out_hole_to) {
    /* Exact `trySite` natural cliffside bank scorer (`game/slopeDungeon.ts` L260-305):
     * prefers a flat camp pad `7.0 m` in front of the mouth AND a steep natural rock cliff rising
     * rapidly over the cave tunnel roof behind `t = 0`! */
    float cx = mx - ax * 7.0f, cz = mz - az * 7.0f;
    float hs[121];
    int hn = 0;
    for (float u = -7.5f; u <= 7.5f; u += 1.875f) {
        for (float v = -7.5f; v <= 7.5f; v += 1.875f) {
            if (u * u + v * v > 7.5f * 7.5f) continue;
            float gx = cx + u, gz = cz + v;
            float s_h = hm_grid_sample(&slice->snow, gx, gz);
            if (isnan(s_h)) return -1e9f;
            if (hn < 121) hs[hn++] = s_h;
        }
    }
    if (hn < 9) return -1e9f;
    /* Insertion sort for exact median camp height `y0` */
    for (int i = 1; i < hn; i++) {
        float key = hs[i];
        int j = i - 1;
        while (j >= 0 && hs[j] > key) { hs[j + 1] = hs[j]; j--; }
        hs[j + 1] = key;
    }
    float y0 = hs[hn / 2];
    float sum = 0.0f;
    for (int i = 0; i < hn; i++) sum += fabsf(hs[i] - y0);
    float levelling = sum / (float)hn;

    /* Check where hillside rises cleanly above tunnel roof (`tall=4.4 + rough=0.7 + cover=0.8 = 5.9 m`) */
    float lx = az, lz = -ax;
    const float hole_half = 3.7f;
    float hole_to = 18.0f;
    for (float t = 18.0f; t >= 4.0f; t -= 0.5f) {
        float floor_t = y0 - fmaxf(0.0f, t - 2.5f) * 0.25f;
        float roof = floor_t + 5.9f;
        bool ok = true;
        static const float lats[5] = { -4.7f, -1.85f, 0.0f, 1.85f, 4.7f };
        for (int li = 0; li < 5; li++) {
            float px = mx + ax * t + lx * lats[li];
            float pz = mz + az * t + lz * lats[li];
            float sh = hm_grid_sample(&slice->snow, px, pz);
            if (isnan(sh) || sh < roof) { ok = false; break; }
        }
        if (!ok) break;
        hole_to = t;
    }
    if (hole_to > 15.5f) return -1e9f;
    float h_back = hm_slice_height(slice, mx + ax * (hole_to + 3.0f), mz + az * (hole_to + 3.0f));
    float cliff_rise = fmaxf(0.0f, h_back - y0);
    (void)hole_half;

    *out_y0 = y0;
    *out_cx = cx;
    *out_cz = cz;
    *out_hole_to = hole_to;
    /* Favor steep dramatic cliffs (short `hole_to` + tall cliff face) with flat camp ground */
    return -3.0f * levelling - 0.85f * hole_to + 0.12f * fminf(cliff_rise, 25.0f);
}

void hm_dungeon_init(hm_dungeon *d, const hm_slice *slice) {
    memset(d, 0, sizeof(*d));
    d->mouth_count = slice->run_count < 16 ? slice->run_count : 16;

    static const float turns_deg[5] = { -40.0f, -20.0f, 0.0f, 20.0f, 40.0f };
    for (int ri = 0; ri < d->mouth_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        float best_score = -1e9f;
        hm_vec3 best_mouth = hm_v3(0, 0, 0), best_camp = hm_v3(0, 0, 0);
        float best_yaw = 0.0f;

        int k_from = (int)((float)r->count * 0.40f);
        int k_to   = (int)((float)r->count * 0.60f);
        if (k_from < 4) k_from = 4;
        if (k_to >= r->count - 2) k_to = r->count - 2;

        for (int k = k_from; k <= k_to; k += 2) {
            hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            if (seg < 1e-4f) continue;
            float tx = dx / seg, tz = dz / seg;
            float frac = (float)k / (float)r->count;

            for (int side = -1; side <= 1; side += 2) {
                /* Lateral vector pointing OUTWARD from piste centerline into that side's bank:
                 * left (+1) = (+tz, -tx), right (-1) = (-tz, +tx). */
                float edge = (side > 0) ? r->piste[k].y : r->piste[k].x;
                float lat_out = edge + (float)side * 2.5f;
                float mx = p0.x + tz * lat_out;
                float mz = p0.y - tx * lat_out;
                float lx = tz * (float)side, lz = -tx * (float)side;

                for (int ti = 0; ti < 5; ti++) {
                    float a = turns_deg[ti] * (3.14159265f / 180.0f);
                    float ax = lx * cosf(a) + tx * sinf(a);
                    float az = lz * cosf(a) + tz * sinf(a);
                    float y0, cx, cz, hole_to;
                    float sc = cave_site_eval(slice, mx, mz, ax, az, &y0, &cx, &cz, &hole_to);
                    if (sc < -1e8f) continue;
                    sc -= 25.0f * fabsf(frac - 0.5f) + 0.02f * fabsf(turns_deg[ti]);
                    if (sc > best_score) {
                        best_score = sc;
                        best_mouth = hm_v3(mx, y0, mz);
                        best_camp  = hm_v3(cx, y0, cz);
                        /* `cave_world(o, sy, cy, lat, y, -t)` sends inward (+t) along (-sy, -cy), so yaw = atan2(-ax, -az). */
                        best_yaw   = atan2f(-ax, -az);
                    }
                }
            }
        }

        if (best_score > -1e8f) {
            d->mouth_pos[ri] = best_mouth;
            d->mouth_yaw[ri] = best_yaw;
            d->camp_pos[ri]  = best_camp;
        } else {
            int k = r->count / 2;
            if (k < 4) k = 4;
            if (k >= r->count - 2) k = r->count - 2;
            hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
            float dx = p1.x - p0.x, dz = p1.y - p0.y;
            float seg = sqrtf(dx * dx + dz * dz);
            float tx = seg > 1e-4f ? dx / seg : 0.0f;
            float tz = seg > 1e-4f ? dz / seg : 1.0f;
            float lx = tz, lz = -tx;
            float w_right = fabsf(r->piste[k].x) + 4.5f;
            float mx = p0.x - lx * w_right;
            float mz = p0.y - lz * w_right;
            d->mouth_pos[ri] = hm_v3(mx, hm_slice_height(slice, mx, mz), mz);
            d->mouth_yaw[ri] = atan2f(lx, lz);
            float cx = mx + lx * 7.0f;
            float cz = mz + lz * 7.0f;
            d->camp_pos[ri]  = hm_v3(cx, hm_slice_height(slice, cx, cz), cz);
        }
    }
    d->iso_yaw = 0.78539816f; /* 45 deg diagonal isometric lattice view (`isoYaw()` in `slope.ts`) */
}

bool hm_dungeon_near_mouth(const hm_dungeon *d, int run_idx, hm_vec3 pos) {
    if (run_idx < 0 || run_idx >= d->mouth_count) return false;
    hm_vec3 m = d->mouth_pos[run_idx];
    float dx = pos.x - m.x, dz = pos.z - m.z;
    return (dx * dx + dz * dz) < 5.5f * 5.5f;
}

bool hm_dungeon_in_camp(const hm_dungeon *d, int run_idx, hm_vec3 pos, float extra_r) {
    if (run_idx < 0 || run_idx >= d->mouth_count) return false;
    hm_vec3 c = d->camp_pos[run_idx];
    float dx = pos.x - c.x, dz = pos.z - c.z;
    float r = 7.5f + extra_r;
    return (dx * dx + dz * dz) < r * r;
}

void hm_dungeon_enter(hm_dungeon *d, int run_idx, hm_score_sys *sc, bool daily, bool is_crypt, bool is_deeps) {
    d->from_run = run_idx;
    d->is_crypt = is_crypt;
    d->daily_mode = daily;
    d->mesh_dirty = true;
    d->prompt[0] = '\0';
    d->shake = 0.0f;
    d->move_speed = 0.0f;
    d->dodge_left = 0.0f;
    d->dodge_safe = 0.0f;
    d->dodge_cool = 0.0f;
    d->has_walk_to = false;
    d->attack_face_timer = 0.0f;
    d->attack_swing_cd = 0.0f;
    d->iso_yaw = 0.78539816f; /* exact PI / 4 isometric diagonal (`isoYaw()` in `slope.ts`) */

    /* Compute deterministic procedural seed (daily UTC date or run-based session seed) */
    time_t now = time(NULL);
    struct tm *gt = gmtime(&now);
    if (daily && gt) {
        d->seed = (uint32_t)((gt->tm_year + 1900) * 10000 + (gt->tm_mon + 1) * 100 + gt->tm_mday) * 2654435761u + (uint32_t)(run_idx * 97 + (is_crypt ? 777 : 0));
        snprintf(d->seed_label, sizeof(d->seed_label), "Daily %04d-%02d-%02d", gt->tm_year + 1900, gt->tm_mon + 1, gt->tm_mday);
    } else {
        d->seed = (uint32_t)(0xD046E01u + (uint32_t)run_idx * 1337u + (is_crypt ? 9999u : 0u) + (uint32_t)(sc->dungeons_cleared * 53));
        snprintf(d->seed_label, sizeof(d->seed_label), "%s #%u", is_crypt ? "Church Crypt" : "Cave", d->seed & 0xFFFFu);
    }
    uint32_t rng = d->seed ? d->seed : 1u;

    if (is_deeps) {
        /* Underground Deeps cavern linking this piste's cave to the next piste! (`slopeDeeps.ts`) */
        d->mode = HM_CAVE_DEEPS;
        d->room_count = 3;
        d->rooms[0] = (hm_droom){ -5.0f, -4.0f,  5.0f,  42.0f, 0.0f, 6.5f, HM_ROOM_CAMP, false };
        d->rooms[1] = (hm_droom){ -7.5f, 42.0f,  7.5f,  92.0f, 0.0f, 8.2f, HM_ROOM_CHASM, false };
        d->rooms[2] = (hm_droom){ -5.5f, 92.0f,  5.5f, 130.0f, 0.0f, 6.5f, HM_ROOM_SHAFT, false };
        d->px = 0.0f; d->py = 0.0f; d->pz = 2.0f; d->pyaw = 0.0f;
        d->guard_count = 3;
        d->guards[0] = (hm_dguard){ true, HM_FOE_DRAUGR, -2.5f, 0, 35.0f, 3.14f, 68.0f, 68.0f, 0, 0, 0 };
        d->guards[1] = (hm_dguard){ true, HM_FOE_ORC,     2.5f, 0, 62.0f, 3.14f, 55.0f, 55.0f, 0, 0, 0 };
        d->guards[2] = (hm_dguard){ true, HM_FOE_DRAUGR,  0.0f, 0, 102.0f, 3.14f, 75.0f, 75.0f, 0, 0, 0 };
        d->boss_alive = false;
        d->captive_present = false;
        d->has_key = true;
        d->door_unlocked = true;
        d->chest_opened = true;
        hm_score_banner(sc, "THE UNDERGROUND DEEPS", "Traverse the 130 m cavern to emerge on the next mountain piste!", 4.5f);
        return;
    }

    /* Procedural Multi-Room Dungeon Plot (`plotDungeon` in `slopeDungeon.ts`) */
    d->mode = HM_CAVE_INSIDE;
    float w1 = 3.8f + drng_f(&rng) * 2.2f;
    float w2 = 7.5f + drng_f(&rng) * 3.5f;
    float w3 = 6.5f + drng_f(&rng) * 3.0f;
    hm_room_tag mid_tag = (drng_f(&rng) < 0.5f) ? HM_ROOM_FLOODED : HM_ROOM_CHASM;
    hm_room_tag hall_tag = (drng_f(&rng) < 0.5f) ? HM_ROOM_SHAFT : HM_ROOM_FLOODED;

    d->room_count = 6;
    d->rooms[0] = (hm_droom){ -6.5f, -4.0f,  6.5f, 18.0f, 0.0f, 6.2f, HM_ROOM_CAMP,    false };
    d->rooms[1] = (hm_droom){ -w1,   18.0f,  w1,   42.0f, 0.0f, 5.4f, HM_ROOM_PUZZLE,  true  }; /* Brazier + Dart Trap hall */
    d->rooms[2] = (hm_droom){ -w2,   42.0f,  w2,   68.0f, 0.0f, 7.8f, mid_tag,         false }; /* Flooded or Chasm Bridge hall */
    /* Side Key & Captive Alcove branching off Room 2 (left or right by seed!) */
    float side = (drng_f(&rng) > 0.5f) ? 1.0f : -1.0f;
    if (side > 0.0f) {
        d->rooms[3] = (hm_droom){ w2 - 1.5f, 48.0f, w2 + 12.5f, 62.0f, 0.0f, 5.2f, HM_ROOM_ALCOVE, false };
        d->key_x = w2 + 8.5f; d->key_z = 52.0f;
        d->captive_x = w2 + 9.0f; d->captive_z = 58.0f;
    } else {
        d->rooms[3] = (hm_droom){ -w2 - 12.5f, 48.0f, -w2 + 1.5f, 62.0f, 0.0f, 5.2f, HM_ROOM_ALCOVE, false };
        d->key_x = -w2 - 8.5f; d->key_z = 52.0f;
        d->captive_x = -w2 - 9.0f; d->captive_z = 58.0f;
    }
    d->rooms[4] = (hm_droom){ -w3,   68.0f,  w3,   86.0f, 0.0f, 8.6f, hall_tag,        false }; /* Sky Shaft antechamber */
    d->rooms[5] = (hm_droom){ -11.0f,86.0f, 11.0f,114.0f, 0.0f, 9.5f, HM_ROOM_TOMB,    false }; /* Great One's Tomb */

    d->hermit_x = -4.2f; d->hermit_z = 9.0f;
    d->brazier_z[0] = 23.0f; d->brazier_z[1] = 30.0f; d->brazier_z[2] = 37.0f;
    d->braziers_lit = 0;
    d->has_key = false;
    d->door_unlocked = false;
    d->locked_door_z = 86.0f;
    d->captive_present = true;
    d->captive_freed = false;
    d->dart_cd = 1.5f;

    d->torch_count = 0;
    for (float z = 4.0f; z <= 108.0f; z += 13.0f) {
        if (d->torch_count + 2 <= HM_DUNGEON_MAX_TORCHES) {
            float hw = (z < 18.0f) ? 5.8f : (z < 42.0f ? w1 - 0.6f : (z < 68.0f ? w2 - 0.8f : (z < 86.0f ? w3 - 0.8f : 10.2f)));
            d->torches[d->torch_count++] = hm_v3(-hw, 3.2f, z);
            d->torches[d->torch_count++] = hm_v3( hw, 3.2f, z);
        }
    }

    /* Seeded enemy pack (mix of Orcs & Frozen Draugr!) */
    d->guard_count = 4;
    d->guards[0] = (hm_dguard){ true, is_crypt ? HM_FOE_DRAUGR : HM_FOE_ORC,    -3.5f, 0, 50.0f, 3.14f, 55.0f, 55.0f, 0, 0, 0 };
    d->guards[1] = (hm_dguard){ true, HM_FOE_DRAUGR,                             3.5f, 0, 58.0f, 3.14f, 70.0f, 70.0f, 0, 0, 0 };
    d->guards[2] = (hm_dguard){ true, (drng_f(&rng) > 0.5f) ? HM_FOE_DRAUGR : HM_FOE_ORC, d->key_x * 0.7f, 0, 55.0f, 3.14f, 58.0f, 58.0f, 0, 0, 0 };
    d->guards[3] = (hm_dguard){ true, HM_FOE_DRAUGR,                             0.0f, 0, 76.0f, 3.14f, 76.0f, 76.0f, 0, 0, 0 };

    d->px = 0.0f; d->py = 0.0f; d->pz = 2.0f; d->pyaw = 0.0f;
    d->boss_alive = true;
    d->boss_x = 0.0f; d->boss_y = 0.0f; d->boss_z = 99.0f; d->boss_yaw = 3.14159f;
    d->boss_max_hp = is_crypt ? 260.0f : 195.0f;
    d->boss_hp = d->boss_max_hp;
    d->boss_hit_flash = 0.0f;
    d->boss_attack_cd = 0.0f;
    d->boss_windup = 0.0f;
    d->chest_opened = false;
    d->chest_x = 0.0f; d->chest_y = 0.0f; d->chest_z = 109.0f;

    char sub[128];
    snprintf(sub, sizeof(sub), "%s · WASD screen-move · Click/Space attack · [C] dodge · Find Tomb Key (%s)",
             d->seed_label, side > 0.0f ? "EAST" : "WEST");
    hm_score_banner(sc, is_crypt ? "THE CHURCH CRYPT" : "UNDER THE MOUNTAIN", sub, 4.8f);
}

static bool point_in_dungeon(const hm_dungeon *d, float x, float z) {
    /* Locked Tomb Gate blocks z >= locked_door_z until unlocked with Key! */
    if (d->mode == HM_CAVE_INSIDE && !d->door_unlocked && z > d->locked_door_z - 0.8f) {
        return false;
    }
    for (int i = 0; i < d->room_count; i++) {
        const hm_droom *r = &d->rooms[i];
        if (x >= r->x0 + 0.7f && x <= r->x1 - 0.7f && z >= r->z0 - 0.1f && z <= r->z1 + 0.1f) {
            /* Chasm room: stay on the 3.4 m central stone bridge (`|x| <= 1.9`) when crossing z in (z0+5 .. z1-5) */
            if (r->tag == HM_ROOM_CHASM && z > r->z0 + 4.5f && z < r->z1 - 4.5f && fabsf(x) > 1.95f) {
                return false;
            }
            return true;
        }
    }
    return false;
}

static inline float d_wrap_angle(float a) {
    const float TWO_PI = 6.2831853f;
    a = fmodf(a + (float)M_PI, TWO_PI);
    if (a < 0.0f) a += TWO_PI;
    return a - (float)M_PI;
}

static bool player_in_flooded_room(const hm_dungeon *d) {
    for (int i = 0; i < d->room_count; i++) {
        const hm_droom *r = &d->rooms[i];
        if (r->tag == HM_ROOM_FLOODED && d->px >= r->x0 && d->px <= r->x1 && d->pz >= r->z0 && d->pz <= r->z1) {
            return true;
        }
    }
    return false;
}

bool hm_dungeon_step(hm_dungeon *d,
                     hm_score_sys *sc,
                     hm_combat *cb,
                     bool left, bool right, bool fwd, bool back,
                     bool walk_slow, bool dodge, bool interact, bool attack,
                     bool has_aim_pt, float aim_x, float aim_z, bool walk_to_aim,
                     float dt,
                     bool *out_boom_snd,
                     bool *out_loot_snd,
                     bool *out_captive_freed,
                     bool *out_deeps_switch_run) {
    if (out_boom_snd) *out_boom_snd = false;
    if (out_loot_snd) *out_loot_snd = false;
    if (out_captive_freed) *out_captive_freed = false;
    if (out_deeps_switch_run) *out_deeps_switch_run = false;
    d->prompt[0] = '\0';

    if (d->mode == HM_CAVE_INSIDE || d->mode == HM_CAVE_DEEPS) {
        /* Exact browser `stepFoot` (`slope.ts` L9868-9902): screen-relative isometric WASD + click-to-walk + Shift-walk + C-dodge! */
        float sx = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
        float sy = (fwd ? 1.0f : 0.0f)   - (back ? 1.0f : 0.0f);
        float yaw = d->iso_yaw;
        float up_x = sinf(yaw),   up_z = cosf(yaw);
        float rt_x = -cosf(yaw),  rt_z = sinf(yaw);
        float mx = up_x * sy + rt_x * sx;
        float mz = up_z * sy + rt_z * sx;

        if (walk_to_aim && has_aim_pt) {
            d->has_walk_to = true;
            d->walk_to_x = aim_x;
            d->walk_to_z = aim_z;
        }
        float mlen = hypotf(mx, mz);
        if (mlen > 0.01f) {
            d->has_walk_to = false;
        } else if (d->has_walk_to) {
            float dx = d->walk_to_x - d->px, dz = d->walk_to_z - d->pz;
            float dl = hypotf(dx, dz);
            if (dl < 0.35f) d->has_walk_to = false;
            else { mx = dx / dl; mz = dz / dl; mlen = 1.0f; }
        }
        float amount = fminf(1.0f, mlen);
        float dir_x = (mlen > 1e-3f) ? (mx / mlen) : sinf(d->pyaw);
        float dir_z = (mlen > 1e-3f) ? (mz / mlen) : cosf(d->pyaw);

        /* Exact `DODGE` (`slope.ts` L9348): burst 0.24s @ 9.5 m/s, 0.36s i-frames, 0.8s cooldown */
        if (d->dodge_left > 0.0f) d->dodge_left = fmaxf(0.0f, d->dodge_left - dt);
        if (d->dodge_safe > 0.0f) d->dodge_safe = fmaxf(0.0f, d->dodge_safe - dt);
        if (d->dodge_cool > 0.0f) d->dodge_cool = fmaxf(0.0f, d->dodge_cool - dt);
        if (d->attack_face_timer > 0.0f) d->attack_face_timer = fmaxf(0.0f, d->attack_face_timer - dt);
        if (d->attack_swing_cd > 0.0f) d->attack_swing_cd = fmaxf(0.0f, d->attack_swing_cd - dt);

        if (dodge && d->dodge_cool <= 0.0f) {
            d->dodge_left = 0.24f;
            d->dodge_safe = 0.36f;
            d->dodge_cool = 1.04f;
            if (amount > 0.05f) { d->dodge_dx = dir_x; d->dodge_dz = dir_z; }
            else { d->dodge_dx = -sinf(d->pyaw); d->dodge_dz = -cosf(d->pyaw); }
        }

        float wade = player_in_flooded_room(d) ? 0.65f : 1.0f;
        float top_spd = (walk_slow ? 2.8f : 6.4f) * wade;
        float goal_spd = amount * top_spd;
        float rate = (goal_spd > d->move_speed) ? 10.0f : 14.0f;
        d->move_speed += (goal_spd - d->move_speed) * (1.0f - expf(-rate * dt));

        float step_dx = dir_x, step_dz = dir_z, step_spd = d->move_speed;
        if (d->dodge_left > 0.0f) {
            step_dx = d->dodge_dx; step_dz = d->dodge_dz; step_spd = 9.5f;
        }
        float nx = d->px + step_dx * step_spd * dt;
        float nz = d->pz + step_dz * step_spd * dt;
        if (point_in_dungeon(d, nx, d->pz)) d->px = nx;
        if (point_in_dungeon(d, d->px, nz)) d->pz = nz;

        /* Face cursor when attacking, otherwise smoothly face movement direction (`slope.ts` L9897-9901) */
        if (attack) d->attack_face_timer = 0.55f;
        float want_face = d->pyaw;
        if (d->attack_face_timer > 0.0f && has_aim_pt && hypotf(aim_x - d->px, aim_z - d->pz) > 0.35f) {
            want_face = atan2f(aim_x - d->px, aim_z - d->pz);
        } else if (amount > 0.05f || d->dodge_left > 0.0f) {
            want_face = atan2f(step_dx, step_dz);
        }
        d->pyaw = d_wrap_angle(d->pyaw + hm_clampf(d_wrap_angle(want_face - d->pyaw), -14.0f * dt, 14.0f * dt));

        /* Underground Deeps exit portal at z >= 122 -> emerge on next piste! */
        if (d->mode == HM_CAVE_DEEPS) {
            if (d->pz > 118.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "Press [E] to ascend out of The Deeps onto the next piste!");
                if (interact) {
                    if (out_deeps_switch_run) *out_deeps_switch_run = true;
                    return true;
                }
            } else {
                snprintf(d->prompt, sizeof(d->prompt), "Underground Deeps  %.0f / 122 m  —  WASD move · Click/Space attack · [C] dodge", d->pz);
            }
        }

        if (d->mode == HM_CAVE_INSIDE) {
            /* Camp Hermit dialogue */
            float hdx = d->px - d->hermit_x, hdz = d->pz - d->hermit_z;
            if (hdx * hdx + hdz * hdz < 4.5f * 4.5f) {
                snprintf(d->prompt, sizeof(d->prompt), "Camp Hermit: \"Beware the dart hall! The Tomb Key lies in the side alcove.\"");
            }

            /* Ordered 3-Brazier Puzzle */
            if (d->braziers_lit < 3 && fabsf(d->pz - d->brazier_z[d->braziers_lit]) < 3.4f) {
                d->braziers_lit++;
                hm_score_add_points(sc, 100, 0.3f, "Ancient Brazier Lit");
                if (out_loot_snd) *out_loot_snd = true;
            }

            /* Dart Trap in Puzzle Corridor (z in 20..40) — dodgeable with [C]! */
            if (d->pz > 20.0f && d->pz < 40.0f) {
                d->dart_cd -= dt;
                if (d->dart_cd <= 0.0f) {
                    d->dart_cd = 2.4f;
                    if (fabsf(d->px) < 1.6f) {
                        if (d->dodge_safe > 0.0f) {
                            hm_score_banner(sc, "DODGED!", "The wall darts whistle harmlessly past!", 1.4f);
                        } else {
                            cb->player_hp = fmaxf(5.0f, cb->player_hp - 6.0f * (1.0f - cb->ward_shield));
                            cb->hurt_flash = 0.65f;
                            hm_score_banner(sc, "DART TRAP!", "Keep to the walls or press [C] to dodge!", 1.8f);
                        }
                    }
                }
            }

            /* Golden Key pickup in side alcove */
            if (!d->has_key) {
                float kdx = d->px - d->key_x, kdz = d->pz - d->key_z;
                if (kdx * kdx + kdz * kdz < 3.2f * 3.2f) {
                    d->has_key = true;
                    hm_score_banner(sc, "TOMB KEY FOUND!", "Return to the north hall to unlock the Barrow-King's Tomb!", 3.2f);
                    if (out_loot_snd) *out_loot_snd = true;
                }
            }

            /* Captive rescue in side alcove -> moves to Threewaters Village! */
            if (d->captive_present && !d->captive_freed) {
                float cdx = d->px - d->captive_x, cdz = d->pz - d->captive_z;
                if (cdx * cdx + cdz * cdz < 4.5f * 4.5f) {
                    snprintf(d->prompt, sizeof(d->prompt), "Press [E] to free the Mountain Captive!");
                    if (interact) {
                        d->captive_freed = true;
                        sc->gold += 35;
                        hm_score_add_points(sc, 400, 0.8f, "Captive Freed! (+35 Gold)");
                        if (out_loot_snd) *out_loot_snd = true;
                        if (out_captive_freed) *out_captive_freed = true;
                    }
                }
            }

            /* Locked Tomb Gate interaction at z = locked_door_z (auto-unlocks on approach with Key or [E]!) */
            if (!d->door_unlocked && fabsf(d->pz - d->locked_door_z) < 4.5f) {
                if (d->has_key) {
                    snprintf(d->prompt, sizeof(d->prompt), "Press [E] to unlock the Iron Tomb Gate with the Key!");
                    if (interact || fabsf(d->pz - d->locked_door_z) < 2.2f) {
                        d->door_unlocked = true;
                        d->mesh_dirty = true;
                        hm_score_banner(sc, "TOMB GATE UNLOCKED!", "Face the Barrow-King within!", 2.8f);
                        if (out_loot_snd) *out_loot_snd = true;
                    }
                } else {
                    snprintf(d->prompt, sizeof(d->prompt), "Locked Iron Gate — Find the Golden Key in the side alcove of Room 2!");
                }
            }
        }

        /* Dungeon Guards (Orcs & Frozen Draugr) with readable wind-up telegraphs & dodgeable strikes! */
        for (int gi = 0; gi < d->guard_count; gi++) {
            hm_dguard *gd = &d->guards[gi];
            if (!gd->alive) continue;
            if (gd->hit_flash > 0.0f) gd->hit_flash = fmaxf(0.0f, gd->hit_flash - dt * 5.0f);
            if (gd->attack_cd > 0.0f) gd->attack_cd -= dt;
            float dx = d->px - gd->x, dz = d->pz - gd->z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 22.0f && dist > 1.8f && gd->windup <= 0.0f) {
                gd->yaw = atan2f(dx, dz);
                float spd = (gd->foe_kind == HM_FOE_DRAUGR) ? 3.0f : 4.0f;
                float nx_g = gd->x + (dx / dist) * spd * dt;
                float nz_g = gd->z + (dz / dist) * spd * dt;
                if (point_in_dungeon(d, nx_g, nz_g)) { gd->x = nx_g; gd->z = nz_g; }
            }
            if (dist < 2.6f && gd->attack_cd <= 0.0f && gd->windup <= 0.0f) {
                gd->windup = 0.01f; /* begin telegraphed wind-up! */
            }
            if (gd->windup > 0.0f) {
                gd->windup += dt / 0.65f;
                if (gd->windup >= 1.0f) {
                    gd->windup = 0.0f;
                    gd->attack_cd = 1.35f;
                    if (dist < 3.0f) {
                        if (d->dodge_safe > 0.0f) {
                            hm_score_banner(sc, "DODGED!", "Evaded enemy strike!", 1.1f);
                        } else {
                            cb->player_hp = fmaxf(5.0f, cb->player_hp - 8.5f * (1.0f - cb->ward_shield));
                            cb->hurt_flash = 0.8f;
                        }
                    }
                }
            }
            if (dist < 10.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "%s HP: %.0f/%.0f  —  Click / [Space] to strike · [C] to dodge!",
                         gd->foe_kind == HM_FOE_DRAUGR ? "Frozen Draugr" : "Crypt Orc", gd->hp, gd->max_hp);
            }
            if (attack && dist < 8.5f) {
                gd->hp -= 36.0f * cb->damage_mult * dt * 4.5f;
                gd->hit_flash = 1.0f;
                if (gd->hp <= 0.0f) {
                    gd->alive = false;
                    gd->windup = 0.0f;
                    sc->foes_slain++;
                    sc->gold += 16;
                    hm_score_add_points(sc, 280, 0.45f, gd->foe_kind == HM_FOE_DRAUGR ? "Draugr Shattered" : "Crypt Orc Slain");
                    if (out_loot_snd) *out_loot_snd = true;
                }
            }
        }

        /* Barrow-King Boss with readable wind-up telegraph & dodgeable cleave */
        if (d->boss_hit_flash > 0.0f) d->boss_hit_flash = fmaxf(0.0f, d->boss_hit_flash - dt * 5.0f);
        if (d->boss_attack_cd > 0.0f) d->boss_attack_cd -= dt;
        if (d->boss_alive && d->mode == HM_CAVE_INSIDE && d->door_unlocked) {
            float dx = d->px - d->boss_x, dz = d->pz - d->boss_z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 28.0f && dist > 2.6f && d->boss_windup <= 0.0f) {
                d->boss_yaw = atan2f(dx, dz);
                d->boss_x += (dx / dist) * 4.0f * dt;
                d->boss_z += (dz / dist) * 4.0f * dt;
            }
            if (dist < 3.6f && d->boss_attack_cd <= 0.0f && d->boss_windup <= 0.0f) {
                d->boss_windup = 0.01f;
            }
            if (d->boss_windup > 0.0f) {
                d->boss_windup += dt / 0.78f;
                if (d->boss_windup >= 1.0f) {
                    d->boss_windup = 0.0f;
                    d->boss_attack_cd = 1.55f;
                    if (dist < 4.0f) {
                        if (d->dodge_safe > 0.0f) {
                            hm_score_banner(sc, "DODGED!", "Slipped past the Barrow-King's blade!", 1.2f);
                        } else {
                            cb->player_hp = fmaxf(5.0f, cb->player_hp - 15.0f * (1.0f - cb->ward_shield));
                            cb->hurt_flash = 1.0f;
                        }
                    }
                }
            }
            if (dist < 16.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "Barrow-King HP: %.0f/%.0f  —  Click / [Space] strike · [C] dodge!", d->boss_hp, d->boss_max_hp);
            }
            if (attack && dist < 14.0f) {
                d->boss_hp -= 32.0f * cb->damage_mult * dt * 5.0f;
                d->boss_hit_flash = 1.0f;
                if (d->boss_hp <= 0.0f) {
                    d->boss_alive = false;
                    d->boss_windup = 0.0f;
                    sc->foes_slain++;
                    sc->gold += 65;
                    hm_item it = hm_combat_roll_item(cb, true);
                    hm_combat_add_item(cb, it);
                    hm_score_banner(sc, "BARROW-KING VANQUISHED!", "Walk up to the Golden Chest ahead to claim your hoard!", 4.0f);
                    if (out_boom_snd) *out_boom_snd = true;
                }
            }
        }

        /* Golden Treasure Chest (auto-opens within 2.1 m like browser `slope.ts` L10008, or press [E]!) */
        if (d->mode == HM_CAVE_INSIDE && !d->chest_opened) {
            float cdx = d->px - d->chest_x, cdz = d->pz - d->chest_z;
            float cdist = sqrtf(cdx * cdx + cdz * cdz);
            if (cdist < 5.5f) {
                if (d->boss_alive) {
                    snprintf(d->prompt, sizeof(d->prompt), "Defeat the Barrow-King before opening the Golden Chest!");
                } else {
                    snprintf(d->prompt, sizeof(d->prompt), "Walk up or press [E] to open the Ancient Treasure Chest!");
                    if (interact || cdist < 2.2f) {
                        d->chest_opened = true;
                        sc->gold += 90;
                        sc->shards++;
                        sc->dungeons_cleared++;
                        hm_item it = hm_combat_roll_item(cb, true);
                        hm_combat_add_item(cb, it);
                        hm_score_write_save(sc);
                        if (out_loot_snd) *out_loot_snd = true;
                        if (out_boom_snd) *out_boom_snd = true;

                        d->mode = HM_CAVE_ICE_ESCAPE;
                        d->ice_along = 0.0f;
                        d->ice_lat = 0.0f;
                        d->ice_bank = 0.0f;
                        d->ice_speed = 25.0f;
                        d->collapse_behind = -18.0f;
                        d->shake = 1.0f;
                        hm_score_banner(sc, "CAVE COLLAPSE! ICE ESCAPE!", "+90 Gold · +1 Crown Shard · Carve down the banked ice tunnel!", 4.0f);
                    }
                }
            }
        }
        return false;
    }

    if (d->mode == HM_CAVE_ICE_ESCAPE) {
        float steer = ((left ? 1.0f : 0.0f) - (right ? 1.0f : 0.0f)) * 8.0f;
        d->ice_lat = hm_clampf(d->ice_lat + steer * dt, -3.6f, 3.6f);
        d->ice_speed = fminf(42.0f, d->ice_speed + 4.8f * dt);
        d->ice_along += d->ice_speed * dt;
        d->collapse_behind += (d->ice_speed * 0.88f) * dt;
        d->shake = 0.35f + 0.25f * sinf(d->ice_along * 0.8f);

        float bend = sinf(d->ice_along * 0.065f) * 6.5f;
        d->ice_bank = cosf(d->ice_along * 0.065f) * 0.35f + d->ice_lat * 0.12f;
        d->px = bend + d->ice_lat;
        d->pz = 116.0f + d->ice_along;
        d->py = -d->ice_along * 0.16f + (d->ice_lat * d->ice_lat) * 0.06f; /* U-shaped banked ice floor! */
        d->pyaw = cosf(d->ice_along * 0.065f) * 0.38f;

        snprintf(d->prompt, sizeof(d->prompt), "ICE ESCAPE TUNNEL  %.0f / 150 m   (Collapse %.0f m behind!)",
                 d->ice_along, fmaxf(0.0f, d->ice_along - d->collapse_behind));

        if (d->ice_along >= 150.0f) {
            d->mode = HM_CAVE_NONE;
            hm_score_add_points(sc, 1000, 2.0f, "ICE TUNNEL BURST!");
            return true;
        }
    }
    return false;
}

void hm_dungeon_exit_to_slope(hm_dungeon *d, const hm_slice *slice,
                              float *out_x, float *out_y, float *out_z,
                              float *out_heading, float *out_speed, float *out_vy, bool *out_airborne) {
    d->mode = HM_CAVE_NONE;
    int ri = d->from_run;
    if (ri < 0 || ri >= slice->run_count) ri = 0;
    const hm_run *r = &slice->runs[ri];
    int k = (r->count / 2) + 24;
    if (k >= r->count - 4) k = r->count - 4;
    hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
    float hdg = atan2f(p1.x - p0.x, p1.y - p0.y);
    *out_x = p0.x;
    *out_z = p0.y;
    *out_y = hm_slice_height(slice, p0.x, p0.y) + 2.0f;
    *out_heading = hdg;
    *out_speed = 32.0f;
    *out_vy = 13.5f;
    *out_airborne = true;
}
