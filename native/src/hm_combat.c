#include "hm_combat.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static inline uint32_t crng_next(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static inline float crng_f(uint32_t *s) {
    return (float)(crng_next(s) & 0x00FFFFFFu) / 16777216.0f;
}

const char *hm_weapon_name(hm_weapon_kind w) {
    switch (w) {
        case HM_WEAP_TOMMY:  return "Tommy Gun";
        case HM_WEAP_BOLT:   return "Frost Crossbow";
        case HM_WEAP_FLAME:  return "Dragon Flamer";
        case HM_WEAP_ROCKET: return "Avalanche Rocket";
        case HM_WEAP_SWORD:  return "Runed Greatsword";
        default:             return "Arms";
    }
}

void hm_combat_init(hm_combat *c) {
    memset(c, 0, sizeof(*c));
    c->enabled = true; /* Ready for Orc Hunt right away (toggle with O) */
    c->weapon = HM_WEAP_TOMMY;
    c->locked_idx = -1;
    c->player_hp = 100.0f;
    c->player_max_hp = 100.0f;
    c->speed_mult = 1.0f;
    c->damage_mult = 1.0f;
    c->jump_mult = 1.0f;
    c->rng = 0x0EC5A123u;
}

static void spawn_foe_at(hm_combat *c, const hm_slice *slice, hm_foe_kind kind, float x, float z, float heading) {
    int slot = -1;
    for (int i = 0; i < HM_MAX_FOES; i++) {
        if (!c->foes[i].alive) { slot = i; break; }
    }
    if (slot < 0) return;

    hm_foe f;
    memset(&f, 0, sizeof(f));
    f.alive = true;
    f.kind = kind;
    f.x = x;
    f.z = z;
    f.y = hm_slice_height(slice, x, z);
    f.heading = heading;
    f.anim_phase = crng_f(&c->rng) * 6.28f;

    switch (kind) {
        case HM_FOE_ORC:
            f.max_hp = 45.0f; f.scale = 1.25f; break;
        case HM_FOE_GOBLIN_SLED:
            f.max_hp = 30.0f; f.scale = 0.85f; break;
        case HM_FOE_WOLF:
            f.max_hp = 35.0f; f.scale = 0.95f; break;
        case HM_FOE_YETI:
            f.max_hp = 165.0f; f.scale = 2.45f; break;
        case HM_FOE_FROST_KING:
            f.max_hp = 520.0f; f.scale = 3.80f; break;
    }
    f.hp = f.max_hp;
    c->foes[slot] = f;
}

void hm_combat_populate_run(hm_combat *c, const hm_slice *slice, int run_idx, bool spawn_king) {
    memset(c->foes, 0, sizeof(c->foes));
    memset(c->projs, 0, sizeof(c->projs));
    memset(c->loot, 0, sizeof(c->loot));
    c->locked_idx = -1;
    c->player_hp = c->player_max_hp;

    if (run_idx < 0 || run_idx >= slice->run_count) return;
    const hm_run *r = &slice->runs[run_idx];

    /* Scatter Orc warbands, Goblin sledders, Frost Wolves & Yetis along the piste */
    for (int k = 28; k < r->count - 35; k += 22) {
        hm_vec2 p0 = r->points[k];
        hm_vec2 p1 = r->points[k + 1];
        float dx = p1.x - p0.x, dz = p1.y - p0.y;
        float seg = sqrtf(dx * dx + dz * dz);
        if (seg < 1e-4f) continue;
        float tx = dx / seg, tz = dz / seg;
        float lx = tz, lz = -tx;
        float hdg = atan2f(tx, tz);

        float roll = crng_f(&c->rng);
        if (roll < 0.42f) {
            /* Orc patrol (2-3 raiders) */
            int n = 2 + (crng_f(&c->rng) > 0.5f ? 1 : 0);
            for (int m = 0; m < n; m++) {
                float lat = (crng_f(&c->rng) - 0.5f) * 18.0f;
                float fwd = (crng_f(&c->rng) - 0.5f) * 14.0f;
                spawn_foe_at(c, slice, HM_FOE_ORC, p0.x + lx * lat + tx * fwd, p0.y + lz * lat + tz * fwd, hdg + 3.14f);
            }
        } else if (roll < 0.65f) {
            /* Goblin tea-tray sledder zooming downhill */
            float lat = (crng_f(&c->rng) - 0.5f) * 10.0f;
            spawn_foe_at(c, slice, HM_FOE_GOBLIN_SLED, p0.x + lx * lat, p0.y + lz * lat, hdg);
        } else if (roll < 0.86f) {
            /* Frost Wolf pair */
            for (int m = 0; m < 2; m++) {
                float lat = (m == 0 ? -6.5f : 6.5f);
                spawn_foe_at(c, slice, HM_FOE_WOLF, p0.x + lx * lat, p0.y + lz * lat, hdg);
            }
        } else {
            /* Towering Yeti in the run */
            spawn_foe_at(c, slice, HM_FOE_YETI, p0.x, p0.y, hdg + 3.14f);
        }
    }

    /* Spawn the Frost King finale boss if due (or summoned via J) */
    if (spawn_king && r->count > 60) {
        int bk = r->count / 3;
        hm_vec2 p = r->points[bk];
        hm_vec2 p1 = r->points[bk + 1];
        spawn_foe_at(c, slice, HM_FOE_FROST_KING, p.x, p.y, atan2f(p1.x - p.x, p1.y - p.y) + 3.14f);
    }
}

void hm_combat_spawn_boss(hm_combat *c, const hm_slice *slice, hm_vec3 ahead_pos, hm_foe_kind kind) {
    spawn_foe_at(c, slice, kind, ahead_pos.x, ahead_pos.z, 0.0f);
}

void hm_combat_cycle_target(hm_combat *c, hm_vec3 player_pos) {
    int start = c->locked_idx >= 0 ? c->locked_idx + 1 : 0;
    for (int step = 0; step < HM_MAX_FOES; step++) {
        int i = (start + step) % HM_MAX_FOES;
        if (!c->foes[i].alive || c->foes[i].launched) continue;
        float dx = c->foes[i].x - player_pos.x, dz = c->foes[i].z - player_pos.z;
        if (dx * dx + dz * dz < 140.0f * 140.0f) {
            c->locked_idx = i;
            return;
        }
    }
    c->locked_idx = -1;
}

void hm_combat_cycle_weapon(hm_combat *c) {
    c->weapon = (hm_weapon_kind)((c->weapon + 1) % HM_WEAP_COUNT);
}

static void drop_loot(hm_combat *c, hm_vec3 pos, bool is_boss) {
    int slot = -1;
    for (int i = 0; i < HM_MAX_LOOT; i++) {
        if (!c->loot[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    float r = crng_f(&c->rng);
    int rarity = is_boss ? (r > 0.4f ? 3 : 2) : (r > 0.88f ? 3 : (r > 0.62f ? 2 : (r > 0.28f ? 1 : 0)));
    int gear_slot = (int)(crng_next(&c->rng) % 4);
    static const char *rar_names[4] = { "Iron", "Alpine", "Glacier", "Ancient" };
    static const char *slot_names[4] = { "Carving Skis", "Mountain Boots", "Runed Arms", "Wolf Cloak" };

    hm_loot_drop d;
    memset(&d, 0, sizeof(d));
    d.active = true;
    d.rarity = rarity;
    d.slot = gear_slot;
    d.x = pos.x;
    d.y = pos.y + 1.2f;
    d.z = pos.z;
    d.vy = 5.5f;
    snprintf(d.name, sizeof(d.name), "%s %s", rar_names[rarity], slot_names[gear_slot]);
    c->loot[slot] = d;
}

static void damage_foe(hm_combat *c, hm_score_sys *sc, int idx, float dmg, hm_vec3 hit_dir, bool *out_hit_snd) {
    hm_foe *f = &c->foes[idx];
    if (!f->alive || f->launched) return;
    f->hp -= dmg * c->damage_mult;
    f->hit_flash = 1.0f;
    if (out_hit_snd) *out_hit_snd = true;

    if (f->hp <= 0.0f) {
        sc->foes_slain++;
        bool boss = (f->kind == HM_FOE_YETI || f->kind == HM_FOE_FROST_KING);
        int pts = f->kind == HM_FOE_FROST_KING ? 5000 : (f->kind == HM_FOE_YETI ? 1200 : 320);
        int gold = f->kind == HM_FOE_FROST_KING ? 150 : (f->kind == HM_FOE_YETI ? 45 : (f->kind == HM_FOE_GOBLIN_SLED ? 24 : 10));
        sc->gold += gold;

        if (f->kind == HM_FOE_FROST_KING) {
            sc->season_won = true;
            hm_score_banner(sc, "THE FROST KING FALLS!", "Season Won!  +5000 pts  ·  +150 Gold", 6.0f);
            hm_score_write_save(sc);
        } else if (f->kind == HM_FOE_YETI) {
            sc->shards++;
            char sub[128];
            snprintf(sub, sizeof(sub), "+%d pts · +%d Gold · Crown Shard (%d/3)", pts, gold, sc->shards);
            hm_score_banner(sc, "YETI LAUNCHED!", sub, 3.0f);
            hm_score_write_save(sc);
        } else {
            const char *nm = f->kind == HM_FOE_GOBLIN_SLED ? "Goblin Sledder Down!"
                           : (f->kind == HM_FOE_WOLF ? "Frost Wolf Slain" : "Orc Raider Slain");
            hm_score_add_points(sc, pts, 0.5f, nm);
        }

        if (boss || crng_f(&c->rng) < 0.38f) {
            drop_loot(c, hm_v3(f->x, f->y, f->z), boss);
        }

        if (boss) {
            /* Launch Yeti/Boss dramatically off the mountain! */
            f->launched = true;
            f->vx = hit_dir.x * 28.0f;
            f->vy = 24.0f;
            f->vz = hit_dir.z * 28.0f;
        } else {
            f->alive = false;
        }
        if (c->locked_idx == idx) c->locked_idx = -1;
    }
}

void hm_combat_step(hm_combat *c,
                    const hm_slice *slice,
                    hm_score_sys *sc,
                    hm_vec3 player_pos,
                    float player_heading,
                    float player_speed,
                    bool fire_held,
                    float dt,
                    bool *out_shot_snd,
                    bool *out_boom_snd,
                    bool *out_hit_snd,
                    bool *out_loot_snd) {
    if (out_shot_snd) *out_shot_snd = false;
    if (out_boom_snd) *out_boom_snd = false;
    if (out_hit_snd)  *out_hit_snd  = false;
    if (out_loot_snd) *out_loot_snd = false;

    c->gpu_foe_count = 0;
    c->gpu_orb_count = 0;
    if (c->hurt_flash > 0.0f) c->hurt_flash = fmaxf(0.0f, c->hurt_flash - dt * 2.5f);
    if (!c->enabled) return;

    if (c->fire_cd > 0.0f) c->fire_cd -= dt;

    /* 1. Auto-acquire nearest foe ahead if no active lock */
    hm_vec3 p_fwd = hm_v3(sinf(player_heading), 0.0f, cosf(player_heading));
    if (c->locked_idx >= 0) {
        hm_foe *lf = &c->foes[c->locked_idx];
        float dx = lf->x - player_pos.x, dz = lf->z - player_pos.z;
        if (!lf->alive || lf->launched || dx * dx + dz * dz > 165.0f * 165.0f) {
            c->locked_idx = -1;
        }
    }
    if (c->locked_idx < 0) {
        float best_score = 1e9f;
        for (int i = 0; i < HM_MAX_FOES; i++) {
            const hm_foe *f = &c->foes[i];
            if (!f->alive || f->launched) continue;
            float dx = f->x - player_pos.x, dz = f->z - player_pos.z;
            float d = sqrtf(dx * dx + dz * dz);
            if (d > 125.0f || d < 1.0f) continue;
            float ahead = (dx * p_fwd.x + dz * p_fwd.z) / d;
            if (ahead < 0.15f) continue;
            float score = d * (1.35f - ahead);
            if (score < best_score) { best_score = score; c->locked_idx = i; }
        }
    }

    /* 2. Weapon Firing */
    if (fire_held && c->fire_cd <= 0.0f) {
        hm_vec3 aim = p_fwd;
        if (c->locked_idx >= 0) {
            const hm_foe *lf = &c->foes[c->locked_idx];
            aim = hm_v3_norm(hm_v3(lf->x - player_pos.x, (lf->y + lf->scale * 0.9f) - (player_pos.y + 1.4f), lf->z - player_pos.z));
        }

        if (c->weapon == HM_WEAP_SWORD) {
            c->fire_cd = 0.34f;
            if (out_shot_snd) *out_shot_snd = true;
            for (int i = 0; i < HM_MAX_FOES; i++) {
                if (!c->foes[i].alive || c->foes[i].launched) continue;
                float dx = c->foes[i].x - player_pos.x, dz = c->foes[i].z - player_pos.z;
                if (dx * dx + dz * dz < 11.5f * 11.5f) {
                    damage_foe(c, sc, i, 58.0f, aim, out_hit_snd);
                }
            }
        } else {
            int pslot = -1;
            for (int i = 0; i < HM_MAX_PROJS; i++) {
                if (!c->projs[i].active) { pslot = i; break; }
            }
            if (pslot >= 0) {
                hm_proj pr;
                memset(&pr, 0, sizeof(pr));
                pr.active = true;
                pr.kind = c->weapon;
                pr.x = player_pos.x + p_fwd.x * 1.1f;
                pr.y = player_pos.y + 1.45f;
                pr.z = player_pos.z + p_fwd.z * 1.1f;

                float spd = 95.0f;
                switch (c->weapon) {
                    case HM_WEAP_TOMMY:
                        c->fire_cd = 0.11f; spd = 115.0f; pr.damage = 22.0f; pr.radius = 0.25f; pr.life = 1.6f; break;
                    case HM_WEAP_BOLT:
                        c->fire_cd = 0.36f; spd = 135.0f; pr.damage = 64.0f; pr.radius = 0.35f; pr.life = 2.0f; break;
                    case HM_WEAP_FLAME:
                        c->fire_cd = 0.055f; spd = 42.0f + player_speed; pr.damage = 16.0f; pr.radius = 0.85f; pr.life = 0.65f; break;
                    case HM_WEAP_ROCKET:
                        c->fire_cd = 0.72f; spd = 72.0f + player_speed; pr.damage = 115.0f; pr.radius = 0.55f; pr.life = 2.8f; break;
                    default: break;
                }
                pr.vx = aim.x * spd;
                pr.vy = aim.y * spd;
                pr.vz = aim.z * spd;
                c->projs[pslot] = pr;
                if (out_shot_snd) *out_shot_snd = true;
            }
        }
    }

    /* 3. Update Foes AI & Kinematics */
    for (int i = 0; i < HM_MAX_FOES; i++) {
        hm_foe *f = &c->foes[i];
        if (!f->alive) continue;
        if (f->hit_flash > 0.0f) f->hit_flash = fmaxf(0.0f, f->hit_flash - dt * 5.0f);
        f->anim_phase += dt * 4.5f;

        if (f->launched) {
            f->x += f->vx * dt;
            f->y += f->vy * dt;
            f->z += f->vz * dt;
            f->vy -= 14.0f * dt;
            f->heading += 8.0f * dt;
            if (f->y < hm_slice_height(slice, f->x, f->z) - 25.0f || f->vy < -45.0f) {
                f->alive = false;
            }
        } else {
            float dx = player_pos.x - f->x, dz = player_pos.z - f->z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 130.0f) {
                if (f->kind == HM_FOE_GOBLIN_SLED) {
                    /* Zooms downhill slightly faster than average skier */
                    float spd = 16.5f;
                    f->x += sinf(f->heading) * spd * dt;
                    f->z += cosf(f->heading) * spd * dt;
                    f->y = hm_slice_height(slice, f->x, f->z);
                } else {
                    float chase_spd = f->kind == HM_FOE_WOLF ? 13.5f
                                    : (f->kind == HM_FOE_ORC ? 5.5f : (f->kind == HM_FOE_YETI ? 4.8f : 3.2f));
                    if (dist > 2.2f && dist < 85.0f) {
                        f->heading = atan2f(dx, dz);
                        f->x += (dx / dist) * chase_spd * dt;
                        f->z += (dz / dist) * chase_spd * dt;
                        f->y = hm_slice_height(slice, f->x, f->z);
                    }
                    /* Frost King hurls ice boulders toward the skier! */
                    if (f->kind == HM_FOE_FROST_KING && dist < 110.0f) {
                        f->attack_cd -= dt;
                        if (f->attack_cd <= 0.0f) {
                            f->attack_cd = 2.6f;
                            for (int p = 0; p < HM_MAX_PROJS; p++) {
                                if (!c->projs[p].active) {
                                    hm_vec3 d3 = hm_v3_norm(hm_v3(dx, (player_pos.y + 1.0f) - (f->y + 4.5f), dz));
                                    c->projs[p] = (hm_proj){ true, true, HM_WEAP_ROCKET,
                                        f->x, f->y + 4.5f, f->z, d3.x * 38.0f, d3.y * 38.0f, d3.z * 38.0f, 3.2f, 1.1f, 18.0f };
                                    break;
                                }
                            }
                        }
                    }
                }

                /* Close collision with player */
                if (dist < f->scale + 1.1f && f->attack_cd <= 0.0f) {
                    f->attack_cd = 1.4f;
                    if (f->kind == HM_FOE_GOBLIN_SLED && sc->gold >= 5) {
                        sc->gold -= 5;
                        hm_score_banner(sc, "Goblin Snatched 5 Gold!", "Shoot it down to reclaim your coin", 2.0f);
                    } else {
                        c->player_hp = fmaxf(0.0f, c->player_hp - 12.0f);
                        c->hurt_flash = 1.0f;
                    }
                } else if (f->kind != HM_FOE_FROST_KING && f->attack_cd > 0.0f) {
                    f->attack_cd -= dt;
                }
            }
        }

        /* Emit to GPU if within render range */
        float cdx = f->x - player_pos.x, cdz = f->z - player_pos.z;
        if (cdx * cdx + cdz * cdz < 420.0f * 420.0f && c->gpu_foe_count < HM_MAX_FOES) {
            float r = 0.25f, g = 0.56f, b = 0.22f; /* Orc green */
            if (f->kind == HM_FOE_GOBLIN_SLED) { r = 0.58f; g = 0.72f; b = 0.18f; }
            else if (f->kind == HM_FOE_WOLF)   { r = 0.52f; g = 0.56f; b = 0.62f; }
            else if (f->kind == HM_FOE_YETI)   { r = 0.86f; g = 0.90f; b = 0.96f; }
            else if (f->kind == HM_FOE_FROST_KING) { r = 0.24f; g = 0.72f; b = 0.98f; }

            c->gpu_foes[c->gpu_foe_count++] = (hm_gpu_foe){
                f->x, f->y, f->z, f->scale, f->heading,
                r, g, b, hm_clampf(f->hp / fmaxf(f->max_hp, 1.0f), 0.0f, 1.0f),
                f->hit_flash, (i == c->locked_idx) ? 1.0f : 0.0f, (float)f->kind
            };
        }
    }

    /* 4. Update Projectiles & Collisions */
    for (int i = 0; i < HM_MAX_PROJS; i++) {
        hm_proj *pr = &c->projs[i];
        if (!pr->active) continue;
        pr->life -= dt;
        if (pr->life <= 0.0f) { pr->active = false; continue; }

        pr->x += pr->vx * dt;
        pr->y += pr->vy * dt;
        pr->z += pr->vz * dt;
        if (pr->kind == HM_WEAP_FLAME) pr->vy += 2.2f * dt;

        float gh = hm_slice_height(slice, pr->x, pr->z);
        bool hit_ground = (pr->y <= gh);
        bool exploded = false;

        if (!pr->from_foe) {
            for (int fi = 0; fi < HM_MAX_FOES; fi++) {
                hm_foe *f = &c->foes[fi];
                if (!f->alive || f->launched) continue;
                float dx = pr->x - f->x, dy = pr->y - (f->y + f->scale * 0.9f), dz = pr->z - f->z;
                float hit_r = f->scale * 1.15f + pr->radius;
                if (dx * dx + dy * dy + dz * dz <= hit_r * hit_r) {
                    if (pr->kind == HM_WEAP_ROCKET) {
                        exploded = true;
                    } else {
                        damage_foe(c, sc, fi, pr->damage, hm_v3_norm(hm_v3(pr->vx, 0.0f, pr->vz)), out_hit_snd);
                        pr->active = false;
                    }
                    break;
                }
            }
        } else {
            float dx = pr->x - player_pos.x, dz = pr->z - player_pos.z;
            if (dx * dx + dz * dz < 2.5f * 2.5f && fabsf(pr->y - (player_pos.y + 1.0f)) < 2.2f) {
                c->player_hp = fmaxf(0.0f, c->player_hp - pr->damage);
                c->hurt_flash = 1.0f;
                pr->active = false;
            }
        }

        if (exploded || (hit_ground && pr->kind == HM_WEAP_ROCKET && !pr->from_foe)) {
            if (out_boom_snd) *out_boom_snd = true;
            for (int fi = 0; fi < HM_MAX_FOES; fi++) {
                hm_foe *f = &c->foes[fi];
                if (!f->alive || f->launched) continue;
                float dx = f->x - pr->x, dz = f->z - pr->z;
                if (dx * dx + dz * dz < 14.0f * 14.0f) {
                    damage_foe(c, sc, fi, pr->damage, hm_v3_norm(hm_v3(dx, 0.0f, dz)), out_hit_snd);
                }
            }
            pr->active = false;
        } else if (hit_ground) {
            pr->active = false;
        }

        if (pr->active && c->gpu_orb_count < HM_MAX_PROJS + HM_MAX_LOOT) {
            float r = 1.0f, g = 0.88f, b = 0.35f;
            if (pr->from_foe)              { r = 0.45f; g = 0.88f; b = 1.0f; }
            else if (pr->kind == HM_WEAP_BOLT)   { r = 0.35f; g = 0.92f; b = 1.0f; }
            else if (pr->kind == HM_WEAP_FLAME)  { r = 1.0f; g = 0.42f; b = 0.08f; }
            else if (pr->kind == HM_WEAP_ROCKET) { r = 1.0f; g = 0.25f; b = 0.12f; }
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ pr->x, pr->y, pr->z, pr->radius * 1.4f, r, g, b, 1.5f };
        }
    }

    /* 5. Update Magnetic Loot Drops */
    for (int i = 0; i < HM_MAX_LOOT; i++) {
        hm_loot_drop *l = &c->loot[i];
        if (!l->active) continue;
        l->age += dt;
        float gh = hm_slice_height(slice, l->x, l->z) + 0.9f;
        l->y += l->vy * dt;
        l->vy -= 12.0f * dt;
        if (l->y < gh) { l->y = gh; l->vy = 0.0f; }

        /* Magnetic pull toward player */
        float dx = player_pos.x - l->x, dz = player_pos.z - l->z;
        float d = sqrtf(dx * dx + dz * dz);
        if (d < 22.0f && d > 0.1f) {
            float pull = (26.0f - d) * 1.5f;
            l->x += (dx / d) * pull * dt;
            l->z += (dz / d) * pull * dt;
        }
        if (d < 2.6f) {
            l->active = false;
            c->items_found++;
            snprintf(c->last_loot, sizeof(c->last_loot), "%s", l->name);
            float boost = 0.04f + (float)l->rarity * 0.045f;
            if (l->slot == 0) c->speed_mult  = fminf(1.45f, c->speed_mult + boost);
            else if (l->slot == 1) c->jump_mult   = fminf(1.55f, c->jump_mult + boost);
            else if (l->slot == 2) c->damage_mult = fminf(2.50f, c->damage_mult + boost * 1.8f);
            else c->player_hp = c->player_max_hp;

            char sub[128];
            snprintf(sub, sizeof(sub), "Equipped %s  (Spd %.0f%% · Dmg %.0f%%)",
                     l->name, c->speed_mult * 100.0f, c->damage_mult * 100.0f);
            hm_score_banner(sc, "LOOT FOUND!", sub, 2.8f);
            if (out_loot_snd) *out_loot_snd = true;
            continue;
        }

        if (c->gpu_orb_count < HM_MAX_PROJS + HM_MAX_LOOT) {
            static const float rcol[4][3] = {
                { 0.92f, 0.94f, 0.98f }, /* Common */
                { 0.25f, 0.92f, 0.45f }, /* Uncommon */
                { 0.28f, 0.62f, 1.00f }, /* Rare */
                { 1.00f, 0.78f, 0.18f }  /* Ancient */
            };
            float bob = sinf(l->age * 3.8f) * 0.25f;
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
                l->x, l->y + bob, l->z, 0.65f,
                rcol[l->rarity][0], rcol[l->rarity][1], rcol[l->rarity][2], 1.8f
            };
        }
    }
}
