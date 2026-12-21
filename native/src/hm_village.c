#include "hm_village.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static inline uint32_t vrng_next(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static void add_station(hm_village_sys *v, hm_station_kind k, hm_vec3 pos, const char *label) {
    if (v->station_count >= 10) return;
    v->stations[v->station_count++] = (hm_station){ k, pos, label };
}

static void add_npc(hm_village_sys *v, float x, float y, float z, float yaw,
                    float r, float g, float b, float patrol_r, const char *name) {
    if (v->npc_count >= HM_MAX_NPCS) return;
    v->npcs[v->npc_count++] = (hm_npc){
        true, x, y, z, x, z, yaw, r, g, b, patrol_r, (float)v->npc_count * 1.37f, name
    };
}

void hm_village_init(hm_village_sys *v, const hm_world *world, const hm_slice *slice) {
    memset(v, 0, sizeof(*v));
    v->near_idx = -1;
    v->fish_casts_left = 3;
    v->rng = 0x517A710Cu;

    bool has_inn = false, has_church = false, has_smith = false, has_shop = false, has_lodge = false;
    for (int i = 0; i < world->house_count; i++) {
        const hm_house *h = &world->houses[i];
        float fx = cosf(h->turn), fz = sinf(h->turn);
        float front_yaw = atan2f(fx, fz);
        /* (Behind the counter, not in it: it is laid at 0.42 of the way back, eighty centimetres deep, in `hm_proc_buildings.c`.) */
        float behind = h->d * 0.21f + 0.85f;

        if (h->role == HM_HOUSE_INN && !has_inn) {
            add_station(v, HM_STATION_INN, hm_v3(h->x, h->y, h->z), "Threewaters Inn");
            /* Innkeeper standing inside behind the back counter */
            add_npc(v, h->x - fx * behind, h->y + HM_HOUSE_FLOOR, h->z - fz * behind, front_yaw, 0.72f, 0.34f, 0.18f, 0.0f, "Bram the Innkeeper");
            has_inn = true;
        } else if (h->role == HM_HOUSE_CHAPEL && !has_church) {
            add_station(v, HM_STATION_CHURCH, hm_v3(h->x, h->y, h->z), "Mountain Church");
            add_npc(v, h->x + fx * (h->d * 0.5f + 2.2f), h->y, h->z + fz * (h->d * 0.5f + 2.2f),
                    front_yaw, 0.85f, 0.82f, 0.76f, 0.0f, "Brother Halvor");
            has_church = true;
        } else if (h->role == HM_HOUSE_SMITHY && !has_smith) {
            add_station(v, HM_STATION_SMITH, hm_v3(h->x, h->y, h->z), "Village Smithy");
            add_npc(v, h->x + fx * (h->d * 0.5f + 1.8f), h->y, h->z + fz * (h->d * 0.5f + 1.8f),
                    front_yaw, 0.34f, 0.24f, 0.20f, 0.0f, "Torsten the Smith");
            has_smith = true;
        } else if (h->role == HM_HOUSE_SHOP && !has_shop) {
            add_station(v, HM_STATION_TRADER, hm_v3(h->x, h->y, h->z), "Ylva's Alpine Stall");
            add_npc(v, h->x - fx * behind, h->y + HM_HOUSE_FLOOR, h->z - fz * behind, front_yaw, 0.28f, 0.54f, 0.42f, 0.0f, "Ylva the Trader");
            has_shop = true;
        } else if (h->role == HM_HOUSE_LODGE && !has_lodge) {
            add_station(v, HM_STATION_LODGE, hm_v3(h->x, h->y, h->z), "Lake Lodge & Ice Fishing");
            add_npc(v, h->x - fx * behind, h->y + HM_HOUSE_FLOOR, h->z - fz * behind, front_yaw, 0.26f, 0.44f, 0.66f, 0.0f, "Sigrun of the Tarn");
            has_lodge = true;
        }
    }

    if (!has_lodge && world->lake.valid) {
        add_station(v, HM_STATION_LODGE, hm_v3(world->lake.cx, world->lake.level, world->lake.cz), "Lake Lodge & Ice Fishing");
    }
    if (world->has_village_foot) {
        hm_vec2 foot = world->village_foot;
        add_station(v, HM_STATION_LIFT, hm_v3(foot.x, hm_slice_height(slice, foot.x, foot.y), foot.y), "Summit Ski Lift");
    } else if (slice->run_count > 0) {
        const hm_run *r = &slice->runs[0];
        hm_vec2 foot = r->points[r->count - 1];
        add_station(v, HM_STATION_LIFT, hm_v3(foot.x, hm_slice_height(slice, foot.x, foot.y), foot.y), "Summit Ski Lift");
    }

    /* Strolling Threewaters villagers + Notice Board (Bounties) & Ski Rack in Square (`slopeTown.ts`) */
    if (world->square.valid) {
        float bx = world->square.x + world->square.ax * 4.2f - world->square.az * 3.5f;
        float bz = world->square.z + world->square.az * 4.2f + world->square.ax * 3.5f;
        v->board_pos = hm_v3(bx, hm_slice_height(slice, bx, bz), bz);
        add_station(v, HM_STATION_BOARD, v->board_pos, "Village Bounty Board");

        float rx = world->square.x - world->square.ax * 4.6f + world->square.az * 3.2f;
        float rz = world->square.z - world->square.az * 4.6f - world->square.ax * 3.2f;
        v->rack_pos = hm_v3(rx, hm_slice_height(slice, rx, rz), rz);
        add_station(v, HM_STATION_RACK, v->rack_pos, "Town Ski Rack");

        static const float cols[5][3] = {
            { 0.68f, 0.26f, 0.24f }, { 0.26f, 0.48f, 0.62f }, { 0.58f, 0.52f, 0.28f },
            { 0.42f, 0.56f, 0.34f }, { 0.52f, 0.34f, 0.54f }
        };
        for (int i = 0; i < 5; i++) {
            float ang = (float)i * 1.25f;
            float px = world->square.x + cosf(ang) * 6.5f;
            float pz = world->square.z + sinf(ang) * 6.5f;
            add_npc(v, px, hm_slice_height(slice, px, pz), pz, ang, cols[i][0], cols[i][1], cols[i][2], 5.5f, "Villager");
        }
    }
}

void hm_village_add_freed_captive(hm_village_sys *v, const hm_world *world, const hm_slice *slice) {
    v->captives_freed++;
    if (!world->square.valid) return;
    float ang = (float)v->captives_freed * 1.7f;
    float px = world->square.x + cosf(ang) * 8.0f;
    float pz = world->square.z + sinf(ang) * 8.0f;
    add_npc(v, px, hm_slice_height(slice, px, pz), pz, ang, 0.88f, 0.68f, 0.26f, 4.0f, "Freed Captive");
}

void hm_village_update(hm_village_sys *v,
                       const hm_world *world,
                       const hm_slice *slice,
                       hm_vec3 player_pos,
                       const hm_score_sys *sc,
                       const hm_combat *cb,
                       float dt,
                       float time_sec) {
    /* 1. Check whether player has walked inside an open interior building (Inn / Shop / Lake Lodge)! */
    v->in_interior = false;
    v->room_r = 0.0f;
    for (int i = 0; i < world->house_count; i++) {
        const hm_house *h = &world->houses[i];
        if (h->role != HM_HOUSE_INN && h->role != HM_HOUSE_SHOP && h->role != HM_HOUSE_LODGE) continue;
        float fx = cosf(h->turn), fz = sinf(h->turn);
        float dx = player_pos.x - h->x, dz = player_pos.z - h->z;
        float u = dx * fz - dz * fx;
        float d_in = h->d * 0.5f - (dx * fx + dz * fz);
        if (fabsf(u) < h->w * 0.52f && d_in > -0.8f && d_in < h->d + 0.5f) {
            v->in_interior = true;
            v->room_x = h->x;
            v->room_z = h->z;
            v->room_r = sqrtf(h->w * h->w + h->d * h->d) * 0.56f + 1.2f;
            v->room_cut_y = h->y + 2.85f; /* cleanly slice off upper storeys & snow roof! */
            v->room_role = h->role;
            break;
        }
    }

    /* 2. Animate strolling villagers & emit NPCs within range to GPU */
    v->gpu_npc_count = 0;
    for (int i = 0; i < v->npc_count; i++) {
        hm_npc *n = &v->npcs[i];
        if (!n->active) continue;
        if (n->patrol_r > 0.1f) {
            float a = time_sec * 0.35f + n->phase;
            float tx = n->home_x + cosf(a) * n->patrol_r;
            float tz = n->home_z + sinf(a * 0.7f) * n->patrol_r;
            float dx = tx - n->x, dz = tz - n->z;
            if (dx * dx + dz * dz > 0.01f) {
                n->yaw = atan2f(dx, dz);
                n->x += dx * fminf(1.0f, dt * 1.4f);
                n->z += dz * fminf(1.0f, dt * 1.4f);
                n->y = hm_slice_height(slice, n->x, n->z);
            }
        }
        float pdx = n->x - player_pos.x, pdz = n->z - player_pos.z;
        if (pdx * pdx + pdz * pdz < 260.0f * 260.0f && v->gpu_npc_count < HM_MAX_NPCS) {
            float walk_ph = (n->patrol_r > 0.1f) ? (time_sec * 3.8f + n->phase) : 0.0f;
            v->gpu_npcs[v->gpu_npc_count++] = (hm_gpu_foe){
                n->x, n->y, n->z, 1.0f, n->yaw,
                n->r, n->g, n->b, 1.0f, 0.0f, 0.0f, 6.0f,
                walk_ph, 0.0f, 0.0f, 0.0f
            };
        }
    }

    /* 3. Nearest interactive station prompt */
    v->near_idx = -1;
    v->prompt[0] = '\0';
    float best_d2 = 20.0f * 20.0f;
    for (int i = 0; i < v->station_count; i++) {
        float dx = player_pos.x - v->stations[i].pos.x;
        float dz = player_pos.z - v->stations[i].pos.z;
        float d2 = dx * dx + dz * dz;
        if (d2 < best_d2) {
            best_d2 = d2;
            v->near_idx = i;
        }
    }
    if (v->near_idx < 0) return;

    const hm_station *st = &v->stations[v->near_idx];
    switch (st->kind) {
        case HM_STATION_INN:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Rest & hear rumours (Full HP · Trophies: %d · Freed: %d)",
                     st->label, sc->dungeons_cleared, v->captives_freed);
            break;
        case HM_STATION_SMITH:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Forge Weapon & Ski Upgrade (%d Gold · Lv.%d)",
                     st->label, 25 + cb->smith_level * 20, cb->smith_level);
            break;
        case HM_STATION_TRADER:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Buy Rare Gear Box (30 Gold · Pack: %d items)",
                     st->label, cb->pack_count);
            break;
        case HM_STATION_CHURCH:
            if (sc->shards >= 3)
                snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Lay 3 Crown Shards to open THE CHURCH CRYPT & wake THE FROST KING!", st->label);
            else
                snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Altar needs 3 Crown Shards (%d/3 from Yetis & Caves)", st->label, sc->shards);
            break;
        case HM_STATION_LODGE:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Cast line through the ice (%d casts left)", st->label, v->fish_casts_left);
            break;
        case HM_STATION_LIFT:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Ride ski lift back to summit (next piste)", st->label);
            break;
        case HM_STATION_BOARD:
            if (v->bounty.active) {
                int cur = (v->bounty.kind == 1) ? sc->tricks_landed : sc->foes_slain;
                int done = cur - v->bounty.start_val;
                if (done >= v->bounty.goal)
                    snprintf(v->prompt, sizeof(v->prompt), "[E] %s — CLAIM BOUNTY: %s (+%d Gold!)", st->label, v->bounty.title, v->bounty.reward_gold);
                else
                    snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Active: %s (%d/%d)", st->label, v->bounty.title, done, v->bounty.goal);
            } else {
                snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Post a Mountain Bounty for bonus Gold!", st->label);
            }
            break;
        case HM_STATION_RACK:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Strap skis on / off (toggle skiing vs on foot)", st->label);
            break;
        default: break;
    }
}

bool hm_village_interact(hm_village_sys *v,
                         hm_score_sys *sc,
                         hm_combat *cb,
                         bool *out_take_lift,
                         bool *out_summon_king,
                         bool *out_enter_crypt,
                         bool *out_toggle_skis) {
    if (out_take_lift) *out_take_lift = false;
    if (out_summon_king) *out_summon_king = false;
    if (out_enter_crypt) *out_enter_crypt = false;
    if (out_toggle_skis) *out_toggle_skis = false;
    if (v->near_idx < 0) return false;

    static const char *RUMOURS[5] = {
        "\"Walk right inside the Inn, Ylva's Stall, or Sigrun's Lodge across the tarn!\"",
        "\"Free captives inside the mountain dungeons — they'll come live here in Threewaters.\"",
        "\"Three Crown Shards on the Church Altar unlock the Crypt & wake the Frost King!\"",
        "\"Find a Forgotten Slope Map from a boss to reveal the hidden backcountry trail.\"",
        "\"Press [Shift+V] in town if you're brave enough to defend Threewaters from a Raid!\""
    };

    const hm_station *st = &v->stations[v->near_idx];
    switch (st->kind) {
        case HM_STATION_INN:
            cb->player_hp = cb->player_max_hp;
            v->fish_casts_left = 3;
            hm_score_banner(sc, "THREEWATERS INN (Rested)", RUMOURS[(v->rumour_idx++) % 5], 4.5f);
            return true;

        case HM_STATION_SMITH: {
            int cost = 25 + cb->smith_level * 20;
            if (sc->gold >= cost) {
                sc->gold -= cost;
                cb->smith_level++;
                hm_combat_recalc_gear(cb);
                hm_score_write_save(sc);
                char sub[128];
                snprintf(sub, sizeof(sub), "Arms honed to Lv.%d (Damage %.0f%%) · %d Gold left", cb->smith_level, cb->damage_mult * 100.0f, sc->gold);
                hm_score_banner(sc, "SMITHY UPGRADE!", sub, 3.2f);
            } else {
                hm_score_banner(sc, "Not Enough Gold", "Slay foes, clear caves, or land tricks for more coin!", 2.4f);
            }
            return true;
        }

        case HM_STATION_TRADER:
            if (sc->gold >= 30) {
                sc->gold -= 30;
                hm_item it = hm_combat_roll_item(cb, true);
                hm_combat_add_item(cb, it);
                hm_score_write_save(sc);
                char sub[128];
                snprintf(sub, sizeof(sub), "Bought %s! (Speed %.0f%% · Dmg %.0f%%)", it.name, cb->speed_mult * 100.0f, cb->damage_mult * 100.0f);
                hm_score_banner(sc, "YLVA'S ALPINE STALL", sub, 3.4f);
            } else {
                hm_score_banner(sc, "Ylva needs 30 Gold", "Come back with more coin from the mountain.", 2.4f);
            }
            return true;

        case HM_STATION_CHURCH:
            if (sc->shards >= 3) {
                sc->shards -= 3;
                hm_score_write_save(sc);
                if (out_summon_king) *out_summon_king = true;
                if (out_enter_crypt) *out_enter_crypt = true;
                hm_score_banner(sc, "THE CHURCH CRYPT OPENS!", "Descend below the altar — and the Frost King awaits above!", 5.0f);
            } else {
                cb->player_hp = cb->player_max_hp;
                hm_score_banner(sc, "Church Blessing (Full HP)", "Gather 3 Crown Shards from Yetis & Mountain Caves.", 3.2f);
            }
            return true;

        case HM_STATION_LODGE:
            if (v->fish_casts_left > 0) {
                v->fish_casts_left--;
                uint32_t r = vrng_next(&v->rng) % 100;
                if (r < 25) {
                    sc->shards++;
                    hm_score_write_save(sc);
                    hm_score_banner(sc, "ICE FISHING: ANCIENT SHARD!", "The tarn gave back a Crown Shard!", 3.5f);
                } else if (r < 60) {
                    hm_item it = hm_combat_roll_item(cb, false);
                    hm_combat_add_item(cb, it);
                    hm_score_banner(sc, "ICE FISHING TREASURE!", it.name, 3.2f);
                } else if (r < 85) {
                    int g = 14 + (int)(r % 24);
                    sc->gold += g;
                    hm_score_write_save(sc);
                    char sub[96];
                    snprintf(sub, sizeof(sub), "Golden Mountain Trout sold for +%d Gold!", g);
                    hm_score_banner(sc, "ICE FISHING CATCH!", sub, 3.0f);
                } else {
                    cb->player_hp = cb->player_max_hp;
                    hm_score_banner(sc, "Hot Cider at the Lodge", "Warmed up to full health (no bite this cast).", 2.8f);
                }
            } else {
                hm_score_banner(sc, "Ice Holes Frozen Over", "Rest at the Inn to warm up for more fishing!", 2.6f);
            }
            return true;

        case HM_STATION_LIFT:
            if (out_take_lift) *out_take_lift = true;
            return true;

        case HM_STATION_BOARD:
            if (v->bounty.active) {
                int cur = (v->bounty.kind == 1) ? sc->tricks_landed : sc->foes_slain;
                if (cur - v->bounty.start_val >= v->bounty.goal) {
                    sc->gold += v->bounty.reward_gold;
                    hm_score_write_save(sc);
                    char sub[96];
                    snprintf(sub, sizeof(sub), "Collected +%d Gold from Threewaters Notice Board!", v->bounty.reward_gold);
                    hm_score_banner(sc, "BOUNTY COMPLETE!", sub, 3.6f);
                    v->bounty.active = false;
                    return true;
                }
                hm_score_banner(sc, v->bounty.title, "Complete this bounty on the slopes and return here for Gold!", 2.8f);
                return true;
            } else {
                int k = v->bounty_cycle % 3;
                v->bounty_cycle++;
                v->bounty.active = true;
                v->bounty.kind = k;
                if (k == 0) {
                    v->bounty.start_val = sc->foes_slain; v->bounty.goal = 3; v->bounty.reward_gold = 60;
                    snprintf(v->bounty.title, sizeof(v->bounty.title), "Hunt 3 Mountain Foes");
                } else if (k == 1) {
                    v->bounty.start_val = sc->tricks_landed; v->bounty.goal = 3; v->bounty.reward_gold = 45;
                    snprintf(v->bounty.title, sizeof(v->bounty.title), "Land 3 Alpine Tricks");
                } else {
                    v->bounty.start_val = sc->foes_slain; v->bounty.goal = 6; v->bounty.reward_gold = 120;
                    snprintf(v->bounty.title, sizeof(v->bounty.title), "Clear 6 Raiders from the Slopes");
                }
                hm_score_banner(sc, "NEW BOUNTY ACCEPTED!", v->bounty.title, 3.2f);
                return true;
            }

        case HM_STATION_RACK:
            if (out_toggle_skis) *out_toggle_skis = true;
            hm_score_banner(sc, "Town Ski Rack", "Switched gear between skis and boots", 2.0f);
            return true;

        default:
            return false;
    }
}
