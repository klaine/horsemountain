#ifndef HM_VILLAGE_H
#define HM_VILLAGE_H

#include <stdbool.h>
#include "hm_combat.h"
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_world.h"

/*
 * Interactive Threewaters Village Stations (`game/slopeTown.ts` port in pure C11):
 *   - Inn (rest, heal, hear mountain rumours, view boss trophies)
 *   - Smithy (upgrade arms & skis for Gold)
 *   - Trader (buy alpine boosts / sell loot)
 *   - Church (lay 3 Crown Shards on the altar to summon the Frost King!)
 *   - Lift Rack (ride the lift back to the summit of the next piste)
 *   - Lake Lodge (warm cider & 3 Ice Fishing casts per visit on the frozen tarn!)
 */

typedef enum {
    HM_STATION_NONE = 0,
    HM_STATION_INN,
    HM_STATION_SMITH,
    HM_STATION_TRADER,
    HM_STATION_CHURCH,
    HM_STATION_LIFT,
    HM_STATION_LODGE
} hm_station_kind;

typedef struct {
    hm_station_kind kind;
    hm_vec3 pos;
    const char *label;
} hm_station;

typedef struct {
    hm_station stations[8];
    int station_count;
    int near_idx;
    int fish_casts_left;
    int rumour_idx;
    char prompt[160];
    uint32_t rng;
} hm_village_sys;

void hm_village_init(hm_village_sys *v, const hm_world *world, const hm_slice *slice);
void hm_village_update(hm_village_sys *v, hm_vec3 player_pos, const hm_score_sys *sc, const hm_combat *cb);

/* Interact with the nearest station ([E]); sets flags if lift ride or Frost King finale is triggered. */
bool hm_village_interact(hm_village_sys *v,
                         hm_score_sys *sc,
                         hm_combat *cb,
                         bool *out_take_lift,
                         bool *out_summon_king);

#endif /* HM_VILLAGE_H */
