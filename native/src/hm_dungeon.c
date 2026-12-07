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

void hm_dungeon_init(hm_dungeon *d, const hm_slice *slice) {
    memset(d, 0, sizeof(*d));
    d->mouth_count = slice->run_count < 16 ? slice->run_count : 16;

    for (int ri = 0; ri < d->mouth_count; ri++) {
        const hm_run *r = &slice->runs[ri];
        int k = r->count / 2;
        if (k < 4) k = 4;
        if (k >= r->count - 2) k = r->count - 2;
        hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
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

void hm_dungeon_enter(hm_dungeon *d, int run_idx, hm_score_sys *sc, bool daily, bool is_crypt, bool is_deeps) {
    d->from_run = run_idx;
    d->is_crypt = is_crypt;
    d->daily_mode = daily;
    d->mesh_dirty = true;
    d->prompt[0] = '\0';
    d->shake = 0.0f;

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
        d->guards[0] = (hm_dguard){ true, HM_FOE_DRAUGR, -2.5f, 0, 35.0f, 3.14f, 68.0f, 68.0f, 0, 0 };
        d->guards[1] = (hm_dguard){ true, HM_FOE_ORC,     2.5f, 0, 62.0f, 3.14f, 55.0f, 55.0f, 0, 0 };
        d->guards[2] = (hm_dguard){ true, HM_FOE_DRAUGR,  0.0f, 0, 102.0f, 3.14f, 75.0f, 75.0f, 0, 0 };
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
    d->guards[0] = (hm_dguard){ true, is_crypt ? HM_FOE_DRAUGR : HM_FOE_ORC,    -3.5f, 0, 50.0f, 3.14f, 55.0f, 55.0f, 0, 0 };
    d->guards[1] = (hm_dguard){ true, HM_FOE_DRAUGR,                             3.5f, 0, 58.0f, 3.14f, 70.0f, 70.0f, 0, 0 };
    d->guards[2] = (hm_dguard){ true, (drng_f(&rng) > 0.5f) ? HM_FOE_DRAUGR : HM_FOE_ORC, d->key_x * 0.7f, 0, 55.0f, 3.14f, 58.0f, 58.0f, 0, 0 };
    d->guards[3] = (hm_dguard){ true, HM_FOE_DRAUGR,                             0.0f, 0, 76.0f, 3.14f, 76.0f, 76.0f, 0, 0 };

    d->px = 0.0f; d->py = 0.0f; d->pz = 2.0f; d->pyaw = 0.0f;
    d->boss_alive = true;
    d->boss_x = 0.0f; d->boss_y = 0.0f; d->boss_z = 99.0f; d->boss_yaw = 3.14159f;
    d->boss_max_hp = is_crypt ? 260.0f : 195.0f;
    d->boss_hp = d->boss_max_hp;
    d->boss_hit_flash = 0.0f;
    d->boss_attack_cd = 0.0f;
    d->chest_opened = false;
    d->chest_x = 0.0f; d->chest_y = 0.0f; d->chest_z = 109.0f;

    char sub[128];
    snprintf(sub, sizeof(sub), "%s · Find the Tomb Key in the %s side alcove & free the Captive!",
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

bool hm_dungeon_step(hm_dungeon *d,
                     hm_score_sys *sc,
                     hm_combat *cb,
                     bool left, bool right, bool fwd, bool back, bool interact, bool attack,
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
        float turn = ((left ? 1.0f : 0.0f) - (right ? 1.0f : 0.0f)) * 2.2f;
        d->pyaw += turn * dt;
        float move = ((fwd ? 1.0f : 0.0f) - (back ? 1.0f : 0.0f)) * 9.8f;
        float nx = d->px + sinf(d->pyaw) * move * dt;
        float nz = d->pz + cosf(d->pyaw) * move * dt;
        if (point_in_dungeon(d, nx, d->pz)) d->px = nx;
        if (point_in_dungeon(d, d->px, nz)) d->pz = nz;

        /* Underground Deeps exit portal at z >= 122 -> emerge on next piste! */
        if (d->mode == HM_CAVE_DEEPS) {
            if (d->pz > 118.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "Press [E] to ascend out of The Deeps onto the next piste!");
                if (interact) {
                    if (out_deeps_switch_run) *out_deeps_switch_run = true;
                    return true;
                }
            } else {
                snprintf(d->prompt, sizeof(d->prompt), "Underground Deeps  %.0f / 122 m  —  Fight through to the next piste!", d->pz);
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

            /* Dart Trap in Puzzle Corridor (z in 20..40) */
            if (d->pz > 20.0f && d->pz < 40.0f) {
                d->dart_cd -= dt;
                if (d->dart_cd <= 0.0f) {
                    d->dart_cd = 2.4f;
                    if (fabsf(d->px) < 1.6f) {
                        cb->player_hp = fmaxf(5.0f, cb->player_hp - 6.0f * (1.0f - cb->ward_shield));
                        cb->hurt_flash = 0.65f;
                        hm_score_banner(sc, "DART TRAP!", "Keep to the corridor walls to dodge the wall darts!", 1.8f);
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

            /* Locked Tomb Gate interaction at z = locked_door_z */
            if (!d->door_unlocked && fabsf(d->pz - d->locked_door_z) < 4.5f) {
                if (d->has_key) {
                    snprintf(d->prompt, sizeof(d->prompt), "Press [E] to unlock the Iron Tomb Gate with the Key!");
                    if (interact) {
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

        /* Dungeon Guards (Orcs & Frozen Draugr) */
        for (int gi = 0; gi < d->guard_count; gi++) {
            hm_dguard *gd = &d->guards[gi];
            if (!gd->alive) continue;
            if (gd->hit_flash > 0.0f) gd->hit_flash = fmaxf(0.0f, gd->hit_flash - dt * 5.0f);
            if (gd->attack_cd > 0.0f) gd->attack_cd -= dt;
            float dx = d->px - gd->x, dz = d->pz - gd->z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 22.0f && dist > 1.8f) {
                gd->yaw = atan2f(dx, dz);
                float spd = (gd->foe_kind == HM_FOE_DRAUGR) ? 3.0f : 4.0f;
                float nx_g = gd->x + (dx / dist) * spd * dt;
                float nz_g = gd->z + (dz / dist) * spd * dt;
                if (point_in_dungeon(d, nx_g, nz_g)) { gd->x = nx_g; gd->z = nz_g; }
            }
            if (dist < 2.3f && gd->attack_cd <= 0.0f) {
                gd->attack_cd = 1.4f;
                cb->player_hp = fmaxf(5.0f, cb->player_hp - 8.5f * (1.0f - cb->ward_shield));
                cb->hurt_flash = 0.8f;
            }
            if (dist < 10.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "%s HP: %.0f/%.0f  —  Press [Space] to strike!",
                         gd->foe_kind == HM_FOE_DRAUGR ? "Frozen Draugr" : "Crypt Orc", gd->hp, gd->max_hp);
            }
            if (attack && dist < 8.5f) {
                gd->hp -= 36.0f * cb->damage_mult * dt * 4.5f;
                gd->hit_flash = 1.0f;
                if (gd->hp <= 0.0f) {
                    gd->alive = false;
                    sc->foes_slain++;
                    sc->gold += 16;
                    hm_score_add_points(sc, 280, 0.45f, gd->foe_kind == HM_FOE_DRAUGR ? "Draugr Shattered" : "Crypt Orc Slain");
                    if (out_loot_snd) *out_loot_snd = true;
                }
            }
        }

        /* Barrow-King Boss */
        if (d->boss_hit_flash > 0.0f) d->boss_hit_flash = fmaxf(0.0f, d->boss_hit_flash - dt * 5.0f);
        if (d->boss_attack_cd > 0.0f) d->boss_attack_cd -= dt;
        if (d->boss_alive && d->mode == HM_CAVE_INSIDE && d->door_unlocked) {
            float dx = d->px - d->boss_x, dz = d->pz - d->boss_z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 28.0f && dist > 2.6f) {
                d->boss_yaw = atan2f(dx, dz);
                d->boss_x += (dx / dist) * 4.0f * dt;
                d->boss_z += (dz / dist) * 4.0f * dt;
            }
            if (dist < 3.2f && d->boss_attack_cd <= 0.0f) {
                d->boss_attack_cd = 1.6f;
                cb->player_hp = fmaxf(5.0f, cb->player_hp - 15.0f * (1.0f - cb->ward_shield));
                cb->hurt_flash = 1.0f;
            }
            if (dist < 16.0f) {
                snprintf(d->prompt, sizeof(d->prompt), "Barrow-King HP: %.0f/%.0f  —  Press [Space] to strike!", d->boss_hp, d->boss_max_hp);
            }
            if (attack && dist < 14.0f) {
                d->boss_hp -= 32.0f * cb->damage_mult * dt * 5.0f;
                d->boss_hit_flash = 1.0f;
                if (d->boss_hp <= 0.0f) {
                    d->boss_alive = false;
                    sc->foes_slain++;
                    sc->gold += 65;
                    hm_item it = hm_combat_roll_item(cb, true);
                    hm_combat_add_item(cb, it);
                    hm_score_banner(sc, "BARROW-KING VANQUISHED!", "Approach the Golden Chest ahead and press [E]!", 4.0f);
                    if (out_boom_snd) *out_boom_snd = true;
                }
            }
        }

        /* Golden Treasure Chest -> Cave Collapse & Banked Ice Escape Tunnel! */
        if (d->mode == HM_CAVE_INSIDE && !d->chest_opened) {
            float cdx = d->px - d->chest_x, cdz = d->pz - d->chest_z;
            if (cdx * cdx + cdz * cdz < 5.5f * 5.5f) {
                if (d->boss_alive) {
                    snprintf(d->prompt, sizeof(d->prompt), "Defeat the Barrow-King before opening the Golden Chest!");
                } else {
                    snprintf(d->prompt, sizeof(d->prompt), "Press [E] to open the Ancient Treasure Chest!");
                    if (interact) {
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
