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

    g->fovy_deg = 54.0f;
    g->lod_preset = 2;
    g->lod_scale = LOD_PRESET_SCALES[2];
    g->micro_detail = true;
    g->ultra_materials = true;
    g->shadows_on = true;
    g->weather_on = true;
    g->minimap_on = true;
    g->bloom_on = true;
    g->slow_mo_jumps = true;
    g->time_scale = 1.0f;
    g->rider_kind = HM_RIDER_MOUNTED;
    g->weather = HM_WX_SNOW;
    g->cam_mode = HM_CAM_BEHIND;
    g->fps_smooth = 120.0f;

    hm_game_reset_run(g, 0);
    return true;
}

void hm_game_free(hm_game *g) {
    if (!g) return;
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
    if (g->skier.on_foot || g->skier.fallen || g->skier.airborne) return;
    g->skier.riding_switch = !g->skier.riding_switch;
    hm_score_add_points(&g->score, 90, 0.25f, g->skier.riding_switch ? "Ground 180 -> Switch!" : "Ground 180 -> Regular");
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

    float want_night    = (g->weather == HM_WX_NIGHT) ? 1.0f : 0.0f;
    float want_whiteout = (g->weather == HM_WX_WHITEOUT) ? 1.0f : 0.0f;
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
                                     in->left, in->right, in->forward, in->brake, in->interact,
                                     atk, dt, &g->sfx.boom, &g->sfx.loot, &captive_freed, &deeps_switch);
        if (captive_freed) hm_village_add_freed_captive(&g->village, &g->world, &g->slice);
        if (g->dungeon.prompt[0]) snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->dungeon.prompt);

        hm_anim_eval(&g->anim, false, g->dungeon.mode != HM_CAVE_ICE_ESCAPE, false, false, false,
                     HM_GRAB_NONE, (in->forward || in->brake) ? 8.0f : (g->dungeon.mode == HM_CAVE_ICE_ESCAPE ? g->dungeon.ice_speed : 0.0f),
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

    /* Determine effective controls (Human vs Autonomous Demo Pilot!) */
    bool eff_left = in->left, eff_right = in->right, eff_fwd = in->forward, eff_brake = in->brake;
    bool eff_jump = in->jump, eff_grab = in->grab, eff_barrel = in->barrel_roll;
    float steer_raw = 0.0f;

    if (g->demo_mode && !sk->on_foot && !sk->fallen) {
        hm_demo_pilot(&g->slice, &g->world, g->active_run, sk->x, sk->z, sk->heading, sk->down_s, sk->airborne,
                      &steer_raw, &eff_fwd, &eff_brake, &eff_jump, &eff_grab);
        eff_left = (steer_raw > 0.2f);
        eff_right = (steer_raw < -0.2f);
    } else {
        float key_steer = (in->left ? 1.0f : 0.0f) - (in->right ? 1.0f : 0.0f);
        steer_raw = key_steer - in->steer_axis;
        if (g->mouse_steer && fabsf(key_steer) < 0.01f && fabsf(in->steer_axis) < 0.05f) {
            steer_raw = -in->mouse_steer_x;
        }
        steer_raw = hm_clampf(steer_raw, -1.0f, 1.0f);
    }
    bool want_tuck = eff_fwd || (g->mouse_steer && !g->demo_mode && in->mouse_steer_y > 0.22f && !eff_brake);

    if (!g->paused && g->cam_mode != HM_CAM_FREE) {
        if (sk->fallen) {
            sk->fall_timer += sim_dt;
            hm_anim_step_ragdoll(&g->anim, &g->slice, sim_dt);
            /* Follow ragdoll pelvis position cleanly */
            sk->x = g->anim.ragdoll.pos[0].x;
            sk->z = g->anim.ragdoll.pos[0].z;
            sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            sk->speed = hm_v3_len(hm_v3(g->anim.ragdoll.vel[0].x, 0.0f, g->anim.ragdoll.vel[0].z));
            sk->ground_n = hm_slice_normal(&g->slice, sk->x, sk->z);
            sk->tuck_amt = 0.0f; sk->skid = 0.0f;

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
            sk->heading += steer_raw * 2.2f * sim_dt;
            sk->ski_yaw = sk->heading;
            float walk = ((in->forward ? 1.0f : 0.0f) - (in->brake ? 1.0f : 0.0f)) * 7.2f;
            sk->speed = fabsf(walk);
            sk->vx = sinf(sk->heading) * walk;
            sk->vz = cosf(sk->heading) * walk;
            sk->x += sk->vx * sim_dt;
            sk->z += sk->vz * sim_dt;
            sk->y = hm_slice_height(&g->slice, sk->x, sk->z);

            /* Open front doors on Inn / Shop / Lake Lodge allow walking straight inside! */
            hm_hit_info hh = hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, 0.42f, true);
            if (hh.hit) {
                sk->x += hh.nx * hh.into;
                sk->z += hh.nz * hh.into;
                sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            }
            sk->ground_n = hm_v3(0.0f, 1.0f, 0.0f);
            sk->lean_angle = 0.0f; sk->tuck_amt = 0.0f; sk->absorb = 0.0f; sk->skid = 0.0f; sk->airborne = false;
        } else {
            const float G = 9.81f;
            float ease5  = 1.0f - expf(-5.0f * sim_dt);
            float ease6  = 1.0f - expf(-6.0f * sim_dt);
            float ease8  = 1.0f - expf(-8.0f * sim_dt);
            float ease10 = 1.0f - expf(-10.0f * sim_dt);

            sk->ask_x += (steer_raw - sk->ask_x) * ease8;
            sk->tuck_amt += ((want_tuck ? 1.0f : 0.0f) - sk->tuck_amt) * ease6;
            bool braking = eff_brake && !sk->airborne;
            if (braking && sk->brake_amt < 0.05f) {
                sk->brake_side = (fabsf(sk->lean_angle) > 0.05f) ? (sk->lean_angle >= 0.0f ? 1.0f : -1.0f) : 1.0f;
            }
            sk->brake_amt += ((braking ? 1.0f : 0.0f) - sk->brake_amt) * ease6;

            float ax = fabsf(sk->ask_x);
            float carve_mag = (ax * 0.55f + ax * ax * 1.15f) * (sk->ask_x >= 0.0f ? 1.0f : -1.0f);
            float skid_target = hm_clampf((ax - 0.72f) / 0.25f, 0.0f, 1.0f);
            skid_target = skid_target * skid_target * (3.0f - 2.0f * skid_target);
            sk->skid += (skid_target * (1.0f - sk->brake_amt) - sk->skid) * ease5;

            float spd_turn_scale = hm_clampf(sk->speed / 9.0f, 0.5f, 1.2f);
            float turning = carve_mag * spd_turn_scale * (1.0f - 0.35f * sk->tuck_amt)
                          * (1.0f - sk->brake_amt) * (1.0f + 0.6f * sk->skid);
            if (sk->airborne) turning *= 0.25f;
            sk->steer_rate = turning;
            sk->heading += turning * sim_dt;

            float skid_pivot = (turning >= 0.0f ? 1.0f : -1.0f) * 0.42f * sk->skid;
            float brake_pivot = sk->brake_side * (78.0f * (float)M_PI / 180.0f) * sk->brake_amt;
            float switch_yaw = g->anim.switch_blend * (float)M_PI;
            sk->ski_yaw = sk->heading + skid_pivot + brake_pivot + switch_yaw;

            hm_vec3 go = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));

            float lip_here = 0.0f;
            float h_here = hm_slice_height(&g->slice, sk->x, sk->z) + hm_world_kicker_lift(&g->world, sk->x, sk->z, &lip_here);
            float h_xp = hm_slice_height(&g->slice, sk->x + 0.5f, sk->z) + hm_world_kicker_lift(&g->world, sk->x + 0.5f, sk->z, NULL);
            float h_xm = hm_slice_height(&g->slice, sk->x - 0.5f, sk->z) + hm_world_kicker_lift(&g->world, sk->x - 0.5f, sk->z, NULL);
            float h_zp = hm_slice_height(&g->slice, sk->x, sk->z + 0.5f) + hm_world_kicker_lift(&g->world, sk->x, sk->z + 0.5f, NULL);
            float h_zm = hm_slice_height(&g->slice, sk->x, sk->z - 0.5f) + hm_world_kicker_lift(&g->world, sk->x, sk->z - 0.5f, NULL);
            float gx = (h_xp - h_xm), gz = (h_zp - h_zm);
            float rise = gx * go.x + gz * go.z;
            float level = 1.0f / sqrtf(1.0f + rise * rise);
            float into = G / sqrtf(1.0f + gx * gx + gz * gz);

            hm_vec3 raw_n = hm_v3_norm(hm_v3(-gx, 1.0f, -gz));
            hm_vec3 target_n = sk->airborne ? hm_v3(0.0f, 1.0f, 0.0f) : raw_n;
            float n_ease = sk->airborne ? (1.0f - expf(-2.5f * sim_dt)) : (1.0f - expf(-14.0f * sim_dt));
            sk->ground_n = hm_v3_norm(hm_v3(
                hm_lerpf(sk->ground_n.x, target_n.x, n_ease),
                hm_lerpf(sk->ground_n.y, target_n.y, n_ease),
                hm_lerpf(sk->ground_n.z, target_n.z, n_ease)
            ));

            if (!sk->airborne) {
                float top_mult = g->combat.speed_mult;
                float drag = (0.0065f + (0.0037f - 0.0065f) * sk->tuck_amt) / (top_mult * top_mult);
                float skate = (eff_fwd && sk->speed < 8.5f && !braking) ? (3.2f * (1.0f - sk->speed / 8.5f)) : 0.0f;
                float pull = skate - G * rise * level - 0.04f * into - drag * sk->speed * sk->speed
                           - 0.05f * fabsf(turning) * sk->speed - 7.5f * sk->brake_amt - 6.0f * fabsf(sinf(skid_pivot));
                sk->speed = fmaxf(0.0f, sk->speed + pull * sim_dt);
                sk->vx = go.x * sk->speed * level;
                sk->vz = go.z * sk->speed * level;

                if (eff_jump && sk->speed > 3.5f) {
                    sk->airborne = true; sk->from_kicker = false; sk->air_time = 0.0f;
                    sk->vy = fmaxf(sk->vy, 0.0f) + 5.6f * g->combat.jump_mult;
                }
            } else {
                sk->air_time += sim_dt;
                sk->vy -= G * sim_dt;
            }

            sk->x += sk->vx * sim_dt;
            sk->z += sk->vz * sim_dt;
            sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
            sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);

            if (!sk->airborne) {
                float body_r = (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f;
                if (resolve_obstacle(g, hm_world_collide_tree(&g->world, sk->x, sk->z, body_r), go) ||
                    resolve_obstacle(g, hm_world_collide_boulder(&g->world, sk->x, sk->z, sk->y, body_r), go) ||
                    resolve_obstacle(g, hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, body_r, false), go)) {
                    goto post_physics;
                }
            }

            float lip_slope = 0.0f;
            float g1 = hm_slice_height(&g->slice, sk->x, sk->z) + hm_world_kicker_lift(&g->world, sk->x, sk->z, &lip_slope);

            if (!sk->airborne) {
                float thrown = sk->y + sk->vy * sim_dt - 0.5f * G * sim_dt * sim_dt;
                if (lip_slope > 0.08f && sk->speed > 8.5f) {
                    sk->y = g1 + 0.05f;
                    sk->airborne = true; sk->from_kicker = true; sk->air_time = 0.0f;
                    sk->vy = fmaxf(sk->vy, 0.0f) + (sk->speed * lip_slope * 1.18f + 2.4f) * g->combat.jump_mult;
                    if (!g->tricks_by_hand) {
                        g->score.auto_spin_rate = (fabsf(sk->ask_x) > 0.35f) ? (sk->ask_x * 4.8f) : 0.0f;
                        g->score.auto_flip_rate = (eff_brake || (g->mouse_steer && in->mouse_steer_y < -0.35f)) ? -4.2f : 0.0f;
                        g->score.auto_roll_rate = eff_barrel ? 5.2f : 0.0f;
                    }
                } else if (g1 < thrown - 0.08f && sk->speed > 13.5f) {
                    sk->y = thrown; sk->airborne = true; sk->from_kicker = false; sk->air_time = 0.0f;
                    sk->vy -= G * sim_dt;
                } else {
                    sk->vy = hm_clampf((g1 - h_here) / fmaxf(sim_dt, 1e-4f), -sk->speed, sk->speed);
                    sk->y = g1;
                }
            } else {
                sk->y += sk->vy * sim_dt;
                if (sk->y <= g1) {
                    hm_vec3 land_n = hm_slice_normal(&g->slice, sk->x, sk->z);
                    landing_blow = -(sk->vx * land_n.x + sk->vy * land_n.y + sk->vz * land_n.z);
                    sk->y = g1; sk->airborne = false; sk->from_kicker = false; landed_this_frame = true;
                    sk->land_impulse = hm_clampf(landing_blow / 11.0f, 0.12f, 1.0f);
                    sk->absorb = hm_clampf(landing_blow / 12.0f, 0.15f, 0.92f);
                    sk->vy = 0.0f;
                }
            }

            float lean_target = hm_clampf(atanf((sk->speed * turning) / G) / (48.0f * (float)M_PI / 180.0f), -1.25f, 1.25f)
                              * (1.0f - sk->brake_amt) * (1.0f - 0.4f * sk->skid);
            sk->lean_angle += (lean_target * 0.68f - sk->lean_angle) * ease10;
            sk->absorb = fmaxf(0.0f, sk->absorb - sim_dt * 2.2f);
        }

post_physics:;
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
                bool lift = false, king = false, crypt = false;
                if (hm_village_interact(&g->village, &g->score, &g->combat, &lift, &king, &crypt)) {
                    g->sfx.loot = true;
                    if (king) g->king_due = true;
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

    if (toggle_switch) sk->riding_switch = !sk->riding_switch;
    if (landed_this_frame && !sk->fallen && !g->demo_mode && sk->grace_timer <= 0.0f) {
        if (bad_landing) trigger_crash(g, "landed mid-trick");
        else if (landing_blow > 14.5f) trigger_crash(g, "landed too hard");
    }

    /* Orc Hunt Combat (6 Foes + d20 Rolls + Frost King Spires + Loot Pack) */
    hm_combat_step(&g->combat, &g->slice, &g->score, &g->spectacle, ppos, sk->heading, sk->speed,
                   in->fire, sim_dt, &g->sfx.shot, &g->sfx.boom, &g->sfx.hit, &g->sfx.loot);
    if (g->sfx.shot) g->anim.recoil = 1.0f;

    /* Spectacles, Arena Boosters, Falling Ice Spires, Blasts & Splatters */
    bool spire_hit = false, boost_chime = false;
    hm_spectacle_step(&g->spectacle, &g->slice, ppos, &sk->speed, &spire_hit, &boost_chime, sim_dt, g->time_sec);
    if (spire_hit && !sk->fallen) {
        g->combat.player_hp = fmaxf(0.0f, g->combat.player_hp - 18.0f * (1.0f - g->combat.ward_shield));
        g->combat.hurt_flash = 1.0f;
        g->sfx.boom = true;
    }
    if (boost_chime) g->sfx.gate_chime = true;

    /* Evaluate 32-Bone GPU Skinning Palette for Skier / Walker / Horse / Mounted Rider! */
    hm_anim_eval(&g->anim, g->rider_kind == HM_RIDER_MOUNTED, sk->on_foot, sk->airborne,
                 g->combat.enabled && g->rider_kind != HM_RIDER_HORSE,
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

        g->cam_follow.x = hm_lerpf(g->cam_follow.x, sk->x, 1.0f - expf(-7.0f * dt));
        g->cam_follow.y = sk->y;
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
    hm_world_update_fx(&g->world, &g->slice, g->cam_pos, ppos, sk->heading, sk->speed, sk->skid,
                       sk->airborne || sk->on_foot || sk->fallen, sk->land_impulse, sim_dt, g->time_sec);
}
