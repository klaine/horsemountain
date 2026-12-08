#ifndef HM_VILLAGE_H
#define HM_VILLAGE_H

#include <stdbool.h>
#include "hm_combat.h"
#include "hm_ghost.h"
#include "hm_math.h"
#include "hm_world.h"

/*
 * Living Threewaters Village (`game/slopeTown.ts` + `game/slopeFolk.ts` port in pure C11):
 *   - Interactive stations: Inn, Smithy, Ylva's Stall, Mountain Church (+ Crypt!), Lift Rack, Lake Lodge
 *   - Walkable interiors (Inn, Shop, Lake Lodge) with cutaway roof (`seeThrough` shader uniform!)
 *   - Animated NPC townsfolk: Keepers behind counters, patrolling villagers & freed dungeon captives
 *   - Triggerable Village Orc Raids on Threewaters Square
 */

#define HM_MAX_NPCS 24

typedef enum {
    HM_STATION_NONE = 0,
    HM_STATION_INN,
    HM_STATION_SMITH,
    HM_STATION_TRADER,
    HM_STATION_CHURCH,
    HM_STATION_LIFT,
    HM_STATION_LODGE,
    HM_STATION_BOARD,  /* Threewaters Bounty Notice Board (`slopeTown.ts`) */
    HM_STATION_RACK    /* Threewaters Ski & Mount Rack (`slopeTown.ts`) */
} hm_station_kind;

typedef struct {
    bool active;
    int  kind;          /* 0=Slay Orcs, 1=Land Tricks, 2=Slay Boss/Yeti */
    int  start_val;
    int  goal;
    int  reward_gold;
    char title[64];
} hm_bounty;

typedef struct {
    hm_station_kind kind;
    hm_vec3 pos;
    const char *label;
} hm_station;

typedef struct {
    bool  active;
    float x, y, z;
    float home_x, home_z;
    float yaw;
    float r, g, b;     /* cloak/tunic tint */
    float patrol_r;    /* 0 = stationary keeper behind counter; >0 = strolling villager */
    float phase;
    const char *name;
} hm_npc;

typedef struct {
    hm_station stations[10];
    int station_count;
    int near_idx;
    int fish_casts_left;
    int rumour_idx;
    int captives_freed;
    hm_bounty bounty;
    int bounty_cycle;
    hm_vec3 board_pos;
    hm_vec3 rack_pos;

    /* Living townsfolk NPCs (rendered using `npcVB` via `foePipe`!) */
    hm_npc npcs[HM_MAX_NPCS];
    int npc_count;
    hm_gpu_foe gpu_npcs[HM_MAX_NPCS];
    int gpu_npc_count;

    /* Active walkable interior cutaway state (`seeThrough.room` in `slopeVillage.ts`) */
    bool  in_interior;
    float room_x, room_z, room_r, room_cut_y;
    hm_house_role room_role;

    char prompt[160];
    uint32_t rng;
} hm_village_sys;

void hm_village_init(hm_village_sys *v, const hm_world *world, const hm_slice *slice);
void hm_village_add_freed_captive(hm_village_sys *v, const hm_world *world, const hm_slice *slice);

void hm_village_update(hm_village_sys *v,
                       const hm_world *world,
                       const hm_slice *slice,
                       hm_vec3 player_pos,
                       const hm_score_sys *sc,
                       const hm_combat *cb,
                       float dt,
                       float time_sec);

bool hm_village_interact(hm_village_sys *v,
                         hm_score_sys *sc,
                         hm_combat *cb,
                         bool *out_take_lift,
                         bool *out_summon_king,
                         bool *out_enter_crypt,
                         bool *out_toggle_skis);

#endif /* HM_VILLAGE_H */
