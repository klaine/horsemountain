#include "hm_game.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const float LOD_PRESET_SCALES[7] = { 0.45f, 1.00f, 1.75f, 2.80f, 4.20f, 6.00f, 8.50f };
static const char *LOD_PRESET_NAMES[7]  = { "Low", "Normal", "High", "Ultra", "Extreme", "Insane", "Sub-Metre+" };

static hm_mat4 hm_mat4_ortho_metal(float l, float r, float b, float t, float zn, float zf) {
    hm_mat4 m = { { 0 } };
    m.m[0]  = 2.0f / (r - l);
    m.m[5]  = 2.0f / (t - b);
    m.m[10] = 1.0f / (zn - zf);
    m.m[12] = -(r + l) / (r - l);
    m.m[13] = -(t + b) / (t - b);
    m.m[14] = zn / (zn - zf);
    m.m[15] = 1.0f;
    return m;
}

const char *hm_game_rider_name(hm_rider_kind k) {
    switch (k) {
        case HM_RIDER_MOUNTED: return "Horse & Rider";
        case HM_RIDER_SKIER:   return "Skier";
        case HM_RIDER_HORSE:   return "Horse";
        default:               return "Rider";
    }
}

const char *hm_game_weather_name(hm_weather_kind w) {
    switch (w) {
        case HM_WX_CLEAR:    return "Clear Sun";
        case HM_WX_SNOW:     return "Snowfall";
        case HM_WX_WHITEOUT: return "Whiteout";
        case HM_WX_NIGHT:    return "Aurora Night";
        default:             return "Alpine";
    }
}

bool hm_game_init(hm_game *g, const char *slope_path, const char *village_path,
                  char *err_buf, int err_cap) {
    memset(g, 0, sizeof(*g));
    if (!hm_slice_load(slope_path, &g->slice, err_buf, err_cap)) {
        return false;
    }

    hm_world_build(&g->world, &g->slice, village_path);

    g->sun_dir = hm_v3_norm((hm_vec3){ 0.64f, 0.36f, -0.68f });
    hm_slice_build_ridge_shade(&g->slice, g->sun_dir);

    if (!hm_cdlod_build(&g->cdlod, &g->slice)) {
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Failed building CDLOD quadtree");
        hm_world_free(&g->world);
        hm_slice_free(&g->slice);
        return false;
    }

    hm_score_init(&g->score);
    hm_combat_init(&g->combat);
    hm_dungeon_init(&g->dungeon, &g->slice);
    hm_village_init(&g->village, &g->world, &g->slice);
    hm_anim_init(&g->anim);
    hm_spectacle_init(&g->spectacle);
    hm_peers_init(&g->peers);

    g->fovy_deg = 54.0f;
    g->lod_preset = 2;
    g->lod_scale = LOD_PRESET_SCALES[2];
    g->micro_detail = true;
    g->ultra_materials = true;
    g->shadows_on = true;
    g->weather_on = false;
    g->minimap_on = true;
    g->bloom_on = true;
    g->slow_mo_jumps = true;
    g->time_scale = 1.0f;
    g->rider_kind = HM_RIDER_MOUNTED;
    g->weather = HM_WX_CLEAR; /* Exact browser run-0 default (`slope.ts` L4954) */
    g->cam_mode = HM_CAM_BEHIND;
    g->fps_smooth = 120.0f;

    hm_game_reset_run(g, 0);
    return true;
}

void hm_game_free(hm_game *g) {
    if (!g) return;
    hm_peers_stop(&g->peers);
    hm_score_write_save(&g->score);
    hm_world_free(&g->world);
    hm_cdlod_free(&g->cdlod);
    hm_slice_free(&g->slice);
    memset(g, 0, sizeof(*g));
}

void hm_game_reset_run(hm_game *g, int run_index) {
    if (g->slice.run_count <= 0) return;
    if (run_index < 0) run_index = g->slice.run_count - 1;
    run_index %= g->slice.run_count;
    g->active_run = run_index;
    g->dungeon.mode = HM_CAVE_NONE;

    const hm_run *r = &g->slice.runs[run_index];
    int start_idx = r->count > 3 ? 2 : 0;
    hm_vec2 p0 = r->points[start_idx];
    hm_vec2 p1 = r->points[start_idx + 1 < r->count ? start_idx + 1 : start_idx];
    float heading = atan2f(p1.x - p0.x, p1.y - p0.y);

    memset(&g->skier, 0, sizeof(g->skier));
    g->skier.x = p0.x;
    g->skier.z = p0.y;
    g->skier.y = hm_slice_height(&g->slice, p0.x, p0.y);
    g->skier.start_y = g->skier.y;
    g->skier.heading = heading;
    g->skier.ski_yaw = heading;
    g->skier.brake_side = 1.0f;
    g->skier.ground_n = hm_slice_normal(&g->slice, p0.x, p0.y);
    g->skier.speed = 6.5f;
    g->skier.vx = sinf(heading) * g->skier.speed;
    g->skier.vz = cosf(heading) * g->skier.speed;
    g->skier.down_s = (float)start_idx * r->step;

    hm_anim_stop_ragdoll(&g->anim);
    hm_world_reset_tracks(&g->world);
    hm_score_begin_run(&g->score, &g->world, run_index);
    hm_spectacle_reset(&g->spectacle);
    int keep_ret_cycle = g->ret.next_cycle;
    memset(&g->ret, 0, sizeof(g->ret));
    g->ret.next_cycle = keep_ret_cycle;
    hm_combat_populate_run(&g->combat, &g->slice, run_index, g->king_due);
    if (g->combat.enabled) {
        hm_spectacle_lay_arena(&g->spectacle, &g->slice, run_index, r->length * 0.35f);
    }
    if (g->king_due) g->king_due = false;

    hm_vec3 fwd0 = hm_v3(sinf(heading), 0.0f, cosf(heading));
    g->cam_ahead = fwd0;
    g->cam_follow = hm_v3(g->skier.x, g->skier.y, g->skier.z);
    g->cam_pos = hm_v3(g->skier.x - fwd0.x * 9.2f, g->skier.y + 3.6f, g->skier.z - fwd0.z * 9.2f);
    g->cam_target = hm_v3(g->skier.x + fwd0.x * 7.0f, g->skier.y + 1.1f, g->skier.z + fwd0.z * 7.0f);
    g->cam_yaw = heading;
    g->cam_pitch = -0.18f;
    g->fovy_deg = 54.0f;

    float gt = 0.0f;
    hm_score_medal_times(r, &gt, NULL, NULL);
    char sub[128];
    snprintf(sub, sizeof(sub), "%.1f km · %.0f m drop · %d gates · Gold %.0fs%s",
             r->length / 1000.0f, r->drop, g->score.gates_total, gt,
             g->demo_mode ? " · WATCHING DEMO" : "");
    hm_score_banner(&g->score, hm_run_label(r), sub, 3.0f);
}

void hm_game_goto_village(hm_game *g) {
    if (g->world.house_count <= 0) return;
    g->dungeon.mode = HM_CAVE_NONE;
    g->demo_mode = false;
    hm_anim_stop_ragdoll(&g->anim);

    float vx, vz, heading;
    if (g->world.square.valid) {
        vx = g->world.square.x;
        vz = g->world.square.z;
        heading = atan2f(g->world.square.ax, g->world.square.az);
    } else {
        const hm_run *r = &g->slice.runs[g->active_run];
        int idx = r->count > 38 ? r->count - 38 : 0;
        hm_vec2 p0 = r->points[idx], p1 = r->points[idx + 1 < r->count ? idx + 1 : idx];
        vx = p0.x; vz = p0.y; heading = atan2f(p1.x - p0.x, p1.y - p0.y);
    }

    g->skier.x = vx; g->skier.z = vz;
    g->skier.y = hm_slice_height(&g->slice, vx, vz);
    g->skier.heading = heading; g->skier.ski_yaw = heading;
    g->skier.ground_n = hm_slice_normal(&g->slice, vx, vz);
    g->skier.speed = 0.0f; g->skier.vx = 0.0f; g->skier.vz = 0.0f;
    g->skier.airborne = false; g->skier.fallen = false; g->skier.on_foot = true; g->skier.vy = 0.0f;
    hm_world_reset_tracks(&g->world);

    hm_vec3 fwd0 = hm_v3(sinf(heading), 0.0f, cosf(heading));
    g->cam_ahead = fwd0;
    g->cam_follow = hm_v3(g->skier.x, g->skier.y, g->skier.z);
    g->cam_pos = hm_v3(g->skier.x - fwd0.x * 7.2f, g->skier.y + 3.2f, g->skier.z - fwd0.z * 7.2f);
    g->cam_target = hm_v3(g->skier.x + fwd0.x * 6.0f, g->skier.y + 1.2f, g->skier.z + fwd0.z * 6.0f);
    g->cam_yaw = heading;
    hm_score_banner(&g->score, "THREEWATERS VILLAGE", "Walk inside the Inn, Ylva's Stall, or Lake Lodge! ([E] interact · [T] skis/walk)", 4.2f);
}

void hm_game_enter_cave(hm_game *g) {
    if (g->dungeon.mode != HM_CAVE_NONE) {
        hm_dungeon_exit_to_slope(&g->dungeon, &g->slice,
                                 &g->skier.x, &g->skier.y, &g->skier.z,
                                 &g->skier.heading, &g->skier.speed, &g->skier.vy, &g->skier.airborne);
        g->skier.on_foot = false; g->skier.fallen = false; g->skier.ski_yaw = g->skier.heading;
        return;
    }
    hm_dungeon_enter(&g->dungeon, g->active_run, &g->score, g->daily_dungeon, false, false);
}

void hm_game_enter_deeps(hm_game *g) {
    hm_dungeon_enter(&g->dungeon, g->active_run, &g->score, g->daily_dungeon, false, true);
}

void hm_game_trigger_raid(hm_game *g) {
    hm_vec3 sq = g->world.square.valid
        ? hm_v3(g->world.square.x, g->world.square.y, g->world.square.z)
        : hm_v3(g->skier.x, g->skier.y, g->skier.z);
    hm_combat_spawn_raid(&g->combat, &g->slice, sq);
    hm_score_banner(&g->score, "THREEWATERS UNDER RAID!", "Defend the Square from Orcs, Draugr & a Yeti! ([Z]/Click to fire)", 4.5f);
}

void hm_game_summon_king(hm_game *g) {
    g->combat.enabled = true;
    hm_vec3 ahead = hm_v3(g->skier.x + sinf(g->skier.heading) * 65.0f, g->skier.y, g->skier.z + cosf(g->skier.heading) * 65.0f);
    hm_combat_spawn_boss(&g->combat, &g->slice, ahead, HM_FOE_FROST_KING);
    hm_score_banner(&g->score, "THE FROST KING DESCENDS!", "Dodge falling Ice Spires · Lock ([Tab]) & fire ([Z]/Click)!", 4.2f);
}

void hm_game_toggle_orcs(hm_game *g) {
    g->combat.enabled = !g->combat.enabled;
    if (g->combat.enabled) {
        hm_combat_populate_run(&g->combat, &g->slice, g->active_run, g->king_due);
        hm_spectacle_lay_arena(&g->spectacle, &g->slice, g->active_run, g->slice.runs[g->active_run].length * 0.35f);
        hm_score_banner(&g->score, "ORC HUNT: ON", "6 Foes + Yeti Arena Boosters · [Z]/Click fire · [B] switch 3D weapon", 3.2f);
    } else {
        hm_spectacle_reset(&g->spectacle);
        hm_score_banner(&g->score, "ORC HUNT: OFF", "Pure alpine skiing & horse riding mode", 2.2f);
    }
}

void hm_game_toggle_demo(hm_game *g) {
    g->demo_mode = !g->demo_mode;
    if (g->demo_mode) {
        g->skier.on_foot = false;
        g->skier.fallen = false;
        hm_anim_stop_ragdoll(&g->anim);
        hm_score_banner(&g->score, "WATCHING DEMO RUN", "Autonomous alpine pilot carving gates & kickers (press [Shift+D] to ride)", 3.5f);
    } else {
        hm_score_banner(&g->score, "RIDE MODE", "You have the skis & reins!", 2.0f);
    }
}

void hm_game_ground_180(hm_game *g) {
    hm_skier *sk = &g->skier;
    if (sk->on_foot || sk->fallen || sk->airborne || sk->g180_active) return;
    if ((sk->brake_amt > 0.3f && fabsf(sk->speed) > 3.0f) || sk->out_bump > 0.02f) return;
    static const char *g180_names[4] = { "Pop 180", "Nose butter 180", "Smooth 180", "Tail butter 180" };
    sk->g180_active = true;
    sk->g180_kind = sk->g180_next++ % 4;
    sk->g180_t = 0.0f;
    sk->g180_dir = (fabsf(sk->ask_x) > 0.2f) ? (sk->ask_x > 0.0f ? -1.0f : 1.0f) : ((sk->g180_next & 1) ? 1.0f : -1.0f);
    hm_score_banner(&g->score, g180_names[sk->g180_kind],
                    sk->riding_switch ? "back round from switch" : "round to switch", 1.8f);
    g->sfx.trick_chime = true;
}

void hm_game_cycle_rider(hm_game *g) {
    g->rider_kind = (hm_rider_kind)((g->rider_kind + 1) % 3);
    hm_score_banner(&g->score, hm_game_rider_name(g->rider_kind), "Switched active alpine mount", 1.8f);
}

void hm_game_cycle_weather(hm_game *g) {
    g->weather = (hm_weather_kind)((g->weather + 1) % HM_WX_COUNT);
    g->weather_on = (g->weather != HM_WX_CLEAR);
    hm_score_banner(&g->score, hm_game_weather_name(g->weather),
                    g->weather == HM_WX_NIGHT ? "Headlamp & Aurora Borealis active" : "Weather shifted live", 2.4f);
}

void hm_game_set_lod_preset(hm_game *g, int preset_0_to_6) {
    if (preset_0_to_6 < 0) preset_0_to_6 = 0;
    if (preset_0_to_6 > 6) preset_0_to_6 = 6;
    g->lod_preset = preset_0_to_6;
    g->lod_scale = LOD_PRESET_SCALES[preset_0_to_6];
}

void hm_game_adjust_lod(hm_game *g, float delta_scale) {
    g->lod_scale = hm_clampf(g->lod_scale + delta_scale, 0.35f, 10.0f);
    g->lod_preset = -1;
    for (int i = 0; i < 7; i++) {
        if (fabsf(g->lod_scale - LOD_PRESET_SCALES[i]) < 0.05f) { g->lod_preset = i; break; }
    }
}

const char *hm_game_lod_name(const hm_game *g) {
    if (g->lod_preset >= 0 && g->lod_preset < 7) return LOD_PRESET_NAMES[g->lod_preset];
    return "Custom";
}

static void trigger_crash(hm_game *g, const char *reason) {
    hm_skier *sk = &g->skier;
    if (sk->fallen) return;
    sk->fallen = true;
    sk->fall_timer = 0.0f;
    sk->fall_roll = (sk->lean_angle >= 0.0f ? 1.0f : -1.0f) * 1.45f;
    sk->airborne = false;
    sk->from_kicker = false;
    sk->vy = 0.0f;
    sk->land_impulse = 1.0f;
    snprintf(sk->fall_reason, sizeof(sk->fall_reason), "%s", reason ? reason : "hard fall");
    hm_score_reset_flow(&g->score);
    hm_anim_start_ragdoll(&g->anim, hm_v3(sk->x, sk->y, sk->z), hm_v3(sk->vx, 2.5f, sk->vz), sk->heading, g->rider_kind == HM_RIDER_MOUNTED);
    g->sfx.boom = true;
    char sub[128];
    snprintf(sub, sizeof(sub), "You %s!  Press [Space] to stand up or [R] to restart run", sk->fall_reason);
    hm_score_banner(&g->score, "WIPEOUT!", sub, 3.8f);
}

static inline float smooth01(float t) {
    float u = hm_clampf(t, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static inline float ease_rate(float dt, float k) {
    return 1.0f - expf(-k * dt);
}

/* Exact `heightIn(fold, h, x, z)` from `game/slopeInvert.ts` matching GPU `terrain_vertex` 1:1! */
float hm_game_surface_height(const hm_game *g, float x, float z) {
    float h = hm_slice_height(&g->slice, x, z);
    if (!g->ret.fold_active) return h;
    float dx = x - g->ret.fold_cx, dz = z - g->ret.fold_cz;
    float d = sqrtf(dx * dx + dz * dz);
    float w = fmaxf(g->ret.fold_width, 1.0f);
    float k = 1.0f - smooth01((d - (g->ret.fold_front - w)) / w);
    float a = g->ret.fold_from_k * h + g->ret.fold_from_c;
    float b = g->ret.fold_to_k   * h + g->ret.fold_to_c;
    return a + (b - a) * k;
}

static inline float ground_with_kickers(const hm_game *g, float x, float z) {
    float h = hm_game_surface_height(g, x, z);
    return g->ret.fold_active ? h : (h + hm_world_kicker_lift(&g->world, x, z, NULL));
}

/* Evaluate exact point & tangent along the 81 m Ice Ski-Jump in-run (`slopeIce.ts` `ICE`) */
static void eval_ice_track(float s, hm_vec3 *out_local, hm_vec3 *out_dir) {
    const float tall = 58.0f;
    const float steep = 33.0f * (float)M_PI / 180.0f;
    const float table = -14.0f * (float)M_PI / 180.0f;
    s = hm_clampf(s, 0.0f, 81.0f);
    hm_vec3 cur = hm_v3(0.0f, tall, 0.4f);
    float a = steep;
    int steps = (int)floorf(s);
    float frac = s - (float)steps;
    for (int i = 1; i <= steps + 1; i++) {
        float step_l = (i <= steps) ? 1.0f : frac;
        if (i <= 55) a = steep;
        else if (i <= 75) {
            float u = (float)(i - 55) / 20.0f;
            float sm = u * u * (3.0f - 2.0f * u);
            a = steep + (table - steep) * sm;
        } else a = table;
        cur.y -= sinf(a) * step_l;
        cur.z += cosf(a) * step_l;
    }
    if (out_local) *out_local = cur;
    if (out_dir)   *out_dir   = hm_v3(0.0f, -sinf(a), cosf(a));
}

void hm_game_trigger_return(hm_game *g, int mode) {
    if (g->dungeon.mode != HM_CAVE_NONE) return;
    hm_skier *sk = &g->skier;
    sk->fallen = false;
    sk->on_foot = false;
    hm_anim_stop_ragdoll(&g->anim);

    /* If World-Inversion Fold is currently inverted and player triggers again, smoothly unfold back to normal! */
    if (g->ret.mode == HM_RET_INVERT_FOLD && g->ret.phase == 1 && (mode == 0 || mode == 3)) {
        g->ret.phase = 2;
        g->ret.fold_from_k = -1.0f; g->ret.fold_from_c = 2.0f * g->ret.fold_pivot_y;
        g->ret.fold_to_k   =  1.0f; g->ret.fold_to_c   = 0.0f;
        g->ret.fold_cx = sk->x; g->ret.fold_cz = sk->z;
        g->ret.fold_front = 0.0f; g->ret.fold_width = 120.0f; g->ret.fold_glow = 1.0f;
        hm_score_banner(&g->score, "WORLD UNFOLDING!", "Mountain restoring right-side up", 3.2f);
        g->sfx.boom = true;
        return;
    }

    int chosen = mode;
    if (chosen <= 0 || chosen > 7) {
        chosen = (g->ret.next_cycle % 7) + 1;
        g->ret.next_cycle = (g->ret.next_cycle + 1) % 7;
    }
    int keep_cycle = g->ret.next_cycle;
    memset(&g->ret, 0, sizeof(g->ret));
    g->ret.next_cycle = keep_cycle;
    g->ret.mode = (hm_return_mode)chosen;
    g->ret.phase = 0;
    g->ret.timer = 0.0f;

    /* Aim toward the summit of the active piste */
    const hm_run *r = &g->slice.runs[g->active_run];
    hm_vec2 top2 = r->points[r->count > 2 ? 2 : 0];
    float top_y = hm_slice_height(&g->slice, top2.x, top2.y);
    g->ret.ret_start = hm_v3(sk->x, hm_slice_height(&g->slice, sk->x, sk->z), sk->z);
    g->ret.ret_goal  = hm_v3(top2.x, top_y, top2.y);
    float to_top_yaw = atan2f(top2.x - sk->x, top2.y - sk->z);

    if (chosen == HM_RET_ICE_JUMP) {
        g->ret.ice_visible = true;
        g->ret.ice_x = sk->x;
        g->ret.ice_y = hm_slice_height(&g->slice, sk->x, sk->z);
        g->ret.ice_z = sk->z;
        g->ret.ice_yaw = to_top_yaw;
        g->ret.ice_rise = 0.0f;
        g->ret.ice_track_s = 0.0f;
        g->ret.ice_speed = 6.0f;
        sk->heading = to_top_yaw;
        sk->ski_yaw = to_top_yaw;
        sk->airborne = false;
        g->sfx.boom = true;
        hm_score_banner(&g->score, "ICE SKI-JUMP TOWER!", "60 m glacial tower rising — hold tight for the in-run!", 3.6f);
    } else if (chosen == HM_RET_WHIRLWIND_CHUTE) {
        g->ret.tornado_active = true;
        g->ret.tornado_x = sk->x;
        g->ret.tornado_y = hm_slice_height(&g->slice, sk->x, sk->z);
        g->ret.tornado_z = sk->z;
        g->ret.tornado_strength = 0.15f;
        g->ret.chute_open = false;
        sk->airborne = true;
        g->sfx.boom = true;
        hm_score_banner(&g->score, "ALPINE WHIRLWIND!", "Snow tornado rising — steer your parachute glide with WASD!", 4.0f);
    } else if (chosen == HM_RET_INVERT_FOLD) {
        /* Earth-Inverting World Fold (`slopeInvert.ts`)! */
        float pivot_y = hm_slice_height(&g->slice, sk->x, sk->z) + 120.0f;
        g->ret.fold_active = true;
        g->ret.fold_pivot_y = pivot_y;
        g->ret.fold_from_k =  1.0f; g->ret.fold_from_c = 0.0f;
        g->ret.fold_to_k   = -1.0f; g->ret.fold_to_c   = 2.0f * pivot_y;
        g->ret.fold_cx = sk->x; g->ret.fold_cz = sk->z;
        g->ret.fold_front = 0.0f;
        g->ret.fold_width = 115.0f;
        g->ret.fold_glow = 1.0f;
        g->ret.fold_tinge = 0.85f;
        sk->heading = to_top_yaw;
        sk->ski_yaw = to_top_yaw;
        sk->speed = fmaxf(sk->speed, 12.0f);
        g->sfx.boom = true;
        hm_score_banner(&g->score, "EARTH-INVERTING SHOCKWAVE!", "Peaks invert into valleys — ski back to the summit! ([\\] to unfold)", 4.4f);
    } else if (chosen == HM_RET_ROCKET_CART) {
        /* Playable Uphill Red Rocket Sled Cart (`slopeCart.ts`)! */
        g->ret.cart_active = true;
        g->ret.cart_thrust = 0.5f;
        sk->heading = to_top_yaw;
        sk->ski_yaw = to_top_yaw;
        sk->speed = 14.0f;
        sk->airborne = false;
        g->sfx.boom = true;
        hm_score_banner(&g->score, "UPHILL ROCKET SLED!", "Hold [W/Up] for afterburner thrust & [A/D] to drive uphill! ([\\] to hop off)", 4.2f);
    } else if (chosen == HM_RET_UFO_ABDUCT) {
        /* Metallic UFO Tractor-Beam Summit Abduction (`slopeSaucer.ts`)! */
        g->ret.ride_prop_active = true;
        g->ret.ride_prop_kind = 1; /* UFO Saucer */
        g->ret.ride_prop_x = sk->x; g->ret.ride_prop_y = sk->y + 24.0f; g->ret.ride_prop_z = sk->z;
        g->ret.ride_prop_scale = 1.65f; g->ret.ride_prop_yaw = 0.0f; g->ret.ride_prop_pitch = 0.0f;
        sk->airborne = true;
        g->sfx.trick_chime = true;
        hm_score_banner(&g->score, "UFO TRACTOR BEAM!", "Beaming you straight back to the summit!", 3.8f);
    } else if (chosen == HM_RET_SNOWMAN_DRIVE) {
        /* Giant 20 m Snowman Golf Drive (`slopeSnowman.ts`)! */
        g->ret.ride_prop_active = true;
        g->ret.ride_prop_kind = 3; /* Giant Snowman */
        g->ret.ride_prop_x = sk->x - sinf(to_top_yaw) * 4.5f;
        g->ret.ride_prop_y = hm_slice_height(&g->slice, sk->x, sk->z) - 18.0f;
        g->ret.ride_prop_z = sk->z - cosf(to_top_yaw) * 4.5f;
        g->ret.ride_prop_scale = 3.2f; g->ret.ride_prop_yaw = to_top_yaw; g->ret.ride_prop_pitch = 0.0f;
        sk->heading = to_top_yaw; sk->ski_yaw = to_top_yaw;
        sk->airborne = false;
        g->sfx.boom = true;
        hm_score_banner(&g->score, "GIANT SNOWMAN TEE-OFF!", "20 m Alpine Snowman winding up to drive you back up the peak!", 3.8f);
    } else {
        /* Vintage Alpine Biplane Sky-Hook Snag (`slopePlane.ts`)! */
        g->ret.ride_prop_active = true;
        g->ret.ride_prop_kind = 0; /* Vintage Biplane */
        g->ret.ride_prop_x = sk->x - sinf(to_top_yaw) * 55.0f;
        g->ret.ride_prop_y = sk->y + 18.0f;
        g->ret.ride_prop_z = sk->z - cosf(to_top_yaw) * 55.0f;
        g->ret.ride_prop_scale = 1.55f; g->ret.ride_prop_yaw = to_top_yaw; g->ret.ride_prop_pitch = -0.10f;
        sk->heading = to_top_yaw; sk->ski_yaw = to_top_yaw;
        g->sfx.boom = true;
        hm_score_banner(&g->score, "BIPLANE SKY-HOOK!", "Alpine Biplane diving in to airlift you back to the summit!", 3.8f);
    }
}

/* Exact `timeToSnow(p, v)` from `game/slope.ts` L2436 (60 Hz ballistic lookahead up to 6 s). */
static float time_to_snow(const hm_game *g, hm_vec3 p, hm_vec3 v) {
    const float dt = 1.0f / 60.0f;
    hm_vec3 q = p, w = v;
    for (float t = dt; t < 6.0f; t += dt) {
        w.y -= 9.81f * dt;
        q.x += w.x * dt; q.y += w.y * dt; q.z += w.z * dt;
        if (q.y <= ground_with_kickers(g, q.x, q.z)) return t;
    }
    return 6.0f;
}

/* Exact `takeOff(v, nose, plain)` from `game/slope.ts` L3168. */
static void skier_take_off(hm_game *g, hm_vec3 v, float nose, bool plain, bool want_roll) {
    hm_skier *sk = &g->skier;
    const float TURN = 6.2831853f;
    const float FLIP_RATE = 1.3f, TRICK_END = 0.42f, SLOWEST = 0.2f, HOLD = 0.6f;

    if (!plain && sk->out_bump > 0.01f) {
        v.y += (g->combat.jump_mult - 1.0f) * 3.0f; /* gear pop bonus only when boots equipped! */
    }
    float T = time_to_snow(g, hm_v3(sk->x, sk->y, sk->z), v);
    bool is_long = (T > 0.5f);
    bool spinning = !plain && is_long && fabsf(sk->ask_x) > 0.3f;
    float dir = spinning ? (sk->ask_x > 0.0f ? -1.0f : 1.0f) : 0.0f;
    bool tucked = (sk->tuck_amt > 0.55f);

    hm_air_kind stance = !is_long ? HM_AIR_HOP
                       : (tucked && !spinning) ? HM_AIR_FLIGHT
                       : (sk->tall_amt > 0.5f && !plain) ? HM_AIR_FLIP : HM_AIR_AIR;
    bool cork = tucked && spinning && (stance == HM_AIR_AIR);
    bool rolls = (stance == HM_AIR_AIR && !spinning && want_roll && !plain);
    hm_air_kind kind = rolls ? HM_AIR_ROLL : stance;
    int flips = (kind == HM_AIR_FLIP) ? 1 : 0;

    float avail = fmaxf(0.3f, T - TRICK_END - 0.1f);
    float flip_pace = hm_clampf((float)flips / (FLIP_RATE * avail), SLOWEST, 1.0f);

    sk->airborne = true;
    sk->from_kicker = (!plain && sk->out_bump > 0.01f);
    sk->air_time = 0.0f;
    sk->vx = v.x; sk->vy = v.y; sk->vz = v.z;
    sk->air_kind = kind;
    sk->air_T = T;
    sk->air_spin_to = dir * (float)M_PI;
    sk->air_flip_to = -(float)flips * TURN;
    sk->air_roll_to = rolls ? TURN : 0.0f;
    sk->air_roll_at = 0.1f;
    sk->air_roll_for = hm_clampf(T - 0.5f, 0.75f, 2.4f);
    sk->air_cork = cork ? (42.0f * (float)M_PI / 180.0f) : 0.0f;
    sk->air_spin_dir = dir;
    sk->air_holding = spinning && fabsf(sk->ask_x) > HOLD;
    sk->air_flip_hold = false;
    sk->air_done = !(spinning || flips > 0 || rolls);
    sk->air_done_t = 0.0f;
    sk->air_rate_spin = 1.0f;
    sk->air_rate_flip = flip_pace;
    sk->air_nose = nose;
    sk->air_open = 0.0f;
    sk->air_plain = plain;
    sk->air_from_x = sk->x;
    sk->air_from_z = sk->z;

    g->score.spin_rad = 0.0f;
    g->score.flip_rad = 0.0f;
    g->score.roll_rad = 0.0f;
    g->score.grab_held = false;
    g->score.grab_kind = 0;
}

static bool resolve_obstacle(hm_game *g, hm_hit_info h, hm_vec3 go) {
    if (!h.hit) return false;
    hm_skier *sk = &g->skier;
    sk->x += h.nx * h.into;
    sk->z += h.nz * h.into;
    float into = -(go.x * h.nx + go.z * h.nz);
    if (into <= 0.0f) return false;

    if (sk->grace_timer <= 0.0f && !g->demo_mode && sk->speed * into > 5.0f) {
        trigger_crash(g, h.what);
        return true;
    }
    float sx = go.x + h.nx * into, sz = go.z + h.nz * into;
    float share = sqrtf(sx * sx + sz * sz);
    sk->speed *= share;
    if (share > 1e-3f) {
        sk->heading = atan2f(sx / share, sz / share);
        sk->ski_yaw = sk->heading;
    }
    return false;
}

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h) {
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 1e-4f) dt = 1.0f / 60.0f;

    g->frame_ms = dt * 1000.0f;
    g->fps_smooth = hm_lerpf(g->fps_smooth, 1.0f / dt, 0.08f);

    /* Smooth cinematic slow-motion during big kicker tricks (`slow_mo_jumps`) */
    float want_ts = (g->slow_mo_jumps && g->skier.airborne && g->skier.from_kicker && g->skier.air_time > 0.14f && g->skier.air_time < 1.35f) ? 0.48f : 1.0f;
    g->time_scale += (want_ts - g->time_scale) * (1.0f - expf(-8.0f * dt));
    float sim_dt = dt * g->time_scale;
    if (!g->paused) g->time_sec += sim_dt;

    memset(&g->sfx, 0, sizeof(g->sfx));
    g->context_prompt[0] = '\0';

    /* Smoothly blend exact 4-state browser weather: Clear (0), Snowfall (overcast 0.45), Whiteout (gale 1.0), Night (1.0) */
    float want_night    = (g->weather == HM_WX_NIGHT) ? 1.0f : 0.0f;
    float want_whiteout = (g->weather == HM_WX_WHITEOUT) ? 1.0f : (g->weather == HM_WX_SNOW ? 0.45f : 0.0f);
    g->night_amt    = hm_lerpf(g->night_amt, want_night, 1.0f - expf(-2.4f * dt));
    g->whiteout_amt = hm_lerpf(g->whiteout_amt, want_whiteout, 1.0f - expf(-2.4f * dt));

    float aspect = viewport_h > 1.0f ? (viewport_w / viewport_h) : 1.6f;
    float fovy_rad = g->fovy_deg * (float)(M_PI / 180.0);
    g->proj_scale_y = (viewport_h > 64.0f ? viewport_h : 900.0f) / (2.0f * tanf(fovy_rad * 0.5f));

    /* ==================== MODE A: UNDERGROUND DUNGEON / DEEPS / ICE ESCAPE ==================== */
    if (g->dungeon.mode != HM_CAVE_NONE) {
        bool captive_freed = false, deeps_switch = false;
        bool atk = in->fire || in->jump;
        if (atk) g->anim.swing_timer = 1.0f;
        bool burst = hm_dungeon_step(&g->dungeon, &g->score, &g->combat,
                                     in->left, in->right, in->forward, in->stand_tall || in->brake, in->interact,
                                     atk, dt, &g->sfx.boom, &g->sfx.loot, &captive_freed, &deeps_switch);
        if (captive_freed) hm_village_add_freed_captive(&g->village, &g->world, &g->slice);
        if (g->dungeon.prompt[0]) snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->dungeon.prompt);

        hm_anim_eval(&g->anim, false, g->dungeon.mode != HM_CAVE_ICE_ESCAPE, false, false,
                     0, 0.0f, 0.0f, false, 0.0f, 1.0f, 0.0f, false,
                     HM_GRAB_NONE, (in->forward || in->stand_tall || in->brake) ? 8.0f : (g->dungeon.mode == HM_CAVE_ICE_ESCAPE ? g->dungeon.ice_speed : 0.0f),
                     g->dungeon.ice_bank, 0.0f, 0.0f, 0.0f, 0.0f, g->time_sec, dt);

        if (deeps_switch) {
            hm_game_reset_run(g, g->active_run + 1);
            return;
        }
        if (burst) {
            hm_dungeon_exit_to_slope(&g->dungeon, &g->slice,
                                     &g->skier.x, &g->skier.y, &g->skier.z,
                                     &g->skier.heading, &g->skier.speed, &g->skier.vy, &g->skier.airborne);
            g->skier.on_foot = false; g->skier.fallen = false; g->skier.from_kicker = true;
            g->skier.ski_yaw = g->skier.heading;
            g->sfx.trick_chime = true;
        } else {
            float sh = g->dungeon.shake * 0.14f;
            float jx = sinf(g->time_sec * 47.0f) * sh, jy = cosf(g->time_sec * 53.0f) * sh;
            float dist = (g->dungeon.mode == HM_CAVE_ICE_ESCAPE) ? 6.5f : 7.5f;
            float elev = (g->dungeon.mode == HM_CAVE_ICE_ESCAPE) ? 2.8f : 3.6f;
            g->cam_pos = hm_v3(g->dungeon.px - sinf(g->dungeon.pyaw) * dist + jx,
                               g->dungeon.py + elev + jy,
                               g->dungeon.pz - cosf(g->dungeon.pyaw) * dist);
            g->cam_target = hm_v3(g->dungeon.px + sinf(g->dungeon.pyaw) * 14.0f,
                                  g->dungeon.py + 1.6f,
                                  g->dungeon.pz + cosf(g->dungeon.pyaw) * 14.0f);
            g->cam_yaw = g->dungeon.pyaw;
            hm_mat4 proj = hm_mat4_perspective_metal(fovy_rad, aspect, 0.25f, 450.0f);
            hm_mat4 view = hm_mat4_look_at(g->cam_pos, g->cam_target, hm_v3(0.0f, 1.0f, 0.0f));
            g->view_proj = hm_mat4_mul(proj, view);
            return;
        }
    }

    /* ==================== MODE B: OUTDOOR ALPINE MOUNTAIN & VILLAGE ==================== */
    hm_skier *sk = &g->skier;
    sk->land_impulse = 0.0f;
    if (sk->grace_timer > 0.0f) sk->grace_timer = fmaxf(0.0f, sk->grace_timer - dt);
    bool landed_this_frame = false;
    float landing_blow = 0.0f;
    float prev_down_s = sk->down_s;

    /* Determine effective controls (Human vs Autonomous Demo Pilot — exact `easeAsk` in `slope.ts`!) */
    bool eff_left = in->left, eff_right = in->right, eff_fwd = in->forward, eff_tall = in->stand_tall, eff_brake = in->brake;
    bool eff_jump = in->jump, eff_grab = in->grab, eff_barrel = in->barrel_roll;
    float target_ask_x = 0.0f; /* -1 left .. +1 right (exact `slope.ts` sign!) */
    float target_ask_y = 0.0f; /* -1 tall .. +1 tuck */

    if (g->demo_mode && !sk->on_foot && !sk->fallen) {
        float demo_steer_l = 0.0f;
        hm_demo_pilot(&g->slice, &g->world, g->active_run, sk->x, sk->z, sk->heading, sk->down_s, sk->airborne,
                      &demo_steer_l, &eff_fwd, &eff_brake, &eff_jump, &eff_grab);
        target_ask_x = -demo_steer_l;
        target_ask_y = eff_fwd ? 1.0f : (eff_tall ? -1.0f : 0.0f);
        eff_left = (demo_steer_l > 0.2f);
        eff_right = (demo_steer_l < -0.2f);
    } else {
        bool keyed = in->left || in->right || in->forward || in->stand_tall;
        if (in->left != in->right) sk->held_turn += sim_dt;
        else sk->held_turn = 0.0f;
        /* Exact `pushed = 0.62 + 0.38 * smooth((held - 0.35) / 0.9)` from `slope.ts` L3112 */
        float pushed = 0.62f + 0.38f * smooth01((sk->held_turn - 0.35f) / 0.9f);
        if (keyed) {
            target_ask_x = ((in->right ? 1.0f : 0.0f) - (in->left ? 1.0f : 0.0f)) * pushed;
            target_ask_y = (in->forward ? 1.0f : 0.0f) - (in->stand_tall ? 1.0f : 0.0f);
        } else if (fabsf(in->steer_axis) > 0.05f) {
            target_ask_x = hm_clampf(in->steer_axis, -1.0f, 1.0f);
            target_ask_y = 0.0f;
        } else if (g->mouse_steer) {
            target_ask_x = hm_clampf(in->mouse_steer_x, -1.0f, 1.0f);
            target_ask_y = hm_clampf(in->mouse_steer_y, -1.0f, 1.0f);
        }
    }

    if (!g->paused && g->cam_mode != HM_CAM_FREE) {
        if (g->ret.mode == HM_RET_ICE_JUMP && g->ret.phase < 2) {
            /* ==================== PLAYABLE 60m ICE SKI-JUMP TOWER (`slopeIce.ts`) ==================== */
            g->ret.timer += sim_dt;
            float sy = sinf(g->ret.ice_yaw), cy = cosf(g->ret.ice_yaw);
            if (g->ret.phase == 0) {
                /* Phase 0: Ice column rises smoothly from underground to 58 m height! */
                g->ret.ice_rise = hm_clampf(g->ret.timer / 2.2f, 0.0f, 1.0f);
                float ease = smooth01(g->ret.ice_rise);
                sk->x = g->ret.ice_x;
                sk->z = g->ret.ice_z;
                sk->y = g->ret.ice_y + 58.0f * ease;
                sk->heading = g->ret.ice_yaw;
                sk->ski_yaw = g->ret.ice_yaw;
                sk->speed = 0.0f; sk->vy = 0.0f; sk->airborne = false;
                sk->tuck_amt = ease * 0.4f;
                sk->ground_n = hm_v3(0, 1, 0);
                snprintf(g->context_prompt, sizeof(g->context_prompt), "ICE SKI-JUMP TOWER RISING (%.0f m) — Prepare for launch!", 58.0f * ease);
                if (g->ret.ice_rise >= 1.0f) {
                    g->ret.phase = 1;
                    g->ret.ice_track_s = 0.0f;
                    g->ret.ice_speed = 9.0f;
                }
            } else {
                /* Phase 1: Rocket down the 33-deg snow-deck in-run & curve out to the -14-deg take-off lip! */
                hm_vec3 loc, dir;
                eval_ice_track(g->ret.ice_track_s, &loc, &dir);
                float accel = -dir.y * 14.5f + 5.5f;
                g->ret.ice_speed = fminf(46.0f, g->ret.ice_speed + accel * sim_dt);
                g->ret.ice_track_s += g->ret.ice_speed * sim_dt;
                eval_ice_track(g->ret.ice_track_s, &loc, &dir);
                sk->x = g->ret.ice_x + sy * loc.z;
                sk->y = g->ret.ice_y + loc.y;
                sk->z = g->ret.ice_z + cy * loc.z;
                sk->heading = g->ret.ice_yaw;
                sk->ski_yaw = g->ret.ice_yaw;
                sk->speed = g->ret.ice_speed;
                sk->tuck_amt = 1.0f;
                sk->airborne = false;
                sk->ground_n = hm_v3_norm(hm_v3(-sy * (-dir.y), dir.z, -cy * (-dir.y)));
                snprintf(g->context_prompt, sizeof(g->context_prompt), "MÄKIHYPPY IN-RUN: %.0f km/h — %.0f / 81 m!", sk->speed * 3.6f, g->ret.ice_track_s);
                if (g->ret.ice_track_s >= 81.0f) {
                    /* LAUNCH off the upturned table lip in a huge parabolic ski-jump V-flight! */
                    g->ret.phase = 2;
                    float launch_spd = 46.0f;
                    sk->vx = sy * launch_spd;
                    sk->vz = cy * launch_spd;
                    sk->vy = 22.0f;
                    sk->speed = launch_spd;
                    sk->airborne = true;
                    sk->from_kicker = true;
                    sk->air_time = 0.0f;
                    sk->grace_timer = 6.0f;
                    g->sfx.trick_chime = true;
                    hm_score_banner(&g->score, "GIANT ICE JUMP LAUNCH!", "Soaring across Horse Mountain!", 3.2f);
                }
            }
            goto post_physics;
        } else if (g->ret.mode == HM_RET_WHIRLWIND_CHUTE) {
            /* ==================== RISING WHIRLWIND TORNADO + STEERABLE PARACHUTE (`slopeStorm.ts` + `slopeArm.ts`) ==================== */
            g->ret.timer += sim_dt;
            if (g->ret.phase == 0) {
                /* Phase 0: 85 m Hurricane Snow Tornado builds & spirals skier 135 m up into the sky! */
                float u = hm_clampf(g->ret.timer / 3.4f, 0.0f, 1.0f);
                g->ret.tornado_strength = smooth01(u * 1.25f);
                float ang = g->ret.timer * (4.2f + u * 5.0f);
                float rad = 2.0f + u * 11.5f;
                sk->x = g->ret.tornado_x + cosf(ang) * rad;
                sk->z = g->ret.tornado_z + sinf(ang) * rad;
                sk->y = g->ret.tornado_y + 2.0f + powf(u, 1.45f) * 135.0f;
                sk->heading = ang + 1.57f;
                sk->ski_yaw = sk->heading;
                sk->vis_spin = ang * 1.5f;
                sk->airborne = true;
                sk->speed = 24.0f;
                snprintf(g->context_prompt, sizeof(g->context_prompt), "SNOW TORNADO VORTEX: Altitude +%.0f m!", sk->y - g->ret.tornado_y);
                if (u >= 1.0f) {
                    const hm_run *r = &g->slice.runs[g->active_run];
                    hm_vec2 top2 = r->points[r->count > 2 ? 2 : 0];
                    float to_top = atan2f(top2.x - sk->x, top2.y - sk->z);
                    g->ret.phase = 1;
                    g->ret.chute_open = true;
                    g->ret.tornado_active = false;
                    sk->heading = to_top;
                    sk->ski_yaw = to_top;
                    sk->vx = sinf(to_top) * 28.0f;
                    sk->vz = cosf(to_top) * 28.0f;
                    sk->vy = -4.5f;
                    sk->vis_spin = 0.0f;
                    sk->grace_timer = 5.0f;
                    g->sfx.trick_chime = true;
                    hm_score_banner(&g->score, "PARACHUTE DEPLOYED!", "Steer with [A/D] & [W/S] to land anywhere on the peak!", 3.6f);
                }
            } else {
                /* Phase 1: Steerable Alpine Parachute Glide (`slopeArm.ts`) */
                sk->heading += (-target_ask_x) * 1.45f * sim_dt;
                float glide_spd = hm_clampf(24.0f + target_ask_y * 10.0f, 12.0f, 34.0f);
                float sink_rate = hm_clampf(-6.2f - target_ask_y * 2.2f, -9.5f, -3.5f);
                sk->vx = hm_lerpf(sk->vx, sinf(sk->heading) * glide_spd, ease_rate(sim_dt, 3.2f));
                sk->vz = hm_lerpf(sk->vz, cosf(sk->heading) * glide_spd, ease_rate(sim_dt, 3.2f));
                sk->vy = hm_lerpf(sk->vy, sink_rate, ease_rate(sim_dt, 4.0f));
                sk->x += sk->vx * sim_dt;
                sk->y += sk->vy * sim_dt;
                sk->z += sk->vz * sim_dt;
                sk->speed = hypotf(sk->vx, sk->vz);
                sk->ski_yaw = sk->heading;
                sk->lean_angle = hm_lerpf(sk->lean_angle, -target_ask_x * 0.35f, ease_rate(sim_dt, 6.0f));
                g->ret.chute_sway = sk->lean_angle;
                sk->airborne = true;
                float gh = ground_with_kickers(g, sk->x, sk->z);
                snprintf(g->context_prompt, sizeof(g->context_prompt), "PARACHUTE GLIDE: Alt %.0f m · [A/D] Steer · [W/S] Dive/Flare", fmaxf(0.0f, sk->y - gh));
                if (sk->y <= gh + 0.15f) {
                    sk->y = gh;
                    sk->vy = 0.0f;
                    sk->airborne = false;
                    sk->absorb = 0.7f;
                    sk->land_impulse = 0.45f;
                    g->ret.chute_open = false;
                    g->ret.mode = HM_RET_NONE;
                    hm_score_add_points(&g->score, 500, 0.8f, "Parachute Landing!");
                    g->sfx.trick_chime = true;
                }
            }
            goto post_physics;
        } else if (g->ret.mode == HM_RET_ROCKET_CART) {
            /* ==================== DRIVABLE UPHILL RED ROCKET SLED (`slopeCart.ts`) ==================== */
            g->ret.timer += sim_dt;
            float thrust = in->forward ? 1.0f : (in->brake ? 0.0f : 0.42f);
            g->ret.cart_thrust = hm_lerpf(g->ret.cart_thrust, thrust, ease_rate(sim_dt, 8.0f));
            sk->heading += (-target_ask_x) * 1.95f * sim_dt;
            sk->ski_yaw = sk->heading;
            float want_spd = in->brake ? 3.0f : (10.0f + g->ret.cart_thrust * 32.0f);
            sk->speed = hm_lerpf(sk->speed, want_spd, ease_rate(sim_dt, 3.2f));
            sk->vx = sinf(sk->heading) * sk->speed;
            sk->vz = cosf(sk->heading) * sk->speed;
            sk->x += sk->vx * sim_dt;
            sk->z += sk->vz * sim_dt;
            float gh = hm_slice_height(&g->slice, sk->x, sk->z);
            sk->y = gh + 0.42f; /* CART_DECK = 0.42 m above runners */
            sk->ground_n = hm_slice_normal(&g->slice, sk->x, sk->z);
            sk->lean_angle = hm_lerpf(sk->lean_angle, -target_ask_x * 0.35f, ease_rate(sim_dt, 8.0f));
            sk->tuck_amt = g->ret.cart_thrust * 0.65f;
            sk->airborne = false;
            float dtop = hypotf(sk->x - g->ret.ret_goal.x, sk->z - g->ret.ret_goal.z);
            snprintf(g->context_prompt, sizeof(g->context_prompt), "ROCKET SLED: %.0f km/h · %.0f m to Summit · [W] Afterburner · [A/D] Steer", sk->speed * 3.6f, dtop);
            if (dtop < 45.0f || in->jump) {
                g->ret.cart_active = false;
                g->ret.mode = HM_RET_NONE;
                sk->y = gh;
                hm_score_banner(&g->score, dtop < 45.0f ? "SUMMIT REACHED!" : "DISMOUNTED ROCKET SLED", "Ready to carve back down!", 2.5f);
            }
            goto post_physics;
        } else if (g->ret.mode == HM_RET_UFO_ABDUCT) {
            /* ==================== METALLIC UFO TRACTOR-BEAM ABDUCTION (`slopeSaucer.ts`) ==================== */
            g->ret.timer += sim_dt;
            g->ret.ride_prop_yaw = g->time_sec * 3.2f;
            if (g->ret.phase == 0) {
                float u = hm_clampf(g->ret.timer / 2.2f, 0.0f, 1.0f);
                float e = smooth01(u);
                g->ret.ride_prop_x = g->ret.ret_start.x;
                g->ret.ride_prop_z = g->ret.ret_start.z;
                g->ret.ride_prop_y = g->ret.ret_start.y + 20.0f + sinf(g->time_sec * 3.0f) * 0.6f;
                sk->x = g->ret.ret_start.x; sk->z = g->ret.ret_start.z;
                sk->y = g->ret.ret_start.y + e * 18.0f;
                sk->vis_spin = g->ret.timer * 3.8f;
                sk->airborne = true;
                snprintf(g->context_prompt, sizeof(g->context_prompt), "UFO TRACTOR BEAM LOCKED — Rising into saucer...");
                if (u >= 1.0f) { g->ret.phase = 1; g->ret.timer = 0.0f; g->sfx.boom = true; }
            } else if (g->ret.phase == 1) {
                float u = hm_clampf(g->ret.timer / 3.4f, 0.0f, 1.0f);
                float e = smooth01(u);
                float ux = hm_lerpf(g->ret.ret_start.x, g->ret.ret_goal.x, e);
                float uz = hm_lerpf(g->ret.ret_start.z, g->ret.ret_goal.z, e);
                float gh = hm_slice_height(&g->slice, ux, uz);
                float uy = fmaxf(hm_lerpf(g->ret.ret_start.y, g->ret.ret_goal.y, e), gh) + 28.0f + sinf(u * 3.14159f) * 55.0f;
                g->ret.ride_prop_x = ux; g->ret.ride_prop_y = uy; g->ret.ride_prop_z = uz;
                sk->x = ux; sk->y = uy - 2.0f; sk->z = uz;
                sk->vis_spin = 0.0f;
                sk->heading = atan2f(g->ret.ret_goal.x - g->ret.ret_start.x, g->ret.ret_goal.z - g->ret.ret_start.z);
                sk->ski_yaw = sk->heading;
                snprintf(g->context_prompt, sizeof(g->context_prompt), "UFO WARP TO SUMMIT: %.0f%%", e * 100.0f);
                if (u >= 1.0f) { g->ret.phase = 2; g->ret.timer = 0.0f; }
            } else {
                float u = hm_clampf(g->ret.timer / 1.8f, 0.0f, 1.0f);
                float e = smooth01(u);
                g->ret.ride_prop_x = g->ret.ret_goal.x;
                g->ret.ride_prop_z = g->ret.ret_goal.z;
                g->ret.ride_prop_y = g->ret.ret_goal.y + 22.0f + u * u * 45.0f;
                sk->x = g->ret.ret_goal.x; sk->z = g->ret.ret_goal.z;
                sk->y = g->ret.ret_goal.y + (1.0f - e) * 20.0f;
                if (u >= 1.0f) {
                    sk->y = g->ret.ret_goal.y; sk->airborne = false; sk->absorb = 0.7f;
                    g->ret.ride_prop_active = false; g->ret.mode = HM_RET_NONE;
                    hm_score_banner(&g->score, "BEAMED TO THE SUMMIT!", "The UFO vanishes into the clouds", 2.8f);
                }
            }
            goto post_physics;
        } else if (g->ret.mode == HM_RET_SNOWMAN_DRIVE) {
            /* ==================== GIANT 20m SNOWMAN GOLF DRIVE + PARACHUTE (`slopeSnowman.ts`) ==================== */
            g->ret.timer += sim_dt;
            if (g->ret.phase == 0) {
                float u = hm_clampf(g->ret.timer / 2.0f, 0.0f, 1.0f);
                float e = smooth01(u);
                g->ret.ride_prop_y = g->ret.ret_start.y - 18.0f * (1.0f - e);
                g->ret.ride_prop_yaw = sk->heading + sinf(e * 3.14159f) * 1.15f; /* giant golf backswing! */
                snprintf(g->context_prompt, sizeof(g->context_prompt), "GIANT SNOWMAN WINDING UP — FORE!!");
                if (u >= 1.0f) {
                    g->ret.phase = 1;
                    g->ret.timer = 0.0f;
                    float dx = g->ret.ret_goal.x - sk->x, dz = g->ret.ret_goal.z - sk->z;
                    float d = fmaxf(hypotf(dx, dz), 1.0f);
                    sk->vx = (dx / d) * 62.0f;
                    sk->vz = (dz / d) * 62.0f;
                    sk->vy = 48.0f;
                    sk->airborne = true;
                    sk->grace_timer = 8.0f;
                    g->sfx.boom = true;
                    hm_score_banner(&g->score, "SMASHED BY THE SNOWMAN!", "Flying 200 m back up Horse Mountain!", 3.2f);
                }
            } else {
                /* Ballistic golf-ball flight; pop Alpine Parachute once descending! */
                sk->vy -= 9.81f * sim_dt;
                sk->x += sk->vx * sim_dt; sk->y += sk->vy * sim_dt; sk->z += sk->vz * sim_dt;
                sk->vis_spin += 5.5f * sim_dt;
                snprintf(g->context_prompt, sizeof(g->context_prompt), "SNOWMAN DRIVE FLIGHT: Alt +%.0f m!", fmaxf(0.0f, sk->y - hm_slice_height(&g->slice, sk->x, sk->z)));
                if (sk->vy < -4.0f) {
                    /* Transition cleanly into Steerable Parachute Glide (`HM_RET_WHIRLWIND_CHUTE` phase 1)! */
                    g->ret.mode = HM_RET_WHIRLWIND_CHUTE;
                    g->ret.phase = 1;
                    g->ret.chute_open = true;
                    g->ret.ride_prop_active = false;
                    sk->vis_spin = 0.0f;
                    g->sfx.trick_chime = true;
                    hm_score_banner(&g->score, "PARACHUTE DEPLOYED!", "Steer with [A/D] & [W/S] for touchdown!", 3.0f);
                }
            }
            goto post_physics;
        } else if (g->ret.mode == HM_RET_BIPLANE_SNAG) {
            /* ==================== VINTAGE ALPINE BIPLANE SKY-HOOK TOW (`slopePlane.ts`) ==================== */
            g->ret.timer += sim_dt;
            float yaw = atan2f(g->ret.ret_goal.x - g->ret.ret_start.x, g->ret.ret_goal.z - g->ret.ret_start.z);
            float sx = sinf(yaw), sz = cosf(yaw);
            if (g->ret.phase == 0) {
                float u = hm_clampf(g->ret.timer / 1.5f, 0.0f, 1.0f);
                g->ret.ride_prop_x = g->ret.ret_start.x - sx * 55.0f * (1.0f - u);
                g->ret.ride_prop_z = g->ret.ret_start.z - sz * 55.0f * (1.0f - u);
                g->ret.ride_prop_y = g->ret.ret_start.y + 8.0f + (1.0f - u) * 14.0f;
                g->ret.ride_prop_yaw = yaw;
                g->ret.ride_prop_pitch = 0.16f * (1.0f - u);
                snprintf(g->context_prompt, sizeof(g->context_prompt), "BIPLANE INCOMING — Grabbing Sky-Hook!");
                if (u >= 1.0f) { g->ret.phase = 1; g->ret.timer = 0.0f; g->sfx.trick_chime = true; sk->airborne = true; }
            } else {
                float u = hm_clampf(g->ret.timer / 4.2f, 0.0f, 1.0f);
                float e = smooth01(u);
                float bx = hm_lerpf(g->ret.ret_start.x, g->ret.ret_goal.x, e);
                float bz = hm_lerpf(g->ret.ret_start.z, g->ret.ret_goal.z, e);
                float gh = hm_slice_height(&g->slice, bx, bz);
                float by = fmaxf(hm_lerpf(g->ret.ret_start.y, g->ret.ret_goal.y, e), gh) + 18.0f + sinf(u * 3.14159f) * 38.0f;
                g->ret.ride_prop_x = bx; g->ret.ride_prop_y = by; g->ret.ride_prop_z = bz;
                g->ret.ride_prop_yaw = yaw;
                g->ret.ride_prop_pitch = -0.18f * cosf(u * 3.14159f);
                sk->x = bx - sx * 2.2f; sk->y = by - 6.8f; sk->z = bz - sz * 2.2f;
                sk->heading = yaw; sk->ski_yaw = yaw;
                snprintf(g->context_prompt, sizeof(g->context_prompt), "BIPLANE AIRLIFT TO SUMMIT: %.0f%%", e * 100.0f);
                if (u >= 1.0f) {
                    /* Release right above the summit under Alpine Parachute! */
                    g->ret.mode = HM_RET_WHIRLWIND_CHUTE;
                    g->ret.phase = 1;
                    g->ret.chute_open = true;
                    g->ret.ride_prop_active = false;
                    sk->vx = sx * 18.0f; sk->vz = sz * 18.0f; sk->vy = -3.0f;
                    g->sfx.trick_chime = true;
                    hm_score_banner(&g->score, "SKY-HOOK RELEASED!", "Steer your parachute onto the summit!", 3.0f);
                }
            }
            goto post_physics;
        } else if (sk->fallen) {
            sk->fall_timer += sim_dt;
            hm_anim_step_ragdoll(&g->anim, &g->slice, sim_dt);
            sk->x = g->anim.ragdoll.pos[0].x;
            sk->z = g->anim.ragdoll.pos[0].z;
            sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            sk->speed = hm_v3_len(hm_v3(g->anim.ragdoll.vel[0].x, 0.0f, g->anim.ragdoll.vel[0].z));
            sk->ground_n = hm_slice_normal(&g->slice, sk->x, sk->z);
            sk->tuck_amt = 0.0f; sk->tall_amt = 0.0f; sk->skid = 0.0f;

            snprintf(g->context_prompt, sizeof(g->context_prompt),
                     "Crashed (%s) — Press [Space] to stand up or [R] to restart run", sk->fall_reason);

            if ((in->jump && sk->fall_timer > 0.45f) || sk->fall_timer > 4.5f) {
                sk->fallen = false;
                hm_anim_stop_ragdoll(&g->anim);
                sk->lean_angle = 0.0f;
                sk->speed = fmaxf(sk->speed, 4.0f);
                sk->grace_timer = 1.4f;
                sk->ski_yaw = sk->heading;
            }
        } else if (sk->on_foot) {
            sk->heading += (-target_ask_x) * 2.2f * sim_dt;
            sk->ski_yaw = sk->heading;
            float walk = ((in->forward ? 1.0f : 0.0f) - ((in->stand_tall || in->brake) ? 1.0f : 0.0f)) * 7.2f;
            sk->speed = fabsf(walk);
            sk->vx = sinf(sk->heading) * walk;
            sk->vz = cosf(sk->heading) * walk;
            sk->x += sk->vx * sim_dt;
            sk->z += sk->vz * sim_dt;
            sk->y = hm_slice_height(&g->slice, sk->x, sk->z);

            hm_hit_info hh = hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, 0.42f, true);
            if (hh.hit) {
                sk->x += hh.nx * hh.into;
                sk->z += hh.nz * hh.into;
                sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            }
            sk->ground_n = hm_v3(0.0f, 1.0f, 0.0f);
            sk->lean_angle = 0.0f; sk->tuck_amt = 0.0f; sk->tall_amt = 0.0f; sk->absorb = 0.0f; sk->skid = 0.0f; sk->airborne = false;
        } else {
            const float G = 9.81f;
            const float TURN = 6.2831853f;
            const float SPIN_RATE = 1.9f, FLIP_RATE = 1.3f, TRICK_END = 0.42f, SLOWEST = 0.2f, HOLD = 0.6f;

            /* Exact `easeAsk` from `slope.ts` L3114-3117 */
            sk->ask_x += (target_ask_x - sk->ask_x) * ease_rate(sim_dt, 8.0f);
            sk->ask_y += (target_ask_y - sk->ask_y) * ease_rate(sim_dt, 8.0f);
            sk->tuck_amt += (fmaxf(0.0f,  sk->ask_y) - sk->tuck_amt) * ease_rate(sim_dt, 4.0f);
            sk->tall_amt += (fmaxf(0.0f, -sk->ask_y) - sk->tall_amt) * ease_rate(sim_dt, 4.0f);

            if (sk->airborne) {
                /* ==================== EXACT `stepAir(dt)` FROM `game/slope.ts` L5101 ==================== */
                sk->air_time += sim_dt;
                float vm = sqrtf(sk->vx * sk->vx + sk->vy * sk->vy + sk->vz * sk->vz);
                sk->vy -= G * sim_dt;
                /* Exact aerodynamic drag in mid-air (`-0.004 * v * dt`) */
                float air_drag = 1.0f - 0.004f * vm * sim_dt;
                sk->vx *= air_drag; sk->vy *= air_drag; sk->vz *= air_drag;
                sk->x += sk->vx * sim_dt;
                sk->y += sk->vy * sim_dt;
                sk->z += sk->vz * sim_dt;
                sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
                sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);
                sk->speed = hypotf(sk->vx, sk->vz);
                if (sk->speed > 0.5f) sk->heading = atan2f(sk->vx, sk->vz);
                /* Continuous switch orientation: exact 0 or PI (NEVER lagged `switch_blend`!) */
                sk->ski_yaw = sk->heading + (sk->riding_switch ? (float)M_PI : 0.0f);

                /* Mid-air tree / house crash check */
                float body_r = (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f;
                hm_hit_info th = hm_world_collide_tree(&g->world, sk->x, sk->z, body_r);
                if (th.hit && sk->y < hm_slice_height(&g->slice, sk->x, sk->z) + 10.0f && !g->demo_mode) {
                    trigger_crash(g, "flew into a tree"); goto post_physics;
                }
                hm_hit_info hh = hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, body_r, false);
                if (hh.hit && !g->demo_mode) {
                    trigger_crash(g, "flew into a house"); goto post_physics;
                }

                float left = time_to_snow(g, hm_v3(sk->x, sk->y, sk->z), hm_v3(sk->vx, sk->vy, sk->vz));
                float made = (!sk->air_done || (sk->air_spin_to == 0.0f && sk->air_flip_to == 0.0f && sk->air_roll_to == 0.0f))
                           ? 0.0f : smooth01((sk->air_time - sk->air_done_t - 0.12f) / 0.3f);
                sk->air_open = (sk->air_kind == HM_AIR_HOP) ? 0.0f : fmaxf(1.0f - smooth01(left / 0.4f), made);

                /* 4 Styles / Grabs (`slope.ts` L5128-5132 + Q key) */
                bool want_grab_xy = (sk->air_time > 0.12f && sk->ask_y > 0.35f && fabsf(sk->ask_x) > 0.45f);
                bool want_down    = (sk->air_time > 0.12f && sk->ask_y < -0.5f);
                if (want_grab_xy && sk->ask_x < 0.0f) { g->score.grab_kind = HM_GRAB_MUTE; g->score.grab_held = true; }
                else if (want_grab_xy && sk->ask_x > 0.0f) { g->score.grab_kind = HM_GRAB_TAIL; g->score.grab_held = true; }
                else if (want_down && sk->air_kind == HM_AIR_AIR && sk->air_spin_to == 0.0f) { g->score.grab_kind = HM_GRAB_SPREAD; g->score.grab_held = true; }
                else if (want_down && sk->air_kind == HM_AIR_FLIP) { g->score.grab_kind = HM_GRAB_LAYOUT; g->score.grab_held = true; }
                else if (eff_grab && sk->air_time > 0.12f) { g->score.grab_held = true; if (g->score.grab_kind == 0) g->score.grab_kind = HM_GRAB_MUTE; }

                /* Late turn catch within 0.3s of lip, or Barrel Roll after 0.3s in straight air (`slope.ts` L5144-5155) */
                int halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
                if (sk->air_kind == HM_AIR_AIR && !sk->air_holding && sk->air_time < 0.3f && fabsf(sk->ask_x) > HOLD && sk->ask_y < 0.35f && halves <= 1) {
                    float dir = (sk->ask_x > 0.0f) ? -1.0f : 1.0f;
                    if (sk->air_spin_dir == 0.0f) { sk->air_spin_dir = dir; sk->air_spin_to = dir * (float)M_PI; sk->air_done = false; }
                    if (sk->air_spin_dir == dir) sk->air_holding = true;
                }
                if (sk->air_kind == HM_AIR_AIR && sk->air_spin_dir == 0.0f && sk->air_flip_to == 0.0f && sk->air_roll_to == 0.0f &&
                    ((sk->air_time >= 0.3f && fabsf(sk->ask_x) > HOLD && fabsf(sk->ask_y) < 0.35f) || eff_barrel) &&
                    left - 0.4f >= 0.75f) {
                    sk->air_kind = HM_AIR_ROLL;
                    sk->air_roll_at = sk->air_time;
                    sk->air_roll_to = (sk->ask_x >= 0.0f ? 1.0f : -1.0f) * TURN;
                    sk->air_roll_for = fminf(left - 0.4f, 2.4f);
                    sk->air_done = false;
                }

                /* Hold-to-chain 180-degree spin increments (180 -> 360 -> 540 -> 720 -> 900!) */
                if (sk->air_holding) {
                    sk->air_holding = (sk->ask_x * -sk->air_spin_dir > HOLD) && (sk->ask_y < 0.35f || sk->air_time < 0.25f);
                    halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
                    if (sk->air_holding && fabsf(sk->air_spin_to - g->score.spin_rad) < (200.0f * (float)M_PI / 180.0f) && halves < 10) {
                        sk->air_spin_to += sk->air_spin_dir * (float)M_PI;
                    }
                }
                /* Hold tuck in Flip or Cork to chain Double Backflip / Double Cork */
                if (sk->air_kind == HM_AIR_FLIP) {
                    sk->air_flip_hold = (sk->air_time > 0.15f && sk->ask_y > HOLD);
                    int nflips = (int)floorf(fabsf(sk->air_flip_to) / TURN + 0.5f);
                    if (sk->air_flip_hold && fabsf(sk->air_flip_to - g->score.flip_rad) < (200.0f * (float)M_PI / 180.0f) && nflips < 2) {
                        sk->air_flip_to -= TURN;
                    }
                } else if (sk->air_cork > 0.01f && sk->air_kind == HM_AIR_AIR) {
                    sk->air_flip_hold = (sk->air_time > 0.35f && sk->ask_y > HOLD);
                    if (sk->air_flip_hold && sk->air_flip_to == 0.0f && left > 1.4f) {
                        sk->air_flip_to = -2.0f * TURN;
                        sk->air_done = false;
                    }
                }

                /* Exact auto-pacing so turns finish smoothly `TRICK_END = 0.42s` before snow (`slope.ts` L5179-5193) */
                float until = fmaxf(0.15f, left - TRICK_END);
                bool is_last = (until < 0.3f);
                if (sk->air_holding || sk->air_spin_dir == 0.0f) {
                    sk->air_rate_spin = 1.0f;
                } else {
                    float p = hm_clampf(fabsf(sk->air_spin_to - g->score.spin_rad) / (SPIN_RATE * TURN * until), SLOWEST, 1.0f);
                    sk->air_rate_spin = is_last ? fmaxf(p, sk->air_rate_spin) : p;
                }
                if (sk->air_flip_to != 0.0f) {
                    if (sk->air_flip_hold) sk->air_rate_flip = 1.0f;
                    else {
                        float p = hm_clampf(fabsf(sk->air_flip_to - g->score.flip_rad) / (FLIP_RATE * TURN * until), SLOWEST, 1.0f);
                        sk->air_rate_flip = is_last ? fmaxf(p, sk->air_rate_flip) : p;
                    }
                }
                float quick = (1.0f + 0.45f * fmaxf(0.0f, sk->ask_y)) * (1.0f - 0.5f * sk->air_open);
                float ramp_in = hm_clampf((sk->air_time + 0.08f) / 0.25f, 0.0f, 1.0f);

                /* Advance flip, spin, and eased barrel roll toward targets */
                float d_flip = sk->air_flip_to - g->score.flip_rad;
                if (fabsf(d_flip) > 1e-4f) {
                    float step_f = FLIP_RATE * sk->air_rate_flip * TURN * sim_dt * quick * fminf(1.0f, 0.3f + fabsf(d_flip)) * ramp_in;
                    g->score.flip_rad += (d_flip > 0.0f ? 1.0f : -1.0f) * fminf(fabsf(d_flip), step_f);
                }
                float d_spin = sk->air_spin_to - g->score.spin_rad;
                if (fabsf(d_spin) > 1e-4f) {
                    float step_s = SPIN_RATE * sk->air_rate_spin * TURN * sim_dt * quick * fminf(1.0f, 0.3f + fabsf(d_spin)) * ramp_in;
                    g->score.spin_rad += (d_spin > 0.0f ? 1.0f : -1.0f) * fminf(fabsf(d_spin), step_s);
                }
                if (sk->air_roll_to != 0.0f) {
                    float ru = smooth01((sk->air_time - sk->air_roll_at) / fmaxf(sk->air_roll_for, 0.2f));
                    g->score.roll_rad = sk->air_roll_to * ru;
                }
                if (!sk->air_done && fabsf(sk->air_flip_to - g->score.flip_rad) < 0.02f &&
                    fabsf(sk->air_spin_to - g->score.spin_rad) < 0.02f &&
                    fabsf(sk->air_roll_to - g->score.roll_rad) < 0.02f) {
                    sk->air_done = true;
                    sk->air_done_t = sk->air_time;
                }

                /* In mid-air, smoothly orient upright to world UP (`slope.ts` L5209) so skis don't bank sideways with terrain */
                float ne = ease_rate(sim_dt, 4.5f);
                sk->ground_n = hm_v3_norm(hm_v3(
                    hm_lerpf(sk->ground_n.x, 0.0f, ne),
                    hm_lerpf(sk->ground_n.y, 1.0f, ne),
                    hm_lerpf(sk->ground_n.z, 0.0f, ne)
                ));
                sk->lean_angle = sk->air_cork * (1.0f - sk->air_open) * (sk->air_spin_dir >= 0.0f ? 1.0f : -1.0f);
                sk->vis_spin  = g->score.spin_rad;
                sk->vis_flip  = g->score.flip_rad;
                sk->vis_roll  = g->score.roll_rad;
                sk->vis_pitch = 0.0f;

                /* Exact `land_()` check (`slope.ts` L3218-3258) */
                float g1 = ground_with_kickers(g, sk->x, sk->z);
                if (sk->y <= g1) {
                    hm_vec3 up = hm_slice_normal(&g->slice, sk->x, sk->z);
                    float into_v = sk->vx * up.x + sk->vy * up.y + sk->vz * up.z;
                    landing_blow = fmaxf(0.0f, -into_v);
                    float flip_short = fmaxf(fabsf(sk->air_flip_to - g->score.flip_rad), fabsf(sk->air_roll_to - g->score.roll_rad));
                    float spin_short = fabsf(sk->air_spin_to - g->score.spin_rad);
                    float heavy = 14.0f;
                    float hard  = heavy + (sk->from_kicker ? 0.0f : 5.0f); /* `OFF_DROP.more = 5` */

                    sk->y = g1;
                    sk->airborne = false;
                    sk->knoll_after = g->time_sec + 3.0f;
                    sk->settle_spin = g->score.spin_rad - sk->air_spin_to;
                    sk->settle_flip = g->score.flip_rad - sk->air_flip_to;
                    sk->settle_left = 0.25f;

                    if (!g->demo_mode && sk->grace_timer <= 0.0f &&
                        (flip_short > (55.0f * (float)M_PI / 180.0f) || spin_short > (75.0f * (float)M_PI / 180.0f) || landing_blow > hard)) {
                        const char *why = (landing_blow > hard) ? "landed too hard"
                                        : (flip_short > (55.0f * (float)M_PI / 180.0f) ? "short of the flip" : "short of the spin");
                        trigger_crash(g, why);
                        goto post_physics;
                    }
                    /* Keep tangential velocity along snow on landing (`along_ = v - up * into`) */
                    hm_vec3 along_v = hm_v3(sk->vx - up.x * into_v, sk->vy - up.y * into_v, sk->vz - up.z * into_v);
                    float keep = (landing_blow > heavy) ? 0.78f : (landing_blow > 9.0f ? 0.90f : 1.0f);
                    sk->speed = hm_v3_len(along_v) * keep;
                    if (hypotf(along_v.x, along_v.z) > 0.4f) sk->heading = atan2f(along_v.x, along_v.z);
                    sk->vy = 0.0f;
                    sk->from_kicker = false;

                    /* Toggle switch immediately inside `land_()` so `ski_yaw + vis_spin` is 100% continuous with ZERO snap! */
                    int landed_halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
                    if (landed_halves & 1) sk->riding_switch = !sk->riding_switch;
                    sk->ski_yaw   = sk->heading + (sk->riding_switch ? (float)M_PI : 0.0f);
                    sk->vis_spin  = sk->settle_spin;
                    sk->vis_flip  = sk->settle_flip;
                    sk->vis_roll  = 0.0f;
                    sk->vis_pitch = 0.0f;

                    /* Immediate athletic knee compression & snow-normal settle on touchdown */
                    sk->sink = hm_clampf(0.35f + landing_blow / 10.0f, 0.0f, 1.0f);
                    sk->absorb = fmaxf(sk->absorb, sk->sink * 0.72f);
                    sk->ground_n = hm_v3_norm(hm_v3(
                        hm_lerpf(sk->ground_n.x, up.x, 0.45f),
                        hm_lerpf(sk->ground_n.y, up.y, 0.45f),
                        hm_lerpf(sk->ground_n.z, up.z, 0.45f)
                    ));
                    sk->land_impulse = hm_clampf(landing_blow / 11.0f, 0.16f, 1.0f);
                    landed_this_frame = true;
                }
            } else {
                /* ==================== EXACT `stepRide(dt)` FROM `game/slope.ts` L5257 ==================== */
                const float SKID_FROM = 0.8f, CARVE_DEEP = 0.68f, SKID_TURN = 38.0f * (float)M_PI / 180.0f;

                bool braking = eff_brake || g->score.run_finished;
                if (braking && sk->brake_amt < 0.05f) {
                    sk->brake_side = (fabsf(sk->lean_angle) > 0.05f) ? (sk->lean_angle >= 0.0f ? 1.0f : -1.0f) : 1.0f;
                }
                sk->brake_amt += ((braking ? 1.0f : 0.0f) - sk->brake_amt) * ease_rate(sim_dt, 6.0f);

                /* Exact `carveOf(ask.x)` & skidded turn (`slope.ts` L2434, L5272-5274) */
                float ax = fabsf(sk->ask_x);
                float carve_x = sk->ask_x + (sk->ask_x >= 0.0f ? 1.0f : -1.0f) * hm_clampf(ax - CARVE_DEEP, 0.0f, SKID_FROM - CARVE_DEEP);
                float skid_tgt = smooth01((ax - SKID_FROM) / (0.97f - SKID_FROM)) * (1.0f - sk->brake_amt);
                sk->skid += (skid_tgt - sk->skid) * ease_rate(sim_dt, 5.0f);

                float turning = -carve_x * hm_clampf(sk->speed / 9.0f, 0.5f, 1.2f)
                              * (1.0f - 0.35f * sk->tuck_amt) * (1.0f - sk->brake_amt) * (1.0f + 0.6f * sk->skid);
                float pivot = (turning >= 0.0f ? 1.0f : -1.0f) * SKID_TURN * sk->skid;
                sk->steer_rate = turning;
                sk->heading += turning * sim_dt;

                /* Exact `shape180` Ground 180 animation (`Pop / Nose butter / Smooth / Tail butter`, `slope.ts` L3091-3100) */
                float g180_side_on = 0.0f, g180_slow = 0.0f;
                sk->g180_rot = 0.0f; sk->g180_lift = 0.0f; sk->g180_pitch = 0.0f; sk->g180_sink = 0.0f;
                if (sk->g180_active) {
                    static const float g180_T[4] = { 0.62f, 1.05f, 0.85f, 1.05f };
                    sk->g180_t += sim_dt;
                    float dur = g180_T[sk->g180_kind & 3];
                    if (sk->g180_t >= dur) {
                        sk->riding_switch = !sk->riding_switch;
                        sk->g180_active = false;
                        hm_score_add_points(&g->score, 90, 0.25f, sk->riding_switch ? "180 -> Switch!" : "180 -> Regular");
                    } else {
                        float p = sk->g180_t / dur;
                        if (sk->g180_kind == 0) {
                            /* Pop 180: crouch -> spring up 0.34 m with +9 deg nose up -> landing crouch */
                            float q = hm_clampf((p - 0.20f) / 0.62f, 0.0f, 1.0f);
                            float b1 = smooth01(p / 0.12f) * (1.0f - smooth01((p - 0.16f) / 0.08f));
                            float b2 = smooth01((p - 0.20f) / 0.12f) * (1.0f - smooth01((p - 0.68f) / 0.12f));
                            float b3 = smooth01((p - 0.78f) / 0.07f) * (1.0f - smooth01((p - 0.90f) / 0.10f));
                            sk->g180_rot   = smooth01((p - 0.24f) / 0.50f);
                            sk->g180_lift  = 0.34f * 4.0f * q * (1.0f - q);
                            sk->g180_pitch = (9.0f * (float)M_PI / 180.0f) * sinf((float)M_PI * q);
                            sk->g180_sink  = 0.55f * b1 + 0.30f * b2 + 0.45f * b3;
                        } else if (sk->g180_kind == 2) {
                            /* Smooth 180: crouched flat pivot on snow */
                            float b = smooth01(p / 0.20f) * (1.0f - smooth01((p - 0.80f) / 0.20f));
                            sk->g180_rot  = smooth01((p - 0.04f) / 0.86f);
                            sk->g180_sink = 0.35f * b;
                            g180_slow = 3.0f;
                        } else {
                            /* Nose butter (-17 deg onto tips) / Tail butter (+15 deg onto tails) */
                            float press = smooth01(p / 0.18f) * (1.0f - smooth01((p - 0.82f) / 0.18f));
                            bool is_nose = (sk->g180_kind == 1);
                            sk->g180_rot   = smooth01((p - 0.15f) / 0.70f);
                            sk->g180_pitch = (is_nose ? -17.0f : 15.0f) * ((float)M_PI / 180.0f) * press;
                            sk->g180_lift  = 0.80f * sinf(fabsf(sk->g180_pitch)) * 0.5f;
                            sk->g180_sink  = 0.18f * press;
                            g180_slow = 2.0f;
                        }
                        g180_side_on = fabsf(sinf((float)M_PI * sk->g180_rot));
                    }
                }

                hm_vec3 go = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));
                float h_xp = ground_with_kickers(g, sk->x + 0.5f, sk->z);
                float h_xm = ground_with_kickers(g, sk->x - 0.5f, sk->z);
                float h_zp = ground_with_kickers(g, sk->x, sk->z + 0.5f);
                float h_zm = ground_with_kickers(g, sk->x, sk->z - 0.5f);
                float gx = (h_xp - h_xm), gz = (h_zp - h_zm);
                float rise = gx * go.x + gz * go.z;
                float level = 1.0f / sqrtf(1.0f + rise * rise);
                float into = G / sqrtf(1.0f + gx * gx + gz * gz);

                /* Exact `DEEP` powder off-piste + `STONES` rocky grit (`slope.ts` L2208-2249) */
                const hm_run *cur_r = &g->slice.runs[g->active_run];
                float lo = -12.0f, hi = 12.0f;
                hm_run_edges(cur_r, sk->down_s, &lo, &hi);
                float out_edge = fmaxf(fmaxf(lo - sk->left_off, sk->left_off - hi), -4.0f - sk->down_s);
                float bare = (out_edge > 0.5f && sk->ground_n.y < 0.72f) ? smooth01((0.72f - sk->ground_n.y) / 0.16f) : 0.0f;
                sk->stones += (bare - sk->stones) * ease_rate(sim_dt, 12.0f);
                float want_deep = g->demo_mode ? 0.0f : smooth01((out_edge + 1.0f) / 6.0f) * (1.0f - bare);
                sk->deep += (want_deep - sk->deep) * ease_rate(sim_dt, want_deep < sk->deep ? 25.0f : 4.0f);
                float sink_max = (g->rider_kind == HM_RIDER_SKIER) ? 0.17f : 0.22f;
                sk->sunk = sk->deep * sink_max * (1.0f - 0.5f * smooth01((sk->speed - 8.0f) / 12.0f));

                /* Exact `SKATE` + `SKATE_BOOST` (auto-skates when slow < 4.5 m/s, or Spacebar boosts up to 8..24 m/s!) */
                bool can_skate = !braking && !sk->g180_active && !g->score.run_finished;
                bool boost_skate = can_skate && eff_jump;
                if (!can_skate || (!boost_skate && sk->speed >= 5.5f)) sk->skating = false;
                else if (boost_skate || sk->speed < 4.5f) sk->skating = true;
                sk->skate += ((sk->skating ? 1.0f : 0.0f) - sk->skate) * ease_rate(sim_dt, 4.0f);
                float skate_push = 0.0f;
                if (sk->skating) {
                    float quick_s = 1.0f + 0.6f * smooth01((sk->speed - 4.5f) / 9.6f);
                    sk->stride = fmodf(sk->stride + sim_dt * 1.15f * quick_s, 1.0f);
                    float q = fmodf(sk->stride, 0.5f) / 0.5f;
                    float swell = sinf((float)M_PI * fminf(1.0f, q / 0.75f));
                    swell *= swell;
                    float fading = 1.0f - smooth01((sk->speed - 8.0f) / 16.0f);
                    skate_push = (4.2f * fading + 1.2f) * swell;
                }

                /* Exact `drag` & `pull` from `slope.ts` L5294 & L5310! */
                float top_mult = g->combat.speed_mult;
                float drag = (0.0065f + (0.0037f - 0.0065f) * sk->tuck_amt + (0.012f - 0.0065f) * sk->tall_amt)
                           / (top_mult * top_mult);
                float pull = skate_push
                           - G * rise * level
                           - (0.04f + 0.5f * sk->stones * smooth01(sk->speed / 6.0f) + 0.12f * sk->deep) * into
                           - (drag + 0.005f * sk->deep) * sk->speed * sk->speed
                           - 0.05f * fabsf(turning) * sk->speed
                           - 7.0f * sk->brake_amt
                           - 6.0f * fabsf(sinf(pivot))
                           - g180_slow * g180_side_on;
                sk->speed = fmaxf(0.0f, sk->speed + pull * sim_dt);
                sk->vx = go.x * sk->speed * level;
                sk->vz = go.z * sk->speed * level;
                sk->x += sk->vx * sim_dt;
                sk->z += sk->vz * sim_dt;
                sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
                sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);

                /* Obstacle collisions (trees, boulders, houses) */
                float body_r = (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f;
                if (resolve_obstacle(g, hm_world_collide_tree(&g->world, sk->x, sk->z, body_r), go) ||
                    resolve_obstacle(g, hm_world_collide_boulder(&g->world, sk->x, sk->z, sk->y, body_r), go) ||
                    resolve_obstacle(g, hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, body_r, false), go)) {
                    goto post_physics;
                }

                /* Exact Ballistic Takeoff Check (`slope.ts` L5323-5358): ZERO double-counting of kicker vy! */
                float g1 = ground_with_kickers(g, sk->x, sk->z);
                float thrown = sk->y + sk->vy * sim_dt - 0.5f * G * sim_dt * sim_dt;
                float nose = atanf((hm_world_kicker_lift(&g->world, sk->x, sk->z, NULL)
                                  - hm_world_kicker_lift(&g->world, sk->x - go.x * 0.3f, sk->z - go.z * 0.3f, NULL)) / 0.3f);

                if (g1 < thrown - 0.03f) {
                    sk->y = thrown;
                    skier_take_off(g, hm_v3(sk->vx, sk->vy - G * sim_dt, sk->vz), nose, false, eff_barrel);
                } else {
                    sk->vy = hm_clampf((g1 - sk->y) / fmaxf(sim_dt, 1e-4f), -sk->speed, sk->speed);
                    sk->y = g1;
                    float bump_h = hm_world_kicker_lift(&g->world, sk->x, sk->z, NULL);
                    sk->out_bump = bump_h;

                    /* Exact `KNOLL` natural crest airtime (`slope.ts` L5342-5358) */
                    if (!sk->g180_active && bump_h < 0.01f && sk->speed > 19.0f && g->time_sec > sk->knoll_after) {
                        static const float ahead_t[3] = { 0.2f, 0.3f, 0.4f };
                        float min_pull = 1e9f;
                        for (int k = 0; k < 3; k++) {
                            float d = sk->speed * level * ahead_t[k];
                            float below = sk->y + sk->vy * ahead_t[k] - ground_with_kickers(g, sk->x + go.x * d, sk->z + go.z * d);
                            float pval = below / (0.5f * ahead_t[k] * ahead_t[k]);
                            if (pval < min_pull) min_pull = pval;
                        }
                        if (min_pull > 0.9f * G) {
                            float spring = 0.8f + 1.2f * smooth01((min_pull / G - 0.9f) / 0.1f);
                            sk->y += 0.005f;
                            skier_take_off(g, hm_v3(sk->vx, sk->vy + spring, sk->vz), nose, true, false);
                        }
                    }
                }

                /* Surface normal, carving lean, crouch absorption, settle smoothing & continuous ski yaw (`slope.ts` L5362-5396) */
                hm_vec3 raw_n = hm_v3_norm(hm_v3(-gx, 1.0f, -gz));
                float ne = ease_rate(sim_dt, 14.0f);
                sk->ground_n = hm_v3_norm(hm_v3(
                    hm_lerpf(sk->ground_n.x, raw_n.x, ne),
                    hm_lerpf(sk->ground_n.y, raw_n.y, ne),
                    hm_lerpf(sk->ground_n.z, raw_n.z, ne)
                ));
                float mirror = sk->riding_switch ? -1.0f : 1.0f;
                float lean_target = hm_clampf(atanf((sk->speed * turning) / G) / (48.0f * (float)M_PI / 180.0f), -1.5f, 1.5f)
                                  * (1.0f - sk->brake_amt) * (1.0f - 0.4f * sk->skid) * mirror;
                sk->lean_angle += (lean_target * 0.68f - sk->lean_angle) * ease_rate(sim_dt, 10.0f);
                sk->sink = fmaxf(0.0f, sk->sink - sim_dt * 1.5f);
                float ramp_crouch = (sk->out_bump > 0.05f) ? (0.5f * hm_clampf(sinf(nose) / 0.34f, 0.0f, 1.0f)) : 0.0f;
                float want_abs = fmaxf(fmaxf(ramp_crouch, sk->sink), sk->g180_sink);
                sk->absorb += (want_abs - sk->absorb) * ease_rate(sim_dt, 16.0f);

                /* Smoothly settle any residual landing spin/flip over 0.25s (`ride.settle` in `slope.ts` L5380-5394)! */
                float settling = smooth01(sk->settle_left / 0.25f);
                sk->settle_left = fmaxf(0.0f, sk->settle_left - sim_dt);

                float brake_pivot = sk->brake_side * (78.0f * (float)M_PI / 180.0f) * sk->brake_amt;
                float g180_yaw = sk->g180_active ? (sk->g180_dir * (float)M_PI * sk->g180_rot) : 0.0f;
                float switch_yaw = sk->riding_switch ? (float)M_PI : 0.0f; /* exact 0 or PI: zero double-spin snap! */
                sk->ski_yaw   = sk->heading + pivot + brake_pivot + switch_yaw + g180_yaw;
                sk->vis_spin  = sk->settle_spin * settling;
                sk->vis_flip  = sk->settle_flip * settling;
                sk->vis_roll  = 0.0f;
                sk->vis_pitch = sk->g180_pitch;
            }
        }

post_physics:;
        /* Step active World-Inversion Fold shockwave (`slopeInvert.ts`) & Ice Jump post-flight cleanup */
        if (g->ret.mode == HM_RET_ICE_JUMP && g->ret.phase == 2 && !sk->airborne) {
            g->ret.mode = HM_RET_NONE;
            g->ret.ice_visible = false;
        }
        if (g->ret.mode == HM_RET_INVERT_FOLD && g->ret.fold_active) {
            g->ret.fold_front += 440.0f * sim_dt;
            if (g->ret.phase == 0 && g->ret.fold_front > 2800.0f) {
                g->ret.phase = 1;
                g->ret.fold_glow = 0.0f;
            } else if (g->ret.phase == 1) {
                /* Auto-unfold when reaching the summit of the run! */
                const hm_run *rr = &g->slice.runs[g->active_run];
                hm_vec2 top2 = rr->points[rr->count > 2 ? 2 : 0];
                float dx = sk->x - top2.x, dz = sk->z - top2.y;
                if (dx * dx + dz * dz < 65.0f * 65.0f) {
                    hm_game_trigger_return(g, 3);
                }
            } else if (g->ret.phase == 2 && g->ret.fold_front > 2800.0f) {
                g->ret.fold_active = false;
                g->ret.mode = HM_RET_NONE;
                hm_score_banner(&g->score, "MOUNTAIN RESTORED!", "Ready to ski back down!", 2.8f);
            }
        }

        const hm_run *r = &g->slice.runs[g->active_run];
        hm_vec2 dir_tmp;
        hm_run_frame(r, sk->x, sk->z, sk->down_s, &sk->down_s, &sk->left_off, &dir_tmp);
        if (g->demo_mode && sk->down_s >= r->length - 40.0f) {
            hm_game_reset_run(g, (g->active_run + 1) % g->slice.run_count);
        }
    }

    /* Interactive Village Stations, Walkable Interiors, NPCs & Cave Mouths */
    hm_vec3 ppos = hm_v3(sk->x, sk->y, sk->z);
    hm_village_update(&g->village, &g->world, &g->slice, ppos, &g->score, &g->combat, sim_dt, g->time_sec);
    if (!sk->fallen) {
        if (g->village.prompt[0]) {
            snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->village.prompt);
            if (in->interact) {
                bool lift = false, king = false, crypt = false, toggle_skis = false;
                if (hm_village_interact(&g->village, &g->score, &g->combat, &lift, &king, &crypt, &toggle_skis)) {
                    g->sfx.loot = true;
                    if (king) g->king_due = true;
                    if (toggle_skis) sk->on_foot = !sk->on_foot;
                    if (crypt) hm_dungeon_enter(&g->dungeon, g->active_run, &g->score, g->daily_dungeon, true, false);
                    else if (lift) hm_game_reset_run(g, g->active_run + 1);
                }
            }
        } else if (hm_dungeon_near_mouth(&g->dungeon, g->active_run, ppos)) {
            snprintf(g->context_prompt, sizeof(g->context_prompt),
                     "[E] Enter Mountain Cave Dungeon (Procedural %s · [Shift+Y] Underground Deeps)",
                     g->daily_dungeon ? "Daily Seed" : "Crypt");
            if (in->interact) hm_game_enter_cave(g);
        }
    }

    /* Score, Tricks (Switch/Corks/Barrel Rolls/Grabs), Active-Run Slalom Gates & Medals */
    bool bad_landing = false, toggle_switch = false;
    hm_score_step(&g->score, &g->slice, &g->world, g->active_run,
                  ppos, sk->heading, sk->speed, prev_down_s, sk->down_s, sk->left_off,
                  sk->airborne, landed_this_frame,
                  eff_left, eff_right, eff_fwd, eff_brake, eff_grab, eff_barrel,
                  sim_dt, &g->sfx.gate_chime, &g->sfx.trick_chime, &bad_landing, &toggle_switch);

    /* Switch toggle & crash checks on landing are handled continuously inside `land_()` (`stepAir`). */
    (void)toggle_switch;
    (void)bad_landing;
    (void)landing_blow;

    /* Orc Hunt Combat (6 Foes + d20 Rolls + 7-Tier `slopeArms.ts` Ladder + Loot Pack) */
    hm_combat_step(&g->combat, &g->slice, &g->score, &g->spectacle, ppos, sk->heading, sk->speed,
                   in->fire, sim_dt, &g->sfx.shot, &g->sfx.boom, &g->sfx.hit, &g->sfx.loot);
    if (g->sfx.shot) g->anim.recoil = 1.0f;
    if (g->combat.swing_flash > 0.1f) g->anim.recoil = fmaxf(g->anim.recoil, g->combat.swing_flash);

    /* Spectacles, Arena Boosters, Falling Ice Spires, Blasts & Splatters */
    bool spire_hit = false, boost_chime = false;
    hm_spectacle_step(&g->spectacle, &g->slice, ppos, &sk->speed, &spire_hit, &boost_chime, sim_dt, g->time_sec);
    /* Emit glowing flames / UFO tractor beam / Biplane tow cable for active Return-to-Summit rides! */
    if (g->ret.cart_active && g->spectacle.dyn_prop_count + 2 < HM_MAX_SPEC_PROPS) {
        float fl = 0.9f + g->ret.cart_thrust * 2.4f + sinf(g->time_sec * 35.0f) * 0.25f;
        float sx = sinf(sk->heading), sz = cosf(sk->heading);
        g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
            sk->x - sx * (1.65f + fl * 0.45f), sk->y + 0.18f, sk->z - sz * (1.65f + fl * 0.45f),
            0.34f + g->ret.cart_thrust * 0.26f, 0.34f + g->ret.cart_thrust * 0.26f, fl,
            sk->heading, 0.0f, 1.0f, 0.62f + g->ret.cart_thrust * 0.32f, 0.14f, 3.8f
        };
    }
    if (g->ret.mode == HM_RET_UFO_ABDUCT && g->ret.phase != 1 && g->spectacle.dyn_prop_count < HM_MAX_SPEC_PROPS) {
        g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
            g->ret.ride_prop_x, g->ret.ride_prop_y - 11.0f, g->ret.ride_prop_z,
            3.6f, 22.0f, 3.6f, g->time_sec * 3.5f, 0.0f, 0.22f, 0.96f, 0.85f, 1.4f
        };
    }
    if (g->ret.mode == HM_RET_BIPLANE_SNAG && g->ret.phase == 1 && g->spectacle.dyn_prop_count < HM_MAX_SPEC_PROPS) {
        g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
            0.5f * (sk->x + g->ret.ride_prop_x), 0.5f * (sk->y + 1.4f + g->ret.ride_prop_y), 0.5f * (sk->z + g->ret.ride_prop_z),
            0.06f, 6.2f, 0.06f, g->ret.ride_prop_yaw, 0.22f, 0.85f, 0.82f, 0.72f, 0.4f
        };
    }
    /* Emit 90 m Hurricane Snow Tornado funnel (`slopeStorm.ts`) when Whirlwind return is active! */
    if (g->ret.tornado_active && g->ret.tornado_strength > 0.02f) {
        float st = g->ret.tornado_strength;
        float tx = g->ret.tornado_x, ty = g->ret.tornado_y, tz = g->ret.tornado_z;
        for (int ri = 0; ri < 18 && g->spectacle.dyn_prop_count < HM_MAX_SPEC_PROPS; ri++) {
            float u = (float)ri / 17.0f;
            float ang = g->time_sec * (7.5f - u * 3.0f) + (float)ri * 0.85f;
            float snake = (0.5f + u * 6.5f) * st;
            float rad = (2.4f + powf(u, 1.45f) * 28.0f) * st;
            float h = 1.5f + u * 88.0f * st;
            float sh = 0.94f - u * 0.42f;
            g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
                tx + cosf(ang) * snake, ty + h, tz + sinf(ang) * snake,
                rad, 5.2f * st + 0.8f, rad, ang, 0.08f * sinf(ang),
                sh * 0.90f, sh * 0.94f, sh, 0.12f * (1.0f - u)
            };
        }
        /* Dark rotating storm cloud canopy capping the 90 m tornado funnel */
        if (g->spectacle.dyn_prop_count < HM_MAX_SPEC_PROPS) {
            g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
                tx, ty + 92.0f * st, tz, 95.0f * st, 14.0f * st, 95.0f * st, g->time_sec * 0.4f, 0.0f,
                0.22f, 0.25f, 0.30f, 0.0f
            };
        }
    }
    if (spire_hit && !sk->fallen) {
        g->combat.player_hp = fmaxf(0.0f, g->combat.player_hp - 18.0f * (1.0f - g->combat.ward_shield));
        g->combat.hurt_flash = 1.0f;
        g->sfx.boom = true;
    }
    if (boost_chime) g->sfx.gate_chime = true;

    /* Evaluate 32-Bone GPU Skinning Palette for Skier / Walker / Horse / Mounted Rider (incl. exact `alpine.ts` weapon stances)! */
    hm_anim_eval(&g->anim, g->rider_kind == HM_RIDER_MOUNTED, sk->on_foot, sk->airborne,
                 g->combat.enabled && g->rider_kind != HM_RIDER_HORSE,
                 (int)g->combat.weapon, g->combat.aim_yaw_local, g->combat.aim_pitch,
                 g->combat.swing_active, g->combat.swing_phase, g->combat.swing_side, g->combat.recoil_kick,
                 sk->riding_switch, (hm_grab_style)g->score.grab_kind,
                 sk->speed, sk->lean_angle, sk->tuck_amt, sk->absorb, sk->skid, sk->brake_amt,
                 g->time_sec, sim_dt);

    /* Update Outdoor Camera (with cinematic side pull during slow-mo kicker airs!) */
    if (g->cam_mode == HM_CAM_FREE) {
        if (in->mouse_look) {
            g->cam_yaw  -= in->mouse_dx * 0.0045f;
            g->cam_pitch = hm_clampf(g->cam_pitch - in->mouse_dy * 0.0045f, -1.45f, 1.45f);
        }
        g->cam_yaw += ((in->left ? 1.0f : 0.0f) - (in->right ? 1.0f : 0.0f)) * 1.4f * dt;
        hm_vec3 fwd = hm_v3(sinf(g->cam_yaw) * cosf(g->cam_pitch), sinf(g->cam_pitch), cosf(g->cam_yaw) * cosf(g->cam_pitch));
        float fly_speed = in->brake ? 240.0f : 80.0f;
        if (in->forward)             g->cam_pos = hm_v3_add(g->cam_pos, hm_v3_scale(fwd, fly_speed * dt));
        if (in->jump || in->free_up) g->cam_pos.y += fly_speed * 0.6f * dt;
        if (in->free_down)           g->cam_pos.y -= fly_speed * 0.6f * dt;
        float min_h = hm_slice_height(&g->slice, g->cam_pos.x, g->cam_pos.z) + 2.5f;
        if (g->cam_pos.y < min_h) g->cam_pos.y = min_h;
        g->cam_target = hm_v3_add(g->cam_pos, hm_v3_scale(fwd, 40.0f));
    } else {
        const hm_run *r = &g->slice.runs[g->active_run];
        hm_vec2 run_dir2 = { sinf(sk->heading), cosf(sk->heading) };
        float dummy_s = sk->down_s, dummy_l = 0.0f;
        hm_run_frame(r, sk->x, sk->z, sk->down_s, &dummy_s, &dummy_l, &run_dir2);
        hm_vec3 rdir = hm_v3_norm(hm_v3(run_dir2.x, 0.0f, run_dir2.y));
        hm_vec3 sdir = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));
        hm_vec3 want_ahead = sk->on_foot ? sdir : hm_v3_norm(hm_v3_add(hm_v3_scale(rdir, 0.35f), hm_v3_scale(sdir, 0.65f)));
        g->cam_ahead = hm_v3_norm(hm_v3_add(g->cam_ahead, hm_v3_scale(hm_v3_sub(want_ahead, g->cam_ahead), 1.0f - expf(-2.6f * dt))));

        /* Soft landing cushion dip in camera follow Y so touchdowns feel weighty & grounded */
        float land_dip = (sk->airborne || sk->on_foot) ? 0.0f : (-sk->absorb * 0.26f);
        g->cam_follow.x = hm_lerpf(g->cam_follow.x, sk->x, 1.0f - expf(-7.0f * dt));
        g->cam_follow.y = hm_lerpf(g->cam_follow.y, sk->y + land_dip, 1.0f - expf(-14.0f * dt));
        g->cam_follow.z = hm_lerpf(g->cam_follow.z, sk->z, 1.0f - expf(-7.0f * dt));

        float spd_t = hm_clampf((sk->speed - 14.0f) / 16.0f, 0.0f, 1.0f);
        spd_t = spd_t * spd_t * (3.0f - 2.0f * spd_t);
        float want_fov = 54.0f + (sk->on_foot ? 0.0f : 9.0f * spd_t);
        g->fovy_deg = hm_lerpf(g->fovy_deg, want_fov, 1.0f - expf(-2.0f * dt));

        /* Overhead cutaway angle when walking inside Threewaters Inn/Shop/Lodge, or side angle in slow-mo air! */
        float slow_side = (1.0f - g->time_scale) * 9.5f;
        hm_vec3 cam_right = hm_v3(g->cam_ahead.z, 0.0f, -g->cam_ahead.x);
        float dist = g->village.in_interior ? 5.6f : (g->cam_mode == HM_CAM_HIGH ? 26.0f : (sk->on_foot ? 6.8f : 9.2f));
        float elev = g->village.in_interior ? 6.4f : (g->cam_mode == HM_CAM_HIGH ? 14.0f : (sk->on_foot ? 2.8f : 3.4f));
        hm_vec3 want_pos = hm_v3(
            g->cam_follow.x - g->cam_ahead.x * dist + cam_right.x * slow_side,
            g->cam_follow.y + elev,
            g->cam_follow.z - g->cam_ahead.z * dist + cam_right.z * slow_side
        );
        float ground_cam = hm_slice_height(&g->slice, want_pos.x, want_pos.z) + 1.4f;
        if (want_pos.y < ground_cam) want_pos.y = ground_cam;
        want_pos.y = fmaxf(want_pos.y, sk->y + (sk->on_foot ? 1.5f : 1.8f));

        hm_vec3 want_tgt = hm_v3(
            g->cam_follow.x + g->cam_ahead.x * (g->village.in_interior ? 1.2f : 7.5f),
            g->cam_follow.y + 1.1f,
            g->cam_follow.z + g->cam_ahead.z * (g->village.in_interior ? 1.2f : 7.5f)
        );
        float k_pos = 1.0f - expf(-6.0f * dt);
        float k_tgt = 1.0f - expf(-7.5f * dt);
        g->cam_pos    = hm_v3_add(g->cam_pos,    hm_v3_scale(hm_v3_sub(want_pos, g->cam_pos),    k_pos));
        g->cam_target = hm_v3_add(g->cam_target, hm_v3_scale(hm_v3_sub(want_tgt, g->cam_target), k_tgt));
        g->cam_yaw = atan2f(g->cam_ahead.x, g->cam_ahead.z);
    }

    hm_mat4 proj = hm_mat4_perspective_metal(fovy_rad, aspect, 0.5f, 9500.0f);
    hm_mat4 view = hm_mat4_look_at(g->cam_pos, g->cam_target, hm_v3(0.0f, 1.0f, 0.0f));
    g->view_proj = hm_mat4_mul(proj, view);
    hm_frustum fr = hm_frustum_from_vp(g->view_proj);

    hm_vec3 focus = (g->cam_mode == HM_CAM_FREE)
        ? hm_v3_add(g->cam_pos, hm_v3_scale(hm_v3_norm(hm_v3_sub(g->cam_target, g->cam_pos)), 45.0f))
        : hm_v3(sk->x + sinf(sk->heading) * 28.0f, sk->y, sk->z + cosf(sk->heading) * 28.0f);
    focus.x = floorf(focus.x); focus.y = floorf(focus.y); focus.z = floorf(focus.z);
    hm_vec3 sun_eye = hm_v3_add(focus, hm_v3_scale(g->sun_dir, 180.0f));
    g->shadow_vp = hm_mat4_mul(hm_mat4_ortho_metal(-95.0f, 95.0f, -95.0f, 95.0f, 10.0f, 420.0f),
                               hm_mat4_look_at(sun_eye, focus, hm_v3(0.0f, 1.0f, 0.0f)));

    hm_cdlod_select(&g->cdlod, g->cam_pos, &fr, fovy_rad, viewport_h, g->lod_scale);
    hm_world_cull_trees(&g->world, g->cam_pos, focus, &fr, g->lod_scale);
    /* Peer-to-Peer Riding Together (`hm_peers.c` / `slopePeers.ts`) */
    int pmode = g->score.run_finished ? 2 : (sk->on_foot ? 1 : 0);
    hm_peers_step(&g->peers, ppos, sk->heading, sk->speed, g->active_run, pmode, dt, g->time_sec);

    float snow_int = (g->weather == HM_WX_WHITEOUT) ? 1.0f : (g->weather == HM_WX_SNOW ? 0.55f : 0.0f);
    hm_world_update_fx(&g->world, &g->slice, g->cam_pos, ppos, sk->heading, sk->speed, sk->skid,
                       sk->airborne || sk->on_foot || sk->fallen, sk->land_impulse, snow_int, sim_dt, g->time_sec);
}
