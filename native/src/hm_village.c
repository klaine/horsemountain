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
    if (v->station_count >= 8) return;
    v->stations[v->station_count++] = (hm_station){ k, pos, label };
}

void hm_village_init(hm_village_sys *v, const hm_world *world, const hm_slice *slice) {
    memset(v, 0, sizeof(*v));
    v->near_idx = -1;
    v->fish_casts_left = 3;
    v->rng = 0x517A710Cu;

    bool has_inn = false, has_church = false, has_smith = false, has_shop = false, has_lodge = false;
    for (int i = 0; i < world->house_count; i++) {
        const hm_house *h = &world->houses[i];
        if (h->role == HM_HOUSE_INN && !has_inn) {
            add_station(v, HM_STATION_INN, hm_v3(h->x, h->y, h->z), "Threewaters Inn");
            has_inn = true;
        } else if (h->role == HM_HOUSE_CHAPEL && !has_church) {
            add_station(v, HM_STATION_CHURCH, hm_v3(h->x, h->y, h->z), "Mountain Church");
            has_church = true;
        } else if (h->role == HM_HOUSE_SMITHY && !has_smith) {
            add_station(v, HM_STATION_SMITH, hm_v3(h->x, h->y, h->z), "Village Smithy");
            has_smith = true;
        } else if (h->role == HM_HOUSE_SHOP && !has_shop) {
            add_station(v, HM_STATION_TRADER, hm_v3(h->x, h->y, h->z), "Ylva's Alpine Stall");
            has_shop = true;
        } else if (h->role == HM_HOUSE_LODGE && !has_lodge) {
            add_station(v, HM_STATION_LODGE, hm_v3(h->x, h->y, h->z), "Lake Lodge & Ice Fishing");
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
}

void hm_village_update(hm_village_sys *v, hm_vec3 player_pos, const hm_score_sys *sc, const hm_combat *cb) {
    v->near_idx = -1;
    v->prompt[0] = '\0';
    float best_d2 = 24.0f * 24.0f;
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
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Rest & hear mountain rumours (Full HP · Trophies: %d caves)", st->label, sc->dungeons_cleared);
            break;
        case HM_STATION_SMITH:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Forge Weapon & Ski Upgrade (%d Gold · Level %d)", st->label, 25 + cb->smith_level * 20, cb->smith_level);
            break;
        case HM_STATION_TRADER:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Buy Wax & Jump Springs (20 Gold · Speed +8%%)", st->label);
            break;
        case HM_STATION_CHURCH:
            if (sc->shards >= 3)
                snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Lay 3 Crown Shards on the Altar to summon THE FROST KING!", st->label);
            else
                snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Altar needs 3 Crown Shards (%d/3 from Yetis & Caves)", st->label, sc->shards);
            break;
        case HM_STATION_LODGE:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Cast line through the ice (%d casts left)", st->label, v->fish_casts_left);
            break;
        case HM_STATION_LIFT:
            snprintf(v->prompt, sizeof(v->prompt), "[E] %s — Ride ski lift back to summit (next piste)", st->label);
            break;
        default: break;
    }
}

bool hm_village_interact(hm_village_sys *v,
                         hm_score_sys *sc,
                         hm_combat *cb,
                         bool *out_take_lift,
                         bool *out_summon_king) {
    if (out_take_lift) *out_take_lift = false;
    if (out_summon_king) *out_summon_king = false;
    if (v->near_idx < 0) return false;

    static const char *RUMOURS[4] = {
        "\"Sigrun keeps the ice-fishing holes open over at the Lake Lodge.\"",
        "\"Halfway down each piste a cave mouth glows — its chest wakes the ice tunnel!\"",
        "\"Three Crown Shards laid at the Church call down the Frost King himself.\"",
        "\"Goblins on tea trays snatch gold off careless riders — blast 'em first!\""
    };

    const hm_station *st = &v->stations[v->near_idx];
    switch (st->kind) {
        case HM_STATION_INN:
            cb->player_hp = cb->player_max_hp;
            v->fish_casts_left = 3;
            hm_score_banner(sc, "THREEWATERS INN (Rested)", RUMOURS[(v->rumour_idx++) % 4], 4.5f);
            return true;

        case HM_STATION_SMITH: {
            int cost = 25 + cb->smith_level * 20;
            if (sc->gold >= cost) {
                sc->gold -= cost;
                cb->smith_level++;
                cb->damage_mult = fminf(3.0f, cb->damage_mult + 0.25f);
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
            if (sc->gold >= 20) {
                sc->gold -= 20;
                cb->speed_mult = fminf(1.55f, cb->speed_mult + 0.08f);
                cb->jump_mult = fminf(1.65f, cb->jump_mult + 0.08f);
                hm_score_write_save(sc);
                hm_score_banner(sc, "ALPINE WAX APPLIED!", "Top speed +8% & Kicker Jump +8%", 3.0f);
            } else {
                hm_score_banner(sc, "Trader needs 20 Gold", "Come back with more coin from the mountain.", 2.4f);
            }
            return true;

        case HM_STATION_CHURCH:
            if (sc->shards >= 3) {
                sc->shards -= 3;
                hm_score_write_save(sc);
                if (out_summon_king) *out_summon_king = true;
                hm_score_banner(sc, "THE FROST KING AWAKENS!", "Ride the lift up — the Season Finale awaits on the slope!", 5.0f);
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
                } else if (r < 75) {
                    int g = 12 + (int)(r % 24);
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

        default:
            return false;
    }
}
