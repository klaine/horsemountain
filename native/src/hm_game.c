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
    g->skier.ski_yaw = heading;
    g->skier.brake_side = 1.0f;
    g->skier.ground_n = hm_slice_normal(&g->slice, p0.x, p0.y);
    g->skier.speed = 6.5f;
    g->skier.vx = sinf(heading) * g->skier.speed;
    g->skier.vz = cosf(heading) * g->skier.speed;
    g->skier.down_s = (float)start_idx * r->step;

    hm_world_reset_tracks(&g->world);
    hm_score_begin_run(&g->score, &g->world, run_index);
    hm_combat_populate_run(&g->combat, &g->slice, run_index, g->king_due);
    if (g->king_due) g->king_due = false;

    hm_vec3 fwd0 = hm_v3(sinf(heading), 0.0f, cosf(heading));
    g->cam_ahead = fwd0;
    g->cam_follow = hm_v3(g->skier.x, g->skier.y, g->skier.z);
    g->cam_pos = hm_v3(g->skier.x - fwd0.x * 9.2f, g->skier.y + 3.6f, g->skier.z - fwd0.z * 9.2f);
    g->cam_target = hm_v3(g->skier.x + fwd0.x * 7.0f, g->skier.y + 1.1f, g->skier.z + fwd0.z * 7.0f);
    g->cam_yaw = heading;
    g->cam_pitch = -0.18f;
    g->fovy_deg = 54.0f;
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
    g->skier.ski_yaw = heading;
    g->skier.ground_n = hm_slice_normal(&g->slice, p0.x, p0.y);
    g->skier.speed = 7.0f;
    g->skier.vx = sinf(heading) * g->skier.speed;
    g->skier.vz = cosf(heading) * g->skier.speed;
    g->skier.airborne = false;
    g->skier.vy = 0.0f;
    hm_world_reset_tracks(&g->world);

    hm_vec3 fwd0 = hm_v3(sinf(heading), 0.0f, cosf(heading));
    g->cam_ahead = fwd0;
    g->cam_follow = hm_v3(g->skier.x, g->skier.y, g->skier.z);
    g->cam_pos = hm_v3(g->skier.x - fwd0.x * 9.5f, g->skier.y + 3.8f, g->skier.z - fwd0.z * 9.5f);
    g->cam_target = hm_v3(g->skier.x + fwd0.x * 7.0f, g->skier.y + 1.2f, g->skier.z + fwd0.z * 7.0f);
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
        float steer_raw = ((in->left ? 1.0f : 0.0f) - (in->right ? 1.0f : 0.0f)) - in->steer_axis;
        steer_raw = hm_clampf(steer_raw, -1.0f, 1.0f);

        if (sk->on_foot) {
            /* On-foot exploration around Threewaters village */
            sk->heading += steer_raw * 2.2f * dt;
            sk->ski_yaw = sk->heading;
            float walk = ((in->forward ? 1.0f : 0.0f) - (in->brake ? 1.0f : 0.0f)) * 7.2f;
            sk->speed = fabsf(walk);
            sk->vx = sinf(sk->heading) * walk;
            sk->vz = cosf(sk->heading) * walk;
            sk->x += sk->vx * dt;
            sk->z += sk->vz * dt;
            sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            sk->ground_n = hm_v3(0.0f, 1.0f, 0.0f);
            sk->lean_angle = 0.0f;
            sk->tuck_amt = 0.0f;
            sk->absorb = 0.0f;
            sk->skid = 0.0f;
            sk->airborne = false;
        } else {
            /*
             * Exact port of `stepRide` from `game/slope.ts` (L5257-L5415):
             *   - Eased steering input (`ask_x`) with progressive carve curve + skidded extreme turns
             *   - True gravity along slope (`-G * rise * level`), snow friction (`0.04 * into`),
             *     aerodynamic drag (`0.0065` upright, `0.0037` tucked), turn drag, and hockey-stop braking (78 deg)
             *   - Centripetal carving lean (`atan(speed * turning / G)`)
             *   - True ballistic takeoff when snow drops faster than `y + vy*dt - 0.5*G*dt^2`
             *   - 3D snow normal alignment (`ground_n`) so skis & horse sit flush on every pitch and roll!
             */
            const float G = 9.81f;
            float ease5  = 1.0f - expf(-5.0f * dt);
            float ease6  = 1.0f - expf(-6.0f * dt);
            float ease8  = 1.0f - expf(-8.0f * dt);
            float ease10 = 1.0f - expf(-10.0f * dt);

            sk->ask_x += (steer_raw - sk->ask_x) * ease8;
            sk->tuck_amt += ((in->forward ? 1.0f : 0.0f) - sk->tuck_amt) * ease6;
            bool braking = in->brake && !sk->airborne;
            if (braking && sk->brake_amt < 0.05f) {
                sk->brake_side = (fabsf(sk->lean_angle) > 0.05f) ? (sk->lean_angle >= 0.0f ? 1.0f : -1.0f) : 1.0f;
            }
            sk->brake_amt += ((braking ? 1.0f : 0.0f) - sk->brake_amt) * ease6;

            /* Progressive carve curve: gentle precision near center, sharp carving + tail skid at full deflection */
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
            sk->heading += turning * dt;

            /* Visual ski pivot: skidded tail swing + 78-degree hockey-stop brake angle */
            float skid_pivot = (turning >= 0.0f ? 1.0f : -1.0f) * 0.42f * sk->skid;
            float brake_pivot = sk->brake_side * (78.0f * (float)M_PI / 180.0f) * sk->brake_amt;
            sk->ski_yaw = sk->heading + skid_pivot + brake_pivot;

            hm_vec3 go = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));

            /* Exact ground height (terrain + kicker ramp) and slope gradient over 0.5 m */
            float launch_now = 0.0f;
            float h_here = hm_slice_height(&g->slice, sk->x, sk->z) + hm_world_kicker_lift(&g->world, sk->x, sk->z, &launch_now);
            float h_xp = hm_slice_height(&g->slice, sk->x + 0.5f, sk->z) + hm_world_kicker_lift(&g->world, sk->x + 0.5f, sk->z, NULL);
            float h_xm = hm_slice_height(&g->slice, sk->x - 0.5f, sk->z) + hm_world_kicker_lift(&g->world, sk->x - 0.5f, sk->z, NULL);
            float h_zp = hm_slice_height(&g->slice, sk->x, sk->z + 0.5f) + hm_world_kicker_lift(&g->world, sk->x, sk->z + 0.5f, NULL);
            float h_zm = hm_slice_height(&g->slice, sk->x, sk->z - 0.5f) + hm_world_kicker_lift(&g->world, sk->x, sk->z - 0.5f, NULL);
            float gx = (h_xp - h_xm);
            float gz = (h_zp - h_zm);
            float rise = gx * go.x + gz * go.z;          /* positive uphill, negative downhill */
            float level = 1.0f / sqrtf(1.0f + rise * rise);
            float into = G / sqrtf(1.0f + gx * gx + gz * gz);

            hm_vec3 raw_n = hm_v3_norm(hm_v3(-gx, 1.0f, -gz));
            hm_vec3 target_n = sk->airborne ? hm_v3(0.0f, 1.0f, 0.0f) : raw_n;
            float n_ease = sk->airborne ? (1.0f - expf(-2.5f * dt)) : (1.0f - expf(-14.0f * dt));
            sk->ground_n = hm_v3_norm(hm_v3(
                hm_lerpf(sk->ground_n.x, target_n.x, n_ease),
                hm_lerpf(sk->ground_n.y, target_n.y, n_ease),
                hm_lerpf(sk->ground_n.z, target_n.z, n_ease)
            ));

            if (!sk->airborne) {
                /* Exact `slope.ts` drag & pull balance (no artificial arcade thrust!) */
                float top_mult = g->combat.speed_mult;
                float drag = (0.0065f + (0.0037f - 0.0065f) * sk->tuck_amt) / (top_mult * top_mult);
                /* Gentle ski-pole skate push only when moving slowly and pressing W */
                float skate = (in->forward && sk->speed < 8.5f && !braking) ? (3.2f * (1.0f - sk->speed / 8.5f)) : 0.0f;
                float pull = skate
                           - G * rise * level
                           - 0.04f * into
                           - drag * sk->speed * sk->speed
                           - 0.05f * fabsf(turning) * sk->speed
                           - 7.5f * sk->brake_amt
                           - 6.0f * fabsf(sinf(skid_pivot));
                sk->speed = fmaxf(0.0f, sk->speed + pull * dt);
                sk->vx = go.x * sk->speed * level;
                sk->vz = go.z * sk->speed * level;

                /* Manual hop / pop off terrain or kicker */
                if (in->jump && sk->speed > 3.5f) {
                    sk->airborne = true;
                    sk->air_time = 0.0f;
                    sk->vy = fmaxf(sk->vy, 0.0f) + 5.8f * g->combat.jump_mult;
                }
            } else {
                sk->air_time += dt;
                sk->vy -= G * dt;
            }

            sk->x += sk->vx * dt;
            sk->z += sk->vz * dt;
            sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
            sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);

            float launch_vy = 0.0f;
            float g1 = hm_slice_height(&g->slice, sk->x, sk->z) + hm_world_kicker_lift(&g->world, sk->x, sk->z, &launch_vy);

            if (!sk->airborne) {
                /* Natural ballistic launch when snow falls away faster than gravity (kicker lips & sharp crests!) */
                float thrown = sk->y + sk->vy * dt - 0.5f * G * dt * dt;
                if (launch_vy > 1.0f && sk->speed > 9.0f) {
                    sk->y = g1 + 0.04f;
                    sk->airborne = true;
                    sk->air_time = 0.0f;
                    sk->vy = fmaxf(sk->vy, 0.0f) + (launch_vy * 0.65f + sk->speed * 0.14f) * g->combat.jump_mult;
                } else if (g1 < thrown - 0.06f && sk->speed > 13.0f) {
                    sk->y = thrown;
                    sk->airborne = true;
                    sk->air_time = 0.0f;
                    sk->vy -= G * dt;
                } else {
                    sk->vy = hm_clampf((g1 - h_here) / dt, -sk->speed, sk->speed);
                    sk->y = g1;
                }
            } else {
                sk->y += sk->vy * dt;
                if (sk->y <= g1) {
                    sk->y = g1;
                    sk->airborne = false;
                    landed_this_frame = true;
                    sk->land_impulse = hm_clampf(sk->air_time * 0.85f, 0.1f, 1.0f);
                    sk->absorb = hm_clampf(sk->air_time * 0.7f, 0.15f, 0.9f);
                    sk->vy = 0.0f;
                }
            }

            /* Centripetal carving lean (`atan(speed * turning / G) / 48 deg`) — exact `slope.ts` L5362! */
            float lean_target = hm_clampf(atanf((sk->speed * turning) / G) / (48.0f * (float)M_PI / 180.0f), -1.25f, 1.25f)
                              * (1.0f - sk->brake_amt) * (1.0f - 0.4f * sk->skid);
            sk->lean_angle += (lean_target * 0.68f - sk->lean_angle) * ease10;
            sk->absorb = fmaxf(0.0f, sk->absorb - dt * 2.2f);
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
        /*
         * Exact port of `placeView` from `game/slope.ts` (L10440-L10500):
         *   - Blends run downhill direction with skier travel direction (0.65) so the camera flows smoothly down the piste
         *   - Dynamic speed FOV widening (+9 deg at high speed) for exhilarating speed sense
         *   - Keeps camera cleanly above terrain behind & beside the skier
         */
        const hm_run *r = &g->slice.runs[g->active_run];
        hm_vec2 run_dir2 = { sinf(sk->heading), cosf(sk->heading) };
        float dummy_s = sk->down_s, dummy_l = 0.0f;
        hm_run_frame(r, sk->x, sk->z, sk->down_s, &dummy_s, &dummy_l, &run_dir2);
        hm_vec3 rdir = hm_v3_norm(hm_v3(run_dir2.x, 0.0f, run_dir2.y));
        hm_vec3 sdir = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));
        hm_vec3 want_ahead = sk->on_foot ? sdir : hm_v3_norm(hm_v3_add(hm_v3_scale(rdir, 0.35f), hm_v3_scale(sdir, 0.65f)));
        g->cam_ahead = hm_v3_norm(hm_v3_add(g->cam_ahead, hm_v3_scale(hm_v3_sub(want_ahead, g->cam_ahead), 1.0f - expf(-2.6f * dt))));

        /* Lateral follow easing */
        g->cam_follow.x = hm_lerpf(g->cam_follow.x, sk->x, 1.0f - expf(-7.0f * dt));
        g->cam_follow.y = sk->y;
        g->cam_follow.z = hm_lerpf(g->cam_follow.z, sk->z, 1.0f - expf(-7.0f * dt));

        /* Dynamic speed FOV (+9 deg between 14 and 30 m/s) */
        float spd_t = hm_clampf((sk->speed - 14.0f) / 16.0f, 0.0f, 1.0f);
        spd_t = spd_t * spd_t * (3.0f - 2.0f * spd_t);
        float want_fov = 54.0f + (sk->on_foot ? 0.0f : 9.0f * spd_t);
        g->fovy_deg = hm_lerpf(g->fovy_deg, want_fov, 1.0f - expf(-2.0f * dt));

        float dist = (g->cam_mode == HM_CAM_HIGH) ? 26.0f : (sk->on_foot ? 6.8f : 9.2f);
        float elev = (g->cam_mode == HM_CAM_HIGH) ? 14.0f : (sk->on_foot ? 2.8f : 3.4f);
        hm_vec3 want_pos = hm_v3(
            g->cam_follow.x - g->cam_ahead.x * dist,
            g->cam_follow.y + elev,
            g->cam_follow.z - g->cam_ahead.z * dist
        );
        float ground_cam = hm_slice_height(&g->slice, want_pos.x, want_pos.z) + 1.4f;
        if (want_pos.y < ground_cam) want_pos.y = ground_cam;
        want_pos.y = fmaxf(want_pos.y, sk->y + (sk->on_foot ? 1.5f : 1.8f));

        hm_vec3 want_tgt = hm_v3(
            g->cam_follow.x + g->cam_ahead.x * 7.5f,
            g->cam_follow.y + 1.1f,
            g->cam_follow.z + g->cam_ahead.z * 7.5f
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
