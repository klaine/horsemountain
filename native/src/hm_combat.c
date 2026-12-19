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

static const int WEAP_AFTER[HM_WEAP_COUNT] = { 0, 10, 15, 20, 25, 30, 35 };

const char *hm_foe_name(hm_foe_kind k) {
    switch (k) {
        case HM_FOE_ORC:         return "Orc";
        case HM_FOE_GOBLIN_SLED: return "Goblin";
        case HM_FOE_WOLF:        return "Frost Wolf";
        case HM_FOE_YETI:        return "Yeti";
        case HM_FOE_FROST_KING:  return "Frost King";
        case HM_FOE_DRAUGR:      return "Draugr";
        default:                 return "Foe";
    }
}

const char *hm_weapon_name(hm_weapon_kind w) {
    switch (w) {
        case HM_WEAP_SWORD:     return "Sword";
        case HM_WEAP_PISTOL:    return "Pistol";
        case HM_WEAP_SHOTGUN:   return "Shotgun";
        case HM_WEAP_FLAMER:    return "Flamethrower";
        case HM_WEAP_TOMMY:     return "Tommy gun";
        case HM_WEAP_LIGHTNING: return "Lightning gun";
        case HM_WEAP_BAZOOKA:   return "Bazooka";
        default:                return "Arms";
    }
}

static const char *weapon_hint(hm_weapon_kind w) {
    switch (w) {
        case HM_WEAP_SWORD:     return "Swing to cut at either side, or ride foes down";
        case HM_WEAP_PISTOL:    return "Crisp accurate sidearm · 10 kills unlocked";
        case HM_WEAP_SHOTGUN:   return "Heavy 6-pellet spread blast · 25 kills unlocked";
        case HM_WEAP_FLAMER:    return "Hold to pour liquid fire across the snow · 45 kills";
        case HM_WEAP_TOMMY:     return "700 RPM full-auto drum magazine · 70 kills";
        case HM_WEAP_LIGHTNING: return "Throws arcing lightning that leaps from foe to foe · 100 kills";
        case HM_WEAP_BAZOOKA:   return "Shoulder-fired AOE rockets · 135 kills";
        default:                return "";
    }
}

hm_weapon_kind hm_combat_arm_for_slain(int slain, int *out_kills_to_next) {
    int at = 0, idx = 0;
    for (int k = 1; k < HM_WEAP_COUNT; k++) {
        if (slain >= at + WEAP_AFTER[k]) {
            at += WEAP_AFTER[k];
            idx = k;
        } else {
            break;
        }
    }
    if (out_kills_to_next) {
        *out_kills_to_next = (idx + 1 < HM_WEAP_COUNT) ? (at + WEAP_AFTER[idx + 1] - slain) : 0;
    }
    return (hm_weapon_kind)idx;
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
    c->weapon = HM_WEAP_SWORD;
    c->highest_unlocked = 0;
    c->aim_dir = hm_v3(0.0f, 0.0f, 1.0f);
    c->swing_side = 1.0f;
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
            f.max_hp = 32.0f; f.scale = 0.72f; f.guard_ac = 13; break; /* `FOES[goblin].size = [0.66, 0.78]` */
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
    memset(c->bolts, 0, sizeof(c->bolts));
    memset(c->pools, 0, sizeof(c->pools));
    c->locked_idx = -1;
    c->charged_swing = false;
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
            /* Agile Goblin pack (`slopeFoes.ts`: 4-5 fast small goblins!) */
            for (int m = 0; m < 4; m++) {
                float lat = (crng_f(&c->rng) - 0.5f) * 16.0f;
                float fwd = (crng_f(&c->rng) - 0.5f) * 12.0f;
                spawn_foe_at(c, slice, HM_FOE_GOBLIN_SLED, p0.x + lx * lat + tx * fwd, p0.y + lz * lat + tz * fwd, hdg + 3.14f);
            }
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

void hm_combat_cycle_target_dir(hm_combat *c, hm_vec3 player_pos, int dir) {
    if (dir == 0) dir = 1;
    int start = (c->locked_idx >= 0) ? (c->locked_idx + dir + HM_MAX_FOES) % HM_MAX_FOES : 0;
    for (int step = 0; step < HM_MAX_FOES; step++) {
        int i = (start + step * dir + HM_MAX_FOES * 2) % HM_MAX_FOES;
        if (!c->foes[i].alive || c->foes[i].dying || c->foes[i].launched) continue;
        float dx = c->foes[i].x - player_pos.x, dz = c->foes[i].z - player_pos.z;
        if (dx * dx + dz * dz < 140.0f * 140.0f) {
            c->locked_idx = i;
            c->free_aim = false;
            return;
        }
    }
    c->locked_idx = -1;
}

void hm_combat_cycle_target(hm_combat *c, hm_vec3 player_pos) {
    hm_combat_cycle_target_dir(c, player_pos, 1);
}

void hm_combat_toggle_aim_mode(hm_combat *c) {
    c->free_aim = !c->free_aim;
    if (c->free_aim) c->locked_idx = -1;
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

static void add_sparks_kind(hm_combat *c, hm_vec3 at, int count, float fast, bool electric) {
    for (int i = 0; i < count; i++) {
        int slot = -1;
        for (int k = 0; k < HM_MAX_SPARKS; k++) if (!c->sparks[k].active) { slot = k; break; }
        if (slot < 0) return;
        hm_vec3 d = hm_v3_norm(hm_v3(crng_f(&c->rng) * 2.0f - 1.0f, crng_f(&c->rng) * 1.4f - 0.2f, crng_f(&c->rng) * 2.0f - 1.0f));
        float sp = (0.35f + crng_f(&c->rng) * 0.65f) * fast;
        float lf = electric ? (0.18f + crng_f(&c->rng) * 0.28f) : (0.28f + crng_f(&c->rng) * 0.45f);
        c->sparks[slot] = (hm_spark){ true, at.x, at.y, at.z, d.x * sp, d.y * sp, d.z * sp, lf, lf, electric };
    }
}

static void add_sparks(hm_combat *c, hm_vec3 at, int count, float fast) {
    add_sparks_kind(c, at, count, fast, false);
}

static void emit_fx_beam(hm_combat *c, hm_vec3 a, hm_vec3 b, float thick,
                         float r, float g, float bl, float emissive) {
    if (c->fx_prop_count >= HM_MAX_COMBAT_FX) return;
    hm_vec3 d = hm_v3_sub(b, a);
    float len = hm_v3_len(d);
    if (len < 1e-4f) return;
    float horiz = hypotf(d.x, d.z);
    float yaw = atan2f(d.x, d.z);
    float pitch = -atan2f(d.y, fmaxf(horiz, 1e-4f));
    c->fx_props[c->fx_prop_count++] = (hm_dyn_prop){
        0.5f * (a.x + b.x), 0.5f * (a.y + b.y), 0.5f * (a.z + b.z),
        thick, thick, len, yaw, pitch, r, g, bl, emissive
    };
}

/* Exact `ARM_DICE` parameters from `game/slopeDice.ts` */
typedef struct { int skill; float sure; float lock; int crit; float turn_rate; float kick; } arm_dice_spec;
static const arm_dice_spec ARM_DICE[HM_WEAP_COUNT] = {
    { 7,  6.0f,  30.0f, 18, 9.5f, 0.0f }, /* Sword */
    { 6, 18.0f,  60.0f, 19, 8.2f, 0.9f }, /* Pistol */
    { 5, 14.0f,  45.0f, 19, 6.2f, 1.4f }, /* Shotgun */
    { 6, 16.0f,  36.0f, 20, 4.6f, 0.25f },/* Flamethrower */
    { 5, 22.0f,  75.0f, 19, 6.4f, 0.75f },/* Tommy gun */
    { 7, 32.0f,  68.0f, 19, 7.2f, 0.35f },/* Lightning gun */
    { 5, 36.0f, 110.0f, 20, 4.2f, 1.8f }  /* Bazooka */
};

static void push_callout(hm_combat *c, hm_vec3 pos, int style, const char *txt) {
    int slot = -1;
    float oldest = 1e9f;
    for (int i = 0; i < HM_MAX_CALLOUTS; i++) {
        if (!c->callouts[i].active) { slot = i; break; }
        if (c->callouts[i].life < oldest) { oldest = c->callouts[i].life; slot = i; }
    }
    if (slot < 0) return;
    hm_callout *co = &c->callouts[slot];
    co->active = true;
    co->x = pos.x + (crng_f(&c->rng) - 0.5f) * 0.5f;
    co->y = pos.y;
    co->z = pos.z + (crng_f(&c->rng) - 0.5f) * 0.5f;
    co->vy = (style == 1 || style == 3) ? 2.6f : 1.8f;
    co->max_life = (style == 1 || style == 3) ? 1.25f : 0.95f;
    co->life = co->max_life;
    co->style = style;
    snprintf(co->text, sizeof(co->text), "%s", txt);
}

static void damage_foe(hm_combat *c, const hm_slice *slice, hm_score_sys *sc, hm_spectacle_sys *spec,
                       int idx, float base_dmg, hm_vec3 hit_dir, float range_m, bool charged_hit, bool *out_hit_snd) {
    hm_foe *f = &c->foes[idx];
    if (!f->alive || f->dying || f->launched) return;

    const arm_dice_spec *ad = &ARM_DICE[c->weapon < HM_WEAP_COUNT ? c->weapon : 0];
    int d20 = crng_d(&c->rng, 20);
    int far_pen = (range_m > ad->sure) ? (int)floorf((range_m - ad->sure) / 14.0f) : 0;
    int kick_pen = (int)floorf(c->recoil_penalty + 0.5f);
    int skill = ad->skill + c->smith_level - far_pen - kick_pen;
    bool crit = (d20 >= ad->crit);
    bool nat1 = (d20 == 1);
    bool hit = c->free_aim ? !nat1 : (crit || (!nat1 && d20 + skill >= f->guard_ac));

    float dmg_out = base_dmg * c->damage_mult;
    if (range_m > ad->sure && (c->weapon == HM_WEAP_PISTOL || c->weapon == HM_WEAP_SHOTGUN || c->weapon == HM_WEAP_TOMMY)) {
        dmg_out *= hm_clampf(1.0f - (range_m - ad->sure) / 110.0f, 0.45f, 1.0f);
    }

    hm_vec3 call_pos = hm_v3(f->x, f->y + f->scale * 1.95f, f->z);
    char cbuf[32];
    if (!hit) {
        snprintf(c->last_roll, sizeof(c->last_roll), "d20(%d)%+d vs AC %d -> MISS", d20, skill, f->guard_ac);
        push_callout(c, call_pos, 2, "MISS");
        return;
    }
    if (crit) dmg_out *= 2.0f;
    snprintf(c->last_roll, sizeof(c->last_roll), "%s d20(%d)%+d vs AC %d -> %s %.0f",
             c->free_aim ? "[FREE]" : "[AUTO]", d20, skill, f->guard_ac,
             charged_hit ? "CLEAVE!" : (crit ? "CRIT!" : "HIT"), dmg_out);
    if (charged_hit) {
        snprintf(cbuf, sizeof(cbuf), "CLEAVE %.0f!", dmg_out);
        push_callout(c, call_pos, 3, cbuf);
    } else if (crit) {
        snprintf(cbuf, sizeof(cbuf), "CRIT %.0f!", dmg_out);
        push_callout(c, call_pos, 1, cbuf);
    } else {
        snprintf(cbuf, sizeof(cbuf), "-%.0f", dmg_out);
        push_callout(c, call_pos, 0, cbuf);
    }

    f->hp -= dmg_out;
    f->hit_flash = 1.0f;
    if (out_hit_snd) *out_hit_snd = true;
    /* Exact `slopeSplatter.ts` ballistic flying blood spray + immediate snow splash + crit gold sparks! */
    if (spec) hm_spectacle_spray_blood(spec, slice, hm_v3(f->x, f->y, f->z), hit_dir, (crit || charged_hit) ? 24 : 12, f->bloody);
    if (crit || charged_hit || dmg_out >= 60.0f) add_sparks(c, hm_v3(f->x, f->y + f->scale * 0.9f, f->z), crit ? 14 : 7, 11.5f);

    if (f->hp <= 0.0f) {
        if (spec) hm_spectacle_blood_pool(spec, slice, hm_v3(f->x, f->y, f->z), 1.3f + f->scale * 0.85f, f->bloody);
        sc->foes_slain++;
        /* Check `slopeArms.ts` 7-tier kill-ladder unlock! */
        hm_weapon_kind ladder_arm = hm_combat_arm_for_slain(sc->foes_slain, NULL);
        if ((int)ladder_arm > c->highest_unlocked) {
            c->highest_unlocked = (int)ladder_arm;
            c->weapon = ladder_arm;
            char title[96];
            snprintf(title, sizeof(title), "NEW ARM: %s!", hm_weapon_name(ladder_arm));
            hm_score_banner(sc, title, weapon_hint(ladder_arm), 4.0f);
        }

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
            const char *nm = f->kind == HM_FOE_GOBLIN_SLED ? "Goblin Down!"
                           : (f->kind == HM_FOE_WOLF ? "Frost Wolf Slain"
                           : (f->kind == HM_FOE_DRAUGR ? "Frozen Draugr Shattered!" : "Orc Raider Slain"));
            hm_score_add_points(sc, pts, 0.5f, nm);
        }

        if (boss || crng_f(&c->rng) < 0.42f) {
            drop_loot(c, hm_v3(f->x, f->y, f->z), boss);
        }

        if (boss) {
            f->launched = true;
            f->dying = true;
            f->dead_timer = 0.0f;
            f->vx = hit_dir.x * 28.0f;
            f->vy = 24.0f;
            f->vz = hit_dir.z * 28.0f;
            f->fall_vel = 8.5f;
        } else {
            /* Ragdoll death knockback & tumble onto the snow (`slopeFoes.ts`)! */
            float kb = charged_hit ? 14.5f : (crit ? 11.0f : 7.2f);
            f->dying = true;
            f->dead_timer = 0.0f;
            f->vx = hit_dir.x * kb + (crng_f(&c->rng) - 0.5f) * 2.5f;
            f->vy = charged_hit ? 6.8f : (3.6f + crng_f(&c->rng) * 2.4f);
            f->vz = hit_dir.z * kb + (crng_f(&c->rng) - 0.5f) * 2.5f;
            f->fall_pitch = 0.0f;
            f->fall_vel = 5.4f + crng_f(&c->rng) * 2.8f;
        }
        if (c->locked_idx == idx) c->locked_idx = -1;
    }
}

static void add_bolt_seg(hm_combat *c, hm_vec3 a, hm_vec3 b, float life) {
    int slot = -1;
    float oldest = 1e9f;
    for (int i = 0; i < HM_MAX_BOLTS; i++) {
        if (!c->bolts[i].active) { slot = i; break; }
        if (c->bolts[i].life < oldest) { oldest = c->bolts[i].life; slot = i; }
    }
    if (slot < 0) return;
    c->bolts[slot] = (hm_bolt_seg){ true, a.x, a.y, a.z, b.x, b.y, b.z, life, life };
}

static void add_fire_pool(hm_combat *c, float x, float y, float z, float radius, float life) {
    for (int i = 0; i < HM_MAX_POOLS; i++) {
        if (c->pools[i].active) {
            float dx = c->pools[i].x - x, dz = c->pools[i].z - z;
            if (dx * dx + dz * dz < 1.3f * 1.3f) {
                c->pools[i].life = fmaxf(c->pools[i].life, life * 0.7f);
                return;
            }
        }
    }
    int slot = -1;
    float oldest = 1e9f;
    for (int i = 0; i < HM_MAX_POOLS; i++) {
        if (!c->pools[i].active) { slot = i; break; }
        if (c->pools[i].life < oldest) { oldest = c->pools[i].life; slot = i; }
    }
    if (slot < 0) return;
    c->pools[slot] = (hm_fire_pool){ true, x, y, z, radius, life };
}

static void spawn_proj(hm_combat *c, hm_weapon_kind kind, hm_vec3 pos, hm_vec3 vel,
                       float damage, float radius, float life) {
    for (int i = 0; i < HM_MAX_PROJS; i++) {
        if (!c->projs[i].active) {
            c->projs[i] = (hm_proj){
                true, false, kind,
                pos.x, pos.y, pos.z,
                vel.x, vel.y, vel.z,
                life, life, radius, damage
            };
            return;
        }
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
    c->fx_prop_count = 0;
    if (c->hurt_flash > 0.0f)     c->hurt_flash     = fmaxf(0.0f, c->hurt_flash - dt * 2.5f);
    if (c->swing_flash > 0.0f)    c->swing_flash    = fmaxf(0.0f, c->swing_flash - dt * 3.0f);
    if (c->muzzle_flash > 0.0f)   c->muzzle_flash   = fmaxf(0.0f, c->muzzle_flash - dt);
    if (c->recoil_kick > 0.0f)    c->recoil_kick    = fmaxf(0.0f, c->recoil_kick - dt * 7.0f);
    if (c->recoil_penalty > 0.0f) c->recoil_penalty = fmaxf(0.0f, c->recoil_penalty - dt * 4.5f);

    /* Step floating 3D damage / crit / miss callouts */
    for (int i = 0; i < HM_MAX_CALLOUTS; i++) {
        hm_callout *co = &c->callouts[i];
        if (!co->active) continue;
        co->life -= dt;
        if (co->life <= 0.0f) { co->active = false; continue; }
        co->y += co->vy * dt;
        co->vy *= expf(-1.8f * dt);
    }

    if (!c->enabled) { c->fire_was_held = false; c->sword_charge = 0.0f; return; }

    if (c->fire_cd > 0.0f) c->fire_cd -= dt;

    hm_vec3 p_fwd = hm_v3(sinf(player_heading), 0.0f, cosf(player_heading));
    hm_vec3 p_right = hm_v3(cosf(player_heading), 0.0f, -sinf(player_heading));
    const arm_dice_spec *cur_ad = &ARM_DICE[c->weapon < HM_WEAP_COUNT ? c->weapon : 0];

    if (c->free_aim) {
        c->locked_idx = -1;
    } else {
        if (c->locked_idx >= 0) {
            hm_foe *lf = &c->foes[c->locked_idx];
            float dx = lf->x - player_pos.x, dz = lf->z - player_pos.z;
            float max_r = fmaxf(cur_ad->lock + 25.0f, 65.0f);
            if (!lf->alive || lf->dying || lf->launched || dx * dx + dz * dz > max_r * max_r) c->locked_idx = -1;
        }
        if (c->locked_idx < 0) {
            float best_score = 1e9f;
            float lock_r = fmaxf(cur_ad->lock, 42.0f);
            for (int i = 0; i < HM_MAX_FOES; i++) {
                const hm_foe *f = &c->foes[i];
                if (!f->alive || f->dying || f->launched) continue;
                float dx = f->x - player_pos.x, dz = f->z - player_pos.z;
                float d = sqrtf(dx * dx + dz * dz);
                if (d > lock_r || d < 1.0f) continue;
                float ahead = (dx * p_fwd.x + dz * p_fwd.z) / d;
                if (ahead < 0.20f) continue;
                float score = d * (1.35f - ahead);
                if (score < best_score) { best_score = score; c->locked_idx = i; }
            }
        }
    }

    /* Smooth slewing `gunAim` (`slope.ts` L7346-7368): weapon turns smoothly toward locked foe rather than aimbot snap! */
    hm_vec3 want_aim = p_fwd;
    if (!c->free_aim && c->locked_idx >= 0) {
        const hm_foe *lf = &c->foes[c->locked_idx];
        want_aim = hm_v3_norm(hm_v3(lf->x - player_pos.x, (lf->y + lf->scale * 0.9f) - (player_pos.y + 1.4f), lf->z - player_pos.z));
    }
    if (hm_v3_len(c->aim_dir) < 0.1f) c->aim_dir = want_aim;
    float slew_k = 1.0f - expf(-cur_ad->turn_rate * dt);
    c->aim_dir = hm_v3_norm(hm_v3(
        hm_lerpf(c->aim_dir.x, want_aim.x, slew_k),
        hm_lerpf(c->aim_dir.y, want_aim.y, slew_k),
        hm_lerpf(c->aim_dir.z, want_aim.z, slew_k)
    ));
    float aim_yaw_w = atan2f(c->aim_dir.x, c->aim_dir.z);
    float dyaw = aim_yaw_w - player_heading;
    while (dyaw >  3.14159265f) dyaw -= 6.2831853f;
    while (dyaw < -3.14159265f) dyaw += 6.2831853f;
    c->aim_yaw_local = hm_clampf(dyaw, -1.15f, 1.15f);
    c->aim_pitch     = hm_clampf(asinf(hm_clampf(c->aim_dir.y, -0.8f, 0.8f)), -0.65f, 0.55f);

    /* Compute world muzzle position along current slewed aim */
    float muzzle_fwd = (c->weapon == HM_WEAP_PISTOL) ? 0.95f : (c->weapon == HM_WEAP_BAZOOKA ? 1.25f : 1.18f);
    hm_vec3 muzzle = hm_v3(player_pos.x + c->aim_dir.x * muzzle_fwd + p_right.x * 0.22f,
                           player_pos.y + 1.42f + c->aim_dir.y * muzzle_fwd,
                           player_pos.z + c->aim_dir.z * muzzle_fwd + p_right.z * 0.22f);
    c->muzzle_pos = muzzle;

    /* Emit crisp 3D glowing target-lock diamond reticle framing the locked foe! */
    if (c->locked_idx >= 0) {
        const hm_foe *lf = &c->foes[c->locked_idx];
        float cy = lf->y + lf->scale * 0.95f;
        float rad = lf->scale * 0.65f + 0.35f;
        float spin_a = lf->anim_phase * 0.6f;
        for (int k = 0; k < 4; k++) {
            float a0 = spin_a + (float)k * 1.5707963f;
            float a1 = a0 + 0.72f;
            hm_vec3 p0 = hm_v3(lf->x + cosf(a0) * rad, cy + sinf(a0 * 2.0f) * 0.14f, lf->z + sinf(a0) * rad);
            hm_vec3 p1 = hm_v3(lf->x + cosf(a1) * rad, cy + sinf(a1 * 2.0f) * 0.14f, lf->z + sinf(a1) * rad);
            emit_fx_beam(c, p0, p1, 0.065f, 1.0f, 0.28f, 0.16f, 2.8f);
        }
        /* Overhead lock chevron marker */
        hm_vec3 top = hm_v3(lf->x, lf->y + lf->scale * 2.15f + sinf(lf->anim_phase * 2.0f) * 0.12f, lf->z);
        emit_fx_beam(c, hm_v3(top.x - 0.24f, top.y + 0.22f, top.z), top, 0.055f, 1.0f, 0.82f, 0.20f, 3.0f);
        emit_fx_beam(c, hm_v3(top.x + 0.24f, top.y + 0.22f, top.z), top, 0.055f, 1.0f, 0.82f, 0.20f, 3.0f);
    }

    /* Step active alternating two-handed Sword Slash (`Rider.slash` + `Sweep` ribbon + Charged Cleave!) */
    if (c->swing_active) {
        float prev_ph = c->swing_phase;
        c->swing_phase += dt / 0.56f;
        /* Deal cleave hit right through the fast cutting window (0.38..0.68) */
        if (prev_ph < 0.52f && c->swing_phase >= 0.52f) {
            float reach = c->charged_swing ? 14.5f : 10.5f;
            float sdmg  = c->charged_swing ? 124.0f : 68.0f;
            float fwd_x = sinf(player_heading), fwd_z = cosf(player_heading);
            for (int i = 0; i < HM_MAX_FOES; i++) {
                if (!c->foes[i].alive || c->foes[i].dying || c->foes[i].launched) continue;
                float dx = c->foes[i].x - player_pos.x, dz = c->foes[i].z - player_pos.z;
                float d = sqrtf(dx * dx + dz * dz);
                if (d >= reach) continue;
                /* Forgiving ~209 deg forward/side cleave arc (plus close contact < 2.5 m) instead of a full 360 deg circle. */
                float dot_fwd = (d > 1e-3f) ? (dx * fwd_x + dz * fwd_z) / d : 1.0f;
                if (d > 2.5f && dot_fwd < -0.25f) continue;
                c->swing_hit = true;
                damage_foe(c, slice, sc, spec, i, sdmg, c->aim_dir, d, c->charged_swing, out_hit_snd);
            }
        }
        /* Emit sweeping steel-grey (or crimson blood-red / gold charged!) blade slash ribbon (`Sweep`) */
        if (c->swing_phase >= 0.30f && c->swing_phase <= 0.78f) {
            float sr = c->swing_hit ? 0.78f : (c->charged_swing ? 1.00f : 0.62f);
            float sg = c->swing_hit ? 0.05f : (c->charged_swing ? 0.80f : 0.68f);
            float sb = c->swing_hit ? 0.04f : (c->charged_swing ? 0.22f : 0.78f);
            float em = (c->swing_hit || c->charged_swing) ? 2.8f : 1.5f;
            float reach_vis = c->charged_swing ? 2.65f : 2.05f;
            for (int s = 0; s < 5; s++) {
                float u = hm_clampf((c->swing_phase - 0.30f - (float)s * 0.045f) / 0.42f, 0.0f, 1.0f);
                float ang = player_heading + c->swing_side * (-1.35f + u * 2.55f);
                float elev = 1.85f - u * 1.15f;
                hm_vec3 hilt = hm_v3(player_pos.x + sinf(ang) * 0.65f, player_pos.y + elev, player_pos.z + cosf(ang) * 0.65f);
                hm_vec3 tip  = hm_v3(player_pos.x + sinf(ang) * reach_vis, player_pos.y + elev - 0.15f, player_pos.z + cosf(ang) * reach_vis);
                emit_fx_beam(c, hilt, tip, (c->charged_swing ? 0.095f : 0.065f) * (1.0f - (float)s * 0.16f), sr, sg, sb, em * (1.0f - (float)s * 0.15f));
            }
        }
        if (c->swing_phase >= 1.0f) {
            c->swing_active = false;
            c->swing_phase = 0.0f;
            c->swing_hit = false;
            c->charged_swing = false;
        }
    }

    /* Sword ride-down slash (`slopeArms.ts`: "swing and slay or ride over enemies") */
    if (c->weapon == HM_WEAP_SWORD && player_speed > 9.0f) {
        for (int i = 0; i < HM_MAX_FOES; i++) {
            hm_foe *f = &c->foes[i];
            if (!f->alive || f->dying || f->launched || f->hit_flash > 0.25f) continue;
            float dx = f->x - player_pos.x, dz = f->z - player_pos.z;
            float r = f->scale + 2.0f;
            if (dx * dx + dz * dz < r * r) {
                c->swing_flash = 1.0f;
                c->swing_hit = true;
                damage_foe(c, slice, sc, spec, i, 55.0f, p_fwd, 2.0f, false, out_hit_snd);
            }
        }
    }

    /* Charged Heavy Sword Hold (`CHARGED` in `slopeDice.ts`): hold fire to charge golden cleave, release (or auto-fire at full) to strike! */
    bool sword_trigger = false;
    bool sword_is_charged = false;
    if (c->weapon == HM_WEAP_SWORD) {
        if (fire_held && c->fire_cd <= 0.0f && !c->swing_active) {
            c->sword_charge = fminf(1.0f, c->sword_charge + dt / 0.52f);
            if (c->sword_charge > 0.22f && c->gpu_orb_count < HM_MAX_GPU_ORBS) {
                c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
                    muzzle.x, muzzle.y + 0.12f, muzzle.z, 0.22f + c->sword_charge * 0.42f,
                    1.0f, 0.82f, 0.24f, 2.0f + c->sword_charge * 2.5f
                };
            }
            if (c->sword_charge >= 1.0f) { sword_trigger = true; sword_is_charged = true; }
        } else if (!fire_held && c->fire_was_held && c->fire_cd <= 0.0f && !c->swing_active) {
            sword_trigger = true;
            sword_is_charged = (c->sword_charge >= 0.65f);
        }
        if (sword_trigger) c->sword_charge = 0.0f;
    } else {
        c->sword_charge = 0.0f;
    }
    c->fire_was_held = fire_held;

    /* 2. Exact 7-Tier `slopeArms.ts` Weapon Firing */
    if (((c->weapon == HM_WEAP_SWORD && sword_trigger) || (c->weapon != HM_WEAP_SWORD && fire_held)) && c->fire_cd <= 0.0f) {
        hm_vec3 aim = c->aim_dir;
        c->recoil_penalty = fminf(5.5f, c->recoil_penalty + cur_ad->kick);
        if (c->weapon == HM_WEAP_SWORD) {
            c->fire_cd = sword_is_charged ? 0.66f : 0.50f;
            c->swing_active = true;
            c->swing_phase = 0.0f;
            c->swing_side = -c->swing_side; /* alternate right & left flanks (`slopeArms.ts` L558)! */
            c->swing_hit = false;
            c->swing_flash = 1.0f;
            c->charged_swing = sword_is_charged;
            if (out_shot_snd) *out_shot_snd = true;
        } else if (c->weapon == HM_WEAP_PISTOL) {
            c->fire_cd = 0.16f;
            c->muzzle_flash = 0.055f;
            c->recoil_kick = 0.7f;
            spawn_proj(c, HM_WEAP_PISTOL, muzzle, hm_v3_scale(aim, 165.0f), 34.0f, 0.22f, 1.3f);
            if (out_shot_snd) *out_shot_snd = true;
        } else if (c->weapon == HM_WEAP_SHOTGUN) {
            c->fire_cd = 0.75f;
            c->muzzle_flash = 0.075f;
            c->recoil_kick = 1.8f;
            for (int p = 0; p < 6; p++) {
                float sx = (crng_f(&c->rng) - 0.5f) * 0.14f;
                float sy = (crng_f(&c->rng) - 0.5f) * 0.08f;
                hm_vec3 dir = hm_v3_norm(hm_v3(aim.x + p_right.x * sx, aim.y + sy, aim.z + p_right.z * sx));
                spawn_proj(c, HM_WEAP_SHOTGUN, muzzle, hm_v3_scale(dir, 145.0f + crng_f(&c->rng) * 18.0f),
                           24.0f, 0.22f, 0.75f);
            }
            if (out_shot_snd) *out_shot_snd = true;
            if (out_boom_snd) *out_boom_snd = true;
        } else if (c->weapon == HM_WEAP_FLAMER) {
            /* Roaring pressurized Napalm Inferno stream: 4 staggered dense fuel packets + glowing embers + white-hot nozzle core! */
            c->fire_cd = 0.026f;
            c->muzzle_flash = 0.06f;
            c->recoil_kick = 0.38f;
            for (int k = 0; k < 4; k++) {
                float sx = (crng_f(&c->rng) - 0.5f) * 0.095f;
                float sy = (crng_f(&c->rng) - 0.5f) * 0.070f;
                hm_vec3 dir = hm_v3_norm(hm_v3(aim.x + p_right.x * sx, aim.y + sy - 0.025f, aim.z + p_right.z * sx));
                float spd = (44.0f + player_speed) * (0.88f + crng_f(&c->rng) * 0.20f);
                hm_vec3 pos = hm_v3_add(muzzle, hm_v3_scale(dir, (float)k * 0.34f));
                float lf = 0.65f + crng_f(&c->rng) * 0.28f;
                spawn_proj(c, HM_WEAP_FLAMER, pos, hm_v3_scale(dir, spd), 16.0f, 0.92f, lf);
            }
            /* Blinding pressurized incandescent core jet right out of the flamethrower nozzle */
            hm_vec3 jet_end = hm_v3_add(muzzle, hm_v3_scale(aim, 2.8f + crng_f(&c->rng) * 1.1f));
            emit_fx_beam(c, muzzle, jet_end, 0.14f, 1.00f, 0.72f, 0.22f, 4.4f);
            emit_fx_beam(c, muzzle, hm_v3_add(muzzle, hm_v3_scale(aim, 1.6f)), 0.065f, 1.00f, 0.96f, 0.80f, 5.2f);
            if (crng_f(&c->rng) < 0.75f) {
                add_sparks_kind(c, hm_v3_add(muzzle, hm_v3_scale(aim, 1.2f)), 3, 18.0f, false);
            }
            if (out_shot_snd) *out_shot_snd = true;
        } else if (c->weapon == HM_WEAP_TOMMY) {
            c->fire_cd = 60.0f / 700.0f;
            c->muzzle_flash = 0.045f;
            c->recoil_kick = 1.0f;
            float sx = (crng_f(&c->rng) - 0.5f) * 0.035f;
            float sy = (crng_f(&c->rng) - 0.5f) * 0.025f;
            hm_vec3 dir = hm_v3_norm(hm_v3(aim.x + p_right.x * sx, aim.y + sy, aim.z + p_right.z * sx));
            spawn_proj(c, HM_WEAP_TOMMY, muzzle, hm_v3_scale(dir, 185.0f), 24.0f, 0.24f, 1.1f);
            if (out_shot_snd) *out_shot_snd = true;
        } else if (c->weapon == HM_WEAP_LIGHTNING) {
            c->fire_cd = 0.48f;
            c->muzzle_flash = 0.08f;
            c->recoil_kick = 0.45f;
            if (out_shot_snd) *out_shot_snd = true;
            int hit_list[4];
            int hit_n = 0;
            int first = -1;
            if (c->locked_idx >= 0 && c->foes[c->locked_idx].alive && !c->foes[c->locked_idx].launched) {
                float dx = c->foes[c->locked_idx].x - player_pos.x, dz = c->foes[c->locked_idx].z - player_pos.z;
                if (dx * dx + dz * dz <= 65.0f * 65.0f) first = c->locked_idx;
            }
            if (first < 0) {
                float best_d = 58.0f;
                for (int i = 0; i < HM_MAX_FOES; i++) {
                    if (!c->foes[i].alive || c->foes[i].launched) continue;
                    float dx = c->foes[i].x - player_pos.x, dz = c->foes[i].z - player_pos.z;
                    float d = sqrtf(dx * dx + dz * dz);
                    if (d < best_d && d > 0.5f && (dx * p_fwd.x + dz * p_fwd.z) / d > 0.25f) {
                        best_d = d;
                        first = i;
                    }
                }
            }
            if (first >= 0) {
                hm_vec3 prev = muzzle;
                int cur = first;
                float dmg = 62.0f;
                for (int hop = 0; hop < 4 && cur >= 0; hop++) {
                    hit_list[hit_n++] = cur;
                    hm_vec3 tgt = hm_v3(c->foes[cur].x, c->foes[cur].y + c->foes[cur].scale * 0.9f, c->foes[cur].z);
                    /* Primary & twin whipping arc channels + violent electric spark shower + body-crawling crackles! */
                    add_bolt_seg(c, prev, tgt, 0.42f);
                    add_sparks_kind(c, tgt, 16, 13.5f, true);
                    for (int cr = 0; cr < 3; cr++) {
                        hm_vec3 c0 = hm_v3(tgt.x + (crng_f(&c->rng) - 0.5f) * 1.4f, tgt.y + (crng_f(&c->rng) - 0.5f) * 1.4f, tgt.z + (crng_f(&c->rng) - 0.5f) * 1.4f);
                        hm_vec3 c1 = hm_v3(tgt.x + (crng_f(&c->rng) - 0.5f) * 1.6f, tgt.y - 0.4f + (crng_f(&c->rng) - 0.5f) * 1.2f, tgt.z + (crng_f(&c->rng) - 0.5f) * 1.6f);
                        add_bolt_seg(c, c0, c1, 0.65f);
                    }
                    float bd = hypotf(c->foes[cur].x - player_pos.x, c->foes[cur].z - player_pos.z);
                    damage_foe(c, slice, sc, spec, cur, dmg, hm_v3_norm(hm_v3_sub(tgt, prev)), bd, false, out_hit_snd);
                    if (!c->foes[cur].alive || c->foes[cur].dying) {
                        /* Sky-answering thick lightning bolt straight down onto electrocuted foe! */
                        hm_vec3 sky = hm_v3(tgt.x + (crng_f(&c->rng) - 0.5f) * 8.0f, tgt.y + 28.0f, tgt.z + (crng_f(&c->rng) - 0.5f) * 8.0f);
                        hm_vec3 foot = hm_v3(tgt.x, hm_slice_height(slice, tgt.x, tgt.z) + 0.1f, tgt.z);
                        add_bolt_seg(c, sky, foot, 0.50f);
                        add_sparks_kind(c, foot, 18, 15.0f, true);
                    }
                    prev = tgt;
                    dmg *= 0.80f;
                    int next_f = -1;
                    float best_j = 18.0f;
                    for (int j = 0; j < HM_MAX_FOES; j++) {
                        if (!c->foes[j].alive || c->foes[j].launched) continue;
                        bool seen = false;
                        for (int h = 0; h < hit_n; h++) if (hit_list[h] == j) { seen = true; break; }
                        if (seen) continue;
                        float dx = c->foes[j].x - tgt.x, dz = c->foes[j].z - tgt.z;
                        float d = sqrtf(dx * dx + dz * dz);
                        if (d < best_j) { best_j = d; next_f = j; }
                    }
                    cur = next_f;
                }
            } else {
                /* Open-snow discharge: main arc + ground-sizzling forked arcs + electric spark burst! */
                hm_vec3 end = hm_v3_add(muzzle, hm_v3_scale(aim, 28.0f));
                end.y = hm_slice_height(slice, end.x, end.z) + 0.35f;
                add_bolt_seg(c, muzzle, end, 0.36f);
                add_sparks_kind(c, end, 18, 12.5f, true);
                for (int g = 0; g < 3; g++) {
                    float ga = crng_f(&c->rng) * 6.28318f;
                    float gr = 2.2f + crng_f(&c->rng) * 2.8f;
                    hm_vec3 ge = hm_v3(end.x + cosf(ga) * gr, hm_slice_height(slice, end.x + cosf(ga) * gr, end.z + sinf(ga) * gr) + 0.25f, end.z + sinf(ga) * gr);
                    add_bolt_seg(c, end, ge, 0.32f);
                }
            }
        } else if (c->weapon == HM_WEAP_BAZOOKA) {
            c->fire_cd = 1.05f;
            c->muzzle_flash = 0.09f;
            c->recoil_kick = 2.6f;
            float spd = 70.0f + player_speed;
            spawn_proj(c, HM_WEAP_BAZOOKA, muzzle, hm_v3_scale(aim, spd), 135.0f, 0.55f, 2.6f);
            if (out_shot_snd) *out_shot_snd = true;
            if (out_boom_snd) *out_boom_snd = true;
        }
    }

    /* Emit bright starburst muzzle flash / electric plasma corona right at barrel tip */
    if (c->muzzle_flash > 0.0f && c->gpu_orb_count < HM_MAX_GPU_ORBS) {
        bool is_elec = (c->weapon == HM_WEAP_LIGHTNING);
        float sz = is_elec ? 1.55f : ((c->weapon == HM_WEAP_FLAMER) ? 0.92f : ((c->weapon == HM_WEAP_SHOTGUN || c->weapon == HM_WEAP_BAZOOKA) ? 0.68f : 0.46f));
        c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
            muzzle.x, muzzle.y, muzzle.z, sz * (0.80f + crng_f(&c->rng) * 0.45f),
            is_elec ? 0.35f : 1.00f, is_elec ? 0.78f : 0.72f, is_elec ? 1.00f : 0.22f, is_elec ? 4.8f : 4.4f
        };
    }

    /* 3. Update Foes AI, Articulated Weapon Attacks, Ragdoll Death Tumbles & Multi-Phase Frost King Finale */
    for (int i = 0; i < HM_MAX_FOES; i++) {
        hm_foe *f = &c->foes[i];
        if (!f->alive) continue;
        if (f->hit_flash > 0.0f) f->hit_flash = fmaxf(0.0f, f->hit_flash - dt * 5.0f);
        if (f->attack_anim > 0.0f) f->attack_anim = fmaxf(0.0f, f->attack_anim - dt * 2.2f);

        if (f->dying) {
            f->dead_timer += dt;
            if (f->launched) {
                f->x += f->vx * dt; f->y += f->vy * dt; f->z += f->vz * dt;
                f->vy -= 14.0f * dt; f->heading += 8.0f * dt;
                f->fall_pitch += f->fall_vel * dt;
                if (f->y < hm_slice_height(slice, f->x, f->z) - 25.0f || f->vy < -45.0f) f->alive = false;
            } else {
                /* Ballistic knockback & ragdoll tumble onto the snow (`slopeFoes.ts` collapse) */
                float gh = hm_slice_height(slice, f->x, f->z);
                f->x += f->vx * dt; f->y += f->vy * dt; f->z += f->vz * dt;
                f->vy -= 18.0f * dt;
                if (f->y <= gh) {
                    f->y = gh;
                    if (f->vy < -2.2f) {
                        f->vy = -f->vy * 0.26f;
                        f->vx *= 0.45f; f->vz *= 0.45f;
                    } else {
                        f->vy = 0.0f;
                        float fric = expf(-6.0f * dt);
                        f->vx *= fric; f->vz *= fric;
                    }
                }
                if (f->fall_pitch < 1.52f) {
                    f->fall_pitch = fminf(1.52f, f->fall_pitch + f->fall_vel * dt);
                }
                if (f->dead_timer > 5.0f) f->alive = false;
            }
        } else {
            f->anim_phase += dt * 4.5f;
            float dx = player_pos.x - f->x, dz = player_pos.z - f->z;
            float dist = sqrtf(dx * dx + dz * dz);
            if (dist < 135.0f) {
                {
                    float chase_spd = f->kind == HM_FOE_WOLF ? 13.5f
                                    : (f->kind == HM_FOE_GOBLIN_SLED ? 7.8f
                                    : (f->kind == HM_FOE_ORC ? 5.2f : (f->kind == HM_FOE_DRAUGR ? 3.2f : (f->kind == HM_FOE_YETI ? 4.8f : 3.2f))));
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
                            f->attack_anim = 1.0f;
                            for (int p = 0; p < HM_MAX_PROJS; p++) {
                                if (!c->projs[p].active) {
                                    hm_vec3 d3 = hm_v3_norm(hm_v3(dx, (player_pos.y + 1.0f) - (f->y + 4.5f), dz));
                                    c->projs[p] = (hm_proj){ true, true, HM_WEAP_BAZOOKA,
                                        f->x, f->y + 4.5f, f->z, d3.x * 38.0f, d3.y * 38.0f, d3.z * 38.0f, 3.2f, 3.2f, 1.1f, 18.0f };
                                    break;
                                }
                            }
                        }
                        f->spire_cd -= dt;
                        if (f->spire_cd <= 0.0f && spec) {
                            f->spire_cd = (f->hp < f->max_hp * 0.5f) ? 1.8f : 3.0f;
                            f->attack_anim = 1.0f;
                            float sx = player_pos.x + p_fwd.x * 16.0f + (crng_f(&c->rng) - 0.5f) * 14.0f;
                            float sz = player_pos.z + p_fwd.z * 16.0f + (crng_f(&c->rng) - 0.5f) * 14.0f;
                            hm_spectacle_drop_spire(spec, slice, sx, sz);
                            if (f->hp < f->max_hp * 0.5f && crng_f(&c->rng) < 0.35f) {
                                spawn_foe_at(c, slice, HM_FOE_WOLF, f->x + 6.0f, f->z + 6.0f, f->heading);
                            }
                        }
                    }
                }

                if (dist < f->scale + 1.4f && f->attack_cd <= 0.0f) {
                    f->attack_cd = 1.4f;
                    f->attack_anim = 1.0f;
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
                f->hit_flash, (i == c->locked_idx && !f->dying) ? 1.0f : 0.0f, (float)f->kind,
                f->anim_phase, f->attack_anim, f->dying ? fminf(1.0f, f->dead_timer * 2.5f + 0.1f) : 0.0f, f->fall_pitch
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
        if (pr->kind == HM_WEAP_FLAMER) {
            /* Roaring pressurized liquid napalm: arcs slightly under gravity then billows upward with fierce turbulence */
            float k = 1.0f - hm_clampf(pr->life / fmaxf(pr->max_life, 0.05f), 0.0f, 1.0f);
            float drag = expf(-1.45f * dt);
            pr->vx *= drag; pr->vz *= drag;
            float toss = 9.5f * k * dt;
            pr->vx += (crng_f(&c->rng) - 0.5f) * 2.0f * toss;
            pr->vz += (crng_f(&c->rng) - 0.5f) * 2.0f * toss;
            pr->vy += (-5.2f * (1.0f - k) * (1.0f - k) + 6.8f * k) * dt;
        }

        float gh = hm_slice_height(slice, pr->x, pr->z);
        bool hit_ground = (pr->y <= gh);
        bool exploded = false;

        if (!pr->from_foe) {
            for (int fi = 0; fi < HM_MAX_FOES; fi++) {
                hm_foe *f = &c->foes[fi];
                if (!f->alive || f->dying || f->launched) continue;
                float dx = pr->x - f->x, dy = pr->y - (f->y + f->scale * 0.9f), dz = pr->z - f->z;
                float hr = f->scale * 0.95f + pr->radius;
                if (dx * dx + dy * dy + dz * dz < hr * hr) {
                    hm_vec3 hd = hm_v3_norm(hm_v3(pr->vx, 0.0f, pr->vz));
                    if (pr->kind == HM_WEAP_BAZOOKA) {
                        exploded = true;
                        if (spec) hm_spectacle_add_blast(spec, hm_v3(pr->x, pr->y, pr->z), 12.5f, 1.0f, 0.55f, 0.14f);
                        for (int fj = 0; fj < HM_MAX_FOES; fj++) {
                            if (!c->foes[fj].alive || c->foes[fj].dying || c->foes[fj].launched) continue;
                            float ex = c->foes[fj].x - pr->x, ez = c->foes[fj].z - pr->z;
                            if (ex * ex + ez * ez < 12.5f * 12.5f) {
                                float bd = hypotf(c->foes[fj].x - player_pos.x, c->foes[fj].z - player_pos.z);
                                damage_foe(c, slice, sc, spec, fj, pr->damage, hd, bd, false, out_hit_snd);
                            }
                        }
                        if (out_boom_snd) *out_boom_snd = true;
                    } else {
                        float bd = hypotf(f->x - player_pos.x, f->z - player_pos.z);
                        damage_foe(c, slice, sc, spec, fi, pr->damage, hd, bd, false, out_hit_snd);
                        if (pr->kind == HM_WEAP_FLAMER) {
                            add_fire_pool(c, f->x, hm_slice_height(slice, f->x, f->z), f->z, 1.1f, 3.8f);
                        }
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
            if (pr->kind == HM_WEAP_BAZOOKA && !exploded) {
                if (spec) hm_spectacle_add_blast(spec, hm_v3(pr->x, gh, pr->z), 11.5f, 1.0f, 0.55f, 0.14f);
                add_sparks(c, hm_v3(pr->x, gh + 0.5f, pr->z), 16, 14.0f);
                for (int fj = 0; fj < HM_MAX_FOES; fj++) {
                    if (!c->foes[fj].alive || c->foes[fj].dying || c->foes[fj].launched) continue;
                    float ex = c->foes[fj].x - pr->x, ez = c->foes[fj].z - pr->z;
                    if (ex * ex + ez * ez < 11.0f * 11.0f) {
                        float bd = hypotf(c->foes[fj].x - player_pos.x, c->foes[fj].z - player_pos.z);
                        damage_foe(c, slice, sc, spec, fj, pr->damage * 0.75f, hm_v3_norm(hm_v3(ex, 0.0f, ez)), bd, false, out_hit_snd);
                    }
                }
                if (out_boom_snd) *out_boom_snd = true;
            } else if (pr->kind == HM_WEAP_FLAMER) {
                add_fire_pool(c, pr->x, gh, pr->z, 0.9f, 3.2f);
            }
            pr->active = false;
        }

        if (pr->active) {
            hm_vec3 pp = hm_v3(pr->x, pr->y, pr->z);
            hm_vec3 pv = hm_v3(pr->vx, pr->vy, pr->vz);
            float pspd = hm_v3_len(pv);
            hm_vec3 pdir = (pspd > 1e-4f) ? hm_v3_scale(pv, 1.0f / pspd) : hm_v3(0, 0, 1);

            if (!pr->from_foe && (pr->kind == HM_WEAP_PISTOL || pr->kind == HM_WEAP_SHOTGUN || pr->kind == HM_WEAP_TOMMY)) {
                /* Exact `Gunfire` elongated 4.5 m golden tracer streak (`slopeGun.ts` L117-120)! */
                float streak = (pr->kind == HM_WEAP_SHOTGUN) ? 2.6f : 4.5f;
                hm_vec3 tail = hm_v3_sub(pp, hm_v3_scale(pdir, streak));
                emit_fx_beam(c, tail, pp, 0.042f, 1.0f, 0.78f, 0.36f, 4.0f);
            } else if (!pr->from_foe && pr->kind == HM_WEAP_BAZOOKA) {
                /* Exact `Rockets` 3D olive-drab rocket body + glowing tail flame + pale smoke trail (`slopeArms.ts` L635-675)! */
                hm_vec3 rtail = hm_v3_sub(pp, hm_v3_scale(pdir, 0.56f));
                emit_fx_beam(c, rtail, pp, 0.11f, 0.36f, 0.38f, 0.28f, 0.0f);
                if (c->gpu_orb_count < HM_MAX_GPU_ORBS) {
                    c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ rtail.x, rtail.y, rtail.z, 0.58f, 1.0f, 0.68f, 0.22f, 3.8f };
                }
                if (c->gpu_orb_count < HM_MAX_GPU_ORBS) {
                    hm_vec3 sm = hm_v3_sub(rtail, hm_v3_scale(pdir, 0.9f));
                    c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ sm.x, sm.y, sm.z, 0.42f, 0.68f, 0.68f, 0.70f, 0.35f };
                }
            } else if (c->gpu_orb_count < HM_MAX_GPU_ORBS) {
                float r = 1.0f, g = 0.88f, b = 0.35f, em = 2.4f, sz = pr->radius * 1.4f;
                if (pr->from_foe) { r = 0.45f; g = 0.85f; b = 1.0f; em = 2.2f; }
                else if (pr->kind == HM_WEAP_FLAMER) {
                    float hot = hm_clampf(pr->life / fmaxf(pr->max_life, 0.05f), 0.0f, 1.0f);
                    float age = 1.0f - hot;
                    /* Turbulent black-body fireball swelling from tight white-hot jet to roaring crimson/orange billow */
                    r = 1.0f; g = 0.24f + hot * 0.70f; b = 0.04f + hot * 0.34f;
                    em = 1.6f + hot * 3.4f;
                    sz = 0.42f + sqrtf(age) * 1.95f;
                    /* Trailing billowing oily black soot puff rising off cooling fuel */
                    if (age > 0.48f && c->gpu_orb_count + 1 < HM_MAX_GPU_ORBS) {
                        float soot_sz = sz * 1.15f;
                        c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
                            pr->x + (crng_f(&c->rng) - 0.5f) * 0.4f,
                            pr->y + 0.55f + age * 0.9f,
                            pr->z + (crng_f(&c->rng) - 0.5f) * 0.4f,
                            soot_sz, 0.07f, 0.065f, 0.06f, -(0.62f * hot)
                        };
                    }
                }
                c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ pr->x, pr->y, pr->z, sz, r, g, b, em };
            }
        }
    }

    /* 4b. Shocking High-Voltage Tesla Lightning Bolts: 3-Layer Violet/Cyan/White Twin Arcs + 2-Level Forks + Starburst Coronas! */
    for (int i = 0; i < HM_MAX_BOLTS; i++) {
        hm_bolt_seg *b = &c->bolts[i];
        if (!b->active) continue;
        b->life -= dt;
        if (b->life <= 0.0f) { b->active = false; continue; }
        float k = 1.0f - b->life / fmaxf(b->max_life, 0.01f);
        /* Fierce triple-restrike high-voltage strobe */
        float bright = (k < 0.16f) ? 1.15f : (k < 0.24f ? 0.22f : (k < 0.38f ? 1.05f : (k < 0.46f ? 0.18f : (k < 0.60f ? 0.92f : 0.85f * (1.0f - (k - 0.6f) / 0.4f)))));
        hm_vec3 p_start = hm_v3(b->x0, b->y0, b->z0);
        hm_vec3 p_end   = hm_v3(b->x1, b->y1, b->z1);
        float blen = hm_v3_len(hm_v3_sub(p_end, p_start));
        bool is_crackle = (blen < 3.5f);
        int segs = is_crackle ? 4 : 11;
        float scale_w = is_crackle ? 0.55f : (blen > 22.0f ? 1.35f : 1.05f);
        float core_w  = (0.068f * bright + 0.014f) * scale_w;
        float sh_w    = core_w * 3.1f + 0.025f;
        float aura_w  = core_w * 6.0f + 0.052f;
        float wild    = fminf(1.25f, blen * (is_crackle ? 0.22f : 0.095f));

        /* Primary jagged bolt + intertwined twin plasma arc (razor-crisp HDR electric-cyan & white-hot core + starburst coronas at impacts!) */
        hm_vec3 prev = p_start, prev_twin = p_start;
        float sharp_w = (0.062f * bright + 0.015f) * scale_w;
        for (int s = 1; s <= segs; s++) {
            float t = (float)s / (float)segs;
            hm_vec3 base_p = hm_v3(hm_lerpf(b->x0, b->x1, t), hm_lerpf(b->y0, b->y1, t), hm_lerpf(b->z0, b->z1, t));
            hm_vec3 cur = base_p;
            hm_vec3 cur_t = base_p;
            if (s < segs) {
                cur.x += (crng_f(&c->rng) - 0.5f) * 2.0f * wild;
                cur.y += (crng_f(&c->rng) - 0.5f) * 2.0f * wild;
                cur.z += (crng_f(&c->rng) - 0.5f) * 2.0f * wild;
                cur_t.x += (crng_f(&c->rng) - 0.5f) * 2.8f * wild;
                cur_t.y += (crng_f(&c->rng) - 0.5f) * 2.8f * wild;
                cur_t.z += (crng_f(&c->rng) - 0.5f) * 2.8f * wild;
            }
            /* Blinding electric-cyan & white-hot jagged primary core (high HDR emissive triggers continuous smooth bloom!) */
            emit_fx_beam(c, prev, cur, sharp_w, 0.45f, 0.85f, 1.00f, 7.60f * bright);

            if (!is_crackle) {
                /* Secondary electric-blue whipping arc intertwining around the primary channel */
                emit_fx_beam(c, prev_twin, cur_t, sharp_w * 0.58f, 0.16f, 0.56f, 1.00f, 5.80f * bright);
                /* 2-level sharp jagged forked branches shooting off into the air & snow */
                if (s > 1 && s < segs && crng_f(&c->rng) < 0.62f) {
                    hm_vec3 fdir = hm_v3_norm(hm_v3(crng_f(&c->rng) - 0.5f, crng_f(&c->rng) - 0.50f, crng_f(&c->rng) - 0.5f));
                    hm_vec3 fmid = hm_v3_add(cur, hm_v3_scale(fdir, 1.3f + crng_f(&c->rng) * 2.1f));
                    hm_vec3 fdir2 = hm_v3_norm(hm_v3_add(fdir, hm_v3((crng_f(&c->rng) - 0.5f) * 0.95f, (crng_f(&c->rng) - 0.5f) * 0.95f, (crng_f(&c->rng) - 0.5f) * 0.95f)));
                    hm_vec3 fend = hm_v3_add(fmid, hm_v3_scale(fdir2, 1.0f + crng_f(&c->rng) * 2.0f));
                    emit_fx_beam(c, cur,  fmid, sharp_w * 0.52f, 0.32f, 0.78f, 1.00f, 6.2f * bright);
                    emit_fx_beam(c, fmid, fend, sharp_w * 0.34f, 0.16f, 0.58f, 1.00f, 4.8f * bright);
                }
            }
            prev = cur;
            prev_twin = cur_t;
        }
        /* Spiky electric plasma starburst corona at bolt origin & strike target */
        if (!is_crackle && c->gpu_orb_count + 1 < HM_MAX_GPU_ORBS) {
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ b->x0, b->y0, b->z0, 1.65f * bright * scale_w, 0.28f, 0.76f, 1.00f, 4.4f * bright };
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){ b->x1, b->y1, b->z1, 3.10f * bright * scale_w, 0.28f, 0.78f, 1.00f, 5.4f * bright };
        }
        (void)core_w; (void)sh_w; (void)aura_w;
    }

    /* 4c. Incandescent Embers, Crit Gold Sparks & High-Voltage Electric Blue-White Sparks */
    for (int i = 0; i < HM_MAX_SPARKS; i++) {
        hm_spark *sp = &c->sparks[i];
        if (!sp->active) continue;
        sp->life -= dt;
        if (sp->life <= 0.0f) { sp->active = false; continue; }
        sp->vy -= (sp->electric ? 6.5f : 9.81f) * dt;
        float drag = expf(-(sp->electric ? 2.2f : 1.4f) * dt);
        sp->vx *= drag; sp->vy *= drag; sp->vz *= drag;
        sp->x += sp->vx * dt; sp->y += sp->vy * dt; sp->z += sp->vz * dt;
        float k = sp->life / fmaxf(sp->max_life, 0.01f);
        hm_vec3 cur = hm_v3(sp->x, sp->y, sp->z);
        hm_vec3 tail = hm_v3(sp->x - sp->vx * 0.055f, sp->y - sp->vy * 0.055f, sp->z - sp->vz * 0.055f);
        if (sp->electric) {
            emit_fx_beam(c, tail, cur, 0.036f * k + 0.010f, 0.35f, 0.85f, 1.00f, 4.8f * k);
        } else {
            emit_fx_beam(c, tail, cur, 0.032f * k + 0.008f, 1.00f, 0.68f + 0.25f * k, 0.16f, 4.2f * k);
        }
    }

    /* 4d. Roaring Burning Napalm Snow Pools (`Flames.pools`: tall turbulent flames, rising black oil smoke & flying embers!) */
    for (int i = 0; i < HM_MAX_POOLS; i++) {
        hm_fire_pool *fp = &c->pools[i];
        if (!fp->active) continue;
        fp->life -= dt;
        if (fp->life <= 0.0f) { fp->active = false; continue; }
        for (int fi = 0; fi < HM_MAX_FOES; fi++) {
            hm_foe *f = &c->foes[fi];
            if (!f->alive || f->dying || f->launched || f->hit_flash > 0.4f) continue;
            float dx = f->x - fp->x, dz = f->z - fp->z;
            float rr = fp->radius + f->scale * 0.7f;
            if (dx * dx + dz * dz < rr * rr) {
                damage_foe(c, slice, sc, spec, fi, 14.0f, hm_v3(0.0f, 1.0f, 0.0f), 8.0f, false, out_hit_snd);
            }
        }
        float str = fminf(1.0f, fp->life * 0.8f);
        for (int k = 0; k < 4 && c->gpu_orb_count < HM_MAX_GPU_ORBS; k++) {
            float a = crng_f(&c->rng) * 6.28318f;
            float r = sqrtf(crng_f(&c->rng)) * fp->radius;
            float h = 0.28f + crng_f(&c->rng) * 1.45f * str;
            float s = str * (0.58f + crng_f(&c->rng) * 0.62f);
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
                fp->x + cosf(a) * r, fp->y + h, fp->z + sinf(a) * r,
                s, 1.0f, 0.34f + crng_f(&c->rng) * 0.46f, 0.06f, 3.6f * str
            };
        }
        /* Billowing black oil smoke column above each burning napalm pool */
        if (c->gpu_orb_count < HM_MAX_GPU_ORBS) {
            c->gpu_orbs[c->gpu_orb_count++] = (hm_gpu_orb){
                fp->x + (crng_f(&c->rng) - 0.5f) * fp->radius,
                fp->y + 1.65f + crng_f(&c->rng) * 1.4f,
                fp->z + (crng_f(&c->rng) - 0.5f) * fp->radius,
                1.25f + crng_f(&c->rng) * 0.75f, 0.06f, 0.055f, 0.05f, -(0.55f * str)
            };
        }
        if (crng_f(&c->rng) < 0.22f) {
            add_sparks_kind(c, hm_v3(fp->x, fp->y + 0.4f, fp->z), 1, 7.5f, false);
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

        if (c->gpu_orb_count < HM_MAX_GPU_ORBS) {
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
