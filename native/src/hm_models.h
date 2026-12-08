#ifndef HM_MODELS_H
#define HM_MODELS_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_math.h"

/*
 * High-Poly Skinned 3D Character, Mount, Weapon & Foe Models (pure C11, macOS + iOS):
 *   - Real `.glb` binary loader reading `figures/superhero-male.glb` WITH `JOINTS_0` & `WEIGHTS_0`
 *     mapped onto our 32-bone GPU linear-blend skinning palette (`hm_anim.h`)
 *   - Exact 7-tier `game/slopeArms.ts` Held 3D Weapons (`Sword`, `Pistol`, `Shotgun`, `Flamethrower`,
 *     `Tommy gun`, `Lightning gun`, `Bazooka`)
 *   - Medieval Fantasy Ranger outfit (`src/figures/outfit.ts`) & cambered twin-tip skis (`src/figures/gear.ts`)
 *   - Surface-Nets sculpted organic bay horse with medieval tack (`horseSculpt.ts` + `horseBody.ts`)
 *   - 6 Distinct Sculpted 3D Foe Archetypes matching `game/slopeFoes.ts`:
 *       0 = Orc Raider   1 = Goblin Tea-Tray Sledder   2 = Quadruped Frost Wolf
 *       3 = Alpine Yeti  4 = Crowned Frost King        5 = Frozen Draugr
 *   - Threewaters Villager / Keeper / Captive NPC mesh
 */

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float emissive;
} hm_mesh_vert;

typedef struct {
    hm_mesh_vert *data;
    int count;
    int cap;
} hm_mesh;

/* GPU-skinned vertex for Skier, Walker, Horse, Mounted Rider & Held 3D Weapons (56 bytes). */
typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float emissive;
    float j0, j1;     /* primary & secondary bone indices (0..31) */
    float w0, w1;     /* normalized blend weights */
} hm_skin_vert;

typedef struct {
    hm_skin_vert *data;
    int count;
    int cap;
} hm_skin_mesh;

void hm_mesh_free(hm_mesh *m);
void hm_skin_mesh_free(hm_skin_mesh *m);

/* Build GPU-skinned Alpine Skier (`figures/superhero-male.glb` + Ranger outfit + twin-tip skis). */
void hm_models_build_skier(hm_skin_mesh *out, const char *glb_path);

/* Build GPU-skinned Ski Poles (drawn when unarmed; hidden when holding a weapon, matching `slopeGun.ts`). */
void hm_models_build_poles(hm_skin_mesh *out);

/* Build GPU-skinned On-Foot Adventurer (boots + tunic + belted sword, no skis/poles). */
void hm_models_build_walker(hm_skin_mesh *out, const char *glb_path);

/* Build GPU-skinned Articulated Horse (and optional mounted `.glb` Rider with bridle & reins). */
void hm_models_build_horse(hm_skin_mesh *out, const char *glb_path, bool with_rider);

/* Build GPU-skinned Held 3D Weapon attached to `HM_BONE_FARM_R` (0=Sword..6=Bazooka). */
void hm_models_build_weapon(hm_skin_mesh *out, int weapon_kind, bool mounted);

/* Build GPU-skinned articulated 3D mesh for each of the 6 foe archetypes (0..5) + held enemy weapons! */
void hm_models_build_foe_kind(hm_skin_mesh *out, int kind, const char *glb_path);

/* Build GPU-skinned dressed Threewaters NPC / Townsfolk / Keeper / Captive mesh using `glb_path`. */
void hm_models_build_npc(hm_skin_mesh *out, const char *glb_path);

/* Build sculpted 3D Yeti Launch Spectacle meshes (0=Biplane, 1=UFO Saucer, 2=Minecart, 3=Snowman, 4=Catapult, 5=Boulder). */
void hm_models_build_spectacle(hm_mesh *out, int kind);

/* Build sculpted 60 m Crystalline Blue Ice Ski-Jump Tower & Curved In-Run (`game/slopeIce.ts`). */
void hm_models_build_ice_jump(hm_mesh *out);

/* Build sculpted 3D striped Alpine Parachute Canopy & Rigging Lines (`game/slopeArm.ts`). */
void hm_models_build_parachute(hm_mesh *out);

/* Build sculpted 3D Red Rocket Sled Cart (`game/slopeCart.ts`: runners, red deck, tail rocket engine). */
void hm_models_build_rocket_cart(hm_mesh *out);

/* Build hooded & robed dungeon folk (`game/slopeFolk.ts`: 0=Seated Hermit, 1=Kneeling Captive, 2=Tomb Spirit). */
void hm_models_build_folk(hm_skin_mesh *out, int pose_kind);

#endif /* HM_MODELS_H */
