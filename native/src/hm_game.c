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

    g->sun_dir = hm_v3_norm((hm_vec3){ 0.64f, 0.36f, -0.68f });
    hm_slice_build_ridge_shade(&g->slice, g->sun_dir);

    if (!hm_cdlod_build(&g->cdlod, &g->slice)) {
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Failed building CDLOD quadtree");
        hm_slice_free(&g->slice);
        return false;
    }

    hm_world_build(&g->world, &g->slice, village_path);
    hm_score_init(&g->score);
    hm_combat_init(&g->combat);
    hm_dungeon_init(&g->dungeon, &g->slice);
    hm_village_init(&g->village, &g->world, &g->slice);

    g->fovy_deg = 56.0f;
    g->lod_preset = 2;
    g->lod_scale = LOD_PRESET_SCALES[2];
    g->micro_detail = true;
    g->ultra_materials = true;
    g->shadows_on = true;
    g->weather_on = true;
    g->minimap_on = true;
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
    g->skier.speed = 7.5f;
    g->skier.vx = sinf(heading) * g->skier.speed;
    g->skier.vz = cosf(heading) * g->skier.speed;
    g->skier.down_s = (float)start_idx * r->step;

    hm_world_reset_tracks(&g->world);
    hm_score_begin_run(&g->score, &g->world, run_index);
    hm_combat_populate_run(&g->combat, &g->slice, run_index, g->king_due);
    if (g->king_due) g->king_due = false;

    float bx = -sinf(heading), bz = -cosf(heading);
    g->cam_pos = hm_v3(g->skier.x + bx * 10.5f, g->skier.y + 4.4f, g->skier.z + bz * 10.5f);
    g->cam_target = hm_v3(g->skier.x + sinf(heading) * 16.0f, g->skier.y + 1.4f, g->skier.z + cosf(heading) * 16.0f);
    g->cam_yaw = heading;
    g->cam_pitch = -0.20f;
}

void hm_game_goto_village(hm_game *g) {
    if (g->world.house_count <= 0) return;
    g->dungeon.mode = HM_CAVE_NONE;
    const hm_run *r = &g->slice.runs[g->active_run];
    int idx = r->count > 38 ? r->count - 38 : 0;
    hm_vec2 p0 = r->points[idx];
    hm_vec2 p1 = r->points[idx + 1 < r->count ? idx + 1 : idx];
    float heading = atan2f(p1.x - p0.x, p1.y - p0.y);

    g->skier.x = p0.x;
    g->skier.z = p0.y;
    g->skier.y = hm_slice_height(&g->slice, p0.x, p0.y);
    g->skier.heading = heading;
    g->skier.speed = 8.0f;
    g->skier.vx = sinf(heading) * g->skier.speed;
    g->skier.vz = cosf(heading) * g->skier.speed;
    g->skier.airborne = false;
    g->skier.vy = 0.0f;
    hm_world_reset_tracks(&g->world);

    float bx = -sinf(heading), bz = -cosf(heading);
    g->cam_pos = hm_v3(g->skier.x + bx * 11.0f, g->skier.y + 5.0f, g->skier.z + bz * 11.0f);
    g->cam_target = hm_v3(g->skier.x + sinf(heading) * 20.0f, g->skier.y + 1.5f, g->skier.z + cosf(heading) * 20.0f);
    g->cam_yaw = heading;
    hm_score_banner(&g->score, "THREEWATERS VILLAGE", "Explore the Inn, Smithy, Church, Lake Lodge & Lift ([E] interact, [T] walk)", 4.0f);
}

void hm_game_enter_cave(hm_game *g) {
    if (g->dungeon.mode != HM_CAVE_NONE) {
        /* Leave cave back onto the piste */
        hm_dungeon_exit_to_slope(&g->dungeon, &g->slice,
                                 &g->skier.x, &g->skier.y, &g->skier.z,
                                 &g->skier.heading, &g->skier.speed, &g->skier.vy, &g->skier.airborne);
        return;
    }
    hm_dungeon_enter(&g->dungeon, g->active_run, &g->score);
}

void hm_game_summon_king(hm_game *g) {
    g->combat.enabled = true;
    hm_vec3 ahead = hm_v3(
        g->skier.x + sinf(g->skier.heading) * 65.0f,
        g->skier.y,
        g->skier.z + cosf(g->skier.heading) * 65.0f
    );
    hm_combat_spawn_boss(&g->combat, &g->slice, ahead, HM_FOE_FROST_KING);
    hm_score_banner(&g->score, "THE FROST KING DESCENDS!", "Lock on ([Tab]) and unleash your arsenal ([Z]/Click)!", 4.0f);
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

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h) {
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 1e-4f) dt = 1.0f / 60.0f;

    g->frame_ms = dt * 1000.0f;
    g->fps_smooth = hm_lerpf(g->fps_smooth, 1.0f / dt, 0.08f);
    if (!g->paused) g->time_sec += dt;

    memset(&g->sfx, 0, sizeof(g->sfx));
    g->context_prompt[0] = '\0';

    /* Smooth weather / hour transitions */
    float want_night    = (g->weather == HM_WX_NIGHT) ? 1.0f : 0.0f;
    float want_whiteout = (g->weather == HM_WX_WHITEOUT) ? 1.0f : 0.0f;
    g->night_amt    = hm_lerpf(g->night_amt, want_night, 1.0f - expf(-2.4f * dt));
    g->whiteout_amt = hm_lerpf(g->whiteout_amt, want_whiteout, 1.0f - expf(-2.4f * dt));

    float aspect = viewport_h > 1.0f ? (viewport_w / viewport_h) : 1.6f;
    float fovy_rad = g->fovy_deg * (float)(M_PI / 180.0);
    g->proj_scale_y = (viewport_h > 64.0f ? viewport_h : 900.0f) / (2.0f * tanf(fovy_rad * 0.5f));

    /* ==================== MODE A: UNDERGROUND DUNGEON / ICE ESCAPE TUNNEL ==================== */
    if (g->dungeon.mode != HM_CAVE_NONE) {
        bool burst = hm_dungeon_step(&g->dungeon, &g->score, &g->combat,
                                     in->left, in->right, in->forward, in->brake, in->interact,
                                     in->fire || in->jump, dt, &g->sfx.boom, &g->sfx.loot);
        if (g->dungeon.prompt[0]) {
            snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->dungeon.prompt);
        }
        if (burst) {
            hm_dungeon_exit_to_slope(&g->dungeon, &g->slice,
                                     &g->skier.x, &g->skier.y, &g->skier.z,
                                     &g->skier.heading, &g->skier.speed, &g->skier.vy, &g->skier.airborne);
            g->sfx.trick_chime = true;
        } else {
            /* Dungeon camera tracks player inside chambers or racing down the ice chute */
            float sh = g->dungeon.shake * 0.14f;
            float jx = sinf(g->time_sec * 47.0f) * sh;
            float jy = cosf(g->time_sec * 53.0f) * sh;
            float dist = (g->dungeon.mode == HM_CAVE_ICE_ESCAPE) ? 6.5f : 7.5f;
            float elev = (g->dungeon.mode == HM_CAVE_ICE_ESCAPE) ? 2.8f : 3.6f;
            g->cam_pos = hm_v3(
                g->dungeon.px - sinf(g->dungeon.pyaw) * dist + jx,
                g->dungeon.py + elev + jy,
                g->dungeon.pz - cosf(g->dungeon.pyaw) * dist
            );
            g->cam_target = hm_v3(
                g->dungeon.px + sinf(g->dungeon.pyaw) * 14.0f,
                g->dungeon.py + 1.6f,
                g->dungeon.pz + cosf(g->dungeon.pyaw) * 14.0f
            );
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
    bool landed_this_frame = false;

    if (!g->paused && g->cam_mode != HM_CAM_FREE) {
        float steer_in = ((in->left ? 1.0f : 0.0f) - (in->right ? 1.0f : 0.0f)) - in->steer_axis;
        steer_in = hm_clampf(steer_in, -1.0f, 1.0f);

        if (sk->on_foot) {
            /* On-foot exploration around Threewaters village */
            sk->heading += steer_in * 2.2f * dt;
            float walk = ((in->forward ? 1.0f : 0.0f) - (in->brake ? 1.0f : 0.0f)) * 7.2f;
            sk->speed = fabsf(walk);
            sk->vx = sinf(sk->heading) * walk;
            sk->vz = cosf(sk->heading) * walk;
            sk->x += sk->vx * dt;
            sk->z += sk->vz * dt;
            sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            sk->lean_angle = 0.0f;
            sk->tuck_amt = 0.0f;
            sk->skid = 0.0f;
            sk->airborne = false;
        } else {
            float target_turn = steer_in * (sk->airborne ? 0.9f : 1.80f);
            sk->steer_rate = hm_lerpf(sk->steer_rate, target_turn, 1.0f - expf(-9.0f * dt));
            sk->heading += sk->steer_rate * dt;

            float want_lean = -sk->steer_rate * hm_clampf(sk->speed / 18.0f, 0.15f, 1.0f) * 0.36f;
            sk->lean_angle = hm_lerpf(sk->lean_angle, want_lean, 1.0f - expf(-10.0f * dt));
            sk->tuck_amt = hm_lerpf(sk->tuck_amt, in->forward ? 1.0f : 0.0f, 1.0f - expf(-9.0f * dt));

            hm_vec3 fwd = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));
            const float gravity = 9.81f;
            float ground_now = hm_slice_height(&g->slice, sk->x, sk->z);
            float ground_ahead = hm_slice_height(&g->slice, sk->x + fwd.x * 2.0f, sk->z + fwd.z * 2.0f);
            float grade_sin = hm_clampf((ground_now - ground_ahead) / 2.0f, -0.7f, 0.85f);
            float slope_g = grade_sin * gravity;

            sk->brake_amt = hm_lerpf(sk->brake_amt, in->brake ? 1.0f : 0.0f, 1.0f - expf(-10.0f * dt));
            sk->skid = hm_clampf(fabsf(sk->steer_rate) * 0.55f + sk->brake_amt * 0.85f, 0.0f, 1.0f);

            float max_spd = 46.0f * g->combat.speed_mult;
            if (!sk->airborne) {
                float tuck_boost = in->forward ? (4.4f * g->combat.speed_mult) : 0.0f;
                float drag = (in->forward ? 0.0020f : 0.0036f) * sk->speed * sk->speed;
                float friction = 0.42f + sk->brake_amt * 14.5f + fabsf(sk->steer_rate) * 1.3f;
                sk->speed += (slope_g * 1.40f + tuck_boost - drag - friction) * dt;
                if (sk->speed < 0.0f) sk->speed = 0.0f;
                if (sk->speed > max_spd) sk->speed = max_spd;
                if (in->forward && sk->speed < 9.5f) sk->speed += 6.2f * dt;

                sk->vx = fwd.x * sk->speed;
                sk->vz = fwd.z * sk->speed;

                if (in->jump && sk->speed > 4.0f) {
                    sk->airborne = true;
                    sk->air_time = 0.0f;
                    sk->vy = (6.8f + sk->speed * 0.09f) * g->combat.jump_mult;
                }
            } else {
                sk->air_time += dt;
                sk->vy -= gravity * dt;
            }

            sk->x += sk->vx * dt;
            sk->z += sk->vz * dt;
            sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
            sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);

            float launch_vy = 0.0f;
            float k_lift = hm_world_kicker_lift(&g->world, sk->x, sk->z, &launch_vy);
            float next_ground = hm_slice_height(&g->slice, sk->x, sk->z) + k_lift;

            if (sk->airborne) {
                sk->y += sk->vy * dt;
                if (sk->y <= next_ground) {
                    sk->y = next_ground;
                    sk->airborne = false;
                    landed_this_frame = true;
                    sk->land_impulse = hm_clampf(sk->air_time * 0.95f, 0.1f, 1.0f);
                    sk->vy = 0.0f;
                }
            } else {
                if (launch_vy > 1.0f && sk->speed > 10.0f) {
                    sk->y = next_ground;
                    sk->airborne = true;
                    sk->air_time = 0.0f;
                    sk->vy = (launch_vy + sk->speed * 0.17f) * g->combat.jump_mult;
                } else {
                    float drop_rate = (sk->y - next_ground) / dt;
                    if (drop_rate > 12.0f && sk->speed > 18.0f) {
                        sk->airborne = true;
                        sk->air_time = 0.0f;
                        sk->vy = -5.0f;
                    } else {
                        sk->y = next_ground;
                        sk->vy = 0.0f;
                    }
                }
            }
        }

        const hm_run *r = &g->slice.runs[g->active_run];
        hm_vec2 dir_tmp;
        hm_run_frame(r, sk->x, sk->z, sk->down_s, &sk->down_s, &sk->left_off, &dir_tmp);
    }

    /* Interactive Village Stations & Mid-Run Cave Mouth */
    hm_vec3 ppos = hm_v3(sk->x, sk->y, sk->z);
    hm_village_update(&g->village, ppos, &g->score, &g->combat);
    if (g->village.prompt[0]) {
        snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->village.prompt);
        if (in->interact) {
            bool lift = false, king = false;
            if (hm_village_interact(&g->village, &g->score, &g->combat, &lift, &king)) {
                g->sfx.loot = true;
                if (king) g->king_due = true;
                if (lift) hm_game_reset_run(g, g->active_run + 1);
            }
        }
    } else if (hm_dungeon_near_mouth(&g->dungeon, g->active_run, ppos)) {
        snprintf(g->context_prompt, sizeof(g->context_prompt), "[E] Enter Mountain Cave Dungeon (Boss, Treasure & Ice Escape Tunnel!)");
        if (in->interact) {
            hm_game_enter_cave(g);
        }
    }

    /* Score, Tricks, Slalom Gates, Ghost & Medals */
    hm_score_step(&g->score, &g->slice, &g->world, g->active_run,
                  ppos, sk->heading, sk->speed, sk->down_s,
                  sk->airborne, landed_this_frame,
                  in->left, in->right, in->forward, in->brake, in->grab,
                  dt, &g->sfx.gate_chime, &g->sfx.trick_chime);

    /* Orc Hunt Combat, Weapons, Projectiles, Frost King & Loot */
    hm_combat_step(&g->combat, &g->slice, &g->score, ppos, sk->heading, sk->speed,
                   in->fire, dt, &g->sfx.shot, &g->sfx.boom, &g->sfx.hit, &g->sfx.loot);

    /* Update Outdoor Camera */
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
        float dist = (g->cam_mode == HM_CAM_HIGH) ? 28.0f : (sk->on_foot ? 7.5f : (9.5f + sk->speed * 0.14f));
        float elev = (g->cam_mode == HM_CAM_HIGH) ? 15.0f : (sk->on_foot ? 3.2f : (3.8f + sk->speed * 0.04f));
        hm_vec3 want_pos = hm_v3(sk->x - sinf(sk->heading) * dist, sk->y + elev, sk->z - cosf(sk->heading) * dist);
        float ground_cam = hm_slice_height(&g->slice, want_pos.x, want_pos.z) + 2.2f;
        if (want_pos.y < ground_cam) want_pos.y = ground_cam;
        hm_vec3 want_tgt = hm_v3(sk->x + sinf(sk->heading) * 15.0f, sk->y + 1.5f, sk->z + cosf(sk->heading) * 15.0f);
        float k = 1.0f - expf(-7.5f * dt);
        g->cam_pos = hm_v3_add(g->cam_pos, hm_v3_scale(hm_v3_sub(want_pos, g->cam_pos), k));
        g->cam_target = hm_v3_add(g->cam_target, hm_v3_scale(hm_v3_sub(want_tgt, g->cam_target), k));
        g->cam_yaw = sk->heading;
    }

    hm_mat4 proj = hm_mat4_perspective_metal(fovy_rad, aspect, 0.5f, 9500.0f);
    hm_mat4 view = hm_mat4_look_at(g->cam_pos, g->cam_target, hm_v3(0.0f, 1.0f, 0.0f));
    g->view_proj = hm_mat4_mul(proj, view);
    hm_frustum fr = hm_frustum_from_vp(g->view_proj);

    /* Orthographic Directional Shadow Frustum */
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
                       sk->airborne || sk->on_foot, sk->land_impulse, dt, g->time_sec);
}
