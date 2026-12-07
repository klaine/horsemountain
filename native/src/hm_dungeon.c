#include "hm_dungeon.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void hm_dungeon_init(hm_dungeon *d, const hm_slice *slice) {
    memset(d, 0, sizeof(*d));
    d->mouth_count = slice->run_count < 16 ? slice->run_count : 16;

    /* Place a torchlit cave camp halfway down each piste just off its right edge */
    for (int ri = 0; ri < d->mouth_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        int k = r->count / 2;
        if (k < 4) k = 4;
        if (k >= r->count - 2) k = r->count - 2;
        hm_vec2 p0 = r->points[k];
        hm_vec2 p1 = r->points[k + 1];
        float dx = p1.x - p0.x, dz = p1.y - p0.y;
        float seg = sqrtf(dx * dx + dz * dz);
        float tx = seg > 1e-4f ? dx / seg : 0.0f;
        float tz = seg > 1e-4f ? dz / seg : 1.0f;
        float lx = tz, lz = -tx;
        float w_right = fabsf(r->piste[k].x) + 5.5f;
        float mx = p0.x - lx * w_right;
        float mz = p0.y - lz * w_right;
        d->mouth_pos[ri] = hm_v3(mx, hm_slice_height(slice, mx, mz), mz);
        d->mouth_yaw[ri] = atan2f(lx, lz);
    }
}

bool hm_dungeon_near_mouth(const hm_dungeon *d, int run_idx, hm_vec3 pos) {
    if (run_idx < 0 || run_idx >= d->mouth_count) return false;
    hm_vec3 m = d->mouth_pos[run_idx];
    float dx = pos.x - m.x, dz = pos.z - m.z;
    return (dx * dx + dz * dz) < 16.0f * 16.0f;
}

void hm_dungeon_enter(hm_dungeon *d, int run_idx, hm_score_sys *sc) {
    d->mode = HM_CAVE_INSIDE;
    d->from_run = run_idx;
    d->room_count = 4;
    /* 4 vaulted connected chambers along +Z (local dungeon space centered at 0,0,0) */
    d->rooms[0] = (hm_droom){ -6.5f,  -4.0f,  6.5f, 20.0f, 0.0f, 6.2f }; /* Entry Camp */
    d->rooms[1] = (hm_droom){ -4.0f,  20.0f,  4.0f, 44.0f, 0.0f, 5.4f }; /* Brazier Corridor */
    d->rooms[2] = (hm_droom){ -9.5f,  44.0f,  9.5f, 70.0f, 0.0f, 7.8f }; /* Flooded Crypt Hall */
    d->rooms[3] = (hm_droom){ -11.0f, 70.0f, 11.0f, 98.0f, 0.0f, 9.2f }; /* Great One's Tomb */

    d->torch_count = 0;
    for (float z = 4.0f; z <= 92.0f; z += 13.0f) {
        if (d->torch_count + 2 <= HM_DUNGEON_MAX_TORCHES) {
            float hw = (z < 20.0f) ? 5.8f : (z < 44.0f ? 3.4f : (z < 70.0f ? 8.8f : 10.2f));
            d->torches[d->torch_count++] = hm_v3(-hw, 3.2f, z);
            d->torches[d->torch_count++] = hm_v3( hw, 3.2f, z);
        }
    }

    d->px = 0.0f; d->py = 0.0f; d->pz = 2.0f; d->pyaw = 0.0f;
    d->braziers_lit = 0;

    /* 3 Crypt Orc Guards patrolling the Flooded Crypt Hall (Room 2) */
    d->guard_count = 3;
    d->guards[0] = (hm_dguard){ true, -4.5f, 0.0f, 54.0f, 3.14159f, 55.0f, 55.0f, 0.0f, 0.0f };
    d->guards[1] = (hm_dguard){ true,  4.5f, 0.0f, 57.0f, 3.14159f, 55.0f, 55.0f, 0.0f, 0.0f };
    d->guards[2] = (hm_dguard){ true,  0.0f, 0.0f, 64.0f, 3.14159f, 65.0f, 65.0f, 0.0f, 0.0f };

    d->boss_alive = true;
    d->boss_x = 0.0f; d->boss_y = 0.0f; d->boss_z = 82.0f; d->boss_yaw = 3.14159f;
    d->boss_max_hp = 190.0f;
    d->boss_hp = d->boss_max_hp;
    d->boss_hit_flash = 0.0f;
    d->boss_attack_cd = 0.0f;
    d->chest_opened = false;
    d->chest_x = 0.0f; d->chest_y = 0.0f; d->chest_z = 93.0f;
    d->shake = 0.0f;
    d->prompt[0] = '\0';

    hm_score_banner(sc, "UNDER THE MOUNTAIN", "Explore the Crypt (WASD), slay the Barrow-King (Space), open the Chest (E)!", 4.5f);
}

static bool point_in_dungeon(const hm_dungeon *d, float x, float z) {
    for (int i = 0; i < d->room_count; i++) {
        const hm_droom *r = &d->rooms[i];
        if (x >= r->x0 + 0.8f && x <= r->x1 - 0.8f && z >= r->z0 + 0.8f && z <= r->z1 - 0.8f) {
            return true;
        }
    }
    return false;
}

bool hm_dungeon_step(hm_dungeon *d,
                     hm_score_sys *sc,
                     hm_combat *cb,
                     bool left, bool right, bool fwd, bool back, bool interact, bool attack,
                     float dt,
                     bool *out_boom_snd,
                     bool *out_loot_snd) {
    if (out_boom_snd) *out_boom_snd = false;
    if (out_loot_snd) *out_loot_snd = false;
    d->prompt[0] = '\0';

    if (d->mode == HM_CAVE_INSIDE) {
        /* On-foot dungeon movement */
        float turn = ((left ? 1.0f : 0.0f) - (right ? 1.0f : 0.0f)) * 2.2f;
        d->pyaw += turn * dt;
        float move = ((fwd ? 1.0f : 0.0f) - (back ? 1.0f : 0.0f)) * 9.5f;
        float nx = d->px + sinf(d->pyaw) * move * dt;
        float nz = d->pz + cosf(d->pyaw) * move * dt;
        if (point_in_dungeon(d, nx, d->pz)) d->px = nx;
        if (point_in_dungeon(d, d->px, nz)) d->pz = nz;

        /* Brazier puzzle auto-lights as player walks past the 3 corridor braziers */
        static const float bz[3] = { 26.0f, 33.0f, 40.0f };
        if (d->braziers_lit < 3 && fabsf(d->pz - bz[d->braziers_lit]) < 3.5f) {
            d->braziers_lit++;
            char sub[96];
            snprintf(sub, sizeof(sub), "Brazier %d/3 lit · +100 pts", d->braziers_lit);
            hm_score_add_points(sc, 100, 0.3f, "Ancient Brazier Lit");
            if (out_loot_snd) *out_loot_snd = true;
        }

        /* Crypt Orc Guards AI & Combat in Room 2 */
        for (int gi = 0; gi < d->guard_count; gi++) {
            hm_dguard *gd = &d->guards[gi];
            if (!gd->alive) continue;
            if (gd->hit_flash > 0.0f) gd->hit_flash = fmaxf(0.0f, gd->hit_flash - dt * 5.0f);
            if (gd->attack_cd > 0.0f) gd->attack_cd -= dt;
            float dx = d->px - gd->x, dz = d->pz - gd->z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 22.0f && dist > 1.8f) {
                gd->yaw = atan2f(dx, dz);
                float nx_g = gd->x + (dx / dist) * 3.8f * dt;
                float nz_g = gd->z + (dz / dist) * 3.8f * dt;
                if (point_in_dungeon(d, nx_g, nz_g)) { gd->x = nx_g; gd->z = nz_g; }
            }
            if (dist < 2.3f && gd->attack_cd <= 0.0f) {
                gd->attack_cd = 1.4f;
                cb->player_hp = fmaxf(5.0f, cb->player_hp - 8.0f);
                cb->hurt_flash = 0.8f;
            }
            if (dist < 10.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "Crypt Guard HP: %.0f/%.0f  —  Press [Space] to strike!", gd->hp, gd->max_hp);
            }
            if (attack && dist < 8.5f) {
                gd->hp -= 36.0f * cb->damage_mult * dt * 4.5f;
                gd->hit_flash = 1.0f;
                if (gd->hp <= 0.0f) {
                    gd->alive = false;
                    sc->foes_slain++;
                    sc->gold += 14;
                    hm_score_add_points(sc, 250, 0.4f, "Crypt Guard Slain");
                    if (out_loot_snd) *out_loot_snd = true;
                }
            }
        }

        /* Barrow-King Tomb Guardian AI & Combat in Room 3 */
        if (d->boss_hit_flash > 0.0f) d->boss_hit_flash = fmaxf(0.0f, d->boss_hit_flash - dt * 5.0f);
        if (d->boss_attack_cd > 0.0f) d->boss_attack_cd -= dt;
        if (d->boss_alive) {
            float dx = d->px - d->boss_x, dz = d->pz - d->boss_z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 28.0f && dist > 2.6f) {
                d->boss_yaw = atan2f(dx, dz);
                d->boss_x += (dx / dist) * 4.0f * dt;
                d->boss_z += (dz / dist) * 4.0f * dt;
            }
            if (dist < 3.2f && d->boss_attack_cd <= 0.0f) {
                d->boss_attack_cd = 1.6f;
                cb->player_hp = fmaxf(5.0f, cb->player_hp - 14.0f);
                cb->hurt_flash = 1.0f;
            }
            if (dist < 16.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "Barrow-King HP: %.0f/%.0f  —  Press [Space] to strike!", d->boss_hp, d->boss_max_hp);
            }
            if (attack && dist < 14.0f) {
                d->boss_hp -= 30.0f * cb->damage_mult * dt * 5.0f;
                d->boss_hit_flash = 1.0f;
                if (d->boss_hp <= 0.0f) {
                    d->boss_alive = false;
                    sc->foes_slain++;
                    sc->gold += 60;
                    hm_score_banner(sc, "BARROW-KING VANQUISHED!", "Approach the Golden Chest ahead and press [E]!", 4.0f);
                    if (out_boom_snd) *out_boom_snd = true;
                }
            }
        }

        /* Golden Treasure Chest interaction -> triggers Collapse & Ice Escape Tunnel! */
        float cdx = d->px - d->chest_x, cdz = d->pz - d->chest_z;
        if (!d->chest_opened && cdx * cdx + cdz * cdz < 5.5f * 5.5f) {
            if (d->boss_alive) {
                snprintf(d->prompt, sizeof(d->prompt), "Defeat the Tomb Guardian before opening the Golden Chest!");
            } else {
                snprintf(d->prompt, sizeof(d->prompt), "Press [E] to open the Ancient Treasure Chest!");
                if (interact) {
                    d->chest_opened = true;
                    sc->gold += 85;
                    sc->shards++;
                    sc->dungeons_cleared++;
                    cb->damage_mult = fminf(2.6f, cb->damage_mult + 0.15f);
                    cb->speed_mult = fminf(1.45f, cb->speed_mult + 0.06f);
                    hm_score_write_save(sc);
                    if (out_loot_snd) *out_loot_snd = true;
                    if (out_boom_snd) *out_boom_snd = true;

                    /* Begin high-speed Ice Escape Tunnel! */
                    d->mode = HM_CAVE_ICE_ESCAPE;
                    d->ice_along = 0.0f;
                    d->ice_lat = 0.0f;
                    d->ice_speed = 24.0f;
                    d->collapse_behind = -18.0f;
                    d->shake = 1.0f;
                    hm_score_banner(sc, "CAVE COLLAPSE! ICE ESCAPE!", "+85 Gold · +1 Crown Shard · Steer down the ice tunnel!", 4.0f);
                }
            }
        }
        return false;
    }

    if (d->mode == HM_CAVE_ICE_ESCAPE) {
        /* High-speed banked ice chute leading out of the mountainside! */
        float steer = ((left ? 1.0f : 0.0f) - (right ? 1.0f : 0.0f)) * 7.5f;
        d->ice_lat = hm_clampf(d->ice_lat + steer * dt, -3.6f, 3.6f);
        d->ice_speed = fminf(40.0f, d->ice_speed + 4.5f * dt);
        d->ice_along += d->ice_speed * dt;
        d->collapse_behind += (d->ice_speed * 0.88f) * dt;
        d->shake = 0.35f + 0.25f * sinf(d->ice_along * 0.8f);

        float bend = sinf(d->ice_along * 0.065f) * 6.0f;
        d->px = bend + d->ice_lat;
        d->pz = 100.0f + d->ice_along;
        d->py = -d->ice_along * 0.16f;
        d->pyaw = cosf(d->ice_along * 0.065f) * 0.36f;

        snprintf(d->prompt, sizeof(d->prompt), "ICE ESCAPE TUNNEL  %.0f / 150 m   (Collapse %.0f m behind!)",
                 d->ice_along, fmaxf(0.0f, d->ice_along - d->collapse_behind));

        if (d->ice_along >= 150.0f) {
            /* Burst out of the mountain off an ice kicker back onto the ski slope! */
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
