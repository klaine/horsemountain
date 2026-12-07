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

static inline int crng_d(uint32_t *s, int sides) {
    return 1 + (int)(crng_next(s) % (uint32_t)sides);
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

void hm_combat_recalc_gear(hm_combat *c) {
    float sm = 1.0f, dm = 1.0f + (float)c->smith_level * 0.25f, jm = 1.0f, wd = 0.0f;
    for (int slot = 0; slot < 5; slot++) {
        int idx = c->equipped[slot];
        if (idx >= 0 && idx < c->pack_count && c->pack[idx].valid) {
            sm += c->pack[idx].speed_bonus;
            dm += c->pack[idx].dmg_bonus;
            jm += c->pack[idx].jump_bonus;
            wd += c->pack[idx].ward_bonus;
        }
    }
    c->speed_mult  = hm_clampf(sm, 1.0f, 1.65f);
    c->damage_mult = hm_clampf(dm, 1.0f, 3.50f);
    c->jump_mult   = hm_clampf(jm, 1.0f, 1.75f);
    c->ward_shield = hm_clampf(wd, 0.0f, 0.55f);
}

bool hm_combat_equip_item(hm_combat *c, int pack_idx) {
    if (pack_idx < 0 || pack_idx >= c->pack_count || !c->pack[pack_idx].valid) return false;
    int slot = c->pack[pack_idx].slot;
    if (slot < 0 || slot >= 5) return false;
    c->equipped[slot] = pack_idx;
    hm_combat_recalc_gear(c);
    return true;
}

hm_item hm_combat_roll_item(hm_combat *c, bool is_boss) {
    float r = crng_f(&c->rng);
    int rarity = is_boss ? (r > 0.35f ? 3 : 2) : (r > 0.88f ? 3 : (r > 0.62f ? 2 : (r > 0.28f ? 1 : 0)));
    int slot = (int)(crng_next(&c->rng) % 5);
    static const char *rar_names[4] = { "Iron", "Alpine", "Glacier", "Ancient" };
    static const char *slot_names[5] = { "Carving Skis", "Mountain Boots", "Runed Arms", "Wolf Cloak", "Ward Ring" };

    hm_item it;
    memset(&it, 0, sizeof(it));
    it.valid = true;
    it.rarity = rarity;
    it.slot = slot;
    float tier = 1.0f + (float)rarity * 0.75f;
    if (slot == 0) it.speed_bonus = 0.05f * tier;
    else if (slot == 1) it.jump_bonus = 0.06f * tier;
    else if (slot == 2) it.dmg_bonus = 0.14f * tier;
    else if (slot == 3) { it.speed_bonus = 0.03f * tier; it.ward_bonus = 0.06f * tier; }
    else it.ward_bonus = 0.10f * tier;
    if (is_boss && !c->has_forgotten_map && crng_f(&c->rng) < 0.5f) {
        it.is_map = true;
        snprintf(it.name, sizeof(it.name), "Forgotten Slope Map (%s)", rar_names[rarity]);
    } else {
        snprintf(it.name, sizeof(it.name), "%s %s", rar_names[rarity], slot_names[slot]);
    }
    return it;
}

bool hm_combat_add_item(hm_combat *c, hm_item it) {
    if (!it.valid) return false;
    if (it.is_map) c->has_forgotten_map = true;
    int idx = c->pack_count;
    if (idx >= HM_PACK_MAX) {
        /* Replace lowest-rarity unequipped item */
        int worst = -1, worst_r = 99;
        for (int i = 0; i < HM_PACK_MAX; i++) {
            bool eq = false;
            for (int s = 0; s < 5; s++) if (c->equipped[s] == i) eq = true;
            if (!eq && c->pack[i].rarity < worst_r) { worst_r = c->pack[i].rarity; worst = i; }
        }
        if (worst < 0) return false;
        idx = worst;
    } else {
        c->pack_count++;
    }
    c->pack[idx] = it;
    c->items_found++;
    snprintf(c->last_loot, sizeof(c->last_loot), "%s", it.name);
    /* Auto-equip if slot empty or strictly higher rarity */
    int cur = c->equipped[it.slot];
    if (cur < 0 || c->pack[cur].rarity < it.rarity) {
        c->equipped[it.slot] = idx;
    }
    hm_combat_recalc_gear(c);
    return true;
}

void hm_combat_init(hm_combat *c) {
    memset(c, 0, sizeof(*c));
    c->enabled = false;
    c->weapon = HM_WEAP_TOMMY;
    c->locked_idx = -1;
    c->player_hp = 100.0f;
    c->player_max_hp = 100.0f;
    for (int i = 0; i < 5; i++) c->equipped[i] = -1;
    c->rng = 0x0EC5A123u;
    hm_combat_recalc_gear(c);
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
    f.x = x; f.z = z;
    f.y = hm_slice_height(slice, x, z);
    f.heading = heading;
    f.anim_phase = crng_f(&c->rng) * 6.28f;
    f.bloody = true;

    switch (kind) {
        case HM_FOE_ORC:
            f.max_hp = 48.0f; f.scale = 1.12f; f.guard_ac = 11; break;
        case HM_FOE_GOBLIN_SLED:
            f.max_hp = 32.0f; f.scale = 0.88f; f.guard_ac = 13; break;
        case HM_FOE_WOLF:
            f.max_hp = 38.0f; f.scale = 1.08f; f.guard_ac = 14; break;
        case HM_FOE_DRAUGR:
            f.max_hp = 72.0f; f.scale = 1.10f; f.guard_ac = 10; f.bloody = false; break;
        case HM_FOE_YETI:
            f.max_hp = 185.0f; f.scale = 1.95f; f.guard_ac = 12; break;
        case HM_FOE_FROST_KING:
            f.max_hp = 540.0f; f.scale = 2.45f; f.guard_ac = 14; f.bloody = false; f.spire_cd = 2.4f; break;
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

    for (int k = 28; k < r->count - 35; k += 22) {
        hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
        float dx = p1.x - p0.x, dz = p1.y - p0.y;
        float seg = sqrtf(dx * dx + dz * dz);
        if (seg < 1e-4f) continue;
        float tx = dx / seg, tz = dz / seg;
        float lx = tz, lz = -tx;
        float hdg = atan2f(tx, tz);

        float roll = crng_f(&c->rng);
        if (roll < 0.34f) {
            int n = 2 + (crng_f(&c->rng) > 0.5f ? 1 : 0);
            for (int m = 0; m < n; m++) {
                float lat = (crng_f(&c->rng) - 0.5f) * 18.0f;
                float fwd = (crng_f(&c->rng) - 0.5f) * 14.0f;
                spawn_foe_at(c, slice, HM_FOE_ORC, p0.x + lx * lat + tx * fwd, p0.y + lz * lat + tz * fwd, hdg + 3.14f);
            }
        } else if (roll < 0.54f) {
            float lat = (crng_f(&c->rng) - 0.5f) * 10.0f;
            spawn_foe_at(c, slice, HM_FOE_GOBLIN_SLED, p0.x + lx * lat, p0.y + lz * lat, hdg);
        } else if (roll < 0.72f) {
            for (int m = 0; m < 2; m++) {
                float lat = (m == 0 ? -6.5f : 6.5f);
                spawn_foe_at(c, slice, HM_FOE_WOLF, p0.x + lx * lat, p0.y + lz * lat, hdg);
            }
        } else if (roll < 0.87f) {
            /* Frozen Draugr shambling pack (`slopeFoes.ts`) */
            for (int m = 0; m < 2; m++) {
                float lat = (m == 0 ? -4.5f : 4.5f);
                spawn_foe_at(c, slice, HM_FOE_DRAUGR, p0.x + lx * lat, p0.y + lz * lat, hdg + 3.14f);
            }
        } else {
            spawn_foe_at(c, slice, HM_FOE_YETI, p0.x, p0.y, hdg + 3.14f);
        }
    }

    if (spawn_king && r->count > 60) {
        int bk = r->count / 3;
        hm_vec2 p = r->points[bk], p1 = r->points[bk + 1];
        spawn_foe_at(c, slice, HM_FOE_FROST_KING, p.x, p.y, atan2f(p1.x - p.x, p1.y - p.y) + 3.14f);
    }
}

void hm_combat_spawn_boss(hm_combat *c, const hm_slice *slice, hm_vec3 ahead_pos, hm_foe_kind kind) {
    spawn_foe_at(c, slice, kind, ahead_pos.x, ahead_pos.z, 0.0f);
}

void hm_combat_spawn_raid(hm_combat *c, const hm_slice *slice, hm_vec3 square_pos) {
    c->enabled = true;
    for (int i = 0; i < 8; i++) {
        float ang = (float)i * (6.2831853f / 8.0f);
        float r = 24.0f + (float)(i % 3) * 6.0f;
        hm_foe_kind k = (i == 0) ? HM_FOE_YETI : ((i % 3 == 0) ? HM_FOE_DRAUGR : HM_FOE_ORC);
        spawn_foe_at(c, slice, k, square_pos.x + cosf(ang) * r, square_pos.z + sinf(ang) * r, ang + 3.14159f);
    }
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

    hm_loot_drop d;
    memset(&d, 0, sizeof(d));
    d.active = true;
    d.item = hm_combat_roll_item(c, is_boss);
    d.x = pos.x; d.y = pos.y + 1.2f; d.z = pos.z; d.vy = 5.5f;
    c->loot[slot] = d;
}

static void damage_foe(hm_combat *c, hm_score_sys *sc, hm_spectacle_sys *spec,
                       int idx, float base_dmg, hm_vec3 hit_dir, bool *out_hit_snd) {
    hm_foe *f = &c->foes[idx];
    if (!f->alive || f->launched) return;

    /* Real d20 Attack vs Guard Roll (`slopeDice.ts`)! */
    int d20 = crng_d(&c->rng, 20);
    int skill = 4 + c->smith_level;
    bool crit = (d20 == 20);
    bool hit = crit || (d20 + skill >= f->guard_ac);
    if (!hit) {
        snprintf(c->last_roll, sizeof(c->last_roll), "d20(%d)+%d vs Guard %d -> GLANCE", d20, skill, f->guard_ac);
        base_dmg *= 0.35f; /* glancing hit so action stays snappy */
    } else {
        if (crit) base_dmg *= 2.0f;
        snprintf(c->last_roll, sizeof(c->last_roll), "d20(%d)+%d vs Guard %d -> %s %.0f",
                 d20, skill, f->guard_ac, crit ? "CRIT!" : "HIT", base_dmg * c->damage_mult);
    }

    f->hp -= base_dmg * c->damage_mult;
    f->hit_flash = 1.0f;
    if (out_hit_snd) *out_hit_snd = true;
    if (spec) hm_spectacle_add_splatter(spec, hm_v3(f->x, f->y, f->z), 0.7f + f->scale * 0.45f, f->bloody);

    if (f->hp <= 0.0f) {
        sc->foes_slain++;
        bool boss = (f->kind == HM_FOE_YETI || f->kind == HM_FOE_FROST_KING);
        int pts = f->kind == HM_FOE_FROST_KING ? 5000 : (f->kind == HM_FOE_YETI ? 1200 : (f->kind == HM_FOE_DRAUGR ? 480 : 320));
        int gold = f->kind == HM_FOE_FROST_KING ? 150 : (f->kind == HM_FOE_YETI ? 45 : (f->kind == HM_FOE_GOBLIN_SLED ? 24 : 12));
        sc->gold += gold;

        if (f->kind == HM_FOE_FROST_KING) {
            sc->season_won = true;
            if (spec) hm_spectacle_add_blast(spec, hm_v3(f->x, f->y, f->z), 22.0f, 0.45f, 0.90f, 1.0f);
            hm_score_banner(sc, "THE FROST KING FALLS!", "Season Won!  +5000 pts  ·  +150 Gold", 6.0f);
            hm_score_write_save(sc);
        } else if (f->kind == HM_FOE_YETI) {
            sc->shards++;
            const char *spec_title = spec ? hm_spectacle_trigger_yeti_launch(spec, hm_v3(f->x, f->y, f->z), f->heading) : "YETI LAUNCHED!";
            char sub[128];
            snprintf(sub, sizeof(sub), "+%d pts · +%d Gold · Crown Shard (%d/3)", pts, gold, sc->shards);
            hm_score_banner(sc, spec_title, sub, 3.8f);
            hm_score_write_save(sc);
        } else {
            const char *nm = f->kind == HM_FOE_GOBLIN_SLED ? "Goblin Sledder Down!"
                           : (f->kind == HM_FOE_WOLF ? "Frost Wolf Slain"
                           : (f->kind == HM_FOE_DRAUGR ? "Frozen Draugr Shattered!" : "Orc Raider Slain"));
            hm_score_add_points(sc, pts, 0.5f, nm);
        }

        if (boss || crng_f(&c->rng) < 0.42f) {
            drop_loot(c, hm_v3(f->x, f->y, f->z), boss);
        }

        if (boss) {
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
                    hm_spectacle_sys *spec,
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

    hm_vec3 p_fwd = hm_v3(sinf(player_heading), 0.0f, cosf(player_heading));
    if (c->locked_idx >= 0) {
        hm_foe *lf = &c->foes[c->locked_idx];
        float dx = lf->x - player_pos.x, dz = lf->z - player_pos.z;
        if (!lf->alive || lf->launched || dx * dx + dz * dz > 165.0f * 165.0f) c->locked_idx = -1;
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
                    damage_foe(c, sc, spec, i, 58.0f, aim, out_hit_snd);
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
                pr.vx = aim.x * spd; pr.vy = aim.y * spd; pr.vz = aim.z * spd;
                c->projs[pslot] = pr;
                if (out_shot_snd) *out_shot_snd = true;
            }
        }
    }

    /* 3. Update Foes AI & Multi-Phase Frost King Finale */
    for (int i = 0; i < HM_MAX_FOES; i++) {
        hm_foe *f = &c->foes[i];
        if (!f->alive) continue;
        if (f->hit_flash > 0.0f) f->hit_flash = fmaxf(0.0f, f->hit_flash - dt * 5.0f);
        f->anim_phase += dt * 4.5f;

        if (f->launched) {
            f->x += f->vx * dt; f->y += f->vy * dt; f->z += f->vz * dt;
            f->vy -= 14.0f * dt; f->heading += 8.0f * dt;
            if (f->y < hm_slice_height(slice, f->x, f->z) - 25.0f || f->vy < -45.0f) f->alive = false;
        } else {
            float dx = player_pos.x - f->x, dz = player_pos.z - f->z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 135.0f) {
                if (f->kind == HM_FOE_GOBLIN_SLED) {
                    float spd = 16.5f;
                    f->x += sinf(f->heading) * spd * dt;
                    f->z += cosf(f->heading) * spd * dt;
                    f->y = hm_slice_height(slice, f->x, f->z);
                } else {
                    float chase_spd = f->kind == HM_FOE_WOLF ? 13.5f
                                    : (f->kind == HM_FOE_ORC ? 5.5f : (f->kind == HM_FOE_DRAUGR ? 3.4f : (f->kind == HM_FOE_YETI ? 4.8f : 3.2f)));
                    if (dist > 2.2f && dist < 85.0f) {
                        f->heading = atan2f(dx, dz);
                        f->x += (dx / dist) * chase_spd * dt;
                        f->z += (dz / dist) * chase_spd * dt;
                        f->y = hm_slice_height(slice, f->x, f->z);
                    }
                    /* Multi-Phase Frost King: ice boulders + falling glacial ice spires + wolf summons! */
                    if (f->kind == HM_FOE_FROST_KING && dist < 115.0f) {
                        f->attack_cd -= dt;
                        if (f->attack_cd <= 0.0f) {
                            f->attack_cd = 2.4f;
                            for (int p = 0; p < HM_MAX_PROJS; p++) {
                                if (!c->projs[p].active) {
                                    hm_vec3 d3 = hm_v3_norm(hm_v3(dx, (player_pos.y + 1.0f) - (f->y + 4.5f), dz));
                                    c->projs[p] = (hm_proj){ true, true, HM_WEAP_ROCKET,
                                        f->x, f->y + 4.5f, f->z, d3.x * 38.0f, d3.y * 38.0f, d3.z * 38.0f, 3.2f, 1.1f, 18.0f };
                                    break;
                                }
                            }
                        }
                        f->spire_cd -= dt;
                        if (f->spire_cd <= 0.0f && spec) {
                            f->spire_cd = (f->hp < f->max_hp * 0.5f) ? 1.8f : 3.0f;
                            float sx = player_pos.x + p_fwd.x * 16.0f + (crng_f(&c->rng) - 0.5f) * 14.0f;
                            float sz = player_pos.z + p_fwd.z * 16.0f + (crng_f(&c->rng) - 0.5f) * 14.0f;
                            hm_spectacle_drop_spire(spec, slice, sx, sz);
                            if (f->hp < f->max_hp * 0.5f && crng_f(&c->rng) < 0.35f) {
                                spawn_foe_at(c, slice, HM_FOE_WOLF, f->x + 6.0f, f->z + 6.0f, f->heading);
                            }
                        }
                    }
                }

                if (dist < f->scale + 1.1f && f->attack_cd <= 0.0f) {
                    f->attack_cd = 1.4f;
                    if (f->kind == HM_FOE_GOBLIN_SLED && sc->gold >= 5) {
                        sc->gold -= 5;
                        hm_score_banner(sc, "Goblin Snatched 5 Gold!", "Blast it down to reclaim your coin", 2.0f);
                    } else {
                        float dmg = 12.0f * (1.0f - c->ward_shield);
                        c->player_hp = fmaxf(0.0f, c->player_hp - dmg);
                        c->hurt_flash = 1.0f;
                    }
                } else if (f->kind != HM_FOE_FROST_KING && f->attack_cd > 0.0f) {
                    f->attack_cd -= dt;
                }
            }
        }

        float cdx = f->x - player_pos.x, cdz = f->z - player_pos.z;
        if (cdx * cdx + cdz * cdz < 420.0f * 420.0f && c->gpu_foe_count < HM_MAX_FOES) {
            c->gpu_foes[c->gpu_foe_count++] = (hm_gpu_foe){
                f->x, f->y, f->z, f->scale, f->heading,
                1.0f, 1.0f, 1.0f, hm_clampf(f->hp / fmaxf(f->max_hp, 1.0f), 0.0f, 1.0f),
                f->hit_flash, (i == c->locked_idx) ? 1.0f : 0.0f, (float)f->kind
            };
        }
    }

    /* 4. Projectiles & Blast Shockwaves */
    for (int i = 0; i < HM_MAX_PROJS; i++) {
        hm_proj *pr = &c->projs[i];
        if (!pr->active) continue;
        pr->life -= dt;
        if (pr->life <= 0.0f) { pr->active = false; continue; }
        pr->x += pr->vx * dt; pr->y += pr->vy * dt; pr->z += pr->vz * dt;
        if (pr->kind == HM_WEAP_FLAME) pr->vy += 2.2f * dt;

        float gh = hm_slice_height(slice, pr->x, pr->z);
        bool hit_ground = (pr->y <= gh);
        bool exploded = false;

        if (!pr->from_foe) {
            for (int fi = 0; fi < HM_MAX_FOES; fi++) {
                hm_foe *f = &c->foes[fi];
                if (!f->alive || f->launched) continue;
                float dx = pr->x - f->x, dy = pr->y - (f->y + f->scale * 0.9f), dz = pr->z - f->z;
                float hr = f->scale * 0.95f + pr->radius;
                if (dx * dx + dy * dy + dz * dz < hr * hr) {
                    hm_vec3 hd = hm_v3_norm(hm_v3(pr->vx, 0.0f, pr->vz));
                    if (pr->kind == HM_WEAP_ROCKET) {
                        exploded = true;
                        if (spec) hm_spectacle_add_blast(spec, hm_v3(pr->x, pr->y, pr->z), 12.0f, 1.0f, 0.55f, 0.14f);
                        for (int fj = 0; fj < HM_MAX_FOES; fj++) {
                            if (!c->foes[fj].alive || c->foes[fj].launched) continue;
                            float ex = c->foes[fj].x - pr->x, ez = c->foes[fj].z - pr->z;
                            if (ex * ex + ez * ez < 12.0f * 12.0f) damage_foe(c, sc, spec, fj, pr->damage, hd, out_hit_snd);
                        }
                        if (out_boom_snd) *out_boom_snd = true;
                    } else {
                        damage_foe(c, sc, spec, fi, pr->damage, hd, out_hit_snd);
                    }
                    pr->active = false;
                    break;
                }
            }
        } else {
            float dx = pr->x - player_pos.x, dy = pr->y - (player_pos.y + 1.0f), dz = pr->z - player_pos.z;
            if (dx * dx + dy * dy + dz * dz < 2.2f * 2.2f) {
                c->player_hp = fmaxf(0.0f, c->player_hp - pr->damage * (1.0f - c->ward_shield));
                c->hurt_flash = 1.0f;
                pr->active = false;
                if (out_boom_snd) *out_boom_snd = true;
            }
        }

        if (pr->active && hit_ground) {
            if (pr->kind == HM_WEAP_ROCKET && !exploded) {
                if (spec) hm_spectacle_add_blast(spec, hm_v3(pr->x, gh, pr->z), 11.0f, 1.0f, 0.55f, 0.14f);
                if (out_boom_snd) *out_boom_snd = true;
            }
            pr->active = false;
        }

        if (pr->active && c->gpu_orb_count < HM_MAX_PROJS + HM_MAX_LOOT) {
            float r = 1.0f, g = 0.88f, b = 0.35f, em = 2.4f;
            if (pr->from_foe) { r = 0.45f; g = 0.85f; b = 1.0f; em = 2.0f; }
            else if (pr->kind == HM_WEAP_BOLT)   { r = 0.30f; g = 0.90f; b = 1.0f; em = 2.8f; }
            else if (pr->kind == HM_WEAP_FLAME)  { r = 1.0f; g = 0.42f; b = 0.10f; em = 2.6f; }
            else if (pr->kind == HM_WEAP_ROCKET) { r = 1.0f; g = 0.65f; b = 0.15f; em = 3.2f; }
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ pr->x, pr->y, pr->z, pr->radius * 1.4f, r, g, b, em };
        }
    }

    /* 5. Glowing Magnetic Loot Drops into Pack (`slopeLoot.ts`) */
    for (int i = 0; i < HM_MAX_LOOT; i++) {
        hm_loot_drop *d = &c->loot[i];
        if (!d->active) continue;
        d->age += dt;
        if (d->age > 35.0f) { d->active = false; continue; }
        float gh = hm_slice_height(slice, d->x, d->z) + 0.65f;
        d->vy -= 12.0f * dt;
        d->y += d->vy * dt;
        if (d->y < gh) { d->y = gh; d->vy = 0.0f; }

        float dx = player_pos.x - d->x, dz = player_pos.z - d->z;
        float dist = sqrtf(dx * dx + dz * dz);
        if (dist < 14.0f && dist > 0.1f) {
            d->x += (dx / dist) * 18.0f * dt;
            d->z += (dz / dist) * 18.0f * dt;
        }
        if (dist < 2.6f) {
            d->active = false;
            hm_combat_add_item(c, d->item);
            char sub[128];
            snprintf(sub, sizeof(sub), "%s · Speed %.0f%% · Dmg %.0f%% · Ward %.0f%%",
                     d->item.is_map ? "Unlocked Forgotten Slope!" : "Added to Pack ([Tab]/Menu)",
                     c->speed_mult * 100.0f, c->damage_mult * 100.0f, c->ward_shield * 100.0f);
            hm_score_banner(sc, d->item.name, sub, 3.0f);
            if (out_loot_snd) *out_loot_snd = true;
            continue;
        }

        if (c->gpu_orb_count < HM_MAX_PROJS + HM_MAX_LOOT) {
            float r = 0.85f, g = 0.88f, b = 0.92f;
            if (d->item.rarity == 1)      { r = 0.28f; g = 0.90f; b = 0.42f; }
            else if (d->item.rarity == 2) { r = 0.30f; g = 0.68f; b = 1.00f; }
            else if (d->item.rarity == 3) { r = 1.00f; g = 0.72f; b = 0.16f; }
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
                d->x, d->y + sinf(d->age * 3.5f) * 0.22f, d->z, 0.58f, r, g, b, 2.2f
            };
        }
    }
}
